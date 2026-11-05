/* Sleep Analysis Channels
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include <algorithm>

#include "analysis_channels.h"

#include <QColor>
#include <QHash>
#include <QObject>

#include "SleepLib/common.h"
#include "SleepLib/schema.h"

ChannelID AN_ObstructiveApnea, AN_CentralApnea, AN_Apnea, AN_FlowReduction, AN_RERA,
          AN_FlowLimitation, AN_PeriodicBreathing, AN_Unscoreable, AN_FLScore, AN_GlasgowIndex, AN_GlasgowAdapted,
          AN_ObstructiveHypopnea, AN_CentralHypopnea, AN_Hypopnea,
          AN_Desaturation, AN_CyclicDesaturation, AN_PulseRise, AN_Bradycardia, AN_Tachycardia,
          AN_OxiProblemZone, AN_OxiArtifact, AN_Stamp;

namespace analysis {

namespace {

using schema::Channel;

QHash<ChannelID, QString> &baseNames()
{
    static QHash<ChannelID, QString> names;
    return names;
}

// Adds one computed channel, hidden from the Overview (whose generic charts divide by
// device hours, not by the analysed time).
Channel *add(ChannelID &id, ChannelID value, schema::ChanType type, MachineType mt, const char *code,
             const QString &name, const QString &description, const QString &label, const QString &unit,
             const QColor &color)
{
    id = value;
    // an analysis channel is named "<base> · analysis"; its bookkeeping setting keeps its own name
    const QString full = type == schema::SETTING ? name : QObject::tr("%1 · analysis").arg(name);
    if (type != schema::SETTING) baseNames().insert(value, name);
    Channel *ch = new Channel(id, type, mt, schema::SESSION, code, full, description, label, unit, schema::DEFAULT, color);
    ch->setComputed(true);
    ch->setShowInOverview(false);
    schema::channel.add(GRP_ANALYSIS, ch);
    return ch;
}

} // namespace

namespace {

// The analysis' events take the colour of the device's same event (doctor 2026-10-23: one type,
// one colour); the colours they had before, which saved profiles still hold.
struct SameColour { ChannelID *analysis; ChannelID *device; QRgb former; };
const QList<SameColour> &sameColours()
{
    static const QList<SameColour> list {
        { &AN_ObstructiveApnea, &CPAP_Obstructive, qRgb(0x20, 0x70, 0xa0) },
        { &AN_CentralApnea, &CPAP_ClearAirway, qRgb(0x90, 0x40, 0xb0) },
        { &AN_Apnea, &CPAP_Apnea, qRgb(0x20, 0x70, 0x20) },
        { &AN_RERA, &CPAP_RERA, qRgb(0xc0, 0xa0, 0x00) },
        { &AN_ObstructiveHypopnea, &CPAP_ObstructiveHypopnea, qRgb(0x20, 0x60, 0xc0) },
        { &AN_CentralHypopnea, &CPAP_CentralHypopnea, qRgb(0xb0, 0x50, 0xb0) },
        { &AN_Hypopnea, &CPAP_Hypopnea, qRgb(0x30, 0x30, 0xd0) },
    };
    return list;
}

} // namespace

QColor storedColour(ChannelID code, const QColor &stored)
{
    for (const SameColour &c : sameColours()) {
        if (*c.analysis == code && stored.rgb() == c.former) return schema::channel[*c.device].defaultColor();
    }
    return stored;
}

QString channelBaseName(ChannelID code)
{
    return baseNames().value(code);
}

void registerChannels()
{
    using namespace schema;
    const QString perHour = STR_UNIT_EventsPerHour;

    // stage 1: flow
    add(AN_ObstructiveApnea, 0x1A00, FLAG, MT_CPAP, "AnObstructiveApnea",
        QObject::tr("Obstructive Apnea"), QObject::tr("An apnea OSCAR's own analysis judges obstructive (experimental)"),
        QObject::tr("aOA"), perHour, QColor(0x20, 0x70, 0xa0));
    add(AN_CentralApnea, 0x1A01, FLAG, MT_CPAP, "AnCentralApnea",
        QObject::tr("Central Apnea"), QObject::tr("An apnea OSCAR's own analysis judges central, with an open airway (experimental)"),
        QObject::tr("aCA"), perHour, QColor(0x90, 0x40, 0xb0));
    add(AN_Apnea, 0x1A02, FLAG, MT_CPAP, "AnApnea",
        QObject::tr("Apnea"), QObject::tr("An apnea found by OSCAR's own analysis that it could not classify"),
        QObject::tr("aA"), perHour, QColor(0x20, 0x70, 0x20));
    add(AN_FlowReduction, 0x1A03, MINOR_FLAG, MT_CPAP, "AnFlowReduction",
        QObject::tr("Flow Reduction"), QObject::tr("A reduction of airflow of at least 30 % for 10 s or more: a hypopnea candidate"),
        QObject::tr("aFR"), perHour, QColor(0x80, 0x80, 0xc0))->setEnabled(false);
    add(AN_RERA, 0x1A04, FLAG, MT_CPAP, "AnRERA",
        QObject::tr("RERA"), QObject::tr("Flow-limited or shrinking breaths ended by a large breath, as found by OSCAR's own analysis"),
        QObject::tr("aRE"), perHour, QColor(0xc0, 0xa0, 0x00));
    add(AN_FlowLimitation, 0x1A05, SPAN, MT_CPAP, "AnFlowLimitation",
        QObject::tr("Flow Limitation"), QObject::tr("A run of breaths with a flattened or otherwise limited inspiration"),
        QObject::tr("aFL"), STR_UNIT_Percentage, QColor(0x70, 0x70, 0x70));
    add(AN_PeriodicBreathing, 0x1A06, SPAN, MT_CPAP, "AnPeriodicBreathing",
        QObject::tr("Periodic Breathing"), QObject::tr("Breathing that waxes and wanes regularly, as found by OSCAR's own analysis"),
        QObject::tr("aPB"), STR_UNIT_Percentage, QColor(0x80, 0xc0, 0x80));
    add(AN_Unscoreable, 0x1A07, SPAN, MT_CPAP, "AnUnscoreable",
        QObject::tr("Unscoreable"), QObject::tr("Time OSCAR's own analysis could not score: gaps, leaks, a weak signal"),
        QObject::tr("aUS"), STR_UNIT_Percentage, QColor(0xc8, 0xc8, 0xc8))->setEnabled(false);
    add(AN_FLScore, 0x1A08, WAVEFORM, MT_CPAP, "AnFLScore",
        QObject::tr("Flow Limitation"), QObject::tr("How limited each inspiration looks, 0 (normal) to 1 (clearly limited)"),
        QObject::tr("FL score"), QString(), QColor(0x50, 0x50, 0x50));
    add(AN_GlasgowIndex, 0x1A09, WAVEFORM, MT_CPAP, "AnGlasgowIndex",
        QObject::tr("Glasgow Index"),
        QObject::tr("Glasgow Index over the last 5 minutes: the share of breaths with each of 8 shape signs, summed (DaveSkvn's method)"),
        QObject::tr("aGI"), QString(), QColor(0xb0, 0x30, 0x60));
    add(AN_GlasgowAdapted, 0x1A0A, WAVEFORM, MT_CPAP, "AnGlasgowAdapted",
        QObject::tr("Glasgow Index, adapted"),
        QObject::tr("Glasgow Index over the last 5 minutes, with thresholds relative to the breath's size"),
        QObject::tr("aGIa"), QString(), QColor(0x30, 0x60, 0xb0));

    // stage 2: hypopneas
    add(AN_ObstructiveHypopnea, 0x1A10, FLAG, MT_CPAP, "AnObstructiveHypopnea",
        QObject::tr("Obstructive Hypopnea"), QObject::tr("A hypopnea with flow-limited breaths, as found by OSCAR's own analysis"),
        QObject::tr("aOH"), perHour, QColor(0x20, 0x60, 0xc0));
    add(AN_CentralHypopnea, 0x1A11, FLAG, MT_CPAP, "AnCentralHypopnea",
        QObject::tr("Central Hypopnea"), QObject::tr("A hypopnea without flow limitation during periodic breathing, as found by OSCAR's own analysis"),
        QObject::tr("aCH"), perHour, QColor(0xb0, 0x50, 0xb0));
    add(AN_Hypopnea, 0x1A12, FLAG, MT_CPAP, "AnHypopnea",
        QObject::tr("Hypopnea"), QObject::tr("A hypopnea found by OSCAR's own analysis under the chosen hypopnea rule"),
        QObject::tr("aH"), perHour, QColor(0x30, 0x30, 0xd0));

    // stage 1: oximetry
    add(AN_Desaturation, 0x1A20, FLAG, MT_OXIMETER, "AnDesaturation",
        QObject::tr("Desaturation"), QObject::tr("A fall of SpO2 by 3 % or more from its recent peak"),
        QObject::tr("aDS"), perHour, QColor(0x20, 0x90, 0xd0));
    add(AN_CyclicDesaturation, 0x1A21, SPAN, MT_OXIMETER, "AnCyclicDesaturation",
        QObject::tr("Cyclic Desaturation"), QObject::tr("Three or more desaturations in a row, 20-120 s apart"),
        QObject::tr("aCD"), STR_UNIT_Percentage, QColor(0x90, 0xc0, 0xe0));
    add(AN_PulseRise, 0x1A22, FLAG, MT_OXIMETER, "AnPulseRise",
        QObject::tr("Pulse Rise"), QObject::tr("A sudden rise of the pulse rate over its recent level, often with an arousal"),
        QObject::tr("aPR"), perHour, QColor(0xe0, 0x60, 0x60));
    add(AN_Bradycardia, 0x1A23, SPAN, MT_OXIMETER, "AnBradycardia",
        QObject::tr("Low Pulse"), QObject::tr("Pulse rate below the low threshold for 30 s or more"),
        QObject::tr("aLP"), STR_UNIT_Percentage, QColor(0xb0, 0x80, 0x80));
    add(AN_Tachycardia, 0x1A24, SPAN, MT_OXIMETER, "AnTachycardia",
        QObject::tr("High Pulse"), QObject::tr("Pulse rate above the high threshold for 30 s or more"),
        QObject::tr("aHP"), STR_UNIT_Percentage, QColor(0xe0, 0x90, 0x60));
    add(AN_OxiProblemZone, 0x1A25, SPAN, MT_OXIMETER, "AnOxiProblemZone",
        QObject::tr("Oximetry Problem Zone"), QObject::tr("A stretch of the night with repeated desaturations or low SpO2 worth a look"),
        QObject::tr("aPZ"), STR_UNIT_Percentage, QColor(0xf0, 0xb0, 0x60));
    add(AN_OxiArtifact, 0x1A26, SPAN, MT_OXIMETER, "AnOxiArtifact",
        QObject::tr("Oximeter Artifact"), QObject::tr("A stretch of SpO2 the analysis leaves out: the probe moved, slipped, froze or was being put on"),
        QObject::tr("aAR"), STR_UNIT_Percentage, QColor(0x90, 0x90, 0x90));

    for (const SameColour &c : sameColours()) schema::channel[*c.analysis].setDefaultColor(schema::channel[*c.device].defaultColor());

    // stage 1 bookkeeping: which parameters and algorithm version produced the session's channels
    add(AN_Stamp, 0x1A30, SETTING, MT_UNKNOWN, "AnStamp",
        QObject::tr("Analysis Stamp"), QObject::tr("Version and parameters of OSCAR's own analysis of this session"),
        QObject::tr("Analysis Stamp"), QString(), Qt::black);
}

QList<ChannelID> analysisChannelsLast(const QList<ChannelID> &channels)
{
    QList<ChannelID> ordered = channels;
    std::stable_partition(ordered.begin(), ordered.end(), [](ChannelID code) { return !schema::channel[code].isComputed(); });
    return ordered;
}

bool isGlasgowGraph(const QString &name)
{
    return name == QLatin1String("AnalysisGlasgow") || name == schema::channel[AN_GlasgowIndex].code()
           || name == schema::channel[AN_GlasgowAdapted].code();
}

QList<ChannelID> flowChannels()
{
    return { AN_ObstructiveApnea, AN_CentralApnea, AN_Apnea, AN_FlowReduction, AN_RERA,
             AN_FlowLimitation, AN_PeriodicBreathing, AN_Unscoreable, AN_FLScore,
             AN_GlasgowIndex, AN_GlasgowAdapted };
}

QList<ChannelID> hypopneaChannels()
{
    return { AN_ObstructiveHypopnea, AN_CentralHypopnea, AN_Hypopnea };
}

QList<ChannelID> oximetryChannels()
{
    return { AN_Desaturation, AN_CyclicDesaturation, AN_PulseRise, AN_Bradycardia, AN_Tachycardia,
             AN_OxiProblemZone, AN_OxiArtifact };
}

bool isAnalysisChannel(ChannelID code)
{
    return code >= 0x1A00 && code <= 0x1A3F;
}

} // namespace analysis
