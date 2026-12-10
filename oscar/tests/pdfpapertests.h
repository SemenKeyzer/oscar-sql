/* PDF Paper Tests Header
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef PDFPAPERTESTS_H
#define PDFPAPERTESTS_H

#include "tests/AutoTest.h"

//! \brief Tests for the page size of the PDF files OSCAR writes itself.
class PdfPaperTests : public QObject
{
    Q_OBJECT
private slots:
    void testLetterRegions();
    void testEveryOtherRegionIsA4();
    void testLocale();
    void testStoredValue();
    void testPageSize();
};
DECLARE_TEST(PdfPaperTests)

#endif // PDFPAPERTESTS_H
