/* Sleep Analysis Oximetry Analyzer Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "oxianalyzertests.h"

#include "SleepLib/analysis/oxi_analyzer.h"
#include "tests/analysis_synth.h"

using namespace analysis;

namespace {

OxiResult analyze(const Grid &spo2, const Grid &pulse = Grid())
{
    return analyzeOximetry(spo2, pulse, OxiParams());
}

int secondsOf(qint64 from, qint64 to) { return int((to - from) / 1000); }

} // namespace

void OxiAnalyzerTests::testSmallDropIsNotDesaturation()
{
    Grid s = synth::flat(600, 96);
    synth::dip(s, 100, 2, 3, 30, 3);
    const OxiResult r = analyze(s);
    QCOMPARE(r.countDesaturations(3), 0);
    QCOMPARE(r.spo2Nadir, 94.0f);
}

void OxiAnalyzerTests::testThreePercentDropCountsForOdi3Only()
{
    Grid s = synth::flat(600, 96);
    synth::dip(s, 100, 3, 3, 20, 3);
    const OxiResult r = analyze(s);
    QCOMPARE(r.desaturations.size(), 1);
    const Desaturation &d = r.desaturations.first();
    QCOMPARE(d.depth(), 3.0f);
    QCOMPARE(r.countDesaturations(3), 1);
    QCOMPARE(r.countDesaturations(4), 0);
    // the fall starts ~101 s, the recovery to 95 % is at ~127 s
    QVERIFY2(qAbs(secondsOf(s.start, d.start) - 101) <= 2, qPrintable(QString::number(secondsOf(s.start, d.start))));
    QVERIFY2(qAbs(secondsOf(s.start, d.end) - 127) <= 2, qPrintable(QString::number(secondsOf(s.start, d.end))));
    QVERIFY(d.area > 0);
}

void OxiAnalyzerTests::testFivePercentDropCountsForBoth()
{
    Grid s = synth::flat(600, 96);
    synth::dip(s, 100, 5, 5, 30, 5);
    const OxiResult r = analyze(s);
    QCOMPARE(r.desaturations.size(), 1);
    QCOMPARE(r.desaturations.first().depth(), 5.0f);
    QCOMPARE(r.countDesaturations(4), 1);
    QVERIFY(r.cyclic.isEmpty());
}

void OxiAnalyzerTests::testSeriesOfDropsIsCyclic()
{
    Grid s = synth::flat(900, 96);
    for (int k = 0; k < 5; ++k) synth::dip(s, 100 + 45 * k, 4, 4, 15, 4);
    const OxiResult r = analyze(s);
    QCOMPARE(r.countDesaturations(3), 5);
    QCOMPARE(r.cyclic.size(), 1);
    QCOMPARE(int(r.cyclic.first().value), 5);
    QCOMPARE(r.cyclic.first().start, r.desaturations.first().start);
    QCOMPARE(r.cyclic.first().end, r.desaturations.last().end);
}

void OxiAnalyzerTests::testSlowDriftIsNotEventButCountsBelow90()
{
    Grid s = synth::flat(1200, 96);
    synth::ramp(s, 300, 900, 96, 89);
    synth::fill(s, 900, 1200, 89);
    const OxiResult r = analyze(s);
    QCOMPARE(r.countDesaturations(3), 0);
    QVERIFY2(r.spo2SecondsBelow(90) >= 300, qPrintable(QString::number(r.spo2SecondsBelow(90))));
    QCOMPARE(r.spo2Nadir, 89.0f);
}

void OxiAnalyzerTests::testSingleSpikeIsIgnored()
{
    Grid s = synth::flat(300, 96);
    s.v[150] = 70;
    const OxiResult r = analyze(s);
    QCOMPARE(r.desaturations.size(), 0);
    QCOMPARE(r.spo2Nadir, 96.0f);
    QCOMPARE(r.spo2Hist[70 - kSpo2HistMin], 0);
}

void OxiAnalyzerTests::testShortSegmentsAreDropped()
{
    // 100 s of data, a 20 s gap, then only 30 s: too short to use.
    Grid s = synth::flat(150, 95);
    synth::fill(s, 100, 120, kNoData);
    const OxiResult r = analyze(s);
    QCOMPARE(r.spo2Seconds, 100);
}

void OxiAnalyzerTests::testTimeBelowThresholdsIsExact()
{
    Grid s = synth::flat(340, 95);
    synth::fill(s, 120, 180, 89);
    synth::fill(s, 180, 220, 84);
    const OxiResult r = analyze(s);
    QCOMPARE(r.spo2Seconds, 340);
    QCOMPARE(r.spo2SecondsBelow(90), 100);
    QCOMPARE(r.spo2SecondsBelow(88), 40);
    QCOMPARE(r.spo2SecondsBelow(85), 40);
    QCOMPARE(r.spo2SecondsBelow(80), 0);
    QCOMPARE(r.spo2SecondsBelow(96), 340);
    QCOMPARE(r.spo2Hist[89 - kSpo2HistMin], 60);
}

void OxiAnalyzerTests::testPulseRiseDetected()
{
    const Grid s = synth::flat(300, 96);
    Grid p = synth::flat(300, 60);
    synth::ramp(p, 120, 125, 60, 70);
    synth::fill(p, 125, 135, 70);
    synth::ramp(p, 135, 140, 70, 60);
    const OxiResult r = analyze(s, p);
    QCOMPARE(r.pulseRises.size(), 1);
    QVERIFY2(qAbs(r.pulseRises.first().amplitude - 10) <= 1, qPrintable(QString::number(r.pulseRises.first().amplitude)));
    QCOMPARE(r.pulseMin, 60.0f);
    QCOMPARE(r.pulseMax, 70.0f);
}

void OxiAnalyzerTests::testSmallPulseRiseIgnored()
{
    const Grid s = synth::flat(300, 96);
    Grid p = synth::flat(300, 60);
    synth::ramp(p, 120, 125, 60, 64);
    synth::fill(p, 125, 135, 64);
    synth::ramp(p, 135, 140, 64, 60);
    QCOMPARE(analyze(s, p).pulseRises.size(), 0);
}

void OxiAnalyzerTests::testBradycardiaSpan()
{
    const Grid s = synth::flat(240, 96);
    Grid p = synth::flat(240, 60);
    synth::fill(p, 100, 140, 35);
    const OxiResult r = analyze(s, p);
    QCOMPARE(r.bradycardia.size(), 1);
    const int len = secondsOf(r.bradycardia.first().start, r.bradycardia.first().end);
    QVERIFY2(len >= 36 && len <= 42, qPrintable(QString::number(len)));
    QVERIFY(r.tachycardia.isEmpty());
}

void OxiAnalyzerTests::testDesaturationSeriesMakesOneZone()
{
    Grid s = synth::flat(1800, 96);
    for (int k = 0; k < 4; ++k) synth::dip(s, 600 + 60 * k, 4, 4, 15, 4);
    const OxiResult r = analyze(s);
    QCOMPARE(r.zones.size(), 1);
    const ProblemZone &z = r.zones.first();
    QCOMPARE(z.severity, 1);
    QCOMPARE(z.desaturations, 4);
    QCOMPARE(z.minSpo2, 92.0f);
    QCOMPARE(z.start, r.desaturations.first().start);
    QCOMPARE(z.end, r.desaturations.last().end);
}

void OxiAnalyzerTests::testNinetySecondsBelow90MakesModerateZone()
{
    Grid s = synth::flat(1800, 96);
    synth::fill(s, 600, 690, 88);
    const OxiResult r = analyze(s);
    QCOMPARE(r.zones.size(), 1);
    const ProblemZone &z = r.zones.first();
    QCOMPARE(z.severity, 1);
    QCOMPARE(z.lowSeconds, 90);
    QVERIFY(secondsOf(z.start, z.end) >= 120);   // widened to the shortest zone
    QVERIFY(z.start <= s.timeAt(600) && z.end >= s.timeAt(690));
}

void OxiAnalyzerTests::testFortySecondsBelow85MakesMarkedZone()
{
    Grid s = synth::flat(1800, 96);
    synth::fill(s, 600, 640, 84);
    const OxiResult r = analyze(s);
    QCOMPARE(r.zones.size(), 1);
    QCOMPARE(r.zones.first().severity, 2);
    QCOMPARE(r.zones.first().criticalSeconds, 40);
    QCOMPARE(r.zoneSeconds(2), r.zoneSeconds(1));
}

void OxiAnalyzerTests::testCloseZonesMerge()
{
    Grid s = synth::flat(2400, 96);
    synth::fill(s, 600, 690, 88);
    synth::fill(s, 750, 840, 88);   // a minute after the first
    const OxiResult r = analyze(s);
    QCOMPARE(r.zones.size(), 1);
    QCOMPARE(r.zones.first().lowSeconds, 180);
}

void OxiAnalyzerTests::testSingleDesaturationMakesNoZone()
{
    Grid s = synth::flat(1800, 96);
    synth::dip(s, 600, 4, 4, 15, 4);
    const OxiResult r = analyze(s);
    QCOMPARE(r.desaturations.size(), 1);
    QVERIFY(r.zones.isEmpty());
}

void OxiAnalyzerTests::testOximetryWithoutPulse()
{
    Grid s = synth::flat(1800, 96);
    synth::fill(s, 600, 640, 84);
    const OxiResult r = analyze(s);
    QVERIFY(r.hasSpo2);
    QVERIFY(!r.hasPulse);
    QCOMPARE(r.zones.size(), 1);
    QVERIFY(!hasData(r.zones.first().meanPulse));
    QCOMPARE(r.pulseSeconds, 0);
}

// The hypoxic burden counts a desaturation's area only in a 60 s window around its nadir (as
// MediOX and Azarbarzin's search window appear to), so a long, shallow sag does not outweigh
// a short deep dip; a short dip keeps all of its area.
void OxiAnalyzerTests::testDesaturationAreaIsWindowed()
{
    Grid longSag = synth::flat(900, 96);
    synth::dip(longSag, 100, 4, 10, 150, 10);   // 4 points down for about 2.5 min
    const OxiResult r = analyze(longSag);
    QCOMPARE(r.desaturations.size(), 1);
    const Desaturation &d = r.desaturations.first();
    QVERIFY2(secondsOf(d.start, d.end) > 120, qPrintable(QString::number(secondsOf(d.start, d.end))));   // the event stays long
    QVERIFY2(d.area <= 4.0 * kBurdenWindowSec + 1e-6, qPrintable(QString::number(d.area)));
    QVERIFY2(d.area > 4.0 * kBurdenWindowSec / 2, qPrintable(QString::number(d.area)));

    Grid shortDip = synth::flat(600, 96);
    synth::dip(shortDip, 100, 5, 5, 20, 5);
    const OxiResult q = analyze(shortDip);
    QCOMPARE(q.desaturations.size(), 1);
    const Desaturation &e = q.desaturations.first();
    QVERIFY2(secondsOf(e.start, e.end) < kBurdenWindowSec, qPrintable(QString::number(secondsOf(e.start, e.end))));
    QVERIFY(e.area > 5.0 * 20);   // at least the hold at full depth
}

namespace {

Grid livePulse(int seconds) { return synth::livePulse(seconds); }

QVector<OxiArtifact> ofReason(const OxiResult &r, OxiArtifactReason reason)
{
    QVector<OxiArtifact> out;
    for (const OxiArtifact &a : r.artifacts) {
        if (a.reason == reason) out.append(a);
    }
    return out;
}

} // namespace

// A fall of 4 points or more within 2 s that comes back within 30 s is the probe, not the blood.
void OxiAnalyzerTests::testFastFallIsArtifact()
{
    Grid s = synth::flat(900, 96);
    synth::fill(s, 300, 310, 91);                       // 96 -> 91 in 1 s, back after 10 s
    const OxiResult r = analyze(s, livePulse(900));
    const QVector<OxiArtifact> a = ofReason(r, OxiArtifactReason::FastFall);
    QCOMPARE(a.size(), 1);
    QVERIFY(secondsOf(s.start, a[0].start) <= 300 && secondsOf(s.start, a[0].end) >= 310);
    QCOMPARE(r.countDesaturations(3), 0);

    Grid slow = synth::flat(900, 96);
    synth::dip(slow, 300, 5, 15, 10, 15);               // the same depth over 15 s: physiological
    const OxiResult q = analyze(slow, livePulse(900));
    QVERIFY(q.artifacts.isEmpty());
    QCOMPARE(q.countDesaturations(3), 1);
}

// A fall that starts with a pulse jump of 30 bpm or more within 2 s is a moving finger.
void OxiAnalyzerTests::testFallWithPulseJumpIsArtifact()
{
    Grid s = synth::flat(900, 96);
    synth::dip(s, 300, 4, 5, 10, 5);
    Grid p = livePulse(900);
    synth::fill(p, 301, 320, 95);                       // 60 -> 95 within 1 s
    const OxiResult r = analyze(s, p);
    QCOMPARE(ofReason(r, OxiArtifactReason::PulseDisturbed).size(), 1);
    QCOMPARE(r.countDesaturations(3), 0);

    Grid calm = livePulse(900);
    synth::ramp(calm, 300, 308, 60, 75);                // 15 bpm over 8 s: an arousal after an apnea
    synth::fill(calm, 308, 330, 75);
    const OxiResult q = analyze(s, calm);
    QVERIFY(ofReason(q, OxiArtifactReason::PulseDisturbed).isEmpty());
    QCOMPARE(q.countDesaturations(3), 1);
}

// Without any pulse there is no pulse to be disturbed.
void OxiAnalyzerTests::testSpo2WithoutPulseHasNoPulseArtifacts()
{
    Grid s = synth::flat(900, 96);
    synth::dip(s, 300, 4, 5, 10, 5);
    synth::dip(s, 500, 5, 6, 12, 6);
    const OxiResult r = analyze(s);
    QVERIFY(ofReason(r, OxiArtifactReason::PulseDisturbed).isEmpty());
    QCOMPARE(r.countDesaturations(3), 2);
}

// SpO2 and pulse both exactly constant for 3 min or more, while the pulse lives elsewhere: frozen.
void OxiAnalyzerTests::testFrozenSignalIsArtifact()
{
    Grid s = synth::flat(1800, 96);
    for (int i = 0; i < 1800; ++i) s.v[i] = (i / 11) % 2 ? 95 : 96;
    synth::fill(s, 600, 840, 95);
    Grid p = livePulse(1800);
    synth::fill(p, 600, 840, 60);
    const QVector<OxiArtifact> a = ofReason(analyze(s, p), OxiArtifactReason::Frozen);
    QCOMPARE(a.size(), 1);
    QCOMPARE(secondsOf(s.start, a[0].start), 600);
    QCOMPARE(secondsOf(s.start, a[0].end), 840);

    Grid steady = synth::flat(1800, 96);                // a steady SpO2 with a living pulse is normal
    QVERIFY(ofReason(analyze(steady, livePulse(1800)), OxiArtifactReason::Frozen).isEmpty());
}

// Putting the probe on: the unsettled start before the first stable minute is left out.
void OxiAnalyzerTests::testProbeOnOffTrimmed()
{
    Grid s = synth::flat(1800, 96);
    for (int i = 0; i < 90; ++i) s.v[i] = (i % 3) ? 99 : 80 + (i % 5);
    const QVector<OxiArtifact> a = ofReason(analyze(s, livePulse(1800)), OxiArtifactReason::ProbeOnOff);
    QCOMPARE(a.size(), 1);
    QCOMPARE(secondsOf(s.start, a[0].start), 0);
    QVERIFY2(qAbs(secondsOf(s.start, a[0].end) - 90) <= 2, qPrintable(QString::number(secondsOf(s.start, a[0].end))));
}

// A record that never settles loses at most 5 min at each end, never the whole of it.
void OxiAnalyzerTests::testProbeOnOffAtMostFiveMinutes()
{
    Grid s = synth::flat(1200, 96);
    for (int i = 0; i < 1200; ++i) s.v[i] = 92 + qAbs(i % 10 - 5);   // a slow 92-97 saw, 1 point a second
    const QVector<OxiArtifact> a = ofReason(analyze(s, livePulse(1200)), OxiArtifactReason::ProbeOnOff);
    QCOMPARE(a.size(), 2);
    QCOMPARE(secondsOf(a[0].start, a[0].end), 300);
    QCOMPARE(secondsOf(a[1].start, a[1].end), 300);
    QCOMPARE(secondsOf(s.start, a[1].end), 1200);
}

// The cleaning OSCAR always did is now reported too.
void OxiAnalyzerTests::testBasicCleaningIsReported()
{
    Grid s = synth::flat(900, 96);
    synth::fill(s, 300, 302, 40);                       // below the valid range
    synth::fill(s, 500, 502, 84);                       // a 12-point spike back within 3 s
    const OxiResult r = analyze(s, livePulse(900));
    QCOMPARE(ofReason(r, OxiArtifactReason::OutOfRange).size(), 1);
    QCOMPARE(ofReason(r, OxiArtifactReason::Spike).size(), 1);
    QVERIFY(r.artifactSeconds() >= 4);
}

// What an artefact covers is not counted: the recorded time and the histogram leave it out.
void OxiAnalyzerTests::testArtifactsLeaveTheFigures()
{
    Grid s = synth::flat(900, 96);
    synth::fill(s, 300, 310, 91);
    const OxiResult r = analyze(s, livePulse(900));
    QVERIFY(r.artifactSeconds() > 0);
    QCOMPARE(r.spo2Seconds, 900 - r.artifactSeconds());
    QCOMPARE(r.spo2Hist[91 - kSpo2HistMin], 0);
}

namespace {

Span seconds(const Grid &g, int from, int to) { return Span { g.timeAt(from), g.timeAt(to), 0 }; }

} // namespace

// «Артефакт» by hand: whatever lies in the stretch is left out, even a real desaturation.
void OxiAnalyzerTests::testManualExcludeRemovesDesaturation()
{
    Grid s = synth::flat(900, 96);
    synth::dip(s, 300, 5, 5, 10, 5);
    QCOMPARE(analyze(s, livePulse(900)).countDesaturations(3), 1);
    OxiOverrides o;
    o.exclude.append(seconds(s, 290, 330));
    const OxiResult r = analyzeOximetry(s, livePulse(900), OxiParams(), o);
    QCOMPARE(r.countDesaturations(3), 0);
    QCOMPARE(ofReason(r, OxiArtifactReason::Manual).size(), 1);
}

// «Не артефакт»: an automatic call inside the stretch is cancelled and the seconds count again.
void OxiAnalyzerTests::testKeepCancelsAutomaticArtifact()
{
    Grid s = synth::flat(900, 96);
    synth::fill(s, 300, 310, 91);
    OxiOverrides o;
    o.keep.append(seconds(s, 280, 320));
    const OxiResult r = analyzeOximetry(s, livePulse(900), OxiParams(), o);
    QVERIFY(r.artifacts.isEmpty());
    QCOMPARE(r.spo2Seconds, 900);
}

// A spike is not a value at all: «Не артефакт» does not bring it back.
void OxiAnalyzerTests::testKeepDoesNotCancelSpike()
{
    Grid s = synth::flat(900, 96);
    synth::fill(s, 500, 502, 84);
    OxiOverrides o;
    o.keep.append(seconds(s, 490, 520));
    QCOMPARE(ofReason(analyzeOximetry(s, livePulse(900), OxiParams(), o), OxiArtifactReason::Spike).size(), 1);
}

// O2Ring / ViHealth record every 4 s: a held 4-point step is a real fall of 1 %/s, not the probe;
// a 4 s pulse step is no sudden jump either.
void OxiAnalyzerTests::testFourSecondDataHasNoFastFall()
{
    Grid s = synth::flat(1800, 96);
    for (int i = 0; i < 1800; ++i) s.v[i] = (i / 4) % 2 ? 95 : 96;   // changes only every 4 s
    synth::fill(s, 300, 316, 91);                                     // a 5-point fall, held 16 s
    Grid p = synth::flat(1800, 60);
    for (int i = 0; i < 1800; ++i) p.v[i] = (i / 4) % 2 ? 61 : 60;
    synth::fill(p, 300, 304, 64);
    synth::fill(p, 304, 308, 72);                                     // +12 bpm in 4 s
    const OxiResult r = analyze(s, p);
    QVERIFY(ofReason(r, OxiArtifactReason::FastFall).isEmpty());
    QVERIFY(ofReason(r, OxiArtifactReason::PulseDisturbed).isEmpty());
    QCOMPARE(r.countDesaturations(3), 1);
}

// A pulse recorded for only part of the night: SpO2 falls where there is no pulse at all are not
// "a lost pulse"; a short dropout inside the recorded pulse is.
void OxiAnalyzerTests::testPulseGapOnlyInsideRecordedPulse()
{
    Grid s = synth::flat(1800, 96);
    synth::dip(s, 300, 4, 5, 10, 5);
    synth::dip(s, 1300, 4, 5, 10, 5);
    Grid p = synth::livePulse(1800);
    synth::fill(p, 302, 305, kNoData);         // a 3 s dropout as the first fall starts
    synth::fill(p, 1000, 1800, kNoData);       // no pulse recorded in the second half
    const QVector<OxiArtifact> a = ofReason(analyze(s, p), OxiArtifactReason::PulseDisturbed);
    QCOMPARE(a.size(), 1);
    QVERIFY(secondsOf(s.start, a[0].start) < 400);
}

// The probe rule trims the ends of a recording, not both sides of every short dropout.
void OxiAnalyzerTests::testProbeTrimOnlyAtRecordingEdges()
{
    Grid s = synth::flat(3600, 96);
    for (int i = 800; i < 1100; ++i) s.v[i] = 92 + qAbs(i % 10 - 5);   // 5 min that never settle ...
    synth::fill(s, 950, 965, kNoData);                                 // ... with a 15 s dropout
    QVERIFY(ofReason(analyze(s, synth::livePulse(3600)), OxiArtifactReason::ProbeOnOff).isEmpty());

    synth::fill(s, 950, 1550, kNoData);                                // a 10 min break: a new recording
    QVERIFY(!ofReason(analyze(s, synth::livePulse(3600)), OxiArtifactReason::ProbeOnOff).isEmpty());
}

// A disturbed fall ends where the desaturation detector would end it (2/3 recovered), not 2 min later.
void OxiAnalyzerTests::testDisturbedFallEndsAtRecovery()
{
    Grid s = synth::flat(1800, 96);
    synth::ramp(s, 300, 305, 96, 90);
    synth::fill(s, 305, 315, 90);
    synth::fill(s, 315, 600, 94);              // back to 94 only: 2/3 of the way
    Grid p = synth::livePulse(1800);
    synth::fill(p, 301, 320, 95);              // the pulse jumps as it falls
    const QVector<OxiArtifact> a = ofReason(analyze(s, p), OxiArtifactReason::PulseDisturbed);
    QCOMPARE(a.size(), 1);
    QVERIFY2(secondsOf(s.start, a[0].end) <= 320, qPrintable(QString::number(secondsOf(s.start, a[0].end))));
}

// Desaturations scored by hand (doctor 2026-10-23): one the analysis found deleted, one it missed
// added (its peak from the 30 s before, its nadir inside); a found one under an added one gives way;
// «Артефакт» wins over an added one.
void OxiAnalyzerTests::testManualDesaturations()
{
    Grid s = synth::flat(1800, 96);
    synth::dip(s, 300, 5, 10, 10, 10);    // found: 96 → 91
    synth::dip(s, 900, 2, 10, 20, 10);    // too shallow to be found: 96 → 94
    synth::dip(s, 1400, 5, 10, 10, 10);   // found
    const OxiResult plain = analyzeOximetry(s, livePulse(1800), OxiParams());
    QCOMPARE(plain.countDesaturations(3), 2);
    const qint64 firstEnd = plain.desaturations.first().end;

    OxiOverrides o;
    o.removeDesat.append(firstEnd + 1000);                  // within 2 s
    o.addDesat.append(seconds(s, 895, 935));
    const OxiResult r = analyzeOximetry(s, livePulse(1800), OxiParams(), o);
    QCOMPARE(r.desaturations.size(), 2);                     // the 1400 one and the added one
    QCOMPARE(r.unmatchedRemovals, 0);

    // a deletion the analysis no longer has a desaturation for (analysed again) is counted, not silent
    OxiOverrides stale;
    stale.removeDesat.append(s.timeAt(600));
    QCOMPARE(analyzeOximetry(s, livePulse(1800), OxiParams(), stale).unmatchedRemovals, 1);
    const Desaturation *added = nullptr;
    for (const Desaturation &d : r.desaturations) {
        if (d.manual) added = &d;
    }
    QVERIFY(added);
    QCOMPARE(added->start, s.timeAt(895));
    QCOMPARE(added->end, s.timeAt(935));
    QCOMPARE(added->peak, 96.0f);
    QCOMPARE(added->nadir, 94.0f);
    QVERIFY(added->area > 0);
    QCOMPARE(r.countDesaturations(3), 1);   // a 2 % dip added by hand: in the area, not in ODI 3 %
    QVERIFY(r.desaturationArea() > plain.desaturationArea() - plain.desaturations.first().area);

    // an added one over a found one: the found one gives way
    OxiOverrides over;
    over.addDesat.append(seconds(s, 1395, 1440));
    const OxiResult r2 = analyzeOximetry(s, livePulse(1800), OxiParams(), over);
    QCOMPARE(r2.desaturations.size(), 2);
    int manual = 0;
    for (const Desaturation &d : r2.desaturations) manual += d.manual ? 1 : 0;
    QCOMPARE(manual, 1);

    // a stretch with no SpO2 at all gives no desaturation, and takes none away (review 2026-10-24)
    Grid gap = synth::flat(1800, 96);
    for (int k = 1418; k <= 1423; ++k) gap.v[k] = NAN;
    QVector<Desaturation> kept { r.desaturations.first() };
    kept.first().start = s.timeAt(1400);
    kept.first().end = s.timeAt(1430);
    kept.first().manual = false;
    OxiOverrides noData;
    noData.addDesat.append(seconds(s, 1418, 1423));
    applyManualDesaturations(kept, gap, noData);
    QCOMPARE(kept.size(), 1);
    QVERIFY(!kept.first().manual);

    // «Артефакт» over the same seconds: no SpO2 there, nothing added
    OxiOverrides art;
    art.addDesat.append(seconds(s, 895, 935));
    art.exclude.append(seconds(s, 880, 950));
    QCOMPARE(analyzeOximetry(s, livePulse(1800), OxiParams(), art).desaturations.size(), 2);
}
