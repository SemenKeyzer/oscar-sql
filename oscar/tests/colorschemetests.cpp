/* Colour scheme Unit Tests
 *
 * Checks that progress bars keep their active fill colour while OSCAR's window is inactive
 * (GitLab #490), and that other widgets keep the platform's greyed inactive selection.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "colorschemetests.h"
#include "colorscheme.h"

#include <QApplication>
#include <QDialog>
#include <QListView>
#include <QPalette>
#include <QProgressBar>

namespace {

const QColor kAccent("#0067c0");
const QColor kOnAccent("#ffffff");
const QColor kWindow("#f0f0f0");
const QColor kText("#000000");

#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
//! The role the windows11 style fills progress bars with; Accent is new in Qt 6.6
const QPalette::ColorRole kFillRole = QPalette::Accent;
#else
//! The role older Qt fills progress bars with; Accent is new in Qt 6.6
const QPalette::ColorRole kFillRole = QPalette::Highlight;
#endif

//! \brief A palette like Qt's Windows one: the inactive selection takes the window colour
QPalette windowsLikePalette()
{
    QPalette p;
    p.setColor(QPalette::Window, kWindow);
    p.setColor(QPalette::Text, kText);
    p.setColor(QPalette::Highlight, kAccent);
    p.setColor(QPalette::HighlightedText, kOnAccent);
    p.setColor(kFillRole, kAccent);
    p.setColor(QPalette::Inactive, QPalette::Highlight, kWindow);
    p.setColor(QPalette::Inactive, QPalette::HighlightedText, kText);
    p.setColor(QPalette::Inactive, kFillRole, kWindow);
    p.setColor(QPalette::Disabled, QPalette::Highlight, QColor("#cccccc"));
    return p;
}

} // namespace

void ColorSchemeTests::initTestCase()
{
    static int argc = 1;
    static char appName[] = "test";
    static char *argv[] = { appName, nullptr };
    m_app = new QApplication(argc, argv);
}

void ColorSchemeTests::cleanupTestCase()
{
    delete m_app;
    m_app = nullptr;
}

void ColorSchemeTests::testProgressBarPaletteKeepsActiveColours()
{
    const QPalette source = windowsLikePalette();
    const QPalette p = ColorScheme::progressBarPalette(source);

    QCOMPARE(p.color(QPalette::Inactive, QPalette::Highlight), kAccent);
    QCOMPARE(p.color(QPalette::Inactive, QPalette::HighlightedText), kOnAccent);
    QCOMPARE(p.color(QPalette::Inactive, kFillRole), kAccent);
    // Nothing else changes
    QCOMPARE(p.color(QPalette::Disabled, QPalette::Highlight), source.color(QPalette::Disabled, QPalette::Highlight));
    QCOMPARE(p.color(QPalette::Inactive, QPalette::Window), kWindow);
    QCOMPARE(p.color(QPalette::Active, QPalette::Highlight), kAccent);
}

void ColorSchemeTests::testProgressBarsKeepColourWhenInactive()
{
    QApplication::setPalette(windowsLikePalette());
    // On Windows OSCAR always has an application style sheet (see ToolTipColors::apply())
    qApp->setStyleSheet(QStringLiteral("QComboBox QAbstractItemView::item { padding: 0px 0px; margin: 0px; }"));
    ColorScheme::applyProgressBarPalette();

    // As in ProgressDialog: a progress bar inside a dialog, polished before it is drawn
    QDialog dialog;
    auto *bar = new QProgressBar(&dialog);
    auto *list = new QListView(&dialog);
    bar->ensurePolished();
    list->ensurePolished();
    QCOMPARE(bar->palette().color(QPalette::Inactive, kFillRole), kAccent);
    QCOMPARE(bar->palette().color(QPalette::Inactive, QPalette::Highlight), kAccent);
    // Selections elsewhere still grey out in an inactive window
    QCOMPARE(list->palette().color(QPalette::Inactive, QPalette::Highlight), kWindow);

    // Setting the whole application palette drops class palettes, as a theme change does,
    // which is why apply() and MainWindow's theme change handler apply it again
    QPalette changed = windowsLikePalette();
    changed.setColor(QPalette::Base, QColor("#fafafa"));    // a different palette, or Qt ignores it
    QApplication::setPalette(changed);
    auto *dropped = new QProgressBar(&dialog);
    dropped->ensurePolished();
    QCOMPARE(dropped->palette().color(QPalette::Inactive, kFillRole), kWindow);
    ColorScheme::applyProgressBarPalette();
    auto *restored = new QProgressBar(&dialog);
    restored->ensurePolished();
    QCOMPARE(restored->palette().color(QPalette::Inactive, kFillRole), kAccent);

    qApp->setStyleSheet(QString());
}
