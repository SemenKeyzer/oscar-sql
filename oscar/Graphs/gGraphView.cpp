#include <QActionGroup>
#include "Graphs/gManualScoringLayer.h"
#include "Graphs/stayopenmenu.h"
#include "Graphs/gFlagsLine.h"
#include "common_gui.h"
/* gGraphView Implementation
 *
 * Copyright (c) 2019-2026 The OSCAR Team
 * Copyright (c) 2011-2018 Mark Watkins 
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#define TEST_MACROS_ENABLEDoff
#include "test_macros.h"



#include <QTimeZone>
#include <QFontMetrics>
#include <QLabel>
#include <QPixmapCache>
#include <QTimer>
#include <QFontMetrics>
#include <QWidgetAction>
#include "Graphs/stayopenmenu.h"
#include <QGridLayout>
#include <QVBoxLayout>
#include <QDockWidget>
#include <QMainWindow>
#include <QScreen>
#include <QWindow>
#include <QMessageBox>
#include <QFile>
#include <QApplication>
#include <QLineEdit>
#include <QTextEdit>
#include <QPlainTextEdit>
#include <QAbstractSpinBox>
#include "Graphs/gGraphView.h"


#ifdef DEBUG_EFFICIENCY
# include <QElapsedTimer>
#endif

#include <cmath>

#include "mainwindow.h"
#include "Graphs/glcommon.h"
#include "Graphs/tallcapture.h"
#include "Graphs/gLineChart.h"
#ifndef REMOVE_FITNESS
#include "Graphs/gOverviewGraph.h"
#endif
#include "Graphs/gSummaryChart.h"
#include "Graphs/gSessionTimesChart.h"
#include "Graphs/gSettingsChangeLines.h"
#include "Graphs/gYAxis.h"
#include "Graphs/gFlagsLine.h"
#include "SleepLib/profiles.h"
#include "overview.h"
#include "tooltipcolors.h"
#include "database/database_manager.h"
#include "database/graph_layouts_repository.h"
#include "database/profile_repository.h"
#include "graphtheme.h"
#include "uikit/theme.h"
extern bool openOk;



// The qt5.15 obsolescence of hex requires this change.
// this solution to QT's obsolescence is only used in debug statements
#if QT_VERSION >= QT_VERSION_CHECK(5,15,0)
    #define wheelEventPos( id )   id ->position()
    #define wheelEventX( id )     id ->position().x()
    #define wheelEventY( id )     id ->position().y()
#else
    #define wheelEventPos( id )   id ->pos()
    #define wheelEventX( id )     id ->x()
    #define wheelEventY( id )     id ->y()
#endif

extern MainWindow *mainwin;

#include <QApplication>

MyLabel::MyLabel(QWidget * parent)
    : QWidget(parent) {
    m_font = QApplication::font();
    time.start();
}
MyLabel::~MyLabel()
{
}
void MyLabel::setText(QString text) {
    m_text = text;
    update();
}
void MyLabel::setFont(QFont & font)
{
    m_font=font;
}
void MyLabel::setTextColor(const QColor &color)
{
    m_textColor = color;
    update();
}
void MyLabel::doRedraw()
{
    update();
}

void MyLabel::setAlignment(Qt::Alignment alignment) {
    m_alignment = alignment;
    doRedraw();
}


void MyLabel::paintEvent(QPaintEvent * /*event*/)
{
    QPainter painter(this);
    painter.setFont(m_font);
    if (m_textColor.isValid()) painter.setPen(m_textColor);
    painter.drawText(rect(), m_alignment, m_text);
}

gToolTip::gToolTip(gGraphView *graphview)
    : m_graphview(graphview)
{

    m_pos.setX(0);
    m_pos.setY(0);
    m_visible = false;
    m_alignment = TT_AlignCenter;
    m_spacer = 8; // pixels around text area
    timer = new QTimer(graphview);
    connect(timer, SIGNAL(timeout()), SLOT(timerDone()));
}

gToolTip::~gToolTip()
{
    disconnect(timer, 0, 0, 0);
    delete timer;
}
//void gToolTip::calcSize(QString text,int &w, int &h)
/*GetTextExtent(text,w,h);
w+=m_spacer*2;
h+=m_spacer*2; */

void gToolTip::display(QString text, int x, int y, ToolTipAlignment align, int timeout,bool alwaysShow)
{
    if (!alwaysShow && !AppSetting->graphTooltips())  {
        return;
    }
    if (timeout <= 0) {
        timeout = AppSetting->tooltipTimeout();
    }
    m_alignment = align;

    m_text = text;
    // for testing add mouse position to tooltip. QString("%1:(%2,%3)").arg(text).arg(m_graphview->currentMousePos().x()).arg(m_graphview->currentMousePos().y());
    m_visible = true;
    // TODO: split multiline here

    m_pos.setX(x);
    m_pos.setY(y);

    if (timer->isActive()) {
        timer->stop();
    }
    timer->setSingleShot(true);
    timer->start(timeout);
}

void gToolTip::cancel()
{
    m_visible = false;
    timer->stop();
}

QRect gToolTip::calculateRect(QPainter &painter)
{
    int x = m_pos.x();
    int y = m_pos.y();

    // calcualte size of tooltip
    QRect rect(x, y, 0, 0);
    painter.setFont(*m_font);
    rect = painter.boundingRect(rect, Qt::AlignCenter, m_text);

    // Compute size with padding
    int w = rect.width() + m_spacer * 2;
    rect.setWidth(w);
    int h = rect.height() + m_spacer * 2;
    rect.setHeight(h);

    // Position based on alignment
    if (m_alignment == TT_AlignBottomRight) {
        rect.moveBottomRight(m_pos);
    } else if (m_alignment == TT_AlignBottomLeft) {
        rect.moveBottomLeft(m_pos);
    } else {
        rect.moveTo(m_pos);
    }

    /*
    now must verify that the tooltip must fit inti the display area.
    if part of the display can not be displayed (outside the bounding rectangle of the graph then
    the tool tip will be moved to fit.
    If the tooltip is too big . (does not fit) then preference is giver to the top and left sides.
    the following checks are executed in the order.
    1) do right side
    2) do left side
    3) do bottom
    4) do top.
    these checks are independant of alignment requirements.
    */

    // get display area
    QRect displayRect = m_graphview->geometry();
    int right   = displayRect.right() -2; // allow tooltip border to be displayed
    int left    = displayRect.left();
    int top     = displayRect.top();
    int bottom  = displayRect.bottom();

    if (rect.right() > right ) {
        rect.moveRight(right);
    }
    if (rect.left() < left ) {
        rect.moveLeft(left);
    }
    if (rect.bottom() > bottom ) {
        rect.moveBottom(bottom);
    }
    if (rect.top() < top ) {
        rect.moveTop(top);
    }

    return rect;
}

void gToolTip::paint(QPainter &painter)     //actually paints it.
{
    if (!m_visible) { return; }
    QRect a_rect=calculateRect(painter);

    QBrush brush(ToolTipColors::graphBackground());
    brush.setStyle(Qt::SolidPattern);
    painter.setBrush(brush);
    painter.setPen(ToolTipColors::graphText());

    painter.drawRoundedRect(a_rect, 5, 5);
    painter.setBrush(Qt::black);

    painter.setFont(*m_font);

    painter.drawText(a_rect, Qt::AlignCenter, m_text);
}

void gToolTip::timerDone()
{
    m_visible = false;
    m_graphview->redraw();
    m_graphview->resetMouse();
}

/* Parent tool tip
   Allow the parent (overview or daily) to add tooltip or short messages to the user.
   The basic problem is that the parent does not know the current dimensions of the graph view.
   the parent does have knowledge of the location of fixed widgets which makes it possible to
   locate tool tips in an appropiate location.
*/
gParentToolTip::gParentToolTip(gGraphView *graphview)
        : gToolTip(graphview) {
        m_parent_visible=false;
}

gParentToolTip::~gParentToolTip() {
}

void gParentToolTip::display(gGraphView* gv,QString text, int verticalOffset, int alignOffset, ToolTipAlignment align , int timeout ,QFont *font ) {
    m_text=text;
    m_verticalOffset=verticalOffset;
    m_alignOffset=alignOffset;
    m_alignment=align;
    m_timeout=timeout;
    m_font=font;
    m_parent_visible=true;
    gv->timedRedraw(0);
};


QRect gParentToolTip::calculateRect(QPainter&  painter ) {
    QRect rect(0, 0, 0, 0);
    painter.setFont(*m_font);
    rect = painter.boundingRect(rect, m_alignment, m_text);

    // update space arround text
    int space=2*m_spacer;
    rect.setHeight(space+rect.height());
    rect.setWidth(space+rect.width());

    rect.moveTo(m_alignOffset,m_height-(m_verticalOffset+rect.height()));

    // move rect accounding to alignment. default is left.

    if (m_alignment == TT_AlignRight) {
        // move rect left by width of rect. if <0 use 0;
        rect.moveLeft(rect.left()-rect.width());
    } else if (m_alignment == TT_AlignCenter) {
        //  left by 1/2 width of rect. if < 0 then use 0
        rect.moveLeft(rect.left()-rect.width()/2);
    }

    if (rect.top()<0) {rect.setTop(0);};
    if (rect.left()<0) {rect.setLeft(0);};

    return rect;
}

void gParentToolTip::paint(QPainter &painter,int width,int height) {
    if (!m_parent_visible) {return ;};
    m_width=width;
    m_height=height;
    gToolTip::display(m_text, 0, 0,m_alignment, m_timeout,true);
    gToolTip::paint(painter);
};

void gParentToolTip::timerDone() {
    gToolTip::timerDone();
    if (m_parent_visible) {
        m_graphview->timedRedraw(0);
    }
    m_parent_visible=false;
};

void gParentToolTip::cancel() {
    gToolTip::cancel();
    m_parent_visible=false;
};

bool gParentToolTip::visible() {
    return gToolTip::visible() && m_parent_visible;
};





void gGraphView::queGraph(gGraph *g, int left, int top, int width, int height)
{
    g->m_rect = QRect(left, top, width, height);
    m_drawlist.push_back(g);
}

void gGraphView::trashGraphs(bool destroy)
{
    if (destroy) {
        for (auto & graph : m_graphs) {
            delete graph;
        }
    }
    // Don't actually want to delete them here.. we are just borrowing the graphs
    m_graphs.clear();
    // Nothing may keep pointing at a graph that is gone
    m_menuGraph = nullptr;
    m_menuHover = nullptr;
    pin_graph = nullptr;
    popout_graph = nullptr;
    m_graphsbyname.clear();
}

namespace {

/*! \brief The Classic graph menu's style sheet for light mode: a fixed light grey background
    (macOS keeps its native menu) and a pale blue selection. It names no text colour, so it
    only suits a light palette. */
QString classicLightMenuSheet()
{
#if !defined(Q_OS_MAC)
    return QStringLiteral("QMenu { background-color: #f0f0f0; border: 1px solid black; }"
                          "QMenu::item { background-color: #f0f0f0; }"
                          "QMenu::item:selected { background-color: #ABCDEF; }");
#else
    return QStringLiteral("QMenu::item:selected { background-color: #ABCDEF; }");
#endif
}

//! \brief The graph menu's style sheet in theme colours, so it reads in light and dark mode
QString themedMenuSheet()
{
    const auto hex = [](Theme::Role role) { return Theme::color(role).name(); };
    return QString(
        "QMenu { background-color: %1; color: %2; border: 1px solid %3; }"
        "QMenu::item { background-color: %1; color: %2; }"
        "QMenu::item:selected { background-color: %4; color: %2; }"
        "QMenu::item:disabled { color: %5; }"
        "QMenu QLabel, QMenu QCheckBox { color: %2; background: transparent; }"
        "QMenu QLabel:disabled { color: %5; }")
        .arg(hex(Theme::Role::Surface), hex(Theme::Role::Ink), hex(Theme::Role::Line),
             hex(Theme::Role::AccentSoft), hex(Theme::Role::Ink3));
}

} // namespace

gGraphView::gGraphView(QWidget *parent, gGraphView *shared, QWidget *caller)
#ifdef BROKEN_OPENGL_BUILD
    : QWidget(parent),
#elif QT_VERSION < QT_VERSION_CHECK(5,4,0)
    : QGLWidget(QGLFormat(QGL::DoubleBuffer | QGL::DirectRendering | QGL::HasOverlay | QGL::Rgba),parent,shared),
#else
    :QOpenGLWidget(parent),
#endif
      m_offsetY(0), m_offsetX(0), m_scaleY(0.0), m_scrollbar(nullptr)
{
    this->caller = caller;

    this->grabGesture(Qt::PinchGesture);
    this->setAttribute(Qt::WA_AcceptTouchEvents);

    m_shared = shared;
    m_sizer_index = m_graph_index = 0;
    m_metaselect = m_button_down = m_graph_dragging = m_sizer_dragging = false;
    m_lastypos = m_lastxpos = 0;
    m_horiz_travel = 0;
    m_minx = m_maxx = 0;
    m_day = nullptr;
    m_selected_graph = nullptr;
    m_scrollbar = nullptr;
    m_point_released = m_point_clicked = QPoint(0,0);
    m_showAuthorMessage = true;

    horizScrollTime.start();
    vertScrollTime.start();

    this->setMouseTracking(true);
    m_emptytext = STR_Empty_NoData;
    m_emptyimage = QPixmap(":/icons/logo-md.png");
    m_defaultGraphHeight = DefaultGraphHeight;
    InitGraphGlobals(); // FIXME: sstangl: handle error return.
    m_tooltip = new gToolTip(this);
    m_parent_tooltip = new gParentToolTip(this);

    setFocusPolicy(Qt::StrongFocus);
    m_showsplitter = true;
    timer = new QTimer(this);
    connect(timer, SIGNAL(timeout()), SLOT(refreshTimeout()));
    print_scaleY = print_scaleX = 1.0;

    redrawtimer = new QTimer(this);
    connect(redrawtimer, SIGNAL(timeout()), SLOT(redraw()));

    m_fadingOut = false;
    m_fadingIn = false;
    m_inAnimation = false;
    m_limbo = false;
    m_fadedir = false;
    m_blockUpdates = false;
    m_currenttime = 0;      // no line cursor until the mouse has been over a graph
    use_pixmap_cache = AppSetting->usePixmapCaching();

    pin_graph = nullptr;
    popout_graph = nullptr;

    m_dpr = devicePixelRatio();
    m_dpr = 1; // meh???

#ifndef BROKEN_OPENGL_BUILD
    setAutoFillBackground(false);
#if QT_VERSION < QT_VERSION_CHECK(5,4,0)
    // happens no matter what in 5.4+
    setAutoBufferSwap(false);
#endif
#endif

    context_menu = new StayOpenMenu(this);
    m_hideGraphAction = context_menu->addAction(tr("Hide graph"));
    connect(m_hideGraphAction, &QAction::triggered, this, [this] {
        if (!m_menuGraph || m_menuGraph->isSnapshot()) return;
        m_menuGraph->setVisible(false);
        updateScale();
        emit GraphsChanged();
        timedRedraw(0);
    });
    m_eventTypes = new StayOpenMenu(tr("Event types"), context_menu);
    context_menu->addMenu(m_eventTypes);
    connect(m_eventTypes, &QMenu::triggered, this, [this](QAction *row) {
        auto *action = qobject_cast<QWidgetAction *>(row);
        auto *box = action ? qobject_cast<QCheckBox *>(action->defaultWidget()) : nullptr;
        if (!box || !m_menuGraph) return;
        schema::channel[row->data().toUInt()].setEnabled(box->isChecked());
        for (auto *layer : m_menuGraph->layers()) {
            if (auto *flags = dynamic_cast<gFlagsGroup *>(layer)) flags->refreshConfiguration(m_menuGraph);
        }
        emit eventTypesChanged();
        timedRedraw(0);
    });
    m_showDesatFill = context_menu->addAction(tr("Shade desaturation area"));
    m_showDesatFill->setCheckable(true);
    connect(m_showDesatFill, &QAction::toggled, this, [this](bool show) {
        if (AppSetting) AppSetting->setShowDesatFill(show);
        timedRedraw(0);
    });
    m_nasalSmoothing = context_menu->addMenu(tr("Nasal flow smoothing"));
    auto *smoothing = new QActionGroup(m_nasalSmoothing);
    for (const auto &option : QList<QPair<double, QString>>{{0, tr("None")}, {5, tr("5 Hz")}, {1, tr("1 Hz")}}) {
        auto *action = m_nasalSmoothing->addAction(option.second);
        action->setCheckable(true);
        action->setData(option.first);
        smoothing->addAction(action);
    }
    connect(smoothing, &QActionGroup::triggered, this, [this](QAction *action) {
        if (AppSetting) AppSetting->setNasalFlowFilterHz(action->data().toDouble());
        timedRedraw(0);
    });

    pin_action = context_menu->addAction(QString(), this, SLOT(togglePin()));
    pin_icon = QPixmap(":/icons/pushpin.png");

    popout_action = context_menu->addAction(QObject::tr("Pop out Graph"), this, SLOT(popoutGraph()));

    snap_action = context_menu->addAction(QString(), this, SLOT(onSnapshotGraphToggle()));
    align_action = context_menu->addAction(tr("Align device time..."), this, SLOT(onAlignAction()));
    align_action->setToolTip(tr("Shift this device's time for this night to line it up with the CPAP data."));
    align_action->setVisible(false);
    context_menu->addSeparator();

    zoom100_action = context_menu->addAction(tr("100% zoom level"), this, SLOT(resetZoom()));
    if (caller)
        zoom100_action->setToolTip(tr("Restore X-axis zoom to 100% to view entire selected period."));
    else
        zoom100_action->setToolTip(tr("Restore X-axis zoom to 100% to view entire day's data."));

    reset_action = context_menu->addAction(tr("Reset Graph Heights"), this, SLOT(resetLayout()));
    reset_action->setToolTip(tr("Resets all graphs to a uniform height."));

    m_settingsChangesAction = context_menu->addAction(tr("Show Settings Changes"));
    m_settingsChangesAction->setCheckable(true);
    m_settingsChangesAction->setToolTip(tr("Marks each change of device settings with a dashed line in the Overview graphs."));
    connect(m_settingsChangesAction, &QAction::triggered, this, [](bool on) {
        AppSetting->setShowSettingsChanges(on);
        // One setting for every Overview graph, so each view of them is redrawn: the page and
        // any pop-out, whichever of them the menu was opened in
        const QWidgetList widgets = QApplication::allWidgets();
        for (QWidget *widget : widgets) {
            if (auto *view = qobject_cast<gGraphView *>(widget)) view->timedRedraw(0);
        }
    });

    context_menu->addSeparator();
    limits_menu = context_menu->addMenu(tr("Y-Axis"));

    // The tick-box sub-menus stay open while rows are ticked (StayOpenMenu); their rows are
    // wired with StayOpenMenu::reportClicks() in populateMenu()
    plots_menu = new StayOpenMenu(tr("Plots"), context_menu);
    context_menu->addMenu(plots_menu);
    connect(plots_menu, SIGNAL(triggered(QAction*)), this, SLOT(onPlotsClicked(QAction*)));

    cpap_menu = new StayOpenMenu(tr("CPAP Overlays"), context_menu);
    context_menu->addMenu(cpap_menu);
    connect(cpap_menu, SIGNAL(triggered(QAction*)), this, SLOT(onOverlaysClicked(QAction*)));

    oximeter_menu = new StayOpenMenu(tr("Oximeter Overlays"), context_menu);
    context_menu->addMenu(oximeter_menu);
    connect(oximeter_menu, SIGNAL(triggered(QAction*)), this, SLOT(onOverlaysClicked(QAction*)));

    lines_menu = new StayOpenMenu(tr("Dotted Lines"), context_menu);
    context_menu->addMenu(lines_menu);
    connect(lines_menu, SIGNAL(triggered(QAction*)), this, SLOT(onLinesClicked(QAction*)));

    // The menu's colours are set each time it is shown (showGraphMenu), to follow light and dark
}

void MyDockWindow::closeEvent(QCloseEvent *event)
{
    gGraphView::dock->deleteLater();
    gGraphView::dock=nullptr;
    QMainWindow::closeEvent(event);
}

MyDockWindow * gGraphView::dock = nullptr;
void gGraphView::popoutGraph()
{
    QScreen *screen = QGuiApplication::primaryScreen();
    QRect  screenGeometry = screen->availableGeometry();
    int screenHeight = screenGeometry.height();

    if (popout_graph) {
        // A graph that left its date axis to the page draws its own once popped out, so the
        // popout is that much taller and the plot keeps its height
        int popoutHeight = popout_graph->height();
        if (sharedXAxis()) {
            for (Layer *layer : popout_graph->m_layers) {
                if (popout_graph->leavesAxisToPage(layer)) popoutHeight += layer->minimumHeight();
            }
        }
        // Create new dock if we don't have one already
        if (dock == nullptr) {
            dock = new MyDockWindow(mainwin->getDaily(), Qt::Window);
            dock->resize(width(),0);
         //   QScrollArea
        }
        //////// Create dock widget and resize dock to hold new widget
        QDockWidget * newDockWidget = new QDockWidget(dock);
        newDockWidget->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
        newDockWidget->setMouseTracking(true);
        int titleBarHeight = 30;
        int newDockHeight = dock->height()+popoutHeight+titleBarHeight/*+2*/; // +2 for group box border
        qDebug() << "widget geometry" << newDockWidget->frameGeometry() << "title bar height" << titleBarHeight;
        if (newDockHeight > screenHeight) {
            QMessageBox::warning(nullptr, STR_MessageBox_Warning,
            QObject::tr("The popout window is full. You should capture the existing\npopout window, delete it, then pop out this graph again."));
            return;
        }
        qDebug() << "dock height" << dock->height() << "popout graph height" << popoutHeight;
        dock->resize(dock->width(), newDockHeight);
        newDockWidget->setMinimumHeight(popoutHeight+titleBarHeight);
        newDockWidget->resize(width(), popoutHeight+titleBarHeight);
        qDebug() << "dock height resized to" << dock->height() << "widget resized to" << newDockWidget->height();
        //////// End resize dock to hold new widget

        gGraphView * gv = new gGraphView(newDockWidget, this);
        gv->setLook(m_look);    // a popped-out graph keeps the look of the page it came from
        gv->setDefaultGraphHeight(m_defaultGraphHeight);    // ...and its graph height
        newDockWidget->setWidget(gv);
        gv->setMouseTracking(true);
        gv->setDay(this->day());
        dock->addDockWidget(Qt::BottomDockWidgetArea, newDockWidget, Qt::Vertical);

        /////// Fix some resize glitches ///////
        /********* Is this still needed?  -- gts 8/1/2020
        QDockWidget* dummy = new QDockWidget;
        dock->addDockWidget(Qt::BottomDockWidgetArea, dummy);
        dock->removeDockWidget(dummy);

        QPoint mousePos = dock->mapFromGlobal(QCursor::pos());
        mousePos.setY(dock->rect().bottom()+2);
        QCursor::setPos(dock->mapToGlobal(mousePos));
        QMouseEvent* grabSeparatorEvent =
            new QMouseEvent(QMouseEvent::MouseButtonPress,mousePos,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
        qApp->postEvent(dock, grabSeparatorEvent);
        *************/
        /////////////////////////////////////////

        if (!dock->isVisible()) dock->show();

        gGraph * graph = popout_graph;

        /////////////////////
        // Construct name for this popout graph
        QString basename = graph->title()+" - ";
        if (graph->m_day) {
            // append the date of the graph's left edge to the snapshot name
            // so the user knows what day the snapshot starts
            // because the name is displayed to the user, use local time
            QDateTime date = QDateTime::fromMSecsSinceEpoch(graph->min_x, QTimeZone::systemTimeZone());
            basename += date.date().toString(QLocale::system().dateFormat(QLocale::LongFormat));
        }
        QString newname = basename;
        // Find a new name.. How many snapshots for each graph counts as stupid?
        QString newtitle = graph->title();
        newDockWidget->setWindowTitle(newname);
        // end name construction and setting title
        /////////////////////

        qDebug() << "original graph height is" << popoutHeight;
        gGraph * newgraph = new gGraph(newname, nullptr, newtitle, graph->units(), popoutHeight, graph->group());
        newgraph->setHeight(popoutHeight);

        short group = 0;
        gv->m_graphs.insert(gv->m_graphs.indexOf(graph)+1, newgraph);
        gv->m_graphsbyname[newname] = newgraph;
        newgraph->m_graphview = gv;

        for (auto & l : graph->m_layers) {
            Layer * layer = l->Clone();
            if (layer) {
                newgraph->m_layers.append(layer);
            }
        }

        for (auto & g : m_graphs) {
            group = qMax(g->group(), group);
        }
        newgraph->setGroup(group+1);

        newgraph->setDay(graph->m_day);
        if (graph->m_day) {
            graph->m_day->incUseCounter();
        }
        newgraph->min_x = graph->min_x;
        newgraph->max_x = graph->max_x;

        // The pop-out graphview's m_minx/m_maxx must match the graph bounds so that
        // GetXBounds() returns the correct day range when MinutesAtPressure::RecalcMAP
        // calls it from setSelectionRange() during recalculation.
        gv->m_minx = newgraph->min_x;
        gv->m_maxx = newgraph->max_x;

        newgraph->setBlockSelect(false);
        newgraph->setZoomY(graph->zoomY());

        newgraph->setSnapshot(false);
        newgraph->setShowTitle(true);

        qDebug() << "newgraph height" << newgraph->height() << "gv height" << gv->height();

        // When this dock widget is closed, force the dock and remaining graphs to repaint.
        // visibilityChanged(false) fires when the user clicks the dock widget's X button.
        connect(newDockWidget, &QDockWidget::visibilityChanged, dock, [](bool /*visible*/) {
            if (gGraphView::dock) {
                for (auto* gv : gGraphView::dock->findChildren<gGraphView*>()) {
                    gv->update();
                }
                gGraphView::dock->update();
            }
        });

        gv->timedRedraw(0);
        // The dock window's OpenGL FBO isn't composited back to screen until the window
        // settles. Trigger a repaint 50 ms later, after show/activation events are done.
        QTimer::singleShot(50, gv, [gv]() {
            gv->update();
            if (gGraphView::dock) gGraphView::dock->update();
        });
        // Force dock to redraw (and return focus to OSCAR)
        dock->activateWindow();
        dock->raise();
        this->activateWindow();
        this->raise();
    }
}

bool gGraphView::isPopout() const
{
    return qobject_cast<QDockWidget *>(parentWidget()) != nullptr;
}

void gGraphView::closePopout()
{
    QDockWidget *holder = qobject_cast<QDockWidget *>(parentWidget());
    if (!holder) return;
    holder->close();
    // The last graph to go takes the popout window with it, rather than leaving it empty
    if (dock) {
        for (QDockWidget *other : dock->findChildren<QDockWidget *>()) {
            if (other->isVisible()) return;
        }
        dock->close();
    }
}

bool gGraphView::onMenuButton(gGraph *g, int x, int y) const
{
    return cardLook() && g && GraphCard::menuButtonRect(g->m_rect).contains(x, y);
}

QAction * gGraphView::menuHeading(const QString &text)
{
    // A section title that shows the same on every platform (QMenu::addSection's text is
    // dropped by several styles)
    QLabel *label = new QLabel(text.toUpper(), context_menu);
    QFont font = QApplication::font();
    font.setBold(true);
    font.setPointSizeF(font.pointSizeF() * 0.85);
    label->setFont(font);
    label->setEnabled(false);
    label->setContentsMargins(10, 6, 10, 2);
    QWidgetAction *heading = new QWidgetAction(context_menu);
    heading->setDefaultWidget(label);
    heading->setEnabled(false);
    return heading;
}

void gGraphView::arrangeCardMenu()
{
    if (m_cardMenuBuilt) return;
    m_cardMenuBuilt = true;

    // Take the Classic menu apart (its separators go) and put the same commands back in groups
    const QList<QAction *> old = context_menu->actions();
    for (QAction *action : old) {
        context_menu->removeAction(action);
        if (action->isSeparator()) action->deleteLater();
    }

    context_menu->addAction(m_headDisplay = menuHeading(tr("Display")));
    context_menu->addAction(reset_action);
    context_menu->addAction(m_settingsChangesAction);
    context_menu->addAction(pin_action);
    context_menu->addAction(popout_action);
    m_closeAction = context_menu->addAction(tr("Close"), this, SLOT(closePopout()));
    context_menu->addAction(snap_action);
    context_menu->addAction(zoom100_action);

    context_menu->addAction(m_hideGraphAction);
    context_menu->addAction(m_showDesatFill);
    context_menu->addMenu(m_nasalSmoothing);

    context_menu->addAction(m_headYAxis = menuHeading(tr("Y-axis")));
    m_autoScale = context_menu->addAction(tr("Auto scale"));
    m_autoScale->setCheckable(true);
    m_defaultScale = context_menu->addAction(tr("Default scale"));
    m_defaultScale->setCheckable(true);
    connect(m_autoScale, &QAction::triggered, this, [this] {
        if (m_menuGraph) { m_menuGraph->setZoomY(ZS_AUTO_FIT); timedRedraw(0); }
    });
    connect(m_defaultScale, &QAction::triggered, this, [this] {
        if (m_menuGraph) { m_menuGraph->setZoomY(ZS_DEFAULT); timedRedraw(0); }
    });
    // The Daily line graphs' dynamic scale, which double-clicking the Y axis also switches
    m_dynamicScale = context_menu->addAction(tr("Dynamic scale"));
    m_dynamicScale->setCheckable(true);
    connect(m_dynamicScale, &QAction::triggered, this, [this](bool on) {
        if (m_menuGraph && m_menuGraph->isDynamicScalingEnabled()) {
            m_menuGraph->dynamicScalingOn = on;
            timedRedraw(0);
        }
    });
    limits_menu->setTitle(tr("Override scale..."));
    // Ticked while the graph is on Override (see updateScaleTicks()). A click on an item that
    // opens a sub-menu does not toggle it.
    limits_menu->menuAction()->setCheckable(true);
    context_menu->addMenu(limits_menu);

    context_menu->addAction(m_headOverlays = menuHeading(tr("Overlays")));
    context_menu->addMenu(m_eventTypes);
    context_menu->addMenu(plots_menu);
    context_menu->addMenu(cpap_menu);
    context_menu->addMenu(oximeter_menu);
    context_menu->addMenu(lines_menu);
}

void gGraphView::updateScaleTicks(gGraph *g)
{
    if (!g || !m_autoScale) return;
    // Dynamic is a switch on top of the scaling mode, not a mode itself. While it is in
    // effect only Dynamic is ticked, so the menu shows what the axis is doing; the mode's
    // tick returns when Dynamic is switched off. Picking a mode also switches Dynamic off.
    const bool dynamic = g->dynamicScalingOn && g->isDynamicScalingEnabled();
    m_autoScale->setChecked(!dynamic && g->zoomY() == ZS_AUTO_FIT);
    m_defaultScale->setChecked(!dynamic && g->zoomY() == ZS_DEFAULT);
    m_dynamicScale->setChecked(dynamic);
    limits_menu->menuAction()->setChecked(!dynamic && g->zoomY() == ZS_OVERRIDE);
}

void gGraphView::showGraphMenu(gGraph *g, const QPoint &globalPos)
{
    if (!g) return;
    setCursor(Qt::ArrowCursor);
    pin_graph = g;
    popout_graph = g;
    m_menuGraph = g;
    populateMenu(g);

    // Show Settings Changes: only for a graph that can draw those lines, which is every graph
    // of the Overview page and their clones and pop-outs, and none of the Daily page
    bool hasChangeLines = false;
    for (Layer *layer : g->m_layers) {
        if (dynamic_cast<gSettingsChangeLines *>(layer)) { hasChangeLines = true; break; }
    }
    m_settingsChangesAction->setVisible(hasChangeLines);
    m_settingsChangesAction->setChecked(AppSetting->showSettingsChanges());

    if (cardLook()) {
        arrangeCardMenu();
        m_settingsChangesAction->setText(tr("Show settings changes"));
        // Colours from the theme, so the menu reads in light and dark mode
        context_menu->setStyleSheet(themedMenuSheet());
        const bool popout = isPopout();
        reset_action->setText(tr("Reset graph heights"));
        reset_action->setVisible(!popout);
        pin_action->setText(g->isPinned() ? tr("Unpin") : tr("Pin"));
        pin_action->setVisible(!popout);
        popout_action->setText(tr("Pop out"));
        popout_action->setVisible(!popout);
        m_closeAction->setVisible(popout);
        snap_action->setText(g->isSnapshot() ? tr("Remove clone") : tr("Clone"));
        snap_action->setVisible(!popout);
        zoom100_action->setText(tr("100% zoom"));

        const bool scalable = limits_menu->menuAction()->isVisible();
        m_headYAxis->setVisible(scalable);
        m_autoScale->setVisible(scalable);
        m_defaultScale->setVisible(scalable);
        m_dynamicScale->setVisible(scalable && g->isDynamicScalingEnabled());
        updateScaleTicks(g);

        m_headOverlays->setVisible(plots_menu->menuAction()->isVisible() || cpap_menu->menuAction()->isVisible()
                                   || oximeter_menu->menuAction()->isVisible() || lines_menu->menuAction()->isVisible());
    } else {
        // Classic keeps its light grey menu in light mode. In dark mode that grey sat under the
        // palette's white text (and the sub-menus' check boxes and labels), so the menu takes
        // the theme's colours instead.
        context_menu->setStyleSheet(GraphTheme::dark() ? themedMenuSheet() : classicLightMenuSheet());
        pin_action->setText(g->isPinned() ? QObject::tr("Unpin %1 Graph").arg(g->title())
                                          : QObject::tr("Pin %1 Graph").arg(g->title()));
        popout_action->setText(QObject::tr("Popout %1 Graph").arg(g->title()));
    }
    context_menu->popup(globalPos);
}

void gGraphView::togglePin()
{
    if (pin_graph) {
        pin_graph->setPinned(!pin_graph->isPinned());
        timedRedraw(0);
    }
}

void gGraphView::closeEvent(QCloseEvent * event)
{

    timer->stop();
    redrawtimer->stop();
    disconnect(redrawtimer, 0, 0, 0);
    disconnect(timer, 0, 0, 0);
    timer->deleteLater();
    redrawtimer->deleteLater();
    pixmapcache.clear();
    if (m_scrollbar) {
        this->disconnect(m_scrollbar, SIGNAL(sliderMoved(int)), 0, 0);
    }
#ifdef BROKEN_OPENGL_BUILD
    QWidget::closeEvent(event);
#elif QT_VERSION < QT_VERSION_CHECK(5,4,0)
    QGLWidget::closeEvent(event);
#else
    QOpenGLWidget::closeEvent(event);
#endif
}

gGraphView::~gGraphView()
{
#ifndef BROKEN_OPENGL_BUILD
    doneCurrent();
#endif


    // Note: This will cause a crash if two graphs accidentally have the same name
    for (auto & graph : m_graphs) {
        delete graph;
    }

    delete m_tooltip;
    delete m_parent_tooltip;
    m_graphs.clear();
}

bool gGraphView::event(QEvent * event)
{
    if (event->type() == QEvent::Gesture) {
        return gestureEvent(static_cast<QGestureEvent *>(event));
    }
    return QWidget::event(event);
}

bool gGraphView::gestureEvent(QGestureEvent * event)
{
    if (QGesture *pinch = event->gesture(Qt::PinchGesture))
        pinchTriggered(static_cast<QPinchGesture *>(pinch));

    return true;
}


bool gGraphView::pinchTriggered(QPinchGesture * gesture)
{
    gGraph * graph = nullptr;
    int group =0;
        // just pick any graph then
        for (const auto & g : m_graphs) {
            if (!g) continue;
            if (!g->isEmpty()) {
                graph = g;
                group = graph->group();
                break;
            }
        }

    if (!graph) { return true; }

    Q_UNUSED(group)

    if (gesture->state() == Qt::GestureStarted) {
        pinch_min = m_minx;
        pinch_max = m_maxx;
    }

     int origin_px = gesture->centerPoint().x() - titleW();

     // could use this instead, and have it more dynamic

     static const double zoom_hard_limit = 500.0;

     qint64 min = pinch_min;
     qint64 max = pinch_max;

     int width = graph->m_rect.width() - graph->left - graph->right;

     double hardspan = graph->rmax_x - graph->rmin_x;
     double span = max - min;
     double ww = double(origin_px) / double(width);
     double origin = ww * span;

     double q = span / gesture->totalScaleFactor();

     if (q > hardspan) { q = hardspan; }

     if (q < hardspan / zoom_hard_limit) { q = hardspan / zoom_hard_limit; }

     min = min + origin - (q * ww);
     max = min + q;

     if (min < graph->rmin_x) {
         min = graph->rmin_x;
         max = min + q;
     }

     if (max > graph->rmax_x) {
         max = graph->rmax_x;
         min = max - q;
     }

     //extern const int max_history;

     SetXBounds(min, max, graph->m_group);
    return true;
}


void gGraphView::dumpInfo()
{
    QDate date = mainwin->getDaily()->getDate();
    QString text = "==================== CPAP Information Dump ====================";
    mainwin->log(text);

    Day * day = p_profile->GetGoodDay(date, MT_CPAP);
    if (day) {
        QDateTime dt=QDateTime::fromMSecsSinceEpoch(day->first(), QTimeZone::systemTimeZone());

        mainwin->log(QString("Available Channels for %1").arg(QLocale().toString(dt, "MMM dd yyyy")));
        QHash<schema::ChanType, QList<schema::Channel *> > list;

        for (const auto & sess : day->sessions) {
            for (auto it=sess->eventlist.begin(), end=sess->eventlist.end(); it != end; ++it) {
                ChannelID code = it.key();
                schema::Channel * chan = &schema::channel[code];
                list[chan->type()].append(chan);
            }
        }

        for (auto lit = list.begin(), end=list.end(); lit != end; ++lit) {
            switch (lit.key()) {
            case schema::DATA:
                text = "DATA: ";
                break;
            case schema::SETTING:
                text = "SETTING: ";
                break;
            case schema::FLAG:
                text = "FLAG: ";
                break;
            case schema::MINOR_FLAG:
                text = "MINOR_FLAG: ";
                break;
            case schema::SPAN:
                text = "SPAN: ";
                break;
            case schema::WAVEFORM:
                text = "WAVEFORM: ";
                break;
            case schema::UNKNOWN:
                text = "UNKNOWN: ";
                break;
            default:
                break;
            }
            QStringList str;
            for (const auto & chan : lit.value()) {
                str.append(chan->code());
            }
            str.sort();
            text.append(str.join(", "));
            mainwin->log(text);
        }
    }
}

// Render graphs with QPainter or pixmap caching, depending on preferences
void gGraphView::DrawTextQue(QPainter &painter)
{
    // process the text drawing queue
    int h,w;

    strings_drawn_this_frame += m_textque.size() + m_textqueRect.size();;

    for (const TextQue & q : m_textque) {
        // can do antialiased text via texture cache fine on mac
        // Just draw the fonts..
        painter.setPen(GraphTheme::ink(q.color));
        painter.setFont(*q.font);

        if (q.angle == 0) {
            painter.drawText(q.x, q.y, q.text);
        } else {
            #if (QT_VERSION >= QT_VERSION_CHECK(5,11,0))
                w = painter.fontMetrics().horizontalAdvance(q.text);
            #else
                w = painter.fontMetrics().width(q.text);
            #endif
            h = painter.fontMetrics().xHeight() + 2;

            painter.translate(q.x, q.y);
            painter.rotate(-q.angle);
            painter.drawText(floor(-w / 2.0)-6, floor(-h / 2.0), q.text);
            painter.rotate(+q.angle);
            painter.translate(-q.x, -q.y);
        }
    }
    m_textque.clear();

    ////////////////////////////////////////////////////////////////////////
    // Text Rectangle Queues..
    ////////////////////////////////////////////////////////////////////////

    for (const TextQueRect & q : m_textqueRect) {
        // Just draw the fonts..

        painter.setPen(GraphTheme::ink(q.color));
        painter.setFont(*q.font);

        if (q.angle == 0) {
            painter.drawText(q.rect, q.flags, q.text);
        } else {
            #if (QT_VERSION >= QT_VERSION_CHECK(5,11,0))
                w = painter.fontMetrics().horizontalAdvance(q.text);
            #else
                w = painter.fontMetrics().width(q.text);
            #endif
            h = painter.fontMetrics().xHeight() + 2;

            painter.translate(q.rect.x(), q.rect.y());
            painter.rotate(-q.angle);
            painter.drawText(floor(-w / 2.0), floor(-h / 2.0), q.text);
            painter.rotate(+q.angle);
            painter.translate(-q.rect.x(), -q.rect.y());
        }

    }
    m_textqueRect.clear();
}


const QString z__cacheStr = "%1:%2:%3";

void gGraphView::DrawTextQueCached(QPainter &painter)
{
    // process the text drawing queue
    int h,w;
    QString hstr;
    QPixmap pm;
    float xxx, yyy;
    const int buf = 8;
    int fonta = defaultfont->pointSize();
    int fontb = mediumfont->pointSize();
    int fontc = bigfont->pointSize();
    int size;


    for (const TextQue & q : m_textque) {
        // can do antialiased text via texture cache fine on mac
        // Generate the pixmap cache "key"
        size = (q.font == defaultfont) ? fonta : (q.font==mediumfont) ? fontb : (q.font == bigfont) ? fontc : q.font->pointSize();

        const QColor textColor = GraphTheme::ink(q.color);
        hstr = z__cacheStr.arg(q.text).arg(textColor.name(QColor::HexArgb)).arg(size);

        if (!QPixmapCache::find(hstr, &pm)) {

            QFontMetrics fm(*q.font);
            #if (QT_VERSION >= QT_VERSION_CHECK(5,11,0))
                w = painter.fontMetrics().horizontalAdvance(q.text);
            #else
                w = painter.fontMetrics().width(q.text);
            #endif
            h = fm.height()+buf;

            pm = QPixmap(w, h);
            pm.fill(Qt::transparent);

            QPainter imgpainter(&pm);

            imgpainter.setPen(textColor);
            imgpainter.setFont(*q.font);

            imgpainter.setRenderHint(QPainter::TextAntialiasing, q.antialias);
            imgpainter.drawText(0, h-buf, q.text);
            imgpainter.end();

            QPixmapCache::insert(hstr, pm);
        }

        h = pm.height();
        w = pm.width();
        if (q.angle != 0) {
            xxx = q.x - h - (h / 2);
            yyy = q.y + w / 2;

            xxx += 4;
            yyy += 4;

            painter.translate(xxx, yyy);
            painter.rotate(-q.angle);
            painter.drawPixmap(QRect(0, h / 2, w, h), pm);
            painter.rotate(+q.angle);
            painter.translate(-xxx, -yyy);
        } else {
            QRect r1(q.x - buf / 2 + 4, q.y - h + buf, w, h);
            painter.drawPixmap(r1, pm);
        }
    }
    ////////////////////////////////////////////////////////////////////////
    // Text Rectangle Queues..
    ////////////////////////////////////////////////////////////////////////

    for (const TextQueRect & q : m_textqueRect) {
        // can do antialiased text via texture cache fine on mac
        // Generate the pixmap cache "key"

        size = (q.font == defaultfont) ? fonta : (q.font==mediumfont) ? fontb : (q.font == bigfont) ? fontc : q.font->pointSize();

        const QColor textColor = GraphTheme::ink(q.color);
        hstr = z__cacheStr.arg(q.text).arg(textColor.name(QColor::HexArgb)).arg(size);

        if (!QPixmapCache::find(hstr, &pm)) {

            w = q.rect.width();
            h = q.rect.height();

            pm = QPixmap(w, h);

            pm.fill(Qt::transparent);

            QPainter imgpainter(&pm);

            imgpainter.setPen(textColor);
            imgpainter.setFont(*q.font);
            imgpainter.setRenderHint(QPainter::TextAntialiasing, true);
            imgpainter.drawText(QRect(0,0, w, h), q.flags, q.text);
            imgpainter.end();

            QPixmapCache::insert(hstr, pm);
        } else {
            h = pm.height();
            w = pm.width();
        }
        if (q.angle != 0) {
            xxx = q.rect.x() - h - (h / 2);
            yyy = q.rect.y() + w / 2;

            xxx += 4;
            yyy += 4;

            painter.translate(xxx, yyy);
            painter.rotate(-q.angle);
            painter.drawPixmap(QRect(0, h / 2, w, h), pm);
            painter.rotate(+q.angle);
            painter.translate(-xxx, -yyy);
        } else {
            painter.drawPixmap(q.rect,pm, QRect(0,0,w,h));
        }
    }

    strings_drawn_this_frame += m_textque.size() + m_textqueRect.size();;
    m_textque.clear();
    m_textqueRect.clear();
}

void gGraphView::AddTextQue(const QString &text, QRectF rect, quint32 flags, float angle, QColor color, QFont *font, bool antialias)
{
    m_textqueRect.append(TextQueRect(rect,flags,text,angle,color,font,antialias));
}

void gGraphView::AddTextQue(const QString &text, short x, short y, float angle, QColor color, QFont *font, bool antialias)
{
    m_textque.append(TextQue(x,y,angle,text,color,font,antialias));
}

void gGraphView::addGraph(gGraph *g, short group)
{
    if (!g) {
        qDebug() << "Attempted to add an empty graph!";
        return;
    }

    if (!m_graphs.contains(g)) {
        g->setGroup(group);
        m_graphs.push_back(g);

        if (!m_graphsbyname.contains(g->name())) {
            m_graphsbyname[g->name()] = g;
        } else {
            qDebug() << "Can't have two graphs with the same code string in the same GraphView!!";
        }

    }
}

// Calculate total height of all graphs including spacers
float gGraphView::totalHeight()
{
    float th = 0;

    for (const auto & g : m_graphs) {
        if (g->isEmpty() || (!g->visible())) { continue; }

        th += g->height() + graphGap();
    }

    return ceil(th);
}

float gGraphView::findTop(gGraph *graph)
{
    float th = -m_offsetY;

    for (const auto & g : m_graphs) {
        if (g == graph) { break; }

        if (g->isEmpty() || (!g->visible())) { continue; }

        th += g->height() * m_scaleY + graphGap();
    }

    return ceil(th);
}

float gGraphView::scaleHeight()
{
    float th = 0;

    for (const auto & graph : m_graphs) {
        if (graph->isEmpty() || (!graph->visible())) { continue; }

        th += graph->height() * m_scaleY + graphGap();
    }

    return ceil(th);
}

void gGraphView::updateScale()
{
    // A full-height screenshot draws at the scale shown on screen; the view is hidden
    // meanwhile, which would otherwise zero the scale here.
    if (m_tallCapture) {
        return;
    }

    if (!isVisible()) {
        m_scaleY = 0.0;
        return;
    }

    float th = totalHeight(); // height of all graphs
    float h = height();     // height of main widget


    if (th < h) {
        th -= graphGap();
    //    th -= visibleGraphs() * graphSpacer;   // compensate for spacer height
        m_scaleY = h / th;  // less graphs than fits on screen, so scale to fit
    } else {
        m_scaleY = 1.0;
    }

    updateScrollBar();
}


void gGraphView::resizeEvent(QResizeEvent *e)
{
#if (QT_VERSION >= QT_VERSION_CHECK(5,4,0)) && !defined(BROKEN_OPENGL_BUILD)
    // This ques a needed redraw event..
    QOpenGLWidget::resizeEvent(e);
#endif

    updateScale();

    if (m_scaleY > 0.0001) {
        for (auto & graph : m_graphs) {
            graph->resize(e->size().width(), graph->height() * m_scaleY);
        }
    }
    e->accept();
}

void gGraphView::scrollbarValueChanged(int val)
{
    if (m_offsetY != val) {
        m_offsetY = val;
#if QT_VERSION >= QT_VERSION_CHECK(5,4,0)
        update();
#else
        timedRedraw(); // do this on a timer?
#endif
    }
}

void gGraphView::GetRXBounds(qint64 &st, qint64 &et)
{
    for (const auto & graph : m_graphs) {
        if (graph->group() == 0) {
            st = graph->rmin_x;
            et = graph->rmax_x;
            break;
        }
    }
}

void gGraphView::resetZoom() {
    Overview *overvw = qobject_cast<Overview*>(caller);
    if (overvw) {
        overvw->on_zoomButton_clicked();
        return;
    }

    ResetBounds(true);
}

void gGraphView::ResetBounds(bool refresh) //short group)
{
    if (m_graphs.size() == 0) return;
    Q_UNUSED(refresh)
    qint64 m1 = 0, m2 = 0;
    gGraph *graph = nullptr;

    for (auto & g : m_graphs) {
        g->ResetBounds();

        if (!g->min_x) { continue; }

        graph = g;

        if (!m1 || g->min_x < m1) { m1 = g->min_x; }

        if (!m2 || g->max_x > m2) { m2 = g->max_x; }
    }


    if (!graph) {
        graph = m_graphs[0];
    }

    m_minx = graph->min_x;
    m_maxx = graph->max_x;

    updateScale();
}

void gGraphView::GetXBounds(qint64 &st, qint64 &et)
{
    st = m_minx;
    et = m_maxx;
}

// Supplies time range to all graph objects in linked group, refreshing if requested
void gGraphView::SetXBounds(qint64 minx, qint64 maxx, short group, bool refresh)
{
    bool changed= (minx!=m_minx)||(maxx!=m_maxx);
    if (maxx<=minx) {
        qDebug() << "Request Failed to setXbounds maxx<=minx" <<maxx <<minx;
        return;
    }

    for (auto & graph : m_graphs) {
        if ((graph->group() == group)) {
            graph->SetXBounds(minx, maxx);
        }
    }

    m_minx = minx;  // left and right edges of graph, in msec in epoch
    m_maxx = maxx;

    if (refresh) { timedRedraw(0); }
    if (changed) emit XBoundsChanged(minx ,maxx);
}

void gGraphView::updateScrollBar()
{
    if (!m_scrollbar || (m_graphs.size() == 0)) {
        return;
    }

    float th = scaleHeight(); // height of all graphs
    float h = height();     // height of main widget

    float vis = 0;

    for (const auto & graph : m_graphs) {
        vis += (graph->isEmpty() || !graph->visible()) ? 0 : 1;
    }

    if (th < h) { // less graphs than fits on screen

        m_scrollbar->setMaximum(0); // turn scrollbar off.

    } else {  // more graphs than fit on screen
        float avgheight = th / vis;
        m_scrollbar->setPageStep(avgheight);
        m_scrollbar->setSingleStep(avgheight / 8.0);
        m_scrollbar->setMaximum(th - height());

        if (m_offsetY > th - height()) {
            m_offsetY = th - height();
        }
    }
}

void gGraphView::setScrollBar(MyScrollBar *sb)
{
    m_scrollbar = sb;
    m_scrollbar->setMinimum(0);
    updateScrollBar();
    this->connect(m_scrollbar, SIGNAL(valueChanged(int)), SLOT(scrollbarValueChanged(int)));
}

bool gGraphView::renderGraphs(QPainter &painter)
{
    float px = m_offsetX;
    float py = -m_offsetY;
    int numgraphs = 0;
    float h, w;
    //ax=px;//-m_offsetX;

    if (viewHeight() < 40) return false;
    m_alignPainted.clear();

    if (m_scaleY < 0.0000001) {
        updateScale();
    }

    lines_drawn_this_frame = 0;
    quads_drawn_this_frame = 0;

    // Calculate the height of pinned graphs

    float pinned_height = 0; // pixel height total

    bool showTitle=!AppSetting->disableDailyGraphTitles();
    bool dailyGraph= mainwin->getDaily()->graphView() == this;
    for (auto & g : m_graphs) {
        if (dailyGraph) {
            // suppress graph titles in daily graphs based on user preferences
            g->setShowTitle(showTitle) ;
        }

        int minh = g->minHeight();
        if (g->height() < minh) {
            g->setHeight(minh);
        }
        if (g->isEmpty()) { continue; }

        if (!g->visible()) { continue; }

        if (!g->isPinned()) { continue; }

        h = drawnHeight(g);
        pinned_height += h + graphGap();
    }

    m_alignPinnedHeight = int(ceil(pinned_height));
    py += pinned_height; // start drawing at the end of pinned space

    // Draw non pinned graphs
    for (auto & g : m_graphs) {
        if (g->isEmpty()) { continue; }

        if (!g->visible()) { continue; }

        if (g->isPinned()) { continue; }

        numgraphs++;
        h = drawnHeight(g);

        // set clipping?

        if (py > viewHeight()) {
            break;    // we are done.. can't draw anymore
        }

        if ((py + h + graphGap()) >= 0) {
            w = viewWidth();
            int tw = 0; // (g->showTitle() ? titleWidth : 0);

            queGraph(g, px + tw, py, viewWidth() - tw, h);

            if ((m_graphs.size() > 1) && m_showsplitter && !cardLook()) {
                // draw the splitter handle

                painter.setPen(GraphTheme::ink(QColor(220, 220, 220, 255)));
                painter.drawLine(0, py + h, w, py + h);
                painter.setPen(GraphTheme::ink(QColor(158,158,158,255)));
                painter.drawLine(0, py + h + 1, w, py + h + 1);
                painter.setPen(GraphTheme::ink(QColor(240, 240, 240, 255)));
                painter.drawLine(0, py + h + 2, w, py + h + 2);

            }

        }

        py = ceil(py + h + graphGap());
    }

    // Physically draw the unpinned graphs
    for (const auto & g : m_drawlist) {
        g->paint(painter, QRegion(g->m_rect));
        noteAlignTarget(g);
    }
    m_drawlist.clear();

    if (m_graphs.size() > 1) {
        AppSetting->usePixmapCaching() ? DrawTextQueCached(painter) :DrawTextQue(painter);

        if (cardLook()) {
            // Cards carry their own background; hide what scrolled under the pinned ones
            painter.fillRect(0, 0, viewWidth(), pinned_height, QBrush(viewBackground()));
        } else {
            // Draw a gradient behind pinned graphs
            QLinearGradient linearGrad(QPointF(100, 100), QPointF(viewWidth() / 2, 100));
            linearGrad.setColorAt(0, GraphTheme::fill(QColor(216, 216, 255)));
            linearGrad.setColorAt(1, GraphTheme::background());

            painter.fillRect(0, 0, viewWidth(), pinned_height, QBrush(linearGrad));
        }
    }

    py = 0; // start drawing at top...

    // Draw Pinned graphs
    for (const auto & g : m_graphs) {
        if (g->isEmpty()) { continue; }

        if (!g->visible()) { continue; }

        if (!g->isPinned()) { continue; }

        h = drawnHeight(g);
        numgraphs++;

        if (py > viewHeight()) {
            break;    // we are done.. can't draw anymore
        }

        if ((py + h + graphGap()) >= 0) {
            w = viewWidth();
            int tw = 0; //(g->showTitle() ? titleWidth : 0);

            queGraph(g, px + tw, py, viewWidth() - tw, h);

            if ((m_graphs.size() > 1) && m_showsplitter && !cardLook()) {
                // draw the splitter handle
                painter.setPen(GraphTheme::ink(QColor(220, 220, 220, 255)));
                painter.drawLine(0, py + h, w, py + h);
                painter.setPen(GraphTheme::ink(QColor(128, 128, 128, 255)));
                painter.drawLine(0, py + h + 1, w, py + h + 1);
                painter.setPen(GraphTheme::ink(QColor(190, 190, 190, 255)));
                painter.drawLine(0, py + h + 2, w, py + h + 2);
            }

        }

        py = ceil(py + h + graphGap());
    }

    for (const auto & g : m_drawlist) {
        g->paint(painter, QRegion(g->m_rect));
        noteAlignTarget(g);
    }
    m_drawlist.clear();



    paintAlignFrames(painter);
    AppSetting->usePixmapCaching() ? DrawTextQueCached(painter) :DrawTextQue(painter);

    return numgraphs > 0;
}

#ifdef BROKEN_OPENGL_BUILD
void gGraphView::paintEvent(QPaintEvent *)
#else
void gGraphView::paintGL()
#endif
{

    if (!isVisible()) {
        // wtf is this even getting CALLED??
        return;
    }

    if (redrawtimer->isActive()) {
        redrawtimer->stop();
    }

    bool render_cube = false; //p_profile->appearance->animations(); // do something to

    if (width() <= 0) { return; }
    if (height() <= 0) { return; }


// Create QPainter object, note this is only valid from paintGL events!
    QPainter painter(this);
    bool graphs_drawn = paintView(painter);
    painter.end();


#ifndef BROKEN_OPENGL_BUILD
#if QT_VERSION < QT_VERSION_CHECK(5,4,0)
    swapBuffers();
#endif
#endif
    if (this->isVisible() && !graphs_drawn && render_cube) { // keep the cube spinning
        redrawtimer->setInterval(1000.0 / 50); // 50 FPS
        redrawtimer->setSingleShot(true);
        redrawtimer->start();
    }


}

QPixmap gGraphView::renderToRasterPixmap()
{
    // A QPixmap is a raster paint device, so the QPainter below never reaches OpenGL.
    // The graph layers draw only through QPainter, so this is the same picture paintGL()
    // puts on screen. Tagging the pixmap with the widget's ratio keeps the logical
    // coordinates the layers use while rendering at the display's native resolution.
    // (gGraphView::size() is the graph count, so the widget size is built explicitly.)
    const qreal dpr = devicePixelRatioF();
    QPixmap pixmap((QSizeF(width(), height()) * dpr).toSize());
    pixmap.setDevicePixelRatio(dpr);
    pixmap.fill(viewBackground());

    QPainter painter(&pixmap);
    paintView(painter);
    painter.end();
    return pixmap;
}

float gGraphView::drawnHeight(gGraph *g) const
{
    float h = g->height() * m_scaleY;
    if (m_tallOwnAxes) {
        // As for a popped-out graph: the time scale is added below, the plot keeps its height
        for (Layer *layer : g->m_layers) {
            if (layer->visible() && g->leavesAxisToPage(layer)) h += layer->minimumHeight();
        }
    }
    return h;
}

void gGraphView::beginTallCapture()
{
    if (m_tallCapture) return;
    m_tallCapture = true;
    m_tallOwnAxes = m_sharedXAxis;
    m_sharedXAxis = false;
    m_tallSavedOffsetY = m_offsetY;
    m_offsetY = 0;
}

int gGraphView::tallCaptureHeight(int needed) const
{
    // Drawing order, as in renderGraphs(): the pinned graphs, then the others
    QVector<float> heights;
    for (const bool pinned : { true, false }) {
        for (gGraph *g : m_graphs) {
            if (g->isEmpty() || !g->visible() || g->isPinned() != pinned) continue;
            heights.append(drawnHeight(g));
        }
    }
    return TallCapture::graphAreaHeight(heights, graphGap(), needed);
}

QPixmap gGraphView::renderTallRasterPixmap(const QSize &size)
{
    // See renderToRasterPixmap(). m_canvas makes the paint path lay the graphs out in a
    // rectangle of the given size instead of the widget's own.
    const qreal dpr = devicePixelRatioF();
    QPixmap pixmap((QSizeF(size) * dpr).toSize());
    pixmap.setDevicePixelRatio(dpr);
    pixmap.fill(viewBackground());

    m_canvas = size;
    QPainter painter(&pixmap);
    paintView(painter);
    painter.end();
    m_canvas = QSize();
    return pixmap;
}

void gGraphView::endTallCapture()
{
    if (!m_tallCapture) return;
    m_sharedXAxis = m_tallOwnAxes;
    m_offsetY = m_tallSavedOffsetY;
    m_tallOwnAxes = false;
    m_tallCapture = false;
    // The capture left the graphs' rectangles as drawn in the screenshot; the next paint puts
    // back the ones mouse handling and the page's time scale go by.
    redraw();
}

bool gGraphView::paintView(QPainter &painter)
{
#ifdef DEBUG_EFFICIENCY
    QElapsedTimer time;
    time.start();
#endif
    #if QT_VERSION < QT_VERSION_CHECK(6,0,0)
        painter.setRenderHint(QPainter::HighQualityAntialiasing, true);
        painter.setRenderHint(QPainter::TextAntialiasing, true);
    #else
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setRenderHint(QPainter::TextAntialiasing, true);
    #endif


    QRect bgrect(0, 0, viewWidth(), viewHeight());
    painter.fillRect(bgrect, QBrush(viewBackground()));

    bool graphs_drawn = true;

    lines_drawn_this_frame = 0;
    quads_drawn_this_frame = 0;
    strings_drawn_this_frame = 0;
    strings_cached_this_frame = 0;


    graphs_drawn = renderGraphs(painter);

//
//  Show message to user if no graphs available
//
    if (!graphs_drawn) {
        qDebug() << "gGraphView: No graphs drawn";

        QString txt;
        if (m_showAuthorMessage) {
            if (emptyText() == STR_Empty_Brick) {
                txt = QObject::tr("Your machine doesn't record data to graph in Daily View");
            } else {
                // not proud of telling them their machine is a Brick.. ;)
                txt = QObject::tr("There is no data to graph");
            }
        }
        qDebug() << "gGraphView:" + txt;

/*** This doesn't seem to do anything?
        if (! this->m_emptyimage.isNull()) {
            int x = viewWidth()/2 - this->m_emptyimage.width()/2;
            int y = viewHeight()/2 - this->m_emptyimage.height()/2;

            QRectF target(QRect(x, y, this->m_emptyimage.width(), this->m_emptyimage.height()));
            QRectF source(QRect(0, 0, this->m_emptyimage.width(), this->m_emptyimage.height()));
        }
***/

        QColor col = GraphTheme::ink(Qt::black);
        painter.setPen(col);

        QRectF rec(0,0,viewWidth(),0);
        // To put text in center of screen:

        painter.setFont(*mediumfont);
        rec = painter.boundingRect(rec, Qt::AlignHCenter | Qt::AlignBottom, txt);
        rec.moveBottom(viewHeight()-15);

        painter.drawText(rec, Qt::AlignCenter, txt);
    }

    // The page's status text: the line cursor's time, or the range shown while there is no line
    // cursor (it is switched off, or the mouse is not over the graphs)
    if (AppSetting->lineCursorMode() && hasCurrentTime()) {
       emit updateCurrentTime(graphs_drawn ? m_currenttime : 0.0F);
    } else {
       emit updateRange(graphs_drawn ? m_minx : 0.0F, m_maxx);
    }
    AppSetting->usePixmapCaching() ? DrawTextQueCached(painter) :DrawTextQue(painter);

    m_tooltip->paint(painter);
    m_parent_tooltip->paint(painter,viewWidth(), viewHeight() );
    emit painted();

#ifdef DEBUG_EFFICIENCY
    const int rs = 20;
    static double ring[rs] = {0};
    static int rp = 0;

    // Show FPS and draw time
    if (m_showsplitter && AppSetting->showPerformance()) {
        QString ss;
        qint64 ela = time.nsecsElapsed();
        double ms = double(ela) / 1000000.0;
        ring[rp++] = 1000.0 / ms;
        rp %= rs;
        double v = 0;

        for (int i = 0; i < rs; i++) {
            v += ring[i];
        }

        double fps = v / double(rs);
        ss = "Debug Mode " + QString::number(fps, 'f', 1) + "fps "
                + QString::number(lines_drawn_this_frame, 'f', 0) + " lines "
//                + QString::number(quads_drawn_this_frame, 'f', 0) + " quads "
                + QString::number(strings_drawn_this_frame, 'f', 0) + " strings "
                + QString::number(strings_cached_this_frame, 'f', 0) + " cached ";

        int w, h;
        // this uses tightBoundingRect, which is different on Mac than it is on Windows & Linux.
        GetTextExtent(ss, w, h);
        QColor col = Qt::white;

        if (m_graphs.size() > 0) {
            painter.fillRect(width() - m_graphs[0]->marginRight(), 0, m_graphs[0]->marginRight(), w, QBrush(col));
        }
#ifndef Q_OS_MAC
#endif
        AddTextQue(ss, width(), w / 2, 90, QColor(Qt::black), defaultfont);
        AppSetting->usePixmapCaching() ? DrawTextQueCached(painter) :DrawTextQue(painter);
    }

#endif

    return graphs_drawn;
}

QString gGraphView::getRangeInDaysString()
{
    QDateTime st = QDateTime::fromMSecsSinceEpoch(m_minx);
    QDateTime et = QDateTime::fromMSecsSinceEpoch(m_maxx);

    QDate std = st.date();
    QDate etd = et.date();

    if (std.year() == etd.year())
        return QLocale().toString(st, " d MMM") + " - " +  QLocale().toString(et, "d MMM yyyy");
    else
        return QLocale().toString(st, " d MMM yyyy") + " - " +  QLocale().toString(et, "d MMM yyyy");
}

QString gGraphView::getRangeString()
{
    QDateTime st = QDateTime::fromMSecsSinceEpoch(m_minx);
    QDateTime et = QDateTime::fromMSecsSinceEpoch(m_maxx);

    QDate std = st.date();
    QDate etd = et.date();

    // Format if Begin and End are on different days
    if (std != etd) {  // further adjust formatting if on different years
        if (std.year() == etd.year())
            return QLocale().toString(st, " d MMM [ HH:mm:ss") + " - " +  QLocale().toString(et, "HH:mm:ss ] d MMM yyyy");
        else
            return QLocale().toString(st, " d MMM yyyy [ HH:mm:ss") + " - " +  QLocale().toString(et, "HH:mm:ss ] d MMM yyyy");
    }

    // Range is within one (local) day
    qint64 diff = m_maxx - m_minx;
    QString fmt;

    if (diff > 60000) {
            fmt = "HH:mm:ss";
        } else {
            fmt = "HH:mm:ss:zzz";
        }
    QString txt = QLocale().toString(st, QObject::tr("d MMM yyyy [ %1 - %2 ]").arg(fmt).arg(et.toString(fmt))) ;

    return txt;

/***** WTF is this code trying to do?  Replaced by above 8/9/2019
    // a note about time zone usage here
    // even though this string will be displayed to the user
    // the graph is drawn using UTC times, so no conversion
    // is needed to format the date and time for the user
    // i.e. if the graph says the cursor is at 5pm, then that
    // is what we should display.
    // passing in UTC below is necessary to prevent QT
    // from automatically converting the time to local time
    QString fmt;

    qint64 diff = m_maxx - m_minx;

    if (diff > 86400000) {                  // 86400000 is one day, in milliseconds
        int days = ceil(double(m_maxx-m_minx) / 86400000.0);

        qint64 minx = floor(double(m_minx)/86400000.0);
        minx *= 86400000L;

        qint64 maxx = minx + 86400000L * qint64(days)-1;

        QDateTime st = QDateTime::fromMSecsSinceEpoch(minx, Qt::UTC);
        QDateTime et = QDateTime::fromMSecsSinceEpoch(maxx, Qt::UTC);

        QString txt = st.toString("d MMM") + " - " +  et.addDays(-1).toString("d MMM yyyy");
        return txt;
    } else if (diff > 60000) {
        fmt = "HH:mm:ss";
    } else {
        fmt = "HH:mm:ss:zzz";
    }

    QString txt = st.toString(QObject::tr("d MMM [ %1 - %2 ]").arg(fmt).arg(et.toString(fmt))) ;

    return txt;
*/
}

/*! Qt also sends this when the graphs are shown under a cursor that has not moved, e.g. after
 *  switching to the Daily tab. Without it, arrow keys went to the tab bar and changed tabs.
 */
void gGraphView::enterEvent(QEnterEvent * event)
{
    Q_UNUSED(event);
    takeHoverFocus();
}

QColor gGraphView::viewBackground() const
{
    return cardLook() ? Theme::color(Theme::Role::Page) : GraphTheme::background();
}

void gGraphView::leaveEvent(QEvent * event)
{
    Q_UNUSED(event);
    if (m_metaselect) {
        m_metaselect = false;
        timedRedraw(0);
    }

    // Drop the drawn tooltip with the mouse, so it can't linger beside a standard tooltip
    // shown by whatever widget the mouse moves to next.
    if (m_tooltip->visible()) {
        m_tooltip->cancel();
        timedRedraw(0);
    }

    // The line cursor goes with the mouse, whichever side it leaves by. Before, it went only at
    // the left and right, where the time held for a position outside the plot is not drawn, and
    // stayed when the mouse left at the top or bottom (GitLab #476).
    if (hasCurrentTime()) {
        clearCurrentTime();
        timedRedraw(0);
    }

    // Card look: the hover line, Details button and menu-button highlight go with the mouse too
    if (cardLook()) {
        m_mouse = QPoint(-1, -1);
        timedRedraw(0);
    }

    // Hand focus back to whatever had it before hovering. If nothing did, the graph keeps it.
    QWidget * previous = m_focusBeforeHover;
    m_focusBeforeHover = nullptr;
    if (hasFocus() && previous && previous->isVisible() && previous->isEnabled()) {
        previous->setFocus(Qt::OtherFocusReason);
    }
}

/*! Hovering used to call grabKeyboard(), which on X11 becomes a server-wide keyboard grab
 *  that also swallows window-manager keys such as Alt+Tab (GitLab #305). Plain focus gives
 *  the same "keys reach the graph without a click" behaviour on every platform.
 */
void gGraphView::takeHoverFocus()
{
    if (hasFocus() || !isActiveWindow()) {
        return;
    }

    QWidget * current = QApplication::focusWidget();
    if (current) {
        // Never pull focus out of a field the user may be typing in: it would interrupt
        // typing, drop the selection, and fire editingFinished/valueChanged handlers.
        QLineEdit * line = qobject_cast<QLineEdit *>(current);
        QTextEdit * text = qobject_cast<QTextEdit *>(current);
        QPlainTextEdit * plain = qobject_cast<QPlainTextEdit *>(current);
        QComboBox * combo = qobject_cast<QComboBox *>(current);
        if ((line && !line->isReadOnly())
                || (text && !text->isReadOnly())
                || (plain && !plain->isReadOnly())
                || (combo && combo->isEditable())
                || qobject_cast<QAbstractSpinBox *>(current)) {
            return;
        }
    }

    m_focusBeforeHover = current;
    setFocus(Qt::MouseFocusReason);
}


// For manual scrolling
void gGraphView::setOffsetY(int offsetY)
{
    if (m_offsetY != offsetY) {
        m_offsetY = offsetY;
        redraw(); //issue full redraw..
    }
}

// For manual X scrolling (not really needed)
void gGraphView::setOffsetX(int offsetX)
{
    if (m_offsetX != offsetX) {
        m_offsetX = offsetX;
        redraw(); //issue redraw
    }
}

void gGraphView::mouseMoveEvent(QMouseEvent *event)
{
    takeHoverFocus();

    #if QT_VERSION < QT_VERSION_CHECK(6,0,0)
        int x = event->x();
        int y = event->y();
    #else
        int x = event->position().x();
        int y = event->position().y();
    #endif

    m_mouse = QPoint(x, y);

    if (m_alignDragging) {
        emit alignDragMoved(double(x - m_alignDragStartX) * m_alignMsPerPx, m_alignMsPerPx);
        return;
    }
    if (m_scoringDragging && m_scoringGraph) {
        gGraph *g = m_scoringGraph;
        const int plotWidth = qMax(1, g->m_rect.width() - g->left - g->right);
        const double msPerPx = double(g->max_x - g->min_x) / plotWidth;
        const qint64 t = g->min_x + qint64((x - g->m_rect.left() - g->left) * msPerPx);
        m_scoringLive = ScoringResize::dragTo(m_scoringTarget, t, m_scoringBounds.first, m_scoringBounds.second);
        timedRedraw(0);
        return;
    }
    if (m_scoringMode && !(event->buttons() & Qt::LeftButton)) {
        // the resize cursor over a draggable edge
        if (scoringEdgeAt(QPoint(x, y), nullptr).kind != ScoringResize::Target::None) {
            setCursor(Qt::SizeHorCursor);
            m_scoringCursor = true;
            return;
        }
        if (m_scoringCursor) {
            m_scoringCursor = false;
            setCursor(Qt::ArrowCursor);
        }
    }

    if (cardLook()) {
        // Repaint when the mouse moves on or off a menu button, so its highlight follows
        gGraph *over = nullptr;
        for (const auto & g : m_graphs) {
            if (g->visible() && !g->isEmpty() && onMenuButton(g, x, y)) { over = g; break; }
        }
        if (over != m_menuHover) {
            m_menuHover = over;
            timedRedraw(0);
        }
    }

    if (m_sizer_dragging) { // Resize handle being dragged
        float my = y - m_sizer_point.y();
        float h = m_graphs[m_sizer_index]->height();
        h += my / m_scaleY;

        gGraph* graph = m_graphs[m_sizer_index];
        int minHeight = graph-> minHeight();
        if (h < minHeight) { h = minHeight; }   // past minimum height - reset to to minimum
        if ((h > minHeight) || ( graph->height() > minHeight)) {
            graph->setHeight(h);
            m_sizer_point.setX(x);
            m_sizer_point.setY(y);
            updateScrollBar();
            timedRedraw();
        }

        return;
    }

    if (m_graph_dragging) { // Title bar being dragged to reorder
        gGraph *p;
        int yy = m_sizer_point.y();
        bool empty;

        if (y < yy) {

            for (int i = m_graph_index - 1; i >= 0; i--) {
                if (m_graphs[i]->isPinned() != m_graphs[m_graph_index]->isPinned()) {
                    // fix cursor
                    continue;
                }

                empty = m_graphs[i]->isEmpty() || (!m_graphs[i]->visible());
                // swapping upwards.
                int yy2 = yy - graphGap() - m_graphs[i]->height() * m_scaleY;
                yy2 += m_graphs[m_graph_index]->height() * m_scaleY;

                if (y < yy2) {
                    p = m_graphs[m_graph_index];
                    m_graphs[m_graph_index] = m_graphs[i];
                    m_graphs[i] = p;

                    if (!empty) {
                        m_sizer_point.setY(yy - graphGap() - m_graphs[m_graph_index]->height()*m_scaleY);
                        redraw();
                    }

                    m_graph_index--;
                }

                if (!empty) { break; }

            }
        } else if (y > yy + graphGap() + m_graphs[m_graph_index]->height()*m_scaleY) {
            // swapping downwards
            for (int i = m_graph_index + 1; i < m_graphs.size(); i++) {
                if (m_graphs[i]->isPinned() != m_graphs[m_graph_index]->isPinned()) {
                    // fix cursor
                    continue;
                }

                empty = m_graphs[i]->isEmpty() || (!m_graphs[i]->visible());
                p = m_graphs[m_graph_index];
                m_graphs[m_graph_index] = m_graphs[i];
                m_graphs[i] = p;

                if (!empty) {
                    m_sizer_point.setY(yy + graphGap() + m_graphs[m_graph_index]->height()*m_scaleY);
                    timedRedraw();
                }

                m_graph_index++;

                if (!empty) { break; }
            }
        }

        return;
    }

    float py = 0, pinned_height = 0, h;
    bool done = false;

    // Do pinned graphs first
    for (const auto & graph : m_graphs) {

        if (graph->isEmpty() || !graph->visible() || !graph->isPinned()) {
            continue;
        }

        h = graph->height() * m_scaleY;
        pinned_height += h + graphGap();

        if (py > height()) {
            break;    // we are done.. can't draw anymore
        }

        if (!((y >= py + graph->top) && (y < py + h - graph->bottom))) {
            if (graph->isSelected()) {
                graph->deselect();
                timedRedraw(150);
            }
        }

        // Update Mouse Cursor shape
        if ((y >= py + h - 1) && (y < (py + h + graphGap()))) {
            this->setCursor(Qt::SplitVCursor);
            done = true;
        } else if ((y >= py + 1) && (y < py + h)) {
            if (!onTitle(x, y - py, 10)) {
                this->setCursor(Qt::ArrowCursor);
            } else {
                if (!cardLook()) {
                    m_tooltip->display(tr("Double click title to pin / unpin\nClick and drag to reorder graphs"), x + 10, y, TT_AlignLeft);
                    timedRedraw(0);
                }

                this->setCursor(Qt::OpenHandCursor);
            }


            m_horiz_travel += qAbs(x - m_lastxpos) + qAbs(y - m_lastypos);
            m_lastxpos = x;
            m_lastypos = y;

            graph->mouseMoveEvent(event);

            done = true;
        }

        py += h + graphGap();

    }

    py = -m_offsetY;
    py += pinned_height;

    // Propagate mouseMove events to relevant graphs
    if (!done)
        for (const auto & graph : m_graphs) {

            if (graph->isEmpty() || !graph->visible() || graph->isPinned()) {
                continue;
            }

            h = graph->height() * m_scaleY;

            if (py > height()) {
                break;    // we are done.. can't draw anymore
            }

            if (!((y >= py + graph->top) && (y < py + h - graph->bottom))) {
                if (graph->isSelected()) {
                    graph->deselect();
                    timedRedraw(150);
                }
            }

            // Update Mouse Cursor shape
            if ((y >= py + h - 1) && (y < (py + h + graphGap()))) {
                this->setCursor(Qt::SplitVCursor);
            } else if ((y >= py + 1) && (y < py + h)) {
                if (!onTitle(x, y - py, 10)) {
                    this->setCursor(Qt::ArrowCursor);
                } else {
                    if (!cardLook()) {
                        m_tooltip->display(tr("Double click title to pin / unpin\nClick and drag to reorder graphs"), x + 10, y, TT_AlignLeft);
                        timedRedraw(0);
                    }

                    this->setCursor(Qt::OpenHandCursor);
                }


                m_horiz_travel += qAbs(x - m_lastxpos) + qAbs(y - m_lastypos);
                m_lastxpos = x;
                m_lastypos = y;
                if (graph) {
                    graph->mouseMoveEvent(event);
                }
            }

            /*            else if (!m_button_down && (y >= py) && (y < py+m_graphs[i]->top)) {
                            // Mouse cursor is in top graph margin.
                        } else if (!m_button_down && (y >= py+h-m_graphs[i]->bottom) && (y <= py+h)) {
                            // Mouse cursor is in bottom grpah margin.
                        } else if (m_button_down || ((y >= py+m_graphs[i]->top) && (y < py + h-m_graphs[i]->bottom))) {
                            if (m_button_down || (x >= titleWidth+10)) { //(gYAxis::Margin-5)
                                this->setCursor(Qt::ArrowCursor);
                                m_horiz_travel+=qAbs(x-m_lastxpos)+qAbs(y-m_lastypos);
                                m_lastxpos=x;
                                m_lastypos=y;
                                QPoint p(x-titleWidth,y-py);
                                QMouseEvent e(event->type(),p,event->button(),event->buttons(),event->modifiers());

                                m_graphs[i]->mouseMoveEvent(&e);
                                if (!m_button_down && (x<=titleWidth+(gYAxis::Margin-5))) {
                                    if (m_graphsbytitle[STR_TR_EventFlags]==m_graphs[i]) {
                                        QVector<Layer *> & layers=m_graphs[i]->layers();
                                        gFlagsGroup *fg;
                                        for (int i=0;i<layers.size();i++) {
                                            if ((fg=dynamic_cast<gFlagsGroup *>(layers[i]))!=nullptr) {
                                                float bh=fg->barHeight();
                                                int count=fg->count();
                                                float yp=py+m_graphs[i]->marginTop();
                                                    yp=y-yp;
                                                float th=(float(count)*bh);
                                                if (yp>=0 && yp<th) {
                                                    int i=yp/bh;
                                                    if (i<count) {
                                                        ChannelID code=fg->visibleLayers()[i]->code();
                                                        QString ttip=schema::channel[code].description();
                                                        m_tooltip->display(ttip,x,y-20,AppSetting->tooltipTimeout());
                                                        redraw();
                                                    }
                                                }

                                                break;
                                            }
                                        }
                                    } else {
                                        if (!m_graphs[i]->units().isEmpty()) {
                                            m_tooltip->display(m_graphs[i]->units(),x,y-20,AppSetting->tooltipTimeout());
                                            redraw();
                                        }
                                    }
                                }
                            } else {

                                this->setCursor(Qt::OpenHandCursor);
                            }

                        } */

            py += h + graphGap();
        }

    if (m_alignMode && !m_button_down && alignGraphAt(m_mouse)) {
        setCursor(Qt::SizeHorCursor);
    }
}

Layer * gGraphView::findLayer(gGraph * graph, LayerType type)
{
    for (auto & layer : graph->m_layers) {
        if (layer->layerType() == type) {
            return layer;
        }
    }
    return nullptr;
}

class MyWidgetAction : public QWidgetAction
{
public:
    MyWidgetAction(ChannelID code, QObject * parent = nullptr) :QWidgetAction(parent), code(code) { chbox = nullptr; }
protected:
    virtual QWidget * createWidget(QWidget * /*parent*/) {
        connect(chbox, SIGNAL(toggled(bool)), this, SLOT(setChecked(bool)));
        connect(chbox, SIGNAL(clicked()), this, SLOT(trigger()));

        return chbox;
    }
    QCheckBox * chbox;
    ChannelID code;
};


MinMaxWidget::MinMaxWidget(gGraph * graph, QWidget *parent, bool overrideOnly)
:QWidget(parent), m_overrideOnly(overrideOnly), graph(graph)
{
    step = 1;
    createLayout();
}

void MinMaxWidget::selectOverride()
{
    graph->rec_miny = minbox->value();
    graph->rec_maxy = maxbox->value();
    if (graph->zoomY() != ZS_OVERRIDE || graph->dynamicScalingOn) {
        graph->setZoomY(ZS_OVERRIDE);
        emit overrideSelected();
    }
    graph->timedRedraw(0);
}

bool MinMaxWidget::eventFilter(QObject * watched, QEvent * event)
{
    // A click in Min or Max is enough to choose Override: the values shown are then in use,
    // changed or not (a range set earlier, or the Auto-Fit range offered for a first use)
    if (m_overrideOnly && event->type() == QEvent::MouseButtonPress) {
        selectOverride();
    }
    return QWidget::eventFilter(watched, event);
}

void MinMaxWidget::setStepFor(double min, double max)
{
    const double r = max - min;
    if (r > 400) {
        step = 50;
    } else if (r > 100) {
        step = 10;
    } else if (r > 50) {
        step = 5;
    } else {
        step = 1;
    }
    minbox->setSingleStep(step);
    maxbox->setSingleStep(step);
}

void MinMaxWidget::onMinChanged(double d)
{
    if (m_overrideOnly) {
        selectOverride();
        return;
    }
    graph->rec_miny = d;
    graph->timedRedraw(0);
}
void MinMaxWidget::onMaxChanged(double d)
{
    if (m_overrideOnly) {
        selectOverride();
        return;
    }
    graph->rec_maxy = d;
    graph->timedRedraw(0);
}
void MinMaxWidget::onResetClicked()
{
    if (m_overrideOnly) {
        EventDataType miny, maxy;
        graph->autoFitRange(miny, maxy);
        setStepFor(miny, maxy);
        setMin(miny);
        setMax(maxy);
        selectOverride();
        return;
    }

    ZoomyScaling tmp = graph->zoomY();
    graph->setZoomY(ZS_AUTO_FIT);
    EventDataType miny = graph->MinY(),
                  maxy = graph->MaxY();

    graph->roundY(miny, maxy);
    setMin(graph->rec_miny = miny);
    setMax(graph->rec_maxy = maxy);

    float r = maxy-miny;
    if (r > 400) {
        step = 50;
    } else if (r > 100) {
        step = 10;
    } else if (r > 50) {
        step = 5;
    } else {
        step = 1;
    }

    graph->setZoomY(tmp);
}

void MinMaxWidget::onComboChanged(int _idx)
{
    ZoomyScaling idx = static_cast<ZoomyScaling>(_idx) ;
    minbox->setEnabled(idx == ZS_OVERRIDE);
    maxbox->setEnabled(idx == ZS_OVERRIDE);
    reset->setEnabled(idx == ZS_OVERRIDE);

    graph->setZoomY(idx);

    if (idx == ZS_OVERRIDE) {
        if (qAbs(graph->rec_maxy - graph->rec_miny) < 0.0001) {
            onResetClicked();
        }
    }
}

void MinMaxWidget::createLayout()
{
    QGridLayout * layout = new QGridLayout;
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(4);

    combobox = new QComboBox(this);
    combobox->addItem(tr("Auto-Fit"), ZS_AUTO_FIT);
    combobox->addItem(tr("Defaults"), ZS_DEFAULT);
    combobox->addItem(tr("Override"), ZS_OVERRIDE);
    combobox->setToolTip(tr("The Y-Axis scaling mode, 'Auto-Fit' for automatic scaling, 'Defaults' for settings according to manufacturer, and 'Override' to choose your own."));
    connect(combobox, SIGNAL(activated(int)), this, SLOT(onComboChanged(int)));

    minbox = new QDoubleSpinBox(this);
    maxbox = new QDoubleSpinBox(this);

    minbox->setToolTip(tr("The Minimum Y-Axis value.. Note this can be a negative number if you wish."));
    maxbox->setToolTip(tr("The Maximum Y-Axis value.. Must be greater than Minimum to work."));

    int idx = graph->zoomY();
    combobox->setCurrentIndex(idx);
    // Card look: no mode list, and Min and Max are always ready for use
    const bool editable = m_overrideOnly || idx == ZS_OVERRIDE;
    if (m_overrideOnly) combobox->hide();

    minbox->setEnabled(editable);
    maxbox->setEnabled(editable);

    minbox->setAlignment(Qt::AlignRight);
    maxbox->setAlignment(Qt::AlignRight);

    minbox->setMinimum(-9999.0);
    maxbox->setMinimum(-9999.0);
    minbox->setMaximum(9999.99);
    maxbox->setMaximum(9999.99);
    double shownMin = graph->rec_miny;
    double shownMax = graph->rec_maxy;
    if (m_overrideOnly && qAbs(shownMax - shownMin) < 0.0001) {
        // No Override range has been set for this graph: offer the Auto-Fit range to start
        // from. It is only shown here; selectOverride() makes it the graph's range.
        EventDataType miny, maxy;
        graph->autoFitRange(miny, maxy);
        shownMin = miny;
        shownMax = maxy;
    }
    setMin(shownMin);
    setMax(shownMax);
    setStepFor(shownMin, shownMax);

    connect(minbox, SIGNAL(valueChanged(double)), this, SLOT(onMinChanged(double)));
    connect(maxbox, SIGNAL(valueChanged(double)), this, SLOT(onMaxChanged(double)));

    if (m_overrideOnly) {
        // A press on the text of a spin box goes to its line edit, one on its arrows to the box
        for (QDoubleSpinBox * box : {minbox, maxbox}) {
            box->installEventFilter(this);
            if (QLineEdit * edit = box->findChild<QLineEdit *>()) edit->installEventFilter(this);
        }
    }

    QLabel * label = new QLabel(tr("Scaling Mode"), this);
    QFont font = label->font();
    font.setBold(true);
    label->setFont(font);
    label->setAlignment(Qt::AlignCenter);
    // The mode list takes the first column in the Classic menu only
    const int col = m_overrideOnly ? 0 : 1;
    if (m_overrideOnly) {
        label->hide();
    } else {
        layout->addWidget(label,0,0);
        layout->addWidget(combobox,1,0);
    }

    label = new QLabel(STR_TR_Min);
    label->setFont(font);
    label->setAlignment(Qt::AlignCenter);
    layout->addWidget(label,0,col);
    layout->addWidget(minbox,1,col);

    label = new QLabel(STR_TR_Max);
    label->setFont(font);
    label->setAlignment(Qt::AlignCenter);
    layout->addWidget(label,0,col+1);
    layout->addWidget(maxbox,1,col+1);

    reset = new QToolButton(this);
    reset->setIcon(QIcon(":/icons/refresh.png"));
    reset->setToolTip(tr("This button resets the Min and Max to match the Auto-Fit"));
    reset->setEnabled(editable);

    layout->addWidget(reset,1,col+2);
    connect(reset, SIGNAL(clicked()), this, SLOT(onResetClicked()));
    this->setLayout(layout);
}

void gGraphView::onAlignAction()
{
    if (m_alignMenuGraph) emit alignRequestedForGraph(m_alignMenuGraph);
}

void gGraphView::setAlignMode(bool on, const QSet<QString>& targetGraphNames)
{
    m_alignMode = on;
    m_alignTargets = on ? targetGraphNames : QSet<QString>();
    m_alignDragging = false;
    m_alignEscPressed = false;
    m_alignPainted.clear();
    m_tooltip->cancel();
    if (!on) setCursor(Qt::ArrowCursor);
    timedRedraw(0);
}

void gGraphView::showAlignLabel(const QString& text)
{
    m_tooltip->display(text, m_mouse.x() + 16, m_mouse.y() - 28, TT_AlignLeft, 60000, true);
    timedRedraw(0);
}

gGraph *gGraphView::alignGraphAt(const QPoint &pos) const
{
    // Pinned graphs are painted after the scrolling ones, so the last match is the one on top.
    for (int i = m_alignPainted.size() - 1; i >= 0; --i) {
        if (m_alignPainted[i].second.contains(pos)) return m_alignPainted[i].first;
    }
    return nullptr;
}

QRect gGraphView::alignHitRect(const QRect &plotRect, bool pinned, int pinnedHeight, const QSize &viewSize)
{
    const QRect visible = pinned
        ? QRect(QPoint(0, 0), viewSize)
        : QRect(0, pinnedHeight, viewSize.width(), viewSize.height() - pinnedHeight);
    return plotRect.intersected(visible);
}

void gGraphView::noteAlignTarget(gGraph *g)
{
    if (!m_alignMode || !m_alignTargets.contains(g->name())) return;
    // g->left/right hold the plot-area margins computed by the paint() that just ran.
    const QRect &r = g->m_rect;
    const QRect plot(r.left() + g->left, r.top(), r.width() - g->left - g->right, r.height());
    const QRect hit = alignHitRect(plot, g->isPinned(), m_alignPinnedHeight, QSize(width(), height()));
    if (!hit.isEmpty()) m_alignPainted.append(qMakePair(g, hit));
}

void gGraphView::paintAlignFrames(QPainter &painter)
{
    if (!m_alignMode) return;
    painter.save();
    painter.setPen(QPen(QColor(24, 95, 165), 2, Qt::DashLine));
    painter.setBrush(Qt::NoBrush);
    for (const auto &painted : m_alignPainted) {
        const QRect &r = painted.second;
        painter.drawRect(r.adjusted(1, 1, -1, -1));
        painter.drawText(r.left() + 6, r.top() + 16, QString(QChar(0x21C4)));   // ⇄
    }
    painter.restore();
}

void gGraphView::populateMenu(gGraph * graph)
{
    QAction * action;
    m_hideGraphAction->setVisible(!graph->isSnapshot());
    m_eventTypes->clear();
    for (Layer *layer : graph->layers()) {
        auto *flags = dynamic_cast<gFlagsGroup *>(layer);
        if (!flags) continue;
        for (gFlagsLine *line : flags->visibleLayers()) {
            const ChannelID code = line->code();
            auto &channel = schema::channel[code];
            auto *row = new QWidgetAction(m_eventTypes);
            auto *box = new QCheckBox(channel.fullname(), m_eventTypes);
            row->setData(code);
            row->setCheckable(true);
            row->setDefaultWidget(box);
            box->setChecked(channel.enabled());
            box->setToolTip(channel.description());
            StayOpenMenu::reportClicks(box, row, m_eventTypes);
            m_eventTypes->addAction(row);
        }
        break;
    }
    m_eventTypes->menuAction()->setVisible(!m_eventTypes->actions().isEmpty());

    m_alignMenuGraph = graph;
    align_action->setVisible(m_alignMenuPredicate && !graph->isSnapshot() && m_alignMenuPredicate(graph));

    if (graph->isSnapshot()) {
        snap_action->setText(tr("Remove Clone"));
        snap_action->setData(graph->name()+"|remove");
    } else {
        snap_action->setText(tr("Clone %1 Graph").arg(graph->title()));
        snap_action->setData(graph->name()+"|snapshot");
    }

    // Menu title fonts
    QFont font = QApplication::font();
    font.setBold(true);
    font.setPointSize(font.pointSize() + 3);

    gLineChart * lc = dynamic_cast<gLineChart *>(findLayer(graph,LT_LineChart));
    m_showDesatFill->setVisible(graph->name() == STR_GRAPH_Oxi_SPO2);
    {
        const QSignalBlocker blocker(m_showDesatFill);
        m_showDesatFill->setChecked(AppSetting && AppSetting->showDesatFill());
    }
    m_nasalSmoothing->menuAction()->setVisible(graph->name() == QStringLiteral("NasalFlow"));
    const double hz = AppSetting ? AppSetting->nasalFlowFilterHz() : 0;
    for (QAction *action : m_nasalSmoothing->actions()) action->setChecked(action->data().toDouble() == hz);
    #ifndef REMOVE_FITNESS
    gOverviewGraph * sc = dynamic_cast<gOverviewGraph *>(findLayer(graph,LT_SummaryChart));
    #endif
    gSummaryChart * stg = dynamic_cast<gSummaryChart *>(findLayer(graph,LT_Overview));

    limits_menu->clear();
    // Card look: Session Times has no scale to override (its axis is the time of day)
    const bool fixedScale = cardLook() && dynamic_cast<gSessionTimesChart *>(stg);
    #ifndef REMOVE_FITNESS
    if ((lc || sc || stg) && !fixedScale)
    #else
    if ((lc || stg) && !fixedScale)
    #endif
    {
        QWidgetAction * widget = new QWidgetAction(this);
        // Card look: Min, Max and reset only; using them selects Override (see MinMaxWidget)
        MinMaxWidget * minmax = new MinMaxWidget(graph, this, cardLook());
        if (cardLook()) {
            connect(minmax, &MinMaxWidget::overrideSelected, this, [this] { updateScaleTicks(m_menuGraph); });
        }

        widget->setDefaultWidget(minmax);

        limits_menu->addAction(widget);
        limits_menu->menuAction()->setVisible(true);
    } else {
        limits_menu->menuAction()->setVisible(false);
    }

    // First check for any linechart for this graph..
    if (lc) {
        lines_menu->clear();
        for (int i=0, end=lc->m_dotlines.size(); i < end; i++) {
            const DottedLine & dot = lc->m_dotlines[i];

            if (!lc->m_enabled[dot.code]) continue;

            #if defined(ENABLE_ALWAYS_ON_ZERO_RED_LINE_FLOW_RATE)
            // if red line is always on then there is no need for the button to turn it on /off
            // skip creating UI to change value.   or turn enabled off.
            if (lc->code() == CPAP_FlowRate) continue;
            #endif

            schema::Channel &chan = schema::channel[dot.code];

            if (dot.available) {

                QWidgetAction * widget = new QWidgetAction(context_menu);

                QCheckBox *chbox = new QCheckBox(chan.calc[dot.type].label(), context_menu);
                chbox->setMouseTracking(true);
                chbox->setStyleSheet(QString("QCheckBox { padding-left: 5px; padding-top: 3px; padding-bottom: 3px; spacing: 5px; }"
                             "QCheckBox:hover { background: %1; }"
                             "QCheckBox::indicator { width: 16px; height: 16px; border: 1px solid #888888; border-radius: 3px; background-color: white; }"
                             "QCheckBox::indicator:checked { background-color: #0078d4; border-color: #005a9e; image: url(:/icons/white_tick.png); }")
                            .arg(QApplication::palette().highlight().color().name()));

                widget->setDefaultWidget(chbox);

                widget->setCheckable(true);
                widget->setData(QString("%1|%2").arg(graph->name()).arg(i));

                connect(chbox, SIGNAL(toggled(bool)), widget, SLOT(setChecked(bool)));
                StayOpenMenu::reportClicks(chbox, widget, lines_menu);

                bool b = lc->m_dot_enabled[dot.code][dot.type]; //chan.calc[dot.type].enabled;
                chbox->setChecked(b);
                lines_menu->addAction(widget);
            }
        }

        lines_menu->menuAction()->setVisible(lines_menu->actions().size() > 0);

        if (lines_menu->actions().size() > 0) {
            lines_menu->insertSeparator(lines_menu->actions()[0]);
            action = new QAction(QString("%1").arg(graph->title()), lines_menu);
            lines_menu->insertAction(lines_menu->actions()[0], action);
            action->setFont(font);
            action->setData(QString(""));
            action->setEnabled(false);

        }

        //////////////////////////////////////////////////////////////////////////////////////
        // Populate Plots Menus
        //////////////////////////////////////////////////////////////////////////////////////

        plots_menu->clear();

        for (const auto code : lc->m_codes) {
            if (lc->m_day && !lc->m_day->channelHasData(code)) continue;

            QWidgetAction * widget = new QWidgetAction(context_menu);

            QCheckBox *chbox = new QCheckBox(schema::channel[code].label(), context_menu);
            chbox->setMouseTracking(true);
            chbox->setToolTip(schema::channel[code].description());
            chbox->setStyleSheet(QString("QCheckBox { padding-left: 5px; padding-top: 3px; padding-bottom: 3px; spacing: 5px; }"
                             "QCheckBox:hover { background: %1; }"
                             "QCheckBox::indicator { width: 16px; height: 16px; border: 1px solid #888888; border-radius: 3px; background-color: white; }"
                             "QCheckBox::indicator:checked { background-color: #0078d4; border-color: #005a9e; image: url(:/icons/white_tick.png); }")
                            .arg(QApplication::palette().highlight().color().name()));


            widget->setDefaultWidget(chbox);

            widget->setCheckable(true);
            widget->setData(QString("%1|%2").arg(graph->name()).arg(code));

            connect(chbox, SIGNAL(toggled(bool)), widget, SLOT(setChecked(bool)));
            StayOpenMenu::reportClicks(chbox, widget, plots_menu);

            bool b = lc->m_enabled[code];
            chbox->setChecked(b);

            plots_menu->addAction(widget);
        }

        plots_menu->menuAction()->setVisible((plots_menu->actions().size() > 1));

        if (plots_menu->actions().size() > 0) {
            plots_menu->insertSeparator(plots_menu->actions()[0]);
            action = new QAction(QString("%1").arg(graph->title()), plots_menu);
            plots_menu->insertAction(plots_menu->actions()[0], action);

            action->setFont(font);
            action->setData(QString(""));
            action->setEnabled(false);
        }

        //////////////////////////////////////////////////////////////////////////////////////
        // Populate Event Menus
        //////////////////////////////////////////////////////////////////////////////////////
        oximeter_menu->clear();
        cpap_menu->clear();

        using namespace schema;
        quint32 showflags = schema::FLAG | schema::MINOR_FLAG | schema::SPAN;
        if (p_profile->general->showUnknownFlags()) showflags |= schema::UNKNOWN;
        QList<ChannelID> chans = lc->m_day->getSortedMachineChannels(showflags);

        QHash<MachineType, int> Vis;

        for (const auto code : chans) {
            schema::Channel & chan = schema::channel[code];

            QWidgetAction * widget = new QWidgetAction(context_menu);

            QCheckBox *chbox = new QCheckBox(schema::channel[code].fullname(), context_menu);
            chbox->setPalette(context_menu->palette());
            chbox->setMouseTracking(true);
            chbox->setToolTip(schema::channel[code].description());
            chbox->setStyleSheet(QString("QCheckBox { padding-left: 5px; padding-top: 3px; padding-bottom: 3px; spacing: 5px; }"
                             "QCheckBox:hover { background: %1; }"
                             "QCheckBox::indicator { width: 16px; height: 16px; border: 1px solid #888888; border-radius: 3px; background-color: white; }"
                             "QCheckBox::indicator:checked { background-color: #0078d4; border-color: #005a9e; image: url(:/icons/white_tick.png); }")
                            .arg(QApplication::palette().highlight().color().name()));

            widget->setDefaultWidget(chbox);

            widget->setCheckable(true);
            widget->setData(QString("%1|%2").arg(graph->name()).arg(code));

            connect(chbox, SIGNAL(toggled(bool)), widget, SLOT(setChecked(bool)));
            StayOpenMenu::reportClicks(chbox, widget, chan.machtype() == MT_OXIMETER ? oximeter_menu : cpap_menu);

            bool b = lc->m_flags_enabled[code];
            chbox->setChecked(b);
            Vis[chan.machtype()] += b ? 1 : 0;

            action = nullptr;
            if (chan.machtype() == MT_OXIMETER) {
                oximeter_menu->insertAction(nullptr, widget);
            } else if ( chan.machtype() == MT_CPAP) {
                cpap_menu->insertAction(nullptr,widget);
            }
        }

        QString HideAllEvents = QObject::tr("Hide All Events");
        QString ShowAllEvents = QObject::tr("Show All Events");

        oximeter_menu->menuAction()->setVisible(oximeter_menu->actions().size() > 0);
        cpap_menu->menuAction()->setVisible(cpap_menu->actions().size() > 0);


        if (cpap_menu->actions().size() > 0) {
            cpap_menu->addSeparator();
            if (Vis[MT_CPAP] > 0) {
                action = cpap_menu->addAction(HideAllEvents);
                action->setData(QString("%1|HideAll:CPAP").arg(graph->name()));
            } else {
                action = cpap_menu->addAction(ShowAllEvents);
                action->setData(QString("%1|ShowAll:CPAP").arg(graph->name()));
            }

            // Show CPAP Events menu Header...
            cpap_menu->insertSeparator(cpap_menu->actions()[0]);
            action = new QAction(QString("%1").arg(graph->title()), cpap_menu);
            cpap_menu->insertAction(cpap_menu->actions()[0], action);
            action->setFont(font);
            action->setData(QString(""));
            action->setEnabled(false);
        }
        if (oximeter_menu->actions().size() > 0) {
            oximeter_menu->addSeparator();
            if (Vis[MT_OXIMETER] > 0) {
                action = oximeter_menu->addAction(HideAllEvents);
                action->setData(QString("%1|HideAll:OXI").arg(graph->name()));
            } else {
                action = oximeter_menu->addAction(ShowAllEvents);
                action->setData(QString("%1|ShowAll:OXI").arg(graph->name()));
            }

            oximeter_menu->insertSeparator(oximeter_menu->actions()[0]);
            action = new QAction(QString("%1").arg(graph->title()), oximeter_menu);
            oximeter_menu->insertAction(oximeter_menu->actions()[0], action);
            action->setFont(font);
            action->setData(QString(""));
            action->setEnabled(false);
        }

    } else {
        lines_menu->clear();
        lines_menu->menuAction()->setVisible(false);
        plots_menu->clear();
        plots_menu->menuAction()->setVisible(false);
        oximeter_menu->clear();
        oximeter_menu->menuAction()->setVisible(false);
        cpap_menu->clear();
        cpap_menu->menuAction()->setVisible(false);
    }

    if (stg && cardLook()) {
        // An Overview graph's dotted lines, each with its value for the dates on screen
        lines_menu->clear();
        const QVector<SummaryLine> lines = stg->lines(true);     // the menu shows every line's value
        for (const SummaryLine &line : lines) {
            QWidgetAction * widget = new QWidgetAction(context_menu);
            // A dash for a line the dates on screen have no figure for
            const QString value = line.available ? QString::number(line.value, 'f', 2) : QString(QChar(0x2014));
            QCheckBox *chbox = new QCheckBox(QString("%1  (%2)").arg(line.label, value), context_menu);
            chbox->setMouseTracking(true);
            chbox->setChecked(line.enabled);
            // A sample of the line, in its colour
            QPixmap sample(24, 12);
            sample.fill(Qt::transparent);
            {
                QPainter samplePainter(&sample);
                samplePainter.setPen(QPen(QBrush(GraphTheme::ink(line.color)), 3, Qt::DotLine));
                samplePainter.drawLine(1, 6, 23, 6);
            }
            chbox->setIcon(QIcon(sample));
            chbox->setIconSize(sample.size());
            widget->setDefaultWidget(chbox);
            // Checkable, so a click beside the box ticks it too and the menu stays open
            // (StayOpenMenu); the box's toggled() below does the work, not onLinesClicked()
            widget->setCheckable(true);
            widget->setChecked(line.enabled);
            connect(chbox, &QCheckBox::toggled, widget, &QAction::setChecked);
            const int id = line.id;
            connect(chbox, &QCheckBox::toggled, this, [this, stg, id](bool on) {
                stg->setLineEnabled(id, on);
                emit summaryLinesChanged();
                timedRedraw(0);
            });
            lines_menu->addAction(widget);
        }
        lines_menu->menuAction()->setVisible(!lines.isEmpty());
    }
}

void gGraphView::onSnapshotGraphToggle()
{
    QString name = snap_action->data().toString().section("|",0,0);
    QString cmd = snap_action->data().toString().section("|",-1).toLower();
    auto it = m_graphsbyname.find(name);
    if (it == m_graphsbyname.end()) return;

    gGraph * graph = it.value();

    if (cmd == "snapshot") {

        QString basename = name+";";
        if (graph->m_day) {
            // append the date of the graph's left edge to the snapshot name
            // so the user knows what day the snapshot starts
            // because the name is displayed to the user, use local time
            QDateTime date = QDateTime::fromMSecsSinceEpoch(graph->min_x, QTimeZone::systemTimeZone());
            basename += date.date().toString(QLocale::system().dateFormat(QLocale::LongFormat));
        }
        QString newname;

        // Find a new name.. How many snapshots for each graph counts as stupid?
        for (int i=1;i < 100;i++) {
            newname = basename+" ("+QString::number(i)+")";

            it = m_graphsbyname.find(newname);
            if (it == m_graphsbyname.end()) {
                break;
            }
        }

        QString newtitle;
        bool fnd = false;
        // someday, some clown will keep adding new graphs to break this..
        for (int i=1; i < 100; i++) {
            newtitle = graph->title()+"-"+QString::number(i);
            fnd = false;
            for (const auto & graph : m_graphs) {
                if (graph->title() == newtitle) {
                    fnd = true;
                    break;
                }
            }
            if (!fnd) break;
        }
        if (fnd) {
            // holy crap.. what patience. but not what I meant by as many as you like ;)
            return;
        }

        gGraph * newgraph = new gGraph(newname, nullptr, newtitle, graph->units(), graph->height(), graph->group());
        newgraph->setHeight(graph->height());

        short group = 0;
        m_graphs.insert(m_graphs.indexOf(graph)+1, newgraph);
        m_graphsbyname[newname] = newgraph;
        newgraph->m_graphview = this;

        for (const auto & l : graph->m_layers) {
            Layer * layer = l->Clone();
            if (layer) {
                newgraph->m_layers.append(layer);
            }
        }

        for (const auto & g : m_graphs) {
            group = qMax(g->group(), group);
        }
        newgraph->setGroup(group+1);

        newgraph->setDay(graph->m_day);
        if (graph->m_day) {
            graph->m_day->incUseCounter();
        }
        newgraph->min_x = graph->min_x;
        newgraph->max_x = graph->max_x;
        if (graph->blockZoom()) {
            newgraph->setBlockZoom(graph->blockZoom());
            newgraph->setBlockSelect(true);
        }
        if (graph->blockSelect()) {
            newgraph->setBlockSelect(true);
        }
        newgraph->setZoomY(graph->zoomY());

        newgraph->setSnapshot(true);

        emit GraphsChanged();

        updateScale();
        timedRedraw(0);
    } else if (cmd == "remove") {
        if (graph->m_day) {
            graph->m_day->decUseCounter();
            if (graph->m_day->useCounter() == 0) {
            }
        }
        m_graphsbyname.remove(graph->name());
        m_graphs.removeAll(graph);
        delete graph;

        updateScale();
        timedRedraw(0);

        emit GraphsChanged();
    }
    qDebug() << cmd << name;
}

bool gGraphView::hasSnapshots()
{
    bool snap = false;
    for (const auto & graph : m_graphs) {
        if (graph->isSnapshot()) {
            snap = true;
            break;
        }
    }
    return snap;
}


void gGraphView::onPlotsClicked(QAction *action)
{
    QString name = action->data().toString().section("|",0,0);
    ChannelID code = action->data().toString().section("|",-1).toInt();

    auto it = m_graphsbyname.find(name);
    if (it == m_graphsbyname.end()) return;

    gGraph * graph = it.value();

    gLineChart * lc = dynamic_cast<gLineChart *>(findLayer(graph, LT_LineChart));

    if (!lc) return;

    lc->m_enabled[code] = !lc->m_enabled[code];
    graph->min_y = graph->MinY();
    graph->max_y = graph->MaxY();
    graph->timedRedraw(0);
}

void gGraphView::onOverlaysClicked(QAction *action)
{
    QString name = action->data().toString().section("|",0,0);
    QString data = action->data().toString().section("|",-1);
    auto it = m_graphsbyname.find(name);
    if (it == m_graphsbyname.end()) return;
    gGraph * graph = it.value();

    gLineChart * lc = dynamic_cast<gLineChart *>(findLayer(graph, LT_LineChart));

    if (!lc) return;

    bool ok;
    ChannelID code = data.toInt(&ok);
    if (ok) {
        // Just toggling a flag on/off
        bool b = ! lc->m_flags_enabled[code];
        lc->m_flags_enabled[code] = b;
        QWidgetAction * widget = qobject_cast<QWidgetAction *>(action);
        if (widget) {
            widget->setChecked(b);
        }
        timedRedraw(0);
        return;
    }

    QString hideall = data.section(":",0,0);

    if ((hideall == "HideAll") || (hideall == "ShowAll")) {

        bool value = (hideall == "HideAll") ? false : true;
        QString group = data.section(":",-1).toUpper();
        MachineType mtype;
        if (group == "CPAP") mtype = MT_CPAP;
        else if (group == "OXI") mtype = MT_OXIMETER;
        else mtype = MT_UNKNOWN;

        // First toggle the actual flag bits
        for (auto it=lc->m_flags_enabled.begin(), end=lc->m_flags_enabled.end(); it != end; ++it) {
            if (schema::channel[it.key()].machtype() == mtype) {
                lc->m_flags_enabled[it.key()] = value;
            }
        }

        // Now toggle the menu actions.. bleh
        if (mtype == MT_CPAP) {
            for (auto & action : cpap_menu->actions()) {
                if (action->isCheckable())  {
                    action->setChecked(value);
                }
            }
        } else if (mtype == MT_OXIMETER) {
            for (auto & action : oximeter_menu->actions()) {
                if (action->isCheckable())  {
                    action->setChecked(value);
                }
            }
        }
    }

}


void gGraphView::onLinesClicked(QAction *action)
{
    QString name = action->data().toString().section("|",0,0);
    QString data = action->data().toString().section("|",-1);

    auto it = m_graphsbyname.find(name);
    if (it == m_graphsbyname.end()) return;

    gGraph * graph = it.value();

    gLineChart * lc = dynamic_cast<gLineChart *>(findLayer(graph, LT_LineChart));

    if (!lc) return;

    bool ok;
    int i = data.toInt(&ok);
    if (ok) {
        DottedLine & dot = lc->m_dotlines[i];
        schema::Channel &chan = schema::channel[dot.code];

        chan.calc[dot.type].enabled = !chan.calc[dot.type].enabled;
        lc->m_dot_enabled[dot.code][dot.type] = !lc->m_dot_enabled[dot.code][dot.type];

    }
    timedRedraw(0);
}


bool gGraphView::scoringDragPreview(ScoringResize::Target *target, QPair<qint64, qint64> *live) const
{
    if (!m_scoringDragging) return false;
    if (target) *target = m_scoringTarget;
    if (live) *live = m_scoringLive;
    return true;
}

ScoringResize::Target gGraphView::scoringEdgeAt(const QPoint &pos, gGraph **graph)
{
    if (!m_scoringMode || !m_scoringResult) return {};
    for (const auto &g : m_graphs) {
        if (!g || !g->visible() || !g->m_rect.contains(pos)) continue;
        const bool nasal = g->name() == QStringLiteral("NasalFlow");
        if (!nasal && g->name() != STR_GRAPH_FlowRate) continue;
        const int plotLeft = g->m_rect.left() + g->left;
        const int plotWidth = qMax(1, g->m_rect.width() - g->left - g->right);
        const bool boxes = gManualScoringLayer::showsBoxes(true, true, g->blockZoom())
                           && (g->max_x - g->min_x) <= gManualScoringLayer::kBoxRangeMs;
        if (graph) *graph = g;
        return ScoringResize::hit(*m_scoringResult, g->min_x, g->max_x, plotWidth, pos.x() - plotLeft, boxes, nasal);
    }
    return {};
}

void gGraphView::mousePressEvent(QMouseEvent *event)
{
    // An explicit click claims focus for good, so leaving the graph must not hand it back.
    m_focusBeforeHover = nullptr;

    #if QT_VERSION < QT_VERSION_CHECK(6,0,0)
        int x = event->x();
        int y = event->y();
    #else
        int x = event->position().x();
        int y = event->position().y();
    #endif

    if (m_alignMode && (event->button() == Qt::LeftButton)) {
        if (gGraph *g = alignGraphAt(QPoint(x, y))) {
            const int plotWidth = qMax(1, g->m_rect.width() - g->left - g->right);
            m_alignMsPerPx = double(g->max_x - g->min_x) / double(plotWidth);
            m_alignDragStartX = x;
            m_alignDragging = true;
            m_tooltip->cancel();
            setCursor(Qt::SizeHorCursor);
            emit alignDragStarted();
            return;
        }
    }

    // manual scoring: an edge of an event box or excluded stretch is dragged, not zoomed into
    if (m_scoringMode && (event->button() == Qt::LeftButton)) {
        gGraph *g = nullptr;
        const ScoringResize::Target t = scoringEdgeAt(QPoint(x, y), &g);
        if (t.kind != ScoringResize::Target::None && g) {
            m_scoringTarget = t;
            m_scoringLive = { t.startMs, t.endMs };
            m_scoringBounds = m_scoringLimits ? m_scoringLimits(t)
                                              : qMakePair(std::numeric_limits<qint64>::min() / 2, std::numeric_limits<qint64>::max() / 2);
            m_scoringGraph = g;
            m_scoringDragging = true;
            m_tooltip->cancel();
            setCursor(Qt::SizeHorCursor);
            return;
        }
    }

    float h, pinned_height = 0, py = 0;

    bool done = false;

    // first handle pinned graphs.
    // Calculate total height of all pinned graphs
    for (int i=0, end=m_graphs.size(); i<end; ++i) {
        gGraph * g = m_graphs[i];

        if (!g || g->isEmpty() || !g->visible() || !g->isPinned()) {
            continue;
        }

        h = g->height() * m_scaleY;
        pinned_height += h + graphGap();

        if (py > height()) {
            break;
        }

        if ((py + h + graphGap()) >= 0) {
            if ((y >= py + h - 1) && (y <= py + h + graphGap())) {
                this->setCursor(Qt::SplitVCursor);
                m_sizer_dragging = true;
                m_sizer_index = i;
                m_sizer_point.setX(x);
                m_sizer_point.setY(y);
                done = true;
            } else if ((y >= py) && (y < py + h)) {
                if ((event->button() == Qt::LeftButton) && onMenuButton(g, x, y)) {
                    showGraphMenu(g, mapToGlobal(GraphCard::menuButtonRect(g->m_rect).bottomLeft()));
                } else if ((event->button() == Qt::LeftButton) && onTitle(x, y - py, 20)) {
                    // clicked on title to drag graph..
                    // Note: reorder has to be limited to pinned graphs.
                    m_graph_dragging = true;
                    m_tooltip->cancel();

                    timedRedraw(50);
                    m_graph_index = i;
                    m_sizer_point.setX(x);
                    m_sizer_point.setY(py); // point at top of graph..
                    this->setCursor(Qt::ClosedHandCursor);
                } else if ((event->button() == Qt::RightButton) && onTitle(x, y - py, gYAxis::Margin)) {
                    showGraphMenu(g, event->globalPosition().toPoint());
                } else if (!g->blockSelect()) {
                    if (m_metaselect) {
                        if (m_selected_graph) {
                            m_selected_graph->m_selecting_area = false;
                        }
                    }
                    // send event to graph..
                    #if QT_VERSION < QT_VERSION_CHECK(6,0,0)
                        m_point_clicked = QPoint(event->x(), event->y());
                    #else
                        m_point_clicked = event->position().toPoint();
                    #endif



                    m_button_down = true;
                    m_metaselect = event->modifiers() & Qt::AltModifier;
                    m_horiz_travel = 0;
                    m_graph_index = i;
                    m_selected_graph = g;
                    g->mousePressEvent(event);
                }

                done = true;
            }

        }

        py += h + graphGap();
    }



    // then handle the remainder...
    py = -m_offsetY;
    py += pinned_height;

    if (!done) {
        for (int i=0, end=m_graphs.size(); i<end; ++i) {
            gGraph * g = m_graphs[i];

            if (!g || g->isEmpty() || !g->visible() || g->isPinned()) { continue; }

            h = g->height() * m_scaleY;

            if (py > height()) {
                break;
            }

            if ((py + h + graphGap()) >= 0) {
                if ((y >= py + h - 1) && (y <= py + h + graphGap())) {
                    this->setCursor(Qt::SplitVCursor);
                    m_sizer_dragging = true;
                    m_sizer_index = i;
                    m_sizer_point.setX(x);
                    m_sizer_point.setY(y);
                } else if ((y >= py) && (y < py + h)) {

                    if ((event->button() == Qt::LeftButton) && onMenuButton(g, x, y)) {
                    showGraphMenu(g, mapToGlobal(GraphCard::menuButtonRect(g->m_rect).bottomLeft()));
                } else if ((event->button() == Qt::LeftButton) && onTitle(x, y - py, 20)) { // clicked on title to drag graph..
                        m_graph_dragging = true;
                        m_tooltip->cancel();
                        redraw();
                        m_graph_index = i;
                        m_sizer_point.setX(x);
                        m_sizer_point.setY(py); // point at top of graph..
                        this->setCursor(Qt::ClosedHandCursor);
                    } else if ((event->button() == Qt::RightButton) && onTitle(x, y - py, gYAxis::Margin)) {
                        showGraphMenu(g, event->globalPosition().toPoint());
                    } else if (!g->blockSelect()) {
                       if (m_metaselect) {
                            if (m_selected_graph) {
                                m_selected_graph->m_selecting_area = false;
                            }
                        }
                        // send event to graph..
                        #if QT_VERSION < QT_VERSION_CHECK(6,0,0)
                            m_point_clicked = QPoint(event->x(), event->y());
                        #else
                            m_point_clicked = event->position().toPoint();
                        #endif
                        m_button_down = true;
                        m_metaselect = event->modifiers() & Qt::AltModifier;

                        m_horiz_travel = 0;
                        m_graph_index = i;
                        m_selected_graph = g;
                        g->mousePressEvent(event);
                    }
                }

            }

            py += h + graphGap();
            done=true;
        }
    }
}

void gGraphView::mouseReleaseEvent(QMouseEvent *event)
{

    #if QT_VERSION < QT_VERSION_CHECK(6,0,0)
        int x = event->x();
        int y = event->y();
    #else
        int x = event->position().x();
        int y = event->position().y();
    #endif

    if (m_alignDragging) {
        m_alignDragging = false;
        m_tooltip->cancel();
        emit alignDragFinished();
        timedRedraw(0);
        return;
    }

    if (m_scoringGraph) {   // a drag of an edge ends (or was cancelled with Esc)
        const bool finished = m_scoringDragging;
        m_scoringDragging = false;
        m_scoringGraph = nullptr;
        m_button_down = false;
        setCursor(Qt::ArrowCursor);
        timedRedraw(0);
        if (finished && m_scoringLive != qMakePair(m_scoringTarget.startMs, m_scoringTarget.endMs)) {
            emit scoringResized(m_scoringTarget, m_scoringLive.first, m_scoringLive.second);
        }
        return;
    }

    float h, py = 0, pinned_height = 0;
    bool done = false;


    // Copy to a local variable to make sure this gets cleared
    bool button_down = m_button_down;
    m_button_down = false;

    // Handle pinned graphs first
    for (const auto & g : m_graphs) {

        if (!g || g->isEmpty() || !g->visible() || !g->isPinned()) {
            continue;
        }

        h = g->height() * m_scaleY;
        pinned_height += h + graphGap();

        if (py > height()) {
            break;    // we are done.. can't draw anymore
        }

        if ((y >= py + h - 1) && (y < (py + h + graphGap()))) {
            this->setCursor(Qt::SplitVCursor);
            done = true;
        } else if ((y >= py + 1) && (y <= py + h)) {


            if (!onTitle(x, y - py, 10)) {
                this->setCursor(Qt::ArrowCursor);
            } else {
                this->setCursor(Qt::OpenHandCursor);
            }

            done = true;
        }

        py += h + graphGap();
    }

    // Now do the unpinned ones
    py = -m_offsetY;
    py += pinned_height;

    if (done)
        for (const auto & g : m_graphs) {

            if (!g || g->isEmpty() || !g->visible() || g->isPinned()) {
                continue;
            }

            h = g->height() * m_scaleY;

            if (py > height()) {
                break;    // we are done.. can't draw anymore
            }

            if ((y >= py + h - 1) && (y < (py + h + graphGap()))) {
                this->setCursor(Qt::SplitVCursor);
            } else if ((y >= py + 1) && (y <= py + h)) {


                if (!onTitle(x, y - py, 10)) {
                    this->setCursor(Qt::ArrowCursor);
                } else {
                    this->setCursor(Qt::OpenHandCursor);
                }
            }

            py += h + graphGap();
        }

    if (m_sizer_dragging) {
        m_sizer_dragging = false;
        return;
    }

    if (m_graph_dragging) {
        m_graph_dragging = false;

        // not sure why the cursor code doesn't catch this..
        if (cardLook() || x >= (titleWidth + 10)) {
            this->setCursor(Qt::ArrowCursor);
        } else {
            this->setCursor(Qt::OpenHandCursor);
        }

        return;
    }

    // The graph that got the button press gets the release event
    if (button_down) {
        m_metaselect = event->modifiers() & Qt::AltModifier;
        saveHistory();

        if (m_metaselect) {
            m_point_released = event->pos();
        } else {
            if ((m_graph_index >= 0) && (m_graphs[m_graph_index])) {
                m_graphs[m_graph_index]->mouseReleaseEvent(event);
            }
        }
    }
    timedRedraw(0);
}

void gGraphView::keyReleaseEvent(QKeyEvent *event)
{
    // Esc normally steps back through the zoom history here; in alignment mode it cancels
    // the alignment instead (and must not also change the zoom). A release without a press
    // on this view is the tail of an Esc that closed a dialog: ignore it.
    if (m_alignMode && (event->key() == Qt::Key_Escape)) {
        const bool pressedHere = m_alignEscPressed;
        m_alignEscPressed = false;
        if (pressedHere) emit alignCancel();
        event->accept();
        return;
    }

    if (m_scoringMode && event->key() == Qt::Key_Escape && !event->isAutoRepeat()) {
        const bool pressedHere = m_scoringEscapePressed;
        m_scoringEscapePressed = false;
        if (pressedHere) emit scoringModeExitRequested();
        event->accept();
        return;
    }
    if (m_metaselect && !(event->modifiers() & Qt::AltModifier)) {
        #if QT_VERSION < QT_VERSION_CHECK(6,0,0)
            QMouseEvent mevent(QEvent::MouseButtonRelease, 
                m_point_released, 
                Qt::LeftButton, Qt::LeftButton, event->modifiers());
        #else
            QMouseEvent mevent(QEvent::MouseButtonRelease, 
                m_point_released, m_point_released,  
                Qt::LeftButton, Qt::LeftButton, event->modifiers()
                //,Qt::MouseEventNotSynthesized 
                ); 
        #endif
        if (m_graph_index>=0) {
            m_graphs[m_graph_index]->mouseReleaseEvent(&mevent);
        }

        m_metaselect = false;
        timedRedraw(50);
    }
    if (event->key() == Qt::Key_Escape) {
        if (history.size() > 0) {
            SelectionHistoryItem h = history.takeFirst();
            SetXBounds(h.minx, h.maxx);

            // could Forward push this to another list?
        } else {
            ResetBounds();

        }
        return;
    }
#ifdef BROKEN_OPENGL_BUILD
        QWidget::keyReleaseEvent(event);
#elif QT_VERSION < QT_VERSION_CHECK(5,4,0)
        QGLWidget::keyReleaseEvent(event);
#else
        QOpenGLWidget::keyReleaseEvent(event);
#endif
}


void gGraphView::mouseDoubleClickEvent(QMouseEvent *event)
{
    mousePressEvent(event); // signal missing.. a qt change might "fix" this if we are not careful.

    #if QT_VERSION < QT_VERSION_CHECK(6,0,0)
        int x = event->x();
        int y = event->y();
    #else
        int x = event->position().x();
        int y = event->position().y();
    #endif

    float h, py = 0, pinned_height = 0;
    bool done = false;

    // Handle pinned graphs first
    for (const auto & g : m_graphs) {
        if (!g || g->isEmpty() || !g->visible() || !g->isPinned()) {
            continue;
        }

        h = g->height() * m_scaleY;
        pinned_height += h + graphGap();

        if (py > height()) {
            break;    // we are done.. can't draw anymore
        }

        if ((py + h + graphGap()) >= 0) {
            if ((y >= py) && (y <= py + h)) {
                if (onTitle(x, y - py)) {
                    // What to do when double clicked on the graph title ??

                    g->mouseDoubleClickEvent(event);
                    // pin the graph??
                    g->setPinned(false);
                    redraw();
                } else {
                    // send event to graph..
                    g->mouseDoubleClickEvent(event);
                }

                done = true;
            } else if ((y >= py + h) && (y <= py + h + graphGap() + 1)) {
                // What to do when double clicked on the resize handle?
                done = true;
            }
        }

        py += h;
        py += graphGap(); // do we want the extra spacer down the bottom?
    }


    py = -m_offsetY;
    py += pinned_height;

    if (!done) // then handle unpinned graphs
        for (const auto & g : m_graphs) {
            if (!g || g->isEmpty() || !g->visible() || g->isPinned()) {
                continue;
            }

            h = g->height() * m_scaleY;

            if (py > height()) {
                break;
            }

            if ((py + h + graphGap()) >= 0) {
                if ((y >= py) && (y <= py + h)) {
                    if (onTitle(x, y - py)) {
                        // What to do when double clicked on the graph title ??
                        g->mouseDoubleClickEvent(event);

                        g->setPinned(true);
                        redraw();
                    } else {
                        // send event to graph..
                        g->mouseDoubleClickEvent(event);
                    }
                } else if ((y >= py + h) && (y <= py + h + graphGap() + 1)) {
                    // What to do when double clicked on the resize handle?
                }

            }

            py += h;
            py += graphGap(); // do we want the extra spacer down the bottom?
        }
}

void gGraphView::wheelEvent(QWheelEvent *event)
{
    // Hmm.. I could optionalize this to change mousewheel behaviour without affecting the scrollbar now..

    if (m_button_down)
        return;

    // A wheel event carries movement on both axes. Windows reports a touchpad swipe as
    // separate vertical and horizontal events, each with the other axis at zero; macOS
    // reports both axes in one event. The larger axis decides what the event means, and
    // the pan distance must come from that same axis (GitLab #413).
    const QPoint angle = event->angleDelta();
    const bool horizontal = qAbs(angle.x()) > qAbs(angle.y());

    if (event->modifiers() == Qt::NoModifier) {
        int scrollDampening = AppSetting->scrollDampening();

        if (!horizontal) { // Vertical Scrolling
            if (horizScrollTime.elapsed() < scrollDampening) {
                return;
            }

            if (m_scrollbar)
                m_scrollbar->SendWheelEvent(event); // Just forwarding the event to scrollbar for now..
            m_tooltip->cancel();
            vertScrollTime.start();
            return;
        }

        // (This is a total pain in the butt on MacBook touchpads..)

        if (vertScrollTime.elapsed() < scrollDampening) {
            return;
        }
        horizScrollTime.start();
    }

    gGraph *graph = nullptr;
    int group = 0;
    int y = wheelEventY(event);

    float h, py = 0, pinned_height = 0;


    // Find graph hovered over
    for (const auto & g : m_graphs) {

        if (!g || g->isEmpty() || !g->visible() || !g->isPinned()) {
            continue;
        }

        h = g->height() * m_scaleY;
        pinned_height += h + graphGap();

        if (py > height()) {
            break;    // we are done.. can't draw anymore
        }

        if ((py + h + graphGap()) >= 0) {
            if ((y >= py) && (y <= py + h)) {
                graph = g;
                break;
            } else if ((y >= py + h) && (y <= py + h + graphGap() + 1)) {
                // What to do when double clicked on the resize handle?
                graph = g;
                break;
            }
        }

        py += h;
        py += graphGap(); // do we want the extra spacer down the bottom?
    }
    if (!graph) {
        py = -m_offsetY;
        py += pinned_height;

        for (const auto & g : m_graphs) {
            if (!g || g->isEmpty() || !g->visible() || g->isPinned()) {
                continue;
            }

            h = g->height() * m_scaleY;

            if (py > height()) {
                break;
            }

            if ((py + h + graphGap()) >= 0) {
                if ((y >= py) && (y <= py + h)) {
                    graph = g;
                    break;
                } else if ((y >= py + h) && (y <= py + h + graphGap() + 1)) {
                    // What to do when double clicked on the resize handle?
                    graph = g;
                    break;
                }

            }

            py += h;
            py += graphGap(); // do we want the extra spacer down the bottom?
        }
    }


    if (event->modifiers() == Qt::NoModifier) {
        if (!graph) {
            // just pick any graph then
            for (const auto & g : m_graphs) {
                if (!g) continue;
                if (!g->isEmpty()) {
                    graph = g;
                    group = graph->group();
                    break;
                }
            }
        } else group=graph->group();

        if (!graph) { return; }

        double xx = (graph->max_x - graph->min_x);
        double zoom = 240.0;

        // Only horizontal events reach here. Positive x means "scroll left" in Qt, which
        // moves the view to earlier times, the same as a horizontal scroll bar would.
        int delta = angle.x();

        if (delta > 0) {
            graph->min_x -= (xx / zoom) * (float)abs(delta);
        } else {
            graph->min_x += (xx / zoom) * (float)abs(delta);
        }

        graph->max_x = graph->min_x + xx;

        if (graph->min_x < graph->rmin_x) {
            graph->min_x = graph->rmin_x;
            graph->max_x = graph->rmin_x + xx;
        }

        if (graph->max_x > graph->rmax_x) {
            graph->max_x = graph->rmax_x;
            graph->min_x = graph->max_x - xx;
        }

        saveHistory();
        SetXBounds(graph->min_x, graph->max_x, group);

    } else if ((event->modifiers() & Qt::ControlModifier)) {

        if (graph) graph->wheelEvent(event);

//        float h;






//                        // What to do when ctrl+wheel is used on the graph title ??
//                    } else {
//                        // send event to graph..
//                    // What to do when the wheel is used on the resize handle?


//            py += graphSpacer; // do we want the extra spacer down the bottom?
    }
}

void gGraphView::getSelectionTimes(qint64 & start, qint64 & end)
{
    if (m_graph_index >= 0) {
        gGraph *g = m_graphs[m_graph_index];
        if (!g) {
            start = 0;
            end = 0;
            return;
        }
        int x1 = g->m_selection.x() + titleW();
        int x2 = x1 + g->m_selection.width();
        start = g->screenToTime(x1);
        end = g->screenToTime(x2);
    }
}

void gGraphView::keyPressEvent(QKeyEvent *event)
{
    if (m_alignMode) {
        const qint64 step = (event->modifiers() & Qt::ShiftModifier) ? 60000 : 10000;
        switch (event->key()) {
        case Qt::Key_Left:   emit alignNudge(-step); event->accept(); return;
        case Qt::Key_Right:  emit alignNudge(step);  event->accept(); return;
        case Qt::Key_Return:
        case Qt::Key_Enter:  emit alignAccept();     event->accept(); return;
        case Qt::Key_Escape: m_alignEscPressed = true; event->accept(); return;   // acted on in keyReleaseEvent
        default: break;
        }
    }

    if (m_scoringMode && event->key() == Qt::Key_Escape && !event->isAutoRepeat()) {
        if (m_scoringDragging) {
            m_scoringDragging = false;
            timedRedraw(0);
            event->accept();
            return;
        }
        m_scoringEscapePressed = true;
        event->accept();
        return;
    }
    m_metaselect = event->modifiers() & Qt::AltModifier;
    if (m_metaselect && ((event->key() == Qt::Key_B) || (event->key() == 8747))) {
        if (mainwin->getDaily()->graphView() == this) {
            if (m_graph_index >= 0) {
                // this code was copied from daily.cpp because daily::on_addBookmarkButton_clicked was private.
                qint64 st,et;
                GetXBounds(st,et);
                QDateTime d=QDateTime::fromSecsSinceEpoch(st/1000L, QTimeZone::systemTimeZone());
                mainwin->getDaily()->addBookmark(st,et,"" );
                timedRedraw(0);
            }
            event->accept();
            return;
        }
    }

    if ((m_metaselect) && (event->key() >= Qt::Key_0) && (event->key() <= Qt::Key_9)) {
        m_metaselect = false;

        timedRedraw(0);
    }

    if (event->key() == Qt::Key_F3) {
        AppSetting->setLineCursorMode(!AppSetting->lineCursorMode());
        timedRedraw(0);
    }
    if ((event->key() == Qt::Key_F1)) {
        dumpInfo();
    }

    if (event->key() == Qt::Key_Tab) {
        event->ignore();
        return;
    }

    if (event->key() == Qt::Key_PageUp) {
        if (m_scrollbar) {
            m_offsetY -= m_defaultGraphHeight * 3 * m_scaleY;
            m_scrollbar->setValue(m_offsetY);
            m_offsetY = m_scrollbar->value();
            redraw();
        }
        return;
    } else if (event->key() == Qt::Key_PageDown) {
        if (m_scrollbar) {
            m_offsetY += m_defaultGraphHeight * 3 * m_scaleY;

            if (m_offsetY < 0) { m_offsetY = 0; }

            m_scrollbar->setValue(m_offsetY);
            m_offsetY = m_scrollbar->value();
            redraw();
        }
        return;
    }

    gGraph *g = nullptr;
    int group = 0;

    // Pick the first valid graph in the primary group
    for (const auto & gr : m_graphs) {
        if (gr->group() == group) {
            if (!gr->isEmpty() && gr->visible()) {
                g = gr;
                break;
            }
        }
    }

    if (!g) {
        for (const auto & gr : m_graphs) {
            if (!gr->isEmpty()) {
                g = gr;
                group = g->group();
                break;
            }
        }
    }

    if (!g) { return; }

    g->keyPressEvent(event);

    if (event->key() == Qt::Key_Left) {
        double xx = g->max_x - g->min_x;
        double zoom = 8.0;

        if (event->modifiers() & Qt::ControlModifier) { zoom /= 4; }

        g->min_x -= xx / zoom;;
        g->max_x = g->min_x + xx;

        if (g->min_x < g->rmin_x) {
            g->min_x = g->rmin_x;
            g->max_x = g->rmin_x + xx;
        }

        saveHistory();
        SetXBounds(g->min_x, g->max_x, group);
    } else if (event->key() == Qt::Key_Right) {
        double xx = g->max_x - g->min_x;
        double zoom = 8.0;

        if (event->modifiers() & Qt::ControlModifier) { zoom /= 4; }

        g->min_x += xx / zoom;
        g->max_x = g->min_x + xx;

        if (g->max_x > g->rmax_x) {
            g->max_x = g->rmax_x;
            g->min_x = g->rmax_x - xx;
        }

        saveHistory();
        SetXBounds(g->min_x, g->max_x, group);
    } else if (event->key() == Qt::Key_Up) {
        float zoom = 0.75F;

        if (event->modifiers() & Qt::ControlModifier) { zoom /= 1.5; }

        g->ZoomX(zoom, 0); // zoom in.
    } else if (event->key() == Qt::Key_Down) {
        float zoom = 1.33F;

        if (event->modifiers() & Qt::ControlModifier) { zoom *= 1.5; }

        g->ZoomX(zoom, 0); // Zoom out
    }

}

// Sends day object to be distributed to all Graphs Layers objects
void gGraphView::setDay(Day *day)
{

    m_day = day;

    for (const auto & g : m_graphs) {
        if (g) g->setDay(day);
    }

    ResetBounds(false);
}

bool gGraphView::isEmpty()
{
    bool res = true;

    for (const auto & graph : m_graphs) {
        if (!graph->isSnapshot() && !graph->isEmpty()) {
            res = false;
            break;
        }
    }

    return res;
}

void gGraphView::refreshTimeout()
{
    if (this->isVisible()) {
        redraw();
    }
}
void gGraphView::timedRedraw(int ms)
{

    if (timer->isActive()) {
        if (ms == 0) {
            timer->stop();
        } else {
            int m = timer->remainingTime();
            if (m > ms) {
                timer->stop();
            } else return;
       }
    }
    timer->setSingleShot(true);
    timer->start(ms);
}

void gGraphView::deselect()
{
    for (auto & graph : m_graphs) {
        if (graph) graph->deselect();
    }
}

void gGraphView::resetLayout()
{
    int default_height = m_defaultGraphHeight;

    for (auto & graph : m_graphs) {
        if (graph) graph->setHeight(default_height);
    }

    updateScale();
    timedRedraw(0);
}
// Reset order of current graphs to new order, remove pinning
void gGraphView::resetGraphOrder(bool pinFirst, const QList<QString> graphOrder) {
    QList<gGraph *> new_graphs;
    QList<gGraph *> old_graphs = m_graphs;

    // Create new_graphs in order specified by graphOrder
    for (int i = 0; i < graphOrder.size(); ++i) {
        QString nextGraph = graphOrder.at(i);
        auto it = m_graphsbyname.find(nextGraph);
        if (it == m_graphsbyname.end()) {
            continue;  // should not happen
        }
        gGraph * graph = it.value();
        new_graphs.append(graph);
        int idx = old_graphs.indexOf(graph);
        old_graphs.removeAt(idx);
    }
    // If we didn't find everything, append anything extra we have
    for (int i = 0; i < old_graphs.size(); i++) {
        new_graphs.append(old_graphs.at(i));
    }

    m_graphs = new_graphs;

    for (auto & graph : m_graphs) {
        if (!graph) continue;
        if (graph->isSnapshot()) continue;
        graph->setPinned(false);
    }
    if (pinFirst)
        m_graphs[0]->setPinned(true);
}

// Reset order of current graphs to match defaults, remove pinning
void gGraphView::resetGraphOrder(bool pinFirst) {
    m_graphs = m_default_graphs;

    for (auto & graph : m_graphs) {
        if (!graph) continue;
        if (graph->isSnapshot()) continue;
        graph->setPinned(false);
    }
    if (pinFirst)
        m_graphs[0]->setPinned(true);
}

void gGraphView::SaveDefaultSettings() {
    m_default_graphs = m_graphs;
}

const quint32 gVmagic = 0x41756728;   //'Aug('
// extern needed: const at file scope defaults to internal linkage; version 5 has same format as 4 (used to override settings in shg files on upgrade)
// version 6 adds, after the graph records, the names of the graphs that have Dynamic scale on (#202)
extern const quint16 gVversion = 6;

QString gGraphView::settingsFilename (QString title,QString folderName, QString ext) {
    if (folderName.size()==0) {
        folderName = p_profile->Get("{DataFolder}/");
    }
    return folderName+title.toLower()+ext;
}

/* This note is for the save and restore settings.
* all versions prior to 4 were sleepyHead versions and have never been used.
* The layouts (version 4 and 5) are identical
* The rollback to a gVversion should always work.
* So new addtions to the saved configuration must be placed at the end of the file.
* the SHG file will then be
*   SHG FILE HEADER - Must never change
*   SHG VERSION 4(5) changes - for all graphs
*   SHG VERSION 6 changes - a QStringList: the names of the graphs with Dynamic scale on
*   SHG VERSION 7 changes - for all graphs
*   ...
* A build older than a block's version reads the graph records and ignores what follows them,
* so the graph count in the header must be the number of records actually written.
*/

QByteArray gGraphView::serializeSettings()
{
    QByteArray buffer;
    QDataStream out(&buffer, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_4_6);
    out.setByteOrder(QDataStream::LittleEndian);

    out << (quint32)gVmagic;
    out << (quint16)gVversion;

    // Clones (snapshots) are not saved. Count only the graphs that are written: the reader
    // takes this count of records, and the version 6 block follows the last of them.
    QList<gGraph*> saved;
    for (auto& graph : m_graphs) {
        if (graph && !graph->isSnapshot()) saved.append(graph);
    }
    out << (qint16)saved.size();

    QStringList dynamicGraphs;
    for (auto& graph : saved) {
        if (graph->dynamicScalingOn) dynamicGraphs << graph->name();
        out << graph->name();
        out << graph->height();
        out << graph->visible();
        out << graph->RecMinY();
        out << graph->RecMaxY();
        out << (short)graph->zoomY();
        out << (bool)graph->isPinned();

        gLineChart* lc = dynamic_cast<gLineChart*>(findLayer(graph, LT_LineChart));
        if (lc) {
            out << (quint32)LT_LineChart;
            out << lc->m_flags_enabled;
            out << lc->m_enabled;
            out << lc->m_dot_enabled;
        } else {
            out << (quint32)LT_Other;
        }
    }

    // Version 6: the graphs with Dynamic scale on
    out << dynamicGraphs;
    return buffer;
}

// Profile preference recording the Graph Height preference a view's saved layout was made under.
static QString layoutHeightKey(const QString & title)
{
    return QStringLiteral("LayoutGraphHeight_") + title.toLower();
}

void gGraphView::SaveSettings(QString title, QString folderName)
{
    qDebug() << "Saving" << title << "settings";
    QByteArray data = serializeSettings();

    if (folderName.isEmpty() && DatabaseManager::instance().isOpen()) {
        ProfileRepository profRepo;
        ProfileData pd = profRepo.findByUsername(p_profile->user->userName());
        if (pd.id > 0) {
            GraphLayoutsRepository repo;
            openOk = repo.saveCurrentLayout(pd.id, title.toLower(), gVversion, data);
            if (!openOk)
                qWarning() << "gGraphView::SaveSettings: failed to save layout to DB for" << title;
            else
                p_profile->Set(layoutHeightKey(title), m_defaultGraphHeight);
            return;
        }
    }

    // File fallback
    QString filename = settingsFilename(title, folderName);
    QFile f(filename);
    openOk = f.open(QFile::WriteOnly);
    if (openOk) {
        f.write(data);
        f.close();
    }
}


// Merge and overwrite two hashes. (We can't use QHash::unite because it doesn't overwrite.)
// This is useful for loading settings, where we want to leave the defaults alone for features
// that don't yet have settings specified.
template <class T> inline void hashMerge(T & a, const T & b)
{
    for (auto key : b.keys()) {
        a[key] = b[key];
    }
}


bool gGraphView::deserializeSettings(const QByteArray& buffer)
{
    QDataStream in(buffer);
    in.setVersion(QDataStream::Qt_4_6);
    in.setByteOrder(QDataStream::LittleEndian);

    quint32 t1;
    quint16 version;
    in >> t1;

    if (t1 != gVmagic) {
        qDebug() << "gGraphView deserializeSettings: magic doesn't match" << t1 << gVmagic;
        return false;
    }
    in >> version;

    qint16 numGraphs;
    QString name;
    float hght;
    bool vis;
    EventDataType recminy, recmaxy;
    bool pinned;
    short zoomy = 0;
    QList<gGraph*> neworder;
    QHash<QString, gGraph*>::iterator gi;
    QStringList skippedGraphs;

    in >> numGraphs;
    for (int i = 0; i < numGraphs; i++) {
        in >> name;
        in >> hght;
        in >> vis;
        in >> recminy;
        in >> recmaxy;
        in >> zoomy;
        in >> pinned;

        QHash<ChannelID, bool> flags_enabled;
        QHash<ChannelID, bool> plots_enabled;
        QHash<ChannelID, QHash<quint32, bool>> dot_enabled;

        // Warning: Do not break the following section up!
        quint32 layertype;
        in >> layertype;
        if (layertype == LT_LineChart) {
            in >> flags_enabled;
            in >> plots_enabled;
            in >> dot_enabled;
        }

        gGraph* g = nullptr;
        gi = m_graphsbyname.find(name);
        if (gi == m_graphsbyname.end()) {
            skippedGraphs << name;
        } else {
            g = gi.value();
        }

        if (g) {
            neworder.push_back(g);
            g->setHeight(hght);
            g->setVisible(vis);
            g->setRecMinY(recminy);
            g->setRecMaxY(recmaxy);
            g->setZoomY(static_cast<ZoomyScaling>(zoomy));
            g->setPinned(pinned);

            if (layertype == LT_LineChart) {
                gLineChart* lc = dynamic_cast<gLineChart*>(findLayer(g, LT_LineChart));
                if (lc) {
                    hashMerge(lc->m_flags_enabled, flags_enabled);
                    hashMerge(lc->m_enabled, plots_enabled);
                    hashMerge(lc->m_dot_enabled, dot_enabled);
                    if (version == 4 && gVversion > 4) {
                        lc->resetGraphViewSettings();
                    }
                }
            }
        }
    }

    // Version 6: the graphs with Dynamic scale on. setZoomY() above switched Dynamic off in
    // every graph of the layout, so an older layout leaves it off. Only a graph with a line
    // chart can be Dynamic (see gGraph::isDynamicScalingEnabled()).
    if (version >= 6) {
        QStringList dynamicGraphs;
        in >> dynamicGraphs;
        if (in.status() == QDataStream::Ok) {
            for (const QString & graphName : dynamicGraphs) {
                gi = m_graphsbyname.find(graphName);
                if (gi != m_graphsbyname.end() && gi.value()->m_lineChart_layer) {
                    gi.value()->dynamicScalingOn = true;
                }
            }
        }
    }

    if (!skippedGraphs.isEmpty())
        qDebug() << "deserializeSettings: skipping" << skippedGraphs.size() << "graphs not present in this view:" << skippedGraphs.join(", ");

    if (neworder.size() == m_graphs.size()) {
        m_graphs = neworder;
    }
    return true;
}

bool gGraphView::LoadSettings(QString title, QString folderName)
{
    if (folderName.isEmpty() && DatabaseManager::instance().isOpen()) {
        ProfileRepository profRepo;
        ProfileData pd = profRepo.findByUsername(p_profile->user->userName());
        if (pd.id > 0) {
            GraphLayoutsRepository repo;
            GraphLayoutData layoutData;
            if (repo.loadCurrentLayout(pd.id, title.toLower(), layoutData)) {
                bool ok = deserializeSettings(layoutData.data);
                if (ok) {
                    // Preferences > Appearance > Daily/Overview Graph Height resets only the open
                    // profile's graphs. A layout saved under another height predates the change,
                    // so take the preferred height now (order, visibility and pins stay).
                    const QString key = layoutHeightKey(title);
                    const int height = m_defaultGraphHeight;
                    if (p_profile->contains(key) && (*p_profile)[key].toInt() != height) {
                        qDebug() << "gGraphView::LoadSettings:" << title << "layout saved at graph height"
                                 << (*p_profile)[key].toInt() << "- applying" << height;
                        for (auto & graph : m_graphs) {
                            if (graph) graph->setHeight(height);
                        }
                    }
                    p_profile->Set(key, height);
                    updateScale();
                }
                openOk = ok;
                return ok;
            }
            openOk = false;
            // importLegacyProfileLayouts() must have run before this point; no DB layout means use defaults.
            return false;
        }
    }

    // File fallback (named layouts or no DB)
    QString filename = settingsFilename(title, folderName);
    QFile f(filename);
    if (!f.exists()) return false;

    openOk = f.open(QFile::ReadOnly);
    if (!openOk) return false;
    QByteArray data = f.readAll();
    f.close();

    bool ok = deserializeSettings(data);
    if (ok) updateScale();
    return ok;
}

gGraph *gGraphView::findGraph(QString name)
{
    auto it = m_graphsbyname.find(name);

    if (it == m_graphsbyname.end()) { return nullptr; }

    return it.value();
}

gGraph *gGraphView::findGraphTitle(QString title)
{
    for (auto & graph : m_graphs) {
        if (graph->title() == title) return graph;
    }
    return nullptr;
}

int gGraphView::visibleGraphs()
{
    int cnt = 0;

    for (auto & graph : m_graphs) {
        if (graph->visible() && !graph->isEmpty()) { cnt++; }
    }

    return cnt;
}

void gGraphView::dataChanged()
{
    for (auto & graph : m_graphs) {
        graph->dataChanged();
    }
}


void gGraphView::redraw()
{
#ifdef BROKEN_OPENGL_BUILD
    repaint();
#else
    update();
#endif
}
