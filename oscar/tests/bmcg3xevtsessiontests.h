/* BMC G3X Session Unit Tests
 *
 * Tests how the BMC G3X parser builds sessions: the start and stop markers of a night
 * without waveform, including a start whose stop marker is missing (#459); the stretches of
 * a session that the waveform does not cover (#467); and on a real card
 * (OSCAR_BMC_G3X_CARD) whether every waveform packet is kept in place (#460).
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef BMCG3XEVTSESSIONTESTS_H
#define BMCG3XEVTSESSIONTESTS_H

#include "AutoTest.h"

class BmcG3xEvtSessionTests : public QObject
{
    Q_OBJECT

private slots:
    //! \brief Matched start and stop markers become sessions unchanged
    void testPairedMarkers();
    //! \brief A session without a stop ends at its last record
    void testMissingStopEndsAtLastRecord();
    //! \brief A stop missing mid-night does not shift the later pairs
    void testMissingStopMidNight();
    //! \brief A stop before the first start is ignored
    void testOrphanStopIgnored();
    //! \brief A stop closes one session only
    void testStopPairsOnce();
    //! \brief A session without a stop and with no later record is dropped
    void testMissingStopNoTimeDropped();
    //! \brief A session the waveform covers needs no extra session (#467)
    void testCoveredSessionHasNoStretch();
    //! \brief The part of a session before the waveform's surviving tail is found (#467)
    void testStretchBeforeWaveformTail();
    //! \brief Stretches after the waveform, between two runs of it, and a whole session without any
    void testStretchesAfterBetweenAndWhole();
    //! \brief A stretch shorter than the minimum is ignored
    void testShortStretchIgnored();
    //! \brief An event keeps the duration the machine recorded, however short (#469)
    void testEventDurationIsTheMachines();
    //! \brief Every night of a real card (OSCAR_BMC_G3X_CARD) gives an importable session
    void testSampleCardNightsImportable();
    //! \brief A real card's waveform packets fill their session's span (#460)
    void testSampleCardWaveformAligned();
};

DECLARE_TEST(BmcG3xEvtSessionTests)

#endif // BMCG3XEVTSESSIONTESTS_H
