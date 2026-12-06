/* Contec Bluetooth LE protocol unit tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include <QDir>
#include <QFile>
#include <QSet>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTimer>

#include "contectests.h"
#include "SleepLib/loader_plugins/cms50f37_loader.h"
#include "SleepLib/viatomble/contec.h"
#include "SleepLib/viatomble/viatomble_link.h"

using namespace ViatomBle;
using namespace ViatomBle::Contec;

namespace {

struct FakeRecording
{
    int user;
    int segment;
    QDateTime start;
    QVector<int> spo2, pulse;
};

QByteArray bytes(std::initializer_list<int> v)
{
    QByteArray b;
    for (int x : v) {
        b.append(char(x));
    }
    return b;
}

//! Appends the sum-AND-7F checksum, worked out here and not by the code under test.
QByteArray sealed(QByteArray b)
{
    int sum = 0;
    for (char c : b) {
        sum += quint8(c);
    }
    b.append(char(sum % 128));
    return b;
}

/*! A Contec oximeter as Contec's app expects it to behave. The packets are built here
 *  from the description of the formats, not with the code under test (apart from the
 *  key derivation and AES, which have their own tests). */
class FakeContec : public Link
{
  public:
    QList<FakeRecording> recordings;
    int protocolVersion = 12;
    int formats = 2;               // bit 0: format 1, bit 1: format 3, bit 2: format 4
    int capabilities = 0x40;
    bool silent = false;
    bool deleted = false;
    bool clockSet = false;
    QSet<int> corruptOnce;         // kind * 1000 + packet index: sent once with a bad checksum
    bool pcOnly = false;           // knows only what Contec's PC software sends: F0 to the rest
    bool shortVersion = false;     // the version reply of older firmware: 8 bytes
    bool manualMode = false;       // one "Manual" recording (recordings[0]) and no others
    QList<QByteArray> commands;    // as understood (decrypted)
    QList<QByteArray> rawWrites;
    int badChecksums = 0;

    void send(const QByteArray &data) override
    {
        rawWrites.append(data);
        m_in.append(data);
        // Commands have fixed lengths by type; the key exchange comes in two parts.
        while (!m_in.isEmpty()) {
            const int type = quint8(m_in[0]);
            int len = -1;
            if (type == 0xF3 && m_in.size() >= 2 && quint8(m_in[1]) == 16) {
                len = 22;
            } else if (type == 0xF4 && m_in.size() >= 2) {
                const int n = quint8(m_in[1]);
                len = 2 + (n + 3 + 6) / 7 + n + 3 + 1;
            } else if (type == 0x9D && m_in.size() >= 2) {
                const int sub = quint8(m_in[1]);
                len = (sub == 3 || sub == 4) ? 9 : 8;
            } else {
                switch (type) {
                case 0x83: len = 10; break;
                case 0x8F: len = 4; break;
                case 0xA2: case 0xA3: len = 5; break;
                case 0x90: case 0x8E: case 0x9C: case 0xA0: case 0xA1: len = 3; break;
                case 0x9D: break;   // needs its second byte
                default: len = 2; break;
                }
            }
            if (len < 0 || m_in.size() < len) {
                return;
            }
            const QByteArray cmd = m_in.left(len);
            m_in.remove(0, len);
            if (type != 0xF4 && sealed(cmd.left(len - 1)) != cmd) {
                badChecksums++;
            }
            if (type == 0xF4) {
                handle(decryptCommand(cmd));
            } else {
                handle(cmd);
            }
        }
    }

    static const QByteArray deviceId() { return QByteArrayLiteral("21A00357"); }

  private:
    static QByteArray reversed(QByteArray b)
    {
        std::reverse(b.begin(), b.end());
        return b;
    }

    //! Moves bit 7 of count bytes from first on into packing bytes at packAt (7 bits each).
    static void pack(QByteArray &b, int first, int count, int packAt)
    {
        for (int i = 0; i < count; i++) {
            if (quint8(b[first + i]) & 0x80) {
                b[packAt + i / 7] = char(quint8(b[packAt + i / 7]) | (1 << (i % 7)));
                b[first + i] = char(quint8(b[first + i]) & 0x7F);
            }
        }
    }

    QByteArray decryptCommand(const QByteArray &f)
    {
        const int n = quint8(f[1]);
        const int packing = (n + 3 + 6) / 7;
        QByteArray body = f.mid(2 + packing, n + 3);
        for (int i = 0; i < n + 3; i++) {
            if (quint8(f[2 + i / 7]) & (1 << (i % 7))) {
                body[i] = char(quint8(body[i]) | 0x80);
            }
        }
        QByteArray iv = encryptArray(m_device16, reversed(deviceId()));
        iv[13] = body[n + 2];
        iv[14] = body[n + 1];
        iv[15] = body[n];
        return aesCtr(body.left(n), encryptArray(m_device16, deviceId()), iv);
    }

    void emitChunks(const QByteArray &frame)
    {
        QTimer::singleShot(0, this, [this, frame]() {
            for (int i = 0; i < frame.size(); i += 20) {
                emit dataReceived(frame.mid(i, 20));
            }
        });
    }

    void reply(const QByteArray &frame)
    {
        if (!m_encrypted) {
            emitChunks(frame);
            return;
        }
        // 84 len packing data counter(3) checksum; the counter goes up with every reply.
        m_counter++;
        const QByteArray counter = bytes({ m_counter & 0xFF, (m_counter >> 8) & 0xFF, 0x80 });
        QByteArray iv = encryptArray(m_time16, reversed(deviceId()));
        iv[13] = counter[2];
        iv[14] = counter[1];
        iv[15] = counter[0];
        const QByteArray cipher = aesCtr(frame, encryptArray(m_time16, deviceId()), iv);
        const int n = cipher.size();
        const int packing = (n + 3 + 6) / 7;
        QByteArray out = bytes({ 0x84, n }) + QByteArray(packing, '\0') + cipher + counter;
        pack(out, 2 + packing, n + 3, 2);
        emitChunks(sealed(out));
    }

    void sendHeader()
    {
        if (m_next >= recordings.size()) {
            reply(sealed(bytes({ 0xEC, 0x40 }) + QByteArray(18, '\0')));   // no samples
            return;
        }
        const FakeRecording &r = recordings.at(m_next);
        const int n = r.spo2.size();
        QByteArray f = bytes({ 0xEC, (m_next == recordings.size() - 1 ? 0x40 : 0), r.user, r.segment,
                               r.start.date().year() - 2000, r.start.date().month(), r.start.date().day(),
                               r.start.time().hour(), r.start.time().minute(), r.start.time().second(),
                               n & 0x7F, (n >> 7) & 0x7F, (n >> 14) & 0x7F, (n >> 21) & 0x7F });
        f.append(QByteArray(6, '\0'));
        reply(sealed(f));
        m_current = m_next;
        m_next++;
    }

    //! Recordings are asked for by user and segment, in any order.
    const FakeRecording *find(int user, int segment) const
    {
        for (const FakeRecording &r : recordings) {
            if (r.user == user && r.segment == segment) {
                return &r;
            }
        }
        return nullptr;
    }

    //! The "Manual" recording's packets: 27 samples each, the first as it is, the rest as steps.
    void streamManual(const QVector<int> &v, int kind, int from)
    {
        const int none = kind == 1 ? 127 : 255;
        for (int index = from; index * 27 < v.size(); index++) {
            QByteArray f = bytes({ kind == 1 ? 0xD3 : 0xD2, index & 0x7F, (index >> 7) & 0x7F, 0, 0 });
            auto at = [&v, index, none](int i) { return index * 27 + i < v.size() ? v[index * 27 + i] : none; };
            int flags = 0;
            int value = at(0);
            if (value == none) {
                f.append(char(0x7F));
                flags |= 1;
            } else {
                f.append(char(value & 0x7F));
                flags |= (value & 0x80) ? 1 : 0;
            }
            for (int k = 1; k < 14; k++) {
                const int a = at(2 * k - 1), b = at(2 * k);
                if (a == none) {
                    Q_ASSERT(b == none);   // "no reading" comes in pairs here
                    f.append(char(0x7F));
                    flags |= 1 << k;
                    continue;
                }
                const int da = a - value;
                Q_ASSERT(qAbs(da) < 8);
                if (da < 0) {
                    flags |= 1 << k;
                }
                value = a;
                int low = 0x0F;
                if (b != none) {
                    const int db = b - value;
                    Q_ASSERT(qAbs(db) < 8);
                    low = db < 0 ? (8 | -db) : db;
                    value = b;
                }
                f.append(char((qAbs(da) << 4) | low));
            }
            f[3] = char(flags & 0x7F);
            f[4] = char((flags >> 7) & 0x7F);
            sendPacket(f, kind, index);
        }
    }

    void sendPacket(QByteArray f, int kind, int index)
    {
        f = sealed(f);
        if (corruptOnce.remove(kind * 1000 + index)) {
            f[f.size() - 1] = char((quint8(f[f.size() - 1]) + 1) & 0x7F);
        }
        reply(f);
    }

    void streamFormat1(const QVector<int> &v, int kind, int from)
    {
        for (int index = from; index * 27 < v.size(); index++) {
            QByteArray f = bytes({ 0xED, 1, kind, 0, 0, index & 0x7F, (index >> 7) & 0x7F, 0, 0 });
            auto at = [&v, index](int i) { return index * 27 + i < v.size() ? v[index * 27 + i] : 255; };
            int first = at(0);
            if (protocolVersion > 13) {
                first ^= 0x56;
            }
            f.append(char(first));
            int previous = at(0);
            for (int i = 1; i < 27; i += 2) {
                int byte = 0;
                for (int k = 0; k < 2; k++) {
                    const int value = at(i + k);
                    int nibble;
                    if (value == 255) {
                        nibble = 7;
                    } else if (previous == 255) {
                        nibble = 8 | (255 - value);   // down from the "no reading" marker
                        Q_ASSERT(255 - value < 7);
                    } else {
                        const int d = value - previous;
                        Q_ASSERT(qAbs(d) < 7);
                        nibble = d < 0 ? (8 | -d) : d;
                    }
                    byte = (byte << 4) | nibble;
                    previous = value;
                }
                f.append(char(byte));
            }
            pack(f, 9, 14, 7);
            sendPacket(f, kind, index);
        }
    }

    void streamFormat3(const QVector<int> &v, int kind, int from)
    {
        for (int index = from; index * 21 < v.size(); index++) {
            QByteArray f = bytes({ 0xED, 3, kind, index & 0x7F, (index >> 7) & 0x7F, 0, 0, 0 });
            for (int i = 0; i < 21; i++) {
                f.append(char(index * 21 + i < v.size() ? v[index * 21 + i] : 0));
            }
            pack(f, 8, 21, 5);
            sendPacket(f, kind, index);
        }
    }

    void streamFormat4(const QVector<int> &v, int kind, int from)
    {
        // Run-code everything, then cut it into 21-byte packets.
        QByteArray coded;
        int base = -1;
        for (int i = 0; i < v.size();) {
            if (base < 0 || v[i] > base || base - v[i] > 14) {
                base = v[i];
                coded.append(char(0xF0 | (base >> 4))).append(char(0xF0 | (base & 0x0F)));
            }
            const int high = base - v[i];
            i++;
            int low = 0x0F;   // none
            if (i < v.size() && v[i] <= base && base - v[i] <= 14) {
                low = base - v[i];
                i++;
            }
            coded.append(char((high << 4) | low));
        }
        while (coded.size() % 21) {
            coded.append(char(0xFF));   // half a base setting: carries nothing
        }
        for (int index = from; index * 21 < coded.size(); index++) {
            QByteArray f = bytes({ 0xED, 4, kind, index & 0x7F, (index >> 7) & 0x7F, 0, 0, 0 });
            f.append(coded.mid(index * 21, 21));
            pack(f, 8, 21, 5);
            sendPacket(f, kind, index);
        }
    }

    void handle(const QByteArray &c)
    {
        commands.append(c);
        if (silent) {
            return;
        }
        const int type = quint8(c[0]);
        const int sub = c.size() > 2 ? quint8(c[1]) : -1;
        switch (type) {
        case 0x81:
            reply(sealed(bytes({ 0xF1 }) + deviceId()));
            return;
        case 0x82:
            if (shortVersion) {
                reply(sealed(bytes({ 0xF2, 0, 0, 2, 2, 0, protocolVersion })));
                return;
            }
            reply(bytes({ 0xF2, 3, 2, 1, 0, 0, protocolVersion, 0, 6 }) + QByteArrayLiteral("CMS50K") + bytes({ 0, 3 })
                  + QByteArrayLiteral("1.0"));
            return;
        case 0xF3: {
            // The phone's 16 bytes; answer with ours, and encrypt from here on.
            m_time16 = c.mid(5, 16);
            for (int i = 0; i < 16; i++) {
                if (quint8(c[2 + i / 7]) & (1 << (i % 7))) {
                    m_time16[i] = char(quint8(m_time16[i]) | 0x80);
                }
            }
            m_device16 = QByteArray::fromHex("00112233445566778899aabbccddeeff");
            QByteArray f = bytes({ 0x83, 16, 0, 0, 0 }) + m_device16;
            pack(f, 5, 16, 2);
            emitChunks(sealed(f));
            m_encrypted = true;
            return;
        }
        case 0x83:
            clockSet = true;
            reply(sealed(bytes({ 0xF3, 0 })));
            return;
        case 0x8F:
            if (pcOnly) {
                reply(sealed(bytes({ 0xF0 })));
                return;
            }
            reply(sealed(bytes({ 0xFF, 0 })));
            return;
        case 0x9F:
            m_next = 0;
            if (manualMode) {
                reply(sealed(bytes({ 0xEF, 0, 1, 0, 0, 0, 0 })));   // something stored, not "Auto"
                return;
            }
            reply(sealed(bytes({ 0xEF, 0, recordings.isEmpty() ? 0 : 1, capabilities, 0, 0, 0 })));
            return;
        case 0xA0: {
            if (!manualMode || recordings.isEmpty()) {
                reply(sealed(bytes({ 0xD0 }) + QByteArray(12, '\0')));
                return;
            }
            const FakeRecording &r = recordings.first();
            const int n = r.spo2.size();
            reply(sealed(bytes({ 0xD0, 0, r.start.date().year() - 2000, r.start.date().month(), r.start.date().day(),
                                 r.start.time().hour(), r.start.time().minute(), r.start.time().second(), 0, 0,
                                 n & 0x7F, (n >> 7) & 0x7F, (n >> 14) & 0x7F })));
            return;
        }
        case 0xA1:
            deleted = true;
            return;
        case 0xA3:
        case 0xA2:
            if (manualMode && !recordings.isEmpty()) {
                const int kind = type == 0xA3 ? 1 : 2;
                streamManual(kind == 1 ? recordings.first().spo2 : recordings.first().pulse, kind,
                             quint8(c[2]) | (quint8(c[3]) << 7));
            }
            return;
        case 0x90:
            if (pcOnly) {
                reply(sealed(bytes({ 0xF0 })));
                return;
            }
            m_next = 0;
            m_current = -1;
            reply(sealed(bytes({ 0xE0, 6, int(recordings.size()) & 0x7F, int(recordings.size()) >> 7 }) + QByteArray(10, '\0')));
            return;
        case 0x8E:
            if (pcOnly) {
                reply(sealed(bytes({ 0xF0 })));
                return;
            }
            reply(sealed(bytes({ 0xFE, 6, formats, 0, 0, 0 })));
            return;
        case 0x9C:
            sendHeader();
            return;
        case 0x9D: {
            if (sub == 0x7F) {
                deleted = true;
                return;
            }
            if (sub == 2) {
                return;   // stop
            }
            const FakeRecording *r = find(quint8(c[3]), quint8(c[4]));
            if (!r) {
                reply(sealed(bytes({ 0xF0 })));
                return;
            }
            const int kind = quint8(c[2]);
            const int from = quint8(c[5]) | (quint8(c[6]) << 7);
            const QVector<int> &v = (kind == 1) ? r->spo2 : r->pulse;
            if (sub == 1) {
                streamFormat1(v, kind, from);
            } else if (sub == 3) {
                streamFormat3(v, kind, from);
            } else {
                streamFormat4(v, kind, from);
            }
            return;
        }
        default:
            return;
        }
    }

    QByteArray m_in;
    bool m_encrypted = false;
    QByteArray m_time16, m_device16;
    int m_counter = 0;
    int m_next = 0;
    int m_current = -1;
};

//! A night-like recording: values that drift a little, with a few "no reading" samples.
FakeRecording makeRecording(int user, int segment, const QDateTime &start, int samples, bool gaps)
{
    FakeRecording r{ user, segment, start, {}, {} };
    int spo2 = 96, pulse = 62;
    for (int i = 0; i < samples; i++) {
        spo2 = qBound(88, spo2 + ((i * 7) % 5) - 2, 99);
        pulse = qBound(48, pulse + ((i * 11) % 7) - 3, 180);
        // A gap is the last sample of a step-coded packet (27 samples): in that format a
        // step after "no reading" counts from 255, as Contec's app has it.
        const bool gap = gaps && i % 27 == 26 && (i / 27) % 3 == 1;
        r.spo2.append(gap ? 255 : spo2);
        r.pulse.append(gap ? 255 : pulse);
    }
    return r;
}

std::unique_ptr<ContecDownloader> makeDownloader(FakeContec &dev)
{
    auto dl = std::make_unique<ContecDownloader>(&dev);
    dl->setReplyTimeout(300);
    dl->setPauses(5, 20);
    return dl;
}

void addTwoRecordings(FakeContec &dev)
{
    dev.recordings.append(makeRecording(0, 1, QDateTime(QDate(2026, 11, 29), QTime(22, 41, 7)), 1000, false));
    dev.recordings.append(makeRecording(0, 2, QDateTime(QDate(2026, 11, 30), QTime(23, 5, 30)), 333, false));
}

} // namespace

void ContecTests::initTestCase()
{
    if (QCoreApplication::instance() == nullptr) {
        static int argc = 1;
        static char name[] = "test";
        static char *argv[] = { name, nullptr };
        m_app = new QCoreApplication(argc, argv);
    }
    qRegisterMetaType<ViatomBle::DeviceInfo>();
}

void ContecTests::cleanupTestCase()
{
    delete m_app;
    m_app = nullptr;
}

void ContecTests::testCommands()
{
    // As Contec's app builds them.
    QCOMPARE(cmdDeviceId(), QByteArray::fromHex("8101"));
    QCOMPARE(cmdVersion(), QByteArray::fromHex("8202"));
    QCOMPARE(cmdAfterTime(), QByteArray::fromHex("8f040013"));
    QCOMPARE(cmdCapabilities(), QByteArray::fromHex("9f1f"));
    QCOMPARE(cmdRecordingCount(), QByteArray::fromHex("900616"));
    QCOMPARE(cmdStorageFormats(), QByteArray::fromHex("8e0614"));
    QCOMPARE(cmdNextRecording(), QByteArray::fromHex("9c011d"));
    // 2026-12-01 13:45:59.300: ms 300 = 0x2C, 0x02
    QCOMPARE(cmdSetTime(QDateTime(QDate(2026, 12, 1), QTime(13, 45, 59, 300))),
             sealed(QByteArray::fromHex("831a0c010d2d3b2c02")));
    QCOMPARE(cmdData(1, 2, 0, 3, 130), sealed(QByteArray::fromHex("9d010200030201")));
    QCOMPARE(cmdData(3, 1, 1, 2, 16385), sealed(QByteArray::fromHex("9d03010102010001")));
    QCOMPARE(cmdData(4, 1, 0, 1, 0).size(), 9);
    QCOMPARE(cmdStopData(2, 0, 3), sealed(QByteArray::fromHex("9d020200030000")));
    QVERIFY(checksumOk(cmdNextRecording()));
    QVERIFY(!checksumOk(QByteArray::fromHex("9c011e")));
    // Nothing OSCAR builds is the delete command.
    QVERIFY(!cmdData(1, 1, 0, 1, 0).startsWith(QByteArray::fromHex("9d7f")));
}

void ContecTests::testSplitter()
{
    Contec::FrameSplitter s;
    const QByteArray id = sealed(bytes({ 0xF1 }) + QByteArrayLiteral("21A00357"));
    const QByteArray ack = sealed(bytes({ 0xFF, 0 }));
    const QByteArray count = sealed(bytes({ 0xE0, 6, 2, 0 }) + QByteArray(10, '\0'));
    // Junk first, frames split across notifications.
    QList<QByteArray> frames = s.feed(QByteArray::fromHex("0102") + id.left(4));
    QVERIFY(frames.isEmpty());
    frames = s.feed(id.mid(4) + ack + count.left(5));
    QCOMPARE(frames.size(), 2);
    QCOMPARE(frames[0], id);
    QCOMPARE(frames[1], ack);
    frames = s.feed(count.mid(5));
    QCOMPARE(frames.size(), 1);
    QCOMPARE(frames[0], count);
    // A frame cut short ends where the next one starts; an unknown type too.
    frames = s.feed(id.left(6) + bytes({ 0xC1, 1, 2 }) + ack);
    QCOMPARE(frames.size(), 3);
    QCOMPARE(frames[0], id.left(6));
    QCOMPARE(frames[1], bytes({ 0xC1, 1, 2 }));
    QCOMPARE(frames[2], ack);
    // The version reply's length depends on the strings in it.
    const QByteArray version = bytes({ 0xF2, 3, 2, 1, 0, 0, 12, 0, 6 }) + QByteArrayLiteral("CMS50K") + bytes({ 0, 3 })
                             + QByteArrayLiteral("1.0");
    QCOMPARE(frameLength(version), version.size());
    QCOMPARE(frameLength(bytes({ 0xF2, 3, 2, 1, 0, 0, 12, 0, 0 })), 9);
    QCOMPARE(frameLength(version.left(8)), 0);
    QCOMPARE(s.feed(version + ack).size(), 2);
}

void ContecTests::testRecordingHeader()
{
    // Last, with PI; user 1, segment 5; 2026-11-30 23:05:30; 20000 samples = 0x20 0x1C 0x01.
    const QByteArray f = sealed(bytes({ 0xEC, 0x41, 1, 5, 26, 11, 30, 23, 5, 30, 0x20, 0x1C, 0x01, 0, 0, 0, 0, 0, 0, 0 }));
    QCOMPARE(f.size(), 21);
    QCOMPARE(frameLength(f), 21);
    Recording r;
    QVERIFY(parseRecording(f, r));
    QVERIFY(r.last);
    QVERIFY(r.hasPi);
    QCOMPARE(r.user, 1);
    QCOMPARE(r.segment, 5);
    QCOMPARE(r.start, QDateTime(QDate(2026, 11, 30), QTime(23, 5, 30)));
    QCOMPARE(r.samples, 20000);
    QCOMPARE(recordingName(r), QStringLiteral("CONTEC_20261130230530_1_5.spo2"));
    QVERIFY(!parseRecording(bytes({ 0xEC, 0 }), r));
}

void ContecTests::testFormat1()
{
    // Index 3; the first value is 0x9C (156: bit 7 comes from the packing byte), then
    // +1, -2, no reading, -5 (from 255), 0...
    QByteArray f = bytes({ 0xED, 1, 2, 0, 0, 3, 0, 0x01, 0, 0x1C, 0x1A, 0x7D });
    f.append(QByteArray(11, '\0'));
    f = sealed(f);
    QCOMPARE(f.size(), 24);
    QCOMPARE(frameLength(f), 24);
    QCOMPARE(dataFormat(f), 1);
    QCOMPARE(dataKind(f), 2);
    QCOMPARE(dataIndex(f), 3);
    const QVector<int> v = decodeFormat1(f, 12);
    QCOMPARE(v.size(), 27);
    QCOMPARE(v[0], 156);
    QCOMPARE(v[1], 157);
    QCOMPARE(v[2], 155);
    QCOMPARE(v[3], 255);
    QCOMPARE(v[4], 250);
    QCOMPARE(v[26], 250);
    // Newer firmware hides the first value: 0x1C with bit 7 is 0x9C, XOR 0x56 = 0xCA.
    QCOMPARE(decodeFormat1(f, 14)[0], 0xCA);
    QCOMPARE(decodeFormat1(f, 14)[1], 0xCB);
}

void ContecTests::testFormat3()
{
    QByteArray f = bytes({ 0xED, 3, 1, 2, 1, 0x02, 0, 0x40 });
    for (int i = 0; i < 21; i++) {
        f.append(char(90 + i));
    }
    f = sealed(f);
    QCOMPARE(f.size(), 30);
    QCOMPARE(frameLength(f), 30);
    QCOMPARE(dataIndex(f), 130);
    const QVector<int> v = decodeFormat3(f);
    QCOMPARE(v.size(), 21);
    QCOMPARE(v[0], 90);
    QCOMPARE(v[1], 91 + 128);    // bit 1 of the first packing byte
    QCOMPARE(v[20], 110 + 128);  // bit 6 of the third
    QCOMPARE(v[19], 109);
}

void ContecTests::testRunCoded()
{
    // Base 0x62 (98): "10" gives 97, 98; "2F" gives 96 alone; a new base 0x3C (60): "05" gives 60, 55.
    QByteArray f = bytes({ 0xED, 4, 1, 0, 0, 0, 0, 0, 0xF6, 0xF2, 0x10, 0x2F, 0xF3, 0xFC, 0x05 });
    f.append(QByteArray(13, char(0x11)));
    f.append(char(0xF4));   // half of a base setting; the other half is in the next packet
    QCOMPARE(f.size(), 29);
    // The fake's packing, done by hand: bytes 8, 9, 12, 13 and 28 have bit 7 set.
    f[5] = char(0x33);
    f[7] = char(0x40);
    for (int i = 8; i < 29; i++) {
        f[i] = char(quint8(f[i]) & 0x7F);
    }
    f = sealed(f);
    RunDecoder d;
    QVector<int> v;
    d.decode(f, v);
    QCOMPARE(v.size(), 5 + 26);
    QCOMPARE(v[0], 97);
    QCOMPARE(v[1], 98);
    QCOMPARE(v[2], 96);
    QCOMPARE(v[3], 60);
    QCOMPARE(v[4], 55);
    QCOMPARE(v[5], 59);

    // The next packet starts with the other half (F7 -> base 0x47 = 71), then "00".
    QByteArray g = bytes({ 0xED, 4, 1, 1, 0, 0x01, 0, 0, 0x77, 0x00 });
    g.append(QByteArray(19, char(0x0F)));
    g = sealed(g);
    v.clear();
    d.decode(g, v);
    QCOMPARE(v.size(), 2 + 19);
    QCOMPARE(v[0], 71);
    QCOMPARE(v[1], 71);
}

void ContecTests::testAesCtr()
{
    // NIST SP 800-38A, F.5.1 (CTR-AES128.Encrypt), two blocks and a part of the third.
    const QByteArray key = QByteArray::fromHex("2b7e151628aed2a6abf7158809cf4f3c");
    const QByteArray iv = QByteArray::fromHex("f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff");
    const QByteArray plain = QByteArray::fromHex("6bc1bee22e409f96e93d7e117393172a"
                                                 "ae2d8a571e03ac9c9eb76fac45af8e51"
                                                 "30c81c46a3");
    const QByteArray cipher = QByteArray::fromHex("874d6191b620e3261bef6864990db6ce"
                                                  "9806f66b7970fdff8617187bb9fffdff"
                                                  "5ae4df3edb");
    QCOMPARE(aesCtr(plain, key, iv), cipher);
    QCOMPARE(aesCtr(cipher, key, iv), plain);
}

void ContecTests::testKeyExchangeFrames()
{
    const QDateTime t(QDate(2026, 12, 1), QTime(13, 45, 59, 300));
    const QByteArray time16 = keyTimeBytes(t);
    QCOMPARE(time16, QByteArray::fromHex("1a0c018dad3b2c02" "9a8c818dadbbac82"));
    const QByteArray cmd = cmdKeyExchange(time16);
    QCOMPARE(cmd.size(), 22);
    // Bit 7 of bytes 3, 4 | 8-13 | 14, 15 goes into the three packing bytes.
    QCOMPARE(cmd, sealed(QByteArray::fromHex("f310" "18" "7e" "03" "1a0c010d2d3b2c02" "1a0c010d2d3b2c02")));

    // The device's answer unpacks the same way.
    QByteArray reply = QByteArray::fromHex("8310" "18" "7e" "03" "1a0c010d2d3b2c02" "1a0c010d2d3b2c02");
    reply = sealed(reply);
    QCOMPARE(reply.size(), 22);
    QCOMPARE(frameLength(reply), 22);
    QCOMPARE(keyReplyBytes(reply), time16);
    QVERIFY(keyReplyBytes(reply.left(10)).isEmpty());

    // The key and the IV differ, and depend on the ID and on every byte.
    const QByteArray key = encryptArray(time16, QByteArrayLiteral("21A00357"));
    const QByteArray iv = encryptArray(time16, QByteArrayLiteral("75300A12"));
    QCOMPARE(key.size(), 16);
    QVERIFY(key != iv);
    QByteArray other = time16;
    other[5] = char(quint8(other[5]) + 1);
    QVERIFY(encryptArray(other, QByteArrayLiteral("21A00357")) != key);
}

void ContecTests::testEncryptedWrapper()
{
    // 3 bytes of data + 3 counter bytes: one packing byte.
    const QByteArray w = wrapEncrypted(QByteArray::fromHex("81ff05"));
    QCOMPARE(w, sealed(QByteArray::fromHex("f403" "03" "017f05" "000102")));
    // 10 bytes: 13 with the counter, two packing bytes.
    const QByteArray data = QByteArray::fromHex("80000000000000ff0080");
    const QByteArray w2 = wrapEncrypted(data);
    QCOMPARE(w2.size(), 2 + 2 + 10 + 3 + 1);
    QCOMPARE(quint8(w2[2]), quint8(0x01));
    QCOMPARE(quint8(w2[3]), quint8(0x05));

    // A reply is laid out the same way.
    QByteArray reply = w2;
    reply[0] = char(0x84);
    reply = sealed(reply.left(reply.size() - 1));
    QCOMPARE(frameLength(reply), reply.size());
    QByteArray cipher, counter;
    QVERIFY(unwrapEncrypted(reply, cipher, counter));
    QCOMPARE(cipher, data);
    QCOMPARE(counter, QByteArray::fromHex("000102"));
    QVERIFY(!unwrapEncrypted(reply.left(8), cipher, counter));
}

void ContecTests::testInfoAndList()
{
    FakeContec dev;
    addTwoRecordings(dev);
    auto dl = makeDownloader(dev);
    QSignalSpy info(dl.get(), &DownloaderBase::infoReceived);
    QSignalSpy failed(dl.get(), &DownloaderBase::failed);
    dl->requestInfo();
    QVERIFY(info.wait(3000));
    QCOMPARE(failed.count(), 0);
    const DeviceInfo d = info.first().first().value<DeviceInfo>();
    QVERIFY(d.valid);
    QCOMPARE(d.serialNumber, QStringLiteral("21A00357"));
    QCOMPARE(d.softwareVersion, QStringLiteral("1.2.3"));
    QCOMPARE(d.model, QStringLiteral("CMS50K"));
    QCOMPARE(d.files, QStringList({ QStringLiteral("CONTEC_20261129224107_0_1.spo2"),
                                    QStringLiteral("CONTEC_20261130230530_0_2.spo2") }));
    QVERIFY(dev.clockSet);   // as the app, unless told not to
    QVERIFY(!dl->isBusy());

    // The clock was set on the way; setTime() says so without asking again.
    const int sent = dev.commands.size();
    QSignalSpy timeSet(dl.get(), &DownloaderBase::timeSet);
    dl->setTime(QDateTime::currentDateTime());
    QVERIFY(timeSet.wait(1000));
    QVERIFY(timeSet.first().first().toString().isEmpty());
    QCOMPARE(dev.commands.size(), sent);
}

void ContecTests::testNothingStored()
{
    {
        FakeContec dev;   // no continuous recordings at all
        dev.capabilities = 0x01;
        auto dl = makeDownloader(dev);
        QSignalSpy info(dl.get(), &DownloaderBase::infoReceived);
        dl->requestInfo();
        QVERIFY(info.wait(3000));
        QVERIFY(info.first().first().value<DeviceInfo>().files.isEmpty());
    }
    {
        FakeContec dev;   // the kind of storage, but nothing in it
        auto dl = makeDownloader(dev);
        QSignalSpy info(dl.get(), &DownloaderBase::infoReceived);
        dl->requestInfo();
        QVERIFY(info.wait(3000));
        QVERIFY(info.first().first().value<DeviceInfo>().files.isEmpty());
    }
}

void ContecTests::testDownload_data()
{
    QTest::addColumn<int>("formats");
    QTest::addColumn<int>("format");
    QTest::addColumn<bool>("gaps");
    QTest::newRow("format 1 (steps)") << 1 << 1 << true;
    QTest::newRow("format 3 (plain)") << 2 << 3 << true;
    QTest::newRow("format 4 (run-coded)") << 4 << 4 << false;
    QTest::newRow("all offered: run-coded") << 7 << 4 << false;
    QTest::newRow("1 and 3 offered: plain") << 3 << 3 << true;
}

void ContecTests::testDownload()
{
    QFETCH(int, formats);
    QFETCH(int, format);
    QFETCH(bool, gaps);
    QTemporaryDir dir;
    FakeContec dev;
    dev.formats = formats;
    dev.recordings.append(makeRecording(0, 1, QDateTime(QDate(2026, 11, 29), QTime(22, 41, 7)), 1000, gaps));
    dev.recordings.append(makeRecording(1, 4, QDateTime(QDate(2026, 11, 30), QTime(23, 5, 30)), 333, gaps));
    auto dl = makeDownloader(dev);
    QSignalSpy info(dl.get(), &DownloaderBase::infoReceived);
    dl->requestInfo();
    QVERIFY(info.wait(3000));
    const QStringList files = info.first().first().value<DeviceInfo>().files;
    QCOMPARE(files.size(), 2);

    QSignalSpy saved(dl.get(), &DownloaderBase::fileSaved);
    QSignalSpy finished(dl.get(), &DownloaderBase::downloadFinished);
    QSignalSpy fileFailed(dl.get(), &DownloaderBase::fileFailed);
    dl->download(files, dir.path(), false);
    QVERIFY(finished.wait(5000));
    QCOMPARE(finished.first().first().toBool(), false);
    QCOMPARE(fileFailed.count(), 0);
    QCOMPARE(saved.count(), 2);

    // The requests were for the format expected, SpO2 then pulse.
    QList<QByteArray> requests;
    for (const QByteArray &c : dev.commands) {
        if (quint8(c[0]) == 0x9D) {
            requests.append(c);
        }
    }
    QCOMPARE(requests.size(), 4);
    QCOMPARE(int(requests[0][1]), format);
    QCOMPARE(int(requests[0][2]), 1);
    QCOMPARE(int(requests[1][2]), 2);
    QCOMPARE(int(requests[2][3]), 1);   // the second recording's user
    QCOMPARE(int(requests[2][4]), 4);   // and segment

    // OSCAR's reader gets back what the oximeter had.
    for (int n = 0; n < 2; n++) {
        const FakeRecording &rec = dev.recordings[n];
        CMS50F37Loader reader;
        QVERIFY(reader.Open(saved.at(n).at(1).toString()));
        QCOMPARE(reader.startTime(), rec.start);
        const QVector<OxiRecord> &got = *reader.oxisessions.value(reader.startTime());
        QCOMPARE(got.size(), rec.spo2.size());
        for (int i = 0; i < got.size(); i++) {
            const int spo2 = rec.spo2[i] == 255 ? 0 : rec.spo2[i];
            const int pulse = rec.pulse[i] == 255 ? 0 : rec.pulse[i];
            if (int(got[i].spo2) != spo2 || int(got[i].pulse) != pulse) {
                QFAIL(qPrintable(QStringLiteral("recording %1 sample %2: got %3/%4, expected %5/%6")
                                     .arg(n).arg(i).arg(got[i].spo2).arg(got[i].pulse).arg(spo2).arg(pulse)));
            }
        }
        reader.trashRecords();
        QVERIFY(!QFileInfo::exists(saved.at(n).at(1).toString() + QStringLiteral(".part")));
    }
    QVERIFY(!dev.deleted);
    QCOMPARE(dev.badChecksums, 0);
}

void ContecTests::testEncryptedDownload()
{
    QTemporaryDir dir;
    FakeContec dev;
    dev.protocolVersion = 14;
    dev.formats = 1;   // format 1 also hides each packet's first value on this firmware
    dev.recordings.append(makeRecording(0, 1, QDateTime(QDate(2026, 11, 29), QTime(22, 41, 7)), 500, true));
    auto dl = makeDownloader(dev);
    QSignalSpy info(dl.get(), &DownloaderBase::infoReceived);
    QSignalSpy failed(dl.get(), &DownloaderBase::failed);
    dl->requestInfo();
    QVERIFY(info.wait(3000));
    QCOMPARE(failed.count(), 0);
    const QStringList files = info.first().first().value<DeviceInfo>().files;
    QCOMPARE(files.size(), 1);

    // The key exchange went out as the app sends it (18 bytes, then 4); everything after is wrapped.
    QCOMPARE(dev.rawWrites.at(0), QByteArray::fromHex("8101"));
    QCOMPARE(dev.rawWrites.at(1), QByteArray::fromHex("8202"));
    QCOMPARE(dev.rawWrites.at(2).size(), 18);
    QCOMPARE(quint8(dev.rawWrites.at(2)[0]), quint8(0xF3));
    QCOMPARE(dev.rawWrites.at(3).size(), 4);
    for (int i = 4; i < dev.rawWrites.size(); i++) {
        QCOMPARE(quint8(dev.rawWrites.at(i)[0]), quint8(0xF4));
    }
    QVERIFY(dev.clockSet);

    QSignalSpy saved(dl.get(), &DownloaderBase::fileSaved);
    QSignalSpy finished(dl.get(), &DownloaderBase::downloadFinished);
    dl->download(files, dir.path(), false);
    QVERIFY(finished.wait(5000));
    QCOMPARE(saved.count(), 1);
    CMS50F37Loader reader;
    QVERIFY(reader.Open(saved.first().at(1).toString()));
    const QVector<OxiRecord> &got = *reader.oxisessions.value(reader.startTime());
    QCOMPARE(got.size(), 500);
    for (int i = 0; i < got.size(); i++) {
        QCOMPARE(int(got[i].spo2), dev.recordings[0].spo2[i] == 255 ? 0 : dev.recordings[0].spo2[i]);
        QCOMPARE(int(got[i].pulse), dev.recordings[0].pulse[i] == 255 ? 0 : dev.recordings[0].pulse[i]);
    }
    reader.trashRecords();
}

void ContecTests::testResendsBadPacket()
{
    QTemporaryDir dir;
    FakeContec dev;
    dev.formats = 2;
    addTwoRecordings(dev);
    dev.corruptOnce.insert(1 * 1000 + 5);    // SpO2, packet 5
    dev.corruptOnce.insert(2 * 1000 + 0);    // pulse, the first packet
    auto dl = makeDownloader(dev);
    QSignalSpy info(dl.get(), &DownloaderBase::infoReceived);
    dl->requestInfo();
    QVERIFY(info.wait(3000));
    const QStringList files = info.first().first().value<DeviceInfo>().files;

    QSignalSpy saved(dl.get(), &DownloaderBase::fileSaved);
    QSignalSpy finished(dl.get(), &DownloaderBase::downloadFinished);
    QSignalSpy fileFailed(dl.get(), &DownloaderBase::fileFailed);
    dl->download(files.mid(0, 1), dir.path(), false);
    QVERIFY(finished.wait(5000));
    QCOMPARE(fileFailed.count(), 0);
    QCOMPARE(saved.count(), 1);

    // A stop, then the request again from the packet that was bad.
    QVERIFY(dev.commands.contains(cmdStopData(1, 0, 1)));
    QVERIFY(dev.commands.contains(cmdData(3, 1, 0, 1, 5)));
    QVERIFY(dev.commands.contains(cmdStopData(2, 0, 1)));

    CMS50F37Loader reader;
    QVERIFY(reader.Open(saved.first().at(1).toString()));
    const QVector<OxiRecord> &got = *reader.oxisessions.value(reader.startTime());
    QCOMPARE(got.size(), 1000);
    for (int i = 0; i < got.size(); i++) {
        QCOMPARE(int(got[i].spo2), dev.recordings[0].spo2[i]);
        QCOMPARE(int(got[i].pulse), dev.recordings[0].pulse[i]);
    }
    reader.trashRecords();
}

void ContecTests::testAnyOrder()
{
    // The oximeter only gives the data of the recording it is at: OSCAR steps it there,
    // forwards or from the start again, whatever order the recordings are asked for in.
    QTemporaryDir dir;
    FakeContec dev;
    dev.recordings.append(makeRecording(0, 1, QDateTime(QDate(2026, 11, 27), QTime(22, 0, 1)), 100, false));
    dev.recordings.append(makeRecording(0, 2, QDateTime(QDate(2026, 11, 28), QTime(22, 0, 2)), 150, false));
    dev.recordings.append(makeRecording(0, 3, QDateTime(QDate(2026, 11, 29), QTime(22, 0, 3)), 200, false));
    dev.recordings[1].spo2.fill(91);
    dev.recordings[2].spo2.fill(93);
    auto dl = makeDownloader(dev);
    QSignalSpy info(dl.get(), &DownloaderBase::infoReceived);
    dl->requestInfo();
    QVERIFY(info.wait(3000));
    const QStringList files = info.first().first().value<DeviceInfo>().files;
    QCOMPARE(files.size(), 3);

    QSignalSpy saved(dl.get(), &DownloaderBase::fileSaved);
    QSignalSpy fileFailed(dl.get(), &DownloaderBase::fileFailed);
    QSignalSpy finished(dl.get(), &DownloaderBase::downloadFinished);
    dl->download({ files[1], files[2], files[0], files[2] }, dir.path(), true);
    QVERIFY(finished.wait(5000));
    QCOMPARE(fileFailed.count(), 0);
    QCOMPARE(saved.count(), 4);
    const int expected[] = { 1, 2, 0, 2 };
    for (int n = 0; n < 4; n++) {
        const FakeRecording &rec = dev.recordings[expected[n]];
        CMS50F37Loader reader;
        QVERIFY(reader.Open(saved.at(n).at(1).toString()));
        QCOMPARE(reader.startTime(), rec.start);
        const QVector<OxiRecord> &got = *reader.oxisessions.value(reader.startTime());
        QCOMPARE(got.size(), rec.spo2.size());
        QCOMPARE(int(got[50].spo2), rec.spo2[50]);
        QCOMPARE(int(got[50].pulse), rec.pulse[50]);
        reader.trashRecords();
    }
}

void ContecTests::testCableSequence()
{
    // Over the USB cable, as Contec's PC software: none of the phone app's extra steps, on
    // an oximeter that doesn't know them, and whose version reply is the short one.
    QTemporaryDir dir;
    FakeContec dev;
    dev.pcOnly = true;
    dev.shortVersion = true;
    dev.protocolVersion = 11;
    dev.formats = 4;
    addTwoRecordings(dev);
    auto dl = makeDownloader(dev);
    dl->setCableSequence(true);
    QSignalSpy info(dl.get(), &DownloaderBase::infoReceived);
    QSignalSpy failed(dl.get(), &DownloaderBase::failed);
    dl->requestInfo();
    QVERIFY(info.wait(3000));
    QCOMPARE(failed.count(), 0);
    const DeviceInfo d = info.first().first().value<DeviceInfo>();
    QCOMPARE(d.softwareVersion, QStringLiteral("2.0.0"));
    QCOMPARE(d.files.size(), 2);
    for (const QByteArray &c : dev.commands) {
        const int t = quint8(c[0]);
        QVERIFY2(t != 0x8F && t != 0x90 && t != 0x8E, "a phone-app step was sent over the cable");
    }

    QSignalSpy saved(dl.get(), &DownloaderBase::fileSaved);
    QSignalSpy finished(dl.get(), &DownloaderBase::downloadFinished);
    dl->download(d.files, dir.path(), false);
    QVERIFY(finished.wait(5000));
    QCOMPARE(saved.count(), 2);
    // Run-coded, as the PC software asks for it.
    bool asked = false;
    for (const QByteArray &c : dev.commands) {
        if (quint8(c[0]) == 0x9D) {
            QCOMPARE(int(c[1]), 4);
            asked = true;
        }
    }
    QVERIFY(asked);
    QVERIFY(!dev.deleted);
}

void ContecTests::testUnknownStepsPassedOver()
{
    // The phone app's steps, over Bluetooth, to an oximeter that answers F0 to them.
    FakeContec dev;
    dev.pcOnly = true;
    addTwoRecordings(dev);
    auto dl = makeDownloader(dev);
    QSignalSpy info(dl.get(), &DownloaderBase::infoReceived);
    QSignalSpy failed(dl.get(), &DownloaderBase::failed);
    dl->requestInfo();
    QVERIFY(info.wait(3000));
    QCOMPARE(failed.count(), 0);
    QCOMPARE(info.first().first().value<DeviceInfo>().files.size(), 2);
}

void ContecTests::testManualRecording()
{
    QTemporaryDir dir;
    FakeContec dev;
    dev.pcOnly = true;
    dev.shortVersion = true;
    dev.manualMode = true;
    // Readings, with spans of "no reading" as the oximeter stores them when the finger is out.
    FakeRecording rec = makeRecording(0, 0, QDateTime(QDate(2026, 7, 5), QTime(16, 59, 23)), 700, false);
    for (int i = 0; i < 27; i++) {
        rec.spo2[i] = 127;
        rec.pulse[i] = 255;
    }
    for (int i = 301; i <= 303; i++) {   // the second of a pair, then a whole pair
        rec.spo2[i] = 127;
        rec.pulse[i] = 255;
    }
    for (int i = 405; i < 432; i++) {    // one whole packet with a pulse over 127
        rec.pulse[i] = 131 + (i % 3);
    }
    dev.recordings.append(rec);
    dev.corruptOnce.insert(2 * 1000 + 3);
    auto dl = makeDownloader(dev);
    dl->setCableSequence(true);
    QSignalSpy info(dl.get(), &DownloaderBase::infoReceived);
    dl->requestInfo();
    QVERIFY(info.wait(3000));
    const QStringList files = info.first().first().value<DeviceInfo>().files;
    QCOMPARE(files, QStringList(QStringLiteral("CONTEC_20260705165923_manual.spo2")));

    QSignalSpy saved(dl.get(), &DownloaderBase::fileSaved);
    QSignalSpy fileFailed(dl.get(), &DownloaderBase::fileFailed);
    QSignalSpy finished(dl.get(), &DownloaderBase::downloadFinished);
    dl->download(files, dir.path(), false);
    QVERIFY(finished.wait(5000));
    QCOMPARE(fileFailed.count(), 0);
    QCOMPARE(saved.count(), 1);
    QVERIFY(dev.commands.contains(cmdManualData(1, 0)));
    QVERIFY(dev.commands.contains(cmdManualData(2, 0)));
    QVERIFY(dev.commands.contains(cmdManualData(2, 3)));   // again from the bad packet
    QVERIFY(!dev.deleted);

    CMS50F37Loader reader;
    QVERIFY(reader.Open(saved.first().at(1).toString()));
    QCOMPARE(reader.startTime(), rec.start);
    const QVector<OxiRecord> &got = *reader.oxisessions.value(reader.startTime());
    QCOMPARE(got.size(), 700);
    for (int i = 0; i < got.size(); i++) {
        const int spo2 = rec.spo2[i] == 127 ? 0 : rec.spo2[i];
        const int pulse = rec.pulse[i] == 255 ? 0 : rec.pulse[i];
        if (int(got[i].spo2) != spo2 || int(got[i].pulse) != pulse) {
            QFAIL(qPrintable(QStringLiteral("sample %1: got %2/%3, expected %4/%5")
                                 .arg(i).arg(got[i].spo2).arg(got[i].pulse).arg(spo2).arg(pulse)));
        }
    }
    reader.trashRecords();
}

void ContecTests::testRealPackets()
{
    // Packets captured from a Contec CMS50E over its USB cable, with the values Contec's own
    // software saved for them (from the test data of pulseoxdl, https://codeberg.org/klimd/pulseoxdl,
    // GPL-3.0-or-later, (c) Donatas Klimasauskas).
    // "Auto" recording, SpO2, the first two packets:
    const QByteArray a0 = QByteArray::fromHex("ed0401000003000076723333333333333333333333333222110011111159");
    const QByteArray a1 = QByteArray::fromHex("ed0401010000000011111111111111112222222222222222222222222235");
    QCOMPARE(a0.size(), 30);
    QCOMPARE(a1.size(), 30);
    QVERIFY(checksumOk(a0));
    QVERIFY(checksumOk(a1));
    QCOMPARE(frameLength(a0), 30);
    QCOMPARE(dataFormat(a0), 4);
    QCOMPARE(dataKind(a0), 1);
    QCOMPARE(dataIndex(a1), 1);
    RunDecoder d;
    QVector<int> v;
    d.decode(a0, v);
    // 76 72 sets the level 98; each byte after it says how far below it two readings are.
    QVector<int> first(25, 95);
    first << 96 << 96 << 96 << 97 << 97 << 98 << 98 << 97 << 97 << 97 << 97 << 97 << 97;
    QCOMPARE(v, first);
    d.decode(a1, v);
    QCOMPARE(v.size(), 38 + 42);
    QCOMPARE(v[38], 97);
    QCOMPARE(v[53], 97);
    QCOMPARE(v[54], 96);
    QCOMPARE(v[79], 96);

    // "Manual" recording, SpO2: the first packet is all "no reading", the second starts at 97.
    const QByteArray m0 = QByteArray::fromHex("d300007f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f43");
    const QByteArray m1 = QByteArray::fromHex("d30100000061000000000000000009000000003e");
    QVERIFY(checksumOk(m0));
    QVERIFY(checksumOk(m1));
    QCOMPARE(frameLength(m0), 20);
    QCOMPARE(manualKind(m0), 1);
    QCOMPARE(manualIndex(m1), 1);
    QCOMPARE(decodeManual(m0), QVector<int>(27, 127));
    QVector<int> second(27, 97);
    for (int i = 18; i < 27; i++) {
        second[i] = 96;   // "09": one down, at the second reading of that byte
    }
    QCOMPARE(decodeManual(m1), second);
    // Pulse, the second packet: 88, one down ("09"), three and two down ("3a", flagged), ...
    const QByteArray p1 = QByteArray::fromHex("d201001000580000093a00000000000000000a08");
    QCOMPARE(p1.size(), 20);
    QVERIFY(checksumOk(p1));
    QCOMPARE(manualKind(p1), 2);
    QVector<int> pulse(27, 82);
    for (int i = 0; i < 6; i++) {
        pulse[i] = 88;
    }
    pulse[6] = 87;
    pulse[7] = 84;
    pulse[26] = 80;
    QCOMPARE(decodeManual(p1), pulse);
}

//! Plays back recordings captured from a real oximeter, in 64-byte USB reports.
class ReplayContec : public Link
{
  public:
    bool manual = false;
    QString folder;   // with spo2 and pr, the reports the oximeter sent for each

    void send(const QByteArray &data) override
    {
        const int type = quint8(data[0]);
        const int sub = data.size() > 1 ? quint8(data[1]) : 0;
        switch (type) {
        case 0x81: report(QByteArray::fromHex("f13530442d7f7f202005")); break;   // a tester's CMS50D-B
        case 0x82: report(QByteArray::fromHex("f20000020200 0b01").replace(" ", "")); break;
        case 0x83: report(QByteArray::fromHex("f30073")); break;
        case 0x9F: report(QByteArray::fromHex(manual ? "ef0001000000 0070" : "ef00014000000030").replace(" ", "")); break;
        case 0x9C: report(QByteArray::fromHex("ec400101150 50f0c062a395100007573657200005 1").replace(" ", "")); break;
        case 0xA0: report(QByteArray::fromHex("d000190705103b170000021000 69").replace(" ", "")); break;
        case 0x9D: if (sub == 4) { play(quint8(data[2]) == 1 ? "spo2" : "pr"); } break;
        case 0xA3: play("spo2"); break;
        case 0xA2: play("pr"); break;
        default: report(QByteArray::fromHex("f070")); break;
        }
    }

  private:
    void report(const QByteArray &bytes)
    {
        const QByteArray r = bytes.leftJustified(64, '\0');
        QTimer::singleShot(0, this, [this, r]() { emit dataReceived(r); });
    }
    void play(const char *name)
    {
        QFile f(folder + QLatin1Char('/') + QLatin1String(name));
        if (!f.open(QIODevice::ReadOnly)) {
            return;
        }
        const QByteArray all = f.readAll();
        QTimer::singleShot(0, this, [this, all]() {
            for (int i = 0; i < all.size(); i += 64) {
                emit dataReceived(all.mid(i, 64));
            }
        });
    }
};

void ContecTests::testCapturedRecordings()
{
    // The whole of pulseoxdl's captured recordings (see testRealPackets), if they are at hand:
    // OSCAR_CONTEC_CAPTURE is its data/test folder. Compared with what Contec's software saved.
    const QString root = qEnvironmentVariable("OSCAR_CONTEC_CAPTURE");
    if (root.isEmpty()) {
        QSKIP("OSCAR_CONTEC_CAPTURE is not set");
    }
    for (const QString &mode : { QStringLiteral("auto"), QStringLiteral("manual") }) {
        QTemporaryDir dir;
        ReplayContec dev;
        dev.manual = (mode == QLatin1String("manual"));
        dev.folder = root + QStringLiteral("/transmission/") + mode;
        ContecDownloader dl(&dev);
        dl.setCableSequence(true);
        dl.setReplyTimeout(2000);
        QSignalSpy info(&dl, &DownloaderBase::infoReceived);
        dl.requestInfo();
        QVERIFY(info.wait(5000));
        QCOMPARE(info.first().first().value<DeviceInfo>().serialNumber, QStringLiteral("50D-"));
        const QStringList files = info.first().first().value<DeviceInfo>().files;
        QCOMPARE(files.size(), 1);
        QSignalSpy saved(&dl, &DownloaderBase::fileSaved);
        QSignalSpy finished(&dl, &DownloaderBase::downloadFinished);
        dl.download(files, dir.path(), false);
        QVERIFY(finished.wait(20000));
        QCOMPARE(saved.count(), 1);

        QFile csv(root + QStringLiteral("/manufacturer/") + mode + QStringLiteral("/csv"));
        QVERIFY(csv.open(QIODevice::ReadOnly));
        csv.readLine();
        CMS50F37Loader reader;
        QVERIFY(reader.Open(saved.first().at(1).toString()));
        const QVector<OxiRecord> &got = *reader.oxisessions.value(reader.startTime());
        int n = 0;
        while (!csv.atEnd()) {
            const QList<QByteArray> cols = csv.readLine().trimmed().split(',');
            if (cols.size() < 4) {
                continue;
            }
            QVERIFY(n < got.size());
            int spo2 = cols[2].trimmed().toInt();
            int pulse = cols[3].trimmed().toInt();
            spo2 = spo2 > 100 ? 0 : spo2;      // 127: no reading
            pulse = pulse == 255 ? 0 : pulse;
            if (int(got[n].spo2) != spo2 || int(got[n].pulse) != pulse) {
                QFAIL(qPrintable(QStringLiteral("%1 sample %2: got %3/%4, expected %5/%6")
                                     .arg(mode).arg(n).arg(got[n].spo2).arg(got[n].pulse).arg(spo2).arg(pulse)));
            }
            n++;
        }
        QCOMPARE(n, got.size());
        qDebug().noquote() << mode << "recording:" << n << "samples match, start" << reader.startTime().toString(Qt::ISODate);
        reader.trashRecords();
    }
}

void ContecTests::testSkipsExisting()
{
    QTemporaryDir dir;
    FakeContec dev;
    addTwoRecordings(dev);
    auto dl = makeDownloader(dev);
    QSignalSpy info(dl.get(), &DownloaderBase::infoReceived);
    dl->requestInfo();
    QVERIFY(info.wait(3000));
    const QStringList files = info.first().first().value<DeviceInfo>().files;
    QFile existing(QDir(dir.path()).filePath(files.first()));
    QVERIFY(existing.open(QIODevice::WriteOnly));
    existing.write("kept");
    existing.close();

    QSignalSpy saved(dl.get(), &DownloaderBase::fileSaved);
    QSignalSpy skipped(dl.get(), &DownloaderBase::fileSkipped);
    QSignalSpy fileFailed(dl.get(), &DownloaderBase::fileFailed);
    QSignalSpy finished(dl.get(), &DownloaderBase::downloadFinished);
    dl->download(files + QStringList(QStringLiteral("CONTEC_nothere.spo2")), dir.path(), false);
    QVERIFY(finished.wait(5000));
    QCOMPARE(skipped.count(), 1);
    QCOMPARE(saved.count(), 1);
    QCOMPARE(fileFailed.count(), 1);
    QVERIFY(existing.open(QIODevice::ReadOnly));
    QCOMPARE(existing.readAll(), QByteArray("kept"));
}

void ContecTests::testNeverDeletes()
{
    QTemporaryDir dir;
    FakeContec dev;
    dev.formats = 7;
    addTwoRecordings(dev);
    auto dl = makeDownloader(dev);
    QSignalSpy info(dl.get(), &DownloaderBase::infoReceived);
    dl->requestInfo();
    QVERIFY(info.wait(3000));
    QSignalSpy finished(dl.get(), &DownloaderBase::downloadFinished);
    dl->download(info.first().first().value<DeviceInfo>().files, dir.path(), false);
    QVERIFY(finished.wait(5000));
    QVERIFY(!dev.deleted);
    for (const QByteArray &c : dev.commands) {
        QVERIFY2(!(quint8(c[0]) == 0x9D && quint8(c[1]) == 0x7F), "a delete command was sent");
    }
}

void ContecTests::testClockOnlyIfAsked()
{
    FakeContec dev;
    addTwoRecordings(dev);
    auto dl = makeDownloader(dev);
    dl->setClockDuringInfo(false);
    QSignalSpy info(dl.get(), &DownloaderBase::infoReceived);
    dl->requestInfo();
    QVERIFY(info.wait(3000));
    QCOMPARE(info.first().first().value<DeviceInfo>().files.size(), 2);
    QVERIFY(!dev.clockSet);

    QSignalSpy timeSet(dl.get(), &DownloaderBase::timeSet);
    dl->setTime(QDateTime::currentDateTime());
    QVERIFY(timeSet.wait(1000));
    QVERIFY(timeSet.first().first().toString().isEmpty());
    QVERIFY(dev.clockSet);
}

void ContecTests::testKeepAlive()
{
    // While the list is on screen nothing is asked, so the oximeter is told OSCAR is still there.
    FakeContec dev;
    addTwoRecordings(dev);
    auto dl = makeDownloader(dev);
    dl->setKeepAlive(40);
    QSignalSpy info(dl.get(), &DownloaderBase::infoReceived);
    dl->requestInfo();
    QVERIFY(info.wait(3000));
    QVERIFY(!dev.commands.contains(cmdKeepAlive()));
    QTest::qWait(150);
    QVERIFY(dev.commands.count(cmdKeepAlive()) >= 2);
    QCOMPARE(dev.badChecksums, 0);
}

void ContecTests::testSilentDevice()
{
    FakeContec dev;
    dev.silent = true;
    auto dl = makeDownloader(dev);
    dl->setReplyTimeout(50);
    QSignalSpy info(dl.get(), &DownloaderBase::infoReceived);
    QSignalSpy failed(dl.get(), &DownloaderBase::failed);
    dl->requestInfo();
    QVERIFY(failed.wait(3000));
    QCOMPARE(info.count(), 0);
    QVERIFY(!dl->isBusy());
    // Asked three times in all.
    QCOMPARE(dev.commands.size(), 3);
}
