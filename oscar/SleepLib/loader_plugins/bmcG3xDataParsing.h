#ifndef BMCG3XDATAPARSING_H
#define BMCG3XDATAPARSING_H

#include <QByteArray>
#include <QDateTime>
#include <QFile>
#include <QIODevice>
#include <QList>
#include <QMutex>
#include <QString>
#include <QVector>

#include <memory>
#include <vector>

#include "SleepLib/loader_plugins/bmcDataParsing.h"

/// @brief Capture-rule version of the G3X parser, stored with every archived night.
///
/// Raise it when the logic that decides which waveform bytes belong to a night changes
/// (the IDX range, its unwrapping, the surviving-tail search, CardWaveRanges()).  Nights
/// archived under a lower number are then captured again from any card that still holds
/// them.  This is not the loader's data version and forces no rebuild.
constexpr int kBmcG3xCaptureRule = 1;

/// @brief Converts one stored G3X pressure-wave sample to the value OSCAR plots.
///
/// The pressure wave (packet offset 0x380) is the source of the Mask Pressure graph.  Its
/// samples are signed 16-bit, in hundredths of cmH2O.
///
/// @param raw  The sample as stored, read as a signed 16-bit value.
/// @return The sample limited to 0..4000 (0 to 40.00 cmH2O).
qint16 BmcG3xPressureWaveToHundredths(qint16 raw);

/// @brief EPAP and IPAP stored for one G3X waveform packet, in hundredths of cmH2O.
///        Zero means "no sample for this packet".
struct BmcG3xPacketPressure
{
    int epapHundredths = 0;
    int ipapHundredths = 0;
};

/// @brief Chooses the pressures stored for one G3X waveform packet.
///
/// A packet normally carries its own pressure trend (0x76C EPAP, 0x76E IPAP).  A packet
/// whose trend is zero takes the pressure last known from the event stream or the index
/// instead.  Either way the result is in hundredths of cmH2O, the unit the G3X loader's
/// pressure channels are stored in.
///
/// @param trendEpap  Packet field 0x76C; zero when the packet carries no trend.
/// @param trendIpap  Packet field 0x76E.
/// @param knownEpap  EPAP last known from elsewhere, hundredths of cmH2O; zero if none.
/// @param knownIpap  IPAP last known from elsewhere, hundredths of cmH2O; zero if none.
BmcG3xPacketPressure BmcG3xPacketPressureHundredths(int trendEpap, int trendIpap,
                                                    int knownEpap, int knownIpap);

/// @brief Reads the leak rate from one G3X waveform packet, in tenths of L/min.
///
/// The field and its scale are the same on every firmware this parser reads (G3, E5, P5):
/// the uint16 at 0x52A, one raw unit being 0.1 L/min.
///
/// @param packet  One 2048-byte waveform packet.
/// @return Leak in tenths of L/min, limited to 0..5000; 0 for a packet that is too short.
int BmcG3xPacketLeakTenths(const QByteArray& packet);

/// @brief Carries the last pressure of an events-only session through to its end.
///
/// A night without waveform has only the event stream's pressure records, and the device
/// writes one only when the pressure changes.  After the last change the pressure holds,
/// but nothing in the list said for how long, so the time at that pressure was left out
/// of the session's pressure statistics.  This adds a copy of the last record one second
/// before the session ends.
///
/// @param snapshots   The session's pressure records, in time order; changed in place.
/// @param sessionEnd  When the session ends.
void BmcG3xHoldLastPressureToEnd(QList<BmcPressureSnapshot>& snapshots, const QDateTime& sessionEnd);

/// @brief Start and end of one session of an events-only G3X night.
struct BmcG3xEvtSessionWindow
{
    QDateTime Start;
    QDateTime End;
};

/// @brief Builds the sessions of an events-only G3X night from its EVT start and stop markers.
///
/// Each start marker (0x40) is paired with the first stop marker (0x41) after it and
/// before the next start.  A stop that is missing (seen on a card reformatted between
/// nights, #459) leaves a start without an end; such a session ends at its last EVT
/// record before the next start.
///
/// The IDX usage would give a longer session, but on the #459 card the events end hours
/// before that usage does: the records past them are gone.  Ending at the last record keeps
/// the session's time and events consistent, so its AHI is not diluted by hours that have
/// no events on the card.  The same holds for a night still in progress when the card is
/// read.
///
/// A session left with no time at all is dropped.  A stop with no start before it is
/// ignored.
///
/// @param starts       Start-marker times, as read from the EVT stream.
/// @param ends         Stop-marker times.
/// @param recordTimes  Times of every EVT record of the night, in any order.  The caller
///                     adds the end of each respiratory event, where OSCAR flags it.
/// @return The sessions in time order.
QList<BmcG3xEvtSessionWindow> BmcG3xPairEvtSessionMarkers(QVector<QDateTime> starts,
                                                          QVector<QDateTime> ends,
                                                          const QVector<QDateTime>& recordTimes);

/// @brief Duration of a G3X respiratory event in whole seconds, as OSCAR stores it.
///
/// The EVT record gives the duration in milliseconds (16 bits, so at most 65.5 s).  It is
/// rounded to the nearest second and otherwise taken as the machine recorded it.  It used
/// to be limited to 10..180 s, which turned an apnea recorded as 2 s long into a 10 s one
/// and moved its flag 8 s past its end (GitLab #469).  OSCAR reports what the machine
/// reports: the machine counts such short events in its own nightly indices.
///
/// @param durationMs  The record's duration field.
/// @return The duration in seconds; 0 for a negative value.
int BmcG3xRespEventDurationSeconds(int durationMs);

/// @brief Shortest stretch of a session without waveform that gets a session of its own.
///
/// On a normal night the waveform starts a second or two after the session's start marker.
/// A minute is far above that, and far below the stretches seen on cards whose waveform
/// ring had wrapped (hours).  It also leaves out a session of a few seconds, recorded when
/// the machine is switched on and off.
constexpr int kBmcG3xMinEventsOnlyStretchSeconds = 60;

/// @brief Finds the stretches of a night's EVT sessions that its waveform does not cover.
///
/// A night with waveform gets its sessions from the waveform packets.  When the card's
/// waveform ring has wrapped, the oldest nights keep only the tail of their waveform, while
/// the event stream still holds each session's start, stop, events and pressure.  The part
/// before the tail used to be dropped with its usage and events (GitLab #467).  Each stretch
/// returned here becomes a session without waveform, as on a night that has none.
///
/// @param evtSessions  The night's sessions from the EVT start and stop markers, as
///                     BmcG3xPairEvtSessionMarkers() returns them.
/// @param covered      The sessions built from waveform packets, in any order.
/// @param minSeconds   Stretches shorter than this are left out.
/// @return The uncovered stretches in time order.
QList<BmcG3xEvtSessionWindow> BmcG3xUncoveredStretches(const QList<BmcG3xEvtSessionWindow>& evtSessions,
                                                      QList<BmcG3xEvtSessionWindow> covered,
                                                      int minSeconds);

class BmcG3xData : public BmcDataParser
{
public:
    BmcG3xData();
    explicit BmcG3xData(const QString& path);

    static bool DirectoryHasBmcG3xData(const QString& path);

    void ReadData() override;
    BmcMachineInfo ReadMachineInfo() override;
    BmcDateSession ReadDateSession(QDate aDate) override;
    const QList<BmcDataLink>& GetSessionLinks() const override;

    void SetArchive(CardArchive* archive) override;
    QList<BmcArchiveRecord> ArchiveRecords() override;
    QByteArray ReadArchiveRecordBytes(BmcArchiveRecord& rec,
                                      const std::function<bool()>& aborted) override;
    int PacketSize() const override;
    bool DescribePackets(const QByteArray& packets, QDateTime& first, QDateTime& last) const override;
    QString BaseName() const override;
    QStringList IndexFileNames() const override;
    bool IndexDateRange(QDate* first, QDate* last) const override;
    bool IsRingFileName(const QString& fileName) const override;
    QList<QDate> UnreadableNights() const override;

protected:
    /// Opens one .00x ring file for reading; null if it cannot be opened.  Virtual so that
    /// tests can stand in a file that fails.
    virtual std::unique_ptr<QIODevice> OpenRingFile(const QString& path) const;

private:
#ifdef UNITTEST_MODE
    friend class BmcArchiveTests;
    friend class BmcG3xSettingsTests;
#endif

    struct G3xDayEntry
    {
        QDate Date;
        QDateTime StartTimestamp;
        QDateTime EndTimestamp;
        /// Waveform range as offsets into the virtual .00x address space.  The ring
        /// wraps, so a night recorded across the wrap point has an end below its start
        /// in the IDX; ParseIdxRecords unwraps it by adding the ring size, so here
        /// WaveEndOffset can exceed the ring.  Map to a file with WaveformFileFor().
        quint64 WaveStartOffset = 0;
        quint64 WaveEndOffset = 0;
        quint32 WaveLength = 0;
        /// True when the start of the night had been overwritten on the card and the
        /// range above was trimmed to the part that survives.
        bool WaveTailOnly = false;
        /// Archive mode: the night's waveform is the archive segment below, and the
        /// range above is [0, Segment.bytes) within it instead of a ring offset.
        bool HasSegment = false;
        CardArchiveEntry Segment;
        quint32 EventStartOffset = 0;
        quint32 EventEndOffset = 0;
        quint32 EventLength = 0;
        quint32 LogStartOffset = 0;
        quint32 LogEndOffset = 0;
        quint32 LogLength = 0;

        int ItDurationSeconds = 0;
        int ItSessionCount = 0;
        int ItPressureMinHundredths = 0;
        int ItPressureMaxHundredths = 0;
        int ItPressureP95Hundredths = 0;
        int ItPressureEPAPHundredths = 0;
        int ItAhiX100 = 0;
        int ItAiX100 = 0;
        int ItHiX100 = 0;
        int ItOaiX100 = 0;
        int ItCaiX100 = 0;
        int ItReraIndexX100 = 0;
        int ItEventTotalCount = 0;
        int ItEventObstructiveCount = 0;
        int ItEventCentralCount = 0;
        int ItEventHypopneaCount = 0;
        int ItEventReraCount = 0;
        int ItEventOtherCount = 0;

        int TsPressureMinHundredths = 0;
        int TsPressureMaxHundredths = 0;

        /// Raw 256-byte TS (therapy settings) block from this day's IDX record, captured
        /// at parse time.  This is the authoritative per-night settings record — it is
        /// what PAP-Link reports from, and unlike the `.set` file it reflects the settings
        /// actually in force on this date rather than the device's current configuration.
        /// Empty when the record carried no TS block.
        QByteArray TsBlock;
    };

    QString dirPath;
    QString idxFilePath;
    QString fileBasePath;

    QList<BmcDataLink> sessionLinks;
    QList<G3xDayEntry> dayEntries;
    BmcMachineInfo machineInfo;

    /// Number of .00x files in the waveform ring, from the IDX header.
    int waveFileCount = 63;

    static bool DecodeTsBlock(const QByteArray& ts, BmcMachineSettings& settings);
    bool ApplySetFileSettings(BmcMachineSettings& settings) const;

    bool ResolveIdxFile();
    void ParseMachineInfo(const QByteArray& idxBytes);
    void ParseWaveformRingGeometry(const QByteArray& idxBytes);
    void ParseIdxRecords(const QByteArray& idxBytes);

    /// One stretch of a night's waveform within a single ring file.
    struct WaveRange
    {
        QString path;             ///< the ring file
        qint64 start = 0;         ///< first byte, on a packet boundary
        qint64 end = 0;           ///< end of the stretch (exclusive)
        quint64 virtualBase = 0;  ///< virtual offset of the file's first byte
    };
    /// An open device holding part of a night's waveform, and the bytes of it to read.
    struct WaveSpan
    {
        std::unique_ptr<QIODevice> device;
        qint64 start = 0;
        qint64 end = 0;
        quint64 virtualBase = 0;  ///< for diagnostics: virtual offset of device position 0
    };

    /// Archive to read waveforms from in place of the .00x ring files; null reads the card.
    CardArchive* archive = nullptr;
    /// Nights whose archive segment failed to read; see UnreadableNights().
    mutable QList<QDate> unreadableNights;
    mutable QMutex unreadableMutex;

    std::vector<WaveRange> CardWaveRanges(const G3xDayEntry& entry, qint64* indexedBytes = nullptr) const;
    std::vector<WaveSpan> OpenWaveSpans(const G3xDayEntry& entry, bool* readFailed = nullptr) const;
    const G3xDayEntry* EntryForHandle(int handle) const;

    QString WaveformFileFor(quint64 virtualByteOffset, qint64* localOffset) const;
    quint64 FindFirstPacketInDayWindow(quint64 startOffset, quint64 endOffset, const QDate& date) const;
    QDateTime ReadWaveformPacketTimestamp(quint64 virtualByteOffset) const;
    QList<QDateTime> ReadWaveformPacketTimestamps(quint32 startOffset, quint32 endOffset) const;
    QByteArray ReadVirtualWaveformBytes(quint64 virtualByteOffset, int byteCount) const;

    static bool IsG3xIdxHeader(const QByteArray& headerBytes);
    static QString ReadAscii(const QByteArray& bytes, int offset, int length);
    static quint16 ReadUInt16LE(const QByteArray& bytes, int offset);
    static quint32 ReadUInt32LE(const QByteArray& bytes, int offset);
};

#endif // BMCG3XDATAPARSING_H
