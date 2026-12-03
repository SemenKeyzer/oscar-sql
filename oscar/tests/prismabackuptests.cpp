#include "prismabackuptests.h"
#include "SleepLib/loader_plugins/prisma_loader.h"
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#define MINIZ_NO_ZLIB_COMPATIBLE_NAMES
#include "SleepLib/thirdparty/miniz.h"

namespace {

bool writeFile(const QString &path, const QByteArray &data)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
}

QByteArray readFile(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// A synthetic therapy.pdat: a zip holding one small member per session file name.
bool writeTherapyArchive(const QString &path, const QStringList &members)
{
    mz_zip_archive zip;
    memset(&zip, 0, sizeof(zip));
    if (!mz_zip_writer_init_heap(&zip, 0, 0)) return false;
    bool ok = true;
    for (const QString &m : members) {
        const QByteArray name = m.toUtf8();
        ok = ok && mz_zip_writer_add_mem(&zip, name.constData(), name.constData(), size_t(name.size()), MZ_DEFAULT_COMPRESSION);
    }
    void *buf = nullptr;
    size_t size = 0;
    ok = ok && mz_zip_writer_finalize_heap_archive(&zip, &buf, &size);
    if (ok) ok = writeFile(path, QByteArray(static_cast<const char *>(buf), int(size)));
    mz_free(buf);
    mz_zip_writer_end(&zip);
    return ok;
}

const char *const kNight1 = "mnt/flash/data/therapy/events/20260925/event_000600.xml";
const char *const kNight2 = "mnt/flash/data/therapy/events/20260926/event_000625.xml";

} // namespace

void PrismaBackupTests::testBackupRefreshesAGrowingTherapyFile()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString card = tmp.path() + QStringLiteral("/card");
    const QString backup = tmp.path() + QStringLiteral("/Backup");
    QVERIFY(QDir().mkpath(card));
    QVERIFY(writeTherapyArchive(card + QStringLiteral("/therapy.pdat"), { kNight1 }));
    QVERIFY(PrismaLoader::backupCard(card, backup));
    QVERIFY(writeTherapyArchive(card + QStringLiteral("/therapy.pdat"), { kNight1, kNight2 }));
    QVERIFY(PrismaLoader::backupCard(card, backup));
    QCOMPARE(readFile(backup + QStringLiteral("/therapy.pdat")), readFile(card + QStringLiteral("/therapy.pdat")));
    QCOMPARE(QDir(backup).entryList({ QStringLiteral("therapy.pdat.*") }, QDir::Files).size(), 0);
}

// A replaced or formatted card lacks sessions the old copy has: keep the old copy, dated.
void PrismaBackupTests::testBackupKeepsTheOldTherapyFileWhenSessionsWouldBeLost()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString card = tmp.path() + QStringLiteral("/card");
    const QString backup = tmp.path() + QStringLiteral("/Backup");
    QVERIFY(QDir().mkpath(card));
    QVERIFY(writeTherapyArchive(card + QStringLiteral("/therapy.pdat"), { kNight1, kNight2 }));
    QVERIFY(PrismaLoader::backupCard(card, backup));
    const QByteArray older = readFile(backup + QStringLiteral("/therapy.pdat"));
    QVERIFY(writeTherapyArchive(card + QStringLiteral("/therapy.pdat"), { kNight2 }));
    QVERIFY(PrismaLoader::backupCard(card, backup));
    QCOMPARE(readFile(backup + QStringLiteral("/therapy.pdat")), readFile(card + QStringLiteral("/therapy.pdat")));
    const QStringList kept = QDir(backup).entryList({ QStringLiteral("therapy.pdat.*") }, QDir::Files);
    QCOMPARE(kept.size(), 1);
    QCOMPARE(readFile(backup + QStringLiteral("/") + kept.first()), older);
}


void PrismaBackupTests::testBackupKeepsReadableCopyWhenIncomingArchiveIsInvalid()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString card = tmp.filePath(QStringLiteral("card"));
    const QString backup = tmp.filePath(QStringLiteral("Backup/card"));
    QVERIFY(QDir().mkpath(card));
    const QString therapy = card + QStringLiteral("/therapy.pdat");
    QVERIFY(writeTherapyArchive(therapy, { kNight1 }));
    QVERIFY(PrismaLoader::backupCard(card, backup));
    const QByteArray previous = readFile(backup + QStringLiteral("/therapy.pdat"));
    QVERIFY(writeFile(therapy, "incomplete"));
    QVERIFY(!PrismaLoader::backupCard(card, backup));
    QCOMPARE(readFile(backup + QStringLiteral("/therapy.pdat")), previous);
}
