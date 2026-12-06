# Event flag time: start or end of the event? (survey, 2026-11-30)

Done for GitLab #461. An event is stored as a flag time plus a value, and for most devices the
value is the event's duration. This survey asks, per loader, whether the flag time is the start
or the end of the event.

## Summary

- Most loaders flag an event at its **end**. Measured on real data for ResMed, BMC G3X, Prisma,
  Weinmann and Resvent.
- Two loaders flagged apneas earlier than the end: SEFAM at the start, and the DV6 path of the
  IntelliPAP loader one duration before the recorded begin.
- The rest store no duration, so the question does not arise.
- OSCAR's graphs take a side only for spans (CSR, periodic breathing, large leak): a span is drawn
  backwards from its flag, so the flag is its end (`gLineOverlay.cpp`, `gFlagsLine.cpp`). Apneas and
  hypopneas are drawn as a line at the flag time; their duration only shows in the tooltip and in
  the Daily events list.

## What each loader does

| Loader | Events with a duration | Flag time in the code | Measured |
|---|---|---|---|
| ResMed | OA, CA, UA, RERA; CSR span | EDF annotation time, unchanged. CSR is flagged at "CSR End". | **End**: AirSense 10 and 11, AirCurve VAuto, Lumis. ASV is less clear. |
| BMC G3X | all | card time (start) + duration | **End** |
| BMC legacy | all | start + duration, but the start is a whole minute | cannot tell |
| Prisma / Löwenstein | all | `endTime()` | **End** |
| prisma VENT | all | `endMs` | end (one event only) |
| Weinmann | all | end (record time minus 1 s) | **End** |
| Resvent | OA, CA, H, FL | card time (start) + duration | **End** |
| SEFAM | OA, CA | card time (end) **minus** duration, so the start | not confirmed, see below |
| IntelliPAP, DV6 | OA, CA, H, RERA; LL, PB, ExP spans | was: recorded begin **minus** duration | see "DV6 in detail" |
| PRS1 | PB, LL, VB spans | device time (start) + duration, so the end | not measured |
| PRS1 | OA, CA, H, FL | duration 0 in the two devices checked | - |
| IntelliPAP, DV5 | - | record time; the value is a status byte, not a duration | - |
| F&P SleepStyle, ICON | - | 2-minute bins; value 0 or 1 | - |
| Yuwell, Apex | - | duration 0 | - |
| vREM | - | device time; fixed value of 10 | no data |

Notes on the two start loaders:

- **SEFAM** moves apnea flags to the start on purpose. Its comment gives the reason that ResMed
  "passes the EDF+ annotation onset, so the convention is flag-at-start". The measurement below shows
  ResMed's annotation time is the end of the apnea, so that reason does not hold. Hypopneas there
  have no duration; their flags are moved back by a fixed 15 or 16 s.
- **DV6** takes each event's begin and end from an `E.BIN` record and flags it at
  begin minus duration, one duration *before* the recorded begin. A comment calls this an
  ad hoc adjustment that made events line up better with the flow graph. Spans (large leak,
  periodic breathing, exhale puff) get the same time; the graphs draw a span backwards from its
  flag, so these are drawn two durations before the recorded begin. See "DV6 in detail" below.

## Measurement

Method: an apnea is a stretch of flat flow. For each apnea flag with a duration `d` of 10 to 120 s,
a window of length `d` was slid along the flow waveform and its spread (standard deviation)
recorded as a fraction of the spread around the flag. If the flattest window starts one duration
before the flag, the flag is the end; if it starts at the flag, the flag is the start. Sessions
came from a development database, up to 30 or 40 per device.

| Device | Apneas | Flattest window starts at | Spread there | Reading |
|---|---|---|---|---|
| ResMed AirSense 11 | 97 | -1.00 d | 0.17 | end |
| ResMed AirSense 10 AutoSet | 207 | (before/after test) | 0.23 to 0.26 | end, 90 to 98% of events |
| ResMed AirCurve 10 VAuto | 67 | (before/after test) | 0.16 to 0.19 | end, 100% |
| ResMed Lumis 150 ST | 54 | (before/after test) | 0.21 | end, 96% |
| ResMed AirCurve 10 ASV | 78 | -1.50 d | 0.56 | before the flag, not sharp |
| BMC E5 (G3X loader) | 428 | -1.00 d | 0.22 | end |
| BMC G3 (G3X loader) | 734 | (before/after test) | 0.29 to 0.54 | end, 74 to 88% |
| Prisma 20A, 25ST, CR | 206 | (before/after test) | 0.06 to 0.15 | end, 100% |
| Weinmann SOMNObalance e | 38 | (before/after test) | 0.09 to 0.23 | end, 97 to 100% |
| Resvent iBreeze | 4 OA, 49 H | (before/after test) | 0.22 (OA) | end |
| SEFAM Néa | 246 | -0.25 d | 0.86 | weak; neither start nor end |
| SEFAM Rêve | 525 | none | - | no flat stretch found |
| IntelliPAP DV6 | 16 | -2.75 d | 0.46 | too few events to rely on |
| BMC legacy G3 | 1005 | none | 0.86 to 0.90 | no signal (whole-minute times) |

"Before/after test" rows compare only the window before the flag with the window after it; the
figure is the median ratio of the two spreads.

Limits: the database held data as imported by earlier builds, so a row shows what the loader did
at that import. SEFAM flow is sampled at 10 Hz, the others at 25 or 50 Hz. On an ASV the machine
ventilates through an apnea, so flow is not flat.

## DV6 in detail

Three machines were looked at: one in a development database, and two raw cards read directly
(`E.BIN` for the events, `R.BIN` for the flow and the per-second severity stored next to it).

**Apneas and hypopneas run about 40 s behind the flow.**

- Database machine, 11 apneas with a clear flat stretch: the flat flow starts 38 to 41 s before
  the recorded begin, whatever the length (10 to 17 s).
- Card A, 12 apneas: quiet flow starts a median 37.5 s before the recorded begin and ends a median
  40.5 s before the recorded end. Card B, 8 apneas: 39 s and 39.5 s.
- Hypopneas of 10 to 14 s, averaged (83 on card A, 93 on card B): breathing amplitude is reduced
  from about 40 s to about 30 s before the recorded begin.

**Flow limitation and snore records are on time.** `R.BIN` holds a flow-limitation and a snore
severity for every second. Over 2,068 flow limitations on card A and 2,040 on card B, the
severity goes up at the recorded begin and down within a second of the recorded end. The five
snores on card A agree.

**Not measurable here:** RERA (5 short ones, no clear pattern), exhale puff, periodic breathing,
large leak. The status bits that disabled code in the loader assigns to these, and to apneas, do
not follow the events on either card.

The flow shares the session clock: the first flow record of a session is within 3 s of the
session's begin in `U.BIN`, the last within 2 s of its end. So the 40 s is a delay in when the
machine logs an apnea or hypopnea, not a shifted flow.

**What the loader does now (#462):** an event is flagged at its recorded end, and for central
apnea, obstructive apnea and hypopnea 40 s before that (`dv6EventFlagTimeMs()`). Before, every
event was flagged at the recorded begin less the duration. For a 10 s apnea that was 20 s after
its real end; for flow limitations, snores and the spans it was one duration before the event
began.

## What this means for `respiratory_events` (#461)

`Session::extractRespiratoryEvents()` stores the flag time as `start_time` and flag + duration as
`end_time`. That is right only for the two start loaders. For every end loader, `start_time` is the
end of the event and `end_time` is one duration late.

A fix that assumes "flag = end" for all devices corrects the end loaders and breaks SEFAM and DV6
apneas, unless those two loaders are first changed to flag at the end, or the table code is told
which convention a loader uses.

## Decision (2026-11-30)

"The flag marks the end of the event" is the rule for every loader.

- The table follows it: `end_time` is the flag time and `start_time` is the flag time minus the
  duration. Rows written before are rebuilt from the stored event lists when a profile is next
  opened (#461).
- SEFAM was changed to flag at the end (#462). Nights imported before keep their old flag
  times, and with them table rows one duration early, until they are imported again.
- DV6 was changed to flag at the end too, allowing for a 40 s delay in its apnea and hypopnea
  records (#462, "DV6 in detail"). The same applies to nights imported before.

## Other things to know

- PRS1 timed breaths are also flagged at the start (`t - duration`, `prs1_loader.cpp`). They last
  a second or two, so the effect is small.
- A flag can only be as exact as the device's event clock. Some devices stamp events more
  coarsely than they sample flow (BMC legacy: whole minutes), so a flag may never line up with
  the flow graph, whichever end it marks.
- BMC G3X nights imported before #460 was fixed have a waveform that drifts early through the
  night, by a second for each dropped packet (33 s by the end of one night). Late in such a night
  a flag can sit tens of seconds away from its apnea. Importing the night again removes the drift.
