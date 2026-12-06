# Contec CMS50 oximeters over Bluetooth LE

Worked out on 2026-11-01 and 2026-12-01 from Contec's Android app **Health Aide 3.5.8**
(`com.contec.android.spo2device`; its Chinese name, 智能设备助手, is "Smart Device Assistant"),
decompiled with jadx. Not checked against a real device. Class names are the app's
obfuscated ones.

The app is Flutter. The oximeter code is in its Java plugin `contec_ble` (`L0.a`), which
uses Contec's SDK (`I0.a`, `D0.b`, `E0.*`). The key derivation is in a small native library,
`liblib_encryptkeyiv.so`, disassembled below.

## Models

Oximeters advertise a name starting with `SpO2` plus a two-digit code (`I0.a.c()`):

| Name prefix | Model |
|---|---|
| `SpO201` | CMS50E |
| `SpO202` | CMS50F |
| `SpO206` | CMS50I |
| `SpO208` | CMS50D |
| `SpO209`, `SpO210` | CMS50K (own class, `E0.g`) |
| `SpO212` | CMS60D1 |
| `SpO213` | CMS50S+ |

Other names in the app (CMS50D-BT, CMS50EW/FW/IW, CMS50K1, CMS50S, CMS60D) appear only in its
Dart code. All models except the CMS50K use one class, `E0.a` ("CMSBleStandardDevice").
`PULMO…` and `RT10…` are Contec spirometers and other devices, not oximeters.

## GATT

- Service `0000ff12-…`: write to `ff01`, notifications on `ff02` (CCCD `0x2902`).
- This is the same service the EMAY apps use (see `EMAY_EMO80_BLE.md`).
- The app connects 800 ms after the link comes up, then discovers services and enables notifications.
- No pairing or bonding. On newer firmware the app encrypts at the application level (below).

## Frames

The same family as the CMS50F v3.7 serial protocol, but with different command codes:

- The first byte is the command or reply code, with the high bit set. Every other byte is 7-bit.
- Where data needs 8 bits, the high bits are packed into extra bytes: bit *i* of a packing
  byte is the high bit of data byte *i* in the next group of 7.
- The last byte is a checksum: the sum of all earlier bytes, AND `0x7F`.

### Commands (`E0.b`)

| Byte | Builder | Notes |
|---|---|---|
| `81` | `w()` | first command; reply `F1` holds an 8-character device ID |
| `82` | `u()` | reply `F2`: firmware string and protocol version (`f242v`) |
| `83` | `E()` | set time: `YY MM DD hh mm ss ms(2×7 bits)` |
| `84` | `s(a,b)` | |
| `8E` | `l()` = `8E 09`, `y()` = `8E 06` | |
| `8F` | `D()`, `o(…)` | |
| `90` | `x(n)` | used in steps `n` = 0–6 of the download state machine |
| `91`, `92`, `93`, `94`, `95`, `96` | one parameter | |
| `9A` | `i()` = `9A 1A` | |
| `9B` | `A(n)` | `A(127)` is sent on disconnect |
| `9C` | `z(n)` | |
| `9D` | `c`, `d`, `h`, `C` | settings and stored-data requests |
| `9F` | `q()` | |
| `A0`, `A1`, `A2`, `A3`, `A6` | one or two parameters | |
| `F3` | `a()` | key exchange, protocol version above 13 |
| `F4` | `e(…)` | wrapper for an encrypted command |

Replies the handler (`E0.a`) acts on:
- `D0`, `D1`
- `E0`–`E4`, `EA`–`ED`, `EF`
- `F0`: a general result
- `F1`, `F2`, as above
- `83`: the device's key half
- `84`: an encrypted reply

`E2` and `EA` replies add points to a list (`J0.b.o()`, `J0.b.n()`), so they probably carry
stored data. `EB` is parsed differently for protocol versions below 11. **The meaning of
each data reply has not been mapped yet.**

### Reading stored recordings (worked out on 2026-12-01)

From the decompiled `E0.a` (the reply thread `E0.a$a`, operation `f212g == 3`), `E0.b` (command
builders) and `J0.b` (parsers). jadx could not restructure several methods ("Code decompiled
incorrectly"), so loop conditions below are the sensible reading, not a literal copy. **Not
checked against a device.**

Every command ends with a checksum, the sum of the earlier bytes AND `0x7F`. Replies have fixed
lengths by type, given below as the number of bytes after the type byte.

1. `81` → `F1` + 9: the 8-character device ID (used for the keys).
2. `82` → `F2` + 7: firmware `b3.b2.b1`, protocol version `b6`; then a length byte and two
   length-prefixed strings.
3. Protocol version above 13: the key exchange (next section). From here on every command is
   wrapped in `F4` and every reply arrives in `84`.
4. `83 yy mm dd hh mm ss ms_lo ms_hi` sets the clock → `F3` + 2.
5. `8F 04 00` → `FF` + 2.
6. `9F` → `EF` + 7: capabilities. `b3` says which stored data exists (bit 0 point data,
   bit 1 day steps, bit 2 five-minute steps, **bit 6 continuous recordings**); `b5` is the
   same for "piece" data (`A0 n` requests, `D0`–`D3`, `D7` replies).
7. Continuous recordings: `90 06` → `E0` with `b1 & 7 == 6`, + 14: the number of recordings,
   `b2 | b3 << 7`. None: stop.
8. `8E 06` → `FE 06` + 5: `b2` is a set of storage formats the device offers
   (bit 2 → format 4, bit 1 → format 3, bit 0 → format 1; the app prefers them in that order).
9. `9C 01` → `EC` + 20, the next recording's header:
   - `b1 & 0x40`: this is the last recording; `b1 & 0x0F` non-zero: it has a perfusion index.
   - `b2` user, `b3` segment (both go back in the data requests).
   - `b4`–`b9`: start `yy mm dd hh mm ss` (year + 2000).
   - `b10`–`b13`: number of samples, 7 bits each, low first. 0: stop.
   - The sampling interval is not in the header as far as read (the CMS50s store one
     sample per second).
10. The data, one request per channel, `kind` 1 = SpO2, 2 = pulse, 3 = perfusion index (only
    if the header says so). The device then streams `ED` packets without waiting; each has a
    packet index, which must count up from 0, and ends with a checksum over the packet.
    - **Format 1:** `9D 01 kind user segment idx_lo idx_hi` → `ED 01` + 22 (24 bytes in
      all): `b2` kind, `b5 b6` index, `b7 b8` the high bits of `b9`–`b22`, `b9` the first
      value (XOR `0x56` if the protocol version is above 13), then 13 bytes of two 4-bit
      steps each: bit 3 is the sign, bits 0–2 the size, and 7 means "no reading" (255).
      27 samples per packet. SpO2 values are ANDed with `0x7F`.
    - **Format 3:** `9D 03 kind user segment idx(3 × 7 bits)` → `ED 03` + 28 (30 bytes):
      `b2` kind, `b3 b4` index, `b5 b6 b7` high bits, `b8`–`b28` 21 raw samples.
    - **Format 4:** `9D 04 kind user segment idx(3 × 7 bits)` → `ED 04` + 28, laid out as
      format 3, but the 21 bytes are run-coded (`E0.a.U4`): two consecutive bytes `Fx Fy`
      set a base value `xy`; any other byte gives two samples, `base - high nibble` and
      `base - low nibble` (a low nibble of `F` gives only one). The number of samples per
      packet varies, so the channel ends when the header's count is reached.
    - A bad checksum or index: `9D 02 kind user segment 00 00`, wait 500 ms, discard what
      has arrived, and ask again from the index expected.
11. After the last channel: if the header's "last recording" bit was clear, `9C 01` again for
    the next recording. The app can then delete everything with `9D 7F 7F 7F 7F 00 00` →
    `ED 7F` + 5 (`b5 == 0`: done); **OSCAR must not send this.**
12. While connected the app sends `9A 1A` every 4.5 s as a keep-alive during live data.

There is also a challenge (`8E 09` → `FE 09` + 9, answered with `8F 0A` and seven bytes from
the native `libContecFoetalEncrypt-1.0.so`). The app only uses it when its flag `I0.a.f945p`
is set, and nothing in this version sets it, so the download above works without it.

## Encryption (protocol version above 13)

Commands are AES-128-CTR encrypted, then wrapped:

```
F4 len packing… data… 00 01 02 checksum
```

The key and IV come from `getEncryptArray(16 bytes, ID string)`. ID is the 8-character
device ID; ID′ is that ID reversed.

1. **Phone → device:** the phone sends `F3 10` with 16 bytes that are just the current time
   twice (`yy mm dd hh mm ss ms ms`, then the same with the high bit set), 7-bit packed. It
   sends 18 bytes, then the last 4 bytes 300 ms later.
   - Receive key = `getEncryptArray(time16, ID)`.
   - Receive IV = `getEncryptArray(time16, ID′)`, with bytes 13–15 replaced by the counter
     bytes of each `84` frame, reversed.
2. **Device → phone:** the device answers `83` with 16 bytes of its own.
   - Send key = `getEncryptArray(dev16, ID)`.
   - Send IV = `getEncryptArray(dev16, ID′)`, with bytes 13–15 = `02 01 00`. That matches
     the fixed `00 01 02` in every `F4` frame, so every command uses the same IV.

`getEncryptArray`, from `liblib_encryptkeyiv.so` (armeabi-v7a, function at `0x728`, called by
the JNI wrapper at `0x7b0`):

```python
def get_encrypt_array(data16: bytes, s: str) -> bytes:
    t = bytearray(bytes.fromhex("c3edf380" "8095d289"))   # two words from .text
    for i, c in enumerate(s.encode()):
        if i % 2 == 0:
            c = ~(c << 1)
        t[i & 7] ^= c & 0xFF
    out = bytearray(16)
    for i, b in enumerate(data16):
        k = t[(i >> 1) & 7]
        if i % 2 == 0:
            out[i] = ((k // (i + 1)) + b ^ (k ^ (b >> 1))) & 0xFF   # __aeabi_uidiv at 0x1e28
        else:
            out[i] = (k ^ (b + (k >> 1))) & 0xFF
    return bytes(out)
```

The constants and the even-index step were read from the disassembly but haven't been
checked against the app. In the even-index step, `+` binds tighter than `^`, as in the
assembly.

## For OSCAR

- This is not the protocol OSCAR's CMS50F v3.7 code used over USB serial (`A0`–`B0`), but it
  is the same style: 7-bit data, high-bit commands, a sum checksum.
- The EMAY app's own Contec code (`y.java`: `83` set time, `89`, `90 06`, `8E 05`) matches this
  protocol's older, unencrypted form. The EMAY EMO-80 instead uses EMAY's `E2` protocol on the
  same service.

### In OSCAR

Implemented on 2026-12-01 from this write-up only (`SleepLib/viatomble/contec.{h,cpp}`,
`ViatomBle::ContecDownloader`, tests in `tests/contectests.cpp`); **not yet tried on a
device.**

- Names: `SpO2` + two digits (Contec's SDK), and EMAY's `SleepO2`, `SleepO2-2`, `EM90`,
  `EMO-100`, `EM60`, `EMAY BT Oximeter`, `EMAY Oximeter` → `DeviceFamily::Contec`. The
  wizard offers "Over Bluetooth" on the EMAY card and on both Contec cards.
- Writes are acknowledged (write with response), 20 bytes at most, as the app's.
- The download follows the sequence above. The clock is set where the app sets it (step 4)
  if "set the clock" is ticked, and step 4 is left out if it isn't.
- All the headers are read first, then each recording is asked for by its user and
  segment. Contec's app reads each recording straight after its header, but pulseoxdl
  (below) reads them this way from real oximeters.
- Format: 4 if offered, else 3, else 1, as the app. SpO2, then pulse; the perfusion index
  is not asked for (the saved file has no place for it).
- A recording is saved as `CONTEC_<start>_<user>_<segment>.spo2` in the profile's
  `Oximetry_Data/CONTEC_<id>` (or `EMAY_<id>`) folder, in the SpO2 Assistant layout the
  CMS50F v3.7 reader imports, as for the EMO-80. 255, and an SpO2 outside 20–100, is no
  reading.
- OSCAR never sends the delete command (`9D 7F …`).
- Every command and reply is written to the debug log in hex (also decrypted, when
  encrypted), with the step number, so a tester's log shows where it stops.

Where a first test is most likely to go wrong:

1. **Encryption** (protocol version 14 and later): the key derivation is a reading of
   disassembled native code. A mistake shows as the oximeter not answering the first
   encrypted command (the log's step 4 or 5).
2. **The version reply's length** (`F2`): the app reads two strings after the first seven
   bytes. If a device sends fewer bytes, OSCAR waits one timeout, then goes on with what
   arrived.
3. **Format 1 after "no reading":** the app counts the next step from 255. If the
   oximeter counts from the last real value instead, values after a gap are wrong until
   the next packet (27 samples).
4. **Format 4's sample count:** the header's count is taken to be the number of samples
   after decoding.
5. **The sampling interval** is taken as one second.

## The USB cable of Version 2 models (added 2026-12-01)

Contec's newer oximeters ("Version 2": hardware 2.0.0, e.g. CMS50E, CMS50F / Pulox PO-400,
Beurer PO 80, and a tester's CMS50D-B) have a plain USB cable: the oximeter is a HID device,
`28e9:028a`, with 64-byte reports both ways and no report numbers. The reports carry **this
same protocol**: commands and replies as they are, zeros after the last one, and a data
packet may run on into the next report.

Source: pulseoxdl (https://codeberg.org/klimd/pulseoxdl, GPL-3.0-or-later, Donatas
Klimašauskas), written from watching Contec's PC software (Smart Device Assistant 3.1.0.1)
talk to a CMS50E, and tested by its author on three models. What it adds to the app's
picture:

- The PC software's steps: (old-protocol stop `7D 81 A7 ...` → `F0 70`), `82`, `80 00` →
  `F0 70`, `83`, `8E 03` (user name), `81`, then `9F`, `9C 01` per recording, `9D 04 ...`.
  None of `8F 04`, `90 06`, `8E 06`. `F0 70` is the answer to a command the oximeter doesn't
  know.
- `81` → `F1`: here the eight characters are the model (`"50E     "`), not a serial number.
- `82` → `F2 00 00 02 02 00 0B 01`: 8 bytes, the last a checksum; no strings follow
  (protocol version 11: no encryption).
- `9F` → `EF`: `b2` non-zero if anything is stored; `b3` non-zero (`0x40`) for "Auto"
  recordings, zero for the "Manual" one.
- "Auto" recordings: the run-coded format 4, exactly as above. The header's count is the
  number of samples after decoding. `7F` (flagged) bytes at the end are padding.
- **"Manual" record mode** (the oximeter's Record menu): one recording.
  `A0 00` → `D0 00 yy mm dd hh mm ss 00 00 n0 n1 n2 cks` (start, and the count in 7-bit bytes).
  `A3 00 idx_lo idx_hi` → SpO2 in `D3` packets, `A2 00 idx_lo idx_hi` → pulse in `D2` packets,
  each 20 bytes: `b1 b2` index, `b3 b4` 14 flags, `b5`–`b18` data, checksum. The first data
  byte is a reading as it is (its flag: +128; flagged `7F`: no reading); each later byte is
  two steps from the reading before: the high nibble (3 bits) down if the byte's flag is
  set, else up; the low nibble with its sign in bit 3; a low nibble of `F` is no reading;
  a flagged `7F` is two "no reading". 27 readings a packet. No reading is stored as 127
  (SpO2) and 255 (pulse); the oximeter keeps recording with the finger out.
  `A1 00`, `A1 01` delete it: **OSCAR never sends them.**

In OSCAR: `Usb::Cable::ContecHid` in `viatomble_usb.*` (hidraw on Linux, with a line in
`60-oscar-viatom-usb.rules`; HID on Windows and macOS), `ContecDownloader::setCableSequence()`
(`81`, `82`, `83` if the clock is to be set, `9F`, then `9C 01` or `A0 00`), and "Through the
USB cable" on the wizard's "Contec CMS50 Series, Current Models" card, which shows "Cable
found" when the cable is plugged in.

Checked against real data: `ContecTests::testCapturedRecordings` plays pulseoxdl's captured
reports (an Auto recording of 10,425 samples and a Manual one of 2,050) through
`ContecDownloader` and compares every sample with what Contec's software saved; set
`OSCAR_CONTEC_CAPTURE` to that project's `data/test` folder to run it. A few of those
packets are in `testRealPackets`. Not yet tried on an oximeter from OSCAR itself.
