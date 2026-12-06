/* DV6 Event Time Unit Tests
 *
 * Tests where the DeVilbiss DV6 loader flags an event from E.BIN: at the event's end, which for
 * apneas and hypopneas is 40 s before the end the device records (#462).
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef DV6EVENTTIMETESTS_H
#define DV6EVENTTIMETESTS_H

#include "AutoTest.h"

class Dv6EventTimeTests : public QObject
{
    Q_OBJECT

private slots:
    //! \brief Apneas and hypopneas are flagged 40 s before the recorded end
    void testApneasAndHypopneasAllowForTheLag();
    //! \brief Every other event is flagged at the recorded end
    void testOtherEventsAtTheRecordedEnd();
};

DECLARE_TEST(Dv6EventTimeTests)

#endif // DV6EVENTTIMETESTS_H
