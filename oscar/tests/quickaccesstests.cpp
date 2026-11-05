/* Quick Access Panel Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "quickaccesstests.h"

#include <QAction>
#include <QApplication>
#include <QMenu>
#include <QSignalSpy>
#include <QToolButton>

#include "quickaccessbar.h"

namespace {

QAction *tick(QuickAccessBar &bar, const QString &title)
{
    for (QAction *a : bar.settingsMenu()->actions()) {
        if (a->text() == title) return a;
    }
    return nullptr;
}

} // namespace

void QuickAccessTests::initTestCase()
{
    if (!qApp) {
        static int argc = 1;
        static char name[] = "test";
        static char *argv[] = { name, nullptr };
        m_app = new QApplication(argc, argv);
    }
}

void QuickAccessTests::cleanupTestCase()
{
    delete m_app;
    m_app = nullptr;
}

void QuickAccessTests::testChosenShown()
{
    QuickAccessBar bar;
    QAction shot, pdf, print;
    bar.addCommand(QStringLiteral("screenshot"), QStringLiteral("Screenshot"), &shot);
    bar.addCommand(QStringLiteral("pdf"), QStringLiteral("PDF"), &pdf);
    bar.addCommand(QStringLiteral("print"), QStringLiteral("Print"), &print);

    bar.setChosen({ QStringLiteral("pdf") });

    QVERIFY(bar.button(QStringLiteral("screenshot"))->isHidden());
    QVERIFY(!bar.button(QStringLiteral("pdf"))->isHidden());
    QVERIFY(bar.button(QStringLiteral("print"))->isHidden());
    QVERIFY(tick(bar, QStringLiteral("PDF"))->isChecked());
    QVERIFY(!tick(bar, QStringLiteral("Print"))->isChecked());
    QCOMPARE(bar.chosen(), QStringList{ QStringLiteral("pdf") });
}

void QuickAccessTests::testUnknownCommandsIgnored()
{
    QuickAccessBar bar;
    QAction shot;
    bar.addCommand(QStringLiteral("screenshot"), QStringLiteral("Screenshot"), &shot);

    bar.setChosen({ QStringLiteral("gone from an older version"), QStringLiteral("screenshot") });

    QCOMPARE(bar.chosen(), QStringList{ QStringLiteral("screenshot") });
    QVERIFY(bar.button(QStringLiteral("nothing")) == nullptr);
}

void QuickAccessTests::testTickInSettingsMenu()
{
    QuickAccessBar bar;
    QAction shot, pdf;
    bar.addCommand(QStringLiteral("screenshot"), QStringLiteral("Screenshot"), &shot);
    bar.addCommand(QStringLiteral("pdf"), QStringLiteral("PDF"), &pdf);
    bar.setChosen({ QStringLiteral("screenshot") });
    QSignalSpy changed(&bar, &QuickAccessBar::chosenChanged);

    tick(bar, QStringLiteral("PDF"))->trigger();

    QVERIFY(!bar.button(QStringLiteral("pdf"))->isHidden());
    QCOMPARE(bar.chosen(), QStringList({ QStringLiteral("screenshot"), QStringLiteral("pdf") }));   // in the panel's order
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.at(0).at(0).toStringList(), bar.chosen());

    tick(bar, QStringLiteral("Screenshot"))->trigger();
    QVERIFY(bar.button(QStringLiteral("screenshot"))->isHidden());
    QCOMPARE(bar.chosen(), QStringList{ QStringLiteral("pdf") });
}

void QuickAccessTests::testButtonRunsAction()
{
    QuickAccessBar bar;
    QAction shot;
    QSignalSpy triggered(&shot, &QAction::triggered);
    bar.addCommand(QStringLiteral("screenshot"), QStringLiteral("Screenshot"), &shot);

    bar.button(QStringLiteral("screenshot"))->click();

    QCOMPARE(triggered.count(), 1);
}

void QuickAccessTests::testButtonFollowsAction()
{
    QuickAccessBar bar;
    QAction pdf;
    pdf.setEnabled(false);   // no profile open yet
    bar.addCommand(QStringLiteral("pdf"), QStringLiteral("PDF"), &pdf);
    QToolButton *button = bar.button(QStringLiteral("pdf"));
    QVERIFY(!button->isEnabled());

    pdf.setEnabled(true);

    QVERIFY(button->isEnabled());
}

void QuickAccessTests::testMenuCommand()
{
    QuickAccessBar bar;
    QMenu devices;
    bar.addCommand(QStringLiteral("purge"), QStringLiteral("Delete data"), &devices);
    QCOMPARE(bar.button(QStringLiteral("purge"))->menu(), &devices);
    QCOMPARE(bar.button(QStringLiteral("purge"))->popupMode(), QToolButton::InstantPopup);
}

void QuickAccessTests::testDefaults()
{
    // what the doctor asked for: deleting a device's data, a screenshot, the PDF report
    QCOMPARE(QuickAccessBar::defaultCommands(), QStringList({ QStringLiteral("purge"), QStringLiteral("screenshot"), QStringLiteral("pdfReport") }));
}
