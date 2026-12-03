#include "graphmenustests.h"
#include "Graphs/stayopenmenu.h"
#include <QApplication>
#include <QSignalSpy>

namespace {
void clickAt(QMenu &menu, const QPoint &pos)
{
    QTest::mouseClick(&menu, Qt::LeftButton, Qt::NoModifier, pos);
}
}

void GraphMenusTests::initTestCase()
{
    if (!QCoreApplication::instance()) {
        static int argc = 1;
        static char name[] = "test";
        static char *argv[] = {name, nullptr};
        m_app = new QApplication(argc, argv);
    }
}

void GraphMenusTests::cleanupTestCase()
{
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
