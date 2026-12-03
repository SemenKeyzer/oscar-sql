/* Nightly analysis tests
 *
 * Copyright (c) 2026 The OSCAR Team
 * Licensed under the GNU General Public License. See COPYING.
 */
#include "nightlyanalysistests.h"

#include <QCoreApplication>
#include <QDir>
#include <QSqlQuery>
#include <QTemporaryDir>

#include "SleepLib/analysis/analysis_channels.h"
#include "SleepLib/analysis/day_analysis.h"
#include "SleepLib/analysis/session_analysis.h"
#include "SleepLib/appsettings.h"
#include "SleepLib/common.h"
#include "SleepLib/day.h"
#include "SleepLib/machine.h"
#include "SleepLib/preferences.h"
#include "SleepLib/profiles.h"
#include "SleepLib/schema.h"
#include "SleepLib/session.h"
#include "database/database_manager.h"
#include "database/profile_repository.h"
#include "database/session_settings_repository.h"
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

void NightlyAnalysisTests::initTestCase()
{
    // QtSql needs an application object; other suites delete theirs in cleanupTestCase().
    if (QCoreApplication::instance() == nullptr) {
        static int argc = 1;
        static char appName[] = "test";
        static char *argv[] = { appName, nullptr };
        m_app = new QCoreApplication(argc, argv);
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
    m_machineRow = insertRow(QStringLiteral("INSERT INTO machines (profile_id, machine_id, loader_name, machine_type, serial_number) "
                                            "VALUES (?, 3001, 'Test', ?, 'AN1')"), { m_profileId, int(MT_CPAP) });
    QVERIFY(m_machineRow > 0);
    setActiveParams(AnalysisParams());
}

void NightlyAnalysisTests::cleanupTestCase()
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

void NightlyAnalysisTests::testDayAnalysisScoresAndStores()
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

void NightlyAnalysisTests::testAnalysisSettingsRoundTrip()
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
