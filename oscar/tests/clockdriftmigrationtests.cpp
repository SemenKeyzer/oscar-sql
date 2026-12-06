/* ClockDrift Migration Unit Tests
 *
 * Tests the one-time move of the legacy ClockDrift preference into device_time_corrections
 * (#441).
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "clockdriftmigrationtests.h"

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
#include "database/preferences_repository.h"

namespace {

const QString kProfileName = QStringLiteral("ClockDriftMigrationUnitTest");

constexpr int kDriftSeconds = 3600;

} // namespace

void ClockDriftMigrationTests::initTestCase()
{
    // note: need dummy app for QtSql even though headless (each suite owns its own)
    static int argc = 1;
    static char appName[] = "test";
    static char *argv[] = { appName, nullptr };
    m_app = new QCoreApplication(argc, argv);

    if (DatabaseManager::instance().isOpen()) {
        DatabaseManager::instance().close();
    }

    m_tempDir = new QTemporaryDir(QDir::tempPath() + QStringLiteral("/oscar-clockdrifttests-XXXXXX"));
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
        MT_CPAP, 0, QStringLiteral("ClockDriftTestLoader"), QStringLiteral("Test"),
        QStringLiteral("Test CPAP"), QString(), QStringLiteral("clock-drift-cpap"),
        QStringLiteral("Test"), QDateTime(QDate(2026, 3, 1), QTime(8, 0)), 1);
    m_machine = p_profile->CreateMachine(info);
    QVERIFY(m_machine != nullptr);
    QVERIFY(m_machine->SaveToDatabase());
    QVERIFY(m_machine->getProfileId() > 0);

    // The migration needs at least one day for the row's date_from.
    const qint64 start = QDateTime(QDate(2026, 3, 1), QTime(23, 0)).toMSecsSinceEpoch();
    Session *sess = new Session(m_machine, static_cast<SessionID>(start / 1000L));
    sess->really_set_first(start);
    sess->really_set_last(start + 6 * 3600000LL);
    QVERIFY(m_machine->AddSession(sess));
}

void ClockDriftMigrationTests::testMigrationRunsOnceWithoutNormalClose()
{
    const qint64 profileId = m_machine->getProfileId();

    // A 1.x profile: the offset lives only in the preference.
    QVERIFY(PreferencesRepository().savePreference(profileId, QStringLiteral("profile"),
                                                   STR_CS_ClockDrift, kDriftSeconds));
    QVERIFY(p_profile->loadExtendedDataFromDatabase());
    QCOMPARE(p_profile->cpap->clockDrift(), kDriftSeconds);

    auto activeRows = [this]() {
        QSqlQuery q(DatabaseManager::instance().database());
        q.prepare(QStringLiteral("SELECT COUNT(*), COALESCE(SUM(offset_ms), 0) FROM device_time_corrections "
                                 "WHERE machine_id = ? AND undone_at IS NULL"));
        q.addBindValue(m_machine->getDatabaseId());
        if (!q.exec() || !q.next()) return qMakePair(-1, qint64(-1));
        return qMakePair(q.value(0).toInt(), q.value(1).toLongLong());
    };

    p_profile->migrateLegacyClockDrift();
    QCOMPARE(activeRows(), qMakePair(1, kDriftSeconds * 1000LL));
    QCOMPARE(p_profile->cpap->clockDrift(), 0);

    // Start again without Profile::Save(), as after a crash or kill: the preference comes
    // back from the database, and the migration must not add a second row.
    QVERIFY(p_profile->loadExtendedDataFromDatabase());
    QCOMPARE(p_profile->cpap->clockDrift(), 0);
    p_profile->migrateLegacyClockDrift();
    QCOMPARE(activeRows(), qMakePair(1, kDriftSeconds * 1000LL));
}

void ClockDriftMigrationTests::cleanupTestCase()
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
