# Plan: the offload folder for Efficiency mode

## Context

Written on 2026-11-30, on the branch `feature/slide-offload-efficiency`
(worktree `/Users/colin/git/shapelogic/feature_slide-offload-efficiency`,
from main at 7d09ac4), for the user's request: let a sliding search in
Efficiency mode (decision 0049) go on past its own disk by putting window
levels on the offload folder (decision 0050), only when needed, and offer
the offload folder when the next level will not fit.

Today the offload folder takes only the levels a search that keeps every
level keeps for tracing back; a window of levels moves nothing, since every
window level is read again. A window search therefore stops, saved, before
a level its disk cannot hold (Disk), however much room another disk has.

### The user's target: a NAS

Synology over NFSv3, 1 GbE, rsize/wsize 32 KB (`tmp/nas_test.log` in the
main checkout): sequential writes 14 to 19 MB/s (300 MB level copies
17 MB/s, four writers together still 17), sequential reads 9 to 11 MB/s
with the cache bypassed, random 4 KB reads 19 ms median (47 a second),
small files 118 ms each to create. The local SSD does about 2,800 MB/s.
This session's processes cannot open files on the share (macOS's privacy
setting for network volumes: `Operation not permitted`, `stat` works), so
the NAS is emulated: a scratch folder on the SSD with the moves held to
17 MB/s and the reads of moved levels to 9 MB/s with 19 ms a request, and
a script under `tmp/` (git-ignored) runs the same comparison on the share
from the user's Terminal.

### What a window search reads

With the window of 3 (`kSlideEfficiencyWindow`) each end has its newest
level (`cur`), the one before (`prev`) and one older level (`stored`). A
level of end S is made from S's levels; the other end O is read only for
the meeting:

| Level | Read while S's next level is made |
|---|---|
| S.cur (the frontier) | expanded whole once a pass (a level in P parts: P times), and subtracted once |
| S.prev | subtracted once (each merge thread its range of keys, in order) |
| S.stored | the one-way moves looked up in it once (forward, batch by batch, each thread its range) |
| O.cur | the meeting looked for in it once (in order) |
| O.prev, O.stored | not read |

A level is read, after it is made, as O.cur, then as S.cur, then not at
all, then as S.prev, then not at all, then as S.stored, and leaves the
window. So once it is no longer an end's newest level it is read at most
twice more, each time once in key order. Random reads would be ruinous
over this NAS (47 a second); in-order reads in large pieces run at its
sequential rate.

### The model

Per level, ten cores (decision 0049): making a level of L bytes takes about
L / 6 MB/s (0.65 microseconds and 3.87 bytes an arrangement). Levels grow
about 1.137 a move, so an end's levels about 1.29 apart.

- **Time.** Once every older level is moved, a step that makes L reads its
  end's prev and stored there (L / 1.137^4 + L / 1.137^6, about 1.06 L)
  and the moves write about 0.68 L there (the level that just stopped
  being the newest), on the mover's thread while the level is made. At
  9 MB/s and 17 MB/s: reads 0.118 L s/MB, writes 0.04 L s/MB, the level
  0.167 L s/MB. The writes hide behind the work (moved a level ahead); the
  reads fall in the merges, so a level takes 1.5 to 1.7 times as long (the
  merges' own work overlaps some of the reads). At 100 MB/s about 1.06.
  Before the disk is full nothing is moved and nothing is slower.
- **Depth.** On the local disk the window takes about 5.26 times the
  newest level and making a level about 3.1 times it (1.3 in 8 parts).
  With every older level moved, the two newest levels (about 1.88 times
  the newest) and the making of the next stay: 5.0 times the newest
  against 8.4 (one part), 3.2 against 6.6 (8 parts). A newest level 1.7
  to 2.1 times larger fits: about 4 to 6 moves deeper, at the same local
  disk (~234 at 1 TB becomes about 238 to 240, ~246 at 2 TB about 250 to
  252), the NAS holding the moved levels (about 1.1 times the local disk:
  5.1 TB free is plenty). Moving the other end's newest level too would
  buy about one move more, for a fetch back of the next frontier at every
  step: not done.

## What is built (decision 0054)

1. **Window levels on the offload folder when the disk is full**
   (`SlideOffload::whenFull`; engine `slideOffloadWhenFull`; CLI
   `--slide-offload-when-full`; Settings ▸ General ▸ "Use it when the cache
   disk is full"). Off by default, so a window search behaves as before
   unless the user asked. A search that keeps every level moves its kept
   levels as decision 0050 has it, with or without it.
   - Between two levels, when the local disk (its budget, its share, the
     free space it must leave) cannot hold what the next level needs made
     at once, the window's older levels go to the offload folder: each
     end's levels before its newest (`stored`, then `prev`; the stored
     ones first, as they are read once more, not twice; the larger first),
     never an end's newest level (the frontier, read once a pass, nor the
     other end's, which is the next frontier). Never the level being made:
     moves are chosen between two levels.
   - What is moved is what that need lacks: the search waits for it (the
     phase `offloading`). It also starts, without waiting, the moves the
     level after will need (the need grown as the levels grow), so that
     at the next level's end they are mostly done.
   - Moved before more parts: a pass costs a whole expansion, a move
     mostly I/O beside the work. Once every older level is moved, the
     parts the disk needs as before; when even 8 parts do not fit, the
     search stops, saved, as it does today.
   - A moved level is read where it is (never copied back): its index
     kept in memory as it was, its file opened in the offload folder, and
     every reader of it reads at least 4 MB at a time, so the merges and
     the one-way look-ups read it in order, once a level (a level made in
     parts reads it once in all, each pass its range). The frontier stays
     local, so a pass never reads over the network.
   - A moved level that leaves the window is deleted there by the mover's
     thread, never the search's (after the next save where the last save
     names it, as today).
   - The A/B switches for the emulation: `SlideOffload::readBytesPerSecond`
     and `readLatencyMs` (CLI `--slide-offload-read-mbps`,
     `--slide-offload-latency-ms`) hold the reads of files in the offload
     folder to a rate, one link for every thread, and a wait a request.
2. **Saved.** A window search with a level moved saves `BTSLSV07`:
   `BTSLSV03`'s fields, then the offload folders and where each window
   level is (prev, cur and stored of each end). With none moved it saves
   `BTSLSV03` as ever. Continuing opens the moved levels where they are
   (their index read there); one that cannot be found refuses cleanly and
   keeps the saved search (Disk, `savedUnread`), Continue tries again.
   `--slide-window-from-saved` of a full search with moved kept levels
   still works (its window levels are never moved ones; a window over 4
   copies them back).
3. **The stop and the offer.** The stop for the disk tells why and the
   sizes (`SlideSearch::diskStop`: the room the next level needs, the room
   there is, what the offload folder could take, and whether it would let
   the search go on): its message says "the next move needs about X GB,
   and Y GB is free". The engine's `solve.status` gives it
   (`slideDiskStop`); the app's note at the stop, and Continue after it,
   offer "Keep Going (Slower)" with the offload folder (choosing one when
   none is set, its free space shown, and the slowdown roughly), which
   sets the offload folder and `slideOffloadWhenFull` and continues; or
   stop. For a search that keeps every level the same offer sets the
   offload folder, whose moves of kept levels then free the room. The CLI
   prints the switches to carry on with.
4. **Docs.** Decision record 0054, ARCHITECTURE.md lines in place,
   docs/API.md, `just app-gen`, the guide (command-line.md, solver-tab.md,
   puzzle-types/sliding.md, settings where the row is told), TEST-SUITES.md
   when times change, the demo rebuilt.

## Rules for every stage

1. Work only in the worktree (`/Users/colin/git/shapelogic/feature_slide-offload-efficiency`,
   branch `feature/slide-offload-efficiency`; stage 3b); never in the main
   checkout (the user's app runs from it). Never read outside `/Users/colin/git/shapelogic/`.
2. American English; "the user" in repo files; engine changes are their own
   commit before the front end's; api/README.md "Adding a method" for API
   changes; ARCHITECTURE.md edited in place (prose capped at 500 lines).
3. Tests are the sliding ones only: `build/dev/tests/sl_tests` with
   `"[sliding]~[slow]~[.],[offload]~[slow]~[.],[cells]~[slow]~[.],[window]~[slow]~[.],[parts]~[slow]~[.],[relaxed]~[slow]~[.]"`
   in 8 shards (`--order rand --rng-seed 1`, 50 to 80 s), the sliding
   `[slow]` cases a stage touches, ASan and TSan on the new offload and
   window cases, `ctest --preset dev -R "^(contract|cli|api-docs)"`,
   `just regress --tier sliding`, `just check-names`, `just check` on the
   changed C++ files, `just app-check`, `just app-test`, the e2e specs a
   stage touches, `just site-demo`, `just site-build`. Never `just gate`,
   `test-all`, all of `test-asan`, or the whole e2e suite.
4. With `whenFull` off and no offload folder nothing changes: the same
   levels, states, names and text (the regression suite proves it).
5. Each stage is committed on the branch when its tests pass, with the
   message given, ending `Co-Authored-By: Claude Opus 5.5
   <noreply@anthropic.com>`. Not merged, not pushed.
6. CLI runs set `SHAPELOGIC_SLIDE_DIR` to a scratch folder; the user's
   saved searches and cache folder are never touched.

## Status

- [x] Stage 0: this plan
- [x] Stage 1: window levels on the offload folder when the disk is full (core, CLI)
- [x] Stage 2: the disk stop's sizes and the offer (core, engine, API, CLI)
- [x] Stage 3: the offer in the app (front end)
- [x] Stage 3b: the worktree for stage 4: the existing `feature_slide-offload-efficiency`, or made again
- [x] Stage 4: measured on Board 1, decision 0054, the guide, the demo

## Stage 0: this plan

**Commit message.** `Plan: the offload folder for Efficiency mode`

Done (2026-11-30): this file.

## Stage 1: window levels on the offload folder when the disk is full

**Work.**
- `slide_levels.h`: `KeySet::relocate(p, keepIndex)` (the index kept, the
  file reopened there), a read-ahead floor a set's readers keep
  (`setReadAhead`), a shared read throttle (`ReadThrottle`: bytes a second
  and a wait a request) for files in the offload folder.
- `slide_offload.{h,cpp}`: `OffloadMover::remove` (a file deleted on the
  mover's thread; deletes are done before copies and are not dropped by
  `cancel`), `drainRemoves`.
- `sliding_search.h`: `SlideOffload::whenFull`, `readBytesPerSecond`,
  `readLatencyMs`; no part of a search's name.
- `slide_level_search.h`: `offloadSetup` for a window with `whenFull`;
  `windowMovable`, `offloadWindow` (the moves the need lacks, waited for,
  and those the level after needs, started), `offloadCommit` keeping a
  window level's index; moved window levels held in `awaySets_` and
  deleted through the mover once nothing else holds them; `saveState` and
  `resume` with where each window level is; the parts after the moves.
- `slide_store.h`, `slide_saved.cpp`: `SavedSide::prevAt`, `curAt`;
  `BTSLSV07`; `levelPath`; `tests/check-names.sh` allows `BTSLSV07`.
- CLI: `--slide-offload-when-full`, `--slide-offload-read-mbps`,
  `--slide-offload-latency-ms`; `-h sliding`.

**Tests** (`test_slide_offload.cpp`, `[offload][window]`): the read path
(relocated sets read the same keys, the throttle's rate); the mover's
deletes; a window search on a disk too small for it stops without the
folder and goes on with it to the same meeting and path, level for level,
with levels moved and none of the newest; moved levels read where they
are; the wait; paused with levels moved (`BTSLSV07`), carried on with and
without the setting, and with the folder gone (kept, refused cleanly,
carried on once back); `--slide-window-from-saved` from a full search with
moved levels; leftovers; with `whenFull` off nothing moves. CLI options.
Shown to fail without the change where practical.

**Commit message.** `Slide offload efficiency 1: window levels on the offload folder when the disk is full`

Done (2026-11-30): as planned. `SlideOffload::whenFull`, `readBytesPerSecond`,
`readLatencyMs` (no part of a name: `test_search_names.cpp`).
`LevelSearch`: `offloadSetup` takes a window with `whenFull`; between two
levels `roomLacking(need)` (over the disk the search may take, or under the
free space it leaves) of the next level made at once (or in the parts asked
for) is moved and waited for (`queueWindow`, `offloadWait` now given what to
queue), and the room the level after will lack (the need and the newest
level grown by a move) is moved without waiting, leaving out the levels that
leave the window as the next level is made (`windowMovable(ahead)`: moving
one only held its file while it was copied, measured as a higher local
peak); then `partsFor` as before. `offloadCommit` keeps a window level's
index (`KeySet::relocate(p, true)`), `placeAway` sets the read-ahead floor
(`kOffloadReadAhead`, 4 MB) and the throttle, `awaySets_` and `offloadSweep`
hand the mover the deletes (`OffloadMover::remove`, `drainRemoves`; at the
run's end, after `offloadFinish`, a delete is done at once), and a job holds
a window level while it is copied (`OffloadJob::hold`). `saveState`/`resume`:
`SavedSide::prevAt`, `curAt`, `levelPath`, `BTSLSV07` (BTSLSV03's fields,
the folders, each end's prev and cur places, then its stored ones); a moved
window level is opened there (index read) on resume, and a missing or
unreadable one refuses with why, kept. `convertToWindow` takes prev and cur
through `levelPath`. CLI `--slide-offload-when-full`,
`--slide-offload-read-mbps`, `--slide-offload-latency-ms` (need
`--slide-offload-dir`), `-h sliding`.
Tests: four new cases in `test_slide_offload.cpp` (`[offload][window]`: the
read path with the index kept, `find` and `load` there, the throttle's rate
and round trip, the mover's delete; a window search on a disk it stops on
without the folder (Disk, saved, nothing moved: the case that fails without
the change) meets with it at the same depth with the same count, within that
disk, nothing left in either folder, and finds the same path with its
halves; paused with levels moved (`BTSLSV07`, no end's newest moved) and
carried on with and without the folder set, and with the folder unplugged
(kept, `savedUnread`, carried on once back); a window of 3 and of 6 made
from a full search with moved kept levels); `tests/cli/test_cli.py` (a
window on a 20 KB budget stops, then is carried on with
`--slide-offload-when-full` to the solution; the switches refused without
the folder; the help). Runs: the sliding unit filter in 8 shards 52 s, all
pass; the `[offload][slow]` and `[window][slow]` cases 3 to 6 s each, pass;
ASan on `[offload]` 19 s and its slow cases 9 s, TSan on
`[offload][parallel]` 27 s and the read case, clean; `ctest -R ^cli` 68 s;
`just regress --tier sliding` 99 s, 25/25 match; `just check-names`;
`just check` on the changed sources (57 s), clean. On the tests' small
boards the need told before a level is a margin above what it takes, so the
disk where the search without stops is 1.2 to 1.4 times its peak.

## Stage 2: the disk stop's sizes and the offer

**Work.**
- `SlideSearch::diskStop` (`SlideDiskStop`: need, free, budget or free
  space, what the offload folder could take, whether it would let the
  search go on); the message names the sizes.
- The session keeps it with the run (`slide_.diskStop`), `solve.status`
  gives `slideDiskStop` (null otherwise); the engine setting
  `slideOffloadWhenFull`; `api/*.json`, `gen_api_md.py`, the contract
  calls; the app log line of the settings.
- CLI: after a disk stop the switches to carry on with.

**Tests.** The unit cases of the stop's numbers (a window search and a full
search on a small disk, with and without the folder); the session's
status; contract (`slideDiskStop`, the setting); the CLI's printed switch.

**Commit message.** `Engine: the disk stop's sizes and the offload offer (slideDiskStop, slideOffloadWhenFull)`

Done (2026-11-30): `SlideDiskStop` (`needBytes`, `freeBytes`, `byLimit`,
`movableBytes`, `offloadHelps`) is `SlideSearch::diskStop`, set by
`noteDiskStop` at the two stops before a level (the disk the search may
take, the free space) and passed up from a half; `movableBytes` is
`windowMovableBytes` or `keptMovableBytes`, and `offloadHelps` asks that
the folder was not in use nor found unusable and that moving them gives the
level its room in the most parts it may take (`roomLacking`). The messages
name the sizes: "The search filled the disk space it may use (...): its
next move needs about X more." and "The disk is nearly full: the search's
next move needs about X in DIR, and the disk has Y free. The search stopped
while it could still save itself." (the start of the second kept for the
checks that look for it). `SolveSession::slideDiskStop` (while paused;
cleared as a run begins), `Document::solveSlideDiskStop`, `solve.status`
`slideDiskStop`; the setting `slideOffloadWhenFull` (engine.h,
settings.get/set, `convert_solve`, the log's line), `api/engine.json`,
`api/solve.json`, the offloading phase's text in `types.json`, docs/API.md.
CLI: at a disk stop that the folder would help, the text says "or let it go
on with its older levels in a folder on another disk (slower): run the same
command with --slide-offload-dir DIR --slide-offload-when-full" (only the
switches not given), and `--json` adds `"offload"` with them.
Tests: the window case checks the stop's numbers and `offloadHelps`, the
wait case the kept levels a full search's stop could move; the session's
out-of-disk case `slideDiskStop` (held by the limit, cleared once through);
contract `sliding_disk_stop` (a real stop: 1 KB of disk and memory, its
numbers and the note, null once aborted) and the setting set, cleared,
refused. Not tested end to end: the CLI's hint (the tests' boards make
files of a few hundred bytes, whose need is all margin, so no small board
stops where moving would help); stage 4 shows it on Board 1.
Runs: sliding shards 54 s; `[session]` 67 cases; `[api],[engine]` 36 cases
11 s; `ctest -R ^(contract|cli|api-docs)` 42 s; `just regress --tier
sliding` 25/25; `just check` on the changed sources clean (one
`bugprone-optional-value-conversion` fixed).

## Stage 3: the offer in the app

**Work.** `just app-gen`; `run-questions.ts`: the note at a disk stop with
`slideDiskStop.offload` offers Keep Going (Slower) (choosing the offload
folder when none is set; its free space and the slowdown told), and so
does Continue after it; `settings.ts` and `prefs.ts`: the row "Use it when
the cache disk is full" under the offload folder; the cache manager knows
`BTSLSV07` as the mode's.

**Tests.** `just app-check`, `just app-test` (unit cases of the offer's
text and choices, prefs, the cache manager's signature), the Settings e2e
spec.

**Commit message.** `Slide offload efficiency 3: the app offers the offload folder when the next level won't fit`

Done (2026-11-30): `just app-gen`; `run-questions.ts` `offerOffload`: at the
end of a run (`tellNote`) a paused sliding solve whose `slideDiskStop.offload`
is true gets the dialog "Cache Disk Full" (the note, then
`offload-offer.ts`'s words: what the next move needs and what the disk has,
up to how much would move, the slowdown, and the folder with its free space
or that one is to be chosen) with Stop and Keep Going (Slower) or Choose
Offload Folder…; yes chooses the folder when none is set
(`settings.ts` `chooseOffloadFolder`), turns on the setting and waits until
the engine has it (`useOffloadWhenFull`), then continues the solve.
`askContinue` asks the same first (Cancel, Continue, Keep Going) while the
setting or the folder is missing. Settings ▸ Solver (under the offload
folder's disk rows, shown with a folder): the switch "Use it when the cache
disk is full" (`prefs.ts` `slideOffloadWhenFull`, the one engine setting
that is on or off, in `engineSettingsOf` and `prefsOfEngine`). The cache
manager takes `BTSLSV07` as the mode's. The fake engine's sessions recorded
again (the new setting and `slideDiskStop` in the replies). A map line for
`offload-offer.ts`.
Tests: `offload-offer.test.ts` (sizes in words; the text by the free space
and by the limit, with a folder, none, one not connected);
`cache-files.test.ts` (a `BTSLSV07` search beside one kept with the mode
off is the mode's item, its moved levels with it, deleted together);
`app.test.ts` (the setting both ways); `bridge.test.ts`; `cache.e2e.ts`
(the switch hidden without a folder, turned on, the engine told, reset).
Runs: `just app-check` clean; `just app-test` 71 files, 712 tests, 30 s;
`npx playwright test tests/e2e/cache.e2e.ts` 6 passed, 9 s. Not tested end
to end: the dialog itself (no test board stops where moving would help:
stage 2's note); its words and choices are unit-tested.

## Stage 3b: the worktree for stage 4

Stages 0 to 3 are committed and on main.
- Use the existing worktree
  `/Users/colin/git/shapelogic/feature_slide-offload-efficiency` (branch
  `feature/slide-offload-efficiency`): it holds stage 4's work so far,
  uncommitted (the decision record, ARCHITECTURE.md and the guide's
  pages). Keep it; bring the branch to main's head before going on if
  main has moved, without losing that work.
- If the worktree is gone, make it from main:
  `git -C /Users/colin/git/shapelogic/shapelogic worktree add /Users/colin/git/shapelogic/feature_slide-offload-efficiency -b feature/slide-offload-efficiency main`
  (if the branch is still there, `worktree add` it without `-b`).
- Build there: `just build` (dev), `just build release`, `just app-install`.
- Stage 4 works only in that worktree, never in the main checkout. This
  plan stays in the worktree's `docs/PLAN_REVIEW/`, where stage 4 keeps
  its Status, until it is finished and moves to `docs/PLAN_FINISHED/`.

## Stage 4: measured on Board 1, decision 0054, the guide, the demo

**Work.** Board 1 of "1 to 8 Heart" in Efficiency mode, `--slide-memory-mb
128`, a local disk limit small enough that the window moves levels several
times, the NAS emulated (17 MB/s writes, 9 MB/s reads, 19 ms a request),
each run under about 20 minutes, one at a time: without the folder (where
it stops), with it to a deeper limit, and with no limit (the time without
moves). `tmp/slide-offload-nas.sh` for the user's share. Decision record
0054 with the numbers; ARCHITECTURE.md; the guide; TEST-SUITES.md;
`just site-demo`, `just site-build`.

**Commit message.** `Slide offload efficiency 4: measured on Board 1, decision 0054, the guide`

Done (2026-12-05/06): main merged into the branch (45 commits; the stage 4
work kept; the decision record renumbered 0054, since main's 0051 to 0053
were taken by then, and the "decision 0051" comments, the API texts, the
guide and the plan changed with it). Built dev and release. Measured on
Board 1, 0.6 GB limit, 128 MB memory, the NAS emulated (17 MB/s moves, 9
MB/s reads, 19 ms), depth limit 132, one run at a time (the machine's load
average was 55 to 70 from other sessions, so times are rough):
a (no folder) stopped at 63 + 63 moves after 331 s, "needs about 398 MB
more", peak 721 MB; b (folder, `--slide-offload-when-full`) reached 66 + 65
in 1,129 s (cut at the 20 minute cap), peak local 705 MB, 526 MB on the
folder, 18 files moved, 54.8 s waited; c (no limit) 66 + 66 in 806 s, peak
1,161 MB. b's and c's levels are the same, level for level; a level on the
emulated share took 1.4 to 1.5 times as long (levels 64, 65). `--save` and
`--json` cannot be combined and `--save` prints no per-level log, so the
runs used `--json` (a depth-limited run has no path to lose). A folder on
the search's own disk needs `--slide-offload-same-disk`. The defaults of
`tmp/slide-offload-nas.sh` are 132 and 0.6. Decision 0054 holds the numbers;
ARCHITECTURE.md, the guide, the demo and the site were rebuilt; the sliding
unit filter passed (270 cases, 8 shards, 122 s under load); `just
check-names` and `just app-check` clean.
