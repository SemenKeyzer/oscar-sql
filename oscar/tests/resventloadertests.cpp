/* Resvent Loader Unit Tests
 *
 * Imports synthetic Resvent iBreeze cards (THERAPY/CONFIG and THERAPY/RECORD) written to a
 * temporary folder: a usage added to a day folder after an earlier import is imported, the
 * waveforms end where the card's data ends, damaged text values and folder names are skipped,
 * and waveform files whose header does not parse are passed over in their place.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "resventloadertests.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtEndian>

#include "SleepLib/appsettings.h"
#include "SleepLib/machine.h"
#include "SleepLib/preferences.h"
#include "SleepLib/profiles.h"
#include "SleepLib/schema.h"
#include "SleepLib/session.h"
#include "SleepLib/loader_plugins/resvent_loader.h"
#include "database/database_manager.h"

extern ChannelID RESVENT_Mode;

namespace {

const QString kProfileName = QStringLiteral("ResventLoaderUnitTest");

// Waveform file layout, as the loader reads it.
constexpr int kMainHeaderSize = 0x24;
constexpr int kDescriptionHeaderSize = 0x20;

//! Start of every synthetic usage: 2023-01-15 22:00 (card time).
qint64 usageStart(int hourOffset = 0)
{
    return QDateTime(QDate(2023, 1, 15), QTime(22, 0), QTimeZone::utc()).toSecsSinceEpoch() + hourOffset * 3600;
}

//! Writes \a lines to \a path after the 4-byte prefix the card's text files carry.
void writeText(const QString &path, const QStringList &lines)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("\x01\x02\x03\x04");
    for (const QString &line : lines) {
        f.write(line.toLatin1() + "\n");
    }
}

//! A waveform file: \a rounds rounds of \a samplesPerChunk samples of \a value for each channel.
QByteArray waveFile(int chunkSeconds, const QList<QByteArray> &names, int samplesPerChunk, int rounds, qint16 value)
{
    QByteArray file(kMainHeaderSize + names.size() * kDescriptionHeaderSize, '\0');
    qToLittleEndian<quint16>(chunkSeconds, file.data() + 0x10);
    qToLittleEndian<quint16>(names.size(), file.data() + 0x12);
    for (int i = 0; i < names.size(); i++) {
        char *d = file.data() + kMainHeaderSize + i * kDescriptionHeaderSize;
        memcpy(d, names[i].constData(), qMin<qsizetype>(names[i].size(), 8));
        qToLittleEndian<quint16>(samplesPerChunk, d + 0x1e);
    }
    for (int i = 0; i < rounds * names.size() * samplesPerChunk; i++) {
        char sample[2];
        qToLittleEndian<qint16>(value, sample);
        file.append(sample, 2);
    }
    return file;
}

//! High-rate file: Pressure and Flow, 250 samples per 10 s chunk (25 Hz).
QByteArray highRateFile(int rounds, qint16 value = 100)
{
    return waveFile(10, { "Pressure", "Flow" }, 250, rounds, value);
}

//! Low-rate file: Press and Leak, 15 samples per 30 s chunk (0.5 Hz).
QByteArray lowRateFile(int rounds, const QList<QByteArray> &names = { "Press", "Leak" })
{
    return waveFile(30, names, 15, rounds, 800);
}

void writeBinary(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
}

//! A card with CONFIG files for an APAP device with serial \a serial; returns its root.
QString makeCard(const QTemporaryDir &dir, const QString &serial)
{
    const QString root = dir.path() + QStringLiteral("/") + serial;
    const QString config = root + QStringLiteral("/THERAPY/CONFIG/");
    writeText(config + QStringLiteral("SYSCFG"), { QStringLiteral("models=iBreeze 20A"), QStringLiteral("sn=") + serial });
    writeText(config + QStringLiteral("TCTRL"), { QStringLiteral("VentMode=3") });
    writeText(config + QStringLiteral("N_APAP"), { QStringLiteral("PMin=400"), QStringLiteral("PMax=1200") });
    QDir().mkpath(root + QStringLiteral("/THERAPY/RECORD"));
    return root;
}

QString dayFolder(const QString &card)
{
    return card + QStringLiteral("/THERAPY/RECORD/202301/15/");
}

//! Writes usage \a number (e.g. "01") of the day folder: STAT, EV, one W and one P file.
void writeUsage(const QString &card, const QString &number, qint64 start, int seconds,
                int highRounds, int lowRounds, const QStringList &events = {})
{
    const QString day = dayFolder(card);
    writeText(day + QStringLiteral("STAT") + number,
              { QStringLiteral("secStart=%1").arg(start), QStringLiteral("secUsed=%1").arg(seconds) });
    writeText(day + QStringLiteral("EV") + number, events);
    writeBinary(day + QStringLiteral("W") + number + QStringLiteral("_01"), highRateFile(highRounds));
    writeBinary(day + QStringLiteral("P") + number + QStringLiteral("_01"), lowRateFile(lowRounds));
}

//! The machine the loader created for \a card.
Machine *machineFor(ResventLoader &loader, const QString &card)
{
    return p_profile->CreateMachine(loader.PeekInfo(card));
}

//! The machine's sessions, oldest first.
QList<Session *> sessionsOf(Machine *m)
{
    QList<Session *> list = m->sessionlist.values();
    std::sort(list.begin(), list.end(), [](Session *a, Session *b) { return a->first() < b->first(); });
    return list;
}

} // namespace

void ResventLoaderTests::initTestCase()
{
    // QGuiApplication, not QCoreApplication: the loader's constructor loads its icon as a
    // QPixmap. Each suite owns its own.
    static int argc = 1;
    static char appName[] = "test";
    static char *argv[] = { appName, nullptr };
    m_app = new QGuiApplication(argc, argv);

    if (DatabaseManager::instance().isOpen()) {
        DatabaseManager::instance().close();
    }

    m_tempDir = new QTemporaryDir(QDir::tempPath() + QStringLiteral("/oscar-resventloadertests-XXXXXX"));
    QVERIFY(m_tempDir->isValid());

    m_previousAppData = GetAppData();
    SetAppData(m_tempDir->path());

    p_profile = nullptr;
    p_pref = new Preferences(QStringLiteral("Preferences"));
    p_pref->Open();
    AppSetting = new AppWideSetting(p_pref);
    QVERIFY(DatabaseManager::instance().initialize(m_tempDir->path() + QStringLiteral("/oscar.db")));

    if (CPAP_Obstructive == 0) {
        schema::init();
    }
    if (RESVENT_Mode == 0) {
        ResventLoader().initChannels();
    }
    Profiles::Scan();

    const QString profileDir = m_tempDir->path() + QStringLiteral("/Profiles/") + kProfileName;
    p_profile = Profiles::Get(kProfileName);
    if (p_profile == nullptr) {
        p_profile = Profiles::Create(kProfileName, &profileDir);
    }
    QVERIFY(p_profile != nullptr);
}

void ResventLoaderTests::testLaterUsageOfDayImported()
{
    QTemporaryDir dir;
    const QString card = makeCard(dir, QStringLiteral("RVTEST1"));
    writeUsage(card, QStringLiteral("01"), usageStart(), 60, 6, 2);

    ResventLoader loader;
    QCOMPARE(loader.Open(card), 1);

    // The device adds a second usage to the same day folder before the next import.
    writeUsage(card, QStringLiteral("02"), usageStart(2), 60, 6, 2);
    QCOMPARE(loader.Open(card), 1);
    QCOMPARE(machineFor(loader, card)->sessionlist.size(), 2);

    // Nothing new: nothing imported.
    QCOMPARE(loader.Open(card), 0);
}

void ResventLoaderTests::testWaveformsEndWithTheirData()
{
    QTemporaryDir dir;
    const QString card = makeCard(dir, QStringLiteral("RVTEST2"));
    // 45 s of use; the high-rate file holds 20 s, the low-rate file 30 s.
    writeUsage(card, QStringLiteral("01"), usageStart(), 45, 2, 1);

    ResventLoader loader;
    QCOMPARE(loader.Open(card), 1);
    const QList<Session *> sessions = sessionsOf(machineFor(loader, card));
    QCOMPARE(sessions.size(), 1);
    Session *s = sessions.first();

    QCOMPARE(s->last() - s->first(), qint64(45000));
    QVERIFY2(s->last(CPAP_FlowRate) - s->first() <= 20000,
             qPrintable(QStringLiteral("flow ends %1 ms after the start").arg(s->last(CPAP_FlowRate) - s->first())));
    // 15 low-rate samples, 2 s apart: the last at 28 s.
    QCOMPARE(s->last(CPAP_Pressure) - s->first(), qint64(28000));
}

void ResventLoaderTests::testPartialChunkNotPadded()
{
    QTemporaryDir dir;
    const QString card = makeCard(dir, QStringLiteral("RVTEST8"));
    writeUsage(card, QStringLiteral("01"), usageStart(), 25, 2, 1);
    // Two whole chunks, then half a Pressure chunk and no Flow: the file stops mid-chunk.
    QByteArray file = highRateFile(2);
    file.append(QByteArray(125 * 2, '\x10'));
    writeBinary(dayFolder(card) + QStringLiteral("W01_01"), file);

    ResventLoader loader;
    QCOMPARE(loader.Open(card), 1);
    const QList<Session *> sessions = sessionsOf(machineFor(loader, card));
    QCOMPARE(sessions.size(), 1);
    Session *s = sessions.first();
    QCOMPARE(s->last(CPAP_FlowRate) - s->first(), qint64(20000));
    QCOMPARE(s->last(CPAP_MaskPressure) - s->first(), qint64(25000));
}

void ResventLoaderTests::testNonNumericValuesSkipped()
{
    QTemporaryDir dir;
    const QString card = makeCard(dir, QStringLiteral("RVTEST3"));
    const qint64 start = usageStart();
    writeUsage(card, QStringLiteral("01"), start, 60, 6, 2,
               { QStringLiteral("ID=17,DT=abc,DR=5,GD=0,"),
                 QStringLiteral("ID=x,DT=%1,DR=5,GD=0,").arg(start + 10),
                 QStringLiteral("ID=17,DT=%1,DR=10,GD=0,").arg(start + 20) });
    // A second usage whose start is not a number.
    writeUsage(card, QStringLiteral("02"), usageStart(2), 60, 6, 2);
    writeText(dayFolder(card) + QStringLiteral("STAT02"), { QStringLiteral("secStart=abc"), QStringLiteral("secUsed=60") });

    ResventLoader loader;
    QCOMPARE(loader.Open(card), 1);
    const QList<Session *> sessions = sessionsOf(machineFor(loader, card));
    QCOMPARE(sessions.size(), 1);
    QCOMPARE(sessions.first()->count(CPAP_Obstructive), EventDataType(1));
}

void ResventLoaderTests::testLinesWithoutValueSkipped()
{
    QTemporaryDir dir;
    const QString card = makeCard(dir, QStringLiteral("RVTEST4"));
    writeText(card + QStringLiteral("/THERAPY/CONFIG/TCTRL"), { QStringLiteral("VentMode=3"), QStringLiteral("broken") });
    writeUsage(card, QStringLiteral("01"), usageStart(), 60, 6, 2);
    writeText(dayFolder(card) + QStringLiteral("STAT01"),
              { QStringLiteral("secStart=%1").arg(usageStart()), QStringLiteral("garbage"), QStringLiteral("secUsed=60") });

    ResventLoader loader;
    QCOMPARE(loader.Open(card), 1);
    const QList<Session *> sessions = sessionsOf(machineFor(loader, card));
    QCOMPARE(sessions.size(), 1);
    QCOMPARE(sessions.first()->last() - sessions.first()->first(), qint64(60000));
}

void ResventLoaderTests::testNonNumericFolderNamesSkipped()
{
    QTemporaryDir dir;
    const QString card = makeCard(dir, QStringLiteral("RVTEST5"));
    writeUsage(card, QStringLiteral("01"), usageStart(), 60, 6, 2);
    QVERIFY(QDir().mkpath(card + QStringLiteral("/THERAPY/RECORD/2023ab/15")));
    QVERIFY(QDir().mkpath(card + QStringLiteral("/THERAPY/RECORD/202301/xy")));

    ResventLoader loader;
    QCOMPARE(loader.Open(card), 1);
}

void ResventLoaderTests::testUnreadableWaveformHeaderPassedOver()
{
    QTemporaryDir dir;
    const QString card = makeCard(dir, QStringLiteral("RVTEST6"));
    writeUsage(card, QStringLiteral("01"), usageStart(), 40, 2, 1);

    // The first high-rate file is unreadable (same size as a two-chunk file), the second holds
    // the next 20 s. Its data belongs after the first file's span, not at the usage start.
    QByteArray garbage = highRateFile(2);
    QRandomGenerator rng(42);
    for (char &c : garbage) {
        c = char(rng.bounded(256));
    }
    qToLittleEndian<quint16>(60000, garbage.data() + 0x12);
    writeBinary(dayFolder(card) + QStringLiteral("W01_01"), garbage);
    writeBinary(dayFolder(card) + QStringLiteral("W01_02"), highRateFile(2));

    ResventLoader loader;
    QCOMPARE(loader.Open(card), 1);
    const QList<Session *> sessions = sessionsOf(machineFor(loader, card));
    QCOMPARE(sessions.size(), 1);
    Session *s = sessions.first();
    QCOMPARE(s->first(CPAP_FlowRate) - s->first(), qint64(20000));
    QVERIFY(s->last(CPAP_FlowRate) - s->first() <= 40000);
}

void ResventLoaderTests::testUnknownChannelNameIgnored()
{
    QTemporaryDir dir;
    const QString card = makeCard(dir, QStringLiteral("RVTEST7"));
    writeUsage(card, QStringLiteral("01"), usageStart(), 60, 6, 2);
    writeBinary(dayFolder(card) + QStringLiteral("P01_01"), lowRateFile(2, { "Press", "Newthing", "Leak" }));

    ResventLoader loader;
    QCOMPARE(loader.Open(card), 1);
    const QList<Session *> sessions = sessionsOf(machineFor(loader, card));
    QCOMPARE(sessions.size(), 1);
    // Press and Leak keep their own samples: 15 per chunk, 2 chunks.
    QCOMPARE(sessions.first()->last(CPAP_Pressure) - sessions.first()->first(), qint64(58000));
    QCOMPARE(sessions.first()->count(CPAP_Pressure), EventDataType(30));
    QCOMPARE(sessions.first()->count(CPAP_Leak), EventDataType(30));
}

void ResventLoaderTests::cleanupTestCase()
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
