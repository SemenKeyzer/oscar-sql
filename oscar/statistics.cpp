/* Statistics Report Generator Implementation
 *
 * Copyright (c) 2019-2026 The OSCAR Team
 * Copyright (c) 2011-2018 Mark Watkins
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#define TEST_MACROS_ENABLEDoff
#include <test_macros.h>

/*
ToDO ??
mild yellow 5-15
moderate Orange 16-29
server= red 30+
*/


#include <QApplication>
#include <QFile>
#include <QDataStream>
#include <QBuffer>
#include <cmath>
#include <QSet>

#include <QPrinter>
#include <QPrintDialog>
#include <QPainter>
#include <QMainWindow>

#include "SleepLib/manual_scoring.h"
#include "SleepLib/analysis/session_analysis.h"
#include "mainwindow.h"
#include "statistics.h"
#include "analysispanel.h"
#include "doctorreport.h"
#include "SleepLib/analysis/analysis_service.h"
#include "SleepLib/analysis/oxi_analyzer.h"
#include "pdfpaper.h"
#include <QScopedValueRollback>
#include "cprogressbar.h"
#include "SleepLib/common.h"
#include "version.h"
#include "SleepLib/profiles.h"
#include "SleepLib/performance_timer.h"

#include "speedcheck.h"

extern MainWindow *mainwin;

// HTML components that make up Statistics page and printed report
QString htmlReportHeader = "";      // Page header
QString htmlReportHeaderPrint = ""; // Page header
QString htmlUsage = "";             // CPAP and Oximetry
QString htmlMachineSettings = "";   // Device (formerly Rx) changes
QString htmlMachines = "";          // Devices used in this profile
QString htmlReportFooter = "";      // Page footer

SummaryInfo summaryInfo;
int alternatingModulo = 0;
void  initAlternatingColor() {
    int alternateMode = AppSetting->alternatingColorsCombo();
    if (alternateMode==0) alternatingModulo=3;
    else if (alternateMode==1) alternatingModulo=2;
    else alternatingModulo = 0xffff;
}
QString alternatingColor(int& counter) {
    if (alternatingModulo<=0) {
        initAlternatingColor();
    }
    counter++;
    int offset = counter % alternatingModulo;
    if ( offset == 0) {
        //return "#d0ffd0";       // very lightgreen
        //return "#d8ffd8";       // very lightgreen
        //return "#e0ffe0";       // very lightgreen
        return "#e8ffe8";       // very lightgreen even lighter
        //return "#f0fff0";       // very lightgreen
        //return "#f8fff8";       // very lightgreen
    }
    return "#ffffff";
}

QString resizeHTMLPixmap(QPixmap &pixmap, int width, int height) {
    QByteArray byteArray;
    QBuffer buffer(&byteArray); // use buffer to store pixmap into byteArray
    buffer.open(QIODevice::WriteOnly);
    pixmap.scaled(width, height, Qt::KeepAspectRatio, Qt::SmoothTransformation).save(&buffer, "PNG");
    return QString("<img src='data:image/png;base64,"+byteArray.toBase64()+"' ALT='logo'>");
}

// Decimal hours as hh:mm, rounded to the nearest minute. Truncating showed 7.99 hours
// (07:59.4) as 07:59 and 6.865 hours (06:51.9) as 06:51.
QString formatTime(float time)
{
    const int totalMinutes = qRound(double(time) * 60.0);
    return QString::asprintf("%02i:%02i", totalMinutes / 60, totalMinutes % 60);
}


QDataStream & operator>>(QDataStream & in, RXItem & rx)
{
    in >> rx.start;
    in >> rx.end;
    in >> rx.days;
    in >> rx.ahi;
    in >> rx.rdi;
    in >> rx.hours;

    QString loadername;
    in >> loadername;
    QString serial;
    in >> serial;

    MachineLoader * loader = GetLoader(loadername);
    if (loader) {
        rx.machine = p_profile->lookupMachine(serial, loadername);
    } else {
        qDebug() << "Bad machine object" << loadername << serial << (void*)loader;
        rx.machine = nullptr;
    }

    in >> rx.relief;
    in >> rx.mode;
    in >> rx.pressure;

    QList<QDate> list;
    in >> list;

    rx.dates.clear();
    for (int i=0; i<list.size(); ++i) {
        QDate date = list.at(i);
        rx.dates[date] = p_profile->FindDay(date, MT_CPAP);
    }

    in >> rx.s_count;
    in >> rx.s_sum;

    return in;
}
QDataStream & operator<<(QDataStream & out, const RXItem & rx)
{
    out << rx.start;
    out << rx.end;
    out << rx.days;
    out << rx.ahi;
    out << rx.rdi;
    out << rx.hours;

    out << rx.machine->loaderName();
    out << rx.machine->serial();

    out << rx.relief;
    out << rx.mode;
    out << rx.pressure;
    out << rx.dates.keys();
    out << rx.s_count;
    out << rx.s_sum;

    return out;
}
void Statistics::loadRXChanges()
{
    QString path = p_profile->Get("{" + STR_GEN_DataFolder + "}/RXChanges.cache" );

    // The cache holds mode, relief and pressure as translated text, so one written in
    // another language is deleted here and rebuilt by updateRXChanges() (GitLab #258).
    // A profile with no language recorded yet has its cache deleted once: that cache may
    // have been written before the language was recorded.
    const QString language = pressureUnit() == PU_HPa
            ? AppSetting->language() + QStringLiteral("/hPa")
            : AppSetting->language();
    if ((*p_profile)[STR_PREF_RxCacheLanguage].toString() != language) {
        if (QFile::exists(path) && !QFile::remove(path)) {
            // Not loaded and not recorded, so the next call tries again.
            qWarning() << "Could not delete" << path << "after a language change";
            return;
        }
        qDebug() << "Deleted" << path << "- written in another language than" << language;
        p_profile->Set(STR_PREF_RxCacheLanguage, language);
        return;
    }

    QFile file(path);
    if (!file.open(QFile::ReadOnly)) {
        qDebug() << "Could not open" << path << "for reading, error code" << file.error() << file.errorString();
        return;
    }
    QDataStream in(&file);
    in.setByteOrder(QDataStream::LittleEndian);

    quint32 mag32;
    if (in.version() != QDataStream::Qt_5_0) {
    }

    in >> mag32;

    if (mag32 != magic) {
        return;
    }
    quint16 version;
    in >> version;

    in >> rxitems;

    {   // Bug Fix. during testing, a crash occured due to a null machie value. in saveRxChanges. out << rx.machine->loaderName()
        QList<QDate> toErase;
        for (auto ri = rxitems.begin(); ri != rxitems.end();++ri ) {
            RXItem rxitem = ri.value();
            if (rxitem.machine==nullptr) {
                toErase.append(ri.key());
            }
        }
        for (auto date : toErase) {
            rxitems.remove(date) ;
        }
    }
}

void Statistics::saveRXChanges()
{
    QString path = p_profile->Get("{" + STR_GEN_DataFolder + "}/RXChanges.cache" );
    QFile file(path);
    if (!file.open(QFile::WriteOnly)) {
        qWarning() << "Could not open" << path << "for writing, error code" << file.error() << file.errorString();
        return;
    }
    QDataStream out(&file);
    out.setByteOrder(QDataStream::LittleEndian);
    out.setVersion(QDataStream::Qt_5_0);
    out << magic;
    out << (quint16)0;
    out << rxitems;

}

bool rxAHILessThan(const RXItem * rx1, const RXItem * rx2)
{
    if (p_profile->general->calculateRDI()) {
        return (double(rx1->rdi) / rx1->hours) < (double(rx2->rdi) / rx2->hours);
    }
    return (double(rx1->ahi) / rx1->hours) < (double(rx2->ahi) / rx2->hours);
}

QDate firstGoodDay() {
    QDate first2  = p_profile->FirstGoodDay(MT_CPAP);
    QDate first1  = p_profile->FirstGoodDay(MT_OXIMETER);
    if (!first2.isValid()) return first1;
    if (!first1.isValid()) return first2;
    // The earlier of the two: this is where the Date Range report starts by default, and
    // the later one left out the CPAP nights recorded before the first oximetry night.
    return qMin(first2,first1);
}

QDate lastGoodDay() {
    QDate date1   = p_profile->LastGoodDay(MT_CPAP);
    QDate date2  = p_profile->LastGoodDay(MT_OXIMETER);
    if (date1.isValid() && date2.isValid()) {
        date1 = qMax(date1,date2);
    } else if (date2.isValid() ) {
        date1 = date2;
    } else if (!date1.isValid() ) {
        return QDate();
    }
    // this followng line is to fix the case where date was 8 months  in the future.
    return qMin(date1,QDate::currentDate());
}

void Statistics::adjustRange(QDate& start , QDate& last) {
    PERF_TIMER_SCOPE("Statistics::adjustRange()");
    // this method reduces the size of the available to meet the statistics pages requirements.
    if (reportMode() == STAT_MODE_RANGE) {
        start = qMax(start,reportRangeStart());
        last  = qMin(last ,reportRangeEnd()  );
    } else {
        last  = qMin(last ,reportDate()  );
    }
    start = qMax(start,p_profile->FirstDay());  // need if less than a years samples
    start = qMin(start,last);   // insure start is always less than max. SHould be but???
    summaryInfo.update(start,last);
}

SpeedCheck scUpdate(500); // Keep outside function so we can limit number of log messages
void SummaryInfo::update(QDate earliestDate , QDate latestDate)
{
    PERF_TIMER_SCOPE("Statistics::SummaryInfo::update()");
    if  ( (!latestDate.isValid()) ||  (!earliestDate.isValid()) ) return;
    if  ( (latestDate == last()) &&  (earliestDate == start()) ) return;
    scUpdate.restart(scUpdate.getLimit(), "SummaryInfo::update(" + earliestDate.toString() + " - " + latestDate.toString() + ")");
    clear(earliestDate,latestDate);
    _start = earliestDate;
    _last = latestDate;
    qint64 complianceHours = 3600000.0 * p_profile->cpap->complianceHours();  // conbvert to ms
    totalDays = 1+earliestDate.daysTo(latestDate);
    for (QDate date = latestDate ; date >= earliestDate ; date=date.addDays(-1) ) {
        Day* day = p_profile->GetDay(date);
        if (!day) { daysNoData++; continue;};
        // find basic statistics for a day
        int numDisabled=0;
        qint64 sessLength = 0;
        qint64 dayLength = 0;
        qint64 enabledLength = 0;
        QList<Session *> sessions = day->getSessions(MT_CPAP,true);
        for (auto & sess : sessions) {
            sessLength = sess->length();
            //if (sessLength<0) sessLength=0; // some sessions have negative length. Sould solve this issue
            dayLength += sessLength;
            if (sess->enabled(true)) {
                enabledLength += sessLength;
            } else {
                numDisabled ++;
                totalDurationOfDisabledSessions += sessLength;
                if (maxDurationOfaDisabledsession < sessLength) maxDurationOfaDisabledsession = sessLength;
            }
        }
        // calculate stats for all days
        // calculate if compliance for a day changed.
        if ( complianceHours <= enabledLength ) {
            daysInCompliance ++;
        } else {
            if (complianceHours < dayLength ) {
                numDaysDisabledSessionChangedCompliance++;
            } else {
                daysOutOfCompliance ++;
            }
        }
        // update disabled info for all days
        if ( numDisabled > 0 ) {
            numDisabledsessions += numDisabled;
            numDaysWithDisabledsessions++;
        };
    }
    // convert ms to minutes
    maxDurationOfaDisabledsession/=60000 ;
    totalDurationOfDisabledSessions/=60000 ;
    scUpdate.check();
};

QString SummaryInfo::display(QString typeStr)
{
    int type=typeStr.toInt();
/*
Permissive mode: some sessions are excluded from this report, as follows:
Total disabled sessions: xx, found in yy days.
Duration of longest disabled session: aa minutes, Total duration of all disabled sessions: bb minutes.
+tr("Date: %1 AHI: %2").arg(it.value().toString(Qt::SystemLocaleShortDate)).arg(it.key(), 0, 'f', 2) + "</a><br>";
*/
    switch (type) {
        default :
            return QString();
        case 1:
            return QString(QObject::tr("Permissive Mode"));
        case 2:
            if (numDisabledsessions>0) {
                return QString(QObject::tr("Total disabled sessions: %1, found in %2 days") .arg(numDisabledsessions) .arg(numDaysWithDisabledsessions));
            } else {
                return QString(QObject::tr("Total disabled sessions: %1") .arg(numDisabledsessions) );
            }
        case 3:
            return QString(QObject::tr( "Duration of longest disabled session: %1 minutes, Total duration of all disabled sessions: %2 minutes.")
                .arg(maxDurationOfaDisabledsession, 0, 'f', 1) .arg(totalDurationOfDisabledSessions, 0, 'f', 1));
        case 4:
            return QString(QObject::tr( "The reporting period is %1 days between %2 and %3")
                .arg(1+_start.daysTo(_last))
                .arg(QLocale().toString(_start, MedDateFormat))
                .arg(QLocale().toString(_last, MedDateFormat)));
    }
}

void Statistics::updateRXChanges()
{
    // Set conditional progress bar.
    CProgressBar * progress = new CProgressBar (QObject::tr("Updating Statistics cache"), mainwin, p_profile->daylist.count());

    // Whether to merge adjacent days from different machine objects when they share a brand.
    // When false, behaviour matches the historical rule: same Machine* required.
    const bool combineByBrand = AppSetting->combineSimilarMachines();
    auto sameDevice = [combineByBrand](Machine *a, Machine *b) {
        if (a == nullptr || b == nullptr) return false;
        return combineByBrand ? (a->brand() == b->brand()) : (a == b);
    };

    // Clear loaded rx cache
    rxitems.clear();

    // Read the cache from disk
    loadRXChanges();

    QMap<QDate, Day *>::iterator di;

    QMap<QDate, Day *>::iterator it;
    QMap<QDate, Day *>::iterator it_end = p_profile->daylist.end();

    QMap<QDate, RXItem>::iterator ri;
    QMap<QDate, RXItem>::iterator ri_end = rxitems.end();


    quint64 tmp;

    // Scan through each daylist in ascending date order
    for (it = p_profile->daylist.begin(); it != it_end; ++it) {
        const QDate & date = it.key();
        Day * day = it.value();

        progress->add (1);          // Increment progress bar

        Machine * mach = day->machine(MT_CPAP);
        if (mach == nullptr)
            continue;

        if (day->first() == 0) {  // Ignore invalid dates
            continue;
        }

        bool fnd = false;


        // Scan through pre-existing rxitems list and see if this day is already there.
        ri_end = rxitems.end();
        for (ri = rxitems.begin(); ri != ri_end; ++ri) {
            RXItem & rx = ri.value();

            // Is it date between this rxitems entry date range?
            if ((date >= rx.start) && (date <= rx.end)) {

                if (rx.dates.contains(date)) {
                    // Already there, abort.
                    fnd = true;
                    break;
                }

                // First up, check if fits in date range, but isn't loaded for some reason

                // Need summaries for this, so load them if not present.
                day->OpenSummary();

                // Get list of Event Flags used in this day
                QList<ChannelID> flags = day->getSortedMachineChannels(MT_CPAP, schema::FLAG | schema::MINOR_FLAG | schema::SPAN);

                // Generate the pressure/mode/relief strings
                QString relief = day->getPressureRelief();
                QString mode = day->getCPAPModeStr();
                QString pressure = day->getPressureSettings();

                // Do this days settings match this rx cache entry?
                if ((rx.relief == relief) && (rx.mode == mode) && (rx.pressure == pressure) && sameDevice(rx.machine, mach)) {

                    // Update rx cache summaries for each event flag
                    for (int i=0; i < flags.size(); i++) {
                        ChannelID code  = flags.at(i);
                        rx.s_count[code] += day->count(code);
                        rx.s_sum[code] += day->sum(code);
                    }

                    // Update AHI/RDI/Time counts
                    tmp = day->count(AllAhiChannels);
                    rx.ahi += tmp;
                    rx.rdi += tmp + day->count(CPAP_RERA);
                    rx.hours += day->hours(MT_CPAP);

                    // Add this date to RX cache
                    rx.dates[date] = day;
                    rx.days = rx.dates.size();

                    // and we are done
                    fnd = true;
                    break;
                } else {
                    // In this case, the day is within the rx date range, but settings doesn't match the others
                    // So we need to split the rx cache record and insert the new record as it's own.

                    RXItem rx1, rx2;

                    // So first create the new cache entry for current day we are looking at.
                    rx1.start = date;
                    rx1.end = date;
                    rx1.days = 1;

                    // Only this days AHI/RDI counts
                    tmp = day->count(AllAhiChannels);
                    rx1.ahi = tmp;
                    rx1.rdi = tmp + day->count(CPAP_RERA);

                    // Sum and count event flags for this day
                    for (int i=0; i < flags.size(); i++) {
                        ChannelID code  = flags.at(i);
                        rx1.s_count[code] = day->count(code);
                        rx1.s_sum[code] = day->sum(code);
                    }

                    //The rest of this cache record for this day
                    rx1.hours = day->hours(MT_CPAP);
                    rx1.relief = relief;
                    rx1.mode = mode;
                    rx1.pressure = pressure;
                    rx1.machine = mach;
                    rx1.dates[date] = day;

                    // rx1 is inserted after the split below: inserting it here would
                    // overwrite rx itself when rx starts on this date (GitLab #447).

                    // Now we need to split the old rx into two,
                    // and recalculate everything before and after today

                    // Copy the old rx.dates, which contains the list of Day records
                    QMap<QDate, Day *> datecopy = rx.dates;

                    // now zap it so we can start fresh
                    rx.dates.clear();

                    rx2.end = rx2.start = rx.end;
                    rx.end = rx.start;

                    // Zonk the summary data, as it needs redoing
                    rx2.ahi = 0;
                    rx2.rdi = 0;
                    rx2.hours = 0;
                    rx.ahi = 0;
                    rx.rdi = 0;
                    rx.hours = 0;
                    rx.s_count.clear();
                    rx2.s_count.clear();
                    rx.s_sum.clear();
                    rx2.s_sum.clear();

                    // Now go through day list and recalculate according to split
                    for (di = datecopy.begin(); di != datecopy.end(); ++di) {

                        // The cache can name dates that no longer have a CPAP day (sessions
                        // purged or moved to another day since it was written): leave them out
                        // rather than dereference the missing day (GitLab #447).
                        Day * dy = p_profile->GetDay(di.key(), MT_CPAP);
                        if (dy == nullptr)
                            continue;

                        // Split everything before date
                        if (di.key() < date) {
                            rx.dates[di.key()] = dy;

                            // Update AHI/RDI counts
                            tmp = dy->count(AllAhiChannels);
                            rx.ahi += tmp;
                            rx.rdi += tmp + dy->count(CPAP_RERA);

                            // Get Event Flags list
                            QList<ChannelID> flags2 = dy->getSortedMachineChannels(MT_CPAP, schema::FLAG | schema::MINOR_FLAG | schema::SPAN);

                            // Update flags counts and sums
                            for (int i=0; i < flags2.size(); i++) {
                                ChannelID code  = flags2.at(i);
                                rx.s_count[code] += dy->count(code);
                                rx.s_sum[code] += dy->sum(code);
                            }

                            // Update time sum
                            rx.hours += dy->hours(MT_CPAP);

                            // Update the last date of this cache entry
                            // (Max here should be unnessary, this should be sequential because we are processing a QMap.)
                            rx.end = di.key(); //qMax(di.key(), rx.end);
                        }

                        // Split everything after date
                        if (di.key() > date) {
                            rx2.dates[di.key()] = dy;

                            // Update AHI/RDI counts
                            tmp = dy->count(AllAhiChannels);
                            rx2.ahi += tmp;
                            rx2.rdi += tmp + dy->count(CPAP_RERA);

                            // Get Event Flags list
                            QList<ChannelID> flags2 = dy->getSortedMachineChannels(MT_CPAP, schema::FLAG | schema::MINOR_FLAG | schema::SPAN);

                            // Update flags counts and sums
                            for (int i=0; i < flags2.size(); i++) {
                                ChannelID code  = flags2.at(i);
                                rx2.s_count[code] += dy->count(code);
                                rx2.s_sum[code] += dy->sum(code);
                            }

                            // Update time sum
                            rx2.hours += dy->hours(MT_CPAP);

                            // Update start and end
                            //rx2.end = qMax(di.key(), rx2.end); // don't need to do this, the end won't change from what the old one was.

                            // technically only need to capture the first??
                            rx2.start = qMin(di.key(), rx2.start);
                        }
                    }

                    // Set rx records day counts
                    rx.days = rx.dates.size();
                    rx2.days = rx2.dates.size();

                    // Copy the pressure/mode/etc settings, because they haven't changed.
                    rx2.pressure = rx.pressure;
                    rx2.mode = rx.mode;
                    rx2.relief = rx.relief;
                    rx2.machine = rx.machine;

                    // A part left with no days (all its dates on one side of this one, or
                    // gone from the profile) is dropped rather than kept as an empty record
                    // with zero hours. ri is not used after this, as the loop ends below.
                    if (rx.dates.isEmpty())
                        rxitems.erase(ri);

                    // Insert this day's record, then the part after it
                    rxitems.insert(date, rx1);
                    if (!rx2.dates.isEmpty())
                        rxitems.insert(rx2.start, rx2);
                    fnd = true;

                    break;
                }
            }
        }

        if (fnd) continue; // already in rx list, move onto the next daylist entry

        // So in this condition, daylist isn't in rx cache, and doesn't match date range of any previous rx cache entry.


        // Need to bring in summaries for this
        day->OpenSummary();

        // Get Event flags list
        QList<ChannelID> flags3 = day->getSortedMachineChannels(MT_CPAP, schema::FLAG | schema::MINOR_FLAG | schema::SPAN);

        // Generate pressure/mode/`strings
        QString relief = day->getPressureRelief();
        QString mode = day->getCPAPModeStr();
        QString pressure = day->getPressureSettings();

        // Now scan the rxcache to find the most previous entry, and the right place to insert

        QMap<QDate, RXItem>::iterator lastri = rxitems.end();

        for (ri = rxitems.begin(); ri != ri_end; ++ri) {

            // break after any date newer
            if (ri.key() > date)
                break;

            // Keep this.. we need the last one.
            lastri = ri;
        }

        // lastri should no be the last entry before this date, or the end
        if (lastri != rxitems.end()) {
            RXItem & rx = lastri.value();

            // Does it match here?
            if ((rx.relief == relief) && (rx.mode == mode) && (rx.pressure == pressure) && sameDevice(rx.machine, mach) ) {

                // Update AHI/RDI
                tmp = day->count(AllAhiChannels);
                rx.ahi += tmp;
                rx.rdi += tmp + day->count(CPAP_RERA);

                // Update event flags
                for (int i=0; i < flags3.size(); i++) {
                    ChannelID code  = flags3.at(i);
                    rx.s_count[code] += day->count(code);
                    rx.s_sum[code] += day->sum(code);
                }

                // Update hours
                rx.hours += day->hours(MT_CPAP);

                // Add day to this RX Cache
                rx.dates[date] = day;
                rx.end = date;
                rx.days = rx.dates.size();

                fnd = true;
            }
        }

        if (!fnd) {
            // Okay, couldn't find a match, create a new rx cache record for this day.

            RXItem rx;
            rx.start = date;
            rx.end = date;
            rx.days = 1;

            // Set AHI/RDI for just this day
            tmp = day->count(AllAhiChannels);
            rx.ahi = tmp;
            rx.rdi = tmp + day->count(CPAP_RERA);

            // Set counts and sums for this day
            for (int i=0; i < flags3.size(); i++) {
                ChannelID code  = flags3.at(i);
                rx.s_count[code] = day->count(code);
                rx.s_sum[code] = day->sum(code);
            }

            rx.hours = day->hours(MT_CPAP);   // CPAP hours only, as in the other branches

            // Store settings, etc..
            rx.relief = relief;
            rx.mode = mode;
            rx.pressure = pressure;
            rx.machine = mach;

            // add this day to this rx record
            rx.dates.insert(date, day);

            // And insert into rx record into the rx cache
            rxitems.insert(date, rx);
        }
    }
    // Store RX cache to disk
    saveRXChanges();

    // Now do the setup for the best worst
    QList<RXItem *> list;
    ri_end = rxitems.end();

    for (ri = rxitems.begin(); ri != ri_end; ++ri) {
        list.append(&ri.value());
    }

    std::sort(list.begin(), list.end(), rxAHILessThan);

    // Close the progress bar
    progress->close();
    delete progress;
}

EventDataType calcAHI(QDate start, QDate end); //forward declareation
static bool anyMechanismDays(QDate start, QDate end); // forward declaration

EventDataType MEDIAN_NULL = std::numeric_limits<double>::infinity();

EventDataType getHours(Day* day) {return day->hours(MT_CPAP); };
EventDataType getAHI(Day*   day) {QDate date=day->date(); return calcAHI(date,date); };

typedef EventDataType (*DAY_VALUE)(Day*) ;

EventDataType calcMedian(QDate start, QDate end,  DAY_VALUE funct )
{
        QList<Day*>list = p_profile->getDays(MT_CPAP,start,end);
        QVector<EventDataType> vec; vec.clear();
        for (Day* day:list) vec.push_back(funct(day));
        int len = vec.size();
        if (len==0) return MEDIAN_NULL;
        int mediaOffset = len/2;
        auto be = vec.begin();
        auto me = be+mediaOffset ;
        auto en = vec.end();
        EventDataType median;
        if ((len&1)==0) {
            // have an even number of sample to find median. must take average of two.
            auto me0 = me-1;
            nth_element(be ,me0, en);
            EventDataType median0 = vec[mediaOffset-1];

            nth_element(be ,me, en);
            median = (median0+vec[mediaOffset])/2;
        } else {
            // Odd then there will be a unique number that is truely the median
            nth_element(be ,me, en);
            median = vec[mediaOffset];
        }
        return median;
}


// Statistics constructor is responsible for creating list of rows that will on the Statistics page
// and skeletons of column 1 text that correspond to each calculation type.
// Actual column 1 text is combination of skeleton for the row's calculation time and the text of the row.
// Also creates "device" names for device types.
Statistics::Statistics(QObject *parent) :
    QObject(parent)
{
    rows.push_back(StatisticsRow(tr("CPAP Statistics"), SC_HEADING, MT_CPAP));
    if (!p_profile->cpap->clinicalMode()) {
        rows.push_back(StatisticsRow("1",SC_WARNING ,MT_CPAP));
        rows.push_back(StatisticsRow("2",SC_WARNING,MT_CPAP));
        if (summaryInfo.size()>0)
        {   // this row display detailed information about disabled sessions.
            rows.push_back(StatisticsRow("3",SC_WARNING,MT_CPAP));
        }
    }
    // this row display the reporting period. It is required for the Monthlt reports .
    // but is also included for Standard and data range
    rows.push_back(StatisticsRow("4",SC_MESSAGE , MT_CPAP));

    rows.push_back(StatisticsRow("", SC_DAYS_HEADER, MT_CPAP));
    rows.push_back(StatisticsRow("", SC_COLUMNHEADERS, MT_CPAP));
    rows.push_back(StatisticsRow(tr("CPAP Usage"),  SC_SUBHEADING, MT_CPAP));

    rows.push_back(StatisticsRow(tr("Total Days"), SC_TOTAL_DAYS ,    MT_CPAP));
    rows.push_back(StatisticsRow(tr("Used Days"), SC_DAYS_W_DATA ,    MT_CPAP));

    rows.push_back(StatisticsRow(tr("Days Not Used"), SC_DAYS_WO_DATA ,    MT_CPAP));
    rows.push_back(StatisticsRow(tr("Used Days %1%2 hrs/day"), SC_DAYS_GE_COMPLIANCE_HOURS ,    MT_CPAP));
    rows.push_back(StatisticsRow(tr("Used Days %1%2 hrs/day"), SC_DAYS_LT_COMPLAINCE_HOURS ,    MT_CPAP));

    rows.push_back(StatisticsRow(tr("Percent Total Days %1%2 hrs/day"), SC_TOTAL_DAYS_PERCENT ,    MT_CPAP));
    rows.push_back(StatisticsRow(tr("Percent Used Days %1%2 hrs/day"), SC_USED_DAY_PERCENT ,    MT_CPAP));

    rows.push_back(StatisticsRow(tr("Average Hours per Night"),      SC_HOURS,     MT_CPAP));
    rows.push_back(StatisticsRow(tr("Median Hours per Night"),      SC_MEDIAN_HOURS ,     MT_CPAP));

    rows.push_back(StatisticsRow(tr("Therapy Efficacy"),  SC_SUBHEADING, MT_CPAP));
    rows.push_back(StatisticsRow("AHI",        SC_AHI_RDI,     MT_CPAP));
    if (p_profile->general->calculateRDI()) {
        // then RDI will be displayed instead of AHI everywhere.
        // so to see AHI a new row must be added.
        rows.push_back(StatisticsRow(STR_TR_AHI ,        SC_AHI_ONLY ,     MT_CPAP));
    }
    rows.push_back(StatisticsRow(tr("AHI Median"),  SC_MEDIAN_AHI,MT_CPAP));
    // OAHI/CAHI rows exist only when some device in the profile splits hypopneas by
    // mechanism; a period that mixes such a device with another shows "-" instead
    // (see StatisticsRow::value). GitLab #261.
    if (anyMechanismDays(p_profile->FirstDay(MT_CPAP), p_profile->LastDay(MT_CPAP))) {
        rows.push_back(StatisticsRow(STR_TR_OAHI, SC_OAHI, MT_CPAP));
        rows.push_back(StatisticsRow(STR_TR_CAHI, SC_CAHI, MT_CPAP));
    }
    rows.push_back(StatisticsRow("AllApnea",   SC_CPH,     MT_CPAP));
    rows.push_back(StatisticsRow("Obstructive",   SC_CPH,     MT_CPAP));
    rows.push_back(StatisticsRow("Hypopnea",   SC_CPH,     MT_CPAP));
    rows.push_back(StatisticsRow("ObstructiveHypopnea",   SC_CPH,     MT_CPAP));
    rows.push_back(StatisticsRow("CentralHypopnea",   SC_CPH,     MT_CPAP));
    rows.push_back(StatisticsRow("Apnea",   SC_CPH,     MT_CPAP));
    rows.push_back(StatisticsRow("ClearAirway",   SC_CPH,     MT_CPAP));
    rows.push_back(StatisticsRow("RERA",       SC_CPH,     MT_CPAP));
    rows.push_back(StatisticsRow("FlowLimit",  SC_CPH,     MT_CPAP));
    rows.push_back(StatisticsRow("FLG",  SC_90P,     MT_CPAP));
    rows.push_back(StatisticsRow("SensAwake",       SC_CPH,     MT_CPAP));
    rows.push_back(StatisticsRow("CSR", SC_SPH, MT_CPAP));

    // Other Statistics — suppressed entirely in Clinical mode or when no row has data.
    // As more rows are added to this section, extend the hasOtherStats check below.
    if (!p_profile->cpap->clinicalMode()) {
        bool hasOtherStats = false;
        if (p_profile->cpap->userEventFlagging()) {
            ChannelID uf1id = schema::channel["UserFlag1"].id();
            ChannelID uf2id = schema::channel["UserFlag2"].id();
            if ((uf1id != NoChannel && p_profile->channelAvailable(uf1id)) ||
                (uf2id != NoChannel && p_profile->channelAvailable(uf2id)))
                hasOtherStats = true;
        }
#if defined(STEADY_BREATHING)
        if (p_profile->cpap->steadyBreathing() != SB_OFF) {
            ChannelID sbid = schema::channel["SteadyBreathing"].id();
            if (sbid != NoChannel && p_profile->channelAvailable(sbid))
                hasOtherStats = true;
        }
#endif
        if (hasOtherStats) {
            rows.push_back(StatisticsRow(tr("Other Statistics"), SC_SUBHEADING, MT_CPAP));
            if (p_profile->cpap->userEventFlagging()) {
                rows.push_back(StatisticsRow("UserFlag1",   SC_CPH,     MT_CPAP));
                rows.push_back(StatisticsRow("UserFlag2",   SC_CPH,     MT_CPAP));
            }
#if defined(STEADY_BREATHING)
            if (p_profile->cpap->steadyBreathing() != SB_OFF)
                rows.push_back(StatisticsRow("SteadyBreathing", SC_WAVG, MT_CPAP));
#endif
        }
    }

    rows.push_back(StatisticsRow(tr("Leak Statistics"),  SC_SUBHEADING, MT_CPAP));
    rows.push_back(StatisticsRow("Leak",       SC_WAVG,    MT_CPAP));
    rows.push_back(StatisticsRow("Leak",       SC_90P,     MT_CPAP));
    rows.push_back(StatisticsRow("Leak",       SC_ABOVE,   MT_CPAP));

    rows.push_back(StatisticsRow(tr("Pressure Statistics"),  SC_SUBHEADING, MT_CPAP));
    rows.push_back(StatisticsRow("Pressure",   SC_WAVG,    MT_CPAP));
    rows.push_back(StatisticsRow("Pressure",   SC_MIN,     MT_CPAP));
    rows.push_back(StatisticsRow("Pressure",   SC_MAX,     MT_CPAP));
    rows.push_back(StatisticsRow("Pressure",   SC_90P,     MT_CPAP));
    rows.push_back(StatisticsRow("PressureSet",   SC_WAVG,    MT_CPAP));
    rows.push_back(StatisticsRow("PressureSet",   SC_MIN,     MT_CPAP));
    rows.push_back(StatisticsRow("PressureSet",   SC_MAX,     MT_CPAP));
    rows.push_back(StatisticsRow("PressureSet",   SC_90P,     MT_CPAP));
    rows.push_back(StatisticsRow("EPAP",       SC_WAVG,    MT_CPAP));
    rows.push_back(StatisticsRow("EPAP",       SC_MIN,     MT_CPAP));
    rows.push_back(StatisticsRow("EPAP",       SC_MAX,     MT_CPAP));
    rows.push_back(StatisticsRow("EPAPSet",       SC_WAVG,    MT_CPAP));
    rows.push_back(StatisticsRow("EPAPSet",       SC_MIN,     MT_CPAP));
    rows.push_back(StatisticsRow("EPAPSet",       SC_MAX,     MT_CPAP));
    rows.push_back(StatisticsRow("IPAP",       SC_WAVG,    MT_CPAP));
    rows.push_back(StatisticsRow("IPAP",       SC_90P,     MT_CPAP));
    rows.push_back(StatisticsRow("IPAP",       SC_MIN,     MT_CPAP));
    rows.push_back(StatisticsRow("IPAP",       SC_MAX,     MT_CPAP));
    rows.push_back(StatisticsRow("IPAPSet",       SC_WAVG,    MT_CPAP));
    rows.push_back(StatisticsRow("IPAPSet",       SC_90P,     MT_CPAP));
    rows.push_back(StatisticsRow("IPAPSet",       SC_MIN,     MT_CPAP));
    rows.push_back(StatisticsRow("IPAPSet",       SC_MAX,     MT_CPAP));

    rows.push_back(StatisticsRow("", SC_SPACE, MT_OXIMETER));         // Just adds some space
    rows.push_back(StatisticsRow(tr("Oximeter Statistics"), SC_HEADING, MT_OXIMETER));
    rows.push_back(StatisticsRow("",           SC_DAYS_HEADER,    MT_OXIMETER));
    rows.push_back(StatisticsRow("",           SC_COLUMNHEADERS, MT_OXIMETER));

    rows.push_back(StatisticsRow(tr("Oximeter Usage"),  SC_SUBHEADING, MT_CPAP));
    rows.push_back(StatisticsRow(tr("Total Days"), SC_TOTAL_DAYS ,    MT_OXIMETER));
    rows.push_back(StatisticsRow(tr("Used Days"), SC_DAYS_W_DATA ,    MT_OXIMETER));
    rows.push_back(StatisticsRow(tr("Days Not Used"), SC_DAYS_WO_DATA ,    MT_OXIMETER));
    rows.push_back(StatisticsRow(tr("Blood Oxygen Saturation"),  SC_SUBHEADING, MT_CPAP));
    rows.push_back(StatisticsRow("SPO2",       SC_WAVG,     MT_OXIMETER));
    rows.push_back(StatisticsRow("SPO2",       SC_MIN,     MT_OXIMETER));
    rows.push_back(StatisticsRow("SPO2Drop",   SC_CPH,     MT_OXIMETER));
    rows.push_back(StatisticsRow("SPO2Drop",   SC_SPH,     MT_OXIMETER));
    rows.push_back(StatisticsRow(tr("Pulse Rate"),  SC_SUBHEADING, MT_CPAP));
    rows.push_back(StatisticsRow("Pulse",      SC_WAVG,     MT_OXIMETER));
    rows.push_back(StatisticsRow("Pulse",      SC_MIN,     MT_OXIMETER));
    rows.push_back(StatisticsRow("Pulse",      SC_MAX,     MT_OXIMETER));
    rows.push_back(StatisticsRow("PulseChange",   SC_CPH,     MT_OXIMETER));

    // These are for formatting the headers for the first column
    int percentile=trunc(p_profile->general->prefCalcPercentile());                    // Pholynyk, 10Mar2016
    char perCentStr[20];
    snprintf(perCentStr, 20, "%d%% %%1", percentile);          //
    calcnames[SC_UNDEFINED] = "";
    calcnames[SC_MEDIAN] = tr("%1 Median");
    calcnames[SC_AVG] = tr("Average %1");
    calcnames[SC_WAVG] = tr("Average %1");
    calcnames[SC_90P] = tr(perCentStr); // this gets converted to whatever the upper percentile is set to
    calcnames[SC_MIN] = tr("Min %1");
    calcnames[SC_MAX] = tr("Max %1");
    calcnames[SC_CPH] = tr("%1 Index");
    calcnames[SC_SPH] = tr("% of time in %1");
    calcnames[SC_ABOVE] = tr("% of time above %1 threshold");
    calcnames[SC_BELOW] = tr("% of time below %1 threshold");

    machinenames[MT_UNKNOWN] = STR_TR_Unknown;
    machinenames[MT_CPAP] = STR_TR_CPAP;
    machinenames[MT_OXIMETER] = STR_TR_Oximetry;
    machinenames[MT_SLEEPSTAGE] = STR_TR_SleepStage;
//        { MT_JOURNAL, STR_TR_Journal },
//        { MT_POSITION, STR_TR_Position },

}

// Get the user information block for displaying at top of page
QString Statistics::getUserInfo () {
    if (!(m_report ? m_report->sections.personalData : AppSetting->showPersonalData()))
        return "";

    QString address = p_profile->user->address();
    address.replace("\n", "<br>");

    QString userinfo = "";

    if (!p_profile->user->firstName().isEmpty()) {
        userinfo = tr("Name: %1, %2").arg(p_profile->user->lastName()).arg(p_profile->user->firstName()) + "<br>";
        if (!p_profile->user->DOB().isNull()) {
            userinfo += tr("DOB: %1").arg(QLocale().toString(p_profile->user->DOB(), MedDateFormat)) + "<br>";
        }
        if (!p_profile->user->phone().isEmpty()) {
            userinfo += tr("Phone: %1").arg(p_profile->user->phone()) + "<br>";
        }
        if (!p_profile->user->email().isEmpty()) {
            userinfo += tr("Email: %1").arg(p_profile->user->email()) + "<br><br>";
        }
        if (!p_profile->user->address().isEmpty()) {
            userinfo +=  tr("Address:")+"<br>"+address;
        }
    }

    while (userinfo.length() > 0 && userinfo.endsWith("<br>"))  // Strip trailing newlines
        userinfo = userinfo.mid(0, userinfo.length()-4);

    return userinfo;
}

const QString table_width = "width='100%'";
// Create the page header in HTML.  Includes everything from <head> through <body>
QString Statistics::generateHeader(bool onScreen)
{
    QString html = QString("<html><head>");
            html += "<font size='+0'>";
    html += "<title>Oscar Statistics Report</title>";
    html += "<style type='text/css'>";

    if (onScreen) {
        html += "p,a,td,body { font-family: '" + QApplication::font().family() + "'; }"
                "p,a,td,body { font-size: " + QString::number(QApplication::font().pointSize() + 2) + "px; }"
                "body { line-height: 0.95; }";
    } else {
        html += "p,a,td,body { font-family: 'Helvetica'; }";
//                "p,a,td,body { font-size: 10px; }";
    }
    html += "table.curved {"  // Borders not supported without webkit
//            "border: 1px solid gray;"
//            "border-radius:10px;"
//            "-moz-border-radius:10px;"
//            "-webkit-border-radius:10px;"
//            "page-break-after:auto;"
//            "-fs-table-paginate: paginate;"
            "}"

            "tr.datarow:nth-child(even) {"
            "background-color: #f8f8f8;"
            "}"
            "table { page-break-after:auto; -fs-table-paginate: paginate; }"
            "tr    { page-break-inside:avoid; page-break-after:auto }"
            "td    { page-break-inside:avoid; page-break-after:auto }"
            "thead { display:table-header-group; }"
            "tfoot { display:table-footer-group; }"

            "</style>"

            "<link rel='stylesheet' type='text/css' href='qrc:/docs/tooltips.css' >"

            "<script type='text/javascript'>"
            "function ChangeColor(tableRow, highLight)"
            "{ tableRow.style.backgroundColor = highLight; }"
            "function Go(url) { throw(url); }"
            "</script>"

    "</head>"

    "<body>"; //leftmargin=0 topmargin=5 rightmargin=0>";

    QPixmap logoPixmap(":/icons/logo-lg.png");

 //       html += "<div align=center><table class=curved width='100%'>"
    html += "<div align=center>"
                "<font size='+0'>"
            "<table class=curved " + table_width + ">"
            "<tr>"
                "<td align='left' valign='middle'>" + getUserInfo() + "</td>"
                "<td align='right' valign='middle' width='200'>"
                    "<font size='+2'>" + STR_TR_OSCAR + "&nbsp;&nbsp;&nbsp;</font><br>"
                    "<font size='+1'>" + QObject::tr("Usage Statistics") + "&nbsp;&nbsp;&nbsp;</font>"
                "</td>"
                "<td align='right' valign='middle' width='110'>" + resizeHTMLPixmap(logoPixmap,80,80)+"&nbsp;&nbsp;&nbsp;<br>"
                "</td>"
            "</tr>"
            "</table>"
            "</div>";

    return html;
}

// HTML for page footer
QString Statistics::generateFooter(bool showinfo)
{
    QString html;

    if (showinfo) {
        html += "<hr><div align=center><font size='-1'><i>";
            html += "<font size='+0'>";
        QDateTime timestamp = QDateTime::currentDateTime();
        html += tr("This report was prepared on %1 by OSCAR %2").arg(QLocale().toString(timestamp, MedDateFormat + " hh:mm"))
                                                                     .arg(getVersion())
                + "<br>"
                + tr("OSCAR is free open-source CPAP report software");
        html += "</i></font></div>";
    }

    html += "</body></html>";
    return html;
}

/*
bool isRERAenabled()
{
 return p_profile->general->calculateRDI() || (p_profile->calcCount(CPAP_RERA, MT_CPAP, start, end)) ;

}
*/

// Calculate AHI or RDI for a period as total # of events / total hours used
// Add RERA if calculating RDI instead of just AHI
enum class RDI_MODE {RM_RDI=1,RM_AHI=0};

static EventDataType scoredIndex(QDate start, QDate end, ChannelID group, bool rera)
{
    if (!start.isValid()) start = p_profile->LastGoodDay(MT_CPAP);
    if (!end.isValid()) end = p_profile->LastGoodDay(MT_CPAP);
    double events = 0, hours = 0;
    for (QDate date = start; date.isValid() && date <= end; date = date.addDays(1)) {
        Day *day = p_profile->GetGoodDay(date, MT_CPAP);
        if (!day) continue;
        hours += day->scoredHours();
        events += day->scoredCount(group);
        if (rera) events += day->scoredCount(CPAP_RERA);
    }
    return hours > 0 ? events / hours : 0;
}

EventDataType calcAHIorRDI(QDate start, QDate end, RDI_MODE mode)
{
    return scoredIndex(start, end, AllAhiChannels, mode == RDI_MODE::RM_RDI);
}

EventDataType calcAHI(QDate start, QDate end) {
  return calcAHIorRDI(start,end,p_profile->general->calculateRDI()?RDI_MODE::RM_RDI:RDI_MODE::RM_AHI);
}

// Index over one bucket of the AHI channels, as total # of events / total hours used.
// RERA is never included: an arousal is neither obstructive nor central, so unlike
// calcAHIorRDI() these do not vary with the RDI preference. calcOAHI + calcCAHI == AHI.
static EventDataType calcOAHI(QDate start, QDate end) {
    return scoredIndex(start, end, AllOahiChannels, false);
}

static EventDataType calcCAHI(QDate start, QDate end) {
    return scoredIndex(start, end, AllCahiChannels, false);
}

// How many CPAP days in [start, end] belong to a device that splits hypopneas by
// mechanism, and how many CPAP days there are at all. OAHI/CAHI are shown for a period
// only when the two are equal: mixing a capable device's days with another device's
// would either restate AHI or break OAHI + CAHI == AHI for that column (GitLab #261).
static void mechanismDays(QDate start, QDate end, int & capable, int & total)
{
    capable = 0;
    total = 0;
    // A profile with no CPAP days — a newly created one, or one whose data has been purged —
    // gives invalid dates here. QDate().addDays(1) is still invalid and an invalid date
    // compares equal to another (both carry julian day 0), so the loop below would spin
    // forever instead of ending. GitLab #297.
    if (!start.isValid() || !end.isValid()) return;
    for (QDate date = start; date <= end; date = date.addDays(1)) {
        Day * day = p_profile->GetGoodDay(date, MT_CPAP);
        if (!day) continue;
        Machine * mach = day->machine(MT_CPAP);
        total++;
        if (mach && mach->reportsHypopneaMechanism()) capable++;
    }
}

// True if any CPAP day in [start, end] belongs to a device that splits hypopneas.
static bool anyMechanismDays(QDate start, QDate end)
{
    int capable, total;
    mechanismDays(start, end, capable, total);
    return capable > 0;
}

// Calculate flow limits per hour
EventDataType calcFL(QDate start, QDate end)
{
    EventDataType val = (p_profile->calcCount(CPAP_FlowLimit, MT_CPAP, start, end));
    EventDataType hours = p_profile->calcHours(MT_CPAP, start, end);

    if (hours > 0) {
        val /= hours;
    } else {
        val = 0;
    }

    return val;
}

// Calculate ...(what are these?)
EventDataType calcSA(QDate start, QDate end)
{
    EventDataType val = (p_profile->calcCount(CPAP_SensAwake, MT_CPAP, start, end));
    EventDataType hours = p_profile->calcHours(MT_CPAP, start, end);

    if (hours > 0) {
        val /= hours;
    } else {
        val = 0;
    }

    return val;
}

// Structure for recording Prescription Changes (now called Device Settings Changes)
struct RXChange {
    RXChange() { machine = nullptr; }
    RXChange(const RXChange &copy) {
        first = copy.first;
        last = copy.last;
        days = copy.days;
        ahi = copy.ahi;
        fl = copy.fl;
        mode = copy.mode;
        min = copy.min;
        max = copy.max;
        ps = copy.ps;
        pshi = copy.pshi;
        maxipap = copy.maxipap;
        machine = copy.machine;
        per1 = copy.per1;
        per2 = copy.per2;
        weighted = copy.weighted;
        pressure_string = copy.pressure_string;
        pr_relief_string = copy.pr_relief_string;
    }
    QDate first;
    QDate last;
    int days;
    EventDataType ahi;
    EventDataType fl;
    CPAPMode mode;
    QString pressure_string;
    QString pr_relief_string;
    EventDataType min;
    EventDataType max;
    EventDataType ps;
    EventDataType pshi;
    EventDataType maxipap;
    EventDataType per1;
    EventDataType per2;
    EventDataType weighted;
    Machine *machine;
};

struct UsageData {
    UsageData() { ahi = 0; hours = 0; }
    UsageData(QDate d, EventDataType v, EventDataType h) { date = d; ahi = v; hours = h; }
    UsageData(const UsageData &copy) { date = copy.date; ahi = copy.ahi; hours = copy.hours; }
    QDate date;
    EventDataType ahi;
    EventDataType hours;
};

bool operator <(const UsageData &c1, const UsageData &c2)
{
    if (c1.ahi < c2.ahi) {
        return true;
    }

    if ((c1.ahi == c2.ahi) && (c1.date > c2.date)) { return true; }

    return false;
}

struct Period {
    Period() {
    }
    Period(QDate start, QDate end, QString header) {
        this->start = start;
        this->end = end;
        this->header = header;
    }
    Period(const Period & copy) {
        start=copy.start;
        end=copy.end;
        header=copy.header;
    }
    Period(QDate first,QDate last,bool& finished, int advance , bool month,QString name, int mode) {
        if (finished) return;
        // adds date range to header.
        // replaces the following
        QDate next;
        if (month) {
            // note add days or addmonths returns the start of the next day or the next month.
            // must shorten one day for Month.
            next = last.addMonths(advance).addDays(+1);
        } else {
            next = last.addDays(advance);
        };
        if (next<=first) {
            if ( (next<first) && (mode == STAT_MODE_RANGE) ){
                name = QObject::tr("Everything");
            }
            finished = true;
            next = first;
        }
        name = name + "<br>"  + next.toString(QLocale::system().dateFormat(QLocale::ShortFormat)) ;
        if (advance!=0) {
            name =  name + " - "  +  last.toString(QLocale::system().dateFormat(QLocale::ShortFormat));
        };
        this->header = name;
        this->start = next ;
        this->end = last ;
    }
    Period& operator=(const Period&) = default;
    ~Period() {};
    QDate start;
    QDate end;
    QString header;
};

const QString warning_color="#ffffff";
const QString heading_color="#ffffff";
const QString subheading_color="#e0e0e0";
//const int rxthresh = 5;

// Sort devices by first day of use
bool machineCompareFirstDay(Machine* left, Machine *right) {
  return left->FirstDay() > right->FirstDay();
}


QString Statistics::GenerateMachineList()
{
    QList<Machine *> cpap_machines = p_profile->GetMachines(MT_CPAP);
    QList<Machine *> oximeters = p_profile->GetMachines(MT_OXIMETER);
    QList<Machine *> mach;

    std::sort(cpap_machines.begin(), cpap_machines.end(), machineCompareFirstDay);
    std::sort(oximeters.begin(), oximeters.end(), machineCompareFirstDay);

    mach.append(cpap_machines);
    mach.append(oximeters);


    QString html;
    if (mach.size() > 0) {
        html += "<div align=center><br>";
            html += "<font size='+0'>";

        html += QString("<table class=curved style='page-break-before:auto' "+table_width+">");

        html += "<thead>";
        html += "<tr bgcolor='"+heading_color+"'><th colspan=7 align=center><font size='+2'>" + tr("Device Information") + "</font></th></tr>";

        html += QString("<tr><td><b>%1</b></td><td><b>%2</b></td><td><b>%3</b></td><td><b>%4</b></td><td><b>%5</b></td></tr>")
                .arg(STR_TR_Brand)
                .arg(STR_TR_Model)
                .arg(STR_TR_Serial)
                .arg(tr("First Use"))
                .arg(tr("Last Use"));

        html += "</thead>";

        Machine *m;

        for (int i = 0; i < mach.size(); i++) {
            m = mach.at(i);

            if (m->type() == MT_JOURNAL) { continue; }
            QDate d1 = m->FirstDay();
            QDate d2 = m->LastDay();
            if (m_report && (d1 > m_report->to || d2 < m_report->from
                             || (!m_report->sections.oximetry && m->type() == MT_OXIMETER))) continue;
            adjustRange(d1,d2);
            QString mn = m->modelnumber();
            html += QString("<tr><td>%1</td><td>%2</td><td>%3</td><td>%4</td><td>%5</td></tr>")
                    .arg(m->brand())
                    .arg(m->model() +
                         (mn.isEmpty() ? "" : QString(" (") + mn + QString(")")))
                    .arg(!m_report || m_report->sections.serialNumbers ? m->serial().toHtmlEscaped() : QString())
                    .arg(QLocale().toString(d1, MedDateFormat))
                    .arg(QLocale().toString(d2, MedDateFormat));

        }

        html += "</table>";
        html += "</div>";
    }
    return html;
}
QString Statistics::GenerateRXChanges()
{
    // Generate list only if there are CPAP devices
    QList<Machine *> cpap_machines = p_profile->GetMachines(MT_CPAP);
    if (cpap_machines.isEmpty())
        return "";

    // do the actual data sorting...
    updateRXChanges();

    QString ahitxt;

    bool rdi = p_profile->general->calculateRDI();
    if (rdi) {
        ahitxt = STR_TR_RDI;
    } else {
        ahitxt = STR_TR_AHI;
    }


    QString html = "<div align=center><br>";
        html += "<font size='+0'>";
    html += QString("<table class=curved style='page-break-before:always' " + table_width+">");
    html += "<thead>";
    html += "<tr bgcolor='"+heading_color+"'><th colspan=9 align=center><font size='+2'>" + tr("Changes to Device Settings") + "</font></th></tr>";

//    QString extratxt;

//    QString tooltip;
    QStringList hdrlist;
    hdrlist.push_back(STR_TR_First);
    hdrlist.push_back(STR_TR_Last);
    hdrlist.push_back(tr("Days"));
    hdrlist.push_back(ahitxt);
    hdrlist.push_back(STR_TR_FL);
    hdrlist.push_back(STR_TR_Machine);
    hdrlist.push_back(tr("Pressure Relief"));
    hdrlist.push_back(STR_TR_Mode);
    hdrlist.push_back(tr("Pressure Settings"));

    html+="<tr>";
    for (int i=0; i < hdrlist.size(); ++i) {
        bool numeric = (i >= 2 && i <= 4);
        QString align = numeric ? "right" : "left";
        QString style = (i == 4) ? " style='padding-right: 32px'" : numeric ? " style='padding-right: 16px'" : "";
        html+=QString(" <th align=%1%2><b>%3</b></th>").arg(align).arg(style).arg(hdrlist.at(i));
    }
    html+="</tr>";
    html += "</thead>";
//    html += QString("<i>") +
//            tr("Efficacy highlighting ignores prescription settings with less than %1 days of recorded data.").

    QMapIterator<QDate, RXItem> it(rxitems);
    it.toBack();
    int alternatingColorCounter = 0 ;
    while (it.hasPrevious()) {
        it.previous();
        const RXItem &rx = it.value();
        if (rx.start > reportDate() || (m_report && rx.end < m_report->from)) continue;
        QDate rxstart = rx.start;
        QDate rxend = qMin(rx.end, reportDate());
        int nights = rx.days;
        double hours = rx.hours;
        double respiratoryEvents = rdi ? rx.rdi : rx.ahi;
        double flowLimits = rx.count(CPAP_FlowLimit);
        if (m_report) {
            rxstart = {};
            nights = 0;
            hours = respiratoryEvents = flowLimits = 0;
            for (auto night = rx.dates.lowerBound(m_report->from); night != rx.dates.constEnd() && night.key() <= m_report->to; ++night) {
                Day *day = p_profile->GetDay(night.key(), MT_CPAP);
                if (!day || day->hours(MT_CPAP) <= 0) continue;
                if (!rxstart.isValid()) rxstart = night.key();
                rxend = night.key();
                ++nights;
                hours += day->hours(MT_CPAP);
                respiratoryEvents += day->count(AllAhiChannels) + (rdi ? day->count(CPAP_RERA) : 0);
                flowLimits += day->count(CPAP_FlowLimit);
            }
            if (nights == 0) continue;
        }

        QString color = alternatingColor(alternatingColorCounter);

        QString datarowclass="class=datarow";

        html += QString("<tr %4 bgcolor='%1' onmouseover='ChangeColor(this, \"#dddddd\");' onmouseout='ChangeColor(this, \"%1\");' onclick='alert(\"overview=%2,%3\");'>")
                .arg(color)
                .arg(rxstart.toString(Qt::ISODate))
                .arg(rxend.toString(Qt::ISODate))
                .arg(datarowclass);

        const double ahi = hours > 0 ? respiratoryEvents / hours : 0;
        const double fli = hours > 0 ? flowLimits / hours : 0;

        QString machid;
        if (AppSetting->combineSimilarMachines()) {
            // Merged rows may represent multiple physical machines; show brand only.
            machid = QString("<td>%1</td>").arg(rx.machine->brand());
        } else if (m_report ? m_report->sections.serialNumbers : AppSetting->includeSerial()) {
            machid = QString("<td>%1 (%2) [%3]</td>").arg(rx.machine->model())
                                                           .arg(rx.machine->modelnumber())
                                                           .arg(rx.machine->serial());
        } else {
            machid = QString("<td>%1 (%2)</td>").arg(rx.machine->model())
                                                           .arg(rx.machine->modelnumber());
        }

        html += QString("<td>%1</td>").arg(QLocale().toString(rxstart, MedDateFormat))+
                QString("<td>%1</td>").arg(QLocale().toString(rxend, MedDateFormat))+
                QString("<td align='right' style='padding-right: 16px'>%1</td>").arg(nights)+
                QString("<td align='right' style='padding-right: 16px'>%1</td>").arg(ahi, 0, 'f', 2)+
                QString("<td align='right' style='padding-right: 32px'>%1</td>").arg(fli, 0, 'f', 2)+
                machid +
                QString("<td>%1</td>").arg(formatRelief(rx.relief))+
                QString("<td>%1</td>").arg(rx.mode)+
                QString("<td>%1</td>").arg(rx.pressure)+
                "</tr>";
    }
    html+="</table></div>";

    return html;
}

// Report no data available
QString Statistics::htmlNoData()
{
            QString html = "<div align=center>";
                html += "<font size='+0'>";
            html += QString( "<p><font size=\"+3\"><br>" + tr("No data found?!?") + "</font></p>"+
                    "<p><img src='qrc:/icons/logo-lm.png' alt='logo' width='100' height='100'></p>"
                    "<p><i>"+tr("Oscar has no data to report :(")+"</i></p>");
            return html;
}

// Get RDI or AHI text depending on user preferences
QString Statistics::getRDIorAHIText() {
    if (p_profile->general->calculateRDI()) {
        return STR_TR_RDI;
    }
    return STR_TR_AHI;
}

/*! \brief True for the row types that report a measured value of a channel
    \details Averages, extremes, percentiles and time beyond a threshold. Event rows
    (count or time per hour) are not measurements in this sense: no events in a period
    is a result worth showing, whereas a measurement with nothing recorded is not.
    \param calc row type to test */
static bool isMeasurementRow(StatCalcType calc)
{
    switch (calc) {
    case SC_MEDIAN:
    case SC_AVG:
    case SC_WAVG:
    case SC_90P:
    case SC_MIN:
    case SC_MAX:
    case SC_ABOVE:
    case SC_BELOW:
        return true;
    default:
        return false;
    }
}

// Create the HTML for CPAP and Oximetry usage
QString Statistics::GenerateCPAPUsage()
{
    PERF_TIMER_SCOPE("Statistics::GenerateCPAPUsage()");

    summaryInfo.clear(p_profile->FirstDay(),p_profile->LastDay());
    QList<Machine *> cpap_machines = p_profile->GetMachines(MT_CPAP);
    QList<Machine *> oximeters = p_profile->GetMachines(MT_OXIMETER);
    QList<Machine *> mach;

    mach.append(cpap_machines);
    mach.append(oximeters);

    // Go through all CPAP and Oximeter devices and see if any data is present
    bool havedata = false;
    for (int i=0; i < mach.size(); ++i) {
        int daysize = mach[i]->day.size();
        if (daysize > 0) {
            havedata = true;
            break;
        }
    }

    QString html = "";
    html.reserve(10000);

    // If we don't have any data, return HTML that says that and we are done
    if (!havedata) {
        return "";
    }
        html += "<font size='+0'>";

    // Find first and last days with valid CPAP data
    QDate last , first ;
    QDate lastcpap = p_profile->LastDay();
    QDate firstcpap = p_profile->FirstDay();
    adjustRange(firstcpap,lastcpap);

    QString ahitxt = getRDIorAHIText();

    // Prepare top of table
    html += "<div align=center>";
        html += "<font size='+0'>";
    html += "<table class=curved "+table_width+">";

    // Compute number of monthly periods for a monthly rather than standard time distribution
    int number_periods = 0;
    if (reportMode() == STAT_MODE_MONTHLY) {
        QDate startMonth = lastcpap.addMonths(-12);
        // Go to the the start of the next months
        firstcpap = startMonth.addDays((  1 +  (startMonth.daysInMonth()-startMonth.day())   ));
        adjustRange(firstcpap,lastcpap);

        int lastMonth = lastcpap.month() + (12*(lastcpap.year() -firstcpap.year() ) );

        number_periods = 1+ (lastMonth - firstcpap.month() );
        if (number_periods < 1) {
            number_periods = 1;
        }
        // But not more than one year
        if (number_periods > 12) {
            // should never get here.
            number_periods = 12;
        }
    } else if (reportMode() == STAT_MODE_STANDARD) {
        firstcpap = lastcpap.addYears(-1).addDays(1);
        adjustRange(firstcpap,lastcpap);
    } else if (reportMode() == STAT_MODE_90DAY) {
        firstcpap = lastcpap.addDays(-89);
        adjustRange(firstcpap,lastcpap);
    } else if (reportMode() == STAT_MODE_RANGE) {
        firstcpap = reportRangeStart();
        lastcpap = reportRangeEnd();
        adjustRange(firstcpap,lastcpap);
    }
    last = lastcpap;
    first = lastcpap;
    QList<Period> periods;

    // The Oximeter section works from the nights that have SpO2 or pulse recorded, whichever
    // device recorded them: an oximeter, or a CPAP device with a sensor attached or built
    // in, whose OXI_ channels are in its MT_CPAP sessions (Profile::oximetryDays()). Going
    // by device type instead either misses the CPAP devices, or, with CPAP days standing in
    // for oximeter days, reports every CPAP night as a night of oximetry (GitLab #439).

    bool skipsection = false;;
    int alternatingColorCounter = 0 ;
    // First and last day covered by the columns of the current section, and per channel
    // whether anything was recorded in that range (GitLab #436).
    QDate shownStart, shownEnd;
    QHash<ChannelID, bool> recordedInRange;
    // A subheading is held back until a row is written under it, so that a group whose
    // rows are all left out does not leave its subheading behind.
    QString pendingSubheading;
    // Loop through all rows of the Statistics report
    for (QList<StatisticsRow>::iterator i = rows.begin(); i != rows.end(); ++i) {
        StatisticsRow &row = (*i);
        if (m_report && !m_report->sections.oximetry && row.type == MT_OXIMETER) continue;
        QString name;

        if (row.calc == SC_HEADING) {  // All sections begin with a heading
            first = summaryInfo.first();
            last = summaryInfo.last();
            if (!first.isValid() || !last.isValid()) {
                skipsection = true;
                continue;
            }

            // Clear the periods (columns)
            periods.clear();
            if (reportMode() == STAT_MODE_MONTHLY) {
                QDate l=last,s=last;

                periods.push_back(Period(last,last,tr("Last Session")));

                int j=0;
                do {
                    s=QDate(l.year(), l.month(), 1);
                    if (s < first) {
                        s = first;
                    }

                    // all periods must be displayed to indicate that it is not used.
                    periods.push_back(Period(s, l, QLocale().toString(s, "MMMM<br>yyyy")));
                    j++;
                    l = s.addDays(-1);
                } while ((l > first) && (j < number_periods));

                for (; j < number_periods; ++j) {
                    periods.push_back(Period(last,last, ""));
                }
            } else if (reportMode() == STAT_MODE_90DAY) {
                // Three cumulative columns, each ending on the report date.
                bool finished = false;  // used to detect end of data - when less than 90 days of data.
                periods.push_back(Period(first,last,finished, -29,false, tr("Last 30 Days"), reportMode()));
                periods.push_back(Period(first,last,finished, -59,false, tr("Last 60 Days"), reportMode()));
                periods.push_back(Period(first,last,finished, -89,false, tr("Last 90 Days"), reportMode()));
            } else {  // STAT_MODE_STANDARD or STAT_MODE_RANGE
                // note add days or addmonths returns the start of the next day or the next month.
                // must shorten one day for each. Month executed in Period method
                bool finished = false;  // used to detect end of data - when less than a year of data.
                periods.push_back(Period(first,last,finished, 0, false ,tr("Most Recent"), reportMode()));
                periods.push_back(Period(first,last,finished, -6, false ,tr("Last Week"), reportMode()));
                periods.push_back(Period(first,last,finished, -29,false, tr("Last 30 Days"), reportMode()));
                periods.push_back(Period(first,last,finished, -6,true, tr("Last 6 Months"), reportMode()));
                if (reportMode() == STAT_MODE_STANDARD) {
                    periods.push_back(Period(first,last,finished, -12,true,tr("Last Year"), reportMode()));
                } else {
                    periods.push_back(Period(first,last,finished, last.daysTo(first),false,tr("Everything"), reportMode()));
                }
            }

            // The range the columns cover between them. Columns without a header are
            // placeholders and show nothing.
            shownStart = QDate();
            shownEnd = QDate();
            for (const Period & period : periods) {
                if (period.header.isEmpty()) {
                    continue;
                }
                if (!shownStart.isValid() || (period.start < shownStart)) {
                    shownStart = period.start;
                }
                if (!shownEnd.isValid() || (period.end > shownEnd)) {
                    shownEnd = period.end;
                }
            }
            recordedInRange.clear();
            pendingSubheading.clear();

            int days = (row.type == MT_OXIMETER) ? p_profile->oximetryDays(first, last).size()
                                                 : p_profile->countDays(row.type, first, last);
            skipsection = (days == 0);
            if (days > 0) {
                html+=QString("<tr bgcolor='%1'><th colspan=%2 align=center><font size='+2'>%3</font></th></tr>").
                        arg(heading_color).arg(periods.size()+1).arg(row.src);
            }
            continue;
        }

        // Bypass this entire section if no data is present
        if (skipsection) continue;

        if (row.calc == SC_AHI_RDI) {
            name = ahitxt;
        } else if (row.calc == SC_AHI_ONLY) {
            name = row.src;
        } else if (row.calc == SC_HOURS) {
            name = row.src;
        } else if (row.calc == SC_MEDIAN_AHI) {
            name = row.src;
        } else if (row.calc == SC_OAHI) {
            name = row.src;
        } else if (row.calc == SC_CAHI) {
            name = row.src;
        } else if (row.calc == SC_MEDIAN_HOURS) {
            name = row.src;
        } else if (row.calc == SC_DAYS_WO_DATA) {
            name = row.src;
        } else if (row.calc == SC_DAYS_W_DATA) {
            name = row.src;
        } else if (row.calc == SC_TOTAL_DAYS) {
            name = row.src;
        } else if (row.calc == SC_DAYS_LT_COMPLAINCE_HOURS) {
            name = QString(row.src).arg("&lt; ").arg(p_profile->cpap->m_complianceHours);
        } else if (row.calc == SC_USED_DAY_PERCENT) {
            name = QString(row.src).arg("&gt;= ").arg(p_profile->cpap->m_complianceHours);
        } else if (row.calc == SC_DAYS_GE_COMPLIANCE_HOURS) {
            name = QString(row.src).arg("&gt;= ").arg(p_profile->cpap->m_complianceHours);
        } else if (row.calc == SC_TOTAL_DAYS_PERCENT) {
            name = QString(row.src).arg("&gt;= " ).arg(p_profile->cpap->m_complianceHours);
        } else if (row.calc == SC_COLUMNHEADERS) {
            html += QString("<tr><td><b>%1</b></td>").arg(tr("Details"));
            for (int j=0; j < periods.size(); j++) {
                html += QString("<td align='right' onmouseover='ChangeColor(this, \"#eeeeee\");' onmouseout='ChangeColor(this, \"#ffffff\");' onclick='alert(\"overview=%1,%2\");'><b>%3</b></td>").arg(periods.at(j).start.toString(Qt::ISODate)).arg(periods.at(j).end.toString(Qt::ISODate)).arg(periods.at(j).header);
            }
            html += "</tr>";
            continue;
        } else if (row.calc == SC_DAYS_HEADER) {
            // there no relationship to reports date. It just specifies the number of days used for a cetain range of dates.
            QDate first, last;
            int value;
            if (row.type == MT_OXIMETER) {
                const QList<Day *> all = p_profile->oximetryDays(p_profile->FirstDay(), p_profile->LastDay());
                value = all.size();
                if (value > 0) {
                    first = all.first()->date();
                    last = all.last()->date();
                }
            } else {
                first = p_profile->FirstDay(row.type);
                last = p_profile->LastDay(row.type);
                value = p_profile->countDays(row.type, first, last);
            }
            QString & machine = machinenames[row.type];

            if (value == 0) {
                html+=QString("<tr><td colspan=%1 align=center>%2</td></tr>").arg(periods.size()+1).
                        arg(tr("Database has No %1 data available.").arg(machine));
            } else if (value == 1) {
                html+=QString("<tr><td colspan=%1 align=center>%2</td></tr>").arg(periods.size()+1).
                        arg(tr("Database has %1 day of %2 Data on %3")
                            .arg(value)
                            .arg(machine)
                            .arg(QLocale().toString(last, MedDateFormat)));
            } else {
                html+=QString("<tr><td colspan=%1 align=center>%2</td></tr>").arg(periods.size()+1).
                        arg(tr("Database has %1 days of %2 Data, between %3 and %4")
                            .arg(value)
                            .arg(machine)
                            .arg(QLocale().toString(first, MedDateFormat))
                            .arg(QLocale().toString(last, MedDateFormat)));
            }
            continue;
        } else if (row.calc == SC_SUBHEADING) {  // subheading..
            alternatingColorCounter = 0 ;
            pendingSubheading = QString("<tr bgcolor='%1'><td colspan=%2 align=center><b>%3</b></td></tr>").
                    arg(subheading_color).arg(periods.size()+1).arg(row.src);
            continue;
        } else if (row.calc == SC_UNDEFINED) {
            continue;
        } else if (row.calc == SC_WARNING) {
                QString text = summaryInfo.display(row.src);
                html+=QString("<tr bgcolor='%1'><th colspan=%2 align=center><font size='+0'><i>%3</i></font></th></tr>").
                        arg(warning_color).arg(periods.size()+1).arg(text);
            continue;
        } else if (row.calc == SC_MESSAGE) {
                QString text = summaryInfo.display(row.src);
                html+=QString("<tr><td colspan=%1 align=center>%2</th></tr>").
                        arg(periods.size()+1).arg(text);
            continue;
        } else if (row.calc == SC_SPACE) {
            // if (CPAP HAS rows and OXI has rows then add space
            pendingSubheading.clear();
            html+=QString("<tr bgcolor='%1'><th colspan=%2 align=center><font size='+2'>%3</font></th></tr>").
                        arg(heading_color).arg(periods.size()+1).arg(row.src);
            continue;
        } else {
            ChannelID id = schema::channel[row.src].id();
            if ((id == NoChannel) || (!p_profile->channelAvailable(id))) {
                continue;
            }
            // A CPAP measurement the columns have nothing for would be a row of zeros,
            // e.g. Pressure beside Pressure Set in a profile that has had devices of two
            // makes: leave it out (GitLab #436). Event rows stay, zero events is a result.
            // The same for SpO2 or pulse when the nights shown have only the other one;
            // oximetry is looked for on every day, whatever device the day has (#439).
            if (isMeasurementRow(row.calc)) {
                if (!recordedInRange.contains(id)) {
                    const MachineType dayType = (row.type == MT_OXIMETER) ? MT_UNKNOWN : row.type;
                    recordedInRange.insert(id,
                        p_profile->channelHasRecordedData(id, dayType, shownStart, shownEnd));
                }
                if (!recordedInRange.value(id)) {
                    continue;
                }
            }
            name = calcnames[row.calc].arg(schema::channel[id].fullname());
        }

        // Defined percentages for columns for diffent modes.
        QString line;
        line.reserve(500);
        int np = periods.size();
        int width;
        // both create header column and 5 data columns for a total of 100
        int dataWidth = 14;
        int headerWidth = 30;
        if (reportMode() == STAT_MODE_MONTHLY)
        {
            // both create header column and 13  data columns for a total of 100
            dataWidth = 6;
            headerWidth = 22;
        }
        else if (reportMode() == STAT_MODE_90DAY)
        {
            // header column and 3 data columns for a total of 100
            dataWidth = 20;
            headerWidth = 40;
        }
        QString bgColor = alternatingColor(alternatingColorCounter);
        line += QString("<tr class=datarow bgcolor='%3'><td width='%1%'>%2</td>").arg(headerWidth).arg(name).arg(bgColor);

        for (int j=0; j < np; j++) {
            width = j < np-1 ? dataWidth : 100 - (headerWidth + dataWidth*(np-1));
            line += QString("<td width='%1%' align='right'>").arg(width);
            if (!periods.at(j).header.isEmpty()) {
                const QDate start = periods.at(j).start;
                const QDate end = periods.at(j).end;
                if (row.type == MT_OXIMETER) {
                    line += row.oximetryValue(p_profile->oximetryDays(start, end), start, end);
                } else {
                    line += row.value(start, end);
                }
            } else {
                line +="&nbsp;";
            }
            line += "</td>";
        }
        html += pendingSubheading;
        pendingSubheading.clear();
        html += line;
        html += "</tr>";
    }

    html += "</table>";
    html += "</div>";

    return html;
}

int Statistics::reportMode() const
{
    return m_report ? STAT_MODE_RANGE : p_profile->general->statReportMode();
}

QDate Statistics::reportDate() const
{
    return m_report ? m_report->to : p_profile->general->statReportDate();
}

QDate Statistics::reportRangeStart() const
{
    return m_report ? m_report->from : p_profile->general->statReportRangeStart();
}

QDate Statistics::reportRangeEnd() const
{
    return m_report ? m_report->to : p_profile->general->statReportRangeEnd();
}

namespace {
void addAnalysisFigures(SettingsComparison::Row &row, const QList<AnalysisDailyData> &nights)
{
    double events = 0, flowHours = 0, limitedSeconds = 0, limitationSeconds = 0;
    double desaturations = 0, oxygenSeconds = 0, below90 = 0;
    analysis::GlasgowCounts glasgow;
    const QSet<QDate> dates(row.group.dates.cbegin(), row.group.dates.cend());
    for (const AnalysisDailyData &night : nights) {
        if (!dates.contains(night.date)) continue;
        if (night.hasFlow) {
            flowHours += night.flowSeconds / 3600.0;
            events += night.nObstructiveApnea + night.nCentralApnea + night.nApnea
                      + night.nObstructiveHypopnea + night.nCentralHypopnea + night.nHypopnea;
            glasgow += night.glasgow;
            if (night.flBreaths > 0) {
                limitedSeconds += night.flSeconds;
                limitationSeconds += night.flDenominator();
            }
        }
        if (night.hasOximetry) {
            desaturations += night.nDesat3;
            oxygenSeconds += night.oxiSeconds;
            for (qsizetype i = 0; i < night.spo2Hist.size() && analysis::kSpo2HistMin + i < 90; ++i) {
                below90 += night.spo2Hist[i];
            }
        }
    }

    if (flowHours > 0) row.values[SettingsComparison::AnalysisAhi] = events / flowHours;
    if (limitationSeconds > 0) row.values[SettingsComparison::FlowLimitation] = 100 * limitedSeconds / limitationSeconds;
    row.values[SettingsComparison::Glasgow] = glasgow.index();
    if (oxygenSeconds > 0) {
        row.values[SettingsComparison::Odi3] = 3600 * desaturations / oxygenSeconds;
        row.values[SettingsComparison::Below90] = 100 * below90 / oxygenSeconds;
    }
}

} // namespace

QList<SettingsComparison::Row> Statistics::settingsComparisonRows(const QDate &from, const QDate &to, bool *showDevice)
{
    QList<SettingsComparison::Row> rows;
    if (showDevice) *showDevice = false;
    if (!p_profile || !from.isValid() || !to.isValid() || from > to) return rows;
    const bool rdi = p_profile->general->calculateRDI();
    const bool byBrand = AppSetting->combineSimilarMachines();

    // every settings period cut to the nights in [from, to], then equal settings merged;
    // hours and events are counted per night so a period cut in two counts only its part
    QList<SettingsComparison::Period> periods;
    QSet<QString> devices;
    for (const RXItem &rx : std::as_const(rxitems)) {
        if (!rx.machine) continue;
        SettingsComparison::Period p;
        p.mode = rx.mode;
        p.pressure = rx.pressure;
        p.relief = formatRelief(rx.relief);
        p.deviceKey = byBrand ? rx.machine->brand() : rx.machine->model() + QLatin1Char(' ') + rx.machine->serial();
        p.ahiHours = 0;
        p.deviceLabel = byBrand ? rx.machine->brand()
                                : QString("%1 (%2)").arg(rx.machine->model(), rx.machine->modelnumber());
        for (auto it = rx.dates.cbegin(); it != rx.dates.cend(); ++it) {
            const QDate &date = it.key();
            if (date < from || date > to) continue;
            Day *day = p_profile->GetDay(date, MT_CPAP);
            if (!day) continue;
            const double h = day->hours(MT_CPAP);
            if (h <= 0) continue;
            p.dates << date;
            p.hours += h;
            p.ahiHours += h;
            p.events += day->count(AllAhiChannels) + (rdi ? day->count(CPAP_RERA) : 0);
            p.obstructive += day->count(AllOahiChannels);   // the AHI split for the comparison (doctor 2026-10-09)
            p.central += day->count(AllCahiChannels);
        }
        if (p.dates.isEmpty()) continue;
        periods << p;
        devices.insert(p.deviceKey);
    }
    const QList<SettingsComparison::Group> groups = SettingsComparison::group(periods);

    analysis::AnalysisService service;
    const QList<AnalysisDailyData> analysis = service.rows(from, to);
    const double percentile = p_profile->general->prefCalcPercentile();
    for (const SettingsComparison::Group &g : groups) {
        SettingsComparison::Row row = SettingsComparison::row(g);
        addAnalysisFigures(row, analysis);

        // leak and pressure: each night's figure, weighted by its hours
        double leak = 0, leakHours = 0, pressure = 0, pressureHours = 0;
        double scoredEvents = 0, scoredHours = 0;
        bool hasScoring = false;
        for (const QDate &date : g.dates) {
            Day *day = p_profile->GetDay(date, MT_CPAP);   // opens the night's summary
            if (!day) continue;
            const double h = day->hours(MT_CPAP);
            if (h <= 0) continue;
            hasScoring = hasScoring || day->hasScoredCpapSessions();
            scoredHours += day->scoredHours();
            scoredEvents += day->scoredCount(AllAhiChannels) + (rdi ? day->scoredCount(CPAP_RERA) : 0);
            if (day->channelHasData(CPAP_Leak)) {
                leak += day->wavg(CPAP_Leak) * h;
                leakHours += h;
            }
            if (day->channelHasData(CPAP_Pressure)) {
                pressure += day->percentile(CPAP_Pressure, percentile / 100.0) * h;
                pressureHours += h;
            }
        }
        if (leakHours > 0) row.values[SettingsComparison::Leak] = leak / leakHours;
        if (pressureHours > 0) row.values[SettingsComparison::Pressure] = pressure / pressureHours;
        if (hasScoring && scoredHours > 0) row.values[SettingsComparison::ScoredAhi] = scoredEvents / scoredHours;
        rows << row;
    }
    if (showDevice) *showDevice = devices.size() > 1;
    return rows;
}

QString Statistics::GenerateSettingsComparison(const QDate &from, const QDate &to, bool helpLinks)
{
    bool showDevice = false;
    const QList<SettingsComparison::Row> rows =
        settingsComparisonRows(from, to, &showDevice);
    if (rows.isEmpty()) return QString();

    const bool rdi = p_profile->general->calculateRDI();
    SettingsComparison::Options options;
    options.showDevice = showDevice;
    options.ahiName = rdi ? STR_TR_RDI : STR_TR_AHI;
    options.percentile = p_profile->general->prefCalcPercentile();
    options.headingColor = heading_color;
    options.helpLinks = helpLinks;
    options.pressureUnits = schema::channel[CPAP_Pressure].units();
    int counter = 0;
    for (int i = 0; i < rows.size(); ++i) options.rowColors << alternatingColor(counter);

    options.analysis = analysis::analysisShown();
    options.glasgow = p_profile && p_profile->analysis && p_profile->analysis->showGlasgow();
    QString html = QStringLiteral("<div align=center><br>");
    if (options.analysis) html += QString("<p><i>%1</i></p>").arg(AnalysisPanel::disclaimer().toHtmlEscaped());
    html += SettingsComparison::html(rows, options);
    html += QStringLiteral("</div>");
    return html;
}

DoctorReport Statistics::doctorReport(const QDate &from, const QDate &to, const StatisticsSections &sections)
{
    DoctorReport r;
    if (!p_profile || !from.isValid() || !to.isValid() || from > to) return r;
    r.from = qMax(from, p_profile->FirstDay());
    r.to = qMin(to, p_profile->LastDay());
    if (!r.from.isValid() || !r.to.isValid() || r.from > r.to) return r;
    analysis::AnalysisService service;
    const QList<AnalysisDailyData> analysis = service.rows(r.from, r.to);
    const QList<QDate> outdated = analysis::analysisShown() ? service.outdatedDays() : QList<QDate>();
    const bool rdi = p_profile->general->calculateRDI();
    r.ahiName = rdi ? STR_TR_RDI : STR_TR_AHI;
    r.complianceHours = p_profile->cpap->complianceHours();
    r.leakRedline = p_profile->cpap->leakRedline();
    r.leakUnits = schema::channel[CPAP_Leak].units();
    r.pressureUnits = schema::channel[CPAP_Pressure].units();
    r.percentile = p_profile->general->prefCalcPercentile();
    if (sections.personalData) {
        r.patient = (p_profile->user->firstName() + QLatin1Char(' ') + p_profile->user->lastName()).trimmed();
        r.birthDate = p_profile->user->DOB();
    }

    auto label = [&sections](Machine *m) {
        QString text = QStringList { m->brand(), m->model() }.join(QLatin1Char(' ')).trimmed();
        if (sections.serialNumbers && !m->serial().isEmpty()) text += QStringLiteral(" (%1)").arg(m->serial());
        return text;
    };

    // night by night: CPAP hours only, events per the AHI or RDI setting
    double hours = 0, rawEvents = 0, scoredHours = 0, scoredEvents = 0, leak = 0, leakHours = 0, pressure = 0, pressureHours = 0;
    QDate firstNight, lastNight;
    for (QDate date = r.from; date.isValid() && date <= r.to; date = date.addDays(1)) {
        DoctorReport::Night night;
        night.date = date;
        Day *day = p_profile->GetDay(date);
        Machine *cpap = day ? day->machine(MT_CPAP) : nullptr;
        if (day && r.oximeter.isEmpty()) {
            if (Machine *oxi = day->machine(MT_OXIMETER)) r.oximeter = label(oxi);
        }
        const double h = cpap ? day->hours(MT_CPAP) : 0;
        if (h > 0) {
            const QString device = label(cpap);
            if (!device.isEmpty() && !r.cpapDevices.contains(device)) r.cpapDevices << device;
            const double e = day->count(AllAhiChannels) + (rdi ? day->count(CPAP_RERA) : 0);
            night.hours = h;
            const double scored = day->scoredHours();
            if (scored > 0) night.ahi = rdi ? day->scoredRdi() : day->scoredPerHour(AllAhiChannels);
            if (day->hasScoredCpapSessions()) ++r.correctedNights;
            rawEvents += e;
            scoredHours += scored;
            scoredEvents += day->scoredCount(AllAhiChannels) + (rdi ? day->scoredCount(CPAP_RERA) : 0);
            ++r.nights;
            hours += h;
            if (h >= r.complianceHours) ++r.compliantNights;
            if (day->channelHasData(CPAP_Leak)) {
                leak += day->wavg(CPAP_Leak) * h;
                leakHours += h;
            }
            if (day->channelHasData(CPAP_Pressure)) {
                pressure += day->percentile(CPAP_Pressure, r.percentile / 100.0) * h;
                pressureHours += h;
            }
            if (!firstNight.isValid()) firstNight = date;
            lastNight = date;
        }
        r.nightList << night;
    }
    if (r.nights > 0) r.meanHours = hours / r.nights;
    if (hours > 0) r.deviceAhiUncorrected = rawEvents / hours;
    if (scoredHours > 0) r.deviceAhi = scoredEvents / scoredHours;
    if (leakHours > 0) r.leak = leak / leakHours;
    if (pressureHours > 0) r.pressure = pressure / pressureHours;

    // OSCAR's analysis over the CPAP nights only, as in the settings table; with any of them
    // unanalysed or out of date its figures are left out rather than showing part of the period
    QSet<QDate> cpapNights;
    for (const DoctorReport::Night &night : std::as_const(r.nightList)) {
        if (!std::isnan(night.hours)) cpapNights.insert(night.date);
    }
    const QSet<QDate> stale(outdated.cbegin(), outdated.cend());
    QList<AnalysisDailyData> own;
    QSet<QDate> current;
    for (const AnalysisDailyData &d : analysis) {
        if (!cpapNights.contains(d.date)) continue;
        own << d;
        if (d.hasOximetry) ++r.oximetryNights;
        if (!stale.contains(d.date)) current.insert(d.date);
    }
    r.analysisMissing = int(cpapNights.size() - current.size());
    r.analysisShown = analysis::analysisShown();
    r.glasgowShown = p_profile && p_profile->analysis && p_profile->analysis->showGlasgow();
    if (!r.analysisShown) {
        // the analysis rows are hidden: the oximeter's own nights, and nothing missing
        r.analysisMissing = 0;
        r.oximetryNights = 0;
        for (const QDate &night : std::as_const(cpapNights)) {
            Day *oxiDay = p_profile ? p_profile->GetDay(night, MT_OXIMETER) : nullptr;
            if (oxiDay && oxiDay->hours(MT_OXIMETER) > 0) ++r.oximetryNights;
        }
    }
    if (r.analysisMissing == 0) {
        SettingsComparison::Row figures;
        figures.group.dates = cpapNights.values();
        addAnalysisFigures(figures, own);
        r.analysisAhi = figures.values[SettingsComparison::AnalysisAhi];
        r.flowLimitation = figures.values[SettingsComparison::FlowLimitation];
        r.glasgow = figures.values[SettingsComparison::Glasgow];
        r.odi3 = figures.values[SettingsComparison::Odi3];
        r.below90 = figures.values[SettingsComparison::Below90];
        analysis::GlasgowCounts adapted;
        double limitedSeconds = 0, limitedBreaths = 0, scoredBreaths = 0;
        int scoredNights = 0;
        for (const AnalysisDailyData &night : own) {
            if (!night.hasFlow) continue;
            adapted += night.glasgowAdapted;
            if (night.flBreaths <= 0) continue;
            limitedSeconds += night.flSeconds;
            ++scoredNights;
            if (night.hasFlRuns) {
                limitedBreaths += night.flLimitedBreaths;
                scoredBreaths += night.flBreaths;
            }
        }
        r.glasgowAdapted = adapted.index();
        if (scoredNights > 0) r.flowLimitationMinutes = limitedSeconds / (60 * scoredNights);
        if (scoredBreaths > 0) r.flowLimitedBreaths = 100 * limitedBreaths / scoredBreaths;
    }

    // the settings: compared over the period, changed on, and in use on the last night
    updateRXChanges();
    r.comparison = settingsComparisonRows(r.from, r.to, &r.showDevice);
    for (const RXItem &rx : std::as_const(rxitems)) {
        // a change follows an earlier night of the period; the first night's settings are not one
        if (firstNight.isValid() && rx.start > firstNight && rx.start <= r.to) r.settingsChanges << rx.start;
        if (lastNight.isValid() && rx.dates.contains(lastNight)) {
            r.currentSettings = SettingsComparison::settingsLabel(rx.mode, rx.pressure, formatRelief(rx.relief));
            r.settingsSince = rx.start;
        }
    }
    return r;
}

QString Statistics::manualScoringTable(const QDate &from, const QDate &to)
{
    if (!p_profile) return {};
    struct Totals {
        double baseEvents = 0, scoredEvents = 0, baseHours = 0, scoredHours = 0;
        int nights = 0;
    };
    Totals cpap, screener;
    QString nights;
    const auto index = [](double events, double hours) {
        return hours > 0 ? QLocale().toString(events / hours, 'f', 2) : QStringLiteral("—");
    };
    const auto add = [&](Totals &total, const QString &label, QDate date, double baseEvents, double baseHours,
                         double scoredEvents, double scoredHours, QString markedMinutes) {
        ++total.nights;
        total.baseEvents += baseEvents;
        total.scoredEvents += scoredEvents;
        total.baseHours += baseHours;
        total.scoredHours += scoredHours;
        nights += QStringLiteral("<tr><td>%1</td><td>%2</td><td align='right'>%3</td><td align='right'>%4</td><td align='right'>%5</td></tr>")
            .arg(QLocale().toString(date, QLocale::ShortFormat).toHtmlEscaped(), label.toHtmlEscaped(),
                 index(baseEvents, baseHours), index(scoredEvents, scoredHours), markedMinutes);
    };
    for (QDate date = to; date.isValid() && date >= from; date = date.addDays(-1)) {
        Day *day = p_profile->GetDay(date);
        if (!day) continue;
        const double hours = day->hours(MT_CPAP);
        const qint64 marked = hours > 0 ? ManualScoring::flowLimitedMs(day) : 0;
        if (hours > 0 && (day->hasScoredCpapSessions() || marked > 0)) {
            add(cpap, STR_TR_AHI, date, day->count(AllAhiChannels), hours,
                day->scoredCount(AllAhiChannels), day->scoredHours(),
                QLocale().toString(marked / 60000.0, 'f', 1));
        }
        if (ManualScoring::hasBreathingEdits(day)) {
            const auto rei = ManualScoring::screenerIndex(day);
            if (!rei.valid) continue;
            double analysisHours = 0;
            for (Session *session : day->sessions) {
                if (session->enabled() && ManualScoring::isScreenerSession(session)) {
                    analysisHours += analysis::SessionStamp::read(session).flowSeconds / 3600.0;
                }
            }
            add(screener, tr("REI"), date, rei.analysisRei * analysisHours, analysisHours,
                rei.events, rei.hours, QStringLiteral("—"));
        }
    }
    if (nights.isEmpty()) return {};
    const auto summary = [&](const Totals &total, const QString &label) {
        if (total.nights == 0) return QString();
        return QStringLiteral("<tr><th colspan='2'>%1</th><th>%2</th><th>%3</th><td></td></tr>")
            .arg(label.toHtmlEscaped(), index(total.baseEvents, total.baseHours), index(total.scoredEvents, total.scoredHours));
    };
    return QStringLiteral("<table class='curved' width='100%'><tr><th colspan='5'>%1</th></tr>"
                          "<tr><th>%2</th><th>%3</th><th>%4</th><th>%5</th><th>%6</th></tr>")
        .arg(tr("Manual scoring by night").toHtmlEscaped(), tr("Date").toHtmlEscaped(),
             tr("Index").toHtmlEscaped(), tr("Original").toHtmlEscaped(), tr("After manual scoring").toHtmlEscaped(),
             tr("Marked flow limitation (minutes)").toHtmlEscaped())
        + nights + summary(cpap, tr("Average AHI (%n night(s))", nullptr, cpap.nights))
        + summary(screener, tr("Average REI (%n night(s))", nullptr, screener.nights)) + QStringLiteral("</table>");
}

QString Statistics::periodHtml(const QDate &from, const QDate &to, const StatisticsSections &sections)
{
    if (!p_profile || !from.isValid() || !to.isValid() || from > to) return {};
    const QDate first = p_profile->FirstDay();
    const QDate last = p_profile->LastDay();
    if (!first.isValid() || !last.isValid() || to < first || from > last) return {};

    const ReportSelection selection { qMax(from, first), qMin(to, last), sections };
    const QScopedValueRollback scoped(m_report, std::optional<ReportSelection>(selection));
    initAlternatingColor();
    QString html = generateHeader(false);
    const QString usage = GenerateCPAPUsage();
    const QString manual = manualScoringTable(selection.from, selection.to);
    if (usage.isEmpty() && manual.isEmpty()) return html + htmlNoData() + generateFooter(true);
    html += usage + manual;
    if (sections.settingsChanges) {
        html += GenerateRXChanges();
        html += GenerateSettingsComparison(selection.from, selection.to, false);
    }
    if (sections.devices) html += GenerateMachineList();
    return html + generateFooter(true);
}

// Create the HTML that will be the Statistics page.
QString Statistics::GenerateHTML()
{
    PERF_TIMER_SCOPE("Statistics::GenerateHTML()");
    initAlternatingColor();
    htmlReportHeader = generateHeader(true);
    htmlReportHeaderPrint = generateHeader(false);
    htmlReportFooter = generateFooter(true);

    htmlUsage = GenerateCPAPUsage();
    htmlUsage += manualScoringTable(p_profile->FirstDay(), reportDate());

    if (htmlUsage == "") {
        return htmlReportHeader + htmlNoData() + htmlReportFooter;
    }

    htmlMachineSettings = GenerateRXChanges();
    htmlMachineSettings += GenerateSettingsComparison(p_profile->FirstDay(), reportDate(), true);
    htmlMachines = GenerateMachineList();

    QString htmlScript = "<script type='text/javascript' language='javascript' src='qrc:/docs/script.js'></script>";

    return htmlReportHeader + htmlUsage + htmlMachineSettings + htmlMachines + htmlScript + htmlReportFooter;
}

// Print the Statistics page on printer
void Statistics::printReport(QWidget * parent) {

    QPrinter printer(QPrinter::ScreenResolution); // ScreenResolution required for graphics sizing

#ifdef Q_OS_LINUX
    printer.setPrinterName("Print to File (PDF)");
    printer.setOutputFormat(QPrinter::PdfFormat);
    QString name = "Statistics";
    QString datestr = QDate::currentDate().toString(Qt::ISODate);

    QString filename = p_pref->Get("{home}/") + name + "_" + p_profile->user->userName() + "_" + datestr + ".pdf";

    printer.setOutputFileName(filename);
    // this dialog writes a PDF file by default: start it on the paper chosen in Preferences
    printer.setPageSize(PdfPaper::pageSize(PdfPaper::fromInt(AppSetting->pdfPageSize())));
#endif

    printer.setPrintRange(QPrinter::AllPages);
    printer.setPageOrientation(QPageLayout::Portrait);
    printer.setFullPage(false);     // Print only on printable area of page and not in non-printable margins
    printer.setCopyCount(1);

    QMarginsF minMargins = printer.pageLayout().margins(QPageLayout::Millimeter);

    printer.setPageMargins( QMarginsF( fmax(10,minMargins.left()), fmax(10,minMargins.top()), fmax(10,minMargins.right()), fmax(12,minMargins.bottom())), QPageLayout::Millimeter);
    QMarginsF setMargins = printer.pageLayout().margins(QPageLayout::Millimeter);
    qDebug () << "Min margins" << minMargins << "Set margins" << setMargins << "millimeters";

    // Show print dialog to user and allow them to change settings as desired
    QPrintDialog pdlg(&printer, parent);

    if (pdlg.exec() == QPrintDialog::Accepted) {

        QTextDocument doc;
        QSizeF printArea = printer.pageRect(QPrinter::Point).size();
        QSizeF originalPrintArea = printArea;
        printArea.setWidth(printArea.width()*2);  // scale up for better font appearance
        printArea.setHeight(printArea.height()*2);
        doc.setPageSize(printArea);  // Set document to print area, in pixels, removing default 2cm margins

        qDebug() << "print area (points)" << originalPrintArea << "Enlarged print area" << printArea << "paper size" << printer.paperRect(QPrinter::Point).size();

        // Determine appropriate font and font size
        QFont font = QFont("Helvetica");
        float fontScalar = 12;
        float printWidth = printArea.width();
        if (printWidth > 1000)
            printWidth = 1000 + (printWidth - 1000) * 0.90;       // Increase font for wide paper (landscape), but not linearly
        float pointSize = (printWidth / fontScalar) / 10.0;
        font.setPointSize(round(pointSize)); // Scale the font
        doc.setDefaultFont(font);

        qDebug() << "Enlarged printer font" << font << "printer default font set" << doc.defaultFont();

        doc.setHtml(htmlReportHeaderPrint + htmlUsage + htmlReportFooter + htmlMachineSettings + htmlMachines + htmlReportFooter);

        // Dump HTML for use with HTML4 validator

        doc.print(&printer);
    }
}

QString Statistics::UpdateRecordsBox()
{
    // Body content only, without fonts or colours: the main window wraps it with
    // SidebarStyle::document() for the current palette
    QString html;

    Machine * cpap = p_profile->GetMachine(MT_CPAP);
    QDate firstCpapDay = p_profile->FirstDay(MT_CPAP);
    QDate lastCpapDay = p_profile->LastDay(MT_CPAP);
    // A device with no days left (all purged, or added but never imported) gives invalid
    // dates, which the day loops below cannot terminate on — see mechanismDays(). GitLab #297.
    if (cpap && firstCpapDay.isValid() && lastCpapDay.isValid()) {
        QDate first = firstCpapDay;
        QDate last = lastCpapDay;
        bool rdi = p_profile->general->calculateRDI();
        QString ahitxt = rdi ? STR_TR_RDI : STR_TR_AHI;

        /////////////////////////////////////////////////////////////////////////////////////
        /// Compliance and usage information
        /////////////////////////////////////////////////////////////////////////////////////
        int totalDays = 1+first.daysTo(last);
        int daysUsed = p_profile->countDays(MT_CPAP, first, last);
        int daysSkipped = totalDays - daysUsed;
        int compliant = p_profile->countCompliantDays(MT_CPAP, first, last );
        int lowUsed = daysUsed - compliant;
        float comperc = (100.0 / float(totalDays)) * float(compliant);

            html += "<font size='+0'>";
        html += "<b>"+tr("CPAP Usage")+"</b><br>";
        html += first.toString(QLocale::system().dateFormat(QLocale::ShortFormat)) + " - " +  last.toString(QLocale::system().dateFormat(QLocale::ShortFormat)) + "<br>";
        if (daysSkipped > 0) {
            html += tr("Total Days: %1").arg(totalDays) + "<br>";
            html += tr("Days Not Used: %1").arg(daysSkipped) + "<br>";
        }
        html += tr("Days Used: %1").arg(daysUsed) + "<br>";
        html += tr("Days %1 %2 %3%").arg("&gt;=")  .arg(p_profile->cpap->complianceHours(),0,'f',1) .arg(comperc,0,'f',1) + "<br>";
        html += tr("Days %1 %2 Hours: %3").arg("&gt;=")  .arg(p_profile->cpap->complianceHours(),0,'f',1) .arg(compliant) + "<br>";
        html += tr("Days %1 %2 Hours: %3").arg("&lt;").arg(p_profile->cpap->complianceHours(),0,'f',1) .arg(lowUsed) + "<br>";

        /////////////////////////////////////////////////////////////////////////////////////
        /// AHI Records
        /////////////////////////////////////////////////////////////////////////////////////
        if (p_profile->session->preloadSummaries()) {
            const int show_records = 5;
            QMultiMap<float, QDate>::iterator it;
            QMultiMap<float, QDate>::iterator it_end;

            QMultiMap<float, QDate> ahilist;
            int baddays = 0;

            for (QDate date = first; date <= last; date = date.addDays(1)) {
                Day * day = p_profile->GetDay(date, MT_CPAP);
                if (!day) continue;

                float ahi = rdi ? day->calcRDI() : day->calcAHI();
                if (ahi >= 5) {
                    baddays++;
                }
                ahilist.insert(ahi, date);
            }
            html += tr("Days %1 of 5 or greater: %2").arg(ahitxt).arg(baddays) + "<br><br>";


            if (ahilist.size() > (show_records * 2)) {
                it = ahilist.begin();
                it_end = ahilist.end();

                html += "<b>"+tr("Best %1").arg(ahitxt)+"</b><br>";

                for (int i=0; (i<show_records) && (it != it_end); ++i, ++it) {
                    html += QString("<a href='daily=%1'>").arg(it.value().toString(Qt::ISODate))
                            + tr("Date: %1 %2: %3").arg(it.value().toString(QLocale::system().dateFormat(QLocale::ShortFormat))).arg(ahitxt).arg(it.key(), 0, 'f', 2) + "</a><br>";

                }

                html += "<br>";

                html += "<b>"+tr("Worst %1").arg(ahitxt)+"</b><br>";

                // it = ahilist.end() - 1; error: 'operator-' is deprecated:
                it = ahilist.end(); --it;
                it_end = ahilist.begin();
                for (int i=0; (i<show_records) && (it != it_end); ++i, --it) {
                    html += QString("<a href='daily=%1'>").arg(it.value().toString(Qt::ISODate))
                        + tr("Date: %1 %2: %3").arg(it.value().toString(QLocale::system().dateFormat(QLocale::ShortFormat))).arg(ahitxt).arg(it.key(), 0, 'f', 2) + "</a><br>";

                }

                html += "<br>";
            }

            /////////////////////////////////////////////////////////////////////////////////////
            /// Flow Limitation Records
            /////////////////////////////////////////////////////////////////////////////////////

            ahilist.clear();
            for (QDate date = first; date <= last; date = date.addDays(1)) {
                Day * day = p_profile->GetDay(date, MT_CPAP);
                if (!day) continue;

                float val = 0;
                if (day->channelHasData(CPAP_FlowLimit)) {
                    val = day->calcIdx(CPAP_FlowLimit);
                } else if (day->channelHasData(CPAP_FLG)) {
                    // Use 90th percentile
                    val = day->calcPercentile(CPAP_FLG);
                }
                ahilist.insert(val, date);
            }

            int cnt = 0;
            if (ahilist.size() > (show_records * 2)) {
                it = ahilist.begin();
                it_end = ahilist.end();

                html += "<b>"+tr("Best Flow Limitation")+"</b><br>";

                for (int i=0; (i<show_records) && (it != it_end); ++i, ++it) {
                    html += QString("<a href='daily=%1'>").arg(it.value().toString(Qt::ISODate))
                        +tr("Date: %1 FL: %2").arg(it.value().toString(QLocale::system().dateFormat(QLocale::ShortFormat))).arg(it.key(), 0, 'f', 2) + "</a><br>";

                }

                html += "<br>";

                html += "<b>"+tr("Worst Flow Limitation")+"</b><br>";

                it = ahilist.end(); --it;
                it_end = ahilist.begin();
                for (int i=0; (i<show_records) && (it != it_end); ++i, --it) {
                    if (it.key() > 0) {
                        html += QString("<a href='daily=%1'>").arg(it.value().toString(Qt::ISODate))
                            +tr("Date: %1 FL: %2").arg(it.value().toString(QLocale::system().dateFormat(QLocale::ShortFormat))).arg(it.key(), 0, 'f', 2) + "</a><br>";
                        cnt++;
                    }
                }
                if (cnt == 0) {
                    html+= "<i>"+tr("No Flow Limitation on record")+"</i><br>";
                }

                html += "<br>";
            }

            /////////////////////////////////////////////////////////////////////////////////////
            /// Large Leak Records
            /////////////////////////////////////////////////////////////////////////////////////

            ahilist.clear();
            for (QDate date = first; date <= last; date = date.addDays(1)) {
                Day * day = p_profile->GetDay(date, MT_CPAP);
                if (!day) continue;

                float leak = day->calcPON(CPAP_LargeLeak);
                ahilist.insert(leak, date);
            }

            cnt = 0;
            if (ahilist.size() > (show_records * 2)) {
                html += "<b>"+tr("Worst Large Leaks")+"</b><br>";

                it = ahilist.end(); --it;
                it_end = ahilist.begin();

                for (int i=0; (i<show_records) && (it != it_end); ++i, --it) {
                    if (it.key() > 0) {
                        html += QString("<a href='daily=%1'>").arg(it.value().toString(Qt::ISODate))
                            +tr("Date: %1 Leak: %2%").arg(it.value().toString(QLocale::system().dateFormat(QLocale::ShortFormat))).arg(it.key(), 0, 'f', 2) + "</a><br>";
                        cnt++;
                    }

                }
                if (cnt == 0) {
                    html+= "<i>"+tr("No Large Leaks on record")+"</i><br>";
                }

                html += "<br>";
            }


            /////////////////////////////////////////////////////////////////////////////////////
            /// CSR Records
            /////////////////////////////////////////////////////////////////////////////////////

            cnt = 0;
            if (p_profile->hasChannel(CPAP_CSR)) {
                ahilist.clear();
                for (QDate date = first; date <= last; date = date.addDays(1)) {
                    Day * day = p_profile->GetDay(date, MT_CPAP);
                    if (!day) continue;

                    float leak = day->calcPON(CPAP_CSR);
                    ahilist.insert(leak, date);
                }

                if (ahilist.size() > (show_records * 2)) {
                    html += "<b>"+tr("Worst CSR")+"</b><br>";

                    it = ahilist.end(); --it;
                    it_end = ahilist.begin();
                    for (int i=0; (i<show_records) && (it != it_end); ++i, --it) {

                        if (it.key() > 0) {
                            html += QString("<a href='daily=%1'>").arg(it.value().toString(Qt::ISODate))
                                +tr("Date: %1 CSR: %2%").arg(it.value().toString(QLocale::system().dateFormat(QLocale::ShortFormat))).arg(it.key(), 0, 'f', 2) + "</a><br>";
                            cnt++;
                        }
                    }
                    if (cnt == 0) {
                        html+= "<i>"+tr("No CSR on record")+"</i><br>";
                    }

                    html += "<br>";
                }
            }
            if (p_profile->hasChannel(CPAP_PB)) {
                ahilist.clear();
                for (QDate date = first; date <= last; date = date.addDays(1)) {
                    Day * day = p_profile->GetDay(date, MT_CPAP);
                    if (!day) continue;

                    float leak = day->calcPON(CPAP_PB);
                    ahilist.insert(leak, date);
                }

                if (ahilist.size() > (show_records * 2)) {
                    html += "<b>"+tr("Worst PB")+"</b><br>";

                    it = ahilist.end(); --it;
                    it_end = ahilist.begin();
                    for (int i=0; (i < show_records) && (it != it_end); ++i, --it) {

                        if (it.key() > 0) {
                            html += QString("<a href='daily=%1'>").arg(it.value().toString(Qt::ISODate))
                                +tr("Date: %1 PB: %2%").arg(it.value().toString(QLocale::system().dateFormat(QLocale::ShortFormat))).arg(it.key(), 0, 'f', 2) + "</a><br>";
                            cnt++;
                        }
                    }
                    if (cnt == 0) {
                        html+= "<i>"+tr("No PB on record")+"</i><br>";
                    }

                    html += "<br>";
                }
            }

        } else {
            html += "<br><b>"+tr("Want more information?")+"</b><br>";
            html += "<i>"+tr("OSCAR needs all summary data loaded to calculate best/worst data for individual days.")+"</i><br><br>";
            html += "<i>"+tr("Please enable Pre-Load Summaries checkbox in preferences to make sure this data is available.")+"</i><br><br>";
        }


        /////////////////////////////////////////////////////////////////////////////////////
        /// Sort the RX list to get best and worst settings.
        /////////////////////////////////////////////////////////////////////////////////////
        QList<RXItem *> list;
        QMap<QDate, RXItem>::iterator ri_end = rxitems.end();
        QMap<QDate, RXItem>::iterator ri;

        for (ri = rxitems.begin(); ri != ri_end; ++ri) {
            list.append(&ri.value());
        }

        std::sort(list.begin(), list.end(), rxAHILessThan);


        if (list.size() >= 2) {
            html += "<b>"+tr("Best Device Setting")+"</b><br>";
            const RXItem & rxbest = *list.at(0);
            html += QString("<a href='overview=%1,%2'>").arg(rxbest.start.toString(Qt::ISODate)).arg(rxbest.end.toString(Qt::ISODate)) +
                tr("Date: %1 - %2").arg(rxbest.start.toString(QLocale::system().dateFormat(QLocale::ShortFormat))).arg(rxbest.end.toString(QLocale::system().dateFormat(QLocale::ShortFormat))) + "</a><br>";
            html += QString("%1").arg(rxbest.machine->model()) + "<br>";
            html += QString("Serial: %1").arg(rxbest.machine->serial()) + "<br>";
            html += QString("%1: %2").arg(ahitxt).arg(rdi ? double(rxbest.rdi) / rxbest.hours : double(rxbest.ahi) / rxbest.hours, 0, 'f', 2) + "<br>";
            html += tr("Total Hours: %1").arg(rxbest.hours, 0, 'f', 2) + "<br>";
            html += QString("%1").arg(rxbest.pressure) + "<br>";
            html += QString("%1").arg(formatRelief(rxbest.relief)) + "<br>";
            html += "<br>";

            html += "<b>"+tr("Worst Device Setting")+"</b><br>";
            const RXItem & rxworst = *list.at(list.size() -1);
            html += QString("<a href='overview=%1,%2'>").arg(rxworst.start.toString(Qt::ISODate)).arg(rxworst.end.toString(Qt::ISODate)) +
                    tr("Date: %1 - %2").arg(rxworst.start.toString(QLocale::system().dateFormat(QLocale::ShortFormat))).arg(rxworst.end.toString(QLocale::system().dateFormat(QLocale::ShortFormat))) + "</a><br>";
            html += QString("%1").arg(rxworst.machine->model()) + "<br>";
            html += QString("Serial: %1").arg(rxworst.machine->serial()) + "<br>";
            html += QString("%1: %2").arg(ahitxt).arg(rdi ? double(rxworst.rdi) / rxworst.hours : double(rxworst.ahi) / rxworst.hours, 0, 'f', 2) + "<br>";
            html += tr("Total Hours: %1").arg(rxworst.hours, 0, 'f', 2) + "<br>";

            html += QString("%1").arg(rxworst.pressure) + "<br>";
            html += QString("%1").arg(formatRelief(rxworst.relief)) + "<br>";
        }
    }

    return html;
}

QString StatisticsRow::oximetryValue(const QList<Day *> & days, QDate start, QDate end)
{
    const int decimals = 2;
    const int totalDays = 1 + start.daysTo(end);

    if (calc == SC_TOTAL_DAYS) {
        return QString::number(totalDays);
    }
    if ((calc == SC_DAYS_W_DATA) || (calc == SC_DAYS_HEADER)) {
        return QString::number(days.size());
    }
    if (days.isEmpty()) {
        return "-";
    }
    if (calc == SC_DAYS_WO_DATA) {
        return QString::number(totalDays - days.size());
    }

    ChannelID code = channel();
    if (code == NoChannel) {
        return "-";
    }

    // The same sums as Profile::calcWavg(), calcMin(), calcMax(), calcCount(), calcSum()
    // and calcHours() make over the days of a device type, here over the oximetry days.
    double weighted = 0, weight = 0;    // average: each day weighted by its hours
    double hours = 0;                   // hours of oximetry, for the indices
    double count = 0, seconds = 0;
    EventDataType lowest = 0, highest = 0;
    bool recorded = false;
    for (Day * day : days) {
        hours += day->oximetryHours();
        count += day->count(code);
        seconds += day->sum(code);
        // A night can have one of SpO2 and pulse without the other: it is no part of the
        // average, minimum or maximum of the one it does not have.
        if (!day->channelHasRecordedData(code)) {
            continue;
        }
        // Weighted by the hours of the device that recorded the oximetry, not by the
        // hours of every device that was used that night.
        const EventDataType dayHours = day->oximetryHours();
        weighted += day->wavg(code) * dayHours;
        weight += dayHours;
        const EventDataType dayMin = day->Min(code);
        const EventDataType dayMax = day->Max(code);
        if (!recorded || (dayMin < lowest)) { lowest = dayMin; }
        if (!recorded || (dayMax > highest)) { highest = dayMax; }
        recorded = true;
    }

    QString fmt = "%1";
    double val = 0;
    switch (calc) {
    case SC_WAVG:
        if (weight <= 0) { return "-"; }
        val = weighted / weight;
        break;
    case SC_MIN:
        if (!recorded) { return "-"; }
        val = lowest;
        break;
    case SC_MAX:
        if (!recorded) { return "-"; }
        val = highest;
        break;
    case SC_CPH:
        if (hours <= 0) { return "-"; }
        val = count / hours;
        break;
    case SC_SPH:
        if (hours <= 0) { return "-"; }
        fmt += "%";
        val = 100.0 / hours * seconds / 3600.0;
        break;
    default:
        // No Oximeter Statistics row uses the other calculations.
        return "-";
    }

    return fmt.arg(val, 0, 'f', decimals);
}

QString StatisticsRow::value(QDate start, QDate end)
{
    const int decimals=2;
    QString value;
    float percentile=p_profile->general->prefCalcPercentile()/100.0;    // Pholynyk, 10Mar2016
    EventDataType percent = percentile;                                 // was 0.90F

    float  daysUsed=0;
    { // hide days to prevent divide by zero crashes.
        // Use integer values here
        int  days = p_profile->countDays(type, start, end);

        //  HAndle number of days
       //  with no divide - avoid divide by zero
        if (calc == SC_TOTAL_DAYS) {
            //Always return value immediately
            return  QString::number(1+start.daysTo(end));
        } else if (calc == SC_DAYS_W_DATA) {
            //Always return value immediately
            return  QString::number(days);
        } else if (calc == SC_DAYS_HEADER) {
            return  QString::number(days);
        }

        daysUsed = (float)days;
        if (days==0) return "-";
    }
    // daysUsed is always non-zero ;

    // Handle special data sources first
    if (calc == SC_AHI_RDI) {
        value = QString("%1").arg(calcAHI(start, end), 0, 'f', decimals);
    } else if (calc == SC_AHI_ONLY) {
        value = QString("%1").arg((calcAHIorRDI(start, end, RDI_MODE::RM_AHI)), 0, 'f', decimals);
    } else if (calc == SC_OAHI || calc == SC_CAHI) {
        // Shown only when every CPAP day in the period comes from a device that splits
        // hypopneas by mechanism; a mixed period would restate AHI for the other
        // device's days, or break OAHI + CAHI == AHI for this column (GitLab #261).
        int capable, total;
        mechanismDays(start, end, capable, total);
        if (capable == total) {
            EventDataType index = (calc == SC_OAHI) ? calcOAHI(start, end) : calcCAHI(start, end);
            value = QString("%1").arg(index, 0, 'f', decimals);
        } else {
            value = QString("<span title='%1'>-</span>")
                        .arg(QObject::tr("Not available for all devices in this period"));
        }
    } else if (calc == SC_MEDIAN_HOURS) {
        EventDataType median = calcMedian(start, end,  &getHours );
        if (median==MEDIAN_NULL) { value = QString("-"); } else {
            value = QString("%1").arg(formatTime(median));
        }
    } else if (calc == SC_MEDIAN_AHI) {
        EventDataType median = calcMedian(start, end,  &getAHI );
        if (median==MEDIAN_NULL) { value = QString("-"); } else {
            value = QString("%1").arg(median, 0, 'f', decimals);
        }
    } else if (calc == SC_DAYS_WO_DATA) {
        value = QString::number((1+start.daysTo(end)) - daysUsed);
    } else if (calc == SC_USED_DAY_PERCENT) {
        value = QString("%1%").arg( ( (
            ((100.0*(EventDataType)p_profile->countCompliantDays(type, start, end )) / (EventDataType)daysUsed) )
            ), 0, 'f', decimals);
    } else if (calc == SC_DAYS_LT_COMPLAINCE_HOURS) {
        int value1 =  ( daysUsed - p_profile->countCompliantDays(type, start, end ) );
        if (value1<0) value1 =0;
        value = QString::number(value1);
    } else if (calc == SC_HOURS) {
        value = formatTime(p_profile->calcHours(type, start, end) / daysUsed);
    } else if (calc == SC_TOTAL_DAYS_PERCENT) {
        float daysCompliant = p_profile->countCompliantDays(type, start, end );
        int daysTotal = 1+start.daysTo(end);
        float p = (100.0 *daysCompliant / (float)daysTotal) ;
        value = QString("%1%").arg(p, 0, 'f', 2);
    } else if (calc == SC_DAYS_GE_COMPLIANCE_HOURS) {
        value =  QString::number(p_profile->countCompliantDays(type, start, end ));
    } else if ((calc == SC_COLUMNHEADERS) || (calc == SC_SUBHEADING) || (calc == SC_UNDEFINED))  {
    } else {
        //
        ChannelID code=channel();

        // A measurement with nothing recorded in this column's period has no value to show;
        // "-" rather than 0.00, as the Oximeter section does (GitLab #438).
        if ((code != NoChannel) && isMeasurementRow(calc)
                && !p_profile->channelHasRecordedData(code, type, start, end)) {
            return "-";
        }

        EventDataType val = 0;
        QString fmt = "%1";
        if (code != NoChannel) {
            switch(calc) {
            case SC_AVG:
                val = p_profile->calcAvg(code, type, start, end);
                break;
            case SC_WAVG:
                val = p_profile->calcWavg(code, type, start, end);
                break;
            case SC_MEDIAN:
                val = p_profile->calcPercentile(code, 0.5F, type, start, end);
                break;
            case SC_90P:
                val = p_profile->calcPercentile(code, percent, type, start, end);
                break;
            case SC_MIN:
                val = p_profile->calcMin(code, type, start, end);
                break;
            case SC_MAX:
                val = p_profile->calcMax(code, type, start, end);
                break;
            case SC_CPH:
                val = p_profile->calcCount(code, type, start, end) / p_profile->calcHours(type, start, end);
                break;
            case SC_SPH:
                fmt += "%";
                val = 100.0 / p_profile->calcHours(type, start, end) * p_profile->calcSum(code, type, start, end) / 3600.0;
                break;
            case SC_ABOVE: {
                fmt += "%";
                // The leak redline preference, not the Leak channel's upper threshold: the
                // Daily page sets that threshold only while the redline is shown, and leaves
                // it 0 otherwise, which made every reading count as above it.
                const EventDataType threshold = (code == CPAP_Leak) ? p_profile->cpap->leakRedline()
                                                                    : schema::channel[code].upperThreshold();
                if (threshold <= 0) {
                    return "-";
                }
                val = 100.0 / p_profile->calcHours(type, start, end) * (p_profile->calcAboveThreshold(code, threshold, type, start, end) / 60.0);
                break;
            }
            case SC_BELOW:
                fmt += "%";
                val = 100.0 / p_profile->calcHours(type, start, end) * (p_profile->calcBelowThreshold(code, schema::channel[code].lowerThreshold(), type, start, end) / 60.0);
                break;
            default:
                break;
            };
        }

        if ((val == std::numeric_limits<EventDataType>::min()) || (val == std::numeric_limits<EventDataType>::max())) {
            value = "Err";
        } else {
            // a pressure's level in the unit chosen; a count or a share of time stays
            const bool level = calc == SC_AVG || calc == SC_WAVG || calc == SC_MEDIAN || calc == SC_90P || calc == SC_MIN || calc == SC_MAX;
            value = fmt.arg(level && code != NoChannel ? schema::channel[code].display(val) : val, 0, 'f', decimals);
        }
    }
    return value;
}

QDate lastdate;
QDate firstdate;
void Statistics::resetReportDate() {
    lastdate = QDate();
    firstdate = QDate();
}
void Statistics::updateReportDate() {
    if (p_profile) {
        QDate last = lastGoodDay();
        QDate first = firstGoodDay();
        if (!first.isValid()) return;
        if (!last.isValid()) return;
        if (last == lastdate  && first == firstdate) return;
        p_profile->general->setStatReportRangeStart(first);
        p_profile->general->setStatReportRangeEnd(last);
        p_profile->general->setStatReportDate(last);
        lastdate = last;
        firstdate = first;
    }
}
