# 0054: The offload folder for Efficiency mode

**Status:** accepted; amended by decision 0055 (Efficiency mode is no
longer a box: a window of levels is a search keeping only its newest moves,
from Free Disk and Continue or the setting to keep them from the first move;
the offer below is Keep Going (Slower) in the Solver's "Cache Disk Full",
beside Free Disk and Continue). `core/shapelogic/solve/sliding_search.h`
(`SlideOffload::whenFull`, `readBytesPerSecond`, `readLatencyMs`;
`SlideDiskStop`, `SlideSearch::diskStop`), `core/shapelogic/solve/slide_level_search.h`
(`queueWindow`, `windowMovable`, `windowMovableBytes`, `roomLacking`,
`placeAway`, `offloadSweep`, `awaySets_`, `inWindow`, `noteDiskStop`,
`keptMovableBytes`; `offloadCommit` keeping a window level's index; the
window moves in `loop`; `saveState` and `resume` with where each window
level is), `core/shapelogic/solve/slide_levels.h` (`ReadThrottle`,
`KeySet::relocate(p, keepIndex)`, `setReadAhead`, `setThrottle`),
`core/shapelogic/solve/slide_offload.{h,cpp}` (`kOffloadReadAhead`,
`OffloadMover::remove`, `drainRemoves`), `core/shapelogic/solve/slide_store.h`
and `slide_saved.cpp` (`SavedSide::prevAt`, `curAt`, `levelPath`,
`BTSLSV07`), `core/shapelogic/solve/solve_session*.{h,cpp}`
(`slideDiskStop`), `engine/` (the setting `slideOffloadWhenFull`,
`solve.status`'s `slideDiskStop`), `cli/` (`--slide-offload-when-full`,
`--slide-offload-read-mbps`, `--slide-offload-latency-ms`, the switches
printed at a disk stop and `--json`'s `"offload"`),
`web/src/renderer/solver/run-questions.ts` (`offerOffload`),
`offload-offer.ts`, `web/src/renderer/shell/settings.ts`, `prefs.ts`,
`web/src/main/cache-files.ts`. The plan
`docs/PLAN_FINISHED/SLIDE-OFFLOAD-EFFICIENCY-PLAN.md` holds each stage's record.

## Context
Decision 0050 put the levels a full search keeps for tracing back on an
offload folder and left a window of levels (Efficiency mode, decision 0049)
alone: every window level is read again. So a window search stopped, saved,
before a level its disk could not hold, however much room the other disk
had. The user asked for the window's levels to go there too, only when
needed, and for the stop to offer it.

The user's target is a Synology NAS over NFSv3 on 1 GbE: sequential writes
14 to 19 MB/s, sequential reads 9 to 11 MB/s with the cache bypassed,
random 4 KB reads 19 ms each (47 a second), against the SSD's 2,800 MB/s.
Random reads over it would be ruinous; reads in large pieces in order run at
its sequential rate.

With the window of 3 each end has its newest level, the one before, and one
older. A level of end S is made from S's three levels and checked against
the other end O's newest for the meeting. After it is made a level is read
as O's newest (the meeting), as S's newest (expanded, once a pass), not at
all, as S's one before (subtracted), not at all, as S's oldest (the one-way
look-ups), and leaves. Once it is no longer an end's newest it is read at
most twice more, each time once, in key order: the merges read each set by
ranges of keys, a range a thread, in order, and the one-way look-ups walk
forward through their set batch by batch.

## Decision
**A window's older levels go to the offload folder when its disk is full**
(`SlideOffload::whenFull`; the engine's `slideOffloadWhenFull`; Settings ▸
Solver ▸ "Use it when the cache disk is full", under the offload folder's
rows; CLI `--slide-offload-when-full` with `--slide-offload-dir`). Off by
default: moving makes each level slower, so the user is asked first (below).

- **When.** Between two levels, when the search's disk (its budget, its
  share, the free space it leaves, the disk itself) lacks room for the next
  level made at once (`roomLacking`), the window's older levels are copied
  there until that room is moved, and the search waits for them (the phase
  `offloading`, as in 0050). The room the level after will lack (the need
  and the newest level grown by a move) is moved too, without waiting, so
  that at the next level's end the copies are done; not the levels that
  leave the window as the next level is made, which free their room then.
  Moved before more parts: a pass costs a whole expansion, a move mostly the
  network beside the work. With every older level moved the parts the disk
  needs follow as before, and the search stops only when 8 parts do not fit.
- **Which.** Each end's levels before its newest, the oldest ones first
  (read once more) before the ones before the newest (read twice more), the
  larger first. Never an end's newest level: the next level's frontier is
  expanded once a pass (a level in 8 parts would read it 8 times), and the
  other end's newest is the frontier after it. Never the level being made.
- **Read there, never copied back.** A moved level keeps its index in
  memory (`KeySet::relocate(p, true)`), its file opened there, and every
  reader of it brings in at least 4 MB at a time (`kOffloadReadAhead`), so
  each read is a sequential one; a level made in parts reads it once in all.
- **Deleted there by the mover.** A moved level that leaves the window is
  deleted by the mover's thread (`OffloadMover::remove`, `offloadSweep`),
  never on the search's thread, after the next save where the last save
  names it (0050's pin).
- **Saved.** Such a search saves `BTSLSV07`: `BTSLSV03`'s fields, the
  offload folders, and where each end's level before the newest, its newest
  and its older levels are. A window search that moved nothing saves
  `BTSLSV03` as ever. Carried on, a moved level is opened there (its index
  read); one that cannot be found keeps the saved search, says why
  (`savedUnread`) and Continue tries again. `--slide-window-from-saved` of a
  full search with moved levels copies any window level from there.
- **The stop and the offer.** A stop before a level tells why
  (`SlideSearch::diskStop`: the room the next level needs, the room there
  was, what the offload folder could take, whether that would let the
  search go on), and its message the sizes ("its next move needs about X,
  and the disk has Y free"). The engine gives it as `solve.status`'s
  `slideDiskStop` while the solve is paused. The app's note at the stop,
  and Continue after it, offer **Keep Going (Slower)** (**Choose Offload
  Folder…** when none is set), with the folder's free space and the
  slowdown: yes sets the folder and the setting and continues. For a search
  that keeps every level the same offer sets the folder, whose moves of
  kept levels then free the room. The CLI prints the switches to run the
  same command with.
- **A/B switches** for the emulation: `readBytesPerSecond` and
  `readLatencyMs` (`--slide-offload-read-mbps`, `--slide-offload-latency-ms`)
  pace every read of a file in the offload folder on one shared link and
  add a round trip to each.

With `whenFull` off and no offload folder nothing changes: the same levels,
states, names and text.

## Measurements
Board 1 of "1 to 8 Heart" (`tmp/Abe.1 to 8 Heart.xmpuzzle`), Efficiency
mode, `--slide-memory-mb 128`, a disk limit of 0.6 GB, `--slide-max-depth
132` (66 moves from each end), the release build on the MacBook Air M4; the
NAS emulated on the SSD (`--slide-offload-mbps 17 --slide-offload-read-mbps
9 --slide-offload-latency-ms 19`), one run at a time. (The machine's load
average was 55 to 70 from other sessions while these ran, so the times are
rough: the same work took up to twice as long in the last run as in the
first. The arrangement counts and levels are exact.)

| Run | Reached | Time | Local disk, peak | Offload folder | Why it ended |
|---|---|---|---|---|---|
| a. limit 0.6 GB, no folder | 63 + 63 moves, 412,758,529 arrangements | 331 s | 721 MB (du) | none | Disk: its next move needs about 398 MB more; saved |
| b. limit 0.6 GB, folder, `--slide-offload-when-full` | 66 + 65 moves, 50,740,259 in the newest level | 1,129 s at its last level (cut at 1,200 s) | 705 MB (du) | 526 MB of levels there at the end, 18 level files moved, 54.8 s in all waited for the moves | stopped by the 20 minute cap |
| c. no limit | 66 + 66 moves (the depth limit) | 806 s | 1,161 MB (du) | none | the depth limit |

b and c made the same levels: every level's arrangements, reached and new
counts are the same (goal level 65: 44,364,550 arrangements, 1,490,106 new;
start level 66: 50,740,259) so the moves change nothing but the time.
Local disk: a is held to 0.6 GB by its own stop (`du` counts the files being
made); b stays at the same 0.7 GB while going 3 moves deeper at each end than
a; c without a limit holds 0.9 GB at level 66 and 1.16 GB at its most.
Time per level against c (the same level, with c's own noise): level 60
300 s against 371 s (before most moves, the load differing), 64 834 s
against 627 s, 65 1,023 s against 707 s: about 1.4 to 1.5 times as long
once levels are on the emulated share, which the estimate above (1.5 to 1.7)
covers. The 55 s waited for the moves is 5% of b's time: the reads of moved
levels fall in the merges and are the cost. `tmp/slide-offload-nas.sh` runs
the same three on the real share (defaults 132 moves and 0.6 GB).

On the real share (the user's Synology, NFSv3, run on 2026-12-06 with the
machine quiet, load about 2): the share wrote 1 GB at 35 MB/s and read it
back at 5.2 MB/s. The runs, one at a time:

| Run | Reached | Time | Ended by |
|---|---|---|---|
| no limit | 66 + 66 moves | 574 s | the depth limit |
| 0.6 GB, no folder | 63 + 63 moves | 394 s | Disk: the next move needs about 390 MB more; saved |
| 0.6 GB, folder on the share, `--slide-offload-when-full` | 66 + 66 moves, 51,040,795 arrangements in the last level | 894 s | the depth limit |

The search with the folder went the whole 132 moves on a 0.6 GB local disk
(340 MB held at the end, 563 MB of levels on the share, 19 level files moved,
51.7 s in all waited for the moves), 1.56 times the time of the search
without a limit, which has 1.16 GB of local disk. The search that has no
room stops 3 moves short at each end.

## Consequences
- An Efficiency mode search goes past its own disk (on Board 1 at 0.6 GB,
  3 moves at each end in the time allowed, the same levels as without a
  limit), each level slower by what reading its moved levels takes: the
  emulated share of the user's NAS made a level 1.4 to 1.5 times as long
  (levels 64 and 65). The deeper levels the folder reaches are larger, so
  the slowdown grows with them until the folder holds more than the
  window's reads can hide.
- The local disk then holds both ends' newest levels and the making of the
  next one; the NAS holds the rest of the window (about as much again).
- A paused search with window levels on the NAS needs that folder to carry
  on (as 0050's); going back a version loses such a paused search
  (`BTSLSV07` is new).
- Tests: `[offload][window]` cases in `test_slide_offload.cpp` (the read
  path and the throttle; a window search on a disk it stops on without the
  folder meets with it at the same depth and count and finds the same path;
  paused with levels moved, carried on with and without the setting and
  with the folder gone for a while; a window made from a full search with
  moved levels; the stop's numbers), the session's and the contract's disk
  stop, the CLI's switches, the app's offer text, cache manager, prefs and
  Settings e2e.
- Soft spots: the offer's slowdown is a rough figure (the network is not
  measured before it is used); the need told before a level has a margin,
  so on small boards a search stops (and moves) a little early; the reads
  of moved levels fall in the merges and are not overlapped with the
  expansion.
