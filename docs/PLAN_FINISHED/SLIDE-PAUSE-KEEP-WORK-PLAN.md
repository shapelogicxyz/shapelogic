# Plan: keeping a move's work through a pause

**Chosen (2026-12-11): build every group, D included** (open point 1),
**and group F**, added at the user's request the same day: a running
search's line in the Cache and Autosave Files window from Solve on, its
size kept current, Delete aborting that solve.
A.2 is dropped (open point 3: group D keeps the expansion through a pause
in the visited wait, so no pause has to wait for that merge). Close Now,
quit and an OS shutdown ask while the move's work is written (D.7, open
point 5); dropping the half-built move is offered where it matters (D.6,
open point 6). Built so far: see Status. The fix for a pause on a move's last
block (this plan's former A.1) is
docs/PLAN_FINISHED/SLIDE-RESUME-PAUSE-PLAN.md's step 1.5, merged.

**Line numbers.** "What the code does" was read on main at 2330008; main
has moved since (47f6484 on 2026-12-11, after SLIDE-RESUME-PAUSE-PLAN and
FILE-REPAIRS merged). Each stage checks the lines it relies on before it
builds on them.

## Context

Written on 2026-12-08, on main at 2330008, for the user's request after
reading docs/PLAN_FINISHED/SLIDE-RESUME-PAUSE-PLAN.md's open point on it:
"this is a bigger conversation. Create a plan for it in PLAN_REVIEW with
all the changes suggested and we will clean it up more later". **This is a
draft**: every option found is here as its own stage group, with what it
costs, what it risks and what it saves; the estimates are rough (from
reading the code, nothing measured or built), and the user and Claude will
choose and trim before anything is built.

What happens today (docs/PLAN_FINISHED/SLIDE-RESUME-PAUSE-PLAN.md, "Pause
cuts the move under way", has the references): a pause during a sliding
move's expansion, or in its wait for the visited merge, throws that move's
work away and the move is expanded again at Continue; a pause during the
move's last merge keeps it; every earlier move is kept. On the user's
search a move took 1.5 hours, all of it lost at a pause.

SLIDE-RESUME-PAUSE-PLAN builds the prompt the user asked for (Pause now,
losing the move's work, or at the end of the move), the engine's
`SolveProgress.slideMove` (`lostMs`, `cut`, the time left) and Save that
never pauses. This plan makes the loss itself smaller, so that the prompt
is needed less often; it builds after that plan (below, "How it fits").

## Who runs each step

Every step names the agent that builds it: Opus 5.5 or Fable 5.2, with its
reasoning effort. "The agent of X" means the step is done by the agent of
step X, in the same run.

| Step | What | Agent | Why |
|---|---|---|---|
| 0b.1 | The worktree and branch from main | Opus 5.5, low | Git commands; nothing to decide. |
| 0b.2 | The builds there | Opus 5.5, low (the agent of 0b.1) | `just build`, `just build release`, `just app-install`. |
| M.1 | Measure the visited merge's wait and the level's merges deep in a search | Opus 5.5, medium | Runs one at a time and a write-up; decides how long group A's pause waits. |
| ~~A.2~~ | ~~A pause in the visited wait lets the visited merge finish~~ Dropped 2026-12-11: group D keeps the expansion through such a pause | — | Open point 3. |
| A.3 | The cut move's time carried into the moves' times | Opus 5.5, medium | One saved field on the problem and the file; the forecast reads it. |
| F.1 | Engine: `solve.searchFolders` names a running solve's folders from its start, saved or not, and says which are in use | Opus 5.5, high | An API change by api/README.md; the folders of a switch's source and the offload folders counted as in use. |
| F.2 | The running search in the Cache and Autosave Files window from Solve on, its size updated as it runs; Delete aborts that solve | Opus 5.5, xhigh | Several windows (the solve may run in another), an abort asked of another window's engine, a list refreshed under the user's selection. |
| Audit A | Groups A and F | Opus 5.5, a fresh agent, high | Tries to make the cut move's time count twice, delete a running search without aborting it, abort the wrong solve, or leave a deleted search's solve running. |

(The former A.1, the last-block fix, is SLIDE-RESUME-PAUSE-PLAN's step 1.5.)
| P.1 | Picking up after Continue runs beside the first expansion | Fable 5.2, high | The level waiting for the visited sets handed back as `pending`; several missing levels from older saves; the visited sets must be the same. |
| C.1 | A checkpoint after each part of a move made in parts: the state | Opus 5.5, high | The cut keys of every key width, the finished parts' files, the counts; the sidecar format. |
| C.2 | Resume at the next part | Opus 5.5, high (the agent of C.1) | The pass loop started at part k; `partsFor` must not recount. |
| D.1 | A test hook that stops after N grabs, and the level-equivalence harness | Opus 5.5, high | The proof for group D: level files compared with an uninterrupted run at many stop points. |
| D.2 | The watermark and the flush on a halt | Fable 5.2, xhigh | The finished prefix of blocks, every thread's buffered runs written on a halt; a lost block gives wrong levels with no error. |
| D.3 | The partial level's sidecar file (`partial.bin`) and its signature | Fable 5.2, high | A new saved format beside `state.bin`, one-way compatible; the leftover sweep must keep it. |
| D.4 | Resume from the checkpoint | Fable 5.2, xhigh | The remaining blocks expanded, the saved runs added to the merges, the counts and the goal check right. |
| D.5 | When the checkpoint is dropped | Fable 5.2, xhigh (the agent of D.4) | Every switch and conversion at resume (relaxed, window, Free Disk, ranked keys, `convertOlder`), a changed level file, an older build. |
| D.6 | Disk: the budget counts the runs kept; the save falls back on a full disk | Opus 5.5, xhigh | The stop's save relies today on the move's files being gone; the disk checks run only between levels. |
| D.7 | Close Now, quit and the OS shutdown: the Saving dialog (countdown, Continue to Wait, Drop This Move and Quit Now), the host's grace held while the engine reports progress | Opus 5.5, xhigh | Timers in two processes, the OS's own limits on a delayed shutdown (three platforms), a window that must still close when the engine hangs. |
| D.8 | Engine and app: what a pause keeps, told; the half-built move in the Cache and Autosave Files window and at Continue | Opus 5.5, high | `slideMove.lostMs` falls to what is truly lost; the words of the Pause and close questions follow; the Continue questions gain the drop where it matters. |
| Audit D | Groups C and D | Fable 5.2, a fresh agent, xhigh | Tries to lose or repeat a block, break a saved search, fill the disk, and make an older build misread a folder. |
| E.1 | Decision record, ARCHITECTURE.md, the guide | Opus 5.5, medium | Writing from what the stages recorded. |

Fixes after an audit go to a new agent of the model and reasoning of the
step that wrote the code at issue. Where Fable is not available its steps
run on Opus 5.5 at xhigh, and the Status says so.

## What the code does (the facts the options rest on)

Paths relative to the repo base, main at 2330008. S is
`core/shapelogic/solve/slide_level_search.h`, T is
`core/shapelogic/solve/slide_store.h`.

- **Blocks.** The expansion hands out blocks by an atomic counter, 8 at a
  time (`nextBlock.fetch_add(kBlocksPerGrab)`, S:2075-2079; T:877). A
  thread checks the halt before it takes a grab and the stop after it
  finishes one (S:2116): every grab taken is finished unless the goal is
  hit or a read or run fails. So after a halt, blocks `[0,
  min(nextBlock, blocks))` are a clean finished prefix.
- **Runs.** Each thread has two `RunBuilder`s, `back` and `oneWay`
  (S:2023-2028; T:887-985). Keys are sorted and deduplicated in pieces of
  64K; when a thread's pieces reach `cap` (about half the memory budget
  shared by the threads, S:2021-2022) they become one finished, sorted,
  deduplicated run (`store_.make`, a `NNNNNN.keys` file with fast
  compression, or in memory when the budget allows; T:216-251).
  `finishAll()` flushes the rest only when the step did not halt
  (S:2119-2123): on a halt the buffered pieces are dropped, and the runs
  written are deleted with their sets (`slide_levels.h:277`, `:724-733`).
- **Merges** take any sets as inputs, in stages above 32 (T:474,
  508-537); duplicates across runs are harmless. They hear only Abort
  (T:446-455, 739-746); only `recodeLevel` stops one on a pause
  (S:5487-5490).
- **The visited merge** (`insertVisited`) runs on thread 0 from the start
  of pass 0, beside the expansion; thread 0 starts expanding once it ends
  (S:2041-2054). The phase "visited" shows only once the other threads
  have expanded everything (S:2124-2127). Its work is known in advance
  (`visitedWork`, S:2591-2605: `slidePhase.total`). It stops on a pause
  every 4,096 keys (S:2659-2665), made so by cleanup item 18.4
  (docs/PLAN_FINISHED/CLEANUP-PLAN.md:8516-8562) because Pause used to wait
  minutes for it. Its stop halts the expansion (S:2042-2049), and the
  finished expansion is thrown away. No measured rate was found.
- **The last-grab race.** A pause that lands while a thread finishes the
  last grab sets the halt after every block is done (S:2116-2118), so
  `finishAll` is skipped and a fully expanded move is dropped. Fixed by
  SLIDE-RESUME-PAUSE-PLAN's step 1.5 (decided 2026-12-08), before this
  plan.
- **Parts.** A move made in parts (only when the disk is short:
  `partsFor`, S:3406-3434) samples cut keys (`partCuts`, S:2153ff); each
  pass expands the whole level again keeping one key range
  (S:2246-2276), and its merge gives `m.parts`, collected in a local
  vector and joined at the end (`joinParts`, T:840-866). The visited merge
  runs only in pass 0 (S:2271). A pause in pass 1 or later drops the
  finished parts and `uncount`s pass 0's count (S:3793-3796).
- **The stop's save** (S:384-423) relies on "the files of the level it
  was making are gone, so there is room again for what a save writes"
  (S:384-390). A write that fails mid-move (`writeFailed`, S:395) saves at
  the last whole level.
- **Resume** deletes every file `state.bin` does not name, offload
  folders too (S:1210-1245), then redoes the visited merge that waited
  (`restoreVisited`, S:1252-1262, 1440-1488: the "picking up" of decision
  0043, serially, before any expansion).
- **Disk.** Making a level peaks at 4 to 8 times the level's bytes in the
  full search and 2.9 to 3.3 times with a window (decision 0049,
  `docs/decisions/0049-sliding-efficiency-mode.md:152-153`); the runs are
  most of it. The disk checks run between levels only (S:3931-4129).
- **Saved formats.** `state.bin` signatures `BTSLSV01` to `BTSLSV10`
  (`core/shapelogic/solve/slide_saved.cpp:45-117`; `writeState` at
  `:514ff`, the choice at S:524-533; `readStateFile` at `:651ff`); key
  sets `BTSLKEY2` (v1.9 and before) and `BTSLKEY3`; all listed in
  `tests/check-names.sh:68-86`. Each new kind of state has its own
  signature, so an older build takes it for none of its own (one-way
  compatibility, AGENTS.md rule 5). `BTSLSV08` and `09` end in an optional
  trailer (`slide_saved.cpp:178-200`). Conversions (`convertOlder`,
  decision 0041) write older files again. The `.slsolve` export carries
  search files only for stacking (`core/shapelogic/io/paused_solve.cpp:140-174`).
- **Offload.** Copies of levels are queued between levels (S:3914-3922);
  at a stop `offloadFinish` (S:3186-3202) keeps the finished ones and drops
  those in flight. Runs are never offloaded, and the level being expanded
  (`cur`) never is (S:2820-2825, 3025-3032).
- **The journal** stops a sliding search at a save point, at the end of a
  move (decision 0034), so it never cuts a move; SLIDE-RESUME-PAUSE-PLAN's
  stage 4 makes it stop sliding searches no more.
- **The moves' times.** A cut move's time is recorded nowhere
  (`onSlideDepth`, `core/shapelogic/solve/solve_session_sliding.cpp:802-815`).
- **The engine's grace at close.** The host kills the engine 10 s after
  asking it to stop (`web/src/main/engine-host.ts:149-169`).
- **Test hooks** in `SlideSearch`: `onVisitedMerge`
  (`sliding_search.h:1107-1112`), `onPart` (`:1124-1128`), `failWriteAt`
  (`:376`), `autosaveEveryLevel` (`:1029-1032`). None stops after N grabs.

## The options at a glance

| Group | What a pause then keeps | Saves | Cost (rough) | Risk |
|---|---|---|---|---|
| A. Cheap wins | A move whose expansion is done (the visited wait); the cut move's time in the forecast | The whole expansion when the pause comes after it; the pause may wait minutes for the visited merge | 1 day | low to medium |
| P. Picking up beside the expansion | (nothing more at the pause) | Minutes at every Continue of a deep search | 1 to 2 days | low to medium |
| C. Checkpoint per part | The finished parts of a move made in parts | Up to (P − 1)/P of such a move; only on a short disk | 2 to 4 days | low to medium |
| D. Checkpoint inside the expansion | Every finished block and run of the move | Nearly all of a move's work at any pause (what is lost: the buffers' flush, seconds) | 1.5 to 3 weeks | high |
| E. Docs | — | — | half a day | none |

Not proposed: making moves in parts on purpose as checkpoints (each part
expands the whole level again, so P parts cost about P times the
expansion: `api/types.json:777`), and finishing the visited insert before
a save point's save (moves the cost from Continue to the pause; saves
nothing overall).

## How it fits with SLIDE-RESUME-PAUSE-PLAN

- **That plan builds first.** It gives the user the choice now, and its
  engine reports `slideMove.lostMs` and `cut` from what a pause would
  really do. Each group here changes that answer, and the questions shrink
  by themselves:
  - **Group A**: a pause in the visited wait no longer cuts (`cut` false,
    `lostMs` 0), so the Pause question is not asked then; the stopping
    text says "finishing move 179's merge into the visited sets, then …"
    (the wait as done/total). The question remains for the expansion
    itself, which is most of a move's time. **Note**: SLIDE-RESUME-PAUSE-PLAN
    decided (2026-12-08, its Decided 13) that the visited wait asks the
    same Pause question (Pause Now losing the expansion, or Pause at End
    of Move), so the user chooses there; A.2 as written takes that choice
    away (a pause there would always wait, possibly minutes). Open point
    3.
  - **Group C**: a move made in parts loses only its part under way;
    `lostMs` is that part's time.
  - **Group D**: `lostMs` is the flush's few seconds at most, so the Pause
    question and the close and quit question (more than 1 minute lost)
    are almost never asked, and "Pause at End of Move" and "Close at End
    of Move" stay only for the rare case the checkpoint is dropped (a nearly full disk, a
    search the checkpoint does not cover). The prompt's code stays: it
    reads the engine's numbers.
- **Save that never pauses** (that plan's stage 4) is untouched: Save does
  not stop the search, so nothing here applies to it.
- **The journal**: unchanged by this plan (it never cuts a move).
- **The CLI**: its second Ctrl-C ("stop now") keeps what the search
  keeps; with group D, nearly all.

## Rules for every stage

1. Work only in the worktree stage 0b makes,
   `/Users/colin/git/shapelogic/feature_slide-pause-keep-work` (branch
   `feature/slide-pause-keep-work`), made from main (SLIDE-RESUME-PAUSE-PLAN
   is merged, 02e2fa4, 2026-12-10); never in the main
   checkout. Never read or write outside `/Users/colin/git/shapelogic/`
   and the agent's scratchpad.
2. No test writes in the user's cache folder: every engine or CLI run sets
   `SHAPELOGIC_SLIDE_DIR` and `SHAPELOGIC_PANEX_DIR` to scratch folders
   (`ScratchDir` in unit tests); no saved search of the user's is read.
3. **Saved searches stay readable** (AGENTS.md rule 5, decision 0041): a
   search saved by any earlier version is carried on by this one as it
   was; a new saved file has its own signature, listed in
   `tests/check-names.sh`; an older build that meets a folder this build
   saved loses at most the partial move (it deletes the sidecar as a
   leftover and expands the move again), never the search.
4. American English; "the user" in repo files; api/README.md for API
   changes; the engine's changes committed before the front end's;
   ARCHITECTURE.md edited in place.
5. Tests: `just test`, `"[sliding]~[slow]~[.]"` and the new `[keepwork]`
   cases, the sliding `[slow]` cases a stage touches, ASan on the new
   cases and TSan on the new `[parallel]` ones, `ctest --preset dev -R
   "^(contract|cli|api-docs)"`, `just regress --tier sliding`, `just
   check-names`, `just check` on the changed files; the app's checks and
   the e2e specs a stage touches. Never `just gate`, `just test-all` or
   the whole e2e suite unasked; each run's expected time told first
   (docs/TEST-SUITES.md). Group D's speed: the regression suite's sliding
   solve times and `tests/bench/bench.py --session --old-bin` of the build
   before it, one solve at a time: no slower.
6. Stages commit as they go: each finished stage (and an audit's fixes,
   as a commit of their own) is committed by the coordinator on the
   plan's branch, with the message the stage's agent reports; agents
   never commit. Nothing is pushed or merged into main until the user
   says.
7. A stage that turns out much bigger than written stops and says so.

## Status

Every group chosen (2026-12-11); A.2 dropped. Built: 0b, M, A (A.3), F (F.1, F.2), Audit A and its fixes, P, C, D.1 to D.8, Audit D and its fixes, E. Finished 2026-12-12: decision 0064.

- [x] Stage 0: this plan (draft, 2026-12-08; the user's answers, 2026-12-11)
- [x] Stage 0b: the worktree — Opus 5.5, low. Done 2026-12-11: `/Users/colin/git/shapelogic/feature_slide-pause-keep-work` on `feature/slide-pause-keep-work` from main at 47f6484; `just build`, `just build release`, `just app-install` and Electron's install script, 3 min
- [x] Stage M: the visited merge measured — Opus 5.5, medium. Done 2026-12-11 on Board 1 to move 155. The visited wait was 0 on every move (the merge beside the expansion is at most 0.45 of it). The pickup was 45 s for the largest merge (about 25 min at the user's depth). The flush at a halt is up to the whole memory budget: 2 s at 2 GB, 18 to 22 s at the app's 17.2 GB.
- [x] Group A: A.3 only (A.1 moved to SLIDE-RESUME-PAUSE-PLAN step 1.5; A.2 dropped) — Opus 5.5, medium. Done 2026-12-11: a cut move's time kept on the problem (`slideCutMs`, `slideCutMove`) and added once to the move's time when a later run makes it
- [x] Group F: the running search in the Cache and Autosave Files window (F.1, F.2; asked 2026-12-11) — Opus 5.5, high (F.1), xhigh (F.2). Done 2026-12-11: `solve.searchFolders` says which folders a run holds (F.1); the window lists a running search from Solve on as Solving now, updated every 5 s, Abort and Delete aborting it in whichever window runs it (F.2)
- [x] Audit A: groups A and F — Opus 5.5, a fresh agent, high. Done 2026-12-11: go with fixes (4 should-fix, 8 minor, 1 older gap); every one fixed in two commits (engine: Opus 5.5 high; window: Opus 5.5 xhigh)
- [x] Group P: picking up beside the first expansion — Fable 5.2, high. Done 2026-12-11: `restoreVisited` hands the level that waited back as the end's `pending`, merged beside the first move; a Continue of Board 1 at 130 moves to the end of move 131 took 37.9 s where it took 45.2 s (the pickup 0.1 s, was 7.8 s)
- [x] Group C: a checkpoint per part — Opus 5.5, high. Done 2026-12-11: a pause in pass k > 0 of a move made in parts keeps the passes done beside `state.bin` (the parts and `partial.bin`, signature `BTSLPT01`), and Continue goes on from pass k in the saved cuts; a sidecar that does not fit is dropped and the move made again; a move in 3 parts to 94 moves of Board 1 took 55.8 s before and after
- [x] Group D: a checkpoint inside the expansion (D.1 to D.8) — Fable 5.2 xhigh/high (D.2 to D.5), Opus 5.5 (D.1, D.6 to D.8). D.1 done 2026-12-11: the tests' stop after so many grabs of a pass (`SlideSearch::stopAtGrab`) and the harness (`tests/unit/solve/keepwork_harness.h`); no stop gives other levels today. D.2 done 2026-12-11: a pause that halts a pass writes out what the blocks it expanded reached and hands it to the stop's save with the first arrangement not expanded (`LevelKept::blocks`, `SlideSearch::blocksKept`), proved block for block by the level search itself in the tests (`proveBlocksKept`); the save still lets go of it, so the folder and Continue are as before until D.3 and D.4. D.3 done 2026-12-11: the stop's save keeps those runs as files and names them, with the first arrangement not expanded, in `partial.bin` (version 02, signature `BTSLPT02`; version 01 still read), written after `state.bin`; Continue reads and checks it, keeps its files from the leftover sweep, and until D.4 lets the blocks go and makes the pass again (C's parts are taken up as before); a sidecar that does not fit is dropped with its runs and a Warning, and an older build sweeps both and makes the move again. D.4 done 2026-12-11: Continue goes on from the first arrangement the pause had not expanded, what the ones before it reached going to the pass's merges and counted once; `partial.bin` stays until that expansion has ended, so a run killed in the move that goes on loses nothing more, and a pause in the same pass again keeps both; on Board 1 a move paused 15 s in was finished in 15.1 s where making it again took 31.3 s, and one paused 25 s in in 6.5 s for 32.2 s, a search never paused no slower. D.5 done 2026-12-11: every switch at Continue drops the sidecar and its runs once it has its room and makes the move again, its room checks counting them as freed (a switch that keeps the saved search leaves them to it, one refused changes nothing); a level file that is not the same, an earlier version's files and a sidecar that does not fit drop it; another `--slide-parts`, storage or compression goes on from it. D.6 done 2026-12-11: a Continue whose half-built move has not the room (the free disk, or the budget without its kept runs) stops for the disk before the move, the folder as it was found, and says whether dropping the move makes the room (`SlideDiskStop::halfBuilt`); the move is told (`sliding.resumeAdvice`'s `halfBuilt`, `sliding.halfBuilt` by folder) and dropped (`sliding.dropHalfBuilt`, refused while a solve of it runs); the save's fallback without the kept work and a write failure in the move are tested; a search never paused no slower. D.7 done 2026-12-11: Close Now, a quit that closes at once and an OS shutdown pause the runs in the page before the window goes, the Saving dialog showing while the move's work is written (countdown, Continue to Wait, Drop This Move and Quit Now: `solve.pause {dropMove}`); `slideStop` tells the flush and the save in bytes and the move; the host's 10 s grace and the quit's 15 s cap are held while the engine tells work, firing 15 s after the last; the shutdown goes through the pages (powerMonitor on macOS and Linux, `query-session-end` on Windows, each platform's limit written for Stage E). D.8 done 2026-12-11: `slideMove.kept` {workMs, bytes} tells what a pause keeps and `lostMs` only what it truly loses (the flush, or the visited merge), so Pause and Close rarely ask; their words, the stopping line and a paused note say the move's work is kept; Cache Disk Full gains Drop the Half-Built Move and Continue, the switches say they drop it, and the Cache and Autosave Files window shows a paused search's half-built move with Drop Half-Built Move (the main process asks the engine); New and Open pause first, with the Saving dialog
- [x] Audit D: groups C and D — Fable 5.2, a fresh agent, xhigh. Done 2026-12-12: go with fixes (no must-fix; 3 should-fix, 10 minor); every carried-on run on Board 1 came to the levels of one never stopped, older builds both ways included. Fixed in four commits: the plan's check-names line (coordinator), engine (Opus 5.5 xhigh: a dropped move's time, the drop's own-solve check, `--slide-drop-half-built`, the disk-stop advice's cause), sliding search (Fable 5.2 xhigh: kept work let go told as a Warning), app (Opus 5.5 xhigh: a shutdown always ends, the Saving dialog counts down, the cache window's failed ask asked again)
- [x] Stage E: decision record, docs, guide — Opus 5.5, medium. Done 2026-12-12: decision 0064, ARCHITECTURE.md's rules naming it, the guide's Pause, close, Saving dialog, Cache Disk Full, pickup, cache window and Ctrl-C passages; the plan moved to docs/PLAN_FINISHED/

## Order

```
0b ──> M ──> A ──> F ──> Audit A ──> P ──> C ──> D.1 ──> D.2 ──> D.3 ──> D.4, D.5 ──> D.6 ──> D.7 ──> D.8 ──> Audit D ──> E
```

- One worktree, so the groups run one after the other in this order.
- M first: its numbers (the visited merge, the flush's time) feed D.2's
  and D.7's estimates and the Saving dialog's countdown.
- F needs nothing of the other groups and comes early, so D.8's line for
  the half-built move is added to a list that already shows running
  searches.
- The former A.1 is built by SLIDE-RESUME-PAUSE-PLAN (step 1.5) before
  this plan starts.
- P, C and D are independent of each other; C and D share the state of
  the pass loop (part index, cuts), so if both are chosen C goes first
  and D builds on its saved pass state.

## Stage 0b: the worktree

**0b.1 (Opus 5.5, low).** Check that the branch and folder do not
exist; `git -C /Users/colin/git/shapelogic/shapelogic worktree add
/Users/colin/git/shapelogic/feature_slide-pause-keep-work -b
feature/slide-pause-keep-work main`.

**0b.2 (Opus 5.5, low, the agent of 0b.1).** `just build`, `just build release`, `just
app-install` there.

## Stage M: the visited merge measured

**M.1 (Opus 5.5, medium).** On a scratch copy of a deep sliding board
(release build, one run at a time, `SHAPELOGIC_SLIDE_DIR` a scratch
folder): for each move past the first minute, the time of the expansion,
the visited wait after it (from the phase tell: `slidePhase` visited,
`ms`) and the level's merges; and from a scratch Continue, the picking up
("Taken up in X, of which Y for the visited sets", S:784-791). If the
user's own log is offered, its "the level took …" lines (S:4061) too,
read only. The Done paragraph gives the table and says how long a pause
in the visited wait would wait at the user's depth, by extrapolation.

**Done (2026-12-11).** *Setup.* Board 1 of "1 to 8 Heart" (Problem 0 of
a scratch copy of `site/public/challenge/puzzles/heart8-v1.xmpuzzle`),
the full search: `--nested-slides --optimized-paths` (ranked 64-bit keys,
every level kept, the visited sets), `--high-memory` (half of the 34.4 GB,
17.2 GB: the app's default, `Settings::searchMemoryBytes`; the CLI's
default is 2 GB), ten threads, release build of the worktree at 47f6484,
`SHAPELOGIC_SLIDE_DIR`/`PANEX_DIR` scratch folders, `SHAPELOGIC_SLIDE_DISK_GB=58`.
Run 1 from the start to `--slide-max-depth 150` (31.6 min), run 2
carried on to 154 (10.2 min), run 3 carried on and stopped at once (two
Ctrl-Cs) 20 s into move 155 (1.7 min): 44 min of solving, one run at a
time with nothing else busy (the load average over 4 was the run's own
11 threads). The numbers come from the engine's own tells:
a scratch copy of the CLI (`tmp/stage-m/cli`, git-ignored, built against
the worktree's `libsl_core.a`) sampled `SlideMoveTell::snapshot()` and
`SlidePhaseProgress` every 20 ms and printed each change; the expansion,
writing and merges are the level's `SlideLevelSplit`; the merge into
the visited sets beside the expansion is from the pass's start until
`visitedWhole`; the visited wait is the time in `SlideMoveStage::Visited`;
"took" is the log's "the level took" (S:4207).

| Move | End | Level expanded | Expansion | Writing (all at its end) | Visited merge beside it | Visited wait | Level's merges | Took |
|---|---|---|---|---|---|---|---|---|
| 141 | start | 121.6 M | 58.6 s | 2.5 s | 4.7 s (0.17 G keys) | 0 | 2.8 s | 64.2 s |
| 142 | goal | 122.1 M | 63.0 s | 2.7 s | 26.7 s (1.09 G) | 0 | 3.2 s | 69.1 s |
| 143 | start | 138.8 M | 69.3 s | 3.1 s | 27.2 s (1.10 G) | 0 | 3.3 s | 75.8 s |
| 144 | goal | 138.8 M | 66.6 s | 3.1 s | < 0.1 s | 0 | 3.2 s | 73.1 s |
| 145 | start | 158.2 M | 75.3 s | 3.8 s | < 0.1 s | 0 | 3.6 s | 82.9 s |
| 146 | goal | 158.8 M | 78.8 s | 3.7 s | 6.8 s (0.26 G) | 0 | 4.2 s | 87.2 s |
| 147 | start | 180.8 M | 85.3 s | 4.2 s | 6.3 s (0.26 G) | 0 | 4.9 s | 94.7 s |
| 148 | goal | 180.8 M | 94.6 s | 4.3 s | 42.4 s (1.65 G) | 0 | 4.6 s | 104.0 s |
| 149 | start | 205.8 M | 101.4 s | 5.3 s | 40.7 s (1.65 G) | 0 | 6.1 s | 113.4 s |
| 150 | goal | 206.6 M | 99.3 s | 3.7 s | < 0.1 s | 0 | 5.3 s | 108.7 s |
| 151 | start | 235.4 M | 107.5 s | 4.3 s | < 0.1 s | 0 | 6.5 s | 118.8 s |
| 152 | goal | 235.5 M | 117.3 s | 5.3 s | 10.1 s (0.39 G) | 0 | 5.3 s | 128.0 s |
| 153 | start | 267.8 M | 130.9 s | 6.3 s | 11.9 s (0.39 G) | 0 | 7.2 s | 145.4 s |
| 154 | goal | 268.8 M | 140.9 s | 6.5 s | 62.9 s (2.48 G) | 0 | 7.0 s | 154.9 s |

(151 to 154 in run 2, after a Continue. Between moves the autosaves added
24 s after 143 and 46.5 s after 149; they are in no column.)

- **The move's split.** Expansion about 91% of a move, the writing of its
  runs about 4%, the level's merges about 5%. The writing was all in the
  flush at the expansion's end (`writeMs` = `flushMs`): at this depth no
  thread's pieces reached `cap` (781 MB) during an expansion.
- **The visited wait was 0 on every move.** The merge beside the
  expansion (one thread, 40 to 55 M keys/s, in memory here) follows a
  six-move cycle per end: about 0.07, 1 and 6.4 times a middle size. The
  largest (moves 142/143, 148/149, 154: 58% of the end's visited keys)
  took 0.39 to 0.45 of the expansion, so it always ended first.
- **Picking up.** Run 3's Continue, after run 2 had stopped at 154 with
  move 154's level waiting to go into the visited sets: "Taken up in
  45.2 s, of which 44.7 s for the visited sets" (2.48 G keys, the largest
  merge, serially: 55 M keys/s, 0.32 of move 154's expansion). Run 2's
  Continue at 150 took 0.4 s (its waiting merge was tiny). The stop-now
  save in run 3 took 31.8 s (2.4 GB of sets held in memory written at the
  search's compression); run 1's autosave after move 149 took 46.5 s (10 GB).
- **Run write rate and the flush at a halt.** A scratch program
  (`tmp/stage-m/flushbench.cpp`) fills every thread's two `RunBuilder`s
  (11 pairs with ten threads, `cap` = budget / 2 / 11) to just under `cap`
  with random keys, then runs every thread's `finishAll` at once, as D.2's
  flush would, into run files (fast compression). Keys of 45 bits give
  2.95 to 3.4 bytes a key on the disk, like the search's own sets (3.07);
  63-bit keys give 5.4 to 5.9 (the worst case).

  | Budget | `cap` | Held (full) | Flush, full | Flush, half full |
  |---|---|---|---|---|
  | 2 GB (CLI default) | 91 MB | 1.98 GB | 1.8 s (45-bit) to 2.0 s (63-bit) | 0.8 to 1.0 s |
  | 17.2 GB (app default) | 781 MB | 17.1 GB | 18.3 s (45-bit) to 22.5 s (63-bit) | 8.5 s |

  The rate is 0.94 to 1.1 GB/s of keys (117 to 150 M keys/s) over the 11
  threads, 0.76 GB/s at worst (about 85 to 100 MB/s of keys a thread:
  the heap merge of the pieces and zstd level 1), or about 0.35 GB/s of
  file bytes. The bench writes into the page cache: a sync of the 3 to
  11 GB of files (D.3 syncs them before the sidecar) comes on top, not
  measured. In the search, the expansion-end flush took 2.5 to 6.5 s.
- **At the user's depth** (Board 1, moves 179 to 208, a move about 1.5 h,
  the folder about 913 GB, 141 G keys visited at 208). Both the expansion
  and the merges grow with the keys, so the shares hold. Expansion about
  82 min, the level's merges about 4 to 5 min.
  - The visited merge beside the expansion is at most about 0.45 of the
    expansion, about 37 min on the largest merges (every sixth move), so
    still no wait. A wait appears only if, with the sets on the disk, the
    one merging thread slows by more than 2.2 times against the ten that
    expand. That was not measured, since run 1's sets were mostly in memory.
    Where there is a wait, it is the rest of that merge, up to tens of
    minutes. A pause there stops at once (the merge polls every 4,096 keys)
    but drops the expansion.
  - The pickup redoes the waiting merge serially. At 55 M keys/s, the
    largest (58% of an end's visited keys, about 80 G keys) is about
    25 min. By the ratio to the expansion it is 0.32 × 82 min, about 26 min,
    and longer if reading the sets from the disk is slower. A mid-size
    merge is about 4 min, a small one seconds.
  - The flush does not grow with depth: it is bounded by the budget. It
    takes up to 2 s at 2 GB. At the app's default 17.2 GB it takes up to 18
    to 22 s, about 9 to 11 s on average, plus the sync. (A move there emits many
    times `cap`, so runs are written whenever it fills, and at a random
    halt the builders are about half full.) On a disk slower than about 0.35 GB/s of writes it scales by
    the disk.
- **What it means for later stages.**
  - The first estimate for D.2's and D.7's countdown is
    `SetStore::pieces` (the bytes the builders hold, already counted) at
    0.9 GB/s, or 0.75 GB/s to be safe, plus the sync.
  - The 2 s threshold for the Saving dialog is sensible. At 2 GB the
    dialog never shows. At the app's default it shows on most halts deep
    in a search (0 to 22 s), and quick ones stay silent.
  - The host's 10 s grace is shorter than the worst flush, so D.7's held
    grace is needed.
  - Group P's payoff is real: at the user's depth the pickup is about
    25 min on every sixth Continue.
- **Where the plan is wrong.**
  - The worst-case flush is the whole budget, not "half the memory budget"
    (D.2). Each thread has two builders of up to `cap` each, so the
    builders hold up to 2 × (threads + 1) × budget / 2 / (threads + 1).
    The app's budget is 17.2 GB on this machine, not 2 GB, so the flush is
    up to about 20 s, not "seconds" (groups D and D.8, "The options at a
    glance").
  - The visited wait that M was to size never occurred: the merge's cost
    falls on the pickup at Continue, not on the pause. This agrees with
    dropping A.2.
  - The stop's own save writes the sets held in memory: 31.8 s at move
    154. So today's Close Now can already be cut by the 10 s grace at
    depths where the newest levels still fit in memory. D.7's progress and
    countdown should cover that save as well as the flush. At the user's
    depth new levels outgrow the memory and go to files as they are made,
    so the save there should write less (not measured).

## Group A: cheap wins

(A.1, the last-block fix, moved to SLIDE-RESUME-PAUSE-PLAN's step 1.5.)

**A.2: dropped (2026-12-11).** The user's answer (open point 3) left the
choice to Claude. With group D a pause in the visited wait keeps the
finished expansion (D.3's sidecar says the visited merge did not end, and
Continue redoes that merge), so the pause neither waits nor loses the
move, which is better than either A.2 or today's question. Until D lands,
Pause at End of Move covers it. The text below is kept as a record only.

~~**A.2 The visited wait finishes on a pause (Opus 5.5, xhigh).**~~
`insertVisited`'s stop check (S:2659-2665) hears a pause only while the
expansion is still running (`expanding > 0`, the atomics there already);
once every other thread has expanded everything, a pause lets the visited
merge finish, the level's merges run (they ignore a pause) and the move
completes, then the loop stops at S:3674. An abort stops it at once as
ever; `restoreVisited` (pickup) stays stoppable. Pass 0 of a move made in
parts only: a later pass is not helped (group C). The test "a stop ends
a merge into the visited sets…" (`tests/unit/solve/test_sliding_saved.cpp:3546-3634`)
is split into the cases before and after the expansion ends; its log line
"A merge into the visited sets was stopped" only for the first.
`SolveProgress.slideMove.cut` false in that phase (SLIDE-RESUME-PAUSE-PLAN's
field), and the stopping text there "finishing move 179's merge into the
visited sets (done of total), then saving".

**A.3 The cut move's time (Opus 5.5, medium).** The run's end after a
pause that cut a move keeps the move's time so far on the problem
(`slideCutMs`, written as `slideCutMs=` beside `slideLevelMs=` in
`core/shapelogic/io/puzzle_file_problem.cpp`; an older version ignores
the attribute), and the next run's first time of that move adds it, so
the moves' times and the growth are not thrown off by a pause. Tests in
`test_puzzle_file.cpp` and `test_sliding_session.cpp`.

**Done (2026-12-11).** `Problem::getSlideCut` (`SlideCutTime`: the move
and its milliseconds), written as `slideCutMs=` with `slideCutMove=`
beside `slideLevelMs=`: the move is needed because an older version keeps
attributes it does not know and writes them back after carrying the search
on, so a cut read for any move but the one after the last timed is
dropped. Kept by `SolveSession::keepSlideCut` at a pause that cut the move
(`levelCut`, saved as it stopped, not in a path's halves), counted to when
the pause was asked, as `lostMs` is; a second pause in the same move adds
to it; `onSlideDepth` adds it once to the move's time and clears it, and
drops it where the next search begins at another depth; Abort, Solve and
a solve through clear it with the times. The live forecast's running time
(`slideLevelRunningMs`) includes it, so the move under way is never told
shorter than it will be kept; `slideMove.runningMs` and `lostMs` stay this
run's work (no API change). A Move save copy keeps what a pause then would
(`slideCutAt`, only where the level search says a pause would cut:
`SlideMoveTell::State::cut`). **Decided:** a switch at Continue that goes on from the
same depth keeps the time (the move is still the solve's next move, and
the times before the switch are kept likewise, decision 0030); one that
goes on from another depth drops it. **Note:** until groups C and D keep
a cut move's work, Continue makes the move again whole, so its time is
the time spent on it in all, the cut part done twice: the move looks
slower than its work by the cut part, which moves the growth only while
it is the newest or the oldest of the five ratios. The CLI keeps no times
across runs and was left alone. Tests (`[keepwork]`):
`test_puzzle_file.cpp` (the round trip, an older file, a cut of another
move or half written, an unsolved problem, dropped with the results) and
`test_sliding_session.cpp` (cut, cut again in the same move with a save
copy and the progress between, the move made with the times bounded by
the runs' clocks, a pause at the move's end keeping nothing, an abort
clearing; a search going on from its first move dropping it). Audit A:
that last case now reads the cut as the first depth is told (a finished
solve clears it anyway, so the end alone did not test the drop; it fails
with the drop removed), and a cut is written with the solve's `timeMs`
(`slideCutSolveMs`) and read only beside the same: an older version that
solves over and pauses at the same move rewrites `timeMs` but keeps the
cut's attributes as they were, so its stale cut is dropped (one that only
continues and pauses before a move ends drops it too: only the forecast's
first figure of that move is then short, as before A.3).

**Tests.** `[keepwork]` cases, `"[sliding]~[slow]~[.]"`, ASan and TSan
on the new cases, `just regress --tier sliding`.

**Commit message.** `Sliding search: a cut move's time kept for the moves' times`

## Audit A

A fresh Opus 5.5 agent, high, given the diff and this group's text: tries
to make the cut move's time count twice or not at all (a pause, a second
pause in the same move, a switch at Continue, an older version's file),
and to break an earlier version's saved problem. For group F: tries to
delete a running search's files while its solve still writes them, to
abort another solve than the one asked, to leave a solve running whose
search is gone, and to make the list jump or lose the selection as it
refreshes. Go, no-go, or go with fixes.


**Done (2026-12-11).** Verdict go with fixes; the report was kept outside
the repo (the coordinator's scratchpad). No attempt got a running search's
files deleted (the engine's last check stopped each). Fixed: a running
search's folder listed as "Not saved, safe to delete" for its first
seconds; Abort and Delete aimed at a run by window and problem id only
(ids restart per document), now by the run's start as well; Abort and
Delete deleting a switch's Kept full search, now kept as the Solver's
Abort keeps it (the coordinator's decision, matching that Abort); a run
whose lock could not be taken naming no folder in use; the final check
before a delete failing open; a reloaded page's runs not forgotten; a
closed window's last writes not followed; the list redrawn whole every
5 s; a misleading timeout message; a stale cut time carried by an older
version (`slideCutSolveMs`); two tests that passed with the code they
test removed. The older gap it found (a delete without a rename first) is
fixed too: a deleted folder is renamed `deleting-…` before it goes.
## Group F: the running search in the Cache and Autosave Files window

The user's request (2026-12-11): "as soon as 'solve' is pressed we should
display the line in 'cache and autosave files' with a regular update to
the current file size. We shouldn't have to pause to see that cache data
in the list. Deleting it would abort the running solve."

**Today** (main at 47f6484): the window lists the folders once when it
opens, and Refresh lists them again (`web/src/renderer/shell/cache-files.ts`).
A running search's folder is named after its puzzle only once the window
links it (`web/src/renderer/solver/cache-links.ts`: at a run's end, and at
most once a minute while it runs, from `solve.searchFolders`, which names
no folder of a search that has saved nothing yet), so for a while it shows
as an unnamed search "that never saved". Deleting any search's item is
refused while a solve runs in any window (`deleteItem`,
`web/src/main/cache-files.ts`; `SOLVING` in `search-folders.ts`), because
the main process cannot tell which folders a running solve writes.

**F.1 Engine (Opus 5.5, high).** `solve.searchFolders` names the folders
of the problem's run under way from its start, before anything is saved
(the folder is known from the problem's key; a carry-on's `.making`
folder too), and marks each folder the run uses (`inUse`): its own, the
source a switch carries it on from, and its folders in an offload folder.
Its schema, a contract call, `python3 api/gen_api_md.py`, `just app-gen`,
the recordings.

**Done (2026-12-11).** `solve.searchFolders` keeps `folders` (the same
paths; the saved searches alone while nothing runs) and adds `searches`:
`[{folder, inUse, offloaded}]`, in the order of `folders`. While a run
holds the problem's search folders (decision 0035's lock: its own run, or
a copy's of the same saved-search name) every folder named is `inUse`:
the problem's saved searches (any the run may still carry on) and each
folder the run's searches told (`SlideFolderUse`, `SlideSearch::folderUse`):
a level search's own folder from the moment it begins, made yet or not;
a switch's `<into>.making` while it is made, its source and the search it
makes; the source a made search deletes; a stacking run's one folder from
its start. `offloaded` is per search folder (matched by name, as
cache-files.ts groups them): the offload folders its state names and, in
use, the one the run moves levels to (held from offloadSetup, before it
is made). Decisions: in use means "the run holds the problem's lock", so
all of a problem's folders are in use while it runs, not only the start
under search; folders that went (a narrower key given up) drop out; the
answer grows as the run goes (a fresh Solve names nothing until its first
start's search begins, moments on a sliding board): F.2 asks again while
a run goes on and shows a "Starting" line from the window's own run
state until then. A copy of the problem in another window has its own
engine: the main process combines the windows' answers. No recordings
changed (none holds solve.searchFolders). Audit A: a run whose lock
cannot be taken (a file system without flock, or on Windows a holder's
lock file closing) goes on and writes its folders, so in use now means
"the run works in the problem's search folders", its lock held or not to
be had (`SolveSession::SearchesLock::Ours`, `searchesOurs_`); tested with
a folder in the lock file's place ("names a running search whose lock
failed").

**F.2 The window (Opus 5.5, xhigh).**
- **At Solve.** The window links the problem's folders at once when its
  run starts (not a minute later), and tells the main process which of
  its runs uses which folders; the run's end tells it again. So the main
  process knows, for every window, which items running solves use.
- **The line.** A running search's item is in the list from the start,
  named after its puzzle and problem, at the top of the list; before its
  folder exists, "Starting" with no size.
- **A running search never looks idle or paused** (the user, 2026-12-11:
  "make sure it's clear for a line if it's for an actively running search
  so the user doesn't just think it's idle or paused data"). Every item
  says what state it is in, in words, and the running one stands apart at
  a glance:
  - a **Solving now** badge in the accent color, with a moving activity
    mark (the spinner the Solver's run card uses; still where the system
    asks for reduced motion, the words and color carrying it alone), and
    "in window 2" when another window runs it;
  - its size with "growing" and its last written as "now" or "5 s ago",
    which change with each update;
  - every other search item labeled too, in plain gray: **Paused**
    (Continue carries it on), **Not saved** (a crash left it), **Being
    switched**, and so on, so a line with no label never stands for "idle";
  - the details pane's title "Solving now: *puzzle*, *problem*", its first
    line "This search is running: its files are being written as it goes"
    and the move under way ("move 179, 42% expanded", from the run's
    progress);
  - its Delete button named **Abort and Delete…**, and Open named **Show
    Solve**, so neither reads as the paused search's buttons;
  - when its run ends, the badge goes at the next update and the line
    becomes the paused search (or goes, after an Abort), and the change is
    said in the window's status line ("The solve of *puzzle* paused").
  The tests check the badge, the words and the button names for each
  state, and that no item is shown without a state.
- **Its size, kept current.** While the window is open and a solve runs,
  the items running solves use are listed again every 5 seconds (only
  those folders are walked again; the rest as they were), so their size,
  "last written" and file list follow the search, D.8's half-built move
  line among them. The selection, the scroll position and the details
  shown stay where they are across these updates. A run that ends turns
  its line into the paused search or removes it (an Abort), at the next
  update.
- **Delete aborts the solve.** Delete on a running search's item asks
  first: "Deleting this search aborts the solve of *puzzle*, *problem*
  running in this window (or window 2). Its moves so far, 7 h 12 min of
  work, are lost." Buttons **Abort and Delete** and **Cancel** (the
  default). Abort and Delete asks the window that runs it to abort that
  solve (the window's Abort, without its own question), waits for the run
  to end, then deletes the item's files; a solve that will not end within
  the host's grace leaves the files and says so. Only that solve stops:
  other solves, in that window or others, go on.
- **Other items while solves run.** An item no running solve uses can be
  deleted while solves run (the refusal is narrowed to the items in use,
  which the main process now knows); a solve that starts using an item
  while its Delete is asked is checked again just before the files go.
- **Open** on a running search's item brings its window forward at the
  Solver tab instead of opening the file again.
- Stacking searches keep folders in the cache folder too and get the
  same lines; they have no half-built move.
- Tests: unit tests of the list's refresh (the in-use items walked again,
  the selection kept) and of the refusal narrowed to items in use, with
  fake folders; an e2e spec that starts a sliding solve, sees its line
  appear at once and its size grow, deletes it, and finds the solve
  aborted and its folder gone; one with two windows (the line marked "in
  window 2", Delete aborting the other window's solve).


**Done (2026-12-11).** *Built.* Each window's `CacheLinker`
(solver/cache-links.ts) tells the main process its sliding and stacking
runs at once at Solve (and a run it sees under way without having
launched it), with the folders `solve.searchFolders` names in use (their
offloaded ones too), asked again every 5 s while the run goes on, what it
does now and its time used every 2 s, and none at its end or with the
document; main keeps them by window (main/cache-runs.ts, `CacheRuns`) and
forgets a window's as it closes. A listing merges the items a run uses
into one item of the run (`withRuns`), first, newest run first, by the id
`run:<window>/<problem>` from Solve on (so the selection stays on it from
Starting to its folder's first files), titled "Sliding solve of
*puzzle*, *problem*". Every item has a state (`CacheItemState`, worded by
cache-text.ts's `STATE_WORDS`: Solving now, Paused, Being switched, Kept,
Deleted soon, Not saved, Cut short, Being deleted, Leftover, Crash
recovery); Solving now is an accent badge with a turning ring (`cf-spin`,
still under reduced motion), the row has an accent edge, its line says
"in another window · Sliding solve · 131 MB, growing · written now", the
details' title "Solving now: *puzzle*, *problem*" with the ring, the
plan's first line, a Now row ("Move 46, merging", `runDoing` from the
run's progress) and Time used. The window updates itself every 5 s while
open (`sl:cache-items-update`: main's `WalkCache` walks again only the
folders a run uses, those it used at the last listing, and new ones;
Refresh walks all), keeping the selection (`followSelection`: same id,
else the item holding most of its folders, else the same run), the
list's scroll, and the details: only the parts that changed are drawn
again (each a `data-part`), the focused button and the file list's scroll
kept. A run that ends is said in a status line under the list
(`endedNote`: "The solve of … paused: its search is kept, and Continue
carries it on", "stopped without saving", "ended"). A running item's
buttons are Show Solve (its own window: the dialog closes and the Solver
shows the problem; another: main raises that window, not in the tests'
background mode, and it shows the Solver at the problem) and Abort and
Delete…, whose question (`cacheFilesAbort`, Cancel the default) says the
moves so far, the time used and the size; main asks the run's window to
abort (`sl:cache-request`, answered by `sl:cache-aborted` after the run's
end, `Workspace.abortForCache`: no question, the end waited for), within
`STOP_GRACE_MS` (10 s, the host's grace, now exported), then lists again
and deletes every item holding one of the item's folders, the engines
asked again just before the files go; a run that does not end leaves the
files and says so. `deleteItem` refuses only items a running solve uses
(`InUse`: every engine's `searchFolders` in use and offloaded, compared
resolved), and every search while a closed window's engine still ends
(`CLOSING`); the rescue copy never. *Decisions.* "In another window", not
"in window 2": the app shows no window numbers, and Show Solve finds it.
One item per run, not one per folder group: F.1 marks all of a problem's
folders in use while it runs, so a switch's source or a saved search of
another start would otherwise show as several Solving now lines with the
same title; Abort and Delete then deletes all the run's folders, and
`abortForCache` aborts a second time when the abort kept a switch's source
paused (abortKeepsPaused), so the window keeps no paused solve whose files
are gone (Audit A changed this: the source is kept, below). The spinner is the window's own (the run card has none). A run
without files says "Starting" until its window tells what it does, then
"No files yet" (a search held in memory, which on the fifteen at the
default memory writes nothing for over 20 s). The update runs while the
window is open even with no solve (cheap: nothing is walked again), so a
solve started in another window appears. Abort and Delete of a run
whose solve ended meanwhile says so and lists what it left. *Tests.*
Unit: tests/unit/cache-runs.test.ts (12), tests/unit/renderer/cache-text.test.ts
(9), tests/unit/renderer/cache-links.test.ts (3), states, the narrowed
refusal and the kept walks in cache-files.test.ts, the validators in
app.test.ts; e2e tests/e2e/cache-running.e2e.ts (3 tests, 16 s;
`--repeat-each 5` 15 of 15 in 38 s). *Left.* D.6/D.8's half-built move
line (the details have room: a row part); the question's move count is
the last listing's (up to 5 s old); the site demo (`just site-demo`) is
stale for web/src.

Audit A (the window's side, 2026-12-11; no engine change). *Never shown
as idle (finding 1).* Main asks every engine which folders its running
solves use at each listing, after the walk, so a folder made before the
read is named (`askEngines`, `RunUse`); the folders an engine names merge
into its run's item, so a run's own folder, a later start's and a
switch's `.making` folder (F.1 names them before they are made) are never
a line apart; a run an engine names that its window has not told yet is
a Solving now line of its own (`inuse:<window>/<problem>`, its Delete…
off until its window tells it). A window asks a new run's first folders every
500 ms (up to 30 s, `FIRST_FOLDERS_MS`), and a tell that changes the runs
or their folders makes main tell every window (`sl:cache-request`
`changed`), whose open manager lists again at once, not at its 5 s
update. cache-files.ts no longer says "nothing uses it" or "deleting it
is safe" of any item: `withRuns` adds that only after every engine was
asked for that very list, and otherwise says it could not be asked and
that Delete asks again. The refusal says a running solve in a ShapeLogic
window uses it, and to pause that solve or use its Solving now line's
Abort and Delete. *The exact run (2).* A run's id carries when its window
first saw it, `run:<window>/<problem>@<since>`, `since` rising strictly
in each window; Abort and Delete of an id no longer listed is refused
("That solve is no longer running as it was listed…: nothing was aborted
or deleted"), and the abort asked of the window names `since`, which the
window checks against its own run of that problem (`sinceOf`) before it
aborts, answering `gone` otherwise (outcomes: ended, gone, running, lost,
or none within the grace). *A switch's source (3).* Decided from the
state.bin signatures cache-files.ts already reads: a search that keeps
every level beside one with a window, Kept, or Deleted soon where the
window's state names it as its source (`BTSLSV08`/`09`, flags 1 and 2 a
full source, 3 and 4 a window source, the later relaxed switch's, which
`keptBesideNewest` now lists the same way), and a paused search beside a
`.making` folder the run uses (the switch under way), are held by the
run: a line of their own right after it ("held by the solve running in
this window"), Kept while the switch is made, their Delete… off; every
other item the run uses (its window search, a cut search being switched,
`BTSLSV10`, which the engine's abort deletes too, not saved, cut short)
is part of its line. Abort and Delete asks one abort, as the Solver's
Abort (`abortForCache` no longer aborts again, nor a paused problem), then
deletes only the items holding the run's folders that are no saved search
(not paused, being switched, kept or deleted soon): what the engine's
abort keeps stays, so the source stays and the solve stays paused on it;
the question says so ("The search its switch made so far is lost. … The
search it was carried on from (900 MB) stays, and the solve stays paused
on it, as Abort in the Solver leaves it: Continue carries it on.") and so
does the note after it. A plain Delete of a held search while its run
goes on is refused (`KEPT_IN_USE`): the run's Abort goes back to it and
its new search deletes it by itself once it has made its first moves, so
deleting it under the run would leave an Abort with nothing to go back
to, or race the engine's own deletion; pause or abort the solve first.
*Fail closed (5).* The check before a delete counts as in use any engine
whose window is closing (before and after the awaits), any window asked
that is gone after them, and any engine that cannot answer (`UNANSWERED`).
*A reload (6)* forgets the window's runs (`did-start-navigation`, the
main frame), answering a waiting abort `lost`. *A closed window (7).* Its
runs are kept as ending, their lines Being paused (`pausing`, Delete…
off) and their folders walked at each update until its engine has ended,
then listed once more (`EngineStops.stop`'s `ended`); `WalkCache` also
walks again any folder that changed in the last minute (`RECENT_MS`).
*Rows in place (8).* The list is updated by id (`drawList`, `patchRow`):
a row's text and attributes change, its badge only with its state, so
selection, scroll and focus stay. *The timeout (9)* says the abort is
under way and the files are kept for now: the abort deletes the search
as it ends, and what it leaves is listed then. *The e2e (12).* The first
test proves main's own delete: an offload folder used before (turned off,
so the engine no longer knows it) holds a folder of the running search's
name, part of its line, which only main can delete, and which goes with
no `deleting-` folder left; a window open before Solve shows the line
within 2.5 s and every row Solving now from then until the search has
written its folder and 7 s more, never "safe", the row never replaced
and the focus kept; Abort and Delete of the line listed before a pause
and Continue is refused and the solve runs on; and Use Less Disk from a
full search shows the source held (Delete… off, a Delete refused),
whose Abort and Delete deletes only the search made, with one
`solve.abort`, the solve paused on the source. The source's folder is
made read-only as soon as it is saved, so the new search leaves its
deletion for later: on the fifteen each end makes a move within a second
and the source would go before the window opens, where a long search's
first moves take minutes. *Deleting (the older gap).* `deleteItem`
renames each folder of a sliding or stacking item, and its offload
folders, to `deleting-<name>-<token>` (one random token per delete) before
it removes them: the engine takes up only `slide-` names, so nothing
carries a half-deleted search on. A first rename that fails deletes
nothing and says why; a later one deletes that folder in place. A delete
cut short is listed as one item, "Sliding search of *puzzle*, *problem*
being deleted" (Being deleted), its folders gathered by token across the
cache and offload folders, and the next start's sweep deletes them.
*Tests.* Unit: cache-runs.test.ts (23), cache-files.test.ts (33: the
rename, a rename refused, a delete cut short listed and swept, the
later relaxed switch's source, the recent walk), renderer/cache-text.test.ts
(11), renderer/cache-links.test.ts (5: the quick first asks, `since`),
app.test.ts (the requests' and answers' validators); e2e
cache-running.e2e.ts (6 tests, 20 s; `--repeat-each 5` 30 of 30 in 67 s;
cache.e2e.ts, stacking.e2e.ts, sliding.e2e.ts and slide-pause.e2e.ts pass).
*Left.* The window's own `since` check is covered by its unit
(`sinceOf`) and main's by the e2e, not the two together: main refuses a
stale id first, so the window's check guards only the race of a run
ending as the request is posted.

**Commit messages.** `Engine: solve.searchFolders names a running solve's folders` (F.1), `Cache and Autosave Files: the running search from Solve on, its size kept current; Delete aborts it` (F.2).

## Group P: picking up beside the first expansion

**P.1 (Fable 5.2, high).** At resume, the level that waited for the
visited sets is handed back as `side.pending`, so it goes in as `extra`
beside the first expansion (S:2041-2054) instead of serially before it
(`restoreVisited`, S:1252-1262, 1440-1488). Where `restoreVisited` finds
several missing levels (older saves), the older ones go in first, serially
as today, and the newest beside the expansion. The visited sets after the
first move must be those of today's path, compared set for set; a pause
during that first move then cuts as any pause in an expansion does (with
group A, not after it). What it saves: the picking up of decision 0043
(mostly seconds, now and then many minutes) at every Continue, which after
SLIDE-RESUME-PAUSE-PLAN's stage 4 comes only after a user's pause. Tests:
`test_sliding_saved.cpp:3635` ("a stop while a saved search is taken
up…") and `:2917` (earlier versions' searches), the set comparison, TSan.

**Done (2026-12-11).** *What was built.* `LevelSearch::restoreVisited`
(`slide_level_search.h`) no longer merges the level an end's saved state
left out of its visited sets: it hands it back as that end's
`Side::pending`, and the loop's `extra` merges it beside the first move's
expansion, as it does every level while a search runs (`insertVisited`,
unchanged). The sets are the same set for set, since each end's levels go
in in the same order and the move's merges read the sets only after the
expansion's threads are joined, the merge among them. Where a save left
several levels out of an end's sets (a search saved by an earlier version,
whose state names no visited sets) the older ones go in at the pickup,
serially and stoppable as before, and the newest beside the move.
`SlideSearch::takeUpSerially` (for the tests, never set by the app or the
CLI) keeps the old serial path, so the tests compare the two.

*A pause in the first move* is any move's pause: nothing new was needed.
`insertVisited` hears the stop as before; cut, the level is the sets' last
set, whole, or (cut before it began) still out of them, and the next
`restoreVisited` finds which by the level's first key: no half-merged set
is taken for whole. The move is told as cut and made again.

*What the log and the progress say.* The "Carried on the saved search …
Taken up in X, of which Y for the visited sets." line keeps its words (Y
is now the reading back, and an earlier version's older levels) and, when
a level waits, goes on: "What waited to go into them goes in beside the
first move (the start end's level N, K arrangements; the goal end's …)."
Once that merge is whole the first move's end logs "What waited to go
into the visited sets of the saved search went in beside move N, in Z."
`slidePickingUp` ends before the first move, as it did, and now covers
seconds only; the merge is the move's work: `slideMove` runs from the
move's start, `cut` until the last block is taken and the merge whole, so
`lostMs` counts the merge with no change to the forecast code (a test
holds the merge and reads it), and `slidePhase` visited tells the wait
when the expansion ends first. The API's `slidePickingUp` description,
the app's note beside "Picking up the saved search…" (now only "This
usually takes only a few seconds.") and `webui-spec.md` say so. **For
stage E:** the guide's paragraph (`solver-tab.md`, "After **Continue**,
and each time the search is saved for crash recovery, … 2 to 10 minutes
or more") is not changed here and is out of date in both halves.

*Where it does not apply.* A search with a window of levels (the relaxed
puzzle's carried-on search, newest moves only, every switch) keeps no
visited sets: `restoreVisited` returns at once, as before. A search
without nested slides likewise. Offloaded levels were in the sets before
they went (0050) and are skipped, as before. Full searches in every key
width, optimized paths, parts, offload, ranked keys and one end go
through the new path, each with a test.

*Speed* (release builds, the commit before against this one, one run at a
time, the 1-minute load under 3.5 before each; Board 1 of "1 to 8 Heart"
as in stage M, `--nested-slides --optimized-paths --high-memory`, ten
threads; searched to 130 moves (7.5 min) and stopped there with the goal end's
level 63 waiting, 47.3 M arrangements whose merge runs on through the
sets' larger ones (about 0.4 G keys by its time); a fresh copy of that
folder carried on to `--slide-max-depth 131`, the whole process timed,
its stop's save with it):

| | Whole run (3 runs) | Taken up | The merge | Move 131 |
|---|---|---|---|---|
| Before | 45.2, 45.9, 44.6 s | 7.8 s (7.7 s the visited sets) | in the pickup | 29.9, 30.4, 29.3 s |
| Now | 37.9, 37.5, 37.9 s | 0.1 s | 10.0, 10.1, 10.1 s beside the move | 30.4, 30.0, 30.4 s |

So the pickup's merge is saved whole (7.3 s of 7.7 s here; by stage M's
measure 45 s at 154 moves and about 25 min at the user's depth), the
merge itself takes a third longer beside the expansion than alone (as
stage M's table has it, still well under the expansion), and the move is
0.4 s (1%) slower, within the runs' spread. `tests/bench/bench.py
--session --old-bin`: no row slower beyond noise (it runs no sliding
search).

*For groups C and D.*
- `side.pending` after `resume()` is now a state the loop must honor:
  `loop()` swaps both ends' pending levels into `extra` before the step,
  and `step` gives `extra` to pass 0's expansion only
  (`pass == 0 ? extra : …`). A resume that starts a move at pass k > 0
  (C.2) or at a watermark (D.4) must still run `extra` beside the first
  expansion it runs (or the level never reaches the sets and the move's
  merges read sets that lack it).
- D.3's "of the visited merge whether it ended (if not, `restoreVisited`
  redoes it)" needs no field: `restoreVisited` finds by the level's first
  key whether it is in, and hands it back as pending when it is not, so it
  goes in beside the rest of the checkpointed expansion.
- A stop in the first move after a Continue writes `state.bin` again,
  as any move's stop does, with the sets as they stand (the level in
  them, or still out). Without autosave, a kill with no save after that
  merge ended finds `state.bin` naming sets that were merged away and are
  gone: the window every running move has, and the one the serial pickup
  had once it ended (with autosave they are pinned until the next save).
  D.6's order of writes should keep it in mind.
- `takenUpWaits_` and the loop's `waitedMs` are only for the log line.
- The tests' helpers for D.1's harness: `test_sliding_saved.cpp`'s
  `savedSets`, `levelsInSets`, `stepped` and `checkTakenUpBeside` read a
  saved search's levels and visited sets by key, in every key width
  (byte comparisons hold only to `kSameBytesDepth` on the pause board).

*Where the plan was wrong.* Its line numbers are stale (the serial merge
was at `restoreVisited`, now about line 1528). `lostMs` needed no change.
Two more tests rested on the serial pickup and were rewritten:
`test_sliding_pause.cpp`'s "a pause while a saved search is picked up
keeps it as it was saved" (now "a pause in the first move after a
Continue, wherever the merge that waited stands") and the picked-up
section of "a pause asked for the end of the move keeps the move, in
every phase" (the merge is no longer a moment at which a pause at the
move's end is refused; a new section asks in the merge beside the first
move and is taken). `just regress --tier sliding --threads 1` takes
249 s, not the 54 s of all threads.

*Found on the way, not fixed here.* Group F's
`web/tests/unit/cache-files.test.ts` ("walks again only the folders a
running solve writes…") fails now and then, at f4d6f9d too (six runs in a
row, then none): `WalkCache` with `recentMs` 0 takes a folder for
recently changed when its files' `mtimeMs` (with fractions of a
millisecond) is past the `Date.now()` taken in the same millisecond, so
the folder not in use is walked again. Only the test's 0 shows it. And a
search from the start alone counts its last level as far as its threads
got, so two runs' `visited` differ there (seen under TSan): the new set
comparison leaves that one count out for such a search.

**Commit message.** `Sliding search: a saved search is taken up beside its first move`

## Group C: a checkpoint per part

**C.1 The state (Opus 5.5, high).** At a pause in pass k > 0 of a move
made in parts: the finished parts written out (in-memory ones to files),
and a sidecar file (D.3's format, or its first version) naming: the part
count, the next part's index, the cut keys (in the key's width: 64 to 512
bits), the parts' file names, pass 0's count, the one-way counters
(`oneWayReached`, `oneWayNew`, `edgeRepeats`), the meeting found so far
(`first`, S:2367-2369), and the identity of `cur` (its file name and
size). No checkpoint for an end's first level after a carry (the wall's
counts, `guardPartial_`).

**C.2 Resume (Opus 5.5, high, the agent of C.1).** The pass loop starts at part k with the
saved cuts; `partsFor` does not recount; the finished parts join the new
ones (`joinParts`). Tests: `test_sliding_saved.cpp:14506` ("a search
whose levels are made in parts is stopped in a pass and carried on")
extended to compare the levels with a move made at once
(`test_sliding.cpp:3843`, `:3927`), at a pause in every pass.

What it saves: up to (P − 1)/P of a move made in parts, which happens only
when the disk is short (`partsFor` gives 1 when there is room).

**Done (2026-12-11).** *What was built.* At a pause in pass k > 0 of a
move made in parts, `LevelSearch::step` hands the passes done to the
stop's save (`partsKept_`, `PartsKept`): the cuts, the next pass, the
parts in key order, the passes' counts, the count of pass 0 (taken back
off at the stop as before, put in again at Continue), the one-way
counters and `first`. Not kept for an end's first level after a carry
(`wall`), an abort, a disk stop or a write failure. `run()` writes the
state first, then the parts (live sets, so numbered before the state's
file number) and `partial.bin` (`writeSavedParts`, slide_saved.cpp;
signature `BTSLPT01`, in `tests/check-names.sh`): the problem and search
keys, the key's words, the end, its depth, `cur`'s file name, bytes and
arrangements, the passes and the next one, the counts, the meeting (in
the key's words), the cuts, the passes' sizes and each part's file name
and count; the reader checks every bound and the file's end. A save that
fails with the parts is written again without them. `state.bin` is
unchanged. `resume()` takes the sidecar up (`takeUpParts`) where it fits
the state (the same keys and width, end, depth, `cur` at its start with
the same bytes and count, rising cuts, every part whole and unnamed by
the state, no earlier version's files to convert, not at a carry's cut):
the parts are adopted (`store_.adopt`, so in the disk budget), kept from
the leftover sweep, and the sidecar is deleted once the search is
running. The loop checks them against the step it is about to take (the
end its sizes pick, the depth, the level) and the step's pass loop
starts at pass k with the saved cuts, `partsFor` not asked; `extra` (the
level that waited for the visited sets, group P) runs beside the first
pass it runs, so a resumed later pass is that first expansion. A sidecar
that does not fit is dropped (Warning in the log) and swept as a
leftover, as an older build sweeps it: the move is made again from its
first pass. `SlideSearch::partsKept`/`partsTakenUp` tell the tests.
*Switches.* `windowFromSaved` drops the sidecar and its parts
(`dropSavedParts`) before `convertToWindow` deletes the full search;
`cutForSwitch` (Free Disk) deletes every file the state does not name,
the sidecar with them; a `keepSaved` switch leaves the full search's
sidecar beside it, valid for that search. *Tests* (`[keepwork]`, five
cases in `test_sliding_saved.cpp`): the parts case extended (the sidecar
only after pass 0, taken up, the move going on from the pass); a pause in
every later pass of a 3-part move against the move made at once (levels,
visited sets, counts set for set, carried on to the same path), every
level kept and in a window; `[slow]` the same in keys of 64, 128, 192,
256 and 512 bits, one end, every level a file, loose stops and ranked
keys (6 s); the passes kept going on beside the merge of the level that
waited; the sidecar dropped (cut short, a later version, a part gone or
cut short, another level's, none) and a save that fits only without the
parts, and at a window switch. The `[pause]` cases' folder check knows
the sidecar and checks it is there after a pause in a later pass.
*Speed.* Board 1 of "1 to 8 Heart" to 94 moves in 3 parts (`--slide-parts 3`, release CLI, one solve at a time, the 1-min load under 4 before each): 5dda134 56.5, 55.7 and 55.8 s, this build 55.7, 56.1 and 55.8 s, the output the same. *Notes for group D.* D.3: the format is `BTSLPT01`, its first
version; D.3's fields (watermark, runs, visited merge) come after
the parts, as version 02, which the reader of 01 refuses (the move then
made again). The sidecar is deleted as the search is taken up, so a kill
in the resumed move loses the parts; D.3 may keep it until the move
ends. D.5: the switches' room checks (`freeDiskFirst`, `carryRoomFor`)
run before `dropSavedParts`, so they do not count the parts as freed;
`convertOlder` and a carry's cut refuse the sidecar at take-up (no test
of their own yet); a search carried on with other options than the parts' count
keeps them (the cuts are the move's, whatever `slideParts` says now).
D.6: no disk check before the passes left at resume (the parts are in
the budget through `adopt` before `setDiskBudget`); the stop's save tries
with the parts, then without. D.8: `slideMove`'s `cut` and the log's
"lost" still speak of the whole move, and `tellParts` says the disk is
tight for a resumed move as for any made in parts. *Where the plan was
off.* Its line numbers (S:, T:, the test file's) were stale; "a level cut
short is made again from its first pass" (ARCHITECTURE.md's parts rule)
was amended, not kept; the `[pause]` cases asserted that a pause left no
file the state does not name; and the state saved at a later pass's
pause is not that of a search stopped between the moves: its visited
sets already hold the level that waited (merged beside pass 0).

**Commit message.** `Sliding search: a pause keeps the finished parts of a move made in parts`

## Group D: a checkpoint inside the expansion

**D.1 The proof first (Opus 5.5, high).** A test hook in `SlideSearch`
that stops the search after N grabs of the pass under way (a member like
`failWriteAt`, never on in the app), and a harness that, for a fixture
and a list of N, pauses there, carries on, and compares every level file
(arrangement sets) and the path with an uninterrupted run. Fixtures of
every key width the tests have, from both ends with nested slides, one
end, with a window, with offload.

**D.1 done (2026-12-11).** *The hook.* `SlideSearch::stopAtGrab`
(`SlideGrabStop`: `on`, `move` by the depth it starts from as `onDepth`
tells it, `end` 0, 1 or -1 for either, `pass`, `grabs`), for the tests
only. `LevelSearch::run` makes a `StopSource` from the search's token when
it is on (decision 0009) and puts its token in `stop`, so the stop is a
user's Pause: the merge into the visited sets beside the move, the
stop's save and the halves hear it. `loop` arms it for the move and end
it names (`armGrabStop`), `step` hands the named pass's limit to
`expand`, and there the grabs of that pass are taken by a compare and
swap against the limit (`grabBelow`): the first refused below the
level's last block asks for the pause and halts. So exactly the grabs
before the stop are taken and expanded, and `nextBlock` ends at the
limit, with any number of threads (the harness counts the grabs through
`onGrab` with 1, 2, 3 and 4 threads). What is not fixed is how far the
merge into the visited sets beside the move had got, which runs on its
own thread and hears the pause as it would a user's. Off, `expand` costs
one compare a grab (`grabLimit == kNoGrabLimit`, then the old
`fetch_add`). It is spent once it stops a search (`on` off), and
`halfSearch` clears it. `grabStopped` says the blocks it let the pass
take; `blocksTakenUp` (always 0 now) is D.4's: the blocks Continue took up
instead of expanding them again. *The harness.*
`tests/unit/solve/keepwork_harness.h`: `KeepWorkHarness(TakeUpKind)` runs
the search to its end once (its path, count, levels told, and each move:
`moves()`, the end, blocks, grabs and passes, read through `onGrab` and
`moveTell`); `stopAndCarryOn(SlideGrabStop, KeepWorkRun)` stops a fresh
search there and checks the run stopped (saved at the move before, its
levels, depth and count those of the search stopped there between two
moves, the grabs expanded exactly those named), carries it on to the
move's end (every level as arrangements, the visited sets set for set
where the stop left them so, else as each end's arrangements, each set
whole levels, the count, the one-way repeats, against `between(move + 1)`,
the search stopped there in one run) and, with `KeepWorkRun::toEnd` or
for the last move, to the end (path, levels told, count and repeats of a
search from both ends, the folder gone); `KeepWorkResult` says whether it
stopped, the blocks taken, `levelCut`, `partsKept`, whether the sets were
compared set for set, and the Continue's `blocksTakenUp` and
`partsTakenUp`. `points(from, to, everyPass)` gives stops after 0, 1,
half and all but the last grab of each pass. `TakeUpKind` gained
`prepare` (a search made from another saved first: the relaxed carry);
`savedSets`, `levelsInSets`, `keyBytesOf`, `stoppedAt` and `TakeUpKind`
moved there from `test_sliding_saved.cpp`, and `wideHeartBoard` to
`sliding_test_helpers.h`. *Fixtures* (`test_sliding_keepwork.cpp`, three
quick `[keepwork][parallel]` cases and five `[slow]`): settledHeartBoard(1)
with every position a stop (levels up to 229 blocks, 29 grabs) in keys of
64, 128, 192, 256 and 512 bits, every set a file and saved as it runs,
an offload folder, three parts in every pass, a window of 3 from the first
move; settledHeartBoard(284) (up to 4 grabs from both ends, 97 from the
start alone) from both ends, with the threads 1, 2 and 4, in three parts,
from the start alone; settledHeartBoard(1) on a grid of 3 from the start
alone (loose stops); wideHeartBoard(true, 3) carried on as the relaxed
puzzle's from 10 moves (the first move after the carry, before its first
grab, and moves 15 to 18). *What today's code does.* A broad sweep (14
kinds, every move, every pass, 541 stops, each to the end; 10 min) found no
stop that gives other levels, sets, counts or path: a stop throws the
move's work away and Continue makes it again, the same. The visited sets
were set for set in about three stops of four; in the rest the merge
beside the move had stopped part way through its cascade, which leaves
other sets of the same arrangements. *For D.2 to D.6.* Call
`stopAndCarryOn` and check, after D.4, `r.blocksTakenUp == r.blocksTaken`
where the checkpoint fits (the quick threads case says where); the
harness's checks already hold for a move made from a checkpoint, and the
stop's `state.bin` is checked only for its levels, depth and count (D.3
leaves it unchanged). A search from the start alone may reach the goal
before a stop late in its last move (no stop then: `stopped` false).
Every run saves and syncs, so a stop costs about five runs; the quick
cases keep to three or four stops each. *Where the plan was off.* `onGrab`
(SLIDE-RESUME-PAUSE-PLAN) already told each grab; the hook is still
needed, as a callback that asks for a pause cannot keep the other threads
from taking grabs first. The level sizes: the boards the earlier
`[keepwork]` cases use (settledBoard(37), the heart board on a grid of 3)
have levels of one or two blocks, a single grab, so D.1 needed boards
with every position a stop.

**D.2 The watermark and the flush (Fable 5.2, xhigh).** On a halt: the
pass's watermark `min(nextBlock, blocks)`; every thread's `back` and
`oneWay` builders flushed (`finishAll` on a halt too: sorting and writing
up to `cap` a thread, about half the memory budget, seconds); in-memory
runs written to files; the counts of the blocks done (S:2107-2111) kept.
The goal check needs nothing: blocks done held no goal (a hit ends the
step, S:3797-3811). The preview sample is not kept.

**D.2 done (2026-12-11).** *What a halt keeps.* `expand` with `keepHalt`
(`step` asks for it in the first pass of any level, an end's first level
after a carry too, and in a later pass where the passes done are kept:
not in a later pass of that first level) keeps the blocks done when a
pause halts it: `Expanded::kept`, with the runs of `back` and `oneWay`,
the watermark `min(nextBlock, blocks)`, the first arrangement not
expanded (`next`) and the arrangements expanded (`keys`). An abort keeps
nothing, nor a search with no work folder, nor a flush that an abort
ends or that cannot write a run. The goal check needs nothing, as the
plan said (`e.hit` and `e.failed` return before the halt is looked at),
and the preview sample is not kept. *The watermark's proof.* In the
code: the blocks are handed out a grab at a time by one counter
(`fetch_add`, or the tests' compare and swap), so the grabs taken lie
end to end from the first block to the counter's last value; a thread
looks at the halt only before a grab, and leaves a grab it took only at
the goal or a failure, which end the step before the halt counts. So,
halted with neither, every block below the watermark is expanded whole,
once, and none from it on is touched: no grabbed range is half done.
That is counted and not taken on trust: each thread adds the blocks it
expanded whole to `blocksDone` (the count the visited wait's tell
already kept), and where it is not the watermark at the halt nothing is
kept and a Warning says so. In the tests: `LevelSearch::proveKept`
(`SlideSearch::proveBlocksKept`, `blocksProof`; set by the harness for
every stop and by the `[pause]` cases' search) expands the blocks below
the watermark again in a serial loop of its own and requires the runs
kept to hold exactly what they reach, kind for kind, their count to be
`keys`, none of them at or past `next`, and no goal among what they
reach; then it expands the rest of the level from `next` with `expand`
(as D.4 will) and the whole pass, and requires the runs kept with the
rest's to be the whole pass's, kind for kind, and the counts to add up
to the level's; and the same of a copy of the level cut into other
blocks, `next` inside a block. Eleven mutations were each caught by the
quick cases (a thread leaving a grab at the halt, with the count's guard
and without; the watermark a grab high, with and without; `next` a block
early; the flush skipped; the one-way builders not flushed; the unsorted
keys dropped; the count off by one; the block taken up not trimmed;
`blockFrom` off by one). *By arrangement, not by block.* A block's
number cannot be handed on: a level held in memory is cut into other
blocks when the stop's save writes its file (`SetStore::toFile` fills
every block; a level joined from the parts of its merge has short ones,
and how many depends on the threads), so the same number names other
arrangements afterwards. The harness found it at once (2,961
arrangements expanded where the first 24 blocks of the saved file hold
3,072). So what is handed on is `next`, and `expand` can take a level up
at an arrangement (`ExpandFrom`, `blockFrom`: it begins in the block
that holds it and expands only the arrangements from it on), wherever
the blocks are cut. D.3 stores `next` in the key's words, as C stores
its cuts, never the block's number. *The flush.* `keepPieces`, once the
pool has joined: each builder that holds anything (`RunBuilder::held`)
writes its pieces as one run, a file at once (`RunBuilder::keep`: a set
made in memory would be written again by the save, on one thread), on
the pool's threads, a builder each. The earlier runs still in memory are
written by `saveState`'s loop over the live sets, which now visits what
is kept and pins it. An abort ends the flush (looked for every 64 K keys
of a run; the token is only read, decision 0004): nothing is kept and
nothing marked failed. A run that cannot be written loses only what was
to be kept: the failure is taken back (`SetStore::forgive`) and the
pause saves as it did before. *The struct.* C's `PartsKept` is
`LevelKept` now (`levelKept_`), with `blocks` (`BlocksKept`: the
watermark, the level's blocks, `next`, `keys`, the runs of each kind,
the flush's bytes and time) beside C's passes; a level made at once is
one pass with no cuts and no parts. `counted` is the first pass's count
as far as it went. No field for the merge into the visited sets:
`restoreVisited` finds by itself whether the level that waited is in
them (group P), so a pause in the visited wait keeps the whole expansion
(the watermark the level's blocks, no `next`). The stop's save (`run`)
calls `saveBlocks` once `state.bin` is written: it tells
`SlideSearch::blocksKept` (`SlideBlocksKept`: end, depth, pass, passes,
blocks of how many, `keys`, `next` in words, each kind's runs, files,
keys and bytes, the flush's bytes and time) and `onBlocksKept` (the
tests read the files there), writes a Debug line, and lets go of the
runs, whose files go as the save unpins them: the folder holds exactly
what it held before D.2, and Continue makes the move again. D.3 writes
the sidecar there instead. *Progress, for D.7.* `SlideStopProgress`
gained `flushing`, `flushDoneBytes` and `flushTotalBytes`: bytes of keys
as the threads hold them, the total exact before the first write (which
is why the flush comes after the join), added to as the runs are
written; the save's own `doneBytes` and `totalBytes` follow as before.
The session clears `flushing` with `saving`; nothing reads it yet
(`SolveProgress` and the API are D.7's and D.8's). A "drop this move"
would poll in `RunBuilder::write` where the abort is looked for. *The
flush's time.* Board 1 of "1 to 8 Heart", the full search as stage M ran
it (`--high-memory`: 17.2 GB, ten threads, a builder's `cap` 781 MB;
release CLI), paused at once (two Ctrl-Cs) inside a move, beside the
build before (909116c2) pausing a clone of the same saved search at the
same point. 15 s into move 131 (a level of 62 M arrangements, 264,208 of
its 484,325 blocks done) the threads held 697 MB of keys, written as 20
runs of 212 MB in 0.6 s; from the first Ctrl-C to the exit 7.3 s, the
build before 6.7 s. 30 s into move 141 (122 M, 564,704 of 950,327
blocks) 1.61 GB of keys, 20 runs of 474 MB in 1.3 s; 5.3 s against 4.0
s. So about 1.2 GB of keys a second on ten threads, the files about 30%
of the keys' bytes, and the pause longer by the flush alone: the save
took the same time in both builds (6.0 and 6.1 s, 3.5 and 3.5 s), no run
of the pass being in memory for it to write (no builder had reached its
`cap`, as stage M found: they held 35 and 80 MB each). At the very most
each of ten threads' twenty builders is a piece short of its `cap`, 15.6
GB of keys: about 13 s at this rate, which is reckoned, not measured.
*Speed* of a search never paused, one solve at a time. Board 1 to 108
moves, each run begun with the 1-minute load under 4, in the order
before, this, this, before: 909116c2 89 and 88 s, this build 87 and 87 s
(the levels' own times 81.5 and 80.2 s against 79.2 and 79.7 s), the
output the same. To 112 moves back to back (this, before, before, this):
139 and 152 s against 153 and 154 s. The regression suite's sliding
tier: slide_fuzz_03 twelve times each in turn, 3.83 s against 3.85 s in
the mean. (The whole tier run once each, before then this, twice,
drifted up with every run, 53.1, 56.3, 61.3, 63.5 s: the machine has no
fan and had just run the sanitizer suites; taken in turn the difference
goes.) `tests/bench/bench.py --session --old-bin` (the assembly solvers,
whose object code is byte for byte the same in both builds): the same
counts in every row, the rows of 0.06 s and under 0.95 to 1.06, the
pentominoes on ten threads 0.99; on one thread 1.03 (0.87 against 0.89
s, the best of 3) and 1.04 (of 9), then 1.02 and 1.00 (of 15) and 1.00
with the two builds swapped, and twenty solves each in turn 0.894
against 0.902 s in the mean: noise of a percent or two, not a change.
*Tests.* The harness (`keepwork_harness.h`) checks every stop of every
`[keepwork]` case for what the pause kept (`stopRun`: the pass, the
blocks, `keys` against the level's saved file by `next`, the runs' files
in the search's folder while the save holds them, the flush told to its
end, the level search's proof, the runs gone and no file unnamed
afterwards), `stopOnly` stops without carrying on, and `KeepWorkRun`
gained `arm` and `keeps`. `test_sliding_keepwork.cpp`: three quick cases
more (a move stopped with one to four threads and the stops compared
with each other, by the arrangements they expanded: a stop that expanded
more kept everything the other kept, two that expanded as many the same;
what keeps nothing: an abort, no work folder, a run that cannot be
written, which is saved and carried on to the search never stopped;
`RunBuilder::keep` whole, told, aborted and failed) and three `[slow]`
sweeps (every grab of the small board's last two moves with each thread
count and of the heart board's last two; keys of 64 to 512 bits; three
parts in every pass, a window, an offload folder, from the start alone).
The `[pause]` cases' search proves what it keeps too, and three of them
say what is kept (a user's pause at the first grab, beside the merge,
and in the visited wait: the whole expansion). *Checks* (each told with
its time from docs/TEST-SUITES.md first): `just build` and `just build
release`; `just test` three times, 31 of 31 each, 184, 188 and 188 s
(162 s there; 224 s once more on the last source, beside the user's own
programs); the sliding quick filter in 8 shards, 376 cases, 111 s;
`[keepwork]`, 34 cases, 287 s in one process; every `[slow]` sliding
case (57 ctest tests side by side, 251 s); `[pause]`, 46 cases, 64 s;
ASan on `[keepwork]` (the quick ones 29 s, the eight `[slow]` ones side
by side 274 s) and `[pause]` (290 s beside them); TSan on the thirteen
`[keepwork][parallel]` cases (193 s side by side) and
`[pause][parallel]` (30 cases, 233 s beside them), no race, all four on
the last source (once before its last small change too); `ctest
--preset dev -R "^(contract|cli|api-docs)"`, 3 of 3, 51 s; `just regress
--tier sliding`, 25 of 25 in 55 s, and with `--threads 1`, 34 of 34 in
260 s; `just check-names`; `just check` on the ten changed sources,
clean, 215 s. *Where the plan was off.* The watermark as a block number
(above). `finishAll` on a halt would make the last runs in memory, to be
written again by the save on one thread: the flush writes files.
"In-memory runs written to files" had nothing to write at these sizes:
every run at the halts measured was the flush's own. The line numbers
(S:2107, S:3797) are from before groups P and C. *For D.3 to D.7 and
Audit D.* D.3: the sidecar's next version holds `next` as key words,
`keys`, the runs' names and counts of each kind, and the cuts even for a
halt in the first pass (`LevelKept::cuts`; a level made at once has
none); `saveBlocks` is where it is written, and where `levelKept_` is
dropped today for a halt in the first pass; the runs are live sets, so
`saveState` has numbered the state's files after them. D.4: `expand`'s
`from` is the take-up (with `none` for a level expanded whole, whose
`expanded()` and `tookLast()` tells it then never gives); the kept runs
go into `e.runs` and `e.oneWay`, `keys` back into the count
(`LevelKept::counted` is the same number for a halt in the first pass);
a second pause in the pass taken up, before any grab, leaves `next`
inside a block, which `proveKept`'s first check takes for wrong today;
`extra` must still run beside the first expansion (group P's note); an
end's first level after a carry (`wall`) is kept in its first pass, and
`step` asserts no wall where it takes `levelKept_` up; a half of a path
is a level search like any, and its pause keeps as any does (only the
tests' hooks are cleared for it, `halfSearch`). D.6: the kept runs are
in `store_.used()` at the stop, so in `diskBytes`; a save that fits only
without them is written without (C's fallback, its Debug line now says
"the work kept"); `forgive` is the only place a failed write is taken
back, and only the flush's own. D.7: the flush is over before the save
begins, so the two progress pairs follow each other. Audit D: a kill
during the flush leaves run files the state does not name (leftovers,
swept at the next take-up as any are); the proof is only as wide as the
boards (levels of up to 572 blocks).

**D.3 The sidecar (Fable 5.2, high).** `partial.bin` beside `state.bin`
in the search's folder, with its own signature (open point 4): the end
expanded, the pass index and cuts (as C.1), the watermark, the run files
of `back` and `oneWay`, the counts, the identity of `cur`, and of the
visited merge whether it ended (if not, `restoreVisited` redoes it).
`state.bin` is unchanged, so every reader of it is too; written after the
runs are synced, before the stop's `state.bin`. The leftover sweep at
resume (S:1210-1245) keeps the files the sidecar names. An older build
sweeps the sidecar and its runs and expands the move again (rule 3).
`tests/check-names.sh` gains the signature.

**D.3 done (2026-12-11).** *What was built.* The stop's save no longer
lets go of what D.2 hands it: `saveBlocks` tells the blocks done and
leaves their runs, and `saveKept` (C's `saveParts`) writes `partial.bin`
naming them, as version 02 (`BTSLPT02`, in `tests/check-names.sh`;
`SavedParts` gained `otherDepth` and `blocks`, a `SavedBlocks`).
`writeSavedParts` writes version 02 only; `readSavedParts` reads both
(`BTSLPT01` as group C wrote it). *The file.* The signature; the
problem's and the search's keys; the key's words (1 to 8); the end
expanded; its depth; the passes (1 for a level made at once) and the
pass the pause came in (0 for the first, which version 01 could not
say); the level expanded (`cur`: its file's name, bytes and
arrangements); the first pass's count, the one-way counts, the edge
repeats; the meeting found so far; the cuts in the key's words (as C,
now for a halt in the first pass too); the sizes of the passes done;
their parts by name and count. Then what version 02 adds: the other
end's depth (so the sidecar is of one state: both ends where they
stood); a flag, and with it the blocks done of the pass halted: blocks
done and of (told, never used to find anything), the arrangements
expanded (`keys`), the first arrangement not expanded in the key's words
(`next`; none where every block was done, the pause in the visited
wait), the runs of each kind (`back`, `oneWay`) by name and count, the
flush's bytes; and last a checksum (FNV-1a, 64 bits) of every byte
before it. The reader takes the file whole, checks the sum first, then
every count against its bounds, the flags, and the exact end; a sidecar
with no pass done and no blocks, or a part with no pass done, is refused.
*The write order* is the files, the state, the sidecar: C's order, not
the plan's "before the stop's `state.bin`". Each run is synced as it is
finished (the flush, and the save's loop over the live sets), the state
is replaced by rename with a full sync, and the sidecar is written
beside (`partial.bin.tmp`), synced and renamed. So a sidecar is only
ever beside the state it is of; written first it would lie, for the
length of the state's write (6 s on Board 1), beside the state of
before, whose `cur` may be the same file. A run killed before the state
is replaced leaves the state of before with files it does not name;
between the state and the sidecar, the new state with the same; both are
leftovers to any build, and the move is made again. A sidecar cut short
is never in place. The take-up does not rest on the order alone: the
sidecar must be of the state's level (the end's depth, `cur`'s name,
bytes and count, at its start), of the other end's depth, in this
search's keys, and whole by its sum; a stop's save that keeps nothing
removes a sidecar it finds, and a search taken up deletes its sidecar
(C's rule: a sidecar on the disk is beside the state of a search that is
not running). *The take-up until D.4* (`takeUpKept`, C's `takeUpParts`).
A version 02 sidecar is read and checked whole, its blocks too: `keys`
no more than the level, `next` there exactly when arrangements are left,
an arrangement of the level (found by the level's index and one block
read) and as far into it as `keys` can lie (a bound, a block holding 1
to `kBlockKeys`), the first pass's count `keys` (or the level's, for a
later pass), every run a file of the store's naming that the state does
not name, named once, whole, of as many arrangements as said, not empty.
Then the blocks are let go, with a Debug line ("is not taken up yet: the
pass is expanded again from its first block"): of a halt in the first
pass the sidecar and its runs go whole (the runs as their sets are let
go, the sidecar by the sweep); of a halt in a later pass C's parts are
taken up as before, the sidecar first written again without the blocks,
so that it never names a file that is gone. Anything that does not fit
is dropped whole with a Warning that says why (C's line was an Info),
and swept with every file it named. D.1's harness passes with
its checks as they were (`blocksTakenUp` 0), and now reads every stop's
sidecar and checks it and the runs it names against what the pause
handed over. *An older build.* Group C's reader (fb9621fc and before on
this branch) compares the signature first, finds another, warns, keeps
nothing and sweeps the sidecar, the runs and the parts as leftovers; a
build from before this branch (47f6484) knows no sidecar, and its sweep
deletes every file `state.bin` does not name. Either way the search is
left at its last whole move and makes the move again. Proved three ways:
by the old code read (the sweep's condition is "not `state.bin`, not a
file the state names" in both), by a test that does the old sweep by
hand and carries the search on to the levels of one never stopped, and
by the two old release CLIs carrying on a Board 1 folder this build
paused in move 131 (156 files: a sidecar of 634 bytes and 20 runs, 190
MB): fb9621fc says the sidecar is not taken up, each removes 21 files
that `state.bin` does not name, and both make the move to the level of
the search never paused and of this build carrying the same folder on
(71,135,372 arrangements, 862,067,621 visited, every file of the four
folders of one size). *Tests* (`[keepwork]`, eight cases more, two of
them `[slow]`; `test_sliding_keepwork.cpp`). The file written and read
back in keys of 64 to 512 bits against a layout written by hand, byte
for byte; cut short at every length, every byte changed, a byte more, a
later version, fields no sidecar can hold; version 01 read. A sidecar
that cannot be taken up, nineteen ways (unread, a run missing, short,
of other arrangements, named twice, a file of the state's, a file
outside the folder, another level, another other-end depth, the other
end, another search, a `next` that is not the level's, counts that do
not fit, the sidecar gone), each carried on to the levels of the search
never stopped with the Warning it should give and no file left unnamed.
The leftover sweep with strangers in the folder: exactly the named files
stay. A run killed at each of seven points of the save (after the flush,
before the state, between the state and the sidecar, with the sidecar's
temporary file empty, half and whole, after the sidecar), from copies of
the folder made at each step (`SlideSearch::onKeptSave`), for a level
made at once and one in parts: each carries on to the same levels. The
older build's sweep; a sidecar of version 01 beside this build's runs
taken up at its pass; a switch to a window of levels dropping the
sidecar and its runs. `test_sliding_pause.cpp` and
`test_sliding_saved.cpp` follow (a paused folder now holds the sidecar
and its runs). *Checks* (each told with its time from
docs/TEST-SUITES.md first): `just build` and `just build release`; `just
test` three times, 31 of 31 each, 194, 198 and 203 s, and once more on
the last source, 195 s (a run before them,
under a load of 130 from the user's own programs, failed one case that
is not this plan's: "a carried-on search on a full disk moves its
window's levels and never its wall", `test_sliding_saved.cpp`, whose
count of levels moved changes with the load, 8 alone, 10 to 12 with 24
copies side by side, none of those failing); the sliding quick filter in
8 shards, 382 cases, 109 s; `[keepwork]`, 42 cases, 171 s in three
shards; every `[slow]` sliding case, 59 of 59 one after another, 957 s;
`[pause]`, 46 cases, 63 s; ASan on `[keepwork]` (the quick ones 49 s,
the fifteen `[slow]` ones side by side 300 s) and `[pause]` (157 s);
TSan on the 36 `[keepwork][parallel]` cases (220 s side by side) and the
30 `[pause][parallel]` ones (56 s), no race; `ctest --preset dev -R
"^(contract|cli|api-docs)"`, 3 of 3, 49 s; `just regress --tier
sliding`, 25 of 25, 52 s; `just check-names`; `just check` on the ten
changed sources, 196 s, three findings in the new tests, fixed, and the
file clean since (the cases they touch run again in all three builds). *Speed*, Board 1 of "1 to 8 Heart" as stage M ran it (`--high-memory`,
release CLI), against fb9621fc built in a scratch folder, one solve at a
time, each begun with the 1-minute load under 4. The stop: clones of one
search saved at 130 moves, carried on and paused at once (two Ctrl-Cs)
15 s into move 131, in the order this, before, before, this: from the
first Ctrl-C to the exit 8.1 and 7.9 s, the build before 8.2 and 8.5 s
(the save itself 6.4 and 6.2 s against 6.3 and 6.6 s; 236 to 255
thousand of the level's 484,325 blocks done, 20 runs of 190 to 205 MB
written from 620 to 670 MB of keys in 0.6 to 0.8 s). So keeping the runs
and writing the sidecar costs the pause nothing that shows; the flush is
D.2's. A search never paused, to 108 moves (before, this, this, before):
83.5 and 79.1 s against 79.3 and 79.2 s, the output the same but for its
time. *Where the plan was off.* The write order
(above). "Of the visited merge whether it ended" is no field:
`restoreVisited` finds it by the level's first key (group P's note). The
watermark is no block number to go on from (D.2's note): `next` is. The
sidecar holds one thing the plan does not list, the other end's depth,
and a checksum. *For D.4 to D.7 and Audit D.* D.4: take out the "until
D.4" block of `takeUpKept` (the blocks then go into `LevelKept::blocks`
as it already builds them, their runs adopted and kept from the sweep by
the loop below it), and the interim checks of the tests (the harness's
"is not taken up yet" line, the sweep case's counts of files removed,
`blocksTakenUp == 0` in the kill case); `step` must take
`levelKept_->blocks` up, and `atCut` is allowed only for a halt in the
first pass; `counted` and `keys` must stay the level's totals across a
second pause in the same pass (the reader requires `counted == keys` in
the first pass); the rank check of `next` is a bound, the proof is
`proveKept`'s; the sidecar is deleted when the search is taken up, so a
kill in the resumed move loses the kept work, as C's parts. D.5:
`dropSavedParts` deletes the runs the sidecar names, but of a sidecar it
cannot read it knows no names: those runs wait for the next take-up's
sweep; a switch that keeps the saved search (`keepSaved`) keeps sidecar
and runs. D.6: the kept runs take disk while the search is paused (212
and 474 MB at the two Board 1 pauses), in `diskBytes` at the stop and
adopted at the take-up; the take-up's rewrite of the sidecar needs a few
kilobytes. D.7: the sidecar's write comes after the save's own progress
has ended (one small file, synced). Audit D: the kill images cover the
stop's save, not the take-up (a kill between the interim rewrite and the
runs' deletion leaves leftovers, by reading only); group P's kill window
(a state naming sets gone, with no autosave) is as it was; the tests'
boards give runs of a few kilobytes.

**D.4 Resume from it (Fable 5.2, xhigh).** At resume with a sidecar that
fits (`cur` the same file, the same options and storage): expand blocks
`[watermark, blocks)` of the saved pass, put the saved runs into the
pass's runs (`e.runs`, `e.oneWay`) before its merges, the counts added.
With parts, as C.2 from the saved pass.

**D.4 done (2026-12-11).** *What was built.* A search taken up with a
sidecar that fits goes on from it. `takeUpKept` keeps the blocks it
checked (`LevelKept::blocks`, their runs adopted and kept from the
sweep; D.3's interim block is gone), and `step` takes them: the pass the
pause halted is expanded from the first arrangement not expanded
(`ExpandFrom`: in the block that holds it, from that arrangement on, so
it does not matter where the level's blocks are cut now), the runs kept
are put before the pass's own for its merges (`e.runs`, `e.oneWay`), and
the arrangements before it are counted once (the loop adds
`LevelKept::counted`, of the first pass; a later pass counts nothing).
The goal is looked for in the rest alone (a move to the goal ends a
step, so no block a pause kept held one). With parts the move goes on in
the pass and the cuts kept, as C. Group P's `extra`, the level that
waited for the visited sets, runs beside that expansion, also where
nothing is left to expand. *By arrangement, not by block.* The plan's
"expand blocks `[watermark, blocks)`" is not what is built: a level in
memory is cut into other blocks as the stop's save writes it, and a
level joined of parts has short blocks where its parts end, so `next`
lies inside a block after a save. The watermark is told and never used
to find anything. *The sidecar's lifetime: kept.* The take-up no longer
deletes it. It stays on the disk, with every file it names as written
(the level kept holds their sets, and the sweep leaves them), until the
expansion of the pass that goes on has ended, and is taken away then,
the folder synced, before any merge can take a run (`forgetSidecar`,
`removeSavedParts`). A run killed before that leaves the folder as the
pause left it, and the next takes the same work up; one killed after it
leaves the runs as leftovers, and the move is made again. A pause in the
same pass again never removes it: the stop's save replaces it by rename.
A stop that comes before the move goes on, a save that keeps the search
as it was found (a stop while the visited sets are read), and a save
that cannot be written with the kept work are each as they were. This is
simple because D.3's rule already holds for every state of the folder: a
sidecar is only ever beside the state it is of, naming files that are
whole. *A second pause in the same pass.* What it keeps is what was
taken up and what its run expanded: `keys` and the runs add up,
`counted` is `keys` in the first pass, and `next` is where this run came
to (or where it was taken up, when the pause comes before a grab).
`proveKept` checks it by arrangement now, whole blocks before the
watermark and the arrangements before `next` in its block, against the
runs of all the pauses together, and the rest expanded afresh against a
pass never stopped; it is still a full proof. A second pause whose last
runs cannot be written keeps what was taken up, as it was. *An end's
first level after a carry* goes on from the blocks of its first pass,
the assert relaxed to that: the wall is only looked in by the pass's
merges, which are all still to come, and no pass done is kept of such a
level (C), so nothing of the wall is behind what was kept. *Every block
done.* A pause as the last blocks of an earlier pass are expanded keeps
the whole pass with no `next`; the run that takes it up expands nothing
and goes to the merges. *The tests' hooks and what is told.*
`SlideSearch::blocksTakenUp` is true now, with `keysTakenUp` (the
arrangements taken up) and `takenUpRest` (those the pass expanded itself
after them): together the level's, which is how "taken up, not redone"
is measured, beside an independent bound on the grabs the run takes.
`stopAtGrab.grabs` counts the grabs of this run for a pass that goes on
(0 stops it before it expands anything). `onKeptTakeUp` tells the three
steps of the take-up (taken up, expanded, the sidecar gone) for the kill
images. The move's count in `SlideMoveTell` goes on where it was
(`tookUp`, `State::takenUp`), and the estimate takes its rate from the
arrangements this run expanded alone (`SlideMoveNow::takenUp`,
`slideMoveEstimate`), a whole pass reckoned from the rest; a move that
took work up records no split of its own. The log says, at Info, "The
goal end's level 66 goes on where the pause left its expansion: K of its
N arrangements were expanded before it, and what they reached is kept (R
files)." *Tests* (`[keepwork]`; D.1's harness and
`test_sliding_keepwork.cpp`). The harness now proves the take-up of
every stop it makes (`checkTakenUp`: the blocks, passes and arrangements
the sidecar names are taken up, the pass expands the rest and no other,
in no more grabs than the blocks left need), with one to four threads on
the stop and on the carry-on in every pairing, and pauses every third
stop with four grabs to spare a second and a third time before it
carries on (`KeepWorkRun::again`, `stopAgainIn`; after a stop that had
expanded nothing of a first pass, which saves nothing, that is a pause
in a pass a run that carries the search on makes from its first block);
`r.blocksTakenUp == r.blocksTaken` is checked where D.1's comment said.
D.3's interim checks are gone (the "is not taken up yet" line, the
sweep's counts, the kill case's `blocksTakenUp == 0`). New cases: a move
paused three times in one pass (in memory, in files, and in a later pass
of a level in parts, where `next` lies inside a block), a stop before
the move goes on, a second pause that cannot write its runs, a pass
halted with every block done, a run killed in the move that goes on
(images at each step of the take-up and of a second pause's save, each
carried on to the levels of the search never stopped, the work taken up
where the sidecar still stood), and each end's first level after a
carry. *Mutations.* Twenty changes, each built and run against the
cases, each failing them: the kept runs, the one-way runs, or one run
alone not given to the merges; the pass made again from its first block;
the block of `next` expanded whole, skipped, or `next` itself skipped;
the count not added; the level that waited not merged beside the pass; a
second pause's arrangements or runs not added up; the sidecar deleted at
the take-up, or never; and D.5's (below). *Speed*, Board 1 of "1 to 8
Heart" as stage M ran it (`--high-memory`, release CLI), against
f95ddb9a built in a scratch folder, one solve at a time, each begun with
the 1-minute load under 4. The headline: clones of one search saved at
130 moves, carried on and paused at once (two Ctrl-Cs) inside move 131,
the start end's level 66 of 61,993,572 arrangements, and clones of each
paused folder carried on to the end of that move by this build and by
the one before, which makes the move again. Paused 15 s in (35,687,424
arrangements expanded, 58 in 100; 20 runs, 224 MB kept; the stop 8.0 s):
this build 15.1 s (the level 13.4 s), then the one before 31.3 s (29.5
s). Paused 25 s in (55,631,872 expanded, 90 in 100; 20 runs, 360 MB; the
stop 8.2 s), the build before first: 32.2 s (30.5 s) against 6.5 s (4.8
s). The level each comes to is the one the search never paused comes to
from the same clone (71,135,372 arrangements, one-way 1,244,510 reached
and 293,861 new, 862,067,621 visited in all; 46.8 s there: the level
31.0 s, and 15.6 s to save the visited sets with the level that waited
merged in, which the paused runs had behind them), and so is the move
after it, from the search that went on and from the one never paused
(71,364,588 arrangements, one-way 1,649,953, 924,152,986 visited; 32.1
and 32.0 s). A search never paused, to 108 moves (before, this, this,
before): 81.3 and 79.1 s against 79.6 and 79.0 s, the output the same
but for its time.

**D.5 When it is dropped (Fable 5.2, xhigh, the agent of D.4).** The sidecar and its runs
are deleted, and the move expanded again, at any switch or conversion at
resume (relaxed carry, window or newest moves only, Free Disk's cut,
ranked rewrite, `convertOlder`), a `cur` that is not the same, a sidecar
that does not read, and a search carried on with other options. Each a
test.

**D.5 done (2026-12-11).** *The rule.* What a pause kept of a move is of one
level of one search, as its files stood: the sidecar is taken up only by
the search it names, for the level the state names, and anything that
makes another search of the saved one, or changes its files first, drops
it (the sidecar first, then the files it names) and makes the move again.
Each case has a test (`[keepwork]`, `test_sliding_keepwork.cpp`):
- *A switch at Continue* (`windowFromSaved` and every caller: a window of
  levels linked, copied, or written again in ranked keys; the relaxed
  carry from the board's own search, from one in ranked keys in one pass,
  and from one with a window, the later relaxed switch). `convertToWindow`
  drops the sidecar and its runs itself now (`dropSavedParts`), after the
  plan and the room check and before it writes its first file, where the
  search made will delete the saved one. Each switch is compared with the
  same switch from the search stopped before the move: the same path,
  levels, count and one-way repeats, the sidecar and runs gone as the
  search made takes its first blocks, the saved search's state files
  there.
- *A switch asked to keep the saved search* (`keepSaved`) leaves the
  sidecar and its runs beside it: nothing in that folder changes (the
  sidecar byte for byte, the state's files, no file unnamed), and the
  saved search carried on as itself goes on from the arrangement the
  pause left it at, to the path and count of the same search never
  stopped. Checked for the linked window, the relaxed carry and the later
  relaxed switch.
- *A switch refused for room* changes nothing: the sidecar is still
  there, and the saved search goes on from it.
- *Free Disk and Continue.* Its cut deletes the sidecar and the runs with
  the files the switch never reads (they are no files the cut state
  names: `cutFilesOf`), and a cut state is carried on by the switch
  alone, so a run killed between the cut state and the deletion leaves a
  sidecar nothing takes up.
- *The room checks* (C's note). `freeDiskFirst`, `planCarry` (the advice)
  and the carries' own check (`LevelRecode::room`, `carryRoomFor`) now
  count the bytes the drop frees (`savedPartsBytes`: the sidecar and the
  files it names that have no other name) as free, where the switch drops
  them: so the smallest disk a switch has room on beside the saved
  search, and the smallest it goes on on with the cut, are those of the
  same folder without the half-built move, to the byte (tested by the
  advice and by the switch itself), and the cut's "frees" is more by
  those bytes. C's note was half right: `freeDiskFirst` ran before the
  drop, but the carries' room check ran after it; both now run before,
  and count.
- *`convertOlder`.* A saved search with files an earlier version wrote
  takes nothing up (`takeUpKept`: told, swept), then writes them again.
- *A carry's cut.* Passes done are never kept of an end's first level
  after a carry (D.4 keeps the blocks of its first pass), and a sidecar
  that says one was done there is refused whatever else it holds.
- *A `cur` that is not the same* (the level's file written again in other
  bytes), *a sidecar that does not read* (cut short, empty, a byte
  changed, a later version) and every other way it can fail to fit: D.3's
  cases, which now also prove that nothing is taken up.
- *Other options.* The ones that name the same search go on from what was
  kept: another `--slide-parts` (the cuts kept are the move's, and the
  level is the same whatever its passes: a move begun in three parts goes
  on in its three, one begun at once stays in one pass), every level a
  file or in memory, an offload folder, another compression, and a search
  asked to go from the start alone whose saved search has a goal end. The
  ones that name another search (the key's width, packing, ranked keys, a
  window, the relaxed puzzle) never reach the sidecar: the run makes or
  carries on its own search in its own folder, and the paused one is left
  as it was; a sidecar that says it is in keys of another width is
  another search's.
- *An older build*: D.3's case (the sweep, the search whole, the move
  made again).

*Checks* (D.4 and D.5 together). `just build`, `just build release`;
`just test` three times back to back, 31 of 31 each, 244, 255 and 253 s
(194 to 203 s after D.3: these three came straight after an hour of
builds and suites on a machine with no fan, and a fourth, begun once it
had rested, took 190 s); the sliding quick filter in 8 shards, 391
cases, 149 s; `[keepwork]`, 59 cases, 239 s in three shards; every
`[slow]` sliding case side by side (`ctest --preset dev -R "^slow:
sliding" -j 10`), 67 of 67, 298 s; `[pause]`, 47 cases, 63 s; ASan on
`[keepwork]` (the 36 quick ones 63 s, the 23 `[slow]` ones in four
shards 408 s), on `[pause]` (156 s) and on the cases touched in other
files (14 cases, 6 s); TSan on the 52 `[keepwork][parallel]` cases (409
s in four shards) and the 30 `[pause][parallel]` ones (146 s), no race;
`ctest --preset dev -R "^(contract|cli|api-docs)"`, 3 of 3, 57 s; `just
regress --tier sliding`, 25 of 25, 54 s, and with `--threads 1`, 34 of
34, 259 s; `just check-names`; `just check` on the fourteen sources the
change touches, 194 s, no finding. On the way there: the first `just
test` failed one case that read the first line a carried-on run logs (it
is the take-up's line now, where work is taken up: the case reads the
line after it); three of the harness's sweeps failed where a stop that
had expanded nothing was paused again (nothing is taken up there, which
the harness now knows) and in the last move of a search from the start
alone (no pause again there); and the scratch mutation runner had put a
source back with its old time, so the dev build kept one mutated object
(a switch that keeps the saved search dropped the sidecar) until the
file was touched: every check above is of the build made after that, the
sources checked against all twenty mutations' text, and the three
mutations of that file run again alone. No flaky case was seen. *Where
the plan was off.* (1) D.4's "expand blocks `[watermark, blocks)`": the
handover is by arrangement (above). (2) D.4's "the same options and
storage": only what names the search must be the same, and that is the
folder's name; parts, storage, compression and an offload folder may all
differ (D.5's list). (3) D.3 deleted the sidecar at the take-up; D.4
keeps it until the expansion ends. (4) D.5's "deleted at any switch": a
switch that keeps the saved search (`keepSaved`) keeps the sidecar with
it, for that search, and a switch refused changes nothing. (5) D.5's "a
search carried on with other options" is dropped: such options either
name the same search, and then what was kept is sound and is used, or
another, which never reads the sidecar. (6) C's note on the room checks
was half right (above). *For D.6 to D.8 and Audit D.* D.6: a stop for
the disk drops what was taken up, the sidecar and its runs, whether it
ends the run before the move has gone on (`run`: only a pause's stop
keeps `levelKept_`) or inside it (`step`: a pass that fails forgets the
sidecar and lets the runs go), and the move is made again; a pause in
either place keeps it. A switch that is stopped or fails while it writes
has already dropped the sidecar (it drops before its first write), so
the saved search it leaves makes the move again. The budget counts the
kept runs as the store's files from the take-up on (`store_.adopt`).
D.8: the CLI's and the session's words at a pause still say the move is
searched again, and `lostMs` is still the whole move's time;
`SlideMoveTell` now knows what was taken up (`tookUp`), and the estimate
is right for a move that went on. A run that takes work up says so at
Info before its "Carried on the saved search" line (one case that read
the first line was changed; and the session's case of a cut move's time
now pauses in a move with blocks to spare, the run after it expanding
only the rest). Audit D: the mutations are in the scratch runner's table
(twenty, listed above); a pause that had expanded nothing of a first
pass saves no sidecar, by D.3's rule, and a pause that comes as a move
reaches the goal keeps nothing (the step ends at the goal, and a stop
while the path is read leaves the level to be made again: the last move
of a search from the start alone, in the tests); `convertToWindow` is
the one place a switch drops the sidecar, and `cutFilesOf` the one place
a cut does.

**D.6 Disk (Opus 5.5, xhigh).** The stop's save no longer finds the
move's files gone (S:384-390): the save first tries with the runs kept,
and falls back to dropping the checkpoint (today's behavior) when the
disk or the budget has not the room for `state.bin`; a write failure
mid-move (`writeFailed`) keeps no checkpoint. At resume the budget counts
the kept runs (`store_.adopt`, T:254-259) and the rest of the move's need
is reckoned again before it goes on (the disk checks run only between
levels, S:3931-4129): a disk stop there if it no longer fits, with the
checkpoint kept for the next Continue. The disk the kept runs take is
told: the Cache and Autosave Files window's size of the search, with the
half-built move's share on a line of its own, and the paused solve's note
("move 179's work so far is kept: 23 GB").

**Dropping the half-built move** (the user's answer to open point 6,
2026-12-11: the user shows the size in the Cache and Autosave Files window
and leaves where and when to Claude; the options at Continue are wanted).
Decided:
- **At Continue, a question only where the choice matters.** A plain
  Continue that has the room carries the move on with no question (a
  question every time would only ever be answered one way). The Continue
  questions that exist gain the half-built move where it changes the
  answer:
  - *Cache Disk Full at Continue* (`offerSwitch`, `freshOffers`): when the
    kept runs and the rest of the move do not fit, a button **Drop the
    Half-Built Move (23 GB) and Continue** beside the switches, which
    deletes the sidecar and its runs and makes the move again; where
    dropping it makes the room, it is the default.
  - *A switch at Continue* (Continue as Relaxed, Free Disk and Continue,
    another search type: `askContinue`, `askRelaxed`, `askResume`): the
    question says that the half-built move (its size and the work it
    holds, "1 h 10 min of move 179") is dropped by the switch, since D.5
    drops it.
- **In the Cache and Autosave Files window**, a paused search with a
  half-built move has **Drop Half-Built Move** beside its size (the move
  is made again at Continue; the search is kept). Refused while the search
  runs.
- The engine gives both through `sliding.resumeAdvice` (the half-built
  move: bytes, move, the work's time) and one method that drops it (its
  schema, contract call, API docs).

**D.6 done (2026-12-11).** *What was built* (core and engine; the app's
buttons and words are D.8's).
- *The stop's save.* It already tried with the kept runs first and fell
  back to the save without them (C's and D.3's `run`), and a write that
  fails in a move already kept nothing of it; both are tested now. The
  fallback is told to the tests (`SlideKeptStep::Unsaved`, before the
  work goes): a folder in the way of the state's temporary file makes the
  first save fail, the second writes the state alone, and the next run
  makes the move again to the end a search never paused comes to. A write
  that fails in a move carried on (`failWriteAt`) leaves no sidecar and no
  runs, and the move is made again.
- *The room at Continue.* `LevelSearch::halfBuiltHasRoom`, once the saved
  search's disk is chosen (`setDiskBudget`) and before the move goes on:
  the move's need as the disk check before it reckoned it
  (`nextLevelNeed`, in the passes it was cut in), less the kept runs,
  which are on the disk and in the search's count already
  (`store_.adopt`). The budget holds the levels without the runs, as it
  held them before the move began (over it: a stop by the limit); the
  free disk must hold the reserve, the memory and the move's rest. Without
  the room the run stops for the disk before the move
  (`Resumed::NoRoom`): nothing is written, `state.bin`, `partial.bin` and
  every file they name are as they were found, the outcome `Disk`, saved,
  not resumed, the Warning "The disk is nearly full: move N, whose work
  so far takes …, needs about … more in … to go on, and the disk has …
  free. [Made again from its start, its work so far dropped, the move has
  the room.] The search is saved in …, 8 + 8 moves deep, …, with the work
  of move N so far." (by the limit: "…without the … of move N's work so
  far: it cannot go on with that move."). The lines
  that tell what was taken up are told once the move has the room, so a
  run that stops before it never says it went on.
  `SlideDiskStop::halfBuilt` has the folder, the move, the room
  (`SlideHalfBuiltRoom`: kept, used, own, memory, reserve, passes, rest,
  and the passes and need of the move made again) and the fit
  (`SlideHalfBuiltFit`: `fits`, `byLimit`, `dropMakesRoom`, `needBytes`,
  `freeBytes`); `SlideSearch::halfBuiltRoom` the figures, for the tests.
  `dropMakesRoom`: free + kept ≥ reserve + memory + the move's need made
  again in the most passes it may be (`--slide-parts` as asked, or the
  automatic parts' 8); never by the limit.
- *Told and dropped.* `halfBuiltIn(folder)` reads a folder as a run would
  take it up (`SlideHalfBuilt`: the move, its end, the bytes dropping
  frees, passes, passes done, the arrangements expanded of the pass
  halted, the level's, the share); `pendingHalfBuilt` of the search
  Continue carries on; `halfBuiltFitNow` the room again as the disk is
  now, after such a stop; `dropHalfBuilt(folder, workDir)` under the
  problem's lock (refused while a solve of it runs, in this engine or
  another), the sidecar first, then the runs and parts the state does not
  name. `Document::slideHalfBuilt` (`SlideHalfBuiltInfo`) adds the work's
  time (the problem's cut time where it is of that move) and the room
  after a stop at Continue.
- *The engine.* `sliding.resumeAdvice` gains `halfBuilt`: null, or the
  move with `workMs` and `room` (null until a Continue stopped for the
  disk before the move; then `{fits, byLimit, dropMakesRoom, needBytes,
  freeBytes}`, reckoned again on each call). `sliding.halfBuilt({folder})`
  tells it for any search's folder in `slideFolder` (the Cache window's
  reader: the app never reads `partial.bin`), `sliding.dropHalfBuilt
  ({folder})` drops it (`{dropped, freedBytes}`; `invalid_state` while a
  solve of it runs, `invalid_argument` for a folder that is not a search's
  folder in `slideFolder`). `solve.status`'s `slideDiskStop` is unchanged:
  its `byLimit`, `needBytes` and `freeBytes` are those of the stop at
  Continue.

*Tests.* Four `[keepwork][parallel]` cases in `test_sliding_keepwork.cpp`:
the save without the kept work (0.3 s), a write failure in a move
carried on (1.1 s), the stop before the move (`[slow]`, 4.4 s: a pretend
disk one byte short of the rest, where dropping makes the room, and one
byte short of the move made again, where it does not; one pass asked, so
dropping cannot help; a budget one byte under the levels, by the limit;
each folder byte for byte as it was, and a clone carried on with the room
to the end a search never paused comes to), and the move told and
dropped (0.5 s: what `halfBuiltIn` says, and nothing for no sidecar, a
run gone or a level not the same; refused under the lock; dropped, the
bytes freed those of the sidecar and its runs, the folder the state's
alone, the move made again). One engine case in
`tests/unit/engine/test_engine.cpp` (0.2 s): a paused solve's
`sliding.halfBuilt` and `resumeAdvice.halfBuilt`, a Continue on a
pretend full disk that pauses with `slideDiskStop` and the room told,
the sidecar byte for byte, the refusals, the drop. The case of a search
carried on past its disk budget (`test_sliding_saved.cpp`) meets the
stop before the move every time (runs 4 and 16) and now accepts it.

*Checks.* `just build`, `just build release`; `just test` three times back
to back, 31 of 31 each, 188, 195 and 198 s; the sliding quick filter in 8
shards, 394 cases, 116 s; `[keepwork]`, 64 cases, 201 s in three shards;
every `[slow]` sliding case side by side (`ctest --preset dev -R "^slow:
sliding" -j 10`), 68 of 68, 258 s; `[pause]`, 47 cases, 63 s; the
engine's quick cases (`[engine]`, `[api]`), 48, 15 s; ASan and TSan on
the five new cases and the disk-budget case, 25 s each, no finding and no
race; `ctest --preset dev -R "^(contract|cli|api-docs)"`, 3 of 3, 55 s;
`just regress --tier sliding`, 25 of 25, 80 s (beside other sessions'
builds); `just check-names`; `just check` on the eight sources the change
touches, 184 s, no finding; `just app-gen` (current), `just app-check`
23 s, `just app-test` 1454 of 1454, 92 s. On the way there: the first
`just test` failed the disk-budget case, whose runs 4 and 16 now stop
before the move a pause cut short (it said "Carried on" of every run
after the first); the case now accepts that stop, and the take-up's lines
moved after the room check. No flaky case was seen. *Speed*, Board 1 of
"1 to 8 Heart" as stage M ran it (`--high-memory`, release CLI) to 108
moves, a search never paused, against a2e20799 built in a scratch folder,
one solve at a time, each begun with the 1-minute load under 4 (before,
this, this, before): 79.3 and 78.9 s against 78.8 and 79.5 s, the output
the same but for its time.

*Where the plan was off.* (1) "Falls back to dropping when the disk or
the budget has not the room for `state.bin`": the fallback was there
already (C, D.3) for any write that fails, and the budget holds no write
(a stop's save writes what it must), so only the disk can refuse one.
(2) "The budget counts the kept runs": it did since D.5 (`store_.adopt`);
the disk check between levels stops by the limit only once the search is
over it, and a move's runs were never held to it, so the check at
Continue holds the levels without them to the budget, and dropping never
helps there. (3) Dropping makes the room only where the move made again
may be cut in more passes than it was (parts left to the disk, or more
asked); in the same passes it needs at least the kept bytes again. (4)
"The Cache window's size … on a line of its own": the window reads the
folders in Node; the engine tells the share by folder
(`sliding.halfBuilt`), so the window asks an engine for it (D.8).

*For D.7, D.8 and Audit D.* D.7: "Drop This Move and Quit Now" drops
while the stop runs, which `sliding.dropHalfBuilt` refuses (the run
holds the lock): it needs the stop's save told to save without the work,
as its fallback does (`tellKeptSave(Unsaved)`, `dropKept`, the save
again). D.8: `resumeAdvice.halfBuilt` for the paused note and the
Continue questions (`bytes`, `move`, `workMs`; `share` for "58% of move
179"); Cache Disk Full's drop button where `room` is there and `fits` is
false, the default where `dropMakesRoom`; then `sliding.dropHalfBuilt`
with its `folder` and `solve.continue`. The run stopped before the move
reaches the session as any disk stop (outcome `Disk`, saved), so its
note says "The search is saved: press Continue to carry it on." and the
words of the half-built move are D.8's. The Cache window asks an engine
whose `slideFolder` is the cache folder for `sliding.halfBuilt` of each
sliding folder; Drop Half-Built Move is `sliding.dropHalfBuilt`,
`invalid_state` shown as "pause first". After a drop the problem's cut
time (A.3) stays and is added once when the move is made, which is now
right: the work is lost. Audit D: the check at Continue never moves
levels to an offload folder to make room (`offloadHelps` is said, as at
any stop); `halfBuiltIn` checks the level file's size, not its keys
(`takeUpKept` does, as it opens it), so it may tell a move a run then
drops; mutations worth running: the limit on `used` rather than `used −
kept` (the case whose budget is the levels goes on), the `NoRoom` path
writing the state (the folders compared byte for byte), the drop without
the lock, the take-up's lines told before the check.

**D.7 Close Now, quit and the OS shutdown: the Saving dialog (Opus 5.5,
xhigh).** The user's answer to open point 5 (2026-12-11). Close at End of
Move (SLIDE-RESUME-PAUSE-PLAN, stage 5) needs nothing: the move has ended.
Close Now, a quit that closes at once, and an OS shutdown or logout keep
the move's work as a pause does, and while the engine writes it the window
shows a dialog:

> **Saving move 179's work to disk**
> About 0:25 left. [countdown, from the engine's own estimate]
> [**Continue to Wait**] (default)   [Drop This Move and Quit Now]

- The engine reports the flush while it runs (bytes written of the total,
  so the time left; M's and D.2's measurements give the first estimate).
  The dialog shows only when the flush will take more than about 2 s
  (otherwise the window just closes) and closes itself when the writing
  ends.
- **Continue to Wait**: the host's kill (10 s grace,
  `web/src/main/engine-host.ts`) and the quit's cap (15 s,
  `main/engine-stops.ts`) are held while the engine reports progress, and
  fire only when it reports none for 15 s (a hung engine is still ended).
- **Drop This Move and Quit Now**: the engine is told to drop the
  checkpoint (it deletes what it wrote of it and saves the state at the
  last whole move, as today's Close Now), and the window closes.
- **What the app knows.** Close Now and quit are the app's own questions.
  An OS shutdown is reported on every platform: macOS and Linux through
  `powerMonitor`'s `shutdown` (`web/src/main/index.ts`, already delayed
  there with `delayShutdown`), Windows through each window's
  `query-session-end`, which comes before the `session-end` the app
  listens to now and can delay the end (`event.preventDefault()`).
- **The OS has the last word**, and the dialog cannot change that; each
  platform's limit is checked and written in the decision record:
  - Windows: a delayed shutdown shows Windows' own screen ("ShapeLogic is
    preventing shutdown", with Shut Down Anyway), over the app's dialog;
    a reason string is set where Electron allows it.
  - macOS: the system waits for the app to quit; if it takes too long,
    macOS cancels the restart and says ShapeLogic stopped it. The save then
    finishes and the app quits, and the user restarts again.
  - Linux: logind lets an app delay a shutdown only briefly (its
    `InhibitDelayMaxSec`, a few seconds by default), then shuts down.
  Where the OS ends the engine before the checkpoint is whole, the next
  Continue finds no checkpoint (or an incomplete one, refused by its
  signature and sizes: Audit D kills at every step) and makes the move
  again, exactly as today. The search is never lost.
- Tests: the dialog's words and timer (DOM-free, unit tests), the host's
  held grace and its hang guard (unit tests with fake timers), an e2e spec
  closing a window during a fixture's flush, slowed by a test switch.

**Done (2026-12-11).** *Engine.* `solve.progress`'s `slideStop` tells the
stop's flush beside its save: `flushing`, `flushDoneBytes` of
`flushTotalBytes`, the save's `totalBytes` known as the flush begins
(`keepPieces` reckons the sets in memory as `saveState` does), `move`
(the move whose work it keeps, null once nothing of it is kept) and
`dropped`. `solve.pause {dropMove: true}`, asked again while the run
stops (also as the first pause), drops that move:
`SolveSession::dropMove` requests the run's own `StopSource`
(`SlideSearch::dropKept`, one per run, never reset); before the flush
nothing is written, during it each builder's write ends (`RunBuilder::keep`
looks for the drop where it looks for an abort) and the flush is taken
back, during the save the work goes as the save's fallback lets it go
(`tellKeptSave(Unsaved)`, `dropKept`) and no sidecar is written; once the
save has named the work beside the state it stays. The log says "The work
of move N is dropped, as asked: …" and solve.pause's line adds the drop.
At the end of its input the engine pauses its active solves and keeps
polling, telling their progress, until none is active (`Engine::windDown`),
so the window's host sees the work after the window has gone. The test
switch is the engine's `SHAPELOGIC_TEST_SLIDE_FLUSH_MS` (read in
`engine.cpp`, carried as `SlideSettings::flushPaceMs`; nothing in core
reads the environment): each pause's flush held that long unless a drop
or an abort ends it. *App.* Close Now, the short form's Close and Quit
Now pause the runs in the page before the window goes
(`Files.pauseBeforeClosing`; a Save answered pauses them before it writes,
as before), and the Saving dialog (`solver/saving-dialog.ts`,
`#savingDlg`) shows where the writing takes more than 2 s by the estimate
or by the clock; its words and timer are `solver/saving-text.ts` (each
run's own flush and save rates once 500 ms of each are timed, 1 GB/s and
75 MB/s before; the longest run's time left, counted down; "Taking longer
than estimated." past it). Continue to Wait keeps it; Drop This Move and
Close Now (Quit Now) asks `dropMove` of each run still stopping and lets
the window go once those calls are answered (2 s at most); where a Save
follows it is Drop This Move and the window waits for the runs' end. No
work told for 15 s by any run (`engine/work-mark.ts`: counters, bytes and
phase, never times) gives the wait up, and the window goes. In the main
process each host counts the progress that changes that mark
(`main/stop-progress.ts`, `WorkWatch`), and the 10 s kill grace and the
quit's 15 s cap became `HeldDeadline`s: each fires at the later of its
own time and 15 s after the last work. *Several windows*: one dialog per
window; a window showing it tells the main process it waits
(`closeWaits`), so a quit asks the next window meanwhile, and the app
quits once the last window has closed and the engines have ended. *OS
shutdown*: the main process now tells every page (`{cmd: 'close', quit:
true, shutdown: true}`), and each pauses its runs with no question (a
close waiting for the end of the move is made Close Now), shows the
dialog in a quit's words, and closes its window once the runs have ended;
a page that does not take it within the usual time, or has crashed, is
closed at once. macOS and Linux reach it through powerMonitor's `shutdown`
(its preventDefault, as before), Windows through each window's
`query-session-end`, prevented while a sliding or stacking search runs
or an engine still pauses, then `session-end` as before. *Platform limits, for Stage E*
(from Electron 44.7's docs and types; only macOS run, and there only the
emitted event): Windows shows its own screen naming the app as keeping
the session from ending, with Shut Down Anyway; Electron has no reason
string (no `ShutdownBlockReasonCreate`), and a process with no window
cannot hold the session, which is why the windows stay open until their
runs have ended (a Drop lets the window go first, so the save at the last
whole move then runs unheld). Linux: logind's delay lock lasts
`InhibitDelayMaxSec`, 5 s by default, then the shutdown goes on. macOS: the
system waits for an app that delays its termination; Electron does not
say for how long, and a restart or logout it gives up on is canceled with
the app named. Where the OS ends the engine early, the next Continue makes
the move again (D.3's sidecar, written last, absent or refused).

*Tests.* Engine: `test_sliding_keepwork.cpp` gains a builder section (a
drop ends the run as an abort does) and "sliding: a pause told to drop
its move keeps nothing of it whenever the drop comes" (before the pause,
while the flush waits to write, while the save writes the state; 2.1 s);
`test_engine.cpp` gains the stop's progress and the drop through the
engine (flushing told with its totals and move, then `dropMove`: no
sidecar, the refusals) and the end of input pausing a run and telling its
flush; the contract test `sliding_stop_told_and_its_move_dropped` (3.9 s;
the client gains an environment and `end_input`). App: `host.test.ts`
(the work mark, `HeldDeadline`, the kill held past the grace while work is
told and fired 15 s after the last, the kill at the grace with no work,
the quit's cap held), `app.test.ts` (the shutdown told to each page, the
window held until its page closes it, a page that does not take it or
crashed or reloaded, Cancel not giving the shutdown up),
`renderer/saving-text.test.ts` (7 tests: the time left from the bytes and
rates, when it shows and is hung, the titles, lines and buttons). E2e:
`close-saving.e2e.ts`, three tests on the fifteen with the flush held 8 s
(Close Now with Continue to Wait, the window closing itself with
`partial.bin` kept; Drop This Move and Close Now, the window gone at once,
`state.bin` written and no sidecar; powerMonitor's shutdown asking
nothing, the dialog in a quit's words, the app quitting); `launch` gains
`env`. `slide-pause.e2e.ts`'s quit with three windows expected no
`solve.pause` at all: the second window's Quit now pauses its run before
it goes, so it expects one.

*Checks.* `just build`, `just build release`; `just test` five times,
187 and 192 s, then 201 s failing only the map test (the four new web
files had no map line yet), then 191 s failing the new contract test
once ("no pause cut a move short in 8 tries": after a Continue the first
progress already showed the depth asked for, so the pause could come
before the run expanded; it now waits for an expansion under way, at
most half done, up to 20 tries, and passed 32 times after, 24 of them at
once), then 31 of 31, 188 s; `just check` on the nine
changed sources and their tests (12 files, the headers with them): one finding
(`bugprone-unused-return-value`, the pause in `windDown`; now logged
when it is taken), then none, 141 s; `[keepwork]`, 67 cases, 205 s in
three shards; `[pause]`, 47 cases, 62 s; `[engine]~[slow]`, 50 cases,
15 s; ASan and TSan on the four new or changed cases, 10 s and 9 s, no
finding and no race; `ctest --preset dev -R
"^(contract|cli|api-docs)"`, 3 of 3, 55 s; `just regress --tier
sliding`, 25 of 25, 53 s; `just app-gen` current, `just app-check` 23 s,
`just app-test` 1467 of 1467, 93 s; `close-saving.e2e.ts` 3 of 3, 28 s,
and `--repeat-each 3` 9 of 9, 60 s; `slide-pause`, `solve-save`, `files`
and `windows` side by side, 53 of 54, 3.4 min, the one the expectation
above (alone after it, 51 s). No speed check: the search's path is not
touched (`keepPieces` runs only at a halt, and the builder's new check is
inside its pause-only branch).

*Where the plan was off.* (1) "A reason string is set where Electron
allows it": it allows none. (2) Windows' `query-session-end` alone does
not hold the session for the engines: the app had closed every window at
once, and a process without a window cannot hold it, so the shutdown now
goes through the pages. (3) "The dialog shows only when the flush will
take more than about 2 s": the save after the flush (the sets in memory,
stage M's 75 MB/s) is often the longer part, so both count; and Drop
shortens only the flush (the state is still written). (4) "Saves the
state at the last whole move, as today's Close Now": today's Close Now
did not pause at all; the engine's end did, with the work kept since D.4,
but the host killed it 10 s after the window went. Close Now now pauses
in the page, and the grace is held.

*For D.8, Audit D and Stage E.* D.8: solve.pause's summary in
`api/solve.json` still says a sliding search "loses the level it is
making"; the short form's "the move under way searched again"
(`move-end-text.ts`) and the stopping line's "searched again at Continue"
are D.8's words; `slideStop.move`, `flushTotalBytes` and `totalBytes` can
give its stopping text ("saving move 179's work so far, 23 GB"); the e2e
switch is there for its specs (`launch({env})`). Audit D: a drop at each
step (before the flush, at each builder, between the flush and the save,
during the save, after the sidecar), a drop beside an abort, the end of
input while a flush runs; mutations worth running: the drop check at the
start of `keepPieces` (a flush written, then thrown away), the drop after
the save (`partial.bin` written though dropped), a time in the work mark
(the hang guards never fire), the held deadline at the grace alone. Stage
E: the platform limits above in the decision record; New and Open during
a run still let the engine's replacing of the document pause it, which
holds the engine's main thread while the work is written, with no dialog
and no progress told (the hosts' guards see nothing then); the guide's
Saving dialog.

**D.8 Engine and app (Opus 5.5, high).** `SolveProgress.slideMove`:
`lostMs` is what is truly lost (the flush's few seconds; the whole move
where the checkpoint would be dropped: no folder, a nearly full disk, a
search it does not cover), `kept` (what a pause keeps, in moves' work and
disk); `cut` as before. The Pause and close questions of
SLIDE-RESUME-PAUSE-PLAN follow from those fields without new words, but
for the stopping text ("Pausing: saving move 179's work so far, 23 GB,
for Continue") and the paused note. The half-built move in the Cache and
Autosave Files window and at Continue, as D.6's "Dropping the half-built
move" decides. API, contract, `gen_api_md`, `app-gen`, recordings; e2e: a
pause mid-move asks nothing and Continue goes on with the move's count
where it was; Drop Half-Built Move in the cache window, and Cache Disk
Full's drop button at Continue.

**D.8 done (2026-12-11).** *Engine.* `slideMove.kept` {workMs, bytes}:
what a pause now keeps of the move it cuts (null where it keeps nothing);
workMs is the move's own work with what earlier runs spent on it where
this run went on from their kept work, bytes the finished parts, the runs
written or taken up and the keys the threads hold (`SlideMoveTell`'s
`keeping`, `ran`, `heldCount`; the builder's `onRun` and `tellHeld`).
`lostMs`, where kept: the flush of the held keys at 1 GB/s while a part
expands, the visited merge so far in the visited wait, 0 in an earlier
part's merges; runningMs where nothing is kept. solve.pause's summary,
the CLI's Ctrl-C lines and `--help` say the work is kept. A test switch,
`SHAPELOGIC_TEST_SLIDE_KEEP_NOTHING=1` (`SlideSettings::keepNothing`),
makes a pause keep nothing, as before group D: the older Pause-question
e2e tests need a move to lose. *App.* The Pause and close questions
follow the fields: the full question's Pause Now and the short form say
"keeping that move's work so far, 23.0 GB, for Continue" (the visited
wait: the expansion kept, its merge done again); a close given up no
longer names a kept move as searched again; the stopping line "Pausing:
saving move 179's work so far, 23.0 GB, for Continue." unless
`slideStop` has let the move go; the paused Details note "Move 179's
work so far is kept: 23.0 GB." (`sliding.halfBuilt` per search folder).
Cache Disk Full at Continue gains **Drop the Half-Built Move (23.0 GB)
and Continue** where `room.fits` is false (the default with
`dropMakesRoom`); the switch questions say the switch drops it. The
cache window's paused row: **Half-built move** "Move 179’s work so far,
kept by its pause: 23 GB of it" and **Drop Half-Built Move** (asks
first); the main process asks the engine through the window's host,
kept per folder against its size and time, never for a running search,
the drop refused while it runs. New, Open, Open Recent, a drop and
Import pause the runs in the page first, with the Saving dialog. The
check-names guard learned the quoted button-class selector D.7's Saving
dialog uses. *Where this plan was wrong.* askResume (Saved Search Found)
carries the same search on, so it keeps the half-built move: only the
switches drop it. A Cache Disk Full whose drop makes the room
(`dropMakesRoom`, a free-disk stop) cannot be made in the app's e2e; the
spec makes the budget stop (`byLimit`), and the default is unit-tested.
"A nearly full disk" is not foretold in `kept`: the stop tells it
(`slideStop.move` goes null). The recordings hold no `slideMove`, so no
`npm run record`. *Checks.* `just test` 3 of 3 (200, 196, 197 s); the
`[pause]` cases 64 s, `[keepwork]` 166 s in three shards; the nine new
or changed cases ASan 22 s, TSan 20 s, clean; contract, cli and api-docs
54 s; `just regress --tier sliding` 0 differ (51 s); `just regress-text
--tier all` 134 of 134 (18 s); `just check` on the 12 changed sources
clean (142 s); `just check-names`; `just app-gen` no change, `just
app-check`, `just app-test` 1481 tests (93 s); e2e: slide-pause.e2e.ts
22 of 22 (3.5 min), its two new tests `--repeat-each 3` (65 s),
close-saving.e2e.ts with cache-running.e2e.ts 10 of 10 (43 s),
sliding.e2e.ts 21 of 21 (20 s). *For Audit D.* The KEEP_NOTHING switch
(each of its three uses in `slide_level_search.h`); the estimate's
flush time against the real flush on a big move; the cache window's
half-built cache (a folder whose size and time do not change while its
sidecar does); the drop while a Continue takes the search up; New during
a switch held by a close. *For Stage E (the guide).* Pause rarely asks
now, and keeps the move's work; the paused note; the short form's words;
Cache Disk Full's Drop the Half-Built Move and Continue; the switches
dropping the half-built move; the cache window's Half-built move line
and Drop Half-Built Move; New and Open showing the Saving dialog; the
CLI's second Ctrl-C keeping the move's work.

**Tests.** D.1's harness at many stop points per fixture; `[keepwork]`
and `[keepwork][parallel]` (TSan on the flush on a halt); `test_sliding_saved.cpp`'s
stopped-or-killed-at-each-step cases (`:8999`, `:9957`, `:11081`) with a
sidecar present; `:2917` (earlier versions); the regression suite's
sliding tier and its solve times; the speed comparison of rule 5.

**Commit messages.** `Sliding search: a pause keeps the finished part of a move's expansion` (D.1 to D.6), `Engine: what a pause keeps` (D.7, D.8 engine side), `Solver: a pause mid-move keeps its work` (D.8 app).

## Audit D

A fresh Fable 5.2 agent, xhigh, given the diff of groups C and D and this
plan, not the writers' reports. It tries to: lose or repeat a block or a
run (stop points on the last grab, between a flush and the sidecar's
write, during the sidecar's write, a kill at each step); make a carried-on
search differ from an uninterrupted one in any level; make an older build
misread a folder this build saved, or this build misread one an older
build left; fill the disk at the stop and at resume; keep a checkpoint
across a switch or conversion; and slow the search where nothing pauses.
Go, no-go, or go with fixes.

*Audit D's engine fixes (Opus 5.5, 2026-12-12).* The verdict was go with
fixes. M1: the time told of a half-built move (`resumeAdvice.halfBuilt.workMs`,
`slideMove.kept.workMs`) is the time held in the work still kept
(`SlideCutTime::keptMs`, saved as `slideCutKeptMs`, read only beside that
work): a pause that keeps nothing zeroes it, a run that went on from the
kept work adds to it, and the move's whole time (A.3) stays.
M2: `sliding.dropHalfBuilt` is refused beside the asking engine's own active
solve of that problem, lock or no lock, and with `io_error` where the lock
cannot be taken. M3 (D.6's line): a sidecar that cannot be written is a
Warning, and the stop no longer names the move. M4: the CLI's
`--slide-drop-half-built` drops the move as the search is taken up, and a
disk stop before such a move names it where making the move again fits.
The older gap: the CLI's disk-stop advice names what held the search (the
free space, or the disk space it may use). New tests kill mutations 19, 50,
24 and 60. Mutation 58 stays alive: while a run is active it holds the
problem's pending starts, so `pendingHalfBuilt` finds nothing with or
without the check, which keeps the read off what the run writes.

*Audit D's fixes in D.2's and D.3's code (Fable 5.2, 2026-12-12).* M3, the
other two lines: work the stop told as kept that is not kept after all is
a Warning in the words of the sidecar's line (`LevelSearch::tellUnkept`).
A pause's flush that cannot write its runs says so once the step knows
what stays (`Expanded::unwritten`): the whole move's work, or only the
newest of it where the passes done or what was taken up stay kept, and
then the stop goes on telling the move. The save that falls back to the
search without that work says so once that save is written, or that it
could be saved neither way. The stop's `move` was cleared on both paths
already (the flush's own clear; the fallback's); the tests now hold it.
The other paths found: a kept file that cannot be named in the sidecar
(`saveBlocks`, `saveKept`: not reached by any test, the save has made every
set a file of the folder by then) gets the same Warning; and the work a
pause kept that is lost in the move that went on from it (a write that
fails there, D.6's rule; a stop as the goal's first move is looked for)
gets one of its own (`tellKeptGone`). Mutation 15 is killed: the level
search tells what its store says of a failed write as it ends
(`SlideSearch::storeFailure`, for the tests), the harness requires none of
every stop, and with the flush's `forgive` taken out three cases fail (the
flush that cannot be written in a first pass, in a pass taken up, and in a
later pass, which is new). Left as they are: a kept move dropped by a
failure before any move is made in the run that took it up (`run`, no line
of its own), and the kept time of a pause whose flush failed in a pass
taken up or a later pass, which still counts that run's time
(`SolveSession::keepSlideCut`).

*Audit D's app fixes (Opus 5.5, 2026-12-12).* S2: the Saving wait
(`renderer/solver/saving-wait.ts`, out of the workspace) starts its hang
guard as the pause calls are sent, not once they are answered, so a close
or a shutdown whose engine never answers gives up after 15 s with no work
told; the shutdown no longer awaits the waiting close's own pauses
(`renderer/shell/close-pauses.ts`); and the main process closes a window
whose page took the shutdown once its engine has told no work for 15 s
plus the 4 s a page has to take a close (`WindowCloses.holdDown`, the
host's `lastWorkAt`). No call of `client.ts` times out: some run long, a
late reply would break the order, and the engine goes on anyway; the
header says so. S3: no window opens once a shutdown has begun, and one
added then is let close at once. M5: a failed half-built ask is asked
again (`HalfBuiltCache`). M6: `SavingWatch` reckons a run again only when
its work mark or totals change, and counts the time left down between.
M7: `pauseAll` is re-entrant: a second close joins the wait under way (one
dialog, in the strongest verb's words; each ends as it asked; its pauses
added to what the first holds, `joinPauses`). M8: a close's Save giving up
after 15 s of silence follows the rule; it is now counted from before the
pauses answer, and the error says so. M10: the cache window's flash says
the bytes the engine freed (`freedBytes`) or that none was left; the
switch made by itself says it drops the half-built move; an answer at the
note that a call under way keeps from carrying the solve on says so; the
relaxed question names the board's own search's half-built move; several
moves' Now text and tip say each move by what its pause keeps. Tests: the
audit's cases 1 and 2 in `app.test.ts`; `saving-wait.test.ts`,
`close-pauses.test.ts` and `dom/saving-dialog.test.ts` new; M26c to M26e
and E5 to E9, E14 and E21 killed, with 33 mutations in all, every one
killed (the scratch runner's table). Two specs found on the way:
`solve-save.e2e.ts`'s Open during an assembly solve still expected no
pause, which D.8 changed (it failed on the commit before these fixes too),
and `files.e2e.ts`'s change list now allows the run's time, told only when
the solve took a millisecond or more (a flake, about one run in six).

## Stage E: decision record, docs, guide

**E.1 (Opus 5.5, medium).** A decision record for what was built (what a
pause keeps, the sidecar and its signature, the disk rule, what is still
lost); ARCHITECTURE.md's sliding rules and map lines; the guide's Pause
text (`solver-tab.md`), its page on the Cache and Autosave Files window
(the running search's line, Delete aborting it, the half-built move, the
Saving dialog at close) and the API docs generated.

**E.1 done (2026-12-12).** *The decision record.*
`docs/decisions/0064-a-pause-keeps-the-moves-work.md` (no index of the
records to link it from): why a pause dropped the move before; what it
keeps now; the pickup beside the first move (P); parts kept (C); the
checkpoint inside the expansion, handed over by arrangement and never by
block number; `partial.bin` (`BTSLPT01`, `BTSLPT02`), its write order and an
older build's sweep; the disk rule (kept runs counted, the stop at Continue
keeping the checkpoint, when dropping makes room); dropping the half-built
move (Cache Disk Full, the switches, the cache window, the engine methods,
`--slide-drop-half-built`); what is told; the Saving dialog at Close Now,
quit, New and Open and at an OS shutdown, with each platform's limit; the
hang guard; group F; the gains on Board 1; what is still lost; and the
alternatives rejected. 0059's "What was not done" points to it. *The
architecture notes.* The slide search's, the solve session's, the
engine's and the web's rules name 0064, and the map lines that named this
plan's stages name the decision (in place: 500 prose lines, as before).
*The guide.* `solver-tab.md`: the Run table's Pause; Pause (the move's work
kept, the stopping line and the paused note, the question only where more
than a minute would still be lost); the close questions (Close Now as
Pause Now, the short form's words); a new "The Saving dialog" (who shows
it, its buttons, the 15 s give-up, the shutdown and each OS's limit); Cache
Disk Full's Drop the Half-Built Move and Continue and the switches dropping
it; the pickup paragraph (seconds now); the Details line while pausing.
`data-storage.md`: the Saving dialog at close, quit, New and Open, and "A
paused search's half-built move" (its line and Drop Half-Built Move).
`command-line.md`: the Ctrl-C passage (a second Ctrl-C keeps the move's
work, the end's three lines) and the disk stop's line for
`--slide-drop-half-built` (its option entry was right).
`code-base/commands.md`: the two test switches. No screenshot shows these
dialogs, so none was retaken. *Checks.* `just site-build`: the build and
link check pass, and 19 of its 20 tests; "the demo is the current app"
fails, as it did at 20f996eb before this stage (the branch's app changes;
`just site-demo` is for the merge, not run here); `just check-names`;
`ctest --preset dev -R "^(api-docs|architecture-map)$"`, 2 of 2;
`python3 api/gen_api_md.py`, no change; the spelling and architecture-map
web tests; `just app-check` 24 s and `just app-test` 1515 of 1515, 93 s
(comments under `web/` name the plan's new folder).

## Open points

All are for the conversation the user asked for; marked **(the user)**
where the user's choice is needed.

1. **Answered 2026-12-11: every group, D included.** (Proposed before:
   A and P; D if worth it; C only with D.) The estimates in "The options
   at a glance" are a developer's working time; built by agents, a plan of
   SLIDE-RESUME-PAUSE-PLAN's size (44 commits) took about a day and a half
   from its worktree to the merge.
2. (Answered 2026-12-08: yes. A.1 is SLIDE-RESUME-PAUSE-PLAN's step
   1.5.)
3. **Answered 2026-12-11: A.2 dropped** (the user: "leave it as is, or
   change it if you think there is a better way"; group D is the better
   way, see A.2). The question as it stood:
   A.2 makes a pause in the visited wait wait for the
   merge, which stage M may show takes many minutes deep in a search
   (cleanup item 18.4 made it stoppable for that reason). With
   SLIDE-RESUME-PAUSE-PLAN's prompt, the user can choose Pause Now there
   (and lose the expansion) or wait. The user answered (2026-12-08) that
   the planned Pause question covers the visited wait, with its numbers
   and no special case (SLIDE-RESUME-PAUSE-PLAN, Decided 13). So A.2 as
   written, which would make a pause there always wait, goes against that
   answer: drop A.2, or keep it only as what "Pause at End of Move" does
   in that phase (which it already is), or have a pause there finish the
   merge only when it is short (under a minute by its done/total)? To
   settle in the discussion.
4. The sidecar's signature: in the family (the old two-letter prefix the
   other saved signatures keep, with `SLPT01`, listed in
   `tests/check-names.sh` as they are) or one with
   the project's prefix (`SLSLPT01`, which check-names need not list).
   Claude's choice in D.3; the family's name proposed, as the folder's
   other files have it.
5. **Answered 2026-12-11: the Saving dialog** (D.7: a countdown,
   Continue to Wait by default, Drop This Move and Quit Now; within what
   each OS allows). The question as it stood:
   At Close Now and at an OS shutdown, the checkpoint's
   flush may outlast the engine's 10 s grace on a large move: grow the
   grace for it (the window then takes longer to go), or skip the
   checkpoint there (Close Now loses the move, as SLIDE-RESUME-PAUSE-PLAN's
   close question says)? Close at End of Move (decided there 2026-12-08)
   needs no checkpoint: the move ends before the window closes.
6. **Answered 2026-12-11** (D.6, "Dropping the half-built move"): the
   size in the Cache and Autosave Files window; Drop Half-Built Move
   there; at Continue, a drop button in Cache Disk Full and the switch
   questions saying what they drop, with no question on a plain Continue
   that has the room. The question as it stood: the disk the kept runs
   take while paused (a large share of the move's peak, which is 3 to 8
   times its level); should a "drop the kept work" button be offered when
   the disk is short at Continue?
7. The estimates are rough and unmeasured; stage M and D.1's harness are
   where they get real numbers, and the plan is revised then.
