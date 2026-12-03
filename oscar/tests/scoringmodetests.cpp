#include "Graphs/gDesatFill.h"
/* Scoring Mode Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "scoringmodetests.h"

#include "Graphs/gManualScoringLayer.h"
#include "Graphs/scoringgesture.h"
#include "Graphs/scoringresize.h"
#include "SleepLib/schema.h"
#include "common_gui.h"

using namespace ScoringGesture;

void ScoringModeTests::testDragSelectsInScoringMode()
{
    QCOMPARE(actionFor(true, STR_GRAPH_FlowRate, Qt::LeftButton, true), Action::SelectRange);
}

void ScoringModeTests::testDragZoomsOutsideScoringMode()
{
    QCOMPARE(actionFor(false, STR_GRAPH_FlowRate, Qt::LeftButton, true), Action::None);
    QCOMPARE(actionFor(false, STR_GRAPH_FlowRate, Qt::RightButton, false), Action::None);
}

void ScoringModeTests::testRightClickRequestsMenu()
{
    QCOMPARE(actionFor(true, STR_GRAPH_FlowRate, Qt::RightButton, false), Action::ContextMenu);
    QCOMPARE(actionFor(true, STR_GRAPH_SleepFlags, Qt::RightButton, false), Action::ContextMenu);
    QCOMPARE(actionFor(true, STR_GRAPH_FlowRate, Qt::LeftButton, false), Action::None);   // a plain click zooms as before
    QCOMPARE(actionFor(true, STR_GRAPH_FlowRate, Qt::RightButton, true), Action::None);   // a right drag pans
}

void ScoringModeTests::testOtherGraphsUnaffected()
{
    QCOMPARE(actionFor(true, STR_GRAPH_Pressure, Qt::LeftButton, true), Action::None);
    QCOMPARE(actionFor(true, STR_GRAPH_Pressure, Qt::RightButton, false), Action::None);
    QCOMPARE(actionFor(true, STR_GRAPH_SleepFlags, Qt::LeftButton, true), Action::None);   // ranges only on the flow
}

void ScoringModeTests::testRangeFromPixels()
{
    // 1000 px for 100 s starting at 10 000 ms; dragged right to left, partly outside the plot
    const QPair<qint64, qint64> r = rangeFor(10000, 110000, 1000, 600, 200);
    QCOMPARE(r.first, qint64(30000));
    QCOMPARE(r.second, qint64(70000));
    const QPair<qint64, qint64> clipped = rangeFor(10000, 110000, 1000, -50, 1200);
    QCOMPARE(clipped.first, qint64(10000));
    QCOMPARE(clipped.second, qint64(110000));
}

void ScoringModeTests::initTestCase()
{
    if (CPAP_Obstructive == 0) schema::init();
}

void ScoringModeTests::testLayerItems()
{
    using ManualScoring::EffectiveEvent;
    using ManualScoring::Origin;
    using Item = gManualScoringLayer::Item;
    ManualScoring::Result r;
    r.events = { { CPAP_Obstructive, CPAP_Obstructive, 100000, 12, Origin::Device, 0, false },     // untouched: nothing drawn
                 { CPAP_Hypopnea, CPAP_Hypopnea, 200000, 20, Origin::Added, 1, false },
                 { CPAP_Obstructive, CPAP_Obstructive, 300000, 15, Origin::Removed, 2, false },
                 { CPAP_Obstructive, CPAP_ClearAirway, 400000, 11, Origin::Retyped, 3, false },
                 { CPAP_Hypopnea, CPAP_Hypopnea, 9000000, 20, Origin::Added, 4, false } };      // outside the view
    r.excludedSpans = { { 500000, 600000 } };

    const QList<Item> markers = gManualScoringLayer::items(r, 0, 1000000, true);
    QCOMPARE(markers.size(), 4);
    QCOMPARE(int(markers[0].kind), int(Item::Added));
    QCOMPARE(markers[0].start, qint64(180000));
    QCOMPARE(markers[0].end, qint64(200000));
    QCOMPARE(markers[0].label, QStringLiteral("manual"));
    QCOMPARE(int(markers[1].kind), int(Item::Removed));
    QCOMPARE(int(markers[2].kind), int(Item::Retyped));
    QCOMPARE(markers[2].channel, CPAP_Obstructive);
    QCOMPARE(markers[2].label, QStringLiteral("was %1").arg(schema::channel[CPAP_ClearAirway].label()));
    QCOMPARE(int(markers[3].kind), int(Item::Excluded));
    QCOMPARE(markers[3].start, qint64(500000));

    // the other graphs get only the excluded stretches
    const QList<Item> hatch = gManualScoringLayer::items(r, 0, 1000000, false);
    QCOMPARE(hatch.size(), 1);
    QCOMPARE(int(hatch[0].kind), int(Item::Excluded));

    // «Не артефакт» is drawn on every graph, in a style of its own
    ManualScoring::Result kept = r;
    kept.keptSpans = { { 600000, 650000 } };
    bool found = false;
    for (const Item &it : gManualScoringLayer::items(kept, 0, 1000000, false)) found = found || (it.kind == Item::Kept && it.start == 600000);
    QVERIFY(found);
}

// the event flags and analysis flags graphs always show the whole night (block zoom): the
// layer places the stretch on that range, not on the zoomed one
void ScoringModeTests::testWholeNightGraphsUseWholeRange()
{
    const QPair<qint64, qint64> whole = gManualScoringLayer::drawnRange(true, 1000, 2000, 0, 10000);
    QCOMPARE(whole.first, qint64(0));
    QCOMPARE(whole.second, qint64(10000));
    const QPair<qint64, qint64> zoomed = gManualScoringLayer::drawnRange(false, 1000, 2000, 0, 10000);
    QCOMPARE(zoomed.first, qint64(1000));
    QCOMPARE(zoomed.second, qint64(2000));
}

// zoomed in to 20 minutes or less, the flow graph shows each event as a box: "OA 12.0 s"
void ScoringModeTests::testEventBoxesWhenZoomed()
{
    using ManualScoring::Origin;
    using Item = gManualScoringLayer::Item;
    ManualScoring::Result r;
    r.events = { { CPAP_Obstructive, CPAP_Obstructive, 100000, 12, Origin::Device, 0, false },
                 { CPAP_Hypopnea, CPAP_Hypopnea, 200000, 20, Origin::Added, 1, false },
                 { CPAP_Obstructive, CPAP_ClearAirway, 300000, 15, Origin::Retyped, 2, false },
                 { CPAP_ClearAirway, CPAP_ClearAirway, 400000, 11, Origin::Device, 0, true } };   // excluded: no box
    const QString s = gManualScoringLayer::tr("s");
    // the type at top left, the length at top right, as the doctor's other program shows them
    auto duration = [&](double sec) { return QStringLiteral("%1 %2").arg(QLocale().toString(sec, 'f', 1), s); };

    const QList<Item> boxes = gManualScoringLayer::items(r, 0, 10 * 60000, true, true);
    QCOMPARE(boxes.size(), 3);
    QCOMPARE(int(boxes[0].kind), int(Item::Event));
    QCOMPARE(boxes[0].start, qint64(88000));
    QCOMPARE(boxes[0].label, schema::channel[CPAP_Obstructive].label());
    QCOMPARE(boxes[0].duration, duration(12));
    QCOMPARE(int(boxes[1].kind), int(Item::Added));
    QCOMPARE(boxes[1].label, schema::channel[CPAP_Hypopnea].label() + QStringLiteral(" · ") + gManualScoringLayer::tr("manual"));
    QCOMPARE(boxes[1].duration, duration(20));
    QVERIFY(boxes[2].label.startsWith(schema::channel[CPAP_Obstructive].label()));
    QVERIFY(boxes[2].label.contains(QStringLiteral("was %1").arg(schema::channel[CPAP_ClearAirway].label())));
    QCOMPARE(boxes[2].duration, duration(15));

    // the whole night, or a graph without boxes: no box for the device's own events
    QCOMPARE(gManualScoringLayer::items(r, 0, 9 * 3600000, true, true).size(), 2);
    QCOMPARE(gManualScoringLayer::items(r, 0, 10 * 60000, true, false).size(), 2);
}

// the boxes are a scoring tool: outside scoring mode the flow graph looks as before
void ScoringModeTests::testBoxesOnlyInScoringMode()
{
    QVERIFY(gManualScoringLayer::showsBoxes(true, true, false));
    QVERIFY(!gManualScoringLayer::showsBoxes(true, false, false));   // not scoring
    QVERIFY(!gManualScoringLayer::showsBoxes(false, true, false));   // not the flow graph
    QVERIFY(!gManualScoringLayer::showsBoxes(true, true, true));     // a whole-night graph
}

namespace {
// a 600 px plot over 0–600 s: one pixel is one second
ManualScoring::EffectiveEvent boxEvent(qint64 endS, double durS, ManualScoring::Origin origin = ManualScoring::Origin::Device)
{
    ManualScoring::EffectiveEvent e { CPAP_Obstructive, CPAP_Obstructive, endS * 1000, durS, origin, 0, false, endS * 1000, durS, 0 };
    return e;
}
} // namespace

void ScoringModeTests::testResizeHit()
{
    using ScoringResize::Target;
    ManualScoring::Result r;
    r.events = { boxEvent(600, 12) };   // 588–600 s
    r.excludeEdits = { { 9, 100000, 200000 } };
    Target t = ScoringResize::hit(r, 0, 600000, 600, 600, true);
    QCOMPARE(t.kind, Target::Event);
    QCOMPARE(t.eventIndex, 0);
    QVERIFY(!t.leftEdge);
    QCOMPARE(t.startMs, qint64(588000));
    QCOMPARE(t.endMs, qint64(600000));
    QCOMPARE(ScoringResize::hit(r, 0, 600000, 600, 596, true).kind, Target::Event);   // 4 px away
    QCOMPARE(ScoringResize::hit(r, 0, 600000, 600, 595, true).kind, Target::None);    // 5 px away
    QCOMPARE(ScoringResize::hit(r, 0, 600000, 600, 600, false).kind, Target::None);   // no boxes shown
    t = ScoringResize::hit(r, 0, 600000, 600, 100, false);   // a stretch at any zoom
    QCOMPARE(t.kind, Target::Excluded);
    QCOMPARE(t.editId, qint64(9));
    QVERIFY(t.leftEdge);
}

void ScoringModeTests::testResizeHitTieAndRemoved()
{
    using ScoringResize::Target;
    ManualScoring::Result r;
    r.events = { boxEvent(300, 10, ManualScoring::Origin::Removed) };
    QCOMPARE(ScoringResize::hit(r, 0, 600000, 600, 300, true).kind, Target::None);   // removed: not grabbable
    r.events = { boxEvent(300, 10) };
    r.events[0].excluded = true;
    QCOMPARE(ScoringResize::hit(r, 0, 600000, 600, 300, true).kind, Target::None);   // no box inside a stretch
    r.events = { boxEvent(300, 10) };
    r.excludeEdits = { { 4, 300000, 400000 } };
    QCOMPARE(ScoringResize::hit(r, 0, 600000, 600, 300, true).kind, Target::Event);   // a tie goes to the event
    QCOMPARE(ScoringResize::hit(r, 0, 600000, 600, 302, true).kind, Target::Event);
}

// The CPAP's flow graph grabs the CPAP's event edges only: a screener's event there has no box.
void ScoringModeTests::testResizeHitOwnEventsOnly()
{
    using ScoringResize::Target;
    ManualScoring::Result r;
    r.events = { boxEvent(300, 10), boxEvent(500, 10) };
    r.events[1].screener = true;
    QCOMPARE(ScoringResize::hit(r, 0, 600000, 600, 300, true).eventIndex, 0);
    QCOMPARE(ScoringResize::hit(r, 0, 600000, 600, 500, true).kind, Target::None);   // the screener's
    const Target t = ScoringResize::hit(r, 0, 600000, 600, 500, true, true);       // on the nasal flow
    QCOMPARE(t.kind, Target::Event);
    QCOMPARE(t.eventIndex, 1);
}

void ScoringModeTests::testResizeDragClamp()
{
    ScoringResize::Target right;
    right.kind = ScoringResize::Target::Event;
    right.startMs = 588000;
    right.endMs = 600000;
    QCOMPARE(ScoringResize::dragTo(right, 590000, 0, 3600000), qMakePair(qint64(588000), qint64(590000)));
    QCOMPARE(ScoringResize::dragTo(right, 580000, 0, 3600000), qMakePair(qint64(588000), qint64(589000)));   // 1 s at least
    QCOMPARE(ScoringResize::dragTo(right, 4000000, 0, 3600000), qMakePair(qint64(588000), qint64(3600000)));
    ScoringResize::Target left = right;
    left.leftEdge = true;
    QCOMPARE(ScoringResize::dragTo(left, -50000, 0, 3600000), qMakePair(qint64(0), qint64(600000)));
    QCOMPARE(ScoringResize::dragTo(left, 605000, 0, 3600000), qMakePair(qint64(599000), qint64(600000)));
}


// an event dragged into an excluded stretch keeps its box and its edges, so it can come back out
void ScoringModeTests::testResizedIntoStretchStaysGrabbable()
{
    ManualScoring::Result r;
    r.events = { boxEvent(300, 10) };
    r.events[0].excluded = true;
    r.events[0].resizeEditId = 3;
    QCOMPARE(ScoringResize::hit(r, 0, 600000, 600, 300, true).kind, ScoringResize::Target::Event);
    const QList<gManualScoringLayer::Item> boxes = gManualScoringLayer::items(r, 0, 600000, true, true);
    QCOMPARE(boxes.size(), 1);
    QCOMPARE(int(boxes[0].kind), int(gManualScoringLayer::Item::Event));
}

// a drag that ends after the events were rebuilt does not land on another event
void ScoringModeTests::testStaleTargetIgnored()
{
    ManualScoring::Result r;
    r.events = { boxEvent(600, 12) };
    const ScoringResize::Target t = ScoringResize::hit(r, 0, 600000, 600, 600, true);
    QVERIFY(ScoringResize::stillTargets(r, t));
    r.events = { boxEvent(300, 10) };   // rebuilt: index 0 is now another event
    QVERIFY(!ScoringResize::stillTargets(r, t));
    r.events.clear();
    QVERIFY(!ScoringResize::stillTargets(r, t));
}

// A marked flow limitation stretch is drawn as one item with its length, at any zoom.
void ScoringModeTests::testLengthText()
{
    using L = gManualScoringLayer;
    const QString s = gManualScoringLayer::tr("s");
    QCOMPARE(L::lengthText(12.34), QStringLiteral("%1 %2").arg(QLocale().toString(12.3, 'f', 1), s));
    QCOMPARE(L::lengthText(59.94), QStringLiteral("%1 %2").arg(QLocale().toString(59.9, 'f', 1), s));
    QCOMPARE(L::lengthText(59.96), QStringLiteral("1:00"));   // not "60.0 s"
    QCOMPARE(L::lengthText(60), QStringLiteral("1:00"));
    QCOMPARE(L::lengthText(130.4), QStringLiteral("2:10"));
}

void ScoringModeTests::testMarkedItems()
{
    using Item = gManualScoringLayer::Item;
    ManualScoring::Result r;
    r.markEdits = { { 7, CPAP_ManualFlowLimit, 100000, 230000 } };
    r.flowLimitedSpans = { { 100000, 230000 } };
    int marked = 0;
    for (const Item &it : gManualScoringLayer::items(r, 0, 1000000, true, false, true)) {
        if (it.kind != Item::Marked) continue;
        ++marked;
        QCOMPARE(it.start, qint64(100000));
        QCOMPARE(it.end, qint64(230000));
        QCOMPARE(it.label, QStringLiteral("FL · manual"));
        QCOMPARE(it.duration, QStringLiteral("2:10"));   // on the right, as on other events
    }
    QCOMPARE(marked, 1);
}

// Its edges drag like an excluded stretch's.
void ScoringModeTests::testDragMarkEdge()
{
    using ScoringResize::Target;
    ManualScoring::Result r;
    r.markEdits = { { 7, CPAP_ManualFlowLimit, 100000, 230000 } };
    Target t = ScoringResize::hit(r, 0, 600000, 600, 230, false);
    QCOMPARE(t.kind, Target::Marked);
    QCOMPARE(t.editId, qint64(7));
    QVERIFY(!t.leftEdge);
    QVERIFY(ScoringResize::stillTargets(r, t));
    QCOMPARE(ScoringResize::dragTo(t, 300000, 0, 3600000), qMakePair(qint64(100000), qint64(300000)));
    r.markEdits[0].endMs = 300000;
    QVERIFY(!ScoringResize::stillTargets(r, t));   // moved meanwhile
}

// The marked stretches belong to the flow graph, not to every graph of the day.
void ScoringModeTests::testMarkedOnlyOnFlowGraph()
{
    using Item = gManualScoringLayer::Item;
    ManualScoring::Result r;
    r.flowLimitedSpans = { { 100000, 230000 } };
    for (const Item &it : gManualScoringLayer::items(r, 0, 1000000, true, false, false)) QVERIFY(it.kind != Item::Marked);
}

// A screener's nasal flow is scored like the CPAP's flow, and desaturations on SpO2 (doctor 2026-10-23).
void ScoringModeTests::testNasalFlowScoring()
{
    using ScoringGesture::Action;
    QCOMPARE(ScoringGesture::actionFor(true, QStringLiteral("NasalFlow"), Qt::LeftButton, true), Action::SelectRange);
    QCOMPARE(ScoringGesture::actionFor(true, QStringLiteral("NasalFlow"), Qt::RightButton, false), Action::ContextMenu);
    QCOMPARE(ScoringGesture::actionFor(false, QStringLiteral("NasalFlow"), Qt::LeftButton, true), Action::None);
}

void ScoringModeTests::testLayerShowsItsOwnEvents()
{
    ManualScoring::Result r;
    ManualScoring::EffectiveEvent cpap { CPAP_Obstructive, CPAP_Obstructive, 100000, 10, ManualScoring::Origin::Added, 1, false, 100000, 10, 0 };
    ManualScoring::EffectiveEvent screener = cpap;
    screener.endMs = screener.originalEndMs = 200000;
    screener.screener = true;
    r.events = { cpap, screener };
    using Source = gManualScoringLayer::Source;
    QCOMPARE(gManualScoringLayer::forSource(r, Source::Any).events.size(), 2);
    QCOMPARE(gManualScoringLayer::forSource(r, Source::Cpap).events.size(), 1);
    QVERIFY(!gManualScoringLayer::forSource(r, Source::Cpap).events.first().screener);
    QCOMPARE(gManualScoringLayer::forSource(r, Source::Screener).events.size(), 1);
    QVERIFY(gManualScoringLayer::forSource(r, Source::Screener).events.first().screener);
}

void ScoringModeTests::testDesaturationBurdenShape()
{
    const auto dip = [](qint64) { return 90.0f; };
    const auto shape = gDesatFill::shape(dip, 0, 100000, 50000, 95, 1000);
    QVERIFY(!shape.isEmpty());
    QCOMPARE(shape.first(), QPointF(20000, 95));
    QCOMPARE(shape.last(), QPointF(80000, 95));
    QVERIFY(gDesatFill::shape([](qint64) { return 0.0f; }, 0, 100000, 50000, 95, 1000).isEmpty());
}
