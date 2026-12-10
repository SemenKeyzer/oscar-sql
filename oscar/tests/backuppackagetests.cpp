/* Backup Package Unit Tests
 *
 * Tests that a profile backup is written to a temporary ".part" file beside the
 * destination and renamed only when complete, and that Cancel takes effect while the
 * package is being written.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "backuppackagetests.h"

#include <QDir>
#include <QFile>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>

#include "SleepLib/appsettings.h"
#include "SleepLib/common.h"
#include "SleepLib/preferences.h"
#include "SleepLib/profiles.h"
#include "SleepLib/schema.h"
#include "database/backup/profile_backup.h"
#include "database/backup/profile_restore.h"
#include "database/database_manager.h"
#include "database/profile_repository.h"
#include "zip.h"

namespace {

const QString kProfileName = QStringLiteral("BackupPackageUnitTest");
const QByteArray kOldContent("an older backup of the same name");

QByteArray readFile(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

bool writeFile(const QString &path, const QByteArray &bytes)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
}

} // namespace

void BackupPackageTests::initTestCase()
{
    // note: need dummy app for QtSql even though headless (each suite owns its own)
    static int argc = 1;
    static char appName[] = "test";
    static char *argv[] = { appName, nullptr };
    m_app = new QCoreApplication(argc, argv);

    if (DatabaseManager::instance().isOpen()) {
        DatabaseManager::instance().close();
    }

    m_tempDir = new QTemporaryDir(QDir::tempPath() + QStringLiteral("/oscar-backuppackagetests-XXXXXX"));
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

    const QString profileDir = p_pref->Get(QStringLiteral("{home}/Profiles")) + QLatin1Char('/') + kProfileName;
    p_profile = Profiles::Get(kProfileName);
    if (p_profile == nullptr) {
        p_profile = Profiles::Create(kProfileName, &profileDir);
    }
    QVERIFY(p_profile != nullptr);

    m_profileId = ProfileRepository().findByUsername(kProfileName).id;
    QVERIFY(m_profileId > 0);

    // Some SD card data, so that an "Everything" backup has files to package.
    QVERIFY(QDir().mkpath(profileDir + QStringLiteral("/Backup")));
    QVERIFY(writeFile(profileDir + QStringLiteral("/Backup/card.bin"), QByteArray(256 * 1024, 'x')));
}

bool BackupPackageTests::runBackup(const QString &name, int cancelAt, bool sdData, QString *error)
{
    ProfileBackup backup(m_profileId);
    backup.setOutputPath(m_tempDir->path());
    backup.setFilename(name);
    backup.setIncludeSDData(sdData);
    if (cancelAt >= 0) {
        connect(&backup, &ProfileBackup::progressChanged, &backup,
                [&backup, cancelAt](int percent, const QString &) {
                    if (percent == cancelAt)
                        backup.requestCancel();
                });
    }
    const bool ok = backup.createBackup();
    *error = backup.getErrorMessage();
    return ok;
}

void BackupPackageTests::testFinishedBackupReplacesExistingFile()
{
    const QString path = m_tempDir->filePath(QStringLiteral("finished.oscar"));
    QVERIFY(writeFile(path, kOldContent));

    QString error;
    QVERIFY2(runBackup(QStringLiteral("finished.oscar"), -1, false, &error), qPrintable(error));

    QVERIFY(readFile(path) != kOldContent);
    UnzipFile unzip;
    QVERIFY(unzip.Open(path));
    unzip.Close();
    QVERIFY(!QFile::exists(path + QStringLiteral(".part")));
}

void BackupPackageTests::testCancelBeforePackagingKeepsExistingFile()
{
    const QString path = m_tempDir->filePath(QStringLiteral("cancel90.oscar"));
    QVERIFY(writeFile(path, kOldContent));

    QString error;
    QVERIFY(!runBackup(QStringLiteral("cancel90.oscar"), 90, false, &error));
    QCOMPARE(error, QStringLiteral("Operation cancelled."));
    QCOMPARE(readFile(path), kOldContent);
    QVERIFY(!QFile::exists(path + QStringLiteral(".part")));
}

void BackupPackageTests::testCancelWhilePackagingKeepsExistingFile()
{
    // 92 is reported when the SD card data starts to be added, after the database.
    const QString path = m_tempDir->filePath(QStringLiteral("cancel92.oscar"));
    QVERIFY(writeFile(path, kOldContent));

    QString error;
    QVERIFY(!runBackup(QStringLiteral("cancel92.oscar"), 92, true, &error));
    QCOMPARE(error, QStringLiteral("Operation cancelled."));
    QCOMPARE(readFile(path), kOldContent);
    QVERIFY(!QFile::exists(path + QStringLiteral(".part")));
}

void BackupPackageTests::testPrivacyBackupKeepsBackslashAndLineBreak()
{
    // What two lines in the profile's CPAP notes box are stored as, plus a backslash.
    const QString notes = QStringLiteral("first line\nsecond \\ line");
    QSqlQuery q(DatabaseManager::instance().database());
    q.prepare(QStringLiteral("INSERT OR REPLACE INTO profile_preferences (profile_id, category, key, value) "
                             "VALUES (?, 'profile', 'ZzTestNotes', ?)"));
    q.addBindValue(m_profileId);
    q.addBindValue(notes);
    QVERIFY2(q.exec(), qPrintable(q.lastError().text()));

    ProfileBackup backup(m_profileId);
    backup.setOutputPath(m_tempDir->path());
    backup.setFilename(QStringLiteral("privacy.oscar"));
    backup.setPrivacyMode(true);
    QVERIFY2(backup.createBackup(), qPrintable(backup.getErrorMessage()));

    ProfileRestore restore(backup.getBackupPath());
    restore.setNewUsername(QStringLiteral("BackupPackageRestored"));
    QVERIFY2(restore.validatePackage(), qPrintable(restore.getErrorMessage()));
    QVERIFY2(restore.checkCompatibility(), qPrintable(restore.getErrorMessage()));
    QVERIFY2(restore.restoreProfile(), qPrintable(restore.getErrorMessage()));

    q.prepare(QStringLiteral("SELECT value FROM profile_preferences WHERE profile_id = ? AND key = 'ZzTestNotes'"));
    q.addBindValue(restore.getRestoredProfileId());
    QVERIFY2(q.exec() && q.next(), qPrintable(q.lastError().text()));
    QCOMPARE(q.value(0).toString(), notes);
}

void BackupPackageTests::cleanupTestCase()
{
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
