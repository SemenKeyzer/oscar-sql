/* SleepLib Session Header
 *
 * This stuff contains the session calculation smarts
 *
 * Copyright (c) 2019-2026 The OSCAR Team
 * Copyright (C) 2011-2018 Mark Watkins 
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef SESSION_H
#define SESSION_H

// this is added as DEFINES += SESSION_DEBUG in the Qmake line
// to see how the Resmed loader assigns files to sessions
// #define SESSION_DEBUG

#include <QDebug>
#include <QHash>
#include <QSet>
#include <QVector>
#include <atomic>

#include "SleepLib/machine.h"
#include "SleepLib/schema.h"
#include "SleepLib/event.h"
//class EventList;
class Machine;

enum SliceStatus {
    UnknownStatus=0, EquipmentOff, MaskOn, MaskOff  // is there an EquipmentOn?
};

class SessionSlice
{
public:
    SessionSlice() {
        start = end = 0;
        status = UnknownStatus;
    }
    SessionSlice(const SessionSlice & copy) {
        start = copy.start;
        end = copy.end;
        status = copy.status;
    }
    SessionSlice& operator=(const SessionSlice& other) = default;
    SessionSlice(qint64 start, qint64 end, SliceStatus status):start(start), end(end), status(status) {}

    qint64 start;
    qint64 end;
    SliceStatus status;
};

/*! \class Session
    \brief Contains a single Sessions worth of device event/waveform information.

    This class also contains all the primary database logic for SleepLib
    */
class Session
{
#ifdef UNITTEST_MODE
    friend class PRS1Tests;
#endif
 public:
    /*! \fn Session(Machine *,SessionID);
        \brief Create a session object belonging to device, with supplied SessionID
        If sessionID is 0, the next in sequence will be picked
        */
    Session(Machine *, SessionID);
    virtual ~Session();

    //! \brief Checks whether the supplied time is within the bounds of this session (ms since epoch)
    inline bool checkInside(qint64 time) {
        return ((time >= s_first) && (time <= s_last));
    }

    //! \brief Stores the session in the directory supplied by path
    bool Store(QString path);

    //! \brief Saves session summary data to database
    bool StoreToDatabase();

    /*! \brief Running totals of what StoreToDatabase() and StoreRespiratoryEvents() wrote.

        Import tasks store sessions one at a time, often on worker threads. Rather than log a
        line per session, they add to these totals; MachineLoader::runTasks() resets them at
        the start of an import and logs them once at the end.
        */
    struct StoreTally {
        std::atomic<int> sessions{0};               //!< session rows created or updated
        std::atomic<int> summaryOnly{0};            //!< of which summary-only sessions
        std::atomic<qint64> respiratoryEvents{0};   //!< respiratory_events rows written
        void reset() { sessions = 0; summaryOnly = 0; respiratoryEvents = 0; }
    };
    //! \brief The process-wide store tally (see StoreTally)
    static StoreTally & storeTally();
    
    //! \brief Loads session summary data from database
    bool LoadFromDatabase();
    
    //! \brief Saves session summary statistics to database (AHI, event counts, pressure stats, etc.)
    bool StoreSummaryToDatabase();

//    //! \brief Save the Sessions Summary Indexes to the stream

    //! \brief Writes the Sessions EventLists to filename, in SleepLibs custom data format.
    bool StoreEvents();
    
    //! \brief Writes the Sessions EventLists to database (NEW - database storage)
    bool StoreEventsToDatabase();
    
    //! \brief Loads the Sessions EventLists from database (NEW - database storage)
    bool LoadEventsFromDatabase();

    //! \brief Loads only the EventLists of \a only (the analysis's day scoring needs a few
    //! event channels, not the waveforms). The session then counts as partially loaded
    //! until TrashEvents(): OpenEvents() reloads it in full, and StoreEventsToDatabase()
    //! refuses to run, since it would replace every channel with the few in memory.
    //! Does nothing when all events are already loaded.
    bool LoadEventsFromDatabase(const QSet<ChannelID> &only);
    bool partialEvents() const { return m_partialEvents; }

    //! \brief Replaces in the database only the event lists and channel rows of
    //! \a channels, leaving every other channel, and the waveforms, as they are.
    bool StoreChannelEvents(const QList<ChannelID> &channels);

    //! \brief Writes one setting of this session to the database (insert or update).
    bool StoreSetting(ChannelID code);

    //bool Load(QString path);

//    //! \brief Loads the Sessions Summary Indexes from stream

    //! \brief Loads the Sessions Summary Indexes from filename, from SleepLibs custom data format.
    // debug option is set to false because file errors are normal when there is summary but no details data
    bool LoadSummary(bool debug=false);

    //! \brief Loads the Sessions EventLists from filename, from SleepLibs custom data format.
    // debug option is set to false because file errors are normal when there is summary but no details data
    bool LoadEvents(QString filename, bool debug=false);

    //! \brief Loads the events for this session when requested (only the summaries are loaded at startup)
    // debug option is set to false because file errors are normal when there is summary but no details data
    bool OpenEvents(bool debug=false);
    
    //! \brief Loads session summary from .000 file for import (bypasses database)
    bool LoadSummaryFromFile(const QString& filename);
    
    //! \brief Loads session events from .001 file for import (bypasses database)
    bool LoadEventsFromFile(const QString& filename);
    
    //! \brief Extracts respiratory events from EventLists for storage in respiratory_events table
    QList<struct RespiratoryEventData> extractRespiratoryEvents();

    /*! \brief Appends the respiratory_events rows of one event list to \a events

        Does nothing unless \a channelId is a flag or span channel and \a eventList is an
        event (not waveform) list.  An event is flagged at its end and the flag's value is
        its duration in seconds, so a row runs from the flag time minus the duration to the
        flag time (#461).  The row of a calculated SpO2 drop also gets the drop's depth, the
        flag's second value (#470).  Shared by extractRespiratoryEvents() and
        Profile::repairRespiratoryEventTimes(), which reads the lists straight from the database.

        \param events       The rows collected so far
        \param sessionRowId Database row id of the session the list belongs to
        \param profileId    Database id of the session's profile
        \param channelId    The list's channel
        \param eventList    The list, with its data loaded
     */
    static void appendRespiratoryEvents(QList<struct RespiratoryEventData> &events, qint64 sessionRowId,
                                        qint64 profileId, ChannelID channelId, EventList *eventList);

    //! \brief Replaces this session's respiratory_events rows with ones extracted from the loaded EventLists
    bool StoreRespiratoryEvents();

    //! \brief Put the events away until needed again, freeing memory
    void TrashEvents();

    //! \brief Returns true if session contains an empty duration
    inline bool isEmpty() { return (s_first == s_last); }

    //! \brief Search for Event code happening at supplied time (ms since epoch)
    EventDataType SearchValue(ChannelID code, qint64 time, bool square);

    //! \brief Return the sessionID
    inline const SessionID &session() {
        return s_session;
    }

    //! \brief Returns whether or not session is being used.
    bool enabled(bool realValues=false) const;

    //! \brief Sets whether or not session is being used.
    void setEnabled(bool b);

    //! \brief Return the earliest time in session (in milliseconds since epoch)
    inline qint64 realFirst() const { return s_first; }

    //! \brief Return the latest time in session (in milliseconds since epoch)
    inline qint64 realLast() const { return s_last; }

    //! \brief Total correction for this session's night (ms); 0 if no corrections active
    qint64 correctionMs() const;

    //! \brief Return the start of this sessions time range, adjusted for clock drift (in milliseconds since epoch)
    qint64 first();

    //! \brief Return the end of this sessions time range, adjusted for clock drift (in milliseconds since epoch)
    qint64 last();

    //! \brief Return the millisecond length of this session
    qint64 length() {
        qint64 duration=s_last - s_first;
        return duration<0?0:duration;
    }

    //! \brief Set this Sessions ID (Not does not update indexes)
    void SetSessionID(SessionID s) {
        s_session = s;
    }

    //! \brief Moves all of this session data by offset d milliseconds
    void offsetSession(qint64 d);

    //! \brief Just set the start of the timerange without comparing
    void really_set_first(qint64 d) { s_first = d; }

    //! \brief Just set the end of the timerange without comparing
    void really_set_last(qint64 d) { s_last = d; }

    //! \brief Set  time to lower of 'd' and existing s_first
    void set_first(qint64 d) {
        if (!s_first) { s_first = d; }
        else if (d < s_first) { s_first = d; }
    }

    //! \brief Set last time to higher of 'd' and existing s_last.  Throw warning if 'd' less than s_first.
    void set_last(qint64 d) {
        if (d <= s_first) {
            qWarning() << s_session << "Session::set_last() d<=s_first, d" << d << "s_first" << s_first;
            return;
        }

        if (!s_last) { s_last = d; }
        else if (s_last < d) { s_last = d; }
    }

    //! \brief Set m_night to the given value
    inline void setNight(QDate & night) {
        m_night = night;
    }

    //! \brief Return the OSCAR day (noon-to-noon) this session was assigned to,
    //!        as set by Day::addSession(); an invalid QDate if not yet assigned.
    inline QDate night() const {
        return m_night;
    }

    //! \brief Return Session Length in decimal hours
    double hours() {
        double t;
        int size = m_slices.size();
        if (size == 0) {
            t = (s_last - s_first) / 3600000.0;
        } else {
            t = 0;
            for (int i=0; i<size; ++i) {
                const SessionSlice & slice = m_slices.at(i);
                if (slice.status == MaskOn) {
                    t += slice.end - slice.start;
                }
            }
            t = t / 3600000.0;
        }
        return t;
    }

    //! \brief Flag this Session as dirty, so device object can save it
    void SetChanged(bool val) {
        s_changed = val;
        s_events_loaded = val; // dirty hack putting this here
    }

    //! \brief Return this Sessions dirty status
    bool IsChanged() {
        return s_changed;
    }

    //! \brief Return the unit type string used by events of supplied channel
    QString dimension(ChannelID);


    //! \brief Contains all the EventLists, indexed by ChannelID
    QHash<ChannelID, QVector<EventList *> > eventlist;

    //! \brief Sessions Settings List, contianing single settings for this session.
    QHash<ChannelID, QVariant> settings;

    // Session caches
    QHash<ChannelID, EventDataType> m_cnt;
    QHash<ChannelID, double> m_sum;
    QHash<ChannelID, EventDataType> m_avg;
    QHash<ChannelID, EventDataType> m_wavg;

    QHash<ChannelID, EventDataType> m_min; // The actual minimum
    QHash<ChannelID, EventDataType> m_max;

    // This could go in channels, but different devices interpret it differently
    // Under the new SleepyLib data Device model this can be done, but unfortunately not here..
    QHash<ChannelID, EventDataType> m_physmin; // The physical minimum for graph display purposes
    QHash<ChannelID, EventDataType> m_physmax; // The physical maximum

    QHash<ChannelID, EventDataType> m_cph; // Counts per hour (eg AHI)
    QHash<ChannelID, EventDataType> m_sph; // % indice (eg % night in CSR)
    QHash<ChannelID, quint64> m_firstchan;
    QHash<ChannelID, quint64> m_lastchan;

    QHash<ChannelID, QHash<EventStoreType, EventStoreType> > m_valuesummary;
    QHash<ChannelID, QHash<EventStoreType, quint32> > m_timesummary;
    QHash<ChannelID, EventDataType> m_gain;

    QHash<ChannelID, EventDataType> m_lowerThreshold;
    QHash<ChannelID, EventDataType> m_timeBelowTheshold;
    QHash<ChannelID, EventDataType> m_upperThreshold;
    QHash<ChannelID, EventDataType> m_timeAboveTheshold;

    QList<ChannelID> m_availableChannels;
    QList<ChannelID> m_availableSettings;

    QVector<SessionSlice> m_slices;

    //! \brief Generates sum and time data for each distinct value in 'code' events..
    void updateCountSummary(ChannelID code);

    //! \brief Destroy any trace of event 'code', freeing any memory if loaded.
    void destroyEvent(ChannelID code);

    // UpdateSummaries may recalculate all these, but it may be faster setting upfront
    void setCount(ChannelID id, EventDataType val) { 
        m_cnt[id] = val; 
        if (!m_availableChannels.contains(id)) {
            m_availableChannels.push_back(id);
        }
    }
    void setSum(ChannelID id, EventDataType val) { 
        m_sum[id] = val; 
        if (!m_availableChannels.contains(id)) {
            m_availableChannels.push_back(id);
        }
    }
    void setMin(ChannelID id, EventDataType val) { 
        m_min[id] = val; 
        if (!m_availableChannels.contains(id)) {
            m_availableChannels.push_back(id);
        }
    }
    void setMax(ChannelID id, EventDataType val) { 
        m_max[id] = val; 
        if (!m_availableChannels.contains(id)) {
            m_availableChannels.push_back(id);
        }
    }
    void setPhysMin(ChannelID id, EventDataType val) { m_physmin[id] = val; }
    void setPhysMax(ChannelID id, EventDataType val) { m_physmax[id] = val; }
    void updateMin(ChannelID id, EventDataType val) {
        QHash<ChannelID, EventDataType>::iterator i = m_min.find(id);

        if (i == m_min.end()) {
            m_min[id] = val;
        } else if (i.value() > val) {
            i.value() = val;
        }
    }
    void updateMax(ChannelID id, EventDataType val) {
        QHash<ChannelID, EventDataType>::iterator i = m_max.find(id);

        if (i == m_max.end()) {
            m_max[id] = val;
        } else if (i.value() < val) {
            i.value() = val;
        }
    }

    void setAvg(ChannelID id, EventDataType val) { 
        m_avg[id] = val; 
        if (!m_availableChannels.contains(id)) {
            m_availableChannels.push_back(id);
        }
    }
    void setWavg(ChannelID id, EventDataType val) { 
        m_wavg[id] = val; 
        if (!m_availableChannels.contains(id)) {
            m_availableChannels.push_back(id);
        }
    }
    void setCph(ChannelID id, EventDataType val) { 
        m_cph[id] = val; 
        if (!m_availableChannels.contains(id)) {
            m_availableChannels.push_back(id);
        }
    }
    void setSph(ChannelID id, EventDataType val) { m_sph[id] = val; }
    void setFirst(ChannelID id, qint64 val) { m_firstchan[id] = val; }
    void setLast(ChannelID id, qint64 val) { m_lastchan[id] = val; }

    EventDataType count(ChannelID id);

    /*! \brief Event count of a summary-only session from its index and hours
        \details index x hours, which is fractional by design for an index the device
        reports per hour (ResMed STR: 0.1/h over 2.8 h is 0.28 events). A result within
        0.01 of a whole number is that number, so a count stored as count / hours by a
        loader (ICON) comes back exact rather than as 2.9999999.
        \param cph   events per hour
        \param hours hours of the session */
    static EventDataType restoredEventCount(double cph, double hours);

    //! \brief Returns the Count of all events of type id between time range
    EventDataType rangeCount(ChannelID id, qint64 first, qint64 last);

    //! \brief Returns the Sum of all events of type id between time range
    double rangeSum(ChannelID id, qint64 first, qint64 last);

    //! \brief Returns the minimum of events of type id between time range
    EventDataType rangeMin(ChannelID id, qint64 first, qint64 last);

    //! \brief Returns the maximum of events of type id between time range
    EventDataType rangeMax(ChannelID id, qint64 first, qint64 last);

    //! \brief Returns the count of code events inside span flag event durations
    EventDataType countInsideSpan(ChannelID span, ChannelID code);

    //! \brief Returns (and caches) the Sum of all events of type id
    double sum(ChannelID id);

    //! \brief Returns (and caches) the Average of all events of type id
    EventDataType avg(ChannelID id);

    //! \brief Returns (and caches) the Time Weighted Average of all events of type id
    EventDataType wavg(ChannelID i);

    //! \brief Returns (and caches) the Minimum of all events of type id
    EventDataType Min(ChannelID id);

    //! \brief Returns (and caches) the Maximum of all events of type id
    EventDataType Max(ChannelID id);

    //! \brief Returns (and caches) the Minimum of all events of type id
    EventDataType physMin(ChannelID id);

    //! \brief Returns (and caches) the Maximum of all events of type id
    EventDataType physMax(ChannelID id);

    //! \brief Returns (and caches) the 90th Percentile of all events of type id
    EventDataType p90(ChannelID id);

    //! \brief Returns (and caches) the 95th Percentile of all events of type id
    EventDataType p95(ChannelID id);

    //! \brief Returns (and caches) the Median (50th Perc) of all events of type id
    EventDataType median(ChannelID id);

    //! \brief Returns (and caches) the Count-Per-Hour of all events of type id
    EventDataType cph(ChannelID id);

    //! \brief Returns (and caches) the Sum-Per-Hour of all events of type id
    EventDataType sph(ChannelID id);

    //! \brief Returns (without caching) the requested Percentile of all events of type id
    EventDataType percentile(ChannelID id, EventDataType percentile);
    
    /*!
     * \struct PercentilesResult
     * \brief Container for multiple percentile values calculated in one pass
     */
    struct PercentilesResult {
        EventDataType median;    // 50th percentile
        EventDataType p90;       // 90th percentile
        EventDataType p95;       // 95th percentile
        EventDataType p995;      // 99.5th percentile
        bool valid;              // true if calculation succeeded
        
        PercentilesResult() : median(0), p90(0), p95(0), p995(0), valid(false) {}
    };
    
    /*!
     * \brief Calculates multiple percentiles in a single pass (much faster than calling percentile() multiple times)
     * \param id Channel ID to calculate percentiles for
     * \return PercentilesResult struct containing median, p90, p95, p995
     * 
     * This function is optimized to build the data array once and calculate all requested percentiles,
     * reducing CPU time by ~3x compared to calling percentile() separately for each value.
     */
    PercentilesResult calculatePercentiles(ChannelID id);

    //! \brief Returns the amount of time (in decimal minutes) the Channel spent above the threshold
    EventDataType timeAboveThreshold(ChannelID id, EventDataType threshold);

    //! \brief Returns the amount of time (in decimal minutes) the Channel spent below the threshold
    EventDataType timeBelowThreshold(ChannelID id, EventDataType threshold);

    //! \brief According to preferences..
    EventDataType calcMiddle(ChannelID code);
    EventDataType calcMax(ChannelID code);
    EventDataType calcPercentile(ChannelID code);

    //! \brief Returns true if the channel has events loaded, or a record of a count for when they are not
    bool channelExists(ChannelID name);

    //! \brief Returns true if the channel has event data available (must be loaded first)
    bool channelDataExists(ChannelID id);

    /*! \brief Returns true if this session recorded something on channel \a id
        \details Recorded means at least one sample or event, or, for a session stored
        without samples, a summary value (average, minimum, maximum) other than zero. A
        channel a loader created but never filled is stored with a zero count and zero
        summaries, and is not recorded data. Works on a session loaded from the database
        (summaries only) as well as on one with its events in memory. Whether the session
        is enabled is left to the caller. */
    bool channelHasRecordedData(ChannelID id) const;

    bool IsLoneSession() { return s_lonesession; }
    void SetLoneSession(bool b) { s_lonesession = b; }

    bool eventsLoaded() { return s_events_loaded; }

    //! \brief Update this sessions first time if it's less than the current record
    inline void updateFirst(qint64 v) { if (!s_first) { s_first = v; } else if (s_first > v) { s_first = v; } }

    //! \brief Update this sessions latest time if it's more than the current record
    inline void updateLast(qint64 v) { if (!s_last) { s_last = v; } else if (s_last < v) { s_last = v; } }

    //! \brief Returns (and caches) the first time for Channel code
    qint64 first(ChannelID code);

    //! \brief Returns (and caches) the last time for Channel code
    qint64 last(ChannelID code);

    //! \brief Regenerates the Session Index Caches, and calls the fun calculation functions
    void UpdateSummaries();


    // The doctor's manual scoring (SleepLib/manual_scoring): the change it makes to the
    // counts of the scored channels and the time excluded from the AHI.
    const QHash<ChannelID, int> &manualDelta() const { return m_manualDelta; }
    qint64 manualExcludedMs() const { return m_manualExcludedMs; }
    int manualNotFound() const { return m_manualNotFound; }
    bool hasManualScoring() const { return m_hasManualScoring; }
    void setManualScoring(const QHash<ChannelID, int> &delta, qint64 excludedMs, int notFound, bool has)
    {
        m_manualDelta = delta;
        m_manualExcludedMs = excludedMs;
        m_manualNotFound = notFound;
        m_hasManualScoring = has;
    }

    //! \brief Recomputes the cached summaries (count, first/last, min/max, per-hour rates,
    //! averages) of one channel from its EventLists.
    void updateChannelSummary(ChannelID id);

    //! \brief Creates and returns a new EventList for the supplied Channel code
    EventList *AddEventList(ChannelID code, EventListType et, EventDataType gain = 1.0,
                            EventDataType offset = 0.0, EventDataType min = 0.0, EventDataType max = 0.0,
                            EventDataType rate = 0.0, bool second_field = false);

    //! \brief Returns this sessions DeviceID
    Machine *machine() { return s_machine; }

    //! \brief Returns true if session only contains summary data
    inline bool summaryOnly() { return s_summaryOnly; }

    //! \brief Returns true if there are no settings for this session
    inline bool noSettings() { return s_noSettings; }

    //! \brief Mark this session as containing summary data only or not (true, false)
    inline void setSummaryOnly(bool b) { s_summaryOnly = b; }
    //! \brief Mark this ssession as having settings data or not (true, false)
    inline void setNoSettings(bool b) { s_noSettings = b; }

    //! \brief Mark whether this session has loaded data (true, false)
    void setOpened(bool b = true) {
        s_events_loaded = b;
        s_summary_loaded = b;
    }
    
    //! \brief Set the machine database ID for this session
    void setSessionRowId(qint64 id) { m_sessionrow_id = id; }
    
    //! \brief Get the machine database ID for this session
    qint64 sessionRowId() const { return m_sessionrow_id; }

    //! \brief Completely purges Session from memory and disk.
    bool Destroy();

    QString eventFile() const;

    //! \brief Returns DeviceType for this session
    MachineType type() { return s_machtype; }



#ifdef SESSION_DEBUG
    QStringList session_files;
#endif

protected:
    SessionID s_session;

    Machine *s_machine;
    //! \brief Time session begins (in ms since epoch)
    qint64 s_first;
    //! \brief Time session ends (in ms since epoch)
    qint64 s_last;

    QDate m_night;
    
    //! \brief Database primary key (0 if not in database)
    qint64 m_sessionrow_id;
    
    bool s_changed;
    bool s_lonesession;
    bool s_evchecksum_checked;
    bool _first_session;
    bool s_summaryOnly;

    //! \brief True if there are no settings for this session
    bool s_noSettings;

    bool s_summary_loaded;
    bool s_events_loaded;
    bool m_partialEvents = false;   //!< see LoadEventsFromDatabase(const QSet<ChannelID>&)
    QHash<ChannelID, int> m_manualDelta;
    qint64 m_manualExcludedMs = 0;
    int m_manualNotFound = 0;
    bool m_hasManualScoring = false;
    quint8 s_enabled;

    // for debugging
    bool destroyed;
    MachineType s_machtype;
};

/// Adds one oximeter reading (SpO2 or pulse) to \a list as a timed event. A value outside
/// [low, high] is no reading (0, or a device's invalid code such as 0xFF): it ends the list,
/// holding the last good value until the dropout starts, so the dropout stays a gap. The
/// next valid reading starts a new list. \a list may start out null.
void AddOximeterReading(Session* session, EventList*& list, EventStoreType& lastValue,
                        ChannelID code, qint64 timestamp, int value, int low, int high);

QDataStream & operator<<(QDataStream & out, const Session & session);
QDataStream & operator>>(QDataStream & in, Session & session);

#endif // SESSION_H
