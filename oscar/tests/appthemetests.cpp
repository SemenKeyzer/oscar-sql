/* Application Theme Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "appthemetests.h"

#include <QApplication>
#include <QImage>
#include <QLabel>
#include <QMenuBar>
#include <QTabBar>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include "apptheme.h"
#include "overviewpresets.h"

using namespace AppTheme;

void AppThemeTests::initTestCase()
{
    if (!qApp) {
        static int argc = 1;
        static char name[] = "test";
        static char *argv[] = { name, nullptr };
        m_app = new QApplication(argc, argv);
    }
}

void AppThemeTests::cleanupTestCase()
{
    delete m_app;
    m_app = nullptr;
}

void AppThemeTests::testKeys()
{
    QCOMPARE(themes(), QList<Id>({ Classic, Fusion, Office }));
    for (Id theme : themes()) {
        QVERIFY(!title(theme).isEmpty());
        QCOMPARE(fromKey(key(theme)), theme);
    }
    QCOMPARE(fromKey(QStringLiteral("unknown")), Classic);
    QCOMPARE(fromKey(QString()), Classic);
}

void AppThemeTests::testClassicUnchanged()
{
    QCOMPARE(tabBarStyle(Classic), OverviewPresets::tabBarStyle());
    QCOMPARE(tabBarStyle(Fusion), OverviewPresets::tabBarStyle());
    QVERIFY(tabWidgetStyle(Classic, false).isEmpty());
    QVERIFY(menuBarStyle(Classic).isEmpty());
}

void AppThemeTests::testOffice()
{
    QVERIFY(menuBarStyle(Office).contains(QStringLiteral("#2b579a")));
    QVERIFY(tabBarStyle(Office).contains(QStringLiteral("QTabBar::tab:selected { background: white")));
    const QString sheet = tabWidgetStyle(Office, false);
    QVERIFY(sheet.contains(QStringLiteral("Daily #calendarFrame")));
    QVERIFY(sheet.contains(QStringLiteral("Overview #frame")));
    QVERIFY(!sheet.contains(QStringLiteral("alignment")));
}

void AppThemeTests::testCentered()
{
    QVERIFY(tabWidgetStyle(Classic, true).contains(QStringLiteral("alignment: center")));
    QVERIFY(tabWidgetStyle(Office, true).contains(QStringLiteral("alignment: center")));
}

void AppThemeTests::testOnlyMainTabsDressed()
{
    // the Daily page has a tab widget of its own: it stays as it was
    QVERIFY(!tabWidgetStyle(Office, true).contains(QStringLiteral("QTabWidget {")));
    QTabWidget tabs;
    applyToTabs(&tabs, Office, true);
    QCOMPARE(tabs.property("mainTabs").toBool(), true);

    const QString dir = qEnvironmentVariable("OSCAR_UI_SHOTS");
    QWidget window;
    window.resize(900, 300);
    auto *layout = new QVBoxLayout(&window);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *bar = new QMenuBar(&window);
    bar->setNativeMenuBar(false);
    bar->addMenu(QStringLiteral("File"));
    bar->addMenu(QStringLiteral("View"));
    bar->setStyleSheet(menuBarStyle(Office));
    layout->setMenuBar(bar);
    auto *dressed = new QTabWidget(&window);
    auto *page = new QLabel(QStringLiteral("page"));
    page->setStyleSheet(QStringLiteral("font-size: 40px; color: black;"));
    dressed->addTab(page, QStringLiteral("Profile"));
    dressed->addTab(new QLabel(QStringLiteral("page")), QStringLiteral("Daily"));
    dressed->addTab(new QLabel(QStringLiteral("page")), QStringLiteral("Overview"));
    auto *corner = new QWidget(dressed);
    corner->setObjectName(QStringLiteral("quickAccessBar"));
    auto *row = new QHBoxLayout(corner);
    row->setContentsMargins(0, 0, 0, 0);
    auto *button = new QToolButton(corner);
    button->setText(QStringLiteral("Delete data"));
    row->addWidget(button);
    dressed->setCornerWidget(corner);
    applyToTabs(dressed, Office, true);
    layout->addWidget(dressed);
    window.show();
    QApplication::processEvents();
    const QImage shot = window.grab().toImage();
    if (!dir.isEmpty()) shot.save(dir + QStringLiteral("/office.png"));

    // the page shows under the coloured row
    QVERIFY(page->isVisible());
    QVERIFY(page->height() > 100);
    bool dark = false;
    for (int y = shot.height() / 3; y < shot.height() && !dark; y++) {
        for (int x = 0; x < shot.width() / 3; x++) {
            if (qGray(shot.pixel(x, y)) < 80) { dark = true; break; }
        }
    }
    QVERIFY(dark);
}
