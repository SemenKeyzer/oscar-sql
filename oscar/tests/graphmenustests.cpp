/* Graph Menus and Lists Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "graphmenustests.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QScrollBar>
#include <QSignalSpy>
#include <QWidgetAction>

#include "combocheckdelegate.h"
#include "Graphs/gGraph.h"
#include "Graphs/gGraphView.h"
#include "Graphs/stayopenmenu.h"
#include "SleepLib/appsettings.h"
#include "SleepLib/analysis/analysis_channels.h"
#include "SleepLib/profiles.h"
#include "SleepLib/schema.h"
#include "statistics.h"

namespace {

void clickAt(QMenu &menu, const QPoint &pos)
{
    QTest::mouseClick(&menu, Qt::LeftButton, Qt::NoModifier, pos);
}

} // namespace

void GraphMenusTests::initTestCase()
{
    if (!qApp) {
        static int argc = 1;
        static char name[] = "test";
        static char *argv[] = { name, nullptr };
        m_app = new QApplication(argc, argv);
    }
    if (CPAP_Obstructive == 0) schema::init();
    m_savedPref = p_pref;
    m_savedSetting = AppSetting;
    m_prefPath = QDir::temp().filePath(QStringLiteral("oscar-graphmenus-%1.xml").arg(QCoreApplication::applicationPid()));
    p_pref = new Preferences(QStringLiteral("Preferences"), m_prefPath);
    AppSetting = new AppWideSetting(p_pref);
    InitGraphGlobals();
}

void GraphMenusTests::cleanupTestCase()
{
    DestroyGraphGlobals();
    delete AppSetting;
    delete p_pref;
    AppSetting = m_savedSetting;
    p_pref = m_savedPref;
    QFile::remove(m_prefPath);
    delete m_app;
    m_app = nullptr;
}

void GraphMenusTests::testTickKeepsMenuOpen()
{
    StayOpenMenu menu;
    QAction *tick = menu.addAction(QStringLiteral("Target lines"));
    tick->setCheckable(true);
    menu.show();

    clickAt(menu, menu.actionGeometry(tick).center());

    QVERIFY(tick->isChecked());
    QVERIFY(menu.isVisible());
}

void GraphMenusTests::testTickBesideItsTextKeepsMenuOpen()
{
    StayOpenMenu menu;
    menu.setMinimumWidth(400);
    QWidgetAction *row = new QWidgetAction(&menu);
    QCheckBox *box = new QCheckBox(QStringLiteral("Obstructive"), &menu);
    row->setDefaultWidget(box);
    row->setCheckable(true);
    connect(box, &QCheckBox::toggled, row, &QAction::setChecked);
    StayOpenMenu::reportClicks(box, row, &menu);
    menu.addAction(row);
    QSignalSpy reported(&menu, &QMenu::triggered);
    menu.show();

    // the row's empty right end: the box does not take that click itself
    const QRect rect = menu.actionGeometry(row);
    clickAt(menu, QPoint(rect.right() - 3, rect.center().y()));

    QVERIFY(box->isChecked());
    QVERIFY(menu.isVisible());
    QCOMPARE(reported.count(), 1);

    // on the box itself, the same
    QTest::mouseClick(box, Qt::LeftButton, Qt::NoModifier, QPoint(8, box->height() / 2));
    QVERIFY(!box->isChecked());
    QVERIFY(menu.isVisible());
    QCOMPARE(reported.count(), 2);
    QCOMPARE(reported.at(1).at(0).value<QAction *>(), row);
}

void GraphMenusTests::testPlainItemClosesMenu()
{
    StayOpenMenu menu;
    QAction *plain = menu.addAction(QStringLiteral("Hide graph"));
    QSignalSpy triggered(plain, &QAction::triggered);
    menu.show();

    clickAt(menu, menu.actionGeometry(plain).center());

    QCOMPARE(triggered.count(), 1);
    QVERIFY(!menu.isVisible());
}

void GraphMenusTests::testReleaseWithoutPressDoesNothing()
{
    // the right button that opened the menu lets go over an item
    StayOpenMenu menu;
    QAction *tick = menu.addAction(QStringLiteral("Target lines"));
    tick->setCheckable(true);
    menu.show();

    QTest::mouseRelease(&menu, Qt::RightButton, Qt::NoModifier, menu.actionGeometry(tick).center());

    QVERIFY(!tick->isChecked());
}

void GraphMenusTests::testReopenedListKeepsItsPlace()
{
    QComboBox combo;
    for (int i = 0; i < 200; i++) combo.addItem(QString::number(i));
    combo.show();
    combo.showPopup();
    QScrollBar *bar = combo.view()->verticalScrollBar();
    QVERIFY(bar->maximum() > 50);
    bar->setValue(50);
    const int clicked = combo.view()->indexAt(QPoint(5, 5)).row() + 1;   // a line in sight
    QVERIFY(clicked > 1);
    combo.hidePopup();
    combo.setCurrentIndex(clicked);   // what a click on a line does
    QCOMPARE(bar->value(), 50);

    reopenComboPopup(&combo);

    QCOMPARE(combo.currentIndex(), 0);
    QCOMPARE(bar->value(), 50);
    QVERIFY(combo.view()->isVisible());
    combo.hidePopup();
}

void GraphMenusTests::testAnalysisChannelsLast()
{
    const QList<ChannelID> mixed { AN_Apnea, CPAP_Obstructive, AN_RERA, CPAP_Hypopnea };
    const QList<ChannelID> expected { CPAP_Obstructive, CPAP_Hypopnea, AN_Apnea, AN_RERA };
    QCOMPARE(analysis::analysisChannelsLast(mixed), expected);
    QCOMPARE(analysis::analysisChannelsLast({}), QList<ChannelID>());
}

void GraphMenusTests::testFoundByListName()
{
    gGraphView view;
    gGraph *graph = new gGraph(QStringLiteral("AnFL"), &view, QStringLiteral("FL"), QStringLiteral("x"), 100);
    graph->setListName(QStringLiteral("Flow limitation · analysis"));

    // the list shows the full name; its tick must reach the graph
    QCOMPARE(view.findGraphTitle(QStringLiteral("Flow limitation · analysis")), graph);
    QCOMPARE(view.findGraphTitle(QStringLiteral("FL")), graph);
    QVERIFY(view.findGraphTitle(QStringLiteral("nothing")) == nullptr);
}

void GraphMenusTests::testGlasgowGraphs()
{
    QVERIFY(analysis::isGlasgowGraph(QStringLiteral("AnalysisGlasgow")));
    QVERIFY(analysis::isGlasgowGraph(schema::channel[AN_GlasgowIndex].code()));
    QVERIFY(analysis::isGlasgowGraph(schema::channel[AN_GlasgowAdapted].code()));
    QVERIFY(!analysis::isGlasgowGraph(schema::channel[AN_FLScore].code()));
    QVERIFY(!analysis::isGlasgowGraph(QStringLiteral("AnalysisFL")));
}

void GraphMenusTests::testStatisticsBanner()
{
    QVERIFY(Statistics::personBannerHtml(QString()).isEmpty());   // nothing above the figures then

    const QString banner = Statistics::personBannerHtml(QStringLiteral("Name: Smith, John<br>"));
    QVERIFY(banner.contains(QStringLiteral("Name: Smith, John")));
    QVERIFY(banner.contains(QStringLiteral("ALT='person'")));
    QVERIFY(!banner.contains(QStringLiteral("ALT='logo'")));
    QVERIFY(!banner.contains(QObject::tr("Usage Statistics")));
}

void GraphMenusTests::testComputedGraphsLast()
{
    gGraphView view;
    gGraph *flags = new gGraph(QStringLiteral("Flags"), &view, QStringLiteral("Flags"), QStringLiteral("x"), 100);
    gGraph *analysisFlags = new gGraph(QStringLiteral("AnFlags"), &view, QStringLiteral("AnFlags"), QStringLiteral("x"), 100);
    gGraph *fl = new gGraph(QStringLiteral("AnFL"), &view, QStringLiteral("AnFL"), QStringLiteral("x"), 100);
    gGraph *flow = new gGraph(QStringLiteral("Flow"), &view, QStringLiteral("Flow"), QStringLiteral("x"), 100);
    gGraph *glasgow = new gGraph(QStringLiteral("AnGlasgow"), &view, QStringLiteral("AnGlasgow"), QStringLiteral("x"), 100);
    gGraph *leak = new gGraph(QStringLiteral("Leak"), &view, QStringLiteral("Leak"), QStringLiteral("x"), 100);
    analysisFlags->setComputed(true);
    fl->setComputed(true);
    glasgow->setComputed(true);

    view.moveComputedGraphsLast({ QStringLiteral("AnFlags") });

    const QList<gGraph *> expected { flags, analysisFlags, flow, leak, fl, glasgow };
    QCOMPARE(view.size(), expected.size());
    for (int i = 0; i < expected.size(); i++) QCOMPARE(view[i], expected[i]);
}
