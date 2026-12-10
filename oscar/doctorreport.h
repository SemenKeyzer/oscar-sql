/* Doctor Report Header
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef DOCTORREPORT_H
#define DOCTORREPORT_H

#include <QFont>
#include <QHash>

#include <QColor>

class QPainter;
class QPrinter;
#include <QCoreApplication>
#include <QDate>
#include <QImage>
#include <QList>
#include <QRect>
#include <QSize>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <QVector>
#include <limits>

#include "settingscomparison.h"

//! The one-page report for the doctor: how the therapy went over a span of dates.
struct DoctorReport {
    enum Level { Unknown, Good, Attention };
    static constexpr double kAhiTarget = 5;
    static constexpr double kOdiTarget = 5;
    static constexpr double kT90Target = 5;

    static constexpr double kNoValue = std::numeric_limits<double>::quiet_NaN();

    //! One date of the period; no hours and AHI when nothing was recorded that night.
    struct Night {
        QDate date;
        double hours = kNoValue;
        double ahi = kNoValue;
    };

    // header
    QString patient;                //!< empty when personal data is hidden
    QDate birthDate;                //!< invalid when hidden or unknown
    QStringList cpapDevices;
    QString oximeter;               //!< empty without oximetry in the period
    QDate from;
    QDate to;
    int nights = 0;                 //!< nights with CPAP data
    int oximetryNights = 0;
    QString currentSettings;        //!< empty when unknown
    QDate settingsSince;

    // totals
    double meanHours = kNoValue;
    int compliantNights = 0;
    double complianceHours = 4;
    QString ahiName = QStringLiteral("AHI");
    double deviceAhi = kNoValue;
    int correctedNights = 0;                   //!< nights with manual scoring (deviceAhi is corrected)
    double deviceAhiUncorrected = kNoValue;    //!< the device's own AHI over the same nights
    double analysisAhi = kNoValue;
    double flowLimitation = kNoValue;
    double flowLimitationMinutes = kNoValue;   //!< per night with flow limitation scored
    double flowLimitedBreaths = kNoValue;      //!< % of scored breaths
    double glasgow = kNoValue;                 //!< Glasgow Index, original and adapted
    double glasgowAdapted = kNoValue;
    double leak = kNoValue;
    QString leakUnits;
    double leakRedline = 0;         //!< 0: none set
    double pressure = kNoValue;
    QString pressureUnits;
    double percentile = 95;
    double odi3 = kNoValue;
    double below90 = kNoValue;
    int analysisMissing = 0;        //!< CPAP nights without an up-to-date analysis
    bool glasgowShown = true;       //!< false: Preferences → Analysis leaves the Glasgow Index out
    bool analysisShown = true;      //!< false: the "OSCAR analysis" switch is off, the page leaves it out

    QVector<Night> nightList;       //!< every date of the period, oldest first
    QList<QDate> settingsChanges;   //!< nights a new settings period started on
    QList<SettingsComparison::Row> comparison;
    bool showDevice = false;

    //! Dates in the period, nights without data included.
    int days() const { return from.isValid() && to.isValid() ? int(from.daysTo(to)) + 1 : 0; }
    Level usageLevel() const;
    Level ahiLevel() const;
    Level leakLevel() const;
    Level odiLevel() const;
    Level below90Level() const;

    // DoctorReport::tr(), so lupdate finds the page's texts; last, as the macro ends in private:
    Q_DECLARE_TR_FUNCTIONS(DoctorReport)
};

//! Turns a DoctorReport into the chart, the page and the PDF.
namespace DoctorReportPage {

//! Where the chart puts things, for drawing and for tests.
struct ChartLayout {
    QRect ahi;              //!< the AHI bars' area
    QRect hours;            //!< the hours bars' area
    double column = 0;      //!< width of one night
    int left = 0;           //!< x of the first night
};

ChartLayout chartLayout(const QSize &size, int nights);
//! Colour of the hours bars at or above the compliance hours.
QColor hoursColor();
//! Colour of the lines where the settings changed.
QColor changeColor();
//! AHI (top) and hours of use (bottom) for every night, settings changes as grey lines.
QImage chart(const DoctorReport &report, const QSize &size);

//! The whole page; the chart is the image at \a chartUrl, shown \a chartSize big.
QString html(const DoctorReport &report, const QString &chartUrl, const QSizeF &chartSize);
//! Writes the page as an A4 PDF at \a path; false, with \a error set, when that failed.
bool writePdf(const DoctorReport &report, const QString &path, QString *error = nullptr);
struct Layout {
    QString content;
    QFont font;
    QHash<QString, QImage> images;
    int pages = 0;
};

Layout layout(QPrinter &printer, const DoctorReport &report, bool footer);
//! Draws the page on \a printer with \a painter (already begun), from its current page or from
//! a new one; returns the number of pages drawn.
int paintPage(QPainter &painter, QPrinter &printer, const DoctorReport &report, bool startOnNewPage);

} // namespace DoctorReportPage

#endif // DOCTORREPORT_H
