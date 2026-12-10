/* SleepLib AppSettings Header
 *
 * This file for all settings related stuff to clean up Preferences & Profiles.
 *
 * Copyright (c) 2019-2026 The OSCAR Team
 * Copyright (c) 2011-2018 Mark Watkins 
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the sourcecode. */

#ifndef APPSETTINGS_H
#define APPSETTINGS_H

#include <QDateTime>
#include <QSettings>
#include "preferences.h"
#include "common.h"


class Preferences;

#define REMOVE_FITNESS_OFF
/* valid values are REMOVE_FITNESS or REMOVE_FITNESS_OFF */

#ifndef REMOVE_FITNESS
enum OverviewLinechartModes { OLC_Bartop, OLC_Lines };
#endif

#define REMSTAR_M_SUPPORTdisabled
#if defined(STEADY_BREATHING)
enum SteadyBreathingState { SB_OFF, SB_INACTIVE ,SB_ACTIVE};
#endif

// ApplicationWideSettings Strings
const QString STR_CS_UserEventPieChart = "UserEventPieChart";
const QString STR_IS_Multithreading = "EnableMultithreading";
const QString STR_AS_GraphHeight = "GraphHeight";            // Obsolete, split into the two below
const QString STR_AS_DailyGraphHeight = "DailyGraphHeight";
const QString STR_AS_OverviewGraphHeight = "OverviewGraphHeight";
//! \brief Default normal (unscaled) height of a graph, in pixels, on the Daily and Overview pages
const int DefaultGraphHeight = 150;
const QString STR_AS_DailyPanelWidth = "DailyPanelWidth";
const QString STR_AS_RightPanelWidth = "RightPanelWidth";
const QString STR_AS_AntiAliasing = "UseAntiAliasing";
const QString STR_AS_GraphSnapshots = "EnableGraphSnapshots";  // Obsolete, replaced by ShowPieChart
const QString STR_AS_ShowPieChart = "EnablePieChart";
const QString STR_AS_Animations = "AnimationsAndTransitions";
const QString STR_AS_SquareWave = "SquareWavePlots";
const QString STR_AS_OverlayType = "OverlayType";
const QString STR_AS_setAlternatingColorsCombo = "AlternatingColorsCombo";
#ifndef REMOVE_FITNESS
const QString STR_AS_OverviewLinechartMode = "OverviewLinechartMode";
#endif
const QString STR_AS_UsePixmapCaching = "UsePixmapCaching";
const QString STR_AS_AllowYAxisScaling = "AllowYAxisScaling";
const QString STR_AS_IncludeSerial = "IncludeSerial";
const QString STR_AS_CombineSimilarMachines = "CombineSimilarMachines";
const QString STR_AS_MonochromePrinting = "PrintBW";
const QString STR_AS_PdfPageSize = "PdfPageSize";
//const QString STR_AS_EventFlagSessionBar = "EventFlagSessionBar";
const QString STR_AS_DisableDailyGraphTitles = "DisableDailyGraphTitles";
#if defined(STEADY_BREATHING)
// Steady Breathing settings are now per profile (CPAPSettings). These app-wide keys are
// only read once, to copy their old values into each profile.
const QString STR_AS_SteadyBreathing = "SteadyBreathing";
#if defined(STEADY_BREATHING_ENHANCED_TESTING)
const QString STR_AS_SteadyBreathingThreshold = "SteadyBreathingThreshold";
const QString STR_AS_SteadyBreathingDuration = "SteadyBreathingDuration";
#endif
#endif
const QString STR_AS_GraphTooltips = "GraphTooltips";
const QString STR_AS_UseFusionTheme = "UseFusionTheme";
const QString STR_AS_UseNewWelcome = "UseNewWelcome";
const QString STR_AS_WelcomeCardColour = "WelcomeCardColour";
const QString STR_AS_ShowInsights = "ShowInsights";
const QString STR_AS_ColorScheme = "ColorScheme";
const QString STR_AS_UseSystemTooltipColors = "UseSystemTooltipColors";
const QString STR_AS_LineThickness = "LineThickness";
const QString STR_AS_GridLineOpacity = "GridLineOpacity";
const QString STR_AS_LineCursorMode = "LineCursorMode";
const QString STR_AS_ShowSettingsChanges = "ShowSettingsChanges";
const QString STR_AS_CalendarVisible = "CalendarVisible";
const QString STR_AS_RightSidebarVisible = "RightSidebarVisible";
const QString STR_AS_RightSidebarPanel = "RightSidebarPanel";
const QString STR_AS_LeftSideBarEnable = "LeftSideBarEnable";
const QString STR_AS_DailyCardsOpen = "DailyCardsOpen";
//! Modern Daily: the cards open by default: AHI, Device, Events and Statistics (bits 5, 0, 6, 7 of
//! DailyCard in dailydetails.h)
constexpr int DefaultDailyCardsOpen = (1 << 0) | (1 << 5) | (1 << 6) | (1 << 7);
const QString STR_US_TooltipTimeout = "TooltipTimeout";
const QString STR_US_ScrollDampening = "ScrollDampening";
const QString STR_US_ShowDebug = "ShowDebug";
const QString STR_US_ShowPerformance = "ShowPerformance";
const QString STR_US_ShowSerialNumbers = "ShowSerialNumbers";
const QString STR_US_OpenTabAtStart = "OpenTabAtStart";
const QString STR_US_OpenTabAfterImport = "OpenTabAfterImport";
const QString STR_US_AutoLaunchImport = "AutoLaunchImport";
const QString STR_US_RemoveCardReminder = "RemoveCardReminder";
const QString STR_US_HasSDCardImport = "HasSDCardImport";
const QString STR_US_NotifyMessagBoxOption = "NotifyMessagBoxOption";
const QString STR_US_DontAskWhenSavingScreenshots = "DontAskWhenSavingScreenshots";
const QString STR_US_ScreenshotSaveMode = "ScreenshotSaveMode";
const QString STR_US_ScreenshotFolder = "ScreenshotFolder";
const QString STR_US_ScreenshotToClipboard = "ScreenshotToClipboard";

//! \brief Where a screenshot goes. The values are stored in the preferences, so they must not change.
enum ScreenshotSaveMode {
    SSM_ClipboardOnly = 0,  //!< Copied to the clipboard, no file written
    SSM_Ask = 1,            //!< A save dialog is shown each time
    SSM_DataFolder = 2,     //!< Saved in the Screenshots folder of the OSCAR Data folder
    SSM_CustomFolder = 3    //!< Saved in the folder the user picked (screenshotFolder())
};
const QString STR_US_ShowPersonalData = "ShowPersonalData";
const QString STR_AS_PressureUnit = "PressureUnit";
const QString STR_AS_QuickAccess = "QuickAccess";
const QString STR_AS_HoverHelp = "HoverHelp";
const QString STR_IS_CacheSessions = "MemoryHog";

const QString STR_GEN_AutoOpenLastUsed = "AutoOpenLastUsed";
const QString STR_GEN_Language = "Language";
const QString STR_PREF_VersionString = "VersionString";
const QString STR_GEN_ShowAboutDialog = "ShowAboutDialog";
// Update-check key names are defined even with NO_CHECKUPDATES: ProfileImporter uses
// them to skip these keys when migrating a 1.x Preferences.xml.
const QString STR_GEN_UpdatesLastChecked = "UpdatesLastChecked";
const QString STR_GEN_UpdatesAutoCheck = "Updates_AutoCheck";
const QString STR_GEN_UpdateCheckFrequency = "Updates_CheckFrequency";
const QString STR_PREF_AllowEarlyUpdates = "AllowEarlyUpdates";
const QString STR_GEN_SkippedReleaseVersion = "SkippedReleaseVersion";
const QString STR_GEN_SkippedTestVersion = "SkippedTestVersion";

//! \brief How the redesigned Welcome page colours its metric cards
enum WelcomeCardColour {
    WCC_Plain = 0,      //!< No card tint
    WCC_ByGroup = 1,    //!< Tint shows the kind of number (breathing, mask, usage)
    WCC_ByStatus = 2    //!< Green or red when the night is better or worse than both averages
};

//! \brief Light or dark colours for the whole application. The values match Qt::ColorScheme.
enum ColorSchemeChoice {
    CSC_System = 0,     //!< Follow the operating system's light or dark setting
    CSC_Light = 1,      //!< Always light
    CSC_Dark = 2        //!< Always dark
};


class AppWideSetting: public PrefSettings
{
public:
    bool showDesatFill() const { return getPref(QStringLiteral("ShowDesatFill")).toBool(); }
    void setShowDesatFill(bool show) { setPref(QStringLiteral("ShowDesatFill"), show); }
    double nasalFlowFilterHz() const { return getPref(QStringLiteral("NasalFlowFilterHz")).toDouble(); }
    void setNasalFlowFilterHz(double hz) { setPref(QStringLiteral("NasalFlowFilterHz"), hz); }

  AppWideSetting(Preferences *pref);

  bool m_usePixmapCaching, m_antiAliasing, m_squareWavePlots,m_graphTooltips, m_lineCursorMode, m_animations, m_useFusionTheme, m_useSystemTooltipColors;
  bool m_showPerformance, m_showDebug;
  bool m_showSettingsChanges;
  int m_tooltipTimeout, m_dailyGraphHeight, m_overviewGraphHeight, m_scrollDampening;
  int m_alternatingColorsCombo;
  bool m_multithreading, m_cacheSessions;
  float m_lineThickness;
  int m_gridLineOpacity;

  OverlayDisplayType m_odt;
#ifndef REMOVE_FITNESS
  OverviewLinechartModes m_olm;
#endif
  QString m_profileName, m_language;

  QString versionString() const { return getPref(STR_PREF_VersionString).toString(); }
#ifndef NO_CHECKUPDATES
  bool updatesAutoCheck() const { return getPref(STR_GEN_UpdatesAutoCheck).toBool(); }
  bool allowEarlyUpdates() const { return getPref(STR_PREF_AllowEarlyUpdates).toBool(); }
  QDateTime updatesLastChecked() const { return getPref(STR_GEN_UpdatesLastChecked).toDateTime(); }
  int updateCheckFrequency() const { return getPref(STR_GEN_UpdateCheckFrequency).toInt(); }
#endif
  int showAboutDialog() const { return getPref(STR_GEN_ShowAboutDialog).toInt(); }
  void setShowAboutDialog(int tab) {setPref(STR_GEN_ShowAboutDialog, tab); }

  inline const QString & profileName() const { return m_profileName; }
  bool autoLaunchImport() const { return getPref(STR_US_AutoLaunchImport).toBool(); }
  bool cacheSessions() const { return m_cacheSessions; }
  inline bool multithreading() const { return m_multithreading; }
  bool showDebug() const { return m_showDebug; }
  bool showPerformance() const { return m_showPerformance; }
  //! \brief Whether to show the calendar
  bool calendarVisible() const { return getPref(STR_AS_CalendarVisible).toBool(); }
  inline int scrollDampening() const { return m_scrollDampening; }
  inline int tooltipTimeout() const { return m_tooltipTimeout; }
  //! \brief Returns the normal (unscaled) height of a Daily page graph
  inline int dailyGraphHeight() const { return m_dailyGraphHeight; }
  //! \brief Returns the normal (unscaled) height of an Overview page graph
  inline int overviewGraphHeight() const { return m_overviewGraphHeight; }
  //! \brief Returns the normal (unscaled) height of a graph
  int dailyPanelWidth() const { return getPref(STR_AS_DailyPanelWidth).toInt(); }
  //! \brief Returns the normal (unscaled) height of a graph
  int rightPanelWidth() const { return getPref(STR_AS_RightPanelWidth).toInt(); }
  //! \brief Returns true if AntiAliasing (the graphical smoothing method) is enabled
  inline bool antiAliasing() const { return m_antiAliasing; }
  //! \brief Returns true if renderPixmap function is in use, which takes snapshots of graphs
  bool showPieChart() const { return getPref(STR_AS_ShowPieChart).toBool(); }
  //! \brief Returns true if Graphical animations & Transitions will be drawn
  bool animations() const { return m_animations; }
  //! \brief Returns true if PixmapCaching acceleration will be used
  inline bool usePixmapCaching() const { return /*m_usePixmapCaching*/false; } //disables use pixmap caching without modifing any code.
  //! \brief Returns true if Square Wave plots are preferred (where possible)
  inline bool squareWavePlots() const { return m_squareWavePlots; }
  //! \brief Whether to allow double clicking on Y-Axis labels to change vertical scaling mode
  bool allowYAxisScaling() const { return getPref(STR_AS_AllowYAxisScaling).toBool(); }
  //! \brief Whether to include serial number in device settings changes report
  bool includeSerial() const { return getPref(STR_AS_IncludeSerial).toBool(); }
  //! \brief Whether to merge machines of the same brand in the device settings changes report
  bool combineSimilarMachines() const { return getPref(STR_AS_CombineSimilarMachines).toBool(); }
  //! \brief Whether to print reports in black and white, which can be more legible on non-color printers
  bool monochromePrinting() const { return getPref(STR_AS_MonochromePrinting).toBool(); }
  //! Page size of the PDF files OSCAR writes itself, a PdfPaper::Size (pdfpaper.h)
  int pdfPageSize() const { return getPref(STR_AS_PdfPageSize).toInt(); }
  bool disableDailyGraphTitles() const { return getPref(STR_AS_DisableDailyGraphTitles).toBool(); }
  //! \Allow disabling of sessions
  //! \brief Whether to show graph tooltips
  inline bool graphTooltips() const { return m_graphTooltips; }
  //! \brief Whether to use the Fusion theme instead of the platform-native theme
  inline bool useFusionTheme() const { return m_useFusionTheme; }
  //! \brief Whether to show the redesigned pages (Welcome, Overview) instead of the original ones.
  //!        Stored under the Welcome page's original key so that earlier choices carry over.
  bool useNewPages() const { return getPref(STR_AS_UseNewWelcome).toBool(); }
  //! \brief How the redesigned Welcome page colours its metric cards
  WelcomeCardColour welcomeCardColour() const {
      return WelcomeCardColour(getPref(STR_AS_WelcomeCardColour).toInt());
  }
  //! \brief Whether the Insights page can be reached: its tab, Welcome tile and View menu entry.
  //!        The page calculates nothing until it is shown, so hiding these turns Insights off.
  bool showInsights() const { return getPref(STR_AS_ShowInsights).toBool(); }
  //! \brief Whether the application is light, dark, or follows the operating system
  ColorSchemeChoice colorScheme() const {
      return ColorSchemeChoice(getPref(STR_AS_ColorScheme).toInt());
  }
  //! \brief Whether tooltips use the system's colors instead of OSCAR's black on yellow
  inline bool useSystemTooltipColors() const { return m_useSystemTooltipColors; }
  inline int  alternatingColorsCombo() { return m_alternatingColorsCombo;}
  //! \brief Pen width of line plots
  inline float lineThickness() const { return m_lineThickness; }
  //! \brief Opacity (0-255) of horizontal graph grid lines
  inline int gridLineOpacity() const { return m_gridLineOpacity; }
  //! \brief Whether to show line cursor
  inline bool lineCursorMode() const { return m_lineCursorMode; }
  //! \brief Whether the Overview graphs mark each change of device settings with a dashed line
  inline bool showSettingsChanges() const { return m_showSettingsChanges; }
  //! \brief Whether to show the right sidebar
  bool rightSidebarVisible() const { return getPref(STR_AS_RightSidebarVisible).toBool(); }
  //! \brief Index of the last-selected right sidebar panel (1=Bookmarks, 2=Records; 0 was the
  //!        Navigation panel, since removed)
  int rightSidebarPanel() const { return getPref(STR_AS_RightSidebarPanel).toInt(); }
  //! \brief Bitmask of enabled Daily left-sidebar sections (bit N = section enum value N).
  int leftSideBarEnable() const { return getPref(STR_AS_LeftSideBarEnable).toInt(); }
  //! \brief Save the enabled/disabled state of Daily left-sidebar sections.
  void setLeftSideBarEnable(int bits) { setPref(STR_AS_LeftSideBarEnable, bits); }
  //! \brief Modern Daily: which collapsible cards are open (bit N = DailyCard N); default
  //!        DefaultDailyCardsOpen. Separate from leftSideBarEnable(), which the Classic page uses.
  int dailyCardsOpen() const { return getPref(STR_AS_DailyCardsOpen).toInt(); }
  //! \brief Stores which Modern Daily cards are open
  void setDailyCardsOpen(int bits) { setPref(STR_AS_DailyCardsOpen, bits); }
  //! \brief Returns the type of overlay flags (which are displayed over the Flow Waveform)
  inline OverlayDisplayType overlayType() const { return m_odt; }
#ifndef REMOVE_FITNESS
  //! \brief Returns the display type of Overview pages linechart
  inline OverviewLinechartModes overviewLinechartMode() const { return m_olm; }
#endif
  bool userEventPieChart() const { return getPref(STR_CS_UserEventPieChart).toBool(); }
  bool showSerialNumbers() const { return getPref(STR_US_ShowSerialNumbers).toBool(); }
  int openTabAtStart() const { return getPref(STR_US_OpenTabAtStart).toInt(); }
  int openTabAfterImport() const { return getPref(STR_US_OpenTabAfterImport).toInt(); }
  bool removeCardReminder() const { return getPref(STR_US_RemoveCardReminder).toBool(); }
  //! \brief Returns true if any profile has ever imported from a physical SD card (removable drive).
  bool hasSDCardImport() const { return getPref(STR_US_HasSDCardImport).toBool(); }
  bool notifyMessagBoxOption() const { return getPref(STR_US_NotifyMessagBoxOption).toBool(); }
  bool dontAskWhenSavingScreenshots() const { return getPref(STR_US_DontAskWhenSavingScreenshots).toBool(); }
  //! \brief Where screenshots go, see ScreenshotSaveMode
  ScreenshotSaveMode screenshotSaveMode() const {
      int mode = getPref(STR_US_ScreenshotSaveMode).toInt();
      return (mode < SSM_ClipboardOnly || mode > SSM_CustomFolder) ? SSM_Ask : ScreenshotSaveMode(mode);
  }
  //! \brief The folder screenshots are saved in when the mode is SSM_CustomFolder
  QString screenshotFolder() const { return getPref(STR_US_ScreenshotFolder).toString(); }
  //! \brief Whether a saved screenshot is copied to the clipboard as well
  bool screenshotToClipboard() const { return getPref(STR_US_ScreenshotToClipboard).toBool(); }
  bool autoOpenLastUsed() const { return getPref(STR_GEN_AutoOpenLastUsed).toBool(); }
  //! \brief Whether to show the Database submenu. Stored in QSettings so it survives DB switches.
  bool showDatabaseMenu() const { QSettings s; return s.value("ShowDatabaseMenu", false).toBool(); }
  inline const QString & language() const { return m_language; }
  QString quickAccessCommands() const { return getPref(STR_AS_QuickAccess).toString(); }
  void setQuickAccessCommands(const QString &ids) { setPref(STR_AS_QuickAccess, ids); }
  bool hoverHelp() const { return getPref(STR_AS_HoverHelp).toBool(); }
  void setHoverHelp(bool enabled) { setPref(STR_AS_HoverHelp, enabled); }
  bool showPersonalData() const { return getPref(STR_US_ShowPersonalData).toBool(); }
  PressureUnit pressureUnit() const { return (PressureUnit)getPref(STR_AS_PressureUnit).toInt(); }

  void setProfileName(QString name) { setPref(STR_GEN_Profile, m_profileName=name); }
  void setAutoLaunchImport(bool b) { setPref(STR_US_AutoLaunchImport, b); }
  void setCacheSessions(bool c) { setPref(STR_IS_CacheSessions, m_cacheSessions=c); }
// force multithreading to false until proven OK
  void setMultithreading(bool b) { Q_UNUSED(b) setPref(STR_IS_Multithreading, m_multithreading = false); }
  void setShowDebug(bool b) { setPref(STR_US_ShowDebug, m_showDebug=b); }
  void setShowPerformance(bool b) { setPref(STR_US_ShowPerformance, m_showPerformance=b); }
  //! \brief Sets whether to display the (Daily View) Calendar
  void setCalendarVisible(bool b) { setPref(STR_AS_CalendarVisible, b); }
  void setScrollDampening(int i) { setPref(STR_US_ScrollDampening, m_scrollDampening=i); }
  void setTooltipTimeout(int i) { setPref(STR_US_TooltipTimeout, m_tooltipTimeout=i); }
  //! \brief Set the normal (unscaled) height of a Daily page graph.
  void setDailyGraphHeight(int height) { setPref(STR_AS_DailyGraphHeight, m_dailyGraphHeight=height); }
  //! \brief Set the normal (unscaled) height of an Overview page graph.
  void setOverviewGraphHeight(int height) { setPref(STR_AS_OverviewGraphHeight, m_overviewGraphHeight=height); }
  //! \brief Set the normal (unscaled) height of a graph.
  void setDailyPanelWidth(int width) { setPref(STR_AS_DailyPanelWidth, width); }
  //! \brief Set the normal (unscaled) height of a graph.
  void setRightPanelWidth(int width) { setPref(STR_AS_RightPanelWidth, width); }
  //! \brief Set to true to turn on AntiAliasing (the graphical smoothing method)
  void setAntiAliasing(bool aa) { setPref(STR_AS_AntiAliasing, m_antiAliasing=aa); }
  //! \brief Set to true if renderPixmap functions are in use, which takes snapshots of graphs.
  void setShowPieChart(bool gs) { setPref(STR_AS_ShowPieChart, gs); }
  //! \brief Set to true if Graphical animations & Transitions will be drawn
  void setAnimations(bool anim) { setPref(STR_AS_Animations, m_animations=anim); }
  //! \brief Set to true to use Pixmap Caching of Text and other graphics caching speedup techniques
  void setUsePixmapCaching(bool b) { setPref(STR_AS_UsePixmapCaching, m_usePixmapCaching=b); }
  //! \brief Set whether or not to useSquare Wave plots (where possible)
  void setSquareWavePlots(bool sw) { setPref(STR_AS_SquareWave, m_squareWavePlots=sw); }
  //! \brief Sets the type of overlay flags (which are displayed over the Flow Waveform)
  void setOverlayType(OverlayDisplayType odt) { setPref(STR_AS_OverlayType, (int)(m_odt=odt)); }
  //! \brief Sets whether to allow double clicking on Y-Axis labels to change vertical scaling mode
  void setAllowYAxisScaling(bool b) { setPref(STR_AS_AllowYAxisScaling, b); }
  //! \brief Sets whether to include device serial number on device settings report
  void setIncludeSerial(bool b) { setPref(STR_AS_IncludeSerial, b); }
  //! \brief Sets whether to merge machines of the same brand in the device settings changes report
  void setCombineSimilarMachines(bool b) { setPref(STR_AS_CombineSimilarMachines, b); }
  //! \brief Sets whether to print reports in black and white, which can be more legible on non-color printers
  void setMonochromePrinting(bool b) { setPref(STR_AS_MonochromePrinting, b); }
  void setPdfPageSize(int size) { setPref(STR_AS_PdfPageSize, size); }
  void setDisableDailyGraphTitles(bool b) { setPref(STR_AS_DisableDailyGraphTitles, b); }
  //! \brief Sets whether to allow double clicking on Y-Axis labels to change vertical scaling mode
  void setGraphTooltips(bool b) { setPref(STR_AS_GraphTooltips, m_graphTooltips=b); }
  //! \brief Sets whether to use the Fusion theme instead of the platform-native theme
  void setUseFusionTheme(bool b) { setPref(STR_AS_UseFusionTheme, m_useFusionTheme=b); }
  //! \brief Sets whether to show the redesigned pages (Welcome, Overview)
  void setUseNewPages(bool b) { setPref(STR_AS_UseNewWelcome, b); }
  //! \brief Sets how the redesigned Welcome page colours its metric cards
  void setWelcomeCardColour(WelcomeCardColour c) { setPref(STR_AS_WelcomeCardColour, int(c)); }
  //! \brief Sets whether the Insights page can be reached (tab, Welcome tile, View menu entry)
  void setShowInsights(bool b) { setPref(STR_AS_ShowInsights, b); }
  //! \brief Sets whether the application is light, dark, or follows the operating system
  void setColorScheme(ColorSchemeChoice c) { setPref(STR_AS_ColorScheme, int(c)); }
  //! \brief Sets whether tooltips use the system's colors. ToolTipColors::apply() puts it into effect.
  void setUseSystemTooltipColors(bool b) { setPref(STR_AS_UseSystemTooltipColors, m_useSystemTooltipColors=b); }
  //! \brief Sets the type of overlay flags (which are displayed over the Flow Waveform)
  void setAlternatingColorsCombo(int b) { setPref(STR_AS_setAlternatingColorsCombo, m_alternatingColorsCombo=b); }
#ifndef REMOVE_FITNESS
  void setOverviewLinechartMode(OverviewLinechartModes olm) { setPref(STR_AS_OverviewLinechartMode, (int)(m_olm=olm)); }
#endif
  //! \brief Set the pen width of line plots.
  void setLineThickness(float size) { setPref(STR_AS_LineThickness, m_lineThickness=size); }
  //! \brief Set the opacity (0-255) of horizontal graph grid lines.
  void setGridLineOpacity(int v) { setPref(STR_AS_GridLineOpacity, m_gridLineOpacity=v); }
  //! \brief Sets whether to display Line Cursor
  void setLineCursorMode(bool b) { setPref(STR_AS_LineCursorMode, m_lineCursorMode=b); }
  //! \brief Sets whether the Overview graphs mark each change of device settings (their graph menu)
  void setShowSettingsChanges(bool b) { setPref(STR_AS_ShowSettingsChanges, m_showSettingsChanges=b); }
  //! \brief Sets whether to display the right sidebar
  void setRightSidebarVisible(bool b) { setPref(STR_AS_RightSidebarVisible, b); }
  //! \brief Saves the index of the active right sidebar panel
  void setRightSidebarPanel(int idx) { setPref(STR_AS_RightSidebarPanel, idx); }
  void setUserEventPieChart(bool b) { setPref(STR_CS_UserEventPieChart, b); }
  void setShowSerialNumbers(bool enabled) { setPref(STR_US_ShowSerialNumbers, enabled); }
  void setOpenTabAtStart(int idx) { setPref(STR_US_OpenTabAtStart, idx); }
  void setOpenTabAfterImport(int idx) { setPref(STR_US_OpenTabAfterImport, idx); }
  void setRemoveCardReminder(bool b) { setPref(STR_US_RemoveCardReminder, b); }
  //! \brief Records that a physical SD card (removable drive) has been used for import.
  void setHasSDCardImport(bool b) { setPref(STR_US_HasSDCardImport, b); }
  void setNotifyMessagBoxOption(bool b) { setPref(STR_US_NotifyMessagBoxOption, b); }
  void setDontAskWhenSavingScreenshots(bool b) { setPref(STR_US_DontAskWhenSavingScreenshots, b); }
  //! \brief Sets where screenshots go. The older on/off setting is kept in step, for
  //! earlier versions of OSCAR that open the same data folder.
  void setScreenshotSaveMode(ScreenshotSaveMode mode) {
      setPref(STR_US_ScreenshotSaveMode, int(mode));
      setPref(STR_US_DontAskWhenSavingScreenshots, mode == SSM_DataFolder);
  }
  void setScreenshotFolder(const QString &folder) { setPref(STR_US_ScreenshotFolder, folder); }
  void setScreenshotToClipboard(bool b) { setPref(STR_US_ScreenshotToClipboard, b); }
  void setShowPersonalData(bool b) { setPref(STR_US_ShowPersonalData, b); }
  void setPressureUnit(PressureUnit unit) { setPref(STR_AS_PressureUnit, (int)unit); ::setPressureUnit(unit); }
  //! \brief Sets whether to show the Database submenu. Stored in QSettings so it survives DB switches.
  void setShowDatabaseMenu(bool b) { QSettings s; s.setValue("ShowDatabaseMenu", b); }

  void setVersionString(QString version) { setPref(STR_PREF_VersionString, version); }
#ifndef NO_CHECKUPDATES
  void setUpdatesAutoCheck(bool b) { setPref(STR_GEN_UpdatesAutoCheck, b); }
  void setAllowEarlyUpdates(bool b)  { setPref(STR_PREF_AllowEarlyUpdates, b); }
  void setUpdatesLastChecked(QDateTime datetime) { setPref(STR_GEN_UpdatesLastChecked, datetime); }
  void setUpdateCheckFrequency(int freq) { setPref(STR_GEN_UpdateCheckFrequency,freq); }
#endif
  void setAutoOpenLastUsed(bool b) { setPref(STR_GEN_AutoOpenLastUsed , b); }
  void setLanguage(QString language) { setPref(STR_GEN_Language, m_language=language); }

};


extern AppWideSetting *AppSetting;



#endif // APPSETTINGS_H
