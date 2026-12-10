# Missing Profile Folder Prompt Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A profile that is in the database but has no folder can be opened and edited after
the user agrees to an empty folder, and the Profiles page shows sensible information for it.

**Architecture:** One new function, `Profiles::Load()`, loads a single profile by name and is
the only place that decides "folder there / missing / create it". `Profiles::Scan()` calls it
for every row. The Profiles page asks the user through `ProfileSelector::ensureProfileLoaded()`,
which Open and Edit both go through.

**Tech Stack:** C++17, Qt 6 Widgets, QtTest, SQLite through the existing repositories.

**Spec:** `Notes/Design/2026-12-08-missing-profile-folder-prompt.md`. GitLab issue #495.

**Outcome (2026-12-08):** Tasks 1 to 3 done as written, with two changes. `updateDiskSpaceInfo()`
takes the profile's name, because the panel is also filled for a row that is not the current
one. The prompt and the panel are covered by a new suite, `ProfileSelectorTests`, which
answers the question itself, so only hand checks 4 (Edit) and 5 (read-only folder) remain.

## Global Constraints

- Qt 6 only, no `#if QT_VERSION` guards, no platform-specific APIs.
- Doxygen comments on every new function and file; new files carry
  "Copyright (c) 2026 The OSCAR Team".
- New `tr()` strings in the context of the class that shows them (`ProfileSelector`).
- Batch mode never shows a message box and never creates a folder.
- `Profiles::Scan()` loads exactly the profiles it loads today.
- No commit without the lead developer's OK. One commit at the end, body ends `Closes #495`.
- Do not edit `Htmldocs/release_notes.html`.

## Review Focus

1. Folder copied in while OSCAR is running: Open loads it with no prompt (Task 1 test 3).
2. The whole `Profiles` directory is absent, not just the profile's folder: Create makes both
   levels (Task 1 test 2 removes the parent first).
3. Cancel at the prompt: database status, the list, the open profile and the buttons are as
   before (Task 1 test 1 for the data; Task 4 hand check for the page).
4. The folder cannot be created: an error message with the path, never silence (Task 4 hand
   check; `LoadCreateFailed` is not reachable portably in a unit test).
5. A profile is loaded by the prompt while another profile is open: the open profile's
   channel settings and graphs are untouched (Task 4 hand check).

---

### Task 1: `Profiles::Load()`

**Files:**
- Modify: `oscar/SleepLib/profiles.h` (namespace `Profiles`, near line 374)
- Modify: `oscar/SleepLib/profiles.cpp` (`Scan()`, near line 1835)
- Create: `oscar/tests/profileloadtests.h`, `oscar/tests/profileloadtests.cpp`
- Modify: `oscar/oscar.pro` (next to `tests/profilerenametests.cpp` and `.h`)

**Interfaces — produces:**

```cpp
namespace Profiles {
//! Outcome of Profiles::Load()
enum LoadResult {
    LoadOk,             //!< In Profiles::profiles (it was already, or it is now)
    LoadNotInDatabase,  //!< No profiles row has this name
    LoadFolderMissing,  //!< The folder does not exist and createFolder was false
    LoadBadFolder,      //!< The folder is missing and the row names no folder of its own
    LoadCreateFailed    //!< createFolder was true and the folder could not be made
};
//! Full path of the folder of the profile called name; empty if no row has that name.
QString folderOf(const QString &name);
LoadResult Load(const QString &name, bool createFolder = false);
}
```

Rules for `Load()`, in this order:

1. Name already in `profiles`: `LoadOk`, nothing else happens.
2. No row: `LoadNotInDatabase`.
3. Folder exists: if the row's status is `missing` set it to `active`; then do what the loop
   body of `Scan()` does today (construct, correct the user name, insert, `CleanupProfile()`).
4. Folder does not exist and (name is empty, or the cleaned path equals the cleaned
   `{home}/Profiles` path): `LoadBadFolder`. Status untouched, nothing created.
5. Folder does not exist, `createFolder` false: set status `missing` if it is not, return
   `LoadFolderMissing`.
6. Folder does not exist, `createFolder` true: `QDir().mkpath()`. Failure: `LoadCreateFailed`,
   status as in 5. Success: continue as in 3.

`folderOf()` uses `ProfileRepository::resolvePath(row.dataFolder, p_pref->Get("{home}/Profiles"))`,
the expression `Scan()` uses now. `Scan()` keeps its channel-store calls and its log lines and
calls `Load(data.username)` per row.

- [ ] **Step 1: Write the failing tests.** Model the suite on `profilerenametests.*`
  (`initTestCase`, `cleanupTestCase`, `folderOf`, `createProfile` copied in shape). Add a
  helper `void unload(const QString &name)` that removes the name from `Profiles::profiles` and
  deletes the object. Tests, each with its own profile name:

  1. `testMissingFolderIsReported`: create, unload, remove the folder.
     `Load(name) == LoadFolderMissing`; `Get(name) == nullptr`; row status `"missing"`; the
     folder still does not exist.
  2. `testCreateFolderOnRequest`: as 1, and also remove the whole `Profiles` directory after
     unloading every loaded profile. `Load(name, true) == LoadOk`; the folder exists; status
     `"active"`; `Get(name)` non-null with `user->userName() == name`; the row id is the one
     from before.
  3. `testFolderCopiedInIsFound`: as 1 up to `LoadFolderMissing`, then `mkpath` the folder by
     hand. `Load(name) == LoadOk`; status `"active"`.
  4. `testAlreadyLoadedIsUntouched`: create. `Load(name) == LoadOk` and `Get(name)` is the
     same pointer as before.
  5. `testUnknownName`: `Load("NoSuchProfile") == LoadNotInDatabase`;
     `folderOf("NoSuchProfile").isEmpty()`.
  6. `testNamelessRowIsRefused` (last): unload everything, remove the `Profiles` directory,
     add a row with an empty username (through `ProfileRepository::create()`, or SQL if it
     refuses one). `Load("")` and `Load("", true)` both `== LoadBadFolder`; the `Profiles`
     directory still does not exist.
  7. `testScanStillLoadsAndMarks`: two profiles, unload both, remove one folder,
     `Profiles::Scan()`. The one with a folder is in `profiles`; the other is not and its
     status is `"missing"`.

- [ ] **Step 2: Build the UnitTests kit and run `.\test.exe`.** Expected: does not compile
  (`Profiles::Load` undeclared).
- [ ] **Step 3: Implement `LoadResult`, `folderOf()` and `Load()`; make `Scan()` call `Load()`.**
- [ ] **Step 4: Run `.\test.exe`.** Expected: `ProfileLoadTests` and `ProfileRenameTests` pass.

### Task 2: Profiles page shows every listed profile properly

**Files:**
- Modify: `oscar/profileselector.cpp` (`on_selectionChanged`, `getProfileDiskInfo`,
  `on_diskSpaceInfo_linkActivated`, `on_profileView_customContextMenuRequested`)
- Modify: `oscar/profileselector.h`

**Interfaces — consumes:** `Profiles::Get()`, `Profiles::folderOf()`.
**Produces:** `QString ProfileSelector::getProfileDiskInfo(const QString &name)` (replaces the
`Profile *` overload) and `void ProfileSelector::updateDiskSpaceInfo()`.

- [ ] **Step 1: `on_selectionChanged()` fills the panel the same way for every valid row.**
  Title `tr("Profile: %1")`. Name, phone, email and address come from the `Profile` object
  when `Profiles::Get(name)` is non-null, otherwise from
  `UserInfoRepository::findByProfile(row.id)`; same strings and layout as now. The disk usage
  label is visible and set by `updateDiskSpaceInfo()`. Delete the `tr("Something went wrong")`
  branch.
- [ ] **Step 2: `updateDiskSpaceInfo()`** sets the label to the "Show disk usage information"
  link, or to the "Hide disk usage information" link followed by
  `getProfileDiskInfo(selectedProfileName())`, according to `showDiskUsage`.
  `on_diskSpaceInfo_linkActivated()` sets `showDiskUsage` and calls it.
- [ ] **Step 3: `getProfileDiskInfo(name)`** always has the row
  `tr("Database (all profiles):")` with `getDatabaseTotalSize()`. The `tr("Backups:")` row
  holds `formatSize(profile->diskSpaceBackups())` when the profile is loaded, `tr("missing")`
  when `Profiles::folderOf(name)` does not exist, and is left out in the one remaining case
  (folder copied in, profile not opened yet).
- [ ] **Step 4: Buttons and menu.** Open, Edit and Destroy are enabled whenever a row is
  selected. In the context menu, Open is enabled for a valid row that is not the open
  profile, Edit for any valid row.
- [ ] **Step 5: Build with the build-oscar skill.** Expected: compiles clean. Open and Edit
  on a profile without a folder still do nothing at this point; Task 3 adds the prompt.

### Task 3: The prompt

**Files:**
- Modify: `oscar/profileselector.h`, `oscar/profileselector.cpp`
- Modify: `oscar/mainwindow.cpp` (`OpenProfile()`, near line 708)
- Modify: `oscar/main.cpp` (batch profile check, near line 1835)

**Interfaces — consumes:** `Profiles::Load()`, `Profiles::folderOf()`, `LoadResult`.
**Produces:**

```cpp
/*! Makes sure the profile called name is loaded, asking the user to agree to an empty
    folder when its folder is missing. Shows the prompt and any error message itself.
    \return true if the profile is in Profiles::profiles on return. */
bool ProfileSelector::ensureProfileLoaded(const QString &name);
```

- [ ] **Step 1: `ensureProfileLoaded()`.** `Profiles::Load(name)` first; `LoadOk` returns true
  with no message. `LoadFolderMissing` shows a `QMessageBox` (icon Question, parent `this`):

  - Title: `tr("Profile folder not found")`
  - Text: `tr("The folder for profile \"%1\" is missing:")` + the path from
    `QDir::toNativeSeparators(Profiles::folderOf(name))`
  - Informative text, three paragraphs:
    `tr("Your sleep data is stored in the database and is not affected. The folder only holds the backup copies of SD cards made during import.")`
    `tr("If you still have this folder (for example on another computer or drive), click Cancel, copy it to the location above, then open the profile again.")`
    `tr("Otherwise OSCAR can create a new empty folder. Backups of previously imported data will not be available.")`
  - Buttons: `tr("Create Empty Folder")` (AcceptRole) and the standard Cancel, which is both
    the default and the Escape button.

  Create calls `Profiles::Load(name, true)`. On `LoadOk`, refresh the panel for the current
  row and return true. Every other outcome returns false after a warning box:
  - `LoadCreateFailed`: `tr("OSCAR could not create the folder:")` + path.
  - `LoadBadFolder`, `LoadNotInDatabase`:
    `tr("This profile has no name or no entry in the database and cannot be opened. It can be removed with Destroy Profile.")`
- [ ] **Step 2: `MainWindow::OpenProfile()`.** When the name is not in `Profiles::profiles`:
  in batch mode keep today's warning and `return false`; otherwise
  `if (!profileSelector->ensureProfileLoaded(profileName)) return false;` and look the name up
  again. This sits before the "already open / close the other profile" code, so Cancel leaves
  the open profile open.
- [ ] **Step 3: `on_buttonEditProfile_clicked()`** returns early unless
  `ensureProfileLoaded(name)`, and reads the profile with `Profiles::Get(name)` in place of
  `Profiles::profiles[name]`.
- [ ] **Step 4: Batch log line in `main.cpp`.** When `--profile` names a profile that is not
  loaded but `Profiles::folderOf(name)` is not empty, log
  `"Profile '%1' cannot be opened: its folder is missing (%2)."` in place of
  "does not exist in OSCAR database". Exit code unchanged.
- [ ] **Step 5: Build with the build-oscar skill.** Expected: compiles clean.

### Task 4: Check by hand, log, commit

- [ ] **Step 1: Hand check** on a copy of the test database with no `Profiles` directory:
  1. Start OSCAR: Profiles page; every profile selectable; panel shows its name and details;
     disk usage shows "Backups: missing" and a database size; no "Something went wrong".
  2. Open, then Cancel: nothing changes. Open, then Create Empty Folder: the profile opens
     and its folder exists.
  3. Close OSCAR, delete the folder, start OSCAR, copy an empty folder of that name in, click
     Open: opens with no prompt.
  4. With one profile open, Edit another profile that has no folder: prompt, then the edit
     dialog; the open profile's graphs and channel names are unchanged.
  5. Data folder made read-only: Create Empty Folder gives the error message with the path.
  6. Disk usage link toggles on every row and survives moving between rows.
- [ ] **Step 2: Add the entry to `Notes/Process/BUG_FIXES.md`** (issue #495) and set the
  design's status line to implemented.
- [ ] **Step 3: Ask the lead developer before committing.** Message written to a file with the
  Write tool, `git commit -F`, then `git log -1 --pretty=%B` to check it. Body ends
  `Closes #495`.
