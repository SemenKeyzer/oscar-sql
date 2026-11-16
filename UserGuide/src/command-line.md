---
title: Unattended Imports from the Command Line
index: Command line; Headless mode; Batch import; Unattended import; --import; --batch; --profile; --datadir; --upgrade-database; Exit codes; Offscreen platform; Scheduled import; Loader names
---

# Unattended Imports from the Command Line

OSCAR can import data without showing its window: you start it from a terminal, a script or a scheduled task, tell it what to import, and it imports and closes again. This is sometimes called *headless* or *batch* mode. Use it, for example, to import an oximeter's files every morning, or to bring in a copy of your SD card that another program saves to a folder.

Everything OSCAR imports this way is the same as an import done in its window: it goes into your profile and appears the next time you open OSCAR.

## Starting OSCAR from the command line

[[idx:Command line!program location]]
Where the OSCAR program is depends on your system:

| System | Program |
|---|---|
| Windows | `"C:\Program Files\OSCAR20\OSCAR.exe"` (the quotes are needed because of the space) |
| Linux | `OSCAR20` (installed in `/usr/bin`) |
| macOS | `/Applications/OSCAR20.app/Contents/MacOS/OSCAR20` |

Why the names differ: on Windows each version of OSCAR is installed in its own folder in Program Files (`OSCAR20` for OSCAR 2), so the program itself can keep the name `OSCAR.exe`. Linux and macOS keep programs in one shared place (`/usr/bin`, the Applications folder), so OSCAR 2 is named `OSCAR20` there, which lets it sit beside OSCAR 1.x. Test versions add `-test` to these names, for example `OSCAR20-test`.

Add the options described below after the program name. `OSCAR20 --help` (or `OSCAR.exe --help`) lists them all.

## Importing: --import

[[idx:--import]] [[idx:Batch import]]
```
OSCAR20 --import <loader> <path>
```

`<loader>` says what kind of data it is, and `<path>` is the file or folder to import from. For CPAP data, give the top (root) folder of the card or of your copy of it, as you would in OSCAR's window.

- `--import` can be repeated to import several things in one run. OSCAR imports them in the order given and stops at the first one that fails.
- Using `--import` switches on batch mode by itself: OSCAR does not show its window, and closes when the imports are done.
- A path with spaces must be in quotes.

Example: import a ResMed card in the card reader on Linux, then a Viatom/Wellue oximeter's files from a folder:

```
OSCAR20 --import ResMed /media/sg/RESMED --import Viatom ~/Oximetry/O2Ring
```

### Loader names

[[idx:Loader names]]
Loader names can be typed in capitals or not. Where a loader also accepts other names, they are shown in brackets.

| Kind of data | Loader names |
|---|---|
| CPAP | `CPAP` (OSCAR works out the machine itself), `PRS1` [`Philips`, `Respironics`], `ResMed`, `FPIcon` [`Icon`, `F&P-Icon`], `SleepStyle` [`F&P-SleepStyle`], `Intellipap` [`DeVilbiss`], `Prisma`, `Weinmann`, `BMC`, `BMCG3X` [`BMC-G3X`, `BMC_G3X`], `Resvent`, `vREM`, `Apex`, `Sefam`, `Yuwell` |
| Oximetry | `Viatom`, `CMS50`, `CMS50F37`, `MD300W1` |
| Sleep and other data | `ZEO`, `Dreem`, `Somnopose`, `AppleHealth` [`Apple-Health`] |

If you are not sure which CPAP loader to use, use `CPAP`.

!!! warning "Not every loader is ready for unattended use yet"
    These loaders can still stop to show a message when they meet bad or unexpected data, which waits for someone to click it: **BMC**, **BMCG3X**, **CMS50**, **CMS50F37**, **FPIcon**, **MD300W1**, **ResMed**, **SleepStyle** and **Yuwell**. Use them from the command line only when someone is at the computer, or test them first with your own data.

## Choosing the profile: --profile

[[idx:--profile]]
```
OSCAR20 --profile <name> --import CPAP /media/sg/SDCARD
```

`--profile` names the profile to import into. Without it:

- if there is only one profile, OSCAR uses it;
- if there are several, OSCAR uses the one it opens on start-up when *Automatically load last used profile on start-up* is ticked in [Preferences → Import](preferences.md#memory-and-startup-options);
- otherwise it stops with a message listing the profiles, so you can choose one with `--profile`.

A profile name with spaces must be in quotes.

## When OSCAR is already open

[[idx:Command line!OSCAR already running]]
If OSCAR is already open on the same data folder, the command-line import is handed to it: the open OSCAR imports the data, updates what it shows, and reports back to the command line. It can only do so when it is free. If a dialog or menu is open, or no profile is open, it answers that it cannot import now (exit code 75, below); try again later.

If another unattended import is already using the data folder, OSCAR waits up to 60 seconds for it to finish.

## Other options

[[idx:--batch]] [[idx:--datadir]] [[idx:--upgrade-database]]
| Option | What it does |
|---|---|
| `--batch`, `-b`, `--import-and-exit` | Run without showing the window and close afterwards. Not needed with `--import`, which switches it on. |
| `--datadir <folder>` | Use another OSCAR data folder. A path that does not start at a drive or at `/` is taken as a folder inside your Documents folder. |
| `--upgrade-database` | If this version of OSCAR needs to upgrade the database, back it up and upgrade it without asking. Works only in batch mode. Without it, an unattended import stops with exit code 1 when an upgrade is needed, and you can open OSCAR normally to do the upgrade. |
| `--legacy` | Use the software graphics engine (see [Preferences → General](preferences.md#graphics-engine-requires-restart)). |
| `--OpenGL` | Use the OpenGL graphics engine. |
| `--language`, `--l` | Ask for the language again at start-up. |
| `-p` | Wait one second before starting. |
| `--help` | List the options and close. |

## Results and exit codes

[[idx:Exit codes]]
OSCAR writes what it is doing to the terminal (on Linux and macOS) and to its log in the `Logs` folder of your data folder, and finishes with an exit code that a script can test:

| Exit code | Meaning |
|---|---|
| 0 | Everything was imported. |
| 1 | An import failed, or OSCAR could not start the import: the profile does not exist, several profiles exist and none was named, the database needs upgrading, or the data folder is in use by another computer. |
| 2 or 3 | The command line itself was wrong: a missing value after an option, or an option OSCAR does not know. OSCAR shows the option list. |
| 75 | OSCAR is already open and cannot import now (see [When OSCAR is already open](#when-oscar-is-already-open)). Nothing was imported; try again later. |

For CPAP data, a card that holds nothing new, because it is all in OSCAR already, still counts as a success. For the other loaders, every file must be read: if any file cannot be read, the run counts as failed, although files read before it are kept.

## Computers without a screen

[[idx:Offscreen platform]] [[idx:Headless mode]]
Even without its window, OSCAR needs a display system to start. On a Linux computer with no desktop, such as a server, add `-platform offscreen`, or set the environment variable `QT_QPA_PLATFORM=offscreen`:

```
OSCAR20 -platform offscreen --import Viatom /srv/oximetry
```

## Running an import on a schedule

[[idx:Scheduled import]] [[idx:Unattended import]]

### Linux and macOS

Add a line to your crontab (`crontab -e`). This one imports oximeter files at 9 every morning and keeps a record of the result:

```
0 9 * * * OSCAR20 --profile Night --import Viatom /home/sg/Oximetry >> /home/sg/oscar-import.log 2>&1
```

### Windows

Use **Task Scheduler**: create a basic task, choose **Start a program**, enter `C:\Program Files\OSCAR20\OSCAR.exe` as the program, and put the options in **Add arguments**, for example:

```
--profile Night --import Viatom "D:\Oximetry"
```

To test the same command in a Command Prompt, start it with `start /wait` so the prompt waits for OSCAR to finish, then show the exit code:

```
start /wait "" "C:\Program Files\OSCAR20\OSCAR.exe" --import Viatom "D:\Oximetry"
echo %ERRORLEVEL%
```

On Windows, OSCAR's messages do not appear in the Command Prompt; read them in its log in the `Logs` folder of your data folder.

## Good to know

- An unattended import does not change the folder OSCAR suggests the next time you import a card from its window.
- If the card comes from a different CPAP machine than the one last imported into the profile, OSCAR says so in its messages, as it would in its window.
- The data folder can only be used by one OSCAR at a time. If it is in use on another computer (for example a shared network folder), the import stops with exit code 1.
