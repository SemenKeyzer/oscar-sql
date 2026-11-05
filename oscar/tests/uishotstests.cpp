/* UI Snapshot Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "uishotstests.h"

#include <QApplication>
#include <QDir>
#include <QCheckBox>
#include <QGroupBox>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QTabWidget>
#include <QTemporaryDir>
#include "SleepLib/appsettings.h"
#include "SleepLib/loader_plugins/ble_oximeter_kind.h"
#include "oximeterimport.h"
#include "SleepLib/common.h"
#include "SleepLib/machine.h"
#include "SleepLib/preferences.h"
#include "SleepLib/profiles.h"
#include "SleepLib/schema.h"
#include "database/database_manager.h"
#include "Graphs/gGraph.h"
#include "preferencesdialog.h"

namespace {
const QString kProfileName = QStringLiteral("UiShots");
}

void UiShotsTests::initTestCase()
{
    static int argc = 1;
    static char appName[] = "test";
    static char *argv[] = { appName, nullptr };
    if (QCoreApplication::instance() == nullptr) m_app = new QApplication(argc, argv);
    if (DatabaseManager::instance().isOpen()) DatabaseManager::instance().close();
    m_tempDir = new QTemporaryDir(QDir::tempPath() + QStringLiteral("/oscar-uishots-XXXXXX"));
    m_previousAppData = GetAppData();
    SetAppData(m_tempDir->path());
    p_profile = nullptr;
    p_pref = new Preferences(QStringLiteral("Preferences"));
    p_pref->Open();
    AppSetting = new AppWideSetting(p_pref);
    QVERIFY(DatabaseManager::instance().initialize(m_tempDir->path() + QStringLiteral("/oscar.db")));
    if (CPAP_Obstructive == 0) schema::init();
    InitGraphGlobals();   // the graph fonts the dialog shows
    Profiles::Scan();
    const QString profileDir = m_tempDir->path() + QStringLiteral("/Profiles/") + kProfileName;
    p_profile = Profiles::Create(kProfileName, &profileDir);
    QVERIFY(p_profile != nullptr);
    // a CPAP in the profile: without one the dialog asks about ResMed in a message box
    p_profile->CreateMachine(MachineInfo(MT_CPAP, 0, QStringLiteral("PRS1"), QStringLiteral("Philips Respironics"),
                                         QStringLiteral("DreamStation"), QString(), QStringLiteral("UISHOTS1"), QString(),
                                         QDateTime::currentDateTime(), 1));
}

// Every tab of the Preferences, as PNG files in OSCAR_UI_SHOTS.
void UiShotsTests::testPreferencesShots()
{
    const QString out = qEnvironmentVariable("OSCAR_UI_SHOTS");
    if (out.isEmpty()) QSKIP("OSCAR_UI_SHOTS not set");
    QDir().mkpath(out);
    PreferencesDialog dialog(nullptr, p_profile);
    dialog.setAttribute(Qt::WA_DontShowOnScreen);
    dialog.resize(1100, 900);
    dialog.show();
    QTabWidget *tabs = dialog.findChild<QTabWidget *>(QStringLiteral("tabWidget"));
    QVERIFY(tabs);
    for (int i = 0; i < tabs->count(); ++i) {
        tabs->setCurrentIndex(i);
        QCoreApplication::processEvents();
        QVERIFY(dialog.grab().save(QDir(out).filePath(QStringLiteral("prefs-%1.png").arg(i))));
    }
}

// The doctor's Preferences remarks (2026-10-23): no frame inside a frame, groups as tall as their
// contents, the check buttons say which column they set, the Analysis tab not grey.
void UiShotsTests::testPreferencesFrames()
{
    PreferencesDialog dialog(nullptr, p_profile);
    auto box = [&dialog](const char *name) { return dialog.findChild<QGroupBox *>(QLatin1String(name)); };
    // two tick boxes instead of four buttons (doctor 2026-11-05); the whole screen
    auto tick = [&dialog](const char *name) { return dialog.findChild<QCheckBox *>(QLatin1String(name)); };
    QVERIFY(tick("channelsAll") && tick("channelsOverview") && tick("waveformsAll") && tick("waveformsOverview"));
    QCOMPARE(tick("channelsAll")->text(), QStringLiteral("Events"));
    QCOMPARE(tick("channelsOverview")->text(), QStringLiteral("Overview"));
    QCOMPARE(tick("waveformsAll")->text(), QStringLiteral("Graphs"));
    QVERIFY(!dialog.findChild<QPushButton *>(QStringLiteral("channelsShowAll")));
    QVERIFY(dialog.windowState() & Qt::WindowMaximized);
    // the Advanced analysis settings say it plainly
    QStringList labels;
    for (QLabel *l : dialog.findChildren<QLabel *>()) labels << l->text();
    for (const char *wanted : { "Apnea: flow reduction over", "Minimum event duration", "Maximum event duration (longer is unscoreable)",
                                "Desaturation: SpO2 drop over", "Desaturation: minimum duration", "Desaturation: maximum duration",
                                "Bradycardia: pulse below", "Tachycardia: pulse above", "Pulse rise over" }) {
        QVERIFY2(labels.contains(QLatin1String(wanted)), wanted);
    }
    // the outer frames around single groups go; what is inside stays
    for (const char *outer : { "steadyBreathingOverview", "clinicalGroupBox", "oximetryGroupBox" }) {
        QVERIFY2(box(outer) && box(outer)->title().isEmpty() && box(outer)->styleSheet().contains(QStringLiteral("border: none")), outer);
    }
    QVERIFY(box("steadyBreathing")->title().contains(QStringLiteral("experimental")));
    QVERIFY(box("groupBox_Statistics")->title() == QStringLiteral("Statistics"));   // framed like the others
    QVERIFY(!box("groupBox_Statistics")->styleSheet().contains(QStringLiteral("border: none")));
    QCOMPARE(box("groupBox_8")->sizePolicy().verticalPolicy(), QSizePolicy::Maximum);   // Memory and Startup
    QScrollArea *analysis = nullptr;
    for (QScrollArea *a : dialog.findChildren<QScrollArea *>()) {
        if (a->widget() && a->widget()->inherits("AnalysisPreferencesPage")) analysis = a;
    }
    QVERIFY(analysis);
    QVERIFY(!analysis->viewport()->autoFillBackground() && !analysis->widget()->autoFillBackground());
    QVERIFY(analysis->styleSheet().contains(QStringLiteral("transparent")));
}

void UiShotsTests::testOximetryWizardStart()
{
    p_profile->oxi->setSkipOxiIntroScreen(false);
    OximeterImport wizard;
    wizard.show();
    QApplication::processEvents();
    auto *page = wizard.findChild<QWidget *>(QStringLiteral("importSelectionPage"));
    QVERIFY(page && page->isVisible());

    // one Bluetooth button with what it supports on the second line; no RS01 here
#ifdef HAVE_BLUETOOTH
    auto *bluetooth = page->findChild<QPushButton *>(QStringLiteral("bluetoothImportButton"));
    QVERIFY(bluetooth && bluetooth->text().contains(QLatin1Char('\n')));
    QVERIFY(bluetooth->height() <= 60);
#endif
    QVERIFY(!page->findChild<QPushButton *>(QStringLiteral("rs01ImportButton")));
    QVERIFY(!page->findChild<QPushButton *>(QStringLiteral("o2ringImportButton")));
    auto *file = page->findChild<QPushButton *>(QStringLiteral("fileImportButton"));
    QVERIFY(file && file->text().contains(QStringLiteral(".spo")));

    // the text beside the buttons, and the tick that hides it, for good
    auto *info = page->findChild<QLabel *>(QStringLiteral("startPageInfo"));
    auto *hide = page->findChild<QCheckBox *>(QStringLiteral("skipWelcomeCheckbox"));
    QVERIFY(info && info->isVisible() && hide && hide->isVisible());
    const QString dir = qEnvironmentVariable("OSCAR_UI_SHOTS");
    if (!dir.isEmpty()) wizard.grab().save(dir + QStringLiteral("/wizard.png"));
    hide->click();
    QVERIFY(!info->isVisible());
    QVERIFY(p_profile->oxi->skipOxiIntroScreen());
    OximeterImport again;
    again.show();
    QApplication::processEvents();
    QVERIFY(!again.findChild<QLabel *>(QStringLiteral("startPageInfo"))->isVisible());
    p_profile->oxi->setSkipOxiIntroScreen(false);
}

void UiShotsTests::testBleKinds()
{
    QCOMPARE(bleOximeterKind(QStringLiteral("O2Ring 1234")), BleOximeterKind::O2Ring);
    QCOMPARE(bleOximeterKind(QStringLiteral("SpO208_1234")), BleOximeterKind::Contec);
    QCOMPARE(bleOximeterKind(QStringLiteral("Headphones")), BleOximeterKind::None);
    QCOMPARE(bleOximeterKind(QString()), BleOximeterKind::None);
}

void UiShotsTests::cleanupTestCase()
{
    if (!m_tempDir) return;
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
