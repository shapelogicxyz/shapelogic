# 0063: Save backups

**Status:** accepted (2026-12-10); built by stages E, F, G and H of
`docs/PLAN_FINISHED/FILE-REPAIRS-AND-BACKUPS-PLAN.md` (the user's items 4
and 6) and the fixes of its stage I audit (findings 2 and 4). Builds on
0057 (the list of what changed since the save: a backup says what changed
with its words), 0060 (Save never pauses a solve: a save beside a running
solve is a write of the file like any other, and backed up) and 0062 (the
version in the file: the origin that tells a BurrTools or newer file).
`web/src/main/save-backups.ts` (`SaveBackups`, `writeRefusal`, `copyOf`),
`web/src/main/ipc/backups.ts` (the `sl:backup-*` channels),
`web/src/engine/app-bridge.ts` (`BackupRecord`, `BackupChanges`),
`web/src/renderer/state/save-backup.ts` (`beforeSave`, `SaveWhy`,
`backupFirst`), `web/src/renderer/state/store.ts` (`Store.save`),
`web/src/renderer/shell/files.ts` (`write`, `fixOnOpen`, `askFirstSave`,
`keepOriginal`, `restoreBackup`, `openCopy`),
`web/src/renderer/shell/save-files.{ts,css}` and `save-files-text.ts` (the
dialog), `web/src/main/menu.ts` (View ▸ Manage Save Files…).

## Context
A save writes over the puzzle file: what it held before is gone. The FILE-
REPAIRS plan makes more writes the user did not ask for one by one (a
cleanup saved as a file opens, item 1) and rewrites files another program
made (a BurrTools file's first save writes ShapeLogic's format over it; a
newer ShapeLogic's loses what this version does not read). The user asked
(item 4) that every write of a puzzle file keep a backup in the app's data
folder, listed by file with what changed at that save, so that an earlier
point can be looked at or gone back to, and deleted 90 days after it was
made; and (item 6) that a BurrTools file overwritten by Save be covered by
it, its original kept. The user decided that rescue copies are not backups,
and that Restore opens the backup as the file with the unsaved mark,
writing nothing until a save.

## Decision
**Where.** `save-backups/` in the app's data folder, beside the rescue
copies: one folder per file, named by 16 hex digits of the SHA-256 of its
path, holding `file.json` (the path and name) and, for each backup,
`<UTC time>-<n>.xmpuzzle` (the bytes as written) with
`<UTC time>-<n>.json` beside it: the time, the reason (`save`, `saveAs`,
`fixOnOpen`, `before`), the app's version, the size, a SHA-256, and what
changed (the changes list as `document.changes` gave it just before the
write, or the open report's repairs for a cleanup save on open).

**When.** Around every write of a puzzle file (Save, Save As, a close's
Save, the cleanup save on open, a Save after Restore, a save beside a
running solve), never for a rescue copy or an export: first the changes
list, then a `before` copy of the file as it is on disk when it is not
already its newest backup (the original of a BurrTools file, or a file
changed outside the app), then the save, then a backup of what was
written. A write whose bytes equal the newest backup's own bytes (read,
not its record's digest) makes no new one. The main process copies only a
path the window may save to (`PathGrants`, `PathOwners.mayWrite`), never
a path the renderer names alone.

**A backup that fails never stops an ordinary save:** it is logged, and
the status line says so at each save until one is kept again. Two writes
are made only once their `before` copy is kept (`backupFirst`): the
cleanup save on open (else it is not made and the repairs stay unsaved),
and the first save over a BurrTools or newer file (Save, a close's Save,
Save As onto the file itself), whose original is kept first; when it
cannot be, "Save without a backup?" says why, at each such save, with
Save Anyway and Cancel (the default).

**A backup is never a document's own file.** The engine calls refuse a
save, rescue copy or export into the folder and an open of a file there
without `as`; a backup opened by its path (Open Recent, the system, the
command line, File ▸ Open, a drop) opens as an untitled copy, is claimed
by no window, never enters Open Recent, and is never backed up itself.

**The 90 days.** At each start the main process deletes the backups made
90 days ago or more (by their record's time, a broken record by its
file's), and folders left with nothing but `file.json`. Nothing in
`save-backups/` that is not a backup's name in a 16-hex folder is touched.

**Manage Save Files** (View ▸, under Manage Cache and Autosave Files):
the files, the newest saved first, each with its backups (when, why, the
version, the size, the first line of what changed); the selected one's
whole list and its actions: Restore (asks about the window's document,
then `document.open` with `as` the file and `dirty`: the unsaved mark,
nothing written until a save, which keeps a backup of its own), Open as
Copy (a new window, untitled), Delete and Delete All Backups of This File
(each asks), Refresh and the total size. A backup whose file is gone lists
in gray, with no Restore. The site's demo has no backups and no menu item.

## Consequences
- Every write of a puzzle file can be undone from the app for 90 days,
  with the words of what it changed; a BurrTools or newer file's original
  is kept before ShapeLogic first writes over it, or the user is asked.
- The data folder grows with the saves: bounded only by the 90 days and
  the same-bytes rule; the dialog shows the total.
- A save is two more small IPC calls and a file copy; the engine is not
  involved beyond `document.changes`.

## Alternatives rejected
- **A `.bin` record of the changes** (the user's suggestion): the JSON
  record is small, read directly by the main process and the dialog, and
  readable by a person; it holds the changes list the app already works
  out, so a backup says what changed as the unsaved mark's list did.
- **The cache folder:** it can be moved and cleared, and holds searches,
  not files; backups belong with the rescue copies in the data folder.
- **A size limit (for example the newest 50 per file) or a setting to turn
  backups off:** not for now; each is a small addition to `SaveBackups`
  and the preferences if the space taken ever matters.
- **Rescue copies as backups:** the user decided against it; they stay in
  Manage Cache and Autosave Files.
