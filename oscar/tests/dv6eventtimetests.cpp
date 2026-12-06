/* DV6 Event Time Unit Tests
 *
 * Tests dv6EventFlagTimeMs(): where the DeVilbiss DV6 loader flags an event from E.BIN.
 * See Notes/Investigations/EVENT_FLAG_TIME_SURVEY_2026-11-30.md for the measurements behind it.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "dv6eventtimetests.h"

#include "SleepLib/loader_plugins/intellipap_loader.h"

namespace {

// An event the device records from 03:59:38 to 03:59:50 (Unix seconds), 12 s long.
constexpr unsigned int kBegin = 1711684778;
constexpr unsigned int kEnd   = kBegin + 12;

} // namespace

void Dv6EventTimeTests::testApneasAndHypopneasAllowForTheLag()
{
    // On three machines the flow shows an apnea or hypopnea about 40 s before the times
    // its record gives, whatever its length.  The flag marks the end of the event as the
    // flow shows it.
    for (int type : { DV6_EVENT_CentralApnea, DV6_EVENT_ObstructiveApnea, DV6_EVENT_Hypopnea }) {
        QCOMPARE(dv6EventFlagTimeMs(type, kBegin, kEnd), (qint64(kEnd) - 40) * 1000);
    }
}

void Dv6EventTimeTests::testOtherEventsAtTheRecordedEnd()
{
    // Flow limitations and snores match the per-second severity next to the flow to the
    // second, so their records are on time.  The rest could not be measured and are
    // taken as recorded.
    for (int type : { DV6_EVENT_RERA, DV6_EVENT_Snore, DV6_EVENT_ExhalePuff, DV6_EVENT_FlowLimitation,
                      DV6_EVENT_PeriodicBreathing, DV6_EVENT_LargeLeak }) {
        QCOMPARE(dv6EventFlagTimeMs(type, kBegin, kEnd), qint64(kEnd) * 1000);
    }
}
