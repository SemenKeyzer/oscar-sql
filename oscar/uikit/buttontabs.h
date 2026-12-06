/* Button tabs
 *
 * Draws a QTabWidget's tabs as a row of outlined buttons, with the selected one filled in
 * the accent colour, for the Modern pages. Only the tab bar gets a style sheet: the pages
 * inside the tab widget, some of which have tab widgets of their own, are not touched.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef UIKIT_BUTTONTABS_H
#define UIKIT_BUTTONTABS_H

#include <QPalette>
#include <QString>

class QTabWidget;

namespace UiKit {

/*! \brief Returns the style sheet that draws a QTabBar's tabs as outlined buttons
    Every colour comes from the theme roles for \a palette: Surface and Line for a tab,
    Surface2 under the mouse, AccentSoft while pressed, and Accent with OnAccent text for
    the selected tab. */
QString buttonTabsStyleSheet(const QPalette &palette);

/*! \brief Draws \a tabs' tabs as buttons when \a on, or as the platform's own tabs when not
    The colours are taken from the application palette now, so call it again after a
    palette change. */
void setButtonTabs(QTabWidget *tabs, bool on);

} // namespace UiKit

#endif // UIKIT_BUTTONTABS_H
