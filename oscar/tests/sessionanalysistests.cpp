/* Session analysis regression tests
 *
 * Copyright (c) 2026 The OSCAR Team
 * Licensed under the GNU General Public License. See COPYING.
 */
#include "sessionanalysistests.h"

#include "SleepLib/analysis/analysis_channels.h"
#include "SleepLib/analysis/session_analysis.h"
#include "SleepLib/schema.h"
#include "SleepLib/profiles.h"
#include <QScopedValueRollback>
#include <QScopeGuard>
#include <QTemporaryDir>
#include "SleepLib/session.h"
#include "tests/analysis_synth.h"

using namespace analysis;

namespace {
// A CPAP session with a synthetic 25 Hz flow waveform (a 16 s apnea at 400 s).
void addFlow(Session &sess)
{
    const FlowChunk c = synth::breathSequence(25, [] {
        QVector<synth::SynthBreath> seq = synth::repeat(100, synth::SynthBreath());
        seq += synth::repeat(4, synth::SynthBreath { 4, 0.03, synth::sineShape });
        seq += synth::repeat(50, synth::SynthBreath());
        return seq;
    }());
    QVector<qint16> raw;
    for (float v : c.samples) raw.append(qint16(std::lround(v * 100)));
    EventList *el = sess.AddEventList(CPAP_FlowRate, EVL_Waveform, 0.01f, 0, 0, 0, c.rateMs);
    el->AddWaveform(c.start, raw.data(), raw.size(), qint64(raw.size() * c.rateMs));
    sess.really_set_first(c.start);
    sess.really_set_last(c.start + qint64(raw.size() * c.rateMs));
}

// SpO2 stored "on change": 96 %, a 5-point dip at 300 s for 30 s.
void addSpo2(Session &sess)
{
    EventList *el = sess.AddEventList(OXI_SPO2, EVL_Event);
    const qint64 t0 = synth::kStart;
    el->AddEvent(t0, 96);
    el->AddEvent(t0 + 300000, 94);
    el->AddEvent(t0 + 302000, 91);
    el->AddEvent(t0 + 332000, 94);
    el->AddEvent(t0 + 334000, 96);
    el->AddEvent(t0 + 900000, 96);
    sess.really_set_first(t0);
    sess.really_set_last(t0 + 900000);
}

int eventCount(Session &sess, ChannelID code)
{
    int n = 0;
    for (EventList *el : sess.eventlist.value(code)) n += int(el->count());
    return n;
}

int apneaCount(Session &sess)
{
    return eventCount(sess, AN_ObstructiveApnea) + eventCount(sess, AN_CentralApnea) + eventCount(sess, AN_Apnea);
}

} // namespace

void SessionAnalysisTests::initTestCase()
{
    if (CPAP_Obstructive == 0) schema::init();
}

void SessionAnalysisTests::testSessionSummaryHonorsActiveAnalysisSettings()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    Profile profile(directory.path(), false);
    const QScopedValueRollback scoped(p_profile, &profile);
    const auto restoreParams = qScopeGuard([previous = activeParams()] { setActiveParams(previous); });
    Machine machine(&profile, 22);
    machine.info.type = MT_CPAP;
    Session session(&machine, 1);
    addFlow(session);
    EventList *leak = session.AddEventList(CPAP_Leak, EVL_Event);
    leak->AddEvent(session.realFirst(), 5);
    leak->AddEvent(session.realLast(), 5);

    AnalysisParams disabled;
    disabled.enabled = false;
    setActiveParams(disabled);
    session.UpdateSummaries();
    QVERIFY(!session.settings.contains(AN_Stamp));

    setActiveParams(AnalysisParams());
    session.UpdateSummaries();
    QVERIFY(SessionStamp::read(&session).flowAnalyzed);
    QCOMPARE(apneaCount(session), 1);
    session.UpdateSummaries();
    QCOMPARE(apneaCount(session), 1);
}

void SessionAnalysisTests::testStageOneWritesFlowChannelsAndStamp()
{
    Machine mach(nullptr, 22);
    mach.info.type = MT_CPAP;
    Session sess(&mach, 1);
    addFlow(sess);
    AnalysisParams params;

    const QList<ChannelID> written = analyzeSession(&sess, params);
    QVERIFY(written.contains(AN_Apnea));
    QCOMPARE(apneaCount(sess), 1);
    QCOMPARE(sess.count(AN_ObstructiveApnea) + sess.count(AN_CentralApnea) + sess.count(AN_Apnea), 1.0f);
    QVERIFY(eventCount(sess, AN_FLScore) > 100);
    QVERIFY(!sess.eventlist.contains(OXI_SPO2));
    QVERIFY(sess.m_availableChannels.contains(AN_FLScore));

    const SessionStamp st = SessionStamp::read(&sess);
    QCOMPARE(st.flowVersion, kAnalysisAlgoVersion);
    QCOMPARE(st.flowHash, params.flowHash());
    QVERIFY(st.flowAnalyzed);
    QCOMPARE(st.flowRateHz, 25.0);
    QVERIFY(st.flScored);
    QVERIFY(st.flowSeconds > 500);
    QVERIFY(st.flBreaths > 100);
    QVERIFY(st.flSum > 0);
    const SessionStamp back = [&] {   // the totals survive the JSON round trip
        Session copy(&mach, 2);
        copy.settings[AN_Stamp] = st.toJson();
        return SessionStamp::read(&copy);
    }();
    QCOMPARE(back.flowSeconds, st.flowSeconds);
    QCOMPARE(back.flBreaths, st.flBreaths);
    QVERIFY(st.glasgowAdapted.breaths > 100);   // the original needs L/min amplitudes; this flow is ±1
    QVERIFY(back.glasgow == st.glasgow);
    QVERIFY(back.glasgowAdapted == st.glasgowAdapted);
    QCOMPARE(back.flLimitedBreaths, st.flLimitedBreaths);
    QCOMPARE(back.unscoreableSeconds, st.unscoreableSeconds);
    QVERIFY(back.flScored);
    QVERIFY(!stageOneNeeded(&sess, params).any());
    QVERIFY(analyzeSession(&sess, params, true).isEmpty());   // up to date: nothing to do

    params.flow.minEventSec = 20;   // the apnea is 16 s: gone under the new parameters
    QVERIFY(stageOneNeeded(&sess, params).flow);
    QVERIFY(!stageOneNeeded(&sess, params).oxi);
    QVERIFY(!analyzeSession(&sess, params, true).isEmpty());
    QCOMPARE(apneaCount(sess), 0);
    QCOMPARE(sess.count(AN_Apnea), 0.0f);
}

void SessionAnalysisTests::testStageOneOximetry()
{
    Machine mach(nullptr, 23);
    mach.info.type = MT_CPAP;
    Session sess(&mach, 1);
    addSpo2(sess);
    analyzeSession(&sess, AnalysisParams());
    QCOMPARE(eventCount(sess, AN_Desaturation), 1);
    EventList *el = sess.eventlist.value(AN_Desaturation).first();
    QCOMPARE(el->data2(0), 5.0f);     // depth
    QVERIFY(el->data(0) >= 28);       // duration, s
    QCOMPARE(sess.count(AN_Desaturation), 1.0f);
}

void SessionAnalysisTests::testStageOneWritesOxiArtifacts()
{
    Machine mach(nullptr, 25);
    mach.info.type = MT_OXIMETER;
    Session sess(&mach, 1);
    EventList *el = sess.AddEventList(OXI_SPO2, EVL_Event);
    const qint64 t0 = synth::kStart;
    el->AddEvent(t0, 96);
    el->AddEvent(t0 + 300000, 91);   // 5 points in a second ...
    el->AddEvent(t0 + 310000, 96);   // ... and back 10 s later: the probe
    el->AddEvent(t0 + 900000, 96);
    sess.really_set_first(t0);
    sess.really_set_last(t0 + 900000);
    analyzeSession(&sess, AnalysisParams());
    QCOMPARE(eventCount(sess, AN_OxiArtifact), 1);
    EventList *a = sess.eventlist.value(AN_OxiArtifact).first();
    QCOMPARE(a->data2(0), float(int(analysis::OxiArtifactReason::FastFall)));
    QCOMPARE(eventCount(sess, AN_Desaturation), 0);
    QVERIFY(analysis::isAnalysisChannel(AN_OxiArtifact));
    QVERIFY(analysis::oximetryChannels().contains(AN_OxiArtifact));
    QCOMPARE(schema::channel[AN_OxiArtifact].label(), QStringLiteral("aAR"));
}

void SessionAnalysisTests::testStageOneSkipsSessionWithoutEvents()
{
    Machine mach(nullptr, 24);
    mach.info.type = MT_CPAP;
    Session sess(&mach, 1);
    QVERIFY(analyzeSession(&sess, AnalysisParams()).isEmpty());
    QVERIFY(!sess.settings.contains(AN_Stamp));
}

void SessionAnalysisTests::testStageOneOffDoesNothing()
{
    Machine mach(nullptr, 25);
    mach.info.type = MT_CPAP;
    Session sess(&mach, 1);
    addFlow(sess);
    AnalysisParams off;
    off.enabled = false;
    QVERIFY(analyzeSession(&sess, off).isEmpty());
    QCOMPARE(apneaCount(sess), 0);
}
