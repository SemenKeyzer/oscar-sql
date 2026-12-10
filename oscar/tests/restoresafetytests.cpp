/* Restore Safety Unit Tests
 *
 * Restores packages made by ProfileBackup, some of them altered the way a damaged or crafted
 * package could be: profile names that are not a single portable folder name are refused, the
 * profile's data folder is rebuilt locally, every row goes to the restored profile and to the
 * file's own table, an unreadable line refuses the package, and missing SD card data is
 * reported. One test restores a package made by a released OSCAR build, named by the
 * OSCAR_RESTORE_PACKAGE environment variable, and is skipped when it is unset (such packages
 * hold someone's health data and are not committed). Based on merge request !144.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "restoresafetytests.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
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
#include "database/backup/profile_restore.h"
#include "zip.h"

namespace {

const QString kProfileName = QStringLiteral("Alice Smith");
const QString kOtherName   = QStringLiteral("Other");

bool exec(const QString &sql)
{
    QSqlQuery q(DatabaseManager::instance().database());
    if (!q.exec(sql)) {
        qWarning() << "RestoreSafetyTests:" << sql << q.lastError().text();
        return false;
    }
    return true;
}

//! The single number \a sql returns, or -1.
qint64 scalar(const QString &sql)
{
    QSqlQuery q(DatabaseManager::instance().database());
    return (q.exec(sql) && q.next()) ? q.value(0).toLongLong() : -1;
}

qint64 insertMachine(qint64 profileId, int machineId, int type, const QString &serial)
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

QString readText(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

void writeText(const QString &path, const QString &text)
{
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write(text.toUtf8());
}

} // namespace

void RestoreSafetyTests::initTestCase()
{
    // QtSql needs an application object (each suite owns its own).
    static int argc = 1;
    static char appName[] = "test";
    static char *argv[] = { appName, nullptr };
    m_app = new QCoreApplication(argc, argv);

    if (DatabaseManager::instance().isOpen()) {
        DatabaseManager::instance().close();
    }

    m_tempDir = new QTemporaryDir(QDir::tempPath() + QStringLiteral("/oscar-restoresafetytests-XXXXXX"));
    QVERIFY(m_tempDir->isValid());
    m_previousAppData = GetAppData();
    SetAppData(m_tempDir->path());

    p_profile = nullptr;
    p_pref = new Preferences(QStringLiteral("Preferences"));
    p_pref->Open();
    AppSetting = new AppWideSetting(p_pref);
    QVERIFY(DatabaseManager::instance().initialize(m_tempDir->path() + QStringLiteral("/oscar.db")));
    if (CPAP_Obstructive == 0) {
        schema::init();
    }
    Profiles::Scan();

    const QString profileDir = m_tempDir->path() + QStringLiteral("/Profiles/") + kProfileName;
    p_profile = Profiles::Create(kProfileName, &profileDir);
    QVERIFY(p_profile != nullptr);
    m_profileId = ProfileRepository().findByUsername(kProfileName).id;
    QVERIFY(m_profileId > 0);
    p_profile->setDatabaseId(m_profileId);

    // A second profile, which no restore may touch.
    QVERIFY(exec(QStringLiteral("INSERT INTO profiles (username, data_folder) VALUES ('%1', '%PROFDIR%/%1')").arg(kOtherName)));
    m_otherProfileId = ProfileRepository().findByUsername(kOtherName).id;
    QVERIFY(m_otherProfileId > 0);

    // A CPAP and a journal with a session each, and two preferences.
    const qint64 cpap    = insertMachine(m_profileId, 1001, MT_CPAP, QStringLiteral("SN-TEST-1"));
    const qint64 journal = insertMachine(m_profileId, 1002, MT_JOURNAL, QString());
    QVERIFY(cpap > 0 && journal > 0);
    const qint64 start = QDateTime(QDate(2026, 9, 1), QTime(23, 0)).toMSecsSinceEpoch();
    QVERIFY(insertSession(cpap, 1, start) > 0);
    QVERIFY(insertSession(journal, 2, start) > 0);
    QVERIFY(exec(QStringLiteral("INSERT INTO profile_preferences (profile_id, category, key, value) "
                                "VALUES (%1, 'profile', 'TestKey', 'test value')").arg(m_profileId)));
}

void RestoreSafetyTests::testProfileNameProblem_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<bool>("ok");
    QTest::newRow("plain")        << QStringLiteral("Alice") << true;
    QTest::newRow("space")        << QStringLiteral("Alice Smith") << true;
    QTest::newRow("shared")       << QStringLiteral("Bob (Shared)") << true;
    QTest::newRow("apostrophe")   << QStringLiteral("O'Brien, J & K") << true;
    QTest::newRow("unicode")      << QStringLiteral("Семён") << true;
    QTest::newRow("empty")        << QString() << false;
    QTest::newRow("blank")        << QStringLiteral("   ") << false;
    QTest::newRow("dot")          << QStringLiteral(".") << false;
    QTest::newRow("dotdot")       << QStringLiteral("..") << false;
    QTest::newRow("traversal")    << QStringLiteral("../../x") << false;
    QTest::newRow("slash")        << QStringLiteral("a/b") << false;
    QTest::newRow("backslash")    << QStringLiteral("a\\b") << false;
    QTest::newRow("drive")        << QStringLiteral("C:x") << false;
    QTest::newRow("quote")        << QStringLiteral("a\"b") << false;
    QTest::newRow("trailing dot") << QStringLiteral("name.") << false;
    QTest::newRow("leading space")<< QStringLiteral(" name") << false;
    QTest::newRow("control")      << QStringLiteral("a\nb") << false;
    QTest::newRow("reserved")     << QStringLiteral("con") << false;
    QTest::newRow("reserved ext") << QStringLiteral("LPT1.txt") << false;
    QTest::newRow("not reserved") << QStringLiteral("Console") << true;
}

void RestoreSafetyTests::testProfileNameProblem()
{
    QFETCH(QString, name);
    QFETCH(bool, ok);
    QCOMPARE(Profiles::nameProblem(name).isEmpty(), ok);
}

QString RestoreSafetyTests::makePackage(const QString &subdir)
{
    const QString outDir = m_tempDir->path() + QLatin1Char('/') + subdir;
    QDir().mkpath(outDir);
    ProfileBackup backup(m_profileId);
    backup.setOutputPath(outDir);
    backup.setIncludeSDData(false);
    backup.setFilename(QStringLiteral("package.oscar"));
    if (!backup.createBackup()) {
        qWarning() << "RestoreSafetyTests: backup failed:" << backup.getErrorMessage();
        return QString();
    }
    return backup.getBackupPath();
}

QString RestoreSafetyTests::alteredPackage(const QString &package, const QString &subdir,
                                           const std::function<void(const QString &dir)> &edit)
{
    const QString dir = m_tempDir->path() + QLatin1Char('/') + subdir + QStringLiteral("-files");
    QDir(dir).removeRecursively();
    QDir().mkpath(dir);
    UnzipFile unzip;
    if (!unzip.Open(package) || !unzip.ExtractAll(dir)) {
        return QString();
    }
    unzip.Close();

    edit(dir);

    // A crafted package leaves the checksum out (the restore checks it only if present).
    const QString manifestPath = dir + QStringLiteral("/manifest.json");
    QJsonObject manifest = QJsonDocument::fromJson(readText(manifestPath).toUtf8()).object();
    QJsonObject checksums = manifest.value(QStringLiteral("checksums")).toObject();
    checksums.remove(QStringLiteral("database_export"));
    manifest.insert(QStringLiteral("checksums"), checksums);
    writeText(manifestPath, QString::fromUtf8(QJsonDocument(manifest).toJson()));

    const QString out = m_tempDir->path() + QLatin1Char('/') + subdir + QStringLiteral(".oscar");
    QFile::remove(out);
    ZipFile zip;
    if (!zip.Open(out) || !zip.AddFile(manifestPath, QStringLiteral("manifest.json"))
            || !zip.AddDirectory(dir + QStringLiteral("/database"), QStringLiteral("database"))) {
        return QString();
    }
    if (QDir(dir + QStringLiteral("/sddata")).exists()
            && !zip.AddDirectory(dir + QStringLiteral("/sddata"), QStringLiteral("sddata"))) {
        return QString();
    }
    zip.Close();
    return out;
}

bool RestoreSafetyTests::restoreAs(const QString &package, const QString &name, QString *error,
                                   QString *warning, qint64 *profileId)
{
    ProfileRestore restore(package);
    bool ok = restore.validatePackage() && restore.checkCompatibility();
    if (ok) {
        restore.setNewUsername(name);
        restore.setConflictResolution(ConflictResolution::Rename);
        ok = restore.restoreProfile();
    }
    if (error) *error = restore.getErrorMessage();
    if (warning) *warning = restore.getWarningMessage();
    if (profileId) *profileId = restore.getRestoredProfileId();
    return ok;
}

void RestoreSafetyTests::testRestoreRejectsUnsafeProfileName()
{
    const QString package = makePackage(QStringLiteral("unsafe"));
    QVERIFY(!package.isEmpty());

    QString error;
    QVERIFY(!restoreAs(package, QStringLiteral("../evil"), &error));
    QVERIFY2(error.contains(QStringLiteral("../evil")), qPrintable(error));

    QVERIFY(!QDir(m_tempDir->path() + QStringLiteral("/evil")).exists());
    QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM profiles WHERE username = '../evil'")), qint64(0));
}

void RestoreSafetyTests::testRestoreRebuildsDataFolder()
{
    // The package names a data folder outside the profile's own.
    const QString package = alteredPackage(makePackage(QStringLiteral("folder")), QStringLiteral("folder"),
                                           [](const QString &dir) {
        const QString path = dir + QStringLiteral("/database/profiles.sql");
        QString text = readText(path);
        QVERIFY(text.contains(QStringLiteral("'%PROFDIR%/Alice Smith'")));
        text.replace(QStringLiteral("'%PROFDIR%/Alice Smith'"), QStringLiteral("'%PROFDIR%/../Elsewhere'"));
        writeText(path, text);
    });
    QVERIFY(!package.isEmpty());

    QString error;
    qint64 bobId = 0;
    QVERIFY2(restoreAs(package, QStringLiteral("Bob"), &error, nullptr, &bobId), qPrintable(error));
    QCOMPARE(ProfileRepository().findByUsername(QStringLiteral("Bob")).dataFolder, QStringLiteral("%PROFDIR%/Bob"));

    // The restored rows belong to the new profile only; the original keeps its own.
    QVERIFY(bobId > 0 && bobId != m_profileId);
    const QString machines = QStringLiteral("SELECT COUNT(*) FROM machines WHERE profile_id = %1");
    QVERIFY(scalar(machines.arg(m_profileId)) >= 2);
    QCOMPARE(scalar(machines.arg(bobId)), scalar(machines.arg(m_profileId)));
}

void RestoreSafetyTests::testRestoreRefusesOtherTable()
{
    // user_info.sql carries a doctor_info row for another profile (the columns are ones both
    // tables have, so the restore's column filter keeps them).
    const QString line = QStringLiteral("INSERT INTO doctor_info (profile_id, phone, email, address) "
                                        "VALUES (%1, '1', 'injected', 'x');").arg(m_otherProfileId);
    const QString package = alteredPackage(makePackage(QStringLiteral("table")), QStringLiteral("table"),
                                           [&line](const QString &dir) {
        const QString path = dir + QStringLiteral("/database/user_info.sql");
        writeText(path, readText(path) + line + QLatin1Char('\n'));
    });
    QVERIFY(!package.isEmpty());

    QString error;
    QVERIFY(!restoreAs(package, QStringLiteral("Carol"), &error));
    QVERIFY2(error.contains(QStringLiteral("doctor_info")), qPrintable(error));
    QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM doctor_info WHERE email = 'injected'")), qint64(0));
    QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM profiles WHERE username = 'Carol'")), qint64(0));
}

void RestoreSafetyTests::testRestoreForcesProfileId()
{
    // profile_preferences.sql names another profile instead of the placeholder.
    const QString package = alteredPackage(makePackage(QStringLiteral("owner")), QStringLiteral("owner"),
                                           [this](const QString &dir) {
        const QString path = dir + QStringLiteral("/database/profile_preferences.sql");
        QString text = readText(path);
        QVERIFY(text.contains(QStringLiteral("@PROFILE_ID@")));
        text.replace(QStringLiteral("@PROFILE_ID@"), QString::number(m_otherProfileId));
        writeText(path, text);
    });
    QVERIFY(!package.isEmpty());

    const qint64 otherBefore = scalar(QStringLiteral("SELECT COUNT(*) FROM profile_preferences WHERE profile_id = %1")
                                          .arg(m_otherProfileId));
    QString error;
    qint64 daveId = 0;
    QVERIFY2(restoreAs(package, QStringLiteral("Dave"), &error, nullptr, &daveId), qPrintable(error));
    QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM profile_preferences WHERE profile_id = %1")
                        .arg(m_otherProfileId)), otherBefore);
    QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM profile_preferences WHERE profile_id = %1 AND key = 'TestKey'")
                        .arg(daveId)), qint64(1));
}

void RestoreSafetyTests::testRestoreRefusesUnreadableLine()
{
    const QString package = alteredPackage(makePackage(QStringLiteral("damaged")), QStringLiteral("damaged"),
                                           [](const QString &dir) {
        const QString path = dir + QStringLiteral("/database/machines.sql");
        writeText(path, readText(path) + QStringLiteral("INSERT INTO machines (profile_id, machine_id VALUES\n"));
    });
    QVERIFY(!package.isEmpty());

    QString error;
    QVERIFY(!restoreAs(package, QStringLiteral("Erin"), &error));
    QVERIFY2(error.contains(QStringLiteral("machines")), qPrintable(error));
    QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM profiles WHERE username = 'Erin'")), qint64(0));
}

void RestoreSafetyTests::testMissingSDDataReported()
{
    // The manifest says the package holds SD card data, but it has none.
    const QString package = alteredPackage(makePackage(QStringLiteral("nosd")), QStringLiteral("nosd"),
                                           [](const QString &dir) {
        const QString path = dir + QStringLiteral("/manifest.json");
        QJsonObject manifest = QJsonDocument::fromJson(readText(path).toUtf8()).object();
        QJsonObject options = manifest.value(QStringLiteral("export_options")).toObject();
        options.insert(QStringLiteral("includes_sd_data"), true);
        manifest.insert(QStringLiteral("export_options"), options);
        writeText(path, QString::fromUtf8(QJsonDocument(manifest).toJson()));
    });
    QVERIFY(!package.isEmpty());

    QString error;
    QString warning;
    QVERIFY2(restoreAs(package, QStringLiteral("Frank"), &error, &warning), qPrintable(error));
    QVERIFY(!warning.isEmpty());
}

void RestoreSafetyTests::testRestoreReleasedPackage()
{
    const QString package = qEnvironmentVariable("OSCAR_RESTORE_PACKAGE");
    if (package.isEmpty()) {
        QSKIP("OSCAR_RESTORE_PACKAGE is not set");
    }

    // Rows per table as the package holds them.
    UnzipFile unzip;
    const QString dir = m_tempDir->path() + QStringLiteral("/released-files");
    QVERIFY(unzip.Open(package) && unzip.ExtractAll(dir));
    unzip.Close();
    auto inserts = [&dir](const QString &table) {
        static const QRegularExpression insert(QStringLiteral("^INSERT INTO "), QRegularExpression::MultilineOption);
        return qint64(readText(dir + QStringLiteral("/database/") + table + QStringLiteral(".sql")).count(insert));
    };

    QString error;
    qint64 id = 0;
    QVERIFY2(restoreAs(package, QStringLiteral("Released Package"), &error, nullptr, &id), qPrintable(error));
    QVERIFY(id > 0);

    const QString machines = QStringLiteral("SELECT id FROM machines WHERE profile_id = %1").arg(id);
    const QString sessions = QStringLiteral("SELECT id FROM sessions WHERE machine_id IN (%1)").arg(machines);
    QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM (%1)").arg(machines)), inserts(QStringLiteral("machines")));
    QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM (%1)").arg(sessions)), inserts(QStringLiteral("sessions")));
    QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM event_lists WHERE session_id IN (%1)").arg(sessions)),
             inserts(QStringLiteral("event_lists")));
    QCOMPARE(scalar(QStringLiteral("SELECT COUNT(*) FROM profile_preferences WHERE profile_id = %1").arg(id)),
             inserts(QStringLiteral("profile_preferences")));
    QCOMPARE(ProfileRepository().findByUsername(QStringLiteral("Released Package")).dataFolder,
             QStringLiteral("%PROFDIR%/Released Package"));
    if (inserts(QStringLiteral("channels")) > 0) {
        // Old per-profile channel copies are parked for conversion, not dropped.
        QVERIFY(scalar(QStringLiteral("SELECT COUNT(*) FROM channels_legacy WHERE profile_id = %1").arg(id)) > 0);
    }
}

void RestoreSafetyTests::cleanupTestCase()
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
