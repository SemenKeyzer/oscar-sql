/* BMC Legacy Read Unit Tests
 *
 * Tests that the legacy BMC loader reads damaged or truncated card files without hanging,
 * keeps what was read completely before the damage, and reads fixed-size fields and
 * lookup tables within their bounds.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "bmclegacyreadtests.h"

#include <QByteArray>
#include <QDate>
#include <QFile>
#include <QTemporaryDir>
#include <QtEndian>

#include <cstring>
#include <stdexcept>

#include "SleepLib/loader_plugins/bmcDataParsing.h"

namespace {

//! Offset of the in-progress session's start date in a .USR file
constexpr int kInProgressDate = 0x431;
//! Offset of the in-progress session's first message in a .USR file
constexpr int kInProgressMessages = 0x441;
//! Offset of the first historic session record in a .USR file
constexpr int kSessionsStart = 0x102340;
//! Offset of the 0x45 message list in a historic record
constexpr int kMessageList = 0x45;
//! Size of one IDX packet
constexpr int kIdxPacket = 512;

//! Exposes the protected readers for testing.
class TestableBmcData : public BmcData
{
public:
    using BmcData::BmcData;
    using BmcData::ReadAllSessions;
    using BmcData::ReadIdxFile;
};

//! Encode a date the way BmcEncodedDate::DecodeDate() expects it.
quint16 encodeDate(const QDate &date)
{
    return static_cast<quint16>(((date.year() - 2000) << 9) | (date.month() << 5) | date.day());
}

bool writeFile(const QString &path, const QByteArray &bytes)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    return f.write(bytes) == bytes.size();
}

QString usrPath(const QTemporaryDir &dir)
{
    return dir.path() + QStringLiteral("/12345678.USR");
}

/**
 * @brief The start of a .USR file up to the in-progress session's messages
 * @param date In-progress session date
 */
QByteArray usrHead(const QDate &date)
{
    QByteArray usr(kInProgressMessages, '\0');
    qToLittleEndian<quint16>(encodeDate(date), usr.data() + kInProgressDate);
    return usr;
}

/**
 * @brief A .USR file with an empty in-progress session and @p history at kSessionsStart
 */
QByteArray usrWithHistory(const QByteArray &history)
{
    QByteArray usr = usrHead(QDate(2026, 10, 7));
    usr.append(static_cast<char>(0xFF));
    usr.append(kSessionsStart - usr.size(), '\0');
    usr.append(history);
    return usr;
}

/**
 * @brief The fixed header of a historic session record, up to its 0x45 message list
 * @param date Session date
 */
QByteArray recordHead(const QDate &date)
{
    QByteArray rec(kMessageList, '\0');
    rec[0] = static_cast<char>(0xE1);
    qToLittleEndian<quint32>(0, rec.data() + 1);        // no 'next': runs to the end of file
    qToLittleEndian<quint16>(encodeDate(date), rec.data() + 0x07);
    qToLittleEndian<quint16>(360, rec.data() + 0x0f);   // duration, minutes
    return rec;
}

//! One 512-byte IDX packet for @p date whose waveform starts in ring file .000.
QByteArray idxPacket(const QDate &date)
{
    QByteArray p(kIdxPacket, '\0');
    p[0] = static_cast<char>(0xAA);
    p[1] = static_cast<char>(0xAA);
    p[4] = static_cast<char>(date.year() - 2000);
    p[5] = static_cast<char>(date.month());
    p[6] = static_cast<char>(date.day());
    p[0x13] = static_cast<char>(0xFF);   // no 'next' file
    return p;
}

//! Decode one waveform packet whose raw I:E ratio is @p raw.
BmcWaveformPacket packetWithIERatio(qint16 raw)
{
    char buffer[sizeof(BmcWaveformPacketStruct)];
    std::memset(buffer, 0, sizeof(buffer));
    reinterpret_cast<BmcWaveformPacketStruct*>(buffer)->IERatio = raw;
    return BmcWaveformPacket(buffer);
}

} // namespace

void BmcLegacyReadTests::testInProgressSessionStopsAtEndOfFile()
{
    QByteArray usr = usrHead(QDate(2026, 10, 7));
    usr.append(QByteArray::fromHex("0703011e0f"));   // CSA at +01:30, 15 s
    usr.append(QByteArray::fromHex("02050607"));     // type 0x02: three bytes, no length
    usr.append(QByteArray::fromHex("0803020014"));   // OSA at +02:00, 20 s
    usr.append(QByteArray::fromHex("090303"));       // hypopnea, cut after its first byte

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeFile(usrPath(dir), usr));

    TestableBmcData data(dir.path());
    data.ReadAllSessions();

    QCOMPARE(data.AllUsrSessions.size(), 1);
    const QList<BmcRespiratoryEvent> &events = data.AllUsrSessions.first().RespiratoryEvents;
    QCOMPARE(events.size(), 2);
    QCOMPARE(int(events.at(0).EventType), int(BmcRespiratoryEventType::CSA));
    QCOMPARE(events.at(0).DurationSeconds, 15);
    QCOMPARE(int(events.at(1).EventType), int(BmcRespiratoryEventType::OSA));
    QCOMPARE(events.at(1).DurationSeconds, 20);
}

void BmcLegacyReadTests::testInProgressShortEventRecordIgnored()
{
    QByteArray usr = usrHead(QDate(2026, 10, 7));
    usr.append(QByteArray::fromHex("070105"));   // CSA record with one data byte
    usr.append(static_cast<char>(0xFF));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeFile(usrPath(dir), usr));

    TestableBmcData data(dir.path());
    data.ReadAllSessions();

    QCOMPARE(data.AllUsrSessions.size(), 1);
    QVERIFY(data.AllUsrSessions.first().RespiratoryEvents.isEmpty());
}

void BmcLegacyReadTests::testHistoricRecordWithoutTerminatorStops()
{
    // The message list holds two items and then the file ends: no 0xFF terminator.
    QByteArray rec = recordHead(QDate(2026, 9, 28));
    rec.append(QByteArray::fromHex("0101000000"));
    rec.append(QByteArray::fromHex("0202000000"));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeFile(usrPath(dir), usrWithHistory(rec)));

    TestableBmcData data(dir.path());
    data.ReadAllSessions();

    QCOMPARE(data.AllUsrSessions.size(), 2);   // the record, then the in-progress session
    QCOMPARE(data.AllUsrSessions.first().StartTimestamp.date(), QDate(2026, 9, 28));
    QVERIFY(data.AllUsrSessions.first().RespiratoryEvents.isEmpty());
}

void BmcLegacyReadTests::testHistoricEventArrayCutKeepsCompleteEvents()
{
    // An OSA array that announces three events; the file ends one byte into the third.
    QByteArray rec = recordHead(QDate(2026, 9, 28));
    rec.append(QByteArray::fromHex("ff00000000"));   // empty message list
    rec.append(QByteArray::fromHex("8303000000"));   // type 0x83, count 3, two pad bytes
    rec.append(QByteArray::fromHex("0a1e0f"));       // +10:30, 15 s
    rec.append(QByteArray::fromHex("0b0014"));       // +11:00, 20 s
    rec.append(QByteArray::fromHex("0c"));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeFile(usrPath(dir), usrWithHistory(rec)));

    TestableBmcData data(dir.path());
    data.ReadAllSessions();

    QCOMPARE(data.AllUsrSessions.size(), 2);
    const QList<BmcRespiratoryEvent> &events = data.AllUsrSessions.first().RespiratoryEvents;
    QCOMPARE(events.size(), 2);
    QCOMPARE(events.at(0).DurationSeconds, 15);
    QCOMPARE(events.at(1).DurationSeconds, 20);
}

void BmcLegacyReadTests::testIdxShortFinalPacketKeepsEarlierEntries()
{
    QByteArray idx(0x800, '\0');
    idx.append(idxPacket(QDate(2026, 9, 27)));
    idx.append(idxPacket(QDate(2026, 9, 28)));
    idx.append(idxPacket(QDate(2026, 9, 29)).left(0x100));   // the file ends mid-packet

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeFile(usrPath(dir), QByteArray()));
    QVERIFY(writeFile(dir.path() + QStringLiteral("/12345678.idx"), idx));

    TestableBmcData data(dir.path());
    try {
        data.ReadIdxFile();
    } catch (const std::exception &e) {
        QFAIL(qPrintable(QStringLiteral("ReadIdxFile threw: %1").arg(e.what())));
    }

    QCOMPARE(data.AllIdxEntries.size(), 2);
    QCOMPARE(data.AllMachineSettings.size(), 2);
    QCOMPARE(data.AllIdxEntries.last().Timestamp.date(), QDate(2026, 9, 28));
}

void BmcLegacyReadTests::testIERatioOutsideTableReadsZero()
{
    const BmcWaveformPacket top = packetWithIERatio(100);
    QCOMPARE(top.IERatio, 0.0f);
    QCOMPARE(top.Raw.IERatioMapped, qint16(0));

    const BmcWaveformPacket negative = packetWithIERatio(-1);
    QCOMPARE(negative.IERatio, 0.0f);
    QCOMPARE(negative.Raw.IERatioMapped, qint16(0));

    // The table's last entry is still read: 100 - 90.8.
    const BmcWaveformPacket last = packetWithIERatio(99);
    QVERIFY(qAbs(last.IERatio - 9.2f) < 0.001f);
    QCOMPARE(last.Raw.IERatioMapped, qint16(9));
}

void BmcLegacyReadTests::testMachineInfoFieldsAreBounded()
{
    QByteArray usr(0x2296 + 0x40, '\0');
    // Serial: 32 characters with no NUL, followed by more text that is not part of it.
    const QByteArray serial("ABCDEFGHIJKLMNOPQRSTUVWXYZ012345");
    std::memcpy(usr.data() + 0x2d, serial.constData(), 32);
    std::memset(usr.data() + 0x2d + 32, 'X', 16);
    // Model: a non-ASCII byte before the NUL.
    const QByteArray model("Model\xE9", 6);
    std::memcpy(usr.data() + 0x2296, model.constData(), model.size());

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeFile(usrPath(dir), usr));

    TestableBmcData data(dir.path());
    const BmcMachineInfo info = data.ReadMachineInfo();
    QCOMPARE(info.SerialNumber, QString::fromLatin1(serial));
    QCOMPARE(info.Model, QStringLiteral(u"Modelé"));
}
