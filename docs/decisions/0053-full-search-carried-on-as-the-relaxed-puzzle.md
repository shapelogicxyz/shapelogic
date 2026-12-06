# 0053: A full sliding search carried on as the relaxed puzzle's

**Status:** accepted (2026-12-04); amends decision 0049 ("Saved
searches"); the follow-up at the end (2026-12-04) makes ranked keys the
default of a search with nested slides on a grid and switches such a
search in one pass. `core/shapelogic/solve/slide_cells.{h,cpp}` (`CellModel::
emptyCells`, `wallLevelsFor`), `core/shapelogic/solve/slide_level_search.h`
(`boardFullSaved`, `windowFromBoard`, `windowWrittenAgain`, `recodeLevel`'s
relaxed target, `tableSearch`'s order of the switches, `tableCarry`,
`planCarry`, `carryRoomFor`; `LevelSearch`'s `Side::carriedFrom` and
`wall`, `commonAtCuts`, `firstCommon`, `wallLook`, `guardRefused`,
`sourceDue`, `freeSource`, `takeUpSource`), `core/shapelogic/solve/
slide_store.h` and `slide_saved.cpp` (`RecodedLevel`, `planWindow`,
`WindowPlan`, `convertToWindow`'s `wallLevels`, `SavedSide::carriedFrom`
and `wall`, `SavedSearch::carriedVisited` and `source`, `BTSLSV08`,
`BTSLSV09`, `Merge::droppedFirst`, `freeSavedSource`, `removeSearchFolder`'s
renamed state, `cutShortFolders`), `core/shapelogic/solve/
sliding_search.{h,cpp}` (`SlideSettings::wallExtra`, `keepSaved`,
`thinWall`; `slideSettingsFor`, `joinHalves`'s `movesFit` and `refuseJoin`,
`SlideSearch::wallRepeats`, `carriedFrom`, `carriedVisited`, `freed`;
`slideCarryPlan`, `pendingCarryPlan`, `carrySource`, `SlideCarryProgress`,
`SlideFreed`; the oracle `checkSlideCarriedOn`), `core/shapelogic/solve/
solve_session.cpp` and `solve_session_sliding.cpp` (Abort while a search is
carried on, `abortKeepsFull`, `abortKeptFull`; the notes; `onSlideFreed`),
`api/` (`sliding.resumeAdvice`'s `carryOn` and `carry`, `SolveProgress.
slideCarriedFrom`, `slideRewrite`, `slideFreed`), `cli/`
(`--slide-carry-check`, `--slide-wall-extra`, `--slide-keep-saved`; the
`wall:` and `freed:` lines), `web/src/renderer/solver/carry-text.ts`,
`run-questions.ts`, `search-type.ts`, `web/src/main/cache-files.ts`. The
plan `docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md` holds each stage's record.

## Context
The user's "Abe 1 to 8 Heart", Problem 1 (Board 1, decision 0049's
Context) is paused 208 moves deep after 35 hours: a full search with
nested slides and optimized paths from both ends (decision 0033), every
level kept, every stop of a small piece told apart. 913 GB on the disk
(851 GiB), 212 level files, 140,954,178,084 arrangements visited.

Decision 0049 carried such a search on in Efficiency mode only as the
board's own puzzle: "a relaxed window search is never made from a search
that tells every stop apart" (`slideSettingsFor` turned `relaxed` off with
`windowFromSaved`, `tableSearch` made the window from a saved search only
for a space not relaxed). The reason given was that the board's levels,
told relaxed, are not the relaxed puzzle's levels. That is true, and it
does not matter: the relaxed puzzle can be searched outward from them all
the same, and what it finds is bounded on both sides. So the relaxed
puzzle (a fifth to a third fewer arrangements a level, decision 0049) was
had only by starting over from the first move, about a day to get back to
208 on Board 1.

## Terms
- *The board's search*: the saved search that keeps every level and tells
  every stop apart.
- *Told relaxed*: an arrangement as the relaxed puzzle's key tells it
  (where the blocks are, which cell each small piece is in); a small piece
  alone in a cell with no block loses its stop. *The stops* of a relaxed
  arrangement: the board's arrangements it stands for.
- *The cut* d of an end: how deep the board's search is there. *The
  searched region* K: its levels 0 to d, told relaxed. *The edge* E: its
  level d, told relaxed. *The wall*: the levels below the edge, told
  relaxed, that the first level made after the switch is looked up in.
- *e*: the board's cells with no block (`CellModel::emptyCells`): 1 on 8
  Heart, 2 on 6 Heart.
- DB, DR: the fewest moves of the board, and of the relaxed puzzle. H: the
  moves at the meeting of a carried-on search.

## Decision
**Efficiency mode's Continue on a paused full search makes the Efficiency
mode search itself** where the board has the relaxed puzzle: relaxed,
ranked keys, a window of 3, under the mode's own name, the moves counted on
from d + d'. Where the board has ranked keys and no relaxed puzzle the
switch is the ranked one, and with neither the linked one, as before
(now also under the mode's name, `savedAs` `efficiency`). The relaxed
switch comes before the ranked one and, refused or stopped, never falls
through to it. A search made by the earlier switch (named without the
relaxed puzzle) is carried on as it is. The CLI's switches without
`--slide-relaxed` make the folders they made.

- **The levels taken.** Each end's newest e + 3 + `wallExtra` levels
  (`wallLevelsFor`; `SlideSettings::wallExtra`, CLI `--slide-wall-extra`,
  default 1), or all of them where the end is not that deep: the edge d,
  d - 1 and d - 2 (the window's), and below them the wall to d - e - 2 and
  the guard d - e - 3. Board 1: levels 100 to 104 of each end, 259 GB.
- **Written again relaxed.** Each level is its own file: every key taken
  apart with the saved search's tables, ranked by the relaxed model,
  sorted and merged, equal keys once (`recodeLevel` with a relaxed target:
  fewer arrangements may come out than went in, never more). The levels
  are written the oldest first, in `<name>.making`, renamed once whole; the
  state is `BTSLSV08` (`BTSLSV03`'s, then each end's cut `carriedFrom` and
  its wall, the count the saved search had visited, the offload folders,
  and the record of the saved search to delete). The saved search is only
  read: its state through an input stream, its files by `KeySet::open`
  with `recodeLevel`'s `Keep` guard; a switch cut short removes its own
  `.making` alone.
- **Room first.** The levels' bytes as they are plus twice the largest
  (`carryRoomFor`, against the level search's own disk budget, held to
  leave `diskMinFree` free), or nothing is written and the refusal says
  how much is lacking and which limit holds it. Board 1: 259 + 2 x 32 = 323
  GB. `sliding.resumeAdvice` (`carryOn`, `carry`) and the CLI's
  `--slide-carry-check` give the same numbers from the same function,
  with nothing written.
- **Arrangements the ends already hold in common** (C5 below) are looked
  for while both ends stand at their cuts (`commonAtCuts`): one found is a
  meeting at depths d and d'. Whether it was looked for is told by the
  ends standing at their cuts, not by the state, which is safe across a
  stop since the check reads only levels the state names.
- **The first level of each end** has every arrangement looked up in the
  end's levels below the newest two, the window's and the wall's
  (`wallLook`, `Merge::filter` with `perFilter`, in each pass of a level
  made in parts), the counts kept by the newest level that holds each
  (`Merge::droppedFirst`, `SlideSearch::wallRepeats`) and logged. **The
  guard**: an arrangement found in the oldest level and in no newer one
  ends the search before the level is kept (`guardRefused`: the carried-on
  folder deleted, the full search as it was, the solve paused), with the
  words to carry on with `--slide-wall-extra` one higher (the app: turn the
  mode off and Continue, or Abort and Solve again). Once the level is whole
  and saved the wall's files go (never while the last save names them).
  The wall is never moved to an offload folder.
- **The meeting** is Efficiency mode's (decision 0049's follow-up) with H
  in the place of D, and two rules changed: at a carried-on meeting a half
  in the relaxed puzzle may have no more moves than its end's depth, a half
  on the board any number (`movesFit`), and a whole path on the board, or
  the relaxed path replayed, under H is refused as a saved search that
  cannot be carried on (`refuseJoin`, the meeting kept), never an assert.
  The words: "carried on from move M as the relaxed puzzle: the board's
  fewest moves are at least H", "this solution has H + r, at most r more
  than the fewest", or with r 0 the fewest; never "the relaxed puzzle's
  fewest moves are H". The meeting's state is `BTSLSV09` (`BTSLSV06` with
  the cuts and the count). `visited` is told as its two kinds ("N of them
  before move M, with every stop told apart").
- **The saved search is deleted by the search made from it** once it no
  longer needs it (the user chose this over a prompt on 2026-12-03), for
  every switch Continue makes (relaxed, ranked, linked): at the first save
  after which each end has made a level since the switch (for the relaxed
  switch: its first level, the guard 0, no wall left), once that save is
  whole on the disk; where the ends meet before that, once the path
  through their meeting is joined (`joinHalves`), or for a half that stops
  for the disk. Never once a stop was asked for (looked at again right
  before the deletion begins). Only a folder whose `state.bin` is still
  that search as it was (the problem, the recorded name, every level kept,
  no meeting, the same depths and count) is deleted; anything else is kept
  and told, and one that cannot be read or renamed just now is left for
  another time. `removeSearchFolder` renames `state.bin` first, so a
  deletion cut short leaves no saved search, and a take-up finishes it.
  `SlideSettings::keepSaved` (CLI `--slide-keep-saved`) keeps it, for tests
  and comparisons; the app has no such choice.
- **Abort while a run carries a saved full search on in the mode** (at any
  moment: before the switch, while its levels are written again, in its
  levels, in its halves) throws away only the search carried on and leaves
  the full search, the solve paused (`carrySource`, `abortKeepsFull`),
  while that full search is there. Once it is deleted, and for a solve
  merely paused, Abort throws everything away as ever. Continue with the
  mode off is allowed while the full search is there (the way back from a
  refusal), and refused after.
- **Board 1 stays paused** through every short ending (no room, the guard,
  a failure, a stop, an Abort): it has no uid, and its folders keep their
  names only while the file says it is paused (decision 0044).

## Why it is right
It rests on three things:

- **R1.** The relaxed puzzle's moves from an arrangement are exactly the
  board's moves from each of its stops, told relaxed, forwards and
  backwards (`SlideMover::relaxedAt`; `checkSlideRelaxed`, exhaustive on
  small boards).
- **R2.** The stops of a small piece in a cell with no block are one move
  apart each way, with nothing else in the cell (`CellModel::make` proves
  it from the tables, or the board has no relaxed model). So the depths of
  a relaxed arrangement's stops differ by at most e.
- **R3.** A move is undone in at most two moves (decision 0033: undoing a
  closing move takes two). Measured, not proven, and **true with a
  condition** the oracle found and audit A confirmed: never broken on a
  board with 1 or 2 empty cells (about 1,000 generated boards, 6 Heart,
  Board 1 to 38 moves an end and to 70), and broken only with 3 or more
  empty cells and a block of more than one cell (`turningHeartBoard`: a
  heart holding a domino turns a corner and closes round another; the way
  back is three moves; 91 of 285 such generated boards). A block that turns
  a corner within a move while it holds a piece needs three empty cells.

For one end with cut d (the goal end the same, moves made backwards):

- **C1. The edge is enough** (R2). A move from K that leaves K is a move
  from E: the stop it is made from is one move from an arrangement outside
  K's levels, so d or deeper, and an arrangement of K with a stop that deep
  has one at exactly d. So only E is expanded.
- **C2. The wall has a known depth** (R2, R3). A move from E that lands in
  K lands at d - e - 2 or newer: the stop moved from is at most e levels
  from d, and the move goes back at most 2. Every arrangement of the first
  level is looked up, not only those of one-way moves: the levels below the
  edge are not the relaxed puzzle's levels, so a two-way move can land two
  or more back.
- **C3. From the second level on the window of 3 is what it always is**
  (R3). The first level's stops are all deeper than d, so its two-way moves
  land in K only on E and its one-way moves at d - 1 or newer; the second
  level's one-way moves land in K only on E. After the first level the
  window's own lookups (`subtract` the newest two, one-way moves also
  `stored`) hold all of it; past K the search is a breadth-first search
  from one source.
- **C4. The moves at the meeting are bracketed: DR <= H <= DB** (R1).
  Every arrangement of K is at most d relaxed moves from its end (its path
  on the board, told relaxed), so the path through the meeting is one of
  the relaxed puzzle: DR <= H. The board's shortest path passes level d of
  the start end and level d' of the goal end; told relaxed, the piece
  between them is a path from K to K' of DB - d - d' moves, and the ends,
  level by level, find the shortest such: H <= DB. So H is a lower bound of
  the board's fewest moves, and a path of H moves found on the board has
  the fewest. An end's depth is an upper bound of the relaxed distance, not
  the distance, which is why a relaxed half may have fewer moves than its
  end, and a half on the board too where the meeting lies in an edge.
- **C5. The ends may hold one arrangement already** (R2). The board's
  search has not met, so DB > d + d'. Two stops of one relaxed arrangement,
  one in each end's levels i and j deep, are at most e moves apart, so DB
  <= i + j + e: only pairs with (d - i) + (d' - j) <= e - 1 can share one
  (on 8 Heart the two edges alone). One found is a meeting at d + d', and
  C4 holds for it since DB > d + d'.
- **C6. The ends meet as any two do.** On a shortest path from K to K'
  every arrangement between the ends is outside both regions and at its
  exact distance from each, so the new level of one end holds an
  arrangement of the other's newest level when their depths come to the
  path's length (`step`'s `intersect`), whichever end is expanded.

A wall too thin does nothing wrong, only slow: an arrangement of K taken
for new is expanded again, a second wave behind the first; the meeting and
H stay right. So the wall takes a level more than C2 asks, the guard, and
counts only arrangements found in no newer level (C2 does not forbid a stop
in the guard level of an arrangement a newer level holds too). Where R3
does not hold (3 or more empty cells and a block of more than one cell)
the switch does nothing different: a window that misses a repeat is slow,
never wrong, as it is for Efficiency mode from the first move, and every
engine run there met at the oracle's H.

## Measurements
**The oracle** (`checkSlideCarriedOn`: the board's search in memory from
both ends, cut at pairs of depths, told relaxed, carried on; written apart
from the engine's switch, sharing only the mover and the model). Each claim
is an assertion on boards with e = 1 and e >= 2: 1,773 generated boards and
14,227 pairs of cuts in the tests (0 missed by the edge, 0 outside the
window, 0 leaked through C2's wall, 0 in the guard; first-level repeats at
most 2 levels below the cut, by two-way moves too); the thin-wall control
(a wall of the edge and d - 1 alone) leaks on four boards, all by two-way
moves. The engine's levels equal the oracle's set for set: 368 searches,
about 190 boards, 895 levels; the meeting the oracle's H and arrangement.
Audit A, engine against oracle on boards of its own across e = 1, 2 and 3:
no repeat older than d - 2 on about 1,000 boards with 1 or 2 empty cells
(with 6 Heart and Board 1); R3 broken on 91 of 285 boards with 3 or more
empty cells and a block of more than one cell, and 3 first-level repeats at
d - 3 on those alone; every engine run met at the oracle's H.

| Board | DB | DR | Cuts (start:goal) | H |
|---|---|---|---|---|
| 6 Heart, Problem 1 | 50 | 50 | 7:7, 12:12, 17:17, 22:22, 13:12 | 50 at each, the path 50, proven fewest |
| 6 Heart, Problem 2 | 56 | 55 | 8:8 | 55, the path 56 ("at most 1 more") |
| 6 Heart, Problem 2 | 56 | 55 | 14:14, 19:19, 24:26, 14:15 | 56 at each, the path 56, proven fewest |
| 6 Heart, Problem 3 | 47 | 47 | 7:7, 12:12, 16:16, 21:21, 12:11 | 47 at each, the path 47, proven fewest |
| 8 Heart, Board 1 | ? | ? | 70:70 | not met at 160 |

Release build, MacBook Air M4, ten threads, one run at a time (the plan's
stage 8; logs in `tmp/slide-relaxed-switch/`):

| Run | Result |
|---|---|
| 6 Heart, the 15 runs above, the wall (e = 2: d - 2 to d - 5) | repeats only at d - 2; d - 3, d - 4 and the guard 0 every time; carried on to the path in 2 to 10 s each |
| Board 1, the full search to 140 | 1,099 s, 1.63 x 10^9 visited, the folder 14.6 GB at its most |
| The switch at 140 (levels 66 to 70 of each end) | 57.9 s: 948,469,339 arrangements (4.50 GB) written again as 676,742,064 (2.16 GB), 16.4 million arrangements a second; 0.71 to 0.72 of the arrangements and 0.46 to 0.49 of the bytes stay |
| Carried on to 160 | the levels 2,120 s; the wall at each end's first level: d - 2 9,418,147 two-way (start also 2,071,593 one-way), d - 3 and the guard 0; the full search deleted by itself after the goal end's first level (13.10 GB freed); from the first move to 160: 3,278 s |
| Efficiency mode from the first move to 160 | 3,336 s; its levels 141 to 160 2,536 s |
| A stop and Continue inside the first level | the level made again, the same counts, the full search then deleted by itself |

The carried-on levels from 141 on are 13 to 16% smaller than Efficiency
mode's own at the same depth (0.867 at level 71 to 0.844 at 80), a little
more so with depth, though the edge itself matches the mode's level 70
(0.974 and 0.992). That is C4 level by level: K holds the arrangements
within d moves on the board, the mode's own search those within d relaxed
moves, more of them (relaxed moves are shortcuts), so the carried-on level
n lies between the two searches. It costs less a level, with a meeting that
may come a move or two later than the mode's own. Audit C ran the
carried-on search against the oracle on Board 1 itself (six levels past a
42:42 cut, the wall's counts included): equal. The two ends' wall counts
are equal on Board 1 at every depth tried (a symmetry of its start and goal
in the two-way moves; 6 Heart's ends differ).

**The user's search**, forecast by stage 8 and checked by audit C: the
switch writes about 124 to 141 GB in 1 to 4 hours (not measured at that
size: its levels sort in runs on the disk), the two first levels about 1.1
hours each end; with the full search kept the free disk falls to about 216
GB at its lowest; after both first levels the full search is deleted (913
GB) and the folder is about 100 GB; the disk then allows about 242 to 250
moves (a week or more of levels). Whether the ends meet before then is not
known: H is at most the board's fewest, which are more than 208.

## Consequences
- A full search is no longer a dead end for Efficiency mode: a search begun
  with optimized paths, which keeps every level while it is small, ends and
  says so where there is no solution, and gives its path at once, can be
  carried on in the mode at any depth, from where it is. A late switch
  costs little (on Board 1 the run switched at 140 reached 160 in 3,278 s
  against 3,336 s from the first move in the mode) and bounds better: H
  lies between the relaxed puzzle's fewest and the board's, nearer the
  board's the deeper the cut (6 Heart's Problem 2: 55 from the first move
  and from a cut of 8 an end, 56, the board's fewest, from 14 an end on).
  So the app's advice (Choose Search Type, the guide's "Which search to
  use") is to start with optimized paths and carry on in the mode when the
  search grows large, and to start in the mode only for a search known to
  be very long.
- The wall and its guard watch the one step the argument does not share
  with any search: what the first level is looked up in. The guard has
  stayed 0 on every board and run.
- H is bracketed (DR <= H <= DB) and is said so: "the board's fewest are at
  least H". The path may be a few moves longer than H; the note says how
  many at most, as for the relaxed puzzle.
- The full search is kept through the switch and the first levels, so that
  a refusal, the guard, a stop or an Abort finds it as it was, and is then
  deleted by itself: on Board 1 its 913 GB are more than twice the free
  disk, and keeping it would hold that out of the search's reach. After the
  deletion there is no way back to it.
- What stays measured and not proven: R3, and with it the window of 3
  (decision 0049's guard of the window has a counterexample now,
  `turningHeartBoard`, with 3 empty cells and a block of two; a search with
  no path on such a board, with a window of 3, need not end). The guard
  watches the first step; nothing watches the window after it but the
  window of 4's count where it is run.
- Soft spots: the switch's time at the user's size is a forecast;
  `shapelogic_cli -d` has no Ctrl-C pause for a sliding search (Ctrl-C kills
  it, the level under way is lost, the lock file is taken over by the next
  run). Two that were listed here are gone with the follow-up below: the
  room advice now counts a leftover `<name>.making` as free, as the switch
  removes it first; and a full search saved in ranked keys is carried on as
  the relaxed puzzle's (`windowFromRanked`).
- Saved states: `BTSLSV08` and `BTSLSV09` are new; the record of the saved
  search to delete is their last field, there only while there is one. A
  window of the board's own keys is written as `BTSLSV08` (`09` once met)
  while it has a saved search to delete, and with its own signature again
  after. An earlier version takes them for damaged ones.
- Tests: `[carry]` cases beside their modules' tags in
  `test_slide_cells.cpp` (the oracle on generated boards, the control, the
  R3 counterexample), `test_sliding_saved.cpp` (the levels written relaxed,
  the switch's folder against the oracle, stops and failures at every
  level, the wall and the guard, the meeting and the halves, the deletion
  at every point and after a kill), the session's Continue, Abort and
  notes, the contract (`resumeAdvice`, `slideCarriedFrom`, `slideFreed`),
  the CLI (`--slide-carry-check` writing nothing, the `wall:` and `freed:`
  lines), the web unit tests (`carry-text.test.ts` and the others the plan's
  stage 7 names) and `sliding.e2e.ts`. The fixture
  `tests/data/puzzles/sliding/slide_carried_cells.xmpuzzle` makes a first
  level at each end for the CLI's lines. Board 1 and 6 Heart are scratch
  runs, not fixtures.

## Follow-up (2026-12-04): ranked keys by default, and their switch in one pass
The plan's stage 11, after the switch above and apart from it: for searches
begun from here on. It does nothing for a search saved in other keys (the
user's Board 1 search is switched as above). `slide_cells.{h,cpp}`
(`CellModel::relaxedOf`, `relaxedDivisor`), `slide_level_search.h`
(`triesRanked`, `searchKeyOf`'s ranked row, `nameSpace`, `rankedFullSaved`,
`rankedFullLinked`, `relaxedLevel`, `windowFromRanked`, `carryDiskNeed`,
`carryRoomFor`'s leftover), `slide_saved.cpp` (`leftoverMakingBytes`),
`sliding_search.{h,cpp}` (`SlideSettings::rankedDefault`,
`SlidingOptions::packedKeys`, `kSlideRankedByDefault`, `slideSettingsFor`,
`checkRelaxedOf`), `cli/` (`--slide-packed-keys`).

**The identity.** For every arrangement the board's cell model tells, the
relaxed puzzle's rank is the board's rank divided by the values an empty
cell's digit takes to the power of the empty cells (`stopBase^e`,
`relaxedDivisor`: 4 on 8 Heart, 16 on 6 Heart). `CellModel::rank` numbers,
most significant first, the blocks of several cells, the permutation of the
other cells, each small piece's cell, and last the stop of the small piece
in each empty cell; the relaxed model's rank is the same number without
those last digits. It is not one model read twice: the relaxed puzzle's
search has its own model over its own tables (they hold the loose stops,
decision 0031), and the two agree because nothing above the stops reads a
stop inside a cell, and the tables with and without loose stops number the
cells, the blocks' places and the copies alike. Dividing keeps the order,
so a sorted level of ranks becomes the relaxed puzzle's sorted level with
each key divided and equal neighbors dropped.
Proven by the tests, not argued alone (`checkRelaxedOf`, each rank against
the relaxed search's own `rankOf` of the same positions): over every rank
of the model on 135 generated boards in the quick case and on 1,221 of
1,228 in the slow one (the other 7 over what the moves reach; one empty
cell and several, three and more on 26 and 197 of them, a block of two
cells, copies of blocks and of small pieces, blocks of any shape; 232,195
and 2,226,813 arrangements), 0 differ, 0 refused, 0 out of order, and the
board's count is the relaxed count times the divisor on each; sampled
on the user's boards by what the moves reach from both ends: 6 Heart's
three problems to 16 moves an end (1.57 to 1.74 million arrangements each,
as 0.44 to 0.49 million relaxed) and Board 1 to 36 moves an end (3,605,473
arrangements as 2,305,305): 0 differ. A digit added to `rank` below the
small pieces' cells would break it: the comment at `rank` says so, and
`relaxedLevel` refuses two models whose counts are not in that ratio.

**Decided.**
- *Ranked keys where they fit, by default.* A solve's search with nested
  slides on a grid, without Efficiency mode (`slideSettingsFor` sets
  `SlideSettings::rankedDefault`), keys its arrangements by their rank where
  it goes from both ends on a board with a cell model, from its first move.
  It is then the ranked search by name too: the name `--slide-ranked` gives
  on that board, so either carries the other on. Everywhere else (no cell
  model, a search from the start alone: loose stops, a goal of more than
  one arrangement, moves that cannot be made backwards, `oneEnd`; no nested
  slides; no grid) the search runs and is named exactly as before, to the
  byte: the name follows the keys the search runs in (`searchKeyOf`), where
  `ranked` asked for and not used still names a search of its own.
  `SlidingOptions::packedKeys` (`--slide-packed-keys`) keeps the keys of
  before, for comparisons.
- *A saved search is found first, in the keys it has.* Before anything new
  is begun the attempts look for the start's search under the ranked name
  and then under the name it had before (`triesRanked`, `eachKey`): one
  paused in an earlier version, or with `packedKeys`, is carried on in its
  keys. No name changed, so nothing saved is orphaned.
- *The halves of a path stay as they were.* A half searched with every
  level kept (`HalfMode::Full`, decision 0049's follow-up) runs without the
  default, in the keys and under the names it had: Efficiency mode's
  searches are not changed by this.
- *The switch in one pass* (`windowFromRanked`, `relaxedLevel`). A full
  search in ranked keys is carried on as the relaxed puzzle's by reading
  each of its e + 4 levels an end once, in order: no runs folder, no sort,
  no merge, one thread, a few megabytes of memory, and the room asked is
  the levels' bytes as they are (`carryDiskNeed`). The plan, the wall, the
  state, the deletion of the saved search and Abort are those of the
  switch above, the same code (`convertToWindow`). Where both a ranked and
  an unranked full search of a start are saved, the ranked one is taken, as
  it is where a saved search is carried on as it is.
- *Windows of the board's own keys.* A window of ranked keys is linked to a
  full search in ranked keys (the same keys), also where Efficiency mode
  runs on a board with ranked keys and no relaxed puzzle
  (`rankedFullLinked`). Levels are written again in ranked keys only where
  ranked keys were asked for by name; a window search that is ranked by
  default leaves a search saved in other keys to its keys, linked, as
  `--slide-window N --slide-window-from-saved` always did.
- *The room advice credits what a switch cut short left* (audit C's low
  finding). `convertToWindow` removes a leftover `<name>.making` before it
  asks for room; the advice (`planCarry`, so `sliding.resumeAdvice` and
  `--slide-carry-check`) now counts its bytes as free
  (`leftoverMakingBytes`: files with one name; a link under that name
  counts nothing), so the question no longer says "no room" where the
  switch would go through.

**Measured** (2026-12-04, release build, MacBook Air M4, ten threads, one
run at a time, nothing heavy beside them; Board 1 from its first move to
140 moves with optimized paths and nested slides, `--slide-packed-keys`
against the default; logs `tmp/slide-relaxed-switch/s11-*`; GB are 10^9
bytes):

| | Keys of before (128-bit) | Ranked keys (the default) | |
|---|---|---|---|
| Time to 140 moves | 1,092 s | 1,008 s | 0.92 |
| Arrangements visited, levels | 1,628,861,364 | the same, level for level | |
| The folder at its most | 14.76 GB | 7.07 GB | 0.48 |
| The folder at 140 | 13.10 GB | 7.08 GB | 0.54 |
| Level files (bytes an arrangement) | 9.08 GB (5.57) | 5.10 GB (3.13) | 0.56 |
| Visited sets (bytes an arrangement visited) | 4.03 GB (2.47) | 1.98 GB (1.21) | 0.49 |
| Level 70 of the start end | 567.1 MB (4.66) | 320.3 MB (2.63) | 0.56 |
| Memory at its most (resident) | 5.88 GB | 5.44 GB | 0.93 |
| The switch at 140: time | 60 s (57.9 in stage 8), ten threads | 38 s, one thread | 0.63 |
| The switch: processor time | 1,168 x 10^9 cycles | 154 x 10^9 cycles | 0.13 |
| The switch: memory (resident) | 2.81 GB | 0.11 GB | |
| The switch: read, and room asked | 4.50 GB, 5.64 GB | 2.54 GB, 2.54 GB | |
| The switch: written | 676,742,064 arrangements, 2.16 GB | the same | |

The search in ranked keys is faster, not slower (the plan's limit was 3%
slower), so the default is on. The two switches wrote the same levels: each
of the ten files has the same arrangements and megabytes in both logs, and
the three levels both searches still held afterwards (250,747,771 keys)
were compared key for key: equal. Carried on from the one-pass switch,
each end's first level was stage 8's to the arrangement (87,542,637 and
87,406,015; found again at d - 2: 9,418,147 two-way at each end and
2,071,593 one-way at the start end; d - 3 and the guard 0), and the ranked
full search was deleted by itself after the goal end's first level (7.08 GB
freed). In the unit tests a level made in one pass is, byte for byte, the
file the sorted rewrite makes on one thread of the same level saved in the
other keys (95 levels on 9 boards), and the two switches give the same
state, levels, wall, search and path (8 searches, 61 levels), the oracle's.
Not measured: the one-pass switch on levels of tens of gigabytes (at Board
1's rate, 25 million arrangements a second on one thread, a level of 8
billion takes about five minutes; the levels of an end could be written
side by side, which is not built).

**What changed by default** (for a solve that did not ask for it):
- A new search with nested slides on a grid, from both ends, on a board
  with a cell model, without Efficiency mode: saved under the ranked
  search's name (Board 1: `slide-b3cb7816159081dc`, before
  `slide-a331fd2424d070ab`), its level files and visited sets in 64-bit
  ranks (about half the bytes), its log line "The slide search runs in
  64-bit keys (... ranked: ...)" where it said 128-bit (or 64-bit) keys,
  and the debug line of the board's cell model. Its levels, its moves and
  its path are the same.
- Efficiency mode's Continue on such a search: the switch in one pass (the
  log's "... is written again in the relaxed puzzle's keys in one pass:
  ..." for each level), and `sliding.resumeAdvice`'s `carry.room` (the
  CLI's carry check) is the levels' bytes, not those and twice the
  largest; on a board with ranked keys and no relaxed puzzle the advice is
  `linked` where it was `ranked`.
- `--slide-window N` without `--slide-ranked` (the command line alone): on
  such a board the window search is in ranked keys under the name
  `--slide-window N --slide-ranked` gave; its halves as before.
- A search with the default that is not ranked says why in a debug line
  ("The keys are not ranked, as they are where a board of grid cells is
  searched from both ends: ..."); nothing else of it differs.
- Not changed: every search saved before (found and carried on in its
  keys), every search the default does not reach, Efficiency mode's own
  searches and the halves of their paths, the API, the app's words.
