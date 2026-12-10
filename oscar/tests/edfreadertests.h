/* EDF Reader Unit Tests
 *
 * Tests that the shared EDF reader (ResMed, SleepStyle, Prisma) rejects a header whose
 * sample count is not a number, and reads an annotation record only within its own field.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef EDFREADERTESTS_H
#define EDFREADERTESTS_H

#include "AutoTest.h"

class EdfReaderTests : public QObject
{
    Q_OBJECT

private slots:
    //! \brief A well-formed file with an annotation and a data signal is read as before
    void testValidFileIsRead();
    //! \brief A sample count that is blank or not a number rejects the file
    void testNonNumericSampleCountRejected();
    //! \brief A separator in the field's last byte does not take text from the next signal
    void testAnnotationTextStopsAtFieldEnd();
};

DECLARE_TEST(EdfReaderTests)

#endif // EDFREADERTESTS_H
