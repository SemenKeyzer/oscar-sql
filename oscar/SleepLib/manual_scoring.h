/* Manual scoring of respiratory events
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#ifndef MANUAL_SCORING_H
#define MANUAL_SCORING_H

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QPair>
#include <QString>

#include "SleepLib/machine_common.h"
#include "SleepLib/analysis/oxi_analyzer.h"

//! A doctor's corrections of the device's apneas and hypopneas, kept apart from the device data:
//! events added, removed or retyped, and stretches excluded from scoring (noise, awake).
class Profile;

namespace ManualScoring {

//! An edit's kind. Mark: a stretch of a span type (flow limitation); Keep: «Не артефакт» over the
//! oximetry; Desat: a desaturation scored by hand on SpO2; RemoveDesat: one of the analysis' taken out
//! (by its end).
enum class Kind { Add, Remove, Retype, Exclude, Resize, Mark, Keep, Desat, RemoveDesat, OxiExclude };

//! Which session an edit belongs to. Kept by what survives a rebuild of the device's data
//! (which deletes and re-creates the database rows): the profile, the device's serial number and
//! the device's own session number.
struct SessionKey {
    qint64 profileId = 0;
    QString serial;
    SessionID session = 0;
    bool operator==(const SessionKey &o) const { return profileId == o.profileId && serial == o.serial && session == o.session; }
};

//! One correction. Remove and Retype name the device event by its channel and end time; Resize by its
//! channel and matchEndMs, and gives it the bounds startMs–endMs.
struct Edit {
    qint64 id = 0;
    SessionKey key;
    Kind kind = Kind::Add;
    ChannelID channel = 0;      //!< the added type, or the device event's own type
    ChannelID newChannel = 0;   //!< Retype: the new type
    qint64 startMs = 0;
    qint64 endMs = 0;           //!< an event counts at its end
    qint64 matchEndMs = 0;      //!< Resize: the device event's own end
    QString note;
    QDateTime createdAt;
};

//! A device event of a scored channel: its end time and duration.
struct DeviceEvent {
    ChannelID channel;
    qint64 endMs;
    double durationSec;
};

enum class Origin { Device, Added, Removed, Retyped };

//! An event as the corrected night has it.
struct EffectiveEvent {
    ChannelID channel;           //!< the type it counts as (Removed: its own type)
    ChannelID originalChannel;   //!< the device's type (Added: the same as channel)
    qint64 endMs;
    double durationSec;
    Origin origin;
    qint64 editId;               //!< the edit that made it so; 0 for an untouched device event
    bool excluded;               //!< ends inside an excluded stretch: not counted
    qint64 originalEndMs = 0;    //!< the device's end (Added: the same as endMs)
    double originalDurationSec = 0;
    qint64 resizeEditId = 0;     //!< the Resize edit giving it new bounds; 0 for none
    bool screener = false;       //!< a sleep screener's event (its analysis' base), not a CPAP's
};

//! An Exclude edit's own stretch, before stretches are merged.
struct ExcludeEdit {
    qint64 editId;
    qint64 startMs, endMs;
};

//! A Mark edit's own stretch, before stretches are merged.
struct MarkEdit {
    qint64 editId;
    ChannelID channel;
    qint64 startMs, endMs;
};

struct Result {
    bool baseIsAnalysis = false;   //!< a screener's session: the base events are the analysis', not a device's
    QHash<ChannelID, int> delta;   //!< counted minus device count, per scored channel
    qint64 excludedMs = 0;         //!< excluded time inside the sessions, overlaps counted once
    QList<QPair<qint64, qint64>> excludedSpans;   //!< the excluded stretches, merged and clipped to the sessions
    QList<qint64> notFound;        //!< Remove/Retype edits whose device event is not there
    QList<EffectiveEvent> events;  //!< every device and added event of the scored channels
    QList<ExcludeEdit> excludeEdits;   //!< every Exclude edit, unmerged
    QList<MarkEdit> markEdits;         //!< every Mark edit (flow limitation), unmerged
    QList<QPair<qint64, qint64>> keptSpans;   //!< «Не артефакт» stretches, as stored
    QList<QPair<qint64, qint64>> flowLimitedSpans;   //!< the marked flow limitation, merged, in the sessions, less excluded time
    qint64 flowLimitedMs = 0;
};

constexpr qint64 kMatchToleranceMs = 1000;
constexpr double kShortEventSec = 10.0;

//! The channels that can be scored: OA, CA, A, H.
QList<ChannelID> scoredChannels();
//! The types the scoring menus offer: scoredChannels() without the plain hypopnea (H).
QList<ChannelID> menuChannels();
//! The channels an excluded stretch leaves out: every AHI channel (also OH/CH) and RERA.
QList<ChannelID> countedChannels();

//! The corrected night of one session or day. \a sessionSpans are the sessions' [start, end) in ms.
Result apply(const QList<DeviceEvent> &device, const QList<Edit> &edits, const QList<QPair<qint64, qint64>> &sessionSpans);

//! Changing (or removing) every counted event of one type at once.
struct BulkPlan {
    QList<Edit> add;      //!< new edits, in graph time like the result's events
    QList<qint64> undo;   //!< edits to take back first (added events of that type)
    int count = 0;        //!< events affected
};
//! What it takes to turn every counted \a from event of \a r into \a to (0: remove them).
BulkPlan bulkEdits(const Result &r, ChannelID from, ChannelID to);

//! The index of the next (or, back, the previous) event of \a type (0: any of OA, CA, A, H) after the
//! position (\a fromMs, \a fromIndex): events are ordered by end, then by index, so events that end at
//! the same moment are each visited. Removed events are included, to review them; -1 for none.
int stepEvent(const QList<EffectiveEvent> &events, ChannelID type, qint64 fromMs, int fromIndex, bool forward);
//! How many events of \a type (0: any of OA, CA, A, H) count: not removed, not in an excluded stretch.
int countOf(const QList<EffectiveEvent> &events, ChannelID type);

// ---- on real sessions and days
} // namespace ManualScoring
class Session;
class Day;
namespace ManualScoring {

SessionKey keyOf(Session *s);
//! Reads the session's stored result into it (count deltas, excluded time).
void loadSummary(Session *s);
//! The corrected night of the session from its events (loaded for the call if needed), in graph time
//! (the device time plus its correction).
Result resultFor(Session *s);
//! Recalculates the session's result from its edits and stores it; no edits: no result.
void refresh(Session *s);
//! Stores \a edit for \a s (its key is set here; its times are as the graphs show them) and recalculates.
bool addEdit(Session *s, Edit edit);
bool removeEdit(Session *s, qint64 id);
//! Stores several edits for \a s (times as the graphs show them) with one recalculation.
bool addEdits(Session *s, QList<Edit> edits);
//! Applies a bulk plan to \a s in one transaction: the undone edits and the new ones together.
bool applyBulk(Session *s, const BulkPlan &plan);
//! New bounds (graph time) of the device event \a ev of \a s: its Resize edit is changed, or one is
//! added that names the event by its own end.
bool resizeEvent(Session *s, const EffectiveEvent &ev, qint64 startMs, qint64 endMs);
//! New bounds (graph time) of the Add or Exclude edit \a id of \a day's sessions; an excluded
//! stretch stored with several sessions moves in all of them.
bool updateEdit(Day *day, qint64 id, qint64 startMs, qint64 endMs);
//! Undoes the edit \a id of \a day's sessions; an excluded stretch stored with several sessions
//! is undone in all of them.
bool undoEdit(Day *day, qint64 id);
//! A sleep screener's session: no device events, the analysis' breathing events on its nasal flow.
bool isScreenerSession(Session *s);
//! The session of \a day an edit at \a t (graph time) goes to: the enabled CPAP session there (or the
//! nearest); a screener's session where no CPAP recorded, or always when \a nasalFlow (the edit was made
//! on the nasal-flow graph) and no CPAP covers \a t.
Session *sessionForEdit(Day *day, qint64 t, bool nasalFlow);
//! A screener night's REI after manual scoring.
struct ScreenerIndex {
    bool valid = false;
    double rei = 0;          //!< the analysis' events with the edits, per hour of the analysed flow less excluded time
    double analysisRei = 0;  //!< the analysis' own
    int events = 0;
    double hours = 0;
};
//! The REI of \a day's screener sessions after manual scoring, over \a analysedSeconds of flow.
ScreenerIndex screenerIndex(Day *day, double analysedSeconds);
//! The same over the analysed flow its screener sessions' stamps record.
ScreenerIndex screenerIndex(Day *day);
//! The id of the doctor's desaturation edit behind a manual desaturation start–end (graph time), or 0:
//! the edit's span holds it (the analysis narrows a span to the SpO2 it has); the tightest one wins.
qint64 desatEditFor(Day *day, qint64 start, qint64 end);
//! A sleep screener's analysis events of one channel inside a CPAP session's time.
struct UnderCpap {
    int events = 0;
    double seconds = 0;   //!< their durations: a span's (periodic breathing) time under the mask
};
//! The screener's events of channel \a code under \a day's enabled CPAP sessions (graph time).
UnderCpap screenerUnderCpap(Day *day, ChannelID code);
//! The session of \a day of that kind (a screener's, or the CPAP's) holding \a t, or the nearest one.
Session *sessionOfKind(Day *day, qint64 t, bool screener);
//! Whether \a day's screener sessions have edits that change its breathing events (not SpO2 ones only).
bool hasBreathingEdits(Day *day);
//! The event added by hand \a id of \a day's sessions becomes \a newChannel (its span kept).
bool retypeEdit(Day *day, qint64 id, ChannelID newChannel);
//! The flow limitation marked by hand in the day's enabled CPAP sessions, less excluded time.
qint64 flowLimitedMs(Day *day);
//! Whether any enabled CPAP or oximeter session of \a day has edits of any kind (marks and stretches too).
bool hasEdits(Day *day);
//! Stores the day's daily summary again (its AHI changed); the SQL reports read it.
void storeDaySummary(Day *day);
//! Removes every edit of the day's sessions.
void clearDay(Day *day);
//! Removes the manual scoring of every night of \a profile; returns the nights that had any.
QList<QDate> clearAll(Profile *profile);
//! The stretches of flow limitation marked by hand on \a day.
int markCount(Day *day);
//! Removes them all; returns how many.
int removeAllMarks(Day *day);

//! Whether «Артефакт» / «Не артефакт» stretches are kept on \a s: an enabled CPAP or oximeter session.
bool isStretchSession(Session *s);
//! The «Артефакт» (Exclude) and «Не артефакт» (Keep) stretches of sessions given as their edits
//! and clock corrections, in the time of the graphs; a stretch that comes out the same more
//! than once is listed once.
analysis::OxiOverrides oximetryOverrides(const QList<QPair<QList<Edit>, qint64>> &sessions);
//! The same for the stretch sessions of \a day.
analysis::OxiOverrides oximetryOverrides(Day *day);

} // namespace ManualScoring

#endif // MANUAL_SCORING_H
