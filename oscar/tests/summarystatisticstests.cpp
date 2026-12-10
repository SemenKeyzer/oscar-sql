#include "pdfpaper.h"
#include "Graphs/gSummaryChart.h"
#include "Graphs/gOverviewGraph.h"
#include "Graphs/gSessionTimesChart.h"
#include <QRegularExpression>
/* Summary Statistics Unit Tests
 *
 * Tests that session_summaries and daily_summaries store the same leak channel
 * (unintentional leak) and the same percentile level (95th), and that the one-time
 * load-time repair rewrites rows stored before that was made consistent (#212).
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "summarystatisticstests.h"
#include <QApplication>
#include "statistics.h"
#include "pdfreportwriter.h"
#include "doctorreport.h"
#include "welcomemetrics.h"
#include "database/analysis_daily_repository.h"

#include <QDateTime>
#include <QScopeGuard>
#include <QFile>
#include <QSqlQuery>
#include <QTemporaryDir>

#include "SleepLib/appsettings.h"
#include "SleepLib/common.h"
#include "SleepLib/day.h"
#include "SleepLib/machine.h"
#include "SleepLib/preferences.h"
#include "SleepLib/profiles.h"
#include "SleepLib/schema.h"
#include "SleepLib/session.h"
#include "database/daily_summary_repository.h"
#include "database/database_manager.h"
#include "database/session_summaries_repository.h"

namespace {

const QString kProfileName = QStringLiteral("SummaryStatisticsUnitTest");

// One sample a minute for an hour. Unintentional leak cycles 0..19 L/min and total leak
// 30..49 L/min, so the two never overlap and a stored value says which channel it came from.
constexpr int kSamples = 60;
constexpr double kLeakMax = 19.0;
constexpr double kTotalLeakMin = 30.0;

} // namespace

void SummaryStatisticsTests::initTestCase()
{
    // The test suite also renders report images and needs a GUI application.
    static int argc = 1;
    static char appName[] = "test";
    static char *argv[] = { appName, nullptr };
    m_app = new QApplication(argc, argv);

    if (DatabaseManager::instance().isOpen()) {
        DatabaseManager::instance().close();
    }

    m_tempDir = new QTemporaryDir(QDir::tempPath() + QStringLiteral("/oscar-summarystatstests-XXXXXX"));
    QVERIFY(m_tempDir->isValid());

    m_previousAppData = GetAppData();
    SetAppData(m_tempDir->path());

    p_profile = nullptr;
    p_pref = new Preferences(QStringLiteral("Preferences"));
    p_pref->Open();
    AppSetting = new AppWideSetting(p_pref);
    QVERIFY(DatabaseManager::instance().initialize(m_tempDir->path() + QStringLiteral("/oscar.db")));

    schema::init();
    Profiles::Scan();

    const QString profileDir = m_tempDir->path() + QStringLiteral("/Profiles/") + kProfileName;
    p_profile = Profiles::Get(kProfileName);
    if (p_profile == nullptr) {
        p_profile = Profiles::Create(kProfileName, &profileDir);
    }
    QVERIFY(p_profile != nullptr);

    const MachineInfo info(
        MT_CPAP, 0, QStringLiteral("SummaryStatsTestLoader"), QStringLiteral("Test"),
        QStringLiteral("Test CPAP"), QString(), QStringLiteral("summary-stats-cpap"),
        QStringLiteral("Test"), QDateTime::currentDateTime(), 1);
    m_machine = p_profile->CreateMachine(info);
    QVERIFY(m_machine != nullptr);
    QVERIFY(m_machine->SaveToDatabase());
    QVERIFY(m_machine->getProfileId() > 0);

    m_session = addSession(QDateTime(QDate(2026, 10, 1), QTime(23, 0)).toMSecsSinceEpoch(), true);
    QVERIFY(m_session != nullptr);
    m_noLeakSession = addSession(QDateTime(QDate(2026, 10, 3), QTime(23, 0)).toMSecsSinceEpoch(), false);
    QVERIFY(m_noLeakSession != nullptr);

    m_day = m_machine->day.value(QDate(2026, 10, 1), nullptr);
    QVERIFY(m_day != nullptr);
    QCOMPARE(m_day->sessions.size(), 1);

    // The fixture is only useful if the 90th and 95th percentiles differ.
    QVERIFY(m_day->percentile(CPAP_Pressure, 0.95f) > m_day->p90(CPAP_Pressure));
    QVERIFY(m_day->percentile(CPAP_Leak, 0.95f) > m_day->p90(CPAP_Leak));
}

Session *SummaryStatisticsTests::addSession(qint64 startMs, bool withLeak)
{
    Session *sess = new Session(m_machine, static_cast<SessionID>(startMs / 1000L));

    EventList *pressure = sess->AddEventList(CPAP_Pressure, EVL_Event, 0.1f);
    EventList *leak = withLeak ? sess->AddEventList(CPAP_Leak, EVL_Event, 1.0f) : nullptr;
    EventList *total = withLeak ? sess->AddEventList(CPAP_LeakTotal, EVL_Event, 1.0f) : nullptr;
    for (int i = 0; i < kSamples; ++i) {
        const qint64 t = startMs + i * 60000LL;
        pressure->AddEvent(t, 80 + i);                  // 8.0 .. 13.9 cmH2O
        if (leak) leak->AddEvent(t, i % 20);            // 0 .. 19 L/min
        if (total) total->AddEvent(t, 30 + i % 20);     // 30 .. 49 L/min
    }
    if (withLeak) {
        // The DV5's large-leak flag, which daily_summaries.leak_unintentional_avg used to average.
        sess->AddEventList(CPAP_LeakFlag, EVL_Event)->AddEvent(startMs + 30 * 60000LL, 5);
    }

    sess->really_set_first(startMs);
    sess->really_set_last(startMs + kSamples * 60000LL);
    sess->UpdateSummaries();
    sess->SetChanged(true);
    if (!m_machine->AddSession(sess) || !m_machine->SaveSession(sess) || sess->sessionRowId() <= 0) {
        return nullptr;
    }
    return sess;
}

Session *SummaryStatisticsTests::addSummaryOnlySession(qint64 startMs)
{
    // As the ResMed loader builds a night it has only STR.edf for: an index per hour, and
    // a count of index x hours, which is fractional (0.1/h over 2.8 h is 0.28 events).
    const double hours = 2.8;
    Session *sess = new Session(m_machine, static_cast<SessionID>(startMs / 1000L));
    sess->really_set_first(startMs);
    sess->really_set_last(startMs + qint64(hours * 3600000.0));
    sess->setSummaryOnly(true);
    sess->setCph(CPAP_Obstructive, 0.1f);
    sess->setCount(CPAP_Obstructive, 0.1f * hours);
    sess->SetChanged(true);
    if (!m_machine->AddSession(sess) || !m_machine->SaveSession(sess) || sess->sessionRowId() <= 0) {
        return nullptr;
    }
    return sess;
}

QVariant SummaryStatisticsTests::channelCount(const Session *sess, ChannelID id) const
{
    QSqlQuery query(DatabaseManager::instance().database());
    query.prepare(QStringLiteral("SELECT count FROM session_channels WHERE session_id = ? AND channel_id = ?"));
    query.addBindValue(sess->sessionRowId());
    query.addBindValue(static_cast<int>(id));
    if (!query.exec() || !query.next()) return QVariant(QStringLiteral("no row"));
    return query.value(0);
}

QVariant SummaryStatisticsTests::sessionColumn(const Session *sess, const QString &column) const
{
    QSqlQuery query(DatabaseManager::instance().database());
    query.prepare(QStringLiteral("SELECT %1 FROM session_summaries WHERE session_id = ?").arg(column));
    query.addBindValue(sess->sessionRowId());
    if (!query.exec() || !query.next()) return QVariant(QStringLiteral("no row"));
    return query.value(0);
}

QVariant SummaryStatisticsTests::dailyColumn(const Day *day, const QString &column) const
{
    QSqlQuery query(DatabaseManager::instance().database());
    query.prepare(QStringLiteral("SELECT %1 FROM daily_summaries WHERE profile_id = ? AND date = ?").arg(column));
    query.addBindValue(m_machine->getProfileId());
    query.addBindValue(day->date().toString(Qt::ISODate));
    if (!query.exec() || !query.next()) return QVariant(QStringLiteral("no row"));
    return query.value(0);
}

bool SummaryStatisticsTests::setSessionLeak(const Session *sess, double avg, double p95, double max) const
{
    QSqlQuery query(DatabaseManager::instance().database());
    query.prepare(QStringLiteral(
        "UPDATE session_summaries SET leak_total_avg = ?, leak_total_95th = ?, leak_total_max = ? "
        "WHERE session_id = ?"));
    query.addBindValue(avg);
    query.addBindValue(p95);
    query.addBindValue(max);
    query.addBindValue(sess->sessionRowId());
    return query.exec() && query.numRowsAffected() == 1;
}

void SummaryStatisticsTests::testSessionRowHoldsUnintentionalLeak()
{
    // The UI's leak figures all come from CPAP_Leak; most devices report no total leak at all.
    QCOMPARE(sessionColumn(m_session, "leak_total_max").toDouble(), kLeakMax);
    QCOMPARE(sessionColumn(m_session, "leak_total_avg").toDouble(), double(m_session->wavg(CPAP_Leak)));
    QCOMPARE(sessionColumn(m_session, "leak_total_95th").toDouble(),
             double(m_session->percentile(CPAP_Leak, 0.95f)));
    QVERIFY(sessionColumn(m_session, "leak_total_95th").toDouble() < kTotalLeakMin);
}

void SummaryStatisticsTests::testDailyRowHolds95thPercentile()
{
    DailySummaryRepository repo;
    QVERIFY(repo.calculateAndStoreFromDay(m_day, m_machine->getProfileId()));

    QCOMPARE(dailyColumn(m_day, "pressure_95th").toDouble(), double(m_day->percentile(CPAP_Pressure, 0.95f)));
    QCOMPARE(dailyColumn(m_day, "leak_total_95th").toDouble(), double(m_day->percentile(CPAP_Leak, 0.95f)));
}

void SummaryStatisticsTests::testDailyRowLeavesUnintentionalAvgEmpty()
{
    DailySummaryRepository repo;
    QVERIFY(repo.calculateAndStoreFromDay(m_day, m_machine->getProfileId()));

    // leak_total_* already is the unintentional leak; this column is unused until it can be dropped.
    QVERIFY(dailyColumn(m_day, "leak_unintentional_avg").isNull());
}

void SummaryStatisticsTests::testDayAndSessionRowsAgree()
{
    DailySummaryRepository repo;
    QVERIFY(repo.calculateAndStoreFromDay(m_day, m_machine->getProfileId()));

    // A day of one session is that session.
    for (const char *column : { "pressure_95th", "leak_total_95th", "leak_total_max" }) {
        const QVariant daily = dailyColumn(m_day, column);
        const QVariant session = sessionColumn(m_session, column);
        QVERIFY2(!daily.isNull() && !session.isNull(), column);
        QVERIFY2(qFuzzyCompare(daily.toDouble() + 1.0, session.toDouble() + 1.0), column);
    }
}

void SummaryStatisticsTests::testRebuildFromChannelsKeepsLeak()
{
    // The rebuild clears a statistic whose source channel the session lacks; it must look
    // for the channel the row is written from.
    QSqlDatabase db = DatabaseManager::instance().database();
    QVERIFY(SessionSummariesRepository::rebuildFromChannels(db, m_machine->getDatabaseId()));

    QCOMPARE(sessionColumn(m_session, "leak_total_max").toDouble(), kLeakMax);
    QVERIFY(!sessionColumn(m_session, "leak_total_avg").isNull());
    QVERIFY(!sessionColumn(m_session, "leak_total_95th").isNull());
}

void SummaryStatisticsTests::testRefillRestoresSessionLeak()
{
    // What a row written before #212 held on a device that reports total leak.
    QVERIFY(setSessionLeak(m_session, 39.5, 48.0, 49.0));

    QSqlDatabase db = DatabaseManager::instance().database();
    QVERIFY(SessionSummariesRepository::refillLeakFromChannels(db, m_machine->getProfileId()));

    QCOMPARE(sessionColumn(m_session, "leak_total_max").toDouble(), kLeakMax);
    QCOMPARE(sessionColumn(m_session, "leak_total_avg").toDouble(), double(m_session->wavg(CPAP_Leak)));
    QCOMPARE(sessionColumn(m_session, "leak_total_95th").toDouble(),
             double(m_session->percentile(CPAP_Leak, 0.95f)));
}

void SummaryStatisticsTests::testRefillClearsLeakWithoutChannel()
{
    QVERIFY(setSessionLeak(m_noLeakSession, 39.5, 48.0, 49.0));

    QSqlDatabase db = DatabaseManager::instance().database();
    QVERIFY(SessionSummariesRepository::refillLeakFromChannels(db, m_machine->getProfileId()));

    for (const char *column : { "leak_total_avg", "leak_total_95th", "leak_total_max" }) {
        QVERIFY2(sessionColumn(m_noLeakSession, column).isNull(), column);
    }
}

void SummaryStatisticsTests::testProfileRepairRewritesBothTables()
{
    const qint64 profileId = m_machine->getProfileId();
    DailySummaryRepository repo;
    QVERIFY(repo.calculateAndStoreFromDay(m_day, profileId));

    // Rows as they were stored before #212: the day's 90th percentile under the 95th's
    // name, the flag average, and the session's total leak.
    QSqlQuery query(DatabaseManager::instance().database());
    query.prepare(QStringLiteral(
        "UPDATE daily_summaries SET pressure_95th = ?, leak_total_95th = ?, leak_unintentional_avg = 5 "
        "WHERE profile_id = ? AND date = ?"));
    query.addBindValue(double(m_day->p90(CPAP_Pressure)));
    query.addBindValue(double(m_day->p90(CPAP_Leak)));
    query.addBindValue(profileId);
    query.addBindValue(m_day->date().toString(Qt::ISODate));
    QVERIFY(query.exec());
    QCOMPARE(query.numRowsAffected(), 1);
    QVERIFY(setSessionLeak(m_session, 39.5, 48.0, 49.0));

    QVERIFY(p_profile->repairSummaryStatistics(profileId, nullptr));

    QCOMPARE(dailyColumn(m_day, "pressure_95th").toDouble(), double(m_day->percentile(CPAP_Pressure, 0.95f)));
    QCOMPARE(dailyColumn(m_day, "leak_total_95th").toDouble(), double(m_day->percentile(CPAP_Leak, 0.95f)));
    QVERIFY(dailyColumn(m_day, "leak_unintentional_avg").isNull());
    QCOMPARE(sessionColumn(m_session, "leak_total_max").toDouble(), kLeakMax);
}

// index x hours comes back as it is, unless it is within 0.01 of a whole number: a loader
// that stores count / hours as the index (ICON) gets its whole count back.
void SummaryStatisticsTests::testRestoredEventCount()
{
    QVERIFY(qAbs(Session::restoredEventCount(0.1, 2.8) - 0.28f) < 1e-6f);
    QCOMPARE(Session::restoredEventCount(3.0f / 2.7f, 2.7), EventDataType(3));
    QCOMPARE(Session::restoredEventCount(0.0, 8.0), EventDataType(0));
    QVERIFY(qAbs(Session::restoredEventCount(0.46, 8.65) - 3.979f) < 1e-3f);
}

// A summary-only session's fractional count is stored as it is in session_channels, and a
// reload gives back the count it had when imported, not 0.
void SummaryStatisticsTests::testSummaryOnlyCountKeepsFraction()
{
    m_summaryOnly = addSummaryOnlySession(QDateTime(QDate(2026, 10, 5), QTime(23, 0)).toMSecsSinceEpoch());
    QVERIFY(m_summaryOnly != nullptr);

    const QVariant stored = channelCount(m_summaryOnly, CPAP_Obstructive);
    QVERIFY2(qAbs(stored.toDouble() - 0.28) < 1e-6, qPrintable(stored.toString()));

    QVERIFY(m_summaryOnly->LoadFromDatabase());
    QVERIFY(qAbs(m_summaryOnly->count(CPAP_Obstructive) - 0.28f) < 1e-6f);
}

// Rows written before counts were stored fractional hold a whole number; the one-time
// repair rewrites them from the index and the session's hours.
void SummaryStatisticsTests::testRepairRewritesWholeNumberCounts()
{
    QVERIFY(m_summaryOnly != nullptr);
    const qint64 profileId = m_machine->getProfileId();

    QSqlQuery query(DatabaseManager::instance().database());
    query.prepare(QStringLiteral("UPDATE session_channels SET count = 0 WHERE session_id = ? AND channel_id = ?"));
    query.addBindValue(m_summaryOnly->sessionRowId());
    query.addBindValue(static_cast<int>(CPAP_Obstructive));
    QVERIFY(query.exec());
    QCOMPARE(query.numRowsAffected(), 1);
    // A session with detail data keeps its counts: its pressure samples are not an estimate.
    const QVariant pressureBefore = channelCount(m_session, CPAP_Pressure);

    QVERIFY(p_profile->repairSessionChannelCounts(profileId, nullptr));

    const QVariant repaired = channelCount(m_summaryOnly, CPAP_Obstructive);
    QVERIFY2(qAbs(repaired.toDouble() - 0.28) < 1e-6, qPrintable(repaired.toString()));
    QCOMPARE(channelCount(m_session, CPAP_Pressure), pressureBefore);
}

void SummaryStatisticsTests::testRefillLeavesUncomputedPercentileEmpty()
{
    // Runs last: it strips the fixture session's leak histogram. session_channels.p95 is
    // then the 0 that stands for "never computed", which must not be taken as a 0 L/min leak.
    QSqlQuery query(DatabaseManager::instance().database());
    query.prepare(QStringLiteral(
        "DELETE FROM session_channel_values WHERE session_channel_id IN "
        "(SELECT id FROM session_channels WHERE session_id = ? AND channel_id = ?)"));
    query.addBindValue(m_session->sessionRowId());
    query.addBindValue(static_cast<int>(CPAP_Leak));
    QVERIFY(query.exec());
    QVERIFY(query.numRowsAffected() > 0);
    query.prepare(QStringLiteral("UPDATE session_channels SET p95 = 0 WHERE session_id = ? AND channel_id = ?"));
    query.addBindValue(m_session->sessionRowId());
    query.addBindValue(static_cast<int>(CPAP_Leak));
    QVERIFY(query.exec());

    QSqlDatabase db = DatabaseManager::instance().database();
    QVERIFY(SessionSummariesRepository::refillLeakFromChannels(db, m_machine->getProfileId()));

    QVERIFY(sessionColumn(m_session, "leak_total_95th").isNull());
    QCOMPARE(sessionColumn(m_session, "leak_total_max").toDouble(), kLeakMax);
}

void SummaryStatisticsTests::cleanupTestCase()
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

void SummaryStatisticsTests::testReportUsesRequestedSectionsAndPrivacy()
{
    const QDate date(2026, 10, 1);
    const int priorMode = p_profile->general->statReportMode();
    const QString firstName = p_profile->user->firstName();
    p_profile->user->setFirstName(QStringLiteral("FixturePerson"));
    Statistics stats;
    StatisticsSections sections;
    sections.devices = true;
    sections.settingsChanges = false;

    const QString hidden = stats.periodHtml(date, date, sections);
    QVERIFY(hidden.contains(Statistics::tr("Device Information")));
    QVERIFY(!hidden.contains(QStringLiteral("FixturePerson")));
    QVERIFY(!hidden.contains(QStringLiteral("summary-stats-cpap")));

    sections.settingsChanges = true;
    const QDate laterNight(2026, 10, 3);
    const QString selected = stats.periodHtml(laterNight, laterNight, sections);
    QVERIFY(selected.contains(QStringLiteral("overview=2026-10-03,2026-10-03")));
    QVERIFY(!selected.contains(QStringLiteral("overview=2026-10-01")));
    QVERIFY(selected.contains(QCoreApplication::translate("SettingsComparison", "Device Settings Compared")));
    const QString selectedDate = QLocale().toString(laterNight, QLocale::ShortFormat);
    QVERIFY(selected.contains(QStringLiteral("title=\"%1\"").arg(selectedDate)));
    QVERIFY(!hidden.contains(QCoreApplication::translate("SettingsComparison", "Device Settings Compared")));

    sections.personalData = true;
    sections.serialNumbers = true;
    const QString visible = stats.periodHtml(date, date, sections);
    p_profile->user->setFirstName(firstName);
    QVERIFY(visible.contains(QStringLiteral("FixturePerson")));
    QVERIFY(visible.contains(QStringLiteral("summary-stats-cpap")));
    QCOMPARE(p_profile->general->statReportMode(), priorMode);
    QVERIFY(stats.periodHtml(date.addDays(1), date, sections).isEmpty());
}

namespace {

// The number of page objects in a PDF as Qt writes it.
int pdfPageCount(const QByteArray &pdf)
{
    static const QRegularExpression page(QStringLiteral("/Type\\s*/Page[^s]"));
    return int(QString::fromLatin1(pdf).count(page));
}

// Whether every page of pdf is width by height points.
bool pdfPagesAre(const QByteArray &pdf, int width, int height)
{
    static const QRegularExpression box(QStringLiteral("/MediaBox\\s*\\[\\s*0\\s+0\\s+([0-9.]+)\\s+([0-9.]+)\\s*\\]"));
    auto it = box.globalMatch(QString::fromLatin1(pdf));
    int boxes = 0;
    while (it.hasNext()) {
        const auto m = it.next();
        ++boxes;
        if (qRound(m.captured(1).toDouble()) != width || qRound(m.captured(2).toDouble()) != height) return false;
    }
    return boxes > 0;
}

} // namespace

// The page size is the "PDF page size" preference, not a property of the report.
void SummaryStatisticsTests::testPdfPageSizeFollowsPreference()
{
    const QDate date(2026, 10, 1);
    PdfReportOptions options;
    options.period = PdfReportOptions::Custom;
    options.from = options.to = date;
    const int previous = AppSetting->pdfPageSize();

    auto written = [&](const QString &name) {
        const QString path = m_tempDir->filePath(name);
        PdfReportWriter writer(nullptr, nullptr);
        QString error;
        if (!writer.write(options, date, path, nullptr, &error)) return QByteArray();
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    };
    AppSetting->setPdfPageSize(PdfPaper::Letter);
    const QByteArray letter = written(QStringLiteral("letter.pdf"));
    AppSetting->setPdfPageSize(PdfPaper::A4);
    const QByteArray a4 = written(QStringLiteral("a4.pdf"));
    AppSetting->setPdfPageSize(previous);

    QVERIFY(!letter.isEmpty() && !a4.isEmpty());
    QVERIFY(pdfPagesAre(letter, 612, 792));
    QVERIFY(pdfPagesAre(a4, 595, 842));
}

// A report cancelled before it starts writes nothing and reports no error.
void SummaryStatisticsTests::testCancelledPdfLeavesNoFile()
{
    const QDate date(2026, 10, 1);
    PdfReportOptions options;
    options.period = PdfReportOptions::Custom;
    options.from = options.to = date;
    const QString path = m_tempDir->filePath(QStringLiteral("cancelled.pdf"));
    PdfReportWriter writer(nullptr, nullptr);
    writer.cancel();
    QString error;
    QVERIFY(!writer.write(options, date, path, nullptr, &error));
    QVERIFY(writer.cancelled());
    QVERIFY(error.isEmpty());
    QVERIFY(!QFile::exists(path));
}

void SummaryStatisticsTests::testStatisticsPdf()
{
    const QDate date(2026, 10, 1);
    PdfReportOptions options;
    options.period = PdfReportOptions::Custom;
    options.from = date;
    options.to = date;
    const QVariantMap previousOptions = p_profile->general->pdfReportOptions();
    p_profile->general->setPdfReportOptions(options.toMap());
    const PdfReportOptions stored = PdfReportOptions::fromMap(p_profile->general->pdfReportOptions());
    p_profile->general->setPdfReportOptions(previousOptions);
    QCOMPARE(stored.from, date);
    QCOMPARE(stored.to, date);

    const QString path = m_tempDir->filePath(QStringLiteral("statistics.pdf"));
    PdfReportWriter writer(nullptr, nullptr);
    QString error;
    QVERIFY2(writer.write(options, date, path, nullptr, &error), qPrintable(error));
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray pdf = file.readAll();
    QVERIFY(pdf.startsWith("%PDF-"));
    file.close();
    // the title page, then the statistics from a new page
    QVERIFY2(pdfPageCount(pdf) >= 2, qPrintable(QString::number(pdfPageCount(pdf))));
    // set OSCAR_TEST_KEEP_PDF to a folder to keep the file for a look
    const QString keep = qEnvironmentVariable("OSCAR_TEST_KEEP_PDF");
    if (!keep.isEmpty()) {
        QFile::remove(keep + QStringLiteral("/statistics.pdf"));
        QVERIFY(QFile::copy(path, keep + QStringLiteral("/statistics.pdf")));
    }

    options.from = date.addYears(1);
    options.to = options.from;
    QVERIFY(!writer.write(options, date, path, nullptr, &error));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), pdf);
    file.close();

    options.from = date;
    options.to = date;
    options.statistics = false;
    options.clinician = true;
    const QString clinicianPath = m_tempDir->filePath(QStringLiteral("clinician.pdf"));
    QVERIFY2(writer.write(options, date, clinicianPath, nullptr, &error), qPrintable(error));
    QFile clinician(clinicianPath);
    QVERIFY(clinician.open(QIODevice::ReadOnly));
    QVERIFY(clinician.read(5) == "%PDF-");
}

void SummaryStatisticsTests::testManualScoringInClinicianReport()
{
    const QDate date(2026, 10, 1);
    const double originalHours = m_day->hours(MT_CPAP);
    QVERIFY(originalHours > 0.25);
    Statistics statistics;
    const DoctorReport original = statistics.doctorReport(date, date, StatisticsSections());
    m_session->setManualScoring({ { CPAP_Obstructive, 4 } }, 900000, 0, true);
    const DoctorReport adjusted = statistics.doctorReport(date, date, StatisticsSections());
    const QString manual = statistics.periodHtml(date, date, StatisticsSections());
    m_session->setManualScoring({}, 0, 0, false);

    QVERIFY(manual.contains(Statistics::tr("Manual scoring by night")));
    QVERIFY(manual.contains(Statistics::tr("Average AHI (%n night(s))", nullptr, 1)));
    QCOMPARE(adjusted.correctedNights, 1);
    QCOMPARE(adjusted.meanHours, originalHours);
    QCOMPARE(adjusted.deviceAhiUncorrected, original.deviceAhi);
    const double expected = (original.deviceAhi * originalHours + 4) / (originalHours - 0.25);
    QCOMPARE(adjusted.deviceAhi, expected);
    QVERIFY(!adjusted.comparison.isEmpty());
    QCOMPARE(adjusted.comparison.first().values[SettingsComparison::ScoredAhi], expected);
}

void SummaryStatisticsTests::testWelcomeAnalysisCardsUseSavedRows()
{
    const QDate date(2026, 10, 1);
    AnalysisDailyRepository repository;
    AnalysisDailyData row;
    row.profileId = m_machine->getProfileId();
    row.date = date;
    row.paramsHash = QStringLiteral("fixture-parameters");
    row.inputsHash = QStringLiteral("fixture-inputs");
    row.hasFlow = true;
    row.flowSeconds = 1800;
    row.nApnea = 3;
    row.hasOximetry = true;
    row.oxiSeconds = 1800;
    row.nDesat3 = 5;
    row.desatArea = 900;
    QVERIFY(repository.upsert(row));
    const bool shown = p_profile->analysis->shown();
    const auto restore = qScopeGuard([&] {
        repository.remove(row.profileId, date);
        p_profile->analysis->setShown(shown);
    });
    p_profile->analysis->setShown(true);
    QMap<MetricId, double> values;
    for (const auto &card : WelcomeMetrics::cards(date)) values.insert(card.id, card.night);
    QCOMPARE(values.value(MetricId::AnalysisIndex), 6.0);
    QCOMPARE(values.value(MetricId::AnalysisOdi), 10.0);
    QCOMPARE(values.value(MetricId::AnalysisBurden), 30.0);
    p_profile->analysis->setShown(false);
    for (const auto &card : WelcomeMetrics::cards(date)) QVERIFY(card.id != MetricId::AnalysisIndex);
}

namespace {

// The local-time range of whole days from \a from to \a to, as the Overview sets it
qint64 dayStartMs(const QDate &date)
{
    return QDateTime(date, QTime(0, 0, 0)).toMSecsSinceEpoch();
}

qint64 dayEndMs(const QDate &date)
{
    return QDateTime(date, QTime(23, 59, 59)).toMSecsSinceEpoch();
}

} // namespace

// A printed report leaves out the Overview graphs with nothing in its period. The fixture has
// nights on 1 and 3 October 2026, both with pressure, neither with oximetry.
void SummaryStatisticsTests::testOverviewChartHasDataOnlyInsideItsNights()
{
    const QDate first(2026, 10, 1), between(2026, 10, 2), third(2026, 10, 3);

    gSummaryChart pressure(CPAP_Pressure, MT_CPAP);
    pressure.SetDay(nullptr);
    // not empty by its own account, whatever the period: nothing has been painted yet
    QVERIFY(!pressure.isEmpty());

    QVERIFY(pressure.hasDataBetween(dayStartMs(first), dayEndMs(first)));
    QVERIFY(pressure.hasDataBetween(dayStartMs(first), dayEndMs(third)));
    QVERIFY(pressure.hasDataBetween(dayStartMs(between), dayEndMs(third)));
    // a day without a night, and periods before and after the profile's data
    QVERIFY(!pressure.hasDataBetween(dayStartMs(between), dayEndMs(between)));
    QVERIFY(!pressure.hasDataBetween(dayStartMs(first.addDays(-30)), dayEndMs(first.addDays(-1))));
    QVERIFY(!pressure.hasDataBetween(dayStartMs(third.addDays(1)), dayEndMs(third.addDays(30))));
    // asking must not make the chart call itself empty or filled
    QVERIFY(!pressure.isEmpty());
}

void SummaryStatisticsTests::testOverviewChartWithoutItsChannelHasNoData()
{
    const QDate first(2026, 10, 1), third(2026, 10, 3);

    gSummaryChart spo2(OXI_SPO2, MT_OXIMETER);
    spo2.SetDay(nullptr);
    QVERIFY(!spo2.isEmpty());
    QVERIFY(!spo2.hasDataBetween(dayStartMs(first), dayEndMs(third)));
}

// The session times graph makes its bars while drawing, not beforehand like the others; it
// has data wherever there is a night.
void SummaryStatisticsTests::testSessionTimesChartHasDataOnNights()
{
    const QDate first(2026, 10, 1), between(2026, 10, 2), third(2026, 10, 3);

    gSessionTimesChart times;
    times.SetDay(nullptr);
    QVERIFY(times.hasDataBetween(dayStartMs(first), dayEndMs(first)));
    QVERIFY(times.hasDataBetween(dayStartMs(first), dayEndMs(third)));
    QVERIFY(!times.hasDataBetween(dayStartMs(between), dayEndMs(between)));
    QVERIFY(!times.hasDataBetween(dayStartMs(third.addDays(1)), dayEndMs(third.addDays(30))));
}

// The journal graphs (weight, BMI, feeling) keep their values under day numbers.
void SummaryStatisticsTests::testJournalGraphDaysInsidePeriod()
{
    const QDate epoch(1970, 1, 1), day(2026, 10, 2);
    const QList<int> days = { int(epoch.daysTo(day)) };

    QVERIFY(gOverviewGraph::anyDayBetween(days, dayStartMs(day), dayEndMs(day)));
    QVERIFY(gOverviewGraph::anyDayBetween(days, dayStartMs(day.addDays(-3)), dayEndMs(day.addDays(3))));
    QVERIFY(!gOverviewGraph::anyDayBetween(days, dayStartMs(day.addDays(1)), dayEndMs(day.addDays(7))));
    QVERIFY(!gOverviewGraph::anyDayBetween(days, dayStartMs(day.addDays(-7)), dayEndMs(day.addDays(-1))));
    QVERIFY(!gOverviewGraph::anyDayBetween({}, dayStartMs(day), dayEndMs(day)));
}
