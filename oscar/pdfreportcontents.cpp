/* PDF Report Contents
 *
 * The title page (with its table of contents) and the index of nights of the Combined PDF
 * Report, as HTML, and the page numbers of its sections.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "pdfreportcontents.h"

#include <algorithm>

namespace PdfReportContents {

QList<int> firstPages(int frontPages, const QList<int> &sectionPages)
{
    QList<int> first;
    int page = std::max(0, frontPages) + 1;
    for (int pages : sectionPages) {
        first << page;
        page += std::max(0, pages);
    }
    first << page;
    return first;
}

QString frontHtml(const Front &front)
{
    // the subset of HTML QTextDocument lays out: tables and font tags, no CSS layout
    QString html = QStringLiteral("<br><br>");
    if (!front.logo.isEmpty()) {
        html += QStringLiteral("<p align='center'><img src='%1' width='96' height='96'></p>").arg(front.logo.toHtmlEscaped());
    }
    html += QStringLiteral("<h1 align='center'>%1</h1>").arg(front.title.toHtmlEscaped());
    if (!front.subtitle.isEmpty()) {
        html += QStringLiteral("<p align='center'><font size='+1'>%1</font></p>").arg(front.subtitle.toHtmlEscaped());
    }
    if (!front.facts.isEmpty()) {
        html += QStringLiteral("<br><table align='center' cellspacing='0' cellpadding='3'>");
        for (const auto &fact : front.facts) {
            html += QStringLiteral("<tr><td align='right'><b>%1</b></td><td>%2</td></tr>")
                        .arg(fact.first.toHtmlEscaped(), fact.second.toHtmlEscaped());
        }
        html += QStringLiteral("</table>");
    }
    if (!front.sections.isEmpty()) {
        html += QStringLiteral("<br><br><h2>%1</h2>").arg(front.contentsHeading.toHtmlEscaped());
        html += QStringLiteral("<table width='100%' cellspacing='0' cellpadding='4'>");
        html += QStringLiteral("<tr><td></td><td align='right'><i>%1</i></td></tr>").arg(front.pageHeading.toHtmlEscaped());
        for (const Section &section : front.sections) {
            QString title = QStringLiteral("<b>%1</b>").arg(section.title.toHtmlEscaped());
            if (!section.detail.isEmpty()) title += QStringLiteral("<br>%1").arg(section.detail.toHtmlEscaped());
            html += QStringLiteral("<tr><td>%1</td><td align='right' valign='top'>%2</td></tr>")
                        .arg(title, section.page.toHtmlEscaped());
        }
        html += QStringLiteral("</table>");
    }
    return html;
}

QString nightIndexHtml(const QString &heading, const QString &nightHeading, const QString &pageHeading,
                       const QList<Night> &nights, int columns)
{
    columns = std::max(1, columns);
    const int count = int(nights.size());
    const int rows = (count + columns - 1) / columns;
    // a column is a night and its page, then a gap before the next column
    const int nightWidth = 60 / columns;
    const int pageWidth = 20 / columns;
    const int gapWidth = 20 / columns;

    QString html = QStringLiteral("<h2>%1</h2>").arg(heading.toHtmlEscaped());
    html += QStringLiteral("<table width='100%' cellspacing='0' cellpadding='3'><tr>");
    for (int c = 0; c < columns; ++c) {
        html += QStringLiteral("<td width='%1%'><i>%2</i></td><td width='%3%' align='right'><i>%4</i></td><td width='%5%'></td>")
                    .arg(nightWidth).arg(nightHeading.toHtmlEscaped()).arg(pageWidth)
                    .arg(pageHeading.toHtmlEscaped()).arg(gapWidth);
    }
    html += QStringLiteral("</tr>");
    for (int r = 0; r < rows; ++r) {
        html += QStringLiteral("<tr>");
        for (int c = 0; c < columns; ++c) {
            const int i = c * rows + r;   // read down each column
            if (i < count) {
                html += QStringLiteral("<td>%1</td><td align='right'>%2</td><td></td>")
                            .arg(nights[i].label.toHtmlEscaped()).arg(nights[i].page);
            } else {
                html += QStringLiteral("<td></td><td></td><td></td>");
            }
        }
        html += QStringLiteral("</tr>");
    }
    return html + QStringLiteral("</table>");
}

} // namespace PdfReportContents
