/* Profile Load Unit Tests
 *
 * Tests Profiles::Load(): loading one profile by name, including a profile that is in the
 * database but whose data folder is missing (GitLab #495).
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "profileloadtests.h"

#include <QDir>
#include <QTemporaryDir>

#include "SleepLib/appsettings.h"
#include "SleepLib/common.h"
#include "SleepLib/preferences.h"
#include "SleepLib/profiles.h"
#include "SleepLib/schema.h"
#include "database/database_manager.h"
#include "database/profile_repository.h"

void ProfileLoadTests::initTestCase()
{
    // note: need dummy app for QtSql even though headless (each suite owns its own)
    static int argc = 1;
    static char appName[] = "test";
    static char *argv[] = { appName, nullptr };
    m_app = new QCoreApplication(argc, argv);

    if (DatabaseManager::instance().isOpen()) {
        DatabaseManager::instance().close();
    }

    m_tempDir = new QTemporaryDir(QDir::tempPath() + QStringLiteral("/oscar-profileloadtests-XXXXXX"));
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

    // Profiles::Load() works in "{home}/Profiles": make sure that is the temporary folder
    // before any test creates or removes anything.
    QCOMPARE(QDir::cleanPath(p_pref->Get("{home}/Profiles/")), QDir::cleanPath(profilesDir()));
}

QString ProfileLoadTests::profilesDir() const
{
    return m_tempDir->path() + QStringLiteral("/Profiles");
}

QString ProfileLoadTests::folderOf(const QString &name) const
{
    return profilesDir() + QStringLiteral("/") + name;
}

Profile *ProfileLoadTests::createProfile(const QString &name)
{
    const QString dir = folderOf(name);
    return Profiles::Create(name, &dir);
}

void ProfileLoadTests::unload(const QString &name)
{
    delete Profiles::profiles.take(name);
    p_profile = nullptr;    // Profiles::Create() leaves the new profile as the current one
}

void ProfileLoadTests::unloadAll()
{
    const QStringList names = Profiles::profiles.keys();
    for (const QString &name : names) {
        unload(name);
    }
}

QString ProfileLoadTests::statusOf(const QString &name) const
{
    return ProfileRepository().findByUsername(name).status;
}

void ProfileLoadTests::testMissingFolderIsReported()
{
    const QString name = QStringLiteral("NoFolder");
    QVERIFY(createProfile(name) != nullptr);
    unload(name);
    QVERIFY(QDir(folderOf(name)).removeRecursively());

    QCOMPARE(Profiles::Load(name), Profiles::LoadFolderMissing);

    QVERIFY(Profiles::Get(name) == nullptr);
    QCOMPARE(statusOf(name), QStringLiteral("missing"));
    QVERIFY(!QDir(folderOf(name)).exists());    // asking is the caller's job
}

void ProfileLoadTests::testCreateFolderOnRequest()
{
    const QString name = QStringLiteral("CreateMe");
    QVERIFY(createProfile(name) != nullptr);
    const qint64 id = ProfileRepository().findByUsername(name).id;
    QVERIFY(id > 0);

    // Only oscar.db was copied: there is no Profiles directory at all
    unloadAll();
    QVERIFY(QDir(profilesDir()).removeRecursively());
    QCOMPARE(Profiles::Load(name), Profiles::LoadFolderMissing);

    QCOMPARE(Profiles::Load(name, true), Profiles::LoadOk);

    QVERIFY(QDir(folderOf(name)).exists());
    QCOMPARE(statusOf(name), QStringLiteral("active"));
    Profile *profile = Profiles::Get(name);
    QVERIFY(profile != nullptr);
    QCOMPARE(profile->user->userName(), name);
    QCOMPARE(QDir::cleanPath(profile->path()), QDir::cleanPath(folderOf(name)));
    QCOMPARE(ProfileRepository().findByUsername(name).id, id);
}

void ProfileLoadTests::testFolderCopiedInIsFound()
{
    const QString name = QStringLiteral("CopiedIn");
    QVERIFY(createProfile(name) != nullptr);
    unload(name);
    QVERIFY(QDir(folderOf(name)).removeRecursively());
    QCOMPARE(Profiles::Load(name), Profiles::LoadFolderMissing);
    QCOMPARE(statusOf(name), QStringLiteral("missing"));

    // The user copies the old folder into place while OSCAR is running
    QVERIFY(QDir().mkpath(folderOf(name)));

    QCOMPARE(Profiles::Load(name), Profiles::LoadOk);
    QVERIFY(Profiles::Get(name) != nullptr);
    QCOMPARE(statusOf(name), QStringLiteral("active"));
}

void ProfileLoadTests::testAlreadyLoadedIsUntouched()
{
    const QString name = QStringLiteral("Loaded");
    Profile *profile = createProfile(name);
    QVERIFY(profile != nullptr);

    QCOMPARE(Profiles::Load(name), Profiles::LoadOk);
    QCOMPARE(Profiles::Get(name), profile);

    // Even without its folder a loaded profile stays as it is
    QVERIFY(QDir(folderOf(name)).removeRecursively());
    QCOMPARE(Profiles::Load(name), Profiles::LoadOk);
    QCOMPARE(Profiles::Get(name), profile);
    QCOMPARE(statusOf(name), QStringLiteral("active"));
}

void ProfileLoadTests::testUnknownName()
{
    const QString name = QStringLiteral("NoSuchProfile");

    QCOMPARE(Profiles::Load(name), Profiles::LoadNotInDatabase);
    QCOMPARE(Profiles::Load(name, true), Profiles::LoadNotInDatabase);

    QVERIFY(Profiles::folderOf(name).isEmpty());
    QVERIFY(!QDir(folderOf(name)).exists());
    QVERIFY(Profiles::Get(name) == nullptr);
}

void ProfileLoadTests::testScanStillLoadsAndMarks()
{
    const QString kept = QStringLiteral("ScanKept");
    const QString gone = QStringLiteral("ScanGone");
    QVERIFY(createProfile(kept) != nullptr);
    QVERIFY(createProfile(gone) != nullptr);
    QCOMPARE(QDir::cleanPath(Profiles::folderOf(kept)), QDir::cleanPath(folderOf(kept)));

    unloadAll();
    QVERIFY(QDir(folderOf(gone)).removeRecursively());

    Profiles::Scan();

    QVERIFY(Profiles::Get(kept) != nullptr);
    QCOMPARE(statusOf(kept), QStringLiteral("active"));
    QVERIFY(Profiles::Get(gone) == nullptr);
    QCOMPARE(statusOf(gone), QStringLiteral("missing"));
    QVERIFY(!QDir(folderOf(gone)).exists());
}

void ProfileLoadTests::testNamelessRowIsRefused()
{
    // A row without a name (left by a cancelled import) resolves to the Profiles directory
    // itself. With that directory gone it must not be offered as "the profile's folder".
    unloadAll();
    QVERIFY(QDir(profilesDir()).removeRecursively());

    ProfileData row;
    row.username = QString("");
    row.dataFolder = QStringLiteral("%PROFDIR%/");
    QVERIFY(ProfileRepository().create(row) > 0);

    QCOMPARE(Profiles::Load(QString("")), Profiles::LoadBadFolder);
    QCOMPARE(Profiles::Load(QString(""), true), Profiles::LoadBadFolder);

    QVERIFY(!QDir(profilesDir()).exists());
    QVERIFY(!Profiles::profiles.contains(QString("")));
}

void ProfileLoadTests::cleanupTestCase()
{
    schema::resetChannelsToDefaults();

    const QList<Profile *> open = Profiles::profiles.values();
    Profiles::profiles.clear();
    for (Profile *prof : open) {
        delete prof;
    }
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
