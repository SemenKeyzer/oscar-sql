/* PDF Paper Header
 *
 * The page size of the PDF files OSCAR writes itself (Preferences, "PDF page size").
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef PDFPAPER_H
#define PDFPAPER_H

#include <QLocale>
#include <QPageSize>
#include <QString>

/*! \brief The page size of the PDF files OSCAR writes itself.

    A print through the system's print dialog keeps the printer's own paper; this is only for
    files OSCAR writes without that dialog, and for the dialog's starting paper where it prints
    to a PDF file by default (Linux). No printer is asked. */
namespace PdfPaper {

//! The choices, as stored in the "PdfPageSize" application preference.
enum Size { A4 = 0, Letter = 1 };

/*! \brief The paper of a region given by its ISO 3166 code ("US", "DE"): US Letter for the
    regions the Unicode locale data (CLDR 49, supplemental "paperSize") lists as US-Letter, A4
    for every other, an empty or an unknown code. */
Size defaultFor(const QString &territoryCode);

//! \brief The paper of the region of \a locale.
Size defaultFor(const QLocale &locale);

//! \brief \a size, or A4 for a stored value that is none of the choices.
Size fromInt(int size);

//! \brief \a size as Qt's page size.
QPageSize pageSize(Size size);

} // namespace PdfPaper

#endif // PDFPAPER_H
