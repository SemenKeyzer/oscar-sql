/* Contec oximeter protocol over Bluetooth LE (CMS50 family, EMAY's Contec-made models)
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include "contec.h"
#include "emay.h"
#include "viatomble_link.h"
#include "SleepLib/crypto.h"

namespace ViatomBle {

namespace Contec {

static inline quint8 u8(const QByteArray &b, int i)
{
    return quint8(b[i]);
}

QByteArray withChecksum(QByteArray bytes)
{
    int sum = 0;
    for (char c : bytes) {
        sum += quint8(c);
    }
    bytes.append(char(sum & 0x7F));
    return bytes;
}

bool checksumOk(const QByteArray &frame)
{
    if (frame.size() < 2) {
        return false;
    }
    int sum = 0;
    for (int i = 0; i < frame.size() - 1; i++) {
        sum += u8(frame, i);
    }
    return (sum & 0x7F) == u8(frame, frame.size() - 1);
}

static QByteArray command(std::initializer_list<int> bytes)
{
    QByteArray b;
    for (int v : bytes) {
        b.append(char(v));
    }
    return withChecksum(b);
}

QByteArray cmdDeviceId() { return command({ 0x81 }); }
QByteArray cmdVersion() { return command({ 0x82 }); }
QByteArray cmdAfterTime() { return command({ 0x8F, 0x04, 0x00 }); }
QByteArray cmdCapabilities() { return command({ 0x9F }); }
QByteArray cmdRecordingCount() { return command({ 0x90, 0x06 }); }
QByteArray cmdStorageFormats() { return command({ 0x8E, 0x06 }); }
QByteArray cmdNextRecording() { return command({ 0x9C, 0x01 }); }
QByteArray cmdKeepAlive() { return QByteArray::fromHex("9a1a"); }

QByteArray cmdSetTime(const QDateTime &t)
{
    const int ms = t.time().msec();
    return command({ 0x83, (t.date().year() - 2000) & 0x7F, t.date().month(), t.date().day(), t.time().hour(),
                     t.time().minute(), t.time().second(), ms & 0x7F, (ms >> 7) & 0x7F });
}

QByteArray cmdData(int format, int kind, int user, int segment, int index)
{
    if (format == 1) {
        return command({ 0x9D, 1, kind & 0x7F, user & 0x7F, segment & 0x7F, index & 0x7F, (index >> 7) & 0x7F });
    }
    return command({ 0x9D, format & 0x7F, kind & 0x7F, user & 0x7F, segment & 0x7F,
                     index & 0x7F, (index >> 7) & 0x7F, (index >> 14) & 0x7F });
}

QByteArray cmdStopData(int kind, int user, int segment)
{
    return command({ 0x9D, 2, kind & 0x7F, user & 0x7F, segment & 0x7F, 0, 0 });
}

int frameLength(const QByteArray &b)
{
    if (b.isEmpty()) {
        return 0;
    }
    const int have = b.size();
    switch (u8(b, 0)) {
    case 0x83: return 22;
    case 0x84: {
        if (have < 2) {
            return 0;
        }
        const int n = u8(b, 1) & 0x7F;
        return 2 + (n + 3 + 6) / 7 + n + 3 + 1;
    }
    case 0xD0: return 14;
    case 0xD1: return 4;
    case 0xD2:
    case 0xD3:
    case 0xD7: return 20;
    case 0xE0:
        if (have < 2) {
            return 0;
        }
        return (u8(b, 1) & 7) == 6 ? 15 : 7;
    case 0xE1:
    case 0xE2: return 11;
    case 0xE3: return 9;
    case 0xE4: return 17;
    case 0xEB:
        if (have < 2) {
            return 0;
        }
        switch (u8(b, 1)) {
        case 0: return 6;
        case 1:
        case 2: return 8;
        case 0x7F: return 3;
        default: return -1;
        }
    case 0xEC: return 21;
    case 0xED:
        if (have < 2) {
            return 0;
        }
        switch (u8(b, 1)) {
        case 1: return 24;
        case 3:
        case 4: return 30;
        case 0x7F: return 7;
        default: return -1;
        }
    case 0xEF: return 8;
    case 0xF0: return 2;
    case 0xF1: return 10;
    case 0xF2: {
        // Firmware (3 bytes), ..., protocol version; then a length and two strings,
        // each with its length in front, if the first length isn't 0.
        if (have < 9) {
            return 0;
        }
        const int n1 = u8(b, 8) & 0x7F;
        if (n1 == 0) {
            return 9;
        }
        if (have < 11 + n1) {
            return 0;
        }
        return 11 + n1 + (u8(b, 10 + n1) & 0x7F);
    }
    case 0xF3:
    case 0xF4:
    case 0xF5:
    case 0xF6:
    case 0xFA:
    case 0xFB:
    case 0xFF: return 3;
    case 0xFE:
        if (have < 2) {
            return 0;
        }
        switch (u8(b, 1)) {
        case 9: return 11;
        case 7: return 5;
        case 6: return 7;
        default: return -1;
        }
    default: return -1;
    }
}

QList<QByteArray> FrameSplitter::feed(const QByteArray &chunk)
{
    m_buffer.append(chunk);
    QList<QByteArray> frames;
    for (;;) {
        // A frame starts with a byte that has bit 7 set.
        int start = 0;
        while (start < m_buffer.size() && !(u8(m_buffer, start) & 0x80)) {
            start++;
        }
        if (start > 0) {
            m_buffer.remove(0, start);
        }
        if (m_buffer.isEmpty()) {
            break;
        }
        int next = -1;   // where the following frame starts, if it has
        for (int i = 1; i < m_buffer.size(); i++) {
            if (u8(m_buffer, i) & 0x80) {
                next = i;
                break;
            }
        }
        const int len = frameLength(m_buffer);
        int take = 0;
        if (len > 0 && (next < 0 || next >= len)) {
            if (m_buffer.size() < len) {
                break;
            }
            take = len;
        } else if (next > 0) {
            take = next;   // shorter than expected, or of a type OSCAR doesn't know
        } else {
            break;
        }
        frames.append(m_buffer.left(take));
        m_buffer.remove(0, take);
    }
    return frames;
}

bool parseRecording(const QByteArray &f, Recording &rec)
{
    if (f.size() < 14 || u8(f, 0) != 0xEC) {
        return false;
    }
    rec.last = (u8(f, 1) & 0x40) != 0;
    rec.hasPi = (u8(f, 1) & 0x0F) != 0;
    rec.user = u8(f, 2) & 0x7F;
    rec.segment = u8(f, 3) & 0x7F;
    const QDate date(2000 + (u8(f, 4) & 0x7F), u8(f, 5) & 0x0F, u8(f, 6) & 0x1F);
    const QTime time(u8(f, 7) & 0x1F, u8(f, 8) & 0x3F, u8(f, 9) & 0x3F);
    rec.start = (date.isValid() && time.isValid()) ? QDateTime(date, time) : QDateTime();
    rec.samples = (u8(f, 10) & 0x7F) | ((u8(f, 11) & 0x7F) << 7) | ((u8(f, 12) & 0x7F) << 14)
                | ((u8(f, 13) & 0x7F) << 21);
    return true;
}

QString recordingName(const Recording &rec)
{
    const QString stamp = rec.start.isValid() ? rec.start.toString(QStringLiteral("yyyyMMddHHmmss"))
                                              : QStringLiteral("unknown");
    if (rec.manual) {
        return QStringLiteral("CONTEC_%1_manual.spo2").arg(stamp);
    }
    return QStringLiteral("CONTEC_%1_%2_%3.spo2").arg(stamp).arg(rec.user).arg(rec.segment);
}

QByteArray cmdManualHeader() { return command({ 0xA0, 0x00 }); }

QByteArray cmdManualData(int kind, int index)
{
    return command({ kind == 1 ? 0xA3 : 0xA2, 0, index & 0x7F, (index >> 7) & 0x7F });
}

bool parseManualHeader(const QByteArray &f, Recording &rec)
{
    if (f.size() < 13 || u8(f, 0) != 0xD0) {
        return false;
    }
    rec = Recording();
    rec.manual = true;
    rec.last = true;
    const QDate date(2000 + (u8(f, 2) & 0x7F), u8(f, 3) & 0x0F, u8(f, 4) & 0x1F);
    const QTime time(u8(f, 5) & 0x1F, u8(f, 6) & 0x3F, u8(f, 7) & 0x3F);
    rec.start = (date.isValid() && time.isValid()) ? QDateTime(date, time) : QDateTime();
    rec.samples = (u8(f, 10) & 0x7F) | ((u8(f, 11) & 0x7F) << 7) | ((u8(f, 12) & 0x7F) << 14);
    return true;
}

int manualKind(const QByteArray &f)
{
    return f.isEmpty() ? 0 : u8(f, 0) == 0xD3 ? 1 : u8(f, 0) == 0xD2 ? 2 : 0;
}

int manualIndex(const QByteArray &f)
{
    return f.size() > 2 ? ((u8(f, 1) & 0x7F) | ((u8(f, 2) & 0x7F) << 7)) : -1;
}

QVector<int> decodeManual(const QByteArray &f)
{
    // Checked against recordings captured from a CMS50E (the pulseoxdl project's test data).
    QVector<int> out;
    const int kind = manualKind(f);
    if (f.size() < 20 || kind == 0) {
        return out;
    }
    const int none = (kind == 1) ? 127 : 255;
    const int flags = (u8(f, 3) & 0x7F) | ((u8(f, 4) & 0x7F) << 7);
    int value = 0;
    for (int k = 0; k < 14; k++) {
        const int v = u8(f, 5 + k);
        const bool flag = flags & (1 << k);
        if (k == 0) {
            // The first sample as it is; its flag is bit 7.
            value = v;
            if (flag && v == 0x7F) {
                out.append(none);
            } else {
                value = v + (flag ? 128 : 0);
                out.append(value);
            }
            continue;
        }
        if (flag && v == 0x7F) {
            out.append(none);
            out.append(none);
            continue;
        }
        // Two steps: the high one of 3 bits with its sign in the flag, the low one of
        // 3 bits with its sign in bit 3; a low nibble of F is "no reading".
        const int high = v >> 4;
        value = flag ? value - high : value + high;
        out.append(value);
        const int low = v & 0x0F;
        if (low == 0x0F) {
            out.append(none);
            continue;
        }
        value = (low & 8) ? value - (low & 7) : value + low;
        out.append(value);
    }
    return out;
}

int dataFormat(const QByteArray &f)
{
    return f.size() > 1 ? u8(f, 1) : 0;
}

int dataKind(const QByteArray &f)
{
    return f.size() > 2 ? u8(f, 2) : 0;
}

int dataIndex(const QByteArray &f)
{
    const int at = dataFormat(f) == 1 ? 5 : 3;
    return f.size() > at + 1 ? ((u8(f, at) & 0x7F) | ((u8(f, at + 1) & 0x7F) << 7)) : -1;
}

//! Puts bit 7 back on count bytes from first on; bit i of packing is for the i-th of them.
static void unpackHighBits(QByteArray &b, int first, int count, int packing)
{
    for (int i = 0; i < count && first + i < b.size(); i++) {
        if (packing & (1 << i)) {
            b[first + i] = char(u8(b, first + i) | 0x80);
        }
    }
}

//! One 4-bit step: 7 is "no reading", bit 3 the sign.
static int step(int previous, int nibble)
{
    const int size = nibble & 7;
    if (size == 7) {
        return 255;
    }
    return (nibble & 8) ? previous - size : previous + size;
}

QVector<int> decodeFormat1(const QByteArray &frame, int protocolVersion)
{
    QVector<int> out;
    if (frame.size() < 24) {
        return out;
    }
    QByteArray b = frame;
    unpackHighBits(b, 9, 7, u8(b, 7));
    unpackHighBits(b, 16, 7, u8(b, 8));
    int value = u8(b, 9);
    if (protocolVersion >= ENCRYPTED_FROM_VERSION) {
        value ^= 0x56;
    }
    out.append(value);
    for (int i = 10; i < 23; i++) {
        value = step(value, u8(b, i) >> 4);
        out.append(value);
        value = step(value, u8(b, i) & 0x0F);
        out.append(value);
    }
    return out;
}

QVector<int> decodeFormat3(const QByteArray &frame)
{
    QVector<int> out;
    if (frame.size() < 30) {
        return out;
    }
    QByteArray b = frame;
    unpackHighBits(b, 8, 7, u8(b, 5));
    unpackHighBits(b, 15, 7, u8(b, 6));
    unpackHighBits(b, 22, 7, u8(b, 7));
    for (int i = 8; i < 29; i++) {
        out.append(u8(b, i));
    }
    return out;
}

void RunDecoder::reset()
{
    m_base = 0;
    m_highNibble = 0;
    m_pendingHigh = false;
}

void RunDecoder::decode(const QByteArray &frame, QVector<int> &out)
{
    if (frame.size() < 30) {
        return;
    }
    QByteArray b = frame;
    unpackHighBits(b, 8, 7, u8(b, 5));
    unpackHighBits(b, 15, 7, u8(b, 6));
    unpackHighBits(b, 22, 7, u8(b, 7));
    for (int i = 8; i < 29; i++) {
        const int v = u8(b, i);
        if ((v & 0xF0) == 0xF0) {
            // Fx Fy sets the base value xy; the pair can straddle two packets.
            if (i + 1 < 29) {
                const int w = u8(b, i + 1);
                if ((w & 0xF0) == 0xF0) {
                    m_base = ((v & 0x0F) << 4) | (w & 0x0F);
                    i++;
                } else if (i == 8 && m_pendingHigh) {
                    m_base = (m_highNibble << 4) | (v & 0x0F);
                    m_pendingHigh = false;
                }
            } else {
                m_pendingHigh = true;
                m_highNibble = v & 0x0F;
            }
        } else {
            out.append((m_base - (v >> 4)) & 0xFF);
            if ((v & 0x0F) != 0x0F) {
                out.append((m_base - (v & 0x0F)) & 0xFF);
            }
        }
    }
}

QByteArray keyTimeBytes(const QDateTime &t)
{
    const int ms = t.time().msec();
    const int plain[8] = { (t.date().year() - 2000) & 0x7F, t.date().month(), t.date().day(),
                           t.time().hour() | 0x80, t.time().minute() | 0x80, t.time().second(),
                           ms & 0x7F, (ms >> 7) & 0x7F };
    QByteArray b;
    for (int v : plain) {
        b.append(char(v));
    }
    for (int v : plain) {
        b.append(char(v | 0x80));
    }
    return b;
}

QByteArray cmdKeyExchange(const QByteArray &time16)
{
    QByteArray b(21, '\0');
    b[0] = char(0xF3);
    b[1] = char(16);
    for (int i = 0; i < 16 && i < time16.size(); i++) {
        const int v = u8(time16, i);
        b[5 + i] = char(v & 0x7F);
        if (v & 0x80) {
            const int at = i < 7 ? 2 : i < 14 ? 3 : 4;
            const int bit = i < 7 ? i : i < 14 ? i - 7 : i - 14;
            b[at] = char(u8(b, at) | (1 << bit));
        }
    }
    return withChecksum(b);
}

QByteArray keyReplyBytes(const QByteArray &frame)
{
    if (frame.size() < 21) {
        return QByteArray();
    }
    QByteArray b = frame;
    unpackHighBits(b, 5, 7, u8(b, 2));
    unpackHighBits(b, 12, 7, u8(b, 3));
    unpackHighBits(b, 19, 2, u8(b, 4));
    return b.mid(5, 16);
}

QByteArray encryptArray(const QByteArray &data16, const QByteArray &id)
{
    // From liblib_encryptkeyiv.so (getEncryptArray), read from its disassembly.
    quint8 t[8] = { 0xC3, 0xED, 0xF3, 0x80, 0x80, 0x95, 0xD2, 0x89 };
    for (int i = 0; i < id.size(); i++) {
        int c = u8(id, i);
        if (i % 2 == 0) {
            c = ~(c << 1);
        }
        t[i & 7] ^= quint8(c & 0xFF);
    }
    QByteArray out(16, '\0');
    for (int i = 0; i < 16 && i < data16.size(); i++) {
        const int k = t[(i >> 1) & 7];
        const int b = u8(data16, i);
        if (i % 2 == 0) {
            out[i] = char((((k / (i + 1)) + b) ^ (k ^ (b >> 1))) & 0xFF);
        } else {
            out[i] = char((k ^ (b + (k >> 1))) & 0xFF);
        }
    }
    return out;
}

QByteArray aesCtr(const QByteArray &data, const QByteArray &key, const QByteArray &iv)
{
    QByteArray counter = iv.leftJustified(16, '\0', true);
    QByteArray out = data;
    for (int offset = 0; offset < data.size(); offset += 16) {
        // One AES block: the first 16 bytes of the padded ECB encryption of the counter.
        QByteArray stream;
        if (encrypt_aes128_ecb_pkcs7(key, counter, stream) != CryptoResult::OK || stream.size() < 16) {
            return QByteArray();
        }
        for (int i = 0; i < 16 && offset + i < data.size(); i++) {
            out[offset + i] = char(u8(data, offset + i) ^ u8(stream, i));
        }
        for (int i = 15; i >= 0; i--) {   // the counter counts up, big-endian
            counter[i] = char(u8(counter, i) + 1);
            if (u8(counter, i) != 0) {
                break;
            }
        }
    }
    return out;
}

QByteArray wrapEncrypted(const QByteArray &cipher)
{
    const int n = cipher.size();
    const int packing = (n + 3 + 6) / 7;
    QByteArray b(2 + packing + n + 3, '\0');
    b[0] = char(0xF4);
    b[1] = char(n & 0x7F);
    for (int i = 0; i < n; i++) {
        b[2 + packing + i] = cipher[i];
    }
    b[2 + packing + n] = char(0);
    b[2 + packing + n + 1] = char(1);
    b[2 + packing + n + 2] = char(2);
    for (int i = 0; i < n + 3; i++) {
        const int at = 2 + packing + i;
        if (u8(b, at) & 0x80) {
            b[2 + i / 7] = char(u8(b, 2 + i / 7) | (1 << (i % 7)));
            b[at] = char(u8(b, at) & 0x7F);
        }
    }
    return withChecksum(b);
}

bool unwrapEncrypted(const QByteArray &frame, QByteArray &cipher, QByteArray &counter)
{
    if (frame.size() < 2 || u8(frame, 0) != 0x84) {
        return false;
    }
    const int n = u8(frame, 1) & 0x7F;
    const int packing = (n + 3 + 6) / 7;
    if (frame.size() < 2 + packing + n + 3) {
        return false;
    }
    QByteArray b = frame;
    for (int i = 0; i < n + 3; i++) {
        if (u8(b, 2 + i / 7) & (1 << (i % 7))) {
            b[2 + packing + i] = char(u8(b, 2 + packing + i) | 0x80);
        }
    }
    cipher = b.mid(2 + packing, n);
    counter = b.mid(2 + packing + n, 3);
    return true;
}

} // namespace Contec

// ----------------------------------------------------------------------------------------

using namespace Contec;

//! The first bytes of data as hex, for the log.
static QString hexPreview(const QByteArray &data, int limit = 64)
{
    QString text = QString::fromLatin1(data.left(limit).toHex(' '));
    if (data.size() > limit) {
        text += QStringLiteral(" ...");
    }
    return text;
}

ContecDownloader::ContecDownloader(Link *link, QObject *parent)
    : DownloaderBase(parent), m_link(link)
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &ContecDownloader::onTimeout);
    connect(&m_keepAliveTimer, &QTimer::timeout, this, &ContecDownloader::keepAlive);
    connect(m_link, &Link::dataReceived, this, &ContecDownloader::onDataReceived);
    connect(m_link, &Link::linkLost, this, &ContecDownloader::onLinkLost);
}

ContecDownloader::~ContecDownloader() = default;

void ContecDownloader::sendLast()
{
    QByteArray raw = m_lastCommand;
    if (m_encrypted) {
        raw = wrapEncrypted(aesCtr(m_lastCommand, m_txKey, m_txIv));
        qDebug().noquote() << QStringLiteral("ContecDownloader tx (state %1):").arg(int(m_state))
                           << hexPreview(m_lastCommand) << "| encrypted:" << hexPreview(raw);
    } else {
        qDebug().noquote() << QStringLiteral("ContecDownloader tx (state %1):").arg(int(m_state)) << hexPreview(raw);
    }
    m_link->send(raw);
}

void ContecDownloader::keepAlive()
{
    // Only while idle with a session open: a request in progress keeps the oximeter awake itself.
    if (m_state != Idle || !m_info.valid) {
        return;
    }
    const QByteArray ping = cmdKeepAlive();
    m_link->send(m_encrypted ? wrapEncrypted(aesCtr(ping, m_txKey, m_txIv)) : ping);
}

void ContecDownloader::send(State state, const QByteArray &command)
{
    m_state = state;
    m_lastCommand = command;
    sendLast();
    m_timer.start(m_replyTimeoutMs);
}

void ContecDownloader::requestInfo()
{
    m_keepAliveTimer.stop();
    m_generation++;
    m_info = DeviceInfo();
    m_recordings.clear();
    m_rawSplitter.clear();
    m_plainSplitter.clear();
    m_encrypted = false;
    m_protocolVersion = 0;
    m_formats = 0;
    m_expectedCount = 0;
    m_clockWasSet = false;
    m_clockResult.clear();
    m_attempt = 0;
    send(WaitId, cmdDeviceId());
}

void ContecDownloader::setTime(const QDateTime &localTime)
{
    if (m_clockWasSet) {
        // Done where the app does it, while the info was read.
        const QString result = m_clockResult;
        QTimer::singleShot(0, this, [this, result]() { emit timeSet(result); });
        return;
    }
    m_generation++;
    m_attempt = 0;
    send(WaitSetTime, cmdSetTime(localTime));
}

void ContecDownloader::startKeyExchange()
{
    const QByteArray time16 = keyTimeBytes(QDateTime::currentDateTime());
    QByteArray reversedId = m_deviceId;
    std::reverse(reversedId.begin(), reversedId.end());
    m_rxKey = encryptArray(time16, m_deviceId);
    m_rxIv = encryptArray(time16, reversedId);
    m_state = WaitKey;
    m_lastCommand = cmdKeyExchange(time16);
    qDebug().noquote() << "ContecDownloader tx (key exchange):" << hexPreview(m_lastCommand);
    // As the app: 18 bytes, a pause, then the last 4 (a write holds 20 bytes at most).
    m_link->send(m_lastCommand.left(18));
    const int generation = m_generation;
    const QByteArray rest = m_lastCommand.mid(18);
    QTimer::singleShot(m_keySplitMs, this, [this, generation, rest]() {
        if (generation == m_generation && m_state == WaitKey) {
            m_link->send(rest);
        }
    });
    m_timer.start(m_replyTimeoutMs + m_keySplitMs);
}

void ContecDownloader::afterKeys()
{
    if (m_clockDuringInfo) {
        send(WaitInfoTime, cmdSetTime(QDateTime::currentDateTime()));
    } else if (m_cableSequence) {
        send(WaitCapabilities, cmdCapabilities());
    } else {
        send(WaitAfterTime, cmdAfterTime());
    }
}

void ContecDownloader::requestHeaders()
{
    if (!(m_formats & 7)) {
        // Not asked, or not answered: the run-coded format, which Contec's PC software uses.
        m_formats = 4;
    }
    send(WaitHeader, cmdNextRecording());
}

void ContecDownloader::finishInfo()
{
    m_state = Idle;
    m_timer.stop();
    m_info.valid = true;
    if (m_keepAliveMs > 0) {
        m_keepAliveTimer.start(m_keepAliveMs);
    }
    qDebug().noquote() << "ContecDownloader: ID" << m_info.serialNumber << "firmware" << m_info.softwareVersion
                       << "protocol version" << m_protocolVersion << "-" << m_info.files.size() << "recording(s)";
    emit infoReceived(m_info);
}

void ContecDownloader::failInfo(const QString &reason)
{
    m_state = Idle;
    m_timer.stop();
    emit failed(reason);
}

void ContecDownloader::onDataReceived(const QByteArray &chunk)
{
    qDebug().noquote() << QStringLiteral("ContecDownloader raw rx (state %1, %2 bytes):").arg(int(m_state)).arg(chunk.size())
                       << hexPreview(chunk);
    const QList<QByteArray> frames = m_rawSplitter.feed(chunk);
    for (const QByteArray &frame : frames) {
        if (quint8(frame[0]) != 0x84) {
            handle(frame);
            continue;
        }
        QByteArray cipher, counter;
        if (m_rxKey.isEmpty() || !unwrapEncrypted(frame, cipher, counter)) {
            qDebug().noquote() << "ContecDownloader: an encrypted reply that can't be read:" << hexPreview(frame);
            continue;
        }
        QByteArray iv = m_rxIv;
        iv[13] = counter[2];
        iv[14] = counter[1];
        iv[15] = counter[0];
        const QByteArray plain = aesCtr(cipher, m_rxKey, iv);
        qDebug().noquote() << "ContecDownloader rx decrypted:" << hexPreview(plain);
        const QList<QByteArray> inner = m_plainSplitter.feed(plain);
        for (const QByteArray &f : inner) {
            handle(f);
        }
    }
    if (m_state == WaitVersion) {
        // Older firmware sends the version without the strings after it: 8 bytes with a
        // checksum. Nothing says which it is, so wait a moment for more, not the full time.
        const QByteArray pending = m_rawSplitter.pending();
        if (pending.size() == 8 && quint8(pending[0]) == 0xF2 && checksumOk(pending)) {
            m_timer.start(qMin(300, m_replyTimeoutMs));
        }
    }
}

void ContecDownloader::handleVersion(const QByteArray &f)
{
    m_info.softwareVersion = QStringLiteral("%1.%2.%3").arg(quint8(f[3]) & 0x7F).arg(quint8(f[2]) & 0x7F)
                                                       .arg(quint8(f[1]) & 0x7F);
    m_protocolVersion = quint8(f[6]) & 0x7F;
    m_info.model = QStringLiteral("Contec");
    if (f.size() > 9) {
        const int n1 = quint8(f[8]) & 0x7F;
        const QString name = QString::fromLatin1(f.mid(9, n1)).trimmed();
        if (!name.isEmpty()) {
            m_info.model = name;
        }
        if (f.size() > 11 + n1) {
            m_info.hardwareVersion = QString::fromLatin1(f.mid(11 + n1, quint8(f[10 + n1]) & 0x7F)).trimmed();
        }
    }
    qDebug().noquote() << "ContecDownloader: firmware" << m_info.softwareVersion << "protocol version"
                       << m_protocolVersion << "model" << m_info.model;
    if (m_protocolVersion >= ENCRYPTED_FROM_VERSION) {
        startKeyExchange();
    } else {
        afterKeys();
    }
}

void ContecDownloader::handle(const QByteArray &f)
{
    const quint8 type = quint8(f[0]);
    if (m_state == Resync) {
        return;   // what was still on its way when the stream was stopped
    }
    if (m_state == Idle) {
        return;   // e.g. the answer to a keep-alive
    }
    if (type == 0xF0) {
        // The device's "can't do that".
        qWarning().noquote() << "ContecDownloader: the oximeter answered F0 in state" << m_state << hexPreview(f);
        const State state = m_state;
        m_timer.stop();
        if (!m_current.isEmpty()) {
            failFile(tr("the oximeter refused"));
        } else if (state == WaitAfterTime) {
            // Steps only the phone app sends: an oximeter that doesn't know one is asked the next.
            m_attempt = 0;
            send(WaitCapabilities, cmdCapabilities());
        } else if (state == WaitCount) {
            m_attempt = 0;
            send(WaitFormats, cmdStorageFormats());
        } else if (state == WaitFormats) {
            m_attempt = 0;
            requestHeaders();
        } else if (state == WaitManualHeader) {
            finishInfo();
        } else if (state == WaitSetTime) {
            m_state = Idle;
            emit timeSet(tr("the oximeter refused"));
        } else {
            failInfo(tr("The oximeter refused the request (step %1).").arg(int(state)));
        }
        return;
    }

    bool taken = true;
    switch (m_state) {
    case WaitId:
        if (type == 0xF1 && f.size() >= 9) {
            m_deviceId = f.mid(1, 8);
            // Printable characters only: a CMS50D-B sends "50D-", two 7F bytes and spaces.
            QByteArray printable;
            for (char c : m_deviceId) {
                if (c > 0x20 && c < 0x7F) {
                    printable.append(c);
                }
            }
            m_info.serialNumber = QString::fromLatin1(printable);
            m_attempt = 0;
            send(WaitVersion, cmdVersion());
        } else {
            taken = false;
        }
        break;
    case WaitVersion:
        if (type == 0xF2 && f.size() >= 7) {
            m_timer.stop();
            m_attempt = 0;
            handleVersion(f);
        } else {
            taken = false;
        }
        break;
    case WaitKey: {
        const QByteArray device16 = (type == 0x83) ? keyReplyBytes(f) : QByteArray();
        if (device16.isEmpty()) {
            taken = false;
            break;
        }
        QByteArray reversedId = m_deviceId;
        std::reverse(reversedId.begin(), reversedId.end());
        m_txKey = encryptArray(device16, m_deviceId);
        m_txIv = encryptArray(device16, reversedId);
        m_txIv[13] = char(2);
        m_txIv[14] = char(1);
        m_txIv[15] = char(0);
        m_encrypted = true;
        m_attempt = 0;
        qDebug() << "ContecDownloader: keys exchanged; commands are encrypted from here on";
        afterKeys();
        break;
    }
    case WaitInfoTime:
        if (type == 0xF3) {
            m_clockWasSet = true;
            m_attempt = 0;
            if (m_cableSequence) {
                send(WaitCapabilities, cmdCapabilities());
            } else {
                send(WaitAfterTime, cmdAfterTime());
            }
        } else {
            taken = false;
        }
        break;
    case WaitAfterTime:
        if (type == 0xFF) {
            m_attempt = 0;
            send(WaitCapabilities, cmdCapabilities());
        } else {
            taken = false;
        }
        break;
    case WaitCapabilities:
        if (type == 0xEF && f.size() >= 6) {
            const int stored = quint8(f[3]) & 0x7F;
            qDebug().noquote() << QStringLiteral("ContecDownloader: capabilities: stored data 0x%1, piece data 0x%2, flags %3 %4")
                                      .arg(stored, 2, 16, QLatin1Char('0')).arg(quint8(f[5]) & 0x7F, 2, 16, QLatin1Char('0'))
                                      .arg(quint8(f[1])).arg(quint8(f[2]));
            m_attempt = 0;
            if (stored & 0x40) {
                if (m_cableSequence) {
                    requestHeaders();
                } else {
                    send(WaitCount, cmdRecordingCount());
                }
            } else if ((quint8(f[2]) & 0x7F) || (quint8(f[5]) & 0x01)) {
                // Something is stored, but not "Auto" recordings: the "Manual" one.
                send(WaitManualHeader, cmdManualHeader());
            } else {
                qDebug() << "ContecDownloader: the oximeter reports no recordings";
                finishInfo();
            }
        } else {
            taken = false;
        }
        break;
    case WaitCount:
        if (type == 0xE0 && f.size() >= 4 && (quint8(f[1]) & 7) == 6) {
            m_expectedCount = (quint8(f[2]) & 0x7F) | ((quint8(f[3]) & 0x7F) << 7);
            qDebug() << "ContecDownloader:" << m_expectedCount << "recording(s) stored";
            m_attempt = 0;
            if (m_expectedCount == 0) {
                finishInfo();
            } else {
                send(WaitFormats, cmdStorageFormats());
            }
        } else {
            taken = false;
        }
        break;
    case WaitFormats:
        if (type == 0xFE && f.size() >= 3 && quint8(f[1]) == 6) {
            m_formats = quint8(f[2]) & 0x7F;
            qDebug().noquote() << QStringLiteral("ContecDownloader: storage formats 0x%1").arg(m_formats, 2, 16, QLatin1Char('0'));
            m_attempt = 0;
            if (!(m_formats & 7)) {
                failInfo(tr("The oximeter stores its recordings in a form OSCAR doesn't know (%1).").arg(m_formats));
            } else {
                requestHeaders();
            }
        } else {
            taken = false;
        }
        break;
    case WaitHeader: {
        Recording rec;
        if (type != 0xEC || !parseRecording(f, rec)) {
            taken = false;
            break;
        }
        m_attempt = 0;
        qDebug().noquote() << "ContecDownloader: recording: user" << rec.user << "segment" << rec.segment
                           << "start" << rec.start.toString(Qt::ISODate) << "samples" << rec.samples
                           << (rec.hasPi ? "with PI" : "") << (rec.last ? "(last)" : "");
        if (rec.samples == 0) {
            finishInfo();
            break;
        }
        const QString name = recordingName(rec);
        const bool repeat = m_recordings.contains(name);
        if (!repeat) {
            m_recordings.insert(name, rec);
            m_info.files.append(name);
        }
        // A header seen before means the device has gone round; a limit in case it never says "last".
        if (rec.last || repeat || (m_expectedCount > 0 && m_info.files.size() >= m_expectedCount)
                || m_info.files.size() >= 200) {
            finishInfo();
        } else {
            send(WaitHeader, cmdNextRecording());
        }
        break;
    }
    case WaitSetTime:
        if (type == 0xF3) {
            m_state = Idle;
            m_timer.stop();
            emit timeSet(QString());
        } else {
            taken = false;
        }
        break;
    case WaitData:
        if (type == 0xED || manualKind(f) != 0) {
            handleData(f);
        } else {
            taken = false;
        }
        break;
    case WaitManualHeader: {
        Recording rec;
        if (!parseManualHeader(f, rec)) {
            taken = false;
            break;
        }
        m_attempt = 0;
        qDebug().noquote() << "ContecDownloader: Manual recording: start" << rec.start.toString(Qt::ISODate)
                           << "samples" << rec.samples;
        if (rec.samples > 0) {
            const QString name = recordingName(rec);
            m_recordings.insert(name, rec);
            m_info.files.append(name);
        }
        finishInfo();
        break;
    }
    case Resync:
    case Idle:
        break;
    }
    if (!taken) {
        qDebug().noquote() << "ContecDownloader: ignoring frame" << hexPreview(f, 12) << "in state" << m_state;
    }
}

void ContecDownloader::onTimeout()
{
    if (m_state == Idle) {
        return;
    }
    if (m_state == WaitVersion) {
        // The reply's length isn't certain: take what has arrived if it has the version in it.
        const QByteArray pending = m_rawSplitter.pending();
        if (pending.size() >= 7 && quint8(pending[0]) == 0xF2) {
            qDebug().noquote() << "ContecDownloader: taking the version reply as it is:" << hexPreview(pending);
            m_rawSplitter.clear();
            handleVersion(pending);
            return;
        }
    }
    if (m_attempt < m_maxRetries) {
        m_attempt++;
        qDebug() << "ContecDownloader: no reply in state" << m_state << "- retry" << m_attempt;
        if (m_state == WaitData) {
            m_rawSplitter.clear();
            m_plainSplitter.clear();
            send(WaitData, dataRequest(m_packet));
        } else if (m_state == WaitKey) {
            startKeyExchange();
        } else {
            sendLast();
            m_timer.start(m_replyTimeoutMs);
        }
        return;
    }
    const State state = m_state;
    m_attempt = 0;
    switch (state) {
    case WaitSetTime:
        m_state = Idle;
        emit timeSet(tr("the oximeter didn't answer"));
        return;
    case WaitData:
        failFile(tr("the oximeter stopped sending"));
        return;
    case WaitCount:
        qDebug() << "ContecDownloader: 90 06 wasn't answered; going on";
        send(WaitFormats, cmdStorageFormats());
        return;
    case WaitFormats:
        qDebug() << "ContecDownloader: 8E 06 wasn't answered; going on";
        requestHeaders();
        return;
    case WaitManualHeader:
        qDebug() << "ContecDownloader: A0 wasn't answered; no Manual recording";
        finishInfo();
        return;
    case WaitInfoTime:
        // Not essential: carry on without the clock.
        qDebug() << "ContecDownloader: the clock wasn't acknowledged; going on";
        m_clockWasSet = true;
        m_clockResult = tr("the oximeter didn't answer");
        if (m_cableSequence) {
            send(WaitCapabilities, cmdCapabilities());
        } else {
            send(WaitAfterTime, cmdAfterTime());
        }
        return;
    case WaitAfterTime:
        qDebug() << "ContecDownloader: 8F 04 wasn't acknowledged; going on";
        send(WaitCapabilities, cmdCapabilities());
        return;
    default:
        failInfo(tr("The oximeter didn't answer (step %1). Check that it is switched on and close to the "
                    "computer, and that its phone app isn't connected to it.").arg(int(state)));
        return;
    }
}

void ContecDownloader::onLinkLost(const QString &reason)
{
    m_keepAliveTimer.stop();
    if (m_state == Idle) {
        return;
    }
    m_timer.stop();
    m_generation++;
    if (!m_current.isEmpty()) {
        emit fileFailed(m_current, reason);
        m_current.clear();
    }
    m_state = Idle;
    emit failed(reason);
}

void ContecDownloader::download(const QStringList &files, const QString &folder, bool overwriteExisting)
{
    m_generation++;
    m_queue = files;
    m_folder = folder;
    m_overwrite = overwriteExisting;
    m_cancelRequested = false;
    QDir().mkpath(folder);
    startNextFile();
}

void ContecDownloader::startNextFile()
{
    m_current.clear();
    if (m_cancelRequested || m_queue.isEmpty()) {
        m_state = Idle;
        const bool cancelled = m_cancelRequested;
        m_cancelRequested = false;
        emit downloadFinished(cancelled);
        return;
    }
    const QString name = m_queue.takeFirst();
    const QString path = QDir(m_folder).filePath(name);
    if (!m_recordings.contains(name)) {
        emit fileFailed(name, tr("not on the oximeter"));
        QTimer::singleShot(0, this, &ContecDownloader::startNextFile);
        return;
    }
    if (!m_overwrite && QFileInfo::exists(path)) {
        emit fileSkipped(name, path);
        QTimer::singleShot(0, this, &ContecDownloader::startNextFile);
        return;
    }
    m_current = name;
    m_currentRec = m_recordings.value(name);
    // As the app: the run-coded format if the device offers it, then the plain one, then steps.
    m_format = (m_formats & 4) ? 4 : (m_formats & 2) ? 3 : 1;
    m_kind = 1;
    m_spo2.clear();
    m_pulse.clear();
    m_attempt = 0;
    qDebug().noquote() << "ContecDownloader: downloading" << name
                       << (m_currentRec.manual ? QStringLiteral("(Manual mode)") : QStringLiteral("in format %1").arg(m_format));
    emit fileStarted(name, qint64(m_currentRec.samples) * 2);
    requestChannel();
}

QByteArray ContecDownloader::dataRequest(int index) const
{
    if (m_currentRec.manual) {
        return cmdManualData(m_kind, index);
    }
    return cmdData(m_format, m_kind, m_currentRec.user, m_currentRec.segment, index);
}

void ContecDownloader::requestChannel()
{
    m_packet = 0;
    m_channel.clear();
    m_runDecoder.reset();
    m_rawSplitter.clear();
    m_plainSplitter.clear();
    send(WaitData, dataRequest(0));
}

void ContecDownloader::handleData(const QByteArray &f)
{
    if (m_currentRec.manual) {
        // "Manual" record mode: D3 (SpO2) and D2 (pulse) packets of 20 bytes.
        const int kind = manualKind(f);
        if (kind == 1 && m_kind == 2) {
            return;   // more of the channel before, which is complete
        }
        if (kind != m_kind || f.size() != 20 || !checksumOk(f) || manualIndex(f) != m_packet) {
            qDebug().noquote() << "ContecDownloader: bad Manual data packet (expected kind" << m_kind
                               << "index" << m_packet << "):" << hexPreview(f);
            resyncChannel();
            return;
        }
    } else {
        const int format = dataFormat(f);
        if (quint8(f[0]) != 0xED || format == 0x7F) {
            return;   // 7F: the answer to a delete, which OSCAR never sends
        }
        if (format == m_format && dataKind(f) < m_kind) {
            return;   // more of the channel before, which is complete
        }
        const int wanted = (m_format == 1) ? 24 : 30;
        if (format != m_format || f.size() != wanted || !checksumOk(f) || dataKind(f) != m_kind
                || dataIndex(f) != m_packet) {
            qDebug().noquote() << "ContecDownloader: bad data packet (expected format" << m_format << "kind" << m_kind
                               << "index" << m_packet << "):" << hexPreview(f);
            resyncChannel();
            return;
        }
    }
    m_attempt = 0;
    if (m_currentRec.manual) {
        m_channel += decodeManual(f);
    } else if (m_format == 1) {
        m_channel += decodeFormat1(f, m_protocolVersion);
    } else if (m_format == 3) {
        m_channel += decodeFormat3(f);
    } else {
        m_runDecoder.decode(f, m_channel);
    }
    m_packet++;
    m_timer.start(m_replyTimeoutMs);
    const qint64 total = qint64(m_currentRec.samples) * 2;
    const qint64 received = qint64(m_kind - 1) * m_currentRec.samples + qMin<qint64>(m_channel.size(), m_currentRec.samples);
    emit fileProgress(m_current, received, total);
    if (m_channel.size() >= m_currentRec.samples) {
        channelDone();
    }
}

void ContecDownloader::resyncChannel()
{
    if (m_attempt >= m_maxRetries) {
        failFile(tr("the data did not arrive intact"));
        return;
    }
    m_attempt++;
    // As the app: stop the stream, wait, drop what is on its way, ask again from the packet wanted.
    // (No stop command is known for the Manual recording; there the pause has to do.)
    m_timer.stop();
    if (!m_currentRec.manual) {
        m_lastCommand = cmdStopData(m_kind, m_currentRec.user, m_currentRec.segment);
        sendLast();
    }
    m_rawSplitter.clear();
    m_plainSplitter.clear();
    const int generation = ++m_generation;
    m_state = Resync;   // nothing that arrives in the pause counts
    QTimer::singleShot(m_resyncMs, this, [this, generation]() {
        if (generation != m_generation || m_state != Resync) {
            return;
        }
        m_rawSplitter.clear();
        m_plainSplitter.clear();
        send(WaitData, dataRequest(m_packet));
    });
}

void ContecDownloader::channelDone()
{
    m_channel.resize(m_currentRec.samples);
    if (m_kind == 1) {
        m_spo2 = m_channel;
        if (m_format == 1) {
            for (int &v : m_spo2) {   // as the app does for this format
                v &= 0x7F;
            }
        }
        m_kind = 2;
        m_attempt = 0;
        requestChannel();
        return;
    }
    // The perfusion index (kind 3), if the recording has one, isn't asked for: the
    // .spo2 file has no place for it.
    m_pulse = m_channel;
    finishFile();
}

void ContecDownloader::finishFile()
{
    m_timer.stop();
    QByteArray pairs;
    pairs.reserve(m_spo2.size() * 2);
    for (int i = 0; i < m_spo2.size() && i < m_pulse.size(); i++) {
        pairs.append(char(m_spo2[i] & 0xFF));
        pairs.append(char(m_pulse[i] & 0xFF));
    }
    const QByteArray bytes = Emay::spo2File(m_currentRec.start, pairs);
    if (bytes.isEmpty()) {
        failFile(tr("the recording is empty"));
        return;
    }
    const QString path = QDir(m_folder).filePath(m_current);
    const QString part = path + QStringLiteral(".part");
    QFile file(part);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) {
        file.remove();
        failFile(tr("could not write %1").arg(QDir::toNativeSeparators(part)));
        return;
    }
    file.close();
    QFile::remove(path);
    if (!QFile::rename(part, path)) {
        QFile::remove(part);
        failFile(tr("could not write %1").arg(QDir::toNativeSeparators(path)));
        return;
    }
    const QString name = m_current;
    m_state = Idle;   // between files, e.g. while the panel imports this one
    emit fileSaved(name, path);
    startNextFile();
}

void ContecDownloader::failFile(const QString &reason)
{
    m_timer.stop();
    const QString name = m_current;
    m_state = Idle;
    emit fileFailed(name, reason);
    startNextFile();
}

void ContecDownloader::cancel()
{
    if (m_state == Idle && m_current.isEmpty()) {
        return;
    }
    m_timer.stop();
    m_generation++;
    if (!m_current.isEmpty()) {
        // Tell the device to stop sending; the recording isn't saved.
        if (!m_currentRec.manual) {
            m_lastCommand = cmdStopData(m_kind, m_currentRec.user, m_currentRec.segment);
            sendLast();
        }
        m_cancelRequested = true;
        m_queue.clear();
        const QString name = m_current;
        m_state = Idle;
        emit fileFailed(name, tr("cancelled"));
        startNextFile();
        return;
    }
    m_state = Idle;
}

} // namespace ViatomBle
