/* Threshold Time Unit Tests
 *
 * Tests the time a channel spends above a threshold (the "time over leak redline" figure)
 * when the channel's first time is missing or wrong. A loader can leave an empty event list
 * behind (the ResMed loader does after an out of range value at the end of a session), and
 * such a channel was saved with a first time of 0. The time above the threshold was then
 * scaled by the 50 years from 0 to the channel's last reading: one night showed 6772 % of
 * its time over the leak redline.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "thresholdtimetests.h"

#include "SleepLib/machine.h"
#include "SleepLib/profiles.h"
#include "SleepLib/schema.h"
#include "SleepLib/session.h"

#define TESTDATA_PATH "./testdata/"

namespace {

constexpr qint64 kStart = 1700000000000LL;
constexpr qint64 kStepMs = 2000LL;          // a leak reading every 2 seconds
constexpr int kLowReadings = 90;            // 3 minutes below the threshold
constexpr int kHighReadings = 10;           // then 20 seconds above it
constexpr EventDataType kThreshold = 24;
constexpr qint64 kLast = kStart + (kLowReadings + kHighReadings - 1) * kStepMs;

// A session with one list of leak readings, low then high. With trailingEmptyList it also
// has the empty list the ResMed loader leaves after an out of range value at the end.
void addLeak(Session &sess, bool trailingEmptyList)
{
    EventList *el = sess.AddEventList(CPAP_Leak, EVL_Event);
    for (int i = 0; i < kLowReadings + kHighReadings; ++i) {
        el->AddEvent(kStart + i * kStepMs, i < kLowReadings ? 6 : 30);
    }
    if (trailingEmptyList) {
        sess.AddEventList(CPAP_Leak, EVL_Event);
    }
    sess.really_set_first(kStart);
    sess.really_set_last(kLast);
}

// The time above the threshold as the summary path gives it (no event data read)
EventDataType summaryTimeAbove(Session &sess)
{
    sess.updateCountSummary(CPAP_Leak);
    sess.first(CPAP_Leak);
    sess.last(CPAP_Leak);
    return sess.timeAboveThreshold(CPAP_Leak, kThreshold);
}

// The figure for the plain session: about 20 seconds, in minutes
EventDataType expectedTimeAbove()
{
    Machine mach(nullptr, 3);
    Session sess(&mach, 1);
    addLeak(sess, false);
    return summaryTimeAbove(sess);
}

} // namespace

void ThresholdTimeTests::initTestCase()
{
    p_profile = new Profile(TESTDATA_PATH "profile/", false);
    schema::init();
}

void ThresholdTimeTests::cleanupTestCase()
{
    delete p_profile;
    p_profile = nullptr;
}

// An empty list has no first time; it must not make the channel's first time 0.
void ThresholdTimeTests::testFirstSkipsEmptyList()
{
    Machine mach(nullptr, 3);
    Session sess(&mach, 1);
    addLeak(sess, true);

    QCOMPARE(sess.first(CPAP_Leak), kStart);
    QCOMPARE(sess.last(CPAP_Leak), kLast);
}

// The empty list changes nothing about the time above the threshold.
void ThresholdTimeTests::testTimeAboveUnchangedByEmptyList()
{
    const EventDataType expected = expectedTimeAbove();
    // about 20 of the session's 200 seconds
    QVERIFY2(expected > 15.0 / 60.0 && expected < 25.0 / 60.0, qPrintable(QString::number(expected)));

    Machine mach(nullptr, 3);
    Session sess(&mach, 1);
    addLeak(sess, true);

    QCOMPARE(summaryTimeAbove(sess), expected);
}

// A session saved by an earlier version has 0 as the channel's first time. The figure must be
// the same as for a session saved correctly, not scaled by the time since 1970.
void ThresholdTimeTests::testTimeAboveWithStoredZeroFirst()
{
    const EventDataType expected = expectedTimeAbove();

    Machine mach(nullptr, 3);
    Session sess(&mach, 1);
    addLeak(sess, false);
    sess.updateCountSummary(CPAP_Leak);
    sess.setFirst(CPAP_Leak, 0);
    sess.setLast(CPAP_Leak, kLast);

    QCOMPARE(sess.timeAboveThreshold(CPAP_Leak, kThreshold), expected);
}

// Whatever a channel's stored times are, it has no readings outside its session.
void ThresholdTimeTests::testTimeAboveWithStoredTimesOutsideSession()
{
    const EventDataType expected = expectedTimeAbove();

    Machine mach(nullptr, 3);
    Session sess(&mach, 1);
    addLeak(sess, false);
    sess.updateCountSummary(CPAP_Leak);
    sess.setFirst(CPAP_Leak, kStart - 3600000LL);
    sess.setLast(CPAP_Leak, kLast + 3600000LL);

    QCOMPARE(sess.timeAboveThreshold(CPAP_Leak, kThreshold), expected);
}
