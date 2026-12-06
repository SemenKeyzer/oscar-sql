/* BMC USR Session Chain Unit Tests
 *
 * Tests that the legacy BMC loader reads every historic session in a .USR file, including
 * those after a headerless record that breaks the 'next session' pointer chain (#343),
 * and builds nights without waveform from the records' trend arrays (#445).
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "bmcusrsessionstests.h"

#include <QByteArray>
#include <QDate>
#include <QFile>
#include <QTemporaryDir>
#include <QtEndian>

#include "SleepLib/loader_plugins/bmcDataParsing.h"

namespace {

//! Offset of the first historic session record in a .USR file
constexpr int kSessionsStart = 0x102340;
//! Length of the smallest record ReadHistoricSession() accepts: header fields up to the
//! 0x45 message list, then its 0xFF terminator (1 type byte + 4 data bytes).
constexpr int kRecordLength = 0x4A;

//! Exposes the protected USR reader for testing.
class TestableBmcData : public BmcData
{
public:
    using BmcData::BmcData;
    using BmcData::ReadAllSessions;
};

//! Encode a date the way BmcEncodedDate::DecodeDate() expects it.
quint16 encodeDate(const QDate &date)
{
    return static_cast<quint16>(((date.year() - 2000) << 9) | (date.month() << 5) | date.day());
}

/**
 * @brief Build a minimal historic session record
 * @param date Session date
 * @param next File offset written as the record's 'next session' pointer
 */
QByteArray makeRecord(const QDate &date, quint32 next)
{
    QByteArray rec(kRecordLength, '\0');
    rec[0] = static_cast<char>(0xE1);
    qToLittleEndian<quint32>(next, rec.data() + 1);
    qToLittleEndian<quint16>(encodeDate(date), rec.data() + 0x07);
    qToLittleEndian<quint16>(360, rec.data() + 0x0f);   // duration, minutes
    rec[0x45] = static_cast<char>(0xFF);                 // empty message list
    return rec;
}

/**
 * @brief Write a .USR file holding an in-progress session and the given historic area
 * @param dir     Directory to write 12345678.USR into
 * @param history Bytes placed at kSessionsStart
 */
bool writeUsr(const QString &dir, const QByteArray &history)
{
    QByteArray usr(kSessionsStart, '\0');
    qToLittleEndian<quint16>(encodeDate(QDate(2026, 10, 7)), usr.data() + 0x431);
    usr[0x441] = static_cast<char>(0xFF);                // in-progress session has no messages
    usr.append(history);

    QFile f(dir + QStringLiteral("/12345678.USR"));
    if (!f.open(QIODevice::WriteOnly))
        return false;
    return f.write(usr) == usr.size();
}

QList<QDate> sessionDates(const QList<BmcUsrSession> &sessions)
{
    QList<QDate> dates;
    for (const auto &s : sessions)
        dates.append(s.StartTimestamp.date());
    return dates;
}

} // namespace

void BmcUsrSessionsTests::testSessionsAfterHeaderlessRecordsAreRead()
{
    // Mirrors the card in #343: two records, a headerless fragment that the second
    // record's 'next' points at, one record whose 'next' points at another fragment,
    // then the rest of the chain to the end of the file.
    const QByteArray fragmentA(289, '\0');
    QByteArray fragmentB(583, '\0');
    fragmentB[0] = 0x03;

    QByteArray history;
    auto at = [&history]() { return static_cast<quint32>(kSessionsStart + history.size()); };

    history.append(makeRecord(QDate(2025, 12, 16), at() + kRecordLength));
    history.append(makeRecord(QDate(2025, 12, 17), at() + kRecordLength));
    history.append(fragmentA);
    history.append(makeRecord(QDate(2025, 12, 21), at() + kRecordLength));
    history.append(fragmentB);
    history.append(makeRecord(QDate(2025, 12, 23), at() + kRecordLength));
    history.append(makeRecord(QDate(2026, 10, 2), at() + kRecordLength));   // ends at EOF

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeUsr(dir.path(), history));

    TestableBmcData data(dir.path());
    data.ReadAllSessions();

    const QList<QDate> expected {
        QDate(2025, 12, 16), QDate(2025, 12, 17), QDate(2025, 12, 21),
        QDate(2025, 12, 23), QDate(2026, 10, 2),
        QDate(2026, 10, 7)   // in-progress session, appended last
    };
    QCOMPARE(sessionDates(data.AllUsrSessions), expected);
}

void BmcUsrSessionsTests::testLastRecordWithUnsetNextPointer()
{
    QByteArray history;
    auto at = [&history]() { return static_cast<quint32>(kSessionsStart + history.size()); };

    history.append(makeRecord(QDate(2026, 9, 28), at() + kRecordLength));
    history.append(makeRecord(QDate(2026, 9, 29), 0xFFFFFFFF));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeUsr(dir.path(), history));

    TestableBmcData data(dir.path());
    data.ReadAllSessions();

    const QList<QDate> expected { QDate(2026, 9, 28), QDate(2026, 9, 29), QDate(2026, 10, 7) };
    QCOMPARE(sessionDates(data.AllUsrSessions), expected);
}

namespace {

//! Append a typed array header (type, count, two pad bytes) to a historic record.
void appendArrayHeader(QByteArray &rec, quint8 type, quint16 count)
{
    rec.append(static_cast<char>(type));
    char buf[2];
    qToLittleEndian<quint16>(count, buf);
    rec.append(buf, 2);
    rec.append(2, '\0');
}

//! A pressure run for BmcBuildTrendSessions() tests.
BmcTrendRun run(int startMinute, int minutes, int value)
{
    BmcTrendRun r;
    r.StartMinute = startMinute;
    r.Minutes = minutes;
    r.Value = value;
    return r;
}

//! A USR night in the shape of the #445 card: noon to mask-on as three value-0 runs.
BmcUsrSession trendNight()
{
    BmcUsrSession usr;
    usr.StartTimestamp = QDateTime(QDate(2026, 11, 16), QTime(12, 0, 0));
    usr.PressureTrend = { run(0, 254, 0), run(254, 254, 0), run(508, 143, 0),
                          run(651, 171, 15), run(822, 9, 16),       // 22:51 to 01:51
                          run(831, 2, 0),                            // mask off
                          run(833, 10, 17),                          // 01:53 to 02:03
                          run(843, 2, 0) };
    usr.LeakTrend = { run(651, 100, 3), run(751, 80, 0), run(833, 10, 5) };   // not imported
    return usr;
}

BmcRespiratoryEvent osaEvent(const QDateTime &start, int seconds)
{
    BmcRespiratoryEvent e;
    e.EventType = BmcRespiratoryEventType::OSA;
    e.StartTime = start;
    e.DurationSeconds = seconds;
    e.EndTime = start.addSecs(seconds);
    return e;
}

} // namespace

void BmcUsrSessionsTests::testTrendArraysAreDecoded()
{
    // Bytes as on the #445 card: 0x81 pairs (value, minutes), 0x86 (start, value, minutes).
    QByteArray rec = makeRecord(QDate(2026, 11, 16), 0);
    const QByteArray pressure = QByteArray::fromHex("00fe00fe008f0fab100900021105");
    appendArrayHeader(rec, 0x81, pressure.size() / 2);
    rec.append(pressure);
    const QByteArray leak = QByteArray::fromHex("8c020067f302010a");
    appendArrayHeader(rec, 0x86, leak.size() / 4);
    rec.append(leak);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeUsr(dir.path(), rec));

    TestableBmcData data(dir.path());
    data.ReadAllSessions();
    QCOMPARE(data.AllUsrSessions.size(), 2);
    const BmcUsrSession &s = data.AllUsrSessions.first();

    QCOMPARE(s.PressureTrend.size(), 7);
    QCOMPARE(s.PressureTrend.at(3).StartMinute, 651);
    QCOMPARE(s.PressureTrend.at(3).Minutes, 171);
    QCOMPARE(s.PressureTrend.at(3).Value, 15);
    QCOMPARE(s.PressureTrend.at(4).StartMinute, 822);
    QCOMPARE(s.PressureTrend.at(4).Value, 16);
    QCOMPARE(s.PressureTrend.at(5).Value, 0);
    QCOMPARE(s.PressureTrend.at(6).StartMinute, 833);
    QCOMPARE(s.PressureTrend.at(6).Value, 17);

    QCOMPARE(s.LeakTrend.size(), 2);
    QCOMPARE(s.LeakTrend.at(0).StartMinute, 652);
    QCOMPARE(s.LeakTrend.at(0).Value, 0);
    QCOMPARE(s.LeakTrend.at(0).Minutes, 103);
    QCOMPARE(s.LeakTrend.at(1).StartMinute, 755);
    QCOMPARE(s.LeakTrend.at(1).Value, 1);
    QCOMPARE(s.LeakTrend.at(1).Minutes, 10);

    // The in-progress session has no trend.
    QVERIFY(data.AllUsrSessions.last().PressureTrend.isEmpty());
}

void BmcUsrSessionsTests::testTrendSessionsFollowMaskOnTimes()
{
    BmcUsrSession usr = trendNight();
    const QDateTime noon = usr.StartTimestamp;
    usr.RespiratoryEvents = { osaEvent(noon.addSecs(700 * 60), 20),     // inside the first span
                              osaEvent(noon.addSecs(843 * 60), 10) };   // just after the second

    const QList<BmcSession*> sessions = BmcBuildTrendSessions(usr, true);
    QCOMPARE(sessions.size(), 2);

    const BmcSession *first = sessions.at(0);
    QCOMPARE(first->StartTimestamp, QDateTime(QDate(2026, 11, 16), QTime(22, 51, 0)));
    QCOMPARE(first->EndTimestamp, QDateTime(QDate(2026, 11, 17), QTime(1, 51, 0)));
    QCOMPARE(first->PressureSnapshots.size(), 180 + 1);
    QCOMPARE(first->PressureSnapshots.first().Timestamp, first->StartTimestamp);
    QCOMPARE(first->PressureSnapshots.first().EpapHundredths, 750);
    QCOMPARE(first->PressureSnapshots.first().IpapHundredths, 750);
    QCOMPARE(first->PressureSnapshots.last().Timestamp, first->EndTimestamp.addSecs(-1));
    QCOMPARE(first->PressureSnapshots.last().IpapHundredths, 800);
    QCOMPARE(first->RespiratoryEvents.size(), 1);

    const BmcSession *second = sessions.at(1);
    QCOMPARE(second->StartTimestamp, QDateTime(QDate(2026, 11, 17), QTime(1, 53, 0)));
    // Widened from 02:03:00 to hold the event that ends at 02:03:10.
    QCOMPARE(second->EndTimestamp, QDateTime(QDate(2026, 11, 17), QTime(2, 3, 11)));
    QCOMPARE(second->PressureSnapshots.first().IpapHundredths, 850);
    QCOMPARE(second->RespiratoryEvents.size(), 1);

    qDeleteAll(sessions);
}

void BmcUsrSessionsTests::testTrendSessionsBilevel()
{
    const BmcUsrSession usr = trendNight();

    const QList<BmcSession*> sessions = BmcBuildTrendSessions(usr, false);
    QCOMPARE(sessions.size(), 2);
    for (const BmcSession *s : sessions) {
        for (const BmcPressureSnapshot &snap : s->PressureSnapshots) {
            QVERIFY(snap.EpapHundredths > 0);
            QCOMPARE(snap.IpapHundredths, 0);
        }
    }
    qDeleteAll(sessions);

    // No use at all: no sessions, so the caller falls back to the USR duration.
    BmcUsrSession idle;
    idle.StartTimestamp = usr.StartTimestamp;
    idle.PressureTrend = { run(0, 254, 0) };
    QVERIFY(BmcBuildTrendSessions(idle, true).isEmpty());
}
