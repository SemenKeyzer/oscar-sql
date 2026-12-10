/* PDF Paper Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "pdfpapertests.h"

#include "pdfpaper.h"

void PdfPaperTests::testLetterRegions()
{
    // the regions CLDR 49 lists as US-Letter
    for (const char *code : { "BZ", "CA", "CL", "CO", "CR", "GT", "MX", "NI", "PA", "PH", "PR", "SV", "US", "VE" }) {
        QVERIFY2(PdfPaper::defaultFor(QString::fromLatin1(code)) == PdfPaper::Letter, code);
    }
    QCOMPARE(PdfPaper::defaultFor(QStringLiteral("us")), PdfPaper::Letter);
}

void PdfPaperTests::testEveryOtherRegionIsA4()
{
    for (const char *code : { "GB", "DE", "FR", "AU", "NZ", "JP", "BR", "AR", "IN", "ZA", "", "ZZ", "001" }) {
        QVERIFY2(PdfPaper::defaultFor(QString::fromLatin1(code)) == PdfPaper::A4, code);
    }
}

void PdfPaperTests::testLocale()
{
    QCOMPARE(PdfPaper::defaultFor(QLocale(QLocale::English, QLocale::UnitedStates)), PdfPaper::Letter);
    QCOMPARE(PdfPaper::defaultFor(QLocale(QLocale::French, QLocale::Canada)), PdfPaper::Letter);
    QCOMPARE(PdfPaper::defaultFor(QLocale(QLocale::Spanish, QLocale::Mexico)), PdfPaper::Letter);
    QCOMPARE(PdfPaper::defaultFor(QLocale(QLocale::English, QLocale::UnitedKingdom)), PdfPaper::A4);
    QCOMPARE(PdfPaper::defaultFor(QLocale(QLocale::Spanish, QLocale::Spain)), PdfPaper::A4);
    QCOMPARE(PdfPaper::defaultFor(QLocale::c()), PdfPaper::A4);
}

void PdfPaperTests::testStoredValue()
{
    QCOMPARE(PdfPaper::fromInt(0), PdfPaper::A4);
    QCOMPARE(PdfPaper::fromInt(1), PdfPaper::Letter);
    QCOMPARE(PdfPaper::fromInt(7), PdfPaper::A4);
    QCOMPARE(PdfPaper::fromInt(-1), PdfPaper::A4);
}

void PdfPaperTests::testPageSize()
{
    QCOMPARE(PdfPaper::pageSize(PdfPaper::A4).id(), QPageSize::A4);
    QCOMPARE(PdfPaper::pageSize(PdfPaper::Letter).id(), QPageSize::Letter);
}
