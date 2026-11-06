/* Pressure Unit Tests Header
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef PRESSUREUNITTESTS_H
#define PRESSUREUNITTESTS_H

#include "tests/AutoTest.h"

//! \brief Tests for showing pressures in cmH2O or hPa (doctor 2026-11-05).
class PressureUnitTests : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void cleanupTestCase();
    void cleanup();
    void testDefaultCmH2O();
    void testHPa();
    void testChannelUnits();
    void testAxisTicks();
    void testGraphScale();
    void testPressureSettingText();
    void testTherapyTile();
    void testComparisonColumn();

private:
    class QApplication *m_app = nullptr;
    class Preferences *m_savedPref = nullptr;
    class AppWideSetting *m_savedSetting = nullptr;
    QString m_prefPath;
};
DECLARE_TEST(PressureUnitTests)

#endif // PRESSUREUNITTESTS_H
