/* BMC Legacy Read Unit Tests
 *
 * Tests that the legacy BMC loader reads damaged or truncated card files without hanging,
 * keeps what was read completely before the damage, and reads fixed-size fields and
 * lookup tables within their bounds.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef BMCLEGACYREADTESTS_H
#define BMCLEGACYREADTESTS_H

#include "AutoTest.h"

class BmcLegacyReadTests : public QObject
{
    Q_OBJECT

private slots:
    //! \brief An in-progress session cut off before its 0xFF terminator ends at the end of
    //!        the file and keeps the events read completely before the cut
    void testInProgressSessionStopsAtEndOfFile();
    //! \brief An in-progress event record shorter than its three data bytes is not an event
    void testInProgressShortEventRecordIgnored();
    //! \brief A historic record whose message list has no 0xFF terminator ends at its end
    void testHistoricRecordWithoutTerminatorStops();
    //! \brief A historic record cut inside an event array keeps the complete events only
    void testHistoricEventArrayCutKeepsCompleteEvents();
    //! \brief A short final IDX packet ends the index; the entries before it are kept,
    //!        each paired with its settings
    void testIdxShortFinalPacketKeepsEarlierEntries();
    //! \brief A raw I:E ratio outside the lookup table reads as 0, not past the table
    void testIERatioOutsideTableReadsZero();
    //! \brief Serial and model are read within their 32-byte fields, as Latin-1
    void testMachineInfoFieldsAreBounded();
};

DECLARE_TEST(BmcLegacyReadTests)

#endif // BMCLEGACYREADTESTS_H
