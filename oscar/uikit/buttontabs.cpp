/* Button tabs
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "buttontabs.h"

#include <QGuiApplication>
#include <QTabBar>
#include <QTabWidget>

#include "theme.h"

namespace UiKit {

namespace {

constexpr int kRadius = 6;      //!< Corner radius of a tab button
constexpr int kGap = 7;        //!< Space between buttons
constexpr int kRowMargin = 3;   //!< Space above and below the row, kept small to save height
constexpr int kLeadIn = 7;      //!< Space before the first button, so the row starts in line
                                //!< with the menu bar's text instead of at the window's edge

} // namespace

QString buttonTabsStyleSheet(const QPalette &palette)
{
    using Theme::Role;
    auto c = [&palette](Role role) { return Theme::css(Theme::color(role, palette)); };

    // The margins sit inside the tab bar, so they also keep the row off the page below it
    QString sheet;
    sheet += QString("QTabBar::tab { color: %1; background: %2; border: 1px solid %3;"
                     " border-radius: %4px; padding: 4px 12px; margin: %5px %6px %5px 0px; }")
                 .arg(c(Role::Ink), c(Role::Surface), c(Role::Line))
                 .arg(kRadius).arg(kRowMargin).arg(kGap);
    sheet += QString("QTabBar::tab:first, QTabBar::tab:only-one { margin-left: %1px; }").arg(kLeadIn);
    sheet += QString("QTabBar::tab:hover:!selected { background: %1; }").arg(c(Role::Surface2));
    sheet += QString("QTabBar::tab:pressed:!selected { background: %1; }").arg(c(Role::AccentSoft));
    sheet += QString("QTabBar::tab:selected { color: %1; background: %2; border-color: %2; }")
                 .arg(c(Role::OnAccent), c(Role::Accent));
    sheet += QString("QTabBar::tab:disabled { color: %1; }").arg(c(Role::Ink3));
    return sheet;
}

void setButtonTabs(QTabWidget *tabs, bool on)
{
    if (!tabs) return;
    // On the tab bar rather than the tab widget: a sheet on the tab widget would cascade
    // into its pages, and the Daily page's own tab bar would turn into buttons too
    tabs->tabBar()->setStyleSheet(on ? buttonTabsStyleSheet(QGuiApplication::palette()) : QString());
    // A tab bar with a style sheet makes Qt look up style rules on its tab widget, which marks
    // the tab widget as styled. From then on it keeps its old palette when the parent's changes,
    // and after a light/dark switch it fills the tab row with the old window colour. An empty
    // palette makes it take the application's current palette again.
    tabs->setPalette(QPalette());
}

} // namespace UiKit
