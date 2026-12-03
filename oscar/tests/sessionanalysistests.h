/* Session analysis regression tests
 *
 * Copyright (c) 2026 The OSCAR Team
 * Licensed under the GNU General Public License. See COPYING.
 */
#pragma once

#include "tests/AutoTest.h"

class SessionAnalysisTests : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void testSessionSummaryHonorsActiveAnalysisSettings();
    void testStageOneWritesFlowChannelsAndStamp();
    void testStageOneOximetry();
    void testStageOneWritesOxiArtifacts();
    void testStageOneSkipsSessionWithoutEvents();
    void testStageOneOffDoesNothing();
};

DECLARE_TEST(SessionAnalysisTests)
