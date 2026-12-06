/* Overview settings-change lines
 *
 * A graph layer that draws a dashed vertical line between two days of an Overview graph
 * wherever the device settings changed, and the calculations behind it.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef GSETTINGSCHANGELINES_H
#define GSETTINGSCHANGELINES_H

#include <QDate>
#include <QList>
#include <QRectF>
#include <QSharedPointer>
#include <QVector>

#include "Graphs/layer.h"

/*! \namespace SettingsChanges
    \brief Which days start a new period of device settings, and where they fall in a plot */
namespace SettingsChanges {

/*! \brief The dates on which the device settings changed
    \param periodStarts First night of each settings period, in any order: the start dates of
           the Statistics page's "Changes to Device Settings" rows (Statistics::settingsPeriods())
    \returns The starts in date order without duplicates and without the earliest, which begins
             the data rather than changing anything */
QVector<QDate> changeDates(QList<QDate> periodStarts);

/*! \brief The day slots of the changes that a plot shows
    \param changes Change dates, as changeDates() gives them
    \param first The day in the plot's first slot
    \param days Number of day slots across the plot
    \returns Slots counted from 0 at \a first, in ascending order. Only slots 1 to \a days - 1:
             a line at slot 0 would lie on the plot's left axis */
QVector<int> visibleSlots(const QVector<QDate> &changes, const QDate &first, int days);

/*! \brief Where a line at \a x starts, so that it does not cross the chart's Details button
    \param x Position of the line
    \param plot The plot the line runs down
    \param button The Details button as last drawn (gSummaryChart::detailsButtonRect()); empty
           when none is on show
    \returns The top of \a plot, or 2 pixels below \a button when the line would pass through
             it, and never below the bottom of \a plot */
double lineTop(double x, const QRectF &plot, const QRectF &button);

} // namespace SettingsChanges

/*! \class gSettingsChangeLines
    \brief Draws a dashed vertical line at the left edge of each day that starts a new period of
    device settings (GitLab #117)

    The Overview page adds one to each of its graphs, after the chart layer so that the lines
    are over the bars, and shares one list of dates among them. Nothing is drawn on paper. The
    layer has no data of its own: it reports itself empty, so it takes no part in the graph's
    date range or in whether the graph counts as empty. */
class gSettingsChangeLines : public Layer
{
#ifdef UNITTEST_MODE
    friend class SettingsChangeLinesTests;
#endif
public:
    //! \param changes The change dates, shared with the page that keeps them up to date
    explicit gSettingsChangeLines(QSharedPointer<QVector<QDate>> changes);

    /*! \brief Draws the lines of the changes that fall inside the dates \a graph shows, in the
        plot \a region. A line under the chart's Details button starts below it. */
    void paint(QPainter &painter, gGraph &graph, const QRegion &region) override;

    //! \brief Always empty: the lines mark the other layers' data
    bool isEmpty() override { return true; }

    //! \brief A copy for a cloned or popped-out graph, drawing from the same list of dates
    Layer *Clone() override;

private:
    /*! \brief Whether there is anything to draw: the lines are turned on (Show settings changes
        in the graph menu), there are changes to mark, and the graph is not being printed
        \param printing The graph is being drawn for paper (gGraph::printing()) */
    bool shown(bool printing) const;

    QSharedPointer<QVector<QDate>> m_changes;
};

#endif // GSETTINGSCHANGELINES_H
