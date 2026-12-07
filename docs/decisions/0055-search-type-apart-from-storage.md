# 0055: The search type apart from its storage; Free Disk and Continue at the disk stop

**Status:** accepted (2026-12-06); amends decisions 0049 (Efficiency mode
is no longer a box or a type), 0050 (the disk stop's order: parts, the
offload folder, then the switch) and 0053 (the switch is offered at the disk
stop, and may free the full search first); measured on Board 1 by the
plan's stage 7 (2026-12-06). `core/shapelogic/solve/
slide_level_search.h` (`partsFor`, `nextLevelNeed`, `visitedMergeBytes`,
`freeDiskSeen`, `tellParts`; `freeDiskFirst`, `switchRoomFor`,
`switchCarryRoom`, `cutFound`, `boardWindowWhy`; `windowFromWindow`,
`relaxedFromWindowWhy`; `askedFullLinked`, `relaxedAtGoal`; `tellEdge`),
`core/shapelogic/solve/slide_store.h` and `slide_saved.cpp` (`cutForSwitch`,
`cutStateOf`, `WindowPlan::cut`, `BTSLSV10`; `planWindow`'s `fromWindow`,
`SavedSource::window`), `core/shapelogic/solve/sliding_search.{h,cpp}`
(`SlideSettings::parts`, `freeDisk`, `relaxedFromWindow`;
`SlidingOptions::relaxedPuzzle`, `newestOnly`; `freeDiskOffers`,
`SlideFreeDisk`, `freeDiskWindow`, `kSlideFullWindow`, `kSlideEdgeWindow`;
`SlidePartsProgress`, `SlideWindowEdgeProgress`; `windowApplies`,
`windowOptionsOf`, `fullOptionsOf`, `slideRelaxedWhy`), `core/shapelogic/
solve/solve_session_sliding.cpp` (Abort of a cut search, `SlideSavedAs::Cut`,
the notes), `api/` (`SlidingOptions.relaxed`, `newestOnly`, `freeDisk`,
`relaxedFromWindow`; `slideDiskStop.freeDisk`, `freeDiskRelaxed`;
`resumeAdvice`'s `carryWhy`, `carry.freeDisk`, `carry.window`, `savedAs`
"cut"; `SolveProgress.slideParts`, `slideWindowEdge`, `slideFreed.window`;
`sliding.gridAdvice`'s `relaxed`, `relaxedWhy`), `cli/` (`--slide-parts`
0 by default, `--slide-free-disk`, `--slide-relaxed-from-window`; the
`cut:`, `board window:` and `edge:` lines), `web/src/renderer/solver/
switch-offer.ts`, `search-type.ts`, `run-questions.ts`, `settings.ts`,
`boxes.ts`, `run-text.ts`, `performance.ts`, `web/src/renderer/shell/
settings.ts`, `web/src/main/cache-files.ts`. The plan
`docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md` holds each stage's record.

## Context
Decision 0049 made Efficiency mode one box that changed three things at
once: optimized paths' stops searched as the relaxed puzzle, only the
newest moves kept, and keys, parts and halves to keep that small. Decision
0053 let a paused full search be carried on in the mode, but only when the
user ticked the box and pressed Continue, and the switch was refused for
room on a nearly full disk, which is where it helps most: the disk stop's
note said to free disk or raise the disk space, and never named the mode.
On the user's Board 1 of "1 to 8 Heart" at 208 moves the full search holds
913 GB, the switched search about 100 GB (0053's forecast).

Of the three layers only one can cost moves (the relaxed puzzle); one costs
the proof of "no solution" and the path at once (newest moves only); the
rest cost time alone. A box that ties them together asks the user to decide
the answer and the disk at once, before the search shows which it needs.

## Decision
Two things the user sees, kept apart (settled with the user on
2026-12-02):

- **The search type**: what is searched, chosen by the user, the only thing
  that can change the answer. **Full Search**, **Optimized Paths** and,
  with nested slides where the board has the relaxed puzzle, **Relaxed**
  (optimized paths with the relaxed puzzle): three buttons in Choose Search
  Type, and a box **Relaxed puzzle** beside "Automatically use optimized
  paths" in the Search Options, grayed where the board has none
  (`sliding.gridAdvice`'s `relaxed` and `relaxedWhy`).
- **The storage**: how the search is kept, never a type. Every level while
  it fits; a level made in parts when the disk is tight; then the offload
  folder where one is set; then, at the disk stop, **Free Disk and
  Continue** (newest moves only from there), with **Free Disk and Continue
  as Relaxed** as its second button where the board has the relaxed puzzle.
  Keeping only the newest moves from the first move stays a setting
  (Settings ▸ Solver, "Keep only the newest moves from the first move",
  off), for a search known to be very long.

The Efficiency mode box goes. A problem saved with it on reads as
`relaxed`, and with optimized paths and nested slides on a grid also as
`newestOnly` (`SlidingOptions::relaxedPuzzle` and `newestOnly` give the
settings the mode gave, and the mode is the two together where it applies),
so the same search is found under the same name and carried on. The CLI
keeps `--slide-efficiency` as that alias.

The five answers:

1. **Keeping only the newest moves is what a search does when its disk
   fills, not a type.** Asked once at the disk stop, Free Disk and Continue
   the default where it has the room, never done silently (it is one way,
   and gives up ending with "no solution" and the path at once); Settings ▸
   Solver ▸ "When the disk fills: Ask / Switch by itself" (default Ask)
   makes the default switch without asking where it has the room.
2. **The relaxed puzzle offered apart**, at that switch (0053's switch) and
   at a later Continue of a search already keeping its newest moves: there
   the window's 3 levels an end are written again relaxed (one pass from
   ranked keys, a sort from the keys of before) and are the wall, with no
   guard. Offered only where the board has 1 or 2 empty cells (6 Heart, 8
   Heart), where no first-level repeat older than d - 2 was ever found;
   on 3 or more it is refused with why (`relaxedFromWindowWhy`), and Abort
   and Solve as Relaxed is the way. A wall too thin is slow, never wrong
   (0053), but there is no guard to say so, which is why it is held to the
   boards measured.
3. **Newest moves only for the searches the mode did not cover**: the full
   search with nested slides from both ends, yes (answer 4); searches
   without nested slides, no (their thinning already leaves the older
   levels smaller than the newest, so a window buys about a move); searches
   that cannot go from both ends cannot have it.
4. **The full search's switch** at its disk stop keeps a window of 4
   (`kSlideFullWindow`; 3 on a grid), its levels linked to the saved
   search's files. The oldest level's count of one-way repeats (the edge)
   is told in the progress (`SolveProgress.slideWindowEdge`), the log and,
   when ever above 0, the note at the end ("the moves found are right, but
   a start with no solution might not have ended").
5. **Levels made in parts by themselves for every search when the disk is
   tight** (`SlideSettings::parts` 0 by default: `partsFor`, the fewest
   passes up to 8 whose need the disk has free, the merge into a full
   search's visited sets counted undivided). The same levels and names; a
   level that fits is made at once, so a search with room is the same run.
   The status line says so ("Level 212 in 3 parts: the disk is tight").

**Free Disk and Continue** (`SlideSettings::freeDisk`, CLI
`--slide-free-disk` with `--slide-window-from-saved`):
- Where the disk has room for the switch beside the full search it is the
  switch as 0053 built it, nothing deleted first: the full search kept until
  the new search has made a level at each end, Abort going back to it.
- Where it has not, but has once what the switch never reads is gone (the
  visited sets and every level below those it takes: e + 4 an end for the
  relaxed switch, the window's for the others, and their copies in an
  offload folder), the order is: (1) checked, nothing changed; (2) the full
  search's state written again as the cut state (`BTSLSV10`, naming only
  the levels kept, no visited sets), synced before anything is deleted;
  (3) the files it does not name deleted; (4) the switch. A cut state is
  carried on by the switch alone and taken up before a full one, so a stop,
  a kill or a failing disk at any point leaves one search Continue carries
  on. Abort of it throws it away: there is nothing to go back to. The
  question says so.
- Without room even with the cut it is refused, every file as it was, with
  the room it lacks.
- The relaxed switch from a cut search that cannot go on (its guard refuses,
  or the cut kept too few levels for the wall) deletes nothing more and
  carries the search on as the board's own window from the levels kept,
  the note saying so.

**The disk stop tells the switch** by the switch's own room function, never
summed again (`freeDiskOffers`: `SlideDiskStop::freeDisk` and
`freeDiskRelaxed`, each `SlideFreeDisk {helps, cuts, freesBytes, needBytes,
roomBytes, window}`), and `sliding.resumeAdvice` the same for a paused
search; the CLI prints the switches to give, and `--json` adds them. The
app's "Cache Disk Full" goes by those fields: Keep Going (Slower) where the
offload folder helps, Free Disk and Continue (the default where it helps,
else grayed with "Needs about X more disk"), Free Disk and Continue as
Relaxed, Stop. "Start Over in Efficiency Mode" is not offered: a late
switch costs little and bounds better (0053).

## Why it is right
- The type is the one thing that changes what is found, so it is the one
  thing chosen before the search; the storage is chosen when the disk makes
  it matter, by which time the search has shown how long it is. A search
  that never fills the disk never meets the question and keeps its proof
  and its path at once.
- Parts first, then the offload folder, then the switch: each later step
  gives up more (time, then a network's time, then the proof), so each is
  reached only when the one before cannot help. (For a search that already
  keeps only its newest moves, with the offload folder's "Use it when the
  cache disk is full" on, decision 0054 moves the window's older levels
  before more parts: there a pass reads the frontier again, while a move
  costs mostly the network beside the work. The order above is that of a
  search keeping every level, and of the disk stop's offers.)
- The cut deletes only what the switch never reads (0053's C1 and C2 name
  the levels it reads: the edge and the wall below it), and the cut state
  is on the disk before the first deletion, so every point of the order is
  a search that one command carries on.
- The offers are the switch's own sums (`switchRoomFor` through
  `slideCarryPlan`), so what the question says is what the switch does: the
  unit tests check, on every disk from a byte below the smallest it helps on
  to a byte below the smallest it has room beside on, that the offer and
  the switch agree (refused, cut, made beside), apart by `freesBytes`
  exactly.

## Measurements
From the stages (release and dev builds, MacBook Air M4, one run at a time;
the plan's Done paragraphs have each run):
- Parts: a full search on disks of 13 tenths down of what it took made at
  once goes further with parts left to the disk; on the largest it reaches
  its end in parts with the same levels, arrangements and path, with and
  without an offload folder; with room the level files are byte for byte
  those of every level made at once. The regression suite's 25 sliding runs
  match with parts on by default.
- Free Disk and Continue: on the deep cell board (relaxed switch), the
  settled heart board (linked window) and the walked cell board 4 (the
  guard's way out), the cut reaches the same levels, wall, meeting and path
  as the switch with room, and the oracle's meeting (`checkSlideCarriedOn`);
  a stop, an abort, a kill and a failing disk at each step leave one search
  that a plain run carries on.
- The window of 4: `layers_blocks` (104 moves), `test_sliding_nested` (47),
  `carried_cells` (10), `relaxed_heart` (3), `shorter_path` and
  `caterpillar` (2), from the first move and switched by links at a disk
  stop near 3/5 of their moves: the full search's moves, the edge 0.
  `turningHeartBoard` (3 empty cells, a block of two) with a window of 4
  counts repeats at the edge and tells them.
- The later relaxed switch against the oracle with a wall of the window's 3
  levels and no guard: 21 runs in the quick case and 255 searches (656
  levels) on the generated boards of 1 and 2 empty cells in the slow one,
  set for set to the meeting, nothing leaked.

**Board 1** (the plan's stage 7, 2026-12-06): "1 to 8 Heart", Problem 1,
a scratch copy; release build, MacBook Air M4, ten threads, one run at a
time, `SHAPELOGIC_SLIDE_DIR` a scratch folder; nested slides and optimized
paths, so the full search keeps every level in ranked keys (the default);
a disk budget of 4 GB (`--slide-disk-gb 4`). Another session's CLI had
taken about 8 cores until a minute before the first run; nothing else ran
beside these (the load average 15 to 33 during them is their own threads).
GB are 10^9 bytes; "the folder" is the scratch folder, both searches in it.

| Run | Moves | Time | The folder at its most | After |
|---|---|---|---|---|
| 1. The full search to its disk stop | 132 (66 + 66) | 736 s (5,703 s of processor) | 4.83 GB | 3.84 GB (137 files) |
| 2. Free Disk and Continue as Relaxed (`--slide-window 3 --slide-ranked --slide-relaxed --slide-window-from-saved --slide-free-disk`), held to 134 | 134 (68 + 66) | 113 s: the switch about 26 s, two start levels 42 s and 45 s | 5.21 GB | 5.03 GB (the full search kept: the goal end had made no level yet) |
| 3. Carried on to 144 | 144 (72 + 72) | 576 s, ten levels of 46 to 72 s | 5.15 GB | 1.79 GB (the full search deleted by itself after the goal end's first level, 3.84 GB freed) |
| 4. Free Disk and Continue without the relaxed puzzle (`--slide-window 3 --slide-window-from-saved --slide-free-disk`), from a copy of run 1's search, to 136 | 136 (68 + 68) | 206 s: the switch links, four levels of 47 to 55 s | 4.25 GB | 1.33 GB (the full search deleted after the goal end's first level, 3.12 GB freed) |

What the stop offered against what the switch did:

| | `freeDisk` (window of 3, linked) | `freeDiskRelaxed` |
|---|---|---|
| Offered: helps, cuts | yes, no | yes, no |
| Offered: `needBytes` (writes + the first level after) | 0.39 GB (0 + 0.39) | 1.90 GB (1.51 + 0.39) |
| Did: written by the switch | nothing (7 files linked, 1.02 GB) | 10 levels, 1.27 GB (1.51 GB as they were: 0.84 of the bytes, 0.705 to 0.721 of the arrangements) |
| Did: the first level after, made in at most | 0.22 GB | 0.18 GB |
| Offered: `freesBytes` (what a cut would delete) | 2.82 GB: the 3.84 GB less the window's 3 levels an end (1.02 GB), exactly | 2.34 GB: less the 5 levels an end it takes (1.51 GB), exactly |
| `roomBytes` | 4.00 GB | 4.00 GB |

- The offers never said less than the switch took: the relaxed switch's
  writes are counted as the levels' bytes as they are (`carryDiskNeed`),
  and came to 0.84 of that; the first level's need (0.39 GB) is the next
  level's estimate, and the level took 0.18 to 0.22 GB to make.
- The cut was not exercised on Board 1. A disk budget holds each search's
  own folder (`searchDiskFor`), so the switch had its own 4 GB beside the
  full search's 3.84 GB and both offers had room without deleting anything
  first; the cut happens where the disk itself is short, which a scratch
  run on a disk of 1.2 TB free cannot make without filling it. The cut's
  sums are the same function (`switchRoomFor`), and the unit tests cut on a
  pretended disk.
- The wall (relaxed switch, e = 1: levels 62 to 66 an end): each end's
  first level found 5,470,180 two-way repeats at d - 2 (the start end also
  1,263,459 one-way), 90,852 in d - 3 that a newer level holds too, and 0
  found first at d - 3 or in the guard: the pattern of 0053 at a cut of 70
  (9,418,147 at d - 2, equal at the two ends). No arrangement both ends
  held at their cuts.
- The relaxed levels are smaller as the search goes: at 68 an end 58.8
  million arrangements against 93.1 million in the window without the
  relaxed puzzle (0.63), the level 42 to 45 s against 47 to 55 s. The
  full search's folder went from 3.84 GB to 1.79 GB at 144 moves (relaxed)
  and to 1.33 GB at 136 (not relaxed).
- Against the forecasts: decision 0053's ranked full search reached 140 in
  1,008 s (7.07 GB at its most); here 132 in 736 s. Its one-pass switch at
  140 read 2.54 GB in 38 s on one thread; here 1.51 GB in about 26 s (with
  the setup), the same rate within the timing. Its arrangements kept, 0.71
  to 0.72, match 0.705 to 0.721 here. The deletion came where 0053 says,
  after the goal end's first level, in both switches.

## Consequences
- The app asks the storage question once, at the disk stop, where the
  answer is known; a search that fits is never asked.
- Free Disk and Continue may delete most of a full search before the switch,
  with no way back; the question says so, and Abort of a cut search throws
  it away. The Cache Manager lists a cut search as the problem's, "being
  switched".
- Saved states: `BTSLSV10` (the cut state) is new and listed in
  `tests/check-names.sh`; the state of a search made from a window search
  records the source's window (markers 3 and 4). An earlier version takes
  them for damaged ones.
- The engine offers Free Disk and Continue at the disk stop of every search
  that keeps every level from both ends with nested slides, the full search
  without a grid included (window of 4).
- What stays measured and not proven: R3 (0053), and with it the window of
  3 and the later relaxed switch's wall without a guard on boards of 1 or 2
  empty cells; the window of 4's edge count watches the full search's
  window as it goes.
- Soft spots: the cut was measured only on pretended disks (Board 1's
  budget gives the switch its own room); the switch's time and room at the
  user's size (913 GB at 208 moves) are still 0053's forecast, scaled by the
  runs above; the room of the copying switch (`copySavedLevels`) was not
  tried on a disk that needs the cut.
