# Plan: listing what changed since the last save

## Context

Written on 2026-12-04, in the worktree
`/Users/colin/git/shapelogic/feature_slide-relaxed-switch` (branch
`feature/resume-dialog`, at 460e1f6 with that branch's Resume work
uncommitted), for the user's request, "level 2" of tracking changes since
the last save: the engine keeps track of the important things that changed
since the document was last saved or opened, so that the app can tell the
user what changed and what would be lost. The list is shown in two places:

1. the "Unsaved changes" question before a close, an Open or a New
   (`web/src/renderer/shell/files.ts` `askSave`), which today says only
   "The puzzle “X” has unsaved changes. Save before you …?";
2. the mark after the puzzle's name at the top right
   (`web/src/renderer/shell/topbar.ts` `render`: `<span class="dirty"
   title="Unsaved changes">●</span>` inside `#fname`, drawn when
   `store.unsaved`), as its tooltip, with a keyboard way to the same list.

What matters most: solutions found (per problem, with their moves), a solve
that finished or is paused (and whether the paused search saved on disk
would be orphaned), problems added, removed or edited, shapes and colors
edited, a sliding puzzle's start and goal, the notes, the settings stored
in the file, a game in progress on the Play tab (with its count of moves),
pictures added. Less: what only changes the view. The list must stay small
however long the session and however many solutions a solve finds ("and
4,200 more").

**The user's decision on the Play tab's games** (2026-12-04): "An
in-progress game absolutely needs to be part of the recovery file, and it
would be very nice to be able to tell the user that one of the changes not
saved yet is a play game in progress with X number of moves made." So the
engine holds each problem's game as it is played (stages 1 and 2, which
come first and stand alone: they close a loss that happens today), writes
it in the rescue copy and the crash recovery journal's copy, and lists it
with every other change ("Problem “Board 1”: game played by hand, 34
moves, not saved"), without making the document's undo, revisions or
dirty flag carry it.

The plan recommends a design, splits it into stages for single agents, and
ends with the points the user decides. Nothing is built by it.

## What the code does today

### The dirty flag

| Where | What |
|---|---|
| `core/shapelogic/app/document.cpp` `Document::dirty()` | `solveDirty_ \|\| currentStamp() != cleanStamp_`. Every undo step gets a stamp (`pushStep`: `step.stamp = ++stamps_`); `currentStamp()` is the top step's, or `baseStamp_` with none (moved up by `dropOldestSteps` past the depth or the byte budget). |
| `Document::save` | Refused while `solving()`; writes the file (`io::savePuzzle`), then `cleanStamp_ = currentStamp()`, `solveDirty_ = false`, a revision with an empty `ChangeSet`. A failed write changes nothing. |
| `solveDirty_ = true` | `solveLaunch` (a run started), `solveAbort` (both branches), `poll()` when a run ended or an analysis's results went in, `importPaused`, `importBytes`, `convertGrid` (a new document no file holds), `markUnsaved()` (a rescue copy reopened: `engine/methods_document.cpp` `documentOpen`/`documentOpenBytes` with `dirty`). |
| No edit at all | `setPlayStates` (the Play tab's games, given by `document.save`'s `play` just before the save: no step, no revision, not dirtier; refused while solving, since it writes each `Problem`'s `playState_`, which a run's session may hold). Stage 1 replaces it. |
| `engine/methods_document.cpp` | `documentSave` (path given or `s.path`; `play` first), `documentSaveBytes` (no clean mark), `documentSaveRescue` (refused unless `revision` is of the open document: `s.documentSince()`..`s.revision()`; `saveBytes`, so refused while solving; gzip at the fast level; not clean), `documentOpen` with `as` (the file the document stands for) and `dirty`. |
| `api/types.json` `Snapshot` | `dirty` (boolean) is all the front end learns. |
| `web/src/renderer/state/store.ts` `Store.unsaved` | Today `snap.dirty \|\| this.playSource?.unsaved() === true`; `unsavedChanged()` emits `{kind: 'unsaved'}` when the Play tab's games become saved or unsaved (`play/workspace.ts` `noteUnsaved`). Stage 2 makes the second half the engine's (`Snapshot.playUnsaved`). |
| `web/src/renderer/shell/files.ts` | `confirmDiscard(action)` asks `askSave` when `store.unsaved` (New, Open, an Open Recent, a drop, Import Paused); `close()` asks it too, or, with the engine not running, says the rescue copy keeps the changes. |
| `web/src/renderer/shell/rescue.ts`, `web/src/main/rescue.ts`, `web/src/main/ipc/rescue.ts` | While `snap.dirty`, the window's engine writes the rescue copy (`document.saveRescue`) after each change (300 ms after, at most every 2 s: `AFTER_MS`, `EVERY_MS`); main writes its record (`__rescue.json`: path, name, revision, time, sha256 of the copy). After a crash, `Store.openRescue` reopens it with `document.open {path, as, dirty: true}`. While a solve runs, the crash recovery journal (`solver/autosave.ts`) writes it at a save point (every run paused there first: the engine refuses the bytes while one is active), never for a stacking puzzle (its search saves itself). |
| No Revert | There is no File ▸ Revert (no "revert" anywhere in `web/src`). |

### A game played by hand, and the rescue copy

Verified in the code on 2026-12-04: **the rescue copy holds no game in
progress today.** It holds the games the file had when opened or the last
File ▸ Save gave, and nothing played since.

- The game is the page's (decision 0039: "the engine answers; the page
  keeps the game"): `play/workspace.ts` keeps `games` (each problem's
  `AnyGame`: start, moves, `at`) and `texts` (each as a save writes it,
  `saved-game.ts` `savedGameText`: the moves file's JSON with `at`). The
  engine learns a game only at a save: `Store.save` passes
  `playSource.toSave()` as `document.save`'s `play`, which calls
  `Document::setPlayStates` before the write.
- The copy is written by `document.saveRescue`, called by the main process
  (`main/ipc/rescue.ts`, from a `RescueInfo` of path, name, revision and
  time: no game crosses), which writes `s.document().saveBytes()`, that is
  `io::writePuzzle`, whose `writeProblem` writes `<play>` from
  `Problem::getPlayState()`: set only by the file's reader and by
  `setPlayStates`. The journal writes through the same call
  (`autosave.ts` `rescue` → `Rescue.saveNow` → `write`).
- The copy is written only while `snap.dirty` (`shell/rescue.ts`
  `changed()`, which runs on `{kind: 'document'}` store changes only and
  ignores `{kind: 'unsaved'}`): a game played on a clean document writes
  no copy, and `changed()` removes one that was there (`if (!snap.dirty)
  … clearRescue`).
- After the engine dies, `Store.loadAll(restarted)` moves `generation` on,
  and `PlayWorkspace.documentChanged` clears `games`, `texts` and `held`
  on a new generation: the page drops its games too. Reopen gives back the
  copy, with the file's old games, which the Restore question then offers
  as "saved with a game in progress".
- A reload of the page with the engine alive (View ▸ Reload, the dev
  server's reload, a renderer crash) loses every game: nothing outside the
  page has them.
- `files.ts` `close()` with the engine not running says "Its last changes
  are kept in the rescue copy": not true of a game.
- Decision 0039's amendment says so in its last sentence: "The rescue copy
  holds the games the file had or the last save gave (the main process
  writes it, without the page's games)."

So what is lost today at a crash: every move played since the last File ▸
Save (all of them in a file never saved with a game), on any document;
and at a page reload, the same.

### Where every change passes

- **Commands.** Every editing command of `Document` (`document_commands.cpp`)
  and of the three kinds' classes (`SlidingEdits` in
  `document_sliding.cpp`, `TrayEdits` in `document_tilted.cpp`,
  `StackingEdits` in `document_stacking.cpp`) opens a
  `Document::StepGuard` (`document_internal.h`), saves what it will change
  through the `touch*` helpers (`touchShape`, `touchProblem`,
  `touchProblemSettings`, `touchColor`, `touchNotes`, `touchWhole`,
  `touchAppendedShape`, `touchAppendedProblem`), changes it, and ends with
  `StepGuard::commit(what)`, which pushes the step and calls
  `Document::changed(what)` (a revision, `lastChange_.what |= what`). The
  one-field commands go through `editShapeField` and `editProblemField`,
  which do the same.
- **Runs and take-aparts.** `solveLaunch` and `analyseStart` open a
  `RunStepGuard` (`openRunStep`/`closeRunStep`: the "Solve P1" step that
  keeps the problem as it was), then `changed(...)`. While a run is active
  its solutions are added by the session with **no revision**: the engine's
  poll (`engine/events.cpp` `pollSolve`) tells `solve.solutionsAdded` by
  `Problem::solutionsVersion()`. When the run ends, `Document::poll()`
  makes one revision for it (`runsStarted_`), and for an analysis's
  results.
- **Outside any step.** `solveAbort` (not undoable), `poll()`,
  `setPlayStates` (stage 1: `setPlayState`, held beside the document),
  `save`, `undo`/`redo`, `endGroup` (a revision naming nothing),
  `setSettings`.
- **The sweep that exists.** `tests/unit/app/test_change_audit.cpp`
  (cleanup item 19.2) finds every command in `document.h`,
  `sliding_edits.h`, `tray_edits.h` and `stacking_edits.h`
  (`declaredCommands`: the public, non-static, non-const methods answering
  a `Result`; 81 when it was written) and fails for one that is neither in
  its table nor in its `leftOut` map with a reason (`setPlayStates` is
  there: "no edit, so it tells nothing"). For each command in the table it
  takes the file the document would save apart by kind before and after
  (`hold()`: each shape, each problem split into definition and results by
  `isResultAttribute`/`isResultChild`, images, colors, notes, rod sets,
  tray, and `rest`), and checks that every kind that changed was told, and
  that undo and redo give every byte back. That partition is already a
  "summary diff between two states of a document", proven against every
  command. (`<play>` falls in a problem's definition there today: stage 3
  makes it a part of its own.)

### Undo and redo

A step keeps the parts it changed as they were (`Snapshot`), and
`swapIn` exchanges them, so the same call undoes and redoes. Undoing back
to the step that was on top at the save gives `currentStamp() ==
cleanStamp_`: clean again, unless a run or an abort set `solveDirty_`
(undoing a run leaves the document dirty). Undoing past the save point and
editing anew leaves `cleanStamp_` on a branch that no longer exists: dirty
for good. A new step drops the redo steps (`pushStep`: `redo_.clear()`).
Only `undoDepth` steps (25 by default) and `DocumentSettings::undoBytes`
(512 MiB) are kept. The Play tab's Undo, Redo and Reset are the page's
(`game.ts` `seek`; Ctrl+Z on that tab never reaches the document,
decision 0039).

### A paused search is outside the file

- A sliding search's levels are written by the search itself into its
  folders in `Settings::slideFolder` (the cache folder's `sliding`), named
  from the problem's content and the options that name the search
  (`sliding::savedFolders`, `Document::searchFolders`). What the file holds
  of a paused sliding solve is the problem's state (`ProblemState::Solving`,
  `Problem::getPending()`, `getSearched`, `getSearchDepth`, the solutions so
  far).
- A stacking solve is paused when its search is saved in
  `Settings::panexFolder`, in a folder its problem's uid names (decision
  0044); the file's state matters less there.
- So "saved" has two meanings. The search's progress is on disk whatever
  the user does (a pause or a save point writes `state.bin`). Whether the
  saved **file** can carry that search on is what File ▸ Save decides: it
  writes the problem as paused, naming that search. After Don't Save the
  folder stays in the cache; it is carried on only if the file was saved
  with that problem paused before (with the same definition, so the same
  folder name; for stacking, the same uid). Otherwise nothing carries it on:
  the Resume work on this branch already words that case at Solve
  (`web/src/renderer/solver/resume-text.ts` `dropSavedText`: "This copy of
  the puzzle holds no paused solve to carry them on…").

## Terms

- **The saved state**: the document as the file holds it: as opened, or as
  last saved (Save or Save As).
- **The base**: what the engine keeps of the saved state to compare with:
  a small digest of each part, taken at open and at each save.
- **The list**: the entries that say how the document differs from the
  saved state, worked out by the engine when asked (`document.changes`).
- **A game**: a problem's game on the Play tab: its moves file's text
  (the board, the start, the moves, the redo moves among them), its count
  of moves and `at`, the move the board shows.
- **The live game**: the game the engine holds for a problem now, as the
  page last sent it (stage 1). **The file's game**: the one the saved
  state holds.
- **A send**: the page handing a problem's whole game to the engine
  (`document.setPlayState`, stage 2's timing). Called "a push" until stage
  2, renamed then: the Play tab's gesture that moves a row of pieces is a
  push (decision 0039's amendment of 2026-12-07), and the code, the docs
  and the guide never give the word a second meaning.
- **Lost**: what Don't Save throws away that took computing or playing:
  solutions found, a solve's results, an analysis's take-aparts, a search
  no file would carry on, a game played by hand.
- **Removed**: what Save would take out of the file: solutions, a problem
  with its solutions, take-aparts, a saved game set aside. The opposite
  danger, worth telling.
- **Orphaned**: a saved search in the cache folder that the saved file has
  no paused solve for.

## The Play tab's game in the engine (stages 1 and 2)

### Who holds the game

| | P1: the engine holds it (`document.setPlayState`; the page a view that sends) | P2: the page holds it and passes the games with each call that needs them (`saveRescue {play}`, `changes {play}`) |
|---|---|---|
| (1) The rescue copy after an engine or app death | yes: the copy is written from what the engine holds | yes, if the page sends every game through the main process with each write: the record's IPC then carries up to 16 MiB a game, every 2 s, against cleanup item 10.11 ("only the record crosses IPC") |
| (1) The journal's copy at a save point | yes, the same write | yes, the same path |
| (1) A page reload or renderer crash, the engine alive | the games stay in the engine; the new page reads them back (`document.playStates`) | lost; and the next copy the new page writes has none, so it replaces the copy that held them |
| (2) `document.changes` | the engine answers alone, for any caller (the tooltip's 4 lines, the question) | only with the page's games sent in every query (megabytes for a hover), and only the page can ask |
| (3) Undo, revisions, the dirty flag | untouched: a channel of its own (below) | untouched |
| Where "unsaved" is decided | one place, the engine (`Snapshot.playUnsaved`, the send's answer) | split, as today: the page's `unsaved()` beside the engine's `dirty` |
| Cost while playing | one call a second at most (coalesced) | none while playing; every game with every rescue write and every list |

P2 meets (1) only for engine and app deaths, not for a page reload, and
(2) only by the page attaching its games to every query, so the engine
never answers alone; it meets (3). P1 meets all three. **Recommended: P1.**
The page keeps its game as decision 0039 says (one place for the board,
Undo, Redo and the playback: `game.ts`), and the engine keeps the latest
copy of it, as text it never reads, to write and to list.

### A step, a revision, or a channel of its own

| | An undo step | A revision with no step | A channel of its own (recommended) |
|---|---|---|---|
| The document's undo | broken: `pushStep` drops the redo steps, so a move loses the document's Redo; Edit ▸ Undo on another tab would take moves back; 25 moves push every document edit past `undoDepth`; a 300 KB game a step fills `undoBytes` (512 MiB) in under 2,000 moves | untouched | untouched |
| Decision 0012's order | kept, but a step a move | each move a revision and a `document.changed`: the store reloads the whole snapshot (`store.ts` constructor), the Play tab reads its start again on every snapshot (`documentChanged` → `load()` → `sliding.playStart`) and replays the game, the rescue copy is due | no revision, no event; the call's answer carries what changed (`unsaved`) |
| `dirty()` | moved by the stamp: the game makes the document dirty and an undo of a document edit would not make it clean | needs a flag anyway (a revision does not make a document dirty) | `dirty()` unchanged; `playUnsaved()` beside it |

**Recommended: a channel of its own.** The live games are a map in
`Document` beside the problems (`play_`, by problem id), touched only on
the engine's thread, never in a step, never in a `ChangeSet`; a send moves
no revision and sends no event. "Unsaved" for games is its own flag,
`Document::playUnsaved()`: true when a live game differs from the file's
game (by text and count of moves; `at` aside, open point 9) for a problem
the document has. The file's games are `playFile_` (each problem's game
text hash and count), taken at open and set from `play_` by a save; after a
rescue copy is reopened (`markUnsaved`) they are not known until stage 5's
base gives them back, and every live game counts as unsaved. The
snapshot gains `playUnsaved`; `Store.unsaved` is `snap.dirty ||
playUnsaved`, the second from the newest of the snapshot's field and the
last send's answer (the engine answers in order, so the last answer
received is the newest).

- **The document's undo and the game's.** Edit ▸ Undo and Redo never touch
  `play_`; Play's Undo, Redo, Reset, Restart and the seek bar change the
  page's game (`at`, or the moves), and that is sent like a move. A
  document undo that changes a problem's start makes the page start its
  game anew (its rule today: "after a change of the document the start is
  read again") and send the new one: the engine links nothing.
- **A problem removed** keeps its entry in `play_` while its id is out of
  the document (left out of writes, lists and `playUnsaved`), so an undo
  that brings the problem back brings its game back.
- **While a solve runs.** The send is allowed (decision 0039: "Play is
  allowed while a solve runs"): the map is the document's and no problem a
  run holds is touched. Today's `setPlayStates` is refused while solving
  because it writes `Problem::playState_`. The writers (`save`,
  `saveBytes`, so `saveRescue`) are refused while solving already, so the
  games are written into the bytes only when no run is active: through the
  writer (each problem's game given to `io::writePuzzle`/`savePuzzle`, so
  `saveBytes` stays const), never by `Problem::setPlayState` beside a run.
  So while a solve runs a game reaches the rescue copy at the journal's
  next save point (a minute in, then spaced by its cost; a sliding search
  at the end of its level), and never while a stacking solve runs (the
  journal skips stacking, and `Rescue.changed` writes nothing while
  `snap.solving`): open point 10.
- **The count and the move shown.** The engine never reads the text
  (decision 0039's amendment). The send gives `moves` and `at` beside it,
  and the file keeps them as attributes, `<play moves="34" at="20">`, so a
  rescue copy reopened still knows them. The text becomes the moves file
  alone (`at` out of it); a file of v2.3 (no attributes, `at` inside the
  text) is still read: its counts are unknown to the engine, and the page
  reads `at` from the text as now (`savedGameAt`).

### When the page sends

- **The whole game each time, never a delta.** A send is idempotent: a
  retry, a lost answer or two sends overtaking nothing can never leave the
  engine with half a game. A sliding game's text is the board (a character
  a cell), the pieces, and about 35 bytes a move: 1,000 moves about 40 KB,
  10,000 about 360 KB, well inside the engine's line (64 MiB) and the 16 MiB
  cap (`Problem::kMaxPlayStateBytes`, about 450,000 moves).
- **Coalesced.** A change of the game (a move, Undo, Redo, Reset, a seek, a
  playback's step, Restart, an import) marks its problem's game waiting;
  the game is sent 250 ms after the last change, and at least once a
  second while changes go on (a playback, a drag on the seek bar); a newer
  game replaces a waiting one; one send in flight at a time. Only the
  problem shown changes, but each problem has its own waiting slot, so a
  problem switch never drops one.
- **Flushed before every reader.** `flush()` sends what waits and resolves
  on the engine's answer, before: File ▸ Save and Save As (`Store.save`,
  and the save at a save point), the Unsaved changes question
  (`confirmDiscard`, `close`), `document.changes` (the dialog, the
  tooltip), the rescue copy's write (`Rescue.write`, so the journal's too),
  a problem switch, the tab left, the window's `pagehide`. Calls are
  answered in the order sent (the main process sends the rescue write on
  the same engine connection, ahead of the window's later calls:
  `main/ipc/rescue.ts`), so a game sent before a write is in that copy.
- **The rescue copy follows.** `Rescue` writes while `store.unsaved` (no
  longer `snap.dirty` alone), is told by `{kind: 'unsaved'}` and by each
  send answered (a send count the store keeps beside the revision), and
  writes again when a send was answered while it wrote. With the copy's
  300 ms and 2 s, a crash loses at most the last 3 s or so of moves, as an
  edit loses its last 2 s today.
- **Failures.** Each send carries the snapshot's revision; the engine
  refuses it (`invalid_state`) when that revision is not of the open
  document (`s.documentSince()`..`s.revision()`, as `saveRescue`): a game
  sent after another document's open went out never lands on its problem
  of the same id; the page drops it. `not_found` (the problem removed
  meanwhile): dropped. `invalid_argument` (past the cap): told once, "The
  game of P1 is too long to keep with the puzzle", and that problem's game
  is no longer sent. `disconnected`: kept (below). A send is never
  refused for a solve.
- **Another document.** Games waiting to be sent are dropped when the
  store's generation moves on; the question before it (Save, Don't Save)
  flushed them first.
- **The window's close.** The question flushes first and asks on
  `store.unsaved`; Save saves the live games; Don't Save removes the copy
  as now. With the engine not running, the copy's last write holds the
  games, so "the rescue copy keeps the last changes" becomes true of them.
- **The engine's death.** The new engine has an empty document, so nothing
  can be sent to it. The page keeps the games it held, by problem
  position, until the offer is answered, with the revision of the last
  rescue copy it wrote of that document when that copy had the same
  problems in the same order (`Store.rescueWritten`: the snapshot's
  problems at the revision the copy was written at, which its record
  names). Reopen: when the copy's record has that revision and the
  reopened document as many problems (the positions are the same
  problems), the page sends the games it held that differ from the
  copy's (the moves of the last moments, a solve carried on since the
  journal's copy or not); else the copy's stand. Discard drops them.
- **The page's reload.** The engine kept the games: the new page reads
  `document.playStates`, which marks each game `saved` (the file's) or
  not, and takes back the ones not saved without the Restore question.
- **A rescue copy reopened** gives its games back in the Play tab without
  the Restore question (the user chose Reopen already), with the flash
  "The game of P1 restored: 34 moves".
- **Start Over** (the Restore question) sends no game for each problem
  whose file's game it sets aside: the live game is none, the file's is
  not, so it is an unsaved change, listed as removed (open point 8;
  today it is not counted at all).

## The designs compared

| | A: event log fed by the mutations | B: summary diff of the base and the document | C: hybrid (B, plus edit counts from the steps) |
|---|---|---|---|
| Where it is fed | each `StepGuard::commit`, `closeRunStep`, `poll`, `solveAbort`, the session's solutions (no revision), the Play tab's pushes… | nowhere: two places take the base (open, save), one function compares | B, plus a count per shape, problem and color kept by `pushStep`, `undo`, `redo` |
| A change kind forgotten | silent: a command added without its log line gives a false "no changes" | impossible at the mutation; a part of the file the digest leaves out is caught by a test (below) | as B; a missing count is cosmetic |
| Undo, redo | each entry needs its inverse; undo past the save point, then new edits, is hard to word | free: undo back to the saved state compares equal | as B |
| Many changes | grows with the session; needs coalescing rules per kind | bounded by the document's size, one entry per part | as B |
| A solve finding 1M solutions | an event per solution, or hooks in the session | a count of ids over a mark, when asked | as B |
| What is lost | what happened, not what differs (a solution found then deleted is two events) | exactly what the file would differ in | as B |
| Cost | O(1) per change, always | O(document) per question, nothing meanwhile | as B; a counter per step |
| Rescue copy | the log must be written beside the copy | the base must be written beside the copy | as B |
| "3 edits" | yes | no | yes |

**Recommended: C.** The truth (what differs, what is lost) comes from
comparing the base with the document, never from a log that a forgotten
line would leave short; undo, redo and long sessions need nothing; the work
is done only when the list is asked for (a hover, the question), never
during edits or a solve. The edit counts, which only the steps know, are a
decoration on top: shown when positive, never deciding what is listed. The
live games (stage 1) are one more part compared, so the Play tab's game is
listed as every other change is.

## Design

### The base

`ChangeBase` (new, `core/shapelogic/app/unsaved_changes.h`): one digest per
part, keyed by the document's ids, 64-bit hashes (`base/fnv1a.h`) and a few
numbers. It holds no solution, no cells and no game's text, so its size is
O(shapes + problems + colors), whatever the solutions and the games.

| Part | Digest of | Entry kinds it gives |
|---|---|---|
| Lists | the ids of shapes, colors, problems, rod sets, in order | `shapeAdded`, `shapeRemoved`, `colorAdded`, …, `order` |
| Shape (each) | its name, weight, own color, size and cells (the voxel's bytes; the hotspot left out: runs move it, `prepareShapesForSolving`), its picture stack and border | `shape` (which of cells, name, weight, color changed), `images`, `border` |
| Pictures | each picture's bytes (`<images>`) | `images` ("2 pictures added, 340 KB") |
| Color (each) | its RGB | `color` |
| Problem definition | what the file writes of it without its results and its game (the text `io` writes, with `isResultAttribute`/`isResultChild`'s parts, `<play>`, the marks, the stacks and the solver options taken out) | `problem` (pieces, result, groups, color rules) |
| Problem layout | `Problem::slideMarks` (decision 0027), a stacking problem's stacks | `layout` ("start position changed") |
| Problem solver settings | `getSolverOptions()` | `solverSettings` |
| Problem results | state, assemblies, saved solutions, `getUsedMs`, `getSearched`, `getSearchDepth`, `getTriedApart`, pending present, `lastSolutionId()` (the mark), how many have a disassembly | `solutions`, `solutionsRemoved`, `solve`, `disassemblies` |
| Problem paused search | paused or not; the definition hash; the uid | `search` (stage 4) |
| Problem other tilts | what the file writes of `<otherTilts>` (decision 0056; added with the merge of main, 2026-12-07) | `solve` |
| Problem game | the file's game: its text's hash and its count of moves (`playFile_`, stage 1); compared with the live game (`play_`), not with the problem's `<play>` | `game`, `gameRemoved` |
| Notes | comment and its popup flag | `notes` |
| Tray | what `writeTray` writes | `tray` |
| Rod sets (each) | what `writeRodSets` writes of it | `rodSets` |
| The rest | the puzzle's attributes and preserved XML | `other` ("other parts of the file changed") |

The definition, tray and rod-set digests hash the text the file writer
writes (`io/puzzle_file_internal.h` `writeProblem`, `writeTray`,
`writeRodSets`, through a small `io` function stage 3 adds), so a field
added to the file later is in the digest by itself. Cells are hashed from
the voxel's own bytes, not its text: a 2^24-cell shape is milliseconds.

### When the base is taken

| Entry point | Base | Origin (told with the list) |
|---|---|---|
| `Document::open`, `openBytes` | the document as read | `opened` |
| `Document(GridKind)`, `newTilted` | the new, empty puzzle | `new` (the list is what was added) |
| `importFile`, `importBytes` | the imported puzzle | `imported`: "Imported from another program's file: not saved as a ShapeLogic file yet" |
| `convertGrid` | the converted puzzle | `converted`: "Converted to the rhombic grid: the file still holds the bricks puzzle" |
| `importPaused` | the imported puzzle | `importedPaused`: "Opened from a paused solve file: not saved as a puzzle file yet" |
| `save` (Save, Save As, any path) | the document saved, after the write succeeded | `opened` |
| `markUnsaved` with a base (a rescue copy, stage 5) | the base the copy carried | `rescued` |
| `markUnsaved` without one | none | `rescuedUnknown`: one entry, "Changes kept from a rescue copy: not known in detail", severity lost |

`save` is refused while anything runs, so a base is never taken mid-run.
`save` writes the live games and takes them as the file's (stage 1), so the
base holds the games saved; a send never takes a base.

### The list

`Document::unsavedChanges(const ChangeQuery&)` (new): the base against the
document now, read through `readProblem` for problems a run writes. The
answer, `UnsavedChanges`: `entries` (at most `limit`), `more` (entries left
out), `moreLost` (of those, how many are lost), `origin`, `dirty`
(`dirty() || playUnsaved()`), `sameAsSaved` (dirty, and no entry: changes
made and undone; asked with the cache folders, a search left in the cache
is an entry, so it is not said while an undone solve's search is there:
"Searches left behind" below).

An entry, `UnsavedChange`: `kind`, `severity` (`lost`, `removed`, `edit`,
`minor`), `subject` ("Problem “Board 1”", "Shape “Heart”", "Board B1",
"Color C2", "Notes": the name the list shows, else the label), `text` ("1
solution found (212 moves)"), the ids it is about (`problem`, `shape`,
`color`: those still in the document), `edits` (the count, when positive),
`moves` (a game's count, when known), and for a search `folders` and
`bytes`. The app shows `subject: text`; it works nothing out.

Entries come in order: lost first (by problem order), then removed, edit,
minor; within a severity by the lists' order.

| Kind | Severity | Example text |
|---|---|---|
| `solutions` | lost | "1 solution found (212 moves)"; "4,200 solutions found (fewest 18 moves)"; brick puzzles: "12 solutions found" |
| `solve` | lost | "solved: no solution (1,234,567 arrangements searched, 3 min)"; "search went from 98 to 104 moves deep"; "solved: 3 solutions" |
| `search` | lost or edit | stage 4's table |
| `game` | lost | "game played by hand, 34 moves, not saved"; shown before its last move: "game played by hand, 34 moves (shown at move 20), not saved"; the file has another: "game played by hand, 40 moves, not saved (the saved file has one of 34 moves)"; counts unknown (a v2.3 file's game reopened from a rescue copy): "game played by hand, not saved" |
| `gameRemoved` | removed | "saved game of 34 moves set aside (Save removes it from the file)" |
| `disassemblies` | lost / removed | "120 solutions taken apart"; "take-aparts of 3 solutions removed" |
| `solutionsRemoved` | removed | "3 solutions removed (Save removes them from the file)" |
| `problemAdded` | edit (lost when it has results or a game) | "added"; "added, with 2 solutions found" |
| `problemRemoved` | removed when the file's copy has solutions or a game, else edit | "removed (the saved file has its 5 solutions)" |
| `problem` | edit | "pieces changed"; "result changed"; "color rules changed" |
| `layout` | edit | "start position changed"; "start and goal changed" |
| `solverSettings` | edit | "Solver settings changed" |
| `shapeAdded`, `shapeRemoved` | edit | "added"; "removed" |
| `shape` | edit | "cells and name changed (3 edits)" |
| `images`, `border` | edit | "picture added"; "2 pictures added (340 KB)"; "border changed" |
| `colorAdded`, `colorRemoved`, `color` | edit | "changed (#c80000 to #0000c8)" |
| `notes` | edit | "changed" |
| `tray`, `rodSets` | edit | "tray changed (10 by 8, tilt 1/2)"; "rod set R2 changed" |
| `order` | minor | "shapes reordered"; "problems reordered" |
| `other` | edit | "other parts of the file changed" |

**Solutions found** are told by the mark: the solutions whose id is above
the base's `lastSolutionId()` are new (ids never repeat: `countOnFrom`);
the base's count less those at or below the mark that are still there is
what was removed (negative: solutions an undo past the save brought back,
"2 solutions the saved file does not have"). One walk over the ids, under
the problem's lock: the list can be sorted (`sortSolutions`), so it is not
in id order. Moves are read from the first new solutions only
(`Disassembly::sumMoves()`), the fewest of them when there are more than
three.

**The same again is no change** (audit A's fixes, 2026-12-07). Ids are
given anew to what is made again, so by ids alone the same answer solved
again read "1 solution found" beside "1 solution removed", and a shape
deleted and made again "added" beside "removed", though the file would be
the same. So the base also keeps a hash of the solutions as the file
writes them (`ResultsBase::content`; of a problem with at most 64
solutions of at most 4,096 moves together: `kMaxChangeContentSolutions`,
`kMaxChangeContentMoves`), and as many solutions under other ids whose
text is the same are the file's: none found, none removed, none "taken
apart again" (the solve's counts and time are told as ever: "solved again
(…)" where they differ). Past those bounds the ids decide, as before. And
a shape, color or rod set the base does not have whose digest is that of
one the base has and the document lacks stands under that one's id
(`sameAgain`, in `changeStateOf`): made again the same at the same place
it lists nothing, elsewhere "reordered". Never the other way: both are
taken only where what the file would write is equal. Left as it was: two
equal shapes that changed places read "Shapes: reordered" (two equal
boards also "Board B1: renumbered"): 20 of the 344,543 steps of the
audit's fuzz, and nothing else, list something while the file is the same.
The base costs more for the text: 9 ms for the largest fixture in the
debug build (0.7 ms before), 1.3% of its load, within the budget of 5%.

**A game** is told by comparing the live game with the file's: a live game
whose text or count differs is `game` (lost), with the live count and,
when `at` is below it, the move shown; a file's game with no live game is
`gameRemoved`. The move shown alone never makes an entry (open point 9).
Whether the game reaches the Goal is not said: the engine would have to
replay it.

### Coalescing and caps

- One entry per part and kind: a shape edited 200 times is one entry.
- More than 5 entries of one kind in a row of the same subject kind are one
  ("12 shapes added", "7 problems edited"), keeping the lost ones apart.
- `limit` (default 100, at most 1000) cuts the list; `more` and `moreLost`
  say what was left out, and a lost entry is never cut before an edit
  entry. A line's text is at most 160 characters.
- So the list is bounded by the document's own size and the limit; nothing
  grows with the session, with the solutions or with a game's moves.

### Edit counts

`Document::Step` gains the ids its command named (the `ChangeSet`'s
`shapes` and `problems`, and the color of a `Color` snapshot), and the
document a `std::map<Id, std::int32_t> edits_`: `pushStep` of a command's
step (not a run's) adds one per id, `undo` takes one off, `redo` adds it
back, `save` and every base clear it, a removed id drops out. A step pushed
by a group counts once. Shown only when the diff lists that part and the
count is positive; a step with no ids (a list changed) counts nothing.
Dropped steps (the depth) need nothing: they can no longer be undone. A
send is no step and counts nothing: a game's line gives its moves instead.

### Undo and redo

The list compares states, so:
- Undo back to the saved state: no entries. If `dirty` is still true (a run
  was undone: `solveDirty_`), `sameAsSaved` is true and the app says "The
  changes were undone: the puzzle is as it was saved."
- Undo past the saved state: the parts that differ are listed as any
  difference ("Shape “Heart”: cells changed"), with no count (the count is
  not positive), so the line is true either way: the file has what the
  document lacks.
- Redo: compared again; the counts come back with it.
- The document's undo never changes a game's line (the game is no step);
  the Play tab's Undo and Redo change only `at`, which makes no entry.

### Solves and saved searches (stage 4)

What the list says of a problem's search, from its session (state, the
progress's depths) and its folders (`sliding::savedFolders`, the panex
folder; bytes by a walk of them, the offload folder's copy included):

| Now | The saved file | Entry (severity) |
|---|---|---|
| Running | anything | "solve running, 210 moves deep (106 + 104). Save pauses it at a save point and saves it." (lost) |
| Paused, search in the cache | paused, same definition (sliding) or same uid (stacking) | "search paused 210 moves deep (106 + 104), 412 GB in the cache folder; the saved file carries it on from here" (edit: Don't Save loses only the counts and time since the save) |
| Paused, search in the cache | not paused, or another definition, or the problem is new | "search paused 210 moves deep (106 + 104), 412 GB in the cache folder; the saved file has no paused solve, so after Don't Save nothing carries this search on: it stays in the cache until deleted (View ▸ Manage Cache and Autosave Files)" (lost) |
| Paused in memory, nothing saved on disk | anything | "search paused 12 moves deep: not saved on disk; Don't Save loses it" (lost) |
| Finished | not finished | `solve` (lost) |

The per-end depths ("106 + 104") are given where the session or the saved
state tells them (stage 4 finds where: the two-ended progress and the
state `sliding::pendingCarryPlan` reads); else the total depth. Nothing of
this deletes or writes a folder.

**Searches left behind** (audit A's fixes, 2026-12-07). A search can stop
being found while the solve stays as the file has it, and a solve can go
while its search stays in the cache:
- A problem comes to another name for its searches. A sliding problem's
  key (`sliding::savedSearchesKey`) has its starts and goals, whose marks
  name shapes by their places: a shape moved in the list, a shape made and
  moved up among the pieces, or a board added gives another key while the
  state, the counts and the waiting starts stay the file's. A stacking
  problem's folder goes by its stacks, which Move disc changes. The key is
  not changed for this: searches saved by earlier versions go by it.
- The paused solve goes and its folders stay: an undo of the run, an abort
  of a solve the file has paused (no session: nothing is deleted), an edit
  that resets the solve, the problem deleted.

So the comparison also looks under the names the problem's searches had:
the saved file's (`SearchBase::name`, where the file carries a search on:
a sliding problem's while the file has it paused) and those the document's
own solves started under (`Document::searchNames_`, the last four of a
problem; `sliding::savedSummaryNamed`, `panex::savedFolderNamed`). Each
search found there that no paused solve of the document finds is a
`search` entry with its folders and bytes (the lost ones stand first, so
before the edit that caused them):

| What still finds the search | Entry (severity) |
|---|---|
| The saved file's paused solve alone | "search paused 6 moves deep (3 + 3), 1.5 KB in the cache folder; only the saved file’s paused solve finds it: after Save nothing carries it on" (lost). "saved search …" where the document has no paused solve of the problem any more (aborted, reset, the problem deleted: beside "results of the solve removed (Save removes them from the file)"), or has begun another search since |
| Nothing: the document's paused solve saved it before a change | "search paused 6 moves deep (3 + 3), 1.5 KB in the cache folder; the puzzle has changed since, so Continue begins it again unless Undo brings it back" (lost). In place of "not saved on disk", which is said only where nothing is found under any of the names |
| Nothing: its solve is no longer in the document (undone) | "saved search 6 moves deep (3 + 3), 1.5 KB in the cache folder; no paused solve finds it, so nothing carries it on unless Redo brings its solve back" (lost; edit where no step would bring a solve back: it is told for what the cache holds, and neither choice changes it) |

"unless Undo", "unless Redo" or "unless Undo or Redo brings it back" is
said when an undo or a redo step of the document is a solve of the
problem. A line too long for the cap drops the ends, then the folders,
never what becomes of the search. Such an entry makes the list non-empty,
so `sameAsSaved` is not said beside it; asked without the cache folders
nothing is known of the disk, and the list is as before. Not told: a
search under a name older than the problem's last four solves here; a
search that a Save already made left behind, where no solve of this
document started it (the first row's case once saved: the line before the
Save was the warning); and after a rescue reopen what went by the names of
the document's own solves, which the copy's base does not carry: the saved
file's name is still looked under, so the first two rows hold where the
search is saved under that name (without the Undo hint), the third row is
not told, and a search begun here under a name the file never had (an
unsaved change of the starts before its solve, another after its pause)
reads "not saved on disk" again. Carrying the names in the base's text
would close that (open).

**For stage 8.** A `search` entry's own words say which choice leaves the
search with nothing to carry it on: Don't Save ("so after Don’t Save
nothing carries it on"), Save ("after Save nothing carries it on") or
either ("so Continue begins it again", "so nothing carries it on"). All
are `lost`, so a group titled "Lost if you don’t save" would contradict
the second: the `search` entries need a title that fits them all (their
own group, "Saved searches", or the lost group's title without "if you
don’t save"), and the Don't Save tip must not count the Save ones among
what Don't Save throws away.

### Rescue copies and crash recovery (stage 5)

The copy itself holds the live games from stage 1 on (the writer writes
`play_`). What must survive the crash besides is the base, relative to the
saved file, not to the copy. Two ways:
- **Recompute against the file on disk** (open the file `as` names and
  diff): no id survives a reload, so shapes would be matched by position;
  the file may have been changed since (another window, another program);
  an untitled puzzle has no file. Rejected.
- **Carry the base with the copy (recommended).** `document.saveRescue`
  answers, beside the revision, `base`: the base re-keyed to the copy's
  positions (shape n, problem n, color n, rod set n, or none for a part the
  saved file does not have), each problem's new solutions as index ranges
  of the copy's list (capped at 1,000 ranges; past it the count alone),
  each problem's file's game (hash and count, so the reopened document
  knows `playFile_` again), the edit counts, the origin; versioned, at most
  1 MiB (past it, none). The main process keeps it in the rescue record
  (`__rescue.json`), whose sha256 of the copy already ties record and copy.
  Reopened, the record's `base` goes to `document.open {path, as, dirty,
  base}`, and the engine takes it on (`Document::adoptChangeBase`): the
  list is what it was before the crash, the game's line included. A
  missing or unreadable base (a record of an earlier version, a sha
  mismatch, a version number this one does not know, counts that do not
  fit the copy) gives the `rescuedUnknown` origin, never a false "no
  changes", and leaves the file's games unknown (every live game unsaved).
  Embedding the base in the copy's XML was weighed and left: the copy would
  stop being a plain puzzle file, and an unknown element is kept by the
  reader (`PreservedXml`) and could leak into the user's saves.

### The API

Following api/README.md "Adding a method".

**Stage 1 (the game held by the engine):**
- `document.setPlayState` (`api/document.json`): params `{problem:
  ProblemId, revision: Revision, game: PlayGame | null}` (null: no game);
  result `{unsaved}` (`playUnsaved()` after it); errors `not_found`,
  `invalid_argument` (control characters other than tab and line breaks,
  past `Problem::kMaxPlayStateBytes`, `at` above `moves`), `invalid_state`
  (the revision is not of the open document). Allowed while solving. No
  revision, no `document.changed`.
- `api/types.json`: `PlayGame {text, moves, at}` (`moves` and `at`
  integers, at most a bound in `engine/convert.h`, rows in
  `test_api_tables.cpp`); `PlayState` gains `moves?`, `at?` (absent when
  not known: a v2.3 file's game) and `saved` (it is the file's game);
  `Snapshot` gains `playUnsaved` (required).
- `document.playStates` answers the live games (allowed while solving, as
  now).
- `document.save`'s and `document.saveBytes`'s `play`, the `PlayList`
  definition and `kMaxPlayList` are removed: the engine writes the live
  games, so there is one way to set a game.

**Stage 6 (the list):**
- `document.changes` (`api/document.json`), params `{limit?}`, result
  `UnsavedChanges` (`api/types.json`): `{revision, dirty, sameAsSaved,
  origin, entries: ChangeEntry[], more, moreLost}`. `ChangeEntry`:
  `{kind, severity, subject, text, problem?, shape?, color?, edits?,
  moves?, folders?, bytes?}`; `ChangeKind` (with `game`, `gameRemoved`),
  `ChangeSeverity`, `ChangeOrigin` enums with their `Names` tables in
  `engine/convert.{h,cpp}` and rows in `tests/unit/engine/test_api_tables.cpp`.
  Allowed while solving (a query).
- `document.saveRescue`'s result gains `base` (a string, opaque to the
  app); `document.open` and `document.openBytes` take `base` (only with
  `dirty`; invalid_params otherwise).
- No new event. `document.changes` is a query, not a mirror: the renderer
  flushes its sends, asks it when it shows the list, and keeps an answer
  only while its `revision` is the snapshot's and no send was answered
  since (decision 0012's order: a call's reply, then its
  `document.changed`, then the poll's events; an older answer is asked
  again). While a list is on screen, `document.changed`,
  `solve.solutionsAdded` and a send answered ask again (coalesced, as
  `document.get` is: `{coalesce: 'document.changes'}`).
- Every mutating engine method is a thin call of a `Document` command, so
  the core's sweep covers the API; the engine keeps no saved state of its
  own but `s.path`.

### The app (stages 7 to 9)

**The question** (`files.ts` `askSave`, used by `confirmDiscard` and
`close`): the Play tab's sends flushed, then `openDialog` (it has `body`
and `wide` already) with the text as now, then the list from
`document.changes {limit: 100}`, the game's lines among the engine's, in a
scrolled box (at most about 40% of the window's height):

```
Unsaved changes
The puzzle “Abe 1 to 8 Heart” has unsaved changes. Save before you close the window?

Lost if you don’t save (3)
  Problem “Board 1”: 1 solution found (212 moves)
  Problem “Board 1”: game played by hand, 34 moves, not saved
  Problem “Board 2”: search paused 210 moves deep (106 + 104), 412 GB in the
    cache folder; the saved file has no paused solve, so after Don’t Save
    nothing carries this search on
Changes (4)
  Shape “Heart”: cells and name changed (3 edits)
  Problem “Board 1”: start position changed
  Problem “Board 3”: 2 solutions removed (Save removes them from the file)
  Notes: changed
  … and 12 more

            [Cancel]  [Don’t Save]  [Save]
```

- The question opens at once, the list "Listing the changes…" until the
  answer comes; after 2 s, or on an error, "The changes could not be
  listed." The list never holds the question up, and an empty or failed
  list never skips it: `store.unsaved` decides that, as now.
- `sameAsSaved`: "The changes were undone: the puzzle is as it was saved."
- Buttons as now: Save the default and `pri`; Don't Save `danger`, its tip
  naming the lost count ("Throw the unsaved changes away, with 1 solution
  found and a game of 34 moves"). The engine not running: today's
  question, no list.
- The words are built in a DOM-free module,
  `web/src/renderer/shell/changes-text.ts`, for unit tests.

**The mark after the name** (`topbar.ts`): a `<button class="dirty">`
in the tab order, `aria-label` "Unsaved changes: show the list". On
pointer enter or focus it flushes the sends and asks `document.changes
{limit: 4}` (the tooltip's 600 ms delay, `tooltip.ts` `DELAY`, hides the
calls) and sets its title: "Unsaved changes:", up to four lines, lost
first ("Problem “Board 1”: game played by hand, 34 moves, not saved"), then
"… and N more (click for the list)"; `.hovertip` already keeps line breaks
(`white-space: pre-line`, at most 320 px wide). The title is set again on
`document.changed`, `solve.solutionsAdded` and a send answered while the
pointer is on it. Click, Enter or Space opens the list in a dialog,
"Unsaved changes", with Close and Save. "Show tooltips" off: no tooltip,
the button still opens the list.

**The Play tab's games** are listed by the engine (`game`, `gameRemoved`),
like every other change: the renderer words nothing of its own. Its part
is to send (stage 2) and to flush before it asks.

**Wording rules.** Plain and specific; the subject first, as the lists
name it; counts with thousands separators and singulars ("1 solution",
"1 move"); what Don't Save does is said in the group's title, not in each
line, but for a search, whose fate depends on the file, and a game's "not
saved"; no internal words ("level files", "state.bin", "revision", "send");
folder names only in a search's line, the full path in its title; American
English; no localization.

### Cost and risks

| Risk | Answer |
|---|---|
| A part of the file left out of the digest: a false "no changes" | The equivalence test (stage 3): over every command of the change audit's table, the digest equal exactly when `hold()` is equal (the hotspot aside, with its reason). A new command must enter that table (the sweep), so it gets the test. Anything the file writes outside the named parts falls into `other`. And the question is still asked on `store.unsaved`, never on a non-empty list. |
| The base not taken anew (a stale list after Save As, an open, a new document) | Every entry point in the table above has a test; Save As is `save` with a path; a failed save keeps the old base. No Revert exists; one added later is an open, which takes a base. |
| Wrong reassurance about a paused search | Stage 4 at xhigh, audit A tries every case of its table; the "carried on" line is given only when the saved file's problem is paused with the same definition (or uid); in doubt, lost. |
| A game lost at a crash | Sent within a second of the last change and flushed before every write; the copy follows 300 ms to 2 s after; after an engine death the page sends again what the copy missed. While a solve runs, only at the journal's save points (open point 10). |
| A send in the wrong document | Each send names the revision it was made at; the engine refuses one not of the open document; the page drops the games waiting when another document opens. |
| A send touching a problem a run holds | The live games are a map of the document's, never the problem's; the writers that fill `<play>` are refused while solving already. TSan runs stage 1's `[parallel]` case. |
| Sends flooding the engine (a playback, a seek bar dragged, 10,000 moves) | Coalesced: at most one send a second while changes go on, one in flight; a whole game of 10,000 moves is about 360 KB. |
| Games making the document's undo or dirty logic wrong | No step, no revision, `dirty()` untouched: the change audit's sweep keeps `setPlayState` in `leftOut` with its reason, and stage 1's tests check that a send moves neither `canUndo`, the revision nor `dirty()`. |
| Cost on a huge document | Nothing is done between questions. A question: O(shapes' cells + problem definitions + solutions' ids + the live games' texts hashed). Budgets measured in stage 3: the base of the largest fixture under 5% of its load time; `document.changes` on a 2^24-cell shape and a 100,000-solution problem under 20 ms. The answer is cached by revision, the problems' `solutionsVersion()` and a count of sends that changed a game. |
| Cost during a long solve | A question walks the solving problem's ids under its lock (1M ids: a few ms of the worker waiting); asked only on hover and at the question. |
| Memory | The base: about 100 bytes a part; no solutions, no cells, no game text. A step: a few ids more. The live games: their texts (at most 16 MiB each, a few hundred KB in practice). |
| A slow engine at close | The question shows first; the list follows or says it could not be listed. |
| The rescue base and copy out of step | One write answers both; the record's sha256 ties them; an unreadable base is `rescuedUnknown`. |
| Several windows | Each window has its engine and its base; a read-only window's list is relative to the file as it opened it (the owning window may save it meanwhile): "since this window opened or saved it". |
| Collision with the Resume work on this branch | None in code: `resume-text.ts`, `run-questions.ts` and the Resume dialog are not touched; `dialog.ts`'s new `wide` argument of `askChoice` is not needed (`openDialog` has `wide`). The search line's words agree with `dropSavedText`'s (the orphaned case), and the guide says the two together. |

## Rules for every stage

1. Work only in the worktree stage 0b makes,
   `/Users/colin/git/shapelogic/feature_changes-since-save` (branch
   `feature/changes-since-save`, open point 1), never in the main checkout
   (`/Users/colin/git/shapelogic/shapelogic`: the user's app runs from it,
   and saving under `web/src/renderer` reloads its open window), and never
   in `/Users/colin/git/shapelogic/feature_slide-relaxed-switch` (branch
   `feature/resume-dialog`) while it holds the Resume work
   uncommitted. Never read or write outside `/Users/colin/git/shapelogic/`
   and the agent's scratchpad.
2. No test writes in the user's cache folder: every engine or CLI run sets
   `SHAPELOGIC_SLIDE_DIR` and `SHAPELOGIC_PANEX_DIR` to scratch folders
   (`ScratchDir` in unit tests); no saved search of the user's is read.
3. American English; "the user" in repo files; api/README.md "Adding a
   method" for API changes; the engine's changes ready as their own commit
   before the front end's; ARCHITECTURE.md edited in place (a map line per
   new file).
4. Tests: `just test` (quick), the new `[changes]` and `[play]` cases and
   `"[app][audit]"`, `ctest --preset dev -R "^(contract|api-docs)"`, ASan
   on the new cases, `just check` on the changed C++ files, `just
   check-names`, `just app-check`, `just app-test`, the e2e specs a stage
   touches (`npx playwright test tests/e2e/<file>` after `npm run build`).
   Never `just gate`, `just test-all` or the whole e2e suite unasked. Tell
   the user each run's expected time first (docs/TEST-SUITES.md).
5. New C++ test cases carry `[changes]` (stages 3 to 6) or `[play]`
   (stage 1) beside their module's tag; each is shown to fail without the
   change it covers where practical, and the report says which.
6. Each stage ends ready to commit with the message given: no commit until
   the user asks (CLAUDE.md).
7. A stage that turns out much bigger than written, or needs a change the
   plan does not name, stops and says so.

## Who runs each stage

| Step | Model | Reasoning | Why |
|---|---|---|---|
| 0b The worktree | Opus 5.5 | low | Git and the builds. |
| 1 The game held by the engine | Opus 5.5 | high | A map beside the problems and a flag, plumbed by api/README.md; the care is that it never touches a problem a run holds, never moves the revision, the undo stack or `dirty()`, and what "unsaved" means against the file's game (open, save, a rescue copy). |
| 2 The Play tab sends; the rescue copy keeps the game | Opus 5.5 | high | The send's timing and order, the flush before every reader, the engine's death and the page's reload, the e2e spec: a mistake here loses the user's game without a word. |
| 3 The base and the list | Fable 5.2 | high | The digest decides what "no changes" means: its parts must match the file writer exactly, and the equivalence test is the proof. |
| 4 Solves and saved searches | Fable 5.2 | xhigh | The one line that can tell the user a 35-hour search is safe when it is not: sliding and stacking folders, definitions, uids, runs, every case of the table. |
| 5 The base of a rescue copy | Opus 5.5 | high | Serialization along clear lines; the care is the re-keying by position and the refusals. |
| 6 Engine and API | Opus 5.5 | high | Plumbing by api/README.md, contract tests, names tables, recordings. |
| **Audit A** (1 to 6) | Fable 5.2, a fresh agent | high | Told nothing of the writers' reports: tries to make the list say nothing while the file would differ, to make a search line lie, and to lose a game at a crash. |
| 7 The rescue record | Opus 5.5 | medium | A field through main, the bridge and the store. |
| 8 The question | Opus 5.5 | high | The dialog the user sees at every close; words, layout, the loading and failure states, an e2e spec. |
| 9 The mark's tooltip and list | Opus 5.5 | medium | Small UI work on stage 8's words. |
| 10 Decision record, docs, guide | Opus 5.5 | medium | Writing in the repo's style from what the stages recorded. |
| **Audit B** (7 to 10) | Opus 5.5, a fresh agent, `/code-review high` | high | A code review and the flows run in the app's e2e specs. |

Fixes after an audit go to a new agent of the model and reasoning of the
stage that wrote the code at issue, never to the auditor or the writer.

## Status

- [x] Stage 0: this plan (revised 2026-12-04 for the user's decision on the Play tab's games)
- [x] Stage 0b: the worktree (`feature/changes-since-save`), from main — Opus 5.5, low (2026-12-07: made from d7972df, main with the sliding Switch and the Play tab's push of a row, which main is about to receive; the Resume prerequisite skipped, since no file of it is needed; `just build`, `just build release` and `just app-install` there)
- [x] Stage 1: the Play tab's game held by the engine, written in the rescue copy (core, engine, API) — Opus 5.5, high (2026-12-07: `document_play.cpp`, `document.setPlayState`, `Snapshot.playUnsaved`, `<play moves at>`; `PlayGame` is the model's (`model/problem.h`, which `io` writes from) and its bound `Problem::kMaxPlayMoves`, the core checking it too; an empty text is refused; until stage 2 `Store.save` pushes the page's games with `document.setPlayState` just before `document.save`, so a save keeps them as before; the push of a row changes nothing here: it is k plain moves of the game)
- [x] Stage 2: the Play tab sends its game; the rescue copy keeps it (web) — Opus 5.5, high (2026-12-07: "push" renamed "send" throughout, the API's summaries and stage 1's comments too, since a push is now the Play tab's row gesture; `play/game-sender.ts` (`GameSender`), `Store.sendGame`, `playUnsaved`, `playSent`, `rescuedAt` (the mark `openRescue` leaves), the `{kind: 'play'}` change beside `unsaved`; the text is the moves file alone, `at` beside it (a v2.3 text read by `playGameOf`), so the move shown alone is no unsaved change; the Restore question is asked when the engine's games are all the file's, else they come back without it (no separate "just opened" mark needed); a `disconnected` send is dropped by the sender, the page's own games being what is sent again after Reopen; the page's first snapshot now reads the games too (it did not, so a reload never had them); no unit test of `shell/rescue.ts`, which is DOM-bound (the specs cover a game alone writing the copy and a save removing it); five specs in `play.e2e.ts`, the save one rewritten (Start Over unsaved, the move shown alone saved), each run five times; the spec of the engine killed shown to fail without the games sent again after Reopen; TSan on stage 1's `[parallel]` play case clean, five runs)
- [x] Stage 3: the base and the list (core) — Fable 5.2, high (2026-12-07: `app/unsaved_changes.{h,cpp}`, `Document::unsavedChanges`; verified first: `writeVoxel` writes the hotspot, so the digest leaves it out, and a solution id is never given twice. Beyond the stage as written: the writer gives several texts, not one (`io::problemText` by `ProblemPart`, `shapeAttributesText`, `trayText`, `rodSetText`, `notesText`, `restText`), a problem's written under the document's ids (`io::PlaceNames`), so a shape, color or rod set moved changes no problem's digest; "how many have a disassembly" was not enough, since an analysis sets one in place under the same id: `Problem::setSolutionDisassembly` stamps the solution from the id counter (`Solution::getDisassemblyStamp`) and the results' digest is the list of ids, stamps and kinds (a take-apart run again over the same solutions reads "solutions taken apart again": listed though the trees may be the same, never the other way); the cells are hashed a word at a time, FNV-1a being too slow for 2^24 cells; the base holds no games (the comparison takes `playFile_` as it is); `markUnsaved` already answers the one `rescuedUnknown` entry (stage 5 adds the base a copy carries); `sameAsSaved` is said only of a base a file holds or a new puzzle's, never of an import or a conversion; a step's count goes to the ids its `ChangeSet` named, so the line of a sliding stamp or layout (those commands tell `kChangeAll` and name no part) has none; solutions are told by ids, so the same answer solved again lists its solutions as found and the file's as removed. The equivalence in `test_change_audit.cpp` holds over every command, both ways, with a shape's hotspot and a game's `at` as its two asides; `test_puzzle_file.cpp` proves the texts are the whole elements. Budgets, debug build: the base of the largest fixture 0.7 ms, 0.12% of its 600 ms load; the list of a 2^24-cell shape 8 ms, of 100,000 solutions 3 ms. For stage 4: the base has no uid, paused state or folders yet; `ChangeKind::Search`, `folders`, `bytes` are declared and unused; the solve lines are the plain ones; the kept answer does not follow a running solve's progress)
- [x] Stage 4: solves and saved searches in the list (core) — Fable 5.2, xhigh (2026-12-07: `SearchBase` per problem in the base, `RunNow`, `searchOnDisk`, `ChangeQuery::slideFolder` and `panexFolder`. "Carried on" goes by the name the problem gives its searches, not by the definition hash or the uid alone: a sliding problem's key (`sliding::savedSearchesKey`: uid, board with starts and goals, pieces), a stacking problem's folder (rules, stacks, uid); the file's problem must give the name this search is saved under. A stacking search is found by its folder whatever state the file has the problem in, so a file with the same uid and stacks carries it on though it has the problem unsolved; a sliding one also needs the file paused, at the same starts, with the same stored Solver settings and grid, else "it may not be carried on" and lost: doubt is never told as safe. Each "carries it on" in the tests opens the file again and finds the search (the sliding one by Continue's own log line). Words changed from the table, for the 160-byte cap and for truth: the orphan line is "…; <why>, so after Don’t Save nothing carries it on" (why: "the saved file has no paused solve", "the saved file has the problem as it was", "no saved file has this problem", "the puzzle is in no saved file"), the cache manager's hint left to the front end, which has `folders` and `bytes`; nothing saved reads "not saved on disk, so Continue begins it again" (true with or without the save); numbers too long for the line drop the ends, then the folders, never what becomes of the search. Sizes in the cache manager's decimal units. The per-end depths are the saved state's alone (the progress has the total): a paused search has them, a running solve when its last save stands at its depth. Beyond the stage as written, in the solver and base: `sliding::savedSummary` (the folders, those in an offload folder, their bytes, the deepest search's depths) and `folderFileBytes`, which counts a level two searches hold under two names once (a search made from another by a switch links its levels). An answer that tells a search, or was worked out beside a run, is not kept. A paused solve file opened lists nothing until its solve goes on, then lost: no file holds the puzzle. Shown to fail without their change: the linked levels counted once, the name check, the file's pause, both doubts, the origins without a file, the answer not kept, a running solve's ends only at its depth, the shorter lines, the saved search kept unread. ASan on the new cases clean, TSan on the threaded ones too, five runs. For stage 5: `SearchBase` is of the problem's content alone, the same in every process; `Rescued` counts as held by a file)
- [x] Stage 5: the base of a rescue copy (core) — Opus 5.5, high (2026-12-07: `Document::changeBaseText` and `adoptChangeBase` over `changeBaseText` and `changeBaseFromText` in `unsaved_changes.{h,cpp}`: versioned text (`kChangeBaseVersion`), numbers and length-prefixed texts, at most 1 MiB, each part of the base in its order with its place in the copy or none, a part the copy lacks given an id the document never gave. Beyond the stage as written: the parts a problem's text names were hashed under the document's ids, which no copy keeps, so they are now hashed under their places in the base (a part the base lacks under its id, apart from every place), the same in every process: the problems' digests travel as they are, and the equivalence holds as before; `ProblemReader` became a visitor and `problemNow` takes the base's results. A problem's new solutions come back as `ResultsBase::added` (the copy's ids at the runs written), or past 1,000 runs as `unplaced` (a count, its take-aparts counted off too, no moves told: "1,001 solutions found"); the digest of the others is the copy's where the writer found them as the base had them, else made to differ, so "reordered" and "taken apart again" read as before. The check of the copy is the count of each list, each shape's cells and each problem's count of solutions; a base of another version, cut short, with more after its end, of another document or of the same puzzle with a part, a cell or a solution more is refused, `RescuedUnknown`. A file's base comes back as `Rescued`; a new puzzle's, an import's, a conversion's and a paused solve file's stay what they were, so no saved file is said to carry a search on. `adoptChangeBase` does `markUnsaved` first and answers whether the base was taken. The round trip is in the change audit after every command of its table, its undo and its undo past a save, and after each run: the same list, ids by place, the edit counts with it. Shown to fail without their change: the names by place (18 checks), the new solutions by place, the check of the copy. ASan on `[changes]` and `"[app][audit]"` clean. ARCHITECTURE.md's 500-line cap leaves the rule one line. For stage 6: call `changeBaseText()` right after `saveBytes()` (both refused or empty while solving; empty also when the changes are not known), and `adoptChangeBase(base)` in place of `markUnsaved()` when `document.open` has a `base`; the text is ASCII but for the names, as long as they are)
- [x] Stage 6: engine and API — Opus 5.5, high (2026-12-07: `document.changes {limit?}` (0 to 1000, default 100; 0 the counts alone), answering `UnsavedChanges` with the engine's revision, the settings' `slideFolder` and `panexFolder` as the query's; an entry's ids only of parts the document has, `edits` only when positive, `moves` only when known, `bytes` only with `folders`; no errors, allowed while solving. `document.saveRescue` answers `base` (empty when not known), taken right after `saveBytes`; `document.open` and `openBytes` take `base` only with `dirty` (else invalid_params) and call `adoptChangeBase` in place of `markUnsaved`, a base that does not fit being no error (`rescuedUnknown`). The schema already had `ChangeKind` (document.changed's `what`), so the entry's enum is `ChangeEntryKind`, beside `ChangeSeverity` and `ChangeOrigin`; their tables `changeEntryKindNames`, `changeSeverityNames`, `changeOriginNames` in `convert.{h,cpp}` with `unsavedChangesJson`, each value named (`test_api_tables.cpp`), and the `limit` maximum tied to `kMaxChangeLimit`. `npm run record` gave only other timings and counts of the paused runs (no recorded session calls these methods), so the recordings were kept as they were. The site's demo rebuilt (its engine was stale since stage 3). The contract case (`document_changes`): an edit and its undo, the limit, a game sent (its line, no revision), a solve's solutions while it runs (no revision), the base given back to `open` and `openBytes` (the same list, ids by place, `rescued`), a base without `dirty`, one that does not fit and none; shown to fail with `markUnsaved` in place of `adoptChangeBase`. In process, `[engine][changes][parallel]`: the list asked between the polls of a run, then after its end. ASan on both clean. For audit A and stages 7 to 9: the base is opaque text, at most 1 MiB (the core's bound; the schema has no maxLength), and names in it that are not valid UTF-8 are replaced on the way out, so such a base is refused when given back (not known, never wrong); the answer of `document.changes` is kept by the core only while nothing runs and no search is told)
- [x] Audit A: stages 1 to 6 — Fable 5.2, a fresh agent, high (no-go, fixed by new agents)
  - 2026-12-07: no-go (F1); fixed by new agents. First fixer (core, Fable 5.2; F1, F3, F4; the web findings F2, F5, F6 are the second fixer's): **F1** a paused search that the document no longer finds is told, lost, by looking under the names the problem's searches had ("Searches left behind" in the Design: the saved file's name, `SearchBase::name`, and those the document's own solves started under, `Document::searchNames_`; `sliding::savedSummaryNamed`, `panex::savedFolderNamed`, `searchOnDiskNamed`, `SearchesMade`, `leftRows` in `unsaved_changes.cpp`): the file's paused search after a shape moved in the list, a board added or a shape made and moved up reads "…; only the saved file’s paused solve finds it: after Save nothing carries it on", and a search paused in this document before such a change "…; the puzzle has changed since, so Continue begins it again unless Undo brings it back" in place of "not saved on disk"; the sliding key is unchanged (earlier versions' searches go by it); the same holds for a stacking search after Move disc, which the audit had not tried. **F3** the search of a solve since undone is an entry ("saved search …; no paused solve finds it, so nothing carries it on unless Redo brings its solve back"), so `sameAsSaved` is no longer said beside it; a file's paused solve aborted, reset by an edit or deleted with its problem has the line of the first kind beside "results of the solve removed". **F4** the same solutions under other ids are the file's where their text is (`ResultsBase::content`, up to 64 solutions and 4,096 moves; in the base's text, version kept at 1 as nothing has shipped), and a shape, color or rod set removed and made again the same stands under the base's id (`sameAgain`); two equal shapes swapped still read "reordered" (left, documented). Each audit sequence is a `[changes]` case (eight new, two rewritten: 10 cases, 36 assertions fail with the changes taken out), and the two lookups by name have their checks in `test_sliding_saved.cpp` and `test_stacking_session.cpp`. The audit's fuzz again after the fix (6,000 seeds of 60 steps over the five fixtures, 344,543 steps): no list empty with a differing file, no `sameAsSaved` with one, no rescue copy listing otherwise, no exception; 20 steps list something while the file is the same, all of them equal shapes swapped. The API's words follow (`ChangeEntryKind`, `ChangeSeverity`, `sameAsSaved`, `folders` in `api/types.json`; `docs/API.md` and `api.generated.ts` generated again; no method or field changed). Left for the coordinator: the audit's P1 and P2 (outside the plan), and a note for stage 8 in the Design (a `search` line lost by Save must not stand under "Lost if you don’t save"). Second fixer (web and core, Opus 5.5, 2026-12-07; F2, F5, F6): **F2** the sender compared a change with `known`, set only once a send was answered, so going back to the engine's game while another was in flight dropped it and the engine kept the other; it now compares with the round's games not answered yet (`GameSender.sending`, the round's own map, so a reset gives the next round another), so that game is sent after the one in flight (and one of the round not sent yet is skipped for it); a unit test of both, shown to fail on the old sender, and the auditor's `sender-race.mts` now ends with the page's game. **F5** fixed, not only documented: the page's games after an engine death are matched by the last rescue copy this page wrote of the document (`Store.rescueWritten`: generation, the snapshot's revision, its problems by position, set by `Rescue.write` on success) in place of the last revision the page saw, which the solve carried on after the journal's copy moves past; they are sent when that copy had the same problems in the same order as the page last saw, the reopened copy's record names that revision and the reopened document has as many problems; never onto another document (another generation, another engine's copy, or a copy the engine wrote at a revision past the snapshot match nothing). What stays out is under open point 10 (a copy written before a reload of the page, a death between the copy's write and its answer). New spec in `play.e2e.ts` (the journal's copy of one move, the solve carried on, a second move, the engine killed: Reopen gives both; autosave 10 s so no copy comes between), shown to fail without the change, three runs green; decision 0039's second amendment, the ARCHITECTURE map line and "When the page sends" say the new rule. **F6** `Document::setPlayState` keeps a text's CR LF and lone CR as LF, as the XML reader gives them back, so a game saved (or in a rescue copy reopened with its base) is the same game; chosen over a refusal because the sender would tell an `invalid_argument` as "too long"; the API's words say so (`PlayGame`, `document.setPlayState`; `docs/API.md` and `api.generated.ts` generated again); a `[play]` case, 7 checks failing without it. The site's demo rebuilt.
- [x] Stage 7: the rescue record carries the base (web) — Opus 5.5, medium (2026-12-07: `RescueStore.write`'s `save` answers `RescueSaved {revision, base}` (ipc/rescue.ts passes document.saveRescue's answer on); the record is built field by field, so a `base` the window sends is never kept, only the engine's, and none when empty or past `MAX_RESCUE_BASE` (1 MiB in UTF-8 bytes, the core's bound); `read` gives it back only from a record matching the copy's sha256, a record of v2.3 (no `base`) still valid; `RescueInfo.base?`, `isRescueInfo` refusing a `base` that is not text; `Store.openRescue(…, base?)` sends `base` to document.open only when non-empty. The crash recovery journal writes through the same `Rescue.write` (`saveNow`), so its copy carries the base too (the engine takes it right after the copy's bytes, which a save point allows); empty only where the engine does not know the changes (a copy reopened without its base). `Store.rescueWritten` is set as before; the IPC answer does not return the engine's revision (it would not cover a death before the answer arrives). Tests: two main-process cases in `app.test.ts` (the base kept and given back, empty and over 1 MiB dropped, the window's own never kept, a record without one, one with a non-text base, a copy not matching its record), `store.test.ts` (the base sent, an empty one not), `security.test.ts` (the engine's base reaches the record); `files.e2e.ts`'s engine-killed spec now sends a game, compares `document.changes` before the death (`opened`) and after Reopen (`rescued`, the same words, the game's 3 moves), shown to fail without the base passed on Reopen (`rescuedUnknown`), three runs green)
- [x] Stage 8: the Unsaved changes question lists the changes (web) — Opus 5.5, high (2026-12-07: `askSave` opens at once through `openDialog` (wide), the question's text as before, then the list of `document.changes {limit: 100}` in a scrolled box (40% of the window's height at most, keyboard-focusable, `role=region` "What changed"); blank for 150 ms, then "Listing the changes…", and "The changes could not be listed." on an error or after 2 s, final (the buttons do not move later); the engine not running: the text alone. Three groups, so every line is true of its title: "Lost if you don’t save (N)" (lost entries but searches; red title and edge), "Searches (N)" (every `search` entry, whose line says which choice loses it; amber edge; with folders, their paths in the line's tooltip and a line naming View ▸ Manage Cache and Autosave Files), "Changes (N)" (removed, edit, minor); "… and N more" ("(M of them results, games or searches)" with `moreLost`). An origin's note above the list for all but `opened` (a new puzzle, an import, a conversion, a paused solve file, a rescue copy with and without its comparison: `rescuedUnknown` says the parts are not known and all is lost by Don't Save, and its engine entry is not listed again); `sameAsSaved`: "The changes were undone: the puzzle is as it was saved." ("…as it was made." for a new puzzle). Don't Save's tooltip names a game ("a game of 34 moves") and the solutions found (the engine's words) where there are one or two, else "with what is listed under “Lost if you don’t save”"; never counting a search. While shown, `document.changed`, a game answered and `solve.solutionsAdded` ask again (coalesced `document.changes`, an older answer never drawn over a newer). Beyond the stage as written: the DOM part is its own module, `shell/changes-list.ts` (`showChanges`), so stage 9's dialog can use it; `files.ts` finds the dialog by `topDialog` and writes the group classes whole, for `page-ids.test.ts`. Tests: `changes-text.test.ts` (10); `files.e2e.ts`: a new spec (an edit undone asks nothing, a run undone says so and Cancel keeps the puzzle, a renamed shape and solutions found listed lost first with the tip, a change while asked listed, axe-core clean on the dialog in the light theme and on the list in the dark, where the shared `.btn.danger` and `.pri` are below 4.5:1 in every dialog, Save saves and opens), the close spec checks its line, the stalled-engine spec checks the loading and failure lines; `play.e2e.ts`: a game of 34 moves imported and played to its end listed with its count, Save, two moves back: no question; five runs green. `dialogs.e2e.ts`'s screenshots unchanged. For stage 9: call `showChanges(el, store, onAnswer)` with the sends flushed first; it asks `limit: 100` (`LIST_LIMIT`), and the tooltip's four lines need their own limit)
- [x] Stage 9: the mark's tooltip and list (web) — Opus 5.5, medium (2026-12-07: the mark is a `<button class="dirty">` (`aria-label` "Unsaved changes: show the list", in the tab order) made once in `topbar.ts` and put in or taken out of `#fname`, whose name is drawn anew only when it changes, so the mark keeps the focus and the pointer through the document's changes; `#fname`'s text and `#stage[data-dirty]` as before. On pointer enter and focus it flushes the Play tab's sends and asks `document.changes {limit: 4}` (`MARK_LIMIT`, its own coalescing key `'document.changes.mark'`), and again while held on `document.changed`, a game answered and `solve.solutionsAdded`; an older answer never replaces a newer one. The words are `changes-text.ts` `markTitle`: "Unsaved changes:", up to four lines in the engine's order (lost first), "… and N more (click for the list)"; the changes undone and a rescue copy not known in detail said in place of lines; "Unsaved changes (click for the list)" before an answer. Beyond the stage as written: `tooltip.ts` `setTitle`, so a title told while the pointer holds the control changes the held text and a tip on screen (a key still hides the tip, as for every control). Click, Enter, Space: `Files.listChanges` (dialog `unsavedList`, "Unsaved changes", Close focused so Enter only closes it, Save `pri`), the sends flushed, then stage 8's `showChanges`; no key added. Tests: `changes-text.test.ts` (two cases); `tooltips.e2e.ts` (hover after an edit, a second edit told while the pointer stays, the list by click, Shift+Tab from Settings and Enter, Space, "Show tooltips" off, Save from the list); `play.e2e.ts` (three moves named with their count on hover, a move back by ← told while the pointer stays, a fourth move on the next hover): a move cannot be dragged with the pointer on the mark, so the count growing is checked at the next hover and the line told again while held by the key; three runs green each)
- [x] Stage 10: decision record, docs, guide — Opus 5.5, medium (2026-12-07, after main was merged into the branch (c989b4e: the other tilts of decision 0056, the Data Storage Options page, the app opening on Shapes; the merge made the comparison cover a problem's other tilts, `<otherTilts>` its own part `kProblemOtherTilts`, `ResultsBase::otherTilts`, `kChangeBaseVersion` 2, "tried at N other tilts: M assemblies" lost and "results at the other tilts removed", with the change audit's decisions for `tiltsStart` and `tiltsStop`): the decision is 0057, as 0054 to 0056 were taken meanwhile (offload, Switch, other tilts; the merge plan's reference to its own number moved to 0058). `docs/decisions/0057-changes-since-the-save.md`: the comparison and the designs left, the digests as the file's own text, the list and its caps, the saved searches' lines (searches left behind included), the game's line, the rescue copy's base and the record, the API and the app (the question, the mark), the costs, and what was not done (equal shapes swapped, a rescue reopen's own search names, open point 10's cases, open points 2 and 5). ARCHITECTURE.md: the map lines were the stages'; 0057 named in the `app` and `web` rules' decisions and in the list's rule (the merge left the prose at its 500-line cap, so no line was added). `webui-spec.md` section 1: the unsaved mark (the button, its tooltip, `#unsavedList`) and the Unsaved changes question. The guide: `getting-started.md` "Unsaved changes" (the ●'s hover, a click or Tab and Enter for the whole list, the question's three groups, changes undone, the rescue copy keeping the list), put there rather than on the Data Storage Options page, which is about the cache and offload folders; `solver-tab.md` (Run: a paused search's line in the question, a change after the pause, the cache window, a running solve); `play-tab.md` (the game's line, a saved game set aside, the moves played during a solve brought back after an engine death). No guide screenshot shows the question, so `just docs-screenshots` was not run; the site's demo was rebuilt with the merge. Outside this plan, recorded and not fixed: the dark theme's `.btn.danger` and `.btn.pri` below 4.5:1 contrast in every dialog (stage 8's axe-core run); audit A's P1 (`setPieceCount` below what saved solutions place throws an InternalError, `core/shapelogic/model/assembly.cpp:700`), P2 (`analyseStart` after the result shape was deleted throws an InternalError, `problem.h:155`) and P3 (`StackingEdits::moveDisc` and Set start/goal rods keep the solve's results while `setStacks`, `placeDisc` and `clearStacks` call `problemChanged`: whether that is meant is not known))
- [x] Audit B: stages 7 to 10 — Opus 5.5, a fresh agent, `/code-review high` (go with fixes; fixed by a new agent)
  - 2026-12-07: go with fixes; fixed by a new agent (Opus 5.5). **1** the mark sat inside `#fname`, which ellipsizes, so a long name clipped it out of sight while it still took the focus: the name is now an element of its own (`#fname > .fn`, ellipsized), the mark a sibling after it that never shrinks (`#fname` a flex box, its max-width still `fitName`'s; `#fname`'s text "name●" and `#stage[data-dirty]` as before). **2** `confirmDiscard`, `close` and `listChanges` waited on the Play tab's flush, which a stalled engine never ends: `Store.flushPlay(ms)` waits at most the list's 2 s (`LIST_WAIT_MS`), and a flush not answered in time counts as unsaved (games are on their way), so the question is asked and its list says it could not be had; the mark's tooltip flushes with the same bound. **3** the mark taken away under the pointer or the focus heard no leave or blur and went on asking `document.changes` while held: its hover and focus flags are cleared when it goes. **4** Don't Save's tip is set through `setTitle`, so a tip on screen follows the list's answer. **5** the mark's tooltip is said anew (`forget`: the answers in flight dropped, the title back to "Unsaved changes (click for the list)") when another document comes (a new generation) or the engine stops running, and asked again if held; the mark's click with the engine not running says "The engine is not running" (`Files.ready`). **6** a rescue record with a `base` that is not text kept its other fields only through `rescueInfoOf` (app-bridge.ts), which drops the `base` alone (the copy keeps its file and name; `cache-files.ts` reads records the same way); `RescueSaved.base` is optional and an answer without one writes none, in place of throwing. **7** the docs said the tooltip shows on focus; the page draws tooltips on hover alone, for every control, so the docs now say that on focus the text is the title (a screen reader's description): `webui-spec.md` section 1 and decision 0057. **8** a file with `<otherTilts>` and no usable tray had them cleared before the base was taken, so a later Save dropped them unlisted: they are now cleared after `takeBase`, so the base is the file's and the list says "results at the other tilts removed (Save removes them from the file)" once the puzzle is unsaved (the open itself is still clean); the change audit, `[changes]` and `[tilted]` pass. **9** after Save from the list's dialog the mark went with the changes and the focus fell to the page: it goes to the file name (`#fname`, `tabindex="-1"`). Tests, each shown to fail before its fix: `tooltips.e2e.ts` "a long name is cut short, never the unsaved mark after it" (1) and the focus on the name after Save (9); `play.e2e.ts` "a stalled engine never holds the question up" (2: one move answered, the engine stopped, Reset, File ▸ New: the question within 5 s with the failure line, then the mark's list); `app.test.ts` (6: a `base` of 42 or null dropped alone, an answer without a base; `rescueInfoOf`); `test_unsaved_changes.cpp` "the results at the other tilts" (8: a file without its tray). `store.test.ts` covers `flushPlay`'s bound. Not covered by a test: 3, 4 and 5 (DOM-bound timing; checked by reading). The plan moved to `docs/PLAN_FINISHED/`.

## Order, and what can be built apart

```
0b ──> 1 ──> 2 ─────────────────────────────┐
 └──> 3 ──> 4 ──> 5 ──> 6 ──────────> Audit A ──> 7 ──────────────┐
                                              └─> 8 ──> 9 ──> 10 ──> Audit B
```

- 1 comes first: 2 needs its call, and 3 compares its live games with the
  file's (`play_`, `playFile_`); 1 and 3 share `document.h` and
  `document.cpp`.
- 2 (web) and 3 to 6 (core, engine) touch no file in common: two agents at
  once after 1.
- **Stages 1 and 2 stand alone.** They close today's loss (a game is in no
  rescue copy) and need nothing of the list. They can be committed before
  stage 3 begins, once a fresh agent has run Audit A's check 6 on them; the
  rest of Audit A waits for stage 6.
- 3, 4 and 5 are one after the other: they share
  `core/shapelogic/app/unsaved_changes.cpp`.
- 6 needs the core's types; the API shape can be drafted beside 5.
- Audit A needs 2 and 6.
- After audit A, 7 (main process, bridge, `rescue.ts`) and 8 (`files.ts`,
  `changes-text.ts`) touch no file in common: two agents at once. 9 builds
  on 8's `changes-text.ts`. 10 can draft after audit A and finish after 9.
- The front end can be begun against the fake engine's recordings once
  stages 1 and 6 have recorded them.

| Stage | Files (about) | Lines (about) | Risky part |
|---|---|---|---|
| 1 | 14 | 900 (450 tests) | no step, no revision, nothing touched beside a run; "unsaved" against the file's game |
| 2 | 13 | 900 (450 tests) | the flush before every reader; the engine's death; the spec's timing |
| 3 | 9 | 1,900 (950 tests) | the digest's parts against the writer; the equivalence test |
| 4 | 4 | 700 (350 tests) | "carried on" against "orphaned"; per-end depths |
| 5 | 4 | 500 (220 tests) | re-keying; refusing a base that does not fit |
| 6 | 9 | 600 | none beyond the usual |
| 7 | 6 | 150 | a record of an earlier version |
| 8 | 6 | 650 | the question never held up or skipped |
| 9 | 4 | 250 | keyboard and screen reader behavior |
| 10 | 6 | 300 | none |

## Stage 0b: the worktree

**Work.**
- First, the Resume work (branch `feature/resume-dialog`, in
  `feature_slide-relaxed-switch`) committed and on main (open point 1).
- From main, make the branch and its worktree:
  `git -C /Users/colin/git/shapelogic/shapelogic worktree add /Users/colin/git/shapelogic/feature_changes-since-save -b feature/changes-since-save main`.
- Build there: `just build` (dev), `just build release`, `just app-install`.
- From here on every stage works only in
  `/Users/colin/git/shapelogic/feature_changes-since-save`, never in the main checkout
  and never in `/Users/colin/git/shapelogic/feature_slide-relaxed-switch`.
  This plan stays in the worktree's `docs/PLAN_REVIEW/`, where the stages
  keep its Status, until it is finished and moves to `docs/PLAN_FINISHED/`.

**Tests.** None beyond the builds.

## Stage 1: the Play tab's game held by the engine

**Work.** In `core/shapelogic/app/document.h` and a new
`document_play.cpp` (the games' code moved out of
`document_commands.cpp`): `PlayGame {text, moves, at}` (counts -1 when not
known); `PlayState` gains `moves`, `at` and `saved`;
`Document::setPlayState(Id problem, std::optional<PlayGame>)` answering
`Result<bool>` (whether a game changed), checked as `setPlayStates` checks
today (control characters, `kMaxPlayStateBytes`) and `at <= moves`, allowed
while solving; `playUnsaved() const`; `playStates()` answers the live
games with `saved`; `setPlayStates` removed. Members `play_` (the live
games by problem id) and `playFile_` (the file's: text hash and count by
problem id; `std::nullopt` when not known), as "A step, a revision, or a
channel of its own" says: taken from what the reader gave each problem at
`open`, `openBytes` and the imports; set from `play_` by `save` after the
write succeeded; unknown after `markUnsaved`; `convertGrid` carries the
live games into the new document (its file's games none). The writers
write `play_` for the problems the document has: `io::writePuzzle` and
`savePuzzle` take each problem's game (so `saveBytes` stays const and no
`Problem` is written beside a run), and `io/puzzle_file_problem.cpp`
writes `<play moves="34" at="20">` (the attributes when known) and reads
them back (a v2.3 `<play>` without them still read). Not an edit: no step,
no revision, `dirty()` unchanged. Engine: `document.setPlayState` in
`api/document.json` and `engine/methods_document.cpp` (the revision checked
as `documentSaveRescue` checks it), `PlayGame`, `PlayState`'s new fields
and `Snapshot.playUnsaved` in `api/types.json`, the snapshot's field in
`engine/convert.cpp`, `document.save`'s and `saveBytes`'s `play` removed
with `PlayList` and `kMaxPlayList`, the bounds in `engine/convert.h`;
`python3 api/gen_api_md.py`, `just app-gen`, `npm run record` (in `web/`).
The front end compiles against the new types with today's behavior where
it must (`Store.save` no longer sends `play`; stage 2 does the rest).
`test_change_audit.cpp`: `setPlayStates`'s `leftOut` line becomes
`setPlayState`'s ("the Play tab's game, held beside the document: no step,
no revision, nothing to tell"). `docs/ARCHITECTURE.md`: the map line of
`document_play.cpp`, the `app` rule (the live games beside the document,
no step, no revision) and the file format's `<play>` line (its
attributes); decision 0039's amendment is corrected in stage 2.

**Tests.** `tests/unit/app/test_document.cpp` (`[app][play]`): a game set
makes `playUnsaved()` true and moves neither the revision, `canUndo`,
`canRedo` nor `dirty()`; set back to the file's game: not unsaved; a
change of `at` alone: not unsaved (open point 9); a save clears it, and a
failed save does not; an edit, its undo and redo leave the games as they
are; a problem removed and the removal undone: its game back; `saveBytes`
holds the live games, the problem's own `<play>` untouched until a save;
`markUnsaved`: every live game unsaved, `saved` false; refusals (unknown
problem, control characters, too long, `at` above `moves`), nothing set; a
`[parallel]` case: a game set again and again while a sliding fixture's
solve runs (`examples/` or `tests/data/` sliding puzzle), the run's
solutions as without it (TSan). `tests/unit/io/test_puzzle_file.cpp`: the
attributes round trip; a v2.3 file's `<play>` read with counts unknown.
`tests/contract/test_engine.py`: `document.setPlayState` then
`document.saveRescue`, the copy opened with `dirty`: `document.playStates`
gives the game with its counts and `saved` false; `Snapshot.playUnsaved`
after a push, after `document.save`; a revision of another document
refused; a push while a solve runs accepted, `saveRescue` then refused as
now; `document.save` with `play` refused as an unknown param.
`test_api_tables.cpp`: the new bounds. `api-docs` and the web staleness
test.

**Done when.** The tests pass with ASan; `just check` on the changed
files; a rescue copy written after a push holds the game (the contract
case gunzips it and finds `<play moves=`).

**Commit message.** `Engine: document.setPlayState, the Play tab's games held beside the document and written in the rescue copy`

## Stage 2: the Play tab sends its game; the rescue copy keeps it

**Work.** New `web/src/renderer/play/game-sender.ts` (DOM-free): each problem's
game waiting, the 250 ms and once-a-second timing, one call in flight,
`flush()`, the refusals as "When the page sends" says. `play/workspace.ts`:
`keepText` hands the game (the moves file's text without names, `moves`,
`at`) to the sender instead of `texts`; `inFile`, `toSave`, `saved` and the
page's `unsaved()` go; `readSaved` reads `document.playStates` and asks the
Restore question only for a document just opened whose games are all
`saved`, else restores without it (a page reload, a rescue copy
reopened); Start Over sends no game for the problems it sets aside;
`saved-game.ts` reads `at` from `PlayState.at` and from the text for a
v2.3 file. `state/store.ts`: `PlaySource` becomes `{flush():
Promise<void>}`; `Store.save` flushes and sends no `play`;
`playUnsaved` (newest of the snapshot's and the send answers'), a send
count, `{kind: 'unsaved'}` when `unsaved` changes; `openRescue` marks the
document reopened from a copy. `shell/rescue.ts`: writes while
`store.unsaved`, listens to `{kind: 'unsaved'}`, flushes before
`writeRescue`, writes again when a send was answered during the write,
`#stage[data-rescued-play]` (the send count written) for the tests; after
an engine death keeps the games the page held to send after Reopen
(by position, the same revision and problem count). `shell/files.ts`:
flush before the question in `confirmDiscard` and `close`. Decision 0039:
a second amendment (the engine holds the game as it is played, the page
sends it; the rescue copy keeps it; a page reload and a reopened copy
give it back without the question; Start Over is an unsaved change);
`docs/ARCHITECTURE.md` (`game-sender.ts`'s map line, the play rules);
`site/src/content/docs/docs/play-tab.md` (a game in progress is kept by
the rescue copy).

**Tests.** Unit: `web/tests/unit/renderer/game-sender.test.ts` (new: 50
changes in 250 ms are one call; once a second during a playback; one in
flight, the newest sent after it; `flush()` resolves after the answer; a
refused revision and `not_found` dropped; too long told once; a new
generation drops what waits); `store.test.ts` (`playUnsaved` from a
snapshot and from a send's answer, the newest wins; `save` flushes first);
the rescue's unit tests (a send alone on a clean document writes the
copy; a save removes it). E2e, `web/tests/e2e/play.e2e.ts` (the kill
helpers of `files.e2e.ts` moved to `app.ts`): (a) a clean sliding fixture,
three moves and one Undo, `data-rescued-play` reached, the engine killed,
Reopen: the Play tab shows three moves at move two, no Restore question;
(b) the same with the whole app killed and started again on the same user
data: the copy offered at the start, Reopen, the game back; (c) moves,
then View ▸ Reload: the game back from the engine; (d) moves, File ▸ Save,
the file opened again: the Restore question as now (the attributes read);
(e) the top bar's mark after a move on a clean document, gone after Save;
(f) a send while a solve runs is accepted and the game is in the copy
after the journal's save (the page's `autosave` parameter at a few
seconds).

**Done when.** The specs run green five times in a row; the copy's bytes
(gunzipped) in spec (a) hold `<play moves="3" at="2">`.

**Commit message.** `Play: the game in progress is held by the engine and kept in the rescue copy`

## Stage 3: the base and the list

**Work.** New `core/shapelogic/app/unsaved_changes.{h,cpp}`: `ChangeBase`
(the digests of "The base", the game part from `playFile_`),
`UnsavedChange`, `UnsavedChanges`, `ChangeKind`, `ChangeSeverity`,
`ChangeOrigin`, `ChangeQuery` (`limit`; the folders come in stage 4),
`changeBaseOf(const Puzzle&, ids, games)` and the compare that makes the
entries with the wording table's texts, coalescing and caps (`game` and
`gameRemoved` from `play_` against the base's games). In `io`, the one
function the digest needs of the writer (the text of a problem's
definition without its results and its `<play>`, of the tray, of a rod
set), beside `writeProblem` in `io/puzzle_file.cpp`. `Document`
(`document.h`, `document.cpp`): `base_`, `origin_`, `edits_`;
`unsavedChanges(const ChangeQuery&) const`; the base taken at every entry
point of the table (the constructor for open, openBytes, new and newTilted;
importBytes, convertGrid and importPaused set the origin; `save` after the
write succeeded); `Step` (`document_internal.h`) keeps its ids and
`pushStep`, `undo`, `redo` keep `edits_`. The answer cached by revision,
the problems' `solutionsVersion()` and the count of sends that changed a
game. Verify first that `writeVoxel` writes the hotspot (the digest leaves
it out) and that solution ids are never reused (`countOnFrom`), and say so
in the report.

**Tests.** New `tests/unit/app/test_unsaved_changes.cpp` (`[app][changes]`):
each kind of the table and its text on the change audit's fixtures (cube,
many solutions, sliding, stacking, tilted); a game sent (34 moves, then
shown at move 20, then the file's game set back: no entry; a game where
the file has another; Start Over's none: `gameRemoved`; a v2.3 game's
unknown counts); undo back to the saved state (no entries, `sameAsSaved`
after an undone run); undo past it; redo; a group counted once; save and
Save As clear it; open, new, import, convert, importPaused give their
origins; solutions found with their moves (the sliding fixture),
solutions removed, solutions brought back by an undo past the save; 4,200
solutions as one line (a problem filled by a loop of `addSolution`);
`limit`, `more` and `moreLost`, a lost entry never cut before an edit;
the cost budgets (`[slow]` if over a second). In `test_change_audit.cpp`:
`hold()` gains each problem's `<play>` as a part of its own (out of the
definition); for every command of the table, the list after the call is
not empty and names the ids the `ChangeSet` names; after undo it is empty
and the document clean; each `leftOut` command gets its list decision
beside its reason (a second map, checked to name the same commands); and
the equivalence test: across the table, before and after each call and its
undo, `same(hold(a), hold(b))` exactly when the list of b against a's base
is empty, a sent game included.

**Done when.** The tests pass; the audit's sweep fails when a test adds a
dummy command to its declared set without a list decision (shown once,
then taken out); the budgets are measured and written in the report.

**Commit message.** `Changes since save 3: the document compares itself with its saved state`

## Stage 4: solves and saved searches in the list

**Work.** `ChangeQuery` gains the slide and panex folders. The base keeps,
per problem, whether it was paused, its definition hash and its uid. The
compare adds the `search`, `solve` and running entries of the table in
"Solves and saved searches": the session's state (`Document::solveState`,
`solveProgress`), the folders (`sliding::savedFolders`, the panex folder
by uid), their bytes (a walk, the offload folder's copy included), the
per-end depths where the session or the saved state tells them (find
where: the two-ended progress, `sliding::pendingCarryPlan`'s reading of
the state). Severity lost unless the saved file's problem is paused with
the same definition (sliding) or uid (stacking). Nothing written or
deleted.

**Tests.** In `test_unsaved_changes.cpp` (`[changes][sliding]`,
`[changes][stacking]`), each with scratch folders: a small sliding board
paused with its search saved, against a base that was not paused
(orphaned, lost), that was paused (carried on, edit), that was paused with
another definition (orphaned); paused in memory with nothing on disk;
running (a `[parallel]` case); finished; a stacking problem paused, its
uid in the base, and a new problem's; the bytes against the files written.

**Done when.** Every row of the table has a test, and the report shows the
words for each.

**Commit message.** `Changes since save 4: paused, running and finished solves, and whether the saved file carries a search on`

## Stage 5: the base of a rescue copy

**Work.** `Document::changeBaseText() const` (the base re-keyed to the
document's positions as "Rescue copies and crash recovery" says, the
file's games among it, versioned, at most 1 MiB, empty past it) and
`Document::adoptChangeBase(std::string_view)` (checks the version and that
the positions and counts fit the document; sets `playFile_` from it; else
the `rescuedUnknown` origin). `markUnsaved` without a base sets
`rescuedUnknown`.

**Tests.** Round trip: edits, a solve's solutions, a removed shape, a
paused search, a game sent on a problem whose file had another and on
one whose file had none; `saveBytes`, the text, a new
`Document::openBytes` of the bytes, `markUnsaved`, `adoptChangeBase`: the
same list as before, the game's line with its count. A base of another
document, of a later version, cut short, and none: one `rescuedUnknown`
entry each. Solutions sorted so that the new ones are not last.

**Done when.** The round trip gives the same entries for every fixture of
stage 3.

**Commit message.** `Changes since save 5: the comparison carried by a rescue copy`

## Stage 6: engine and API

**Work.** As "The API" says for stage 6: `api/document.json`
(`document.changes`; `document.saveRescue`'s `base`; `document.open`'s and
`document.openBytes`'s `base`), `api/types.json` (`UnsavedChanges`,
`ChangeEntry`, the three enums), `engine/methods_document.cpp`
(`documentChanges`, with `s.settings.slideFolder` and `panexFolder`),
`engine/convert.{h,cpp}` (the names tables), `python3 api/gen_api_md.py`,
`just app-gen`, `npm run record` (in `web/`) for the fake engine's
sessions.

**Tests.** `tests/contract/test_engine.py`: `document.changes` after an
edit, after undo, during a solve (solutions found without a revision),
after a send (the `game` entry with `moves`, no revision); `saveRescue`'s
base given back to `document.open` gives the same list; `base` without
`dirty` refused. `tests/unit/engine/test_engine.cpp` in process: the same
during a run. `test_api_tables.cpp`: the new enums and the `limit`
maximum. `api-docs` and the web staleness test.

**Done when.** The contract suite and its coverage check pass; the
generated files are current.

**Commit message.** `Engine: document.changes, and the rescue copy's base`

## Audit A: stages 1 to 6

**Who.** A fresh Fable 5.2 agent at high, told nothing of the stages'
reports.

**What it checks.**
1. **A false "no changes".** For each part of the file (`io/puzzle_file*.cpp`
   read whole), a change of it that the list does not show: by a command,
   a run, an abort, an undo past the save, a group, a rescue reopen, a
   send. Each found is a failing test.
2. **The search lines.** Every row of stage 4's table driven on a small
   board with scratch folders, and the cases between them (the definition
   changed back, a problem copied, a stacking problem paused before uids).
3. **The base's entry points.** Each one in the table and any the stages
   missed (`grep` for `solveDirty_`, the constructors, the engine's
   `replaceDocument` callers).
4. **The cost.** The budgets measured again on the largest fixtures, one
   at a time.
5. **The API.** The schema against the answers; the opaque `base` bounded.
6. **The game at a crash** (run on stages 1 and 2 as soon as they are
   done, by its own fresh agent, if they are to be committed early).
   Moves then the engine killed at once, at 250 ms, at 1 s, at 3 s: what
   the reopened copy holds; a send between the rescue write's start and
   its end; a send sent while another document opens; a problem removed
   while its send waits; a page reload in the middle of a playback; a
   send during a sliding solve and the journal's copy; the engine's
   revision, `canUndo` and `dirty()` before and after 100 sends; Edit ▸
   Undo on the Puzzle tab after moves (the moves stay), Play's Undo after
   an edit (the edit stays). Each loss beyond "When the page sends" is a
   failing test.

**Verdict.** Go, go with fixes, or no-go.

## Stage 7: the rescue record carries the base

**Work.** `web/src/main/ipc/rescue.ts`: the save callback answers the
revision and `base`; `web/src/main/rescue.ts` `RescueStore.write` keeps
`base` in the record (dropped past 1 MiB), `read` gives it back;
`web/src/engine/app-bridge.ts` `RescueInfo.base?` and `isRescueInfo`
(a record without it still valid); `web/src/renderer/shell/rescue.ts` and
`Store.openRescue` pass it to `document.open`.

**Tests.** The main process's rescue tests (`web/tests/unit/app.test.ts`):
a record with and without `base`, one of an earlier version; `store.test.ts`
(`openRescue` sends it). The rescue e2e cases the change touches
(`files.e2e.ts`, where the rescue copy's Reopen is driven): after a crash
and Reopen, the list is the one before, a game's line with its count
among it.

**Done when.** A crash and Reopen keep the list in the e2e spec.

**Commit message.** `Changes since save 7: the rescue record carries the comparison`

## Stage 8: the Unsaved changes question lists the changes

**Work.** New `web/src/renderer/shell/changes-text.ts` (DOM-free: the
groups and their titles, the lines, "… and N more", `sameAsSaved`, the
origins, the Don't Save tip with the lost count, a game's among it);
`files.ts` `askSave` through `openDialog` with the list (the sends
flushed, the loading line, the 2 s fallback, the failure line),
`confirmDiscard` and `close` as now; `files.css` (the scrolled list, the
lost group marked by color and a word, not color alone). The Play tab's
lines come from the engine: no file of `play/` is touched. The `search`
entries get a title that fits what each line says ("For stage 8" under
"Solves and saved searches": some are lost by Save, not by Don't Save).
`resume-text.ts`, `run-questions.ts` and `dialog.ts` are not touched.

**Tests.** Unit, `changes-text.test.ts` (new): each origin, each group,
the caps, the singulars ("1 move"), the tip with and without lost entries
and with a game. E2e, `files.e2e.ts`: a shape edited and a solution found,
then Open: the question lists both, lost first; Save saves and opens;
Cancel keeps the puzzle; undo back to the saved state: no question (clean);
a run undone: "The changes were undone…". `play.e2e.ts`: 34 moves played
on a sliding fixture (a moves file imported, then played to its end), then
File ▸ New: the question's Lost group has "game played by hand, 34 moves,
not saved"; Save, then two moves back with Undo: no question (`at` alone,
open point 9). `dialogs.e2e.ts`: its reference screenshots reviewed if the
sheet changed.

**Done when.** The specs run green five times in a row; the screenshots
that changed are listed.

**Commit message.** `Changes since save 8: the Unsaved changes question lists what would be lost`

## Stage 9: the mark's tooltip and list

**Work.** `topbar.ts`: the mark a button (`aria-label`, in the tab
order), the title fetched on pointer enter and focus (the sends flushed
first) and set again on `document.changed`, `solve.solutionsAdded` and a
send answered while held, click, Enter and Space open the list dialog
(Close, Save) through stage 8's code; `topbar.css` (the button drawn as
the mark is now; `styles.css`'s `.fname .dirty` rules kept);
`#stage[data-dirty]` kept for the tests.

**Tests.** Unit: the title's lines from an answer (four lines, the "more"
line, lost first). E2e, `tooltips.e2e.ts`: hover the mark after an edit:
the tooltip names it; Tab to the mark, Enter: the list dialog; with "Show
tooltips" off the button still opens it. `play.e2e.ts`: moves on a clean
sliding fixture, hover the mark: the tooltip's line names the game with
its count; one more move while the pointer stays: the count grows.

**Done when.** The specs pass; a screen reader name is checked in the
spec (`getByRole('button', {name: /Unsaved changes/})`).

**Commit message.** `Changes since save 9: the unsaved mark tells what changed`

## Stage 10: decision record, docs, guide

**Work.** `docs/decisions/0057-changes-since-the-save.md` (the design, the
designs left, the rescue base, the search lines, the game's line);
`docs/ARCHITECTURE.md` map lines (`unsaved_changes.{h,cpp}`,
`changes-text.ts`) and the `app` rules (the base taken at open and save;
the list compares, never logs); `docs/webui-spec.md` (the File menu's
question, the top bar's mark); the guide:
`site/src/content/docs/docs/getting-started.md` (where it speaks of
unsaved changes and quitting), `solver-tab.md` (a paused search and Don't
Save, beside the Resume work's words) and `play-tab.md` (the game's line);
`just docs-screenshots` if the guide shows the question; the site's demo
is stale after stages 1 and 6's `api/` changes (`just site-demo`, needs
Emscripten; or at the release).

**Done when.** `just site-build` passes; the decision record names the
files.

**Commit message.** `Changes since save 10: decision record, docs and guide`

## Audit B: stages 7 to 10

**Who.** A fresh Opus 5.5 agent at high, with `/code-review high`.

**What it checks.**
1. The code review's findings on the stages' diff.
2. The question never held up or skipped: a slow engine (the fake engine
   delaying `document.changes` or `document.setPlayState`), a failing one,
   the engine not running.
3. The flows in the app: edit, solve, pause, undo past the save, Save As,
   a second window read-only, a crash and Reopen, a game played, Reset,
   saved, played on; the list true in each.
4. The words against the wording rules and against `resume-text.ts`'s for
   the orphaned search.
5. The game's lines against the Play tab: the count and the move shown as
   the board shows them, after Undo, Redo, Reset, Restart, an import, a
   Save, a rescue Reopen and a page reload; the tooltip's line updated
   while hovered.

**Verdict.** Go, go with fixes, or no-go.

## Open points

1. **Where to build it.** This worktree holds the Resume work uncommitted
   and someone else's. Recommendation: a new worktree and branch
   `feature/changes-since-save` from main once the Resume work is
   committed (no file of it is needed, but `files.ts` and the guide's
   `solver-tab.md` meet). Stages 1 and 2 can be offered for commit there
   first, before stage 3 (they close today's loss alone).
2. **Ask when nothing differs?** When the list is empty but the document
   is dirty (a run undone, an edit and its reverse), the question could be
   skipped. Recommendation: keep asking in this plan (say "The changes were
   undone…"), and decide after audit A whether the list is trusted enough
   to treat that as clean.
3. **A second question before losing a solution or a game?**
   Recommendation: no; the list with its "Lost if you don't save" group is
   the warning, and a second dialog would be clicked through.
4. **Edit counts ("3 edits").** Recommendation: keep (the user's example;
   a few lines in `pushStep`, `undo`, `redo`), shown only when positive.
5. **The mark's color.** It could turn red when something would be lost,
   but that needs the list at every change (a cost on huge documents).
   Recommendation: no; the tooltip says it.
6. **A rescue copy without a base** (an earlier version's, or a mismatch).
   Recommendation: the one "not known in detail" line, never a diff
   against the file on disk; the copy's games still come back in the Play
   tab (stage 1 writes them in the copy itself).
7. **Solutions removed, told as "Save removes them from the file".**
   Recommendation: yes, in the Changes group: it is the one loss Save
   causes (with a saved game set aside, point 8).
8. **Start Over becomes an unsaved change.** Today Start Over on the
   Restore question leaves the file's games out of the next save without
   making the puzzle unsaved. With the engine holding the games, setting
   them aside differs from the file. Recommendation: count it, listed as
   removed ("saved game of 34 moves set aside (Save removes it from the
   file)"), so closing asks; the other way, Start Over would keep the
   file's games until a move is played on that problem.
9. **The move shown alone.** Reset, Undo, Redo, the seek bar and a
   playback change only the move the board shows; today that makes the
   puzzle unsaved (`at` is in the saved text). Recommendation: not an
   unsaved change by itself and not listed; the move shown is still kept
   by the next save and by the rescue copy whenever another change makes
   one due. The other way, looking back at move 0 after a save asks at
   close.
10. **A game while a solve runs.** The rescue copy is written only when no
    run is active, so a game played during a solve reaches it at the
    journal's next save point (a minute in, then spaced by its cost; a
    sliding search at the end of its level, which can be hours), and never
    while a stacking solve runs. Recommendation: accept, and say it in the
    Play tab's guide page; writing the copy beside a running solve is
    another piece of work (the engine refuses the document's bytes then,
    decision 0010). After an engine death the page sends the games it held
    again over the copy reopened, the moves since the journal's copy among
    them (audit A, F5: matched by the last copy the page wrote, not by the
    last revision it saw, which the solve carried on after the copy moves
    past). They are not sent, and the copy's games stand, where the page
    cannot tell the copy's problems: a copy written before a reload of the
    page (the new page wrote none yet), a death between the copy's write
    and its answer reaching the page, a copy the engine wrote at a revision
    past the page's snapshot. While a stacking solve runs no copy is
    written, and the games go again over the last one before it.
11. **The game's line.** "game played by hand, 34 moves, not saved", with
    "(shown at move 20)" only when the board is not at the last move, and
    nothing of the board's position in words (the move shown is the
    position the user can find again). Recommendation: as written.
