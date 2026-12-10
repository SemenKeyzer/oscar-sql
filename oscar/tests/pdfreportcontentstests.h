/* PDF Report Contents Tests Header
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef PDFREPORTCONTENTSTESTS_H
#define PDFREPORTCONTENTSTESTS_H

#include "tests/AutoTest.h"

//! \brief Tests for the title page and the index of nights of the Combined PDF Report.
class PdfReportContentsTests : public QObject
{
    Q_OBJECT
private slots:
    void testFirstPages();
    void testFirstPagesSkipsEmptySections();
    void testFrontShowsSectionsInOrder();
    void testFrontEscapesText();
    void testFrontWithoutOptionalParts();
    void testNightIndexReadsDownColumns();
    void testNightIndexEscapesAndHandlesFewNights();
};
DECLARE_TEST(PdfReportContentsTests)

#endif // PDFREPORTCONTENTSTESTS_H
