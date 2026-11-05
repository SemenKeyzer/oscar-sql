/* AppTheme — the application's look, chosen in Preferences → Appearance
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef APPTHEME_H
#define APPTHEME_H

#include <QList>
#include <QString>

class QTabWidget;

namespace AppTheme {

//! Classic: as OSCAR always looked; Fusion: Qt's own look on every system; Office: menu and tab
//! row in colour, the active tab contrasting, the steady panels of Daily and Overview tinted.
enum Id { Classic, Fusion, Office };

QList<Id> themes();
QString title(Id theme);
QString key(Id theme);
Id fromKey(const QString &key);   //!< Classic for anything unknown

QString menuBarStyle(Id theme);
QString tabBarStyle(Id theme);
//! The sheet of the main tab widget, which must carry the property mainTabs = true.
QString tabWidgetStyle(Id theme, bool centered);

//! Dresses the main tab widget.
void applyToTabs(QTabWidget *tabs, Id theme, bool centered);

} // namespace AppTheme

#endif // APPTHEME_H
