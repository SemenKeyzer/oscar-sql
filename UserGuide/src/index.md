---
title: Welcome to OSCAR 2
index: OSCAR!what it is; OSCAR 2!what's new; Medical disclaimer
---

# Welcome to OSCAR 2

<p class="lead">OSCAR, the Open Source CPAP Analysis Reporter, is free software for Windows, macOS and Linux. It reads the data your CPAP, bilevel or ASV machine records, together with data from pulse oximeters and some sleep trackers, and shows it as graphs and statistics you can study night by night.</p>

This guide explains how to install OSCAR 2, bring your data into it, and use each view, menu and setting. Every option is described where it appears.

## What OSCAR does {.noindex}

[[idx:OSCAR!what it is]]
- **Reads your therapy data** from the SD card (or USB stick) of a supported machine: usage, pressure, leaks, events such as apneas and hypopneas, and for most machines the full breath-by-breath flow waveform.
- **Adds oximetry** from a pulse oximeter, so you can see oxygen saturation (SpO2) and pulse next to your breathing.
- **Shows each night in detail** on the [Daily view](daily.md), trends over weeks or months on the [Overview](overview.md), summary tables on the [Statistics](statistics.md) page, and patterns across many nights on the [Insights](insights.md) page.
- **Keeps a journal**: notes, how you felt, your weight, and bookmarks to interesting moments.
- **Exports, backs up and shares** your data, so you can keep it safe or ask someone experienced to look at it.

!!! warning "Medical disclaimer"
    [[idx:Medical disclaimer]]
    OSCAR is not a medical device and is not intended to diagnose or treat any condition. Its figures may differ from those your machine or your clinician's software reports. Talk to your doctor or sleep clinic before changing your therapy.

## What's new in OSCAR 2

[[idx:OSCAR 2!what's new]]
OSCAR 2 replaces OSCAR 1.x. It looks and works much like OSCAR 1.7, but stores everything in a single database, which makes these new features possible:

| Feature | Where to find it | Read more |
|---|---|---|
| SQLite database instead of many separate files | `OSCAR20_Data` folder | [Your data and the database](database.md) |
| CSV Export Wizard: export any number OSCAR shows | *File → Export Data → CSV Export Wizard* | [Exporting data](export-backup-share.md#csv-export-wizard) |
| Back up and restore a whole profile, or a date range, as one `.oscar` file | *File → Profiles* | [Backing up and restoring](export-backup-share.md#backing-up-a-profile) |
| Share part of a profile through a file, Dropbox, Google Drive or OneDrive | *File → Profiles → Share Profile* | [Sharing a profile](export-backup-share.md#sharing-a-profile) |
| Direct SQL access to all data, including waveforms | Any SQLite tool | [Direct database access](database.md#reading-the-database-yourself) |
| Apple Watch data from Apple Health | *Data → Import Apple Health Data* | [Apple Health](other-devices.md#apple-health-apple-watch) |
| A new Oximetry Wizard with USB, Bluetooth and file imports | *Data → Oximetry Wizard* | [Oximeters](oximetry.md) |
| Device time corrections and clock-drift analysis | *Data → Time Corrections*, *Drift Analysis* | [Data tools](data-tools.md) |
| Modern design for the Welcome, Daily and Overview pages, with the Classic pages still available | Button at the right end of the tabs, or *Preferences → Appearance* | [Modern and Classic design](appearance.md#modern-and-classic-design) |
| Insights page (experimental): patterns across many nights, such as how AHI changed with each settings change | **Insights** tab, or *View → View Insights* | [Insights](insights.md) |
| 90-day report: the last 30, 60 and 90 days side by side | **Report Mode** on the Statistics page | [Statistics](statistics.md#report-modes) |
| Separate graph heights for the Daily and Overview pages | *Preferences → Appearance* | [Graph settings](preferences.md#graph-settings) |
| Light and dark mode | Moon/sun button at the right end of the tabs, or *Preferences → Appearance* | [Light and dark mode](appearance.md#light-and-dark-mode) |
| Imports from the command line, without opening OSCAR's window, for scripts and scheduled tasks | `--import` option | [Unattended imports](command-line.md) |
| More machines: Yuwell, BMC/React Health G3 and G3X, Sefam, Apex, Löwenstein prisma VENT and more | — | [Supported CPAP devices](supported-cpap.md) |

OSCAR 2 keeps its data in its own folder, `OSCAR20_Data`, separate from the `OSCAR_Data` folder OSCAR 1.x uses. Both versions can be installed side by side. Keep OSCAR 1.x until you are happy with OSCAR 2.

## How to use this guide {.noindex}

- **New to OSCAR?** Read the pages under *Getting started* in order: [Installing OSCAR 2](installing.md), [Profiles](profiles.md) and [Importing CPAP data](importing-cpap.md).
- **Looking for an option or a menu item?** Use the **Search** box at the top of every page, or the A–Z [Index](genindex.html).
- **Wondering what a term means?** See the [Glossary](glossary.md).
- Menu paths are written like *File → Profiles → Backup Profile*. On macOS, *Preferences* and *About OSCAR* are under the **OSCAR** application menu rather than *File* and *Help*.

## Reading this guide in your language

[[idx:Languages!reading the guide in]] [[idx:Translating this guide]]
This guide is written in English, but your web browser can translate it into many other languages as you read. The **🌐 Other languages** link at the top of every page brings you back here.

| Browser | How to translate a page |
|---|---|
| Chrome | Right-click the page and choose **Translate to** your language, or click the translate icon in the address bar. |
| Edge | Right-click the page and choose **Translate to** your language, or click the translate icon in the address bar. |
| Firefox | Click the translate icon in the address bar, or open the **☰** menu and choose **Translate page**. Firefox translates on your own computer. |
| Safari on a Mac | Click the translate button in the address bar, or choose **View → Translation**. Safari offers fewer languages than the others. |
| Chrome on Android | Open the **⋮** menu and choose **Translate**. |
| Safari on iPhone or iPad | Tap the page menu button in the address bar and choose **Translate to** your language. |

Once you choose a language, most browsers keep translating as you move from page to page.

Good to know:

- Commands, file names, keys and settings shown like `OSCAR20_Data` or <kbd>Ctrl</kbd> are left in English, because that is how you type or see them.
- If you use OSCAR itself in another language, its menus and buttons use OSCAR's own translation, which may not match the words the browser chooses. *Help → Change Language* switches OSCAR's language.
- Some browsers translate only pages from the website, not a copy of the guide opened from your computer.
- A machine translation can get words wrong. If something is unclear, or before you change your therapy, check the English text.

## Getting help

- *Help → Online Users Guide* and *Help → Frequently Asked Questions* open the OSCAR pages on the Apnea Board wiki.
- The [Apnea Board](https://www.apneaboard.com) forum has a friendly community that helps people read their OSCAR data.
- To report a problem, see [Troubleshooting](troubleshooting.md#reporting-a-problem).
