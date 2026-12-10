/* Threshold Time Unit Tests
 *
 * Tests the time a channel spends above a threshold (the "time over leak redline" figure)
 * when the channel's first time is missing or wrong.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef THRESHOLDTIMETESTS_H
#define THRESHOLDTIMETESTS_H

#include "AutoTest.h"

/*! \class ThresholdTimeTests
    \brief Session::first(ChannelID) and Session::timeAboveThreshold() for a channel that has
    an empty event list, or a first time of 0 stored by an earlier version */
class ThresholdTimeTests : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void testFirstSkipsEmptyList();
    void testTimeAboveUnchangedByEmptyList();
    void testTimeAboveWithStoredZeroFirst();
    void testTimeAboveWithStoredTimesOutsideSession();
    void cleanupTestCase();
};
DECLARE_TEST(ThresholdTimeTests)

#endif // THRESHOLDTIMETESTS_H
