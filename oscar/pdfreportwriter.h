/* PDF Report Writer Header
 *
 * Writes the Combined PDF Report: a title page with a table of contents, the Statistics, the
 * Overview's graphs, nights as the Daily tab prints them and an index of those nights.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef PDFREPORTWRITER_H
#define PDFREPORTWRITER_H

#include <QCoreApplication>
#include <QDate>
#include <QString>

#include "pdfreportoptions.h"

class Daily;
class Overview;
class ProgressDialog;

/*! \brief Writes the Combined PDF Report.

    The pages, in order, each section from a new page:
    - the title page: the period, the devices, and a table of contents;
    - the Statistics of the period;
    - the Overview's visible graphs over the period;
    - the chosen nights, each as the Daily tab prints it;
    - when more than one night is printed, an index of the nights with their pages.

    The report is written in one go. The Statistics and the Overview are measured before the
    title page is drawn, so the table of contents has their pages; a night's length is known
    only when it has been drawn, so the pages of the single nights are listed at the end.
    Pages are numbered through the whole report ("Page n").

    The page size is the "PDF page size" preference. Personal data follows View -> Show
    Personal Data, as in the other printed reports; serial numbers follow the report's own
    option. The Daily and Overview tabs are used to draw their sections and are put back as
    they were, however the report ends. */
class PdfReportWriter
{
    Q_DECLARE_TR_FUNCTIONS(PdfReportWriter)

  public:
    //! \a daily and \a overview may be null; their sections are then left out.
    PdfReportWriter(Daily *daily, Overview *overview);

    /*! \brief Writes the report \a o describes, up to \a lastNight, to \a path.
        \return false with \a error set when there is nothing to report or the file could not
        be written; false and cancelled() after cancel(). A file not finished is not left
        behind, and a file already at \a path is kept until the new one is complete. */
    bool write(const PdfReportOptions &o, const QDate &lastNight, const QString &path,
               ProgressDialog *progress, QString *error);
    //! Stops the report after the graph in hand.
    void cancel() { m_cancelled = true; }
    bool cancelled() const { return m_cancelled; }

  private:
    Daily *m_daily;
    Overview *m_overview;
    bool m_cancelled = false;
};

#endif // PDFREPORTWRITER_H
