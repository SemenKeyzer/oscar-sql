/* Button tabs Unit Tests
 *
 * Checks that the tab buttons take their colours from the palette in light and dark mode,
 * that the tab text is readable on the button it is drawn on, and that the style sheet only
 * touches the tabs, so it cannot reach the pages inside the tab widget.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "buttontabstests.h"
#include "uikit/buttontabs.h"
#include "uikit/theme.h"

#include <QPalette>

namespace {

//! \brief A light or dark palette like the Windows ones, with the colours the theme reads
QPalette makePalette(bool dark)
{
    QPalette p;
    p.setColor(QPalette::Window, dark ? QColor("#202020") : QColor("#f0f0f0"));
    p.setColor(QPalette::Base, dark ? QColor("#2b2b2b") : QColor("#ffffff"));
    p.setColor(QPalette::Text, dark ? QColor("#ffffff") : QColor("#000000"));
    p.setColor(QPalette::WindowText, dark ? QColor("#ffffff") : QColor("#000000"));
    p.setColor(QPalette::PlaceholderText, dark ? QColor("#a0a0a0") : QColor("#6a6a6a"));
    p.setColor(QPalette::Mid, dark ? QColor("#505050") : QColor("#a0a0a0"));
    p.setColor(QPalette::Highlight, QColor("#0078d4"));
    p.setColor(QPalette::HighlightedText, Qt::white);
    return p;
}

} // namespace

void ButtonTabsTests::testFollowsLightAndDarkPalettes()
{
    using Theme::Role;
    for (bool dark : { false, true }) {
        const QPalette p = makePalette(dark);
        const QString sheet = UiKit::buttonTabsStyleSheet(p);
        for (Role role : { Role::Ink, Role::Surface, Role::Line, Role::Accent, Role::OnAccent }) {
            QVERIFY2(sheet.contains(Theme::css(Theme::color(role, p))), dark ? "dark" : "light");
        }
    }
    QVERIFY(UiKit::buttonTabsStyleSheet(makePalette(false)) != UiKit::buttonTabsStyleSheet(makePalette(true)));
}

void ButtonTabsTests::testTextIsReadableOnItsButton()
{
    // 4.5:1 is the WCAG AA level for body text
    using Theme::Role;
    for (bool dark : { false, true }) {
        const QPalette p = makePalette(dark);
        const QByteArray where = dark ? "dark" : "light";
        QVERIFY2(Theme::contrast(Theme::color(Role::Ink, p), Theme::color(Role::Surface, p)) >= 4.5,
                 where + " tab");
        QVERIFY2(Theme::contrast(Theme::color(Role::Ink, p), Theme::color(Role::Surface2, p)) >= 4.5,
                 where + " hovered tab");
        QVERIFY2(Theme::contrast(Theme::color(Role::OnAccent, p), Theme::color(Role::Accent, p)) >= 4.5,
                 where + " selected tab");
    }
}

void ButtonTabsTests::testStylesOnlyTheTabs()
{
    // Every rule is for a tab, so the sheet can't restyle anything else on the tab bar
    const QString sheet = UiKit::buttonTabsStyleSheet(makePalette(false));
    const QStringList rules = sheet.split('}', Qt::SkipEmptyParts);
    QVERIFY(!rules.isEmpty());
    for (const QString &rule : rules) {
        QVERIFY2(rule.trimmed().startsWith("QTabBar::tab"), qPrintable(rule));
    }
    QVERIFY(!sheet.contains("QTabWidget"));
}
