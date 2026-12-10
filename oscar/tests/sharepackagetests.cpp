/* Share Package Unit Tests
 *
 * Tests what a privacy backup and a share package leave out or replace: folder paths, the
 * profile name, device serial numbers and the journal; that a share restores; and the Share
 * dialog's two tick boxes and its warning. Based on the test in merge request !142.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "sharepackagetests.h"

#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>

#include "SleepLib/appsettings.h"
#include "SleepLib/common.h"
#include "SleepLib/machine_common.h"
#include "SleepLib/preferences.h"
#include "SleepLib/profiles.h"
#include "SleepLib/schema.h"
#include "database/backup/profile_backup.h"
#include "database/backup/profile_restore.h"
#include "database/database_manager.h"
#include "database/profile_repository.h"
#include "sharedialog.h"
#include "ui_sharedialog.h"
#include "zip.h"

namespace {

const QString kProfileName = QStringLiteral("Alice Smith");
const QString kSerial      = QStringLiteral("SN-ALICE-123");
const QString kShortSerial = QStringLiteral("POD2");   // also part of that device's model name
const QString kNote        = QStringLiteral("my private journal note");
const QString kCardPath    = QStringLiteral("/home/alice/sdcard");
const QString kWinPath     = QStringLiteral("C:\\Users\\alice\\x");
const QString kNotes       = QStringLiteral("first line\nsecond \\ line");

// Runs \a sql with \a values bound in order; the new row's id, 0 on failure.
qint64 insert(const QString &sql, const QVariantList &values)
{
    QSqlQuery q(DatabaseManager::instance().database());
    q.prepare(sql);
    for (const QVariant &v : values)
        q.addBindValue(v);
    if (!q.exec()) {
        qWarning() << "SharePackageTests:" << sql << q.lastError().text();
        return 0;
    }
    return q.lastInsertId().toLongLong();
}

qint64 insertMachine(qint64 profileId, int machineId, int type, const QString &serial,
                     const QString &properties)
{
    return insert(QStringLiteral("INSERT INTO machines (profile_id, machine_id, loader_name, machine_type, "
                                 "serial_number, properties) VALUES (?, ?, 'Test', ?, ?, ?)"),
                  { profileId, machineId, type, serial, properties });
}

qint64 insertSession(qint64 machineDbId, int sessionId, qint64 startMs)
{
    return insert(QStringLiteral("INSERT INTO sessions (session_id, machine_id, start_time, end_time, duration) "
                                 "VALUES (?, ?, ?, ?, 3600)"),
                  { sessionId, machineDbId, startMs, startMs + 3600000 });
}

bool setPreference(qint64 profileId, const QString &category, const QString &key, const QString &value)
{
    return insert(QStringLiteral("INSERT OR REPLACE INTO profile_preferences (profile_id, category, key, value) "
                                 "VALUES (?, ?, ?, ?)"),
                  { profileId, category, key, value }) > 0;
}

QString fileText(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

// All text of an extracted package: the manifest and the SQL files.
QString allText(const QString &dir)
{
    QString text;
    QDirIterator it(dir, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext())
        text += fileText(it.next());
    return text;
}

QString table(const QString &dir, const QString &name)
{
    return fileText(dir + QStringLiteral("/database/") + name + QStringLiteral(".sql"));
}

QJsonObject manifest(const QString &dir)
{
    return QJsonDocument::fromJson(fileText(dir + QStringLiteral("/manifest.json")).toUtf8()).object();
}

// The stand-in serial numbers in \a text.
QSet<QString> standIns(const QString &text)
{
    QSet<QString> found;
    auto it = QRegularExpression(QStringLiteral("anon-[0-9a-f]{8}")).globalMatch(text);
    while (it.hasNext())
        found.insert(it.next().captured(0));
    return found;
}

// The number of rows of "SELECT ... FROM" + fromWhere; -1 on failure.
int count(const QString &fromWhere)
{
    QSqlQuery q(DatabaseManager::instance().database());
    return q.exec(QStringLiteral("SELECT COUNT(*) FROM ") + fromWhere) && q.next() ? q.value(0).toInt() : -1;
}

SharePackageTests::Options share(bool replaceSerials, bool excludeJournal)
{
    SharePackageTests::Options o;
    o.privacy = true;
    o.neutralName = true;
    o.replaceSerials = replaceSerials;
    o.excludeJournal = excludeJournal;
    return o;
}

} // namespace

void SharePackageTests::initTestCase()
{
    // QtSql and the dialog form need an application (each suite owns its own)
    static int argc = 1;
    static char appName[] = "test";
    static char *argv[] = { appName, nullptr };
    m_app = new QApplication(argc, argv);

    if (DatabaseManager::instance().isOpen()) {
        DatabaseManager::instance().close();
    }

    m_tempDir = new QTemporaryDir(QDir::tempPath() + QStringLiteral("/oscar-sharepackagetests-XXXXXX"));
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
    p_profile = Profiles::Create(kProfileName, &profileDir);
    QVERIFY(p_profile != nullptr);
    m_profileId = ProfileRepository().findByUsername(kProfileName).id;
    QVERIFY(m_profileId > 0);

    // A CPAP and an oximeter with a session each, and a journal with a private note.
    const qint64 cpap = insertMachine(m_profileId, 1001, MT_CPAP, kSerial,
                                      QStringLiteral("{\"SRN\":\"%1\",\"capabilities\":7}").arg(kSerial));
    const qint64 oximeter = insertMachine(m_profileId, 1002, MT_OXIMETER, kShortSerial,
                                          QStringLiteral("{\"Model\":\"POD2 Pro\",\"Serial\":\"POD2\"}"));
    const qint64 journal = insertMachine(m_profileId, 1003, MT_JOURNAL, QStringLiteral("JRNL-77"), QString());
    QVERIFY(cpap > 0 && oximeter > 0 && journal > 0);
    const qint64 start = QDateTime(QDate(2026, 9, 1), QTime(23, 0)).toMSecsSinceEpoch();
    QVERIFY(insertSession(cpap, 1, start) > 0);
    QVERIFY(insertSession(oximeter, 2, start) > 0);
    const qint64 journalSession = insertSession(journal, 3, start);
    QVERIFY(journalSession > 0);
    QVERIFY(insert(QStringLiteral("INSERT INTO session_settings (session_id, profile_id, channel_id, value, "
                                  "json_value) VALUES (?, ?, 4096, 0, ?)"),
                   { journalSession, m_profileId, kNote }) > 0);

    // Creating the profile may have made devices of its own (a journal), so count them.
    m_machines = count(QStringLiteral("machines WHERE profile_id = %1").arg(m_profileId));
    m_journals = count(QStringLiteral("machines WHERE profile_id = %1 AND machine_type = %2")
                           .arg(m_profileId).arg(int(MT_JOURNAL)));
    m_serials = count(QStringLiteral("machines WHERE profile_id = %1 AND serial_number <> ''").arg(m_profileId));
    m_journalSerials = count(QStringLiteral("machines WHERE profile_id = %1 AND serial_number <> '' "
                                            "AND machine_type = %2").arg(m_profileId).arg(int(MT_JOURNAL)));
    QVERIFY(m_journals >= 1 && m_serials >= 3 && m_journalSerials >= 1);

    QVERIFY(setPreference(m_profileId, QStringLiteral("profile"), QStringLiteral("UserName"), kProfileName));
    QVERIFY(setPreference(m_profileId, QStringLiteral("profile"), QStringLiteral("LastCPAPPath"), kCardPath));
    QVERIFY(setPreference(m_profileId, QStringLiteral("profile"), QStringLiteral("SomeFolder"), kWinPath));
    QVERIFY(setPreference(m_profileId, QStringLiteral("cpap"), QStringLiteral("LastSDCardSerial"), kSerial));
    QVERIFY(setPreference(m_profileId, QStringLiteral("profile"), QStringLiteral("ZzTestNotes"), kNotes));
}

QString SharePackageTests::makePackage(const Options &options, const QString &name)
{
    const QString outDir = m_tempDir->path() + QLatin1Char('/') + name;
    QDir().mkpath(outDir);

    ProfileBackup backup(m_profileId);
    backup.setOutputPath(outDir);
    backup.setFilename(QStringLiteral("package.oscar"));
    backup.setIncludeSDData(false);
    backup.setPrivacyMode(options.privacy);
    backup.setNeutralProfileName(options.neutralName);
    backup.setReplaceSerials(options.replaceSerials);
    backup.setExcludeJournal(options.excludeJournal);
    if (!backup.createBackup()) {
        qWarning() << "SharePackageTests: backup failed:" << backup.getErrorMessage();
        return QString();
    }

    const QString extracted = outDir + QStringLiteral("/contents");
    UnzipFile zip;
    if (!zip.Open(backup.getBackupPath()) || !zip.ExtractAll(extracted)) {
        return QString();
    }
    zip.Close();
    return extracted;
}

void SharePackageTests::testOrdinaryBackupKeepsEverything()
{
    const QString dir = makePackage(Options(), QStringLiteral("ordinary"));
    QVERIFY(!dir.isEmpty());
    const QString text = allText(dir);

    QVERIFY(text.contains(kProfileName));
    QVERIFY(text.contains(kSerial));
    QVERIFY(text.contains(kNote));
    QVERIFY(text.contains(kCardPath));
    QVERIFY(table(dir, QStringLiteral("profile_preferences")).contains(QStringLiteral("alice")));
    QCOMPARE(manifest(dir)[QStringLiteral("profile")].toObject()[QStringLiteral("username")].toString(),
             kProfileName);
    QVERIFY(standIns(text).isEmpty());
}

void SharePackageTests::testPrivacyBackupLeavesOutPathsOnly()
{
    Options options;
    options.privacy = true;
    const QString dir = makePackage(options, QStringLiteral("privacy"));
    QVERIFY(!dir.isEmpty());
    const QString text = allText(dir);
    const QString prefs = table(dir, QStringLiteral("profile_preferences"));

    // Folder paths are left out, by key and by what the value looks like, and so is the
    // UserName preference.
    QVERIFY2(!text.contains(kCardPath), "folder path in the package");
    QVERIFY2(!text.contains(QStringLiteral("alice")), "folder path with the account name in the package");
    QVERIFY2(!prefs.contains(QStringLiteral("LastCPAPPath")), "path preference row in the package");
    QVERIFY2(!prefs.contains(kProfileName), "UserName preference in the package");

    // A backup keeps the profile name, the serials (and the last-card preference) and the journal.
    QVERIFY(table(dir, QStringLiteral("profiles")).contains(kProfileName));
    QCOMPARE(manifest(dir)[QStringLiteral("profile")].toObject()[QStringLiteral("username")].toString(),
             kProfileName);
    QVERIFY(table(dir, QStringLiteral("machines")).contains(kSerial));
    QVERIFY(prefs.contains(QStringLiteral("LastSDCardSerial")));
    QVERIFY(text.contains(kNote));
}

void SharePackageTests::testShareUsesNeutralProfileName()
{
    const QString dir = makePackage(share(true, false), QStringLiteral("neutral"));
    QVERIFY(!dir.isEmpty());
    const QString neutral = QStringLiteral("p%1").arg(m_profileId);

    QVERIFY2(!allText(dir).contains(kProfileName), "profile name in the package");
    const QString profiles = table(dir, QStringLiteral("profiles"));
    QVERIFY(profiles.contains(QStringLiteral("'%1'").arg(neutral)));
    QVERIFY(profiles.contains(QStringLiteral("'%PROFDIR%/") + neutral + QStringLiteral("'")));
    const QJsonObject profile = manifest(dir)[QStringLiteral("profile")].toObject();
    QCOMPARE(profile[QStringLiteral("username")].toString(), neutral);
    QCOMPARE(profile[QStringLiteral("data_folder")].toString(), QStringLiteral("%PROFDIR%/") + neutral);
}

void SharePackageTests::testShareReplacesSerials()
{
    const QString dir = makePackage(share(true, false), QStringLiteral("serials"));
    QVERIFY(!dir.isEmpty());

    QVERIFY2(!allText(dir).contains(kSerial), "serial number in the package");
    QVERIFY2(!table(dir, QStringLiteral("profile_preferences")).contains(QStringLiteral("LastSDCardSerial")),
             "last-card serial preference in the package");

    // One stand-in per device, in the serial column and in the property that held the serial.
    const QString machines = table(dir, QStringLiteral("machines"));
    const QSet<QString> found = standIns(machines);
    QCOMPARE(found.size(), m_serials);
    int inProperties = 0;
    for (const QString &standIn : found) {
        QVERIFY(machines.contains(QStringLiteral("'%1'").arg(standIn)));
        inProperties += machines.count(QStringLiteral("\"%1\"").arg(standIn));
    }
    QCOMPARE(inProperties, 2);   // the CPAP's and the oximeter's
    // Other properties are untouched, and a number stays a number.
    QVERIFY(machines.contains(QStringLiteral("\"capabilities\":7")));
}

void SharePackageTests::testOnlyTheSerialPropertyIsReplaced()
{
    const QString dir = makePackage(share(true, false), QStringLiteral("structural"));
    QVERIFY(!dir.isEmpty());
    const QString machines = table(dir, QStringLiteral("machines"));

    QVERIFY2(machines.contains(QStringLiteral("\"Model\":\"POD2 Pro\"")),
             "text that merely contains the serial was changed");
    QVERIFY2(!machines.contains(QStringLiteral("\"Serial\":\"POD2\"")), "serial property kept");
    QVERIFY2(!machines.contains(QStringLiteral("'POD2'")), "serial column kept");
}

void SharePackageTests::testSerialStandInsDifferPerPackage()
{
    const QString first = makePackage(share(true, false), QStringLiteral("random1"));
    const QString second = makePackage(share(true, false), QStringLiteral("random2"));
    QVERIFY(!first.isEmpty() && !second.isEmpty());

    const QSet<QString> a = standIns(table(first, QStringLiteral("machines")));
    const QSet<QString> b = standIns(table(second, QStringLiteral("machines")));
    QCOMPARE(a.size(), m_serials);
    QCOMPARE(b.size(), m_serials);
    QVERIFY2(!a.intersects(b), "the same stand-in in two packages");
}

void SharePackageTests::testShareKeepsSerialsWhenAsked()
{
    const QString dir = makePackage(share(false, false), QStringLiteral("keepserials"));
    QVERIFY(!dir.isEmpty());
    const QString machines = table(dir, QStringLiteral("machines"));

    QVERIFY(machines.contains(QStringLiteral("'%1'").arg(kSerial)));
    QVERIFY(machines.contains(QStringLiteral("\"SRN\":\"%1\"").arg(kSerial)));
    QVERIFY(standIns(machines).isEmpty());
    QVERIFY(table(dir, QStringLiteral("profile_preferences")).contains(kSerial));
    // The rest of a share's privacy still applies.
    QVERIFY(!allText(dir).contains(kProfileName));
}

void SharePackageTests::testShareExcludesJournalOnlyWhenAsked()
{
    const QString with = makePackage(share(true, false), QStringLiteral("journal"));
    const QString without = makePackage(share(true, true), QStringLiteral("nojournal"));
    QVERIFY(!with.isEmpty() && !without.isEmpty());

    QVERIFY(allText(with).contains(kNote));
    QVERIFY2(!allText(without).contains(kNote), "journal note in the package");

    auto counted = [](const QString &dir, const QString &key) {
        return manifest(dir)[QStringLiteral("statistics")].toObject()[key].toInt();
    };
    QCOMPARE(counted(with, QStringLiteral("machines_count")), m_machines);
    QCOMPARE(counted(with, QStringLiteral("sessions_count")), 3);
    QCOMPARE(counted(without, QStringLiteral("machines_count")), m_machines - m_journals);
    QCOMPARE(counted(without, QStringLiteral("sessions_count")), 2);
    QCOMPARE(table(without, QStringLiteral("machines")).count(QStringLiteral("INSERT INTO")),
             m_machines - m_journals);
    QCOMPARE(table(without, QStringLiteral("sessions")).count(QStringLiteral("INSERT INTO")), 2);
    // A journal's own serial number has no stand-in in a package without the journal.
    QCOMPARE(standIns(table(without, QStringLiteral("machines"))).size(), m_serials - m_journalSerials);
}

void SharePackageTests::testPrivacyPackageKeepsBackslashAndLineBreak()
{
    Options options;
    options.privacy = true;
    const QString dir = makePackage(options, QStringLiteral("escaping"));
    QVERIFY(!dir.isEmpty());
    const QString prefs = table(dir, QStringLiteral("profile_preferences"));

    // Written as an ordinary backup writes it: one statement per line, restore undoes the escapes.
    QVERIFY2(prefs.contains(QStringLiteral("'first line\\nsecond \\\\ line'")), qPrintable(prefs));
    for (const QString &line : prefs.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        QVERIFY2(line.startsWith(QStringLiteral("INSERT INTO")), qPrintable(line));
    }
}

void SharePackageTests::testShareDialogDefaults()
{
    QDialog dialog;
    Ui::ShareDialog ui;
    ui.setupUi(&dialog);

    QVERIFY(ui.replaceSerialsCheck->isEnabled());
    QVERIFY(ui.replaceSerialsCheck->isChecked());
    QVERIFY(ui.excludeJournalCheck->isEnabled());
    QVERIFY(!ui.excludeJournalCheck->isChecked());
    QVERIFY(!ui.replaceSerialsCheck->toolTip().isEmpty());
    QVERIFY(!ui.excludeJournalCheck->toolTip().isEmpty());
}

void SharePackageTests::testWarningNamesJournalOnlyWhenIncluded()
{
    const QString journal = QStringLiteral("journal");
    QVERIFY(ShareDialog::sharingWarningText(true, true).contains(journal, Qt::CaseInsensitive));
    QVERIFY(ShareDialog::sharingWarningText(true, false).contains(journal, Qt::CaseInsensitive));
    QVERIFY(!ShareDialog::sharingWarningText(false, true).contains(journal, Qt::CaseInsensitive));
    QVERIFY(!ShareDialog::sharingWarningText(false, false).contains(journal, Qt::CaseInsensitive));

    // It also says what happens to the serial numbers.
    QVERIFY(ShareDialog::sharingWarningText(true, true) != ShareDialog::sharingWarningText(true, false));
}

void SharePackageTests::testShareRestores()
{
    const QString dir = makePackage(share(true, true), QStringLiteral("restore"));
    QVERIFY(!dir.isEmpty());
    const QString package = QDir(dir).filePath(QStringLiteral("../package.oscar"));

    ProfileRestore restore(package);
    QVERIFY2(restore.validatePackage(), qPrintable(restore.getErrorMessage()));
    QVERIFY2(restore.checkCompatibility(), qPrintable(restore.getErrorMessage()));
    QVERIFY2(restore.restoreProfile(), qPrintable(restore.getErrorMessage()));
    QCOMPARE(restore.getRestoredUsername(), QStringLiteral("p%1").arg(m_profileId));
    const qint64 restoredId = restore.getRestoredProfileId();
    QVERIFY(restoredId > 0 && restoredId != m_profileId);

    QSqlQuery q(DatabaseManager::instance().database());
    QVERIFY(q.exec(QStringLiteral("SELECT machine_type, serial_number, properties FROM machines "
                                  "WHERE profile_id = %1 ORDER BY machine_id").arg(restoredId)));
    int machines = 0;
    while (q.next()) {
        ++machines;
        QVERIFY(q.value(0).toInt() != MT_JOURNAL);
        const QString serial = q.value(1).toString();
        QVERIFY2(serial.startsWith(QStringLiteral("anon-")), qPrintable(serial));
        const QJsonObject properties = QJsonDocument::fromJson(q.value(2).toString().toUtf8()).object();
        const QString key = q.value(0).toInt() == MT_CPAP ? QStringLiteral("SRN") : QStringLiteral("Serial");
        QCOMPARE(properties[key].toString(), serial);
    }
    QCOMPARE(machines, m_machines - m_journals);

    QVERIFY(q.exec(QStringLiteral("SELECT COUNT(*) FROM sessions WHERE machine_id IN "
                                  "(SELECT id FROM machines WHERE profile_id = %1)").arg(restoredId)));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toInt(), 2);

    // The preference with a backslash and a line break came through unchanged.
    QVERIFY(q.exec(QStringLiteral("SELECT value FROM profile_preferences WHERE profile_id = %1 "
                                  "AND key = 'ZzTestNotes'").arg(restoredId)));
    QVERIFY(q.next());
    QCOMPARE(q.value(0).toString(), kNotes);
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
