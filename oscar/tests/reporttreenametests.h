/* Report tree name Unit Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef REPORTTREENAMETESTS_H
#define REPORTTREENAMETESTS_H

#include "tests/AutoTest.h"

class QCoreApplication;
class QTranslator;

/*! \class ReportTreeNameTests
    \brief Which names of the CSV Export report tree are shown in the user's language */
class ReportTreeNameTests : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void cleanupTestCase();

    void testSystemNodeIsTranslated();
    void testUserRootIsTranslated();
    void testUserReportIsShownAsStored();
    void testEmptyDescriptionStaysEmpty();
    void testCopyToUserTakesTheShownText();
    void testCopyOfSystemFolderTakesTheShownName();
    void testCopyWithinUserKeepsItsText();

private:
    QCoreApplication *m_app = nullptr;      //!< made here when no application exists yet
    QTranslator *m_translator = nullptr;    //!< stands in for a language catalogue
};
DECLARE_TEST(ReportTreeNameTests)

#endif // REPORTTREENAMETESTS_H
