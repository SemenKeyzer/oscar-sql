/* PDF Report Contents Header
 *
 * The title page (with its table of contents) and the index of nights of the Combined PDF
 * Report, as HTML, and the page numbers of its sections.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef PDFREPORTCONTENTS_H
#define PDFREPORTCONTENTS_H

#include <QList>
#include <QPair>
#include <QString>

/*! \brief The pages of the Combined PDF Report that describe the report itself.

    The report is written in one go, front to back. So the title page can give the page of each
    section only where that is known before the section is written: the Statistics and the
    Overview are measured first, and the nights come after them. The page of each single night
    is known only once it is written, which is why the index of nights is the last page.

    Every text is given by the caller, already translated; this module escapes it for HTML. */
namespace PdfReportContents {

//! One line of the table of contents.
struct Section {
    QString title;      //!< "Statistics"
    QString detail;     //!< a line of smaller text under the title; may be empty
    QString page;       //!< the page as shown: a number, or a text such as "last page"
};

//! What the title page shows.
struct Front {
    QString logo;                           //!< name of an image resource shown above the title; empty: none
    QString title;                          //!< "OSCAR Report"
    QString subtitle;                       //!< the period, under the title
    QList<QPair<QString, QString>> facts;   //!< label and value rows: name, devices, when created
    QString contentsHeading;                //!< "Contents"
    QString pageHeading;                    //!< "Page", above the page numbers
    QList<Section> sections;                //!< in the order they are printed
};

//! One night of the index of nights.
struct Night {
    QString label;      //!< the night's date as shown
    int page = 0;       //!< the page its report starts on
};

/*! \brief The first page of each section, the sections following one another after
    \a frontPages pages of title; one more entry than \a sectionPages, the last being the page
    after the last section. */
QList<int> firstPages(int frontPages, const QList<int> &sectionPages);

//! \brief The title page with its table of contents.
QString frontHtml(const Front &front);

/*! \brief The index of nights: \a heading, then the nights in \a columns columns, read down
    each column, under \a nightHeading and \a pageHeading. */
QString nightIndexHtml(const QString &heading, const QString &nightHeading, const QString &pageHeading,
                       const QList<Night> &nights, int columns = 3);

} // namespace PdfReportContents

#endif // PDFREPORTCONTENTS_H
