---
title: Oximeters and the Oximetry Wizard
index: Supported devices!oximeters; Oximetry Wizard; Oximeters; Viatom; Wellue; O2Ring; Checkme O2; SleepU; EMAY EMO-80; EMAY SleepO2; EMAY EMO-90; Contec CMS50; Contec CMS50F Version 2; Contec RS01; Sleep apnea screen meter; Nasal Flow; Pulox; ChoiceMMed MD300W1; CSV oximetry; Bluetooth!oximeters; USB cable!oximeters; F7; Oximetry_Data folder; SpO2
---

# Oximeters and the Oximetry Wizard

A pulse oximeter measures your blood oxygen saturation (**SpO2**) and pulse rate through a sensor on your finger or wrist. During long apneas and other breathing problems, SpO2 can drop noticeably. Recording it overnight and viewing it next to your CPAP data shows whether your therapy is keeping your oxygen up.

## Supported oximeters

[[idx:Supported devices!oximeters]] [[idx:Oximeters]]

| | Family | Models | How OSCAR gets the data |
|---|---|---|---|
| ![Viatom/Wellue O2Ring](icons/wellue.png){.device} | **Viatom / Wellue** [[idx:Viatom]] [[idx:Wellue]] [[idx:O2Ring]] [[idx:Checkme O2]] [[idx:SleepU]] | O2Ring, O2Ring S, SleepU, Checkme O2 (including Checkme O2 Max), Wearable O2 (O2M), KidsO2, BabyO2, and other Viatom/Lepu sleep oximeters | USB cable, Bluetooth, or data files |
| ![EMAY EMO-80](icons/emay.png){.device} | **EMAY** [[idx:EMAY EMO-80]] | EMO-80, SleepO2, EMO-90, EMO-100 | Bluetooth (new and not yet tested with a real device — please report how it goes) |
| ![Contec CMS50F](icons/cms50f.png){.device} | **Contec CMS50 Series**<br>Current Models [[idx:Contec CMS50]] [[idx:Pulox]] | CMS50F (including Version 2), CMS50H, CMS50I, CMS50D+ v4.6, Pulox PO-400/500 | USB cable (Version 2 models; new, please report how it goes), serial cable (earlier models), Bluetooth (models with Bluetooth LE; new and not yet tested with a real device), or data files |
| ![Contec CMS50D+](icons/oximeter.png){.device} | **Contec CMS50 Series**<br>Older/Obsolete Models | CMS50D+, CMS50E, CMS50F (earlier models), Pulox PO-200/300 | Serial (USB) cable, Bluetooth (models with Bluetooth LE; new and not yet tested with a real device), or data files |
| ![Contec RS01](icons/rs01.png){.device} | **Contec RS01** [[idx:Contec RS01]] [[idx:Sleep apnea screen meter]] | RS01 sleep apnea screen meter, which records SpO2, pulse and nasal airflow | Its recordings, read from the RS01 itself over its USB cable (it appears as a disk), or from a copied folder |
| ![ChoiceMMed MD300W1](icons/cm300.png){.device} | **ChoiceMMed** [[idx:ChoiceMMed MD300W1]] | MD300W1 | MedView `.dat` files saved by ChoiceMMed's software |
| | **Any oximeter** [[idx:CSV oximetry]] | Anything that can save a CSV file with time, SpO2 and pulse | CSV files ([format below](#csv-file-format)) |

## Bluetooth and USB cable on your computer

[[idx:Bluetooth!permission]] [[idx:USB cable!permission]]
The wizard tells you if Bluetooth or the USB cable is not available. What each system needs:

Windows
:   The standard Windows version of OSCAR can use both Bluetooth and the USB cable. If you were given a version labelled *without Bluetooth*, it can still use the USB cable.

macOS
:   The first time OSCAR uses Bluetooth, macOS asks whether OSCAR may use it. Click **Allow**. If you clicked *Don't Allow*, turn it on again in *System Settings → Privacy & Security → Bluetooth*.

Linux
:   Bluetooth needs BlueZ (installed on almost every desktop distribution) and Bluetooth switched on.
    The `.deb` package installs the permission rule that lets OSCAR read Viatom/Wellue cables and the cable of Contec's Version 2 models.
<!-- AppImage: held back until the AppImage is released. Append to the sentence above:
    With the AppImage, the wizard offers an **Allow OSCAR to use the cable...** button the first time; it asks for your password once and installs the same rule.
-->

## The Oximetry Wizard

[[idx:Oximetry Wizard]] [[idx:F7]]
Open it with **Oximetry wizard** on the Welcome page, *Data → Oximetry Wizard*, or <kbd>F7</kbd>. The wizard has four steps, shown across its top: **Oximeter**, **Method**, **Import** and **Match to CPAP**. The *About oximetry in OSCAR* link at the bottom explains what oximetry can and cannot tell you.

### Step 1: Oximeter {.noindex}

Click the card that matches your oximeter. OSCAR remembers your choice for next time.

If you are not sure which card is yours, plug in the oximeter's cable: a Viatom/Wellue cable and the cable of a Contec Version 2 model are marked **Cable found** when OSCAR detects them, and a Contec RS01 is marked **Device found**.

### Step 2: Method {.noindex}

Choose how to get the data. Only the methods your oximeter supports are shown, each with a note saying whether it is ready. The Contec RS01 has only one method, so the wizard skips this step for it (see [Contec RS01](#contec-rs01)).

USB cable
:   [[idx:USB cable!oximeters]] Downloads straight from the oximeter over the cable that came with it. For Viatom/Wellue, close O2 Insight Pro first. For Contec's Version 2 models (on the **Contec CMS50 Series, Current Models** card), switch the oximeter on and close Contec's software first; the card shows *Cable found* when OSCAR sees the cable. OSCAR never deletes recordings from a Contec oximeter.
    - *Cable found on USB* — ready to go.
    - *No cable found yet* — plug it in; the next page waits for it.
    - *Cable found, but OSCAR needs your permission to use it* (Linux) — the next page has an **Allow OSCAR to use the cable...** button, which asks for your password once.
    - *This version of OSCAR can't read the oximeter's USB cable* — use another method or another OSCAR package.

Over Bluetooth
:   [[idx:Bluetooth!oximeters]] Downloads wirelessly. For Viatom/Wellue, put the oximeter in standby and close the ViHealth app on your phone (only one program can connect at a time). The oximeter switches itself off after about two minutes without a connection. For EMAY, switch the oximeter on and close EMAY's app. For Contec models with Bluetooth, switch the oximeter on, turn on its wireless setting if it has one, and close Contec's app on your phone. OSCAR never deletes recordings from an EMAY or Contec oximeter.

    Bluetooth for EMAY and Contec oximeters is new and has not yet been tested with a real device. If it fails, please report it and include OSCAR's diagnostic logs (*Help → Troubleshooting → Create zip of OSCAR diagnostic logs*).

Through its serial cable
:   For Contec CMS50 models. Plug in the oximeter's USB cable. On the **Contec CMS50 Series, Current Models** card, close Contec's software first, and you can also have OSCAR set the oximeter's clock; on the **Contec CMS50 Series, Older/Obsolete Models** card, choose *upload* in the oximeter's menu when OSCAR asks. Contec's Version 2 models have a plain USB cable, not a USB-to-serial one: use **Through the USB cable** for those.

From data files
:   Imports files you already have:
    - Viatom/Wellue: files copied from the oximeter, or exported from the ViHealth app.
    - EMAY: recordings OSCAR downloaded earlier (`.spo2`).
    - Contec: files saved by SpO2Review or a similar program (`.spo`, `.spor`, `.spo2`), or recordings OSCAR downloaded earlier over Bluetooth (`.spo2`).
    - ChoiceMMed: MedView `.dat` files.
    - CSV: any CSV file in the format below.

### Step 3: Import {.noindex}

OSCAR connects and lists the recordings on the oximeter, or reads the files you chose. If there are several recordings, choose the ones to import. A progress bar shows the download.

[[idx:Oximetry_Data folder]]
Recordings downloaded over a cable or Bluetooth are also saved in your profile's **Oximetry_Data** folder, so you can import them again later without the oximeter.

For Viatom/Wellue oximeters, OSCAR can set the oximeter's clock when it connects. A correct clock keeps your oximetry lined up with your CPAP data.

### Step 4: Match to CPAP {.noindex}

OSCAR needs to know when the recording started, so it can put the oximetry on the right night next to your CPAP data. Choose one of:

- **I want to use the time reported by my oximeter's built in clock.** Best when the oximeter's clock is correct.
- **I started this oximeter recording at (or near) the same time as a session on my CPAP device.** OSCAR suggests the CPAP session that fits best and says why; choose another from the list if it is wrong. Syncing to a CPAP session is the most accurate choice when the oximeter's clock is unreliable.
Whichever you choose, you can adjust the starting time by hand if it needs it.

!!! note "Contec CMS50D+ has no clock"
    The CMS50D+ does not record when a recording started. If there is no CPAP session to match it to, enter the starting time yourself.

## Contec RS01

[[idx:Contec RS01]]
The RS01 is a wrist-worn sleep apnea screen meter. As well as SpO2 and pulse, it records the pleth wave and your nasal airflow through a cannula. It keeps its recordings on a memory card, and when you plug it in, your computer sees that card as a disk named **SLEEP METER**. OSCAR reads the recordings from that disk as files.

1. Switch the RS01 on, then plug in its USB cable.
2. Open the Oximetry Wizard and click the **Contec RS01** card. It is marked **Device found** once the disk has appeared.
3. Click **Next**. OSCAR lists the recordings on the RS01, each with its starting time and length. New recordings are ticked; those already in OSCAR are marked *already in OSCAR*.
4. Tick the recordings you want and click **Import**.

If you plug the RS01 in after opening the page, OSCAR lists its recordings as soon as the disk appears. To import a copy of the recordings instead, for example a folder copied from the card, click **Choose folder…** and pick either one recording's folder or the folder that holds them.

Each recording carries its own starting time, so there is no **Match to CPAP** step. That time comes from the RS01's own clock. To set the clock to your computer's time, click **Set the RS01's clock** while the RS01 is plugged in; OSCAR says when the RS01 has confirmed the new time. Recordings already made keep the time they were made at. On Linux, OSCAR may first ask for permission to use the RS01's USB connection: click **Allow OSCAR to use the RS01** and enter your password once.

!!! note "New"
    Setting the RS01's clock is new and has not yet been tested with a real device. If it fails, please report it and include OSCAR's diagnostic logs.

OSCAR copies each recording into your profile's **Backup/RS01** folder before reading it, and never writes to the RS01.

[[idx:Nasal Flow]]
On the [Daily view](daily.md), an RS01 night shows **Pulse Rate**, **SpO2**, **Plethy** and **Nasal Flow** graphs. Nasal Flow is the pressure in the cannula, in pascals (Pa), exactly as the RS01 recorded it. It is not the same measurement as a CPAP device's Flow Rate, and its resting level may sit a little above or below zero.

!!! note "Nasal Flow and CPAP"
    The nasal cannula cannot be worn under a CPAP mask, so the RS01 records nasal airflow only on nights without CPAP. On a night with CPAP, wear the RS01 without the cannula: it then serves as an oximeter, and its Nasal Flow graph holds no breathing. You can hide that graph with the **Graphs** list at the top of the Daily view.

!!! note "macOS"
    If the RS01's disk is mounted with write access, macOS may write its own files to it, and the RS01 can then damage its recordings. OSCAR warns you when this is the case and shows the Terminal commands that mount the disk read-only.

## CSV file format

[[idx:CSV oximetry!file format]]
Choose the **CSV** card to import from any oximeter that can save its readings as text. OSCAR expects one reading per row: date and time, SpO2 (%), and pulse (bpm).

```
Time,SpO2,Pulse
2026-11-02 02:24:16,96,59
2026-11-02 02:24:20,,
2026-11-02 02:24:24,95,61
```

- Date and time as `yyyy-MM-dd HH:mm:ss`. Seconds are optional, a `T` between date and time is fine, and an offset such as `+01:00` may be added; otherwise the time is local.
- Any sampling rate works, because each row has its own time.
- The header row is optional. With a header, the columns can be in any order, and date and time can be two columns (`Date`, `Time`).
- Fields can be separated by commas, semicolons or tabs.
- An empty field or `0` means no reading at that moment.
- A pause of more than 5 minutes starts a new recording, so one file can hold several nights.
- Files saved with *Export as CSV* in Wellue's O2 Insight Pro import as they are.

You can give the device a name in the wizard; otherwise it appears as *Oximeter (CSV)*.


## Seeing and cleaning up oximetry {.noindex}

- Oximetry appears on the [Daily view](daily.md) as SpO2 and Pulse graphs, with events for drops and rapid changes, and on the Overview and Statistics pages.
- The thresholds and the baseline OSCAR uses to flag drops are on the [Oximetry tab of Preferences](preferences.md#oximetry-tab).
- *Data → Automatic Oximetry Cleanup* removes very short scraps of oximetry data (see [Data tools](data-tools.md#automatic-oximetry-cleanup)).
- To remove oximetry for a day, use *Data → Advanced → Purge Current Selected Day → Oximetry* (see [Purging data](data-tools.md#purging-data)).
