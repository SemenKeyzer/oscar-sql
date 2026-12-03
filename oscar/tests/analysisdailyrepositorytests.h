/* Analysis daily repository tests
 *
 * Copyright (c) 2026 The OSCAR Team
 * Licensed under the GNU General Public License. See COPYING.
 */

#ifndef ANALYSISDAILYREPOSITORYTESTS_H
#define ANALYSISDAILYREPOSITORYTESTS_H

#include <QCoreApplication>
#include <QTemporaryDir>
#include <memory>
#include "tests/AutoTest.h"

class AnalysisDailyRepositoryTests : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void testDailyRowRoundTrip();
    void testDailyRowReplacesSameDay();
    void testDailyRowRangeAndRemove();
    void testMigrationAddsAnalysisDaily();
    void cleanupTestCase();

private:
    std::unique_ptr<QCoreApplication> m_app;
    QTemporaryDir m_tempDir;
    qint64 m_profileId = 0;
};

DECLARE_TEST(AnalysisDailyRepositoryTests)

#endif
