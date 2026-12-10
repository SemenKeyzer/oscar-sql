/* EDF Reader Unit Tests
 *
 * Tests that the shared EDF reader (ResMed, SleepStyle, Prisma) rejects a header whose
 * sample count is not a number, and reads an annotation record only within its own field.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "edfreadertests.h"

#include <QByteArray>
#include <QList>

#include "SleepLib/loader_plugins/edfparser.h"

namespace {

//! One signal of a test file: its label, its sample count as written in the header, and
//! the bytes of its field in the single data record.
struct TestSignal {
    QString label;
    QString sampleCount;
    QByteArray data;
};

//! A header field: @p value, space-padded or cut to @p width bytes.
QByteArray field(const QString &value, int width)
{
    return value.toLatin1().leftJustified(width, ' ', true);
}

//! A one-record EDF file holding @p sigs in order.
QByteArray makeEdf(const QList<TestSignal> &sigs)
{
    const int ns = sigs.size();
    QByteArray out;
    out += field(QStringLiteral("0"), 8);
    out += field(QStringLiteral("X X X X"), 80);
    out += field(QStringLiteral("Startdate 01-SEP-2026 X X X"), 80);
    out += field(QStringLiteral("01.09.26"), 8);
    out += field(QStringLiteral("23.00.00"), 8);
    out += field(QString::number(256 + 256 * ns), 8);
    out += field(QStringLiteral("EDF+C"), 44);
    out += field(QStringLiteral("1"), 8);    // one data record
    out += field(QStringLiteral("1"), 8);    // of one second
    out += field(QString::number(ns), 4);
    for (const auto &s : sigs) out += field(s.label, 16);
    for (int i = 0; i < ns; ++i) out += field(QString(), 80);
    for (int i = 0; i < ns; ++i) out += field(QStringLiteral("L/min"), 8);
    for (int i = 0; i < ns; ++i) out += field(QStringLiteral("-100"), 8);
    for (int i = 0; i < ns; ++i) out += field(QStringLiteral("100"), 8);
    for (int i = 0; i < ns; ++i) out += field(QStringLiteral("-32768"), 8);
    for (int i = 0; i < ns; ++i) out += field(QStringLiteral("32767"), 8);
    for (int i = 0; i < ns; ++i) out += field(QString(), 80);
    for (const auto &s : sigs) out += field(s.sampleCount, 8);
    for (int i = 0; i < ns; ++i) out += field(QString(), 32);
    for (const auto &s : sigs) out += s.data;
    return out;
}

const QString kAnnotations = QStringLiteral("EDF Annotations");

} // namespace

void EdfReaderTests::testValidFileIsRead()
{
    // Onset +1.5, duration 2, text "Hi", then padding; 16 bytes = 8 samples.
    QByteArray tal("+1.5\x15" "2\x14" "Hi\x14\x00", 11);
    tal.append(5, '\0');
    const QByteArray flow("\x07\x00\xF9\xFF", 4);   // 7, -7

    EDFInfo edf;
    QVERIFY(edf.Open(makeEdf({ { kAnnotations, QStringLiteral("8"), tal },
                               { QStringLiteral("Flow"), QStringLiteral("2"), flow } })));
    QVERIFY(edf.Parse());

    QCOMPARE(edf.annotations.size(), 1);
    QCOMPARE(edf.annotations.first().size(), 1);
    const Annotation &a = edf.annotations.first().first();
    QCOMPARE(a.offset, 1.5);
    QCOMPARE(a.duration, 2.0);
    QCOMPARE(a.text, QStringLiteral("Hi"));

    EDFSignal *sig = edf.lookupLabel(QStringLiteral("Flow"));
    QVERIFY(sig != nullptr);
    QCOMPARE(sig->dataArray[0], qint16(7));
    QCOMPARE(sig->dataArray[1], qint16(-7));
}

void EdfReaderTests::testNonNumericSampleCountRejected()
{
    for (const QString &count : { QStringLiteral("abc"), QString() }) {
        EDFInfo edf;
        QVERIFY(edf.Open(makeEdf({ { QStringLiteral("Flow"), count, QByteArray() } })));
        QVERIFY2(!edf.Parse(), qPrintable(QStringLiteral("sample count '%1'").arg(count)));
    }
}

void EdfReaderTests::testAnnotationTextStopsAtFieldEnd()
{
    // The annotation field ends with a separator; the next signal's first byte is 'Z',
    // followed by another separator.  'Z' is not annotation text.
    const QByteArray tal("+123456\x14", 8);
    const QByteArray flow("Z\x14\x00\x00", 4);

    EDFInfo edf;
    QVERIFY(edf.Open(makeEdf({ { kAnnotations, QStringLiteral("4"), tal },
                               { QStringLiteral("Flow"), QStringLiteral("2"), flow } })));
    QVERIFY(edf.Parse());

    QCOMPARE(edf.annotations.size(), 1);
    QVERIFY(edf.annotations.first().isEmpty());
}
