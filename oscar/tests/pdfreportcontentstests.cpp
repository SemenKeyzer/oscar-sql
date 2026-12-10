/* PDF Report Contents Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "pdfreportcontentstests.h"

#include "pdfreportcontents.h"

using namespace PdfReportContents;

void PdfReportContentsTests::testFirstPages()
{
    // one title page, three pages of statistics, one of Overview: the nights start on page 6
    QCOMPARE(firstPages(1, { 3, 1 }), QList<int>({ 2, 5, 6 }));
    // a title page that ran to two pages moves everything
    QCOMPARE(firstPages(2, { 3, 1 }), QList<int>({ 3, 6, 7 }));
    QCOMPARE(firstPages(1, {}), QList<int>({ 2 }));
}

void PdfReportContentsTests::testFirstPagesSkipsEmptySections()
{
    // a section left out takes no page: the next starts where it would have
    QCOMPARE(firstPages(1, { 0, 2 }), QList<int>({ 2, 2, 4 }));
    QCOMPARE(firstPages(1, { 3, 0 }), QList<int>({ 2, 5, 5 }));
    // nonsense in, no negative pages out
    QCOMPARE(firstPages(-1, { -2, 1 }), QList<int>({ 1, 1, 2 }));
}

void PdfReportContentsTests::testFrontShowsSectionsInOrder()
{
    Front front;
    front.logo = QStringLiteral("logo");
    front.title = QStringLiteral("OSCAR Report");
    front.subtitle = QStringLiteral("7 Nov 2026 to 6 Dec 2026");
    front.facts.append({ QStringLiteral("Device"), QStringLiteral("Brand Model") });
    front.contentsHeading = QStringLiteral("Contents");
    front.pageHeading = QStringLiteral("Page");
    front.sections.append({ QStringLiteral("Statistics"), QString(), QStringLiteral("2") });
    front.sections.append({ QStringLiteral("Overview"), QString(), QStringLiteral("5") });
    front.sections.append({ QStringLiteral("Daily"), QStringLiteral("7 nights"), QStringLiteral("6") });
    front.sections.append({ QStringLiteral("Index of nights"), QString(), QStringLiteral("last page") });
    const QString html = frontHtml(front);

    QVERIFY(html.contains(QStringLiteral("<img src='logo'")));
    QVERIFY(html.contains(QStringLiteral("OSCAR Report")));
    QVERIFY(html.contains(QStringLiteral("7 Nov 2026 to 6 Dec 2026")));
    QVERIFY(html.contains(QStringLiteral("Brand Model")));
    QVERIFY(html.contains(QStringLiteral("7 nights")));
    QVERIFY(html.contains(QStringLiteral("last page")));
    const int statistics = html.indexOf(QStringLiteral("<b>Statistics</b>"));
    const int overview = html.indexOf(QStringLiteral("<b>Overview</b>"));
    const int daily = html.indexOf(QStringLiteral("<b>Daily</b>"));
    const int index = html.indexOf(QStringLiteral("<b>Index of nights</b>"));
    QVERIFY(statistics > html.indexOf(QStringLiteral("Contents")));
    QVERIFY(statistics < overview && overview < daily && daily < index);
    // each section's page stands in its own row, after its title
    QVERIFY(html.indexOf(QStringLiteral(">5</td>")) > overview);
    QVERIFY(html.indexOf(QStringLiteral(">5</td>")) < daily);
}

void PdfReportContentsTests::testFrontEscapesText()
{
    Front front;
    front.title = QStringLiteral("A <b> & B");
    front.facts.append({ QStringLiteral("Name"), QStringLiteral("O'Neil, <script>") });
    front.sections.append({ QStringLiteral("S&P"), QStringLiteral("a < b"), QStringLiteral("<2>") });
    const QString html = frontHtml(front);
    QVERIFY(html.contains(QStringLiteral("A &lt;b&gt; &amp; B")));
    QVERIFY(!html.contains(QStringLiteral("<script>")));
    QVERIFY(html.contains(QStringLiteral("S&amp;P")));
    QVERIFY(html.contains(QStringLiteral("a &lt; b")));
    QVERIFY(html.contains(QStringLiteral("&lt;2&gt;")));
}

void PdfReportContentsTests::testFrontWithoutOptionalParts()
{
    Front front;
    front.title = QStringLiteral("OSCAR Report");
    front.contentsHeading = QStringLiteral("Contents");
    const QString html = frontHtml(front);
    QVERIFY(html.contains(QStringLiteral("OSCAR Report")));
    QVERIFY(!html.contains(QStringLiteral("<img")));
    QVERIFY(!html.contains(QStringLiteral("<table")));
    // no sections: no heading over an empty table
    QVERIFY(!html.contains(QStringLiteral("Contents")));
}

void PdfReportContentsTests::testNightIndexReadsDownColumns()
{
    QList<Night> nights;
    for (int i = 1; i <= 7; ++i) nights.append({ QStringLiteral("night%1").arg(i), 10 * i });
    const QString html = nightIndexHtml(QStringLiteral("Index of nights"), QStringLiteral("Night"), QStringLiteral("Page"), nights, 3);

    QVERIFY(html.contains(QStringLiteral("Index of nights")));
    // seven nights in three columns are three rows: 1 4 7 / 2 5 - / 3 6 -
    QStringList order;
    for (int i : { 1, 4, 7, 2, 5, 3, 6 }) order << QStringLiteral("night%1").arg(i);
    int at = -1;
    for (const QString &label : order) {
        const int next = html.indexOf(label);
        QVERIFY2(next > at, qPrintable(label));
        at = next;
    }
    // every night with its own page beside it
    for (const Night &night : nights) {
        QVERIFY2(html.contains(QStringLiteral("<td>%1</td><td align='right'>%2</td>").arg(night.label).arg(night.page)),
                 qPrintable(night.label));
    }
    // one heading row and three rows of nights
    QCOMPARE(int(html.count(QStringLiteral("<tr>"))), 4);
}

void PdfReportContentsTests::testNightIndexEscapesAndHandlesFewNights()
{
    const QString one = nightIndexHtml(QStringLiteral("I <x>"), QStringLiteral("N&N"), QStringLiteral("P"),
                                       { { QStringLiteral("a<b"), 3 } }, 3);
    QVERIFY(one.contains(QStringLiteral("I &lt;x&gt;")));
    QVERIFY(one.contains(QStringLiteral("N&amp;N")));
    QVERIFY(one.contains(QStringLiteral("a&lt;b")));
    QCOMPARE(int(one.count(QStringLiteral("<tr>"))), 2);

    // no nights and a nonsense column count: a heading and an empty table, no crash
    const QString none = nightIndexHtml(QStringLiteral("Index"), QStringLiteral("Night"), QStringLiteral("Page"), {}, 0);
    QVERIFY(none.contains(QStringLiteral("Index")));
    QCOMPARE(int(none.count(QStringLiteral("<tr>"))), 1);
}
