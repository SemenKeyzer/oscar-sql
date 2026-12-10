/* gFlagsLine Implementation
 *
 * Copyright (c) 2011-2018 Mark Watkins 
 * Copyright (c) 2019-2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#define TEST_MACROS_ENABLEDoff
#include <test_macros.h>
#define BAR_TITLE_BAR_DEBUGoff


#include <cmath>
#include <QVector>
#include "SleepLib/profiles.h"
#include "gFlagsLine.h"
#include "gYAxis.h"
#include "graphcard.h"
#include "graphtheme.h"

gLabelArea::gLabelArea(Layer * layer, bool unitsTooltip)
    : gSpacer(20)
{
    m_layertype = LT_Spacer;
    m_mainlayer = layer;
    m_unitsTooltip = unitsTooltip;
}
bool gLabelArea::mouseMoveEvent(QMouseEvent *event, gGraph *graph)
{
    bool handled = false;
    if (m_mainlayer) {
        handled = m_mainlayer->mouseMoveEvent(event, graph);
    }

    // Like gYAxis::mouseMoveEvent(), but without its double-click scaling hint: the main
    // layer scales its own axis and double clicking here does nothing.
    if (m_unitsTooltip && graph && AppSetting->graphTooltips() && !graph->units().isEmpty()) {
        const QPointF pos = event->position();
        graph->ToolTip(graph->units(), static_cast<int>(pos.x()) + 10,
                       static_cast<int>(pos.y()) + 10, TT_AlignLeft);
    }

    return handled;
}
int gLabelArea::minimumWidth()
{
    return gYAxis::Margin;
}



gFlagsGroup::gFlagsGroup()
{
    m_barh = 0;
    m_empty = true;
}
gFlagsGroup::~gFlagsGroup()
{
    delete_flag_lines();
}

qint64 gFlagsGroup::Minx()
{
    if (m_day) {
        return m_day->first();
    }

    return 0;
}
qint64 gFlagsGroup::Maxx()
{
    if (m_day) {
        return m_day->last();
    }

    return 0;
}
void gFlagsGroup::SetDay(Day *d)
{
    LayerGroup::SetDay(d);
    int cnt = 0;

    if (!d) {
        m_empty = true;
        return;
    }

    m_sessions = d->getSessions(MT_CPAP);

    quint32 z = schema::FLAG | schema::SPAN | schema::MINOR_FLAG;
    if (p_profile->general->showUnknownFlags()) z |= schema::UNKNOWN;
    availableChans = d->getSortedMachineChannels(z);

    m_rebuild_cpap = !m_sessions.isEmpty() && (availableChans.size() == 0);

    if (m_rebuild_cpap) {
        QHash<ChannelID, schema::Channel *> chans;

        for (const auto & sess : m_day->sessions) {
            for (auto it=sess->eventlist.begin(), end=sess->eventlist.end(); it != end; ++it) {
                ChannelID code = it.key();
                if (chans.contains(code)) continue;

                schema::Channel * chan = &schema::channel[code];

                if (chan->type() == schema::FLAG) {
                    availableChans.push_back(code);
                } else if (chan->type() == schema::MINOR_FLAG) {
                    availableChans.push_back(code);
                } else if (chan->type() == schema::SPAN) {
                    availableChans.push_back(code);
                } else if (chan->type() == schema::UNKNOWN) {
                    availableChans.push_back(code);
                }
            }
        }
        availableChans = chans.keys();
    }

    delete_flag_lines();
    lvisible.clear();
    for (const auto code : availableChans) {
        gFlagsLine * fl = new gFlagsLine(code);
        fl->SetDay(d);
        lvisible.push_back(fl);
    }


    cnt = lvisible.size();
    m_empty = (cnt == 0);

    if (m_empty && !m_sessions.isEmpty()) {
        if (d) {
            m_empty = !d->hasEvents();
        }
    }

    m_barh = 0;
}

bool gFlagsGroup::isEmpty()
{
    if (m_day && !m_sessions.isEmpty()) {
        if (m_day->hasEnabledSessions() && m_day->hasEvents())
            return false;
    }
    return true;
}

void gFlagsGroup::refreshConfiguration(gGraph* graph)
{
    int numOn=0;
    for (const auto & flagsline : lvisible) {
        if (schema::channel[flagsline->code()].enabled()) numOn++;
    }
    if (numOn==0) numOn=1;  // always have an area showing in graph.
    float barHeight = QFontMetrics(*defaultfont).capHeight() + QFontMetrics(*defaultfont).descent() ;
    int height (barHeight * numOn);
    height += sessionBarHeight();
    setMinimumHeight (height);
    if (graph->height()<height) graph->setHeight (height);
}

int  gFlagsGroup::sessionBarHeight() {
     static const int m_sessionHeight = 7;
     return (m_sessions.size()>1 ) ? m_sessionHeight : 0;
};

void gFlagsGroup::paint(QPainter &painter, gGraph &g, const QRegion &region)
{
    if (!m_visible) { return; }
    if (!m_day) { return; }

    QRectF outline(region.boundingRect());
    outline.translate(0.0f, 0.001f);

    int left = region.boundingRect().left()+1;
    int top = region.boundingRect().top()+1 ;
    int width = region.boundingRect().width();
    int height = region.boundingRect().height();

    QVector<gFlagsLine *> visflags;

    for (const auto & flagsline : lvisible) {
        if (schema::channel[flagsline->code()].enabled())
            visflags.push_back(flagsline);
    }

    int sheight = (m_sessions.size()>1?sessionBarHeight():0);
    int vis = visflags.size();
    m_barh = float(height-sheight) / float(vis);
    float linetop = top+sheight-2;

    qint64 minx,maxx,dur;
    if (g.blockZoom()) {
        minx = g.rmin_x;
        maxx = g.rmax_x;
    } else {
        minx = g.min_x;
        maxx = g.max_x;
    }
    dur = maxx - minx;

    // Use the current view bounds for the Selection Length text so it tracks zoom.
    // (blockZoom keeps minx/maxx at full-day range for drawing; min_x/max_x reflect zoom.)
    qint64 selminx = g.min_x;
    qint64 selmaxx = g.max_x;
    qint64 seldur  = selmaxx - selminx;

    #if BAR_TITLE_BAR_DEBUG
    // debug for minimum size for event flags.  adding required height for enabled events , number eventTypes , height of an event bar
   QString text= QString("%1 -> %2     %3: %4 H:%5 Vis:%6 barH:%7").
        arg(QDateTime::fromMSecsSinceEpoch(selminx).time().toString()).
        arg(QDateTime::fromMSecsSinceEpoch(selmaxx).time().toString()).
        arg(QObject::tr("Selection Length")).
        arg(QTime(0,0).addMSecs(seldur).toString("H:mm:ss.zzz"))
        .arg(height)
        .arg(vis)
        .arg(m_barh)
        ;
    #else
    QString text= QString("%1 -> %2       %3: %4").
        arg(QDateTime::fromMSecsSinceEpoch(selminx).time().toString()).
        arg(QDateTime::fromMSecsSinceEpoch(selmaxx).time().toString()).
        arg(QObject::tr("Selection Length")).
        arg(QTime(0,0).addMSecs(seldur).toString("H:mm:ss.zzz")) ;
    #endif
    // Card look: the text goes along the header; Classic: above the plot
    if (!g.headerSummary(text)) g.renderText(text, left , top -5 );

    QColor barcol;

    for (int i=0, end=visflags.size(); i < end; i++) {
        // Alternating box color
        barcol = COLOR_ALT_BG2;
        if (i & 1) {
            if (g.printing() && AppSetting->monochromePrinting()) {
                barcol = QColor(0xe4, 0xe4, 0xe4, 0xff);
            } else {
                barcol = COLOR_ALT_BG1;
            }
        }

        painter.fillRect(left, floor(linetop), width-1, ceil(m_barh), QBrush(GraphTheme::fill(barcol)));

        // Paint the actual flags
        QRect rect(left, linetop, width, m_barh);
        visflags[i]->m_rect = rect;
        visflags[i]->paint(painter, g, QRegion(rect));
        linetop += m_barh;
    }

    // graph each session at top
    // Use the graph's actual view bounds (minx/maxx) — not CPAP-only m_start/m_duration —
    // so the bar stays aligned with flag lines when non-CPAP data widens the day range.
    if (p_profile->appearance->eventFlagSessionBar() && m_sessions.size() > 1 && dur > 0) {
        double xmult = width / double(dur);
        for (const auto &sess : m_sessions) {
            double x1 = (sess->first() - minx) * xmult + left;
            double x2 = (sess->last()  - minx) * xmult + left;
            if (x2 < left || x1 > left + width) continue;
            x1 = qMax(x1, double(left));
            x2 = qMin(x2, double(left + width));
            painter.fillRect(QRectF(x1, top, x2 - x1, sessionBarHeight()), GraphTheme::ink(Qt::gray));
        }
    }

    if (g.graphView()->cardLook() && !g.printing()) {
        GraphTheme::paintCardAxes(painter, outline);     // as on Modern Overview
    } else {
        painter.setPen(GraphTheme::ink(COLOR_Outline));
        painter.drawRect(outline);
    }

    if (AppSetting->lineCursorMode()) {
        double time = g.currentTime();
        if ((time > minx) && (time < maxx)) {
            double xmult = double(width) / double(maxx - minx);
            double xpos = (time - double(minx)) * xmult;
            painter.setPen(QPen(QBrush(QColor(0, 255, 0, 255)), 1));
            painter.drawLine(left+xpos, top-g.marginTop()-3, left+xpos, top+height+g.bottom-1);
        }
    }

    if (m_rebuild_cpap) {

        QString txt = QObject::tr("Database Outdated\nPlease Rebuild CPAP Data");
        painter.setFont(*bigfont);
        painter.setPen(QPen(GraphTheme::ink(QColor(0,0,0,32))));
        painter.drawText(region.boundingRect(), Qt::AlignCenter | Qt::AlignVCenter, txt);
    }
}

bool gFlagsGroup::mouseMoveEvent(QMouseEvent *event, gGraph *graph)
{

        graph->timedRedraw(0);

    if (!AppSetting->graphTooltips()) {
        return false;
    }
   #if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
        double event_x = event->x();
        double event_y = event->y();
    #else
        double event_x = event->position().x();
        double event_y = event->position().y();
    #endif

    for (int i=0, end=lvisible.size(); i < end; i++) {
        gFlagsLine *fl = lvisible.at(i);

        if (fl->m_rect.contains(event_x, event_y)) {
            if (fl->mouseMoveEvent(event, graph)) { return true; }
        } else {
            // Inside main graph area?
            if ((event_y > fl->m_rect.y()) && (event_y) < (fl->m_rect.y() + fl->m_rect.height())) {
                if (event_x < fl->m_rect.x()) {
                    // Display tooltip
                    QString ttip = schema::channel[fl->code()].fullname() + "\n" +
                                   schema::channel[fl->code()].description();
                    graph->ToolTip(ttip, event_x+15, event_y, TT_AlignLeft);
                    graph->timedRedraw(0);
                }
            }

        }
    }
    return false;
}


gFlagsLine::gFlagsLine(ChannelID code)
    : Layer(code)
{
}
gFlagsLine::~gFlagsLine()
{
}
void gFlagsLine::paint(QPainter &painter, gGraph &w, const QRegion &region)
{
    int left = region.boundingRect().left();
    int top = region.boundingRect().top();
    int width = region.boundingRect().width();
    int height = region.boundingRect().height();

    if (!m_visible) { return; }

    if (!m_day) { return; }

    double minx;
    double maxx;

    if (w.blockZoom()) {
        minx = w.rmin_x;
        maxx = w.rmax_x;
    } else {
        minx = w.min_x;
        maxx = w.max_x;
    }

    double xx = maxx - minx;

    if (xx <= 0) { return; }

    double xmult = width / xx;

    schema::Channel & chan = schema::channel[m_code];

    // The label goes in the label area left of the bars (gLabelArea), which has a fixed width:
    // gYAxis::Margin, scaled as gGraph::paint() scales it. A label can be longer than that (the
    // user may change it in Preferences, and translations vary), so it is cut to fit with an
    // ellipsis. The tooltip of the label area still gives the channel's full name.
    const int labelGap = 10;    // between the label and the bars
    const int labelRoom = int(gYAxis::Margin * w.printScaleX() * w.graphView()->devicePixelRatio()) - labelGap;
    const QFontMetrics fm(*defaultfont);
    const QString label = GraphCard::elideSummary(chan.label(),
            [&fm](const QString &s) { return fm.boundingRect(s).width(); }, labelRoom);
    GetTextExtent(label, m_lx, m_ly);

    // Draw text label
    w.renderText(label, left - m_lx - labelGap, top + (height / 2) + (m_ly / 2));

    float x1, x2;

    float bartop = top + 2;
    float bottom = top + height - 2;
    qint64 X, X2, L;

    qint64 start;
    quint32 *tptr;
    EventStoreType *dptr, * eptr;
    int idx;
    QHash<ChannelID, QVector<EventList *> >::iterator cei;

    qint64 drift = 0;

    QVector<QLine> vlines;

    QColor color = GraphTheme::ink(schema::channel[m_code].defaultColor());
    if (w.printing() && AppSetting->monochromePrinting()) {
        color = Qt::black;
    }
    QBrush brush(color);

    int tooltipTimeout = AppSetting->tooltipTimeout();

    bool hover = false;
    for (const auto & sess : m_day->sessions) {
        if (!sess->enabled()) {
            continue;
        }

        drift = sess->correctionMs();

        cei = sess->eventlist.find(m_code);

        if (cei == sess->eventlist.end()) {
            continue;
        }


        for (const auto & el : cei.value()) {

            start = el->first() + drift;
            tptr = el->rawTime();
            dptr = el->rawData();
            int np = el->count();
            eptr = dptr + np;

            for (idx = 0; dptr < eptr; dptr++, tptr++, idx++) {
                X = start + *tptr;
                L = *dptr * 1000;

                if (X >= minx) {
                    break;
                }

                X2 = X - L;

                if (X2 >= minx) {
                    break;
                }

            }

            np -= idx;

            if (chan.type() == schema::SPAN) {
                ///////////////////////////////////////////////////////////////////////////
                // Draw Event Flag Spans
                ///////////////////////////////////////////////////////////////////////////

                for (; dptr < eptr; dptr++) {
                    X = start + * tptr++;


                    L = *dptr * 1000L;
                    X2 = X - L;
                    if (X2 > maxx) {
                        break;
                    }

                    x1 = double(X - minx) * xmult + left;
                    x2 = double(X2 - minx) * xmult + left;
                    int width = x1-x2;
                    width = qMax(2,width);    // Insure Rectangle will be visable. Flag events are 2 pixels wide.

                    brush = QBrush(color);
                    painter.fillRect(x2, bartop, width, bottom-bartop, brush);
                    if (!w.selectingArea() && !hover && QRect(x2, bartop, width , bottom-bartop).contains(w.graphView()->currentMousePos())) {
                        hover = true;
                        painter.setPen(QPen(Qt::red,1));

                        painter.drawRect(x2, bartop, width, bottom-bartop);
                        int x,y;
                        double s = *dptr;
                        double m;
                        s=60*modf(s/60,&m);
                        QString lab = QString("%1").arg(schema::channel[m_code].fullname());
                        if (m>0) {
                            lab += QObject::tr(" (%2 min, %3 sec)").arg(m).arg(s);
                        } else {
                            lab += QObject::tr(" (%3 sec)").arg(s);
                        }
                        GetTextExtent(lab, x, y);
                        w.ToolTip(lab, x2 - 10, bartop + (3 * w.printScaleY()), TT_AlignRight, tooltipTimeout);

                    }
                }

            } else { //if (chan.type() == schema::FLAG) {
                ///////////////////////////////////////////////////////////////////////////
                // Draw Event Flag Bars
                ///////////////////////////////////////////////////////////////////////////

                for (int i = 0; i < np; i++, dptr++) {
                    X = start + *tptr++;

                    if (X > maxx) {
                        break;
                    }

                    x1 = (X - minx) * xmult + left;

                    if (!w.selectingArea() && !hover && QRect(x1-3, bartop-2, 6, bottom-bartop+4).contains(w.graphView()->currentMousePos())) {
                        hover = true;
                        painter.setPen(QPen(Qt::red,1));

                        painter.drawRect(x1-2, bartop-2, 4, bottom-bartop+4);
                        int x,y;
                        QString lab = QString("%1").arg(schema::channel[m_code].fullname());
                        if (*dptr != 0)
                            lab += QString(" (%2)").arg(*dptr);
                        GetTextExtent(lab, x, y);

                        w.ToolTip(lab, x1 - 10, bartop + (3 * w.printScaleY()), TT_AlignRight, tooltipTimeout);
                    }

                    vlines.append(QLine(x1, bartop, x1, bottom));
                }
            }
        }
    }

    if (w.printing() && AppSetting->monochromePrinting()) {
        painter.setPen(QPen(Qt::black, 1.5));
    } else {
        painter.setPen(color);
    }
    painter.drawLines(vlines);
}

bool gFlagsLine::mouseMoveEvent(QMouseEvent *event, gGraph *graph)
{
    Q_UNUSED(event)
    Q_UNUSED(graph)

    return false;
}
