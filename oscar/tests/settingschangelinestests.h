/* Overview settings-change lines Unit Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "tests/AutoTest.h"

/*! \class SettingsChangeLinesTests
    \brief Which days the Overview page marks as a change of device settings, which of them a
    plot shows, and that a cloned layer draws from the same dates */
class SettingsChangeLinesTests : public QObject
{
    Q_OBJECT
private slots:
    void testChangeDatesNeedTwoPeriods();
    void testChangeDatesDropEarliest();
    void testVisibleSlots();
    void testLineStartsBelowDetailsButton();
    void testCloneSharesDates();
    void testShownFollowsSetting();
};
DECLARE_TEST(SettingsChangeLinesTests)
