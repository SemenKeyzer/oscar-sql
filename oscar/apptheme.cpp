/* AppTheme — the application's look, chosen in Preferences → Appearance
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "apptheme.h"

#include <QCoreApplication>
#include <QTabBar>
#include <QTabWidget>

#include "overviewpresets.h"

namespace AppTheme {

namespace {
const char *const kOfficeBar = "#2b579a";
const char *const kOfficeBarLight = "#3e6db5";
const char *const kOfficePanel = "#dce6f2";
}

QList<Id> themes()
{
    return { Classic, Fusion, Office };
}

QString title(Id theme)
{
    switch (theme) {
    case Fusion: return QCoreApplication::translate("AppTheme", "Fusion");
    case Office: return QCoreApplication::translate("AppTheme", "Office");
    case Classic: break;
    }
    return QCoreApplication::translate("AppTheme", "Classic");
}

QString key(Id theme)
{
    switch (theme) {
    case Fusion: return QStringLiteral("fusion");
    case Office: return QStringLiteral("office");
    case Classic: break;
    }
    return QStringLiteral("classic");
}

Id fromKey(const QString &text)
{
    for (Id theme : themes())
        if (key(theme) == text) return theme;
    return Classic;
}

QString menuBarStyle(Id theme)
{
    if (theme != Office) return QString();
    return QStringLiteral("QMenuBar { background: %1; color: white; }"
                          "QMenuBar::item { background: transparent; color: white; }"
                          "QMenuBar::item:selected { background: %2; }").arg(QLatin1String(kOfficeBar), QLatin1String(kOfficeBarLight));
}

QString tabBarStyle(Id theme)
{
    if (theme != Office) return OverviewPresets::tabBarStyle();
    return QStringLiteral("QTabBar::tab { background: transparent; color: white; border: none; padding: 5px 14px; margin: 3px 1px 0 1px; }"
                          "QTabBar::tab:hover { background: %1; }"
                          "QTabBar::tab:selected { background: white; color: %2; border-top-left-radius: 3px; border-top-right-radius: 3px; }"
                          "QTabBar::tab:disabled { color: #a8bcd8; }").arg(QLatin1String(kOfficeBarLight), QLatin1String(kOfficeBar));
}

QString tabWidgetStyle(Id theme, bool centered)
{
    QString sheet;
    if (centered) sheet += QStringLiteral("QTabWidget[mainTabs=\"true\"]::tab-bar { alignment: center; }");
    if (theme == Office) {
        sheet += QStringLiteral("QTabWidget[mainTabs=\"true\"] { background: %1; }"
                                "QTabWidget[mainTabs=\"true\"]::pane { border: none; background: white; }"
                                "#quickAccessBar { background: transparent; }"
                                "#quickAccessBar QToolButton { color: white; }"
                                "#quickAccessBar QToolButton:hover { background: %2; }"
                                "#quickAccessBar QToolButton:disabled { color: #a8bcd8; }"
                                "Daily #calNavWidget, Daily #calendarFrame, Daily #frame, Overview #frame { background: %3; }")
                     .arg(QLatin1String(kOfficeBar), QLatin1String(kOfficeBarLight), QLatin1String(kOfficePanel));
    }
    return sheet;
}

void applyToTabs(QTabWidget *tabs, Id theme, bool centered)
{
    tabs->setProperty("mainTabs", true);
    tabs->setAttribute(Qt::WA_StyledBackground, theme == Office);
    tabs->tabBar()->setDrawBase(theme != Office);
    tabs->tabBar()->setStyleSheet(tabBarStyle(theme));
    tabs->setStyleSheet(tabWidgetStyle(theme, centered));
}

} // namespace AppTheme
