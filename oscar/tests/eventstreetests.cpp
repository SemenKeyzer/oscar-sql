/* Events tree Unit Tests
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "eventstreetests.h"
#include "daily.h"
#include "SleepLib/day.h"
#include "SleepLib/machine.h"
#include "SleepLib/profiles.h"
#include "SleepLib/schema.h"
#include "SleepLib/session.h"

#include <QApplication>
#include <QTemporaryDir>
#include <QTreeWidget>

namespace {

//! The evening the test nights start on
const QDate kNight(2025, 4, 25);

/*! \brief A time of day on the test night, as milliseconds since the epoch
    \details Local time, which is what the tree shows, so the expected row texts are the
    same in every time zone.
    \param hour, minute, second  local clock time
    \param daysLater             1 for a time after midnight */
qint64 clockMs(int hour, int minute, int second, int daysLater = 0)
{
    return QDateTime(kNight.addDays(daysLater), QTime(hour, minute, second)).toMSecsSinceEpoch();
}

/*! \brief A profile that is current (p_profile) for the life of the object
    \details Daily::UpdateEventsTree() reads its preferences from the current profile, and
    so does Session::enabled(). The previous profile is put back on destruction. */
class ScopedProfile
{
public:
    ScopedProfile() : m_profile(m_dir.path(), false), m_previous(p_profile) { p_profile = &m_profile; }
    ~ScopedProfile() { p_profile = m_previous; }
    Profile & profile() { return m_profile; }
private:
    QTemporaryDir m_dir;
    Profile m_profile;
    Profile *m_previous;
};

//! One event to store in a session
struct Event
{
    ChannelID code;     //!< event channel, e.g. CPAP_Obstructive
    qint64 time;        //!< time stored for the event, ms since the epoch
    int seconds;        //!< duration stored as the event's value; 0 for none
};

/*! \brief A night of CPAP sessions built in memory, with its own current profile
    \details The members are in this order so that the profile outlives the device, and
    the device outlives the day and its sessions. */
struct Night
{
    Night() : cpap(&scoped.profile(), 1)
    {
        cpap.setType(MT_CPAP);      // a device made directly has no type until told
        day.setDate(kNight);
    }

    /*! \brief Add a session with its events to the night; the day owns it
        \param startMs, endMs  session start and end, ms since the epoch
        \param events          events to store, each channel's in the order given
        \return the session */
    Session *addSession(qint64 startMs, qint64 endMs, const QList<Event> & events)
    {
        Session *sess = new Session(&cpap, SessionID(startMs / 1000));
        sess->really_set_first(startMs);
        sess->really_set_last(endMs);
        QHash<ChannelID, EventList *> lists;
        for (const Event & ev : events) {
            EventList *& list = lists[ev.code];
            if (!list) {
                list = sess->AddEventList(ev.code, EVL_Event);
            }
            list->AddEvent(ev.time, EventStoreType(ev.seconds));
        }
        sess->SetChanged(true);     // as loaders do, so that UpdateSummaries() keeps the events
        sess->UpdateSummaries();    // counts the events and tells the device its channels
        day.addSession(sess);
        return sess;
    }

    ScopedProfile scoped;
    CPAP cpap;
    Day day;
};

//! The text of each top-level row of \a tree, top to bottom
QStringList topLevelTexts(const QTreeWidget & tree)
{
    QStringList texts;
    for (int i = 0; i < tree.topLevelItemCount(); ++i) {
        texts << tree.topLevelItem(i)->text(0);
    }
    return texts;
}

//! The top-level row of \a tree with exactly this \a text, or null
QTreeWidgetItem *nodeFor(const QTreeWidget & tree, const QString & text)
{
    for (int i = 0; i < tree.topLevelItemCount(); ++i) {
        if (tree.topLevelItem(i)->text(0) == text) {
            return tree.topLevelItem(i);
        }
    }
    return nullptr;
}

//! The text of each row under \a node, top to bottom
QStringList childTexts(const QTreeWidgetItem *node)
{
    QStringList texts;
    for (int i = 0; i < node->childCount(); ++i) {
        texts << node->child(i)->text(0);
    }
    return texts;
}

//! The time each row under \a node jumps to when clicked (ms since the epoch), top to bottom
QList<qint64> childTimes(const QTreeWidgetItem *node)
{
    QList<qint64> times;
    for (int i = 0; i < node->childCount(); ++i) {
        times << node->child(i)->data(0, Qt::UserRole).toLongLong();
    }
    return times;
}

//! The text of an event type's row: the channel's full name and how many events it has
QString typeText(ChannelID code, int count)
{
    return schema::channel[code].fullname()
           + (count == 1 ? QStringLiteral(" 1 event") : QStringLiteral(" %1 events").arg(count));
}

const QString kStartTimes = QStringLiteral("Session Start Times");
const QString kEndTimes = QStringLiteral("Session End Times");

} // namespace

void EventsTreeTests::initTestCase()
{
    static int argc = 1;
    static char appName[] = "test";
    static char *argv[] = { appName, nullptr };
    m_app = new QApplication(argc, argv);
    if (CPAP_Obstructive == 0) { schema::init(); }
}

void EventsTreeTests::cleanupTestCase()
{
    delete m_app;
    m_app = nullptr;
}

// Going to a date with no data clears what the previous day left in the tree.
void EventsTreeTests::testNoDayEmptiesTree()
{
    QTreeWidget tree;
    new QTreeWidgetItem(&tree, QStringList(QStringLiteral("left by the previous day")));

    Daily::UpdateEventsTree(&tree, nullptr);

    QCOMPARE(tree.topLevelItemCount(), 0);
}

// Each event type gets a row named after the channel with its count, sorted by name; under
// it one numbered row per event with its time and duration, which jumps to the event's time.
// The session rows follow, and there is no list of all events unless it is asked for.
void EventsTreeTests::testEventTypeNodes()
{
    Night night;
    night.addSession(clockMs(22, 0, 0), clockMs(6, 0, 0, 1), {
        { CPAP_Obstructive, clockMs(22, 30, 0), 12 },
        { CPAP_ClearAirway, clockMs(22, 45, 30), 11 },
        { CPAP_Obstructive, clockMs(23, 10, 5), 20 } });
    QTreeWidget tree;

    Daily::UpdateEventsTree(&tree, &night.day);

    const QString obstructive = typeText(CPAP_Obstructive, 2);
    const QString clearAirway = typeText(CPAP_ClearAirway, 1);
    QCOMPARE(topLevelTexts(tree), QStringList({ clearAirway, obstructive, kStartTimes, kEndTimes }));

    QTreeWidgetItem *node = nodeFor(tree, obstructive);
    QVERIFY(node);
    QCOMPARE(childTexts(node), QStringList({ "#1: 22:30:00 (12)", "#2: 23:10:05 (20)" }));
    QCOMPARE(childTimes(node), QList<qint64>({ clockMs(22, 30, 0), clockMs(23, 10, 5) }));

    node = nodeFor(tree, clearAirway);
    QVERIFY(node);
    QCOMPARE(childTexts(node), QStringList({ "#1: 22:45:30 (11)" }));
    QCOMPARE(childTimes(node), QList<qint64>({ clockMs(22, 45, 30) }));
}

// An event stored without a duration shows its time only.
void EventsTreeTests::testZeroDurationHasNoSuffix()
{
    Night night;
    night.addSession(clockMs(22, 0, 0), clockMs(6, 0, 0, 1), {
        { CPAP_VSnore, clockMs(23, 0, 0), 0 } });
    QTreeWidget tree;

    Daily::UpdateEventsTree(&tree, &night.day);

    QTreeWidgetItem *node = nodeFor(tree, typeText(CPAP_VSnore, 1));
    QVERIFY(node);
    QCOMPARE(childTexts(node), QStringList({ "#1: 23:00:00" }));
}

// Event numbers are zero-padded to the width of the night's count, so the rows line up.
void EventsTreeTests::testEventNumbersPadded()
{
    Night night;
    QList<Event> events;
    for (int minute = 0; minute < 10; ++minute) {
        events.append({ CPAP_Hypopnea, clockMs(23, minute, 0), 10 });
    }
    night.addSession(clockMs(22, 0, 0), clockMs(6, 0, 0, 1), events);
    QTreeWidget tree;

    Daily::UpdateEventsTree(&tree, &night.day);

    QTreeWidgetItem *node = nodeFor(tree, typeText(CPAP_Hypopnea, 10));
    QVERIFY(node);
    const QStringList rows = childTexts(node);
    QCOMPARE(rows.size(), 10);
    QCOMPARE(rows.first(), QStringLiteral("#01: 23:00:00 (10)"));
    QCOMPARE(rows.last(), QStringLiteral("#10: 23:09:00 (10)"));
}

// A Cheyne-Stokes span is stored at its end; its row shows, and jumps to, the middle.
void EventsTreeTests::testSpanShownAtItsMiddle()
{
    Night night;
    night.addSession(clockMs(22, 0, 0), clockMs(6, 0, 0, 1), {
        { CPAP_CSR, clockMs(1, 0, 0, 1), 120 } });
    QTreeWidget tree;

    Daily::UpdateEventsTree(&tree, &night.day);

    QTreeWidgetItem *node = nodeFor(tree, typeText(CPAP_CSR, 1));
    QVERIFY(node);
    QCOMPARE(childTexts(node), QStringList({ "#1: 00:59:00 (120)" }));
    QCOMPARE(childTimes(node), QList<qint64>({ clockMs(0, 59, 0, 1) }));
}

// The session start and end rows come after every event type, including one whose name
// sorts after "Session", and list each session's times in order.
void EventsTreeTests::testSessionTimesFollowEventTypes()
{
    Night night;
    night.addSession(clockMs(22, 0, 0), clockMs(1, 0, 0, 1), {
        { CPAP_Apnea, clockMs(23, 0, 0), 15 } });
    night.addSession(clockMs(1, 30, 0, 1), clockMs(5, 30, 0, 1), {});
    QTreeWidget tree;

    Daily::UpdateEventsTree(&tree, &night.day);

    const QString unclassified = typeText(CPAP_Apnea, 1);
    QVERIFY2(unclassified.localeAwareCompare(kStartTimes) > 0,
             "the test needs an event type that sorts after the session rows");
    QCOMPARE(topLevelTexts(tree), QStringList({ unclassified, kStartTimes, kEndTimes }));

    // The row type tells a click whether to show the time after a start or before an end.
    const QTreeWidgetItem *starts = tree.topLevelItem(1);
    QCOMPARE(starts->type(), Daily::eventTypeStart);
    QCOMPARE(childTexts(starts), QStringList({ "22:00:00", "01:30:00" }));
    QCOMPARE(childTimes(starts), QList<qint64>({ clockMs(22, 0, 0), clockMs(1, 30, 0, 1) }));

    const QTreeWidgetItem *ends = tree.topLevelItem(2);
    QCOMPARE(ends->type(), Daily::eventTypeEnd);
    QCOMPARE(childTexts(ends), QStringList({ "01:00:00", "05:30:00" }));
    QCOMPARE(childTimes(ends), QList<qint64>({ clockMs(1, 0, 0, 1), clockMs(5, 30, 0, 1) }));
}

// The "post-context" preference moves the time an event row jumps to, so that more of what
// follows the event is in view. The row still shows the event's own time, and the session
// rows are not moved.
void EventsTreeTests::testPostContextMovesJumpTime()
{
    Night night;
    night.scoped.profile().cpap->setEventPostcontext(15);
    night.addSession(clockMs(22, 0, 0), clockMs(6, 0, 0, 1), {
        { CPAP_Obstructive, clockMs(22, 30, 0), 12 } });
    QTreeWidget tree;

    Daily::UpdateEventsTree(&tree, &night.day);

    QTreeWidgetItem *node = nodeFor(tree, typeText(CPAP_Obstructive, 1));
    QVERIFY(node);
    QCOMPARE(childTexts(node), QStringList({ "#1: 22:30:00 (12)" }));
    QCOMPARE(childTimes(node), QList<qint64>({ clockMs(22, 30, 15) }));

    QTreeWidgetItem *starts = nodeFor(tree, kStartTimes);
    QVERIFY(starts);
    QCOMPARE(childTimes(starts), QList<qint64>({ clockMs(22, 0, 0) }));
}

// With "consolidate events" on, a last row "All" lists the events of every type together
// in time order, numbered in that order and marked with the type's short label.
void EventsTreeTests::testConsolidatedList()
{
    Night night;
    night.scoped.profile().cpap->setConsolidateEvents(true);
    night.addSession(clockMs(22, 0, 0), clockMs(6, 0, 0, 1), {
        { CPAP_Obstructive, clockMs(22, 30, 0), 12 },
        { CPAP_ClearAirway, clockMs(22, 45, 30), 11 },
        { CPAP_Obstructive, clockMs(23, 10, 5), 20 } });
    QTreeWidget tree;

    Daily::UpdateEventsTree(&tree, &night.day);

    QCOMPARE(topLevelTexts(tree), QStringList({ typeText(CPAP_ClearAirway, 1), typeText(CPAP_Obstructive, 2),
                                                kStartTimes, kEndTimes, QStringLiteral("All") }));

    const QString oa = schema::channel[CPAP_Obstructive].label();
    const QString ca = schema::channel[CPAP_ClearAirway].label();
    const QTreeWidgetItem *all = tree.topLevelItem(4);
    QCOMPARE(childTexts(all), QStringList({ "#1: 22:30:00 (12) " + oa,
                                            "#2: 22:45:30 (11) " + ca,
                                            "#3: 23:10:05 (20) " + oa }));
    QCOMPARE(childTimes(all), QList<qint64>({ clockMs(22, 30, 0), clockMs(22, 45, 30), clockMs(23, 10, 5) }));
}

// A session the user has switched off contributes no events and is not counted.
void EventsTreeTests::testDisabledSessionEventsLeftOut()
{
    Night night;
    night.addSession(clockMs(22, 0, 0), clockMs(1, 0, 0, 1), {
        { CPAP_Obstructive, clockMs(22, 30, 0), 12 } });
    Session *off = night.addSession(clockMs(1, 30, 0, 1), clockMs(5, 30, 0, 1), {
        { CPAP_Obstructive, clockMs(2, 0, 0, 1), 14 } });
    off->setEnabled(false);
    QTreeWidget tree;

    Daily::UpdateEventsTree(&tree, &night.day);

    QTreeWidgetItem *node = nodeFor(tree, typeText(CPAP_Obstructive, 1));
    QVERIFY(node);
    QCOMPARE(childTexts(node), QStringList({ "#1: 22:30:00 (12)" }));
}

// A span event's row, in its own node and in the list of all events, carries the span, so
// that a click can show it whole. A flag's row carries none.
void EventsTreeTests::testSpanRowsCarryTheSpan()
{
    Night night;
    night.scoped.profile().cpap->setConsolidateEvents(true);
    night.addSession(clockMs(22, 0, 0), clockMs(6, 0, 0, 1), {
        { CPAP_LargeLeak, clockMs(1, 0, 0, 1), 1500 },
        { CPAP_Obstructive, clockMs(2, 0, 0, 1), 12 } });
    QTreeWidget tree;

    Daily::UpdateEventsTree(&tree, &night.day);

    const QTreeWidgetItem *leak = nodeFor(tree, typeText(CPAP_LargeLeak, 1));
    QVERIFY(leak);
    QCOMPARE(leak->child(0)->data(0, Daily::spanStartRole).toLongLong(), clockMs(0, 35, 0, 1));
    QCOMPARE(leak->child(0)->data(0, Daily::spanEndRole).toLongLong(), clockMs(1, 0, 0, 1));

    const QTreeWidgetItem *oa = nodeFor(tree, typeText(CPAP_Obstructive, 1));
    QVERIFY(oa);
    QVERIFY(oa->child(0)->data(0, Daily::spanStartRole).isNull());
    QVERIFY(oa->child(0)->data(0, Daily::spanEndRole).isNull());

    const QTreeWidgetItem *all = nodeFor(tree, QStringLiteral("All"));
    QVERIFY(all);
    QCOMPARE(all->child(0)->data(0, Daily::spanStartRole).toLongLong(), clockMs(0, 35, 0, 1));
    QCOMPARE(all->child(0)->data(0, Daily::spanEndRole).toLongLong(), clockMs(1, 0, 0, 1));
    QVERIFY(all->child(1)->data(0, Daily::spanStartRole).isNull());
}

namespace {
const qint64 kWindowMs = 180000;    //!< the default event window, 3 minutes
const qint64 kTenthMs = 18000;      //!< a tenth of it
}

// An event is shown with the event window before it and a tenth of it after.
void EventsTreeTests::testJumpRangeAroundEvent()
{
    const qint64 t = clockMs(1, 0, 0, 1);
    QCOMPARE(Daily::eventJumpRange(t, false, 0, 0, kWindowMs),
             qMakePair(t - kWindowMs, t + kTenthMs));
}

// A session start is shown with a tenth of the window before it and the window after.
void EventsTreeTests::testJumpRangeAfterSessionStart()
{
    const qint64 t = clockMs(22, 0, 0);
    QCOMPARE(Daily::eventJumpRange(t, true, 0, 0, kWindowMs),
             qMakePair(t - kTenthMs, t + kWindowMs));
}

// A span that fits the window does not change the range.
void EventsTreeTests::testJumpRangeShortSpanUnchanged()
{
    const qint64 t = clockMs(1, 0, 0, 1);
    QCOMPARE(Daily::eventJumpRange(t, false, t - 60000, t, kWindowMs),
             qMakePair(t - kWindowMs, t + kTenthMs));
}

// A span longer than the window is shown whole, with a tenth of the span each side.
void EventsTreeTests::testJumpRangeLongSpanShownWhole()
{
    const qint64 end = clockMs(1, 0, 0, 1);
    const qint64 start = end - 1200000;     // 20 minutes of steady breathing
    QCOMPARE(Daily::eventJumpRange(end, false, start, end, kWindowMs),
             qMakePair(start - 120000, end + 120000));
}
