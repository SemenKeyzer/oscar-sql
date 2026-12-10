/* HTML Pages
 *
 * Lays HTML out over the pages of a printer that is already being painted on, so that a
 * report can mix pages of HTML with pages drawn in other ways.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "htmlpages.h"
#include <QObject>

#include <QAbstractTextDocumentLayout>
#include <QFontMetricsF>
#include <QPainter>
#include <QPrinter>
#include <QTextDocument>
#include <QTextOption>
#include <QUrl>
#include <algorithm>
#include <cmath>

namespace {

//! Layout units to the inch. HTML is laid out for a device of this resolution and the result
//! scaled onto the printer, so a point is the same on paper on every platform.
const int kLayoutDpi = 96;

//! A paint device of kLayoutDpi for the document layout to measure fonts with.
QImage layoutDevice()
{
    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    const int dotsPerMeter = int(std::lround(kLayoutDpi / 0.0254));
    device.setDotsPerMeterX(dotsPerMeter);
    device.setDotsPerMeterY(dotsPerMeter);
    return device;
}

//! \a font for drawing straight onto the scaled painter: sized in layout units, because a
//! painter takes a point size at its own device's resolution.
QFont footerFont(const QFont &font)
{
    QFont f = font;
    const double points = font.pointSizeF() > 0 ? font.pointSizeF() : 8.0;
    if (font.pixelSize() <= 0) f.setPixelSize(std::max(1, int(std::lround(points * kLayoutDpi / 72.0))));
    return f;
}

//! The height the footer line takes below the text, in layout units: a line and a half.
double footerHeight(const QFont &font)
{
    return std::ceil(QFontMetricsF(footerFont(font)).lineSpacing() * 1.5);
}

//! Sets \a doc up as paintHtmlPages() draws it; \a device must outlive the use of \a doc.
void prepare(QTextDocument &doc, QImage &device, QPrinter &printer, const QString &html, const QFont &font,
             const QHash<QString, QImage> &images, bool footer)
{
    doc.documentLayout()->setPaintDevice(&device);
    doc.setDocumentMargin(0);
    doc.setDefaultFont(font);
    for (auto it = images.cbegin(); it != images.cend(); ++it) {
        doc.addResource(QTextDocument::ImageResource, QUrl(it.key()), it.value());
    }
    doc.setPageSize(htmlPageSize(printer, font, footer));
    doc.setHtml(html);
}

} // namespace

void drawDocumentPage(QPainter &painter, QTextDocument &doc, int page)
{
    const QSizeF size = doc.pageSize();
    const QRectF view(0, page * size.height(), size.width(), size.height());
    // QTextDocument::drawContents() would take the program's palette, whose text is white in
    // dark mode; paper is white, so the colours are set here, as QTextDocument::print() does
    QAbstractTextDocumentLayout::PaintContext context;
    context.palette.setColor(QPalette::Text, Qt::black);
    context.palette.setColor(QPalette::WindowText, Qt::black);
    context.palette.setColor(QPalette::Base, Qt::white);
    context.palette.setColor(QPalette::Window, Qt::white);
    context.palette.setColor(QPalette::Link, Qt::blue);
    context.clip = view;
    painter.save();
    painter.translate(0, -view.top());
    painter.setClipRect(view);
    doc.documentLayout()->draw(&painter, context);
    painter.restore();
}

QString pageNumberText(int page, int total)
{
    // the context the pages of graphs have always used for this text (reports.cpp)
    return total > 0 ? QObject::tr("Page %1 of %2").arg(page).arg(total) : QObject::tr("Page %1").arg(page);
}

QSizeF htmlPageSize(QPrinter &printer, const QFont &font, bool footer)
{
    QSizeF page = printer.pageRect(QPrinter::Point).size() * (kLayoutDpi / 72.0);
    if (footer) page.setHeight(std::max(1.0, page.height() - footerHeight(font)));
    return page;
}

int htmlPageCount(QPrinter &printer, const QString &html, const QFont &font,
                  const QHash<QString, QImage> &images, bool footer)
{
    QImage device = layoutDevice();
    QTextDocument doc;
    prepare(doc, device, printer, html, font, images, footer);
    return std::max(1, doc.pageCount());
}

int paintHtmlPages(QPainter &painter, QPrinter &printer, const QString &html, const QFont &font,
                   const QHash<QString, QImage> &images, bool startOnNewPage, const HtmlPageFooter &footer)
{
    QImage device = layoutDevice();
    QTextDocument doc;
    prepare(doc, device, printer, html, font, images, footer.shown());
    const QSizeF page = doc.pageSize();
    const double band = footer.shown() ? footerHeight(font) : 0;

    const int pages = std::max(1, doc.pageCount());
    // layout units to the printer's device pixels
    const double scale = printer.pageRect(QPrinter::DevicePixel).width() / page.width();
    for (int i = 0; i < pages; ++i) {
        if ((i > 0 || startOnNewPage) && !printer.newPage()) return 0;
        painter.save();
        painter.scale(scale, scale);
        if (footer.shown()) {
            painter.setFont(footerFont(font));
            painter.setPen(Qt::black);
            const QRectF line(0, page.height(), page.width(), band);
            painter.drawText(line, footer.text, QTextOption(Qt::AlignHCenter | Qt::AlignBottom));
            if (footer.firstPage > 0) {
                const QString number = pageNumberText(footer.firstPage + i, footer.totalPages);
                painter.drawText(line, number, QTextOption(Qt::AlignRight | Qt::AlignBottom));
            }
        }
        drawDocumentPage(painter, doc, i);
        painter.restore();
    }
    return pages;
}
