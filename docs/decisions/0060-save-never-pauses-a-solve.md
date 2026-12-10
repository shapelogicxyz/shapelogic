# 0060: Save never pauses a solve

**Status:** accepted (2026-12-09); built by stage 4 of
`docs/PLAN_FINISHED/SLIDE-RESUME-PAUSE-PLAN.md` (4.1 to 4.8, Audit S's
fixes) and step 5.1 (a close's Save). Amends decision 0034's last
paragraph (a save the user asks for paused the sliding search), 0010's
"Results" (a puzzle saved while a solve runs had none of it) and 0024's
journal (File ▸ Save during a solve paused it at a save point); builds on
0057 (the list of what changed since the save), 0035 (a problem's saved
searches) and 0059 (the pause at the end of the move).
`core/shapelogic/solve/solve_session.{h,cpp}`,
`core/shapelogic/solve/solve_session_save.cpp` (`SolveSession::saveCopy`,
`SaveCopy`, `saveSoon`, `earlierTakeAparts_`),
`core/shapelogic/solve/solve_session_sliding.cpp` (a start searched with
the assembler stopped), `solve_session_stacking.cpp`,
`core/shapelogic/solve/take_apart_pool.{h,cpp}` (`drainEstimateMs`),
`core/shapelogic/solve/solve_progress.h` (`SolveProgress::savePointMs`,
`kBriefSavePointMs`), `core/shapelogic/solve/slide_level_search.h` (the
save at the next level end), `core/shapelogic/io/puzzle_file.{h,cpp}`
(`io::PuzzleWrite`), `core/shapelogic/app/document.{h,cpp}`
(`Document::save`, `saveBytes`, `writeBytes`, `catchUpSaved`,
`savedEnded_`, `fileRuns_`), `core/shapelogic/app/unsaved_changes.{h,cpp}`
(`RunInFile`, `FileRun::naming`, `runInFileText`), `api/document.json`
(`document.save`'s `solving`; `saveBytes`, `saveRescue`), `api/types.json`
(`SavedSolve`, `SolveProgress.savePointMs`),
`engine/methods_document.cpp`, `engine/convert_solve.cpp`,
`web/src/renderer/solver/autosave.ts` (`Autosave.saveFile`, `assemblyRun`,
`goesOn`, the journal), `web/src/renderer/solver/save-text.ts`
(`savedLines`, `noBriefWhy`, `whyText`, `savePointLine`,
`BRIEF_SAVE_POINT_MS`, `briefSavePointParam`),
`web/src/renderer/shell/files.ts` (`saveTo`, `savedForGood`, the close's
Save), `web/src/renderer/shell/rescue.ts`.

## Context
File ▸ Save during a solve paused it: an assembly solve at a save point
(decision 0024), losing nothing; a sliding search at once (decision 0034's
last paragraph), cutting the move under way, which on a deep search could
be an hour of work; a stacking search by a pause that saved itself. The
user decided that Save must never cancel or pause a running solve, which
the user called too destructive: Save writes the file with the solve as
far as it can, and the solve goes on. For an assembly solve the user
allowed a stop at a save point that loses nothing, when it is brief (under
about 3 minutes).

The engine refused the document's bytes while a run was active, because
the run writes its own problem as it goes, and what the problem holds
mid-run (no saved position: decision 0010) cannot be carried on.

## Decision
**A save copy per running problem.** `SolveSession::saveCopy()` gives the
problem's solve as a file would hold it at one moment while the run goes
on, from a record made at each launch (the run's start is its last pause
or save point) and, for a sliding run, the solve as it stands. Taken under
the results lock as values and a mark of the solutions to write (about
4 MiB of solutions copied per hold of the lock), written outside it. Its
kind says what it is:
- **move**: a sliding run that searches its starts: the assembler's
  position, the starts still to search (the one under search first), the
  solutions, counts and moves' times so far, and the search's depth as of
  the last move it finished. The search itself is the cache folder's, at
  least that far. A sliding run now stops the assembly search at each start
  and searches the start on the run's thread, the assembler idle, so its
  copy is **move** from the first start of a fresh Solve. That assembly
  search is the plain one on one thread (a stopped split search grew with
  the starts: 12.7 s against 0.76 s on 16,559 starts), which fixes the
  order of starts across thread counts: a multi-start solve with a limit
  gives the one-thread answer at any thread count.
- **savePoint**: an assembly run, as at its last pause or save point (the
  journal's, a minute into the solve, then minutes apart).
- **now**: an assembly run stopped at the brief save point a save asked for
  (below): as it stands, nothing behind.
- **beforeRun**: a stacking (Panex) run: the problem as before the run; the
  search is the cache folder's, which saves itself as it goes and is
  carried on from the file while the folder is there.
- **left**: none of the above to be had (an assembly run before its first
  save point, a run still preparing): everything but the solve, the
  problem as it was before Solve (its earlier results where Solve has not
  dropped them yet), never a state Solving without its position.

**Saving beside a live run.** `Document::save`, `saveBytes` and
`writeBytes` (which `document.saveRescue` uses) are refused only by a
background job (an analysis, a fit); each running problem is written from
its copy through `io::PuzzleWrite`, never read live. The 0057 base is of
what was written. The `was` histories and games of running problems go in
once their runs end (`catchUpSaved`). A save asks each sliding search to
save itself into its folder at the end of the move under way, without
stopping (`saveSoon`, taken by the search's autosave in one exchange; a
rescue write asks it too, and requests coalesce to one save per level end),
so `state.bin` soon stands where the file says and a crash after a Save
loses little.

`document.save` answers `solving`: for each running problem its kind, the
move (null while the search takes its saved search up, 0 before its first
move), the age, the counts, and for an assembly run's **savePoint** or
**left** copy why there was no brief save point (`why`: long, unknown,
overran, preparing).

**The brief save point** (assembly runs only: a brick puzzle's, and a
sliding puzzle's runs that search no starts, Assemble Only or a count;
`Autosave.assemblyRun` judges by the run). An assembly run's save point is
its threads stopping where they stand, each task left exactly (decision
0024), and the take-aparts it has handed over finishing: those under way
and those waiting (the plan's "the queued ones are written as pending" was
wrong: a save point drains them). So the engine can estimate it before
anything is asked: `SolveProgress.savePointMs` places each waiting
take-apart on the run's workers at the mean time of those finished in the
solve's runs since Solve (a Continue keeps the count and the time,
`earlierTakeAparts_`; Solve and Prepare forget them), and each under way at
that mean less the time it has run, but at least as long again as it has
run (one past the mean is likely to run on: Audit S's finding 6). It is 0
with nothing under way or waiting, however few have finished (Audit S's
finding 1: it said "not known" and so no save point was asked on a run
with few assemblies), and null while fewer than 5 have finished and some
are under way or waiting, while preparing or stopping, and on sliding and
stacking runs. `kBriefSavePointMs` (3 minutes) is the core's; the engine's
`why` and the app judge by it.
- Save asks `solve.savePoint` only with the estimate known and under 3
  minutes, waits for `atSavePoint` at most 3 minutes from asking, writes
  the copy taken there (**now**) and sends `solve.continue`.
- Past the cap it writes the fallback copy (**savePoint** or **left**,
  "overran") and carries each run on as soon as it reaches the save point;
  nothing is lost. An Abort or the user's Pause meanwhile wins (the
  fallback written, the run left as the user made it); a run that finishes
  meanwhile is saved as it is.
- Meanwhile the run card says "Saving: stopping the solve at a save point
  (take-aparts finishing, at most about 40 s)…", never "paused".
- One stop serves the journal and Save: a Save asked while the journal
  waits for a save point joins it, and a journal save asked during a Save's
  wait waits for it.
- The page parameter `briefSavePoint` (seconds;
  `SHAPELOGIC_BRIEF_SAVE_POINT_SECONDS` in unpackaged builds) lowers the bound
  and the cap for the tests.

**The words.** A flash of 6 s after the Save, and the same lines in the
status bar's tooltip, from `document.save`'s `solving` (`save-text.ts`):
- move: "Saved. The solve goes on: the file holds it as of move 179, its
  last finished move, with 0 solutions so far. Opening the file later
  carries the saved search on from wherever it has got to." (before the
  first move: "as it stands, …, its search not through its first move yet";
  while picking up: "as it stood when this run carried it on, …");
- now: "Saved. The solve goes on: the file holds it as it stands now (1,204
  solutions).";
- savePoint: "Saved. The solve goes on: the file holds it as it stood 3 min
  ago (1,204 solutions); what it has found since goes into the next save",
  with the reason for an assembly run: "(a save point now would take longer
  than 3 minutes: a take-apart is still running)", "(it took longer than 3
  minutes to reach)", "(how long a save point would take is not known
  yet)" or "(it is still preparing its search)";
- beforeRun: "Saved. The solve goes on: its search is kept in the cache
  folder, and the file carries it on from there.";
- left: "Saved, without the solve of Problem “Board 1”: it goes on, and the
  file holds the problem as it was before Solve. Save again in a minute or
  so to include it." (a sliding search: "Save again once its search has
  begun to include it.");
- several problems: "Saved. The solves go on, and the file holds each as
  follows.", a line each, at most three, then "and N more".

The tooltip keeps what the last Save wrote, and drops a solve's line once
its run has ended other than at a save point it is carried on from
(`Autosave.goesOn`: Audit S's finding 4, where the words outlived an Abort
and a finish).

**The dirty flag.** The file is behind a run at once, so the document stays
unsaved while a run the file is behind is active (but for **now**, nothing
behind). The unsaved list's running line says what the file holds: "Saved
as of move 179; what it finds after that is not in the file.", "Saved as it
stood at the save; …", "Saved as at an earlier pause or save point; …",
"Not saved: the file holds it as before Solve.", and for a stacking search
"Its search is kept in the cache folder, and the saved file carries it on
from there." A save records the options that name a sliding run's search
(`FileRun::naming`): once the run goes on as another search (the relaxed
switch) the line says "Saved as of move N of the search it was carried on
from, which the file takes up only while that is kept.", and once that run
has deleted it "Not saved: the file holds the search it was carried on
from, which is deleted, so Continue begins it again." (Audit S's finding
3). A save that writes a problem whose run has ended but whose end the
engine has not polled yet marks it (`savedEnded_`), so that poll does not
make the document unsaved again with nothing to list (Audit S's finding 2).

**The other writers.**
- **Save As** is the same as Save, to the new path.
- **The crash recovery journal** writes sliding and stacking solves from
  their save copy, with no save point and no pause, when what they hold has
  changed: a sliding search is no longer stopped at each move's end for it
  (decision 0034's journal), and stacking solves are journaled for the
  first time. Assembly solves keep the journal's save points, which lose
  nothing and keep their copy recent.
- **The rescue copy on change** (`rescue.ts`) does not write while a run is
  active, as before; the journal covers that time.
- `solve.exportPaused` still needs a paused solve.

**A close's Save pauses first** (step 5.1, commit 2a9d2fd). Closing the
window, quitting, New, Open, Open Recent, a dropped file and Import ask
first while any solve runs (decision 0059, close and quit), and a Save
answered in the unsaved-changes question that follows pauses every solve
under way, then writes the file, so it holds each solve where it stopped.
A save behind an assembly run with no brief save point held it as at its
last save point or not at all, and the close then threw the run's position
away with the engine (Audit S's finding 5). Only that Save pauses: the
puzzle is being closed. If it fails, the close is given up and the solves
it paused go on (decision 0059, Audit B's finding 1).

## Consequences
- Decision 0034's last paragraph no longer holds: a save the user asks for
  never stops a sliding search, and the journal no longer asks one for a
  save point. 0034's save point stays: the brief save point of assembly
  runs, the pause at the end of the move (decision 0059) and the CLI use
  it.
- A file saved during a sliding solve is the paused solve's file at that
  move (checked at three moves), and one saved during an assembly solve is
  the file written at its save point, to the letter (both solvers, 1 and 3
  threads, limits that thin); Continue from either gives the straight
  solve's answers.
- The file format is unchanged: a save copy is written as a paused solve
  is.
- `document.save` and `SolveProgress` have new fields (`solving`,
  `savePointMs`); the summaries' "Refused while a solve runs: save at a
  save point" went.
- A take-apart can run far past the estimate: Save then waits its whole
  bound, says "(it took longer than 3 minutes to reach)", and carries the
  run on when it gets there. The journal's own save points wait for it with
  no bound, as before.
- Stage 4 is not to ship without the close question (step 5.1): without it
  a close's Save behind an assembly run kept less than the page showed.

## What was not done
- A sliding solve paused and carried on with a limit that thins its
  solutions may count a few more or fewer than the straight solve (a
  start's ending is compared with the kept solutions only); so does a save
  copy. It predates this decision (the same on main).
