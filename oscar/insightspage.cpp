/* Insights page
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "insightspage.h"

#include <cmath>

#include <QApplication>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QLabel>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QTimer>
#include <QToolTip>
#include <QVBoxLayout>

#include "SleepLib/day.h"
#include "SleepLib/insights.h"
#include "SleepLib/profiles.h"
#include "mainwindow.h"
#include "statistics.h"
#include "uikit/callout.h"
#include "uikit/label.h"
#include "uikit/panel.h"
#include "uikit/sectionheader.h"
#include "uikit/theme.h"

using namespace UiKit;
using Role = Theme::Role;

extern MainWindow *mainwin;

namespace {

// Pressure, quality and usage cover this many days up to the last CPAP night. The settings
// card takes up to this many nights on each side of the latest settings change.
const int kRangeDays = 90;

// Events by pressure: a bar that stands for fewer events than this is drawn muted.
// shortcut: a fixed count, not an interval per bar; replace if the bars get error ranges.
const int kFewEvents = 10;

// Nights to read with care: dates listed per reason before "Show all".
const int kDatesShown = 6;

QLabel *body(const QString &text, QWidget *parent, Role role = Role::Ink, bool wrap = true)
{
    return makeLabel(text, Theme::font(1.0), role, parent, wrap);
}

QLabel *bold(const QString &text, QWidget *parent, Role role = Role::Ink)
{
    return makeLabel(text, Theme::font(1.0, QFont::DemiBold), role, parent);
}

Panel *card(const QString &title, QVBoxLayout **column)
{
    auto *c = new Panel(Role::Surface, Role::Line);
    c->setShadow(true);
    *column = new QVBoxLayout(c);
    (*column)->setContentsMargins(Theme::CardPadding, Theme::CardPadding - 2, Theme::CardPadding,
                                  Theme::CardPadding);
    (*column)->setSpacing(8);
    (*column)->addWidget(makeLabel(title, Theme::font(1.15, QFont::DemiBold), Role::Ink, c));
    return c;
}

QWidget *cardRow(QWidget *left, QWidget *right)
{
    auto *w = new QWidget();
    auto *row = new QHBoxLayout(w);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(Theme::CardGap);
    row->addWidget(left, 1);
    row->addWidget(right ? right : new QWidget(w), 1);
    return w;
}

QString num(double v, int decimals = 1)
{
    // Shows 0 instead of "-0.0" for a value that rounds to zero from below
    return QLocale().toString(qAbs(v) < 0.5 * std::pow(10.0, -decimals) ? 0.0 : v, 'f', decimals);
}

QString signedNum(double v)
{
    const QString s = num(v, 2);
    return (v > 0 && s != num(0, 2)) ? "+" + s : s;
}

QString nights(int n)
{
    return n == 1 ? InsightsPage::tr("1 night") : InsightsPage::tr("%1 nights").arg(n);
}

QString date(const QDate &d)
{
    return QLocale().toString(d, MedDateFormat);
}

//! \brief Nights with the same key are on one device, as Statistics groups them
QString deviceKey(Machine *m)
{
    if (!m) return QString();
    return AppSetting->combineSimilarMachines() ? m->brand() : m->loaderName() + m->serial();
}

QString deviceName(Machine *m)
{
    return m ? (m->brand() + " " + m->model()).trimmed() : QString();
}

//! \brief Every CPAP night with event data, oldest first, with its settings and device.
QVector<Insights::SettingsNight> settingsNights(QMap<QString, Machine *> *devices)
{
    const bool rdi = p_profile->general->calculateRDI();
    QVector<Insights::SettingsNight> out;
    const QMap<QDate, RXItem> items = Statistics().settingsPeriods();
    for (const RXItem &rx : items) {
        const QString dev = deviceKey(rx.machine);
        devices->insert(dev, rx.machine);
        for (auto it = rx.dates.cbegin(); it != rx.dates.cend(); ++it) {
            Day *day = it.value();
            // RXChanges.cache can hold dates whose day was since deleted or purged
            if (!day) continue;
            const double h = day->hours(MT_CPAP);
            if (h <= 0) continue;
            double e = day->count(AllAhiChannels);
            if (rdi) e += day->count(CPAP_RERA);
            out.append({it.key(), {rx.mode, rx.pressure, rx.relief}, dev, {e, h}});
        }
    }
    std::sort(out.begin(), out.end(), [](const Insights::SettingsNight &a,
                                         const Insights::SettingsNight &b) { return a.date < b.date; });
    return out;
}

QWidget *header(const QDate &first, const QDate &last)
{
    auto *w = new QWidget();
    auto *row = new QHBoxLayout(w);
    row->setContentsMargins(0, 0, 0, 0);
    auto *text = new QVBoxLayout();
    text->setSpacing(2);
    text->addWidget(makeLabel(InsightsPage::tr("Insights"), Theme::font(1.9, QFont::DemiBold),
                              Role::Ink, w));
    text->addWidget(makeLabel(InsightsPage::tr("Patterns across many nights. For one night, use Daily."),
                              Theme::font(1.15), Role::Ink2, w));
    row->addLayout(text, 1);
    if (first.isValid()) {
        row->addWidget(bold(InsightsPage::tr("Last %1 days: %2 – %3").arg(kRangeDays)
                            .arg(date(first), date(last)), w, Role::Ink2),
                       0, Qt::AlignRight | Qt::AlignBottom);
    }
    return w;
}

//! \brief Warning card, shown under the header, that marks the page as experimental
QWidget *experimentalNotice()
{
    return new Callout(Callout::Kind::Warning, InsightsPage::tr("EXPERIMENTAL FEATURE"),
                       InsightsPage::tr("Insights is new and still being tested. What it shows and how "
                                        "it is worked out may change in later versions. Check anything "
                                        "that matters against Daily and Statistics."));
}

//! \brief A small bar chart in the theme's colours, with a scale from 0 to its highest value.
class BarChart : public QWidget
{
public:
    struct Bar { double value; Role colour; };
    struct Level { int first, last; double value; };    //!< a line across bars first..last

    QVector<Bar> bars;
    QVector<Level> levels;
    QVector<QPair<int, QString>> ticks;     //!< text under a bar; an earlier one wins the space
    int tickLines = 1;                      //!< lines of text in a tick
    int marker = -1;                        //!< a dashed line before this bar
    bool showValues = false;                //!< print each bar's value above it
    int scaleDecimals = 1;                  //!< decimals of the scale's highest value
    QVector<QDate> dates;                   //!< each bar's night: hover shows it, a click opens it in Daily
    QString valueName;                      //!< the values' name in the hover text, e.g. "AHI"

    explicit BarChart(QWidget *parent) : QWidget(parent)
    {
        setMinimumHeight(170);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setMouseTracking(true);
    }

protected:
    double scaleTop() const
    {
        double top = 0;
        for (const Bar &b : bars) top = qMax(top, b.value);
        for (const Level &l : levels) top = qMax(top, l.value);
        return top <= 0 ? 1 : top;
    }

    //! \brief The bars' area; the scale's text and the ticks are outside it
    QRectF plotRect(const QFontMetricsF &fm) const
    {
        const double left = fm.horizontalAdvance(num(scaleTop(), scaleDecimals)) + 8;
        return QRectF(left, fm.height() + 4, width() - left - 2,
                      height() - fm.height() * (tickLines + 1) - 10);
    }

    //! \brief The bar whose slot is under pos, or -1 when there is none or the bars have no dates
    int barAt(const QPointF &pos) const
    {
        if (dates.size() != bars.size() || bars.isEmpty()) return -1;
        const QRectF plot = plotRect(QFontMetricsF(Theme::font(0.9)));
        if (!plot.contains(pos)) return -1;
        return qMin(int((pos.x() - plot.left()) / (plot.width() / bars.size())), int(bars.size()) - 1);
    }

    bool event(QEvent *e) override
    {
        if (e->type() == QEvent::ToolTip) {
            auto *help = static_cast<QHelpEvent *>(e);
            const int i = barAt(help->pos());
            if (i < 0) {
                QToolTip::hideText();
                e->ignore();
            } else {
                //: Hover text of a night's bar: its date, the value's name (AHI or RDI) and the value
                QToolTip::showText(help->globalPos(), InsightsPage::tr("%1: %2 %3")
                                   .arg(date(dates[i]), valueName, num(bars[i].value, 2)), this);
            }
            return true;
        }
        return QWidget::event(e);
    }

    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (barAt(e->position()) >= 0) setCursor(Qt::PointingHandCursor);
        else unsetCursor();
    }

    void mouseReleaseEvent(QMouseEvent *e) override
    {
        const int i = e->button() == Qt::LeftButton ? barAt(e->position()) : -1;
        if (i < 0) return;
        const QString link = "daily=" + dates[i].toString(Qt::ISODate);
        QTimer::singleShot(0, mainwin, [link] { mainwin->sendStatsUrl(link); });
    }

    void paintEvent(QPaintEvent *) override
    {
        if (bars.isEmpty()) return;
        QPainter p(this);
        p.setFont(Theme::font(0.9));
        const QFontMetricsF fm(p.font());
        const double top = scaleTop();
        const QString topText = num(top, scaleDecimals);
        const QRectF plot = plotRect(fm);
        const double left = plot.left();
        const double slot = plot.width() / bars.size();
        const double barWidth = qBound(1.0, slot * 0.7, 30.0);
        auto y = [&](double v) { return plot.bottom() - v / top * plot.height(); };

        // Scale: the highest value and 0
        p.setPen(Theme::color(Role::Line));
        p.drawLine(QPointF(plot.left(), plot.top()), QPointF(plot.right(), plot.top()));
        p.drawLine(QPointF(plot.left(), plot.bottom()), QPointF(plot.right(), plot.bottom()));
        p.setPen(Theme::color(Role::Ink3));
        p.drawText(QRectF(0, plot.top() - fm.height() / 2, left - 6, fm.height()),
                   Qt::AlignRight | Qt::AlignVCenter, topText);
        p.drawText(QRectF(0, plot.bottom() - fm.height() / 2, left - 6, fm.height()),
                   Qt::AlignRight | Qt::AlignVCenter, num(0, 0));

        for (int i = 0; i < bars.size(); ++i) {
            const double x = plot.left() + slot * i + (slot - barWidth) / 2;
            const double h = bars[i].value / top * plot.height();
            // A night with events still shows when its bar would round to nothing
            p.fillRect(QRectF(x, plot.bottom() - qMax(h, bars[i].value > 0 ? 1.0 : 0.0), barWidth,
                              qMax(h, bars[i].value > 0 ? 1.0 : 0.0)), Theme::color(bars[i].colour));
            const QString v = num(bars[i].value);
            if (showValues && fm.horizontalAdvance(v) < slot) {
                p.setPen(Theme::color(Role::Ink2));
                p.drawText(QRectF(plot.left() + slot * i, plot.bottom() - h - fm.height() - 1, slot,
                                  fm.height()), Qt::AlignCenter, v);
            }
        }

        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(Theme::color(Role::Ink), 2));
        for (const Level &l : levels) {
            p.drawLine(QPointF(plot.left() + slot * l.first, y(l.value)),
                       QPointF(plot.left() + slot * (l.last + 1), y(l.value)));
        }
        if (marker >= 0) {
            p.setPen(QPen(Theme::color(Role::Ink2), 1, Qt::DashLine));
            const double x = plot.left() + slot * marker;
            p.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom() + 4));
        }

        p.setPen(Theme::color(Role::Ink2));
        QVector<QRectF> used;
        for (const auto &tick : ticks) {
            double w = 0;
            const QStringList lines = tick.second.split('\n');
            for (const QString &line : lines) w = qMax(w, fm.horizontalAdvance(line));
            // Under the bar, or under the marker line when the tick is the marker's
            const double centre = plot.left() + slot * (tick.first == marker ? tick.first
                                                                             : tick.first + 0.5);
            const QRectF r(qBound(0.0, centre - w / 2, width() - w), plot.bottom() + 6, w,
                           fm.height() * tickLines);
            bool free = true;
            for (const QRectF &u : used) free = free && !u.adjusted(-8, 0, 8, 0).intersects(r);
            if (!free) continue;
            used.append(r);
            p.drawText(r, Qt::AlignHCenter | Qt::AlignTop, tick.second);
        }
    }
};

//! \brief A swatch and its meaning, for a chart's legend; line draws it as a level line
void addLegend(QHBoxLayout *row, Role colour, const QString &text, QWidget *parent, bool line = false)
{
    QLabel *swatch = makeSwatch(colour, parent);
    if (line) {
        swatch->setFixedSize(14, 2);
        swatch->setStyleSheet(QString("QLabel { background: %1; }").arg(Theme::css(colour)));
    }
    row->addWidget(swatch, 0, Qt::AlignVCenter);
    row->addWidget(makeLabel(text, Theme::font(0.95), Role::Ink2, parent));
    row->addSpacing(10);
}

/*! \brief The latest settings change: each night's AHI on both sides of it, and whether the
           difference between the two periods is more than their night-to-night variation.

    Only the latest change is judged. Earlier ones are on the Statistics page; a verdict on
    every row of a long history would be wrong somewhere by chance alone. */
QWidget *lastChangeCard(const QVector<Insights::SettingsNight> &all,
                        const QMap<QString, Machine *> &devices, const QString &ahiText)
{
    QVBoxLayout *col;
    Panel *c = card(InsightsPage::tr("Since the latest settings change"), &col);
    const Insights::LatestChange lc = Insights::latestSettingsChange(all, kRangeDays);
    const QString device = deviceName(devices.value(all.last().device));
    if (!lc.changed) {
        col->addWidget(body(lc.otherDevices
            ? InsightsPage::tr("The settings have not changed on the %1. Nights on other devices "
                               "are not compared with it, since devices may score events "
                               "differently.").arg(device)
            : InsightsPage::tr("The settings have not changed in the data OSCAR holds."),
            c, Role::Ink2));
        return c;
    }

    // What changed
    auto *what = new QHBoxLayout();
    what->setSpacing(8);
    what->addWidget(bold(InsightsPage::tr("Changed on %1").arg(date(lc.after.first().date)), c));
    const QStringList names = { InsightsPage::tr("Mode"), InsightsPage::tr("Pressure"),
                                InsightsPage::tr("Relief") };
    const QStringList &is = lc.after.first().settings, &was = lc.settingsBefore;
    for (int i = 0; i < is.size(); ++i) {
        if (is[i] == was[i]) continue;
        //: A setting's name, its old value and its new value, e.g. "Pressure: 7-12 → 8-14"
        what->addWidget(makeChip(InsightsPage::tr("%1: %2 → %3").arg(names[i], was[i], is[i]),
                                 Role::AccentInk, Role::AccentSoft, c));
    }
    what->addStretch(1);
    col->addLayout(what);

    QVector<Insights::NightCount> before, after;
    for (const Insights::SettingsNight &n : lc.before) before.append(n.count);
    for (const Insights::SettingsNight &n : lc.after) after.append(n.count);
    const Insights::RxComparison cmp = Insights::compareRxPeriods(before, after);

    auto *chart = new BarChart(c);
    for (const Insights::NightCount &n : before) chart->bars.append({n.events / n.hours, Role::Ink3});
    for (const Insights::NightCount &n : after) chart->bars.append({n.events / n.hours, Role::AccentInk});
    chart->marker = before.size();
    for (const Insights::SettingsNight &n : lc.before) chart->dates.append(n.date);
    for (const Insights::SettingsNight &n : lc.after) chart->dates.append(n.date);
    chart->valueName = ahiText;
    chart->scaleDecimals = 2;               // as Daily shows AHI
    chart->ticks = { { before.size(), date(lc.after.first().date) },
                     { 0, date(lc.before.first().date) },
                     { before.size() + after.size() - 1, date(lc.after.last().date) } };
    if (cmp.valid) {
        chart->levels = { { 0, int(before.size()) - 1, cmp.ahiBefore },
                          { int(before.size()), int(before.size() + after.size()) - 1, cmp.ahiAfter } };
    }
    col->addWidget(chart);

    auto *legend = new QHBoxLayout();
    legend->setSpacing(6);
    addLegend(legend, Role::Ink3, InsightsPage::tr("%1 of a night before the change").arg(ahiText), c);
    addLegend(legend, Role::AccentInk, InsightsPage::tr("after it"), c);
    if (cmp.valid) {
        addLegend(legend, Role::Ink, InsightsPage::tr("%1 of all the nights on that side").arg(ahiText), c,
                  true);
    }
    legend->addStretch(1);
    col->addLayout(legend);

    // The result, then the numbers behind it
    QString tag, text, detail;
    Role fg = Role::Warn, bg = Role::WarnSoft;
    const QString from = num(cmp.ahiBefore, 2), to = num(cmp.ahiAfter, 2);
    if (after.size() < Insights::kRxMinNights) {
        tag = InsightsPage::tr("Too early");
        text = InsightsPage::tr("%1 since the change. A comparison needs at least %2.")
               .arg(nights(after.size())).arg(Insights::kRxMinNights);
    } else if (!cmp.valid) {
        tag = InsightsPage::tr("No comparison");
        text = InsightsPage::tr("The settings before the change were used for only %1. A comparison "
                                "needs at least %2.").arg(nights(before.size())).arg(Insights::kRxMinNights);
    } else {
        switch (cmp.label) {
        case Insights::ChangeLabel::NoComparison:
            break;
        case Insights::ChangeLabel::Lower:
            tag = InsightsPage::tr("Lower");
            fg = Role::Good; bg = Role::GoodSoft;
            text = InsightsPage::tr("%1 was lower after the change: %2 before, %3 after. The difference "
                                    "is more than the nights vary among themselves.").arg(ahiText, from, to);
            break;
        case Insights::ChangeLabel::Higher:
            tag = InsightsPage::tr("Higher");
            fg = Role::Bad; bg = Role::BadSoft;
            text = InsightsPage::tr("%1 was higher after the change: %2 before, %3 after. The difference "
                                    "is more than the nights vary among themselves.").arg(ahiText, from, to);
            break;
        case Insights::ChangeLabel::Within:
            tag = InsightsPage::tr("Little or no change");
            fg = Role::Neutral; bg = Role::NeutralSoft;
            text = InsightsPage::tr("%1 was %2 before and %3 after: a difference of less than %4 "
                                    "events/h either way.")
                   .arg(ahiText, from, to, num(Insights::kMinAhiChange));
            break;
        case Insights::ChangeLabel::Unclear:
            tag = InsightsPage::tr("Can't say yet");
            text = InsightsPage::tr("%1 was %2 before and %3 after, but the nights vary too much to "
                                    "say whether that is a real difference.").arg(ahiText, from, to);
            if (after.size() < kRangeDays && after.size() < before.size()) {
                text += " " + InsightsPage::tr("More nights on these settings may settle it.");
            }
            break;
        }
        detail = InsightsPage::tr("Difference %1 events/h, likely between %2 and %3 (95% range). "
                                  "%4 before, %5 after.")
                 .arg(signedNum(cmp.ahiAfter - cmp.ahiBefore), signedNum(cmp.ciLow),
                      signedNum(cmp.ciHigh), nights(before.size()), nights(after.size()));
    }
    auto *result = new QHBoxLayout();
    result->setSpacing(8);
    result->addWidget(makeChip(tag, fg, bg, c), 0, Qt::AlignTop);
    auto *texts = new QVBoxLayout();
    texts->setSpacing(1);
    texts->addWidget(body(text, c));
    if (!detail.isEmpty()) {
        QLabel *d = makeLabel(detail, Theme::font(0.95), Role::Ink3, c, true);
        d->setToolTip(InsightsPage::tr("The range allows for how much the nights on each side differ "
                                       "from each other. If it includes 0, the difference could be "
                                       "normal variation."));
        texts->addWidget(d);
    }
    result->addLayout(texts, 1);
    col->addLayout(result);
    // After the first kRangeDays nights the newest ones are left out; say which nights are used
    if (lc.after.last().date < all.last().date) {
        col->addWidget(body(InsightsPage::tr("Only the first %1 after the change are used, up to %2, "
                                            "so that both sides are close to the change.")
                                .arg(nights(lc.after.size())).arg(date(lc.after.last().date)),
                            c, Role::Ink2));
    }
    chart->setAccessibleName(InsightsPage::tr("%1 of each night before and after the change").arg(ahiText));
    chart->setAccessibleDescription(text + " " + detail);

    QString noteText = InsightsPage::tr("Up to %1 nights on each side of the change.").arg(kRangeDays);
    if (lc.otherDevices) {
        noteText += " " + InsightsPage::tr("Only nights on the %1 are used, since devices may score "
                                           "events differently.").arg(device);
    }
    noteText += " " + InsightsPage::tr("Other things may have changed at the same time (mask, weight, "
                                       "sleeping position, illness), so this shows what happened "
                                       "after the change, not what caused it. Earlier changes are "
                                       "listed in <a href='#'>Statistics</a>.");
    QLabel *note = makeLabel(noteText, Theme::font(0.95), Role::Ink3, c, true);
    note->setTextFormat(Qt::RichText);
    QObject::connect(note, &QLabel::linkActivated, note, [] { mainwin->JumpStatistics(); });
    col->addWidget(note);
    return c;
}

QWidget *pressureCards(const QList<Day *> &days)
{
    const Insights::TimeAtMax tam = Insights::timeAtMaxPressure(days);
    if (!tam.valid) return nullptr;

    QVBoxLayout *col;
    Panel *a = card(InsightsPage::tr("Time at maximum pressure"), &col);
    auto *value = new QHBoxLayout();
    value->addWidget(makeLabel(num(tam.pct) + "%", Theme::font(2.2, QFont::DemiBold), Role::Ink, a));
    value->addWidget(body(InsightsPage::tr("of mask-on time"), a, Role::Ink2), 1, Qt::AlignBottom);
    col->addLayout(value);
    col->addWidget(body(InsightsPage::tr("Time within %1 %2 of the maximum pressure setting (IPAP for "
                                         "automatic bilevel).").arg(num(Insights::kAtMaxToleranceCmH2O))
                        .arg(STR_UNIT_CMH2O), a, Role::Ink2));
    col->addStretch(1);

    // Loads each session's events: the slow part of the page
    const Insights::EventsAtPressure eap = Insights::eventsAtPressure(days);
    Panel *b = card(InsightsPage::tr("Events by pressure"), &col);
    col->addWidget(body(InsightsPage::tr("Obstructive apneas and hypopneas per hour at each pressure "
                                         "(%1), by the pressure when each began (EPAP for automatic "
                                         "bilevel). Under each pressure: the hours spent at it.")
                        .arg(STR_UNIT_CMH2O), b, Role::Ink2));
    auto *chart = new BarChart(b);
    chart->showValues = true;
    chart->tickLines = 2;
    QStringList spoken;
    bool few = false;
    for (auto it = eap.bins.cbegin(); it != eap.bins.cend(); ++it) {
        if (it->hours < Insights::kMinBinHours) continue;
        const double rate = it->events / it->hours;
        //: Under a bar: a pressure, and below it the hours spent at that pressure
        chart->ticks.append({ int(chart->bars.size()), InsightsPage::tr("%1\n%2 h").arg(it.key())
                                                        .arg(num(it->hours, 0)) });
        // A rate from a handful of events can be far off, so its bar is drawn muted
        if (it->events < kFewEvents) few = true;
        chart->bars.append({ rate, it->events < kFewEvents ? Role::Ink3 : Role::AccentInk });
        spoken << InsightsPage::tr("%1 %2: %3 events/h in %4 h").arg(it.key()).arg(STR_UNIT_CMH2O)
                  .arg(num(rate), num(it->hours, 0));
    }
    if (chart->bars.isEmpty()) {
        delete chart;
        col->addWidget(body(InsightsPage::tr("Not enough time at any one pressure yet."), b, Role::Ink3));
    } else {
        chart->setAccessibleName(InsightsPage::tr("Events per hour at each pressure"));
        chart->setAccessibleDescription(spoken.join("; "));
        col->addWidget(chart);
        if (few) {
            auto *legend = new QHBoxLayout();
            legend->setSpacing(6);
            addLegend(legend, Role::Ink3, InsightsPage::tr("Fewer than %1 events: too few to rely on")
                                          .arg(kFewEvents), b);
            legend->addStretch(1);
            col->addLayout(legend);
        }
    }
    col->addWidget(makeLabel(InsightsPage::tr("Pressures used for less than %1 hours are left out.")
                             .arg(num(Insights::kMinBinHours)), Theme::font(0.95), Role::Ink3, b, true));
    col->addStretch(1);
    return cardRow(a, b);
}

QWidget *qualityCard(const QList<Day *> &days, const QString &ahiText)
{
    QList<QDate> leak, shortNights, fragmented, summary;
    int any = 0;
    for (auto it = days.crbegin(); it != days.crend(); ++it) {
        const Insights::QualityFlags f = Insights::qualityFlags(*it);
        const QDate d = (*it)->date();
        if (f.largeLeak) leak << d;
        if (f.shortNight) shortNights << d;
        if (f.fragmented) fragmented << d;
        if (f.summaryOnly) summary << d;
        any += f.any();
    }

    QVBoxLayout *col;
    Panel *c = card(InsightsPage::tr("Nights to read with care"), &col);
    QString intro = InsightsPage::tr("%1 of %2 nights have a reason their %3 may be less reliable "
                                     "than it looks.").arg(any).arg(days.size()).arg(ahiText);
    if (any > 0) intro += " " + InsightsPage::tr("Click a date to open that night in Daily.");
    col->addWidget(body(intro, c, Role::Ink2));
    auto *t = new QWidget(c);
    auto *g = new QGridLayout(t);
    g->setContentsMargins(0, 2, 0, 0);
    g->setVerticalSpacing(3);
    const QList<QPair<QString, QList<QDate>>> rows = {
        { InsightsPage::tr("Large leak over %1% of the night").arg(num(Insights::kLargeLeakPct, 0)), leak },
        { InsightsPage::tr("Used less than %1 hours").arg(num(p_profile->cpap->complianceHours())),
          shortNights },
        { InsightsPage::tr("More than %1 sessions").arg(Insights::kMaxSessions), fragmented },
        { InsightsPage::tr("Summary data only"), summary },
    };
    int r = 0;
    for (const auto &row : rows) {
        const QList<QDate> &dates = row.second;
        g->addWidget(body(row.first, t, Role::Ink, false), r, 0);
        QLabel *n = bold(nights(dates.size()), t, dates.isEmpty() ? Role::Ink3 : Role::Ink);
        n->setAlignment(Qt::AlignRight);
        g->addWidget(n, r++, 1);
        if (dates.isEmpty()) continue;

        auto text = [dates](bool all) {
            // Lines wrap only between links, never inside a date
            auto unbroken = [](const QString &s) { return s.toHtmlEscaped().replace(' ', "&nbsp;"); };
            QStringList links;
            for (int i = 0; i < dates.size() && (all || i < kDatesShown); ++i) {
                links << QString("<a href='daily=%1'>%2</a>").arg(dates[i].toString(Qt::ISODate),
                                                                  unbroken(date(dates[i])));
            }
            QString s = links.join(", ");
            if (dates.size() > kDatesShown) {
                s += " " + (all ? "<a href='less'>" + unbroken(InsightsPage::tr("Show fewer")) + "</a>"
                                : "<a href='more'>" + unbroken(InsightsPage::tr("Show all %1")
                                                               .arg(dates.size())) + "</a>");
            }
            return s;
        };
        QLabel *list = makeLabel(text(false), Theme::font(0.95), Role::Ink3, t, true);
        list->setTextFormat(Qt::RichText);
        list->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
        list->setContentsMargins(0, 0, 0, 5);
        QObject::connect(list, &QLabel::linkActivated, list, [list, text](const QString &link) {
            if (link == "more" || link == "less") {
                list->setText(text(link == "more"));
            } else {
                QTimer::singleShot(0, mainwin, [link] { mainwin->sendStatsUrl(link); });
            }
        });
        g->addWidget(list, r++, 0, 1, 2);
    }
    g->setColumnStretch(0, 1);
    col->addWidget(t);
    col->addStretch(1);
    return c;
}

QWidget *usageCard(const QList<Day *> &days)
{
    const Insights::UsagePattern usage = Insights::usagePattern(days);
    if (!usage.valid) return nullptr;

    QVBoxLayout *col;
    Panel *c = card(InsightsPage::tr("Usage pattern"), &col);
    auto *g = new QGridLayout();
    g->setVerticalSpacing(3);
    const QList<QStringList> rows = {
        { InsightsPage::tr("Mask usually comes off"),
          QLocale().toString(usage.medianMaskOff, QLocale::ShortFormat) },
        { InsightsPage::tr("Spread, middle half of nights"),
          InsightsPage::tr("%1 min").arg(usage.maskOffSpreadMinutes) },
        { InsightsPage::tr("Sessions a night"), QLocale().toString(usage.medianSessions) },
    };
    for (int r = 0; r < rows.size(); ++r) {
        g->addWidget(body(rows[r][0], c, Role::Ink, false), r, 0);
        QLabel *v = bold(rows[r][1], c);
        v->setAlignment(Qt::AlignRight);
        g->addWidget(v, r, 1);
    }
    g->setColumnStretch(0, 1);
    col->addLayout(g);
    col->addStretch(1);
    return c;
}

} // namespace

InsightsPage::InsightsPage(QWidget *parent)
    : QScrollArea(parent)
{
    setFrameShape(QFrame::NoFrame);
    setWidgetResizable(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
}

void InsightsPage::invalidate()
{
    m_builtFor.clear();
    if (isVisible()) rebuild();
}

void InsightsPage::refreshIfShown()
{
    if (isVisible() && m_builtFor != dataKey()) rebuild();
}

void InsightsPage::showEvent(QShowEvent *event)
{
    QScrollArea::showEvent(event);
    if (m_builtFor.isEmpty() || m_builtFor != dataKey()) rebuild();
}

QString InsightsPage::dataKey() const
{
    if (!p_profile) return "none";
    // Hours and scored events catch imports, purges, disabled sessions and re-flagged events
    double hours = 0, events = 0;
    for (Day *day : std::as_const(p_profile->daylist)) {
        hours += day->hours(MT_CPAP);
        events += day->count(AllAhiChannels) + day->count(CPAP_RERA);
    }
    return QString("%1|%2|%3|%4|%5|%6|%7|%8|%9|%10")
           .arg(quintptr(p_profile)).arg(p_profile->daylist.size()).arg(hours, 0, 'f', 4)
           .arg(events, 0, 'f', 2).arg(p_profile->cpap->leakRedline())
           .arg(p_profile->general->calculateRDI()).arg(p_profile->cpap->complianceHours())
           .arg(QLocale().name())
           .arg(AppSetting->combineSimilarMachines())   // how Statistics groups the periods
           .arg(p_profile->session->daySplitTime().toString());
}

void InsightsPage::rebuild()
{
    QApplication::setOverrideCursor(Qt::WaitCursor);
    m_builtFor = dataKey();

    auto *page = new QWidget();
    page->setAutoFillBackground(true);
    QPalette pal = page->palette();
    pal.setColor(QPalette::Window, Theme::color(Role::Page));
    page->setPalette(pal);
    auto *column = new QVBoxLayout(page);
    column->setContentsMargins(Theme::PagePadding, Theme::PagePadding, Theme::PagePadding,
                               Theme::PagePadding + 8);
    column->setSpacing(Theme::SectionGap);

    const QDate last = p_profile ? p_profile->LastDay(MT_CPAP) : QDate();
    if (!last.isValid()) {
        column->addWidget(header(QDate(), QDate()));
        column->addWidget(experimentalNotice());
        column->addWidget(new Callout(Callout::Kind::Info, QString(),
                                      tr("Insights needs CPAP data. Import a night to see it here.")));
    } else {
        const QString ahiText = p_profile->general->calculateRDI() ? STR_TR_RDI : STR_TR_AHI;
        const QDate first = last.addDays(1 - kRangeDays);
        QList<Day *> days;
        for (auto it = p_profile->daylist.lowerBound(first);
             it != p_profile->daylist.cend() && it.key() <= last; ++it) {
            if (it.value() && it.value()->hours(MT_CPAP) > 0) days.append(it.value());
        }

        column->addWidget(header(first, last));
        column->addWidget(experimentalNotice());
        column->addWidget(new Callout(Callout::Kind::Info, QString(),
            tr("Insights describes what happened. It doesn't tell you what to change: talk to your "
               "clinician before changing settings.")));
        QMap<QString, Machine *> devices;
        const QVector<Insights::SettingsNight> nights = settingsNights(&devices);
        if (!nights.isEmpty()) {
            column->addWidget(new SectionHeader(tr("Settings")));
            column->addWidget(lastChangeCard(nights, devices, ahiText));
        }
        if (QWidget *pressure = pressureCards(days)) {
            column->addWidget(new SectionHeader(tr("Pressure (automatic modes), last %1 days")
                                                .arg(kRangeDays)));
            column->addWidget(pressure);
        }
        column->addWidget(new SectionHeader(tr("Data and habits, last %1 days").arg(kRangeDays)));
        column->addWidget(cardRow(qualityCard(days, ahiText), usageCard(days)));
    }
    column->addStretch(1);
    setWidget(page);    // deletes the previous content
    QApplication::restoreOverrideCursor();
}
