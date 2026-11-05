/* Application Theme Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef APPTHEMETESTS_H
#define APPTHEMETESTS_H

#include "tests/AutoTest.h"

//! \brief Tests for the themes of Preferences → Appearance.
class AppThemeTests : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void cleanupTestCase();
    void testKeys();
    void testClassicUnchanged();
    void testOffice();
    void testCentered();
    void testOnlyMainTabsDressed();

private:
    class QApplication *m_app = nullptr;
};
DECLARE_TEST(AppThemeTests)

#endif // APPTHEMETESTS_H
