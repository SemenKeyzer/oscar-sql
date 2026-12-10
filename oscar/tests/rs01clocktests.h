/* Contec RS01 Clock Tests Header
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef RS01CLOCKTESTS_H
#define RS01CLOCKTESTS_H

#include "tests/AutoTest.h"

//! \brief Tests for the RS01's HID commands (identify, set clock), its replies, and the exchange.
class RS01ClockTests : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void testChecksum();
    void testIdentifyCommand();
    void testClockCommand();
    void testClockYearRange();
    void testReplies();
    void testAwaitReplyWithinDeadline();
    void testErrorTexts();
    void testClockTimeRounded();
    void testSetterSetsClock();
    void testSetterOnlyAnRS01();
    void testSetterNoReplyAndBadReply();
private:
    class QCoreApplication *m_app = nullptr;
};
DECLARE_TEST(RS01ClockTests)

#endif // RS01CLOCKTESTS_H
