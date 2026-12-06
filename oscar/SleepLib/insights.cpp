/* Therapy Insights Calculations
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include <QDateTime>

#include <algorithm>
#include <cmath>

#include "insights.h"
#include "day.h"
#include "machine.h"
#include "performance_timer.h"
#include "profiles.h"
#include "session.h"

namespace Insights {

namespace {

//! \brief Events / hours over \a nights; 0 when there are no hours.
double pooledAhi(const QVector<NightCount> &nights)
{
    double events = 0, hours = 0;
    for (const NightCount &n : nights) {
        events += n.events;
        hours += n.hours;
    }
    return hours > 0 ? events / hours : 0;
}

//! \brief Standard error of the pooled AHI \a ahi of \a nights, with the nights as the sample.
double pooledAhiError(const QVector<NightCount> &nights, double ahi)
{
    // A night's residual is its events minus what the period's AHI gives for its hours.
    // The residuals sum to 0, and their spread says how far the pooled AHI could be off.
    const int count = nights.size();
    double hours = 0, squares = 0;
    for (const NightCount &n : nights) {
        const double residual = n.events - ahi * n.hours;
        squares += residual * residual;
        hours += n.hours;
    }
    if (count < 2 || hours <= 0) { return 0; }
    return std::sqrt(squares * count / (count - 1)) / hours;
}

//! \brief Pressure channels for an auto mode; all 0 for fixed-pressure modes.
struct AutoChannels {
    ChannelID binBy = 0;        //!< pressure that events are binned by
    ChannelID atMax = 0;        //!< pressure compared with the max setting
    ChannelID maxSetting = 0;
};

AutoChannels autoChannels(Session *sess)
{
    switch (sess->settings.value(CPAP_Mode).toInt()) {
    case MODE_APAP:
        return {CPAP_Pressure, CPAP_Pressure, CPAP_PressureMax};
    case MODE_BILEVEL_AUTO_FIXED_PS:
    case MODE_BILEVEL_AUTO_VARIABLE_PS:
        return {CPAP_EPAP, CPAP_IPAP, CPAP_IPAPHi};
    default:
        return {};
    }
}

//! \brief Value of \a code at raw device time \a t: the sample or step covering it.
//! Returns false when no list of \a code has an entry covering \a t.
bool valueAt(Session *sess, ChannelID code, qint64 t, EventDataType &value)
{
    // A session can hold several lists for one channel (one per data chunk). Use the first
    // whose time span contains t.
    for (EventList *el : sess->eventlist.value(code)) {
        if (el->count() == 0 || t < el->first() || t >= el->last()) { continue; }
        int i;
        if (el->type() == EVL_Waveform) {
            // Evenly spaced samples, rate() ms apart: the index follows from the elapsed time.
            if (el->rate() <= 0) { continue; }
            i = qMin(int((t - el->first()) / el->rate()), int(el->count()) - 1);
        } else {
            // One entry per change, each holding until the next: take the last change <= t.
            i = 0;
            while (i + 1 < int(el->count()) && el->time(i + 1) <= t) { ++i; }
        }
        // Don't rely on first()/last() alone: the chosen entry must itself start by t.
        if (el->time(i) > t) { continue; }
        value = el->data(i);
        return true;
    }
    return false;
}

} // namespace

TimeAtMax timeAtMaxPressure(const QList<Day *> &days)
{
    PERF_TIMER_SCOPE("Insights::timeAtMaxPressure()");
    double minutesAtMax = 0, minutes = 0;
    for (Day *day : days) {
        for (Session *sess : day->getSessions(MT_CPAP)) {
            const AutoChannels ch = autoChannels(sess);
            if (!ch.atMax || !sess->settings.contains(ch.maxSetting)) { continue; }
            // ResMed stores a bilevel's IPAP as CPAP_Pressure; Day::getPressureChannelID()
            // falls back the same way.
            const ChannelID atMax = sess->channelExists(ch.atMax) ? ch.atMax : CPAP_Pressure;
            if (!sess->channelExists(atMax)) { continue; }
            const double max = sess->settings.value(ch.maxSetting).toDouble();
            minutesAtMax += sess->timeAboveThreshold(atMax, max - kAtMaxToleranceCmH2O);
            minutes += sess->hours() * 60;
        }
    }
    TimeAtMax r;
    r.valid = minutes > 0;
    r.pct = r.valid ? 100 * minutesAtMax / minutes : 0;
    return r;
}

EventsAtPressure eventsAtPressure(const QList<Day *> &days)
{
    PERF_TIMER_SCOPE("Insights::eventsAtPressure()");
    static const ChannelID obstructive[] = {CPAP_Obstructive, CPAP_Hypopnea,
                                            CPAP_ObstructiveHypopnea, CPAP_Apnea};
    EventsAtPressure r;
    for (Day *day : days) {
        for (Session *sess : day->getSessions(MT_CPAP)) {
            const AutoChannels ch = autoChannels(sess);
            if (!ch.binBy) { continue; }
            const bool loaded = sess->eventsLoaded();
            if (!loaded) { sess->OpenEvents(); }

            // Time in each bin: every sample or step lasts until the next one.
            for (EventList *el : sess->eventlist.value(ch.binBy)) {
                for (quint32 i = 0; i < el->count(); ++i) {
                    const qint64 end = i + 1 < el->count() ? el->time(i + 1) : el->last();
                    r.bins[qRound(el->data(i))].hours += (end - el->time(i)) / 3600000.0;
                    r.valid = true;
                }
            }
            for (ChannelID code : obstructive) {
                for (EventList *el : sess->eventlist.value(code)) {
                    for (quint32 i = 0; i < el->count(); ++i) {
                        const qint64 onset = el->time(i) - qint64(el->data(i) * 1000);
                        EventDataType p;
                        if (valueAt(sess, ch.binBy, onset, p)) { r.bins[qRound(p)].events++; }
                    }
                }
            }
            if (!loaded) { sess->TrashEvents(); }
        }
    }
    return r;
}

QualityFlags qualityFlags(Day *day)
{
    QualityFlags f;
    const QList<Session *> sessions = day->getSessions(MT_CPAP);
    if (sessions.isEmpty()) { return f; }
    const double hours = day->hours(MT_CPAP);
    f.sessions = sessions.size();
    f.fragmented = f.sessions > kMaxSessions;
    f.shortNight = hours < p_profile->cpap->complianceHours();
    // Any session without detailed data leaves the night's event-based figures incomplete.
    f.summaryOnly = std::any_of(sessions.cbegin(), sessions.cend(),
                                [](Session *s) { return s->summaryOnly(); });

    // Two sources for large leak, best first:
    // 1. The machine flags large leak itself (Philips, IntelliPAP): use its share of the night.
    // 2. Otherwise (ResMed and others), time with the leak rate above the leak redline set in
    //    Preferences; a redline of 0 means none is set.
    // With neither, leakKnown stays false and the night isn't flagged for leak.
    Machine *cpap = day->machine(MT_CPAP);
    const double redline = p_profile->cpap->leakRedline();
    if (hours > 0) {
        if (cpap && cpap->hasReportedEvents(CPAP_LargeLeak)) {
            f.leakKnown = true;
            f.largeLeakPct = day->calcPON(CPAP_LargeLeak);
        } else if (redline > 0 && day->channelHasData(CPAP_Leak)) {
            f.leakKnown = true;
            f.largeLeakPct = 100 * day->timeAboveThreshold(CPAP_Leak, redline) / (hours * 60);
        }
    }
    f.largeLeak = f.leakKnown && f.largeLeakPct > kLargeLeakPct;
    return f;
}

MedicareCheck medicareFirst90Days(const QMap<QDate, Day *> &days)
{
    MedicareCheck r;
    QMap<QDate, EventDataType> hours;
    for (auto it = days.cbegin(); it != days.cend(); ++it) {
        const EventDataType h = it.value()->hours(MT_CPAP);
        if (h > 0) { hours[it.key()] = h; }
    }
    if (hours.isEmpty()) { return r; }
    r.valid = true;
    r.firstNight = hours.firstKey();
    r.complete = hours.lastKey() >= r.firstNight.addDays(89);

    // A night of exactly 4 h counts. Day::hours() is whole milliseconds / 3,600,000, so 4 h
    // is exactly 4.0f and needs no tolerance.
    // Slide a 30-night window over the first 90 days (day 0 = first CPAP night; 61 windows,
    // starting on days 0 to 60). Days without CPAP count as missed. Keep the window with the
    // most nights of 4 h or more; on a tie, the earliest.
    for (int start = 0; start + 30 <= 90; ++start) {
        int n = 0;
        for (int i = 0; i < 30; ++i) {
            n += hours.value(r.firstNight.addDays(start + i)) >= 4.0f;
        }
        if (n > r.bestNights) {
            r.bestNights = n;
            r.bestFirstNight = r.firstNight.addDays(start);
        }
    }
    r.met = r.bestNights >= 21;
    if (!r.met) { r.bestFirstNight = QDate(); }
    return r;
}

UsagePattern usagePattern(const QList<Day *> &days)
{
    const QTime split = p_profile->session->daySplitTime();
    QVector<int> offsets;       // minutes after the day split
    QVector<int> sessions;
    for (Day *day : days) {
        const qint64 last = day->last(MT_CPAP);
        if (!last || day->hours(MT_CPAP) <= 0) { continue; }
        const QTime t = QDateTime::fromMSecsSinceEpoch(last).time();
        offsets << (split.secsTo(t) / 60 + 1440) % 1440;
        sessions << day->getSessions(MT_CPAP).size();
    }
    // Each offset is the mask-off time in minutes after the day split, wrapped into 0..1439,
    // so 01:30 and 23:30 sit 2 h apart rather than 22 h. Clock times can then be sorted like
    // plain numbers, and the median converts back to a clock time at the end.
    UsagePattern r;
    if (offsets.isEmpty()) { return r; }
    std::sort(offsets.begin(), offsets.end());
    std::sort(sessions.begin(), sessions.end());
    const int n = offsets.size();
    // An even count averages the middle pair.
    auto median = [](const QVector<int> &v) {
        const int m = v.size();
        return m % 2 ? v[m / 2] : (v[m / 2 - 1] + v[m / 2]) / 2.0;
    };
    r.valid = true;
    r.medianMaskOff = split.addSecs(qRound(median(offsets) * 60));
    // Spread = interquartile range: the middle half of nights fall within this many minutes.
    // Quartiles are taken by rank without interpolation, which is close enough for a summary.
    r.maskOffSpreadMinutes = offsets[3 * n / 4] - offsets[n / 4];
    r.medianSessions = median(sessions);
    return r;
}

LatestChange latestSettingsChange(const QVector<SettingsNight> &nights, int maxNights)
{
    LatestChange r;
    if (nights.isEmpty()) return r;
    const QString device = nights.last().device;
    QVector<SettingsNight> mine;
    for (const SettingsNight &n : nights) {
        if (n.device == device) mine.append(n);
        else r.otherDevices = true;
    }
    // Runs of equal settings. A run shorter than the minimum before the newest one is
    // skipped, as the settings table this card replaced did: a night or two on other settings is not a
    // new setting to compare against, and skipping it keeps the comparison useful.
    QVector<QVector<SettingsNight>> runs;
    for (const SettingsNight &n : mine) {
        if (runs.isEmpty() || runs.last().last().settings != n.settings) {
            runs.append(QVector<SettingsNight>());
        }
        runs.last().append(n);
    }
    QVector<QVector<SettingsNight>> kept;
    for (int i = 0; i < runs.size(); ++i) {
        if (runs[i].size() < kRxMinNights && i + 1 < runs.size()) continue;
        // A skipped run leaves a gap, so the same settings on both sides of it are one run
        if (!kept.isEmpty() && kept.last().last().settings == runs[i].first().settings) {
            kept.last() += runs[i];
        } else {
            kept.append(runs[i]);
        }
    }
    if (kept.size() < 2) return r;
    r.changed = true;
    const QVector<SettingsNight> &earlier = kept[kept.size() - 2];
    const QVector<SettingsNight> &newest = kept.last();
    r.settingsBefore = earlier.last().settings;
    r.before = earlier.mid(qMax(0, earlier.size() - maxNights));
    r.after = newest.mid(0, maxNights);
    return r;
}

double tCritical95(double df)
{
    // Cornish-Fisher series: the normal value plus corrections in 1/df
    const double z = 1.959964, z3 = z * z * z, z5 = z3 * z * z, z7 = z5 * z * z;
    return z + (z3 + z) / (4 * df) + (5 * z5 + 16 * z3 + 3 * z) / (96 * df * df)
           + (3 * z7 + 19 * z5 + 17 * z3 - 15 * z) / (384 * df * df * df);
}

RxComparison compareRxPeriods(const QVector<NightCount> &before,
                              const QVector<NightCount> &after, int minNights)
{
    RxComparison r;
    minNights = qMax(minNights, 3);     // the spread of fewer nights is too uncertain to use
    if (before.size() < minNights || after.size() < minNights) { return r; }
    r.ahiBefore = pooledAhi(before);
    r.ahiAfter = pooledAhi(after);
    const double change = r.ahiAfter - r.ahiBefore;

    // 95 % limits of each period's AHI from its night-to-night spread, worked out on the log
    // scale: an AHI can't go below 0 and its error grows with its size, so the limits reach
    // further up than down. With few nights the spread itself is uncertain, so the t value
    // widens them. An AHI of 0 has no spread to measure and keeps limits of 0.
    // (Up to 2026-11 this was a bootstrap, then Welch's t on the difference; both intervals
    // were too narrow when a short period met a long one.)
    auto limits = [](const QVector<NightCount> &nights, double ahi, double &low, double &high) {
        const double factor = ahi > 0 ? std::exp(tCritical95(nights.size() - 1)
                                                 * pooledAhiError(nights, ahi) / ahi) : 1;
        low = ahi / factor;
        high = ahi * factor;
    };
    double lowBefore, highBefore, lowAfter, highAfter;
    limits(before, r.ahiBefore, lowBefore, highBefore);
    limits(after, r.ahiAfter, lowAfter, highAfter);
    // The two sets of limits combine into limits of the difference (Zou and Donner's MOVER)
    r.ciLow = change - std::hypot(r.ahiAfter - lowAfter, highBefore - r.ahiBefore);
    r.ciHigh = change + std::hypot(highAfter - r.ahiAfter, r.ahiBefore - lowBefore);

    r.valid = true;
    r.label = (r.ciLow > -kMinAhiChange && r.ciHigh < kMinAhiChange) ? ChangeLabel::Within
            : r.ciHigh < 0 ? ChangeLabel::Lower
            : r.ciLow > 0  ? ChangeLabel::Higher
                           : ChangeLabel::Unclear;
    return r;
}

} // namespace Insights
