# Overview: lines at device-settings changes (GitLab #117)

Status: design for a first trial, 2026-12-03.

## Intent

On the Overview page it is hard to see where the device settings changed, so it is hard to
pick the days on one set of settings and compare them with another. #117 asks for a delimiter
between day columns at each change. A vertical line, as the Insights card "Since the latest
settings change" draws, is what is wanted.

## Goals

- A vertical line in every Overview graph at each change of device settings.
- Each line matches a row boundary in the Statistics table "Changes to Device Settings", so
  the two pages agree.

## Non-goals (for this trial)

- Marking User Notes dates. Some people write a note every night; it would be clutter.
- Filtering short runs. Insights skips runs under 5 nights for its comparison; Overview does
  not. A settings change made mid-night gives a one-night period (its pressure text mixes the
  old minimum with the new maximum) and so two lines a day apart. Left as is, to judge by eye.
- Printing the lines, a tooltip saying what changed.

## What counts as a change

The Statistics definition (`Statistics::updateRXChanges()`), unchanged: a CPAP night starts
a new period when its mode (`Day::getCPAPModeStr()`), pressure settings
(`Day::getPressureSettings()`), pressure relief (`Day::getPressureRelief()`) or device
differs from the previous CPAP night. "Device" follows the "combine similar machines"
preference, as the table does. A device switch therefore draws a line.

Change dates = the start date of every period from `Statistics().settingsPeriods()` except
the earliest. Insights' further rules (`Insights::latestSettingsChange()`) are not used.

## Approaches

- **A. A layer of its own (chosen).** A small `Layer` that paints only the change lines,
  added to every Overview graph after its chart layer so the lines are over the bars. One
  paint routine serves the bar charts, Session Times and Weight/BMI/Feeling. Easy to remove
  if the trial is not liked.
- **B. Draw in the chart classes beside the day cursor.** No new class, but three paint
  routines (`gSummaryChart`, `gSessionTimesChart`, `gOverviewGraph`), each with several early
  exits, any of which could be missed.
- **C. Draw in the grid or date-axis layer.** Those paint before the bars, so the line would
  be hidden where bars touch (Classic look, narrow slots).

## Design

- **Line:** 1 px, dashed, full height of the plot, at the left edge of the slot of the first
  night on the new settings. Same slot arithmetic as the day cursor (`OverviewBars`), so it
  lines up in every graph and with the bars. A neutral ink from `GraphTheme` that reads in
  light and dark and is not mistaken for the green day cursor.
- **Where it shows:** every Overview graph, including clones and pop-outs (the layer
  implements `Clone()`). Not when `graph.printing()`.
- **On/off:** "Show settings changes" in each Overview graph's menu (the hamburger button, or
  right-click in the Classic look), after "Reset graph heights". One program-wide setting
  (`ShowSettingsChanges`), on by default: changing it in one graph's menu changes it for all
  of them, clones and pop-outs included. The item is offered only by graphs that have the
  line layer, so not on the Daily page, and the Insights card is not touched. (Added after
  the first look at the trial.)
- **Details button:** a line that would pass through the hovered day's Details button starts
  just below it.
- **Data:** the Overview page holds one list of change dates, shared with the layers, and
  refreshes it when the page reloads (import, preference change, profile change).
- The layer takes no part in the graph's range or emptiness: it reports itself empty, has no
  minimum size and handles no mouse events.

## Left to the builder

- Where the "periods to change dates" function lives; it should be UI-free and unit-tested
  (first period has no line; a device switch has one; days without data between two periods
  put the line at the first night of the later one).
- A slot-edge helper beside `OverviewBars::daySlotLineX()`, with a test.
- Check the line's position in Weight/BMI/Feeling, which paint with a sub-day offset.
- `settingsPeriods()` walks every day and may show its progress bar. Measure it on a long
  profile; if it is noticeable when the profile opens, work the dates out the first time the
  Overview page is shown instead.
- Check against the Statistics table on the test profile: one line per row boundary.
