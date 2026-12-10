/* PDF Paper
 *
 * The page size of the PDF files OSCAR writes itself (Preferences, "PDF page size").
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "pdfpaper.h"

#include <QStringList>

namespace PdfPaper {

Size defaultFor(const QString &territoryCode)
{
    // CLDR 49, supplemental data, paperSize: every region not listed here is A4
    static const QStringList letter {
        QStringLiteral("BZ"), QStringLiteral("CA"), QStringLiteral("CL"), QStringLiteral("CO"),
        QStringLiteral("CR"), QStringLiteral("GT"), QStringLiteral("MX"), QStringLiteral("NI"),
        QStringLiteral("PA"), QStringLiteral("PH"), QStringLiteral("PR"), QStringLiteral("SV"),
        QStringLiteral("US"), QStringLiteral("VE"),
    };
    return letter.contains(territoryCode.toUpper()) ? Letter : A4;
}

Size defaultFor(const QLocale &locale)
{
    return defaultFor(QLocale::territoryToCode(locale.territory()));
}

Size fromInt(int size)
{
    return size == Letter ? Letter : A4;
}

QPageSize pageSize(Size size)
{
    return QPageSize(size == Letter ? QPageSize::Letter : QPageSize::A4);
}

} // namespace PdfPaper
