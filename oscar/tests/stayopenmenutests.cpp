/* Stay-open menu Unit Tests
 *
 * Builds a small menu of tick-box rows the way gGraphView::populateMenu() builds a graph's
 * Plots, Overlays and Dotted Lines sub-menus (a QWidgetAction holding a QCheckBox), opens it
 * and sends it the mouse and key events a user would. Based on the tests of merge request !151.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "stayopenmenutests.h"
#include "Graphs/stayopenmenu.h"

#include <QApplication>
#include <QSignalSpy>

namespace {

/*! \brief Adds a tick-box row to \a menu as gGraphView does. With \a oldWiring the box's
    click triggers the row, as before StayOpenMenu; otherwise StayOpenMenu::reportClicks(). */
QWidgetAction *addRow(QMenu &menu, const QString &text, bool oldWiring)
{
    auto *row = new QWidgetAction(&menu);
    auto *box = new QCheckBox(text, &menu);
    row->setDefaultWidget(box);
    row->setCheckable(true);
    QObject::connect(box, &QCheckBox::toggled, row, &QAction::setChecked);
    if (oldWiring) {
        QObject::connect(box, &QCheckBox::clicked, row, [row]() { row->trigger(); });
    } else {
        StayOpenMenu::reportClicks(box, row, &menu);
    }
    menu.addAction(row);
    return row;
}

//! \brief The tick box of a row made by addRow()
QCheckBox *boxOf(QWidgetAction *row)
{
    return qobject_cast<QCheckBox *>(row->defaultWidget());
}

//! \brief Shows the menu; false if it did not appear
bool openMenu(QMenu &menu)
{
    menu.setMinimumWidth(400);      // room beside each box's text for a click on the row itself
    menu.popup(QPoint(100, 100));
    return QTest::qWaitForWindowExposed(&menu);
}

//! \brief A point on the row's empty right end, which the tick box does not take itself
QPoint besideBox(QMenu &menu, QAction *row)
{
    const QRect rect = menu.actionGeometry(row);
    return QPoint(rect.right() - 5, rect.center().y());
}

//! \brief A point on the tick box's own square, in the box's coordinates
QPoint onBox(QCheckBox *box)
{
    return QPoint(12, box->height() / 2);
}

} // namespace

void StayOpenMenuTests::initTestCase()
{
    static int argc = 1;
    static char appName[] = "test";
    static char *argv[] = { appName, nullptr };
    m_app = new QApplication(argc, argv);
}

void StayOpenMenuTests::cleanupTestCase()
{
    delete m_app;
    m_app = nullptr;
}

// A click on the tick box ticks it, reports the row once and leaves the menu open.
void StayOpenMenuTests::testClickOnBoxKeepsMenuOpen()
{
    {   // the old wiring: the row's trigger() closes the menu
        QMenu plain;
        QWidgetAction *row = addRow(plain, QStringLiteral("Obstructive"), true);
        QVERIFY(openMenu(plain));
        QTest::mouseClick(boxOf(row), Qt::LeftButton, {}, onBox(boxOf(row)));
        QTRY_VERIFY(!plain.isVisible());
    }

    StayOpenMenu menu;
    QWidgetAction *first = addRow(menu, QStringLiteral("Obstructive"), false);
    QWidgetAction *second = addRow(menu, QStringLiteral("Hypopnea"), false);
    QSignalSpy reported(&menu, &QMenu::triggered);
    QVERIFY(openMenu(menu));

    QTest::mouseClick(boxOf(first), Qt::LeftButton, {}, onBox(boxOf(first)));
    QTest::mouseClick(boxOf(second), Qt::LeftButton, {}, onBox(boxOf(second)));
    QTest::qWait(50);

    QVERIFY(menu.isVisible());
    QVERIFY(boxOf(first)->isChecked() && first->isChecked());
    QVERIFY(boxOf(second)->isChecked() && second->isChecked());
    QCOMPARE(reported.count(), 2);
    QCOMPARE(reported.at(0).at(0).value<QAction *>(), first);
    QCOMPARE(reported.at(1).at(0).value<QAction *>(), second);
}

// A click on the row beside the box's text, which the box does not take, ticks it the same way.
void StayOpenMenuTests::testClickBesideBoxKeepsMenuOpen()
{
    {   // a plain QMenu triggers the row itself and closes, leaving the box unticked
        QMenu plain;
        QWidgetAction *row = addRow(plain, QStringLiteral("Obstructive"), true);
        QVERIFY(openMenu(plain));
        QTest::mouseClick(&plain, Qt::LeftButton, {}, besideBox(plain, row));
        QTRY_VERIFY(!plain.isVisible());
    }

    StayOpenMenu menu;
    QWidgetAction *row = addRow(menu, QStringLiteral("Obstructive"), false);
    QSignalSpy reported(&menu, &QMenu::triggered);
    QVERIFY(openMenu(menu));

    QTest::mouseClick(&menu, Qt::LeftButton, {}, besideBox(menu, row));
    QTest::qWait(50);
    QVERIFY(menu.isVisible());
    QVERIFY(boxOf(row)->isChecked());
    QCOMPARE(reported.count(), 1);

    QTest::mouseClick(&menu, Qt::LeftButton, {}, besideBox(menu, row));
    QTest::qWait(50);
    QVERIFY(menu.isVisible());
    QVERIFY(!boxOf(row)->isChecked());
    QCOMPARE(reported.count(), 2);
}

// Enter on the highlighted row ticks it and leaves the menu open.
void StayOpenMenuTests::testEnterKeepsMenuOpen()
{
    {   // a plain QMenu triggers the row and closes
        QMenu plain;
        QWidgetAction *row = addRow(plain, QStringLiteral("Obstructive"), true);
        QVERIFY(openMenu(plain));
        plain.setActiveAction(row);
        QTest::keyClick(&plain, Qt::Key_Return);
        QTRY_VERIFY(!plain.isVisible());
    }

    StayOpenMenu menu;
    QWidgetAction *row = addRow(menu, QStringLiteral("Obstructive"), false);
    QSignalSpy reported(&menu, &QMenu::triggered);
    QVERIFY(openMenu(menu));
    menu.setActiveAction(row);

    QTest::keyClick(&menu, Qt::Key_Return);
    QTest::qWait(50);
    QVERIFY(menu.isVisible());
    QVERIFY(boxOf(row)->isChecked());
    QCOMPARE(reported.count(), 1);

    QTest::keyClick(&menu, Qt::Key_Enter);
    QTest::qWait(50);
    QVERIFY(menu.isVisible());
    QVERIFY(!boxOf(row)->isChecked());
    QCOMPARE(reported.count(), 2);
}

// A checkable row without a tick box widget is ticked, reported once, and the menu stays open.
void StayOpenMenuTests::testPlainCheckableRowKeepsMenuOpen()
{
    {   // a plain QMenu closes
        QMenu plain;
        QAction *row = plain.addAction(QStringLiteral("Obstructive"));
        row->setCheckable(true);
        QVERIFY(openMenu(plain));
        QTest::mouseClick(&plain, Qt::LeftButton, {}, plain.actionGeometry(row).center());
        QTRY_VERIFY(!plain.isVisible());
    }

    StayOpenMenu menu;
    QAction *row = menu.addAction(QStringLiteral("Obstructive"));
    row->setCheckable(true);
    QSignalSpy reported(&menu, &QMenu::triggered);
    QVERIFY(openMenu(menu));

    QTest::mouseClick(&menu, Qt::LeftButton, {}, menu.actionGeometry(row).center());
    QTest::qWait(50);

    QVERIFY(menu.isVisible());
    QVERIFY(row->isChecked());
    QCOMPARE(reported.count(), 1);
}

// A plain item, such as "Hide All Events", is reported and closes the menu as before.
void StayOpenMenuTests::testPlainItemStillCloses()
{
    StayOpenMenu menu;
    addRow(menu, QStringLiteral("Obstructive"), false);
    QAction *plainItem = menu.addAction(QStringLiteral("Hide All Events"));
    QSignalSpy reported(&menu, &QMenu::triggered);
    QVERIFY(openMenu(menu));

    QTest::mouseClick(&menu, Qt::LeftButton, {}, menu.actionGeometry(plainItem).center());

    QTRY_VERIFY(!menu.isVisible());
    QCOMPARE(reported.count(), 1);
    QCOMPARE(reported.at(0).at(0).value<QAction *>(), plainItem);
}

// The release of a button pressed elsewhere (the right button that opened the menu) ticks nothing.
void StayOpenMenuTests::testReleaseWithoutPressDoesNothing()
{
    StayOpenMenu menu;
    QWidgetAction *row = addRow(menu, QStringLiteral("Obstructive"), false);
    QSignalSpy reported(&menu, &QMenu::triggered);
    QVERIFY(openMenu(menu));

    QTest::mouseRelease(&menu, Qt::RightButton, {}, besideBox(menu, row));
    QTest::qWait(50);

    QVERIFY(!boxOf(row)->isChecked());
    QCOMPARE(reported.count(), 0);
}
