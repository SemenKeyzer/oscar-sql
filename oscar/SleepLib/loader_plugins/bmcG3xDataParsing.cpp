/// @file bmcG3xDataParsing.cpp
/// @brief Parser for BMC Luna G3X SD-card data files (.idx, .evt, .00x).
///
/// The G3X device writes three file types per recording:
///   - `.idx`  — index; one 0x800-byte record per day, carrying byte offsets into
///               the waveform and event streams plus daily summary statistics.
///   - `.evt`  — event stream; fixed-size 0x20-byte records containing respiratory
///               events (apneas, hypopneas, snores) and therapy pressure snapshots.
///   - `.000`–`.062` — waveform stream; a circular series of 64 MiB files, each a
///               stream of 0x800-byte packets at one-second cadence.  Absent on some
///               firmware (G3 A20, SC.76), which is then imported from `.evt` alone.
///
/// All multi-byte integers are little-endian unless otherwise stated.
///
/// See Notes/Formats/BMC/G3X/BMC_G3X_EVT_FORMAT.md and BMC_G3X_00X_FORMAT.md for detailed
/// offset maps and confidence levels for each field.
///
/// Copyright (c) 2026 The OSCAR Team

#include "SleepLib/loader_plugins/bmcG3xDataParsing.h"

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileInfoList>
#include <QIODevice>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTextStream>
#include <QVersionNumber>
#include <QDebug>

#include <algorithm>
#include <cstring>
#include <limits>
#include <stdexcept>

// ============================================================
// Anonymous namespace — all helpers are file-local.
// ============================================================
namespace {

// ------------------------------------------------------------
// File / stream structural constants
// ------------------------------------------------------------

/// Size of one IDX index record; records begin at kG3xIdxRecordOffset.
constexpr int kG3xIdxRecordOffset = 0x800;
constexpr int kG3xIdxRecordSize   = 0x800;

/// Size of one EVT event record (32 bytes).
constexpr int kG3xEvtRecordSize = 0x20;

/// Size of one waveform packet (2048 bytes). Each file is exactly 64 MiB.
constexpr quint32 kG3xWaveformPacketSize = 0x800;
constexpr qint64  kG3xWaveformFileSpan   = 64 * 1024 * 1024; // 64 MiB per .00x file

/// The .00x files form one ring buffer: after the last file the device wraps back to
/// .000 and overwrites the oldest data.  The IDX header records the ring geometry as
/// two u32 LE fields — file size at 0xD4 and file count at 0xD8 — and every card seen
/// so far carries 64 MiB × 63 files.  The count is the default if the header is unusable.
constexpr int kG3xIdxWaveFileSpanOffset  = 0xD4;
constexpr int kG3xIdxWaveFileCountOffset = 0xD8;
constexpr int kG3xDefaultWaveFileCount   = 63;

/// Size of the legacy 0x100-byte buffer used to build a BmcWaveformPacket
/// via the inherited constructor.
constexpr int kLegacyWaveformPacketSize = 0x100;

// ------------------------------------------------------------
// Waveform packet — high-resolution sample region layout
// ------------------------------------------------------------
// Flow region: 100 int16 LE samples (200 bytes) at 0x56E.
// Pressure wave region: 50 int16 LE samples (100 bytes) at 0x380.
//   0x24A (100 samples) was tried but values were large/noisy; 0x380 confirmed as mask pressure source.
// Output is resampled to kBmcExtendedWaveformSamples (50) per packet.

/// Flow waveform region: 100 × int16 LE at 0x56E.
/// 0x182 was tried but has a shifted zero baseline; 0x56E gives the correct baseline.
constexpr int    kG3xFlowRegionOffset      = 0x56E;
constexpr int    kG3xFlowRegionSampleCount = 100;
constexpr qint16 kG3xFlowRawClamp          = 2000;

/// Pressure wave / mask pressure region: 50 × int16 LE at 0x380 (signed: it reads slightly
/// below zero with the mask off — see BmcG3xPressureWaveToHundredths()).
/// Confirmed as the G3X mask pressure source — output looks correct in OSCAR.
/// 0x24A (100 samples) was tried but produced large/noisy values and is not used.
constexpr int    kG3xPressureWaveRegionOffset      = 0x380;
constexpr int    kG3xPressureWaveRegionSampleCount = 50;
constexpr qint16 kG3xPressureWaveRawClamp          = 4000;

/// Mask pressure region at 0x24A — tried but produced large/noisy values; not used.
/// Kept here for reference in case future investigation resumes.
constexpr int    kG3xMaskPressureRegionOffset      = 0x24A;
constexpr int    kG3xMaskPressureRegionSampleCount = 100;
constexpr qint16 kG3xMaskPressureRawClamp          = 4000;

/// Number of output waveform samples per packet (defined in bmcDataParsing.h).
constexpr int kG3xWaveformOutputSampleCount = kBmcExtendedWaveformSamples;

// ------------------------------------------------------------
// Waveform packet — per-packet scalar field offsets (all uint16 LE)
// ------------------------------------------------------------

/// Instantaneous pressure seed (hundredths cmH2O). Used only if no better
/// pressure source is available from the EVT stream.
constexpr int kG3xOffsetPressureSeed = 0x00A;

/// Packet offsets 0x074 and 0x07E: originally labelled Ti/Te (centiseconds) but
/// their sum is near-constant (~565 cs) regardless of respiratory rate and shows
/// no correlation with RR, tidal volume, or pressure.  Not confirmed Ti/Te.
/// Read but currently discarded; kept for future investigation.
constexpr int kG3xOffsetInspirationTime = 0x074;
constexpr int kG3xOffsetExpirationTime  = 0x07E;

/// Leak rate (offset 0x52A), uint16.  Scale: raw × G3xLeakScaleTenthsPerRawUnit() → tenths
/// of L/min.  Reports unintentional (mask-fit) leak; ~0 for intentional vent.  This is the
/// leak field on every firmware examined: G3-2.11.x, G3-2.12.x, E5 and P5.
///
/// Offset 0x568 was once read as an "alternate leak" for G3-2.12.x firmware.  It is not a
/// field at all: a uint16 there joins the last byte of one 5-byte array (0x564..0x568) to
/// the first byte of the next (0x569..0x56D, a counter that runs during an event).  That
/// gave a flat baseline near 15.7 L/min and spikes in steps of 40.96 L/min at every event,
/// and with them some 180 false large-leak flags a night (GitLab #403).
constexpr int kG3xOffsetLeak = 0x52A;

/// Tidal volume (offset 0x52C). Scale factor not yet determined; stored raw.
constexpr int kG3xOffsetTidalVolume = 0x52C;

/// Minute ventilation (offset 0x52E). Scale factor not yet determined; stored raw.
constexpr int kG3xOffsetMinuteVentilation = 0x52E;

/// SpO2 oxygen saturation percent (offset 0x08A). Single byte, 0 when not available.
constexpr int kG3xOffsetSpO2 = 0x08A;

/// Pulse rate in beats/min (offset 0x08C). Single byte, 0 when not available.
constexpr int kG3xOffsetPulseRate = 0x08C;

/// Respiratory rate in breaths/min (offset 0x530).
constexpr int kG3xOffsetRespiratoryRate = 0x530;

/// EPAP pressure trend in hundredths cmH2O (offset 0x76C).
/// Slowly-varying field matching the BMC "Pressure Trend" display.
constexpr int kG3xOffsetPressureTrendEPAP = 0x76C;

/// IPAP pressure trend in hundredths cmH2O (offset 0x76E).
/// Paired with 0x76C; identical values in CPAP mode, may differ in BiPAP mode.
constexpr int kG3xOffsetPressureTrendIPAP = 0x76E;


// ------------------------------------------------------------
// Pressure channel source selection
// ------------------------------------------------------------

/// @brief When true, the Pressure / IPAP / EPAP channels are sourced from the
///        waveform-packet pressure trend (0x76C → EPAP, 0x76E → IPAP) instead
///        of the EVT 0x42 snapshot stream.
///
/// Set false to revert to EVT-based pressure (step-wise updates from the
/// therapy-pressure snapshot records).
constexpr bool kG3xUsePressureTrendForPressureChannel = true;

// ------------------------------------------------------------
// EVT stream — message type codes
// ------------------------------------------------------------

/// Respiratory events — value2 is duration in milliseconds (confirmed 2026-03-25).
constexpr int kG3xEvtTypeUH   = 0x01; ///< Unclassified hypopnea (confirmed 2026-03-25)
constexpr int kG3xEvtTypeRERA = 0x0A; ///< Respiratory Effort Related Arousal (RERA); confirmed 2026-03-23
constexpr int kG3xEvtTypeUA   = 0x02; ///< Unclassified apnea
constexpr int kG3xEvtTypeOSA  = 0x03; ///< Obstructive sleep apnea
constexpr int kG3xEvtTypeCSA  = 0x04; ///< Central sleep apnea
constexpr int kG3xEvtTypeOH   = 0x07; ///< Obstructive hypopnea
constexpr int kG3xEvtTypeCH   = 0x08; ///< Central hypopnea
constexpr int kG3xEvtTypePBMarker = 0x09; ///< Periodic breathing episode marker (confirmed 2026-03-30).
                                           ///< Like other respiratory events, timestamp marks the START.
                                           ///< Duration is uint32 at offset 0x1C (low 16 | high 16 at 0x1E),
                                           ///< in milliseconds (confirmed 2026-03-30 via Lijunjun data).

/// Snore — at most one record per snoring breath (GitLab #398).  The IDX day record
/// carries the matching per-hour index at IT 0x4E (count / hours x 10).  The timestamp
/// is the start of the snore and value2 its duration in milliseconds (20 ms steps), as
/// the vendor software draws it; the duration is not imported.
constexpr int kG3xEvtTypeSnore = 0x0B;

/// Session boundary markers — timestamp only, value fields unused.
constexpr int kG3xEvtTypeSessionStart = 0x40; ///< Session start (machine begins therapy recording).
constexpr int kG3xEvtTypeSessionEnd   = 0x41; ///< Session end   (machine stops therapy recording).

/// Therapy pressure snapshot.
/// value2 (0x1C) = EPAP in hundredths cmH2O.
/// unk1e (0x1E) = IPAP in hundredths cmH2O (confirmed 2026-03-25: equals EPAP + PS×100;
/// for pure CPAP/APAP with no pressure support IPAP = EPAP so both fields are equal).
/// This is the primary pressure source for the waveform packet loop.
constexpr int kG3xEvtTypePressure = 0x42;

/// Flow limitation point events — present only when the machine detects FL.
/// Confirmed by PAP-Link alignment on two independent sessions (2026-03-23).
constexpr int kG3xEvtTypeFlowLimitMild     = 0x0E; ///< Mild flow limitation (grade 1)
constexpr int kG3xEvtTypeFlowLimitModerate = 0x0F; ///< Moderate flow limitation (grade 2)
constexpr int kG3xEvtTypeFlowLimitSevere   = 0x10; ///< Severe flow limitation (grade 3)

/// Per-breath event types: 0x0C marks the start of each inspiration,
/// 0x0D marks the start of each expiration.  One pair fires per breath cycle.
/// Used for AASM-based computed periodic breathing (PB) detection.
constexpr int kG3xEvtTypeBreathInspiration = 0x0C;
constexpr int kG3xEvtTypeBreathExpiration  = 0x0D;

// AASM-based PB detection thresholds, applied to device-classified CSA events.
//
// AASM definition: ≥3 central apneas lasting >3 s, separated by ≤20 s of normal
// breathing.  Detection uses CSA events from rawRespEvents, which carry device-measured
// durations, rather than inferring timing from 0x0C breath gaps.

/// Minimum device-reported apnea duration to qualify for PB scoring (seconds).
/// 3 s matches the AASM PB definition.  The G3X firmware rarely records an apnea shorter
/// than 10 s (about 1 event in 300 on the sample cards, GitLab #469), so this threshold
/// seldom has an effect.
constexpr int kG3xPbMinApneaDurationSec = 3;
/// Maximum normal-breathing interval between consecutive apneas for them to belong to
/// the same PB cluster (AASM: ≤20 s of normal breathing between apneas).
constexpr int kG3xPbMaxInterApneaNormalBreathSec = 20;
/// Minimum number of qualifying apneas in a cluster to score as a PB episode (AASM: ≥3).
constexpr int kG3xPbMinApneasPerEpisode = 3;

/// @brief True if a waveform packet stamped @p ts can belong to the IDX record dated @p d.
///
/// An IDX record dated D covers the OSCAR day noon D → noon D+1 (measured across every
/// reference card).  The window allows 12 h of slack on each side.  Its purpose is to
/// recognise packets that have been overwritten since the IDX record was written: the
/// waveform ring holds roughly 24 days of continuous recording, so a packet from a later
/// pass round the ring is weeks outside the window, never hours.
bool IsInG3xDayWindow(const QDateTime& ts, const QDate& d)
{
    return ts.isValid() &&
           ts >= QDateTime(d, QTime(0, 0)) &&
           ts <  QDateTime(d.addDays(2), QTime(0, 0));
}


// ============================================================
// Internal data structures
// ============================================================

/// @brief Accumulated therapy pressure carried forward from EVT 0x42 records.
///
/// Pressure is the only field populated from the EVT stream; all other vitals
/// (leak, tidal volume, minute ventilation, respiratory rate, pressure trend,
/// I:E ratio) are read directly from each waveform packet.
struct G3xSampleValues
{
    bool hasEPAP = false;
    bool hasIPAP = false;
    int  epapHundredths = 0;
    int  ipapHundredths = 0;
};

/// @brief A time-tagged pressure update from the EVT stream.
struct G3xTimedSampleUpdate
{
    qint64         TimestampSec = 0;
    G3xSampleValues Values;
};

/// @brief A raw respiratory event read from the EVT stream, prior to OSCAR mapping.
struct G3xRawRespEvent
{
    int      MessageType = 0;
    int      Value2Millis = 0; ///< Duration in milliseconds (value2 field; confirmed 2026-03-25)
    QDateTime Timestamp;
};

#ifdef BMCDEBUG
/// @brief One row written to the optional per-day diagnostics CSV.
struct G3xDiagRow
{
    qint64  TimestampSec  = 0;
    quint64 VirtualOffset = 0;

    // Raw header / vitals fields read from the waveform packet.
    int RawPressureSeed       = 0; ///< 0x00A — instantaneous pressure, hundredths cmH2O
    int RawUnknown074         = 0; ///< 0x074 — unknown; not confirmed Ti
    int RawUnknown07E         = 0; ///< 0x07E — unknown; not confirmed Te
    int RawLeak               = 0; ///< 0x52A
    int RawTidalVolume        = 0; ///< 0x52C (scale TBD)
    int RawMinuteVentilation  = 0; ///< 0x52E (scale TBD)
    int RawRespiratoryRate    = 0; ///< 0x530 — breaths/min
    int RawPressureTrend      = 0; ///< 0x76C — hundredths cmH2O

    // Decoded current-state pressure (from EVT 0x42 accumulation).
    int CurrentIPAPHundredths = -1;
    int CurrentEPAPHundredths = -1;

    // Output fields written to the legacy BmcWaveformPacket.
    int OutputRawIPAPHalfCm = 0;
    int OutputRawEPAPHalfCm = 0;

    // Waveform region min/max for sanity checking.
    int FlowMin          = 0;
    int FlowMax          = 0;
    int PressureWaveMin  = 0;
    int PressureWaveMax  = 0;
};
#endif // BMCDEBUG

// ============================================================
// Configuration helpers
// ============================================================

#ifdef BMCDEBUG
/// @brief Returns true when G3X diagnostics CSV output is requested via the
///        OSCAR_BMC_G3X_DIAG environment variable.
bool IsG3xDiagnosticsEnabled()
{
    static int enabled = -1;
    if (enabled >= 0) {
        return enabled != 0;
    }

    bool ok = false;
    const int val = qEnvironmentVariableIntValue("OSCAR_BMC_G3X_DIAG", &ok);
    if (ok) {
        enabled = (val != 0) ? 1 : 0;
    } else {
        enabled = qEnvironmentVariableIsSet("OSCAR_BMC_G3X_DIAG") ? 1 : 0;
    }
    return enabled != 0;
}
#endif // BMCDEBUG

/// @brief Returns true when the pressure value is within the physiologically
///        plausible CPAP range (4.00–35.00 cmH2O).
bool IsReasonablePressureHundredths(int pressureHundredths)
{
    return pressureHundredths >= 400 && pressureHundredths <= 3500;
}

/// @brief Leak scale, in tenths of L/min per raw unit (raw × 0.10 = L/min), for every
///        platform this parser reads: G3, E5 and P5.
///
/// OSCAR's CPAP_Leak EventList stores tenths of L/min and applies a display gain of 0.1,
/// hence 1.0 rather than 0.10.
///
/// **G3 (GitLab #403).**  The G3 used 0.16 until 2026-11, from a PAP-Link comparison on one
/// G3-2.SC.72 card.  The device's own nightly leak statistics in the IDX (IT block +0x92
/// mean, +0x94 95th percentile, +0x96 median) say 0.10: on a G3 B20A (G3-2.12.55.05) seven
/// nights give 0.082–0.098 from the mean, and the night with the most leak (mean 47 L/min,
/// so the least rounding) gives 0.098 / 0.100 / 0.097 for mean / median / 95th percentile.
/// A G3 A20 (G3-2.11.03.12) card gives 0.091–0.096, and on the original calibration card
/// 0.10 reproduces the IDX figures that PAP-Link displays.  At 0.16 leak read 60% high.
///
/// **E5.**  Derived from a PAP-Link
/// readout of an E5 B25A Plus reference card for one night, using the two measures that do
/// not depend on how the two programs define percentiles or handle mask-off periods:
///
///   - Mean leak: PAP-Link 0.70 L/min against a raw mean of 6.881 units → 0.1017.
///   - A visually stable stretch of graph read ~2 L/min in PAP-Link where OSCAR (at 0.16)
///     showed ~3.5, i.e. ~21.9 raw units → ~0.091.
///
/// Both land on ~0.10.  The same card's 95th percentile implies 0.12 and its maximum
/// implies 0.051; those two are not usable for calibration because PAP-Link's tail
/// statistics are evidently not computed the same way OSCAR's are — its reported maximum
/// (11.2 L/min) is far below the raw peak under *any* single linear scale, which points to
/// smoothing or mask-off exclusion on PAP-Link's side rather than to a different scale.
/// Note that a moving average cannot explain the difference in the mean, so the gap is a
/// scale difference and not smoothing alone.
///
/// **Confidence: medium** — one card, one night, one PAP-Link readout.  A second E5 sample
/// would settle whether 0.10 is exact or merely close.
///
/// **P5.**  Confirmed from the IDX statistics of a P5 B20A Plus card: over the 38 nights
/// with a mean of at least 1 L/min, they imply median scales of 0.0998, 0.0988 and 0.1011.
constexpr double kG3xLeakScaleTenths = 1.0;

/// @brief Returns the leak scale factor: raw → tenths of L/min.
///
/// Override via the OSCAR_BMC_G3X_LEAK_SCALE environment variable (the value is in L/min
/// per raw unit; the code multiplies by 10).  The variable is read once: this is called
/// for every packet.
double G3xLeakScaleTenthsPerRawUnit()
{
    static const double scale = []() {
        bool ok = false;
        const double envScale = qgetenv("OSCAR_BMC_G3X_LEAK_SCALE").toDouble(&ok);
        return (ok && envScale > 0.0 && envScale < 10.0) ? envScale * 10.0 : kG3xLeakScaleTenths;
    }();
    return scale;
}

/// @brief Converts a raw leak field value to tenths of L/min using @p scaleTenthsPerRaw.
///
/// Clamps the result to [0, 5000] (0–500 L/min), which is well above any
/// clinically observed leak value.
int ConvertG3xLeakRawToTenths(int rawLeak, double scaleTenthsPerRaw)
{
    const double scaledTenths = static_cast<double>(qMax(0, rawLeak)) * scaleTenthsPerRaw;
    return qBound(0, qRound(scaledTenths), 5000);
}

// ============================================================
// Diagnostics CSV helpers
// ============================================================

#ifdef BMCDEBUG
/// @brief Builds the output path for the per-day diagnostics CSV file.
QString BuildG3xDiagnosticsPath(const QString& serial, const QDate& day)
{
    QString baseDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (baseDir.isEmpty()) {
        baseDir = QDir::tempPath();
    }

    QDir dir(baseDir);
    if (!dir.exists("g3x-diagnostics")) {
        dir.mkpath("g3x-diagnostics");
    }

    const QString safeSerial = serial.isEmpty() ? QString("unknown") : serial;
    const QString filename = QString("%1_%2_%3.csv")
                                 .arg(safeSerial)
                                 .arg(day.toString("yyyyMMdd"))
                                 .arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss"));
    return dir.absoluteFilePath(QString("g3x-diagnostics/%1").arg(filename));
}

/// @brief Computes the min and max of an array of int16 values.
void ComputePacketMinMax(const qint16* values, int count, int* minOut, int* maxOut)
{
    if (!values || count <= 0 || !minOut || !maxOut) {
        return;
    }
    int mn = values[0];
    int mx = values[0];
    for (int i = 1; i < count; ++i) {
        mn = std::min<int>(mn, values[i]);
        mx = std::max<int>(mx, values[i]);
    }
    *minOut = mn;
    *maxOut = mx;
}

/// @brief Writes the per-day diagnostics CSV.
///
/// Each row corresponds to one accepted waveform packet.  Fields reflect the
/// raw values read from the packet and the decoded state at that point in time.
bool WriteG3xDiagnosticsCsv(const QString& outputPath,
                             const QVector<G3xDiagRow>& rows,
                             const QDate& day,
                             quint64 waveStartOffset,
                             quint64 waveEndOffset,
                             quint32 eventStartOffset,
                             quint32 eventEndOffset)
{
    QFile file(outputPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        return false;
    }

    QTextStream out(&file);
    out << "# day=" << day.toString(Qt::ISODate)
        << ", wave_start=" << waveStartOffset
        << ", wave_end="   << waveEndOffset
        << ", event_start=" << eventStartOffset
        << ", event_end="   << eventEndOffset
        << ", rows=" << rows.size()
        << "\n";

    out << "timestamp_iso,timestamp_sec,virtual_offset"
           ",raw_pressure_seed_0x0A"
           ",raw_unknown_0x74,raw_unknown_0x7E"
           ",raw_leak_0x52A,raw_tv_0x52C,raw_mv_0x52E,raw_rr_0x530"
           ",raw_pressure_trend_0x76C"
           ",current_ipap_hundredths,current_epap_hundredths"
           ",output_raw_ipap_halfcm,output_raw_epap_halfcm"
           ",flow_min,flow_max,pressurewave_min,pressurewave_max\n";

    for (const G3xDiagRow& row : rows) {
        out << QDateTime::fromSecsSinceEpoch(row.TimestampSec).toString(Qt::ISODate) << ","
            << row.TimestampSec                  << ","
            << row.VirtualOffset                 << ","
            << row.RawPressureSeed               << ","
            << row.RawUnknown074                 << ","
            << row.RawUnknown07E                 << ","
            << row.RawLeak                       << ","
            << row.RawTidalVolume                << ","
            << row.RawMinuteVentilation          << ","
            << row.RawRespiratoryRate            << ","
            << row.RawPressureTrend              << ","
            << row.CurrentIPAPHundredths         << ","
            << row.CurrentEPAPHundredths         << ","
            << row.OutputRawIPAPHalfCm           << ","
            << row.OutputRawEPAPHalfCm           << ","
            << row.FlowMin                       << ","
            << row.FlowMax                       << ","
            << row.PressureWaveMin               << ","
            << row.PressureWaveMax
            << "\n";
    }

    file.close();
    return true;
}
#endif // BMCDEBUG

// ============================================================
// Low-level binary decode helpers
// ============================================================

/// @brief Decodes a 6-byte G3X timestamp (year-1900, month, day, hour, min, sec)
///        at @p baseOffset within @p p.  Returns false if the date/time is invalid.
bool DecodeG3xTimestamp(const char* p, int baseOffset, QDateTime* out)
{
    const int year   = 1900 + static_cast<unsigned char>(p[baseOffset + 0]);
    const int month  = static_cast<unsigned char>(p[baseOffset + 1]);
    const int day    = static_cast<unsigned char>(p[baseOffset + 2]);
    const int hour   = static_cast<unsigned char>(p[baseOffset + 3]);
    const int minute = static_cast<unsigned char>(p[baseOffset + 4]);
    const int second = static_cast<unsigned char>(p[baseOffset + 5]);

    const QDate date(year, month, day);
    const QTime time(hour, minute, second);
    if (!date.isValid() || !time.isValid()) {
        return false;
    }

    *out = QDateTime(date, time);
    return true;
}

/// @brief Writes a little-endian int16 into a byte buffer.
void SetInt16LE(char* p, int offset, qint16 value)
{
    p[offset]     = static_cast<char>(value & 0xFF);
    p[offset + 1] = static_cast<char>((value >> 8) & 0xFF);
}

/// @brief Writes a little-endian uint16 into a byte buffer.
void SetUInt16LE(char* p, int offset, quint16 value)
{
    p[offset]     = static_cast<char>(value & 0xFF);
    p[offset + 1] = static_cast<char>((value >> 8) & 0xFF);
}

/// @brief Converts pressure in hundredths of cmH2O to the half-cmH2O raw units
///        used in the legacy BmcWaveformPacketStruct.
qint16 PressureHundredthsToRawHalfCm(int pressureHundredths)
{
    // half-cm units: 1 unit = 0.5 cmH2O = 50 hundredths.
    const int halfCm = qBound(0, (pressureHundredths + 25) / 50, 100);
    return static_cast<qint16>(halfCm);
}

/// @brief Reads the pressure seed from waveform packet offset 0x0A.
///        Returns -1 if the value is outside the physiologically plausible range.
int ReadPacketPressureSeedHundredths(const QByteArray& waveformPacket)
{
    if (waveformPacket.size() < 12) {
        return -1;
    }
    const unsigned char* b = reinterpret_cast<const unsigned char*>(waveformPacket.constData() + kG3xOffsetPressureSeed);
    const int pressureHundredths = static_cast<int>(b[0] | (b[1] << 8));
    return IsReasonablePressureHundredths(pressureHundredths) ? pressureHundredths : -1;
}

/// @brief Reads a little-endian uint16 from a raw byte pointer.
qint32 ReadUInt16LEPtr(const char* p, int offset)
{
    const unsigned char* b = reinterpret_cast<const unsigned char*>(p + offset);
    return static_cast<quint16>(b[0] | (b[1] << 8));
}

/// @brief Reads a little-endian int16 from a raw byte pointer.
qint16 ReadInt16LEPtr(const char* p, int offset)
{
    return static_cast<qint16>(ReadUInt16LEPtr(p, offset));
}

/// @brief Decodes the full timestamp of a 32-byte EVT record, including milliseconds.
///
/// The whole-second part is the standard 6-byte G3X timestamp at 0x14.  The
/// little-endian uint16 immediately after it, at 0x1A, carries the milliseconds
/// within that second (confirmed 2026-08-05):
///
///   - Across 246,260 records of one card the field never exceeded 999, and its
///     values were spread evenly over 0-999 (about 24,600 per 100 ms decile).
///   - Within a run of records sharing the same whole second it is non-decreasing
///     in file order for 99.7% of pairs; every exception is a transition between
///     two different record types, which are not strictly interleaved.
///   - The 0x42 pressure records are emitted on a 30 s timer.  Including this field
///     resolves that interval to 30031 ms with an interquartile range of 32 ms;
///     an unrelated value would have scattered it across a full second.
///   - Inspiration-to-expiration intervals (0x0C -> 0x0D) change from a comb at
///     0 s / 1 s into a smooth distribution with a median of 842 ms.
///
/// PAP-Link rounds this to the nearest second for display; OSCAR event lists store
/// milliseconds natively, so the value is carried through unrounded.
///
/// @param rec Pointer to the start of a 32-byte EVT record.
/// @param out Receives the decoded timestamp.
/// @return false if the whole-second part is not a valid date/time.
bool DecodeG3xEvtTimestamp(const char* rec, QDateTime* out)
{
    if (!DecodeG3xTimestamp(rec, 0x14, out)) {
        return false;
    }

    // Guard against a corrupt record: only a value the field is known to take is
    // applied, so a bad read leaves the whole-second timestamp intact.
    const qint32 millis = ReadUInt16LEPtr(rec, 0x1A);
    if (millis >= 0 && millis <= 999) {
        *out = out->addMSecs(millis);
    }
    return true;
}

// ============================================================
// Pressure accumulation helpers
// ============================================================

/// @brief Merges a pressure update from the EVT stream into the running
///        current-state struct.  Only pressure fields are carried from EVT;
///        all other vitals are read directly from each waveform packet.
void MergeSampleValues(const G3xSampleValues& update, G3xSampleValues* current)
{
    if (!current) {
        return;
    }
    if (update.hasIPAP) {
        current->hasIPAP      = true;
        current->ipapHundredths = update.ipapHundredths;
    }
    if (update.hasEPAP) {
        current->hasEPAP      = true;
        current->epapHundredths = update.epapHundredths;
    }
}

// ============================================================
// Packet construction helpers
// ============================================================

/// @brief Builds a BmcWaveformPacket carrying only the current pressure state.
///
/// All other fields (leak, tidal volume, minute ventilation, respiratory rate,
/// I:E ratio, pressure trend) are populated directly from the waveform packet
/// after this function returns.
///
/// The returned packet is constructed via the legacy 0x100-byte buffer so that
/// IPAP/EPAP are encoded in the format expected by downstream consumers.
BmcWaveformPacket BuildLegacyCompatiblePacket(const QDateTime& timestamp,
                                               const G3xSampleValues& values)
{
    char buffer[kLegacyWaveformPacketSize] = {0};
    SetUInt16LE(buffer, 0x00, 0xAAAD); // packet magic

    if (values.hasIPAP) {
        SetInt16LE(buffer, 0x04, PressureHundredthsToRawHalfCm(values.ipapHundredths));
    }
    if (values.hasEPAP) {
        SetInt16LE(buffer, 0x06, PressureHundredthsToRawHalfCm(values.epapHundredths));
    }

    // Embed timestamp so the packet is self-describing.
    SetUInt16LE(buffer, 0xF8, static_cast<quint16>(timestamp.date().year()));
    buffer[0xFA] = static_cast<char>(timestamp.date().month());
    buffer[0xFB] = static_cast<char>(timestamp.date().day());
    buffer[0xFC] = static_cast<char>(timestamp.time().hour());
    buffer[0xFD] = static_cast<char>(timestamp.time().minute());
    buffer[0xFE] = static_cast<char>(timestamp.time().second());

    return BmcWaveformPacket(buffer);
}

/// @brief Copies the flow and pressure-wave waveform regions from a raw G3X
///        waveform packet into a legacy BmcWaveformPacket.
///
/// Each source region contains 100 int16 LE samples.  BMC writes each value
/// as an identical pair (50 discrete values × 2 = 100 stored), so the
/// resampler naturally handles the redundancy.
///
/// Flow abnormality data (region at 0x510) is currently not displayed pending
/// further validation.  The FlowAbnormality arrays are zeroed.
void ApplyFlowWaveformFromG3xPacket(const QByteArray& waveformPacket,
                                     BmcWaveformPacket* legacyPacket)
{
    if (!legacyPacket) {
        return;
    }

    // Verify the packet is large enough to contain all waveform regions.
    const int requiredSize = qMax(
        kG3xFlowRegionOffset        + (kG3xFlowRegionSampleCount        * 2),
        qMax(
            kG3xPressureWaveRegionOffset + (kG3xPressureWaveRegionSampleCount * 2),
            kG3xMaskPressureRegionOffset + (kG3xMaskPressureRegionSampleCount * 2)));
    if (waveformPacket.size() < requiredSize) {
        return;
    }

    const char* packetData = waveformPacket.constData();

    // Flow abnormality is not yet validated; zero the output arrays explicitly.
    std::fill_n(legacyPacket->Raw.FlowAbnormality, kG3xWaveformOutputSampleCount, qint16(0));
    std::fill_n(legacyPacket->FlowAbnormality,     kG3xWaveformOutputSampleCount, quint16(0));

    for (int i = 0; i < kG3xWaveformOutputSampleCount; ++i) {
        // --- Flow ---
        // Map output index i into the 100-sample source region.
        const int srcFlow = (i * (kG3xFlowRegionSampleCount - 1)) / (kG3xWaveformOutputSampleCount - 1);
        const qint16 rawFlow = qBound<qint16>(
            -kG3xFlowRawClamp,
            ReadInt16LEPtr(packetData, kG3xFlowRegionOffset + (srcFlow * 2)),
            kG3xFlowRawClamp);
        legacyPacket->Raw.Flow[i] = rawFlow;
        legacyPacket->Flow[i]     = rawFlow / 10.0f;

        // --- Pressure wave (0x380) ---
        // Signed 16-bit, hundredths of cmH2O; values in the 400–1600 range during therapy
        // (pressure-like, slowly varying), limited to 0..40.00 cmH2O.
        const int srcPressure = (i * (kG3xPressureWaveRegionSampleCount - 1)) / (kG3xWaveformOutputSampleCount - 1);
        const qint16 rawPressureWave = BmcG3xPressureWaveToHundredths(
            ReadInt16LEPtr(packetData, kG3xPressureWaveRegionOffset + (srcPressure * 2)));
        legacyPacket->Raw.PressureWave[i] = rawPressureWave;
        legacyPacket->PressureWave[i]     = rawPressureWave;

        // --- Mask pressure (0x24A) ---
        // Decoded as signed 16-bit, 100 source samples resampled to 50 output samples.
        // Clamped to [0, max]: negative values are suppressed (not plotted below zero line).
        const int srcMask = (i * (kG3xMaskPressureRegionSampleCount - 1)) / (kG3xWaveformOutputSampleCount - 1);
        const qint16 rawMaskPressure = qBound<qint16>(
            qint16(0),
            ReadInt16LEPtr(packetData, kG3xMaskPressureRegionOffset + (srcMask * 2)),
            kG3xMaskPressureRawClamp);
        legacyPacket->Raw.MaskPressure[i] = rawMaskPressure;
        legacyPacket->MaskPressure[i]     = rawMaskPressure;
    }
}

/// @brief Returns true when a G3X `.idx` at @p basePath has the data files needed to import.
///
/// Either the first waveform file (`.000`) or the event stream (`.evt`) qualifies.  Some
/// firmware (G3 A20, internal build SC.76) writes no waveform files at all: every IDX record
/// has a zero waveform length and the nights are imported from the EVT stream alone.
///
/// OSCAR's own backup of a card qualifies too: there the waveform is held as a night
/// archive (CardArchive, GitLab #380) in place of the .00x files.
bool HasG3xDataFiles(const QString& basePath)
{
    const QString folder = QFileInfo(basePath).absolutePath();
    // An archive written by a later version of OSCAR is not something this build can read.
    if (CardArchive::isArchive(folder) && CardArchive::isNewerFormat(folder)) {
        return false;
    }
    return QFile::exists(basePath + ".000") || QFile::exists(basePath + ".evt")
           || CardArchive::isArchive(folder);
}

} // end anonymous namespace

/*
  The samples are signed. While the machine starts, or with the mask off, the sensor reads
  slightly below zero (-0.01 to -1.25 cmH2O on a G3 B20A). Read as unsigned, those were
  65535 downwards and were limited to 40.00 cmH2O, which set the Mask Pressure maximum and
  flattened the graph (GitLab #419). Below zero is stored as zero, like the 0x24A region.
*/
qint16 BmcG3xPressureWaveToHundredths(qint16 raw)
{
    return qBound<qint16>(qint16(0), raw, kG3xPressureWaveRawClamp);
}

BmcG3xPacketPressure BmcG3xPacketPressureHundredths(int trendEpap, int trendIpap,
                                                    int knownEpap, int knownIpap)
{
    BmcG3xPacketPressure pressure;
    if (trendEpap > 0) {
        pressure.epapHundredths = trendEpap;
        pressure.ipapHundredths = trendIpap;
    } else {
        // The packet built by BuildLegacyCompatiblePacket() holds these in the legacy
        // half-cmH2O unit.  Left as they were, a known 4.00 cmH2O was stored as 8 and
        // shown as 0.08 cmH2O, which became the session's minimum pressure (GitLab #419).
        // Seen on the first packet of a session, whose trend fields are still zero.
        pressure.epapHundredths = knownEpap;
        pressure.ipapHundredths = knownIpap;
    }
    return pressure;
}

int BmcG3xPacketLeakTenths(const QByteArray& packet)
{
    if (packet.size() < kG3xOffsetLeak + 2) {
        return 0;
    }
    return ConvertG3xLeakRawToTenths(ReadUInt16LEPtr(packet.constData(), kG3xOffsetLeak),
                                     G3xLeakScaleTenthsPerRawUnit());
}

void BmcG3xHoldLastPressureToEnd(QList<BmcPressureSnapshot>& snapshots, const QDateTime& sessionEnd)
{
    // Same closing time as the no-marker session built in ReadDateSession(), and as the
    // session's own last moment (BmcLoaderTask sets it to EndTimestamp - 1 s).
    const QDateTime closing = sessionEnd.addSecs(-1);
    if (snapshots.isEmpty() || snapshots.last().Timestamp >= closing) {
        return;
    }
    BmcPressureSnapshot held = snapshots.last();
    held.Timestamp = closing;
    snapshots.append(held);
}

QList<BmcG3xEvtSessionWindow> BmcG3xPairEvtSessionMarkers(QVector<QDateTime> starts,
                                                          QVector<QDateTime> ends,
                                                          const QVector<QDateTime>& recordTimes)
{
    std::sort(starts.begin(), starts.end());
    std::sort(ends.begin(), ends.end());

    QList<BmcG3xEvtSessionWindow> sessions;
    auto unusedEnds = ends.cbegin();   // a stop pairs with one start at most
    for (int i = 0; i < starts.size(); ++i) {
        const QDateTime& start = starts.at(i);
        const QDateTime nextStart = (i + 1 < starts.size()) ? starts.at(i + 1) : QDateTime();

        // The first stop at or after this start, unless it belongs after the next start.
        // Pairing by time rather than by index keeps one lost stop from shifting the rest.
        QDateTime end;
        const auto it = std::lower_bound(unusedEnds, ends.cend(), start);
        if (it != ends.cend() && (!nextStart.isValid() || *it <= nextStart)) {
            end = *it;
            unusedEnds = it + 1;
        } else {
            // No stop: the session lasts as long as the card has records for it.
            for (const QDateTime& t : recordTimes) {
                if (t > start && (!nextStart.isValid() || t < nextStart) &&
                    (!end.isValid() || t > end)) {
                    end = t;
                }
            }
            if (!end.isValid()) {
                qDebug() << "BmcG3xData EVT: session starting" << start
                         << "has no stop marker and no later record - not imported";
                continue;
            }
            qDebug() << "BmcG3xData EVT: session starting" << start
                     << "has no stop marker - ending it at its last record" << end;
        }
        sessions.append(BmcG3xEvtSessionWindow{start, end});
    }
    return sessions;
}

int BmcG3xRespEventDurationSeconds(int durationMs)
{
    return durationMs <= 0 ? 0 : (durationMs + 500) / 1000;
}

QList<BmcG3xEvtSessionWindow> BmcG3xUncoveredStretches(const QList<BmcG3xEvtSessionWindow>& evtSessions,
                                                      QList<BmcG3xEvtSessionWindow> covered,
                                                      int minSeconds)
{
    std::sort(covered.begin(), covered.end(),
              [](const BmcG3xEvtSessionWindow& a, const BmcG3xEvtSessionWindow& b) { return a.Start < b.Start; });

    QList<BmcG3xEvtSessionWindow> stretches;
    const auto add = [&stretches, minSeconds](const QDateTime& from, const QDateTime& to) {
        if (from.msecsTo(to) >= minSeconds * 1000LL) {
            stretches.append(BmcG3xEvtSessionWindow{from, to});
        }
    };

    for (const BmcG3xEvtSessionWindow& session : evtSessions) {
        QDateTime uncoveredFrom = session.Start;
        for (const BmcG3xEvtSessionWindow& wave : covered) {
            if (wave.End <= uncoveredFrom || wave.Start >= session.End) {
                continue;       // this run of waveform lies outside what is left of the session
            }
            if (wave.Start > uncoveredFrom) {
                add(uncoveredFrom, wave.Start);
            }
            uncoveredFrom = qMax(uncoveredFrom, wave.End);
        }
        if (session.End > uncoveredFrom) {
            add(uncoveredFrom, session.End);
        }
    }
    return stretches;
}

// ============================================================
// BmcG3xData — public interface
// ============================================================

BmcG3xData::BmcG3xData() { }

BmcG3xData::BmcG3xData(const QString& path)
    : BmcG3xData()
{
    QString tmpPath(path);
    if (!tmpPath.endsWith(QDir::separator())) {
        tmpPath.append(QDir::separator());
    }
    dirPath = tmpPath;
    ResolveIdxFile();
}

bool BmcG3xData::DirectoryHasBmcG3xData(const QString& path)
{
    QDir dir(path);
    if (!dir.exists()) {
        return false;
    }

    const QFileInfoList idxCandidates = dir.entryInfoList(QStringList() << "*.idx", QDir::Files);
    for (const QFileInfo& idxInfo : idxCandidates) {
        QFile idxFile(idxInfo.absoluteFilePath());
        if (!idxFile.open(QIODevice::ReadOnly)) {
            continue;
        }
        const QByteArray header = idxFile.read(32);
        idxFile.close();
        if (!IsG3xIdxHeader(header)) {
            continue;
        }
        const QString basePath = idxInfo.absolutePath() + QDir::separator() + idxInfo.completeBaseName();
        if (HasG3xDataFiles(basePath)) {
            return true;
        }
    }
    return false;
}

void BmcG3xData::ReadData()
{
    if (!ResolveIdxFile()) {
        throw std::invalid_argument("BmcG3xData: Missing G3X index file");
    }

    QFile idxFile(idxFilePath);
    if (!idxFile.open(QIODevice::ReadOnly)) {
        throw std::invalid_argument("BmcG3xData: Could not open G3X index file");
    }

    const QByteArray idxBytes = idxFile.readAll();
    idxFile.close();

    ParseMachineInfo(idxBytes);
    ParseWaveformRingGeometry(idxBytes);
    ParseIdxRecords(idxBytes);
}

BmcMachineInfo BmcG3xData::ReadMachineInfo()
{
    if (!machineInfo.SerialNumber.isEmpty() || !machineInfo.Model.isEmpty()) {
        return machineInfo;
    }
    if (!ResolveIdxFile()) {
        return machineInfo;
    }

    QFile idxFile(idxFilePath);
    if (!idxFile.open(QIODevice::ReadOnly)) {
        return machineInfo;
    }

    const QByteArray idxBytes = idxFile.readAll();
    idxFile.close();

    ParseMachineInfo(idxBytes);
    return machineInfo;
}

// ============================================================
// BmcG3xData::ReadDateSession — main import entry point
// ============================================================

/// @brief Reads all waveform packets and EVT records for one calendar day and
///        returns a fully populated BmcDateSession.
///
/// Processing order:
///   1. Parse the EVT stream for the day window:
///      - Respiratory events (0x01–0x0A) and snores (0x0B) → dateSession.RespiratoryEvents.
///      - Therapy pressure snapshots (0x42) → timedSampleUpdates (pressure only).
///   2. Seed the initial pressure state from the IDX daily summary if EVT
///      provides no pressure records.
///   3. Iterate waveform packets in file order:
///      a. Merge any EVT pressure updates whose timestamp precedes the packet.
///      b. Read all vitals directly from the packet (leak, TV, MV, RR,
///         pressure trend, inspiration/expiration times).
///      c. Build a BmcWaveformPacket and append to dateSession.Waveforms.
///   4. Split the waveform list into BmcSession objects on gaps ≥ 5 seconds.
///   5. Assign respiratory events to the session whose window contains them.
BmcDateSession BmcG3xData::ReadDateSession(QDate aDate)
{
    // ---- Locate the IDX entry for this date ----
    const G3xDayEntry* dayEntry = nullptr;
    for (const G3xDayEntry& entry : dayEntries) {
        if (entry.Date == aDate) {
            dayEntry = &entry;
            break;
        }
    }
    // Backward-compatible fallback: match on waveform timestamp date.
    if (!dayEntry) {
        for (const G3xDayEntry& entry : dayEntries) {
            if (entry.StartTimestamp.date() == aDate) {
                dayEntry = &entry;
                break;
            }
        }
    }
    if (!dayEntry) {
        throw std::invalid_argument("No G3X session with that date could be found");
    }

    // Archive mode: fetch the night's segment now.  If it cannot be read, carry on exactly
    // as for a night whose waveform the ring had overwritten: events only, timed from noon
    // of its date as ParseIdxRecords() does for a record without waveform.
    std::vector<WaveSpan> waveSpans;
    G3xDayEntry eventsOnlyEntry;
    if (archive != nullptr && dayEntry->HasSegment) {
        waveSpans = OpenWaveSpans(*dayEntry);
        if (waveSpans.empty()) {
            eventsOnlyEntry = *dayEntry;
            eventsOnlyEntry.HasSegment      = false;
            eventsOnlyEntry.WaveStartOffset = 0;
            eventsOnlyEntry.WaveEndOffset   = 0;
            eventsOnlyEntry.WaveLength      = 0;
            eventsOnlyEntry.StartTimestamp  = QDateTime(dayEntry->Date, QTime(12, 0, 0));
            eventsOnlyEntry.EndTimestamp    = eventsOnlyEntry.StartTimestamp.addSecs(
                dayEntry->ItDurationSeconds > 0 ? dayEntry->ItDurationSeconds : 3600);
            dayEntry = &eventsOnlyEntry;
        }
    }

    // ---- Populate session metadata ----
    BmcDateSession dateSession;
    dateSession.StartTime        = dayEntry->StartTimestamp;
    dateSession.DurationMinutes  = std::max(1, static_cast<int>(
        dayEntry->StartTimestamp.secsTo(dayEntry->EndTimestamp) / 60));
    dateSession.MachineInfo      = ReadMachineInfo();
    // MacineSettings keeps its default initializers: zeroing it with memset (as
    // before) was undefined for its QDate and turned the -1 "not known" trigger and
    // rise time settings into real values (0 = Auto / Min).
    dateSession.MacineSettings.Mode = BmcMode::CPAP;

    // ---- Phase 1: Parse EVT stream ----
    // Collect therapy pressure updates and respiratory events.

    QList<G3xTimedSampleUpdate> timedSampleUpdates;
    bool hasEvtPressureUpdates  = false;
    int  evtPressureUpdateCount = 0;

    QVector<G3xRawRespEvent>  rawRespEvents;
    QVector<QDateTime>        rawInspirationTimestamps;
    QVector<BmcFlowLimitEvent> rawFlEvents;
    int rawRespType01Count = 0;
    int rawRespType02Count = 0;
    int rawRespType03Count = 0;
    int rawRespType04Count = 0;
    int rawRespType07Count = 0;
    int rawRespType08Count = 0;
    int rawRespType09Count = 0;  // counts 0x09 PB marker records (for BMCDEBUG)
    int rawRespType0ACount = 0;
    QVector<BmcRespiratoryEvent> rawPbEvents;  // PB episodes from 0x09 records
    QVector<BmcRespiratoryEvent> rawSnoreEvents;  // Snores from 0x0B records

    // Collected for EVT-only session boundary detection (waveLen == 0).
    QVector<QDateTime> evtSessionStarts;
    QVector<QDateTime> evtSessionEnds;
    QVector<QDateTime> evtRecordTimes;   // every record, to end a session whose stop is missing

    const QString evtFilePath = fileBasePath + ".evt";
    QFile evtFile(evtFilePath);
    if (evtFile.open(QIODevice::ReadOnly)) {
        const qint64 safeStart = std::min<qint64>(dayEntry->EventStartOffset, evtFile.size());
        const qint64 safeEnd   = std::min<qint64>(dayEntry->EventEndOffset,   evtFile.size());
        if (safeEnd > safeStart) {
            // EventStartOffset in the IDX is not guaranteed to fall on a 32-byte record
            // boundary (confirmed for at least one device whose offset falls 16 bytes into
            // a record).  Round down to the nearest boundary; the AE AA magic check will
            // skip the partial record fragment at the start.
            const qint64 alignedStart = (safeStart / kG3xEvtRecordSize) * kG3xEvtRecordSize;
            evtFile.seek(alignedStart);
            const QByteArray evtBytes = evtFile.read(static_cast<qint64>(safeEnd - alignedStart));

            for (int offset = 0; offset + kG3xEvtRecordSize <= evtBytes.size(); offset += kG3xEvtRecordSize) {
                const char* rec = evtBytes.constData() + offset;

                // Each EVT record begins with magic bytes AE AA.
                if (static_cast<unsigned char>(rec[0]) != 0xAE ||
                    static_cast<unsigned char>(rec[1]) != 0xAA) {
                    continue;
                }

                // 0x1A is the millisecond part of the timestamp and is folded in by
                // DecodeG3xEvtTimestamp(); it is not a separate payload field.
                QDateTime evtTime;
                if (!DecodeG3xEvtTimestamp(rec, &evtTime)) {
                    continue;
                }
                evtRecordTimes.append(evtTime);

                const int messageType = static_cast<unsigned char>(rec[0x10]);
                const int value2      = ReadUInt16LEPtr(rec, 0x1C);

                switch (messageType) {
                case kG3xEvtTypePressure: {
                    // value2 (0x1C) = EPAP; unk1e (0x1E) = IPAP (both hundredths cmH2O).
                    // For CPAP/APAP with no pressure support IPAP = EPAP so both fields are equal.
                    const int epapHundredths = value2;
                    const int ipapHundredths = ReadUInt16LEPtr(rec, 0x1E);
                    if (IsReasonablePressureHundredths(epapHundredths)) {
                        G3xSampleValues sample;
                        sample.hasEPAP        = true;
                        sample.epapHundredths = epapHundredths;
                        // Use IPAP if valid; otherwise fall back to EPAP (CPAP mode).
                        sample.hasIPAP        = true;
                        sample.ipapHundredths = IsReasonablePressureHundredths(ipapHundredths)
                                                ? ipapHundredths
                                                : epapHundredths;
                        timedSampleUpdates.append(G3xTimedSampleUpdate{evtTime.toSecsSinceEpoch(), sample});
                        hasEvtPressureUpdates = true;
                        ++evtPressureUpdateCount;
                    }
                    break;
                }

                case kG3xEvtTypeUH:
                case kG3xEvtTypeUA:
                case kG3xEvtTypeOSA:
                case kG3xEvtTypeCSA:
                case kG3xEvtTypeOH:
                case kG3xEvtTypeCH:
                case kG3xEvtTypeRERA:
                    // Respiratory events: value2 = duration in milliseconds (confirmed 2026-03-25).
                    // Timestamp marks the START of the event (confirmed 2026-04-03 by PAP-Link position comparison).
                    switch (messageType) {
                    case kG3xEvtTypeUH:   ++rawRespType01Count; break;
                    case kG3xEvtTypeUA:   ++rawRespType02Count; break;
                    case kG3xEvtTypeOSA:  ++rawRespType03Count; break;
                    case kG3xEvtTypeCSA:  ++rawRespType04Count; break;
                    case kG3xEvtTypeOH:   ++rawRespType07Count; break;
                    case kG3xEvtTypeCH:   ++rawRespType08Count; break;
                    case kG3xEvtTypeRERA: ++rawRespType0ACount; break;
                    default: break;
                    }
                    rawRespEvents.append(G3xRawRespEvent{messageType, value2, evtTime});
                    break;

                case kG3xEvtTypePBMarker:
                {
                    // Periodic breathing episode start marker (confirmed 2026-03-30).
                    // Unlike other respiratory events, timestamp marks the START of the episode.
                    // Duration is a uint32 at offset 0x1C: low 16 bits (value2) | high 16 bits at 0x1E.
                    ++rawRespType09Count;
                    const quint32 durationMs = static_cast<quint32>(value2) |
                                               (static_cast<quint32>(ReadUInt16LEPtr(rec, 0x1E)) << 16);
                    BmcRespiratoryEvent pbEvt;
                    pbEvt.EventType       = BmcRespiratoryEventType::PB;
                    pbEvt.StartTime       = evtTime;
                    // Round to the nearest second (matching the respiratory event path in
                    // Phase 2); OSCAR stores event durations as whole seconds.
                    pbEvt.DurationSeconds = static_cast<int>(durationMs / 1000.0 + 0.5);
                    pbEvt.EndTime         = pbEvt.StartTime.addSecs(pbEvt.DurationSeconds);
                    rawPbEvents.append(pbEvt);
                    break;
                }

                case kG3xEvtTypeSnore:
                {
                    // Snore: a point event at the record timestamp.  value2 (sub-second
                    // to a few seconds) is not carried, so the duration stays zero and
                    // the respiratory-event 10-180 s clamp does not apply.
                    BmcRespiratoryEvent snoreEvt;
                    snoreEvt.EventType       = BmcRespiratoryEventType::Snore;
                    snoreEvt.StartTime       = evtTime;
                    snoreEvt.EndTime         = evtTime;
                    snoreEvt.DurationSeconds = 0;
                    rawSnoreEvents.append(snoreEvt);
                    break;
                }

                case kG3xEvtTypeBreathInspiration:
                    // Per-breath inspiration marker; one record per breath cycle.
                    // Collected for AASM-based PB detection in Phase 2b.
                    rawInspirationTimestamps.append(evtTime);
                    break;

                case kG3xEvtTypeBreathExpiration:
                    // Per-breath expiration marker; not currently decoded.
                    break;

                case kG3xEvtTypeFlowLimitMild:
                case kG3xEvtTypeFlowLimitModerate:
                case kG3xEvtTypeFlowLimitSevere:
                {
                    // Flow limitation point events — confirmed by PAP-Link alignment.
                    // Collected here and assigned to sessions after the loop.
                    int grade = 0;
                    switch (messageType) {
                    case kG3xEvtTypeFlowLimitMild:     grade = 1; break;
                    case kG3xEvtTypeFlowLimitModerate: grade = 2; break;
                    case kG3xEvtTypeFlowLimitSevere:   grade = 3; break;
                    default: break;
                    }
                    BmcFlowLimitEvent flEvt;
                    flEvt.Timestamp  = evtTime;
                    flEvt.Grade      = grade;
                    flEvt.DurationMs = value2; // milliseconds, same convention as respiratory events
                    rawFlEvents.append(flEvt);
                    break;
                }

                case kG3xEvtTypeSessionStart:
                    // Collected for EVT-only session building when no waveform data exists.
                    evtSessionStarts.append(evtTime);
                    break;
                case kG3xEvtTypeSessionEnd:
                    evtSessionEnds.append(evtTime);
                    break;

                default:
                    // All other EVT message types are not currently decoded.
                    break;
                }
            }
        }
        evtFile.close();
    }

    // If no pressure records exist in the indexed day slice, perform a full-file
    // scan restricted to message 0x42 near the day window.  This handles cases
    // where EVT timestamps are shifted relative to the IDX date boundary.
    if (!hasEvtPressureUpdates) {
        QFile evtFallbackFile(evtFilePath);
        if (evtFallbackFile.open(QIODevice::ReadOnly)) {
            const QByteArray evtBytes = evtFallbackFile.readAll();
            evtFallbackFile.close();

            // Allow a ±12-hour window around the waveform timestamps, and also
            // accept records dated one day either side of the target date.
            const qint64 startWindowSec = dayEntry->StartTimestamp.toSecsSinceEpoch() - (12 * 60 * 60);
            const qint64 endWindowSec   = dayEntry->EndTimestamp.toSecsSinceEpoch()   + (12 * 60 * 60);
            const QDate  dateWindowStart = aDate.addDays(-1);
            const QDate  dateWindowEnd   = aDate.addDays(1);
            int fallbackPressureUpdates = 0;
            int scanned42 = 0;
            int inTimeWindow42 = 0;
            int inDateWindow42 = 0;

            for (int offset = 0; offset + kG3xEvtRecordSize <= evtBytes.size(); offset += kG3xEvtRecordSize) {
                const char* rec = evtBytes.constData() + offset;
                if (static_cast<unsigned char>(rec[0]) != 0xAE ||
                    static_cast<unsigned char>(rec[1]) != 0xAA) {
                    continue;
                }
                if (static_cast<unsigned char>(rec[0x10]) != kG3xEvtTypePressure) {
                    continue;
                }
                ++scanned42;

                QDateTime evtTime;
                if (!DecodeG3xEvtTimestamp(rec, &evtTime)) {
                    continue;
                }

                const qint64 evtSec      = evtTime.toSecsSinceEpoch();
                const bool   inTimeWindow = (evtSec >= startWindowSec && evtSec <= endWindowSec);
                const bool   inDateWindow = (evtTime.date() >= dateWindowStart && evtTime.date() <= dateWindowEnd);
                if (inTimeWindow) { ++inTimeWindow42; }
                if (inDateWindow) { ++inDateWindow42; }
                if (!inTimeWindow && !inDateWindow) {
                    continue;
                }

                const int epapHundredths = ReadUInt16LEPtr(rec, 0x1C);
                const int ipapHundredths = ReadUInt16LEPtr(rec, 0x1E);
                if (!IsReasonablePressureHundredths(epapHundredths)) {
                    continue;
                }

                G3xSampleValues sample;
                sample.hasEPAP        = true;
                sample.epapHundredths = epapHundredths;
                sample.hasIPAP        = true;
                sample.ipapHundredths = IsReasonablePressureHundredths(ipapHundredths)
                                        ? ipapHundredths
                                        : epapHundredths;
                timedSampleUpdates.append(G3xTimedSampleUpdate{evtSec, sample});
                hasEvtPressureUpdates = true;
                ++evtPressureUpdateCount;
                ++fallbackPressureUpdates;
            }

#ifdef BMCDEBUG
            qDebug() << "BmcG3xData: EVT pressure fallback scan day" << aDate.toString(Qt::ISODate)
                     << "scanned42"    << scanned42
                     << "timeWindow42" << inTimeWindow42
                     << "dateWindow42" << inDateWindow42
                     << "recovered"    << fallbackPressureUpdates;
#endif // BMCDEBUG
        }
    }

    // Sort pressure updates chronologically for the merge step below.
    std::sort(timedSampleUpdates.begin(), timedSampleUpdates.end(),
              [](const G3xTimedSampleUpdate& a, const G3xTimedSampleUpdate& b) {
                  return a.TimestampSec < b.TimestampSec;
              });

    // EVT records are not always in strict chronological order (pressure and
    // respiratory records can appear out of sequence by up to ~86 minutes).
    // Sort both raw event lists so OSCAR's EventList receives them in time
    // order; out-of-order insertion triggers costly reindex and display glitches.
    std::sort(rawRespEvents.begin(), rawRespEvents.end(),
              [](const G3xRawRespEvent& a, const G3xRawRespEvent& b) {
                  return a.Timestamp < b.Timestamp;
              });
    std::sort(rawFlEvents.begin(), rawFlEvents.end(),
              [](const BmcFlowLimitEvent& a, const BmcFlowLimitEvent& b) {
                  return a.Timestamp < b.Timestamp;
              });
    std::sort(rawSnoreEvents.begin(), rawSnoreEvents.end(),
              [](const BmcRespiratoryEvent& a, const BmcRespiratoryEvent& b) {
                  return a.StartTime < b.StartTime;
              });

    // ---- Phase 2: Map EVT respiratory events to OSCAR types ----

    if (!rawRespEvents.isEmpty()) {
        int mappedOsaCount  = 0;
        int mappedCsaCount  = 0;
        int mappedHypCount  = 0;
        int mappedOhCount   = 0;
        int mappedChCount   = 0;
        int mappedUaCount   = 0;
        int mappedReraCount = 0;
        int ignoredCount    = 0;

        for (const G3xRawRespEvent& rawEvt : rawRespEvents) {
            BmcRespiratoryEventType mappedType  = BmcRespiratoryEventType::Unknown;
            bool                    hasMappedType = true;

            switch (rawEvt.MessageType) {
            case kG3xEvtTypeUH:  mappedType = BmcRespiratoryEventType::HYP;  break;
            case kG3xEvtTypeUA:  mappedType = BmcRespiratoryEventType::UA;   break;
            case kG3xEvtTypeOSA: mappedType = BmcRespiratoryEventType::OSA;  break;
            case kG3xEvtTypeCSA: mappedType = BmcRespiratoryEventType::CSA;  break;
            // The G3X scores hypopneas by mechanism as well as reporting an
            // unclassified kind (0x01), so all three hypopnea channels can appear.
            case kG3xEvtTypeOH:  mappedType = BmcRespiratoryEventType::OH;   break;
            case kG3xEvtTypeCH:  mappedType = BmcRespiratoryEventType::CH;   break;
            case kG3xEvtTypeRERA: mappedType = BmcRespiratoryEventType::RERA; break;
            default: hasMappedType = false; break;
            }

            if (!hasMappedType) {
                ++ignoredCount;
                continue;
            }

            BmcRespiratoryEvent evt;
            evt.EventType = mappedType;
            evt.StartTime = rawEvt.Timestamp;
            // value2 encodes duration in milliseconds (confirmed 2026-03-25).  It is taken
            // as recorded, however short: see BmcG3xRespEventDurationSeconds() (#469).
            evt.DurationSeconds = BmcG3xRespEventDurationSeconds(rawEvt.Value2Millis);
            evt.EndTime = evt.StartTime.addSecs(evt.DurationSeconds);
            dateSession.RespiratoryEvents.append(evt);

            switch (mappedType) {
            case BmcRespiratoryEventType::OSA:  ++mappedOsaCount;  break;
            case BmcRespiratoryEventType::CSA:  ++mappedCsaCount;  break;
            case BmcRespiratoryEventType::HYP:  ++mappedHypCount;  break;
            case BmcRespiratoryEventType::OH:   ++mappedOhCount;   break;
            case BmcRespiratoryEventType::CH:   ++mappedChCount;   break;
            case BmcRespiratoryEventType::UA:   ++mappedUaCount;   break;
            case BmcRespiratoryEventType::RERA: ++mappedReraCount; break;
            default: break;
            }
        }

#ifdef BMCDEBUG
        qDebug() << "BmcG3xData respiratory summary day" << aDate.toString(Qt::ISODate)
                 << "raw01(UH)"   << rawRespType01Count
                 << "raw02(UA)"   << rawRespType02Count
                 << "raw03(OSA)"  << rawRespType03Count
                 << "raw04(CSA)"  << rawRespType04Count
                 << "raw07(OH)"   << rawRespType07Count
                 << "raw08(CH)"   << rawRespType08Count
                 << "raw09(PB)"   << rawRespType09Count
                 << "raw0A(RERA)" << rawRespType0ACount
                 << "mappedUA"    << mappedUaCount
                 << "mappedOSA"   << mappedOsaCount
                 << "mappedCSA"   << mappedCsaCount
                 << "mappedHYP"   << mappedHypCount
                 << "mappedOH"    << mappedOhCount
                 << "mappedCH"    << mappedChCount
                 << "mappedRERA"  << mappedReraCount
                 << "ignored"     << ignoredCount;

#endif // BMCDEBUG
    }

    // ---- Phase 2b: Collect PB episodes from EVT 0x09 records ----
    //
    // EVT type 0x09 is a periodic breathing episode marker (confirmed 2026-03-30 via
    // Lijunjun data).  Unlike other respiratory events, the timestamp marks the START
    // of the episode.  Duration is uint32 at offset 0x1C (low 16 bits = value2,
    // high 16 bits at 0x1E), in milliseconds.

    for (const BmcRespiratoryEvent& pbEvt : rawPbEvents) {
        dateSession.RespiratoryEvents.append(pbEvt);
    }
#ifdef BMCDEBUG
    qDebug() << "BmcG3xData PB day" << aDate.toString(Qt::ISODate)
             << "episodes" << rawPbEvents.size();
#endif // BMCDEBUG

    // ---- Phase 2b': Collect snores from EVT 0x0B records ----

    for (const BmcRespiratoryEvent& snoreEvt : rawSnoreEvents) {
        dateSession.RespiratoryEvents.append(snoreEvt);
    }
#ifdef BMCDEBUG
    qDebug() << "BmcG3xData snore day" << aDate.toString(Qt::ISODate)
             << "events" << rawSnoreEvents.size();
#endif // BMCDEBUG

    // ---- Phase 2c: Collect flow limitation events ----

    if (!rawFlEvents.isEmpty()) {
        dateSession.FlowLimitEvents = rawFlEvents;
#ifdef BMCDEBUG
        qDebug() << "BmcG3xData FL day" << aDate.toString(Qt::ISODate)
                 << "mild"     << std::count_if(rawFlEvents.begin(), rawFlEvents.end(), [](const BmcFlowLimitEvent& e){ return e.Grade == 1; })
                 << "moderate" << std::count_if(rawFlEvents.begin(), rawFlEvents.end(), [](const BmcFlowLimitEvent& e){ return e.Grade == 2; })
                 << "severe"   << std::count_if(rawFlEvents.begin(), rawFlEvents.end(), [](const BmcFlowLimitEvent& e){ return e.Grade == 3; });
#endif // BMCDEBUG
    }

    // The pressure records of the event stream, for sessions without waveform: every
    // session of a night that has none, and the part of a session that the waveform does
    // not cover (Phase 7).  Built from the 0x42 updates collected in Phase 1, which are
    // sorted chronologically.
    QVector<BmcPressureSnapshot> evtPressureSnapshots;
    for (const G3xTimedSampleUpdate& u : timedSampleUpdates) {
        const int epap = u.Values.hasEPAP ? u.Values.epapHundredths
                                          : (u.Values.hasIPAP ? u.Values.ipapHundredths : 0);
        const int ipap = u.Values.hasIPAP ? u.Values.ipapHundredths : epap;
        if (epap > 0 || ipap > 0) {
            BmcPressureSnapshot snap;
            snap.Timestamp       = QDateTime::fromSecsSinceEpoch(u.TimestampSec);
            snap.EpapHundredths  = epap;
            snap.IpapHundredths  = ipap;
            evtPressureSnapshots.append(snap);
        }
    }

    // Gives a session without waveform the pressure records inside its time window.
    const auto attachEvtPressure = [&evtPressureSnapshots](BmcSession* s) {
        // Snapshots carry whole seconds (G3xTimedSampleUpdate::TimestampSec) while the
        // 0x40 marker keeps its milliseconds, so the window opens at the start of the
        // marker's second.  The firmware writes the first pressure in the same
        // millisecond as the marker; compared exactly it fell before the session, which
        // lost every session's opening pressure and left short sessions with none at
        // all, so they were not imported.
        const QDateTime windowStart = s->StartTimestamp.addMSecs(-s->StartTimestamp.time().msec());
        for (const BmcPressureSnapshot& snap : evtPressureSnapshots) {
            if (snap.Timestamp >= windowStart &&
                snap.Timestamp <= s->EndTimestamp) {
                s->PressureSnapshots.append(snap);
            }
        }
        BmcG3xHoldLastPressureToEnd(s->PressureSnapshots, s->EndTimestamp);
    };

    // ---- EVT-only path (no waveform data on card) ----
    if (dayEntry->WaveLength == 0) {

        if (!evtSessionStarts.isEmpty()) {
            // Build one BmcSession per 0x40 marker, ended by its 0x41 marker.  A start
            // without a stop ends at its last record (#459).  It used to end at
            // dayEntry->EndTimestamp, which for a night without waveform is noon of the
            // IDX date + usage, hours before the start: the session got no pressure
            // records and the night was not imported.
            // A respiratory event is flagged at its end (start + duration), so its end
            // counts as a record too; otherwise the last event could be flagged after the
            // session it belongs to.
            for (const BmcRespiratoryEvent& evt : dateSession.RespiratoryEvents) {
                evtRecordTimes.append(evt.EndTime);
            }
            const QList<BmcG3xEvtSessionWindow> windows =
                BmcG3xPairEvtSessionMarkers(evtSessionStarts, evtSessionEnds, evtRecordTimes);
            for (const BmcG3xEvtSessionWindow& window : windows) {
                BmcSession* s      = new BmcSession();
                s->StartTimestamp  = window.Start;
                s->EndTimestamp    = window.End;
                attachEvtPressure(s);
                dateSession.Sessions.append(s);
            }
        } else {
            // No EVT session markers: create one synthetic session from IT block duration.
            BmcSession* s     = new BmcSession();
            s->StartTimestamp = dayEntry->StartTimestamp;
            s->EndTimestamp   = dayEntry->EndTimestamp;

            // Add two synthetic pressure snapshots (start + end) at the EPAP setting
            // so the session passes the downstream skip check and OSCAR has a pressure anchor.
            if (IsReasonablePressureHundredths(dayEntry->ItPressureEPAPHundredths)) {
                BmcPressureSnapshot snapStart;
                snapStart.Timestamp      = s->StartTimestamp;
                snapStart.EpapHundredths = dayEntry->ItPressureEPAPHundredths;
                snapStart.IpapHundredths = dayEntry->ItPressureEPAPHundredths;
                BmcPressureSnapshot snapEnd;
                snapEnd.Timestamp      = s->EndTimestamp.addSecs(-1);
                snapEnd.EpapHundredths = dayEntry->ItPressureEPAPHundredths;
                snapEnd.IpapHundredths = dayEntry->ItPressureEPAPHundredths;
                s->PressureSnapshots.append(snapStart);
                s->PressureSnapshots.append(snapEnd);
            }
            dateSession.Sessions.append(s);
        }

        // Assign respiratory and FL events to the session whose window contains them.
        // Event timestamps carry milliseconds (EVT offset 0x1A) but session boundaries
        // are whole seconds, so the window runs to the end of EndTimestamp's second.
        // Without that an event in the closing second is dropped whenever its
        // millisecond part is non-zero.
        for (BmcSession* s : dateSession.Sessions) {
            const QDateTime windowEnd = s->EndTimestamp.addMSecs(999);
            for (const BmcRespiratoryEvent& evt : dateSession.RespiratoryEvents) {
                if (evt.StartTime >= s->StartTimestamp && evt.StartTime <= windowEnd) {
                    s->RespiratoryEvents.append(evt);
                }
            }
            for (const BmcFlowLimitEvent& evt : dateSession.FlowLimitEvents) {
                if (evt.Timestamp >= s->StartTimestamp && evt.Timestamp <= windowEnd) {
                    s->FlowLimitEvents.append(evt);
                }
            }
        }

        // Machine settings from IT block (mirrors Phase 5 logic in the normal path).
        const float epapCmH2O = IsReasonablePressureHundredths(dayEntry->ItPressureEPAPHundredths)
                                    ? dayEntry->ItPressureEPAPHundredths / 100.0f
                                    : 4.0f;
        dateSession.MacineSettings.CPAP_TreatP   = epapCmH2O;
        dateSession.MacineSettings.CPAP_InitialP  = epapCmH2O;
        dateSession.MacineSettings.CPAP_ManualP   = epapCmH2O;

        int minPressureHundredths = 0;
        if (IsReasonablePressureHundredths(dayEntry->TsPressureMinHundredths))
            minPressureHundredths = dayEntry->TsPressureMinHundredths;
        else if (IsReasonablePressureHundredths(dayEntry->ItPressureMinHundredths))
            minPressureHundredths = dayEntry->ItPressureMinHundredths;

        int maxPressureHundredths = 0;
        if (IsReasonablePressureHundredths(dayEntry->TsPressureMaxHundredths))
            maxPressureHundredths = dayEntry->TsPressureMaxHundredths;
        else if (IsReasonablePressureHundredths(dayEntry->ItPressureMaxHundredths))
            maxPressureHundredths = dayEntry->ItPressureMaxHundredths;

        if (minPressureHundredths > 0) {
            dateSession.MacineSettings.APAP_IntialP = minPressureHundredths / 100.0f;
            dateSession.MacineSettings.APAP_MinAPAP = minPressureHundredths / 100.0f;
        }
        if (maxPressureHundredths > 0)
            dateSession.MacineSettings.APAP_MaxAPAP = maxPressureHundredths / 100.0f;

        dateSession.MacineSettings.Mode =
            (minPressureHundredths > 0 && maxPressureHundredths > minPressureHundredths)
                ? BmcMode::AutoCPAP
                : BmcMode::CPAP;

        // Real settings supersede the inference above.  Prefer this day's own TS block from
        // the IDX — it records what was in force that night — and fall back to the .set
        // file (the device's *current* config) only when the record carried no TS block.
        if (!DecodeTsBlock(dayEntry->TsBlock, dateSession.MacineSettings)) {
            ApplySetFileSettings(dateSession.MacineSettings);
        }

        return dateSession;
    }
    // ---- End EVT-only path — waveform path continues below ----

    // ---- Phase 3: Seed initial pressure from IDX summary ----
    // Used when no EVT pressure records were found.

    int idxPressureSeedHundredths = 0;
    if (IsReasonablePressureHundredths(dayEntry->ItPressureEPAPHundredths)) {
        idxPressureSeedHundredths = dayEntry->ItPressureEPAPHundredths;
    } else if (IsReasonablePressureHundredths(dayEntry->ItPressureMinHundredths)) {
        idxPressureSeedHundredths = dayEntry->ItPressureMinHundredths;
    } else if (IsReasonablePressureHundredths(dayEntry->TsPressureMinHundredths)) {
        idxPressureSeedHundredths = dayEntry->TsPressureMinHundredths;
    }

    // Scan EVT updates to find the first valid pressure and prime currentValues.
    G3xSampleValues currentValues;
    bool seededPressureFromEvt = false;
    for (const G3xTimedSampleUpdate& update : timedSampleUpdates) {
        if (update.Values.hasIPAP) {
            currentValues.hasIPAP       = true;
            currentValues.ipapHundredths  = update.Values.ipapHundredths;
            seededPressureFromEvt = true;
        }
        if (update.Values.hasEPAP) {
            currentValues.hasEPAP       = true;
            currentValues.epapHundredths  = update.Values.epapHundredths;
            seededPressureFromEvt = true;
        }
        if (seededPressureFromEvt) {
            // Mirror IPAP↔EPAP if only one was present.
            if (!currentValues.hasIPAP && currentValues.hasEPAP) {
                currentValues.hasIPAP       = true;
                currentValues.ipapHundredths  = currentValues.epapHundredths;
            }
            if (!currentValues.hasEPAP && currentValues.hasIPAP) {
                currentValues.hasEPAP       = true;
                currentValues.epapHundredths  = currentValues.ipapHundredths;
            }
            break;
        }
    }

    if (!seededPressureFromEvt && idxPressureSeedHundredths > 0) {
        currentValues.hasIPAP       = true;
        currentValues.ipapHundredths  = idxPressureSeedHundredths;
        currentValues.hasEPAP       = true;
        currentValues.epapHundredths  = idxPressureSeedHundredths;
    } else if (!seededPressureFromEvt) {
        // Fall back to 4 cmH2O — the lowest typical CPAP setting.
        currentValues.hasIPAP       = true;
        currentValues.ipapHundredths  = 400;
        currentValues.hasEPAP       = true;
        currentValues.epapHundredths  = 400;
    }

    // ---- Phase 4: Iterate waveform packets ----

#ifdef BMCDEBUG
    const bool diagnosticsEnabled = IsG3xDiagnosticsEnabled();
    QVector<G3xDiagRow> diagRows;
    if (diagnosticsEnabled) {
        const quint32 packetCountEstimate = std::max<quint32>(1, dayEntry->WaveLength / kG3xWaveformPacketSize);
        diagRows.reserve(static_cast<int>(packetCountEstimate));
    }
#endif // BMCDEBUG

    float  firstPressureCmH2O   = -1.0f;
    qint16 waveformRawIpapMin   = std::numeric_limits<qint16>::max();
    qint16 waveformRawIpapMax   = std::numeric_limits<qint16>::min();
    int    outOfOrderPacketCount = 0;
    qint64 lastTimestampKey      = std::numeric_limits<qint64>::min();
    QByteArray lastPacket;               // the previous packet kept, to spot an exact copy
    int    timedUpdateIndex      = 0;
    int    staleWindowPacketCount = 0;

    // The night's packets come as one or more spans: stretches of the card's ring files
    // (a night that crosses the ring's wrap point runs from the last file on into .000),
    // or in archive mode the night's archive segment.  See OpenWaveSpans().
    if (archive == nullptr) {
        waveSpans = OpenWaveSpans(*dayEntry);
    }

    for (WaveSpan& waveSpan : waveSpans) {
        QIODevice& waveformFile = *waveSpan.device;
        const qint64 localEnd   = waveSpan.end;

        qint64 cursor = waveSpan.start;
        while (cursor + kG3xWaveformPacketSize <= localEnd) {
            waveformFile.seek(cursor);
            const QByteArray waveformPacket = waveformFile.read(kG3xWaveformPacketSize);
            if (waveformPacket.size() < static_cast<int>(kG3xWaveformPacketSize)) {
                break;
            }

            // Validate packet magic (AD AA).
            if (static_cast<unsigned char>(waveformPacket.at(0)) != 0xAD ||
                static_cast<unsigned char>(waveformPacket.at(1)) != 0xAA) {
                cursor += kG3xWaveformPacketSize;
                continue;
            }

            // Validate and decode the packet timestamp (bytes 0x04–0x09).
            QDateTime packetTimestamp;
            if (!DecodeG3xTimestamp(waveformPacket.constData(), 0x04, &packetTimestamp)) {
                cursor += kG3xWaveformPacketSize;
                continue;
            }

            // A packet far outside this record's day was overwritten by a later pass
            // round the ring; it belongs to another night.
            if (!IsInG3xDayWindow(packetTimestamp, dayEntry->Date)) {
                ++staleWindowPacketCount;
                cursor += kG3xWaveformPacketSize;
                continue;
            }

            // Skip exact copies and stale ring-buffer packets.
            //
            // A packet stamped with the same second as the one before is NOT a copy (#460).
            // The device writes one packet a second but now and then stamps one a second
            // late, so two packets share a second next to a two-second step; flow runs on
            // smoothly across both.  Dropping the second packet lost its samples and, as
            // OSCAR stores the waveform as contiguous samples, drew everything after it a
            // second early (33 s by the end of one night).  Only a byte-for-byte copy of
            // the previous packet is dropped; none has been seen on any sample card.
            //
            // Allow backward jumps up to kMaxAllowedBackwardSecs to handle DST "fall back"
            // (clocks go back 1 hour). Larger backward jumps indicate stale ring-buffer
            // data from a previous recording cycle and are discarded.
            // Matches the tolerance used by the legacy BMC loader.
            constexpr qint64 kMaxAllowedBackwardSecs = 7200LL;
            const qint64 timestampKey = packetTimestamp.toSecsSinceEpoch();
            if (timestampKey == lastTimestampKey && waveformPacket == lastPacket) {
                cursor += kG3xWaveformPacketSize;
                continue;
            }
            if (lastTimestampKey != std::numeric_limits<qint64>::min() &&
                timestampKey < lastTimestampKey - kMaxAllowedBackwardSecs) {
                // Large backward jump: stale data, skip.
                ++outOfOrderPacketCount;
                cursor += kG3xWaveformPacketSize;
                continue;
            }

            // Merge any EVT pressure updates that precede this packet's timestamp.
            while (timedUpdateIndex < timedSampleUpdates.size() &&
                   timedSampleUpdates.at(timedUpdateIndex).TimestampSec <= timestampKey) {
                MergeSampleValues(timedSampleUpdates.at(timedUpdateIndex).Values, &currentValues);
                ++timedUpdateIndex;
            }

            // ---- Read vitals directly from this waveform packet ----
            const char* packetData = waveformPacket.constData();

            // Leak (0x52A), the same field and scale on every firmware (GitLab #403).
            const int leakTenths  = BmcG3xPacketLeakTenths(waveformPacket);

            // Tidal volume (0x52C): raw stored directly; scale factor TBD.
            const int rawTidalVolume = ReadUInt16LEPtr(packetData, kG3xOffsetTidalVolume);

            // Minute ventilation (0x52E): raw stored directly; scale factor TBD.
            const int rawMinuteVentilation = ReadUInt16LEPtr(packetData, kG3xOffsetMinuteVentilation);

            // SpO2 (0x08A) and pulse rate (0x08C): single-byte values, 0 when unavailable.
            const int rawSpO2      = static_cast<unsigned char>(packetData[kG3xOffsetSpO2]);
            const int rawPulseRate = static_cast<unsigned char>(packetData[kG3xOffsetPulseRate]);

            // Respiratory rate (0x530): direct breaths/min value.
            const int rawRespiratoryRate = ReadUInt16LEPtr(packetData, kG3xOffsetRespiratoryRate);

            // Pressure trend (0x76C = EPAP, 0x76E = IPAP): hundredths cmH2O.
            // Identical in CPAP mode; may differ in BiPAP mode.
            const int rawPressureTrend     = ReadUInt16LEPtr(packetData, kG3xOffsetPressureTrendEPAP);
            const int rawPressureTrendIPAP = ReadUInt16LEPtr(packetData, kG3xOffsetPressureTrendIPAP);

            // Offsets 0x074 and 0x07E were originally labelled inspiration/expiration time
            // (centiseconds), but analysis shows their sum is near-constant (~565 cs)
            // regardless of respiratory rate and they carry no correlation with RR, TV,
            // MV, or pressure.  They are NOT confirmed Ti/Te.  The I:E computation is
            // suppressed until the correct offsets are identified.
            // The raw values are still captured in the diagnostics CSV (RawUnknown074/07E).
            const int packetIePermille = 0;

            // Fall back to waveform packet pressure seed only if EVT and IDX
            // have not already provided a pressure value.
            const int packetPressureSeedHundredths = ReadPacketPressureSeedHundredths(waveformPacket);
            if (!hasEvtPressureUpdates && idxPressureSeedHundredths <= 0 &&
                packetPressureSeedHundredths > 0) {
                currentValues.hasIPAP       = true;
                currentValues.ipapHundredths  = packetPressureSeedHundredths;
                currentValues.hasEPAP       = true;
                currentValues.epapHundredths  = packetPressureSeedHundredths;
            }

            // Track the first valid pressure for machine-settings initialisation.
            if (firstPressureCmH2O < 0.0f) {
                if (currentValues.hasIPAP) {
                    firstPressureCmH2O = currentValues.ipapHundredths / 100.0f;
                } else if (currentValues.hasEPAP) {
                    firstPressureCmH2O = currentValues.epapHundredths / 100.0f;
                } else if (packetPressureSeedHundredths > 0) {
                    firstPressureCmH2O = packetPressureSeedHundredths / 100.0f;
                }
            }

            // ---- Build output packet ----
            BmcWaveformPacket legacyPacket = BuildLegacyCompatiblePacket(packetTimestamp, currentValues);

            // Populate vitals read directly from the waveform packet.
            legacyPacket.Raw.Leak           = static_cast<quint16>(qBound(0, leakTenths, 65535));
            legacyPacket.Leak               = leakTenths / 10.0f;

            legacyPacket.Raw.TidalVolume    = static_cast<qint16>(qBound(0, rawTidalVolume, 32767));
            legacyPacket.TidalVolume        = rawTidalVolume;

            legacyPacket.Raw.MinuteVentilation = static_cast<qint16>(qBound(0, rawMinuteVentilation, 32767));
            legacyPacket.MinuteVentilation     = static_cast<float>(rawMinuteVentilation);

            legacyPacket.Raw.RespiratoryRate  = static_cast<quint16>(qBound(0, rawRespiratoryRate, 65535));
            legacyPacket.RespiratoryRate      = static_cast<quint16>(qBound(0, rawRespiratoryRate, 65535));

            legacyPacket.Raw.SpO2Pct   = static_cast<quint16>(rawSpO2);
            legacyPacket.Raw.PulseRate = static_cast<quint16>(rawPulseRate);

            if (packetIePermille > 0) {
                // Store I:E as per-mille (0–1000) for Ti/Te derivation downstream.
                legacyPacket.Raw.IERatioMapped = static_cast<qint16>(packetIePermille);
                legacyPacket.IERatio           = static_cast<float>(packetIePermille) / 10.0f;
            }

            // Pressure trend: convert hundredths cmH2O to cmH2O.
            legacyPacket.Raw.PressureTrend  = static_cast<quint16>(rawPressureTrend);

            // Override Pressure / IPAP / EPAP with waveform pressure trend values.
            // 0x76C → EPAP, 0x76E → IPAP (identical in CPAP mode).
            if (kG3xUsePressureTrendForPressureChannel) {
                // Store hundredths of cmH2O directly; PressureChannelGain() returns 0.01
                // in the G3X loader so the displayed value is raw / 100 = cmH2O.
                const BmcG3xPacketPressure pressure = BmcG3xPacketPressureHundredths(
                    rawPressureTrend, rawPressureTrendIPAP,
                    currentValues.hasEPAP ? currentValues.epapHundredths : 0,
                    currentValues.hasIPAP ? currentValues.ipapHundredths : 0);
                legacyPacket.Raw.EPAP = static_cast<qint16>(pressure.epapHundredths);
                legacyPacket.Raw.IPAP = static_cast<qint16>(pressure.ipapHundredths);
                legacyPacket.EPAP     = pressure.epapHundredths / 100.0f;
                legacyPacket.IPAP     = pressure.ipapHundredths / 100.0f;
            }

            // Copy flow and pressure-wave waveform regions into the output packet.
            ApplyFlowWaveformFromG3xPacket(waveformPacket, &legacyPacket);

            dateSession.Waveforms.append(legacyPacket);
            waveformRawIpapMin = std::min<qint16>(waveformRawIpapMin, legacyPacket.Raw.IPAP);
            waveformRawIpapMax = std::max<qint16>(waveformRawIpapMax, legacyPacket.Raw.IPAP);

#ifdef BMCDEBUG
            // ---- Optionally record a diagnostics row ----
            if (diagnosticsEnabled) {
                G3xDiagRow row;
                row.TimestampSec  = timestampKey;
                row.VirtualOffset = waveSpan.virtualBase + static_cast<quint64>(cursor);

                row.RawPressureSeed            = packetPressureSeedHundredths > 0 ? packetPressureSeedHundredths : 0;
                row.RawUnknown074              = ReadUInt16LEPtr(packetData, kG3xOffsetInspirationTime);
                row.RawUnknown07E              = ReadUInt16LEPtr(packetData, kG3xOffsetExpirationTime);
                row.RawLeak                    = ReadUInt16LEPtr(packetData, kG3xOffsetLeak);
                row.RawTidalVolume             = rawTidalVolume;
                row.RawMinuteVentilation       = rawMinuteVentilation;
                row.RawRespiratoryRate         = rawRespiratoryRate;
                row.RawPressureTrend           = rawPressureTrend;

                row.CurrentIPAPHundredths = currentValues.hasIPAP ? currentValues.ipapHundredths : -1;
                row.CurrentEPAPHundredths = currentValues.hasEPAP ? currentValues.epapHundredths : -1;

                row.OutputRawIPAPHalfCm = legacyPacket.Raw.IPAP;
                row.OutputRawEPAPHalfCm = legacyPacket.Raw.EPAP;

                ComputePacketMinMax(legacyPacket.Raw.Flow,
                                    kG3xWaveformOutputSampleCount,
                                    &row.FlowMin, &row.FlowMax);
                ComputePacketMinMax(legacyPacket.Raw.PressureWave,
                                    kG3xWaveformOutputSampleCount,
                                    &row.PressureWaveMin, &row.PressureWaveMax);

                diagRows.append(row);
            }
#endif // BMCDEBUG

            lastTimestampKey = timestampKey;
            lastPacket       = waveformPacket;   // implicitly shared, no copy made
            cursor += kG3xWaveformPacketSize;
        }
    }
    waveSpans.clear();      // closes the ring files, or frees the decompressed segment

    if (staleWindowPacketCount > 0) {
        qDebug() << "BmcG3xData:" << aDate.toString(Qt::ISODate) << "skipped"
                 << staleWindowPacketCount << "waveform packets overwritten by a later night";
    }

    // If no packets were found, emit a single synthetic packet so the session
    // is not empty.
    if (dateSession.Waveforms.isEmpty() && dayEntry->StartTimestamp.isValid()) {
        BmcWaveformPacket fallback = BuildLegacyCompatiblePacket(dayEntry->StartTimestamp, currentValues);
        // Override the half-cmH2O values written by BuildLegacyCompatiblePacket with
        // hundredths of cmH2O to match PressureChannelGain() = 0.01 in the G3X loader.
        fallback.Raw.IPAP = static_cast<qint16>(currentValues.ipapHundredths);
        fallback.Raw.EPAP = static_cast<qint16>(currentValues.epapHundredths);
        dateSession.Waveforms.append(fallback);
    }

    if (firstPressureCmH2O <= 0.0f) {
        firstPressureCmH2O = 4.0f;
    }

#ifdef BMCDEBUG
    // ---- Write diagnostics CSV if requested ----
    if (diagnosticsEnabled && !diagRows.isEmpty()) {
        const QString diagPath = BuildG3xDiagnosticsPath(dateSession.MachineInfo.SerialNumber, aDate);
        if (!WriteG3xDiagnosticsCsv(diagPath, diagRows, aDate,
                                     dayEntry->WaveStartOffset, dayEntry->WaveEndOffset,
                                     dayEntry->EventStartOffset, dayEntry->EventEndOffset)) {
            qWarning() << "BmcG3xData: Failed to write diagnostics CSV:" << diagPath;
        } else {
            qDebug() << "BmcG3xData: Wrote diagnostics CSV:" << diagPath;
        }
    }
#endif // BMCDEBUG

    // ---- Phase 5: Populate machine settings ----

    dateSession.MacineSettings.CPAP_TreatP  = firstPressureCmH2O;
    dateSession.MacineSettings.CPAP_InitialP = firstPressureCmH2O;
    dateSession.MacineSettings.CPAP_ManualP  = firstPressureCmH2O;

    int minPressureHundredths = 0;
    if (IsReasonablePressureHundredths(dayEntry->TsPressureMinHundredths)) {
        minPressureHundredths = dayEntry->TsPressureMinHundredths;
    } else if (IsReasonablePressureHundredths(dayEntry->ItPressureMinHundredths)) {
        minPressureHundredths = dayEntry->ItPressureMinHundredths;
    }

    int maxPressureHundredths = 0;
    if (IsReasonablePressureHundredths(dayEntry->TsPressureMaxHundredths)) {
        maxPressureHundredths = dayEntry->TsPressureMaxHundredths;
    } else if (IsReasonablePressureHundredths(dayEntry->ItPressureMaxHundredths)) {
        maxPressureHundredths = dayEntry->ItPressureMaxHundredths;
    }

    if (minPressureHundredths > 0) {
        dateSession.MacineSettings.APAP_IntialP  = minPressureHundredths / 100.0f;
        dateSession.MacineSettings.APAP_MinAPAP  = minPressureHundredths / 100.0f;
    }
    if (maxPressureHundredths > 0) {
        dateSession.MacineSettings.APAP_MaxAPAP  = maxPressureHundredths / 100.0f;
    }

    dateSession.MacineSettings.Mode =
        (minPressureHundredths > 0 && maxPressureHundredths > minPressureHundredths)
            ? BmcMode::AutoCPAP
            : BmcMode::CPAP;

    // Real settings supersede the inference above.  Prefer this day's own TS block from the
    // IDX — it records what was in force that night — and fall back to the .set file (the
    // device's *current* config) only when the record carried no TS block.
    if (!DecodeTsBlock(dayEntry->TsBlock, dateSession.MacineSettings)) {
        ApplySetFileSettings(dateSession.MacineSettings);
    }

    // ---- Summary debug output ----
    const auto idxToDouble = [](int x100) -> double {
        return (x100 >= 0) ? (static_cast<double>(x100) / 100.0) : -1.0;
    };
#ifdef BMCDEBUG
    qDebug() << "BmcG3xData idx summary day" << aDate.toString(Qt::ISODate)
             << "ahi"          << idxToDouble(dayEntry->ItAhiX100)
             << "ai"           << idxToDouble(dayEntry->ItAiX100)
             << "hi"           << idxToDouble(dayEntry->ItHiX100)
             << "oai"          << idxToDouble(dayEntry->ItOaiX100)
             << "cai"          << idxToDouble(dayEntry->ItCaiX100)
             << "rerai"        << idxToDouble(dayEntry->ItReraIndexX100)
             << "counts_total" << dayEntry->ItEventTotalCount
             << "counts_oa"    << dayEntry->ItEventObstructiveCount
             << "counts_ca"    << dayEntry->ItEventCentralCount
             << "counts_h"     << dayEntry->ItEventHypopneaCount
             << "counts_rera"  << dayEntry->ItEventReraCount
             << "counts_other" << dayEntry->ItEventOtherCount;

    if (!dateSession.Waveforms.isEmpty()) {
        qDebug() << "BmcG3xData waveform summary day" << aDate.toString(Qt::ISODate)
                 << "wave_packets"         << dateSession.Waveforms.size()
                 << "out_of_order_packets" << outOfOrderPacketCount
                 << "stale_window_packets" << staleWindowPacketCount
                 << "evt42_updates"        << evtPressureUpdateCount
                 << "leak_scale"           << G3xLeakScaleTenthsPerRawUnit()
                 << "raw_ipap_min_halfcm"  << waveformRawIpapMin
                 << "raw_ipap_max_halfcm"  << waveformRawIpapMax
                 << "mode"                 << static_cast<int>(dateSession.MacineSettings.Mode)
                 << "ts_minmax_hundredths" << minPressureHundredths << maxPressureHundredths;
    }
#endif // BMCDEBUG

    // ---- Phase 6: Split into sessions on forward gaps ≥ 5 seconds ----
    // Only split on forward gaps (machine turned off for ≥ 5 s). Backward jumps
    // due to DST "fall back" are negative here and must not trigger a split.

    BmcSession* currentSession = new BmcSession();
    QDateTime   lastPacketTimestamp;

    for (const BmcWaveformPacket& packet : dateSession.Waveforms) {
        if (lastPacketTimestamp.isValid() &&
            lastPacketTimestamp.secsTo(packet.Timestamp) >= 5 &&
            !currentSession->Waveforms.isEmpty()) {
            currentSession->StartTimestamp = currentSession->Waveforms.first().Timestamp;
            currentSession->EndTimestamp   = currentSession->Waveforms.last().Timestamp.addSecs(1);
            dateSession.Sessions.append(currentSession);
            currentSession = new BmcSession();
        }
        currentSession->Waveforms.append(packet);
        lastPacketTimestamp = packet.Timestamp;
    }

    if (!currentSession->Waveforms.isEmpty()) {
        currentSession->StartTimestamp = currentSession->Waveforms.first().Timestamp;
        currentSession->EndTimestamp   = currentSession->Waveforms.last().Timestamp.addSecs(1);
        dateSession.Sessions.append(currentSession);
    } else {
        delete currentSession;
    }

    // Assign respiratory events to the session whose time window contains them.
    // Event timestamps carry milliseconds (EVT offset 0x1A) but session boundaries are
    // whole seconds taken from waveform packet times, so the window runs to the end of
    // EndTimestamp's second.  Without that an event in the closing second is dropped
    // whenever its millisecond part is non-zero.
    for (BmcSession* s : dateSession.Sessions) {
        const QDateTime windowEnd = s->EndTimestamp.addMSecs(999);
        for (const BmcRespiratoryEvent& evt : dateSession.RespiratoryEvents) {
            if (evt.StartTime >= s->StartTimestamp && evt.StartTime <= windowEnd) {
                s->RespiratoryEvents.append(evt);
            }
        }
        for (const BmcFlowLimitEvent& evt : dateSession.FlowLimitEvents) {
            if (evt.Timestamp >= s->StartTimestamp && evt.Timestamp <= windowEnd) {
                s->FlowLimitEvents.append(evt);
            }
        }
    }

    // ---- Phase 7: session time the event stream has but the waveform does not (#467) ----
    // The sessions above come from waveform packets.  When the ring has wrapped, an old
    // night keeps only the tail of its waveform, while the event stream still holds the
    // whole session.  Each stretch of a minute or more that the waveform does not cover
    // becomes a session without waveform, with the stretch's events and pressure, as on a
    // night that has no waveform at all.
    if (!evtSessionStarts.isEmpty()) {
        QList<BmcG3xEvtSessionWindow> covered;
        for (const BmcSession* s : dateSession.Sessions) {
            covered.append(BmcG3xEvtSessionWindow{s->StartTimestamp, s->EndTimestamp});
        }
        // As in the EVT-only path: an event's end counts as a record, for a session whose
        // stop marker is missing.
        for (const BmcRespiratoryEvent& evt : dateSession.RespiratoryEvents) {
            evtRecordTimes.append(evt.EndTime);
        }
        const QList<BmcG3xEvtSessionWindow> stretches = BmcG3xUncoveredStretches(
            BmcG3xPairEvtSessionMarkers(evtSessionStarts, evtSessionEnds, evtRecordTimes),
            covered, kBmcG3xMinEventsOnlyStretchSeconds);

        // An event that a waveform session has taken (its window runs to the end of its
        // closing second) is not given to a stretch that borders on that session as well.
        const auto takenByWaveform = [&covered](const QDateTime& when) {
            for (const BmcG3xEvtSessionWindow& wave : covered) {
                if (when >= wave.Start && when <= wave.End.addMSecs(999)) {
                    return true;
                }
            }
            return false;
        };

        for (const BmcG3xEvtSessionWindow& stretch : stretches) {
            BmcSession* s     = new BmcSession();
            s->StartTimestamp = stretch.Start;
            s->EndTimestamp   = stretch.End;
            attachEvtPressure(s);

            const QDateTime windowEnd = s->EndTimestamp.addMSecs(999);
            for (const BmcRespiratoryEvent& evt : dateSession.RespiratoryEvents) {
                if (evt.StartTime >= s->StartTimestamp && evt.StartTime <= windowEnd &&
                    !takenByWaveform(evt.StartTime)) {
                    s->RespiratoryEvents.append(evt);
                }
            }
            for (const BmcFlowLimitEvent& evt : dateSession.FlowLimitEvents) {
                if (evt.Timestamp >= s->StartTimestamp && evt.Timestamp <= windowEnd &&
                    !takenByWaveform(evt.Timestamp)) {
                    s->FlowLimitEvents.append(evt);
                }
            }
            qDebug().noquote() << "BmcG3xData:" << aDate.toString(Qt::ISODate)
                               << "no waveform from" << s->StartTimestamp.toString(Qt::ISODate)
                               << "to" << s->EndTimestamp.toString(Qt::ISODate)
                               << "- imported as a session without waveform,"
                               << s->RespiratoryEvents.size() << "events";
            dateSession.Sessions.append(s);
        }
        if (!stretches.isEmpty()) {
            std::sort(dateSession.Sessions.begin(), dateSession.Sessions.end(),
                      [](const BmcSession* a, const BmcSession* b) { return a->StartTimestamp < b->StartTimestamp; });
        }
    }

    return dateSession;
}

// ============================================================
// BmcG3xData — private helpers
// ============================================================

const QList<BmcDataLink>& BmcG3xData::GetSessionLinks() const
{
    return sessionLinks;
}

/// @brief Finds and validates the `.idx` file for this recording directory.
///
/// Sets idxFilePath and fileBasePath on success.  Returns false if no valid
/// `.idx` with a matching `.000` or `.evt` companion file is found.
bool BmcG3xData::ResolveIdxFile()
{
    if (!idxFilePath.isEmpty() && QFile::exists(idxFilePath)) {
        return true;
    }

    QDir dir(dirPath);
    if (!dir.exists()) {
        return false;
    }

    const QFileInfoList idxCandidates = dir.entryInfoList(QStringList() << "*.idx", QDir::Files);
    for (const QFileInfo& idxInfo : idxCandidates) {
        QFile idxFile(idxInfo.absoluteFilePath());
        if (!idxFile.open(QIODevice::ReadOnly)) {
            continue;
        }
        const QByteArray header = idxFile.read(32);
        idxFile.close();
        if (!IsG3xIdxHeader(header)) {
            continue;
        }
        const QString candidateBase = idxInfo.absolutePath() + QDir::separator() + idxInfo.completeBaseName();
        if (!HasG3xDataFiles(candidateBase)) {
            continue;
        }
        idxFilePath  = idxInfo.absoluteFilePath();
        fileBasePath = candidateBase;
        return true;
    }
    return false;
}

/// @brief Extracts machine serial number, model name, and firmware version from the IDX file header
///        and the companion .log file.
///
/// IDX header layout (confirmed from binary analysis, 2026-03-26):
///   0x0030 (16 bytes) — serial number (e.g. "A3125636308")
///   0x0048 (16 bytes) — part/config code (e.g. "110A40113"); NOT the product name
///   0x0100 (16 bytes) — product name (e.g. "G3 A20"); the human-readable model
///   0x0345 (20 bytes) — internal SC firmware build string (e.g. "G3-2.SC.72.01")
///
/// .log file (whole file scanned for "<platform>-<major>.<n>.<n>.<n>" version tokens; the
/// newest one wins, since the log keeps the versions from before a firmware update):
///   User-facing firmware version, e.g. "G3-2.11.02.33", "G3-2.12.54.13", "E5-1.02.05.02".
///   This matches what PAP-Link and the device display report to the user.
///   The byte offset varies by device: ~0x0420 in small log files (G3 A20, SC.72/SC.74),
///   ~0x1420 in larger ring-buffer log files (G3 B20A, SC.75), 0x1620 on the E5 B25A Plus.
///   For the G3 platform, major version 11 = SC.72; major version 12 = SC.74 / SC.75.
void BmcG3xData::ParseMachineInfo(const QByteArray& idxBytes)
{
    machineInfo.SerialNumber = ReadAscii(idxBytes, 0x30, 16);

    // Product name at 0x100 ("G3 A20"); fall back to part-code at 0x48 if absent.
    machineInfo.Model = ReadAscii(idxBytes, 0x100, 16);
    if (machineInfo.Model.isEmpty()) {
        machineInfo.Model = ReadAscii(idxBytes, 0x48, 16);
    }

    // User-facing firmware version from the .log file.  This matches what PAP-Link and
    // the device display report to the user.
    //
    // The version token is a platform prefix ("G3-2." on Luna G3X, "E5-1." on E5 B25A Plus)
    // followed by dotted numeric fields, e.g. "G3-2.11.02.33", "G3-2.12.55.05",
    // "E5-1.02.05.02".  Earlier revisions of this function searched for the literal prefix
    // "G3-2.", so any non-G3 platform found nothing and silently fell through to the IDX
    // build string below.  Match the general platform pattern instead so new BMC families
    // report their real firmware version.
    //
    // The byte offset varies by device and log-file size: ~0x0420 in small log files
    // (G3 A20), ~0x1420 in larger ring-buffer log files (G3 B20A), and 0x1620 on the
    // E5 B25A Plus sample.  The token is written repeatedly, so a device updated
    // since its log began carries more than one version: a P5 B20A Plus card holds
    // P5-1.02.04.01 at 0x1220 and P5-1.02.05.10 from 0x8820 onwards.  Scan the whole log
    // and report the newest version.  Verified on the G3 A20, E5 B25A Plus and P5 B20A Plus
    // reference cards: version tokens are the only text in the log matching this pattern.
    const QString logFilePath = fileBasePath + ".log";
    QFile logFile(logFilePath);
    if (logFile.open(QIODevice::ReadOnly)) {
        const QByteArray logData = logFile.readAll();
        logFile.close();
        // <letter><alphanumeric> '-' <digits> then at least two dot-separated numeric groups.
        static const QRegularExpression kLogVersionPattern(
            QStringLiteral("[A-Za-z][A-Za-z0-9]-[0-9]+(?:\\.[0-9]+){2,}"));
        QVersionNumber newestVersion;
        QRegularExpressionMatchIterator matches =
            kLogVersionPattern.globalMatch(QString::fromLatin1(logData));
        while (matches.hasNext()) {
            const QString token = matches.next().captured(0);
            const QVersionNumber version =
                QVersionNumber::fromString(token.mid(token.indexOf('-') + 1));
            if (version > newestVersion) {
                newestVersion = version;
                machineInfo.FirmwareVersion = token;
            }
        }
    }
    if (machineInfo.FirmwareVersion.isEmpty()) {
        // Fallback: internal SC build string from IDX 0x0345 (e.g. "G3-2.SC.72.01").
        machineInfo.FirmwareVersion = ReadAscii(idxBytes, 0x0345, 20);
    }

    if (machineInfo.SerialNumber.isEmpty()) {
        machineInfo.SerialNumber = QFileInfo(idxFilePath).completeBaseName();
    }
    if (machineInfo.Model.isEmpty()) {
        machineInfo.Model = QString("Luna G3X");
    }

#ifdef BMCDEBUG
    qDebug() << "BmcG3xData machine info: serial" << machineInfo.SerialNumber
             << "model" << machineInfo.Model
             << "firmware" << machineInfo.FirmwareVersion;
#endif // BMCDEBUG
}

/// @brief Parses the per-day index records from the IDX file.
///
/// Each record is 0x800 bytes, beginning at offset 0x800 in the file.
/// Magic 0xAAAA selects valid records.  Each record carries:
///   - Date (year-1900, month, day at offsets +0x08–+0x0A)
///   - Virtual byte ranges for the waveform, EVT, and log streams
///   - IT (nightly statistics) sub-block at record+0x80 (tag 'IT')
///   - TS (therapy settings) sub-block at record+0x280 (tag 'TS')
void BmcG3xData::ParseIdxRecords(const QByteArray& idxBytes)
{
    sessionLinks.clear();
    dayEntries.clear();

    const auto decodePressureField = [](quint16 rawValue) -> int {
        return (rawValue == 0xFFFF) ? 0 : static_cast<int>(rawValue);
    };
    const auto decodeOptionalU16 = [](quint16 rawValue) -> int {
        return (rawValue == 0xFFFF) ? -1 : static_cast<int>(rawValue);
    };

    int idxScanned = 0, idxNoMagic = 0, idxBadDate = 0, idxNoWave = 0, idxBadTs = 0, idxAccepted = 0;

    for (int offset = kG3xIdxRecordOffset; offset + 0x34 <= idxBytes.size(); offset += kG3xIdxRecordSize) {
        ++idxScanned;
        if (ReadUInt16LE(idxBytes, offset) != 0xAAAA) {
            ++idxNoMagic;
            continue;
        }

        const int year  = 1900 + static_cast<unsigned char>(idxBytes.at(offset + 0x08));
        const int month = static_cast<unsigned char>(idxBytes.at(offset + 0x09));
        const int day   = static_cast<unsigned char>(idxBytes.at(offset + 0x0A));
        if (!QDate::isValid(year, month, day)) {
            ++idxBadDate;
#ifdef BMCDEBUG
            qDebug() << "BmcG3xData IDX: skipping bad date" << year << month << day
                     << "at idx offset" << Qt::hex << offset;
#endif // BMCDEBUG
            continue;
        }

        const quint32 waveStart  = ReadUInt32LE(idxBytes, offset + 0x10);
        const quint32 waveEnd    = ReadUInt32LE(idxBytes, offset + 0x14);
        const quint32 waveLen    = ReadUInt32LE(idxBytes, offset + 0x18);
        const quint32 eventStart = ReadUInt32LE(idxBytes, offset + 0x1C);
        const quint32 eventEnd   = ReadUInt32LE(idxBytes, offset + 0x20);
        const quint32 eventLen   = ReadUInt32LE(idxBytes, offset + 0x24);
        const quint32 logStart   = ReadUInt32LE(idxBytes, offset + 0x28);
        const quint32 logEnd     = ReadUInt32LE(idxBytes, offset + 0x2C);
        const quint32 logLen     = ReadUInt32LE(idxBytes, offset + 0x30);

        // A night recorded across the ring's wrap point ends at a lower offset than it
        // starts (e.g. start in .062, end in .000).  Unwrap the end so the range is
        // contiguous; without this the night was taken to have no waveform at all.
        const quint64 ringBytes = static_cast<quint64>(waveFileCount) * kG3xWaveformFileSpan;
        quint64 waveStartV = waveStart;
        quint64 waveEndV   = waveEnd;
        if (waveLen > 0 && waveEnd < waveStart) {
            waveEndV += ringBytes;
            if (waveEndV - waveStartV != waveLen) {
                qWarning() << "BmcG3xData IDX:" << QDate(year, month, day).toString(Qt::ISODate)
                           << "wrapped waveform range does not match its length - start"
                           << Qt::hex << waveStart << "end" << waveEnd << "length" << waveLen
                           << "ring" << ringBytes;
            }
        }

        G3xDayEntry dayEntry;
        dayEntry.Date             = QDate(year, month, day);
        dayEntry.WaveStartOffset  = waveStartV;
        dayEntry.WaveEndOffset    = waveEndV;
        dayEntry.WaveLength       = waveLen;
        dayEntry.EventStartOffset = eventStart;
        dayEntry.EventEndOffset   = eventEnd;
        dayEntry.EventLength      = eventLen;
        dayEntry.LogStartOffset   = logStart;
        dayEntry.LogEndOffset     = logEnd;
        dayEntry.LogLength        = logLen;

        bool hasWaveform = (waveLen > 0 && waveEndV > waveStartV);
        if (archive != nullptr) {
            // Archive mode: the IDX offsets point into ring files that are not here.  The
            // night's waveform, if the archive holds it, is a segment filed under the
            // record's date; the range becomes [0, bytes) within that segment.
            CardArchiveRecord key;
            key.date = dayEntry.Date;
            const CardArchiveEntry* segment = archive->find(key);
            if (segment != nullptr) {
                dayEntry.HasSegment      = true;
                dayEntry.Segment         = *segment;
                dayEntry.WaveStartOffset = 0;
                dayEntry.WaveEndOffset   = static_cast<quint64>(segment->bytes);
                dayEntry.WaveLength      = static_cast<quint32>(segment->bytes);
                dayEntry.WaveTailOnly    = !segment->complete;
                hasWaveform = true;
            } else {
                dayEntry.WaveStartOffset = dayEntry.WaveEndOffset;
                dayEntry.WaveLength      = 0;   // selects the EVT-only path in ReadDateSession
                hasWaveform = false;
            }
        }
        if (hasWaveform && archive == nullptr) {
            const QDateTime startTs = ReadWaveformPacketTimestamp(waveStartV);

            // Once the ring has wrapped, the oldest records point at space that a later
            // night has since overwritten.  Overwriting runs forward from the record's
            // start, so the surviving part (if any) is a tail: find where it begins.
            //
            // A start that cannot be read at all (its ring file is missing or damaged, as
            // in an incomplete copy of the card) is treated the same way: keep what can be
            // read further on, or else import the night from its events alone.  Such a
            // night used to be left out entirely (GitLab #473).
            if (!IsInG3xDayWindow(startTs, dayEntry.Date)) {
                const quint64 survivingStart = FindFirstPacketInDayWindow(waveStartV, waveEndV, dayEntry.Date);
                const char* const outcome = (survivingStart < waveEndV) ? "keeping the part that can be read"
                                                                        : "using event data only";
                if (startTs.isValid()) {
                    qDebug() << "BmcG3xData IDX:" << dayEntry.Date.toString(Qt::ISODate)
                             << "waveform overwritten by a later night -" << outcome;
                } else {
                    // Logged in every build: a damaged or missing waveform file (.000,
                    // .001, ...) is the usual cause, and the user should be able to find out.
                    ++idxBadTs;
                    qWarning().noquote() << "BmcG3xData IDX: the waveform of" << dayEntry.Date.toString(Qt::ISODate)
                                         << "cannot be read at its start (damaged or missing waveform file?), offset"
                                         << QString::number(waveStartV, 16) << "-" << outcome;
                }
                dayEntry.WaveTailOnly = true;
                if (survivingStart < waveEndV) {
                    dayEntry.WaveStartOffset = survivingStart;
                    dayEntry.WaveLength      = static_cast<quint32>(waveEndV - survivingStart);
                } else {
                    dayEntry.WaveStartOffset = dayEntry.WaveEndOffset;
                    dayEntry.WaveLength      = 0;   // selects the EVT-only path in ReadDateSession
                    hasWaveform = false;
                }
            }
        }
        if (hasWaveform && archive != nullptr) {
            // The segment was stored with the span this code computed from the card.
            dayEntry.StartTimestamp = dayEntry.Segment.first;
            dayEntry.EndTimestamp   = dayEntry.Segment.last.addSecs(1);
        } else if (hasWaveform) {
            // Normal path: derive session timestamps from waveform packets.
            const QDateTime startTs = ReadWaveformPacketTimestamp(dayEntry.WaveStartOffset);
            const quint64 endPacketOffset = (waveEndV - dayEntry.WaveStartOffset >= kG3xWaveformPacketSize)
                                                ? (waveEndV - kG3xWaveformPacketSize)
                                                : dayEntry.WaveStartOffset;
            QDateTime endTs = ReadWaveformPacketTimestamp(endPacketOffset);

            if (!startTs.isValid()) {
                // A guard only: the check above has already moved the start to a packet
                // that could be read, or dropped the waveform.
                qWarning().noquote() << "BmcG3xData IDX: the night of" << QDate(year, month, day).toString(Qt::ISODate)
                                     << "is not imported: its waveform data has no valid timestamp at offset"
                                     << QString::number(dayEntry.WaveStartOffset, 16);
                continue;
            }
            if (!endTs.isValid() || endTs < startTs || !IsInG3xDayWindow(endTs, dayEntry.Date)) {
                // Fall back to estimating end time from packet count.
                const quint32 packetCount = std::max<quint32>(1, dayEntry.WaveLength / kG3xWaveformPacketSize);
                endTs = startTs.addSecs(static_cast<int>(packetCount));
            }
            dayEntry.StartTimestamp = startTs;
            dayEntry.EndTimestamp   = endTs.addSecs(1);
        } else {
            // No waveform data: accept the record if IT block or EVT stream has data.
            const int itOff = offset + 0x80;
            const bool hasItDuration =
                (itOff + 0x18 <= idxBytes.size() &&
                 idxBytes.at(itOff)     == 'I'   &&
                 idxBytes.at(itOff + 1) == 'T'   &&
                 ReadUInt32LE(idxBytes, itOff + 0x14) > 0);
            const bool hasEvtData = (eventLen > 0 && eventEnd > eventStart);
            if (!hasItDuration && !hasEvtData) {
                ++idxNoWave;
#ifdef BMCDEBUG
                qDebug() << "BmcG3xData IDX: skipping" << QDate(year, month, day).toString(Qt::ISODate)
                         << "no waveform, no IT duration, no EVT data"
                         << "evtLen" << eventLen;
#endif // BMCDEBUG
                continue;
            }
            // Use noon of the IDX calendar date as synthetic start.
            dayEntry.StartTimestamp = QDateTime(dayEntry.Date, QTime(12, 0, 0), Qt::LocalTime);
            const quint32 itDuration = hasItDuration
                                           ? ReadUInt32LE(idxBytes, itOff + 0x14)
                                           : 0;
            dayEntry.EndTimestamp = dayEntry.StartTimestamp.addSecs(
                itDuration > 0 ? static_cast<int>(itDuration) : 3600);
        }

        // Parse the IT (nightly statistics) sub-block if present.
        const int itOffset = offset + 0x80;
        if (itOffset + 0xD4 <= idxBytes.size() &&
            idxBytes.at(itOffset)     == 'I' &&
            idxBytes.at(itOffset + 1) == 'T') {
            dayEntry.ItDurationSeconds       = static_cast<int>(ReadUInt32LE(idxBytes, itOffset + 0x14));
            dayEntry.ItSessionCount          = static_cast<unsigned char>(idxBytes.at(itOffset + 0x24));
            dayEntry.ItPressureMinHundredths = decodePressureField(ReadUInt16LE(idxBytes, itOffset + 0x28));
            dayEntry.ItPressureMaxHundredths = decodePressureField(ReadUInt16LE(idxBytes, itOffset + 0x2A));
            dayEntry.ItPressureP95Hundredths = decodePressureField(ReadUInt16LE(idxBytes, itOffset + 0x2C));
            dayEntry.ItPressureEPAPHundredths= decodePressureField(ReadUInt16LE(idxBytes, itOffset + 0x30));
            dayEntry.ItAhiX100               = decodeOptionalU16(ReadUInt16LE(idxBytes, itOffset + 0xBC));
            dayEntry.ItAiX100                = decodeOptionalU16(ReadUInt16LE(idxBytes, itOffset + 0xBE));
            dayEntry.ItHiX100                = decodeOptionalU16(ReadUInt16LE(idxBytes, itOffset + 0xC0));
            dayEntry.ItOaiX100               = decodeOptionalU16(ReadUInt16LE(idxBytes, itOffset + 0xC2));
            dayEntry.ItCaiX100               = decodeOptionalU16(ReadUInt16LE(idxBytes, itOffset + 0xC4));
            dayEntry.ItReraIndexX100         = decodeOptionalU16(ReadUInt16LE(idxBytes, itOffset + 0xC6));
            dayEntry.ItEventTotalCount       = decodeOptionalU16(ReadUInt16LE(idxBytes, itOffset + 0xC8));
            dayEntry.ItEventObstructiveCount = decodeOptionalU16(ReadUInt16LE(idxBytes, itOffset + 0xCA));
            dayEntry.ItEventCentralCount     = decodeOptionalU16(ReadUInt16LE(idxBytes, itOffset + 0xCC));
            dayEntry.ItEventHypopneaCount    = decodeOptionalU16(ReadUInt16LE(idxBytes, itOffset + 0xCE));
            dayEntry.ItEventReraCount        = decodeOptionalU16(ReadUInt16LE(idxBytes, itOffset + 0xD0));
            dayEntry.ItEventOtherCount       = static_cast<qint16>(ReadUInt16LE(idxBytes, itOffset + 0xD2));
        }

        // Parse the TS (therapy settings) sub-block if present.
        const int tsOffset = offset + 0x280;
        if (tsOffset + 0x12 <= idxBytes.size() &&
            idxBytes.at(tsOffset)     == 'T' &&
            idxBytes.at(tsOffset + 1) == 'S') {
            dayEntry.TsPressureMinHundredths = decodePressureField(ReadUInt16LE(idxBytes, tsOffset + 0x0E));
            dayEntry.TsPressureMaxHundredths = decodePressureField(ReadUInt16LE(idxBytes, tsOffset + 0x10));
            // Keep the whole block: it is this night's complete settings record.
            dayEntry.TsBlock = idxBytes.mid(tsOffset, 0x100);
        }

        ++idxAccepted;
#ifdef BMCDEBUG
        qDebug() << "BmcG3xData IDX: accepted" << dayEntry.Date.toString(Qt::ISODate)
                 << "startTs" << dayEntry.StartTimestamp.toString(Qt::ISODate)
                 << "waveStart" << Qt::hex << waveStart << "waveEnd" << Qt::hex << waveEnd
                 << "evtStart"  << Qt::hex << eventStart << "evtEnd" << Qt::hex << eventEnd;
#endif // BMCDEBUG
        dayEntries.append(dayEntry);

        // Build the session link.  Use the IDX calendar date (not the waveform
        // timestamp date) to avoid duplicate imports when recordings cross midnight.
        BmcDataLink link;
        link.UsrSession.StartTimestamp  = QDateTime(dayEntry.Date, QTime(12, 0, 0), Qt::LocalTime);
        link.UsrSession.EndTimestamp    = QDateTime(dayEntry.Date.addDays(1), QTime(12, 0, 0), Qt::LocalTime).addSecs(-1);
        const qint64 durationMinutes    = std::max<qint64>(1,
            dayEntry.StartTimestamp.secsTo(dayEntry.EndTimestamp) / 60);
        link.UsrSession.DurationMinutes = static_cast<int>(durationMinutes);
        sessionLinks.append(link);
    }

#ifdef BMCDEBUG
    qDebug() << "BmcG3xData IDX summary: scanned" << idxScanned
             << "noMagic" << idxNoMagic
             << "badDate"  << idxBadDate
             << "noWave"   << idxNoWave
             << "badTs"    << idxBadTs
             << "accepted" << idxAccepted;
#endif // BMCDEBUG

    std::sort(sessionLinks.begin(), sessionLinks.end(), [](const BmcDataLink& a, const BmcDataLink& b) {
        return a.UsrSession.StartTimestamp < b.UsrSession.StartTimestamp;
    });
    std::sort(dayEntries.begin(), dayEntries.end(), [](const G3xDayEntry& a, const G3xDayEntry& b) {
        return a.StartTimestamp < b.StartTimestamp;
    });
}

/// @brief Reads the timestamp from the waveform packet at @p virtualByteOffset.
///
/// The virtual byte offset spans the entire .00x file series as if they were
/// one contiguous file.  Returns an invalid QDateTime on any error.
/// @brief Decodes a 256-byte BMC "TS" (therapy settings) block into @p settings.
///
/// The same block layout appears in two places and this decoder serves both:
///   - `IDX record + 0x280` — the settings actually in force on that night.  This is what
///     PAP-Link reports from, and what OSCAR prefers.
///   - a block in the `.set` file — the device's *current* configuration, used only as a
///     fallback for days whose IDX record carried no TS block.
///
/// Preferring the per-day copy matters as soon as a setting is ever changed: `.set` holds
/// only today's values, so relying on it relabels every historical night with them.  One
/// reference card has Min EPAP at 8.5 on its early nights and 7.5 now.
///
/// Field map (see Notes/Formats/BMC/G3X/BMC_G3X_SET_FORMAT.md).  Contributed by an external
/// reverse engineer and validated 15/15 against a PAP-Link readout, then re-checked here
/// against a second card in a different mode.  Pressures are u16 LE, hundredths of cmH2O.
///
///   0x08 mode (0 CPAP, 1 AutoCPAP, 2 S, 6 AutoS)
///   0x0A Treat P / EPAP        0x0C Manual P (CPAP)        0x0E Min APAP / Min EPAP
///   0x10 Max APAP
///   0x12 IPAP                  0x14 Min IPAP (G3 B20A)     0x16 Max IPAP
///   0x18 Initial P / Initial EPAP
///   0x1A rise time (ms)        0x1E Ti Min (x0.1s)         0x20 Ti Max (x0.1s)
///   0x2A pressure support (E5) 0x30 I Sens                 0x31 E Sens
///   0x32 pressure response     0x34 backup RR              0x36 Smart C/A/B
///   0x82 ramp minutes          0x86 Reslex                 0x87 humidifier
///   0x88 heated tube level     0x8A auto flags             0x8C auto on
///   0x8D auto off              0x8E mask type              0x8F air tube type
///   0xB3 leak alert
///
/// The 0x8A flags byte carries the "Auto" states that have no numeric encoding:
/// bit0 ramp, bit2 humidifier, bit3 heated tube, bit5 I Sens, bit6 E Sens.
///
/// Air tube type (0x8F) and heated tube level (0x88) were found later than the rest of
/// the map; each is described where it is read, at the end of the function.
///
/// @param ts       The 256-byte block; must start with the ASCII tag "TS".
/// @param settings Populated in place; untouched if the block is rejected.
/// @return true if @p settings was updated.
bool BmcG3xData::DecodeTsBlock(const QByteArray& ts, BmcMachineSettings& settings)
{
    if (ts.size() < 0x100 || ts.at(0) != 'T' || ts.at(1) != 'S') {
        return false;
    }

    const auto u8 = [&ts](int o) {
        return static_cast<int>(static_cast<unsigned char>(ts.at(o)));
    };
    const auto u16 = [&ts](int o) {
        const unsigned char* p = reinterpret_cast<const unsigned char*>(ts.constData() + o);
        return static_cast<int>(p[0] | (p[1] << 8));
    };
    // Accept a pressure only if it is physiologically plausible; anything else means the
    // block is not what we think it is, and the inferred values are the safer choice.
    const auto pressureOk = [](int h) { return h >= 300 && h <= 3500; };

    const int mode  = u8(0x08);
    const int flags = u8(0x8A);
    const auto sens = [](int raw, bool isAuto) {
        return isAuto ? 0 : ((raw >= 1 && raw <= 7) ? raw : -1);
    };
    const auto presResp = [&u8]() {
        return (u8(0x32) >= 1 && u8(0x32) <= 3) ? u8(0x32) : -1;
    };
    const auto riseSecs = [&u16]() {
        return (u16(0x1A) <= 2000) ? u16(0x1A) / 1000.0f : -1.0f;
    };

    switch (mode) {
    case static_cast<int>(BmcMode::CPAP):
        if (!pressureOk(u16(0x0A))) return false;
        settings.Mode         = BmcMode::CPAP;
        settings.CPAP_TreatP  = u16(0x0A) / 100.0f;
        // Manual P has its own field (0x0C).  It used to be given the Treat P value, so
        // the two always agreed; PAP-Link shows them apart (Treat P 11.0, Manual P 0.0).
        // The offset was found by changing it on a card: with 9.00 stored here PAP-Link
        // shows Manual P 9.0 and Treat P unchanged (GitLab #421).  Zero is what every
        // card seen so far holds.  Above 35 cmH2O is not a reading.
        settings.CPAP_ManualP = (u16(0x0C) <= 3500) ? u16(0x0C) / 100.0f : 0.0f;
        if (pressureOk(u16(0x18))) settings.CPAP_InitialP = u16(0x18) / 100.0f;
        settings.CPAP_SmartC  = u8(0x36) != 0;
        break;

    case static_cast<int>(BmcMode::AutoCPAP):
        if (!pressureOk(u16(0x0E)) || !pressureOk(u16(0x10)) || u16(0x10) < u16(0x0E)) return false;
        settings.Mode         = BmcMode::AutoCPAP;
        settings.APAP_MinAPAP = u16(0x0E) / 100.0f;
        settings.APAP_MaxAPAP = u16(0x10) / 100.0f;
        if (pressureOk(u16(0x18))) settings.APAP_IntialP = u16(0x18) / 100.0f;
        settings.APAP_SmartA  = u8(0x36) != 0;
        settings.PresResponse = presResp();
        break;

    case static_cast<int>(BmcMode::S):
        if (!pressureOk(u16(0x0A)) || !pressureOk(u16(0x12)) || u16(0x12) < u16(0x0A)) return false;
        settings.Mode       = BmcMode::S;
        settings.S_EPAP     = u16(0x0A) / 100.0f;
        settings.S_IPAP     = u16(0x12) / 100.0f;
        if (pressureOk(u16(0x18))) settings.S_InitialEPAP = u16(0x18) / 100.0f;
        settings.S_RiseTime = riseSecs();
        settings.S_ISENS    = sens(u8(0x30), (flags & 0x20) != 0);
        settings.S_ESENS    = sens(u8(0x31), (flags & 0x40) != 0);
        settings.S_TiMin    = u8(0x1E) / 10.0f;
        settings.S_TiMax    = u8(0x20) / 10.0f;
        settings.S_BackupRR = u8(0x34) != 0;
        break;

    case static_cast<int>(BmcMode::AutoS):
        if (!pressureOk(u16(0x0E)) || !pressureOk(u16(0x16)) || u16(0x16) < u16(0x0E)) return false;
        settings.Mode              = BmcMode::AutoS;
        settings.AutoS_MinEPAP     = u16(0x0E) / 100.0f;
        settings.AutoS_MaxIPAP     = u16(0x16) / 100.0f;
        if (pressureOk(u16(0x18))) settings.AutoS_InitialEPAP = u16(0x18) / 100.0f;
        // AutoS holds PS fixed while EPAP floats, so minimum IPAP is exactly
        // min EPAP + PS.  Firmware stores one of the pair and leaves the other field
        // zero, matching what its own settings screen offers: the E5 B25A Plus stores
        // PS (0x2A), the G3 B20A stores Min IPAP (0x14).  Both checked against PAP-Link;
        // see GitLab #419 for the G3 B20A.  A Min IPAP outside Min EPAP..Max IPAP is
        // not a reading, and leaves PS at zero ("not known") as before.
        if (u16(0x2A) > 0) {
            settings.AutoS_PS      = u16(0x2A) / 100.0f;
            settings.AutoS_MinIPAP = settings.AutoS_MinEPAP + settings.AutoS_PS;
        } else if (u16(0x14) >= u16(0x0E) && u16(0x14) <= u16(0x16)) {
            settings.AutoS_MinIPAP = u16(0x14) / 100.0f;
            settings.AutoS_PS      = (u16(0x14) - u16(0x0E)) / 100.0f;
        } else {
            settings.AutoS_PS      = 0.0f;
            settings.AutoS_MinIPAP = settings.AutoS_MinEPAP;
        }
        settings.AutoS_RiseTime    = riseSecs();
        settings.AutoS_ISENS       = sens(u8(0x30), (flags & 0x20) != 0);
        settings.AutoS_ESENS       = sens(u8(0x31), (flags & 0x40) != 0);
        settings.AutoS_SmartB      = u8(0x36) != 0;
        settings.PresResponse      = presResp();
        break;

    default:
        // ST / T / Titration are not in the confirmed map; leave inferred settings alone.
        return false;
    }

    // ---- Comfort settings, common to every mode ----
    // Ramp: 0xFF is the sentinel bmc_loader.cpp tests for to display "Auto".
    settings.RampTimeMinutes = (flags & 0x01) ? 0xFF : static_cast<quint8>(u8(0x82));
    settings.Reslex          = static_cast<quint8>(u8(0x86));
    // Humidifier option 6 is registered as "Auto" on the BMC_HUMIDIFIER channel.
    settings.HumidifierLevel = (flags & 0x04) ? 6 : static_cast<quint8>(u8(0x87));
    settings.AutoOn          = u8(0x8C) != 0;
    settings.AutoOff         = u8(0x8D) != 0;
    settings.MaskType        = static_cast<BmcMaskType>(u8(0x8E) <= 3 ? u8(0x8E) : 3);
    settings.LeakAlert       = u8(0xB3) != 0;

    // Air tube type (0x8F).  The byte uses the same encoding as BmcAirTubeType and as the
    // legacy BMC IDX field, so it maps across directly:
    //
    //   0 = Unheated 19mm   1 = Unheated 15mm   2 = Heated 19mm   3 = Heated 15mm
    //
    // Values 1 and 2 are confirmed: a bilevel reference card carries 1 on every night and
    // PAP-Link reports "15mm normal" for all of them, and the heated label for 2 was checked
    // against a heated G3.  Value 1 also accounts for the original defect — this field was
    // not being read at all, so AirTubeType kept its zero default and a slim-hose card was
    // reported as the standard one.  Value 3 has not been seen on any card yet.
    //
    // Sizes are BMC's own: it calls the standard hose 19mm (inner diameter) where other
    // vendors call the same physical tube 22mm (its end connectors).  OSCAR reports what
    // the device reports — see GitLab #256.  A contributor's note taken from the device UI
    // lists 15mm as 0 and 19mm as 1, the opposite of what the data shows, so the two values
    // appear transposed there; PAP-Link agreeing with the card on all 19 nights settles it.
    //
    // Value 0 is not directly confirmed but is the only remaining unheated option, and a
    // G3 A20 reference card carries it on 12 of its 172 nights (2 on the other 160).
    const int rawTube = u8(0x8F);
    if (rawTube >= 0 && rawTube <= 3) {
        settings.AirTubeType      = static_cast<BmcAirTubeType>(rawTube);
        settings.AirTubeTypeKnown = true;
    }

    // Heated tube level (0x88), the byte after the humidifier level: 0–5, the options
    // registered on BMC_HEATEDTUBE_LEVEL.  Levels 3 and 4 were checked against PAP-Link
    // on a G3 B20A (GitLab #419); before that the field was not read and every
    // heated-tube night was reported as "Off".  Cards with an unheated tube carry a
    // value here too (5 on those seen), so bmc_loader.cpp publishes it only for a
    // heated tube.
    //
    // Bit 3 of the 0x8A flags means "Auto", as bit 2 does for the humidifier, and takes
    // the place of the stored level: on a G3 A20 with flags 0x0C, PAP-Link shows "Auto"
    // on a night that stores 3 and on one that stores 5.  Option 6 is registered as
    // "Auto" on BMC_HEATEDTUBE_LEVEL.
    const int rawTubeLevel = u8(0x88);
    if (flags & 0x08) {
        settings.HeatedTubeLevel = 6;
    } else if (rawTubeLevel <= 5) {
        settings.HeatedTubeLevel = rawTubeLevel;
    }

    return true;
}

/// @brief Overlays device settings from the `.set` file onto @p settings.
///
/// Fallback only — ReadDateSession prefers this day's own TS block from the IDX, and uses
/// this when the IDX record carried no TS block.  The `.set` file holds the device's
/// *current* configuration, so on a device whose settings have been changed it is wrong for
/// historical nights; that is why it is second choice.
///
/// Layout: 256-byte blocks tagged by their first two ASCII bytes ("SH" header, "SS" system
/// settings, "TS" therapy settings, one per mode).  `SS` byte 0x1C holds the active mode.
/// The file carries a stale snapshot followed by the live per-mode table, so the **last**
/// `TS` block for the active mode is the current one — verified against PAP-Link, which
/// matched the last block and not the first.
///
/// @param settings Populated in place; untouched unless a block was decoded.
/// @return true if @p settings was updated.
bool BmcG3xData::ApplySetFileSettings(BmcMachineSettings& settings) const
{
    constexpr int kBlockSize          = 256;
    constexpr int kSsActiveModeOffset = 0x1C;
    constexpr int kTsModeOffset       = 0x08;

    QFile setFile(fileBasePath + ".set");
    if (!setFile.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray setBytes = setFile.readAll();
    setFile.close();
    if (setBytes.size() < 2 * kBlockSize) {
        return false;
    }

    // Active mode comes from the SS block; fall back to the last TS block's own mode byte
    // if no SS block is present.  Both agreed on every reference card.
    int activeMode = -1;
    for (int offset = 0; offset + kBlockSize <= setBytes.size(); offset += kBlockSize) {
        if (setBytes.at(offset) == 'S' && setBytes.at(offset + 1) == 'S') {
            activeMode = static_cast<unsigned char>(setBytes.at(offset + kSsActiveModeOffset));
            break;
        }
    }

    // Locate the last TS block for the active mode (or, if SS was missing, the last TS
    // block of any mode).
    int chosenBlock = -1;
    for (int offset = 0; offset + kBlockSize <= setBytes.size(); offset += kBlockSize) {
        if (setBytes.at(offset) != 'T' || setBytes.at(offset + 1) != 'S') {
            continue;
        }
        const int blockMode = static_cast<unsigned char>(setBytes.at(offset + kTsModeOffset));
        if (activeMode < 0) {
            chosenBlock = offset;
            activeMode  = blockMode;
        } else if (blockMode == activeMode) {
            chosenBlock = offset;
        }
    }
    if (chosenBlock < 0) {
        return false;
    }

    const bool decoded = DecodeTsBlock(setBytes.mid(chosenBlock, kBlockSize), settings);
    qDebug() << "BmcG3xData: .set fallback settings, active mode" << activeMode
             << (decoded ? "- decoded" : "- rejected, keeping inferred settings");
    return decoded;
}

/// @brief Reads the waveform ring geometry (file size × file count) from the IDX header.
///
/// Only the file count is taken from the header: every reader in this file assumes the
/// 64 MiB file size, so a header reporting another size is logged and the default count
/// kept rather than half-trusted.
void BmcG3xData::ParseWaveformRingGeometry(const QByteArray& idxBytes)
{
    waveFileCount = kG3xDefaultWaveFileCount;
    if (idxBytes.size() < kG3xIdxWaveFileCountOffset + 4) {
        return;
    }
    const quint32 span  = ReadUInt32LE(idxBytes, kG3xIdxWaveFileSpanOffset);
    const quint32 count = ReadUInt32LE(idxBytes, kG3xIdxWaveFileCountOffset);
    // 64 files of 64 MiB would already overflow the IDX's u32 offsets.
    if (span == kG3xWaveformFileSpan && count >= 1 && count <= 64) {
        waveFileCount = static_cast<int>(count);
    } else {
        qWarning() << "BmcG3xData: unexpected waveform ring geometry in IDX header - file size"
                   << span << "count" << count << "- assuming" << kG3xDefaultWaveFileCount
                   << "files of" << kG3xWaveformFileSpan << "bytes";
    }
}

/// @brief Maps an offset in the (unwrapped) virtual waveform address space to its file.
/// @param virtualByteOffset Offset as stored in G3xDayEntry; may exceed the ring size.
/// @param localOffset       If non-null, receives the byte offset within that file.
/// @return Path of the .00x file holding that byte.
QString BmcG3xData::WaveformFileFor(quint64 virtualByteOffset, qint64* localOffset) const
{
    // Ring offsets mean nothing in archive mode; every read there goes through OpenWaveSpans().
    Q_ASSERT(archive == nullptr);
    const quint64 fileIndex = (virtualByteOffset / kG3xWaveformFileSpan) %
                              static_cast<quint64>(std::max(1, waveFileCount));
    if (localOffset) {
        *localOffset = static_cast<qint64>(virtualByteOffset % kG3xWaveformFileSpan);
    }
    return QString("%1.%2").arg(fileBasePath).arg(fileIndex, 3, 10, QLatin1Char('0'));
}

/// @brief Finds the first packet in [@p startOffset, @p endOffset) stamped within the day
///        window of @p date (see IsInG3xDayWindow).
///
/// For a record whose space has been partly overwritten, the overwritten packets form a
/// prefix of its range and the surviving ones the suffix, so a binary search over packet
/// positions finds the boundary in a few dozen reads.
/// @return Offset of that packet, or @p endOffset if no packet is in the window.
quint64 BmcG3xData::FindFirstPacketInDayWindow(quint64 startOffset, quint64 endOffset,
                                               const QDate& date) const
{
    if (endOffset <= startOffset) {
        return endOffset;
    }
    quint64 lo = 0;
    quint64 hi = (endOffset - startOffset) / kG3xWaveformPacketSize;   // packet count
    while (lo < hi) {
        const quint64 mid = lo + (hi - lo) / 2;
        const QDateTime ts = ReadWaveformPacketTimestamp(startOffset + mid * kG3xWaveformPacketSize);
        if (IsInG3xDayWindow(ts, date)) {
            hi = mid;
        } else {
            lo = mid + 1;
        }
    }
    const quint64 found = startOffset + lo * kG3xWaveformPacketSize;
    return (found < endOffset) ? found : endOffset;
}

QDateTime BmcG3xData::ReadWaveformPacketTimestamp(quint64 virtualByteOffset) const
{
    const QByteArray header = ReadVirtualWaveformBytes(virtualByteOffset, 10);
    if (header.size() < 10) {
        return QDateTime();
    }
    if (static_cast<unsigned char>(header.at(0)) != 0xAD ||
        static_cast<unsigned char>(header.at(1)) != 0xAA) {
        return QDateTime();
    }

    const int year   = 1900 + static_cast<unsigned char>(header.at(0x04));
    const int month  = static_cast<unsigned char>(header.at(0x05));
    const int day    = static_cast<unsigned char>(header.at(0x06));
    const int hour   = static_cast<unsigned char>(header.at(0x07));
    const int minute = static_cast<unsigned char>(header.at(0x08));
    const int second = static_cast<unsigned char>(header.at(0x09));

    const QDate date(year, month, day);
    const QTime time(hour, minute, second);
    if (!date.isValid() || !time.isValid()) {
        return QDateTime();
    }
    return QDateTime(date, time);
}

/// @brief Reads the timestamp of every valid waveform packet in a virtual byte range.
QList<QDateTime> BmcG3xData::ReadWaveformPacketTimestamps(quint32 startOffset, quint32 endOffset) const
{
    QList<QDateTime> timestamps;
    if (endOffset <= startOffset) {
        return timestamps;
    }

    const int startFileIndex = static_cast<int>(startOffset / kG3xWaveformFileSpan);
    const int endFileIndex   = static_cast<int>((endOffset - 1) / kG3xWaveformFileSpan);

    for (int fileIndex = startFileIndex; fileIndex <= endFileIndex; ++fileIndex) {
        const QString filepath = QString("%1.%2")
                                     .arg(fileBasePath)
                                     .arg(fileIndex, 3, 10, QLatin1Char('0'));
        QFile waveformFile(filepath);
        if (!waveformFile.open(QIODevice::ReadOnly)) {
            continue;
        }

        qint64 localStart = (fileIndex == startFileIndex) ? (startOffset % kG3xWaveformFileSpan) : 0;
        qint64 localEnd   = (fileIndex == endFileIndex)   ? (endOffset   % kG3xWaveformFileSpan) : waveformFile.size();
        if (fileIndex == endFileIndex && localEnd == 0) {
            localEnd = waveformFile.size();
        }
        localStart = std::max<qint64>(0, std::min(localStart, waveformFile.size()));
        localEnd   = std::max<qint64>(0, std::min(localEnd,   waveformFile.size()));
        if (localEnd <= localStart) {
            waveformFile.close();
            continue;
        }

        qint64 cursor = (localStart / kG3xWaveformPacketSize) * kG3xWaveformPacketSize;
        while (cursor + kG3xWaveformPacketSize <= localEnd) {
            waveformFile.seek(cursor);
            const QByteArray packetHeader = waveformFile.read(10);
            if (packetHeader.size() < 10) {
                break;
            }
            if (static_cast<unsigned char>(packetHeader.at(0)) == 0xAD &&
                static_cast<unsigned char>(packetHeader.at(1)) == 0xAA) {
                QDateTime timestamp;
                if (DecodeG3xTimestamp(packetHeader.constData(), 0x04, &timestamp)) {
                    timestamps.append(timestamp);
                }
            }
            cursor += kG3xWaveformPacketSize;
        }
        waveformFile.close();
    }
    return timestamps;
}

/// @brief Reads @p byteCount bytes from the virtual waveform address space
///        starting at @p virtualByteOffset, spanning .00x files (and the ring's
///        wrap point) as needed.
QByteArray BmcG3xData::ReadVirtualWaveformBytes(quint64 virtualByteOffset, int byteCount) const
{
    QByteArray output;
    // Ring offsets mean nothing in archive mode; every read there goes through OpenWaveSpans().
    Q_ASSERT(archive == nullptr);
    if (archive != nullptr) {
        return output;
    }
    output.reserve(byteCount);

    quint64 currentOffset = virtualByteOffset;
    int     remaining     = byteCount;

    while (remaining > 0) {
        qint64 fileOffset = 0;
        QFile waveformFile(WaveformFileFor(currentOffset, &fileOffset));
        if (!waveformFile.open(QIODevice::ReadOnly)) {
            break;
        }
        if (!waveformFile.seek(fileOffset)) {
            waveformFile.close();
            break;
        }

        const qint64 maxReadable = waveformFile.size() - fileOffset;
        const int    chunkSize   = static_cast<int>(std::min<qint64>(remaining, maxReadable));
        if (chunkSize <= 0) {
            waveformFile.close();
            break;
        }

        output.append(waveformFile.read(chunkSize));
        waveformFile.close();
        remaining      -= chunkSize;
        currentOffset  += chunkSize;
    }
    return output;
}

/// @brief Returns true when @p headerBytes begins with the G3X IDX file signature.
bool BmcG3xData::IsG3xIdxHeader(const QByteArray& headerBytes)
{
    return headerBytes.startsWith("BMC G/E/P INDEX");
}

/// @brief Reads a null-terminated ASCII string from @p bytes at @p offset.
QString BmcG3xData::ReadAscii(const QByteArray& bytes, int offset, int length)
{
    if (offset < 0 || length <= 0 || offset >= bytes.size()) {
        return QString();
    }
    const int safeLength = std::min(length, static_cast<int>(bytes.size() - offset));
    QByteArray str = bytes.mid(offset, safeLength);
    // BMC pads these fields with either NUL or 0xFF (erased-flash filler).  Truncate at the
    // first of either: 0xFF is not valid in any of the ASCII fields we read here, and
    // QString::fromLatin1 would otherwise render it as U+00FF ("ÿ") and append a run of
    // them to the value — e.g. the IDX build string appearing as "E5-1.SC.00.22.22ÿÿÿ".
    int endIndex = str.size();
    for (int i = 0; i < str.size(); ++i) {
        const unsigned char ch = static_cast<unsigned char>(str.at(i));
        if (ch == 0x00 || ch == 0xFF) {
            endIndex = i;
            break;
        }
    }
    str.truncate(endIndex);
    return QString::fromLatin1(str).trimmed();
}

/// @brief Reads a little-endian uint16 from @p bytes at @p offset.
///        Returns 0 if the offset would read past the end of the array.
quint16 BmcG3xData::ReadUInt16LE(const QByteArray& bytes, int offset)
{
    if (offset < 0 || offset + 2 > bytes.size()) {
        return 0;
    }
    const unsigned char* p = reinterpret_cast<const unsigned char*>(bytes.constData() + offset);
    return static_cast<quint16>(p[0] | (p[1] << 8));
}

/// @brief Reads a little-endian uint32 from @p bytes at @p offset.
///        Returns 0 if the offset would read past the end of the array.
quint32 BmcG3xData::ReadUInt32LE(const QByteArray& bytes, int offset)
{
    if (offset < 0 || offset + 4 > bytes.size()) {
        return 0;
    }
    const unsigned char* p = reinterpret_cast<const unsigned char*>(bytes.constData() + offset);
    return static_cast<quint32>(p[0])       |
           (static_cast<quint32>(p[1]) << 8)  |
           (static_cast<quint32>(p[2]) << 16) |
           (static_cast<quint32>(p[3]) << 24);
}

// ============================================================
// Night archive support (CardArchive, GitLab #380)
// ============================================================

void BmcG3xData::SetArchive(CardArchive* newArchive)
{
    archive = newArchive;
}

/// @brief Where on the card a night's waveform lies: one range per ring file it touches.
///
/// The record's range is in the unwrapped virtual address space, so a night that crosses
/// the ring's wrap point simply runs on into the next 64 MiB stretch; WaveformFileFor()
/// maps each stretch to its physical file.  Each range starts on a packet boundary within
/// its file and is clipped to the file's actual size.  A change to this logic must raise
/// kBmcG3xCaptureRule.
///
/// @param indexedBytes If non-null, receives the whole-packet bytes the index says the
///        night holds, before clipping to what the files actually contain.  Less in the
///        returned ranges means the ring files are short of the index (a truncated copy).
std::vector<BmcG3xData::WaveRange> BmcG3xData::CardWaveRanges(const G3xDayEntry& entry, qint64* indexedBytes) const
{
    std::vector<WaveRange> ranges;
    if (indexedBytes != nullptr) {
        *indexedBytes = 0;
    }
    const quint64 waveStart = entry.WaveStartOffset;
    const quint64 waveEnd   = entry.WaveEndOffset;
    if (waveEnd <= waveStart) {
        return ranges;
    }

    const int startFileIndex = static_cast<int>(waveStart / kG3xWaveformFileSpan);
    const int endFileIndex   = static_cast<int>((waveEnd - 1) / kG3xWaveformFileSpan);

    for (int fileIndex = startFileIndex; fileIndex <= endFileIndex; ++fileIndex) {
        const quint64 segmentBase = static_cast<quint64>(fileIndex) * kG3xWaveformFileSpan;

        WaveRange range;
        range.path        = WaveformFileFor(segmentBase, nullptr);
        range.virtualBase = segmentBase;
        const qint64 fileSize = QFileInfo(range.path).size();    // 0 if the file is missing

        qint64 localStart = (fileIndex == startFileIndex)
                                ? static_cast<qint64>(waveStart - segmentBase) : 0;
        qint64 localEnd   = static_cast<qint64>(std::min<quint64>(waveEnd - segmentBase,
                                                                  kG3xWaveformFileSpan));
        if (indexedBytes != nullptr && localEnd > localStart) {
            const qint64 alignedStart = (localStart / kG3xWaveformPacketSize) * kG3xWaveformPacketSize;
            *indexedBytes += ((localEnd - alignedStart) / kG3xWaveformPacketSize) * kG3xWaveformPacketSize;
        }
        localStart = std::max<qint64>(0, std::min(localStart, fileSize));
        localEnd   = std::max<qint64>(0, std::min(localEnd,   fileSize));
        if (localEnd <= localStart) {
            continue;
        }

        range.start = (localStart / kG3xWaveformPacketSize) * kG3xWaveformPacketSize;
        range.end   = localEnd;
        ranges.push_back(range);
    }
    return ranges;
}

/// @brief Opens the devices holding a night's waveform packets, in recording order.
///
/// This is the one way waveform packets are reached, for import, for the leak-field probe
/// and for the night archive, so all three see the same bytes.
///   - Reading the card: one span per ring file the night touches (see CardWaveRanges()).
///   - Archive mode: a single span over the night's decompressed archive segment.  A
///     segment that cannot be read is recorded for UnreadableNights() and no span is
///     returned, which the caller treats as a night without waveform.
///
/// @param readFailed If non-null: set true when a ring file that holds part of the night
///        could not be opened.  The spans returned are then not the whole night.
std::vector<BmcG3xData::WaveSpan> BmcG3xData::OpenWaveSpans(const G3xDayEntry& entry, bool* readFailed) const
{
    std::vector<WaveSpan> spans;

    if (archive != nullptr) {
        if (!entry.HasSegment) {
            return spans;
        }
        bool ok = false;
        const QByteArray data = archive->read(entry.Segment, &ok);
        if (!ok) {
            qWarning() << "BmcG3xData: the backup's waveform for" << entry.Date.toString(Qt::ISODate)
                       << "could not be read; importing that night without it";
            QMutexLocker locker(&unreadableMutex);
            if (!unreadableNights.contains(entry.Date)) {
                unreadableNights.append(entry.Date);
            }
            return spans;
        }
        auto buffer = std::make_unique<QBuffer>();
        buffer->setData(data);
        if (!buffer->open(QIODevice::ReadOnly)) {
            return spans;
        }
        WaveSpan span;
        span.end    = data.size();
        span.device = std::move(buffer);
        spans.push_back(std::move(span));
        return spans;
    }

    for (const WaveRange& range : CardWaveRanges(entry)) {
        std::unique_ptr<QIODevice> file = OpenRingFile(range.path);
        if (!file) {
            // The file has these bytes (its size said so) but cannot be read.
            if (readFailed != nullptr) {
                *readFailed = true;
            }
            continue;
        }
        WaveSpan span;
        span.start       = range.start;
        span.end         = range.end;
        span.virtualBase = range.virtualBase;
        span.device      = std::move(file);
        spans.push_back(std::move(span));
    }
    return spans;
}

std::unique_ptr<QIODevice> BmcG3xData::OpenRingFile(const QString& path) const
{
    auto file = std::make_unique<QFile>(path);
    if (!file->open(QIODevice::ReadOnly)) {
        return nullptr;
    }
    return file;
}

const BmcG3xData::G3xDayEntry* BmcG3xData::EntryForHandle(int handle) const
{
    if (handle < 0 || handle >= dayEntries.size()) {
        return nullptr;
    }
    return &dayEntries.at(handle);
}

/// @brief One record per IDX day that has waveform data.
///
/// A G3X index gives each night's extent, so its size and span are known without reading
/// the waveform: the archive can decide what to skip from the index alone.
QList<BmcArchiveRecord> BmcG3xData::ArchiveRecords()
{
    // The newest night can still grow, so it is not final.  A record dated in the future
    // (a device clock fault) must not take that place from the real one.
    const QDate latestPlausible = QDate::currentDate().addDays(1);
    QDate newest;
    for (const G3xDayEntry& entry : dayEntries) {
        if (entry.Date <= latestPlausible && (!newest.isValid() || entry.Date > newest)) {
            newest = entry.Date;
        }
    }

    QList<BmcArchiveRecord> records;
    for (int i = 0; i < dayEntries.size(); ++i) {
        const G3xDayEntry& entry = dayEntries.at(i);
        if (entry.WaveLength == 0) {
            continue;
        }

        BmcArchiveRecord record;
        record.handle     = i;
        record.info.date  = entry.Date;
        record.info.first = entry.StartTimestamp;
        record.info.last  = entry.EndTimestamp.addSecs(-1);

        if (archive != nullptr) {
            record.info.bytes    = entry.Segment.bytes;
            record.info.final    = entry.Segment.final;
            record.info.complete = entry.Segment.complete;
            record.info.rule     = entry.Segment.rule;
        } else {
            qint64 bytes = 0;
            qint64 indexedBytes = 0;
            for (const WaveRange& range : CardWaveRanges(entry, &indexedBytes)) {
                bytes += ((range.end - range.start) / kG3xWaveformPacketSize) * kG3xWaveformPacketSize;
            }
            if (bytes == 0) {
                continue;       // indexed, but the ring files do not hold it
            }
            record.info.bytes    = bytes;
            record.info.final    = entry.Date < newest;
            // Complete only if nothing was lost to the ring and the files hold everything
            // the index lists: a cut-short copy of the card must not pass for the whole night.
            record.info.complete = !entry.WaveTailOnly && bytes == indexedBytes;
            record.info.rule     = kBmcG3xCaptureRule;
        }
        records.append(record);
    }
    return records;
}

QByteArray BmcG3xData::ReadArchiveRecordBytes(BmcArchiveRecord& rec, const std::function<bool()>& aborted)
{
    const G3xDayEntry* entry = EntryForHandle(rec.handle);
    if (entry == nullptr || (aborted && aborted())) {
        return QByteArray();
    }

    // Read in pieces of 4 MiB (a whole number of packets) so a cancel is seen promptly.
    constexpr qint64 kChunk = 4 * 1024 * 1024;

    QByteArray packets;
    bool failed = false;
    std::vector<WaveSpan> spans = OpenWaveSpans(*entry, &failed);
    for (WaveSpan& span : spans) {
        qint64 remaining = ((span.end - span.start) / kG3xWaveformPacketSize) * kG3xWaveformPacketSize;
        if (remaining <= 0 || !span.device->seek(span.start)) {
            continue;
        }
        while (remaining > 0) {
            const qint64 want = std::min(remaining, kChunk);
            const QByteArray part = span.device->read(want);
            if (part.size() < want) {
                // The file's size said these bytes are there and they did not come: an
                // error.  A short night must not be stored as if it were what the card holds.
                failed = true;
                break;
            }
            packets.append(part);
            remaining -= want;
            if (aborted && aborted()) {
                return QByteArray();
            }
        }
    }
    if (failed) {
        rec.readFailed = true;      // an error, not a night without waveform
        return QByteArray();
    }
    if (packets.isEmpty()) {
        return QByteArray();
    }

    // first, last and complete were set by ArchiveRecords() from the index and the file
    // sizes; what was read confirms the size.
    rec.info.first = entry->StartTimestamp;
    rec.info.last  = entry->EndTimestamp.addSecs(-1);
    rec.info.bytes = packets.size();
    return packets;
}

int BmcG3xData::PacketSize() const
{
    return static_cast<int>(kG3xWaveformPacketSize);
}

/// @brief The times of the first and last valid packets in a buffer of G3X waveform packets.
bool BmcG3xData::DescribePackets(const QByteArray& packets, QDateTime& first, QDateTime& last) const
{
    const int packetSize = static_cast<int>(kG3xWaveformPacketSize);
    if (packets.isEmpty() || (packets.size() % packetSize) != 0) {
        return false;
    }
    const int count = static_cast<int>(packets.size() / packetSize);

    const auto timeOf = [&packets, packetSize](int index, QDateTime* out) {
        const char* p = packets.constData() + static_cast<qsizetype>(index) * packetSize;
        return static_cast<unsigned char>(p[0]) == 0xAD && static_cast<unsigned char>(p[1]) == 0xAA
               && DecodeG3xTimestamp(p, 0x04, out);
    };

    QDateTime firstTime, lastTime;
    int i = 0;
    while (i < count && !timeOf(i, &firstTime)) {
        ++i;
    }
    if (i == count) {
        return false;
    }
    int j = count - 1;
    while (j > i && !timeOf(j, &lastTime)) {
        --j;
    }
    if (j == i) {
        lastTime = firstTime;
    }

    first = firstTime;
    last  = lastTime;
    return true;
}

QString BmcG3xData::BaseName() const
{
    return QFileInfo(idxFilePath).completeBaseName();
}

/// @brief The card's index-class files: the .idx and the .evt, .log and .set it refers to.
QStringList BmcG3xData::IndexFileNames() const
{
    static const QStringList kIndexSuffixes { "idx", "evt", "log", "set" };

    const QString base = BaseName();
    QStringList names;
    const QFileInfoList files = QDir(dirPath).entryInfoList(QDir::Files, QDir::Name);
    for (const QFileInfo& file : files) {
        if (file.completeBaseName().compare(base, Qt::CaseInsensitive) == 0
            && kIndexSuffixes.contains(file.suffix().toLower())) {
            names.append(file.fileName());
        }
    }
    return names;
}

bool BmcG3xData::IndexDateRange(QDate* first, QDate* last) const
{
    QDate earliest, latest;
    for (const G3xDayEntry& entry : dayEntries) {
        if (!entry.Date.isValid()) {
            continue;
        }
        if (!earliest.isValid() || entry.Date < earliest) {
            earliest = entry.Date;
        }
        if (!latest.isValid() || entry.Date > latest) {
            latest = entry.Date;
        }
    }
    if (!earliest.isValid()) {
        return false;
    }
    if (first != nullptr) {
        *first = earliest;
    }
    if (last != nullptr) {
        *last = latest;
    }
    return true;
}

/// @brief True for the card's .00x waveform files: the base name and a three-digit extension.
bool BmcG3xData::IsRingFileName(const QString& fileName) const
{
    const QFileInfo file(fileName);
    if (file.completeBaseName().compare(BaseName(), Qt::CaseInsensitive) != 0) {
        return false;
    }
    const QString suffix = file.suffix();
    if (suffix.size() != 3) {
        return false;
    }
    for (const QChar c : suffix) {
        if (!c.isDigit()) {
            return false;
        }
    }
    return true;
}

QList<QDate> BmcG3xData::UnreadableNights() const
{
    QMutexLocker locker(&unreadableMutex);
    return unreadableNights;
}
