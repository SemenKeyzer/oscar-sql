# Contec RS01 sleep apnea screen meter

A wrist-worn screener that records SpO2, pulse, the pleth wave and nasal airflow (a cannula
pressure sensor). OSCAR reads its recordings as files; it never downloads over a protocol and
never writes to the device.

Sources: Semyon Keyzer's reader (merge requests !105 and !107), checked against one full night
from a real device (`10170150`, 7 h 45 m 37 s, read without a missing second); the README of
mrbluematrix's `contecRS01_2_oscar` converter, worked out independently from Contec's ResMon
Plus 3.0.2.2. Contec's RS10 uses the same family of files with other signals (see
StepUp-Solutions' `ContecSEGParser`); OSCAR has not been tried on one.

## How the device shows up

Over USB the RS01 is two things at once:

- a mass-storage disk, its TF (microSD) card, with the volume name `SLEEP METER`;
- a HID interface, `28e9:01f3`, with the same commands and 64-byte reports as the CMS50
  Version 2 cable. OSCAR uses it only to set the clock (below).

On macOS a volume mounted writable gets files written to it by the system, and the device
damages its recordings afterwards; the wizard page warns and says how to mount it read-only.

## Files

One folder per recording, named `MMDDhhmm` (no year), holding `MMDDhhmm.HD` and `001.SEG`,
`002.SEG`, …

### `.HD`: 506 bytes, fixed-width ASCII fields padded with spaces

| Offset | Width | Content (in the sample) |
|---|---|---|
| 0 | 22 | device and version codes (`110160`) |
| 22 | 14 | start, `yyyyMMddHHmmss`, the device's local clock |
| 36 | 16 | zero bytes |
| 52 | 32 | binary, unknown |
| 84 | 32 | spaces |
| 116 | 4 | bytes of each segment's header (`512`) |
| 120 | 4 | records per segment (`600`) |
| 124 | 4 | seconds per record (`1`) |
| 128 | 4 | bytes before the signals in a record (`4`) |
| 132 | 4 | bytes after them (`0`) |
| 136 | 2 | number of signals, *n* (`4`) |
| 138 | 8 × *n* | labels (`Flow`, `PR`, `SpO2`, `Pleth`) |
| … | 4 × *n* | samples per record (`50`, `1`, `1`, `100`) |
| … | 4 × *n* | bytes per sample (`2`, `1`, `1`, `1`) |
| … | 8 × *n* | units (`Pa`, `PerMin`, `Percent`, none) |
| … | 8 × *n* | digital maximum (`4095`, `250`, `100`, `127`) |
| … | 8 × *n* | digital minimum (`0`, `0`, `0`, `0`) |
| … | 8 × *n* | physical maximum (`511`, `250`, `100`, `100`) |
| … | 8 × *n* | physical minimum (`-511`, `0`, `0`, `0`) |
| … | 32 × *n* | unknown (`1 1 1 1`) |

The reader takes the record layout from these fields; only their positions are fixed in the code.

### `.SEG`

A header of 512 bytes (the segment's number as three ASCII digits, then zeros), then one record
per second, 206 bytes in the sample:

| Offset | Size | Content |
|---|---|---|
| 0 | 2 | `FF FF` |
| 2 | 2 | record number in this segment, from 1, little-endian |
| 4 | 100 | Flow, 50 × uint16 little-endian |
| 104 | 1 | pulse rate; 0 = no reading |
| 105 | 1 | SpO2; 0 = no reading |
| 106 | 100 | Pleth, 100 × uint8 |

A full segment is 600 records (10 minutes, 124,112 bytes). A record's time is its segment's
number and its own number; a record without the marker or with a number out of range is a
missing second.

## In OSCAR

- `SleepLib/loader_plugins/rs01_reader.*` reads a folder, `rs01_import.*` copies it to
  `<profile>/Backup/RS01/<start>/<name>` and makes one oximeter session of it
  (`MT_OXIMETER`, loader `ContecRS01`, serial `RS01`). `rs01page.*` is the wizard page.
- **SpO2, pulse and pleth are the device's values, scaled by the header and nothing else.**
- **The flow is shown as a CPAP's flow is: 0 at rest, breathing in upwards, not smoothed.** The
  device records the cannula pressure as its sensor reads it, offset included, and leaves the
  zeroing to Contec's software: on the sample night the resting level is about 10 Pa below
  zero, against breaths of some 15 Pa either way, and it stays within 2 Pa of that all night
  (half-hour medians). Breathing in lowers the pressure (the contributor's test recording of
  long breaths, `10172127`, and the shape of the breaths in the sample: the steep crossing is
  the upward one). So the reader takes the recording's median count as the resting level and
  gives each sample as (rest − count) × the header's step. One whole count serves the whole
  recording, so the shape and size of every breath are as recorded and
  recorded = `flowRest` − value; the files in `Backup/RS01` stay untouched. Contec's ResMon
  2.4.1 goes further on its own demo case (a low-pass filter and a moving baseline, no change of
  sign); OSCAR does not filter, which would take out the ripple of snoring.
- Stored exactly: a waveform is kept as whole steps of a gain, so the gain is the device's step
  for SpO2, pulse and pleth, and half its step for the flow (511/4095 Pa; the flow's values are
  whole steps, so twice that).
- SpO2 and pulse readings of 0 are gaps, as the device means them.
- The wizard finds the disk by its name, or else by recording folders on a FAT volume; a copied
  folder can be chosen instead.
- Not done: the RS10.

## Setting the clock

On the wizard page, "Set the RS01's clock" (`rs01_clock.*` for the commands, `rs01_clocksetter.*`
for the exchange, over OSCAR's own `ViatomBle::UsbLink`, so the same on Linux, Windows and macOS):

| Sent | Answer |
|---|---|
| `81 01`: what are you? | `F1`, the model in 8 characters (`RS01    `), checksum |
| `83 YY MM DD hh mm ss 00 00 CS`: the computer's local time, YY from 2000 | `F3 00 73` |

The checksum is the sum of the bytes before it, the command's taken without its top bit, in 7
bits. Only a device that answers as an RS01 is sent the time; the time is the nearest whole
second, taken just before it is sent. Each answer has one second. Nothing else is sent.

On Linux the device is opened through hidraw, which needs the udev rule
(`Building/Linux/60-oscar-viatom-usb.rules`, a line for `28e9:01f3`); the page offers to install
it when the device is found but can't be opened.

The commands come from Semyon Keyzer's merge request !146 (which sent them through the HIDAPI
library on Windows and macOS only) and agree with mrbluematrix's README. **OSCAR's exchange has
not been tried on a device**: the unit tests play the device's part.

Tests: `rs01readertests`, `rs01importtests` (synthetic files), `rs01clocktests`. With `RS01_ROOT` set to the
folder that holds a real `10170150` recording, `testRealRecordingsIfGiven` reads it too.
