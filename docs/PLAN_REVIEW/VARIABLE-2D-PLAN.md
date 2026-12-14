# Plan: Variable Sized 2D Polygons (pieces with sizes and 45° corners, not cells)

**Not built (2026-12-13).** Nothing of this plan is built and it has no
worktree: step 0 makes it. The lab is on main (`lab/variable-sized/`, see
its README: the prototype's search with switches, metrics, a brute force
and a benchmark, for experiments before stage C). A prototype of the
search exists outside git (see "The prototype").

## Context

Written on 2026-12-13, on main at 235e4177, for the user's request. The
user designs tray puzzles whose pieces have exact sizes in millimeters
(21.4 by 25.2, 22.7 by 31.5 and so on) that fit no voxel grid, and asked:

> If we want to create a solver that handles pieces with bevels, can we
> make octagon shaped pieces where the user can choose how big the width
> and height of the piece is, and also how big the bevel is? It would
> need to allow the pieces to fit together on a grid that is not just
> normal voxels.

**Widened on 2026-12-13**, after the lab's first runs, by the user: not
only one bevel on every corner, but any flat shape whose corners turn by
45° or 90° and always the same way ("a right turn only"), so that it is
convex and never an L, with the lengths of its sides typed in. Three
dimensions are a plan of their own
([VARIABLE-3D-PLAN.md](VARIABLE-3D-PLAN.md)).

**Decided on 2026-12-13** by the user: the mode's name is **Variable
Sized 2D Polygons** (the code keeps the working name "beveled"), and for now every size is a whole number of
millimeters, from 1 to 100, with no decimals. The limit is there so that
a huge piece cannot be too hard on the solver, and stage L's numbers may
lower it.

**What the mode is.** A flat tray packing puzzle. A piece is a convex
shape whose sides are horizontal, vertical or at 45°: a rectangle of a
width and a height with each of its four corners cut by a cut of its own
(none, a small bevel, or one that takes the whole corner). Squares,
rectangles, octagons, right triangles with two equal sides, trapezoids,
45° parallelograms and house-shaped pentagons are all such pieces. An L
is not (it is not convex), nor is a regular triangle or pentagon (sides
at 60° or 72° fit no lattice, see "The lattice"). The tray is a
rectangle. Pieces lie square to the tray, turned by quarter turns, and
turned over where the problem allows it. The solver lists every
arrangement in which all the pieces of a problem lie in the tray without
overlapping. The pieces need not fill the tray. The user chooses it with
**File ▸ New ▸ Variable Sized 2D Polygons**.

**Why bevels matter.** Two pieces that meet corner to corner can pass
each other a little, each corner going into the space the other's bevel
cut away. A layout that is a few tenths of a millimeter too tight where
corners meet can then close up. The user's puzzle (nine rectangles of
whole multiples of 1.26 mm, tray 82.6 mm) shows it: as plain rectangles
the pieces fit no tray under 83.1 mm; the one arrangement of the
whole-unit design has a middle piece two of whose opposite corners must
pass their neighbors' corners.

**What it is not.** No tilted pieces, no sides at other angles, no
pieces that are not convex, no taking apart, no moves. Three dimensions are not modeled: a piece is its
outline from above.

## The geometry

All lengths are whole numbers of a small unit (see "The model"). A piece
A at (x, y) has a width w, a height h and four cuts, one a corner: bl, br,
tr and tl (bottom left, bottom right, top right, top left), each 0 or
more. It is the rectangle [x, x+w] by [y, y+h] less four corner
triangles, each with two legs of its corner's cut. Write Al, Ar, Ab, At
for its left, right, bottom and top.

**The shapes this gives.** Walking round a piece its sides are: the
bottom, w - bl - br long; a 45° side of br·√2; the right, h - br - tr; a
45° side of tr·√2; the top, w - tr - tl; a 45° side of tl·√2; the left,
h - tl - bl; a 45° side of bl·√2. A piece is valid when none of the four
straight sides is shorter than 0 and its area is more than 0. Every
convex shape with sides in these eight directions is such a piece, and
nothing else is: a convex outline has at most one side in each direction,
and eight sides walked in this order always close. So the user's "right
turns only" is this model, and no check for convexity is needed. Some
pieces: one cut b on every corner is the octagon this plan began with;
w = h = tr and the other cuts 0 is a right triangle; w = h = 2b with b
on every corner is a square standing on a corner.

**Apart.** A piece's sides run in eight directions, so two pieces A and
B do not overlap exactly when one of eight lines separates them (the
separating-axis rule for convex outlines):

- B right of A (Bl >= Ar), left of it, above it (Bb >= At) or below it;
- B up and right of A: (Ar - Bl) + (At - Bb) <= A's tr + B's bl;
- B up and left of A: (Br - Al) + (At - Bb) <= A's tl + B's br;
- B down and right of A: (Ar - Bl) + (Bt - Ab) <= A's br + B's tl;
- B down and left of A: (Br - Al) + (Bt - Ab) <= A's bl + B's tr.

With one bevel on every corner (a for A, b for B) this is short: with
ox = min(Br - Al, Ar - Bl) and oy = min(Bt - Ab, At - Bb), A and B
overlap exactly when ox > 0, oy > 0 and ox + oy > a + b. So two corners
may pass by ox across and oy up as long as ox + oy is no more than the
two facing cuts together. The tray's walls are straight: 0 <= Al,
Ar <= W, 0 <= Ab, At <= H.

**Turned and turned over.** A quarter turn swaps w and h and moves each
cut to the next corner; turning a piece over swaps its left and right
cuts. A piece lies in up to eight ways (four turns, each turned over or
not), fewer when it has a symmetry. "Pieces may be turned over" is a
setting of the problem, on by default.

**Area.** A piece's area is w·h - (bl² + br² + tr² + tl²) / 2. The spare
area is the tray's area less the pieces'.

**The lattice.** Positions are whole millimeters: the step is 1 mm and
is not a setting. Every width, height and cut is a whole number of
millimeters (a width or height from 1 to 100, a cut from 0), and a tray
side one from 1 to 1000. A 45° side then runs through lattice points,
which is why only these angles are taken: a side at 60° or 72° passes
through none at any step. For plain rectangles the lattice loses nothing:
a packing that exists has one on it. With cuts a fit that needs a piece
at a half millimeter can be missed (open point), and the Solver says so.
The search itself counts in steps, so its tests and the lab may use any
step; the cost of a finer one is under "What the lab found", and is why
decimals wait.

## The search

Taken from the prototype, where it is proven against a brute force for
one bevel on every corner, of at most half a side. What corner cuts of
any depth change is under "What corner cuts change", and is stage L's
work.

**Settled packings.** A packing is *settled* when no piece can move one
step down or one step left. Any packing becomes settled by pushing pieces
down and left until nothing moves, so every arrangement has a settled
packing, and only those are listed.

**The order.** Pieces are placed in order of (y, x) of their lower left
corner. Then:

1. *What holds a piece up was placed before it.* For a piece at left
   edge x, every placed piece C with ox > 0 lies under it, and its bottom
   is y = max(0, max over those C of Ct - max(0, a + c - ox)). So x and
   the piece decide y, and no overlap test is needed.
2. *What holds a piece from the left may come later* (a piece that starts
   higher and reaches down beside it). A piece that nothing holds from
   the left yet must be held by a later one, and every later piece starts
   at or above the height reached so far. So a branch is dead once that
   height passes the top of such a piece. At the end every piece must be
   held.
3. *Where a left edge can be.* A piece's left edge is the sum of the
   widths of the pieces in a chain to its left, less up to a + b - 1
   steps for each contact where corners pass. The candidates are built
   once from the pieces' sides.

**The bound.** When the next piece goes at (y, x), nothing placed later
starts lower, so what is bare below y stays bare, and so does what is
bare left of x between y and the lowest height a later piece can start
at (the lowest top above y, or y plus the smallest side still to place,
less the most a corner can sink). If that bare area is more than the
spare area, the branch is dead. Covered area is counted by rectangles,
which only makes the bound weaker, never wrong.

**Identical pieces.** A problem may hold several copies of a size.
Copies are placed in one order only.

**Arrangements.** One real arrangement shows up as several settled
packings (a loose piece rests in more than one place). Two packings are
the same arrangement when

- the pieces are turned the same way and every pair of pieces is kept
  apart by the same one of the eight lines in both: every such line is a
  linear condition, so the straight move from one packing to the other
  is free of overlaps; or
- one is the other turned or mirrored with the tray (4 ways for a
  rectangle, 8 for a square) and settled again.

The arrangements are the groups these two rules join. This can leave two
packings apart that a longer move would join; it never joins two that
are different.

**What corner cuts change.** Four things, the last two not solved:

1. The apart rule uses the two facing corners' cuts (above). The lab's
   brute force draws any such shape already (a raster of triangles).
2. A piece lies in up to eight ways, not two.
3. *The order.* Rule 1 needs every piece's height to be at least its own
   cut plus the largest cut (see "What the lab found"). The order of the
   centers' heights mends it for cuts of at most half a side. For deeper
   cuts neither is right: two right triangles that make a square have
   the same center, and one rests on the other. For convex pieces "rests
   on" never runs in a circle, so an order with every piece after what
   holds it up always exists; stage L must find one the search can follow
   without listing a packing twice.
4. *The slide.* A piece can slide the whole length of a 45° side, and
   every step of the slide is a left edge to try. With a cut of c steps a
   contact gives up to 2c - 1 of them, so a triangle of 20 steps is as
   dear as a bevel of 20 steps. With the step at 1 mm a cut is at most
   100 steps; stage L measures whether that is too many, and tries taking
   only the places where a slide ends.

## The prototype

In the main checkout's `tmp/rect-tray/` (git-ignored, so not in a
worktree: `/Users/colin/git/shapelogic/shapelogic/tmp/rect-tray/`):
`bevel_search.cpp` (the search above, one bevel for all pieces, one
thread), `bevel.py` (the arrangements and the drawings), `check_bevel.py`
(the brute force: each piece drawn on a raster of triangles, every
lattice square cut in four by its diagonals, every position tried, the
settled packings counted), `solve.py` and `check_cells.py` (plain
rectangles, two more methods), `puzzle.txt` (the user's table).

Results the stages test against:

| Case | Settled packings | Arrangements |
|---|---|---|
| Nine squares 18, 15, 14, 10, 9, 8, 7, 4, 1 in 33 by 32, no bevel | 4 | 1 |
| The user's nine pieces in whole units (17x20, 18x20, 18x25, 20x25, 18x23, 21x23, 24x25, 22x24, 22x25), tray 65, no bevel | 0 | 0 |
| The same, bevel 1 unit | 8 | 1 |
| The user's table in 0.1 mm steps, tray 82.6 mm, no bevel | 0 | 0 |
| The same, tray 83.1 mm, no bevel | 3284 | 392 |
| The same, tray 82.6 mm, bevel 0.1, 0.2, 0.3, 0.4 and 0.5 mm | 0 | 0 |

The no-bevel rows were found by two programs written apart, and the
prototype agreed with the brute force on 150 random small cases (bevels
0, 1 and 2 steps, two to four pieces, exact counts). Not run to the end:
bevels above 0.5 mm. The whole-unit arrangement carried to the real
sizes fits by hand from a bevel of 0.9 mm (two corner contacts, each
0.9 by 0.9 mm), and whether another arrangement fits between 0.5 and
0.9 mm is not known.

Times on the user's machine, one thread each: tray 82.6 mm with no
bevel 7 s, 83.1 mm 38 s; bevels 0.1 to 0.4 mm 1, 9, 18 and 31 minutes
(four runs at once) and 0.5 mm 53 minutes. The time grows with
the bevel and with the spare area. Stage M is about this.

**What the lab found** (2026-12-13; `lab/variable-sized/`, its README has
every number). The prototype's search with switches, a
brute force (`tray_brute`, `check.py`: 2000 random cases agree) and a
benchmark. On the user's machine:

- Threads (the first two placements as tasks): about 6 times faster on
  10 cores, the same list in the same order. One piece never turned in a
  square tray (the diagonal mirror keeps settled packings settled): 1.7
  times, the same arrangements. Both: the 0.5 mm row of the table below
  in 189 s, not 53 minutes.
- Over 99 % of the work is left edges tried and dropped at once (110 a
  node with no bevel, 1070 at 0.5 mm). Stage M starts there.
- The step is what costs with long cuts: eight octagons of 17 mm with a
  bevel of 5 mm (`octagons-nested.txt`, one packing) take 0.1 s on a
  1 mm step, 114 s on 0.2 mm, and do not finish in 120 s on 0.1 mm.
- "Pinned" (a piece that can still slide right and down is refused) buys
  nothing on the user's nine pieces and 1.6 to 2 times where every
  contact is a corner.
- Octagons of mixed sizes (the 17 mm one scaled by 1/2 to 2) in a 65 by
  41 mm tray: six to nine fit; a fit is found in under a second, a proof
  that one more does not fit often takes over 20 s.

The prototype has one bevel for every piece. A bevel for each piece
changes a + b in the rules above, and more (found in the lab,
2026-12-13): rule 1 of "The order" holds only when every piece's height
is at least its own bevel plus the largest bevel. A large octagon can
rest on the corner of a much smaller piece that starts above its own
bottom, so the piece that holds it up comes later in the order, and the
search then lists too few packings (37 of 400 random small cases against
the brute force). Placing pieces in order of their centers' heights is
right for any sizes (1500 random cases agree), with a weaker bound: the
lab's `--order center`. Stage C must take one of the two: refuse such
sizes, or place by centers when they occur.

## The model

Decided here, with the reasons, for stage A to check before it builds.

**Not a grid kind.** A new `GridKind` would add a case to every switch
over it (about 30 files in the core, the exhaustive `Record<Grid, …>` in
the front end, the sweep of one fixture per grid) for a mode that has no
cells at all. As with Tilted Square (decision 0045) the file is grid
type 0 and the mode is known by one thing on the puzzle:
`Puzzle::beveled()`, a ShapeLogic-only `<beveled>` element after
`<gridType>` with its own slot and file mark.

**Pieces and trays are shapes that carry a size.** A shape of a beveled
puzzle holds `beveled::Size` (width, height and the four corners' cuts)
in place of cells,
as a sliding board's shape holds its border (decision 0046) and a
stacking disc its radius. Its cells are a token, never shown or edited.
A problem's result shape is its tray (a tray's cuts are not used),
and its pieces are shapes with counts, as now. So the shape list, names,
colors, counts, several problems (the same pieces in trays of two
sizes), undo, merge and changes-since-save work as they do for every
puzzle, with the size compared where cells are.

**A solution is an assembly.** A placement is one of the eight ways a
flat piece lies (four of the cube grid's turns about z, and the four
that turn it over) and the lattice position (x, y, 0) in steps. So the solutions list, selection, deletion and the
file's `<solution>` carry over, as a stacking puzzle's start stacks do.
A problem's assemblies count is the settled packings found, and its
solutions are the arrangements, one packing each (the first in a fixed
order).

**Lengths are whole micrometers** in the model and the file, so that
decimals can come later without a new file form. For now a size is valid
only as a whole number of millimeters within the limits of "The lattice"
(`beveled::kMaxSide`, `kMaxTraySide`), and the step is the constant
`beveled::kStep`, 1 mm: no setting, nothing in the file. A file whose
sizes are outside this opens, and its solve is refused with the reason.

The other way, kept as an open point: no shapes at all, a piece table of
its own on the puzzle and a result store of its own on the problem. It
keeps token cells out of generic code, but it gives up the shape list,
the problems and the solutions list, and needs its own merge, save
comparison and file code for each.

## Who runs each step

Every step names the agent that builds it: Opus 5.5 or Fable 5.2, with its
reasoning effort. Each step's section repeats it on its **Agent:** line.

| Step | What | Agent | Why |
|---|---|---|---|
| 0.1 | The worktree `feature_variable-2d` and its branch from main | Opus 5.5, low | Git commands; nothing to decide. |
| 0.2 | The builds there | Opus 5.5, low (the agent of 0.1, same run) | `just build`, `just build release`, `just app-install`. |
| L | Corner cuts in the lab | Fable 5.2, xhigh | The order and the slide for cuts of any depth, proven against the brute force; go or no-go on deep cuts before anything is built. |
| A | Geometry, model and file | Opus 5.5, high | The size on a shape, the mark on the puzzle, the file; the fan-out checked first. |
| B | Document rules, engine and API | Opus 5.5, high | The commands, the guards on what has no meaning here, the schema. |
| C | The search and its oracle | Fable 5.2, xhigh | The algorithm of this plan as stage L left it, with four cuts a piece; every later stage rests on it. |
| D | Arrangements | Fable 5.2, high | The two joining rules, identical pieces, a fixed first packing. |
| Audit 1 | Stages C and D | Fable 5.2, a fresh agent, xhigh | Tries to find a packing the search misses or two arrangements wrongly joined. |
| M | Measure and speed | Fable 5.2, xhigh | Threads, pruning, the step; go or no-go on the times. |
| E | The solve session | Opus 5.5, xhigh | Launch, progress, pause and carry on, limits, results, the contract. |
| F | Command line and regression | Opus 5.5, medium | Flags, the text output, a tier and its baselines. |
| G | The app: New and the Shapes tab | Opus 5.5, high | The mode's entry, the shape designer (sizes, corner cuts, presets, handles), pasted sizes. |
| H | The app: the Puzzle and Solver tabs | Opus 5.5, high | The tray and pieces of a problem, the settings, the arrangement's drawing. |
| Audit 2 | Stages A, B and E to H | Opus 5.5, a fresh agent, high | Generic commands reaching token cells, files, pause, the words. |
| I | Fixtures, guide, demo, decision record | Opus 5.5, medium | Writing from what the stages recorded. |

Fixes after an audit go to a new agent of the model and reasoning of the
step that wrote the code at issue. Where Fable is not available its steps
run on Opus 5.5 at xhigh, and the Status says so.

## The order of the two plans

This plan and [VARIABLE-3D-PLAN.md](VARIABLE-3D-PLAN.md) are both built
before a release, and the user left the order to the builder
(2026-12-13). It is:

1. Stage L of both plans, in the lab. They decide each mode's scope and
   need nothing built; either first, or side by side in the two
   worktrees.
2. This plan's stages A to F (model, engine, search, session, command
   line), then merged into main when the user says.
3. The 3D plan's stages A to E on that main: it follows this plan's
   sized shapes and session.
4. The app: this plan's stages G and H, then the 3D plan's stage F, so
   that the New menu and the size fields are made with both modes in
   view.
5. Both second audits, then stage I here and stage G there.

A plan's branch takes main in before each of its turns.

## Rules for every stage

- AGENTS.md's finishing steps for the C++ side, and for the front end in
  stages G and H. Only the e2e specs a stage touches.
- A puzzle without `<beveled>` behaves exactly as now: same files byte
  for byte, same answers. The regression suite and the roundtrip tests
  show it.
- No generic command may read a beveled shape's token cells. A command
  with no meaning here is refused with its reason (as `refuseOnStacking`
  does), never left to act on the token.
- `core/` rules hold for the search: a `StopToken` polled, the solve's
  `ThreadPool`, no globals, no printing.
- **Commit after every finished stage.** The user's standing rule for
  plans (2026-12-09); it is the plan's permission to commit, on its
  branch only. The stage's agent does not commit: it leaves its changes
  unstaged and writes the commit message to a file in the scratchpad.
  Once the stage's checks pass, the coordinator stages every change in
  the worktree and commits it on `feature/variable-2d` with that
  message, the trailer set to the session's attribution line. One commit
  per stage, step or audit; an audit's fixes are a commit of their own.
  No push, and no merge into main, until the user says.

## Step 0: the worktree

**Agent:** Opus 5.5, low (0.1 and 0.2 in one run).

0.1. `git -C /Users/colin/git/shapelogic/shapelogic worktree add
/Users/colin/git/shapelogic/feature_variable-2d -b feature/variable-2d
main`.

0.2. In it: `just build`, `just build release`, `just app-install`, then
in `web/`: `node node_modules/electron/install.js` (a new worktree's
`npm ci` leaves Electron's binary out).

## Stage L: corner cuts in the lab

**Agent:** Fable 5.2, xhigh.

In `lab/variable-sized/` (not in `core/`; the lab's README says how to add
an experiment and check it). Nothing of stages A to I is built before
this stage's answer.

- `tray_lab` and `tray_brute` take four cuts a piece (the file's line:
  `Name - X - Y - bl - br - tr - tl`), the apart rule of "The geometry",
  and the eight ways a piece lies with a switch for turning over.
  `check.py` draws random shapes of every kind: shallow cuts, cuts of a
  whole side, triangles, parallelograms, squares on a corner, mixed with
  rectangles, with copies.
- An order that is right for cuts of any depth (point 3 of "What corner
  cuts change"), proven by `check.py` on at least 2000 cases with deep
  cuts, each packing listed once.
- The slide (point 4): measure the lattice as it is on tangram-like sets
  (triangles of 10, 20 and 40 steps); then try left edges only where a
  slide ends, checked against the brute force's pinned packings.
- Sample puzzles in `puzzles/` with known answers: the seven tangram
  pieces in their square; a tray of triangles and trapezoids that needs
  its 45° sides to fit; one that mixes rectangles and octagons.

**Go or no-go**, written into this plan with the numbers: go when the
samples run to the end in minutes. The largest side and cut that still
do is the mode's limit (100 mm unless the numbers say lower). If deep
cuts do not,
the mode is built with cuts of at most half a side (octagons and
shallow corners, which the lab has proven) and the designer refuses a
deeper cut with that reason; the user decides before stage A.

## Stage A: geometry, model and file

**Agent:** Opus 5.5, high.

First, before any code: walk the places generic code reads a shape's
cells or a problem's result (the survey names `app/document_commands.cpp`,
`document.cpp`, `merge*.cpp`, `unsaved_changes.cpp`, `solve_setup.cpp`,
`queries.cpp`, `engine/convert.cpp`) and list those a beveled puzzle
reaches. If the list shows "The model" above to be the dearer way, stop
and say so with the count, before building either.

Then:

- `core/shapelogic/model/beveled.h/.cpp` (namespace `beveled`): `Size`
  (width, height and four cuts in micrometers, with `kStep`, the limits
  and `valid`: whole millimeters, within the limits, no side shorter
  than 0), `turned` (the eight ways, the same ones left out), `apart`
  and `overlap` as in "The geometry", `area`, the outline's points and
  side lengths, `isBeveled(puzzle)`.
- The size on a shape (beside the border on `Voxel`), the mark on
  `Puzzle` (`beveled()`, `setBeveled`).
- The file: `<beveled>` on the puzzle (a slot in `PuzzleSlot`, a mark in
  `ShapeLogicMark` with its release), the size on `<voxel>`. Unknown or broken content is kept as unknown, and the file
  still opens. An older version opens such a file as a brick puzzle of
  single cubes; nothing is done to make that useful (AGENTS.md: file
  compatibility is one way).
- Merge and changes-since-save compare sizes for these shapes.

Tests: `tests/unit/model/test_beveled.cpp` (the eight lines against a
raster of triangles for random pairs of every kind of shape, each way
they lie; `valid` against the walk round the sides), the roundtrip tests (a beveled file, and every older fixture
byte for byte), merge and unsaved-changes cases.

## Stage B: document rules, engine and API

**Agent:** Opus 5.5, high.

- `core/shapelogic/app/document_beveled.cpp` with `beveled_edits.h`
  (`BeveledEdits`, a friend of `Document` as the other kinds' are):
  `Document::newBeveled` (a tray and no pieces), `setSize` (a size that
  is not valid is refused with the side that would be shorter than 0),
  `turnShape` (a quarter turn, or turned over: the stored cuts move),
  pieces from a list of sizes at once (the pasted table of stage G).
- The guards in `document_commands.cpp`: cell edits, transforms, shape
  tools, grid conversion, exports of meshes and `solution.toShapes` are
  refused on a beveled puzzle (`refuseOnBeveled`).
- `api/beveled.json` with `engine/methods_beveled.cpp`: `beveled.setSize`,
  `beveled.turn`, `beveled.addPieces`, a call that
  answers what a size would be before it is set (valid or the reason,
  the eight sides' lengths: the designer asks it while the user types or
  drags), and a call that answers the outline of a shape and of a
  solution's placed pieces as points in millimeters, with the sides'
  lengths and the corner pairs that pass (the engine is the truth:
  the app draws what it is given). `document.new` takes `beveled`.
  `Snapshot.beveled`, `ShapeSummary.sized`, a `ChangeKind`.
- The schema entries, contract calls, `python3 api/gen_api_md.py`,
  `just app-gen`, the Names tables and `test_api_tables.cpp`.

Tests: `tests/unit/app/test_document_beveled.cpp` (every guard, undo and
redo of each command), a contract test `beveled_tray`.

## Stage C: the search and its oracle

**Agent:** Fable 5.2, xhigh.

`core/shapelogic/solve/bevel_search.h/.cpp`: the search as stage L left
it in the lab (`tray_lab.cpp`), with four cuts a piece, copies of a
size, turning and turning over on or off, a `StopToken`, a callback for
each settled packing, a limit, and a progress count. One thread here;
stage M adds the rest. Port the lab's search faithfully first, then
reshape it.

The oracle, test-only: the prototype's raster brute force in C++ (every
lattice square cut in four triangles, every lattice position of every
piece, the settled packings counted). Tests in
`tests/unit/solve/test_bevel_search.cpp`:

- several hundred random small cases against the oracle, the same
  packings and not only their count: every kind of shape of stage L's
  `check.py`, a small piece beside a long cut, copies of a size, turning
  and turning over off, trays that are not square;
- the table of "The prototype", the long rows tagged `[slow]` or left to
  stage F's regression tier;
- the stop token ends a run early and the packings found so far are
  whole.

## Stage D: arrangements

**Agent:** Fable 5.2, high.

`core/shapelogic/solve/bevel_groups.h/.cpp`: the two joining rules, with
copies of a size treated as one piece, the tray's turns and mirror
images (settled again by the oracle's rule: down and left, corners
passing), and the arrangement's first packing in a fixed order. It takes
packings as they come, so memory is one small record a packing; the
session's limit (stage E) bounds it.

Tests: the arrangements column of the table; random small cases against
a brute force that joins every pair of lattice packings one step of one
piece apart (the arrangements can only be more than its groups, never
fewer: the test says which cases differ and why); the same packings in
any order give the same groups and the same first packing.

## Audit 1: stages C and D

**Agent:** Fable 5.2, xhigh, a fresh agent.

Without reading the stages' tests first: try to build a case where a
packing exists and the search finds none (pieces held only by corner
contacts, a piece held from the left only by a later one, chains of
three or more, sides shorter than two bevels of a neighbor), and one
where two arrangements are joined that no move joins. Check the bound's
argument and rule 2's against the code. Say whether positions at half
steps can hold a packing the lattice has not (the open point below), with
an example if so.

## Stage M: measure and speed

**Agent:** Fable 5.2, xhigh.

With a release build, one solve at a time on a quiet machine: the
table's times, then the user's table at bevels 0.5 and 0.9 mm in the
82.6 mm tray as the benchmark (`tests/bench/`).

- Threads: the first placements made into tasks for the solve's
  `ThreadPool`, the packings merged in a fixed order so the result does
  not depend on the thread count (compare the multisets of packings
  between one thread and many, not the counts).
- Pruning, each kept only if it is proven and measured: a tighter bound,
  left edges limited by what could still hold them, dead states
  remembered.
- The limits: the time against the largest side and cut, to confirm
  stage L's limit or lower it.

Write the measurements into this plan. Go on if the 0.5 mm benchmark
runs in a few minutes on all threads; if not, say what it costs and ask
the user before stage E.

## Stage E: the solve session

**Agent:** Opus 5.5, xhigh.

`core/shapelogic/solve/solve_session_beveled.cpp`: launched before the
`kCapAssemble` check, as stacking is (`beveled_` beside `stacking_`).

- Refused with a reason: a size that is not a whole millimeter within
  the limits, a piece larger than the tray, pieces of more area than the tray.
- Progress: tasks done of the total and packings found (`SolveStage`
  as the other searches report it).
- Results: each arrangement's first packing a solution, the problem's
  assemblies the packings. A limit on packings (the option the assembler
  has), with the note saying the list is not complete when it is
  reached.
- Pause and carry on (decisions 0043 and 0064): the search runs its
  tasks in a fixed order, so a pause keeps the finished tasks and each
  running task's branch, and carrying on skips to them. Saved with the
  file as the other paused solves are (`io/paused_solve.cpp`); a saved
  pause an older build cannot read is refused there with its reason.
- The note on a finished problem: the arrangements, the packings, and
  for a problem with cuts that pieces were tried at whole millimeters
  only.
- `solve.json` and `solution.json` paragraphs, the contract test (the
  whole-unit puzzle made, solved, paused and carried on, the solution's
  outline asked for), `tests/unit/solve/test_beveled_session.cpp`
  (`[parallel]` cases among them).

## Stage F: command line and regression

**Agent:** Opus 5.5, medium.

`cli/main.cpp` and `options.cpp`: a beveled file is solved and its
arrangements printed (each piece's place and turn in millimeters, the
corners that pass), the turning switches, `--help` for the
kind. `tests/cli/test_cli.py`. A `beveled` tier in
`tests/regression/regress.py` with its baseline, holding the table's
long rows, and `just regress-text` for the printed form.

## Stage G: the app, New and the Shapes tab

**Agent:** Opus 5.5, high.

- File ▸ New ▸ Variable Sized 2D Polygons (`shell/new-grids.ts`,
  `files.ts`), with a
  picture and no questions: it makes a tray and no pieces.
- The Shapes tab: in place of the cell editor the **shape designer**
  (below). The 3D view is not shown for this mode (open point). Tools
  with no meaning here are hidden.
- **Paste sizes**: a box that takes lines of a name and two to six
  whole numbers ("Piece 1 - 21 - 25"; then one cut for every corner, or
  four) and makes the pieces, with one bevel for all asked for once. A
  line with a decimal is refused with the reason.
- `state/beveled.ts`, `entities/shape-designer.ts`,
  `entities/outline-view.ts`.

**The shape designer.** Its form is the corner controls of drawing
programs (a rectangle with a size and a value at each corner, as Figma
and Illustrator have for corner radius and chamfer, and PowerPoint's
"snip corner" rectangles with their yellow handles), not a list of sides
typed one after another: of eight sides typed in turn the last two are
decided by the first six, so most lists would not close, while a size
and four cuts always make a closed convex shape.

- The shape drawn large from above (SVG from the engine's outline), each
  side labeled with its length in millimeters.
- **Width** and **Height** fields, and a **cut field at each corner** of
  the drawing, in whole millimeters (a width or height from 1 to 100). A
  switch "Same cut on
  every corner" (on for a new piece) links the four.
- **Presets**, one click each, filled from the width and height:
  Rectangle, Octagon, Triangle, Trapezoid, Parallelogram, House, Diamond.
- **A handle at each corner**, dragged along the side to set that
  corner's cut, snapping to whole millimeters.
- A click on a side's label edits that side's length. For a straight
  side the width or height changes; for a 45° side its cut changes to
  the nearest millimeter, and the label shows the length that gives (a 45°
  side is its cut times √2, so it is rarely a round number: the field's
  hint says so and shows both).
- **Turn** and **Turn over** buttons (the stored cuts move).
- A value that would make a side shorter than 0 is refused with that
  side named, by the engine's answer, before it is set.

Tests: unit tests for the state, the designer and the pasted lines, and
`web/tests/e2e/beveled.e2e.ts` (the mode made; a triangle from its
preset; a cut typed, dragged and refused; a 45° side's length typed;
sizes pasted; undo).

## Stage H: the app, the Puzzle and Solver tabs

**Agent:** Opus 5.5, high.

- The Puzzle tab: the problem's tray (its result) and pieces with
  counts, as now, drawn as outlines.
- The Solver's settings: Pieces may be turned (on by default), Pieces
  may be turned over (on by default), the packings limit.
- The run: progress, pause and carry on, the note.
- The solutions: the list holds arrangements. The viewer draws one from
  above as SVG (the tray, each piece in its color with its name, a ring
  where two corners pass), with the spare area and the passing corners'
  sizes in the details.
- No playback, no Play tab for this mode.

Tests: unit tests, and in `beveled.e2e.ts` the whole-unit puzzle opened,
solved, paused and carried on, an arrangement shown.

## Audit 2: stages A, B and E to H

**Agent:** Opus 5.5, high, a fresh agent.

Every generic command and menu item on a beveled puzzle (each must work
or be refused with a reason; none may show or change token cells), a
beveled file merged with a brick file both ways, a pause at each phase,
a file with broken sizes, the words of every note and tooltip.

## Stage I: fixtures, guide, demo, decision record

**Agent:** Opus 5.5, medium.

Fixtures in `tests/data/puzzles/beveled/` made by a `make_fixtures.py`
there (the whole-unit puzzle with a bevel of one unit, the user's table
at 83.1 mm, the eight nested octagons, stage L's samples with triangles
and trapezoids, a small one with unequal cuts and copies of a size),
with a README line each. The guide's page `puzzle-types/variable-sized-2d-polygons.md` with
screenshots and the sidebar entry, the tab pages' paragraphs, the demo's
example (`just site-demo`). The next free decision number: the model,
the geometry, the search's order and bound, the lattice and what it can
miss, the measurements. `docs/ARCHITECTURE.md`'s map lines and rules,
`docs/webui-spec.md`, `RELEASE_NOTES.md`. This plan's Status, and the
plan moved to `docs/PLAN_FINISHED/`.

## Status

| Step | Status |
|---|---|
| 0 | not started (a first worktree, `feature_beveled-tray`, held only the lab; the lab went to main and that worktree and its branch were removed, 2026-12-13) |
| L | not started |
| A | not started |
| B | not started |
| C | not started |
| D | not started |
| Audit 1 | not started |
| M | not started |
| E | not started |
| F | not started |
| G | not started |
| H | not started |
| Audit 2 | not started |
| I | not started |

## Open points

- **Decimals.** Sizes are whole millimeters for now. Tenths need the
  step as a setting again and a search whose cost does not grow with the
  cuts' length in steps (stage L's "where a slide ends").
- **The model.** Shapes that carry a size, or a piece table and a result
  store of their own (see "The model"). Stage A checks before building.
- **Is the lattice needed?** A stronger normal form (a piece resting on
  one corner contact slid along it to a second contact) would make the
  positions exact and finite, perhaps at half steps. Audit 1 looks into
  it; an exact search would be a plan of its own.
- **Speed.** The prototype's 53 minutes at a 0.5 mm bevel is one thread
  with simple pruning. Stage M decides whether the mode is usable for
  loose trays, where packings run to thousands.
- **A list of sides as a second view of the designer.** Eight rows (a
  length each, the turn fixed at 45°), for a user who thinks in sides.
  Left out: see "The shape designer" for why it is not the first form.
- **Drawing on a grid.** Corners clicked on lattice points, as a
  geoboard. Left out: the fields and handles do the same.
- **Three dimensions.** Plain boxes in a box:
  [VARIABLE-3D-PLAN.md](VARIABLE-3D-PLAN.md). Flat pieces with cuts
  stay flat here.
- **The tray's corners.** A real tray's inner corners may be rounded,
  which a piece's bevel can sit in. Not modeled: the tray is a rectangle.
- **The 3D view.** The pieces could be shown as flat prisms from the
  outlines. Left out of the first version.
- **Mirror images.** Arrangements that are mirror images are joined. A
  switch to keep them, as the Solutions list has, is left out.
- **The Python module** does not get the mode.
