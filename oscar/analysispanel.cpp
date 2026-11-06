/* Sleep Analysis Panel
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "analysispanel.h"
#include "analysismark.h"
#include "helptips.h"
#include "SleepLib/profiles.h"

#include <QApplication>
#include <QCheckBox>
#include <QDateTime>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMap>
#include <QMenu>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "Graphs/gAnalysisCharts.h"
#include "SleepLib/day.h"
#include "SleepLib/machine_common.h"
#include "SleepLib/oximetry_summary.h"
#include "SleepLib/schema.h"

using namespace analysis;

namespace {

constexpr int kArtifactRole = Qt::UserRole + 20;   // an item of the oximeter artefacts
const QString kTable = QStringLiteral("<table cellspacing=0 cellpadding=1 border=0 width='100%'>");

QString number(double v, int decimals = 1)
{
    return QString::number(v, 'f', decimals);
}

// Events per hour, or a dash without hours.
QString perHour(double count, double hours)
{
    return hours > 0 ? number(count / hours) : QStringLiteral("&mdash;");
}

QString row(const QString &label, const QString &value)
{
    return QStringLiteral("<tr><td>%1</td><td align=right>%2</td></tr>").arg(label, value);
}

QString row3(const QString &label, const QString &device, const QString &analysisValue)
{
    // fixed widths: the columns keep their place from one table to the next
    return QStringLiteral("<tr><td>%1</td><td align=right width=22%>%2</td><td align=right width=22%>%3</td></tr>").arg(label, device, analysisValue);
}

QString wide(const QString &text)
{
    return QStringLiteral("<tr><td colspan=3>%1</td></tr>").arg(text);
}

QString clock(qint64 t)
{
    return QDateTime::fromMSecsSinceEpoch(t).toString(QStringLiteral("HH:mm:ss"));
}

QString eventLabel(RespEvent type)
{
    switch (type) {
    case RespEvent::ObstructiveApnea: return QStringLiteral("OA");
    case RespEvent::CentralApnea: return QStringLiteral("CA");
    case RespEvent::Apnea: return QStringLiteral("A");
    case RespEvent::ObstructiveHypopnea: return QStringLiteral("OH");
    case RespEvent::CentralHypopnea: return QStringLiteral("CH");
    case RespEvent::Hypopnea: return QStringLiteral("H");
    case RespEvent::Rera: break;
    }
    return QStringLiteral("RERA");
}

// The author's classification of the index
constexpr double kGlasgowClean = 0.2, kGlasgowSerious = 3.0;
constexpr double kAirwayLabModerate = 1.0, kAirwayLabSignificant = 2.0;   // airwaylab.app/about/glasgow-index

// The Glasgow Index (DaveSkvn's), original and adapted, with its nine signs.
QString glasgowHtml(const DayResult &r, bool adapted)
{
    const QString dash = QStringLiteral("&mdash;");
    auto value = [&dash](double v) { return std::isnan(v) ? dash : number(v, 2); };
    if (!r.flScored) {
        return QStringLiteral("<p><b>%1</b>: &mdash; <font size=-1>%2</font></p>")
            .arg(AnalysisPanel::tr("Glasgow Index"), r.screener ? AnalysisPanel::tr("Not computed: not scored from a nasal cannula.")
                                                               : AnalysisPanel::tr("Not computed: the flow is recorded below 10 Hz."));
    }
    // the original index; the adapted one beside it only when asked for (Preferences → Analysis)
    auto line = [adapted](const QString &label, const QString &a, const QString &b) {
        return adapted ? row3(label, a, b) : row(label, a);
    };
    QString html = kTable;
    if (adapted) {
        html += QStringLiteral("<tr><td><b>%1</b></td><td align=right>%2</td><td align=right>%3</td></tr>")
                    .arg(HelpTips::term(AnalysisPanel::tr("Glasgow Index"), QStringLiteral("glasgow")), AnalysisPanel::tr("original"),
                         HelpTips::term(AnalysisPanel::tr("adapted"), QStringLiteral("glasgow_adapted")));
    } else {
        html += wide(QStringLiteral("<b>%1</b>").arg(HelpTips::term(AnalysisPanel::tr("Glasgow Index"), QStringLiteral("glasgow"))));
    }
    // graded in colour, as the oximetry's figures are
    const double index = r.glasgow.index();
    const QString graded = std::isnan(index) ? value(index)
        : QStringLiteral("%1 <b style='color:%2'>%3</b>").arg(value(index), QLatin1String(index <= kGlasgowClean ? "#2e7d32" : index < kGlasgowSerious ? "#ef6c00" : "#c62828"),
                                                             AnalysisPanel::glasgowGradeWord(index).toHtmlEscaped());
    html += line(AnalysisPanel::tr("Index"), graded, value(r.glasgowAdapted.index()));
    if (!std::isnan(index)) {
        // the second classification, AirwayLab's (doctor 2026-11-05)
        html += line(AnalysisPanel::tr("AirwayLab"),
                     QStringLiteral("<b style='color:%1'>%2</b>").arg(QLatin1String(index < kAirwayLabModerate ? "#2e7d32" : index <= kAirwayLabSignificant ? "#ef6c00" : "#c62828"),
                                                                     AnalysisPanel::airwayLabGradeWord(index).toHtmlEscaped()),
                     QString());
    }
    if (!r.glasgow.isEmpty() || !r.glasgowAdapted.isEmpty()) {
        static const char *const kGlasgowKeys[GiComponentCount] = { "gi_skew", "gi_spike", "gi_flattop", "gi_topheavy",
            "gi_multipeak", "gi_nopause", "gi_inspirrate", "gi_multibreath", "gi_ampvar" };
        const QString names[GiComponentCount] = {
            AnalysisPanel::tr("Skew"), AnalysisPanel::tr("Spike"), AnalysisPanel::tr("Flat top"),
            AnalysisPanel::tr("Top heavy (not in the sum)"), AnalysisPanel::tr("Double peak"), AnalysisPanel::tr("No pause"),
            AnalysisPanel::tr("Inspiration rate"), AnalysisPanel::tr("Double inspiration"), AnalysisPanel::tr("Variable amplitude"),
        };
        for (int k = 0; k < GiComponentCount; ++k) {
            html += line(QStringLiteral("<font size=-1>&nbsp;&nbsp;%1</font>").arg(HelpTips::term(names[k], QLatin1String(kGlasgowKeys[k]))),
                         QStringLiteral("<font size=-1>%1</font>").arg(value(r.glasgow.fraction(GlasgowComponent(k)))),
                         QStringLiteral("<font size=-1>%1</font>").arg(value(r.glasgowAdapted.fraction(GlasgowComponent(k)))));
        }
    }
    html += QStringLiteral("</table>");
    if (r.flowRateHz > 0 && r.flowRateHz < 20) {
        html += QStringLiteral("<p><font size=-1><b>%1</b></font></p>").arg(
            AnalysisPanel::tr("Less reliable here: the flow is recorded at %1 Hz, the method was made for 25 Hz.").arg(r.flowRateHz));
    }
    html += QStringLiteral("<p><font size=-1>%1</font></p>").arg(
        AnalysisPanel::tr("Author's classification: 0–0.2 clean breathing, about 3 serious problems. Experimental, not reviewed by physicians."));
    html += QStringLiteral("<p><font size=-1>%1</font></p>").arg(
        AnalysisPanel::tr("AirwayLab classification: below 1.0 low, 1.0–2.0 moderate, above 2.0 significant flow limitation."));
    return html;
}

} // namespace

QString AnalysisPanel::disclaimer()
{
    return tr("Experimental analysis for self-review. It is not a medical diagnosis; discuss therapy changes with your clinician.");
}

QString AnalysisPanel::duration(qint64 ms)
{
    const qint64 s = (ms + 500) / 1000;
    if (s >= 3600) return QStringLiteral("%1h %2m").arg(s / 3600).arg((s % 3600) / 60, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1m %2s").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

QString AnalysisPanel::therapyDuration(double hours)
{
    const qint64 minutes = qRound64(hours * 60);
    return tr("%1 h %2 min").arg(minutes / 60).arg(minutes % 60);
}

QString AnalysisPanel::glasgowGradeWord(double index)
{
    if (index <= kGlasgowClean) return tr("clean");
    return index < kGlasgowSerious ? tr("some problems") : tr("serious problems");
}

QString AnalysisPanel::airwayLabGradeWord(double index)
{
    if (index < kAirwayLabModerate) return tr("low flow limitation");
    return index <= kAirwayLabSignificant ? tr("moderate flow limitation") : tr("significant flow limitation");
}

QString AnalysisPanel::offset(qint64 ms)
{
    const qint64 s = (std::llabs(ms) + 500) / 1000;
    return QStringLiteral("%1%2:%3:%4").arg(ms < 0 ? QStringLiteral("-") : QStringLiteral("+"))
        .arg(s / 3600).arg((s % 3600) / 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'));
}

QString AnalysisPanel::sidebarHtml(Day *day, const DayResult &r, const QString &oxiSource,
                                   const QList<double> &spo2Thresholds, bool showGlasgowAdapted, bool showGlasgow)
{
    QString html;
    html += QStringLiteral("<p><i><font size=-1>%1</font></i></p>").arg(disclaimer().toHtmlEscaped());

    // --- breathing: the device next to the analysis
    const double analysisHours = r.flowSeconds / 3600.0;
    if (r.hasFlow) {
        const double deviceHours = day ? day->hours(MT_CPAP) : 0;
        auto dev = [day](ChannelID code) { return day ? double(day->count(code)) : 0.0; };
        const double devApneas = dev(CPAP_Obstructive) + dev(CPAP_ClearAirway) + dev(CPAP_Apnea) + dev(CPAP_AllApnea);
        const double devHypopneas = dev(CPAP_Hypopnea) + dev(CPAP_ObstructiveHypopnea) + dev(CPAP_CentralHypopnea);
        const int oa = r.count(RespEvent::ObstructiveApnea), ca = r.count(RespEvent::CentralApnea), a = r.count(RespEvent::Apnea);
        const int oh = r.count(RespEvent::ObstructiveHypopnea), ch = r.count(RespEvent::CentralHypopnea), h = r.count(RespEvent::Hypopnea);

        html += kTable;
        if (r.screener) {
            // a sleep screener's night: no device to compare with, apneas not classified, the index an REI
            html += QStringLiteral("<tr><td></td><td align=right><b>%1</b></td></tr>").arg(tr("Analysis"));
            html += row(HelpTips::term(tr("REI"), QStringLiteral("rei")), perHour(r.apneas.size() + r.hypopneas.size(), analysisHours));
            html += row(HelpTips::term(tr("Apneas /h"), QStringLiteral("all_apnea")), perHour(r.apneas.size(), analysisHours));
            html += row(HelpTips::term(tr("Hypopneas /h"), QStringLiteral("hi")), perHour(r.hypopneas.size(), analysisHours));
            html += row(HelpTips::term(tr("RERA /h"), QStringLiteral("rera")), perHour(r.reras.size(), analysisHours));
            html += row(HelpTips::term(tr("Periodic breathing, % time"), QStringLiteral("csr")),
                        r.flowSeconds > 0 ? number(100.0 * r.pbSeconds / r.flowSeconds) : QStringLiteral("&mdash;"));
            html += row(tr("Recording duration"), therapyDuration(analysisHours));
        } else {
            html += QStringLiteral("<tr><td></td><td align=right><b>%1</b></td><td align=right><b>%2</b></td></tr>")
                        .arg(tr("Device"), tr("Analysis"));
            html += row3(HelpTips::term(tr("AHI"), QStringLiteral("an_ahi")), day ? number(day->calcAHI()) : QStringLiteral("&mdash;"), perHour(r.apneas.size() + r.hypopneas.size(), analysisHours));
            html += row3(HelpTips::term(tr("Apneas /h"), QStringLiteral("all_apnea")), perHour(devApneas, deviceHours), perHour(r.apneas.size(), analysisHours));
            html += row3(QStringLiteral("&nbsp;&nbsp;OA &middot; CA &middot; A"),
                         QStringLiteral("%1 &middot; %2 &middot; %3").arg(dev(CPAP_Obstructive)).arg(dev(CPAP_ClearAirway)).arg(dev(CPAP_Apnea) + dev(CPAP_AllApnea)),
                         QStringLiteral("%1 &middot; %2 &middot; %3").arg(oa).arg(ca).arg(a));
            html += row3(HelpTips::term(tr("Hypopneas /h"), QStringLiteral("hi")), perHour(devHypopneas, deviceHours), perHour(r.hypopneas.size(), analysisHours));
            html += row3(QStringLiteral("&nbsp;&nbsp;OH &middot; CH &middot; H"),
                         QStringLiteral("%1 &middot; %2 &middot; %3").arg(dev(CPAP_ObstructiveHypopnea)).arg(dev(CPAP_CentralHypopnea)).arg(dev(CPAP_Hypopnea)),
                         QStringLiteral("%1 &middot; %2 &middot; %3").arg(oh).arg(ch).arg(h));
            const bool deviceRera = day && day->channelExists(CPAP_RERA);
            html += row3(HelpTips::term(tr("RERA /h"), QStringLiteral("rera")), deviceRera ? perHour(dev(CPAP_RERA), deviceHours) : QStringLiteral("&mdash;"),
                         perHour(r.reras.size(), analysisHours));
            const bool deviceFl = day && day->channelExists(CPAP_FlowLimit);
            html += row3(HelpTips::term(tr("Flow limitation, % time"), QStringLiteral("fl_time")), deviceFl ? number(day->calcPON(CPAP_FlowLimit)) : QStringLiteral("&mdash;"),
                         r.flScored && r.flDenominator() > 0 ? number(100.0 * r.flSeconds / r.flDenominator()) : QStringLiteral("&mdash;"));
            const bool devicePb = day && (day->channelExists(CPAP_CSR) || day->channelExists(CPAP_PB));
            html += row3(HelpTips::term(tr("Periodic breathing, % time"), QStringLiteral("csr")),
                         devicePb ? number(day->calcPON(CPAP_CSR) + day->calcPON(CPAP_PB)) : QStringLiteral("&mdash;"),
                         r.flowSeconds > 0 ? number(100.0 * r.pbSeconds / r.flowSeconds) : QStringLiteral("&mdash;"));
            html += row3(tr("Therapy duration"), therapyDuration(deviceHours), therapyDuration(analysisHours));
        }
        html += QStringLiteral("</table>");

        // flow limitation and the Glasgow Index: a block of their own, a gap above it (doctor 2026-11-05)
        const bool flSentence = r.flScored && r.flBreaths > 0;
        if (flSentence || showGlasgow) html += QStringLiteral("<p>&nbsp;</p>");
        if (flSentence) {
            // one sentence that ties the figures together: the time is the % above, the breaths are
            // more because single limited breaths count too (doctor 2026-10-09: "three numbers")
            const QString pct = r.flDenominator() > 0 ? number(100.0 * r.flSeconds / r.flDenominator()) : QStringLiteral("&mdash;");
            html += QStringLiteral("<p>%1</p>").arg(HelpTips::term(r.flLimitedBreaths >= 0
                ? tr("Flow limitation: %1 = %2% of the analysed time, longest run %3; %4% of single breaths look limited")
                      .arg(duration(1000LL * r.flSeconds), pct, duration(1000LL * r.flLongestSeconds),
                           number(100.0 * r.flLimitedBreaths / r.flBreaths, 0))
                : tr("Flow limitation: %1 = %2% of the analysed time, longest run %3")
                      .arg(duration(1000LL * r.flSeconds), pct, duration(1000LL * r.flLongestSeconds)),
                QStringLiteral("fl_time")));
        }
        if (showGlasgow) html += glasgowHtml(r, showGlasgowAdapted);

        // the rule line in bold, the three values on the next one
        html += QStringLiteral("<p><b>%1</b><br>%2 = %3 | %4 = %5 | %6 = %7</p>")
                    .arg(HelpTips::term(tr("Hypopnea index by rule"), QStringLiteral("hypopnea_rule")),
                         tr("AASM 3%").toHtmlEscaped(), perHour(r.hypopneasAasm3, analysisHours),
                         tr("CMS 4%").toHtmlEscaped(), perHour(r.hypopneasCms4, analysisHours),
                         tr("Flow only"), perHour(r.hypopneasFlowOnly, analysisHours));

        if (r.hasComparison) {
            const MatchResult &m = r.match;
            html += QStringLiteral("<p><b>%1</b></p>").arg(
                HelpTips::term(tr("Agreement with the device: %1% (matched %2, device only %3, analysis only %4, different type %5).")
                                   .arg(number(100.0 * m.agreement(), 0)).arg(m.matched.size()).arg(m.deviceOnly.size())
                                   .arg(m.analysisOnly.size()).arg(m.typeMismatch),
                               QStringLiteral("agreement"))
                + QStringLiteral(" <a href='analysis=differences'>%1</a>").arg(tr("Show differences")));
        }
    }

    // --- oximetry
    const OxiResult &o = r.oxi;
    if (r.hasOximetry) {
        const double oxiHours = o.spo2Seconds / 3600.0;
        html += kTable;
        html += wide(QStringLiteral("<b>%1</b>").arg(tr("Oximetry")));
        html += row(HelpTips::term(tr("SpO2 mean / nadir"), QStringLiteral("spo2")), QStringLiteral("%1 % / %2 %").arg(number(o.spo2Sum / qMax(1, o.spo2Seconds)))
                                                   .arg(number(o.spo2Nadir, 0)));
        html += row(HelpTips::term(tr("ODI 3% / 4%"), QStringLiteral("odi3")), QStringLiteral("%1 / %2").arg(perHour(o.countDesaturations(3), oxiHours),
                                                                       perHour(o.countDesaturations(4), oxiHours)));
        if (!o.desaturations.isEmpty()) {
            double depth = 0, ms = 0;
            for (const Desaturation &d : o.desaturations) {
                depth += d.depth();
                ms += d.end - d.start;
            }
            const int n = o.desaturations.size();
            html += row(tr("Mean desaturation"), QStringLiteral("%1 %, %2 s").arg(number(depth / n)).arg(number(ms / n / 1000.0, 0)));
        }
        if (!o.artifacts.isEmpty()) {
            // what was left out, and why
            html += row(HelpTips::term(tr("Excluded as artifact"), QStringLiteral("oxi_artifact")),
                        tr("%1 min (%n stretch(es))", nullptr, int(o.artifacts.size())).arg(number(o.artifactSeconds() / 60.0)));
            QMap<int, qint64> byReason;
            for (const OxiArtifact &a : o.artifacts) byReason[int(a.reason)] += a.end - a.start;
            QStringList parts;
            for (auto it = byReason.cbegin(); it != byReason.cend(); ++it) {
                parts << tr("%1: %2 min").arg(artifactReasonName(OxiArtifactReason(it.key())), number(it.value() / 60000.0));
            }
            html += wide(QStringLiteral("<small>%1</small>").arg(parts.join(QStringLiteral(", ")).toHtmlEscaped()));
        }
        html += QStringLiteral("</table>");

        // graded as on Braebon's MediOX report: the grade in its colour, the scale under it
        html += kTable;
        bool manualDesats = false;
        for (const Desaturation &d : o.desaturations) manualDesats = manualDesats || d.manual;
        // desaturations scored by hand on SpO2: the figures below include them
        html += wide(QStringLiteral("<b>%1</b>%2").arg(tr("Severity (MediOX scales)"),
                                                       manualDesats ? QStringLiteral(" ") + ManualMark::pill() : QString()));
        const auto graded = [&html](const QString &label, const QString &value, OxiGrade grade, const double (&bounds)[3]) {
            html += row(label, value + QStringLiteral(" ") + oxiGradeHtml(grade));
            html += wide(QStringLiteral("<small>%1</small>").arg(oxiGradeScaleHtml(bounds, grade)));
        };
        // MediOX scores desaturations of 4 % or more (its report: "4% oxygen desaturation") and its
        // burden index from the same ones
        if (oxiHours > 0) {
            const double odi = o.countDesaturations(4) / oxiHours;
            graded(HelpTips::term(tr("ODI 4%"), QStringLiteral("odi4")), number(odi), odiGrade(odi), kOdiGradeBounds);
        }
        const double hb = hypoxicBurden(o.desaturationArea(4), o.spo2Seconds);
        if (!std::isnan(hb)) {
            graded(HelpTips::term(tr("Hypoxic burden index (HBI)"), QStringLiteral("hypoxic_burden")),
                   QStringLiteral("%1 %&middot;min/h").arg(number(hb)), hypoxicBurdenGrade(hb), kHypoxicGradeBounds);
            // OSCAR's own figure from the oximeter alone: every desaturation
            html += row(tr("&nbsp;&nbsp;all desaturations"),
                        QStringLiteral("%1 %&middot;min/h").arg(number(hypoxicBurden(o.desaturationArea(), o.spo2Seconds))));
        }
        if (r.hasFlow) {   // a CPAP's or a screener's breathing events: part of the burden above
            html += row(tr("&nbsp;&nbsp;linked to breathing events"), analysisHours > 0
                        ? QStringLiteral("%1 %&middot;min/h").arg(number(r.linkedDesatArea / 60.0 / analysisHours)) : QStringLiteral("&mdash;"));
        }
        // Linz: every second's distance from 100 %, no desaturations to find (compares nights and devices)
        const double load = hypoxicLoad(o.spo2Hist);
        if (!std::isnan(load)) {
            html += row(HelpTips::term(tr("Hypoxic load (Linz)"), QStringLiteral("hypoxic_load")),
                        QStringLiteral("%1 %&middot;min/h").arg(number(load, 0)));
        }
        html += QStringLiteral("</table>");

        // time below each threshold, then in each range between them
        html += kTable;
        html += QStringLiteral("<tr><td><b>%1</b></td><td align=right><b>%2</b></td><td align=right><b>%3</b></td></tr>")
                    .arg(tr("SpO2"), tr("min"), tr("% time"));
        for (double t : spo2Thresholds) {
            const int s = o.spo2SecondsBelow(t);
            html += row3(tr("below %1 %").arg(t), number(s / 60.0), number(100.0 * s / qMax(1, o.spo2Seconds)));
        }
        html += QStringLiteral("</table>");
        if (!spo2Thresholds.isEmpty()) {
            // the ranges as the Overview's SpO2 chart names and counts them, highest first
            html += kTable;
            const QVector<gAnalysisChart::RangeShare> shares = gAnalysisChart::spo2RangeShares(o.spo2Hist, o.spo2Seconds, spo2Thresholds);
            for (auto it = shares.crbegin(); it != shares.crend(); ++it) {
                html += row3(it->name.toHtmlEscaped(), number(it->seconds / 60.0), number(it->percent));
            }
            html += QStringLiteral("</table>");
        }

        html += kTable;
        html += row(HelpTips::term(tr("Problem zones"), QStringLiteral("oxi_zones")), o.zones.isEmpty() ? tr("none")
                    : tr("%1, %2 (marked %3)").arg(o.zones.size()).arg(duration(1000LL * o.zoneSeconds(1)), duration(1000LL * o.zoneSeconds(2))));
        if (r.hasFlow) {   // a CPAP's or a screener's breathing events
            html += row(HelpTips::term(tr("Unexplained desaturations"), QStringLiteral("unexplained_desat")), QString::number(r.unexplained.size()));
        }
        html += row(tr("SpO2 source"), oxiSource.toHtmlEscaped() + (r.oxiScope == QLatin1String("cpap") ? tr(" (CPAP time only)") : QString()));
        html += QStringLiteral("</table>");
    }

    // --- pulse
    if (r.hasPulse) {
        const double pulseHours = o.pulseSeconds / 3600.0;
        html += kTable;
        html += wide(QStringLiteral("<b>%1</b>").arg(tr("Pulse")));
        html += row(tr("Mean / min / max"), QStringLiteral("%1 / %2 / %3").arg(number(o.pulseSum / qMax(1, o.pulseSeconds), 0))
                                                   .arg(number(o.pulseMin, 0), number(o.pulseMax, 0)));
        html += row(HelpTips::term(tr("Pulse rises /h"), QStringLiteral("pulse_change")), perHour(o.pulseRises.size(), pulseHours));
        if (r.dhrEvents > 0) {
            html += row(HelpTips::term(tr("Pulse response to events"), QStringLiteral("pulse_response")), tr("+%1 bpm (%2 events)").arg(number(r.dhrSum / r.dhrEvents)).arg(r.dhrEvents));
        }
        if (o.bradySeconds() > 0 || o.tachySeconds() > 0) {
            html += row(tr("Low / high pulse"), QStringLiteral("%1 / %2").arg(duration(1000LL * o.bradySeconds()), duration(1000LL * o.tachySeconds())));
        }
        html += QStringLiteral("</table>");
    }

    // --- notes
    QStringList notes;
    if (r.hasCpap && !r.hasFlow) {
        notes << (r.flowRateHz > 0 ? tr("Flow analysis unavailable (sample rate %1 Hz).").arg(number(r.flowRateHz))
                                   : tr("Flow analysis unavailable: no flow data."));
    }
    if (r.hasFlow) {
        switch (r.rule) {
        case HypopneaRule::Auto:
            notes << tr("Hypopneas: AASM 3% where the oximeter covers the event, flow only elsewhere (Auto).");
            break;
        case HypopneaRule::Aasm3:
            notes << tr("Hypopneas: AASM 3%.");
            break;
        case HypopneaRule::Cms4:
            notes << tr("Hypopneas: CMS 4%.");
            break;
        case HypopneaRule::FlowOnly:
            notes << tr("Hypopneas: flow only.");
            break;
        }
        QString flow = tr("Flow recorded at %1 Hz.").arg(number(r.flowRateHz, 0));
        if (r.screener) flow += QLatin1Char(' ') + tr("Flow limitation and the Glasgow Index are not scored from a nasal cannula (its pressure is too coarse for the breath's shape).");
        else if (!r.flScored) flow += QLatin1Char(' ') + tr("Flow limitation and cardiogenic oscillations need 10 Hz: not scored.");
        notes << flow;
        if (r.unscoreableSeconds > 0) notes << tr("Unscoreable time: %1 (leaks, gaps, weak signal).").arg(duration(1000LL * r.unscoreableSeconds));
        if (!r.hasOximetry) notes << tr("No oximetry: hypopneas are scored from the flow only.");
        else if (r.unconfirmable > 0 && r.rule != HypopneaRule::FlowOnly) {
            notes << tr("%n candidate(s) without SpO2 at the time, scored from the flow only.", "", r.unconfirmable);
        }
    }
    if (r.hasOffsetHint) {
        notes << tr("Oximeter data may be offset by about %1.").arg(offset(r.offsetHintMs))
                 + QStringLiteral(" <a href='align=oximeter'>%1</a>").arg(tr("Align oximeter..."));
    }
    for (const QString &n : notes) html += QStringLiteral("<p><font size=-1>%1</font></p>").arg(n);
    return html;
}

AnalysisTab::AnalysisTab(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    // step through the differences without hunting for them in the tree
    auto *stepper = new QHBoxLayout;
    m_prev = new QPushButton(tr("< Previous"), this);
    m_next = new QPushButton(tr("Next >"), this);
    m_prev->setToolTip(tr("The previous difference from the device"));
    m_next->setToolTip(tr("The next difference from the device"));
    m_position = new QLabel(this);
    stepper->addWidget(m_prev);
    stepper->addWidget(m_next);
    stepper->addWidget(m_position, 1);
    layout->addLayout(stepper);
    connect(m_prev, &QPushButton::clicked, this, [this]() { stepDifference(-1); });
    connect(m_next, &QPushButton::clicked, this, [this]() { stepDifference(1); });
    auto *onFlow = new QCheckBox(tr("Show the differences on the flow graph"), this);
    onFlow->setToolTip(tr("Marks where the device and the analysis disagree: amber, the device only; "
                          "purple, the analysis only; yellow, a different type of event."));
    onFlow->setChecked(!p_profile || p_profile->analysis->showFlowDifferences());
    layout->addWidget(onFlow);
    connect(onFlow, &QCheckBox::toggled, this, [this](bool on) {
        if (p_profile) p_profile->analysis->setShowFlowDifferences(on);
        emit showOnFlowChanged(on);
    });
    m_tree = new QTreeWidget(this);
    m_tree->setColumnCount(1);
    m_tree->header()->hide();
    layout->addWidget(m_tree);
    connect(m_tree, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *item) { onItemClicked(item); });
    connect(m_tree, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *item) { onItemClicked(item); });
    // the arrow keys move through the list and the graphs follow, as with a click (a mouse
    // press changes the current item too: the click itself shows it)
    connect(m_tree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *item) {
        if (m_stepping || !item || QApplication::mouseButtons() != Qt::NoButton) return;
        const int i = int(m_differences.indexOf(item));
        if (i >= 0) {
            m_current = i;
            updateStepper();
        }
        onItemClicked(item);
    });
    // an artefact the analysis got wrong can be given back
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tree, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QTreeWidgetItem *it = m_tree->itemAt(pos);
        if (!it || !it->data(0, kArtifactRole).toBool()) return;
        QMenu menu(this);
        QAction *keep = menu.addAction(tr("Not an artifact"));
        if (menu.exec(m_tree->viewport()->mapToGlobal(pos)) == keep) {
            emit keepRequested(it->data(0, Qt::UserRole).toLongLong(), it->data(0, Qt::UserRole + 1).toLongLong());
        }
    });
    updateStepper();
}

void AnalysisTab::clear()
{
    m_tree->clear();
    m_differences.clear();
    m_current = -1;
    updateStepper();
}

void AnalysisTab::stepDifference(int step)
{
    if (m_differences.isEmpty()) return;
    m_current = m_current < 0 ? (step > 0 ? 0 : int(m_differences.size()) - 1)
                              : qBound(0, m_current + step, int(m_differences.size()) - 1);
    QTreeWidgetItem *item = m_differences.at(m_current);
    m_stepping = true;
    m_tree->setCurrentItem(item);
    m_stepping = false;
    m_tree->scrollToItem(item);
    onItemClicked(item);
    updateStepper();
}

void AnalysisTab::updateStepper()
{
    const int n = int(m_differences.size());
    m_prev->setEnabled(n > 0 && m_current != 0);
    m_next->setEnabled(n > 0 && m_current < n - 1);
    m_position->setText(n == 0 ? tr("No differences from the device")
                        : m_current < 0 ? tr("%n difference(s) from the device", nullptr, n)
                                        : tr("Difference %1 of %2").arg(m_current + 1).arg(n));
}

void AnalysisTab::setResult(const DayResult &r)
{
    m_tree->clear();
    m_differences.clear();
    m_current = -1;
    auto group = [this](const QString &title, int count) {
        auto *g = new QTreeWidgetItem(m_tree, QStringList(QStringLiteral("%1 (%2)").arg(title).arg(count)));
        g->setFlags(g->flags() & ~Qt::ItemIsSelectable);
        return g;
    };
    auto item = [](QTreeWidgetItem *parent, const QString &text, qint64 from, qint64 to) {
        auto *it = new QTreeWidgetItem(parent, QStringList(text));
        it->setData(0, Qt::UserRole, from);
        it->setData(0, Qt::UserRole + 1, to);
        return it;
    };

    const OxiResult &o = r.oxi;
    if (!o.zones.isEmpty()) {
        QTreeWidgetItem *g = group(tr("Problem zones"), o.zones.size());
        for (const ProblemZone &z : o.zones) {
            item(g, tr("%1, %2, min %3 %, %4 desaturations%5")
                        .arg(clock(z.start), AnalysisPanel::duration(z.end - z.start)).arg(z.minSpo2).arg(z.desaturations)
                        .arg(z.severity >= 2 ? tr(" (marked)") : QString()),
                 z.start, z.end);
        }
    }
    if (r.hasComparison) {
        // The same differences the flow graph marks (AnalysisPanel::differences()).
        const QVector<DifferenceSpan> diffs = AnalysisPanel::differences(r);
        auto count = [&diffs](DifferenceSpan::Kind k) {
            return int(std::count_if(diffs.cbegin(), diffs.cend(), [k](const DifferenceSpan &d) { return d.kind == k; }));
        };
        QTreeWidgetItem *deviceOnly = group(tr("Device only"), count(DifferenceSpan::DeviceOnly));
        QTreeWidgetItem *analysisOnly = group(tr("Analysis only"), count(DifferenceSpan::AnalysisOnly));
        QTreeWidgetItem *differentType = group(tr("Different type"), count(DifferenceSpan::DifferentType));
        for (const DifferenceSpan &d : diffs) {
            const qint64 seconds = (d.end - d.start) / 1000;
            switch (d.kind) {
            case DifferenceSpan::DeviceOnly:
                m_differences << item(deviceOnly, QStringLiteral("%1 %2, %3 s").arg(clock(d.start), d.label()).arg(seconds), d.start, d.end);
                break;
            case DifferenceSpan::AnalysisOnly:
                m_differences << item(analysisOnly, QStringLiteral("%1 %2, %3 s").arg(clock(d.start), d.label()).arg(seconds), d.start, d.end);
                break;
            case DifferenceSpan::DifferentType:
                m_differences << item(differentType, tr("%1 device %2, analysis a%3").arg(clock(d.start), d.device, d.analysis), d.start, d.end);
                break;
            }
        }
    }
    if (!r.unexplained.isEmpty()) {
        QTreeWidgetItem *g = group(tr("Unexplained desaturations"), r.unexplained.size());
        for (int i : r.unexplained) {
            const Desaturation &d = o.desaturations[i];
            item(g, QStringLiteral("%1 -%2 %, %3 s").arg(clock(d.start)).arg(d.depth()).arg((d.end - d.start) / 1000),
                 d.start, d.end);
        }
    }
    if (!o.artifacts.isEmpty()) {
        QTreeWidgetItem *g = group(tr("Oximeter artifacts"), int(o.artifacts.size()));
        for (const OxiArtifact &a : o.artifacts) {
            QTreeWidgetItem *it = item(g, tr("%1, %2 s, %3").arg(clock(a.start)).arg((a.end - a.start) / 1000)
                                              .arg(AnalysisPanel::artifactReasonName(a.reason)), a.start, a.end);
            it->setData(0, kArtifactRole, true);
        }
    }
    if (m_tree->topLevelItemCount() == 0) {
        auto *none = new QTreeWidgetItem(m_tree, QStringList(tr("Nothing to show for this day.")));
        none->setFlags(Qt::NoItemFlags);
    }
    m_tree->expandAll();
    std::stable_sort(m_differences.begin(), m_differences.end(), [](QTreeWidgetItem *a, QTreeWidgetItem *b) {
        return a->data(0, Qt::UserRole).toLongLong() < b->data(0, Qt::UserRole).toLongLong();
    });
    updateStepper();
}

QString AnalysisPanel::artifactReasonName(OxiArtifactReason reason)
{
    switch (reason) {
    case OxiArtifactReason::OutOfRange: return tr("out of range");
    case OxiArtifactReason::Spike: return tr("spike");
    case OxiArtifactReason::FastFall: return tr("too fast a fall");
    case OxiArtifactReason::PulseDisturbed: return tr("pulse disturbed");
    case OxiArtifactReason::Frozen: return tr("frozen signal");
    case OxiArtifactReason::ProbeOnOff: return tr("probe on or off");
    case OxiArtifactReason::ShortFragment: return tr("short fragment");
    case OxiArtifactReason::Manual: return tr("marked by hand");
    }
    return QString();
}

void AnalysisTab::onItemClicked(QTreeWidgetItem *item)
{
    if (!item || item->data(0, Qt::UserRole).isNull()) return;
    const qint64 from = item->data(0, Qt::UserRole).toLongLong();
    const qint64 to = item->data(0, Qt::UserRole + 1).toLongLong();
    // the flow graph draws the difference shown stronger; anything else clears it
    if (m_differences.contains(item)) emit differenceShown(from, to);
    else emit differenceShown(0, 0);
    // some context on both sides, a minute at least
    const qint64 pad = qMax<qint64>(60000, (to - from) / 2);
    emit showRange(from - pad, to + pad);
}

QString DifferenceSpan::label() const
{
    switch (kind) {
    case DeviceOnly: return device;
    case AnalysisOnly: return QStringLiteral("a") + analysis;
    case DifferentType: break;
    }
    return device + QStringLiteral(" \u2194 a") + analysis;
}

QVector<DifferenceSpan> AnalysisPanel::differences(const DayResult &r)
{
    QVector<DifferenceSpan> out;
    if (!r.hasComparison) return out;
    const MatchResult &m = r.match;
    for (int i : m.deviceOnly) {
        const DayEvent &e = r.deviceEvents[i];
        DifferenceSpan d;
        d.kind = DifferenceSpan::DeviceOnly;
        d.start = e.start;
        d.end = e.end;
        d.device = eventLabel(e.type);
        out.append(d);
    }
    for (int j : m.analysisOnly) {
        const DayEvent &e = r.analysisEvents[j];
        DifferenceSpan d;
        d.kind = DifferenceSpan::AnalysisOnly;
        d.start = e.start;
        d.end = e.end;
        d.analysis = eventLabel(e.type);
        out.append(d);
    }
    for (const auto &pair : m.matched) {
        const DayEvent &dev = r.deviceEvents[pair.first], &an = r.analysisEvents[pair.second];
        if (groupOf(dev.type) == groupOf(an.type)) continue;
        DifferenceSpan d;
        d.kind = DifferenceSpan::DifferentType;
        d.start = qMin(dev.start, an.start);
        d.end = qMax(dev.end, an.end);
        d.device = eventLabel(dev.type);
        d.analysis = eventLabel(an.type);
        out.append(d);
    }
    std::stable_sort(out.begin(), out.end(), [](const DifferenceSpan &a, const DifferenceSpan &b) { return a.start < b.start; });
    return out;
}


QString AnalysisPanel::notComputedHtml()
{
    return QStringLiteral("<p><i>%1</i></p>")
        .arg(tr("OSCAR's analysis is not computed: switch it on in Preferences → Analysis.").toHtmlEscaped());
}
