# Overview Settings-Change Lines Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Draw a dashed vertical line in every Overview graph at each change of device settings
(GitLab #117).

**Architecture:** A new graph layer, `gSettingsChangeLines`, paints the lines and is added to
every Overview graph after its chart layer. The Overview page owns one shared list of change
dates, taken from the period start dates of `Statistics().settingsPeriods()`, and refreshes it
lazily when the page is shown. Two pure helpers (dates, slots) and one slot-edge function carry
the logic and are unit-tested.

**Tech Stack:** C++17, Qt 6 (QtTest for unit tests), qmake (`oscar/oscar.pro`).

**Spec:** `Notes/Design/2026-12-03-overview-settings-change-lines.md`

## Global Constraints

- C++17, Qt6-only API, no `#if QT_VERSION` guards, no platform-specific calls.
- New files get the standard header with a one-line description and
  "Copyright (c) 2026 The OSCAR Team"; all new functions and classes get Doxygen comments.
- New files are added to `oscar/oscar.pro` (sources, headers, and the `test` section).
- No new `tr()` strings, no preference, no change to `oscar/statistics.cpp` (it has unrelated
  uncommitted work) or to `Htmldocs/release_notes.html`.
- A change is a period boundary of the Statistics table, nothing else: no short-run filter, no
  User Notes dates.
- Lines are screen only: nothing is drawn when `graph.printing()`.
- Do not commit without asking the user. No trailers in the commit message.

## Review Focus

1. No profile, or a profile with no CPAP nights: no lines, no crash. Pinned by
   `testChangeDatesNeedTwoPeriods` (Task 2) and the `!p_profile` guard (Task 3).
2. Range of one day, or a range that starts on a change date: no line on the plot's left axis.
   Pinned by `testVisibleSlots` (Task 2).
3. A clone or pop-out open while an import reloads the page: its lines follow the new data and
   nothing dangles. Pinned by the shared pointer in `Clone()` (Task 2) and manual step 3.5.
4. `RXChanges.cache` naming days since purged: `settingsPeriods()` may return periods whose
   `Day *` is null. Only the map keys are read, never the days (Task 3, step 3).
5. Classic look (bars touch) and dark theme: the line is visible over the bars. Manual step 3.5.

---

### Task 1: Slot-edge position

**Files:**
- Modify: `oscar/Graphs/overviewbars.h` (after `daySlotLineX`, line 132), `oscar/Graphs/overviewbars.cpp` (after line 229)
- Test: `oscar/tests/overviewbarstests.h`, `oscar/tests/overviewbarstests.cpp`

**Interfaces:**
- Produces: `double OverviewBars::daySlotEdgeX(double plotLeft, double plotWidth, int days, int slot);`
  the x of the line between day `slot - 1` and day `slot`, on a pixel centre.

- [ ] **Step 1: Write the failing test** `OverviewBarsTests::testDaySlotEdgeX` (declare it in the header's slot list)

```cpp
QCOMPARE(daySlotEdgeX(20, 100, 10, 1), 30.5);
QCOMPARE(daySlotEdgeX(20, 100, 10, 9), 110.5);
QCOMPARE(daySlotEdgeX(0, 100, 3, 1), 33.5);     // edge at 33.33
QCOMPARE(daySlotEdgeX(0, 100, 3, 2), 66.5);     // edge at 66.67
QCOMPARE(daySlotEdgeX(20, 100, 0, 3), 20.0);    // nothing to mark, as daySlotLineX()
// The edge lies between the day-cursor lines of the days on either side
for (int slot = 1; slot < 90; ++slot) {
    const double e = daySlotEdgeX(80, 1380, 90, slot);
    QVERIFY(daySlotLineX(80, 1380, 90, slot - 1) < e);
    QVERIFY(e < daySlotLineX(80, 1380, 90, slot));
}
```

- [ ] **Step 2: Build the tests and see it fail to compile** (`daySlotEdgeX` undeclared). Build in
  `oscar/build/UnitTests_Qt_6_12_0_MSVC2022_64bit` as the `reference_unit_tests_run` memory
  describes (`vcvars64.bat`, Qt 6.12 and jom on PATH, `jom`).

- [ ] **Step 3: Implement `daySlotEdgeX`**: `std::floor(plotLeft + slot * plotWidth / days) + 0.5`;
  `plotLeft` when `days <= 0`.

- [ ] **Step 4: Run the suite**

Run (PowerShell, in the test build dir): `$env:OSCAR_TEST_SUITES='OverviewBarsTests'; .\test.exe; $LASTEXITCODE`
Expected: `0`

### Task 2: The layer and its helpers

**Files:**
- Create: `oscar/Graphs/gSettingsChangeLines.h`, `oscar/Graphs/gSettingsChangeLines.cpp`
- Create: `oscar/tests/settingschangelinestests.h`, `oscar/tests/settingschangelinestests.cpp`
- Modify: `oscar/oscar.pro` (SOURCES near line 419, HEADERS near line 629, test sources near
  line 1068, test headers near line 1141)

**Interfaces:**
- Consumes: `OverviewBars::daySlotEdgeX` (Task 1).
- Produces:

```cpp
namespace SettingsChanges {
//! Sorted, without duplicates, earliest dropped: the first period is not a change.
QVector<QDate> changeDates(QList<QDate> periodStarts);
//! Slots (days after \a first) of the changes a plot of \a days days shows, ascending.
//! Only slots 1 .. days-1: slot 0 would lie on the plot's left axis.
QVector<int> visibleSlots(const QVector<QDate> &changes, const QDate &first, int days);
}

class gSettingsChangeLines : public Layer {
public:
    explicit gSettingsChangeLines(QSharedPointer<QVector<QDate>> changes);
    void paint(QPainter &painter, gGraph &graph, const QRegion &region) override;
    bool isEmpty() override { return true; }    // takes no part in the graph's range or emptiness
    Layer *Clone() override;                    // shares the same list
};
```

- [ ] **Step 1: Write the failing tests** in class `SettingsChangeLinesTests` (pattern:
  `tests/overviewbarstests.h`, `DECLARE_TEST`)

```cpp
void SettingsChangeLinesTests::testChangeDatesNeedTwoPeriods()
{
    QVERIFY(changeDates({}).isEmpty());
    QVERIFY(changeDates({QDate(2026, 1, 1)}).isEmpty());
}

void SettingsChangeLinesTests::testChangeDatesDropEarliest()
{
    const QVector<QDate> want = {QDate(2026, 2, 1), QDate(2026, 3, 1)};
    QCOMPARE(changeDates({QDate(2026, 3, 1), QDate(2026, 1, 1), QDate(2026, 2, 1)}), want);
    QCOMPARE(changeDates({QDate(2026, 1, 1), QDate(2026, 1, 1), QDate(2026, 2, 1), QDate(2026, 3, 1)}), want);
}

void SettingsChangeLinesTests::testVisibleSlots()
{
    const QVector<QDate> changes = {QDate(2026, 1, 5), QDate(2026, 1, 10), QDate(2026, 1, 20)};
    const QDate first(2026, 1, 5);
    QCOMPARE(visibleSlots(changes, first, 10), QVector<int>({5}));          // slot 0 and slot 15 left out
    QCOMPARE(visibleSlots(changes, first, 16), QVector<int>({5, 15}));
    QCOMPARE(visibleSlots(changes, first, 15), QVector<int>({5}));          // slot == days is off the plot
    QVERIFY(visibleSlots(changes, first, 1).isEmpty());
    QVERIFY(visibleSlots(changes, first, 0).isEmpty());
    QVERIFY(visibleSlots({}, first, 30).isEmpty());
    QVERIFY(visibleSlots(changes, QDate(), 30).isEmpty());
}
```

- [ ] **Step 2: Add the four files to `oscar.pro`, run `jom Makefile` then `jom`, and see the
  build fail** on the undefined helpers.

- [ ] **Step 3: Implement the helpers and the layer.** `paint()`:
  - returns at once when `graph.printing()`, or the list is null or empty;
  - plot = `region.boundingRect()`; first day and day count exactly as
    `gSummaryChart::paint()` (`gSummaryChart.cpp:732-738`): the local date of `graph.min_x`,
    and `ceil(double(max_x - min_x) / 86400000.0)`;
  - for each slot of `visibleSlots()`: a line from `plot.top()` to `plot.bottom()` at
    `OverviewBars::daySlotEdgeX(plot.left(), plot.width(), days, slot)`;
  - pen `QPen(GraphTheme::ink(QColor(90, 90, 90)), 1, Qt::DashLine)`, antialiasing off; save
    and restore the painter.

- [ ] **Step 4: Run both suites**

Run: `$env:OSCAR_TEST_SUITES='OverviewBarsTests,SettingsChangeLinesTests'; .\test.exe; $LASTEXITCODE`
Expected: `0`. Check with `OSCAR_TEST_LOGDIR` that `SettingsChangeLinesTests.txt` lists 3 passes
(exit 0 alone does not show the suite ran).

### Task 3: Wire into the Overview page

**Files:**
- Modify: `oscar/overview.h`, `oscar/overview.cpp`

**Interfaces:**
- Consumes: `gSettingsChangeLines`, `SettingsChanges::changeDates` (Task 2);
  `Statistics().settingsPeriods()` (`statistics.h:229`), as `insightspage.cpp:120` uses it.

- [ ] **Step 1: Members** in `Overview`:
  `QSharedPointer<QVector<QDate>> m_settingsChanges;` (created in the constructor before
  `RebuildGraphs(false)`, `overview.cpp:183`), `bool m_settingsChangesStale = true;`,
  `void addSettingsChangeLines();`, `void refreshSettingsChanges();`,
  `void showEvent(QShowEvent *event) override;`.

- [ ] **Step 2: `addSettingsChangeLines()`**, called at the end of `CreateAllGraphs()` (before
  `connectgSummaryCharts()`): for every graph in `GraphView` that is not a snapshot,
  `graph->AddLayer(new gSettingsChangeLines(m_settingsChanges))`. Added last, so it paints over
  the bars (`gGraph::paint()` paints centre layers in the order added).

- [ ] **Step 3: `refreshSettingsChanges()`**: clears the stale flag; sets `*m_settingsChanges` to
  `SettingsChanges::changeDates(Statistics().settingsPeriods().keys())`, or to an empty list
  when `!p_profile`; then `GraphView->timedRedraw(0)`. Reads the map keys only.

- [ ] **Step 4: Staleness.** `ReloadGraphs()` and `RebuildGraphs()` set
  `m_settingsChangesStale = true` and call `refreshSettingsChanges()` when `isVisible()`.
  `showEvent()` calls it when stale, then `QWidget::showEvent(event)`. (The period lookup walks
  every day of the profile, and `ReloadGraphs()` runs on profile open and on every journal
  edit, so it is not done while the page is hidden.)

- [ ] **Step 5: Build the application** with the `build-oscar` skill, rerun the two suites from
  Task 2, then have the user check on the test profile:
  - one line per row boundary of Statistics > Changes to Device Settings, on the row's start date;
  - the line sits between two day columns and lines up down all graphs, including
    Weight/BMI/Feeling (they paint with a sub-day offset: compare with the green day cursor);
  - visible in the Classic look and in dark mode; not mistaken for the day cursor;
  - a clone and a pop-out show the lines; zooming and scrolling keep them on their dates;
  - no lines in Print Preview of the Overview.

- [ ] **Step 6: Commit, after asking the user.** Stage only this feature's files (the working
  tree also holds unrelated changes). Ask whether `Htmldocs/release_notes.html` should go in.
  Message via a temp file and `git commit -F`, subject
  `Overview: dashed lines at device-settings changes`, body ending `Refs #117` (a trial, so the
  issue stays open); then `git log -1 --pretty=%B`.
