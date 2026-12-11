# Plan: repairs on open, the version in the file, and save backups

## Context

Written on 2026-12-08 on main (at 2330008, with other sessions' changes to
`core/shapelogic/app/document*.cpp`, `engine/events.cpp` and the API files
uncommitted in the tree) for the user's requests. They follow a read of how
a file that is old, new or from BurrTools opens and saves (the findings
are summed up under "What happens today").

The user's requests, item by item:

1. Cleanup fixes made while a file opens (missing or duplicate uids, an
   older layout) are saved at once, without asking.
2. A problem's results at other tilts dropped on open (no tray) shows the
   unsaved mark (the dot beside the file name, top right).
3. A tray dropped on open (a shape does not fit it) shows the dot.
4. A new View ▸ **Manage Save Files…**, beside Manage Cache and Autosave
   Files: every time a puzzle file is written, a backup is kept in the
   app's data folder. Every backup of a file is listed, with what changed
   at that save, so the user can look at an earlier point or go back to it.
   Backups are deleted 90 days after they were made.
5. The file says the full version that wrote it (`version="2.4.0"`, not
   `"2"`), so the app knows a file from a newer version and can say "this
   file was made with x.y.z and will be changed". A file without one is
   most likely from BurrTools.
6. A BurrTools file overwritten by Save: covered by item 4 (its original is
   kept as a backup).
7. Restoring a saved game on the Play tab does not show the dot (the file's
   data did not change, the game is only shown). Changing the game does.

What the user decided when asked (2026-12-08):

- **BurrTools files are not saved on open.** They are converted in memory
  and show the dot at once. The first Save writes ShapeLogic's format over
  the file, after a note that it is rewritten so (its original is in
  Manage Save Files).
- **A file from a newer ShapeLogic:** a notice when it opens, *and* a
  question at its first save. It is never saved on open.
- **Restore** in Manage Save Files opens the backup in the window as the
  file, with the dot. Nothing is written until the user saves (and that
  save makes a backup of its own).
- **Rescue copies are not backups.** A backup is made each time the puzzle
  file is written: Save, Save As, the cleanup save on open, and a Save
  after Restore. The rescue copies stay in Manage Cache and Autosave Files.

The choices in the code are Claude's (they are written below with their
reasons), and the plan's stages are for single agents. Nothing is built by
this plan.

**Since it was written (2026-12-10).** The branch is made from main at
0035939, after SLIDE-RESUME-PAUSE was merged (decisions 0059 to 0061 are
taken by it). "What happens today" was checked before that merge; each
stage reads the code as it is now. What the merge changed that this plan
meets:

- The writers have a second form, `writePuzzle`/`savePuzzle` with a
  `PuzzleWrite` (a running problem written from its solve's save copy).
  Stage A's version is given to both forms, by one field, not by each.
- File ▸ Save and Save As never pause a solve: the save path is now
  `Autosave.saveFile` (`web/src/renderer/solver/autosave.ts`) → `Store.save`,
  which returns `{path, solving}`. A save beside a running solve leaves the
  dot on (the run goes on), and is still a write of the puzzle file: stage
  E backs it up like any other.
- Saved Search Found (decision 0061) is asked at Continue, not at open, so
  it does not meet stages F and G's questions on open.

## What happens today

Checked on 2026-12-08 against the dev engine (scripts in the session's
scratch folder, now gone; the stages write their own tests).

**Load.** `Document::open` → `io::loadPuzzle` → `parsePuzzle` →
`readPuzzleElement` (`core/shapelogic/io/puzzle_file.cpp`) → the
`Document` constructor (`core/shapelogic/app/document.cpp`). BurrTools
files take the same path. It repairs as it reads:

| Repair | Where | Kind (this plan) |
|---|---|---|
| A problem without a uid, with a duplicate or a malformed one, gets one (deterministic, FNV-1a; decision 0044). A problem paused before uids keeps 0 | `giveUids`, `puzzle_file_problem.cpp` | cleanup |
| Sliding starts held as cell colors (BurrTools) become `<slideMarks>`, the colors go | `convertLegacyStarts` | conversion (BurrTools) |
| Starts on the voxel (`start=`, older ShapeLogic) become the problem's marks | `adoptBoardMarks` | cleanup |
| Pictures a shape names that the file does not have are dropped | `readPuzzleElement` | cleanup |
| A tray on another grid than bricks is dropped | `readPuzzleElement` | **loss** |
| A stacking puzzle without a board gets one | `readPuzzleElement` | cleanup |
| `time` only: read as `timeMs`; an old paused slide's `slideLevelMs` padded; a `<pending>` without an assembly dropped; a `<play>` without counts read with -1; invalid `<otherTilts>` entries dropped | reader | cleanup |
| The board and pieces refitted to the tray | `Document::adoptTray` (`document_tilted.cpp`) | cleanup |
| The tray dropped when a shape does not fit it (the one open notice there is) | `adoptTray` | **loss** |
| Sliding boards moved above the pieces | `boardsAbovePieces` (`document_sliding.cpp`) | cleanup |
| A problem's other tilts cleared when there is no tray (after the base is taken, so the changes list names it) | the constructor | **loss** |

Unknown data (a newer version's): attributes and children of `<puzzle>`,
`<problem>`, `<solution>` and `<voxel>` are kept and written back (the
`Keeper`, decision 0008); unknown attributes of `<gridType>`, `<tray>`, the
`<shapes>`/`<colors>`/`<problems>` lists, `<result>` and parts, and unknown
children inside those lists, are dropped without a word. A `version` other
than 1 or 2, an unknown grid type or voxel type is refused (`parse_error`).
The writer always writes `version="2"`.

**Save.** A plain Save with nothing edited writes every repair (Save is
never grayed out). A BurrTools file is overwritten in place, in
ShapeLogic's format.

**The dot.** `Document::dirty()` is `solveDirty_ || currentStamp() !=
cleanStamp_`: from undo stamps, not from the content. Load repairs push no
undo step, so every `.xmpuzzle` opens clean: no dot, no question on close.
The changes list (decision 0057) compares with a base taken after the
repairs, so it lists none of them, except the cleared other tilts, which it
lists while the dot stays off: the list then cannot be opened (the dot is
its button). Imports, `.slsolve` files, rescue copies and grid
conversions open with the dot.

**The Play tab (item 7).** `Document::playSaved` (`document_play.cpp`)
compares the live game with the file's (`FileGame{textHash(text),
moves}`). A v2.3 file's game read without counts (-1), restored and
re-exported, likely hashes differently, so Restore shows the dot. Not yet
shown by a test: stage D starts with one.

## The design

### The version in the file (item 5)

The writer writes the release number of the build that saves:
`<puzzle version="2.4.0">`. Older builds read `version` with `strtol`
(`atoiOf`), which stops at the first dot, so v2.3 and earlier read it as
2 and open the file as before. Nothing else in the file changes.

- **The number written** is `versionString()` (`base/version.h`), which is
  always `X.Y.Z` (`cmake/ProjectVersion.cmake`). A build without a tag
  (`0.0.0`) writes `"2"`: an older build would refuse a 0. The core's
  writer takes the number as an argument (a field of the writer's
  options), never reads it itself (no global state in `core/`), so the
  tests and the regression suite write a fixed one and stay byte for
  byte.
- **Reading.** `"1"` and `"2"` are a file without a version (below).
  `X.Y.Z` is the version that wrote it. A number above this build's is a
  newer file: it opens (no longer refused), with the notice and the
  question of item 5. Only a `version` that is not a number is refused.
- **Where the file came from** (`FileOrigin`, from the parse):
  `current` (this version or an older one that wrote its version),
  `newer` (a higher version), `olderShapeLogic` (no version, but marks only
  ShapeLogic writes: a problem's `uid` (since v2.1), `timeMs`,
  `slideMarks="problem"`, `<play>`, `<solverOptions>`, `<tray>`; stage A
  fixes the list from the writer's history) and `burrTools` (no version,
  none of those marks: BurrTools, or a ShapeLogic before v2.1, which wrote
  what BurrTools writes).
- **Consequence, written in the decision record:** the builds released
  before this plan (v2.3 and earlier) accept only a `version` that reads
  as 1 or 2, so they open every file a 2.x writes but refuse one a 3.x
  writes (`version="3.0.0"` reads as 3: "can only load files of version 1
  and 2"). The builds made from this plan on refuse no number: they open a
  3.x file with the newer-file notice and question. So a 3.0 cuts off only
  those old builds; if it should not, it can keep writing a major of 2 by
  a constant beside the writer.
- The rescue copy and `.slsolve` write the same number (one writer).

### The open report (items 1, 2, 3, 5)

The parser and the `Document` constructor record what they repaired, in an
`io::LoadReport` filled by `readPuzzleElement` and finished by the
constructor (`Document::openReport()`): for each repair its kind (an enum,
one value per row of the table above), a count where it has one, and its
class:

- **cleanup**: the data was missing or broken and is now what the file
  should have held. Nothing the user made is lost.
- **loss**: something the file holds is dropped (a tray, other tilts,
  unknown data that is not kept).
- **conversion**: a BurrTools layout written in ShapeLogic's.

The parser also counts the unknown data it drops (the lists in "What
happens today"), so a newer file says what a save would lose.

The engine sends it with `document.open`'s reply and in the snapshot:
`origin` (above), `fileVersion` (the string, or null), `repairs`
(`{kind, cls, count, text}`, the text written by the engine like the
changes list's), and `saveOnOpen` (a bool: the engine decides, the
renderer follows).

**What opening does then:**

| Origin | Repairs | On open |
|---|---|---|
| current, olderShapeLogic | none | as today: clean, nothing written |
| current, olderShapeLogic | cleanup only | `saveOnOpen`: the renderer saves at once through its usual save path (a backup is made), and flashes "Fixed and saved: …" |
| any | a loss | the dot shows (not saved); the changes list names each loss: "Opened without its tray: a shape does not fit it. Save removes the tray from the file." |
| burrTools | any | the dot shows; the list says "From BurrTools (or ShapeLogic before 2.1): Save rewrites the file in ShapeLogic's format"; the first Save says so once more (stage G) |
| newer | any | the notice on open; the dot only for a loss; never saved on open; the first Save asks (stage G) |

`saveOnOpen` is false for a rescue copy, an import, `openBytes` without a
path, and any document that is not the file's own (`as`). When the save
fails (a read-only file or folder, a locked file), the repairs stay in
memory and the dot shows, with the error in the status line.

**The dot for a loss.** A new flag beside `solveDirty_`, `openDirty_`, set
by the constructor when the report has a loss or the origin is
`burrTools`, cleared by `save`. Undo cannot clear it (nothing it did is on
the undo stack). The base for the changes list is taken before the lossy
repairs, as the other tilts' already is, and the list gets a new
`ChangeKind::Opened` for the losses and the conversion, so the list and the
dot always agree. A rescue copy keeps `openDirty_` through its record.

### Save backups (items 4, 6)

**Where.** In the app's data folder, beside the rescue copies and
`cache-links.json`: `save-backups/`. The cache folder is not used: it can
be moved and cleared, and holds searches, not files. One folder per file,
named by a hash of the file's full path (`save-backups/<16 hex>/`), with:

- `file.json`: the file's path and name.
- for each backup, `<UTC time>-<n>.xmpuzzle`: the file's bytes as written
  (gzip, as the engine wrote them), and beside it
  `<UTC time>-<n>.json`: when, why (`save`, `saveAs`, `fixOnOpen`,
  `before`: the file as it was before ShapeLogic first wrote over it), the
  app's version, the size, a SHA-256 of the bytes, and **what changed**:
  the changes list's entries (decision 0057) as the engine gave them just
  before the save, and the open report's repairs for a fix on open.

The change record is JSON, not a `.bin` as the user suggested: it is small,
the main process and the dialog read it directly, and a person can read it.
It is the changes list the app already works out, so a backup says what
changed with the same words as the dot's list did.

**When.** The renderer's save path (`web/src/renderer/shell/files.ts`,
`Autosave.saveFile`, `Store.save`) does, for every write of a puzzle file:

1. asks the engine for `document.changes` (the list against the last save);
2. asks the main process to keep the file as it is now when it is not
   already the newest backup of that path (its hash differs), as a
   `before` backup: the first write over a BurrTools file, or over a file
   changed outside the app, keeps the original;
3. saves (`document.save`);
4. asks the main process to back up the file just written, with the list
   from step 1 and the reason.

A backup that fails never stops the save: it is logged and the status line
says so at each save (as built; "once" at first). Two writes wait for their
`before` copy (as built, the audit's finding 4): the cleanup save on open
(else not made) and the first save over a BurrTools or newer file (else
"Save without a backup?", Save Anyway or Cancel). A file in `save-backups/`
is never a document's own file (finding 2): opened by its path it is an
untitled copy. The main process copies only paths the window owns
(`path-owners.ts`), never a path the renderer names alone. A write whose
bytes equal the newest backup's (its own bytes, as built) makes no new
backup.

**The 90 days.** At each start, the main process deletes the backups made
more than 90 days ago (by the time in their record, or the file's when the
record is unreadable), and folders left empty. Anything else in
`save-backups/` that is not a backup is left alone.

**Manage Save Files.** View ▸ Manage Save Files…, under Manage Cache and
Autosave Files, built like it (`web/src/renderer/shell/cache-files.ts` and
`web/src/main/cache-files.ts`): on top the files, the newest saved first,
each with its backups below it (newest first: when, why, the version, the
size, the first line of what changed); below the list the selected
backup's details: the full list of what changed, its file's path, and its
actions:

- **Restore**: opens the backup in this window as the file (the rescue
  copies' `document.open` with `as` and `dirty`), with the dot; the
  window's own document is asked about first, as Open asks. Saving it
  writes it over the file, with a backup of what the file was.
- **Open as Copy**: opens it in a new window, untitled.
- **Delete** (asks), and **Delete All Backups of This File** (asks).
- **Refresh** and the total size on the list's header.

A backup whose file is gone still lists (its path in gray) and can be
opened as a copy. The site's demo (no file system) has no backups: the
menu item is not there.

### Saved games on the Play tab (item 7)

Restore gives the file's game back unchanged, so `playSaved` must answer
true after it: the comparison of the live game with the file's is made on
what the file holds, with counts the file does not know (-1) matched by
any count, and the text compared as the file has it. A move played, undone
or reset (anything that changes what the file would hold) shows the dot.
Moving through the moves of a game shows the dot only when the file keeps
the position (stage D checks what `<play>` writes).

## Who builds each stage

Every stage names the agent that builds it: Opus 5.5 or Fable 5.2, with
its reasoning effort. Each stage's section repeats it on its **Agent:**
line. Fixes after the audit go to a new agent of the model and reasoning
of the stage that wrote the code at issue. Where Fable is not available
its stages run on Opus 5.5 at xhigh, and the Status says so.

| Stage | What | Agent | Why |
|---|---|---|---|
| 0 | The worktree and its builds | Opus 5.5, low | Git commands and builds; nothing to decide. |
| A | The version in the file (core) | Opus 5.5, high | The reader and writers; a wrong origin shows in the fixture tests. |
| B | The open report (core and engine) | Opus 5.5, xhigh | Every repair counted where it happens, the engine fields and the API; a repair left out is silent. |
| C | The dot for a loss (core) | Fable 5.2, high | A loss that does not mark the file loses the user's data at the next save with no sign: the base taken before every lossy repair. |
| D | Saved games (core, renderer if needed) | Opus 5.5, high | A bug shown first by a test, then fixed; the Play tab's spec checks it. |
| E | The backup store (main process) | Opus 5.5, xhigh | Files kept, listed and swept on the user's disk; a sweep that deletes the wrong file cannot be undone. |
| F | The cleanup save on open (renderer) | Opus 5.5, xhigh | The user's file written as it opens: only with a backup kept, never for a loss. |
| G | Newer files and BurrTools files (renderer) | Opus 5.5, medium | A notice and two questions; words and e2e specs. |
| H | Manage Save Files (renderer) | Opus 5.5, high | A dialog, its menu item, Restore through `document.open`; the guide page and screenshot. |
| I (audit) | The audit of stages A to H | Fable 5.2, xhigh, a fresh agent | Tries to lose data: a repair not reported, a loss with no dot, a backup missing or swept early, a file written on open that should not be. |
| I (finish) | ARCHITECTURE.md, decisions, the checks, the plan moved | Opus 5.5, medium | Writing from what the stages recorded, and the finishing checks. |

## Stages

**Commit after every finished stage.** The stage's agent never commits:
it leaves its changes unstaged and reports the commit message. Once the
stage's checks pass, the coordinator stages every change in the worktree
and commits it on `feature/file-repairs` with that message. One commit per
stage; the audit's fixes are a commit of their own. Nothing is pushed or
merged into main until the user says.

Verification follows AGENTS.md
"Finishing a piece of work", for what the stage changed only: never the
whole e2e suite or `just gate` unless the user asks.

### Stage 0: the worktree

**Agent:** Opus 5.5, low.

Make the worktree `/Users/colin/git/shapelogic/feature_file-repairs` with
the branch `feature/file-repairs` from main. Before that, check `git
status` on main: the other sessions' changes to `document*.cpp`,
`events.cpp` and the API files must be committed (or this branch made after
they are), since stages B and C change the same files. Build dev and
release there.

**Done 2026-12-10:** made from main at 0035939 (main clean, SLIDE-RESUME-PAUSE
merged); the decision numbers moved to the next free ones.

### Stage A: the version in the file (core)

**Agent:** Opus 5.5, high.

- `io::writePuzzle`, `savePuzzle` and the rescue and `.slsolve` writers take
  the version to write (default `"2"` for callers that give none; the
  `Document` gives `versionString()`, `"2"` for `0.0.0`).
- The reader parses `version`: `1`, `2`, or `X.Y.Z`; refuses only a
  non-number. `Puzzle` (or the load report) keeps the version read and the
  `FileOrigin`; the ShapeLogic-only marks fixed from the writer's history
  (git log of `puzzle_file*.cpp`), each with the version that began
  writing it.
- Tests (`tests/unit/io/test_puzzle_file.cpp`): every origin from a
  fixture (a BurrTools file from `tests/data/`, a v1.8.1 one, one with
  uids and no version, one at `2.4.0`, one at `9.0.0`); a v2.3-style read
  of `version="2.4.0"` through `atoiOf` gives 2; the regression and
  round-trip tests write a fixed version.
- Decision 0062, or the next free number when it is written (the version
  in the file, the major as the format mark, the origins); `docs/ARCHITECTURE.md` io rules.

**Done 2026-12-10:** decision 0062. The one field is
`io::PuzzleWrite::version` (default `io::kFormatVersion`, "2"; the
`PlayGames` forms write "2"), and `writePausedSolve`/`savePausedSolve` take
a `version` argument. The `Document` writes `fileVersion()`:
`DocumentSettings::fileVersion`, empty for `io::fileVersionFor(versionString())`
("2" for 0.0.0); tests that compare written bytes give "2"
(`test::formatSettings()`). The CLI's `--save` writes the release too
(`fileWrite`); the Python module writes "2". `restText` (hashed by the
changes list) always writes "2". The origin and the version read live in an
`io::LoadReport` (version text, `release`, `marks`, `origin`, and the
reader's release given to its constructor), filled by
`readPuzzle`/`parsePuzzle`/`loadPuzzle` through an optional pointer; the
`Document` keeps it (`loadReport()`, from `open` and `openBytes`; default
origin `Current` for any other document). Stage B adds its repairs to that
struct and moves it into the constructor. Bare numbers other than 1 and 2
are releases (`"3"` is 3.0.0); what `atoi` reads as 1 or 2 (`"2abc"`,
`"2.4.0-beta"`) is the mark. The marks, from the writer's history (v1.0's
writer was the original's, so `timeMs`, `<solverOptions>`, `<pending>`,
`searched`, `panex` are BurrTools' and not marks): a shape's `start` 1.6;
`slideMarks` (puzzle attribute, problem element) 1.7.2; `slideGrid`,
`slideLevelMs` 1.8.1; `<images>`, `image…` 2.0; `<tray>`, `border…` 2.1;
a problem's `uid` 2.1 (a shape's after 2.3); `<play>` 2.3; `was`,
`<otherTilts>` after 2.3. Contract tests compare the engine's saves with
the fixture's version replaced by the engine's (`as_engine_writes`), and
`imports.e2e.ts` maps the release back to "2" (`asRecorded`).
**Audit fix (stage I, finding 7):** a mark for the grids only ShapeLogic
has, hexagonal and cairo (`kMarkNewGrid`: `<gridType type="7">` or `"8"`,
since 1.7, decision 0023): such a file written before 2.1 read as
BurrTools'. Not for the sliding and stacking grids (5 and 6), unlike the
audit's proposal: the original has them (decisions 0014, 0015;
`tests/data/slide_solved_by_original` is its own save), so they are no
mark. `new-grids/HexSlab` and `CairoSlab` and the site's hexagonal and
cairo examples now read `olderShapeLogic` and are saved on open (their
uids); `files.e2e.ts`' sweep, the one spec that opened `SWEEP` originals
in place, opens copies in its folder. Tests: `test_puzzle_file.cpp` (each
grid's mark, the two fixtures' origin).
**Audit fix (stage I, finding 8):** `"0"`, `"0.0.0"` and `"2abc"` are read
as decision 0062 has them. A build without a tag says 0.0.0 (no file
newer, "2" written): the release workflow never ships one (a tag run builds
with `SHAPELOGIC_VERSION` from its tag, which must be vX.Y or vX.Y.Z; a
branch run is not published; `just release` takes the version given), but
nothing refused to pack one, so `tools/dist.ts` does now
(`packageVersionProblem`: "the version is 0.0.0: no vX.Y tag was found
(fetch the tags, or set SHAPELOGIC_VERSION=vX.Y)"), for `just app-dist`
and the workflow's `npm run dist` alike; no CI file changed, and the
release preset still builds without a tag (the tests run on it). Tests:
`dist.test.ts`.

### Stage B: the open report (core and engine)

**Agent:** Opus 5.5, xhigh.

- `io::LoadReport` filled by `readPuzzleElement` (each repair of the
  table, with counts, and the unknown data dropped, counted by the lists
  that drop it) and by the `Document` constructor (`adoptTray`'s refit and
  its giving up, `boardsAbovePieces`, the cleared other tilts);
  `Document::openReport()`; `saveOnOpen()` by the rules above.
- The engine: `origin`, `fileVersion`, `repairs` and `saveOnOpen` in
  `document.open`'s reply and the snapshot (`engine/convert.cpp`, beside
  `notice`); the texts there. `api/document.json`, `api/types.json`, a
  contract call for each origin, `python3 api/gen_api_md.py`, `just
  app-gen`.
- Tests: each row of the table reports itself (unit tests on small XML);
  a file with nothing to repair reports nothing; `saveOnOpen` for each
  row of "What opening does then".

**Done 2026-12-10:** `io::RepairKind` (one value a case), `RepairClass`
(`repairClass`), `Repair` and `LoadReport::repairs` (`add`, `count`,
`has`), in `puzzle_file.h`; `Document::loadReport()` is now
`openReport()`, given to the private constructor. Kinds beyond the
table, each because it changes what a save writes: `ShapeUids` (v2.3
wrote no shape uids, so every v2.3 file with a shape is saved on open),
`ShapeMarksDropped` (loss), `GameDropped`, `ShapeRefsCleared` (a result
or goal naming no shape), `SlideMarksLost` (loss: `boardsAbovePieces`
moving a piece past the 255th shape); the reader's row is split into
`SecondsOnly`, `SlideTimesPadded`, `PendingDropped`, `OtherTiltsDropped`;
pictures with bad attributes or past the stack's maximum count as
`PicturesDropped`; an unknown value of a known attribute (problem state,
picture fit, border corners, material, title place) as `UnknownDropped`.
Losses: `ShapeMarksDropped`, `TrayOffGrid`, `UnknownDropped`,
`TrayDropped`, `SlideMarksLost`, `OtherTiltsCleared`; the one conversion
`SlideColorStarts`; the rest cleanups. Not counted: a `<play>` without
counts (a save writes it as read; stage D), `<assembler>` without a
version (BurrTools' own rule), rod set numbers out of range read as the
defaults, a border's color, thickness and cut title, the inside of
`<solution>`, `<assembly>` and `<separation>`, a `<group>` child beside a
group attribute; a voxel with a child element is refused (no mixed
content), so none is dropped. The words are in the core
(`app/open_report.{h,cpp}`: `repairText`; a loss ends "(Save removes …
from the file)") so that C's entries can use them; the engine sends them
as `text`. `saveOnOpen()`: a file was read, its origin is `current` or
`olderShapeLogic`, it has repairs and none is a loss or a conversion
(`savesOnOpen`); cleared by `save`, `markUnsaved` (`dirty`),
`adoptChangeBase` (`base`) and `openedAsCopy` (the engine's, for
`document.open`'s `as` naming another file or null, and `openBytes`
without a path). An edit does not clear it: the front end acts on the
open's reply. The report never changes after the open (a save keeps it).
The snapshot carries `origin`, `fileVersion` (null when no file was read),
`repairs` and `saveOnOpen` everywhere (all required in `types.json`'s
Snapshot), not only in the open's reply; the tray's `notice` stays beside
`trayDropped`. **Where C hooks in:** `Document`'s constructor
(`document.cpp`) has the whole report before the base is taken: set
`openDirty_` there from `openReport_.has(io::RepairClass::Loss)` or
`openReport_.origin == io::FileOrigin::BurrTools`, beside `saveOnOpen_`;
`save()` clears `saveOnOpen_` right after `solveDirty_`: clear
`openDirty_` there; `adoptTray` (`document_tilted.cpp`) records
`TrayDropped` before `takeBase`, so C moves the base before it; the other
tilts are still cleared (and counted) after `takeBase`; `repairText`
gives each `ChangeKind::Opened` entry its words. **For F:** six fixtures
are saved on open, each "N shapes given a uid":
`tests/data/puzzles/sliding/slide_carried_cells`, `slide_relaxed_heart`,
`tilted/EightByEight`, `OtherDiagonal`, `TriplePlay` and
`tests/data/slide_paused_by_v1.8.1/cup_and_blocks`; `tilted.e2e.ts`,
`solver.e2e.ts`, `search-help.e2e.ts`, `sliding.e2e.ts` and
`screenshots.docs.ts` name some of them, and a spec that opens one in
place would rewrite it, so they must open copies. The other files of
`tests/data` (150 BurrTools, 8 older ShapeLogic) are never saved on open, and none
has a loss. **For G:** `origin` (`newer`, `burrTools`) and `fileVersion`
are in every snapshot.
**Audit fix (stage I, finding 1):** a repair that removes what the file
holds is a loss (the mark, the list, never saved on open), so that a save
on open never deletes the user's data. `PicturesDropped` is split: a shape
naming a picture the file does not have stays a cleanup; a picture the file
holds (`<images>` has its id) whose attributes, type or part are refused,
or past the stack's maximum, is `PicturesLost`, a loss. `OtherTiltsDropped`
and `GameDropped` are losses; `PendingDropped` is a loss, and a waiting
entry with nothing in it (no attribute, no child) is `EmptyPendingDropped`,
a cleanup. `ShapeRefsCleared` stays a cleanup. The losses' words end
"(Save removes … from the file)". Tests: `tests/unit/io/test_open_report.cpp`
(each kind's class), `tests/unit/app/test_open_report.cpp` (the audit's
scenarios A and B in a `ScratchDir`, a game and a waiting entry: unsaved,
listed, not saved on open, the file untouched).

### Stage C: the dot for a loss (core)

**Agent:** Fable 5.2, high (Opus 5.5, xhigh where Fable is not available).

- `openDirty_`, set and cleared as above, in `dirty()`; kept by a rescue
  copy (its record) and by `markUnsaved`.
- The base taken before every lossy repair (the tray's too, which
  `adoptTray` drops before the base today), and `ChangeKind::Opened`
  entries for each loss and for a BurrTools origin
  (`unsaved_changes.cpp`); the list's texts.
- Tests (`tests/unit/app/`): a tray that does not fit, other tilts without
  a tray, a tray on hexagons, a BurrTools file: each `dirty()` at once and
  listed; a save clears both; an undo does not clear it; a cleanup-only
  file is clean. Decision 0057 amended.

**Done (2026-12-10).** `Document` keeps what opening the file dropped as
`opened_` (`OpenedChange`: a severity and the words), made from the report
by `app::openedChanges` (`open_report.cpp`): a BurrTools origin first
(`burrToolsText`), then each loss and each conversion with `repairText`'s
words. `openDirty_` is "the list is not empty", and `dirty()` is
`solveDirty_ || openDirty_ || the stamp differs`. Wider than the plan in
one point: a conversion (`SlideColorStarts`) marks the file too, since
`savesOnOpen` refuses it and a save writes it. Only `save()` clears them
(a failed save, an undo back to the opened state, `markUnsaved` and a
save beside a running solve keep them; the solve's own flag is apart).
The base is the file's: taken before the tray is dropped (`adoptTray`
only answers whether it fits, `dropTray` drops it after the base) and,
for a sliding file with more shapes than marks, before the boards are
raised; the other tilts were cleared after it already. The list
(`ChangeKind::Opened`, `opened` in the API, subject "File") names them
first, and the comparison's own rows stay beside them ("Tray: removed").
A rescue copy carries them in the base's text (version 5; 4 and older
read as none), and `adoptChangeBase` puts them back; `markUnsaved` keeps
the document's own. A document that stands for no file is not unsaved by
them: `openedUntitled()` (the engine's, for `document.open` with `as`
null and `openBytes` without a path: an example, a dropped file) clears
them and takes the base again; `as` naming another file keeps them.
Readers of dirtiness checked: the snapshot's `dirty` and
`document.changes` both read `dirty()`, and the renderer's mark, close
and quit questions, autosave and rescue writer all follow the snapshot.
No file under `web/src/renderer` changed: the list shows an entry as
"File: …" under Changes. **The tests' fixtures:** nearly every file of
`tests/data/puzzles` is BurrTools', so opens unsaved by its path. The
e2e specs and the guide's shots now open copies saved by the run's engine
(`web/tests/helpers/saved-fixtures.ts`, made in the global setups;
`FIXTURES` in `e2e/app.ts`), which open clean with nothing to repair;
`ORIGINALS` are the files themselves, and `openFixture` takes a name that
leaves the folder (`../…`) from there. `opensUnsaved(snapshot)`
(`helpers/fixtures.ts`) says whether a snapshot must be dirty.
**For F:** a spec about repairs copies a file of `ORIGINALS` to a temp
folder (the saved copies have no repairs and no `saveOnOpen`); a file with
cleanups alone still opens with `dirty` false, so a failed save on open
needs the front end's own mark. **For G:** after a rescue copy of a
BurrTools file is reopened, `origin` is the copy's (`current`), while the
carried entry still says BurrTools: the first-save note cannot rely on
`origin` there. A newer file is not marked by its origin, only by what
its report lost. **For H:** Restore (`as` and `dirty`) goes through
`markUnsaved` (the list says the changes are not known in detail) and
keeps what opening the backup itself dropped; a backup is this version's
save, so that is normally nothing.

**Audit fix (stage I, findings 5 and 6):** the base's text is version 6:
it carries the first save's question too (`FirstSave`, stage G's audit
fix); 5 and older read as none.

### Stage D: saved games (core, renderer if needed)

**Agent:** Opus 5.5, high.

- First a test that shows the bug: open a v2.3 file with a saved game
  (counts unknown), restore it as the Play tab does, ask `playUnsaved`.
- Fix `playSaved`'s comparison as in the design; a move played, undone,
  Start Over, each `playUnsaved`; Restore alone not. Check what `<play>`
  writes of the position, and say in the Done line whether moving through
  the moves shows the dot.
- The Play tab's e2e spec that covers Restore (find it under
  `web/tests/e2e/`), run alone.

**Done 2026-12-10:** the bug reproduced, with two causes. In the engine,
`playSaved` compared the counts exactly, so the file's -1 never matched
the counts the page reads from a v2.3 text and sends (a unit test,
`document: a v2.3 file's game restored is the file's`, failed 5 checks
before the fix). In the renderer, Restore wrote the game again
(`exportText`: the moves file with its line break, no `at`), not the
v2.3 text (compact JSON with `at` inside), so the engine, which never
reads a text, held another game: the engine fix alone did not clear the
dot (the new e2e case fails without the renderer's part). The fix:
`FileGame::holds` (`unsaved_changes.h`), the one comparison of
`playSaved` and the changes list's `compareGame`: the same text hash, and
the same count of moves where the file has one; and in
`play/workspace.ts` a game Restored keeps the text it was read from
(`restored`) while its moves file is the one restored, whatever move it
shows. A move played (taken back with Undo too: the game keeps it for
Redo), another text and Start Over are each unsaved. `<play moves at>`
writes the move shown, but moving through the moves still shows no dot:
decision 0039's rule (the move shown alone is no unsaved change, open
point 9 of CHANGES-SINCE-SAVE) is kept, so a save after moving writes the
new position while the mark was off; making it a change would reverse
that decision, for the user to ask. Decision 0039 notes the change.
Tests: the unit case above and one in `test_unsaved_changes.cpp`;
`play.e2e.ts`'s new case (the engine's file rewritten with a v2.3
`<play>`: Restore, Undo and Redo leave it saved, a move does not).

### Stage E: the backup store (main process)

**Agent:** Opus 5.5, xhigh.

- `web/src/main/save-backups.ts`, free of Electron (folders given), like
  `cache-files.ts`: keep (with the `before` rule and the same-bytes rule),
  list, read one, delete one, delete a file's, sweep (90 days).
- `web/src/main/ipc/backups.ts` (the `sl:` channels, checked against
  `path-owners.ts`), `web/src/engine/app-bridge.ts` types; the sweep at
  start beside the cache sweep.
- The renderer's save path (`files.ts`, `Autosave.saveFile`,
  `Store.save`): the four steps of "When", for Save and Save As, a save
  beside a running solve included.
- Unit tests in a temporary folder (`web/tests/unit/`): a save after a
  change made outside keeps the `before`; equal bytes make none; the sweep
  deletes at 90 days and keeps 89; a broken record is listed and swept by
  the file's time; a failed backup does not fail the save.

**Done 2026-12-10:** `web/src/main/save-backups.ts` (`SaveBackups`, made in
`index.ts` on the data folder with the app's version; swept at the start
beside the cache sweep): `save-backups/<16 hex of the SHA-256 of pathKey>/`
holds `file.json` (`{path, name}`) and `<YYYYMMDDTHHMMSSZ>-<n>.xmpuzzle` +
`.json`; the record is app-bridge.ts's `BackupRecord` (`time`, `reason`,
`version`, `size`, `sha256`, and `BackupChanges`: `entries` as
document.changes gave them, null for a `before` or a list not had, `more`,
`origin`, `repairs`). The newest backup is the latest name (time, then n);
its digest is its record's, else its bytes'. The sweep deletes at 90 days
or more (`now - time >= BACKUP_MAX_AGE`), only plain files with a backup's
name in 16-hex folders, plus the store's own temporary files that old, and
a folder left with only `file.json`. Beyond the plan: `writeRefusal`, in
the engine calls' refusal chain, refuses a save, rescue copy or paused
export into the folder and a document.open `as` (or openBytes `path`)
there; and the cleanup save on open is never made without its `before`
copy (`backupFirst`: Store.save rejects with "Not saved: no backup of the
file could be kept first (…)"). The ownership rule: main copies a path
only when `PathGrants.allows` it for that window and the new
`PathOwners.mayWrite` (owned by it, or by no window and not held read-only
by it: the rule document.save is held to, so a Save As's new file passes
before the menu state names it). A failed Save or Save As backup is logged
by main ("Backup Not Kept" / "Backup Refused") and flashed once after
"Saved …" until a backup is kept again. **For F:** inside `Files`, call
`this.write(undefined, { reason: 'fixOnOpen', repairs: snapshot.repairs })`
(`SaveWhy`, `state/save-backup.ts`; threaded through
`Autosave.saveFile(path, why)` to `Store.save(path, why)`); a refused save
comes back as `{saved: false, failure}` with those words. The `before`
copy is the file as opened, so the original is kept; the e2e helper
`saveBackups(userData)` (`e2e/app.ts`) reads what was kept. **For H:**
`window.slApp.saveBackups()` → `BackupFile[]` (newest saved first: `id`,
`path`, `name`, `present`, `bytes`, `backups: BackupEntry[]` newest first
with `id`, `time`, `reason`, `version`, `size`, `first`, `lines`; a broken
record has `reason` null), `readSaveBackup(id)` → `BackupCopy` (`file`,
`path`, `name`, `record`; main grants `file` and `path` to the window, so
Restore is `document.open {path: file, as: path, dirty: true}`),
`deleteSaveBackup(id)` and `deleteFileBackups(fileId)` →
`{ok: true, files} | {ok: false, error}`; channels `sl:backup-list`,
`sl:backup-read`, `sl:backup-delete`, `sl:backup-delete-file` (and
`sl:backup-before`, `sl:backup-keep` for the save). The demo answers null
(list, read, keep) or `{ok: false}` (deletes): no menu item there. Open as
Copy in a new window needs that window's own grant of the backup's file.
Tests: `tests/unit/save-backups.test.ts` (store and IPC, 14),
`tests/unit/renderer/store.test.ts` (the four steps, failures, fixOnOpen),
`files.e2e.ts` (a Save keeps `before` + `save`, the same bytes none, Save
As its own) and `solve-save.e2e.ts` (a Save As beside a sliding search).

**Audit fix (stage I, finding 2):** a save backup opened by its own path
was written over in place (its cleanup save on open, then any Save), and a
second backups folder made for the backup itself. A file in the backups'
folder is never a document's own file now: `writeRefusal` refuses a
`document.open` whose `path` is there unless `as` is given (null, an
untitled copy; another file, Restore); main's `send` turns an `openPath`
of such a file (Open Recent, the system's open-file, the command line, a
second start) into `openCopy`, and `Files.load` (File ▸ Open and a drop
too) asks `saveBackupAt` (`sl:backup-at`: `SaveBackups.copyOf`, the copy's
name and time) and opens it as Open as Copy does; `sl:claim-path` answers
read-only for it and claims nothing, `sl:recent-add` skips it, and
`keepBefore`/`keep` refuse it (no backup of a backup). The same-bytes rule
reads the newest backup's own bytes, no longer its record's `sha256`, so a
backup changed since its record cannot make a later state of the file be
skipped. Tests: `save-backups.test.ts` (the open without `as` refused, with
`as` null allowed; `copyOf`; no backup of a backup; the rule with a
tampered backup; `sl:backup-at` only for a file handed to the window),
`security.test.ts` (the claim, the recent list), `save-files.e2e.ts` (the
audit's scenario: a `before` backup opened by the system and by File ▸
Open is an untitled copy, its bytes and record as they were, no second
folder, not in Open Recent, the engine's own open of it refused).

### Stage F: the cleanup save on open (renderer)

**Agent:** Opus 5.5, xhigh.

- After `Store.openPath` (not a rescue copy, not an import), when the
  snapshot says `saveOnOpen`: save through the save path (reason
  `fixOnOpen`, the repairs as its change record), flash what was fixed;
  on failure the dot and the error.
- The dot after open for a loss or a BurrTools file comes from stage C.
- An e2e spec (new, `open-repairs.e2e.ts`): an older file without uids
  opens with no dot and is written at once (its uid on disk, one backup);
  a file whose tray does not fit opens with the dot and is not written; a
  BurrTools file opens with the dot and is not written.

**Done 2026-12-10:** `Files.load` (`shell/files.ts`), the one caller of
`Store.openPath`, saves when the open's snapshot says `saveOnOpen`
(`fixOnOpen`): `write(undefined, {reason: 'fixOnOpen', repairs})`, whose
flash is then `fixedText` ("Fixed and saved EightByEight.xmpuzzle: 6 shapes
given a uid", the first three repairs, then "and N more";
`shell/open-text.ts`, new). The open paths: File ▸ Open, Open Recent, a drop
with a path, the system's open-file and the command line, and a file opened
in a second window all reach `load`, so all save on open; a drop without a
path (`openBytes`), Import Paused, imports, the rescue copy's Reopen (`as`,
`dirty`) and Merge's sources (`merge.open`, a side document that never
replaces the window's) do not reach it, and the engine says false for them
anyway. Beyond the plan: a window that holds the file read-only (another
window owns it) does not save it: `claimPath` became an invoke
(`sl:claim-path`) that answers whether the window holds the file read-only,
after its `sl:read-only` message; the window flashes the read-only words
and leaves the file to its owner. Also beyond the plan, since
document.save writes the engine's document of the moment: an open (or New,
an import, a drop) asked during the cleanup save waits for it
(`Files.fixing`, awaited by `confirmDiscard` and `load`), and `Store.save`
rejects as `superseded`, writing nothing, when another document took the
place of the one saved before the write (two files the system opens at
once would otherwise have the second written by the first's cleanup save,
a BurrTools file among them). A failed save (the engine's "… is
read-only", a locked file, the `before` copy refused) keeps the repairs:
`Store.unsavedRepairs` (`keepRepairsUnsaved`, by generation) is part of
`Store.unsaved`, so the mark, the window's title, the menu state's
`dirty`, the close, quit and replace questions and the rescue copy all
follow it; `withRepairs` puts "File: 6 shapes given a uid as it opened, not
saved yet" among the edits of the list and the mark's tooltip; the status
line says `notFixedText` ("Opened …, but what opening it fixed could not be
saved: … is read-only. It is kept until you save.", 10 s). Any later
successful save (Save, Save As, a close's Save) clears them, and its backup
records them as `repairs`; another document or an engine restart drops
them. Left as it is: a reload of the page (a renderer that died) loses
them, and the mark with them (the engine's `dirty` is false); nothing the
user made is at stake (cleanups only), and the next open repairs the file
again. The dot for a loss or a BurrTools file is stage
C's, checked again here; a BurrTools or newer file is never saved on open
(the engine's rule, followed, not repeated in the renderer). The tests'
files: none of `tests/data` was opened in place by a spec that would save
it now except `sliding.e2e.ts`'s two v1.8.1 cases
(`../slide_paused_by_v1.8.1/cup_and_blocks.xmpuzzle`, now a copy in the
test's folder, made anew before each open) and `slide-pause.e2e.ts`'s
heart, which opened `site/public/challenge/puzzles/heart8-v1.xmpuzzle` in
place (now a copy in the run's folder): every `site/public` puzzle (the
examples, the demo's, the challenge's) has shapes without uids and is saved
on open. `fixturePath` now refuses a name that leaves `tests/data/puzzles`
(the test copies the file and gives its full path), and `openFixture` waits
for `saveOnOpen` to be false (the cleanup save done) before it returns. The
other specs, the guide's shots and the engine tests open the run's saved
copies, a `SWEEP` original (none is saved on open), or the engine directly
(which never saves by itself). Tests: `open-repairs.e2e.ts` (new: the older
file written at once with its uids, `before` + `fixOnOpen` backups, opened
again not written; the tray dropped, a BurrTools file and a newer file with
cleanups not written; a read-only copy unsaved with the error, listed, the
close asking, then a Save writing it with the repairs in its backup; a
second window holding it read-only not writing it), `open-text.test.ts`
(new), `store.test.ts` (the repairs kept, cleared by a save, dropped by
another document and a restart; a save whose document was replaced before
the write writes nothing), `security.test.ts` (the claim's answer).
**For G:** the open's words go in `open-text.ts`; `Files.load`'s `else`
branch (`flash('Opened …')`) is where a newer file's notice goes (`origin`
`newer`, `fileVersion`; a newer file with cleanups alone is neither saved
nor unsaved). Every write of the file passes `Files.write(path, why)`
(Save, Save As, a close's Save through `saveBeforeClosing`, the cleanup
save); the first-save question and the BurrTools note belong before it, in
`save()`/`saveAs()` and the close's Save (asked before any wait, as
`closeSaveTarget` is), never for `fixOnOpen` (which never meets those
files). `claimPath` answers read-only now; a read-only window's Save is Save
As.

**Audit fix (stage I, finding 3):** `Store.save`'s check missed one order:
an open sent during the save's backup step and answered after it, whose
document `document.save` then wrote over its own file, with no question
and no backup. `document.save` takes the `revision` the store saw
(optional, for other callers) and refuses, writing nothing, when the
document it holds is not that one (`not_found`; the check of
`saveRescue`); `Store.save` maps it to `superseded`. Tests: the contract
suite (`document_files`), `store.test.ts`, and `open-repairs.e2e.ts` (the
audit's spec: a Save and a BurrTools file the system opens in the same
turn, of 20000, 2000 and 200 shapes, which fail without the revision).

**Audit fix (stage I, finding 8):** `fixturePath` (`e2e/app.ts`) refuses
any path inside the repository's `tests/data` or `site/public`, as given
and with links followed, not only a name beginning `..`. No spec passed
one (each that needs an original copies it first); the specs that pass full
paths or subfolders (keymap, rebuild, merge, merge-audit-b, and those this
batch ran) pass.

### Stage G: newer files and BurrTools files (renderer)

**Agent:** Opus 5.5, medium.

- The notice when a newer file opens: "Made with ShapeLogic x.y.z, newer
  than this version (a.b.c). What this version does not know may be
  dropped when you save it." with the count of what would be dropped when
  the report has one.
- The question at the first save of a newer file: Save Anyway, Save As…,
  Cancel. Asked once per document (Save As to another path does not ask).
- The note at the first save of a BurrTools file: "This file is from
  BurrTools (or an early ShapeLogic). Saving writes it in ShapeLogic's
  format; BurrTools may not open it again. The original is kept in View ▸
  Manage Save Files." Save, Save As…, Cancel.
- Specs in `open-repairs.e2e.ts`.

**Done 2026-12-10:** the words in `shell/open-text.ts` (`newerText`,
`newerSaveText`, `BURRTOOLS_SAVE_TEXT`, `unknownCount`,
`openedFromBurrTools`). The notice is a message box (`tell`, `#notice`, the
box the engine's open notices already use, queued after one), not a flash:
it matters until the first save, and a flash is gone in seconds; the
"Opened …" flash stays. "This version" is the engine's (`engine.info`,
the number it judged the file newer by; the app's if not had yet). The
count is the report's `unknownDropped` (the data this version does not
know); other losses (a tray) are in the changes list already. The question
and the note (`Files.askFirstSave`, before any write) are asked by Save and
by a close's Save inside `closeSaveTarget` (so before any wait), never by
Save As, `fixOnOpen` or a read-only window (its Save is Save As); the
newer question's default is Save As…, Save Anyway is red; the note's
default is Save. Once per document: `firstSaveDone` (the generation) is set
by Save Anyway or Save, and by any save that wrote (a Save As to another
file ends it too). A rescue copy of a BurrTools file (origin `current`) is
known by the engine's list: before the first save of an unsaved document
with a path and origin `current`, `document.changes` is asked once and an
`opened` entry beginning "From BurrTools" (`burrToolsText`) gives the note.
Left: a rescue copy of a newer file is not asked about (nothing in the copy
says newer, and what it dropped is already in its list); a Save As that
picks the newer file's own path does not ask (its `before` backup keeps
the original). Tests: `open-text.test.ts` (the words, the rescue check);
`open-repairs.e2e.ts` (the newer notice with and without a count; Cancel
writes nothing, Save Anyway writes, a second Save does not ask; Save As to
another path and the Save after it ask nothing; the question's Save As…
leaves the newer file; the BurrTools note, Cancel, Save writes with its
`before` backup, the second Save asks nothing; a close's Save asks before
it writes, Cancel keeps the window; a rescue copy of a BurrTools file
reopened asks).

**Audit fix (stage I, findings 5 and 6):** the question is the engine's:
`Document::firstSave()` (`app::FirstSave`: none, BurrTools, newer), the
snapshot's `firstSave` (`burrTools`, `newer` or null). Set as a file opens,
from its origin (none for a document that stands for no file), kept by
`convertGrid` (whose Save writes over the file it was read from: a
converted BurrTools or newer file was saved over with no question),
carried by a rescue copy in its base and, when the copy has none (none
known, or past 1 MiB), in its record (`document.saveRescue`'s reply,
`RescueInfo.firstSave`, given back to `document.open` and `openBytes` with
`dirty`); cleared by a save. `askFirstSave` reads only it:
`openedFromBurrTools`, the "From BurrTools" prefix and the
`document.changes` lookup are gone, and `firstSaveDone` is set only by the
answer (the save that writes clears the engine's). So a rescue copy of a
newer file asks too, and one written by a build without a release. Tests:
`test_open_report.cpp` ("the first save's question"), the contract suite
(`document_first_save`), `app.test.ts` (the record), `open-text.test.ts`,
`open-repairs.e2e.ts` (a converted BurrTools file's Save asks; a rescued
one asks, its base carrying the question, and one whose base is past
1 MiB, its record carrying it).

**Audit fix (stage I, finding 4):** the BurrTools note said the original
is kept, but a save whose `before` copy failed wrote over it all the same
(said once a session, so a second file not at all). The first save over a
BurrTools or newer file (the snapshot's `firstSave`, a save that writes
the document's own file: Save, a close's Save, Save As onto the file
itself) now needs its `before` copy, as the cleanup save on open does:
`Files.keepOriginal` keeps it after `askFirstSave`, before any write or
wait (`save`, `saveAs`, `closeSaveTarget`); when it cannot be kept, "Save
without a backup?" (`#noBackup`, `noBackupSaveText`: why the backup failed;
Save Anyway red, Cancel the default) asks, at each such save, and Save
Anyway gives that document's write SaveWhy's `withoutBackup`. `Store.save`
holds the rule itself (`backupFirst(why, firstSave)`: "Not saved: no
backup of the file could be kept first (…)" unless `withoutBackup`). A
backup not kept is said after "Saved …" at each save where it fails
(`backupFailTold`, once until one was kept, is gone: the question covers
the original, but a later save's lost copy is worth a word too).
`BURRTOOLS_SAVE_TEXT` says "kept for 90 days". Tests: `store.test.ts`
(Save and Save As onto the file refused without the copy, Save As
elsewhere written, Save Anyway written with its words, a kept original
written), `open-text.test.ts`, `open-repairs.e2e.ts` (the audit's
scenario: the backups' folder a file; the note's Save asks, Cancel writes
nothing, the next Save asks again and Save Anyway writes, saying no backup
was kept; a later save says it again; a second BurrTools file is asked
again).

### Stage H: Manage Save Files (renderer)

**Agent:** Opus 5.5, high.

- The menu item (`web/src/main/menu.ts`, View, under Manage Cache and
  Autosave Files), the command (`keys.ts` table if it gets a key: none
  planned), the dialog `web/src/renderer/shell/save-files.ts` and its CSS,
  as the design says; Restore through `document.open` with `as` and
  `dirty`; Open as Copy in a new window.
- An e2e spec (`save-files.e2e.ts`): two saves make two backups with their
  changes; Restore opens the older one with the dot and Save makes a third;
  Delete asks and deletes.
- The user guide's page for the dialog (`site/`, beside the cache
  manager's) and its screenshot (`just docs-screenshots` for that page);
  `docs/webui-spec.md`.

**Done 2026-12-10:** View ▸ Manage Save Files… (`saveFiles`, no key)
under Manage Cache and Autosave Files; the dialog `shell/save-files.{ts,css}`
(`#saveFiles`) with its words in `save-files-text.ts` (DOM-free): the
files as a listbox of groups, each backup a row, the total above the list.
The details read a backup's record through a new `sl:backup-record`
(`saveBackupRecord`), which grants nothing: `readSaveBackup` also grants
the file it is of (write access, for Restore), so only Restore calls it.
Restore is `Files.restoreBackup` (`confirmDiscard('restore the backup')`,
then `Store.openRescue(file, path, name)`: `document.open {path, as,
dirty}`; `claimPath` and Open Recent as an open; the dialog closes); off
for a file gone (open it as a copy). Open as Copy: `sl:backup-open-copy`
(`openBackupCopy(id)`): main reads the backup by id and opens a window
whose first command is the new `openCopy {path, name, time}` (granted by
`send`, as `openPath`; a document command, so held for the first
document), which opens it untitled and clean (`Store.openUntitledCopy`,
`as` null) as "Bob (backup 2026-12-10 14.05).xmpuzzle". Delete and Delete
All ask (`#saveFilesDelete`, `#saveFilesDeleteAll`). Beyond the plan:
files.css's `.chg` rules (the Unsaved changes list, ec1c171) were
unscoped and drew a box around the Solver's Search Options "1 changed"
(run-card's own `.chg`): scoped to `.cfm`. The screenshots' "other tilts"
case answers the dropped-results notice (`continueDropped`) after
`tray.set`; its PNG is as before. The dialog's shot is
`guide/save-files-dialog.png`, taken by `guide-pages.docs.ts` beside the
merge dialog's (the temp folder's path shown as `/Users/me/Puzzles`).
Guide: data-storage.md "Save backups"; webui-spec section 1. Tests:
`save-files.e2e.ts` (new: two saves and their changes, Restore asking
first then with the dot and the file untouched, Save a third; Delete asks,
a file gone in gray with no Restore, Open as Copy a new untitled window,
Delete All), `save-files-text.test.ts` (new), `save-backups.test.ts` (the
record grants nothing, the copy's window by id), `app.test.ts` (the menu
item, `openCopy`'s check).

### Stage I: audit and finish

**Agents:** the audit, Fable 5.2, xhigh, a fresh agent (Opus 5.5, xhigh
where Fable is not available); the rest, Opus 5.5, medium.

- An audit by a fresh agent of stages A to H against this plan, and its
  fixes as a commit of their own.
- `docs/ARCHITECTURE.md` map lines for every new file, the rules changed
  (io: the version; app: the open report and `openDirty_`; web main: the
  backups); stage A's decision and the next free number after it (save backups); `RELEASE_NOTES.md`
  only at release.
- `just test-all`, the contract tests, `just regress-text` (the CLI's
  output: the version written must not show there), `just check` on the
  changed files, `just app-check`, `just app-test`, and the e2e specs the
  stages touched, each alone. Then this plan moves to
  `docs/PLAN_FINISHED/`.

**Audit (stage I), 2026-12-10:** Fable 5.2, xhigh, a fresh agent, on
7503157; verdict go with fixes (`tmp/file-repairs-audit/stage-I-audit.md`,
git-ignored). Each finding fixed by Opus 5.5:
1. Cleanups that removed what the file holds were saved on open: such a
   repair is now a loss (the dot, the list, never saved on open). f8ce173.
2. A save backup opened by its own path was written over: a backup is never
   a document's own file (an untitled copy; no backup of a backup). 15f03ea.
3. A save could write the document opened after it began: `document.save`
   takes the revision and refuses, writing nothing. f8ce173.
4. The BurrTools note said the original was kept when it might not be: the
   first save keeps it first, or asks "Save without a backup?". 15f03ea.
5. A rescue copy's first-save question hung on an engine sentence: the
   engine holds it (`Document::firstSave`, the snapshot's `firstSave`). f8ce173.
6. After Convert grid a newer or BurrTools file was saved with no question:
   `firstSave` is kept by Convert grid. f8ce173.
7. A hexagonal or cairo file was taken for BurrTools': those grids are a
   ShapeLogic mark (since 1.7). f8ce173.
8. Minor: `fixturePath` refuses paths in `tests/data` and `site/public`;
   `tools/dist.ts` refuses to pack 0.0.0. 15f03ea.

**Done 2026-12-10 (finish):** ARCHITECTURE.md's rules (app: the opened
losses' mark and `firstSave_`; web: the backups), decision 0063 (save
backups), this plan's design text where the build differs, and this plan
moved to `docs/PLAN_FINISHED/`. A test path in `store.test.ts` named
`bt.xmpuzzle` (15f03ea) failed `just check-names`: now `burr.xmpuzzle`.
Checks: `just test-all` (one sliding pause sweep failed under load, passed
alone four times; not this plan's code), `just regress-text --tier all`,
`just check` on the changed C++ files, `just app-check`, `just app-test`
(1404), the 16 e2e specs the stages touched, each alone: all pass. `just
docs-screenshots`: 13 of 15; "the Play tab" (a klotski drag finds no piece)
and "the Play tab on a stacking puzzle" (the played game's Unsaved changes
question stops the next open, since main's 5f230f6) fail, alone too; their
PNGs are as before. `just site-build`: only the stale demo's test.

## Status

| Stage | What | Agent | State |
|---|---|---|---|
| 0 | worktree | Opus 5.5, low | done 2026-12-10 |
| A | version in the file | Opus 5.5, high | done 2026-12-10 |
| B | open report | Opus 5.5, xhigh | done 2026-12-10 |
| C | dot for a loss | Fable 5.2, high | done 2026-12-10 |
| D | saved games | Opus 5.5, high | done 2026-12-10 |
| E | backup store | Opus 5.5, xhigh | done 2026-12-10 |
| F | cleanup save on open | Opus 5.5, xhigh | done 2026-12-10 |
| G | newer and BurrTools files | Opus 5.5, medium | done 2026-12-10 |
| H | Manage Save Files | Opus 5.5, high | done 2026-12-10 |
| I (audit) | audit of A to H | Fable 5.2, xhigh (audit); Opus 5.5 (fixes) | done 2026-12-10 |
| I (finish) | docs, checks, plan moved | Opus 5.5, medium | done 2026-12-10 |

D is independent of the rest and can be built first. F needs B, C and E
(a file is written on open only once a backup is kept). G needs A and B.

## Points left open

None that need the user before building. Two are decided here and can be
changed at review:

- Backups have no size limit, only the 90 days; the dialog shows the
  total. A file saved very often with many solutions could take a lot of
  space within 90 days. A limit (for example the newest 50 per file) is a
  small addition to stage E.
- There is no setting to turn backups off.
