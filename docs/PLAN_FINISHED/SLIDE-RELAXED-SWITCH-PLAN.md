# Plan: carrying a full search on as the relaxed puzzle's, without starting over

## Context

Written on 2026-12-02, on main at 6bffdc7, for the user's request: the
paused search of "Abe 1 to 8 Heart", Problem 1 (Board 1) keeps every level
and tells every stop apart; make it into an Efficiency mode search (the
relaxed puzzle, ranked keys, a window of levels) from where it is, so that
the 35 hours it took are not searched again. The number of moves need not
be the fewest: what is wanted first is an arrangement where the two ends
meet, from which the path is searched fresh as two halves.

Today (decision 0049):
- Efficiency mode carries a paused full search on only as the board's own
  puzzle: `slideSettingsFor` (`sliding_search.cpp`) sets `s.relaxed =
  !options.windowFromSaved`, and `tableSearch` (`slide_level_search.h`)
  makes the window from a saved search only `if (space.ranked &&
  !space.relaxed)`. The reason given: "its levels are not those of a search
  that tells every stop".
- So the relaxed puzzle, which is a fifth to a third fewer arrangements a
  level, is had only by starting over from the first move.

That reason is true and does not matter. The levels of the board's search,
told relaxed, are not the relaxed puzzle's levels; but the relaxed puzzle
can be searched outward from them all the same, and what it finds is
bounded on both sides (below). A scratch test proved it on 6 Heart and on
the first 38 levels of Board 1 (`tmp/slide-relax-convert/` in the main
checkout, git-ignored: `hybrid.cpp`, `build.sh`, the logs).

The user's saved search (read on 2026-12-02, nothing changed):
- `~/Library/Application Support/ShapeLogic/sliding/slide-a331fd2424d070ab`,
  851 GB, 212 level files and `state.bin`; both ends 104 moves deep (208),
  140,954,178,084 arrangements; 412 GB free on the volume.
- Its newest levels, start end / goal end: level 104 32.1 / 31.9 GB, 103
  28.7 / 28.6, 102 25.6 / 25.7, 101 22.9 / 22.9, 100 20.4 / 20.5. At 3.87
  bytes an arrangement (decision 0049) level 104 is about 8.3 billion
  arrangements an end.

Starting over in Efficiency mode would take about a day to reach 208 again
(decision 0049).

## Terms

- **The board's search**: the saved search that keeps every level and
  tells every stop apart (a full search, from both ends, nested slides).
- **Told relaxed**: an arrangement of the board as the relaxed puzzle's
  key tells it (`CellModel`'s relaxed rank, `SlideSpace::rankOf` of a
  relaxed space): where the blocks are and which cell each small piece is
  in. A small piece alone in a cell with no block loses its stop.
- **The stops of a relaxed arrangement**: the arrangements of the board it
  stands for (the same but for where such small pieces sit in their
  cells).
- **The cut** d of an end: how deep the board's search is there (104).
- **The searched region** K of an end: every arrangement of its levels 0
  to d, told relaxed.
- **The edge** E of an end: the arrangements of its level d, told relaxed.
- **The wall**: the levels below the edge, told relaxed, that the first
  level made after the switch is looked up in.
- **Carried on**: the relaxed puzzle searched outward from K as one source:
  N1 = the moves of E not in K, N2 = the moves of N1 not seen, and so on,
  from both ends, until they meet.
- **e**: the number of the board's cells with no block (`CellModel`'s
  empty cells): 1 on 8 Heart, 2 on 6 Heart.
- **DB**, **DR**: the fewest moves of the board, and of the relaxed puzzle.
- **H**: the moves at the meeting of a carried-on search (the start end's
  depth and the goal end's).

## Why it is right

It rests on three things the code already has:

- **R1.** The relaxed puzzle's moves from an arrangement are exactly the
  board's moves from each of its stops, each told relaxed, forwards and
  backwards (`SlideMover::relaxedAt`; `checkSlideRelaxed` proves it
  exhaustively on small boards: `notOfTheBoard`, `missingOfTheBoard`,
  `backMissing`, `backExtra` all 0).
- **R2.** The stops of a small piece in a cell with no block are one move
  apart, each way, with nothing else in the cell (`CellModel::make` proves
  it from the tables or the board has no relaxed model).
- **R3.** (Condition found by audit A: never broken on 1 or 2 empty cells; broken only with 3 or more empty cells and a block of more than one cell.) A move is undone in at most two moves ("undoing a closing move
  takes two moves", decision 0033). Measured, not proven: it is what the
  window of 3 already rests on (decision 0049, "The window stays 3").

What follows, for one end with cut d (the goal end the same, with the
moves made backwards):

- **C1. The edge is enough.** A move from K that leaves K is a move from E.
  (The stop it is made from is one move from an arrangement outside K's
  levels, so d or deeper; an arrangement of K with a stop that deep has one
  at exactly d by R2, the depth changing by at most one from stop to
  stop.) So only E is expanded.
- **C2. The wall has a known depth.** A move from E that lands in K lands
  on an arrangement whose newest level is d - e - 2 or newer: the stop
  moved from is at most e levels from d (R2, e small pieces at most), and
  the move goes back at most 2 (R3). A move that can be undone by a move
  lands at d - e - 1 or newer; only one-way moves reach d - e - 2. So the
  first level made is looked up in levels d down to d - e - 2, and every
  arrangement of it, not only those of one-way moves: the levels below the
  edge are not the relaxed puzzle's levels, so a two-way move can land two
  or more back.
- **C3. From the second level on the window of 3 is what it always is.**
  N1's stops are all deeper than d, so its two-way moves land in K only on
  E, and its one-way moves at d - 1 or newer; N2's one-way moves land in K
  only on E. With E as the newest level, level d - 1 the one before, and
  d - 2 before that, the levels the ordinary step looks in (`step`:
  `subtract = {cur, prev}`, one-way moves also in `stored`) hold all of
  that. Past K the search is a breadth-first search from one source, and
  R3 gives the window as for any.
- **C4. The moves at the meeting are bracketed: DR <= H <= DB.** Every
  arrangement of K is at most d relaxed moves from the end (its path on
  the board, told relaxed), so the path through the meeting is a path of
  the relaxed puzzle: DR <= H. And the board's shortest path passes level d
  of the start end and level d' of the goal end; told relaxed, the piece
  of it between them is a path from K to K' of DB - d - d' moves, and the
  two ends, level by level, find the shortest such: H <= DB. So H is a
  lower bound of the board's fewest moves, as the relaxed puzzle's D is in
  decision 0049's follow-up, and a path of H moves found on the board has
  the fewest.
- **C5. The ends may hold one arrangement already.** The board's search
  has not met, so DB > d + d'. Two stops of one relaxed arrangement, one
  in each end's levels (i and j deep), are at most e moves apart, so DB <=
  i + j + e: only pairs of levels with (d - i) + (d' - j) <= e - 1 can
  share one. On 8 Heart that is the two edges alone. Such a pair is looked
  for before the first level is made, and is a meeting at once.
- **C6. The ends meet as any two do.** On a shortest path from K to K'
  every arrangement between the ends is outside both regions and is at its
  exact distance from each, so the new level of one end holds an
  arrangement of the other's newest level when their depths come to the
  path's length (`step`'s `intersect`), whichever end is expanded.

What a too-thin wall would do: nothing wrong, but slow. An arrangement
inside K taken for new is expanded, and its moves after it: a second wave
that searches the region again behind the first. The meeting and H stay
right. So the wall takes one level more than C2 asks, as a guard, and the
count found in that level must be 0.

## What was measured

`tmp/slide-relax-convert/hybrid.cpp` (main checkout): the board's own
search in memory from both ends, cut, told relaxed, carried on; every
repeat's level counted; a window of three levels emulated; DB and DR
searched for comparison.

| Board | DB | DR | Cuts (start:goal) | H |
|---|---|---|---|---|
| 6 Heart, Problem 1 | 50 | 50 | 8, 14, 20, 24, 12:22 | 50 at each |
| 6 Heart, Problem 2 | 56 | 55 | 10 | 55 |
| 6 Heart, Problem 2 | 56 | 55 | 18, 24, 27, 14:25 | 56 at each |
| 6 Heart, Problem 3 | 47 | 47 | 10, 16, 22, 9:20 | 47 at each |
| 8 Heart, Board 1 | ? | ? | 10 to 38, 30:38, five levels past each | not met (too shallow) |

In every run, both ends:
- no arrangement outside K was reached from K and not from E (C1);
- the first level's repeats in K lay in the levels d, d - 1 and d - 2
  only: none at d - 3 or older, though C2 allows d - 3 on 8 Heart and
  d - 4 on 6 Heart (about 5% of them at d - 2 on Board 1 at 38);
- a good share of those at d - 2 were at the goal end, which has no
  one-way moves on these boards: two-way moves, which the ordinary step
  would not look up there (C2's "every arrangement");
- the second level's repeats in K were at d and d - 1, the third's at d,
  none after; past K no repeat was more than 2 levels back (C3);
- a relaxed arrangement's stops were 0 or 1 levels apart on Board 1, 0 to 2
  on 6 Heart (R2 with e);
- on Board 1 at 38 moves an end E was 0.70 of the board's level and 1.06
  of the relaxed puzzle's own level 38; N1 was 1.15 of E. So a carried-on
  search costs what Efficiency mode from the start costs a level, about a
  third of a level ahead.

Not measured: Board 1 past 38 moves an end; the speed of writing a level
again relaxed; anything in the engine.

## What is built

1. **Efficiency mode's Continue makes the relaxed search.** On a paused
   full search (both ends, nested slides, a grid) of a board that has the
   relaxed puzzle, "carry on in Efficiency mode" (`windowFromSaved` with
   `efficiency`) now makes the Efficiency mode search itself: relaxed,
   ranked, window 3. Where the board has ranked keys but no relaxed puzzle,
   or no cell model, the switch is today's (ranked window, or linked
   levels). The CLI's own switches still make each (`--slide-window 3
   --slide-ranked --slide-window-from-saved` without `--slide-relaxed` is
   today's switch), for the tests and comparisons.
2. **The levels taken.** Each end's newest e + 4 levels, or all of them
   when it is not that deep (then K is whole and there is no guard to
   keep): d (the edge), d - 1, d - 2, and the wall's others d - 3 to
   d - e - 3, the last of them the guard. Board 1: levels 100 to 104 of
   each end, 259 GB read, about 67 billion arrangements.
   `SlideSettings::wallExtra` (CLI `--slide-wall-extra N`, default 1: the
   guard) takes N levels past d - e - 2.
3. **Written again relaxed.** Each level is its own file: every key taken
   apart with the saved search's tables and ranked by the relaxed model,
   sorted and merged, equal keys once (`recodeLevel`, which today insists
   that as many keys come out as went in). An arrangement in two of the
   levels stays in both: it costs its bytes and nothing else, and the edge
   must hold every arrangement with a stop in level d (C1). The saved
   search's files are only read (`recodeLevel`'s `Keep`).
4. **The folder and its state.** The search is the Efficiency mode search
   of the start under that search's own name (window 3, ranked, relaxed):
   once made it is carried on as any Efficiency mode search, and a later
   Solve in the mode finds it. Its state is a new signature (the next free
   `BTSLSV` number; `tests/check-names.sh` lists them) that adds, to
   `BTSLSV03`'s: for each end the cut it was carried on from
   (`carriedFrom`, 0 for a search that was not) and the wall's files not
   yet used (`wall`: level and name, the oldest first). The ends' depths
   stay d and d', so the moves count on from 208. `visited` carries the
   board's count on and then counts relaxed arrangements: a sum of two
   kinds, told as such where it is shown. Made in `<name>.making` and
   renamed, as today: a stop or a failure leaves nothing of it and the
   saved search as it was.
5. **Arrangements the ends already share** (C5) are looked for when the
   state is first taken up with a wall at both ends: each pair of levels
   (i, j) with (d - i) + (d' - j) <= e - 1, by a merge with `intersect`. One
   found is a meeting at depths d and d' (an upper bound of the pair's own
   i + j: the bracket of C4 holds for d + d', since DB > d + d').
6. **The first level of each end** is made as any (`step`), but every
   arrangement of it, not only those of one-way moves, is looked up in
   `stored` and the wall's levels (`Merge::filter` with `perFilter` on the
   level's own merge). The count found in each level is logged. If the
   guard's count is not 0 the search ends before the level is kept
   (`SlideOutcome::Disk`'s kin: a refusal with why, the carried-on folder
   deleted, the saved search as it was), and says to carry on with
   `--slide-wall-extra` one higher. Once the level is whole the wall's
   files go and the state names none. A stop before that keeps the wall:
   the level is made again when the search is carried on. The wall's
   levels are never moved to an offload folder. A level made in parts
   looks the wall up in each pass.
7. **Room.** Before anything is written: the levels' bytes as they are,
   plus twice the largest (`recodeDiskNeed`; a relaxed level is smaller
   than its source), against the disk the search may take. Refused with
   how much it lacks, nothing written. Board 1: 259 + 64 = 323 GB against
   412 GB free.
8. **The meeting and the path** are Efficiency mode's (decision 0049's
   follow-up): the halves on the board through the meeting arrangement;
   where they come to more than H, the relaxed puzzle's halves replayed,
   and the shorter kept. H takes the place of D in the rule: |P| = H is a
   path of the fewest moves (C4), and "at most |P| - H more than the
   fewest" is true of any other. Only the words change: a carried-on
   search never says "the relaxed puzzle's fewest moves" of H (it is at
   least that), but "the board's fewest are at least H". The meeting's
   state (`BTSLSV06`'s kin, the next free number) carries `carriedFrom`
   for those words.
9. **Told.** The log at the switch: the saved search, each end's cut, the
   levels written again with bytes before and after, the time. At each
   end's first level: the repeats by level and the guard's 0. At the
   meeting and in the solve's note: the words of 8. The API gets one field,
   the cut of each end where a search was carried on (`slideCarriedFrom`
   beside `slideHalf`; `sliding.resumeAdvice` tells whether the switch
   would be the relaxed one, and the room it needs). The CLI has a
   read-only question, `--slide-carry-check`: for a paused full search,
   the folder found, each end's depth, the levels it would write again and
   their bytes, the room needed and free, and nothing written.
10. **The app.** Continue's question on a paused full search with the box
    ticked says what the switch now is (the relaxed puzzle from move N,
    the levels written again, the disk and the time expected, the saved
    search deleted by itself once it is no longer needed: item 13). After it the
    search is an Efficiency mode search everywhere (`savedAs`
    `efficiency`), with "carried on from move N" in its Details line and
    Performance Analysis.

11. **The advice the app gives** (stage 7, the guide in stage 9): the
    Choose Search Type dialog and the guide say how the types fit together
    (the next section): that Efficiency mode can be switched to later from
    a paused optimized-paths search at little cost, and that it is the
    type to start in only for a search known to be very long.
12. **Optimized paths in compact keys, and the switch as one pass** (stage
    11, after the user's run and apart from it). A search with nested
    slides on a grid, from both ends, on a board with a cell model, keys
    its arrangements by their rank from its first move, Efficiency mode or
    not (today only the mode does; `--slide-ranked` is the switch). The
    relaxed rank is that rank divided by a constant (`CellModel::rank`:
    the stops in the empty cells are its last digits, `stopBase_` each),
    and dividing keeps the order: a sorted level of such a search becomes
    the relaxed level in one pass, each key divided and equal neighbors
    dropped, with no runs, no sort and no merge. The switch of such a
    search reads its e + 4 levels an end once. Its files are also smaller
    from the first move (decision 0049: 3.87 bytes an arrangement in
    128-bit keys; ranked keys take about a quarter less). A search saved
    in the old keys is carried on in them, and switched as stages 2 to 4
    build it: this does nothing for the user's Board 1 search.
13. **The saved search deleted once it is no longer needed** (stage 6b;
    the user chose this over a prompt on 2026-12-03). The search that
    kept every level is kept through the switch and the first levels, so
    that a refusal, a guard hit, a stop or an Abort finds it as it was
    (stage 6's Abort). It is deleted by the carried-on search itself, with
    its offload folders, at the first save after which the carried-on
    search's state names no file of it and holds no wall: each end has
    made its first level after the switch with the guard at 0, or, at a
    meeting, the path joined. From then on nothing reads it, and keeping
    it would only hold its disk (851 GB for Board 1, more than twice the
    free disk today) out of the search's reach. Before deleting, its
    `state.bin` is read: the same problem, the name the switch recorded in
    the carried-on state, no window, no meeting; anything else is kept and
    the log says why. A crash between that save and the deletion is
    finished at the next take-up. The same holds for every carry-on
    Continue makes (the ranked and linked windows too: a linked window's
    files are its own names of the same data, so deleting the old names
    frees only what the window does not hold). `SlideSettings::keepSaved`
    (CLI `--slide-keep-saved`) keeps it, for the tests and comparisons; the
    app has no such choice. The log, the solve's note and the progress say
    what was deleted and how much it freed; the app shows it (stage 7).
    Abort after the deletion is Abort as ever: the paused search it went
    back to is gone. On the earlier switch plan's branch
    (`feature/slide-switch`, built and not merged) Free Disk and Continue
    deletes the full search at the switch itself (`replaceSaved`); stage 9
    makes the two one rule when the branches meet.

With `windowFromSaved` off nothing changes through stage 10: every search,
name, level, state and text is what it was (the regression suite and the
`[window]`, `[relaxed]` tests prove it). A search carried on by today's
switch (a ranked or linked window, `savedAs` `window`) is carried on as it
is. Stage 11 is the one change of a default: a new search of the kind it
names is saved under the ranked search's name, in other files; its moves
and its answers are the same.

### The one saved search to carry over

The only saved search this plan must carry into the next release is the
user's Board 1 search (Context). Searches other users saved are not
considered here; the user will ask when one needs it. That search needs no
conversion beyond the switch itself: written again whole in ranked keys it
would read all 851 GB to save about a quarter of the bytes of levels only
read to trace the path, and it would need room the disk does not have or
writes into the saved search, which this plan never does.

Two things the stages must keep true for it:
1. **Board 1 stays paused** (stages 3 and 4). It has no uid (paused before
   uids), and its folders keep their names only while the file says it is
   paused (`giveUids`, decision 0044). Every way the switch can end short
   (refused for room, the guard, a failure, a stop, an abort during the
   rewrite or the first level) leaves the problem paused with its start
   pending, as `SlideOutcome::Disk` does today. Otherwise a save of the
   file and a load give Board 1 a uid, and the 851 GB search is never found
   again. The carried-on search is named without a uid too (`problemKeyOf`
   reads uid 0), so the same rule finds it. A test: a problem paused with
   no uid (made as decision 0044's test makes one) and its full search,
   through each short ending: still paused, and the file saved and loaded
   again finds the full search; after a whole switch, the carried-on one.
2. **The carried-on state can name an offload folder** (stage 3). The run
   may fill the disk: a carried-on search moves its window's levels as
   `BTSLSV07` does, so the new signature holds the offload folders too, or
   one more signature does. The wall is never moved (stage 4).

## How the search types fit together

The three types Solve offers on a board that fits a grid (`search-type.ts`)
are not three alternatives but layers, and only one layer can change the
answer a grid search gives:

| Layer | What it changes | What it costs the answer |
|---|---|---|
| Optimized paths | where pieces may stop: on the grid only, far fewer arrangements than the full search | may be more moves than the full search's fewest; no solution found does not prove there is none |
| Efficient disk: the window of levels, compact (ranked) keys, levels made in parts, the path as two halves | how the same search is stored: the same arrangements, the same number of moves | nothing |
| The relaxed puzzle | which arrangements are searched: a small piece alone in an empty cell is anywhere in it | may be a few moves more than optimized paths' fewest; the note says how many at most |

Efficiency mode is optimized paths with both of the others.

- **Efficient disk is the large gain and the safe one.** On Board 1 at 180
  moves it is about a fifth of the disk at the same speed, and about 30
  moves deeper on the same disk (decision 0049's model). What it asks and
  costs is the same with the relaxed puzzle or without: a search from both
  ends (every piece with one goal position, no partially nested slides); a
  start with no solution may never end, where a search that keeps every
  level ends and says so; the path is two more small searches; compact
  keys need a board of grid cells, so never the full search. Where the
  other searches stand (read from the code on 2026-12-02):
  - *The full search with nested slides, from both ends*: the switch is
    built and is the easiest of all. `--slide-window 3
    --slide-window-from-saved` makes the window from a paused full search
    by hard links (`convertToWindow`): no disk, nothing written again,
    seconds. The app has no way to it, since its Efficiency mode asks for
    a grid (`efficiencyApplies`). It frees the visited sets and the older
    levels (about five-sixths of the folder on Board 1 at 180 moves, with
    optimized paths; not measured on a full search) and keeps the fewest
    moves. What it costs there above all: the full search is the one run
    to prove a board has no solution, and a window search with no path
    may never end. And the window of 3 is measured only on Board 1 with
    optimized paths; its reason (decision 0033: a closing move is undone
    in two moves) is of the moves, not the grid, so it should hold, but a
    full-search board needs the window of 4's edge count first.
  - *Searches without nested slides*: `convertToWindow` refuses them
    ("searched without nested slides", and a thinned search's interval),
    though the switch would be trivial (no move is one-way, so the window
    is each end's newest two levels, which every saved search has). It is
    not worth building: such a search has no visited sets, and thins its
    levels for tracing back as the disk fills (`thin`: every other one,
    then every fourth, the gaps searched when the path is traced) until
    they take less than the newest level. At the limit it holds about one
    level more than a window would: about one move.
  - *Searches that cannot go from both ends* (a goal of more than one
    arrangement; partially nested slides, whose moves are not made
    backwards) have no window of any kind: only the offload folder and,
    without nested slides, the thinning.
  - *Levels made in parts* (`--slide-parts 0`: as many passes as the free
    disk needs) serve every search: the levels, the name and the saved
    search are the same with any number of parts. Making a level takes 4
    to 8 times its bytes in a full search (decision 0049), so this is the
    one saving open to all of them when the disk is tight, with nothing
    converted. Its price is time: a level in k parts takes k times its
    expansion (decision 0049: about 4 moves). Only Efficiency mode turns
    it on by itself today.
- **The relaxed puzzle is the small gain and the one with a price.** About
  a fifth fewer arrangements at depth (0.67 of the board's level at 40
  moves an end, 0.78 at 90), so about a fifth less time and disk: by the
  growth of the levels (1.9 every 10 moves) 3 to 4 moves deeper, an
  estimate, not measured.
- **Switching late costs little and bounds better.** A level is about 1.14
  times the one before, so the levels before a switch are a small share of
  a search that goes on: 10 moves an end past the switch they are about a
  quarter of the work, and the relaxed puzzle would have saved a fifth to
  a third of that quarter. And the moves at the meeting of a carried-on
  search are between the relaxed puzzle's fewest and the board's (C4),
  nearer the board's the deeper the cut: 6 Heart's Problem 2 gave 55
  relaxed from the start and 56, the board's fewest, carried on from 18
  moves an end or more.
- **The switches go one way.** A relaxed search cannot be made the board's
  again, nor a window one that keeps every level.

So, for a board with nested slides on a grid, the advice the app and the
guide give:
1. Start with optimized paths: while it is small it costs little to keep
   every level, it ends and says so when the start has no solution on the
   grid, and it gives the path at once.
2. When it grows large, carry it on with efficient disk: nothing of the
   answer changes.
3. Take the relaxed puzzle at that switch, for the few more moves of depth
   it gives, at the price the note tells. (Later, from a search already
   keeping only its newest moves, once the data allows: "The direction
   after this plan", answer 2.)
4. Start in Efficiency mode only when the search is known beforehand to be
   very long (Board 1): it never makes the large folder.

Steps 2 and 3 are one switch in this plan (Efficiency mode's Continue).
Offering them apart, and at the moment the disk fills, is
docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md's work, rewritten by stage 9 as the next section
says.

## The direction after this plan

Settled with the user on 2026-12-02, for the work that follows this plan
(stage 11, then docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md rewritten). Nothing here is
built by stages 1 to 10, but two of the answers wait on data this plan
gathers (audit A, stage 8).

**The model to build toward.** Two things the user sees, kept apart:
- **The search type**: what is searched, chosen by the user. Full Search;
  Optimized Paths; and, where the board has the relaxed puzzle, Relaxed
  (a box or a third type: the rewritten plan decides). Only these can
  change the answer.
- **The storage**: how it is kept, not a type the user picks. Every level
  kept while it fits; levels made in parts when the disk is tight; at the
  disk stop, Free Disk and Continue (newest moves only), with the relaxed
  puzzle as its second button where the board has it. Keeping only the
  newest moves from the first move stays an option, for a search known to
  be very long.

**The five questions, answered.**
1. *Efficient disk becomes what optimized paths does when its disk fills,
   not a search type:* yes. It changes neither what is searched nor the
   moves, so it is storage, and showing it as a type is what made the
   choice hard to understand. It is asked once at the disk stop, Free Disk
   and Continue the default, never done silently: it is one way, and it
   gives up ending with "no solution" on a start that has none, and the
   path at once (the halves are searched after the meeting). A setting
   "When the disk fills: ask / switch by itself" (default ask) serves the
   user who wants it hands-off. With stage 11's compact keys the switch is
   hard links, done at once; without them it writes the levels again
   (hours on a large search), one more reason to ask.
2. *The relaxed puzzle offered apart, at that switch and at any later
   Continue:* offered apart, yes: it is the one layer that can cost moves.
   At the switch from a search that keeps every level, yes: this plan
   builds it, and every level it needs is there. At a later Continue of a
   search already keeping only its newest moves, not yet: such a search
   keeps 3 levels an end (d, d - 1, d - 2), C2 asks e + 3 of them (4 on 8
   Heart, 5 on 6 Heart) and the guard one more, so it would go without
   the proof's depth and without a guard. Every run measured found the
   first level's repeats in those 3 levels only, and a wall too thin is
   slow, never wrong ("Why it is right"). The decision point: if audit
   A's boards (item 3) and stage 8's runs find nothing in any level older
   than d - 2, the later switch is allowed with the window's 3 levels as
   its wall, and with stage 11's ranked keys it is one pass of division.
   If anything is found there, it is not offered.
3. *Newest moves only for the searches Efficiency mode does not cover:*
   the full search with nested slides, yes, as answer 4 says. Searches
   without nested slides, no: their thinning leaves the older levels less
   than the newest one, so a window would buy about one move, not worth
   the code or the explaining. Searches that cannot go from both ends
   cannot have it at all.
4. *The full search with nested slides offered its switch at the disk
   stop:* yes, at a low priority, once the window of 4's edge count is
   measured on two or three full-search boards (stage 8, item 8). Its
   switch keeps a window of 4, not 3: the oldest level's count then
   watches the window's safety as the search goes (decision 0049: on
   Board 1 the same time as 3 and 25% more disk), which suits the search
   whose point is to be exact. Its words: it keeps the fewest moves and
   finds the path after the ends meet, and it can no longer prove there
   is no solution. Small work: the switch is built (links); the offer and
   its gate are what is left.
5. *Levels made in parts by themselves for every search when the disk is
   tight:* yes, the easiest gain. The same levels, the same name, decided
   level by level, and only where the free disk is short, so only where
   the search would otherwise stop. Its price is time (a level in 8 parts
   takes about 8 times its expansion), so the status line says so ("Level
   212 in 3 parts: the disk is tight"). At the disk stop the order is:
   parts first, then the offload folder where one is set, then Free Disk
   and Continue.

**The order to build.** This plan as written; then stage 11; then
docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md rewritten around these answers (stage 9 does the
rewrite of its text; the plan stays on hold until it is run). What changes
in it: "Start Over in Efficiency Mode" goes on a board with the relaxed
puzzle (a late switch costs little and bounds better); "Free Disk and
Continue" is answer 1's switch, with the full search replaced
(`replaceSaved`) and the relaxed puzzle as its second button (answer 2);
its stage 1's order of steps is reworked for e + 4 levels an end and the
wall; answers 4 and 5 become stages of their own; its item 4 ("One
meaning per name") follows the model above.

## Rules for every stage

1. Work in the worktree
   `/Users/colin/git/shapelogic/feature_slide-relaxed-switch` (branch
   `feature/slide-relaxed-switch`), never in the main checkout
   (`/Users/colin/git/shapelogic/shapelogic`): the user's app runs from
   it, and saving under `web/src/renderer` reloads its open window. Never
   read or write outside `/Users/colin/git/shapelogic/` and the agent's
   own scratchpad. The one exception is audit checkpoint C, which reads
   (never writes) the user's saved search.
2. The user's saved searches and cache folder are never touched: every CLI
   or engine run sets `SHAPELOGIC_SLIDE_DIR` to a scratch folder of its
   own. No agent runs the switch on the user's search: that is stage 10,
   the user's.
3. American English; "the user" in repo files; the engine's changes ready
   as their own commit before the front end's; api/README.md "Adding a
   method" for API changes; ARCHITECTURE.md edited in place.
4. Tests are the sliding ones only: `build/dev/tests/sl_tests` with
   `"[sliding]~[slow]~[.],[window]~[slow]~[.],[cells]~[slow]~[.],[offload]~[slow]~[.],[parts]~[slow]~[.],[relaxed]~[slow]~[.],[carry]~[slow]~[.]"`
   in 8 shards (`--order rand --rng-seed 1`), the sliding `[slow]` cases a
   stage touches, ASan and TSan on the new cases, `ctest --preset dev -R
   "^(contract|cli|api-docs)"`, `just regress --tier sliding`, `just
   check-names`, `just check` on the changed C++ files, `just app-check`,
   `just app-test`, the e2e specs a stage touches. Never `just gate`,
   `test-all`, all of `test-asan`, or the whole e2e suite. Tell the user
   each run's expected time first (docs/TEST-SUITES.md).
5. New test cases carry the tag `[carry]` beside their module's. Each is
   shown to fail without the change it covers where practical, and the
   report says which.
6. Each stage ends ready to commit, with the message given: no commit
   until the user asks (CLAUDE.md).
7. A stage that turns out much bigger than written, or needs a change this
   plan does not name, stops and says so.

## Who runs each stage

| Step | Model | Reasoning | Why |
|---|---|---|---|
| 1 The oracle | Fable 5.2 | high | It defines what right means for every later stage: the claims C1 to C6 as checks on real boards, and boards chosen to break them. |
| 2 Levels written relaxed | Opus 5.5 | high | An extension of `recodeLevel` along lines that are there; the care is in the counts and the merge. |
| 3 The switch: folder and state | Fable 5.2 | high | A new state signature, the choice of levels, the room check, the saved search never written to. |
| 4 The first level, the wall, carrying on | Fable 5.2 | xhigh | The one place the argument meets the level search: a wrong filter is silent (a slower search, not a wrong answer), so only reasoning and the oracle catch it. |
| **Audit A** (stages 1 to 4) | Fable 5.2, a fresh agent | high | Judges the argument against the code; told nothing of the writers' reports. |
| 5 The meeting, the halves, the words | Opus 5.5 | high | The logic is decision 0049's; the work is that every sentence stays true for H. |
| 6 Engine, API, CLI | Opus 5.5 | high | Plumbing along the paths the offload plan's stage 2 laid. |
| 6b The saved search deleted once no longer needed | Fable 5.2 | xhigh | It deletes the user's data (851 GB of a 35-hour search) by itself: the moment, the check of what is deleted, and a crash or stop at every point must be right. |
| **Audit B** (stages 5, 6 and 6b) | Opus 5.5, a fresh agent, `/code-review high` | high | A code review, every user-facing claim read against C4, and the deletion tried at every point. |
| 7 The app | Opus 5.5 | high | Standard UI work in a few touch points. |
| 8 Rehearsal at scale; the forecast | Opus 5.5 | medium | Long runs in the right order, one at a time, written up. |
| **Audit C** (stages 7 and 8; go or no-go) | Fable 5.2, a fresh agent | high | The last look before the user's 35-hour search is used: the measurements read again, the real folder's state read, the code that touches a saved search read once more. |
| 9 Decision record, docs, the other plan | Opus 5.5 | medium | Writing in the repo's style from what the stages recorded. |
| 10 The user's run | the user | | A checklist; no agent runs it. |
| 11 Optimized paths in compact keys; the switch as one pass | Fable 5.2 | high | The one change of a default: new searches get another name and other files, older saved searches must still be found and carried on, and it must be no slower. |
| **Audit D** (stage 11) | Opus 5.5, a fresh agent, `/code-review high` | high | A code review, the saved searches of earlier versions carried on, the speed measured again. |

Stage 10 waits only for audit C: stage 11 and audit D come after it or
beside it, and nothing of the user's run depends on them.

Fixes after an audit go to a new agent of the model and reasoning of the
stage that wrote the code at issue, never to the auditor or the writer.

## Status

- [x] Stage 0: this plan
- [x] Stage 1: the oracle (core, tests) — Fable 5.2, high
- [x] Stage 2: levels written relaxed (core) — Opus 5.5, high
- [x] Stage 3: the switch: folder and state (core, CLI) — Fable 5.2, high
- [x] Stage 4: the first level, the wall, carrying on (core) — Fable 5.2, xhigh
- [x] Audit A: stages 1 to 4 — Fable 5.2, a fresh agent, high
- [x] Stage 5: the meeting, the halves, the words (core, session) — Opus 5.5, high
- [x] Stage 6: engine, API, CLI — Opus 5.5, high
- [x] Stage 6b: the saved search deleted once no longer needed (core, engine, API, CLI) — Fable 5.2, xhigh
- [x] Audit B: stages 5, 6 and 6b — Opus 5.5, a fresh agent, `/code-review high`
- [x] Stage 7: the app (front end) — Opus 5.5, high
- [x] Stage 8: rehearsal at scale; the forecast — Opus 5.5, medium
- [x] Audit C: stages 7 and 8; go or no-go — Fable 5.2, a fresh agent, high
- [x] Stage 9: decision record, docs, SLIDE-SWITCH-PLAN amended — Opus 5.5, medium
- [x] Stage 10: the user's run on the saved search — the user (through the CLI, 2026-12-04)
- [x] Stage 11: optimized paths in compact keys; the switch as one pass (core, CLI, docs) — Fable 5.2, high
- [x] Audit D: stage 11 — Opus 5.5, a fresh agent, `/code-review high`

## Running the plan: the coordinator

The plan is run by a coordinator session (Sonnet 5.5 is enough) that does
no stage's work itself: it starts one agent per step with the model and
reasoning of "Who runs each stage", checks what comes back, and reports
to the user. A subagent knows only its brief, so the briefs below are
sent as they are, with only the `<...>` filled in.

### Before stage 1 (the coordinator itself)

1. Read this whole plan.
2. `git -C /Users/colin/git/shapelogic/shapelogic status --short`. This
   plan must be committed on main, or the worktree starts without it. If
   it shows as changed or untracked, stop and ask the user to commit it
   (never commit yourself).
3. If `/Users/colin/git/shapelogic/feature_slide-relaxed-switch` is not
   there: `git -C /Users/colin/git/shapelogic/shapelogic worktree add
   /Users/colin/git/shapelogic/feature_slide-relaxed-switch -b
   feature/slide-relaxed-switch`.
4. Copy `/Users/colin/git/shapelogic/shapelogic/tmp/slide-relax-convert/`
   (the scratch test and its logs), `tmp/Abe.1 to 6 Heart.xmpuzzle` and
   `tmp/Abe.1 to 8 Heart.xmpuzzle` into the worktree's `tmp/`
   (git-ignored). Only those copies are used.
5. Tell the user which stage starts, its model and reasoning, and that
   the stage's agent will tell the expected time of each run.

### Rules for the coordinator

- Start every agent with the Agent tool, `subagent_type:
  "general-purpose"`, and the `model` and `effort` of the step's row
  ("fable" or "opus"; "medium", "high" or "xhigh"). Never `subagent_type:
  "fork"`: a fork runs on the coordinator's own model, whatever is asked.
  No `isolation`: the agents share the one worktree.
- The prompt is the shared preamble below, then the step's brief.
- One agent at a time. It runs in the background and a notification comes
  when it ends: wait for it, never poll, never do its work, and run
  nothing beside it (stage 8's timings need a quiet machine).
- When a stage's agent ends, check before believing the report:
  - `git -C /Users/colin/git/shapelogic/feature_slide-relaxed-switch
    status --short` and `diff --stat`: the files the stage's **Work**
    names are there, and nothing outside it;
  - the report names each run of the stage's **Tests** with its result
    and time, and says what was not run and why;
  - the stage's **Done when** holds, line by line;
  - this plan's Status has the stage ticked and a "Done (date)" paragraph.
  If something is missing or failed, send the same agent a message
  (SendMessage, its name) saying what; after two tries, stop and tell the
  user.
- Stop after every stage and after every audit, and report to the user:
  what was built, the runs with their times, what was left unrun and why,
  doubts the agent raised, and the commit message. Go on only when the
  user says so. Never commit, merge or push.
- An audit's agent gets the audit's brief and nothing of the stages'
  reports or their agents' words: an auditor told the writer's conclusions
  tends to find them. Give its findings to the user as they came,
  numbered, with its verdict, and ask which to fix. An audit's "no-go"
  stops the plan until the user decides.
- Fixes go to a new agent (the fix brief), then the audit's own checks
  that failed are run again by a second fresh auditor of the same model
  and reasoning, given the same brief with "only the items <numbers>".

### The shared preamble (first in every prompt)

```
You are running <step name> of the plan docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md,
in the git worktree /Users/colin/git/shapelogic/feature_slide-relaxed-switch
(branch feature/slide-relaxed-switch). Use absolute paths into the worktree
for every command and file.

Read first: AGENTS.md and CLAUDE.md in the worktree; the plan's Context,
Terms, "Why it is right", "What was measured", "What is built", "Rules for
every stage" and your step (for stages 7, 8, 9 and 11 and audits C and D
also "How the search types fit together" and "The direction after this
plan"); the sections of docs/ARCHITECTURE.md for the
modules you change; decisions docs/decisions/0049-sliding-efficiency-mode.md
(with its follow-up), 0033 and 0050; tmp/slide-relax-convert/hybrid.cpp,
the scratch test the plan's measurements came from.

Rules:
- Never commit, amend, rebase, switch branches or push. Leave the work in
  the worktree; put the step's commit message in your report.
- Work only in the worktree. Never read or write outside
  /Users/colin/git/shapelogic/ and your scratchpad. Never touch the main
  checkout /Users/colin/git/shapelogic/shapelogic, the user's cache
  folder or saved searches. Every CLI or engine run sets
  SHAPELOGIC_SLIDE_DIR to a scratch folder of its own.
- Run only the tests the plan's rule 4 allows and your step names; never
  just gate, just test-all, all of just test-asan, or just app-e2e. Before
  each run, find its expected time in docs/TEST-SUITES.md and say it; a
  run far from it is looked into, and the file updated.
- Timings: one run at a time, nothing else running beside it.
- just check stays clean on the C++ files you change; a suppression has
  its reason on the line above (// NOLINTNEXTLINE(check): reason).
- American English; "the user", never a person's name, in repo files.
- Code and design decisions are yours, inside what the plan fixes: the
  claims C1 to C6, the levels taken, the saved search never written to,
  and that nothing changes with windowFromSaved off. If the step turns
  out much bigger than the plan says, needs a change the plan does not
  name, or you find one of the plan's claims false, stop and say so in
  your report instead of going on.
- When done: tick your step in the plan's Status and write its
  "Done (<date>): ..." paragraph as the stages of
  docs/PLAN_FINISHED/SLIDE-OFFLOAD-EFFICIENCY-PLAN.md do (what was built, the tests,
  each run with its result and time, what was not tested and why). Add an
  ARCHITECTURE.md map line for each file added.

Your final message is all the coordinator reads. Give: the files changed;
each test run with its result and time; each line of your step's "Done
when" with whether it holds; what you are unsure of; the commit message.
```

### The briefs

Each stage's brief is: `Stage: "<its title>". Build what the plan's stage
says: its Work, its Tests, its Done when.` with the lines below added.

- **Stage 1**: `First, in the worktree: just build dev, then just build
  release (they start empty). You are writing the judge of every later
  stage: before the code, write down for yourself each of C1 to C6 as a
  check a board could fail, and look for boards that fail them (more
  empty cells, one-way moves at both ends, copies of a piece, a start
  that is also in the goal end's levels). A claim you can break is the
  most useful thing this stage can find: stop and report it.`
- **Stage 2**: `Change recodeLevel's behavior only for a relaxed target;
  for every other target it must do exactly what it does, to the byte
  (the [window] cases that compare level files prove it).`
- **Stage 3**: `Before the code, write down for yourself, for a stop, a
  failure and a full disk at each point of the switch, what is on the
  disk after and what Continue then does; the tests cover each. Nothing
  in the switch may open a file of the saved search for writing or delete
  one: say in your report how you made sure.`
- **Stage 4**: `Before the code, go through C2, C3, C5 and C6 against
  LevelSearch::step, the loop that calls it, ageOut, the save and the
  resume, and write down for yourself which sets each of the first three
  levels of each end is looked up in and why that is enough. Then make
  the engine's levels equal the oracle's, set for set. Show with the
  oracle's thin-wall control that your tests fail when the first level is
  looked up as an ordinary one.`
- **Stage 5**: `Change no logic of the halves. Find every sentence the
  engine, the session and the CLI can say about a relaxed search's moves
  (grep relaxedMoves, addedMoves, "relaxed puzzle", "fewest") and decide
  for each whether it is true of a carried-on search as it stands; list
  them all in your report with the wording kept or changed.`
- **Stage 6**: `Follow api/README.md "Adding a method" for the API, run
  python3 api/gen_api_md.py, and just app-gen (the front end's generated
  file; nothing else of web/ changes here). --slide-carry-check must be
  shown to write nothing: a test compares the folder's listing and
  modification times before and after.`
- **Stage 6b**: `This stage deletes the user's data by itself. Before the
  code, write down for yourself every point from the switch to the
  deletion and after it (the switch, each end's first level, the save
  that frees the old search, the deletion, the next take-up), and for a
  stop, a pause, an Abort, a failing disk and a crash at each: what is on
  the disk, what Continue and Abort then do, and that the old search is
  never deleted while anything could still need it. The tests cover each
  point. Read stage 6's Done paragraph first: its Abort keeps the old
  search, and must still where the old search is still there.`
- **Stage 7**: `Read the web section of docs/ARCHITECTURE.md and decisions
  0012 and 0013 first. Setup in the worktree, once: just app-install. If
  Electron then fails to start (dyld: "Electron Framework" not loaded),
  delete web/node_modules/electron/dist and
  web/node_modules/electron/path.txt and run node
  web/node_modules/electron/install.js outside the sandbox. Build with
  npm run build in web/ before the e2e specs. Run only the e2e spec files
  the stage touches, never all of them. After a change to what the engine
  sends, npm run record in web/.`
- **Stage 8**: `Use the worktree's release CLI
  (build/release/cli/shapelogic_cli, rebuilt with just build release), as
  docs/PLAN_FINISHED/SLIDE-EFFICIENCY-PLAN.md's runs did: -d -q --solver sliding -o 0
  --nested-slides --optimized-paths, --slide-max-depth to stop, each
  run's own SHAPELOGIC_SLIDE_DIR, one run at a time, the disk measured
  with du every 5 s. The runs take about three and a half hours in all: tell the
  user each one's expected time before it starts. Logs go in the
  worktree's tmp/slide-relaxed-switch/.`
- **Stage 9**: `The decision record takes the next free number in
  docs/decisions/ (0053 when this plan was written; check). Write it as
  decision 0049 is written: Status with the files, Context, Decision (the
  argument C1 to C6 in full, with what each rests on), Measurements (the
  plan's table and stage 8's), Consequences. Then the amendments the
  stage names, and just site-build.`
- **Stage 11**: `Before anything else, prove or break the identity the
  stage rests on: for every arrangement the model can tell, the relaxed
  rank is the board's rank divided by stopBase^e (exhaustively on small
  boards, sampled on Board 1). If it is false on any board, stop and
  report: nothing else of the stage is built. This stage changes a
  default: say in your report every place a name, a file or a line of
  text differs from before for a search the user did not ask to change,
  and why each is meant. Speed is measured as AGENTS.md's "Finishing a
  piece of work" step 4 says, one solve at a time on a quiet machine; if
  the new keys are more than 3% slower on Board 1 to 140 moves, leave the
  default as it was, keep the rest, and say so.`

### The audits' briefs

```
Step: "Audit <A|B|C|D>". You wrote none of the code and are given nothing of
how it went: judge the code, the tests and the plan's own claims. Make no
edits (you may write scratch files in the worktree's tmp/ and your
scratchpad, and run the tests the plan's rule 4 allows).

The changes are the worktree's against main (git -C
/Users/colin/git/shapelogic/feature_slide-relaxed-switch diff main, the
untracked files git status lists, and any commits on the branch). Go
through your audit's "What it checks" in the plan item by item; for each
say what you did, what you found, and how sure you are. Where an item says
to try to break something, try: a check that only reads the code is not
enough.

Your final message: a verdict (go, go with fixes, or no-go) and why in
three lines; then the findings, most severe first, each with the file and
line, what goes wrong and in what case, and how sure you are; then the
items you found nothing in, with what you did for each.
```

Audit B adds: `Run the code-review skill with the arguments "high
/Users/colin/git/shapelogic/feature_slide-relaxed-switch" for the commits
of stages 5, 6 and 6b; if it cannot take that target, review the diff
yourself.` Audit D adds the same for stage 11's. Audit C adds: `You may read, and only read, the folder
"/Users/colin/Library/Application Support/ShapeLogic/sliding/": list it and
read its state.bin files through the worktree's CLI with
--slide-carry-check and SHAPELOGIC_SLIDE_DIR set to that folder. Nothing
else may run against it, and nothing may be written there: before you run
the check, read the code path it takes and say why it cannot write.`

### The fix brief (only if the user wants fixes)

```
Step: "fixes from audit <A|B|C|D>". Fix these findings, which the user
chose: <the findings, as the audit gave them, numbered>. Leave the others
alone. Each fix gets a test that fails without it where practical. Then
run again the Tests of each stage whose code you changed, and add to that
stage's Done paragraph a line "Audit fixes (<date>): ..." with what
changed and the runs. Commit message: "Relaxed switch: fixes from audit
<A|B|C|D>".
```

## Stage 0: this plan

**Commit message.** `Plan: carrying a full search on as the relaxed puzzle's`

Done (2026-12-02): this file, and the scratch test it rests on
(`tmp/slide-relax-convert/`, not in the repo).

Amended (2026-12-03): "The one saved search to carry over" under "What is
built": only the user's Board 1 search is carried over, Board 1 kept paused
through every short ending of the switch, the offload folder in the new
state; and the stage 3, 4 and 10 lines that carry it out.

## Stage 1: the oracle

The claims as a check of the engine's own moves on real boards, in
memory, by the plainest code that can be written: what every later stage
is compared with.

**Work.**
- `sliding_search.h`, `sliding_search.cpp`: `checkSlideCarriedOn(puzzle,
  problem, start, search, cuts, wallLevels, limit)` beside
  `checkSlideRelaxed`, and `SlideCarriedCheck`, from
  `tmp/slide-relax-convert/hybrid.cpp`: the board's search from both ends
  in memory to the cuts; K, E and each level told relaxed for each end;
  the carried-on levels N1, N2, ... of each end as sorted sets, until the
  ends meet; and
  - `emptyCells` (e), `fewestBoard` (DB), `fewestRelaxed` (DR), `met` (H)
    and the meeting arrangement, `commonBefore` (C5) with the pair of
    levels;
  - for each end and each of the first three levels: the repeats in K by
    (d - newest level), two-way and one-way apart;
  - `missedByEdge` (C1), `outsideWindow` (C3), the most levels between a
    relaxed arrangement's stops (R2);
  - with `wallLevels` below what C2 asks: `leaked`, the arrangements of K
    the first level would take for new (the control that shows a thin
    wall is seen);
  - not checked, with why, when the board has no relaxed puzzle, is not
    searched from both ends, or has more arrangements than `limit`.
- `slide_cells.h`: `CellModel::emptyCells()`; `wallLevelsFor(model,
  extra)` = e + 3 + extra, the levels an end's switch takes (one place for
  the number, used by stages 3 and 4).

**Tests** (`test_slide_cells.cpp`, `[cells][carry]`; the long sweeps
`[slow]`):
- 6 Heart's three problems are not fixtures; the generated cell boards are
  (`cellBoard(seed, ...)`, with one and with several empty cells, and
  boards with a wide block): for every board that is checked and every
  pair of cuts from 0 to where its ends meet, DR <= H <= DB; `missedByEdge`
  0; `outsideWindow` 0; first-level repeats no older than d - e - 2,
  two-way ones no older than d - e - 1; second-level no older than d - 1;
  third-level at d only.
- The control: over the same boards with `wallLevels` 2 (the edge and
  d - 1 alone), `leaked` is above 0 on at least one board, named in the
  test. If no generated board leaks, say so in the report: the test is
  then written on the smallest hand-made board that does, or the report
  says none was found and what was tried.
- Cuts of 0 (an end not searched at all) give the relaxed puzzle's own
  search: H = DR and the levels are `checkSlideRelaxed`'s `startLevels`
  and `goalLevels`.
- Cuts where the ends have met on the board are refused.

**Done when.**
- Every claim C1 to C6 is an assertion that ran on boards with e = 1 and
  e >= 2, or the report says which could not be and why.
- The control fails as written when C2's lookup is narrowed.
- With the scratch copies of 6 Heart and Board 1 (a `[.]` case that reads
  `tmp/`, not run by any suite), the numbers of "What was measured" come
  out again.

**Commit message.** `Relaxed switch 1: the oracle, a carried-on search checked on small boards (checkSlideCarriedOn)`

Decided (2026-12-03, by the coordinator, the user having asked for the plan
to go on without input): option (1) and (2) first: R3's wording is as the
finding says, the switch does nothing different on a board where it is not
known to hold (a window that misses a repeat is slow, never wrong, as
today), the stage 4 tests that compare set for set run on boards whose
`outsideWindow` is 0, and the guard counts only arrangements found in no
newer level (the oracle's `twoWay`/`oneWay` by newest level, not
`inLevel`). 6 Heart and 8 Heart are not such boards.

Built (2026-12-03): the stage's work and tests are whole and pass; it
stopped at a finding, decided above.

**The finding: R3 is false on boards the plan does not name.** A move can
take three moves to undo on a cell board that has a relaxed puzzle:
`turningHeartBoard` (`sliding_test_helpers.h`), three cells by two, a
heart, a whole block, two dominoes, three empty cells. The heart, a domino
in one pocket, goes down and then right in one move and closes round the
other domino. The way back is three moves (the heart with both dominoes
one cell back, the second domino out, the heart round the corner): straight
back, the whole block stands in that domino's way out. So a one-way move
leads from the start end's level 3 to its level 0.
- What it breaks: C3's one-way moves (`outsideWindow` 74 over that board's
  105 pairs of cuts; with cuts of 0, the relaxed puzzle's own search, the
  start end's level 4 comes back to the start), and with them the window
  of three levels of decision 0049 on such a board, whatever this plan
  does. The level search itself (a scratch run, relaxed, one thread): with
  a window of 3 its start level 4 has 26 arrangements where the search
  that keeps every level has 25, and it visits 257 arrangements for 243
  (the board's own puzzle 598 for 552); a window of 4 finds the repeat in
  its oldest level (`windowEdgeRepeats` 1) and makes the full search's
  levels. The moves found are right with each (14).
- What it does not break: C1, C2 (the oldest repeat of a first level is 3
  levels below the cut where the wall goes 5 deep; nothing leaks and
  nothing is in the guard), C4, C5, C6 and R2, on that board and on 41
  generated boards with hearts and three or four empty cells (a scratch
  sweep, 1,827 pairs of cuts: 7 boards had repeats outside the window,
  none any other finding).
- Why 6 Heart and 8 Heart are not such boards. A one-way move is a block
  that holds a piece closing round another, so a block with two pockets:
  on these boards the heart alone, of two cells side by side (a cup holds
  one piece). It turns a corner only with three empty cells (two to go up
  or down, a third to go on sideways), and 6 Heart has 2 and 8 Heart 1
  (`CellModel::describe`: 9 cells, 5 blocks of one cell, 1 of several, 2
  empty; 12 cells, 9, 1, 1 empty). A straight move that closes round a
  piece is undone in two: the block back with both pieces, then that
  piece out the way the block came, through the cells the block left.
  This is an argument, not code; measured, no repeat lay outside the
  window on 6 Heart's three problems at the plan's cuts, on Board 1 to 38
  moves an end, or on the 1,782 boards of the tests (1,055 of them, all
  but the boards with blocks of any shape, have two empty cells at most).
- Not settled: whether a block of three or more cells with three pockets
  breaks R3 with two empty cells (it closes round two pieces at once: one
  hand-made board tried, no repeat outside the window found).
- For the user to decide. (1) R3's wording: true where no block that
  holds a piece can turn a corner within a move, which is argued for
  blocks of one or two cells with fewer than three empty cells, and false
  elsewhere. (2) What the switch does on a board where it is not known to
  hold: nothing different (the guard watches the first level, and a window
  that misses a repeat is slow, never wrong, as it is today), or the
  relaxed switch offered only where a check of the model says the window
  is safe. (3) Stage 4's tests ("the engine's levels equal the oracle's,
  set for set") can hold only on boards where the oracle's
  `outsideWindow` is 0, which it tells of each board. (4) Apart from this
  plan: decision 0049's "the guard of the window is measured, not proven"
  has a counterexample now, and a search with no path on such a board,
  with a window of 3, need not end.

Built: `checkSlideCarriedOn(puzzle, problem, start, search, ask)` and
`SlideCarriedCheck` (`sliding_search.{h,cpp}`), from
`tmp/slide-relax-convert/hybrid.cpp`. The plan's `cuts, wallLevels, limit`
are fields of `SlideCarriedAsk`, with `steps`, `fewest`, `orders` and
`keepSets`: a list of pairs of cuts is checked in one call, the board
searched once and each end's levels past a cut made once for every pair
that has the cut. The board's own search is in 128-bit keys in memory
(DB, then each end to its deepest cut), the relaxed puzzle's beside it
(DR, and its own levels' sizes). Of each run (`SlideCarriedRun`): refused
when the ends have met on the board or a cut is deeper than its end's
levels; each end's K, E, R2's spread, C1's `missedByEdge`, `leaked`
through a wall of `wallLevels`, and of each level made (the first three
whatever the search needed) its size, its repeats in K by (d - newest
level) as two-way, one-way and moves, `inLevel` (those with a stop in the
level itself, as a lookup of that level alone counts them), and
`outsideWindow` (what a window of three levels would take for new, the
level search's own lookups: a two-way move's repeat in the newest two
levels, a one-way move's in the third as well); C5's `commonBefore` with
the levels and the slack; H (`met`), the meeting arrangement (the lowest
key shared with the other end's newest level, as `step`'s `intersect`
tells), `noPath`; with `orders` H again growing the wider end, the start
end alone and the goal end alone (C6); with `keepSets` every level told
relaxed and every level made, as sorted relaxed keys (what stages 2 and 4
compare with). The ends are grown in the level search's order (the
narrower, the start end on a tie). `CellModel::emptyCells`,
`wallLevelsFor(model, extra)` = e + 3 + extra (`slide_cells.h`).

Tests (`test_slide_cells.cpp`, `[cells][carry]`; boards
`walkedCellBoard` and `turningHeartBoard` in `sliding_test_helpers.h`):
- "a full search carried on as the relaxed puzzle's keeps its claims": 9
  boards (cell boards 1 to 4, of which 3 have no path; two with goals they
  come to, `walkedCellBoard`, since few of `cellBoard`'s own goals are
  reached; a small heart; the two-stop unit; the relaxed heart), each over
  every pair of cuts short of its meeting and the pairs at it: 252 runs
  and 181 refused, 4 with an arrangement in common at once, 28 with H
  under DB, 95 over DR. C1 to C6 and R2 are assertions on each run; DB is
  the level search's own number of moves, DR and the levels of an end cut
  at 0 are `checkSlideRelaxed`'s.
- "more full searches ... keep their claims" (`[slow]`, five sections):
  22 more boards against every arrangement; cell boards 17 to 400 (384,
  292 without a path); 400 with goals they come to; 240 small hearts (40
  seeds, 2, 4 and 6 legs, with and without copies); 727 boards with
  blocks of any shape (`pocketBoard` 1 to 1,500, the others having no
  relaxed puzzle). In all 1,773 boards, 14,227 runs, 0 outside the
  window, 0 leaked, 0 in the guard level; first-level repeats 2 levels
  below the cut at the oldest (C2 allows e + 2), by two-way moves too.
- "a carried-on search's first level leaks through a wall of two levels"
  (the control): the two-stop unit 96 arrangements, the relaxed heart 2,
  small heart 3 19, walked cell board 4 43, all reached by two-way moves
  (which an ordinary level's lookup leaves to the newest two levels, so a
  first level made as an ordinary one takes them for new); 0 with the
  levels C2 asks for and with the guard.
- "a board where a move takes three to undo breaks the window, not the
  meeting": the finding, pinned on `turningHeartBoard`.
- "the carried-on check gives the plan's measurements on 6 Heart and
  Board 1" (`[.][carry-measured]`, reads `tmp/`, run by hand from the
  repository's folder with the release build).
Each claim is an assertion that ran on boards with e = 1 and with e >= 2;
C3's one-way claims and C2's depth are left out on `turningHeartBoard`
alone, where R3 does not hold. Shown to fail: the control, where the wall
is narrowed; the oracle itself on `turningHeartBoard`. The oracle is new
code beside the searches, so no case fails without a change to one.

For stage 4 and for answer 2 of "The direction after this plan": a count
of each wall level alone (`Merge::droppedIn` counts a key in every set
that holds it) is not the count by newest level that "What was measured"
gives. On Board 1 at 38 moves an end, 462 of the first level's repeats
have a stop in level d - 3, each with a newer stop at d - 2 (6 Heart's
problem 3: up to 2,912 at d - 3); none has a stop at d - 4 or older, so
the guard (d - 4 on 8 Heart, d - 5 on 6 Heart) is untouched either way.
The oracle gives both counts (`twoWay` and `oneWay` by newest level,
`inLevel` by level). C2 itself does not forbid a stop in the guard level
of an arrangement that a newer level holds too, so a guard that must stay
0 is best counted over the arrangements found in no newer level.

Runs (2026-12-03, MacBook Air M4):
- the sliding unit filter of rule 4 in 8 shards, dev: 55 s (50 to 80
  expected), 231 cases, all passed;
- the `[carry]` cases alone, dev: 61 s, 638,722 assertions in 4 cases (the
  quick three 1.4 s; the slow one 58 s over its five sections, a ctest
  test of its own);
- the same under the Address and UB sanitizers: 209 s, clean;
- the measured case, release, one section at a time: Board 1 to 38 moves
  an end 130 s and 2.3 GB (the plan's numbers to the arrangement: E
  465,567 of the board's 661,008, the relaxed puzzle's own level 440,166,
  the first level 533,223, its repeats 246,328, 499,178 and 57,741 moves
  in levels d, d - 1 and d - 2, the goal end's 46,677 at d - 2 all by
  two-way moves; stops 0 or 1 levels apart); 6 Heart's problem 1 304 s and
  6.1 GB (DB 50, DR 50, H 50 at 8, 14, 20, 24 and 12:22), problem 2
  518 s and 11.7 GB (56, 55, H 55 at 10 and 56 at 18, 24, 27 and 14:25),
  problem 3 144 s and 3.5 GB (47, 47, H 47 at 10, 16, 22 and 9:20); nothing missed by the edge, no repeat older than d - 2 or
  outside the window, stops at most 2 levels apart on 6 Heart;
- clang-tidy on `sliding_search.cpp` and `test_slide_cells.cpp` (the
  recipe's own command): clean, 110 s.
Not run: `just check-names` fails on main as it stands, on two files this
stage did not touch (this plan's line "the next free `BTSLSV` number", and
the built `site/public/challenge/play/assets/index-BGw6poPd.js`), so
`just check`, which runs it first, was run as its clang-tidy command; the
ThreadSanitizer (the oracle runs on one thread); the contract, CLI and
regression suites (a function for the tests was added, no search
changed); `just test-all` (rule 4), so docs/TEST-SUITES.md's rows are
not measured again: the slow case adds a ctest test of about a minute.

## Stage 2: levels written relaxed

**Work.**
- `slide_level_search.h`, `recodeLevel`: with a relaxed target the keys
  that come out may be fewer than went in (equal keys once: the merge
  drops them); the check `level.size() != source.size()` stays for every
  other target and becomes `>` for a relaxed one, with 0 for a level that
  was not empty still an error. It returns the arrangements written
  beside the bytes (`WindowConversion` then tells them).
- A key the relaxed model cannot rank is the error it is today ("it holds
  an arrangement the ranked keys cannot tell").
- `recodeDiskNeed` unchanged; a comment says why it still bounds a
  relaxed level.

**Tests** (`test_sliding_saved.cpp`, `[window][carry]`): on generated cell
boards and the sliding fixtures that have a relaxed puzzle, a level file
of a full search written again relaxed holds exactly the oracle's set for
that level (read back key by key), sorted, each once; with 1, 2 and many
threads; with a memory budget that forces several runs; stopped midway
(nothing left, the source untouched: bytes and modification time). The
`[window]` cases that write levels again in ranked keys still pass
unchanged.

**Done when.** A relaxed level file equals the oracle's set on every board
tried; no other target's output changed by a byte.

**Commit message.** `Relaxed switch 2: a saved level written again in the relaxed puzzle's keys`

Done (2026-12-03): as planned. `recodeLevel` (`slide_level_search.h`)
returns `RecodedLevel` (`slide_store.h`: the file's bytes and its
arrangements); with a relaxed target (`to.relaxed`) the count check is
"no more than went in, and some from a level that has any", for every
other target `==` as before, with the same messages. The merge already
dropped equal keys (`RunBuilder::settle` within a piece, `runMerge` across
runs), so nothing else changed. `LevelRecode::write` returns `RecodedLevel`,
and `WindowConversion::recodedArrangements` sums them (stage 3 tells them).
A key the relaxed model cannot rank is refused as before ("it holds an
arrangement the ranked keys cannot tell"). `recodeDiskNeed` unchanged, its
comment saying why it bounds a relaxed level. One addition the plan did not
name, for the tests: `detail::recodeSavedLevels` (declared in
`slide_store.h`, defined in `sliding_search.cpp`), level files of a saved
full search written again by `recodeLevel` in the relaxed puzzle's keys or
in ranked keys, the board's spaces made as the search makes them (no test
can reach `recodeLevel`, a template in a header the tests do not include).

Tests (`test_sliding_saved.cpp`, `[sliding][cells][window][carry][parallel]`):
- "a saved level is written again in the relaxed puzzle's keys": a full
  search saved a move short of its fewest (cell board 14, which has no
  path, 12 moves deep), every level of both ends written again relaxed on
  1, 2 and 8 threads, each file read back key by key: exactly the oracle's
  set for that level (`checkSlideCarriedOn` with `keepSets`, cut at the
  saved depths), rising, each once, the count returned the file's; in
  ranked keys the board's count, as ever; the saved folder identical after
  (bytes and modification times). Nine boards: walked cell boards 4 (one
  empty cell) and 125 (two), cell boards 4 and 14, mini hearts 1 and 3
  (with copies), the two-stop unit, `wideHeartBoard(true, 3)` (new: the
  heart, eight cups and three small pieces on four cells by three, levels
  of thousands, so several runs merged on 8 threads), and the fixture
  `slide_relaxed_heart.xmpuzzle`: 95 levels, 51 with fewer arrangements than
  the board's (4,322 of 6,406). A stop before anything is written (a pause,
  an abort): `Errc::InvalidState`, nothing left, the saved folder as it
  was. A file of a key the model cannot tell: refused, relaxed and ranked.
  Shown to fail with the old check (`made == source.size()` for every
  target): the first relaxed level with fewer arrangements is refused.
- "a large saved level is written again in the relaxed puzzle's keys"
  (`[slow]`): `wideHeartBoard(false, 2)` saved 9 and 10 moves deep (the
  goal end's level 10 205,657 arrangements, so in the least memory, a
  budget of 1 byte, one thread writes it in two runs or more); one thread
  in the least memory and 8 in 64 MB give the same files, rising, no more
  than the board's; the levels to 8 moves (the oracle makes three levels
  past its cut, so 8:8 is what it affords) are the oracle's sets. A pause
  and an abort from another thread once the first keys are read (tried
  again if the level was written whole first; it never was in the runs):
  nothing left, the saved folder as it was.
The byte-for-byte check for the other targets, by hand: the ranked switch
(`--slide-window 3 --slide-ranked --slide-window-from-saved`, one thread,
so that its files are the same run to run; four threads' files differ run
to run in block layout) on 8 Heart's Board 1 at 50 moves and 6 Heart's
problems 1 and 3 at 44 and 40 (`tmp/`), with the CLI built before this
stage and after it: every level file and `state.bin` identical (6 files
and the state each, 14 MB).

Runs (2026-12-03, MacBook Air M4):
- the sliding unit filter of rule 4 in 8 shards, dev: 53 s (50 to 80
  expected), 232 cases, all passed;
- the two new cases, dev: 21 s (the slow one 20 s, a ctest test of its
  own); under the Address and UB sanitizers: 72 s, clean; under
  ThreadSanitizer (a tsan build made for it): 62 s, clean;
- `ctest --preset dev -R "^(contract|cli|api-docs)"`: 54 s, 3 of 3 passed;
- `just regress --tier sliding`: 52 s (54 expected), 25 of 25 match;
- `just check` on `slide_saved.cpp`, `sliding_search.cpp`,
  `sliding_search_64.cpp` and `test_sliding_saved.cpp` (the names check,
  then clang-tidy): clean, 112 s.
Not run: `just test-all`, the whole of `just test-asan` and `just
test-tsan` (rule 4), so docs/TEST-SUITES.md's rows are not measured again:
the slow case adds a ctest test of about 20 s; `just app-check` and `just
app-test` (nothing of the front end or the engine's API changed).

## Stage 3: the switch: folder and state

**Work.**
- `slide_store.h`, `slide_saved.cpp`:
  - `SavedSide::wall` (level and name, oldest first) and
    `SavedSide::carriedFrom`; `readState` and `writeState` for the new
    signature (written only when a side has `carriedFrom` above 0; every
    older signature read as before, `carriedFrom` 0 and no wall).
  - `convertToWindow` takes the wall's depth (`wallLevels`, 0 for today's
    switch): for each end `cur`, `prev`, `stored` as today, and the levels
    below them down to `wallLevels` in all as `wall`; an end with fewer
    levels gives all it has and `carriedFrom` is still its depth. The
    order written is the oldest first, so a stop loses the least.
    `WindowConversion` tells the wall's files and the arrangements before
    and after.
- `slide_level_search.h`:
  - `boardFullSaved` beside `unrankedFullSaved`: the saved full search of
    the board's own puzzle under the relaxed attempt's tables (the stops
    told apart, in the key it ran in).
  - `windowFromBoard` beside `windowFromUnranked`: the room check, the
    relaxed `LevelRecode`, `wallLevelsFor`, the log line of item 9.
  - `tableSearch`, `FromSaved::None`: a relaxed space takes
    `windowFromBoard`; the comment that says never is rewritten.
- `sliding_search.cpp`: `slideSettingsFor` keeps `relaxed` on with
  `windowFromSaved`; `SlideSettings::wallExtra`; `slideNaming`'s notes say
  `wallExtra` is no part of a name. The order of the attempts is such that
  the relaxed switch is tried before the ranked one, and a relaxed switch
  refused (room, a stop) ends the run: it never falls through to the
  ranked switch.
- `LevelSearch`'s resume: a state with a wall is read (the sets opened)
  and saved again as it is; until stage 4 a search that would make a level
  from such a state refuses with "not built yet" (an assert in dev), so
  that no half-built search can run on such a folder.
- CLI: `--slide-wall-extra N`; `-h sliding`.
- "The one saved search to carry over": item 1's paused problem for the
  switch's own refusals, and item 2's offload folders in the new state.

**Tests** (`test_sliding_saved.cpp`, `[window][carry]`):
- The folder a switch makes: its name is the Efficiency mode search's
  name for the start; each end's `cur`, `prev`, `stored` and wall files
  are the oracle's sets for those levels; `carriedFrom` and the depths;
  the saved search's folder identical before and after (names, bytes,
  modification times).
- An end shallower than the wall: all its levels.
- Room: a budget too small refuses with the bytes it lacks and writes
  nothing.
- A stop in each level's rewrite and a failing disk (`failWriteAt`):
  nothing left but the saved search; carried on again it makes the same
  folder.
- Today's switches unchanged: the ranked window from a full search (CLI
  switches without `--slide-relaxed`) and the linked window make the same
  folders and states, byte for byte in `state.bin`.
- A board with ranked keys and no relaxed puzzle takes the ranked switch;
  the log says why it is not the relaxed one.
- Every older state signature still reads.

**Done when.** The folder equals the oracle on every board tried; the
saved search is provably only read (the report says how: the code paths
that open its files, each read-only); with `windowFromSaved` off, `just
regress --tier sliding` and the `[window]` cases are unchanged.

**Commit message.** `Relaxed switch 3: a full search made into the relaxed puzzle's window, with its wall`

Done (2026-12-03): as planned, with what the plan did not spell out said
below. Efficiency mode's Continue (`windowFromSaved` with the relaxed
puzzle asked for) on a paused full search of a board that has the relaxed
puzzle now makes the Efficiency mode search itself, in a folder of that
search's own name: each end's newest e + 3 + `wallExtra` levels written
again relaxed, the window's and the wall, and the state `BTSLSV08`. No
level is made from it yet: stage 4.
- `slide_store.h`, `slide_saved.cpp`: `SavedSide::carriedFrom` and `wall`;
  `BTSLSV08` (what `BTSLSV03` holds, then each end's cut and wall, then the
  offload folders as `BTSLSV07` has them, here a count that may be 0),
  written only when an end has a cut, every earlier signature written and
  read as it was. `planWindow` (`WindowPlan`, `WindowLevel`): what a
  conversion takes, worked out from the saved search's state and its
  files' sizes with nothing written (stage 6's `--slide-carry-check` and
  `resumeAdvice` can call it); `convertToWindow` takes `wallLevels`, asks
  for room before it makes anything, and writes the levels the oldest
  first (by how far below their end's newest, the start end's before the
  goal end's). `WindowConversion` tells the wall's files and the bytes and
  arrangements before and after; `RecodedLevel::sourceArrangements`;
  `LevelRecode::wrote`, told each level as it is written.
- `slide_level_search.h`: `boardFullSaved` and `unrankedFullSaved` over
  one `fullSavedAs`; `windowFromBoard` and `windowFromUnranked` over one
  `windowWrittenAgain` (the room check, which for the relaxed switch says
  what it lacks; the log lines of item 9; `SlideSearch::failWriteAt`
  counted over every level of the relaxed switch, through `recodeLevel`'s
  new `gate`); `tableSearch` and `tableProbe` take the relaxed switch
  first, and a relaxed switch refused or stopped ends the run. `LevelSearch`:
  `Side::carriedFrom` and `wall`, read by `resume` (opened, checked to be
  the levels just below the window, their indexes let go), saved again by
  `saveState`, pinned and kept as the other sets are, never offloaded; the
  loop ends before it makes a level from such a state (`SlideOutcome::Disk`
  with `savedUnread`, "that is not built yet", the search saved again as
  it is; a refusal, not an assert, which would end the program).
- `sliding_search.{h,cpp}`: `slideSettingsFor` keeps `relaxed` on with
  `windowFromSaved`; `SlideSettings::wallExtra` (`kSlideMaxWallExtra`), no
  part of a name. CLI: `--slide-wall-extra N` (0 to 16), `-h sliding`.
- Decided here, the plan being silent:
  1. **Names.** With the relaxed puzzle kept on, Efficiency mode's
     Continue names its search as the mode's own on every board. On a
     board with ranked keys and no relaxed puzzle the switch is the ranked
     one, as before, but its folder is now the Efficiency mode search's
     own there (ranked keys asked for and used, the relaxed puzzle asked
     for and not used), which it is level for level, so a later Solve in
     the mode finds it and `savedAs` is `efficiency`; before, it was the
     name without the relaxed puzzle (`savedAs` `window`).
     `unrankedFullSaved` looks for the full search named without the
     relaxed puzzle as well for that. The CLI's switches without
     `--slide-relaxed` make the folders they made.
  2. **A search made by the switch as it was** (named without the relaxed
     puzzle, `SlideSavedAs::Window`) is carried on as it is: with
     `windowFromSaved` and the relaxed puzzle asked for, where the start
     has that search saved and not the mode's own, the run is that
     search's (`searchTables`, `savedAsNamed`). `pendingSavedAs` tells
     `Window` by that name.
  3. **Continue's refusal** (`resumeRefusal`): a run with `windowFromSaved`
     and the mode alone now name the same search, so after such a run the
     mode alone is refused only where what is saved is not the mode's own
     search (`pendingSavedAs` Full or Window: the switch was refused or
     stopped, or carried on an earlier one), as it was refused before.
  4. **A state that names a level by a path** (a damaged one) is refused
     by `planWindow`: without that, the file written again under such a
     name could be the saved search's own (shown: with the check taken
     out, the test's saved level is overwritten).
  5. **Only the search saved without ranked keys is taken.** A full search
     saved with `--slide-ranked` is not carried on as the relaxed
     puzzle's: stage 11 builds that (`windowFromRanked`).
  6. **An abort in the session** is not changed: the search-level abort
     during the rewrite leaves the saved search (tested), but the
     session's Abort throws every saved search of the problem away, the
     full one too, as it always has (`SolveSession::abort`,
     `discardSaved`). "The one saved search to carry over" lists an abort
     among the endings that leave the problem paused; making Abort keep
     the paused search while a switch runs is a change of what Abort
     means that this stage did not make. For the user to decide (stage 4
     or 7).
- The saved search is only read. The paths that touch it: `readState`
  (an input stream); `planWindow` (`is_regular_file`, `file_size`);
  `recodeLevel` (`KeySet::open` and its readers, `ReadFile` opened
  read-only; the `Keep` guard makes the set forget the file before it is
  destroyed, on every way out); for the other switches `create_hard_link`
  and `copy_file` from it. Every file made is `<name>.making/<a level's
  own name>` or under `<that>.runs`, then `state.bin` there, then the one
  rename of `.making`; what a switch cut short deletes is `.making` alone.
  Checked by the tests: the saved folder's names, bytes and modification
  times after every switch, stop, refusal and failure; link counts of 1 on
  both sides; and the whole switch on a saved search whose folder and
  files have no write permission.
- Each point of the switch, what is left and what Continue does (the
  tests cover each): refused for a state that is not such a search, a
  missing level, or no room: nothing made, the saved search as it was,
  Continue asks again or carries the full search on; a stop (pause or
  abort) or a failing disk in any level's rewrite, the state's write or
  the rename: `.making` removed, the same; a run killed: `.making` left,
  removed by the next switch; a stop after the rename: the carried-on
  folder whole (a pause keeps it, an abort deletes it, being this search's
  own, and leaves the full one); then, until stage 4, the run ends before
  any level, the folder kept.

Tests (`test_sliding_saved.cpp`, `[window][carry]`, eight new cases and one
changed; `tests/cli/test_cli.py`):
- "a saved search that keeps every level is carried on as the relaxed
  puzzle's" and "more saved searches ..." (`[slow]`): 28 switches on 9
  boards (one and two empty cells, copies, no path, the fixture, levels of
  thousands; ends 0 to 12 deep, 31 of them not as deep as their wall, 22
  deeper; `wallExtra` 0, 1 and 3; windows of 3, 5 and 6): the folder's
  name is the Efficiency mode search's, `state.bin` is byte for byte the
  state worked out in the test from the saved search's own (a serializer
  written there, not `writeState`), each of the 227 level files (69 of a
  wall) holds exactly the oracle's level told relaxed, nothing else is in
  the folder, the levels are told the oldest first, the saved search is as
  it was; carried on again it refuses ("not built yet") and stays as it is.
- "... is stopped or refused and made again": no room (the bytes it lacks
  in the message, nothing written); a pause before each of the 12 levels
  and an abort before three; a pause and an abort once all are written; a
  disk failing at 16 marks through the writing; a `.making` folder left
  behind; a state naming a level by a path; the saved search read-only;
  its older levels in an offload folder (read there, nothing changed
  there). After each the saved search is as it was and the switch made
  again gives the same folder.
- "the switches to a window of the board's own keys are what they were":
  the linked and the ranked window, windows of 3 and 4, `state.bin` byte
  for byte `BTSLSV03` as worked out in the test; Efficiency mode's switch
  on a board with ranked keys and no relaxed puzzle (`pocketBoard(1132)`)
  is the ranked one, says why it is not the relaxed puzzle's, and is
  carried on to the board's fewest moves.
- "the state of a search carried on as the relaxed puzzle's": `BTSLSV08`
  byte for byte, with and without offload folders, cut short at every
  byte, six damaged forms refused; `BTSLSV01` to `07` written and read
  with no cut and no wall.
- Session: "a paused solve is carried on in Efficiency mode from its saved
  search" (changed: the relaxed switch, `savedAs` `efficiency`, the mode
  alone allowed after it; it ends at "not built yet" until stage 4, then
  the full search is carried on to the fewest moves); "a problem paused
  before uids stays paused through a switch cut short" (no room, a failing
  disk, a pause, the whole switch: paused, its start pending, no uid, and
  the file saved and loaded again finds the full search, then the
  carried-on one too); "a search carried on before the relaxed switch is
  carried on as it is".
- Shown to fail without the change each covers (ten changes undone one at
  a time, each failing its case): the wall's levels not taken; the state
  written as `BTSLSV03`; the newest level first; `relaxed` off with
  `windowFromSaved`; the earlier switch's search not looked for; the
  refusal's look at what is saved; the gate not given; no refusal before a
  level; the full search named without the relaxed puzzle not looked for;
  the path check.
- By hand, the CLI built before this stage against the one built now, one
  thread: the full search, the ranked window and the linked window made
  from it on 6 Heart's problems 1 and 3 (44 and 40 moves) and Board 1 (50
  moves): every file of every folder identical. And the relaxed switch
  through the CLI on that Board 1 search: levels 21 to 25 of each end, 10
  files, 132,933 arrangements written again as 95,253, in the folder a
  search begun in Efficiency mode has, the saved search's names, sizes and
  modification times as they were.

Runs (2026-12-03, MacBook Air M4, one at a time):
- the sliding unit filter of rule 4 in 8 shards, dev: 53 s (50 to 80
  expected), 238 cases, all passed;
- the `[slow]` cases the stage touches (`[window][slow]`, `[carry][slow]`,
  `[offload][slow]`), one process: 110 s, 8 cases, all passed (the new one
  3.4 s, a ctest test of its own);
- the `[carry][window]` cases under the Address and UB sanitizers: 88 s,
  10 cases, clean; the `[carry][parallel]` cases under ThreadSanitizer:
  77 s, 9 cases, clean; the quick new cases eight times over in random
  order: the same each time;
- `ctest --preset dev -R "^(contract|cli|api-docs)"`: 54 s, 3 of 3 passed;
- `just regress --tier sliding`: 55 s (54 expected), 25 of 25 match (95 s
  the first time, the release build made again first);
- `just check` on `slide_saved.cpp`, `sliding_search.cpp`,
  `sliding_search_64.cpp`, `solve_session_sliding.cpp`, `cli/main.cpp`,
  `cli/options.cpp` and `test_sliding_saved.cpp` (the names check, with
  `BTSLSV08` in its list, then clang-tidy): clean, 115 s.
Not run: `just test-all`, the whole of `just test-asan` and `just
test-tsan` (rule 4); `just app-check`, `just app-test` and the e2e specs
(nothing of `web/` or the API changed, and no spec carries a search from
both ends on in the mode). Not done here: the API's descriptions of
`efficiency` and `windowFromSaved`, the guide's command-line page and
decision 0049's sentence that a relaxed window search is never made from a
search that tells every stop apart (stages 6 and 9); the cache manager's
list of window states (`cache-files.ts` knows `BTSLSV03`, `04`, `06`, `07`,
not `08`: stage 7).

Decided (2026-12-03, coordinator): Abort during the switch must only cancel
the switch and leave the paused full search (the user's 851 GB one) in
place; today `SolveSession::abort` deletes every saved search of the
problem. Stage 6 (session) makes it so and tests it; stage 7 words it in
the app. Stage 3's other decisions (names on boards without a relaxed
puzzle, earlier-switch searches carried on as they are) stand.

## Stage 4: the first level, the wall, carrying on

**Work** (`slide_level_search.h`, `LevelSearch`).
- `Side::wall`: the wall's sets, from the state.
- Taking the state up with a wall at both ends and no level made since:
  the pairs of C5 are intersected (`Merge::intersect`); one found ends the
  search `Met` at depths d and d', with the arrangement. Once looked for
  it is not looked for again (the state says so, or the wall's presence
  at both ends does: say which and why it is safe across a stop).
- `step`: for a side with a wall, the level's own merge filters every
  arrangement through `stored` and the wall (`filter`, `perFilter`), in
  each pass when the level is made in parts; the one-way merge the same.
  The counts by level are logged and kept (`SlideSearch::wallRepeats`).
  A guard count above 0: the search ends refused (item 6's words), the
  carried-on folder deleted, the saved search as it was.
- After the level is whole and saved: the wall's files go, the state
  names none. `ageOut`, the forced save (decision 0049) and the pin of the
  last save (decision 0040) are gone through for the first two levels of
  each end: no file the last save names is deleted before the next save.
- The wall is never offloaded (`slide_offload`), and counts in the disk
  the search tells it holds.
- `windowEdgeRepeats` is not counted from the wall.
- The meeting's log line in the search loop ("so the relaxed puzzle's
  goal is ... moves from its start, and the board's no fewer") is given the words of item 8 for a carried-on
  search; the rest of the words are stage 5's.

**Tests** (`test_sliding_saved.cpp`, `test_sliding.cpp`,
`[window][carry]`; the sweeps `[slow]`):
- Level for level against the oracle: on the generated cell boards and
  fixtures, for several pairs of cuts each (a full search stopped with
  `maxDepth`, then the switch), every level the engine makes at each end
  is the oracle's set, and the ends meet at the oracle's H, at an
  arrangement of the oracle's meeting level. With parts 1 to 5, with 1
  and many threads, with a memory budget that puts the levels on disk.
- The control: with the first level looked up as an ordinary one (a test
  switch, `SlideSettings::thinWall`, never set by an option), the board
  the oracle's control names gives a level that is not the oracle's.
- The guard: with `wallExtra` 0 no guard is asked; with a wall forced one
  level thinner than C2 on the control's board and the guard on, the
  search refuses, deletes its folder and leaves the full search.
- C5: a board and cuts where the ends share an arrangement before any
  level (the oracle finds them; 6 Heart's kind with e = 2, or a generated
  one) meets at once at d + d'.
- Stops: after the switch and before any level; inside the first level of
  each end; after the first end's first level and before the second's;
  each carried on to the same levels and meeting. An abort deletes the
  carried-on search and leaves the full one.
- "The one saved search to carry over", item 1's test: each short ending
  of the switch and the first level leaves a problem with no uid paused,
  its search found after a save and a load.
- The wall's files are gone after each end's first level, and the folder
  then holds what an Efficiency mode search's holds (names and count).
- ASan on the new cases; TSan on the `[parallel]` ones.

**Done when.**
- Engine and oracle agree set for set on every board and cut tried, and
  the report gives how many boards, cuts and levels that was.
- The control fails without the wall's filter.
- No test, in any order, leaves a file of the full search changed.
- `just regress --tier sliding` unchanged.

**Commit message.** `Relaxed switch 4: the first level looked up in the wall, and the search carried on to its meeting`

Done (2026-12-03): as planned, with what the plan left open said below. A
search carried on as the relaxed puzzle's now goes on from its state: the
"not built yet" refusal of stage 3 is gone. Its levels are the oracle's,
set for set, to the oracle's meeting.
- Written down before the code, for one end with cut d, e empty cells and
  a window of 3 (the other end the same; `step`'s `subtract` is the newest
  two levels, its filters the older ones):

  | Level made | Every arrangement looked up in | One-way moves' also in | Why that is enough |
  |---|---|---|---|
  | the first, from E | d and d - 1 (`subtract`); d - 2 (the window's) and the wall d - 3 to d - e - 2, then the guard d - e - 3 (`wallLook`) | the same | C2: a move from E lands in K at d - e - 2 or newer, a move that can be made backwards too |
  | the second | the first and E | d - 1 | C3: a two-way move from the first level into K is a move from K that leaves it, so from E (C1); a one-way move goes back two at most (R3), and the first level's stops are deeper than d |
  | the third | the second and the first | E | C3: the second level's stops are d + 2 deep or more |
  | from the fourth on | the newest two | the third | R3, as in any search: past K it is a search from one source |

  After the first level `ageOut` takes d - 2 out of the window and the
  wall is let go, so the second level's `stored` is d - 1 and the third's
  E: exactly the table. With a wider window the wall begins below it and
  the one-way moves are looked up in more levels than they need. C6: the
  loop's `intersect` is the other end's newest level whichever end it
  makes (E', or a level made), as the oracle's `carriedMeet`.
- `slide_level_search.h`, `LevelSearch`:
  - `commonAtCuts` (C5), at the top of the loop while both ends stand at
    their cuts (`depth == carriedFrom` at each, one of them carried on):
    the pairs of levels (i, j) with (d - i) + (d' - j) <= e - 1, each gone
    through once by `firstCommon` (two cursors a range of the keys, every
    thread a range, nothing written: a merge with `intersect` would write
    a copy of the level), the lowest key of all pairs the meeting, `Met` at
    depths d and d'. **Whether it was looked for is told by the ends
    standing at their cuts, not by the state**: no field was added to
    `BTSLSV08`. It is safe across a stop because the check reads only the
    levels the state names, which do not change until a level is whole; a
    search stopped before its first level is whole looks again when it is
    carried on and finds the same, and once either end has made a level
    the question is closed (a common arrangement would have been the
    meeting). It costs a pass over the pairs' levels each time such a
    search is taken up.
  - `wallLook`, `step`: the first level of an end at its cut (`atCut`) has
    every arrangement looked up in the end's levels below the newest two,
    the window's and the wall's, the newest first, by `Merge::filter` with
    `perFilter` on the level's own merge and on the one-way merge, in each
    pass of a level made in parts. `Merge::droppedFirst` (new,
    `slide_store.h`) counts each key by the first filter set that holds
    it, so by the newest level: what "What was measured" tells and the
    guard needs (stage 1's note). With a filter the arrangement met is one
    the filter leaves (`runMerge`; no merge had both before).
  - The counts, `SlideSearch::wallRepeats` (`SlideWallRepeats`,
    `SlideWallLevel`): for each end's first level and each level looked
    in, the arrangements found there and in no newer level, those a move
    that can be made backwards reached (exactly the oracle's `twoWay`) and
    those a one-way move reached (the oracle's `oneWay` and, besides, those
    both kinds reached, which are counted in each), and all found in the
    level. Logged at each end's first level.
  - The guard. The levels looked in are those the first level can come
    back to (e + 3) and `wallExtra` more, as far as the end holds them;
    where that is more than e + 3 and not the end's every level, the
    oldest is the guard. An arrangement found there and in no newer level
    ends the search before the level is kept (`StepEnd::Guard`,
    `guardRefused`): `SlideOutcome::Disk` with `fromSavedRefused` and
    `savedUnread`, not saved, its folder (and its folders in offload
    folders) deleted as the search ends, the full search untouched; the
    words name the level, the count and `--slide-wall-extra` one higher. A
    level made in parts ends at the first part that finds one ("N or
    more"). It follows the run's `wallExtra` and what the state holds, so
    a search made with `wallExtra` 0 and carried on with 1 has no guard
    and is not refused, and one made with 1 and carried on with 0 looks in
    e + 3 levels and asks none.
  - After the level is whole the wall leaves `Side::wall`; where the last
    save names its files (`pin`: always, with autosave) the search is
    saved at once (the forced save of decision 0049, `namedLeft`) and the
    files go only then. A stop, an abort or a failure before the level is
    whole keeps the wall and the state as they were. Without autosave
    (the tests' switch; no program sets it) nothing is pinned and the
    wall's files go at once, as a level that leaves the window does.
  - The wall is never offloaded (`windowMovable`, `offloadable` look at
    `stored` and `prev`), counts in the disk the search holds
    (`SetStore::used`), and is never counted in `windowEdgeRepeats` (of a
    first level that count is the one-way merge's in the window's own
    oldest level).
  - The meeting's log line of a carried-on search: "the board's goal is at
    least H moves from its start: the search was carried on as the relaxed
    puzzle's from a search of the board (the start end from a moves deep,
    the goal end from b), so the relaxed puzzle's own fewest moves may be
    fewer still"; every other search's line is as it was.
- `sliding_search.{h,cpp}`: `SlideSettings::thinWall` (a test switch, no
  option sets it, no part of a name): the levels a first level is taken to
  come back to, in place of e + 3. With 2 and `wallExtra` 0 the first
  level is looked up as any other level; with 2 and `wallExtra` 1 on a
  board with one empty cell the guard is the level d - 2. The oracle tells
  where the meeting has each piece (`SlideCarriedRun::meetingPlaces`).
  CLI: `-h sliding` says what the guard does.
- **For stage 5, found here** (`joinHalves`'s `asMet`): a half searched in
  the relaxed puzzle must have exactly the moves of its end of the
  meeting, and a half on the board no fewer. Of a carried-on meeting a
  relaxed half can have fewer: an end's depth is an upper bound of the
  relaxed puzzle's distance, not the distance (C4: DR <= H). And at a
  meeting found by C5 the arrangement lies in the board's own levels, at
  its end's cut or above it, so a half on the board may have fewer too
  (argued; the run below does not tell the two apart). Such a search ends
  "could not be carried on: its two ends met N moves from the start, as
  its state says, and the first half of the path has M", the meeting
  kept. A scratch run of 358 carried-on searches taken to their paths
  (150 walked cell boards, 30 small hearts, walked cell board 125 with 12
  legs, the relaxed heart, 600 boards with blocks of any shape, every
  depth a search stops at): 345 found a path (344 of the board's fewest
  moves, one of one move more, told so), 13 ended there (walked cell
  boards 23 and 125, mini heart 5, pocket board 534). So stage 5's "no
  logic of the halves changes" does not hold as written: `asMet` has to
  take "no more than" for a carried-on meeting, which the meeting's state
  must tell (`carriedFrom`, as stage 5 plans). Until then Efficiency
  mode's Continue can end so on such a board once its ends have met;
  nothing is lost (the meeting and the full search stay), and the tests
  here that go on to a path use boards where it does not happen.

Tests (`test_sliding_saved.cpp`, `[sliding][cells][window][carry]`, eight
new cases and four changed; `tests/cli/test_cli.py`):
- "a search carried on as the relaxed puzzle's makes the oracle's levels
  to its meeting" and "more searches ..." (`[slow]`, five sections), by
  `carriedOnAsOracle`: a full search stopped by `maxDepth`, the switch,
  the search to its meeting (`meetingOnly`), against `checkSlideCarriedOn`
  cut at the saved depths. Every state saved on the way names, for each
  end, exactly the oracle's sets (the board's levels told relaxed and
  each level made, read back key by key); the wall is there until its
  end's first level is whole and gone after, and the folder then holds the
  window's files and `state.bin` alone; the levels are made in the
  oracle's order; each first level's `wallRepeats` are the oracle's counts
  exactly (two fields added to the oracle for it,
  `SlideCarriedRepeats::byOneWay` and `lookedUp`); the ends meet after the
  oracle's H at the oracle's arrangement, at once where they hold one in
  common, or an end runs out where the oracle's does; DR <= H <= DB; the
  full search's folder is identical after every run. Stopped after every
  level and carried on (so: a stop after the switch, between the two ends'
  first levels, between any two levels), and in one run (every save read
  as it is written, and at every line the search logs the state on the
  disk names only files that are there). Only cuts whose oracle
  `outsideWindow` is 0 (stage 1's decision): none had to be left out.
  - Quick: 17 searches on 10 boards (one and two empty cells, copies, no
    path, the fixture, levels of hundreds), 43 levels compared; 3 met at
    once (C5), 2 ran out, 4 met under DB and 7 over DR.
  - Slow: 330 searches on 185 boards, 761 levels: the wide heart from 9,
    12, 15, 16 and 17 moves in 1 to 5 parts, on 1 and 8 threads, with
    every set on the disk, `wallExtra` 0 and 3, windows of 5 and 6 (1,023
    arrangements found below the newest two levels, 49 of them also in the
    walls' own levels); 56 walked cell boards, 32 small hearts, 25 cell
    boards (22 searches without a path), 71 boards with blocks of any
    shape (three and more empty cells, 10 met at once), each from a move
    short of its fewest and from half of them, each run another way.
  With the stop cases below: 368 searches, 342 pairs of board and cut on
  about 190 boards, 895 levels compared set for set, 393 first levels
  counted against the oracle.
- "the first level of a carried-on search made as any other takes
  searched arrangements for new" (the control): `thinWall` 2 and
  `wallExtra` 0 on five first levels (the deep cell board, mini heart 1,
  cell board 14, the wide heart at both ends): the level is the oracle's
  and, beside, exactly the arrangements the oracle counts two levels or
  more below the cut (60 in all; a one-way move's at d - 2 not among
  them, which any level finds), each one of the end's older levels; with
  the wall it is the oracle's set. Of the boards stage 1's control names
  only walked cell board 4 leaks at a depth a search stops at, and there
  in the level that meets, which no state holds: the guard's case is that
  arrangement.
- "a carried-on search whose guard level holds an arrangement refuses and
  leaves the saved search": walked cell board 4 (one empty cell) with
  `thinWall` 2 and `wallExtra` 1 (a wall one level thinner than C2 asks,
  the guard on): refused at the goal end's first level with the words,
  nothing of the carried-on search left, the full search as it was; in
  one run and in parts; with `wallExtra` 0 no guard and no refusal; as it
  is meant, the guard a level lower holds none. The wide heart (two empty
  cells): refused for 10 arrangements (in parts: "or more"); and with the
  guard a level lower, which holds stops of arrangements that the level
  above holds too, nothing counts against it (the count by newest level).
- "a carried-on search stopped inside its first levels is carried on to
  the same meeting" and "... with larger levels ..." (`[slow]`): in the
  first level of each end, a pause in a later pass (the search as it was,
  its wall kept), an abort (the carried-on search gone, the full one
  kept, the switch made again) and a disk failing at marks through the
  level's writing (saved at its last whole level each time), then on to
  the oracle's levels and meeting: 12 stops and 84 failing disks on three
  boards.
- "a carried-on search on a full disk moves its window's levels and never
  its wall": with an offload folder and disks too small, the window's
  levels before the newest go there and are read there, each wall stays in
  the search's folder (10 states name a wall beside moved levels), every
  state the oracle's sets, the meeting the oracle's.
- Session: "a paused solve is carried on in Efficiency mode from its saved
  search" (changed: a level made, two more with the mode alone, the full
  search carried on as it was to the fewest moves; and carried on in the
  mode to its end, a path of the fewest moves); "a problem paused before
  uids stays paused through a switch cut short" (changed: also the switch
  whole and stopped before any level, a disk failing in the first level,
  a stop after it); "a problem paused before uids stays paused when the
  guard refuses" (new: paused, its start pending, no uid, the carried-on
  search gone, the full search found by the file saved and loaded, the
  note with the words; then carried on as meant to a solution). An abort
  in the session is stage 6's (stage 3's decision).
- Stage 3's cases: the "not built yet" checks are a search taken up and
  stopped at once again. CLI: the carried-on search of the heart fixture
  taken to its meeting (the ends hold an arrangement in common: met at
  once), the full search's folder as it was.
- Shown to fail without the change each covers (one change undone at a
  time): the first level made as any other (the level sets, the counts
  and the meeting all differ); the ends not looked through for a common
  arrangement; the guard never ending the search; the wall kept after the
  first level; the wall's files deleted while the last save names them;
  the guard counting what its level holds whatever newer levels hold; the
  wall's own levels not looked in (only the window's); the wall handed to
  the offload mover (that case does not end: stopped by hand). Not shown:
  the arrangement met taken before the filter (C1 and C5 say no board can
  tell the two apart), and a common arrangement found only in a pair of
  levels below the edges (on every board found the lowest lay in the
  edges' pair too).

Runs (2026-12-03, MacBook Air M4, one at a time):
- the sliding unit filter of rule 4 in 8 shards, dev: 62 s (50 to 80
  expected), 244 cases, all passed; in two other orders (`--rng-seed` 2
  and 3): 72 and 65 s, the same;
- the `[slow]` cases the stage touches (`[window]`, `[carry]`,
  `[offload]`, `[parts]`, `[relaxed]` and `[cells]` with `[slow]`), one
  process: 271 s, 15 cases, all passed (the two new ones 74 s over their
  five sections and 30 s, each a ctest test of its own);
- the `[carry][window]` cases under the Address and UB sanitizers: 426 s,
  18 cases, clean; under ThreadSanitizer the quick `[parallel]` ones 69 s,
  13 cases, and the slow ones 303 s, 4 cases, clean;
- `ctest --preset dev -R "^(contract|cli|api-docs)"`: 54 s, 3 of 3 passed;
- `just regress --tier sliding`: 62 s (54 expected; the release build's
  tests made again first), 25 of 25 match; the quick `[carry][window]`
  cases in the release build as well: 14 cases, all passed;
- `just check` on `sliding_search.cpp`, `sliding_search_64.cpp`,
  `cli/options.cpp` and `test_sliding_saved.cpp` (the names check, then
  clang-tidy): clean, 121 s.
Not run: `just test-all`, the whole of `just test-asan` and `just
test-tsan` (rule 4), so docs/TEST-SUITES.md's rows are not measured again:
the six new quick cases take about 26 s of one core between them (the
shards' wall time went from 53 to 62 s), the two slow ones are ctest tests
of 74 and 30 s; `just app-check`, `just app-test` and the e2e specs
(nothing of `web/` or the API changed). Not measured: anything at scale
(the first level's lookup of every arrangement in e + 2 or e + 3 levels,
the pass over the edges for C5): stage 8. Not done here: the meeting's
state with `carriedFrom` and the halves of a carried-on meeting (stage 5,
with the finding above), the API and the CLI's lines (stage 6), the
session's Abort (stage 6), decision 0049's sentence (stage 9).

Decided (2026-12-03, coordinator): stage 5 does change one piece of the
halves' logic: `joinHalves`'s `asMet` takes "no more than the meeting's
depth" for a carried-on meeting (H is an upper bound of the relaxed half,
C4), and the path kept is the shorter. Stage 4's "For stage 5, found here"
paragraph says what was measured. The session's note after a guard refusal
("Nothing was searched") is reworded in stage 5 or 6.

## Audit A: stages 1 to 4

**Who.** A fresh Fable 5.2 agent at high, with the audits' brief. It asks
for findings only.

**What it checks.**
1. **The argument.** C1 to C6 read against the code they are claims
   about: `SlideMover::relaxedAt` (which moves are told, which one-way),
   `CellModel::make` (what R2 really proves), `LevelSearch::step`'s
   lookups. For each claim: true as written, true with a condition the
   plan misses, or false. In particular C2's bound with a wide block,
   with copies of a small piece, and with e >= 2; and whether "the depth
   changes by at most one from stop to stop" holds for depths counted
   backwards from the goal.
2. **The oracle is independent.** `checkSlideCarriedOn` shares no code
   with the engine's switch beyond the mover and the model; a bug in the
   engine's path could not also be in it. Mutations: change the oracle's
   K to leave out a level and see its own tests fail.
3. **Break it.** New boards, not the tests' seeds: at least 200 generated
   boards across e = 1, 2, 3, random cuts, engine against oracle, through
   the CLI or a scratch test. Then the thin-wall control on them: how
   often does a wall of C2's depth less one leak, and does any board leak
   with the full wall (the guard's count)? And for every board, with e =
   1 and e >= 2 apart: the count of the first level's repeats in each
   level older than d - 2. "The direction after this plan", answer 2,
   waits on that number: report it whatever it is, as a table.
4. **The first three levels.** For each end and each of its first three
   levels after the switch, which sets the code looks every arrangement
   up in and which only one-way moves, read from the code, against C2 and
   C3.
5. **Stops.** A stop, a pause, an abort and a full disk at: each level of
   the rewrite; between the rename and the first save; inside each end's
   first level; between the two ends' first levels. What is on the disk,
   what Continue does, and that no state names a file that is gone.
6. **The saved search is only read.** Every path from `windowFromBoard`
   to a file of the full search's folder or its offload folders: opened
   how, and can any of them write, rename, link or delete. `Keep` in
   `recodeLevel`; `undo` in `convertToWindow` (it removes `.making` only);
   the refusal of a guard hit (it removes the carried-on folder only).
7. **Nothing else changed.** With `windowFromSaved` off: names, levels,
   `state.bin` bytes and text of the sliding fixtures (`just regress
   --tier sliding`, `just regress-text --tier sliding`), and today's two
   switches.
8. **The tests fail when they should.** For five of the new cases chosen
   by the auditor: undo the change each covers (in a scratch copy of the
   file) and see it fail.

**Verdict.** Go, go with fixes, or no-go. A claim found false is a no-go
whatever else holds.

Audit A (2026-12-03): go with fixes. Decided by the coordinator:
- R3 and C3 hold with a condition: R3 was never broken on 1 or 2 empty cells
  (about 1,000 boards, 6 Heart, Board 1), and breaks only with 3 or more empty
  cells and a block of more than one cell (91 of 285 such boards; 3 repeats
  at d - 3 were found on those only). Efficiency mode from the first move
  has the same soft spot. The engine does nothing different there: slow,
  never wrong (every engine run met at the oracle's H). "Why it is right"
  states the condition.
- Abort deleting the full search (finding 1) is stage 6's, as decided above,
  with a session test that aborts at each moment of the switch. The finished
  solve's discarding every saved search is by design; the app's words in
  stage 7 say that the paused full search is deleted when the solve ends.
- The guard refusal's note (finding 4): stage 5 rewords it (a level was
  searched; the app cannot set `--slide-wall-extra`, so the app's note says
  to Abort and Solve again in the other type, and says Abort now keeps
  the full search).

## Stage 5: the meeting, the halves, the words

**Work.**
- `slide_store.h`, `slide_saved.cpp`: the meeting's state carries
  `carriedFrom` (the next free signature; a `BTSLSV06` meeting read as not
  carried on).
- `sliding_search.cpp` (`findSlidePath`, `searchSplit`, `joinHalves`):
  `SlideSearch::carriedFrom` set from the state. No logic of the halves
  changes: the fewest-moves rule reads H where it read D. The log lines
  and `SlideSearch::relaxedMoves` / `addedMoves` keep their numbers; their
  doc comments say what the first is for a carried-on search (a lower
  bound of the board's fewest, at least the relaxed puzzle's).
- `solve_session_sliding.cpp`: the note, the Details line, the Performance
  Analysis line and the CLI's `relaxed:` line each have a carried-on
  wording: "carried on from move N as the relaxed puzzle", "the board's
  fewest moves are at least H", "this solution has H + r, at most r more
  than the fewest", and for r = 0 "the fewest moves". Never "the relaxed
  puzzle's fewest moves are H".
- `visited` where it is shown for a carried-on search: "arrangements
  visited (N of them before move M, with every stop told apart)".

**Tests** (`test_sliding.cpp`, `test_sliding_saved.cpp`,
`test_sliding_session.cpp`, `[carry]`): on boards where H = DB, where DR =
H < DB, and where DR < H < DB or DR < H = DB (6 Heart Problem 2's kind;
the oracle finds generated ones): the path is a path of the board, every
step a move (`replayPath`'s checks), of H + r moves with r as told; r = 0
only with H moves; the note's words for each. A stop in each of the four
halves of a carried-on meeting is carried on there. A `BTSLSV06` meeting
still reads.

**Done when.** The report lists every sentence found and its wording; on
no board tried does a text claim fewer moves than DB or call a path the
fewest that is not.

**Commit message.** `Relaxed switch 5: a carried-on search's meeting, its halves and what it says of its moves`

Done (2026-12-03): as planned, with the one change of the halves' logic
the coordinator decided after stage 4, and what the plan left open said
below.
- The meeting's state: `BTSLSV09`, `BTSLSV06` with each end's cut and
  `SavedSearch::carriedVisited` after it, written when a meeting has a
  cut; `BTSLSV06` and `BTSLSV04` are read as before (no cut). `LevelSearch`
  writes it (`saveMeeting`) and takes it up (the cuts back into
  `Side::carriedFrom`); `SlideMeeting::carriedFrom` and
  `SlideSearch::carriedFrom`, `carriedVisited` tell them (set when such a
  search is taken up; a half's search never has them). A meeting taken up
  from the state may stand on an end's own arrangement at depths that are
  the cuts (C5): its depth check allows that for a carried-on state alone.
- **`BTSLSV08` changed in place** (unreleased): the count the saved search
  had visited (`carriedVisited`) after the ends' cuts and walls, before the
  offload folders, so that `visited` can be told as its two kinds. Folders
  made by stages 3 and 4 builds are taken for damaged ones (scratch only:
  no agent ran the switch on the user's search). `convertToWindow` sets it;
  stage 3's serializer in the test writes it.
- `joinHalves` (`movesFit`, used by `asMet` and by the paths read back
  from the state): at a carried-on meeting a half in the relaxed puzzle may
  have no more moves than its end's depth, and a half on the board any
  number. The plan said only the relaxed half; the runs found the board's
  half shorter too, and not only at a C5 meeting: where an end still stood
  at its cut when the ends met, the meeting is an arrangement of its edge,
  which may hold stops of older levels nearer that end (walked cell board
  125 from 4 moves: two halves on the board under their depths, H the
  board's fewest). The whole path on the board is no shorter than H (C4,
  asserted); the rest of the rule is the same with H for D, and the path
  kept is the shorter. The relaxed puzzle's halves of a carried-on meeting
  tell 0 moves in the progress (not known until searched).
- The words, every sentence found (the report lists each with its wording):
  where a carried-on search would have said its moves are the relaxed
  puzzle's, it now says "carried on from move M as the relaxed puzzle: the
  board's fewest moves are at least H", and of the path "this solution has
  H + r, at most r more than the fewest", or "the fewest moves" with r 0:
  `joinHalves`' log lines, the session's path and meeting log lines, its
  notes (the meeting alone, the relaxed paths' note), the CLI's `met:`,
  `relaxed:` and summary lines, two `-h sliding` sentences. `visited` in the
  level search's and the session's lines: "V arrangements visited (N of
  them before move M, with every stop told apart)". With r 0 there is no
  note, as for any relaxed search. The app's Details line and Performance
  Analysis show nothing of a relaxed search's moves today (stage 7's).
- The guard's note (`SolveSession`'s `guardWhy`, from `wallRepeats`): what
  was found, in the app's words, "That level was searched and dropped, and
  the search carried on is deleted; the paused search is kept as it was
  unless you abort", then turn the mode off and Continue, or Abort and
  Solve again in Efficiency mode from the first move or in another search
  type. The search's own error, with `--slide-wall-extra`, stays for the
  CLI and the log.

Tests (`[carry]`; `test_sliding_saved.cpp`, `tests/cli/test_cli.py`):
- "a search carried on as the relaxed puzzle's is taken to its path"
  (`carriedToPath`): 10 searches on 9 boards, H the board's fewest on 4,
  the relaxed puzzle's fewest under the board's on 2, above the relaxed
  puzzle's on 7 (4 of them under the board's), met at once on 3, the
  relaxed halves searched on 7 and under H on 4; the path a path of
  the board (`checkGridPath`), H + r moves, DR <= H <= DB, no fewer than DB
  and r 0 only with DB; the cuts and the count told; the log's words and
  never the relaxed puzzle's; the full search as it was. Then a pause in
  each of the four halves of mini heart 20's path (`BTSLSV09` saved) and
  carried on there.
- "more searches ... are taken to their paths" (`[slow]`, three
  sections): 191 searches on 108 generated boards (walked cell boards,
  small hearts with and without copies, boards with blocks of any shape),
  each from a move short of its fewest and from half of them: 173 with H
  the board's fewest, 15 at the relaxed puzzle's under the board's, 20
  above the relaxed puzzle's, 12 met at once, the relaxed halves searched on 54 (4 under H),
  19 with r above 0 (one of them H the board's fewest and the path a move
  longer, told so). No text claimed fewer moves than DB, none called a path
  the fewest that was not.
- Session: "a solve carried on as the relaxed puzzle's says what its moves
  are" (mini heart 20 from 7: the note's words, H 14, the solution 15, the
  log line); "a paused solve is carried on ..." (changed: r 0, no note, the
  log's words); "... stays paused when the guard refuses" (changed: the new
  note, no "Nothing was searched", no `--slide-wall-extra`; the log has the
  search's own words). The state test: `BTSLSV08` with the count, `BTSLSV09`
  byte for byte, cut short in what it adds, two damaged forms;
  `carriedOnAsOracle` checks the meeting's cuts and the count. CLI: the
  heart fixture carried on, its `met:` line and summary, then its path and
  `relaxed:` line.
- Shown to fail without the change: with `asMet` as it was, 6 of the 10
  quick searches end "could not be carried on" (walked cell boards 23 from
  2 and 3, 125 from 4, 125 with 12 legs, pocket board 534 and one more);
  with the board's half held to "no fewer", 2 of them and 5 of the sweep's.

Runs (2026-12-03, MacBook Air M4, one at a time):
- the sliding unit filter of rule 4 in 8 shards, dev: 62 s (50 to 80
  expected), 246 cases, all passed; with `--rng-seed` 2 and 3: 72 and 65 s;
- the `[slow]` cases the stage touches (`[window]`, `[carry]`, `[offload]`,
  `[parts]`, `[relaxed]`, `[cells]` with `[slow]`), one process: 298 s, 16
  cases, all passed (the new one 28 s, a ctest test of its own);
- under the Address and UB sanitizers the six new and changed quick cases,
  23 s, and the new slow one, 65 s: clean; under ThreadSanitizer the five
  new and changed `[parallel]` cases: 66 s, clean;
- `ctest --preset dev -R "^(contract|cli|api-docs)"`: 54 s, 3 of 3 passed;
- `just regress --tier sliding`: 99 s (54 expected; the release build made
  again first), 25 of 25 match;
- `just check-names`, and `just check` on `slide_saved.cpp`,
  `sliding_search.cpp`, `sliding_search_64.cpp`,
  `solve_session_sliding.cpp`, `cli/main.cpp`, `cli/options.cpp`,
  `test_sliding_saved.cpp`: clean, 122 s.
Not run: `just test-all`, the whole of `just test-asan` and `just
test-tsan` (rule 4); `just app-check`, `just app-test` and the e2e specs
(nothing of `web/` or the API changed). Left for later stages: the API's
`slideHalf.moves` description (0 for a carried-on meeting's relaxed halves
too) and `slideCarriedFrom`, the CLI's `--json` `"carriedFrom"` (stage 6);
the cache manager's list of meeting states (`cache-files.ts` knows
`BTSLSV04` and `06`, not `09`; stage 7).

Audit fixes (2026-12-03): `joinHalves` now refuses a carried-on meeting
whose relaxed puzzle's path, replayed on the board, comes to fewer moves
than H, as it refuses the path searched on the board (`refuseJoin`, the
meeting kept; before, that path was kept and `addedMoves` wrapped below 0).
Test: "a carried-on meeting whose relaxed path replayed on the board is
shorter than its moves is refused" (mini heart 20 from 7, paused in its
relaxed first half, the state made to say 17 moves and a path on the board
of 18), shown to fail without the check (a path returned, no refusal). The
API's `slideHalf` description says 0 moves also for a carried-on meeting's
halves (on the board fewer as well; in the relaxed puzzle no more than the
end's depth); `docs/API.md` and `api.generated.ts` made again. Runs as in
stage 6's audit fixes below.

## Stage 6: engine, API, CLI

**Work.**
- `api/types.json`: `SolveProgress.slideCarriedFrom` (the two cuts);
  `sliding.resumeAdvice`: `carryOn` (`relaxed`, `ranked`, `linked` or
  none: what Continue in Efficiency mode would make of the saved search),
  the bytes it would write again and the room it needs; the descriptions
  of `SlidingOptions.efficiency` and `windowFromSaved` rewritten (they say
  "not as the relaxed puzzle"); `python3 api/gen_api_md.py`; contract
  calls.
- The session: `resumeAdvice`'s answers from the same sums as
  `windowFromBoard`'s room check (called, never summed again); the phase
  told while the levels are written again (`pickingUpSince`, each level a
  merge) names the level and how many are left.
- CLI: `--slide-carry-check` (item 9: read-only, text and `--json`); the
  switch's lines in text and `--json` (`"carriedFrom"`, the wall's counts
  by level); `-h sliding` and `-h` for the new options.

**Tests.** Contract (`resumeAdvice` with the new fields on a paused full
search with and without a relaxed puzzle; a solve carried on, its
`slideCarriedFrom`); `tests/cli` (the check's output; the folder
unchanged by it, listing and modification times compared; the switch's
lines); `ctest --preset dev -R "^(contract|cli|api-docs)"`; `just
regress-text --tier sliding` unchanged.

**Done when.** `--slide-carry-check` is shown to write nothing; `docs/API.md`
is fresh; the contract's coverage check passes.

**Commit message.** `Engine: a full search carried on as the relaxed puzzle's (resumeAdvice.carryOn, slideCarriedFrom, --slide-carry-check)`

Done (2026-12-03): as planned, with the coordinator's two additions (an
Abort that keeps the paused search; the bound of the halves a refusal, not
an assert) and what the plan left open said below.
- The advice, by the switch's own sums: `slideCarryPlan` (and
  `pendingCarryPlan` for a paused solve, `Document::slideCarryPlan`) goes
  through `findSlidePath`'s attempts as `searchTables` does (the earlier
  switch's search, `slideAttempts`, `eachKey`) with `tableCarry`, which takes
  each of `tableSearch`'s branches and, where it would make the window,
  `planCarry`: the same `planWindow` and, for levels written again, the room
  check the switch makes, now one function both call (`carryRoomFor`,
  `carryRoomWhy`, `recode.room` in `windowWrittenAgain`). Nothing is written:
  the state is read, the level files looked at. `SlideCarryPlan`: `carryOn`
  (`SlideCarryOn` none, relaxed, ranked, linked), the saved search and the
  folder it would make, the depths, the levels in the order written (end,
  level, bytes, wall), their bytes, the room needed and free, why it lacks
  room (the refusal's own words) and, with none, why (a refusal's words).
- API: `sliding.resumeAdvice` gets `carryOn` (with the options' efficiency
  and windowFromSaved taken as on) and `carry` (`from`, `levels`,
  `wallLevels`, `bytes`, `room`, `roomFree`, `roomWhy`; null with none);
  `SolveProgress.slideCarriedFrom` (the cuts, from the search's take-up, kept
  while paused, cleared by an abort, a guard refusal and a new run) and
  `slideRewrite` (`end`, `level`, `written`, `levels`: the level the switch
  writes again, `SlideCarryProgress` told through `LevelRecode::writing`);
  the descriptions of `efficiency` and `windowFromSaved` rewritten (the
  relaxed switch, the room refusal, Abort). `test_api_tables` lists the two
  new enums (each from one switch). `web/src/demo/main.ts` gets the two new
  progress fields as null: the generated type requires them and
  `just app-check` failed without (the one change in `web/` beside the
  generated file).
- CLI: `--slide-carry-check` (with `--slide-window N` or
  `--slide-efficiency`; implies `-d`; refused with `--restart` or `--save`):
  for each start, the folder found, the depths, what it would be carried on
  as, each level with its bytes (the wall's marked), the bytes and the room
  against the disk the search may use, why not; `--json` one object
  `{"carryCheck":[...]}`. It takes no lock file (the only write a solve's
  setup makes) and the search writes nothing. The switch's lines: "carried
  on as the relaxed puzzle's search ... from move N (the start end a moves
  deep, the goal end b)" and a `wall:` line for each end's first level (each
  level looked in, two-way and one-way, the guard marked); `--json`
  `"carriedFrom"` and `"wall"` (end, cut, guard, levels with `twoWay`,
  `oneWay`, `inLevel`). `-h sliding` has the option.
- (a) Abort. `SlideRun::keptFull`: at a Continue (Mode::Resume) of a sliding
  solve with Efficiency mode applying, the problem's saved searches that
  keep every level (state with no window and no meeting). An abort that ends
  such a run, the start still pending, ends it as a pause (`endRun`:
  `abortKeepsFull`, `abortKept`), and `abort()` then deletes the problem's
  other saved searches (what is left of the search with the window: the
  level search already deleted its own on the abort) and keeps those, the
  solve Paused with its position and start, the note "The search carried on
  in Efficiency mode was aborted and deleted. The paused search it was
  carried on from is kept as it was, and the solve stays paused: Continue
  carries it on, and Abort now throws it away." What Abort means now:
  1. a run carried on in Efficiency mode after a pause while a search of
     the problem that keeps every level is saved (the switch's run, at any
     moment: before the switch, while its levels are written again, in the
     levels of the search carried on, in its halves; and any later run of
     that search while the full one is saved): cancels that run's search
     with a window, keeps the full search, the solve stays paused;
  2. a solve merely paused (no run active), whatever is saved beside it:
     throws everything away as ever, the full search too;
  3. any other run: as ever.
  A run that ended on its own before it saw the abort (finished, or paused
  for the disk) is thrown away as ever. `SolveSessionTestAccess` gets
  `onLog` (a hook in `addLog`, set only between runs) and `requestAbort`.
- (b) `joinHalves`: a carried-on path on the board shorter than H (C4) is now
  the refusal a saved search that cannot be carried on gets (`refuseJoin`:
  Disk, `savedUnread`, the meeting and its first half kept, "... could not
  be carried on: its two ends met after H moves, carried on as the relaxed
  puzzle's from move M, which should be no more than the board's fewest, and
  the path searched on the board through the arrangement they met at has
  P. It is kept as it is."); `asMet`'s own assert is held to searches not
  carried on (a carried-on half that breaks its bound takes the same
  refusal). An `SL_ASSERT` there threw `InternalError`, which the session
  takes for a failed run (`failRun`): the solve thrown away, so a problem
  without a uid would lose its saved searches' names.
- Decided here, the plan being silent: `carryOn` for linked and ranked
  switches too (the plan named them); `roomWhy` the refusal's reason text;
  the cuts in the progress kept while paused (the Details line of stage 7
  can read them while a run has taken the search up since the app started;
  before that, `resumeAdvice`'s `savedAs` efficiency); the new fixture
  `tests/data/puzzles/sliding/slide_carried_cells.xmpuzzle` (the unit tests'
  deep cell board, written by `savePuzzle`), the only fixture whose carried-on
  search makes a first level at each end, for the CLI's `wall:` lines (it is
  in no regression corpus and no sweep). docs/ARCHITECTURE.md was 506 prose
  lines (over the map test's 500, from stages 4 and 5: the web unit test
  failed on it); the halves' rule is now two long items, 497.

Tests (`[carry]`; three new cases in `test_sliding_saved.cpp`, contract and
CLI checks):
- "what a switch would make of a saved search is told before it with
  nothing written": the deep cell board's relaxed switch (the plan's
  folder, depths, levels with a wall, bytes, room; then the switch itself:
  the levels its log says it writes are the plan's, in the plan's order, its
  folder holds the plan's files and `state.bin`, `SlideCarryProgress` the
  cuts), no room (the plan's `roomWhy` is the refusal's reason, word for
  word), the linked window, the ranked window on `pocketBoard(1132)`, a
  level missing (the plan's `why` is the refusal's error), nothing saved,
  nothing once made; the whole work folder (names, sizes, modification
  times, folders' too) as it was after every look.
- "a carried-on meeting whose path on the board is shorter than its moves
  is refused": mini heart 20 from 7 moves, paused in its first half, the
  meeting's state made to say 24 moves: refused with the words, the meeting
  and the full search kept, refused the same again.
- Session: "abort while a paused search is carried on in Efficiency mode
  keeps it" (a problem without a uid): an abort right after Continue asked
  for the switch, while the levels are written again (after the first,
  through a log hook), in the first levels of the search carried on (the run
  that made it, and a later run in the mode alone): each time paused, the
  start pending, no uid, the note, the full search's folder identical, the
  file saved and loaded finding it alone (`pendingCarryPlan` relaxed again);
  then the solve merely paused with both searches saved: Abort throws both
  away, Idle.
- Contract: `sliding_carried_on_as_relaxed` (the heart paused out of disk
  with both ends a move deep: `carryOn` relaxed, `carry` with no room and
  then with room, the same with windowFromSaved, none without nested slides,
  the folder's files as they were; carried on to the board's 3 moves,
  `slideCarriedFrom` the cuts, `slideRewrite` as told); the earlier
  `resumeAdvice` checks with `carryOn` none and `carry` null (nothing paused,
  the search v1.8.1 saved from the start alone). CLI: the check in text and
  JSON, no room, the work folder's every file and folder (and itself) by
  name, size and modification time before and after the three checks; with
  nothing saved; refusals; help; the switch's JSON `carriedFrom`; on
  `slide_carried_cells` the switch's line and the `wall:` lines, and in JSON
  `wall`.
- Shown to fail without the change: `abortKeepsFull` false (the abort case:
  the full search gone, the problem unsolved); the old `SL_ASSERT` (the
  refusal case: `InternalError` thrown out of `findSlidePath`); the plan
  taking one wall level fewer (the plan case: the levels and the order
  differ).

Runs (2026-12-03, MacBook Air M4, one at a time):
- the sliding unit filter of rule 4 in 8 shards, dev: 62 s (50 to 80
  expected), 249 cases, all passed; `[api]` and `[session]~[slow]`: 5 and 72
  cases, passed; the abort case 15 times in dev and 5 under TSan: passed;
- the `[slow]` cases of `[window]`, `[carry]`, `[offload]`, `[parts]`,
  `[relaxed]`, `[cells]`, one process: 297 s, 16 cases, all passed;
- the three new cases and `[api]` under the Address and UB sanitizers: 5 s,
  clean; the three new cases (all `[parallel]`) under ThreadSanitizer: 5 s,
  clean;
- `ctest --preset dev -R "^(contract|cli|api-docs)"`: 56 s (54 expected), 3
  of 3 passed;
- `just regress --tier sliding`: 57 s (54 expected), 25 of 25 match; `just
  regress-text --tier sliding`: 261 s (255 expected), 170 of 170 match;
- `just check-names` and `just check` on the 13 changed sources: clean,
  133 s;
- `just app-check` (after `just app-install`, the worktree had no packages):
  20 s (16 expected), clean; `just app-test`: 50 s (50 expected), 1020
  passed (the first run failed on a British spelling in a comment and the map's
  prose count, both fixed).
Not run: `just test-all`, the whole of `just test-asan` and `just
test-tsan`, the e2e specs (rule 4; nothing of the app's screens changed).
Left for stage 7: the app's words for `carryOn`, `slideRewrite`, the cuts
and Abort; `cache-files.ts` and `BTSLSV08`, `09`; the site's demo is stale
by this stage's change of `api/` and `web/src` (`just site-demo`).

Audit fixes (2026-12-03):
- Abort keeps only the saved search the run's search is carried on from.
  `sliding::carrySource` (per start: the folder the switch reads,
  `slideCarryPlan`'s `from`, or, the search with the window saved already,
  the one it was made from and still saved beside it, `SlideCarryPlan::
  madeFrom`, found as the switch finds it; with that search's folder).
  `SlideRun::carrySources` holds it for each pending start at launch,
  `keptFull` the ones whose search is under way or was stopped
  (`trackCarried`; the first start's at launch, for an abort before any
  search), and `abortKeepsFull` holds only while that folder still reads as
  a search with no window and no meeting. `abortKeptFull` deletes only that
  start's window folder (no longer every other saved search of the problem)
  and works in `runOptions_`'s folder. Before, any saved folder of the
  problem with no window and no meeting counted: a path half's search (a
  search begun in the mode from the first move, paused in its first half,
  then Continue and Abort left it Paused with nothing saved and a false
  note), or another start's full search.
- The switch's room check (`carryRoomFor`, so `resumeAdvice` too) takes the
  level search's own budget (`searchDiskFor`, now shared with
  `setDiskBudget`: the GB budget and `diskPercent`, the smaller counting,
  held to the free space), held to leave `diskMinFree` free; `roomWhy` names
  the limit ("P% of the S disk, as asked", "what leaves the N asked to be
  kept free there", the automatic share or the free space, or "the disk
  budget asked for"). `roomFree`'s API description says so.
- CLI: the "carried on as the relaxed puzzle's search ..." line and the
  `fromSaved` count only where the guard did not refuse (the search made
  is deleted then; the refusal says so); `bytesWords` gone, the carry check
  prints with `sliding::bytesText` (moved from `slide_store.h`'s `detail`
  to `sliding_search.h`), the refusal's own unit.
- docs/ARCHITECTURE.md: 463 lines besides the map (was 497 of 500): the
  slide search's rules from stages 4 to 6 said in fewer words, and its and
  the session's rules unwrapped (one line an item, the words unchanged), a
  rule for the abort added.
Tests: "abort keeps only the saved search the run carries on from" (new,
two sections: begun in the mode and aborted in its first half; two starts,
the first carried on to its path, the second searched from the first move
in the mode and aborted: each Idle, nothing saved), both shown to fail
without the session's change (Paused, the note); the plan case gains a
share of the disk refusing the switch, the same with a GB budget that has
room, and the free space to leave (each `roomWhy` and the switch's refusal
word for word), shown to fail with the old room check, and `madeFrom` once
made. Not tested: the CLI's guard line (no CLI option makes the guard
refuse; `thinWall` is the tests').
Runs (2026-12-03, MacBook Air M4, one at a time):
- the sliding unit filter of rule 4 in 8 shards, dev: 62 s (50 to 80
  expected), 251 cases, all passed;
- the `[slow][carry]` cases (the switch, the halves), one process: 210 s, 6
  cases, all passed;
- the four new and changed cases under the Address and UB sanitizers: 6 s,
  and under ThreadSanitizer: 7 s, clean;
- `ctest --preset dev -R "^(contract|cli|api-docs)"`: 56 s (54 expected), 3
  of 3 passed;
- `just regress --tier sliding`: 98 s with the release build made again
  (54 expected), 25 of 25 match;
- `just check` on `cli/main.cpp`, `slide_saved.cpp`, `sliding_search.cpp`,
  `sliding_search_64.cpp`, `solve_session.cpp`, `solve_session_sliding.cpp`,
  `test_sliding_saved.cpp`: 123 s, one finding in the test (an integer
  division), fixed and checked again clean, 67 s;
- `just app-check`: 19 s (16 expected), clean; `just app-test`: 50 s (50
  expected), 1020 passed.
Not run: `just test-all`, the whole of `just test-asan` and `just test-tsan`,
`just regress-text` (nothing it prints changed), the e2e specs (rule 4).

## Stage 6b: the saved search deleted once no longer needed

"What is built" item 13: the user chose, on 2026-12-03, that the search
that kept every level goes by itself once the carried-on search no longer
needs it, rather than the app asking.

**Work.**
- `slide_store.h`, `slide_saved.cpp`: the carried-on state records the
  name (search key) of the search it was made from, and whether that
  search is still to be deleted. The unreleased `BTSLSV08` is extended in
  place or the next number taken: the agent's choice, said in the report
  (no release has written `BTSLSV08`). A state written before this stage
  (none outside the tests) reads as "nothing recorded": nothing is
  deleted for it.
- `slide_level_search.h` (`LevelSearch`): at the first save after which
  the state holds no wall at either end (each end's first level made, the
  guard at 0) or the ends have met, and only after that save is whole on
  the disk:
  - the old search's `state.bin` read: the same problem, the recorded
    search key, no window, no meeting. Anything else (missing, damaged,
    another search, a window) is not deleted, and the log says why;
  - deleted with its offload folders (`removeSearchFolder`), its bytes
    counted first (`sharedFileBytes` left out: a linked window's files
    are not freed);
  - the state saved again saying it is done, so it is never tried twice.
  A take-up of a carried-on state that says the deletion is still to do
  (a crash or stop between the save and the deletion) does it before the
  next level, by the same checks.
- With `SlideSettings::keepSaved` (CLI `--slide-keep-saved`) nothing is
  deleted and the state says so; not part of the search's name.
- The session (`solve_session_sliding.cpp`): stage 6's Abort keeps the old
  search only while it is there; once deleted, Abort is as ever. The
  solve's note: "The search that kept every level (N GB in <folder>) is no
  longer needed and was deleted." Where the deletion was refused, the
  note says the folder is kept and why.
- API: `SolveProgress.slideFreed` (the folder and the bytes, null until
  done), `sliding.resumeAdvice`'s carry description says the old search
  is deleted once the first levels are made; `python3 api/gen_api_md.py`;
  a contract call.
- CLI: the deletion's line (text and `--json` `"freed"`); `-h sliding`.

**Tests** (`test_sliding_saved.cpp`, `test_sliding_session.cpp`,
`[window][carry]`; contract, `tests/cli`):
- The relaxed switch on the deep cell board and on a board where one end
  makes several levels before the other makes its first: the old search
  is there after the switch, after the first end's first level, and gone
  after the second's, with its offload folder (a test with the offload
  folder set); the bytes told are its bytes.
- Ends that meet before both have made a first level (C5, or a meeting at
  the first level): deleted at the meeting's save.
- The guard refused (the thin-wall control): the old search kept, the
  carried-on folder gone.
- A stop, a pause and an Abort at: during the rewrite; after the switch,
  before any level; between the two ends' first levels; after the save
  and before the deletion (a test hook); after the deletion. Each: what
  is on the disk, and Continue and Abort do as the plan says (Abort keeps
  the old search exactly while it is there).
- A simulated crash after the save that frees it: the next take-up
  deletes it.
- The old folder replaced by another search's, damaged, or with a window:
  not deleted, the log's reason.
- The ranked and linked carry-ons: deleted the same way; the linked
  window still reads every level after the old names are gone.
- `--slide-keep-saved`: kept, the run otherwise identical.
- With `windowFromSaved` off: nothing deleted, every name, state and text
  as before (`just regress --tier sliding`, `just regress-text --tier
  sliding`).
- ASan on the new cases.

**Done when.** The old search is deleted at exactly the point item 13
names on every board tried and at no other; every stop, Abort and crash
point leaves either the old search as it was or a carried-on search that
needs nothing of it; the report says how it made sure nothing else is
ever deleted (the code paths that call `removeSearchFolder`, each).

**Commit message.** `Engine: a carried-on search deletes the search it was made from once it no longer needs it (slideFreed, --slide-keep-saved)`

Done (2026-12-03): as planned, with what the plan left open said below. A
search with a window of levels made from a saved search that keeps every
level (Efficiency mode's Continue: the relaxed, the ranked and the linked
switch) deletes that saved search by itself, with its folders in offload
folders, at the first save after which each of its ends has made a level
since the switch, once that save is whole on the disk, or, where its ends
meet before that, once the path through their meeting is joined (as built
here: at the meeting's save; changed by the audit's fixes, last below);
`--slide-keep-saved` keeps it.
- Written down before the code, each point from the switch on (K the saved
  search, W the search made from it; the tests cover each row):

  | Point | On the disk | Pause | Abort | A failing disk | Killed there, then Continue |
  |---|---|---|---|---|---|
  | 1. The switch writes K's levels again | K as it was, `W.making` | `.making` removed; Continue makes the switch again | the same; the session stays paused with K (stage 6) | refused, `.making` removed | `.making` left, removed by the next switch |
  | 2. W made, no level yet | K as it was; W's state: both ends at their cuts with their walls, K named as still to delete | W saved as it is | W deleted, K kept, the session paused | (nothing written) | W taken up |
  | 3. One end's first level made, not the other's | K as it was; W's state: that end past its cut, its wall gone, the other at its cut | W saved; the level under way is made again | as 2 | W as last saved | W taken up, the level made again |
  | 4. The second end's first level whole, its save not written | K as it was; W's state still 3's | as 3 | as 2 | the save fails: W left as last saved (3), K as it was | the level made again |
  | 5. The save that frees K written (W's state: both ends past, no wall, K still named), the deletion not begun | K as it was | the deletion is not begun once a stop is asked for; Continue deletes K as it takes W up, before anything else | the same: W deleted, K kept as it was, the session paused with K | (the save was whole) | K deleted as W is taken up; Abort of the merely paused solve throws both away, as ever |
  | 6. In the deletion: K's `state.bin` renamed (one stroke: K is no saved search for anyone from then on), then its folders in offload folders, its files, the renamed state last | W whole; of K what is left, no saved search | (the deletion is not cut short by a stop) | Abort is as ever from the rename on | files that cannot be deleted are told, and tried again at each save and take-up | what is left is deleted as W is taken up (found by the renamed state), or by Solve, Abort and the solve's end (`discardSaved`) |
  | 7. K gone, W's state still naming it (written again next) | W whole, K gone | | as ever: nothing left | the write fails: the next save says it | the take-up finds nothing there to delete and writes the state without it |
  | 8. After | W's state names none | W saved | as ever: nothing left | as any search | as any search |

  With the ends met before both made a first level, rows 5 to 8 are the
  meeting's save and state (since the audit's fixes: the path's end, with
  the meeting's state). K is never deleted while W's state on the disk
  still needs it: the deletion's one caller runs only right after a state
  that says otherwise is written or read.
- `slide_store.h`, `slide_saved.cpp`: `SavedSearch::source` (`SavedSource`:
  the saved search's name, each end's depth and the arrangements visited
  when the search was made from it, while it is still to delete), written
  by `convertToWindow` (`freeFull`) and kept by every save until it is
  done. **`BTSLSV08` and `BTSLSV09` extended in place** (no new signature;
  `tests/check-names.sh` unchanged): the record is the last thing in the
  state and is there only while there is one, so a state without it is
  byte for byte what stages 5 and 6 wrote, and those read as "nothing
  recorded". A window of the board's own keys (ranked, linked) is written
  as `BTSLSV08` (`09` once met) with no cut and no wall while it has a
  saved search to delete, and as `BTSLSV03`, `07`, `06` again after (and
  with `keepSaved`, as before this stage: the released signatures are
  untouched). `freeSavedSource`: the folder's `state.bin` read and held to
  the same problem, the recorded name, no window, no meeting, and, added to
  the plan's checks, the recorded depths and count (a search carried on
  since is not the one the search was made from); anything else is kept,
  every file, with why; then `removeSearchFolder`, its bytes counted first
  (the files with one name: a link the window holds frees nothing).
  `removeSearchFolder` (every caller's) now renames `state.bin` to
  `state.deleting` first and deletes that last: a deletion cut short leaves
  a folder that holds no saved search (as one whose search never saved),
  never a state that names files that are gone, and a deletion carried on
  finds the offload folders by the renamed state. `cutShortFolders`:
  `discardSaved` takes such leftovers of the problem too.
- `slide_level_search.h` (`LevelSearch`): `sourceDue` (the ends met, or
  each end deeper than the saved search was there and no wall left),
  `freeSource` (called right after `saveState` and `saveMeeting` wrote such
  a state, and by `takeUpSource` as a search whose state says so is taken
  up; the state is then written again without the record: `doneWith`),
  never begun once a stop was asked for, the search's disk budget chosen
  again after (the freed disk is its to use). `SlideSettings::keepSaved`
  (no part of a name): nothing recorded at the switch, and a search taken
  up with it forgets the record. `SlideSearch::freed` (`SlideFreed`: the
  folder, deleted or not, the bytes, why) and `onFreed`.
- The session: the run's note, however the run ended, "The search that
  kept every level (N in <folder>) is no longer needed and was deleted."
  (after the run's own note where there is one), or "The search that kept
  every level is no longer needed, but its folder <folder> was not deleted:
  <why>. It is kept as it is."; `SolveProgress::slideFreedFolder`,
  `slideFreedBytes` (kept while the solve is carried on, cleared by Solve
  and Abort). Abort needed no change: `abortKeepsFull` holds only while K
  reads as a saved search, which ends with the rename. Continue with the
  mode off, which stage 3 allowed after a run that made the switch, is
  refused once K is gone (`pendingSavedNamed`): it would begin at the
  first move beside W.
- API: `SolveProgress.slideFreed` (`folder`, `bytes`; null until done); the
  descriptions of `windowFromSaved`, `resumeAdvice`'s `carry` and
  `solve.status`'s `note`. CLI: `--slide-keep-saved` (with `--slide-window`
  or `--slide-efficiency`), the line `freed: N bytes: the saved search in
  ... is deleted` (or `freed: nothing: ... is kept as it is: why`), `--json`
  `"freed":[{"folder","deleted","bytes","why"}]`, the switch's line ("which
  is deleted once this search no longer needs it", or with the option
  "which is left as it is"), `-h sliding`.
- Decided here, the plan being silent:
  1. **The rule for every switch**: each end has made a level since the
     switch. For the relaxed switch that is the plan's "first level, the
     guard at 0, no wall"; an end carried on from its first arrangement
     (no cut) and the ends of a ranked or linked window have no wall and
     no guard, and are held to a level each as well.
  2. **A search asked for the meeting alone** saves nothing at its meeting,
     so ends that meet before both made a level leave K (the CLI's
     `--slide-meeting-only`); so does a board without a path whose search
     ends before its second end has made a level.
  3. **A stop asked for** (pause or abort) by the time the deletion would
     begin holds it off; that is what makes "Abort keeps the old search
     exactly while it is there" true of the moment between the save and
     the deletion.
  4. **A refusal is final**: the record goes, the folder is kept and told
     once, and it is not tried again. Files that could not be deleted are
     tried again (the record stays).
  5. **Levels of K in an offload folder that is not connected** as K is
     deleted stay there, and the line says so (the cache manager lists a
     search's folder there whose search is gone).
  6. Existing tests that look at K after a carried-on run keep it
     (`keepSaved` in `efficiencySearch` and the other helpers); the new
     cases run as the programs do.
- For stage 7: `noteIsTrouble` (`problem-note.ts`) takes any note it does
  not know for trouble, so "The search that kept every level (" needs its
  place there, and a note now comes with a paused run too (a save point's
  pause among them, in the run that deleted K); `cache-files.ts` does not
  know `BTSLSV08`, `09`, which the ranked and linked windows now write as
  well while K is still to delete; a folder whose deletion was cut short
  shows as a search that never saved; `slideFreed` is not kept across a
  restart of the app. For stage 9: decision 0049 and the guide still say
  the full search is left until the solve ends.
- Not settled here: K is deleted at the meeting's save, before the path's
  halves are joined. A carried-on meeting whose path breaks the bound of
  C4 is refused with the meeting kept (stage 6); from this stage on K is
  gone by then. The plan names the meeting as the moment, so it is built
  so; audit B may want the deletion held to the path's end in that one
  case. (It did: the audit's fixes, last below.)

Tests (`[window][carry]`, nine new cases in `test_sliding_saved.cpp`; the
state case, the guard case and two session cases changed; contract and
CLI checks). Every run of the new cases is watched line by line
(`FreeWatch`): at each line the search logs, K against what W's state on
the disk says at that moment (needed: K whole, every file; no longer
needed: whole or gone, never in part; none named: gone).
- "... deletes it once each end has made its first level": the deep cell
  board from 3 + 3 (the ends' first levels one after the other: deleted
  with 1 + 1 levels made), from 3 + 1 (one end makes three levels before
  the other's first: K there through all of them), with K's older levels
  in an offload folder (gone with it), the wide heart with copies (two
  empty cells); the bytes told are K's; each run level for level the
  search with K kept.
- "... whose ends meet deletes it at the meeting's save": the second level
  made meets, the first level made meets, one end makes every level (mini
  heart 20), met as carried on (C5, the heart fixture); the meeting alone
  and a board without a path leave K.
- "... is stopped before and after it deletes it": a pause and an abort at
  five points (the rewrite, taken up, between the first levels, the save
  written and the deletion not begun, after the deletion), then carried on
  or made again to the same meeting.
- "... and killed deletes it when it is taken up": the work folder copied
  at three lines of one run, and what `removeSearchFolder` leaves at each
  of its steps made by hand, each taken up.
- "... keeps what is no longer that search": another start's and another
  problem's state, a damaged one, a window's, the same search carried on
  since, no state; `keepSaved` on a state that names K; an offload folder
  not connected; `discardSaved` after a deletion cut short.
- "... on a failing disk deletes it only once its save is whole": the disk
  full as the freeing save is written, as the state is written again after,
  and failing after so many bytes from the switch on (twelve failing
  runs or more before one gets through to the meeting).
- "the windows of the board's own keys delete the saved search they were
  made from": the linked window (its files its own after, one name each;
  the bytes freed are those it held no link to) and the ranked one.
- "a saved search that cannot be deleted whole ...": a file that cannot be
  deleted, then can.
- Session, a problem without a uid: Abort with the save written and the
  deletion not begun (paused with K as it was, found again by the file
  saved and loaded), Abort after the deletion (nothing left), a pause there
  and Continue (deleted as W is taken up; the note, the progress, Continue
  with the mode off refused, on to the solution), a folder that is no
  longer K (the note says why).
- Shown to fail without the change each covers (nine changes undone one at
  a time): deleted once either end has made a level; deleted before the
  save is written; no look at the stop; the folder not checked; nothing
  deleted at take-up; `removeSearchFolder` as it was; Continue with the
  mode off not refused; nothing deleted at the meeting; `discardSaved`
  without the leftovers.

Runs (2026-12-03, MacBook Air M4, one at a time; each again after the
last change to what it covers, the times of the last run):
- the sliding unit filter of rule 4 in 8 shards, dev: 66 s (50 to 80
  expected), 260 cases, all passed; `[api]` and `[session]~[slow]`: 79
  cases, 22 s, passed;
- the `[slow]` cases of `[window]`, `[carry]`, `[offload]`, `[parts]`,
  `[relaxed]`, `[cells]`, one process: 297 s, 16 cases, all passed (before
  the record was moved to the end of the state); the `[slow][carry]` ones
  again after: 212 s, 6 cases, all passed;
- the nine new cases and eight of those around them (the state's, the
  guard's, the session's carry-on and abort cases) under the Address and UB
  sanitizers: 35 s, 17 cases, clean; all but the state's under
  ThreadSanitizer: 32 s, 16 cases, clean;
- `ctest --preset dev -R "^(contract|cli|api-docs)"`: 57 s (54 expected), 3
  of 3 passed;
- `just regress --tier sliding`: 54 s (54 expected; 106 s the first time,
  with the release build made again), 25 of 25 match; `just regress-text
  --tier sliding`: 264 s (255 expected), 170 of 170 match (run before the
  session's note took its locks in another order, which changes nothing it
  prints);
- `just check-names` and `just check` on `slide_saved.cpp`,
  `sliding_search.cpp`, `sliding_search_64.cpp`, `solve_session.cpp`,
  `solve_session_sliding.cpp`, `cli/main.cpp`, `cli/options.cpp`,
  `convert_solve.cpp`, `test_sliding_saved.cpp`, `test_slide_offload.cpp`:
  clean, 130 s;
- `just app-check`: 19 s (16 expected), clean; `just app-test`: 51 s (50
  expected), 1020 passed.
Not run: `just test-all`, the whole of `just test-asan` and `just
test-tsan`, the e2e specs (rule 4; no spec carries a search on in the mode
with the box ticked, and nothing of the app's screens changed), so
docs/TEST-SUITES.md's rows are not measured again: the nine new quick
cases take the shards' wall time from 62 to 66 s. The site's demo is stale
by this stage's change of `api/` (`just site-demo`), as after stage 6.

Audit fixes (2026-12-03): audit B's five findings on this stage, as the
coordinator decided them (a fresh agent, Fable 5.2, xhigh; ready as the
commit `Relaxed switch: fixes from audit B on stage 6b`).
1. **K is held at a meeting until its path is taken** (high: K was deleted
   at the meeting's save, so a path refused by stage 6's `refuseJoin` said
   "It is kept as it is" with K gone and nothing to go on from; the two
   refusal cases passed only because `efficiencySearch` set `keepSaved`,
   which the app never does). `saveMeeting` and the take-up of a meeting no
   longer delete: the meeting's state (`BTSLSV09`) keeps the record, and
   `joinHalves` deletes K (`freeSourceTold`, the same checks) once the path
   is whole and taken, right before the meeting's folder goes: K first, so
   that a run killed between the two finds the meeting, which still names
   K, makes its path again and deletes what is left. A stop does not hold
   that deletion off (nothing goes back to K once the path is taken). A
   half's search that stops for the disk while K is held asks first
   (`MoreDisk`, through `searchHalf` and `searchSplit`, so for the halves of
   a half too): K is deleted for it, the meeting's state written without
   it, and the same search carried on where it stopped, before a window of
   levels is tried. A path or a relaxed half that breaks the carried-on
   bound is refused only while the meeting's state names K and K is a saved
   search in its folder; the refusal then ends "It is kept as it is, and so
   is the saved search it was made from, in <folder>." With none there (K
   given up for a half's disk, deleted by hand, or kept apart by
   `keepSaved`, whose states name none) the path found is given, with a
   Warning ("... breaks the bound its moves are held to ...") and no bound:
   `relaxedMoves` 0, `addedMoves` the path's moves; the session's log line
   and note and the CLI's `relaxed:` line say that nothing is known of how
   near the fewest it is. `SolveSession::resumeRefusal`: Continue with
   Efficiency mode off is allowed after any run of the mode while K is
   saved (before, only after the run that made the switch): it is how a
   refusal is gone back from, and without it the app could only Abort,
   which throws K away. Decided here: a meeting that could not be saved
   (`lastSave`) leaves K, as stage 6b did; so does `--slide-meeting-only`;
   a half's disk stop gives K up whatever limit stopped the half (a budget
   asked for by number too, where the freed disk does not help).
2. **The stop is looked at again right before the deletion** (low-medium).
   `freeSavedSource` takes the stop: before the bytes are counted, between
   the files counted (a slow share does not hold a pause up), and last
   right before `removeSearchFolder` (`SourceEnd::Held`: K as it was).
3. **A state that cannot be read is no other search** (medium).
   `stateRead` tells a state.bin that cannot be looked at, opened or read
   to its end (`SourceEnd::Later`: nothing deleted, the record kept, told
   once a run, tried again at each save and take-up) from one read whole
   that is no state (damaged: `Kept`, for good, as before).
4. **What is told of a deletion carried on** (low). `SavedSource::bytes`:
   the bytes the deletion frees, counted as it begins and written in W's
   state before K's state is renamed (the record's first byte 2 with them,
   1 without: a state of bd28ef0 reads as before). A deletion carried on
   tells them, the whole of K, however much was left; one that had got to
   its end before the state said so is told once ("A run before this one
   deleted it ..."), with `slideFreed`; files that cannot be deleted are
   `SlideFreed::left` with the bytes so far, not `deleted` (the note "...
   is being deleted, but ...", `slideFreed` null until they are gone, the
   CLI's `freed: N bytes so far` and `"left":true`).
5. **The rename is checked and synced** (low). `removeSearchFolder(dir,
   onlyRenamed)`: for `freeSavedSource`, a state.bin that is there and
   cannot be renamed ends it before anything is deleted (`Later`: before,
   the folders in offload folders went and left a saved search whose state
   named them); what throws a search away for good (`discardSaved`, `wipe`,
   a search's own folder) deletes on as ever. The folder is synced after
   the rename (`io::syncFolder`, POSIX).

Tests (`test_sliding_saved.cpp`; five cases new, eight changed): the two
refusal cases run as the programs do (no `keepSaved`), each also with K
gone and the path given, the first also with K kept apart and with K
carried on to the board's fewest moves after the refusal; a third, a
relaxed half longer than its end is deep; "holds it through the halves of
its path" (a pause and an abort in the first half, a kill as the deletion
begins at the path's end and after it, `keepSaved` at the take-up, a half
that stops for the disk); "gave its saved search up for the disk gives a
path that breaks its bound"; "whose state cannot be read or renamed is left
for another time" (a state.bin that links to itself, one without read
permission, a folder without write permission with levels in an offload
folder; `discardSaved` there); the session case "whose ends meet keeps the
paused search until its path is joined" (one run; Abort in the halves; a
refusal, then Continue with the mode off; the same with K gone); the stops
case with a stop as the deletion is about to begin; the killed case with
the bytes told at each cut, and with a state without them; the left case
and the session's deletion case with a file that cannot be deleted.
`FreeWatch` holds a meeting's state that names K to K whole until the
deletion has begun. Shown to fail
without the change each covers (ten changes undone one at a time, each
failing its cases): the deletion at the meeting's save; no disk for a
half; a broken bound always refused; Continue with the mode off refused
after a run of the mode alone; no look at the stop before the deletion; an
unread state taken for another search; the bytes of what was left; a
deletion that had got to its end not told; files left told as deleted; a
state.bin that cannot be renamed deleted on. Not shown so: the stop looked
at between the files counted, and the folder's sync (nothing to observe).
The auditor's stuck folder (the heart fixture's meeting made to say 5
moves, K gone) now gives its path of 3 moves with the warning.

Runs (2026-12-03, MacBook Air M4, one at a time, after the last change):
- the sliding unit filter of rule 4 in 8 shards, dev: 69 s (66 expected),
  265 cases, all passed; `[api]` and `[session]~[slow]`: 80 cases, 22 s,
  passed;
- the `[slow]` cases of `[window]`, `[carry]`, `[offload]`, `[parts]`,
  `[relaxed]`, `[cells]`, one process: 298 s (297 expected), 16 cases, all
  passed;
- the 25 new and changed cases and those around them under the Address and
  UB sanitizers: 57 s, clean; under ThreadSanitizer: 49 s, clean;
- `ctest --preset dev -R "^(contract|cli|api-docs)"`: 57 s (57 expected), 3
  of 3 passed;
- `just regress --tier sliding`: 75 s (54 expected, and the release test
  binary linked again first), 25 of 25 match; `just regress-text --tier
  sliding`: 258 s (264 expected), 170 of 170 match;
- `just check-names` and `just check` on `gzip_file.cpp`,
  `slide_saved.cpp`, `sliding_search.cpp`, `sliding_search_64.cpp`,
  `solve_session_sliding.cpp`, `cli/main.cpp`, `cli/options.cpp`,
  `test_sliding_saved.cpp`: clean, 120 s (and 94 s for the test source
  again, after its one finding);
- `just app-check`: 18 s (19 expected), clean; `just app-test`: 50 s (51
  expected), 1020 passed (`api.generated.ts` made again: the descriptions
  of `windowFromSaved`, `resumeAdvice`'s `carry` and `solve.status`'s
  `note`).
Not run, as before: `just test-all`, the whole of `just test-asan` and
`just test-tsan`, the e2e specs; the site's demo is still stale. For stage
7: the note has a third form ("The search that kept every level is no
longer needed and is being deleted, but ..."), and a refusal's note now
ends with where the paused search is kept; the app could say there that
Continue with Efficiency mode off carries it on.

## Audit B: stages 5, 6 and 6b

**Who.** A fresh Opus 5.5 agent at high, with the audits' brief and
`/code-review high`.

**What it checks.**
1. The code review's findings on the three stages' diffs.
2. **Every claim about moves is true.** Each sentence stage 5 listed, and
   any it missed (grep the diff and the session for "fewest", "at most",
   "relaxed"), against C4, on the three kinds of board (H = DB; DR = H <
   DB; DR < H). Run each kind through the CLI and read what it prints.
3. **The halves are untouched.** The diff of `searchSplit`, `joinHalves`,
   `searchHalf`, `replayPath`: no change of logic; the `[window]` and
   `[relaxed]` cases of the halves pass unchanged.
4. **States.** The new meeting signature: read, written, carried on in
   each half; a `BTSLSV04` and a `BTSLSV06` meeting still read; the Cache
   Manager's listing code (`cache-files.ts`'s engine side) knows the new
   signatures.
5. **The check writes nothing**, read from the code and run on a scratch
   saved search with the folder made read-only (`chmod -R a-w`): it must
   answer the same.
6. **The API.** Schema, generated docs and contract agree; the room in
   `resumeAdvice` is the switch's own number (one function, called
   twice).
7. Audit A's fixes, if any, are in and their tests pass.
8. **The deletion (stage 6b), tried, not only read.** On scratch saved
   searches: kill the process (`kill -9`) at each point from the switch to
   the deletion and after, then Continue and Abort; the old search is
   there exactly until each end has made its first level (or the ends
   met) and the state saying so is on the disk, and gone after. Every
   call of `removeSearchFolder` and `remove_all` in the diff: what it can
   reach, and that the old search's folder is reached only through the
   checked path. Replace the old folder with another problem's search,
   and with a damaged one: neither is deleted.

**Verdict.** Go, go with fixes, or no-go.

## Stage 7: the app

**Work.** `just app-gen`. `run-questions.ts`: Continue with the box ticked
on a paused full search asks, from `resumeAdvice`: where `carryOn` is
`relaxed`, "Carry On in Efficiency Mode?" with what it does (the relaxed
puzzle from move N; the newest levels written again, the bytes read and
the room needed; the saved search kept until the new search has made its
first move at each end, then deleted by itself, freeing its size (Abort
goes back to it until then, not after); the solution may be a few moves
longer than the fewest, and the note will say how many at most), grayed
with the room it lacks when there is none; otherwise today's question.
`settings.ts` (`continueMode`): after the switch the search is an
Efficiency mode search (`savedAs` `efficiency`), and the flash says
"Carried on in Efficiency mode from move N". The status line while the
levels are written again ("Writing level 3 of 10 again ..."). The Details
line and the Performance Analysis: "carried on from move N" and the
visited count's two kinds. When the old search is deleted
(`slideFreed`): a flash and the solve's note, "The search that kept every
level is no longer needed: deleted, N GB freed"; no button, no question.
`cache-files.ts`: the carried-on search is listed as the problem's
Efficiency mode search; the full search beside it until it is deleted,
marked "deleted by itself once the new search has made its first moves".
`search-type.ts` (Choose Search Type): the words of Optimized
Paths and Efficiency Mode say how they fit together ("How the search
types fit together"): Efficiency mode is optimized paths stored in far
less disk, with the relaxed puzzle for a little more depth; a search
begun with optimized paths can be carried on in Efficiency mode later
from where it is, so Efficiency mode is the one to start in only for a
search expected to be very long; once in it a search cannot go back. The
tooltip of the Efficiency mode box the same, shorter. The fake engine's
sessions recorded again.

**Tests.** Unit: the question's text and choices by `resumeAdvice`'s
fields (relaxed, ranked, linked, no room), what each choice sends, the
flash, the status and Details words, the cache manager's rows, the Choose
Search Type words with and without nested slides, the deletion's flash
and note. The e2e specs the change touches (`sliding.e2e.ts`,
`cache.e2e.ts`): a small board's full search paused, carried on in the
mode, solved, its note read; the old search's row in the Cache Manager
gone once the first levels are made. `just app-check`, `just app-test`.

**Done when.** The spec runs the whole flow in the app on a fixture; the
screenshots that changed are reviewed and listed.

**Commit message.** `Relaxed switch 7: Continue carries a full search on in Efficiency mode as the relaxed puzzle`

Done (2026-12-03): as planned, with the coordinator's items, and what the
plan left open said below. Nothing of the engine changed.
- Continue's question (`run-questions.ts` `askEfficiency`, its words in the
  new DOM-free `carry-text.ts`): from `resumeAdvice`'s `carryOn` and `carry`
  of the advice with Efficiency mode off. Relaxed: the move N carried on
  from, the relaxed puzzle, the newest levels and their bytes written
  again, the disk it takes against the disk the search may use, hours on a
  big search, the saved search deleted by itself once the new search has
  made its first move at each end (or found its path), Abort going back to
  it until then and not after, the solution maybe a few moves longer (the
  note says how many). Ranked and linked: the same moves as the saved
  search would find; the deletion the same. `carryOn` none: the mode grayed,
  Abort then Solve to search in it. Without room the mode's button is grayed
  (`DialogButton.disabled`, new) with the room it needs, the text says the
  room needed, what may be used and the limit (the trailing words of
  `roomWhy`), and, where the cache disk has that much free
  (`slApp.cacheUse`), Use Free Space (the cache disk held by the free space
  left, as Settings ▸ Solver's choice does: `useCacheFreeSpace`; then the
  advice is asked again and the question shown again) or, with the disk held
  so already, Disk Settings… (`openSettings('perf')`); else free some disk
  or another cache folder. For the user's Board 1 (323 GB needed, 412 GB
  free) the automatic share (206 GB) refuses it and Use Free Space lets it
  through (412 less the 50 GB left free, and less the engine's reserve).
- `settings.ts` (`continueMode`) needed no change: after the switch the
  saved search is the mode's (`savedAs` efficiency) and Continue goes on in
  it. One addition in `askContinue`: a search of the mode whose path was
  refused at its meeting with the full search still beside it (stage 6b's
  audit fix 1; the note ends "... and so is the saved search it was made
  from, in ...") is carried on with the mode off when the box is off, as the
  engine allows; the note's message box says so (`noteWithAdvice`).
- The flashes (`workspace.ts` `followCarry`): "Carried on in Efficiency mode
  from move N" when the run Continue launched with windowFromSaved tells
  `slideCarriedFrom`; "The search that kept every level is no longer needed:
  deleted, N GB freed" when `slideFreed` is told (each once; a deletion the
  run before told is not flashed again). The solve's note is the engine's
  (its words, not the plan's), shown at the run's end as ever.
- The status words: while the levels are written again (`slideRewrite`) the
  Details line, the empty scene and the Performance Analysis's row say
  "Writing level 3 of 10 again (level 102 of the saved search's goal end)…"
  with the time so far; a search carried on as the relaxed puzzle's says
  "carried on in Efficiency mode from move N" in the Details line (with the
  count's two kinds: "the board's to move N, the relaxed puzzle's after it")
  and the Performance Analysis, while the run's progress tells the cuts
  (kept while paused; not after a restart of the app, as the API has it).
- Abort: the question says that only the search carried on is thrown away
  and the paused search kept, while a run under way carries on in the mode a
  full search not yet deleted (launched with windowFromSaved, or its
  progress tells the cuts, and no `slideFreed`); otherwise today's words.
  After an Abort that left the solve paused the flash says the paused search
  is kept.
- `noteIsTrouble` (`problem-note.ts`): information, not trouble: "The search
  that kept every level (" and its "is being deleted, but" form, "The search
  carried on in Efficiency mode was aborted", and a refusal of the switch
  for room or by its guard (both say how to carry the paused search on with
  the mode off); a refusal for want of a search it can take up, a folder not
  deleted, and a run's trouble followed by the deletion stay trouble.
- `cache-files.ts`: `BTSLSV08` a window state and `BTSLSV09` a meeting, so a
  carried-on search is the problem's Efficiency mode item; the full search
  beside it, while the mode's state names it as still to delete
  (`sourceNamed`: the record at the state's end, taken for one only when its
  key is a folder beside it), is "kept with Efficiency mode off, deleted by
  itself once the new search has made its first moves"; one the state no
  longer names (a deletion refused) keeps today's words; a folder whose
  deletion was cut short (`state.deleting`) is "being deleted".
- Choose Search Type and the Efficiency mode box's tooltip: Efficiency mode
  is optimized paths stored in far less disk with the relaxed puzzle for a
  little more depth; a search begun with optimized paths can be carried on
  in it later from where it is, so it is the one to start in only for a
  search expected to be very long; once in it a search cannot go back.
- `styles.css`: a dialog's paragraph wraps a long path (`overflow-wrap:
  break-word`; the deletion's note names the folder). The fake engine's
  sessions recorded again (the three new progress fields).
- Decided here, the plan being silent: no time estimate for the rewrite
  (stage 8 measures its rate: "hours on a big search" until then); the
  question's text kept short (the first draft did not fit the window).
- Not done: the site's demo (`site/public/demo`) is stale since stage 6's
  change of `api/` (needs Emscripten: `just site-demo`, stage 9 or the
  release); the guide (`site/src/content/docs/docs/solver-tab.md`) still
  says the saved search is kept until deleted by hand (stage 9).

Tests: unit, `carry-text.test.ts` (new: the question's words and buttons for
relaxed, ranked, linked and none, with room, without room and each remedy;
the flashes; Abort's words; a refusal's advice), `problem-note.test.ts` (the
new notes, trouble or not), `performance.test.ts` (the rewrite's row, the
move carried on from), `run-text.test.ts` (the Details line carried on and
paused, the rewrite in the Details line and the empty scene, a progress
recorded before the fields), `cache-files.test.ts` (`BTSLSV08` and `09` with
the record, begun or not, without it, the full search gone; `sourceNamed`;
a deletion cut short), `search-type.test.ts` (the new words). E2e,
`sliding.e2e.ts` (new): the heart fixture's full search paused out of disk
with both ends a move deep, the Cache Manager's row of it, Continue with the
box ticked: the question grayed without room, Use Free Space, the question
again with room, Efficiency Mode, finished in 3 moves, the deletion's flash,
the note's box (not trouble) naming the folder, `slideCarriedFrom` the cuts
and `slideFreed` the folder, nothing left in the cache folder or its list.

Runs (2026-12-03, MacBook Air M4, one at a time):
- `just app-check`: 18 s (16 expected), clean;
- `just app-test`: 49 s (50 expected), 1031 passed;
- `npx playwright test tests/e2e/sliding.e2e.ts`: 22 s, 22 passed (the new
  test 5 times more, passed); `tests/e2e/cache.e2e.ts`: 5 s, 6 passed;
  `tests/e2e/dialogs.e2e.ts` (the dialog sheet's rule): 2 s, 3 passed, its
  reference screenshots unchanged; no reference screenshot changed.
Not run: `just app-e2e` (the other specs), the C++ suites (no engine change).

Audit fixes (2026-12-04, audit D): Abort's question no longer trusts what
the app saw: after a restart the progress tells the cuts again but not the
deletion, so a deleted paused search was promised kept. `abort()` asks
`solve.status` for a sliding run under way and words the question by its
`abortKeepsPaused` (`carry-text.ts` `abortKeeps`: kept, thrown, or, when
the engine cannot be read and the app took the run for one that may keep,
words that promise nothing: "kept only if it has not been deleted yet").
Continue goes back to the search kept beside a refused one only while
`resumeAdvice`'s `fullSaved` says it is saved, not on the note's words
alone (`backToKept`). Unit tests in `carry-text.test.ts`; the runs are in
stage 11's audit line.

## Stage 8: rehearsal at scale; the forecast

The real search cannot be copied (851 GB against 412 GB free), so the
switch is rehearsed on Board 1 at a depth that fits, and on 6 Heart to
its end.

**Work** (release build, one run at a time, nothing beside them; each
run's expected time told first; logs in `tmp/slide-relaxed-switch/`).
1. **6 Heart, all three problems, through the CLI**: a full search
   stopped with `--slide-max-depth` at 30%, 50%, 70% and 90% of its moves
   (and one uneven pair by stopping each end's turn apart, where the CLI
   allows), carried on with `--slide-efficiency
   --slide-window-from-saved`, to its solution. Expected: 50, 56 and 47
   moves or a note of at most one more; the wall's counts by level; the
   guard 0. Minutes in all.
2. **Board 1, the full search to 140 moves** (decision 0049: 1,144 s,
   16.4 GB), kept.
3. **`--slide-carry-check` on it**, then **the switch**: its time, the
   arrangements a second it wrote again, the bytes before and after for
   each level, the disk at its peak.
4. **Carried on to 160 moves** (Efficiency mode from the start took 3,441
   s to 160, so about 45 minutes from 140): each level's time,
   arrangements and bytes; the wall's counts by level at each end's first
   level; the guard; the disk; when the full search was deleted by itself
   (stage 6b) and the disk before and after.
5. **Efficiency mode from the start to 160** (about 57 minutes), for the
   same build's numbers: level sizes at each depth beside the carried-on
   search's, time and disk.
6. **A stop and Continue** inside the first level after the switch, on
   the 140 search (a copy of its folder made before 3's switch: 16 GB;
   the original is deleted by itself in 4).
7. **The forecast for the user's search**, from 3's rate and the level
   sizes read in this plan's Context: the time and the disk of the
   switch (5 levels an end, 259 GB read), the size and time of levels 105
   and 106 at each end, the disk with the full search kept and after it
   is deleted, and the depth the disk then allows (decision 0049's model,
   `tmp/slide-efficiency/model4.py`). Each number with how it was got and
   how far off it may be.
8. **For the work after this plan** ("The direction after this plan",
   answer 4): the window of 4 on two or three boards searched in full
   (no `--optimized-paths`), with nested slides, from both ends: the
   sliding fixtures with a single goal, and 6 Heart's problems where a
   full search fits under about 20 minutes. Each from the start with
   `--slide-window 4` to its meeting or a depth limit, the window's edge
   count (`windowEdgeRepeats`) at every level; and one of them as a full
   search stopped partway and switched with `--slide-window 4
   --slide-window-from-saved` (links), carried on to the same meeting.
   About half an hour in all.
9. **Clean up.** Once the table and the forecast are written, delete
   every search folder the stage made: each run's `SHAPELOGIC_SLIDE_DIR`
   and the copy of 6 (about 45 to 50 GB). The logs in
   `tmp/slide-relaxed-switch/` stay; nothing else of the stage does.

**Done when.** The plan's Done paragraph holds a table of 1 to 6 and 8,
and the forecast; every run's guard count was 0, or the stage stopped and
said so; no search folder of the stage is left (the report gives what was
deleted and how much), the logs kept; the first level's repeats in levels older than d - 2 are given
for each run of 1 and 4 (answer 2 of "The direction after this plan"
waits on them); the carried-on search's levels from 141 on are within a
few percent of Efficiency mode's own at the same depth (or the report
says what they were and why that is right).

**Commit message.** `Relaxed switch 8: rehearsed on Board 1 and 6 Heart, the forecast for a search 208 moves deep`

Done (2026-12-04): every item run, the guard 0 on every run, no repeat in
a level older than d - 2 in any run. Release CLI of HEAD 847b611 (`just
build release`: no work to do), MacBook Air M4, ten threads, the default 2
GB of memory for the sets and the default disk budget (200 GB); `-d -q
--solver sliding -o N --nested-slides --optimized-paths --slide-trace`,
`--slide-max-depth` to stop, each run its own `SHAPELOGIC_SLIDE_DIR` under
`tmp/slide-relaxed-switch/dirs/`, one run at a time with nothing heavy
beside it (checked with `ps` before each timed run; the user's idle VM at
5 to 15% of one core throughout; the App Store agent took one core twice,
once before item 1, waited out, and once during item 6's first run, which
is not a timing). Logs, the folder's `du` and the free disk every 5 s, and
the scripts (`run.sh`, `item1.sh`, `sum1.py`, `levels.py`, `item8.sh`,
`item8b.sh`, `sum8.py`, `forecast.py`) in `tmp/slide-relaxed-switch/`. The
folder sizes are `du -sk` divided by 10^6 (a "GB" of 1.024 x 10^9 bytes),
the level files' sizes the trace's.
Board 1's search at 140 is named `slide-a331fd2424d070ab`, the name of the
user's search (the same problem), and its switch makes
`slide-41a0908a6b7b1e3d`.

| Item | Run | Result |
|---|---|---|
| 1 | 6 Heart problem 1 (50), cuts 14, 24, 34, 44 and 25 (start:goal 7:7, 12:12, 17:17, 22:22, 13:12) | H 50 (25 + 25) and a 50-move path proven fewest at every cut; full search 0.03 to 3.8 s, carried on to the path 3.2 to 5.2 s |
| 1 | problem 2 (56), cuts 16, 28, 38, 50, 29 (8:8, 14:14, 19:19, 24:26, 14:15) | at 8:8 H 55, path 56 ("at most 1 more"); at every other cut H 56, path 56 proven fewest; carried on 6.1 to 9.9 s |
| 1 | problem 3 (47), cuts 14, 24, 32, 42, 23 (7:7, 12:12, 16:16, 21:21, 12:11) | H 47, path 47 proven fewest at every cut; carried on 2.2 to 4.0 s |
| 1 | the wall (all 15 runs, both ends; e = 2: d - 2 to d - 5, the guard) | found only at d - 2 (problem 1 at 22:22: start 40,314 two-way + 7,371 one-way, goal 40,316 + 0); d - 3, d - 4 and the guard 0 + 0 every time; the 15 runs 135 s in all |
| 2 | Board 1, the full search to 140 | 1,099 s (decision 0049: 1,144), 1.63 x 10^9 visited, the folder at its most 14.6 GB (16.4), 12.8 GB at the end, RSS 5.2 GB |
| 3 | `--slide-carry-check` on it | 10 levels (66 to 70 an end, 66 and 67 the wall), 4.50 GB, room needed 5.64 GB; the folder's listing (names, sizes, times) identical after |
| 3 | the switch | 57.9 s: 948,469,339 arrangements (4.50 GB) written again as 676,742,064 (2.16 GB), 16.4 million arrangements and 77.7 MB read a second; each level 0.71 (start) or 0.72 (goal) of its arrangements and 0.46 to 0.49 of its bytes (level 70 start: 121,641,768, 567.1 MB to 85,806,673, 271.4 MB); the disk at its most during it the saved search + 2.2 GB |
| 4 | carried on to 160 | 2,179 s with the switch (levels 2,120 s); levels in the table below; the wall at each end's first level: level 68 (d - 2) start 9,418,147 two-way + 2,071,593 one-way, goal 9,418,147 + 0; level 67 (d - 3) 0 + 0 and the guard (66) 0 + 0 at both ends; the full search deleted by itself at 226 s, after the goal end's first level (13.10 GB freed: the run's folder from 14.8 to 1.7 GB); the folder at its most 15.2 GB with the full search, 6.1 GB after it; RSS 6.3 GB. From the first move to 160: 3,278 s |
| 5 | Efficiency mode from the start to 160 | 3,336 s (decision 0049: 3,441), the folder at its most 7.5 GB (7.7), RSS 6.6 GB; its levels 141 to 160 2,536 s against the carried-on search's 2,120 s |
| 6 | a stop and Continue on an APFS clone of the 140 search (`cp -c`) | first run: Ctrl-C does not stop a `-d` sliding run (no handler there; and a background job ignores SIGINT), so it ran to its limit of 142: the switch, the start end's first level (the same counts as 4), stopped between levels with the goal end's first level not made, wall kept, the clone kept. Second run: SIGTERM 30 s into the goal end's first level (the level lost, a stale lock file left). Continue (60 s): the lock taken over, the goal level 71 made again, 87,406,015 arrangements and 1,890,240,492 visited, as in 4; the wall's counts as in 4, the guard 0; the clone deleted by itself (13.10 GB) |
| 8 | window 4, full search (no `--optimized-paths`), nested slides, both ends: fixtures `layers_blocks` (104 moves, met 72 + 32), `test_sliding_nested` (47), `carried_cells` (10), `relaxed_heart` (3), `shorter_path`, `caterpillar` (2); `swapped_eight` (no solution: the window search ended at 31 an end, as the full one says); `swapped_fifteen` to 60 (30 + 30, 305 s); 6 Heart problems 1, 2, 3 to 34 (17 + 17, 241, 227, 249 s; their full search would meet near 25 an end at about 1.65 a level, beyond any time limit) | the edge count (the trace's `oldest`) 0 at every level of every run; the moves the full search's on every fixture that has a path; switched by links from a full search stopped at 60 (`layers_blocks`, 50:10) and 24 (`test_sliding_nested`, 12:12) with `--slide-window 4 --slide-window-from-saved`: the same meeting (72 + 32, 24 + 23), 104 and 47 moves, the edge 0 |

The carried-on levels from 141 on against Efficiency mode's own at the same
depth (arrangements; each level's time):

| Level | start: carried / own | goal: carried / own |
|---|---|---|
| 71 | 87,542,637 / 100,955,001 = 0.867 (53 / 62 s) | 87,406,015 / 101,644,043 = 0.860 |
| 72 | 99,959,664 / 115,605,268 = 0.865 | 99,740,787 / 116,518,939 = 0.856 |
| 74 | 129,811,348 / 151,866,713 = 0.855 | 129,883,073 / 152,890,994 = 0.850 |
| 76 | 169,625,572 / 199,333,830 = 0.851 | 170,443,740 / 200,553,456 = 0.850 |
| 78 | 221,470,345 / 261,266,149 = 0.848 | 222,709,523 / 262,801,827 = 0.847 |
| 80 | 288,980,196 / 342,115,765 = 0.845 (181 / 214 s) | 290,514,625 / 344,164,123 = 0.844 (188 / 222 s) |

Not within a few percent: the carried-on levels are 13 to 16% smaller, a
little more so with depth, about one level behind the mode's own (a level
grows 1.14). The edge itself matches: level 70 told relaxed is 0.974
(start) and 0.992 (goal) of the mode's own level 70 (66 to 69: 0.978 to
1.008); the first level after it is only 1.02 and 0.99 of the edge, where
the mode's own grows 1.15. Why that is right: K holds the board's levels
told relaxed, every arrangement within d moves on the board; the mode's own
search has every arrangement within d relaxed moves, more of them (relaxed
moves are shortcuts), so its frontier is further out, and the
carried-on level n holds arrangements of relaxed distance n or less that
the mode found earlier, and misses some of relaxed distance n that it finds
later. That is C4 (DR <= H <= DB) level by level: the carried-on search
lies between the relaxed puzzle's and the board's, and what it costs a
level is less than the mode's (2,120 against 2,536 s for 141 to 160), with
a meeting that may come a move or two later than the mode's own would. A
filter dropping too much cannot be the cause: it drops only what the wall's
levels (inside K) hold, the guard was 0, and 6 Heart's paths and H were
right at every cut. The plan's measurement at 38 (E 1.06 of the mode's
level, N1 1.15 of E) was at a depth where the two regions differ less.

The first level's repeats in levels older than d - 2: 0 in every run of 1
(15 runs, both ends: d - 3, d - 4 and the guard d - 5 all 0 + 0) and of 4
(d - 3 and the guard d - 4 0 + 0 at both ends), and again in 6. All of
them at d - 2, which a window of 3 (d, d - 1, d - 2) holds: the data
answer 2 of "The direction after this plan" waits on is in, and allows the
later switch with the window's 3 levels as its wall on these boards.

**The forecast for the user's search** (`tmp/slide-relaxed-switch/forecast.py`,
each factor with a low and a high value; mid, then the range):
- *Arrangements*: the user's levels 100 to 104 are 259.3 GB; at decision
  0049's 3.87 bytes an arrangement (Board 1 at 70 here: 4.66, falling with
  depth; taken 3.6 to 4.0) that is 67 x 10^9 (65 to 72), level 104 about
  8.3 x 10^9 an end. Checked against the user's count: 1.41 x 10^11 visited
  at growth 1.13 gives 8.1 x 10^9 at level 104.
- *The switch*: written again about 141 GB (129 to 163): 0.715 of the
  arrangements stay (stage 8: 0.705 and 0.721, flat from 66 to 70; taken
  0.70 to 0.73) at about 2.95 bytes (3.16 at 70 here, 2.98 at 90 in 0049).
  Time 1.1 h at the rate measured here (16.4 million arrangements a
  second); the levels measured sorted in memory, the user's (20 to 32 GB)
  sort in runs on the disk, so 1.7 h if that costs half again and 3.7 h if
  it costs three times: 1 to 4 hours, not measured at that size. The room
  the switch asks: 259 + 2 x 32.1 = 323 GB (`carryRoomFor`).
- *Levels 105 and 106*: level 105 about 6.0 x 10^9 an end (5.5 to 6.7):
  the edge 0.715 of level 104, the first level 1.01 of the edge (0.99 to
  1.03, measured 1.02 and 0.99), 17.7 GB (15.8 to 20.8), 1.1 h an end (0.95
  to 1.4) at 0.65 microseconds an arrangement (0.61 to 0.625 measured here
  at 71 to 80, 0.65 at 90 in 0049; up to 0.75 taken); level 106 about 6.8 x
  10^9 an end (growth 1.133, 1.125 to 1.14; measured 1.139 to 1.142 at 72
  to 80), 1.2 h an end (1.1 to 1.6). So the switch and the two first levels
  of each end take about 6 hours (4 to 10).
- *The disk*: with the full search kept, the two searches hold about 1,047
  GB (1,029 to 1,078: 851 + the levels written again + making level 105
  at 3.1 times its bytes), so the free disk falls from 412 GB to about 216
  GB (185 to 234) at its lowest, plus the sort's scratch while the switch
  writes its largest level (under the room check's 64 GB). After both first
  levels the full search is deleted by itself (851 GB freed) and the folder
  is about 100 GB (92 to 117: levels 105, 104, 103 of each end).
- *Depth the disk then allows* (the disk the search may take 412 + 851 -
  50 GB kept free = about 1,210 GB; the window 5.26 times its newest level
  and making a level 3.1 times its bytes, or 1 + 2.1/k in k parts, as
  0049's model): about 242 moves with levels made at once (238 to 246),
  about 5 days of levels past 208; about 246 with up to 8 parts (242 to
  250), about 9 days. Two moves an end of uncertainty from the growth alone
  (0.005 a level moves it 2 to 4 moves, as 0049 says). Decision 0049's
  model from the first move gave about 234 at 1 TB and 246 at 2 TB; this is
  deeper for the disk because it starts from the user's real level sizes
  (below 0049's trend: its "growth 0.005 lower") and the carried-on levels
  are about 15% under the mode's own. Whether the ends meet before then is
  not known: H is at most the board's fewest, more than 208.

Item 9: every search folder of the stage deleted (`tmp/slide-relaxed-switch/dirs/`,
45 folders), each as soon as its numbers were taken: the carried-on search
of 4 (4.9 GB; its full search, 13.1 GB, deleted by itself), Efficiency
mode's of 5 (5.6 GB), the clone of 6 with its carried-on search (the clone's
13.1 GB deleted by itself; the clone shared its blocks with item 2's
search, so it never took the disk a copy would), the window-4 folders of 8
(none bigger than a few GB, each deleted after its run), 6 Heart's and the
fixtures' (deleted by the searches themselves once solved). Free disk (`df`)
402 GiB at the start, 404 GiB at the end, never below 384 GiB (60 GB was
the floor kept). The logs and
scripts in `tmp/slide-relaxed-switch/` stay.

Found on the way, for audit C:
- The two ends' wall counts on Board 1 are equal: 9,418,147 two-way at
  level 68 at both ends, and 135,790 found in level 67 at both, though the
  levels themselves differ (level 71: 87,542,637 and 87,406,015). The
  counts are made afresh for each end (`SlideWallRepeats`, filled in
  `step`), and 6 Heart's ends differ (1,229 and 1,232 at 12:12), so
  probably a symmetry of Board 1's start and goal in the two-way moves;
  not proven here.
- `shapelogic_cli -d` has no Ctrl-C pause for a sliding search (only the
  Panex and `--save` paths install the handler): Ctrl-C kills it, the level
  under way is lost and a lock file is left (taken over by the next run).
  The app's Pause is unaffected.
- The free disk did not rise when item 4 deleted the full search, because
  item 6's clone shared its blocks; the folder's own `du` shows the 13.1 GB.

## Audit C: stages 7 and 8; go or no-go

**Who.** A fresh Fable 5.2 agent at high, with the audits' brief and the
leave to read the user's cache folder.

**What it checks.**
1. **The measurements.** Stage 8's logs read again, not its table: each
   number of the table found in a log; the guard counts; the level sizes
   compared; anything odd in the logs the table leaves out.
2. **The forecast.** Derived again from the logs and the real level
   sizes, independently; where it differs from stage 8's by more than a
   fifth, why.
3. **The app's flow** (stage 7): the question's numbers are the engine's;
   the e2e spec really carries on a full search (not one already in the
   mode); what the user sees if the switch is refused or stopped.
4. **The real folder, read only.** With `--slide-carry-check` and
   `SHAPELOGIC_SLIDE_DIR` set to the user's cache folder (after reading
   the code path it takes and saying why it cannot write): the search is
   found under the name `slide-a331fd2424d070ab`; both ends 104 deep;
   levels 100 to 104 of each end named by the state and on the disk with
   the sizes this plan's Context gives; the room needed against the room
   free today. The folder's listing and modification times before and
   after are identical.
5. **The path the user's run takes**, read once more end to end from
   Continue in the app to the first saved level: every file opened in the
   full search's folder, and how.
6. **What can still go wrong on the real run that no test could show**:
   depth (a first level of 7 billion arrangements with a wall of 4 files
   in the filter: memory, open files, time), the disk as it fills, the
   offload folder if the user has one set. For each: what would happen
   and what the user would see.
7. Audits A's and B's fixes are in.

**Verdict.** Go, go with fixes, or no-go, with the checklist of stage 10
corrected to what it found (the room, the times, what to watch).

Audit C (2026-12-04): GO. The carried-on search equals the oracle on Board 1
(six levels past a 42:42 cut, wall counts included); the equal wall counts at
both ends and the 13 to 16% gap to Efficiency mode's own levels are properties
of the board and of C4, not missing arrangements. The real folder was read
only (carry-check, listing identical before and after). Stage 10 is
corrected above. Notes for the later stages: sizes in this plan's Context
are GiB where it says GB (the saved search is 913 GB / 851 GiB; 412 GB
free was GiB; level 104 is start 31.91 / goal 32.06 GB); the stage 8
forecast is a little high (level 104 about 7.75 billion an end, 4.19 bytes
an arrangement; the switch writes about 124 GB; the disk allows about 250
moves). Low code finding, not fixed: the room advice
(`carryRoomFor`, `planCarry`) counts a leftover `<name>.making` folder that
the switch deletes first, so a leftover over about 60 GB grays the question
though the switch would go through; workaround: delete it in the Cache
Manager (listed there).

## Stage 9: decision record, docs, the other plan

**Work.**
- The decision record (the next free number): the argument in full, the
  measurements, the consequences (a full search is no longer a dead end
  for Efficiency mode; the wall and its guard; H's bracket; what stays
  measured and not proven: R3).
- Decision 0049: its "Saved searches" paragraph and the follow-up's
  "never the relaxed puzzle" lines point to the new record (amended in
  place, as the repo does).
- `docs/ARCHITECTURE.md`: the sliding section's rules ("a relaxed window
  search is never made from ...") rewritten; map lines.
- `docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md`: amended in place for what this plan
  changed, and rewritten around "The direction after this plan": its
  model (the search type apart from the storage) and its five answers
  become that plan's design, as that section's "The order to build" says;
  the data stage 8 and audit A gathered for answers 2 and 4 is written in,
  with what it decided (the later relaxed switch from a window search
  offered or not; the full search's switch with a window of 4 measured
  safe or not); its stages are reworked to match (levels in parts by
  themselves; Free Disk and Continue with the relaxed puzzle as its second
  button; the full search's offer; the later relaxed switch where the
  data allows), each with its model and reasoning; its Status says it
  follows this plan and stage 11. None of it is built by this plan.
- The guide gets a short "Which search to use" under the sliding puzzle
  type: the table and the four steps of "How the search types fit
  together", in the guide's words.
- `docs/PLAN_FINISHED/SLIDE-EFFICIENCY-PLAN.md`: one line under its stage 7 and stage
  10 records pointing here (history is not rewritten).
- The guide (`site/src/content/docs/docs/puzzle-types/sliding.md`,
  `solver-tab.md`, `command-line.md`): carrying a full search on in
  Efficiency mode, what it costs and gives, the new options. `just
  site-build`.
- `docs/TEST-SUITES.md` where times changed; `RELEASE_NOTES.md` when the
  user asks for a release.

**Done when.** `just site-build` passes; no doc still says the switch is
never relaxed (grep "tells every stop apart", "never made from", "not as
the relaxed puzzle").

**Commit message.** `Relaxed switch 9: the decision record, the guide, the switch plan amended`

Done (2026-12-04): as planned; nothing of the code changed.
- `docs/decisions/0053-full-search-carried-on-as-the-relaxed-puzzle.md`
  (0053 the next free number, on every branch): the decision as built
  (the switch, the levels taken, the room, C5, the wall and its guard, the
  meeting and H, the deletion by itself, Abort, Board 1 kept paused); R1 to
  R3 and C1 to C6 in full with what each rests on, R3's condition as the
  oracle and audit A found it (never broken on 1 or 2 empty cells, broken
  with 3 or more and a block of more than one cell); the measurements (the
  oracle's sweeps, audit A, 6 Heart's 15 runs, Board 1 at 140 to 160, the
  13 to 16% gap and why it is C4, audit C's check on Board 1, the user's
  forecast with audit C's corrections); the consequences (no dead end, the
  late switch's cost, H's bracket, R3 measured with a counterexample, the
  soft spots, the states).
- Decision 0049 amended in place: its Status, "Saved searches" (the relaxed
  switch and the deletion, the old sentences quoted as what they were), the
  follow-up's rule (H for D at a carried-on meeting), the soft spot (the
  counterexample). Its halves' "never the relaxed puzzle" stays: still true.
- `docs/ARCHITECTURE.md`: the slide rules cite 0053; the wall's rule says R3's
  condition; the map lines name decision 0053 in place of this plan (464
  lines besides the map, as before: one rule grew, no line added).
- `docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md` rewritten around "The direction after this
  plan": the model (Relaxed a third type and a box; the storage never a
  type; the Efficiency mode box read as Relaxed with newest moves only),
  the five answers with the data, the stages reworked (1 parts by
  themselves, 2 Free Disk and Continue with what it frees and one rule for
  the deletion, its review, 3 the disk stop's fields, 4 the full search's
  switch with a window of 4, 5 the later relaxed switch, 6 the app, 7
  measured and the record), its Status saying it follows this plan and
  stage 11. Answer 2: allowed with the window's 3 levels as the wall and no
  guard where the board has 1 or 2 empty cells (no repeat older than d - 2
  in any run of stage 8, the oracle's boards or audit A's on such boards);
  with 3 or more the data does not decide (audit A's 3 repeats at d - 3),
  so the safe default, not offered. Answer 4: measured safe on the fixtures
  and 6 Heart to 34 moves (the edge 0 at every level); not covered, a full
  search to its meeting on a large board, so the edge count is told at
  every level and in the note when above 0. "Start Over in Efficiency Mode"
  goes (Board 1 switched at 140 reached 160 in 3,278 s against 3,336 s in
  the mode from the first move). The first version's `replaceSaved` order is
  replaced (it deleted the levels the wall needs). Its record number is no
  longer 0053.
- The guide: `puzzle-types/sliding.md` "Which search to use" (the table and
  the steps of "How the search types fit together", in the guide's words);
  `solver-tab.md` (Carry On in Efficiency Mode as it is now: the relaxed
  puzzle from move N, the rewrite, the room and Use Free Space, the saved
  search deleted by itself, Abort's meaning, the Abort row and the Solver
  type's line); `command-line.md` (the rows of `--slide-carry-check`,
  `--slide-wall-extra`, `--slide-keep-saved`, `--slide-window-from-saved`
  and `--slide-efficiency`; "A full search carried on as the relaxed
  puzzle's" with the switch's, `wall:`, `freed:` and carry check's lines;
  the deletion in "A window of levels"; the JSON's `carriedFrom`, `wall`,
  `freed`).
- `docs/PLAN_FINISHED/SLIDE-EFFICIENCY-PLAN.md`: a "Later (2026-12-04)" line after its
  stage 7 and stage 10 records. `docs/TEST-SUITES.md`: the two sliding rows
  (‡: the quick shards 66 to 69 s, the slow cases 298 s) and why `test-all`
  grew. `RELEASE_NOTES.md` untouched (a release's).
- The grep of the Done-when: what is left is dated records (this plan's
  stages, decision 0049's amendment quoting the old sentence, the
  efficiency plan's stages 7 and 10, decision 0031's own term) and code
  comments where "tells every stop apart" names the full search, which is
  true.
Runs (2026-12-04, MacBook Air M4): `just check-names` 0.1 s, clean (after
the rewritten plan's two bare signature prefixes were written as "after
`BTSLSV09`"); `tests/docs/test_architecture_map.py` passed (622 paths in 406
map lines, 464 other lines); `npx vitest run tests/unit/spelling.test.ts
tests/unit/architecture-map.test.ts` in `web/` 1 s, 3 passed; `just
site-build` 7 s (8 expected): the site and guide built, "All internal links
are valid" (the new anchors among them), 16 of 18 site tests passed, 2
failed that this stage cannot touch: "the demo is the current app" (stale
since stage 6's change of `api/` and `web/src`; `just site-demo`, left to
the release as the brief says) and "the challenge page is the current one"
(its sources `web/src/challenge/index.html`, `challenge.css`, `page.ts`
changed in 749dcee, on main before this plan, without `just
challenge-build`). No C++ suite (no code changed).

## Stage 10: the user's run on the saved search

No agent runs this. It is done after the branch is merged, the app
rebuilt (`just build dev` and `release`), and audit C said go (it did, on
2026-12-04). Sizes here are GB of 10^9 bytes, as the app, the engine and
Finder count them; `du -h` and `df -h` count GiB (the saved search is
913 GB, 851 GiB).

**Before.**
1. Nothing else heavy running (the VM shut down: the first levels are
   expected to take 8 to 12 GB of memory); the laptop on power; sleep off
   for the run (`caffeinate -dims` in a terminal left open, or the system
   setting): the app does not hold the computer awake.
2. Free disk: at least 375 GB (323 GB for the switch and 50 GB left
   free). On 2026-12-04: 433 GB by `df`, 440 to 444 GB as the app counts
   it (it counts what macOS frees on demand, as Finder does).
3. In a terminal, read only, from the repo base:
   SHAPELOGIC_SLIDE_DIR="$HOME/Library/Application Support/ShapeLogic/sliding" \
     build/release/cli/shapelogic_cli -d -q --solver sliding -o 0 \
     --nested-slides --optimized-paths --slide-efficiency \
     --slide-disk-gb 1000000 --slide-min-free-gb 50 \
     --slide-carry-check "tmp/Abe.1 to 8 Heart.xmpuzzle"
   Expect: the saved search in `.../slide-a331fd2424d070ab` (the start end
   104 moves deep, the goal end 104) carried on from move 208 as the
   relaxed puzzle's search, in `.../slide-41a0908a6b7b1e3d`; ten levels,
   100 to 104 of each end (100 and 101 "for the wall"; 104: start 31.91
   GB, goal 32.06 GB); "10 levels, 259.16 GB as they are, written again:
   up to 323.28 GB on the disk, of the 390 GB the search may use" (the
   last number is the free disk less 50 GB); "nothing was searched or
   written"; no line "no room". Without the two disk options the CLI
   answers "no room" against its own 200 GB, which is not the app's
   limit. Audit C ran this line on a copy of the file; anything else from
   the user's own file: stop, and tell the plan's coordinator.
4. A copy of that folder's `state.bin` somewhere else (4,108 bytes, of
   2026-11-24 14:02). The switch never writes there; the copy is for
   peace of mind.
5. In the app: View > Manage Cache and Autosave Files lists the paused
   sliding solve of the puzzle (913 GB), and Problem 1 shows as paused,
   with Continue. If either is missing, stop: the app is looking at
   another cache folder, or the file no longer says Board 1 is paused (do
   not save the file).

**The run.** Open the puzzle in the app, Problem 1, tick Efficiency mode,
and press Continue (never Solve: Solve throws the saved search away).
The question "Carry On in Efficiency Mode?" says: from move 208 as the
relaxed puzzle, its 10 newest levels (259 GB) written again, up to 323 GB
of disk. If Efficiency Mode is grayed for room, press Use Free Space (the
sliding disk is then held by the free space left, 50 GB, and stays so in
Settings > Solver); the question comes again with "the search may use
390 GB". Answer Efficiency Mode. Then, in order:
- the ten levels written again: "Writing level k of 10 again ...", about
  1.5 hours (1 to 3). A Pause here throws all of it away: avoid it;
- about a minute looking for an arrangement both ends hold already;
- the start end's first level (209 moves): about 1.1 hours (1 to 1.5),
  about 5.5 billion arrangements, 15 to 16 GB;
- then the goal end's first level (about 1.1 hours), or first the start
  end's second (about 1.2 hours: the narrower end goes first, as in the
  rehearsal);
- right after the goal end's first level is saved, at 210 or 211 moves,
  3.5 to 5 hours after Continue (7 at the outside): the full search is
  deleted by itself;
- from then on an Efficiency mode search: each level about 1.12 times the
  one before in size and time (level 106 about 1.2 hours). The disk has
  room to about 250 moves with levels made at once, about a week of
  levels; whether the ends meet before that is not known.

**What to check** (View Logs for the lines).
- The switch's line: "... (the start end 104 moves deep, the goal end
  104), is carried on as the relaxed puzzle's search with a window of 3
  levels in .../slide-41a0908a6b7b1e3d, from move 208: ... (10 files, 4
  of them the wall ...), 259.16 GB and ... arrangements as they were,
  written again ... as ... arrangements, about 115 to 140 GB".
- Each end's first-level line: "... looked up, every arrangement of it,
  in 3 levels below its newest two. Found again ...: level 102: A + B
  (C); level 101: 0 + 0 (D); level 100, the guard: 0 + 0 (0)". A is
  several hundred million and has been the same number at both ends at
  every depth tried on this board (a symmetry of the board); B is 0 at
  the goal end; D may be any number. What matters: level 101 reads
  0 + 0, and the guard 0 + 0.
- The Details line: "N moves deep, carried on in Efficiency mode from
  move 208. Scanned ... arrangements: the board's to move 208, the
  relaxed puzzle's after it."
- Until the goal end's first level is saved, the full search's folder is
  as it was (913 GB, `state.bin` equal to the copy).
- The free disk before the deletion: about 265 GB while the last level is
  written again, about 310 GB after the rewrite, about 260 GB while a
  first level is made. Under about 150 GB, something is off: Pause.
- After it: the flash "The search that kept every level is no longer
  needed: deleted, 913 GB freed"; the note names the folder with 913.37
  GB; the Cache Manager no longer lists it; about 1,230 GB free, the new
  search's folder 90 to 115 GB. (With Time Machine's local snapshots the
  space may show as purgeable for a day; the app counts it as free.)

**If it goes wrong.** Before the deletion the full search is the search
it was, whatever happens below; delete nothing by hand while a solve
runs.

| What is seen | What it means | What to do |
|---|---|---|
| Efficiency Mode grayed, "no room" | the disk limit, or under 375 GB free | Use Free Space, or free disk; then Continue again |
| The note: "could not be carried on in Efficiency mode ... Nothing was searched" | the switch was refused (room, a file) | paused as before; fix what it names; Continue |
| A Pause during the rewrite | nothing of the rewrite is kept | Continue asks again and writes all ten again |
| The app killed, a crash or a power cut during the rewrite | `slide-41a0908a6b7b1e3d.making` is left (up to about 170 GB), and the question counts it against the room | delete it in the Cache Manager (a leftover; safe), then Continue |
| The same during a first level | the new search is as last saved, the level under way lost | Continue: it goes on in the mode by itself |
| The note: the guard, "found at least N arrangements in level 100 ... which should hold none" | the wall may be too thin (never seen on a board of 1 or 2 empty cells); the new search is deleted, the paused one kept | do not Abort; tell the plan's coordinator; with the app closed, the line of Before 3 with `--slide-window-from-saved --slide-trace --slide-wall-extra 2` in place of `--slide-carry-check` (levels 99 too: 36.5 GB more read, 360 GB of room, so 410 GB free or less left free; Ctrl-C there kills, it does not pause) |
| "not searched completely ... disk", paused | a disk stop; the search is saved | free disk or raise the limit; Continue |
| An error box ("The solver ran out of memory", or other) | the run ended badly | do not save the file, do not press Solve; quit, open the file again (Board 1 paused), Continue; tell the coordinator |
| The note: the full search "was not deleted: <why>. It is kept as it is" | the new search goes on beside it, to about 226 moves on today's disk | tell the coordinator; once the note has said so, the old folder may be deleted in the Cache Manager |

**Abort.** While the carried-on search is running and the full search is
still there, Abort throws away only the new search and leaves the solve
paused with the full search (the question says so). While the solve is
paused, or after the deletion, Abort throws everything away, as ever.
Solve instead of Continue, and a solve that finishes, also throw the full
search away.

**After.** Nothing to delete by hand. Board 1 has no uid: it shows as
paused or solving throughout; if it ever does not, do not save the file,
and tell the plan's coordinator.

Done (2026-12-04): run through the CLI, not the app. The saved Board 1
search (`slide-a331fd2424d070ab`, both ends 104 moves deep) was carried on
as the relaxed puzzle's from move 208 in `slide-41a0908a6b7b1e3d`; the
wall held (the goal end's first level, 105 deep: level 101 and the guard,
level 100, both 0 + 0). Once the ends met, the full search deleted itself
(913.37 GB freed), and the halves were joined: 212 moves from the start
to the goal, the board's fewest at least 211 (at most 1 more than the
fewest); 5,691 s for that run. The run was started without `--save`, so
the 212 moves were not written to a file and are lost. A fresh
Efficiency-mode run of Board 1 from the first move was then started with
`--save`. The logs are in `tmp/real-convert/` (git-ignored): `convert2.log`
for the run above, `start*.txt` for the start times.

## Stage 11: optimized paths in compact keys; the switch as one pass

Apart from the user's run and after it or beside it: for searches begun
from here on, so that the switch to the relaxed puzzle costs one read of
the levels it takes. It does nothing for a search saved in the old keys.

**Work.**
- `slide_cells.h`, `slide_cells.cpp`: `CellModel::relaxedOf(rank)` (the
  rank divided by `stopBase_` to the power of the empty cells), on the
  model that is not relaxed; a comment at `rank` saying the order of its
  digits is relied on (the empty cells' stops last).
- `sliding_search.cpp`, `slideSettingsFor`: a search with nested slides
  and a grid (where `efficiencyApplies` but for the box) asks for ranked
  keys, Efficiency mode or not; where the board has no cell model, or the
  search does not go from both ends, it goes on in the keys it has, as
  `eachKey` does today, and the log says why. `SlidingOptions::packedKeys`
  (CLI `--slide-packed-keys`) keeps the old keys, for comparisons and the
  tests that compare the two. The name of such a search is the ranked
  search's (the row is there already): no new row.
- Saved searches: a paused search in the old keys is found before
  anything new is begun and carried on in them (`savedOnly`'s pass over
  the forms, `slideAttempts`); a test holds a saved folder made with
  `packedKeys` and carries it on with the default. `pendingSavedAs`,
  `savedFolders` and the cache manager's listing tell both.
- `slide_level_search.h`: `windowFromRanked` beside `windowFromBoard`:
  for a saved full search in ranked keys each level is read once in
  order, each key through `relaxedOf`, equal neighbors dropped, and
  written; no runs folder; the room asked is the levels' bytes. The wall,
  the state and everything after are stages 3 and 4's, unchanged. The
  ranked window that is not relaxed is made from such a search by links,
  as `FromSaved::Full` does today.
- The speed and the bytes, measured: Board 1 from its start to 140 moves
  with optimized paths, in the old keys and the new (decision 0049's full
  search took 1,144 s and 16.4 GB): time, disk at its most, bytes an
  arrangement in the level files and the visited sets, memory at its
  most. Then that search switched: the time of the one-pass switch beside
  stage 8's.
- Docs: the decision record of stage 9 gets a follow-up section (as
  decision 0049 has) with the identity, the measurements and what changed
  by default; `docs/ARCHITECTURE.md`; the guide's command-line page;
  `docs/TEST-SUITES.md` where times changed; a line in `RELEASE_NOTES.md`
  when the user asks for a release ("optimized-paths searches take less
  disk; a search paused in an earlier version is carried on as it was").

**Tests** (`test_slide_cells.cpp`, `test_sliding_saved.cpp`,
`test_sliding.cpp`, `[carry]` beside the module's tags).
- The identity: on the generated cell boards (one and several empty
  cells, a wide block, copies of a small piece), for every arrangement
  the model tells, `relaxedOf(rank(a))` is the relaxed model's rank of a;
  and for sorted ranks the results are in order.
- A level of a ranked full search made relaxed in one pass is, byte for
  byte, the file stage 2's sorted rewrite makes of the same level saved in
  the old keys.
- The switch of a ranked full search gives the same levels, wall, meeting
  and path as the switch of the same search in the old keys (and both the
  oracle's).
- A full search in ranked keys against the same in the old keys, level for
  level (the arrangements told apart in each key), on the sliding
  fixtures and generated boards: the same levels, the same path.
- A search saved in the old keys before the change (a folder made with
  `packedKeys`, and the saved folders the tests of decisions 0040 and
  0041 keep) is carried on, not begun again.
- A board with no cell model, a search from the start alone, a search
  without nested slides or a grid: named, saved and searched as before,
  to the byte.
- `just regress --tier sliding` (the answers the same; a recorded name or
  size that changes on purpose is recorded with `--update` and listed in
  the report), `just regress-text --tier sliding`, the contract and CLI
  tests, `just check`.

**Done when.**
- The identity holds on every board tried, or the stage stopped there.
- New optimized-paths searches of the kind are no more than 3% slower to
  140 moves on Board 1 and take fewer bytes; or the default was left as
  it was and the report says so, with the one-pass switch still there for
  a search made with `--slide-ranked`.
- Every search saved before is carried on as it was.
- The report lists each name, file or text that differs by default.

**Commit message.** `Relaxed switch 11: optimized paths in ranked keys, and their switch to the relaxed puzzle in one pass`

Done (2026-12-04): as planned, the default on; what the plan left open is
said below. Decision 0053's follow-up has the identity, the table and what
changed by default.
- **The identity first, and it holds.** `CellModel::relaxedOf` (the rank
  divided by `relaxedDivisor`, `stopBase_` to the power of the empty cells)
  against the relaxed search's own rank of the same positions, the two
  models made over the two searches' own tables (`checkRelaxedOf`): over
  every rank of the model on 135 generated boards (quick) and 1,221 of
  1,228 (slow; the other 7 over what the moves reach), one empty cell and
  several, three or more on 26 and 197, a block of two cells, copies,
  blocks of any shape, 232,195 and 2,226,813 arrangements; sampled on 6
  Heart's three problems to 16 moves an end and on Board 1 to 36 (3,605,473
  arrangements as 2,305,305): 0 differ, 0 refused, 0 out of order, and the
  board's count is the relaxed count times the divisor on every board.
- **The default** (`SlideSettings::rankedDefault`, set by `slideSettingsFor`
  for nested slides on a grid without Efficiency mode; `SlidingOptions::
  packedKeys`, `--slide-packed-keys`, keeps the keys of before;
  `kSlideRankedByDefault`). Not `ranked` itself: `ranked` names a search of
  its own whether used or not, which would have renamed every search with
  nested slides on a grid, those from the start alone and on boards with no
  cell model too. Instead the ranked form is tried where it was not asked
  for by name (`triesRanked`), fits only a search from both ends
  (`nameSpace`), and the name follows the keys (`searchKeyOf`: in ranked
  keys the ranked search's name, in any other the name the search always
  had). So no name changed, and the savedOnly pass finds a start's search
  under the ranked name first, then under the one of before, and carries it
  on in its keys. Decided here, the plan being silent: the halves of a path
  searched with every level kept (`HalfMode::Full`) run without the
  default, as they did (Efficiency mode's searches are not changed); a
  window that is ranked by default links to a search saved in other keys in
  those keys and never writes it again (only `ranked` by name does); where
  a ranked and an unranked full search of a start are both saved the ranked
  one is taken; with `--slide-packed-keys` a search saved in ranked keys is
  not carried on (an A/B switch, as `--slide-ranked` never took up a search
  without it).
- **The switch in one pass** (`windowFromRanked`, `relaxedLevel`,
  `rankedFullSaved`; `windowWrittenAgain`'s `onePass`): each level read once
  in order, each rank divided, equal neighbors dropped, written; one
  thread, no runs folder, the room the levels' bytes (`carryDiskNeed`). The
  plan, wall, state, deletion of the saved search (stage 6b) and Abort are
  `convertToWindow`'s and the session's, unchanged. A window of ranked keys
  is linked to a ranked full search, also for Efficiency mode on a board
  with no relaxed puzzle (`rankedFullLinked`: the advice there is `linked`).
  A key that is no rank of the board's count is refused; two models whose
  counts are not in the divisor's ratio are refused.
- **Audit C's low finding fixed**: `leftoverMakingBytes` (`slide_saved.cpp`:
  the files with one name in `<into>.making`; a link under that name counts
  nothing) is credited as free by `planCarry` through `carryRoomFor`, in the
  budget and in the free space to leave; the switch itself asks after it
  has removed the folder.
- **Measured** (release build of this tree, MacBook Air M4, ten threads, one
  run at a time, `ps` looked at before each; the user's VM at 7 to 15% of a
  core, the App Store agent at one core for a few seconds between runs,
  waited out; each run its own folder under `tmp/slide-relaxed-switch/dirs/`,
  16.9 GB deleted once the numbers were taken, free disk never under 385
  GiB; logs `tmp/slide-relaxed-switch/s11-*`, the sums `s11.py`):

  | Board 1 to 140 moves | Keys of before (`--slide-packed-keys`) | Ranked (the default) |
  |---|---|---|
  | Time | 1,092 s (stage 8: 1,099) | 1,008 s: 7.7% faster |
  | Visited | 1,628,861,364 | the same, every level the same |
  | Folder at its most, at 140 | 14.76 GB, 13.10 GB | 7.07 GB, 7.08 GB |
  | Level files | 9.08 GB, 5.57 bytes an arrangement | 5.10 GB, 3.13 |
  | Visited sets | 4.03 GB, 2.47 bytes an arrangement visited | 1.98 GB, 1.21 |
  | Memory at its most (resident) | 5.88 GB | 5.44 GB |
  | Carry check: levels, room | 4.50 GB, 5.64 GB | 2.54 GB, 2.54 GB |
  | The switch | 60 s on ten threads, 2.81 GB resident | 38 s on one thread, 0.11 GB |
  | Written by the switch | 676,742,064 arrangements, 2.16 GB | the same |

  The ten levels of the two switches have the same arrangements and
  megabytes, and the three both still held (250,747,771 keys) were compared
  key for key by a throwaway case: equal. Carried on from the one-pass
  switch to 143 moves (118 and 61 s): each end's first level stage 8's
  (87,542,637 and 87,406,015), the wall's counts stage 8's (9,418,147
  two-way at d - 2 at each end, 2,071,593 one-way at the start end; d - 3
  and the guard 0), and the ranked full search deleted by itself after the
  goal end's first level (7.08 GB freed).
- **Tests** (`[carry]`; `test_slide_cells.cpp`, `test_sliding_saved.cpp`,
  `test_search_names.cpp`, the contract and CLI tests):
  - "a rank without its stops is the relaxed puzzle's rank", "... on more
    boards" (`[slow]`), "... on 6 Heart and Board 1" (`[.][carry-measured]`).
  - "a saved level is written again in the relaxed puzzle's keys" (grown):
    each of 95 levels on 9 boards, saved in ranked keys and made relaxed in
    one pass, is the oracle's set and byte for byte the sorted rewrite's
    file on one thread.
  - "a saved search in ranked keys is carried on as the relaxed puzzle's in
    one pass": 8 searches, 61 levels: the same plan but for the room, the
    same state, levels and wall key for key, the same search to the same
    path as the switch of the search saved without ranked keys; a stop, a
    key past the board's ranks, a failing disk. The oracle's and the path's
    cases run eight and six searches more from a ranked saved search
    (`CarryRun::ranked`, `PathRun::ranked`); the deletion's case three.
  - "a solve's searches from both ends of a cell board are in ranked keys
    by default": 7 boards, the default against `packedKeys` level for
    level, the names, each saved search found and carried on in its keys,
    the linked windows. The ranked sweep (`compareRanked`) runs each of its
    178 searches a third time by default.
  - "a search the ranked default does not reach is named and saved as
    before": six searches (no cell model, held to the start alone, a goal
    of more than one arrangement with and without the stops apart, no
    nested slides, no grid), the folders alike in every byte.
  - "what a switch would make ..." (grown): the leftover's credit.
  - Names: every pinned name unchanged with the default on; the ranked and
    the earlier name of two fixtures pinned.
  - Session: four cases run in both keys (`GENERATE`): Continue, Abort
    while carried on, the deletion, the ends meeting.
  - Shown to fail without the change each covers (one undone at a time): the
    rank numbered otherwise (137 assertions), equal neighbors kept (154), the
    name as before (24), a saved ranked search not looked for (14), the
    ranked search not taken by the switch, the restriction to both ends,
    the leftover's credit. Not shown: the halves kept out of the default
    (no test tells a half's keys).
- **No recorded answer, name or size changed**: `just regress --tier
  sliding` and `just regress-text --tier sliding` match as they were,
  nothing recorded again. Changed on purpose in the tests: the contract's
  heart (its advice's room is the levels' bytes, the search being ranked
  now) and the CLI's heart block (saved with `--slide-packed-keys` so that
  stage 6's lines stay, with a block beside it for the default).
- Docs: decision 0053's follow-up (and its soft spots); `docs/
  ARCHITECTURE.md` (465 lines besides the map: one rule added); the guide's
  command-line page (`--slide-ranked`, `--slide-packed-keys`, the one-pass
  paragraph) and a sentence in `solver-tab.md`; `api/sliding.json`'s
  descriptions of `carryOn` and `carry` (no field changed), `docs/API.md`
  and `api.generated.ts` made again; `docs/TEST-SUITES.md`.
Runs (2026-12-04, MacBook Air M4, one at a time, after the last change to
what each covers):
- the sliding unit filter of rule 4 in 8 shards, dev: 78 s (66 to 69
  expected before the new cases), 270 cases, all passed; with `--rng-seed`
  2 and 3: 94 and 84 s;
- the `[slow]` cases of `[window]`, `[carry]`, `[offload]`, `[parts]`,
  `[relaxed]`, `[cells]`, one process: 330 s (298 expected, and the new
  one), 17 cases, all passed;
- `[api]`, `[session]~[slow]`, `[names]`, `[engine]~[slow]`: 119 cases, 36
  s, passed;
- the 17 new and changed cases under the Address and UB sanitizers: 106 s,
  clean; the 13 `[parallel]` ones of them under ThreadSanitizer: 88 s,
  clean;
- `ctest --preset dev -R "^(contract|cli|api-docs)"`: 60 s (57 expected), 3
  of 3 passed;
- `just regress --tier sliding`: 60 s (54 expected), 25 of 25 match; `just
  regress-text --tier sliding`: 259 s (258 expected), 170 of 170 match;
- `just check` on the nine changed C++ sources: 133 s, clean; `just
  check-names`: clean;
- `just app-check`: 19 s (16 expected), clean; `just app-test`: 51 s (50
  expected), 1031 passed; `sliding.e2e.ts`'s carry spec: passed (2 s);
- `just site-build`: 7 s, the links valid, the two tests of stage 9 still
  failing (the demo and the challenge page not current).
Not run: `just test-all`, the whole of `just test-asan` and `just
test-tsan`, the other e2e specs (rule 4). For audit D and after: the app's
question still says "and hours on a big search" of every switch that
writes levels again (the API does not tell the one-pass switch apart; a
field would let it say minutes); the one-pass switch writes its levels one
after the other on one thread (side by side they would take about the
largest level's time); `--slide-carry-check` and the advice count a
leftover's files by their size, not the disk they take.

Audit fixes (2026-12-04, audit D; Opus 5.5, high): four of its findings.
- `relaxedLevel` refuses keys that do not rise ("it could not be read, or
  is not a whole level file", `Errc::IoError`) and a block whose first key
  is no rank of the board's model (unrank, and the rank given back: "it
  holds an arrangement the ranked keys cannot tell"); nothing is made and
  the saved search is as it was. Only each block's first key is ranked:
  every key would make the pass five times as long (Board 1 to 110 moves,
  its switch of 117.7 million keys: 5.6 s, 28.5 s with every key, 5.9 s as
  done), and the block's other keys are gaps that the compressed file's
  checksum covers.
- A search saved in the keys of before and carried on under the default
  says why its keys are not ranked truly ("the search was saved in the
  keys of before, and is carried on in them"), not "the board has no cell
  model".
- `--slide-packed-keys` (`SlideSearch::packedKeysAsked`, set by
  `slideSearchFor`) says at Info, where the start has a search saved in
  ranked keys, that it leaves that one alone and to carry it on without
  the option (`--slide-trace` prints it).
- The engine tells what Abort would do now (`solve.status`'s
  `abortKeepsPaused`: `SolveSession::slideAbortKeepsPaused`, the run's
  `keptFull` still saved as one, `keptFullSaved`, split from
  `abortKeepsFull`) and whether the search that keeps every level is still
  saved (`sliding.resumeAdvice`'s `fullSaved`: `pendingSavedNamed` with the
  mode off); stage 7's audit line has the app's side. `docs/API.md` and
  `api.generated.ts` made again; the contract test checks both fields.
- Tests: the one-pass case (a level with two keys the other way round, and
  one with key 0 before its keys: both refused, the saved search as it
  was), the ranked default's case (the reason; the line said once beside a
  ranked saved search, never without one), the session's Abort and
  deletion cases (what the session says just before the abort; a session of
  the file read again after the deletion, as after a restart: the cuts
  told, an abort would not keep). Shown to fail without each: the rising
  check, the rank check, the reason (7 assertions), the line (14).
- Runs (MacBook Air M4, one at a time): the rule 4 filter in 8 shards 79 s
  (79 expected), 270 cases passed; the `[slow]` set 328 s (330), 17 passed;
  the 4 changed cases under the Address and UB sanitizers 40 s, clean;
  `ctest --preset dev -R "^(contract|cli|api-docs)"` 60 s (57), 3 of 3;
  `just regress --tier sliding` 59 s (54), 25 of 25 match; `just check` on
  the 7 changed C++ sources 132 s, clean (with `check-names`); `just
  app-check` 18 s (16), clean; `just app-test` 50 s (50), 1033 passed;
  `sliding.e2e.ts` 23 s, 22 passed. Not run: TSan (no threaded code
  changed; the new session call takes `resultsMutex_` as the run's end
  does), `just regress-text` (no text the CLI prints by default changed).

## Audit D: stage 11

**Who.** A fresh Opus 5.5 agent at high, with the audits' brief and
`/code-review high`.

**What it checks.**
1. The code review's findings on the stage's diff.
2. **The identity**, read from `CellModel::rank` and `unrank` and tried on
   boards of the auditor's own (other seeds, a board with three empty
   cells): the relaxed model's digits above the stops are the same
   numbers as the board's model's, for wide blocks and copies too.
3. **Saved searches of before.** A search paused with the build of main
   (made by the auditor with main's CLI, from the main checkout's
   `build/release`, into a scratch folder) is carried on by the
   worktree's CLI to the same answer, in its old keys, for: an optimized
   paths search, an Efficiency mode search, a search switched by stages 3
   and 4.
4. **Nothing changed where nothing should.** Boards and options the
   default does not reach: names, files and text against main's.
5. **The speed**, measured again by the auditor on a quiet machine, one
   solve at a time: both keys to 140 moves on Board 1. Within 3%, or the
   default is off.
6. **The one-pass switch** equals the sorted one, on a board of the
   auditor's own, file for file.
7. The updates to the regression's records: each one a name or a size,
   none an answer.

**Verdict.** Go, go with fixes, or no-go.

## Open points

- "The direction after this plan" is built after it, not in it. Its
  answer 2 (the relaxed switch from a search keeping only its newest
  moves) waits on the count of repeats older than d - 2 from audit A and
  stage 8; its answer 4 (the full search's switch) on stage 8's item 8.
- The relaxed puzzle's worth in depth (3 to 4 moves) and a late switch's
  cost (a few percent) in "How the search types fit together" are
  estimates from the levels' growth; stage 8's runs give the first
  measured numbers for the second.
- R3 is measured, not proven, here as in decision 0049. The guard level
  watches the first step; nothing watches the window after it but the
  window of 4's count in decision 0049's runs.
- The plan's sizes for the switch on Board 1 (about 67 billion
  arrangements in, about 0.7 of that out at about 3 bytes each) are
  estimates from decision 0049's factors; stage 8 measures them.
- A carried-on search and an Efficiency mode search from the start share
  a name but not their levels. Nothing compares the two; a test that
  compares a window search with a full search level for level must make
  its window search from the start.
- e + 4 levels an end is what the argument asks plus one. The measured
  need was 3 (d, d - 1, d - 2) on every board. If the rewrite's time
  matters, `--slide-wall-extra 0` drops the guard, and the count in level
  d - e - 2 says after the fact whether the level below was likely
  needed; the default keeps the guard.
