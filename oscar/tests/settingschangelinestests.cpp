/* Overview settings-change lines Unit Tests
 *
 * Covers the dates the Overview page marks as a change of device settings (every period start
 * but the earliest), which of them fall inside a plot and in which day slot, and that the
 * layer of a cloned graph follows the same list of dates as the original.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "settingschangelinestests.h"
#include "Graphs/gSettingsChangeLines.h"

#include "SleepLib/appsettings.h"
#include "SleepLib/common.h"
#include "SleepLib/preferences.h"
#include "SleepLib/profiles.h"

#include <QScopeGuard>
#include <QTemporaryDir>
#include <memory>

using namespace SettingsChanges;

void SettingsChangeLinesTests::testChangeDatesNeedTwoPeriods()
{
    // No data, or one period: nothing changed
    QVERIFY(changeDates({}).isEmpty());
    QVERIFY(changeDates({QDate(2026, 1, 1)}).isEmpty());
}

void SettingsChangeLinesTests::testChangeDatesDropEarliest()
{
    const QVector<QDate> want = {QDate(2026, 2, 1), QDate(2026, 3, 1)};
    // In date order whatever order they arrive in
    QCOMPARE(changeDates({QDate(2026, 3, 1), QDate(2026, 1, 1), QDate(2026, 2, 1)}), want);
    // A start given twice is one period
    QCOMPARE(changeDates({QDate(2026, 1, 1), QDate(2026, 1, 1), QDate(2026, 2, 1), QDate(2026, 3, 1)}), want);
}

void SettingsChangeLinesTests::testVisibleSlots()
{
    const QVector<QDate> changes = {QDate(2026, 1, 5), QDate(2026, 1, 10), QDate(2026, 1, 20)};
    const QDate first(2026, 1, 5);
    QCOMPARE(visibleSlots(changes, first, 10), QVector<int>({5}));          // slot 0 and slot 15 left out
    QCOMPARE(visibleSlots(changes, first, 16), QVector<int>({5, 15}));
    QCOMPARE(visibleSlots(changes, first, 15), QVector<int>({5}));          // slot == days is off the plot
    // A plot of one day, or of none, has no line between days
    QVERIFY(visibleSlots(changes, first, 1).isEmpty());
    QVERIFY(visibleSlots(changes, first, 0).isEmpty());
    QVERIFY(visibleSlots({}, first, 30).isEmpty());
    QVERIFY(visibleSlots(changes, QDate(), 30).isEmpty());
}

void SettingsChangeLinesTests::testLineStartsBelowDetailsButton()
{
    const QRectF plot(80, 40, 1380, 200);
    const QRectF button(300, 42, 90, 24);       // spans x 300 to 390, bottom at 66
    // No button on show, or the line is beside it: the full height of the plot
    QCOMPARE(lineTop(345.5, plot, QRectF()), 40.0);
    QCOMPARE(lineTop(200.5, plot, button), 40.0);
    QCOMPARE(lineTop(299.5, plot, button), 40.0);
    QCOMPARE(lineTop(390.5, plot, button), 40.0);
    // Under the button: the line starts 2 pixels below it rather than crossing its text
    QCOMPARE(lineTop(345.5, plot, button), 68.0);
    QCOMPARE(lineTop(300.5, plot, button), 68.0);
    QCOMPARE(lineTop(389.5, plot, button), 68.0);
    // A plot shorter than the button leaves no line, not one drawn upwards
    QCOMPARE(lineTop(345.5, QRectF(80, 40, 1380, 20), button), 60.0);
}

void SettingsChangeLinesTests::testCloneSharesDates()
{
    auto dates = QSharedPointer<QVector<QDate>>::create();
    gSettingsChangeLines layer(dates);
    std::unique_ptr<Layer> copy(layer.Clone());
    auto *clone = dynamic_cast<gSettingsChangeLines *>(copy.get());
    QVERIFY(clone);
    // Dates worked out after the clone was made (an import, say) reach it too
    dates->append(QDate(2026, 2, 1));
    QCOMPARE(*clone->m_changes, QVector<QDate>({QDate(2026, 2, 1)}));
    // A layer of lines never makes its graph count as having data
    QVERIFY(layer.isEmpty());
    QVERIFY(clone->isEmpty());
}

void SettingsChangeLinesTests::testShownFollowsSetting()
{
    // Fresh program preferences in a scratch folder, so the default is the one a new user gets
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    Preferences *prevPref = p_pref;
    AppWideSetting *prevAppSetting = AppSetting;
    const QString prevAppData = GetAppData();
    SetAppData(tmp.path(), false);
    p_pref = new Preferences(QStringLiteral("Preferences"));
    p_pref->Open();
    AppSetting = new AppWideSetting(p_pref);
    auto restore = qScopeGuard([&] {
        delete AppSetting;
        AppSetting = prevAppSetting;
        delete p_pref;
        p_pref = prevPref;
        SetAppData(prevAppData, false);
    });

    auto dates = QSharedPointer<QVector<QDate>>::create();
    gSettingsChangeLines layer(dates);
    QVERIFY(AppSetting->showSettingsChanges());     // Show settings changes starts ticked
    QVERIFY(!layer.shown(false));                   // no changes to mark
    dates->append(QDate(2026, 2, 1));
    QVERIFY(layer.shown(false));
    QVERIFY(!layer.shown(true));                    // never on paper

    AppSetting->setShowSettingsChanges(false);
    QVERIFY(!layer.shown(false));
    // The choice belongs to the program, not to a profile, and is read back from its preferences
    QVERIFY(!AppWideSetting(p_pref).showSettingsChanges());
    AppSetting->setShowSettingsChanges(true);
    QVERIFY(layer.shown(false));
}
