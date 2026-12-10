#include "pdfreportdialog.h"
/* PDF Report Options Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "pdfreportoptionstests.h"

#include "pdfreportoptions.h"

void PdfReportOptionsTests::testPresets()
{
    PdfReportOptions o;
    o.personalData = false;
    o.serialNumbers = true;

    o.apply(PdfReportOptions::Everything);
    QVERIFY(o.clinician && o.daily && o.overview && o.statistics);
    QCOMPARE(o.nights, PdfReportOptions::AllNights);
    QCOMPARE(o.overviewPreset, OverviewPresets::All);
    QVERIFY(o.statsSettings && o.statsOximetry && o.statsDevices);

    o.apply(PdfReportOptions::Brief);
    QVERIFY(o.clinician && !o.daily && !o.overview && !o.statistics);

    o.apply(PdfReportOptions::Detailed);
    QVERIFY(o.clinician && o.daily && o.overview && o.statistics);
    QCOMPARE(o.nights, PdfReportOptions::Last7Nights);
    QCOMPARE(o.overviewPreset, OverviewPresets::Therapy);
    QVERIFY(o.statsSettings && o.statsOximetry && !o.statsDevices);

    // presets leave the personal-data choices alone
    QVERIFY(!o.personalData && o.serialNumbers);
}

void PdfReportOptionsTests::testRange()
{
    const QDate last(2026, 10, 2);
    PdfReportOptions o;
    o.period = PdfReportOptions::Last7;
    QCOMPARE(o.range(last), qMakePair(QDate(2026, 9, 26), last));
    o.period = PdfReportOptions::Last30;
    QCOMPARE(o.range(last), qMakePair(QDate(2026, 9, 3), last));
    o.period = PdfReportOptions::Last90;
    QCOMPARE(o.range(last), qMakePair(QDate(2026, 7, 5), last));
    o.period = PdfReportOptions::Custom;
    o.from = QDate(2026, 2, 1);
    o.to = QDate(2026, 2, 28);
    QCOMPARE(o.range(last), qMakePair(QDate(2026, 2, 1), QDate(2026, 2, 28)));
}

void PdfReportOptionsTests::testNightsToPrint()
{
    QList<QDate> nights;
    for (QDate d(2026, 9, 20); d <= QDate(2026, 10, 2); d = d.addDays(1)) nights << d;
    nights << QDate(2026, 8, 1);   // outside the period
    PdfReportOptions o;            // Last30 up to the last of these nights
    o.period = PdfReportOptions::Custom;
    o.from = QDate(2026, 9, 3);
    o.to = QDate(2026, 10, 2);

    o.nights = PdfReportOptions::LastNight;
    QCOMPARE(o.nightsToPrint(nights), QList<QDate>({ QDate(2026, 10, 2) }));
    o.nights = PdfReportOptions::Last3;
    QCOMPARE(o.nightsToPrint(nights), QList<QDate>({ QDate(2026, 9, 30), QDate(2026, 10, 1), QDate(2026, 10, 2) }));
    o.nights = PdfReportOptions::AllNights;
    QCOMPARE(o.nightsToPrint(nights).size(), 13);
    QCOMPARE(o.nightsToPrint(nights).first(), QDate(2026, 9, 20));
    QVERIFY(o.nightsToPrint({}).isEmpty());
}

void PdfReportOptionsTests::testEstimatePages()
{
    PdfReportOptions o;
    o.apply(PdfReportOptions::Detailed);
    QCOMPARE(estimatePages(o, 7, 11, 6, 2), 1 + 1 + 7 * 2 + 1 + 2 + 1);
    o.apply(PdfReportOptions::Brief);
    QCOMPARE(estimatePages(o, 7, 11, 6, 2), 2);
}

void PdfReportOptionsTests::testMapRoundTrip()
{
    PdfReportOptions o;
    o.apply(PdfReportOptions::Detailed);
    o.period = PdfReportOptions::Custom;
    o.from = QDate(2026, 9, 3);
    o.to = QDate(2026, 10, 2);
    o.personalData = false;
    o.overviewPreset = OverviewPresets::Oxygen;
    const PdfReportOptions back = PdfReportOptions::fromMap(o.toMap());
    QCOMPARE(back.period, PdfReportOptions::Custom);
    QCOMPARE(back.from, o.from);
    QCOMPARE(back.to, o.to);
    QVERIFY(back.daily && back.overview && back.statistics && !back.statsDevices);
    QCOMPARE(back.overviewPreset, OverviewPresets::Oxygen);
    QVERIFY(!back.personalData);

    const PdfReportOptions defaults = PdfReportOptions::fromMap({ { QStringLiteral("period"), 99 } });
    QCOMPARE(defaults.period, PdfReportOptions::Last30);
    QVERIFY(defaults.statistics && !defaults.daily);
}

void PdfReportOptionsTests::testClampedToData()
{
    const QDate first(2026, 9, 15), last(2026, 10, 4);
    const auto r = PdfReportOptions::clamped({ QDate(2026, 7, 7), QDate(2026, 10, 4) }, first, last);
    QCOMPARE(r.first, first);
    QCOMPARE(r.second, last);
    const auto inside = PdfReportOptions::clamped({ QDate(2026, 9, 20), QDate(2026, 9, 30) }, first, last);
    QCOMPARE(inside.first, QDate(2026, 9, 20));
    QCOMPARE(inside.second, QDate(2026, 9, 30));
    const auto noData = PdfReportOptions::clamped({ QDate(2026, 9, 20), QDate(2026, 9, 30) }, QDate(), QDate());
    QCOMPARE(noData.first, QDate(2026, 9, 20));   // nothing to clamp to: the range as asked
}

// The ready-made set the options are now is lit in the dialog; a hand change turns it off.
void PdfReportOptionsTests::testMatchesPreset()
{
    PdfReportOptions o;
    o.apply(PdfReportOptions::Brief);
    QVERIFY(o.matches(PdfReportOptions::Brief));
    QVERIFY(!o.matches(PdfReportOptions::Detailed));
    o.apply(PdfReportOptions::Detailed);
    QVERIFY(o.matches(PdfReportOptions::Detailed));
    QVERIFY(!o.matches(PdfReportOptions::Brief));
    QVERIFY(!o.matches(PdfReportOptions::Everything));
    o.nights = PdfReportOptions::Last3;   // changed by hand
    QVERIFY(!o.matches(PdfReportOptions::Detailed));
    o.apply(PdfReportOptions::Everything);
    o.personalData = false;   // not part of a set
    QVERIFY(o.matches(PdfReportOptions::Everything));
}

void PdfReportOptionsTests::testDefaults()
{
    const PdfReportOptions o;
    QCOMPARE(o.period, PdfReportOptions::Last30);
    QVERIFY(o.statistics && !o.daily && !o.overview);
    QVERIFY(o.anySection());
    // nothing that identifies a device unless asked for
    QVERIFY(!o.serialNumbers);
}

void PdfReportOptionsTests::testSuggestedFileName()
{
    const QDate from(2026, 11, 7), to(2026, 12, 6);
    const QString plain = PdfReportDialog::suggestedFileName(from, to, QString());
    QVERIFY2(plain.contains(QStringLiteral("2026-11-07")) && plain.contains(QStringLiteral("2026-12-06")), qPrintable(plain));
    QVERIFY(plain.endsWith(QStringLiteral(".pdf")));

    // the name appears only when given, and never brings a path separator with it
    const QString named = PdfReportDialog::suggestedFileName(from, to, QStringLiteral("  Blue/Dragon: 2025?  "));
    QVERIFY2(named.contains(QStringLiteral("Blue_Dragon_ 2025_")), qPrintable(named));
    for (QChar c : QStringLiteral("\\/:*?\"<>|")) QVERIFY2(!named.contains(c), qPrintable(named));
    QVERIFY(!plain.contains(QStringLiteral("Blue")));
    QCOMPARE(PdfReportDialog::suggestedFileName(from, to, QStringLiteral("   ")), plain);

    // one night: its date once
    const QString single = PdfReportDialog::suggestedFileName(to, to, QString());
    QCOMPARE(single.count(QStringLiteral("2026-12-06")), 1);
}

void PdfReportOptionsTests::testMapWithUnknownValues()
{
    // values out of range keep the default; keys of an older or newer build are ignored
    const PdfReportOptions o = PdfReportOptions::fromMap({
        { QStringLiteral("period"), 99 },
        { QStringLiteral("nights"), -4 },
        { QStringLiteral("overviewPreset"), QStringLiteral("therapy") },
        { QStringLiteral("personalData"), true },
    });
    QCOMPARE(o.period, PdfReportOptions::Last30);
    QCOMPARE(o.nights, PdfReportOptions::Last7Nights);
    QVERIFY(o.statistics && !o.daily && !o.serialNumbers);
    // These choices are supported in the integrated report.
    QVERIFY(o.toMap().contains(QStringLiteral("personalData")));
    QVERIFY(o.toMap().contains(QStringLiteral("overviewPreset")));

    const PdfReportOptions empty = PdfReportOptions::fromMap({});
    QCOMPARE(empty.toMap(), PdfReportOptions().toMap());
}
