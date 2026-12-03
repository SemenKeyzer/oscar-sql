/* Sleep Analysis Overview Charts Header
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef GANALYSISCHARTS_H
#define GANALYSISCHARTS_H

#include <QHash>

#include "Graphs/gSummaryChart.h"
#include "SleepLib/oximetry_summary.h"

namespace analysis { class AnalysisService; }

/*! \class gAnalysisChart
    \brief Overview charts of OSCAR's own sleep analysis (spec §5.2), one bar per night
    from the analysis_daily rows (AnalysisService's cache): no events are loaded.
    */
class gAnalysisChart : public gSummaryChart
{
  public:
    enum Kind {
        Ahi,            //!< the analysis' AHI by event type (the device's in the tooltip)
        Odi,            //!< ODI 4 % with the rest of ODI 3 % on top
        Spo2Ranges,     //!< share of the night below the highest SpO2 threshold, by range
        ProblemZones,   //!< share of the night in problem zones, marked ones apart
        HypoxicBurden,  //!< %·min/h of desaturations linked to breathing events
        FlowLimitation, //!< % of the analysed time with limited breaths
        FlowLimitationMinutes, //!< minutes in flow limitation spans
        Glasgow,        //!< Glasgow Index (DaveSkvn's), the adapted one in the tooltip
        PulseRises,     //!< pulse rises per hour
    };

    explicit gAnalysisChart(Kind kind, analysis::AnalysisService *service);

    using RangeShare = Spo2RangeShare;
    //! Colour of range \a index (0 the highest) of \a count: a colour-blind-safe sequence
    //! from yellow for the mildest range below the highest to dark red for the lowest;
    //! the problem zones use the same colours.
    static QColor rangeColor(int index, int count);
    //! Shares (%) of the recorded time in problem zones: all of them, and the marked ones.
    static QPair<double, double> problemZoneShares(int zoneSeconds, int markedSeconds, int oxiSeconds);
    //! A night's Glasgow Index, original or \a adapted; NaN when it was not computed.
    static double glasgowValue(const AnalysisDailyData &row, bool adapted);
    //! A night's minutes in flow limitation; NaN when flow limitation was not scored.
    static double flMinutesValue(const AnalysisDailyData &row);
    virtual ~gAnalysisChart() {}

    //! Graph code, title and y-axis units of a kind, for the Overview.
    //! The days the chart spans: the CPAP's for the flow-shape kinds, every day otherwise (a sleep
    //! screener's nights have the analysis' AHI too).
    static MachineType machineType(Kind kind);
    static QString code(Kind kind);
    static QString title(Kind kind);
    static QString units(Kind kind);
    //! The target drawn as a dashed line on a kind's chart; 0 for none.
    static float target(Kind kind);
    //! Every line drawn on a kind's chart: the hypoxic burden's grades, else the one target.
    static QList<float> targets(Kind kind);
    //! Every kind, in the Overview's order.
    static QList<Kind> kinds();

    void SetDay(Day *day) override;
    virtual void preCalc();
    virtual void populate(Day *day, int idx);
    virtual void customCalc(Day *day, QVector<SummaryChartSlice> &slices);
    virtual QString tooltipData(Day *day, int idx);
    virtual void afterDraw(QPainter &painter, gGraph &graph, QRectF rect);
    virtual void drawBarOverlay(QPainter &painter, int idx, const QRectF &column, float miny, float ymult);
    virtual float overlayPeak(int idx);
    //! An AHI of 5 on the analysis' AHI, as a line.
    virtual QList<float> targetValues() { return targets(m_kind); }

    virtual Layer *Clone() {
        gAnalysisChart *sc = new gAnalysisChart(m_kind, m_service);
        gSummaryChart::CloneInto(sc);
        return sc;
    }

  private:
    Kind m_kind;
    analysis::AnalysisService *m_service;
    QHash<int, float> m_weight;     //!< hours behind each night's value
    QHash<int, float> m_device;     //!< the device's AHI (Ahi only)
    QHash<int, QString> m_tooltip;
    SummaryCalcItem m_deviceCalc;
    QHash<int, QVector<RangeShare>> m_ranges;   //!< each night's SpO2 ranges (Spo2Ranges only)
    QMap<int, RangeShare> m_rangeTotals;       //!< seconds per range over the shown nights
    qint64 m_rangeSeconds = 0;                  //!< recorded seconds over the shown nights
};

#endif // GANALYSISCHARTS_H
