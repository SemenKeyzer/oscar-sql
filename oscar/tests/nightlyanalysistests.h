/* Nightly analysis tests
 *
 * Copyright (c) 2026 The OSCAR Team
 * Licensed under the GNU General Public License. See COPYING.
 */
#pragma once

#include "tests/AutoTest.h"

class QCoreApplication;
class QTemporaryDir;

class NightlyAnalysisTests : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void testDayAnalysisScoresAndStores();
    void testAnalysisSettingsRoundTrip();
    void cleanupTestCase();

private:
    QCoreApplication *m_app = nullptr;
    QTemporaryDir *m_tempDir = nullptr;
    QString m_previousAppData;
    qint64 m_profileId = 0;
    qint64 m_machineRow = 0;
};

DECLARE_TEST(NightlyAnalysisTests)
