/* Backup / Restore Unit Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "sharepackagetests.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>

#include "SleepLib/appsettings.h"
#include "SleepLib/common.h"
#include "SleepLib/machine_common.h"
#include "SleepLib/preferences.h"
#include "SleepLib/profiles.h"
#include "SleepLib/schema.h"
#include "database/database_manager.h"
#include "database/profile_repository.h"
#include "database/backup/profile_backup.h"
#include "zip.h"

namespace {

const QString kProfileName = QStringLiteral("Alice Smith");
const QString kSerial      = QStringLiteral("SN-ALICE-123");
const QString kNote        = QStringLiteral("my private journal note");
const QString kCardPath    = QStringLiteral("/home/alice/sdcard");

bool exec(const QString& sql)
{
    QSqlQuery q(DatabaseManager::instance().database());
    if (!q.exec(sql)) {
        qWarning() << "SharePackageTests:" << sql << q.lastError().text();
        return false;
    }
    return true;
}

qint64 insertMachine(qint64 profileId, int machineId, int type, const QString& serial)
{
    QSqlQuery q(DatabaseManager::instance().database());
    q.prepare(QStringLiteral(
        "INSERT INTO machines (profile_id, machine_id, loader_name, machine_type, serial_number, properties) "
        "VALUES (?, ?, 'Test', ?, ?, ?)"));
    q.addBindValue(profileId);
    q.addBindValue(machineId);
    q.addBindValue(type);
    q.addBindValue(serial);
    q.addBindValue(QStringLiteral("{\"serial\":\"%1\"}").arg(serial));
    if (!q.exec()) return 0;
    return q.lastInsertId().toLongLong();
}

qint64 insertSession(qint64 machineDbId, int sessionId, qint64 startMs)
{
    QSqlQuery q(DatabaseManager::instance().database());
    q.prepare(QStringLiteral(
        "INSERT INTO sessions (session_id, machine_id, start_time, end_time, duration) VALUES (?, ?, ?, ?, 3600)"));
    q.addBindValue(sessionId);
    q.addBindValue(machineDbId);
    q.addBindValue(startMs);
    q.addBindValue(startMs + 3600000);
    if (!q.exec()) return 0;
    return q.lastInsertId().toLongLong();
}

// All text in an extracted package: manifest and SQL files.
QString packageText(const QString& packagePath, const QString& extractDir)
{
    UnzipFile zip;
    if (!zip.Open(packagePath) || !zip.ExtractAll(extractDir)) return QString();
    zip.Close();
    QString text;
    QDirIterator it(extractDir, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        QFile f(it.next());
        if (f.open(QIODevice::ReadOnly)) text += QString::fromUtf8(f.readAll());
    }
    return text;
}

} // namespace

void SharePackageTests::initTestCase()
{
    // QtSql needs an application object; other suites delete theirs in cleanupTestCase().
    if (QCoreApplication::instance() == nullptr) {
        static int argc = 1;
        static char appName[] = "test";
        static char *argv[] = { appName, nullptr };
        m_app = new QCoreApplication(argc, argv);
    }
    if (DatabaseManager::instance().isOpen()) {
        DatabaseManager::instance().close();
    }

    m_tempDir = new QTemporaryDir(QDir::tempPath() + QStringLiteral("/oscar-backuprestoretests-XXXXXX"));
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
    p_profile = Profiles::Create(kProfileName, &profileDir);
    QVERIFY(p_profile != nullptr);
    m_profileId = ProfileRepository().findByUsername(kProfileName).id;
    QVERIFY(m_profileId > 0);
    p_profile->setDatabaseId(m_profileId);

    // A CPAP with a session, and a journal with a private note.
    const qint64 cpap    = insertMachine(m_profileId, 1001, MT_CPAP, kSerial);
    const qint64 journal = insertMachine(m_profileId, 1002, MT_JOURNAL, QString());
    QVERIFY(cpap > 0 && journal > 0);
    const qint64 start = QDateTime(QDate(2026, 9, 1), QTime(23, 0)).toMSecsSinceEpoch();
    QVERIFY(insertSession(cpap, 1, start) > 0);
    const qint64 journalSession = insertSession(journal, 2, start);
    QVERIFY(journalSession > 0);
    QVERIFY(exec(QStringLiteral("INSERT INTO session_settings (session_id, profile_id, channel_id, value, json_value) "
                                "VALUES (%1, %2, 4096, 0, '%3')").arg(journalSession).arg(m_profileId).arg(kNote)));
    QVERIFY(exec(QStringLiteral("INSERT INTO profile_preferences (profile_id, category, key, value) "
                                "VALUES (%1, 'profile', 'LastCPAPPath', '%2')").arg(m_profileId).arg(kCardPath)));
    QVERIFY(exec(QStringLiteral("INSERT INTO profile_preferences (profile_id, category, key, value) "
                                "VALUES (%1, 'profile', 'SomeFolder', 'C:\\Users\\alice\\x')").arg(m_profileId)));
}

QString SharePackageTests::makePackage(bool privacy, const QString& subdir)
{
    const QString outDir = m_tempDir->path() + QLatin1Char('/') + subdir;
    QDir().mkpath(outDir);
    ProfileBackup backup(m_profileId);
    backup.setOutputPath(outDir);
    backup.setPrivacyMode(privacy);
    backup.setIncludeSDData(false);
    backup.setFilename(QStringLiteral("package.oscar"));
    if (!backup.createBackup()) {
        qWarning() << "SharePackageTests: backup failed:" << backup.getErrorMessage();
        return QString();
    }
    return backup.getBackupPath();
}

void SharePackageTests::testPrivacyPackageLeavesOutPersonalData()
{
    const QString normal = makePackage(false, QStringLiteral("normal"));
    QVERIFY(!normal.isEmpty());
    const QString normalText = packageText(normal, m_tempDir->path() + QStringLiteral("/normal-x"));
    // Sanity: an ordinary backup does carry them.
    QVERIFY(normalText.contains(kProfileName));
    QVERIFY(normalText.contains(kSerial));
    QVERIFY(normalText.contains(kNote));

    const QString shared = makePackage(true, QStringLiteral("private"));
    QVERIFY(!shared.isEmpty());
    const QString text = packageText(shared, m_tempDir->path() + QStringLiteral("/private-x"));
    QVERIFY(!text.isEmpty());
    QVERIFY2(!text.contains(kProfileName), "profile name leaked");
    QVERIFY2(!text.contains(kSerial), "serial number leaked");
    QVERIFY2(!text.contains(kNote), "journal note leaked");
    QVERIFY2(!text.contains(kCardPath), "folder path leaked");
    QVERIFY2(!text.contains(QStringLiteral("alice")), "folder path with the account name leaked");
    QVERIFY(text.contains(QStringLiteral("p%1").arg(m_profileId)));
}

void SharePackageTests::cleanupTestCase()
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
