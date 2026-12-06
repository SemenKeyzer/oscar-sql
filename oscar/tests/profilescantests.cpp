/* Profile Scan Unit Tests
 *
 * Tests Profiles::Scan(): the profile list comes from the database only, so a folder left
 * under Profiles without a database row is not loaded as a profile (#448).
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "profilescantests.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include "SleepLib/appsettings.h"
#include "SleepLib/common.h"
#include "SleepLib/preferences.h"
#include "SleepLib/profiles.h"
#include "SleepLib/schema.h"
#include "database/database_manager.h"
#include "database/profile_repository.h"

void ProfileScanTests::initTestCase()
{
    // note: need dummy app for QtSql even though headless (each suite owns its own)
    static int argc = 1;
    static char appName[] = "test";
    static char *argv[] = { appName, nullptr };
    m_app = new QCoreApplication(argc, argv);

    if (DatabaseManager::instance().isOpen()) {
        DatabaseManager::instance().close();
    }

    m_tempDir = new QTemporaryDir(QDir::tempPath() + QStringLiteral("/oscar-profilescantests-XXXXXX"));
    QVERIFY(m_tempDir->isValid());

    m_previousAppData = GetAppData();
    SetAppData(m_tempDir->path());

    p_profile = nullptr;
    p_pref = new Preferences(QStringLiteral("Preferences"));
    p_pref->Open();
    AppSetting = new AppWideSetting(p_pref);
    QVERIFY(DatabaseManager::instance().initialize(m_tempDir->path() + QStringLiteral("/oscar.db")));

    schema::init();
}

void ProfileScanTests::testLeftoverFolderNotLoadedFromEmptyDatabase()
{
    // What a failed "Delete profile" of the last profile leaves behind: the database row is
    // gone, but the folder could not be removed. It must not come back as a profile.
    const QString leftover = m_tempDir->path() + QStringLiteral("/Profiles/Leftover");
    QVERIFY(QDir().mkpath(leftover));
    QFile marker(leftover + QStringLiteral("/machines.xml"));
    QVERIFY(marker.open(QIODevice::WriteOnly));
    marker.write("<machines/>");
    marker.close();

    QVERIFY(ProfileRepository().findAll().isEmpty());

    Profiles::Scan();

    QVERIFY(Profiles::profiles.isEmpty());
    QVERIFY(Profiles::Get(QStringLiteral("Leftover")) == nullptr);
}

void ProfileScanTests::cleanupTestCase()
{
    for (Profile *prof : std::as_const(Profiles::profiles)) {
        delete prof;
    }
    Profiles::profiles.clear();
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
