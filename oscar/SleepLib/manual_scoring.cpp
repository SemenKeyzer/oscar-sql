/* Manual scoring of respiratory events
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "SleepLib/manual_scoring.h"

#include <QSet>
#include <algorithm>
#include <limits>

#include "SleepLib/day.h"
#include "SleepLib/machine_common.h"
#include "SleepLib/machine.h"
#include "SleepLib/profiles.h"
#include "SleepLib/schema.h"
#include "SleepLib/analysis/analysis_channels.h"
#include "SleepLib/analysis/session_analysis.h"
#include "SleepLib/session.h"
#include "database/manual_scoring_repository.h"
#include "database/daily_summary_repository.h"
#include "database/database_manager.h"
#include <QSqlDatabase>

namespace ManualScoring {

QList<ChannelID> scoredChannels()
{
    // built on each call: the channel ids are set by schema::init()
    return { CPAP_Obstructive, CPAP_ClearAirway, CPAP_MixedApnea, CPAP_Apnea, CPAP_Hypopnea, CPAP_ObstructiveHypopnea, CPAP_CentralHypopnea };
}

QList<ChannelID> menuChannels()
{
    // what the doctor scores by hand: every apnea, then every hypopnea — plain H too, as the graph
    // often cannot tell obstructive from central
    return scoredChannels();
}

QList<ChannelID> countedChannels()
{
    QList<ChannelID> out = scoredChannels();
    for (ChannelID c : *ahiChannelGroup(AllAhiChannels)) {
        if (!out.contains(c)) out.append(c);
    }
    out.append(CPAP_RERA);
    return out;
}

namespace {

//! The union of \a spans clipped to \a sessions, sorted and without overlaps.
QList<QPair<qint64, qint64>> clippedUnion(const QList<QPair<qint64, qint64>> &spans, const QList<QPair<qint64, qint64>> &sessions)
{
    QList<QPair<qint64, qint64>> parts;
    for (const auto &s : spans) {
        for (const auto &sess : sessions) {
            const qint64 a = qMax(s.first, sess.first), b = qMin(s.second, sess.second);
            if (b > a) parts.append({ a, b });
        }
    }
    std::sort(parts.begin(), parts.end());
    QList<QPair<qint64, qint64>> merged;
    for (const auto &p : parts) {
        if (!merged.isEmpty() && p.first <= merged.last().second) merged.last().second = qMax(merged.last().second, p.second);
        else merged.append(p);
    }
    return merged;
}

} // namespace

namespace {
//! \a spans (sorted, disjoint) with the parts inside \a cuts (sorted, disjoint) taken out.
QList<QPair<qint64, qint64>> without(const QList<QPair<qint64, qint64>> &spans, const QList<QPair<qint64, qint64>> &cuts)
{
    QList<QPair<qint64, qint64>> out;
    for (auto span : spans) {
        for (const auto &cut : cuts) {
            if (cut.second <= span.first || cut.first >= span.second) continue;
            if (cut.first > span.first) out.append({ span.first, cut.first });
            span.first = qMax(span.first, cut.second);
            if (span.first >= span.second) break;
        }
        if (span.first < span.second) out.append(span);
    }
    return out;
}
} // namespace

Result apply(const QList<DeviceEvent> &device, const QList<Edit> &edits, const QList<QPair<qint64, qint64>> &sessionSpans)
{
    // RERA and the hypopneas some devices split by mechanism (OH/CH) cannot be edited, but an
    // excluded stretch leaves them out too: they count in the AHI or RDI
    const QList<ChannelID> scored = countedChannels();
    Result r;
    QHash<ChannelID, int> deviceCount;
    for (const DeviceEvent &d : device) {
        if (!scored.contains(d.channel)) continue;
        r.events.append({ d.channel, d.channel, d.endMs, d.durationSec, Origin::Device, 0, false, d.endMs, d.durationSec, 0 });
        ++deviceCount[d.channel];
    }
    const int deviceEnd = r.events.size();   // the device events come first

    QList<Edit> ordered = edits;
    std::sort(ordered.begin(), ordered.end(), [](const Edit &a, const Edit &b) { return a.id < b.id; });
    QList<QPair<qint64, qint64>> excludes;
    for (const Edit &e : ordered) {
        switch (e.kind) {
        case Kind::Add:
            r.events.append({ e.channel, e.channel, e.endMs, (e.endMs - e.startMs) / 1000.0, Origin::Added, e.id, false,
                              e.endMs, (e.endMs - e.startMs) / 1000.0, 0 });
            break;
        case Kind::Exclude:
            excludes.append({ e.startMs, e.endMs });
            r.excludeEdits.append({ e.id, e.startMs, e.endMs });
            break;
        case Kind::Mark:
            r.markEdits.append({ e.id, e.channel, e.startMs, e.endMs });
            break;
        case Kind::OxiExclude:
        case Kind::Keep:   // for the oximetry analysis; only drawn here
            r.keptSpans.append({ e.startMs, e.endMs });
            break;
        case Kind::Desat:         // desaturations scored by hand: the oximetry analysis takes them
        case Kind::RemoveDesat:
            break;
        case Kind::Remove:
        case Kind::Retype:
        case Kind::Resize: {
            // the nearest device event of that type by its own end; a later edit of the same event wins
            const qint64 match = e.kind == Kind::Resize ? e.matchEndMs : e.endMs;
            int best = -1;
            qint64 bestGap = kMatchToleranceMs + 1;
            for (int i = 0; i < deviceEnd; ++i) {
                const EffectiveEvent &ev = r.events.at(i);
                const qint64 gap = qAbs(ev.originalEndMs - match);
                if (ev.originalChannel == e.channel && gap < bestGap) {
                    best = i;
                    bestGap = gap;
                }
            }
            if (best < 0) {
                r.notFound.append(e.id);
                break;
            }
            EffectiveEvent &ev = r.events[best];
            if (e.kind == Kind::Resize) {   // new bounds; the type and the other edits stay
                ev.endMs = e.endMs;
                ev.durationSec = (e.endMs - e.startMs) / 1000.0;
                ev.resizeEditId = e.id;
                break;
            }
            ev.editId = e.id;
            if (e.kind == Kind::Remove) {
                ev.origin = Origin::Removed;
                ev.channel = ev.originalChannel;
            } else {
                ev.origin = Origin::Retyped;
                ev.channel = e.newChannel;
            }
            break;
        }
        }
    }

    const QList<QPair<qint64, qint64>> excluded = clippedUnion(excludes, sessionSpans);
    r.excludedSpans = excluded;
    for (const auto &span : excluded) r.excludedMs += span.second - span.first;
    // flow limitation marked by hand: merged, inside the sessions, less the excluded time
    QList<QPair<qint64, qint64>> marks;
    for (const MarkEdit &m : r.markEdits) marks.append({ m.startMs, m.endMs });
    r.flowLimitedSpans = without(clippedUnion(marks, sessionSpans), excluded);
    for (const auto &span : r.flowLimitedSpans) r.flowLimitedMs += span.second - span.first;
    QHash<ChannelID, int> counted;
    for (EffectiveEvent &ev : r.events) {
        for (const auto &span : excluded) {
            if (ev.endMs >= span.first && ev.endMs <= span.second) ev.excluded = true;
        }
        if (ev.origin != Origin::Removed && !ev.excluded) ++counted[ev.channel];
    }
    for (ChannelID c : scored) {
        const int d = counted.value(c) - deviceCount.value(c);
        if (d != 0) r.delta.insert(c, d);
    }
    return r;
}

BulkPlan bulkEdits(const Result &r, ChannelID from, ChannelID to)
{
    BulkPlan plan;
    for (const EffectiveEvent &e : r.events) {
        if (e.channel != from || e.origin == Origin::Removed || e.excluded) continue;
        ++plan.count;
        const qint64 start = e.endMs - qint64(e.durationSec * 1000);
        if (e.origin == Origin::Added) {
            // an event added by hand is taken back, and added again as the new type
            plan.undo.append(e.editId);
            if (to != 0) {
                Edit add;
                add.kind = Kind::Add;
                add.channel = to;
                add.startMs = start;
                add.endMs = e.endMs;
                plan.add.append(add);
            }
            continue;
        }
        if (e.origin == Origin::Retyped && to == e.originalChannel) {
            plan.undo.append(e.editId);   // back to what the device said: take the retype back
            continue;
        }
        Edit change;   // a device event, as recorded or retyped before: named by its own type and end
        change.kind = to == 0 ? Kind::Remove : Kind::Retype;
        change.channel = e.originalChannel;
        change.newChannel = to;
        change.startMs = e.originalEndMs - qint64(e.originalDurationSec * 1000);
        change.endMs = e.originalEndMs;
        plan.add.append(change);
    }
    return plan;
}

int stepEvent(const QList<EffectiveEvent> &events, ChannelID type, qint64 fromMs, int fromIndex, bool forward)
{
    const QList<ChannelID> scored = scoredChannels();
    const QPair<qint64, int> from(fromMs, fromIndex);
    int best = -1;
    for (int i = 0; i < events.size(); ++i) {
        const EffectiveEvent &e = events.at(i);
        if (type == 0 ? !scored.contains(e.channel) : e.channel != type) continue;
        const QPair<qint64, int> at(e.endMs, i);
        if (forward ? !(from < at) : !(at < from)) continue;
        if (best < 0) {
            best = i;
            continue;
        }
        const QPair<qint64, int> b(events.at(best).endMs, best);
        if (forward ? at < b : b < at) best = i;
    }
    return best;
}

int countOf(const QList<EffectiveEvent> &events, ChannelID type)
{
    const QList<ChannelID> scored = scoredChannels();
    int n = 0;
    for (const EffectiveEvent &e : events) {
        if (e.origin == Origin::Removed || e.excluded) continue;
        if (type == 0 ? scored.contains(e.channel) : e.channel == type) ++n;
    }
    return n;
}

// ---- on real sessions and days

SessionKey keyOf(Session *s)
{
    SessionKey k;
    Machine *m = s ? s->machine() : nullptr;
    if (m) k.profileId = m->getProfileId();
    if (m) k.serial = m->serial();
    if (s) k.session = s->session();
    return k;
}

void loadSummary(Session *s)
{
    QHash<ChannelID, int> delta;
    qint64 excludedMs = 0;
    int notFound = 0;
    const SessionKey key = keyOf(s);
    // most sessions have none: no query for them
    const bool has = ManualScoringRepository::hasScoring(key) && ManualScoringRepository::loadSummary(key, delta, excludedMs, notFound);
    s->setManualScoring(delta, excludedMs, notFound, has);
}

Result resultFor(Session *s)
{
    const QList<Edit> edits = ManualScoringRepository::editsForSession(keyOf(s));
    // the base: a device's events, or on a sleep screener the analysis' own, each as the scored type
    // it would be on a CPAP (doctor 2026-10-23)
    const bool screener = isScreenerSession(s);
    QList<QPair<ChannelID, ChannelID>> sources;   // stored channel → scored channel
    if (screener) {
        sources = { { AN_ObstructiveApnea, CPAP_Obstructive }, { AN_CentralApnea, CPAP_ClearAirway }, { AN_Apnea, CPAP_Apnea },
                    { AN_Hypopnea, CPAP_Hypopnea }, { AN_ObstructiveHypopnea, CPAP_ObstructiveHypopnea },
                    { AN_CentralHypopnea, CPAP_CentralHypopnea }, { AN_RERA, CPAP_RERA } };
    } else {
        for (ChannelID code : countedChannels()) sources.append({ code, code });
    }
    // the base events are needed: load those channels if they are not all in memory
    // (nothing loaded, or the analysis holds only some channels)
    QSet<ChannelID> wanted;
    for (const auto &src : sources) wanted.insert(src.first);
    const bool wasEmpty = s->eventlist.isEmpty() && !s->eventsLoaded();
    bool missing = wasEmpty || s->partialEvents();
    if (screener && !wasEmpty) {
        for (ChannelID c : wanted) missing = missing || (!s->eventlist.contains(c) && s->m_availableChannels.contains(c));
    }
    if (missing && s->sessionRowId() > 0) s->LoadEventsFromDatabase(wanted);
    QList<DeviceEvent> device;
    for (const auto &src : sources) {
        for (EventList *el : s->eventlist.value(src.first)) {
            for (quint32 i = 0; i < el->count(); ++i) device.append({ src.second, el->time(i), double(el->data(i)) });
        }
    }
    if (wasEmpty) s->TrashEvents();

    // the time counted: the mask-on slices, or the whole session (device time, like the events)
    QList<QPair<qint64, qint64>> spans;
    for (const SessionSlice &slice : s->m_slices) {
        if (slice.status == MaskOn) spans.append({ slice.start, slice.end });
    }
    if (spans.isEmpty()) spans.append({ s->realFirst(), s->realLast() });
    Result r = apply(device, edits, spans);
    r.baseIsAnalysis = screener;
    for (EffectiveEvent &e : r.events) e.screener = screener;

    // shown on the graphs with the device's time correction
    const qint64 c = s->correctionMs();
    for (EffectiveEvent &e : r.events) {
        e.endMs += c;
        e.originalEndMs += c;
    }
    for (auto &span : r.excludedSpans) {
        span.first += c;
        span.second += c;
    }
    for (ExcludeEdit &x : r.excludeEdits) {
        x.startMs += c;
        x.endMs += c;
    }
    for (MarkEdit &m : r.markEdits) {
        m.startMs += c;
        m.endMs += c;
    }
    for (auto &span : r.keptSpans) {
        span.first += c;
        span.second += c;
    }
    for (auto &span : r.flowLimitedSpans) {
        span.first += c;
        span.second += c;
    }
    return r;
}

void refresh(Session *s)
{
    const SessionKey key = keyOf(s);
    // marks (flow limitation) and «Не артефакт» change no count, nor does anything on an oximeter's
    // session: such a session is not corrected by hand
    bool counts = false;
    if ((s->type() == MT_CPAP || isScreenerSession(s)) && ManualScoringRepository::hasScoring(key)) {
        for (const Edit &e : ManualScoringRepository::editsForSession(key)) {
            counts = counts || (e.kind != Kind::Mark && e.kind != Kind::Keep && e.kind != Kind::Desat && e.kind != Kind::RemoveDesat && e.kind != Kind::OxiExclude);
        }
    }
    if (!counts) {
        ManualScoringRepository::removeSummary(key);
        s->setManualScoring({}, 0, 0, false);
        return;
    }
    const Result r = resultFor(s);
    ManualScoringRepository::storeSummary(key, r);
    s->setManualScoring(r.delta, r.excludedMs, int(r.notFound.size()), true);
}

bool addEdit(Session *s, Edit edit)
{
    edit.key = keyOf(s);
    // made on the graphs, which show the device time plus its correction: stored in device time
    const qint64 c = s->correctionMs();
    edit.startMs -= c;
    edit.endMs -= c;
    if (ManualScoringRepository::add(edit) == 0) return false;
    refresh(s);
    return true;
}

bool addEdits(Session *s, QList<Edit> edits)
{
    const SessionKey key = keyOf(s);
    const qint64 c = s->correctionMs();
    bool ok = true;
    for (Edit &edit : edits) {
        edit.key = key;
        edit.startMs -= c;
        edit.endMs -= c;
        ok = ManualScoringRepository::add(edit) != 0 && ok;
    }
    refresh(s);
    return ok;
}

bool applyBulk(Session *s, const BulkPlan &plan)
{
    QSqlDatabase db = DatabaseManager::instance().database();
    const bool tx = db.transaction();
    const SessionKey key = keyOf(s);
    const qint64 c = s->correctionMs();
    bool ok = true;
    for (qint64 id : plan.undo) ok = ManualScoringRepository::remove(id) && ok;
    for (Edit edit : plan.add) {
        edit.key = key;
        edit.startMs -= c;
        edit.endMs -= c;
        ok = ManualScoringRepository::add(edit) != 0 && ok;
    }
    if (tx) {
        if (ok) ok = db.commit();
        else db.rollback();
    }
    if (!ok) ManualScoringRepository::remove(-1);   // the cache may hold what was rolled back
    refresh(s);
    return ok;
}

bool removeEdit(Session *s, qint64 id)
{
    if (!ManualScoringRepository::remove(id)) return false;
    refresh(s);
    return true;
}

namespace {
//! An excluded stretch moved to startMs–endMs (graph time): stored with every session it touches now,
//! and no longer with those it left (unless it touches none, then it stays where it was).
bool moveStretch(Day *day, const Edit &target, qint64 targetC, qint64 startMs, qint64 endMs)
{
    // a flow limitation mark lives on the CPAP's sessions, «Артефакт» / «Не артефакт» on the oximeter's too
    QList<Session *> touched;
    for (Session *s : day->sessions) {
        const bool takes = target.kind == Kind::Mark ? s->type() == MT_CPAP && s->enabled() : isStretchSession(s);
        if (takes && startMs < s->last() && endMs > s->first()) touched.append(s);   // first/last: graph time
    }
    bool ok = true;
    for (Session *s : day->sessions) {
        const qint64 c = s->correctionMs();
        bool stored = false, changed = false;
        for (const Edit &e : ManualScoringRepository::editsForSession(keyOf(s))) {
            // its copies, in graph time (each session's own clock correction)
            const bool same = e.id == target.id
                              || (e.startMs + c == target.startMs + targetC && e.endMs + c == target.endMs + targetC);
            if (e.kind != target.kind || !same) continue;
            stored = true;
            changed = true;
            if (touched.isEmpty() || touched.contains(s)) ok = ManualScoringRepository::update(e.id, startMs - c, endMs - c) && ok;
            else ok = ManualScoringRepository::remove(e.id) && ok;
        }
        if (!stored && touched.contains(s)) {
            Edit e = target;
            e.id = 0;
            e.key = keyOf(s);
            e.startMs = startMs - c;
            e.endMs = endMs - c;
            e.createdAt = QDateTime();
            ok = ManualScoringRepository::add(e) != 0 && ok;
            changed = true;
        }
        if (changed) refresh(s);
    }
    return ok;
}
} // namespace

bool resizeEvent(Session *s, const EffectiveEvent &ev, qint64 startMs, qint64 endMs)
{
    if (ev.origin == Origin::Added || ev.origin == Origin::Removed || endMs - startMs < 1000) return false;
    const qint64 c = s->correctionMs();
    if (ev.resizeEditId > 0) {   // dragged before: the same edit
        if (!ManualScoringRepository::update(ev.resizeEditId, startMs - c, endMs - c)) return false;
        refresh(s);
        return true;
    }
    Edit e;
    e.kind = Kind::Resize;
    e.channel = ev.originalChannel;
    e.startMs = startMs;
    e.endMs = endMs;
    e.matchEndMs = ev.originalEndMs - c;   // device time already: addEdit shifts only the bounds
    return addEdit(s, e);
}

bool updateEdit(Day *day, qint64 id, qint64 startMs, qint64 endMs)
{
    if (!day || endMs - startMs < 1000) return false;
    Edit target;
    qint64 targetC = 0;
    bool found = false;
    for (Session *s : day->sessions) {
        for (const Edit &e : ManualScoringRepository::editsForSession(keyOf(s))) {
            if (e.id == id) {
                target = e;
                targetC = s->correctionMs();
                found = true;
            }
        }
    }
    const bool stretch = target.kind == Kind::Exclude || target.kind == Kind::Mark || target.kind == Kind::Keep;
    if (!found || (target.kind != Kind::Add && !stretch)) return false;
    if (stretch) return moveStretch(day, target, targetC, startMs, endMs);
    bool ok = true;
    for (Session *s : day->sessions) {
        bool changed = false;
        const qint64 c = s->correctionMs();
        for (const Edit &e : ManualScoringRepository::editsForSession(keyOf(s))) {
            const bool same = e.id == id
                              || (target.kind == Kind::Exclude && e.kind == Kind::Exclude && e.startMs == target.startMs
                                  && e.endMs == target.endMs);
            if (!same) continue;
            ok = ManualScoringRepository::update(e.id, startMs - c, endMs - c) && ok;
            changed = true;
        }
        if (changed) refresh(s);
    }
    return ok;
}

bool undoEdit(Day *day, qint64 id)
{
    // find the edit
    Edit target;
    qint64 targetC = 0;
    bool found = false;
    for (Session *s : day->sessions) {
        for (const Edit &e : ManualScoringRepository::editsForSession(keyOf(s))) {
            if (e.id == id) {
                target = e;
                targetC = s->correctionMs();
                found = true;
            }
        }
    }
    if (!found) return false;
    for (Session *s : day->sessions) {
        bool changed = false;
        const qint64 c = s->correctionMs();
        for (const Edit &e : ManualScoringRepository::editsForSession(keyOf(s))) {
            // a stretch (excluded, marked, «не артефакт») is stored once per session it touches, each in
            // its own device time: all copies go
            const bool stretch = target.kind == Kind::Exclude || target.kind == Kind::Mark || target.kind == Kind::Keep || target.kind == Kind::OxiExclude
                                 || target.kind == Kind::Desat;
            const bool same = e.id == id
                              || (stretch && e.kind == target.kind && e.startMs + c == target.startMs + targetC
                                  && e.endMs + c == target.endMs + targetC);
            if (same) changed = ManualScoringRepository::remove(e.id) || changed;
        }
        if (changed) refresh(s);
    }
    return true;
}

bool retypeEdit(Day *day, qint64 id, ChannelID newChannel)
{
    if (!day || !newChannel) return false;
    for (Session *s : day->sessions) {
        for (const Edit &e : ManualScoringRepository::editsForSession(keyOf(s))) {
            if (e.id != id) continue;
            if (e.kind != Kind::Add || !ManualScoringRepository::updateChannel(id, newChannel)) return false;
            refresh(s);
            return true;
        }
    }
    return false;
}

bool isScreenerSession(Session *s)
{
    if (!s || s->type() == MT_CPAP) return false;
    const ChannelID nasalFlow = schema::channel[QStringLiteral("NasalFlow")].id();
    return nasalFlow != 0 && (s->eventlist.contains(nasalFlow) || s->m_availableChannels.contains(nasalFlow));
}

Session *sessionForEdit(Day *day, qint64 t, bool nasalFlow)
{
    if (!day) return nullptr;
    auto covers = [t](Session *s) { return t >= s->first() && t <= s->last(); };
    auto nearest = [t](const QList<Session *> &list) {
        Session *best = nullptr;
        qint64 bestGap = std::numeric_limits<qint64>::max();
        for (Session *s : list) {
            const qint64 gap = t < s->first() ? s->first() - t : (t > s->last() ? t - s->last() : 0);
            if (gap < bestGap) {
                best = s;
                bestGap = gap;
            }
        }
        return best;
    };
    QList<Session *> cpap, screener;
    for (Session *s : day->sessions) {
        if (!s->enabled()) continue;
        if (s->type() == MT_CPAP) cpap.append(s);
        else if (isScreenerSession(s)) screener.append(s);
    }
    for (Session *s : cpap) {
        if (covers(s)) return s;   // under the mask the CPAP's flow scores
    }
    if (!screener.isEmpty() && (nasalFlow || cpap.isEmpty())) {
        for (Session *s : screener) {
            if (covers(s)) return s;
        }
        if (cpap.isEmpty()) return nearest(screener);
    }
    return nearest(cpap);
}

ScreenerIndex screenerIndex(Day *day, double analysedSeconds)
{
    ScreenerIndex out;
    if (!day || analysedSeconds <= 0) return out;
    const QVector<ChannelID> *ahi = ahiChannelGroup(AllAhiChannels);
    int base = 0;
    qint64 excludedMs = 0;
    bool any = false;
    for (Session *s : day->sessions) {
        if (!s->enabled() || !isScreenerSession(s)) continue;
        any = true;
        const Result r = resultFor(s);
        excludedMs += r.excludedMs;
        for (const EffectiveEvent &e : r.events) {
            if (!ahi->contains(e.originalChannel) && !ahi->contains(e.channel)) continue;
            if (e.origin != Origin::Added && ahi->contains(e.originalChannel)) ++base;
            if (e.origin != Origin::Removed && !e.excluded && ahi->contains(e.channel)) ++out.events;
        }
    }
    if (!any) return out;
    out.hours = qMax(0.0, analysedSeconds - excludedMs / 1000.0) / 3600.0;
    out.analysisRei = base / (analysedSeconds / 3600.0);
    out.rei = out.hours > 0 ? out.events / out.hours : 0;
    out.valid = true;
    return out;
}

ScreenerIndex screenerIndex(Day *day)
{
    double seconds = 0;
    for (Session *s : day ? day->sessions : QList<Session *>()) {
        if (s->enabled() && isScreenerSession(s)) seconds += analysis::SessionStamp::read(s).flowSeconds;
    }
    return screenerIndex(day, seconds);
}

qint64 desatEditFor(Day *day, qint64 start, qint64 end)
{
    constexpr qint64 kSlackMs = 1500;   // a sample either side
    qint64 id = 0, span = std::numeric_limits<qint64>::max();
    for (Session *s : day->sessions) {
        const qint64 c = s->correctionMs();
        for (const Edit &e : ManualScoringRepository::editsForSession(keyOf(s))) {
            if (e.kind != Kind::Desat || e.startMs + c > start + kSlackMs || e.endMs + c < end - kSlackMs) continue;
            if (e.endMs - e.startMs < span) {
                span = e.endMs - e.startMs;
                id = e.id;
            }
        }
    }
    return id;
}

UnderCpap screenerUnderCpap(Day *day, ChannelID code)
{
    UnderCpap u;
    QVector<QPair<qint64, qint64>> cpap;
    for (Session *s : day->sessions) {
        if (s->enabled() && s->type() == MT_CPAP) cpap.append({ s->first(), s->last() });
    }
    if (cpap.isEmpty()) return u;
    for (Session *s : day->sessions) {
        if (!s->enabled() || s->type() == MT_CPAP) continue;
        const qint64 shift = s->correctionMs();
        for (EventList *el : s->eventlist.value(code)) {
            for (quint32 i = 0; i < el->count(); ++i) {
                const qint64 t = el->time(i) + shift;
                for (const auto &c : cpap) {
                    if (t >= c.first && t <= c.second) {
                        ++u.events;
                        u.seconds += el->data(i);
                        break;
                    }
                }
            }
        }
    }
    return u;
}

Session *sessionOfKind(Day *day, qint64 t, bool screener)
{
    Session *best = nullptr;
    qint64 bestGap = std::numeric_limits<qint64>::max();
    for (Session *s : day ? day->sessions : QList<Session *>()) {
        if (!s->enabled() || (screener ? !isScreenerSession(s) : s->type() != MT_CPAP)) continue;
        const qint64 gap = t < s->first() ? s->first() - t : (t > s->last() ? t - s->last() : 0);
        if (gap < bestGap) {
            best = s;
            bestGap = gap;
        }
    }
    return best;
}

bool hasBreathingEdits(Day *day)
{
    for (Session *s : day ? day->sessions : QList<Session *>()) {
        if (!s->enabled() || !isScreenerSession(s)) continue;
        for (const Edit &e : ManualScoringRepository::editsForSession(keyOf(s))) {
            if (e.kind != Kind::Keep && e.kind != Kind::Desat && e.kind != Kind::RemoveDesat && e.kind != Kind::OxiExclude && e.kind != Kind::Mark) return true;
        }
    }
    return false;
}

qint64 flowLimitedMs(Day *day)
{
    qint64 ms = 0;
    if (!day) return ms;
    for (Session *s : day->sessions) {
        if (s->type() == MT_CPAP && s->enabled() && ManualScoringRepository::hasScoring(keyOf(s))) ms += resultFor(s).flowLimitedMs;
    }
    return ms;
}

bool hasEdits(Day *day)
{
    if (!day) return false;
    for (Session *s : day->sessions) {
        if (isStretchSession(s) && ManualScoringRepository::hasScoring(keyOf(s))) return true;   // oximeter stretches too
    }
    return false;
}

void storeDaySummary(Day *day)
{
    Machine *cpap = day ? day->machine(MT_CPAP) : nullptr;
    if (cpap && cpap->getProfileId() > 0) DailySummaryRepository().calculateAndStoreFromDay(day, cpap->getProfileId());
}

void clearDay(Day *day)
{
    for (Session *s : day->sessions) {
        ManualScoringRepository::removeAllForSession(keyOf(s));
        refresh(s);
    }
}

QList<QDate> clearAll(Profile *profile)
{
    QList<QDate> cleared;
    if (!profile) return cleared;
    for (auto it = profile->daylist.cbegin(); it != profile->daylist.cend(); ++it) {
        // a switched-off session's edits too: they would come back with it
        const auto &sessions = it.value()->sessions;
        const bool scored = std::any_of(sessions.cbegin(), sessions.cend(),
                                        [](Session *s) { return ManualScoringRepository::hasScoring(keyOf(s)); });
        if (!scored) continue;
        clearDay(it.value());
        storeDaySummary(it.value());
        cleared << it.key();
    }
    return cleared;
}

int markCount(Day *day)
{
    if (!day) return 0;
    QSet<QPair<qint64, qint64>> stretches;   // a stretch over two sessions is stored on each
    for (Session *s : day->sessions) {
        for (const Edit &e : ManualScoringRepository::editsForSession(keyOf(s))) {
            if (e.kind == Kind::Mark) stretches.insert({ e.startMs, e.endMs });
        }
    }
    return int(stretches.size());
}

int removeAllMarks(Day *day)
{
    const int count = markCount(day);
    if (!day) return count;
    for (Session *s : day->sessions) {
        for (const Edit &e : ManualScoringRepository::editsForSession(keyOf(s))) {
            if (e.kind == Kind::Mark) removeEdit(s, e.id);
        }
    }
    return count;
}

} // namespace ManualScoring

namespace ManualScoring {

bool isStretchSession(Session *s)
{
    return s && s->enabled() && (s->type() == MT_CPAP || s->type() == MT_OXIMETER);
}

analysis::OxiOverrides oximetryOverrides(const QList<QPair<QList<Edit>, qint64>> &sessions)
{
    analysis::OxiOverrides o;
    QSet<QPair<qint64, qint64>> excluded, kept, desats;
    QSet<qint64> removed;
    for (const auto &s : sessions) {
        for (const Edit &e : s.first) {
            // desaturations scored by hand on SpO2 (doctor 2026-10-23), in graph time
            if (e.kind == Kind::Desat) {
                const QPair<qint64, qint64> span(e.startMs + s.second, e.endMs + s.second);
                if (!desats.contains(span)) {
                    desats.insert(span);
                    o.addDesat.append(analysis::Span { span.first, span.second, 0 });
                }
                continue;
            }
            if (e.kind == Kind::RemoveDesat) {
                if (!removed.contains(e.endMs + s.second)) {
                    removed.insert(e.endMs + s.second);
                    o.removeDesat.append(e.endMs + s.second);
                }
                continue;
            }
            if (e.kind != Kind::Exclude && e.kind != Kind::OxiExclude && e.kind != Kind::Keep) continue;
            const QPair<qint64, qint64> span(e.startMs + s.second, e.endMs + s.second);
            QSet<QPair<qint64, qint64>> &seen = e.kind == Kind::Keep ? kept : excluded;
            if (seen.contains(span)) continue;
            seen.insert(span);
            (e.kind == Kind::Keep ? o.keep : o.exclude).append(analysis::Span { span.first, span.second, 0 });
        }
    }
    return o;
}

analysis::OxiOverrides oximetryOverrides(Day *day)
{
    QList<QPair<QList<Edit>, qint64>> sessions;
    if (day) {
        for (Session *s : day->sessions) {
            if (isStretchSession(s)) sessions.append({ ManualScoringRepository::editsForSession(keyOf(s)), s->correctionMs() });
        }
    }
    return oximetryOverrides(sessions);
}

} // namespace ManualScoring
