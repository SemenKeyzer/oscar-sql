/* HTML Pages Header
 *
 * Lays HTML out over the pages of a printer that is already being painted on, so that a
 * report can mix pages of HTML with pages drawn in other ways.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef HTMLPAGES_H
#define HTMLPAGES_H

#include <QFont>
#include <QHash>
#include <QImage>
#include <QSizeF>
#include <QString>

class QPainter;
class QPrinter;

/*! \brief The line at the foot of each page: a text in the middle and "Page n of m" at the
    right. A default-constructed footer draws nothing and takes no room. */
struct HtmlPageFooter {
    QString text;         //!< centred at the foot of every page
    int firstPage = 0;    //!< the number of the first page drawn; 0 leaves the numbers out
    int totalPages = 0;   //!< the "of m" of the page numbers; 0 when not known: "Page n" alone

    //! Whether the pages keep room for a footer.
    bool shown() const { return !text.isEmpty() || firstPage > 0; }
};

class QTextDocument;

/*! \brief Draws page \a page (from 0) of \a doc, a document with a page size, at the painter's
    origin, for paper: black text on white whatever the program's colours are (in dark mode the
    program's own text colour is white). */
void drawDocumentPage(QPainter &painter, QTextDocument &doc, int page);

//! \brief "Page n of m", or "Page n" when \a total is 0 (not known).
QString pageNumberText(int page, int total);

/*! \brief The size of a printer page in the units HTML is laid out in: 96 to the inch on every
    platform, so that text keeps its size on paper wherever OSCAR runs. With \a footer the height
    is less the room the footer line takes for \a font. */
QSizeF htmlPageSize(QPrinter &printer, const QFont &font = QFont(), bool footer = false);

/*! \brief The number of pages paintHtmlPages() draws for \a html, without drawing anything.
    \a footer says whether the pages keep room for a footer line. */
int htmlPageCount(QPrinter &printer, const QString &html, const QFont &font,
                  const QHash<QString, QImage> &images, bool footer = false);

/*! \brief Lays \a html out on \a printer's pages and draws them with \a painter (already begun
    on the printer) from its current page on, or from a new page with \a startOnNewPage.
    \a images are the document's image resources by name. \a footer is drawn at the foot of
    each page. Returns the number of pages drawn, 0 when the printer could not take a page. */
int paintHtmlPages(QPainter &painter, QPrinter &printer, const QString &html, const QFont &font,
                   const QHash<QString, QImage> &images, bool startOnNewPage,
                   const HtmlPageFooter &footer = HtmlPageFooter());

#endif // HTMLPAGES_H
