/* PDF Report Writer
 *
 * Writes the Combined PDF Report: a title page with a table of contents, the Statistics, the
 * Overview's graphs, nights as the Daily tab prints them and an index of those nights.
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "pdfreportwriter.h"

#include <QCoreApplication>
#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QLocale>
#include <QPageLayout>
#include <QPainter>
#include <QPrinter>
#include <QSaveFile>
#include <QTemporaryFile>
#include <optional>

#include "Graphs/gGraphView.h"
#include "SleepLib/appsettings.h"
#include "SleepLib/profiles.h"
#include "SleepLib/progressdialog.h"
#include "common_gui.h"
#include "daily.h"
#include "doctorreport.h"
#include "htmlpages.h"
#include "overview.h"
#include "pdfpaper.h"
#include "pdfreportcontents.h"
#include "reports.h"
#include "statistics.h"

namespace {

QString shortDate(const QDate &date) { return QLocale().toString(date, MedDateFormat); }

//! Puts the Daily tab back on the day it showed, however the report ends.
struct DailyRestore {
    Daily *daily;
    QDate date;
    explicit DailyRestore(Daily *d) : daily(d), date(d->getDate()) {}
    ~DailyRestore() { if (date.isValid() && daily->getDate() != date) daily->LoadDateNow(date); }
};

//! Puts the Overview back on its dates and its zoom, however the report ends.
struct OverviewRestore {
    Overview *overview;
    QDate start, end;
    OverviewPresets::Preset preset;
    qint64 minx = 0, maxx = 0;
    explicit OverviewRestore(Overview *o) : overview(o), start(o->rangeStart()), end(o->rangeEnd()), preset(o->currentPreset())
    {
        o->graphView()->GetXBounds(minx, maxx);
    }
    ~OverviewRestore()
    {
        overview->showPreset(preset);
        if (!start.isValid() || !end.isValid()) return;
        overview->setRange(start, end, false);
        if (maxx > minx) overview->graphView()->SetXBounds(minx, maxx);
    }
};

//! The devices of \a nights, each once, in the order first used: "Brand Model (number)", with
//! the serial number when \a serials.
QString deviceList(const QList<QDate> &nights, bool serials)
{
    QStringList names;
    for (const QDate &night : nights) {
        Day *day = p_profile->GetDay(night, MT_CPAP);
        Machine *m = day ? day->machine(MT_CPAP) : nullptr;
        if (!m) continue;
        QString name = (m->brand() + QLatin1Char(' ') + m->model()).trimmed();
        if (!m->modelnumber().isEmpty()) name += QStringLiteral(" (%1)").arg(m->modelnumber());
        if (serials && !m->serial().isEmpty()) name += QStringLiteral(" [%1]").arg(m->serial());
        if (!names.contains(name)) names << name;
    }
    return names.join(QStringLiteral(", "));
}

} // namespace

PdfReportWriter::PdfReportWriter(Daily *daily, Overview *overview) : m_daily(daily), m_overview(overview) {}

bool PdfReportWriter::write(const PdfReportOptions &o, const QDate &lastNight, const QString &path,
                            ProgressDialog *progress, QString *error)
{
    auto fail = [&](const QString &message) {
        if (error) *error = message;
        return false;
    };
    if (m_cancelled) return false;

    const QPair<QDate, QDate> range = o.range(lastNight);
    QList<QDate> cpapNights;
    for (QDate d = range.first; d.isValid() && d <= range.second; d = d.addDays(1)) {
        Day *day = p_profile->GetDay(d, MT_CPAP);
        if (day && day->hours(MT_CPAP) > 0) cpapNights << d;
    }
    if (cpapNights.isEmpty()) return fail(tr("There are no CPAP nights between these dates."));
    // as the other printed reports: View -> Show Personal Data decides
    const bool personalData = o.personalData && AppSetting->showPersonalData();

    // written beside nothing: the PDF goes to a temporary file and replaces path only when whole
    QTemporaryFile output;
    if (!output.open()) return fail(tr("Could not create a temporary PDF."));
    const QString temporaryPath = output.fileName();
    output.close();
    QPrinter printer(QPrinter::HighResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(temporaryPath);
    printer.setPageSize(PdfPaper::pageSize(PdfPaper::fromInt(AppSetting->pdfPageSize())));
    printer.setPageOrientation(QPageLayout::Portrait);
    printer.setPageMargins(QMarginsF(10, 10, 10, 10), QPageLayout::Millimeter);
    QPainter painter;
    if (!painter.begin(&printer)) {
        return fail(tr("Could not write %1.").arg(path));
    }

    bool ok = true;
    QString failure;   // set when a section cannot be printed as asked
    auto section = [&](const QString &message) {
        if (m_cancelled) return false;   // the window already says so
        if (progress) {
            progress->setMessage(message);
            QCoreApplication::processEvents();
        }
        return !m_cancelled;
    };
    // one stamp for the whole report, at the foot of every page
    const QString footerText = Report::footerText();
    auto footer = [&footerText](int page) {
        HtmlPageFooter f;
        f.text = footerText;
        f.firstPage = page;
        return f;
    };
    auto target = [&](int page) {
        PrintTarget t;
        t.personalData = personalData;
        t.progress = progress;
        t.firstPage = page;
        t.footer = footerText;
        t.cancelled = &m_cancelled;
        return t;
    };
    QFont textFont(QStringLiteral("Helvetica"));
    textFont.setPointSizeF(10);
    QFont statisticsFont(textFont);
    statisticsFont.setPointSizeF(8);

    // --- What the title page needs to know: the length of the Statistics and of the Overview.
    DoctorReportPage::Layout clinician;
    if (o.clinician) {
        StatisticsSections sections;
        sections.personalData = personalData;
        sections.serialNumbers = o.serialNumbers;
        Statistics stats;
        clinician = DoctorReportPage::layout(printer, stats.doctorReport(range.first, range.second, sections), true);
    }
    QString statisticsHtml;
    int statisticsPages = 0;
    if (o.statistics && section(tr("Statistics..."))) {
        StatisticsSections s;
        s.settingsChanges = o.statsSettings;
        s.oximetry = o.statsOximetry;
        s.devices = o.statsDevices;
        s.personalData = personalData;
        s.serialNumbers = o.serialNumbers;
        Statistics stats;
        statisticsHtml = stats.periodHtml(range.first, range.second, s);
        if (!statisticsHtml.isEmpty()) statisticsPages = htmlPageCount(printer, statisticsHtml, statisticsFont, {}, true);
    }

    std::optional<OverviewRestore> overviewRestore;
    int overviewPages = 0;
    QDate overviewEnd;
    if (o.overview && m_overview && section(tr("Overview..."))) {
        overviewRestore.emplace(m_overview);
        // from the period's first CPAP night to its last: no empty weeks of graphs
        const QPair<QDate, QDate> shown = PdfReportOptions::clamped(range, cpapNights.first(), cpapNights.last());
        QDate from = shown.first;
        overviewEnd = shown.second;
        m_overview->showPreset(o.overviewPreset);
        m_overview->setRange(from, overviewEnd);
        PrintTarget measure = target(1);
        measure.measureOnly = true;
        measure.progress = nullptr;
        Report::paint(painter, printer, m_overview->graphView(), STR_TR_Overview, overviewEnd, measure, &overviewPages);
    }
    const QList<QDate> nights = (o.daily && m_daily) ? o.nightsToPrint(cpapNights) : QList<QDate>();

    // --- The title page, with the pages of the sections that follow it.
    PdfReportContents::Front front;
    front.logo = QStringLiteral("oscar-logo");
    front.title = tr("OSCAR Report");
    front.subtitle = tr("%1 to %2").arg(shortDate(range.first), shortDate(range.second));
    if (personalData && !(p_profile->user->firstName() + p_profile->user->lastName()).isEmpty()) {
        front.facts.append({ STR_TR_Name, QStringLiteral("%1, %2").arg(p_profile->user->lastName(), p_profile->user->firstName()) });
        if (p_profile->user->DOB().isValid()) {
            front.facts.append({ STR_TR_DOB, QLocale().toString(p_profile->user->DOB(), QLocale::ShortFormat) });
        }
    }
    front.facts.append({ tr("Nights with CPAP data"), QString::number(cpapNights.size()) });
    const QString devices = deviceList(cpapNights, o.serialNumbers);
    if (!devices.isEmpty()) front.facts.append({ STR_TR_Machine, devices });
    front.facts.append({ tr("Created"), footerText });
    front.contentsHeading = tr("Contents");
    front.pageHeading = tr("Page");
    const QHash<QString, QImage> frontImages { { front.logo, QImage(QStringLiteral(":/icons/logo-md.png")) } };

    int frontPages = 1;
    QString frontHtml;
    // the title page is one page unless its facts run long; its length moves every page after it
    for (int attempt = 0; attempt < 3; ++attempt) {
        const QList<int> first = PdfReportContents::firstPages(frontPages + clinician.pages, { statisticsPages, overviewPages });
        front.sections.clear();
        if (o.clinician) front.sections.append({tr("Clinician summary"), QString(), QString::number(frontPages + 1)});
        if (statisticsPages > 0) front.sections.append({ tr("Statistics"), QString(), QString::number(first[0]) });
        if (overviewPages > 0) front.sections.append({ STR_TR_Overview, QString(), QString::number(first[1]) });
        if (!nights.isEmpty()) {
            const QString detail = nights.size() == 1
                ? shortDate(nights.first())
                : tr("%1 nights, %2 to %3").arg(nights.size()).arg(shortDate(nights.first()), shortDate(nights.last()));
            front.sections.append({ STR_TR_Daily, detail, QString::number(first[2]) });
            if (nights.size() > 1) front.sections.append({ tr("Index of nights"), QString(), tr("last page") });
        }
        frontHtml = PdfReportContents::frontHtml(front);
        const int pages = htmlPageCount(printer, frontHtml, textFont, frontImages, true);
        if (pages == frontPages) break;
        frontPages = pages;
    }

    // --- The pages.
    int page = 1;   // the number of the next page to be drawn
    if (!m_cancelled) {
        const int drawn = paintHtmlPages(painter, printer, frontHtml, textFont, frontImages, false, footer(page));
        ok = drawn > 0;
        // had the title page come out longer than measured, the pages after it would still be numbered right
        page += std::max(drawn, 1);
    }

    if (ok && o.clinician && section(tr("Clinician summary..."))) {
        const int drawn = paintHtmlPages(painter, printer, clinician.content, clinician.font, clinician.images, true, footer(page));
        ok = drawn > 0;
        page += drawn;
    }

    if (ok && statisticsPages > 0 && section(tr("Statistics..."))) {
        const int drawn = paintHtmlPages(painter, printer, statisticsHtml, statisticsFont, {}, true, footer(page));
        ok = drawn > 0;
        if (drawn != statisticsPages) qWarning() << "PdfReportWriter: Statistics took" << drawn << "pages, measured" << statisticsPages;
        page += drawn;
    }

    if (ok && overviewPages > 0 && section(tr("Overview..."))) {
        int drawn = 0;
        ok = printer.newPage();
        ok = ok && Report::paint(painter, printer, m_overview->graphView(), STR_TR_Overview, overviewEnd, target(page), &drawn);
        if (drawn != overviewPages) qWarning() << "PdfReportWriter: Overview took" << drawn << "pages, measured" << overviewPages;
        page += drawn;
    }
    overviewRestore.reset();

    QList<PdfReportContents::Night> index;
    if (ok && !nights.isEmpty() && !m_cancelled) {
        DailyRestore restore(m_daily);
        for (int i = 0; ok && i < nights.size() && section(tr("Night %1 of %2...").arg(i + 1).arg(nights.size())); ++i) {
            m_daily->LoadDateNow(nights[i]);
            if (m_daily->getDate() != nights[i]) {
                // the Daily tab kept another day: its figures must not be printed under this night's date
                failure = tr("Could not show the night of %1 on the Daily tab.").arg(shortDate(nights[i]));
                ok = false;
                break;
            }
            int drawn = 0;
            ok = printer.newPage();
            ok = ok && Report::paint(painter, printer, m_daily->graphView(), STR_TR_Daily, nights[i], target(page), &drawn);
            index.append({ shortDate(nights[i]), page });
            page += drawn;
        }
    }

    if (ok && index.size() > 1 && section(tr("Index of nights..."))) {
        const QString html = PdfReportContents::nightIndexHtml(tr("Index of nights"), tr("Night"), tr("Page"), index);
        ok = paintHtmlPages(painter, printer, html, textFont, {}, true, footer(page)) > 0;
    }

    painter.end();
    if (m_cancelled) {
        return false;
    }
    const QFileInfo written(temporaryPath);
    if (!ok || printer.printerState() == QPrinter::Error || !written.exists() || written.size() == 0) {
        return fail(failure.isEmpty() ? tr("Could not write %1.").arg(path) : failure);
    }
    QFile input(temporaryPath);
    QSaveFile destination(path);
    if (!input.open(QIODevice::ReadOnly) || !destination.open(QIODevice::WriteOnly))
        return fail(tr("Could not write %1.").arg(path));
    while (!input.atEnd()) {
        const QByteArray bytes = input.read(1024 * 1024);
        if (bytes.isEmpty() || destination.write(bytes) != bytes.size())
            return fail(tr("Could not write %1.").arg(path));
    }
    return destination.commit() || fail(tr("Could not write %1.").arg(path));
}
