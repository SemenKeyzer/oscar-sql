/* Contec RS01 Clock Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "rs01clocktests.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QSet>
#include <functional>
#include <QSignalSpy>
#include <QTimer>
#include <QThread>
#include <QElapsedTimer>
#include "SleepLib/loader_plugins/rs01_clock.h"
#include "SleepLib/loader_plugins/rs01_clocksetter.h"
#include "SleepLib/viatomble/viatomble_link.h"

namespace {

QByteArray bytes(std::initializer_list<int> list)
{
    QByteArray b;
    for (int v : list) b.append(char(v));
    return b;
}

QByteArray padded(const QByteArray &b)
{
    return b + QByteArray(64 - b.size(), '\0');
}

// A device on the other end: answers each command it is sent with what answer() gives (nothing
// for an empty answer), as the USB link does, a little later.
class FakeRS01 : public ViatomBle::Link
{
  public:
    std::function<QList<QByteArray>(const QByteArray &)> answer;
    QList<QByteArray> sent;
    void send(const QByteArray &frame) override
    {
        sent << frame;
        const QList<QByteArray> replies = answer ? answer(frame) : QList<QByteArray>();
        QTimer::singleShot(1, this, [this, replies]() {
            for (const QByteArray &r : replies) emit dataReceived(r);
        });
    }
};

const QByteArray kIdentifyReply = QByteArray("\xF1", 1) + QByteArray("RS01    ") + QByteArray("\x77", 1);

} // namespace

// The exchange runs on timers and signals: an application for them, if no test made one yet.
void RS01ClockTests::initTestCase()
{
    if (QCoreApplication::instance() == nullptr) {
        static int argc = 1;
        static char name[] = "test";
        static char *argv[] = { name, nullptr };
        m_app = new QCoreApplication(argc, argv);
    }
    qRegisterMetaType<RS01ClockSetter::Error>();
}

void RS01ClockTests::cleanupTestCase()
{
    delete m_app;
    m_app = nullptr;
}

// The checksum the device uses (and checks): command and parameters, 7 bits.
void RS01ClockTests::testChecksum()
{
    QCOMPARE(rs01Checksum(bytes({ 0xF3, 0x00 })), quint8(0x73));   // its own reply to set clock
    QCOMPARE(rs01Checksum(bytes({ 0x83, 0x1A, 0x0A, 0x15, 0x16, 0x0F, 0x03, 0x00, 0x00 })), quint8(0x64));
    QCOMPARE(rs01Checksum(bytes({ 0x8B, 0x04, 0x00 })), quint8(0x0F));   // the notes' «8B 04 00 0F»
}

// «81 01»: the command and its checksum (no parameters).
void RS01ClockTests::testIdentifyCommand()
{
    QCOMPARE(rs01IdentifyCommand(), padded(bytes({ 0x81, 0x01 })));
}

void RS01ClockTests::testClockCommand()
{
    const QDateTime t(QDate(2026, 10, 21), QTime(22, 15, 3));
    QCOMPARE(rs01ClockCommand(t), padded(bytes({ 0x83, 0x1A, 0x0A, 0x15, 0x16, 0x0F, 0x03, 0x00, 0x00, 0x64 })));
}

// The year is one byte from 2000 and must stay 7-bit.
void RS01ClockTests::testClockYearRange()
{
    QVERIFY(rs01ClockCommand(QDateTime(QDate(1999, 12, 31), QTime(23, 59, 59))).isEmpty());
    QVERIFY(rs01ClockCommand(QDateTime(QDate(2128, 1, 1), QTime(0, 0))).isEmpty());
    QCOMPARE(rs01ClockCommand(QDateTime(QDate(2127, 1, 1), QTime(0, 0))).at(1), char(127));
}

// Replies as the device sent them, with or without the report ID in front.
void RS01ClockTests::testReplies()
{
    const QByteArray identify = bytes({ 0xF1 }) + QByteArray("RS01    ") + bytes({ 0x77 });
    QVERIFY(rs01IsIdentifyReply(padded(identify)));
    QVERIFY(rs01IsIdentifyReply(bytes({ 0x00 }) + padded(identify)));
    QVERIFY(!rs01IsIdentifyReply(padded(bytes({ 0xF1 }) + QByteArray("RS01    ") + bytes({ 0x76 }))));   // checksum
    QVERIFY(!rs01IsIdentifyReply(padded(bytes({ 0x82 }) + QByteArray("RS01    ") + bytes({ 0x78 }))));   // protocol B
    QVERIFY(!rs01IsIdentifyReply(padded(bytes({ 0xF1 }) + QByteArray("XX99    ") + bytes({ 0x11 }))));
    QVERIFY(!rs01IsIdentifyReply(QByteArray()));

    QVERIFY(rs01IsClockReply(padded(bytes({ 0xF3, 0x00, 0x73 }))));
    QVERIFY(rs01IsClockReply(bytes({ 0x00 }) + padded(bytes({ 0xF3, 0x00, 0x73 }))));
    QVERIFY(!rs01IsClockReply(padded(bytes({ 0xF3, 0x01, 0x74 }))));   // not "done"
    QVERIFY(!rs01IsClockReply(padded(bytes({ 0xF3, 0x00, 0x72 }))));
    QVERIFY(!rs01IsClockReply(bytes({ 0xF3 })));
}

// Each way setting the clock can fail has its own words; "not found" says how to connect it.
void RS01ClockTests::testErrorTexts()
{
    using E = RS01ClockSetter::Error;
    QSet<QString> texts;
    for (E e : { E::NotAvailable, E::NotFound, E::NoPermission, E::CannotOpen, E::NotRS01, E::NoReply, E::BadReply, E::BadTime }) {
        const QString t = RS01ClockSetter::errorText(e);
        QVERIFY(!t.isEmpty());
        texts.insert(t);
    }
    QCOMPARE(texts.size(), 8);
    QVERIFY(RS01ClockSetter::errorText(E::BadTime).contains(QStringLiteral("2127")));   // the computer's date, not the device
    QVERIFY(RS01ClockSetter::errorText(E::NotFound).contains(QStringLiteral("before")));
    QVERIFY(RS01ClockSetter::errorText(E::None).isEmpty());
}

// The device keeps whole seconds and starts the one it is given: the time sent is the nearest
// second, taken just before it is sent, not the one the button was pressed in.
void RS01ClockTests::testClockTimeRounded()
{
    const QDateTime base(QDate(2026, 11, 6), QTime(22, 15, 3));
    QCOMPARE(rs01ClockTime(base.addMSecs(400)), base);
    QCOMPARE(rs01ClockTime(base.addMSecs(600)), base.addSecs(1));
    QCOMPARE(rs01ClockTime(base), base);
}

// The whole exchange: asked what it is, an RS01 is given the time of that moment and confirms it.
void RS01ClockTests::testSetterSetsClock()
{
    FakeRS01 dev;
    dev.answer = [](const QByteArray &cmd) {
        // something unrelated first: it is let pass
        if (quint8(cmd.at(0)) == 0x81) return QList<QByteArray> { padded(bytes({ 0xF4, 0x00, 0x74 })), padded(kIdentifyReply) };
        return QList<QByteArray> { padded(bytes({ 0xF3, 0x00, 0x73 })) };
    };
    RS01ClockSetter setter(&dev, nullptr);
    QSignalSpy done(&setter, &RS01ClockSetter::finished);
    const QDateTime before = QDateTime::currentDateTime();
    setter.start();
    QVERIFY(setter.isBusy());
    QVERIFY(done.wait(2000));
    QVERIFY(!setter.isBusy());
    QCOMPARE(done.first().at(0).toBool(), true);
    const QDateTime setTo = done.first().at(1).toDateTime();
    QVERIFY(qAbs(before.msecsTo(setTo)) < 2000);
    QCOMPARE(setTo.time().msec(), 0);
    QCOMPARE(dev.sent.size(), 2);
    QCOMPARE(dev.sent[0], rs01IdentifyCommand());
    QCOMPARE(dev.sent[1], rs01ClockCommand(setTo));   // the time it reports is the time it sent
    QCOMPARE(dev.sent[1].size(), 64);
}

// A device that is not an RS01 (another Contec model on the same commands) is never given the time.
void RS01ClockTests::testSetterOnlyAnRS01()
{
    FakeRS01 dev;
    dev.answer = [](const QByteArray &) {
        return QList<QByteArray> { padded(bytes({ 0xF1 }) + QByteArray("50F     ") + bytes({ 0x00 })) };
    };
    RS01ClockSetter setter(&dev, nullptr);
    setter.setReplyTimeout(100);
    QSignalSpy done(&setter, &RS01ClockSetter::finished);
    setter.start();
    QVERIFY(done.wait(2000));
    QCOMPARE(done.first().at(0).toBool(), false);
    QCOMPARE(done.first().at(2).value<RS01ClockSetter::Error>(), RS01ClockSetter::Error::NotRS01);
    QCOMPARE(dev.sent.size(), 1);   // the clock command was not sent
}

// Silence, and a reply that is not the confirmation, each say so.
void RS01ClockTests::testSetterNoReplyAndBadReply()
{
    {
        FakeRS01 dev;
        RS01ClockSetter setter(&dev, nullptr);
        setter.setReplyTimeout(100);
        QSignalSpy done(&setter, &RS01ClockSetter::finished);
        setter.start();
        QVERIFY(done.wait(2000));
        QCOMPARE(done.first().at(2).value<RS01ClockSetter::Error>(), RS01ClockSetter::Error::NoReply);
    }
    {
        FakeRS01 dev;
        dev.answer = [](const QByteArray &cmd) {
            if (quint8(cmd.at(0)) == 0x81) return QList<QByteArray> { padded(kIdentifyReply) };
            return QList<QByteArray> { padded(bytes({ 0xF0, 0x70 })) };   // "unknown command"
        };
        RS01ClockSetter setter(&dev, nullptr);
        setter.setReplyTimeout(100);
        QSignalSpy done(&setter, &RS01ClockSetter::finished);
        setter.start();
        QVERIFY(done.wait(2000));
        QCOMPARE(done.first().at(0).toBool(), false);
        QCOMPARE(done.first().at(2).value<RS01ClockSetter::Error>(), RS01ClockSetter::Error::BadReply);
        // and it can be tried again
        dev.answer = [](const QByteArray &cmd) {
            if (quint8(cmd.at(0)) == 0x81) return QList<QByteArray> { padded(kIdentifyReply) };
            return QList<QByteArray> { padded(bytes({ 0xF3, 0x00, 0x73 })) };
        };
        done.clear();
        setter.start();
        QVERIFY(done.wait(2000));
        QCOMPARE(done.first().at(0).toBool(), true);
    }
}

void RS01ClockTests::testAwaitReplyWithinDeadline()
{
    const QByteArray other = padded(bytes({ 0xF4, 0x00, 0x74 }));
    const QByteArray done = padded(bytes({ 0xF3, 0x00, 0x73 }));
    QList<int> asked;
    QList<QByteArray> replies { other, done };
    auto read = [&](int timeoutMs) {
        asked << timeoutMs;
        return replies.isEmpty() ? QByteArray() : replies.takeFirst();
    };
    QCOMPARE(rs01AwaitReply(read, rs01IsClockReply, 1000), done);
    QCOMPARE(asked.size(), 2);
    QVERIFY(asked[0] <= 1000 && asked[1] <= asked[0]);

    // the device keeps sending something else: stop at the deadline, give back what it said
    asked.clear();
    int calls = 0;
    auto chatty = [&](int timeoutMs) {
        asked << timeoutMs;
        ++calls;
        QThread::msleep(30);
        return other;
    };
    QElapsedTimer t;
    t.start();
    QCOMPARE(rs01AwaitReply(chatty, rs01IsClockReply, 200), other);
    QVERIFY2(t.elapsed() < 400, qPrintable(QString::number(t.elapsed())));
    QVERIFY(calls >= 2);

    // silence: empty
    QCOMPARE(rs01AwaitReply([](int) { return QByteArray(); }, rs01IsClockReply, 100), QByteArray());
}
