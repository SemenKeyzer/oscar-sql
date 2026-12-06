/* Overview settings-change lines
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "gSettingsChangeLines.h"

#include <algorithm>
#include <cmath>

#include <QDateTime>
#include <QPainter>
#include <QTimeZone>

#include "Graphs/gGraph.h"
#include "Graphs/gGraphView.h"
#include "Graphs/gSummaryChart.h"
#include "Graphs/graphtheme.h"
#include "Graphs/overviewbars.h"
#include "SleepLib/appsettings.h"

namespace SettingsChanges {

QVector<QDate> changeDates(QList<QDate> periodStarts)
{
    std::sort(periodStarts.begin(), periodStarts.end());
    periodStarts.erase(std::unique(periodStarts.begin(), periodStarts.end()), periodStarts.end());
    // The earliest period is where the data begins, not a change
    return periodStarts.mid(1);
}

QVector<int> visibleSlots(const QVector<QDate> &changes, const QDate &first, int days)
{
    QVector<int> found;
    if (!first.isValid()) return found;
    for (const QDate &date : changes) {
        const qint64 slot = first.daysTo(date);
        if (slot >= 1 && slot < days) found.append(int(slot));
    }
    return found;
}

double lineTop(double x, const QRectF &plot, const QRectF &button)
{
    if (!button.isValid() || x < button.left() || x > button.right()) return plot.top();
    return qMin(button.bottom() + 2, plot.bottom());
}

} // namespace SettingsChanges

gSettingsChangeLines::gSettingsChangeLines(QSharedPointer<QVector<QDate>> changes)
    : Layer(NoChannel), m_changes(changes)
{
}

bool gSettingsChangeLines::shown(bool printing) const
{
    return !printing && AppSetting->showSettingsChanges() && m_changes && !m_changes->isEmpty();
}

void gSettingsChangeLines::paint(QPainter &painter, gGraph &graph, const QRegion &region)
{
    if (!shown(graph.printing())) return;

    // The first day and the number of days as the charts work them out (gSummaryChart::paint()),
    // so that a line falls between the same two days in every graph
    const QRectF plot = region.boundingRect();
    const QDate first = QDateTime::fromMSecsSinceEpoch(graph.min_x, QTimeZone::systemTimeZone()).date();
    const int days = int(std::ceil(double(graph.max_x - graph.min_x) / 86400000.0));
    const QVector<int> marks = SettingsChanges::visibleSlots(*m_changes, first, days);
    if (marks.isEmpty()) return;

    // The chart painted before this layer, so its Details button (on the day under the mouse)
    // is the one on screen now. Weight, BMI and Feeling have no such button.
    QRectF button;
    if (graph.graphView()) {
        auto *chart = dynamic_cast<gSummaryChart *>(graph.graphView()->findLayer(&graph, LT_Overview));
        if (chart) button = chart->detailsButtonRect();
    }

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, false);
    // A grey that is neither the green day cursor nor the black frame, in light and dark
    painter.setPen(QPen(GraphTheme::ink(QColor(90, 90, 90)), 1, Qt::DashLine));
    for (int slot : marks) {
        const double x = OverviewBars::daySlotEdgeX(plot.left(), plot.width(), days, slot);
        painter.drawLine(QPointF(x, SettingsChanges::lineTop(x, plot, button)), QPointF(x, plot.bottom()));
    }
    painter.restore();
}

Layer *gSettingsChangeLines::Clone()
{
    auto *layer = new gSettingsChangeLines(m_changes);
    Layer::CloneInto(layer);
    return layer;
}
