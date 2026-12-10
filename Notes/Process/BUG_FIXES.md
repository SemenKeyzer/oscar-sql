# OSCAR Bug Fix Log

Notable bugs found and fixed during development/investigation.

---

## 2026-12-08 - Startup hung after a database error; next launch blamed the graphics engine (#496)

**Files:** `oscar/database/database_manager.cpp/.h` (`initialize()`, new `closeLocked()`),
`oscar/SleepLib/common.cpp/.h` (`armGraphicsCrashSentinel()`), `oscar/main.cpp`.

**Symptom:** 2.1.1 started on a schema-20 database showed "Database Version Too New" and, after
the box was closed, stayed in the background with no window, the database open and the log cut
off after the error text. After it was ended, the next launch said "OSCAR crashed due to an
incompatibility with your graphics hardware" and switched to the Software engine. The log said
only "Software Engine forced by previous crash".

**Root cause:**
1. `DatabaseManager::initialize()` holds `m_mutex` and, on three failure paths (connection
   settings, schema creation, schema newer than the build), called `close()`, which locks the
   same non-recursive mutex. The main thread deadlocked on itself (seen with gdb on the hung
   process: main thread in `QBasicMutex::lockInternal()`).
2. In 2.1.x the graphics crash sentinel stays armed through the database steps, so the hung
   run, once ended, was taken for a graphics crash. Master arms it only around the OpenGL
   steps since 1b0d1113, so there the second half no longer happens.
3. The sentinel was a bare flag, so the log could not say which run left it or at what step.

**Fix:** The failure paths call `closeLocked()`, the body of `close()` without the lock. The
sentinel now also records, in `OpenGLCompatibilityCheckRun`, the arming run's version, process
id, step, time and data folder; a launch that finds it logs that as a warning after the build
info. The flag itself is unchanged, so older builds read it as before.

**Non-obvious:**
- Release builds keep their settings under `OSCAR_Team\OSCAR 2.0`, dev builds under
  `OSCAR-<branch> 2.0`, so a dev build never trips a release build's sentinel or the reverse.
- The message box still says "crashed due to an incompatibility with your graphics hardware";
  only the log was changed.
- Checked (MSVC, Qt 6.12): a database with schema 999 and a planted sentinel record. The
  log names the recorded run, both boxes appear, and after OK the database is closed, "Main:
  Database initialization failed" is logged and the process exits with code 0. Not checked: the
  record written by a run that really dies during a graphics step.

---

## 2026-12-08 - Build failed on Qt 6.2.4 (Ubuntu 22.04) in the Combined PDF Report dialog

**Files:** `oscar/pdfreportdialog.cpp` (`PdfReportDialog::create()`).

**Symptom:** `no matching function for call to findChildren<QWidget*>(Qt::FindChildOption)` when
compiling with Qt 6.2.4. Other Linux builds (newer Qt) were fine.

**Root cause:** `QObject::findChildren<T>(Qt::FindChildOptions)`, the overload without a name,
was added in Qt 6.3. Qt 6.2 only has the overloads that take a name or a regular expression
first. The call came in with the Combined PDF Report (17ba4470), not with the commit the build
was run on.

**Fix:** The name is passed explicitly: `findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly)`.
Same result on every Qt 6 version; no version guard needed.

**Non-obvious:**
- The oldest Qt that OSCAR is built with is 6.2.4, not 6.4. Check the "since" version of a Qt
  API against 6.2.
- The code added since v2.2.0-beta-1 was searched for a list of known Qt 6.3+ APIs; this call was
  the only hit. A search by name cannot be complete; only a Qt 6.2 build proves it.
- Checked: compiles with Qt 6.12 (MSVC). Not checked: a Qt 6.2.4 build (none on the development
  machine).

---

## 2026-12-08 - A profile without its folder could not be opened; "Something went wrong" stuck on the Profiles page (GitLab #495)

**Files:** `oscar/SleepLib/profiles.cpp` (`Profiles::Load()`, `folderOf()`, `Scan()`), `.h`;
`oscar/profileselector.cpp` (`ensureProfileLoaded()`, `on_selectionChanged()`,
`getProfileDiskInfo()`, `updateDiskSpaceInfo()`), `.h`; `oscar/mainwindow.cpp` (`OpenProfile()`);
`oscar/main.cpp`; `oscar/tests/profileloadtests.*`, `profileselectortests.*`.

**Symptom:** With only `oscar.db` copied to a data folder (or a profile's folder deleted), the
profile was listed but Open and Edit were disabled and a double-click did nothing. Selecting it
put "Something went wrong" where the "Show disk usage information" link is, and the text then
stayed for every profile until OSCAR was restarted.

**Root cause:** `Profiles::Scan()` does not load a profile whose folder is missing, and nothing
offered a way forward although the folder only holds card backups. The selection handler wrote
its message into the label that holds the disk usage link and only rewrote that label for a
loaded profile when disk usage was switched on, so the link never came back. It also left the
previous profile's name and details in the panel.

**Fix:** Open and Edit work for every listed profile. If the folder is still missing when one is
clicked, OSCAR explains what the folder is for and offers to create an empty one; Cancel leaves
everything as it was so the old folder can be copied in. A folder copied in while OSCAR runs is
found at the next click, with no question and no restart. The panel is filled for every row
(details from the database when the profile is not loaded); disk usage always gives the database
size and shows the backups as "missing". The loading rules are in one function,
`Profiles::Load()`, which `Scan()` calls for every row.

Disk usage is no longer a table. The panel is only as wide as the buttons above it and the
label did not wrap, so the right-hand column was cut off ("missi", "G." for "GB", "0.00 B" for
"0.00 Bytes"). It is now one line per figure in a label that wraps, with the size kept together
with its unit; whole bytes have no decimals ("0 Bytes").

**Non-obvious:**
- At start-up nothing is asked: a last-used profile without a folder leaves OSCAR on the Profiles
  page. Batch mode never asks and never creates a folder; it fails with a log line that says the
  folder is missing, with or without `--profile`.
- The disk usage link is about the profile the panel shows (`m_panelProfile`), which is the open
  profile, not the current row, right after the list is rebuilt.
- A row without a name resolves to the `Profiles` directory itself. When that directory is
  missing it is refused (`LoadBadFolder`), not offered for creation. When it exists such a row
  loads as before.
- The row is marked "missing" before the folder is created, so a failed creation leaves the
  right status.
- Design: `Notes/Design/2026-12-08-missing-profile-folder-prompt.md`.
- Checked by unit tests (the question is answered by the test itself), by batch runs on a
  database-only copy, and by the developer in the app (Open, Edit, a folder that cannot be
  created, the look of the disk usage lines).

---

## 2026-12-07 - Build fails on Qt 6.4/6.5: QPalette::Accent (follow-up to GitLab #490)

**Files:** `oscar/colorscheme.cpp` (`progressBarPalette()`), `.h`; `oscar/tests/colorschemetests.cpp`.

**Symptom:** Linux packages built against Qt 6.4.2 failed: `'Accent' is not a member of
'QPalette'` in `progressBarPalette()`. Only Qt 6.10 builds (Debian 13, Ubuntu 26.04) succeeded.

**Root cause:** `QPalette::Accent` is new in Qt 6.6; the #490 fix used it unconditionally, and the
minimum supported Qt is 6.4.

**Fix:** Accent is in the role list only under `QT_VERSION >= 6.6`. Older Qt has no windows11
style (6.7) and fills progress bars with Highlight, which is still copied. The tests use
Accent or Highlight (`kFillRole`) to match.

**Non-obvious:** Built and tested on Qt 6.12 only; no Qt 6.4 kit on the Windows machine, so the
pre-6.6 branch is unverified until a Linux build.

---

## 2026-12-07 - Events tree: a click on a long span event shows only its last three minutes (GitLab #491)

**Files:** `oscar/daily.cpp` (`UpdateEventsTree()`, `on_treeWidget_itemClicked()`,
`eventJumpRange()`), `oscar/daily.h`; `oscar/tests/eventstreetests.cpp`, `.h`.

**Symptom:** Clicking a Steady breathing event in the Daily sidebar zoomed to 180 s before the
event's end and 18 s after (the "event window size" preference and a tenth of it), whatever its
length. Steady breathing can last an hour; so can large leak, Cheyne-Stokes and the other spans.

**Fix:** Rows of SPAN channels carry the span (`spanStartRole`, `spanEndRole`, also in the
consolidated "All" list). `Daily::eventJumpRange()` keeps the old window, widened when needed to
cover the whole span plus a margin each side of a tenth of the span or of the window, whichever
is larger. Flags, session start/end rows and spans that already fit are unchanged.

**Non-obvious:**
- CSR and PB rows jump to the span's middle, so the old window cut off the second half of any
  span longer than about 36 s; they now show whole too.
- The graphs' Shift+click zoom (`gGraph.cpp`) uses the same window and is left alone.
- Checked by unit test and by the developer in the app.

---

## 2026-12-07 - Progress bars nearly vanish when OSCAR loses the focus (GitLab #490)

**Files:** `oscar/colorscheme.cpp`, `.h`; `oscar/mainwindow.cpp` (`changeEvent()`);
`oscar/tests/colorschemetests.cpp`, `.h`.

**Root cause:** Since Qt 6.7, Windows 11 gets Qt's `windows11` style, which fills a progress bar
with the palette's Accent colour (Fusion uses Highlight). Qt's Windows palette sets the inactive
Accent and Highlight to the window colour, which greys out list selections in an inactive window
but also empties every progress bar while another window is active. 2.1.1 used the native
`windowsvista` bar (green), which ignores the palette.

**Fix:** `ColorScheme::applyProgressBarPalette()` gives the class `QProgressBar` the application
palette with the inactive Highlight, HighlightedText and Accent set to the active ones. It runs at
the end of `ColorScheme::apply()` and after each theme change in `MainWindow::changeEvent()`, since
Qt drops class palettes when the theme changes or the whole application palette is set.

**Non-obvious:**
- Windows 10 still defaults to `windowsvista` (native green bar, unaffected). A blue bar there
  means the Fusion theme preference is on.
- A widget takes a class palette only when polished; tests must call `ensurePolished()`.
- Checked by unit test with OSCAR's Windows application style sheet in place. Not checked by eye.

---

## 2026-12-06 - Restore: package contents checked, profile names must be folder names, SD data swapped in only when complete (GitLab #487)

**Files:** `oscar/database/backup/profile_restore.cpp`, `.h`; `oscar/SleepLib/profiles.cpp`, `.h`
(`Profiles::nameProblem()`); `oscar/restoredialog.cpp`, `.h`; `oscar/newprofile.cpp`;
`oscar/tests/restoresafetytests.cpp`, `.h`. Based on merge request !144.

**Symptom:** From code reading and unit tests. Restore inserted each line of a package into
whatever table the line named and kept any literal `profile_id`, so a crafted package (a share
link from someone else) could add rows to another profile; the tests put a `doctor_info` row on an
existing profile that way. The package also chose the profile's `data_folder` (`%PROFDIR%/../x`
was stored as is), and a profile name such as `../evil` was restored as a folder outside
Profiles. An unreadable line was skipped, losing a row silently. With Replace and SD card data,
the profile folder was emptied before the copy, so a failed copy lost the card backups; the
failure was only logged. Extraction used a guessable temp folder name, and a package downloaded
from a share link stayed in the temp folder.

**Fix:** (from !144) Every line must be an INSERT into the file's own table and parse, or the
whole restore is refused and rolled back; every `profile_id` is set to the restored profile;
`data_folder` is always `%PROFDIR%/<name>`. `Profiles::nameProblem()` refuses names that are not
one portable folder name, on restore and when a profile is created or renamed (an unchanged
existing name is exempt). SD card data is copied to a hidden staging folder and swapped in only
when complete; a failure is shown to the user. Extraction uses a private `QTemporaryDir`; the
downloaded share package is deleted. Replacing the open profile is refused.

**Non-obvious:**
- !144 as submitted refused every backup made by OSCAR 2.0.x to 2.1.1: those hold
  `channels.sql` with `INSERT INTO channels` lines, which restore redirects to `channels_legacy`,
  and the table check compared against the redirected name. The check now compares against the
  file's own table. Found by a restore of a real v2.1.1 package (`testRestoreReleasedPackage`,
  run when `OSCAR_RESTORE_PACKAGE` names one) and by `ChannelBackupTests`.
- Names now refused: ending in `.`, or containing `/ \ : * ? " < > |`, a control character,
  leading or trailing spaces, or a Windows reserved name (`CON`, `LPT1.txt`, ...). Existing
  profiles keep working; their backups need a different name in the Restore dialog.
- Master's privacy-mode writer (`profile_backup.cpp`) does not escape newlines; a privacy
  package with a newline in a kept value would now be refused. In the local test databases only
  `Address` and `DoctorAddress` hold newlines, and privacy mode blanks both.
- `nameProblem()` strings use `QObject::tr` (a namespace function has no class context).
- Checked: unit tests (`RestoreSafetyTests` 8 + 20 name rows, each failing on master first except
  the released-package test, which passes on master and caught the regression in !144; full suite
  905 passed, 0 failed); a v2.1.1 package (5 devices, 13 sessions, 230 event lists) restores with
  every row. Not tried in the dialogs: the name messages, the open-profile Replace refusal, the
  SD warning and the downloaded-package removal.

---

## 2026-12-06 - Resvent: later usages of a day imported, waveforms no longer padded with zeros, damaged files skipped (GitLab #486)

**Files:** `oscar/SleepLib/loader_plugins/resvent_loader.cpp`, `.h`; `oscar/tests/resventloadertests.cpp`, `.h`

**Symptom:** From code reading, unit tests and three local cards (two iBreeze 20A, one POINT 3
AutoCPAP). A usage the device added to a day folder after an earlier import was never imported.
Every session's waveforms were filled with zeros from the end of the card's data to the end of
the usage, so 92 of 100 sessions showed a minimum pressure, tidal volume and respiratory rate of
0. A non-numeric value in a STAT or EV file, or a folder name that is not a date, ended the
import with an uncaught exception; a line without `=`, an unknown channel name or a waveform file
with an unreadable header stopped a debug build at a `Q_ASSERT`.

**Root cause:** `LoadSession()` stopped counting session ids at the first usage already stored,
so every later usage of the folder was taken for that one. `LoadWaveForms()` and
`LoadOtherWaveForms()` added zero samples up to the usage length and to the end of a partial
chunk. Values were read with `std::stoi` and header fields without checks.

**Fix:** A usage's session id is the day's base plus the position of its STAT file in the folder,
the ids a first import already gave. Only the samples on the card are added. Numbers are read
with checks and a damaged line, value or folder is skipped and logged; a usage without a
readable start and length is skipped. The W and P files share one reader, which checks every
file's header and skips an unreadable one in its place.

**Non-obvious:**
- No data version bump (ruled): sessions imported before keep their padded statistics until
  they are imported again.
- A skipped waveform file still advances the time by the whole chunks its size holds in the
  layout of the usage's first readable file, so the files after it keep their times. Bytes 6-11
  of a readable header hold the file's start time (year-2000, month, day, hour, minute, second,
  device clock = `secStart` + 8 h); on the three cards all 1,007 readable files start exactly
  where the loader places them, including those after skipped files. The loader does not use
  that field.
- One card has waveform files whose headers read as random values and 14 day folders without a
  STAT file (not imported, as before). Master was not run on that card.
- At most 64 usages per day folder (the id spacing); more are logged and skipped.
- Checked: unit tests (`ResventLoaderTests`, 8 new, each failing on master first; full suite 877
  passed, 0 failed) and a before/after import of the two readable cards (100 sessions): same
  session ids, times, settings and events; only the padded waveform ends (1 to 28 s per session)
  and the statistics they carried differ. Not seen in OSCAR's Daily page; not checked on
  Hoffrichter Point/Trend beyond that one card.

---

## 2026-12-06 - Backup and Share: the package is written beside the destination and Cancel works while packaging (GitLab #485)

**Files:** `oscar/database/backup/profile_backup.cpp`; `oscar/tests/backuppackagetests.cpp`, `.h`

**Symptom:** From code reading and unit tests. `ProfileBackup::createPackage()` opened the zip
directly under the backup's final name and did not remove it when a step failed, so a failed
backup left a partial file that looked like a backup, and a file of the same name chosen by the
user was overwritten from the start. Cancel was not checked while packaging: a Cancel click during
"Packaging..." or "Adding SD card data (may take several minutes)..." was ignored and the backup
ran to the end.

**Fix:** The package is written to `<name>.part` beside the destination (not in the system temp
folder) and renamed over the destination only when complete; on failure or Cancel the `.part`
file is removed and an existing file keeps its contents. Cancel is checked between the parts of
the package and, through `ZipFile`'s progress reports, after each file and every 4 MB of a large
one, so it takes effect within seconds even while SD card data is packaged.

**Non-obvious:**
- `ZipFile` itself is unchanged: `ProfileBackup` connects to its `setProgressValue` signal and
  calls `abort()`. `AddFiles()` resets the abort flag at its start, but emits a progress report
  straight after, so a Cancel made between two parts still stops the next one.
- If the old file is replaced but the rename then fails, the `.part` file is kept: it is the
  complete backup, and the error names it.
- The same code writes Share packages.
- `ZipFile::Close()` does not report a failed finalize (for example a full disk); that is not
  changed here.
- Checked by unit tests (`BackupPackageTests`, 3 passed; full suite 867 passed, 0 failed) and a
  build. Not seen in the Backup dialog itself.

---

## 2026-12-06 - EDF reader: annotations read only inside their field; unreadable sample count rejected (GitLab #484)

**Files:** `oscar/SleepLib/loader_plugins/edfparser.cpp`; `oscar/tests/edfreadertests.cpp`, `.h`

**Symptom:** From code reading and unit tests, none seen on a real card. In the shared EDF reader
(ResMed, SleepStyle; Prisma uses the header part), `ReadAnnotations()` could read past the end of
an annotation field: an onset with no separator was scanned until some later byte happened to be a
separator, and a separator in the field's last byte took the next signal's bytes as annotation
text. In the last record of a file the scan could run past the file's data. A signal's sample count
that was blank or not a number was taken as 0, which put every later signal in the wrong place.

**Fix:** Every read in `ReadAnnotations()` checks the field's end first; a record that runs to the
end without a separator ends there. `EDFInfo::Parse()` rejects a file whose sample count does not
read as a number.

**Non-obvious:**
- A well-formed annotation always ends with a separator and a NUL inside its field, so valid
  annotations read as before.
- The rejection also applies to Prisma WMEDF headers. Checked: the 1,437 local WMEDF headers and
  the 35,404 local EDF headers all have numeric sample counts.
- Checked on the local sample cards: the 9,617 EDF files with annotations (37,506 annotations)
  read the same before and after the change.
- From merge request !115 (annotation bounds and the sample-count check). Its rewrite of the
  file-size check is not taken: master already does the same check in 64-bit arithmetic.
- The onset and duration over-reads have no visible effect unless they run off the data, so the
  unit tests cover the visible case (text taken from the next signal) and the rejection.
- Checked by unit tests (`EdfReaderTests`, 3 passed; full suite 862 passed, 0 failed) and a build.

---

## 2026-12-06 - BMC (legacy): a truncated card file no longer hangs the import (GitLab #483)

**Files:** `oscar/SleepLib/loader_plugins/bmcDataParsing.cpp`, `.h`;
`oscar/tests/bmclegacyreadtests.cpp`, `.h`

**Symptom:** From code reading, none seen on a real card. A `.USR` file cut off before the
in-progress session's 0xFF terminator, or a historic record whose message list has no 0xFF, made
the reader loop for ever: past the end of the file QDataStream returns zeros, never 0xFF (the
historic case also grew a list without limit). A historic record cut inside an event or trend
array gained a zero-filled item. A final `.idx` packet shorter than 512 bytes made the settings
reader throw out of `ReadIdxFile()`, so the whole card was not read. Raw I:E ratio 100 or a
negative value read outside the 100-entry lookup table. Serial and model were read with
`QString(char*)` from a 32-byte buffer, past its end when the field has no NUL.

**Fix:** The readers stop at the end of the data and keep only items read completely before it.
An in-progress event record shorter than three bytes is not an event. `ReadIdxFile()` stops at a
short packet or one whose settings cannot be read, keeping entries and settings in pairs. Only raw
I:E values inside the table are looked up; others read as 0. Serial and model are read within the
field, up to the first NUL, as Latin-1.

**Non-obvious:**
- Checked on the 14 local legacy cards: session dates, events, trends, index entries, settings,
  serials and models read the same before and after the change.
- A night read from a truncated file should not stay in that state: by the loader's comments, a
  later card holding more of the night replaces it (night replacement). Not traced end to end.
- From merge request !140 (BMC part only). The G3X mask-type line of that MR is not taken.
- Checked by unit tests (`BmcLegacyReadTests`, 7 passed; full suite 857 passed, 0 failed) and a
  build. Not seen in OSCAR on a damaged card.

---

## 2026-12-06 - Import from OSCAR 1.x: the menu item names 1.x, and a wrong folder is explained (GitLab #479)

**Files:** `oscar/profileimporter.cpp`, `.h` (`classifySourceFolder()`); `oscar/importprofile.cpp`,
`.ui`; `oscar/mainwindow.ui`, `.cpp`; `oscar/tests/profileimporttests.cpp`, `.h`

**Symptom:** File → Profiles → "Import from OSCAR..." did not say it reads OSCAR 1.x profiles only.
A user who pointed it at OSCAR 2 data was told to "select a folder that contains machines.xml", a
file OSCAR 2 never writes. The dialog's window title said "OSCAR 1.0", its heading "OSCAR 1.x".

**Fix:** The menu item is "Import from OSCAR 1.x...", and the window title says 1.x. A folder
without `machines.xml` is classified by `ProfileImporter::classifySourceFolder()` and the message
says which it is:
- OSCAR 2 data (`oscar.db` in the folder or up to two levels above it): this import cannot read it;
  use Backup Profile / Restore Profile.
- An OSCAR 1.x data folder or its `Profiles` folder: select the folder named after the profile. The
  next Browse opens in that `Profiles` folder.
- Anything else: not an OSCAR 1.x profile, and where a profile folder is found.

**Non-obvious:**
- The folders are looked at nearest first, so OSCAR 1.x data kept inside an OSCAR 2 data folder is
  still taken for OSCAR 1.x data.
- A `machines.xml` left in an OSCAR 2 profile folder by an import that did not finish still makes
  that folder pass as an OSCAR 1.x profile, as before. The `Profiles` folder above it is reported
  as OSCAR 2 data.
- New and changed strings need translating; `Translations/*.ts` is not updated here.
- Checked by unit tests (`ProfileImportTests`, 9 passed) and a build. Not seen in the dialog itself.

---

## 2026-12-06 - CSV Export wizard: the User branch and copies of system reports stayed in English (GitLab #481)

**Files:** `oscar/database/report_tree_model.cpp`, `.h`; `oscar/tests/reporttreenametests.cpp`, `.h`

**Symptom:** In Export Data → CSV Export with OSCAR in French, everything under System was
translated, but the tree read "User" and, under it, "by Week".

**Causes:** two, both in how `ReportTreeModel` names a node.
- `createNodeItem()` translated a node only when its `source` was "system". The User root is
  stored with source "user", so its name was shown as stored, in English, in every language.
  Its translation was in the catalogues all along (`SystemReports` / "User").
- "Duplicate to User" copied the database row as it was. Names of system reports are stored in
  English and translated when shown, and nodes of the User branch are shown as stored, so the copy
  of "par semaine" read "by Week", with an English description.

**Fix:** `displayName()` also translates the two root nodes. `nodeForCopy()` gives a copy that
leaves the System branch the name and description the user sees. Both are static and have unit
tests (`ReportTreeNameTests`).

**Non-obvious:**
- A copy made before this fix keeps its English name. It can be renamed, or deleted and copied
  again.
- A copy keeps the language it was made in if OSCAR's language is changed later. It is the user's
  report from then on, as a report they typed a name for.
- Names the user typed, and reports imported from an `.orf` file, are still shown as stored.
- The `.orf` export still writes "System" / "User" in English; that is file content, not display.
- Checked by unit tests and a build. Not seen in the wizard itself.

---

## 2026-12-06 - Linux: the Print Report dialog and other text drawn by Qt stayed in English (GitLab #480)

**Files:** `Tools/generate_qt_dialog_translations.py`, `Translations/qt/oscar_qt_*.ts`

**Symptom:** On Linux, File → Print Report opened a print dialog in English with OSCAR set to
French. The same held for every language.

**Cause:** Text that Qt's own widgets draw comes from Qt's catalogues, which OSCAR does not ship.
OSCAR's substitute, `oscar_qt_<code>.qm`, held three contexts only: `QDialogButtonBox`,
`QFileDialog` and `QPlatformTheme`. On Linux Qt draws the print dialog itself (`QPrintDialog`,
`reports.cpp` and `statistics.cpp`); Windows and macOS show the system's dialog, so only Linux
showed it. The same gap left other Qt text in English on every system.

**Fix:** The generator copies more contexts from the Qt 6.10.2 sources, and all 31 catalogues were
written again (65 → 666 strings each):
- Print dialog (255): `QPrintDialog`, `QPrintWidget`, `QPrintSettingsOutput`,
  `QPrintPropertiesDialog`, `QPrintPropertiesWidget`, `QPageSetupWidget`, `QCupsJobWidget`,
  `QCupsPrinterSupport`, `QPageSize`, the two `Print Device` contexts.
- `QGnomeTheme`: OK, Save, Cancel and Close on GNOME desktops (Ubuntu). There these four do not
  come from `QPlatformTheme`, so they were in English in every message box.
- `QFileSystemModel`: the column titles in Qt's own file dialog (Name, Size, Type, Date Modified).
- Right-click menus: `QLineEdit`, `QWidgetTextControl`, `QUnicodeControlCharacterMenu`,
  `QAbstractSpinBox`, `QScrollBar`.
- `QColorDialog`, `QMessageBox` ("Show Details..."), `QProgressDialog` (Cancel), `QTabBar`,
  `QDockWidget`.
- `QShortcut`: the key names in the shortcuts that menus show ("Shift+F2" reads "Maj+F2" in
  French, "Umschalt+F2" in German).
- macOS: `MAC_APPLICATION_MENU` (Hide, Quit) and `QCocoaTheme` ("Don't Save").

**Non-obvious:**
- The generator used to write every file from scratch. `oscar_qt_uk.ts` was corrected by its
  translator (25 strings differ from Qt's), so a plain run would have undone that. A translation
  already in the file is now kept, and so is the file's indent.
- For the new contexts only Qt's own translation is used. The older fallbacks (the manual table,
  then any equal English text in OSCAR's catalogue) match by word alone and gave wrong senses: in
  the print dialog "in" (inch) became the Norwegian preposition. They still apply to the three
  older contexts, and to `QGnomeTheme` and `QProgressDialog`, which hold the same button labels.
- So Afrikaans, Greek, Filipino, Norwegian, Romanian and Thai gain the GNOME buttons and the
  progress Cancel only: Qt has no catalogue for them. Portuguese gains little (Qt's `pt_PT` is
  thin: 17 of the 255 print strings, 65 of the 254 key names; `pt_BR` is not used for it).
- Qt's translations were copied as they are, gaps and oddities included: French leaves
  "&Options >>" in English; Turkish calls Alt "Seçenek".
- Left out on purpose (the reasons are in the generator): `QGuiApplication` (its
  `QT_LAYOUT_DIRECTION` would turn Arabic and Hebrew right-to-left), `QCocoaMenuItem` (macOS uses
  it to decide which items move to the application menu), error text (it also goes to the debug
  log), screen reader text, widgets OSCAR does not use.
- Shortcuts in the `.ui` files are English text ("Shift+F2"). `QKeySequence` tries the translated
  key names first and the English ones after, and no translation equals the English name of a
  different key in any of the 31 files.
- `reports.cpp` calls `setPrinterName("Print to File (PDF)")` on Linux. No printer has that name, so
  the call does nothing; the PDF entry is chosen from the output format, and translating the entry
  does not change that.
- `oscar.pro` runs lrelease when qmake runs, not on each build. After a change to a `.ts` file an
  incremental build keeps the old `.qm`; a build from scratch (nightly, release) has the new one.
- Checked: all 31 files compile with lrelease without a warning; no existing string changed;
  `ts_check_scripts.py` passes; a Windows test build in French loads the catalogue and its menus
  keep all their shortcuts. Not seen: the Linux print dialog, GNOME buttons, macOS, and how a
  translated shortcut looks in a menu.

---

## 2026-12-06 - Four small display faults: purge prompt date, long flag labels, a tooltip left in English, flow limitation unit (GitLab #477)

**Files:** `oscar/mainwindow.cpp` (`on_actionPurgeCurrentDaysOximetry_triggered()`),
`oscar/Graphs/gFlagsLine.cpp` (`gFlagsLine::paint()`), `oscar/Graphs/MinutesAtPressure.cpp`
(`timeString()`), `oscar/SleepLib/common.cpp` (`STR_UNIT_Severity`)

**Symptoms and causes:**
- Data → Advanced → Purge Oximetry Data → Current Days asked "Are you sure you want to delete oximetry data
  for" today's date, whichever day Daily showed. The Qt 6 half of a `#if QT_VERSION` pair formatted
  `QDate::currentDate()`; the day that is deleted was always the one Daily shows.
- Event Flags: a label wider than the label area ran out of it to the left. The area is
  `gYAxis::Margin` (60) wide and the label was drawn right-aligned in it without a limit; labels
  can be changed in Preferences.
- Time at Pressure: the "hours, minutes and seconds" text stayed in English in every language.
  `timeString()` gave `QObject::tr()` its strings in variables, which lupdate cannot read. The two
  short strings were translated all the same because `gFlagsLine.cpp` has them as literals in the
  same context; the long one exists only in the `Welcome` context.
- Flow Limitation: the unit read "Severity (0-1)" for every device, while the BMC loader stores
  grades 1 to 3 (and sets the axis to 0-3).

**Fix:** The prompt formats the date that is deleted, and the `#if` is gone. The flag label is cut
to the label area with an ellipsis (`GraphCard::elideSummary()`). `timeString()` has its strings as
literals. The unit is "Severity".

**Non-obvious:**
- The tooltip of the label area gives the channel's full name, so a cut label can still be read.
- Two new strings, untranslated until the next lupdate round: "Severity", and "%1 hours, %2 minutes
  and %3 seconds" in the `QObject` context (the Welcome page's copy of that text is in its own
  context and was deliberately not shared, to keep the two independent). So the Time at Pressure
  text of an hour or more stays in English until then, as before.
- "Severity (0-1)" stays in `shipped_channel_names.txt`, which lists what was shipped before.
- No loader was changed; BMC grades are stored as before.
- Not changed (also reported in #477): Statistics shows dates in the system's formats, as Daily,
  Overview and Welcome do (`MedDateFormat`, `QLocale::system()` short format). That is the
  application's convention, not a fault of Statistics.
- Checked: compiles on Windows, MSVC, Qt 6.12. Not checked: any of the four in the running
  application; macOS, Linux.

---

## 2026-12-05 - Daily and Overview: the green line cursor goes when the mouse leaves the graphs (GitLab #476)

**Files:** `oscar/Graphs/gGraphView.cpp` (`leaveEvent()`, end of `paintView()`),
`oscar/Graphs/gGraphView.h`, `oscar/Graphs/gLineChart.cpp`; comments in `gSummaryChart.cpp`,
`gSummaryChart.h`, `overviewbars.h`

**Symptom:** The green line stayed in the graphs when the mouse left them at the top or bottom,
but went when it left towards a sidebar.

**Root cause:** Nothing ever removed the line: the graphs draw it at the view's cursor time
(`gGraphView::currentTime()`), which only `gGraph::mouseMoveEvent()` sets. Left and right of the
plot that time is held at the first or last time shown, and the painters draw the line only
strictly between the two, so it went there by accident. Same in 1.7.1.

**Fix:** `leaveEvent()` clears the cursor time (`clearCurrentTime()`, time 0, which is in no
plot), on both pages. This takes back the "or leaves" half of #426; the line still stays when the
mouse stops.

**Non-obvious:**
- With no cursor time the view now sends `updateRange` instead of `updateCurrentTime(0)`, so the
  page's status text shows the range, as with Line Cursor off. `updateCurrentTime(0)` makes the
  pages show the view's empty text ("No Data Available"). By the code that is also what a page
  was sent before the mouse had been over a graph; not looked at in the running application.
- `gLineChart` leaves the cursor values out of the graph header while there is no cursor time;
  at time 0 `Day::lookupValue()` gives 0.00 for every channel.
- The line does not come back until the mouse moves: a context menu sends a leave event, and
  closing it sends an enter event but no move.
- Still stays: while the mouse is inside the view but on no graph (below the last one).
- Checked: on Windows, MSVC, Qt 6.12; the developer tried the line cursor in the running
  application and found its behaviour correct. Not checked: macOS, Linux.

---

## 2026-12-04 - Daily and Overview: the Graphs and Event Types lists stay open while rows are switched

**Files:** `oscar/combostayopen.h` (new), `oscar/daily.cpp`, `oscar/overview.cpp`,
`oscar/tests/combostayopentests.cpp`, `oscar/tests/combostayopentests.h` (new), `oscar/oscar.pro`

**Symptom:** Switching a graph or an event type on or off made the pull-down close and open
again, every time.

**Root cause:** The pull-downs are `QComboBox`es used as lists of switches. `QComboBox` closes its
popup when a row is chosen, and the `activated` handlers called `showPopup()` to bring it back.
The page redraw had nothing to do with it.

**Fix:** `ComboStayOpenFilter`, an event filter on the popup list, reports a click (or Enter,
Return, Space) on a check row as `activated(row)` and keeps the event from `QComboBox`, so the
popup is never closed. The handlers are unchanged apart from calling `showPopup()` only when the
list is not already open.

**Non-obvious:**
- The filter must be installed after `QComboBox`'s own popup filter (the one installed last sees
  an event first). `QComboBox::view()` has installed that one; a later `setView()` drops ours.
- The guarded `showPopup()` stays because the mouse wheel and the arrow keys on the *closed* combo
  box also reach `activated` and switch a row; opening the list shows which, as before.
- The caption row (no check state) is left to `QComboBox` and still closes the list. F4 and
  Alt+Down now close without switching the highlighted row.
- A release that has no press on the same row does nothing, so the press that opens the list
  cannot switch a row that appears under the pointer.
- `QTest::mouseDClick()` on a widget sends only the double-click event, not the presses and
  releases around it.
- Checked: unit tests on Windows, MSVC, Qt 6.12 (71 suites, 795 passed, 0 failed, 9 skipped); the
  click and key tests first show a plain `QComboBox` closing. Not clicked through in the running application,
  and not tried on macOS or Linux, where the popup is drawn by another style.

---

## 2026-12-03 - Unit tests: EventsTabTests replaced by EventsTreeTests (GitLab #332)

**Files:** `oscar/tests/eventstreetests.cpp`, `oscar/tests/eventstreetests.h` (new),
`oscar/tests/eventstabtests.cpp`, `oscar/tests/eventstabtests.h` (deleted), `oscar/daily.h`,
`oscar/daily.cpp`, `oscar/oscar.pro`

**Symptom:** The three `EventsTabTests` had been skipped since #332: they are the OSCAR 1.7 tests
carried over unchanged and cannot pass on 2.0.

**Root cause:** The tests needed a 1.7 file-format sample profile that is not in the repository,
checked captured debug output instead of the tree, and built a whole `Daily` page with the
application globals swapped out.

**Fix:** #332 is closed as abandoned and the tests are deleted, not ported. `EventsTreeTests`
covers the same code, `Daily::UpdateEventsTree()`, with nights built in memory and checks on the
tree rows. The function became `static` for this (it used no page state), and its two row-type
constants `static constexpr`.

**Non-obvious:**
- `testHtmlSummary` (values in the classic Details HTML) has no replacement. The dump of
  `test.html` into the data folder in every test build is gone; `DEBUG_DAILY_HTML` still gives it.
- The rows show local time, so the tests build their times from local clock times; the expected
  texts are then the same in every time zone.
- The session start and end rows list switched-off sessions too. The tests leave that unpinned.
- Checked: each test fails when the behaviour it covers is broken on purpose (ten breaks in two
  builds). Full suite on Windows, MSVC, Qt 6.12: 69 suites, 779 passed, 0 failed, 9 skipped.

---

## 2026-12-02 - Statistics: a stale device-settings cache no longer crashes profile open (GitLab #447)

**Files:** `oscar/statistics.cpp`

**Symptom:** OSCAR 2.1.1 crashed every time it opened one profile, right after logging
`Statistics::GenerateRXChanges: entered`. The profile had three PRS1 devices; a new one had just
been imported, some of its nights inside the date range of an older device's cached settings
period. A fresh profile with the new device alone opened fine.

**Root cause (probable):** `Statistics::updateRXChanges()` splits a cached settings period when a
night inside its range has other settings or another device. The split re-reads every cached date
with `GetDay(date, MT_CPAP)` and dereferenced the result without a null check, though
`RXChanges.cache` can name dates that no longer have a CPAP day (already handled in
`insightspage.cpp`). The reporter's cache decoded cleanly and held no entry for the new device,
so each crashing run died before the cache was saved, i.e. inside the update loop; the split is the
only branch a fresh profile never takes.

**Fix:** the split skips dates with no CPAP day. Two faults in the same block are fixed with it:
the new night's record was inserted before the split, overwriting the old period when it started
on that date; and a part left with no days was kept as an empty record with zero hours (0/0 AHI).
Such parts are now dropped.

**Non-obvious:**
- Not reproduced: the reporter's database was not available. Verification is the reporter's
  run of the fixed build. Deleting `RXChanges.cache` also works around it, since a rebuilt cache
  never takes the split branch.
- The `std::sort(..., rxAHILessThan)` at the end of `updateRXChanges()` is dead code (the sorted
  list is discarded); left in place.

---

## 2026-12-01 - BMC G3X: a night whose waveform start cannot be read is imported anyway (GitLab #473)

**Files:** `oscar/SleepLib/loader_plugins/bmcG3xDataParsing.cpp`,
`oscar/tests/bmcarchivetests.{h,cpp}`

**Symptom:** With a waveform ring file missing or damaged (an incomplete copy of a card), every
night whose waveform starts in that file dropped out of the import, although the index and the
event file still held its sessions and events. Split from #455.

**Root cause:** `BmcG3xData::ParseIdxRecords()` takes a night's time span from its first waveform
packet and skipped the record when that packet had no valid timestamp.

**Fix:** an unreadable start is handled like a start the ring has overwritten: look for the first
packet of that night further on and keep the waveform from there; if there is none, list the night
without waveform, so it is imported from its events.

**Non-obvious:**
- The search is the binary search already used for an overwritten start. It assumes the unreadable
  part is at the front of the night's range, which is what a missing first file gives.
- A night that keeps part of its waveform this way is marked as a tail, so the night archive does
  not record it as complete. The stretch without waveform becomes a session of its own (#467).
- The warning is still logged in every build, now with what was done about it.
- Verified with the built program on a real card copied without its first ring file: of the two
  nights that had been left out, one is imported from its events (7.19 h, 21 AHI events) and one
  as two sessions, 1.9 h without flow and 5.5 h with (35 AHI events). A full import of the same
  card gives 21 and 35 events for those nights.

---

## 2026-12-01 - BMC: a copy of a night with less waveform no longer replaces the stored night (GitLab #472)

**Files:** `oscar/SleepLib/loader_plugins/bmc_loader.{h,cpp}`,
`oscar/tests/bmcnightreplacementtests.{h,cpp}`

**Symptom:** A night imported with its full waveform lost part of it when the night was imported
again from a card (or a copy of one) that held less: 7.5 h of flow became 3 h of flow and 4.5 h
without. Split from #455, where it was shown with a waveform file cut short. It also happens
without edited files: after a purge, every later night is read again, and a card whose waveform
ring has wrapped since holds only the tail of the night at the wrap point.

**Root cause:** `BmcPlanNightReplacement()` (#419) kept a stored night only when the incoming night
had no waveform at all. Any incoming waveform, however short, replaced the stored sessions.

**Fix:** a whole-night rule. When the stored sessions that have waveform are longer in total than
the incoming ones, by more than a minute (`kBmcKeepStoredNightMarginMs`), every stored session of
the night is kept and no incoming session is imported.

**Non-obvious:**
- The two copies are never combined: OSCAR has no "additive" import and this is not one. The
  price: if each copy holds something the other lacks, the copy with more waveform wins and the
  rest is not imported.
- A night still in progress is not affected, because its later copy always holds more.
- The measure is the length of the sessions that have waveform, not a sample count. Since #467 a
  stretch without waveform is a session of its own, so the two agree.
- The margin lets the same night, read again a few seconds shorter after a change to the
  decoding, still replace the stored one. A change that shortens a night's waveform by more than a
  minute does not reach stored nights through a re-import; purge those days first.
- The rule runs for every night an import reads, not only the newest stored one.
- Verified with the built program in scratch data folders: full night then the cut copy leaves the
  night as it was (one session, 7.50 h, flow, 20 events); the cut copy then the full night ends
  with the full night.

---

## 2026-12-01 - respiratory_events: the depth of an SpO2 drop is now stored (GitLab #470)

**Files:** `oscar/SleepLib/session.{h,cpp}`, `oscar/SleepLib/profiles.{h,cpp}`,
`oscar/tests/respiratoryeventstests.{h,cpp}`, `Notes/Database/` (four schema documents)

**What was missing:** The table's `desaturation` column was never filled. OSCAR calculates the depth
of each SpO2 drop and keeps it as the flag's second value, but only in the compressed event data.
Split from #455; not a fault, a column nobody had wired up.

**Change:** `Session::appendRespiratoryEvents()` writes the second value of an SpO2 Drop flag to
`desaturation`.

**Non-obvious:**
- Depths have been recorded since 2026-10-21 (e76d92a9). An older flag holds 0 there, and its row
  stays empty (NULL, not 0) until the oximetry is recalculated. On one development database that
  was 686 of 1,827 drops.
- A Pulse Change flag also has a second value, the size of the change. It is not a desaturation
  and is not written.
- The rows already stored are rebuilt once more. The marker for that is now a version number,
  `RespiratoryEventRowsVersion` against `kRespiratoryEventRowsVersion` (3), so the next change only
  has to raise the number. The two earlier marker names (#461, #464) are no longer read.
- No built-in report shows the column.
- `CardArchiveTests::testConversionCompleteFlag` failed once in a full run started straight after
  two builds, then passed three times alone and in the next full run. Unrelated; it writes files.

---

## 2026-12-01 - BMC G3X: events shorter than 10 s were shown as 10 s long (GitLab #469)

**Files:** `oscar/SleepLib/loader_plugins/bmcG3xDataParsing.{h,cpp}`,
`oscar/tests/bmcg3xevtsessiontests.{h,cpp}`

**Symptom:** A respiratory event the machine records as shorter than 10 s was shown as lasting 10 s,
with its flag that much later. The reported case: a central apnea of 2,066 ms, shown as 10 s with
its flag 8 s past its real end. Split from #455.

**Root cause:** The parser limited every respiratory event's duration to 10..180 s as a guard
against corrupt records.

**Fix:** `BmcG3xRespEventDurationSeconds()` rounds the record's milliseconds to whole seconds and
applies no limit. The two limit constants are gone.

**Non-obvious:**
- The user's rule: OSCAR reports what the machine reports. A scoring standard would not call a 2 s
  pause an apnea (AASM: at least 10 s), but the machine recorded it as one.
- The machine counts these events itself: its nightly per-type indices in the index file include
  the short events in 40 of the 42 night/type cases that can be told apart, and exclude them in none.
- 60 of about 17,300 respiratory events on eight sample cards are under 10 s, down to 0.7 s. None
  lies at a session's stop marker, so they are not events cut off by the end of therapy.
- The upper limit of 180 s could never apply: the duration field is 16 bits of milliseconds, 65.5 s
  at most.
- The event count is unchanged; only the duration and the flag time differ. Nights imported before
  keep the 10 s until imported again.
- Checked with the built program on the reporter's files in a scratch data folder: the same 1,314
  AHI events as before; the short one is now stored as 2 s, 08:19:30 to 08:19:32.

---

## 2026-11-30 - BMC G3X: the part of a session without waveform was dropped (GitLab #467)

**Files:** `oscar/SleepLib/loader_plugins/bmcG3xDataParsing.{h,cpp}`,
`oscar/tests/bmcg3xevtsessiontests.{h,cpp}`

**Symptom:** A night whose waveform covers only part of a session was imported as that part alone.
On the reported night the event file holds a session of 6 h 25 min with 38 AHI events; only the last
53 minutes of waveform were left, so OSCAR showed 53 minutes, 16 events and an AHI of 18.0 where the
full session gives 5.9. Split from #455.

**Root cause:** On a night with any waveform, `ReadDateSession()` built its sessions from the
waveform packets alone and gave events only to those. The waveform's earlier part had been
overwritten when the card's ring wrapped; the event stream still held the session's start, stop,
events and pressure.

**Fix:** Phase 7 of `ReadDateSession()`: `BmcG3xUncoveredStretches()` finds each stretch of an
event-stream session that the waveform sessions do not cover. A stretch of a minute or more becomes
a session without waveform, with its events and pressure records, as on a night that has no
waveform. The reported night now has two sessions.

**Non-obvious:**
- The user chose two sessions over one session with a partial waveform; the latter would have
  changed the loader code that legacy BMC machines share.
- On about 250 waveform nights of other sample cards the waveform covers the event stream's
  sessions to within 10 s, except three nights on two cards (stretches up to 3 h 43 min). The one
  minute limit lies far from both, and leaves out the few-second sessions of #465.
- An event in the second where a stretch borders on a waveform session goes to the waveform
  session only.
- The index record of the reported night already points at the surviving tail: the device keeps the
  index in step with what the ring still holds.
- The pressure code of the events-only path moved into a lambda that both paths use.
- Only the newest stored night is read again on import, so an older night imported before keeps its
  short session until it is purged and imported again.
- Checked with the built program: the reporter's three files imported into a scratch data folder
  give two sessions for the night (02:49:00 to 08:20:39 without flow, 22 events; 08:21:09 to
  09:13:58 with flow, 16 events), 6.41 h and an AHI of 5.9. Two other real cards still give one
  session per waveform night.

---

## 2026-11-30 - BMC: a disabled session was enabled again when its night was imported again (GitLab #466)

**Files:** `oscar/SleepLib/loader_plugins/bmc_loader.{h,cpp}`,
`oscar/tests/bmcsessionendstests.{h,cpp}`

**Symptom:** A session disabled on the Daily page (Permissive Mode) came back enabled after the next
import of the card. Both BMC loaders. Split from #455.

**Root cause:** The loader imports the newest stored day again on every import. For each session it
builds a new `Session`, removes the stored one with the same ID and saves the new one. A new session
starts out enabled, and saving writes that over the stored row; the stored flag was not carried
across.

**Fix:** `BmcKeepUserChoices()` copies the stored session's enabled flag to its replacement, just
before the stored one is unlinked.

**Non-obvious:**
- Only the newest stored day is affected, because only that day is imported again. After a purge
  the import starts at the purged date, so every stored night from there on was affected, once.
- The flag is read with `enabled(true)`. Without the argument Clinical Mode reports every session
  as enabled, and an import in that mode would lose the flag.
- A stored session that is removed because it overlaps the import window but has a different ID
  (the night's sessions were numbered differently) still loses its flag. Not seen; left as is.
- ResMed and Weinmann replace stored sessions only when a night is upgraded (summary-only to full
  detail, week data to day data). The flag is lost there too; not changed.
- Checked with the built program: a one-night G3X card imported into a scratch data folder, the
  session's `enabled` set to 0, the card imported again. Before the fix the flag came back as 1;
  with the fix it stayed 0 over two more imports.

---

## 2026-11-30 - Respiratory Events report listed RERA as AHI-contributing (GitLab #464)

**Files:** `oscar/SleepLib/session.cpp`, `oscar/SleepLib/profiles.{h,cpp}`,
`oscar/tests/respiratoryeventstests.{h,cpp}`, `Notes/Database/` (four schema documents)

**Symptom:** The system report *Statistics / Respiratory Events* ("AHI-contributing only") listed
RERA as well: 22 rows on a night where Daily counts 20 events toward AHI. Split from #455.

**Root cause:** The report selects `event_type = 1`. That column was filled from a list of channels
written out in `session.cpp`, which held RERA. OSCAR's own `ahiChannels` (`schema.cpp`) does not;
RERA counts toward RDI.

**Fix:** `event_type` is 1 exactly when the channel is in `ahiChannels`. The report needs no change.

**Non-obvious:**
- Rows already stored are corrected by the #461 rebuild, which writes every row again. Its
  preference was renamed `RespiratoryEventRowsRebuilt`, so a profile already rebuilt for #461 (by a
  build made between the two fixes) is rebuilt once more.
- The schema documents corrected for #461 named RERA among the AHI channels; that is put right.
- `CPAP_AllApnea` is in both lists, so it keeps a 1.

---

## 2026-11-30 - Time at Pressure graph counted disabled sessions (GitLab #463)

**Files:** `oscar/Graphs/MinutesAtPressure.cpp`, `oscar/tests/minutesatpressuretests.{h,cpp}`

**Symptom:** With a session disabled on the Daily page (Permissive Mode), the Time at Pressure graph
still counted its time and showed its events. In the report, disabling the middle one of three
sessions cut the day's therapy time from 2:48:05 to 2:05:36 while the graph's totals stayed at
2:48:12. All devices. Split from #455.

**Root cause:** `RecalcMAP::calculate()` totalled every CPAP session of the day; it checked the
session's type but not whether it was enabled. The other graph layers skip a disabled session.

**Fix:** The loop also requires `sess->enabled()`.

**Non-obvious:**
- `enabled()` is true for every session in Clinical Mode, so nothing changes there.
- Toggling a session reloads the day (`Daily::doToggleSession()` calls `LoadDate()`), and
  `SetDay()` clears the layer's last range, so the graph recalculates without further changes.
- The calculation runs on a worker thread. `enabled()` reads a cached preference flag
  (`CPAPSettings::m_clinicalMode`), not the preference hash.
- Not checked in the GUI; the new test drives the layer directly.

---

## 2026-11-30 - SEFAM: events were flagged at their start, not their end (GitLab #462, SEFAM part)

**Files:** `oscar/SleepLib/loader_plugins/sefam_loader.{h,cpp}`, `oscar/tests/sefamtests.{h,cpp}`,
`Notes/Formats/Sefam/` (three documents)

**Symptom:** On SEFAM devices apnea flags sat one duration earlier than on other devices, and
hypopnea flags 16 s or 15 s earlier than the card's own timestamp. Since #461 the
`respiratory_events` rows of these devices were one duration early too.

**Root cause:** The card's log timestamp is the end of the event. The loader moved apnea flags back
by the duration, and hypopnea flags (no duration on the card) back by a vendor's mean duration, to
follow what it took to be OSCAR's rule: its notes say ResMed flags at the start. Measured against
flow data, ResMed flags at the end, and so do the other loaders that were checked.

**Fix:** Every log event is flagged at its log timestamp. The two hypopnea placement constants are
gone. The code moved into `SefamLoader::addLogEvents()` so that it can be tested.

**Non-obvious:**
- The user decided that "flag = end" is the rule for all loaders (survey:
  `Notes/Investigations/EVENT_FLAG_TIME_SURVEY_2026-11-30.md`).
- Flow data could not confirm SEFAM's flag position either way: no clear flat stretch was found
  near its apneas (flow is 10 Hz). The change rests on the loader's own finding that the log time
  is the event end (no overlaps between 362 consecutive event pairs when read that way).
- The manufacturer's report shows an apnea where it starts, so an OSCAR flag is now one duration
  later than the start shown there.
- Events of archive-only sessions (one-minute resolution, no duration) are placed as before.
- No data-version bump. Nights imported before keep their old flag times until imported again.
- DV6, the other loader in #462, has its own entry below.

---

## 2026-11-30 - DV6: events flagged one duration before their recorded begin (GitLab #462, DV6 part)

**Files:** `oscar/SleepLib/loader_plugins/intellipap_loader.{h,cpp}`,
`oscar/tests/dv6eventtimetests.{h,cpp}`, `oscar/oscar.pro`

**Symptom:** DV6 flags did not sit at the end of their events. A 10 s apnea was flagged about 20 s
after it ended; a flow limitation, snore, large leak or periodic breathing span was flagged (and a
span drawn) one duration before it began.

**Root cause:** Every `E.BIN` event was flagged at its recorded begin less its duration, an ad hoc
shift from 2021 that made apneas line up better with the flow. What it partly made up for: the
machine logs an apnea or hypopnea about 40 s late. Flow limitation and snore records are on time,
so the shift moved those the wrong way.

**Fix:** `dv6EventFlagTimeMs()` flags an event at its recorded end, and central apnea, obstructive
apnea and hypopnea 40 s before that. The event types got names (`DV6_EVENT_...`).

**Non-obvious:**
- The 40 s was measured on three machines, two of them raw cards: quiet flow starts 37.5 to 39 s
  (median) before the recorded begin and ends 39.5 to 40.5 s before the recorded end, whatever the
  length. Averaged hypopneas show the same. Details in
  `Notes/Investigations/EVENT_FLAG_TIME_SURVEY_2026-11-30.md`.
- Flow limitation records were checked against the per-second severity in `R.BIN`: over 4,100
  events on two cards the severity rises at the recorded begin and falls within a second of the
  recorded end.
- RERA, exhale puff, periodic breathing and large leak could not be measured. They are flagged at
  the recorded end, with no allowance.
- The flow shares the session clock (within 3 s), so the delay is in the event log.
- `intellipap_data_version` stays at 3; a bump has to be discussed first. Nights imported before
  keep their old flag times until imported again.
- The loader itself was not run on the cards: the timing was measured by reading `E.BIN` and
  `R.BIN` with a script, and the new function is unit-tested.

---

## 2026-11-30 - respiratory_events: start_time held the event's end, end_time was one duration late (GitLab #461)

**Files:** `oscar/SleepLib/session.{h,cpp}`, `oscar/SleepLib/profiles.{h,cpp}`,
`oscar/database/respiratory_events_repository.{h,cpp}`, `oscar/tests/respiratoryeventstests.{h,cpp}`,
`Notes/Database/` (four schema documents)

**Symptom:** In the `respiratory_events` table and the system report *Statistics / Respiratory
Events*, every event with a duration was listed one duration late: Start_Time showed when it ended.
All devices. The Daily page was not affected; OSCAR never reads this table. Split from #455.

**Root cause:** OSCAR flags an event at its end and keeps the duration as the flag's value.
`Session::extractRespiratoryEvents()` stored the flag time as `start_time` and the flag time plus
the duration as `end_time`.

**Fix:** `end_time` is the flag time and `start_time` is the flag time minus the duration
(`Session::appendRespiratoryEvents()`). The duration now applies the list's gain. Rows already
stored are rebuilt once per profile at load, from the event lists in the database
(`Profile::repairRespiratoryEventTimes()`, preference `RespiratoryEventTimesRepaired`, renamed
`RespiratoryEventRowsRebuilt` with #464).

**Non-obvious:**
- "Flag = end" was checked per loader, in the code and against flow data:
  `Notes/Investigations/EVENT_FLAG_TIME_SURVEY_2026-11-30.md`. SEFAM and DV6 flag apneas at the start;
  the user decided both are to change to the end. Until then, and for nights imported before, their
  rows (and Daily flags) are one duration early.
- The repair rebuilds the rows instead of shifting them in SQL. A shift cannot be repeated safely,
  and the preference is saved later than the repair's commit, so a crash in between would shift
  twice. A rebuild gives the same rows however often it runs.
- It reads only flag and span event lists, straight from the database, so no session is opened
  and no waveform loaded. On the largest test profile that is 11,700 lists and 50,000 rows; a script
  read those lists in about a second. The repair itself has not been timed in OSCAR.
- An event list whose data cannot be read is left out, not treated as a failure; otherwise the
  repair would run, and fail, on every load.
- It runs before the #335 repair, which then finds nothing to do.
- The schema documents listed event types 0 to 5 by kind. The code only ever wrote 1 (counts
  toward AHI) or 0; corrected.

---

## 2026-11-30 - BMC G3X: waveform drifts early because same-second packets were dropped (GitLab #460)

**Files:** `oscar/SleepLib/loader_plugins/bmcG3xDataParsing.cpp`,
`oscar/tests/bmcarchivetests.{h,cpp}`, `oscar/tests/bmcg3xevtsessiontests.{h,cpp}`

**Symptom:** On one G3X night the flow and mask-pressure waveform was drawn progressively earlier;
its last samples were 33 s before the time of the packet they came from. Split from #455.

**Root cause:** The device writes one waveform packet a second, stamped with a whole second, and
now and then stamps one a second late: two packets share a second next to a 2 s step. The parser
took a packet with the previous packet's second for a duplicate and dropped it. OSCAR stores a
waveform as contiguous samples from its first packet, so each dropped packet lost its samples and
pulled the rest of the session one second earlier. That night had 26,804 packets over 26,803 s with
34 same-second pairs.

**Fix:** A same-second packet is kept. Only a byte-for-byte copy of the previous packet is dropped.

**Non-obvious:**
- Seven G3X sample cards checked (about 5 million packets): no same-second pair was a copy. On the
  two cards measured, flow runs on across those boundaries as smoothly as across ordinary
  one-second steps.
- Some cards also show lone 2 s steps with no same-second partner, again with smooth flow across
  them: a packet then covers a bit more than a second of clock time. The waveform ends up to 3 s
  early on such a night. Left as is.
- Same-second packets give two per-packet events (leak, pressure, rate) at the same time. That is
  harmless.
- No data-version bump. Nights imported before keep the drift until they are purged and imported
  again.
- The real-card checks in `bmcg3xevtsessiontests.cpp` run when `OSCAR_BMC_G3X_CARD` is set. On the
  #455 card all four waveform nights end within 1 s of their clock span.

---

## 2026-11-30 - BMC G3X: events-only night with a missing stop marker not imported (GitLab #459)

**Files:** `oscar/SleepLib/loader_plugins/bmcG3xDataParsing.{h,cpp}`,
`oscar/tests/bmcg3xevtsessiontests.{h,cpp}`, `oscar/oscar.pro`

**Symptom:** On a G3X card reformatted between nights, one night with 5 h 35 min of usage and four
hypopneas was missing after import: 26 of the card's 27 nights with usage appeared. Split from #455.

**Root cause:** The night has no waveform, a session start marker (0x40) and no stop marker (0x41).
`ReadDateSession()` paired the i-th start with the i-th stop and, with no stop, ended the session at
`dayEntry->EndTimestamp`. For a night without waveform that is noon of the IDX date + usage, here ten
hours before the start. No pressure record fell in the window, and `bmc_loader.cpp` skips a session
without pressure.

**Fix:** `BmcG3xPairEvtSessionMarkers()` pairs each start with the first stop after it and before the
next start. A start without a stop ends at its last EVT record (respiratory events counted at their
end, where OSCAR flags them). A start with no later record is dropped.

**Non-obvious:**
- The IDX usage was not used for the end, by the user's decision. On this card the events stop at
  06:45 while start + usage gives 09:35, and an older copy of the night held 9 events against the 4
  left. Ending at the last record keeps AHI close to the real value; the night's usage is understated.
- On every other night of both sample cards the stop-minus-start spans add up to the IDX usage
  (single-session nights to the second, multi-session nights within about 80 s).
- Pairing by index would also shift every later pair after one lost stop mid-night.
- `testSampleCardNightsImportable` runs against a real card when `OSCAR_BMC_G3X_CARD` is set; with the
  #455 card it reads 27 nights. No data-version bump. An import only reads from the last stored day
  on, so an older missing night needs a purge back to it and a new import of the card.

---

## 2026-11-30 - Day hours cache not cleared when a session is removed (GitLab #458)

**Files:** `oscar/SleepLib/day.{h,cpp}`, `oscar/SleepLib/machine.{h,cpp}`,
`oscar/tests/daytests.{h,cpp}`

**Symptom:** None reported. After a session was taken out of a day, the day's hours (and anything
divided by them: AHI, indices, Time used) could still count it.

**Root cause:** `Day::hours()` and `Day::hours(MachineType)` cache their result until
`Day::invalidate()`. `Day::addSession()` and `Session::setEnabled()` invalidate, but
`Day::removeSession()` and `Machine::unlinkSession()` (used by `Session::Destroy()`) removed the
session from `Day::sessions` without doing so.

**Fix:** Both call `invalidate()` on each day they actually take the session out of.

**Non-obvious:**
- Found while checking #456 (closed, no action). Loader re-imports were not affected in practice:
  adding the replacement session invalidates the day again. Only a removal with nothing added back
  showed the stale figure.
- `Day::d_count` / `d_sum` (filled by `updateCPAPCache()`) are not read anywhere, so `invalidate()`
  still only clears the hours.

---

## 2026-11-29 - Overview lost its zoom on a Modern/Classic switch (GitLab #453)

**Files:** `oscar/mainwindow.cpp`

**Symptom:** Switching between the Modern and Classic pages (the button by the tabs, or the
Preferences checkbox) set Overview's dates back from a zoom or drag to the range button's dates.

**Root cause:** `MainWindow::rebuildDailyPage()` deletes and recreates the Daily and Overview pages.
The new Overview's `ReloadGraphs()` applies the saved range button
(`p_profile->general->lastOverviewRange()`), and nothing carried over the range on screen.

**Fix:** `rebuildDailyPage()` reads the old graph view's bounds (`GetXBounds()`) before deleting
it and sets them on the new one after `ReloadGraphs()`. `gGraphView::SetXBounds()` emits
`XBoundsChanged`, so the date boxes, nights count and statistics row follow.

**Non-obvious:**
- The vertical scroll position is not kept: card and classic graph heights differ, so the same
  offset would land on another graph. The new page starts at the top.
- Same family as #451 (a light/dark switch reloading Overview), which was a different path.
- Checked: built on Windows (MSVC, Qt 6.12); the user confirmed by testing that the range is kept.
  Not checked: Linux, macOS.

---

## 2026-11-29 - Overview: light bar outlines dominated narrow bars in dark mode (GitLab #452)

**Files:** `oscar/Graphs/overviewbars.{h,cpp}`, `oscar/Graphs/gSummaryChart.cpp`,
`oscar/Graphs/gSessionTimesChart.cpp`, `oscar/tests/overviewbarstests.{h,cpp}`

**Symptom:** In dark mode, at ranges where each day's bar is only a few pixels wide (3 months on a
typical window), light lines between the bars outweighed the bars themselves.

**Root cause:** Modern look: `paintSegment()` outlines every bar 4 px or wider, in dark mode in the
0xD0 grey added in 9faebc5a. On a 4–5 px bar a one-pixel light line on each side is a large share
of the bar. Classic look: the outlines were drawn in `GraphTheme::ink(Qt::black)`, which is
near-white in dark mode, at fractional x positions with antialiasing on, so each line smeared
across two pixels.

**Fix:**
1. Modern: new `OverviewBars::outlineColour(bool dark, double barWidth)` fades the dark-mode
   outline from transparent at 4 px to full at 12 px (`kDarkOutlineFull`). Light mode and
   printing are unchanged.
2. Classic: new `paintClassicOutlines()` draws in `classicOutlineColour()` (black in light mode,
   the graph background in dark mode, so the lines read as seams) and snaps each rect to pixel
   centres (`snapToPixelCentres()`), so touching bars share one sharp line.

**Non-obvious:**
- The screenshots were the Modern look; the first attempt changed only the Classic path and made
  no visible difference. Check which look (`gGraphView::cardLook()`) is on screen first.
- At 1 month and 2 weeks the Modern bars are over 12 px wide, so the dark-mode outline there is
  as before.
- Checked: built on Windows (MSVC, Qt 6.12); the user confirmed the Modern and Classic looks by
  testing; three new unit tests, and all 65 suites pass (MSVC, Qt 6.12). Not checked: Linux,
  macOS.

---

## 2026-11-29 - Overview lost its zoom on a light/dark switch or a Daily day load (GitLab #451)

**Files:** `oscar/daily.cpp`, `oscar/overview.cpp` (comment only)

**Symptom:** Switching between the Light and Dark looks set Overview's dates back from a zoom or
typed dates to the range button's dates, often a much broader range. Loading a day on Daily did
the same.

**Root cause:** `Daily::set_BmiUI()` called `MainWindow::updateOverview()`, i.e.
`Overview::ReloadGraphs()`, and it runs on every day load (`Daily::Load()` → `set_WeightUI(0)` →
`set_BmiUI()`). The reload ends in `on_rangeCombo_activated(currentIndex)`, which sets the range
button's dates. Since `MainWindow::applyPageThemes()` reloads Daily's day for the new colours, a
light/dark switch triggered it too.

**Fix:** no Overview reload in `set_BmiUI()`. A weight edit still reloads Overview through its own
call in `on_weightSpinBox_editingFinished()`; the Feelings slider has its own call too.

**Non-obvious:**
- Present since early 2024 for Daily day loads; the light/dark path since the 2026-11-10 theme work.
- Overview does not need a reload to recolour: the charts map their colours at paint time.
- Found with temporary logging of every X-bounds set/reset and Overview reload: before the fix each
  switch logged `Overview::ReloadGraphs` then `on_rangeCombo_activated`; after it, neither.
- Checked: Windows, 1 month range, Light → Dark → Light by UI Automation (range kept, colours
  change); the user confirmed with their own zoom. Not checked: macOS, Linux.

---

## 2026-11-29 - Welcome page, Light look: green and gray trend arrows looked the same (GitLab #450)

**Files:** `oscar/uikit/theme.cpp`, `theme.h`, `metriccard.cpp`, `oscar/welcomepage.cpp`,
`oscar/tests/themetests.cpp`

**Symptom:** On the Welcome cards in the Light look, green "better" arrows could hardly be told
from gray "neither" arrows. Dark look fine.

**Root cause:** the light Good green (`#1b6b43`) and Neutral (text 38% towards the surface) are
almost exactly as bright, about 1.2:1; on a 3 px arrow stroke the hue doesn't show.

**Fix:** new role `NeutralMark` for neutral marks (trend arrows, the legend swatch): text 52%
towards the surface in the Light look (about 1.9:1 against Good, 3:1 against the comparison box),
plain Neutral in the Dark look. Neutral text and the Good green are unchanged (the green is the
Oximetry Wizard's value and is also used for text).

**Non-obvious:** Checked: new theme test; all suites pass; user confirmed by eye on Windows. Not
checked: macOS, Linux.

---

## 2026-11-29 - macOS Light look: accent-blue icons, outlines and chips barely visible (GitLab #449)

**Files:** `oscar/uikit/theme.cpp`, `theme.h`, `actiontile.cpp`, `commandbutton.cpp`,
`collapsiblecard.cpp`, `iconbutton.cpp`, `oscar/dailycalendar.cpp`, `daily.cpp`,
`dailytoolbar.cpp`, `overview.cpp`, `profileselectorstyle.cpp`, `sidebarstyle.cpp`,
`oscar/tests/themetests.cpp`

**Symptom:** On macOS in the Light look, the Welcome tile icons, the Profile page's button icons,
Daily's selected-day outline and Insights' accent chips were a pale blue that was hard to see.

**Root cause:** `Accent` is the palette's Highlight, which on macOS is the pale text-selection
blue (`#a5cdff`), in Light and Dark alike. Icons and outlines used it as it is (about 1.6:1 on
white); `AccentInk` was it darkened by 30% (about 2.7:1).

**Fix:** `AccentInk` keeps the usual darker / lighter shade where that reaches 4.5:1 against the
surface; otherwise it is the accent's own hue and saturation with the lightness moved until it
does (macOS: about `#0057c2`). All thin lines and icons that used `Accent` (tile and button icons
and hover borders, calendar outline, collapsible-card and icon-button focus/hover, Daily's tab
underline, Daily and Overview toolbar hover borders, profile and bookmark filter focus borders)
now use `AccentInk`; `Accent` stays the fill colour.

**Non-obvious:**
- A fixed OSCAR blue (the reporter's first suggestion) was not used: Windows and Linux users with
  a non-blue accent (purple, Mint's green) would get blue ink beside their own colour on fills.
- Lightness is moved in HSL, not with `QColor::darker()`: darker() lowers HSV value only, which
  turns the pale macOS blue grey-blue.
- Windows' default accent already passes, so `AccentInk` there is unchanged; icons and hover
  borders that used `Accent` are a shade darker.
- Checked: Windows build; new theme tests (Windows and purple accents unchanged; the macOS blue
  reaches 4.5:1 with its hue kept; a dim dark-mode accent is lightened); all 65 suites pass.
  Not checked: macOS, Linux, by eye on any platform.

---

## 2026-11-29 - Leftover in-place Profile.xml handling; deleted last profile could come back (GitLab #448)

**Files:** `oscar/SleepLib/profiles.cpp`, `oscar/tests/profilescantests.cpp`

**Symptom:** None reported. `Profiles::Scan()` fell back to loading every folder under
`Profiles` when the database had no profiles. That path was how early 2.x used a 1.x profile
in place (then `Profile::Save()` deleted the 1.x `Profile.xml`). Since #201 it could only load
leftovers: if deleting the last profile removed its row but not its folder, the profile came
back on the next start.

**Root cause:** Code from the early SQLite design, which updated 1.x data in place instead of
importing it into a new database; #201 made the in-place route unreachable.

**Fix:** `Scan()` loads only profiles listed in the database. The constructor's `Profile.xml`
branch stays (it keeps an import source's 1.x preferences from being replaced by a database
row of the same name), and so does the removal of a stray `Profile.xml` in `Save()`; both now
say what they are for.

---

## 2026-11-29 - Legacy clockDrift migrated again after a crash or kill (GitLab #441, MR !99)

**Files:** `oscar/SleepLib/profiles.cpp`, `profiles.h`, `oscar/tests/clockdriftmigrationtests.cpp`

**Symptom:** For a profile carrying a 1.x `ClockDrift` offset, every start that did not end
with a normal close added another open-ended `offset` row to `device_time_corrections`, so all
session times moved by one more offset each time.

**Root cause:** The migration in `Profile::LoadMachineData()` wrote the correction row at once
but reset `ClockDrift` only in memory; the preference reached the database at
`Profile::Save()` on close. After a crash or kill the next start read the old value again.

**Fix:** The migration (moved unchanged into `Profile::migrateLegacyClockDrift()`) saves
`ClockDrift = 0` to the database, category `"profile"`, right after the row is created.
Profiles already holding duplicate rows are not cleaned up. Contributed MR, reviewed and
tested on Windows (MSVC, Qt 6.12).

---

## 2026-11-29 - Daily: Time at Pressure graph had no Y-axis tooltip (GitLab #446)

**Files:** `oscar/Graphs/gFlagsLine.cpp`, `gFlagsLine.h`, `oscar/daily.cpp`

**Symptom:** Hovering over the Y-axis of most Daily graphs explains the graph and its unit;
on Time at Pressure nothing appeared, and its unlabelled axis (minutes) was not obvious.

**Root cause:** That graph draws its own Y-axis labels, so its left margin is a `gLabelArea`,
which only forwards mouse moves to `MinutesAtPressure` (a redraw, no tooltip). Its units
text was also just the title, so there was nothing to show.

**Fix:** `gLabelArea` takes an opt-in flag to show the graph's units text as a tooltip, like
`gYAxis` but without the double-click scaling hint (that axis has no scaling modes); only
Time at Pressure sets it, so the Event Flags margin is unchanged. The graph's units text now
follows `channelInfo()`'s layout (name, description, "(Minutes)"), so the Modern card header
shows "Minutes" next to the title.

---

## 2026-11-28 - Legacy BMC: nights without waveform had no pressure graph and sat at the wrong time (GitLab #445)

**Files:** `oscar/SleepLib/loader_plugins/bmcDataParsing.cpp`, `bmcDataParsing.h`, `bmc_loader.cpp`

**Symptom:** On a G2S A20 card, one night showed only event flags, while PAP-Link showed a
pressure graph for it. The card has no waveform packets for that night at all (the device's
session counter shows none was written), only its USR record. The night was placed from its
first event (03:33) for the USR duration, instead of at mask-on (22:51 to 04:48). Every night
older than the waveform ring was imported the same way, and nights without events started at
noon.

**Root cause:** The USR historic record's trend arrays were read into `DataMessages16/32` and
never used. Type 0x81 is a run-length pressure trend (half cmH2O, minutes from noon) that
matches the waveform pressure on 95-99.8% of minutes on seven cards and five models; on
bilevel it is the EPAP.

**Fix:** `ReadHistoricSession()` decodes 0x81 (and 0x86 leak) into `BmcUsrSession`.
`BmcBuildTrendSessions()` turns a night without waveform into one session per stretch of use,
with a pressure reading per minute (EPAP only on bilevel). Events go to the session holding
them or the nearest one, widened to fit. Without a trend the old fallback stays. The leak
trend is not imported: it reads 15-25% above the waveform leak on every model. The shared
no-waveform path in `setSessionWaveforms()` now creates pressure lists on first use and uses
the snapshot gain constant (0.01, equal to the G3X gain). No loader version change, so nights
already imported change only when re-imported.

---

## 2026-11-28 - Overview pressure graph: TriLevel EEPAP slices used the CPAP Pressure calc (GitLab #444)

**Files:** `oscar/Graphs/gPressureChart.cpp`, `gPressureChart.h`

**Symptom (from reading the code; no TriLevel data available):** On Löwenstein TriLevel days
(`MODE_TRILEVEL_AUTO_VARIABLE_PDIFF`, BiSoft = TriLevel), the EEPAPLo, EEPAP median and EEPAP 95%
segments were drawn in the CPAP Pressure colour, fed a bogus "CPAP min/mid/max" group in the
header text, and were described as "Highest pressure" in the details popup.

**Root cause:** The constructor never registered calc items for those three code/type pairs.
`getCalc()` used `m_calcs[code][type]`, which on a non-const `QHash` silently inserts index 0
(the CPAP Pressure setting item), so the slices shared that item.

**Fix:** Registered `CPAP_EEPAPLo`/`ST_SETMAX` and `CPAP_EEPAP`/`ST_MID`, `ST_90P`; the header
shows an EEPAPLo group like EPAPLo. `getCalc()` now uses `value()` and logs a warning for an
unregistered pair instead of silently borrowing item 0. All other pairs used by `populate()`
and `afterDraw()` were checked and are registered.

---

## 2026-11-28 - Overview pressure graph: APAP bar topped by max pressure setting (GitLab #443)

**File:** `oscar/Graphs/gPressureChart.cpp`

**Symptom:** On the Overview Pressure graph, APAP bars ended at the device's max pressure setting,
leaving an empty segment above the 95% pressure and scaling the Y axis to the setting. No other
auto mode shows its ceiling setting.

**Root cause:** The setting slice dates back to SleepyHead. #104 replaced the bilevel/ASV ceiling
settings (`addSlice(CPAP_IPAPHi)`) with the observed peak, but APAP uses `CPAP_PressureMax`, so
it was not covered.

**Fix:** The APAP bar is now min setting -> median -> percentile; the `CPAP_PressureMax` slice and
its calc item are removed, and the header text reads "APAP min/med/95". The max setting is still
shown in the tooltip and details popup via `Day::getPressureSettings()`. On summary-only days the
APAP bar is now just the min setting.

---

## 2026-11-26 - Renaming the open profile restarted OSCAR (GitLab #185)

**Files:** `oscar/SleepLib/profiles.cpp/.h` (`Profiles::Rename()`, `Profile::setFolder()`, new),
`oscar/newprofile.cpp`, `oscar/mainwindow.cpp/.h` (`profileRenamed()`, new),
`oscar/profileselector.cpp/.h` (`selectRow()`, new), `oscar/tests/profilerenametests.cpp/.h` (new),
`oscar/oscar.pro`

**Symptom:** Changing the user name of the open profile in Edit Profile closed and restarted OSCAR.

**Root cause:** The restart was a way around stale state, and there was little of it. Device data
paths and database lookups are built from `Profile::user->userName()` on each use. Only the stored
folder path (`p_path`, `p_filename`), the key in `Profiles::profiles`, the `profiles` row and the
"last used profile" setting hold the name.

**Fix:** `Profiles::Rename()` renames the folder, updates the row (putting the folder back if that
fails), then the user name, the stored path, the map key and the setting. `NewProfile` calls it for
open and closed profiles alike, before its one `Save()`. `MainWindow::profileRenamed()` updates the
title bar and the profile list. No restart, no close and reopen.

**Also fixed (found by reading the code while doing this, not reproduced first):**
- Renaming a profile that was *not* open left its `Profile` object with the old user name and
  folder. Opening it later in the same run looked the old name up, found no row, and
  `LoadMachineData()` created a second `profiles` row under the old name; settings were then saved
  to that row and data paths pointed at the folder that no longer existed.
- File > Edit Profile did not tell the dialog which profile it was editing, so a changed user name
  there created a new, empty profile and made it the current one behind the open pages.
  `NewProfile::edit()` now records the name, and both entry points rename.
- The dialog set the "last used profile" setting to whichever profile was edited, open or not. Only
  a new profile sets it now.
- Answering No to "Accept and save this information?" put the old user name back in the field.

**Non-obvious:**
- A rename that differs only in letter case is refused as "already in use" on a file system that
  ignores case (the new folder name "exists"). Unchanged.
- On Windows the folder rename fails while another program has a file in the profile folder open.
  Nothing is changed then and the dialog stays on the name page.
- The `UserName` value in `profile_preferences` is written by the `Save()` that follows the rename.

---

## 2026-11-25 - A Flag Type change in Preferences > Events was lost at restart (GitLab #430)

**Files:** `oscar/SleepLib/channel_overrides.cpp/.h`, `oscar/SleepLib/schema.cpp/.h`,
`oscar/SleepLib/channel_store.cpp`, `oscar/database/channel_repository.cpp`,
`oscar/database/database_schema.cpp`, `oscar/preferencesdialog.cpp/.h`

**Symptom:** Changing an event's Flag Type (Flag, Minor Flag, Span) worked until OSCAR was closed,
then was gone. Until then it also stayed in effect for any other profile opened in the same run.

**Root cause:** The type was applied to the channel in memory only. Up to schema v19 it was written
to `channels.type` but never read back; OSCAR 1.x did not store it at all. Nothing reset it when a
profile was loaded.

**Fix:** The Flag Type is one more per-profile override: a `type` column in
`profile_channel_overrides` (added to schema v20 itself, which had not been distributed), read
through `COALESCE` in the `channels` view. `Channel::resetToDefaults()` now restores the code's type,
so loading a profile starts from it. Preferences marks a changed Flag Type as customized and Reset
Channel puts it back.

**Non-obvious:**
- Only FLAG, MINOR_FLAG and SPAN channels can have the override, and only to another of the three;
  any other stored number is ignored.
- The `type` stored by older builds is not converted: it was never in effect.
- Which fields a channel may override now goes by the code's type (`ChannelOverrides::codeType()`),
  not the live type.
- A database already upgraded to v20 by a build from before this change has no `type` column and
  fails to load or save overrides. Only development databases are affected; add the column and
  recreate the view by hand, or go back to the pre-upgrade copy.

---

## 2026-11-25 - Channel edits in Preferences were written only when the profile closed (GitLab #431)

**Files:** `oscar/preferencesdialog.cpp`

**Symptom:** A channel name, label, colour, threshold or tick changed in Preferences > Events or
Waveforms took effect on screen at once, but a backup made afterwards and the `channels` view read by
external scripts still held the old values until the profile was closed or OSCAR exited.

**Root cause:** `PreferencesDialog::Save()` applied the edits to the channels in memory only.
`Profile::saveChannels()` was called from `MainWindow::CloseProfile()` and when another profile is
created, nowhere else.

**Fix:** `PreferencesDialog::Save()` calls `Profile::saveChannels()` after applying the edits.

**Non-obvious:**
- The two "Reset Defaults" buttons still act on the channels in memory at once and are still written
  only when Preferences is accepted or the profile closes; Cancel after a confirmed reset does not
  undo it. Unchanged by this fix.

---

## 2026-11-25 - Existing profiles kept old channel names, colours and thresholds (GitLab #418)

**Files:** `oscar/database/database_schema.cpp/.h`, `oscar/database/channel_repository.cpp/.h`,
`oscar/SleepLib/channel_store.cpp/.h`, `oscar/SleepLib/channel_overrides.cpp/.h`,
`oscar/SleepLib/shipped_channel_names.cpp/.h`, `oscar/docs/shipped_channel_names.txt`,
`oscar/SleepLib/profiles.cpp`, `oscar/SleepLib/schema.cpp`, `oscar/database/backup/profile_backup.cpp`,
`oscar/database/backup/profile_restore.cpp`, `oscar/profileimporter.cpp`, `oscar/preferencesdialog.cpp/.ui`,
`Tools/gen_shipped_channel_names.py`

**Symptom:** After a translation or a correction of a channel name in the source, existing profiles
went on showing the old name (and, in another language, the old translation). Old default colours and
thresholds stayed too, while a new profile got the corrected values.

**Root cause:** Every profile stored a full copy of every channel's names, colours and thresholds
(about 307 rows per profile) with no record of which values the user had changed. On load the stored
copy replaced the program's values, so a default corrected in code never reached a profile that
already had its copy.

**Fix:** Schema v20 stores the defaults once and only what a profile changed. `channel_defaults` is
rewritten from code at every start; `profile_channel_overrides` holds a row per customized channel;
`channels` is now a view over the two (same columns as before, plus `is_customized`), so SQL that
reads it keeps working. The v19 `channels` rows are parked in `channels_legacy` by the migration and
converted at startup for every profile: a value equal to today's default is dropped, a name OSCAR has
shipped before in any language (`shipped_channel_names.txt`) is dropped, and anything else is kept as
an override. Backup writes the overrides; backups from schema 12 to 19 still restore, through the same
conversion. Preferences marks customized channels and can reset a single channel.

**Non-obvious:**
- Not changed: the Device Settings Changes cache (#258); the single colour per channel (threshold
  colours are still not editable). A Flag Type change in Preferences > Events was left out here
  and added to v20 afterwards (#430, above).
- Four thresholds are driven by profile preferences and are never overrides (`CPAP_Leak` upper,
  `OXI_Pulse` lower and upper, `OXI_SPO2` lower). The `channels` view shows the code default for
  them; the real value is in `profile_preferences`.
- A default colour or threshold that changed in code between the saving build and v20 cannot be told
  from a user's choice and is kept as an override. Preferences can reset it.
- Schema reference updated in `Notes/Database/DATABASE_SCHEMA_REFERENCE.md`; the ER diagram still
  shows the old `channels` table and needs regenerating.
- Found in the final review: with Git's `core.autocrlf=true` a checkout can give the names list CRLF line
  ends; the loader kept the CR on every name, and the conversion would have kept every old default as
  a rename. The loader now drops a trailing CR, `.gitattributes` pins the file to `eol=lf`, and the
  conversion refuses to run (rows stay parked) unless the list passes a size-and-sentinel check.

---

## 2026-11-24 - Overview Pressure details popup had a too-tall title bar

**Files:** `oscar/overviewdetailspopup.cpp`

**Symptom:** On the Overview page, the Details popup for the Pressure chart had a taller title bar
than the popups of the other charts.

**Root cause:** The popup sized itself with `adjustSize()`, which for a child widget takes
`sizeHint()`. Word-wrapped labels give a size hint for a width of their own choosing, not the
popup's fixed 300 px, so long wrapped text overstated the height. The Pressure chart's subtitle
(the pressure settings) and notes are the longest, so only its popup got spare height, and the
header widget (Preferred vertical policy) took a share of it.

**Fix:** The popup's height is now `totalHeightForWidth(300)` of its layout, and the header has a
Fixed vertical size policy so spare height can never go to it.

---

## 2026-11-24 - Profiles screen showed the wrong device when two share a loader (GitLab #344)

**Files:** `oscar/mainwindow.cpp`, `oscar/SleepLib/machine.cpp/.h`

**Symptom:** After importing a new device of the same brand (e.g. an AirSense 11 replacing an
AirSense 10), the Profiles screen could keep showing the old model.

**Root cause:** `importCPAP()` and `importNonCPAPFiles()` stamped `last_imported` on every device of
the import's loader, not just the ones that received sessions. All devices of that brand got the
same time, and the selector's tie went to whichever model `findByProfile()` sorted first.

**Fix:** `Machine` counts the new sessions `AddSession()` accepts (`sessionsAddedCount()`, atomic,
database loads excluded). Both import paths snapshot the counts before `Open()` and stamp only devices
whose count went up. This covers loaders that call `AddSession()` directly as well as ImportContext.

**Non-obvious:**
- Existing databases keep their tied stamps until the next import of the right device.

---

## 2026-11-24 - Day::count warned about fractional counts on ResMed summary-only days (GitLab #236)

**Files:** `oscar/SleepLib/day.cpp/.h`

**Symptom:** The debug log filled with lines such as `Day::count for code 4099 returning 2.785`
while daily summaries were calculated, mostly during imports and migrations.

**Root cause:** ResMed STR-only sessions get estimated counts (`index x hours` in
`StoreSummaryStatistics()`), which are fractional by design. `Day::count()` warned whenever the day
total was not a whole number, so every such day produced a warning.

**Fix:** The check now runs per session and skips summary-only sessions. A fractional count from a
session with detail data still logs, with the session id.

**Non-obvious:**
- The storage question raised in the issue was settled by #287: every INTEGER count column is
  written with `qRound()`, and `session_channels.cph` keeps the exact rate.
- The fractional value is still returned, so AHI on summary-only days matches the machine's STR value.

---

## 2026-11-24 - A data folder holding OSCAR 1.x data got a new empty oscar.db, no migration offer (GitLab #201)

**Files:** `oscar/main.cpp`, `oscar/datafolderdialog.cpp/.h`

**Symptom:** When the recorded data folder, or a `--datadir` folder, held OSCAR 1.x data and no
`oscar.db`, OSCAR opened it as it was: an empty `oscar.db` appeared among the 1.x files and the
migration offer never came, because it only fires for an empty folder.

**Root cause:** The startup check classified the folder but only acted on `Other` (database missing,
#316). `Oscar1` fell through to the "folder already exists" path.

**Fix:** An `Oscar1` folder now leads to a new "OSCAR 1.x Data Folder" dialog: Create an OSCAR 2 data
folder (the new, empty folder then gets the migration offer), Find an existing one, or Exit without
changing settings. Batch mode logs a critical error and exits with code 1.

**Non-obvious:**
- The first-run path the issue described was already closed: the create dialog rejects 1.x and
  non-empty folders. The gap that remained was a recorded or `--datadir` folder.
- File ▸ Database ▸ Open already refused 1.x folders (`mainwindow.cpp`).

---

## 2026-11-24 - F&P ICON humidifier setting was written to channel 0 (GitLab #264)

**Files:** `oscar/SleepLib/loader_plugins/icon_loader.cpp/.h`

**Symptom:** ICON sessions never showed a humidifier setting.

**Root cause:** `OpenSummary()` stored it in `CPAP_HumidSetting`, which `schema.cpp` resolves through
`schema::channel["HumidSet"]`. No channel of that name is registered, so the lookup returns the empty
channel (id 0) and the value went nowhere useful.

**Fix:** The ICON loader now has an `initChannels()` that registers `FPIcon_HumidSetting` (0xe600,
INTEGER, label "Humidity Level" as in #263), and the summary parser writes to it. No options are named
because the meaning of the raw values is not documented.

**Non-obvious:**
- `CPAP_HumidSetting` is still defined and still resolves to id 0; nothing else writes to it.
- Existing ICON sessions get the setting only after a re-import; `fpicon_data_version` was not bumped.
- Not tested against ICON data: no sample card is available.

---

## 2026-11-24 - Build fixes for MinGW and Linux-to-Windows cross-compiling (MR !67)

**Files:** `oscar/Graphs/gSummaryChart.cpp`, `oscar/daily.cpp`,
`oscar/SleepLib/loader_plugins/vrem_loader.cpp`, `oscar/oscar.pro`

**Symptom:** Some MinGW toolchains failed on an ambiguous `abs()` and on a libstdc++ "redeclared
with different access" error in `vrem_loader.cpp`. A Linux host cross-compiling for Windows ran
`cmd`, `xcopy` and `python` from `oscar.pro` and used a `lrelease.exe` path that does not exist.

**Root cause:** Bare `abs()` on a `double` collides with MinGW's non-standard `<math.h>` overload.
`vrem_loader.cpp` included `<regex>` (unused) after Qt's headers. `oscar.pro` used `win32`, which
tests the *target*, for commands that depend on the *build host*.

**Fix:** `std::abs`; the unused standard headers dropped from `vrem_loader.cpp` (only `<vector>`
stays); host-dependent blocks test `equals(QMAKE_HOST.os, Windows)`; `lrelease` is found with
`qtPrepareTool(LRELEASE, lrelease, , system)`.

**Non-obvious:**
- `qtPrepareTool` without the `system` argument quotes the path for make. On a MinGW kit with
  Git's `sh.exe` on PATH that is sh-style single quotes, which `system()` (run through cmd)
  rejects, so qmake aborted with "Failed to run". `LRELEASE` is only used in `system()`.
- Target-only `win32` blocks (DEFINES, LIBS) stay as they are.

---

## 2026-11-24 - Device properties were stored only when the device was first created (GitLab #420)

**Files:** `oscar/SleepLib/machine.cpp/.h` (`Machine::storeProperties()`, new; `mergeProperties()`, new;
`setInfo()`, `SaveToDatabase()`), `oscar/SleepLib/profiles.cpp` (`storeMachinesToDatabase()`,
`loadMachinesFromDatabase()`), `oscar/database/machine_repository.cpp/.h` (`updateProperties()`, new),
`oscar/tests/machinepropertiestests.cpp/.h` (new), `oscar/oscar.pro`

**Symptom:** A device's `properties` (firmware version, model codes) in the `machines` table never
changed after the row was created, and rows created by `Machine::SaveToDatabase()` held only
`{"capabilities":N}`. No user-visible effect is known: loaders read these values from the card.

**Root cause:** Four gaps. `MachineRepository::update()` has no `properties` column; `setInfo()` did
not look at properties; `SaveToDatabase()` wrote only the capabilities when creating a row; and
`Profile::storeMachinesToDatabase()` skipped every device that already had a row. ResMed and
Intellipap also write `info.properties` directly, so a `setInfo()` hook alone would miss them.

**Fix:** `Machine::storeProperties()` reads the stored JSON, merges the in-memory set into it and
writes it with the new `updateProperties()` only if something changed. It runs from `setInfo()` when
properties change, from both branches of `SaveToDatabase()` (a new row now gets capabilities plus the
loader's set), and from `storeMachinesToDatabase()` for devices that already have a row, which runs
after every import. Stored keys the loader does not supply (`capabilities`, and `timeoffsets` /
`purgedate` from OSCAR 1.x) are kept.

**Non-obvious:**
- `update()` was deliberately left without `properties`: several callers build a `MachineData` from
  scratch or from a stale read, and would empty or overwrite the column.
- Loading used `QJsonValue::toString()`, which gives `""` for a number, so `capabilities` came back
  empty in memory. Writing would then have replaced it with `""`. Loading now goes through
  `toVariant()`, and the merge compares as text so a stored number is left as a number.
- A stored value that is not a JSON object is left untouched rather than replaced.

---

## 2026-11-24 - BMC G3X: leak read from the wrong bytes on G3-2.12 firmware, and 60% high on all G3 (GitLab #403)

**Files:** `oscar/SleepLib/loader_plugins/bmcG3xDataParsing.cpp` (`BmcG3xPacketLeakTenths()`, new;
`G3xLeakScaleTenthsPerRawUnit()`; `ResolveLeakFieldOffset()` removed), `bmcG3xDataParsing.h`,
`bmcg3x_loader.h` (comment), `oscar/tests/bmcg3xleaktests.cpp/.h` (new), `oscar/oscar.pro`

**Symptom:** On a G3 B20A with firmware G3-2.12.55.05 the leak graph sat at a flat 15.7 L/min, whatever
the mask did, with spikes of up to 418 L/min at every apnea, and some 180 false large-leak flags a
night. On other G3 devices leak read about 60% higher than the device's own figures.

**Root cause:** Two defects.
- For any `G3-2.` firmware other than 2.11, leak was read as a `uint16` at `0x568`. Those two bytes are
  the last byte of one 5-byte array and the first byte of the next, an event counter. The rule came
  from one card whose real leak field was almost always zero.
- The G3 scale was 0.16 L/min per raw unit, from a comparison on one card. The device's own nightly
  statistics, which PAP-Link displays, give 0.10.

**Fix:** Leak is read from `0x52A` on every firmware, at 0.10. The choice between two fields, and the
packet sampling behind it, are removed. Checked on seven nights of a G3 B20A (G3-2.12.55.05) and about
40 of a G3 A20 (G3-2.11.03.12). Three imported nights read mean / median / 95% of 48.1 / 50.1 / 102.6,
3.1 / 2.0 / 9.9 and 9.4 / 6.7 / 19.8 L/min, against the device's 47.4 / 50.0 / 100.0, 2.7 / 2.0 / 9.0 and
8.7 / 6.0 / 19.0. They have 5, 7 and 15 large-leak spans.

**Non-obvious:**
- Leak drops by about 37% for every G3 user, and the large-leak time with it. E5 and P5 are unchanged.
- A leak field that is mostly zero is a well-sealed mask, not a dead field: one G3 A20 night with 0.9%
  non-zero packets has a device-reported mean of 0.2 L/min. A field that is all zero still yields no
  leak channel (`BmcLoader::setSessionWaveforms()`).
- The card behind the old rule (internal build G3-2.SC.74.03) was not available to re-check.
- OSCAR's figures run slightly above the device's, which leaves the first and last seconds of a session
  out of its statistics.
- `OSCAR_BMC_G3X_LEAK_SCALE` still overrides the scale, and is now read once per run.
- Nights already imported keep the old values until they are re-imported. No loader data version was
  changed.

---

## 2026-11-24 - BMC G3X: Manual P showed the Treat P value (GitLab #421)

**Files:** `oscar/SleepLib/loader_plugins/bmcG3xDataParsing.cpp` (`BmcG3xData::DecodeTsBlock()`),
`oscar/tests/bmcg3xsettingstests.cpp/.h`

**Symptom:** For a G3X device in CPAP mode, Daily's Device Settings listed the same pressure three
times: Pressure, Treat P and Manual P. PAP-Link shows Treat P and Manual P as separate settings
(11.0 and 0.0 on one night checked).

**Root cause:** The location of Manual P in the settings block was not known, and the decoder set it
from the Treat P field (`0x0A`).

**Fix:** Manual P is read from its own field, `0x0C`. The field is zero on every card examined, so it
was found by changing it: on a copy of a CPAP night with 9.00 stored there and the block checksum
recomputed, PAP-Link shows Manual P 9.0 and Treat P unchanged. Importing that copy stores Manual P 9.0;
importing the original stores 0.0.

**Non-obvious:**
- Pressure and Treat P still show the same value. They are the same setting under OSCAR's standard
  label and the vendor's; whether to show both is left open on the issue.
- A night whose index record has no settings block still gets Manual P from the inferred pressure
  (`ReadDateSession()`, two places). No such night is in the samples.
- Nights already imported keep the old value until they are re-imported. No loader data version was
  changed.

---

## 2026-11-23 - BMC: importing a formatted card replaced a stored waveform night with an events-only one (GitLab #419, item 4)

**Files:** `oscar/SleepLib/loader_plugins/bmc_loader.cpp` (`BmcPlanNightReplacement()`, new, and
`BmcLoaderTask::run()`), `bmc_loader.h`, `oscar/tests/bmcnightreplacementtests.cpp/.h` (new), `oscar/oscar.pro`

**Symptom:** After the SD card was formatted, the device wrote its recent nights back to the new card
from its own memory, without waveform. Importing that card replaced the last imported night, which was
stored with waveform and oximetry, by a session holding events only. The graphs of that night were gone.

**Root cause:** An import re-reads the last imported day (and any day from a purge date onwards) and
replaces what is stored for those hours. `BmcLoaderTask::run()` did so without looking at what either
side held.

**Fix:** When none of the night's sessions on the card has waveform, stored sessions that do have
waveform are kept, and the card's sessions that overlap them are not imported. A session on the card
that overlaps none of them is still imported. A night that arrives with waveform replaces the stored
one exactly as before. Checked with two cards made from a sample: the night with waveform, then the
same night with its waveform range zeroed in the index. Before the fix the 7.78 hour session with
1,401,400 flow samples became one with none; after it the session is unchanged.

**Non-obvious:**
- `BmcLoaderTask` is shared, so the rule applies to legacy BMC cards as well as G3X.
- "Has waveform" is a stored flow sample count above zero, the same test as `BmcStoredNights()`.
- The stored sessions are found in memory (`Machine::sessionlist`). A database row with no session in
  memory cannot be judged and is handled as before.
- Limitation: if the stored session was imported while it was still being recorded, and the card's
  events-only copy holds the whole session, the copy overlaps the stored one and is left out, so the
  part recorded after that import is not added.
- The decision is written to the debug log; the user is not told.

---

## 2026-11-23 - BMC G3X: pressure statistics too low on a night without waveform (GitLab #419, item 6.1)

**Files:** `oscar/SleepLib/loader_plugins/bmcG3xDataParsing.cpp` (`BmcG3xHoldLastPressureToEnd()`, new, called
from `ReadDateSession()`), `bmcG3xDataParsing.h`, `oscar/tests/bmcg3xpressuretests.cpp/.h` (renamed from
`bmcg3xwaveformtests`), `oscar/oscar.pro`

**Symptom:** A 7.1 hour CPAP night at 7.00 cmH2O, imported from events only, showed Pressure average
5.30, median 5.27 and 95% 6.47. PAP-Link shows 6.9, 7.0 and 7.0.

**Root cause:** Without waveform, the pressure channel is built from the event stream's pressure records
(type `0x42`), and the device writes one only when the pressure changes. All nine records of that night
fall inside the 15 minute ramp. The statistics weight each value by the time until the next one, so the
last value, held for the remaining 6.9 hours, had no weight.

**Fix:** The last pressure record of such a session is repeated one second before the session ends.
The night now reads average 6.94, median 7.0, 95% 7.0, maximum 7.0.

**Non-obvious:**
- Only sessions built from the event stream's start/stop markers are affected. The session made when a
  night has no markers already had a start and an end record. Nights with waveform take their pressure
  from the packets, a code path this change does not touch.
- The stored `avg` column is the plain mean of the samples (5.78 here) and stays low by nature; the
  time-weighted `wavg` is the one that matches PAP-Link.
- Nights already imported keep the old values until they are re-imported. No loader data version was
  changed.

---

## 2026-11-23 - BMC G3X: Mask Pressure maximum of 40.00 and Pressure minimum of 0.08 cmH2O (GitLab #419, items 3 and 6.2)

**Files:** `oscar/SleepLib/loader_plugins/bmcG3xDataParsing.cpp` (`BmcG3xPressureWaveToHundredths()`,
`BmcG3xPacketPressureHundredths()`, both new, and their callers), `bmcG3xDataParsing.h`,
`oscar/tests/bmcg3xpressuretests.cpp/.h` (new; first committed as `bmcg3xwaveformtests`), `oscar/oscar.pro`

**Symptom:** Some sessions showed a Mask Pressure maximum of exactly 40.00 cmH2O, which flattened the
graph. Some showed a Pressure / IPAP minimum of 0.08 and an EPAP minimum of 0.12 cmH2O.

**Root cause:** Two separate defects in how a waveform packet is read.
- The pressure wave at `0x380` is signed, and reads slightly below zero while the machine starts or
  the mask is off (-0.01 to -1.25 cmH2O on a G3 B20A). It was read as unsigned, so those samples were
  65535 downwards and were limited to the 40.00 ceiling.
- A packet's pressure normally comes from its trend fields (`0x76C` / `0x76E`). When they are zero, the
  packet kept the fallback pressure in the legacy half-cmH2O unit while the channel is stored in
  hundredths, so 4.00 cmH2O was stored as 8 and shown as 0.08. On the sample card this is one packet,
  the first of a session.

**Fix:** The pressure wave is read as signed and limited to 0..40.00 cmH2O. The fallback pressure is
stored in hundredths. Importing the sample card gives Mask Pressure maxima of 6.15 to 16.36 and a
Pressure minimum of 4.0 on every session.

**Non-obvious:**
- The report attributed the 0.08 to an implausible value in the trend fields and proposed a range
  check. The card has no such value: every packet's trend is either zero or at least 4.00 cmH2O. No
  range check was added.
- The same unit correction already existed for the single packet made when a night has no waveform
  packets at all (`ReadDateSession()`, "Override the half-cmH2O values"); the per-packet path lacked it.
- Nights already imported keep the old values until they are re-imported. No loader data version was
  changed.

---

## 2026-11-23 - BMC G3X: AutoS pressure support shown as 0.0 on the G3 B20A, and heated tube level always Off (GitLab #419, items 1 and 2)

**Files:** `oscar/SleepLib/loader_plugins/bmcG3xDataParsing.cpp` (`BmcG3xData::DecodeTsBlock()`),
`bmcG3xDataParsing.h`, `oscar/tests/bmcg3xsettingstests.cpp/.h` (new), `oscar/oscar.pro`

**Symptom:** On a G3 B20A in AutoS mode, Daily's Device Settings showed PS 0.0 and Min IPAP equal to
Min EPAP, and Statistics listed "PS 0.0 over 7.0-20.0". Every night with a heated tube showed Heated
Tube Level "Off".

**Root cause:** Two fields of the per-night settings block were not read.
- AutoS firmware stores either pressure support or minimum IPAP and leaves the other field zero. The
  decoder knew only the PS field (`0x2A`), which the E5 B25A Plus fills. The G3 B20A fills minimum
  IPAP (`0x14`) instead.
- The heated tube level (`0x88`) and its Auto flag (`0x8A` bit 3) were never read on G3X, so the
  published value was the struct default.

**Fix:** PS is taken from `0x2A` when it is non-zero; otherwise minimum IPAP is taken from `0x14`
when it lies within Min EPAP..Max IPAP, and PS is the difference. The heated tube level is read from
`0x88` (0–5), or is "Auto" when flags bit 3 is set. All of it was checked against PAP-Link: two nights
of a G3 B20A card (Min IPAP 9.0, heated tube 3 and 4) and two nights of a G3 A20 card (heated tube
Auto). Batch imports of a G3 B20A and a G3 A20 card store the same values.

**Non-obvious:**
- Nights already imported keep the old values. No loader data version was changed, so they are
  corrected only by a rebuild from backup or a purge and re-import.
- With the Auto flag set the stored level is not what the device reports: PAP-Link shows "Auto" on a
  night that stores 3 and on one that stores 5. See `Notes/Formats/BMC/G3X/BMC_G3X_SET_FORMAT.md`.
- The other items of #419 are not part of this fix.

---

## 2026-11-20 - BMC card backup recopied the whole card on every import and kept only the last card (GitLab #380)

**Files:** `oscar/SleepLib/card_archive.cpp/.h` (new), `oscar/SleepLib/loader_plugins/bmc_archive.cpp/.h`
(new), `bmcDataParsing.cpp/.h`, `bmcG3xDataParsing.cpp/.h`, `bmc_loader.cpp/.h`, `bmcg3x_loader.cpp/.h`,
`oscar/SleepLib/machine_loader.h`, `oscar/mainwindow.cpp`, `oscar/SleepLib/profiles.cpp`

**Symptom:** Every import of a BMC or BMC G3X card spent most of its time on "Creating data backup...",
even when one night was new. "Rebuild from backup" restored waveforms only for the nights still on the
card at the last import (about two months); every earlier night came back as events only.

**Root cause:** Both loaders deleted the Backup folder and copied the whole card on each import. BMC keeps
waveforms in a fixed set of ring files that the device overwrites, so the copy was up to 4 GB each time
and could never hold more than one ring's worth of nights.

**Fix:** The Backup folder is now a night archive. Each night's waveform packets are stored once as a
gzipped segment (`Backup/Segments/`), with a manifest (`archive.json`) and the card's small index files.
An import stores only nights the archive does not hold; a rebuild reads the index files and takes each
night from its segment. Measured on sample cards: an unchanged card imports in 4–6 s, the backup of a
3.9 GB G3X card is 1.39 GB, and a fresh data folder importing only the Backup folder gets identical
sessions. The design, the rules and the measurements are in
`Notes/Design/2026-11-19-ring-buffer-backup-archive-design.md`.

**Non-obvious:**
- The Backup folder is no longer a card image, so the vendor program cannot open it.
- A backup left by an earlier version (a full card copy) is converted on the first import, in place. When
  all its nights are stored the manifest gets `"converted": true`, and only then are its ring files
  deleted. Ring files without that flag mean "conversion not finished", and such a folder is read as a
  card. A ring file that cannot be read during the conversion counts as a failure, not as an empty
  night, so the copy is kept.
- Nights whose waveform was overwritten on the card before the archive existed are in the database and
  nowhere else. A rebuild loses their graphs. The rebuild confirmation now says how many nights and
  which dates, and the upgrade prompt says from which date the backup holds detailed data.
- A damaged segment is reported after a rebuild and moved to `Segments/Damaged/`, not deleted. To get
  that night's graphs back, import a card that still holds it and then rebuild again: an import only
  re-reads the newest day. A segment that merely could not be opened is left where it is.
- If the backup step fails, the user is told (outside batch mode), since the card keeps overwriting its
  oldest nights. Ring files of an old copy that cannot be read as a card are moved to
  `Backup/Unconverted/`.
- No loader data version changed. `kBmcLegacyCaptureRule` and `kBmcG3xCaptureRule` are separate: raise one
  when the logic that decides which packets belong to a night changes, so archived nights are captured
  again from cards that still hold them.
- "This night has waveform" is a stored flow sample count above zero. An events-only legacy BMC session
  still has a flow summary row, with a count of zero, so `Day::channelHasData(CPAP_FlowRate)` is true
  for it.
- Not checked in the running application: Cancel during the backup step (unit tests only). No pair of
  images from one legacy device at different dates was available.

---

## 2026-11-20 - gCompress() wrote an invalid gzip checksum for binary data (GitLab #407, found during #380)

**Files:** `oscar/SleepLib/common.cpp` (`CRC32()`)

**Symptom:** None in released builds: nothing called `gCompress()`. As soon as the night archive stored
binary waveform packets with it, `gUncompress()` returned nothing for every segment.

**Root cause:** `CRC32()` read each byte through a plain `char`. A byte of 0x80 or more sign-extended to
0xFFFFFFxx before the XOR, corrupting the upper 24 bits of the CRC. The gzip trailer therefore held a
wrong checksum, and zlib rejects a gzip stream whose checksum does not match. Text-only data never
shows it.

**Fix:** The byte is cast to `quint8`. `CardArchiveTests::testGzipChecksumOfHighBytes` checks the trailer
against known CRC-32 values (0xFF gives 0xFF000000) and round-trips all 256 byte values.

**Non-obvious:** `prs1_parser.cpp` has its own static `CRC32()` and is unaffected.

---

## 2026-11-20 - Legacy BMC: waveform scan had no end on a card holding one short recording (GitLab #408, found during #380)

**Files:** `oscar/SleepLib/loader_plugins/bmcDataParsing.cpp` (`BmcData::ReadWaveformBytes()`, formerly
the body of `ReadWaveforms()`)

**Symptom:** Not reproduced on a real card. Found by a unit test with a synthetic card
(`BmcArchiveTests::testLegacyShortCardReadOnce`): reading the only night never returned.

**Root cause:** The scan follows the `.nnn` files in order and from the last back to the first, and
stopped only at a packet past the session's window or at a backward jump of more than two hours (the
newest data meeting the oldest). A card whose whole ring is one recording shorter than two hours, all
inside one session window, has neither, so the scan went round again and collected the same packets
without end.

**Fix:** The scan stops when it returns to where it began. It also ends a file at a trailing part-packet
instead of decoding the previous packet's bytes again, and stops if a ring file cannot be opened.

**Non-obvious:** The new backup reads every night on the card, not only the newest, which is why the
case mattered now.

---

## 2026-11-15 - Classic Daily page half light, half dark in dark mode on Linux (GitLab #392)

**Files:** `oscar/daily.cpp` (`Daily::applyTheme()`), `oscar/daily.h`, `oscar/dailySearchTab.cpp`,
`oscar/dailySearchTab.h`

**Symptom:** On Linux, with the Classic pages in dark mode, the Daily page's left side from the tabs
down was white with black text, and the Details section titles were invisible. Windows was unaffected.

**Root cause:** `daily.ui` sets a fixed palette on the whole Daily form (white Base, Window and
Button, black text). Child widgets normally inherit a parent's palette, but Qt skips that inheritance
for widgets styled through a style sheet (`QWidgetPrivate::naturalWidgetPalette()`, the
`WA_StyleSheet` test). OSCAR sets an application style sheet on Windows only
(`ToolTipColors::apply()`), so there the white palette never reached the tabs and panels. On Linux it
did.

**Fix:** `Daily::applyTheme()` keeps the form's palette in light mode and clears it in dark mode, so
the page takes the application's colours and follows a live switch. The Search tab's fixed light
style sheets are translated for dark mode with `GraphTheme::fill()` and `ink()`
(`setThemedStyleSheet()`), and `DailySearchTab::applyTheme()` reapplies them on a switch.

**Non-obvious:**
- macOS has no application style sheet either, so it should have shown the same fault. Not checked.
- `Daily::sessionbar` is now initialised to `nullptr`: `applyTheme()` runs in the constructor before
  the bar exists.
- The session bar keeps its light-mode colours in dark mode on both the Classic and Modern pages, by
  decision. A first version of the fix darkened them; that part was taken out.
- The Search tab's translator recognises only `#rrggbb`, `white` and `black`, and inverts white text
  to dark. It is not used for the calendar's style sheet, whose selection and hover colours must stay
  as they are; `applyTheme()` replaces only the calendar's backgrounds and text colours.
- `mainwindow.ui` also has fixed palettes, on the Right Sidebar (`toolBox`, `navPage`,
  `bookmarksPage`, `frame_2`). All sit under the `toolBox` style sheet, so they are not expected to
  differ between platforms.
- Found by reading the code and the Qt 6.12 source; the Linux check is with the reporter.

---

## 2026-11-15 - Modern Daily page: Statistics tooltips unreadable in Light mode (GitLab #391)

**Files:** `oscar/dailydetailspanel.cpp` (`label()`)

**Symptom:** In Light mode, hovering a channel name in the Statistics card showed a black box:
dark text on a black background. The names in the Device Settings card did the same.

**Root cause:** Qt styles a widget's tooltip from that widget's own style sheet, which takes
precedence over the application's `QToolTip` rule. The cards' labels had a sheet with no selector
(`color: ...; background: transparent;`), so the rule applied to the tooltip too: the label's text
colour on a transparent background, which a tooltip window shows as black. Dark mode had the same
fault, but its light text stayed readable.

**Fix:** The sheet is now `QLabel { ... }`, which Qt does not match against a tooltip.

**Non-obvious:**
- Reproduced and checked with a stand-alone Qt 6.12 harness that grabs the tooltip and counts its
  colours: transparent before, OSCAR's yellow (or the system's colours) after.
- The Events card was unaffected: its tooltip is on the row widget, which has no style sheet.
- The Classic page's tooltips (HTML `title` attributes) painted correctly in the same harness.
- Any sheet with no selector does this on a widget that has a tooltip. `UiKit::Callout` has such
  sheets, but its labels have no tooltips.

---

## 2026-11-14 - Crash popping out a graph after switching profile (GitLab #388)

**Files:** `oscar/daily.cpp`

**Symptom:** With a graph popped out of the Daily page and its window left open, switching or
reopening a profile and then popping out a graph again crashed OSCAR (access violation in
Qt6Widgets.dll).

**Root cause:** The popout window, held in the static `gGraphView::dock`, is created as a child of
the Daily page. Closing the profile deletes the Daily page and the window with it, but only the
window's own close event cleared the pointer. `popoutGraph()` then reused the deleted window.
Reprocess Events deletes the Daily page too.

**Fix:** `Daily::~Daily()` clears `gGraphView::dock` when the window is its child. Verified by a
scripted run on master: crashed before the fix, popped out again after it.

---

## 2026-11-13 - Ctrl/Cmd+wheel trackpad zoom moved in chunks (#306 follow-up)

**Files:** `oscar/Graphs/gGraph.cpp`, `gGraph.h`

**Symptom:** After the 2026-10-19 fix, trackpad zoom ran at the right speed but in visible
jumps of one full step, not following the fingers.

**Root cause:** The accumulator held back sub-notch deltas until they added up to 120 units,
then fired one whole 0.75 / 1.5 step.

**Fix:** `gGraph::wheelEvent()` now zooms by `0.75^(delta/120)` in and `1.5^(-delta/120)`
out, as suggested by the reporter. A standard 120-unit notch still gives exactly 0.75 / 1.5;
smaller deltas zoom by their fraction of a notch. `m_wheelAccum` is removed. A single event
of 240+ units now zooms two steps rather than one.

---

## 2026-11-12 - ResMed AirCurve VAuto in BiLevel-S showed the VAuto PS setting (GitLab #383)

**Files:** `oscar/SleepLib/loader_plugins/resmed_loader.cpp`

**Symptom:** Device Settings for an AirCurve 10 VAuto running BiLevel-S listed a Pressure Support value,
although BiLevel-S has only fixed IPAP and EPAP settings.

**Root cause:** AirCurve STR files record every mode's settings each day. `CPAP_PS` maps to `S.VA.PS`
(the VAuto PS setting), which was read regardless of mode and stored in the `MODE_BILEVEL_FIXED` branch of
`StoreSettings`. The value can differ from IPAP − EPAP when the VAuto PS was not changed with the BiLevel
pressures.

**Fix:** `S.VA.PS` is no longer read when the mode is `MODE_BILEVEL_FIXED`. Existing sessions keep the old
value until the data is re-imported; the loader version was not changed.

---

## 2026-11-11 - IntelliPAP DV5, Prisma and vREM loaders ignored the SD card backup preference (GitLab #382)

**Files:** `oscar/SleepLib/loader_plugins/intellipap_loader.cpp`, `prisma_loader.cpp`, `vrem_loader.cpp`

**Symptom:** Same as #381: these loaders copied the card into the backup folder on every import, even with
"Create SD Card Backups during Import" turned off.

**Root cause:** Each skipped the backup only when the import folder was the backup folder itself; none checked
`backupCardData()`.

**Fix:** Each now skips the backup step when `p_profile->session->backupCardData()` is false. Prisma shows its
"Backing Up Files..." message only when it actually backs up, and vREM no longer creates the backup folder
when the option is off. The IntelliPAP DV6 path (`backup6()`) already honored the option.

**Non-obvious:** PRS1 has the same fault but was deliberately left unchanged. ResMed still always backs up
`STR.edf` and `STR_Backup` on purpose: its settings history is read from the STR files in the backup folder,
and ResMed cards prune old data.

---

## 2026-11-11 - BMC loaders ignored the "Create SD Card Backups during Import" preference (GitLab #381)

**Files:** `oscar/SleepLib/loader_plugins/bmc_loader.cpp`, `bmcg3x_loader.cpp`

**Symptom:** Importing a BMC or BMC G3X card always copied the card into the device's backup folder, even with
the backup option turned off in Preferences.

**Root cause:** `BmcLoader::Open()` and `BmcG3xLoader::Open()` skipped the backup only when the import folder
was the backup folder itself; neither checked `backupCardData()`.

**Fix:** Both now skip the backup step when `p_profile->session->backupCardData()` is false.

**Non-obvious:** With the option off, an existing backup is left untouched rather than cleared. The
wipe-and-replace of the backup folder when the option is on was kept: BMC data files are fixed-name ring
buffers, so merging an older backup with a newer card would mix inconsistent files.

---

## 2026-11-11 - Windows: non-graphics startup failures switched OSCAR to the Software engine (GitLab #362)

**Files:** `oscar/main.cpp`, `oscar/SleepLib/common.cpp`

**Symptom:** OSCAR could switch itself permanently to the Software graphics engine, with the message about a
graphics-hardware incompatibility, after a startup that died for reasons unrelated to graphics.

**Root cause:** The #277 crash sentinel was armed from `new MainWindow` until `MainWindow::Startup()`. That span
includes the data-folder dialogs, opening the database, the schema-upgrade prompt, the integrity check after
an unclean shutdown, and the update check. A crash, End Task, or Windows restart during any of them left the
sentinel set, and the next launch blamed the graphics driver.

**Fix:** Two guards now cover only the steps that use OpenGL: one around the version probe (first used inside
`makeBuildInfo()`), and one from `SetupGUI()` until `Startup()` disarms it after the window is drawn.

**Non-obvious:** A launch that exits through the OpenGL < 2.0 check never reaches the second guard, so that
path cannot leave the sentinel set either.

---

## 2026-11-11 - Windows: all-white main window when the Software graphics engine cannot draw (GitLab #362)

**Files:** `oscar/mainwindow.cpp`, `mainwindow.h` (`Startup()`, `fallBackIfSoftwareEngineCannotDraw()`,
`restartWithArguments()`), `oscar/main.cpp`, `oscar/logger.cpp`, `oscar/SleepLib/common.cpp`, `common.h`

**Symptom:** Only the title bar showed; the rest of the window stayed white. OSCAR otherwise ran and closed
normally. Reinstalling did not help, because the graphics engine choice is kept in the registry. Holding Shift
at launch (which toggles the engine) fixed it. Two reports, both on Intel HD/UHD 630 graphics.

**Root cause:** Both users were on the Software engine (Mesa `opengl32sw.dll`), which on these PCs could not
create the OpenGL context that draws a window holding a QOpenGLWidget. Qt logs `wglCreateContextAttribsARB()
failed` and `Failed to create QRhi for QBackingStoreRhiSupport`, and nothing in the window is drawn. Neither
user chose Software; OSCAR's own one-way switches (crash sentinel, OpenGL < 2.0 check, both from #277) can
select it, and nothing ever switched back. Which switch fired for these users was not determined.

**Fix:** The log message handler watches for Qt's `Failed to create QRhi for QBackingStoreRhiSupport` warning.
`Startup()`, once the window has been painted, checks it: on the Software engine OSCAR switches to OpenGL,
says so, and restarts with its original arguments (minus `--legacy`). If OpenGL is already known to be
unusable on the PC, it tells the user to update the graphics driver instead of restarting.

**Non-obvious:**
- A probe cannot detect this. In the reporter's log, OSCAR's startup OpenGL probe created a Software context
  successfully moments before every window context failed, through the same Qt code path (a dummy window).
  Qt's warning is the only reliable signal.
- Loop guards: `OpenGLUnusable` is set by the OpenGL < 2.0 switch, and by a crash in the launch right after a
  fallback (`SoftwareEngineFallback` still set when the sentinel fires). It is cleared when OpenGL draws.
  Without them, a PC where neither engine works would switch engines on every launch.

---

## 2026-11-10 - BMC P5 B20A Plus registered as tested; leak scale and firmware version corrected

**Files:** `oscar/SleepLib/loader_plugins/bmcg3x_loader.cpp` (`Open()`),
`oscar/SleepLib/loader_plugins/bmcG3xDataParsing.cpp` (`G3xLeakScaleTenthsPerRawUnit()`,
`ParseMachineInfo()`)

**Symptom:** Importing a P5 B20A Plus card showed the "untested model" and "untested firmware"
dialogs. Leak read about 60% high, and the reported firmware was older than the device's.

**Validation (48 nights, parser run against the whole card, no warnings):** waveform durations
match the device's nightly totals, and median pressures match the IT block. The IT block holds
per-hour indices for each event type (see `BMC_G3X_IDX_File_Layout.md`). Counts from the `.evt`
file reproduce them within rounding on nearly every night; two nights (2026-10-07, 2026-10-16)
differ by a few percent and the device omits OH/CH on 2026-10-11 to 2026-10-13. Inspiratory
volume integrated from the flow waveform runs 3-12% above minute ventilation on every night.

**Fixes:**

- Added `P5-1.02.` and the IDX fallback `P5-1.SC.00.` to the known firmware, and `P5 B20A Plus`
  to the known models.
- `G3xLeakScaleTenthsPerRawUnit()` applied the G3 factor of 0.16 to the P5. It now uses 0.10, as
  on the E5, confirmed by the device's own nightly leak statistics (see
  `Notes/Formats/BMC/G3X/leak_field_analysis.md`).
- `ParseMachineInfo()` took the first version token in the `.log`, which is the oldest version
  on a device updated since its log began (reported `P5-1.02.04.01`, device runs
  `P5-1.02.05.10`). It now scans the whole log and reports the newest. This also applies to G3
  devices: one updated from 2.11 to 2.12 now resolves to leak field 0x568 by firmware version.

---

## 2026-11-09 - ResMed: re-importing the last day drops a session imported from another SD card (GitLab #376)

**Files:** `oscar/SleepLib/loader_plugins/resmed_loader.cpp`, `resmed_loader.h`, `oscar/tests/resmedtests.cpp`,
`resmedtests.h`

**Symptom:** A user swaps SD cards each time a card is removed. After a two-session night (session 1 on
card A, imported in the morning; session 2 on card B), importing card B left the day with session 2 only.

**Root cause:** Each import re-reads the last stored day. When `checkSummaryDay()` expects more sessions than
are stored (max of STR.edf mask-on/off pairs and EDF session groups), it purged every stored session of the
day and re-imported the day from the files being imported. Card B holds only session 2's files, so session 1
was not re-created. The purge used `Day::removeSession()`, which leaves the database rows, so session 1
probably reappeared after a restart while the day's cached summary still reflected session 2 only.

**Fix:** Only the stored sessions that a new waveform file (EVE/CSL excluded) overlaps in time are replaced
(`ResmedLoader::sessionsOverlappedByFiles()`); the others are kept. Replaced sessions are removed with
`Session::Destroy()`, which deletes their database rows too.

**Non-obvious:**
- A session's files are never split between two cards, so a stored session that no new file overlaps came
  from another card.
- Matching is by time overlap, not session ID: the ID is the STR mask-on time when a pair contains the file,
  otherwise the earliest EDF start, so the same session can get a different ID on a second import.
- An STR pair whose files are on the other card creates nothing: `ResDayTask::run()` skips groups without
  files, and makes summary-only sessions only on days with no EDF files at all.
- Not addressed: the count check still decides whether the day is re-imported at all, so a session that grew
  since the last import (same session count) is not refreshed; that was already the case before. The
  original #376 report (a day earlier than `LastDay()` is never re-read) needs a debug log. Two different
  CPAP devices on one day is #377.

---

## 2026-11-07 - ResMed: events logged just after the waveforms stop are dropped (GitLab #363)

**Files:** `oscar/SleepLib/loader_plugins/resmed_loader.cpp`, `resmed_loader.h`, `oscar/tests/resmedtests.cpp`,
`resmedtests.h`

**Symptom:** OSCAR showed AHI 0.00 where the AirSense 10's own report showed 0.4. OSCAR 1.7.x behaves the
same way.

**Root cause:** `LoadEVE` kept only events inside the session's `[first, last]` range, and a ResMed session
ends with its last waveform sample. The device writes some events into EVE.edf after the waveform files stop
(the last breaths before mask-off) and counts them in its own indices. In the #363 night, the only event,
an obstructive apnea, was 19 s past the waveform end.

**Fix:** An event up to 60 s past the session's waveform end now belongs to that session, and the session's
end moves to it. `ResmedLoader::eventGraceEnd()` stops the grace 1 ms before another of the day's sessions
starts, and gives none when another session is still running, so no event goes to two sessions. Each
kept event is written to the debug log (`LoadEVE: ... session end moved to it (#363)`).

**Non-obvious:**
- Across 1,287 test-card nights, 83 (6.4%) had such an event, all under 60 s past the end (none between
  60 s and 10 min). On every night checked against STR.edf (78), the device's indices count them.
- Moving the session's end matters: without it the kept event lies past `Day::last()`, so the flags graph
  doesn't draw it and `calcAHIGraph` never counts it.
- With the session ending on the event, the event sits exactly on the Event Flags graph's right edge, under
  the outline, and is hard to see there. Drawing it one pixel inside didn't help (the row backgrounds stop one
  pixel short of the border, so a light-blue line on white can't be seen). Padding the graph's range by 0.5%
  of the day made it visible but was left out; it is visible on the Flow Rate graph and in the event list.
- The STR mask-off time can't be the limit: it is whole minutes, and the #363 event is 6 s after it.
- Nights already imported change only when re-imported; the loader version was not bumped.

---

## 2026-11-04 - Tooltip colors: startup prompts missed, defined three times, no system option (GitLab #371)

**Files:** `oscar/tooltipcolors.cpp`, `tooltipcolors.h` (new), `oscar/main.cpp`, `mainwindow.cpp`,
`mainwindow.h`, `preferencesdialog.cpp`, `preferencesdialog.ui`, `Graphs/gGraphView.cpp`,
`SleepLib/appsettings.cpp`, `appsettings.h`, `oscar/oscar.pro`

**Symptom:** Prompts shown before `MainWindow` exists kept the platform's tooltips. The fixed black on
yellow also overrode dark and high contrast themes, with no way to turn it off.

**Root cause:** The colors were applied in `MainWindow`'s constructor, and were defined separately in
`gToolTip::paint`, the tooltip palette and the Windows style-sheet rule.

**Fix:** `ToolTipColors` now owns the colors and the Windows application style sheet. `main()` applies them
right after creating the `QApplication`, and again once the preferences are loaded. New option
Preferences > Appearance > "Use system tooltip colors", off by default, takes effect on OK.

**Non-obvious:**
- `QToolTip::palette()` isn't what native Windows styles paint. `QWindowsVistaStyle::polish` replaces a
  tooltip's palette with the application's, so with Qt 6.10.2 and 6.12.0 on a light system the palette says
  `#ffffe1` while windows11 paints `#f3f3f3` and windowsvista `#f9f9f9`. The graphs' tooltips get the system
  color by having the style paint a panel off screen.
- OSCAR forces the Light color scheme, and Qt then reports only light tooltip colors. The system's dark
  colors are read just before that, and forced on the tooltips like OSCAR's own.

**Limits:** Dark mode is read once at startup, as no public Qt API reports it while Light is forced, so
switching it needs a restart of OSCAR. Border and padding still differ by platform (#371 item 2).

## 2026-11-04 - prismaCR: model unrecognized, AcSV pressures wrong, settings dropped (GitLab #369)

**Files:** `oscar/SleepLib/loader_plugins/prisma_loader.cpp`, `prisma_loader.h`,
`oscar/tests/prismalinetests.cpp`, `prismalinetests.h`, `oscar/oscar.pro`

**Symptom:** A prismaCR card (DeviceType 13, firmware 5.07.0002, AcSV) was named "Unknown
Model" and raised the untested-device warning. For settings of EEPAP 6-10, PDIFF 4-6 and IPAP
max 13.5, the Daily page showed "EPAP 4 PS 4-6" and the Welcome page said EPAP was fixed at 4.
Every session stored "Mode partially supported, please send sample data". Bi softPAP, autoF,
F min, Ti/T and tube type were missing from the settings.

**Root cause:** DeviceType 13 was not in `s_PrismaTestedModels`. AcSV was mapped to fixed-EPAP
`MODE_ASV`, although it titrates EPAP between limits (commanded EPAP ran 4-9.25 in one night).
The AcSV case never stored Bi softPAP, and parameters 1156-1158 were not read. In all LINE
modes, the tube type check tested for the Smart parameter id (21), which LINE cards don't have,
instead of the LINE id (1091).

**Fix:** Added the model and mapped AcSV to `MODE_ASV_VARIABLE_EPAP`, with `CPAP_EPAPLo` from
parameter 1201. The derived `CPAP_EPAP` and `CPAP_IPAP` settings are no longer stored for AcSV,
and the warning is no longer written. Added `Prisma_AutoF`, `Prisma_FMin` and `Prisma_TiT`; F min
and Ti/T are skipped when written as -1 (autoF on). Tube type now tests the LINE id.

**Limits:** `prisma_data_version` is unchanged, so existing AcSV sessions keep the old mode and
warning until Rebuild CPAP Data. prismaTS reports confirm the settings for both of the card's
groups, including autoF 0 = Off and 3 = On. Those reports don't show the EPAP floor, which is
confirmed by commanded pressures.

**Follow-up (#370):** Named autoF 3 as On, and imported events 113, 171, 241, 305 and 330, which
prismaTS therapy protocols identify by time and duration. softSTART goes to `CPAP_Ramp`, and
Disconnection and SEL share the prisma VENT channels. 113 (hypopnea with very high leakage) has
its own channel outside AHI, because counting it along with apneas during movement gave AHI 3.56
on a night prismaTS reports as 3; the VENT loader still sends it to `CPAP_Hypopnea`. softSTART
and Disconnection rows under a second long are skipped. Existing sessions pick up the events
after Rebuild CPAP Data.

---

## 2026-11-04 - Destroy Profile button enabled with no profile selected (GitLab #368)

**Files:** `oscar/profileselector.cpp`

**Symptom:** On the Profile tab, Destroy Profile was always enabled, even with no profile
selected; clicking it then did nothing. Open Profile and Edit Profile were disabled.

**Root cause:** Only Open and Edit were ever enabled or disabled; Destroy was left out.

**Fix:** Destroy is disabled at startup and whenever the list is rebuilt, and enabled when a
row is selected. It needs only a selected row (not a loaded profile), because it also
removes profiles whose folder is missing.

---

## 2026-11-03 - Lumis 150 device image has a white background (GitLab #367)

**Files:** `oscar/icons/lumis150.png`

**Symptom:** The Lumis 150 picture showed as a white rectangle on any non-white background,
unlike the other device images.

**Root cause:** The image had an opaque white background, and at 1600×1600 px it was far
larger than the other device images (256–600 px).

**Fix:** The white area connected to the image border was made transparent, faded by how
close each pixel is to white so the shadow and the clear water tub's edges blend in. The
image was scaled to 512×512 (433 KB to 119 KB).

---

## 2026-11-02 - prisma VENT40: sessions imported with an unknown mode and no settings (GitLab #365)

**Files:** `oscar/SleepLib/loader_plugins/prismavent_loader.cpp`, `oscar/tests/prismaventtests.cpp`

**Symptom:** A prisma VENT40 card imported, but every session showed "Mode 3" with no
pressure settings, an "unknown therapy mode" message was raised, and the device was named
"prisma VENT V40".

**Root cause:** The loader knew only TherapyMode 2 (S/T) and 8 (MPVp), both from VENT50-C
cards. The VENT40 card's sessions all use mode 3, which runs on the autoEPAP parameters
rather than IPAP/EPAP. Model names were hard-coded only for Device_type 5 and 6.

**Fix:** Mode 3 is read as autoS/T (`MODE_BILEVEL_AUTO_FIXED_PS`): EPAP range from
`AutoEPAPmin`/`AutoEPAPmax`, PS from `AutoEPAPdeltaPinsp`, softSTART pressure from
`sSTART_EPAPmin`. The mode and settings were confirmed in prismaTS and against the card's
pressure-target signals. Device types are named from prismaTS's product-type table, and
the VENT40 is no longer flagged untested. A new Trigger setting (Manual/Auto) is stored,
and trigger sensitivities only for a manual trigger, as prismaTS shows them. This also
corrects VENT50-C cards whose trigger is automatic.

---

## 2026-11-02 - Graph tooltip lingers after the mouse leaves the graph (GitLab #364)

**Files:** `oscar/Graphs/gGraphView.cpp`

**Symptom:** A drawn (yellow) graph tooltip stayed on screen after the mouse left the graph
area, so it could show at the same time as a standard tooltip from the widget under the mouse.

**Root cause:** `gToolTip` hides only on its timeout or when another drawn tooltip replaces it.
`gGraphView::leaveEvent()` did not cancel it.

**Fix:** `leaveEvent()` cancels a visible `m_tooltip` and redraws. The parent tooltip
(`m_parent_tooltip`, messages from Daily/Overview) is left alone.

---

## 2026-11-02 - Weinmann: import reports too many sessions (MR !62)

**Files:** `oscar/SleepLib/loader_plugins/weinmann_loader.cpp`

**Symptom:** The import summary counted a night with two sessions as four.

**Root cause:** `WeinmannLoader::Open()` incremented its count for each week-data session and
again for each detailed session. The detailed data replaces the week session of the same night
(it is taken out of `new_sessions`), so those nights were counted twice.

**Fix:** The count is `new_sessions.size()` just before `finishAddingSessions()`, i.e. the
sessions actually handed to the database.

---

## 2026-10-27 - SEFAM S.Box: no events or settings on a well-used device (GitLab #354)

**Files:** `oscar/SleepLib/loader_plugins/sefamDataParsing.cpp/.h`,
`oscar/SleepLib/loader_plugins/sefam_loader.cpp`, `Notes/Formats/Sefam/SEFAM_SBOX_CARD_ANALYSIS.md`

**Symptom:** An S.Box AUTO (firmware A020200) imported its waveforms, but every night had
AHI 0.00, no event flags and PAP mode "Unknown". The device's own display showed AHI 1–2.

**Root cause:** Three faults, each enough on its own to lose some or all events:
1. The session archive in `.RAM` is a 0x160000-byte ring buffer. `readMemoryImage()` assumed it
   always starts at file offset 0x1009B. On this card the ring had wrapped, so that offset held
   the tail of a block, and no blocks were read at all.
2. The card's `DATA_nnn` numbers also wrap: `DATA_0`…`DATA_299`, newest in `DATA_241`, oldest in
   `DATA_242`. `sortSessionDirs()` sorted by number, so the newest-first archive match began at
   the wrong session.
3. The match searched its 16-block window for an exact minute count before trying ±1. It passed
   over the adjacent block (135 vs 136 wanted) for an unrelated 136-minute block 15 back, which
   misaligned every older session.

**Fix:** The archive is read as a ring, starting at the oldest block, found as the start of the
longest block chain. Directories are sorted by `.INI` start time. The matcher takes the nearest
block within ±1 minute. Verified by batch import: this card matches 300 of 300 sessions, with
per-session counts identical to the archive, and all sessions read CPAP 11.5. The two earlier
S.Box cards are unchanged (21/22 and 3/3). Sessions already imported are not replaced (the
session IDs are unchanged), so affected users must delete those sessions and re-import.

---

## 2026-10-27 - BMC G3X/E5: session start moved hours late (GitLab #353)

**Files:** `oscar/SleepLib/loader_plugins/bmcg3x_loader.h`

**Symptom:** An E5 B25A Plus night that PAP-Link reported as 01:23:22–07:10:34 started at
about 03:17 in OSCAR. The card's IDX record and waveform covered the whole night with no gaps.

**Root cause:** `BmcG3xLoader::findStableStartMs()` (added 2026-03-16 to hide startup
artifacts) moved the session start to the end of the first pressure rise, assuming it was a
startup ramp. With no ramp, an auto machine can sit at minimum pressure for hours; the first rise
is then an auto-titration response. On that night pressure stayed at 5.0 cmH2O until 03:17:07, so
1 h 54 min of therapy was cut. A survey of the G3X test cards found the start moved on most
sessions — usually by a few minutes of genuine ramp, but by 10–114 minutes on 10 nights across
two cards. On every one of those nights, respiratory flow was present from the first packet.

**Fix:** Dropped the pressure-based phases; the start is now the first packet that begins a
sustained run of respiratory flow (the existing fallback), else the first packet. Ramp time now
counts as therapy, as in PAP-Link and the other loaders. Session IDs come from the first packet
and are unchanged, so re-importing replaces the old sessions. Verified by batch import: the night
now runs 01:23:23–07:10:34.

---

## 2026-10-21 - Weinmann SOMNObalance e: incomplete import, wrong events and statistics

**Files:** `oscar/SleepLib/loader_plugins/weinmann_loader.cpp/.h`, `oscar/daily.cpp`,
`Notes/Formats/Lowenstein/WEINMANN_LOADER.md`

**Symptom:** A SOMNObalance e card imported only the first 5 detailed nights, all under one
hard-coded serial number. The 60 usage days of week data were never imported. Events were
limited to four types, matched by ASCII letters, and the device settings (mode, pressure
limits, humidifier, soft start, firmware) were missing. Pressure was stored as mask pressure,
so Overview had no median or 95 % for those nights. Event counts and indices differed from
Weinmann's own software (WEINMANNsupport).

**Root cause:** The loader was an unfinished stub. It read the week records but discarded them,
looped over a fixed 5 day records, took the serial from a constant and decoded events by guessed
characters (`'@'`, `'A'`, `'F'`, `'*'`). The real event codes (3, 4, 8, 9, 10, 16, 17, 34, 64, 65),
their timing (end of the event + 1 s, duration in 1/10 s) and Weinmann's suppression rules were
not known to it.

**Fix:** Port of TBM's Weinmann loader (SleepyHead fork), checked against WEINMANNsupport
event by event on several nights.
- Reads the settings block (serial, model, firmware, mode, pressure limits, humidifier,
  soft start, storage settings) and imports week data as low resolution sessions.
- Imports every detailed day record with flow, pressure (as `CPAP_Pressure`) and the new
  `WM_rRMV` waveform (relative minute volume, 100 = reference); `daily.cpp` gets a graph for it.
- Decodes the real event codes (RERA, flow limitation, epochs, central/obstructive apneas and
  hypopneas, artefacts), starts events at the right time, and applies Weinmann's rule that an
  overlapping obstructive event suppresses central events and RERAs. RERAs of week data are
  dropped, like Weinmann's software does.
- Flow and leak are derived like WEINMANNsupport does: the compressed flow and week leak bytes are
  decompressed, the respiratory flow and the leak of detailed nights are calculated from flow and
  pressure (no dependency on the mask leak profile of the OSCAR profile).
- A night stored from week data only is replaced by the detailed data of an older card, so cards
  can be imported in any order.
- Validates the index and every record against the block sizes, so a damaged card is rejected
  or the damaged record skipped with a warning instead of reading out of bounds.
- `weinmann_data_version` stays at 3: the loader writes to the device with the real serial number
  instead of the old hard-coded `141819`, so old and new data never share a device. The format is
  described in `WEINMANN_LOADER.md`.

---

## 2026-10-24 - ResMed import fails when the data folder path has non-Latin-1 characters (#350)

**Files:** `oscar/SleepLib/machine_loader.cpp`, `oscar/SleepLib/loader_plugins/resmed_loader.cpp`

With **Compress SD Card Backups** enabled, `compressFile()`, `uncompressFile()` and the `.gz`
branch of `getEDFDuration()` opened files with `gzopen(path.toLatin1())`. Characters outside
Latin-1 became `?`, so with a data folder such as `~/文件/OSCAR20_Data` no `.edf.gz` backup
was written. The import then read sessions from the missing backups and loaded nothing. On
Windows the same applied to any character outside the ANSI code page. Uncompressed backups
use `QFile::copy()` and were not affected. All three functions now do file I/O through
`QFile` and gzip in memory: zlib `deflateInit2` (gzip wrapper) for writing, `gUncompress()`
for reading. Only the ResMed loader uses these helpers. Unit test
`ResmedTests::testGzipNonAsciiPath` fails on the old code and passes on the new. 1.7.1 has
the same three calls.

---

## 2026-10-24 - BMC G3X card with no waveform files not detected (#348)

**Files:** `oscar/SleepLib/loader_plugins/bmcG3xDataParsing.cpp`,
`oscar/SleepLib/loader_plugins/bmcg3x_loader.cpp`

A G3 A20 on internal firmware build SC.76 writes no `.000`–`.062` waveform files. Every IDX
record has a zero waveform length, and the nights exist only in the `.evt` stream and the
IT summary. `DirectoryHasBmcG3xData()` and `ResolveIdxFile()` both required a `.000` beside
the `.idx`, so OSCAR reported no supported data. Both now accept a valid G3X `.idx` with
either a `.000` or a `.evt` (`HasG3xDataFiles()`). Import then takes the existing EVT-only
path, which builds sessions from the 0x40/0x41 markers. SC.76 was added to the
known-firmware fallback list.

A second fault in the EVT-only path showed up on this card. Pressure snapshots are stored
in whole seconds, but a session's start marker keeps its milliseconds. The firmware writes
the session's first pressure in the same millisecond as the marker, so after truncation it
fell just before the session start and was dropped. Every EVT-only session lost its opening
pressure point. Short sessions with no later pressure change were left with no data and were
not imported, so usage came out 6–10 min under the IT duration on three of four nights.
The snapshot window now opens at the start of the marker's second. Usage then matches
the IT duration exactly. This also applies to nights on older cards whose waveform has been
overwritten.

The card's `.dat` file holds 10 Hz flow and mask pressure for the most recent ~11 h of
therapy. It is decoded in `Notes/Formats/BMC/G3X/BMC_G3X_DAT_FORMAT.md` but not imported: the EVT-only
import already shows the same data as PAP-Link.
>>>>>>> upstream/master

---

## 2026-10-22 - Spelling and grammar errors in user-facing strings (#346)

**Files:** `oscar/daily.ui`, `oscar/daily.cpp`, `oscar/mainwindow.cpp`,
`oscar/SleepLib/loader_plugins/cms50_loader.cpp`, `oscar/dailySearchTab.cpp`,
`oscar/notifyMessageBox.cpp`, `oscar/SleepLib/common.cpp`, `oscar/mainwindow.ui`,
`oscar/datafolderdialog.cpp`, `oscar/backupdialog.cpp`,
`oscar/saveGraphLayoutSettings.cpp`, `oscar/statistics.cpp`, `oscar/preferencesdialog.ui`,
`oscar/oximeterimport.ui`, `oscar/SleepLib/schema.cpp`,
`oscar/SleepLib/loader_plugins/prisma_loader.cpp`, `Translations/*.ts`

A spell check of all `tr()`/`QT_TR_NOOP`/`translate` strings and `.ui` strings found 17
misspellings (e.g. calender, Notifcation, Limtation, Lenght, treshold, recomended,
plethysomogram) and five grammar slips (e.g. "unless your short", "an graphics",
"this option provide"). All were corrected in the source. Five more wording errors were
found because the en_UK translation had already corrected them: "oximeter devices menu",
"recorded this day", "save journal", "incompliant" and "Standard average of indice".

lupdate matches messages by context and exact source text, so a changed source string
would come back unfinished in every language. The same corrections were made to the
`<source>` text in every `.ts` file, so existing translations keep their finished state.
Translations that had copied "plethysomogram" were corrected as well. After lupdate, all
646 affected translations kept their status. In five catalogues, "Deletes the selection."
went from unfinished to finished, because they still held a translation of the correct
spelling from before the typo was introduced.

The source language is en_US, so nine strings with UK spellings were Americanized (Colour,
Litres, Analyse, recognise, synchronisation, synchronised, unauthorised, greyed/Greyed).
`English.en_UK.ts` now carries the original UK wording as finished translations for them.
"Cancelled"/"cancelling" were kept with the double L by choice.

---

## 2026-10-21 - Profile selector forgets secondary sort order on restart (#345)

**Files:** `oscar/profileselector.cpp`, `oscar/profileselector.h`

**Symptom:** Sorting by Profile and then by Ventilator Brand lists profiles by brand,
alphabetical within each brand. After restarting OSCAR the brand order was kept, but within
each brand the profiles were in reverse alphabetical order.

**Root cause:** Only the last-clicked column and order were saved. The secondary order
existed only because `QSortFilterProxyModel` sorts stably over its current order. On restart
`setSortingEnabled(true)` first sorted by the header's default indicator (column 0,
descending), and the saved brand sort then ran over that order. The same thing happened when
the list was rebuilt during a session (the base was then the database order).

**Fix:** The selector keeps a sort history, one entry per column with the most recent last,
and saves it as `ProfileSelector/sortHistory` (`col:order;col:order`). When the list is
rebuilt it resets the proxy to source order with `sortByColumn(-1)` and then replays the
history oldest first. Older preferences fall back to the single saved column.

---

## 2026-10-21 - BMC legacy: sessions lost after a broken USR record; Abort stuck on (#343)

**Files:** `oscar/SleepLib/loader_plugins/bmcDataParsing.cpp`, `bmcDataParsing.h`,
`oscar/SleepLib/machine_loader.h`, `oscar/mainwindow.cpp`,
`oscar/tests/bmcusrsessionstests.cpp`, `bmcusrsessionstests.h`

**Symptom:** A legacy BMC card with ~10 months of data imported only 18 nights from
November–December 2025 plus the in-progress night. A later import in the same OSCAR run
imported nothing at all ("Already up to date").

**Root cause 1:** Each historic session record in the `.USR` file points to the next one.
On this card two fragments with no session header (289 and 583 bytes) sit in the chain after
2025-12-17. `ReadAllSessions()` followed the pointer into the first fragment and read an
invalid 'next' pointer there. It then fell back to end of file and treated the remaining
~97 KB as one record, which failed the 0xE1 header check. The other 180 sessions were lost.

**Fix 1:** `ReadAllSessions()` now reads the file into memory. When a position does not hold a
session header (0xE1 with a decodable date), it skips forward to the next header that also
has a valid 'next' pointer. A header with an unset pointer runs to the next header, or to the
end of the file as before. The parser emulation recovers 2025-12-21 to 2026-10-02 (198
historic records instead of 18) and leaves the five other legacy BMC sample cards unchanged.
The fragments themselves have no date and are still skipped.

**Root cause 2:** `MachineLoader::m_abort` was set by the progress dialog's Abort button but
only cleared in the constructor. Loaders are singletons, so after one Abort click every later
import through that loader in the same run skipped all its tasks (`runTasks` logged the task
count and then nothing). This affected every loader, not just BMC. A dismissed Apple Health
source chooser left the flag set in the same way.

**Fix 2:** New `MachineLoader::resetAbort()`, called at the start of `importCPAP()` and
`importNonCPAPFiles()` before the Abort button is connected.

---

## 2026-10-21 - Daily calendar: sleep-stage day background too glaring (#341)

**Files:** `oscar/daily.cpp`, `oscar/Graphs/glcommon.h`

**Symptom:** Days with sleep stage data (e.g. SomnoTrace/ZEO imports) had a bright cyan
background in the Daily calendar that users found hard on the eyes.

**Root cause:** `Daily::UpdateCalendarDay()` used `COLOR_Cyan` (`Qt::cyan`, `#00FFFF`), a
fully saturated colour. Red CPAP + oximetry dates on it are a complementary pair and shimmer.

**Fix:** The background is now `COLOR_BlanchedAlmond` (`#FFEBCD`), a pale warm tint chosen
from side-by-side mockups. It stands out from white days slightly less than cyan (contrast
1.17 vs 1.25) and keeps better contrast with the blue, red and dark-green date text. The
calendar stylesheet in `daily.ui` pins white cells and black text, so the tint stays
readable under a dark OS theme.

---

## 2026-10-20 - BMC legacy: last session of a multi-session night stretched by hours (#342)

**Files:** `oscar/SleepLib/loader_plugins/bmcDataParsing.cpp`, `oscar/SleepLib/profiles.cpp`,
`profiles.h`, `oscar/database/session_repository.cpp`, `session_repository.h`,
`oscar/tests/bmcsessionendstests.cpp`, `bmcsessionendstests.h`

**Symptom:** On BMC G2S/G3 (legacy loader) nights with more than one session, the previous
night showed several hours of blank chart to the right of the last session after the next
day's import, and its AHI and leak averages dropped. The night just imported looked correct.

**Root cause:** `BmcData::ReadDateSession()` extended the final waveform session to
`finalSession.Start + USR DurationMinutes` (added in `f1b48793` for waveforms truncated by
the ring buffer, first shipped in 2.1.0). The USR duration is the therapy time of the whole
day, summed over all its sessions, so the final session grew by the length of every earlier
session that night. In one affected profile the implied USR duration matched the summed
session lengths within 1.6 min on all ten affected nights. It appeared only on re-import
because the in-progress USR record has no duration (0), and BMC always re-imports the last
imported day.

**Fix:** The final session is now extended only by the shortfall between the USR duration
and the summed waveform spans of all the day's sessions. Single-session nights get the same
end time as before.

**Repair:** BMC only re-imports the last day and the card overwrites old waveforms, so
stored nights would not heal. `Profile::repairBmcSessionEnds()` runs once at profile load
(flag `BmcSessionEndsRepaired`). It finds BMC sessions ending over a minute past their
waveforms and gives each the end the fixed loader would compute, using the earlier
sessions of the same OSCAR day in place of the USR day. Those are counted newest first
while the stretch can hold them, so an older session of the same OSCAR day from the
previous USR day (an afternoon nap) is left out. A session with no earlier session that
fits is a correct ring-buffer extension and is skipped; the same test keeps an accidental
rerun from trimming a repaired session again. Trimmed sessions get clipped slices, fresh summaries (including the AHI
graph) and a recalculated daily_summaries row. A night whose day split falls between its
sessions is not repaired.

---

## 2026-10-20 - Steady Breathing still ran on import in Clinical Mode profiles (#340)

**Files:** `oscar/SleepLib/profiles.h`, `oscar/preferencesdialog.cpp`,
`oscar/tests/steadybreathingsettingstests.cpp`, `steadybreathingsettingstests.h`

**Symptom:** After the settings became per profile (#339), a Clinical Mode profile could
still get Steady Breathing flags on import. Typical case: Steady Breathing was on, and the user
created a new profile, which opens in Clinical Mode until it has CPAP data.

**Root cause:** Import (`calcRespRate()`) and display test `steadyBreathing()==SB_ACTIVE`,
which returned the stored value. Only the Preferences dialog demoted it to `SB_INACTIVE`, when
opened, and the one-time copy of the old app-wide value could store `SB_ACTIVE` in a Clinical
Mode profile. Two smaller dialog faults: in Clinical Mode the group box is non-checkable, so
`isChecked()` was false and saving stored `SB_OFF`, losing the user's choice; and the demotion
was written when the dialog opened, so it stuck even after Cancel.

**Fix:** `CPAPSettings::steadyBreathing()` now returns the effective state: any stored "on"
value reports `SB_INACTIVE` in Clinical Mode and `SB_ACTIVE` otherwise. The dialog no longer
writes on open, and keeps the stored choice while the box is non-checkable. It also no longer
reloads the profile twice when Clinical Mode and the effective state change together.

---

## 2026-10-20 - Steady Breathing channels never hidden from the Daily events list

**Files:** `oscar/daily.cpp`

**Symptom:** With Steady Breathing off, its two channels could still appear in the Daily
events list and be turned on by "show all events".

**Root cause:** The checks in `Daily::updateEventsCombo()` and `Daily::showAllEvents()` were
inside `#if false && defined(STEADY_BREATHING)`, so they were never compiled. Their condition,
`!steadyBreathing()==SB_ACTIVE`, was also wrong: `!` applies first, giving 0 or 1, which never
equals `SB_ACTIVE` (2).

**Fix:** Both blocks are enabled and test `steadyBreathing() != SB_ACTIVE`, matching
`setFlagText()`. `updateEventsCombo()` placed each item at index `i+1`, which is wrong once an
item is skipped, so it now uses the combo's current count.

---

## 2026-10-19 - Portable mode left a QtProject key in the Windows registry

**Files:** `oscar/SleepLib/portablemode.cpp`, `portablemode.h`, `oscar/main.cpp`,
`oscar/mainwindow.cpp`

**Symptom:** OSCAR Portable created `HKEY_CURRENT_USER\Software\QtProject` on the host PC,
although portable settings are meant to stay in the INI file.

**Root cause:** `QFileDialog` saves its state with `QSettings(QSettings::UserScope,
"QtProject")`, which Qt hardcodes to `NativeFormat`, so `setDefaultFormat(IniFormat)`
does not apply. No Qt version or option changes this.

**Fix:** In portable mode on Windows, `PortableMode::initialize()` records whether the key
exists, and `removeQtRegistryKey()` deletes it if OSCAR created it. It runs when `main()`
exits (scope guard) and before each self-restart, so the new process finds the key gone.

---

## 2026-10-19 - Ctrl/Cmd+wheel zoom far too fast on trackpads (#306)

**Files:** `oscar/Graphs/gGraph.cpp`, `gGraph.h`

**Symptom:** On a macOS trackpad, a Cmd+two-finger swipe over a graph zoomed many steps per
gesture. High-resolution mouse wheels behave the same way on any platform.

**Root cause:** `gGraph::wheelEvent()` zoomed one full step (0.75 in / 1.5 out) per wheel
event, using only the sign of `angleDelta().y()`. Trackpads send many small-delta events
where a mouse sends one 120-unit notch.

**Fix:** Events of 120 units or more zoom one step exactly as before, so standard mice are
unchanged (deliberately, to avoid any perceptible change in mouse feel; the unbalanced
0.75/1.5 pair is also left alone). Smaller deltas are accumulated in `m_wheelAccum` and
fire one step per 120 units. The total resets at `Qt::ScrollBegin` and on a direction
reversal.

---

## 2026-10-19 - Cloud sign-in tokens were saved in plain text (#329)

**Files:** `oscar/network/oauth2_handler.cpp`, `oauth2_handler.h`, `oscar/tests/cryptotests.cpp`

**Symptom:** The Dropbox, Google Drive and OneDrive refresh and access tokens were stored
unencrypted under `CloudAuth/<provider>` in QSettings: the registry, or the portable
`Settings` INI file on a USB stick.

**Fix:** `saveTokens()` stores each token as `#ENC1#` + base64(IV + ciphertext + tag),
AES-256-GCM with a random 12-byte IV per value and a 32-byte key built into OSCAR (option 2
in the issue; the OS credential store was rejected to avoid OS ties). `loadTokens()` accepts
values without the prefix as plain text from earlier versions and re-saves them encrypted.
A value that fails the GCM tag check loads as empty, so the user signs in again. This is
obfuscation, not protection against someone with the OSCAR source. Older OSCAR builds read
an encrypted token as an invalid one and ask the user to sign in again.

---

## 2026-10-19 - Legacy BMC: oldest night lost waveforms at the .nnn wrap point (#337)

**Files:** `oscar/SleepLib/loader_plugins/bmcDataParsing.cpp`, `bmcDataParsing.h`

**Symptom:** On a card whose circular `.nnn` waveform buffer had wrapped, the oldest surviving
night was missing up to ~68 minutes of waveform from its start, and any fragment of the night
before it (left just after the wrap point) had no waveform at all.

**Root cause:** `BuildWaveformCrumbs()` samples each `.nnn` file only every 0x1000 packets.
The point where the newest data runs into the oldest falls between two crumbs, and the crumb
before it holds the newest data. `FindValidSessions()` then found no crumb before the oldest
night and fell back to the first crumb inside its OSCAR day, so `ReadWaveforms()` skipped
everything before it. The IDX entry that has the night's exact start didn't help: the
`nextDay` match carries the search on to the following night's IDX entry, which the window
guard then rejects.

**Fix:** `AddWrapPointCrumb()` runs before the crumbs are sorted. For each pair of
consecutive crumbs (in file order, last file wrapping to the first) where time steps back by
more than `kBmcMaxBackwardJumpSecs` (now shared with `ReadWaveforms()`), it binary-searches
for the first older packet and adds a crumb there. Dates before 2000 (stale or never-written
regions) are rejected. Checked by emulating the parser on five legacy BMC sample cards:
three recover the lost minutes, the others are unchanged.

---

## 2026-10-18 - Re-saving a session duplicated its respiratory_events rows (#335)

**Files:** `oscar/SleepLib/session.cpp`, `oscar/preferencesdialog.cpp`

**Symptom:** After toggling "Compress Session Data" (either way), every row in
`respiratory_events` appeared twice; each further toggle added another copy. Daily, Overview
and Statistics were unaffected because they read `event_lists`/`session_summaries`; the
respiratory events report, profile backup and SQL analysis saw the copies.

**Root cause:** `Session::StoreEventsToDatabase()` replaced the session's `event_lists`
(`deleteBySession()` first) but appended to `respiratory_events` without clearing it, and
the table has no UNIQUE constraint. Every path that re-saves an existing session with its
events loaded was affected: recompress (`doRecompressEvents`), reindex
(`doReprocessEvents`), and the day split (`SessionSplit`, which also left the tail's events
under the head session).

**Fix:** The new `Session::StoreRespiratoryEvents()` calls
`RespiratoryEventsRepository::deleteBySession()` (which existed but had no caller) before
re-extracting the rows, unconditionally, so a session whose flags were all removed doesn't
keep stale rows. Also fixed "proceedure" in both confirmation prompts.

**Repair:** `Profile::repairRespiratoryEvents()` runs once per profile at load, until it
succeeds; `RespiratoryEventsRepaired` in the profile preferences then records it as done
(restoring a pre-fix backup restores preferences without the flag, so it runs again). It finds
sessions with more rows than `SUM(event_lists.count)` for their `event_type = 1` lists (or
rows for a channel with no event list left) via
`RespiratoryEventsRepository::findSessionsWithExcessRows()`, and rebuilds each one's rows
from its events in one transaction, rolled back if any session fails. Rebuilding rather than
deleting copies in SQL is also right for split sessions, whose extra rows are not exact
multiples, and keeps events the device logged twice. Test: `tests/respiratoryeventstests.cpp`.

---

## 2026-10-18 - Renamed mode labels never reached an existing profile (#333)

**Files:** `oscar/SleepLib/profiles.cpp`

**Symptom:** After the prisma VENT loader renamed TherapyMode 2 from "ST (unconfirmed)" to
"S/T", the Daily view still showed "ST (unconfirmed)" for a profile that had run the older
build.

**Root cause:** `saveChannelsToDatabase()` mirrors each channel's option labels into
`channel_options`, and `loadChannelsFromDatabase()` then replaced the labels defined in code
with that copy. The labels are not user-editable, so a renamed, corrected or retranslated
label stayed frozen at whatever the first build saved.

**Fix:** The stored labels are only loaded into channels that define none in code. The next
save overwrites the stale rows, since `saveBatch()` uses INSERT OR REPLACE.

---

## 2026-10-17 - Unit tests stopped under a debugger; test exit code was always 0 (#330)

**Files:** `oscar/tests/importhandovertests.cpp`, `oscar/main.cpp`

**Symptom:** Under gdb, `test.exe` stopped with SIGSEGV during `ImportHandoverTests`, in
Qt's thread cleanup (`qthread_win.cpp`, `tls_callback` in Qt6Core). Run normally, the suite
finished and exited 0 even when tests failed.

**Root cause:** Two separate problems.
- The `Requester` test helper ran `send()` on a `std::thread`. With MinGW, when a
  winpthread thread that used Qt exits, Qt's `thread_local` cleanup reads its per-thread
  data pointer as null and faults. Windows ignores a fault raised during thread exit, so the
  tests carried on, but a debugger stops on it. A minimal program without OSCAR code
  reproduces it; the same work on a `QThread` does not. The application itself uses no
  `std::thread`.
- The `UNITTEST_MODE` `main()` discarded the result of `AutoTest::run()`.

**Fix:** `Requester` uses `QThread::create()`, and the test `main()` returns the summed
failure count.

**Not a bug:** No QTest output on stdout when stderr has no console (e.g. run from a tool
or IDE shell): on Windows the plain logger then writes to `OutputDebugString`. Set
`QT_ASSUME_STDERR_HAS_CONSOLE=1` or use `-o <file>,txt`.

---

## 2026-10-15 - BMC G3X Insp/Exp Time graphs showed "Plots Disabled" after import (#324)

**Files:** `oscar/SleepLib/loader_plugins/bmc_loader.cpp`

**Symptom:** Right after a G3X import, the Daily view showed Insp Time and Exp Time graphs
reading "Plots Disabled". After the profile was closed and reopened, the graphs were gone.

**Root cause:** `setSessionWaveforms()` always creates CPAP_Ti/CPAP_Te lists so that
`calcRespRate()` won't derive them from the flow waveform. G3X never fills them
(`ExportTimingChannels()` is false). The empty lists stayed on the in-memory session and
drew as graphs with no points, but zero-count channels aren't persisted, so a reload
dropped them.

**Fix:** `BmcLoaderTask::run()` destroys CPAP_Ti/CPAP_Te lists that are still empty after
`UpdateSummaries()`. They have already blocked the flow-based calculation by then. Legacy
BMC fills these lists, so it is unaffected.

---

## 2026-10-15 - BMC G3X night with no graphs once the waveform ring wrapped (#323)

**Files:** `oscar/SleepLib/loader_plugins/bmcG3xDataParsing.cpp/.h`

**Symptom:** A G3 A20 night imported as an empty session at noon with no graphs or events.
On a fresh import the same OSCAR day also got sessions labelled AutoCPAP, though the
device was in CPAP mode.

**Root cause:** The `.000`–`.062` waveform files are one ring buffer (63 × 64 MiB,
recorded in the IDX header at 0xD4/0xD8). This card filled the ring for the first time
that night, so the night's IDX record ends at a lower offset than it starts. There were
two problems:
1. `ParseIdxRecords()` and `ReadDateSession()` required end > start. The wrapped night
   was treated as having no waveform, and the read loop never ran, so the only thing
   stored was the synthetic fallback packet.
2. The oldest IDX records still pointed at space the new nights had overwritten. Their
   packet ranges were read as-is, so July records (AutoCPAP at the time) produced
   sessions stamped October.

**Fix:** The ring's file count is now read from the IDX header. A wrapped end offset is
unwrapped by adding the ring size, and every virtual offset is mapped to a file modulo
the file count. Packets stamped outside the record's day window (IDX date 00:00 to +2
days; records span noon to noon) are treated as overwritten. A record whose start is
overwritten keeps its surviving tail, found by binary search. If nothing survives, the
record falls back to the existing EVT-only path. Existing imports need the device's
data purged and re-imported (or Rebuild) to drop the stale sessions.

---

## 2026-10-10 - Rebuild CPAP Data failed for Prisma and deleted the data first (#321)

**Files:** `oscar/SleepLib/loader_plugins/prisma_loader.cpp/.h`, `oscar/mainwindow.cpp`

**Symptom:** Data → Advanced → Rebuild CPAP Data on a Löwenstein Prisma purged all of the
device's data, then reported "Couldn't find any valid Device Data at …/Backup". The data
stayed gone until re-imported from the SD card.

**Root cause:** Two problems.
1. `PrismaLoader::Open()` backs the card up to `Backup/<imported folder name>/`
   (e.g. `Backup/Prisma/`), but Rebuild opens the `Backup` root, and `Open()` only looked
   for the config file in the folder it was given.
2. `on_actionRebuildCPAP()` purged the device before anything checked that the backup was
   importable. Every normal import path calls `Open()` only on a folder `Detect()` accepts;
   Rebuild skipped that check.

**Fix:** New `PrismaLoader::findCardPath()`, used by `Open()` and `PeekInfo()`, falls back to
an immediate subfolder that `Detect()` accepts. Normal imports are unaffected, because they
already pass a detected folder. Rebuild now runs the loader's `Detect()` on the backup root
or an immediate subfolder before purging. If neither matches, the user gets a warning
(default No) instead of the usual confirmation. The backup layouts of the
Apex/BMC/G3X/Intellipap/PRS1/ResMed/Sefam/Yuwell test profiles all pass `Detect()`.
ICON, SleepStyle, Resvent and vREM were not checked against real backups; a mismatch
there produces only the warning, not a blocked rebuild.

---

## 2026-10-10 - Prisma 20A APAP max pressure shown equal to min pressure (#319)

**Files:** `oscar/SleepLib/loader_plugins/prisma_loader.cpp`

**Symptom:** For a Löwenstein prisma 20A in APAP mode, the Daily sidebar showed the
maximum pressure equal to the minimum (e.g. 7.5–7.5 for a 7.5–9.0 setting). The pressure
graph was correct. Present since the Prisma Line support was added (1.7.x too).

**Root cause:** The Prisma Line APAP branch took `CPAP_PressureMax` from parameter 1200
(`PRISMA_LINE_IPAP`). In APAP mode the 20A writes 1200 = 1201 = the minimum; the upper
limit of the auto range is in 1199 (`IPAP_MAX`), which equalled 1139 (`EEPAP_MAX`) in
every session of the sample card.

**Fix:** Read the max from `PRISMA_LINE_IPAP_MAX`. Settings are stored per session, so
existing data needs a re-import or rebuild to show the corrected value.

**Also fixed:** In CPAP mode the Prisma Line branch set `CPAP_Mode` but not `Prisma_Mode`,
the loader's mode channel, so the sidebar Mode row was blank on 20A CPAP days. It now
sets `PRISMA_COMBINED_MODE_CPAP`, as the Prisma Smart branch already did.

---

## 2026-10-10 - Preferences Events/Waveforms checkboxes invisible on macOS 27 (#318)

**Files:** `oscar/treecheckdelegate.cpp/.h` (new), `oscar/combocheckdelegate.h`,
`oscar/preferencesdialog.cpp`, `oscar/oscar.pro`

**Symptom:** On macOS 27 (dark mode), Preferences → Events and Waveforms showed no
checkboxes in the Name or Overview columns. Clicking the empty cell still toggled the
setting. Enabling the Fusion theme (with restart) did not bring them back.

**Root cause:** Qt's native macOS style draws item-view check indicators outside the cell
on macOS 27 (Liquid Glass), so only a first-row/column indicator can appear
(QTBUG-150017, fixed in Qt 6.12.1 / 6.8.10 / 6.13.0, not 6.12.0). These two trees are
OSCAR's only checkable item views. Why Fusion was also blank on the reporter's Mac is
unexplained.

**Fix:** New `TreeCheckDelegate` on columns 0 and 2 of `chanView`/`waveView` paints the
check box itself with fixed colours (shared `drawOscarCheckBox()` helper, also now used
by `ComboCheckDelegate`) and does its own hit-testing, so the drawn box and click area
match. The style still draws background, selection and focus. The box is centred when
the cell has no text (Overview column). Changes the look on all platforms to match the
graph context-menu checkboxes.

---

## 2026-10-09 - Alt+Tab blocked on Linux X11 while the mouse is over the graphs (#305)

**Files:** `oscar/Graphs/gGraphView.cpp/.h`, `oscar/daily.cpp`

**Symptom:** On Linux X11 (reported on Debian 13 / Cinnamon), Alt+Tab did nothing while
the mouse was over OSCAR's graphs. With OSCAR maximized there was no way out without
clicking. Windows was not affected.

**Root cause:** `gGraphView::mouseMoveEvent()` called `grabKeyboard()` on every mouse move
and released it only in `leaveEvent()` and `Daily::on_ReloadDay()`. On xcb that is an X
server keyboard grab, so the window manager never saw Alt+Tab. On Windows the grab only
redirects keys within the application.

**Fix:** The grab is replaced by ordinary focus. New `gGraphView::takeHoverFocus()` takes
focus on hover in the active window, remembering the previous focus widget, but leaves
editable text fields, spin boxes and editable combos alone so typing is never interrupted.
`leaveEvent()` hands focus back to the remembered widget; a click on the graph clears it,
so clicked focus stays put as before. The `releaseKeyboard()` in `on_ReloadDay()` is gone.
A new `enterEvent()` also calls `takeHoverFocus()`. This fixes a related 2.1.0 bug: after
clicking the Daily tab with the cursor landing on a graph, Left/Right went to the main tab
bar and switched tabs, because no mouse move had happened yet. Qt sends a synthetic Enter
event when a widget appears under a still cursor.

## 2026-10-09 - Logger startup unlocked a mutex from a non-owning thread (MR !48)

**Files:** `oscar/logger.cpp/.h`; also `volatile` cleanup in `oscar/daily.cpp`,
`oscar/mainwindow.cpp/.h`, `resmed_loader.h`, `cms50f37_loader.h`

**Symptom:** None observed; latent undefined behaviour at every startup.

**Root cause:** `initializeLogger()` locked `s_LoggerRunning` on the main thread and
`LogThread::run()` unlocked it on the logger thread to signal startup. Qt documents
unlocking a `QMutex` from a thread that does not own it as undefined behaviour.
`LogThread::running` was `volatile bool`, which gives no cross-thread guarantees, yet
`isRunning()` is read from arbitrary threads by the message handler.

**Fix:** Startup now hands off through a `QSemaphore` released by `run()` after `running`
is set and while `strlock` is still held, so `isRunning()` is true once
`initializeLogger()` returns and `quit()` cannot wake the thread before it waits.
`running` is `std::atomic<bool>`. `shutdownLogger()` is safe to call twice. The other
`volatile` fields were only touched on one thread or under a mutex, so they became plain
types, and the dead `MainWindow::m_inRecalculation` flag (never set true) was removed.

## 2026-10-09 - Empty database created silently when oscar.db went missing (#316)

**Files:** `oscar/main.cpp`, `oscar/datafolderdialog.cpp/.h` (new `showDatabaseMissingChoice()`),
`oscar/mainwindow.cpp` (`on_actionCompress_Database_triggered()`)

**Symptom:** A macOS user returned after a week away to find OSCAR showing no data. The data
folder and its profile folder were intact, but `oscar.db` held no profiles or machines; the
log showed `Found 0 profiles` / `Database empty, falling back to directory scan`.

**Root cause:** `main()` offered the startup dialog only on a first run or when the data
folder itself was missing; it never checked for `oscar.db`. When the folder existed but the
file had gone (moved, deleted, removed by a cloud sync or clean-up tool),
`DatabaseManager::initialize()` saw no file and created a new, empty schema without a word.
A second, narrower path: in Compress Database, if moving the compacted file into place failed
and moving the original back from `oscar.db.bak` also failed, the second failure was
ignored, `initialize()` created an empty database, and the user was told the original had
been restored.

**Fix:** At startup a recorded folder that `classifyDataFolder()` reports as `Other` (exists,
holds files, no `oscar.db`, not OSCAR 1.x) now shows "OSCAR Database Not Found", which
explains how to put a backup back and offers Find my data folder / Create new empty
database / Exit. An empty folder still counts as a new data folder, as before. Compress
Database reopens the database only when `oscar.db` exists, falls back to a copy when the
rename back fails, and if the original still cannot be restored it names the `.bak` file
and closes OSCAR instead of creating a database.

## 2026-10-07 - Daily sidebar Oximeter Information missing for CPAP-recorded oximetry (#315)

**File:** `oscar/daily.cpp` (`Daily::getOximeterInformation()`, new `sessionHasOximetry()`)

**Symptom:** For CPAPs that store SpO2/Pulse in their own sessions (ResMed and PRS1 with an
attached oximeter, BMC G3X/E5), the Daily page drew the SpO2 and Pulse graphs and the
Statistics rows, but the left sidebar's Oximeter Information block (SpO2 Desaturations,
Pulse Change events, SpO2 Baseline Used) never appeared.

**Root cause:** The block was gated on `day->machine(MT_OXIMETER)`, unchanged since 1.7.1.
#98 (Statistics page), #103 (Welcome page) and the calendar `hasoxi` fix added an `MT_CPAP`
fallback for their own screens; the Daily sidebar was never covered (the 2026-07-29 BMC entry
below already noted the gap). Its rates also divided by `hours(MT_OXIMETER)`, which is 0
without an oximeter, so simply widening the gate would have printed inf/NaN.

**Fix:** With no enabled oximeter sessions, the block falls back to the CPAP machine when
one of its enabled sessions has a non-zero SpO2 or Pulse count, and labels the source
"Recorded by <brand> <model>". All figures are now summed over the chosen machine's sessions
only (for a CPAP, only those that carried oximetry), so the rates use oximetry hours and a
CPAP's SpO2 Drop events are no longer folded into a separate oximeter's counts. The baseline
is the hours-weighted `OXI_SPO2Drop` session setting, as `settings_wavg()` did. Count/sum
calls are guarded by `m_cnt`/`m_sum.contains()` because `Session::count()` caches 0 for an
absent channel, which would make `channelHasData()` report it present.

---

## 2026-10-07 - Imports stored NULL event counts and hid OAHI/CAHI (#313)

**Files:** `oscar/SleepLib/machine.h/.cpp`, `oscar/SleepLib/machine_loader.cpp`,
`oscar/SleepLib/importcontext.cpp`, `oscar/mainwindow.cpp`

Reported as "a day shows a central hypopnea but the AHI block has no OAHI/CAHI line" on a
freshly imported profile; restarting OSCAR made the line appear. The display was the visible
part of a wider fault: every import since schema v19 wrote `NULL` into *all* the count
columns of `session_summaries` and `daily_summaries` — the apnea/hypopnea/RERA counts and
`rdi`/`oahi`/`cahi` — for devices that plainly report those channels. `ahi` and
`session_channels` stayed correct, so only SQL reports, CSV exports and the OAHI/CAHI gate
were wrong.

**Root cause.** Four loaders write a session to the database *before* attaching it to the
machine: everything on `ImportContext` (Prisma, PRS1) via `ImportContext::AddSession()`, BMC
and G3X at `bmc_loader.cpp:224`, ResMed at `resmed_loader.cpp:3588` and `:1223`. SEFAM, which
adds first and lets `Machine::Save()` write, was the only correct one. `Session::Store()`
reaches `StoreSummaryToDatabase()`, which decides each column's NULL-ness from
`Machine::hasReportedEvents()`; with no sessions attached yet, `m_reportedChannels` is empty
and everything is written NULL. The pre-pass in `Machine::Save()` could not repair it, because
`Session::Store()` clears the dirty flag and the pre-pass only visited `IsChanged()` sessions.
`calculateDailySummaries()` then wrote all-NULL daily rows, and `Daily::getAHI()`'s
`reportsHypopneaMechanism()` gate returned false — hence the missing line. A restart masked it:
`LoadSessionsFromDatabase()` rebuilds the set from `session_channels`.

**Fix.** `Machine::AddSession()` now registers the session's channels, so the set is right
whatever order a loader uses; the set is mutex-guarded because ResMed and BMC reach
`AddSession()` from worker threads. The `Machine::Save()` pre-pass visits every session rather
than only the dirty ones. New `Machine::repairStoredSummaries()` re-applies the NULL rule to a
device's stored rows from `session_channels`, and the three import paths that already recompute
daily summaries call it first: `MachineLoader::finishAddingSessions()`,
`ImportContext::Commit()` and the `MainWindow::importCPAP()` fallback. Databases written by
2.1.0-beta-1/beta-2 are corrected the next time that device imports, or by Rebuild CPAP Data;
no migration.

---

## 2026-10-06 - Version tag lagged one build behind a change in git state (#312)

**Files:** `oscar/oscar.pro`

In shadow builds, the qmake rule that regenerates `git_info.h` was named `git_info.h`,
relative to the build directory, while qmake wrote `version.o`'s dependency as
`../../git_info.h`. Make treated these as two unrelated files. It judged `version.o`
against the old timestamp before `update_gitinfo` rewrote the header, so after a new
commit or a change between a clean and a dirty tree (`-plus`), the exe carried the
previous tag until the next build.

The rule target and its `PRE_TARGETDEPS` entry now use
`$$relative_path($$_PRO_FILE_PWD_/git_info.h, $$OUT_PWD)`, which is the same spelling
as the dependency. In-source builds still get `git_info.h`. Verified with a stale
`git_info.h`: a single `make` run regenerated it and recompiled `version.cpp`, and a
second run with no change recompiled nothing.

---

## 2026-10-06 - Profile restore always failed on macOS: "Failed to extract backup package" (#310)

**Files:** `oscar/zip.cpp`

The Zip Slip guard in `UnzipFile::ExtractAll()` compared the extraction root's canonical
path with an uncanonicalized destination for files that did not exist yet. Restore
extracts under `QDir::tempPath()`, which on macOS is `/var/folders/...`, and `/var` is a
symlink to `/private/var`. Qt does not resolve it, so the root resolved to
`/private/var/...` while each new file stayed under `/var/...`. The first entry,
`manifest.json`, was rejected as escaping the root, and every restore on a Mac failed.
The same happened on any platform whose temp path contains a symlink.

The root is now resolved once after it is created, and each entry's destination is built
from it with `QDir::cleanPath()`. The guard still rejects absolute paths and `..` escapes.
`ExtractEntry()` was checked and is not affected because its caller supplies the path.

---

## 2026-10-04 - ResMed: STR.edf settings added to existing sessions were not saved (#308)

**Files:** `oscar/SleepLib/loader_plugins/resmed_loader.cpp`

When a day was first imported without settings and a later card's STR.edf had them,
`ResmedLoader::checkSummaryDay()` added the settings to the day's sessions, which were
already in the database, and only marked them changed. Nothing saved them afterwards.
`CloseProfile()` runs `UnloadMachineData()`, which deletes every session, before
`Profile::Save()`, so the save at close never sees a changed session. The settings were
lost at the next launch.

Each session is now stored with `Session::StoreToDatabase()` right after its settings are
added. The sessions were loaded in full by `LoadFromDatabase()` when the profile opened,
so the channel, slice and summary rows written alongside the settings keep their values.
`Session::Store()` was not used because it sets `s_events_loaded`, which would stop the
session's event data being read from the database later.

A sweep of every `SetChanged(true)` found no other case that relies on a save at close.
New loader sessions are saved by the import tasks. Recompress/Reprocess call
`SaveSession()`. Daily journal edits are saved by `Daily::Unload()`, which `CloseProfile()`
runs first. `Session::setEnabled()` writes straight to the database.

---

## 2026-10-04 - Imported journal entries were not saved; legacy summary files removed (#307)

**Files:** `oscar/SleepLib/journal.cpp`, `oscar/SleepLib/machine.cpp`,
`oscar/SleepLib/machine.h`, `oscar/SleepLib/session.cpp`, `oscar/SleepLib/session.h`,
`oscar/SleepLib/profiles.cpp`, `oscar/SleepLib/importcontext.cpp`, `oscar/mainwindow.cpp`,
`oscar/oximeterimport.cpp`, `oscar/tests/applehealthtests.cpp`, and the applehealth,
dreem, resmed, somnopose, viatom and zeo loaders

`Journal::RestoreDay()` (Import Journal) marked the journal session changed, called
`Machine::SaveSummaryCache()`, then cleared the changed flag. `SaveSummaryCache()` only
wrote the legacy `Summaries.xml.gz` and `.000` files, so nothing reached the database and
the imported notes, weight, feelings and bookmarks were lost at the next launch. It now
calls `Session::StoreToDatabase()`, as `Daily::Unload()` does.

Found during a sweep for code that still reads OSCAR 1.x data files. The sweep also removed:
- `Machine::SaveSummaryCache()` and `Session::StoreSummary()`, which still wrote
  `Summaries.xml.gz` and `Summaries/*.000` after every import, purge and session delete
  although nothing read them.
- The file fallback in `Machine::Load()`. When a device had no sessions in the database
  it read `Summaries.xml.gz` (making session shells the database could not fill), scanned
  `Summaries/*.000`, and read/wrote `Sessions.info`. `Machine::LoadSummary()`, `LoadTask`,
  and `load`/`saveSessionInfo()` went with it. A device with no sessions now simply loads
  none.

Journal `.000` migration (`Journal::MigrateToDatabase`) and the 1.x profile importer still
read these files, as they should.

The same sweep found a ResMed case that lost data the same way; see the #308 entry above.

---

## 2026-09-30 - F12 still garbled the on-screen graphs while the Save dialog was open (#237)

**Files:** `oscar/mainwindow.cpp`

A tester on the 2026-09-29 fix (below) reported the saved screenshot clean, but the graphs
on screen were garbled while the Save dialog was open, recovering on Cancel. The Qt 6.10.2
source explains it: `QWidget::grab()` captures a `QOpenGLWidget` through
`QOpenGLWidgetPrivate::grabFramebuffer()`, which calls `render()` - a full `paintGL()` into
the widget's own framebuffer, the one composed on screen - and then reads it back. On the
affected driver that extra pass is what comes out garbled, so it spoiled the screen as well
as the grab until the next normal repaint. Painting the raster render over the grab only
fixed the file.

`DelayedScreenshot()` now renders each visible graph view to a raster pixmap first, hides
the views for the `grab()` (`paintSiblingsRecursive()` skips hidden children, so no GL pass
runs), and shows them again before returning to the event loop, restoring keyboard focus if
a hidden view had it. The raster renders are then painted into the grab, clipped to each
view's visible region, as before.

---

## 2026-09-29 - F12 screenshot graph pane overlaid with coloured specks on some GPUs (#237)

**Files:** `oscar/Graphs/gGraphView.h/.cpp`, `oscar/mainwindow.cpp`

The F12 screenshot used `QWidget::grab()` on the main window. Each graph view is a
`QOpenGLWidget`, so grab() reads it back from the GL framebuffer, and on some drivers
(first seen on NVIDIA) that readback comes back overlaid with a regular lattice of
multi-coloured specks. The screen and the underlying render were always correct, and the
Software graphics engine avoided it - both pointing at the driver's readback, not OSCAR's
drawing. First closed as a driver issue with the Software-engine workaround; reopened
after a second report.

`gGraphView::paintGL()` is split: the drawing body is now `paintView(QPainter&)`, and the
new `renderToRasterPixmap()` runs it on a raster `QPixmap` at the widget's device pixel
ratio. The graph layers draw only through `QPainter`, so that is the same picture as on
screen with no GL involved. `MainWindow::DelayedScreenshot()` still grabs the window, then
repaints every visible graph view belonging to the window over its grabbed area from
that raster render, clipped to the view's visible region.

---

## 2026-09-15 - Database schema upgraded silently at startup, with no way to decline and no progress

**Files:** `oscar/main.cpp`, `oscar/database/database_manager.h/.cpp`, `oscar/database/database_schema.h/.cpp`

`DatabaseManager::initialize()` ran every pending schema migration as soon as it found an older
database. A loader data-format change gets `Profile::DataFormatError()` - an explanation, a
warning that the profile can no longer be opened by the previous version, and a No that exits -
but the schema upgrade, which is equally irreversible, had none of that. It also ran on the GUI
thread with no dialog, so a multi-minute migration looked like a hang.

`initialize()` now opens an older database without touching it and reports the on-disk
version through `pendingSchemaUpgradeFrom()`. `main()` then asks: **Back up and upgrade**
(default), **Upgrade**, or **Exit**. Exit closes the connection and marks a clean shutdown.
The backup is `DatabaseManager::snapshotTo()` - `VACUUM INTO` on a private connection, so it
is one self-contained file (`oscar-backup-v<N>-<timestamp>.db` beside `oscar.db`) that includes
everything still in the WAL; a hand copy of `oscar.db` alone would miss that. Free space is
checked first, and a failed backup offers "Upgrade without backup" or Exit. The copy and the
migrations run on a worker thread (`DatabaseManager::upgradeSchema()`, also on a private
connection with the same per-connection pragmas) behind an application-modal progress dialog
that names the step (`step n of m`). There is no Cancel: each migration is one transaction
that cannot be interrupted, and the choice to stop was offered before anything changed.
`completeInitialization()` then finishes what `initialize()` used to do after a migration.
`DatabaseSchema::upgradeSchema()` was rewritten as a step table so it can count steps and
report them. The `databaseError` connection in `main()` now has `qApp` as its context so an
emission from the worker thread (via `checkQueryError()`) is queued to the GUI thread.

---

## 2026-09-15 - OAHI/CAHI shown for devices that cannot report them (#261)

**Files:** `oscar/SleepLib/machine.h/.cpp`, `oscar/SleepLib/session.cpp`,
`oscar/database/session_summaries_repository.h/.cpp`, `oscar/database/daily_summary_repository.h/.cpp`,
`oscar/database/database_schema.h/.cpp`, `oscar/SleepLib/loader_plugins/{bmc,sefam,prisma}_loader.cpp`,
`oscar/daily.cpp`, `oscar/reports.cpp`, `oscar/statistics.cpp`, `oscar/docs/system_reports.orf`,
`oscar/tests/machinetests.h/.cpp`

OAHI/CAHI were computed and displayed for every device. For any device that does not split
hypopneas by mechanism (everything except BMC G3X, SEFAM and prisma) OAHI merely restated
AHI and CAHI the clear-airway rate, implying a classification the device never made. Legacy
BMC devices also listed `OH 0.00 / CH 0.00` in the Daily events list and the Statistics
per-channel rows, because the shared BMC event writer pre-created the OH/CH lists and an
empty list is stored as a zero-count `session_channels` row, which is what
`Machine::hasChannel()` reads. The summary tables stored 0 in `oahi`/`cahi` and the OH/CH
counts for those devices, indistinguishable from "scored none".

Capability is now derived from the data: `Machine::m_reportedChannels` (channels with
count > 0 on some session, ever), `hasReportedEvents()` and `reportsHypopneaMechanism()`,
computed on the main thread at load and in a pre-pass in `Machine::Save()` before the
parallel `SaveTask`s write summary rows. The Daily sidebar, printed report and Statistics
page gate on it (Statistics per period: `"-"` unless every CPAP day in the period is from a
capable device). The three OH/CH loaders create those two lists on the first event only.
The summary tables store `NULL` for metrics that do not apply (schema v19, with the #285
recompute relocated from v18 so v18 tester databases receive it). A device reporting a
channel for the first time after rows exist has its earlier rows rebuilt from
`session_channels`. `system_reports.orf` sums were `COALESCE`d — `SUM()` over an all-NULL
group is `NULL`, which would have blanked every ResMed profile's RDI.

Design: `Notes/Design/2026-09-14-oh-ch-capability-gating-design.md`.

---

## 2026-09-13 - First-run setup let users pick the parent folder instead of creating OSCAR20_Data (#291)

**Files:** `oscar/datafolderdialog.h/.cpp` (new), `oscar/main.cpp`, `oscar/mainwindow.cpp`,
`oscar/SleepLib/preferences.h/.cpp`, `oscar/oscar.pro`

When OSCAR had no data folder (first run, or the recorded folder had gone) it asked a
yes/no question and then, for "No", showed one directory picker titled "Choose or create a
new folder for OSCAR data". Users did not realise they had to create the new folder inside
the picker before returning it, so they handed back the intended parent - usually Documents
- and OSCAR initialised its database there. File > Database > New used the same picker and
had the same failure mode. A second, smaller defect: the default path was written to
`Settings/AppData` before the user had chosen anything, so cancelling on a first run made
the next launch look like a lost folder; `--datadir` did the same, persisting a path the
moment it was parsed even if the folder did not exist and the user then cancelled.

Creating a folder and finding one are now separate paths:

- **OSCAR 2 Startup** offers *First Use of OSCAR 2* / *Find my OSCAR 2 data folder* /
  Cancel. When a recorded folder is missing, its path is shown and *Find* is the default.
- **OSCAR 2 Initial Setup** (`DataFolderCreateDialog`) takes the folder *name* and the
  *location* separately and creates the folder itself, showing the full path it will
  create as the fields change. It rejects invalid names (reserved characters and Windows
  device names, trailing space or period), a location that does not exist, and a target
  that holds OSCAR 1.x data, an OSCAR 2 database, or anything else; warns when the location
  looks cloud-managed (OneDrive, Google Drive, Dropbox, iCloud - Windows often redirects
  Documents into OneDrive silently); then creates the folder and checks it is writable.
- *Find* accepts only a folder containing `oscar.db` and explains a 1.x folder.
- `Settings/AppData` is written only once a folder is confirmed: after the dialogs, or,
  for `--datadir`, once the folder is known to exist. `SetAppData()` gained a `persist`
  flag so `--datadir` can set the in-memory path without recording it.
- **OSCAR 1.x Data Migration** now offers *Migrate* / *Skip migration* / *Cancel*. Cancel
  closes the database, lock and log, removes the just-created folder, and restores
  `Settings/AppData` to the folder recorded before launch (or the most recent remaining
  database after a Database > New relaunch, or nothing), so the next start returns to the
  Startup dialog rather than silently adopting an empty folder.
- File > Database > New uses the same creation dialog (default name pre-filled, location
  = parent of the current folder); Database > Open tells the user when a 1.x folder was
  selected and points at File > Profiles > Import from OSCAR.
- Dialogs shown before the preferences are loaded used the platform default font (9 pt on
  Windows) and looked smaller than the rest of OSCAR. `main()` now applies OSCAR's default
  application size (`DefaultApplicationFontSize`, 10 pt) as soon as the QApplication
  exists; `setApplicationFont()` still applies the user's preference later. That alone did
  not fix QMessageBox text: `MainWindow`'s constructor sets an application stylesheet,
  which goes through `QApplication::setStyle()` and re-applies the platform theme's
  per-class fonts - on Windows a 9 pt "message box font" for `QMessageBox`. The three
  setup screens are therefore plain `QDialog`s (`SetupChoiceDialog`, `DataFolderCreateDialog`)
  sharing one frame: bold heading, 28 px margins, 600 px minimum width, resizable, no icon.

---

## 2026-09-13 — SEFAM: rejected sessions counted as imported and leaked; all-blower-off sessions inflated usage

**File:** `oscar/SleepLib/loader_plugins/sefam_loader.cpp`

Both from an external code review of the loader.

### 1. `Machine::AddSession()`'s return value was ignored

`AddSession()` refuses a session that is a duplicate, has a zero start time, or is
older than the profile's ignore-older-sessions cutoff (`machine.cpp:306-332`), and takes
no ownership when it does. The loader called it, discarded the result, and incremented
`imported` regardless — so a refused session was reported as imported, its span and
usage were added to the run totals, and the `Session` leaked. The Apex loader is the
pattern: check the return and delete on failure. Now done, with the session counted as
skipped; `AddSession()` has already logged the reason.

### 2. An entirely blower-off session was imported with its full span as usage

`addMaskSlices()` returned early with no slices for a session in which the blower never
ran. An empty slice list means "no slice information", so `Session::hours()` fell back to
the full powered-on span — the opposite of the intent, and a known limitation recorded
when the blower-off exclusion was written. It was reachable: every session with a log
gets its six event lists whether or not any event fell in it, so the "no valid samples"
check in `Open()` never caught these.

The review suggested all-MaskOff slices, which make `hours()` zero. That is not safe:
`Session::cph()` (`session.cpp:2202`) and `Day::cph()` (`day.cpp:1109`) divide by
`hours()` with no guard, and `Session::cph()` runs in `UpdateSummaries()`, so 0/0 would
be stored as NaN in `session_channels.cph`. The session-summary and Day AHI paths do
guard, but those two do not.

Such a session is now skipped instead: `addMaskSlices()` returns false and `Open()`
drops it with a warning. Nothing in it would have survived the blower-off exclusion —
every waveform sample is invalidated — so the only loss is the record of the machine
having been switched on. One session on the validated Rêve card is affected: 7 minutes
of overstated usage out of 158 h.

**Not changed:** the unguarded divisions in `cph()`. Any loader that produces a
zero-hour session with events hits them; a one-line guard in each would let an all-off
session be kept with zero usage, which is what the vendor software shows. Left for a
separate decision since it is core code, not loader code.

## 2026-09-12 - Czech UI still shows English day and month names in dates (#283)

**Files:** `oscar/translation.cpp`

A Czech user reported that the Welcome page shows "pátek 11. září 2026" but Statistics,
Overview, device information and the calendar button show "Fri 11. Sep 2026" and
"07 Jul 2026 (Tuesday)". Commit b071ac84 had already switched those call sites from
`QDate::toString(format)` (always English names in Qt 6) to `QLocale().toString(date,
format)` and added `QLocale::setDefault(QLocale(language))` after installing the
translators, so the fix should have covered them.

The root cause is the language code. OSCAR derives it from the catalogue filename, and the
Czech catalogue is `Czech.cz.ts`, so `language` is `"cz"`. That is not an ISO 639 code
(Czech is `cs`), and `QLocale("cz")` silently returns the C locale. The default locale was
therefore English and every `QLocale().toString()` produced English names, while the
Welcome page - which uses `QLocale::system()` directly - was correct on a Czech Windows.
`English.en_UK.ts` has the same defect: territory `UK` is not ISO 3166 (`GB` is), so
`QLocale("en_UK")` resolves to en_US formats.

Renaming the catalogues would have needed a settings migration (the code is stored in
QSettings) and touched the translation tooling, which keys on `cz` in several places.
Instead the default locale is now built from `QTranslator::language()`, the language tag
that `lrelease` embeds in the `.qm` from the `.ts` header (`cs_CZ` and `en_GB`
respectively - verified in the compiled `Czech.cz.qm`), falling back to the filename code
only if the tag is absent. All 31 catalogues declare a valid `language` attribute.

---

## 2026-09-11 - SpO2 dotted lines: 95% and 99.5% (Max) lines indistinguishable (#281)

**Files:** `oscar/SleepLib/schema.cpp`

Originally CrimsonNape/OSCAR-code #41. The reporter believed the 95% and 99.5% dotted
lines on the SpO2 graph shared a line of code. They do not: `Day::calcPercentile()` and
`Day::calcMax()` call `percentile()` with 0.95 and 0.995 respectively. The lines look
identical for two reasons.

SpO2 is integer-valued over a narrow range and `percentile()` returns an observed
sample value, so the 95th and 99.5th percentiles often land on the same or adjacent
integer (8 of 40 sessions in the test database were identical; most differed by 1-2).

The real defect was the colour scheme. `adjustcolor()` derived the Min / Middle /
Percentile / Max line colours by multiplying the channel's RGB components, plus a
`rand() & 64` jitter. For a saturated primary base such as SpO2's pure blue (0,0,255)
the red and green components are zero and stay zero, so all four lines came out
(near-)pure blue - the same as the SpO2 plot and the hard-coded blue Lower Threshold
line. The jitter was 0 or 64 per component, so the lines were frequently exactly the
same colour, and different from run to run.

Fix: replaced `adjustcolor()` with `calcLineColor()`, which rotates the base colour's
hue by a fixed offset per calc type (-72, 72, 144, 216 degrees), spacing the four lines
and the base colour evenly around the colour wheel. Greyscale bases (Snore, PS, Flow
Limit, etc.) have no hue to rotate, so they are given a fixed saturated hue and a
lightened value first. This changes the dotted-line colours on every waveform graph;
the colours are not persisted anywhere, so there is no migration impact.

---

## 2026-09-11 - PRS1: summary-only Clear0/Clear1 duplicates overwrite full sessions (#280)

**Files:** `oscar/SleepLib/importcontext.cpp`, `oscar/SleepLib/importcontext.h`

Reported on ApneaBoard with a fix by the reporter. When Encore clears a PRS1 card it
moves the old data into a `ClearN` folder and writes summary-only copies of earlier
sessions, under the same session IDs, into the new folder. `PRS1Loader::Open()` walks
every P-Series subfolder that has a PROP.TXT (Clear0, Clear1, ..., serial folder) in one
run, and `ScanFiles()` skips already-imported sessions via `context()->SessionExists()`.
That only consulted `Machine::sessionlist`, which is not filled until
`ImportContext::Commit()` runs after `Open()` returns - so the check was false for the
whole run and every duplicate was imported again.

The `finishAddingSessions()` call at the end of `PRS1Loader::OpenMachine()` does not
help: it iterates `MachineLoader::new_sessions`, which the PRS1 loader never populates
(`PRS1Import::run()` hands sessions to `ImportContext::AddSession()` instead).

In 2.0 the damage is done in `Session::StoreToDatabase()`: the duplicate finds the
existing row, updates it as summary-only, and replaces `session_settings` and
`session_channels` with the summary-only set, wiping the full channel data. Then
`m_sessions[sid] = session` replaced the pointer, leaking the full Session, so `Commit()`
added only the summary-only copy. The result is long runs of empty days in the AHI and
event graphs, both on a first import of such a card and on a rebuild from backup.

Fix (two commits cherry-picked from the reporter's fork): `SessionExists()` now also
returns true for a session already pending in `m_sessions` for the same machine, so
the first folder's copy wins as it did before commit `947a27b7` moved the commit out of
the loader. As a second line of defence `AddSession()` rejects a duplicate session ID
before `Store()` is called, deletes it and logs a warning. PRS1 is the only caller of
`context()->SessionExists()`; Prisma dedups its own IDs, so neither change affects it.
The reporter's third commit (a mutex around `Store()`) was not taken: import
multithreading is hard-disabled in `AppSettings`.

Same defect exists in 1.7.1 (`importcontext.cpp:55`); the reporter's OSCAR-code fork
carries matching branches for a backport.

---

## 2026-09-09 - macOS 27: clicking the menu-bar icon aborts OSCAR (#279)

**File:** `oscar/mainwindow.cpp`

A crash report from a macOS 27 tester showed `abort()` on the main thread with an
uncaught Objective-C exception. The stack is a menu-bar click: `-[NSStatusItem
popUpStatusItemMenu:]` starts a menu tracking session, which posts
`NSMenuDidBeginTrackingNotification`, whose observer inside `libqcocoa` sends
`clickCount` to an `NSEvent` and trips an `NSAssertionHandler` failure.

The defect is Qt's, not OSCAR's. `QCocoaSystemTrayIcon::emitActivated()` reads
`NSApp.currentEvent` and asks it for its `clickCount`, because the status item button's
action callback carries no event of its own. As of macOS 27 AppKit drives `NSControl`s
through gesture recognizers, which defer that callback past the event that triggered it,
so the current event is no longer a mouse event - and `-[NSEvent clickCount]` raises
`NSInternalInconsistencyException` on anything but a mouse event. Nothing catches it, so
the process aborts.

Upstream fixed it in qtbase commit `65020b43cdd2`, "macOS: Don't assume the current event
is a mouse event in the tray icon" (2026-08-04, picked to 6.12, 6.11 and 6.8), which
reports the activation as `Unknown` in that case. The tag `v6.11.2` does not contain it,
so no Qt release OSCAR currently builds against is safe.

Removing only the context menu would not have helped. Qt reaches `emitActivated()` by two
routes: the tracking notification, registered only when the status item has a menu, and
`statusItemClicked`, wired to the button's action for left, right and other mouse-down.
The second fires whether or not a menu exists.

OSCAR therefore skips the tray icon altogether on macOS 27 and later. It is used only so
that `Notify()` can call `showMessage()` - nothing connects to `QSystemTrayIcon::activated`
- and with `systray` null `Notify()` falls through to `createNotifyMessageBox()`, the same
path a user gets by ticking the notify-by-message-box preference. The guard is written
against `QOperatingSystemVersion(MacOS, 27)` rather than the named `MacOSGoldenGate`
constant, which only exists from Qt 6.11. Remove the guard once the macOS builds use a Qt
that carries the upstream fix.

---
## 2026-08-26 — SEFAM: therapy mode hard-coded, sessions discarded on a dropped record, wrong ramp time, and a non-settings record read as settings

**Files:** `oscar/SleepLib/loader_plugins/sefamDataParsing.{h,cpp}`,
`oscar/SleepLib/loader_plugins/sefam_loader.{h,cpp}`

All three found by importing the first **Néa Auto** card. That device is the Rêve's
platform under another logo — same format tag, same headers, same log records — but its
settings were edited far more often and its card is less clean, which exposed readings
that were only ever right by coincidence on the cards held before it. The third defect
turned out to affect a real user's S.Box card as well.

### 1. The ramp time reported was the clinician's ceiling, not the patient's setting

The settings record carries the ramp duration twice. The second field was taken as the
duration and the first as an echo of it, because on a Rêve both read 45 and on the S.Box's
settings table they are either equal or the first is zero.

They are two different settings: **the first is the patient's own ramp time, the second is
the practitioner's ceiling on it** — the pair the vendor's Parameters panel presents, and
the pair its API exposes as `GetRampTime` and `GetMaxRampTime`. The Néa's ceiling stayed at
30 minutes for a year while the patient's moved 30, 10, 0, 20, 10. The reverse assignment
is impossible: the vendor software will not let the patient exceed the ceiling, so a
ceiling of 0 against a patient setting of 30 cannot occur.

The S.Box's own session archive said the same thing and had never been checked for it:
across all 467 blocks of one card the patient's value never exceeds the ceiling and falls
strictly below it in five distinct T.Ramp states.

`SefamParsing::rampMinutesFor()` now reports the patient's value, except under I.Ramp —
ramp-mode bit 2 — where the patient chooses only on or off and has no duration of their
own. Both the log path (`parseSettings()`) and the S.Box memory-image path
(`readMemoryImage()`) use it.

**No card with a manufacturer report changes.** The rule reproduces every ramp figure
printed on both reports held, on their I.Ramp and T.Ramp sessions alike, and the Rêve card
is byte-for-byte identical before and after. On the Néa it corrects 27 of 146 sessions,
including nights the patient had the ramp switched off entirely and OSCAR showed 30
minutes.

### 2. Log code 13 was read as a settings snapshot; it is the device's pressure limits

Code 13 was used as a fallback wherever a session carried no code 2 record. Its three
pressure bytes read **40, 100, 200** in every such record on both cards — including Néa
records written months after that device's prescription had been narrowed to 6.0–7.5.
They are the model's settable range and its default (4.0, 10.0, 20.0), not a setting. The
record also carries a six-digit ASCII number that is constant per device.

The reading survived because the Rêve's own prescription *is* 4.0–20.0, so the fallback
happened to produce the right answer there. On the Néa two sessions carry code 13 and no
code 2: both reported the full pressure range instead of the real one, and left it behind
as the carried-forward settings for every session after them.

The fallback is removed and the enumerator renamed `kLogDeviceLimits`. A session with no
settings record of its own now keeps the previous session's, which is what the device's
write-on-change behaviour implies.

### 3. A single dropped record threw away the rest of the session

Each 10-second record ends with a checksum and a 1-based sequence number, and
`readChannel()` truncated the channel wherever either failed — written for a card
unplugged mid-write, which leaves a torn final record.

The device also **drops a record and keeps counting**. The sequence runs
`… 17, 18, 20, 21 …` and then continues cleanly to the end of the file, with every
checksum passing on both sides of the hole and the file still an exact whole number
of records. That is not corruption, and the data after it was being discarded:

| card | sessions | records lost |
|---|---|---|
| Néa Auto | 3 of 146 | 811, 128, 335 (~3.5 h) |
| S.Box `1200R` | 3 of 22 | 771, 718, 733 (~6.2 h) |
| Rêve Auto | none | — |

The S.Box case was the damaging one. Those three files begin at sequence **2**, so
every channel truncated to zero records and `readSession()` then rejected the whole
session with "no populated channels" — three of a real user's 22 nights vanished
without anything in the log pointing at why.

`readChannel()` now fills each missing record with `kInvalidSample` and carries on.
The caller already builds a per-sample validity mask, so the hole renders as an
ordinary drop-out, and every later sample keeps its true offset from the session
start — dropping the gap silently instead would slide the rest of the night ten
seconds early per missing record and shorten the session. `records` counts the
filled slots, so it still equals the last sequence number accepted and the session
end time stays right.

A checksum failure still truncates. So does a sequence that goes backwards, or one
that jumps further ahead than the file has records left — both fall out of the same
bound, since the subtraction is done in a `quint16` and a backwards step wraps to a
huge gap.

**The Rêve card is unaffected**, having no gaps at all.

### 4. Every fixed-pressure session was reported as an auto band

`MODE_APAP` was hard-coded, on the grounds that A-PAP was the only mode ever seen
on a SEFAM card. It is not: **145 of the 146 sessions on the Néa card ran fixed
CPAP at 7.0 cmH₂O**, and so did 11 of the 467 archived sessions on the S.Box card.
All of them were shown with a minimum and maximum the device never titrated
across — on the Néa, 4.0–20.0 for eight months, then 6.0–7.5.

The mode is **settings-record byte 17** — 60 for A-PAP, 0 for CPAP — and **byte 9**
is the pressure prescribed for it, with 80 meaning none. Byte 17 had been written
down as "constant 60" and byte 9 as "per-device, unassigned", because on the two
devices examined first neither ever moves.

Three independent confirmations:

- *Sefam Analyze* has a per-day settings table with **Mode** and **Prescribed
  pressure** columns, and a CSV export carrying both. It reports CPAP at 7.0 on
  exactly the days the Néa's byte 17 reads 0 and its byte 9 reads 70, and A-PAP
  with a dash for prescribed pressure on every Rêve day and on the Néa's factory
  row, where the bytes read 60 and 80.
- The S.Box settles it from measurement alone. That model stores a mean pressure
  for every minute of every session, and splitting its 467 blocks on byte 17
  gives a p10–p90 spread of **0.10 cmH₂O** for the CPAP group — flat — sitting on
  byte 9 in five cases out of five, against 3.17 cmH₂O for the A-PAP group,
  landing on it in four out of 225.
- It explains the Néa's dead-flat delivered pressure, which is what drew
  attention to byte 9 in the first place: p05 6.5, p50 7.0, p99 7.3 across
  185 000 samples in a single night, while the band read 4.0–20.0.

`setPressureMode()` in `sefam_loader.cpp` now publishes either `CPAP_Pressure`
with `MODE_CPAP`, or the band with `MODE_APAP` — never both, following
`apex_loader.cpp:229`. `Day::getPressure()` (`day.cpp:1648`) renders each from its
own fields, so publishing the unused pair would put a band on a fixed-pressure
session. An unrecognised mode byte is reported as A-PAP with a warning, which is
the old behaviour; a bi-level SEFAM almost certainly uses a third value, and none
has been seen.

**The Rêve card is unchanged** — all 47 of its sessions are A-PAP either way.

### Also in this change: the Néa Auto is recognised

`Created By=NEA_AUTO`, model code `1265R`. It displays as "Néa Auto" with brand "Sefam"
and the Néa device image, which had been registered since 2026-08-10 and unreachable until
now. It takes the Rêve's import path unchanged — all 146 sessions of the sample parse with
nothing altered.

It is deliberately **not** added to `sefamModelIsValidated()`, so importing one still
raises the untested-device notice: no manufacturer report exists for a Néa, and the therapy
mode is unresolved. That card ran a flat 7.0 cmH₂O for eight months while its minimum and
maximum fields read 4.0 and 20.0, and no field in the settings record marks the change; the
loader's hard-coded `MODE_APAP` is wrong for that period and cannot yet be fixed from the
card. Recorded in `Notes/Formats/Sefam/SEFAM_REVE_CARD_ANALYSIS.md`, "The Néa Auto".

## 2026-08-26 — BMC G3X/E5 showed two Reslex settings the device does not have

**Files:** `oscar/SleepLib/loader_plugins/bmc_loader.{h,cpp}`,
`oscar/SleepLib/loader_plugins/bmcg3x_loader.h`, `oscar/SleepLib/day.cpp`

GitLab #274, from a forum report comparing OSCAR's Device Settings against PAP-Link.
"Reslex Availability" and "Reslex Mode" appeared for G3X and E5 machines; PAP-Link shows
neither, and both are legacy-BMC concepts.

Neither value was ever read from a G3X card:

- **Reslex Availability** (`BMC_RESLEX_PATIENT`) has a source only in the legacy IDX
  parser, at byte `0x151` bit 7. The G3X parser never assigns `ReslexPatient`, so the
  struct default `false` was published and displayed as "Clinician" on every session.
- **Reslex Mode** (`BMC_RESLEX_MODE`) was hard-coded to `0` for *every* BMC device, and
  the channel registers exactly one option, "Full Time". No parser has ever read it. The
  same construct is present in 1.7.1, which has no G3X loader — so it was written for
  legacy BMC and the G3X path inherited it by reusing `setSessionMachineSettings()`.

Both are now gated on a new `BmcLoader::ExportReslexDetails()` virtual, defaulting to
true and overridden to false in `BmcG3xLoader`. This follows the existing
`ExportTimingChannels()` / `ExportPeriodicBreathing()` idiom, and leaves legacy BMC
behaviour untouched. Reslex itself (TS `0x86`) is confirmed for the G3X and still
published.

**Secondary effect that had to be handled.** `BMC_RESLEX_MODE` does double duty: it is
also the channel `BmcLoader::PresReliefMode()` returns, and `Day::getPressureRelief()`
emits nothing unless that setting exists — it falls through to "None". Simply suppressing
it would have made the Daily summary, the Statistics page and printed reports all read
"Relief: None" for G3X/E5 users with Reslex active. `getPressureRelief()` therefore gained
a branch that renders label and level alone when a device reports a relief level but no
mode. The branch is reached only where the function previously returned "None", so no
loader that currently produces a relief string can be affected.

**Audit for siblings.** Every other setting the shared `setSessionMachineSettings()`
publishes unconditionally is assigned by the G3X parser (ramp, Reslex level, auto on/off,
humidifier, mask type, leak alert); air tube type was already gated by
`AirTubeTypeKnown`. `ReslexPatient` was the only remaining gap of this kind.

**Existing imports are not corrected.** Session settings are persisted in the
`session_settings` table, so days already imported keep both rows until the machine is
purged and re-imported. The fix applies to new imports.

## 2026-08-16 — Screenshot shrunk into the corner of a large black area on high-DPI displays

**File:** `oscar/mainwindow.cpp` (`MainWindow::DelayedScreenshot()`)

GitLab #272. On a high-DPI Windows display the saved screenshot showed the OSCAR window
scaled down into the top-left corner of a much larger, otherwise black image. 1.7 was
unaffected. Switching the graphics engine to Software made no difference, which had
previously been assumed to be a workaround.

**Root cause:** a device-pixel-ratio mismatch introduced when the screenshot switched from
`QScreen::grabWindow()` to `QWidget::grab()` in order to drop the title bar. `QWidget::grab()`
returns a pixmap sized `widgetSize * devicePixelRatio` and tags it with that ratio
(`qwidget.cpp`). The version header was then composited onto a canvas built from
`clientPixmap.width()/height()`, which are *raw* pixel counts, producing a canvas of the
right raw size but with a device pixel ratio of 1.0. `QPainter::drawPixmap()` draws a pixmap
at its *device-independent* size (`QPaintEngineEx::drawPixmap()` uses
`pm.deviceIndependentSize()`), so the grab landed at 1/ratio of the canvas — 40% of it in the
reported case. The remainder of the canvas was never initialised, and uninitialised pixmap
memory renders as black. The graphics engine setting has no bearing on the device pixel
ratio, hence no effect on the symptom, and 1.7 escaped it because it saved the grab directly
with no compositing step.

**Fix:** compose in device-independent coordinates. The destination pixmap is allocated at
`deviceIndependentSize * ratio` and tagged with the same ratio, so the painter's logical
coordinates match the grab's and the copy is pixel-for-pixel. The canvas is also filled white
up front, so no uninitialised memory can reach the file. At ratio 1.0 the result is identical
to the previous behaviour. A `qDebug()` line now records the ratio and grabbed size, so a log
from an affected machine confirms the ratio in play.

---

## 2026-08-14 — Three summary-storage defects found while splitting CH/OH

**Files:** `oscar/SleepLib/session.cpp`, `oscar/database/daily_summary_repository.cpp`,
`oscar/database/database_schema.cpp`, `oscar/docs/system_reports.orf`

All three surfaced while implementing separate Central/Obstructive Hypopnea channels,
because OAHI + CAHI == AHI has to hold in SQL as well as in the app, and it did not.
Filed retroactively as GitLab #269, #270 and #271.

**1. `Session::StoreSummaryToDatabase()` stored RDI under the name AHI.** (#269) The fallback
used for summary-only sessions (those with no `m_wavg[CPAP_AHI]`) hand-summed the event
counts, and the list was wrong in two directions: it omitted `CPAP_AllApnea` and included
`CPAP_RERA`. That is the definition of RDI, not AHI. Fixed by calling
`count(AllAhiChannels)`, which walks the same `ahiChannels` list `Day::calcAHI()` uses, so
the two can no longer drift.

**2. `CPAP_AllApnea` was never stored in either summary table.** (#270) It contributes to AHI, so
every hand-rolled AHI in `system_reports.orf` (`obstructive + unclassified + hypopnea +
clear_airway`) disagreed with the stored `ahi` column for any device reporting an
undifferentiated apnea. Schema v18 adds `all_apnea_count` to `session_summaries` and
`daily_summaries`, `DailySummaryRepository::calculateFromDay()` and
`Session::StoreSummaryToDatabase()` populate it, and the `.orf` sums now include it.
Pre-v18 rows read 0 and are not backfilled, so a stale row still understates those days
until it is recalculated.

**3. Summary-only sessions lost their unclassified-apnea count on reload.** (#271)
`Session::LoadFromDatabase()` restored `m_cnt` for OA, CA, H and RERA only, so
`unclassified_count` was written on store and dropped on load — a summary-only session
with UA events under-reported its AHI after a restart. The restore is now a small lambda
applied to every stored channel, including UA and the new A/OH/CH.

**Impact:** items 1 and 3 affect only summary-only sessions (devices that record no
detailed data). Item 2 affects SQL reporting for the few loaders that emit `CPAP_AllApnea`;
the in-app AHI was always correct, since `Day::calcAHI()` counts events directly.

---

## 2026-08-14 — BMC G3X periodic breathing duration truncated instead of rounded

**File:** `oscar/SleepLib/loader_plugins/bmcG3xDataParsing.cpp`

**Bug:** the EVT 0x09 periodic-breathing marker carries its episode length as a uint32
millisecond count, and the conversion to OSCAR's whole-second event duration used integer
division:

```cpp
pbEvt.DurationSeconds = static_cast<int>(durationMs / 1000);
```

Every PB episode was therefore reported up to one second short — a 159 900 ms episode
became 159 s. The respiratory-event path a few hundred lines further down already rounded
(`static_cast<int>(rawEvt.Value2Millis / 1000.0 + 0.5)`), so the same field was being
converted by two different rules in the same file. The PB path was the odd one out.

**Fix:** round to nearest in the PB path as well, matching the respiratory-event
conversion, with a comment recording why whole seconds is the target.

**Why whole seconds at all** — this is a property of OSCAR's event storage, not of the
BMC format. `EventList::AddEvent()` takes an `EventStoreType`, which is `typedef qint16`
(`machine_common.h:29`), and every loader creates the apnea/hypopnea/PB channels with the
default gain of 1.0, so the stored integer *is* the number of seconds. The constraint is
reinforced by the daily Flow Rate overlay, which reads `rawData()` and hard-codes the
raw value as seconds without consulting the gain — `Y = X - (qint64(raw) * 1000.0L)` for
spans (`gLineOverlay.cpp:131`) and `double d1 = jj * double(raw) * 1000.0` for flags
(`:212`), with the hover tooltip printing `raw` verbatim (`:237`). A loader that tried to
smuggle sub-second resolution through a fractional gain would render correctly in
`Session::sum()`-based statistics, which do apply gain (`session.cpp:2132`), and
incorrectly on the graph.

**Impact:** cosmetic and small — at most one second per PB episode, in the span drawn on
the Flow Rate graph and anything summing PB duration. Worth fixing because the
inconsistency between the two conversions in one file is a trap for the next reader.

---

## 2026-08-13 — SEFAM S.Box: patient circuit imported, decoded via the vendor software

**Files:** `oscar/SleepLib/loader_plugins/sefamDataParsing.cpp`, `sefamDataParsing.h`,
`sefam_loader.cpp`, `sefam_loader.h`

**Change (not a bug):** S.Box sessions now report the **patient circuit diameter**, from
settings word 9 of each archive block header (image word 40). Bit 0 is the vendor's own
`IsCalibTube15mm` flag: set means 15 mm, clear means 22 mm. New channel `SEFAM_Circuit`
(0xe503) with named options so the panel reads "15 mm" rather than "15 mm mm".

**How it was decoded, and why the method matters.** *Sefam Analyze* 4.4.2 can be driven
with **no device attached**: changing a setting and writing to the card produces
`upload.dat` at the card root — XOR-0xBF, and carrying the full settings block in the
clear. That makes a controlled single-setting experiment possible without the hardware,
which had been the blocker on every remaining accessory setting. Writing 22 mm then
15 mm, with nothing else touched, moved exactly one byte: 184 → 185.

That byte is settings word 9, which the memory image already stores per session. Card A's
own vendor report prints `Patient circuit 22 mm` against the 184 the device had recorded,
so the decode rests on two independent lines rather than one.

**This answers a question the analysis carried for weeks** — "no byte anywhere holds 15
or 22" — with the reason: the diameter is never stored as a number, only as a boolean.

**Verification:** all 467 archive blocks on card A decode, splitting 172 sessions at 15 mm
and 295 at 22 mm, with the settings table (current values only) reading 22 mm throughout,
matching the report's "latest settings for the period". Card B reads 15 mm on all three of
its sessions and 185 in its table. The mask leak, previously *inherited* from the Rêve on
this model, is confirmed at the same time: card A's report prints 36 lpm and all 467
blocks decode 36.

**The field turned out to carry two settings.** Later writes of Comfort Control Plus
off, level 1 and level 3 moved the *same* byte — `0x00`, `0x38`, `0xB8` — so word 9 is
packed: CC+ level in bits 7–6, an enabled marker in bits 5–3, the circuit in bit 0.
Card A's report agrees on both halves at once, printing `Level 3` and `22 mm` against
the stored `0xB8`.

**That also fixed a wrong conclusion about the Rêve.** This entry first recorded the
circuit as not transferring to that model, because the byte aligning with word 9 looked
like code 2 byte 20, whose bit 0 is clear while the Rêve's report says 15 mm. The
alignment was off by one: byte 20 is a Rêve-only insertion and **byte 21** is word 9. It
reads `0x79` — CC+ level 2 and 15 mm — which is exactly what that card's report prints.
So both models now report the circuit, and the S.Box gains CC+ as well.

Decoded over every settings record held — 467 S.Box archive blocks and 11 Rêve code 2
records — the CC+ level never falls outside the manual's documented 1–3, and both cards
with a vendor report match it on both settings simultaneously.

**Deliberately not done:**

- **The heated tube level is not imported.** The same experiment placed it at
  `upload.dat` byte 0x234 (0 = off, 1–5, 6 = Auto), but it has no counterpart among the
  twelve fields the device itself records, so it cannot be recovered from an ordinary
  card.
- **Nothing is imported from `upload.dat`.** It records what a clinician *sent*, not what
  the device ran; it is present only when someone wrote settings; and its unselected
  sections are stale. It is a decoding instrument, not a data source — and it exposes a
  named patient's prescription, so it is also personal data.

---

## 2026-08-11 — SEFAM settings record: wrong field order, and two settings not imported

**Files:** `oscar/SleepLib/loader_plugins/sefamDataParsing.cpp`,
`sefamDataParsing.h`, `sefam_loader.cpp`, `sefam_loader.h`

**Bug:** `parseSettings()` read the log settings record's payload index 0 as the
**minimum pressure** and index 1 as the **ramp duration**. Those are in fact the ramp
start pressure and a ramp-duration echo; the minimum is index 5 and the duration
index 2. The mistake was invisible on every card held, because the one Rêve examined
has minimum pressure equal to its ramp start (both 4.0) and ramp duration equal to its
echo (both 45), so the two orders give identical numbers.

**Why it mattered anyway.** Index 1 is not merely mislabelled: the S.Box writes **0**
into the echo field whenever the ramp mode is I.Ramp, and the caller suppresses both
`CPAP_RampTime` and `CPAP_RampPressure` when the value it reads is 0. A device in that
mode would have silently reported no ramp settings at all. The minimum pressure would
have been wrong on any Rêve whose ramp start differs from its minimum — the common
case, since a ramp that starts at the therapy minimum is a ramp that does nothing.

**How it was found.** A third card from the same device established that the Rêve's
code 2 payload is the same 12-field record the S.Box keeps in its memory image, one
byte per field instead of one uint16. The S.Box's six vendor-printed settings snapshots
vary every pressure and ramp field independently, which fixes the order; the Rêve's own
records never can. Align against the S.Box **archive block header**, not its settings
table — the block header stores the record already rotated to the Rêve's byte order.
Aligning against the table instead lands two positions off and still matches every
pressure, which is exactly why it is worth writing down.

**Also added:** two settings that are now confirmed, each by a controlled single-setting
change on a card from the same device. *(The CC+ field was later found to carry the
patient circuit in its low bit as well — see the 2026-08-13 entry.)*

- **Theoretical mask leak** — `SEFAM_MaskLeakSet` (0xe501, l/min), from record byte 10,
  in plain lpm in the low seven bits. It sat unnoticed for two cards because bytes 9–10
  are the log record's 16-bit argument, a duration on apnoea records, so the settings
  payload was taken to begin at byte 11. Range-gated to the 20–60 lpm the vendor manual
  documents, so a model that puts something else there reports nothing rather than a
  wrong number. The S.Box gets it too, from block header word 30.
- **Comfort Control Plus level** — `SEFAM_ComfortLevel` (0xe502), from record byte 21
  bits 7–6 as level − 1. Confirmed twice over: the field moved 1 → 2 as the setting moved
  2 → 3, and the measured per-breath expiratory pressure relief rose to 0.707 cmH₂O
  against a 0.345–0.535 range across the 34 preceding nights, while flow amplitude and
  leak stayed mid-range — so a mask change, the obvious confound, is excluded. Neither
  CC+ nor the humidifier has an S.Box counterpart in that record; those two are extra
  fields the Rêve appends past the twelve.

**Verification:** the edited decode was simulated over the card before building. All 11
code 2 records reproduce the vendor report exactly (ramp 4.0/45 min, 20.0/4.0, CC+ 2,
mask leak 36) and pick up the last record's changes to CC+ 3 and 34 lpm, plus the
humidifier history 4 → 5 → 4 → 7. All 467 S.Box archive blocks decode a mask leak of
36 lpm with none out of range. Full analysis in
`Notes/Formats/Sefam/SEFAM_REVE_CARD_ANALYSIS.md`.

---

## 2026-08-10 — Device images for the SEFAM Rêve and S.Box

**Files:** `oscar/SleepLib/loader_plugins/sefam_loader.cpp`, `oscar/Resources.qrc`,
`oscar/icons/sanrai-reve.png`, `oscar/icons/sefam-sbox.png`, `oscar/icons/sefam-nea.png`

**Change (not a bug):** SEFAM devices showed the generic CPAP image, because the loader
registered no pixmap. Three device photos were supplied and are now bound in through
`Resources.qrc`. Filenames are all lower case, matching every other icon in that
directory; a case mismatch between file and `.qrc` entry is invisible on Windows and
fatal on the case-sensitive platforms OSCAR ships to.

**Mechanism:** `MachineLoader::getPixmap()` keys on `MachineInfo::series`, so a device
needing its own image needs its own series value — the arrangement `prs1_loader.cpp` and
`intellipap_loader.cpp` already use. Every consumer of `series` was checked first: the
image lookup, database persistence, an XML export, and a ResMed-only S9 test in
`welcome.cpp:58`. It is displayed nowhere in the UI, so it is free to use as a key.

`SefamLoader`'s constructor registers the images against `kSeriesReve` / `kSeriesSBox` /
`kSeriesNea`, and `PeekInfo()` assigns the same constants — deliberately the same symbols
on both sides, because the AirSense 11 icon was once invisible when `PeekInfo()` produced
`"AirSense11"` while the hash was keyed `"AirSense 11"` (see the 3-part ResMed icon entry
later in this log).

Brand and image are now both derived from one `sefamModelOf()` answer returning a
`SefamModel` enum, rather than two parallel string rules that could drift as models are
added. Model-code matching was extended to `1200R` / `1263R` for the S.Box so that a card
with an unreadable `.INI` still gets its image.

Unlike brand, series **does** reach an already-imported device: `Machine::SaveToDatabase()`
includes it in the fields it refreshes on an existing record.

**The Néa image ships deliberately unreachable.** No Néa card has ever been seen, so
nothing assigns `kSeriesNea` and an unrecognised model keeps series `"Sefam"`, matches no
entry, and falls through to the generic image. Using the Néa photo as the SEFAM default
was considered and rejected: it would show an unconfirmed device's photo for whatever
turned up. Recognising a Néa is a one-line addition to `sefamModelOf()`.

---

## 2026-08-10 — SEFAM Rêve Auto now displays as "Sanrai"

**Files:** `oscar/SleepLib/loader_plugins/sefam_loader.cpp`

**Change (not a bug):** OSCAR showed every SEFAM-family device under the brand "Sefam".
The Rêve Auto reaches its owners as the **Sanrai Rêve Auto** — Sanrai Med relabels a SEFAM
unit with an applied sticker — so "Sanrai" is the only brand printed on the machine the
user actually has, and the name they will look for.

**Constraint:** the brand cannot be read from the card. A SEFAM card's only identity is
`Created By` (e.g. `REVE_AUTO`), the model code directory name, and the serial. Verified
by searching the whole sample collection: neither "Sefam" nor "Sanrai" appears in any card
file or in either device memory image. The brand therefore has to be decided per model.

**Fix:** new `sefamBrandName()` returns `"Sanrai"` when `Created By` normalises to
`REVEAUTO` **or** the model code is `1279R`, and `"Sefam"` otherwise. Two signals rather
than one because `PeekInfo()` resolves the model code before it reads any `.INI`, so a card
with an unreadable `.INI` is still branded from its directory name. The `Created By`
normalisation was factored out of `sefamModelName()` into `sefamModelKey()` so both share
it. `resvent_loader.cpp` resolves Hoffrichter vs Resvent the same way, per model.

The import progress message was hardcoded to `"Reading SEFAM card..."` and now reads
`"Reading %1 card..."` with the resolved brand, so it does not contradict the brand shown
on every other page. It was the loader's only brand-specific user-visible string; the
others are the humidifier channel names and "Creating data backup...".

`info.series` deliberately stays `"Sefam"` — it is what keys the device-pixmap lookup in
`MachineLoader::getPixmap()`. The SEFAM loader registers no pixmap of its own today, so
that lookup already falls through to the generic CPAP image, but `series` is the wrong
field to carry a distributor name regardless.
*(Superseded the next day — device photos were added and `series` became one value per
device. See the entry above.)*

**Known limits, both accepted:**

- A French-market Rêve sold under SEFAM's own name would also show as "Sanrai". Nothing on
  the card distinguishes the two; revisit if such a card appears.
- The brand is written when the `machines` row is created and never rewritten —
  `Machine::SaveToDatabase()` refreshes series, model, model number and serial on an
  existing record but not brand. A device imported before this change keeps showing
  "Sefam" until it is re-imported into a fresh profile. Not worth a migration: the SEFAM
  loader has only ever shipped in the v2.0.2 draft.

---

## 2026-08-10 — Calendar colours not refreshed after Purge Range of Days (#267)

**Files:** `oscar/daily.cpp`, `oscar/daily.h` (new `Daily::updateCalendarDays()`),
`oscar/mainwindow.cpp` (`MainWindow::on_actionPurgeRangeOfDays_triggered()`)

**Symptom:** After `Data ▸ Advanced ▸ Purge Range of Days...`, the purged days kept their
old colour and font attributes in the Daily view calendar. Selecting one of the purged days
and then moving off it repainted that single day correctly, so the underlying data really
was gone — only the calendar was stale.

**Root cause:** `Daily::UpdateCalendarDay()` had exactly two callers.
`Daily::on_calendar_currentPageChanged()` repaints a whole month, but is only reached when
the displayed month actually changes; `Daily::LoadDate()` calls it solely when
`date.month() != previous_date.month()`. The other caller is `Daily::Unload()`, which
repaints a single date. The range purge finished with `daily->LoadDate(viewDate)`, so the
only date that ever got repainted was `previous_date`, by way of the `Unload()` inside
`on_ReloadDay()`. Every other purged day kept the `QTextCharFormat` stored for it in the
calendar until the user paged to another month and back.

**Fix:** Added `Daily::updateCalendarDays(const QList<QDate> &dates)`, which calls
`UpdateCalendarDay()` for each supplied date, and called it from the range purge with the
`purgedDates` list that the purge loop already builds. Single-day purge was traced and left
alone — it purges `previous_date`, which the existing `Unload()` path already repaints.

---

## 2026-08-02 — BMC G3X air tube type located and decoded

**Files:** `oscar/SleepLib/loader_plugins/bmcG3xDataParsing.cpp` (`DecodeTsBlock()`),
`oscar/SleepLib/loader_plugins/bmc_loader.cpp` (channel option label)

Air tube type was the last undecoded field, suppressed since 2026-08-01 rather than guessed.
A contributor located it at **TS offset 0x8F** by changing the setting on the device,
powering it off and capturing the IDX.

The byte uses the same encoding as `BmcAirTubeType` and as the legacy BMC IDX field
(`0` = Unheated 19mm, `1` = Unheated 15mm, `2` = Heated 19mm, `3` = Heated 15mm), so it maps
across directly and the channel needs no new options.

**Values 1 and 2 are confirmed** — a bilevel reference card carries `1` on all 19 nights and
PAP-Link reports "15mm normal" for every one, and the heated label for `2` was checked
against a heated G3. Value 1 is also the direct cause of the original defect: the field was
never read, so `AirTubeType` kept its zero default and a slim-hose card was reported as the
standard one. Value `0` is the only remaining unheated option (a G3 A20 card carries it on
12 of its 172 nights); value `3` has not been seen on any card yet.

**Follow-up the same day (commit 5d0ac0a3):** the sizes were relabelled from 22mm to 19mm.
BMC states 19mm — inner diameter — in its settings screen and manuals; 22mm describes the
end connector, which nearly all CPAP tubing shares. OSCAR's rule is to report what the
device reports, so only the BMC channel changed: `PRS1_HoseDiam` keeps its 22mm labels
because that is what Philips reports, and ResMed ignores the field entirely. The
`BmcAirTubeType` enumerators were renamed to match. See GitLab #256, and #257 for why a
code-side option relabel only reaches existing databases once a new profile is created.

*Caution recorded for future work:* the BMC device UI labels the 22 mm tube "19 mm" — inner
diameter rather than outer, for the same physical tube. A contributor note taken from the
device UI listed the two values transposed relative to what the data shows. The card and
PAP-Link agreeing on all 19 nights settled it.

**Also fixed:** `BMC_AIRTUBE_TYPE` option 3 was a duplicate `"Heated 22mm"`; the
`BmcAirTubeType` enum says it should be `Heated 15mm`.

---

## 2026-08-01 — BMC G3X device settings now read per-night from the IDX, all modes decoded

**Files:** `oscar/SleepLib/loader_plugins/bmcG3xDataParsing.cpp` / `.h`
(new `BmcG3xData::DecodeTsBlock()`), `oscar/SleepLib/loader_plugins/bmcDataParsing.h` / `.cpp`,
`oscar/SleepLib/loader_plugins/bmc_loader.cpp`

**Background:** the 2026-07-29 work decoded four AutoS pressure fields from the `.set` file.
An external contributor then supplied a complete field map with a reference decoder,
**validated 15/15 against a PAP-Link readout** — including every field previously listed as
unidentified. Re-validated here against a second card in a different mode.

### Two corrections to the previous understanding

1. **The comfort settings are in the `TS` block, not `SS`.** Ramp Time (0x82), Reslex (0x86),
   Humidifier (0x87), Auto On (0x8C), Auto Off (0x8D), Mask Type (0x8E) and Leak Alert
   (0xB3) all live in `TS`. A flags byte at **0x8A** carries the "Auto" states that have no
   numeric encoding (bit0 ramp, bit2 humidifier, bit5 I Sens, bit6 E Sens) — which is why
   Ramp reads "Auto" and no `0xFF` sentinel could be found. An earlier round of single-byte
   `SS` probes therefore produced no change on any of seven bytes; those candidates were all
   red herrings.
2. **The IDX per-day `TS` block uses the same layout as the `.set` `TS` block.** A previous
   note claimed otherwise, inferring a different format purely from the values differing
   night to night. They differ because the settings genuinely changed over time.

Also corrected: the `0x30`–`0x32` triple was correctly located but mis-assigned. The order
is I Sens (0x30), E Sens (0x31), Pres. Response (0x32).

### Change

Settings now come from **this night's own `TS` block at IDX `record+0x280`**, with `.set` as
a fallback for days whose record carries no such block. `.set` holds only the device's
*current* configuration, so using it relabels every historical night with today's values.
That is not hypothetical: the bilevel reference card records **13 settings changes across 19
nights**, and a G3 A20 card changed *mode* (AutoCPAP → CPAP → AutoCPAP) mid-history — which
`.set` alone would have hidden entirely.

All four modes are decoded (CPAP, AutoCPAP, S, AutoS) plus the shared comfort settings.
A single `DecodeTsBlock()` serves both sources since the layout is identical. Each mode
range-checks its pressures and falls back to the previous inferred behaviour on rejection;
verified that all 19 and all 172 nights of the two reference cards decode without rejection.

**Applies to all G3X devices**, not just the E5 — the format is shared, confirmed on both
reference cards.

**Supporting changes:**

- New `Pres. Response` channel (`BMC_CHANNEL_IDX + 34`): Standard / Soft / Fast.
- `BMC_ISENS` / `BMC_ESENS` converted from INTEGER to LOOKUP so the named levels
  (Very Low … Very High) and "Auto" display properly. Values with no registered option
  still render as a bare number, so the legacy loader's 1–8 index is unaffected.
- Sensitivity and rise-time fields now use **-1** as the "not known" sentinel rather than 0,
  because 0 is a real value for both (Auto sensitivity, minimum rise time). Guards changed
  from `> 0` to `>= 0` accordingly.
- **Air tube type is now suppressed unless actually decoded** (new `AirTubeTypeKnown` flag,
  set by the legacy IDX parser only). No offset for it is known in the G3X `TS` layout, and
  the field's zero default is itself a valid option ("Normal 22mm") — so it was reporting a
  device set to 15 mm as 22 mm. The legacy BMC loader still publishes it as before.

---

## 2026-07-29 — BMC E5 B25A Plus registered as a tested device (no longer warns on import)

**File:** `oscar/SleepLib/loader_plugins/bmcg3x_loader.cpp` (`Open()`)

Not a defect — the "untested firmware" and "untested model" dialogs were behaving correctly,
but the device has now been validated, so it belongs on the tested lists.

Added to the known-firmware test: `E5-1.02.` (user-facing version from the `.log`, e.g.
`E5-1.02.05.02`) and `E5-1.SC.00.` (the IDX internal build string used as a fallback when
the `.log` is unavailable, e.g. `E5-1.SC.00.22.22`). Added to the known-model test:
`E5 B25A Plus`.

Verified against both reference cards: the E5 now matches on `.log` version, IDX fallback
and model; the G3 A20 is unchanged. Genuinely new configurations still warn — checked that
`E5-2.00.01.00`, `E5-1.05.00.00`, `G3-3.01.00.00` and model `G3 C30` all still fail the
test, so the prefixes are narrow enough to keep flagging unseen firmware families.

Validation covering this device: AutoS settings decoded from `.set` and confirmed 4/4
against PAP-Link, leak field and scale calibrated, waveform and EVT import exercised over
19 nights.

---

## 2026-07-29 — All BMC device settings vanish after creating a profile (run-once guard vs schema reset)

**Files:** `oscar/SleepLib/loader_plugins/bmc_loader.cpp` (`initChannels()`),
`oscar/daily.cpp` (`OXI_SPO2Drop` exclusion)

**Symptom:** On a BMC machine, Daily → Device Settings listed only Min EPAP, Max IPAP and
PS, plus a single blank row showing `0.00`. Everything BMC-specific — BMC Mode, Air Tube
Type, Auto On, Auto Off, Humidifier, Leak Alert, Mask, Ramp Time, Reslex, Reslex Mode,
Reslex Availability, SmartB — disappeared. The three surviving rows are `CPAP_EPAPLo`,
`CPAP_IPAPHi` and `CPAP_PS`, whose labels happen to read "Min EPAP", "Max IPAP" and "PS";
no BMC channel was displayed at all.

**Root cause:** `BmcLoader::initChannels()` was guarded by a file-static
`bmc_channels_initialized` flag that made it a no-op after the first call.

`schema::resetChannels()` (schema.cpp) does `done()` — which **deletes every registered
Channel** and clears the list — then `init()`, then re-invokes `initChannels()` on every
registered loader to rebuild them. The guard turned that rebuild into a no-op for BMC, so
the channels were destroyed and never recreated. For the rest of the session
`schema::channel` had no entry for `0xe930`–`0xe951`; every BMC setting resolved to a null
channel with an empty label.

Daily's Device Settings list is keyed by label (`other[schema::channel[code].label()]`), so
all ~13 BMC settings collapsed onto the single key `""` — one blank row showing whichever
was processed last. That is the stray `0.00`.

`resetChannels()` runs when a **profile is created** (`profiles.cpp:1559`) and from the
**"reset channel defaults"** button (`preferencesdialog.cpp`). So the trigger was simply
creating a second profile in a running OSCAR session.

It also persisted: `Profile::saveChannels()` serialises `schema::channel`, so the new
profile's `channels` table was written without the BMC entries — 213 rows against 247 in a
profile created before the reset, the difference being exactly the 34 BMC channels.

**Fix:** removed the guard. BMC was the only loader that had one; every other loader
re-registers correctly on reset. Registration still happens exactly once per cycle because
`BmcG3xLoader::initChannels()` is deliberately empty (the two loaders share channels), and
`schema::ChannelList::add()` already rejects duplicate ids and codes.

No data migration is needed for profiles saved while broken: `loadChannelsFromDatabase()`
only *applies* stored rows onto schema channels, so missing rows simply fall back to the
code defaults, and the next `saveChannels()` rewrites the full list.

**Also in this change:** `OXI_SPO2Drop` is now excluded from the Device Settings list.
`calcSPO2Drop()` (`calcs.cpp:1560`) parks the calculated SpO2 *baseline percentage* in
session settings under that key; rendered as a device setting it picked up the flag
channel's label and units and displayed as "SD  96.00 Events/hr" — a percentage shown as an
event rate. It appears for any device reporting SpO2 (the BMC loader creates `OXI_SPO2`
lists when the packet carries it) and is presented properly as "SpO2 Baseline Used" in the
Oximeter Information panel. Note that panel only renders when a separate `MT_OXIMETER`
machine exists, so for a CPAP-reported SpO2 the baseline may now not be shown anywhere.

---

## 2026-07-29 — BMC G3X leak scale was G3-specific, overstating E5 leak by ~60%

**File:** `oscar/SleepLib/loader_plugins/bmcG3xDataParsing.cpp`
(`G3xLeakScaleTenthsPerRawUnit()`, `ConvertG3xLeakRawToTenths()`)

**Symptom:** After the zero-sample fix (same date, below), the E5 B25A Plus leak graph was
much improved but still read high against PAP-Link — a visually stable stretch showed
~3.5 L/min in OSCAR against ~2 in PAP-Link, and mean leak 1.10 against 0.70.

**Root cause:** the `raw × 0.16 = L/min` factor was calibrated against PAP-Link on a Luna
G3X (config `110A40113`, firmware G3-2.SC.72.01) and then applied to every G3X device. It
is not correct for the E5 platform.

**Fix:** `G3xLeakScaleTenthsPerRawUnit()` now takes the firmware version and returns a
platform-scoped factor — 0.10 L/min per raw unit for `E5` firmware, the confirmed 0.16 for
everything else, with the existing `OSCAR_BMC_G3X_LEAK_SCALE` override still applying to
any device. G3 devices are unaffected.

**Derivation:** 0.10 comes from the two measures that do not depend on how the two programs
define percentiles or treat mask-off periods — mean leak (PAP-Link 0.70 against a raw mean
of 6.881 → 0.1017) and a direct stable-section graph reading (~2 L/min at ~21.9 raw units →
~0.091). The same night's 95th percentile implies 0.12 and its maximum implies 0.051, but
neither is usable: PAP-Link's reported maximum of 11.2 L/min is below the raw peak under
*any* single linear scale, so its tail statistics are evidently smoothed or exclude
mask-off time. Smoothing was ruled out as the sole explanation because a moving average
preserves the mean and the means differ (verified over 5 s–300 s windows).

**Expected residual:** after this change OSCAR's mean and graph levels should match
PAP-Link closely; its 95th percentile will read slightly low (2.50 vs 3.00) and its maximum
distinctly high (22.0 vs 11.2) for the reason above. That gap is a difference in statistic
definition, not in the underlying signal.

**Confidence: medium** — one card, one night, one PAP-Link readout. See
`Notes/Formats/BMC/G3X/leak_field_analysis.md` for the full calibration table. A second E5
sample would confirm whether 0.10 is exact.

---

## 2026-07-29 — BMC G3X reported invented device settings instead of reading the .set file

**Files:** `oscar/SleepLib/loader_plugins/bmcG3xDataParsing.cpp` / `.h`
(new `BmcG3xData::ApplySetFileSettings()`), `oscar/SleepLib/loader_plugins/bmcDataParsing.h`
(new `BmcMachineSettings::AutoS_PS`), `oscar/SleepLib/loader_plugins/bmc_loader.cpp`

**Symptom:** On a BMC E5 B25A Plus (a bilevel machine), OSCAR's Device Settings disagreed
with PAP-Link on nearly every row — mode shown as AutoCPAP rather than AutoS, max pressure
10.89 rather than Max IPAP 15.0, initial pressure 7.5 rather than Initial EPAP 5.5, PS
absent, and spurious "Max APAP"/"Min APAP" rows that do not apply to this mode.

**Root cause:** `BmcG3xData::ReadDateSession()` never opened the `.set` file. It zeroed
`BmcMachineSettings`, hard-coded `Mode = BmcMode::CPAP`, then *inferred* pressures from the
IDX **observed daily pressure summary** and re-labelled the mode `AutoCPAP` whenever the
observed max exceeded the observed min. Every other setting stayed at its zeroed default,
which is why mask type, tube type, auto on/off and ramp all showed as defaults. The value
`10.89` was itself the tell: real BMC settings are always multiples of 0.5 cmH₂O.

**Fix:** new `ApplySetFileSettings()` decodes the `.set` file and overrides the inference.
Format decode and cross-validation are documented in
`Notes/Formats/BMC/G3X/BMC_G3X_SET_FORMAT.md`. The active mode is read from `SS[0x1C]`, and the
**last** `TS` block carrying that mode is authoritative (the file holds a stale snapshot
first, then the live per-mode table — PAP-Link matched the last block, not the first).

Scope is deliberately limited to **AutoS**, whose four pressure fields were confirmed
exactly against a PAP-Link readout of the same card (Min EPAP 7.5, Max IPAP 15.0, Initial
EPAP 5.5, PS 3.5). CPAP/AutoCPAP/S field offsets are decoded but have no ground-truth
confirmation, so those modes keep the existing inferred behaviour and existing G3 A20 /
B20A users are unaffected — verified by simulating the parse against the G3 A20 reference
card, which reports AutoCPAP and correctly falls through.

`AutoS_MinIPAP` is derived as `minEPAP + PS` (exact for a fixed-PS mode) since no confirmed
field carries it. A pressure range check guards against a corrupt block, falling back to
the inferred settings with a warning.

**Also fixed:** the AutoS branch of `bmc_loader.cpp` hard-coded `settings[CPAP_PS] = 0`
while mapping the session to `MODE_BILEVEL_AUTO_FIXED_PS` — a *fixed pressure-support*
mode — so PS never displayed. It now reports the configured value. Parsers that cannot
recover PS leave the new `AutoS_PS` field at 0, preserving previous behaviour for the
legacy BMC loader.

---

## 2026-07-29 — BMC leak statistics inflated; G3X leak field flipped between nights

**Files:** `oscar/SleepLib/loader_plugins/bmc_loader.cpp` (`BmcLoaderTask` waveform loop),
`oscar/SleepLib/loader_plugins/bmcG3xDataParsing.cpp` / `.h`
(new `BmcG3xData::ResolveLeakFieldOffset()`)

**Symptom:** On a BMC E5 B25A Plus card, OSCAR's Leak Rate graph had the same shape as
PAP-Link's but consistently higher numbers. For one night PAP-Link reported avg 0.7,
median 0.0, 95th 3.0 L/min while OSCAR reported W.Avg 5.03, median 3.7, 95th 12.50,
99.5th 35.20 L/min, min 0.2.

### Cause 1 — zero-leak samples were discarded (all BMC devices)

`bmc_loader.cpp` added leak events only when the sample was non-zero:

```cpp
if (wLeak && bmcWaveform.Raw.Leak > 0)
    wLeak->AddEvent(timestamp, bmcWaveform.Raw.Leak);
```

A leak reading of zero is a **valid measurement** — the mask is sealing perfectly. On the
reference card **66.9% of samples read zero**, so every leak statistic was computed over
only the worst third of the night. Two independent confirmations that this was the cause:

- The all-samples median is **0.00 on 17 of the 19 recorded nights**, matching PAP-Link
  exactly. OSCAR's reported median of 3.7 is arithmetically impossible unless zeros were
  excluded, and sits inside the non-zero-only median range (1.60–8.64).
- OSCAR's reported minimum of 0.2 L/min is exactly raw 1 (`1 × 1.6` tenths, rounded) — the
  smallest value that can pass a `> 0` test.

The field (0x52A) and the 0.16 L/min-per-raw-unit scale were already **correct**; neither
was changed. Recomputing with zeros restored puts several nights on PAP-Link's profile,
e.g. 2026-07-18 → avg 0.56 / median 0.00 / 95th 3.20 vs PAP-Link 0.70 / 0.00 / 3.00.

**Fix:** store every leak sample. The `> 0` test was really guarding against firmware that
never populates the field at all (where an all-zero channel would falsely advertise a
perfect seal), so that condition is now evaluated **once per session** — if no sample in
the session is non-zero, the channel is not created, otherwise all samples are stored.

*Scope note:* this code is shared by the legacy BMC and G3X loaders, so it corrects leak
statistics for **all** BMC devices, not only the E5. The change is correct for both — zero
leak is a valid reading regardless of device — and the per-session guard preserves the
existing "no channel at all" behaviour for devices that never report leak.

### Cause 2 — leak field re-probed per day, and flipped (G3X only)

`ReadDateSession()` chose between offsets 0x52A and 0x568 by sampling **the first 200
packets of the day being read**, once per day. Which field a device populates is a property
of its firmware and cannot change overnight.

On the E5 card the non-zero fraction of 0x52A sits near the 10% decision threshold — 11.5%
to 25% on most nights, but 3%–5% on four of nineteen — so the probe selected **0x568 on
2026-07-08, 07-09, 07-17 and 07-20** and 0x52A on the other fifteen. Since 0x568 carries a
~15.7 L/min pressure-independent baseline while 0x52A sits near zero, the leak graph jumped
between two unrelated signals from one night to the next on the same device and mask.

**Fix:** new `ResolveLeakFieldOffset()` resolves the offset **once per device** and caches
it. Firmware-string selection is unchanged for recognised G3 versions; when the version is
not recognised the probe now samples up to 2000 packets from each of the first 5 days
instead of 200 packets from one. On the reference card that gives 18.7% aggregate (vs
per-day figures ranging 6.0%–46.0%), a stable and correct 0x52A for all 19 nights. The
selection is now logged with `qDebug()` unconditionally — once per import, not per day.

**Not a regression of the 0x568 analysis:** `Notes/Formats/BMC/G3X/leak_field_analysis.md`
concluded that 0x568 is not unintentional leak and that unintentional leak is unrecoverable
for SC.74+ firmware. That still holds. The E5 is unaffected by it because its 0x52A field
is **live**, so it has genuine unintentional leak available.

---

## 2026-07-28 — BMC G3X reported a garbled firmware version on non-G3 devices

**Files:** `oscar/SleepLib/loader_plugins/bmcG3xDataParsing.cpp`
(`ParseMachineInfo()`, `ReadAscii()`), `oscar/SleepLib/loader_plugins/bmcg3x_loader.cpp`

**Symptom:** Importing a BMC **E5 B25A Plus** card, OSCAR's "untested firmware" dialog
reported the version as `E5-1.SC.00.22.22ÿÿÿ` (transcribed by the reporting user as
"ES-1.SC.22.22yyy"). The real user-facing firmware version is `E5-1.02.05.02`.

**Root cause — two independent defects:**

1. `ParseMachineInfo()` located the user-facing version in the `.log` file with a hard-coded
   literal search for `"G3-2."`. That prefix is the Luna **G3** platform tag; the E5 platform
   writes `E5-1.02.05.02`. The search therefore failed on every non-G3 device and silently
   fell through to the fallback — the *internal SC build string* at IDX 0x0345, which is a
   different identifier that neither PAP-Link nor the device display ever shows.

2. `ReadAscii()` truncated only at NUL. BMC pads these IDX fields with **0xFF** (erased-flash
   filler), and `QString::fromLatin1()` maps 0xFF to U+00FF, appending a run of `ÿ` to the
   value. `.trimmed()` does not remove them. This affected the fallback path above and any
   other 0xFF-padded field.

**Fix:**

- Match a general platform version token
  (`[A-Za-z][A-Za-z0-9]-[0-9]+(?:\.[0-9]+){2,}`) instead of the literal `"G3-2."`, so any
  BMC platform reports its real firmware version.
- Widen the `.log` scan from 6 KB to 64 KB. The token sits at 0x1620 on the E5 sample —
  inside the old 6 KB window, but with almost no margin. Verified on both reference cards
  that this token is the *only* text in the entire log matching the pattern, so the wider
  scan cannot introduce a false positive.
- Truncate `ReadAscii()` at the first NUL **or** 0xFF.

**Verified:** against the E5 B25A Plus reference card → `E5-1.02.05.02`, and the G3 A20
reference card → `G3-2.12.54.13`, i.e. unchanged for existing G3 devices.

**Also in this change (requested enhancement, not a bug):** the "untested firmware" and
"untested model" conditions in `BmcG3xLoader::Open()` now also emit `qWarning()` to the
debug log. Previously they raised a modal dialog only, so a support request or bug report
containing a debug log carried no record of the condition.

**Follow-up (2026-07-29):** the same report noted that device settings differed from
PAP-Link (mode shown as AutoCPAP rather than AutoS, wrong max pressure, missing PS). That
was a separate defect — the G3X parser never read the `.set` file — and is fixed in the
2026-07-29 entry above; see `Notes/Formats/BMC/G3X/BMC_G3X_SET_FORMAT.md` for the format decode.

---

## 2026-07-26 — Qt file-dialog strings untranslated again (oscar_qt_*.qm never compiled or deployed)

**File:** `oscar/oscar.pro` (translation compile/copy block, lines ~207-235)

**Symptom:** In the "Find your CPAP data card" folder picker shown when importing from an SD
card, the accept button ("Choose"/"Open"), the Cancel button and the "Files of type:" filter
field stayed in English while the rest of OSCAR was translated. Reported for French; the same
applied to every language. This is a regression of the 2026-03-17 fix.

**Root cause:** The supplemental Qt catalogues under `Translations/qt/*.ts` were never
compiled or deployed by the build.

1. `EXTRA_TRANSLATIONS` (oscar.pro:210) is only acted on by qmake's `lrelease` CONFIG
   feature, which this project does not enable — so the assignment was inert.
2. The hand-rolled lrelease loop (oscar.pro:216) iterated `TRANSLATIONS` only, i.e.
   `Translations/*.ts`, never the `qt/` subdirectory.
3. `TRANSLATIONS_FILES` — the list copied to `$$OUT_PWD/Translations` on Windows/Linux and
   into `Contents/Resources/translations` on macOS, and from there picked up by
   `Building/Windows/deploy.bat` — was accumulated inside that same loop, so even a manually
   compiled `oscar_qt_*.qm` would not have been deployed.

Because `*.qm` is gitignored, the `oscar_qt_*.qm` files present locally were one-off
artefacts from a manual lrelease run on 2026-05-30, made *before* the `.ts` sources were
regenerated on 2026-06-01. Decompiling the deployed `oscar_qt_fr.qm` (2349 bytes) showed it
held no `QFileDialog`, `QPlatformTheme` or `QDialogButtonBox` context at all — only leftover
OSCAR widget contexts (`MainWindow`, `NewProfile`, …) from a still earlier workaround. So
`initTranslations()` loaded a catalogue that could not translate a single Qt-internal string.
On a clean clone the files would not exist at all and the load would simply fail.

The affected strings are Qt's own: the accept button is `QFileDialog::tr("&Choose")` in
`Directory` file mode (`qfiledialog.cpp:650`), the filter label is
`QFileDialog::tr("Files of type:")`, and Cancel comes from
`QPlatformTheme::defaultStandardButtonText()` via `QDialogButtonBox`. None can be reached by
OSCAR's own `.ts` files. They matter here because `nativeDialogOption()` deliberately forces
the Qt-rendered dialog whenever the OS UI language differs from the OSCAR language.

**Fix:** Added `ALL_TRANSLATIONS = $${TRANSLATIONS} $${EXTRA_TRANSLATIONS}` and drove the
existing lrelease loop from it, so the `qt/` catalogues are compiled to
`oscar/translations/` and appended to `TRANSLATIONS_FILES` alongside the main catalogues.
`EXTRA_TRANSLATIONS` remains excluded from lupdate scanning, so lupdate still cannot
overwrite the pre-translated Qt strings. All 30 catalogues now compile to ~4-6 KB with the
`QPlatformTheme` and `QFileDialog` contexts present (`oscar_qt_en_UK.qm` is 33 bytes, as
`-removeidentical` correctly strips English-to-English entries).

---

## 2026-07-25 — CSV Export Wizard: last day too early (ImportContext loaders skip just-imported days in daily_summaries) (#239)

**Files:** `oscar/SleepLib/importcontext.cpp` — `ImportContext::Commit()`;
`oscar/SleepLib/session.h` — added `Session::night()` getter;
`oscar/SleepLib/profiles.cpp` — `Profile::LoadMachineData()`

**Symptom:** The CSV Export Wizard's auto-selected date range ends several days before the
profile's real last day (first report: 7/4 vs 7/8; reproducing database: 7/15 vs 7/22).
The Daily page, Statistics, Version 1 CSV Reports and Profile backup all show the correct
last day. Manually widening the range does not help — because the wizard also draws its
rows from `daily_summaries`, the missing days export nothing.

**Why only the wizard:** it is the only consumer that reads exclusively from the
`daily_summaries` table (`report_exporter.cpp:1047` for the range, `:513` for the rows);
everything else reads the in-memory `daylist`/sessions. So a stale `daily_summaries` surfaces
only there.

**Root cause (import ordering):** `daily_summaries` had a clean *tail gap* — the days added
by the most recent import had enabled sessions but no summary row. Forensics on the
reproducing database (`OSCAR20_Data tschalk`, profile "Ton") showed all 1030 summary rows
stamped with the exact last-import time (`calculated_at = 2026-07-23 09:44:36`) yet none for
2026-07-16..22: the import's single summary pass ran but recomputed only the *pre-existing*
days and skipped the ones it had just added.

The DreamStation loader (PRS1) uses the **ImportContext** path: `ctx->AddSession()` only
stashes sessions in `m_sessions`; `Machine::AddSession()` — which inserts the new days into
`mach->day`/`daylist` — is deferred to `ctx->Commit()` (`importcontext.cpp`), called from
`importCPAP()` (`mainwindow.cpp:985`) *after* `loader->Open()` returns. But the only summary
pass, `calculateDailySummaries()` inside `finishAddingSessions()` (`machine_loader.cpp:87`),
runs *inside* `Open()` — before those days exist in `mach->day` — and nothing recomputes
after `Commit()`. So the just-imported days never got a row during import. ResMed adds
sessions with `mach->AddSession()` *during* parsing, and the legacy `addSession()` loaders
(icon/intellipap/sleepstyle) add in `finishAddingSessions()`'s own loop before its recompute,
so both add-before-recompute and are unaffected. Only the two ImportContext loaders — **PRS1
(Philips) and Prisma (Löwenstein/Weinmann)** — exhibit it.

It never self-heals because the load-time rebuild only fired when the table was *completely
empty* — `if (existingCount == 0)` (`profiles.cpp:1064`); a partially populated table was
assumed complete. (This also explains the differing gap sizes: the gap equals the day-span of
each profile's final import, not a fixed offset.)

**Fix (two parts):**

1. *Import-time (primary):* `ImportContext::Commit()` now collects the OSCAR days that
   received sessions (via the new `Session::night()`, valid once `AddSession()` has assigned
   it) and, after the `Machine::AddSession()` loop, calls
   `DailySummaryRepository::calculateAndStore(profileId, date)` for each. The days are now in
   `daylist` with valid in-memory summaries (`UpdateSummaries()` already ran in
   `ctx->AddSession()`; only raw events were trashed), so they compute correctly, within the
   import transaction. Scoped to the imported dates, so cost is proportional to the import,
   not the whole history, and only ImportContext loaders (PRS1, Prisma) are touched.

2. *Load-time (safety net):* `Profile::LoadMachineData()` now reconciles instead of only
   rebuilding an empty table — it counts summary-*eligible* in-memory days (enabled
   CPAP/oximetry/sleep-stage/position, mirroring `calculateDailySummaries()`'s machine-type
   filter) and, only if that exceeds the stored row count, reads the existing summary dates
   once and fills any missing eligible day. Healthy launches stay cheap (an in-memory
   `daylist` scan, no extra DB work beyond the `countDays()` already done). This self-heals
   every already-affected database in the field on next launch.

---

## 2026-07-25 — Prisma Smart: impossible leak redline percentage and invisible pressure trace

**Files:** `oscar/SleepLib/session.cpp` — `Session::timeAboveThreshold()`,
`oscar/Graphs/gLineChart.cpp` — accelerated waveform plot

Two unrelated defects, both surfaced by a Prisma Smart import
(`c:/oscar/Testfiles/shouldercentral`, device 0040151735). Neither is Prisma-specific;
Prisma just happens to record these channels in the shape that exposes them.

### 1. "Time over leak redline" exceeds 100%

**Symptom:** The Daily page Statistics panel reported values such as 20,764.12% for a
figure that cannot exceed 100%.

**Root cause:** `Session::updateCountSummary()` builds `m_timesummary` with two different
units. The `EVL_Event` branch accumulates **seconds** (`len = (time - lasttime) / 1000L`),
while the `EVL_Waveform` branch accumulates **milliseconds** (`timesum[key] += count *
rate`, where `EventList::rate()` is ms per sample). Every other consumer — `wavg()`,
`percentile()`, `calculatePercentiles()` — uses these weights as ratios, so the
inconsistency cancels and had gone unnoticed.

The fast path added to `Session::timeAboveThreshold()` reads them as absolute seconds and
divides by 60. Prisma records leak as `AddWaveform(CPAP_Leak, "LeakFlowBreath")`, a 1 Hz
waveform, so `rate` is 1000 and the result is inflated exactly 1000×. The reported
20,764.12% is a true 20.764%. Any waveform-backed leak channel is affected, not just
Prisma; the older `EVL_Event` loaders were correct by accident.

**Fix:** Take the *fraction* of summary weight above the threshold — unit-agnostic, so it
is right for both branches — and scale it by the channel's recorded span from
`m_firstchan`/`m_lastchan`. Those endpoints are populated by `UpdateSummaries()` (which
calls `first(id)`/`last(id)` for every channel) and persisted as
`session_channels.first_time`/`last_time`, so the disk-avoiding optimisation is retained.
If a channel has no usable span the code falls through to the exact event-based
calculation rather than returning a mis-scaled figure. No schema change; existing
databases give correct numbers without reimport.

### 2. Pressure graph draws only the step transitions

**Symptom:** The Daily pressure graph showed vertical lines at each pressure change with no
horizontal segments in between.

**Root cause:** Same underlying flaw as the 2026-05-21 DV6 fix below, which was patched in
the loader rather than the renderer, so it resurfaced. Prisma adds pressure via
`AddWaveform(CPAP_EPAP, "EPAP")` / `AddWaveform(CPAP_IPAP, "IPAP")`; both are 1 Hz signals
in the `.wmedf` EDF (confirmed from the sample header). At full-night scale `gLineChart`
takes the accelerated path, which reduces each pixel column to a min/max Y pair and emits
one vertical line per column with nothing joining adjacent columns. Where pressure is
constant, `min_py == max_py`, giving a zero-length line that Qt does not render — so the
flat runs vanished and only the steps, where min ≠ max, remained visible.

**Fix:** In the accelerated column loop, join each column to the previous one, clamping the
connector to the nearer end of the current column's range so no spurious spike is drawn.
Columns that received no samples (still holding the `x = height, y = 0` sentinel) are now
skipped instead of drawing a bogus full-height line. Dense waveforms such as flow rate are
visually unchanged, since their min/max bars already overlap; the connector only fills the
sub-pixel gap along the envelope. Fixing this in the renderer covers every loader and
every slowly-changing waveform channel, and needs no reimport.

**Do not "fix" the leading zero on Prisma pressure channels.** With the trace rendering
correctly, each session appears to start at 0 hPa, which looks like the ResMed
session-boundary zero (#229 below) and invites the same leading-sample trim. It is not the
same thing. Decoding the `.wmedf` signals directly shows `IPAP`/`EPAP` opening
`0, 1, 2, 3, 4, 5` hPa and the 2 Hz `Pressure` signal opening `0, 0.5, 1.0, 1.5, 2.0, 2.5`:
the device records its own blower spin-up, and the zero is the genuine first point of that
ramp, not end-of-data padding. Zooming in far enough shows a steep slope rather than the
vertical line it resembles at full-night scale. A trim was written and reverted once this
was confirmed; the samples are real therapy data and belong in the record.

---

## 2026-07-23 — BMC legacy loader: uninitialized session duration freezes import and corrupts the last day

**Files:** `oscar/SleepLib/loader_plugins/bmcDataParsing.h`,
`oscar/SleepLib/loader_plugins/bmcDataParsing.cpp` — `BmcData::ReadDateSession()`,
`oscar/SleepLib/calcs.cpp` — `calcAHIGraph()`

**Symptom:** Importing from a legacy BMC device stalls for a minute or more on the final
day, long enough for the desktop to raise an "application not responding" dialog. The day
imports with an absurd mask-on time (Welcome page: "Your device was on for 13277569 hours,
4 minutes and -8 seconds") and the Daily page shows no waveforms or event graphs.
Re-running the import re-processes the same day and succeeds roughly three times in four.
The debug log shows:

```
Session::StoreEventsToDatabase() - Skipping oversized event list channel 4374 index 0
  count 2080111177 estimated 12480667062 bytes — corrupted source data
```

**Root cause:** `BmcUsrSession::DurationMinutes` had no default initializer and
`BmcUsrSession::BmcUsrSession()` is empty. `ReadHistoricSession()` assigns it from USR
offset `0x0f`, but `ReadInProgressSession()` — which parses the currently-recording night —
never does, so the field held indeterminate stack data. `ReadAllSessions()` appends the
in-progress session last, making it the final `SessionLink` and therefore the last day
imported.

`ReadDateSession()` then extended the session window with
`StartTimestamp.addSecs(DurationMinutes * 60)` (added in `f1b48793` to recover events when
the waveform ring buffer wraps), pushing `EndTimestamp` centuries into the future.
`Session::UpdateSummaries()` calls `calcAHIGraph()`, which walks `first`→`last` in 60 s
steps (30 s in the `for` increment plus 30 s again in the body), calling `rangeCount()` and
`AddEvent()` on every pass. One event per minute means the resulting event count equals the
bogus duration exactly: the logged `count 2080111177` is the garbage `int` itself
(`0x7BFBFA49`), and `2080111177 × 6 = 12480667062` matches the logged blob estimate to the
byte. That single loop accounts for the multi-minute stall (the non-threaded import path in
`machine_loader.cpp:139` runs on the GUI thread), the ~12 GB allocation, the rejected blob,
the nonsensical mask-on hours, and the empty Daily graphs — the session's real waveforms are
present but drawn across a 3,955-year x-axis. The intermittency is simply uninitialized
memory differing between runs.

**Fix:** `DurationMinutes` now defaults to 0, and `BmcData::ReadDateSession()` discards any
value outside 0–`kBmcMaxSessionDurationMinutes` (48 h) with a warning before it can reach
`EndTimestamp`. Default initializers were also added to the remaining POD members of
`BmcUsrSession`, `BmcIdxEntry`, `BmcWaveformCrumb`, `BmcDateSession` and
`BmcMachineSettings` — the last is default-constructed and used as-is by
`ReadDateSession()` when `AllMachineSettings` is empty, which would otherwise put
indeterminate pressures and modes into Device Settings.

As defence in depth, `calcAHIGraph()` now refuses to build the graph for any session
spanning more than a week, so a corrupt range from any loader can no longer freeze the UI
or exhaust memory. `BmcG3xData` derives from `BmcDataParser`, not `BmcData`, and has its
own `ReadDateSession()`, so the G3X loader is unaffected apart from the shared structs now
being zero-initialized.

**Verifying the fix — the duration warning is not the signal to look for.** The
`ignoring implausible USR duration` warning will *not* fire on the path that caused this
bug. `DurationMinutes` now defaults to 0 and `ReadInProgressSession()` still never assigns
it, so the value stays 0, and 0 passes the clamp cleanly — the default initializer resolves
the problem upstream of the range check. The clamp is belt-and-braces for a corrupt
*historic* record, where the field is read as a `quint16` and can therefore arrive anywhere
in 0–65535; only 2881–65535 trips the 48-hour limit.

The actual confirmation is negative evidence: no `Skipping oversized event list channel
4374` in the debug log, no multi-minute stall on the final day, sane mask-on hours on the
Welcome page, and waveforms and event graphs present in Daily view. Because the pre-fix
behaviour was already correct in roughly three runs out of four, a single clean import
proves very little — repeat the import several times with OSCAR restarted between runs,
since restarting is what re-rolls the stack layout that supplied the garbage value.

Days corrupted by earlier imports self-heal without intervention: `Open()` sets
`firstImportDay = mach->LastDay()` and re-imports from there, so a previously-in-progress
day is re-read as a historic record with a valid duration on the next import. A purge and
full re-import clears anything that somehow persists.

**Follow-up audit (same day):** the G3X loader was swept for the same defect class. Its own
code is clean — `G3xSampleValues`, `G3xTimedSampleUpdate`, `G3xRawRespEvent`, `G3xDiagRow`
and `G3xDayEntry` all carry full default initializers, `BmcG3xLoader` has no data members,
and every event/snapshot construction site assigns every field.

One latent gap was found in the shared packet struct that G3X populates:
`BmcWaveformPacket(char*)` zeroed `Flow`, `PressureWave` and `FlowAbnormality` for both the
plain and `Raw` copies but not `MaskPressure`, leaving those 50-element arrays indeterminate
whenever `ApplyFlowWaveformFromG3xPacket()` returns early (null pointer, or a packet shorter
than `requiredSize`) and for the synthetic fallback packet at `bmcG3xDataParsing.cpp:1624`,
which never calls it. No reader exists today — `bmc_loader.cpp:498` sources
`CPAP_MaskPressure` from `Raw.PressureWave` — so this was never a live bug, but both arrays
are now zeroed in the constructor.

`BmcRespiratoryEvent::{EventType, DurationSeconds}` and `BmcFlowLimitEvent::{Grade,
DurationMs}` were also given defaults. Both are correctly assigned at every current site, so
behaviour is unchanged; each is default-constructed and then filled by a `switch` with no
`default:` arm (`bmcDataParsing.cpp:202`, `bmcG3xDataParsing.cpp:918`), so one added message
type would have made them indeterminate. `Unknown` is a safe default — `bmc_loader.cpp:379`
already logs and drops it.

`MessageItem32/24/16` were left alone: each has a value constructor setting every member and
no default constructor, so they cannot be default-constructed. `BmcWaveformPacketStruct` was
also left alone — it is a `#pragma pack` overlay only ever reached by casting a raw buffer,
never instantiated.

---

## 2026-07-22 — Overview AHI/RDI graph labelled "AHI" when the profile is set to RDI

**File:** `oscar/Graphs/gAHIChart.cpp` — `gAHIChart::afterDraw()`, `gAHIChart::tooltipData()`

**Symptom:** With Preferences → Event index set to RDI, two labels on the Overview page's
AHI/RDI graph still read "AHI": the min/mid/max summary line drawn above the graph, and the
heading of the per-day hover popup. The numbers themselves were correct RDI values.

**Root cause:** Both strings hardcoded `STR_TR_AHI`. The graph's own title is chosen
correctly in `overview.cpp:277`-`282` (`STR_TR_RDI` vs `STR_TR_AHI`), but the layer that
draws the contents never consulted `p_profile->general->calculateRDI()`. The data was right
because `gAHIChart`'s constructor (`gAHIChart.h:33`-`34`) adds `CPAP_RERA` to `calcitems`
in RDI mode, so both the `afterDraw()` min/med/max and the `tooltipData()` total — each
summed over all slices — already included RERA.

**Fix:** Both sites now select the label with
`p_profile->general->calculateRDI() ? STR_TR_RDI : STR_TR_AHI`. No change to any computed
value.

---

## 2026-07-21 — Daily sidebar: zero-AHI "0.0!" image overlays the Event Breakdown title

**File:** `oscar/daily.cpp` — `Daily::getPieChart()`

**Symptom:** On the Daily page left sidebar, a day with zero scored events shows the
`0.0!` image instead of the pie chart. In 2.0 that image sits ~8px too high and overlaps
the lower half of the "Event Breakdown" section title. Looks correct in 1.7.1.

**Root cause:** Commit `ebb740e7` (2026-05-14, "tighten spacing in Event Breakdown pie
chart section") added `style='margin-top:-8px'` to the section's `<table>` and
`style='margin-top:8px'` to the `<hr/>` below it. That offset was calibrated for the
`values > 0` branch, which emits an empty spacer row
(`<tr><td align=center><b></b></td></tr>`) above the chart image; the spacer absorbs the
pull-up. The zero-AHI branch (`qrc:/docs/0.0.gif`) had no spacer row, so the -8px applied
to the shared table pulled the image straight up into the title.

**Fix:** Hoisted the empty spacer row out of the `values > 0` branch so it is emitted for
both branches, immediately after the `<table>` tag. The table and `<hr/>` styling is
unchanged, so the pie-chart layout is untouched and the `0.0!` image now sits at the same
vertical offset the pie chart occupies.

**Note:** A first attempt instead made the two margins conditional (dropping the -8px /
+8px for the zero-AHI branch, reproducing 1.7.1's plain markup). That build rendered no
`0.0!` image at all. The mechanism was not identified — the emission of the `<img>` tag is
unconditional on the margin change — so the approach was abandoned in favour of the
minimal-delta spacer-row fix above, which leaves the known-rendering markup intact. The
"image missing entirely" symptom turned out to be a separate, pre-existing bug (below).

---

## 2026-07-21 — Daily sidebar: zero-AHI "0.0!" image never shown (2.0 regression vs 1.7)

**File:** `oscar/daily.cpp` — `Daily::getPieChart()`, zero-AHI branch

**Symptom:** On a day with zero scored events, OSCAR 1.7 shows the big `0.0!` image in the
Event Breakdown section; OSCAR 2.0 shows the section title and nothing else. Confirmed by
the reporter on 2026-03-29 with the same data in both versions.

**Diagnosis (instrumented build, ResMed AirCurve 10 VAuto, profile "Blue Dragon 2025"):**
all six sessions on the day were enabled, but `Day::channelHasData()` returned false for
every AHI channel plus RERA/FlowLimit/SensAwake, so `gotsome` was false and the `<img>` tag
was never emitted. Each session's `m_cnt` held only waveform/data channels — key sets were
identical in size to `eventlist`, and the database had 100 `session_channels` rows for
those sessions with **none** for any apnea/RERA/FlowLimit channel.

**Root cause:** Zero-count event channels are not persisted.
`Session::UpdateSummaries()` (`session.cpp:1350`) clears `m_availableChannels` and rebuilds
it *only* from `eventlist` keys. `Session::StoreToDatabase()` (`session.cpp:2887`) then
writes `session_channels` rows only for `m_availableChannels`. A channel that exists in
`m_cnt` with a count of 0 but has no `EventList` — which is what `Session::count()`'s
memoisation at `session.cpp:2095` creates — is therefore dropped. On reload,
`Session::LoadFromDatabase()` (`session.cpp:3138`-`3157`) clears `m_cnt` and repopulates it
solely from `session_channels`, so the zero entries never come back. OSCAR 1.7 serialised
the entire hash (`out << m_cnt;`, `session.cpp:379`), so its zero entries survived the
round trip and `channelHasData()` stayed true.

**Fix:** In the zero-AHI branch, fall back from "did *this day* record the channel" to
"does this day's device report the channel at all", via
`Machine::hasChannel()`. `Machine::m_availableChannels` is the union accumulated over every
session by `Machine::updateChannels()` (called from `AddSession()`, which runs after
`LoadFromDatabase()` in `Machine::LoadSessionsFromDatabase()`), so a device that scores
events on other days qualifies, while a device that never reports them still correctly
shows nothing.

**Not fixed (deliberate):** the underlying persistence gap, tracked as GitLab **#242**
(label `issue`, no fix planned). Making `StoreToDatabase()` write the union of
`m_availableChannels` and `m_cnt` keys would restore 1.7 semantics, but it only takes effect
for sessions saved after the change — existing databases would still need a re-import — and
it adds rows for every session. See #242 for the diagnostic fingerprint if this shape of bug
turns up elsewhere.

---

## 2026-07-08 — 1.x→2.0 import still drops channel customizations: init ordering (#140, reopened)

**Files:** `oscar/main.cpp` — startup sequence in `main()` (schema/loader registration vs. `migrateFromOSCAR()`)

**Symptom:** Importing/migrating an OSCAR 1.x profile (seen with 1.6.0) does not carry over
per-channel customizations (enabled state, colors, custom labels, thresholds,
show-in-overview). The migrated profile silently falls back to schema defaults. Debug log
shows, during import, a "Looking up channel X by name…" + "loadChannels has no idea about
channel X" pair for **every** channel in the old `channels.dat` (128/128 in the reported log).

**Root cause:** A second root cause that #140 (commit `c61e025c`, 2026-05-11) did not
address. #140 correctly rewired the importer to *read* the source `channels.dat`
(`profileimporter.cpp` → `migrateChannelsToDatabase(sourcePath)` →
`loadChannelsFromDat()`), but `loadChannelsFromDat()` resolves each stored entry against the
`schema::channel` registry (`profiles.cpp` ~2958/2962). In `main()`, `migrateFromOSCAR()`
ran **before** `schema::init()` and the loader `Register()`/`initChannels()` calls, so the
registry was empty during import and every lookup returned the empty channel and was
skipped. `saveChannelsToDatabase()` then wrote the (empty) schema, so the
`initializeChannelsFromSchema()` fallback was also bypassed. #140 only touched
`profiles.cpp/.h` and `profileimporter.cpp`, never `main.cpp`, and the ordering was already
inverted at that commit — so the read path #140 added has never actually resolved a channel
during import. (Matches the CLAUDE.md debugging note: search for ALL root causes.)

**Fix:** Moved the schema + loader registration block (`schema::init()` and all
`*Loader::Register()` calls) in `main()` to run *before* the OSCAR 1.x migration block, so
`schema::channel` is fully populated when the importer reads `channels.dat`. `schema::init()`
(guarded by `schema_initialized`) and each loader `Register()` are idempotent, and `p_pref`/
`AppSetting` are already initialized earlier, so the move is side-effect free.
`schema::setOrders()`, device-connection logging, and `Profiles::Scan()` are unchanged.
The original 1.x `channels.dat` is read (not copied/modified), so previously mis-migrated
profiles can be re-imported to recover their customizations.

---

## 2026-07-05 — macOS: jerky/slow graph scrolling after the first view (#235) — PENDING macOS VERIFICATION

**Files:** `oscar/main.cpp` — graphics-engine setup (`GFX_OpenGL` branch, before `QApplication`)

**Symptom:** On macOS (reported: 14.7.5, Intel/AMD Radeon, 2560×1440, 1× DPI) graph
scrolling in OSCAR 2.0/2.0.1 is jerky and slow, worst on the Overview page with several
months of data; OSCAR 1.7 is smooth on the same machine. Tell-tale: whichever graph view
is opened *first* after launch scrolls smoothly, and every view opened afterwards is laggy
(Daily first → smooth; then Overview → laggy; back to Daily → now also laggy).

**Root cause:** OSCAR creates several `QOpenGLWidget` (`gGraphView`) instances — Daily's
`GraphView` + snapshot, Overview's `GraphView`, undocked graphs. In the Qt5 codebase these
shared one GL context via the `QGLWidget(format, parent, shared)` constructor. The Qt6 port
dropped that argument: `gGraphView` passes only `parent` to `QOpenGLWidget`
(`Graphs/gGraphView.cpp:474`), the `shared` pointer is stored but unused for GL, and
`Qt::AA_ShareOpenGLContexts` is never set. Without a shared context, on macOS every view
after the first falls onto a slow per-frame texture read-back/compose path → jerky
scrolling. (High-DPI/Retina was ruled out — reporter is at 1× DPI.)

**Fix (candidate):** Set `Qt::AA_ShareOpenGLContexts` before constructing `QApplication`
(in the `GFX_OpenGL` branch of `main.cpp`) — the Qt6-native equivalent of the old shared
context. **Not yet verified:** cannot be reproduced/tested without a Mac; requires an
x86_64/universal macOS build tested by the reporter (Daily → scroll → Overview → scroll,
and the reverse). Do not consider closed until confirmed on hardware.

---

## 2026-07-05 — Crash on restart: double-free of machine loaders (#234)

**Files:** `oscar/main.cpp` — application shutdown path (before `delete mainwin`)

**Symptom:** Any in-app restart — switching the graphics engine, changing language,
creating a profile (all via `RestartApplication()`) — crashed OSCAR on shutdown with
`EXC_BAD_ACCESS` in `DestroyLoaders()`, reached from `Profiles::Done()` in `main()`.
Reported on macOS 14.7.5 (Intel); the reporter saw the same crash in OSCAR 1.7. A
manual quit-and-relaunch did not crash.

**Root cause:** Machine loaders are parented to `MainWindow` in `Startup()`
(`loader->setParent(this)`) but are owned by the global `m_loaders` list and freed
once by `Profiles::Done() → DestroyLoaders()`. `closeEvent()` un-parents them to keep
ownership single, but `RestartApplication()` exits via `QApplication::exit()` and
never fires `closeEvent()`. On that path `delete mainwin` deletes the still-parented
loaders as child QObjects, and `DestroyLoaders()` then deletes them again — a
double-free (the crash is a virtual-destructor call through a freed vtable). The
non-Mac restart branch calls `QApplication::exit()` too, so the bug is cross-platform.

**Fix:** Un-parent all loaders (`GetLoaders()` → `setParent(nullptr)`) in `main()`
immediately before `delete mainwin` — the single point where `MainWindow` is
destroyed — so loaders are detached regardless of how the event loop exited and are
freed exactly once by `DestroyLoaders()`. The redundant un-parent loop in
`closeEvent()` is left in place (harmless).

---

## 2026-07-03 — SelectProfiles page not cleaned up when last profile is deleted (#233)

**Files:** `oscar/profileselector.cpp` — `ProfileSelector::updateProfileList()`,
`oscar/mainwindow.cpp` — `MainWindow::CloseProfile()`

**Symptom:** Deleting the last remaining profile from the Select Profile page left stale UI
state behind: the profile info group box on the right still showed the deleted profile's
name/details, the main window title bar still showed the deleted profile's name, and the
Open/Edit Profile buttons remained enabled.

**Root cause:** `updateProfileList()` deletes and recreates the model, proxy, and selection
model on every call. A brand-new `QItemSelectionModel` starts with no current index, so no
`currentRowChanged` signal ever fires when the list is rebuilt (there is no prior selection
within that new object to transition from). Since `ProfileSelector::on_selectionChanged()` is
the only place that updates the info panel, group box title, disk space info, and Open/Edit
button enablement, none of those widgets ever got reset — they simply kept whatever they were
last set to before the rebuild. Separately, `MainWindow::CloseProfile()` never reset the window
title, so deleting the active profile (which calls `CloseProfile()`) left the old title in
place; every other `CloseProfile()` call site is immediately followed by `OpenProfile()` (which
sets the title unconditionally) or an app restart, so this had gone unnoticed.

**Fix:** `updateProfileList()` now explicitly resets the info panel and buttons to their
no-selection defaults right after rebuilding the model, then — if a profile is still open —
restores that profile's info via the existing `updateProfileHighlight()` helper (the same
mechanism `OpenProfile()` uses), so profiles opened independently of the currently rebuilt list
aren't blanked out. `CloseProfile()` now resets the window title to its no-profile state; it is
immediately overwritten by `OpenProfile()` when a new profile is opened right after.

---

## 2026-07-03 — machines.data_version never persisted after DataFormatError upgrade/reimport (#232)

**Files:** `oscar/SleepLib/machine.cpp` — `Machine::setInfo()`

**Symptom:** When a loader's data-format version constant is bumped, OSCAR correctly detects
the mismatch on startup and prompts the user to upgrade (`Profile::DataFormatError()`). The
user clicks Yes, data is purged and reimported — but the very next launch shows the exact
same "OSCAR needs to upgrade its database" prompt again, indefinitely. Not loader-specific;
reproduced with both the PRS1 and ResMed loaders.

**Root cause:** Whichever code path updates an already-tracked `Machine` object's info after
a version bump, it only ever updates the in-memory `MachineInfo` — nothing writes the new
version back to the database. Two different idioms hit this, both funneling through
`Machine::setInfo()`:
- `Profile::CreateMachine()`'s reuse branches (matching an already-tracked machine by
  loader+serial, or by machine id after a 1.x serial migration) call `setInfo()` on the
  existing object (used by PRS1, Prisma, and most other loaders via
  `ImportContext::CreateMachineFromInfo()`).
- ResMed, BMC, and BMCG3X loaders instead call `Profile::lookupMachine()` then
  `mach->setInfo(info)` directly, bypassing `Profile::CreateMachine()` entirely.

In both cases the machine already has a database id, so `ImportContext::CreateMachineFromInfo()`
and `Profile::storeMachinesToDatabase()` (called from `Profile::Save()`) skip saving it, and
`Machine::SaveToDatabase()`'s existing-record update path doesn't refresh `dataVersion` either.
The DB row keeps the pre-upgrade version forever, and the stale value is what gets reloaded on
the next launch.

An initial fix placed the persistence logic in `Profile::CreateMachine()` only; it did not
help ResMed (or BMC/BMCG3X) since they never call that function for an already-known machine.

**Fix:** Moved the persistence logic into `Machine::setInfo()` itself — the single function
every one of these paths calls. It compares `info.version` before and after the merge; if it
changed and the machine already has a database id (`m_database_id > 0`), it fetches the
current `MachineData` row and writes the corrected `dataVersion` back via
`MachineRepository::update()`. This covers every loader regardless of which idiom it uses.

---

## 2026-07-03 — First-run migration suggests Documents folder instead of OSCAR 1.x's actual data folder (#231)

**Files:** `oscar/SleepLib/common.h`/`.cpp` (new `findLegacyOscarDataFolder()`),
`oscar/main.cpp` — `migrateFromOSCAR()`, `oscar/importprofile.cpp` — `ImportProfile::getDefaultImportPath()`

**Symptom:** When OSCAR is first run on a computer, it offers to migrate OSCAR 1.x data into
the new database. The folder browser it opens always started at the Documents folder,
forcing the user to manually locate their real OSCAR 1.x data folder, even though OSCAR 1.x
already knows exactly where it is.

**Root cause:** OSCAR 1.x records its active data folder on every launch under key
`Settings/AppData` in the platform-native settings store (registry on Windows, plist on
macOS, ini file on Linux), keyed by its own application name ("OSCAR"). OSCAR 2.0 uses the
same organization name/domain but a distinct application name ("OSCAR 2.0") so the two
versions' settings don't collide — but neither `migrateFromOSCAR()` (first-run flow) nor
`ImportProfile::getDefaultImportPath()` (general Import Profile dialog) ever read 1.x's
value; they only guessed a folder relative to the current OSCAR 2.0 location, or fell back
to Documents/home.

**Fix:** Added `findLegacyOscarDataFolder()`, which temporarily swaps
`QCoreApplication::applicationName()` to OSCAR 1.x's name, reads `Settings/AppData` (falling
back to the older `Settings/AppRoot` key) via `QSettings`, then restores the application
name. Both call sites now use this as their preferred starting/default folder, falling back
to their prior heuristics when 1.x has never been run on the machine.

---

## 2026-07-02 — ResMed: bilevel ramp start shown as CPAP "Ramp Pressure"

**File:** `oscar/SleepLib/loader_plugins/resmed_loader.cpp` — `ResmedLoader::StoreSettings()`

**Symptom:** In bilevel modes (S/ST/T, e.g. AirCurve 10 ST and Lumis in ST mode) the ramp
start pressure was displayed in the Device Settings report under the CPAP-oriented label
"Ramp Pressure" (`CPAP_RampPressure`), rather than "Ramp Start EPAP" (`RMVENT_StartEPAP`).

**Root cause:** `R.s_RampPressure` is a single shared record field populated per mode from the
appropriate `S.xx.StartPress` STR signal (bilevel reads `S.BL.StartPress`). Only iVAPS
(`MODE_AVAPS`) routed it to `RMVENT_StartEPAP`; all other modes fell through the generic ramp
block, which stored it unconditionally into `CPAP_RampPressure`. In bilevel therapy the ramp
start pressure is applied to the EPAP baseline, so the CPAP label was wrong. The generic block
was also mode-agnostic, so iVAPS (which also sets `RMVENT_StartEPAP` above) could write *both*
channels when ramp was enabled — a latent double-store.

**Fix:** Made the generic ramp-pressure store mode-aware: all EPAP-baseline modes
(`MODE_BILEVEL_FIXED`, `MODE_BILEVEL_AUTO_FIXED_PS`, `MODE_BILEVEL_AUTO_VARIABLE_PS`,
`MODE_ASV`, `MODE_ASV_VARIABLE_EPAP`, `MODE_AVAPS`) now write `RMVENT_StartEPAP`; CPAP/APAP
keep `CPAP_RampPressure`. This also removes the iVAPS double-store.

---

## 2026-06-28 — ResMed: session-boundary zero in pressure waveform (#229)

**File:** `oscar/SleepLib/loader_plugins/resmed_loader.cpp` — `ResmedLoader::ToTimeDelta()`

**Symptom:** Daily graph showed a vertical line dropping to zero at a session boundary for
Pressure/EPAP. On the Statistics page, Min Pressure and Min EPAP read correctly for short
ranges but became 0 over longer ranges (6 months / 1 year).

**Root cause:** ResMed EDF data ends each signal with a digital-minimum *sentinel* sample
(end-of-data padding). For most signals the digital minimum is -1, which `ToTimeDelta`
already neutralizes (`if (c == -1 && t_min>=0) c=last;`). But the PLD pressure signals
`Press.2s` (CPAP_Pressure) and `EprPress.2s` (CPAP_EPAP) declare a digital minimum of 0, so
their sentinel decodes to 0. That 0 is non-physiological but passes the range filter
(0 >= physical_minimum 0), so it was stored as a real sample: a boundary drop-to-zero on the
graph and a session `min_value` of 0. `Profile::calcMin` then propagated the 0 to the
range minimum (worse over longer ranges, which include more boundary-zero sessions).

Verified against real data: many CPAParazzo Lumis PLD files have exactly one trailing 0 on
`Press.2s`/`EprPress.2s`; all other signals' trailing sentinel is raw -1 (already handled).

**Fix:** Added `isPressure` (CPAP_Pressure/IPAP/EPAP/MaskPressure) and extended the existing
null-sentinel handling to treat a raw 0 on these channels as null — both in the priming loop
(leading 0) and the main loop (trailing/any 0), mirroring the -1 idiom. Pressure is never
legitimately 0 during a recording, so this is safe.

**Note:** existing imported sessions already have the 0 baked into stored event data; the
affected ResMed data must be re-imported to clear historical boundary zeros.

---

## 2026-06-25 — BMC legacy loader: session after circular-buffer boundary fails to import

**File:** `oscar/SleepLib/loader_plugins/bmcDataParsing.cpp` — `FindValidSessions()`

**Symptom:** When a BMC session follows a region of old circular-buffer data in the waveform
file (i.e., the previous session ended and the write pointer left stale data at the next
position), the following session fails to import at all. Reported as 6/23 truncation and
6/24 showing no data on the Daily page.

**Root cause:** `FindValidSessions()` selected a waveform crumb (a coarse seek position)
that placed `ReadWaveforms` before the old-data boundary. `ReadWaveforms` hit the stale
circular-buffer data (backward timestamp jump > 2 hours), correctly stopped, and never
reached the current session's data which lay just past the boundary.

Specifically: 6/23 ended at .010@pkt54083; .010@pkt54084 contained stale April data from
the previous cycle; 6/24 data began at .010@pkt54085. The selected crumb was at pkt53248,
so `ReadWaveforms` hit the old-data at pkt54084 and stopped before pkt54085.

The IDX file already records the exact start packet for each session, but the crumb
selection was ignoring it and relying on time-based crumb matching instead.

**Fix:** When a valid IDX entry is found for a session and its start timestamp falls within
the session's OSCAR-day window, construct `chosenCrumb` directly from the IDX entry's
`StartOffsetPacket` / `StartFileIndex`.  This places `ReadWaveforms` exactly at the
current cycle's data, bypassing any stale circular-buffer data that precedes it.

A window guard is required because the IDX matching loop may assign the *next* day's IDX
entry (via the `nextDay` condition) whose start timestamp lies outside the current session's
window.  Without the guard, using that out-of-window position causes `ReadWaveforms` to
stop immediately (EndTimestamp exceeded) and return no waveforms.

The crumb-based fallback (including the OSCAR-day fallback added 2026-06-17) is retained
for sessions where no IDX entry is available or the IDX start falls outside the window.

**Enhancement:** When waveforms are truncated (circular-buffer boundary reached before the
session ended), OSCAR now extends the session EndTimestamp to the full USR-reported duration
(`actualStart + DurationMinutes`).  This causes respiratory events recorded throughout the
night to be distributed to the session and displayed on the Daily page, matching PapLink's
behaviour of showing the complete session with events even when the waveform graphs end early.

---

## 2026-06-24 — CSR shown in Daily left sidebar with no actual CSR events (AirSense 11)

**File:** `oscar/SleepLib/loader_plugins/resmed_loader.cpp` — `ResmedLoader::LoadCSL()`

**Symptom:** The Daily page left sidebar listed Cheyne-Stokes Respiration (CSR) for an
AirSense 11 AutoSet profile even though no CSR ever occurred — nothing in the Statistics
panel, Overview trend, the CSV respiratory export, or a direct database search. Other
ResMed devices only showed the CSR sidebar item when at least one real CSR span existed
in the profile history.

**Root cause:** `LoadCSL()` ran for every session whose day contained a `*_CSL.edf` file
(`CSLlist`, called per session at the EVE/CSL loop) and unconditionally created an empty
CSR event list up front ("Always create CSR event list so that overview always finds
something"). An event list with zero events still registers `CPAP_CSR` in the session's
`m_availableChannels` (`session.cpp` summary rebuild), and the Daily sidebar unions
`m_availableChannels` across the whole profile history (`daily.cpp`). The AirSense 11
emits CSL.edf files even on nights with no "CSR Start"/"CSR End" annotations, so CSR was
listed permanently. The code path is identical for all ResMed machines; the only variable
is whether the card contains CSL.edf files.

**Fix:** Create the CSR event list lazily — initialise `EventList *CSR = nullptr` and only
call `sess->AddEventList(CPAP_CSR, EVL_Event)` when a valid, in-session CSR span is about
to be added (restoring the original deferred-creation pattern that was present, commented
out, in the "CSR End" branch). Days/profiles with no real CSR no longer register the
channel, so the sidebar behaves consistently across all ResMed devices.

---

## 2026-06-20 — Disabled sessions in OSCAR 1.7.1 become enabled after import into 2.0

**Files:** `oscar/profileimporter.h`, `oscar/profileimporter.cpp`

**Symptom:** Any session that was disabled (unchecked) on the Daily page in OSCAR 1.7.1
appeared enabled after importing the profile into OSCAR 2.0.

**Root cause (two parts):**
1. OSCAR 1.7.1 stores the per-session enabled/disabled flag in `Sessions.info` (binary
   file, machine folder), written on every OSCAR exit via `Machine::~Machine()`. The `.000`
   binary summary files do not store this flag. `Session::LoadSummaryFromFile()` always
   sets `s_enabled = 1`, so disabled state was lost.
2. A first fix attempt read `Summaries.xml.gz` / `Summaries.xml` instead. That file is
   only written during SD card imports (`SaveSummaryCache()`) and can be stale — a session
   disabled after the last import appears as `enabled="1"` in the XML. `loadSessionInfo()`
   in 1.7.1 reads `Sessions.info` after `LoadSummary()` and overrides whatever the XML
   says, making `Sessions.info` the authoritative source.

**Fix:** `ProfileImporter::readSummariesEnabledMap()` now reads `Sessions.info` (binary,
`magic=0xC73216AB`, `filetype=5`, one `quint32 sid + quint8 enabled` record per session),
with fallback to `Summaries.xml` / `Summaries.xml.gz` for very old profiles that predate
`Sessions.info`. `loadMachineSessions()` calls this before the `.000` loop and calls
`session->setEnabled(false)` after `LoadSummaryFromFile()` for any disabled session.
`setEnabled()` guards its DB write with `m_sessionrow_id > 0`, so calling it before
`StoreToDatabase()` is safe — only the in-memory flag is changed, which `StoreToDatabase()`
then persists.

---

## 2026-06-18 — WebDAV mapped drive not visible in "Find your CPAP data card" dialog

**File:** `oscar/mainwindow.cpp` — `selectCPAPDataCards()`

**Symptom:** On Windows 11 with a network drive (e.g. Z:) mapped via WebDAV, the drive
appeared in Windows File Explorer but was absent from OSCAR's "Find your CPAP data card"
`QFileDialog`.

**Root cause:** The `QFileDialog` was opened without a `setSidebarUrls()` call. Qt's
non-native dialog sidebar (used when the OSCAR UI language differs from the Windows UI
language) is populated only from default system bookmarks — drive letters are not added
automatically. The native IFileDialog sidebar is similarly limited to Windows-default
locations without an explicit `AddPlace()` call, which Qt maps from `setSidebarUrls()`.
WebDAV drives are also excluded from the FAT32-only auto-scan in `getDriveList()`, so the
user always reaches the manual dialog when importing from WebDAV.

**Fix:** Added a `setSidebarUrls()` call that merges the dialog's existing sidebar URLs
with all entries from `QDir::drives()`. On Windows, `QDir::drives()` calls
`GetLogicalDriveStrings()` which reliably includes all logical drive letters — local,
removable, and network (WebDAV). For the non-native dialog, this populates the sidebar
widget directly; for the native dialog, Qt maps each URL to `IFileDialog::AddPlace()`.

---

## 2026-06-20 — Up-arrow buttons unclickable on spinboxes in Edit User Profile dialog

**File:** `oscar/newprofile.cpp` — constructor `NewProfile::NewProfile()`

**Symptom:** On the Edit User Profile dialog, the up-arrow buttons on QDoubleSpinBox
widgets (Height and RX Pressure fields) could not be clicked; the cursor did not change
to a pointer over them. Down-arrows worked. The issue did not appear with Fusion style.

**Root cause:** The light-mode stylesheet applied in the constructor included
`border: 1px solid #adadad; border-radius: 2px;` for `QDoubleSpinBox` (and `QDateEdit`).
When any `border` or `border-radius` property is set on a QAbstractSpinBox derivative via
QSS, Qt's style engine takes over sub-control geometry calculation instead of delegating
to the native Windows Vista style. Qt's QSS engine renders the arrows using UxTheme but
calculates hit-test rects independently. Without explicit `::up-button` QSS rules, the
up-button's hit-test rect is miscalculated and does not match the rendered position.
The down-button incidentally worked due to its bottom position. Fusion style implements
its own correct sub-control geometry so was unaffected.

**Fix:** Removed `border` and `border-radius` from the `QDoubleSpinBox` and `QDateEdit`
stylesheet rules, keeping only `background-color` and `color`. The native style then
handles sub-control geometry correctly.

---

## 2026-06-17 — Window clipped off-screen on Windows 11 4K display

**File:** `oscar/mainwindow.cpp` / `oscar/mainwindow.h`

**Symptom:** On Windows 11 with a 3840×2160 display, the OSCAR window opens with content
clipped at the bottom and blank space at the top. Workaround: maximize then restore.

**Root cause:** The Windows frame-position correction (fixing `restoreGeometry()` frame vs.
client-area confusion) was queued via `QTimer::singleShot(0)` in the `MainWindow`
constructor. It fired during `SetupGUI()`'s `QApplication::processEvents()` call — before
`mainwin->show()`. At that point `screen()` returns null and `frameGeometry()` is
unreliable, so the correction was a no-op.

**Fix:** Moved the correction into `showEvent()`, guarded by `m_geometryCorrected`, so it
fires after the window manager has applied the frame. Closes #219.

---

## 2026-06-17 — BMC legacy loader: 6/16 session skipped; 6/15 EVT data discarded

**File:** `oscar/SleepLib/loader_plugins/bmcDataParsing.cpp` — `FindValidSessions()`, `ReadDateSession()`

**Symptom:** On a BMC legacy card where the user fell asleep after noon (session started
~15:19), the most recent session was silently dropped. Older sessions whose waveform data
had been overwritten by the circular buffer were also dropped entirely, losing their
respiratory event records.

**Root cause (6/16 — waveform skipped):** `FindValidSessions()` selects the last waveform
crumb strictly before the session's `StartTimestamp`. Because `DecodeDate()` always sets the
session start to noon, any session that actually began after noon has no qualifying crumb
— even though the waveform data is present on the card. The session was discarded at the
`if (!chosenCrumb.Timestamp.isValid()) continue;` guard.

**Root cause (6/15 — EVT data lost):** When the circular waveform buffer has overwritten
older data, no crumb exists at all for those sessions. The same guard caused the session to
be completely skipped, including its USR summary and respiratory events.

**Root cause (memory leak):** When `dateSession.Waveforms` is empty, the `BmcSession*`
created before the waveform-splitting loop was never appended and never deleted.

**Fix:**
- `FindValidSessions()`: After the primary crumb search fails, fall back to the first crumb
  within the session's OSCAR day (noon → next noon). This handles sessions starting after
  noon. Sessions still without a crumb continue to be linked (with an invalid crumb) for
  EVT-only import.
- `ReadDateSession()`: Added a fallback at the end that creates an EVT-only `BmcSession`
  from the USR summary when no waveform sessions were produced. Start/end timestamps are
  derived from the first/last respiratory event (with `DurationMinutes` as minimum width),
  or from noon if there are no events. Fixed the memory leak with an `else { delete session; }`.

---

## 2026-06-14 — Integrity check on restart after declining loader data rebuild

**File:** `oscar/SleepLib/profiles.cpp` — `Profile::DataFormatError()`

**Symptom:** If the user clicked "No" when prompted to rebuild a machine's data after a loader
version change, OSCAR called `QApplication::exit(-1)`. This bypassed `closeEvent()` and
`DatabaseManager::markCleanShutdown()`, leaving the dirty-shutdown flag set. On the next
startup, OSCAR ran a full database integrity check unnecessarily.

**Root cause:** The `exit(-1)` path skipped the normal shutdown sequence. The "file manager
launch" secondary dialog that preceded it was also unhelpful boilerplate.

**Fix:** Removed the secondary info dialog and `showInGraphicalShell()` call. Call
`DatabaseManager::markCleanShutdown()` explicitly before `QApplication::exit(0)`.

---

## 2026-06-13 — Daily page: right-click menu checkboxes invisible when checked

**File:** `oscar/Graphs/gGraphView.cpp` — `gGraphView::populateMenu()`

**Symptom:** In the right-click context menu's Plots, CPAP Overlays, Oximeter Overlays, and
Dotted Lines submenus, checked items showed no visual indicator at all; only unchecked items
showed the empty-box outline.

**Root cause:** In Qt6, applying any stylesheet to a `QCheckBox` (even just a hover
background rule) activates QStyleSheetStyle for the entire widget. Without explicit
`::indicator` rules in that stylesheet, QStyleSheetStyle cannot properly delegate the
checked-state indicator to the native platform renderer inside a styled `QMenu`. The
unchecked border outline still rendered (it's a simple CSS border), but the checked-state
checkmark/fill was invisible.

**Fix:** Added explicit `QCheckBox::indicator` stylesheet rules to all three
`chbox->setStyleSheet(...)` calls in `populateMenu()`, using the already-existing
`:/icons/empty_box.png` and `:/icons/checkmark.png` resource icons.

---

## 2026-06-13 — Daily page: Selection Length not updating on zoom

**File:** `oscar/Graphs/gFlagsLine.cpp` — `gFlagsGroup::paint()`

**Symptom:** On the Daily page, the "Selection Length" text at the top of the Event Flags
graph always showed the full night's duration even after zooming in on another graph.

**Root cause:** The Event Flags graph has `blockZoom = true` so that flags remain visible
across the full day regardless of zoom. In `gFlagsGroup::paint()`, the same
`blockZoom`-aware bounds (`g.rmin_x`/`g.rmax_x`) were used for both drawing the flag bars
AND computing the Selection Length text. `rmin_x`/`rmax_x` are the full-day immutable
bounds and are never updated by `SetXBounds`, so the Selection Length never reflected the
zoomed window. In 1.7.1 the text used `g.graphView()->GetXBounds()` which always returns
the current view bounds.

**Fix:** Introduced separate `selminx`/`selmaxx`/`seldur` variables in `paint()` that always
read `g.min_x`/`g.max_x`. These are updated by `SetXBounds` when any graph in the group
zooms. Flag drawing continues to use the `blockZoom`-aware full-day bounds.

---

## 2026-07-01 — V1 CSV export: date range ignored, only latest date exported

**Files:** `exports/exportcsv.h`, `exports/exportcsv.cpp`

**Symptom:** Regardless of the selected date range, the exported CSV contained only the
most recent date.

**Root cause:** The slot `on_quickRangeCombo_activated(const QString &)` relied on Qt's
auto-connection via `connectSlotsByName`. In Qt 6, `QComboBox::activated(const QString&)`
was removed (replaced by `textActivated(const QString&)`); only `activated(int)` remains.
Auto-connection silently failed, so changing the combo never updated the date range.
The dates remained at the constructor default (both set to "Most Recent Day").

**Fix:** Changed slot signature to `on_quickRangeCombo_activated(int index)`, matching the
`activated(int)` signal that exists in Qt 6 (consistent with all other combo slots in 2.0).
Text is retrieved via `ui->quickRangeCombo->itemText(index)`. Constructor call updated
to `on_quickRangeCombo_activated(0)` (index 0 = "Most Recent Day").

**GitLab:** Closes #214 (original issue updated)

---

## 2026-06-11 — Add Version 1 CSV export (1.7.x-style) to File > Export Data menu

**Files:** `exports/exportcsv.h`, `exports/exportcsv.cpp`, `exports/exportcsv.ui`,
`oscar.pro`, `mainwindow.ui`, `mainwindow.h`, `mainwindow.cpp`

**Change:** Ported the 1.7.x `ExportCSV` dialog to OSCAR 2.0 and wired it to a new
File > Export Data > Version 1 CSV Reports... menu item (positioned after CSV Export Wizard).
Offers daily summary, per-session summary, and raw event detail CSV exports matching
the 1.7.x layout. All SleepLib APIs (`Day`, `Session`, `ahiChannels`, etc.) are compatible
with 2.0; resource path in the .ui updated to `../Resources.qrc`.

**GitLab:** Closes #214

---

## 2026-06-10 — BMC G3X: EVT-only import for PapLink-synced cards

**Files:** `bmcDataParsing.h`, `bmcG3xDataParsing.cpp`, `bmc_loader.cpp`

**Symptom:** OSCAR showed "no data found" for G3X cards that use BMC's PapLink cloud sync;
the SD card retains only the current session's waveform file (16 KB) but stores
148+ nights of IT summary statistics and EVT events in the .idx/.evt files.

**Root cause:** `ParseIdxRecords` rejected any IDX record with `waveLen==0`; all 148 historical
records had `waveLen=0` (waveform data is on BMC's server, not the card).

**Fix:** Accept `waveLen==0` records that have IT-block duration>0 or EVT data. Add EVT-only
session-building path that splits on 0x40/0x41 markers, populates PressureSnapshots
from 0x42 records (30s steps), and emits CPAP_Pressure/IPAP/EPAP without a flow
waveform. IT-only days (no EVT) get a synthetic session using the IT-block duration.

---

## 2026-06-10 - Daily CSV report: "95th" percentile columns were actually 90th

**Files:** `oscar/docs/system_reports.orf` (Daily Summaries/by Day)

**Symptom:** The `by Day` CSV report's `Pressure_95th` and `Leak_95th` columns are
labelled as the 95th percentile but contain the 90th.

**Root cause:** `daily_summaries.pressure_95th` / `leak_total_95th` are populated by
`day->p90(...)` (`daily_summary_repository.cpp:302/308`), and `Day::p90()` returns
`percentile(code, 0.90F)` (`day.cpp:483`) — a hardcoded 90th percentile. The column
name (and report header) were never reconciled with the stored value. The session-level
equivalents (`session_summaries`) genuinely store the 95th (`session.cpp:3389/3401`),
so the two reports disagreed.

**Fix:** Relabelled the `by Day` headers to `Pressure_90th` / `Leak_90th` to match the
stored value. (Done as part of surfacing additional stored fields in the by-Day and
by-Session reports.) The deeper day-vs-session percentile-level inconsistency, and the
day/session leak-channel difference (`CPAP_Leak` vs `CPAP_LeakTotal`), are left for a
separate fix — see GitLab issue #212.

## 2026-06-10 - Export CSV: date formatting inconsistency and stale filename on custom range

**Files:** `oscar/exports/report_exporter.cpp`

**Symptom 1:** In the CSV Export dialog, start date and end date pickers displayed dates
with different formats — start showed e.g. "5/1/2026" (no leading zeros) while end showed
"05/01/2026" (with leading zeros).

**Root cause:** `m_endDateEdit->setDisplayFormat("MM/dd/yyyy")` was hardcoded while
`m_startDateEdit->setDisplayFormat(QLocale().dateFormat(...))` used the locale format.
Simple copy-paste error; the two widgets used different literal format strings.

**Fix:** Compute a single `dateDisplayFormat` string from the locale and apply it to both
date edits.

**Symptom 2:** When Custom date range was selected, manually changing start/end dates did
not update the filename field.

**Root cause:** `dateChanged` on the two date edits was not connected to
`updateFilenameField()`. The filename was only refreshed when the quick-range combo or
profile changed.

**Fix:** Connected both `m_startDateEdit::dateChanged` and `m_endDateEdit::dateChanged`
to `updateFilenameField()` at widget construction time.

**Also:** Deleted the dead `ExportCSV` class (`exportcsv.cpp/.h/.ui`) — it was the
predecessor to `ReportExporter` and had been unreachable since `ReportExporter` replaced
it. Removed the stale `#include "exportcsv.h"` from `reportvarietyeditor.cpp`.

---

## 2026-06-10 - Application font change not propagating to most UI widgets on Qt6/Windows

**Files:** `oscar/SleepLib/common.cpp` (`setApplicationFont`)

**Symptom:** Changing the application font or point size in File → Preferences did not
update most UI widgets: the main tab bar labels (Profile/Daily/Overview/Statistics), the
daily page sidebar (text and tab names), the welcome page title labels, and the options
frames at the bottom of the Overview and Statistics pages.

**Root cause (all platforms):** Qt6's `QApplication::setFont()` sends `ApplicationFontChange`
to all widgets via `allWidgets()`, but in arbitrary order. Each child widget resolves its
font against its parent's `data.fnt`, which may not yet be updated when the child
processes the event. Children end up resolving against a stale parent font and don't
visually update. Qt5 did not have this ordering problem.

**Root cause (Windows/Qt6 additionally):** OSCAR 2.0 calls `qApp->setStyleSheet()` for
QComboBox padding. This installs `QStyleSheetStyle` as the application style, which caches
each widget's font at polish-time. Even after `setFont()` updates the logical font,
`QStyleSheetStyle` renders with its stale cached font.

**Fix:** Two-part fix in `setApplicationFont()` (`SleepLib/common.cpp`):
1. Call `mainwin->setFont(font)` — uses ordered top-down propagation (mainwindow first,
   then each level of children in turn), so every widget always resolves against an
   already-updated parent. Fixes macOS and Linux.
2. Iterate `QApplication::allWidgets()` and unpolish+polish every widget that has
   `WA_StyleSheet` set. This covers both app-level stylesheets (Windows: all widgets are
   marked) and widget-level stylesheets (e.g. `ProfileSelector::setStyleSheet()` in its
   constructor). Without this, `QStyleSheetStyle` renders with stale cached fonts even
   after the logical font has been updated.

---

## 2026-06-07 - Profile import: X button on progress dialog hides dialog, leaving OSCAR invisible

**Files:** `oscar/SleepLib/progressdialog.{h,cpp}`, `oscar/mainwindow.cpp`
(`on_action_Import_OSCAR_Data_triggered`)

**Symptom:** Clicking the title-bar X on the import progress dialog made the dialog
disappear while the import continued running with no visible window. OSCAR appeared gone
but was still alive in Task Manager.

**Root cause:** `ProgressDialog` had no `closeEvent` override, so the default
`QDialog::reject()` → `hide()` fired, removing the only visible window. The import was
still running on the main thread via `processEvents()`, and no abort signal was wired up
to `ProfileImporter::cancel()`.

**Fix:**
- Added `closeEvent` override to `ProgressDialog`: if `m_allowClose` is false, ignores
  the event and calls `onAbortClicked()` (treats X as Cancel). Added `allowClose()` method
  so the programmatic `progress.close()` at the end of the import can still close it.
- Added `progress.addAbortButton()` and connected `progress.abortClicked` →
  `importer.cancel()` in `on_action_Import_OSCAR_Data_triggered`.
- `progress.allowClose()` called before `progress.close()` at end of import.
- Added `importer.wasCancelled()` check to show "Import Cancelled" info message instead
  of the "Import Failed" error message when the user deliberately stops the import.

---

## 2026-06-07 - Profile import: Backup folder copy slow due to per-file processEvents()

**Files:** `oscar/profileimporter.{h,cpp}` (`copyDirectoryRecursively`)

**Symptom:** Copying the Backup folder during profile import from OSCAR 1.7.1 takes a
very long time — far longer than the actual I/O would require.

**Root cause:** `copyDirectoryRecursively` called `QApplication::processEvents()` after
every single file. A ResMed Backup folder with years of EDF files can contain thousands
of files, so the Qt event queue was drained thousands of times — dominating the copy time.

**Fix:** Added `QElapsedTimer m_copyTimer` to `ProfileImporter`. Started before each
Backup folder copy. In `copyDirectoryRecursively`, replaced the unconditional per-file
`processEvents()` with a timer-guarded call that fires at most once per 100ms.

---

## 2026-06-07 - Profile import: oversized event list blob causes cascade failure

**Files:** `oscar/database/event_data_repository.cpp` (`storeEventListData`),
`oscar/SleepLib/session.cpp` (`Session::StoreEventsToDatabase`)

**Symptom:** Profile import fails with multiple "Failed to store event data" warnings:
first "string or blob too big Unable to bind parameters", then "Parameter count mismatch"
on subsequent channels, resulting in `totalSaved < totalEventLists` and the whole session
being counted as failed.

**Root causes (two):**

1. **Corrupted count in legacy .001 file** — one event list (channel 6144, index 23) has a
   count field that is garbage-large, causing `serializeInt16Array` to produce a blob
   exceeding SQLite's `SQLITE_MAX_LENGTH` (1 GB default). Compression is already applied
   in `storeEventListData`; at sizes of 500M+ samples it cannot reduce the blob enough.

2. **Prepared-statement cascade** — after the first `m_insertQuery.exec()` failure,
   `m_statementsPrepared` remains `true`. The next call to `storeEventListData` reuses the
   now-invalid SQLite prepared statement and fails with "Parameter count mismatch", causing
   additional spurious failures.

**Fixes:**

1. `event_data_repository.cpp`: call `resetPreparedStatements()` after a failed `exec()`
   so subsequent calls get a fresh statement instead of inheriting the broken one.

2. `session.cpp`: before incrementing `totalEventLists`, compute the estimated blob size
   (`count × sizeof(EventStoreType)`, doubled for second field, plus time array for events).
   If it exceeds 100 MB — far beyond any legitimate CPAP night even at 250 Hz — skip the
   event list with a `qWarning` (channel, index, count, estimated size) and `continue`
   without incrementing `totalEventLists`. The rest of the session then imports cleanly.

---

## 2026-06-06 - Profile import: "Session persistence failure: 0 session(s) and 1 event set(s) failed to store"

**Files:** `oscar/SleepLib/session.cpp` (`Session::StoreEventsToDatabase`),
`oscar/profileimporter.{h,cpp}` (`ProfileImporter::loadMachineSessions`)

**Symptom:** Importing an OSCAR 1.x profile fails with the error "Session persistence failure:
0 session(s) and 1 event set(s) failed to store". The failure affected exactly one session per
import attempt.

**Root cause:** `Session::StoreEventsToDatabase()` calls
`EventListRepository::deleteBySession(m_sessionrow_id)` to clear stale `event_lists` rows
before re-inserting. The return value was silently ignored. If the DELETE fails for any reason
(e.g., a prior SQL error leaving the connection in an error state), stale rows remain for that
session. The subsequent `INSERT INTO event_lists` then hits the
`UNIQUE(session_id, channel_id, eventlist_index)` constraint, `create()` returns -1,
`totalSaved < totalEventLists`, and `StoreEventsToDatabase()` returns false.

**Fix:**
1. `session.cpp`: Added return-value check on `deleteBySession()` with a `qWarning()` when it
   fails, so the failure is surfaced rather than silently swallowed.
2. `profileimporter.h`: Added `m_lastEventFailFile` and `m_lastEventFailDbError` member strings.
3. `profileimporter.cpp`: On event-store failure, capture the session filename and SQL error text.
   Improved the user-visible error message to include the failing session filename and SQL error
   so future occurrences can be diagnosed from the dialog alone.

---

## 2026-06-06 - ResMed: second session silently dropped / time-shifted when sessions are close together

**File:** `oscar/SleepLib/loader_plugins/resmed_loader.cpp`
(`ResDayTask::run`, `repairEDFStartFromSession`)

**Symptom:** When two sessions are separated by less than ~60 seconds, the second session's
EDF data is time-shifted (placed at the wrong session's mask-on time) in the flow charts.

**Root cause:** `repairEDFStartFromSession` used `ovr.start` (the STR mask-on of the session
the EDF file was assigned to) as the repair target. For devices whose EDF headers store local
time (labeled UTC), the header and filename time agree after `localNoDST` conversion —
`edf.startdate ≈ filenameMs`. The repair should therefore be a no-op. But because the STR's
1-minute resolution causes `maskon[1] = maskoff[0]` when sessions are <60 s apart, the second
session's EDF files end up in the first session's or second session's overlap depending on the
exact sub-second timing, and `ovr.start` is the wrong session's mask-on. The tolerance check
`|edf.startdate − ovr.start| > 6 h` then fires spuriously (difference was ~6h22min in the
observed case), forcing all the second session's data to the first session's start time.

**Fix:** `repairEDFStartFromSession` now uses the filename-derived time as the primary repair
target instead of `ovr.start` (STR maskon). The filename records when the device RTC created
the EDF file — which is what `edf.startdate` should contain — whereas `ovr.start` is when the
mask was applied (0–60 s earlier), and is simply wrong when the file was mismatched to a
different session. The STR session time is used as a fallback only if the filename cannot be
parsed.

Also adds a `fileNearSession` guard to the duration-overlap fallback in `ResDayTask::run` to
prevent a file starting more than 10 minutes before a session's mask-on from being claimed by
that session via duration overlap (secondary defense).

---

## 2026-06-02 - Profile rename always restarted, even for non-open profiles

**File:** `oscar/newprofile.cpp` (`NewProfile::on_nextButton_clicked`)

**Symptom:** Renaming any profile triggered a full application restart, even when the
renamed profile was not the currently open one.

**Additional bugs in non-open case:**
- `Profiles::profiles[newProfileName] = p_profile` stored the *open* profile's pointer
  instead of the renamed profile's pointer, and never removed the old key.
- `AppSetting->setProfileName()` was called unconditionally, incorrectly changing the
  active profile name when renaming a different profile.
- `CloseProfile()` was called unconditionally, closing whatever profile was open.

**Fix:** Split the post-rename path on `profile == p_profile`.
- Open profile: AppSetting update + CloseProfile + DB update + RestartApplication (unchanged).
- Non-open profile: DB update + `profileSelector->updateProfileList()` + `accept()`.
- Both paths: fix `Profiles::profiles` map (remove old key, insert new with correct pointer).

---

## 2026-06-02 - Planned restart triggers spurious integrity check

**File:** `oscar/mainwindow.cpp` (`MainWindow::RestartApplication`)

**Symptom:** After a profile rename (or language change), OSCAR restarts and runs a
full database integrity check on the new instance, even though the shutdown was clean.

**Root cause:** `RestartApplication()` calls `QProcess::startDetached()` then
`QApplication::exit()`. The new process races ahead and reads `CleanShutdown = false`
(set at startup) before `main()`'s cleanup path writes `markCleanShutdown()`.
`switchToDatabase()` already fixed this same race explicitly, but `RestartApplication()`
was never updated to match.

**Fix:** Call `DatabaseManager::markCleanShutdown()` before `QProcess::startDetached()`
in `RestartApplication()`, same pattern as `switchToDatabase()`.

---

## 2026-06-02 - Profile rename: no explicit conflict check (issue #198)

**File:** `oscar/newprofile.cpp` (`NewProfile::on_nextButton_clicked`)

**Symptom:** Renaming a profile to a name already in use by another profile relied on
`QDir::rename()` returning false to detect the conflict. This meant non-conflict OS
failures (permissions, locked files) showed a misleading "Profile Name Already In Use"
message. Additionally, a DB username conflict without a matching directory was not
detected at all.

**Root cause:** No explicit pre-checks before attempting `QDir::rename()`.

**Fix:** Added explicit checks for both directory (`profilesDir.exists(newProfileName)`)
and database (`profileRepo.findByUsername(newProfileName).id != 0`) conflicts before
attempting the rename. The `ProfileRepository` instance is now shared between the
pre-check and the subsequent DB update. The fallback error message (OS rename failure)
now gives an accurate description rather than falsely claiming a name conflict.

---

## 2026-06-01 - Edit Profile dialog all-dark on KDE Plasma dark mode

**File:** `oscar/newprofile.cpp` (`NewProfile` constructor)

**Symptom:** On Kubuntu 26.04 in system dark mode, the Edit Profile (NewProfile) wizard
dialog appeared entirely dark — dark background, white text, dark input fields.

**Root cause:** Qt's `styleHints()->setColorScheme(Light)` hint (set in `main.cpp`) is not
guaranteed on KDE Plasma; the KDE platform theme injects its own dark palette colors into
individual windows regardless of the application-level hint. `NewProfile` had no explicit
light-mode styling, unlike `ProfileSelector` which already had a protective stylesheet
(see commit `1fc4110c` for the prior SQL editor instance of the same issue).

**Fix:** Added `setAutoFillBackground(true)`, a white `QPalette::Window`, and an explicit
stylesheet covering all widget types used in the dialog (QLabel, QLineEdit, QTextEdit,
QComboBox, QDateEdit, QDoubleSpinBox, QCheckBox, QGroupBox, QPushButton, QTextBrowser,
QPlainTextEdit) — matching the pattern already in `ProfileSelector`.

---

## 2026-06-01 - Compress Database blocked UI thread and used excessive memory

**Files:** `oscar/mainwindow.cpp`

**Symptom:** Compressing a large database (20+ GB) caused OSCAR to use all available system
memory and block the UI for an extended period with no feedback to the user.

**Root causes (two):**

1. **`VACUUM` used WAL mode internally**, creating a copy of the entire database in the WAL
   file before merging it back. This effectively doubled peak memory usage.

2. **No wait dialog**, so the application appeared frozen to the user.

**Fix:** Replaced `VACUUM` with `VACUUM INTO 'oscar_new.db'`, which writes the compacted copy
directly to a new file without WAL involvement. After completion, the old file is swapped out
and OSCAR restarts. Both the integrity check and the VACUUM now run on background threads
(`QThread` + `QEventLoop`) with plain wait dialogs so the UI remains responsive throughout.

---

## 2026-06-01 - SQLite corruption errors not surfaced to user

**Files:** `oscar/database/database_manager.{h,cpp}`, all 27 repository `.cpp` files

**Symptom:** If a query failed due to database corruption (`SQLITE_CORRUPT` code 11 or
`SQLITE_IOERR` code 10), OSCAR logged a warning and silently continued, potentially showing
wrong or missing data with no explanation.

**Fix:** Added `DatabaseManager::checkQueryError()` which inspects the native SQLite error code
(low byte of `QSqlError::nativeErrorCode()`). If corruption or I/O error is detected it emits
`databaseError()` — already wired to a `QMessageBox::critical` in `main.cpp` — with recovery
guidance. A `m_corruptionReported` flag prevents stacking multiple dialogs on a cascade of
failures. Added call sites to all exec() failure paths across all 27 repository files.

---

## 2026-06-01 - Compress Database blocked UI thread and used excessive memory

**Files:** `oscar/mainwindow.cpp`

**Symptom:** Compressing a large database (20+ GB) caused OSCAR to use all available system
memory and block the UI for an extended period with no feedback to the user.

**Root causes (two):**

1. **`VACUUM` used WAL mode internally**, creating a copy of the entire database in the WAL
   file before merging it back, effectively doubling peak memory usage.

2. **No wait dialog**, so the application appeared frozen to the user.

**Fix:** Replaced `VACUUM` with `VACUUM INTO 'oscar_new.db'`, which writes the compacted copy
directly to a new file without WAL involvement. After completion the old file is swapped out
and OSCAR restarts. Both the integrity check and the VACUUM now run on background threads
(`QThread` + `QEventLoop`) with plain wait dialogs so the UI remains responsive throughout.

---

## 2026-06-01 - SQLite corruption errors not surfaced to user

**Files:** `oscar/database/database_manager.{h,cpp}`, all 27 repository `.cpp` files

**Symptom:** If a query failed due to database corruption (`SQLITE_CORRUPT` code 11 or
`SQLITE_IOERR` code 10), OSCAR logged a warning and silently continued, potentially showing
wrong or missing data with no explanation.

**Fix:** Added `DatabaseManager::checkQueryError()` which inspects the native SQLite error
code (low byte of `QSqlError::nativeErrorCode()`). If corruption or I/O error is detected it
emits `databaseError()` — already wired to a `QMessageBox::critical` in `main.cpp` — with
recovery guidance. A `m_corruptionReported` flag prevents stacking multiple dialogs on a
cascade of failures. Added call sites to all exec() failure paths across all 27 repository files.

---

## 2026-05-31 - Dirty-shutdown integrity check ran on wrong database after database switch

**Files:** `oscar/main.cpp`, `oscar/database/database_manager.cpp`, `oscar/database/database_manager.h`,
`oscar/mainwindow.cpp`

**Symptom:** Switching databases via File → Database → Recent triggered a lengthy integrity check
on the newly opened database even though the previous session had closed cleanly.

**Root causes (three):**

1. **Flag not path-scoped.** The dirty-shutdown flag (`db/CleanShutdown`) was a single global
   QSettings key with no association to a database path. A crash on database A set the flag dirty;
   opening any other database B on the next launch triggered an integrity check on B.

2. **Race condition on database switch.** `switchToDatabase()` spawned the new OSCAR process via
   `startDetached()` before the old process had written the clean-shutdown flag. The new process
   started (after its 1-second `-p` delay) and read the still-dirty flag before the old process
   finished cleanup.

3. **Current database not added to Recent list.** `main.cpp` only called `RecentDatabases::add()`
   when the list was empty (first run). If the list already had entries, the current database was
   never recorded, so it was absent from the Recent menu after switching away.

**Fixes:**

1. Added `db/LastShutdownPath` QSettings key alongside `db/CleanShutdown`. Startup now skips the
   integrity check if the stored path doesn't match the database being opened.

2. Added `DatabaseManager::markCleanShutdown(dbPath)` static method (writes both keys and calls
   `settings.sync()`). Called in `switchToDatabase()` **before** `startDetached()` so the flag
   is on disk before the new process is created. Also called from `main()` cleanup as before.

3. Changed `RecentDatabases::add(GetAppData())` in `main.cpp` to run unconditionally on every
   launch, promoting the current database to the top of the Recent list.

---

## 2026-05-31 - Integrity check dialog showed "(Not Responding)" on large databases

**Files:** `oscar/database/database_manager.cpp`, `oscar/main.cpp`, `oscar/mainwindow.cpp`

**Symptom:** The "Checking database integrity, please wait..." dialog displayed "(Not Responding)"
in its title bar during the check on large databases, alarming users into thinking OSCAR had hung.

**Root cause:** `checkIntegrity()` ran on the UI thread, blocking the Windows message pump.
Windows marks any window that stops processing messages for ~5 seconds as "Not Responding".

**Fix:** Rewrote `checkIntegrity()` to open a private temporary SQLite connection (named per
calling thread) so it is safe to call from any thread — Qt SQL connections are per-thread and
`m_database` belongs to the main thread. Both call sites (startup check in `main.cpp` and manual
check in `mainwindow.cpp`) now run the check on a `QThread` with a `QEventLoop` keeping the main
thread responsive. The wait dialog shows plain text only (no progress bar, which looked frozen).

---

## 2026-05-29 - BMC legacy loader: G3 B20A imports no data (1-byte packet offset)

**Files:** `oscar/SleepLib/loader_plugins/bmcDataParsing.cpp`, `bmcDataParsing.h`

**Symptom:** OSCAR detects a BMC G3 B20A SD card but imports 0 sessions.

**Root cause:** Some `.nnn` waveform files begin with a 255-byte legacy tail packet (the
oldest un-overwritten circular-buffer entry from a previous firmware era), followed by
standard 256-byte packets starting at byte 0xFF.  The loader assumed all packets were
256-byte aligned from byte 0.  Crumb timestamps sampled at multiples of 0x100000 fell
1 byte into the wrong field, producing QDateTime objects with invalid hours (e.g. hour=56)
whose `toMSecsSinceEpoch()` = INT64_MIN.  These invalid crumbs were selected as "last crumb
before session start" (INT64_MIN < any valid epoch), and `ReadWaveforms` stopped immediately
on the first garbage packet because the backward-jump guard fired against the initial
`lastPacketTimestamp = QDateTime(2000,1,1)`.

**Fix:** Added `DetectFileDataOffset()` which checks whether bytes 0xFF–0x100 form 0xAAAA
(i.e. the Terminator of the 255-byte packet followed by the header of the first data packet).
`BuildWaveformCrumbs` uses this offset when computing crumb byte positions and now also
requires `timestamp.isValid()`.  `ReadWaveforms` seeks past the 255-byte packet when opening
a successor file.  `ReadWaveformPacketTimestamp` signature changed from `quint16 packetOffset`
to `quint64 packetStartByte`.

---

## 2026-05-28 - ResMed loader: second session not imported on mid-night re-import

**File:** `oscar/SleepLib/loader_plugins/resmed_loader.cpp` (`checkSummaryDay()`)

**Symptom:** When a user sleeps part of the night, imports to OSCAR, sleeps the rest of the
night, then imports again, OSCAR reports everything up to date and the second session is never
imported. The user must purge the day and reimport everything to see both sessions.

**Root cause:** `checkSummaryDay()` decides whether to reimport a day by comparing existing
database sessions against mask-on/off pairs in the STR.edf (`maskevents / 2`). On a mid-night
re-import the device may not yet have written the second session to the STR, so `maskevents`
still shows 1 pair. With 1 DB session and 1 STR pair, the skip condition
`sessions.length() >= numPairs` (`1 >= 1`) is satisfied and the day is skipped, even though
the EDF files for the second session are already on the card.

**Fix:** Also count distinct EDF session groups on the card (unique timestamp prefix among
non-EVE/CSL files in `resday.files`). Use `qMax(numPairs, edfGroups)` as the expected session
count. The EDF file list is already in memory from `ScanFiles()` so this requires no
additional I/O. Closes GitLab #195.

---

## 2026-05-28 - ResMed loader: false positive EDF corruption warnings for CSL and EVE files

**File:** `oscar/SleepLib/loader_plugins/resmed_loader.cpp` (`LoadCSL()`, `LoadEVE()`)

**Symptom:** Log filled with "ResMed: repaired corrupt EDF startdate" warnings for CSL and EVE
files on days with multiple sessions. The EDF header timestamps were valid but were being
silently overwritten with incorrect values.

**Root cause:** `repairEDFStartFromSession()` validated an EDF header timestamp by comparing
it against the current session's mask-on time (from STR.edf), rejecting headers more than
6 hours from that time. CSL and EVE files are day-wide — they are loaded for every session
in the OSCAR day, not just the one whose mask-on time matches. On multi-session days, the
first session's CSL/EVE (e.g. starting at 8:20 PM) was being compared against the second
session's mask-on time (e.g. 3:22 AM), producing a ~7-hour difference that triggered the
corruption check even though the EDF header was correct.

**Fix:** Removed the `repairEDFStartFromSession()` call from `LoadCSL()` and `LoadEVE()`.
The check remains in place for session-specific file types (BRP, SAD, PLD) where the
session mask-on time is a valid reference. Closes GitLab #194.

---

## 2026-05-28 - Purge all device data: spurious "Could not delete" warnings for .000/.001 files

**File:** `oscar/SleepLib/session.cpp` (`Session::Destroy()`)

**Symptom:** Debug log filled with "Could not delete …/Summaries/xxxxxxxx.000" and
"…/Events/xxxxxxxx.001" warnings whenever "Data > Advanced > Purge all device data" was used.

**Root cause:** `Session::Destroy()` unconditionally called `QDir::remove()` on the `.000`
and `.001` legacy session files without first checking whether they exist. OSCAR 2.0 no
longer writes these files (session data is stored in SQLite), so every session generated a
spurious warning.

**Fix:** Removed the file deletion code entirely. `Machine::Purge()` already calls
`removeRecursively()` on the Events and Summaries directories, covering any legacy files.
Also removed the now-unused local `QDir dir` variable.

---

## 2026-05-25 - Export Journal Notes dialog: wrong profile pre-selected; button always shows Close

**Files:** `oscar/exports/journalnotesdialog.{cpp,ui}`

**Symptom 1:** When no profile was open, the Profile combo defaulted to the first profile
in the database instead of being blank.

**Root cause:** `populateProfiles()` only called `setCurrentIndex()` when a match was
found; when no profile was open (`preSelectIndex == -1`), Qt auto-selected index 0.

**Fix:** Added `else { ui->profileCombo->setCurrentIndex(-1); }` so the combo is
explicitly blank when no profile is open.

**Symptom 2:** The Cancel/Close button always showed "Close", even before any export
had been performed.

**Root cause:** The `.ui` file initialised `closeButton` with text "Close" and nothing
changed it after an export completed.

**Fix:** Changed initial text in `.ui` to "Cancel". Added
`ui->closeButton->setText(tr("Close"))` at the end of `on_exportButton_clicked()` so
the label changes to "Close" only after a successful export completes.

---

## 2026-05-25 - Backup dialog closeButton labelled "Close" before any operation runs

**Files:** `oscar/backupdialog.{cpp,ui}`

**Symptom:** The Backup dialog's Cancel/Close button showed "Close" on first open and
reverted to "Close" after a failed or cancelled backup, even though no backup had
completed successfully.

**Root cause:** `backupdialog.ui` initialised `closeButton` with text "Close", and
`onBackupFailed()` reset it to "Close" instead of "Cancel".

**Fix:** Changed the initial text in `.ui` to "Cancel". Changed `onBackupFailed()` to
set the label back to "Cancel". On success the dialog calls `accept()` and closes, so
no "Close" state is needed. Matches the same fix applied to Share and Restore dialogs.

---

## 2026-05-24 - Restore dialog: rename label shows wrong text; dialog hidden by taskbar (#190)

**Files:** `oscar/restoredialog.{h,cpp,ui}`

**Symptom 1:** The conflict-resolution group showed the rename radio as "Rename — import
as <profile name>_restored", which is wrong since the actual rename now produces
"(copy N)" names. The static label was never updated to match the real proposed name.

**Symptom 2:** After pressing Download (cloud link) or Validate (local file), the
infoGroup and nameGroup become visible, growing the dialog. On Windows, if the dialog
was near the bottom of the screen, the expanded portion was hidden behind the taskbar.

**Root cause 1:** The rename radio text was a static string in the .ui file. Nothing
updated it when the conflict group was shown.

**Root cause 2:** `onValidationFinished()` showed groups and grew the dialog but never
checked or corrected the dialog's position relative to the available screen area.

**Fix 1:** Added `computeRenameSuggestion(baseName)` helper (strips existing " (copy N)"
suffix, finds lowest free copy number). Called in `updateConflictForName()` to set the
rename radio label to the exact proposed name each time a conflict is shown.

**Fix 2:** Added `ensureOnScreen()` using `QTimer::singleShot(0, ...)` to run after the
layout engine has computed the new dialog size, then clamps `frameGeometry()` to
`QScreen::availableGeometry()` (which excludes the taskbar). Called at the end of
`onValidationFinished()`.

---

## 2026-05-24 - Restore dialog: rename suggestion stacks suffixes on repeated restores (#189)

**File:** `oscar/restoredialog.cpp` (rename radio toggled handler)

**Symptom:** Restoring the same profile a second time presents a conflict. Clicking the
rename radio appended "_restored" to whatever was in the name field. If that candidate
also conflicted, clicking rename again produced "_restored_restored". For share packages
the suffix also looks wrong: "John (Shared)_restored" (underscore abuts parenthetical).

**Root cause:** The handler blindly appended `"_restored"` to the current name field
text without checking uniqueness, and `setText` → `updateConflictForName` would detect
another conflict on the freshly-appended name, requiring the user to click Rename again.

**Fix:** Replace the append with a loop: strip any existing `" (copy N)"` suffix from
the base name to get the root, then try "root (copy 2)", "root (copy 3)", ... until a
non-conflicting candidate is found. One click on Rename always produces the correct
unique name regardless of how many copies already exist.

---

## 2026-05-24 - Restore dialog: share package not detected when downloaded from cloud (#188)

**Files:** `oscar/restoredialog.cpp` (`onValidationFinished`),
`oscar/database/backup/backup_manifest.{h,cpp}`,
`oscar/database/backup/profile_backup.{h,cpp}`,
`oscar/sharedialog.cpp`, `oscar/backupdialog.cpp`

**Symptom:** When a share .oscar file is downloaded via a cloud link (Dropbox, Google
Drive, etc.) and restored from the Restore Profile dialog, the proposed profile name
is the bare original username — not `"username (Shared)"`. If that username already
exists locally, the conflict-rename path proposes `"username_restored"` instead. The
disk path (browsing for the `share_*.oscar` file) showed `"username (Shared)"` correctly.

**Root cause:** Share-package detection in `onValidationFinished()` checked only whether
`QFileInfo(path).fileName().startsWith("share_")`. The `CloudDownloader` saves to a temp
file named `oscar_download_XXXXXX.oscar`, which does not carry the `share_` prefix, so
the detection always returned `false` for cloud-originated packages.

**Fix:** Added a `package_type` field ("share" or "backup") to the manifest.
`BackupManifest::setPackageType()` writes it; `ProfileBackup::setPackageType()` carries
the value through from the calling dialog. `ShareDialog` sets "share",
`BackupDialog` sets "backup". `RestoreDialog::onValidationFinished()` reads
`package_type` from the manifest first and falls back to the filename check for
old packages that predate this field.

---

## 2026-05-24 - Share dialog Close button stuck as "Cancel" after successful share (#187)

**File:** `oscar/sharedialog.cpp` (`onBackupCompleted`, `onUploadFinished`)

**Symptom:** After a successful share operation (File destination or cloud upload), the
Close button retains the label "Cancel". Clicking it triggers the cancellation branch,
which disables the button as "Cancelling..." — making the dialog impossible to dismiss.

**Root cause:** `on_shareButton_clicked` calls `setUiLocked(true)`, which sets
`m_operationActive = true` and renames the button to "Cancel". Both completion handlers
(`onBackupCompleted` for the File path and `onUploadFinished` for cloud) only called
`closeButton->setEnabled(true)` but never reset `m_operationActive` or the button text.
The click handler checks `m_operationActive` first, so the button always took the cancel
branch rather than calling `reject()`.

**Fix:** Added `m_operationActive = false` and `closeButton->setText(tr("Close"))` in
both completion handlers. The other input controls remain locked intentionally so the
user sees the result before the dialog can be reused.

---

## 2026-05-24 - Window drifts by frame border width on each restart (follow-up to #186)

**File:** `oscar/mainwindow.cpp` (`SetupGUI`, `closeEvent`, `RestartApplication`)

**Symptom:** After fixing #186 (geometry save on restart), the window still opened
one title-bar-height lower than its previous position on every restart triggered
by a profile rename.  The horizontal position could also drift by the thin side-border
width, though that was less noticeable.

**Root cause:** `saveGeometry()` records the client-area origin; `restoreGeometry()`
on Windows reapplies it as if it were the frame origin, shifting the client area down
(and slightly right) by the frame decoration sizes.  The existing Windows-only clamping
code in `SetupGUI` only corrected when the window went off-screen, so the drift was
silently accepted for windows fully on-screen.

**Fix:**
- Both save sites (`closeEvent` and `RestartApplication`) now also write
  `MainWindow/frameTopLeft` (a `QPoint`) from `frameGeometry().topLeft()` when the
  window is not maximized.
- The Windows `QTimer::singleShot` correction pass at startup reads that saved
  frame origin and calls `move()` with the appropriate client-area offset so the
  frame lands at exactly the saved position, then clamps to the available screen area
  as before.

---

## 2026-05-24 - Window geometry not preserved on restart after profile rename (GitLab #186)

**File:** `oscar/mainwindow.cpp` (`RestartApplication`)

**Symptom:** When OSCAR restarts after a profile rename, the main window reopens
with the geometry from the previous normal session exit rather than the geometry
at the time of the rename/restart.

**Root cause:** `closeEvent()` is responsible for saving window geometry to
`QSettings`, but `RestartApplication()` exits via `QApplication::exit()` + `::exit(0)`,
bypassing `closeEvent()` entirely. The geometry saved was therefore stale — from
whatever the last normal session exit recorded.

**Fix:** Added an explicit geometry save block at the top of `RestartApplication()`,
before launching the new process. Uses the same `QSettings` group and key as
`closeEvent()` so the restarted instance reads the correct value on startup.

Closes #186

---

## 2026-05-24 - Profile selector not shown after import or restore

**Files:** `oscar/mainwindow.cpp` (`on_action_Import_OSCAR_Data_triggered`,
           `on_actionRestore_Profile_triggered`)

**Symptom:** After successfully importing or restoring a profile, the new profile
did not appear to the user. The profile list was correctly refreshed in the
background, but OSCAR stayed on whichever tab was active (e.g. Daily), so the
user never saw the updated profile selector. Reported as "didn't show up until
after a restart" — the rename-triggered auto-restart coincidentally landed on
the profile selector tab, which is why the profile appeared after that restart.

**Root cause:** `profileSelector->updateProfileList()` was called correctly, but
`ui->tabWidget->setCurrentWidget(profileSelector)` was never called afterward.

**Fix:** Added `ui->tabWidget->setCurrentWidget(profileSelector)` after
`updateProfileList()` in both import and restore handlers.

Closes #184

---

## 2026-05-24 - Empty Journal/Summaries directory created unnecessarily

**Files:** `oscar/SleepLib/machine.cpp` (`Machine::Load`),
           `oscar/profileimporter.cpp` (`ProfileImporter::copyJournalFolders`)

**Symptom:** After creating a new profile and importing CPAP data, an empty
`Journal_xxx/Summaries/` directory appeared in the profile data folder.  Same
empty directory was also created during a 1.7.1→2.0 profile migration.  In
OSCAR 2.0 all journal data lives in the database; the legacy `Summaries/`
subdirectory is never read or written, so it should not be created.

**Root cause (two paths):**

1. `Machine::Load()` file-based fallback (for machines not yet loaded from DB):
   line 808 unconditionally called `dir.mkpath(summarypath)` before it knew
   whether any `.000` files existed to populate that directory.  For the Journal
   machine this always produced an empty `Summaries/` on the next profile open.

2. `ProfileImporter::copyJournalFolders()` explicitly created the empty
   `Journal_xxx/Summaries/` subdirectory when copying the journal folder
   structure during a 1.7.1 import.

**Fix:**
- `machine.cpp`: Removed the entire "move old files to correct locations" block
  (SleepyHead-era dead code that relocated `.000`/`.001` files from the machine
  root to `Summaries/`/`Events/`).  OSCAR 2.0 never writes `.000` files, so the
  block was permanently unreachable — and its unconditional `mkpath(summarypath)`
  was what created the empty `Summaries/` folder.  The file-based fallback now
  goes straight to reading from the existing `Summaries/` subdirectory; if it
  does not exist, `entryList()` returns empty and no directory is created.
- `profileimporter.cpp`: Removed the three lines that created the empty
  `Summaries/` subdirectory; only the `Journal_xxx/` directory itself is created.

---

## 2026-05-23 - HTML files not copied to build output on plain Build (GitLab #182)

**File:** `oscar/oscar.pro`

**Symptom:** Changes to `Htmldocs/*.html` (e.g. `release_notes.html`) were not reflected
in the Help/About dialog after a plain Build. A Rebuild or manual qmake run was required.

**Root cause:** The copy of `Htmldocs/*.html` → `build/Html/` was done via `system(xcopy)`
/ `system(cp)` calls inside the `.pro` file, which execute only at qmake time — not at
compile time.

**Fix:** Replaced the platform-specific `system()` loops for HTML files with a `COPIES`
entry (`html_copies.files` / `html_copies.path`). qmake's `COPIES` mechanism generates
proper Makefile dependency rules so a plain Build copies any changed HTML files automatically.

---

## 2026-05-22 - Backup success message box appears behind main window (GitLab #180)

**File:** `oscar/backupdialog.cpp` (`BackupDialog::onBackupCompleted`)

**Symptom:** After a successful backup, the QMessageBox confirmation sometimes appeared
behind the main window rather than on top of the backup dialog. The .oscar file was
created correctly, but users saw no notification and were left with a dialog showing
only an active Cancel button and no way to proceed.

**Root cause:** Qt/Windows z-order issue. `createBackup()` runs synchronously in the
main thread, using `QCoreApplication::processEvents()` for UI responsiveness. During
that processing, window focus could shift to the main window. When `onBackupCompleted`
subsequently created the QMessageBox, Qt parented it to the dialog but painted it
behind the already-focused main window.

**Fix:** Call `raise()` and `activateWindow()` on the dialog immediately before
showing the QMessageBox, ensuring the dialog has focus before the box is created.

---

## 2026-05-21 - Yuwell YH-825 BiPAP pressure chart flat at zero (Format C decode targeted CPAP byte)

**File:** `oscar/SleepLib/loader_plugins/yuwell_loader.cpp` (`YuwellFormatC::OpenSession`)

**Symptom:** Yuwell YH-825 BiPAP (model `YH825A`, mode S/T) imports cleanly via the
existing Format C path — hours, tidal volume, respiratory rate, leak, and AHI counts all
populate — but the pressure chart shows a flat zero line for every session. Affects any
Yuwell Format C device running BiPAP mode (S / T / ST / VGPS / AUTOS — modes `0x01-0x05`).
GitLab issue #178.

**Root cause:** `YuwellFormatC::OpenSession` was written against the YH-830 CPAP/APAP and
only handled `mode == YUWELL_FORMATC_CPAP` (`0x00`) and `mode == YUWELL_FORMATC_APAP` (`0x06`).
The other five mode constants in `yuwell_loader.h:12-18` (S / T / ST / VGPS / AUTOS) fell
through to `MODE_UNKNOWN`. More importantly, the per-record decode read `pressure` from
record offset `0x0C`, which is unused (always zero) in BiPAP records — the device stores
IPAP and EPAP as little-endian `u16 * 10` at record offsets `0x02-0x03` and `0x04-0x05`,
which the loader was skipping over via `skipRawData(10)`.

**Fix:**
1. Read IPAP / EPAP from record offsets `0x02-0x05` (replaces the 10-byte skip with two
   `u16` reads and a 6-byte skip — net byte arithmetic unchanged, so CPAP/APAP reads at
   `0x0C` / `0x0D` still hit the right offsets).
2. Allocate `CPAP_IPAP` / `CPAP_EPAP` event lists alongside the existing `CPAP_Pressure`.
3. Branch the per-record emission on `mode`: CPAP/APAP keep emitting `CPAP_Pressure`
   unchanged; the five BiPAP-class modes emit to `CPAP_IPAP` and `CPAP_EPAP` instead.
4. Map the five unhandled BiPAP modes to existing `CPAPMode` enum values: S/T/ST →
   `MODE_BILEVEL_FIXED`, VGPS → `MODE_AVAPS`, AUTOS → `MODE_BILEVEL_AUTO_VARIABLE_PS`.

**Verification:** Candidate decoding confirmed end-to-end against the Yuwell BreathCare
vendor app for the YH-825 sample: ramp from IPAP 8.5 / EPAP 4.5 to IPAP 16 / EPAP 12 over
15 minutes, exact match to the device's actual therapy settings. CPAP/APAP execution path
is byte-identical to the original code when `mode == 0x00` or `mode == 0x06`, preserving
YH-830 behaviour.

---

## 2026-05-21 - DV6 pressure graph invisible on full-night sessions

**File:** `oscar/SleepLib/loader_plugins/intellipap_loader.cpp` (`load6HighResData`)

**Symptom:** CPAP_Pressure graph blank on full-night DV6 sessions with R.BIN high-res data;
same sessions rendered correctly when zoomed in far enough to trigger non-accelerated rendering.
Sessions without R.BIN data (L.BIN only) showed correct pressure via EVL_Event.

**Root cause:** `load6HighResData` created the CPAP_Pressure EventList as `EVL_Waveform`
(1 Hz). The accelerated rendering path in `gLineChart::paint()` maps samples to pixel columns
and draws a vertical line from `min_py` to `max_py` per column. At full-night scale (~43 s
per pixel), slowly-changing pressure produces the same `py` for every sample in a column,
so `min_py == max_py` → zero-length line → invisible. The non-accelerated path (active when
zoomed in) draws actual line segments and works correctly. All other CPAP loaders use
`EVL_Event` for pressure, which always uses the non-accelerated rendering path.

**Fix:** Changed `CPAP_Pressure` in `load6HighResData` from `EVL_Waveform` to `EVL_Event`
with one `AddEvent` per pressure byte (`pressure1` at `ti`, `pressure2` at `ti + 1000`),
matching the BMC loader pattern.

**Note:** Existing sessions imported with the old `EVL_Waveform` format must be reimported
from backup or SD card to display correctly.

---

## 2026-05-20 - Time Alignment code review: 14 issues fixed (oscar2-align-clocks)

**Files:** `oscar/devicetimecorrectiondialog.cpp`, `oscar/driftanalysisdialog.cpp`,
`oscar/SleepLib/machine.cpp`, `oscar/SleepLib/machine.h`,
`oscar/SleepLib/machine_common.h`, `oscar/SleepLib/profiles.cpp`,
`oscar/daily.cpp`, `oscar/database/device_time_correction_repository.cpp`,
`oscar/database/database_schema.cpp`

**Issue 1 (Critical):** Clicking a drift row in Corrections dialog, then nudging + Save,
would silently destroy the drift model. Fix: `populateControlsFromRow` now returns early
for drift rows, leaving `m_staged.id = 0` and showing a read-only mode label.

**Issue 2 (Critical):** Bookmark drift used `sessions.first()->correctionMs()` on a
`Day` returned by `GetDay(date, MT_CPAP)`. Since `Day::sessions` holds all session types,
`first()` could be an oximeter. Fix: loop to find the first MT_CPAP session at all three
call sites in `daily.cpp`.

**Issue 3 (Critical):** Legacy `clockDrift` migration wrote one offset row per existing
CPAP day, so future imports got no correction. Fix: write a single open-ended offset row
from the earliest CPAP date.

**Issue 5 (Important):** Open-ended rows stored as `""` for timezone type but
`"2099-12-31"` for all others. Fix: `effectiveDateRange` now uses `""` for all
open-ended rows; timezone special case retained only for the non-advanced (single-night)
path where timezone is inherently open-ended.

**Issue 7 (Important):** Navigating Daily while a staged correction was in progress
silently discarded it. Fix: `setDate` prompts Save/Discard/Cancel when the date changes.

**Issue 8 (Minor):** Comment said "schema version 16" for the device_time_corrections
table; corrected to version 17.

**Issue 9 (Minor):** Drift model stored slope as `c1 = slope + 1.0` to distinguish from
constant rows. Fix: store raw slope; discriminate on `row.type == "drift"` in
`correctionMs()`; backward-compat in `reloadCorrectionsFromDb` strips the old sentinel.

**Issue 10 (Minor):** SQL used integer literal `c1 = 0` to exclude drift rows in upsert
predicates. Fix: removed the redundant `c1 = 0` predicate — `type = :type` already
excludes drift rows when called with non-drift types.

**Issue 11 (Minor):** Linear regression in `onFitDrift` used the uncentered formula,
losing precision for short windows. Fix: mean-centered formula.

**Issue 13 (Minor):** `rebuildMachine` was duplicated identically in both dialogs. Fix:
added `Machine::reloadCorrectionsFromDb(Machine*)` static helper; both dialogs delegate
to it. Handles old drift row sentinel encoding (`c1 - 1.0` backward compat).

**Issue 15 (New, not in original review):** "Date Added" column in Corrections history
showed UTC date from `applied_at`; adding a correction at 11 pm local time appeared as
the next calendar day. Fix: convert to local time before truncating to date.

---

## 2026-05-20 - Time Alignment Codex review: 3 remaining bugs fixed (oscar2-align-clocks)

**Files:** `oscar/devicetimecorrectiondialog.cpp`, `oscar/SleepLib/profiles.cpp`,
`oscar/SleepLib/machine.cpp`

**Bug A (P1 — Stale preview after device switch):** `onDeviceChanged` discarded the
`previous` parameter, so `clearStagedAndRevert()` rebuilt the *new* machine rather than
the one that held stale preview rows. Fix: named the `previous` parameter and, when a
staged preview exists, call `resetToNewMode()` + `rebuildMachine(prevMach)` using the
machine extracted from `previous`.

**Bug B (P2 — Corrections loaded after day bucketing):** `LoadMachineData` loaded
correction rows after `mach->Load()` and `calculateDailySummaries()`, so `AddSession`
bucketed sessions by raw (uncorrected) timestamps. Fix: moved `reloadCorrectionsFromDb`
into the existing machine loop before `mach->Load()`; removed the now-redundant
post-load loop. `Machine::AddSession` now computes a corrected first-time
(`rawFirst + correctionMs(rawDate)`) for split-time and day-bucketing comparisons.

**Bug C (P3 — Offset display wraps above 24 h):** `QTime(0,0,0).addMSecs()` silently
wraps at 24 h, so a stored offset > 86 400 000 ms displayed as a smaller value. Fix:
clamp the displayed milliseconds to 86 399 999 and show "Offset exceeds 24 hours and
cannot be displayed precisely." in the warning label.

---

## 2026-05-20 - Dreem import gives no warning when user selects Excel file instead of CSV (#176)

**Files:** `oscar/SleepLib/loader_plugins/dreem_loader.cpp`

**Symptom:** The Dreem web portal exports data as .xlsx (sometimes with a .csv extension).
Importing such a file produced 0 sessions and only a generic "There was a problem
opening" notification with no explanation.

**Fix:** Detect ZIP/XLSX magic bytes (`PK`) at the start of the file in `openCSV()`.
If found, show a QMessageBox directing the user to use Apple2Dreem instead.

---

## 2026-05-20 - Event Flags graph shown with misleading rebuild message on sleep-stage-only days (#174)

**Files:** `oscar/Graphs/gFlagsLine.cpp`

**Symptom:** On a day with only Dreem sleep stage data and no CPAP data, the Event Flags
graph appeared and displayed "Database Outdated. Please Rebuild CPAP Data", which is
irrelevant — no CPAP data exists for that day.

**Root cause:** `m_rebuild_cpap` was set to true whenever no FLAG/SPAN channels were
found, regardless of whether any CPAP sessions existed. The `m_empty` fallback and
`isEmpty()` also treated any day events (including sleep stage events) as sufficient to
show the graph.

**Fix:** Guard all three checks on `!m_sessions.isEmpty()` so the graph is hidden and
the rebuild message suppressed when no CPAP sessions are present for the day.

---

## 2026-05-20 - Dreem import does not remember last used directory (#175)

**Files:** `oscar/SleepLib/common.h`, `oscar/mainwindow.h`, `oscar/mainwindow.cpp`

**Symptom:** The Dreem CSV import dialog opened in the last oximetry directory instead
of the last Dreem import directory.

**Fix:** Added `STR_PREF_LastDreemPath` preference key; added optional `folderPrefKey`
parameter to `importNonCPAP()`; Dreem import action passes the new key.

---

## 2026-05-19 - Remove ANGLE/Qt5 dead code from graphics engine selection (#173)

**Files:** `oscar/main.cpp`, `oscar/mainwindow.h`, `oscar/mainwindow.cpp`,
`oscar/newprofile.cpp`, `oscar/preferencesdialog.cpp`,
`oscar/SleepLib/common.h`, `oscar/SleepLib/common.cpp`

**Changes:**
1. Shift-key at launch now toggles between OpenGL and Software engines (previously always forced Software).
2. Added `--OpenGL` command-line option (case-insensitive) to force OpenGL engine.
3. Made `--legacy` command-line option case-insensitive.
4. Removed `GFX_ANGLE` from the engine enum and all supporting code — ANGLE is not supported in Qt6.
5. Removed `--hires`/`--hiresoff` command-line stubs — Qt5 leftovers with no effect.
6. Removed `-l` (force-login) command-line option and `force_login` parameter from
   `RestartApplication()` — obsolete since password protection was removed.

---

## 2026-05-18 - Create ZIP of OSCAR database — memory, UI, and progress bugs (#172)

**Files:** `oscar/zip.cpp`, `oscar/zip.h`, `oscar/mainwindow.cpp`, `oscar/mainwindow.ui`,
`oscar/SleepLib/progressdialog.cpp`

**Symptom:** Zipping a large database (28 GB) exhausted all system RAM and froze OSCAR.
Progress bar stayed at 0%, abort button showed as "Ab" and did nothing.

**Root causes:**
1. `ZipFile::AddFile` called `f.readAll()` — loaded the entire file into a `QByteArray`
   before passing to miniz. Fix: replaced with `mz_zip_writer_add_read_buf_callback`
   streaming (64 KB chunks via callback).
2. Read callback had no `processEvents()` — event loop never spun during compression,
   freezing the UI and preventing abort. Fix: `notifyReadProgress()` called every 4 MB.
3. Abort button added to `hlayout` after dialog was already shown — squeezed to "Ab".
   Fix: moved to its own row in `vlayout`.

---

## 2026-05-16 - Per-database dialog preferences migrated from QSettings to app_preferences

**Files:** `database/reports_initializer.cpp`, `exports/report_exporter.cpp`,
`importprofile.cpp`, `backupdialog.cpp`, `restoredialog.cpp`, `sharedialog.cpp`,
`exports/journalnotesdialog.cpp`

**Symptom/issue:** Several dialog preferences (last export folder, last backup dir,
CSV report version, report tree state, etc.) were stored in the system-wide QSettings
registry. Users with multiple databases saw settings bleed across databases.

**Root cause:** QSettings stores to a single system-wide registry key regardless of
which database is open. The correct store for per-database UI preferences is the
`app_preferences` table in the current database.

**Fix:** Replaced `QSettings` save/load with `AppPreferencesRepository` in all
affected dialogs. Categories used: `Reports`, `ReportExporter`, `ImportProfile`,
`BackupDialog`, `RestoreDialog`, `ShareDialog`, `JournalNotesDialog`. The `csv_reports_version`
key was a functional bug — it caused reports to not be re-seeded correctly when
switching databases.

---

## 2026-05-16 - Add Purge Range of Days feature (#166)

**Files:** `oscar/mainwindow.ui`, `oscar/mainwindow.h`, `oscar/mainwindow.cpp`,
`oscar/purgerangedaysdialog.h`, `oscar/purgerangedaysdialog.cpp`, `oscar/oscar.pro`

**Summary:** Added "Purge Range of Days..." under Data → Advanced. New `PurgeRangeDaysDialog`
collects start/end date (pre-filled with current day) and data-type selection (6 radio buttons
matching single-day purge). A `QProgressDialog` loop calls new helper `purgeDayData()` per day
with cancel support; `purgeDay()` refactored to reuse the same helper.

---

## 2026-05-16 - Profile selector sort order not remembered across restarts (#165)

**File:** `oscar/profileselector.cpp`

**Symptom:** Clicking a column header in the profile selector to sort the list worked
during the session, but the sort reset to "Profile name, ascending" on every restart.

**Root cause:** `updateProfileList()` always called `sortByColumn(0, Qt::AscendingOrder)`
unconditionally, discarding any user-chosen sort.

**Fix:** Connected `QHeaderView::sortIndicatorChanged` in the constructor to save the
chosen column and order via `AppPreferencesRepository` under category `"ProfileSelector"`
(keys `sortColumn`, `sortOrder`). `updateProfileList()` now restores those values
instead of hard-coding column 0. Stored in the database's `app_preferences` table, so
the preference is per-database — users with multiple databases get a different
remembered sort for each.

---

## 2026-05-16 - VREM loader: data not saved to database (Plots Disabled + no machine save)

**File:** `oscar/SleepLib/loader_plugins/vrem_loader.cpp`

**Symptoms:** Same "Plots Disabled" symptom as ResVent (#162) and Yuwell (#163), but
with an additional failure mode: no data was ever committed at all because
`machine->Save()` was entirely absent from `VREMLoader::Open()`.

**Root causes (two):**
1. `OscarDataParser()` called `session->Store()` before `Machine::Save()`, same race
   as ResVent/Yuwell — on first import the machine has no DB ID so Store() skips all
   database writes but clears the changed flag.
2. `Machine::Save()` was never called anywhere in `VREMLoader::Open()`, so even for
   re-imports the machine record and its sessions were never finalized in the database.

**Fix:**
- Removed the premature `session->Store(machine->getDataPath())` call from
  `OscarDataParser()`.
- Added `machine->Save()` in `Open()` after `OscarDataParser()` returns, inside the
  per-OD-folder loop so each machine is saved when its sessions are complete.

---

## 2026-05-16 - Yuwell loader: all graphs show "Plots Disabled" after navigating between days

**File:** `oscar/SleepLib/loader_plugins/yuwell_loader.cpp`

**Symptoms:** Same as ResVent (#162). Import data via Yuwell loader; daily page looks
correct for the last day, but navigating to any earlier day shows "Plots Disabled" on
all graphs. Navigating back to last day also then shows "Plots Disabled".

**Root cause:** Identical to ResVent bug. All four Yuwell format variants (FormatA,
FormatB, FormatC, FormatD) called `sess->Store()` before `Machine::Save()`, so on
first import the machine had no database ID. Store() skipped all database writes but
cleared the changed flag, leaving events permanently absent from the database.

**Fix:** Removed the four premature `sess->Store(mach->getDataPath())` calls (one per
format variant). Machine::Save() → SaveTask::run() handles the full save after the
machine is in the database.

---

## 2026-05-16 - ResVent loader: all graphs show "Plots Disabled" after navigating between days

**File:** `oscar/SleepLib/loader_plugins/resvent_loader.cpp`

**Symptoms:**
1. Import data via ResVent loader; last day displayed on daily page looks correct.
2. Navigate to any earlier day → all graphs show "Plots Disabled".
3. Navigate back to last day → also shows "Plots Disabled".

**Root cause:**
`LoadSession()` called `session->Store()` directly before `Machine::Save()` was called.
`Session::Store()` checks `s_machine->getDatabaseId() > 0` before saving to DB; on a
first import the machine has no DB ID yet, so the `else` branch fires and database
storage is **skipped entirely**. However, `s_changed` is still cleared (`s_changed = false`).

When `Machine::Save()` subsequently runs it:
1. Saves the machine to the database (giving it a DB ID).
2. Skips `SaveTask` for these sessions because `IsChanged() == false`.
3. Calls only `StoreToDatabase()` (session metadata) for sessions with `sessionRowId == 0`.
   `StoreEvents()` is **never called** — waveform/event data is never written to the DB.

The daily page initially shows the last day correctly because sessions are still in memory
with `s_events_loaded = true`. When the user navigates to another day, `daily.cpp`
calls `d->CloseEvents()` on all loaded days, purging in-memory events. Subsequent
display of any day tries to reload events from the DB, finds none, and shows
"Plots Disabled".

**Fix:**
Removed the direct `session->Store(machine->getDataPath())` call from `LoadSession()`.
`Machine::Save()` → `SaveTask::run()` already calls `Store()` correctly: it executes
*after* `Machine::SaveToDatabase()` has given the machine a DB ID, so both
`StoreToDatabase()` and `StoreEvents()` succeed and events reach the database.

**Note:** Existing profiles that were imported with the broken loader will have session
metadata in the database but no event data. Those sessions need to be deleted and
re-imported (delete the machine's data folder and re-import from SD card).

---

## 2026-05-16 - Weight graph: wrong units in legend, "lb oz" format on Y-axis

**Files:** `oscar/SleepLib/common.h`, `oscar/SleepLib/common.cpp`,
`oscar/Graphs/gYAxis.cpp`, `oscar/Graphs/gOverviewGraph.cpp`

**Symptoms:**
1. The upper-right legend of the Weight graph showed the raw stored value (kg) as a plain
   decimal (e.g. "80.37") regardless of the user's selected unit system.
2. Y-axis tick labels displayed "176lb 6oz" — the ounces component adds length without
   useful precision for axis scale marks.
3. After editing the profile to change the unit system, Y-axis labels kept the old unit
   system until OSCAR was closed and re-opened; the legend updated immediately because it
   already read directly from `p_profile`.

**Root causes:**
1. The legend value was computed with `QString::number(f, 'f', 2)` for all non-time
   channels, with no special case for `Journal_Weight`.
2. `weightString()` (used by `gYAxisWeight::Format`) always returned full precision
   including ounces in English mode, but Y-axis values are in raw kg so they never round
   to whole pounds after conversion.
3. `gYAxisWeight` stored `m_unitsystem` at construction time. Editing the profile via
   "Edit Profile" does not call `RebuildGraphs`, so the axis object kept the old unit
   system while the legend (which reads `p_profile->general->unitSystem()` at paint time)
   updated correctly.

**Fix:**
- Added `bool rounded = false` parameter to `weightString()`. When `true` in English mode,
  rounds to the nearest pound and omits ounces (`"176lb"`); in metric, rounds to whole kg.
- `gYAxisWeight::Format` now reads unit system live from `p_profile->general->unitSystem()`
  at paint time (falling back to `m_unitsystem` only when no profile is open), and passes
  `rounded = true`.
- The legend section in `gOverviewGraph::paint` checks for `code == Journal_Weight` and
  calls `weightString(f, p_profile->general->unitSystem())` instead of raw `%2f`.

---

## 2026-05-16 - Overview page tooltips obscured by large mouse pointer (GitLab #160)

**Files:** `oscar/Graphs/layer.h`, `oscar/Graphs/gGraphView.cpp`,
`oscar/Graphs/gSummaryChart.cpp`, `oscar/Graphs/gSessionTimesChart.cpp`,
`oscar/Graphs/gOverviewGraph.cpp`

**Symptom:** Graph tooltips were positioned with their upper-left corner at the mouse
hotspot, causing a large cursor to overlap and obscure part of the tooltip content.

**Root cause:** `gToolTip::calculateRect` always placed the tooltip at `moveTo(m_pos)`,
ignoring the stored `m_alignment` value. All Overview chart tooltips originate in
`gSummaryChart::draw` (shared by `gAHIChart`, `gUsageChart`, `gTTIAChart`, etc.), not
`gOverviewGraph`.

**Fix:** Added `TT_AlignBottomLeft` (and `TT_AlignBottomRight`) to the `ToolTipAlignment`
enum and handled them in `calculateRect` via `moveBottomLeft`/`moveBottomRight`. Updated
all Overview tooltip call sites to use `TT_AlignBottomLeft` with the anchor offset 20px
right of the mouse hotspot, placing the tooltip above and to the right of the cursor.

---

## 2026-05-15 - Statistics: right-align Days/AHI/FL columns in Changes to Device Settings (GitLab #158)

**File:** `oscar/statistics.cpp` — `GenerateRXChanges()`

**Symptom:** Days, AHI, and FL columns in the Changes to Device Settings table were
left-aligned; numbers looked untidy and FL values crowded the adjacent Machine column.

**Fix:** Right-aligned all three numeric columns with `padding-right` (16px for Days and
AHI, 32px for FL) in both the `<th>` header and `<td>` data cells.

---

## 2026-05-15 - Bookmarks search field: visibility, clear button, no-profile crash (Mantis #201, GitLab #157)

**Files:** `oscar/mainwindow.ui`, `oscar/mainwindow.cpp`

**Symptoms:**
1. Bookmarks panel search field had white text on light blue background — poor visibility.
2. Clear button showed a refresh/reload icon — wrong semantic.
3. Clicking the clear button (or pressing Enter in the filter field) with no profile open
   crashed OSCAR with a null pointer dereference.

**Root causes:**
1. & 2. Cosmetic choices in the original UI design.
3. `updateFavourites()` dereferenced `p_profile` on its first line with no null guard.

**Fixes:**
- Search field: black text on `rgb(220,232,255)` background; magnifying glass icon
  (`edit-find.png`) shown via `QLineEdit::addAction(LeadingPosition)`, hidden as soon as
  the user starts typing.
- Clear button: replaced `refresh.png` icon with bold `✕` text; turns red on hover.
- Added `if (!p_profile) return;` guard at the top of `updateFavourites()`.

---

## 2026-05-14 - New profile inherits channel settings from currently-open profile

**File:** `oscar/SleepLib/profiles.cpp` — `Profiles::Create()`

**Symptom:** Channel settings (enabled state, colours, thresholds) for a newly-created
profile were copied from the profile that was open at the time, instead of using the
schema-defined defaults.

**Root cause:** `schema::channel` is a global `ChannelList` that is mutated in place by
`Profile::loadChannels()` when a profile opens. `Profiles::Create()` never reset this
global before building the new profile, so `initializeChannelsFromSchema()` (called on
the new profile's first open, when no DB row exists) wrote the previously-open profile's
values instead of true defaults.

**Fix:** At the start of `Profiles::Create()`, just before constructing the new `Profile`
object, save the current profile's channel state (so it can be reloaded later) and then
call `schema::resetChannels()` to restore hardcoded defaults. The new profile is then
initialized from a clean schema.

---

## 2026-05-15 - Session bar on Event Flags graph shifts when other graphs are zoomed

**File:** `oscar/Graphs/gFlagsLine.cpp` — `gFlagsGroup::paint()`

**Symptom:** When the user zooms in on any other graph (Flow Rate, Pressure, etc.), the
session-boundary bar at the top of the Event Flags graph shifts position while the flag
lines themselves stay fixed — causing the bar to be misaligned with the events it brackets.

**Root cause:** `gFlagsGroup::paint()` derived its `minx`/`maxx` from
`g.graphView()->GetXBounds()`, which returns the graphview's current *zoomed* bounds
(`m_minx`/`m_maxx`). But the Event Flags graph has `blockZoom() = true`, so its flag
lines (`gFlagsLine::paint()`) correctly ignore the zoom and use `g.rmin_x`/`g.rmax_x`
(full-day bounds). On every zoom-triggered repaint the session bar used zoomed coords
while the flags used full-day coords, producing a visible mismatch.

**Fix:** Applied the same `blockZoom()` guard used in `gFlagsLine::paint()`: when
`g.blockZoom()` is true, use `g.rmin_x`/`g.rmax_x`; otherwise use `g.min_x`/`g.max_x`.
This makes the session bar, the time-range text, and the line cursor all consistent
with the flags.

---

## 2026-05-14 - Session bar misaligned on Event Flags graph when oximeter data widens day range (#155)

**Files:** `oscar/Graphs/gFlagsLine.cpp`, `oscar/Graphs/gFlagsLine.h`

**Symptom:** When a day includes both CPAP and oximeter data, the gray session-boundary
bars at the top of the Event Flags graph appeared at wrong positions — shifted and
incorrectly scaled — producing an on/off pattern that missed session transitions.
On CPAP-only days the bar was correct (coincidentally).

**Root cause:** `gFlagsGroup::paint` computed session bar positions using
`m_start`/`m_duration` (CPAP-only time bounds set at `SetDay` time), but the graph's
X axis spans the full day range including non-CPAP data. When oximeter sessions
extended beyond the CPAP window, the mapping was wrong.

**Fix:** Replaced `m_start`/`m_duration` with the already-computed `minx`/`maxx`/`dur`
variables (from `g.graphView()->GetXBounds()`) used by all other content in the same
paint function. Removed the now-unused `m_start` and `m_duration` members.

---

## 2026-05-14 - Window drifts down by title-bar height on restart when sized to fill work area (#153)

**Files:** `oscar/mainwindow.cpp` (constructor)

**Symptom:** On Windows 11, if the user manually resizes the main window to fill the
available desktop area (top of screen to top of taskbar), then exits and restarts OSCAR,
the window is restored approximately one title-bar height lower, hiding the bottom
behind the taskbar.

**Root cause:** Qt's `restoreGeometry()` on Windows misplaces a manually-maximised
(but not Qt-maximised) window by one title-bar height on restore.

**Fix:** After the window is shown, clamp `frameGeometry()` to `screen()->availableGeometry()`
using a `QTimer::singleShot(0, ...)`. Guarded with `#ifdef Q_OS_WIN` because Linux/X11
WM decorations arrive asynchronously after `show()`, making `frameGeometry()` unreliable
at that point.

---

## 2026-05-14 - Regression: Fusion theme restart fails with lock error (#152)

**Files:** `oscar/preferencesdialog.cpp` (`PreferencesDialog::Save()`)

**Symptom:** Changing the Fusion theme in Preferences/Appearance triggers a restart.
The new OSCAR instance shows "This OSCAR database folder is already open in another
instance of OSCAR." The old OSCAR window briefly remains visible then disappears.

**Root cause:** `Save()` calls `RestartApplication()` which calls `CloseProfile()`
(setting `p_profile = nullptr`) then spawns the new process and calls
`QApplication::exit()`. `Save()` still returned `true`, so `on_okButton_clicked()`
called `accept()`, `pd.exec()` returned `Accepted`, and
`on_actionPreferences_triggered()` executed post-dialog code that dereferenced the
now-null `p_profile`. The crash killed the old process before `lockFile.unlock()`
ran, leaving `oscar.lock` on disk. The new process found the stale lock and aborted.

**Fix:** Return `false` from `Save()` immediately after calling `RestartApplication()`.
This prevents `accept()` from being called, skips the post-dialog UI rebuilds, and
allows the process to exit cleanly via `QApplication::exit()` with `lockFile.unlock()`
properly called.

---

## 2026-05-14 - Popout graph window does not repaint until mouse is moved over it (#151, Mantis #316)

**Files:** `oscar/Graphs/gGraphView.cpp` (`gGraphView::popoutGraph()`)

**Symptom 1:** When a graph is popped out (right-click → Pop out Graph), the new dock
window opens but the graph is not painted correctly until the user moves the mouse over
the window.

**Symptom 2:** When a graph in the popout window is closed (X button on dock widget),
the remaining graphs in the window are not repainted until the user moves the mouse over
the window.

**Root cause:** For Qt6 `QOpenGLWidget`, calling `update()` immediately after showing a
new dock window posts a deferred paint event, but the FBO content may not be composited
back to the screen until the window finishes settling (show/activation events, focus
changes). The result sits in the FBO unseen until user interaction (mouse move) triggers
another paint cycle. On close, no repaint was triggered at all for remaining graphs.

**Fix:** Two changes in `popoutGraph()`:
1. Added a `QTimer::singleShot(50ms)` callback that calls `gv->update()` and
   `dock->update()` after the window has fully settled (show/activation/focus events done).
2. Connected `newDockWidget::visibilityChanged` to a lambda that calls `update()` on all
   remaining `gGraphView`s and the dock window whenever a dock widget is shown or hidden.

---

## 2026-05-13 - Records panel shows AHI instead of RDI when RDI preference is set (#150)

**Files:** `oscar/statistics.cpp`

**Symptom:** In the Records panel right sidebar, the Best/Worst AHI records and Best/Worst
Device Settings sections always displayed AHI values and labels, even when the user had
selected RDI in Preferences > CPAP. Mantis #298.

**Root cause:** `UpdateRecordsBox()` hardcoded `day->calcAHI()`, `tr("AHI: %1")`, and
`rx.ahi` throughout, with no check of `p_profile->general->calculateRDI()`. The
`rxAHILessThan` sort comparator also always used `rx.ahi`, so the best/worst device
settings were selected on the wrong metric when RDI mode was active.

**Fix:** Added `bool rdi` / `QString ahitxt` variables derived from the preference at
the top of `UpdateRecordsBox()`. AHI Records now use `day->calcRDI()` vs `day->calcAHI()`
for the stored value, and all labels use `ahitxt`. Best/Worst Device Settings use
`rx.rdi / rx.hours` vs `rx.ahi / rx.hours`, and `rxAHILessThan` sorts by `rdi` when
the preference is set.

---

## 2026-05-13 - Right sidebar does not restore last-used panel on startup (#149)

**Files:** `oscar/SleepLib/appsettings.h`, `oscar/SleepLib/appsettings.cpp`, `oscar/mainwindow.h`,
`oscar/mainwindow.cpp`

**Symptom:** On startup, the right sidebar always showed the Records panel, regardless of
which panel (Navigation, Bookmarks, or Records) was last selected by the user. Mantis #16.

**Root cause:** `mainwindow.cpp` hardcoded `ui->toolBox->setCurrentIndex(2)` and no preference
was saved when the user switched panels.

**Fix:** Added `RightSidebarPanel` preference (default 2) to `AppSettings`. Startup now restores
the saved index. New `on_toolBox_currentChanged(int)` slot persists the index whenever the user
switches panels.

---

## 2026-05-13 - Print report omits last graph when it is the only graph on the last page (#148)

**Files:** `oscar/reports.cpp`

**Symptom:** When printing a Daily (or Overview) report, the last graph is silently omitted
if it would be the only graph on the final page.

**Root cause:** `graph_slots` (line 393) was computed as
`int(6 - (virt_height - top) / (full_graph_height + normal_height))`, which is
`floor(6 * top / virt_height)`. For a typical header height of ~400 px on a ~2896 px
virtual page, this evaluates to `floor(0.83) = 0`. However the drawing loop increments
`top` by `full_graph_height + normal_height/2` per graph — slightly less than `virt_height/6`
— so only 5 graphs actually fit on page 1, not 6. With `graph_slots = 0`, the formula
`pages = ceil(N / 6)` gives 1 page for N=6, but 2 are actually needed. When graph 6 triggers
a page break, `page(2) > pages(1)` fires and the loop breaks before drawing the last graph.

**Fix:** Replaced `floor` with `ceil`:
`graph_slots = (int)ceilf((float)graphs_per_page * (float)top / virt_height)`.
Mathematically proven that `ceil(6*top/H) >= 6 - k_max` always, so `pages` is never
under-estimated. At worst, `pages` over-estimates by 1 (footer says "Page 1 of 2" when
there is only 1 page), which only occurs for very small headers.

---

## 2026-05-13 - Crash on F12 screenshot when no profile is open (#147)

**Files:** `oscar/mainwindow.cpp`

**Symptom:** Pressing F12 to take a screenshot with no profile open causes OSCAR to crash
immediately after the screenshot file is saved successfully.

**Root cause:** `MainWindow::saveProfilePath()` dereferences `p_profile` unconditionally
via `(*p_profile)[folderProfileName] = pathName`. When no profile is open, `p_profile` is
null, causing a null pointer dereference.

**Fix:** Added `if (p_profile)` guard in `saveProfilePath()`, consistent with the adjacent
`profilePath()` function which already handles the null case correctly.

---

## 2026-05-12 - Journal data (notes, feelings, weight) not saved after a session is deleted (#135)

**Files:** `oscar/daily.cpp`, `oscar/daily.h`

**Symptom:** After clearing all content from a Daily Notes page and navigating away
(which correctly deletes the empty journal session), returning to that date and entering
new data (notes, feelings, weight) would not be saved. Intermittent for notes; consistent
for feelings and weight on dates with no CPAP data.

**Root cause (new — this fix):** `deleteJournalSession` removes the session from the
machine's sessionlist and the Day's sessions list but leaves the Day object in
`profile->daylist`. On the next visit, `CreateJournalSession` calls `p_profile->GetDay(date)`
which finds the empty Day, then calls `cday->first()` which returns 0 (since `Day::first()`
skips journal sessions and there are no other sessions). `Machine::AddSession` rejects any
session with `first == 0`, so the new session is never added to the Day, and `GetJournalSession`
cannot find it in `Unload` — nothing is saved.

**Root cause (original — this fix also):** When all journal content was cleared, the empty
journal session was persisted to the database with only a `LastUpdated` timestamp, causing
the calendar to show a bold date with no actual data.

**Fix:**
- Added `isJournalSessionEmpty()` static helper and `Daily::deleteJournalSession()` to
  remove the session from both memory and DB when all meaningful fields are cleared.
- In `CreateJournalSession`, added `cday->first() > 0` guard so that an empty Day
  (no non-journal sessions) falls back to the default 20:00 timestamp rather than
  passing 0 to `Machine::AddSession`.

---

## 2026-05-11 - System Information dialog missing database schema version (#144)

**File:** `oscar/main.cpp`

**Symptom:** Help > System Information showed OSCAR version, Qt version, OS, graphics engine,
and data directory, but did not include the database schema version.

**Root cause:** No entry for schema version was added to the build info list.

**Fix:** Added `#include "database/database_schema.h"` to `main.cpp` and called
`addBuildInfo()` with `DatabaseSchema::CURRENT_SCHEMA_VERSION` immediately after
the data directory line.

---

## 2026-05-11 - Import from 1.7.1: graph height (and other app settings) not applied until restart (#142)

**File:** `oscar/profileimporter.cpp` — `ProfileImporter::migrateAppSettings()`

**Symptom:** After importing a profile from OSCAR 1.7.1, settings such as Graph Height on
the Preferences > Appearance page show a stale value from the previous OSCAR 2.0 session
instead of the value from the imported 1.7.1 profile.

**Root cause:** `migrateAppSettings()` correctly copies keys from 1.7.1's `Preferences.xml`
into `p_pref`, but `AppSetting`'s in-memory member variables (e.g. `m_graphHeight`) are
only populated at construction and are not updated when `p_pref`'s values change at runtime.

**Fix:** After saving the migrated settings, delete `AppSetting` and reconstruct it from
the updated `p_pref` so the in-memory cache immediately reflects the imported values.

---

## 2026-05-11 - File > Database > Delete hangs UI when database is on slow storage (NAS)

**File:** `oscar/database/database_delete_dialog.cpp` — `DatabaseDeleteDialog::onDeleteClicked()`

**Symptom:** OSCAR becomes unresponsive during deletion when the database folder is on a
NAS or other slow storage, because `QDir::removeRecursively()` was called on the main thread.

**Root cause:** Synchronous recursive directory removal on the main (UI) thread.

**Fix:** Moved `removeRecursively()` to a background thread via `QtConcurrent::run()`.
A `QFutureWatcher` + `QEventLoop` keeps the UI pumping while waiting. A 2-second
`QTimer` defers showing a frameless "Deleting, please wait…" dialog, so fast
local-SSD deletions complete silently with no extra UI.

---

## 2026-05-11 - File > Database > Open accepts any folder, not just ones with a database

**File:** `oscar/mainwindow.cpp` — `MainWindow::on_actionDatabaseOpen_triggered()`

**Symptom:** User could select any arbitrary folder via File > Database > Open and OSCAR
would attempt to open it as a database, even if it contained no oscar.db file.

**Root cause:** No validation that the selected folder actually contains `oscar.db` before
calling `switchToDatabase()`.

**Fix:** Added a check for `oscar.db` in the selected folder; shows a warning and returns
early if the file is absent.

---

## 2026-05-11 - Profile import does not migrate channel customizations from 1.7.1

**Files:** `oscar/profileimporter.cpp`, `oscar/SleepLib/profiles.cpp`, `oscar/SleepLib/profiles.h`

**Symptom:** When importing a 1.7.1 profile, user-modified channel settings (colors, labels,
enabled state, thresholds) set via the Preferences dialog were not preserved — the imported
profile always had schema defaults.

**Root cause:** The importer called `initializeChannelsFromSchema()` unconditionally after
import, ignoring `channels.dat` in the source profile folder, which is where 1.7.1 stores
per-profile channel customizations.

**Fix:** Added an optional `channelsDatDir` parameter to `loadChannelsFromDat()` and
`migrateChannelsToDatabase()`. The importer now calls `migrateChannelsToDatabase(sourcePath)`
to read `channels.dat` directly from the source profile without copying the file.
Falls back to schema defaults when no `channels.dat` is present.

---

## 2026-05-11 - File > Edit Profile opens wrong profile when none is open

**File:** `oscar/mainwindow.cpp` — `on_action_Edit_Profile_triggered()`

**Symptom:** When no profile was open and a profile was selected in the profile list,
File > Edit Profile opened the editor for the last-used profile instead of the selected one.

**Root cause:** The menu handler always used `AppSetting->profileName()` (last opened
profile) rather than the currently selected profile in the list.

**Fix:** When no profile is open (`p_profile == nullptr`), use `selectedProfileName()`
(delegates to `profileSelector->selectedProfileName()`) to get the selected row's profile
name. Also added early return if the name is empty (nothing selected).

---

## 2026-05-11 - Show disk usage fails when no profile is open (#138)

**File:** `oscar/profileselector.cpp` — `on_diskSpaceInfo_linkActivated()`

**Symptom:** Clicking "Show disk usage information" on the Profiles page showed nothing
if no profile was currently open. Also showed data for the open profile rather than the
selected profile.

**Root cause:** Handler passed `p_profile` (the open profile, which is null when no
profile is open) instead of the selected profile.

**Fix:** Use `selectedProfileName()` to look up the selected profile in
`Profiles::profiles` and pass that pointer to `getProfileDiskInfo()`.

---

## 2026-05-10 - Edit Profile dialog layout unified (#137)

**Files:** `oscar/newprofile.ui`

**Symptom:** Group boxes on the CPAP, Doctor Info, and Profile pages did not align with the
bottom of the group boxes on the Personal Info page. Address/notes text areas had excessive
vertical expansion. On the Profile page, the Profile Info and Locale Settings group boxes
split the page evenly instead of the Profile Info box being sized to its content.

**Fix:** Removed forced 40 px spacers from the Contact Info, Doctor/Clinic Info, and Locale
Settings group boxes. Added minimum height (55 px) to address and notes text areas so they
stay compact by default but can grow. Added internal expanding spacers to group boxes with
only fixed-height fields (Personal Info, Locale Settings) so extra page height is absorbed
cleanly within each box. Set Locale Settings group box to Expanding vertical size policy so
it takes all remaining height on the Profile page. Reduced dialog height from 450 to 440 px.

---

## 2026-05-10 - Remove password support (#136)

**Files:** `oscar/newprofile.ui`, `oscar/newprofile.h`, `oscar/newprofile.cpp`,
`oscar/profileselector.h`, `oscar/profileselector.cpp`, `oscar/mainwindow.h`,
`oscar/mainwindow.cpp`, `oscar/SleepLib/profiles.h`,
`oscar/database/user_info_repository.h`, `oscar/database/user_info_repository.cpp`,
`oscar/database/backup/profile_backup.h`, `oscar/database/backup/profile_backup.cpp`

**Symptom:** OSCAR supported weak SHA1-based profile passwords with no recovery mechanism;
forgotten passwords required manual database editing beyond most users' abilities.

**Fix:** Removed all password support. The `password_hash` column is left as a dead column
in the `user_info` table (no schema migration). Old backups restoring into the current
schema will simply ignore the column value since the application never reads it.

---

## 2026-05-09 - Edit SQL window illegible on KDE dark mode (#134)

**Files:** `oscar/sqleditor.cpp`

**Symptom:** On Kubuntu 24.04 LTS with dark mode enabled, the SQL text in the Edit SQL
window was white on white (unreadable).

**Root cause:** Qt's `setColorScheme(Light)` hint is not guaranteed on KDE Plasma; the
KDE platform theme can still supply a dark-palette text color (white) to individual
widgets. `QPlainTextEdit` had no explicit text color, so white text appeared against the
default light background. The read-only path also set `background-color: #f0f0f0` without
a matching `color`, compounding the issue.

**Fix:** Set explicit `background-color: white; color: black` on `queryEdit` in the
constructor and in both branches of `setReadOnly()`.

---

## 2026-05-07 - Feelings: range button invisible and wrong value/format in print report (#132)

**Files:** `oscar/daily.cpp`, `oscar/daily.ui`, `oscar/reports.cpp`

**Symptom:** The Feelings (ZombieMeter) range toggle in the Daily Notes panel was
styled as plain text with no border, making it invisible as a button. The Print Daily
report showed the internal storage value (user-entered × 10) with a "/10" suffix
instead of the user-facing value.

**Root cause:** The `Units10_100` QPushButton had `border: none` and zero padding,
rendering it as flat text. The report code passed the raw stored value (0–100 scale)
to `QString::arg()` without dividing by 10 and appended "/10" literally.

**Fix:** Removed the flat styling so the button renders natively; changed label text
to "0..10" / "0..100" (range format); added `margin-left` to separate it from the
spinbox. Report now divides by 10 (normal mode) or shows as-is (zombie mode), with
"(0 .. 10)" / "(0 .. 100)" appended for clarity. No "/10" suffix.

---

## 2026-05-07 - Channel names persist in wrong language after language change (#130)

**Files:** `oscar/SleepLib/schema.h`, `oscar/SleepLib/profiles.cpp`

**Symptom:** After switching OSCAR's language and back, graph legends, Statistics
labels, and Preferences event/waveform lists remained in the previous language for
the affected profile. Only profiles that had been open during a non-English session
were affected.

**Root cause (two parts):**
1. `saveChannelsToDatabase()` never wrote a language tag to `profile_preferences`,
   so stored channel names had no language stamp. The tag in `profile_preferences`
   was stale (left over from the old `channels.dat` era).
2. `loadChannelsFromDatabase()` compared the stale `profile_preferences.Language`
   tag against QSettings — both happened to be `en_US` — so `changing_language`
   stayed false and the German/Dutch names were loaded unchanged.

**Fix:**
- Added `defaultFullname()` / `defaultLabel()` / `defaultDescription()` accessors
  to `Channel` in `schema.h` (expose schema-init defaults set by `tr()` at startup).
- `saveChannelsToDatabase()`: writes `STR_PREF_Language = currentLanguage()` before
  saving, stamping the language the names are actually in.
- `loadChannelsFromDatabase()`: added a secondary check that counts how many stored
  `fullname` values differ from the current-language schema defaults. If more than
  half differ, the stored data is treated as being in the wrong language and schema
  defaults are used instead. Threshold logic preserves legitimate user customizations
  (which affect only a small subset of channels).

---

## 2026-05-07 - oscar.lock not released before teardown, blocking restart (#131)

**Files:** `oscar/main.cpp`

**Symptom:** When OSCAR restarted for a language change, the new process (which
waits 1 second via `-p`) sometimes failed to acquire oscar.lock and exited, leaving
no OSCAR running.

**Root cause:** The `QLockFile lockFile` destructor runs after `mainapp.exec()`
returns, but only after `delete mainwin`, `Profiles::Done()`, and
`DatabaseManager::close()` complete. On a slow machine or large database this
teardown can take more than 1 second, causing a race with the new process.

**Fix:** Call `lockFile.unlock()` immediately after `mainapp.exec()` returns,
before any teardown, so the new instance can always acquire the lock in time.

---

## 2026-05-07 - Feelings: /10 suffix shown in UI and wrong value printed (#129)

**Files:** `oscar/daily.cpp`, `oscar/reports.cpp`

**Symptom:** The Feelings (ZombieMeter) spinbox in the Daily page Notes panel showed
a "/10" label after the value. The Print Daily report printed the internal storage value
(user-entered × 10, e.g. 70) with a "/10" suffix instead of the user-facing value (e.g. 7.0).

**Root cause:** `setup_ZombieUIWidgets()` set the `Units10_100` button text to `"/10"` in
normal mode. The report code passed the raw stored value (0–100 scale) to `QString::arg()`
without dividing by 10, and appended `"/10"` literally in the format string.

**Fix:** `daily.cpp`: changed `/10` label text to empty string in normal mode.
`reports.cpp`: divide stored value by 10 and format with 1 decimal in normal mode;
show as-is (0 decimals) in zombiemeter mode. Removed `/10` suffix from format string.

---

## 2026-05-05 - Early startup log messages missing from debug.txt (#126)

**Files:** `oscar/logger.h`, `oscar/logger.cpp`

**Symptom:** Log messages from approximately the first 0.6 seconds of startup were
absent from debug.txt, though they appeared on stderr and in the UI debug pane.

**Root cause:** `initializeLogger()` installs the message handler but `logToFile()` is
not called until after the data directory and lock file are confirmed (~220 lines later
in main.cpp). During that window `m_logStream` was null, so `appendClean()` silently
skipped the file write.

**Fix:** Added `m_preFileBuffer` to `LogThread`. Messages are stashed there when the
file is not yet open. `logToFile()` flushes the buffer to the file before proceeding.

---

## 2026-05-06 - Lock file not released on early exit (#128)

**Files:** `oscar/main.cpp`

**Symptom:** If OSCAR exits early (e.g. database version too new), `oscar.lock` remains
on disk. The next OSCAR startup sees the stale lock and refuses to open the database,
reporting it is already open in another instance.

**Root cause:** `QLockFile` was heap-allocated (`new`) and never `delete`d. The destructor
(which calls `unlock()` and removes the lock file) was never invoked on early `return`.

**Fix:** Changed to stack allocation so the destructor fires automatically on any exit
path from `main()`.

---

## 2026-05-06 - Journal note "0" during startup migration (#125, follow-up)

**Files:** `oscar/profileimporter.cpp`

**Symptom:** Even after the 2026-05-04 fix, testers who triggered the 1.7.1 import via
the startup migration flow (fresh install with no 2.0 data) still saw journal notes as "0".
Users who imported via the menu after a normal startup were unaffected.

**Root cause:** `schema::init()` was called at line 218 of `importProfile()` — after
`migrateMetadata()` at line 103. During startup migration `main.cpp`'s `schema::init()`
(at line 971) had not yet run, so `Journal_Notes` was still 0 (C++ global default).
`sess->settings.contains(0)` returned false even though the key `0xd000` was in the
QHash, so the note was not stored correctly.

**Fix:** Moved `schema::init()` to before the `migrateMetadata()` call in `importProfile()`.
Removed diagnostic-only logging added in commits 65e1b870 and da0ef95d.

---

## 2026-05-04 - Journal note imported from 1.7.1 displayed as "0" (#125)

**Files:** `oscar/SleepLib/session.cpp`, `oscar/profileimporter.cpp`

**Symptom:** After importing a profile from OSCAR 1.7.1, a journal note could appear
as the text "0" instead of the original note content.
**Root cause:** Two bugs: (1) `StoreToDatabase()` stored a `Journal_Notes` row even when
the note text was empty (e.g. if the QVariant from the 1.7.1 binary file failed to
deserialise as a QString), resulting in `data_type="text"` with an empty `json_value`.
(2) `LoadFromDatabase()` required `!json_value.isEmpty()` for the "text" branch; an
empty `json_value` fell through to the numeric fallback and loaded `setting.value` (= 0),
which displayed as "0".
**Fix:** `StoreToDatabase` now skips writing `Journal_Notes` when the text is empty.
`LoadFromDatabase` no longer requires non-empty `json_value` for the "text" branch
(empty note loads as "", not 0); logs a `qWarning` when `json_value` is empty.
`migrateJournalFromSource()` added a post-load check: if `Journal_Notes` is present
but not a non-empty QString, it is discarded and a warning logged with the session ID.

---

## 2026-05-04 - Two instances on same folder cause data corruption (#124)

**Files:** `oscar/main.cpp`

**Symptom:** Two OSCAR instances opened on the same database folder simultaneously
would cause SQLite write conflicts and profile state corruption.
**Root cause:** No exclusion mechanism prevented concurrent access to the same folder.
**Fix:** Added `QLockFile` at `<datadir>/oscar.lock`. On startup, after the data folder
is confirmed writable, OSCAR acquires the lock. If the lock is already held, the user
is warned and OSCAR exits. `setStaleLockTime(0)` prevents auto-recovery of stale locks.

---

## 2026-05-04 - Database switch: process not started; Preferences.xml created (#123)

**Files:** `oscar/mainwindow.cpp`, `oscar/SleepLib/preferences.cpp`

**Symptom 1:** Switching databases via File ▸ Database ▸ Recent sometimes failed to
start the new OSCAR process.
**Root cause:** The new process read `Settings/AppData` from QSettings immediately after
the current process wrote it, with no guarantee the registry write was visible in time.
**Fix:** Pass `--datadir <path>` on the command line so the new process receives the
target database path directly, bypassing QSettings entirely for the initial open.

**Symptom 2:** `Preferences.xml` was created in the data folder on each database switch.
**Root cause:** `switchToDatabase()` wrote `Settings/AppData` (the new path) to QSettings
before the current process exited. During shutdown, `GetAppData()` returned the new path
while `p_pref->p_filename` still pointed at the old database. `Preferences::Save()` saw
the mismatch and fell through to its XML fallback.
**Fix:** The current process no longer updates `Settings/AppData` — the new process sets
it via `--datadir`. Also hardened `Preferences::Save()` to never write XML for the
`"Preferences"` object under any condition; logs a warning and returns if the DB path
guard fails.

---

## 2026-05-02 - File > Database menu: Preferences.xml re-creation and empty Recent list (#120)

**Files:** `oscar/mainwindow.cpp`, `oscar/SleepLib/appsettings.h`, `oscar/SleepLib/appsettings.cpp`

**Symptom 1:** `Preferences.xml` was re-created after a database switch.
**Root cause:** `switchToDatabase()` called `RecentDatabases::setActive()` before `p_pref->Save()`.
`setActive()` updates `Settings/AppData` immediately, so `GetAppData()` returns the new
path. `Preferences::Save()` guards with `p_filename.startsWith(GetAppData())`; once the
path changed, that check failed and Save() fell through to writing the XML file instead
of saving to the database.
**Fix:** `switchToDatabase()` now calls `CloseProfile()` and `p_pref->Save()` first
(while `GetAppData()` still points at the old database), then writes `Settings/AppData`
and adds to the Recent list.

**Symptom 2:** Database menu disappeared (and Recent list appeared empty) after switching
to a different database.
**Root cause:** `showDatabaseMenu` was stored in the `app_preferences` database table.
A new or different database defaults the preference to `false`, hiding the Database menu.
**Fix:** `showDatabaseMenu` getter/setter now use `QSettings` directly, so the preference
persists across all database switches.

---

## 2026-05-02 - File > Database menu (#120)

**Files:** `oscar/mainwindow.cpp` / `.h` / `.ui`, `oscar/SleepLib/appsettings.h` / `.cpp`,
`oscar/preferencesdialog.ui` / `.cpp`, `oscar/main.cpp`, `oscar/oscar.pro`,
new: `oscar/database/recent_databases.{h,cpp}`, `oscar/database/database_delete_dialog.{h,cpp}`

**Feature:** Added `File ▸ Database ▸ New / Open / Recent / Delete` submenu enabling
support staff and developers to create, switch between, and delete OSCAR databases
in arbitrary locations. Visibility controlled by a new "Add database menu items"
checkbox in Preferences ▸ General (default: off).

**Also removed** orphan `on_actionChange_Data_Folder_triggered` (and its UI action)
which had been hidden and unreachable since the data-folder feature was reworked.

---

## 2026-05-02 - Calendar: hasoxi not set for CPAP machines with built-in oximeter

**File:** `oscar/daily.cpp` — `Daily::UpdateCalendarDay()`

**Symptom:** Calendar day was not shown in green (CPAP + Oxi color) for CPAP machines
that have a built-in oximeter (SpO2/Pulse data stored in the CPAP day rather than
a separate MT_OXIMETER day).

**Root cause:** `hasoxi` was only set when `FindDay(date, MT_OXIMETER)` returned
a non-null pointer. CPAP machines with integrated oxi store their data in the CPAP
day's channels (OXI_SPO2, OXI_Pulse, POS_Movement) rather than in a separate
MT_OXIMETER day object.

**Fix:** Reused the `FindDay(MT_CPAP)` pointer and added a `channelHasData()` check
for OXI_SPO2, OXI_Pulse, and POS_Movement channels on the CPAP day.

---

## 2026-05-01 - BMC loader: Default y-axis mode identical to Auto-Fit

**File:** `oscar/SleepLib/session.cpp` — `Session::StoreDB()`

**Symptom:** On the Daily page, toggling between Default and Auto-Fit y-axis scaling modes
produced no visible change for graphs loaded from the BMC loader (e.g. Pressure, Flow Rate,
Tidal Volume). The correct behavior was present in OSCAR 1.7.1 and for ResMed profiles
in OSCAR 2.0.

**Root cause:** Three-step failure chain:
1. The BMC loader never calls `setPhysMin`/`setPhysMax` for its channels (only `CPAP_FLG`
   gets explicit values).
2. `Session::StoreDB()` read physMin/physMax using `m_physmin.value(id, 0)` — raw map
   access with 0 as default — rather than calling `Session::physMin(id)`. For BMC channels
   the maps were empty, so 0/0 was stored in the database for all non-FLG channels.
3. On reload from DB, `m_physmin[id] = 0` and `m_physmax[id] = 0` were cached. When
   `gGraph::physMinY()`/`physMaxY()` iterated layers, the gLineChart layer was skipped
   (`tmp == 0 && physMaxy() == 0`), returning 0 for both. Default mode's early-return
   guard (`if (maxy > miny)`) failed (0 is not > 0), causing it to fall through to the
   same Auto-Fit rounding path. In OSCAR 1.7.1 this did not manifest because there was
   no database layer — `physMin(id)` was always lazily evaluated from live event data.

**Fix:** Changed `StoreDB` to call `physMin(id)` / `physMax(id)` (the accessor functions)
instead of the raw map read. The accessors trigger the lazy `floor(Min)` / `ceil(Max+0.5)`
computation for channels that never had `setPhysMin`/`setPhysMax` called, and return the
correct explicit value for channels (like CPAP_FLG) that did.

**Note:** Existing BMC sessions already in the database have physMin=0/physMax=0 stored and
will continue to show the old behaviour until the profile is re-imported.

---

## 2026-05-01 - Graph title overflows into adjacent graphs when title is too long

**File:** `oscar/Graphs/gGraph.h`, `oscar/Graphs/gGraph.cpp` — `gGraph::paint()`

**Symptom:** On the Daily page, the vertical graph title text could overflow into adjacent
graphs when the graph panel was too short to fit the title at the default font size.

**Root cause:** The title was always drawn with `mediumfont` (12pt bold) regardless of
the available graph height. No clipping was applied, so long titles spilled into
neighbouring panels.

**Fix:** Before queuing the title text, compare `fm.horizontalAdvance(title)` (which
becomes the visual height after 90° rotation) against the graph height. If it exceeds
the height, reduce the font point size by 1pt steps down to a 7pt minimum. The adjusted
font is stored in a new `QFont m_titleFont` member on `gGraph` so the `QFont *` stored
in the text queue remains valid until it is consumed by `DrawTextQue`. (Closes #113)

---

## 2026-05-01 - BMC loader: "Plots Disabled" for SpO2/Pulse when no Oxi accessory attached

**File:** `oscar/SleepLib/loader_plugins/bmc_loader.cpp` — `BmcLoader::ExportSession()`

**Symptom:** After importing BMC data without an Oxi accessory, the Daily graph page
immediately showed "Plots Disabled" for SpO2 and Pulse Rate charts. Navigating away and
back to the same day made the charts disappear (correct behaviour), but they should not
have appeared at all on the first view.

**Root cause:** The loader unconditionally called `AddEventList()` for `OXI_SPO2` and
`OXI_Pulse` before the waveform loop, creating empty `EventList` objects. The graph code
renders "Plots Disabled" for any channel present with zero data points. The empty lists
are never persisted to the database (session save skips empty EventLists), so they
vanish on reload — ResMed's loader never exhibits this because it only creates a channel
after confirming it has at least one valid sample.

**Fix:** Changed to lazy initialisation — `wSpO2` and `wPulse` start as `nullptr` and are
only created (via `AddEventList`) on the first packet with a non-zero SpO2 or pulse value.
If no Oxi data is present in the session, neither EventList is created.

---

## 2026-05-01 - BMC legacy loader: missing first N minutes of session

**File:** `oscar/SleepLib/loader_plugins/bmcDataParsing.cpp` — `BmcData::FindValidSessions()`

**Symptom:** OSCAR displayed BMC sessions missing a variable number of minutes from the
beginning, compared to BMC's PAP-Link software.

**Root cause:** The December 2025 commit (e3834b9c) inverted the waveform crumb selection
logic. Crumbs are sparse index timestamps spaced 0x1000 (4096) packets apart in each
waveform file. The old code selected the **last crumb strictly before** `StartTimestamp`,
then `ReadWaveforms` read forward from that point and kept only packets within the session
window. The new code instead selected the **first crumb at-or-after** `StartTimestamp`,
causing `ReadWaveforms` to begin reading up to ~68 minutes into the session (the crumb
interval), silently discarding all waveform packets before that crumb.

**Fix:** Restored the original direction of the crumb search: iterate crumbs and keep
updating `chosenCrumb` while `crumb.Timestamp < usrSession.StartTimestamp`, then break.
The `!chosenCrumb.Timestamp.isValid()` guard from the new code was retained.

---

## 2026-04-30 - Warn when importing from a different CPAP machine (#107)

**Files:** `oscar/mainwindow.cpp` — `MainWindow::selectCPAPDataCards()`;
`oscar/SleepLib/profiles.h` — `CPAPSettings`; `oscar/preferencesdialog.ui/cpp`;
`oscar/database/preferences_repository.cpp`

**Symptom / Feature:** No warning was shown when a user imported from an SD card belonging
to a different CPAP machine than the one previously imported into the profile. This could
silently mix data from two machines into one profile.

**Root cause:** The import flow had no serial-number cross-check before proceeding.

**Fix:** In `selectCPAPDataCards()`, after `PeekInfo()` retrieves the card's serial:
1. Check if the path is on a physical removable (FAT/VFAT) drive via `getDriveList()`.
2. If so, and if the new `WarnOnDifferentSDCard` CPAP preference is enabled (default: true),
   compare the card's serial against the most-recently-imported CPAP machine in the profile
   (`p_profile->GetMachine(MT_CPAP)`).
3. If both serials are non-empty and differ, show a `QMessageBox::Warning` naming both
   machines and require the user to click **Continue**; **Cancel** aborts the import.
   The check is skipped for folder/hard-drive/network imports (Use Case #3).
   A new "Warn when SD card is from a different machine" checkbox in Preferences → Import lets
   users with two machines on one profile (Use Case #2/4) disable the check.

---

## 2026-04-30 - Pop-out Time at Pressure graph shows incorrect X-axis (#109)

**Files:** `oscar/Graphs/gGraphView.cpp` — `gGraphView::popoutGraph()`,
`oscar/Graphs/MinutesAtPressure.h` — `MinutesAtPressure::CloneInto()`

**Symptom:** On the Daily page, popping out the Time at Pressure graph produces a window
where the X-axis (pressure axis) is enlarged/cut off and only part of the graph is shown.

**Root cause:** In `popoutGraph()`, the new pop-out `gGraphView` (`gv`) has `m_minx = 0`
and `m_maxx = 0` throughout its lifetime. `setDay()` is called before any graphs are added
to `gv`, so `ResetBounds()` finds an empty graph list and never sets `m_minx`/`m_maxx`.
When `MinutesAtPressure::RecalcMAP::setSelectionRange()` calls `gv->GetXBounds()`, it
receives `(0, 0)` instead of the day's actual time range. The recalculation then uses
`minTime = 0, maxTime = 0`, producing an incorrect pressure distribution. An existing
workaround in `updateTimesForEventList` partially compensated for the zero minTime but
failed entirely when clock drift was non-zero.

**Fix 1:** After setting `newgraph->min_x`/`max_x` in `popoutGraph()`, immediately copy
those values into `gv->m_minx`/`gv->m_maxx`. This ensures `GetXBounds()` returns the
correct day range for the recalculation.

**Fix 2:** Copy `initialized` in `CloneInto()` so the pop-out renders immediately with
the cloned pressure distribution data rather than showing a blank first frame.

---

## 2026-04-30 - Overview graph heights reset when File/Preferences OK clicked (#108)

**File:** `oscar/overview.cpp` — `Overview::RebuildGraphs()`

**Symptom:** After the user manually adjusts graph heights on the Overview page, opening
File/Preferences and clicking OK (even with no changes) resets all heights to the default.

**Root cause:** `mainwindow.cpp` unconditionally calls `overview->RebuildGraphs(true)` after
the Preferences dialog closes. Inside `RebuildGraphs`, `GraphView->LoadSettings("Overview")`
restored the correct heights, but the `if (reset)` block that follows immediately called
`GraphView->resetLayout()` (twice), overwriting every graph height with the global default.

**Fix:** Moved `LoadSettings("Overview")` and `settingsLoaded = true` to after the
`if (reset)` block, so saved heights are applied last and are not clobbered by `resetLayout()`.

---

## 2026-04-30 - Overview pressure graph scaled to setting instead of observed pressure (#104)

**File:** `oscar/Graphs/gPressureChart.cpp` / `gPressureChart.h`

**Symptom:** On the Overview page, the pressure bar chart's top bar and Y-axis maximum
were always driven by the machine's IPAPHi (or equivalent) pressure setting ceiling,
not by the pressure actually observed during therapy. For bilevel auto machines the top
bar showed the setting even when observed peak pressure was meaningfully lower.

**Root cause:** `populate()` called `addSlice(CPAP_IPAPHi)` for all auto/variable bilevel
modes, which reads `day->settings_max(CPAP_IPAPHi)` — the setting, not observed data.

**Fix:** Added `addObservedIPAPMax()` which reads `Day::Max(CPAP_Pressure)` (peak of the
combined pressure waveform stored in the session summary), falling back to
`Day::Max(CPAP_IPAP)` then to the setting if neither has data. All five
`addSlice(CPAP_IPAPHi)` calls in `populate()` replaced with `addObservedIPAPMax()`.
Added `Maxy()` override returning `m_maxy + 1` for 1 cmH2O headroom above the bars.

---

## 2026-04-29 - Extend line cursor through Event Flags graph (#102)

**File:** `oscar/Graphs/gFlagsLine.cpp` (`gFlagsGroup::paint`)

**Symptom:** The green vertical line cursor on the Daily page did not extend through the
Event Flags graph, breaking visual continuity.

**Root cause:** `gFlagsGroup::paint()` never implemented the cursor line drawing that
`gLineChart` and `gOverviewGraph` both have. No architectural barrier — simply an omission.

**Fix:** Added the standard 10-line cursor block (same pattern as `gLineChart::paint`)
after the outline rect is drawn, so the green line renders on top of the graph border.

---

## 2026-04-29 - Show calendar day in italic if it has a bookmark (#99)

**File:** `oscar/daily.cpp` (`Daily::UpdateCalendarDay`)

**Feature:** Calendar days that have at least one bookmark are now displayed in italic,
consistent with the existing visual encoding (bold = journal data, underline = position
data, colour = CPAP/oximeter presence).

**Implementation:** Retained the `Day*` pointer from `FindDay(date, MT_JOURNAL)` and
added a `hasbookmarks` check using `settingExists(Bookmark_Start)` plus a non-empty
list test on the journal session. `setFontItalic(true)` is applied to the
`QTextCharFormat` when the check passes.

---

## 2026-04-29 - Welcome page hides Oximetry block when oxi data comes from CPAP

**File:** `oscar/welcome.cpp` (`Welcome::GenerateOxiHTML`)

**Symptom:** The Welcome page's oximetry info block (icon, frame, "Most recent
Oximetry data...") was hidden for users whose CPAP machine has built-in oximetry,
because no dedicated `MT_OXIMETER` machine exists.

**Root cause:** `GetMachines(MT_OXIMETER)` returned an empty list, so
`haveoximeterdata` stayed false and the block was hidden. `LastDay(MT_OXIMETER)`
likewise returned an invalid date for the report link.

**Fix:** When no dedicated oximeter machine has data, fall back to checking
`channelAvailable("SPO2"|"Pulse")`. If oxi channels are present, set
`haveoximeterdata = true` with `oxiSourceType = MT_CPAP`. For the displayed date,
walk back from the last CPAP day to find one with SPO2/Pulse data; otherwise use
`LastDay(MT_CPAP)`. Mirrors the fix to `Statistics::GenerateCPAPUsage`.

---

## 2026-04-29 - Statistics page hides Oximeter section when oxi data comes from CPAP

**Files:** `oscar/statistics.h`, `oscar/statistics.cpp`
(`StatisticsRow::value`, `Statistics::GenerateCPAPUsage`)

**Symptom:** The "Oximeter Statistics" block on the Statistics page was not shown for
users whose CPAP machine has built-in oximetry (oxi channels stored in MT_CPAP
sessions rather than a dedicated MT_OXIMETER machine).

**Root cause:** The section-skip guard called `countDays(MT_OXIMETER, ...)` which
returns 0 when there is no dedicated oximeter machine, so `skipsection = true` hid
the entire block. All downstream `calcWavg/calcMin/etc.(channel, MT_OXIMETER, ...)`
calls also returned zero/null because `GetGoodDay(date, MT_OXIMETER)` cannot find
days whose only sessions are of type MT_CPAP.

**Fix:** Before the row-rendering loop in `GenerateCPAPUsage`, detect which machine
type actually holds oximetry data: `MT_OXIMETER` if a dedicated oximeter has data in
the report range, `MT_CPAP` if the SPO2/Pulse channels are available in CPAP sessions
but no dedicated oximeter data exists. This `oxiSourceType` is then substituted for
`MT_OXIMETER` in the `SC_HEADING` day-count check, the `SC_DAYS_HEADER` data lookups,
and passed as a new `typeOverride` parameter to `StatisticsRow::value()`, which uses
it instead of the row's nominal `type` for all Profile-level calc calls.

---

## 2026-04-29 - Viatom import silently fails after 1.7.1 migration (#97)

**Files:** `oscar/SleepLib/profiles.cpp` (`Profile::CreateMachine`),
`oscar/SleepLib/machine.cpp` (`Machine::SaveToDatabase`)

**Symptom:** After migrating a profile from OSCAR 1.7.1, importing Viatom oximeter
data appeared to succeed ("Imported 5 sessions") but all sessions were silently
discarded. All oximeter plots on the Daily page showed as disabled. Debug log
contained `UNIQUE constraint failed: machines.profile_id, machines.machine_id`
followed by "Machine not in database yet, skipping database storage" for every session.

**Root cause:** The 1.7.1 migration stored the Viatom machine with `serial_number=""`
in the DB (machines.xml had no serial element). `loadMachinesFromDatabase()` indexed
it in `MachineList["Viatom"][""]`. The Viatom loader called `CreateMachine()` with
`serial="25C2303495"` — not found under the empty key — so a new `Machine` object was
created with the same `m_id` but `m_database_id=0`. `SaveToDatabase()` tried to INSERT,
hitting `UNIQUE(profile_id, machine_id)`. With `m_database_id==0`, `Session::Store()`
logged a warning and returned without saving any events.

**Fix 1 (`CreateMachine`):** After the folder-scan determines `id` is non-zero, scan
the loader's existing `MachineList` entries by `m_id`. If found under a different serial
key, re-index it to the new serial and return the existing machine (preserving
`m_database_id`).

**Fix 2 (`SaveToDatabase`):** When `findBySerialLoaderAndProfile()` returns no match,
fall back to `findByProfileAndMachineId()`. If that finds a machine with the same
loader, adopt its DB ID and update the serial in the DB.

---

## 2026-04-28 - viatom_loader: SpO2=100 triggers spurious "Untested Data" warning

**File:** `oscar/SleepLib/loader_plugins/viatom_loader.cpp`

**Symptom:** Importing from a WellUe/Viatom OsRing_S oximeter triggered the
"Your Viatom device generated data that OSCAR has never seen before" warning
dialog, even though the data was valid.

**Root cause:** The SpO2 valid range check was `61–99%`. The OsRing_S can
record `SpO2=100`, which is a legitimate reading but fell outside the check,
producing an `UNEXPECTED_VALUE` warning.

**Fix:** Raised the upper bound from 99 to 100 in both `ParseFileViatom` (the
main Viatom path) and `ParseFilePOD2` (the POD2 path).

---

## 2026-04-27 - daily_summaries: drop bogus per-machine dimension (schema v16, #95)

**Files:** `oscar/database/database_schema.{h,cpp}`,
`oscar/database/daily_summary_repository.{h,cpp}`,
`oscar/database/backup/profile_restore.cpp`,
`oscar/SleepLib/profiles.cpp`, `oscar/mainwindow.cpp`,
`Notes/Database/DATABASE_SCHEMA_REFERENCE.md`

**Symptom:** None visible to users — but the schema was internally
inconsistent and three repository finders were unreachable from any call
site that used their default arguments.

**Root cause:** `daily_summaries` was defined with `machine_id` as part of
its natural key (`UNIQUE(profile_id, date, machine_id)`), even though a
row is a profile-day rollup that already aggregates across every machine
contributing sessions to the OSCAR day. Every caller passed `machineId =
0` intending "combined", but `calculateFromDay()` silently rewrote that
to the first enabled CPAP session's machine id; `create()` then stored
the row with that id rather than NULL. Meanwhile `findByProfileAndDate`,
`findRange`, and `exists` translated `machineId = 0` into
`WHERE machine_id IS NULL`, so they could never read back what the writer
had stored. The mismatch was invisible because none of those three
finders had any in-tree callers.

**Fix (schema v15 → v16):**
- Dropped `machine_id` column, its FK to `machines`, and
  `idx_daily_summaries_profile_machine`.
- Changed `UNIQUE(profile_id, date, machine_id)` to
  `UNIQUE(profile_id, date)`.
- `migrateV15ToV16` rebuilds the table (SQLite cannot drop a column
  inside a UNIQUE constraint without a rebuild). The data copy is
  `INSERT OR REPLACE` ordered to prefer machine-bound rows over NULL ones
  on the (profile_id, date) key — defensive only; current databases have
  exactly one row per (profile_id, date) already.
- `DailySummaryRepository` API simplified: the optional `machineId`
  parameter is gone from `findByProfileAndDate`, `findRange`,
  `calculateAndStore`, `calculateAndStoreFromDay`, and `exists`.
  `DailySummaryData::machineId` removed.
- Backup compatibility: v15 backups restore cleanly because
  `executeSqlFile()`'s existing `validColumns` filter (built from
  `PRAGMA table_info`) silently drops columns absent from the v16
  schema. The dead FK-remap special case for
  `daily_summaries.machine_id` was removed.

**Side effect:** Deleting a machine no longer touches `daily_summaries`
(previously the FK was `ON DELETE SET NULL`). This is consistent with
the new "rollup is a profile-day, not a machine-day" semantics.

---

## 2026-04-27 - CSV Export Wizard: rename/description not persisted to database (#94)

**Files:** `oscar/database/report_tree_model.{h,cpp}`,
`oscar/exports/report_exporter.cpp`

**Symptom:** Renaming a user report/folder or editing a description in the
CSV Export Wizard appeared to succeed, but changes were lost on close/reopen.

**Root cause (rename):** `ReportTreeModel` did not override `setData()`.
When Qt commits an inline edit (F2 or right-click → Rename), it calls
`QAbstractItemModel::setData()` with `Qt::EditRole`. Without the override,
the base `QStandardItemModel::setData()` ran — updating only the in-memory
item text — while `renameNode()` (which writes to DB) was never called.

**Root cause (description):** `onEditDescription()` discarded the bool
return value of `updateDescription()`, so silent DB failures showed no error.

**Fix:** Override `setData()` in `ReportTreeModel` to detect `Qt::EditRole`
changes on user non-root nodes, persist the new name to the database, then
fall through to the base class to update the model text. Added
`QMessageBox::warning` in `onEditDescription()` when `updateDescription()`
returns false.

---

## 2026-04-26 - Purge oximetry: stale stats remain in daily_summaries (#91)

**Files:** `oscar/mainwindow.cpp` — `MainWindow::purgeDay()`,
`MainWindow::on_actionPurgeCurrentDaysOximetry_triggered()`

**Symptom:** After purging oximetry data for a day, `daily_summaries.spo2_avg`,
`pulse_avg`, `pulse_min`, `pulse_max`, and `has_oximetry` retain the old values.
Statistics pages continue to show oximetry stats that no longer exist.

**Root cause:** `Session::Destroy()` calls `SessionRepository::remove()` which
cascade-deletes `session_summaries` (has `ON DELETE CASCADE` from sessions).
However, `daily_summaries` has no FK relationship to sessions — it is only linked
to profiles and machines — so deleting sessions has no effect on it. Neither purge
code path called `DailySummaryRepository::calculateAndStoreFromDay()` or
`invalidateDate()` after destroying the sessions.

**Fix:** After the session-destroy loop in both purge paths, look up the updated
`Day*` for the affected date. If sessions remain (e.g. CPAP data still present),
call `calculateAndStoreFromDay()` to recalculate the row via INSERT OR REPLACE.
If no sessions remain (day was entirely purged), call `invalidateDate()` to delete
the now-stale row.

---

## 2026-04-26 - SpO2 and pulse data missing from daily_summaries after oximetry import (#89)

**Files:** `oscar/mainwindow.cpp` — `MainWindow::importNonCPAP()`;
`oscar/oximeterimport.cpp`

**Symptom:** After importing oximetry data (via the oximeter wizard or file-based
loaders), `daily_summaries.spo2_avg`, `pulse_avg`, `pulse_min`, `pulse_max`, and
`has_oximetry` remain 0/false even though data is correctly in `session_channels`
and `session_summaries`.

**Root causes:**

1. `calculateDailySummaries()` is called only once at profile load when
   `existingCount == 0`. After any subsequent import no code calls it again, so
   the `daily_summaries` rows for affected dates are never updated with oximetry
   stats. (`mach->day[date]` and `profile->daylist[date]` point to the same Day
   object, so a single call sees combined CPAP+oxi sessions; `INSERT OR REPLACE`
   updates existing rows idempotently.)

2. `oximeterimport.cpp` called `count()`, `Min()`, and `Max()` for OXI_SPO2 and
   OXI_Pulse but not `avg()` or `wavg()`, leaving those fields as 0 in both
   `session_channels` and, consequently, `daily_summaries.spo2_avg`/`pulse_avg`.

**Fixes:**

- `importNonCPAP()`: call `p_profile->calculateDailySummaries()` after a
  successful import (`res > 0`). Covers Viatom, Dreem, Zeo, Somnopose.
- `oximeterimport.cpp`: add `session->avg()` and `session->wavg()` for
  OXI_Pulse and OXI_SPO2 before `mach->Save()`, then call
  `p_profile->calculateDailySummaries()` after `StoreMachines()`.

---

## 2026-04-25 - session_channels p95/median stored as 0 for OXI_Pulse and other channels (#88)

**Files:** `oscar/SleepLib/machine.cpp` — `Machine::Save()`;
`oscar/SleepLib/session.cpp` — `Session::StoreToDatabase()`, `Session::updateCountSummary()`

**Symptom:** `session_channels.p95` and `session_channels.median` contain 0 for OXI_Pulse
(channel_id 6144) and potentially other channels even though data was correctly imported.

**Root causes:**

1. **Primary — overwrite on re-save:** `Machine::Save()` called `StoreToDatabase()` on
   every session unconditionally. When `Profile::Save()` triggered `Machine::Save()` (e.g.
   user changes preferences), events were not loaded in memory. `StoreToDatabase()` deleted
   the existing `session_channels` rows and re-inserted them with p95=0.

2. **Missing fallback in `StoreToDatabase()`:** When events weren't loaded, the code
   unconditionally set p95=0 even when `m_valuesummary`/`m_timesummary` were already
   populated (loaded from the DB). No attempt was made to use these loaded summaries.

3. **EVL_Event single-event list:** For change-only compressed channels where the value
   never changed during the session, `ToTimeDelta()` creates a 1-event EventList. The loop
   in `updateCountSummary()` never runs for cnt==1, leaving `valsum` empty.
   `calculatePercentiles()` then returns `valid=false` → p95=0.

4. **EVL_Waveform multi-EventList time accumulation:** When a channel has multiple
   EventLists (e.g. separated by recording gaps), `updateCountSummary()` iterated the
   global cumulative `valsum` for the timesum calculation on each EventList. Counts from
   earlier EventLists were double-counted into subsequent EventLists' time weights,
   giving inflated (wrong) p95 values when gaps exist.

**Fixes:**

- `Machine::Save()`: skip `StoreToDatabase()` for sessions where `sessionRowId() > 0`
  and `!changed()`. New sessions (rowId==0) and sessions explicitly marked changed still
  always save.
- `StoreToDatabase()`: added `hasSummaryData` check — if events aren't loaded but
  `m_valuesummary` and `m_timesummary` are populated (DB-loaded), use them via
  `calculatePercentiles()` instead of writing 0.
- `updateCountSummary()` EVL_Event: after the loop, if `valsum` is still empty (cnt==1),
  add `lastraw` to valsum with a time weight of 1 so `calculatePercentiles()` can return
  the single constant value as the percentile.
- `updateCountSummary()` EVL_Waveform: use a per-EventList `localValsum` for the timesum
  calculation so each EventList contributes only its own sample counts to the time weights.

---

## 2026-04-25 - importNonCPAP() ran without a database transaction (#87)

**File:** `oscar/mainwindow.cpp` — `MainWindow::importNonCPAP()`

**Symptom:** Imports of Zeo, Dreem, Somnopose, and Viatom data ran outside any
database transaction. A failure mid-import would leave the database in a partially
written state with no way to roll back.

**Root cause:** `importCPAP()` wraps the entire import in `dbMgr.transaction()` /
`dbMgr.commit()` with rollback on failure, but `importNonCPAP()` had no equivalent
wrapping — it called `loader.Open()` and `ctx->Commit()` with no transaction guard.

**Fix:** Added `dbMgr.transaction()` before `loader.Open()` in `importNonCPAP()`,
with the same failure handling as `importCPAP()`: error dialog + early return on
transaction-start failure, rollback + critical dialog on commit failure. Also added
the `lastImported` timestamp update (inside the transaction) that `importCPAP()` already
performs, which was also missing.

---

## 2026-04-24 - nightly-build.bat corrupts itself when git stash runs mid-execution (#83)

**File:** `Building/Windows/nightly-build.bat`, `Building/Windows/nightly-notify.ps1`

**Symptom:** Running `nightly-build.bat` when the file had local modifications produced
garbled commands (e.g. `l buildall-qt6.bat`) and failed immediately.

**Root cause:** `git stash` inside the script restored the old version of the file on
disk. Since cmd.exe reads batch files by byte offset, the interpreter then read from
the wrong offset in the restored (differently-sized) file.

**Fix:** Moved `git stash`/`pop` to before the fetch step so the script is never
modified mid-execution. Added a self-modification guard (skipped when running a copy
from outside the repo). Added `--ignore-cr-at-eol` to guard's `git diff` to avoid
false positives from CRLF/LF differences. Added logging to `C:\OSCAR\nightly-build.log`
and a modal failure notification via `nightly-notify.ps1`.

---

## 2026-04-23 - layoutSettings folder not removed after import when source has no saved layouts

**File:** `oscar/main.cpp` — `importLegacyNamedLayouts()`

After importing from OSCAR 1.7.1, the `layoutSettings` folder persisted in OSCAR 2.0's app
data when the source had a `.descriptions.txt` file but no `.shg` layout files. The function
removes `.descriptions.txt` only inside the `if (allOk)` block that runs after committing
`.shg` entries to the DB. When no `.shg` files exist for a view, `entries.isEmpty()` causes
an early `continue`, skipping `descFile.remove()`. The file remains, the folder is non-empty,
and the `dir.rmdir()` cleanup at the end cannot remove it.

Fix: call `descFile.remove()` in the `entries.isEmpty()` path before `continue` so the
descriptions file is always cleaned up.

---

## 2026-04-23 - Bulk import creates empty layoutSettings folder in app data

**File:** `oscar/profileimporter.cpp` — `copyLayoutSettings()`

After a bulk import from OSCAR 1.7.1, an empty (or near-empty) `layoutSettings` folder
was left in the OSCAR 2.0 app data directory. The source folder existed but contained only
a `.txt` file with no saved layouts. `QDir().mkpath(destLayoutPath)` was called
unconditionally after confirming the source folder exists, before checking whether any
files actually needed to be copied. The destination folder was created even when no files
required copying.

Fix: moved `mkpath()` inside the copy loop, guarded by a `destCreated` flag so the
destination directory is created only when the first file actually needs to be copied there.

---

## 2026-04-23 - Crash deleting a profile whose directory is missing

**File:** `oscar/profileselector.cpp` — `on_buttonDestroyProfile_clicked()`

A cancelled (or otherwise failed) profile import can leave a row in the `profiles` table while
the profile directory is absent. `Profiles::Scan()` skips such profiles (marks them `missing` and
does not add them to the in-memory `Profiles::profiles` map). `updateProfileList()` still shows
them because it queries the DB directly. Clicking Delete on such a profile called
`Profiles::profiles[name]`, which — because `QHash::operator[]` inserts a default value on a
missing key — silently returned `nullptr`. The immediately following `profile->Get(...)` call
dereferenced that null pointer → crash (`QHash::find` via `Preferences::Get` at
`profileselector.cpp:487`).

Fix: use `Profiles::profiles.value(name, nullptr)` to avoid inserting a null entry. When the
returned pointer is null, resolve the profile path directly from the database via
`ProfileRepository::resolvePath()`. Guard the password-check block with `if (profile && ...)`.
`removeDirWithProgress()` already handles a non-existent directory safely (returns true), so the
rest of the deletion flow works unchanged.

---

## 2026-04-23 - Fix profile import failing with "cannot commit - no transaction is active"; cancellation leaves incomplete DB data

**Files:** `oscar/SleepLib/preferences.cpp`, `oscar/profileimporter.cpp`

`Preferences::Save()` and `Preferences::Open()` called `db.transaction()` / `db.commit()` /
`db.rollback()` directly on the raw `QSqlDatabase` object, bypassing
`DatabaseManager::m_inTransaction` tracking. When `ProfileImporter::importProfile()` called
`migrateAppSettings()` → `p_pref->Save()` while the outer metadata transaction was active, the
direct `db.commit()` committed the outer transaction. `DatabaseManager` still believed
`m_inTransaction = true`, so when `importProfile()` then tried its own commit, SQLite correctly
reported "cannot commit - no transaction is active". The code path for a failed commit did not
call `ProfileRepository::remove()`, so the already-committed metadata (profile record, machines,
user info) remained in the DB with no directory and no sessions. This manifested as two user-
visible bugs: (1) an error message on every import attempt, and (2) after cancellation of a bulk
import, the first profile appeared in the DB with incomplete data.

Fix 1 (`preferences.cpp`): use `ownTransaction = !dbMgr.inTransaction()` in both `Save()` and
`Open()`. When an outer transaction is already active the writes join it; when called standalone
the function starts and commits its own transaction as before.

Fix 2 (`profileimporter.cpp`): move the `profileId` lookup to BEFORE the metadata commit so the
ID is available on the failure path. Add a defensive `cleanupRepo.remove(profileId)` call in the
commit-failure path to remove any metadata that may have been committed via a bypassed path.

---

## 2026-04-22 - Fix restore failure for pre-v15 backups containing removed columns

**Files:** `oscar/database/backup/profile_restore.cpp`

`executeSqlFile()` reconstructed INSERT statements verbatim from backup SQL files and
passed them to SQLite unchanged. When a backup from schema v12–v14 contained a column
that was subsequently removed (e.g. `user_info.dst_enabled` dropped in v15,
`sessions.events_file`/`summary_file` dropped in v12), SQLite rejected the INSERT with
"table has no column named X", aborting the entire restore. The existing table-level
guard (`sqlite_master` check) handled missing *tables* but not missing *columns*.
Fix: query `PRAGMA table_info(<table>)` once per file to build a valid-column set; skip
any column in the backup INSERT that is absent from the set. This closes the latent bug
for all past and future column removals without needing per-migration restore patches.

---

## 2026-04-22 - Remove dead DST Zone field (schema v15)

**Files:** `oscar/newprofile.ui`, `oscar/newprofile.cpp`, `oscar/SleepLib/profiles.h`,
`oscar/database/user_info_repository.{h,cpp}`, `oscar/database/database_schema.{h,cpp}`,
`Notes/Database/DATABASE_SCHEMA_REFERENCE.md`

The "DST Zone" checkbox in the New Profile dialog was stored and persisted to the
`user_info.dst_enabled` database column, but was never read by any loader, timestamp
calculation, or display code. `EDFInfo::localNoDST` (the only DST-related mechanism)
derives its offset from the system timezone at startup, independently of this field.
Removed the checkbox, `STR_UI_DST` constant, `daylightSaving()`/`setDaylightSaving()`
accessors, `dstEnabled` struct member, all SQL references, and the database column.
Schema bumped from v14 to v15; migration drops the column via `ALTER TABLE DROP COLUMN`.

---

## 2026-04-21 - Eight issues from Claude code-review of schema v14 additions

**Files:** `oscar/database/app_preferences_repository.{h,cpp}`, `oscar/database/database_manager.cpp`, `oscar/database/database_schema.cpp`, `oscar/SleepLib/preferences.cpp`, `oscar/Graphs/gGraphView.cpp`, `oscar/main.cpp`

**Bug 1 — Stale sibling column after scalar ↔ blob type switch (`app_preferences`)**
Symptom: `save()` upserted `value`/`data_type` but left `blob_value` from any prior `saveBlob()` call intact (and vice-versa). Although `data_type` identifies the authoritative column on read, the stale column wastes row width and surprises direct SQL queries.
Fix: Added `blob_value = NULL` to `save()`'s UPDATE clause; added `value = NULL` to `saveBlob()`'s UPDATE clause.

**Bug 2 — `importLegacyNamedLayouts` aborted entire view on single unreadable file**
Symptom: If one `.shg` file couldn't be opened, `readOk = false` propagated to `allOk`, causing DB rollback for the entire view — all successfully-read layouts were discarded and left permanently in legacy form.
Fix: Skip unreadable files individually with a `qWarning`, removing `readOk`. Also skip version-0 files (corrupt or under 6 bytes) rather than importing garbage that silently fails to deserialize.

**Fix 3 — Dead migration code after `return true` in `upgradeSchema`**
~285 lines of v3–v11 migration code were unreachable after the `return true` at the end of active migration logic. Deleted.

**Fix 4 — Qt5 `#if QT_VERSION` guards in `Preferences::Save()` XML path**
Three conditional blocks using `QVariant::Type` / `QVariant::Invalid` / `ts.setCodec` were unnecessary in the Qt6-only build. Removed; kept Qt6 branch inline.

**Fix 5 — `gGraphView::SaveSettings` silently swallowed DB save failures**
No warning was emitted when `repo.saveCurrentLayout()` returned false; `openOk` was set but callers had no console signal. Added `qWarning` on failure.

**Fix 6 — `PRAGMA journal_mode = WAL` result not checked**
`exec()` succeeds even if SQLite stays in delete mode (e.g. on a network filesystem). The pragma returns the resulting mode as a row. Now reads the result and emits `qWarning` if it isn't "wal".

**Style 7 — `dataTypeFromVariant`/`variantFromString` were non-static instance methods**
Neither method accesses instance state. Declared `static` in the header.

**Style 8 — `hasData()` used `toInt()` for a `COUNT(*)` result**
Changed to `toLongLong()` to match the id type and other count sites.

---

## 2026-04-19 - Four bugs from data-migration code review

**Files:** `oscar/SleepLib/preferences.cpp`, `oscar/main.cpp`, `oscar/saveGraphLayoutSettings.cpp`

**Bug 1 — Crash during XML→DB migration leaves preferences permanently half-seeded**
Symptom: A power failure mid-import caused the `app_preferences` table to be partially populated. On the next launch `rows.isEmpty()` returned false so the code loaded the partial data and never looked at `Preferences.xml` again, silently losing the remaining keys.
Fix: Wrapped the `Open()` seeding loop in a `db.transaction()`/`db.commit()`. A crash now rolls back to an empty table so the next launch falls through to XML seeding again.

**Bug 2 — Erased app preferences resurrected from DB on next launch**
Symptom: `Preferences::Erase()` removed a key from the in-memory hash, but `Save()` only UPSERTed — it never deleted rows. Erased keys (e.g. `STR_AppName`, `STR_GEN_SkipLogin`) were reloaded from the DB on the next `Open()`.
Fix: Changed the DB path in `Save()` to delete-then-reinsert the whole `"general"` category inside a transaction, so erased keys are not carried forward.

**Bug 3 — No transactions around legacy layout import loops**
Symptom: `importLegacyNamedLayouts()` and `importLegacyProfileLayouts()` wrote to the DB one row per file with no transaction; a crash left partial DB state with some source files already deleted.
Fix: Restructured both functions to two phases — read all files into memory first, then write all to DB inside a single `db.transaction()`; delete source files only after `db.commit()`.

**Bug 4 — Layout description truncation appended "..." beyond the allowed length**
Symptom: In `SaveGraphLayoutSettings::itemChanged()`, a description exactly one character over `maxDescriptionLen` (80) had `"..."` appended, yielding 84 characters instead of being capped at 80.
Fix: Changed `desc.append("...")` to `desc = desc.left(maxDescriptionLen - 3) + "..."`.

---

## 2026-04-19 - Restore dialog blocked UI for several minutes during Validate

**Files:** `oscar/restoredialog.{h,cpp}`, `oscar/oscar.pro`

**Symptom:** Clicking Validate in the Restore Profile dialog caused the UI to freeze for several minutes (extraction + SHA-256 hash of all .sql files ran on the main thread).

**Root cause:** `ProfileRestore::validatePackage()` was called synchronously in `on_validateButton_clicked()`, blocking the Qt event loop until the ZIP extraction and checksum computation finished.

**Fix:** Moved `validatePackage()` to a thread-pool worker via `QtConcurrent::run`. The dialog immediately shows an indeterminate progress bar and disables all controls. `QFutureWatcher<bool>::finished` fires on the main thread when done, where the rest of the validation UI logic runs unchanged. Added `concurrent` to `QT +=` in oscar.pro.

---

## 2026-04-20 - Six issues from Gemini code-review of schema v14 migration

**Files:** `oscar/database/database_schema.cpp`, `oscar/database/graph_layouts_repository.cpp`, `oscar/main.cpp`, `oscar/Graphs/gGraphView.cpp`, `oscar/saveGraphLayoutSettings.{h,cpp}`

**Issue 1 — `migrateV13ToV14` had no transaction wrapper**
Symptom: If any of the four DDL/DML steps succeeded but a later step failed, the DB was left with v13 schema version but v14 tables already created — relying on idempotency to recover on retry.
Fix: Wrapped the migration body in `db.transaction()` / `db.commit()` / `db.rollback()`.

**Issue 2 & 3 — `peekVersion` lambda duplicated; importers lacked `static`**
Symptom: Identical lambda duplicated in `importLegacyNamedLayouts()` and `importLegacyProfileLayouts()`; both functions had external linkage.
Fix: Extracted to a `static int peekShgVersion(const QByteArray&)` file-scope helper; added `static` to both importer functions.

**Issue 4 — `loadNamedLayout` selected `is_current` but silently skipped it**
Symptom: SELECT included `is_current` at column index 3 but the mapping code jumped directly to `q.value(4)` for `description`, reading the wrong column if ordering ever changed.
Fix: Removed `is_current` from the SELECT; shifted `description`/`format_version`/`data` to indices 3/4/5.

**Issue 5 — `openOk` global not set in DB branches of `SaveSettings`/`LoadSettings`**
Symptom: Callers reading `openOk` after a DB-path call would see stale state from the previous file operation.
Fix: Set `openOk` to the DB operation result in both `SaveSettings` and `LoadSettings` DB branches.

**Issue 6 (style) — Misleading comment and vestigial stub**
Fix: Corrected `saveCurrentLayout` comment (removed "preserve description" which doesn't apply to current-layout upserts); removed no-op `createSaveFolder()` definition from `saveGraphLayoutSettings.cpp` and declaration from `.h`; added `extern` linkage explanation to `gVversion` declaration; added `qWarning` to DB-not-open paths in load methods.

---

## 2026-04-19 - Four bugs from Codex code-review of schema v14 migration

**Files:** `oscar/database/database_schema.cpp`, `oscar/database/app_preferences_repository.cpp`, `oscar/database/backup/profile_backup.cpp`, `oscar/database/backup/profile_restore.cpp`

**Bug 1 — Fresh v14 databases missing `blob_value` column in `profile_preferences`**
Symptom: `createProfilePreferencesTable()` did not include `blob_value BLOB`, but the v13→v14 migration adds it via `ALTER TABLE`. Any code writing `blob_value` to a fresh install would fail with "no such column".
Fix: Added `blob_value BLOB` to the `CREATE TABLE` DDL in `createProfilePreferencesTable()`.

**Bug 2 — QDateTime app preferences saved in Qt::TextDate format, read back with Qt::ISODate**
Symptom: `AppPreferencesRepository::save()` used `value.toString()` which for QDateTime produces Qt::TextDate (e.g. "Sat Apr 19 12:00:00 2026"). `variantFromString()` parsed with `Qt::ISODate`, which fails, returning an invalid QDateTime. Affected `UpdatesLastChecked` and any other datetime pref.
Fix: Added explicit ISO 8601 serialization for QDateTime/QDate/QTime types in `save()`.

**Bug 3 — `graph_layouts` not included in profile backup/restore**
Symptom: Per-profile current daily/overview layouts (rows with `profile_id = this profile`) were silently dropped on backup and not restored, losing the user's layout customizations.
Fix: Added `graph_layouts` export to `exportProfileMetadata()` in `profile_backup.cpp` and added it to the `restoreOrder` list in `profile_restore.cpp`.

**Bug 4 — `createGraphLayoutsTable()` returns true even if unique indexes fail**
Symptom: Both partial unique index creations used `qWarning()` + fall-through on failure. The schema version could advance to 14 without the indexes. Repository upserts using `ON CONFLICT` on those indexes would then insert duplicate rows instead of updating.
Fix: Changed both index creation failure paths to `qCritical()` + `return false`.

---

## 2026-04-19 - Schema v14: Preferences.xml and graph layouts migrated to DB

**Files:** `oscar/database/database_schema.{h,cpp}`, `oscar/database/database_manager.cpp`, `oscar/database/app_preferences_repository.{h,cpp}`, `oscar/database/graph_layouts_repository.{h,cpp}`, `oscar/SleepLib/preferences.cpp`, `oscar/Graphs/gGraphView.{h,cpp}`, `oscar/saveGraphLayoutSettings.{h,cpp}`, `oscar/main.cpp`, `oscar/oscar.pro`

**Change:** Schema bumped from v13 to v14. Two new tables replace filesystem files:
- `app_preferences` — replaces `Preferences.xml` (global app preferences singleton)
- `graph_layouts` — replaces `layoutSettings/*.shg` (named layouts) and per-profile `daily.shg`/`overview.shg` (current layouts)
Also: `blob_value BLOB` column added to `profile_preferences` for future use.

**Migration:** `DatabaseManager` now calls `DatabaseSchema::upgradeSchema()` (formerly a stub) when the DB version is below current. `migrateV13ToV14()` is additive-only (CREATE TABLE IF NOT EXISTS + ALTER TABLE ADD COLUMN).

**Legacy file import:** Preferences.xml is imported once on first launch (in `Preferences::Open()` fallthrough) then deleted. Named `.shg` files in `layoutSettings/` are imported by `importLegacyNamedLayouts()` in `main.cpp` then deleted. Per-profile `daily.shg`/`overview.shg` are imported lazily in `gGraphView::LoadSettings()` on first load then deleted.

**Initialization order fix:** DB initialization in `main.cpp` moved to before `p_pref->Open()` so the DB routing in `Preferences::Open()` sees an open database.

---

## 2026-04-19 - Debug log flushed to disk on every message (crash-safe logging)

**Files:** `oscar/logger.cpp` — `LogThread::appendClean()`, `LogThread::run()`

**Symptom:** On crash, recent debug messages were lost because they were buffered in `LogThread::buffer` (a QList) and in the `QTextStream` — neither was flushed before the process died.

**Root cause:** `appendClean()` only enqueued messages; `run()` dequeued them asynchronously. Any messages not yet dequeued at crash time were lost. Additionally, the `QTextStream` write had no `QFile::flush()` call to push data past the C library buffer.

**Fix:** Moved the file write into `appendClean()`, under the existing `strlock`, with `Qt::endl` (flushes stream) plus `m_logFile->flush()` (flushes C library buffer to kernel). The `run()` thread now only emits `outputLog()` for UI display. The OS writes kernel-buffered data to disk on process exit, so a normal crash loses nothing.

---

## 2026-04-17 - OpenProfile rollback on late failure now fully cleans partial state

**Files:** `oscar/mainwindow.cpp` — `OpenProfile()`

**Symptom:** A defensive failure path could still leave a partially opened profile in memory if `OpenProfile()` aborted after `p_profile` assignment and data load had already started. This was most visible in the active-page guard checks.

**Root cause:** Although `ProgressDialog` cleanup had been added, late returns in `OpenProfile()` did not consistently roll back loaded profile data and partially created pages.

**Fix:** Added a pre-open sanity guard to abort before assigning `p_profile` when page objects are unexpectedly still active, and introduced a single rollback helper (`abortOpenProfile`) for late failures. The rollback now:
- closes/deletes progress dialog,
- deletes any partially created Welcome/Daily/Overview pages,
- unloads machine data, removes lock, and nulls `p_profile`,
- and calls `ensureCleanDatabaseState()`.

---

## 2026-04-17 - Daily constructor: skip graphs for channels absent from loaded data

**Files:** `oscar/daily.cpp` — `Daily::Daily()`

**Symptom:** Daily page constructor always created graph objects for every possible channel (Prisma, BMC, PRS1-specific, Zeo, Position, Oximeter, etc.) regardless of whether the loaded profile contained any data for those channels. This wasted memory and had latent null-pointer risk if any channel's graph entry was ever missing from the creation loops but referenced in the hardcoded AddLayer calls.

**Root cause:** The `cpapcodes[]` and `oximetercodes[]` creation loops had no availability check. All ~25 hardcoded `graphlist[schema::channel[CODE].code()]->AddLayer(...)` calls after the loops used `operator[]` (which inserts null on miss) rather than `.value()` (which returns null without inserting), so a missing graph entry would crash.

**Fix:** Before the creation loops, build a `QSet<ChannelID>` from all machines' `availableChannels(0)`. Skip graph creation in both loops for channels not in the set (empty set = no data loaded = create all). Changed all hardcoded `graphlist[...]->AddLayer(...)` calls to use `graphlist.value(...)` with null guards so absent graphs are safely skipped.

---

## 2026-04-17 - Short/ignored sessions leaked in UnloadMachineData

**Files:** `oscar/SleepLib/profiles.cpp` — `Profile::UnloadMachineData()`

**Symptom:** Memory allocated for short sessions (under the "ignore sessions shorter than" threshold, default 5 minutes) was never freed when closing a profile. Each open/close cycle leaked one Session object per short session in the profile.

**Root cause:** `Machine::AddSession()` adds every session to `sessionlist` unconditionally (to prevent re-importing), but returns early without adding it to a `Day` when the session is below the ignore threshold. `UnloadMachineData()` called `sessionlist.clear()` which empties the QHash without deleting the Session pointers. Sessions in Days were freed correctly via `Day::~Day()`, but these day-less sessions had no other owner.

**Fix:** Before clearing `sessionlist`, collect all Session pointers that are in a Day (via `mach->day`), then explicitly delete any sessions in `sessionlist` not in that set.

---

## 2026-04-17 - Remove High Resolution Mode (Qt5-only feature)

**Files:** `oscar/highresolution.h`, `oscar/highresolution.cpp` (deleted), `oscar/main.cpp`, `oscar/oscar.pro`, `oscar/preferencesdialog.cpp`, `oscar/preferencesdialog.ui`

**Symptom:** Preferences > Appearance showed a disabled "Enable High Resolution Mode" checkbox with no function in Qt6.

**Root cause:** The feature was Qt5-only — in Qt6, high DPI scaling is always on. The checkbox was already disabled/forced-checked in Qt6 builds, but the entire module and its UI element remained.

**Fix:** Deleted `highresolution.h`/`.cpp`, removed the checkbox from `preferencesdialog.ui`, and removed all `#if QT_VERSION < 6` guarded references in `main.cpp` and `preferencesdialog.cpp`. The setting was stored in a separate file (`hiResolutionMode.txt`), not in `Preferences.xml`, so profile import is unaffected.

---

## 2026-04-17 - ProgressDialog left open on error returns in OpenProfile

**Files:** `oscar/mainwindow.cpp` — `OpenProfile()`

**Symptom:** Two defensive checks in `OpenProfile()` (active `daily` or `overview` object detected) called `return false` without closing or deleting the `ProgressDialog` that had already been shown via `progress->open()`. The dialog would remain visible on screen with no way to dismiss it.

**Root cause:** Both early-return paths at the `if (daily)` and `if (overview)` guards branched out before the normal `progress->close(); delete progress;` at the end of the function.

**Fix:** Added `progress->close(); delete progress;` before each `return false`.

---

## 2026-04-17 - Daily::leakchart member variable never initialised

**Files:** `oscar/daily.cpp` — `Daily::Daily()`, `oscar/daily.h`

**Symptom:** The class member `gLineChart *leakchart` (intended to allow preference-driven threshold resets) was never assigned in the constructor. A local variable of the same name shadowed it, leaving the member holding an indeterminate pointer for the life of the object.

**Root cause:** Refactoring introduced `gLineChart *leakchart = new gLineChart(...)` as a local variable in the constructor, shadowing the class member declared in the header. The class member was never assigned or initialised.

**Fix (option 2B):** Removed the type prefix from the constructor declaration, turning it into an assignment to `this->leakchart`. Also added `leakchart = nullptr` near the other member initialisations at the top of the constructor body for safety.

---

## 2026-04-17 - Redundant repaint() calls in Welcome::refreshPage()

**Files:** `oscar/welcome.cpp` — `refreshPage()`

**Symptom:** Five explicit `repaint()` calls forced immediate synchronous redraws of the Welcome page toolbar buttons after each call to `setEnabled()`. Qt already schedules a deferred paint event when widget state changes, making these calls redundant overhead on every profile open.

**Root cause:** Unnecessary calls added; Qt handles repainting automatically when widget state changes.

**Fix:** Removed all five `repaint()` calls.

---

## 2026-04-17 - CProgressBar heap-allocated on every Overview range change

**Files:** `oscar/overview.cpp` — `on_rangeCombo_activated()`

**Symptom:** `CProgressBar` was heap-allocated with `new` and explicitly deleted at the end of every range-change handler, adding unnecessary heap churn on a frequently called code path.

**Root cause:** No reason for heap allocation; `CProgressBar` is not a QWidget subclass and has no parent-ownership requirements.

**Fix:** Changed to stack allocation. Removed `new`/`delete`; replaced `->` member access with `.`.

---

## 2026-04-16 - Purge machine reappears after restart

**Files:** `oscar/mainwindow.cpp` — `purgeMachine()`

**Symptom:** After purging a device via Data/Advanced/Purge all device data, the machine reappeared in the list after restarting OSCAR (session data was gone, but the machine record persisted).

**Root cause:** `purgeMachine()` called `p_profile->DelMachine(mach)` which removes the machine from the in-memory list only. It never called `MachineRepository::remove()` to delete the machine record from the SQLite database.

**Fix:** Capture `mach->getDatabaseId()` before deleting the object, then call `MachineRepository::remove(dbId)` to delete the database record.

---

## 2026-04-16 - Feelings (ZombieMeter) imported with wrong values / displayed incorrectly

**Files:** `oscar/profileimporter.cpp` — `migrateJournalFromSource()`; `oscar/daily.cpp` — `setup_ZombieUIWidgets()`, `on_ZombieSlider_valueChanged()`, `on_Units10_100_clicked()`

**Symptom:** After a 1.7.1 → 2.0 import, Feelings values on the Daily Notes tab showed wrong numbers.

**Root cause:** OSCAR 1.x stored the Feelings field (`Journal_ZombieMeter`) in two mixed encodings: an old 0–10 scale (where 5 was a "not set" sentinel) and a newer 0–100 scale stored as value+20. The importer wrote these raw values into the 2.0 database without normalising them. The display code in `setup_ZombieUIWidgets` applied a runtime decoding (< 20 → ×10, ≥ 20 → −20) to handle both formats on the fly, but this was fragile and produced confusing results for the user.

**Fix (import):** In `migrateJournalFromSource()`, after loading each journal session, normalise `Journal_ZombieMeter` to a clean 0–100 range before storing: values ≥ 20 have 20 subtracted (strip the offset); value 5 is converted to 0 (old "not set" sentinel); all other values (0–4, 6–10) are multiplied by 10. A result of 0 removes the key entirely (not set).

**Fix (display):** Removed the runtime decoding from `setup_ZombieUIWidgets` — values are now stored as 0–100 directly, so the function uses `qBound(0, zombieValue, 100)` unchanged. Removed the `+ZombieModeOffset` offset from `on_ZombieSlider_valueChanged()` and `on_Units10_100_clicked()` so newly entered values are also stored as 0–100.

**Note:** Users with existing OSCAR 2.0 feelings data must reimport from 1.7.1 to correct stored values.

---

## 2026-04-15 - Overview BMI graph missing or unpopulated

**File:** `oscar/daily.cpp` — `Daily::set_JournalWeightValue()`

**Symptom:** The BMI graph on the Overview page either did not appear at all, or appeared but showed no data points.

**Root cause:** `set_JournalWeightValue()` saved `Journal_Weight` to the journal session but never saved `Journal_BMI`. BMI was only calculated and displayed in the UI label (`set_BmiUI`). Since `Journal_BMI` was never persisted, `day->settingExists(Journal_BMI)` always returned false in `gOverviewGraph::SetDay()`, so `m_goodcodes` stayed all-false, `m_empty` stayed true, and `gGraphView` skipped the graph entirely. Users with older data where BMI had been stored saw the graph appear but all new days had no data points.

**Fix:** In `set_JournalWeightValue()`, after saving weight, also calculate and save `Journal_BMI` (using `user_height_cm`) when weight > 0 and height is available. When weight is cleared, also erase `Journal_BMI` from journal settings.

Also fixed in `profileimporter.cpp::migrateJournalFromSource()`: during the 1.7.1 → 2.0 import, the importer now reads the source user's height and backfills `Journal_BMI` into each journal session that contains `Journal_Weight` before storing it to the database. This ensures historical weight data produces a populated BMI graph immediately after import.

---

## 2026-04-13 - Blank progress dialog during Resync Device Detected Events

**File:** `oscar/mainwindow.cpp` — `MainWindow::doReprocessEvents()`

**Symptom:** When enabling Custom CPAP User Event flagging and selecting "Resync Device Detected Events", a blank popup appeared and stayed on screen for the ~1 minute duration of the operation.

**Root cause:** `doReprocessEvents()` created and opened a `ProgressDialog` but never called `QApplication::processEvents()` inside the processing loop, so Qt's event loop had no opportunity to paint the dialog or update its progress bar. `doRecompressEvents()` (the equivalent function for recompression) correctly called both `progress.setProgressValue(++idx)` and `QApplication::processEvents()` per day.

**Fix:** Added `int idx = 0;` before the loop and `progress.setProgressValue(++idx); QApplication::processEvents();` at the end of each day iteration, matching the pattern in `doRecompressEvents()`.

---

## 2026-04-14 - Statistics end-date drift and purge-all notes recreation

**Files:** `oscar/SleepLib/profiles.cpp`, `oscar/daily.h`, `oscar/daily.cpp`, `oscar/mainwindow.cpp`

**Symptom 1 (Statistics):** On the Statistics page, the reporting period end date (and "Most Recent" period end) could be later than the CPAP database range end date. In affected cases, the extra day had no CPAP data.

**Root cause 1:** `Profile::FirstGoodDay(MT_*)` / `Profile::LastGoodDay(MT_*)` treated no-data typed ranges as valid by falling back through `FirstDay(mt)`/`LastDay(mt)` behavior. For types with no data (notably oximeter), this let overall profile bounds (which can be extended by Journal days) leak into statistics report-date calculations.

**Fix 1:** Added inverted-range guards in both methods:
- `FirstGoodDay(MT_*)` now returns invalid when `FirstDay(mt) > LastDay(mt)`.
- `LastGoodDay(MT_*)` now returns invalid when `LastDay(mt) < FirstDay(mt)`.

**Symptom 2 (Purge):** Daily page "Data -> Advanced -> Purge selected day -> Delete all include Notes" could appear to delete notes, but notes reappeared immediately.

**Root cause 2:** After purge deleted the journal session, Daily reload called `Unload(previous_date)`. The notes editor still contained pre-purge text, so unload re-saved/recreated the journal entry.

**Fix 2:** Added `Daily::clearJournalNotesEditor()` and call it from `MainWindow::purgeDay()` when purging `MT_JOURNAL`, before `LoadDate(date)`, so reload cannot re-create the deleted note.

## 2026-04-14 - Statistics report-date stale across profile switches

**Files:** `oscar/statistics.h`, `oscar/statistics.cpp`, `oscar/mainwindow.cpp`

**Symptom:** For users with multiple profiles, the statistics report end date could show a stale value when switching profiles, if both profiles' `lastGoodDay()` happened to match the cached value from the previous profile.

**Root cause:** `Statistics::updateReportDate()` uses two file-scope `QDate` statics (`lastdate`, `firstdate`) to skip redundant recalculations. These statics are process-global and not reset between profile switches, so the early-return could fire on the first `GenerateStatistics()` call for a newly-opened profile, leaving the new profile's `statReportDate` unrefreshed.

**Fix:** Added `Statistics::resetReportDate()` which invalidates both statics, and call it in `MainWindow::OpenProfile()` immediately after `p_profile = prof`, ensuring the first `updateReportDate()` call for each new profile always does a full refresh.

---

## 2026-04-09 - Code review fixes: mainwindow.cpp

**Files:** `oscar/mainwindow.cpp`

**Fix 1 — ProgressDialog leak in zip exporters:** `on_actionCreate_Card_zip_triggered()`, `on_actionCreate_Log_zip_triggered()`, and `on_actionCreate_OSCAR_Data_zip_triggered()` all allocated a `ProgressDialog` on the heap but never deleted it. Added `prog->close(); delete prog;` after `z.Close()` in each function.

**Fix 2 — Dead code in `finishCPAPImport()`:** Removed a large block of commented-out session-save code with confusing stale comments (`(?)savesession`). Session saving is now handled by `ctx->Commit()` inside `importCPAP()`.

**Fix 3 — Syntax noise in `SetupGUI`:** Removed a stray extra semicolon (`; ;`) and trailing `};` in the `m_clinicalMode` check block.

**Fix 4 — Removed Win32 fallback in `purgeMachine()`:** The `#ifdef Q_OS_WIN` block used `SetFileAttributes`/`RemoveDirectory` to attempt removal of the machine directory. Since the intent is to leave the directory intact if it is non-empty (i.e. has unexpected contents), the Win32 code added no value over the cross-platform `QDir::rmdir()`. Replaced with a single `qWarning()` on failure.

---

## 2026-04-09 - Bulk import progress bar stayed at 0; single import caused OS "hung" reports

**Files:** `oscar/main.cpp`, `oscar/profileimporter.cpp`

**Symptom 1:** During bulk startup import, the progress bar value never advanced until an entire profile was
complete, making it appear frozen (especially for single-profile users where it went 0→100 with no
intermediate movement).

**Root cause:** The `progressChanged` signal lambda in `migrateFromOSCAR()` updated only the label text;
it never called `progress.setValue()`. The dialog range was `0..profileList.size()*100`, so only the
coarse per-profile increments at `i*100` and `(i+1)*100` moved the bar.

**Fix:** Changed dialog range to `0..100` (per-profile). The lambda now calls `progress.setValue(current)`
so the bar advances through all import stages (0→10→20…→100) for each profile. The label still shows
"n of n profiles" for overall context. Bar resets to 0 at the start of each new profile.

**Symptom 2:** During single-profile import (File → Profiles → Import Profile from OSCAR) the UI could
appear hung to the OS, because `QApplication::processEvents()` was only called every 10 sessions and
there were no UI yields before the `calculateSummaries()`, `profile->Save()`, or `dbMgr.commit()` calls.

**Fix (first pass):** Reduced session update interval from 10→5. Added `reportProgress()` calls at key
phases.

**Further fix:** Added `QApplication::processEvents()` per file in `copyDirectoryRecursively` to keep
the UI alive while the Backup folder is being copied. Split the single large import transaction into
three smaller ones: (1) profile metadata only (committed before session loading), (2) one transaction
per machine for session data (so each commit is small), (3) calculateSummaries + profile->Save(). On
failure after partial commits `ProfileRepository::remove()` cascade-deletes the partial profile from
the database before filesystem cleanup.

---

## 2026-04-09 - Statistics page shows labels but no data columns (regression from 4bbbf9b8)

**Files:** `oscar/statistics.cpp`

**Symptom:** Statistics page shows row headings (Total Days, AHI, Leak, etc.) but all data columns are absent. Reported against imported 1.7.1 profiles but affects all profiles.

**Root cause:** Commit `4bbbf9b8` changed `if (row.calc == SC_HEADING)` to `if (row.calc == SC_HEADING && summaryInfo.size() > 0)` to guard against a crash on zero-session profiles. However, `summaryInfo.size()` returns `numDisabledsessions` (count of disabled sessions), which is 0 for any profile with all sessions enabled (the normal case). The heading block — which builds the `periods` list of column time-ranges — was therefore never entered, leaving `periods` empty and all data rows with no columns.

**Fix:** Restored `if (row.calc == SC_HEADING)` and added a proper date-validity guard: if `summaryInfo.first()` or `summaryInfo.last()` is invalid (true only for a zero-data profile), set `skipsection = true` and `continue`. This preserves the crash protection while restoring column display for normal profiles.

---

## 2026-04-09 - OAuth2 crash: delete-sender-in-slot in OAuth2Handler::onNewConnection

**Files:** `oscar/network/oauth2_handler.cpp`

**Symptom:** OSCAR crashed immediately after the user completed both Google OAuth web pages. Stack trace showed `doActivate<false>` / `QAbstractSocketPrivate::emitReadyRead`.

**Root cause:** `onNewConnection()` connected a lambda to `QTcpSocket::readyRead`. The lambda called `stopServer()`, which does `delete m_server`. Because `QTcpServer::nextPendingConnection()` returns a socket whose parent is the server, deleting the server also deleted the socket. This happened while Qt's signal machinery was still executing the `readyRead` emission on that socket — destroying the sender mid-emission crashes `doActivate`.

**Fix:** Moved `stopServer()` and `exchangeCodeForToken()` (and all validation) into a `QTimer::singleShot(0, ...)` callback so they execute after the `readyRead` slot returns and signal emission is complete.

---

## 2026-04-09 - OSCAR 1.x → 2.0 import: missing layoutSettings and preferences ✓ tested

**Files:** `oscar/profileimporter.cpp`, `oscar/profileimporter.h`

**Symptoms:**
1. After importing an OSCAR 1.x profile, the `layoutSettings` folder (saved graph layouts) was missing in OSCAR 2.0.
2. Session settings such as "do not import sessions before date" (`IgnoreOlderSessions`/`IgnoreOlderSessionsDate`) reverted to defaults after import.
3. App-level tab preferences (`OpenTabAtStart`, `OpenTabAfterImport`) were not carried over.

**Root causes:**

1. **layoutSettings not copied** — The `layoutSettings` folder lives in the OSCAR 1.x data root (two levels above the profile folder), not inside the profile folder. The importer only handled files within the profile folder. Fix: new `copyLayoutSettings()` method computes the source data root and copies files not already present in the destination.

2. **Profile preferences overwritten on save** — `profileimporter.cpp` correctly saved source preferences to the "session"/"cpap"/etc. DB categories via `prefRepo.saveAllPreferences()`. However, the subsequent `profile->Save()` call invoked `saveProfilePreferencesToDatabase()` on the *destination* profile (which held defaults), writing those defaults to the "profile" DB category. Since `loadExtendedDataFromDatabase()` treats the "profile" category as authoritative (it runs last and overwrites), source settings were lost on next open. Fix: copy `sourceProfile->p_preferences` into `profile->p_preferences` (skipping `DataFolder`, `UserName`, `VersionString`) before `profile->Save()`.

3. **App-level preferences not migrated** — All user-configurable settings stored in `AppWideSetting` / `p_pref` (Preferences.xml at the data root) — including `AutoOpenLastUsed`, `OpenTabAtStart`, `OpenTabAfterImport`, graph appearance settings, etc. — are not inside the profile and were not migrated. Fix: new `migrateAppSettings()` method opens the source `Preferences.xml` and bulk-copies all keys to the live `p_pref`, skipping OSCAR 2.0-specific tracking values (`VersionString`, `Profile`, `Skipped*Version`, `UpdatesLastChecked`).

---

## 2026-04-08 - Qt5→Qt6 locale regression in date/time display

**Files:** `oscar/overview.cpp`, `oscar/daily.cpp`, `oscar/Graphs/gGraphView.cpp`

**Symptom:** In Qt6, `QDateTime::toString(format)` uses the C locale, so month/day names (MMM, MMMM, dddd) always appear in English regardless of the user's system locale.

**Findings (audit 2026-04-08):**

1. **overview.cpp:445** — `dt.toString("dd MMM yyyy (dddd)")` — date label on Overview page.
2. **daily.cpp:2482** — `dt.toString("MMM dd HH:mm:ss.zzz")` — date display on Daily page.
3. **gGraphView.cpp:885** — `dt.toString("MMM dd yyyy")` — log panel entry.
4. **gGraphView.cpp:1755,1757** — `st/et.toString("d MMM...")` — date range label (same-year and different-year cases).
5. **gGraphView.cpp:1771,1773** — `st/et.toString("d MMM...")` — range string with time (same/different year).
6. **gGraphView.cpp:1785** — `st.toString(tr("d MMM yyyy [ %1 - %2 ]")...)` — single-day range string.

**Fix:** Replaced all `dt.toString(fmt)` calls with `QLocale().toString(dt, fmt)`. `QLocale()` respects the default locale set by `QLocale::setDefault()` in `translation.cpp`.

---

## 2026-04-08 - i18n fixes from codebase audit

**Files:** `oscar/SleepLib/profiles.cpp`, `oscar/mainwindow.cpp`, `oscar/profileselector.cpp`, `oscar/overview.cpp`, `oscar/exports/report_exporter.cpp`, `oscar/translation.cpp`

**Findings (audit 2026-04-08):**

1. **profiles.cpp:842** — `QMessageBox::warning` string not wrapped in `tr()` (inside commented-out block; fixed for if it is re-enabled).
2. **mainwindow.cpp:554** — `"Opening " + profileName` not translated; changed to `tr("Opening %1").arg(profileName)`.
3. **profileselector.cpp:770** — `"Something went wrong"` not wrapped in `tr()`.
4. **overview.cpp:152** — `"[Date Widget]"` placeholder not wrapped in `tr()`.
5. **report_exporter.cpp:222,228** — Date format hardcoded as `"MM/dd/yyyy"` (US-only); replaced with `QLocale().dateFormat(QLocale::ShortFormat)`.
6. **translation.cpp:158** — Multi-language window title intentionally not `tr()`-wrapped (dialog appears before any language is loaded); added comment documenting this.

---

## 2026-04-08 - DST timestamp fixes from codebase audit

**Files:** `oscar/SleepLib/loader_plugins/bmcDataParsing.cpp`, `oscar/SleepLib/loader_plugins/bmcG3xDataParsing.cpp`, `oscar/SleepLib/loader_plugins/resmed_loader.cpp`, `oscar/SleepLib/machine.cpp`

**Findings (audit 2026-04-08):**

1. **bmcDataParsing.cpp:24** (`DecodeDate`) — `QDateTime(date, QTime(12,0,0))` had no explicit timezone; added `Qt::LocalTime`.
2. **resmed_loader.cpp:1453** — Mask-off end time used `QDateTime::addDays(1)` (adds exactly 86 400 s); on spring-forward night this overshoots into the next OSCAR day. Fixed by using `QDate::addDays(1)` then reconstructing the QDateTime with `EDFInfo::localNoDST`.
3. **machine.cpp:373, 275** — `AddSession` and `pickDate` compared `QTime time` against `split_time`; during fall-back the same local time appears twice and cannot be disambiguated. Replaced with epoch comparison: `s->first() < QDateTime(d2.date(), split_time, Qt::LocalTime).toMSecsSinceEpoch()`. Removed now-unused `QTime time` local variable; surviving reference at line 385 replaced with `d2.time()`.
4. **bmcDataParsing.cpp:69, 126** — In-progress and historic session `EndTimestamp` used `StartTimestamp.addDays(1)` (adds 86 400 s). Fixed with `QDate::addDays(1)` then reconstruct preserving same time-of-day and timeSpec.
5. **bmcG3xDataParsing.cpp:1902** — Same `addDays(1).addSecs(-1)` pattern on QDateTime. Fixed using `QDate::addDays(1)` then construct noon on next date minus 1 s. Also added explicit `Qt::LocalTime` to StartTimestamp construction.

**Root cause (all):** `QDateTime::addDays(N)` adds exactly N×86 400 seconds; on DST transition nights the local noon-to-noon window is 82 800 s (spring-forward) or 90 000 s (fall-back), so the computed boundary falls in the wrong OSCAR day. `QDate::addDays(N)` performs calendar arithmetic and is DST-safe.

---

## 2026-04-08 - Crash/stale-pointer fixes from codebase audit

**Files:** `oscar/SleepLib/loader_plugins/bmcDataParsing.cpp`, `oscar/SleepLib/deviceconnection.cpp`, `oscar/statistics.cpp`

**Findings (audit 2026-04-08):**

1. **bmcDataParsing.cpp:590** — `session->Waveforms.first()` called when `Waveforms` could be empty on a mid-loop split. Added `&& !session->Waveforms.isEmpty()` guard.
2. **bmcDataParsing.cpp:603** — Same crash at loop exit; added same guard to the post-loop `if`.
3. **bmcDataParsing.cpp:567–580** — `foundSettings` stored a raw pointer into `AllMachineSettings` (via `&msettings` in range-for and `&AllMachineSettings.last()`), which is invalidated by container reallocation. Replaced with copy-by-value.
4. **deviceconnection.cpp:426,438** — `SetValueEvent::id()` and `GetValueEvent::id()` called `m_keys.first()` unconditionally; default constructor leaves `m_keys` empty. Added isEmpty() guard returning `QString()`.
5. **statistics.cpp:1441** — `summaryInfo.first()/last()` called inside `SC_HEADING` branch with no check for empty; crashes on a profile with zero recorded nights. Added `summaryInfo.size() > 0` guard.

**Fix:** Guards added at each call site; `bmcDataParsing` settings lookup converted from pointer to value.

---

## 2026-04-05 - Import: Summary-only sessions show AHI/H = 0.00 after import from OSCAR 1.7.1

**Files:** `oscar/SleepLib/session.cpp` (`LoadSummaryFromFile`)

**Symptom:** After importing OSCAR 1.7.1 data, summary-only ResMed sessions (those without a `.001` events file) displayed AHI = 0.00 and Hypopnea = 0.00. Sessions with full event data imported correctly.

**Root cause (two interacting issues):**
1. `StoreSummaryStatistics()` in `resmed_loader.cpp` stores fractional event counts for summary-only sessions: `setCount(CPAP_Hypopnea, R.hi * hours)` produces e.g. 0.997 (not an integer). `SessionChannelData::count` and `SessionSummaryData::hypopneaCount` are `int`, so 0.997 truncates to 0 on storage.
2. OSCAR 1.7.1 wrote `.000` files at version ≤ 14. `LoadSummaryFromFile()` only reads `m_availableChannels` for version ≥ 15 (version 14 had a serialization bug). With an empty `m_availableChannels`, `StoreToDatabase()` skips the session_channels block entirely — `m_cph` (event rates, stored correctly) is never written to the database.
3. `LoadFromDatabase()`'s summary-only restore block can recover counts from `m_cph × hours`, but only if session_channels was stored. With no session_channels for CPAP_Hypopnea, the condition `m_cph.contains(CPAP_Hypopnea)` is false, the block is skipped, and the count stays 0.

**Fix:** At the end of `LoadSummaryFromFile()`, if `m_availableChannels` is still empty after parsing, rebuild it from the keys in `m_cnt` and `m_cph`. This ensures `StoreToDatabase()` creates session_channels records (with correct `cph` = 0.10), enabling the existing restore block in `LoadFromDatabase()` to compute `qRound(cph × hours)` = 1 on reload.

**Note:** Sessions already imported with broken data must be re-imported.

---

## 2026-04-02 - AirSense 11: Wrong icon shown on Welcome page

**Files:** `oscar/SleepLib/loader_plugins/resmed_loader.cpp`, `oscar/SleepLib/machine.cpp`

**Symptom:** Welcome page showed the default CPAP icon instead of the AirSense 11 icon.

**Root cause (3 parts):**
1. `scanProductObject()` (JSON path, `Identification.json`): used `indexOf("11")/left(idx+2)` to derive `info.series`, producing `"AirSense11"` (no space). The icon hash is keyed on `"AirSense 11"` (with space), so lookup failed and the default icon was returned.
2. `parseIdentLine()` (`.tgt` path): had no checks for `STR_ResMed_AirSense11` or `STR_ResMed_AirCurve11`; these models fell through to the S9 `else` branch.
3. `Machine::SaveToDatabase()`: when an existing machine record was found, only `machineId` was updated — `series` and other info fields were never refreshed, so stale values from old loader bugs persisted across imports.

**Fix:**
- `scanProductObject()`: replaced the `indexOf` hack with explicit `contains()` checks (case-insensitive) for each series string, matching the same constants used in the icon hash.
- `parseIdentLine()`: added `contains()` checks for AirSense 11 and AirCurve 11 before the AirSense 10 checks; all checks made case-insensitive; also handle no-space form (`"AirSense11"`).
- `SaveToDatabase()`: now updates `series`, `model`, and `modelNumber` in the existing record if any have changed, so a re-import from SD card self-corrects stale database entries.

---

## 2026-03-30 - G3X: Periodic breathing duration wrong (uint16 vs uint32)

**Files:** `bmcG3xDataParsing.cpp`

**Symptom:** PB episode durations were ~28s and ~23s instead of the correct ~159s and ~154s as reported by PAP-Link.

**Root cause:** EVT type 0x09 (PB marker) encodes duration as a uint32 at offset 0x1C (low 16 bits) combined with offset 0x1E (high 16 bits).  The code was reading only the low 16 bits (`value2`) and dividing by 1000, giving 28034/1000≈28s and 23390/1000≈23s.  The correct uint32 LE values are 159106 ms and 154462 ms (≈2:39 and ≈2:34 matching PAP-Link exactly), confirmed via raw byte dump: bytes [0x82,0x6D,0x02,0x00] = 0x00026D82 = 159106 and [0x5E,0x5B,0x02,0x00] = 0x00025B5E = 154462.

**Fix:** In `kG3xEvtTypePBMarker` case, compute `durationMs = static_cast<quint32>(value2) | (static_cast<quint32>(ReadUInt16LEPtr(rec, 0x1E)) << 16)` before dividing by 1000.

---

## 2026-03-27 - G3X: Flow limitation bars misaligned and wrong width

**Files:** `bmcDataParsing.h`, `bmcG3xDataParsing.cpp`, `bmc_loader.cpp`

**Symptom:** FL events displayed as a near-invisible line when zoomed in (200 ms wide), with no visual correlation to individual breaths in the flow waveform.

**Root cause (two bugs):**
1. **Wrong width:** Bar was bookended at ±100 ms, giving a 200 ms display width.  The EVT value2 field (which for respiratory events carries duration in milliseconds) was read but not stored or used for FL events.  Confirmed via Python analysis of Kavolodin EVT data (5145 FL events): value2 range 0.36–3.98 s, mean 1.88 s — the device-reported inspiration duration.
2. **Wrong direction:** The bar was initially plotted forward from `ts` (correct), then changed to backward (`ts − dur` to `ts`) based on a misread of the flow waveform.  With backward plotting the bar covered expiration instead of inspiration.  Confirmed visually: `ts` is the trough at end-of-expiration / start-of-inspiration; the bar must run forward to cover the inspiratory peak where FL occurs.

**Fix:**
- Added `DurationMs` field to `BmcFlowLimitEvent`; EVT parser stores `value2` there.
- `bmc_loader.cpp` plots each FL event from `ts` to `ts + DurationMs` (forward), with a zero bookend 100 ms before `ts` to isolate from the previous event.
- Validated: FL bars now align with the inspiratory peak; severity 1/2/3 visually correlates with degree of inspiratory flattening in the flow waveform.

---

## 2026-03-25 - G3X: EVT scan misses all records when EventStartOffset is not 32-byte aligned

**Files:** `bmcG3xDataParsing.cpp`

**Symptom:** For at least one known device (Lijunjun G3 B20A, SC.75), all respiratory events (apneas, hypopneas, flow limits) are absent from the imported day because the EVT parse loop finds zero valid records.

**Root cause:** The IDX `EventStartOffset` is not guaranteed to fall on a 32-byte record boundary. When it falls mid-record (e.g., 16 bytes in), the parse loop starting exactly at `EventStartOffset` and stepping in 32-byte increments hits the second half of every record — none of which start with the required AE AA magic bytes. All records are silently skipped.

**Fix:** Round `EventStartOffset` down to the nearest 32-byte boundary before seeking. The existing AE AA magic check discards the partial record fragment at the start.

---

## ~~2026-03-25 - G3X: Replace 0x44-based PB with AASM computed PB from 0x0C breath markers~~

~~**Files:** `bmcG3xDataParsing.cpp`, `bmcg3x_loader.h`~~

~~**Symptom:** Periodic breathing was never shown in OSCAR for any G3X device. Firmware SC.72 (JCCPAP/Luna G3X) emits no EVT 0x44 records at all. On SC.74+/SC.75 the 0x44 records had not been validated and PB output was explicitly suppressed.~~

~~**Root cause:** PB detection depended entirely on firmware-emitted 0x44 event records, which are absent on SC.72. No universal PB signal existed.~~

~~**Fix:** Replaced 0x44-based detection with an AASM algorithm applied to device-classified CSA (central apnea) events from `rawRespEvents`. Each event carries a device-measured duration; startTime is derived as endTime − duration. The algorithm groups consecutive central apneas (≥3 s each) separated by ≤20 s of normal breathing into PB episodes (≥3 qualifying apneas per episode). Works on all firmware. `ExportPeriodicBreathing()` in `BmcG3xLoader` changed from `false` to `true`.~~

---

## 2026-03-25 - G3X: EVT 0x42 IPAP/EPAP fields reversed; bilevel devices showed wrong IPAP

**Files:** `bmcG3xDataParsing.cpp`

**Symptom:** For bilevel G3X devices (e.g. G3 B20A with 1 cmH2O pressure support), OSCAR displayed the same value for both `CPAP_IPAP` and `CPAP_EPAP`, equal to EPAP. IPAP was never shown.

**Root cause:** The EVT 0x42 record carries two pressure fields: `value2` (offset 0x1C) = EPAP, `unk1e` (offset 0x1E) = IPAP. The parser was treating `value2` as both IPAP and EPAP (CPAP assumption). Confirmed by comparing the Lijunjun G3 B20A (1 cmH2O PS): every 0x42 record has `unk1e` = `value2` + 100 (= +1.00 cmH2O).

**Fix:** Updated both the main EVT parse loop and the fallback scan in `ReadDateSession()` to read EPAP from `value2` and IPAP from `unk1e`. IPAP falls back to EPAP if `unk1e` is outside the plausible pressure range (handles pure CPAP devices where `unk1e` might be zero or absent).

---

## 2026-03-26 - G3X: Periodic breathing (EVT 0x44) suppressed; unknown-firmware warning added

**Files:** `bmc_loader.h`, `bmc_loader.cpp`, `bmcg3x_loader.h`, `bmcg3x_loader.cpp`

~~**Periodic breathing:** EVT type 0x44 ("PB") was being emitted to the CPAP_PB channel for all G3X sessions. The flag has not been validated against PAP-Link for any G3X firmware, and on SC.74+ firmware it produces clearly nonsensical output. Added `ExportPeriodicBreathing()` virtual method to `BmcLoader` (base returns `true` for legacy BMC). `BmcG3xLoader` overrides to `false`, which suppresses creation of the CPAP_PB event list entirely. The raw 0x44 records are still collected in the parser for future analysis.~~

**Unknown-firmware warning:** BMC G3X firmware version is read from the companion `.log` file (first 6 KB scanned for a null-terminated ASCII string starting with `"G3-2."`; offset varies by device — ~0x0420 in small G3 A20 logs, ~0x1420 in larger G3 B20A ring-buffer logs). Falls back to IDX offset `0x0345` (internal SC build string, e.g. `"G3-2.SC.72.01"`) if the `.log` is unavailable. The version is stored in `MachineInfo.properties["firmware"]` (added in `PeekInfo()`). In `Open()`, if the firmware string is non-empty and does not start with a known user-facing prefix (`"G3-2.11."` or `"G3-2.12."`, or contain `"SC.72"` / `"SC.74"` as IDX-fallback identifiers), a `QMessageBox::information` dialog is shown asking the user to send their SD card .zip to the OSCAR team. Import then continues normally.

---

## 2026-03-26 - G3X: Leak graph wrong/empty on firmware SC.74+ (Kavolodin / Patient 2); model string and firmware version also fixed

**Files:** `bmcG3xDataParsing.cpp`, `bmcDataParsing.h`

**Symptom:** On BMC G3 A20 machines with firmware SC.74+ (part-code prefix `880`, e.g. Kavolodin and Patient 2), the OSCAR leak graph showed a near-zero sparse line with only a handful of data points — clearly wrong. On the same machines, the machine model string displayed the internal part/config code (`"880A40383"`) instead of the product name (`"G3 A20"`). Firmware version was not recorded at all.

**Root cause (three bugs):**
1. **Leak field**: `kG3xOffsetLeak = 0x52A` is populated only in firmware SC.72 (prefix `110`). In firmware SC.74+ (prefix `880`) this field is always zero (0.33% non-zero, clearly noise). The correct leak field for SC.74+ is `0x568` (total mask leak; continuously populated at ~15–17 L/min baseline, scale 0.16 L/min per raw unit).
2. **Model string**: IDX offset `0x048` holds the internal part/config code (`"110A40113"` or `"880A40383"`), not the product name. The product name (`"G3 A20"`) is at IDX offset `0x100`.
3. **Firmware version**: Not read at all. The user-facing version string (e.g. `"G3-2.11.02.33"` or `"G3-2.12.54.13"`) is in the companion `.log` file; the internal SC build string (e.g. `"G3-2.SC.72.01"`) is at IDX offset `0x0345` as a fallback.

**Fix:**
- Added `FirmwareVersion` field to `BmcMachineInfo` in `bmcDataParsing.h`.
- Updated `ParseMachineInfo()` to read model from IDX `0x100` (with fallback to `0x048` if absent) and firmware version from the `.log` file (scan first 6 KB for `"G3-2."` prefix; offset varies by device). Falls back to IDX `0x0345` if `.log` is unavailable.
- Added `kG3xOffsetAlternateLeak = 0x568` constant.
- Added Phase 3.5 adaptive leak-field probe in `ReadDateSession()`: samples first 200 waveform packets; if fewer than 10% have non-zero `0x52A`, selects `0x568` for the entire day. This is robust to future firmware versions without needing hard-coded part-code lookup.
- Updated waveform loop to use `leakFieldOffset` (determined by Phase 3.5) instead of always using `kG3xOffsetLeak`.
- Scale factor `0.16 L/min per raw unit` applies to both fields.

---

## 2026-03-25 - G3X: Respiratory event duration corrected to value2 (milliseconds)

**Files:** `bmcG3xDataParsing.cpp`
**Root cause:** All respiratory event types (0x01–0x09, 0x0A) were using `value1` as duration in seconds. `value1` is actually a wrapping counter (0–999) with no duration information; `value2` encodes duration in milliseconds. Confirmed 2026-03-25 by extracting value2/1000 for a full OSCAR day and comparing against OSCAR waveform graphs: OSA durations of 27.7 s, 15.6 s; hypopnea 10.9 s; UA 11.5 s; RERA 11.3 s — all clinically plausible. `0x0B` value2/1000 = 0.4–1.1 s (sub-second, not event duration).
**Fix:** `G3xRawRespEvent.Value1` renamed to `Value2Millis`; raw event collection changed to store `value2`; duration = `round(value2 / 1000.0)` seconds, clamped to [10, 180]. RERA fixed-duration override removed.

---

## 2026-03-25 - G3X: Unclassified hypopnea (0x01) added to CPAP_Hypopnea channel

**Files:** `bmcG3xDataParsing.cpp`
**Feature:** EVT message type `0x01` confirmed as unclassified hypopnea (2026-03-25, Patient 2 B33BF12345). Added `kG3xEvtTypeUH = 0x01` constant; added to EVT loop and Phase 2 mapping → `BmcRespiratoryEventType::HYP`. Duration uses value2/1000 s clamped to 10–180 s. 58 records observed across Patient 2 nights; absent from JCCPAP.

---

## ~~2026-03-26 - G3X: PB detection expanded to include CH (central hypopnea) events~~

~~**Files:** `bmcG3xDataParsing.cpp`~~
~~**Symptom:** JCCPAP-2 (SC.72 firmware) periodic breathing episode missed. SC.72 emits one CSA plus generic/central hypopneas during a PB event; CSA-only clustering cannot form a ≥3-apnea cluster from one CSA.~~
~~**Root cause:** Phase 2b PB clustering filtered only on `kG3xEvtTypeCSA` (0x04). On CPAP devices CH (0x08, central hypopnea) also indicates absent/reduced central drive and is part of the same periodic-breathing cluster.~~
~~**Fix:** Expanded Phase 2b filter to include `kG3xEvtTypeCH` (0x08) alongside CSA. CH events continue to be reported as hypopneas in OSCAR (unchanged); only the PB episode detection input changes.~~

---

## 2026-03-24 - G3X: RERA (Respiratory Effort Related Arousal) added to CPAP_RERA channel

**Files:** `bmcDataParsing.h`, `bmcG3xDataParsing.cpp`, `bmc_loader.cpp`
**Feature:** EVT message type `0x0A` confirmed as RERA by PAP-Link correlation on five independent events across four JCCPAP nights (2026-02-12, 2026-02-21, 2026-02-22 ×2, 2026-02-24). All five PAP-Link RERA timestamps matched a `0x0A` record within ±1 minute; two RERAs on 2026-02-22 corresponded exactly to the two `0x0A` records on that night.
**Implementation:** `RERA` added to `BmcRespiratoryEventType` enum. `kG3xEvtTypeRERA = 0x0A` constant added. Phase 2 maps `0x0A` → `BmcRespiratoryEventType::RERA`. Written to `CPAP_RERA` (EVL_Event) in `bmc_loader`. Duration initially set to a fixed 10 s; updated 2026-03-25 to use value2/1000 s (observed ~11.3 s, consistent with PAP-Link's 10-second display).

---

## 2026-03-23 - G3X: Flow Limitation (Mild/Moderate/Severe) added to CPAP_FLG channel

**Files:** `bmcDataParsing.h`, `bmcG3xDataParsing.cpp`, `bmc_loader.cpp`
**Feature:** EVT message types 0x0E (Mild), 0x0F (Moderate), 0x10 (Severe) confirmed as flow limitation events by PAP-Link alignment on two independent sessions (G3X-2 2026-02-20: 376/22/6 vs PAP-Link many/21/5; JCCPAP 2025-12-20: 181/11/5). These types are absent from devices with no FL.
**Implementation:** `BmcFlowLimitEvent` struct (Timestamp + Grade 1/2/3) collected in EVT loop, assigned to sessions, written to `CPAP_FLG` (EVL_Event, gain=1.0) with ±100 ms zero bookends to create isolated bars. `setPhysMin/Max(0.0/3.0)` anchors the y-axis so mild (grade 1) bars are visible. Statistics (min=0, median=0, 95th=0, max=3) are correct — FL is sparse (~2% of session time).

---

## 2026-03-23 - G3X: CPAP_Pressure artificially quantised to 0.5 cmH2O steps

**Files:** `bmcG3xDataParsing.cpp`, `bmc_loader.cpp`, `bmc_loader.h`, `bmcg3x_loader.h`
**Symptom:** The G3X Pressure graph had only 0.5 cmH2O resolution despite the machine recording pressure at 0.01 cmH2O precision.
**Root cause:** `Raw.IPAP`/`Raw.EPAP` were written using `PressureHundredthsToRawHalfCm()`, which rounds to the nearest half-cmH2O to match the legacy BMC packet format. The `bmc_loader` then applied a fixed gain of 0.5. This was appropriate for the legacy machine (which genuinely only records half-cmH2O steps) but threw away the G3X's finer precision.
**Fix:** Added virtual `PressureChannelGain()` to `BmcLoader` (default 0.5 for legacy). G3X overrides to 0.01. G3X now stores raw hundredths of cmH2O directly in `Raw.IPAP`/`Raw.EPAP`, bypassing `PressureHundredthsToRawHalfCm()`. `bmc_loader` uses `PressureChannelGain()` for all three pressure event lists.

---

## 2026-03-22 - BMC Legacy: IPAP/EPAP fields mis-labelled in packet struct

**Files:** `bmcDataParsing.h`, `bmcDataParsing.cpp`
**Symptom:** `BmcWaveformPacketStruct` had `IPAP` at offset 0x04 and `EPAP` at 0x06, which was backwards. A runtime `std::swap` was papering over the error.
**Root cause:** The documentation was incorrect — 0x04 is always the smaller value (EPAP) and 0x06 is always the larger (IPAP), confirmed across all packets on all three test machines.
**Fix:** Swapped the field names in the struct declaration in `bmcDataParsing.h` (EPAP at 0x04, IPAP at 0x06). Removed the `std::swap` calls and their comment from `bmcDataParsing.cpp`.

---

## 2026-03-20 - BMC Legacy: MaskPressure waveform channel showed garbage data

**Files:** `bmc_loader.h`, `bmc_loader.cpp`
**Symptom:** CPAP_MaskPressure waveform channel showed unrecognizable data. Separate BMC_PressureWave chart was also displayed.
**Root cause:** `Raw.MaskPressure` (kBmcExtendedWaveformSamples = 50 elements) is never initialized in the legacy BMC packet constructor — it contains garbage. The actual mask pressure waveform is in `Raw.PressureWave` (25 samples at packet offset 0x08, ÷10 = cmH2O). The separate BMC_PressureWave chart is redundant; mask pressure belongs in the standard CPAP_MaskPressure channel.
**Fix:** Changed `wMaskPressure->AddWaveform` in `bmc_loader.cpp` to use `bmcWaveform.Raw.PressureWave`. Changed `ExportPressureWaveform()` in `bmc_loader.h` base class to return `false` (no separate chart).

---

## 2026-03-20 - BMC Legacy: PressureWaveform gain wrong by factor of 10

**Files:** `bmc_loader.h`
**Symptom:** The pressure waveform displayed values 10× too high (e.g., 85 cmH2O instead of 8.5 cmH2O).
**Root cause:** `PressureWaveformGain()` returned `1.0`. Raw waveform values (int16) store pressure in 0.1 cmH2O units; gain must be `0.1` to display cmH2O. Confirmed by cross-referencing raw PressureWave values against known EPAP/IPAP settings across three SD card images (BMC Luna, BMC Luna G3, BMC G3).
**Fix:** Changed `PressureWaveformGain()` return value in `bmc_loader.h` from `1.0` to `0.1`.

---

## 2026-03-20 - BMC Legacy: Pulse rate / SpO2 from optional oximeter accessory

**Files:** `bmcDataParsing.cpp`
**Note:** SpO2 (0xCC) and pulse rate (0xCE) are zero on all currently tested SD images because those machines did not have the oximeter accessory installed. The fields are correctly mapped; data will appear when an oximeter-equipped machine's card is loaded. Both channels are expected to be present or absent together. Offset 0xBE was briefly tried as an alternate pulse source but is mechanical, not physiological.

---

## 2026-03-20 - BMC Legacy: Ti/Te computation produced values ~10× too small

**Files:** `bmc_loader.cpp`
**Symptom:** CPAP_Ti showed 95% of values below 0.21 seconds — physiologically implausible for normal breathing (~0.8–1.2 s expected inspiratory time at 12–16 BPM).
**Root cause:** `IERatioMapped` is stored as a percentage (0–100) by the `BmcWaveformPacket` constructor, but the Ti/Te block divided by 1000 (treating it as permille). For example, `IERatioMapped = 23` at RR = 12 produced Ti = (60/12) × (23/1000) = 0.115 s instead of the correct 1.15 s.
**Fix:** Changed divisors in `bmc_loader.cpp` lines 519–520 from `1000.0` to `100.0`, and `(1000 - IERatioMapped)` to `(100 - IERatioMapped)`.

---

## 2026-03-20 - BMC G3X: CPAP_Ti / CPAP_Te / I:E channels based on unconfirmed offsets

**Files:** `bmcG3xDataParsing.cpp`, `bmc_loader.cpp`, `bmc_loader.h`, `bmcg3x_loader.h`
**Symptom:** G3X exported CPAP_Ti, CPAP_Te, CPAP_IE, BMC_IE_Ratio channels derived from waveform packet offsets 0x074 and 0x07E, which were assumed to be inspiration/expiration time in centiseconds.
**Root cause:** Analysis showed the sum of 0x074 + 0x07E is near-constant (~565 cs) regardless of respiratory rate, and neither field correlates with RR, tidal volume, minute ventilation, or pressure. They are not patient Ti/Te. The original label was incorrect.
**Fix:** Added `ExportTimingChannels()` virtual method to `BmcLoader` (default true). Overridden to false in `BmcG3xLoader`. Guarded creation and population of `wInspTime`, `wExpTime`, `wIEValue`, `wIERatio` event lists in `bmc_loader.cpp`. Suppressed IERatioMapped computation from 0x074/0x07E in `bmcG3xDataParsing.cpp`. Also consolidated duplicate Ti/Te write block into one guarded block.

---

## 2026-03-18 - Daily calendar navigation bar doesn't highlight on window focus

**Files:** `oscar/daily.ui`
**Symptom:** In OSCAR 1.7.1 (Qt 5), the calendar's month/year navigation bar changed from black-on-gray to white-on-blue when OSCAR had window focus. In 2.0 (Qt 6), it stays black-on-gray regardless of focus.
**Root cause:** Qt 5 applied the system highlight color to the navigation bar automatically. Qt 6 no longer does this, and the explicit stylesheet in `daily.ui` overrides any default behavior. Qt stylesheets don't support a `:focus` pseudo-state on parent widgets, so restoring this would require handling `QEvent::WindowActivate`/`WindowDeactivate` in code to swap the stylesheet.
**Status:** Noted; no fix applied.

---

## 2026-03-18 - Preferences dialog more vertically spread out than Qt5/Windows 10

**Files:** Preferences `.ui` file
**Symptom:** Preferences dialog is noticeably taller on Qt 6 / Windows 11 compared to Qt 5 / Windows 10.
**Root cause:** Not a bug. Qt 6 uses larger default layout margins, spacing, and widget padding. Windows 11's Segoe UI font renders with slightly different metrics, and native controls are taller for touch-friendly sizing. The combined effect makes the same `.ui` layout taller.
**Status:** Noted; no fix applied. Could be tightened via layout margins/spacing or stylesheet, but that risks affecting other platforms.

---

## 2026-03-18 - Crash on application exit

**Files:** `oscar/main.cpp`, `oscar/mainwindow.cpp`
**Symptom:** OSCAR crashes during shutdown in `QGuiApplication::~QGuiApplication` every time the application exits.
**Root cause:** Two `QApplication` instances existed simultaneously. A `QApplication app` was created at the top of `main()` (inside a Qt 6.5+ guard) to force light-mode color scheme, and then a second `QApplication mainapp` was created later for the actual event loop. Qt requires exactly one QApplication per process. When `mainapp` was destroyed on exit, it cleaned up global Qt state; then `app`'s destructor tried to clean the same state again, crashing in `QGuiApplication::~QGuiApplication`.
**Fix:** Removed the first `QApplication app` and moved the `setColorScheme(Qt::ColorScheme::Light)` call to `mainapp` immediately after its construction. Also restructured shutdown: (1) moved `Profiles::Done()` and `DestroyGraphGlobals()` from `closeEvent` to `main.cpp` after explicit `delete mainwin` so globals outlive all widgets; (2) un-parent loaders from MainWindow in `closeEvent` to avoid dual-ownership double-free; (3) removed `QCoreApplication::quit()` from `MainWindow::~MainWindow()`.

---

## 2026-03-18 - Crash when importing/exporting journal with no profile open

**Files:** `oscar/mainwindow.cpp`
**Symptom:** OSCAR crashes when user selects Journals/Import Journal (or Export) with no profile/database open.
**Root cause:** `profilePath()` (line 2528) dereferences `p_profile` without a null check. When no profile is loaded, `p_profile` is null, causing a crash in `QHash::contains`.
**Fix:** Added null guard for `p_profile` in `profilePath()`. Added early-return with warning message in both `on_actionImport_Journal_triggered()` and `on_actionExport_Journal_triggered()` when `p_profile` is null.

---

## 2026-03-18 - BMC G3X: mask-on hours now separate from hours-used

**Files:** `oscar/SleepLib/loader_plugins/bmcg3x_loader.h`, `oscar/SleepLib/loader_plugins/bmc_loader.h`, `oscar/SleepLib/loader_plugins/bmc_loader.cpp`, `oscar/SleepLib/session.cpp`

**Symptom:** `session_summaries.hours_used` and `session_summaries.mask_on_hours` were identical; mask-on hours did not reflect the fact that the patient removed the mask before the machine was turned off.

**Root cause (two separate bugs):**
1. `Session::StoreSummaryToDatabase()` computed `hoursUsed = hours()`, but `hours()` returns MaskOn-slice time when slices are populated, making `hoursUsed == maskOnHours`.
2. The mask-off detector in `BmcG3xLoader::findStableEndMs` used a trailing high-leak scan; after mask removal the BMC G3X ramps pressure to minimum so leak returns to zero — the last packet has `Raw.Leak = 0` and the detector never triggered.

**Fix:**
- `session.cpp`: Changed `hoursUsed` to use `(s_last - s_first) / 3600000.0` (raw session span) instead of `hours()`.
- `bmcg3x_loader.h`: Replaced leak-based mask-off detection with flow-based detection. Scans backward through `Raw.Flow[50]` samples to find the last packet with any sample exceeding the noise floor (±25 raw). If the trailing no-flow period is ≥ 300 seconds, that packet's timestamp is the mask-off point. Validated on reference night: mask-off detected at 08:37:43, giving maskOnHrs = 8.16 vs totalHrs = 8.60 (≈ 27-minute difference).

---

## 2026-03-17 - Dark mode illegibility fixed in three windows

**Files:** `oscar/profileselector.cpp`, `oscar/daily.ui`, `oscar/oximeterimport.cpp`

**Symptom:** In system dark mode on Qt 6.2/6.4, three windows were illegible: the profile selector had a dark background, the daily page calendar widget had a dark background, and the oximeter import wizard showed white-on-white text.

**Root cause:** Qt 6.5+ provides `QApplication::styleHints()->setColorScheme()` to force light mode per-widget, but this API is unavailable on Qt 6.2/6.4. Without explicit palette overrides, these widgets inherited the system dark palette.

**Fix:**
- `profileselector.cpp`: Apply an explicit light `QPalette` (white base/window, black text) to `this` in the constructor.
- `daily.ui`: Extend the `QCalendarWidget` stylesheet with rules targeting `QAbstractItemView` (white background, black text) and `qt_calendar_navigationbar` (light grey background, black text).
- `oximeterimport.cpp`: Apply `WindowText`, `Text`, and `ButtonText` = black to `this->palette()` in the constructor so text is legible over the existing light gradient background.

---

## 2026-03-17 - Qt dialog/button translations added via `oscar_qt_*.ts` supplemental catalogs

**Files:** `oscar/translation.cpp`, `Translations/qt/oscar_qt_*.ts`, `Tools/generate_qt_dialog_translations.py`

**Symptom:** Standard Qt dialog strings such as `Open`, `Save`, `Cancel`, `Close`, and `QFileDialog` labels remained untranslated even when OSCAR itself was running in a translated language.

**Root cause:** OSCAR already had runtime support for loading supplemental `oscar_qt_*.qm` files, but the corresponding `.ts` source files did not exist. The runtime loader also truncated the language code to two letters, which prevented region-specific catalogs such as `zh_CN`, `pt_BR`, `es_MX`, and `en_UK` from being loaded by name.

**Fix:** Added trimmed Qt supplemental translation catalogs under `Translations/qt/` for every current OSCAR language, generated primarily from the local Qt 6.10.2 translation sources and supplemented with OSCAR-local strings/manual fallbacks where Qt did not ship a matching source catalog. Updated `initTranslations()` to try the full OSCAR language code first (for example `oscar_qt_pt_BR.qm`) and then fall back to the base language code if needed.

**Note:** Languages where Qt does not provide a matching source catalog (for example Afrikaans, Filipino, Greek, Norwegian Bokmal, Romanian, Thai) use best-effort supplemental translations and should be reviewed by native speakers when possible.

---

## 2026-03-17 — QMessageBox custom buttons not translated (Yes/Cancel in CPAP Data Located dialog)

**Files:** `oscar/mainwindow.cpp`, `Translations/*.ts` (27 language files)

**Symptom:** The "Yes" and "Cancel" buttons in the "CPAP Data Located" QMessageBox were not translated when OSCAR was set to a non-English language on an English OS.

**Root cause:** `tr("Yes")` and `tr("Cancel")` called in `mainwindow.cpp` look up translations in the `MainWindow` context only. These strings existed in other contexts in the `.ts` files (e.g. `QObject`, `RestoreDialog`) but were absent from the `MainWindow` context. Qt does not fall back across contexts.

**Fix:** Added "Yes" and "Cancel" to the `MainWindow` context in all 27 `.ts` files that had existing translations for those strings. Three files were not updated due to no existing translation: Czech, English (UK), Thai.

**Note:** QFileDialog button labels ("Open"/"Save"/"Cancel") remain untranslated — those are Qt-internal strings requiring `oscar_qt_xx.qm` files, which do not yet exist.

---

## 2026-03-17 — "Last Imported" column in profile selector not updating after SD card import

**Files:** `oscar/mainwindow.cpp`, `oscar/SleepLib/importcontext.cpp`

**Symptom:** The "Last Imported" column in the profile selector showed a stale date and was never updated after importing new data from an SD card.

**Root Cause:** `MachineInfo::lastimported` is set to `QDateTime::currentDateTime()` only when a `MachineInfo` is first constructed (new machine). For existing machines it is loaded from the database and never updated on subsequent imports. `Machine::SaveToDatabase()` returns early for already-registered machines without touching `lastImported`. Additionally, `ResmedLoader` calls `mach->AddSession()` directly (not via `new_sessions` or `ImportContext`), so there was no hook in the loader itself to catch the timestamp.

**Fix:** In `MainWindow::importCPAP()`, after `Open()` returns `c > 0` (sessions were imported) and inside the open DB transaction, iterate all machines in the profile matching the loader's name, set `m->info.lastimported = QDateTime::currentDateTime()`, and persist via `MachineRepository::update()`. This is the one place in the import flow guaranteed to run for all loaders regardless of how they add sessions. Also added the same fix in `ImportContext::Commit()` for the context-based path used by PRS1.

---

## ~~2026-03-15 — QFileDialog: DontUseNativeDialog required for button translation (design note)~~

~~**Files:** All call sites using `QFileDialog` throughout OSCAR.~~

~~**Background:** `QFileDialog::DontUseNativeDialog` was added to every `QFileDialog` call so that button labels (Open, Save, Cancel, etc.) are translated to the user's selected OSCAR language.~~

~~**Investigation:** We considered whether there was an alternative that would allow native OS dialogs to be used while still translating the buttons. There is not. Native dialogs are rendered entirely by the OS platform layer (e.g. COMDLG32 on Windows) and always use the OS locale. Qt has no mechanism to inject translated text into native dialogs on any supported platform. `QFileDialog::setLabelText()` is documented to have no effect on native dialogs on most platforms.~~

~~**Conclusion:** `DontUseNativeDialog` is the only correct cross-platform solution when the app language may differ from the OS language. The trade-off is that Qt-rendered dialogs have a slightly different appearance and may be marginally slower than native dialogs on some platforms.~~

---

## 2026-03-16 — BMC G3X: startup artifacts on Flow Rate, Pressure, and Pressure Trend graphs

**Files:** `oscar/SleepLib/loader_plugins/bmcg3x_loader.h`, `oscar/SleepLib/loader_plugins/bmc_loader.h`, `oscar/SleepLib/loader_plugins/bmc_loader.cpp`

**Symptom:** At the left edge of the session view, Flow Rate showed a spike from y=0 to the first sample, Pressure showed a ramp from the APAP minimum (~4.0 cmH2O) up to the therapeutic value, and Pressure Trend showed the same ramp.

**Root cause:** The BMC G3X machine starts recording waveform packets immediately when powered on, before the patient puts on the mask. During this idle period, `PressureTrend` (0x76C) is held at the minimum APAP pressure (400 hundredths = 4.0 cmH2O). When the patient dons the mask, the APAP algorithm ramps pressure upward over several seconds to reach the therapeutic target. The session's `s_first` was set to the very first waveform packet, so all idle and ramp data was visible from the left graph edge.

**Fix:** Added virtual `findStableStartMs(BmcSession*)` to `BmcLoader` (base returns `StartTimestamp` unchanged). `BmcG3xLoader` overrides it with a two-phase scan: (1) skip the initial idle packets where `PressureTrend` is at the startup minimum, (2) from the first packet where pressure begins rising, advance until pressure stops rising (ramp peak). The resulting timestamp is passed to `session->really_set_first()` instead of `StartTimestamp`. The graph renderers naturally crop all earlier data: the waveform renderer skips samples before `s_first`, and the event renderer primes from the last pre-`s_first` event so step-function channels also start cleanly.

---

## 2026-03-15 — Viatom/Wellue import: SpO2 and Pulse Rate plots show "Plots Disabled" / empty after restart

**Files:** `oscar/SleepLib/loader_plugins/viatom_loader.h`

**Symptom:** After importing Viatom/Wellue oximeter data via Data → Import Viatom Data, the session appeared in the session list but SpO2 and Pulse Rate graphs showed "Plots Disabled". After restarting OSCAR, the same plots were simply empty. Debug log showed: `Session::LoadFromDatabase(): Session XXXXXXXXXX not found in database`.

**Root cause:** `Machine::SaveToDatabase()` rejects machines where both `info.serial` and `info.model` are empty (`"Cannot save machine without serial or model"`). In `ViatomLoader::newInfo()`, `model` was `QString()` (empty). `serial` is only set if the file's enclosing folder name is ≥9 characters long with the last 4 numeric (a Viatom device serial number pattern). When a user imports files from a non-serial-named folder (e.g. Downloads), both remain empty. The machine is never saved to the database, so `m_database_id` stays 0. `Session::Store()` skips all DB writes when the machine has no DB ID. After `TrashEvents()` clears in-memory data, `OpenEvents()` fails (machine not in DB), yielding 0 plot points → "Plots Disabled". On restart, `LoadSessionsFromDatabase()` finds no machine/sessions and nothing is shown.

**Fix:** Changed `newInfo()` in `viatom_loader.h` to provide a default `model` of `QObject::tr("Viatom Oximeter")`. This ensures the machine is always saved to the database even when no serial can be determined from the folder name, so session data is correctly stored and loaded.

---

## 2026-03-15 — MD300W1, Dreem, Somnopose, ZEO loaders: same empty model/serial bug as Viatom

**Files:** `oscar/SleepLib/loader_plugins/md300w1_loader.h`, `dreem_loader.h`, `somnopose_loader.h`, `zeo_loader.h`

**Symptom:** Same as the Viatom bug above — sessions would not persist to database after import.

**Root cause:** Same root cause. `newInfo()` returned empty `model` and empty `serial` in all four loaders. MD300W1 goes through the oximeter wizard; Dreem, Somnopose, and ZEO go through `importNonCPAP`. None populate serial from file data, so `Machine::SaveToDatabase()` always failed for them.

**Fix:** Added default model names: MD300W1 → `"MD300W1 Oximeter"`, Dreem → `"Dreem Headband"`, Somnopose → `"Somnopose"`, ZEO → `"Zeo Sleep Manager"`.

---

## 2026-03-12 — Statistics page month names not translated in Qt6

**Files:** `oscar/statistics.cpp`

**Symptom:** In Monthly report mode, column headers showing month names (e.g., "January", "February") were always displayed in English regardless of the active language. Worked correctly under Qt5.

**Root cause:** `QDate::toString(format)` behaviour changed between Qt5 and Qt6. In Qt5 it used the application's default locale for month/day names. In Qt6 it always uses the C locale (English). This is a documented Qt6 breaking change.

**Fix:** Changed `s.toString("MMMM<br>yyyy")` to `QLocale().toString(s, "MMMM<br>yyyy")` on line 1460, which explicitly uses the application locale and works correctly in both Qt5 and Qt6.

---

## 2026-03-12 — QDateEdit ignoreOlderSessionsDate displays incorrectly under translation

**Files:** `oscar/preferencesdialog.ui`, `Translations/Francais.fr.ts`

**Symptom:** The "Do not import sessions older than" date field in Preferences displayed strange/uneditable content when a non-English language (specifically French) was active.

**Root cause:** The `displayFormat` property (`dd MMMM yyyy`) of the `QDateEdit` widget was a plain `<string>` in the `.ui` file, so Qt's `uic` wrapped it in `tr()`. The French translation mapped it to `jj MMMM aaaa` (using French abbreviations jour/an), which are not valid Qt date format codes. Qt treated `jj` and `aaaa` as literal text, causing the widget to display literal "jj" and "aaaa" instead of numeric day and year.

**Fix:** Added `notr="true"` to the `displayFormat` string in `preferencesdialog.ui` so the format is never translated. Qt's `MMMM` token already renders month names in the application locale's language, so no translation of the format string is needed. Also corrected the French translation from `jj MMMM aaaa` to `dd MMMM yyyy`; this entry will become obsolete after the next `lupdate` run.

---

## 2026-03-12 — Purged data reappears after OSCAR restart

**File:** `oscar/SleepLib/session.cpp`, `Session::Destroy()`

**Symptom:** Purging a day (or all data) via Data → Advanced appeared to work, but after closing and restarting OSCAR the purged sessions were still present.

**Root cause:** `Session::Destroy()` only deleted the legacy `.000` summary and `.001` event files from disk, but never removed the session row from the SQLite database. Since summary file storage was moved to the database (`.000` writes are disabled), nothing was actually deleted — the files didn't exist and the DB rows remained intact. On restart OSCAR loaded sessions from the database, restoring all "purged" data.

**Fix:** Added `SessionRepository::remove(m_sessionrow_id)` call in `Session::Destroy()` before `unlinkSession()`. The DB schema uses `ON DELETE CASCADE` on all child tables (session_channels, session_slices, session_settings, event_lists, respiratory_events, etc.), so a single delete of the sessions row cleans up everything.

---

## 2026-03-12 — Rebuild-from-backup erases backup directory in BMC loaders

**Files:** `oscar/SleepLib/loader_plugins/bmc_loader.cpp`, `oscar/SleepLib/loader_plugins/bmcg3x_loader.cpp`, `Open()`

**Symptom:** "Rebuild from backup" for BMC and BMC G3x machines silently destroyed the backup data it was trying to import from, leaving the machine with no backup after the rebuild.

**Root cause:** Both `BmcLoader::Open()` and `BmcG3xLoader::Open()` unconditionally erase and recreate `mach->getBackupPath()` then copy `dirpath` into it. When rebuilding from backup, `dirpath` IS the backup directory, so the backup was wiped before any data was read.

**Fix:** Before the erase-and-copy block in both loaders, compare `QDir::cleanPath(dirpath)` to `QDir::cleanPath(backupPath)`. If they are equal, skip the backup creation entirely. `QDir::cleanPath()` normalises trailing slashes so the comparison is reliable.

---

## 2026-03-12 — Profile selector name column not translatable (locale name order)

**File:** `oscar/profileselector.cpp`, `oscar/profileselector.h`

**Symptom:** Names in the profile list and detail panel were always displayed in "Last, First" order regardless of locale. French users expect "First Last" order.

**Root cause:** Three of the four name-formatting call sites used bare `QString("%1, %2")` with no `tr()` wrapper, making them untranslatable. The fourth used `tr("Name: %1, %2")` but conflated the label and the name format in a single translation string, making it impossible for translators to change only the name order.

**Fix:** Added `ProfileSelector::formattedName(lastName, firstName)` helper that returns `tr("%1, %2").arg(lastName, firstName)`. All four call sites now use the helper. Translators can override `"%1, %2"` to `"%2 %1"` in their `.ts` file to get "First Last" order with no further code changes.

---

## 2026-03-12 — Profile selector name column sorts by display string, not by last name

**File:** `oscar/profileselector.cpp`, `oscar/profileselector.h`

**Symptom:** Clicking the name column header to sort would sort by the displayed string. In French ("First Last" order) this sorts by first name, not last name — inconsistent with English behaviour and user expectation.

**Root cause:** `MySortFilterProxyModel2::lessThan` compared `Qt::DisplayRole` data for the name column. When the display format is locale-dependent (e.g. "First Last" in French), the sort order follows the display format rather than a stable key.

**Fix:** Added `MySortFilterProxyModel2::NameSortRole` (`Qt::UserRole+3`) to carry a locale-independent `"lastname, firstname"` sort key. All three `setData` calls for column 5 now also store this key. `lessThan` detects the name column and compares by `NameSortRole` instead of `DisplayRole`. Added `ProfileSelector::nameSortKey(lastName, firstName)` static helper to produce the key consistently.

---

## 2026-03-12 — gOverviewGraph crash on mouse-over (Overview page)

**File:** `oscar/Graphs/gOverviewGraph.cpp`, `mouseMoveEvent()`

**Symptom:** OSCAR crashes when moving the mouse over the Feelings plot on the Overview page, if Feelings has only been set for one day.

**Root cause:** `d.value()` was called on a `QHash` iterator (`d = m_values.find(hl_day)`) before the guard `d != m_values.end()` was checked. When hovering over any day without a Feelings entry, `d` is the end iterator — dereferencing it is undefined behaviour and crashes.

**Stack trace frame:** `gOverviewGraph::mouseMoveEvent` at line 1079 (original), `QHash::iterator::value()`.

**Fix:** Moved `QMap<short, EventDataType> &valhash = d.value();` to inside the `if ((d != m_values.end()) && (day != nullptr))` block, so it is only evaluated when the iterator is valid. `valhash` is only used within that block, so no other changes were needed.

---

## 2026-03-16 — BMC G3X: oximetry channels continue recording after mask removal; CPAP waveforms do not

**Files:** No code change — investigation note only.

**Observation:** On the 2026-03-16 night, the Flow Rate waveform and most CPAP channels (Pressure, Mask Pressure, Tidal Volume, etc.) appear to stop at approximately 08:27, while the OSCAR session timeline and the Oximetry channels (SpO2, Pulse Rate) continue to 09:04.

**Root cause (data, not code):** The patient removed the mask at approximately 08:25–08:27. Binary evidence in the waveform file (B33BF112345.000):

- 08:25:34: Leak jumps from 0 to 15 raw units (mask seal breaking).
- 08:25:54: Flow spikes to 1159 raw units, leak reaches 1199 (mask coming off).
- 08:26:28 onward: Flow drops to 0–5 raw units (noise floor); leak stabilises at ~178–193 raw units (ambient air escaping from the running machine with no mask).
- 08:27–09:04: Flow amplitude never exceeds 18 raw units; all 60 waveform packets per minute are present and valid.

The SpO2 finger probe remained on the patient's finger, so OXI_SPO2 and OXI_Pulse continue recording valid data until 09:04. The CPAP machine also continued running (and recording) with no mask until 09:04, producing a constant-leak, near-zero-flow signature.

**Conclusion:** OSCAR is displaying the data correctly. The flow waveform is not missing — it is genuinely flat because the mask was off. The session end time of 09:04 reflects when the machine was switched off, not when therapy ended. No code change required.

---

## 2026-03-15 — "Find your CPAP data card" dialog Open/Cancel buttons not translated

**File:** `oscar/mainwindow.cpp`, `MainWindow::importCPAPData()` (around line 1285)

**Symptom:** When a non-English language was active, the Open and Cancel buttons in the "Find your CPAP data card" `QFileDialog` remained in English.

**Root cause:** `QFileDialog` defaults to the native OS file picker. Native dialogs render their own buttons outside Qt's widget and translation system, so `tr()` has no effect on them.

**Fix:** Added `w.setOption(QFileDialog::DontUseNativeDialog, true)` so Qt renders the dialog itself. Qt's own dialog widgets are fully subject to the translation system, and the buttons are translated correctly.

---

## 2026-04-09 - Network module: QTemporaryFile destructor deletes downloaded file; missing size checks and cleanup helpers

**Files:** `oscar/network/cloud_downloader.{h,cpp}`, `oscar/network/dropbox_uploader.{h,cpp}`, `oscar/network/onedrive_uploader.{h,cpp}`, `oscar/network/oauth2_handler.cpp`

**Bug 1 — CloudDownloader deleted the downloaded file on destruction**
On successful download, `onReplyFinished()` left `m_tempFile` non-null. The destructor called `m_tempFile->remove()` on it, deleting the temp file from disk even though the caller still held the path. Fixed by adding `delete m_tempFile; m_tempFile = nullptr;` in the success path (without calling `remove()`, since `autoRemove` is false).

**Bug 2 — Timestamp-based temp file name**
`start()` constructed the temp file path using `QDateTime::currentMSecsSinceEpoch()`, leaving a dead XXXXXX-template assignment above it. Replaced with `QTemporaryFile` (template `oscar_download_XXXXXX.oscar`, `setAutoRemove(false)`) for a secure, unique name.

**Bug 3 — Redundant Qt version guards in startRequest()**
The `#if QT_VERSION >= Qt6` and `#elif >= Qt5.9` branches in `startRequest()` were identical. Collapsed to a single `#if >= 5.9` / `#else` guard.

**Bug 4 — Duplicated manual cleanup in Dropbox/OneDrive uploaders**
Manual `m_reply->deleteLater(); m_reply = nullptr; delete m_file; m_file = nullptr;` was repeated across abort, error, and success branches. Added a `cleanupReply()` helper to both uploaders (matching the pattern already in `CloudUploader`) and replaced all call sites.

**Bug 5 — OneDrive uploader had no file-size guard**
`createUploadSession()` sent the entire file with no size check, despite Microsoft Graph API's 60 MiB per-chunk limit. Added a 60 MiB hard limit with a user-facing error, mirroring the Dropbox uploader's 150 MB guard.

**Bug 6 — OAuth2 token expiry persisted as ISO date string**
`saveTokens()` wrote `m_tokenExpiry.toString(Qt::ISODate)`; `loadTokens()` parsed it back with `QDateTime::fromString`. Changed to `toMSecsSinceEpoch()` / `fromMSecsSinceEpoch()` (stored as `qint64`) for unambiguous UTC round-tripping.


---

## 2026-04-19 - No way to cancel Restore, Backup, or Share Profile operations

**Files:** `oscar/database/backup/profile_backup.{h,cpp}`, `oscar/database/backup/profile_restore.{h,cpp}`, `oscar/restoredialog.{h,cpp}`, `oscar/backupdialog.{h,cpp}`, `oscar/sharedialog.{h,cpp}`

**Symptom:** Once Restore / Backup / Share was started, the user had no way to stop it. The Close button was disabled for the duration, which could be many minutes for large profiles.

**Root cause:** `ProfileBackup::createBackup()` and `ProfileRestore::restoreProfile()` ran synchronously on the main thread with no cancellation mechanism. All three dialogs disabled the Close button during the operation.

**Fix:**
- Added `requestCancel()` + `std::atomic<bool> m_cancelRequested` to both `ProfileBackup` and `ProfileRestore`.
- Added `QCoreApplication::processEvents()` calls between each major phase in `createBackup()`, and after each table-import emit in `restoreInTransaction()`, so the Cancel click is processed promptly.
- Changed all three dialogs to keep the Close button enabled during operation, relabelled "Cancel". Clicking it calls `requestCancel()` on the active object (and `abort()` on the cloud uploader if an upload is in progress). The button becomes "Cancelling..." and is disabled once clicked.
- Cancellation is treated as a non-error: no QMessageBox is shown; status label shows "Cancelled." and the UI resets normally.
- For restore: if cancelled mid-transaction, `restoreInTransaction()` rolls back cleanly before returning.

---

## 2026-05-22 - Profile backup fails with "Failed to add manifest.json to package" (#179)

**Files:** `oscar/zip.cpp`, `oscar/zip.h`

**Symptom:** Profile backup always failed at the packaging step with the error
"Failed to add manifest.json to package". The Qt Application Output showed:
`unable to add "manifest.json" : 1827 bytes file read failed`.

**Root cause:** `ZipFile::m_abort`, `m_progress`, and `m_lastNotified` were never
initialized in the constructor — only in `AddFiles()`. `createPackage()` calls
`AddFile()` directly, bypassing `AddFiles()`. With the original stack layout
`m_abort` happened to land on a zero byte; adding a new `SqlExporter` object in
`exportMachinesAndSessions()` (for the `device_time_corrections` backup) shifted
the stack layout enough that `m_abort` now landed on a truthy byte.
`zip_file_read()` immediately returned 0, miniz reported "file read failed", and
the backup aborted.

**Fix:** Initialize `m_abort(false)`, `m_progress(0)`, `m_lastNotified(0)` in the
`ZipFile` constructor member-initializer list.

**Also fixed (same session):** `SqlExporter::exportBlobTable()` called `file.close()`
before the `QTextStream` destructor could flush its internal buffer. For small
result sets (e.g. a 0-row `device_time_corrections` export) the entire file content
remained in the stream buffer and was never written to disk. Fixed by calling
`stream.flush()` before `file.close()`.

---

## 2026-06-01 - Backup restore fails for archives > 4 GB (Zip64 bug)

**Files:** `oscar/zip.{h,cpp}`, `oscar/SleepLib/thirdparty/miniz.c`

**Symptom:** Kubuntu 26.04 user backs up with beta 5 and cannot restore with beta 5 or RC1.
OSCAR reports "is not a valid backup package." ARK reports "entry 6: invalid Zip64 extra
field."

**Root causes (two):**

1. **miniz 10.1.0 Zip64 writing bug** (in `oscar/SleepLib/thirdparty/miniz.c`, **patched**):
   When a ZIP archive grows past 4 GB, miniz sets an internal `m_zip64` flag and thereafter
   writes Zip64 extended information extra fields in local file headers for entries at
   offset >= 4 GB. These local-header extras incorrectly include `local_header_offset` — a
   field the ZIP spec reserves for central directory headers only. libarchive (used by ARK)
   correctly rejects such entries. The same bug was confirmed present in a newer version of
   miniz (unfixed upstream). Patched in four spots across `mz_zip_writer_add_mem_ex_v2` and
   `mz_zip_writer_add_read_buf_callback`: local-header Zip64 extras now only fire when file
   sizes overflow (passing NULL for offset), while the CDH Zip64-extra blocks were changed
   from `if (pExtra_data != NULL)` to an explicit size-or-offset condition so the central
   directory still records the correct 64-bit offset independently.

2. **`UnzipFile::Open()` loaded the entire archive into RAM** (`zip.cpp`):
   The old implementation called `QFile::readAll()` and passed the resulting `QByteArray` to
   `mz_zip_reader_init_mem`. For a > 4 GB backup this requires > 4 GB of contiguous RAM; when
   unavailable, `readAll()` returns a truncated buffer, causing `mz_zip_reader_init_mem` to
   fail (ECDH not found) and OSCAR to report "not a valid backup package."

**Fix (root cause 2):** Replaced the in-memory approach with a seek+read callback using
`mz_zip_reader_init`. A static `unzip_qfile_read()` callback seeks `QFile` to `file_ofs`
and reads `n` bytes, so miniz performs random-access I/O directly against the file without
ever loading it all into RAM. The `QFile m_file` member (replacing `QByteArray m_fileData`)
stays open from `Open()` to `Close()`. This allows OSCAR to restore backups of any size,
including existing archives with the miniz Zip64 writing bug (miniz's reader is lenient about
local-header Zip64 extras; it skips them by stated length without validation).

## 2026-08-04 - SEFAM: Pressure graph showed mask pressure, including breathing ripple

**Symptom:** Zooming into the Pressure graph on a SEFAM import showed the
inspiration/expiration ripple — roughly 1.0 cmH2O peak to peak. That is OSCAR's
Mask Pressure graph, not the plain Pressure graph, which is expected to show the
therapy pressure without breathing variation.

**Root cause:** The card's `PRE` channel is a mask pressure, and the loader
mapped it straight to `CPAP_Pressure`. Re-examining the card confirmed there is
no plain-pressure signal to map instead: `PRE` is the only channel declared with
`Unit=cmH20`; the other populated channels are bit fields (`NSD` has 4 distinct
values card-wide, `Y17` has 11, `DET` has 93 but they are bit-structured); no
`.LOG` record reports a pressure; and the manufacturer's own report publishes
only an average pressure per session.

**Fix (`sefam_loader.cpp`):** Import `PRE` twice. The raw samples now go to
`CPAP_MaskPressure`, which is what they are. `CPAP_Pressure` is derived from
them with a centred 10-second moving average, added as a new static
`movingAverage()` helper. `CPAP_Pressure` has to keep existing as its own
channel because it, not `CPAP_MaskPressure`, drives the Pressure graph, the
overview trend and the pressure statistics.

A moving average was chosen over a median. Measured against a breath-synchronous
reference across 24 sessions, the 10 s average has mean error 0.053 cmH2O and
zero bias, where a 10 s median has 0.092 and a systematic +0.031 — the median
tracks the device's pressure ramps better (0.149 vs 0.222 during slews) but its
bias would shift every reported session average away from the manufacturer's
figure. The measured shift from the average is -0.0008 cmH2O mean, 0.0066 worst
case, so the previously validated pressure statistics are unchanged. Window
width is 10 s because the device slews up to 2.7 cmH2O in ten seconds and a 20 s
window more than doubles the tracking error across those ramps.

The smoothed channel keeps its source's validity mask exactly, so both pressure
channels cover the same span and split at the same gaps; letting the window
bridge a drop-out would have extended `CPAP_Pressure` half a window past each end
of every gap in `CPAP_MaskPressure`.

**Known-and-accepted:** the graph still looks slightly coarse when zoomed. The
cause is quantisation, not leftover ripple — the derived channel is stored at
gain 0.1, the same step the card uses, so sub-0.1 detail recovered by averaging
is rounded away and the value toggles between adjacent tenths. A smoother
variant (three cascaded 6 s boxcars, gain 0.01) was built and measured, but the
visible gain was slight against a 7.1x increase in `session_channel_values`
rows, so it was not kept. See `Notes/Formats/Sefam/SEFAM_LOADER_DESIGN.md` §6 for the
measurements, so they need not be re-derived.

## 2026-08-04 - SEFAM: blower-off periods counted as therapy (usage time and average pressure)

**Symptom:** On 7/10 the first session reported 19:40 of usage and ended at 22:03,
while the manufacturer's report gave 16 minutes; the flow graph visibly ended earlier
than the pressure graph. The same session's average pressure read 3.22 cmH2O against
the vendor's 4.3 - the only one of 31 sessions that disagreed.

**Root cause:** The card keeps writing 10-second records while the blower is stopped,
so its files span the time the machine was powered on, not the time it was treating.
That session contains 269 s of blower-off at ~0.1 cmH2O. Three consequences:

1. `Session::hours()` (`session.h:225`) falls back to `s_last - s_first` when
   `m_slices` is empty, which the loader never populated - so usage was session span.
2. The near-zero samples were averaged into the pressure statistics.
3. Flow alone showed the gap, because flow is computed as `FLW - LK` and only `LK`
   goes to its 255 sentinel during the outage; `PRE` and `FLW` keep recording. So the
   pressure graphs spanned the outage while flow did not.

**Fix (`sefam_loader.cpp`):** New `findBlowerOffSpans()` detects stopped stretches from
the pressure channel - below 2.0 cmH2O (or no data) for at least 10 s. `clearSpans()`
marks those samples invalid on pressure, leak and flow so all three gap out together,
and `addMaskSlices()` records MaskOn/MaskOff slices so `hours()` reports usage.
`bmc_loader.cpp:200` sets a MaskOn slice for the same reason; `prs1_loader.cpp:2684`
records both statuses, which `gSessionTimesChart` draws and `Day` filters to MaskOn.

Detection cannot use a single value: while stopped the card writes a spread of 0.0-0.4
cmH2O (1694 s card-wide). Therapy never drops below the device's 4.0 cmH2O minimum, so
2.0 sits in a wide empty band. **The threshold is an assumption, not read from the
card** - it has margin only because these devices bottom out at 4.0.

Measured over the whole card: worst session 19:40 -> 15:01 (vendor 16 min) and its mean
pressure 3.22 -> 4.15 (vendor 4.3); card total 159.003 h span vs 158.557 h usage, a
26.8 min difference against the vendor's own 28 min between operating and usage time.
The import debug line now logs span and usage separately.

Side effect: this also removes the ramp artefact at blower transitions. The raw steps
in 0.6 s, but the centred 10 s average spread that over 7 s and began 4 s early; those
transitions are now gap edges.

Deliberately not changed: scored events. Only 7 of 1568 fall inside an off-span and
they sit at the detection boundaries; dropping them would disturb counts validated
against the vendor to within one event.

Known limitation *(closed 2026-09-13 — such sessions are now skipped; see that entry)*:
a session that is entirely blower-off gets no slices and a warning, so its usage falls
back to full span (7 min out of 158 h on the validated card). An empty slice list means
"no slice information", and the alternative is worse - `Day::cph()` divides by `hours()`
unguarded (`day.cpp:1109`, and `sph()` likewise), so a zero-usage day would yield inf/nan.

## 2026-08-04 - Session::avg() divides by only the last EventList's count (#260)

**Symptom:** Channels split across more than one `EventList` stored a wildly inflated
average. Read back from `session_channels` on a SEFAM import, one session showed
Pressure `avg=50.625` against `wavg=4.147`, and LeakTotal `avg=288.329` against
`wavg=23.387`. Sessions whose channels were contiguous showed `avg == wavg` exactly.

**Root cause (`SleepLib/session.cpp`, `Session::avg()`):** `cnt` was used for two
different things - the per-list loop bound and the final divisor - and was **assigned**
`ev.count()` on each iteration rather than accumulated. `val` summed every sample across
every list, but the division used only the last list's count, inflating the result by
roughly (total samples / last list's samples). The affected session had 4505 pressure
samples with a final run of 365, giving 4505/365 = 12.34, and 4.147 x 12.34 = 51.2,
matching the stored 50.625.

**Fix:** Keep a separate per-list bound (`listCount`) and accumulate `cnt` across all
lists.

Not loader-specific: any loader calling `AddEventList()` more than once for a channel is
affected - waveform gaps, mask-off splits, per-chunk imports - which includes ResMed and
PRS1. It surfaced now because the SEFAM loader began splitting channels at blower-off
gaps. Largely latent in the UI, which uses `wavg()`, and `session_summaries.pressure_avg`
also stores `wavg`; but `session_channels.avg` was persisted wrong and `Day::avg()`
aggregates it.

Neighbouring accessors were checked and are correct: `Session::count()`, `Session::sum()`
and `Session::Min()` all accumulate across lists properly.

**Note:** `m_avg` is cached and persisted, so sessions already imported keep the wrong
value until re-imported. No migration is provided.

## 2026-08-05 - BMC G3X event times truncated to the second; ramp time of 0 shown as "0 Minutes"

Two items from an end-user report against the BMC beta build.

### 1. EVT offset 0x1A is the timestamp's millisecond part

**Symptom:** OSCAR placed every BMC G3X event up to 999 ms earlier than the device
recorded it, so event flags could sit a full second away from the matching feature in
the flow waveform. Reported by a contributor comparing OSCAR against PAP-Link charts.

**Root cause (`SleepLib/loader_plugins/bmcG3xDataParsing.cpp`):** the EVT record
timestamp was read as the 6-byte whole-second value at 0x14 only. The little-endian
uint16 immediately after it, at 0x1A, holds the milliseconds within that second. Earlier
analysis had catalogued it as an unused "value1" wrapping counter, because a millisecond
field sampled at a fixed record cadence looks like a counter that wraps near 1000.

**Confirmed** against a full card (246,260 records) before changing anything:

- The field never exceeds 999 in any record of any type, and is spread evenly over
  0-999. A 16-bit payload would not be capped at exactly 999.
- Within a run of records sharing one whole second it is non-decreasing in file order
  for 99.7% of pairs; every exception is a transition between two different record
  types, which are not strictly interleaved in the stream.
- Decisive: 0x42 pressure records are emitted on a 30 s timer. Including the field
  resolves that interval to 30,031 ms with an interquartile range of 32 ms. A value
  unrelated to time could not hold a 30-second interval to +/-32 ms.
- Inspiration-to-expiration intervals (0x0C -> 0x0D) change from a comb at 0 s / 1 s
  into a smooth distribution with a median of 842 ms - a plausible inspiratory time.

**Fix:** new `DecodeG3xEvtTimestamp()` folds 0x1A into the QDateTime; both EVT scan
loops use it. Everything downstream already used `toMSecsSinceEpoch()`, so the
precision carries through to the event lists unchanged.

One knock-on needed guarding: events are assigned to the session whose window contains
them, and the window bounds come from waveform packet times, which are whole seconds.
An event in the closing second of a session would have been dropped as soon as its
millisecond part became non-zero. Both assignment loops now run the window to the end of
`EndTimestamp`'s second, preserving the previous boundary behaviour.

Deliberately scoped to EVT records. `DecodeG3xTimestamp()` is also used for waveform
packet headers at offset 0x04, which have no such field, and is left alone. Session IDs
are computed with `toSecsSinceEpoch()` and so are unaffected - re-importing does not
duplicate sessions.

PAP-Link rounds this field to the nearest second for display, so OSCAR and PAP-Link can
still differ by up to a second on the same event, with OSCAR now the more precise.

### 2. A ramp time of 0 displayed as "0 Minutes"

**Symptom:** where PAP-Link reports ramp "Off", OSCAR's Device Settings read
"Ramp Time 0 Minutes", which reads as though a ramp were configured.

**Root cause (`daily.cpp`, `getDeviceSettings()`):** the LOOKUP and DEFAULT branches
consult `chan.option(value)` before falling back to a numeric rendering, but the branch
that handles INTEGER never did. An INTEGER setting therefore had no way to name a
special value.

**Fix:** the INTEGER/else branch now checks for a registered option first, mirroring the
DEFAULT branch, and `BMC_RAMPTIME` registers option 0 = "Off". Channels with no
registered options are unaffected.

Two other channels change with this: `SS_EPRLevel` and `SS_Humidity` in
`sleepstyle_loader.cpp` both already declare `addOption(0, STR_TR_Off)` and both already
have that option persisted in `channel_options`, but the renderer never consulted it.
They now show "Off" instead of "0 cmH2O" / "0" as their author intended. These are the
only three INTEGER channels in the codebase that register options - checked exhaustively
against every `new Channel(...)` site and `docs/channels.xml`.

`BMC_RAMPTIME` was chosen over adding an option to `BMC_RAMPTIME_AUTO` (which carries
the 0xFF "Auto" state under the same label) because `BMC_RAMPTIME_AUTO` already has
option 0 stored in the global `channel_options` table. Per #257, a stored option set
replaces the code's on load, so a newly added option 1 would have been dropped for every
existing profile and rendered as a bare "1". `BMC_RAMPTIME` has no stored rows -
verified against a live database - so its new option takes effect everywhere.

## 2026-08-06 - SEFAM humidifier level decoded; humidifier label inconsistent across loaders (#263)

### 1. SEFAM: humidifier level now imported (card byte 22)

**Background:** the SEFAM card's log code-2 settings record was decoded down to four
confirmed fields (min/max pressure, ramp time, ramp pressure). Byte 22 held the value 4
on a card whose vendor report said "Humidifier Level 4", but that was a single value
match on a card where every setting was constant - a coincidence, not a confirmation -
so it was deliberately left out of the loader.

**Resolution:** a second card was obtained from the same device with *only* the
humidifier level changed, 4 to 5. The two cards share 468 files, 465 of them
byte-identical; the only differences are the two encrypted state blobs and the one
session directory still being written when the first card was copied. Across the second
card's settings records, byte 22 reads 4 through 07-31 and 5 on 08-05, and **no other
settings byte changes**. Two points that both map to themselves pin any affine reading
to identity, so the byte is the level, unscaled.

**Change:** `SefamParsing::Settings` gains `humidifierLevel`, read from code 2 only
(a code 13 snapshot has a different payload shape and no such field, and leaves it at
-1 so the session reports no level rather than an inherited one). The loader registers
`SEFAM_HumidLevel` (`0xe500`) in a new `SefamLoader::initChannels()`.

`CPAP_HumidSetting` was **not** reused: `schema.cpp:397` assigns it
`schema::channel["HumidSet"].id()`, no channel of that name is ever registered, and a
name miss returns `EmptyChannel`, which has id 0. It is an empty channel. Filed
separately as #264 because `icon_loader.cpp:859` writes to it.

Byte 14 was also found to vary - 31 (`0x1F`) everywhere except one night, where it is
29 (`0x1D`). That night is four before the humidifier record, so it is not the
humidifier. It remains the best candidate for the patient access lock. Unresolved.

### 2. The same device setting displayed under five different names (#263)

**Symptom:** Daily's Device Settings panel labelled the humidifier level differently
depending on the machine - "Humidity Level" (ResMed), "Humid. Level" (PRS1),
"Humidifier level" (Prisma), "Humidity" (SleepStyle), "Humidifier" (BMC).

**Root cause:** there is no shared humidifier channel. Every loader registers its own
`SETTING` channel and each chose its own label text. The commented-out
`HumidifierLevel()` / `HumidifierConnected()` accessors in `machine_loader.h:152-153`
are what remains of an attempt to generalise this.

**Fix:** all six now pass `Humidity Level` as the `label` argument - the field
`daily.cpp:1447` displays. Channel ids, code names, descriptions and options are
untouched: ids and code names are persisted identifiers, and descriptions are the
right place for vendor-specific wording.

**Existing profiles keep their old labels.** Labels are persisted per profile in the
`channels` table and applied back over the code defaults at load
(`profiles.cpp:2800-2804`), the same mechanism that bit the option table in #257. The
new labels take effect for new profiles, after a language change, or after "reset
channel defaults". Making them visible to existing profiles needs a migration, which
is not included here.

## 2026-08-08 - SEFAM S.Box AUTO imported waveforms only, with no events and no settings

**Symptom:** an S.Box card imported plausible flow, pressure and leak graphs, but the
daily view showed no events at all and no therapy settings - no mode, pressures or
ramp. Reported against real user data from a `1200R`; a `1263R` sample behaves the
same way.

**Root cause:** the S.Box writes **no `.LOG` file anywhere on the card**, and the
loader took every event and every setting from that file alone. A second, independent
blocker sat behind it: S.Box channel files carry the short 38-byte header with no UTC
epoch, and the event loop is gated on that epoch being non-zero, so events would have
been skipped even had a log been present.

**Where the data actually is:** the device memory image, `<serial>.RAM`, which the
loader never opened. It holds a lifetime per-session archive - a contiguous chain of
blocks, one per session, each an 88-byte big-endian header followed by one 6-byte
record per minute. The header carries per-type event counts and the settings in force
for that session; the per-minute record carries mean pressure, four two-bit event
counters, and snore and flow-limitation counts. Format and evidence are in
`Notes/Formats/Sefam/SEFAM_SBOX_CARD_ANALYSIS.md`.

**Fix:** `SefamParsing::readMemoryImage()` decodes the archive, and `SefamLoader::Open()`
matches its tail to the session directories by minute count and applies the result -
but **only when a session has no `.LOG`**. A Rêve session always has one, so that path
is untouched, which was the agreed scope.

**Two traps worth keeping:** bit 7 of the per-minute snore and flow-limitation bytes is
a separate flag and must be masked off, or the totals disagree with the block header on
about a fifth of sessions; and the apnoea/hypopnoea byte is four two-bit counters, not
four presence flags, so reading it as flags silently undercounts any minute holding two
events of one kind.

**Verified.** Before building, by simulating the matching and decoding logic over both
sample cards: every matched block's per-minute sums agree with its own header totals,
and the recovered settings reproduce the three mid-history changes the manufacturer's
report lists for the `1200R`. After building, by importing a real S.Box card - waveforms,
settings and events all render sensibly, which rules out a block matched to the wrong
session, events outside the session span, or settings taken from the wrong slot.

**Resolution limit:** events are placed within the minute they occurred, spread evenly
across it, because that is the resolution the card stores. The card records no event
durations.

## 2026-08-08 - SEFAM S.Box still reported "device has not been tested yet"

**Symptom:** after S.Box event and settings import was added, importing an S.Box card
still raised the "Your ... CPAP Device (Model ...) has not been tested yet" dialog.

**Root cause:** `sefam_loader.h` held a single validated model code,
`sefam_validated_model = "1279R"` (the Rêve Auto), and `SefamLoader::Open()` warned on
anything else. Both S.Box hardware codes seen - `1200R` and `1263R` - therefore warned,
regardless of how well the format was understood.

**Fix:** replaced the single constant with `sefamModelIsValidated()`, listing the codes
that have been checked and recording in the comment what each one rests on. `1279R` and
`1200R` are each reconciled against a manufacturer report; `1263R` rides on `1200R`,
being the same product name, firmware version and card layout, with its decoded
pressure settings separately checked against the pressure the device delivered. Every
other SEFAM model code still warns, which is the point - the loader accepts any card
matching the directory pattern, so an unrecognised code means a device nobody has seen.

**Note on repeat warnings:** the dialog is suppressed per machine by
`Machine::suppressWarnOnUntested()` (`importcontext.cpp:237`), so a warning that
reappears for a device already acknowledged points at a duplicate machine record
rather than at this check.

## 2026-08-09 - Apex XT: no Leak Rate graph on almost every session

**Symptom:** after importing an XT Auto card, the Daily page showed the flat Total Leak
line but no Leak Rate (unintentional leak) graph at all - except on one short session,
where it appeared normally.

**Root cause:** three things lining up. The device supplies only a session-average total
leak, so `importLeakChannel()` represents it as two `CPAP_LeakTotal` samples, at the
session start and at `rec.end`. `importMinuteDetail()` gives the pressure waveform a
duration of exactly `minutes.size() * 60000`, which is honest but short: the device
writes one to three fewer minute records than the session's wall-clock span. `calcLeaks()`
(`calcs.cpp:1301`) derives a `CPAP_Leak` sample only where `TimeSeries::valueAt()` can
resolve a pressure, and that lookup is bounded by the pressure list's own `first()` and
`last()` (`calcs.cpp:1256-1264`). The trailing leak sample therefore fell past the end of
the pressure waveform and was dropped, leaving a one-sample `CPAP_Leak` list - and
`gLineChart` skips any list of one sample or fewer outright (`gLineChart.cpp:664`), so
nothing was drawn.

**Fix:** clamp the total-leak trace to the pressure waveform's extent,
`qMin(rec.end, startMs + sampleDuration)`, so both synthetic traces end together and
`calcLeaks()` resolves a pressure for both samples. Costs at most the final partial
minute of a flat, session-average line. `qMin` is safe in both directions: when the
decoded minutes outrun the session span, `rec.end` is already the smaller value.

**Verified.** By decoding a real XT Auto card outside OSCAR: eight of its nine sessions
had a minute count one to three short of the start-to-end span, and the ninth - the one
session that rendered - was the only one where the two were exactly equal. The `<=`
bound in `findEventListContaining()` is inclusive, which is why equality still worked.
The reported symptom matched that split exactly, session for session.

**Note:** the `.APF` timestamps carry no seconds field, so a session span is always a
whole number of minutes. The shortfall is the device recording fewer minute records than
the elapsed span, not rounding. `.APF` byte `0x0B` ("Duration - Util") does not account
for it - it reads zero on every record while the shortfall varies from zero to three.

## 2026-08-12 - Profile on a network share could not be opened (#268)

**Symptom:** with the OSCAR data folder on a Windows network share, startup logged
`Profile directory does not exist` followed by `Skipping profile ... - directory was
deleted`, and `Profiles::Scan()` loaded 0 profiles. The profile still appeared in the
profile selector, but clicking it did nothing - the log showed `Opening profile` with
nothing after it.

**Root cause:** `ProfileRepository::resolvePath()` normalised the resolved path by hand,
ending with an unconditional loop that collapsed every `//` to `/`. On a UNC path the
leading `//` is significant: `//server/share/...` became `/server/share/...`, which
names nothing, so `QDir::exists()` returned false. The profile was skipped and never
entered `Profiles::profiles`. The selector populates its list straight from the
`profiles` table rather than from memory, which is why the entry stayed visible; the
subsequent `MainWindow::OpenProfile()` lookup missed and returned false without a
message (`mainwindow.cpp:600-602`).

Two log lines from the same run made the diagnosis: the connections log opened fine at
`//server/share/.../logs/connections/devices.xml` while the profile check reported
`/server/share/.../Profiles/<name>`, differing only in the leading slash. That also
ruled out the data folder's non-default name, which was the initial suspicion - the same
directory name resolved correctly one line earlier.

**Fix:** delegate normalisation to `QDir::cleanPath()`, which converts native separators
and collapses redundant slashes while preserving a UNC prefix on platforms that support
one. This matches `RecentDatabases::canonicalize()` (`recent_databases.cpp:19`) and every
other path-normalising site in the codebase; `resolvePath()` was the only one hand-rolling
it. No database change is needed, because `data_folder` is stored portably as
`%PROFDIR%/<username>` and only the resolution step was at fault.

**Scope:** the bug reaches any profile whose data folder sits on a UNC path, and dates
from the function's introduction (`973749d6`) rather than from a recent change. A drive
letter mapped to the share avoids it, since that path has no `//` prefix.

**Second change, forced by the first:** `cleanPath()` also strips a trailing slash, and
the "profile contains no data and cannot be removed" guard in
`ProfileSelector::on_buttonDestroyProfile_clicked()` compared against
`GetAppData() + "/Profiles/"` - with one. A row resolving to the Profiles directory
itself would have slipped past the guard and offered the whole directory for deletion.
The comparison now cleans both sides, which also closes the same hole on the other
branch of that function, where the path comes from `STR_GEN_DataFolder` and carries no
trailing slash - so it never matched the guard to begin with.

**How the UNC behaviour was confirmed:** by reading Qt 6.10.2's own sources rather than
from the API docs. `QDir::cleanPath()` calls `qt_cleanPath()` (`qdir.cpp:2380`), which
normalises with `QDirPrivate::DefaultNormalization` - note that Qt 5's `AllowUncPaths`
flag no longer exists. UNC handling instead lives in `rootLength()`: under Windows rules
and outside URL mode, a leading `//` makes the server name part of the root prefix, and
`qt_normalizePathSegments()` only collapses slashes *after* that prefix. The `//` is
therefore preserved on Windows and, as before, collapsed on Unix, where the form has no
meaning. `qt_cleanPath()` also converts native separators, so dropping the manual
`replace("\\", "/")` loses nothing on Windows; on Unix a backslash is a legal filename
character and is now correctly left alone.

**Not a Qt 5 to Qt 6 regression.** The broken code is plain `QString::contains()` and
`QString::replace()`, which behave identically under both. It is also new code: 1.7.1
has no `resolvePath()` and no `%PROFDIR%` anywhere, and its `Profiles::Scan()` enumerates
the Profiles directory with `entryInfoList()` and takes each entry's
`canonicalFilePath()`, so it never manipulates a path as a string and a network-share
data folder worked. What exposed the bug was the 1.7 to 2.0 migration itself - profile
discovery moved from directory enumeration to resolving a stored portable path.

If anything the Qt-version angle runs the other way: `QDir::cleanPath()`, the call that
should have been used from the start, has been UNC-safe on Windows in both versions.
Qt 5.15 passed an explicit `AllowUncPaths` flag to `qt_normalizePathSegments()`
(`qdir.cpp:2361`); Qt 6.10 dropped that flag and folded the same rule into `rootLength()`.
Different implementations, same result - so nothing here needs a version guard, and the
fix would be correct in 1.7.1 too if that branch ever grows the same code.

**Silent failure, fixed alongside:** `MainWindow::OpenProfile()` returned false without a
word when a listed profile was absent from `Profiles::profiles`, which is what made this
present as a dead click whose log ended at `Opening profile`. Every early exit now leaves
a trace: a `qWarning` when the profile is listed but was not loaded (pointing the reader
back at the skipped-directory lines above it) and when `SelectProfile()` returns null; a
`qDebug` for the two non-error exits, the profile already being open and the user
cancelling at the lockfile prompt. The two pre-existing `qCritical` exits were already
covered.

## 2026-09-07 - Windows: unrecoverable crash loop at startup when OpenGL is unusable (#277)

**Reported on Windows 11 on ARM64**, running the x64 build under emulation: OSCAR
crashed immediately after the first-run dialogs, on every launch, and the built-in
graphics fallback never engaged. The Windows event log showed `0xc0000005` with
"faulting module unknown, offset 0x0" (all that says is that the fault was in emulated
code, which belongs to no loaded module) followed by `0xc000041d`,
`STATUS_FATAL_USER_CALLBACK_EXCEPTION` - a crash inside a Win32 window procedure. The
reporter eventually got in only by chance, after which OSCAR reverted to the software
engine by itself and worked. Three defects, all in the same startup path:

**1. The crash sentinel was armed too late to cover the crash.** The recovery mechanism
is a registry flag: `MainWindow::TestWindowsOpenGL()` set `OpenGLCompatibilityCheck`,
created a `QOpenGLWidget`, and cleared the flag if it survived; `main()` saw a leftover
flag on the next launch and forced `GFX_Software`. But that test runs from
`MainWindow::Startup()`, a 50 ms `singleShot` queued at the end of `SetupGUI()`, and two
OpenGL uses come before it: the version probe reached through `makeBuildInfo()`, and
`prepOpenGL()` at the top of `SetupGUI()`, which constructs a `QOpenGLWidget` and marks
the main window `WA_NativeWindow`. A crash at either point left the flag unset, so the
next launch did exactly the same thing - with no UI ever reachable, and no message.

The flag is now owned by `main()` through `GraphicsCrashSentinelGuard`, a scope guard
declared just before `MainWindow` is created. `armGraphicsCrashSentinel()` writes the
flag and calls `QSettings::sync()` immediately; the destructor clears it. Because a crash
never runs destructors, a leftover flag now means precisely "the last run died before it
finished drawing", while every normal exit - including the early `return 0` paths taken
when the user cancels a startup dialog - clears it. `Startup()` disarms it explicitly
immediately after `TestWindowsOpenGL()`, preceded by a `processEvents()` so anything
still queued is drawn while the sentinel can still catch it. That keeps the covered
window to the graphics path alone - the version probe, `prepOpenGL()`, the window's own
first paint and the `TestWindowsOpenGL()` render - so a later crash in profile loading or
import is not misattributed to the graphics engine and does not needlessly drop the user
into the software engine. `TestWindowsOpenGL()` no longer touches the flag itself; it
just provokes the crash. Windows-only, matching the existing recovery machinery.

**2. `getOpenGLVersionString()` crashed instead of reporting no OpenGL.** It ignored the
result of `surf.create()`, `ctx.create()` and `ctx.makeCurrent()`, then called
`ctx.functions()->glGetString(GL_VERSION)`. When context creation fails, that dispatches
through a context that was never initialised. It is the first OpenGL call OSCAR makes,
so on a machine with no usable driver it is a prime candidate for the reported fault.
Each step is now checked and an unusable driver reports itself as `CSTR_GFX_None`, which
`getOpenGLVersion()` already parses as 0.

**3. The detected OpenGL version was computed and thrown away.** `main()` called
`getOpenGLVersion()` and discarded the result, then went on to build `QOpenGLWidget`s
regardless. OSCAR's graphs need OpenGL 2.0; a stub 1.1 driver cannot back a
`QOpenGLWidget` and crashes rather than failing cleanly. On Windows, a version below 2.0
while OpenGL is the selected engine now switches the setting to `GFX_Software`, tells the
user, and restarts OSCAR - the engine is chosen through an application attribute that can
only be set before `QApplication` is constructed, so an in-flight switch is not possible.
The check is skipped when the software engine is already selected, so it can restart at
most once. Other platforms only log a warning: the offscreen probe can fail on Linux
where an on-screen widget would work, and this failure mode is Windows-specific.

**Not verified on the reporting hardware** - no ARM64 machine is available here. The
existing escape hatches (hold Shift at launch to toggle the engine, or `--legacy`) work
today and remain the advice for anyone already stuck.

---

## 2026-09-07 - Czech (and Danish) translations showed Greek text (#278)

**Files:** `Translations/Czech.cz.ts`, `Translations/Dansk.da.ts`,
`Translations/Afrikaans.af.ts`, `Translations/Filipino.fil.ts`, `Translations/Hebrew.he.ts`

A user running 2.0.1 in Czech reported that several interface strings appeared in Greek:
the main tabs, the Welcome screen, and parts of Daily and Statistics. The same words
were affected everywhere they occurred - `Statistics`, `Events`, `Notes`, `Bookmarks`,
`Color`, `Duration`, `Weight`, `Journal` - nine distinct source strings across 27
`<message>` entries in seven contexts, the ninth being `Graphs`.

**Not caused by the automatic-translation tooling.** `Translations/Czech.cz.ts` was added
to the repository on 2023-03-24 and already contained the same Greek in the same contexts
at that first commit, years before any of the `Tools/*.py` translation scripts existed.
Twenty-six of the twenty-seven translations are byte-identical to the translation carried
by `Greek.el.ts` for the same source string; the twenty-seventh, `Graphs`, is an older
spelling of the current Greek one. The Czech catalogue was evidently seeded from a copy of
the Greek catalogue and only partly translated over. Reverting to a pre-auto-translation
revision would therefore have reinstated the identical defect.

Re-running `Tools/translate_ts_properly.py` would not have repaired it either: that script
treats any non-empty `<translation>` body as already translated and skips it, so text that
is present but in the wrong language is invisible to it.

**Why it reached users.** All 27 entries are `type="unfinished"`, and `lrelease` includes
unfinished translations unless `-nounfinished` is given, which `oscar.pro` does not pass.
The Greek strings were therefore compiled into the shipped `Czech.cz.qm`. Suppressing
unfinished translations is *not* an available workaround here - every one of the 2981
active Czech messages is marked unfinished, so that flag would blank the whole catalogue.

A scan of all 31 catalogues for translations written in a script other than the target
language's turned up the same leak in Danish: `Notes` translated as `Σημειώσεις` (marked
finished, so it shipped) and two obsolete `Zombie` entries.

All 30 entries were corrected in place, leaving each `<translation>` element's attributes
and the surrounding XML formatting untouched.

### A second, unrelated defect found by the same scan: stray characters mid-word

Seven auto-translated strings in four catalogues contained one to three characters from a
completely unrelated script wedged into the middle of an otherwise correct word. These
were introduced by the batch translation in `Tools/translate_ts_properly.py`, not
inherited: the model emitted a homoglyph-like substitution partway through a token.

| Catalogue | Was | Now |
| --- | --- | --- |
| Afrikaans (x2) | `herst`+Cyrillic `ел`+`opsies` | `herstelopsies` |
| Afrikaans | `Kopieer Versl`+Cyrillic `аг`+`variëteit` | `Kopieer Verslagvariëteit` |
| Danish | `sessionska`+Cyrillic `нал`+`data` | `sessionskanaldata` |
| Filipino | `ka`+Hangul `안`+`kaanang` | sentence rewritten (see below) |
| Hebrew | `עד ש` + ARABIC TATWEEL + ` OSCAR` | `עד ש-OSCAR` |
| Hebrew | `—` + Hangul `덧` + `כתוב` | `— שכתוב` |

The Afrikaans and Danish repairs are exact: the stray characters stand in for specific
Latin letters, and the intended spelling is confirmed by other entries in the same file
(`herstelopsies` and `Herstelopsies` appear correctly elsewhere in Afrikaans, as does
`Nuwe Verslagvariëteit`; Danish uses `kanal`/`hændelseskanaler` throughout).

The Hebrew tatweel is an Arabic letter-elongation mark with no meaning in Hebrew. It was
dropped and the prefix joined with a hyphen, matching how the rest of the Hebrew catalogue
attaches a Hebrew prefix to a Latin-script word (`מ-OSCAR`, `ייבוא מ-OSCAR...`).

Two repairs are reconstructions rather than mechanical substitutions, because the stray
character destroyed the word it landed in, and **a native speaker should confirm them**:

- Hebrew `החלף — שכתוב על הפרופיל הקיים (מסוכן)` for "Replace - overwrite the existing
  profile (DANGEROUS)". The Korean syllable that had to be removed, `덧`, is the prefix
  "over-" in Korean `덧쓰기` (overwrite), so the model was evidently reaching for
  over + `כתוב` (write); `שכתוב` is the Hebrew for overwrite.
- Filipino "Sa kasamaang-palad, ang iyong %1 CPAP Device (Model %2) ay hindi isang
  modelong kayang mag-datos." The damaged word could not be recovered, so the sentence was
  restructured to put "unfortunately" at the front, which is the natural position for it.

All seven strings are `type="unfinished"`, so a translator working in Linguist will see
them flagged for review.

### `Tools/ts_check_scripts.py`

Neither defect is visible by eye across 62 catalogues, and neither is caught by lupdate,
lrelease or Qt Linguist - a Greek string in the Czech catalogue is perfectly well-formed
as far as the tooling is concerned. Both were found by an ad-hoc scan, which has been
kept as `Tools/ts_check_scripts.py`.

It flags any translation containing a character from a script the target language does not
use, and separates the two cases: a string where most letters are foreign is reported as
*wrong-language* (naming the script, not each letter), and one with only a few is reported
as *corrupted*, listing every offending character with its position and Unicode name.
Latin is allowed everywhere, because product names and abbreviations (OSCAR, CPAP, ResMed)
legitimately stay in Latin in every language; only the reverse is reported.

    python Tools/ts_check_scripts.py [translations_dir]

Exit status is 0 when clean and 1 when anything is reported, so it can gate a release.
Run it after `lupdate` and after any automatic-translation pass.

Two things it deliberately does not do. It does not guess at an unlisted language: a
language code missing from its `EXTRA_SCRIPTS` table is reported as skipped rather than
assumed to be Latin, since a new non-Latin language would otherwise be flagged from top to
bottom. And it treats script-neutral symbols as belonging to no language - without that,
Spanish `n.º 1` and the Japanese prolonged sound mark in `データ` produce roughly 1,100
false positives between them.

Checked against the pre-fix catalogues it reports exactly the 30 wrong-language and 7
corrupted strings described above; against the fixed tree, all 62 catalogues are clean.

### `Tools/translate_ts_properly.py` destroyed the DOCTYPE and every XML comment

Found while running `lupdate` over all 31 catalogues afterwards. The script read a `.ts`
file with ElementTree, edited the tree and wrote it back with `ElementTree.write()`. That
round trip cannot reproduce a Qt `.ts` file: it silently discards the `<!DOCTYPE TS>`
declaration and every XML comment, and re-indents the whole document in its own style
(two-space, `'` in the XML declaration, `line="35" />`).

The visible consequences were that 30 of the 31 catalogues had lost their DOCTYPE, and
that any change to a single string produced a whole-file diff - the reason the `lupdate`
run showed roughly 300,000 changed lines for what was a 113-string update. The one it had
not yet caused, but would have on its next run, was the loss of the translator attribution
comment at the top of `Ukrainska.uk.ts`; that is the only catalogue carrying a comment, and
`lupdate` itself strips it too, so it has to be restored after every `lupdate` run.

Both scripts now parse with ElementTree only to decide *what* to change, and splice the
result into the raw file text, replacing just the body of each `<translation>` element (or
of its first `<lengthvariant>`). Everything else - DOCTYPE, comments, attributes,
indentation, line endings - is left byte for byte as `lupdate` wrote it. `indent_xml()` and
`write_xml()` are gone. Before writing, the number of `<message>` blocks found in the text
is checked against the number in the parsed tree, and a mismatch raises rather than writing
to a guessed offset.

The splice lives in `Tools/ts_splice.py` so that the two callers share one copy - the
offset ordering, the count guard and the Qt-style escaping are all easy to get subtly
wrong, and `fix_translation_spacing.py` must not have to import the Anthropic SDK to reach
them. `translate_ts_properly.py` decodes the model's two-character `\n` before handing the
text over; `fix_translation_spacing.py` does not, because it is repairing text that is
already in the file.

`fix_translation_spacing.py` picked up one further guard while it was open: it now skips a
`<translation>` that has child elements. Its own text in that case is only the whitespace
around the `<lengthvariant>` children, and the old code would have rewritten that
whitespace had it ever met a translation marked both `type="unfinished"` and
`variants="yes"`. No catalogue currently contains one.

## 2026-09-12 - session_summaries.ahi disagreed with its own event counts and the Daily page (#285)

A SQL report over `session_summaries` showed `ahi` below the value obtained by dividing
the row's own event-count columns by its hours, and below what the Daily page shows for
the same night. One ResMed session had 6 hypopneas in 8.07 h: Daily page and count/hours
both give 0.74, the stored `ahi` was 0.68.

`Session::StoreSummaryToDatabase()` preferred `m_wavg[CPAP_AHI]` whenever the session had
that channel, falling back to count/hours only for summary-only sessions. The comment
described the cached value as "device-reported", but no loader produces a `CPAP_AHI`
channel: it is the rolling 60-minute AHI *graph* built by `calcAHIGraph()`. The average of
that graph is not events per hour. Each event contributes to the rolling window for one
hour after it occurs, or for the rest of the session if less than an hour remains, so
events in the last hour are under-weighted and the graph average is systematically below
count/hours. Replaying `calcAHIGraph()`'s loop over the stored hypopnea times of the
example session reproduces the stored 0.6804 exactly (its last two events fall 43 min
before the session end). `rdi` had the same defect and, because only the PRS1 loader gets
a `CPAP_RDI` graph, was stored as 0 for every other device.

`StoreSummaryToDatabase()` now derives `ahi`, `rdi`, `oahi` and `cahi` from event counts
divided by `hours()` - mask-on time when slices exist, the full span otherwise - which is
the denominator `Day::calcAHI()` uses for the Daily page and the one 1.7.1's per-session
CSV export used (`count(AllAhiChannels) / sess->hours()`). It is also the `mask_on_hours`
column, so the stored indices now agree with the `by Session` system report's
count-based formulas. Previously `oahi`/`cahi` used `hoursUsed` (full span); they follow
the same denominator now so OAHI + CAHI == AHI still holds per row.

Existing rows are repaired by the v17 -> v18 migration, which now recomputes `ahi`,
`rdi`, `oahi` and `cahi` for every `session_summaries` row as the sum of
`session_channels.cph` over each channel group, in two SQL UPDATEs (under a second for
56,000 rows on the test database), after first filling `all_apnea_count` from
`session_channels`. `cph` is `count / hours()` kept as a REAL, so the sum is exactly the
value the fixed `StoreSummaryToDatabase()` produces. The first version of the backfill
divided the integer count columns by `mask_on_hours` instead; that is wrong for ResMed
summary-only sessions, whose counts are fractional (STR index x hours, e.g. 5.94
hypopneas) and are truncated by the INTEGER columns, so it would have stored 5/6.6 =
0.76 where the Daily page shows 0.9. It was folded into the existing v18 step rather
than a new schema version because v18 had only reached a few testers; databases already
at v18 do not re-run it, so those testers need *Rebuild CPAP Data* (or a re-import) to
correct their historical rows.

## 2026-09-12 - daily_summaries not refreshed on import for BMC/G3X/Resvent, nor after a machine purge (#286)

Found while cross-checking #285. For one BMC profile, 27 single-session days had
`daily_summaries` rows (`mask_on_hours`, `ahi`) that no longer matched the sessions or the
Daily page. The rows were timestamped the evening before a Rebuild CPAP Data that re-stored
every session with different mask-on slices, and nothing had recomputed them since.

Three things combined:

- `bmc_loader.cpp` (whose `BmcLoaderTask` also serves `bmcg3x_loader.cpp`) and
  `resvent_loader.cpp` add sessions with `mach->AddSession()` directly. They never call
  `MachineLoader::finishAddingSessions()`, which is where every other loader's import runs
  `Profile::calculateDailySummaries()`, and they do not use `ImportContext`, whose
  `Commit()` recomputes the imported days. `MainWindow::importCPAP()` had no recompute of
  its own, so for these loaders nothing refreshed `daily_summaries` at import time.
- `MainWindow::purgeMachine()`, which Rebuild uses, deleted the sessions but left the
  machine's `daily_summaries` rows in place.
- The load-time reconcile added for #239 only fills *missing* days, so a stale existing row
  never self-healed. New BMC days were therefore filled in on the next launch, but any day
  that was re-imported (Rebuild, or BMC's routine re-import of the last day on the card)
  kept the row computed from the earlier data.

Fix: `MachineLoader` now records whether `finishAddingSessions()` ran during the current
import (`dailySummariesCalculated()`, reset by `importCPAP()` before `Open()`), and
`importCPAP()` runs `calculateDailySummaries()` itself, inside the import transaction, when
sessions were imported and the loader did not. `purgeMachine()` now invalidates the purged
machine's date range in `daily_summaries` and recomputes what the remaining machines still
cover. No loader code was changed.

Two other things turned up in the same cross-check. The first is fixed as #287 below; the
second is left alone:

- ResMed summary-only sessions carry fractional event counts (STR index x hours, e.g. 5.94
  hypopneas). `ahi` is computed from the float counts and is right; the INTEGER count columns
  in `daily_summaries`, `session_summaries` and `session_channels` truncated them (#287).
  `session_channels.cph` (REAL) is the exact rate - which is why the #285 backfill sums
  `cph` rather than dividing the count columns.
- `Session::LoadFromDatabase()` restores those counts as `qRound(cph * hours)`, so after a
  reload the Daily page shows e.g. 1.81 where the import-time value was 1.8. At most half
  an event; not worth a fix.

## 2026-09-12 - Fractional event counts truncated, not rounded, when stored (#287)

ResMed summary-only sessions get their event counts as STR index x hours
(`resmed_loader.cpp`, `setCount(CPAP_Hypopnea, R.hi * sess->hours())`), so `m_cnt` holds
values like 5.94. Commit `23d99481` (2026-02-02) made `LoadFromDatabase()` rebuild those
counts as `qRound(cph * hours)`, but the three places that write them never got the same
treatment and converted float to int by truncation: `session_channels.count`
(`session.cpp`, `channel.count = m_cnt.value(id, 0)`), the `session_summaries` count
fields (`StoreSummaryToDatabase()`), and the `daily_summaries` count fields
(`DailySummaryRepository::calculateFromDay()`, `static_cast<int>`). The database therefore
held the floor while the app showed the rounded value: in the test database all 331
decisive summary-only ResMed rows (fraction >= .5) stored the floor - 5.81 -> 5,
16.71 -> 16, 0.56 -> 0 - and SQL sums over the count columns understated those days by up
to one event per channel.

All three sites now use `qRound()`. Existing rows are not rewritten; `session_channels.cph`
is unaffected and remains the exact rate.

## 2026-09-13 - Session::count() truncated fractional counts when summing the AHI group (#288)

Found by an external review of the four commits above. `Session::count()` declared its
accumulator as `int sum = 0;` (unchanged since 2021), and the channel-group path added
for the CH/OH split (`bede825f`) does `sum += count(group->at(i))`, so each fractional
per-channel count was truncated as it was added: `count(AllAhiChannels)` returned 5 for a
ResMed summary-only session with 5.94 hypopneas. `Day::count()` uses an `EventDataType`
accumulator, so the Daily page and `daily_summaries` were unaffected, but the #285 change
to `StoreSummaryToDatabase()` divides `count(AllAhiChannels)` by `hours()`, so the next
store of such a session would have written 5/6.6 = 0.76 where the Daily page and the
v17 -> v18 backfill (sum of `session_channels.cph`) both give 0.9. `cph()` and `rdi` go
through the same `count()`. No row in the test database shows it yet: every summary-only
session there was stored before `bede825f`.

The accumulator is now `EventDataType`. The event-list path stores the same `sum` into
`m_cnt`, which is already an `EventDataType` hash, so nothing else changes.

## 2026-09-18 - Prisma LINE config parsing: junk machines, miniz leak, unchecked extracts (#294)

Found while reviewing !43. `PrismaLoader::PeekInfoFromPrismaLineConfig()` initialised its
result from `newInfo()` (type already `MT_CPAP`) and returned that same object when
`config.pcfg` could not be opened or was not a valid zip, so `Open()`'s
`info.type == MT_UNKNOWN` guard never fired for a LINE card. A corrupt or truncated
`config.pcfg` therefore produced `serial=""`, `model="Unknown Model"`, and `Open()` went on
to `CreateMachineFromInfo()` -> `SaveToDatabase()`, which only rejects a record when serial
*and* model are empty - leaving a Prisma machine row with an empty serial in `machines`.
The SMART branch of `PeekInfoFromConfig()` already returned `MachineInfo()` on failure.

Two more problems in the same function: `mz_zip_reader_end()` was never called after
`mz_zip_reader_init_mem()`, leaking the reader's heap state on every call; and the result
of `mz_zip_reader_extract_file_to_heap()` was not NULL-checked, so a zip without
`mnt/flash/conf/device.xml` built a `QByteArray` from a null pointer and an uninitialised
size, then parsed an empty document without any diagnostic.

Every failure path (open, zip init, missing `device.xml`, invalid XML, missing
`DeviceSerialNumber`) now logs a warning and returns `MachineInfo()`, and the reader is
ended as soon as the member has been extracted.

Two related defects fixed at the same time:

- `PeekInfo()` passed `<card>/config.pscfg` into `PeekInfoFromConfig()`, which appends the
  config filename itself, so it looked for `<card>/config.pscfg/config.pscfg` and always
  returned an empty `MachineInfo`. The "CPAP Data Located" prompt therefore never showed a
  Prisma model/serial, and the "different SD card" warning could never trigger for Prisma.
  It now passes the card root.
- `Open()`'s `therapy.pdat` loop had the same unchecked extract: a session with only an
  event file or only a signal file (`eventFiles[sid]` / `signalFiles[sid]` defaulting to an
  empty name) or a member that fails to extract produced the same null-pointer
  `QByteArray`. Missing or unextractable members now yield an empty buffer, which
  `PrismaImport::run()` already handles, matching the directory-based `ImportDataDir()`.

## 2026-09-22 - Somnopose imports stored no event data; graphs showed "Plots Disabled" (#296)

After importing a Somnopose CSV, the Inclination and Orientation graphs showed "Plots
Disabled", while OSCAR 1.7.1 plotted them. The session had `session_channels` rows but no
`event_lists` rows.

`Machine::SaveToDatabase()` refused to create a machine record when serial *and* model were
both empty. The Somnopose `model=`/`serial=` headers are optional, and the loader copies
them over `newInfo()`'s defaults even when absent, so a typical CSV yields a machine with
neither. The loader's `mach->Save()` therefore skipped every session. `Profile::StoreMachines()`
then created the machine row (it has no such guard), and the session summary was written
when the profile closed, but by then the event lists had been released, so no event data
was ever stored.

The guard now applies only to machines that are not single-instance: oximetry, position,
sleep-stage and journal machines (the types `Profile::CreateMachine()` treats as one per
loader) may be saved with empty serial and model, identified by (serial "", loader,
profile). CPAP machines keep the guard against junk rows from unidentified cards (#294).
A loader name is now also required.

Existing Somnopose data imported by the affected build has no event data and must be
purged and re-imported (re-importing alone skips the already-present session).

## 2026-09-22 - Machine identity changes were never written back to the database (!43)

Review follow-up to the contributed prisma20A support. `Machine::setInfo()` only ever
updated the in-memory `MachineInfo`, so anything a loader learned after a machine's record
was first written was discarded at shutdown and re-read stale on the next launch: a model
name added to a loader's tested-models table (the prisma20A case), a corrected series, and
the data version — the last of which made `Profile::DataFormatError()`'s "needs upgrade"
prompt reappear on every launch even after the user had upgraded. Nothing else covers it:
`ImportContext::CreateMachineFromInfo()` and `Profile::storeMachinesToDatabase()` both skip
machines that already have a database id, and `Machine::SaveToDatabase()`'s existing-record
branch is only reached before `m_database_id` is set.

The contributed fix updated the model only when the stored value was empty or contained the
literal "Unknown", which never matched other loaders' placeholders - ResMed writes
`"Resmed ???"` (`resmed_loader.cpp:68`) - and could not correct a stored model that was
simply wrong, such as the Lumis 150 misidentified as an S9. It also duplicated, with
different rules, the identity-update logic already in `SaveToDatabase()`.

Both sites now share `applyIdentityTo()`, which overwrites brand, model, model number,
serial and series whenever the incoming value is non-empty and differs, plus machine id and
data version when those are non-zero and differ. Non-empty-wins means a loader that supplies
nothing for a column leaves the stored value alone; dropping the "Unknown" test means any
corrected name is persisted whatever the old one said. `setInfo()` compares the incoming
`MachineInfo` against the previous one first, so the common case - re-importing a device
whose identity has not changed - costs no database round trip.

Also in the same review: the Prisma loader recorded the device firmware in
`MachineInfo::series`. `series` is a lookup key - it selects the device pixmap
(`Machine::getPixmap()`) and is matched against in the SD-card warnings
(`welcome.cpp:58`) - so a version string there would rule out ever keying a Prisma icon off
it. Firmware now goes to `info.properties["firmware"]`, spelled as in
`bmcg3x_loader.cpp:52`, and joins `FWVersion` with `FWRevision` so it reads `5.07.0002` as
the vendor's prismaTS report shows it. Note that loader-set properties are currently not
persisted at all: `SaveToDatabase()` writes `{"capabilities":N}` over the column for a new
record and does not touch it for an existing one, so the value lives only in memory and the
debug log. Making properties persist is a separate change.

The speculative `"0x0a"`/`"0x0A"` entries were dropped from `s_PrismaTestedModels`: LINE
devices report `DeviceType` as a decimal string, and the hex ids belong to the Firefly
platform's JSON `devid`, so those entries could never match.

## 2026-09-22 - New profile creation hung OSCAR in an infinite date loop (#297)

Clicking Finish in the new-profile wizard left OSCAR unresponsive with one core pinned.
The debug log stopped after `DoctorInfoRepository: Updated doctor_info record id <n>` and
never reached `Statistics::GenerateHTML: entered`, which placed the hang between the end of
`Profile::saveExtendedDataToDatabase()` and the first line of `Statistics::GenerateHTML()`.
The only computation in that window is the `Statistics` constructor, which calls
`anyMechanismDays(p_profile->FirstDay(MT_CPAP), p_profile->LastDay(MT_CPAP))`.

A brand-new profile has no CPAP days, so both dates come back invalid. `mechanismDays()`
iterates `for (QDate date = start; date <= end; date = date.addDays(1))`, and
`QDate().addDays(1)` is itself invalid: every invalid QDate carries julian day 0, so
`date <= end` stays true and `date` never advances. The loop spins forever - one thread at
100%, the GUI thread never returning to the event loop, hence "not responding" rather than a
crash. `NewProfile` calls `MainWindow::GenerateStatistics()` on Finish, so every new profile
hit it; so would any profile whose CPAP days had all been purged.

Introduced with the OAHI/CAHI capability gating (#261, `46ac5bcd`) - `mechanismDays()` was
new there and is the only one of the statistics day loops not already behind a
`FirstDay()`/`LastDay()` validity check.

`mechanismDays()` now returns immediately when either date is invalid. The same unguarded
pattern in `Statistics::UpdateRecordsBox()` was guarded at the same time: its loops sit
behind `if (cpap)`, which is satisfied by a device record that has no days left, so a purged
or never-imported device would hang there the same way. With the guard, an empty profile
renders the normal "no data" statistics page - `GenerateCPAPUsage()` already returns an empty
string when no device has days, and `GenerateHTML()` turns that into `htmlNoData()`.

## 2026-09-24 - Export Journal hung on a profile with no days (#299)

File > Export Journal on a profile with no days at all spun forever with one core pinned,
even when the save dialog was cancelled. `Journal::BackupJournal()` walked
`FirstDay(MT_JOURNAL)`..`LastDay(MT_JOURNAL)` with a `do ... while (date <= last)` loop;
with no days both dates are invalid, `QDate().addDays(1)` stays invalid and invalid dates
compare equal, so the loop never ended - the same defect as #297. A profile with days but
no journal entries was not affected, because `FirstDay(MT_JOURNAL)` then falls back to the
(valid) last day. Cancelling did not help because the caller passed the empty filename
straight to `BackupJournal()`, which only looks at the filename after the loop.

The loop is now a `while (haveRange && date < last)`, skipped when either date is invalid,
so an empty profile exports an empty journal. The change also drops the old loop's extra
pass past `last`. `MainWindow::on_actionExport_Journal_triggered()` now returns when the
save dialog is cancelled. The same unguarded pattern in `MainWindow::FreeSessions()` and
`DailySummaryRepository::calculateRange()` (neither currently called) was guarded as well.

Found by code reading during an effort-level comparison; not reproduced at runtime.

---

## 2026-09-29 - Events-per-hour divided by zero for sessions with no MaskOn time (#290)

**Files:** `oscar/SleepLib/session.cpp`, `oscar/SleepLib/day.cpp`,
`oscar/Graphs/gAHIChart.cpp`, `oscar/Graphs/gSummaryChart.cpp`, `oscar/reports.cpp`,
`oscar/welcome.cpp`, `oscar/daily.cpp`, `oscar/exports/exportcsv.cpp`,
`oscar/SleepLib/loader_plugins/sefam_loader.cpp`

`Session::cph()`, `Session::sph()`, `Day::cph()` and `Day::sph()` divided by `hours()` with
no check. `hours()` is zero for a session whose slice list holds no `MaskOn` slice (and for a
day made only of such sessions), so `UpdateSummaries()` cached `0/0 = NaN` or `inf` in
`m_cph` and it was written to `session_channels.cph`. All four now return 0 when
`hours() <= 0`, matching the guards already in `Day::calcAHI()` and the session-summary AHI.

Zero-hour sessions were already reachable: the PRS1 loader keeps sessions whose slices are
all MaskOff. A day made only of such sessions also reached unguarded divisions by day hours
elsewhere. The Overview AHI chart (`gAHIChart`) now skips the day, and the per-channel
Overview charts (`gSummaryChart`, `ST_CPH`/`ST_SPH`) omit the slice. Either way the day
stays out of the chart's median/average instead of adding NaN, or inf, which would set
the Y-axis peak to infinity. The daily print report, the Welcome page AHI, the Daily "Time over leak redline"
row and the per-session AHI in the CSV export now show 0.

With the guards in place the SEFAM loader no longer skips a session in which the blower
never ran (2026-09-13 entry): `addMaskSlices()` gives it only MaskOff slices, so it is
kept with zero usage, as the vendor software shows it.

---

## 2026-10-28 - Layout dialog buttons used their own tooltip style and the graph title font (#355)

**Files:** `oscar/saveGraphLayoutSettings.cpp`

The graph Layout dialog's buttons carried a `QToolTip` rule in their style sheet (bright
yellow, black border, 14px font), so their tooltips looked unlike every other standard
tooltip, and `newBtnRtn()` set the button text to the graph title font (`mediumfont`). Both
are removed: the tooltips now come from the platform style and the button text uses the
dialog's application font. The button colors (enabled/disabled) are unchanged.

Standard tooltips keep the platform background (light gray under the Windows 11 style, pale
yellow under Fusion); the info blocks OSCAR paints on the graphs (`gToolTip::paint`) keep
their own yellow on all platforms. Raised in MR !60.

---

## 2026-10-29 - Build fails with NO_CHECKUPDATES defined (#359)

**Files:** `oscar/checkupdates.cpp`, `oscar/SleepLib/appsettings.h`

Uncommenting `DEFINES += NO_CHECKUPDATES` in `oscar.pro` broke the build in two places:
`CheckUpdates::checkForUpdates()` called `AppSetting->allowEarlyUpdates()`, and
`ProfileImporter::migrateAppSettings()` named `STR_GEN_SkippedReleaseVersion`,
`STR_GEN_SkippedTestVersion` and `STR_GEN_UpdatesLastChecked` in its skip list. All of these
are compiled out by the define. The `allowEarlyUpdates()` call is now inside
`#ifndef NO_CHECKUPDATES`, and the update-check key-name constants are always defined, so a
1.x migration still skips those keys in either build. Verified by compiling every file that
uses the update-check settings with the define set.

---

## 2026-11-03 - A QSKIP in initTestCase() silently skipped later test classes (#356)

**Files:** `oscar/tests/eventstabtests.cpp`, `oscar/tests/steadybreathingsettingstests.cpp`,
`oscar/tests/AutoTest.h`

All test classes run in one process (`AutoTest::run()`). A `QSKIP` in `initTestCase()` leaves
QtTest's skip state set, so every class that ran after it in the same process ran nothing
and reported `0 passed, 0 failed`. The run still exited 0. `EventsTabTests` always skipped
this way (pending #332), and `SteadyBreathingSettingsTests` did the same in builds without
`STEADY_BREATHING`. Both now set nothing up in `initTestCase()` and skip each test
instead: `EventsTabTests` in `init()` (and `cleanup()` returns early), `SteadyBreathingSettingsTests`
in each test function. `AutoTest.h` notes the rule. Verified on Windows with each class's
results in its own file: all 23 classes run, 0 failures, and `EventsTabTests` reports 3 skips.

---

## 2026-11-03 - PortableModeTests::testDataFolderSetting failed on Linux and macOS (#357)

**Files:** `oscar/tests/portablemodetests.cpp`

The test expected `..\OSCAR Portable Data` and `E:\My Data` to come back with forward
slashes. `dataFolderSetting()` uses `QDir::fromNativeSeparators()`, which converts `\` only
on Windows; elsewhere `\` is a legal file-name character, so the value is unchanged. That
behaviour is correct, and the marker file ships only in the Windows portable ZIP, so the code
is unchanged. The backslash cases are now Windows-only, and Linux/macOS check forward-slash
paths and that a backslash is kept. The failure was hidden by #356.

---

## 2026-11-03 - Preferences save leaked the graph fonts; graph tooltips kept the old font (#358)

**Files:** `oscar/Graphs/gGraph.cpp`, `oscar/Graphs/gGraph.h`, `oscar/preferencesdialog.cpp`

`PreferencesDialog::Save()` replaced `defaultfont`, `mediumfont` and `bigfont` with new
`QFont` objects on every save and never deleted the old ones. `gToolTip` holds the pointer
it saw at construction (`m_font = defaultfont`), so after a graph-font change the graph
popups kept drawing in the old font until the graph views were re-created. Save also dropped
the `AnyStyle` style hint set at startup. A new `ApplyGraphFontPreferences()` assigns the
fonts in place from the `Fonts_*` preferences; `InitGraphGlobals()` and `Save()` both use it,
so held pointers stay valid and follow the change.

## 2026-11-06 - Windows: nightly builds lacked Bluetooth; unit tests did not build with MSVC (#374)

**Files:** `Building/Windows/nightly-build.bat`, `buildall-msvc.bat`, `oscar/tests/prs1tests.cpp`,
`prs1tests.h`, `csvoximetrytests.cpp`, `oscar/daily.h`, `oscar/SleepLib/event.h`, `importcontext.h`,
`machine_loader.h`, `session.h`, `loader_plugins/prisma_loader.h`, `prismavent_loader.h`,
`prs1_loader.h`, `vrem_loader.h`; removed `Building/Windows/buildall-515.bat`, `deploy-515.bat`

`nightly-build.bat` still called the MinGW `buildall-qt6.bat`, so nightly builds had no Bluetooth;
it now calls `buildall-msvc.bat`, which defaults to Qt 6.12.0.

The unit tests had two MSVC-only failures. `"\xFEFF"` in a `QStringLiteral` is a compile error
(C7744), so it is now `"\uFEFF"`. Six headers used `#define private public` and
`#define protected public` under `UNITTEST_MODE`, which GCC and Clang tolerate because their name
mangling ignores access level. MSVC's includes it, so every library or project symbol seen through
the macros got a different name and the link failed with hundreds of LNK2001 errors. The macros are
gone. The classes the tests reach into declare `friend class <test class>` under `UNITTEST_MODE`,
and the PRS1 test helpers became private static members of `PRS1Tests` so that those declarations
cover them.

Also for MSVC: linker stack set to 2 MB, matching MinGW (MSVC's default is 1 MB); `getCompilerVersion()` reports
MSVC, whose builds had no "Compiler:" line; GCC-only flags no longer reach `cl` in the `crash` and `memdebug`
configs (`memdebug` failed with D8021). Removed `WINVER=0x0501`, which targeted Windows XP, and `-ldbghelp`; nothing
used them. The installer now removes the MinGW runtime DLLs left by earlier installs and requires Windows 10 1809.

## 2026-11-07 - S.Box: sessions with no data folder on the card were missing (GitLab #373)

**Files:** `oscar/SleepLib/loader_plugins/sefam_loader.cpp`, `sefam_loader.h`, `sefamDataParsing.cpp`,
`sefamDataParsing.h`, `oscar/tests/sefamtests.cpp`, `sefamtests.h` (new), `oscar/oscar.pro`,
`Notes/Formats/Sefam/SEFAM_SBOX_CARD_ANALYSIS.md`

**Symptom:** The first of two sessions in a night didn't appear in OSCAR, though Sefam Analyze showed it.
Purging the day and importing again gave the same result.

**Root cause:** The card has no usable data for that session: `DATA_256` was absent from a copy of the card, and
the import log reported `"missing or empty .INI"` for it. The session exists only in the `.RAM` session archive,
which is where Sefam Analyze gets it. Why the data is missing is not known; a card fault is one possibility.

**Fix:** After reading the session folders, an S.Box import now adds archive sessions that start within the card's
date range and have no existing session within 10 s. Each gets its settings, events and one-minute pressure and
total leak, with no flow. Decoding this needed the block's BCD start time (words 1 to 6) and per-minute leak (byte 1).

**Non-obvious:**
- These are deliberately not summary-only sessions. `Day::summaryOnly()` is true if any one session on a day is,
  which would downgrade a recorded session sharing the day. Sefam Analyze also shows both kinds as one night.
- Selection uses start times, not the existing minute-count match, which stops at the first session it cannot
  place and would then report every older block as having no folder.
- Older archive sessions, 957 on this card, are not imported: some may already exist from another card's import,
  and matching them against those has not been designed.

## 2026-11-07 - Purge Range of Days: crash partway through the range on macOS (GitLab #375)

**Files:** `oscar/mainwindow.cpp` (`on_actionPurgeRangeOfDays_triggered()`), `oscar/daily.cpp`, `oscar/daily.h`

**Symptom:** Data > Advanced > Purge Range of Days crashed OSCAR, usually, on macOS 26. After a restart the first
days of the range were gone and the rest remained. Purging one day at a time always worked.

**Root cause:** The range loop destroys sessions and runs the event loop between days, for the progress dialog and
Cancel. Daily is not reloaded until the loop ends, so if the viewed day is in the range, `SessionBar` and the graph
layers still refer to its destroyed sessions, and a repaint during the loop reads them. The single-day purge has no
event loop between destroying sessions and queuing the reload, so it is not exposed.

A repaint is likely once the progress dialog takes activation: `QWidget::event()` calls `update()` on every visible
child on `WindowDeactivate` if the palette's Active and Inactive groups differ. Which platforms that applies to, and
whether it explains the crash always following the third day, was not verified. No crash log was available.

**Fix:** New `Daily::releaseDayData()` clears the session bar and the graph views' day before the loop. The page is
reloaded at the end as before, and now also on the "no data found" path, which previously needed no reload.

**Non-obvious:**
- Overview does not need the same treatment. `gSummaryChart::daylist` keeps the purged `Day` objects, but
  `Profile::unlinkDay()` does not delete them, and purged sessions have been removed from them.
- The crash was not reproduced and the fix was not run on macOS. Confirmation needs a macOS run.

## 2026-11-09 - Build fails with Qt 6.5-6.7: setColorScheme() needs Qt 6.8 (GitLab #378)

**Files:** `oscar/main.cpp`, `oscar/profileselector.cpp` (comment only)

**Symptom:** Building with Qt 6.5, 6.6 or 6.7 stops with an error in `main.cpp`: `QStyleHints` has no member
`setColorScheme`.

**Root cause:** The call that forces the Light colour scheme was guarded with `QT_VERSION_CHECK(6, 5, 0)`. Qt 6.5
added only the read-only `colorScheme()`; `setColorScheme()` and `unsetColorScheme()` arrived in Qt 6.8 (listed
under "New in Qt 6.8" in the Qt documentation).

**Fix:** The `setColorScheme()` call has its own Qt 6.8 guard. `ToolTipColors::captureSystemScheme()`, which only
reads `colorScheme()`, keeps the 6.5 guard.

**Non-obvious:**
- Builds on Qt 6.5-6.7 now follow the system scheme instead of forcing Light, as builds on Qt before 6.5 already
  did. In system dark mode those builds show OSCAR's light-only pages with dark widgets.
- Not compiled against Qt 6.5-6.7 here (none installed); the Qt 6.12 build is unchanged.

## 2026-11-10 - Purge selected day: Daily could repaint destroyed sessions (GitLab #375)

**Files:** `oscar/mainwindow.cpp` (`MainWindow::purgeDay()`)

**Symptom:** None reported. Found while checking the progress dialogs added to the purges in `c0c0012f`.

**Root cause:** The single-day purge now opens a progress dialog. As with the range purge (#375), the activation
change can repaint the main window. The repaint can come after the sessions are destroyed and before Daily's queued
reload runs, and Daily still pointed at those sessions.

**Fix:** `purgeDay()` calls `Daily::releaseDayData()` after `Unload()`, and reloads the page when nothing was purged.

**Non-obvious:**
- The reporter's logs for #375 confirm the range case: in all three crashes, the viewed day was the first day of the
  range and the log stopped after three purged days. All three range purges that completed had the viewed day outside
  the range or at its end. All the logs were from 2.1.1, which predates the range fix.
- The oximetry purge does not need this: the session bar and the graph layers checked hold only CPAP sessions.

## 2026-11-12 - Opening a profile: generic CPAP picture shown briefly at the end (GitLab #385)

**Files:** `oscar/SleepLib/machine.cpp` (`Machine::Load()`), `oscar/SleepLib/progressdialog.h`

**Symptom:** While a profile opened, the progress window showed the CPAP device's picture, then for a moment at the
end the generic CPAP picture.

**Root cause:** `Machine::Load()` sets the progress window's picture for every device. A device whose loader has no
picture for its series (an oximeter, for example) gets the generic one from `MachineLoader::getPixmap()`, and it
loads after the CPAP device.

**Fix:** `Machine::Load()` uses the generic picture only when the window shows no picture yet
(`ProgressDialog::hasPixmap()`).

**Non-obvious:**
- The Journal device has no loader, so it never set a picture; only devices with a loader but no series picture did.
- Checked by reading the code; the window closes too quickly to capture.

## 2026-11-16 - Classic graphs in dark mode: right-click menu white on near-white

**Files:** `oscar/Graphs/gGraphView.cpp` (`gGraphView::showGraphMenu()`)

**Symptom:** In Classic mode with dark mode on, the graphs' right-click menu and its sub-menus showed white text on
a near-white background.

**Root cause:** The Classic menu's style sheet, set once in the constructor, fixed a light grey background and named
no text colour, so the text took the dark palette's white.

**Fix:** The menu's style sheet is set each time it is shown. Classic in dark mode uses the theme colours the Modern
menu already used; Classic in light mode keeps its grey menu.

**Non-obvious:**
- The sub-menus (Y-Axis, Plots, overlays, Dotted Lines) and their check boxes inherit the menu's style sheet, so they
  were affected and are fixed the same way.
- In the same commit, alternate rows in dark mode take one theme colour (`Theme::Role::RowTint`): the Statistics
  report's tinted rows (were a muddy grey-green) and Daily's Events and Bookmarks lists (were the Windows accent's
  darkest shade, from the desktop palette's `AlternateBase`).

## 2026-11-16 - Screenshot: the version line at the top was always light

**Files:** `oscar/mainwindow.cpp` (`MainWindow::DelayedScreenshot()`)

**Symptom:** A screenshot (F12) replaces the window's title bar with a line giving the OSCAR version. In dark mode
that line was still black text on white, above a dark window.

**Root cause:** The line's background and text colours were fixed (`Qt::white`, `Qt::black`).

**Fix:** The line takes the theme's page and text colours (`Theme::Role::Page`, `Theme::Role::Ink`).

**Non-obvious:**
- It applies to every screenshot, on every page, in Modern and in Classic.

## 2026-11-16 - View Daily (F5) and View Overview (F6) did nothing (GitLab #394)

**Files:** `oscar/mainwindow.cpp` (`MainWindow::on_actionView_Daily_triggered()`,
`MainWindow::on_actionView_Overview_triggered()`), `oscar/mainwindow.h`, `oscar/mainwindow.ui`

**Symptom:** View > View Daily (F5) and View > View Overview (F6) no longer changed the page, from the menu or from
the shortcut. View > View Statistics (F4) still worked. All three worked in 2.1.1.

**Root cause:** The form connected the three actions to the Navigation panel's buttons (`dailyButton`,
`overviewButton`, `statisticsButton`). When that panel was removed from the right sidebar, the buttons went and the
connections stayed in `mainwindow.ui`; `uic` drops a connection whose receiver does not exist, so nothing was
connected. Statistics kept working only because it also had a slot connected by name.

**Fix:** Daily and Overview have slots connected by name that select their page (when the page exists and its tab
is enabled). The three stale connections are removed from the form.

**Non-obvious:**
- `uic` reports a connection to a missing widget as a warning, not an error, so the build stayed clean.
- Checked the form's remaining connection (`action_Exit`): its receiver exists.

## 2026-11-16 - macOS crash on exit after renaming the open profile (GitLab #395)

**Files:** `oscar/newprofile.cpp` (`NewProfile::on_nextButton_clicked()`)

**Symptom:** On macOS, renaming the profile that is open (Profile tab > Edit Profile, change the name, Finish)
brought up Apple's crash report for OSCAR. The rename was saved and the restarted OSCAR opened the profile under
its new name; only the instance that was closing crashed (`EXC_BAD_ACCESS` at address 0 in
`QSqlQuery::QSqlQuery()`, called from `DatabaseManager::close()` under `exit()`).

**Root cause:** After `RestartApplication()` the rename path called `::exit(0)`. That runs the static destructors
straight away, without returning to `main()`, so `main()`'s explicit `DatabaseManager::instance().close()` never
ran. The singleton's destructor then found the database still open and ran `PRAGMA optimize` through Qt SQL,
whose own statics had already been destroyed.

**Fix:** The rename path no longer calls `::exit()`. It asks for the quit with `QApplication::exit(0)`, rejects
the dialog and returns, so OSCAR leaves through `main()` like the other restarts (Preferences, Change Language).

**Non-obvious:**
- `main()` already documents this crash for Linux (the comment above its `DatabaseManager::instance().close()`);
  `::exit()` with the database open bypasses that protection on any platform.
- `RestartApplication()` quits only when it could start the new instance. The rename path asks again, so OSCAR
  still closes when it could not, as it did before (the user has been told to restart by hand).
- The dialog is rejected, not accepted, so `ProfileSelector::on_buttonEditProfile_clicked()` skips its row update
  for a profile that has just been closed.
- The remaining `::exit()` calls (`main.cpp` usage text, `preferences.cpp` SleepyHead check) were not examined
  for whether the database can be open when they run.
- Not reproduced: the crash needs macOS. On Windows the rename and restart work with the fix; a Mac build has
  not been tested.

## 2026-11-16 - Window kept the closed profile's menus, links and "Open" mark

**Files:** `oscar/mainwindow.cpp` (`CloseProfile()`, new `resetNoProfileUi()`, `OpenProfile()`),
`oscar/profileselector.cpp` (`updateProfileHighlight()`)

**Symptom:** Found while adding Close Profile to the profile list's right-click menu. A profile could already be
closed without another one opening (New Profile then Cancel; Destroy of the open profile; an open attempt stopped
at the lockfile prompt or by a data-format error). Afterwards the list could still show the "Open" tag, and the
Rebuild/Purge device menus, the Statistics page and the Records and Bookmarks panels still held the closed
profile's entries.

**Root cause:** `CloseProfile()` deleted the pages and cleared `p_profile` but left everything else as it was.
The device-menu handlers call `p_profile->GetMachines()` and the Records/Bookmarks/Statistics links call
`daily->LoadDate()` or `overview->setRange()` with no null check. `SelectProfile()` marks the row as open before
the profile has opened, and the paths that then give up did not clear the mark.

**Fix:** `CloseProfile()` ends with `resetNoProfileUi()`: empties the two device menus, the Statistics page and
both sidebar panels, disables the Statistics tab and clears the "Open" mark. `OpenProfile()` clears the mark (or
calls the reset) where it gives up after `SelectProfile()`. The handlers involved now return when no profile is open.

**Non-obvious:**
- `updateProfileHighlight("")` used to mark a row that has no name (a cancelled import can leave one) as open;
  an empty name now only clears.
- `QTabWidget::setCurrentWidget()` selects a disabled tab, so View > Statistics now checks the tab is enabled,
  as View > Daily and View > Overview do.
- The crashes were found by reading the code, not reproduced.
- Not examined: dialogs opened from the menus with no profile open (Backup, Share, Export, Journal notes). That
  state already existed at startup when no profile opens automatically.

## 2026-11-16 - Disabled Statistics tab shown while no profile is open

**Files:** `oscar/mainwindow.cpp` (`SetupGUI()`, `OpenProfile()`, `resetNoProfileUi()`,
`on_action_CycleTabs_triggered()`)

**Symptom:** With no profile open the tab bar showed Profile and a greyed-out Statistics tab. Ctrl+Tab could
select the disabled Statistics page.

**Root cause:** Statistics is the only page built into `mainwindow.ui`, so its tab exists from startup; Welcome,
Daily and Overview are created when a profile opens. It was disabled but left in the tab bar. Ctrl+Tab stepped to
the next index without checking the tab could be selected.

**Fix:** The tab is hidden (and still disabled) at startup and whenever a profile closes, and shown again by
`OpenProfile()`. Ctrl+Tab skips tabs that are disabled or hidden.

**Non-obvious:**
- `setTabVisible()` keeps the tab's index, so the fixed tab numbers used elsewhere (Welcome 1, Daily 2,
  Overview 3, Statistics 4) are unchanged.
- The no-profile tab bar was not checked in a running build before the commit.

## 2026-11-17 - macOS: white tab bars after restarting in dark mode (GitLab #397)

**Files:** `Building/MacOS/Info.plist.in`, `oscar/oscar.pro` (comment)

**Symptom:** On macOS, switching to dark mode looked right, but after closing and reopening OSCAR the main tab
bar, Daily's left tab bar and the bar under the graphs were white, with the tab text invisible. Switching to
light and back to dark put it right until the next restart.

**Root cause:** The bundle's `Info.plist` still set `NSRequiresAquaSystemAppearance` to true, added in 2019 to
keep OSCAR out of macOS dark mode. Qt's dark mode works by setting the application's macOS appearance, and the
key forces the light one. After a restart the parts OSCAR colours from Qt's palette were dark, while the parts
Qt's macOS style draws with native controls (tab bars, frames) were still drawn light.

**Fix:** The key is removed from `Info.plist.in`.

**Non-obvious:**
- Confirmed by a rebuild on an Apple Silicon Mac: the restart case is fixed with the key removed.
- Why a live switch worked with the key present, and only a restart failed, was not established; that is
  macOS behaviour.
- Expected but not confirmed on a Mac: with the key gone, the "System" colour scheme follows macOS's own
  light or dark setting, so a Mac in dark mode may now open OSCAR dark by default.

### Follow-up, 2026-11-25: mismatch whenever OSCAR's choice differs from macOS's (GitLab #397 reopened)

**Files:** `oscar/colorscheme.cpp`, `oscar/colorscheme.h` (`ColorScheme::reapplyAfterShow()`),
`oscar/mainwindow.cpp` (`SetupGUI()`)

**Symptom:** With the key removed, the reporter tried all four combinations on a build with Qt 6.12.1. macOS
light + OSCAR light and macOS dark + OSCAR dark are fine. macOS light + OSCAR dark and macOS dark + OSCAR light
are wrong after a restart: the natively drawn parts (tab bars, frames) are in macOS's scheme, the rest in
OSCAR's. Switching scheme while OSCAR runs puts it right until the next restart.

**Cause, as far as established:** The plist key was only part of it: it made macOS's scheme always "light"
for OSCAR. The scheme `main()` applies before any window is shown reaches Qt's palette but not the natively
drawn parts. A change made while the window is on screen reaches both. Why is not established; that is
between Qt and macOS.

**Fix:** On macOS, when the choice differs from macOS's scheme, `reapplyAfterShow()` goes back to macOS's
scheme once the main window is on screen and straight on to the choice again, as the reporter's own
workaround did. `Startup()` runs after that, so no profile pages are built in between.

**Non-obvious:**
- Ruled out: an old Qt. Qt's macOS style wraps every draw call in the application's appearance
  (`QMacApperanceStyle`, `qtbase/src/gui/platform/macos/qmacstyle_p.h`, in 6.10.2 and 6.12.0), which looked
  like the fix for this; the problem is unchanged with Qt 6.12.1.
- A first version (f74e13ba) let the environment variable `OSCAR_SCHEME_REAPPLY` pick the method, so one
  Mac build could try them all. Tested on a Mac in dark mode with OSCAR set to light (Qt 6.12): the two
  steps with a 100 ms pause between them: right. The two steps with no pause: right. The choice simply
  applied a second time: wrong. Nothing: wrong. So it takes a change of scheme, and no pause; the variable
  and the pause are gone.
- Not tested on a Mac: the code as it is now (the same steps as the no-pause method, with the variable
  removed), and the other direction (macOS light, OSCAR dark).
- Compiled on Windows only; the macOS block was syntax-checked with MSVC with its guard forced on.

## 2026-11-17 - BMC G3/G3X: snore events not imported (GitLab #398)

**Files:** `oscar/SleepLib/loader_plugins/bmcG3xDataParsing.cpp` (`ReadDateSession()`),
`oscar/SleepLib/loader_plugins/bmcDataParsing.h` (`BmcRespiratoryEventType`),
`oscar/SleepLib/loader_plugins/bmc_loader.cpp` (`setSessionRespiratoryEvents()`)

**Symptom:** OSCAR showed no snoring for BMC G3/G3X devices, although the vendor software does.

**Root cause:** EVT record type `0x0B` was listed as unknown and skipped. It is the device's snore
event, written at most once per snoring breath.

**Fix:** `0x0B` records are imported as Vibratory Snore (VS) flags at the record timestamp. The VS
event list is created only when a session has a snore.

**Non-obvious:**
- The identification rests on a contributor's patched-record test in PAP-Link, later confirmed by
  the contributor with a newer PAP-Link version, plus a device-side check: the IDX day record holds a per-hour index at IT `0x4E` that equals the `0x0B` count / hours
  x 10 on 215 of 219 nights across four cards. See `Notes/Formats/BMC/G3X/BMC_G3X_EVT_FORMAT.md` §3c.
- A PAP-Link comparison on device-written records (23 bars for 23 records) showed the timestamp is
  the snore's start and `value2` its duration in ms. The duration is not imported; VS stays a
  point flag.
- The loader's data version was not changed, so existing sessions gain VS events only when
  re-imported or rebuilt.
- Verified by a batch import of a 16-day card: 2,104 records in the file, 2,104 VS events imported.
  The Daily page display was not checked in a running build.

## 2026-11-17 - Daily: white areas in the full-height screenshot after switching to dark mode (GitLab #399)

**Files:** `oscar/daily.cpp` (`applyPagePalette()`, `changeEvent()`, `applyTheme()`), `oscar/daily.h`,
`oscar/Graphs/gGraphView.cpp` / `.h` (`MyLabel::setTextColor()`)

**Symptom:** Windows, OSCAR started in light mode and switched to dark while running: the
full-height screenshot of the Daily page had white behind the day bar, the tab bar, the graph
toolbar and the status line. On screen, the status line under the graphs was dark text on dark.

**Root cause:** On Windows OSCAR sets an application style sheet (`ToolTipColors::apply()`). Under
it Qt remembers each widget's palette when the widget is styled and puts that palette back on the
next restyle. The switch restyles the application once per theme-change event, and there is more
than one: the first restyle was followed by `Daily::applyTheme()`, which cleared the form's white
palette; the next restyle put the white palette back, and `applyTheme()` did not run again because
the colours had not changed since. The same happened to the status line's text colour, set through
its palette. Child widgets do not inherit a parent's palette under an application style sheet, so
the white page palette showed nowhere on screen - only where the page is drawn on its own, with
its palette's background, for the full-height screenshot.

**Fix:** The page sets its palette again whenever it changes (`changeEvent()` on `PaletteChange`).
The status line's colour is given to the label as a colour, not through its palette.

**Non-obvious:**
- A palette set on a long-lived widget after it has been shown does not survive
  `qApp->setStyleSheet()` on Windows. Set it again on `PaletteChange`, or avoid the palette.
- Starting OSCAR already in dark mode never showed the problem: the palette was cleared before
  the page was first styled.
- Reproduced and checked with a small Qt program (page palette white, children dark, after a second
  restyle), then in the app: started light, switched to dark, full-height screenshot has no white.
  Dark to light, Linux and macOS (no application style sheet there) were not checked.

## 2026-11-17 - Time Corrections: saved corrections and devices hidden by the day shown in Daily (GitLab #400)

**Files:** `oscar/devicetimecorrectiondialog.cpp` / `.h` / `.ui`, `oscar/mainwindow.cpp`
(`on_actionTime_Corrections_triggered()`)

**Status:** merged to master 2026-11-18.

**Symptom:** A correction saved for dates other than the day shown in Daily seemed to do nothing:
it was stored but never listed, and could not be found again without going to a day it covered. A
device with no data on the day shown was missing from the device list, so it could not be
corrected from that day. Moving to a day on which the selected device had no data switched the
selection to the first CPAP without notice, and the next correction went to the wrong device. Two
device records of one model could not be told apart in the editor.

**Root cause:** The dialog was scoped to the day shown in Daily, but a correction is a date range
that often lies outside that day. `refreshHistory()` listed only the rows whose range contained
the day, `populateSidebar()` skipped devices without data on it and fell back to the first CPAP
when the previous device was no longer listed, and Save reset the editor with no message. The
dates were hidden behind "Apply to date range", and the editor header showed brand and model only.

**Fix:** The dialog is profile-wide; the day shown in Daily only marks rows, dates a new
correction and drives the preview.
- The table has From and To columns and can list every active correction of every device,
  sorted by start date. By default it lists the selected device's corrections for the day shown
  (the old view); "Show all devices" and "Show all days with corrections" widen it, and the
  heading counts the saved corrections not listed. A Save whose row the default view would hide
  ticks "Show all days with corrections". Rows that apply to the day shown are bold in
  every view; the others are greyed, like devices with no data on that day in the device list.
- The device list shows every correctable device with its serial number; the span of its data and
  its number of corrections are in the tooltip. Devices with no data on the day shown are dimmed,
  not hidden. The selection is kept across a change of day. The group headings are "CPAP devices"
  and "Other devices" ("Reference" suggested the CPAP is not corrected, and Drift Analysis uses
  "reference device" for the trusted non-CPAP device).
- From / To / "No end" are always visible. A summary line says what Save will store, for which
  device, and whether the graphs can show it. A total line gives the sum of all corrections for
  the device on the day shown.
- Save reports what was stored in a status line and selects the new row.
- The result of "Show in Daily" and "Delete Correction" is shown in a second status line at the
  bottom of the dialog, beside Close (2026-11-19). It was in the editor's status line, away from
  the panel whose buttons produced it. A message in one status line clears the other.
- The dialog has three framed panels with title bars: "Select Device to Correct", "Edit Correction"
  and "Saved Corrections". "Show in Daily" and "Delete Correction" are in the last one, since they
  act on the row selected there. Only the title labels carry a style sheet; a style sheet on the panel
  frames also changed the background of the list and the table inside them.
- The editor was squeezed (date fields overlapping the summary) when the summary wrapped to three
  lines: a word-wrapped label does not add its extra lines to the layout's minimum height. The
  summary and status labels now keep room for three lines, From and To share a row, and the two
  time buttons sit beside the time field.
- The dialog kept its old colours when the theme was switched while it was open (dark title bars
  and pale text on a light window). `changeEvent()` now restyles it on `PaletteChange`.
- The selected row of the table could hardly be seen on a light theme: the style's selection mark
  is faint, and the row tint covered it. A small item delegate (`SelectedRowDelegate`) fills the
  selected row with the accent colour, on both themes.
- One word, "correction", for the thing being edited: "Time Adjustment" is now "Time Correction",
  the table's "Offset" column is "Correction", and the status, summary, menu tooltip and
  instructions texts no longer say "adjustment". "Offset" remains the name of one correction type.
- "Show in Daily" (or a double-click) moves Daily to the first day in the correction's dates on
  which the device has data.
- Deleting a correction that does not cover the day shown asks for confirmation and removes it
  whole; "close from" and "remove only" are relative to that day and are offered only when the
  correction covers it.

**Also fixed while there:**
- The preview dropped an active drift model: `previewStaged()` built its rows without the `type`,
  and `Machine::correctionMs()` tells a drift row from a constant one by it. While a correction
  was being edited on a CPAP with a drift model, the graphs showed the CPAP without its drift.
  Found by reading the code; not reproduced, the test profile has no drift model.
- A To date before the From date could be saved. Save is now disabled and the summary says why.
- A group heading in the device list could become the list's current item (an arrow key past the
  first or last device of a group, or a click on the heading). `currentMachine()` read the current
  item, so the dialog then had no device: the editor still named the last one, but the next refresh
  listed no corrections for it and Save did nothing. The device in effect is now kept in
  `m_machine`, set only when a device entry becomes current, and its entry is re-selected when a
  heading takes the selection (queued: a mouse click changes the selection after the current
  item). Present on master too. Checked by key presses and by clicks posted to the dialog.
- Tab could not leave the corrections table (`tabKeyNavigation`); the dialog now has a tab order.
- The row tints and label colours were fixed light-theme colours; they now follow the palette.

**Non-obvious:**
- After a Save the new row is selected but the editor stays on "New correction". Loading the row
  for editing instead would make the next entry (the next year's DST change, say) replace the one
  just saved. `itemClicked` / `itemActivated` load a row that is already selected.
- `done()` reverts an unsaved preview as `closeEvent()` does. Whether the Close button reached
  `closeEvent()` before was not checked on the old build.
- `Daily::LoadDate()` is asynchronous (zero timer), so the dialog learns the new day through
  `Daily::dateLoaded`, not on return from the `dateRequested` signal.
- The two dialog signals are connected through `MainWindow` lambdas that use the current `daily`
  pointer; a direct connection to the Daily page is lost when the page is rebuilt.
- Checked on Windows in a running build through UI Automation and key presses posted to the
  dialog: save for the day shown; a future-dated DST range on a device with no data that day;
  the To-before-From warning; delete with confirmation; load a row by keyboard and change its
  dates; Show in Daily; Close with an unsaved preview. Not checked: mouse interaction, dark theme,
  the delete choices for a range covering the day shown, Reuse Previous, drift rows, Linux, macOS.

---

## 2026-11-19 - BMC G2S: Mask Pressure about 20 cmH2O too high (GitLab #393)

**Files:** `oscar/SleepLib/loader_plugins/bmcDataParsing.h`, `bmcDataParsing.cpp`
(`BmcModelUsesG2sPressureWave()`, `BmcG2sPressureWaveToHundredths()`), `bmc_loader.cpp`
(`BmcLoader::setSessionWaveforms()`), `bmc_loader.h`, `bmcg3x_loader.h`
(`UsesG2sPressureWave()`), `oscar/tests/bmcpressurewavetests.cpp`

**Symptom:** On a BMC G2S A20 the Mask Pressure waveform read 20 - 32 cmH2O on a device running at
4 - 9 cmH2O, with session maxima of 34 - 43.

**Root cause:** The legacy waveform packet's pressure wave (offset 0x08) was imported as tenths of
cmH2O on every model. That scale was confirmed on G3 and E5 cards only. On the G2S the field is a raw
sensor reading that fits `raw = 22.84 x cmH2O + 111.5` (r = 0.977 over 1.97 million packets, linear
from 4.0 to 9.5 cmH2O).

**Fix:** For models whose name starts with "G2S", the legacy loader converts each sample with
`(raw - 111.5) / 22.84` and stores it in hundredths of cmH2O (gain 0.01). Other legacy models and the
G3X loader are unchanged.

**Non-obvious:**
- The fit is against the set pressure in the same packet, not a measured reference. The vendor
  program shows only the stepped set pressure for this card, so the intercept could not be checked
  independently; it may be out by about +-0.5 cmH2O. A second G2S A20 agrees (about 290 raw at a set
  pressure of 8.0, against 293).
- Only the G2S A20 has been seen. Other G2S variants are assumed to share the scale, as the G3 A20,
  B20A and B25A share theirs.
- The conversion is done on the samples because an `EventList` offset is not applied by
  `EventList::data()` or `AddWaveform()`.
- A reading below the sensor's zero is stored as 0, so a zero-filled sample does not become -4.9.
- Sessions already imported keep the old scale until they are re-imported. The loader version was
  not changed.
- Mask Pressure `avg` of 0.00 in `session_channels`, noted in the issue, is not a fault:
  `Session::UpdateSummaries()` skips those statistics for Flow Rate and Mask Pressure on all loaders.
- Checked by unit test (fails with the old scale, passes with the fix) and by applying the conversion
  to the card's packets outside OSCAR. Then by importing the card into a build with the fix: stored
  gain 0.01, Mask Pressure averaging 7.98 cmH2O at a set pressure of 8.0, and the graph judged
  correct on the Daily page.

---

## 2026-11-19 - Windows: file dialogs light while OSCAR is dark (GitLab #404)

**Files:** `oscar/colorscheme.cpp`, `oscar/colorscheme.h` (`ColorScheme::nativeDialogsMatch()`),
`oscar/translation.cpp`, `oscar/translation.h` (`nativeDialogOption()`), `oscar/mainwindow.cpp`,
`oscar/exports/exportcsv.cpp`, `oscar/exports/journalnotesdialog.cpp`

**Symptom:** With Windows in light mode and OSCAR set to dark, the folder dialog from Import >
Specify appeared light. The same cause applies to every other native file or folder dialog, and to
the reverse case (Windows dark, OSCAR light); those were not tried.

**Root cause:** These are Windows' own dialogs, which Windows draws in the system's app mode.
`QStyleHints::setColorScheme()` changes only Qt's palette and the title bars of Qt's windows
(`QWindowsTheme::requestColorScheme()` in the Qt 6.12 source); it does not change the mode Windows
uses for the process.

**Fix:** `ColorScheme::apply()` records whether the scheme in effect differs from the system's, and
`nativeDialogOption()` returns `DontUseNativeDialog` while it does, so Qt's own dialog is used and
follows OSCAR's colours. Three dialogs that did not use `nativeDialogOption()` now do: Database >
Open, CSV export and journal notes export.

**Non-obvious:**
- When OSCAR's choice is "System", or matches Windows, the native dialog is still used.
- The system's scheme can only be read from Qt while no choice is forced, so it is read at startup
  and whenever the choice is "System". A change made in Windows while OSCAR runs with a forced choice
  is not seen until then.
- Windows only. macOS needs nothing: Qt sets `NSApp.appearance`, which the native panels follow.
  Linux native dialogs were not checked.
- The print dialogs (`QPrintDialog` in `reports.cpp` and `statistics.cpp`) are also Windows' own and
  have no Qt alternative on Windows, so they still follow the system.
- The three newly covered dialogs now also switch to Qt's dialog when OSCAR's language differs from
  Windows' display language, as the others already did.

---

## 2026-11-19 - Layout dialog: bright white buttons in dark mode (GitLab #405)

**Files:** `oscar/saveGraphLayoutSettings.cpp` (`calculateButtonStyle()`, `buttonIcon()`,
`applyButtonTheme()`, `confirmAction()`, `helpInfo()`), `oscar/saveGraphLayoutSettings.h`

**Symptom:** With OSCAR in dark mode, the buttons of the Layout dialog (Daily and Overview) were
bright white with black text, and its Delete confirmation was bright yellow with partly illegible
text.

**Root cause:** `calculateButtonStyle()` gave the buttons a fixed style sheet: black on white when
available, dark grey on `#e8e8e8` when greyed out. It does not depend on the system's mode.

**Fix:** In dark mode the style sheet takes its colours from the application palette (button colours
when available; window colour and disabled text when greyed out), and the buttons' black icons are
redrawn in the button text colour. Light mode is unchanged. The dialog is built once, so the styles
and icons are set again each time it opens (`applyButtonTheme()`), to follow a scheme changed since.

**Non-obvious:**
- The buttons are never disabled; "greyed out" is only a style, so that a click can still explain
  why nothing happens. That is kept.
- The confirmation and "No Item Selected" boxes had their own style sheet (yellow background, red and
  black text, no title bar), which in dark mode left yellow buttons with white text and some white
  text on yellow. By the user's decision they are now standard message boxes with a title bar, the
  application's colours and the standard icon size. Their text is shown as plain text, as a layout's
  description is typed by the user.
- The Help button's heavy question-mark bitmap is replaced by a plain "?" in the button's font, by
  the user's decision. `icons/question_mark.png` is no longer used by this dialog.
- The first paragraph of the dialog's Help text had a fixed black colour, unreadable on a dark
  dialog; it now uses the palette's text colour.
- The dialogs' `border: 3px solid black` style is left as it is.

---

## 2026-11-19 - Layout dialog could be lost behind the main window (GitLab #406)

**Files:** `oscar/saveGraphLayoutSettings.cpp` (`HelpData::setDialog()`, `HelpData::showDialog()`,
`triggerLayout()`, `help_feature()`, `hintHelp()`, `eventFilter()`, destructor),
`oscar/saveGraphLayoutSettings.h`

**Symptom:** The Layout dialog, its Help window and the Graph Short-Cuts Help could drop behind
OSCAR's main window and be forgotten there.

**Root cause:** The three dialogs were created with no parent window (`new QDialog(nullptr, ...)`),
so nothing kept them in front of the main window. They were also set window-modal and run with
`exec()`, a nested event loop inside the Layout button's click.

**Fix:** The dialogs are children of the main window and are shown with `show()`, not modal, by the
user's decision. Whether one is open is read from the dialog (`HelpData::isOpen()`), not from a flag
set around `exec()`.

**Non-obvious:**
- Because the dialogs are not modal, the user can leave the page while one is open. They act on that
  page's graphs, so an event filter on the page closes them when it is hidden.
- Closing the Layout dialog still closes its Help and the Short-Cuts Help, now through
  `QDialog::finished`.
- The dialogs used to be leaked. As children of the main window they would pile up, one set per
  profile opened, so the destructor deletes them; `HelpData::dialog` is a `QPointer` in case the main
  window deletes them first.
- The confirmation boxes stay modal, with the Layout dialog as their parent.
- Checked by compiling only at the time of writing. Staying in front of the parent is the Windows
  behaviour of an owned window; macOS and Linux were not checked.

---

## 2026-11-19 - Daily: Details order of session groups and event rows changed between launches (GitLab #387)

**Files:** `oscar/SleepLib/day.h`, `oscar/SleepLib/day.cpp` (`getSortedMachineChannels()`,
`sortedByChannelOrder()`), `oscar/SleepLib/machine.cpp` (`Machine::availableChannels()`),
`oscar/dailydetails.cpp` (`DailyDetails::sessions()`), `oscar/tests/machinetests.cpp`

**Symptom:** On a day with more than one device (CPAP plus an oximeter, say), the Daily page listed
the Session Information groups, and the event rows that share a schema order value (SpO2 Drop,
Pulse Change), in an order that could differ each time OSCAR was started.

**Root cause:** Two `QHash` containers were walked to build these lists, and Qt 6 seeds `QHash`
differently in every process:
- `Day::machines` (`QHash<MachineType, Machine *>`), walked by `DailyDetails::sessions()` and by
  `Day::getSortedMachineChannels()`.
- `Machine::m_availableChannels` (`QHash<ChannelID, bool>`), walked by
  `Machine::availableChannels()`, so even one device's channels arrived in a varying order.

`getSortedMachineChannels()` sorted by schema order only, and channels with the same order value
kept whatever order the hashes gave.

**Fix:** `Day::machines` is a `QMap`, so devices are always visited in `MachineType` order (CPAP,
oximeter, sleep stage, position). `Machine::availableChannels()` returns ascending channel ids.
`getSortedMachineChannels()` sorts with `std::stable_sort`, so ties resolve by device type, then
channel id.

**Non-obvious:**
- The default schema order is 255, shared by every waveform and by the oximetry flags, so the tie
  order decides more than the two rows in the report: every caller of
  `getSortedMachineChannels()` (flag lines, line chart, graph menus, search tab, statistics) now
  gets a repeatable list.
- Not changed: `DailyDetails::settings()` walks `Session::settings` (a `QHash`) into a map keyed by
  label. The rows come out in label order, but if two settings ever share a label, which one is
  shown depends on hash order.

---

## 2026-11-20 - Daily: oximeter "Time below 90%" shown as 0:00 with no unit (GitLab #409)

**Files:** `oscar/dailydetails.cpp` (`viatomSummary()`)

**Symptom:** In Oximeter Information, under "Reported by the oximeter", "Time below 90%" and
"Asleep" read like `0:07`, with nothing to say whether that was hours:minutes or
minutes:seconds.

**Root cause:** Both rows were formatted as `h:mm` from a value held in seconds. The seconds
were dropped, so any time under a minute showed as `0:00`.

**Fix:** Both rows are formatted `hh:mm:ss`, the form already used for "Total ramp time" and
"Time outside of ramp" on the same page.

**Non-obvious:**
- Only oximeters imported by the Viatom loader have these rows; the figures are the device's
  own, summed over the day's enabled sessions.
- Checked by compiling only at the time of writing.

---

## 2026-11-20 - Viatom oximeter download: device-info error messages were never translated (GitLab #412)

**Files:** `oscar/SleepLib/viatomble/viatomble_dialect.h`

**Symptom:** The 13 messages the download dialects produce when a device refuses or doesn't
answer a request ("The device refused the request for its information." and the like) were
always shown in English, whatever the catalogue held for them.

**Root cause:** Only the base class `ViatomBle::Dialect` declared `Q_DECLARE_TR_FUNCTIONS`, so
`tr()` in `ClassicDialect`, `ClassicUsbDialect` and `O2RingSDialect` looked each string up in
the context `ViatomBle::Dialect`. lupdate files a class's strings under that class's own
name, so the three contexts in the catalogues were never consulted and the lookup context
held nothing.

**Fix:** Each of the three subclasses declares `Q_DECLARE_TR_FUNCTIONS` with its own name. The
catalogue contexts are unchanged, so translations already drafted for them now take effect.

**Non-obvious:**
- lupdate reports this as "Class '...' lacks Q_OBJECT macro"; the warning is the only sign of
  it, since the strings look correctly catalogued.
- The same warning for `CsvOximetry` is harmless: that is a namespace with its own `tr()`
  calling `QCoreApplication::translate("CsvOximetry", ...)`, which is the context lupdate uses.
- Checked by compiling and by re-running lupdate (warnings gone, no catalogue change); not
  checked in a running translated build.

---

## 2026-11-22 - Two-finger sideways swipe on a touchpad no longer panned the graphs (GitLab #413)

**Files:** `oscar/Graphs/gGraphView.cpp`, `oscar/Graphs/gGraphView.h`

**Symptom:** A two-finger horizontal swipe on a laptop touchpad (or a tilt wheel) did nothing
on the Daily graphs. Only the arrow keys panned in time.

**Root cause:** `gGraphView::wheelEvent` recognised the event as horizontal but took the pan
distance from `angleDelta().y()`. Windows reports a horizontal swipe with the vertical axis at
zero, so the graphs panned by nothing. The mistake dates from the 2023 replacement of Qt's
obsolete `QWheelEvent::delta()`, which had returned the movement along whichever axis moved.

**Fix:** The event is horizontal when its horizontal movement is the larger of the two (what
`delta()`/`orientation()` did), and the pan distance comes from `angleDelta().x()`. The three
macros that carried the wrong axis were removed from `gGraphView.cpp`.

**Non-obvious:**
- The same code is in 1.7.1, so builds of it against Qt 5.15 or later have the same fault.
- macOS sends both axes in one event. Before the fix any sideways component made the event
  horizontal and the graphs panned by the *vertical* component; a mostly-vertical swipe now
  scrolls the graph list instead.
- Checked on a Windows 11 touchpad: sideways swipe pans in the expected direction, vertical
  swipe scrolls the graph list, Ctrl + swipe zooms. Not checked on macOS or Linux.

---

## 2026-11-22 - Purge date was lost when OSCAR restarted, so a purged day was not re-imported (GitLab #415)

**Files:** `oscar/SleepLib/machine.cpp`, `oscar/SleepLib/machine.h`,
`oscar/database/machine_repository.cpp/.h`, `oscar/SleepLib/loader_plugins/bmc_loader.cpp`,
`oscar/tests/machinepurgedatetests.cpp/.h` (new), `oscar/oscar.pro`

**Symptom:** Purge a day that is not the device's last day, close and restart OSCAR, import the
card: the purged day stays empty. Importing in the same session as the purge worked.

**Root cause:** The purge date tells the next import how far back to start. It was kept only in
memory. For a device that already has a database row, `Profile::storeMachinesToDatabase()` and
`Machine::SaveToDatabase()` both return early, and the two places that do update the row
(`Machine::setInfo()`, the import's last-imported update) write back the purge date they just
read from the database. OSCAR 1.7 wrote it to `machines.xml` with the rest of the device list,
so the fault came in with the move to the database.

**Fix:** `Machine::setPurgeDate()` writes the date to the device's row when it changes, through
the new `MachineRepository::updatePurgeDate()`, which touches that column only.
`clearPurgeDate()` goes through the same function, so the date the ResMed loader clears after
an import is cleared in the database too. The BMC and BMC G3X loaders now clear it as well, at
the end of an import that was not cancelled (`BmcLoader::importFromFolder()`, shared by both).

**Non-obvious:**
- The ResMed, BMC and BMC G3X loaders read the purge date. Until now only ResMed cleared it
  after an import. For BMC a purge date stayed until OSCAR closed (in 1.7, for ever, in
  `machines.xml`); once stored it would have made every later import start at that date.
- A database written before the fix never holds a purge date, so nothing needs repairing. A
  day purged and lost before the fix is recovered by purging an earlier day and importing.
- Checked: unit tests (set, clear, other columns untouched, no database row); batch imports
  of a ResMed, a BMC and a BMC G3X card with a stored purge date each started at that date,
  left the column NULL afterwards and added no duplicate sessions. The purge command itself,
  followed by a restart and an import, was confirmed in the GUI on Windows after the fix.

---

## 2026-11-22 - Overview: bar outlines stuck out below the zero line (GitLab #416)

**Files:** `oscar/Graphs/overviewbars.cpp`, `oscar/tests/overviewbarstests.cpp/.h`

**Symptom:** On the Overview page in the Modern look, each bar's thin outline ran one pixel
past the bottom of the bar, so two short legs showed under the zero line and the bars looked
stapled to the axis. Clearest in dark mode, where the outline is light grey.

**Root cause:** `OverviewBars::paintSegment()` draws the outline of a bar that stands on the
axis as an open path: up one side, across the top, down the other. The pen had Qt's default
square line ends, which extend half the pen width past each end of the path, here past the
bottom of the bar.

**Fix:** The outline pen has flat ends (`Qt::FlatCap`), so the side lines stop where the bar
stops.

**Non-obvious:**
- Half a pixel on paper became a whole pixel on screen: the graphs are painted through
  OpenGL, which fills a pixel or leaves it, and the bar's bottom falls on a pixel boundary.
- A closed outline (a session in Session Times, the sample bar in the Details popup) has no
  line ends and was not affected. The Classic look draws its outlines another way.
- Checked: a unit test that paints a bar and looks at the row under it (failed before the
  change, passes after).

---

## 2026-11-23 - Translation: source strings that could not be translated correctly (GitLab #417)

**Files:** `oscar/SleepLib/loader_plugins/bmc_loader.cpp`,
`oscar/SleepLib/loader_plugins/prs1_loader.cpp`, `oscar/driftanalysisdialog.ui`,
`oscar/restoredialog.ui`

**Symptom:** Reported against the Chinese translation, but the causes are in the source and
affect every language. Pulse Change showed the translation of a Philips mode name. BMC Reslex
Mode always showed "Full Time" in English. BMC "Ramp Time" had its own translation, with a
trailing space, apart from the standard one. Translators were offered program identifiers
(`BmcRampTime`, `TiMin`, ...) and style sheets as text to translate.

**Root cause and fix:**
- `QObject::tr("PC")` was one catalogue entry for two meanings: the Pulse Change short label
  (`common.cpp`, `schema.cpp`) and the Philips ventilator mode (`prs1_loader.cpp`). The mode
  name now carries a disambiguation comment, so it is a separate entry. The plain entry stays
  with Pulse Change because the existing translations that differ from "PC" (Spanish,
  Italian, Brazilian Portuguese) abbreviate Pulse Change.
- BMC Reslex Mode option 0 was a bare `"Full Time"`; it is now `QObject::tr("Full Time")`, a
  string the catalogues already hold.
- BMC ramp channels used `QObject::tr("Ramp Time ")` with a trailing space; now "Ramp Time".
- Fourteen BMC setting channels passed the channel code through `tr()` as the full name
  (`BmcRampTime`, `BmcRampAuto`, `InitialP`, `TreatP`, `ManualP`, `ISens`, `ESens`,
  `RiseTime`, `TiMin`, `TiMax`, `BackupRR`, `MinEPAP`, `MinIPAP`, `MaxIPAP`). The full name
  is now the same text as the label, which is already translated.
- Three `styleSheet` properties in the two `.ui` files lacked `notr="true"`.

**Non-obvious:**
- No new translatable text except the disambiguated "PC". The identifiers, "Ramp Time " and
  the three style sheets leave the catalogues at the next `lupdate`.
- A profile stores each channel's full name, label and description in the database, and the
  stored copy wins over the program's text unless the language setting changed since it was
  saved (`Profile::loadChannelsFromDatabase()`). So an existing profile keeps the old channel
  names, including old translations of them, until the user presses Reset Defaults on
  Preferences > Events or switches language and back. Option names (mode names,
  "Full Time") are not affected: the program's text wins for those.
- The Time Corrections dialog was on the reporter's list; its style sheets are already set in
  code and no longer in the catalogue.
- Checked: compiles; the generated `ui_*.h` files set the three style sheets without
  `translate()`. Not checked in a running OSCAR.

---

## 2026-11-25 - Statistics: Device Settings Changes table stayed in the old language (GitLab #258)

**Files:** `oscar/statistics.cpp`, `oscar/statistics.h`, `oscar/SleepLib/common.h`

**Symptom:** After a language change, the Device Settings Changes table on the Statistics
page kept showing mode names, pressure relief and pressures in the previous language.

**Root cause:** `RXChanges.cache` stores those three columns as text that is already
translated (`RXItem::mode`, `relief`, `pressure`), and `Statistics::loadRXChanges()` read it
back whatever language it was written in. The cache was deleted when a device or a day was
purged and when "combine similar devices" changed, never on a language change.

**Fix:** Each profile records the language its cache was written in (profile preference
`RxCacheLanguage`). `loadRXChanges()` compares it with the running language; when they
differ it deletes the cache, records the new language and loads nothing, so
`updateRXChanges()` rebuilds the table from the days.

**Non-obvious:**
- The check is made when the cache is read, not in the language dialog: the language is
  chosen before any profile is open and is an application setting, while the cache is per
  profile. A profile that was not open at the time is put right when it is next opened.
- A profile with no recorded language has its cache deleted once, on the first Statistics
  refresh after this change. That also clears caches that were already in the wrong
  language.
- The cache still holds translated text; storing the values and formatting them when the
  table is drawn (the other direction in the issue) was not done.
- Checked: compiles; the developer tested a language change in a running OSCAR.

---

## 2026-11-25 - Time at Pressure: background recalculation used `volatile` flags and spin loops (GitLab #276)

**Files:** `oscar/Graphs/MinutesAtPressure.cpp/.h`, `oscar/Graphs/layer.cpp/.h`,
`oscar/tests/minutesatpressuretests.cpp/.h`, `oscar/oscar.pro`

**Symptom:** None reported. These were the last three `volatile` fields left from #276
(`RecalcMAP::m_quit`, `RecalcMAP::m_done`, `Layer::m_recalculating`), kept back because
replacing the keyword alone would have hidden the faults below.

**Root cause:** The Time at Pressure graph totals its data on a thread pool thread, and the
GUI thread and that thread shared state with no working synchronization:

- `recalculate()` spun on `while (recalculating()) m_remap->quit();` while the worker set
  `m_remap` to null and only then cleared the flag, so the loop could call through a null
  pointer. `m_recalculating` was set by the worker when it started, not when the job was
  queued, so a second request in that gap started a second job and the first job's end
  nulled the pointer to the second.
- `quit()` took the mutex that `run()` held from start to finish, so it could set the flag
  only after the calculation was over. Nothing was ever abandoned early; the GUI thread
  waited for every out-of-date calculation.
- `run()` returned without clearing `m_recalculating` when there was no day. The thread pool
  then deleted the job, and the next `recalculate()` spun for ever on a freed pointer.
- `SetDay()` cleared the flag by hand while a job could still be reading the old day, and
  `Daily::releaseDayData()` relies on `setDay(nullptr)` to stop the layers reading a day
  whose sessions are about to be freed.
- `Layer::CloneInto()` copied `m_recalculating`, so a pop-out made during a calculation
  believed it had a job of its own, with a null `m_remap`.
- `paint()` read `initialized`, `ipap.code`, `epap.code` and the plot buckets before taking
  `timelock`, while the worker replaced `ipap` and `epap` under it.
- `m_done` was written and never read. A job run directly for a printed report was never
  deleted. `while (!tp->tryStart(...))` spun when no pool thread was free.

**Fix:** Each job is self-contained: it is given the day, the time range and the view to
redraw when it is created on the GUI thread, totals into its own `PressureInfo`, and hands
the result over in one step under `timelock`.

- `m_quit` is `std::atomic<bool>`, set without a lock, so a replaced job stops at the next
  sample it looks at. It is checked once more under `timelock` before the hand-over, which
  makes results arrive in the order the calculations were started.
- `m_done` is removed. `Layer::m_recalculating` is removed; the layer counts its jobs
  (`m_jobsRunning`) under `m_jobLock`, and a `QWaitCondition` is signalled as each one ends.
  `recalculating()` now belongs to `MinutesAtPressure`; nothing else used it.
- `recalculate()` no longer waits for the old job: it tells it to quit and queues the new one
  with `QThreadPool::start()`. Only `SetDay()` and the destructor wait, on the condition.
- `paint()` takes `timelock` before its first read of the totals. The lock/unlock of the old
  mutex for printing is gone, because a printed report is calculated on the calling thread.

**Non-obvious:**
- `m_remap` may be used only under `m_jobLock`. A job's last act is `recalcEnded()`, which
  takes that lock, so a non-null `m_remap` seen under it is a live job even though the pool
  deletes jobs itself.
- A replaced job can still be running for a moment beside its successor. That is safe
  because jobs only read the day and write nothing shared until the hand-over.
- The job still reads the `Day`, its sessions and the device's channel list on the worker
  thread. That is safe only while the GUI thread leaves them alone, which is what the wait in
  `SetDay()` is for; it is not a general lock on the day's data.
- The redraw request stays a `QTimer::singleShot(0, view, ...)` from the worker. With a
  receiver and a zero interval Qt posts it to the receiver's thread.
- The commented-out `volatile int savelistCnt` in `SleepLib/machine.h` is the only place the
  keyword is left outside `thirdparty`.
- Checked: compiles (MSVC, Qt 6.12); `MinutesAtPressureTests` passes, repeated 25 times, and
  fails every time when `quit()` is made to do nothing; all unit-test suites pass. Not
  checked in a running OSCAR: the graph on screen, a pop-out and a printed report.

---

## 2026-11-25 - Windows: a batch import hung at startup with no output when another OSCAR was starting (GitLab #432)

**Files:** `oscar/main.cpp`

**Symptom:** With several batch imports running at once on Windows, now and then one sat
until it was killed without writing a line, not even "Started logging thread". Run again by
itself, the same import worked. Afterwards OSCAR was on the Software graphics engine.

**Root cause:** The graphics crash sentinel (`OpenGLCompatibilityCheck`) is one setting
shared by every OSCAR process of the user. Every launch, batch included, armed it around
the OpenGL version probe. A process that started inside that window read it as "the last
run crashed while drawing", set the engine to Software, and showed the "OSCAR crashed due
to an incompatibility with your graphics hardware" message box. The box had no batch-mode
check and comes before `initializeLogger()`, so a batch run waited on it for ever, silently.

**Fix:** A batch run takes no part in the sentinel.

- `batchModeRequested()` reads argv, because the sentinel is examined before `QApplication`
  exists and so before the option loop. A batch run skips the check, so it neither changes
  the engine nor shows the box.
- `GraphicsCrashSentinelGuard` takes an `active` flag; the guard around the probe is
  inactive in a batch run, so it neither arms nor disarms.

**Non-obvious:**
- A batch run leaves a set sentinel alone instead of clearing it. It may be a real crash
  of the window, and the next interactive launch has to find it to switch engines.
- A batch import killed during the probe used to leave the sentinel set, so the next launch
  hung the same way with nothing running beside it. That is gone too.
- `batchModeRequested()` must agree with the option loop in `main()`, including which
  options take a value (`--profile -b` names a profile).
- Not changed: two interactive launches at the same moment can still collide. The second
  shows the message box and moves to the Software engine. The check near "Insufficient
  OpenGL support" also shows a message box without asking whether this is a batch run.
- Checked (MSVC, Qt 6.12, batch runs against a data folder that does not exist): with the
  sentinel set by hand, `--batch`, `-b`, `--import-and-exit` and `--import` all exit with
  full output and leave the engine and the sentinel as they were (before: hang, no output,
  engine changed); 30 launches 200 ms apart and 45 launches 100 ms apart gave no hang
  (before: 4 of 30); an interactive launch with the sentinel set still switches to Software
  and waits on its message box. Not checked: a real import, and the stress test itself.

## 2026-11-25 - Summary tables: day and session rows used different leak channels and percentiles (GitLab #212)

**Files:** `oscar/SleepLib/session.cpp`, `oscar/database/daily_summary_repository.cpp`,
`oscar/database/session_summaries_repository.cpp`, `oscar/SleepLib/profiles.cpp`,
`oscar/docs/system_reports.orf`, `oscar/tests/summarystatisticstests.cpp`

**Symptom:** The CSV reports disagreed with each other. The by-Day report's percentile
columns were the 90th percentile and the by-Session report's the 95th, and the by-Session
leak columns were empty for most devices.

**Root cause:** The two writers were added two days apart and each hardcoded its own
choice; nothing in OSCAR reads these columns back, so only the reports showed it.

- `daily_summaries`: `pressure_95th` / `leak_total_95th` from `Day::p90()`, leak from
  `CPAP_Leak`, and `leak_unintentional_avg` from the average of `CPAP_LeakFlag`, a flag
  channel one loader writes.
- `session_summaries`: a 95th percentile, leak from `CPAP_LeakTotal`. Devices that report
  unintentional leak only (ResMed, BMC and others) have no such channel, so the three leak
  columns were NULL on all of their sessions.

**Fix:** Both tables store the unintentional leak (`CPAP_Leak`) and a fixed 95th
percentile. No schema change: the `leak_total_*` column names stay and are documented as
historical; `leak_unintentional_avg` is left NULL.

- `Session::StoreSummaryToDatabase()` reads `CPAP_Leak`.
- `DailySummaryRepository::calculateFromDay()` uses `Day::percentile(code, 0.95)`.
- `SessionSummariesRepository::rebuildFromChannels()` now clears the leak columns by the
  presence of the Leak row (4360), not the LeakTotal row (4375).
- Existing rows: `Profile::repairSummaryStatistics()` runs once per profile at load, gated
  by `STR_PREF_SummaryStatisticsRepaired`. It refills the session leak columns in SQL from
  `session_channels` (`refillLeakFromChannels()`) and recalculates every daily row, in one
  transaction.
- Reports: by-Day headers are `Pressure_95th` / `Leak_95th` again and `Leak_Unint_Avg` is
  gone. System reports are reloaded only when the OSCAR version changes.

**Non-obvious:**
- The percentile is fixed at 95, not the user's preferred percentile: a stored value would
  go stale whenever the preference changed. `session_channels` has `median`, `p90` and
  `p95` for every channel.
- `session_channels.p95` is 0 both for "never computed" and for a genuine 0 L/min, which is
  common on leak. The refill takes it only where the channel has a value histogram
  (`session_channel_values`), and leaves the column NULL otherwise.
- A device that reports total leak only gets `CPAP_Leak` from `calcLeaks()`. With
  "calculate unintentional leaks" turned off it has none, and the leak columns are NULL.
- The weekly and monthly reports average the nightly 95th percentiles. That is not the
  95th percentile of the period; it is unchanged.
- `Day::p90()` has no live caller left (`gStatsLine` is never instantiated).
- Checked: `SummaryStatisticsTests` (9 tests, each seen failing first), full unit suite
  (58 suites, 619 passed, 8 skipped), and a read-only dry run of the refill on a database
  of 14,753 sessions (12,205 rows gain leak values; 1.5 s). Not checked: the repair in a
  running OSCAR on existing data, a device that reports total leak, and summary-only days.

---

## 2026-11-26 - Calculated respiratory rate, tidal volume and minute ventilation: implausible peaks (MR !87)

**Files:** `oscar/SleepLib/calcs.cpp` (`FlowParser::calc()`)

**Symptom:** On a device whose respiratory rate, tidal volume and minute ventilation OSCAR
calculates from the flow waveform, nights showed a maximum respiratory rate of exactly
50/min, a tidal volume near 3.9 l and a minute ventilation above 40 l/min. Found on a
Weinmann device with 5 Hz flow.

**Root cause:** Two separate faults.
1. Respiratory rate: at the start of each flow block there is less than a minute of breaths,
   and the count is scaled up to a minute. A single short first breath (1.2 s, the shortest
   accepted at 5 Hz; 1.04 s at 25 Hz) became 50/min (58/min at 25 Hz).
2. Tidal volume: when the flow stays above the zero line for a long time, e.g. while the
   baseline catches up with a sudden change of leak, the breath detector sees one "breath"
   with a 15-28 s inspiration and sums the flow over the whole period.

**Fix:** No respiratory rate is written until half a minute of breaths is available in the
flow block. A breath with an inspiration longer than 10 s gets no tidal volume and no minute
ventilation; minute ventilation is also skipped while there is no rate.

**Non-obvious:**
- The code is shared: it changes every loader that leaves these channels to OSCAR, not only
  Weinmann. Loaders that never supply them are Weinmann, prisma, F&P Icon, F&P SleepStyle,
  SEFAM and vTitan vREM; ResMed, PRS1, BMC, DV6, Resvent, Yuwell and prisma VENT are affected
  only where the device does not supply the channel.
- The values are calculated at import and no loader version was changed, so nights imported
  earlier keep their old values until they are imported again.
- Breaths tile a flow block from its first sample (`calcPeaks()`), so the half-minute test
  only trims the start of each block; it cannot leave a gap mid-night.
- The respiratory rate and tidal volume lists are pre-sized to the breath count, and their
  count can now be smaller than that. Save, load and the statistics go by `count()`; the
  stored blob carries trailing zeros.
- Inspiratory time is still written for the long "breath", so its maximum stays implausible.
- A flow block with at least 4 breaths that ends in under 30 s leaves empty respiratory rate
  and minute ventilation lists. They are not stored.
- Checked: the contributor's import of 27 nights from one 5 Hz device (maximum rate 50.0 to
  27.2 /min, tidal volume 3896 to 2095 ml, minute ventilation 41.4 to 31.8 l/min, medians
  unchanged), and a code review. Not checked: a 25 Hz device. No unit test covers
  `FlowParser::calc()`.

## 2026-11-26 - Dark mode: Event Breakdown pie in a darker box, "0.0!" in a white box (GitLab #434)

**Files:** `oscar/Graphs/gGraph.cpp`, `oscar/Graphs/gGraph.h` (`gGraph::renderPixmap()`),
`oscar/dailydetails.cpp`, `oscar/dailydetails.h` (`DailyDetails::zeroEventsImage()`),
`oscar/daily.cpp` (`Daily::getPieChart()`, `Daily::detailsPage()`),
`oscar/dailydetailspanel.cpp` (`eventBreakdownCard()`), `oscar/tests/dailydetailstests.cpp`

**Symptom:** In dark mode, Classic and Modern, the Event Breakdown pie on the Daily page's
Details tab sat in a square that was darker than the panel around it. On a night without
events the "0.0!" was black text in a white square.

**Root cause:** Two separate faults.
1. The pie is a picture of a graph, and `renderPixmap()` filled it with the graphs' dark
   background (`GraphTheme::background()`, #252525). The Details panel and the Modern cards
   take the palette's Base colour, which is a different dark shade.
2. The "0.0!" is an image file (`docs/0.0.gif`), black text on opaque white, shown as it is.

**Fix:** `renderPixmap()` has a `transparent` argument that leaves the background clear; the
two Daily callers use it, so the panel's own colour shows around the pie. The "0.0!" is made
at run time from the image file: the text alone, in the panel's text colour, on a clear
background (`DailyDetails::zeroEventsImage()`).

**Non-obvious:**
- The printed report's pie (`reports.cpp`) calls `renderPixmap()` with `printing` and keeps
  its white background.
- `0.0.gif` is an animated image of 7 frames in different colours. Neither the Classic HTML
  panel nor a `QLabel` pixmap ever played it; only the first frame (black on white) is used.
- The Classic panel now embeds the "0.0!" in its HTML as a PNG, as it does the pie, instead
  of naming the resource file.
- Both pictures are made when the day is loaded. A switch between light and dark reloads the
  day (`MainWindow::applyPageThemes()`), so they follow it.
- Checked with screenshots of a test instance on Windows 11: dark mode in Classic and
  Modern, and light mode in Classic, each on a night with events and a night without. Not
  checked: light mode in Modern, the printed report, Linux and macOS.

## 2026-11-26 - Unit test: testMigrationLeavesUserViewsAlone failed on macOS with Homebrew Qt (GitLab #433)

**Files:** `oscar/tests/channelstoragetests.cpp`
(`ChannelStorageTests::testMigrationLeavesUserViewsAlone()`)

**Symptom:** On macOS with Homebrew Qt 6.12 the test failed with `legacyAlter` 1, expected 0.

**Root cause:** A fault in the test, not in the migration. The test assumed that
`PRAGMA legacy_alter_table` is 0 on a new connection. That default depends on the SQLite
build: Homebrew's Qt links Apple's system SQLite, which has it ON. `migrateV19ToV20()`
correctly put back the 1 it found, and the test compared that with a fixed 0.

**Fix:** The test sets `legacy_alter_table=OFF` before it calls the migration, so the
starting value is known on every SQLite build.

**Non-obvious:**
- On a connection that starts at 1, the old test could not have caught a missing restore
  either (1 -> ON -> 1). Starting from OFF tests the restore everywhere.
- The test leaves the shared test connection at OFF, which is where builds with Qt's
  bundled SQLite start anyway (seen on Windows).
- Checked: ChannelStorageTests 24 passed on Windows (MSVC, Qt 6.12). The reporter checked
  the same change on macOS with Homebrew Qt 6.12, and that the test fails when the guard's
  restore is taken out. Not checked: Linux.

## 2026-11-27 - Daily graphs: the Dynamic Y-axis scale was not remembered (GitLab #202)

**Files:** `oscar/Graphs/gGraphView.cpp` (`serializeSettings()`, `deserializeSettings()`,
`gVversion`), `oscar/Graphs/gGraph.cpp` (`roundY()`), `oscar/Graphs/gLineChart.cpp`
(`paint()`)

**Symptom:** A graph's scaling mode (Auto-Fit, Defaults, Override and its min/max) came back
after a restart, but Dynamic scale had to be switched on again in every graph, every time.

**Root cause:** Dynamic is a flag on the graph (`gGraph::dynamicScalingOn`) that was never
written to the saved graph layout. Nothing in the code suggests it was left out on purpose.

**Fix:** The layout format goes to version 6: after the graph records it holds the names of
the graphs with Dynamic on. Loading sets the flag after `setZoomY()`, which clears it. Saved
named layouts use the same code and carry the flag too.

**Non-obvious:**
- The layout header counted every graph, clones included, although clones are not written.
  With a clone open at save time the reader took more records than there were. It now counts
  only the graphs written, which the block that follows them depends on.
- An older 2.x build reads the graph records and ignores what follows, so it still loads a
  version 6 layout (read from the code, not tried with an older build). Its own save drops
  the Dynamic block.
- Dynamic takes its range from the previous paint of the line chart. The first paint after
  start-up has none and used the graph's scaling mode. In the test the next paint came 8
  seconds later, with the screenshot. The line chart now asks for one more paint when its
  range changed while Dynamic is in effect. That also covers a new day and a zoom without
  mouse movement. The repeat paint finds the same range, so it does not loop.
- `roundY()` now applies Dynamic only while "Allow YAxis Scaling" is on. Before, Dynamic
  stayed in effect after the preference was turned off, with its menu item hidden. The saved
  flag is kept, so Dynamic returns when the preference is turned on again.
- A graph whose visible data is all zero or negative never updates the Dynamic range
  (`actual_max_y > 0` in `gLineChart::paint()`). Not changed.
- Follow-up, same day: the Modern graph menu ticked both the scaling mode ("Default scale")
  and "Dynamic scale", which read as two modes at once. While Dynamic is in effect only
  Dynamic is ticked now; the mode's tick returns when Dynamic is switched off
  (`gGraphView.cpp`, where the menu is filled).
- Checked on Windows 11 with a test instance: a layout with Dynamic on for Flow Rate and
  Pressure came up with both graphs on their Dynamic range (screenshot and log), one repeat
  paint and no more; the flag was still in the layout after exit; with the preference off
  both graphs used their scaling mode and the flag was kept; a version 5 layout loaded with
  its scaling modes unchanged. Not checked: switching Dynamic on by hand and restarting, a
  day change, a saved named layout, a clone open at exit, Linux and macOS.

## 2026-11-27 - Modern graph menu: "Override scale..." asked for Override a second time

**Files:** `oscar/Graphs/gGraphView.cpp`, `oscar/Graphs/gGraphView.h` (`MinMaxWidget`,
`gGraphView::updateScaleTicks()`, `populateMenu()`, `arrangeCardMenu()`),
`oscar/Graphs/gGraph.cpp` (`autoFitRange()`)

**Symptom:** In the Modern graph menu, "Override scale..." opened a panel whose Min and Max
were greyed until "Override" was picked again from a "Scaling Mode" list. That list also
repeated Auto-Fit and Defaults, which are items of the menu itself.

**Root cause:** The Modern menu reused the Classic menu's Y-axis panel unchanged. In Classic
the mode list is the only way to choose a mode, so it belongs there.

**Fix:** In the card look the panel has Min, Max and reset only, always enabled. A click in
Min or Max, a change to either, or reset switches the graph to Override with the values
shown. "Override scale..." is ticked while the graph is on Override. Classic is unchanged.

**Non-obvious:**
- Opening the panel does not select Override: a sub-menu opens on hover, and that would
  change a graph's scale by passing the mouse over the item.
- With no Override range set yet, the panel shows the Auto-Fit range to start from. It is
  only displayed; it becomes the graph's range when Override is selected.
- `gGraph::autoFitRange()` is the Auto-Fit part of `roundY()` moved into its own function.
  The panel needs that range without the old trick of switching the graph to Auto-Fit and
  back, which also switches Dynamic off.
- Selecting Override switches Dynamic off, as picking any mode does.
- Compiled on Windows (MSVC, Qt 6.12). The menu needs a mouse, so the behaviour was left to
  the developer to check by hand.

---

## 2026-11-27 - Calculated respiratory values: Ti and Te of implausible breaths, unused list entries (MR !87 follow-up)

**Files:** `oscar/SleepLib/calcs.cpp` (`FlowParser::calc()`), `oscar/tests/flowparsertests.cpp/.h` (new),
`oscar/oscar.pro`

**Symptom:** After MR !87 a breath with an inspiration longer than 10 s got no tidal volume, but its
inspiratory and expiratory times were still written. On a 5 Hz Weinmann device the nightly maximum Ti
was 10.4 s (median of 39 sessions), up to 31.4 s. The respiratory rate and tidal volume lists also
kept unused entries after their last value.

**Root cause:**
1. The 10 s test came after the Ti and Te calculation.
2. Both lists are sized to the number of breaths before the loop, and MR !87 made it possible to
   write fewer values than that.

**Fix:** The test now comes first: such breaths get no Ti, Te, tidal volume or minute ventilation, and
stay out of the smoothing of the values that follow. At the end of `calc()` the respiratory rate and
tidal volume lists are resized to the values written.

**Non-obvious:**
- Te is skipped for the same breaths only. Long expirations remain: during an apnea the flow stays
  just below the zero line, so the "breath" around it has an expiration of 10-30 s. On the test device
  the nightly maximum Te stayed at about 10 s (up to 15.9 s). Whether such pauses belong in Te is left
  open.
- A smoothed Ti of up to 8.6 s remains on the test device, from inspirations of 5-10 s.
- The unused entries were stored as well: the database writes the whole list
  (`EventDataRepository::serializeEventList()`), not `count()` values, so nights imported between
  MR !87 and this change have respiratory rate and tidal volume data that ends in unused zeros. Loading
  reads only `count()` values, so those nights are read correctly. (Corrected after the merge: this
  entry first said the unused entries were only in memory.)
- As with MR !87 the values are calculated at import; nights imported earlier keep their values until
  they are imported again.
- Checked: on Linux (Qt 6) the new FlowParserTests (synthetic breathing at 5 Hz and 25 Hz) pass, and
  fail with `calcs.cpp` as it was before this change and as it was before MR !87; all 61 test suites
  pass (654 passed, 8 skipped). 31 daily cards of one Weinmann SOMNObalance e (5 Hz, 39 sessions with
  flow data) imported with and without the change: 171 of 287,661 breaths lose Ti and Te, the median
  nightly maximum Ti goes from 10.4 to 6.1 s (largest 31.4 to 8.6 s), the maximum Te stays at 10.1 s
  (largest 15.9 s), and respiratory rate, tidal volume and minute ventilation are the same in every
  session. Not checked: real data from a 25 Hz device, Windows, macOS.

---

## 2026-11-27 - ResMed: a session recorded with the SD card out was dropped (GitLab #425)

**Files:** `oscar/SleepLib/loader_plugins/resmed_loader.cpp/.h` (`ResDayTask::run()`,
`ResDayTask::saveSummaryOnlySession()` new, `ResmedLoader::maskPairsWithoutData()` new,
`ResmedLoader::checkSummaryDay()`), `oscar/SleepLib/day.cpp/.h` (`Day::summaryOnly()`),
`oscar/tests/resmedtests.cpp/.h`, `oscar/tests/daytests.cpp/.h` (new), `oscar/oscar.pro`

**Symptom:** A night with several sessions, one of them recorded while the SD card was out of the
device, showed only the sessions that had DATALOG files. The card-out session's usage was missing.
Reproduced with a three-session night whose middle session's files were removed: 6.77 hours and two
sessions, where the untouched card gives 7.15 hours and three.

**Root cause:** `ResDayTask::run()` built sessions only from groups of files. A mask-on/off pair in
STR.edf that got no files was skipped (`if (ovr.filemap.size() == 0) continue;`). Summary-only
sessions were created from STR.edf only when the day had no files at all.

**Fix:**
1. After the sessions with files, each STR pair that has no data is imported as a summary-only
   session, built the same way as on a day with no files (settings from STR, event counts = the
   day's index x the session's hours).
2. `maskPairsWithoutData()` decides which pairs those are: a pair has data when its midpoint lies
   inside a group of files or inside a session already stored for the day.
3. `Day::summaryOnly()` is now true only when a kind of device has sessions on the day and none has
   detail. Before, one summary-only session made the whole day summary-only.
4. `checkSummaryDay()` passes the sessions it keeps to the task, and re-imports a day when the
   files of a stored summary-only session turn up.

**Non-obvious:**
- Without 3, fix 1 would have made things worse: the night would be drawn grey in the Overview
  usage chart, lose its median and upper pressure in the pressure chart, be left out of range
  percentiles (`Profile::calcPercentile()`), and be purged and re-imported at every import
  (`checkSummaryDay()`'s first branch).
- 3 is shared code. Philips nights that mix sessions with and without detail
  (`prs1_loader.cpp` marks sessions one by one) are no longer treated as summary-only days either.
  `Insights::qualityFlags()` has its own any-session test and is unchanged.
- The stored-session test in 2 is for swapped SD cards (#376): the second card's STR.edf lists the
  first card's session, whose files are not on it. Without the test that session would be imported
  again as a summary-only session with the same session id, over the stored one.
- The midpoint is used, not any overlap, because STR times are whole minutes: a neighbouring
  session's files can run a few seconds into the pair.
- The event counts of the card-out session are an estimate (the day's index applied to its hours),
  as they are for every summary-only session.
- No loader version change. Only new imports change; a night already imported without its card-out
  session gets it after a purge and re-import, or a rebuild.
- Checked: new unit tests fail before the change and pass after (the card-swap test was shown
  to fail with the stored-session check taken out); all 62 suites pass (663 passed, 9 skipped) on Windows, MSVC,
  Qt 6.12. Batch imports of one series 11 card: untouched card, identical sessions before and after
  the change; middle session's files removed, three sessions with the middle one summary-only, and
  7.15 hours for the night; the same card imported again, no new sessions; night split over two
  cards, imported in either order, three detailed sessions and no duplicate. The night with the
  removed files was then looked at in the GUI on Windows: Daily looks right, and the card-out
  session shows in Overview's session times graph. Not checked: S9 and series 10 cards, a real
  card-out night, Linux, macOS.

## 2026-11-27 - Statistics: measurement rows with nothing recorded showed as rows of zeros (GitLab #436)

**Files:** `oscar/statistics.cpp` (`Statistics::GenerateCPAPUsage()`, `isMeasurementRow()` new),
`oscar/SleepLib/session.cpp/.h` (`Session::channelHasRecordedData()` new),
`oscar/SleepLib/day.cpp/.h` (`Day::channelHasRecordedData()` new),
`oscar/SleepLib/profiles.cpp/.h` (`Profile::channelHasRecordedData()` new),
`oscar/tests/daytests.cpp/.h`

**Symptom:** The Statistics page showed pressure rows that were 0.00 in every column, e.g. both
Pressure and Pressure Set in a profile that has had devices of two makes, one of them all zeros.

**Root cause:** A row was left out only when no device of the profile had ever had the channel
(`Profile::channelAvailable()`). Whether anything was recorded in the dates the page covers was
never looked at, and a period without data prints as 0.00.

**Fix:**
1. A CPAP measurement row (average, minimum, maximum, percentile, time over a threshold) is left
   out when nothing was recorded on its channel on any day the columns cover between them.
2. "Recorded" is decided per session by `Session::channelHasRecordedData()`: a count above zero,
   a filled event list, or a summary that is not all zero.
3. A subheading is written only when a row follows it, so a group whose rows are all left out
   (e.g. Leak Statistics) does not leave its subheading behind.

**Non-obvious:**
- The test is not "the values are zero". A channel with samples that are all zero is a recording
  (a night with no leak, no flow limitation) and its rows stay.
- `Day::channelHasData()` could not be used: it is true for any channel stored with the session,
  and some loaders store a channel they created and never filled (count 0, all summaries 0).
- Event rows (per-hour indices) are unchanged: zero events in a period is a result.
- The Oximeter section is not changed by this fix; it had a fault of its own, see the #439
  entry below.
- The decision is per row, over all columns together. A row that stays can still show 0.00 in a
  column whose period has no data for it.
- Not fixed here, seen while testing (GitLab #438): over a period that mixes days with and without a channel,
  `Profile::calcWavg()` divides by the hours of all days and `Profile::calcMin()` takes 0 from the
  days without it, so the average is too low and the minimum is 0.00.
- Checked: three new unit tests; all 62 suites pass (669 passed, 9 skipped) on Windows, MSVC,
  Qt 6.12. In the GUI on Windows with a test profile whose older nights have empty pressure and
  leak channels: with real data in the last year the page is as before; with only the empty nights
  in range the Leak and Pressure groups are gone, subheadings included, and the event rows remain.
  Not checked: a profile with two makes of device, Monthly, 90 Days and Date Range modes with a
  hidden row, the printed report, Linux, macOS.

---

## 2026-11-27 - Statistics: Oximeter section showed CPAP day counts and zeros (GitLab #439)

**Files:** `oscar/statistics.cpp` (`Statistics::GenerateCPAPUsage`,
`StatisticsRow::oximetryValue`), `oscar/statistics.h`, `oscar/SleepLib/day.cpp`
(`Day::hasRecordedOximetry`, `Day::oximetryHours`), `oscar/SleepLib/profiles.cpp`
(`Profile::oximetryDays`), `oscar/tests/daytests.cpp`

**Symptom:** The Oximeter Statistics section appeared for a report with no oximetry in it.
"Database has N days of Oximetry Data" gave the number of CPAP days, the usage rows repeated
the CPAP counts, and every SpO2 and pulse row showed 0.00.

**Root cause:** The section picked one device type to work from. With no oximeter-device day
in the report range, and SpO2 or Pulse available anywhere in the profile, it used CPAP days
instead (the fallback added for CPAP devices that record their own oximetry, #98) without
checking that those days held any oximetry. Two ways to get there: a range that holds none of
the oximeter's nights, and a profile whose only oximetry is filed under a device that is
neither an oximeter nor a CPAP device. Present since 2.0.0.

**Fix:**
1. The section works from the days on which an enabled session recorded SpO2 or pulse,
   whichever device the session belongs to (`Profile::oximetryDays()`).
2. The "Database has N days" line, the usage rows and the section's presence all count those
   days; the section is left out when the report range has none.
3. `StatisticsRow::oximetryValue()` makes the same sums as the `Profile::calc...()` functions,
   over those days. `StatisticsRow::value()` lost its device-type override.
4. An SpO2 or pulse row is left out when the nights shown have only the other one (the #436
   rule), and a column shows "-" for the one a night does not have.

**Non-obvious:**
- Oximetry hours for the per-hour indices are the hours of the device types that recorded it
  that night (`Day::oximetryHours()`), which keeps the figures for an oximeter, and for a CPAP
  device with its own oximetry, what they were.
- For a CPAP device that recorded oximetry on some nights only, the old fallback counted and
  averaged over every CPAP night. Those figures change; the new ones are over the nights with
  oximetry.
- `Machine::type()` reads the device's info, not the type its constructor sets, so a device
  made directly in a test is of type 0 until `setType()` is called. A Day refuses a second
  device of one type, so the oximeter session of `testOximeterDoesNotCountAsDetail` was never
  added and the test passed without testing anything. It sets the types now.
- The Classic Welcome page has a similar CPAP fallback for its "most recent oximetry" line
  (`Welcome::GenerateOxiHTML`). Not looked into here.
- Checked: two new unit tests; all 62 suites pass (671 passed, 9 skipped) on Windows, MSVC,
  Qt 6.12. In the GUI on Windows, with a temporary log line comparing the old device-type
  figures with the new ones on a profile with two oximeters (48 nights): all 253 cells the same
  in Standard, Monthly and Date Range modes, and the header's 48 days agrees with a count made
  in SQL. On a profile whose two nights of oximetry are filed under a position device: 90 Days
  report, no section; Standard and Monthly, "2 days" with figures in the columns that hold
  them and "-" elsewhere.
  Not checked: a CPAP device with its own oximetry (no such data to hand), the printed report,
  Linux, macOS.

---

## 2026-11-27 - 1.7.1 profile import: sessions of a device without a serial number stored under another device (GitLab #440)

**Files:** `oscar/profileimporter.cpp` (`ProfileImporter::matchMachineFolder`,
`ProfileImporter::findMachineByFolderName`), `oscar/profileimporter.h`,
`oscar/tests/profileimporttests.cpp`

**Symptom:** After a profile was imported from OSCAR 1.7.1, an oximeter without a serial
number had no sessions, and its nights were stored under the profile's position sensor, which
has no serial number either. Everything that goes by device type then treated the profile as
having no oximeter nights (this is how #439 was found).

**Root cause:** `findMachineByFolderName()` matches each device folder of the old profile to a
device of the new one. 1.7.1 names the folder `<loader>_<serial>`, or `<loader>_<id in hex>`
for a device without a serial number (`Machine::getDataPath()`). For the second form:
1. the serial test compared the hex id from the folder name with the serials: no match;
2. the hex id test compared the device's hex id with the whole folder name, loader prefix
   included: never a match;
3. the last test, "the folder name contains the device's serial or hex id", is true for every
   folder when the serial is empty, so the first device without a serial took the folder.
Devices are loaded in brand order (`MachineRepository::findByProfile()`), so every such folder
went to the device without a serial whose brand sorts first.

**Fix:** The matching moved to the static `ProfileImporter::matchMachineFolder()`. It first
tries the exact name 1.7.1 would have given each device's folder. The looser tests that follow
compare the hex id with the part after the underscore as well, and leave a device without a
serial number out of the serial tests.

**Non-obvious:**
- Any 1.7.1 profile with two or more devices without a serial number was affected: oximeters,
  position sensors and sleep-stage devices imported from files usually have none. With one such
  device the old test happened to give the right answer.
- Profiles already imported are not repaired. The sessions are complete, only filed under the
  wrong device; importing the 1.7.1 profile again puts them right.
- The importer already logs "Machine ID does not match" for each session whose file names a
  different device from the one it is being stored under. That line appears for the misfiled
  sessions, and is the thing to look for in a log from an affected import.
- Not changed: the last resort (a folder nothing matches goes to the profile's only CPAP
  device) and the second, process-of-elimination pass in `loadSessionsFromFiles()`.
- Checked: four new unit tests, three of which fail with the old rules; all 63 suites pass
  (677 passed, 9 skipped) on Windows, MSVC, Qt 6.12. A trimmed copy of the affected 1.7.1
  profile (journal, oximeter and position folders) imported into an empty data folder through
  `ProfileImporter::importProfile()`: with the old rules the oximeter got 0 sessions and the
  position sensor 3; with the fix 2 and 1, and no "Machine ID does not match" lines.
  Not checked: an import through the GUI, a full-size profile, Linux, macOS.

---

## 2026-11-27 - Statistics: five calculation faults found in a review against real data

**Files:** `oscar/statistics.cpp` (`firstGoodDay()`, `formatTime()`,
`Statistics::updateRXChanges()`, `StatisticsRow::oximetryValue()`, `StatisticsRow::value()`),
`oscar/SleepLib/profiles.cpp` (`Profile::calcWavg()`), `oscar/tests/daytests.cpp/.h`

**Symptom:** A review of the Statistics page against a profile with an AirCurve 10 and a Viatom
oximeter (every row recalculated from oscar.db and compared) found:
1. Date Range mode: the default "Everything" column started 5/23/20, the first oximetry night,
   instead of 2/17/20, the first CPAP night (1947 days and AHI 0.63 instead of 2043 and 0.68).
   The same range clamped a device's First Use in Device Information.
2. Averages on nights with both CPAP and oximetry were off: Avg Pulse 30 days 50.10 (49.77),
   last year 55.88 (56.02); Avg SpO2 6 months 96.48 (96.41); Avg Pressure 30 days 11.42 (11.41).
3. Average and Median Hours per Night could show a minute low (07:01 for 7 h 1.6 min).
4. Changes to Device Settings: the first night of a settings period counted oximetry hours.
5. "% of time above Leak Rate threshold" used a threshold that is 0 unless the Daily page has
   set it, which it does only while "Show leak redline" is on.

**Root cause:**
1. `firstGoodDay()` returned the later of the first CPAP and first oximetry day (`qMax`).
2. `Profile::calcWavg()` weighted each day by `day->hours()`, which covers every device used
   that night, and `StatisticsRow::oximetryValue()` (#439) copied that weighting.
3. `formatTime()` truncated to the minute.
4. The branch of `updateRXChanges()` that creates a new record used `day->hours()`; the others
   use `day->hours(MT_CPAP)`.
5. `SC_ABOVE` read `schema::channel[code].upperThreshold()`, which `Daily` sets to the leak
   redline or to 0.

**Fix:**
1. `qMin`.
2. `calcWavg()` weights by `day->hours(mt)` (`day->hours()` for `MT_UNKNOWN`);
   `oximetryValue()` weights by `day->oximetryHours()`, as its indices already did.
3. Round to the nearest minute.
4. `day->hours(MT_CPAP)`.
5. For Leak, use `p_profile->cpap->leakRedline()`; a threshold of 0 or less shows "-".

**Non-obvious:**
- `calcWavg()` is also used by the Welcome page leak averages and the Overview range figures,
  which get the same correction.
- #438 (days without the channel still add their hours, minimum 0.00 in mixed periods) is in the
  same function and is not touched here.
- `testOximetryStatisticsUseOximetryNights` expected 63.33 for a pulse average, the value the
  old weighting gives for a night of 1 h CPAP plus 1 h oximeter. Pulse was recorded for 1 h each
  night, so it is now 65.00.
- Finding 4 did not affect the reviewed profile: none of its settings periods starts on a night
  with oximetry.
- Checked: two new unit tests (weighting by device hours, rounding) and the corrected
  expectation above; all 63 suites pass (681 passed, 7 skipped) on Linux, GCC, Qt 6.4.2. The
  Statistics page of the reviewed profile was written out in all four report modes and every
  row compared with figures recalculated from its oscar.db: all match, including Date Range
  "Everything" from 2/17/20 (2043 days, AHI 0.68). Time above the leak redline is unchanged
  for that profile, whose redline is shown. Not checked: finding 4 on real data (no settings
  period there starts on an oximetry night), "Show leak redline" off, the printed report,
  Windows, macOS.

---

## 2026-11-27 - session_channels.count stored summary-only event counts as whole numbers

**Files:** `oscar/database/session_channels_repository.cpp/.h` (`SessionChannelData::count`,
`SessionChannelsRepository::restoreSummaryOnlyCounts()` new), `oscar/SleepLib/session.cpp/.h`
(`Session::StoreToDatabase()`, `Session::LoadFromDatabase()`, `Session::restoredEventCount()`
new), `oscar/SleepLib/profiles.cpp/.h` (`Profile::repairSessionChannelCounts()` new,
`STR_PREF_SessionChannelCountsRepaired`), `oscar/SleepLib/day.cpp` (comment),
`oscar/tests/summarystatisticstests.cpp/.h`

**Symptom:** For summary-only sessions (ResMed nights with STR.edf only), SQL over
`session_channels.count` undercounted events: in the reviewed profile, 291 rows of 288 summary-only
sessions summed to 61 events where the indices give 143. A night of five sessions at 0.1-0.2/h,
4 events by the device's daily index, summed to 0. The same nights also had other counts after a
restart (112 events, rounded per session) than when they were imported (143).

**Root cause:** A summary-only session's count is estimated as index x hours (0.1/h over 2.8 h is
0.28 events). `SessionChannelData::count` was an `int`, so the value was truncated, and since #287
rounded, per session, on store; `LoadFromDatabase()` then restored it as `qRound(cph x hours)`.
Rounding each session to a whole event loses every session under half an event.

**Fix:**
1. `SessionChannelData::count` is a `double`; the store writes `m_cnt` as it is and the load
   reads it back with `toDouble()`. The column keeps its INTEGER declaration: SQLite stores a
   value that is not a whole number as REAL in it, so no schema change is needed and older
   builds still open the database.
2. `LoadFromDatabase()` restores a summary-only count as cph x hours unrounded, through
   `Session::restoredEventCount()`, which snaps a result within 0.01 of a whole number to it (a
   loader that stores count / hours as the index, such as ICON, gets its whole count back).
3. One-time repair on profile load (`Profile::repairSessionChannelCounts()`, flag
   `SessionChannelCountsRepaired`): rewrites `session_channels.count` of summary-only sessions
   from cph x `session_summaries.hours_used` in SQL, then recalculates the daily_summaries rows
   of the days that have a summary-only session.

**Non-obvious:**
- The count columns of session_summaries and daily_summaries are left as #287 made them: whole
  numbers, rounded. They are per-session and per-day totals of a kind that reads as a number of
  events; the fractional value is kept in session_channels.
- Sessions with detail data are untouched: their counts are whole numbers already, and the
  repair only takes summary-only sessions with an index.
- Effect on the reviewed profile's Statistics page: 31 more events over about 15,000 hours
  moved the Date Range "Everything" AHI from 0.68 to 0.69, and February 2026's OA index in the
  Monthly report from 0.24 to 0.25. Daily AHI of summary-only nights moves to what the device's
  indices give, e.g. 2021-10-20 from 0.46 (per-session rounding) to 0.40.
- Checked: three new unit tests (restoredEventCount, store and reload of a 0.28 count, repair of a
  count stored as 0); all 63 suites pass (684 passed, 7 skipped) on Linux, GCC, Qt 6.4.2.
  A copy of the reviewed profile opened with the fix: the repair rewrote 291 session_channels
  rows and 79 daily summaries and set its flag; the summary-only AHI events in session_channels
  went from 61 to 142.97; sessions with detail data were unchanged (same total, no fractional
  counts); the Standard and 90 Days reports were identical to before, the others changed as
  above. Not checked: ICON or PRS1 summary-only data, a backup restored from before the fix,
  Windows, macOS.

---

## 2026-11-27 - Statistics: averages too low and minimum 0.00 when a period mixes nights with and without a channel (GitLab #438)

**Files:** `oscar/SleepLib/profiles.cpp` (`Profile::calcWavg()`, `calcMin()`, `calcMax()`),
`oscar/SleepLib/day.cpp` (`Day::wavg()`, `Day::Min()`, `Day::Max()`), `oscar/statistics.cpp`
(`StatisticsRow::value()`), `oscar/tests/daytests.cpp/.h`

**Symptom:** See #438: a Statistics column whose period mixed nights with data for a channel and
nights without showed an average that fell as the period grew (Average Pressure 7.29 / 3.45 / 1.80
on a test profile whose pressure never changed) and a minimum of 0.00.

**Root cause:** `calcWavg()`, `calcMin()` and `calcMax()` took every day that passed
`!day->summaryOnly() || day->hasData(code, ...)`, which a day with detail data passes whether or not
it has the channel. Such a day added its hours to the average's divisor and 0 to the total, and
gave `calcMin()` a 0. The same happened one level down: `Day::wavg()`, `Min()` and `Max()` took
every session with the channel in its summaries, including a channel a loader created and never
filled (count 0, all summaries 0), so a night mixing such a session with a real one had its average
halved and its minimum 0.

**Fix:**
1. The three period functions leave out a day with nothing recorded on the channel
   (`Day::channelHasRecordedData()`, #436).
2. The three day functions leave out a session with nothing recorded on it
   (`Session::channelHasRecordedData()`).
3. `StatisticsRow::value()` shows "-" for a measurement row (average, minimum, maximum,
   percentile, time over or under a threshold) when nothing was recorded on the channel in the
   column's period, as the Oximeter section does, instead of 0.00.

**Non-obvious:**
- A channel whose samples are all zero (a night with no leak) is a recording and still counts:
  "recorded" means samples or a non-zero summary, not non-zero values.
- Callers checked: Statistics; Overview summary charts (`gSummaryChart`, Calc_Min/Calc_Max); range
  figures (`rangefigures.cpp`, middle value, and its "calcMax > 0" channel test, which cannot change:
  a left-out day only ever supplied 0); Welcome leak averages; and the day-level users (Daily
  details, line charts, Overview graph, daily_summaries). All want the nights or sessions without
  the channel left out. Over a night that has nothing recorded the day functions still return 0.
- `calcAvg()` is not affected (a day without the channel adds 0 to sum and count).
  `calcPercentile()` is not affected either: a channel never filled has no value histogram, so it
  adds nothing.
- `calcWavg()` weights a night by the device type's hours even when only some of its sessions
  recorded the channel; `Day::wavg()` itself now averages over those sessions only.
- Checked: two new unit tests (a period with a night that has the channel stored but never
  filled and a night without it: average 10 and minimum 8 where they were 3.33 and 0, and "-" for a
  column with neither; a night with one filled and one empty session: average 10 and minimum 8
  where they were 5 and 0); all 63 suites pass (686 passed, 7 skipped) on Linux, GCC, Qt 6.4.2.
  The Statistics page of a profile with an AirCurve 10 and a Viatom oximeter, written out in all
  four report modes, is identical to before the fix: its nights without detail data are
  summary-only and were already left out. Not checked: the #438 test profile itself, a profile
  with two makes of CPAP, the Overview charts by eye, Windows, macOS.

---

## 2026-11-27 - Weinmann week data: events of older nights imported as events of the night

**Files:** `oscar/SleepLib/loader_plugins/weinmann_loader.cpp` (`OpenCard()`, `wmReadCardNights()`),
`Notes/Formats/Lowenstein/WEINMANN_LOADER.md`

**Symptom:** Nights known only from week data had far more events than the device counts. On one
SOMNObalance e, 55 such nights had an AHI of 2.92 per hour in OSCAR against an RDI of 1.80 in the
device diary (`WM_DIARY.CSV`). For 30 nights that the cards also hold as day data, the week data gave
689 apneas and hypopneas where the day data has 413, and up to twice the flow limitations and epochs.

**Root cause:** The event slot of a week record holds 460 events (+110), but only the number at +78
belongs to the day. The device reuses the slot 60 days later without clearing it, so the rest of it
still holds events of older nights, up to an `FF FF` end marker. The loader read up to the end marker
and imported the leftover events whose times fell inside a session.

**Fix:** The events of a week record are read up to the count at +78. A count larger than the slot
marks the record as damaged, in `OpenCard()` and in `wmReadCardNights()`.

**Non-obvious:**
- The leftover entries outnumber the real events: 263,323 against 119,977 in the 1920 week records
  of 32 cards. The end marker follows the events of the day directly in only 13 records.
- The other counts of the record (+68 sessions, +70/+72/+76 pressure and leak minutes, +74 snore
  bits) and the slot sizes (+100 ... +110) are described in WEINMANN_LOADER.md. The loader still takes
  the session lengths from the I/O table.
- RERA and artefacts are still not imported from week data; the comparisons leave them out.
- `weinmann_data_version` stays at 3: an upgrade would purge the device and rebuild it from the card
  backups, which exist only since MR !88, so most users would lose nights. Week-only nights imported
  before keep their extra events until Rebuild CPAP Data and an import of the saved cards.
- Checked: on Linux (Qt 6) with 31 daily cards of one SOMNObalance e. The newest card alone (week data
  for 30 nights that the other cards hold as day data): 411 apneas and hypopneas against 413 from the
  day data, flow limitations and epochs the same, 28 of 30 nights identical; the other two miss one
  event in the last minute, because a week session ends about a minute before the day record. All 31
  cards: the 34 nights with day data are unchanged, and the 55 week-only nights match the device
  diary (AHI 1.79 against RDI 1.80 per hour, each night within 0.3). Not checked: other devices or
  firmware versions, Windows, macOS.

---

## 2026-12-07 - Share and privacy backup: a line break or backslash in a preference broke the package (GitLab #492)

**Files:** `oscar/database/backup/profile_backup.cpp` (`exportPrivacyTable()`,
`exportPrivacyPreferences()`), `oscar/database/backup/sql_exporter.h` (`escapeValue()` made public),
`oscar/tests/backuppackagetests.cpp/.h`

**Symptom:** A share, or a backup made with "Replace personal information with blanks", of a
profile with a line break in a text value could not be restored: restore stops with "Line N of
profile_preferences.sql could not be read; the package may be damaged." The usual case is two or
more lines in the CPAP notes box of the profile (preference `CPAPNotes`). A backslash in a value
would come back wrong instead (`\n` as a line break, `\\` as one backslash).

**Root cause:** Privacy mode wrote `user_info`, `doctor_info` and `profile_preferences` with its own
formatting code, which only doubled single quotes. An ordinary export goes through
`SqlExporter::escapeValue()`, which also writes a backslash as `\\` and a line break as `\n`; restore
undoes exactly that and reads one statement per line. So a privacy package held a statement split
over two lines, which restore rejects.

**Fix:** Both privacy writers format every value with `SqlExporter::escapeValue()`, as an ordinary
export does.

**Non-obvious:**
- An ordinary backup was never affected; only the two privacy writers had their own formatting.
- A share is always made in privacy mode, so every share went through them.
- A package made before the fix cannot be repaired by restore; it has to be made again.
- The old code wrote `profile_preferences.blob_value` as quoted text; it now goes out as a hex
  literal, as in an ordinary export.
- Checked: unit test `BackupPackageTests::testPrivacyBackupKeepsBackslashAndLineBreak` (privacy
  backup, then restore). Before the fix restore failed with "Line 103 of profile_preferences.sql
  could not be read"; after it the value comes back unchanged. Not checked: in the running app.

---

## 2026-12-07 - "Time over leak redline" in the thousands of percent on some ResMed nights (GitLab #494)

**Files:** `oscar/SleepLib/session.cpp` (`Session::first(ChannelID)`, `last(ChannelID)`,
`timeAboveThreshold()`); `oscar/tests/thresholdtimetests.cpp`, `.h`.

**Symptom:** One night's Daily page showed 6772.160 % of time over the leak redline, and the
Statistics page (and a printed report) showed 233.75 % of time above the leak threshold for the
30 days that held that night. The leak graph of the night was normal.

**Root cause:** Two faults that needed each other.
1. `Session::first(ChannelID)` took the lowest first time of the channel's event lists. An empty
   list reports 0, so a channel with an empty list got 0 as its first time, and that was saved
   (`session_channels.first_time`). The ResMed loader leaves an empty list when a session's data
   ends on an out of range value (`buildEventList()` starts a new list that nothing is added to);
   here the leak rate peaked at 118.8 L/min just before the end. Empty lists are not saved, so
   after a restart only the 0 was left.
2. `Session::timeAboveThreshold()` scales the share of readings above the threshold by the
   channel's first-to-last span. With a first time of 0 the span was about 52 years, so a few
   seconds of high leak became some 586 hours.

**Fix:**
- `first(ChannelID)` and `last(ChannelID)` skip empty lists.
- `timeAboveThreshold()` keeps the channel's span inside the session's own start and end, so
  sessions already saved with a first time of 0 give the right figure without a re-import.

**Non-obvious:**
- In a test database, 66 of 14,666 ResMed sessions had 0 as the first time of the leak
  channel, from 2018 to 2024. Counting every channel with readings (event flags included),
  421 ResMed sessions and 3 of 70 CMS50 sessions had one; no BMC or Viatom session did. The
  session looked at had one stored leak list, with a correct first time.
- The stored 0 is not repaired; nothing else uses it as a time (`Day::first()` and the graphs
  treat 0 as "none").
- The span scaling dates from the 2.1.0 fix for the 1000x leak percentage on waveform leak
  channels, so 2.1.0 and 2.1.1 have this fault too.
- The ResMed loader still leaves the empty list; it was not changed.
- Checked: `ThresholdTimeTests` (4 cases; all failed before the fix, with 2,575,758 minutes
  where 0.3 was expected). The night's stored time weights, put through the old and the new
  calculation outside OSCAR, give 6772.159 % and 0.173 %. Not checked: in the running app.

## 2026-12-08 - Modern Daily page, Statistics card: bold on the wrong text

**Symptom:** On the Modern Daily page the Statistics card's column titles looked unbolded in
dark mode, and "Time over leak redline" was plain with its percentage in bold: the reverse of
the Classic page.

**Root cause:** Two choices in `DailyDetailsPanel::statisticsCard()`, not a font fault.
1. The column titles were bold but drawn in `Theme::Role::Ink2` (text moved 28 % towards the
   surface). On a dark surface, bold in that grey reads as lighter than the white rows under it.
2. The lines under the table ("Total time in apnea", "Time over leak redline", ramp times) had a
   plain label and a bold value, in light and in dark mode alike. Classic has it the other way.

**Fix:** The column titles use `Role::Ink`. The lines under the table follow Classic: label
bold and value plain, with the two ramp lines' labels plain.

**Non-obvious:**
- The fonts were the same in both modes; screenshots of the old build show the same weights
  in light and dark. Light mode only looked right because dark grey bold on white still
  reads as bold.
- Checked: screenshots of the running app in dark and light mode, before and after.
