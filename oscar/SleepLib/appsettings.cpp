/* SleepLib AppSettings Initialization
 *
 * This isolates the initialization and its dependencies from the header file,
 * which is widely included.
 *
 * Copyright (c) 2020-2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the sourcecode. */

#include "appsettings.h"
#include "version.h"
#include "pdfpaper.h"

AppWideSetting::AppWideSetting(Preferences *pref) : PrefSettings(pref)
{
    m_multithreading = false;     // too dangerous to allow
    m_showPerformance = initPref(STR_US_ShowPerformance, false).toBool();
    m_showDebug = initPref(STR_US_ShowDebug, false).toBool();
    initPref(STR_AS_CalendarVisible, false);
    initPref(QStringLiteral("NasalFlowFilterHz"), 5.0);
    initPref(QStringLiteral("ShowDesatFill"), true);
    m_scrollDampening = initPref(STR_US_ScrollDampening, (int)50).toInt();
    m_tooltipTimeout = initPref(STR_US_TooltipTimeout, (int)2500).toInt();
    // The single Graph Height setting became one for Daily and one for Overview. Whenever the
    // old key is present (an existing install, or settings just imported from OSCAR 1.x) both
    // pages take its value; it is then removed so it is not applied again.
    if (m_pref->contains(STR_AS_GraphHeight)) {
        const int legacyHeight = getPref(STR_AS_GraphHeight).toInt();
        if (legacyHeight > 0) {
            setPref(STR_AS_DailyGraphHeight, legacyHeight);
            setPref(STR_AS_OverviewGraphHeight, legacyHeight);
        }
        m_pref->Erase(STR_AS_GraphHeight);
    }
    m_dailyGraphHeight = initPref(STR_AS_DailyGraphHeight, DefaultGraphHeight).toInt();
    m_overviewGraphHeight = initPref(STR_AS_OverviewGraphHeight, DefaultGraphHeight).toInt();
    initPref(STR_AS_DailyPanelWidth, 250.0);
    initPref(STR_AS_RightPanelWidth, 230.0);
    m_antiAliasing=initPref(STR_AS_AntiAliasing, true).toBool();
    initPref(STR_AS_IncludeSerial, false);
    initPref(STR_AS_CombineSimilarMachines, true);
    initPref(STR_AS_MonochromePrinting, false);
    // first run: the paper of the system's region; the user's choice from then on
    initPref(STR_AS_PdfPageSize, int(PdfPaper::defaultFor(QLocale::system())));
    initPref(STR_AS_DisableDailyGraphTitles, false);
    initPref(STR_AS_ShowPieChart, false);
    m_animations = initPref(STR_AS_Animations, true).toBool();
    m_squareWavePlots = initPref(STR_AS_SquareWave, false).toBool();
    initPref(STR_AS_AllowYAxisScaling, true);
    m_graphTooltips = initPref(STR_AS_GraphTooltips, true).toBool();
    m_useFusionTheme = initPref(STR_AS_UseFusionTheme, false).toBool();
    initPref(STR_AS_UseNewWelcome, true);
    initPref(STR_AS_WelcomeCardColour, int(WCC_Plain));
    initPref(STR_AS_ShowInsights, true);
    initPref(STR_AS_ColorScheme, int(CSC_System));
    m_useSystemTooltipColors = initPref(STR_AS_UseSystemTooltipColors, false).toBool();
    m_usePixmapCaching = initPref(STR_AS_UsePixmapCaching, false).toBool();
    m_odt = (OverlayDisplayType)initPref(STR_AS_OverlayType, (int)ODT_Bars).toInt();
    initPref(STR_AS_GraphTooltips, 0);
    m_alternatingColorsCombo = initPref(STR_AS_setAlternatingColorsCombo, 0).toInt(); 
#ifndef REMOVE_FITNESS
    m_olm = (OverviewLinechartModes)initPref(STR_AS_OverviewLinechartMode, (int)OLC_Bartop).toInt();
#endif
    m_lineThickness=initPref(STR_AS_LineThickness, 1.0).toFloat();
    m_gridLineOpacity=initPref(STR_AS_GridLineOpacity, 64).toInt();
    m_lineCursorMode = initPref(STR_AS_LineCursorMode, true).toBool();
    m_showSettingsChanges = initPref(STR_AS_ShowSettingsChanges, true).toBool();
    initPref(STR_AS_RightSidebarVisible, false);
    initPref(STR_AS_RightSidebarPanel, 2);   // default to Records panel
    initPref(STR_AS_LeftSideBarEnable, -1);  // -1 = all bits set = all sections enabled
    initPref(STR_AS_DailyCardsOpen, DefaultDailyCardsOpen);
    initPref(STR_CS_UserEventPieChart, false);
    initPref(STR_US_ShowSerialNumbers, false);
    initPref(STR_US_ShowPersonalData, true);
    ::setPressureUnit((PressureUnit)initPref(STR_AS_PressureUnit, (int)PU_CmH2O).toInt());
    initPref(STR_AS_QuickAccess, QStringLiteral("purge,screenshot,print"));
    initPref(STR_AS_HoverHelp, true);
    initPref(STR_US_OpenTabAtStart, 1);
    initPref(STR_US_OpenTabAfterImport, 0);
    initPref(STR_US_AutoLaunchImport, false);
    m_cacheSessions = initPref(STR_IS_CacheSessions, false).toBool();
    initPref(STR_US_RemoveCardReminder, true);
    initPref(STR_US_HasSDCardImport, false);
    initPref(STR_US_NotifyMessagBoxOption, false);
    // The screenshot location used to be an on/off setting (OSCAR Data folder, or ask).
    // The first run with the newer setting takes its value from the old one.
    const bool screenshotsInDataFolder = initPref(STR_US_DontAskWhenSavingScreenshots, false).toBool();
    if (initPref(STR_US_ScreenshotSaveMode, -1).toInt() < 0) {
        setPref(STR_US_ScreenshotSaveMode, int(screenshotsInDataFolder ? SSM_DataFolder : SSM_Ask));
    }
    initPref(STR_US_ScreenshotFolder, QString());
    initPref(STR_US_ScreenshotToClipboard, false);
    // ShowDatabaseMenu is stored in QSettings (not the DB) so it persists across database switches.
    m_profileName = initPref(STR_GEN_Profile, "").toString();
    initPref(STR_GEN_AutoOpenLastUsed, true);

#ifndef NO_CHECKUPDATES
    initPref(STR_GEN_UpdatesAutoCheck, true);
    initPref(STR_GEN_UpdateCheckFrequency, 14);
    initPref(STR_PREF_AllowEarlyUpdates, false);
    initPref(STR_GEN_UpdatesLastChecked, QDateTime());
#endif
    initPref(STR_PREF_VersionString, getVersion().toString());
    m_language = initPref(STR_GEN_Language, "en_US").toString();
    initPref(STR_GEN_ShowAboutDialog, 0);  // default to about screen, set to -1 afterwards
}
