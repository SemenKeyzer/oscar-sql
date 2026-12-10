/* OSCAR MainWindow Headers
 *
 * Copyright (c) 2019-2026 The OSCAR Team
 * Copyright (C) 2011-2018 Mark Watkins
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#ifndef BROKEN_OPENGL_BUILD
    #if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
        #include <QGLContext>
    #else
        // #include <QtOpenGLWidgets/QOpenGLWidget>
    #endif
#endif
extern bool openOk;

#include <QSystemTrayIcon>
#include <QTimer>

#include "daily.h"
#include "overview.h"
#include "welcome.h"
#ifndef helpless
#include "help.h"
#endif

#include "profileselector.h"
#include "preferencesdialog.h"

extern Profile *profile;
QString getCPAPPixmap(QString mach_class);

namespace Ui {
class MainWindow;
}


/*! \mainpage OSCAR

 \section intro_sec Introduction

 Open Source CPAP Analysis Reporter (OSCAR) is a program derived from the SleepyHead program written by Mark Watkins.

 SleepyHead was a Cross-Platform Open-Source software for reviewing data from %CPAP devices, which are used in the treatment of Sleep Disorders.

 SleepyHead was created by Mark Watkins, an Australian software developer.

 This document is an attempt to provide a little technical insight into OSCAR's program internals.

 \section project_info Further Information
 OSCAR is hosted on <a href="https://gitlab.com/pholy/OSCAR-code">Gitlab</a> with full source code available there.

 Help for users can be found in the <a href="http://www.apneaboard.com/wiki/index.php?title=OSCAR_Help">OSCAR Help Wiki</a>.

 Data structures are described in a <a href="http://www.apneaboard.com/wiki/index.php?title=OSCAR_Data_Information">OSCAR Data Information Wiki</a>.


 \section structure Program Structure
 OSCAR is written in C++ using Qt Toolkit library, and comprises of 3 main components
 \list
 \li The SleepLib Database, a specialized database for working with multiple sources of Sleep device data.
 \li A custom designed, high performance and interactive OpenGL Graphing Library.
 \li and the main Application user interface.
 \endlist

 This document is still a work in progress, right now all the classes and sections are jumbled together.

 */

// * \section install_sec Installation

extern QStatusBar *qstatusbar;



class Daily;
class QAbstractButton;
class Report;
class Overview;


namespace ImportHandover {
struct Request;
struct Reply;
}

/*! \class MainWindow
    \author Mark Watkins
    \brief The Main Application window for OSCAR
    */

class MainWindow : public QMainWindow
{
    Q_OBJECT

  public:
    explicit MainWindow(QWidget *parent = 0);
    ~MainWindow();

    //! \brief Setup the rest of the GUI stuff
    void SetupGUI(bool batchMode = false);

    //! \brief Batch / headless mode flag (suppresses interactive GUI popups and Startup auto-timer)
    bool isBatchMode() const { return m_batchMode; }
    void setBatchMode(bool b) { m_batchMode = b; }

    //! \brief Update the list of Favourites (Bookmarks) in the right sidebar.
    void updateFavourites();

    //! \brief Update statistics report
    void GenerateStatistics();

    //! \brief Create a new menu object in the main menubar.
    QMenu *CreateMenu(QString title);

    //! \brief Start the automatic update checker process
    void CheckForUpdates(bool showWhenCurrent);

    void EnableTabs(bool b);

    void CloseProfile();
    bool OpenProfile(QString name);

    /*! \fn Notify(QString s, QString title="OSCAR (version)", int ms=5000);
        \brief Pops up a message box near the system tray
        \param QString string
        \param title
        \param int ms

        Title is shown in bold
        string is the main message content to show
        ms = millisecond delay of how long to show popup

        Mac needs Growl notification system for this to work
        */
    void Notify(QString s, QString title = "", int ms = 5000);

//    /*! \fn gGraphView *snapshotGraph()
//        \brief Returns the current snapshotGraph object used by the report printing system */

    //! \brief Returns the Daily Tab object
    Daily *getDaily() { return daily; }

    //! \brief Opens Data > Time Corrections with \a mach selected (nullptr keeps the dialog's choice).
    void openTimeCorrections(Machine *mach);
    //! \brief Re-reads corrections in an open Time Corrections dialog that has no unsaved edit.
    void refreshTimeCorrectionsDialog();
    //! \brief True while the Time Corrections dialog is open with an unsaved change.
    bool timeCorrectionsDialogHasStagedChange() const;

    //! \brief Returns the Overview Tab object
    Overview *getOverview() { return overview; }

    void updateOverview();

    void JumpDaily();
    void JumpOverview();
    void JumpStatistics();
    //! \brief Shows the Insights tab; does nothing while it is disabled (no profile or no devices)
    void JumpInsights();
    void JumpImport();
    void JumpOxiWizard();

    void sendStatsUrl(QString msg) { on_recordsBox_anchorClicked(QUrl(msg)); }

    //! \brief Sets up recalculation of all event summaries and flags
    //! \brief Recalculate stored data after a preference change
    //! \param events    reindex every session (user flags, AHI graph, leaks, summaries)
    //! \param oximetry  recalculate the SpO2 drop and pulse change flags with the current settings
    void reprocessEvents(bool restart = false, bool events = true, bool oximetry = true);
    void recompressEvents();


    //! \brief Internal function to set Records Box html from statistics module
    void setRecBoxHTML(QString html);
    //! \brief Internal function to set Statistics page html from statistics module
    void setStatsHTML(QString html);

    //! \brief Import CPAP data from a detected card/path.
    //! \param import The import path and machine loader to use.
    //! \param message Status message to display during import.
    //! \param silent If true, suppresses progress dialogs, notifications, and interactive modals.
    //! \return Number of sessions imported on success, 0 if up to date, or -1 on error.
    int importCPAP(ImportPath import, const QString &message = QString(), bool silent = false);
    void finishCPAPImport();
    void updatePendingAnalysis();

    //! \brief Import CPAP data directly from a specified directory path.
    //! Automatically detects which CPAP loader handles the directory.
    //! \param path The directory path containing CPAP card data.
    //! \param silent If true, suppresses progress dialogs and interactive modals.
    //! \return true on success (sessions imported or already up to date), false on error or if no loader matched.
    bool importCPAPFromPath(const QString &path, bool silent = false);

    //! \brief Import data from a file or folder using a specified loader by name.
    //! Handles both CPAP loaders (by folder) and non-CPAP loaders (by file or folder).
    //! \param loaderName The name or alias of the loader (e.g. "Prisma", "Viatom", "Zeo").
    //! \param path File or folder path to import.
    //! \param silent If true, suppresses progress dialogs, notifications, and interactive modals.
    //! \return true if all files/sessions were imported successfully, false on error.
    bool importFromPath(const QString &loaderName, const QString &path, bool silent = false);

    //! \brief Import non-CPAP data files using a specific loader plugin.
    //! \param loader The machine loader plugin to use.
    //! \param files List of file paths to import.
    //! \param silent If true, suppresses progress dialogs, notifications, and interactive modals.
    //! \return true if all files were imported successfully, false if any file failed or was aborted.
    bool importNonCPAPFiles(MachineLoader &loader, const QStringList &files, bool silent = false);

    /*! \brief Run the imports another OSCAR process asked for ("OSCAR --import" started while
        this instance has the data folder open, see importhandover.h).

        The imports run like a batch import - nothing is asked, problems are logged - behind
        the usual progress dialog, and the views are refreshed afterwards. The tab, the day
        shown in Daily and the folder suggested for the next manual import stay as they are.
        \return The exit code and message for the requesting process. ExitBusy if this
        instance cannot import right now (no profile open, an import running, a dialog open). */
    ImportHandover::Reply importOnRequest(const ImportHandover::Request &request);

    void startImportDialog() { on_action_Import_Data_triggered(); }

    void log(QString text);

    bool importScanCancelled;
    void firstRunMessage();


  public slots:
    //! \brief Recalculate all event summaries and flags
    void doReprocessEvents();
    void doRecompressEvents();
    /*! \fn void RestartApplication(QString cmdline = QString());
        \brief Closes down OSCAR and restarts it
        */
    void RestartApplication(QString cmdline = QString());


    QString profilePath(QString folderProfileName );
    void saveProfilePath(QString folderProfileName , QString pathName);

    /// Returns the username highlighted in the profile selector screen, or empty if none.
    QString selectedProfileName() const;

    /// Rebuilds the profile selector list.
    void refreshProfileSelector();

    /*! \brief Shows a profile's new name after Profiles::Rename(): in the title bar when it
               is the open profile, and in the profile list, where its row stays selected. */
    void profileRenamed(Profile *profile);

  protected:
    void closeEvent(QCloseEvent *) override;
    void keyPressEvent(QKeyEvent *event) override;
    //! \brief Keeps the tooltip colors in place when the system theme changes
    void changeEvent(QEvent *event) override;
    void showEvent(QShowEvent *event) override;

  private slots:
    /*! \fn void on_action_Import_Data_triggered();
        \brief Provide the file dialog for selecting import location, and start the import process
        This is called when the Import button is clicked
        */
    void on_action_Import_Data_triggered();

    /*! \fn void on_action_Import_OSCAR_Data_triggered();
        \brief Opens the Import Profile dialog for importing from file-based OSCAR
        */
    void on_action_Import_OSCAR_Data_triggered();

    //! \brief Toggle Fullscreen (currently F11)
    void on_action_Fullscreen_triggered();

    //! \brief Display About Dialog
    void on_action_About_triggered();

#ifdef Q_OS_WIN
   //! \brief Called on Windows to see whether the current OpenGL driver will cause the application to crash
    void TestWindowsOpenGL();

    /*! \brief Switches to OpenGL and restarts if the Software engine could not draw the window.
     *
     * On some PCs (Intel HD/UHD 630 in GitLab #362) the Software engine cannot create the
     * context that draws the main window, which then stays white. Called from Startup()
     * once the window has been painted. Does not switch when OpenGL is already known to be
     * unusable here (GFXOpenGLUnusableSetting); it tells the user to update the graphics
     * driver instead.
     * \return true if OSCAR is restarting, so Startup() must stop.
     */
    bool fallBackIfSoftwareEngineCannotDraw();
#endif

    /*! \brief Restarts OSCAR with the given arguments added to the standard restart arguments.
     *
     * Saves the window geometry, closes the profile and marks a clean shutdown first.
     * Shows a message instead if the new process cannot be started.
     */
    void restartWithArguments(const QStringList &extraArgs);

    //! \brief Called after a timeout to initiate loading of all summary data for this profile
    void Startup();

    //! \brief Toggle the Debug pane on and off
    void on_actionDebug_toggled(bool arg1);

    //! \brief passes the ResetGraphLayout menu click to the Daily & Overview views
    void on_action_Reset_Graph_Layout_triggered();

    //! \brief passes the ResetGraphOrder menu click to the Daily & Overview views

    //! \brief passes the ResetGraphOrder menu click to the Daily & Overview views
    void on_action_Standard_Graph_Order_triggered();

    //! \brief passes the ResetGraphOrder menu click to the Daily & Overview views
    void on_action_Advanced_Graph_Order_triggered();

    //! \brief Opens the Preferences Dialog, and saving changes if OK is pressed
    void on_action_Preferences_triggered();

    //! \brief Opens the Time Corrections dialog for the current day
    void on_actionTime_Corrections_triggered();
    void on_actionDrift_Analysis_triggered();
    void on_actionPurgeAllTimeCorrections_triggered();

    //! \brief Creates the CheckUpdates object that actually does the real check for updates
    void on_action_Check_for_Updates_triggered();

    //! \brief Attempts to do a screenshot of the application window
    void on_action_Screenshot_triggered();

    //! \brief This is the actual screenshot code.. It's delayed with a QTimer to give the menu time to close.
    void DelayedScreenshot();

    //! \brief a slot that calls the real Oximetry tab selector
    void on_actionView_Oximetry_triggered();
    void on_actionImport_RS01_Data_triggered();
    void on_actionRecalculate_Analysis_triggered();

    //! \brief Passes the Daily, Overview & Oximetry object to Print Report, based on current tab
    void on_actionPrint_Report_triggered();

    //! \brief File -> Combined PDF Report: opens the window that writes Statistics, Overview and Daily as one PDF
    void on_actionPdf_Report_triggered();

    //! \brief Opens the Profile Editor
    void on_action_Edit_Profile_triggered();

    //! \brief Selects the next view tab
    void on_action_CycleTabs_triggered();

    //! \brief Opens the online How-To Guide (Apnea Board wiki) in the default browser.
    void on_actionOnline_Users_Guide_triggered();

    //! \brief Opens the OSCAR 2 Reference Guide (sleepfiles.com) in the default browser.
    void on_actionOSCAR2_Reference_Manual_triggered();

    //! \brief Opens the Frequently Asked Questions at the wiki in the welcome browser.
    void on_action_Frequently_Asked_Questions_triggered();

    /*! \fn void on_action_Rebuild_Oximetry_Index_triggered();
        \brief This function scans over all oximetry data and reindexes and tries to fix any inconsistencies.
        */
    void on_action_Rebuild_Oximetry_Index_triggered();

    //! \brief Destroy the CPAP data for the currently selected day, so it can be freshly imported again
    void on_actionPurge_Current_Day_triggered();
    void on_actionPurgeCurrentDayOximetry_triggered();
    void on_actionPurgeCurrentDaySleepStage_triggered();
    void on_actionPurgeCurrentDayPosition_triggered();
    void on_actionPurgeCurrentDayAllExceptNotes_triggered();
    void on_actionPurgeCurrentDayAll_triggered();

    //! \brief Open the Purge Range of Days dialog and purge data for a date range.
    void on_actionPurgeRangeOfDays_triggered();

    void on_action_Sidebar_Toggle_toggled(bool arg1);
    void on_sidebarTabs_currentChanged(int index);

    //! \brief View > View Daily (F5): brings the Daily page to the front
    void on_actionView_Daily_triggered();
    //! \brief View > View Overview (F6): brings the Overview page to the front
    void on_actionView_Overview_triggered();
    //! \brief View > View Statistics (F4): brings the Statistics page to the front
    void on_actionView_Statistics_triggered();
    //! \brief View > View Insights (no shortcut): brings the Insights page to the front
    void on_actionView_Insights_triggered();



    void on_tabWidget_currentChanged(int index);

    void on_filterBookmarks_editingFinished();

    void on_filterBookmarksButton_clicked();

    void on_actionImport_ZEO_Data_triggered();

    void on_actionImport_Dreem_Data_triggered();

    void on_actionImport_AppleHealth_Data_triggered();

    void on_actionImport_RemStar_MSeries_Data_triggered();

    void on_actionSleep_Disorder_Terms_Glossary_triggered();


    void aboutBoxLinkClicked(const QUrl &url);

    void on_actionChange_Language_triggered();

    void on_actionDatabaseNew_triggered();
    void on_actionDatabaseOpen_triggered();
    void on_actionDatabaseDelete_triggered();

    //! \brief Rebuild the File > Database > Recent submenu from QSettings.
    void populateRecentDatabasesMenu();

    //! \brief Show or hide the Database submenu based on the current preference.
    void updateDatabaseMenuVisibility();

    void on_actionImport_Somnopose_Data_triggered();

    //! Opens the Oximetry Wizard on its import choices, with Viatom/Wellue selected.
    void on_actionImport_Viatom_Data_triggered();

    void on_reportModeMonthly_clicked();

    void on_reportModeStandard_clicked();

    void on_reportMode90Day_clicked();

    void init_reportModeUi();
    void reset_reportModeUi();

    void on_actionRebuildCPAP(QAction *action);

    void on_actionPurgeMachine(QAction *action);
    void setupQuickAccess();

    void on_reportModeRange_clicked();

    void on_statEndDate_dateChanged(const QDate &date);

    void on_statStartDate_dateChanged(const QDate &date);

    void on_actionPurgeCurrentDaysOximetry_triggered();

    void logMessage(QString msg);

    void on_actionLine_Cursor_toggled(bool arg1);

    void on_actionLeft_Daily_Sidebar_toggled(bool arg1);

    void on_actionDaily_Calendar_toggled(bool arg1);

    void on_actionPie_Chart_toggled(bool arg1);

    void on_actionExport_Journal_triggered();

    void on_actionImport_Journal_triggered();

    /*! \brief Open the Journal Notes export dialog. */
    void on_actionExport_Journal_Notes_triggered();

    /*! \brief Open the Backup Profile dialog. */
    void on_actionBackup_Profile_triggered();

    /*! \brief Open the Restore Profile dialog. */
    void on_actionRestore_Profile_triggered();

    /*! \brief Open the Share Profile dialog. */
    void on_actionShare_Profile_triggered();

    void on_actionShow_Performance_Counters_toggled(bool arg1);

    void on_actionExport_CSV_triggered();

    /*! \brief Open the Version 1 (1.7.x-style) CSV export dialog. */
    void on_actionExport_V1_CSV_triggered();

    //! \brief Opens the Report Manager dialog for managing CSV export reports
    void on_actionManage_Reports_triggered();

    void on_actionExport_Review_triggered();

    void on_mainsplitter_splitterMoved(int pos, int index);

    void on_actionCheck_Database_Integrity_triggered();
    void on_actionCompress_Database_triggered();

    void on_actionCreate_Card_zip_triggered();

    void on_actionCreate_Log_zip_triggered();

    void on_actionCreate_OSCAR_Data_zip_triggered();

    void on_actionReport_a_Bug_triggered();

    void on_actionSystem_Information_triggered();

    void on_bookmarkView_anchorClicked(const QUrl &arg1);

    void on_recordsBox_anchorClicked(const QUrl &linkurl);

    void on_statisticsView_anchorClicked(const QUrl &url);

    void on_actionShowPersonalData_toggled(bool visible);

public slots:
    void reloadProfile();

private:
    /*! \brief Shows the Statistics page in the current light or dark palette.
        Does nothing if the palette is unchanged since the last call. */
    void applyStatisticsTheme();
    QString m_statsHtml;            //!< Statistics report as built, in the printed colours
    QString m_statsThemeKey;        //!< Palette colours applyStatisticsTheme() last used

    /*! \brief Styles the right sidebar (Bookmarks and Records) for the current light or dark
        palette and the Classic or Modern pages. Does nothing if neither has changed since the
        last call. */
    void applySidebarTheme();
    //! \brief Shows the Bookmarks and Records text in the current colours, keeping the scroll positions
    void showSidebarHtml();
    QString m_recordsBody;          //!< Records panel content as built, without colours
    QString m_bookmarksBody;        //!< Bookmarks panel content as built, without colours
    QString m_sidebarThemeKey;      //!< Palette colours and page look applySidebarTheme() last used

    /*! \brief Draws the main tabs as buttons with the Modern pages, or as the platform's tabs
        with the Classic pages, in the current colours. Does nothing if neither the palette
        nor the page look has changed since the last call. */
    void applyTabBarTheme();
    QString m_tabBarThemeKey;       //!< Palette colours and page look applyTabBarTheme() last used

    /*! \brief Adds the Classic/Modern button and the moon/sun button at the right end of the main
        tabs (moon/sun on Qt 6.8+ only; older Qt can't switch the colour scheme while OSCAR runs) */
    void setupColorSchemeButton();
    //! \brief Shows a moon in light mode and a sun in dark mode, with a matching tooltip
    void updateColorSchemeButton();
    //! \brief Switches between light and dark, and saves the choice
    void toggleColorScheme();
    QAbstractButton *m_colorSchemeButton = nullptr;     //!< Moon/sun button; null on older Qt
    //! \brief Shows the look the button switches to (Classic or Modern pages), with a matching tooltip
    void updatePageLookButton();
    //! \brief Switches between the Classic (2.1) and Modern (redesigned) pages, and saves the choice
    void togglePageLook();
    QAbstractButton *m_pageLookButton = nullptr;        //!< Classic/Modern button, left of the moon/sun

    //! \brief The application palette's main colours as one string, to tell when they change
    static QString paletteKey();
    /*! \brief After a switch between light and dark, rebuilds what takes its colours when it is
        built: the redesigned Welcome page, and Daily's left panel. Does nothing if the palette
        is unchanged since the last call. */
    void applyPageThemes();
    QString m_pageThemeKey;         //!< Palette colours the pages were last built in

    QString getMainWindowTitle();
    void importCPAPBackups();

    //! \brief Save state, set the active DB path in QSettings, and restart OSCAR.
    void switchToDatabase(const QString& path);
    QList<ImportPath> detectCPAPCards();
    QList<ImportPath> selectCPAPDataCards(const QString & prompt, bool alwaysPrompt = false);
    void importCPAPDataCards(const QList<ImportPath> & datacards);
    void addMachineToMenu(Machine* mach, QMenu* menu);
    void purgeDay(MachineType type);
    //! \brief Runs the Oximetry Wizard; viatom opens it on the import choices for Viatom/Wellue.
    void runOximetryWizard(bool viatom);
    //! \brief Import non-CPAP files. Returns false if the import failed, was aborted or cancelled.
    bool importNonCPAP(MachineLoader &loader, const QString &folderPrefKey = STR_PREF_LastOximetryPath);

    /*! \brief Destroy sessions for \a date matching \a type. Returns true if any data
     *         was purged. Does not update the UI; caller handles reload.
     *         Special handling: MT_JOURNAL == all data; MT_UNKNOWN == all except journal. */
    bool purgeDayData(QDate date, MachineType type);

    //! \brief Ensure database has no uncommitted transactions (profile switching safety)
    void ensureCleanDatabaseState();

    void FreeSessions();

    //! \brief Creates the Welcome page chosen in Preferences (original or redesigned)
    WelcomePageBase *createWelcomePage();

    //! \brief Replaces the Welcome tab's page after the Preferences choice changes
    void rebuildWelcomePage();

    /*! \brief Shows or hides the Insights tab and View menu entry
     *
     *  Follows AppWideSetting::showInsights(). While Insights is shown, its tab is visible and
     *  enabled exactly when the Statistics tab is: hidden until a profile is open, disabled
     *  while the profile has no devices. Call after changing the Statistics tab's state.
     */
    void updateInsightsAccess();

    /*! \brief Replaces the Daily and Overview tabs with new ones, after the Classic/Modern
     *         setting changes
     *
     *  Both pages read the setting when they are built, and Overview shares Daily's graph
     *  view, so the two are rebuilt together. The day shown, the journal notes (saved first)
     *  and the current tab are kept.
     */
    void rebuildDailyPage();

    Ui::MainWindow *ui;
    Daily *daily;
    Overview *overview;
    ProfileSelector *profileSelector;
    WelcomePageBase * welcome;
    class InsightsPage *insights = nullptr;
#ifndef helpless
    Help * help;
#endif
    bool first_load;
    PreferencesDialog *prefdialog;
    class DeviceTimeCorrectionDialog *m_correctionDialog = nullptr;
    class DriftAnalysisDialog *m_driftDialog = nullptr;
    QTime logtime;
    QSystemTrayIcon *systray;
    QMenu *systraymenu;
//    gGraphView *SnapshotGraph;
    QString bookmarkFilter;
    bool m_restartRequired;
    bool m_reprocessEvents = true;
    bool m_reprocessOximetry = true;
    bool m_clinicalMode = false;
    bool m_geometryCorrected = false;
    bool m_batchMode = false;
    int m_importsRunning = 0;   //!< imports in progress (they process events, so more can be asked for)
    bool m_tallScreenshot = false;  //!< The screenshot being taken is the full-height one of the Daily page

    /*! \brief Grabs the window's client area as displayed, for a screenshot

        The graph views are drawn without OpenGL (see the comments in the function, #237).
        \return The client area, carrying the display's device pixel ratio */
    QPixmap grabClientArea();

    /*! \brief Grabs the client area with the Daily page at full height, for a screenshot

        Used when Daily::tallCaptureAvailable(). The right sidebar is closed for the grab and
        put back before this returns. The tall page (Daily::grabTall()) is joined to an
        ordinary grab of the window: the grab is lengthened at the page's bottom edge
        (TallCapture::insertRows()) and the page is painted over its place in it, so the menu
        bar and page tabs stay above it and anything under the page moves down. The whole
        capture is one pass that never runs the event loop, so nothing of it reaches the screen.
        \return The lengthened client area, carrying the display's device pixel ratio */
    QPixmap grabClientAreaTall();

    void PopulatePurgeMenu();

    /*! \brief Returns the window to its no-profile state, as at startup before a profile opens.
        Empties what belonged to the closed profile and would act on it if clicked: the
        Rebuild and Purge device menus, the Statistics page (its tab is hidden) and the
        Records and Bookmarks panels. Also clears the "Open" mark in the profile list.
        Called by CloseProfile() and when OpenProfile() gives up part-way. */
    void resetNoProfileUi();

    //! \brief Rebuild a CPAP device's data from OSCAR's backup, asking first
    //! \return true if it was rebuilt
    bool rebuildCPAPMachine(Machine *mach);

    //! \brief Offer to rebuild the ResMed devices whose oximetry was imported before missing
    //!        readings were kept as gaps (asked about until rebuilt or declined for good)
    void checkResMedOximetryRebuild();

    //! \brief Destroy ALL the CPAP data for the selected device
    void purgeMachine(Machine *);

    int warnidx;
    QStringList warnmsg;
    QTimer wtimer;
};

class ImportDialogScan:public QDialog
{
    Q_OBJECT
public:
    ImportDialogScan(QWidget * parent) :QDialog(parent, Qt::SplashScreen)
    {
    }
    virtual ~ImportDialogScan()
    {
    }
public slots:
    virtual void cancelbutton();
};


#endif // MAINWINDOW_H
