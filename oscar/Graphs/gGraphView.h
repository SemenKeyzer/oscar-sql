#include "Graphs/scoringresize.h"
/* gGraphView Header
 *
 * Copyright (c) 2019-2026 The OSCAR Team
 * Copyright (c) 2011-2015 Mark Watkins 
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef GGRAPHVIEW_H
#define GGRAPHVIEW_H

#include <QByteArray>
#include <QMainWindow>
#include <QScrollBar>
#include <QResizeEvent>
#include <QThread>
#include <QMutex>
#include <QSemaphore>
#include <QWaitCondition>
#include <QPixmap>
#include <QRect>
#include <QPixmapCache>
#include <QMenu>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QToolButton>
#include <QTimer>
#include <QElapsedTimer>
#include <QGestureEvent>
#include <QPinchGesture>
#include <QPointer>
#include <QSet>
#include <functional>

#ifndef BROKEN_OPENGL_BUILD
#if QT_VERSION < QT_VERSION_CHECK(5,4,0)
#include <QGLWidget>
#elif  QT_VERSION < QT_VERSION_CHECK(6,0,0)
#include <QOpenGLWidget>
#else
#include <QtOpenGLWidgets/QOpenGLWidget>
#endif
#endif
#include <Graphs/gGraph.h>
#include <Graphs/glcommon.h>
#include <Graphs/graphlook.h>
#include <Graphs/graphcard.h>
#include <SleepLib/day.h>


/*! \class MinMaxWidget
    \brief The Y-axis scaling controls shown in a graph's menu.

    Classic menu: a scaling mode list (Auto-Fit, Defaults, Override) with the Override Min and
    Max, which are enabled once Override is picked.

    Card look menu (overrideOnly): Min, Max and reset alone, under "Override scale...". Auto,
    Default and Dynamic are items of the menu itself there, so there is no mode list: using
    Min, Max or reset switches the graph to Override (see selectOverride()).
 */
class MinMaxWidget:public QWidget
{
     Q_OBJECT
public:
    explicit MinMaxWidget(gGraph * graph, QWidget *parent, bool overrideOnly = false);
     ~MinMaxWidget() {}

    void createLayout();

    void setMin(double d) {
        minbox->setValue(d);
    }
    void setMax(double d) {
        maxbox->setValue(d);
    }
    double min() { return minbox->value(); }
    double max() { return maxbox->value(); }
    void setComboIndex(int i) { combobox->setCurrentIndex(i); }
    int comboIndex() { return combobox->currentIndex(); }


public slots:
    void onMinChanged(double d);
    void onMaxChanged(double d);
    void onComboChanged(int idx);
    void onResetClicked();
signals:
    //! \brief Card look: the graph has just been switched to Override from this widget
    void overrideSelected();
protected:
    //! \brief Card look: a mouse press in Min or Max selects Override with the values shown
    bool eventFilter(QObject * watched, QEvent * event) override;
    //! \brief Card look: makes the Min and Max shown the graph's Override range and switches
    //! the graph to Override (which also switches Dynamic off)
    void selectOverride();
    //! \brief Sets the spin boxes' step to suit the range min..max
    void setStepFor(double min, double max);

    bool m_overrideOnly = false;    //!< Card look: no scaling mode list
    gGraph * graph;
    QComboBox *combobox;
//    QCheckBox *checkbox;
    QDoubleSpinBox *minbox;
    QDoubleSpinBox *maxbox;
    double step;
    QToolButton * reset;
};

enum FlagType { FT_Bar, FT_Dot, FT_Span };



class MyLabel:public QWidget
{
    Q_OBJECT
public:
    MyLabel(QWidget * parent);
    virtual ~MyLabel();

    void setText(QString text);
    void setAlignment(Qt::Alignment alignment);

    void setFont(QFont & font);
    QFont & font() { return m_font; }
    //! \brief Draws the text in \a color instead of the palette's text colour (an invalid colour goes back to the palette's)
    void setTextColor(const QColor &color);

    virtual void paintEvent(QPaintEvent *);

    QFont m_font;
    QColor m_textColor;     //!< See setTextColor(); invalid = the palette's text colour
    QString m_text;
    Qt::Alignment m_alignment;
    QElapsedTimer time;
protected slots:
    void doRedraw();

};

class gGraphView;

const int textque_max = 512;

/*! \struct TextQue
    \brief Holds a single item of text for the drawing queue
    */
struct TextQue {
    TextQue() {
    }
    TextQue(short x, short y, float angle, QString text, QColor color, QFont * font, bool antialias):
    x(x), y(y), angle(angle), text(text), color(color), font(font), antialias(antialias)
    {
    }
    TextQue(const TextQue & copy) {
        x=copy.x;
        y=copy.y;
        text=copy.text;
        angle=copy.angle;
        color=copy.color;
        font=copy.font;
        antialias=copy.antialias;
    }

    TextQue& operator=(const TextQue & copy) {
        x=copy.x;
        y=copy.y;
        text=copy.text;
        angle=copy.angle;
        color=copy.color;
        font=copy.font;
        antialias=copy.antialias;
        return *this;
    }

    //! \variable contains the x axis screen position to draw the text
    short x;
    //! \variable contains the y axis screen position to draw the text
    short y;
    //! \variable the angle in degrees for drawing rotated text
    float angle;
    //! \variable the actual text to draw
    QString text;
    //! \variable the color the text will be drawn in
    QColor color;
    //! \variable a pointer to the QFont to use to draw this text
    QFont *font;
    //! \variable whether to use antialiasing to draw this text
    bool antialias;
};

struct TextQueRect {
public:
    TextQueRect() {
    }
    TextQueRect(QRectF r, quint32 flags, QString text, float angle, QColor color, QFont * font, bool antialias):
    rect(r), flags(flags), text(text), angle(angle), color(color), font(font), antialias(antialias)
    {
    }
    TextQueRect(const TextQueRect & copy) {
        rect = copy.rect;
        flags = copy.flags;
        text = copy.text;
        angle = copy.angle;
        color = copy.color;
        font = copy.font;
        antialias = copy.antialias;
    }
    TextQueRect& operator=(const TextQueRect& copy) {
        rect = copy.rect;
        flags = copy.flags;
        text = copy.text;
        angle = copy.angle;
        color = copy.color;
        font = copy.font;
        antialias = copy.antialias;
        return *this;
    }

    //! \variable contains the QRect containing the text object
    QRectF rect;
    //! \variable Qt alignment flags..
    quint32 flags;
    //! \variable the actual text to draw
    QString text;
    //! \variable the angle in degrees for drawing rotated text
    float angle;
    //! \variable the color the text will be drawn in
    QColor color;
    //! \variable a pointer to the QFont to use to draw this text
    QFont *font;
    //! \variable whether to use antialiasing to draw this text
    bool antialias;
};

/*! \class MyScrollBar
    \brief An custom scrollbar to interface with gGraphWindow
    */
class MyScrollBar : public QScrollBar
{
  public:
    MyScrollBar(QWidget *parent = nullptr)
        : QScrollBar(parent)
    { }

    void SendWheelEvent(QWheelEvent *e) {
        wheelEvent(e);
    }
};

/*! \class gToolTip
    \brief Popup Tooltip to display information over the OpenGL graphs
    */
class gToolTip : public QObject
{
    Q_OBJECT
  public:
    //! \brief Initializes the ToolTip object, and connects the timeout to the gGraphView object
    gToolTip(gGraphView *graphview);
    virtual ~gToolTip();

    /*! \fn virtual void display(QString text, int x, int y, int timeout=2000);
        \brief Set the tooltips display message, position, and timeout value
        */
    virtual void display(QString text, int x, int y, ToolTipAlignment align = TT_AlignCenter, int timeout = 0,bool alwaysShow=false);

    //! \brief Draw the tooltip
    virtual void paint(QPainter &paint); //actually paints it.

    //! \brief Close the tooltip early.
    virtual void cancel();

    //! \brief Returns true if the tooltip is currently visible
    virtual bool visible() { return m_visible; }

    virtual QRect calculateRect(QPainter &painter);

  protected:
    gGraphView *m_graphview;
    QTimer *timer;
    QPoint m_pos;
    int tw, th;
    QString m_text;
    bool m_visible;
    int m_spacer;
    QImage m_image;
    ToolTipAlignment m_alignment;
    QFont* m_font=defaultfont;

  protected slots:

    //! \brief Timeout to hide tooltip, and redraw without it.
    virtual void timerDone();
};

class gParentToolTip : public gToolTip
{
    Q_OBJECT
  public:
    gParentToolTip(gGraphView *graphview);
    ~gParentToolTip();
    using gToolTip::display;
    virtual void display(gGraphView* gv,QString text,int verticalOffset, int alignOffset , ToolTipAlignment align = TT_AlignCenter, int timeout = 0,QFont *font = defaultfont) ;
    virtual void cancel();
    virtual bool visible();
    virtual QRect calculateRect(QPainter &painter);
    using gToolTip::paint;
    virtual void paint(QPainter &paint,int width,int height) ;
  private:
    int m_verticalOffset;
    int m_alignOffset;
    int m_width;
    int m_height;
    bool m_parent_visible;
    int m_timeout;
  protected slots:
    virtual void timerDone();
};

struct SelectionHistoryItem {
    SelectionHistoryItem() {
        minx=maxx=0;
    }
    SelectionHistoryItem(quint64 m1, quint64 m2) {
        minx=m1;
        maxx=m2;
    }

    SelectionHistoryItem(const SelectionHistoryItem & copy) {
        minx = copy.minx;
        maxx = copy.maxx;
    }
    quint64 minx;
    quint64 maxx;

    SelectionHistoryItem& operator=(const SelectionHistoryItem& other) = default;
};

class MyDockWindow:public QMainWindow
{
public:
    MyDockWindow(QWidget * parent, Qt::WindowFlags flags) : QMainWindow(parent, flags) {}
    void closeEvent(QCloseEvent *event);
};



/*! \class gGraphView
    \brief Main OpenGL Graph Area, derived from QGLWidget

    This widget contains a list of graphs, and provides the means to display them, scroll via an attached
    scrollbar, change the order around, and resize individual graphs.

    It replaced QScrollArea and multiple QGLWidgets graphs, and a very buggy QSplitter.

    It led to quite a performance increase over the old Qt method.

    */
class gGraphView
#ifdef BROKEN_OPENGL_BUILD
        :public QWidget
#elif QT_VERSION < QT_VERSION_CHECK(5,4,0)
        :public QGLWidget
#else
        :public QOpenGLWidget
#endif
{
    friend class gGraph;
    Q_OBJECT
  public:
    /*! \fn explicit gGraphView(QWidget *parent = 0,gGraphView * shared=0);
        \brief Constructs a new gGraphView object (main graph area)
        \param QWidget * parent
        \param gGraphView * shared

        The shared parameter allows for OpenGL context sharing.
        But this must not be shared with Printers snapshot gGraphView object,
        or it will lead to display/font corruption
        */
    explicit gGraphView(QWidget *parent = 0, gGraphView *shared = 0, QWidget *caller = 0);
    virtual ~gGraphView();
    void closeEvent(QCloseEvent * event) override;

    //! \brief Add gGraph g to this gGraphView, in the requested graph-linkage group
    void addGraph(gGraph *g, short group = 0);

    //! \brief Sets how this view frames its graphs. Set it before graphs are added.
    void setLook(GraphLook look) { m_look = look; }

    //! \brief How this view frames its graphs (Classic unless set otherwise)
    GraphLook look() const { return m_look; }

    //! \brief Sets the normal (unscaled) graph height this view uses for a reset layout and paging.
    //! The Daily and Overview pages each have their own (Preferences > Appearance).
    void setDefaultGraphHeight(int height) { m_defaultGraphHeight = height; }

    //! \brief The normal (unscaled) graph height of this view (see setDefaultGraphHeight())
    int defaultGraphHeight() const { return m_defaultGraphHeight; }

    //! \brief True when graphs are drawn as outlined cards with a header
    void setScoringMode(bool enabled) { m_scoringMode = enabled; m_scoringEscapePressed = false; }
    void setScoringResult(const QSharedPointer<ManualScoring::Result> &result) { m_scoringResult = result; }
    void setScoringLimits(std::function<QPair<qint64, qint64>(const ScoringResize::Target &)> limits) { m_scoringLimits = limits; }
    bool scoringDragPreview(ScoringResize::Target *target, QPair<qint64, qint64> *live) const;
    bool scoringMode() const { return m_scoringMode; }
    bool cardLook() const { return m_look == GraphLook::Card; }

    /*! \brief Says the page draws one date axis for all the graphs (see OverviewDateAxis), so
        the graphs leave their own out. Printed graphs still draw theirs. */
    void setSharedXAxis(bool shared) { m_sharedXAxis = shared; }

    //! \brief True when the graphs leave their date axis to the page
    bool sharedXAxis() const { return m_sharedXAxis; }

    //! \brief The width of the vertical text Title area for all graphs
    static const int titleWidth = 30;

    //! \brief The splitter is drawn inside this gap
    static const int graphSpacer = 4;

    //! \brief Width of the column at the left of each graph: the rotated title, or a card's padding
    int titleW() const { return cardLook() ? GraphCard::Padding : titleWidth; }

    //! \brief Space between one graph and the next
    int graphGap() const { return cardLook() ? GraphCard::Gap : graphSpacer; }

    /*! \brief True when a point is on a graph's title: where a drag re-orders graphs, a
        double-click pins and a right-click opens the graph's menu

        Classic: the column at the left (\a x within titleWidth + \a slack). Card: the header
        band along the top (\a yInGraph, measured from the graph's top edge). */
    bool onTitle(int x, int yInGraph, int slack = 0) const {
        return cardLook() ? yInGraph < GraphCard::TopPadding + GraphCard::HeaderHeight
                          : x < titleWidth + slack;
    }

    //! \brief The colour behind the graphs: the page colour between cards, else the graph background
    QColor viewBackground() const;

    /*! \brief Opens the menu for graph \a g at \a globalPos

        Classic look: the original menu. Card look: the same commands grouped under Display,
        Y-axis and Overlays headings; in a popped-out graph Close replaces Pop out. */
    void showGraphMenu(gGraph *g, const QPoint &globalPos);

    //! \brief True when this view is a popped-out graph in its own window
    bool isPopout() const;

    //! \brief True when (\a x, \a y) is on the menu button of graph \a g (Card look only)
    bool onMenuButton(gGraph *g, int x, int y) const;

public slots:
    //! \brief Closes this popped-out graph
    void closePopout();

public:

    bool contains(QString name) {
        for (int i=0; i<m_graphs.size(); ++i) {
            if (m_graphs[i]->name() == name) return true;
        }
        return false;
    }
    gGraph *operator [](QString name) {
        for (int i=0; i<m_graphs.size(); ++i) {
            if (m_graphs[i]->name() == name) return m_graphs[i];
        }
        return nullptr;
    }

    //! \brief Finds the top pixel position of the supplied graph
    float findTop(gGraph *graph);

    //! \brief Returns the scaleY value, which is used when laying out less graphs than fit on the screen.
    float scaleY() { return m_scaleY; }

    //! \brief Sets the scaleY value, which is used when laying out less graphs than fit on the screen.
    void setScaleY(float sy) { m_scaleY = sy; }

    //! \brief Returns the current selected time range
    void GetXBounds(qint64 &st, qint64 &et);

    //! \brief Returns the maximum time range bounds
    void GetRXBounds(qint64 &st, qint64 &et);

    //! \brief Resets the time range to default for this day. Refreshing the display if refresh==true.
    void ResetBounds(bool refresh = true);

    //! \brief Supplies time range to all graph objects in linked group, refreshing if requested
    void SetXBounds(qint64 minx, qint64 maxx, short group = 0, bool refresh = true);

    QString settingsFilename (QString title,QString folderName="" ,QString ext=".shg");

    //! \brief Serializes graph layout state (order, heights, min/max Y, scaling mode, Dynamic
    //! scale, pinning) to a raw byte array.
    QByteArray serializeSettings();

    //! \brief Deserializes graph layout state from a raw byte array. Returns false on format error.
    bool deserializeSettings(const QByteArray& data);

    //! \brief Saves the current graph layout. Routes to DB when folderName is empty and DB is open.
    void SaveSettings(QString title,QString folderName="");

    //! \brief Loads the current graph layout. Routes to DB when folderName is empty and DB is open.
    bool LoadSettings(QString title,QString folderName="");

    //! \brief Saves the current (initial) graph order, heights, min & Max Y values for future recovery
    void SaveDefaultSettings();

    //! \brief Reset the current graph order, heights, min & max Y values to match default values
    void resetGraphOrder(bool pinFirst);

    //! \brief Reset the current graph order, heights, min & max Y values to match default values
    void resetGraphOrder(bool pinFirst, const QList<QString> graphOrder);

    //! \brief Returns the graph object matching the supplied name, nullptr if it does not exist.
    gGraph *findGraph(QString name);

    //! \brief Returns the graph object matching the graph title, nullptr if it does not exist.
    gGraph *findGraphTitle(QString title);

    //! \brief Returns true if control key is down during select operation
    inline bool metaSelect() const { return m_metaselect; }

    //! \brief Returns true if currently selecting data with mouse
    inline bool selectionInProgress() const { return m_button_down; }

    inline float printScaleX() const { return print_scaleX; }
    inline float printScaleY() const { return print_scaleY; }
    inline void setPrintScaleX(float x) { print_scaleX = x; }
    inline void setPrintScaleY(float y) { print_scaleY = y; }

    void saveHistory() {
        history.push_front(SelectionHistoryItem(m_minx, m_maxx));
        if (history.size() > max_history) {
            history.pop_back();
        }
    }

    //! \brief Returns true if all Graph objects contain NO day data. ie, graph area is completely empty.
    bool isEmpty();

    Day * day() { return m_day; }

    //! \brief Tell all graphs to deslect any highlighted areas
    void deselect();

    QPoint pointClicked() const { return m_point_clicked; }
    void setPointClicked(QPoint p) { m_point_clicked = p; }

    //! \brief Set a redraw timer for ms milliseconds, clearing any previous redraw timer.
    void timedRedraw(int ms=0);

    gGraph *m_selected_graph;
    gToolTip *m_tooltip;
    gParentToolTip *m_parent_tooltip;
    QTimer *timer;

    //! \brief Add the Text information to the Text Drawing Queue (called by gGraphs renderText method)
    void AddTextQue(const QString &text, QRectF rect, quint32 flags, float angle = 0.0,
                    QColor color = Qt::black, QFont *font = defaultfont, bool antialias = true);

    //! \brief Add the Text information to the Text Drawing Queue (called by gGraphs renderText method)
    void AddTextQue(const QString &text, short x, short y, float angle = 0.0,
                    QColor color = Qt::black, QFont *font = defaultfont, bool antialias = true);

//    //! \brief Draw all Text in the text drawing queue

    //! \brief Draw all text components using QPainter object painter
    void DrawTextQue(QPainter &painter);

    //! \brief Draw all text components using QPainter object painter using Pixmapcache
    void DrawTextQueCached(QPainter &painter);

    //! \brief Returns number of graphs contained (whether they are visible or not)
    int size() const { return m_graphs.size(); }

    //! \brief Return individual graph by index value
    gGraph *operator[](int i) { return m_graphs[i]; }

    //! \brief Returns the custom scrollbar object linked to this gGraphArea
    MyScrollBar *scrollBar() const { return m_scrollbar; }

    //! \brief Sets the custom scrollbar object linked to this gGraphArea
    void setScrollBar(MyScrollBar *sb);

    //! \brief Calculates the correct scrollbar parameters for all visible, non empty graphs.
    void updateScrollBar();

    //! \brief Called on resize, fits graphs when too few to show, by scaling to fit screen size. Calls updateScrollBar()
    void updateScale();         // update scale & Scrollbar

    //! \brief Returns a count of all visible, non-empty Graphs.
    int visibleGraphs();

    //! \brief Returns the horizontal travel of the mouse, for use in Mouse Handling code.
    int horizTravel() const { return m_horiz_travel; }

    //! \brief Sets the message displayed when there are no graphs to draw
    void setEmptyText(QString s) { m_emptytext = s; }

    //! \brief Returns the message displayed when there are no graphs to draw
    QString emptyText() { return m_emptytext; }

    //! \brief Sets the message displayed when there are no graphs to draw
    void setEmptyImage(QPixmap pm) { this->m_emptyimage = pm; }

    inline const float &devicePixelRatio() { return m_dpr; }
    void setDevicePixelRatio(float dpr) { m_dpr = dpr; }


    //! \brief Sends day object to be distributed to all Graphs Layers objects
    void setDay(Day *day);

    //! \brief Hides the splitter, used in report printing code
    void hideSplitter() { m_showsplitter = false; }

    //! \brief Re-enabled the in-between graph splitters.
    void showSplitter() { m_showsplitter = true; }

    //! \brief Trash all graph objects listed (without destroying Graph contents)
    void trashGraphs(bool destroy);

    //! \brief Enable or disable the Text Pixmap Caching system preference overide
    void setUsePixmapCache(bool b) { use_pixmap_cache = b; }

    //! \brief Graph drawing routines, returns true if there weren't any graphs to draw
    bool renderGraphs(QPainter &painter);

    /*! \brief Renders the view, exactly as it appears on screen, into a raster pixmap
        without touching OpenGL.

        Used by the F12 screenshot: QWidget::grab() captures a QOpenGLWidget by re-running
        paintGL() into its framebuffer, and on some OpenGL drivers that pass comes out
        corrupted (#237).
        The pixmap carries the widget's device pixel ratio. */
    QPixmap renderToRasterPixmap();

    /*! \brief Readies the view for a full-height screenshot (see Daily::grabTall())

        Call while the view is still shown, and pair with endTallCapture(). Until then:
        - the graphs are drawn from the top of the list (the scroll offset is set aside);
        - a graph that leaves its time scale to the page (setSharedXAxis()) draws its own,
          and is that much taller so its plot keeps the height it has on screen;
        - the scale that stretches a few graphs to fill the view is held as it is on screen,
          even while the view is hidden for the capture. */
    void beginTallCapture();

    /*! \brief The height the graphs need in a full-height screenshot

        The graph crossing \a needed is drawn whole and is the last one
        (TallCapture::graphAreaHeight()). Valid between beginTallCapture() and endTallCapture().
        \param needed The height at which the left sidebar is shown to its bottom
        \return The height to draw the graphs at, never less than \a needed */
    int tallCaptureHeight(int needed) const;

    /*! \brief Renders the graphs to a raster pixmap of \a size, in the widget's coordinates
        scaled by its device pixel ratio, without touching OpenGL

        As renderToRasterPixmap(), but at a size other than the widget's own, so the view (a
        QOpenGLWidget) never has to grow to the height of the screenshot. Valid between
        beginTallCapture() and endTallCapture(). */
    QPixmap renderTallRasterPixmap(const QSize &size);

    //! \brief Puts back what beginTallCapture() changed and schedules a repaint
    void endTallCapture();

    //! \brief Used internally by graph mousehandler to set modifier state
    void setMetaSelect(bool b) { m_metaselect = b; }

    /*! \brief The time the mouse pointer is hovering over, where the graphs draw the line
        cursor; 0 while there is none (see hasCurrentTime()) */
    inline double currentTime() { return m_currenttime; }

    /*! \brief Whether the line cursor has a time. It has none until the mouse has been over a
        graph, and none again once the mouse has left the view (see leaveEvent()). */
    inline bool hasCurrentTime() const { return m_currenttime > 1; }

    //! \brief Forgets the line cursor's time, so that no graph draws the line
    inline void clearCurrentTime() { m_currenttime = 0; }

    //! \brief Returns a context formatted text string with the currently selected time range in days
    QString getRangeInDaysString();

    //! \brief Returns a context formatted text string with the currently selected time range
    QString getRangeString();

    Layer * findLayer(gGraph * graph, LayerType type);

    void populateMenu(gGraph *);

    //! \brief Turns time-alignment mode on or off. In this mode a left-drag on a graph named in
    //!        \a targetGraphNames reports a horizontal shift (alignDrag* signals) instead of
    //!        selecting/zooming; arrow keys, Enter and Esc report alignNudge/alignAccept/alignCancel.
    void setAlignMode(bool on, const QSet<QString>& targetGraphNames = QSet<QString>());
    bool alignMode() const { return m_alignMode; }
    //! \brief Shows \a text next to the mouse pointer (used while an alignment drag is in progress).
    void showAlignLabel(const QString& text);
    //! \brief Decides for which graphs the context menu offers "Align device time...".
    void setAlignMenuPredicate(std::function<bool(gGraph*)> predicate) { m_alignMenuPredicate = std::move(predicate); }
    //! \brief The part of a graph's plot area that is actually visible and grabbable: scrolling
    //!        (unpinned) graphs are hidden under the \a pinnedHeight pixels of pinned graphs.
    static QRect alignHitRect(const QRect &plotRect, bool pinned, int pinnedHeight, const QSize &viewSize);

    QMenu * limits_menu;
    QMenu * lines_menu;
    QMenu * plots_menu;

    QMenu * oximeter_menu;
    QMenu * cpap_menu;


    inline void setCurrentTime(double time) {
        m_currenttime = time;
    }

    inline QPoint currentMousePos() const { return m_mouse; }

    void dumpInfo();
    void resetMouse() { m_mouse = QPoint(0,0); }

    void getSelectionTimes(qint64 & start, qint64 & end);

    //! \brief Whether to show a little authorship message down the bottom of empty graphs.
    void setShowAuthorMessage(bool b) { m_showAuthorMessage = b; }

    // for profiling purposes, a count of lines drawn in a single frame
    int lines_drawn_this_frame;
    int quads_drawn_this_frame;
    int strings_drawn_this_frame;
    int strings_cached_this_frame;

    QVector<SelectionHistoryItem> history;

    static MyDockWindow * dock;
  protected:

    bool event(QEvent * event) Q_DECL_OVERRIDE;

    bool gestureEvent(QGestureEvent * event);
    bool pinchTriggered(QPinchGesture * gesture);


    //! \brief Mouse entered the graph area, including when the graphs appear under a still cursor
    void enterEvent(QEnterEvent * event) override;

    //! \brief Mouse left the graph area; hands keyboard focus back to the widget that had it before hovering
    void leaveEvent (QEvent * event) override;

    //! \brief Takes keyboard focus while the mouse hovers over the graphs, so graph keys work without a click.
    //! Leaves text-entry widgets alone so typing is never interrupted by mouse movement.
    void takeHoverFocus();

    //! \brief The heart of the drawing code
#ifdef BROKEN_OPENGL_BUILD
    void paintEvent(QPaintEvent *) override;
#else
    void paintGL() override;
#endif
    //! \brief Paints the whole view (background, graphs, empty-view message, tooltips)
    //! onto any painter; returns true if any graphs were drawn.
    bool paintView(QPainter &painter);

    //! \brief Calculates the sum of all graph heights
    float totalHeight();

    //! \brief Calculates the sum of all graph heights, taking scaling into consideration
    float scaleHeight();

    //! \brief Update the OpenGL area when the screen is resized
    void resizeEvent(QResizeEvent *) override;

    //! \brief Set the Vertical offset (used in scrolling)
    void setOffsetY(int offsetY);

    //! \brief Set the Horizontal offset (not used yet)
    void setOffsetX(int offsetX);

    //! \brief Mouse Moved somewhere in main gGraphArea, propagates to the individual graphs
    void mouseMoveEvent(QMouseEvent *event) override;
    //! \brief Mouse Button Press Event somewhere in main gGraphArea, propagates to the individual graphs
    void mousePressEvent(QMouseEvent *event) override;
    //! \brief Mouse Button Release Event somewhere in main gGraphArea, propagates to the individual graphs
    void mouseReleaseEvent(QMouseEvent *event) override;
    //! \brief Mouse Button Double Click Event somewhere in main gGraphArea, propagates to the individual graphs
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    /*! \brief Mouse wheel or touchpad scroll somewhere in the main graph area.

        With no modifier key, a vertical movement scrolls the list of graphs and a horizontal
        movement (a two-finger sideways swipe, or a tilt wheel) pans the graphs in time. An
        event is treated as horizontal when its horizontal movement is the larger of the two.
        With Ctrl held, the event is passed to the graph under the pointer, which zooms. */
    void wheelEvent(QWheelEvent *event) override;
    //! \brief Keyboard event while main gGraphArea has focus.
    void keyPressEvent(QKeyEvent *event) override;
    //! \brief Keyboard event while main gGraphArea has focus.
    void keyReleaseEvent(QKeyEvent *event) override;

    //! \brief Add Graph to drawing queue, mainly for the benefit of multithreaded drawing code
    void queGraph(gGraph *, int originX, int originY, int width, int height);


    Day *m_day;

    //! \brief the list of graphs to draw this frame
    QList<gGraph *> m_drawlist;

    //! \brief Linked graph object containing shared GL Context (in this app, daily view's gGraphView)
    gGraphView *m_shared;

    //! \brief List of all graphs contained in this area
    QList<gGraph *> m_graphs;

    //! \brief List of all graphs contained, indexed by title
    QHash<QString, gGraph *> m_graphsbyname;

    //! \brief List of initial settings of all graphs contained in this area
    QList<gGraph *> m_default_graphs;

    //! \variable Vertical scroll offset (adjusted when scrollbar gets moved)
    int m_offsetY;
    //! \variable Horizontal scroll offset (unused, but can be made to work if necessary)
    int m_offsetX;
    //! \variable Scale used to enlarge graphs when less graphs than can fit on screen.
    float m_scaleY;
    float m_dpr;

    bool m_sizer_dragging;
    int m_sizer_index;

    bool m_button_down;
    QPoint m_point_clicked;
    QPoint m_point_released;
    bool m_metaselect;

    //! \brief Widget that had keyboard focus before hovering gave it to the graph view (see takeHoverFocus())
    QPointer<QWidget> m_focusBeforeHover;

    QPoint m_sizer_point;
    int m_horiz_travel;

    MyScrollBar *m_scrollbar;
    QTimer *redrawtimer;

    bool m_graph_dragging;
    int m_graph_index;

    // Time-alignment mode (see setAlignMode())
    gGraph *alignGraphAt(const QPoint &pos) const;
    void noteAlignTarget(gGraph *g);
    void paintAlignFrames(QPainter &painter);
    bool m_alignMode = false;
    QSet<QString> m_alignTargets;
    QList<QPair<gGraph *, QRect>> m_alignPainted;   //!< plot rects of target graphs painted in the last frame
    int m_alignPinnedHeight = 0;                     //!< height of the pinned area in the last frame
    bool m_alignEscPressed = false;                  //!< Esc went down on this view (not in a dialog)
    bool m_alignDragging = false;
    int m_alignDragStartX = 0;
    double m_alignMsPerPx = 0.0;
    std::function<bool(gGraph*)> m_alignMenuPredicate;
    QAction *align_action = nullptr;
    gGraph *m_alignMenuGraph = nullptr;

    qint64 pinch_min, pinch_max;

    //! \brief List of all queue text to draw.. not sure why I didn't use a vector here.. Might of been a leak issue
    QVector<TextQue> m_textque;

    //! \brief ANother text que with rect alignment capabilities...
    QVector<TextQueRect> m_textqueRect;

    int m_lastxpos, m_lastypos;

    QString m_emptytext;
    QPixmap m_emptyimage;

    bool m_showsplitter;

    // msec in epoch of first day and last day of range
    qint64 m_minx, m_maxx;

    QVector<SelectionHistoryItem> fwd_history;
    float print_scaleX, print_scaleY;

    QPixmap previous_day_snapshot;
    QPixmap current_day_snapshot;
    bool m_fadingOut;
    bool m_fadingIn;
    bool m_limbo;
    bool m_fadedir;
    bool m_inAnimation;
    bool m_blockUpdates;

    QPoint m_mouse;
    double m_currenttime;

    QTime m_animationStarted;

    bool use_pixmap_cache;

    QPixmapCache pixmapcache;

    QElapsedTimer horizScrollTime, vertScrollTime;
    QMenu * context_menu;
    QMenu *m_nasalSmoothing = nullptr;
    QAction *m_showDesatFill = nullptr;
    QAction *m_hideGraphAction = nullptr;
    QMenu *m_eventTypes = nullptr;
    QAction * pin_action;
    QAction * popout_action;
    QPixmap pin_icon;
    gGraph *pin_graph;
    gGraph *popout_graph;

    QAction * snap_action;

    QAction * zoom100_action;
    QAction * reset_action;                 //!< "Reset Graph Heights"
    /*! \brief "Show Settings Changes": ticked while the Overview graphs mark each change of
        device settings with a dashed line (AppSetting->showSettingsChanges(), one setting for
        all of them). Only in the menu of a graph that has those lines (gSettingsChangeLines). */
    QAction * m_settingsChangesAction = nullptr;

    // Card look menu (built on first use by arrangeCardMenu)
    //! \brief Puts the menu's items in the card look's order, under its section headings (once)
    void arrangeCardMenu();
    //! \brief A section heading for the card menu: a small bold label that cannot be chosen
    QAction * menuHeading(const QString &text);
    //! \brief Ticks the one Y-axis item that describes what graph g's axis is doing: Dynamic
    //! while it is in effect, otherwise the scaling mode (Auto, Default or Override)
    void updateScaleTicks(gGraph *g);
    bool m_cardMenuBuilt = false;
    QAction * m_headDisplay = nullptr;
    QAction * m_headYAxis = nullptr;
    QAction * m_headOverlays = nullptr;
    QAction * m_autoScale = nullptr;
    QAction * m_defaultScale = nullptr;
    QAction * m_dynamicScale = nullptr;    //!< Card look: the Daily graphs' dynamic Y scale
    QAction * m_closeAction = nullptr;
    gGraph * m_menuGraph = nullptr;         //!< The graph the open menu belongs to
    gGraph * m_menuHover = nullptr;         //!< The graph whose menu button is under the mouse
    QWidget * caller;

    bool m_showAuthorMessage;
    GraphLook m_look = GraphLook::Classic;  //!< How graphs are framed (see setLook())
    int m_defaultGraphHeight;               //!< See setDefaultGraphHeight()
    bool m_sharedXAxis = false;             //!< See setSharedXAxis()

    // Full-height screenshot (beginTallCapture() .. endTallCapture())
    QSharedPointer<ManualScoring::Result> m_scoringResult;
    std::function<QPair<qint64, qint64>(const ScoringResize::Target &)> m_scoringLimits;
    ScoringResize::Target m_scoringTarget;
    QPair<qint64, qint64> m_scoringBounds, m_scoringLive;
    QPointer<gGraph> m_scoringGraph;
    bool m_scoringDragging = false;
    bool m_scoringCursor = false;
    ScoringResize::Target scoringEdgeAt(const QPoint &pos, gGraph **graph);
    bool m_scoringMode = false;
    bool m_scoringEscapePressed = false;
    bool m_tallCapture = false;             //!< Between beginTallCapture() and endTallCapture()
    bool m_tallOwnAxes = false;             //!< The graphs draw the time scale they left to the page
    int m_tallSavedOffsetY = 0;             //!< The scroll offset to put back
    QSize m_canvas;                         //!< Size being drawn at; invalid = the widget's own

    //! \brief The width the paint path draws at: the widget's, or that of renderTallRasterPixmap()
    int viewWidth() const { return m_canvas.isValid() ? m_canvas.width() : width(); }
    //! \brief The height the paint path draws at: the widget's, or that of renderTallRasterPixmap()
    int viewHeight() const { return m_canvas.isValid() ? m_canvas.height() : height(); }

    /*! \brief The height \a g is drawn at: its own height by the view's scale, plus, in a
        full-height screenshot, the height of the time scale it normally leaves to the page */
    float drawnHeight(gGraph *g) const;

  signals:
    //! \brief The view has just drawn itself
    void painted();
    void scoringRangeSelected(gGraph *graph, qint64 from, qint64 to, QPoint position);
    void scoringContextRequested(gGraph *graph, qint64 time, QPoint position);
    void scoringModeExitRequested();
    void scoringResized(const ScoringResize::Target &target, qint64 startMs, qint64 endMs);
    //! \brief The user switched a summary chart's dotted line on or off
    void summaryLinesChanged();
    //! \brief Sent on each paint while the line cursor has a time: that time, or 0 with no graphs drawn
    void updateCurrentTime(double);
    /*! \brief Sent on each paint while there is no line cursor (it is switched off, or the mouse
        is not over the graphs): the time range shown, the start 0 with no graphs drawn */
    void updateRange(double,double);
    void GraphsChanged();
    void eventTypesChanged();
    void XBoundsChanged(qint64 ,qint64);
    void alignDragStarted();
    void alignDragMoved(double rawDeltaMs, double msPerPx);
    void alignDragFinished();
    void alignNudge(qint64 deltaMs);
    void alignAccept();
    void alignCancel();
    void alignRequestedForGraph(gGraph *graph);

  public slots:
    //! \brief Callback from the ScrollBar, to change scroll position
    void scrollbarValueChanged(int val);

    //! \brief Simply refreshes the GL view, called when timeout expires.
    void refreshTimeout();

    //! \brief Call UpdateGL unless animation is in progress
    void redraw();

    //! \brief Resets all contained graphs to have a uniform height.
    void resetLayout();

    void resetZoom();

    void dataChanged();


    bool hasSnapshots();

    void popoutGraph();
    void togglePin();
protected slots:
    void onLinesClicked(QAction *);
    void onPlotsClicked(QAction *);
    void onOverlaysClicked(QAction *);
    void onSnapshotGraphToggle();
    void onAlignAction();
};

extern const quint16 gVversion;   //!< Current .shg layout format version (defined in gGraphView.cpp)

#endif // GGRAPHVIEW_H
