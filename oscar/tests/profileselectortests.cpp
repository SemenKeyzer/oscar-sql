/* Profile Selector Unit Tests
 *
 * Tests the Profiles page (ProfileSelector) for a profile that is in the database but has no
 * data folder: its information panel, the disk usage link, and the question asked before an
 * empty folder is created (GitLab #495).
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "profileselectortests.h"

#include <QAbstractButton>
#include <QApplication>
#include <QDir>
#include <QMessageBox>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>

#include "profileselector.h"
#include "ui_profileselector.h"

#include "SleepLib/appsettings.h"
#include "SleepLib/common.h"
#include "SleepLib/preferences.h"
#include "SleepLib/profiles.h"
#include "SleepLib/schema.h"
#include "database/database_manager.h"
#include "database/profile_repository.h"

void ProfileSelectorTests::initTestCase()
{
    static int argc = 1;
    static char appName[] = "test";
    static char *argv[] = { appName, nullptr };
    m_app = new QApplication(argc, argv);

    if (DatabaseManager::instance().isOpen()) {
        DatabaseManager::instance().close();
    }

    m_tempDir = new QTemporaryDir(QDir::tempPath() + QStringLiteral("/oscar-profileselectortests-XXXXXX"));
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

    QCOMPARE(QDir::cleanPath(p_pref->Get("{home}/Profiles/")),
             QDir::cleanPath(m_tempDir->path() + QStringLiteral("/Profiles")));
}

void ProfileSelectorTests::cleanup()
{
    // A test that failed before its message box came up must not leave the poll running
    if (m_promptTimer) {
        m_promptTimer->stop();
        delete m_promptTimer;
        m_promptTimer = nullptr;
    }
    p_profile = nullptr;    // Profiles::Create() leaves the new profile as the current one
}

QString ProfileSelectorTests::folderOf(const QString &name) const
{
    return m_tempDir->path() + QStringLiteral("/Profiles/") + name;
}

QString ProfileSelectorTests::statusOf(const QString &name) const
{
    return ProfileRepository().findByUsername(name).status;
}

Profile *ProfileSelectorTests::createProfile(const QString &name)
{
    const QString dir = folderOf(name);
    Profile *profile = Profiles::Create(name, &dir);
    if (profile) {
        profile->user->setLastName(QStringLiteral("Last") + name);
        profile->user->setFirstName(QStringLiteral("First") + name);
        profile->Save();
    }
    p_profile = nullptr;
    return profile;
}

bool ProfileSelectorTests::createProfileWithoutFolder(const QString &name)
{
    if (!createProfile(name)) {
        return false;
    }
    delete Profiles::profiles.take(name);
    if (!QDir(folderOf(name)).removeRecursively()) {
        return false;
    }
    // What Profiles::Scan() finds at the next start
    return Profiles::Load(name) == Profiles::LoadFolderMissing
        && statusOf(name) == QStringLiteral("missing");
}

void ProfileSelectorTests::answerPrompt(Prompt *prompt, const QString &buttonText)
{
    delete m_promptTimer;
    m_promptTimer = new QTimer(this);
    m_promptTimer->setInterval(25);
    connect(m_promptTimer, &QTimer::timeout, this, [this, prompt, buttonText]() {
        QMessageBox *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!box) {
            return;     // none up (yet)
        }

        const bool first = (prompt->boxes++ == 0);
        if (first) {
            prompt->shown = true;
            prompt->title = box->windowTitle();
            prompt->text = box->text() + QStringLiteral("\n") + box->informativeText();
            // Compared as buttons, not by text: some desktop themes add a mnemonic ("&Cancel")
            prompt->cancelIsDefault = box->defaultButton() != nullptr
                && box->defaultButton() == box->button(QMessageBox::Cancel);

            if (!buttonText.isEmpty()) {
                const QList<QAbstractButton *> buttons = box->buttons();
                for (QAbstractButton *button : buttons) {
                    if (button->text() == buttonText) {
                        button->click();
                        return;
                    }
                }
            }
        }
        // As the Escape key or the window's close button would
        if (box->escapeButton()) {
            box->escapeButton()->click();
        } else {
            box->reject();
        }
    });
    m_promptTimer->start();
}

// A profile without a folder is in the database like any other: the panel names it, gives
// its details, and its disk usage says the backups are missing but still gives the database.
void ProfileSelectorTests::testPanelForProfileWithoutFolder()
{
    const QString name = QStringLiteral("PanelGone");
    QVERIFY(createProfileWithoutFolder(name));

    ProfileSelector selector;
    selector.updateProfileList();
    selector.selectRow(name);
    QCOMPARE(selector.selectedProfileName(), name);

    QCOMPARE(selector.ui->profileInfoGroupBox->title(), QStringLiteral("Profile: PanelGone"));
    QVERIFY2(selector.ui->profileInfoLabel->text().contains(QStringLiteral("LastPanelGone, FirstPanelGone")),
             qPrintable(selector.ui->profileInfoLabel->text()));

    QVERIFY(selector.ui->buttonOpenProfile->isEnabled());
    QVERIFY(selector.ui->buttonEditProfile->isEnabled());
    QVERIFY(selector.ui->buttonDestroyProfile->isEnabled());

    const QString closed = selector.ui->diskSpaceInfo->text();
    QVERIFY2(closed.contains(QStringLiteral("Show disk usage information")), qPrintable(closed));
    QVERIFY2(!closed.contains(QStringLiteral("Something went wrong")), qPrintable(closed));

    selector.on_diskSpaceInfo_linkActivated(QStringLiteral("show"));
    const QString open = selector.ui->diskSpaceInfo->text();
    QVERIFY2(open.contains(QStringLiteral("Hide disk usage information")), qPrintable(open));
    QVERIFY2(open.contains(QStringLiteral("Backups: missing")), qPrintable(open));
    QVERIFY2(open.contains(QStringLiteral("Database (all profiles):")), qPrintable(open));
}

// #495: selecting a profile without a folder used to replace the disk usage link with
// "Something went wrong" for every profile selected afterwards.
void ProfileSelectorTests::testDiskUsageLinkSurvivesRowWithoutFolder()
{
    const QString gone = QStringLiteral("LinkGone");
    const QString kept = QStringLiteral("LinkKept");
    QVERIFY(createProfileWithoutFolder(gone));
    QVERIFY(createProfile(kept) != nullptr);

    ProfileSelector selector;
    selector.updateProfileList();
    selector.selectRow(gone);
    selector.selectRow(kept);

    QCOMPARE(selector.ui->profileInfoGroupBox->title(), QStringLiteral("Profile: LinkKept"));
    QVERIFY2(selector.ui->profileInfoLabel->text().contains(QStringLiteral("LastLinkKept, FirstLinkKept")),
             qPrintable(selector.ui->profileInfoLabel->text()));
    const QString link = selector.ui->diskSpaceInfo->text();
    QVERIFY2(link.contains(QStringLiteral("Show disk usage information")), qPrintable(link));
    QVERIFY2(!link.contains(QStringLiteral("Something went wrong")), qPrintable(link));

    // And back again: the row without a folder shows its own name, not the other profile's
    selector.selectRow(gone);
    QCOMPARE(selector.ui->profileInfoGroupBox->title(), QStringLiteral("Profile: LinkGone"));
    QVERIFY(!selector.ui->profileInfoLabel->text().contains(QStringLiteral("LinkKept")));
}

void ProfileSelectorTests::testDiskUsageOfLoadedProfile()
{
    const QString name = QStringLiteral("UsageLoaded");
    QVERIFY(createProfile(name) != nullptr);

    ProfileSelector selector;
    selector.updateProfileList();
    selector.selectRow(name);
    selector.on_diskSpaceInfo_linkActivated(QStringLiteral("show"));

    // A new profile has no backups yet. Whole bytes are written out in full and without
    // decimals ("0 B" could be read as billions), and a size is never split from its unit.
    const QString open = selector.ui->diskSpaceInfo->text();
    QVERIFY2(open.contains(QStringLiteral("Backups: 0&nbsp;Bytes")), qPrintable(open));
    QVERIFY2(!open.contains(QStringLiteral("missing")), qPrintable(open));
    QVERIFY2(open.contains(QStringLiteral("Database (all profiles):")), qPrintable(open));

    // The panel is narrow: one line per figure that may wrap, not a table that gets cut off
    QVERIFY2(!open.contains(QStringLiteral("<table")), qPrintable(open));
    QVERIFY(selector.ui->diskSpaceInfo->wordWrap());

    // Usage stays open, and current, when another row is selected
    const QString gone = QStringLiteral("UsageGone");
    QVERIFY(createProfileWithoutFolder(gone));
    selector.updateProfileList();
    selector.selectRow(gone);
    QVERIFY(selector.ui->diskSpaceInfo->text().contains(QStringLiteral("Backups: missing")));
    selector.selectRow(name);
    QVERIFY(!selector.ui->diskSpaceInfo->text().contains(QStringLiteral("missing")));
}

void ProfileSelectorTests::testPromptCancelChangesNothing()
{
    const QString name = QStringLiteral("PromptCancel");
    QVERIFY(createProfileWithoutFolder(name));

    ProfileSelector selector;
    selector.updateProfileList();
    selector.selectRow(name);

    Prompt prompt;
    answerPrompt(&prompt, QString());   // Escape
    QVERIFY(!selector.ensureProfileLoaded(name));

    QVERIFY(prompt.shown);
    QCOMPARE(prompt.boxes, 1);
#ifndef Q_OS_MACOS      // a message box has no title on macOS
    QVERIFY2(prompt.title.startsWith(QStringLiteral("Profile folder not found")), qPrintable(prompt.title));
#endif
    QVERIFY2(prompt.text.contains(QStringLiteral("The folder for profile \"PromptCancel\" is missing:")),
             qPrintable(prompt.text));
    QVERIFY2(prompt.text.contains(QDir::toNativeSeparators(folderOf(name))), qPrintable(prompt.text));
    QVERIFY2(prompt.text.contains(QStringLiteral("Your sleep data is stored in the database and is not affected.")),
             qPrintable(prompt.text));
    QVERIFY2(prompt.text.contains(QStringLiteral("Backups of previously imported data will not be available.")),
             qPrintable(prompt.text));
    QVERIFY(prompt.cancelIsDefault);

    QVERIFY(Profiles::Get(name) == nullptr);
    QVERIFY(!QDir(folderOf(name)).exists());
    QCOMPARE(statusOf(name), QStringLiteral("missing"));
    QVERIFY(selector.ui->buttonOpenProfile->isEnabled());   // the user can try again
}

void ProfileSelectorTests::testPromptCreateLoadsProfile()
{
    const QString name = QStringLiteral("PromptCreate");
    QVERIFY(createProfileWithoutFolder(name));

    ProfileSelector selector;
    selector.updateProfileList();
    selector.selectRow(name);
    selector.on_diskSpaceInfo_linkActivated(QStringLiteral("show"));
    QVERIFY(selector.ui->diskSpaceInfo->text().contains(QStringLiteral("missing")));

    Prompt prompt;
    answerPrompt(&prompt, QStringLiteral("Create Empty Folder"));
    QVERIFY(selector.ensureProfileLoaded(name));

    QVERIFY(prompt.shown);
    QCOMPARE(prompt.boxes, 1);      // the question, and no error message after it
    QVERIFY(QDir(folderOf(name)).exists());
    QCOMPARE(statusOf(name), QStringLiteral("active"));
    Profile *profile = Profiles::Get(name);
    QVERIFY(profile != nullptr);
    QCOMPARE(profile->user->userName(), name);
    QCOMPARE(profile->user->lastName(), QStringLiteral("LastPromptCreate"));

    // The panel now shows the loaded profile: a backup size in place of "missing"
    const QString usage = selector.ui->diskSpaceInfo->text();
    QVERIFY2(usage.contains(QStringLiteral("Backups:")), qPrintable(usage));
    QVERIFY2(!usage.contains(QStringLiteral("missing")), qPrintable(usage));

    // Loaded: no question the second time
    Prompt again;
    answerPrompt(&again, QString());
    QVERIFY(selector.ensureProfileLoaded(name));
    QVERIFY(!again.shown);
}

// The user cancelled, copied the old folder into place and clicked Open again
void ProfileSelectorTests::testFolderCopiedInNeedsNoPrompt()
{
    const QString name = QStringLiteral("PromptCopied");
    QVERIFY(createProfileWithoutFolder(name));

    ProfileSelector selector;
    selector.updateProfileList();
    selector.selectRow(name);

    QVERIFY(QDir().mkpath(folderOf(name)));

    Prompt prompt;
    answerPrompt(&prompt, QString());
    QVERIFY(selector.ensureProfileLoaded(name));

    QVERIFY(!prompt.shown);
    QVERIFY(Profiles::Get(name) != nullptr);
    QCOMPARE(statusOf(name), QStringLiteral("active"));
}

// After the list is rebuilt the panel shows the open profile although no row is current
// (updateProfileHighlight()). The disk usage link must then be about that profile.
void ProfileSelectorTests::testDiskUsageOfHighlightedProfile()
{
    const QString name = QStringLiteral("Highlighted");
    QVERIFY(createProfile(name) != nullptr);

    ProfileSelector selector;
    selector.updateProfileList();
    selector.updateProfileHighlight(name);
    QVERIFY(selector.selectedProfileName().isEmpty());
    QCOMPARE(selector.ui->profileInfoGroupBox->title(), QStringLiteral("Profile: Highlighted"));

    selector.on_diskSpaceInfo_linkActivated(QStringLiteral("show"));

    const QString usage = selector.ui->diskSpaceInfo->text();
    QVERIFY2(usage.contains(QStringLiteral("Backups:")), qPrintable(usage));
    QVERIFY2(usage.contains(QStringLiteral("Database (all profiles):")), qPrintable(usage));
}

// A row without a name resolves to the Profiles directory itself. With that directory gone
// there is nothing to offer: one message, which must not send the user to Destroy Profile,
// because Destroy refuses such a row.
void ProfileSelectorTests::testNamelessRowMessage()
{
    const QList<Profile *> loaded = Profiles::profiles.values();
    Profiles::profiles.clear();
    qDeleteAll(loaded);
    QVERIFY(QDir(m_tempDir->path() + QStringLiteral("/Profiles")).removeRecursively());

    ProfileData row;
    row.username = QString("");
    row.dataFolder = QStringLiteral("%PROFDIR%/");
    QVERIFY(ProfileRepository().create(row) > 0);

    ProfileSelector selector;
    selector.updateProfileList();

    Prompt prompt;
    answerPrompt(&prompt, QStringLiteral("Create Empty Folder"));   // must not be on offer
    QVERIFY(!selector.ensureProfileLoaded(QString("")));

    QVERIFY(prompt.shown);
    QCOMPARE(prompt.boxes, 1);
    QVERIFY2(prompt.text.contains(QStringLiteral("cannot be opened")), qPrintable(prompt.text));
    QVERIFY2(!prompt.text.contains(QStringLiteral("Destroy")), qPrintable(prompt.text));
    QVERIFY(!QDir(m_tempDir->path() + QStringLiteral("/Profiles")).exists());
    QVERIFY(!Profiles::profiles.contains(QString("")));
}

void ProfileSelectorTests::cleanupTestCase()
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
