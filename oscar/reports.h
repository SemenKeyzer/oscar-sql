/* Reports Header
 *
 * Copyright (c) 2019-2026 The OSCAR Team
 * Copyright (c) 2011-2018 Mark Watkins 
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef REPORTS_H
#define REPORTS_H
#include "Graphs/gGraphView.h"

class ProgressDialog;
class QPainter;
class QPrinter;

/*! \brief What a report drawn onto a page shows besides the graphs, how its pages are numbered
    and where it reports progress. The defaults are a report printed by itself. */
struct PrintTarget {
    bool personalData = true;           //!< the user's name, birth date and contact details
    bool bookmarks = false;             //!< the Daily report's bookmarked areas instead of the whole day
    ProgressDialog *progress = nullptr; //!< may be null
    bool measureOnly = false;           //!< lay the report out and count its pages; draw nothing, take no page
    int firstPage = 0;                  //!< the number of the report's first page inside a longer document;
                                        //!< 0: the report numbers its own pages from 1
    int totalPages = 0;                 //!< with firstPage, the "of m" of the page numbers; 0 when the
                                        //!< document's length is not known yet: "Page n" alone
    QString footer;                     //!< the text at the foot of each page; empty: the time, OSCAR and its version
    const bool *cancelled = nullptr;    //!< may be null; once true the report stops after the graph in hand
};

class Report
{
  public:
    Report();

    /*! \fn void PrintReport gGraphView *gv,QString name, QDate date=QDate::currentDate());
        \brief Prepares a report using gGraphView object, and sends to a created QPrinter object
        \param gGraphView *gv  GraphView Object containing which graph set to print
        \param QString name   Report Title
        \param QDate date
        */
    static void PrintReport(gGraphView *gv, QString name, QDate date = QDate::currentDate());

    /*! \brief Draws the report of \a gv onto \a printer with \a painter (already begun), from the
        painter's current page on: the header and the visible graphs, six to a page. Leaves the
        painter's state as it found it. \a pagesDrawn, when given, receives the number of pages the
        report took (or, with PrintTarget::measureOnly, will take). Returns false when the printer
        could not take a page or the report was cancelled. */
    static bool paint(QPainter &painter, QPrinter &printer, gGraphView *gv, const QString &name,
                      const QDate &date, const PrintTarget &target, int *pagesDrawn = nullptr);

    //! \brief The text at the foot of a printed page: the time now, OSCAR and its version.
    static QString footerText();
};

#endif // REPORTS_H
