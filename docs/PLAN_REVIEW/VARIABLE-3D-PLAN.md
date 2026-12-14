# Plan: Variable Sized 3D Cubes (boxes with sizes in a box)

**Not built (2026-12-13).** Nothing of this plan is built and it has no
worktree yet: step 0 makes it. The search exists as a lab program
(`lab/variable-sized/box_lab.cpp`, on main), checked against a brute
force.

## Context

Written on 2026-12-13 for the user's request, made while widening
[VARIABLE-2D-PLAN.md](VARIABLE-2D-PLAN.md) (called "the tray plan"
below):

> For now it can just be 2D flat pieces in a tray but if it works well we
> can make another plan to add a mode for a 3 dimensional piece. If you
> are confident in being able to do this for cubes right now we can make a
> mode in "File -> New" for three dimensional cubes in a three dimensional
> box.

**Decided on 2026-12-13** by the user: the mode's name is **Variable
Sized 3D Cubes** (the code keeps the working name "boxed"). "Cube" is the
simple word for the user: a piece has three sizes of its own, a width, a
depth and a height. For now every size is a whole number of millimeters,
from 1 to 100, with no decimals.

**What the mode is.** A packing puzzle in three dimensions. A piece is a
box of a width, a depth and a height in millimeters (a cube when the
three are the same), with no bevels. The container is a box. Pieces lie
square to it, turned any of the six ways a box can lie, or not turned at
all. The solver lists every arrangement in which all the pieces of a
problem lie in the container without overlapping. The pieces need not
fill it. The user chooses it with **File ▸ New ▸ Variable Sized 3D
Cubes**.

**What it is not.** No bevels or cut corners (the tray plan's pieces stay
flat), no pieces that are not boxes, no taking apart and no moves. A
puzzle of boxes can be drawn as a Bricks puzzle with a cell a
millimeter, but a 50 mm cube is then 125 000 cells; here a piece is
three numbers, and the search's work does not grow with its size.

**How it stands to the tray plan.** Its stage L can run at any time;
its stages A to E are built once the tray plan's stages A to F are on
main (the tray plan's "The order of the two plans" has the whole order),
and follow them: a shape that carries a
size, a mark on the puzzle, a search of its own launched by the session.
Each stage below says only what differs.

## The geometry

All lengths are whole millimeters, the step 1 mm and not a setting, as
in the tray plan: a piece's sides from 1 to 100, the container's from 1
to 1000. A piece at
(x, y, z) with width w, depth d and height h is the box [x, x+w] by
[y, y+d] by [z, z+h]. Two pieces do not overlap exactly when one of six
planes separates them (one is left of, right of, behind, in front of,
under or over the other). With no bevels the lattice loses nothing: a
packing that exists has one on it, and neither the step nor the sizes
cost time, so the limits here are only the tray plan's, kept the same.

## The search

The tray plan's search with one dimension more, as `box_lab.cpp` has it.

**Settled packings.** A packing is settled when no piece can move one
step down (-z), back (-y) or left (-x). Pushing pieces down, back and
left until nothing moves settles any packing.

**The order.** Pieces are placed in order of (z, y, x) of their lowest
corner. Then:

1. *What holds a piece up was placed before it*, so x and y decide z: the
   highest top among the placed pieces under it.
2. *What holds a piece from the left or the back may come later.* Every
   later piece starts at or above the height reached, so a branch is dead
   once that height passes the top of a piece not yet held on both sides.
3. *Where an edge can be.* A left edge is the sum of the widths of a
   chain of pieces to the wall, a back edge the sum of depths. Both lists
   are built once.

**The bound.** When the next piece goes at (z, y, x), what is bare under
z stays bare, and so does what is bare behind y in the layer from z to
the lowest height a later piece can start at. More bare volume than the
spare volume: the branch is dead.

**Identical pieces** are placed in one order only. **Arrangements**: two
packings are the same when the pieces lie the same way and every pair is
kept apart by a plane both share, or when one is the other turned or
mirrored with the container (up to 48 ways for a cube) and settled again.

**An order to put the pieces in.** Boxes do not overhang, so the order of
the search is also an order in which the pieces can be lowered into the
open container. The solution's playback can show it.

## What the lab found

2026-12-13, the user's machine, one thread (`box_lab`, `box_brute`,
`check_box.py`, `box_sets.py`; the lab's README has how to run them).

- **It is right.** 1200 random small cases (boxes of up to 100 cells, two
  to five pieces, copies, turning on and off): the same settled packings
  as the brute force in every one, and every mirrored packing found.
- **Pieces not turned: fast.** Sets of eight boxes cut from a 50 mm cube
  (two by two by two, every cut at a place of its own, each side then up
  to 0.5 mm short, 2 to 3 % of the volume spare): 128 to 208 packings,
  16 to 24 arrangements, 0.01 s each.
- **Pieces turned six ways: slow as it is.** The same sets are not
  finished in 30 s each; one run to the end (seed 4) took 362 s for 1632
  packings in 32 arrangements. Every node tries each left edge with each back
  edge for each piece each way: about 20 by 20 by 8 by 6, 19 000 tries a
  node, nearly all dropped at once. This is the tray search's known
  weakness squared, and stage L is about it.

## The model

As the tray plan's, with these differences:

- The mark on the puzzle is `Puzzle::boxed()`, a ShapeLogic-only
  `<boxed>` element with its own slot and file mark. A puzzle is beveled,
  boxed or neither.
- A shape holds `boxed::Size` (width, depth, height in micrometers,
  valid for now as whole millimeters within the limits). A problem's
  result shape is the container.
- A placement is one of the cube grid's 24 turns (a box lies in at most
  six ways that differ) and the lattice position (x, y, z) in steps.
- The 3D view shows the shapes and the solutions: the engine answers a
  mesh of each piece as a box, as it does for cells. The Shapes tab's
  drawing is that view.

## Who runs each step

Every step names the agent that builds it: Opus 5.5 or Fable 5.2, with its
reasoning effort. Each step's section repeats it on its **Agent:** line.

| Step | What | Agent | Why |
|---|---|---|---|
| 0 | The worktree `feature_variable-3d` and its branch from main, the builds | Opus 5.5, low | Git commands and `just` recipes. |
| L | Speed in the lab | Fable 5.2, xhigh | Edges taken from what is placed, threads, one piece's turns fixed; go or no-go on pieces turned six ways. |
| A | Model and file | Opus 5.5, high | The size, the mark, the file, as the tray plan's stage A. |
| B | Document rules, engine and API | Opus 5.5, high | As the tray plan's stage B. |
| C | The search and its oracle | Fable 5.2, xhigh | The lab's search in `core/`, with its brute force as the tests' oracle. |
| D | Arrangements | Fable 5.2, high | The joining rules with the container's 48 turns and mirror images. |
| Audit 1 | Stages C and D | Fable 5.2, a fresh agent, xhigh | Tries to find a packing the search misses. |
| E | The solve session, command line, regression | Opus 5.5, xhigh | As the tray plan's stages E and F. |
| F | The app | Opus 5.5, high | New, the Size card, the 3D view, the Solver's settings, the solutions. |
| Audit 2 | Stages A, B, E and F | Opus 5.5, a fresh agent, high | Generic commands, files, pause, the words. |
| G | Fixtures, guide, demo, decision record | Opus 5.5, medium | Writing from what the stages recorded. |

Fixes after an audit go to a new agent of the model and reasoning of the
step that wrote the code at issue. Where Fable is not available its steps
run on Opus 5.5 at xhigh, and the Status says so.

## Rules for every stage

The tray plan's "Rules for every stage", all of them, with `<boxed>` for
`<beveled>`. Among them:

- **Commit after every finished stage.** The user's standing rule for
  plans (2026-12-09); it is the plan's permission to commit, on its
  branch only. The stage's agent does not commit: it leaves its changes
  unstaged and writes the commit message to a file in the scratchpad.
  Once the stage's checks pass, the coordinator stages every change in
  the worktree and commits it on `feature/variable-3d` with that message,
  the trailer set to the session's attribution line. One commit per
  stage, step or audit; an audit's fixes are a commit of their own. No
  push, and no merge into main, until the user says.

## Step 0: the worktree

**Agent:** Opus 5.5, low.

`git -C /Users/colin/git/shapelogic/shapelogic worktree add
/Users/colin/git/shapelogic/feature_variable-3d -b feature/variable-3d
main`. In it: `just build`, `just build release`, `just app-install`,
then in `web/`: `node node_modules/electron/install.js`. Stage L needs
only the lab, which is on main. Before stage A the branch takes main in,
with the tray plan's stages A to F on it.

## Stage L: speed in the lab

**Agent:** Fable 5.2, xhigh.

In the lab, each change checked by `check_box.py` (at least 1000 cases)
before it is timed, one run at a time on a quiet machine:

- Threads: the first placements as tasks, as `tray_lab` has them, the
  list the same for any number of threads.
- Edges taken from what is placed: a piece held from the left by a placed
  piece or the wall has its left edge there; only a piece that a later
  one must hold needs the whole list. The same from the back. Each kept
  only if the brute force still agrees.
- One piece's turns fixed where the container has two or three sides the
  same (the tray plan's fix-transpose, up to six times less work).
- The benchmark: `box_sets.py`'s eight-box sets with pieces turned, and
  sets of 12 and 16 boxes.

**Go or no-go**, written here with the numbers: go when the eight-box
sets with pieces turned run to the end in under a minute on all threads.
If not, the mode is built with "Pieces may be turned" off by default and
a warning beside it, or the user stops the plan.

## Stage A: model and file

**Agent:** Opus 5.5, high.

`core/shapelogic/model/boxed.h/.cpp` (namespace `boxed`): `Size`, `apart`
and `overlap`, `volume`, the ways a box lies, `isBoxed(puzzle)`. The size
on a shape, the mark on `Puzzle`, the file
(`<boxed>`, the size on `<voxel>`), merge and changes-since-save, as the
tray plan's stage A. Tests: `tests/unit/model/test_boxed.cpp`, the
roundtrip tests with every older fixture byte for byte.

## Stage B: document rules, engine and API

**Agent:** Opus 5.5, high.

`Document::newBoxed`, `setSize`, pieces from a list; the guards
on what has no meaning here; `api/boxed.json` (`boxed.setSize`,
`boxed.addPieces`); meshes of a sized shape and of a
solution's placed pieces through the calls the 3D view already uses;
`document.new` takes `boxed`. The schema entries, contract calls,
`python3 api/gen_api_md.py`, `just app-gen`. Tests as the tray plan's
stage B.

## Stage C: the search and its oracle

**Agent:** Fable 5.2, xhigh.

`core/shapelogic/solve/box_search.h/.cpp`: the lab's search as stage L
left it, ported faithfully first, with a `StopToken`, the solve's
`ThreadPool`, a callback for each settled packing, a limit and a progress
count. The oracle, test-only: `box_brute.cpp`'s bitmask brute force.
Tests in `tests/unit/solve/test_box_search.cpp`: several hundred random
small cases against the oracle (the same packings, not only their
count), the lab's eight-box sets with their counts, the multisets of
packings the same with one thread and with many (`[parallel]`), the stop
token.

## Stage D: arrangements

**Agent:** Fable 5.2, high.

`core/shapelogic/solve/box_groups.h/.cpp`: the two joining rules, copies
of a size as one piece, the container's turns and mirror images settled
again, a fixed first packing. Tests: the lab's arrangement counts; the
same packings in any order give the same groups.

## Audit 1: stages C and D

**Agent:** Fable 5.2, xhigh, a fresh agent.

Without reading the stages' tests first: try to build a case where a
packing exists and the search finds none (a piece held from the left and
the back only by later pieces, chains of three or more along both, a
piece that overhangs what holds it up). Check rule 2 and the bound
against the code.

## Stage E: the solve session, command line and regression

**Agent:** Opus 5.5, xhigh.

`solve_session_boxed.cpp` as the tray plan's stage E (refusals, progress,
results, the packings limit, pause and carry on, the note), without the
note on whole millimeters: the search is exact. The CLI and a `boxed`
regression tier as the tray plan's stage F.

## Stage F: the app

**Agent:** Opus 5.5, high.

- File ▸ New ▸ Variable Sized 3D Cubes: a container and no pieces.
- The Shapes tab: a **Size** card (Width, Depth, Height in whole
  millimeters from 1 to 100, three fields of their own; a "Same on every
  side" switch, off for a new piece, links them for a true cube) and the piece in the
  3D view. **Paste sizes** takes lines of a name and three numbers.
- The Puzzle tab: the container and the pieces with counts.
- The Solver's settings: Pieces may be turned (as stage L decided), the
  packings limit. The run, pause and carry on, the note.
- The solutions: arrangements in the 3D view, with the playback lowering
  the pieces in the search's order.

Tests: unit tests, and `web/tests/e2e/boxed.e2e.ts` (the mode made, sizes
typed and pasted, an eight-box set solved, an arrangement shown).

## Audit 2: stages A, B, E and F

**Agent:** Opus 5.5, high, a fresh agent.

As the tray plan's Audit 2.

## Stage G: fixtures, guide, demo, decision record

**Agent:** Opus 5.5, medium.

Fixtures in `tests/data/puzzles/boxed/` (two of the lab's eight-box sets,
a set of cubes, one with copies), the guide's page
`puzzle-types/variable-sized-3d-cubes.md`, the demo's example, the next free decision
number, `docs/ARCHITECTURE.md`, `docs/webui-spec.md`, `RELEASE_NOTES.md`.
This plan's Status, and the plan moved to `docs/PLAN_FINISHED/`.

## Status

| Step | Status |
|---|---|
| 0 | not started |
| L | not started (the lab's first version exists: see "What the lab found") |
| A | not started |
| B | not started |
| C | not started |
| D | not started |
| Audit 1 | not started |
| E | not started |
| F | not started |
| Audit 2 | not started |
| G | not started |

## Open points

- **One mode or two.** A flat piece is a box one layer high, so this mode
  could also solve trays of plain rectangles. The tray plan's pieces
  have cut corners, which boxes here do not: kept apart.
- **Can it be put together?** The search's order lowers every piece in
  from above. A container with a lid or a slot is not modeled.
- **Balance.** Every piece of a listed packing rests on the floor or on
  another piece, but it may overhang what holds it up by more than half.
  Nothing checks that it would not tip.
