# Opening a profile whose folder is missing

2026-12-08. Status: implemented 2026-12-08 (GitLab #495).

## Why

All of a profile's data is in `oscar.db`. Its folder under `Profiles/` only holds the backup
copies of SD cards made during import (plus a lockfile and `RXChanges.cache`, which OSCAR
recreates). Yet a profile without that folder cannot be opened, and OSCAR does not say why.
This happens when only `oscar.db` is copied to another computer or data folder, or when the
folder is deleted by hand. Copying just the database is also the quick way to set up a test.

## How it works today

- `Profiles::Scan()` (`oscar/SleepLib/profiles.cpp`) sets the row's status to `missing` and
  does not load the profile when its folder does not exist.
- The Profiles page lists every database row. For a profile that was not loaded, Open and
  Edit are disabled and only Destroy works. `MainWindow::OpenProfile()` returns false with a
  log line and shows nothing.
- New Profile refuses to reuse the name of a `missing` profile.
- Profile restore already creates an empty folder so that the restored profile can be opened.

## Design

### The prompt

Open and Edit are enabled for every profile in the list (buttons, double-click, context
menu). When the chosen profile is not loaded, OSCAR first looks for the folder again:

1. **Folder is there now** (copied in since OSCAR started): load the profile and carry on. No
   message, no restart.
2. **Folder is still missing**: show the prompt below.
3. **Create Empty Folder**: create the folder, set the status back to `active`, load the
   profile and carry on with Open or Edit.
4. **Cancel** (the default button): nothing changes. The profile stays listed.
5. **Folder cannot be created** (read-only location, disk full): an error message naming the
   path. The profile stays listed and `missing`.

Wording (path shown with the platform's separators):

> **Profile folder not found**
>
> The folder for profile "*Name*" is missing:
> *path*
>
> Your sleep data is stored in the database and is not affected. The folder only holds the
> backup copies of SD cards made during import.
>
> If you still have this folder (for example on another computer or drive), click Cancel,
> copy it to the location above, then open the profile again.
>
> Otherwise OSCAR can create a new empty folder. Backups of previously imported data will not
> be available.
>
> [Create Empty Folder] [Cancel]

Guard: a row with no name (as left by a cancelled import) resolves to the `Profiles`
directory itself. When that directory is missing the row gets no offer to create anything,
as Destroy already refuses it; it shows an error instead. When the directory exists such a
row loads as it did before.

### Where no one can answer

- **Start-up**: unchanged. A last-used profile that was not loaded is not opened
  automatically and OSCAR shows the Profiles page; the prompt comes when the user clicks
  Open. (My call: no message box before the user has done anything.)
- **Batch mode** (`--import` and the like): no prompt and no folder is created. The run
  fails as it does today, but the log says the profile's folder is missing instead of "does
  not exist in OSCAR database". A command-line switch to create the folder is left for
  later, if batch tests on a copied database turn out to need it.

### Profile information panel

The panel works for every listed profile, loaded or not: the profile's name as its title,
the name and contact details (read from the database when the profile is not loaded), and
the disk usage link. Disk usage always gives the database size. For a profile whose folder is
missing, the backups line reads "missing" in place of a size. No directions for opening are
shown; the prompt gives them when the user clicks Open.

Disk usage is one plain line per figure in a label that wraps, not a table: the panel is only
as wide as the buttons above it, and a table with the colons lined up was cut off on the right.

### Bug found on the way: "Something went wrong" stays

Selecting a profile that is not loaded writes "Something went wrong" into the label that
normally holds the "Show disk usage information" link
(`ProfileSelector::on_selectionChanged()`). Selecting a loaded profile afterwards only
rewrites that label when disk usage is switched on, so the message stays for every profile
and the link is gone until OSCAR restarts. The panel also keeps showing the previously
selected profile's name and contact details for the row that is not loaded.

Fix: the selection handler fills the panel the same way for every row (above) and always
sets the link label from the current show/hide state. The text "Something went wrong" is
removed: it tells the user nothing.

## Approaches considered

| Approach | Outcome |
|---|---|
| Ask on open, create on consent | **Chosen.** The prompt is the one moment the user can still copy the old folder in cleanly. |
| Create the folder silently at scan, tell the user once | Rejected: the user learns too late. Merging an old folder in after new imports is messy (ResMed's `STR.edf` backup then exists in both). |
| Run without a profile folder | Rejected: the lockfile, the name derived from the folder, Rename and `RXChanges.cache` all assume it, and the first import creates it anyway. |
| Developer-only switch or script | Rejected: leaves ordinary users with a profile that cannot be opened. |

## Not part of this

- Running without a profile folder.
- "Rebuild from backup". It must cope with a folder that has no backups, as it must for
  users who switch card backups off.
- Changes to `Profiles::Scan()`'s rule that the profile list is the database's.
- The New Profile name-conflict message for a `missing` profile.

## Left to the implementer

- One function in the `Profiles` namespace that loads a single profile by name (the
  per-profile part of `Scan()`), used by both `Scan()` and the prompt path, so the two cannot
  drift apart.
- Where the prompt lives (`MainWindow::OpenProfile()` or `ProfileSelector`), as long as Open
  and Edit share it and batch mode never reaches it.
- New `tr()` strings go in the context of the class that shows them.
- Unit test for the loading function: folder absent, folder created, status back to
  `active`, and the `Profiles`-directory guard. The prompt itself is checked by hand.
