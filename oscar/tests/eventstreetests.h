/* Events tree Unit Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef EVENTSTREETESTS_H
#define EVENTSTREETESTS_H

#include "tests/AutoTest.h"

class QApplication;

/*! \class EventsTreeTests
    \brief What the Daily page's Events tab lists for a night (Daily::UpdateEventsTree()):
    one node per event type with its events, the session start and end times after them,
    the time each row jumps to (with the "post-context" preference), the optional list of
    all events in time order, and the range a click on a row zooms to
    (Daily::eventJumpRange()), which shows a long span event whole.

    The nights are built in memory, so the tests need neither sample data nor a database.
    They replace EventsTabTests (GitLab #332), which needed an OSCAR 1.7 sample profile. */
class EventsTreeTests : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase();
    void cleanupTestCase();

    void testNoDayEmptiesTree();
    void testEventTypeNodes();
    void testZeroDurationHasNoSuffix();
    void testEventNumbersPadded();
    void testSpanShownAtItsMiddle();
    void testSessionTimesFollowEventTypes();
    void testPostContextMovesJumpTime();
    void testConsolidatedList();
    void testDisabledSessionEventsLeftOut();
    void testSpanRowsCarryTheSpan();
    void testJumpRangeAroundEvent();
    void testJumpRangeAfterSessionStart();
    void testJumpRangeShortSpanUnchanged();
    void testJumpRangeLongSpanShownWhole();

private:
    //! The tree is a widget, which needs a QApplication; each suite owns its own
    QApplication *m_app = nullptr;
};
DECLARE_TEST(EventsTreeTests)

#endif // EVENTSTREETESTS_H
