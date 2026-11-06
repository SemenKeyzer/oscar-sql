/* Pressure Unit Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "pressureunittests.h"

#include <QApplication>
#include <QDir>
#include <QFile>

#include "SleepLib/appsettings.h"
#include "SleepLib/common.h"
#include "SleepLib/day.h"
#include "SleepLib/profiles.h"
#include "SleepLib/schema.h"
#include "nightsummary.h"
#include "settingscomparison.h"
#include "Graphs/gGraph.h"
#include "Graphs/gGraphView.h"
#include "Graphs/gLineChart.h"
#include "Graphs/gYAxis.h"

void PressureUnitTests::initTestCase()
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
    m_prefPath = QDir::temp().filePath(QStringLiteral("oscar-pressureunit-%1.xml").arg(QCoreApplication::applicationPid()));
    p_pref = new Preferences(QStringLiteral("Preferences"), m_prefPath);
    AppSetting = new AppWideSetting(p_pref);
    InitGraphGlobals();
}

void PressureUnitTests::cleanupTestCase()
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

void PressureUnitTests::cleanup()
{
    setPressureUnit(PU_CmH2O);
}

void PressureUnitTests::testDefaultCmH2O()
{
    QCOMPARE(pressureUnit(), PU_CmH2O);
    QCOMPARE(displayPressure(10.0), 10.0);
    QCOMPARE(pressureUnitLabel(), STR_UNIT_CMH2O);
}

void PressureUnitTests::testHPa()
{
    setPressureUnit(PU_HPa);
    QCOMPARE(pressureUnit(), PU_HPa);
    QVERIFY(qAbs(displayPressure(10.0) - 9.80665) < 1e-9);
    QCOMPARE(pressureUnitLabel(), STR_UNIT_HPA);
    QCOMPARE(STR_UNIT_HPA, QStringLiteral("hPa"));
}

void PressureUnitTests::testChannelUnits()
{
    schema::Channel &pressure = schema::channel[CPAP_Pressure];
    schema::Channel &leak = schema::channel[CPAP_Leak];
    QVERIFY(pressure.isPressure());
    QVERIFY(!leak.isPressure());
    QCOMPARE(pressure.units(), STR_UNIT_CMH2O);
    QCOMPARE(pressure.display(12.0), 12.0);

    setPressureUnit(PU_HPa);
    QCOMPARE(pressure.units(), STR_UNIT_HPA);
    QVERIFY(qAbs(pressure.display(12.0) - 11.76798) < 1e-9);
    QCOMPARE(schema::channel[CPAP_EPAP].units(), STR_UNIT_HPA);
    // a channel in another unit keeps it and its figures
    QCOMPARE(leak.display(24.0), 24.0);
    QVERIFY(leak.units() != STR_UNIT_HPA);
}

void PressureUnitTests::testAxisTicks()
{
    // 4-20 cmH2O is 3.92-19.61 hPa: the ticks fall on round hPa, not on 4.9, 9.8, ...
    QCOMPARE(gYAxis::displayTicks(4, 20, hpa_per_cmh2o, 5), (QVector<double>{5, 10, 15}));
    QCOMPARE(gYAxis::displayTicks(4, 20, hpa_per_cmh2o, 9), (QVector<double>{4, 6, 8, 10, 12, 14, 16, 18}));
    QCOMPARE(gYAxis::displayTicks(0, 2, hpa_per_cmh2o, 4), (QVector<double>{0, 0.5, 1, 1.5}));
    QVERIFY(gYAxis::displayTicks(5, 5, hpa_per_cmh2o, 5).isEmpty());
}

void PressureUnitTests::testGraphScale()
{
    gGraphView view;
    // the view owns its graphs
    gGraph &pressure = *new gGraph(QStringLiteral("PressureTest"), &view, QStringLiteral("Pressure"), QString(), 100);
    pressure.AddLayer(new gLineChart(CPAP_Pressure));
    gGraph &leak = *new gGraph(QStringLiteral("LeakTest"), &view, QStringLiteral("Leak"), QString(), 100);
    leak.AddLayer(new gLineChart(CPAP_Leak));

    QCOMPARE(pressure.yDisplayScale(), 1.0);
    setPressureUnit(PU_HPa);
    QCOMPARE(pressure.yDisplayScale(), hpa_per_cmh2o);
    QCOMPARE(leak.yDisplayScale(), 1.0);
}

void PressureUnitTests::testPressureSettingText()
{
    Day day;
    QCOMPARE(day.validPressure(10), QStringLiteral("10.0"));
    setPressureUnit(PU_HPa);
    QCOMPARE(day.validPressure(10), QStringLiteral("9.8"));
    QCOMPARE(day.validPressure(std::numeric_limits<EventDataType>::max()), QObject::tr("n/a"));
}

void PressureUnitTests::testTherapyTile()
{
    QCOMPARE(NightSummary::therapyText(MODE_APAP, 8, 16), QStringLiteral("APAP 8–16"));
    setPressureUnit(PU_HPa);
    const QLocale l;
    QCOMPARE(NightSummary::therapyText(MODE_APAP, 8, 16), QStringLiteral("APAP %1–%2").arg(l.toString(7.8), l.toString(15.7)));
    QCOMPARE(NightSummary::therapyText(MODE_CPAP, 10, 10), QStringLiteral("CPAP %1").arg(l.toString(9.8)));
}

void PressureUnitTests::testComparisonColumn()
{
    SettingsComparison::Row row;
    row.group.mode = QStringLiteral("APAP");
    row.group.pressure = QStringLiteral("8-16");
    row.group.dates = { QDate(2026, 9, 1) };
    row.values[SettingsComparison::Pressure] = 12;
    const SettingsComparison::Options options;
    QVERIFY(SettingsComparison::html({ row }, options).contains(QStringLiteral("95%, ") + STR_UNIT_CMH2O));
    setPressureUnit(PU_HPa);
    QVERIFY(SettingsComparison::html({ row }, options).contains(QStringLiteral("95%, ") + STR_UNIT_HPA));
}
