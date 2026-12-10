/* HTML Pages Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "htmlpagestests.h"

#include <QApplication>
#include <QFile>
#include <QPainter>
#include <QPrinter>
#include <QRegularExpression>
#include <QTemporaryDir>

#include "htmlpages.h"
#include "pdfreportcontents.h"
#include <QDate>
#include <QLocale>
#include <QPalette>
#include <QTextDocument>

namespace {

QString longTable()
{
    QString html = QStringLiteral("<table width='100%'>");
    for (int i = 0; i < 200; ++i) html += QStringLiteral("<tr><td>Row %1</td><td>%2</td></tr>").arg(i).arg(i * 3);
    return html + QStringLiteral("</table>");
}

int pdfPages(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return -1;
    return int(QString::fromLatin1(f.readAll()).count(QRegularExpression(QStringLiteral("/Type\\s*/Page[^s]"))));
}

// Prints \a first (if any) on page one, then \a html with paintHtmlPages; returns its page count.
int print(const QString &path, const QString &html, bool afterFirstPage)
{
    QPrinter printer(QPrinter::HighResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(path);
    printer.setPageSize(QPageSize(QPageSize::A4));
    QPainter painter(&printer);
    if (afterFirstPage) painter.drawText(100, 100, QStringLiteral("first page"));
    QFont font(QStringLiteral("Helvetica"));
    font.setPointSizeF(9);
    const int pages = paintHtmlPages(painter, printer, html, font, {}, afterFirstPage);
    painter.end();
    return pages;
}

} // namespace

void HtmlPagesTests::initTestCase()
{
    if (QCoreApplication::instance() == nullptr) {
        static int argc = 1;
        static char appName[] = "test";
        static char *argv[] = { appName, nullptr };
        m_app = new QApplication(argc, argv);
    }
}

void HtmlPagesTests::cleanupTestCase()
{
    delete m_app;
    m_app = nullptr;
}

void HtmlPagesTests::testShortHtml()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("short.pdf"));
    QCOMPARE(print(path, QStringLiteral("<p>One</p><p>Two</p><p>Three</p>"), false), 1);
    QCOMPARE(pdfPages(path), 1);
}

void HtmlPagesTests::testLongTable()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("long.pdf"));
    const int pages = print(path, longTable(), false);
    QVERIFY2(pages > 1, qPrintable(QString::number(pages)));
    QCOMPARE(pdfPages(path), pages);
}

void HtmlPagesTests::testAfterAnotherPage()
{
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("after.pdf"));
    const int pages = print(path, longTable(), true);
    QVERIFY(pages > 1);
    QCOMPARE(pdfPages(path), 1 + pages);
}

// What is measured before a document is written is what it then takes: the table of contents
// of the Combined PDF Report gives pages worked out this way.
void HtmlPagesTests::testPageCountMatchesDrawing()
{
    QTemporaryDir dir;
    for (bool footer : { false, true }) {
        const QString path = dir.filePath(footer ? QStringLiteral("footer.pdf") : QStringLiteral("plain.pdf"));
        QPrinter printer(QPrinter::HighResolution);
        printer.setOutputFormat(QPrinter::PdfFormat);
        printer.setOutputFileName(path);
        printer.setPageSize(QPageSize(QPageSize::A4));
        QFont font(QStringLiteral("Helvetica"));
        font.setPointSizeF(9);
        const int counted = htmlPageCount(printer, longTable(), font, {}, footer);
        QPainter painter(&printer);
        HtmlPageFooter f;
        if (footer) {
            f.text = QStringLiteral("footer text");
            f.firstPage = 7;
        }
        const int drawn = paintHtmlPages(painter, printer, longTable(), font, {}, false, f);
        painter.end();
        QVERIFY(counted > 1);
        QCOMPARE(drawn, counted);
        QCOMPARE(pdfPages(path), counted);
    }
}

void HtmlPagesTests::testFooterTakesRoom()
{
    QPrinter printer(QPrinter::HighResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setPageSize(QPageSize(QPageSize::A4));
    QFont font(QStringLiteral("Helvetica"));
    font.setPointSizeF(9);
    const QSizeF plain = htmlPageSize(printer, font, false);
    const QSizeF withFooter = htmlPageSize(printer, font, true);
    QCOMPARE(withFooter.width(), plain.width());
    // room for one line of this font, and not much more
    QVERIFY2(plain.height() - withFooter.height() >= 12, qPrintable(QString::number(plain.height() - withFooter.height())));
    QVERIFY2(plain.height() - withFooter.height() <= 40, qPrintable(QString::number(plain.height() - withFooter.height())));
    // so a long text takes at least as many pages
    QVERIFY(htmlPageCount(printer, longTable(), font, {}, true) >= htmlPageCount(printer, longTable(), font, {}, false));

    QVERIFY(!HtmlPageFooter().shown());
    HtmlPageFooter numbered;
    numbered.firstPage = 1;
    QVERIFY(numbered.shown());
}

void HtmlPagesTests::testPageNumberText()
{
    const QString both = pageNumberText(3, 12);
    QVERIFY2(both.contains(QStringLiteral("3")) && both.contains(QStringLiteral("12")), qPrintable(both));
    // a document whose length is not known when the page is drawn
    const QString alone = pageNumberText(12, 0);
    QVERIFY2(alone.contains(QStringLiteral("12")), qPrintable(alone));
    QVERIFY2(!alone.contains(QStringLiteral("0")), qPrintable(alone));
}

// 96 layout units to the inch whatever the screen: the page is the paper's printable area.
void HtmlPagesTests::testPageSizeFollowsPaper()
{
    QPrinter printer(QPrinter::HighResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setPageSize(QPageSize(QPageSize::A4));
    printer.setPageMargins(QMarginsF(10, 10, 10, 10), QPageLayout::Millimeter);
    const QSizeF a4 = htmlPageSize(printer);
    // 190 x 277 mm at 96 to the inch
    QVERIFY2(qAbs(a4.width() - 190 / 25.4 * 96) < 2, qPrintable(QString::number(a4.width())));
    QVERIFY2(qAbs(a4.height() - 277 / 25.4 * 96) < 2, qPrintable(QString::number(a4.height())));

    printer.setPageSize(QPageSize(QPageSize::Letter));
    printer.setPageMargins(QMarginsF(10, 10, 10, 10), QPageLayout::Millimeter);
    const QSizeF letter = htmlPageSize(printer);
    QVERIFY(letter.width() > a4.width());
    QVERIFY(letter.height() < a4.height());
}

// The pages the Combined PDF Report writes about itself: a title page with its contents fits
// one page, and so does the index of a 90-night report. Set OSCAR_TEST_KEEP_PDF to a folder to
// keep the file for a look.
void HtmlPagesTests::testReportFrontAndIndexPages()
{
    using namespace PdfReportContents;
    Front front;
    front.logo = QStringLiteral("oscar-logo");
    front.title = QStringLiteral("OSCAR Report");
    front.subtitle = QStringLiteral("8 Sep 2026 to 6 Dec 2026");
    front.facts.append({ QStringLiteral("Name"), QStringLiteral("Tester, Fixture") });
    front.facts.append({ QStringLiteral("Nights with CPAP data"), QStringLiteral("90") });
    front.facts.append({ QStringLiteral("Device"), QStringLiteral("Brand One Model A (12345), Brand Two Model B (67890)") });
    front.facts.append({ QStringLiteral("Created"), QStringLiteral("7 Dec 2026 16:00 OSCAR 2.3.0") });
    front.contentsHeading = QStringLiteral("Contents");
    front.pageHeading = QStringLiteral("Page");
    front.sections.append({ QStringLiteral("Statistics"), QString(), QStringLiteral("2") });
    front.sections.append({ QStringLiteral("Overview"), QString(), QStringLiteral("5") });
    front.sections.append({ QStringLiteral("Daily"), QStringLiteral("90 nights, 8 Sep 2026 to 6 Dec 2026"), QStringLiteral("7") });
    front.sections.append({ QStringLiteral("Index of nights"), QString(), QStringLiteral("last page") });
    QList<Night> nights;
    for (int i = 0; i < 90; ++i) {
        const QDate d = QDate(2026, 9, 8).addDays(i);
        nights.append({ QLocale::c().toString(d, QStringLiteral("ddd d MMM yyyy")), 7 + 2 * i });
    }
    const QString index = nightIndexHtml(QStringLiteral("Index of nights"), QStringLiteral("Night"), QStringLiteral("Page"), nights);

    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("front.pdf"));
    for (QPageSize::PageSizeId paper : { QPageSize::A4, QPageSize::Letter }) {
        QPrinter printer(QPrinter::HighResolution);
        printer.setOutputFormat(QPrinter::PdfFormat);
        printer.setOutputFileName(path);
        printer.setPageSize(QPageSize(paper));
        printer.setPageMargins(QMarginsF(10, 10, 10, 10), QPageLayout::Millimeter);
        QFont font(QStringLiteral("Helvetica"));
        font.setPointSizeF(10);
        QImage logo(96, 96, QImage::Format_ARGB32);
        logo.fill(Qt::darkCyan);
        const QHash<QString, QImage> images { { front.logo, logo } };
        QCOMPARE(htmlPageCount(printer, frontHtml(front), font, images, true), 1);
        QCOMPARE(htmlPageCount(printer, index, font, {}, true), 1);

        QPainter painter(&printer);
        HtmlPageFooter footer;
        footer.text = QStringLiteral("7 Dec 2026 16:00 OSCAR 2.3.0");
        footer.firstPage = 1;
        QCOMPARE(paintHtmlPages(painter, printer, frontHtml(front), font, images, false, footer), 1);
        footer.firstPage = 187;
        QCOMPARE(paintHtmlPages(painter, printer, index, font, {}, true, footer), 1);
        painter.end();
        QCOMPARE(pdfPages(path), 2);

        const QString keep = qEnvironmentVariable("OSCAR_TEST_KEEP_PDF");
        if (!keep.isEmpty()) {
            const QString kept = keep + (paper == QPageSize::A4 ? QStringLiteral("/front-a4.pdf") : QStringLiteral("/front-letter.pdf"));
            QFile::remove(kept);
            QVERIFY(QFile::copy(path, kept));
        }
    }
}

namespace {

// The number of dark pixels of an image painted on white.
int darkPixels(const QImage &image)
{
    int dark = 0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (qGray(image.pixel(x, y)) < 128) ++dark;
        }
    }
    return dark;
}

} // namespace

// In dark mode the program's text colour is white. A page for paper must not take it: the
// first Combined PDF Report written in dark mode had a title page and Statistics with no text.
void HtmlPagesTests::testTextIsBlackInDarkMode()
{
    const QPalette before = QApplication::palette();
    QPalette dark = before;
    dark.setColor(QPalette::Text, Qt::white);
    dark.setColor(QPalette::WindowText, Qt::white);
    dark.setColor(QPalette::Base, Qt::black);
    QApplication::setPalette(dark);

    QFont font(QStringLiteral("Helvetica"));
    font.setPixelSize(24);
    QTextDocument doc;
    doc.setDefaultFont(font);
    doc.setPageSize(QSizeF(300, 100));
    doc.setHtml(QStringLiteral("<p>Text on paper</p><table><tr><td><b>Cell</b></td></tr></table>"));

    QImage plain(300, 100, QImage::Format_RGB32);
    plain.fill(Qt::white);
    {
        QPainter painter(&plain);
        doc.drawContents(&painter);
    }
    QImage paper(300, 100, QImage::Format_RGB32);
    paper.fill(Qt::white);
    {
        QPainter painter(&paper);
        drawDocumentPage(painter, doc, 0);
    }
    QApplication::setPalette(before);

    // the document drawn the ordinary way takes the program's white: this is the case tested
    QCOMPARE(darkPixels(plain), 0);
    QVERIFY2(darkPixels(paper) > 200, qPrintable(QString::number(darkPixels(paper))));
}

// Only the page asked for is drawn, moved to the painter's origin.
void HtmlPagesTests::testDrawsOnlyThePageAskedFor()
{
    QFont font(QStringLiteral("Helvetica"));
    font.setPixelSize(20);
    QTextDocument doc;
    doc.setDefaultFont(font);
    doc.setDocumentMargin(0);
    doc.setPageSize(QSizeF(300, 60));
    // one line on the first page, nothing but space on the second, a line on the third
    doc.setHtml(QStringLiteral("<p>First</p><p style='page-break-before: always'>&nbsp;</p>"
                               "<p style='page-break-before: always'>Third</p>"));
    QVERIFY(doc.pageCount() >= 3);
    QList<int> dark;
    for (int page = 0; page < 3; ++page) {
        QImage image(300, 60, QImage::Format_RGB32);
        image.fill(Qt::white);
        QPainter painter(&image);
        drawDocumentPage(painter, doc, page);
        painter.end();
        dark << darkPixels(image);
    }
    QVERIFY2(dark[0] > 50, qPrintable(QString::number(dark[0])));
    QCOMPARE(dark[1], 0);
    QVERIFY2(dark[2] > 50, qPrintable(QString::number(dark[2])));
}
