# 0049: Efficiency mode for long sliding searches

**Status:** accepted; amended 2026-12-04 by decision 0053 (a full search
carried on as the relaxed puzzle's, and deleted once no longer needed);
`core/shapelogic/solve/slide_level_search.h`
(`LevelSearch`'s window, `ageOut`, `SlideOutcome::Met`, `saveMeeting`,
`partsFor`, `partCuts`, `joinParts`, `eachKey`, `tableSearch`'s
`savedForWindow`), `core/shapelogic/solve/sliding_search.{h,cpp}`
(`SlideSettings::window`, `ranked`, `relaxed`, `parts`, `maxDepth`,
`windowFromSaved`, `meetingOnly`; `SlidingOptions::efficiency`,
`efficiencyApplies`, `slideSettingsFor`, `kSlideEfficiencyWindow`;
`findSlidePath`'s `searchSplit`, `joinHalves`, `searchHalf`, `replayPath`;
`SlideMeeting`, `SlideHalfProgress`, `pendingSavedAs`),
`core/shapelogic/solve/slide_cells.{h,cpp}` (`CellModel`),
`core/shapelogic/solve/slide_space.h` (ranked and relaxed keys,
`SlideMover::relaxedAt`), `core/shapelogic/solve/slide_replay.h`
(`replayRelaxed`), `core/shapelogic/solve/slide_store.h` and
`slide_saved.cpp` (`convertToWindow`, `LevelRecode`, `BTSLSV03`,
`BTSLSV04`), `core/shapelogic/solve/solve_session_sliding.cpp`
(Continue in the mode, the notes), `api/types.json`
(`SlidingOptions.efficiency`, `windowFromSaved`, `SolverSettings.efficiency`,
`SolveProgress.slideHalf`, `resumeAdvice.savedAs`), `cli/`
(`--slide-efficiency`, `--slide-window`, `--slide-window-from-saved`,
`--slide-ranked`, `--slide-relaxed`, `--slide-parts`, `--slide-max-depth`,
`--slide-meeting-only`, `--slide-memory-mb`), `web/src/renderer/solver/`
(the Efficiency mode box, Continue's question). The plan
`docs/PLAN_FINISHED/SLIDE-EFFICIENCY-PLAN.md` holds each stage's record.

## Context
The user's "Abe 1 to 8 Heart", Problem 1 (Board 1: a 24 x 18 tray, a 4 x 3
grid of 6 x 6 cells, nine cups, a heart of two cells, ten small pieces and
one empty cell), was paused 208 moves deep after 35 hours and
140,954,178,084 arrangements, with nested slides from both ends (decision
0033), and the disk ran short first. Such a search keeps every level of
both ends twice: as level files for tracing the path back, and merged into
the visited sets for the one-way look-ups. Each level is about 1.14 times
the one before, so the disk and the time a move takes both grow by about
1.9 every 10 moves.

Measured first on a scratch lab to 46 moves an end: a one-way move's
repeat is never more than 2 levels back from the level expanded (decision
0033 gives the reason: undoing a closing move takes two moves); a board of
this kind is one of 8.09 x 10^18 cell arrangements, 63 bits against the
100 of its key; a small piece alone in a cell with no block can be taken
as anywhere in that cell, a third fewer arrangements a level. A model
(`tmp/slide-efficiency/model4.py`, the first version) promised about +50
moves at 1 TB from all of it together.

## Decision
**Efficiency mode, an option of the sliding search** (`SlidingOptions::
efficiency`; the Solver's box "Efficiency mode" beside Optimized paths,
stored with the problem; CLI `--slide-efficiency`). It applies with nested
slides and a grid (`efficiencyApplies`) and then sets, through
`slideSettingsFor`:

- **A window of levels** (`window` 3, `kSlideEfficiencyWindow`): a search
  from both ends keeps each end's newest three levels and nothing else (no
  visited sets, no levels for tracing back); a level that leaves the window
  is deleted. Where the ends meet it ends `Met` with the meeting
  arrangement and the depth of each end, written as its state
  (`BTSLSV04`).
- **The path in two halves**: start to the meeting arrangement and the
  meeting arrangement to the goal, each a far smaller search of its own
  (every level kept; a half that outgrows its room is searched with the
  window and split again), joined with each copy of a piece kept itself.
  The path has the same number of moves as a full search's.
- **Ranked keys** where the board is a board of grid cells (`CellModel`:
  blocks that fill whole cells, small pieces inside one cell each, proven
  from the tables or refused with why): an arrangement is its number among
  those the cells can hold, 64 bits.
- **The relaxed puzzle** where its model holds (`relaxed`): a small piece
  alone in a cell is anywhere in it. Its moves are made both ways
  (`relaxedAt`, checked exhaustively against the board's on small boards).
  Its path is replayed on the board (`replayRelaxed`), a move added where a
  small piece must change stops first: with none added the solution has the
  fewest moves; else the note says it may be up to that many moves longer.
- **Levels made in parts as the disk needs** (`parts` 0): a level is made
  at once while the disk has room, else in the fewest passes (at most 8)
  that fit, each a whole expansion of the level that keeps one range of the
  keys.

With the option off nothing changes: every switch defaults to off, the
same levels, paths, names and text (the regression suite and the tests
prove it). Each part is also a switch of its own for tests and comparisons
(`--slide-window`, `--slide-ranked`, `--slide-relaxed`, `--slide-parts`).

**Saved searches.** A window search has its own state (`BTSLSV03`) and
name (the window, ranked keys and the relaxed puzzle mixed into the
fingerprint whenever asked for), so a normal search never takes one up nor
the reverse; earlier saves stay readable (decisions 0040, 0041). A full
search paused without the mode is carried on in it (Continue asks; CLI
`--slide-window-from-saved`): its newest levels become the window's, hard
links where the volume has them (written again in ranked keys for a
ranked window), and the full search's folder is left as it was through the
switch. (Amended 2026-12-04 by decision 0053: on a board with the relaxed
puzzle the switch makes the relaxed window search itself, each end's newest
levels written again relaxed with a wall below them that the first level
made is looked up in; and the full search is deleted by the search made
from it once that no longer needs it, for every switch. Before, a relaxed
window search was never made from a search that tells every stop apart, and
the full search was left until the solve ended or the user deleted it.)

**The window stays 3.** It looks a one-way move up in the one level
before the newest two, which is where every repeat measured comes. A window
that misses a repeat searches it again: the number of moves found stays
right (each level holds what the full search's holds), but a start with no
path may never end. So the guard is a window of 4, whose oldest level is
the edge: its count stays 0 on every board and depth measured (below). The
CLI refuses a window of 2 with nested slides unless a depth limit is
given.

**The forced save stays.** After its first autosave a window search saves
at every level, since the level that leaves the window is one the last
save names (pin, decision 0040), and keeping it till the cadence's next
save would hold its file on the disk. Measured below at 0.7% of the run, so
it is not made to wait for `SaveCadence`.

**`--slide-max-depth N`** (`SlideSettings::maxDepth`) stops a search
between two levels and saves it, so runs compare at one depth and a search
is carried on with a larger limit.

## Measurements
Release build, MacBook Air M4 (ten threads), the default 2 GB of memory
for the sets, a scratch folder of its own for each search, one run at a
time with nothing beside it. Board 1 from its start, nested slides,
optimized paths, stopped by `--slide-max-depth` at 140, then carried on.
The time is the first run's and the carried-on run's together; the disk
is the search's folder at its most (`du` every 5 s); the levels are the
same in every run, level for level, where the mode is the same.

| Moves | Full search: time | visited | disk | Efficiency mode: time | visited | disk |
|---|---|---|---|---|---|---|
| 140 | 1,144 s | 1.63 x 10^9 | 16.4 GB | 822 s | 1.15 x 10^9 | 1.5 GB |
| 160 | 4,558 s | 6.36 x 10^9 | 56.3 GB | 3,441 s | 4.67 x 10^9 | 7.7 GB |
| 172 | 10,123 s | 14.1 x 10^9 | 109 GB | 7,921 s | 10.6 x 10^9 | 18.2 GB |
| 180 | 17,357 s (4.8 h) | 23.8 x 10^9 | 191 GB | 13,655 s (3.8 h) | 18.2 x 10^9 | 31.0 GB |
| 186 | | | | 20,445 s (5.7 h) | 27.1 x 10^9 | 45.8 GB |

- At 180 moves Efficiency mode took 21% less time and 16% of the disk.
  Its time a level at 90 moves an end was 19% less (846 and 879 s against
  1,051 and 1,085 s); a level costs the same per arrangement either way
  (about 0.65 microseconds), so the time saved is the arrangements saved.
- The relaxed puzzle's levels grow faster than the board's: 0.67 of the
  board's level at 40 moves an end, 0.72 at 70, 0.78 at 90. The third
  fewer arrangements measured at 46 is a fifth at 90.
- Level files at 90 moves an end: 3.87 bytes an arrangement in 128-bit
  keys (6.44 GB for 1.66 billion), 2.98 in the relaxed puzzle's ranked keys
  (3.88 GB for 1.30 billion): 40% fewer bytes a level. The full search's
  folder held 7.4 bytes for each arrangement visited at 180 (its level
  files and four visited sets, 2.3 bytes an arrangement); the window held
  5.26 times its newest level at 186 (30.5 GB).
- Making a level took 2.9 to 3.3 times the level's bytes in Efficiency mode
  (stage 9's 2.4 to 2.9 at 90 moves in all), 4 to 8 in the full search,
  whose visited sets are merged as it goes.
- Memory at its most (RSS): the full search 5.4 GB, Efficiency mode 6.4 GB
  while its newest levels still fit the 2 GB of memory (to about 164 moves)
  and 4.5 GB after.
- The repeats: with window 3 every one-way repeat is found in the window's
  oldest level, 2.0 to 2.1% of the start end's level and 0.17 to 0.21% of
  the goal end's at every depth from 46 to 93 moves an end (the relaxed
  goal end has a few; the board's has none). The window of 4: Efficiency
  mode to 150 (75 + 75) and the board's own puzzle in ranked keys to 124
  (62 + 62), 0 at the edge at every level; window 4 took the same time as
  window 3 to 150 (1,648 against 1,688 s) and 25% more disk (3.9 against
  3.1 GB).
- The forced save: 3.2 to 3.6% of the level time while the newest level is
  in memory (each save writes it), 0.0 to 0.1 s a save (0.25%) once the
  levels are made on the disk; 0.67% of the whole run to 186. The full
  search's saves, by the cadence: 0.07% from 140 to 180.
- 6 Heart's problems with the mode (stage 8): 50, 56 (55 relaxed and 1
  added) and 47 moves, the full search's, in 4.4, 7.7 and 3.1 s against 9,
  19 and 6 s.

The model, corrected with these factors (`tmp/slide-efficiency/model4.py`;
the levels grown by the trend of levels 60 to 90, 1.137 a level at 90 and
1.133 at 104):

| Depth the disk allows | 1 TB | 2 TB | 4 TB |
|---|---|---|---|
| The full search | ~204 | ~216 | ~226 |
| Efficiency mode, levels made at once | ~234 (5 days) | ~246 (11 days) | ~256 (21 days) |
| Efficiency mode, up to 8 parts | ~238 (9 days) | ~250 (23 days) | ~260 (36 days) |

The days are from the first move on this computer. Growth 0.005 lower a
level, which fits the user's count of 140,954,178,084 at 103 + 103 levels,
adds 2 to 4 moves to each. The first model said ~254, ~268 and ~280:
its levels grew more slowly at depth (1.106 a level at 140 moves an end
against 1.125 by the measured trend), and it took the relaxed puzzle to
save a third of the arrangements and ranked keys 44% of the bytes at every
depth, where at 90 moves an end they save a fifth and, with the relaxed
puzzle, 23% of the bytes an arrangement.

Board 1 itself: the full search's folder would be about 1.2 TB at 208
moves; Efficiency mode's about 180 GB, reached in about a day. The paused
search has not met at 208, so its fewest moves are more than 208 (the
relaxed puzzle's may be fewer).

## Consequences
- A long nested search from both ends on a grid takes about a sixth of the
  disk at 180 moves and a fifth less time; at 1 TB it goes about 30 moves
  deeper, and time, not the disk, becomes the limit past about 240 moves.
- A solution of the relaxed puzzle may be a few moves longer than the
  fewest; the note says how many at most. A search with the mode keeps no
  levels for tracing back, so its path is two more searches after the
  meeting (seconds to minutes on 6 and 8 Heart).
- A search with no path, searched with a window, ends as a full search
  does only while every repeat lies within the window; the window of 4 is
  the check, and nothing in the search watches it by itself.
- The mode's saved searches are their own; an earlier version takes them
  for damaged ones (`BTSLSV03`, `BTSLSV04` are new), so going back a
  version loses a paused search in the mode, not the puzzle.
- Tests: `[window]`, `[cells]`, `[relaxed]` and `[parts]` cases in
  `test_sliding.cpp`, `test_sliding_saved.cpp` and `test_slide_cells.cpp`
  (the window and the full search level for level on the fixtures and
  generated boards; the halves' path and copies; the cell rank over every
  arrangement of small boards; the relaxed moves exhaustively both ways;
  the replay; parts 1 to 5; every switch saved and carried on), the CLI's
  options, the session's Continue and notes, the contract calls and the
  Solver's e2e spec. Board 1 itself is no fixture: these runs are scratch.
- Soft spots: the guard of the window is measured, not proven, and on
  Board 1 to 75 moves an end (it has a counterexample since 2026-12-03, a
  board with three empty cells and a block of two whose move takes three to
  undo: decision 0053, R3); the relaxed puzzle's gain shrinks with depth;
  a level made in 8 parts takes 8 times its moves' time, so parts buy about
  4 moves; Efficiency mode's memory is a little higher while its levels
  are in memory.

## Follow-up (2026-11-30): the halves are searched in full mode
Once the window search has met, the two halves of the path (start to the
meeting arrangement x, x to the goal) are now searched as a search without
Efficiency mode's settings would be (`HalfMode::Full` in
`sliding_search.cpp`): the board's own puzzle (not relaxed), no ranked
keys, no window, every level kept for tracing back, each level made at once
(parts 0 becomes 1; a number asked for is kept), from both ends with the
whole's nested slides and optimized paths. A half is about half as deep at
each end, so it is small and quick, and the search space is small enough to
ask for the most exact path through x. The reactive fallback stays: only a
half that ends out of disk or memory is searched again with the window and
the whole's ranked keys and parts (`HalfMode::Windowed`: they make it fit
and leave its moves alone; never the relaxed puzzle, whose moves are
others) and split again, at most `kMaxSplits` deep. A plain
`--slide-window` search's halves are the searches they were (same names,
same levels); with Efficiency mode off nothing changes.

**Where the whole was the relaxed puzzle's.** Then x is a relaxed
arrangement (each small piece alone in a cell at the first stop of its
class there) and a + b = D is the relaxed puzzle's fewest moves, a lower
bound of the board's. The halves on the board are the board's fewest moves
start → x and x → goal, so their path P has at least D moves, and is the
shortest through that one arrangement, not always the board's shortest (x
need not lie on a shortest path of the board). The rule:
- |P| = D: P has the fewest moves (D bounds every path of the board from
  below); nothing more is searched.
- |P| > D: the relaxed puzzle's own halves are searched as well
  (`HalfMode::Relaxed`, every level kept, the earlier builds' halves), their
  path replayed on the board as stage 8 does, and the shorter of the two
  paths is the solution (P on a tie). A relaxed half that outgrows its room
  is not split: P is kept.
- `relaxedMoves` = D and `addedMoves` = r = |solution| − D, whichever path
  it is, so "at most r more than the fewest" is true of it, and r = 0 only
  for a path proven shortest. The session's note, its log line, the CLI's
  `relaxed:` line ("D moves in the relaxed puzzle, r more on the board")
  and `--json` say so; the guide and `-h sliding` say what the halves do.
- So the solution is never longer than the earlier builds' (the relaxed
  halves replayed): equal to it where both are made, and D, which no path
  is under, where P alone is.
- (Amended 2026-12-04.) A search carried on as the relaxed puzzle's from a
  full search (decision 0053) meets at H moves, with DR <= H <= DB: H takes
  the place of D in this rule, a relaxed half has no more moves than its
  end's depth, and what is said of H is that the board's fewest are at
  least H, never that the relaxed puzzle's fewest are H.

Why both and not one: on the generated cell boards the path through x and
the replayed relaxed path each win on some boards. Over the quick and slow
test boards (153 meetings of the relaxed puzzle's search), P had D moves
on 114, the relaxed halves were searched on 39: the replay was shorter on
17, as long on 22; the board's fewest were reached on 151. With the relaxed
halves searched on every board (a scratch build), P was shorter than the
replay on 1 of 153 and the replay shorter on 17. 6 Heart's problem 2 is
one where the replay wins: P 57 moves, the replay 56 (D 55), so 56 as
before.

**Saved.** The meeting is written as `BTSLSV06`: after the pieces kept as
one, three paths (each a count and its states, 0 until made): the first
half on the board, the whole path on the board (kept while the relaxed
halves are searched), and the relaxed puzzle's first half. A pause in any
of the four halves carries on there with nothing made before searched
again. A `BTSLSV04` meeting (written by the earlier, unreleased builds of
this branch) is read as the meeting with nothing of its path made: its
first half was searched with the whole's keys and puzzle and is searched
again on the board. The halves on the board are named without the ranked,
relaxed and window rows, so they never take up a half those builds saved
(relaxed or ranked); such old half folders are not carried on and stay
until the solve ends or the cache manager deletes them. The relaxed
puzzle's halves keep the names they had, being the same searches. The
cache manager lists `BTSLSV06` (and `BTSLSV04`) meetings as the mode's.
The progress (`SlideHalfProgress`, API `slideHalf.moves`) tells 0 moves
for a half on the board at a relaxed meeting (not known until it is
found); the Performance Analysis then leaves the count out.

Measured (release, one run at a time; 6 Heart's three problems with
`--slide-efficiency`, a scratch copy of the user's file): 50, 56 (D 55,
r 1) and 47 moves, as before. The halves alone (from the line saying the
path is made of two halves to the one saying they are joined) took 0.23,
0.67 and 0.19 s against 0.18, 0.27 and 0.17 s before (problem 2 searches
both pairs of halves: P 57, the replay 56); the whole solve 4.8 to 5.0,
8.4 to 8.7 and 3.3 s against 4.6 to 4.7, 8.1 and 3.3 to 3.6 s, of
which the search to the meeting (`--slide-meeting-only`) is 4.6, 8.1 and
3.2 s.
