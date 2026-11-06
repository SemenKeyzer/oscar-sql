/* Sleep Analysis Panel Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "analysispaneltests.h"
#include "analysismark.h"

#include <cmath>

#include <QApplication>
#include <QPushButton>
#include <QSignalSpy>
#include <QTreeWidget>
#include <QCheckBox>

#include "analysispanel.h"
#include "analysisprefs.h"
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include "statistics.h"
#include "SleepLib/oximetry_summary.h"
#include "SleepLib/analysis/day_scorer.h"
#include "tests/analysis_synth.h"

using namespace analysis;

namespace {

qint64 at(double seconds) { return synth::kStart + qint64(seconds * 1000); }

DayEvent ev(double from, double to, RespEvent type, float value = 0)
{
    return DayEvent { at(from), at(to), type, 0, value, 0 };
}

// An hour of CPAP with apneas, a hypopnea, device events and an oximeter whose clock
// is two minutes behind (so there is an offset hint).
DayResult cpapNight()
{
    DayInput in;
    CpapSession s;
    s.span = Span { at(0), at(3600), 0 };
    s.analyzed = true;
    s.sampleRateHz = 25;
    s.flScored = true;
    s.flowSeconds = 3600;
    s.unscoreableSeconds = 120;
    in.cpap.append(s);
    in.spo2 = synth::flat(3600, 96);
    in.pulse = synth::flat(3600, 60);
    in.oxiFromSeparateDevice = true;
    const QVector<int> dips { 300, 420, 610, 700, 890, 1100, 1180, 1400, 1520, 1750, 1900, 2150 };
    for (int d : dips) synth::dip(in.spo2, d, 4, 5, 10, 5);
    for (const Desaturation &d : analyzeOximetry(in.spo2, Grid(), OxiParams()).desaturations) {
        const double end = (d.nadirTime - synth::kStart) / 1000.0 + 100;
        in.apneas.append(ev(end - 15, end, RespEvent::ObstructiveApnea));
    }
    in.candidates.append(ev(3000, 3020, RespEvent::Hypopnea, 0.6f));
    in.deviceEvents = { ev(in.apneas[0].start / 1000.0 - synth::kStart / 1000.0, in.apneas[0].end / 1000.0 - synth::kStart / 1000.0,
                           RespEvent::ObstructiveApnea),
                        ev(3300, 3312, RespEvent::Hypopnea) };
    return scoreDay(in, AnalysisParams());
}

DayResult oximetryNight()
{
    DayInput in;
    in.spo2 = synth::flat(3600, 95);
    synth::fill(in.spo2, 1000, 1100, 84);   // a marked problem zone
    in.pulse = synth::flat(3600, 58);
    return scoreDay(in, AnalysisParams());
}

} // namespace

void AnalysisPanelTests::initTestCase()
{
    if (QCoreApplication::instance() == nullptr) {
        static int argc = 1;
        static char appName[] = "test";
        static char *argv[] = { appName, nullptr };
        m_app = new QApplication(argc, argv);
    }
}

void AnalysisPanelTests::cleanupTestCase()
{
    delete m_app;
    m_app = nullptr;
}

void AnalysisPanelTests::testFormatting()
{
    QCOMPARE(AnalysisPanel::duration(125000), QStringLiteral("2m 05s"));
    QCOMPARE(AnalysisPanel::duration(3720000), QStringLiteral("1h 02m"));
    QCOMPARE(AnalysisPanel::offset(120000), QStringLiteral("+0:02:00"));
    QCOMPARE(AnalysisPanel::offset(-5430000), QStringLiteral("-1:30:30"));
}

void AnalysisPanelTests::testSidebarForCpapNight()
{
    const DayResult r = cpapNight();
    QVERIFY(r.hasFlow && r.hasOximetry && r.hasOffsetHint);
    const QString html = AnalysisPanel::sidebarHtml(nullptr, r, QStringLiteral("CMS50F"), { 94, 90 });
    QVERIFY(html.contains(AnalysisPanel::disclaimer().toHtmlEscaped()));
    QVERIFY(html.contains(QStringLiteral("AHI")));
    QVERIFY(html.contains(QStringLiteral("Hypopnea index by rule")));
    // the doctor's layout: the rule line in bold, the three values on the next line, "3%" with no space
    QVERIFY2(html.contains(QStringLiteral("<b>")), qPrintable(html));
    QVERIFY2(html.contains(QStringLiteral("AASM 3% = ")) && html.contains(QStringLiteral(" | CMS 4% = ")), qPrintable(html));
    QVERIFY(!html.contains(QStringLiteral("AASM 3 %")));
    QVERIFY(html.contains(QStringLiteral("href='analysis=differences'")));
    QVERIFY(html.contains(QStringLiteral("below 94 %")));
    QVERIFY(html.contains(QStringLiteral("below 90 %")));
    QVERIFY(html.contains(QStringLiteral("Hypoxic burden index (HBI)")));
    QVERIFY(html.contains(QStringLiteral("linked to breathing events")));   // the old figure, under it
    QVERIFY(html.contains(QStringLiteral("CMS50F")));
    QVERIFY(html.contains(QStringLiteral("href='align=oximeter'")));
    QVERIFY(html.contains(AnalysisPanel::offset(r.offsetHintMs)));
    QVERIFY(html.contains(QStringLiteral("Unscoreable time")));
}

void AnalysisPanelTests::testSidebarForOximetryOnlyNight()
{
    const DayResult r = oximetryNight();
    QVERIFY(!r.hasCpap && r.hasOximetry);
    QCOMPARE(r.oxi.zones.size(), 1);
    const QString html = AnalysisPanel::sidebarHtml(nullptr, r, QStringLiteral("CMS50F"), { 94, 90, 85 });
    QVERIFY(!html.contains(QStringLiteral("AHI")));                    // no CPAP rows ...
    QVERIFY(!html.contains(QStringLiteral("analysis=differences")));   // ... nor comparison
    // the hypoxic burden comes from the oximeter alone (all desaturations), graded as MediOX does
    QVERIFY2(html.contains(QStringLiteral("Hypoxic burden")), qPrintable(html));
    QVERIFY(!html.contains(QStringLiteral("linked to breathing events")));
    // MediOX grades the index of the desaturations of 4 % or more (its sample report)
    const OxiGrade hb = hypoxicBurdenGrade(hypoxicBurden(r.oxi.desaturationArea(4), r.oxi.spo2Seconds));
    QVERIFY(html.contains(oxiGradeHtml(hb)));
    // like the MediOX report: the ODI and the burden index with their grades and scales
    QVERIFY(html.contains(QStringLiteral("Hypoxic burden index (HBI)")));
    QVERIFY(html.contains(oxiGradeScaleHtml(kHypoxicGradeBounds, hb)));
    QVERIFY(html.contains(oxiGradeScaleHtml(kOdiGradeBounds, odiGrade(r.oxi.countDesaturations(4) / (r.oxi.spo2Seconds / 3600.0)))));
    QVERIFY(html.contains(QStringLiteral("all desaturations")));   // OSCAR's own figure from every one, under it
    QVERIFY(!html.contains(ManualMark::pill()));
    DayResult manual = r;   // a desaturation scored by hand: the oximetry carries the mark
    manual.oxi.desaturations.first().manual = true;
    QVERIFY(AnalysisPanel::sidebarHtml(nullptr, manual, QStringLiteral("CMS50F"), { 94, 90, 85 }).contains(ManualMark::pill()));
    QVERIFY(html.contains(QStringLiteral("Hypoxic load (Linz)")));   // the area below 100 % (Parekh 2024 review)
    QVERIFY(html.contains(QStringLiteral("Problem zones")));
    QVERIFY(html.contains(QStringLiteral("below 85 %")));
    // the minutes and % columns keep their place, whatever the numbers (doctor 2026-10-23: "съехала")
    QVERIFY(html.contains(QStringLiteral("<td align=right width=22%>")));
    QVERIFY(html.contains(QStringLiteral("&lt; 85 %")));
    QVERIFY(html.contains(QStringLiteral("Pulse")));
}

void AnalysisPanelTests::testTabListsDifferences()
{
    AnalysisTab tab;
    tab.setResult(cpapNight());
    QTreeWidget *tree = tab.findChild<QTreeWidget *>();
    QVERIFY(tree != nullptr);
    QStringList groups;
    for (int i = 0; i < tree->topLevelItemCount(); ++i) groups << tree->topLevelItem(i)->text(0);
    QVERIFY(groups.filter(QStringLiteral("Device only")).size() == 1);
    QVERIFY(groups.filter(QStringLiteral("Analysis only")).size() == 1);
    QVERIFY(groups.filter(QStringLiteral("Different type")).size() == 1);

    // a click shows the event with a minute around it
    QSignalSpy spy(&tab, &AnalysisTab::showRange);
    QTreeWidgetItem *deviceOnly = nullptr;
    for (int i = 0; i < tree->topLevelItemCount(); ++i) {
        if (tree->topLevelItem(i)->text(0).startsWith(QStringLiteral("Device only"))) deviceOnly = tree->topLevelItem(i);
    }
    QVERIFY(deviceOnly && deviceOnly->childCount() == 1);   // the hypopnea at 3300 s
    emit tree->itemClicked(deviceOnly->child(0), 0);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toLongLong(), at(3300) - 60000);
    QCOMPARE(spy.at(0).at(1).toLongLong(), at(3312) + 60000);

    // a click on a group does nothing
    emit tree->itemClicked(deviceOnly, 0);
    QCOMPARE(spy.count(), 1);

    // the arrow keys move through the list and the graphs follow, as with a click (doctor 2026-10-16)
    tree->setCurrentItem(deviceOnly);
    QCOMPARE(spy.count(), 1);   // a group: nothing to show
    tree->setFocus();
    QTest::keyClick(tree, Qt::Key_Down);
    QCOMPARE(tree->currentItem(), deviceOnly->child(0));
    QCOMPARE(spy.count(), 2);

    tab.setResult(oximetryNight());
    QCOMPARE(tree->topLevelItemCount(), 1);   // the problem zone
    tab.clear();
    QCOMPARE(tree->topLevelItemCount(), 0);
}

// Previous / Next step through the differences from the device in time order, across
// their groups, showing each in the graphs as a click would.
void AnalysisPanelTests::testTabStepsThroughDifferences()
{
    AnalysisTab tab;
    QPushButton *prev = nullptr, *next = nullptr;
    for (QPushButton *b : tab.findChildren<QPushButton *>()) {
        if (b->text().contains(QStringLiteral("Previous"))) prev = b;
        if (b->text().contains(QStringLiteral("Next"))) next = b;
    }
    QVERIFY(prev && next);
    QVERIFY(!next->isEnabled());                       // nothing yet
    tab.setResult(cpapNight());
    QTreeWidget *tree = tab.findChild<QTreeWidget *>();
    int differences = 0;
    for (int i = 0; i < tree->topLevelItemCount(); ++i) {
        const QString title = tree->topLevelItem(i)->text(0);
        if (title.startsWith(QStringLiteral("Device only")) || title.startsWith(QStringLiteral("Analysis only"))
                || title.startsWith(QStringLiteral("Different type"))) {
            differences += tree->topLevelItem(i)->childCount();
        }
    }
    QVERIFY(differences >= 2);
    QVERIFY(next->isEnabled());

    QSignalSpy spy(&tab, &AnalysisTab::showRange);
    QList<qint64> starts;
    for (int i = 0; i < differences; ++i) {
        next->click();
        QCOMPARE(spy.count(), i + 1);
        starts << spy.last().at(0).toLongLong();
        QCOMPARE(tree->currentItem()->data(0, Qt::UserRole).toLongLong() - starts.last() >= 60000, true);
    }
    for (int i = 1; i < starts.size(); ++i) QVERIFY(starts[i - 1] <= starts[i]);   // in time order
    QVERIFY(!next->isEnabled());                       // at the last one
    prev->click();
    QCOMPARE(spy.last().at(0).toLongLong(), starts[differences - 2]);
    QVERIFY(next->isEnabled());

    tab.clear();
    QVERIFY(!prev->isEnabled() && !next->isEnabled());
}

void AnalysisPanelTests::testStatisticsFigures()
{
    // A 1-hour night with 5 obstructive apneas and a 2-hour night with one: the period's
    // index is 6 events over 3 hours, not the mean of 5 and 0.5.
    AnalysisDailyData a, b;
    a.hasFlow = b.hasFlow = true;
    a.flowSeconds = 3600;
    b.flowSeconds = 7200;
    a.nObstructiveApnea = 5;
    b.nObstructiveApnea = 1;
    b.nHypopnea = 3;
    a.flBreaths = 100;
    a.flSeconds = 360;           // 10 % of night a; night b has no flow limitation scored
    a.hasComparison = b.hasComparison = true;
    a.cmpMatched = 4;
    a.cmpDeviceOnly = 1;
    b.cmpAnalysisOnly = 3;
    a.hasOximetry = true;
    a.oxiSeconds = 3600;
    a.nDesat3 = 6;
    a.nDesat4 = 3;
    a.spo2Nadir = 86;
    a.spo2Hist = QVector<int>(51, 0);
    a.spo2Hist[96 - 50] = 3240;
    a.spo2Hist[89 - 50] = 360;   // 10 % below 90
    const QList<AnalysisDailyData> rows { a, b };

    QCOMPARE(analysisFigure(QStringLiteral("oai"), rows), QStringLiteral("2.00"));
    QCOMPARE(analysisFigure(QStringLiteral("ahi"), rows), QStringLiteral("3.00"));
    QCOMPARE(analysisFigure(QStringLiteral("hi"), rows), QStringLiteral("1.00"));
    QCOMPARE(analysisFigure(QStringLiteral("fl"), rows), QStringLiteral("10.00"));
    QCOMPARE(analysisFigure(QStringLiteral("agreement"), rows), QStringLiteral("50.00"));   // 4 of 8
    QCOMPARE(analysisFigure(QStringLiteral("odi3"), rows), QStringLiteral("6.00"));
    QCOMPARE(analysisFigure(QStringLiteral("odi4"), rows), QStringLiteral("3.00"));
    QCOMPARE(analysisFigure(QStringLiteral("below:90"), rows), QStringLiteral("10.00"));
    QCOMPARE(analysisFigure(QStringLiteral("below:97"), rows), QStringLiteral("100.00"));
    QCOMPARE(analysisFigure(QStringLiteral("nadir"), rows), QStringLiteral("86"));
    QCOMPARE(analysisFigure(QStringLiteral("pri"), rows), QStringLiteral("-"));   // no pulse
    QCOMPARE(analysisFigure(QStringLiteral("ahi"), {}), QStringLiteral("-"));
}

// The hypoxic burden needs only the oximeter: every desaturation's area over the time with SpO2,
// on nights with or without CPAP.
void AnalysisPanelTests::testStatisticsHypoxicBurden()
{
    AnalysisDailyData oxiOnly, cpap, noOxi;
    oxiOnly.hasOximetry = cpap.hasOximetry = true;
    oxiOnly.oxiSeconds = 7200;
    oxiOnly.desatArea = 2400;      // 40 %·min
    cpap.hasCpap = cpap.hasFlow = true;
    cpap.flowSeconds = 10800;
    cpap.oxiSeconds = 10800;
    cpap.desatArea = 6000;         // 100 %·min
    cpap.linkedDesatArea = 600;    // not the figure any more
    noOxi.hasFlow = true;
    noOxi.flowSeconds = 3600;
    QCOMPARE(analysisFigureValue(QStringLiteral("hb"), { oxiOnly, cpap, noOxi }), 28.0);   // 140 over 5 h
    QCOMPARE(analysisFigureValue(QStringLiteral("hb"), { oxiOnly }), 20.0);
    QVERIFY(std::isnan(analysisFigureValue(QStringLiteral("hb"), { noOxi })));
}

void AnalysisPanelTests::testStatisticsFigureValues()
{
    // the numbers behind the Statistics figures, for tables that compare them
    AnalysisDailyData a, b;
    a.hasFlow = b.hasFlow = true;
    a.flowSeconds = 3600;
    b.flowSeconds = 7200;
    a.nObstructiveApnea = 5;
    b.nObstructiveApnea = 1;
    a.hasOximetry = true;
    a.oxiSeconds = 3600;
    a.nDesat3 = 6;
    a.spo2Nadir = 86;
    a.spo2Hist = QVector<int>(51, 0);
    a.spo2Hist[96 - 50] = 3240;
    a.spo2Hist[89 - 50] = 360;   // 10 % below 90
    const QList<AnalysisDailyData> rows { a, b };

    QCOMPARE(analysisFigureValue(QStringLiteral("ahi"), rows), 2.0);    // 6 events over 3 hours
    QCOMPARE(analysisFigureValue(QStringLiteral("odi3"), rows), 6.0);
    QCOMPARE(analysisFigureValue(QStringLiteral("below:90"), rows), 10.0);
    QCOMPARE(analysisFigureValue(QStringLiteral("nadir"), rows), 86.0);
    QVERIFY(std::isnan(analysisFigureValue(QStringLiteral("pri"), rows)));   // no pulse
    QVERIFY(std::isnan(analysisFigureValue(QStringLiteral("ahi"), {})));

    // the text figures are these numbers, formatted
    QCOMPARE(analysisFigure(QStringLiteral("ahi"), rows), QStringLiteral("2.00"));
    QCOMPARE(analysisFigure(QStringLiteral("nadir"), rows), QStringLiteral("86"));
    QCOMPARE(analysisFigure(QStringLiteral("pri"), rows), QStringLiteral("-"));
}

void AnalysisPanelTests::testPreferencesPage()
{
    AnalysisPreferencesPage page;
    // a fresh page shows the defaults
    const AnalysisParams defaults;
    QCOMPARE(page.params().flowHash(), defaults.flowHash());
    QCOMPARE(page.params().oxiHash(), defaults.oxiHash());
    QCOMPARE(page.params().dayHash(), defaults.dayHash());

    AnalysisParams p;
    p.enabled = false;
    p.day.rule = HypopneaRule::Cms4;
    p.day.pulseRiseAsArousal = true;
    p.flow.hypopneaReduction = 0.35;   // shown as 35 %
    p.flow.flThreshold = 0.45;
    p.oxi.zoneMinDesats = 5;
    page.load(p, { 92, 88 });
    const AnalysisParams back = page.params();
    QCheckBox *adapted = page.findChild<QCheckBox *>(QStringLiteral("showGlasgowAdapted"));
    QVERIFY(adapted && !page.showGlasgowAdapted());
    page.setShowGlasgowAdapted(true);
    QVERIFY(adapted->isChecked() && page.showGlasgowAdapted());
    // no switch on the page: the analysis always runs, «Анализ OSCAR» shows or hides it (doctor 2026-10-16)
    QVERIFY(!page.findChild<QCheckBox *>(QStringLiteral("analysisEnabled")));
    QCOMPARE(back.enabled, true);
    // «Дополнительно» is shown at once, not behind a check box
    QGroupBox *advanced = page.findChild<QGroupBox *>(QStringLiteral("advancedGroup"));
    QVERIFY(advanced && !advanced->isCheckable());
    QVERIFY(page.findChild<QDoubleSpinBox *>(QStringLiteral("minEventSec"))->isVisibleTo(&page));
    QVERIFY(back.day.rule == HypopneaRule::Cms4);
    QCOMPARE(back.flowHash(), p.flowHash());
    QCOMPARE(back.oxiHash(), p.oxiHash());
    QCOMPARE(back.dayHash(), p.dayHash());
    QCOMPARE(page.spo2Thresholds(), QList<double>({ 92, 88 }));

    // the description follows the selected rule
    QComboBox *rule = page.findChild<QComboBox *>();
    QVERIFY(rule != nullptr);
    rule->setCurrentIndex(rule->findData(int(HypopneaRule::FlowOnly)));
    bool shown = false;
    for (QLabel *label : page.findChildren<QLabel *>()) {
        shown = shown || label->text() == AnalysisPreferencesPage::ruleDescription(HypopneaRule::FlowOnly);
    }
    QVERIFY(shown);
    QVERIFY(page.params().day.rule == HypopneaRule::FlowOnly);

    // thresholds as typed: cleaned up, highest first, at most six
    QLineEdit *thresholds = page.findChild<QLineEdit *>();
    QVERIFY(thresholds != nullptr);
    thresholds->setText(QStringLiteral("85, 94, x, 120, 90, 88, 80, 75, 70"));
    QCOMPARE(page.spo2Thresholds(), QList<double>({ 94, 90, 88, 85, 80, 75 }));
}

// The line under the switch says how many nights the settings on the page would recalculate.
void AnalysisPanelTests::testPreferencesRecalculationNote()
{
    AnalysisPreferencesPage page;
    AnalysisParams p;
    page.load(p, { 90, 88 });
    page.setRecalculationCounter([](const AnalysisParams &c) { return c.flow.minEventSec != AnalysisParams().flow.minEventSec ? 18 : 0; }, true);
    QLabel *note = page.findChild<QLabel *>(QStringLiteral("recalculationNote"));
    QVERIFY(note != nullptr);
    QTRY_COMPARE(note->text(), QStringLiteral("No recalculation needed."));
    QVERIFY(!note->isHidden());

    QDoubleSpinBox *minEvent = nullptr;
    for (QDoubleSpinBox *box : page.findChildren<QDoubleSpinBox *>()) {
        if (box->objectName() == QLatin1String("minEventSec")) minEvent = box;
    }
    QVERIFY(minEvent != nullptr);
    minEvent->setValue(20);
    QTRY_COMPARE(note->text(), QStringLiteral("With these settings 18 night(s) will need recalculation."));

    // off until now (a profile from before): the nights are analysed for the first time
    AnalysisParams off;
    off.enabled = false;
    page.load(off, { 90, 88 });
    page.setRecalculationCounter([](const AnalysisParams &) { return 26; }, false);
    QTRY_COMPARE(note->text(), QStringLiteral("26 night(s) will be analysed."));
}

// What the flow graph marks: each difference from the device with its kind, its span and a
// short label, in time order. Matched events of the same group are no difference.
void AnalysisPanelTests::testDifferenceSpans()
{
    DayResult r;
    r.hasComparison = true;
    r.deviceEvents = { ev(10, 20, RespEvent::ObstructiveApnea), ev(30, 40, RespEvent::Hypopnea),
                       ev(50, 60, RespEvent::ObstructiveApnea), ev(80, 90, RespEvent::ObstructiveApnea) };
    r.analysisEvents = { ev(11, 21, RespEvent::ObstructiveApnea), ev(51, 58, RespEvent::ObstructiveHypopnea),
                         ev(70, 75, RespEvent::Hypopnea), ev(81, 92, RespEvent::CentralApnea) };
    r.match.matched = { { 0, 0 }, { 2, 1 }, { 3, 3 } };   // OA-aOA, OA-aOH (other group), OA-aCA (same group)
    r.match.deviceOnly = { 1 };
    r.match.analysisOnly = { 2 };
    r.match.typeMismatch = 1;

    const QVector<DifferenceSpan> d = AnalysisPanel::differences(r);
    QCOMPARE(d.size(), 3);
    QCOMPARE(int(d[0].kind), int(DifferenceSpan::DeviceOnly));
    QCOMPARE(d[0].start, at(30));
    QCOMPARE(d[0].end, at(40));
    QCOMPARE(d[0].label(), QStringLiteral("H"));
    QCOMPARE(int(d[1].kind), int(DifferenceSpan::DifferentType));
    QCOMPARE(d[1].start, at(50));                      // the union of both events
    QCOMPARE(d[1].end, at(60));
    QCOMPARE(d[1].label(), QStringLiteral("OA \u2194 aOH"));
    QCOMPARE(int(d[2].kind), int(DifferenceSpan::AnalysisOnly));
    QCOMPARE(d[2].start, at(70));
    QCOMPARE(d[2].label(), QStringLiteral("aH"));

    r.hasComparison = false;
    QVERIFY(AnalysisPanel::differences(r).isEmpty());
}

// The flow graph draws the difference the tab is showing stronger: stepping tells it which
// one (its own span, without the context around it), and a problem zone clears it. The
// check box switches the marks on the flow graph on and off.
void AnalysisPanelTests::testTabTellsTheFlowGraphWhichDifference()
{
    AnalysisTab tab;
    const DayResult night = cpapNight();
    tab.setResult(night);
    const QVector<DifferenceSpan> diffs = AnalysisPanel::differences(night);
    QVERIFY(!diffs.isEmpty());
    QSignalSpy shown(&tab, &AnalysisTab::differenceShown);
    tab.stepDifference(1);
    QCOMPARE(shown.count(), 1);
    QCOMPARE(shown.last().at(0).toLongLong(), diffs.first().start);
    QCOMPARE(shown.last().at(1).toLongLong(), diffs.first().end);

    QCheckBox *onFlow = tab.findChild<QCheckBox *>();
    QVERIFY(onFlow != nullptr);
    QVERIFY(onFlow->isChecked());
    QSignalSpy toggled(&tab, &AnalysisTab::showOnFlowChanged);
    onFlow->click();
    QCOMPARE(toggled.count(), 1);
    QCOMPARE(toggled.last().at(0).toBool(), false);
}


void AnalysisPanelTests::testFlowLimitationLine()
{
    DayResult r = cpapNight();
    r.flScored = true;
    r.flowSeconds = 27000;
    r.flFlowSeconds = 27000;   // flow limitation over all of it (a CPAP night)
    r.flSeconds = 6300;
    r.flLongestSeconds = 720;
    r.flBreaths = 1000;
    r.flLimitedBreaths = 310;
    const QString html = AnalysisPanel::sidebarHtml(nullptr, r, QString(), {});
    // one sentence that ties the figures together: the time, its % of the analysed time, the breaths (doctor 2026-10-09)
    QVERIFY2(html.contains(AnalysisPanel::tr("Flow limitation: %1 = %2% of the analysed time, longest run %3; %4% of single breaths look limited")
                               .arg(AnalysisPanel::duration(6300000), QStringLiteral("23.3"), AnalysisPanel::duration(720000), QStringLiteral("31"))),
             qPrintable(html));
}

void AnalysisPanelTests::testGlasgowRows()
{
    DayResult r = cpapNight();
    r.flScored = true;
    r.glasgow.breaths = 1000;
    r.glasgow.flagged[GiFlatTop] = 400;
    r.glasgow.flagged[GiTopHeavy] = 300;
    r.glasgowAdapted.breaths = 1000;
    r.glasgowAdapted.flagged[GiFlatTop] = 150;
    const QString html = AnalysisPanel::sidebarHtml(nullptr, r, QString(), {});
    QVERIFY(html.contains(AnalysisPanel::tr("Glasgow Index")));
    QVERIFY(html.contains(QStringLiteral("0.40")));   // original: flat top only
    // the adapted variant only when asked for (Preferences → Analysis): one index is clearer (doctor 2026-10-09)
    QVERIFY(!html.contains(QStringLiteral("0.15")));
    QVERIFY(!html.contains(AnalysisPanel::tr("adapted")));
    QVERIFY(AnalysisPanel::sidebarHtml(nullptr, r, QString(), {}, true).contains(QStringLiteral("0.15")));
    for (const QString &name : { AnalysisPanel::tr("Skew"), AnalysisPanel::tr("Spike"), AnalysisPanel::tr("Flat top"),
                                 AnalysisPanel::tr("Top heavy (not in the sum)"), AnalysisPanel::tr("Double peak"),
                                 AnalysisPanel::tr("No pause"), AnalysisPanel::tr("Inspiration rate"),
                                 AnalysisPanel::tr("Double inspiration"), AnalysisPanel::tr("Variable amplitude") })
        QVERIFY2(html.contains(name), qPrintable(name));
    QVERIFY(html.contains(AnalysisPanel::tr("Author's classification: 0–0.2 clean breathing, about 3 serious problems. Experimental, not reviewed by physicians.")));
    QVERIFY2(html.contains(AnalysisPanel::tr("some problems")), qPrintable(html));   // 0.40: graded, in colour
    QVERIFY2(html.contains(AnalysisPanel::tr("low flow limitation")), qPrintable(html));   // and by AirwayLab
    QVERIFY(html.contains(AnalysisPanel::tr("AirwayLab classification: below 1.0 low, 1.0–2.0 moderate, above 2.0 significant flow limitation.")));

    // its own block, apart from the figures above it (doctor 2026-11-05)
    QVERIFY(html.contains(QStringLiteral("<p>&nbsp;</p>")));
    QVERIFY(html.indexOf(QStringLiteral("<p>&nbsp;</p>")) < html.indexOf(AnalysisPanel::tr("Glasgow Index")));

    // switched off in Preferences: no block at all
    const QString off = AnalysisPanel::sidebarHtml(nullptr, r, QString(), {}, false, false);
    QVERIFY(!off.contains(AnalysisPanel::tr("Glasgow Index")));
    QVERIFY(!off.contains(QStringLiteral("0.40")));
}

void AnalysisPanelTests::testGlasgowGrades()
{
    QCOMPARE(AnalysisPanel::glasgowGradeWord(0.2), AnalysisPanel::tr("clean"));
    QCOMPARE(AnalysisPanel::glasgowGradeWord(0.21), AnalysisPanel::tr("some problems"));
    QCOMPARE(AnalysisPanel::glasgowGradeWord(2.99), AnalysisPanel::tr("some problems"));
    QCOMPARE(AnalysisPanel::glasgowGradeWord(3.0), AnalysisPanel::tr("serious problems"));

    // the second classification, AirwayLab's (doctor 2026-11-05, item 9): below 1.0, 1.0–2.0, above 2.0
    QCOMPARE(AnalysisPanel::airwayLabGradeWord(0.99), AnalysisPanel::tr("low flow limitation"));
    QCOMPARE(AnalysisPanel::airwayLabGradeWord(1.0), AnalysisPanel::tr("moderate flow limitation"));
    QCOMPARE(AnalysisPanel::airwayLabGradeWord(2.0), AnalysisPanel::tr("moderate flow limitation"));
    QCOMPARE(AnalysisPanel::airwayLabGradeWord(2.01), AnalysisPanel::tr("significant flow limitation"));
}

void AnalysisPanelTests::testTherapyDuration()
{
    QCOMPARE(AnalysisPanel::therapyDuration(6.65), AnalysisPanel::tr("%1 h %2 min").arg(6).arg(39));
    QCOMPARE(AnalysisPanel::therapyDuration(0.5), AnalysisPanel::tr("%1 h %2 min").arg(0).arg(30));
    QCOMPARE(AnalysisPanel::therapyDuration(1.9999), AnalysisPanel::tr("%1 h %2 min").arg(2).arg(0));   // not "1 h 60 min"
}

void AnalysisPanelTests::testGlasgowDash()
{
    DayResult r = cpapNight();
    r.flScored = false;
    r.glasgow = r.glasgowAdapted = GlasgowCounts();
    const QString html = AnalysisPanel::sidebarHtml(nullptr, r, QString(), {});
    QVERIFY(html.contains(AnalysisPanel::tr("Glasgow Index")));
    QVERIFY(html.contains(AnalysisPanel::tr("Flow limitation and cardiogenic oscillations need 10 Hz: not scored.")));
    QVERIFY(!html.contains(AnalysisPanel::tr("Flat top")));
    QVERIFY(html.contains(AnalysisPanel::tr("Not computed: the flow is recorded below 10 Hz.")));
    QVERIFY(!html.contains(AnalysisPanel::tr("Author's classification: 0–0.2 clean breathing, about 3 serious problems. Experimental, not reviewed by physicians.")));
}

void AnalysisPanelTests::testFlowLimitationLineOldStamp()
{
    DayResult r = cpapNight();
    r.flScored = true;
    r.flowSeconds = 27000;
    r.flFlowSeconds = 27000;   // flow limitation over all of it (a CPAP night)
    r.flSeconds = 6300;
    r.flLongestSeconds = 720;
    r.flBreaths = 1000;
    r.flLimitedBreaths = -1;   // not known
    const QString html = AnalysisPanel::sidebarHtml(nullptr, r, QString(), {});
    QVERIFY(html.contains(AnalysisPanel::tr("Flow limitation: %1 = %2% of the analysed time, longest run %3")
                              .arg(AnalysisPanel::duration(6300000), QStringLiteral("23.3"), AnalysisPanel::duration(720000))));
    QVERIFY(!html.contains(QStringLiteral("-0%")));
}

void AnalysisPanelTests::testGlasgowLessReliableBelowTwentyHz()
{
    DayResult r = cpapNight();
    r.flScored = true;
    r.glasgow.breaths = r.glasgowAdapted.breaths = 1000;
    const QString note = AnalysisPanel::tr("Less reliable here: the flow is recorded at %1 Hz, the method was made for 25 Hz.");
    r.flowRateHz = 25;
    QVERIFY(!AnalysisPanel::sidebarHtml(nullptr, r, QString(), {}).contains(note.arg(25)));
    r.flowRateHz = 10;
    QVERIFY(AnalysisPanel::sidebarHtml(nullptr, r, QString(), {}).contains(note.arg(10)));
}

void AnalysisPanelTests::testSidebarTerms()
{
    DayResult r = cpapNight();
    r.flScored = true;
    r.flBreaths = 1000;
    r.flLimitedBreaths = 300;
    r.glasgow.breaths = r.glasgowAdapted.breaths = 1000;
    const QString html = AnalysisPanel::sidebarHtml(nullptr, r, QStringLiteral("CMS50F"), { 90 }, true);   // the adapted index too
    for (const char *key : { "an_ahi", "hypopnea_rule", "agreement", "fl_time", "glasgow", "glasgow_adapted", "gi_skew",
                             "gi_spike", "gi_flattop", "gi_topheavy", "gi_multipeak", "gi_nopause", "gi_inspirrate",
                             "gi_multibreath", "gi_ampvar", "odi3", "hypoxic_burden" }) {
        QVERIFY2(html.contains(QStringLiteral("help:%1'").arg(QLatin1String(key))), key);
    }
}

// Shown but not computed: the Daily analysis section says where to switch the computation on.
void AnalysisPanelTests::testNotComputedHint()
{
    const QString html = AnalysisPanel::notComputedHtml();
    QVERIFY2(html.contains(QStringLiteral("not computed")), qPrintable(html));
    QVERIFY2(html.contains(QStringLiteral("Preferences → Analysis")), qPrintable(html));
}

namespace {

// An hour of oximetry with one fall too fast for the blood.
DayResult nightWithArtifact()
{
    DayInput in;
    in.spo2 = synth::flat(3600, 96);
    synth::fill(in.spo2, 1000, 1010, 90);
    in.pulse = synth::livePulse(3600);
    return scoreDay(in, AnalysisParams());
}

} // namespace

// What the analysis left out is said in the sidebar, with the reasons; nothing when nothing was.
void AnalysisPanelTests::testSidebarShowsExcludedArtifacts()
{
    const DayResult r = nightWithArtifact();
    QCOMPARE(r.oxi.artifacts.size(), 1);
    const QString html = AnalysisPanel::sidebarHtml(nullptr, r, QStringLiteral("CMS50F"), { 94, 90 });
    QVERIFY2(html.contains(QStringLiteral("Excluded as artifact")), qPrintable(html));
    QVERIFY(html.contains(AnalysisPanel::artifactReasonName(OxiArtifactReason::FastFall)));
    QVERIFY(!AnalysisPanel::sidebarHtml(nullptr, oximetryNight(), QStringLiteral("CMS50F"), { 94, 90 })
                 .contains(QStringLiteral("Excluded as artifact")));
}

// The tab lists every artefact, to be looked at (and undone) one by one.
void AnalysisPanelTests::testTabListsArtifacts()
{
    AnalysisTab tab;
    tab.setResult(nightWithArtifact());
    auto *tree = tab.findChild<QTreeWidget *>();
    QVERIFY(tree);
    bool found = false;
    for (int i = 0; i < tree->topLevelItemCount(); ++i) {
        if (tree->topLevelItem(i)->text(0) == QStringLiteral("Oximeter artifacts (1)")) found = true;
    }
    QVERIFY(found);
}

// A sleep screener's night: the analysis' column only (no device to compare), the index named REI,
// the desaturations linked to its breathing events.
void AnalysisPanelTests::testSidebarScreenerNoDeviceColumn()
{
    DayInput in;
    CpapSession s;
    s.span = Span { at(0), at(3600), 0 };
    s.analyzed = true;
    s.cpap = false;
    s.sampleRateHz = 25;
    s.flowSeconds = 3600;
    in.cpap.append(s);
    in.spo2 = synth::flat(3600, 96);
    in.pulse = synth::flat(3600, 60);
    synth::dip(in.spo2, 300, 4, 5, 10, 5);
    for (const Desaturation &d : analyzeOximetry(in.spo2, Grid(), OxiParams()).desaturations) {
        const double end = (d.nadirTime - synth::kStart) / 1000.0 + 100;
        in.apneas.append(ev(end - 15, end, RespEvent::Apnea));
    }
    const DayResult r = scoreDay(in, AnalysisParams());
    QVERIFY(r.screener);
    const QString html = AnalysisPanel::sidebarHtml(nullptr, r, QStringLiteral("RS01"), { 90 });
    QVERIFY2(!html.contains(QStringLiteral(">Device<")), qPrintable(html));
    QVERIFY(html.contains(QStringLiteral("REI")));
    QVERIFY(!html.contains(QStringLiteral("OA &middot; CA")));
    QVERIFY(html.contains(QStringLiteral("linked to breathing events")));
    QVERIFY(html.contains(QStringLiteral("Unexplained desaturations")));
    QVERIFY(!html.contains(QStringLiteral("Agreement with the device")));
    // the linked part sits under the burden it is part of, not under Linz's load
    QVERIFY(html.indexOf(QStringLiteral("linked to breathing events")) < html.indexOf(QStringLiteral("Hypoxic load (Linz)")));
    // a nasal cannula scores no flow limitation or Glasgow: not the sample rate's fault (it is 25 Hz here)
    QVERIFY2(!html.contains(QStringLiteral("below 10 Hz")) && !html.contains(QStringLiteral("need 10 Hz")), qPrintable(html));
    QVERIFY(html.contains(QStringLiteral("not scored from a nasal cannula")));

    const QString cpap = AnalysisPanel::sidebarHtml(nullptr, cpapNight(), QStringLiteral("CMS50F"), { 90 });
    QVERIFY(cpap.contains(QStringLiteral(">Device<")));
    QVERIFY(!cpap.contains(QStringLiteral("REI")));
}
