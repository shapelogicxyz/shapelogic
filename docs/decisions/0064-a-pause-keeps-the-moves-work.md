# 0064: A pause keeps the move's work

**Status:** accepted (2026-12-12); built by
`docs/PLAN_FINISHED/SLIDE-PAUSE-KEEP-WORK-PLAN.md` (stages M, A.3, F, P, C,
D.1 to D.8, and the fixes of Audits A and D). Builds on 0004 (no token is
reset: a drop is a stop source of its own), 0006 (file compatibility one
way: an older build may drop the new file, never misread it), 0034 (the
save point), 0035 (one solve of a problem at a time: the drop takes the
problem's lock), 0041 (saved searches kept and converted), 0043 (a paused
solve is carried on as it ran: the picking up), 0049 (the disk a move
needs), 0059 (pause at the end of the move: the question this decision
makes rare) and 0060 (Save never pauses a solve).
`core/shapelogic/solve/slide_level_search.h` (`expand`'s `keepHalt` and
`ExpandFrom`, `keepPieces`, `LevelKept`, `BlocksKept`, `saveKept`,
`takeUpKept`, `forgetSidecar`, `halfBuiltHasRoom`, `restoreVisited`,
`proveKept`), `core/shapelogic/solve/slide_store.h` (`kPartsFile`,
`SavedParts`, `SavedBlocks`, `RunBuilder::keep`),
`core/shapelogic/solve/slide_saved.cpp` (`writeSavedParts`,
`readSavedParts`, `dropSavedParts`, `savedPartsBytes`),
`core/shapelogic/solve/sliding_search.{h,cpp}` (`SlideStopProgress`,
`SlideHalfBuilt`, `SlideDiskStop::halfBuilt`, `halfBuiltIn`,
`dropHalfBuilt`, `SlideSearch::dropKept`),
`core/shapelogic/solve/solve_session{.h,.cpp,_sliding.cpp}` (`dropMove`,
`keepSlideCut`), `core/shapelogic/model/problem.h` (`SlideCutTime`),
`core/shapelogic/app/document.{h,cpp}` (`slideHalfBuilt`), `engine/engine.cpp`
(`windDown`), `engine/methods_{solve,sliding}.cpp`, `api/solve.json`,
`api/sliding.json`, `api/types.json` (`slideMove.kept`, `slideStop`,
`HalfBuilt`), `cli/main.cpp` (the Ctrl-C lines, `--slide-drop-half-built`);
in the app `web/src/renderer/solver/{move-end-text,run-text,switch-offer,run-questions,saving-text,saving-wait,saving-dialog}.ts`,
`web/src/renderer/shell/{close-pauses,cache-files,cache-text,files}.ts`,
`web/src/main/{stop-progress,cache-runs,window-closes,index}.ts`,
`web/src/engine/work-mark.ts`.

## Context
A sliding search makes one level (one **move**) at a time: it expands the
level's arrangements on every thread into sorted runs, merges the runs
against the visited sets, and keeps the new level as a file. Up to 0059 a
pause during a move's expansion, or in its wait for the merge into the
visited sets, threw that move away: every earlier move was kept, and
Continue expanded the move again from its first block. Deep in a big
search a move takes an hour and a half, all of it lost at a pause, at
Close Now and at a shutdown. 0059 made Pause ask first (Pause Now, losing
the move, or at the end of the move); the user asked that the loss itself
be made small, so the question is needed less.

Keeping the move was not the default before because nothing made it safe.
The expansion's runs lived only in the threads' buffers and the run files
of a level search that let them go at a halt; nothing named them beside
`state.bin`; the leftover sweep at Continue deleted every file the state
did not name; the stop's save relied on the move's files being gone to have
room; and the blocks a pause had reached could not be told apart from those
it had not. A wrong handover gives wrong levels with no error, so the work
was dropped rather than trusted.

## Decision
**What a pause keeps.** A pause keeps, beside the search saved at its last
whole move, what the move under way has reached: in a move made in parts,
the passes done (group C); in the pass under way, the blocks expanded
(group D). Continue goes on from there, and the levels, counts and visited
sets it comes to are those of the search never paused (proved by D.1's
harness at every stop of every `[keepwork]` case, with one to four threads
on each side, and on Board 1 against older builds both ways). Nothing is
kept where there is nowhere to save (no `slideFolder`), in the goal's pass
of a search from the start alone, in a later part of an end's first level
after a carry, on a disk too full for the save beside it, or when the stop
is told to drop the move: the move is then made again, as before.

**The pickup beside the first move** (group P). The level that waited for
the visited sets when the search was saved no longer goes in serially
before any expansion (0043's picking up): `restoreVisited` hands it back as
the end's `pending`, and it is merged beside the first move's expansion, as
every level is while a search runs. The sets are the same set for set.
Only older saves' extra missing levels still go in at the pickup.

**Parts kept** (group C). At a pause in pass k > 0 of a move made in parts
the stop's save keeps the parts done, their cuts and the pass's counts, and
Continue starts the pass loop at pass k in the same cuts (`partsFor` is not
asked again). Another `--slide-parts` goes on in the kept cuts.

**The checkpoint inside the expansion: by arrangement, never by block
number** (group D). Blocks are handed out a grab at a time by one counter,
and a thread looks at the halt only before a grab and leaves a grab it took
only at the goal or a failure, so after a halt every block below the
counter is expanded whole, once, and none above it is touched. That is
counted, not trusted: each thread adds the blocks it finished to
`blocksDone`, and where that is not the counter nothing is kept. The
threads' buffers are then flushed as runs (`keepPieces`, a file per
builder). What is handed to Continue is `next`, the first arrangement not
expanded, in the key's words, never the block's number: a level held in
memory is cut into other blocks when the stop's save writes its file, and a
level joined from parts has short blocks that depend on the thread count,
so the same block number names other arrangements after the save (the
harness found it at once). Continue expands from `next` inside whatever
block now holds it (`ExpandFrom`), puts the kept runs before the pass's own
for its merges, counts the arrangements before `next` once, and looks for
the goal in the rest alone. A second pause in the same pass adds its work to
what was taken up.

**The sidecar `partial.bin`.** Beside `state.bin`, which is unchanged (so
every reader of it is too). `BTSLPT01` (group C) holds the problem's and
the search's keys, the key's width, the end, its depth, the level expanded
(file name, bytes, arrangements), the passes and the next one, the counts,
the meeting so far, the cuts and each part by name and count. `BTSLPT02`
(D.3, the only version written; 01 is still read) adds the other end's
depth and, for the pass halted, the blocks done, the arrangements expanded,
`next`, the runs of each kind by name and count and the flush's bytes, and
ends in an FNV-1a checksum of every byte before it. Both signatures are
listed in `tests/check-names.sh`. **The write order** is the runs (each
synced as it is finished), then `state.bin` (temporary file, sync, rename),
then the sidecar (`partial.bin.tmp`, sync, rename). So a sidecar is only
ever beside the state it was written for; a run killed anywhere leaves the
state of before or the new one, with files it does not name, which the
leftover sweep deletes, and the move is made again. The take-up checks the
sidecar against the state (level, both ends' depths, keys, every run whole
and of its count, the sum) and drops it with a Warning where it does not
fit. It stays on the disk until the expansion that goes on from it ends,
so a run killed in that move still finds it; a second pause replaces it by
rename. **An older build** finds a signature it does not know (or no
sidecar at all), sweeps the sidecar and its runs as leftovers, and makes
the move again from the last whole one: it loses the partial move, never
the search (0006). Tested by hand-made sweeps and by two older release CLIs
carrying on a Board 1 folder this build paused.

**The disk rule.** Kept runs count in what the search takes from the stop
on (`store_.adopt` at the take-up). A stop's save tries with the kept work
and falls back to the save without it when only that fits. Before the move
goes on, Continue reckons its room again (`halfBuiltHasRoom`: the move's
need less the kept runs, beside the reserve and memory; the budget holds
the levels without the runs, as before the move began). Without the room
the run **stops for the disk before the move**, writes nothing, and keeps
`state.bin`, the sidecar and its runs as found, so a later Continue can
still go on from them. It says whether **dropping makes room**
(`SlideHalfBuiltFit::dropMakesRoom`): only where the move made again may be
cut into more passes than it was (parts left to the disk, or more asked),
since in the same passes it needs the kept bytes again; never for a stop
by the budget's limit.

**Dropping the half-built move.** No question on a plain Continue that has
the room (it would only ever be answered one way). The user is asked only
where the choice matters:
- **Cache Disk Full** at Continue, when the kept work and the rest of the
  move do not fit, gains **Drop the Half-Built Move (23 GB) and Continue**,
  the default where dropping makes the room.
- The switches at Continue (Free Disk and Continue, as Relaxed, another
  search type) say they drop it: every switch that makes another search
  drops the sidecar and its runs once it has its room (`convertToWindow`,
  Free Disk's `cutFilesOf`), its room checks counting those bytes as freed
  (`savedPartsBytes`); a switch refused leaves it, and one asked to keep the
  saved search leaves it to that search. Saved Search Found's Continue
  carries the same search on and keeps it.
- **View ▸ Manage Cache and Autosave Files** shows a paused search's
  half-built move on a line under its size, with **Drop Half-Built Move**
  (asks first).
The engine: `sliding.resumeAdvice`'s `halfBuilt` (the move, bytes, work
time, share, and `room` after a stop at Continue), `sliding.halfBuilt
{folder}` (the cache window's reader: the app never reads `partial.bin`)
and `sliding.dropHalfBuilt {folder}` (the sidecar first, then its runs;
refused while a solve of the problem runs, under its lock, 0035). The CLI:
`--slide-drop-half-built` drops it as the search is taken up, and a disk
stop before such a move names the option where making the move again fits.

**What is told.** `slideMove.kept` {workMs, bytes} says what a pause now
keeps, and `lostMs` only what it truly loses: the flush of the held keys
(at 1 GB/s) while a pass expands, the visited merge so far in the visited
wait. So 0059's Pause and close questions, which ask only above a minute
lost, are rarely asked; their words, the stopping line ("Pausing: saving
move 179's work so far, 23.0 GB, for Continue."), the short close form and
the paused note ("Move 179's work so far is kept: 23.0 GB.") say the work
is kept. The time of a cut move (A.3, `SlideCutTime`, saved as
`slideCutMs`) is added once to the move's time; the part held in work still
kept (`slideCutKeptMs`) is told as the half-built move's time, and a drop
or a pause that keeps nothing zeroes it.

**The Saving dialog.** Close Now, the short form's Close, Quit Now, New,
Open, Open Recent, a dropped file and Import pause the window's runs in the
page before the puzzle or the window goes (`pauseBeforeClosing`), and where
writing the move's work takes more than about 2 s (by the engine's bytes and
each run's measured rates, or by the clock) the window shows **Saving move
179's work to disk** with the time left counted down, **Continue to Wait**
(the default) and **Drop This Move and Close Now** (Quit Now): `solve.pause
{dropMove: true}`, which ends the flush, saves at the last whole move and
writes no sidecar. `solve.progress`'s `slideStop` tells the flush and the
save in bytes and the move. At the end of its input the engine pauses its
active solves and keeps telling their progress until none is active
(`Engine::windDown`), so the host sees the work after the window has gone.
An **OS shutdown or logout** goes through the pages too (`{cmd: 'close',
quit: true, shutdown: true}`): each pauses its runs with no question and
shows the dialog in a quit's words. The OS has the last word:
- **macOS** (powerMonitor's `shutdown`, its `preventDefault`): the system
  waits for an app that delays its termination, for a time Electron does
  not state; a restart or logout it gives up on is canceled with
  ShapeLogic named, and the user restarts again once the save is done.
- **Windows** (each window's `query-session-end`, prevented while a sliding
  or stacking search runs or an engine still pauses): Windows shows its
  own screen naming ShapeLogic as keeping the session from ending, with
  Shut Down Anyway. Electron sets no reason string (no
  `ShutdownBlockReasonCreate`), and a process without a window cannot hold
  the session, so the windows stay open until their runs have ended.
- **Linux** (powerMonitor's `shutdown`, a logind delay lock): the delay
  lasts logind's `InhibitDelayMaxSec`, 5 s by default, then the shutdown
  goes on.
Where the OS ends the engine before the sidecar is written, the next
Continue finds none (or a temporary file, swept) and makes the move again.

**The hang guard.** The host's 10 s kill grace and the quit's 15 s cap are
held while the engine tells work, and fire at the later of their own time
and 15 s after the last work (`HeldDeadline`, `WorkWatch`). Work is a
change of the work mark (`engine/work-mark.ts`: counters, bytes and phase,
never times, so a clock alone never holds it). The Saving wait's own guard
starts as the pause calls are sent, so an engine that never answers is
given up after 15 s; and the main process closes a window whose page took
a shutdown once its engine has told no work for 15 s plus the 4 s a page
has to take a close. A hung engine is still ended.

**The running search in the Cache and Autosave Files window** (group F).
`solve.searchFolders` names a running solve's folders from its start, saved
or not, and which are in use. The window lists a running sliding or
stacking search from Solve on, at the top as **Solving now** (in any
window), its size and move updated every few seconds, the selection kept;
**Abort and Delete…** aborts that solve in whichever window runs it (aimed
by window, problem and the run's start), waits for it to stop and deletes
its files, renamed `deleting-…` first; a switch's Kept saved search is kept
as the Solver's Abort keeps it.

## Consequences
- Measured on Board 1 of "1 to 8 Heart" (full search, `--high-memory`,
  ten threads): move 131 paused 15 s in (58% expanded, 224 MB kept) was
  finished in 15.1 s where making it again took 31.3 s; paused 25 s in
  (90%, 360 MB), 6.5 s for 32.2 s. A Continue at 130 moves to the end of
  move 131 took 37.9 s where it took 45.2 s (the pickup 0.1 s, was 7.8 s;
  45 s at move 154, and about 25 min at the user's depth by stage M's
  extrapolation). A move in 3 parts, and a search never paused, are no
  slower (55.8 s and about 79 s, before and after).
- A pause costs the flush: 0.6 to 1.3 s on Board 1 (about 1.2 GB of keys a
  second on ten threads); at the app's 17.2 GB budget it is bounded by the
  memory held, up to about 13 to 22 s at worst. The stop from the first
  Ctrl-C to the exit stayed about 8 s.
- A paused search takes more disk: the kept runs (hundreds of MB on Board
  1, a large share of a move's peak deep in a search) until Continue or a
  drop. The cache window shows it.
- **What is still lost:** the visited merge's progress in the visited wait
  (the expansion is kept, the merge done again at Continue); the whole move
  where nothing is kept (above), at a drop, a write failure, a disk stop
  inside the move, any switch, an older build, and a kill or an OS end
  before the sidecar is written. Without autosave, a kill with no save
  after a move's visited merge ended can find `state.bin` naming sets that
  merge replaced: the window every running move has had, unchanged here.
  A pause in a move's last merge still waits for it and loses nothing
  (0059). Left as the Audit D fixes found them: a kept move dropped by a
  failure before any move is made in the run that took it up has no log
  line of its own; the kept time of a pause whose flush failed in a pass
  taken up or a later pass still counts that run's time; `halfBuiltIn`
  checks the level file's size, not its keys, so the window may tell a
  move a run then drops.
- `solve.progress`, `solve.pause`, `sliding.resumeAdvice` and
  `solve.searchFolders` grew fields; `sliding.halfBuilt` and
  `sliding.dropHalfBuilt` are new. Test switches, read only by the engine:
  `SHAPELOGIC_TEST_SLIDE_FLUSH_MS` (a slower flush, for the Saving dialog's
  e2e) and `SHAPELOGIC_TEST_SLIDE_KEEP_NOTHING` (a pause keeps nothing, for
  the older Pause-question e2e tests).

## Alternatives rejected
- **A watermark by block number** (the plan's first design): unsafe, since
  blocks are re-cut by the save and by the thread count (above).
- **A pause in the visited wait waiting for that merge** (the plan's A.2):
  the merge can take tens of minutes deep in a search; keeping the
  expansion and doing the merge again at Continue keeps nearly all of it
  without waiting.
- **The sidecar written before `state.bin`:** for the length of the state's
  write (6 s on Board 1) it would lie beside the state of before, whose
  level may be the same file.
- **Deleting the sidecar at the take-up** (group C's first rule): a kill in
  the move that goes on then lost the kept work.
- **Making moves in parts on purpose as checkpoints:** each part expands
  the whole level again, so P parts cost about P times the expansion.
- **A question at every Continue about the half-built move:** it would
  only ever be answered one way; the drop is offered where it changes the
  answer.
- **Skipping the checkpoint at Close Now and shutdown, or a longer fixed
  grace:** the dialog keeps the work where the OS allows it, and the
  held grace with its hang guard ends a hung engine all the same.
- **A reason string on Windows' shutdown screen:** Electron has none.
