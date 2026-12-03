/* Sleep Analysis Oximetry Analyzer Header
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef ANALYSIS_OXI_ANALYZER_H
#define ANALYSIS_OXI_ANALYZER_H

#include <QVector>

#include "analysis_params.h"
#include "signal_utils.h"

namespace analysis {

//! A time span, as OSCAR stores span events: the event's time is \a end, its duration
//! end - start; \a value is an extra quantity (EventList data2).
struct Span {
    qint64 start = 0;
    qint64 end = 0;
    float value = 0;
};

//! A fall of SpO2 from a peak to a nadir and back (spec §3.2.1).
//! Why a stretch of SpO2 was left out of the analysis (spec: oximetry artefacts R1-R7).
enum class OxiArtifactReason { OutOfRange, Spike, FastFall, PulseDisturbed, Frozen, ProbeOnOff, ShortFragment, Manual };

//! A stretch of SpO2 the analysis leaves out.
struct OxiArtifact {
    qint64 start = 0;
    qint64 end = 0;
    OxiArtifactReason reason = OxiArtifactReason::OutOfRange;
};

//! The hypoxic burden counts a desaturation's area only within this many seconds around its nadir.
constexpr int kBurdenWindowSec = 60;

struct Desaturation {
    qint64 start = 0;       //!< first second at least 1 point below the peak
    qint64 nadirTime = 0;
    qint64 end = 0;         //!< first second back near the peak (or 2/3 recovered)
    float peak = 0;
    float nadir = 0;
    double area = 0;        //!< sum of (peak - SpO2) within kBurdenWindowSec around the nadir, %·s
    bool manual = false;    //!< scored by hand on the SpO2 graph
    float depth() const { return peak - nadir; }
};

//! A rise of the pulse rate over its recent baseline (spec §3.2.4).
struct PulseRise {
    qint64 start = 0;
    qint64 end = 0;
    float amplitude = 0;    //!< highest pulse in the rise minus the baseline, bpm
};

//! A stretch of the night worth looking at (spec §3.2.8).
struct ProblemZone {
    qint64 start = 0;
    qint64 end = 0;
    int severity = 1;       //!< 1 moderate, 2 marked
    float minSpo2 = 0;
    int desaturations = 0;  //!< with the nadir inside the zone
    int lowSeconds = 0;     //!< below OxiParams::zoneLowPct
    int criticalSeconds = 0;//!< below OxiParams::zoneCriticalPct
    float meanPulse = kNoData;
    int pulseRises = 0;     //!< ending inside the zone
};

//! SpO2 50-100 % and pulse 30-220 bpm histograms: seconds per integer value.
constexpr int kSpo2HistMin = 50, kSpo2HistMax = 100;
constexpr int kPulseHistMin = 30, kPulseHistMax = 220;

//! Everything the oximetry analysis of one session finds.
struct OxiResult {
    bool hasSpo2 = false;
    bool hasPulse = false;

    QVector<Desaturation> desaturations;
    QVector<Span> cyclic;           //!< runs of desaturations (value: their number)
    QVector<PulseRise> pulseRises;
    QVector<Span> bradycardia;
    QVector<Span> tachycardia;
    QVector<ProblemZone> zones;

    QVector<int> spo2Hist;          //!< [value - kSpo2HistMin], seconds
    QVector<int> pulseHist;         //!< [value - kPulseHistMin], seconds

    int spo2Seconds = 0;
    double spo2Sum = 0;
    float spo2Median = kNoData;
    float spo2Nadir = kNoData;
    int pulseSeconds = 0;
    double pulseSum = 0;
    double pulseSqSum = 0;
    float pulseMin = kNoData;
    float pulseMax = kNoData;

    QVector<OxiArtifact> artifacts; //!< left out of everything below, in time order
    int unmatchedRemovals = 0;      //!< desaturations deleted by hand that the analysis no longer finds

    int countDesaturations(double minDepth) const;
    int artifactSeconds() const;
    //! %·s, of the desaturations at least \a minDepth deep (all by default)
    double desaturationArea(double minDepth = 0) const;
    int cyclicSeconds() const;
    int zoneSeconds(int minSeverity = 1) const;
    int bradySeconds() const;
    int tachySeconds() const;
    //! Seconds of SpO2 below \a threshold (%), from the histogram.
    int spo2SecondsBelow(double threshold) const;
};

//! SpO2 ready for scoring (spec §3.1.3-5): out-of-range values dropped, spikes of
//! >= 10 points that return within 5 s removed, 5 s median, and stretches of data
//! shorter than 60 s (between gaps of >= 10 s) dropped.
//! The stretches of \a spo2Raw that are artefacts (out of range, spikes, too fast a fall,
//! a fall with a disturbed pulse, a frozen signal, the probe going on or off, short
//! fragments), merged: overlapping or touching stretches become one, with the reason of the
//! longest of them (the first reason on a tie). In time order.
//! The user's own calls: stretches marked «Артефакт» (\a exclude, reason Manual) and «Не
//! артефакт» (\a keep: cancels the automatic calls that can be wrong — a fast fall, a disturbed
//! pulse, a frozen signal, the probe — but not out-of-range values, spikes or short fragments).
struct OxiOverrides {
    QVector<Span> exclude;
    QVector<Span> keep;
    QVector<Span> addDesat;        //!< desaturations scored by hand
    QVector<qint64> removeDesat;   //!< the ends of the analysis' desaturations taken out by hand
};
QVector<OxiArtifact> findOxiArtifacts(const Grid &spo2Raw, const Grid &pulseRaw, const OxiOverrides &overrides = OxiOverrides());
//! The desaturations scored by hand: \a o's removed ones taken out of \a desats, each added stretch
//! measured on \a s; an added one replaces the found ones it overlaps (only when it could be measured).
//! Returns how many of \a o's deletions matched no desaturation.
int applyManualDesaturations(QVector<Desaturation> &desats, const Grid &s, const OxiOverrides &o);
//! Sets the seconds \a artifacts cover to no data.
void maskArtifacts(Grid &g, const QVector<OxiArtifact> &artifacts);
//! Leaves \a artifacts out of \a spo2, and those that silence the whole probe (frozen, probe on
//! or off) out of \a pulse too.
void maskOximetry(Grid &spo2, Grid &pulse, const QVector<OxiArtifact> &artifacts);

Grid cleanSpo2(const Grid &raw);
//! The pulse counterpart of cleanSpo2() (no spike rule).
Grid cleanPulse(const Grid &raw);

//! Analyses one session's SpO2 and pulse, both on 1 Hz grids (NaN = no data).
OxiResult analyzeOximetry(const Grid &spo2, const Grid &pulse, const OxiParams &params,
                          const OxiOverrides &overrides = OxiOverrides());

} // namespace analysis

#endif // ANALYSIS_OXI_ANALYZER_H
