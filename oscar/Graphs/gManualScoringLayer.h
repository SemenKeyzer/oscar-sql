/* Drawing the doctor's manual scoring on the Daily graphs
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef GMANUALSCORINGLAYER_H
#define GMANUALSCORINGLAYER_H

#include <QCoreApplication>
#include <QSharedPointer>

#include "Graphs/layer.h"
#include "SleepLib/manual_scoring.h"

class gGraphView;

/*! \class gManualScoringLayer
    \brief Shows the manual scoring of the night: every graph hatches the excluded stretches;
           the flow and event flags graphs also mark the added (dashed), removed (pale, struck
           through) and retyped ("was CA") events.
    */
class gManualScoringLayer : public Layer
{
    Q_DECLARE_TR_FUNCTIONS(gManualScoringLayer)
  public:
    struct Item {
        enum Kind { Added, Removed, Retyped, Excluded, Event, Marked, Kept };   //!< Event: a device event shown as a box; Marked: flow limitation marked by hand; Kept: «Не артефакт»
        Kind kind;
        qint64 start, end;
        ChannelID channel;
        QString label;      //!< the type (and "manual" / "was CA"), drawn at the top left
        QString duration;   //!< zoomed in: the length ("16.0 s"), drawn at the top right
    };

    //! \a result is shared by the layers of all graphs of the day.
    //! \a drawsBoxes: zoomed in to kBoxRangeMs or less, every counted event is a labelled box (flow graph).
    //! Whose events a layer draws: all, the CPAP's (flow rate) or a sleep screener's (nasal flow).
    enum class Source { Any, Cpap, Screener };
    gManualScoringLayer(QSharedPointer<ManualScoring::Result> result, bool drawsMarkers, bool drawsBoxes = false, Source source = Source::Any);
    //! \a result with only the events of \a source.
    void setDesaturations(const QSharedPointer<QVector<analysis::Desaturation>> &desaturations) { m_desaturations = desaturations; }
    static ManualScoring::Result forSource(const ManualScoring::Result &result, Source source);
    static constexpr qint64 kBoxRangeMs = 20 * 60000;
    //! Whether a layer that draws boxes shows them now.
    static bool showsBoxes(bool drawsBoxes, bool scoringMode, bool blockZoom);

    virtual void paint(QPainter &painter, gGraph &w, const QRegion &region) override;

    //! What is drawn for \a result between \a minX and \a maxX: the edited events when
    //! \a markers, and the excluded stretches always.
    static QList<Item> items(const ManualScoring::Result &result, qint64 minX, qint64 maxX, bool markers, bool boxes = false,
                             bool flowGraph = false);
    //! The time range a graph draws: the whole night for a block-zoomed graph (event and analysis
    //! flags), else the zoomed range.
    //! An event's length as drawn on its box.
    static QString lengthText(double seconds);
    static QPair<qint64, qint64> drawnRange(bool blockZoom, qint64 minX, qint64 maxX, qint64 rMinX, qint64 rMaxX);
    //! \a result with the edge \a view is dragging where it is now.
    static ManualScoring::Result withDrag(const ManualScoring::Result &result, const gGraphView &view);

  private:
    QSharedPointer<ManualScoring::Result> m_result;
    QSharedPointer<QVector<analysis::Desaturation>> m_desaturations;
    bool m_markers;
    bool m_boxes;
    Source m_source = Source::Any;
};

#endif // GMANUALSCORINGLAYER_H
