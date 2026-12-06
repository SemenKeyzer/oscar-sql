/* ClockDrift Migration Unit Tests
 *
 * Tests the one-time move of the legacy ClockDrift preference into device_time_corrections
 * (#441).
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef CLOCKDRIFTMIGRATIONTESTS_H
#define CLOCKDRIFTMIGRATIONTESTS_H

#include "AutoTest.h"

class Machine;
class QCoreApplication;
class QTemporaryDir;

class ClockDriftMigrationTests : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void testMigrationRunsOnceWithoutNormalClose();
    void cleanupTestCase();

private:
    QCoreApplication *m_app = nullptr;
    QTemporaryDir *m_tempDir = nullptr;
    QString m_previousAppData;
    Machine *m_machine = nullptr;
};

DECLARE_TEST(ClockDriftMigrationTests)

#endif // CLOCKDRIFTMIGRATIONTESTS_H
