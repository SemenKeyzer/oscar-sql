/* Daily GUI Headers
 *
 * Copyright (c) 2019-2026 The OSCAR Team
 * Copyright (C) 2011-2018 Mark Watkins
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef DAILY_H
#define DAILY_H

#include <QMenu>
#include <QAction>
#include <QWidget>
#include <QTreeWidget>
#include <QHBoxLayout>
#include <QPushButton>
#include <QLabel>
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)  || defined (NEEDS_WORK)
#include <QtOpenGL/QGLContext>
#else
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#endif
#include <QScrollBar>
#include <QTableWidgetItem>
#include <QTextBrowser>
#include <QBitArray>

#include "SleepLib/profiles.h"
#include "mainwindow.h"
#include "Graphs/gGraphView.h"
#include "Graphs/gLineChart.h"
#include "sessionbar.h"
#include "mytextbrowser.h"
#include "dailydetails.h"
#include "timealignsession.h"
class SaveGraphLayoutSettings;


namespace Ui {
    class Daily;
}

class MainWindow;
class DailySearchTab;
class TimeAlignBar;
class gFlagsGroup;
class DailyTimeAxis;
class DailyToolbar;
class DailyDetailsPanel;
class gDesatFill;
namespace ManualScoring { struct Result; }
namespace analysis { struct Desaturation; }


/*! \class Daily
    \brief OSCAR's Daily view which displays the calendar and all the graphs relative to a selected Day
    */
class Daily : public QWidget
{
    Q_OBJECT

friend class Journal;
#ifdef UNITTEST_MODE
friend class EventsTreeTests;
#endif
public:
    /*! \fn Daily()
        \brief Constructs a Daily object
        \param parent * (QObject parent)
        \param shared *

        Creates all the graph objects and adds them to the main gGraphView area for this tab.

        shared is not used for daily object, as it contains the default Context..
        */
    explicit Daily(QWidget *parent, gGraphView *shared);
    ~Daily();

    /*! \fn ReloadGraphs()
        \brief Reload all graph information from disk and updates the view.
        */

    void ReloadGraphs();
    /*! \fn ResetGraphLayout()
        \brief Resets all graphs in the main gGraphView back to constant heights.
        */
    void ResetGraphLayout();

    /*! \fn ResetGraphOrder()
        \brief Resets all graphs in the main gGraphView back to their initial order.
        */
    void ResetGraphOrder(int type = 0);

    /*! \fn updateLeftSidebar()
        /brief Updtes left sidebar to reflect changes in pie chart visibility
        */
    void updateLeftSidebar();

    /*! \fn graphView()
        \returns the main graphView area for the Daily View
        */
    gGraphView *graphView() { return GraphView; }

    /*! \brief True when this page has the Modern look (graph cards, a fixed time axis, the
        Details tab as cards). Read once from AppSetting->useNewPages() when the page is
        built; MainWindow rebuilds the page when the setting changes. */
    bool modern() const { return m_modern; }

    /*! \fn RedrawGraphs()
        \brief Calls updateGL on the main graphView area, redrawing the OpenGL area
        */
    void RedrawGraphs();

    void redrawWithZoom();

    /*! \fn LoadDate()
        \brief Selects a new day object, unloading the previous one, and loads the graph data for the supplied date.
        \param QDate date
        */
    void LoadDate(QDate date);

    /*! \brief Shows \a date at once, where LoadDate() only asks for it to be shown when the
        program is next idle. For a caller that goes on to use the Daily tab's graphs of that
        night, as the Combined PDF Report does. An invalid date is ignored. */
    void LoadDateNow(QDate date);

    /*! \fn getDate()
        \brief Returns the most recently loaded Date
        \return QDate
        */
    QDate getDate() { return previous_date; }

    /*! \brief Gives the calendar and the date button light or dark colours to match the colour
        scheme, and reformats the days shown. Call after a switch between light and dark. */
    void applyTheme();

    /*! \fn UnitsChanged()
        \brief Called by Profile editor when measurement units are changed
        */
    void UnitsChanged();

    /*! \fn GetJournalSession(QDate date)
        \brief Looks up if there is a journal object for a supplied date
        \param QDate date
        \returns Session * containing valid Journal Session object or nullptr if none found.
    */
    Session * GetJournalSession(QDate date, bool create=true);

    QString GetDetailsText();
    /*! \fn eventBreakdownPie()
        \brief Returns a pointer to the Event Breakdown Piechart for the Report Printing module
        \returns gGraph * object containing this chart
        */
    gGraph * eventBreakdownPie() { return graphlist["EventBreakdown"]; }

    void clearLastDay();
    void clearJournalNotesEditor();

    /*! \fn releaseDayData()
        \brief Drops every pointer the Daily page holds into the displayed day's sessions.

        Call before destroying sessions in a loop that runs the event loop. The page repaints
        empty until the next LoadDate(), which the caller must make.
        */
    void releaseDayData();

    /*! \fn updateCalendarDays(const QList<QDate> &dates)
        \brief Refreshes the calendar appearance for each of the supplied dates.
        \param dates Dates whose data changed outside the normal load/unload cycle

        Used after bulk operations such as purging a range of days, where the
        affected dates are not reloaded individually and would otherwise keep
        their stale colour and font attributes.
        */
    void updateCalendarDays(const QList<QDate> &dates);

    /*! \fn Unload(QDate date)
        \brief Saves any journal changes for the provided date.
        \param QDate date
        */
    void Unload(QDate date=QDate());
    //! \brief Stores the journal notes of \a date (without leaving the day)
    void saveJournal(QDate date);

    /*! \fn finishAlign(bool allowCancel)
        \brief Leaves time-alignment mode, asking whether to save an unsaved shift.
        \param allowCancel offer Cancel (for actions that can be abandoned, like changing the date)
        \return false only when the user chose Cancel */
    bool finishAlign(bool allowCancel);

    void setSidebarVisible(bool visible);
    void setCalendarVisible(bool visible);

    void addBookmark(qint64 st, qint64 et, QString text);
    void verifyBookMarkName(QTableWidgetItem *item);
    void hideSpaceHogs();
    void showSpaceHogs();

    /*! \brief True when a screenshot of this page should be the full-height one (grabTall()):
        the left sidebar is shown and its Details tab is in front. With another tab in front,
        or the sidebar hidden, the screenshot is the ordinary one of the window as displayed. */
    bool tallCaptureAvailable() const;

    /*! \brief Draws the page tall enough to show the whole Details tab, for a screenshot

        The page is drawn as if it were taller than the window:
        - Modern: every card of the Details tab is open, except Event Breakdown, which is as
          the user has it; each graph draws its own time scale, and the shared one under the
          graphs is left out.
        - Classic: the Details text is shown at its full length.
        - The graphs are drawn from the top of the list, at the zoom and heights shown on
          screen, down to the one that crosses the bottom of the left sidebar; that one is
          drawn whole and nothing follows it.
        - The calendar and the pie chart are as the user has them.

        For this the page is given the tall size for a moment and laid out by Qt. The graph
        view is hidden meanwhile, so that its OpenGL framebuffer does not grow, and its graphs
        are painted in from a raster render (gGraphView::renderTallRasterPixmap()). Everything
        is put back before the function returns, and it never runs the event loop, so nothing
        of this reaches the screen.

        \return The page, at least as tall as it is on screen, carrying the display's device
                pixel ratio */
    QPixmap grabTall();

    QLabel * getDateDisplay();


    void showAllGraphs(bool show);
    void showGraph(int index,bool show, bool updateGraph=true);
    void showAllEvents(bool show);
    void showEvent(int index,bool show, bool updateEvent=true);
    void updateEventsCombo(Day*);
    QString STR_HIDE_ALL_EVENTS =QString(tr("Hide All Events"));
    QString STR_SHOW_ALL_EVENTS =QString(tr("Show All Events"));
    QString STR_HIDE_ALL_GRAPHS =QString(tr("Hide All Graphs"));
    QString STR_SHOW_ALL_GRAPHS =QString(tr("Show All Graphs"));
    static QString convertHtmlToPlainText(QString html) ;
signals:
    void dateLoaded(QDate date);

public slots:
    void on_LineCursorUpdate(double time);
    void on_RangeUpdate(double minx, double maxx);

private slots:
    void on_ReloadDay();

    void onAlignButtonClicked(bool checked);
    void onAlignRequestedForGraph(gGraph *graph);
    void onAlignDeviceChosen(Machine *mach);
    void onAlignOffsetChanged(qint64 ms);
    void onAlignNudge(qint64 deltaMs);
    void onAlignDragStarted();
    void onAlignDragMoved(double rawDeltaMs, double msPerPx);
    void onAlignDragFinished();
    void onAlignSameAsLastNight();
    void onAlignMoreOptions();
    void onAlignSave();
    void onAlignCancel();

    /*! \fn on_calendar_currentPageChanged(int year, int month);
        \brief Scans through all days for this month, updating the day colors for the calendar object
        \param int year
        \param int month
        */
    void on_calendar_currentPageChanged(int year, int month);

    /*! \fn on_calendar_selectionChanged();
        \brief Called when the calendar object is clicked. Selects and loads a new date, unloading the previous one.
        */
    void on_calendar_selectionChanged();

    /* Journal Notes edit buttons I don't want to document */
    void on_JournalNotesItalic_clicked();
    void on_JournalNotesBold_clicked();
    void on_JournalNotesFontsize_activated(int index);
    void on_JournalNotesColour_clicked();
    void on_JournalNotesUnderline_clicked();

    void on_treeWidget_itemSelectionChanged();


    /*! \fn on_nextDayButton_clicked();
        \brief Step backwards one day (if possible)
        */
    void on_prevDayButton_clicked();

    /*! \fn on_nextDayButton_clicked();
        \brief Step forward one day (if possible)
        */
    void on_nextDayButton_clicked();

    /*! \fn on_calButton_toggled();
        \brief Hides the calendar and put it out of the way, giving more room for the Details area.
        */
    void on_calButton_toggled(bool checked);

    /*! \fn on_todayButton_clicked();
        \brief Select the most recent day.
        */
    void on_todayButton_clicked();

    /*! \fn Link_clicked(const QUrl &url);
        \brief Called when a link is clicked on in the HTML Details tab
        \param const QUrl & url
        */
    void Link_clicked(const QUrl &url);

    void on_evViewSlider_valueChanged(int value);

    /*! \fn on_treeWidget_itemClicked(QTreeWidgetItem *item, int column);
        \brief Called when an event is selected in the Event tab.. Zooms into the graph area.
        \param QTreeWidgetItem *item
        \param int column
        */
    void on_treeWidget_itemClicked(QTreeWidgetItem *item, int column);

    /*! \fn graphtogglebutton_toggled(bool)
        \brief Called to hide/show a graph when on of the toggle bottoms underneath the graph area is clicked
        \param bool button status
        */
    void graphtogglebutton_toggled(bool);

    /*! \fn on_addBookmarkButton_clicked()
        \brief Current selected graph Area is added to Bookmark's list for this day's journal object.
        */
    void on_addBookmarkButton_clicked();

    /*! \fn on_removeBookmarkButton_clicked()
        \brief Currently selected bookmark is removed from this day's Bookmark list.
        */
    void on_removeBookmarkButton_clicked();

    /*! \fn on_bookmarkTable_currentItemChanged(QTableWidgetItem *item, QTableWidgetItem *previous)
        \brief Called when a bookmark has been selected.. Zooms in on the area
        \param QTableWidgetItem *item
        \param QTableWidgetItem *previous
        */

   void on_bookmarkTable_currentItemChanged(QTableWidgetItem *current, QTableWidgetItem *previous);

    /*! \fn on_bookmarkTable_itemChanged(QTableWidgetItem *item);
        \brief Called when bookmarks have been altered.. Saves the bookmark list to Journal object.
        */
    void on_bookmarkTable_itemChanged(QTableWidgetItem *item);

    void on_graphCombo_activated(int index);

    void set_NotesUI(QString htmlNote);
    void set_BookmarksUI( QVariantList& start , QVariantList& end , QStringList& notes, qint64 drift=0);

#ifndef REMOVE_FITNESS
    /*! \fn on_ouncesSpinBox_valueChanged(int arg1);
        \brief Called when the zombie slider has been moved.. Updates the BMI dislpay and journal objects.

        Also Refreshes the Overview charts
        */

    void setup_ZombieUIWidgets(int zombieValue, bool zombieMode, bool setup);
    void set_ZombieUI(int ,bool init=false);
    void on_ZombieSlider_valueChanged(int value);
    void on_ZombieSpinBox_valueChanged(double d);
    void on_Units10_100_clicked();

    void set_WeightUI(double weight_kg);
    void set_BmiUI(double weight_kg);                               // should be a part of weight.

    /*! \fn on_weightSpinBox_editingFinished();
        \brief Called when weight has changed.. Updates the BMI dislpay and journal objects.

        Also Refreshes the Overview charts
        */

    void on_weightSpinBox_editingFinished();

    void on_weightSpinBox_valueChanged(double arg1);
#endif

    bool rejectToggleSessionEnable(Session * sess);

    void doToggleSession(Session *);

    void on_eventsCombo_activated(int index);

    void updateGraphCombo();

    void on_splitter_2_splitterMoved(int pos, int index);

    void on_layout_clicked();
    void on_graphHelp_clicked();

protected:
    virtual void showEvent(QShowEvent *);
    //! \brief Puts the page's palette back when something else has changed it (see applyPagePalette())
    void changeEvent(QEvent *event) override;

private:
    void refreshAnalysisPage(Day *day);
    class QWidget *m_analysisPage = nullptr;
    class QTextBrowser *m_analysisSummary = nullptr;
    class AnalysisTab *m_analysisDifferences = nullptr;
    bool m_modern = false;          //!< See modern()
    QString m_calendarStyleSheet;   //!< The calendar's style sheet from the form, in light colours
    QPalette m_formPalette;         //!< The page's palette from the form, in light colours
    bool m_formPaletteKept = false; //!< m_formPalette holds the form's palette (not so while the form is being built)
    bool m_applyingPalette = false; //!< applyPagePalette() is setting the palette
    /*! \brief Gives the page the form's palette in light mode and the application's in dark mode

        Called from applyTheme(), and again whenever the page's palette changes: restyling the
        application (ToolTipColors::apply()) makes Qt put back the palette each widget had when
        its style was last applied, which undoes a palette set since then. */
    void applyPagePalette();
    QString m_calButtonStyleSheet;  //!< The date button's style sheet from the form, in light colours
    //! \brief Sets the calendar's weekend text to the weekday colour for the current mode
    void applyWeekendFormat();
    //! \brief Modern: the calendar card, the day bar and the tabs in theme colours (see applyTheme())
    void applyModernStyles();
    double  calculateBMI(double weight_kg, double height_cm);
    void set_JournalZombie(QDate&, int);
    void set_JournalWeightValue(QDate&, double kgs);
    void set_JournalNotesHtml(QDate&, QString html);

    /*! \fn CreateJournalSession()
        \brief Create a new journal session for this date, if one doesn't exist.
        \param QDate date

        Creates a new journal device record if necessary.
        */
    Session * CreateJournalSession(QDate date);

    /*! \fn deleteJournalSession(Session *journal, QDate date)
        \brief Removes an empty journal session from both memory and database.
        \param journal Pointer to the session to delete (caller must not use it after this call)
        \param date Date of the journal session being removed
        */
    void deleteJournalSession(Session *journal, QDate date);

    /*! \fn update_Bookmarks()
        \brief Saves the current bookmark list to the Journal object
        */
    void update_Bookmarks();

    /*! \fn Load(QDate date)
        \brief Selects a new day object, loads it's content and generates the HTML for the Details tab
        \param QDate date
        */
    void Load(QDate date);
    /*! \fn UpdateCalendarDay(QDate date)
        \brief Updates the calendar visual information, changing a dates color depending on what data is available.
        \param QDate date
        */
    void UpdateCalendarDay(QDate date);
    /*! \brief Populates the Events tree from the supplied Day object.
        \details One row per event type with its events, then the session start and end
        times, then (with the "consolidate events" preference) a list of all events in time
        order. Each row carries the time a click jumps to, and a span event's row its
        span (spanStartRole, spanEndRole). Static, reading its preferences
        from the current profile, so that tests/eventstreetests.cpp can call it without a
        Daily page.
        \param tree  tree to fill; cleared first
        \param day   day to show, or null to leave the tree empty
        */
    static void UpdateEventsTree(QTreeWidget * tree,Day *day);

    virtual bool eventFilter(QObject *object, QEvent *event);

    void updateCube();

    void setGraphText();
    void setFlagText();
    DailySearchTab* dailySearchTab = nullptr;


    QPair<qint64, qint64> scoringLimits(const ScoringResize::Target &target);
    void onScoringResized(const ScoringResize::Target &target, qint64 startMs, qint64 endMs);
    void refreshScoringDay();
    void populateScoringHistory(Day *day);
    QTreeWidget *m_scoringHistory = nullptr;
    void setRepeatedScoringType(ChannelID channel);
    QCheckBox *m_repeatScoring = nullptr;
    ChannelID m_repeatedScoringType = 0;
    QSharedPointer<QVector<analysis::Desaturation>> m_scoringDesaturations;
    gDesatFill *m_desatFill = nullptr;
    QLabel *m_scoredRei = nullptr;
    void refreshScoringOverlay(Day *day);
    void onScoringRange(gGraph *graph, qint64 startMs, qint64 endMs, QPoint position);
    void onScoringContext(gGraph *graph, qint64 timeMs, QPoint position);
    void applyScoring(const QVariantMap &choice, qint64 startMs, qint64 endMs);
    QSharedPointer<ManualScoring::Result> m_scoringResult;
    QString getAHI (Day * day, bool isBrick);
    QString getSessionInformation(Day *);
    QString getMachineSettings(Day *);
    QString getStatisticsInfo(Day *);
    QString getCPAPInformation(Day *);
    QString getOximeterInformation(Day *);
    QString getEventBreakdown(Day *);
    QString getPieChart(float values, Day *);
    QString getIndices(Day * day, QHash<ChannelID, EventDataType>& values );
    QString getSleepTime(Day *);
    QString getLeftSidebar (bool honorPieChart);

    /*! \brief What the Modern Details tab shows for \a day (null when the date has no data)
        \param brick The CPAP device records only compliance data
        \param otherDevices The day has an oximeter or a position sensor */
    DailyDetails::Page detailsPage(Day *day, QDate date, bool brick, bool otherDevices);
    //! Modern: the Details tab's cards (null in Classic)
    DailyDetailsPanel *m_detailsPanel = nullptr;

    QHash<QString, gGraph *> graphlist;

    // Time alignment of non-CPAP devices (Align bar)
    QList<Machine *> alignCandidates(Day *day) const;
    QSet<QString> alignTargetGraphs(Machine *mach, Day *day) const;
    void startAlign(Machine *mach);
    void stopAlign();
    void afterAlignSaved();
    void refreshAlignStatus();
    void updateAlignButton(Day *day);
    QPushButton *alignButton = nullptr;
    TimeAlignBar *m_alignBar = nullptr;
    TimeAlignSession *m_alignSession = nullptr;
    qint64 m_alignDragBaseMs = 0;

    QHash<QString,QPushButton *> GraphToggles;
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)  || defined (NEEDS_WORK)
    QGLContext *offscreen_context;
#else
    QOpenGLContext *offscreen_context;
#endif

    QList<int> splitter_sizes;

    Ui::Daily *ui;
    QDate previous_date;
    QMenu *show_graph_menu;

    gGraphView *GraphView,*snapGV;
    gGraph* sleepFlags;
    gFlagsGroup* sleepFlagsGroup;
    MyScrollBar *scrollbar;
    QHBoxLayout *layout;
    QLabel *emptyToggleArea;
    QIcon * icon_on;
    QIcon * icon_off;
    QIcon * icon_up_down;
    QIcon * icon_warning;

    SessionBar * sessionbar = nullptr;
    MyLabel * dateDisplay = nullptr;
    //! Modern: the time scale under the graphs, shared by all of them (null in Classic)
    DailyTimeAxis * m_timeAxis = nullptr;
    //! Modern: the bar above the graphs with the device line and the drop-downs (null in Classic)
    DailyToolbar * m_toolbar = nullptr;

    MyTextBrowser * webView;
    Day * lastcpapday;

    gLineChart *leakchart;

    //! Type of the Events tree's "Session Start Times" row; a click shows the time after it
    static constexpr int eventTypeStart = QTreeWidgetItem::UserType+1;
    //! Type of the Events tree's "Session End Times" row; a click shows the time before it
    static constexpr int eventTypeEnd   = QTreeWidgetItem::UserType+2;
    //! Data role of an Events tree row of a span event: the span's start, ms since the epoch
    static constexpr int spanStartRole = Qt::UserRole+1;
    //! Data role of an Events tree row of a span event: the span's end, ms since the epoch
    static constexpr int spanEndRole   = Qt::UserRole+2;

    /*! \brief The time range a click on an Events tree row zooms the graphs to
        \details The event window (\a periodMs, the "event window size" preference) before
        \a time with a tenth of it after, or for a session start the other way round. A span
        event that does not fit is shown whole, with a margin each side of a tenth of the
        span or of the window, whichever is larger: steady breathing, for one, can last an
        hour. Static so that tests/eventstreetests.cpp can call it.
        \param time       the time the row jumps to, ms since the epoch
        \param afterTime  show the time after \a time (session start rows)
        \param spanStart  the span's start, ms since the epoch; ignored unless before \a spanEnd
        \param spanEnd    the span's end, ms since the epoch
        \param periodMs   the event window, ms
        \return the range's start and end, ms since the epoch
        */
    static QPair<qint64, qint64> eventJumpRange(qint64 time, bool afterTime,
                                                qint64 spanStart, qint64 spanEnd, qint64 periodMs);

#ifndef REMOVE_FITNESS
    double user_weight_kg;
    double user_height_cm;
#endif
    constexpr static double zeroD = 0.0001 ;

    /*! \brief The calendar hint's journal line: "Journal: weight 80.0 kg, feeling 7.0/10, notes, Bookmarks: 2".
     *  \param journalDay The day's journal (MT_JOURNAL), not null.
     *  \param bookmarks  Number of bookmarks on the day.
     */
    static QString calendarJournalLine(Day *journalDay, int bookmarks);

    bool BookmarksChanged;

    SaveGraphLayoutSettings* saveGraphLayoutSettings=nullptr;

    enum LEFT_SIDEBAR { LSB_FIRST ,
        LSB_MACHINE_INFO ,
        LSB_SLEEPTIME_INDICES ,
        LSB_PIE_CHART ,
        LSB_STATISTICS ,
        LSB_OXIMETER_INFORMATION ,
        LSB_DEVICE_SETTINGS  ,
        LSB_SESSION_INFORMATION  ,
        LSB_END_SIZE };
    QBitArray leftSideBarEnable = QBitArray(LSB_END_SIZE,true);
    void htmlLsbSectionHeader (QString& html, const QString& name,LEFT_SIDEBAR checkBox) ;
    void htmlLsbSectionHeaderInit (bool section=true) ;
    bool htmlLsbPrevSectionHeader = true;
};

#endif // DAILY_H
