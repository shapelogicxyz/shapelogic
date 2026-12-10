# Plan: keeping a move's work through a pause (draft, not scheduled)

**Not scheduled (2026-12-08).** The user will discuss new plans in a
separate chat; this plan is a draft to clean up then, and nothing of it is
built now. The one exception, the fix for a pause on a move's last block
(this plan's former A.1), moved to docs/PLAN_FINISHED/SLIDE-RESUME-PAUSE-PLAN.md,
step 1.5.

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
| A.2 | A pause in the visited wait lets the visited merge finish, and the move completes | Opus 5.5, xhigh | Reverses cleanup item 18.4's choice for one phase only; pickup must stay stoppable. |
| A.3 | The cut move's time carried into the moves' times | Opus 5.5, medium | One saved field on the problem and the file; the forecast reads it. |
| Audit A | Group A | Opus 5.5, a fresh agent, high | Tries to lose a finished expansion, or make a pause wait where the plan says it does not. |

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
| D.7 | Close Now and the OS shutdown: the flush within the engine's grace | Opus 5.5, high | The host kills the engine 10 s after asking it to stop; Close at End of Move needs nothing. |
| D.8 | Engine and app: what a pause keeps, told | Opus 5.5, high | `slideMove.lostMs` falls to what is truly lost; the words of the Pause and close questions follow. |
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
   `feature/slide-pause-keep-work`), made from main once
   SLIDE-RESUME-PAUSE-PLAN's stages 1 to 3 are merged; never in the main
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

Draft, not scheduled (2026-12-08): the user will discuss it in a separate
chat; nothing chosen yet (open point 1).

- [x] Stage 0: this plan (draft, 2026-12-08)
- [ ] Stage 0b: the worktree — Opus 5.5, low
- [ ] Stage M: the visited merge measured — Opus 5.5, medium
- [ ] Group A: cheap wins (A.2, A.3; A.1 moved to SLIDE-RESUME-PAUSE-PLAN step 1.5) — Opus 5.5, xhigh (A.2), medium (A.3)
- [ ] Audit A — Opus 5.5, a fresh agent, high
- [ ] Group P: picking up beside the first expansion — Fable 5.2, high
- [ ] Group C: a checkpoint per part — Opus 5.5, high
- [ ] Group D: a checkpoint inside the expansion (D.1 to D.8) — Fable 5.2 xhigh/high (D.2 to D.5), Opus 5.5 (D.1, D.6 to D.8)
- [ ] Audit D: groups C and D — Fable 5.2, a fresh agent, xhigh
- [ ] Stage E: decision record, docs, guide — Opus 5.5, medium

## Order

```
0b ──> M ──> A ──> Audit A ──┬──> P
                             ├──> C ──┐
                             └──> D.1 ──> D.2 ──> D.3 ──> D.4, D.5 ──> D.6 ──> D.7 ──> D.8 ──> Audit D ──> E
```

- M before A.2: how long a pause may wait decides whether A.2 is worth
  it as written, or needs the app to offer Pause Now during the wait.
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

## Group A: cheap wins

(A.1, the last-block fix, moved to SLIDE-RESUME-PAUSE-PLAN's step 1.5.)

**A.2 The visited wait finishes on a pause (Opus 5.5, xhigh).**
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

**Tests.** `[keepwork]` cases, `"[sliding]~[slow]~[.]"`, ASan and TSan
on the new cases, `just regress --tier sliding`.

**Commit message.** `Sliding search: a pause after a move's expansion keeps the move`

## Audit A

A fresh Opus 5.5 agent, high, given the diff and this group's text: tries
to make a pause after the expansion still drop the move, to make a pause
during the expansion wait for the visited merge, to make pickup unstoppable,
and to break an earlier version's saved search. Go, no-go, or go with
fixes.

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

**Commit message.** `Sliding search: a pause keeps the finished parts of a move made in parts`

## Group D: a checkpoint inside the expansion

**D.1 The proof first (Opus 5.5, high).** A test hook in `SlideSearch`
that stops the search after N grabs of the pass under way (a member like
`failWriteAt`, never on in the app), and a harness that, for a fixture
and a list of N, pauses there, carries on, and compares every level file
(arrangement sets) and the path with an uninterrupted run. Fixtures of
every key width the tests have, from both ends with nested slides, one
end, with a window, with offload.

**D.2 The watermark and the flush (Fable 5.2, xhigh).** On a halt: the
pass's watermark `min(nextBlock, blocks)`; every thread's `back` and
`oneWay` builders flushed (`finishAll` on a halt too: sorting and writing
up to `cap` a thread, about half the memory budget, seconds); in-memory
runs written to files; the counts of the blocks done (S:2107-2111) kept.
The goal check needs nothing: blocks done held no goal (a hit ends the
step, S:3797-3811). The preview sample is not kept.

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

**D.4 Resume from it (Fable 5.2, xhigh).** At resume with a sidecar that
fits (`cur` the same file, the same options and storage): expand blocks
`[watermark, blocks)` of the saved pass, put the saved runs into the
pass's runs (`e.runs`, `e.oneWay`) before its merges, the counts added.
With parts, as C.2 from the saved pass.

**D.5 When it is dropped (Fable 5.2, xhigh, the agent of D.4).** The sidecar and its runs
are deleted, and the move expanded again, at any switch or conversion at
resume (relaxed carry, window or newest moves only, Free Disk's cut,
ranked rewrite, `convertOlder`), a `cur` that is not the same, a sidecar
that does not read, and a search carried on with other options. Each a
test.

**D.6 Disk (Opus 5.5, xhigh).** The stop's save no longer finds the
move's files gone (S:384-390): the save first tries with the runs kept,
and falls back to dropping the checkpoint (today's behavior) when the
disk or the budget has not the room for `state.bin`; a write failure
mid-move (`writeFailed`) keeps no checkpoint. At resume the budget counts
the kept runs (`store_.adopt`, T:254-259) and the rest of the move's need
is reckoned again before it goes on (the disk checks run only between
levels, S:3931-4129): a disk stop there if it no longer fits, with the
checkpoint kept for the next Continue. The disk the kept runs take is
told: the Cache Manager's size of the search, and the paused solve's
note ("move 179's work so far is kept: 23 GB").

**D.7 Close and quit (Opus 5.5, high).** The flush and the sidecar must
fit the host's grace (10 s, `web/src/main/engine-host.ts:149-169`) and the
quit's cap (15 s, `main/engine-stops.ts:16`): measured on the deepest
fixture; the grace grown for a sliding run that reports a flush under way,
up to a cap (a minute?), or the checkpoint skipped at close (open point
5). Only Close Now and the OS shutdown need it: Close at End of Move
(SLIDE-RESUME-PAUSE-PLAN, stage 5) closes after the move has ended.

**D.8 Engine and app (Opus 5.5, high).** `SolveProgress.slideMove`:
`lostMs` is what is truly lost (the flush's few seconds; the whole move
where the checkpoint would be dropped: no folder, a nearly full disk, a
search it does not cover), `kept` (what a pause keeps, in moves' work and
disk); `cut` as before. The Pause and close questions of
SLIDE-RESUME-PAUSE-PLAN follow from those fields without new words, but
for the stopping text ("Pausing: saving move 179's work so far, 23 GB,
for Continue") and the paused note. API, contract, `gen_api_md`,
`app-gen`, recordings; e2e: a pause mid-move asks nothing and Continue
goes on with the move's count where it was.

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

## Stage E: decision record, docs, guide

**E.1 (Opus 5.5, medium).** A decision record for what was built (what a
pause keeps, the sidecar and its signature, the disk rule, what is still
lost); ARCHITECTURE.md's sliding rules and map lines; the guide's Pause
text (`solver-tab.md`) and the API docs generated.

## Open points

All are for the conversation the user asked for; marked **(the user)**
where the user's choice is needed.

1. **(the user)** Which groups to build, when the plan is discussed.
   Proposed: A (cheap) and P; D if a pause losing at most seconds is
   worth 1.5 to 3 weeks and a new saved file; C only with D, or not at
   all (it helps only a short disk).
2. (Answered 2026-12-08: yes. A.1 is SLIDE-RESUME-PAUSE-PLAN's step
   1.5.)
3. **(the user)** A.2 makes a pause in the visited wait wait for the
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
5. **(the user)** At Close Now and at an OS shutdown, the checkpoint's
   flush may outlast the engine's 10 s grace on a large move: grow the
   grace for it (the window then takes longer to go), or skip the
   checkpoint there (Close Now loses the move, as SLIDE-RESUME-PAUSE-PLAN's
   close question says)? Close at End of Move (decided there 2026-12-08)
   needs no checkpoint: the move ends before the window closes.
6. The disk the kept runs take while paused (a large share of the move's
   peak, which is 3 to 8 times its level): told in the note and the Cache
   Manager; should Free Disk and Continue, or a "drop the kept work"
   button, be offered when the disk is short at Continue? Not in the
   stages.
7. The estimates are rough and unmeasured; stage M and D.1's harness are
   where they get real numbers, and the plan is revised then.
