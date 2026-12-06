/* Respiratory Events Unit Tests
 *
 * Tests that re-saving a session replaces its respiratory_events rows rather than
 * appending another copy, and that the load-time repair rebuilds rows written before
 * that was fixed (#335).  Also tests that a row's start and end are those of the event,
 * whose flag marks its end, and the repair of rows written with the two the wrong way
 * round (#461), that event_type marks the channels counted toward AHI (#464), and that an
 * SpO2 drop's depth is stored (#470).
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "respiratoryeventstests.h"

#include <QDateTime>
#include <QSqlQuery>
#include <QTemporaryDir>

#include "SleepLib/appsettings.h"
#include "SleepLib/common.h"
#include "SleepLib/machine.h"
#include "SleepLib/preferences.h"
#include "SleepLib/profiles.h"
#include "SleepLib/schema.h"
#include "SleepLib/session.h"
#include "database/database_manager.h"
#include "database/respiratory_events_repository.h"

namespace {

const QString kProfileName = QStringLiteral("RespiratoryEventsUnitTest");

// 3 obstructive apneas + 2 hypopneas: 5 respiratory_events rows per correct save.
constexpr int kEventCount = 5;

} // namespace

void RespiratoryEventsTests::initTestCase()
{
    // note: need dummy app for QtSql even though headless (each suite owns its own)
    static int argc = 1;
    static char appName[] = "test";
    static char *argv[] = { appName, nullptr };
    m_app = new QCoreApplication(argc, argv);

    if (DatabaseManager::instance().isOpen()) {
        DatabaseManager::instance().close();
    }

    m_tempDir = new QTemporaryDir(QDir::tempPath() + QStringLiteral("/oscar-respeventstests-XXXXXX"));
    QVERIFY(m_tempDir->isValid());

    m_previousAppData = GetAppData();
    SetAppData(m_tempDir->path());

    p_profile = nullptr;
    p_pref = new Preferences(QStringLiteral("Preferences"));
    p_pref->Open();
    AppSetting = new AppWideSetting(p_pref);
    QVERIFY(DatabaseManager::instance().initialize(m_tempDir->path() + QStringLiteral("/oscar.db")));

    schema::init();
    Profiles::Scan();

    const QString profileDir = m_tempDir->path() + QStringLiteral("/Profiles/") + kProfileName;
    p_profile = Profiles::Get(kProfileName);
    if (p_profile == nullptr) {
        p_profile = Profiles::Create(kProfileName, &profileDir);
    }
    QVERIFY(p_profile != nullptr);

    const MachineInfo info(
        MT_CPAP, 0, QStringLiteral("RespEventsTestLoader"), QStringLiteral("Test"),
        QStringLiteral("Test CPAP"), QString(), QStringLiteral("resp-events-cpap"),
        QStringLiteral("Test"), QDateTime::currentDateTime(), 1);
    m_machine = p_profile->CreateMachine(info);
    QVERIFY(m_machine != nullptr);
    QVERIFY(m_machine->SaveToDatabase());
    QVERIFY(m_machine->getProfileId() > 0);

    const qint64 startMs = QDateTime(QDate(2026, 10, 1), QTime(23, 0)).toMSecsSinceEpoch();
    m_session = new Session(m_machine, static_cast<SessionID>(startMs / 1000L));
    EventList *oa = m_session->AddEventList(CPAP_Obstructive, EVL_Event);
    oa->AddEvent(startMs + 10 * 60000LL, 12);
    oa->AddEvent(startMs + 20 * 60000LL, 15);
    oa->AddEvent(startMs + 30 * 60000LL, 12);
    EventList *h = m_session->AddEventList(CPAP_Hypopnea, EVL_Event);
    h->AddEvent(startMs + 40 * 60000LL, 20);
    h->AddEvent(startMs + 50 * 60000LL, 18);
    m_session->really_set_first(startMs);
    m_session->really_set_last(startMs + 60 * 60000LL);
    m_session->SetChanged(true);
    QVERIFY(m_machine->AddSession(m_session));
    QVERIFY(m_machine->SaveSession(m_session));
    QVERIFY(m_session->sessionRowId() > 0);
    QCOMPARE(rowCount(m_session), kEventCount);
}

int RespiratoryEventsTests::rowCount(const Session *sess) const
{
    QSqlQuery query(DatabaseManager::instance().database());
    query.prepare(QStringLiteral("SELECT COUNT(*) FROM respiratory_events WHERE session_id = ?"));
    query.addBindValue(sess->sessionRowId());
    if (!query.exec() || !query.next()) return -1;
    return query.value(0).toInt();
}

QStringList RespiratoryEventsTests::rows(const Session *sess) const
{
    QStringList result;
    QSqlQuery query(DatabaseManager::instance().database());
    query.prepare(QStringLiteral(
        "SELECT channel_id, start_time, end_time, duration, event_type FROM respiratory_events "
        "WHERE session_id = ? ORDER BY end_time, channel_id"));
    query.addBindValue(sess->sessionRowId());
    if (!query.exec()) return result;
    while (query.next()) {
        result << QStringLiteral("%1 %2 %3 %4 %5").arg(query.value(0).toLongLong())
                      .arg(query.value(1).toLongLong()).arg(query.value(2).toLongLong())
                      .arg(query.value(3).toInt()).arg(query.value(4).toInt());
    }
    return result;
}

QStringList RespiratoryEventsTests::expectedRows() const
{
    // An event is flagged at its end and the flag's value is its duration in seconds, so
    // a row runs from the flag time minus the duration to the flag time.
    const qint64 startMs = QDateTime(QDate(2026, 10, 1), QTime(23, 0)).toMSecsSinceEpoch();
    const auto row = [startMs](ChannelID channel, int minute, int seconds) {
        const qint64 flag = startMs + minute * 60000LL;
        return QStringLiteral("%1 %2 %3 %4 1").arg(channel).arg(flag - seconds * 1000LL).arg(flag).arg(seconds);
    };
    return { row(CPAP_Obstructive, 10, 12), row(CPAP_Obstructive, 20, 15), row(CPAP_Obstructive, 30, 12),
             row(CPAP_Hypopnea, 40, 20), row(CPAP_Hypopnea, 50, 18) };
}

void RespiratoryEventsTests::testRowTimesAreThoseOfTheEvent()
{
    QCOMPARE(rows(m_session), expectedRows());
}

void RespiratoryEventsTests::testEventTypeFollowsAhiChannels()
{
    // The system report "Respiratory Events" selects event_type = 1 as "AHI-contributing
    // only". RERA counts toward RDI, not AHI, yet it used to get a 1 from a list of its own.
    const qint64 flag = QDateTime(QDate(2026, 10, 1), QTime(23, 30)).toMSecsSinceEpoch();
    const auto typeOf = [flag](ChannelID channel) {
        EventList list(EVL_Event);
        list.AddEvent(flag, 12);
        QList<RespiratoryEventData> rows;
        Session::appendRespiratoryEvents(rows, 1, 1, channel, &list);
        return rows.size() == 1 ? rows.first().eventType : -1;
    };

    QVERIFY(!ahiChannels.isEmpty());
    for (ChannelID channel : ahiChannels) {
        QCOMPARE(typeOf(channel), 1);
    }
    QCOMPARE(typeOf(CPAP_RERA), 0);
    QCOMPARE(typeOf(CPAP_LargeLeak), 0);
    QCOMPARE(typeOf(CPAP_VSnore), 0);
}

void RespiratoryEventsTests::testResaveReplacesRows()
{
    // Recompress, reindex and the day split all re-save a session like this.
    m_session->SetChanged(true);
    QVERIFY(m_machine->SaveSession(m_session));
    QCOMPARE(rowCount(m_session), kEventCount);

    RespiratoryEventsRepository repo;
    QVERIFY(repo.findSessionsWithExcessRows(m_machine->getProfileId()).isEmpty());
}

void RespiratoryEventsTests::testRepairRebuildsDuplicatedRows()
{
    const qint64 profileId = m_machine->getProfileId();
    const qint64 rowId = m_session->sessionRowId();
    QSqlQuery query(DatabaseManager::instance().database());

    // What a pre-fix re-save left behind: a second copy of every row...
    query.prepare(QStringLiteral(
        "INSERT INTO respiratory_events "
        "(session_id, profile_id, channel_id, event_type, start_time, end_time, duration) "
        "SELECT session_id, profile_id, channel_id, event_type, start_time, end_time, duration "
        "FROM respiratory_events WHERE session_id = ?"));
    query.addBindValue(rowId);
    QVERIFY(query.exec());
    // ...plus a stale row for a channel that has no event list any more.
    query.prepare(QStringLiteral(
        "INSERT INTO respiratory_events "
        "(session_id, profile_id, channel_id, event_type, start_time, end_time, duration) "
        "VALUES (?, ?, ?, 1, ?, ?, 10)"));
    query.addBindValue(rowId);
    query.addBindValue(profileId);
    query.addBindValue(static_cast<int>(CPAP_ClearAirway));
    query.addBindValue(m_session->first() + 5 * 60000LL);
    query.addBindValue(m_session->first() + 5 * 60000LL + 10000LL);
    QVERIFY(query.exec());
    QCOMPARE(rowCount(m_session), 2 * kEventCount + 1);

    RespiratoryEventsRepository repo;
    QCOMPARE(repo.findSessionsWithExcessRows(profileId), QList<qint64>{ rowId });

    // The repair runs at profile load, when only summaries are in memory.
    m_session->TrashEvents();
    QVERIFY(p_profile->repairRespiratoryEvents(profileId, nullptr));

    QCOMPARE(rowCount(m_session), kEventCount);
    QVERIFY(repo.findSessionsWithExcessRows(profileId).isEmpty());
    QVERIFY(!m_session->eventsLoaded());
}

void RespiratoryEventsTests::testRepairRebuildsRowTimes()
{
    const qint64 profileId = m_machine->getProfileId();
    const qint64 rowId = m_session->sessionRowId();
    QSqlQuery query(DatabaseManager::instance().database());

    // What a build before #461 stored: the flag time as the start, and the end one
    // duration after it.
    query.prepare(QStringLiteral(
        "UPDATE respiratory_events SET start_time = end_time, end_time = end_time + duration * 1000 "
        "WHERE session_id = ?"));
    query.addBindValue(rowId);
    QVERIFY(query.exec());
    QVERIFY(rows(m_session) != expectedRows());
    // A row whose event list is gone must not survive either.
    query.prepare(QStringLiteral(
        "INSERT INTO respiratory_events "
        "(session_id, profile_id, channel_id, event_type, start_time, end_time, duration) "
        "VALUES (?, ?, ?, 1, ?, ?, 10)"));
    query.addBindValue(rowId);
    query.addBindValue(profileId);
    query.addBindValue(static_cast<int>(CPAP_ClearAirway));
    query.addBindValue(m_session->first() + 5 * 60000LL);
    query.addBindValue(m_session->first() + 5 * 60000LL + 10000LL);
    QVERIFY(query.exec());

    // The repair runs at profile load, when only summaries are in memory, and reads the
    // stored event lists itself.
    m_session->TrashEvents();
    QVERIFY(p_profile->repairRespiratoryEventTimes(profileId, nullptr));

    QCOMPARE(rows(m_session), expectedRows());
    QVERIFY(!m_session->eventsLoaded());
}

void RespiratoryEventsTests::testRepairRowTimesTwice()
{
    // The rows are rebuilt from the event lists, not shifted, so a second run (after a
    // crash before the preference was saved, say) leaves them as they are.
    QVERIFY(p_profile->repairRespiratoryEventTimes(m_machine->getProfileId(), nullptr));
    QCOMPARE(rows(m_session), expectedRows());
}

void RespiratoryEventsTests::testSpO2DropDepthIsStored()
{
    // A calculated SpO2 drop is flagged with two values: how long it lasted and how deep it
    // went, in SpO2 points from the baseline to the lowest reading.  The depth used to stay
    // in the compressed event data only; the table's desaturation column was never filled.
    const qint64 startMs = QDateTime(QDate(2026, 10, 3), QTime(23, 0)).toMSecsSinceEpoch();
    Session *sess = new Session(m_machine, static_cast<SessionID>(startMs / 1000L));
    EventList *drops = sess->AddEventList(OXI_SPO2Drop, EVL_Event, 1.0, 0.0, 0.0, 0.0, 0.0, true);
    drops->AddEvent(startMs + 10 * 60000LL, 24.0f, 5.0f);   // 24 s long, 5 points deep
    drops->AddEvent(startMs + 20 * 60000LL, 30.0f, 0.0f);   // flagged before depths were recorded
    EventList *pulse = sess->AddEventList(OXI_PulseChange, EVL_Event, 1.0, 0.0, 0.0, 0.0, 0.0, true);
    pulse->AddEvent(startMs + 30 * 60000LL, 12.0f, 9.0f);   // its second value is a pulse change
    sess->really_set_first(startMs);
    sess->really_set_last(startMs + 60 * 60000LL);
    sess->SetChanged(true);
    QVERIFY(m_machine->AddSession(sess));
    QVERIFY(m_machine->SaveSession(sess));

    const auto depths = [sess]() {
        QStringList result;
        QSqlQuery query(DatabaseManager::instance().database());
        query.prepare(QStringLiteral(
            "SELECT channel_id, duration, desaturation FROM respiratory_events "
            "WHERE session_id = ? ORDER BY end_time"));
        query.addBindValue(sess->sessionRowId());
        if (!query.exec()) return result;
        while (query.next()) {
            result << QStringLiteral("%1 %2 %3").arg(query.value(0).toLongLong()).arg(query.value(1).toInt())
                          .arg(query.value(2).isNull() ? QStringLiteral("none") : QString::number(query.value(2).toDouble()));
        }
        return result;
    };
    const QStringList expected = {
        QStringLiteral("%1 24 5").arg(OXI_SPO2Drop),
        QStringLiteral("%1 30 none").arg(OXI_SPO2Drop),      // no depth known: left empty, not 0
        QStringLiteral("%1 12 none").arg(OXI_PulseChange),   // not a desaturation
    };
    QCOMPARE(depths(), expected);

    // Rows written by an earlier build have no depth; the rebuild reads it from the stored
    // event list.
    QSqlQuery query(DatabaseManager::instance().database());
    query.prepare(QStringLiteral("UPDATE respiratory_events SET desaturation = NULL WHERE session_id = ?"));
    query.addBindValue(sess->sessionRowId());
    QVERIFY(query.exec());
    sess->TrashEvents();
    QVERIFY(p_profile->repairRespiratoryEventTimes(m_machine->getProfileId(), nullptr));
    QCOMPARE(depths(), expected);
}

void RespiratoryEventsTests::cleanupTestCase()
{
    Profiles::profiles.clear();

    delete p_profile;
    p_profile = nullptr;
    delete AppSetting;
    AppSetting = nullptr;
    delete p_pref;
    p_pref = nullptr;

    DatabaseManager::instance().close();
    SetAppData(m_previousAppData);

    delete m_tempDir;
    m_tempDir = nullptr;
    delete m_app;
    m_app = nullptr;
}
