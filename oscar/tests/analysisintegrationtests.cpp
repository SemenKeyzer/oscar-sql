/* Sleep Analysis Integration Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "analysisintegrationtests.h"

#include <QScopeGuard>
#include "SleepLib/manual_scoring.h"
#include "database/manual_scoring_repository.h"
#include "daily.h"
#include "analysismark.h"
#include "overviewpresets.h"
#include "Graphs/gLineChart.h"
#include "Graphs/gGraph.h"
#include "Graphs/gDesatFill.h"
#include "SleepLib/analysis/signal_filter.h"
#include <QKeyEvent>
#include "Graphs/gGraphView.h"

#include <QApplication>
#include <QTreeWidget>
#include <QCoreApplication>
#include <QFile>
#include <QRegularExpression>
#include <QSqlRecord>
#include <QSignalSpy>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <cmath>

#include "SleepLib/analysis/analysis_channels.h"
#include "SleepLib/analysis/analysis_service.h"
#include "SleepLib/analysis/day_analysis.h"
#include "SleepLib/analysis/session_analysis.h"
#include "SleepLib/appsettings.h"
#include "SleepLib/day.h"
#include "SleepLib/machine.h"
#include "SleepLib/preferences.h"
#include "SleepLib/profiles.h"
#include "SleepLib/manual_scoring.h"
#include "SleepLib/schema.h"
#include "database/manual_scoring_repository.h"
#include "database/daily_summary_repository.h"
#include "scoringmenus.h"
#include "SleepLib/session.h"
#include "Graphs/gFlagsLine.h"
#include "database/analysis_daily_repository.h"
#include "database/database_manager.h"
#include "database/database_schema.h"
#include "database/preferences_repository.h"
#include "database/profile_repository.h"
#include "database/session_channels_repository.h"
#include "database/session_settings_repository.h"
#include "statistics.h"
#include "doctorreport.h"
#include "glossary.h"
#include "helptips.h"
#include "nightsummary.h"
#include "pdfreportoptions.h"
#include "pdfreportwriter.h"
#include "tests/analysis_synth.h"

using namespace analysis;

namespace {

const QString kProfileName = QStringLiteral("Analysis Tester");

qint64 insertRow(const QString &sql, const QVariantList &values)
{
    QSqlQuery q(DatabaseManager::instance().database());
    q.prepare(sql);
    for (const QVariant &v : values) q.addBindValue(v);
    return q.exec() ? q.lastInsertId().toLongLong() : 0;
}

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

void AnalysisIntegrationTests::initTestCase()
{
    // QtSql needs an application object; other suites delete theirs in cleanupTestCase().
    if (QCoreApplication::instance() == nullptr) {
        static int argc = 1;
        static char appName[] = "test";
        static char *argv[] = { appName, nullptr };
        m_app = new QApplication(argc, argv);   // the Statistics draw pixmaps
    }
    if (DatabaseManager::instance().isOpen()) DatabaseManager::instance().close();

    m_tempDir = new QTemporaryDir(QDir::tempPath() + QStringLiteral("/oscar-analysistests-XXXXXX"));
    QVERIFY(m_tempDir->isValid());
    m_previousAppData = GetAppData();
    SetAppData(m_tempDir->path());
    p_profile = nullptr;
    p_pref = new Preferences(QStringLiteral("Preferences"));
    p_pref->Open();
    AppSetting = new AppWideSetting(p_pref);
    QVERIFY(DatabaseManager::instance().initialize(m_tempDir->path() + QStringLiteral("/oscar.db")));
    if (CPAP_Obstructive == 0) schema::init();
    Profiles::Scan();
    const QString profileDir = m_tempDir->path() + QStringLiteral("/Profiles/") + kProfileName;
    p_profile = Profiles::Create(kProfileName, &profileDir);
    QVERIFY(p_profile != nullptr);
    m_profileId = ProfileRepository().findByUsername(kProfileName).id;
    QVERIFY(m_profileId > 0);
    p_profile->setDatabaseId(m_profileId);
    p_profile->analysis->setShown(true);   // these tests read the analysis as the pages show it
    m_machineRow = insertRow(QStringLiteral("INSERT INTO machines (profile_id, machine_id, loader_name, machine_type, serial_number) "
                                            "VALUES (?, 3001, 'Test', ?, 'AN1')"), { m_profileId, int(MT_CPAP) });
    QVERIFY(m_machineRow > 0);
    setActiveParams(AnalysisParams());
}

void AnalysisIntegrationTests::cleanupTestCase()
{
    Profiles::profiles.clear();
    delete p_profile;
    p_profile = nullptr;
    delete AppSetting;
    AppSetting = nullptr;
    delete p_pref;
    p_pref = nullptr;
    DatabaseManager::instance().close();
    SetAppData(m_previousAppData);
    delete m_tempDir;
    m_tempDir = nullptr;
    delete m_app;
    m_app = nullptr;
}

void AnalysisIntegrationTests::testAnalysisChannelsAreComputed()
{
    QList<ChannelID> all = flowChannels() + hypopneaChannels() + oximetryChannels();
    all << AN_Stamp;
    QCOMPARE(all.size(), 22);   // + aAR, the oximeter artefacts
    // labelled like every analysis figure (aOA, aCA, ...): the doctor read "GI" as the device's
    QCOMPARE(schema::channel[AN_GlasgowIndex].label(), QStringLiteral("aGI"));
    QCOMPARE(schema::channel[AN_GlasgowAdapted].label(), QStringLiteral("aGIa"));
    for (ChannelID code : all) {
        const schema::Channel &ch = schema::channel[code];
        QVERIFY2(!schema::channel[code].isNull() && ch.id() == code, qPrintable(QString::number(code, 16)));
        QVERIFY2(ch.isComputed(), qPrintable(QString::number(code, 16)));
        QVERIFY(isAnalysisChannel(code));
    }
    QCOMPARE(schema::channel[AN_Desaturation].machtype(), MT_OXIMETER);
    QCOMPARE(schema::channel[AN_ObstructiveApnea].machtype(), MT_CPAP);
    QVERIFY(!schema::channel[CPAP_Obstructive].isComputed());
    QVERIFY(!isAnalysisChannel(CPAP_Obstructive));
    // candidates and unscoreable time are hidden until the user asks for them
    QVERIFY(!schema::channel[AN_FlowReduction].enabled());
    QVERIFY(!schema::channel[AN_Unscoreable].enabled());
    QVERIFY(schema::channel[AN_ObstructiveApnea].enabled());
}

// The analysis must never change what OSCAR believes the device reports (the OH/CH
// capability and the NULL-versus-0 summary columns depend on it).
void AnalysisIntegrationTests::testComputedChannelsAreNotReportedByDevice()
{
    Machine mach(nullptr, 21);
    Session sess(&mach, 1);
    sess.AddEventList(AN_ObstructiveHypopnea, EVL_Event)->AddEvent(1000, 12);
    sess.AddEventList(AN_CentralHypopnea, EVL_Event)->AddEvent(2000, 12);
    sess.m_cnt[AN_ObstructiveApnea] = 4;
    mach.noteReportedChannels(&sess);
    QVERIFY(!mach.hasReportedEvents(AN_ObstructiveHypopnea));
    QVERIFY(!mach.hasReportedEvents(AN_ObstructiveApnea));
    QVERIFY(!mach.reportsHypopneaMechanism());
}

void AnalysisIntegrationTests::testAnalysisChannelsAreNotInAhi()
{
    for (ChannelID code : flowChannels() + hypopneaChannels()) {
        QVERIFY(!ahiChannels.contains(code));
        QVERIFY(!cahiChannels.contains(code));
    }
}

void AnalysisIntegrationTests::testStageOneWritesFlowChannelsAndStamp()
{
    Machine mach(p_profile, 22);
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

void AnalysisIntegrationTests::testStageOneOximetry()
{
    Machine mach(p_profile, 23);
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

// Stage 1 writes the oximeter's artefacts as an analysis span channel, "aAR".
void AnalysisIntegrationTests::testStageOneWritesOxiArtifacts()
{
    Machine mach(p_profile, 25);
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

// A night with only an oximeter: «Артефакт» and «Не артефакт» are kept on the oximeter's session,
// reach the day's analysis, and change its inputs so that it is redone.
void AnalysisIntegrationTests::testOverridesOnOximeterOnlyNight()
{
    Machine mach(p_profile, 26);
    mach.info.type = MT_OXIMETER;
    Session *sess = new Session(&mach, 7);
    EventList *el = sess->AddEventList(OXI_SPO2, EVL_Event);
    el->AddEvent(synth::kStart, 96);
    el->AddEvent(synth::kStart + 900000, 96);
    sess->really_set_first(synth::kStart);
    sess->really_set_last(synth::kStart + 900000);
    Day day;
    day.setDate(QDate(2026, 3, 3));
    day.addSession(sess);
    QVERIFY(ManualScoring::isStretchSession(sess));

    const AnalysisParams params;
    const QString before = dayInputsHash(&day, params);
    ManualScoring::Edit e;
    e.kind = ManualScoring::Kind::Exclude;
    e.startMs = synth::kStart + 100000;
    e.endMs = synth::kStart + 200000;
    QVERIFY(ManualScoring::addEdit(sess, e));
    e.kind = ManualScoring::Kind::Keep;
    e.startMs = synth::kStart + 400000;
    e.endMs = synth::kStart + 500000;
    QVERIFY(ManualScoring::addEdit(sess, e));

    // desaturations scored by hand on SpO2 (doctor 2026-10-23): the night is scored again
    const QString beforeDesat = dayInputsHash(&day, params);
    e.kind = ManualScoring::Kind::Desat;
    e.startMs = synth::kStart + 600000;
    e.endMs = synth::kStart + 640000;
    QVERIFY(ManualScoring::addEdit(sess, e));
    e.kind = ManualScoring::Kind::RemoveDesat;
    e.startMs = e.endMs = synth::kStart + 700000;
    QVERIFY(ManualScoring::addEdit(sess, e));

    const OxiOverrides o = ManualScoring::oximetryOverrides(&day);
    QCOMPARE(o.exclude.size(), 1);
    QCOMPARE(o.keep.size(), 1);
    QCOMPARE(o.addDesat.size(), 1);
    QCOMPARE(o.addDesat.first().start, synth::kStart + 600000);
    QCOMPARE(o.removeDesat, QVector<qint64>({ synth::kStart + 700000 }));
    QVERIFY(dayInputsHash(&day, params) != beforeDesat);
    QVERIFY(dayInputsHash(&day, params) != before);
    ManualScoringRepository::removeAllForSession(ManualScoring::keyOf(sess));
}

void AnalysisIntegrationTests::testStageOneSkipsSessionWithoutEvents()
{
    Machine mach(p_profile, 24);
    mach.info.type = MT_CPAP;
    Session sess(&mach, 1);
    QVERIFY(analyzeSession(&sess, AnalysisParams()).isEmpty());
    QVERIFY(!sess.settings.contains(AN_Stamp));
}

void AnalysisIntegrationTests::testStageOneOffDoesNothing()
{
    Machine mach(p_profile, 25);
    mach.info.type = MT_CPAP;
    Session sess(&mach, 1);
    addFlow(sess);
    AnalysisParams off;
    off.enabled = false;
    QVERIFY(analyzeSession(&sess, off).isEmpty());
    QCOMPARE(apneaCount(sess), 0);
}

void AnalysisIntegrationTests::testStoreChannelEventsLeavesWaveform()
{
    Machine mach(p_profile, 26);
    mach.info.type = MT_CPAP;
    mach.setDatabaseId(m_machineRow);
    Session sess(&mach, 41);
    addFlow(sess);
    sess.setSessionRowId(insertRow(QStringLiteral("INSERT INTO sessions (session_id, machine_id, start_time, end_time, duration) "
                                                  "VALUES (41, ?, ?, ?, 600)"), { m_machineRow, sess.first(), sess.last() }));
    QVERIFY(sess.sessionRowId() > 0);
    analyzeSession(&sess, AnalysisParams());
    QVERIFY(sess.StoreEventsToDatabase());
    const int samples = int(sess.eventlist.value(CPAP_FlowRate).first()->count());

    // re-analysed with stricter parameters: only the analysis channels are rewritten
    AnalysisParams strict;
    strict.flow.minEventSec = 20;
    const QList<ChannelID> written = analyzeSession(&sess, strict, true);
    QVERIFY(sess.StoreChannelEvents(written));

    Session fresh(&mach, 41);
    fresh.setSessionRowId(sess.sessionRowId());
    QVERIFY(fresh.LoadEventsFromDatabase());
    QCOMPARE(int(fresh.eventlist.value(CPAP_FlowRate).first()->count()), samples);
    QCOMPARE(apneaCount(fresh), 0);
    QVERIFY(eventCount(fresh, AN_FLScore) > 100);
    QCOMPARE(SessionChannelsRepository().findByChannel(sess.sessionRowId(), AN_Apnea).id, qint64(0));
    QVERIFY(SessionChannelsRepository().findByChannel(sess.sessionRowId(), AN_FLScore).id > 0);
}

void AnalysisIntegrationTests::testPartialSessionIsNeverStoredInFull()
{
    Machine mach(p_profile, 27);
    mach.info.type = MT_CPAP;
    mach.setDatabaseId(m_machineRow);
    Session sess(&mach, 42);
    addFlow(sess);
    sess.setSessionRowId(insertRow(QStringLiteral("INSERT INTO sessions (session_id, machine_id, start_time, end_time, duration) "
                                                  "VALUES (42, ?, ?, ?, 600)"), { m_machineRow, sess.first(), sess.last() }));
    analyzeSession(&sess, AnalysisParams());
    QVERIFY(sess.StoreEventsToDatabase());

    Session partial(&mach, 42);
    partial.setSessionRowId(sess.sessionRowId());
    QVERIFY(partial.LoadEventsFromDatabase(QSet<ChannelID> { AN_Apnea, AN_FlowReduction }));
    QVERIFY(partial.partialEvents());
    QVERIFY(!partial.eventlist.contains(CPAP_FlowRate));
    QCOMPARE(apneaCount(partial), 1);
    QVERIFY(!partial.StoreEventsToDatabase());   // would delete the waveform

    QVERIFY(partial.OpenEvents());                // a full load replaces the partial one
    QVERIFY(!partial.partialEvents());
    QVERIFY(partial.eventlist.contains(CPAP_FlowRate));
    QCOMPARE(apneaCount(partial), 1);
}

void AnalysisIntegrationTests::testStampIsStoredAsText()
{
    Machine mach(p_profile, 28);
    mach.info.type = MT_CPAP;
    mach.setDatabaseId(m_machineRow);
    Session sess(&mach, 43);
    addSpo2(sess);
    sess.setSessionRowId(insertRow(QStringLiteral("INSERT INTO sessions (session_id, machine_id, start_time, end_time, duration) "
                                                  "VALUES (43, ?, ?, ?, 900)"), { m_machineRow, sess.first(), sess.last() }));
    analyzeSession(&sess, AnalysisParams());
    QVERIFY(sess.StoreSetting(AN_Stamp));
    const SessionSettingData row = SessionSettingsRepository().findBySetting(sess.sessionRowId(), AN_Stamp);
    QCOMPARE(row.dataType, QString("text"));
    QCOMPARE(row.jsonValue, SessionStamp::read(&sess).toJson());
    QVERIFY(sess.StoreSetting(AN_Stamp));   // again: an update, not a second row
    QCOMPARE(SessionSettingsRepository().findBySession(sess.sessionRowId()).size(), 1);
}

namespace {

AnalysisDailyData sampleDay(qint64 profileId, const QDate &date)
{
    AnalysisDailyData d;
    d.profileId = profileId;
    d.date = date;
    d.algoVersion = kAnalysisAlgoVersion;
    d.paramsHash = QStringLiteral("0123456789abcdef");
    d.inputsHash = QStringLiteral("fedcba9876543210");
    d.hasFlow = true;
    d.flowSeconds = 25200;
    d.flowRateHz = 25;
    d.nObstructiveApnea = 7;
    d.nCentralApnea = 3;
    d.nHypopneaAasm3 = 11;
    d.flSum = 123.5;
    d.hasFlRuns = true;
    d.flLimitedBreaths = 210;
    d.flLongestSeconds = 840;
    d.glasgow.breaths = 6000;
    for (int k = 0; k < GiComponentCount; ++k) d.glasgow.flagged[k] = 100 + k;
    d.glasgowAdapted.breaths = 5900;
    d.glasgowAdapted.flagged[GiFlatTop] = 450;
    d.hypopneaRule = int(HypopneaRule::Aasm3);
    d.hasOximetry = true;
    d.oxiSeconds = 24000;
    d.oxiScope = QStringLiteral("night");
    d.hasCpap = true;
    d.nDesat3 = 12;
    d.spo2Hist = QVector<int>(51, 0);
    d.spo2Hist[46] = 20000;
    d.spo2Hist[40] = 4000;
    d.spo2Nadir = 84;
    d.linkedDesatArea = 310.5;
    return d;
}

bool isNull(qint64 profileId, const QDate &date, const char *column)
{
    QSqlQuery q(DatabaseManager::instance().database());
    q.prepare(QStringLiteral("SELECT %1 IS NULL FROM analysis_daily WHERE profile_id = ? AND date = ?").arg(column));
    q.addBindValue(profileId);
    q.addBindValue(date.toString(Qt::ISODate));
    return q.exec() && q.next() && q.value(0).toBool();
}

} // namespace

void AnalysisIntegrationTests::testDailyRowRoundTrip()
{
    AnalysisDailyRepository repo;
    const QDate date(2026, 3, 1);
    QVERIFY(repo.upsert(sampleDay(m_profileId, date)));

    const AnalysisDailyData d = repo.find(m_profileId, date);
    QVERIFY(d.id > 0);
    QCOMPARE(d.date, date);
    QCOMPARE(d.algoVersion, kAnalysisAlgoVersion);
    QCOMPARE(d.inputsHash, QStringLiteral("fedcba9876543210"));
    QVERIFY(d.computedAt.isValid());
    QVERIFY(d.hasFlow);
    QCOMPARE(d.flowSeconds, 25200);
    QCOMPARE(d.nObstructiveApnea, 7);
    QCOMPARE(d.nHypopneaAasm3, 11);
    QCOMPARE(d.flSum, 123.5);
    QVERIFY(d.hasOximetry);
    QCOMPARE(d.oxiScope, QStringLiteral("night"));
    QCOMPARE(d.spo2Hist.size(), 51);
    QCOMPARE(d.spo2Hist[46], 20000);
    QCOMPARE(d.linkedDesatArea, 310.5);
    QCOMPARE(d.flLimitedBreaths, 210);
    QCOMPARE(d.flLongestSeconds, 840);
    QVERIFY(d.glasgow == sampleDay(m_profileId, date).glasgow);
    QVERIFY(d.glasgowAdapted == sampleDay(m_profileId, date).glasgowAdapted);

    // groups that do not apply are NULL, not 0
    QVERIFY(!d.hasComparison);
    QVERIFY(!d.hasPulse);
    QVERIFY(!d.hasOffsetHint);
    QVERIFY(isNull(m_profileId, date, "cmp_matched"));
    QVERIFY(isNull(m_profileId, date, "pulse_hist"));
    QVERIFY(isNull(m_profileId, date, "oxi_offset_hint_ms"));
    QVERIFY(!isNull(m_profileId, date, "flow_s"));

    // a day without oximetry keeps its flow and has no oximetry columns
    AnalysisDailyData flowOnly = sampleDay(m_profileId, date.addDays(1));
    flowOnly.hasOximetry = false;
    QVERIFY(repo.upsert(flowOnly));
    QVERIFY(!repo.find(m_profileId, date.addDays(1)).hasOximetry);
    QVERIFY(isNull(m_profileId, date.addDays(1), "n_desat3"));
    QVERIFY(isNull(m_profileId, date.addDays(1), "linked_desat_area"));

    QVERIFY(repo.removeRange(m_profileId, date, date.addDays(1)));
}

void AnalysisIntegrationTests::testDailyRowReplacesSameDay()
{
    AnalysisDailyRepository repo;
    const QDate date(2026, 3, 10);
    QVERIFY(repo.upsert(sampleDay(m_profileId, date)));
    AnalysisDailyData again = sampleDay(m_profileId, date);
    again.nObstructiveApnea = 2;
    again.inputsHash = QStringLiteral("1111111111111111");
    QVERIFY(repo.upsert(again));

    const QList<AnalysisDailyData> rows = repo.findRange(m_profileId, date, date);
    QCOMPARE(rows.size(), 1);
    QCOMPARE(rows.first().nObstructiveApnea, 2);
    QCOMPARE(rows.first().inputsHash, QStringLiteral("1111111111111111"));
    QVERIFY(repo.remove(m_profileId, date));
    QCOMPARE(repo.find(m_profileId, date).id, qint64(0));
}

void AnalysisIntegrationTests::testDailyRowRangeAndRemove()
{
    AnalysisDailyRepository repo;
    const QDate first(2026, 4, 1);
    for (int i = 3; i >= 0; --i) QVERIFY(repo.upsert(sampleDay(m_profileId, first.addDays(i))));

    QList<AnalysisDailyData> rows = repo.findRange(m_profileId, first, first.addDays(3));
    QCOMPARE(rows.size(), 4);
    for (int i = 0; i < rows.size(); ++i) QCOMPARE(rows[i].date, first.addDays(i));

    QVERIFY(repo.removeRange(m_profileId, first.addDays(1), first.addDays(2)));
    rows = repo.findRange(m_profileId, first, first.addDays(3));
    QCOMPARE(rows.size(), 2);
    QCOMPARE(rows[0].date, first);
    QCOMPARE(rows[1].date, first.addDays(3));
    QCOMPARE(repo.findRange(m_profileId + 1, first, first.addDays(3)).size(), 0);
    QVERIFY(repo.removeRange(m_profileId, first, first.addDays(3)));
}

void AnalysisIntegrationTests::testMigrationAddsAnalysisDaily()
{
    QSqlDatabase db = DatabaseManager::instance().database();
    QCOMPARE(DatabaseSchema::getSchemaVersion(db), DatabaseSchema::CURRENT_SCHEMA_VERSION);

    // back to a v19 database, then upgrade
    QSqlQuery q(db);
    QVERIFY(q.exec(QStringLiteral("DROP TABLE analysis_daily")));
    QVERIFY(q.exec(QStringLiteral("UPDATE schema_version SET version = 19")));
    QVERIFY(!db.tables().contains(QStringLiteral("analysis_daily")));

    QVERIFY(DatabaseSchema::upgradeSchema(db, 19));
    QCOMPARE(DatabaseSchema::getSchemaVersion(db), DatabaseSchema::CURRENT_SCHEMA_VERSION);
    QVERIFY(db.tables().contains(QStringLiteral("analysis_daily")));
    QVERIFY(AnalysisDailyRepository().upsert(sampleDay(m_profileId, QDate(2026, 5, 1))));
    QVERIFY(AnalysisDailyRepository().remove(m_profileId, QDate(2026, 5, 1)));
}

namespace {

const QDate kNightDate(2023, 11, 14);   // synth::kStart's night

// A CPAP session whose flow falls to 40 % for six breaths at about 400 s: a hypopnea
// candidate with a 60 % reduction.
Session *hypopneaSession(Machine *mach, SessionID id, qint64 machineRow)
{
    Session *sess = new Session(mach, id);
    const FlowChunk c = synth::breathSequence(25, [] {
        QVector<synth::SynthBreath> seq = synth::repeat(100, synth::SynthBreath());
        seq += synth::repeat(6, synth::SynthBreath { 4, 0.4, synth::sineShape });
        seq += synth::repeat(60, synth::SynthBreath());
        return seq;
    }());
    QVector<qint16> raw;
    for (float v : c.samples) raw.append(qint16(std::lround(v * 100)));
    EventList *el = sess->AddEventList(CPAP_FlowRate, EVL_Waveform, 0.01f, 0, 0, 0, c.rateMs);
    el->AddWaveform(c.start, raw.data(), raw.size(), qint64(raw.size() * c.rateMs));
    sess->really_set_first(c.start);
    sess->really_set_last(c.start + qint64(raw.size() * c.rateMs));
    sess->setSessionRowId(insertRow(QStringLiteral("INSERT INTO sessions (session_id, machine_id, start_time, end_time, duration) "
                                                   "VALUES (?, ?, ?, ?, 664)"), { id, machineRow, sess->first(), sess->last() }));
    return sess;
}

// An oximetry session: SpO2 96 %, down to 92 % from 425 s to 445 s.
Session *oximetrySession(Machine *mach, SessionID id, qint64 machineRow)
{
    Session *sess = new Session(mach, id);
    EventList *el = sess->AddEventList(OXI_SPO2, EVL_Event);
    const qint64 t0 = synth::kStart;
    el->AddEvent(t0, 96);
    el->AddEvent(t0 + 425000, 94);
    el->AddEvent(t0 + 428000, 92);
    el->AddEvent(t0 + 445000, 94);
    el->AddEvent(t0 + 448000, 96);
    el->AddEvent(t0 + 900000, 96);
    sess->really_set_first(t0);
    sess->really_set_last(t0 + 900000);
    sess->setSessionRowId(insertRow(QStringLiteral("INSERT INTO sessions (session_id, machine_id, start_time, end_time, duration) "
                                                   "VALUES (?, ?, ?, ?, 900)"), { id, machineRow, sess->first(), sess->last() }));
    return sess;
}

int hypopneaCount(Session &sess)
{
    return eventCount(sess, AN_Hypopnea) + eventCount(sess, AN_ObstructiveHypopnea) + eventCount(sess, AN_CentralHypopnea);
}

} // namespace

void AnalysisIntegrationTests::testDayAnalysisScoresAndStores()
{
    const qint64 oxiRow = insertRow(QStringLiteral("INSERT INTO machines (profile_id, machine_id, loader_name, machine_type, serial_number) "
                                                   "VALUES (?, 3002, 'TestOxi', ?, 'OX1')"), { m_profileId, int(MT_OXIMETER) });
    QVERIFY(oxiRow > 0);
    Machine cpap(p_profile, 40);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Machine oxi(p_profile, 41);
    oxi.info.type = MT_OXIMETER;
    oxi.setDatabaseId(oxiRow);
    Day day;
    day.setDate(kNightDate);
    Session *cs = hypopneaSession(&cpap, 60, m_machineRow);
    Session *os = oximetrySession(&oxi, 61, oxiRow);
    day.addSession(cs);
    day.addSession(os);

    AnalysisParams params;
    AnalysisDailyRepository repo;
    QVERIFY(dayOutdated(&day, params, repo.find(m_profileId, kNightDate)));

    DayAnalysis a = analyzeDay(&day, params);
    QVERIFY(a.scored);
    QVERIFY(a.stored);
    QVERIFY(!stageOneNeeded(cs, params).any());   // stage 1 ran first ...
    QVERIFY(!stageOneNeeded(os, params).any());
    QVERIFY(!SessionSettingsRepository().findBySetting(cs->sessionRowId(), AN_Stamp).jsonValue.isEmpty());   // ... and was stored
    QCOMPARE(hypopneaCount(*cs), 1);
    QCOMPARE(eventCount(*cs, AN_Desaturation), 0);   // oximetry channels go to the oximeter's session
    QCOMPARE(eventCount(*os, AN_Desaturation), 1);

    AnalysisDailyData row = repo.find(m_profileId, kNightDate);
    QVERIFY(row.id > 0);
    QVERIFY(row.hasFlow);
    QVERIFY(row.flowSeconds > 500);
    QCOMPARE(row.nObstructiveHypopnea + row.nCentralHypopnea + row.nHypopnea, 1);
    QCOMPARE(row.nHypopneaAasm3, 1);
    QCOMPARE(row.nUnconfirmable, 0);
    QVERIFY(row.hasOximetry);
    QVERIFY(row.hasCpap);
    QCOMPARE(row.nDesat3, 1);
    QCOMPARE(row.oxiScope, QStringLiteral("night"));
    QVERIFY(row.hasComparison);
    QCOMPARE(row.cmpAnalysisOnly, 1);   // the device scored nothing
    QCOMPARE(row.inputsHash, dayInputsHash(&day, params));
    QCOMPARE(row.paramsHash, params.dayHash());

    // the hypopnea channel went to the database without the waveform
    {
        Session stored(&cpap, 60);
        stored.setSessionRowId(cs->sessionRowId());
        QVERIFY(stored.LoadEventsFromDatabase(QSet<ChannelID> { AN_Hypopnea, AN_ObstructiveHypopnea, AN_CentralHypopnea }));
        QCOMPARE(hypopneaCount(stored), 1);
    }

    // current: nothing to do
    QVERIFY(!dayOutdated(&day, params, row));
    a = analyzeDay(&day, params);
    QVERIFY(a.upToDate);
    QVERIFY(!a.scored);

    // The oximeter's clock is corrected by 2 minutes: the desaturation no longer follows
    // the reduction, and AASM 3 % no longer confirms it.
    oxi.rebuildCorrections({ TimeCorrectionRow { kNightDate, QDate(), QStringLiteral("offset"), 120000, 0, 0.0 } });
    QCOMPARE(os->correctionMs(), qint64(120000));
    QVERIFY(dayOutdated(&day, params, repo.find(m_profileId, kNightDate)));
    a = analyzeDay(&day, params);
    QVERIFY(a.scored);
    QCOMPARE(hypopneaCount(*cs), 0);
    row = repo.find(m_profileId, kNightDate);
    QCOMPARE(row.nHypopneaAasm3, 0);
    QCOMPARE(row.nHypopneaFlow, 1);
    QVERIFY(row.hasOximetry);

    // ... Flow only does
    params.day.rule = HypopneaRule::FlowOnly;
    QVERIFY(dayOutdated(&day, params, row));
    QVERIFY(analyzeDay(&day, params).stored);
    QCOMPARE(hypopneaCount(*cs), 1);
    QCOMPARE(repo.find(m_profileId, kNightDate).hypopneaRule, int(HypopneaRule::FlowOnly));

    // a disabled session leaves the day
    os->setEnabled(false);
    QCOMPARE(analysableSessions(&day).size(), 1);
    QVERIFY(dayOutdated(&day, params, repo.find(m_profileId, kNightDate)));
    QVERIFY(analyzeDay(&day, params).stored);
    QVERIFY(!repo.find(m_profileId, kNightDate).hasOximetry);

    // switched off: nothing at all
    params.enabled = false;
    QVERIFY(!dayOutdated(&day, params, AnalysisDailyData()));
    QVERIFY(!analyzeDay(&day, params).scored);
    QVERIFY(repo.remove(m_profileId, kNightDate));
}

void AnalysisIntegrationTests::testDayAnalysisLoadsOnlyWhatItNeeds()
{
    Machine cpap(p_profile, 42);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    day.setDate(kNightDate.addDays(1));
    Session *cs = hypopneaSession(&cpap, 62, m_machineRow);
    cs->AddEventList(CPAP_Obstructive, EVL_Event)->AddEvent(synth::kStart + 200000, 12);
    day.addSession(cs);

    // stage 1 at import, then the events are put away
    AnalysisParams params;
    analyzeSession(cs, params);
    const QString loadedHash = dayInputsHash(&day, params);
    QVERIFY(cs->StoreEventsToDatabase());
    cs->TrashEvents();
    QVERIFY(cs->eventlist.isEmpty());
    QCOMPARE(dayInputsHash(&day, params), loadedHash);   // whatever is in memory

    // Day scoring needs only event channels: it loads those, and puts them away again.
    const DayAnalysis a = analyzeDay(&day, params);
    QVERIFY(a.stored);
    QVERIFY(a.result.hasFlow);
    QVERIFY(!a.result.hasOximetry);
    QCOMPARE(a.result.hypopneas.size(), 1);   // without an oximeter, by flow only
    QCOMPARE(a.result.unconfirmable, 1);
    QCOMPARE(a.result.deviceEvents.size(), 1);   // the device's apnea was loaded too
    QCOMPARE(a.result.match.deviceOnly.size(), 1);
    QVERIFY(cs->eventlist.isEmpty());
    QVERIFY(!cs->partialEvents());

    // the waveform is still there, and the hypopnea joined it
    QVERIFY(cs->OpenEvents());
    QVERIFY(cs->eventlist.contains(CPAP_FlowRate));
    QCOMPARE(hypopneaCount(*cs), 1);
    cs->TrashEvents();

    // scoring for display loads and releases the same way, and stores nothing
    QVERIFY(AnalysisDailyRepository().remove(m_profileId, day.date()));
    const DayResult r = scoreStoredDay(&day, params);
    QCOMPARE(r.hypopneas.size(), 1);
    QVERIFY(cs->eventlist.isEmpty());
    QCOMPARE(AnalysisDailyRepository().find(m_profileId, day.date()).id, qint64(0));
}

void AnalysisIntegrationTests::testAnalysisSettingsRoundTrip()
{
    AnalysisSettings *settings = p_profile->analysis;
    QVERIFY(settings != nullptr);
    settings->resetToDefaults();
    const AnalysisParams defaults;
    AnalysisParams p = settings->params();
    QCOMPARE(p.enabled, defaults.enabled);
    QCOMPARE(p.flowHash(), defaults.flowHash());
    QCOMPARE(p.oxiHash(), defaults.oxiHash());
    QCOMPARE(p.dayHash(), defaults.dayHash());

    p.enabled = false;
    p.day.rule = HypopneaRule::Cms4;
    p.day.limitOxiToCpap = true;
    p.day.linkWindowSec = 45;
    p.flow.classifyApneas = false;
    p.flow.flThreshold = 0.6;
    p.oxi.zoneMinDesats = 4;
    p.oxi.tachyBpm = 110;
    settings->setParams(p);
    const AnalysisParams back = settings->params();
    QCOMPARE(back.enabled, true);   // no switch any more: always analysed (doctor 2026-10-16)
    QVERIFY(back.day.rule == HypopneaRule::Cms4);
    QCOMPARE(back.oxi.zoneMinDesats, 4);
    QCOMPARE(back.flowHash(), p.flowHash());
    QCOMPARE(back.oxiHash(), p.oxiHash());
    QCOMPARE(back.dayHash(), p.dayHash());

    // a rule number from elsewhere falls back on Auto
    p_profile->Set(STR_AN_HypopneaRule, 9);
    QVERIFY(settings->params().day.rule == HypopneaRule::Auto);

    QCOMPARE(settings->spo2Thresholds(), AnalysisSettings::defaultSpo2Thresholds());
    settings->setSpo2Thresholds({ 88, 92, 92, 40, 80, 85, 90, 94, 95 });
    QCOMPARE(settings->spo2Thresholds(), QList<double>({ 95, 94, 92, 90, 88, 85 }));   // sorted, deduplicated, at most six
    p_profile->Set(STR_AN_Spo2Thresholds, QStringLiteral("x, 120"));
    QCOMPARE(settings->spo2Thresholds(), AnalysisSettings::defaultSpo2Thresholds());

    settings->resetToDefaults();
    QCOMPARE(settings->params().dayHash(), defaults.dayHash());
    QVERIFY(settings->enabled());
}

void AnalysisIntegrationTests::testAnalysisServiceKeepsDaysCurrent()
{
    Machine cpap(p_profile, 43);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    const QDate date = kNightDate.addDays(5);
    Day *day = p_profile->addDay(date);
    day->OpenSummary();   // the session below is built here, not loaded
    Session *cs = hypopneaSession(&cpap, 63, m_machineRow);
    analyzeSession(cs, AnalysisParams());   // stage 1, as at import
    day->addSession(cs);

    p_profile->analysis->resetToDefaults();
    AnalysisService service;
    service.reloadSettings();
    QSignalSpy changed(&service, &AnalysisService::daysChanged);

    // a new day with stage 1 done: pending, and cheap to bring up to date
    QCOMPARE(service.pendingDays(), QList<QDate>({ date }));
    QCOMPARE(service.updateDays(service.pendingDays()), 1);
    QVERIFY(!cs->partialEvents());   // its events were all in memory: nothing was loaded
    QVERIFY(cs->eventlist.contains(CPAP_FlowRate));
    QCOMPARE(changed.count(), 1);
    QVERIFY(service.row(date).id > 0);
    QCOMPARE(service.rows(date, date).size(), 1);
    QVERIFY(service.pendingDays().isEmpty());
    QVERIFY(service.outdatedDays().isEmpty());

    // new flow parameters: stage 1 is outdated, which waits for the user or the Daily view
    AnalysisParams strict;
    strict.flow.minEventSec = 20;
    p_profile->analysis->setParams(strict);
    service.reloadSettings();
    QCOMPARE(activeParams().flow.minEventSec, 20.0);   // handed on to the loaders
    QVERIFY(service.pendingDays().isEmpty());
    QCOMPARE(service.outdatedCount(), 1);
    QCOMPARE(service.outdatedDays(), QList<QDate>({ date }));
    QCOMPARE(service.updateDays({ date }, [](int, int) { return false; }), 0);   // cancelled
    QCOMPARE(service.outdatedCount(), 1);
    QCOMPARE(service.updateDays(service.outdatedDays()), 1);
    QCOMPARE(service.outdatedCount(), 0);
    QVERIFY(service.outdatedDays().isEmpty());

    // the day for display
    const DayResult r = service.dayResult(day);
    QVERIFY(r.hasFlow);
    QCOMPARE(r.hypopneas.size(), 1);

    // the day's only session switched off: its row goes
    cs->setEnabled(false);
    QCOMPARE(service.pendingDays(), QList<QDate>({ date }));
    QCOMPARE(service.updateDays(service.pendingDays()), 1);
    QCOMPARE(service.row(date).id, qint64(0));
    QCOMPARE(AnalysisDailyRepository().find(m_profileId, date).id, qint64(0));
    QVERIFY(service.pendingDays().isEmpty());

    // a profile saved with the old switch off is analysed all the same
    AnalysisParams off;
    off.enabled = false;
    p_profile->analysis->setParams(off);
    service.reloadSettings();
    QVERIFY(service.params().enabled);

    p_profile->analysis->resetToDefaults();
    setActiveParams(AnalysisParams());
    p_profile->daylist.remove(date);
    delete day;
}

// The Preferences line "N nights will be recalculated": the same count OSCAR asks about after
// OK, for settings not saved yet.
void AnalysisIntegrationTests::testOutdatedCountForCandidate()
{
    Machine cpap(p_profile, 45);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    const QDate date = kNightDate.addDays(6);
    Day *day = p_profile->addDay(date);
    day->OpenSummary();
    Session *cs = hypopneaSession(&cpap, 64, m_machineRow);
    analyzeSession(cs, AnalysisParams());
    day->addSession(cs);
    // a failed check returns early: the day must not outlive the machine on this stack
    const auto cleanup = qScopeGuard([date, day]() {
        p_profile->analysis->resetToDefaults();
        setActiveParams(AnalysisParams());
        p_profile->daylist.remove(date);
        delete day;
    });

    p_profile->analysis->resetToDefaults();
    AnalysisService service;
    service.reloadSettings();
    service.updateDays(service.outdatedDays());
    QCOMPARE(service.outdatedCount(), 0);

    // what the line says equals what OSCAR asks about once the settings are saved
    AnalysisParams strict;
    strict.flow.minEventSec = 20;
    AnalysisParams oxi;
    oxi.oxi.desatMinDrop = 4;
    AnalysisParams off;
    off.enabled = false;
    QList<int> predicted, asked;
    for (const AnalysisParams &candidate : { AnalysisParams(), strict, oxi, off }) {
        predicted << service.outdatedCountFor(candidate);
        p_profile->analysis->setParams(candidate);
        service.reloadSettings();
        asked << (candidate.enabled ? service.outdatedCount() : 0);
        p_profile->analysis->resetToDefaults();
        service.reloadSettings();
    }
    QCOMPARE(predicted, asked);
    QCOMPARE(predicted.at(0), 0);   // the settings as they are
    QCOMPARE(predicted.at(1), 1);   // a flow threshold: the flow night
    QCOMPARE(predicted.at(3), 0);   // switched off

    // the analysis switched on with no row stored yet: the night is to be analysed
    AnalysisDailyRepository().remove(m_profileId, date);
    service.reloadCache();
    QCOMPARE(service.outdatedCountFor(AnalysisParams()), 1);
}

void AnalysisIntegrationTests::testFlagsGraphsSplitDeviceAndAnalysis()
{
    Machine cpap(p_profile, 44);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Machine oxi(p_profile, 45);
    oxi.info.type = MT_OXIMETER;
    Day day;
    day.setDate(kNightDate.addDays(9));
    Session *cs = new Session(&cpap, 64);
    addFlow(*cs);
    cs->AddEventList(CPAP_Obstructive, EVL_Event)->AddEvent(synth::kStart + 200000, 12);
    analyzeSession(cs, AnalysisParams());
    day.addSession(cs);

    auto codes = [](gFlagsGroup &g) {
        QSet<ChannelID> out;
        for (gFlagsLine *line : g.visibleLayers()) out.insert(line->code());
        return out;
    };

    gFlagsGroup device, analysisFlags(true);
    device.SetDay(&day);
    analysisFlags.SetDay(&day);
    QVERIFY(codes(device).contains(CPAP_Obstructive));
    QVERIFY(!codes(device).contains(AN_Apnea));
    QVERIFY(codes(analysisFlags).contains(AN_Apnea));
    QVERIFY(!codes(analysisFlags).contains(CPAP_Obstructive));
    QVERIFY(!codes(analysisFlags).contains(AN_FLScore));   // a waveform, not a flag
    QVERIFY(!analysisFlags.isEmpty());

    // a night with only an oximeter: the analysis graph shows its desaturations
    Day oxiDay;
    oxiDay.setDate(kNightDate.addDays(10));
    Session *os = new Session(&oxi, 65);
    addSpo2(*os);
    analyzeSession(os, AnalysisParams());
    oxiDay.addSession(os);
    gFlagsGroup oxiFlags(true);
    oxiFlags.SetDay(&oxiDay);
    QVERIFY(codes(oxiFlags).contains(AN_Desaturation));
    QVERIFY(!oxiFlags.isEmpty());

    // nothing analysed: the analysis graph hides
    Day plain;
    plain.setDate(kNightDate.addDays(11));
    Session *ps = new Session(&cpap, 66);
    ps->AddEventList(CPAP_Obstructive, EVL_Event)->AddEvent(synth::kStart + 200000, 12);
    ps->really_set_first(synth::kStart);
    ps->really_set_last(synth::kStart + 600000);
    plain.addSession(ps);
    gFlagsGroup plainFlags(true);
    plainFlags.SetDay(&plain);
    QVERIFY(plainFlags.isEmpty());
}

void AnalysisIntegrationTests::testAnalysisReportQuery()
{
    // the system report's query, as the report tree runs it
    QFile orf(QStringLiteral(":/docs/system_reports.orf"));
    QVERIFY(orf.open(QIODevice::ReadOnly | QIODevice::Text));
    const QString text = QString::fromUtf8(orf.readAll());
    const QRegularExpression block(QStringLiteral("=== Report: Analysis/by Day ===.*?Query: <<SQL\\n(.*?)\\nSQL\\n"),
                                   QRegularExpression::DotMatchesEverythingOption);
    const QRegularExpressionMatch m = block.match(text);
    QVERIFY(m.hasMatch());
    QString sql = m.captured(1);
    const QDate date(2026, 6, 1);
    sql.replace(QStringLiteral("#PROFILE_ID"), QString::number(m_profileId));
    sql.replace(QStringLiteral("#START_DATE"), QStringLiteral("'%1'").arg(date.toString(Qt::ISODate)));
    sql.replace(QStringLiteral("#END_DATE"), QStringLiteral("'%1'").arg(date.addDays(1).toString(Qt::ISODate)));

    AnalysisDailyData d;
    d.profileId = m_profileId;
    d.date = date;
    d.algoVersion = kAnalysisAlgoVersion;
    d.paramsHash = d.inputsHash = QStringLiteral("x");
    d.hasFlow = true;
    d.flowSeconds = 7200;
    d.nObstructiveApnea = 4;
    d.nHypopnea = 2;
    d.hasOximetry = true;
    d.oxiSeconds = 7200;
    d.nDesat3 = 10;
    d.spo2Hist = QVector<int>(51, 0);
    d.spo2Hist[95 - 50] = 6600;
    d.spo2Hist[89 - 50] = 480;   // 8 minutes below 90
    d.spo2Hist[87 - 50] = 120;   // 2 of them below 88
    QVERIFY(AnalysisDailyRepository().upsert(d));
    AnalysisDailyData flowOnly = d;   // the next day: no oximetry
    flowOnly.date = date.addDays(1);
    flowOnly.hasOximetry = false;
    QVERIFY(AnalysisDailyRepository().upsert(flowOnly));

    QSqlQuery q(DatabaseManager::instance().database());
    QVERIFY2(q.exec(sql), qPrintable(q.lastError().text()));
    QVERIFY(q.next());
    QCOMPARE(q.value(QStringLiteral("AHI")).toDouble(), 3.0);
    QCOMPARE(q.value(QStringLiteral("OAI")).toDouble(), 2.0);
    QCOMPARE(q.value(QStringLiteral("ODI3")).toDouble(), 5.0);
    QCOMPARE(q.value(QStringLiteral("T90_Min")).toDouble(), 10.0);
    QCOMPARE(q.value(QStringLiteral("T88_Min")).toDouble(), 2.0);
    QCOMPARE(q.value(QStringLiteral("Hypopnea_Rule")).toString(), QStringLiteral("Auto"));
    QVERIFY(q.next());
    QCOMPARE(q.value(QStringLiteral("AHI")).toDouble(), 3.0);
    QVERIFY(q.value(QStringLiteral("ODI3")).isNull());   // no oximetry that day
    QVERIFY(q.value(QStringLiteral("T90_Min")).isNull());
    QVERIFY(!q.next());
    QVERIFY(AnalysisDailyRepository().removeRange(m_profileId, date, date.addDays(1)));
}

namespace {

// Statistics' settings periods, opened up for the test
class RXStatistics : public Statistics
{
  public:
    using Statistics::updateRXChanges;
    using Statistics::rxitems;
    using Statistics::loadRXChanges;
    using Statistics::saveRXChanges;
};

} // namespace

void AnalysisIntegrationTests::testSettingsPeriodCountsCpapHoursOnly()
{
    // A night on the CPAP with an oximeter worn longer: the settings period's usage, and the
    // device AHI divided by it, count the CPAP's time alone.
    const qint64 oxiRow = insertRow(QStringLiteral("INSERT INTO machines (profile_id, machine_id, loader_name, machine_type, serial_number) "
                                                   "VALUES (?, 3003, 'TestOxi', ?, 'OX2')"), { m_profileId, int(MT_OXIMETER) });
    QVERIFY(oxiRow > 0);
    Machine cpap(p_profile, 50);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Machine oxi(p_profile, 51);
    oxi.info.type = MT_OXIMETER;
    oxi.setDatabaseId(oxiRow);
    Day *day = new Day();
    day->setDate(kNightDate);
    day->addSession(hypopneaSession(&cpap, 70, m_machineRow));
    day->addSession(oximetrySession(&oxi, 71, oxiRow));
    const double cpapHours = day->hours(MT_CPAP);
    QVERIFY(day->hours() > cpapHours);   // the oximeter session runs longer

    p_profile->daylist.insert(kNightDate, day);
    RXStatistics stats;
    stats.updateRXChanges();
    p_profile->daylist.remove(kNightDate);

    QCOMPARE(stats.rxitems.size(), 1);
    QCOMPARE(stats.rxitems.first().hours, cpapHours);
    delete day;
}

void AnalysisIntegrationTests::testSettingsComparisonRowsTrimmedToDates()
{
    // Two nights on the same settings; the comparison for the second night alone counts
    // just that night, its hours recounted from the night itself.
    QFile::remove(p_profile->Get("{" + STR_GEN_DataFolder + "}/RXChanges.cache"));
    const QDate first = kNightDate.addDays(50), second = first.addDays(1);
    Machine cpap(p_profile, 62);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day *a = new Day();
    a->setDate(first);
    a->addSession(hypopneaSession(&cpap, 90, m_machineRow));
    Day *b = new Day();
    b->setDate(second);
    b->addSession(hypopneaSession(&cpap, 91, m_machineRow));
    p_profile->daylist.insert(first, a);
    p_profile->daylist.insert(second, b);

    Statistics stats;
    bool showDevice = true;
    const QList<SettingsComparison::Row> rows = stats.settingsComparisonRows(second, second, &showDevice);
    p_profile->daylist.remove(first);
    p_profile->daylist.remove(second);

    QCOMPARE(rows.size(), 1);
    QCOMPARE(rows.first().group.dates, QList<QDate>({ second }));
    QCOMPARE(rows.first().group.hours, double(b->hours(MT_CPAP)));
    QVERIFY(!showDevice);
    delete a;
    delete b;
}

void AnalysisIntegrationTests::testDoctorReportCountsCpapHoursOnly()
{
    // A two-day report around one night on the CPAP with an oximeter worn longer.
    QFile::remove(p_profile->Get("{" + STR_GEN_DataFolder + "}/RXChanges.cache"));
    const qint64 oxiRow = insertRow(QStringLiteral("INSERT INTO machines (profile_id, machine_id, loader_name, machine_type, serial_number) "
                                                   "VALUES (?, 3004, 'TestOxi', ?, 'OX3')"), { m_profileId, int(MT_OXIMETER) });
    QVERIFY(oxiRow > 0);
    Machine cpap(p_profile, 63);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Machine oxi(p_profile, 64);
    oxi.info.type = MT_OXIMETER;
    oxi.setDatabaseId(oxiRow);
    const QDate date = kNightDate.addDays(60);
    Day *day = new Day();
    day->setDate(date);
    day->addSession(hypopneaSession(&cpap, 92, m_machineRow));
    day->addSession(oximetrySession(&oxi, 93, oxiRow));
    const double cpapHours = day->hours(MT_CPAP);
    p_profile->daylist.insert(date, day);

    Statistics stats;
    const DoctorReport r = stats.doctorReport(date.addDays(-1), date);
    p_profile->daylist.remove(date);

    QCOMPARE(r.days(), 2);
    QCOMPARE(r.nights, 1);
    QCOMPARE(r.nightList.size(), 2);
    QVERIFY(std::isnan(r.nightList[0].hours));
    QCOMPARE(r.nightList[1].hours, cpapHours);
    QCOMPARE(r.meanHours, cpapHours);
    QCOMPARE(r.comparison.size(), 1);
    QCOMPARE(r.settingsSince, date);
    QVERIFY(r.settingsChanges.isEmpty());
    delete day;
}

void AnalysisIntegrationTests::testDoctorReportSettingsSince()
{
    // Settings unchanged since the night before the period: «since» names that night.
    QFile::remove(p_profile->Get("{" + STR_GEN_DataFolder + "}/RXChanges.cache"));
    Machine cpap(p_profile, 65);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    const QDate first = kNightDate.addDays(70), second = first.addDays(1);
    Day *a = new Day();
    a->setDate(first);
    a->addSession(hypopneaSession(&cpap, 94, m_machineRow));
    Day *b = new Day();
    b->setDate(second);
    b->addSession(hypopneaSession(&cpap, 95, m_machineRow));
    p_profile->daylist.insert(first, a);
    p_profile->daylist.insert(second, b);

    Statistics stats;
    const DoctorReport r = stats.doctorReport(second, second);
    p_profile->daylist.remove(first);
    p_profile->daylist.remove(second);

    QCOMPARE(r.nights, 1);
    QCOMPARE(r.settingsSince, first);
    QVERIFY(r.settingsChanges.isEmpty());
    delete a;
    delete b;
}

void AnalysisIntegrationTests::testDoctorReportAnalysisOnCpapNightsOnly()
{
    // A CPAP night and, the next day, a baseline night on the oximeter alone: the report's
    // oximetry is the CPAP night's, as in the settings table.
    QFile::remove(p_profile->Get("{" + STR_GEN_DataFolder + "}/RXChanges.cache"));
    Machine cpap(p_profile, 66);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    const QDate date = kNightDate.addDays(80), baselineDate = date.addDays(1);
    Day *day = new Day();
    day->setDate(date);
    day->addSession(hypopneaSession(&cpap, 96, m_machineRow));
    p_profile->daylist.insert(date, day);

    AnalysisDailyData night, baseline;
    night.date = date;
    night.hasCpap = true;
    night.hasOximetry = true;
    night.oxiSeconds = 3600;
    night.nDesat3 = 6;
    baseline.date = baselineDate;
    baseline.hasOximetry = true;
    baseline.oxiSeconds = 3600;
    baseline.nDesat3 = 60;

    Statistics stats;
    const DoctorReport r = stats.doctorReport(date, baselineDate, { night, baseline }, {});
    QCOMPARE(r.oximetryNights, 1);
    QCOMPARE(r.odi3, 6.0);
    QCOMPARE(r.analysisMissing, 0);

    // out of date, or never analysed: the analysis' figures are left out, and counted
    const DoctorReport stale = stats.doctorReport(date, baselineDate, { night, baseline }, { date });
    const DoctorReport none = stats.doctorReport(date, baselineDate, {}, {});
    p_profile->daylist.remove(date);
    QCOMPARE(stale.analysisMissing, 1);
    QVERIFY(std::isnan(stale.odi3));
    QVERIFY(std::isnan(stale.analysisAhi));
    QCOMPARE(none.analysisMissing, 1);
    QVERIFY(std::isnan(none.below90));
    delete day;
}

void AnalysisIntegrationTests::testNightSummaryTimeAtMaximum()
{
    // An APAP hour at 10 with its last 10 minutes at the upper limit of 14: the start screen
    // says 10 min at the maximum.
    Machine cpap(p_profile, 67);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    const QDate date = kNightDate.addDays(90);
    const qint64 start = QDateTime(date, QTime(23, 0)).toMSecsSinceEpoch();
    Session *sess = new Session(&cpap, 97);
    QVector<qint16> pressure(3600, 1000);
    for (int i = 3000; i < 3600; ++i) pressure[i] = 1400;
    EventList *el = sess->AddEventList(CPAP_Pressure, EVL_Waveform, 0.01f, 0, 0, 0, 1000);
    el->AddWaveform(start, pressure.data(), pressure.size(), qint64(pressure.size()) * 1000);
    sess->settings[CPAP_Mode] = int(MODE_APAP);
    sess->settings[CPAP_PressureMax] = 14.0;
    sess->really_set_first(start);
    sess->really_set_last(start + qint64(pressure.size()) * 1000);
    sess->UpdateSummaries();
    Day *day = new Day();
    day->setDate(date);
    day->addSession(sess);
    p_profile->daylist.insert(date, day);

    const NightSummary s = buildNightSummaryFor(p_profile, nullptr, date, date, false);
    p_profile->daylist.remove(date);

    QCOMPARE(s.pressureMax, 14.0);
    QVERIFY2(std::abs(s.secondsAtMax - 600) < 2, qPrintable(QString::number(s.secondsAtMax)));
    QVERIFY2(s.pressureMaxNote().contains(QCoreApplication::translate("NightSummary", "%1 min").arg(10)),
             qPrintable(s.pressureMaxNote()));
    delete day;
}

namespace {

// One CPAP night on a machine the profile knows, for the Statistics tests; undone in the destructor.
struct StatisticsNight {
    Machine cpap;
    QDate date;
    Day *day = nullptr;
    StatisticsNight(qint64 machineRow, SessionID id, const QDate &d) : cpap(p_profile, 68 + id), date(d)
    {
        QFile::remove(p_profile->Get("{" + STR_GEN_DataFolder + "}/RXChanges.cache"));
        cpap.info.type = MT_CPAP;
        cpap.info.brand = QStringLiteral("TestBrand");
        cpap.info.model = QStringLiteral("TestModel");
        cpap.info.serial = QStringLiteral("SN12345");
        cpap.setDatabaseId(machineRow);
        p_profile->AddMachine(&cpap);
        day = p_profile->addDay(date);   // keeps the profile's first and last day up to date
        day->addSession(hypopneaSession(&cpap, id, machineRow));
        cpap.day.insert(date, day);       // the machine's own list of days, as an import fills it
    }
    ~StatisticsNight()
    {
        cpap.day.remove(date);
        p_profile->daylist.remove(date);
        p_profile->DelMachine(&cpap);
        delete day;
    }
};

} // namespace

void AnalysisIntegrationTests::testPeriodHtmlSections()
{
    StatisticsNight night(m_machineRow, 100, kNightDate.addDays(100));
    Statistics stats;
    StatisticsSections all;
    all.settingsChanges = all.oximetry = all.devices = true;
    const QString full = stats.periodHtml(night.date, night.date, all);
    QVERIFY(full.contains(Statistics::tr("Changes to Device Settings")));
    QVERIFY(full.contains(Statistics::tr("Device Information")));

    StatisticsSections none = all;
    none.settingsChanges = none.devices = false;
    const QString bare = stats.periodHtml(night.date, night.date, none);
    QVERIFY(!bare.contains(Statistics::tr("Changes to Device Settings")));
    QVERIFY(!bare.contains(Statistics::tr("Device Information")));
    QVERIFY(bare.contains(Statistics::tr("CPAP Statistics")));
}

void AnalysisIntegrationTests::testPeriodHtmlPersonalData()
{
    StatisticsNight night(m_machineRow, 101, kNightDate.addDays(101));
    const QString first = p_profile->user->firstName();
    p_profile->user->setFirstName(QStringLiteral("Иван"));
    const bool shown = AppSetting->showPersonalData();
    AppSetting->setShowPersonalData(true);

    Statistics stats;
    StatisticsSections s;
    s.personalData = false;
    s.serialNumbers = false;
    const QString hidden = stats.periodHtml(night.date, night.date, s);
    s.personalData = true;
    const QString visible = stats.periodHtml(night.date, night.date, s);
    const bool stillShown = AppSetting->showPersonalData();

    p_profile->user->setFirstName(first);
    AppSetting->setShowPersonalData(shown);
    QVERIFY(!hidden.contains(QStringLiteral("Иван")));
    QVERIFY(visible.contains(QStringLiteral("Иван")));
    QVERIFY(stillShown);   // the report's choice never touches the user's setting
}

void AnalysisIntegrationTests::testPeriodHtmlClampsToData()
{
    StatisticsNight night(m_machineRow, 102, kNightDate.addDays(102));
    const int mode = p_profile->general->statReportMode();
    const QDate rangeStart = p_profile->general->statReportRangeStart();
    Statistics stats;
    const QString html = stats.periodHtml(night.date.addDays(-400), night.date.addDays(400), StatisticsSections());
    QVERIFY(html.contains(Statistics::tr("CPAP Statistics")));
    QCOMPARE(p_profile->general->statReportMode(), mode);
    QCOMPARE(p_profile->general->statReportRangeStart(), rangeStart);
}

namespace {

int pdfPageCount(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return -1;
    return int(QString::fromLatin1(f.readAll()).count(QRegularExpression(QStringLiteral("/Type\\s*/Page[^s]"))));
}

PdfReportOptions oneNight(const QDate &date)
{
    PdfReportOptions o;
    o.apply(PdfReportOptions::Brief);
    o.statistics = true;
    o.period = PdfReportOptions::Custom;
    o.from = o.to = date;
    return o;
}

} // namespace

void AnalysisIntegrationTests::testWriterSummaryAndStatistics()
{
    StatisticsNight night(m_machineRow, 103, kNightDate.addDays(103));
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("report.pdf"));
    PdfReportWriter writer(nullptr, nullptr);
    QString error;
    QVERIFY2(writer.write(oneNight(night.date), night.date, path, nullptr, &error), qPrintable(error));
    QVERIFY(pdfPageCount(path) >= 2);   // the summary page, then the statistics
}

void AnalysisIntegrationTests::testWriterRefusesEmptyPeriod()
{
    StatisticsNight night(m_machineRow, 104, kNightDate.addDays(104));
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("empty.pdf"));
    PdfReportOptions o = oneNight(night.date.addDays(-20));   // a day without nights
    PdfReportWriter writer(nullptr, nullptr);
    QString error;
    QVERIFY(!writer.write(o, night.date, path, nullptr, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!QFile::exists(path));
}

void AnalysisIntegrationTests::testWriterRestoresAndCleansUp()
{
    StatisticsNight night(m_machineRow, 105, kNightDate.addDays(105));
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("cancelled.pdf"));
    PdfReportWriter writer(nullptr, nullptr);
    writer.cancel();
    QString error;
    QVERIFY(!writer.write(oneNight(night.date), night.date, path, nullptr, &error));
    QVERIFY(writer.cancelled());
    QVERIFY(!QFile::exists(path));
}

// The report window's choices are kept in the profile's database rows, and come back.
void AnalysisIntegrationTests::testPdfReportOptionsSurviveProfileSave()
{
    PdfReportOptions o;
    o.apply(PdfReportOptions::Detailed);
    o.period = PdfReportOptions::Custom;
    o.from = QDate(2026, 9, 5);
    o.to = QDate(2026, 10, 4);
    o.personalData = false;
    const QVariantMap saved = p_profile->general->pdfReportOptions();
    p_profile->general->setPdfReportOptions(o.toMap());

    PreferencesRepository repo;
    QVERIFY(repo.saveAllPreferences(m_profileId, nullptr, nullptr, nullptr, nullptr, p_profile->general));
    p_profile->general->setPdfReportOptions(QVariantMap());
    QVERIFY(repo.loadAllPreferences(m_profileId, nullptr, nullptr, nullptr, nullptr, p_profile->general));
    const PdfReportOptions back = PdfReportOptions::fromMap(p_profile->general->pdfReportOptions());
    p_profile->general->setPdfReportOptions(saved);

    QCOMPARE(back.toMap(), o.toMap());
}

// The device table shows serial numbers only when the report asks for them.
void AnalysisIntegrationTests::testPeriodHtmlSerialNumbers()
{
    StatisticsNight night(m_machineRow, 103, kNightDate.addDays(103));
    Statistics stats;
    StatisticsSections s;
    s.devices = true;
    s.serialNumbers = false;
    const QString hidden = stats.periodHtml(night.date, night.date, s);
    s.serialNumbers = true;
    const QString shown = stats.periodHtml(night.date, night.date, s);
    QVERIFY(hidden.contains(QStringLiteral("TestModel")));
    QVERIFY(!hidden.contains(QStringLiteral("SN12345")));
    QVERIFY(shown.contains(QStringLiteral("SN12345")));
}

// Unticking oximetry drops the device's rows and the analysis' oximetry and pulse rows.
void AnalysisIntegrationTests::testOximetryRows()
{
    QVERIFY(Statistics::isOximetryRow(StatisticsRow(QStringLiteral("SPO2"), SC_AVG, MT_OXIMETER)));
    for (const char *key : { "#oximetry", "odi3", "odi4", "below:90", "zones", "nadir", "hb", "#pulse", "pri", "dhr" }) {
        QVERIFY2(Statistics::isOximetryRow(StatisticsRow(QString::fromLatin1(key), SC_ANALYSIS, MT_UNKNOWN)), key);
    }
    for (const char *key : { "#breathing", "ahi", "fl", "agreement" }) {
        QVERIFY2(!Statistics::isOximetryRow(StatisticsRow(QString::fromLatin1(key), SC_ANALYSIS, MT_UNKNOWN)), key);
    }
    QVERIFY(!Statistics::isOximetryRow(StatisticsRow(QStringLiteral("AHI"), SC_CPH, MT_CPAP)));
}

// A v20 database: its analysis rows survive the upgrade, with the new figures empty.
void AnalysisIntegrationTests::testMigrationV21KeepsRows()
{
    QSqlDatabase db = DatabaseManager::instance().database();
    QSqlQuery q(db);
    for (const char *column : { "fl_limited_breaths", "fl_longest_s", "gi_breaths", "gi_counts", "gia_breaths", "gia_counts" }) {
        QVERIFY2(q.exec(QStringLiteral("ALTER TABLE analysis_daily DROP COLUMN %1").arg(QLatin1String(column))), column);
    }
    QVERIFY(q.exec(QStringLiteral("UPDATE schema_version SET version = 20")));
    const QDate date(2026, 6, 1);
    q.prepare(QStringLiteral("INSERT INTO analysis_daily (profile_id, date, algo_version, params_hash, inputs_hash, computed_at, flow_s, fl_time_s) "
                             "VALUES (?, ?, 2, 'p', 'i', '2026-06-02T08:00:00', 25000, 900)"));
    q.addBindValue(m_profileId);
    q.addBindValue(date.toString(Qt::ISODate));
    QVERIFY(q.exec());

    QVERIFY(DatabaseSchema::upgradeSchema(db, 20));
    QCOMPARE(DatabaseSchema::getSchemaVersion(db), DatabaseSchema::CURRENT_SCHEMA_VERSION);
    const AnalysisDailyData d = AnalysisDailyRepository().find(m_profileId, date);
    QVERIFY(d.id > 0);
    QCOMPARE(d.flSeconds, 900);
    QVERIFY(!d.hasFlRuns);   // not known until the night is analysed again
    QCOMPARE(d.flLimitedBreaths, 0);
    QCOMPARE(d.flLongestSeconds, 0);
    QVERIFY(d.glasgow.isEmpty());
    QVERIFY(d.glasgowAdapted.isEmpty());
    QVERIFY(AnalysisDailyRepository().remove(m_profileId, date));
}

void AnalysisIntegrationTests::testToDailyRowCarriesGlasgow()
{
    DayResult r;
    r.hasFlow = true;
    r.flowSeconds = 20000;
    r.flLimitedBreaths = 77;
    r.flLongestSeconds = 300;
    r.glasgow.breaths = 1000;
    r.glasgow.flagged[GiSkew] = 50;
    r.glasgowAdapted.breaths = 990;
    r.glasgowAdapted.flagged[GiNoPause] = 12;
    const AnalysisDailyData d = toDailyRow(r, AnalysisParams(), QStringLiteral("x"), QString());
    QCOMPARE(d.flLimitedBreaths, 77);
    QCOMPARE(d.flLongestSeconds, 300);
    QVERIFY(d.glasgow == r.glasgow);
    QVERIFY(d.glasgowAdapted == r.glasgowAdapted);
    QVERIFY(d.hasFlRuns);
    r.flLimitedBreaths = -1;   // a session stamped before the count existed
    QVERIFY(!toDailyRow(r, AnalysisParams(), QStringLiteral("x"), QString()).hasFlRuns);
}

namespace {

AnalysisDailyData flNight(int flSeconds, int limited, int longest, int flagged)
{
    AnalysisDailyData d;
    d.hasFlow = true;
    d.flowSeconds = 25000;
    d.flSeconds = flSeconds;
    d.flBreaths = 1000;
    d.hasFlRuns = true;
    d.flLimitedBreaths = limited;
    d.flLongestSeconds = longest;
    d.glasgow.breaths = 1000;
    d.glasgow.flagged[GiSkew] = flagged;
    d.glasgowAdapted.breaths = 1000;
    d.glasgowAdapted.flagged[GiSkew] = flagged / 2;
    return d;
}

} // namespace

void AnalysisIntegrationTests::testGlasgowFigures()
{
    const QList<AnalysisDailyData> rows { flNight(600, 200, 120, 100), flNight(1200, 400, 300, 300) };
    QCOMPARE(analysisFigureValue(QStringLiteral("flmin"), rows), 15.0);
    QCOMPARE(analysisFigureValue(QStringLiteral("fllong"), rows), 5.0);
    QCOMPARE(analysisFigureValue(QStringLiteral("flbr"), rows), 30.0);
    QCOMPARE(analysisFigureValue(QStringLiteral("gi"), rows), 0.2);
    QCOMPARE(analysisFigureValue(QStringLiteral("gia"), rows), 0.1);
}

// A night without flow limitation scoring (below 10 Hz) does not pull the averages down.
void AnalysisIntegrationTests::testGlasgowPeriodSkipsEmptyNights()
{
    AnalysisDailyData slow;
    slow.hasFlow = true;
    slow.flowSeconds = 25000;
    const QList<AnalysisDailyData> rows { flNight(600, 200, 120, 100), flNight(1200, 400, 300, 300), slow };
    QCOMPARE(analysisFigureValue(QStringLiteral("flmin"), rows), 15.0);
    QCOMPARE(analysisFigureValue(QStringLiteral("fllong"), rows), 5.0);
    QCOMPARE(analysisFigureValue(QStringLiteral("flbr"), rows), 30.0);
    QCOMPARE(analysisFigureValue(QStringLiteral("gi"), rows), 0.2);
    QVERIFY(std::isnan(analysisFigureValue(QStringLiteral("gi"), { slow })));
}

// A night analysed before the limited breaths and the longest run were kept says nothing
// about them: it is left out of those two figures, not counted as 0.
void AnalysisIntegrationTests::testFlRunsSkipOldNights()
{
    AnalysisDailyData old = flNight(600, 0, 0, 100);
    old.hasFlRuns = false;
    const QList<AnalysisDailyData> rows { flNight(600, 200, 120, 100), flNight(1200, 400, 300, 300), old };
    QCOMPARE(analysisFigureValue(QStringLiteral("flbr"), rows), 30.0);
    QCOMPARE(analysisFigureValue(QStringLiteral("fllong"), rows), 5.0);
    QVERIFY(std::isnan(analysisFigureValue(QStringLiteral("flbr"), { old })));
    QVERIFY(std::isnan(analysisFigureValue(QStringLiteral("fllong"), { old })));
}

void AnalysisIntegrationTests::testOldStampHasNoLimitedBreaths()
{
    const SessionStamp st = SessionStamp::fromJson(QStringLiteral(
        "{\"flow\":{\"v\":2,\"p\":\"x\",\"a\":true,\"fls\":true,\"s\":1000,\"u\":0,\"fl\":5,\"flb\":100}}"));
    QCOMPARE(st.flBreaths, 100);
    QCOMPARE(st.flLimitedBreaths, -1);
}

// Every figure of Statistics has an explanation: its own entry, or its channel's description.
void AnalysisIntegrationTests::testStatisticsRowKeys()
{
    Statistics stats;
    const QSet<StatCalcType> layout { SC_UNDEFINED, SC_COLUMNHEADERS, SC_HEADING, SC_SUBHEADING, SC_DAYS_HEADER,
                                      SC_WARNING, SC_MESSAGE, SC_SPACE, SC_ANALYSIS_HEADING };
    int checked = 0;
    for (const StatisticsRow &row : stats.rowList()) {
        if (layout.contains(row.calc) || row.src.startsWith(QLatin1Char('#'))) continue;
        const QString key = Statistics::helpKey(row);
        const bool channelText = !Glossary::channelTooltip(schema::channel[row.src].id()).isEmpty();
        QVERIFY2((!key.isEmpty() && Glossary::find(key)) || channelText, qPrintable(row.src));
        ++checked;
    }
    QVERIFY(checked > 30);
    for (const StatisticsRow &row : stats.rowList()) {
        if (row.calc == SC_DAYS_GE_COMPLIANCE_HOURS) QCOMPARE(Statistics::helpKey(row), QStringLiteral("compliance_pct"));
        if (row.calc == SC_ANALYSIS && row.src == QLatin1String("gia")) QCOMPARE(Statistics::helpKey(row), QStringLiteral("glasgow_adapted"));
    }
}

// The doctor's PDF has no "help:" links, whatever the View menu says.
void AnalysisIntegrationTests::testPdfStatisticsHaveNoHelpLinks()
{
    StatisticsNight night(m_machineRow, 105, kNightDate.addDays(105));
    HelpTips::instance()->setEnabled(true);
    Statistics stats;
    const QString html = stats.periodHtml(night.date, night.date, StatisticsSections());
    QVERIFY(html.contains(Statistics::tr("CPAP Statistics")));
    QVERIFY(!html.contains(QStringLiteral("help:")));
}

void AnalysisIntegrationTests::testRdiRowExplainsRdi()
{
    const bool was = p_profile->general->calculateRDI();
    p_profile->general->setCalculateRDI(true);
    const QString rdi = Statistics::helpKey(StatisticsRow(QStringLiteral("AHI"), SC_AHI_RDI, MT_CPAP));
    p_profile->general->setCalculateRDI(false);
    const QString ahi = Statistics::helpKey(StatisticsRow(QStringLiteral("AHI"), SC_AHI_RDI, MT_CPAP));
    p_profile->general->setCalculateRDI(was);
    QCOMPARE(rdi, QStringLiteral("rdi"));
    QCOMPARE(ahi, QStringLiteral("ahi"));
}

// ---- manual scoring

namespace {

// One hour from synth::kStart: OA at 100 s and 200 s, CA at 300 s, H at 400 s.
Session *scoredSession(Machine *mach, SessionID id, qint64 machineRow)
{
    Session *sess = new Session(mach, id);
    const qint64 t0 = synth::kStart;
    sess->really_set_first(t0);
    sess->really_set_last(t0 + 3600000);
    sess->AddEventList(CPAP_Obstructive, EVL_Event)->AddEvent(t0 + 100000, 12);
    sess->eventlist[CPAP_Obstructive].first()->AddEvent(t0 + 200000, 15);
    sess->AddEventList(CPAP_ClearAirway, EVL_Event)->AddEvent(t0 + 300000, 11);
    sess->AddEventList(CPAP_Hypopnea, EVL_Event)->AddEvent(t0 + 400000, 20);
    sess->setCount(CPAP_Obstructive, 2);
    sess->setCount(CPAP_ClearAirway, 1);
    sess->setCount(CPAP_Hypopnea, 1);
    sess->setOpened(true);   // in memory: nothing to load from the database
    sess->setSessionRowId(insertRow(QStringLiteral("INSERT INTO sessions (session_id, machine_id, start_time, end_time, duration) "
                                                   "VALUES (?, ?, ?, ?, 3600)"), { id, machineRow, sess->first(), sess->last() }));
    return sess;
}

ManualScoring::Edit scoringEdit(ManualScoring::Kind kind, ChannelID channel, qint64 startS, qint64 endS, ChannelID newChannel = 0)
{
    ManualScoring::Edit e;
    e.kind = kind;
    e.channel = channel;
    e.newChannel = newChannel;
    e.startMs = synth::kStart + startS * 1000;
    e.endMs = synth::kStart + endS * 1000;
    return e;
}

} // namespace

void AnalysisIntegrationTests::testDayCountsEdits()
{
    Machine cpap(p_profile, 70);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = scoredSession(&cpap, 701, m_machineRow);
    day.addSession(s);
    QCOMPARE(day.count(AllAhiChannels), EventDataType(4));
    const EventDataType device = day.calcAHI();
    QVERIFY(!day.hasManualScoring());

    using ManualScoring::Kind;
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(Kind::Add, CPAP_Hypopnea, 480, 500)));
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(Kind::Remove, CPAP_Obstructive, 88, 100)));
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(Kind::Retype, CPAP_ClearAirway, 289, 300, CPAP_Obstructive)));
    QVERIFY(day.hasManualScoring());
    QCOMPARE(day.count(CPAP_Hypopnea), EventDataType(2));
    QCOMPARE(day.count(CPAP_Obstructive), EventDataType(2));   // 2 − removed + retyped
    QCOMPARE(day.count(CPAP_ClearAirway), EventDataType(0));
    QCOMPARE(day.count(AllAhiChannels), EventDataType(4));     // +1 added, −1 removed
    QCOMPARE(day.calcAHI(), device);
    QCOMPARE(day.deviceAHI(), device);
    ManualScoring::clearDay(&day);
}

void AnalysisIntegrationTests::testAddedTypeAbsentFromDevice()
{
    Machine cpap(p_profile, 71);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = scoredSession(&cpap, 711, m_machineRow);
    day.addSession(s);
    QVERIFY(!s->m_cnt.contains(CPAP_Apnea));
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Add, CPAP_Apnea, 600, 615)));
    QCOMPARE(day.count(CPAP_Apnea), EventDataType(1));
    QCOMPARE(day.count(AllAhiChannels), EventDataType(5));
    ManualScoring::clearDay(&day);
}

void AnalysisIntegrationTests::testAhiHoursSubtractsExcluded()
{
    Machine cpap(p_profile, 72);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = scoredSession(&cpap, 721, m_machineRow);
    day.addSession(s);
    // half an hour out, holding OA@200, CA@300 and H@400
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Exclude, 0, 150, 1950)));
    QCOMPARE(day.hours(MT_CPAP), EventDataType(1.0));   // usage unchanged
    QCOMPARE(day.ahiHours(), 0.5);
    QCOMPARE(day.count(AllAhiChannels), EventDataType(1));
    QCOMPARE(day.calcAHI(), EventDataType(2.0));         // 1 event in half an hour
    QCOMPARE(day.deviceAHI(), EventDataType(4.0));       // 4 events in an hour

    // the whole night out: no division by zero
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Exclude, 0, -10, 4000)));
    QCOMPARE(day.ahiHours(), 0.0);
    QCOMPARE(day.calcAHI(), EventDataType(0));
    ManualScoring::clearDay(&day);
}

void AnalysisIntegrationTests::testDisabledSessionEditsIgnored()
{
    Machine cpap(p_profile, 73);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    const bool clinical = p_profile->cpap->clinicalMode();
    p_profile->cpap->setClinicalMode(false);
    Day day;
    Session *a = scoredSession(&cpap, 731, m_machineRow);
    Session *b = scoredSession(&cpap, 732, m_machineRow);
    day.addSession(a);
    day.addSession(b);
    QVERIFY(ManualScoring::addEdit(b, scoringEdit(ManualScoring::Kind::Add, CPAP_Hypopnea, 480, 500)));
    QCOMPARE(day.count(CPAP_Hypopnea), EventDataType(3));
    b->setEnabled(false);
    QCOMPARE(day.count(CPAP_Hypopnea), EventDataType(1));
    b->setEnabled(true);
    ManualScoring::clearDay(&day);
    p_profile->cpap->setClinicalMode(clinical);
}

void AnalysisIntegrationTests::testNotFoundAfterRebuild()
{
    Machine cpap(p_profile, 74);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = scoredSession(&cpap, 741, m_machineRow);
    day.addSession(s);
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Remove, CPAP_Obstructive, 88, 100)));
    QCOMPARE(day.count(CPAP_Obstructive), EventDataType(1));

    // the night is imported again and the apnea now ends 5 s later
    s->destroyEvent(CPAP_Obstructive);
    s->AddEventList(CPAP_Obstructive, EVL_Event)->AddEvent(synth::kStart + 105000, 12);
    s->eventlist[CPAP_Obstructive].first()->AddEvent(synth::kStart + 200000, 15);
    s->setCount(CPAP_Obstructive, 2);
    ManualScoring::refresh(s);
    QCOMPARE(s->manualNotFound(), 1);
    QCOMPARE(day.count(CPAP_Obstructive), EventDataType(2));
    ManualScoring::clearDay(&day);
}

void AnalysisIntegrationTests::testClearDayRestoresDevice()
{
    Machine cpap(p_profile, 75);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = scoredSession(&cpap, 751, m_machineRow);
    day.addSession(s);
    const EventDataType device = day.calcAHI();
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Exclude, 0, 0, 1800)));
    const QList<ManualScoring::Edit> edits = ManualScoringRepository::editsForSession(ManualScoring::keyOf(s));
    QCOMPARE(edits.size(), 1);
    QVERIFY(ManualScoring::removeEdit(s, edits.first().id));
    QVERIFY(!day.hasManualScoring());
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Add, CPAP_Hypopnea, 480, 500)));
    ManualScoring::clearDay(&day);
    QVERIFY(!day.hasManualScoring());
    QCOMPARE(day.calcAHI(), device);
    QVERIFY(ManualScoringRepository::editsForSession(ManualScoring::keyOf(s)).isEmpty());
}

void AnalysisIntegrationTests::testEditsSurviveReopen()
{
    Machine cpap(p_profile, 76);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Session *s = scoredSession(&cpap, 761, m_machineRow);
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Add, CPAP_Hypopnea, 480, 500)));

    // a session object made afresh, as when the profile is opened again
    Session again(&cpap, 761);
    ManualScoring::loadSummary(&again);
    QVERIFY(again.hasManualScoring());
    QCOMPARE(again.manualDelta().value(CPAP_Hypopnea), 1);
    ManualScoringRepository::removeAllForSession(ManualScoring::keyOf(&again));
    ManualScoringRepository::removeSummary(ManualScoring::keyOf(&again));
    delete s;
}

extern EventDataType calcAHI(QDate start, QDate end);

void AnalysisIntegrationTests::testAhiSameEverywhere()
{
    QFile::remove(p_profile->Get("{" + STR_GEN_DataFolder + "}/RXChanges.cache"));
    Machine cpap(p_profile, 77);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    const QDate date = kNightDate.addDays(80);
    Day *day = new Day();
    day->setDate(date);
    Session *s = scoredSession(&cpap, 771, m_machineRow);
    day->addSession(s);
    // two hypopneas added, half an hour (holding OA@200, CA@300, H@400) excluded
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Add, CPAP_Hypopnea, 2480, 2500)));
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Add, CPAP_Hypopnea, 2600, 2620)));
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Exclude, 0, 150, 1950)));
    const EventDataType expected = day->calcAHI();
    QCOMPARE(expected, EventDataType(6.0));   // OA@100 + 2 added in half an hour
    p_profile->daylist.insert(date, day);

    QCOMPARE(calcAHI(date, date), expected);
    const NightSummary n = buildNightSummaryFor(p_profile, nullptr, date, date, false);
    QCOMPARE(EventDataType(n.ahi), expected);
    Statistics stats;
    const DoctorReport r = stats.doctorReport(date, date);
    QCOMPARE(EventDataType(r.deviceAhi), expected);
    QCOMPARE(EventDataType(r.nightList.last().ahi), expected);
    const QList<SettingsComparison::Row> rows = stats.settingsComparisonRows(date, date);
    QVERIFY(!rows.isEmpty());
    QCOMPARE(EventDataType(rows.first().values.value(SettingsComparison::DeviceAhi)), expected);

    p_profile->daylist.remove(date);
    ManualScoring::clearDay(day);
    delete day;
}

// unlike switching sessions off, scoring is the doctor's work and stays allowed in clinical mode
void AnalysisIntegrationTests::testScoringAllowedInClinicalMode()
{
    Machine cpap(p_profile, 78);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    const bool clinical = p_profile->cpap->clinicalMode();
    p_profile->cpap->setClinicalMode(true);
    Day day;
    Session *s = scoredSession(&cpap, 781, m_machineRow);
    day.addSession(s);
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Add, CPAP_Hypopnea, 480, 500)));
    QVERIFY(day.hasManualScoring());
    QCOMPARE(day.count(CPAP_Hypopnea), EventDataType(2));
    ManualScoring::clearDay(&day);
    p_profile->cpap->setClinicalMode(clinical);
}

// the doctor sees both figures when nights were corrected by hand
void AnalysisIntegrationTests::testPdfShowsDeviceAhi()
{
    Machine cpap(p_profile, 79);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    const QDate date = kNightDate.addDays(82);
    Day *day = new Day();
    day->setDate(date);
    Session *s = scoredSession(&cpap, 791, m_machineRow);
    day->addSession(s);
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Add, CPAP_Hypopnea, 2480, 2500)));
    p_profile->daylist.insert(date, day);
    Statistics stats;
    const DoctorReport r = stats.doctorReport(date, date);
    p_profile->daylist.remove(date);
    QCOMPARE(r.correctedNights, 1);
    QCOMPARE(r.deviceAhi, 5.0);                 // 5 events in an hour, as corrected
    QCOMPARE(r.deviceAhiUncorrected, 4.0);      // the device's own 4
    const QString page = DoctorReportPage::html(r, QString(), QSizeF(100, 100));
    QVERIFY2(page.contains(QStringLiteral("by the device ") + QLocale().toString(4.0, 'f', 1)), qPrintable(page.left(400)));
    ManualScoring::clearDay(day);
    delete day;
}

namespace { Session *screenerSession(Machine *mach, SessionID id); }

void AnalysisIntegrationTests::testClearAllManualScoring()
{
    Machine cpap(p_profile, 81);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    const QDate first = kNightDate.addDays(90), second = first.addDays(1), clean = first.addDays(2);
    QList<Session *> sessions;
    for (const QDate &date : { first, second, clean }) {
        Day *day = new Day();
        day->setDate(date);
        Session *s = scoredSession(&cpap, 811 + first.daysTo(date), m_machineRow);
        day->addSession(s);
        p_profile->daylist.insert(date, day);
        sessions << s;
    }
    QVERIFY(ManualScoring::addEdit(sessions[0], scoringEdit(ManualScoring::Kind::Add, CPAP_Hypopnea, 2480, 2500)));
    QVERIFY(ManualScoring::addEdit(sessions[1], scoringEdit(ManualScoring::Kind::Add, CPAP_Hypopnea, 2480, 2500)));
    sessions[1]->setEnabled(false);   // its edits would come back when it is switched on again

    const QList<QDate> cleared = ManualScoring::clearAll(p_profile);

    QVERIFY(cleared.contains(first));
    QVERIFY(cleared.contains(second));
    QVERIFY(!cleared.contains(clean));
    QVERIFY(!ManualScoring::hasEdits(p_profile->daylist.value(first)));
    sessions[1]->setEnabled(true);
    QVERIFY(!ManualScoring::hasEdits(p_profile->daylist.value(second)));
    QVERIFY(ManualScoring::clearAll(p_profile).isEmpty());

    for (const QDate &date : { first, second, clean }) delete p_profile->daylist.take(date);
}

void AnalysisIntegrationTests::testRemoveAllMarks()
{
    Machine cpap(p_profile, 82);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    const QDate date = kNightDate.addDays(95);
    Day *day = new Day();
    day->setDate(date);
    Session *s = scoredSession(&cpap, 821, m_machineRow);
    day->addSession(s);
    p_profile->daylist.insert(date, day);
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Add, CPAP_Hypopnea, 2480, 2500)));
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Mark, CPAP_ManualFlowLimit, 2600, 2700)));
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Mark, CPAP_ManualFlowLimit, 2800, 2900)));
    QCOMPARE(ManualScoring::markCount(day), 2);
    // one stretch over two sessions is stored on each: still one episode
    Session *s2 = scoredSession(&cpap, 822, m_machineRow);
    day->addSession(s2);
    QVERIFY(ManualScoring::addEdit(s2, scoringEdit(ManualScoring::Kind::Mark, CPAP_ManualFlowLimit, 2800, 2900)));
    QCOMPARE(ManualScoring::markCount(day), 2);

    QCOMPARE(ManualScoring::removeAllMarks(day), 2);
    QVERIFY(ManualScoringRepository::editsForSession(ManualScoring::keyOf(s2)).isEmpty());

    QCOMPARE(ManualScoring::markCount(day), 0);
    QVERIFY(ManualScoring::hasEdits(day));   // the other edit stays

    delete p_profile->daylist.take(date);
}

void AnalysisIntegrationTests::testStatisticsFootnote()
{
    Machine cpap(p_profile, 80);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    const QDate date = kNightDate.addDays(84);
    Day *day = new Day();
    day->setDate(date);
    Session *s = scoredSession(&cpap, 801, m_machineRow);
    day->addSession(s);
    p_profile->daylist.insert(date, day);
    QVERIFY(Statistics::manualAnalysisTable(date, date).isEmpty());
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Add, CPAP_Hypopnea, 2480, 2500)));

    // the device's table shows the device's own figures (doctor 2026-10-23): manual scoring aside
    const EventDataType corrected = day->count(CPAP_Hypopnea);
    {
        Day::DeviceFiguresOnly deviceOnly;
        QCOMPARE(day->count(CPAP_Hypopnea), day->deviceCount(CPAP_Hypopnea));
        QCOMPARE(day->ahiHours(), double(day->hours(MT_CPAP)));
    }
    QCOMPARE(day->count(CPAP_Hypopnea), corrected);   // and back after it

    // the manual analysis a table of its own: a column per night scored by hand, "manual (device)",
    // then the average of those nights
    const QString table = Statistics::manualAnalysisTable(date.addDays(-3), date);
    QVERIFY2(table.contains(ManualMark::pill()), qPrintable(table));
    QVERIFY(table.startsWith(QStringLiteral("<br>")));   // not stuck to the table above (doctor 2026-11-05)
    QVERIFY(table.contains(QLocale().toString(date, QLocale::ShortFormat)));
    const double ahi = day->count(AllAhiChannels) / day->ahiHours();
    QVERIFY2(table.contains(QStringLiteral("%1 (%2)").arg(ahi, 0, 'f', 2).arg(day->deviceAHI(), 0, 'f', 2)), qPrintable(table));
    QVERIFY(table.contains(schema::channel[CPAP_Hypopnea].fullname().toHtmlEscaped()));
    QVERIFY(table.contains(Statistics::tr("Average (%n night(s))", nullptr, 1)));
    QVERIFY(!table.contains(schema::channel[CPAP_MixedApnea].fullname().toHtmlEscaped()));   // no such events: no row
    QVERIFY(Statistics::manualAnalysisTable(date.addDays(-30), date.addDays(-20)).isEmpty());

    // a screener's night scored by hand: its column shows the REI after manual scoring and the analysis'
    Machine rs01(p_profile, 81);
    rs01.info.type = MT_OXIMETER;
    rs01.info.serial = QStringLiteral("RS01T3");
    const QDate night = date.addDays(1);
    Day *sday = new Day();
    sday->setDate(night);
    Session *ns = screenerSession(&rs01, 811);
    SessionStamp st;
    st.flowVersion = kAnalysisAlgoVersion;
    st.flowAnalyzed = true;
    st.flowSeconds = 3600;
    st.source = QStringLiteral("nasal");
    st.write(ns);
    sday->addSession(ns);
    p_profile->daylist.insert(night, sday);
    QVERIFY(ManualScoring::addEdit(ns, scoringEdit(ManualScoring::Kind::Add, CPAP_Hypopnea, 2400, 2420)));
    const QString both = Statistics::manualAnalysisTable(date, night);
    QVERIFY2(both.contains(QLocale().toString(night, QLocale::ShortFormat)), qPrintable(both));
    QVERIFY2(both.contains(QStringLiteral("4.00 (3.00)")), qPrintable(both));   // REI by hand 4, analysis 3
    QVERIFY(both.contains(Statistics::tr("REI")));
    // CPAP and screener nights averaged apart: an AHI is not an REI, nor their hours alike
    QVERIFY2(both.contains(Statistics::tr("Average AHI (%n night(s))", nullptr, 1)), qPrintable(both));
    QVERIFY(both.contains(Statistics::tr("Average REI (%n night(s))", nullptr, 1)));
    QCOMPARE(both.count(QStringLiteral("4.00 (3.00)")), 2);   // the night and its average
    QCOMPARE(both.count(QStringLiteral("%1 (%2)").arg(ahi, 0, 'f', 2).arg(day->deviceAHI(), 0, 'f', 2)), 2);
    p_profile->daylist.remove(night);
    ManualScoringRepository::removeAllForSession(ManualScoring::keyOf(ns));
    sday->removeSession(ns);
    delete ns;
    delete sday;
    p_profile->daylist.remove(date);
    ManualScoring::clearDay(day);
    delete day;
}

// edits are made on the graphs, which show the device time plus its correction
void AnalysisIntegrationTests::testScoringFollowsTimeCorrection()
{
    Machine cpap(p_profile, 81);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    cpap.rebuildCorrections({ TimeCorrectionRow { kNightDate.addDays(-10), QDate(), QStringLiteral("offset"), 600000, 0, 0.0 } });
    Day day;
    day.setDate(kNightDate);
    Session *s = scoredSession(&cpap, 811, m_machineRow);
    day.addSession(s);   // the session takes the day's night, and with it the night's correction
    QCOMPARE(s->correctionMs(), qint64(600000));
    // as shown: the OA that ends at 100 s ends at 700 s on the graph
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Remove, CPAP_Obstructive, 688, 700)));
    QCOMPARE(s->manualNotFound(), 0);
    QCOMPARE(day.count(CPAP_Obstructive), EventDataType(1));
    // the stretch shown at 750–950 s holds OA@200 and CA@300
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Exclude, 0, 750, 950)));
    QCOMPARE(day.count(CPAP_Obstructive), EventDataType(0));
    QCOMPARE(day.count(CPAP_ClearAirway), EventDataType(0));
    QCOMPARE(s->manualExcludedMs(), qint64(200000));
    // the drawn result is in graph time
    bool shown = false;
    for (const ManualScoring::EffectiveEvent &e : ManualScoring::resultFor(s).events) {
        if (e.origin == ManualScoring::Origin::Removed) shown = e.endMs == synth::kStart + 700000;
    }
    QVERIFY(shown);
    ManualScoring::clearDay(&day);
}

// an excluded stretch over a mask-off break takes out only the time that was counted
void AnalysisIntegrationTests::testExcludeSkipsMaskOff()
{
    Machine cpap(p_profile, 82);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = scoredSession(&cpap, 821, m_machineRow);
    const qint64 t0 = synth::kStart;
    s->m_slices = { SessionSlice(t0, t0 + 1800000, MaskOn), SessionSlice(t0 + 1800000, t0 + 2400000, MaskOff),
                    SessionSlice(t0 + 2400000, t0 + 3600000, MaskOn) };
    day.addSession(s);
    QVERIFY(qAbs(day.hours(MT_CPAP) - 50.0 / 60) < 1e-4);
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Exclude, 0, 1700, 2500)));
    QCOMPARE(s->manualExcludedMs(), qint64(200000));   // 1700–1800 and 2400–2500
    QVERIFY(qAbs(day.ahiHours() - (3000.0 - 200.0) / 3600) < 1e-4);
    ManualScoring::clearDay(&day);
}

// the analysis may hold only some channels of a session: scoring loads the ones it needs
void AnalysisIntegrationTests::testScoringWithPartialEvents()
{
    Machine cpap(p_profile, 83);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Session *s = scoredSession(&cpap, 831, m_machineRow);
    QVERIFY(s->StoreEventsToDatabase());
    s->TrashEvents();
    QVERIFY(s->LoadEventsFromDatabase(QSet<ChannelID> { CPAP_Hypopnea }));
    QVERIFY(s->partialEvents());
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Remove, CPAP_Obstructive, 88, 100)));
    QCOMPARE(s->manualNotFound(), 0);
    QCOMPARE(s->manualDelta().value(CPAP_Obstructive), -1);
    ManualScoringRepository::removeAllForSession(ManualScoring::keyOf(s));
    ManualScoring::refresh(s);
    s->TrashEvents();
    delete s;
}

// a night left out completely: no index at all, in RDI mode too
void AnalysisIntegrationTests::testFullyExcludedNightRdi()
{
    Machine cpap(p_profile, 84);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = scoredSession(&cpap, 841, m_machineRow);
    s->really_set_last(synth::kStart + 3599992);   // hours a float rounds up: a hair would be left
    s->setCount(CPAP_RERA, 3);
    day.addSession(s);
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Exclude, 0, -10, 4000)));
    QCOMPARE(day.ahiHours(), 0.0);
    QCOMPARE(day.calcAHI(), EventDataType(0));
    QCOMPARE(day.calcRDI(), EventDataType(0));
    ManualScoring::clearDay(&day);
}

QDataStream &operator<<(QDataStream &out, const RXItem &rx);   // statistics.cpp
QDataStream &operator>>(QDataStream &in, RXItem &rx);

// the settings rows are cached on disk: the hours the AHI counts over go with them, and a
// scoring change throws the cache away
void AnalysisIntegrationTests::testRxCacheKeepsAhiHours()
{
    const QString cache = p_profile->Get("{" + STR_GEN_DataFolder + "}/RXChanges.cache");
    QFile::remove(cache);
    Machine cpap(p_profile, 85);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    const QDate date = kNightDate.addDays(90);
    Day *day = new Day();
    day->setDate(date);
    Session *s = scoredSession(&cpap, 851, m_machineRow);
    day->addSession(s);
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Exclude, 0, 1800, 3600)));
    p_profile->daylist.insert(date, day);

    RXStatistics built;
    built.updateRXChanges();
    QVERIFY(!built.rxitems.isEmpty());
    QCOMPARE(built.rxitems.last().ahiHours, 0.5);
    // a row written to the cache and read back keeps them
    QByteArray bytes;
    {
        QDataStream out(&bytes, QIODevice::WriteOnly);
        out << built.rxitems.last();
    }
    RXItem back;
    {
        QDataStream in(bytes);
        in >> back;
    }
    QCOMPARE(back.ahiHours, 0.5);
    QCOMPARE(back.hours, 1.0);
    built.saveRXChanges();
    QVERIFY(QFile::exists(cache));

    Statistics::forgetRXChanges();
    QVERIFY(!QFile::exists(cache));

    p_profile->daylist.remove(date);
    ManualScoring::clearDay(day);
    delete day;
}

// a stretch left out across two sessions is stored with each; undoing it undoes both
void AnalysisIntegrationTests::testUndoStretchAcrossSessions()
{
    Machine cpap(p_profile, 86);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *a = scoredSession(&cpap, 861, m_machineRow);
    Session *b = scoredSession(&cpap, 862, m_machineRow);
    b->really_set_first(synth::kStart + 3600000);
    b->really_set_last(synth::kStart + 7200000);
    day.addSession(a);
    day.addSession(b);
    const ManualScoring::Edit stretch = scoringEdit(ManualScoring::Kind::Exclude, 0, 3000, 4200);
    QVERIFY(ManualScoring::addEdit(a, stretch));
    QVERIFY(ManualScoring::addEdit(b, stretch));
    const qint64 id = ManualScoringRepository::editsForSession(ManualScoring::keyOf(a)).first().id;
    QVERIFY(ManualScoring::undoEdit(&day, id));
    QVERIFY(ManualScoringRepository::editsForSession(ManualScoring::keyOf(a)).isEmpty());
    QVERIFY(ManualScoringRepository::editsForSession(ManualScoring::keyOf(b)).isEmpty());
    QVERIFY(!day.hasManualScoring());
}

// the stored daily summaries (used by the SQL reports) follow a scoring change
void AnalysisIntegrationTests::testDailySummaryFollowsScoring()
{
    Machine cpap(p_profile, 87);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    const QDate date = kNightDate.addDays(95);
    Day day;
    day.setDate(date);
    Session *s = scoredSession(&cpap, 871, m_machineRow);
    day.addSession(s);
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Add, CPAP_Hypopnea, 2480, 2500)));
    ManualScoring::storeDaySummary(&day);
    const DailySummaryData row = DailySummaryRepository().findByProfileAndDate(m_profileId, date);
    QVERIFY(row.id > 0);
    QCOMPARE(row.ahi, double(day.calcAHI()));
    ManualScoring::clearDay(&day);
}

// the list of the night's edits (Events tab and sidebar): one row per edit, a stretch kept with
// two sessions once, in graph time
void AnalysisIntegrationTests::testEditRowsListEveryEdit()
{
    Machine cpap(p_profile, 88);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *a = scoredSession(&cpap, 881, m_machineRow);
    Session *b = scoredSession(&cpap, 882, m_machineRow);
    b->really_set_first(synth::kStart + 3600000);
    b->really_set_last(synth::kStart + 7200000);
    day.addSession(a);
    day.addSession(b);
    const ManualScoring::Edit stretch = scoringEdit(ManualScoring::Kind::Exclude, 0, 3000, 4200);
    QVERIFY(ManualScoring::addEdit(a, stretch));
    QVERIFY(ManualScoring::addEdit(b, stretch));
    QVERIFY(ManualScoring::addEdit(a, scoringEdit(ManualScoring::Kind::Add, CPAP_Hypopnea, 480, 500)));
    QVERIFY(ManualScoring::addEdit(a, scoringEdit(ManualScoring::Kind::Remove, CPAP_Obstructive, 88, 100)));

    const QList<ScoringMenus::EditRow> rows = ScoringMenus::editRows(&day);
    QCOMPARE(rows.size(), 3);
    QCOMPARE(rows[0].timeMs, synth::kStart + 100000);   // in time order
    QVERIFY(rows[0].text.contains(QStringLiteral("removed")));
    QCOMPARE(rows[1].timeMs, synth::kStart + 500000);
    QVERIFY(rows[1].text.contains(QStringLiteral("Hypopnea")));
    QCOMPARE(rows[2].timeMs, synth::kStart + 3000000);   // a stretch: where it starts
    QVERIFY(rows[2].text.contains(QStringLiteral("excluded 20 min")));
    QVERIFY(rows[2].editId > 0);
    ManualScoring::clearDay(&day);
}

// the per-hour indices of the scored events add up to the corrected AHI
void AnalysisIntegrationTests::testPerHourUsesAhiHours()
{
    Machine cpap(p_profile, 89);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = scoredSession(&cpap, 891, m_machineRow);
    s->AddEventList(CPAP_FlowLimit, EVL_Event)->AddEvent(synth::kStart + 2500000, 5);
    s->setCount(CPAP_FlowLimit, 1);
    day.addSession(s);
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Exclude, 0, 1800, 3600)));   // half the hour out
    // OA@100, OA@200, CA@300, H@400 stay, over half an hour
    QCOMPARE(day.perHour(CPAP_Obstructive), 4.0);
    QCOMPARE(day.perHour(CPAP_ClearAirway), 2.0);
    QCOMPARE(day.perHour(CPAP_Hypopnea), 2.0);
    QCOMPARE(day.perHour(CPAP_Obstructive) + day.perHour(CPAP_ClearAirway) + day.perHour(CPAP_Hypopnea), double(day.calcAHI()));
    QCOMPARE(day.perHour(CPAP_FlowLimit), 1.0);   // not a scored event: over the whole hour
    ManualScoring::clearDay(&day);
}

// a type added by hand that the device never recorded still gets its index row
void AnalysisIntegrationTests::testAddedTypeListed()
{
    Machine cpap(p_profile, 90);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = scoredSession(&cpap, 901, m_machineRow);
    day.addSession(s);
    QVERIFY(!day.getSortedMachineChannels(schema::FLAG).contains(CPAP_Apnea));
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Add, CPAP_Apnea, 600, 615)));
    QVERIFY(day.getSortedMachineChannels(schema::FLAG).contains(CPAP_Apnea));
    ManualScoring::clearDay(&day);
}

// a switched-off session's edits are not listed, as they do not count
void AnalysisIntegrationTests::testEditRowsSkipDisabledSessions()
{
    Machine cpap(p_profile, 91);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    const bool clinical = p_profile->cpap->clinicalMode();
    p_profile->cpap->setClinicalMode(false);
    Day day;
    Session *a = scoredSession(&cpap, 911, m_machineRow);
    Session *b = scoredSession(&cpap, 912, m_machineRow);
    day.addSession(a);
    day.addSession(b);
    QVERIFY(ManualScoring::addEdit(a, scoringEdit(ManualScoring::Kind::Add, CPAP_Hypopnea, 480, 500)));
    QVERIFY(ManualScoring::addEdit(b, scoringEdit(ManualScoring::Kind::Add, CPAP_Hypopnea, 580, 600)));
    QCOMPARE(ScoringMenus::editRows(&day).size(), 2);
    b->setEnabled(false);
    QCOMPARE(ScoringMenus::editRows(&day).size(), 1);
    b->setEnabled(true);
    ManualScoring::clearDay(&day);
    p_profile->cpap->setClinicalMode(clinical);
}

// "change type of all OA" on a night, as the Daily menu does it
void AnalysisIntegrationTests::testBulkOnADay()
{
    Machine cpap(p_profile, 92);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = scoredSession(&cpap, 921, m_machineRow);
    day.addSession(s);
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Add, CPAP_Obstructive, 480, 500)));
    QCOMPARE(day.count(CPAP_Obstructive), EventDataType(3));
    const ManualScoring::BulkPlan plan = ManualScoring::bulkEdits(ManualScoring::resultFor(s), CPAP_Obstructive, CPAP_Hypopnea);
    QCOMPARE(plan.count, 3);
    QVERIFY(ManualScoring::applyBulk(s, plan));   // one transaction
    QCOMPARE(day.count(CPAP_Obstructive), EventDataType(0));
    QCOMPARE(day.count(CPAP_Hypopnea), EventDataType(4));
    QCOMPARE(day.count(AllAhiChannels), EventDataType(5));
    ManualScoring::clearDay(&day);
}

// Prisma writes hypopneas as OH/CH: with a stretch excluded, the indices still add up to the AHI
void AnalysisIntegrationTests::testIndicesAddUpWithMechanismHypopneas()
{
    Machine cpap(p_profile, 93);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = scoredSession(&cpap, 931, m_machineRow);
    s->AddEventList(CPAP_ObstructiveHypopnea, EVL_Event)->AddEvent(synth::kStart + 250000, 14);
    s->eventlist[CPAP_ObstructiveHypopnea].first()->AddEvent(synth::kStart + 2500000, 14);
    s->setCount(CPAP_ObstructiveHypopnea, 2);
    day.addSession(s);
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Exclude, 0, 150, 1950)));
    double sum = 0;
    for (ChannelID c : *ahiChannelGroup(AllAhiChannels)) sum += day.perHour(c);
    QVERIFY2(qAbs(sum - double(day.calcAHI())) < 1e-6, qPrintable(QStringLiteral("%1 vs %2").arg(sum).arg(day.calcAHI())));
    QCOMPARE(day.count(CPAP_ObstructiveHypopnea), EventDataType(1));   // the one at 250 s was left out
    ManualScoring::clearDay(&day);
}

namespace {
const ManualScoring::EffectiveEvent *oaAt(const ManualScoring::Result &r, qint64 originalEndMs)
{
    for (const ManualScoring::EffectiveEvent &e : r.events) {
        if (e.originalChannel == CPAP_Obstructive && e.originalEndMs == originalEndMs) return &e;
    }
    return nullptr;
}
} // namespace

// dragging a device event again changes its one Resize edit
void AnalysisIntegrationTests::testResizeEventUpdatesSameEdit()
{
    Machine cpap(p_profile, 90);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = scoredSession(&cpap, 901, m_machineRow);
    day.addSession(s);
    const qint64 t0 = synth::kStart;
    const ManualScoring::Result first = ManualScoring::resultFor(s);
    const ManualScoring::EffectiveEvent *ev = oaAt(first, t0 + 100000);
    QVERIFY(ev);
    QVERIFY(ManualScoring::resizeEvent(s, *ev, t0 + 90000, t0 + 106000));
    ManualScoring::Result r = ManualScoring::resultFor(s);
    ev = oaAt(r, t0 + 100000);
    QVERIFY(ev && ev->resizeEditId > 0);
    QCOMPARE(ev->durationSec, 16.0);
    QVERIFY(ManualScoring::resizeEvent(s, *ev, t0 + 92000, t0 + 104000));
    const QList<ManualScoring::Edit> edits = ManualScoringRepository::editsForSession(ManualScoring::keyOf(s));
    QCOMPARE(edits.size(), 1);
    QCOMPARE(edits.first().endMs, t0 + 104000);
    QCOMPARE(oaAt(ManualScoring::resultFor(s), t0 + 100000)->durationSec, 12.0);
    ManualScoring::clearDay(&day);
}

// a night with a time correction: graph times in, device times stored
void AnalysisIntegrationTests::testResizeEventCorrection()
{
    Machine cpap(p_profile, 91);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    cpap.rebuildCorrections({ TimeCorrectionRow { kNightDate.addDays(-10), QDate(), QStringLiteral("offset"), 600000, 0, 0.0 } });
    Day day;
    day.setDate(kNightDate);
    Session *s = scoredSession(&cpap, 911, m_machineRow);
    day.addSession(s);
    const qint64 t0 = synth::kStart;
    const ManualScoring::Result before = ManualScoring::resultFor(s);
    const ManualScoring::EffectiveEvent *ev = oaAt(before, t0 + 700000);   // the OA at 100 s, shown at 700 s
    QVERIFY(ev);
    QVERIFY(ManualScoring::resizeEvent(s, *ev, t0 + 690000, t0 + 706000));
    const ManualScoring::Edit stored = ManualScoringRepository::editsForSession(ManualScoring::keyOf(s)).first();
    QCOMPARE(stored.startMs, t0 + 90000);
    QCOMPARE(stored.endMs, t0 + 106000);
    QCOMPARE(stored.matchEndMs, t0 + 100000);
    QCOMPARE(oaAt(ManualScoring::resultFor(s), t0 + 700000)->endMs, t0 + 706000);
    ManualScoring::clearDay(&day);
}

// a stretch stored with two sessions: moving its edge moves both rows
void AnalysisIntegrationTests::testUpdateExcludeAcrossSessions()
{
    Machine cpap(p_profile, 92);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *a = scoredSession(&cpap, 921, m_machineRow);
    Session *b = scoredSession(&cpap, 922, m_machineRow);
    b->really_set_first(synth::kStart + 3600000);
    b->really_set_last(synth::kStart + 7200000);
    day.addSession(a);
    day.addSession(b);
    const ManualScoring::Edit stretch = scoringEdit(ManualScoring::Kind::Exclude, 0, 3000, 4200);
    QVERIFY(ManualScoring::addEdit(a, stretch));
    QVERIFY(ManualScoring::addEdit(b, stretch));
    const qint64 id = ManualScoringRepository::editsForSession(ManualScoring::keyOf(a)).first().id;
    QVERIFY(ManualScoring::updateEdit(&day, id, synth::kStart + 2800000, synth::kStart + 4200000));
    QCOMPARE(ManualScoringRepository::editsForSession(ManualScoring::keyOf(a)).first().startMs, synth::kStart + 2800000);
    QCOMPARE(ManualScoringRepository::editsForSession(ManualScoring::keyOf(b)).first().startMs, synth::kStart + 2800000);
    QCOMPARE(a->manualExcludedMs(), qint64(800000));
    ManualScoring::clearDay(&day);
}

void AnalysisIntegrationTests::testUpdateAdded()
{
    Machine cpap(p_profile, 93);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = scoredSession(&cpap, 931, m_machineRow);
    day.addSession(s);
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Add, CPAP_Hypopnea, 480, 500)));
    const EventDataType before = day.count(CPAP_Hypopnea);
    const qint64 id = ManualScoringRepository::editsForSession(ManualScoring::keyOf(s)).first().id;
    QVERIFY(ManualScoring::updateEdit(&day, id, synth::kStart + 470000, synth::kStart + 505000));
    const ManualScoring::Edit e = ManualScoringRepository::editsForSession(ManualScoring::keyOf(s)).first();
    QCOMPARE(e.startMs, synth::kStart + 470000);
    QCOMPARE(e.endMs, synth::kStart + 505000);
    QCOMPARE(day.count(CPAP_Hypopnea), before);
    ManualScoring::clearDay(&day);
}

// Overview titles across: a long name wraps on up to four lines at the usual size (doctor 2026-10-22:
// "don't shrink it"), and the graph is kept tall enough for them.
void AnalysisIntegrationTests::testOverviewTitleWraps()
{
    QFont base;
    base.setPointSize(12);
    const QString title = QStringLiteral("Ограничение потока, минуты · анализ");
    const int width = 124;
    const QFont f = gGraph::fitTitleFont(base, title, width, 4);
    QCOMPARE(f.pointSize(), 12);
    const int h = gGraph::titleHeight(f, title, width);
    QVERIFY(h > QFontMetrics(f).height() * 2);    // wrapped onto more than two lines
    QVERIFY(h <= QFontMetrics(f).height() * 4 + 4);
    // a single word wider than the column still shrinks, down to 7 pt
    QVERIFY(gGraph::fitTitleFont(base, QStringLiteral("Сверхдлиннаяподписьбезпробелов"), width, 4).pointSize() < 12);
}

// A pinned graph of OSCAR's analysis keeps its sand background: both "pinned" (the pin) and
// "analysis" stay visible (doctor 2026-10-22).
void AnalysisIntegrationTests::testPinnedAnalysisGraphKeepsColour()
{
    QCOMPARE(gGraph::plotBackground(true, true, false), gGraph::computedBackground());
    QCOMPARE(gGraph::plotBackground(true, false, false), QColor(Qt::white));
    QCOMPARE(gGraph::plotBackground(false, true, false), gGraph::computedBackground());
    QVERIFY(!gGraph::plotBackground(false, false, false).isValid());   // the view's own background
    QCOMPARE(gGraph::plotBackground(true, true, true), QColor(Qt::white));   // printed: plain
}

// One type of event, one colour: the analysis' obstructive apnea as the device's (doctor 2026-10-23);
// a profile that saved the old default colour gets the new one, a colour chosen by hand stays.
void AnalysisIntegrationTests::testAnalysisColoursMatchDevice()
{
    const QPair<ChannelID, ChannelID> pairs[] = {
        { AN_ObstructiveApnea, CPAP_Obstructive }, { AN_CentralApnea, CPAP_ClearAirway }, { AN_Apnea, CPAP_Apnea },
        { AN_Hypopnea, CPAP_Hypopnea }, { AN_ObstructiveHypopnea, CPAP_ObstructiveHypopnea },
        { AN_CentralHypopnea, CPAP_CentralHypopnea }, { AN_RERA, CPAP_RERA },
    };
    for (const auto &p : pairs) {
        QCOMPARE(schema::channel[p.first].defaultColor(), schema::channel[p.second].defaultColor());
    }
    const QColor oldDefault(0x20, 0x70, 0xa0);   // the analysis' obstructive apnea before
    QCOMPARE(analysis::storedColour(AN_ObstructiveApnea, oldDefault), schema::channel[CPAP_Obstructive].defaultColor());
    QCOMPARE(analysis::storedColour(AN_ObstructiveApnea, QColor(Qt::red)), QColor(Qt::red));
    QCOMPARE(analysis::storedColour(CPAP_Obstructive, oldDefault), oldDefault);   // not an analysis channel
}

namespace {

// A screener's session as the analysis left it: nasal flow, two apneas and a hypopnea (ends at 600,
// 1200 and 1800 s, 20 s each), over an hour from kStart.
Session *screenerSession(Machine *mach, SessionID id)
{
    Session *s = new Session(mach, id);
    const qint64 t0 = synth::kStart;
    s->really_set_first(t0);
    s->really_set_last(t0 + 3600000);
    QVector<qint16> flow(10, 0);
    s->AddEventList(OXI_NasalFlow, EVL_Waveform, 0.1f, 0, 0, 0, 1000.0)->AddWaveform(t0, flow.data(), flow.size(), 10000);
    EventList *a = s->AddEventList(AN_Apnea, EVL_Event);
    a->AddEvent(t0 + 600000, 20);
    a->AddEvent(t0 + 1200000, 20);
    s->AddEventList(AN_Hypopnea, EVL_Event)->AddEvent(t0 + 1800000, 20);
    s->setOpened(true);   // in memory: nothing to load
    return s;
}

} // namespace

// A screener's night scored by hand: the analysis' events are the base, as the device's are on a
// CPAP night (doctor 2026-10-23); its own AN_ channels stay as they are.
void AnalysisIntegrationTests::testScreenerScoringBase()
{
    Machine rs01(p_profile, 120);
    rs01.info.type = MT_OXIMETER;
    rs01.info.serial = QStringLiteral("RS01T1");
    Session *s = screenerSession(&rs01, 1201);
    QVERIFY(ManualScoring::isScreenerSession(s));
    ManualScoring::Result r = ManualScoring::resultFor(s);
    QVERIFY(r.baseIsAnalysis);
    QCOMPARE(ManualScoring::countOf(r.events, CPAP_Apnea), 2);
    QCOMPARE(ManualScoring::countOf(r.events, CPAP_Hypopnea), 1);

    ManualScoring::Edit remove;
    remove.kind = ManualScoring::Kind::Remove;
    remove.channel = CPAP_Apnea;
    remove.startMs = remove.endMs = synth::kStart + 600000;
    QVERIFY(ManualScoring::addEdit(s, remove));
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Add, CPAP_Obstructive, 2400, 2420)));
    r = ManualScoring::resultFor(s);
    QCOMPARE(r.delta.value(CPAP_Apnea), -1);
    QCOMPARE(r.delta.value(CPAP_Obstructive), 1);
    QCOMPARE(s->manualDelta().value(CPAP_Obstructive), 1);   // the day counts it
    QCOMPARE(s->eventlist.value(AN_Apnea).first()->count(), quint32(2));   // the analysis' own untouched
    ManualScoringRepository::removeAllForSession(ManualScoring::keyOf(s));
    delete s;
}

// The REI after manual scoring: the analysis' events with the edits, per hour of the analysed flow
// less the time excluded by hand; beside it the analysis' own REI.
void AnalysisIntegrationTests::testScreenerIndex()
{
    Machine rs01(p_profile, 121);
    rs01.info.type = MT_OXIMETER;
    rs01.info.serial = QStringLiteral("RS01T2");
    Session *s = screenerSession(&rs01, 1211);
    Day day;
    day.addSession(s);
    ManualScoring::ScreenerIndex i = ManualScoring::screenerIndex(&day, 3600);
    QVERIFY(i.valid);
    QCOMPARE(i.analysisRei, 3.0);
    QCOMPARE(i.rei, 3.0);
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Add, CPAP_Hypopnea, 2400, 2420)));
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Exclude, 0, 1100, 1300)));   // the 2nd apnea out
    i = ManualScoring::screenerIndex(&day, 3600);
    QCOMPARE(i.events, 3);                       // 3 − 1 excluded + 1 added
    QVERIFY(qAbs(i.hours - 3400.0 / 3600) < 1e-6);
    QVERIFY(qAbs(i.rei - 3 / (3400.0 / 3600)) < 1e-6);
    QCOMPARE(i.analysisRei, 3.0);
    QVERIFY(!ManualScoring::screenerIndex(&day, 0).valid);
    // the analysed time from the session's own stamp
    SessionStamp st;
    st.flowVersion = kAnalysisAlgoVersion;
    st.flowAnalyzed = true;
    st.flowSeconds = 3600;
    st.source = QStringLiteral("nasal");
    st.write(s);
    QVERIFY(qAbs(ManualScoring::screenerIndex(&day).rei - i.rei) < 1e-9);
    ManualScoringRepository::removeAllForSession(ManualScoring::keyOf(s));
    day.removeSession(s);
    delete s;
}

// Which session an edit at a time goes to: the CPAP's where it recorded, a screener's elsewhere.
void AnalysisIntegrationTests::testSessionForEdit()
{
    Machine cpap(p_profile, 122);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Machine rs01(p_profile, 123);
    rs01.info.type = MT_OXIMETER;
    Session *cs = scoredSession(&cpap, 1221, m_machineRow);   // kStart .. +1 h
    Session *ns = screenerSession(&rs01, 1231);
    ns->really_set_first(synth::kStart - 3600000);              // an hour before the mask
    Day day;
    day.addSession(cs);
    day.addSession(ns);
    QCOMPARE(ManualScoring::sessionForEdit(&day, synth::kStart + 600000, false), cs);
    QCOMPARE(ManualScoring::sessionForEdit(&day, synth::kStart - 600000, true), ns);   // on the nasal flow, before the mask
    QCOMPARE(ManualScoring::sessionForEdit(&day, synth::kStart + 600000, true), cs);   // under the mask the CPAP's flow scores
    day.removeSession(cs);
    day.removeSession(ns);
    Day screenerOnly;
    screenerOnly.addSession(ns);
    QCOMPARE(ManualScoring::sessionForEdit(&screenerOnly, synth::kStart + 600000, false), ns);
    screenerOnly.removeSession(ns);
    delete cs;
    delete ns;
}

// A screener's events and spans under the mask are the CPAP's time: the Daily rows leave them out,
// events by count, spans (periodic breathing) by their seconds.
void AnalysisIntegrationTests::testScreenerUnderCpap()
{
    Machine cpap(p_profile, 128);
    cpap.info.type = MT_CPAP;
    Machine rs01(p_profile, 129);
    rs01.info.type = MT_OXIMETER;
    Session *cs = scoredSession(&cpap, 1281, m_machineRow);   // kStart .. +1 h
    Session *ns = screenerSession(&rs01, 1291);                // apneas at +600, +1200 s
    ns->really_set_first(synth::kStart - 3600000);
    EventList *pb = ns->AddEventList(AN_PeriodicBreathing, EVL_Event);
    pb->AddEvent(synth::kStart - 600000, 30);   // before the mask
    pb->AddEvent(synth::kStart + 900000, 60);   // under it
    Day day;
    day.addSession(cs);
    day.addSession(ns);
    ManualScoring::UnderCpap u = ManualScoring::screenerUnderCpap(&day, AN_Apnea);
    QCOMPARE(u.events, 2);
    u = ManualScoring::screenerUnderCpap(&day, AN_PeriodicBreathing);
    QCOMPARE(u.events, 1);
    QCOMPARE(u.seconds, 60.0);
    day.removeSession(cs);
    QCOMPARE(ManualScoring::screenerUnderCpap(&day, AN_Apnea).events, 0);   // no CPAP: nothing under a mask
    day.removeSession(ns);
    delete cs;
    delete ns;
}

// A screener's edits stay with the screener (review 2026-10-24): a CPAP night's AHI, its "corrected
// by hand" and its counts do not move; each event knows whose it is, and edits to it go there.
void AnalysisIntegrationTests::testScreenerEditsStayOffCpap()
{
    Machine cpap(p_profile, 124);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Machine rs01(p_profile, 125);
    rs01.info.type = MT_OXIMETER;
    rs01.info.serial = QStringLiteral("RS01T4");
    Session *cs = scoredSession(&cpap, 1241, m_machineRow);
    Session *ns = screenerSession(&rs01, 1251);
    ns->really_set_first(synth::kStart - 3600000);
    Day day;
    day.addSession(cs);
    day.addSession(ns);
    const EventDataType apneas = day.count(CPAP_Apnea);
    ManualScoring::Edit remove;
    remove.kind = ManualScoring::Kind::Remove;
    remove.channel = CPAP_Apnea;
    remove.startMs = remove.endMs = synth::kStart + 600000;
    QVERIFY(ManualScoring::addEdit(ns, remove));
    QCOMPARE(day.count(CPAP_Apnea), apneas);       // the CPAP's figures as they were
    QVERIFY(!day.hasManualScoring());
    QVERIFY(ManualScoring::screenerIndex(&day, 3600).valid);
    QVERIFY(ManualScoring::hasBreathingEdits(&day));
    // the screener's events say so; edits to an existing event go to its own kind of session
    for (const ManualScoring::EffectiveEvent &e : ManualScoring::resultFor(ns).events) QVERIFY(e.screener);
    for (const ManualScoring::EffectiveEvent &e : ManualScoring::resultFor(cs).events) QVERIFY(!e.screener);
    QCOMPARE(ManualScoring::sessionOfKind(&day, synth::kStart + 600000, true), ns);   // under the mask, still the screener's
    QCOMPARE(ManualScoring::sessionOfKind(&day, synth::kStart + 600000, false), cs);
    ManualScoringRepository::removeAllForSession(ManualScoring::keyOf(ns));
    QVERIFY(!ManualScoring::hasBreathingEdits(&day));
    // SpO2 edits alone are no breathing edits (no REI by hand from them)
    ManualScoring::Edit desat;
    desat.kind = ManualScoring::Kind::Desat;
    desat.startMs = synth::kStart + 100000;
    desat.endMs = synth::kStart + 140000;
    QVERIFY(ManualScoring::addEdit(ns, desat));
    QVERIFY(!ManualScoring::hasBreathingEdits(&day));
    ManualScoringRepository::removeAllForSession(ManualScoring::keyOf(ns));
    day.removeSession(cs);
    day.removeSession(ns);
    delete cs;
    delete ns;
}

// A desaturation scored by hand stored with two sessions goes with one undo (review 2026-10-24).
void AnalysisIntegrationTests::testDesatUndoAllCopies()
{
    Machine cpap(p_profile, 126);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Machine oxi(p_profile, 127);
    oxi.info.type = MT_OXIMETER;
    oxi.info.serial = QStringLiteral("OXIT5");
    Session *cs = scoredSession(&cpap, 1261, m_machineRow);
    Session *os = new Session(&oxi, 1271);
    os->really_set_first(synth::kStart);
    os->really_set_last(synth::kStart + 3600000);
    os->setOpened(true);
    Day day;
    day.addSession(cs);
    day.addSession(os);
    ManualScoring::Edit e;
    e.kind = ManualScoring::Kind::Desat;
    e.startMs = synth::kStart + 600000;
    e.endMs = synth::kStart + 640000;
    QVERIFY(ManualScoring::addEdit(cs, e));
    QVERIFY(ManualScoring::addEdit(os, e));
    QCOMPARE(ManualScoring::oximetryOverrides(&day).addDesat.size(), 1);
    const qint64 id = ManualScoringRepository::editsForSession(ManualScoring::keyOf(cs)).first().id;
    QVERIFY(ManualScoring::undoEdit(&day, id));
    QVERIFY(ManualScoring::oximetryOverrides(&day).addDesat.isEmpty());   // both copies gone
    ManualScoring::clearDay(&day);
    day.removeSession(cs);
    day.removeSession(os);
    delete cs;
    delete os;
}

// A desaturation scored by hand that the analysis narrowed to the SpO2 it has is still the doctor's:
// its edit is found for the undo, rather than offered for deletion as the analysis' own.
void AnalysisIntegrationTests::testDesatEditForNarrowed()
{
    Machine oxi(p_profile, 130);
    oxi.info.type = MT_OXIMETER;
    oxi.info.serial = QStringLiteral("OXIT6");
    Session *os = new Session(&oxi, 1301);
    os->really_set_first(synth::kStart);
    os->really_set_last(synth::kStart + 3600000);
    os->setOpened(true);
    Day day;
    day.addSession(os);
    ManualScoring::Edit e;
    e.kind = ManualScoring::Kind::Desat;
    e.startMs = synth::kStart + 600000;
    e.endMs = synth::kStart + 640000;
    QVERIFY(ManualScoring::addEdit(os, e));
    const qint64 id = ManualScoringRepository::editsForSession(ManualScoring::keyOf(os)).first().id;
    QCOMPARE(ManualScoring::desatEditFor(&day, synth::kStart + 600000, synth::kStart + 640000), id);
    QCOMPARE(ManualScoring::desatEditFor(&day, synth::kStart + 605000, synth::kStart + 632000), id);   // narrowed
    QCOMPARE(ManualScoring::desatEditFor(&day, synth::kStart + 700000, synth::kStart + 720000), qint64(0));
    ManualScoring::clearDay(&day);
    day.removeSession(os);
    delete os;
}

// The doctor's pulse defaults (2026-11-05): a rise of 10, bradycardia under 50, tachycardia over 90.
// A profile that stored the former defaults gets the new ones; values set by hand stay.
void AnalysisIntegrationTests::testPulseDefaults()
{
    const AnalysisParams d;
    QCOMPARE(d.oxi.pulseRise, 10.0);
    QCOMPARE(d.oxi.bradyBpm, 50.0);
    QCOMPARE(d.oxi.tachyBpm, 90.0);
    AnalysisSettings *settings = p_profile->analysis;
    const AnalysisParams before = settings->params();
    AnalysisParams old = before;
    old.oxi.pulseRise = 6;
    old.oxi.bradyBpm = 40;
    old.oxi.tachyBpm = 110;   // set by hand: stays
    settings->setParams(old);
    settings->upgradeDefaults(1);
    QCOMPARE(settings->params().oxi.pulseRise, 10.0);
    QCOMPARE(settings->params().oxi.bradyBpm, 50.0);
    QCOMPARE(settings->params().oxi.tachyBpm, 110.0);
    settings->setParams(before);
}

// An event added by hand gets another type: the same edit, its span kept; the counts follow.
void AnalysisIntegrationTests::testRetypeAdded()
{
    Machine cpap(p_profile, 95);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = scoredSession(&cpap, 951, m_machineRow);
    day.addSession(s);
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Add, CPAP_Obstructive, 480, 500)));
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Add, CPAP_Obstructive, 600, 620)));
    const EventDataType oa = day.count(CPAP_Obstructive), h = day.count(CPAP_Hypopnea);
    const qint64 id = ManualScoringRepository::editsForSession(ManualScoring::keyOf(s)).first().id;
    QVERIFY(ManualScoring::retypeEdit(&day, id, CPAP_Hypopnea));
    const ManualScoring::Edit e = ManualScoringRepository::editsForSession(ManualScoring::keyOf(s)).first();
    QCOMPARE(e.id, id);
    QCOMPARE(e.channel, CPAP_Hypopnea);
    QCOMPARE(e.startMs, synth::kStart + 480000);
    QCOMPARE(day.count(CPAP_Obstructive), oa - 1);   // only this one changed
    QCOMPARE(day.count(CPAP_Hypopnea), h + 1);
    QVERIFY(!ManualScoring::retypeEdit(&day, id + 1000, CPAP_Hypopnea));   // no such edit
    ManualScoring::clearDay(&day);
}

// new bounds of an event in the list of edits: the type, the length before and after
void AnalysisIntegrationTests::testEditRowResize()
{
    Machine cpap(p_profile, 94);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = scoredSession(&cpap, 941, m_machineRow);
    day.addSession(s);
    const qint64 t0 = synth::kStart;
    const ManualScoring::Result r = ManualScoring::resultFor(s);
    QVERIFY(ManualScoring::resizeEvent(s, *oaAt(r, t0 + 100000), t0 + 90000, t0 + 106000));
    const QList<ScoringMenus::EditRow> rows = ScoringMenus::editRows(&day);
    QCOMPARE(rows.size(), 1);
    QCOMPARE(rows[0].text, QStringLiteral("%1: %2 → %3 s").arg(schema::channel[CPAP_Obstructive].label(),
                                                                QLocale().toString(12.0, 'f', 1), QLocale().toString(16.0, 'f', 1)));
    QCOMPARE(rows[0].timeMs, t0 + 106000);
    ManualScoring::clearDay(&day);
}

// (a graph view needs the preferences this class sets up)
namespace {
void scoringEscape(gGraphView &view)
{
    QKeyEvent press(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(&view, &press);
    QKeyEvent release(QEvent::KeyRelease, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(&view, &release);
}
} // namespace

// Esc during a drag cancels the drag; the next Esc leaves the mode
void AnalysisIntegrationTests::testScoringDragEsc()
{
    gGraphView view;
    view.setScoringMode(true);
    view.setScoringDrag(true);
    QSignalSpy exit(&view, &gGraphView::scoringModeExitRequested);
    scoringEscape(view);
    QVERIFY(!view.scoringDrag());
    QCOMPARE(exit.count(), 0);
    scoringEscape(view);
    QCOMPARE(exit.count(), 1);
}

void AnalysisIntegrationTests::testScoringDragClearedOnModeOff()
{
    gGraphView view;
    view.setScoringMode(true);
    view.setScoringDrag(true);
    view.setScoringMode(false);
    QVERIFY(!view.scoringDrag());
}

// a stretch dragged into the next session is stored with it too, and leaves it when dragged back
void AnalysisIntegrationTests::testUpdateExcludeIntoNextSession()
{
    Machine cpap(p_profile, 95);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *a = scoredSession(&cpap, 951, m_machineRow);
    Session *b = scoredSession(&cpap, 952, m_machineRow);
    b->really_set_first(synth::kStart + 3600000);
    b->really_set_last(synth::kStart + 7200000);
    day.addSession(a);
    day.addSession(b);
    QVERIFY(ManualScoring::addEdit(a, scoringEdit(ManualScoring::Kind::Exclude, 0, 3000, 3500)));
    const qint64 id = ManualScoringRepository::editsForSession(ManualScoring::keyOf(a)).first().id;
    QVERIFY(ManualScoring::updateEdit(&day, id, synth::kStart + 3000000, synth::kStart + 4200000));
    QCOMPARE(ManualScoringRepository::editsForSession(ManualScoring::keyOf(b)).size(), 1);
    QCOMPARE(b->manualExcludedMs(), qint64(600000));
    QVERIFY(ManualScoring::updateEdit(&day, id, synth::kStart + 3000000, synth::kStart + 3400000));
    QVERIFY(ManualScoringRepository::editsForSession(ManualScoring::keyOf(b)).isEmpty());
    QCOMPARE(a->manualExcludedMs(), qint64(400000));
    ManualScoring::clearDay(&day);
}

// The "OSCAR analysis" switch: off for a profile that never set it.
void AnalysisIntegrationTests::testAnalysisShownDefaultOff()
{
    const bool before = p_profile->analysis->shown();
    p_profile->analysis->setShown(false);
    QVERIFY(!analysis::analysisShown());
    p_profile->analysis->setShown(true);
    QVERIFY(p_profile->analysis->shown());
    QVERIFY(analysis::analysisShown());
    // a profile without the key: the settings start with it off
    p_profile->p_preferences.remove(STR_AN_Shown);
    AnalysisSettings fresh(p_profile);
    QVERIFY(!fresh.shown());
    p_profile->analysis->setShown(before);
}

// Hidden, the stored analysis reaches no page: the service gives no rows, the night summary no
// analysis figures; shown again, they are back.
void AnalysisIntegrationTests::testHiddenAnalysisLeavesPages()
{
    Machine cpap(p_profile, 46);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    const QDate date = kNightDate.addDays(7);
    Day *day = p_profile->addDay(date);
    day->OpenSummary();
    Session *cs = hypopneaSession(&cpap, 65, m_machineRow);
    analyzeSession(cs, AnalysisParams());
    day->addSession(cs);
    const auto cleanup = qScopeGuard([date, day]() {
        p_profile->analysis->setShown(true);
        p_profile->daylist.remove(date);
        delete day;
    });
    p_profile->analysis->resetToDefaults();
    p_profile->analysis->setShown(true);
    AnalysisService service;
    service.reloadSettings();
    service.updateDays(service.outdatedDays());
    QVERIFY(service.row(date).id > 0);
    QVERIFY(buildNightSummaryFor(p_profile, &service, date, date, false).hasAnalysisAhi);

    p_profile->analysis->setShown(false);
    QCOMPARE(service.row(date).id, qint64(0));
    QVERIFY(service.rows(date, date).isEmpty());
    QVERIFY(!buildNightSummaryFor(p_profile, &service, date, date, false).hasAnalysisAhi);
    QCOMPARE(service.outdatedCount(), 0);   // the computation is not touched

    // nights waiting for the analysis are not offered while it is hidden
    AnalysisParams strict;
    strict.flow.minEventSec = 20;
    p_profile->analysis->setParams(strict);
    service.reloadSettings();
    QVERIFY(service.outdatedCount() > 0);
    QCOMPARE(buildNightSummaryFor(p_profile, &service, date, date, true).outdatedAnalysis, 0);
    p_profile->analysis->resetToDefaults();
    service.reloadSettings();

    p_profile->analysis->setShown(true);
    QVERIFY(service.row(date).id > 0);
}

// A hidden analysis graph counts as empty, so the view skips it; the user's own choice to show it
// stays as it was.
void AnalysisIntegrationTests::testSuppressedGraphIsEmpty()
{
    gGraph graph(QStringLiteral("SuppressTest"), nullptr, QStringLiteral("t"), QString(), 50, 0);
    graph.AddLayer(new gLineChart(CPAP_FlowRate));
    graph.setVisible(true);
    const bool emptyBefore = graph.isEmpty();
    graph.setSuppressed(true);
    QVERIFY(graph.isEmpty());
    QVERIFY(graph.visible());
    graph.setSuppressed(false);
    QCOMPARE(graph.isEmpty(), emptyBefore);
}

void AnalysisIntegrationTests::testChannelShown()
{
    QVERIFY(Daily::channelShown(CPAP_Obstructive, false));
    QVERIFY(Daily::channelShown(CPAP_Obstructive, true));
    QVERIFY(schema::channel[AN_Hypopnea].isComputed());
    QVERIFY(!Daily::channelShown(AN_Hypopnea, false));
    QVERIFY(Daily::channelShown(AN_Hypopnea, true));
    // the same, for the open profile's switch (graph flags, search, Time at Pressure)
    p_profile->analysis->setShown(false);
    QVERIFY(!analysis::channelShown(AN_Desaturation));
    QVERIFY(analysis::channelShown(OXI_SPO2Drop));
    p_profile->analysis->setShown(true);
    QVERIFY(analysis::channelShown(AN_Desaturation));
}

void AnalysisIntegrationTests::testPresetsWithoutAnalysis()
{
    QVERIFY(!OverviewPresets::presets(false).contains(OverviewPresets::Analysis));
    QVERIFY(OverviewPresets::presets(true).contains(OverviewPresets::Analysis));
    QCOMPARE(OverviewPresets::shownPreset(OverviewPresets::Analysis, false), OverviewPresets::All);
    QCOMPARE(OverviewPresets::shownPreset(OverviewPresets::Analysis, true), OverviewPresets::Analysis);
    QCOMPARE(OverviewPresets::shownPreset(OverviewPresets::Oxygen, false), OverviewPresets::Oxygen);
}

// The doctor's report with the analysis hidden: no analysis, and the oximeter nights counted from
// the oximeter's own data (they came from the analysis rows).
void AnalysisIntegrationTests::testDoctorReportHiddenAnalysis()
{
    const qint64 oxiRow = insertRow(QStringLiteral("INSERT INTO machines (profile_id, machine_id, loader_name, machine_type, serial_number) "
                                                   "VALUES (?, 3005, 'TestOxi', ?, 'OX4')"), { m_profileId, int(MT_OXIMETER) });
    Machine cpap(p_profile, 66);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Machine oxi(p_profile, 67);
    oxi.info.type = MT_OXIMETER;
    oxi.setDatabaseId(oxiRow);
    const QDate date = kNightDate.addDays(70);
    Day *day = new Day();
    day->setDate(date);
    day->addSession(hypopneaSession(&cpap, 94, m_machineRow));
    day->addSession(oximetrySession(&oxi, 95, oxiRow));
    p_profile->daylist.insert(date, day);
    const auto cleanup = qScopeGuard([date, day]() {
        p_profile->analysis->setShown(true);
        p_profile->daylist.remove(date);
        delete day;
    });
    p_profile->analysis->setShown(false);
    Statistics stats;
    const DoctorReport r = stats.doctorReport(date, date);
    QVERIFY(!r.analysisShown);
    QCOMPARE(r.oximetryNights, 1);
    QCOMPARE(r.analysisMissing, 0);
}

namespace {

//! scoredSession() plus two hypopneas of OSCAR's analysis.
Session *sessionWithAnalysis(Machine *mach, SessionID id, qint64 machineRow)
{
    Session *s = scoredSession(mach, id, machineRow);
    const qint64 t0 = synth::kStart;
    s->AddEventList(AN_Hypopnea, EVL_Event)->AddEvent(t0 + 500000, 15);
    s->eventlist[AN_Hypopnea].first()->AddEvent(t0 + 600000, 18);
    s->setCount(AN_Hypopnea, 2);
    s->UpdateSummaries();   // the machine learns the session's channels
    return s;
}

} // namespace

// The device's own counts leave the manual edits out.
void AnalysisIntegrationTests::testDeviceCounts()
{
    Machine cpap(p_profile, 91);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = scoredSession(&cpap, 911, m_machineRow);
    day.addSession(s);
    s->setManualScoring({ { CPAP_Obstructive, -1 } }, 0, 0, true);
    QCOMPARE(day.deviceCount(CPAP_Obstructive), EventDataType(2));
    QCOMPARE(day.count(CPAP_Obstructive), EventDataType(1));
    QVERIFY(qAbs(day.devicePerHour(CPAP_Obstructive) - 2.0 / day.hours(MT_CPAP)) < 1e-6);
    s->setManualScoring({}, 0, 0, false);
}

void AnalysisIntegrationTests::testDeviceCountSkipsDisabled()
{
    Machine cpap(p_profile, 92);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = scoredSession(&cpap, 921, m_machineRow);
    day.addSession(s);
    s->setEnabled(false);
    QCOMPARE(day.deviceCount(CPAP_Obstructive), EventDataType(0));
    s->setEnabled(true);
}

// The index table: the device's rows with the device's figures, then OSCAR's analysis under its heading.
void AnalysisIntegrationTests::testIndicesDeviceThenAnalysis()
{
    Machine cpap(p_profile, 93);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = sessionWithAnalysis(&cpap, 931, m_machineRow);
    day.addSession(s);
    s->setManualScoring({ { CPAP_Obstructive, -1 } }, 0, 0, true);

    QHash<ChannelID, EventDataType> values;
    const QString html = Daily::indicesHtml(&day, true, values);
    const int device = html.indexOf(schema::channel[CPAP_Obstructive].fullname());
    const int heading = html.indexOf(QStringLiteral("OSCAR analysis"));
    const int an = html.indexOf(QStringLiteral(">%1<").arg(analysis::channelBaseName(AN_Hypopnea)));
    QVERIFY2(device >= 0 && heading > device && an > heading, qPrintable(html));
    QVERIFY(html.contains(QString::number(2.0 / day.hours(MT_CPAP), 'f', 2)));
    QVERIFY(html.contains(QStringLiteral("#7F77DD"), Qt::CaseInsensitive));
    QVERIFY(!html.contains(QStringLiteral("· analysis")));
    // an empty row sets the analysis block apart from the device's (doctor 2026-10-23)
    QVERIFY(Daily::blockSeparatorRow(2).contains(QStringLiteral("colspan=2")));
    QVERIFY(html.contains(Daily::blockSeparatorRow(2) + AnalysisMark::headingRow(QStringLiteral("OSCAR analysis"), 2)));

    const QString hidden = Daily::indicesHtml(&day, false, values);
    QVERIFY(!hidden.contains(QStringLiteral("OSCAR analysis")));
    QVERIFY(!hidden.contains(analysis::channelBaseName(AN_Hypopnea) + QStringLiteral("<")));
    s->setManualScoring({}, 0, 0, false);
}

// Manual scoring in the index table: the device's rows only for what it records, the types
// scored by hand under a «Manual analysis» heading with its own mark (doctor 2026-10-16).
void AnalysisIntegrationTests::testIndicesManualGroup()
{
    Machine cpap(p_profile, 96);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = scoredSession(&cpap, 961, m_machineRow);
    day.addSession(s);
    QHash<ChannelID, EventDataType> values;
    QVERIFY(!Daily::indicesHtml(&day, false, values).contains(QStringLiteral("Manual analysis")));

    s->setManualScoring({ { CPAP_Obstructive, -1 }, { CPAP_ObstructiveHypopnea, 2 } }, 0, 0, true);
    const QString html = Daily::indicesHtml(&day, false, values);
    const int heading = html.indexOf(QStringLiteral("Manual analysis"));
    QVERIFY2(heading > 0, qPrintable(html));
    QVERIFY(html.contains(Daily::blockSeparatorRow(2) + ManualMark::headingRow(QStringLiteral("Manual analysis"), 2)));
    QVERIFY(html.contains(ManualMark::pill()));
    const QString oh = schema::channel[CPAP_ObstructiveHypopnea].fullname();
    QVERIFY2(html.indexOf(oh) > heading, qPrintable(html));   // OH only under the heading: the device records none
    QVERIFY(html.indexOf(schema::channel[CPAP_Obstructive].fullname(), heading) > heading);   // OA changed by hand
    s->setManualScoring({}, 0, 0, false);
}

void AnalysisIntegrationTests::testIndicesWithoutCpap()
{
    const qint64 oxiRow = insertRow(QStringLiteral("INSERT INTO machines (profile_id, machine_id, loader_name, machine_type, serial_number) "
                                                   "VALUES (?, 3094, 'TestOxi', ?, 'OX94')"), { m_profileId, int(MT_OXIMETER) });
    Machine oxi(p_profile, 94);
    oxi.info.type = MT_OXIMETER;
    oxi.setDatabaseId(oxiRow);
    Day day;
    day.addSession(oximetrySession(&oxi, 941, oxiRow));
    QHash<ChannelID, EventDataType> values;
    const QString html = Daily::indicesHtml(&day, true, values);
    QVERIFY(!html.contains(QStringLiteral("OSCAR analysis")));
}

// The «Manual analysis» page lists device → after manual scoring for the types with edits.
void AnalysisIntegrationTests::testManualCountsHtml()
{
    Machine cpap(p_profile, 95);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = scoredSession(&cpap, 951, m_machineRow);
    day.addSession(s);
    QVERIFY(Daily::manualCountsHtml(&day).isEmpty());
    s->setManualScoring({ { CPAP_Obstructive, -1 } }, 0, 0, true);
    const QString html = Daily::manualCountsHtml(&day);
    QVERIFY(html.contains(schema::channel[CPAP_Obstructive].fullname()));
    QVERIFY(html.contains(QStringLiteral("→")));
    QVERIFY(!html.contains(schema::channel[CPAP_Hypopnea].fullname()));
    s->setManualScoring({}, 0, 0, false);
}

void AnalysisIntegrationTests::testManualPageCounts()
{
    const QString html = Daily::manualAnalysisHtml(QStringLiteral("XBLOCK"), 3.86, 3.71, QStringLiteral("AHI"), true, QStringLiteral("COUNTS"));
    const int ahi = html.indexOf(QStringLiteral("AHI after manual scoring"));
    const int counts = html.indexOf(QStringLiteral("COUNTS"));
    QVERIFY2(ahi >= 0 && counts > ahi && html.indexOf(QStringLiteral("XBLOCK")) > counts, qPrintable(html));
}

namespace {

QStringList topLevelTexts(QTreeWidget &tree)
{
    QStringList out;
    for (int i = 0; i < tree.topLevelItemCount(); ++i) out << tree.topLevelItem(i)->text(0);
    return out;
}

int indexStarting(const QStringList &texts, const QString &start)
{
    for (int i = 0; i < texts.size(); ++i) {
        if (texts[i].startsWith(start)) return i;
    }
    return -1;
}

} // namespace

// Device events, then OSCAR's analysis under its heading, then manual scoring under its heading.
void AnalysisIntegrationTests::testTreeGroups()
{
    Machine cpap(p_profile, 96);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = sessionWithAnalysis(&cpap, 961, m_machineRow);
    day.addSession(s);
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Remove, CPAP_Obstructive, 88, 100)));

    QTreeWidget tree;
    Daily::UpdateEventsTree(&tree, &day, true);
    const QStringList t = topLevelTexts(tree);
    const int device = indexStarting(t, schema::channel[CPAP_Obstructive].fullname());
    const int start = t.indexOf(QStringLiteral("Session Start Times"));
    const int end = t.indexOf(QStringLiteral("Session End Times"));
    const int anHead = t.indexOf(QStringLiteral("OSCAR analysis"));
    const int an = t.indexOf(analysis::channelBaseName(AN_Hypopnea) + QStringLiteral(" 2 events"));
    const int manualHead = t.indexOf(QStringLiteral("Manual scoring"));
    const int edits = indexStarting(t, QStringLiteral("Edits (1)"));
    QVERIFY2(device >= 0 && start > device && end > start && anHead > end && an > anHead && manualHead > an && edits > manualHead,
             qPrintable(t.join(QStringLiteral(" | "))));
    QVERIFY(!(tree.topLevelItem(anHead)->flags() & Qt::ItemIsSelectable));
    QVERIFY(!(tree.topLevelItem(manualHead)->flags() & Qt::ItemIsSelectable));
    QCOMPARE(Daily::treeNodeFor(&tree, AN_Hypopnea), tree.topLevelItem(an));
    QCOMPARE(Daily::treeNodeFor(&tree, CPAP_Obstructive), tree.topLevelItem(device));

    ManualScoringRepository::removeAllForSession(ManualScoring::keyOf(s));
    ManualScoring::refresh(s);
}

void AnalysisIntegrationTests::testTreeAnalysisHidden()
{
    Machine cpap(p_profile, 97);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = sessionWithAnalysis(&cpap, 971, m_machineRow);
    day.addSession(s);
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Remove, CPAP_Obstructive, 88, 100)));

    QTreeWidget tree;
    Daily::UpdateEventsTree(&tree, &day, false);
    const QStringList t = topLevelTexts(tree);
    QVERIFY(!t.contains(QStringLiteral("OSCAR analysis")));
    QCOMPARE(Daily::treeNodeFor(&tree, AN_Hypopnea), static_cast<QTreeWidgetItem *>(nullptr));
    QVERIFY(t.contains(QStringLiteral("Manual scoring")));

    ManualScoringRepository::removeAllForSession(ManualScoring::keyOf(s));
    ManualScoring::refresh(s);
}

void AnalysisIntegrationTests::testTreeWithoutEdits()
{
    Machine cpap(p_profile, 98);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    day.addSession(sessionWithAnalysis(&cpap, 981, m_machineRow));
    QTreeWidget tree;
    Daily::UpdateEventsTree(&tree, &day, true);
    const QStringList t = topLevelTexts(tree);
    QVERIFY(!t.contains(QStringLiteral("Manual scoring")));
    QVERIFY(t.contains(QStringLiteral("OSCAR analysis")));
}

void AnalysisIntegrationTests::testTreeWithoutCpap()
{
    const qint64 oxiRow = insertRow(QStringLiteral("INSERT INTO machines (profile_id, machine_id, loader_name, machine_type, serial_number) "
                                                   "VALUES (?, 3099, 'TestOxi', ?, 'OX99')"), { m_profileId, int(MT_OXIMETER) });
    Machine oxi(p_profile, 99);
    oxi.info.type = MT_OXIMETER;
    oxi.setDatabaseId(oxiRow);
    Day day;
    day.addSession(oximetrySession(&oxi, 991, oxiRow));
    QTreeWidget tree;
    Daily::UpdateEventsTree(&tree, &day, true);
    const QStringList t = topLevelTexts(tree);
    QVERIFY(!t.contains(QStringLiteral("OSCAR analysis")));
    QVERIFY(!t.contains(QStringLiteral("Manual scoring")));
}

// Statistics names an analysis row plainly and marks it; the print version stays readable without colour.
void AnalysisIntegrationTests::testStatisticsAnalysisLabel()
{
    QCOMPARE(Statistics::analysisLabel(QStringLiteral("ahi"), false), Statistics::analysisRowLabel(Statistics::tr("AHI"), false));
    QVERIFY(Statistics::analysisRowLabel(QStringLiteral("X"), false).contains(AnalysisMark::barMark() + QStringLiteral("X ") + AnalysisMark::pill()));
    QVERIFY(Statistics::analysisLabel(QStringLiteral("ahi"), true).contains(QStringLiteral("[analysis]")));
    QVERIFY(!Statistics::analysisLabel(QStringLiteral("hi"), false).contains(QStringLiteral("(analysis)")));
    // a period with a sleep screener's nights: the index is an AHI or an REI
    QVERIFY(Statistics::analysisLabel(QStringLiteral("ahi"), false, true).contains(Statistics::tr("AHI / REI")));
    QCOMPARE(Statistics::analysisLabel(QStringLiteral("hi"), false, true), Statistics::analysisLabel(QStringLiteral("hi"), false));
}

// The tree shows the device's events as recorded: a type whose events were all removed by hand stays.
void AnalysisIntegrationTests::testTreeCountsDevice()
{
    Machine cpap(p_profile, 89);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = sessionWithAnalysis(&cpap, 891, m_machineRow);
    day.addSession(s);
    s->setManualScoring({ { CPAP_Obstructive, -2 } }, 0, 0, true);
    QTreeWidget tree;
    Daily::UpdateEventsTree(&tree, &day, true);
    QTreeWidgetItem *node = Daily::treeNodeFor(&tree, CPAP_Obstructive);
    QVERIFY(node != nullptr);
    QVERIFY2(node->text(0).contains(QStringLiteral("2 events")), qPrintable(node->text(0)));
    QCOMPARE(node->childCount(), 2);
    QHash<ChannelID, EventDataType> values;
    QVERIFY(!Daily::indicesHtml(&day, true, values).contains(QStringLiteral("border-left")));
    s->setManualScoring({}, 0, 0, false);
}

// The OAHI / CAHI line under the AHI frame follows the device, like the rows beside it.
void AnalysisIntegrationTests::testDeviceOahiCahi()
{
    Machine cpap(p_profile, 88);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = scoredSession(&cpap, 881, m_machineRow);
    day.addSession(s);
    s->setManualScoring({ { CPAP_Obstructive, -1 } }, 0, 0, true);
    const double h = day.hours(MT_CPAP);
    QVERIFY(qAbs(day.deviceOAHI() - 3.0 / h) < 1e-4);   // OA 2 + H 1, as the device scored them
    QVERIFY(qAbs(day.deviceCAHI() - 1.0 / h) < 1e-4);
    QVERIFY(day.calcOAHI() < day.deviceOAHI());          // the corrected one is lower
    s->setManualScoring({}, 0, 0, false);
}

// The mark after a section's name stays outside the link that folds the section.
void AnalysisIntegrationTests::testSectionHeaderMarkOutsideLink()
{
    const QString html = Daily::lsbHeaderHtml(QStringLiteral("Analysis"), 3, AnalysisMark::pill());
    const int link = html.indexOf(QStringLiteral("</a>"));
    QVERIFY(link >= 0 && html.indexOf(AnalysisMark::pill()) > link);
}


// The long slider above the graphs: where the shown window sits in the night, in seconds.
void AnalysisIntegrationTests::testNightScroll()
{
    const qint64 first = 1000000000000LL, last = first + 8 * 3600000LL;
    // the whole night shown: nothing to scroll
    Daily::NightScroll all = Daily::nightScroll(first, last, first, last);
    QVERIFY(!all.enabled);
    // the second hour shown
    Daily::NightScroll s = Daily::nightScroll(first, last, first + 3600000, first + 7200000);
    QVERIFY(s.enabled);
    QCOMPARE(s.pageStep, 3600);
    QCOMPARE(s.value, 3600);
    QCOMPARE(s.maximum, 8 * 3600 - 3600);
    // moved to the end: the same width, ending with the night
    const QPair<qint64, qint64> r = Daily::scrolledRange(first, first + 3600000, first + 7200000, s.maximum);
    QCOMPARE(r.first, last - 3600000);
    QCOMPARE(r.second, last);
}

// A marked flow limitation stretch moves by its edge and is undone like an excluded one.
void AnalysisIntegrationTests::testMarkMoveAndUndo()
{
    Machine cpap(p_profile, 87);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = scoredSession(&cpap, 871, m_machineRow);
    day.addSession(s);
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Mark, CPAP_ManualFlowLimit, 100, 200)));
    ManualScoring::Result r = ManualScoring::resultFor(s);
    QCOMPARE(r.flowLimitedMs, qint64(100000));
    const qint64 id = r.markEdits.first().editId;
    QVERIFY(ManualScoring::updateEdit(&day, id, synth::kStart + 100000, synth::kStart + 250000));
    r = ManualScoring::resultFor(s);
    QCOMPARE(r.flowLimitedMs, qint64(150000));
    QCOMPARE(ManualScoring::flowLimitedMs(&day), qint64(150000));
    QVERIFY(ManualScoring::undoEdit(&day, r.markEdits.first().editId));
    QCOMPARE(ManualScoring::resultFor(s).flowLimitedMs, qint64(0));
    ManualScoringRepository::removeAllForSession(ManualScoring::keyOf(s));
    ManualScoring::refresh(s);
}

// The Manual analysis page: the share of the night and the minutes marked as flow limitation.
void AnalysisIntegrationTests::testManualFlowLine()
{
    Machine cpap(p_profile, 86);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = scoredSession(&cpap, 861, m_machineRow);   // one hour
    day.addSession(s);
    QVERIFY(Daily::manualFlowHtml(&day).isEmpty());
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Mark, CPAP_ManualFlowLimit, 600, 1140)));   // 9 min
    const QString html = Daily::manualFlowHtml(&day);
    QVERIFY2(html.contains(QStringLiteral("Flow limitation (manual scoring): 15% of the night, 9 min")), qPrintable(html));
    ManualScoringRepository::removeAllForSession(ManualScoring::keyOf(s));
    ManualScoring::refresh(s);
}

void AnalysisIntegrationTests::testManualFlowLineWithoutHours()
{
    Day day;
    QVERIFY(Daily::manualFlowHtml(&day).isEmpty());
    QVERIFY(Daily::manualFlowHtml(nullptr).isEmpty());
}

// Marks are stored in device time and drawn in graph time, like the excluded stretches.
void AnalysisIntegrationTests::testMarksFollowTimeCorrection()
{
    Machine cpap(p_profile, 85);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    cpap.rebuildCorrections({ TimeCorrectionRow { kNightDate.addDays(-10), QDate(), QStringLiteral("offset"), 600000, 0, 0.0 } });
    Day day;
    day.setDate(kNightDate);
    Session *s = scoredSession(&cpap, 851, m_machineRow);
    day.addSession(s);
    QCOMPARE(s->correctionMs(), qint64(600000));
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Mark, CPAP_ManualFlowLimit, 750, 950)));   // as shown
    const ManualScoring::Result r = ManualScoring::resultFor(s);
    QCOMPARE(r.markEdits.first().startMs, synth::kStart + 750000);
    QCOMPARE(r.flowLimitedSpans.first(), qMakePair(synth::kStart + 750000, synth::kStart + 950000));
    QCOMPARE(r.flowLimitedMs, qint64(200000));
    ManualScoringRepository::removeAllForSession(ManualScoring::keyOf(s));
    ManualScoring::refresh(s);
}

// A night with nothing but marks is not "corrected by hand": the AHI and the reports stay the device's.
void AnalysisIntegrationTests::testMarksOnlyNotCorrected()
{
    Machine cpap(p_profile, 84);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Day day;
    Session *s = scoredSession(&cpap, 841, m_machineRow);
    day.addSession(s);
    QVERIFY(ManualScoring::addEdit(s, scoringEdit(ManualScoring::Kind::Mark, CPAP_ManualFlowLimit, 100, 200)));
    QVERIFY(!s->hasManualScoring());
    QVERIFY(!day.hasManualScoring());
    QVERIFY(ManualScoring::hasEdits(&day));               // the Manual page still lists it
    QCOMPARE(ManualScoring::flowLimitedMs(&day), qint64(100000));
    ManualScoring::loadSummary(s);                          // as when the profile opens again
    QVERIFY(!s->hasManualScoring());
    QCOMPARE(ManualScoring::flowLimitedMs(&day), qint64(100000));
    ManualScoringRepository::removeAllForSession(ManualScoring::keyOf(s));
    ManualScoring::refresh(s);
}

// «Артефакт» / «Не артефакт» on a night with a CPAP and an aligned oximeter (its clock corrected):
// one stretch, one row, one undo, one move, and no "corrected by hand" for the CPAP's figures.
void AnalysisIntegrationTests::testStretchAcrossCpapAndCorrectedOximeter()
{
    Machine cpap(p_profile, 83);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Machine oxi(p_profile, 84);
    oxi.info.type = MT_OXIMETER;
    oxi.rebuildCorrections({ TimeCorrectionRow { kNightDate.addDays(-10), QDate(), QStringLiteral("offset"), -420000, 0, 0.0 } });
    Day day;
    day.setDate(kNightDate);
    Session *cs = scoredSession(&cpap, 831, m_machineRow);
    day.addSession(cs);
    Session *os = new Session(&oxi, 841);
    EventList *el = os->AddEventList(OXI_SPO2, EVL_Event);
    el->AddEvent(synth::kStart, 96);
    el->AddEvent(synth::kStart + 4000000, 96);
    os->really_set_first(synth::kStart);
    os->really_set_last(synth::kStart + 4000000);
    day.addSession(os);
    QCOMPARE(os->correctionMs(), qint64(-420000));
    auto onBoth = [&](ManualScoring::Kind kind, qint64 from, qint64 to) {
        ManualScoring::Edit e;
        e.kind = kind;
        e.startMs = synth::kStart + from;
        e.endMs = synth::kStart + to;
        for (Session *s : { cs, os }) QVERIFY(ManualScoring::addEdit(s, e));
    };
    auto idOf = [&](ManualScoring::Kind kind) {
        for (const ManualScoring::Edit &e : ManualScoringRepository::editsForSession(ManualScoring::keyOf(cs))) {
            if (e.kind == kind) return e.id;
        }
        return qint64(0);
    };
    auto rowsOf = [&](const QString &prefix) {
        int n = 0;
        for (const ScoringMenus::EditRow &r : ScoringMenus::editRows(&day)) n += r.text.startsWith(prefix) ? 1 : 0;
        return n;
    };

    onBoth(ManualScoring::Kind::Keep, 1000000, 1100000);
    QVERIFY(!day.hasManualScoring());   // «Не артефакт» changes no event count
    QCOMPARE(ManualScoring::oximetryOverrides(&day).keep.size(), 1);
    QCOMPARE(rowsOf(QStringLiteral("not an artifact")), 1);
    QVERIFY(ManualScoring::undoEdit(&day, idOf(ManualScoring::Kind::Keep)));
    QVERIFY(ManualScoring::oximetryOverrides(&day).keep.isEmpty());   // every copy went

    onBoth(ManualScoring::Kind::Exclude, 1500000, 1600000);
    QCOMPARE(rowsOf(QStringLiteral("excluded")), 1);
    QVERIFY(ManualScoring::updateEdit(&day, idOf(ManualScoring::Kind::Exclude), synth::kStart + 1500000, synth::kStart + 1700000));
    const OxiOverrides moved = ManualScoring::oximetryOverrides(&day);
    QCOMPARE(moved.exclude.size(), 1);   // both copies moved together
    QCOMPARE(moved.exclude[0].end, synth::kStart + 1700000);
    QVERIFY(ManualScoring::undoEdit(&day, idOf(ManualScoring::Kind::Exclude)));
    QVERIFY(ManualScoring::oximetryOverrides(&day).exclude.isEmpty());
    ManualScoring::clearDay(&day);
}

// The grey aAR band on the SpO2 graph follows the day's analysis: «Не артефакт» takes it away.
void AnalysisIntegrationTests::testDayArtifactsDrawnAfterCorrections()
{
    Machine mach(p_profile, 27);
    mach.info.type = MT_OXIMETER;
    Session *sess = new Session(&mach, 8);
    EventList *el = sess->AddEventList(OXI_SPO2, EVL_Event);
    const qint64 t0 = synth::kStart;
    el->AddEvent(t0, 96);
    el->AddEvent(t0 + 300000, 91);   // the probe: 5 points in a second, back 10 s later
    el->AddEvent(t0 + 310000, 96);
    el->AddEvent(t0 + 900000, 96);
    sess->really_set_first(t0);
    sess->really_set_last(t0 + 900000);
    Day day;
    day.setDate(QDate(2026, 3, 5));
    day.addSession(sess);
    const AnalysisParams params;
    analyzeDay(&day, params);
    QCOMPARE(eventCount(*sess, AN_OxiArtifact), 1);

    ManualScoring::Edit e;
    e.kind = ManualScoring::Kind::Keep;
    e.startMs = t0 + 290000;
    e.endMs = t0 + 330000;
    QVERIFY(ManualScoring::addEdit(sess, e));
    analyzeDay(&day, params);
    QCOMPARE(eventCount(*sess, AN_OxiArtifact), 0);
    ManualScoringRepository::removeAllForSession(ManualScoring::keyOf(sess));
}

namespace {

// A sleep screener's session: nasal-cannula pressure (Pa, about the square of the flow) at 50 Hz,
// breathing with a 20 s pause in the middle.
Session *nasalSession(Machine *mach, SessionID id)
{
    Session *sess = new Session(mach, id);
    const analysis::FlowChunk flow = synth::breathing(50, 4, { { 300, 1.0 }, { 20, 0.0 }, { 300, 1.0 } });
    QVector<qint16> raw(flow.samples.size());
    for (int i = 0; i < flow.samples.size(); ++i) {
        const float f = flow.samples[i];
        raw[i] = qint16(qRound((f < 0 ? -1 : 1) * f * f * 30.0f / 0.1f));   // Pa at gain 0.1
    }
    EventList *el = sess->AddEventList(OXI_NasalFlow, EVL_Waveform, 0.1f, 0, 0, 0, 20.0);
    el->AddWaveform(flow.start, raw.data(), raw.size(), qint64(raw.size()) * 20);
    sess->really_set_first(flow.start);
    sess->really_set_last(flow.start + qint64(raw.size()) * 20);
    return sess;
}

} // namespace

// Cannula pressure grows about as the square of the flow: the analysis takes its square root, so a
// breath at 0.49 of the pressure is 0.7 of the flow (a 30 % reduction, not 51 %).
void AnalysisIntegrationTests::testNasalLinearisation()
{
    QVERIFY(qAbs(analysis::linearisedNasal(0.49f) - 0.7f) < 1e-5f);
    QVERIFY(qAbs(analysis::linearisedNasal(-0.49f) + 0.7f) < 1e-5f);
    QCOMPARE(analysis::linearisedNasal(0.0f), 0.0f);
}

// An RS01 session (an oximeter with the nasal flow) gets OSCAR's flow analysis: the pause is an
// apnea, not classified; no flow limitation or Glasgow from a 10-bit pressure.
void AnalysisIntegrationTests::testStageOneNasalFlow()
{
    Machine mach(p_profile, 28);
    mach.info.type = MT_OXIMETER;
    Session *sess = nasalSession(&mach, 9);
    analyzeSession(sess, AnalysisParams());
    const SessionStamp st = SessionStamp::read(sess);
    QVERIFY(st.flowAnalyzed);
    QCOMPARE(st.source, QStringLiteral("nasal"));
    QVERIFY(!st.flScored);
    QCOMPARE(eventCount(*sess, AN_Apnea), 1);
    QCOMPARE(eventCount(*sess, AN_ObstructiveApnea) + eventCount(*sess, AN_CentralApnea), 0);
    QCOMPARE(eventCount(*sess, AN_FLScore), 0);
    QCOMPARE(eventCount(*sess, AN_GlasgowIndex), 0);
    delete sess;
}

// A screener's edits are kept against the analysis' events: analysed again (a new version), the
// night's manual summary follows the new events, here an edit whose apnea is no longer found.
void AnalysisIntegrationTests::testScreenerSummaryAfterReanalysis()
{
    Machine mach(p_profile, 33);
    mach.info.type = MT_OXIMETER;
    mach.info.serial = QStringLiteral("RS01T7");
    Session *sess = nasalSession(&mach, 331);
    sess->setOpened(true);
    const qint64 fake = sess->first() + 100000;   // an apnea an older analysis found, where none is
    sess->AddEventList(AN_Apnea, EVL_Event)->AddEvent(fake, 15);
    QVERIFY(ManualScoring::isScreenerSession(sess));
    ManualScoring::Edit remove;
    remove.kind = ManualScoring::Kind::Remove;
    remove.channel = CPAP_Apnea;
    remove.startMs = remove.endMs = fake;
    QVERIFY(ManualScoring::addEdit(sess, remove));
    QCOMPARE(sess->manualNotFound(), 0);
    Day day;
    day.setDate(QDate(2026, 3, 6));
    day.addSession(sess);
    analyzeDay(&day, AnalysisParams(), false, true);
    QCOMPARE(eventCount(*sess, AN_Apnea), 1);   // the pause, not the old one
    QCOMPARE(sess->manualNotFound(), 1);
    ManualScoringRepository::removeAllForSession(ManualScoring::keyOf(sess));
    day.removeSession(sess);
    delete sess;
}

// Sessions analysed before the nasal flow was read (their stamp says "no flow") are analysed again.
void AnalysisIntegrationTests::testNasalSessionReanalysedAfterBump()
{
    Machine mach(p_profile, 29);
    mach.info.type = MT_OXIMETER;
    Session *sess = nasalSession(&mach, 10);
    SessionStamp old;
    old.flowVersion = kAnalysisAlgoVersion - 1;
    old.oxiVersion = kAnalysisAlgoVersion - 1;
    old.write(sess);
    QVERIFY(stageOneNeeded(sess, AnalysisParams()).flow);
    delete sess;
}

// CPAP 1 h inside a 3 h RS01 recording: the CPAP's flow counts while the mask is on, the
// screener's only outside it — its events and time inside the CPAP's are dropped.
void AnalysisIntegrationTests::testCpapAndScreenerOverlap()
{
    Machine cpap(p_profile, 31);
    cpap.info.type = MT_CPAP;
    Machine rs01(p_profile, 32);
    rs01.info.type = MT_OXIMETER;
    const qint64 t0 = synth::kStart;
    Session *cs = new Session(&cpap, 311);
    cs->really_set_first(t0 + 3600000);
    cs->really_set_last(t0 + 7200000);
    SessionStamp cst;
    cst.flowVersion = kAnalysisAlgoVersion;
    cst.flowAnalyzed = true;
    cst.flowSeconds = 3600;
    cst.source = QStringLiteral("cpap");
    cst.write(cs);
    Session *ns = new Session(&rs01, 321);
    ns->really_set_first(t0);
    ns->really_set_last(t0 + 10800000);
    SessionStamp nst;
    nst.flowVersion = kAnalysisAlgoVersion;
    nst.flowAnalyzed = true;
    nst.flowSeconds = 10800;
    nst.source = QStringLiteral("nasal");
    nst.write(ns);
    EventList *ap = ns->AddEventList(AN_Apnea, EVL_Event);
    ap->AddEvent(t0 + 1800000, 15);   // outside the CPAP's hour
    ap->AddEvent(t0 + 5400000, 15);   // inside it: the CPAP's flow scores that time
    const DayInput in = buildDayInput({ cs, ns });
    QCOMPARE(in.cpap.size(), 2);
    QVERIFY(in.cpap[0].cpap);
    QVERIFY(!in.cpap[1].cpap);
    QCOMPARE(in.cpap[1].flowSeconds, 7200);
    QCOMPARE(in.apneas.size(), 1);
    QCOMPARE(in.apneas.first().end, t0 + 1800000);
    delete cs;
    delete ns;
}

// The screener mark survives the round trip through analysis_daily.
void AnalysisIntegrationTests::testScreenerStored()
{
    DayResult r;
    r.hasFlow = true;
    r.screener = true;
    r.flowSeconds = 7200;
    r.flFlowSeconds = 3600;
    AnalysisDailyData d = toDailyRow(r, AnalysisParams(), QStringLiteral("h"), QString());
    QVERIFY(d.screener);
    d.profileId = m_profileId;
    d.date = QDate(2026, 4, 1);
    AnalysisDailyRepository repo;
    QVERIFY(repo.upsert(d));
    QVERIFY(repo.find(m_profileId, d.date).screener);
    QCOMPARE(repo.find(m_profileId, d.date).flDenominator(), 3600);   // flow limitation over the CPAP's time
    repo.remove(m_profileId, d.date);
    AnalysisDailyData plain;
    plain.flowSeconds = 5000;
    QCOMPARE(plain.flDenominator(), 5000);
}

// A screener's night in the Daily panel: the REI large, apneas and hypopneas beneath it, marked as the analysis'.
void AnalysisIntegrationTests::testReiFrame()
{
    // scored by hand: its REI beside the analysis' (doctor 2026-10-23)
    const QString manual = Daily::reiFiguresHtml(6.0, 4, 8, 5.5);
    QVERIFY2(manual.contains(QStringLiteral("manual scoring — 5.50")), qPrintable(manual));
    QVERIFY(manual.contains(ManualMark::pill()));
    QVERIFY(!Daily::reiFiguresHtml(6.0, 4, 8).contains(QStringLiteral("manual scoring")));
    // the manual analysis page of a screener night names the analysis, not a device
    const QString page = Daily::manualAnalysisHtml(QStringLiteral("<p>edits</p>"), 5.5, 6.0, QStringLiteral("REI"), true, QString(), true);
    QVERIFY2(page.contains(QStringLiteral("REI after manual scoring: 5.50 (analysis 6.00)")), qPrintable(page));
    const QString html = Daily::reiFiguresHtml(6.0, 4, 8);
    QVERIFY2(html.contains(QStringLiteral(">REI<")), qPrintable(html));
    QVERIFY(html.contains(QStringLiteral("6.0")));
    QVERIFY(html.contains(QStringLiteral("apneas 4, hypopneas 8")));
    QVERIFY(html.contains(AnalysisMark::pill()));
    QVERIFY(html.contains(QStringLiteral("help:rei")) || html.contains(QStringLiteral("rei")));
}

// The analysis' indices on a screener's night are per hour of the analysed recording (the day has
// no CPAP hours to divide by).
void AnalysisIntegrationTests::testIndicesScreenerNight()
{
    Machine mach(p_profile, 30);
    mach.info.type = MT_OXIMETER;
    Session *sess = nasalSession(&mach, 11);
    analyzeSession(sess, AnalysisParams());
    QCOMPARE(eventCount(*sess, AN_Apnea), 1);
    // an oximetry analysis channel stays per hour of oximetry, not of the analysed flow
    sess->AddEventList(AN_Desaturation, EVL_Event)->AddEvent(sess->first() + 60000, 5);
    sess->setCount(AN_Desaturation, 1);
    sess->m_availableChannels.push_back(AN_Desaturation);
    mach.updateChannels(sess);   // as when the sessions are loaded
    Day day;
    day.addSession(sess);
    QHash<ChannelID, EventDataType> values;
    const QString html = Daily::indicesHtml(&day, true, values, 0.5);
    QVERIFY(qAbs(values.value(AN_Desaturation) - 1.0 / day.hours(MT_OXIMETER)) < 1e-3);
    QVERIFY2(html.contains(QStringLiteral(">%1<").arg(analysis::channelBaseName(AN_Apnea))), qPrintable(html));
    QCOMPARE(values.value(AN_Apnea), EventDataType(2.0));   // 1 apnea in half an hour
    QVERIFY(!html.contains(QStringLiteral("inf")));
    day.removeSession(sess);
    delete sess;
}

// The nasal-flow graph shows the analysis' breathing events by default (it has no device flags);
// the CPAP flow graph keeps the device's flags and the analysis' on request.
void AnalysisIntegrationTests::testNasalFlowGraphFlags()
{
    for (ChannelID c : { AN_Apnea, AN_Hypopnea, AN_RERA }) QVERIFY(gLineChart::flagOnByDefault(OXI_NasalFlow, c));
    QVERIFY(!gLineChart::flagOnByDefault(OXI_NasalFlow, AN_FlowReduction));
    QVERIFY(!gLineChart::flagOnByDefault(CPAP_FlowRate, AN_Apnea));
    QVERIFY(gLineChart::flagOnByDefault(CPAP_FlowRate, CPAP_Obstructive));
    QVERIFY(gLineChart::flagOnByDefault(OXI_SPO2, AN_Desaturation));
}

// CPAP and a screener the same night: the screener's analysis events inside the CPAP's time are the
// CPAP's (the day scores that time from the CPAP's flow), so Daily's rows don't count them twice.
void AnalysisIntegrationTests::testIndicesMixedNightNotDoubled()
{
    Machine cpap(p_profile, 97);
    cpap.info.type = MT_CPAP;
    cpap.setDatabaseId(m_machineRow);
    Machine rs01(p_profile, 98);
    rs01.info.type = MT_OXIMETER;
    const qint64 t0 = synth::kStart;
    Session *cs = scoredSession(&cpap, 971, m_machineRow);
    cs->AddEventList(AN_Apnea, EVL_Event)->AddEvent(t0 + 500000, 15);
    cs->UpdateSummaries();   // the machine learns the session's channels
    cs->setCount(AN_Apnea, 1);
    Session *ns = new Session(&rs01, 972);
    ns->really_set_first(t0 - 1800000);
    ns->really_set_last(t0 + 3600000);
    EventList *el = ns->AddEventList(AN_Apnea, EVL_Event);
    el->AddEvent(t0 - 600000, 15);    // before the mask: the screener's
    el->AddEvent(t0 + 500000, 15);    // under the mask: the CPAP's
    ns->setCount(AN_Apnea, 2);
    ns->setOpened(true);
    ns->m_availableChannels.push_back(AN_Apnea);
    rs01.updateChannels(ns);
    Day day;
    day.addSession(cs);
    day.addSession(ns);
    QHash<ChannelID, EventDataType> values;
    Daily::indicesHtml(&day, true, values);
    QVERIFY2(qAbs(values.value(AN_Apnea) - 2.0 / day.hours(MT_CPAP)) < 1e-3, qPrintable(QString::number(values.value(AN_Apnea))));
    day.removeSession(cs);
    day.removeSession(ns);
    delete cs;
    delete ns;
}

// The area of the desaturations of 4 % or more (MediOX's hypoxic burden) is kept with the night;
// a row from before it reads as unknown.
void AnalysisIntegrationTests::testDesatArea4Stored()
{
    DayResult r;
    r.hasOximetry = true;
    r.oxi.spo2Seconds = 3600;
    Desaturation small;
    small.start = 1000;
    small.end = 31000;
    small.peak = 96;
    small.nadir = 93;     // 3 %
    small.area = 40;
    Desaturation deep = small;
    deep.nadir = 91;      // 5 %
    deep.area = 100;
    r.oxi.desaturations = { small, deep };
    QCOMPARE(r.oxi.desaturationArea(), 140.0);
    QCOMPARE(r.oxi.desaturationArea(4), 100.0);
    AnalysisDailyData d = toDailyRow(r, AnalysisParams(), QStringLiteral("h"), QString());
    QCOMPARE(d.desatArea4, 100.0);
    d.profileId = m_profileId;
    d.date = QDate(2026, 4, 2);
    AnalysisDailyRepository repo;
    QVERIFY(repo.upsert(d));
    QCOMPARE(repo.find(m_profileId, d.date).desatArea4, 100.0);
    QCOMPARE(repo.find(m_profileId, d.date).manualDesats, 0);
    repo.remove(m_profileId, d.date);
    QVERIFY(AnalysisDailyData().desatArea4 < 0);
    // desaturations scored by hand are counted with the night
    deep.manual = true;
    r.oxi.desaturations = { small, deep };
    AnalysisDailyData m = toDailyRow(r, AnalysisParams(), QStringLiteral("h"), QString());
    QCOMPARE(m.manualDesats, 1);
    m.profileId = m_profileId;
    m.date = QDate(2026, 4, 3);
    QVERIFY(repo.upsert(m));
    QCOMPARE(repo.find(m_profileId, m.date).manualDesats, 1);
    repo.remove(m_profileId, m.date);
}

// The nasal flow's display smoothing (doctor 2026-10-23, as Neurosoft's low-pass): a zero-phase
// low-pass keeps a slow breath where it is and takes the fast noise away; 0 Hz leaves it alone.
void AnalysisIntegrationTests::testDisplayLowPass()
{
    const int rate = 50;
    QVector<float> x(rate * 20);
    for (int i = 0; i < x.size(); ++i) {
        const double t = double(i) / rate;
        x[i] = float(100 * std::sin(2 * M_PI * 0.3 * t) + 20 * std::sin(2 * M_PI * 10 * t));
    }
    const QVector<float> y = analysis::lowPass(x, rate, 1.0);
    QCOMPARE(y.size(), x.size());
    // the 10 Hz part gone (its amplitude 20 → under 2), the 0.3 Hz breath kept (amplitude within 10 %)
    double maxY = 0;
    for (int i = rate * 5; i < rate * 15; ++i) maxY = qMax(maxY, double(qAbs(y[i])));
    QVERIFY2(maxY > 90 && maxY < 110, qPrintable(QString::number(maxY)));
    // residual fast ripple: the difference from the clean breath
    double ripple = 0;
    for (int i = rate * 5; i < rate * 15; ++i) {
        const double t = double(i) / rate;
        ripple = qMax(ripple, qAbs(double(y[i]) - 100 * std::sin(2 * M_PI * 0.3 * t)));
    }
    QVERIFY2(ripple < 12, qPrintable(QString::number(ripple)));
    // zero phase: the breath's peak stays where it was (within 2 samples)
    int peakX = 0, peakY = 0;
    for (int i = rate * 5; i < rate * 9; ++i) {
        if (100 * std::sin(2 * M_PI * 0.3 * double(i) / rate) > 100 * std::sin(2 * M_PI * 0.3 * double(peakX) / rate)) peakX = i;
        if (y[i] > y[peakY]) peakY = i;
    }
    QVERIFY2(qAbs(peakX - peakY) <= 2, qPrintable(QStringLiteral("%1 vs %2").arg(peakX).arg(peakY)));
    QCOMPARE(analysis::lowPass(x, rate, 0), x);
    QVERIFY(analysis::lowPass(QVector<float>(), rate, 1).isEmpty());
    QCOMPARE(analysis::lowPass(QVector<float>(3, 7.0f), rate, 1), QVector<float>(3, 7.0f));
}

// The hypoxic burden's area on the SpO2 graph (doctor 2026-10-23, as Neurosoft shades it): the
// polygon between the desaturation's SpO2 and its peak, within the burden window around the nadir.
void AnalysisIntegrationTests::testDesatFillShape()
{
    QVector<float> spo2(200, 96);
    for (int i = 100; i < 140; ++i) spo2[i] = 96 - qMin(i - 100, 139 - i) * 0.5f;   // down to 86.5 at 119/120 and back
    const qint64 t0 = synth::kStart;
    auto at = [](int s) { return synth::kStart + qint64(s) * 1000; };
    const QPolygonF shape = gDesatFill::shape([&](qint64 t) { return spo2[int((t - t0) / 1000)]; }, at(100), at(140), at(119), 96, 1000);
    QVERIFY(!shape.isEmpty());
    // the top edge at the peak, the bottom along SpO2, within nadir ± 30 s and the desaturation
    double minT = 1e18, maxT = 0, maxV = 0, minV = 1e9;
    for (const QPointF &p : shape) {
        minT = qMin(minT, p.x());
        maxT = qMax(maxT, p.x());
        maxV = qMax(maxV, p.y());
        minV = qMin(minV, p.y());
    }
    QCOMPARE(qint64(minT), at(100));   // the window starts at 89 but the desaturation at 100
    QCOMPARE(qint64(maxT), at(140));
    QCOMPARE(maxV, 96.0);
    QVERIFY(minV <= 87);
    // a long desaturation: the window clips it to nadir ± 30 s
    const QPolygonF clipped = gDesatFill::shape([](qint64) { return 90.0f; }, at(0), at(199), at(100), 96, 1000);
    minT = 1e18; maxT = 0;
    for (const QPointF &p : clipped) { minT = qMin(minT, p.x()); maxT = qMax(maxT, p.x()); }
    QCOMPARE(qint64(minT), at(70));
    QCOMPARE(qint64(maxT), at(130));
    QVERIFY(gDesatFill::shape([](qint64) { return 96.0f; }, at(10), at(10), at(10), 96, 1000).isEmpty());
    // a desaturation scored by hand shades in the manual green, the analysis' in its own colour
    QVERIFY(gDesatFill::fillColor(true) != gDesatFill::fillColor(false));
    QCOMPARE(gDesatFill::fillColor(true).rgb(), QColor(QStringLiteral("#2E8B57")).rgb());
}
