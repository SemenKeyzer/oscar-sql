# Weinmann SOMNObalance e Loader

**Source:** `oscar/SleepLib/loader_plugins/weinmann_loader.cpp` / `.h`
**Data version:** `weinmann_data_version = 3` (unchanged). The loader now stores its data under the real serial number of the device instead of the old hard-coded `141819`, so old and new data never share a device and no re-import is needed. Increment the version whenever a later change alters data that was imported before (for an exception see section 7).
**Origin:** ported from TBM's SleepyHead fork; the event table, timing, suppression rules and bounds checks were verified or added for OSCAR against
WEINMANNsupport (the manufacturer's Windows software) using real cards.

---

## 1. Card layout

The loader needs one file, `WM_DATA.TDF`, in the root of the SD card (`Detect()` checks that it exists). It also accepts a folder
whose immediate subfolders each hold a card: the backup folder of the device, or cards the user saved (section 6a).
The settings file `WM_PARA.TPG` has the same XML settings block as `WM_DATA.TDF` at `DeviceConfigOffset`.

`WM_DATA.TDF` = **XML index** (`<desc>...</desc>`, ISO-8859-1, one `<par name=".." val=".."/>` per line) followed directly by **binary blocks**.
All offsets in the index are absolute file offsets; integers are little endian.

| Block (index key) | Content | Record |
|---|---|---|
| `DeviceConfigOffset` | XML settings block (device, firmware, serial, usage hours, ...) | - |
| `YearComplianceOffset` | year compliance (not used) | - |
| `WeekComplianceOffset` | week records, `WeekComplianceCount` of them | 0x84 B |
| `WCD_Pin_Offset` | week data: inspiratory pressure | 1440 B per week record |
| `WCD_Pex_Offset` | week data: expiratory pressure | 1440 B |
| `WCD_Snore_Offset` | snore bit field (1 bit = 2 min), **not read** (same information as the snore epochs) | - |
| `WCD_Lf_Offset` | week data: leak | 1440 B |
| `WCD_Events_Offset` | week data: events, 460 x 6 B | 2760 B |
| `WCD_IO_Offset` | week data: mask on/off (I/O) records | 180 B |
| `DayComplianceOffset` | day records, `DayComplianceCount` of them | 0xD6 B |
| `TID_Flow_Offset` | day data: flow waveform | 5 Hz |
| `TID_Status_Offset` | day data: status bits | 2 Hz |
| `TID_P_Offset` | day data: pressure | 2 Hz |
| `TID_AMV_Offset` | day data: relative minute volume | 0.5 Hz |
| `TID_Events_Offset` | day data: events | 6 B per event |

The keys must appear in this order in the file (week keys ascending; day keys either all missing/0 on a week-only card, or ascending).
The size of a block is the difference to the next offset (the last one runs to the end of the file or to `DayComplianceOffset`).

### Week data versus day data

* **Week data** (up to 60 usage days) is low resolution: 1 sample/min for pressure and leak, 2 s resolution for events. It always exists.
* **Day data** (detailed) only covers about 33-34 hours (4 to 6 records; a short session is a record of its own), it exists only if
  the device stores detailed data (storage settings, see section 8). When a new night does not fit, the device drops the oldest
  record whole (section 2).
  It holds flow, pressure, status bits, relative minute volume and events with full resolution.
* A night that exists as day data replaces the low resolution session created from week data (`new_sessions` / `delete new_sessions.take(ts)`).
* A night already stored from week data only (for example from a newer card, when cards are imported in reverse order) is replaced
  by the day data of an older card: the stored session is destroyed (`Session::Destroy()`) and the detailed one is added. The test is
  whether the stored session has `CPAP_FlowRate`; week sessions never have it. A night already stored with day data is skipped.
  Matching relies on the start time of the day record being equal to the start time of the week session, as within one card.

---

## 2. Records

### Week record (0x84 B)

Date/time of the session start (year as two bytes, month, day, hour, minute, second), then two groups of counts (16 bit, the
session count one byte): what the device wrote for this day, and the size of the slot of the record in each block.

| Data | Written | Slot size (always) |
|---|---|---|
| sessions (I/O records, start and duration of each session) | +68 (`wnsess`) | +100: 30 |
| inspiratory pressure, minutes | +70 | +102: 1440 |
| expiratory pressure, minutes | +72 | +104: 1440 |
| snore bits (2 min each) | +74 | +106: 720 |
| leak, minutes | +76 | +108: 1440 |
| events | +78 (`wevtCount`) | +110: 460 (`wevtLength`) |

The loader takes the duration of each session from the I/O table and its offset into the pressure/leak slots from the durations
of the sessions before it. The pointers into the slots are checked against the block sizes.

**Only the first `+78` events of the event slot belong to the day.** The device keeps 60 week records and reuses the slots of a
record 60 days later without clearing them, so behind the events of the day the slot still holds those of older days, up to an
`FF FF` end marker (on 32 cards it followed the events of the day directly in only 13 of 1920 records). They are the ends of
the event lists of older nights that used the slot (runs of them were found among the events of nights on a card from 2020,
for example the night of 2020-11-10 in the slot of the night of 2026-10-11, 2161 days later), so their times usually fall
inside the night. Until 2026-11 the loader read up to the end marker,
which gave week-only nights about 60 % more events than the device counts (section 4).

Sessions starting between 00:00 and 12:00 belong to the night that began on the previous day (`date.addDays(1)` logic is applied
to the *evening* date; see the code for the exact 12:00 noon convention). The operating manual confirms it: each therapy day
begins and ends at 12 noon, data from midnight to noon belong to the previous calendar day.

### Day record (0xD6 B)

| Offset | Meaning |
|---|---|
| +8 | start of the session in the flow block |
| +12 | start in the status block |
| +16 | start in the pressure block |
| +20 | start in the AMV block |
| +24 | start in the event block |
| +0x44, +0x48, +0x4C, +0x50 | lengths of the flow, status, pressure and AMV data |
| +0x54 | number of event records |
| +0x80 ... +0x93 | deleted sample counts (flow, status, pressure, AMV, events) of a record whose beginning the device has overwritten |
| +0xBC / +0xBE | LPL / UPL (pressure limits, 1/1000 cmH2O) |
| +0xC0 | pressure rise |
| +0xC1 | mode (7 = CPAP, 4 = APAP) |

Session duration = `min(pressure length / 2, flow length / 5)` seconds; the last second is cut.
If the deleted AMV count (+0x8C) is not 0, the remaining data starts `ceil(count / 5)` seconds later. Only the session start
moves; the session ID stays the time of the record, so the night still matches its week session (`SessionExists()`,
`new_sessions`). **Not verified**: the counts are never non-zero on the test cards, and when they can be is not known.

What the test cards show instead (32 cards: one from 2020, and 31 cards written every day from 27.10. to 26.11.2026):

* All deleted counts (+0x80 ... +0x93) are 0. The device drops the oldest records whole rather than overwriting the
  beginning of one.
* From one daily card to the next (30 changes) the device only dropped records from the start and added new ones at the
  end; the records it kept were unchanged. The oldest record of each card is byte-identical (flow, status, pressure, AMV,
  events) to the same record on the previous card.
* A record is dropped whole even when part of it would fit. The fullest card held 34.3 hours of flow, yet after dropping,
  16 of the 30 cards held more than 1 hour less, up to 3.4 hours less. The limit lies between 34.3 and 39.4 hours of flow.
* The day data blocks are not a fixed ring buffer: their size follows the data they hold (the flow block in steps of
  3072 bytes), so the size of `WM_DATA.TDF` varies from card to card.

---

## 3. Waveforms

| Data | Rate | OSCAR channel | Notes |
|---|---|---|---|
| Flow | 5 Hz | `CPAP_FlowRate` | Compressed byte, decompressed to the total flow; stored is the respiratory flow, see section 3a. |
| Pressure (day) | 2 Hz | `CPAP_Pressure` | Stored as `CPAP_Pressure` (like week data), because Overview takes median/95 % from this channel. |
| Pressure (week) | 1/min | `CPAP_Pressure` | |
| Leak (week) | 1/min | `CPAP_Leak` | Unintentional leak, same compression as the flow (`wmDecompressFlow()`); byte 75 = 0.5 l/min, values below 0 are clamped to 0. |
| Leak (day) | 2 Hz | `CPAP_Leak` | **Not on the card**: derived from flow and pressure like WEINMANNsupport does, see section 3a. |
| Relative minute volume (day) | 0.5 Hz | `WM_rRMV` (0xd140) | One byte per 2 s, 0-255, **100 = reference value**. The signal is *relative*, it is not l/min, do not store it as `CPAP_MinuteVent`. Daily does not draw channels automatically: `WM_rRMV` is listed in `cpapcodes`, in both graph order lists, in the line chart layers and in the statistics channel list of `daily.cpp`. |
| Status bits | 2 Hz | `CPAP_LargeLeak`, `CPAP_VSnore`, `WM_Artefact` | Bit 6 large leak, bit 7 snoring, bit 2 artefact (merged with event code 100). A span runs from the first sample with the bit to the first sample without it (or to the end of the session). |

### 3a. Flow and leak of detailed days

The signals are derived so that the result matches the values shown by WEINMANNsupport (`wmDecompressFlow()` and
`wmFlowAndLeak()`). All values are in 0.1 l/min and 0.1 hPa.

**Flow compression.** One byte per sample:

| Byte v | Flow (0.1 l/min) |
|---|---|
| v < 50 | 45 v - 2478 |
| 50 <= v < 200 | 10 (v - 50) - 245 |
| v >= 200 | round(1250 (v - 200) / 56) + 1261 |

The fine middle range is about -24.5 ... +124.5 l/min of *total* flow; only coughs, mask-off periods and the like reach the coarse ranges.
The leak of the week data uses the same compression.

**Respiratory flow** (stored as `CPAP_FlowRate`, 5 Hz):

1. The flow is interpolated to 10 Hz.
2. A baseline follows it slowly: it moves by about 1/150 of the distance per sample while the flow crosses it or stays within 40 l/min,
   and faster (down to 1/2) the longer the flow stays more than 40 l/min on one side. It is settled with 100 steps on the first value,
   smoothed again by 1/32 per sample and sampled at 2 Hz: this is the mean total flow (vent flow + leak).
3. Respiratory flow = flow - mean total flow.

**Leak** (stored as `CPAP_Leak`, 2 Hz):

1. Mean pressure = the pressure smoothed by 1/16 per sample.
2. Every 15 s a 30 s window (60 samples) is checked; if the summed absolute deviation is at most 120 l/min for the mean flow and
   at most 25 hPa for the pressure, its means are a point of the vent curve. Per pressure class of 0.5 hPa (3 ... 20 hPa) the point with
   the lowest flow relative to a typical vent curve (11 l/min at 4 hPa, 45 l/min at 30 hPa) is kept.
3. The lowest of these points, and the lowest one at least 1.5 hPa away from it, define the vent curve of the night: a parabola
   pressure = a flow^2 + b flow through both points (or through one point and an assumed second point 20 l/min and 10 hPa higher).
4. Leak = mean total flow - vent flow at the mean pressure, not below 0.

A night without any quiet window uses the typical curve. The baseline starts fresh for every record.
No settings of the OSCAR profile (mask leak profile) are used.

---

## 4. Events

An event record has 6 bytes: `[code, hour, minute, second, dataLo, dataHi]`.

* The time stamp is the **end** of the event **+ 1 s**.
* `data` is the duration in 1/10 s. Day data: `duration = ceil(data / 10)`. Week data: `floor(data / 10)` (rounding up produced out-of-order events there).
* Start = stamp - 1 s - duration. Only events that *start inside the session* are kept (window filter).
* Codes >= 0x80 are **settings changes** (0x84 soft start, 0x85/0x86 soft start time/pressure, 0x87/0x88 humidifier), not events.
* Week data: only the first `+78` events of the slot of the record are read (section 2). Checked with 31 daily cards: the week
  data of the newest card gives its 30 nights the same apneas, hypopneas, flow limitations and epochs as the day data of
  these nights in 28 of them; in the other two one event of the last minute is missing, because a week session ends about
  a minute before the day record. For 55 week-only nights OSCAR's AHI matches the RDI of the device diary (`WM_DIARY.CSV`):
  1.79 against 1.80 per hour, each night within 0.3 (before the fix 2.92 per hour).

### Code table (`wmEventChannel()`)

| Code | Meaning | OSCAR channel | Verified |
|---|---|---|---|
| 3 | epoch with severe obstruction | `WM_EpSevereObs` | yes |
| 4 | epoch with mild obstruction | `WM_EpMildObs` | yes |
| 8 | flow limitation | `CPAP_FlowLimit` | yes |
| 9 | RERA | `CPAP_RERA` | yes |
| 10 | epoch with flattening | `WM_EpFlowLimit` | yes |
| 11, 12 | RERA (with snoring) | `CPAP_RERA` | **no** |
| 16 | obstructive hypopnea | `CPAP_ObstructiveHypopnea` | yes |
| 17 | central hypopnea | `CPAP_CentralHypopnea` | yes |
| 34 | epoch with snoring | `WM_EpSnore` | not in test data |
| 64 | central apnea | `CPAP_ClearAirway` | yes |
| 65 | obstructive apnea | `CPAP_Obstructive` | not in test data |
| 100 | artefact | `WM_Artefact` | yes |

Deliberately **not imported**: 0x12, 0x13, 0x28, 0x2A, 0x46, 0x91 (internal analysis markers that WEINMANNsupport does not show) and 96/97 (mask open - OSCAR has no channel for it).
Across all cards tested so far no unknown code other than 0x84-0x88 occurred. counting the raw codes of the day event table (a small script that parses the index and tallies the code byte of every 6-byte record) is the quickest way to check a new card.

### Suppression rules (`wmSuppress()`)

WEINMANNsupport does not show events that overlap certain other events; without these rules OSCAR shows more events than the manufacturer's software:

1. A **RERA** is suppressed by an overlapping obstructive apnea or obstructive hypopnea.
2. A **central apnea / central hypopnea** is suppressed by an overlapping obstructive apnea, obstructive hypopnea or (not suppressed) RERA.
3. Suppressed events do **not** suppress other events.

Overlap: `a.end > b.end - b.duration` and `a.end - a.duration <= b.end`.

### RERA and RDI

* Week data: Weinmann drops RERA events of the week data (it shows no RERA statistics for such nights), so the loader does not add them either.
* Weinmann's RDI = apneas + hypopneas **without** RERA; OSCAR's RDI includes RERA. Small differences in RDI against WEINMANNsupport are expected.
* The RDI in the device diary (`WM_DIARY.CSV`) also counts central apneas and hypopneas that overlap a RERA, which
  WEINMANNsupport does not show (suppression rule 2). On nights with such events OSCAR's AHI is below the diary: on the test
  device 1.33 against 1.8 and 1.85 against 2.3 per hour (2026-10-23 and 2026-11-22, four central hypopneas each); without the
  suppression rules 1.81 and 2.34. The 55 week-only nights of section 4 stay within 0.3 per hour of the diary because they
  have fewer such events: 16 of them have one or two (at most 0.21 per hour below the diary), the others none.

---

## 5. Settings / channels defined by the loader

`WM_*` channels (humidifier status/level/usage, SoftPAP lock/level, soft start, pressure rise, mask test, autostart, info menu, diary, automatic/manual storage,
usage/therapy/humidifier time, firmware, epochs, artefact) are registered in `WeinmannLoader::initChannels()`. Mode/pressure settings come
from the settings block (`CPAP_00`, `LPL__00`, `UPL__00`, `SSTME00`, ...), mode 7 = CPAP, 4 = APAP.

---

## 5a. Settings block and its checksum

The device settings are an XML block (`<par name=".." val=".."/>`, ISO-8859-1) in two places: the file `WM_PARA.TPG`
(the whole file, after a UTF-8 BOM) and `WM_DATA.TDF` at `DeviceConfigOffset`. Both have the same keys.

The last parameter `CRC__00` is a checksum of all other parameters:

* Message: the `val` attributes of all parameters except `CRC__00`, in file order, concatenated as one string (names and
  separators are not included), encoded as ISO-8859-1.
* Algorithm: CRC-16/CCITT-FALSE (polynomial 0x1021, initial value 0xFFFF, no reflection, no final XOR).
* Result: written as a decimal number.

```python
def crc16(data, c=0xFFFF):
    for b in data:
        c ^= b << 8
        for _ in range(8):
            c = ((c << 1) ^ 0x1021) & 0xFFFF if c & 0x8000 else (c << 1) & 0xFFFF
    return c
```

Checked on `WM_PARA.TPG` and on the settings block of two `WM_DATA.TDF` files; the calculated value matched the stored
one in all three cases.

Consequence: editing a value by hand without recalculating `CRC__00` makes the file inconsistent. It is not known whether the
device itself checks the CRC when it reads the card. The loader does not check it (yet); a mismatch could be reported as a
damaged card together with the index checks of section 6. The settings block holds therapy settings (pressure, mode, storage),
so it should only be changed through WEINMANNadjust.

---

## 6. Robustness (damaged cards)

TBM reports that damaged cards ("hiccups") crash the manufacturer's software. The loader therefore checks:

* `wmIndexValid()` right after `ParseIndex()`: week keys ascending and inside the file, day keys all zero or ascending, `WeekComplianceOffset - YearComplianceOffset >= 752`,
  record counts fit into their blocks. A card failing this is rejected (`return -1`, log: *the index of WM_DATA.TDF is damaged*).
* Week record: session count <= 30, event count (+78) <= slot size (+110), cumulative offsets inside the 1440 B blocks, event and I/O pointers inside their blocks -> the remaining week data is ignored.
* Day record: valid date, every start + length inside its block, usable length -> the record is skipped (*skipping a damaged session record*).

All records of the real test cards pass these checks.

---

## 6a. Card backups and rebuild

The card only holds the last 60 days (detailed data: about 5 nights), so `BackupCard()` copies each imported card into the
backup folder of the device, `Backup/<yyyyMMdd_HHmmss>/`, named after the time the device wrote the card (`DEVDA00`/`DEVTM00`,
else the file time). Only the files of the device (`WM_*`: `WM_DATA.TDF`, `WM_PARA.TPG`, `WM_DIARY.CSV`) are copied,
`WM_DATA.TDF` last and under a temporary name, so a folder that holds it is complete.

* No copy is made when backups are switched off in the preferences (`backupCardData()`), when the card is imported from inside
  the backup folder (rebuild), or when the folder of that time already holds an identical `WM_DATA.TDF` (the same card imported
  again). A different card with the same time gets `_2`, `_3`, ...
* The copy is made before the import: a card with nothing new for the database can still hold nights a rebuild needs.
* `Open()` of a folder without `WM_DATA.TDF` imports each immediate subfolder that holds one, oldest card first (by the time the
  card was written). Rebuild CPAP Data and an upgrade of `weinmann_data_version` open the backup folder this way; users can import
  a folder of saved cards in one go. `Detect()` and `PeekInfo()` (newest card) accept such a folder too.
* Pruning (`PruneBackups()`, after each import that made a copy, unless switched off in the preferences: "Remove Weinmann card
  backups that other backups make redundant", `PruneCardBackups`, on by default, shown only in profiles with a Weinmann device):
  a backup is removed when each of its nights is also in another
  kept backup, at least as complete and with the same settings. Week days are compared by the start of their first session
  (number of sessions, total length), detailed nights by the start of the day record (first and last second of the data, so a
  night whose beginning the device overwrote never replaces the complete one), settings by the whole settings block except
  `DEVDA00`, `DEVTM00`, `USETM00` and `CRC__00`, which change with every card. Records that `Open()` skips as damaged do not
  count, a backup that cannot be read is never removed and covers nothing, and only folders named by `BackupCard()` are removed.
  Backups are checked oldest first, each against all others still kept, so the nights a rebuild restores stay the same.
* Before Rebuild CPAP Data purges the device, `rebuildLossWarning()` lists the nights the backups cannot restore: sessions in
  the database that no backup holds (imported before card backups existed, or while they were switched off), and detailed
  sessions that a backup holds only as week data. Matched by session id, which is the start time of the day record or of the
  week session, as `Open()` creates them. When the sessions are not loaded yet (upgrade of the data version) it says from which
  night on the backup holds data.
* Size: a card is about 1.6 MB. With an import every morning about every fourth card stays (a card holds the detailed data of
  about 4 nights), about 150 MB a year instead of 600 MB.
* After a rebuild from pruned backups a night can come from a later card than at its first import. Data and settings are the
  same; only the counters of the device stored with each session (`WM_UsedTime`, `WM_TherapyTime`, `WM_HumidifierTime`: totals
  at the time the card was written) can be higher.
* Tested with 8 real cards (24.10. to 22.11.2026): imported one by one, as one folder, and rebuilt from the backup, the databases
  had the same sessions, settings, channels and event lists. Synthetic cards (the same nights written twice, matching settings,
  a truncated first night) were pruned as expected, and a rebuild from the pruned backup differed only in those counters.
  A profile imported mostly without backups got a warning of 27 missing and 19 reduced nights; a rebuild lost and reduced
  exactly those nights.
* Tested with 31 daily cards (27.10. to 26.11.2026), imported one by one: 10 backups stayed (17 MB instead of 52 MB), about
  every fourth card, and the card of 28.10. because the soft start setting changed after it. Importing the folder of all 31
  cards at once kept the same 10 backups and gave the same database. A rebuild from the 10 backups gave the same sessions,
  data, events and settings; only those counters differed, on 23 sessions.

---

## 7. Known gaps / ideas

* Outside the loader files: `daily.cpp` (the graph for `WM_rRMV`) and the preference for pruning the card backups
  (`profiles.h`, `preferencesdialog.cpp`/`.ui`, `database/preferences_repository.cpp`).
* Cancel discards the import of the current card (nothing of it is saved, no stored session is replaced), so the import can simply
  be repeated. In a folder of cards (section 6a) the cards before it stay imported.
* `weinmann_data_version` stays at 3 (see the header of this note). Users with data imported by the old loader can delete the old device (serial `141819`) by hand.
* The fix of the week events (section 2) changes data imported before, but the version stays at 3: an upgrade purges the device
  and rebuilds it from the card backups, which exist only since 2026-11, so most users would lose nights. Week-only nights
  imported before the fix keep their extra events until Rebuild CPAP Data, followed by an import of the saved cards.
* Mask open events (96/97) are not imported (no OSCAR channel).
* Codes 0x0B / 0x0C as RERA are taken from Weinmann's table, not verified with real data.
* The card holds no leak curve for detailed days; the leak is derived as in section 3a.
* `PopulateSettings()` applies the *current* settings block of the device to all sessions of the week data (up to 60 days). A pressure change within that period is therefore attributed to earlier nights too: the week records carry no per-day settings that the loader decodes. Detailed days read pressure mode and limits from their own day record.
* Prisma devices use different formats (`.pdat` ZIP, `.wmedf` EDF, `statistic.psstat`) and are not supported by this loader.
* Classification of central/obstructive events is done by the device via OPP; it is unreliable below about 6 cmH2O.
* The device splits sessions after 10 h.
* Icon `wmsb2.png` is not part of the loader and is meant for a separate patch.

---

## 8. For users: getting detailed data onto the card

The device has two settings, "Automatic data storage" (`STRDA00`) and "Manual data storage" (`STRDM00`).
Each is "Compliance" (0), "Compliance + efficacy" (1) or "Detailed data" (3). The loader shows both as the
device settings `WM_AutoStorage` and `WM_ManStorage` in the Daily sidebar.

* **Automatic data storage** is triggered after every finished sleep session, when the device is switched off.
* **Manual data storage** is triggered by keeping the Info key (the (I) key, key 4 in the physician manual) depressed. The on/off key only switches the device on and off.

Detailed days are on the card only if the setting of the trigger that ran is "Detailed data". A device with both
set to "Detailed data" (like the test device) stores detailed data after every session without manual action.
If detailed days are missing, check these settings first. The settings are made in WEINMANNadjust
(the physician software), not on the device.

For the manual save, hold the Info key until the timer counts down and the red SD LED lights up (TBM, forum).
The timer must run for more than 20 s, otherwise only overview/compliance data is stored. Wait until the LED goes off before removing the card.

Always switch the device off with the on/off key before pulling the plug, otherwise the therapy data are not stored completely
(operating manual, "Save energy").

Import soon afterwards: the card holds only about 33-34 hours of detailed data (with nights of 8 hours or more only 4 nights),
week data about 60 usage days. To keep every night in full detail, import at least every 3 days.
Cards can be imported in any order: a night that is known only from week data is upgraded when a card with its detailed data is imported.

OSCAR keeps a copy of each card it imports (section 6a), so Rebuild CPAP Data restores the nights imported since. Nights imported
before card backups existed are not in the backup, and Rebuild CPAP Data lists them before it deletes anything. Import saved
copies of older cards once to add them (each card in its own folder; selecting the folder that holds these folders imports all
of them).

### Device clock

The device stores its local time without a time zone and does not change between summer and winter time by itself. The loader
reads the times as local time of the computer, so a clock that is off shifts the nights in OSCAR by the same amount. Set the
clock after every change between summer and winter time, and now and then against drift. On the test device the clock had not
been set for a long time; after it was set to the correct winter time on 2026-10-26, the nights started at about 22:55 instead
of about 00:20.

Time and date are set in the physician menu (Weinmann, "SOMNObalance (e) / SOMNOsoft 2 (e) Instructions for making settings",
section 3), which also holds the therapy settings, so change only these two:

1. With the device on standby, keep the softstart key depressed and also press the humidifier key. After about 4 seconds the
   first parameter flashes.
2. Press the humidifier key to move to the next parameter, up to `Time` (hh:mm) and `Date` (DD.MM.YYYY).
3. The on/off key (+) and the softstart key (-) change the value; the device adopts it when the next parameter is selected.
4. Leave the menu with the Info key, or wait 15 s without pressing a key.

Days recorded before keep their times: on the test device the week data of the following cards still had the nights before
2026-10-26 at the old clock time.

---

## 9. Testing

* Compare Daily and Overview of OSCAR with WEINMANNsupport for the same nights: events per type, indices, pressure 95 %/median.
* Check the raw event codes of a new card for unknown codes.
* Syntax check without a full build: `g++ -std=c++17 -fPIC -fsyntax-only -Wall -Wextra` with the Qt6 include paths.
* After changing data that was imported before, increment `weinmann_data_version`.
* Backups: import cards one by one, as one folder, and the backup folder into a new profile (`--import Weinmann <folder>`), then
  compare the databases (sessions, settings, channels, event lists).
