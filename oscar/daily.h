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
#include <QSharedPointer>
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

#include "SleepLib/manual_scoring.h"
#include "SleepLib/profiles.h"
#include "mainwindow.h"
#include "Graphs/gGraphView.h"
#include "Graphs/gLineChart.h"
#include "sessionbar.h"
#include "mytextbrowser.h"
#include "timealignsession.h"
#include "SleepLib/analysis/day_scorer.h"
class SaveGraphLayoutSettings;


namespace Ui {
    class Daily;
}

class MainWindow;
class DailySearchTab;
class TimeAlignBar;
class gFlagsGroup;
class AnalysisTab;
class gDifferenceOverlay;


/*! \class Daily
    \brief OSCAR's Daily view which displays the calendar and all the graphs relative to a selected Day
    */
class QScrollBar;
class Daily : public QWidget
{
    Q_OBJECT

friend class Journal;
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
    //! As LoadDate(), but the day is loaded before this returns: for printing one day after another.
    void LoadDateNow(QDate date);
    //! The names of the graphs in their standard order.
    static QStringList standardGraphNames();
    //! The glossary entry explaining the graph \a name; empty when its channel's description does.
    static QString helpKeyForGraph(const QString &name);
    //! The name of an event type in the Events tab; "Channel N" for one without a name.
    static QString eventTreeName(ChannelID code);
    //! Whether channel \a code is listed: OSCAR's own analysis channels only while the analysis is shown.
    static bool channelShown(ChannelID code, bool analysisShown);
    //! The AHI frame's figures: \a name with the device's AHI large, then "OSCAR analysis — X |
    //! manual scoring — Y" ("—" for NaN; no analysis part unless \a analysisShown).
    static QString ahiFiguresHtml(const QString &name, double deviceAhi, double analysisAhi, bool analysisShown, double manualAhi,
                                  const QString &title = QString());
    //! The Manual analysis page: the AHI after manual scoring and \a scoringBlock (the edits), or a
    //! hint how to start when there are none.
    static QString manualAnalysisHtml(const QString &scoringBlock, double correctedAhi, double deviceAhi, const QString &name,
                                      bool cpapData = true, const QString &countsTable = QString(), bool baseIsAnalysis = false);
    //! "type: device → after manual scoring" per hour, for the event types manual scoring changed; empty if none.
    static QString manualCountsHtml(Day *day);
    //! "Flow limitation (manual scoring): X% of the night, Y min" when stretches are marked; else empty.
    static QString manualFlowHtml(Day *day);
    //! The index table: the device's own figures, then OSCAR's analysis under its heading (when \a analysisShown).
    //! On a night without CPAP hours the analysis' rows are per \a analysedHours (a sleep screener's recording).
    static QString indicesHtml(Day *day, bool analysisShown, QHash<ChannelID, EventDataType> &values, double analysedHours = 0);
    //! A sleep screener's night: the REI (OSCAR's analysis of its nasal flow) large, its apneas and hypopneas beneath.
    static QString reiFiguresHtml(double rei, int apneas, int hypopneas, double manualRei = std::numeric_limits<double>::quiet_NaN());
    //! An empty white row of \a columns that sets one block of the index table apart from the next.
    static QString blockSeparatorRow(int columns);
    //! A left-sidebar section heading: \a name links to folding the section; \a afterLink (e.g. a mark) follows it.
    //! The long slider above the graphs, in seconds from the start of the night.
    struct NightScroll {
        bool enabled = false;   //!< false when the whole night is shown
        int maximum = 0;
        int pageStep = 0;       //!< the shown window's width
        int value = 0;          //!< the shown window's start
    };
    static NightScroll nightScroll(qint64 nightFirst, qint64 nightLast, qint64 shownFirst, qint64 shownLast);
    //! The shown window moved to \a value (seconds into the night), its width kept.
    static QPair<qint64, qint64> scrolledRange(qint64 nightFirst, qint64 shownFirst, qint64 shownLast, int value);
    static QString lsbHeaderHtml(const QString &name, int checkBox, const QString &afterLink = QString(), bool on = true);
    //! Hides the analysis graphs and the Analysis tab while the analysis is hidden (analysisShown()).
    void applyAnalysisShown();
    //! The calendar's look of \a date, after its data changed from outside this page.
    void refreshCalendarDay(QDate date) { UpdateCalendarDay(date); }
    //! Sets the "OSCAR analysis" button without emitting analysisToggled().
    void setAnalysisButtonChecked(bool on);
    //! Switches scoring mode on or off, as the "Scoring" button does (the View menu's item).
    void setScoringMode(bool on);
    //! A link of the manual scoring list: \a what ("jump", "undo") of the edit \a id.
    static QString scoringLink(const QString &what, qint64 id);
    //! The parts of a scoringLink(); false for another link.
    static bool parseScoringLink(const QUrl &url, QString *what, qint64 *id);

    /*! \fn getDate()
        \brief Returns the most recently loaded Date
        \return QDate
        */
    QDate getDate() { return previous_date; }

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
    //! \brief Drops the view's pointers into the shown day's sessions (graphs and
    //! session bar) before they are deleted, as a purge does; LoadDate() shows the day again.
    void detachDay();
    void clearJournalNotesEditor();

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

    QLabel * getDateDisplay();

    //void populateSessionWidget();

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
    //! The "OSCAR analysis" button was switched by the user.
    void analysisToggled(bool on);
    //! Scoring mode went on or off (the button, the banner's close, Esc).
    void scoringModeChanged(bool on);
    void dateLoaded(QDate date);

public slots:
    void on_LineCursorUpdate(double time);
    void on_RangeUpdate(double minx, double maxx);

private slots:
    //! The event types list after a type was switched elsewhere (the graph's menu).
    void syncEventsCombo();
    void on_ReloadDay();

    void onAlignButtonClicked(bool checked);
    // Manual scoring mode
    //! Each new selection takes \a type at once (0: the menu asks).
    void setRepeatType(ChannelID type);
    void onScoringButtonToggled(bool on);
    void onScoringRange(gGraph *graph, qint64 startMs, qint64 endMs, QPoint globalPos);
    void onScoringContext(gGraph *graph, qint64 timeMs, QPoint globalPos);
    //! An edge was dragged on the flow graph: new bounds of an event or an excluded stretch.
    void onScoringResized(const ScoringResize::Target &t, qint64 startMs, qint64 endMs);
    void onAlignRequestedForGraph(gGraph *graph);
    void onAlignDeviceChosen(Machine *mach);
    void onAlignOffsetChanged(qint64 ms);
    //! The stored analysis of these days changed (a time correction, say): refresh it
    //! if the shown day is among them.
    void onAnalysisDaysChanged(const QList<QDate> &dates);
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

private:
    //! Shows \a date in the calendar without its selection signal.
    void selectCalendarDate(QDate date);
    //! Brings the day's analysis up to date (before the graphs are given the day) and
    //! fills the Analysis tab.
    void loadAnalysis(Day *day);
    //! The "Analysis (second opinion)" sidebar section.
    QString getAnalysisInformation(Day *day);
    //! After the shown day's analysis changed: sidebar, tab and graphs, keeping the zoom.
    void refreshAnalysis();
    AnalysisTab *m_analysisTab = nullptr;
    gDifferenceOverlay *m_differenceOverlay = nullptr;   //!< owned by the flow graph
    class gDesatFill *m_desatFill = nullptr;              //!< owned by the SpO2 graph
    //! Gives the flow graph the day's differences from the device, if they are to be shown.
    void updateDifferenceOverlay();
    analysis::DayResult m_analysisResult;
    QString m_analysisSource;
    bool m_analysisShown = false;
    bool m_loadingAnalysis = false;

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
    /*! \fn UpdateEventsTree(QDate date)
        \brief Populates the Events tree from the supplied Day object.
        \param QTreeWidget * tree
        \param Day *
        */
    static void UpdateEventsTree(QTreeWidget * tree, Day *day, bool analysisShown);
    //! The events tree's node of channel \a code, or nullptr.
    static QTreeWidgetItem *treeNodeFor(QTreeWidget *tree, ChannelID code);
    static constexpr int kTreeChannelRole = Qt::UserRole + 2;   //!< a type node's channel

    virtual bool eventFilter(QObject *object, QEvent *event);

    void updateCube();

    void setGraphText();
    void setFlagText();
    DailySearchTab* dailySearchTab = nullptr;


    //! \a analysisAhi: OSCAR's analysis of that night, shown under the device's; < 0 for none.
    QString getAHI (Day * day, bool isBrick, double analysisAhi = -1);
    //! The night's AHI (RDI) as corrected by manual scoring and as the device counted it.
    static void ahiValues(Day *day, double *corrected, double *device);
    //! Fills the Manual analysis page for \a day (the hint without CPAP data or edits).
    void updateManualPage(Day *day);
    //! The sidebar block listing the night's manual scoring, empty without it.
    QString getManualScoring(Day *day);
    QString getSessionInformation(Day *);
    QString getMachineSettings(Day *);
    QString getStatisticsInfo(Day *);
    QString getCPAPInformation(Day *);
    QString getOximeterInformation(Day *);
    QString getEventBreakdown(Day *);
    QString getPieChart(float values, Day *);
    QString getIndices(Day *day, QHash<ChannelID, EventDataType> &values, double analysedHours = 0);
    QString getSleepTime(Day *);
    QString getLeftSidebar (bool honorPieChart);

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
    // Manual scoring (SleepLib/manual_scoring)
    QPushButton *scoringButton = nullptr;
    QPushButton *analysisButton = nullptr;   //!< the "OSCAR analysis" switch
    class MyTextBrowser *m_manualView = nullptr;   //!< the Manual analysis page
    class TabButtons *m_tabButtons = nullptr;      //!< the left panel's pages as buttons
    QScrollBar *m_nightScroll = nullptr;  //!< moves the shown window through the night
    qint64 m_nightFirst = 0, m_nightLast = 0;
    void updateNightScroll(qint64 from, qint64 to);
    ChannelID m_repeatType = 0;          //!< the scoring type repeated for new selections
    QLabel *m_repeatLabel = nullptr;
    class QCheckBox *m_noRepeat = nullptr;   //!< kept on: the menu asks for each selection
    class QFrame *m_scoringBanner = nullptr;   //!< the hint and the navigation through the events
    QComboBox *m_scoringType = nullptr;   //!< which events ◀ ▶ step through
    QComboBox *m_scoringWindow = nullptr; //!< how much of the night a step shows
    void stepScoring(bool forward);
    int m_stepIndex = -1;                 //!< the event the last step showed, while the view stays there
    qint64 m_stepMin = 0, m_stepMax = 0;
    void updateScoringTypes();
    QSharedPointer<ManualScoring::Result> m_scoringDrawn;   //!< what the graphs draw (gManualScoringLayer)
    void updateScoringLayer(Day *day);
    //! Applies a choice from a scoring menu to the day shown; the stretch is for "add"/"exclude".
    void applyScoring(const QVariantMap &choice, qint64 startMs, qint64 endMs);
    void scoringChanged();
    //! Where a dragged edge may go: the event's session, or the night's sessions for a stretch.
    QPair<qint64, qint64> scoringLimits(const ScoringResize::Target &t);
    //! The time range the graphs show now; (0, 0) when none shows one.
    QPair<qint64, qint64> shownRange() const;
    QPair<qint64, qint64> m_keepRange { 0, 0 };   //!< put back by the next reload of m_keepRangeDate
    QDate m_keepRangeDate;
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
    gFlagsGroup *analysisFlagsGroup = nullptr;
    gGraph *analysisFlags = nullptr;
    MyScrollBar *scrollbar;
    QHBoxLayout *layout;
    QLabel *emptyToggleArea;
    QIcon * icon_on;
    QIcon * icon_off;
    QIcon * icon_up_down;
    QIcon * icon_warning;

    SessionBar * sessionbar;
    MyLabel * dateDisplay;

    MyTextBrowser * webView;
    //! Remembers where the Details page is scrolled, for the reload after a session is switched.
    void keepSidebarScroll();
    bool m_scoringNasal = false;   //!< the last stretch was chosen on a screener's nasal flow
    bool m_scoringSpo2 = false;    //!< ... on SpO2
    bool m_scoringScreenerEvent = false;   //!< the event right-clicked last is a screener's
    //! Scrolls the sidebar to \a at, now or once the page is laid out that far.
    void restoreSidebarScroll(int at);
    //! Shows \a html in the sidebar where it was scrolled to (the same night drawn again).
    void setSidebarHtml(const QString &html);
    int m_keepSidebarScroll = -1;
    class QSpinBox *m_eventWindowBox = nullptr;   //!< the event window's minutes, to type in
    QDate m_keepSidebarDate;
    Day * lastcpapday;

    gLineChart *leakchart;

    static constexpr int eventTypeStart = QTreeWidgetItem::UserType+1;
    static constexpr int eventTypeEnd   = QTreeWidgetItem::UserType+2;

#ifndef REMOVE_FITNESS
    double user_weight_kg;
    double user_height_cm;
#endif
    constexpr static double zeroD = 0.0001 ;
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
        LSB_ANALYSIS ,
        LSB_END_SIZE };
    QBitArray leftSideBarEnable = QBitArray(LSB_END_SIZE,true);
    void htmlLsbSectionHeader (QString& html, const QString& name,LEFT_SIDEBAR checkBox, const QString &afterLink = QString()) ;
    void htmlLsbSectionHeaderInit (bool section=true) ;
    bool htmlLsbPrevSectionHeader = true;
};

#endif // DAILY_H
