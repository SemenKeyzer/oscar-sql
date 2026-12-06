/* BMC G3X Session Unit Tests
 *
 * Tests BmcG3xPairEvtSessionMarkers(): how the start and stop markers of a night without
 * waveform become sessions, including a start whose stop marker is missing (#459), and
 * BmcG3xUncoveredStretches(): the parts of a session that the waveform does not cover (#467).  Also
 * BmcG3xRespEventDurationSeconds(): an event keeps the machine's duration (#469).  With
 * OSCAR_BMC_G3X_CARD set, also checks a real card: every night importable, and every
 * waveform packet kept in place (#460).
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "bmcg3xevtsessiontests.h"

#include "SleepLib/loader_plugins/bmcG3xDataParsing.h"

namespace {

//! \brief A time on the morning after the 2026-10-13 therapy day, with milliseconds
QDateTime morning(int hour, int minute, int second, int ms = 0)
{
    return QDateTime(QDate(2026, 10, 14), QTime(hour, minute, second, ms));
}

} // namespace

void BmcG3xEvtSessionTests::testPairedMarkers()
{
    const QVector<QDateTime> starts = { morning(1, 0, 0), morning(4, 0, 0) };
    const QVector<QDateTime> ends   = { morning(3, 0, 0), morning(7, 0, 0) };

    const auto sessions = BmcG3xPairEvtSessionMarkers(starts, ends, { morning(2, 0, 0) });

    QCOMPARE(sessions.size(), 2);
    QCOMPARE(sessions.at(0).Start, morning(1, 0, 0));
    QCOMPARE(sessions.at(0).End,   morning(3, 0, 0));
    QCOMPARE(sessions.at(1).Start, morning(4, 0, 0));
    QCOMPARE(sessions.at(1).End,   morning(7, 0, 0));
}

void BmcG3xEvtSessionTests::testMissingStopEndsAtLastRecord()
{
    // The #459 night: a start, pressure records to 06:41:25, and a hypopnea starting at
    // 06:45:23.872 that lasts 15 s, so it is flagged at 06:45:38.872 (the caller passes
    // that end time).  Records are not in time order in the EVT stream.  The old code
    // ended the session at noon of the IDX date + usage, ten hours before it started.
    const QDateTime start = morning(3, 59, 31, 736);
    const QVector<QDateTime> records = { start, morning(6, 28, 3, 896), morning(6, 45, 23, 872),
                                         morning(6, 41, 25), morning(6, 45, 38, 872),
                                         morning(6, 37, 32) };

    const auto sessions = BmcG3xPairEvtSessionMarkers({ start }, {}, records);

    QCOMPARE(sessions.size(), 1);
    QCOMPARE(sessions.at(0).Start, start);
    QCOMPARE(sessions.at(0).End,   morning(6, 45, 38, 872));
}

void BmcG3xEvtSessionTests::testMissingStopMidNight()
{
    // Three sessions; the first one's stop is lost.  Pairing by index used to give the
    // first session the second one's stop and leave the last one unpaired.
    const QVector<QDateTime> starts  = { morning(1, 0, 0), morning(3, 0, 0), morning(5, 0, 0) };
    const QVector<QDateTime> ends    = { morning(4, 0, 0), morning(6, 0, 0) };
    const QVector<QDateTime> records = { morning(1, 0, 0), morning(1, 45, 0), morning(2, 59, 0),
                                         morning(3, 30, 0) };

    const auto sessions = BmcG3xPairEvtSessionMarkers(starts, ends, records);

    QCOMPARE(sessions.size(), 3);
    QCOMPARE(sessions.at(0).Start, morning(1, 0, 0));
    QCOMPARE(sessions.at(0).End,   morning(2, 59, 0));   // last record before the next start
    QCOMPARE(sessions.at(1).Start, morning(3, 0, 0));
    QCOMPARE(sessions.at(1).End,   morning(4, 0, 0));
    QCOMPARE(sessions.at(2).Start, morning(5, 0, 0));
    QCOMPARE(sessions.at(2).End,   morning(6, 0, 0));
}

void BmcG3xEvtSessionTests::testOrphanStopIgnored()
{
    const QVector<QDateTime> starts = { morning(2, 0, 0) };
    const QVector<QDateTime> ends   = { morning(1, 0, 0), morning(3, 0, 0) };

    const auto sessions = BmcG3xPairEvtSessionMarkers(starts, ends, {});

    QCOMPARE(sessions.size(), 1);
    QCOMPARE(sessions.at(0).Start, morning(2, 0, 0));
    QCOMPARE(sessions.at(0).End,   morning(3, 0, 0));
}

void BmcG3xEvtSessionTests::testStopPairsOnce()
{
    // A stop at the very moment the next session starts closes the first session only.
    const QVector<QDateTime> starts  = { morning(1, 0, 0), morning(2, 0, 0) };
    const QVector<QDateTime> ends    = { morning(2, 0, 0) };
    const QVector<QDateTime> records = { morning(2, 30, 0) };

    const auto sessions = BmcG3xPairEvtSessionMarkers(starts, ends, records);

    QCOMPARE(sessions.size(), 2);
    QCOMPARE(sessions.at(0).End, morning(2, 0, 0));
    QCOMPARE(sessions.at(1).End, morning(2, 30, 0));
}

void BmcG3xEvtSessionTests::testCoveredSessionHasNoStretch()
{
    // A normal night: the waveform starts a second or two after the start marker and ends
    // with the stop marker.
    const QList<BmcG3xEvtSessionWindow> evt = { { morning(3, 21, 4, 689), morning(10, 32, 17, 38) } };
    const QList<BmcG3xEvtSessionWindow> wave = { { morning(3, 21, 6), morning(10, 32, 17) } };

    QVERIFY(BmcG3xUncoveredStretches(evt, wave, 60).isEmpty());
}

void BmcG3xEvtSessionTests::testStretchBeforeWaveformTail()
{
    // The #467 night: the session ran from 02:49:00 to 09:13:59, but the ring had wrapped
    // and only the waveform from 08:20:40 on was left.  OSCAR imported those 53 minutes
    // alone and dropped 5 h 32 min with 22 of the night's 38 events.
    const QList<BmcG3xEvtSessionWindow> evt = { { morning(2, 49, 0, 30), morning(9, 13, 59, 480) } };
    const QList<BmcG3xEvtSessionWindow> wave = { { morning(8, 20, 40), morning(9, 13, 59) } };

    const auto stretches = BmcG3xUncoveredStretches(evt, wave, 60);

    QCOMPARE(stretches.size(), 1);
    QCOMPARE(stretches.at(0).Start, morning(2, 49, 0, 30));
    QCOMPARE(stretches.at(0).End,   morning(8, 20, 40));
}

void BmcG3xEvtSessionTests::testStretchesAfterBetweenAndWhole()
{
    const QList<BmcG3xEvtSessionWindow> evt = {
        { morning(0, 10, 0), morning(0, 40, 0) },       // no waveform at all
        { morning(1, 0, 0),  morning(6, 0, 0) }         // waveform 1:00-2:00 and 3:00-5:00
    };
    // Given out of order on purpose.
    const QList<BmcG3xEvtSessionWindow> wave = { { morning(3, 0, 0), morning(5, 0, 0) },
                                                 { morning(1, 0, 0), morning(2, 0, 0) } };

    const auto stretches = BmcG3xUncoveredStretches(evt, wave, 60);

    QCOMPARE(stretches.size(), 3);
    QCOMPARE(stretches.at(0).Start, morning(0, 10, 0));
    QCOMPARE(stretches.at(0).End,   morning(0, 40, 0));
    QCOMPARE(stretches.at(1).Start, morning(2, 0, 0));
    QCOMPARE(stretches.at(1).End,   morning(3, 0, 0));
    QCOMPARE(stretches.at(2).Start, morning(5, 0, 0));
    QCOMPARE(stretches.at(2).End,   morning(6, 0, 0));
}

void BmcG3xEvtSessionTests::testShortStretchIgnored()
{
    // 59 s before the waveform is left alone, 60 s is not.  A session of a few seconds
    // with no waveform (the machine switched on and off, #465) is left alone too.
    const QList<BmcG3xEvtSessionWindow> wave = { { morning(1, 0, 59), morning(2, 0, 0) } };
    QVERIFY(BmcG3xUncoveredStretches({ { morning(1, 0, 0), morning(2, 0, 0) } }, wave, 60).isEmpty());
    QCOMPARE(BmcG3xUncoveredStretches({ { morning(0, 59, 59), morning(2, 0, 0) } }, wave, 60).size(), 1);
    QVERIFY(BmcG3xUncoveredStretches({ { morning(0, 30, 0), morning(0, 30, 11) } }, wave, 60).isEmpty());
}

void BmcG3xEvtSessionTests::testEventDurationIsTheMachines()
{
    // OSCAR reports what the machine reports.  A central apnea recorded as 2,066 ms long
    // used to be stretched to 10 s, the shortest event a scoring standard allows, and its
    // flag moved 8 s past its end.  The machine counts such events in its own nightly
    // indices.
    QCOMPARE(BmcG3xRespEventDurationSeconds(2066), 2);
    QCOMPARE(BmcG3xRespEventDurationSeconds(677), 1);
    QCOMPARE(BmcG3xRespEventDurationSeconds(400), 0);
    QCOMPARE(BmcG3xRespEventDurationSeconds(9940), 10);
    // Ordinary events are rounded to the nearest second, as before.
    QCOMPARE(BmcG3xRespEventDurationSeconds(13982), 14);
    QCOMPARE(BmcG3xRespEventDurationSeconds(14499), 14);
    // The record's field is 16 bits wide, so 65,535 ms is the longest it can state.
    QCOMPARE(BmcG3xRespEventDurationSeconds(65535), 66);
    // Not a duration: left at zero.
    QCOMPARE(BmcG3xRespEventDurationSeconds(-5), 0);
}

void BmcG3xEvtSessionTests::testSampleCardNightsImportable()
{
    const QString card = qEnvironmentVariable("OSCAR_BMC_G3X_CARD");
    if (card.isEmpty()) {
        QSKIP("OSCAR_BMC_G3X_CARD is not set to a BMC G3X card folder");
    }
    QVERIFY(BmcG3xData::DirectoryHasBmcG3xData(card));

    BmcG3xData data(card);
    data.ReadData();
    QVERIFY(!data.GetSessionLinks().isEmpty());

    // Every night must give at least one session the loader would import: a real time
    // window with pressure (bmc_loader.cpp skips a session that has neither waveform
    // nor pressure records).  A night whose sessions all last under a minute is exempt:
    // the machine was switched on and off (seen: a 2 s session with no pressure record).
    for (const BmcDataLink& link : data.GetSessionLinks()) {
        const QDate night = link.UsrSession.StartTimestamp.date();
        const BmcDateSession dateSession = data.ReadDateSession(night);
        int importable = 0;
        bool onlyShort = true;
        for (const BmcSession* s : dateSession.Sessions) {
            QVERIFY2(s->EndTimestamp > s->StartTimestamp, qPrintable(night.toString(Qt::ISODate)));
            if (!s->Waveforms.isEmpty() || !s->PressureSnapshots.isEmpty()) {
                ++importable;
            }
            if (s->StartTimestamp.secsTo(s->EndTimestamp) >= 60) {
                onlyShort = false;
            }
            qDebug().noquote() << night.toString(Qt::ISODate) << s->StartTimestamp.toString(Qt::ISODateWithMs)
                               << "->" << s->EndTimestamp.toString(Qt::ISODateWithMs)
                               << "events" << s->RespiratoryEvents.size();
        }
        QVERIFY2(importable > 0 || onlyShort,
                 qPrintable(night.toString(Qt::ISODate) + " has no importable session"));
    }
}

void BmcG3xEvtSessionTests::testSampleCardWaveformAligned()
{
    const QString card = qEnvironmentVariable("OSCAR_BMC_G3X_CARD");
    if (card.isEmpty()) {
        QSKIP("OSCAR_BMC_G3X_CARD is not set to a BMC G3X card folder");
    }

    BmcG3xData data(card);
    data.ReadData();

    // OSCAR stores a session's waveform as contiguous one-second packets from its first
    // packet, so the packet count must match the session's span, or the waveform drifts
    // against the clock (#460: 33 s early by the end of one night).  The stamps jitter by
    // a second, and on some cards a packet now and then covers slightly more than a
    // second of clock time (a lone 2 s step with smooth flow across it), up to 3 s in a
    // night.  So allow 5 s.  A card with many waveform nights can take longer than
    // QtTest's 5-minute limit; raise it with QTEST_FUNCTION_TIMEOUT (milliseconds).
    int checked = 0;
    for (const BmcDataLink& link : data.GetSessionLinks()) {
        const QDate night = link.UsrSession.StartTimestamp.date();
        const BmcDateSession dateSession = data.ReadDateSession(night);
        for (const BmcSession* s : dateSession.Sessions) {
            if (s->Waveforms.size() < 2) {
                continue;
            }
            const qint64 spanSecs = s->StartTimestamp.secsTo(s->EndTimestamp);
            const qint64 drift = spanSecs - s->Waveforms.size();
            qDebug().noquote() << night.toString(Qt::ISODate) << "packets" << s->Waveforms.size()
                               << "span" << spanSecs << "drift" << drift;
            QVERIFY2(qAbs(drift) <= 5, qPrintable(night.toString(Qt::ISODate)));
            ++checked;
        }
    }
    if (checked == 0) {
        QSKIP("The card has no night with waveform");
    }
}

void BmcG3xEvtSessionTests::testMissingStopNoTimeDropped()
{
    // The first start has no stop and no record after it before the next start.
    const QVector<QDateTime> starts  = { morning(1, 0, 0), morning(2, 0, 0) };
    const QVector<QDateTime> ends    = { morning(3, 0, 0) };
    const QVector<QDateTime> records = { morning(1, 0, 0), morning(2, 0, 0), morning(2, 20, 0) };

    const auto sessions = BmcG3xPairEvtSessionMarkers(starts, ends, records);

    QCOMPARE(sessions.size(), 1);
    QCOMPARE(sessions.at(0).Start, morning(2, 0, 0));
    QCOMPARE(sessions.at(0).End,   morning(3, 0, 0));
}
