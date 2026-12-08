# Plan: merging two puzzle files into one

## Context

Written on 2026-12-05, in the worktree
`/Users/colin/git/shapelogic/feature_slide-relaxed-switch` (branch
`feature/resume-dialog`, at 460e1f6 with that branch's Resume work and
docs/CHANGES-SINCE-SAVE-PLAN.md uncommitted; since built, docs/PLAN_FINISHED/CHANGES-SINCE-SAVE-PLAN.md), for the user's request:

> Two people are solving different problems of the same file. Later the
> two files are merged into one, so that all the solutions are together in
> one safe file. A merge feature takes two puzzle files and lets the user
> make one combined file. The user gets a detailed list of what differs
> between the files and picks what to merge: shapes, problems, solutions
> and the games played on the Play tab.

The plan answers from the code what a file holds and what names its parts,
how two copies of one original are matched part by part, what the list of
differences is and how it is shown, the rules where the two disagree, and
where the work goes (core, engine, command line, app). It splits the work
into stages for single agents and ends with the points the user decides.
Nothing is built by it.

Names used below: **A** is the puzzle open in the window (the merge goes
into it); **B** is the other file, which is only read.

## What a file holds today

### The file and the model

| Part | Where in the code | What it is |
|---|---|---|
| The file | `core/shapelogic/io/puzzle_file.cpp` `writePuzzle`, `readPuzzleElement`, `loadPuzzle` (gzip or plain XML) | `<puzzle version="2">` (on the sliding grid `slideMarks="problem"`), then `<gridType>`, `<tray>` (Tilted Square only), `<colors>`, `<images>` (only pictures a shape shows), `<shapes>`, `<rodSets>` (stacking), `<problems>`, `<comment>`. Elements and attributes the reader does not know are kept and written back where they stood (`PreservedXml`, `Keeper`, decision 0008). |
| Grid | `Puzzle::getGridType()` | One per file; never changes in a document (`Document(GridKind)`: "the grid never changes"). |
| Colors | `Puzzle::colors_` (`std::vector<std::uint32_t>`, RGB), `addColor`, `removeColor`, `changeColor`, `kMaxColors = 63` | A list by place. A cell names its color by number (index + 1) in the voxel's text (`writeVoxel`: `#3` is a filled cell of color 3); a problem's color rules are pairs of numbers, `(pc-1) << 16 \| (res-1)` (`Problem::getColorConstraints`, `<bitmap><pair piece result>`). No id. |
| Pictures | `Puzzle::images_` (`PuzzleImage`: `id`, `type`, `width`, `height`, `bytes`, `hash` = `imageHash(bytes)`), `Puzzle::addImage` (gives back the id of an equal picture already there) | `<image id type width height>` in base64; a shape names its pictures by id (`ShapeImage::id`, `grid/shape_image.h`; `writeVoxel`'s `image`, `imageFit`, … attributes; the tray border's `borderImage…`). The id is a number of this file only. |
| Shapes | `Puzzle::shapes_` (`ClonePtr<Voxel>`), `io/puzzle_file_voxel.cpp` `writeVoxel` | `<voxel x y z hx hy hz weight name diskSize color image… border… type>` and the cells as text (`_` empty, `#` filled, `+` variable, a color number after a filled or variable cell). **Shapes have no id: problems name them by place** ("Shapes are referred to by their index", `puzzle.h`). The hotspot (`hx hy hz`) is where a placement puts the piece; `app::prepareShapesForSolving` (`solve_setup.cpp`) moves it to `initHotspot()` before a solve when it is not there, so a shape solved in one copy and never in the other can differ in its hotspot alone. On the sliding grid a board (start/goal shape) is a shape whose name starts `sg:<n>:` (`sliding::isStartGoalShape`, `startGoalNumber`), and the boards stay above the pieces (`Document::boardsAbovePieces`). |
| Problems | `Problem` (`model/problem.h`), `io/puzzle_file_problem.cpp` `readProblem`, `writeProblem` | Name; **uid** (below); parts (`Part{shapeId, min, max, groups}`, in list order: a new part is appended, `setShapeMaximumUnchecked`, and swapping shapes keeps the order, `exchangeShapes`); result and goal (shape places, `kNoShape` for none); max holes; color rules; a stacking problem's rod set (`getRodSetId`) and start and goal stacks (`StackMap` of `DiskRef{shapeId, instance}`); a sliding problem's starts and goals (`SlideMarks`, decision 0027: one byte per cell of the board, the piece's **shape place + 1**, `SlideMarks::kMaxMark` = 255); the stored Solver settings (`getSolverOptions`, `<solverOptions>`, name/value strings only the front end reads); the game (`getPlayState`, `<play>`, below). |
| A problem's results | the same element: attributes `state`, `assemblies`, `solutions`, `time`, `timeMs`, `searched`, `searchDepth`, `triedApart`, `slideGrid`, `slideLevelMs`; children `<assembler>`, `<pending>`, `<solutions>` or `<solutionsWithRotations>` | `ProblemState` Unsolved, Solving (paused, a saved position may exist), Solved (the counts complete), Unknown (edited after solving: counts gone, solutions may stay). `getNumSolutions()` is **what the run counted**; the saved list (`getNumberOfSavedSolutions`) can be shorter (solutions not kept, take-aparts dropped) or longer (an Unknown problem keeps solutions with no counts). The change audit's `isResultAttribute` and `isResultChild` (`tests/unit/app/test_change_audit.cpp`) already split a problem's text into definition and results. |
| Solutions | `Solution` (`model/solution.h`): an `Assembly` (one `Placement{transformation, x, y, z}` per piece, in the problem's piece order, the position being where the piece's hotspot goes), an assembly number, a solution number, and a full take-apart (`Separation`, a tree of `State`s: per piece `dx dy dz`, optionally `dt` and a rotation) or its summary (`SeparationInfo`) | `<solution asmNum solNum>` with `<assembly>` and `<separation>` or `<separationInfo>` (`io/puzzle_file_solution.cpp` `writeSolution`). A sliding solution is the start layout as its assembly and the moves as its separation's states (`solve_session_sliding.cpp`: `addSolution(assembly, path, …)`); a stacking one is `stacking::startAssembly` and its path (`solve_session_stacking.cpp`). `Solution::getId()` is **runtime only**: "A number naming the solution while the puzzle is open (not saved)", given by `assignSolutionIds` at load. |
| The notes | `Puzzle::getComment`, `getCommentPopup` | `<comment popup>`. |
| Rod sets | `Puzzle::rodSets_` (`stacking::RodSet`) | `<rodSet name rods grow height …>` by place; a problem names one by place. |
| The tray | `Puzzle::tray()` (`tilted::Tray`, decision 0045) | One per Tilted Square puzzle; its board is shape 0. |

### What names things, and whether it survives a copy

| Thing | Name in the document | Saved? | Same in two copies of one file? |
|---|---|---|---|
| Shape, color, problem, rod set | `app::Id` (`Document::assignIds`, `newId`) | No: given at open, "ids restart in each document" (`web/src/renderer/shell/command-gate.ts`) | No: positional, per window |
| Shape, color, rod set | place in its list | Yes (as place) | Only while neither copy inserted, deleted or moved one |
| Picture | `PuzzleImage::id` | Yes | By chance; the bytes (`hash`) are the real identity |
| Solution | `Solution::getId()` | No | No |
| **Problem** | **`Problem::getUid()`** (decision 0044) | **Yes**, `uid="<16 hex>"` | **Yes**: "A copy of the file keeps the uids (Save As, or a copy made outside the app)". A new problem and a copy (`copyDefinition`: Duplicate, grid conversion, an assembly's new problem) get a random one (`newProblemUid`). A problem read without one gets one made from its place and its definition (`io::detail::giveUids`, FNV-1a), so two unsaved copies of an old file agree too; a problem paused by a version before uids keeps 0. |
| The puzzle | nothing | No file id, no revision, no history | — |

So **the problem uid is the one identity the file carries across copies**.
Everything else must be matched by content, by role or by place.

### Paused solves and the cache

- **Assembly puzzles** (every grid but sliding and stacking): the paused
  position is in the file: `<assembler version>` (the assembler's text,
  written only while the problem is Solving) and `<pending>` (assemblies
  found but not taken apart). A paused solve of B is carried on wherever B's
  file goes.
- **Sliding**: the file holds the state (`Solving`, `searched`,
  `searchDepth`, `slideLevelMs`, the solutions so far); the levels are in
  the cache folder of the machine that ran it, in `slide-<key>` folders
  named by `problemKeyOf` (`solve/slide_saved.cpp`: the saved format, the
  **uid**, the board's cells and marks, the pieces and their counts) and
  the options (`searchKeyOf`, `solve/slide_level_search.h`). Copies of one
  file share the folder on one machine (decision 0044: "Such copies share
  their saved searches as before"; decision 0035's lock keeps two solves
  out of it).
- **Stacking**: the search is in the panex folder, named by
  `fingerprintOf(rules, start, goal, uid)` (`solve/panex_search.cpp`).
- Moving a paused sliding or stacking search between machines is what
  File ▸ Export ▸ Paused Solver State and Import do (`Document::exportPaused`,
  `importPaused`, `.slsolve`), not the puzzle file.

### The games (commit 749dcee, decision 0039 amended)

`Problem::getPlayState()` is the Play tab's game, saved as `<play>`: "Not
part of what the problem is: no edit drops it, and setting it is no edit".
Its text is the moves file (`web/src/renderer/play/moves-file.ts`: board
cells, each piece's cells and start, the moves) with `at`
(`play/saved-game.ts` `savedGameText`); it names pieces by cells, never by
shape place, so it survives any renumbering of shapes. The engine never
reads it. The page holds the games: `document.save`'s `play` gives them to
the engine just before a save (`Document::setPlayStates`: "Gives the
problems listed these games and every other problem none"), and the Play
workspace (`play/workspace.ts`) reads the file's once at open
(`readSaved`, `document.playStates`) and answers `PlaySource.toSave()`
(`state/store.ts`) with the games it holds. **So a game the engine gets by
a merge is wiped at the next save unless the page learns of it** (stage 8).

### Files from older versions

Both files go through the reader, which converts as it loads (decision
0006): the original's sliding starts (`sliding::convertLegacyStarts`), ours
from when the marks were the boards' (`adoptBoardMarks`), uids
(`giveUids`), pictures a file lacks dropped. The merge works on two loaded
documents and the result is written by today's writer; it need not open in
an older program.

## Terms

- **A**, **B**: the open puzzle and the other file (above).
- **The side document**: B opened as an `app::Document` that no window
  shows, kept by the engine while the merge dialog is open.
- **Match**: a pairing of a part of A with a part of B that stand for the
  same thing (a shape, a color, a problem, a picture, a rod set).
- **Item**: one line of the difference list: a match, or a part only one
  file has, with its status and choices.
- **Status**: `onlyA`, `onlyB`, `equal`, `different`.
- **Choice**: what the merge does with an item: `keepA`, `takeB`,
  `keepBoth`, `union` (solutions), `join` (notes), `add` (an onlyB item),
  `skip`.
- **Needs**: the items an item cannot be taken without (a problem needs its
  shapes, colors, pictures and rod set).
- **The key of a solution**: what makes two solutions the same (below).
- **The results source**: the side whose state, counts, time and paused
  position a merged problem keeps.

## Identity: how A's parts are matched with B's

Matching runs in this order, because each step needs the one before it:
pictures, colors, shapes, rod sets, problems, then each matched problem's
solutions and game.

**Amendment (2026-12-08, after the plan was done): the user sees only
what they can see.** Uids, `was` histories, defaults stored or not,
Solver settings the dialog does not show, and data this version cannot
read are never an item, a difference, a warning or words of the summary;
the Other item is gone. A part the same in all the user sees is paired
with its equal before a pair the uids made. The merge's step gives each
part both have one uid (A's, or B's where A's is missing or only place
made and B's is its own; a paused problem the one its saved search goes
by), every part a uid of its own, and unites the histories (A's line, then
B's digests it lacks), none of it listed as a change. The unrecognized
data is kept or left out by file (two checkboxes, More info). Decision
0058's amendment of 2026-12-08 has the rules; the sections below are as
built before it.

**Audit A (2026-12-08): what its fixes changed in these rules.** The rule
they follow: a merge by the defaults never loses anything either file has,
and never changes how a part of either file looks. The sections below are
amended in place; in short:

- **A uid of its own.** A shape's uid names the shape unless it is only the
  hash of its place and element (`io::placeMadeShapeUid`), a problem's
  unless it is only the hash of its place and build
  (`io::problemUidIsPlaceMade`, new): what a file without uids is given.
  Two shapes, or two problems, that each carry a uid of their own, and not
  the same one, are two parts: neither the role step nor the name-and-place
  step pairs them (equal content still does). So what each copy added at
  the end of its list is kept beside the other's (F1).
- **Colors** left at the same place are one color only where a shape bears
  the recolor out; else they are two colors and B's is added (F3).
- **Rod sets** have no uid and are never matched by place: by their text,
  by role, by their rules under another name (F1).
- **Problems.** A uid that is place-made in both puzzles counts only with
  the same definition; a uid of its own unless the two problems have no
  shape in common (F4).
- **Solutions.** The item is `equal` only when a merge would change
  nothing: a fuller take-apart there (F2) or results that rank otherwise
  (F7) make it `different`, and the list and the summary say so.
- **Color rules.** The rules of a color B adds come with the color, on the
  problems both have (F6).
- **Keep both** is checked against the list's pairing, not against the
  copy the merge adds (F5).

Not changed, and still as the steps below say: two parts paired by role or
by name and place of which at most one carries a uid of its own (a file
from before uids against one saved since, or two such files) are one part
that differs, A's kept by default.

### Pictures

By bytes: `PuzzleImage::hash` (already worked out at load). Equal hash, same
picture, whatever its id. A picture of B that A lacks is added with
`Puzzle::addImage`, which gives the new id; B's shapes taken over are
renumbered to it.

### Colors

1. Equal RGB: matched (the first unmatched of A for each of B, in order).
2. Left over at the same place in both lists, where a shape bears out
   that the two are one color: matched as **different** ("C2: #C80000
   here, #0000C8 in Bob.xmpuzzle"), since a recolor keeps the place, and
   the shapes painted with it. A shape bears it out when it is matched by
   uid and has a cell of A's color where B's has one of B's color, or when
   a shape of each puzzle has the same cells, painted alike with the two
   colors. (Shapes are matched by uid before this step.) By default A's
   color stays, and B's shapes of it arrive in A's color: the RGB is the
   one difference left, and `takeB` takes it.
3. Else only in one: two colors left at one place that no shape bears out
   are two colors (each copy added one of its own, and both landed at the
   end of the list), and B's is added by default.

The result is a map from B's color numbers to A's (an added color takes the
next number; a merge that would pass `Puzzle::kMaxColors` is refused for the
colors that do not fit, and the items that need them).

### Shapes

A shape's **content** is its size and its cells, each cell's state and its
color **mapped through the color map**: what decides where pieces go. Its
**attributes** are the name, weight, own color, disc size, pictures (by hash,
with their fit, part, box and turn), the tray border, the extra attributes
and the hotspot. Matching:

1. **Equal content**: matched. Several shapes of A with the content of one
   of B (two copies of one piece) pair in list order, those with equal
   names first. Equal attributes too: `equal`; else `different` ("renamed:
   “Heart” here, “Heart 2” there"; "picture changed"). A hotspot that
   differs alone is not a difference to the user (a solve moved it) but the
   solutions are rebased (below).
   Before it, since stage L: **the same uid**, where the uid names the
   shape in either puzzle (it is not only the hash of the shape's place
   and element, `io::placeMadeShapeUid`).
2. **By role**: for each pair of problems matched by uid (below, step 1),
   their result shapes, their goal shapes and their parts at the same place
   in the parts list, when both are still unmatched, are the same shape
   edited: `different`, with the change worded: "3 cells differ" (same
   size), "4×3×3 here, 5×3×3 there; 7 cells differ", "colors differ in 2
   cells".
3. **Same place and same name**, both unmatched: `different` (edited).
4. Else `onlyA` or `onlyB`.

Steps 2 and 3 never pair two shapes that each carry a uid of their own,
and not the same one (audit A): an edit keeps a shape's uid, so those are
two shapes, each made in its puzzle. Two people who each add a shape add it
at the same place, the end of the list, and seldom name it.

Content, not place and not name, comes first because a copy that deleted
or moved a shape renumbers every shape after it, and two people rename
freely; the role step catches a shape edited in one copy, which content
alone would show as one shape removed and another added. Shape uids would
make all of this exact (open point 5).

### Rod sets (stacking) and the tray (Tilted Square)

Rod sets: equal text as `writeRodSets` writes each: matched; then the rod
sets of two problems matched by uid (by role: the same rod set, its rules
changed): `different`; then the same rules under another name: `different`
("renamed"); else only in one, B's added by default. Never by place (audit
A): a rod set has no uid, and the rod sets two copies each added stand at
the same place. A rod set's name is no part of the definition of the
problems on it. The tray: equal or the
merge is refused ("The two puzzles have different trays: a Tilted Square
puzzle has one"), since a Tilted Square puzzle has one board (shape 0) that
the tray makes.

### Problems

A problem's **definition** is what `writeProblem` writes without the name,
the uid, the results (`isResultAttribute`, `isResultChild`), the Solver
settings and the game, **with B's shape places, color numbers and rod set
places mapped into A's**: parts (place, counts, groups), result, goal, max
holes, color rules, the stacks (each `DiskRef::shapeId` mapped), the slide
marks (each mark `m` = shape place + 1 mapped). Two definitions are equal
when that text is equal **and** every shape it names is an `equal` match:
the same text over a shape that differs is not the same problem.

Matching:

1. **Same uid** (not 0): matched. This is the normal case for two copies.
   Guarded as the shapes' uids are (audit A): a uid that in both puzzles
   is only what a file without uids is given (the hash of the problem's
   place and build, which names shapes by their places:
   `io::problemUidIsPlaceMade`) is the same in any two such files with the
   same build, so it counts only where the two definitions are the same
   over the shapes matched by uid and by content; a uid of its own in
   either puzzle counts unless the two problems have no shape in common in
   any role (result, goal, pieces).
2. Left over, **equal definition**: matched, one to one in list order,
   worded "matched by content (the uids differ)". This covers files of
   older versions whose problems were given uids from their places and one
   copy's problem moved, and a problem paused before uids (uid 0).
3. Left over, **same name and same place**: matched as `different`;
   unless the two each carry a uid of their own and not the same one, or
   have one uid that did not count at step 1 (audit A).
4. Else only in one.

A matched problem is `equal` when its definition, name and Solver settings
are; else `different`, the detail naming what: "pieces changed", "uses
Shape “Heart”, which differs", "renamed", "Solver settings differ",
"start layout differs" (the slide marks), "stacks differ".

Two problems alike in every cell with their own uids (the "1 to 8 Heart"
case of decision 0044) are never paired across: step 1 takes them by uid.

### Solutions: the key

Two solutions of matched problems with equal definitions are **the same
solution** when their keys are equal. The key is worked out against each
file's own shapes, so it does not depend on places, hotspots or ids:

- **Assembly puzzles**: the **cell form**: for each piece, in the problem's
  piece order, the set of the result's cells it fills (the piece's voxel
  turned by its placement's transformation and put at its position less
  its hotspot, as `Assembly::createSpace` does), an unplaced piece empty;
  the pieces of one part are interchangeable, so each part's cell sets are
  sorted (as `Assembly::sort` sorts placements). Then the smallest of that
  form under the result's own symmetries: for each transformation `t` of
  `problem.resultShape(puzzle).selfSymmetries()`
  (`Symmetries::symmetrieContainsTransformation`), `Assembly::transform(t,
  …)` and the cell form again; the mirror transformations only when the
  solver drops mirror images for this problem, that is when
  `mirrorPairs(puzzle, problem, false)` (`solve/matrix_build.h`) gives
  pairs and the stored Solver settings do not say `keepMirrors`, and a
  mirrored form that `containsMirroredPieces` or is not `validSolution` is
  skipped, as `Assembly::smallerUnder` skips it. This is the solver's own
  equivalence (`RotationFilter::rejects`, `smallerRotationExists`): what it
  drops as a rotated copy, the merge treats as the same solution. With
  `keepRotations` stored, no symmetry is applied: the solver keeps rotated
  copies apart, so the merge does too.
- **Sliding and stacking**: no symmetry (the board and its marks are
  fixed). The key is the cell form of the start layout plus the moves: the
  separation tree walked in order, each node's pieces and each state's
  `dx dy dz`, `dt` and rotation. Equal paths, same solution; the same start
  with another path is another solution.
- Brick solutions with the same key but one with a full take-apart and the
  other with none or its summary: the same solution; the merge keeps the
  fuller one. Where B's copy is the fuller one the solutions item is
  `different` (audit A: "; 1 has more of its take-apart there",
  `MergeSolutionCounts::fullerB`), `union` and `takeB` bring it, `keepA`
  leaves it, and the summary counts it ("Adds the take-apart of 1
  solution.").

The cell form is used rather than the placements because placements depend
on the hotspot, which a solve moves (above), and because a symmetric piece
can sit in the same cells under two transformations. Keys are 128-bit
hashes of the canonical form, kept per problem as a sorted vector (10,000
solutions: 160 KB).

**As built (stage 2)**, where it says more than the above:

- A piece's form is its cells and its **look** (the smallest transformation
  that looks the same, `Voxel::normalizeTransformation`): a piece with cells
  of two colors turned onto the same cells is another solution, as the
  solver places it both ways.
- The mirror twins are asked as the assemblers ask them:
  `mirrorPairs(puzzle, problem, ranges)`, `ranges` true when a part's fewest
  and most pieces differ (assembler 1 then drops mirror images even where a
  piece has no twin), and only where the result mirrors onto itself. A
  Tilted Square problem with `flipPieces` stored off is solved with limits
  on the orientations, without the rotation check: no symmetry there.
  `deepSymmetry` (the solver's `complete`) is not followed: it drops more,
  so the key never joins what such a solve kept apart.
- **What a saved list bears out** (`savedSolutionKeys`): a solve keeps one
  solution of each kind it tells apart, so a list that holds a solution and
  its mirror image was made with mirror images kept, and one that holds
  rotated copies with rotations kept, whatever the stored settings say (a
  file of the original and one the command line solved store none; the
  fixture `SolidSixPieceBurrs.xmpuzzle` is such a file: 314 solutions saved
  with mirror images kept, 179 without). The solutions of two problems are
  compared under what the two lists bear out **together** (`commonSymmetry`
  of the two `SavedSolutionKeys`, `MergeSolutionKeys::symmetry`; audit B,
  B3): what both problems' settings say, less every symmetry under which
  any two solutions of the two lists would become one, both in one list or
  one in each. So a merge never thins a list, and never joins two solutions
  that either solve kept apart: a default merge never loses a solution.
  - Until audit B each list was read alone, and the two compared under
    what both bore out. Mirror twins split between the files then became
    one: of the burrs' solutions 1 and 2, one in each file, the list said
    "the same 1 solution", and A with 0 and 1 merged with B's 2 kept 2 of
    the 3. Now they read "here 1, there 1; 0 in common" and the merge has
    both; the same of two rotated copies.
  - Merged again there is nothing to do: the merged list holds every
    solution of both, so it and B's bear out what A's and B's did, B's are
    all in it under that symmetry, and none is the fuller copy of another
    of A's (no key is shared by two solutions that differ). The other way
    round gives the same list. The property test compares the keys as they
    are now: the merged list's are those of both, no more and no fewer.
  - The price would be a solution kept twice, where two solves that both
    drop such copies kept another copy each. Solves of this program do not,
    whatever their settings: the matrix (its symmetry breaker and pivot)
    is the problem's alone, every solve puts the hotspots at the same
    place first (`SolveSession`), and of the copies of a solution the one
    kept is the smallest by `Assembly::compare` under that pivot; mirror
    images kept only takes the mirrors out of that comparison, rotations
    kept takes it away, and the complete check adds to it. So with copies
    dropped a solve keeps the very copy the solve that keeps them holds
    (`checkAgainstSolver` on every grid, and the complete check on
    `DemoPieceGenerator.xmpuzzle`; on every fixture a solve finishes on in
    a few seconds: 48 problems, 13 with mirror images and 9 with rotated
    copies dropped). Nor did the original keep another copy: a solve here
    of each fixture problem with saved solutions (44) keeps the file's own
    copies, the burrs' 179 among them, and `just regress-text` pins the
    copy (the assemblies it prints). A file of a program that keeps
    another copy would bring each such solution a second time ("0 in
    common"), never lose one.
- The states of a take-apart and of a path are places of the pieces'
  hotspots too (not steps from the assembly), so the path key takes each
  state's place through the piece's cells there, and the rebasing
  (`SolutionRebaser`) moves the states' places with the placements. A
  stacking disc is placed by its center wherever its shape's hotspot is
  (`stacking::ensureHotspot`), so stacking solutions need no rebasing.
- A solution "no longer fits" (`SolutionKeyer::fits`, `staleB`) when it has
  not one placement for each piece, a part has fewer pieces placed than its
  fewest, a piece lies off the result's cells or on another piece's, or (but
  on a sliding board) a cell the result must have filled stays empty.

### The game

Per matched problem: the two `<play>` texts, as bytes. Equal: `equal`.
One side only: `onlyA` or `onlyB`. Both and different: `different`, with
the move counts in the detail (the page words them with `savedGameMoves`:
the page is the one that reads a game, decision 0039). One problem keeps one
game, so the choice is `keepA` or `takeB`, never both; "the longer game"
is no rule (a shorter game can be the further one). A, here, is **the
page's** games (`PlaySource.toSave()`), sent with the call, not the engine's
copy, which is the file's as opened.

### Notes

The comment text and its popup flag: equal or `different`; choices
`keepA`, `takeB`, `join` (A's, a blank line, "From Bob.xmpuzzle:", B's).

## The list of differences

### The model

New `core/shapelogic/app/merge.h` (namespace `sl::app`):

```cpp
enum class MergeSection : std::uint8_t {
  Shapes, Colors, Pictures, Problems, Solutions, Games, Notes, Settings,
  PausedSolves, RodSets, Other };
enum class MergeStatus : std::uint8_t { OnlyA, OnlyB, Equal, Different };
enum class MergeChoice : std::uint8_t { KeepA, TakeB, KeepBoth, Union, Join, Add, Skip };

struct MergeItem {
  std::uint32_t key;              // stable within one plan
  MergeSection section;
  MergeStatus status;
  std::optional<Id> a, b;         // the part in A, in the side document
  std::optional<std::uint32_t> parent;  // a problem's solutions, game, settings, paused solve
  std::string subject;            // "Shape “Heart”", "Problem “Board 2”", "Color C3"
  std::string detail;             // "3 cells differ", "here 3 solutions, there 5; 2 in common"
  std::vector<MergeChoice> choices;
  MergeChoice choice;             // the default
  std::vector<std::uint32_t> needs;
  struct Counts { std::uint64_t onlyA = 0, onlyB = 0, common = 0, staleB = 0; };
  std::optional<Counts> solutions;
  std::vector<std::string> warnings;  // "B's solve is paused; its levels are in Bob's cache"
};

struct MergePlan {
  std::uint64_t revisionA;        // the open document's revision it was made at
  std::string otherName;          // "Bob.xmpuzzle"
  std::vector<MergeItem> items;
  std::optional<std::string> refusal;  // grid or tray differ: nothing can be merged
  // the maps (B's places to A's) and each problem's solution keys, for apply
};

struct MergeChoices { std::map<std::uint32_t, MergeChoice> byItem; };

struct MergePreview {             // also the dry run
  std::string summary;            // "Adds 3 shapes, 2 problems, 41 solutions, 1 game; ..."
  std::vector<std::uint32_t> pulledIn;   // needs added to what was chosen
  std::vector<std::string> renames;      // "Problem “Board 1” from Bob.xmpuzzle becomes “Board 1 (Bob)”"
  std::vector<std::string> replaces;     // what of A a takeB replaces
  std::uint32_t differencesLeft = 0;
};

[[nodiscard]] Result<MergePlan> mergePlan(const Document& a, const Document& b,
                                          std::string_view otherName,
                                          const std::vector<Document::PlayState>& pageGames);
[[nodiscard]] Result<MergePreview> mergePreview(const MergePlan&, const MergeChoices&);
```

and the command `Document::applyMerge(const Document& other, const
MergePlan&, const MergeChoices&) -> Result<MergeOutcome>` (below).

### Sections and items

| Section | One item per | Status `different` when | Detail (examples) |
|---|---|---|---|
| Shapes | shape match or shape of one file | content or attributes differ | "3 cells differ"; "renamed: “Heart” / “Heart 2”"; "picture changed" |
| Colors | color | RGB differs at the same place | "#C80000 here, #0000C8 there" |
| Pictures | picture of one file | (never: bytes decide) | "340 KB, shown by Shape “Cat”" |
| Problems | problem match or problem of one file | definition, name or settings differ | "pieces changed (Heart 1 to 2)"; "uses Shape “Heart”, which differs"; "matched by content (the uids differ)" |
| Solutions | matched problem (child of its problem item) | the key sets differ | "here 3, there 5; 2 in common"; "there 12 found on a grid of 2 (optimized paths)"; "2 of there's solutions no longer fit their pieces" |
| Games | matched problem with a game on either side | the texts differ | "here 34 moves, there 61 moves" |
| Settings | matched problem whose stored Solver settings differ | always | "Solver: nested slides on here, off there" (the names as the settings store them) |
| Paused solves | matched problem paused on either side | — | "there: paused 98 moves deep; its levels are in the cache of the computer that ran it: not carried here" |
| Notes | the notes | text or popup differ | "changed in both" |
| Rod sets | rod set | rules differ at the same place | "rods 3 here, 4 there" |
| Other | B's kept unknown XML | it differs from A's | "Bob.xmpuzzle has parts this version does not read: not merged" |

Equal items are listed too (collapsed by default, "12 shapes the same"),
so the user sees that nothing was missed. The engine words every subject
and detail; the app works nothing out.

## Rules where the two disagree

### Defaults

| Status | Choices | Default |
|---|---|---|
| `onlyA` | none (A's parts are never removed by a merge) | stays |
| `onlyB` | `add`, `skip` | `add` |
| `equal` | none | — |
| `different`, shape or problem | `keepA`, `takeB`, `keepBoth` | `keepA` |
| `different`, solutions | `union`, `keepA`, `takeB` | `union` |
| `different`, game, color, rod set, settings | `keepA`, `takeB` | `keepA` |
| `different`, notes | `keepA`, `takeB`, `join` | `keepA` |

So by default the merge **adds** what only B has, **unites** the
solutions, and **keeps** A's version of everything both have but differently.
Nothing of A is replaced unless the user picks `takeB`, and the summary then
says what is replaced.

### Dependencies

- A problem taken from B (`add`, `takeB`, `keepBoth`) needs every shape it
  names, the colors those shapes' cells and its color rules use, the
  pictures the shapes show, and its rod set. A need that is `equal` maps to
  A's part; an `onlyB` need is added with it; a `different` need is
  resolved by the shape's own choice: with `takeB` the problem uses the
  replaced shape; with `keepA`, a problem whose definition differs only
  through that shape cannot use A's version, so the preview says "Problem
  “Board 2” needs Bob.xmpuzzle's Shape “Heart”: it is added as “Heart
  (Bob)”" (a `keepBoth` of the shape, pulled in).
- Solutions of B go only into a problem whose definition, in the merged
  result, equals B's: with `union` or `takeB` on a problem item `equal`, or
  on one `different` whose definition the user took from B. If the user
  keeps A's different definition, B's solutions are not merged into it; the
  solutions item offers them with `keepBoth` on the problem (B's problem
  added beside A's, with its solutions). This is the rule for "a solution
  found against a shape that was edited later": a solution follows the
  definition it was found for, never another.
- Unchecking a need of a checked item unchecks the item; the engine
  resolves needs in `mergePreview` and lists what it pulled in. The app
  follows `needs`; it does not work them out.
- `Document::applyMerge` resolves the needs again and refuses choices that
  contradict them (InvalidArgument naming the item), so the command line
  and the API are as safe as the dialog.

### The results of a matched problem

The results (state, counts, time, `searched`, `searchDepth`, `slideGrid`,
`slideLevelMs`, the paused position) are never mixed: they come whole from
**the results source**; only the saved solutions are united.

| A | B | Results source | Saved solutions with `union` |
|---|---|---|---|
| nothing | nothing | — | — |
| results | nothing | A | A's |
| nothing | results | B (the paused position too) | B's |
| Solved | Solved | A | A ∪ B |
| Solved | paused or Unknown | A | A ∪ B (B's position dropped) |
| paused or Unknown | Solved | B | A ∪ B (A's position dropped; see paused solves) |
| paused | paused | A, or B with `takeB` on the paused item | the source's only: two positions cannot be merged, and a run carried on from one would find the other's solutions again as new ones |
| Unknown | Unknown | A | A ∪ B |

- The counts stay the source's, but never below the saved list: when the
  union holds more solutions than `getNumSolutions()` says, the count is
  raised to it and the detail says so ("here counted 5 solutions; the merge
  keeps 7").
- `Problem::getSolutionsWithRotations()`: A's or B's (a rotation-aware set
  reads classic solutions too, `State` without `dt`).
- B's solutions keep their assembly and solution numbers and their
  preserved XML; they get A's next ids (a new `Problem::adoptSolution`,
  which `assignSolutionIds` and `touchSolutions` follow), and go after A's.
- A solution of B that no longer fits its pieces in B already (a stale
  solution of an Unknown problem) is kept as it was and counted in the
  detail ("2 no longer fit"), never dropped silently and never "repaired".

### Paused solves: what can be merged, honestly

- An assembly puzzle's paused position is in the file: the source's
  `<assembler>` and `<pending>` come with its results and carry on here.
- A sliding or stacking search is in the cache folder of the machine that
  ran it. The merge moves no folder. With B's paused results the problem is
  paused here with B's counts; its folder is found only when it is on this
  machine under the same name (same uid and definition: `problemKeyOf`,
  `fingerprintOf`), which is the case when both copies ran on this
  computer. Otherwise Continue starts over, and the existing checks say so
  first (`Document::continueStartsOver`, `slideCarryPlan`, and the Resume
  work on this branch, whose words are not changed). The Paused solves
  item says it in advance: "there: paused 98 moves deep. Its levels are in
  the cache of the computer that ran it; to carry it on here, export it
  there (File ▸ Export ▸ Paused Solver State) and import it here."
- Two paused searches of one problem cannot be merged: one position is
  kept (A's by default), the other is dropped from the merged file. Its
  folder, if on this machine, is shared (same name) or orphaned; the
  merge deletes nothing.
- A problem added with `keepBoth` beside A's has a new uid
  (`renewUid`, as `copyDefinition` gives), so its searches are its own; a
  paused sliding or stacking position of it would name a folder it no longer
  owns, so it is added with its solutions and state Unknown
  (`Problem::makeUnknown`), and the detail says so. An assembly puzzle's
  copy keeps its position (it is in the file, not named by the uid).

### Grids

- Two files on different grids: refused ("This puzzle is on the Bricks
  grid and Bob.xmpuzzle on the Sliding grid: only puzzles on the same grid
  can be merged").
- All assembly grids (bricks, prisms, spheres, rhombic, tetra-octa,
  hexagonal, cairo) go through the same code (stages 1 to 3).
- Sliding (stage 4): B's boards added are moved above the pieces
  (`Document::boardsAbovePieces`), numbered again
  (`sliding::renumberStartGoalShapes`), the problems' parts synced
  (`sliding::syncSlidingParts`, which `Document::syncSliding` calls); a
  merge that would put a shape with a start or goal past place 255
  (`SlideMarks::kMaxMark`) is refused for the problems that need it, before
  anything changes.
- Stacking (stage 4): rod sets matched and mapped; disc references mapped.
- Tilted Square (stage 4): equal trays or refused; shape 0 is the board in
  both and is matched to itself.

**As built (stage 4)**, where it says more than the above (`app/merge.cpp`,
`app/merge_apply.cpp`; no file added, nothing changed in the solver or the
file format):

- **Boards and pieces.** A board (a sliding start/goal shape, a tilted
  tray's board) is matched only with a board, at every step of the
  matching (`MergeItemData::board`). A board of B added keeps `sg:<n>:`
  before the user's part of its name: the user's part is what collides
  and is renamed ("Tray (Bob)"), the number is its place among the boards.
- **The order.** A merge that on the sliding grid adds a shape or a
  problem, replaces a shape's cells, a board or a problem's definition
  ends as every sliding edit does, `Document::syncSliding` (boards above
  the pieces, numbered, the parts following the starts and goals). What
  the merge knows by place follows the shapes' ids to their new places
  (`slidingOrder`), and every problem must be after it what it was before
  (its board, its parts with their counts, its starts and goals by shape
  id, the number of its solutions, its state: `slidingText`): if not, the
  merge is put back ("not applied"). The general verification then runs on
  the puzzle in its final order. Shapes moved, so `lastChange()` names no
  part (the lists themselves changed).
- **The 255th place.** The list works out where every shape would stand
  with everything added (`slidingRoom`; only when the two puzzles together
  could pass 255 shapes). A board that would move a piece with a start or
  a goal past the 255th place has no choice and says why ("cannot be
  added: a board goes above the pieces, and Shape S254, which has a start
  or a goal here, would move past the 255th place in the list, where a
  shape can have none"); a problem with a start or a goal of a piece that
  would stand past it has none either ("has a start or a goal of Shape
  “Bar”, which would stand past the 255th place in the list here: only the
  first 255 shapes can have one"), and neither has one that needs such a
  board. The rule is on the safe side: it counts every board and piece
  that could be added, and a start or a goal a replaced problem would lose
  still counts. The merge checks the resolved choices again before
  anything changes (`slidingPlaces`, InvalidArgument).
- **A piece or a board of other cells, taken in place.** A piece: the
  starts and goals of A's problems that are not the piece as B draws it go
  (`sliding::dropChangedStamps`, as after an edit of the piece); the list
  names the problems (`MergeItemData::unmarks`), the dry run says "its
  starts and goals of <Shape> go", and the merge refuses to drop one the
  list did not name. A board: A's problems on it keep the starts and goals
  that fit at the same cells of the board as replaced and lose the others
  (`sliding::beginBoardEdit`, `applyBoardEdit`, as a board edited;
  `MergeItemData::refits`); the notes name what went.
- **A rod set replaced** (`takeB`): its name and rules in place. Where the
  rules differ (`contentDiffers`), A's problems on it get their stacks
  for the new rod count (`stacking::syncMaps`), keep their solutions and
  lose their counts (`definitionChanged`), as the dry run says; the
  verification compares the rod set with B's.
- **The name of a saved search** (`searchNameOf`): a sliding search's is
  made of the problem's uid, its board with the starts and goals as place
  numbers, and its parts in order; a stacking search's of the uid, the rod
  set's rules, the discs and the stacks. So a board added, which moves
  every piece one place down, gives every paused sliding problem of A
  another name, and Continue would start over. Where A has such a
  problem, a board only B has is **left out unless chosen** (default
  `skip`, with the words below), and so is a problem that needs it; a
  board that can be added beside A's (`keepBoth`) carries the same warning.
  When it is chosen all the same, and wherever a paused problem's name is
  not the one its search was saved under once the merge is done,
  `MergeOutcome::notes` says so ("…: its paused search is saved under the
  name the problem had before the merge (its pieces moved in the list):
  Continue starts over; undo the merge to carry the search on"; "…: the
  search paused in Bob.xmpuzzle is saved under another name than the
  problem has here: Continue starts over"). Undo gives the name back.
- **The hole limit.** A sliding solve sets its problem's hole limit from
  the board and the pieces (`sliding::syncMaxHoles`), so a copy solved or
  paused once has one and a copy never solved has none. On the sliding
  grid `app::problemDefinitionText` leaves it out: the two are the same
  problem, and their solutions are united. (Stage 3's sliding test made
  both copies from a solved one and did not meet it.)
- **Tilted Square.** Stage 1 already refuses other trays and stage 3 adds
  pieces and problems; the board is matched with the board at every step
  now, and the tests cover both.

The words of the Paused solves items on the sliding and stacking grids
(an assembly grid keeps "Its position is in the file: it is carried on
here when its results are kept."). *Where* is: "The saved search of the
solve paused there is in the cache folder of the computer that ran it,
under a name made of the problem’s uid and its definition (its board with
the starts and goals, its pieces and their places in the list), not in the
file." (stacking: "(its rod set’s rules, its discs and its stacks)").

| Case | Words |
|---|---|
| Paused there, not solved here, the same name here | "With its solutions taken, the problem is paused here as it is there." Then *where* + " The problem goes by the same name here, so Continue carries the search on where this computer holds it, and starts over where it does not (it says so first). To carry it on here from another computer, export it there (File ▸ Export ▸ Paused Solver State) and import it here." |
| The same, another name here | *where* + " The problem goes by another name here (the two problems have different uids \| its pieces stand at other places in the list \| its discs stand at other places in the list), so Continue starts over here (it says so first); the search itself is carried on from Bob.xmpuzzle." |
| Paused there, solved here | "This puzzle’s solve of the problem is finished: its results are kept, and the position paused there is not taken." |
| Paused here, solved there | "Bob.xmpuzzle’s solve of the problem is finished: with the solutions united the problem is solved here, and the position paused here is dropped from the file (its saved search stays in the cache folder: nothing is deleted)." |
| Paused here only | no warning |
| Paused in both, other positions (`keepA`, `takeB`) | "Two paused searches cannot be merged: one position is kept, with its counts and its solutions, and the other is dropped from the merged file. No saved search is moved or deleted." Then *where* + the same-name or other-name words |
| Paused in both, the same position | detail "the same position: paused 98 moves deep", no warning |
| The problems differ, paused there | "The problems differ, so a position stays with its own problem: Bob.xmpuzzle’s is paused here where its problem is taken in place of this one." Then *where* + " Continue carries the search on where this computer holds it under the name the problem has here, and starts over where it does not (it says so first)." |
| Paused there, and the problem can be added beside this puzzle’s | also "Added beside this puzzle’s (keep both), the problem is a copy with a uid of its own, which no saved search is named for: it is added with its solutions, as not solved." |
| A paused problem only there (on its Problems item) | "Its solve is paused there: added, it is paused here too. " + *where* + " Continue carries the search on where this computer holds it under the name the problem has here, and starts over where it does not (it says so first)."; or, its uid naming another problem here: "Its solve is paused there, and its uid names another problem here: it is added under a uid of its own, which no saved search is named for, with its solutions, as not solved." |
| A board only there, a sliding problem paused here (on its Shapes item) | "Added, it goes above the pieces, and every piece moves one place down the list. A paused sliding search is saved under a name made of its pieces’ places: Problem “Board 1” would no longer find its saved search, and Continue would start over. Left out unless chosen." |

### Places, order and names

- A's lists stay as they are. Shapes, colors, pictures, rod sets and
  problems taken from B are appended in B's order (on the sliding grid the
  boards then move above the pieces, as every sliding edit does).
- A name of B that A uses for another part gets " (<B's stem>)" ("Board 1
  (Bob)"); on a board, the user's part of `sg:<n>:<name>`
  (`sliding::setStartGoalUserName`). The preview lists every rename.
- `takeB` replaces A's part in place (its place and id stay; the problems
  that use a replaced shape follow it, and those of A whose definition
  changes by it lose their counts as any shape edit does: the preview says
  "Problem “Board 3” uses Shape “Heart”: its 4 solutions stay, its counts
  go (as after any edit of the shape)").

### Remapping B into A

Every number of B that names a part is mapped before it enters A:

| Field | Map |
|---|---|
| `Part::shapeId`, result, goal | shape map |
| `SlideMarks` marks (place + 1) | shape map |
| `DiskRef::shapeId` in start and goal stacks | shape map |
| color rules `(pc-1) << 16 \| (res-1)` | color map, both halves |
| a voxel's cell colors | color map |
| `ShapeImage::id` (pictures and border pictures) | picture map |
| `getRodSetId()` | rod set map |
| solutions: placements | unchanged when the shapes' hotspots are equal; else **rebased**: the position moved by the difference of the two hotspots under the placement's transformation, and the result checked against B's cell form (a mismatch: that solution is not merged, and the detail counts it) |

New model helpers do it: `Problem::remapShapes(std::span<const unsigned
int>)`, `Problem::remapColors(...)`, `Problem::remapRodSet(...)`,
`SlideMarks::remap(...)`, `Voxel` cell colors through a map, each with its
unit test.

**As built (stage 3)**, where it says more than the above
(`app/merge_apply.cpp`, `Document::applyMerge`, `MergeOutcome`):

- **Refusals.** The list is of one state of each puzzle
  (`MergePlan::revisionA` and the new `revisionB`); a choice said outright
  that the needs overrule is refused, not overruled (InvalidArgument naming
  the item and the one that needs it), so a caller that sends every choice
  sends the resolved ones (`MergePreview::resolved`). A list that is not of
  these two documents (its maps and places do not fit them) is
  InvalidArgument. The 63 colors are the list's to refuse (it offers no
  choice for a color that does not fit); the merge checks the count again.
- **Order and names.** The parts come in the list's order (colors, shapes
  with their pictures, rod sets, problems with their settings, solutions,
  results and games, notes). A part of B added keeps B's uid (a shape's, a
  problem's), unless it is added beside A's (`keepBoth`: a new uid, no
  saved states) or A holds the uid already. A shape taken in place keeps
  A's uid and history, and A's hotspot when its cells are the same; a
  problem taken in place (its definition differs) keeps A's id and gets
  B's uid, its solution ids counting on from A's (`countOnFrom`).
- **A shape replaced under A's problems** leaves their solutions and takes
  their counts (`Problem::definitionChanged`), as the preview says. (An
  edit of the shape by hand removes the solutions; the merge keeps them as
  the plan says, stale as a file of another program's may hold them.)
- **Colors.** A color added gives every problem of A the rule "on itself",
  as Add color does; a problem taken from B gets that rule for each color
  only A has. Since audit A a problem both have gets B's rules of the
  color added in place of that one (`bringRules`), and the color's item
  says so ("; with its color rules in 1 problem both have"). Under names (`io::PlaceNames`) the color rules are written in
  the names' order, so two puzzles with the same colors at other places
  give the same definition text (they did not before: found here).
- **Results** as the table says; where it says nothing: a paused solve
  beside a problem edited since (Unknown) is the results source, and the
  solutions are united. With both paused the solutions item has no choice:
  the Paused solves item decides (`keepA`, or `takeB`: B's position, counts
  and solutions, A's that B lacks removed), and only when the two
  definitions are the same. Two paused problems whose results are the same
  to the last number (two copies of one file) are `equal`. A solution both
  have is kept in the copy with more of its take-apart (B's replaces A's in
  its place, under a new id). Since audit A the solutions item is `equal`
  only when a merge would change nothing: the same keys, no fuller copy
  in B, and results that rank the same (Solved over paused over edited
  since over never solved; `resultsRank`), so a solve paused there beside
  a problem edited since here with the same saved solutions is `different`
  ("; paused there, not here") and its position comes by default.
- **Counts.** After solutions were added, the solutions counted are raised
  to the saved ones with a take-apart and the assemblies to the saved list
  (not on the sliding and stacking grids, whose solves count one assembly a
  start); `MergeOutcome::notes` says so.
- **Hotspots.** B's solutions are moved to A's hotspots
  (`SolutionRebaser`). A piece of A whose hotspot is not where a solve puts
  it and that no solution of A is placed by gets it there first (as the
  next solve would do without moving the saved solutions): the shape is
  part of the step.
- **Games.** A game the merge sets is part of the merge's undo step (a new
  snapshot kind, the one exception to decision 0039's "beside the
  document"), and its problem is told as changed; `MergeOutcome::games`
  lists the problems. The step also records the other file's name and the
  solution ids brought by problem (`Step::merge`), for stage 8's words.
- **Verification.** Before the step is kept: each shape taken has B's
  cells and colors (by RGB), each problem taken or united into has B's
  definition over the parts as they stand in A (a problem united into,
  over the parts the list paired: a shape or a rod set kept beside A's is
  a copy the problem does not name; audit A), each solution taken has in
  A the key it has in B, each united list holds every key of both. The
  check reads the two puzzles, not the list's maps alone, so a list whose
  maps are wrong fails it (the tests send such lists: no hook in the core).
- **Left to stage 4** (built since: "As built (stage 4)" under "Grids"):
  stage 3 refused, before anything changed (Unsupported, `laterStage`), on
  the sliding grid a shape or a problem added, a shape's cells, a board or
  a problem's definition replaced, and a rod set replaced. A rod set and a
  stacking problem added go through the general code; a paused sliding or
  stacking problem added beside A's is made Unknown.

## Where the work goes

### Engine-side merge into the open document (recommended)

| | Merge into the open document, one undo step | Write a new file from the two |
|---|---|---|
| What the user sees | the result at once, in the app; Undo takes it all back | nothing until the new file is opened |
| Safety | A's file on disk untouched until Save; the rescue copy covers a crash | A untouched in memory too |
| "Save the combined file" | File ▸ Save As (or Save, onto A's file) | done |
| Play games | needs the page told (stage 8) | the new file opens and the page reads them (`readSaved`) |
| Unsaved-changes list | the merge is an unsaved change (below) | none |
| The command line, the tests | the same core call on two documents, then `save` | the same |

**Recommended: into the open document, as one undo step**, labeled "Merge
“Bob.xmpuzzle”". The user checks the result in the app before any file is
written, Undo is the way back, and the command line does the same thing on
documents it opens (then writes `--out`). A "write a new file" button can be
added later on the same core call (open point 1).

### The core

- `core/shapelogic/app/merge.{h,cpp}`: the plan (matching, items,
  defaults, needs, wording) and the preview; reads both documents through
  `Document::puzzle()` (refused while either is solving, so no problem is
  being written).
- `core/shapelogic/app/merge_keys.{h,cpp}`: the solution key (cell form,
  symmetry, paths), the shape content key, the problem definition text.
- `core/shapelogic/app/merge_apply.cpp`: `Document::applyMerge`, a
  Document command like the others: `checkNotSolving()`, a `StepGuard`,
  the snapshots (`touchAppendedShape` and `touchAppendedProblem` for each
  added part, `touchShape` and `touchProblem` for each replaced or united
  one, `touchNotes`, `touchColor`; `touchWhole` when colors are appended
  or on the sliding grid, where `syncSliding` takes it anyway), the remaps,
  the needs, then **verification**: every part taken from B is keyed again
  in A and compared with what the plan expected (shape content, problem
  definition, each merged solution's key); on any mismatch the guard does
  not commit, and "a command that does not commit … has what it changed put
  back" (`document_internal.h`): the merge is refused with what failed.
  `lastChange_` names every shape and problem changed (`kChangeShapes |
  kChangeColors | kChangeProblems | kChangeSolutions | kChangeNotes |
  kChangeRodSets` as they apply).
- `io`: one function, the text of a problem's definition without its
  results, beside `writeProblem` (docs/PLAN_FINISHED/CHANGES-SINCE-SAVE-PLAN.md stage 1
  plans the same function; whichever is built first adds it, the other
  uses it).
- The plan is valid only for the revisions it was made at: `applyMerge`
  refuses a plan whose `revisionA` is not A's revision (InvalidState: "The
  puzzle changed since the list was made: make it again").

### The API (stage 6)

New area `api/merge.json`, handlers in `engine/methods_merge.cpp`
(`addMergeMethods`), following api/README.md "Adding a method":

| Method | Params | Result | Notes |
|---|---|---|---|
| `merge.open` | `{path}` or `{data, name}` | `{name, grid, shapes, problems, solutions}` | Reads B into the side document (`Document::open` or `openBytes`); replaces an earlier one. `io_error`, `parse_error` as `document.open`. B is only read. |
| `merge.plan` | `{play?}` (the page's games, `PlayList`) | `MergePlan`: `{revision, otherName, refusal?, items: MergeItem[]}` | `invalid_state` while A solves ("pause first", decision 0011). |
| `merge.preview` | `{choices: [{item, choice}]}` | `MergePreview` | The dry run; no change. |
| `merge.apply` | `{choices, play?}` | `{revision, summary, added: {shapes, colors, pictures, problems, solutions, games}, replaced: {...}}` | One undo step, then `document.changed`. `invalid_state` while solving or for a stale plan. |
| `merge.close` | `{}` | `{}` | Drops the side document and the plan. |
| `merge.shapeMesh` | `{shape, …}` as `shape.mesh` | as `shape.mesh` | A shape of B for the detail pane (`Document::shapeMesh` on the side document). |

- `State` (`engine/engine.h`) gains `std::optional<app::Document>
  mergeSide`, its name, and the plan; `replaceDocument` drops them (a plan
  of the old document is no plan of the new).
- Enums `MergeSection`, `MergeStatus`, `MergeChoice` get their `Names`
  tables in `engine/convert.{h,cpp}` and rows in
  `tests/unit/engine/test_api_tables.cpp`.
- No new event: the plan is a reply; the change is `document.changed`.
- The web main process checks paths a page names
  (`web/src/main/path-grants.ts` `PATH_PARAMS`): `'merge.open': ['path']`
  is added, so a page can only name a file its dialog gave.

### The command line (stage 5)

```
shapelogic_cli --merge B.xmpuzzle [--out C.xmpuzzle] [--prefer a|b]
               [--solutions union|a|b] [--json] A.xmpuzzle
```

- Opens A and B as documents, makes the plan, applies the default choices
  (or `--prefer b`: `takeB` on every `different` item; `--solutions`), and
  writes `--out` (never A or B: refused when `--out` names either). Without
  `--out` it is the dry run: the report alone.
- The report: per section the items with their status, choice and detail,
  then the summary line; `--json` gives the plan and the preview as the
  API's JSON (one writer for both, `merge.h`'s, so the CLI's tests check
  the engine's words too).
- Exit 0 merged (or dry run), 1 refused (grids, trays), 2 usage.
- Lives in `cli/main.cpp` (the mode), `cli/options.{h,cpp}` (`--merge`,
  `--out`, `--prefer`, `--solutions`), and a small
  `cli/merge_report.{h,cpp}` for the text.

### The app (stages 7 and 8)

**File ▸ Merge 2 Puzzle Files…** (`web/src/main/menu.ts`, after Save As, `doc`
enabled, off while solving), command `mergePuzzle` (an `AppCommand` in
`web/src/engine/app-bridge.ts`, handled in `web/src/renderer/shell/app.ts`).
It is not a command that replaces the document, so it is not in
`command-gate.ts`'s `DOCUMENT_COMMANDS`.

1. `this.app.chooseOpen('puzzle')`, then `merge.open {path}`; a refusal
   (grids) is said in a dialog and the merge ends.
2. `merge.plan {play: store.playSource?.toSave() ?? undefined}`.
3. The dialog (`openDialog`, wide; new `web/src/renderer/shell/merge.ts`
   and `merge.css`), titled "Merge “Bob.xmpuzzle” into “Abe 1 to 8 Heart”":

```
Merge “Bob.xmpuzzle” into this puzzle
Show: [All] [Different] [Only in Bob.xmpuzzle] [Only here] [Same]     [Select all] [Select none]

▾ ☑ Shapes (2 to add, 1 different, 12 the same)
    ☑ Shape “Rook”                     only in Bob.xmpuzzle: add
    ◐ Shape “Heart”                    3 cells differ          [Keep this puzzle's ▾]
▾ ☑ Problems (1 to add, 1 different, 2 the same)
    ☑ Problem “Board 4”                only in Bob.xmpuzzle: add (needs Shape “Rook”)
    ▾ Problem “Board 1”                the same
        ☑ Solutions                    here 3, there 5; 2 in common   [Unite ▾]
        ☑ Game                         here 34 moves, there 61 moves  [Keep this puzzle's ▾]
        ⓘ Paused solve                 there: paused 98 moves deep; its levels are in the
                                       cache of the computer that ran it: not carried here
▸ Colors (all the same)
▸ Notes (changed in both)                                          [Keep this puzzle's ▾]

┌ Detail ───────────────────────────────────────────────────────────┐
│ Shape “Heart”: here 4×3×3, 30 cells; there 4×3×3, 31 cells.       │
│ [picture here]   [picture there]                                   │
└────────────────────────────────────────────────────────────────────┘
Adds 2 shapes, 1 problem, 3 solutions, 1 game; leaves 2 differences as they are.
                                            [Cancel]  [Merge]
```

- A tree with a checkbox per section and item (tri-state on a section);
  each `different` item has a choice control naming the files ("Keep this
  puzzle's", "Take Bob.xmpuzzle's", "Keep both"); `onlyA` and `equal` items
  have none (shown, grayed). Filters and Select all / Select none change
  the choices of the items shown. The tree's state (sections, tri-state,
  filters, choices to `{item, choice}`) is a DOM-free module,
  `web/src/renderer/shell/merge-tree.ts`, unit tested.
- The detail pane: the engine's subject and detail; for a shape, the two
  pictures (A's by `shape.mesh`, B's by `merge.shapeMesh`) drawn as the
  shape list draws its thumbnails; for a problem, its counts. Pictures only
  for the item selected (cheap).
- The summary line is `merge.preview`'s, asked again (coalesced) after each
  change of a choice; Merge is the default button, named in its tip what
  it adds and replaces.
- Merge: `merge.apply`, wait for its revision (decision 0012), close the
  dialog, `merge.close`, flash "Merged “Bob.xmpuzzle”: 3 solutions added.
  Save As to keep the combined file under a new name; Undo takes the merge
  back." Cancel: `merge.close`.
- A solve starting while the dialog is open (another window cannot start
  one in this document; the Solver tab is behind the dialog) cannot happen;
  a refusal of `merge.apply` is shown as "pause first" (decision 0011).
- With a file another window owns as B: B is read from disk as last saved;
  the dialog says "as last saved" in its title tip (several windows,
  decision 0036).

**Play games** (stage 8): after `merge.apply` and after an undo or redo of
a merge step, the Play workspace must hold the engine's games, or its next
`toSave()` wipes those the merge brought (above). `PlaySource` gains
`reload(): void` (re-read `document.playStates` into `held`, keeping a game
played in the page since for a problem whose engine game did not change),
called by the merge dialog after apply and by the store when a
`document.changed` follows an undo or redo whose step is a merge's (known
from `edit.history`'s labels or a flag the reply carries). This changes
`play/workspace.ts` and `state/store.ts`, so it waits until the Play work on
this branch is committed and is kept small (open point 7).

**The unsaved-changes list** (docs/PLAN_FINISHED/CHANGES-SINCE-SAVE-PLAN.md, built since):
its design compares the saved state's digests with the document, so a merge
is listed by what it changed with no work: shapes and problems added,
solutions above the saved mark. One thing must change: solutions a merge
brought would read "41 solutions found". So `applyMerge` records, in its
step, the merged file's name and the solution ids it added per problem, and
that plan's list words them "41 solutions merged from Bob.xmpuzzle"
(severity lost) instead of "found", with one entry "Merged from
“Bob.xmpuzzle”" heading them. Whichever plan is built second adds this, and
its audit checks it.

**The Resume dialog work on this branch** (`resume-text.ts`,
`run-questions.ts`, `dialog.ts`'s new `askChoice` argument) is not
changed: a merged problem whose search is not on this machine meets the
existing checks at Continue.

## Safety: one safe file

1. **Nothing is lost by default.** A's parts are never removed; by default
   nothing of A is replaced; B's solutions are united. A `takeB` is listed
   under "Replaces" in the preview and the summary.
2. **B is only read**: the side document is never saved; `merge.open` takes
   no write; the CLI refuses `--out` onto A or B.
3. **A dry run**: `merge.preview`, the dialog's summary, and the CLI
   without `--out`.
4. **Verified before committed**: `applyMerge` keys what it built and
   compares with the plan; any mismatch puts everything back.
5. **Solutions stay with their problems**: a solution enters only a
   problem whose merged definition is the one it was found for (key and
   definition both checked).
6. **Undo** takes the whole merge back in one step; the undo budget keeps
   the newest step always (`DocumentSettings::undoBytes`).
7. **Idempotent**: merging B into A, then B again, finds every B part
   `equal` or `onlyA` and changes nothing (no step, no revision). Proven by
   a property test.
8. **Symmetric up to order**: merge(A, B) and merge(B, A) with the
   defaults of "add" and "union" (and `keepBoth` on differences) hold the
   same multiset of shape contents, problem definitions with uids, and
   solution keys per problem. Proven by a property test.
9. **Never fewer solutions than the union**: for every matched problem
   with equal definitions, the merged problem's keys ⊇ keys(A) ∪ keys(B)
   with `union`; the keys of the solutions as they are too (audit B, B3:
   the two lists are read together, so no two solutions that differ share
   a key).
10. **Round trip**: every merge in the tests is saved, opened again, and
    planned against itself: everything `equal`.
11. **Refusals change nothing**: grids, trays, colors past 63, marks past
    255, a stale plan, a solve running.

## Scale

| Case | Cost | Answer |
|---|---|---|
| 10,000 solutions a side | keys: per solution the cell form under the result's symmetries (≤ the grid's transformations, `getNumTransformationsMirror`) | a cache of each part's turned cells per (shape, transformation); budget measured in stage 2: the plan of two such copies under 1 s in the release build on the cube grid. Over 2 s, the keys move to a `BackgroundJob` with progress (stage 6 then adds an event); today the request would hold the engine's main thread, which is acceptable only while nothing runs (the merge is refused while solving). |
| 2 MB of pictures | hashes already made at load | compared by hash; bytes shared (`std::shared_ptr<const std::string>`), never copied |
| 200-move sliding paths | a walk of the states | trivial; the key hashes the tree once |
| Memory | the side document is B in memory; the plan's keys 16 bytes a solution; the step's snapshots | `merge.close` and `replaceDocument` drop the side document; targeted snapshots unless colors are appended or the grid is sliding (then one whole copy, within the 512 MiB budget) |
| The list | items: shapes + colors + pictures + problems × 5 + rod sets | bounded by the documents' parts, never by solutions (solutions are one item per problem) |

The difference list is worked out in the engine, never in the renderer
(AGENTS.md: "The engine is the truth").

## Rules for every stage

1. Work only in the worktree stage 0b makes,
   `/Users/colin/git/shapelogic/feature_merge-files` (branch
   `feature/merge-files`, open point 9), never in the main checkout
   (`/Users/colin/git/shapelogic/shapelogic`: the user's app runs from it,
   and saving under `web/src/renderer` reloads its open window), and never
   in `/Users/colin/git/shapelogic/feature_slide-relaxed-switch` (branch
   `feature/resume-dialog`) while it holds the Resume work
   uncommitted. Never read or write outside `/Users/colin/git/shapelogic/`
   and the agent's scratchpad.
2. No test writes in the user's cache folder: every engine or CLI run sets
   `SHAPELOGIC_SLIDE_DIR` and `SHAPELOGIC_PANEX_DIR` to scratch folders
   (`ScratchDir` in unit tests); no saved search of the user's is read.
3. American English; "the user" in repo files; api/README.md "Adding a
   method" for API changes; the engine's changes ready as their own commit
   before the front end's (`Engine: merge.*`); ARCHITECTURE.md edited in
   place (a map line per new file).
4. Tests: `just test` (quick), the new `[merge]` cases and
   `"[app][audit]"`, `ctest --preset dev -R "^(contract|api-docs)"`, ASan on
   the new cases, `just check` on the changed C++ files, `just check-names`,
   `just app-check`, `just app-test`, the e2e specs a stage touches (`npx
   playwright test tests/e2e/<file>` after `npm run build`). Never `just
   gate`, `just test-all` or the whole e2e suite unasked. Tell the user each
   run's expected time first (docs/TEST-SUITES.md).
5. New C++ test cases carry `[merge]` beside their module's tag; each is
   shown to fail without the change it covers where practical, and the
   report says which.
6. Each stage ends ready to commit with the message given: no commit until
   the user asks (CLAUDE.md).
7. A stage that turns out much bigger than written, or needs a change the
   plan does not name (above all in the solver or the file format), stops
   and says so.

## Who runs each stage

| Step | Model | Reasoning | Why |
|---|---|---|---|
| 0b The worktree | Opus 5.5 | low | Git and the builds. |
| L Identity recorded in files (optional, open point 5) | Opus 5.5 | high | A file format addition along clear lines (uids as problems have them, decision 0044); care with duplicates and older versions. |
| 1 Matching and the plan | Fable 5.2 | high | The heart of the feature: every match rule, the wording, the needs; a wrong match merges two different things. |
| 2 The solution key | Fable 5.2 | xhigh | Symmetry, mirrors, hotspots, interchangeable pieces, paths: a key that is too loose drops a real solution as a duplicate; one too strict keeps duplicates. Must agree with the solver's own equivalence on every grid. |
| 3 Applying the merge | Fable 5.2 | high | The one stage that writes A: remaps, results rules, needs, the undo step, verification, the change audit's row. |
| 4 Sliding, stacking, Tilted Square | Fable 5.2 | high | Boards above pieces, mark bytes, `syncSlidingParts`, rod sets, trays, paused searches named by uid. |
| **Audit A** (L to 4) | Fable 5.2, a fresh agent | xhigh | Told nothing of the writers' reports: tries to make a merge lose data, match wrong parts, put a solution on the wrong problem. |
| 5 Command line and fixtures | Opus 5.5 | medium | A mode and a report on stage 1's model; the fixtures made by the engine. |
| 6 Engine and API | Opus 5.5 | high | Plumbing by api/README.md, the side document's life, contract tests, names tables, recordings. |
| 7 The dialog | Opus 5.5 | high | The tree, filters, choices, detail pane, summary, e2e spec. |
| 8 Games and the unsaved list | Opus 5.5 | high | Small but subtle: the page's games after merge, undo and redo; touches the Play workspace. |
| 9 Decision record, docs, guide | Opus 5.5 | medium | Writing in the repo's style from what the stages recorded. |
| **Audit B** (5 to 9) | Opus 5.5, a fresh agent, `/code-review high` | high | A code review and the flows run in the app's e2e specs. |

Fixes after an audit go to a new agent of the model and reasoning of the
stage that wrote the code at issue, never to the auditor or the writer.

## Status

- [x] Stage 0: this plan
- [x] Stage 0b: the worktree (`feature/merge-files`), from main — Opus 5.5, low (from main at 2330008; Resume work kept as tmp/resume-dialog-uncommitted.patch, its worktree removed)
- [x] Stage L: identity recorded in files (optional; open point 5) — Opus 5.5, high (built 2026-12-08: shape uids and `was` on shapes and problems, decision 0044 amended; the [merge] cases in test_puzzle_file.cpp and, for the document's saves, test_unsaved_changes.cpp)
- [x] Stage 1: matching and the plan (core) — Fable 5.2, high (built 2026-12-08: `app/merge.{h,cpp}`, `app/merge_keys.{h,cpp}`, `io::problemDefinitionText`; a shape's uid counts as identity unless both uids are only the hash of place and element, `io::placeMadeShapeUid`; a problem's definition is the same when its text is and its shapes' cells are, a rename aside; the solution key is the stand-in of raw placements; tests in test_merge_plan.cpp)
- [x] Stage 2: the solution key (core) — Fable 5.2, xhigh (built 2026-12-08: `SolutionKeyer`, `solutionSymmetry`, `savedSolutionKeys`, `commonSymmetry` and `SolutionRebaser` in `app/merge_keys.{h,cpp}`; see "As built" under "Solutions: the key"; `staleB` filled; 10,000 solutions of the six-piece burrs keyed in 53 ms and the list of two such copies made in 110 ms, release; tests in test_merge_keys.cpp)
- [x] Stage 3: applying the merge, one undo step (core) — Fable 5.2, high (built 2026-12-08: `Document::applyMerge` in `app/merge_apply.cpp`, `MergeOutcome`, the model's remaps and `adoptSolution`; see "As built (stage 3)" under "Remapping B into A"; the change audit has two rows of it; found and fixed on the way: color rules under names are written in the names' order, and two paused problems with the same results are `equal`; tests in test_merge_apply.cpp)
- [x] Stage 4: sliding, stacking and Tilted Square (core) — Fable 5.2, high (built 2026-12-08: in `app/merge.cpp` and `app/merge_apply.cpp`, no file added; the refusals of stage 3 (`laterStage`) are gone; see "As built (stage 4)" under "Grids", with the words of each Paused solves case; found and fixed on the way: a sliding problem's hole limit, which a solve sets, made a solved copy and a never solved one `different`, so on the sliding grid it is no part of the definition a merge compares; tests in test_merge_apply.cpp, `[merge][sliding]`, `[merge][stacking]`, `[merge][tilted]`)
- [x] Audit A: stages L to 4 — Fable 5.2, a fresh agent, xhigh (2026-12-08: go with fixes; fixed. Seven findings, each a case in test_merge_audit_a.cpp; see "Verdict" under "Audit A: stages L to 4" and the note at the top of "Identity")
- [x] Stage 5: command line and fixtures — Opus 5.5, medium (built 2026-12-08: `--merge`, `--out`, `--prefer`, `--solutions` in `cli/options.{h,cpp}`, `mergeMode` in `cli/main.cpp`, the report in `cli/merge_report.{h,cpp}`; `--prefer` leaves the solutions items to `--solutions` (default union, so no option drops a solution unasked), and `--solutions a` leaves out the solutions only B has, `b` and `union` add them; the merge sends every choice there is to make as the preview resolved it; the fixtures in `tests/data/merge/` with their README, written by `[.merge-fixtures]` in `test_merge_fixtures.cpp`; `test_merge` in `tests/cli/test_cli.py`)
- [x] Stage 6: engine and API — Opus 5.5, high (built 2026-12-08: `api/merge.json`, `engine/methods_merge.cpp`, `State::merge` dropped by `replaceDocument`, the three `Names` tables; `merge.plan` and `merge.apply` take no `play`: the engine holds the Play tab's games (decision 0057), so the page flushes them before the two calls; `merge.apply` takes the choices `merge.preview` takes and resolves them as it does, then hands `applyMerge` every item with choices, so a page cannot send a choice the needs overrule; its reply adds the ids of what came (shapes, problems, solutions by problem, games) and the notes; items name their parts by the API's ids (`a` A's, `b` the side document's, none for pictures); the CLI's `--json` writes the API's fields, checked against the schema in `test_cli.py`)
- [x] Stage 7: File ▸ Merge 2 Puzzle Files… (web) — Opus 5.5, high (built 2026-12-08: `web/src/renderer/shell/merge.{ts,css}` (`Merger`, the dialog), `merge-tree.ts` (DOM-free, `merge-tree.test.ts`), the command `mergePuzzle` in `app-bridge.ts`, `main/menu.ts` and `shell/app.ts`; an item's checkbox is on when it takes something of the other file (off: `keepA` or `skip`), turned on again with the choice picked last, else the default, else the first of union, add, join, takeB, keepBoth; the tree follows only the needs the other file alone has (`add`/`skip`), the engine resolves the rest, and Merge sends `merge.apply` the choices a `merge.preview` of the tree's resolved; the Games section is shown and merged (the engine merges them since stage 6), and `MergeHost.merged` is where stage 8 reloads the Play tab; the dialog's keys are a group of the one table, with no chord of their own (the actions of the rows above), driven by `keymap.e2e.ts`; the title's tip says the other file is read as last saved, always; `web/tests/e2e/merge.e2e.ts`: the cube pair and the sliding pair)
- [x] Stage 8: Play games and the unsaved-changes list (web) — Opus 5.5, high (built 2026-12-08: `PlaySource.reload` (`play/workspace.ts`), the engine's games read again where a merge, its undo or its redo changed them (`GameSender.reread`: those problems take the engine's game, the others keep what the page played), called by `MergeHost.merged` when `outcome.games` is not empty and by `Store.undoRedo` (moved from `shell/history.ts`) around a step whose label is a merge's ("Merge “", `isMergeStep`; the games waiting sent before it); the games merged join the Play tab's question while it is unanswered; an `Engine:` part: the list of changes since the save words solutions a merge still done brought "N solutions merged from Bob.xmpuzzle" (a problem added whole: "added, with N solutions merged from Bob.xmpuzzle"), under a line per file, `ChangeKind::Merge` ("Merged from “Bob.xmpuzzle”: 41 solutions in 2 problems"), from `Document::mergedIds` (the merges' steps); so that a rescue copy lists the same (the change audit's rescue check), its base carries them by place, `kChangeBaseVersion` 3 (`Document::mergedCarried_`); Don't Save's tooltip leaves the merge's line out; tests in test_merge_apply.cpp, the contract suite, game-sender.test.ts, store.test.ts, changes-text.test.ts and merge.e2e.ts)
- [x] Stage 9: decision record, docs, guide — Opus 5.5, medium (built 2026-12-08: `docs/decisions/0058-merging-puzzle-files.md`, written from the stages as built (stage L, the matching after audit A, the key and what a saved list bears out, the defaults, the games in the merge's step, paused searches, the API without `play`, the list of changes and `kChangeBaseVersion` 3, what was left); decision 0039 amended (a merge's games are in its step), 0044 and 0057 linked to it; `docs/ARCHITECTURE.md`'s `app` rules (a merge is one undo step, verified, the other document only read); `docs/webui-spec.md` §1 (the menu item and the dialog), §6 (the dialog's keys) and §7; the guide's new page `merging-files.md` (in the sidebar after Exports) with a screenshot of the dialog (`merge-dialog.png`, the new case "the merge dialog" in `web/tests/docs/guide-pages.docs.ts`, taken alone), `command-line.md` (`--merge`, the mode, the options, the report, the exit codes), `getting-started.md` (a section and a link) and `keyboard-shortcuts.md` (the dialog's keys); `just site-build` passes but for the demo's hash, stale since stage 6's `api/` change: `just site-demo` at the release)
- [x] Audit B: stages 5 to 9 — Opus 5.5, a fresh agent, `/code-review high` (2026-12-08: go with fixes; fixed. Ten findings, B1 to B10: the core's are cases in test_merge_audit_b.cpp, the web's in merge-audit-b.test.ts, the flows in merge-audit-b.e2e.ts; B3 changed stage 2's rule, the two lists of solutions read together; see "Verdict" under "Audit B: stages 5 to 9" and "As built (stage 2)" under "Solutions: the key")

## Order, and what can be built apart

```
0b first, then:
L (optional, any time; best first) ─┐
1 ──> 2 ──> 3 ──> 4 ──> Audit A ──> 5 ─────────────────────┐
                                └─> 6 ──> 7 ──> 8 ──> 9 ──> Audit B
```

- 1 and 2 can be built side by side by two agents: 2 needs only the
  definition text and the shape map's type, which 1 declares first (an hour
  of 1 before 2 starts). 3 needs both. 4 needs 3.
- L touches the file reader and writer (voxel `uid`, problem `was`), not
  the merge; built first, stage 1 matches by shape uid where both files
  carry one, and by content otherwise.
- After audit A, 5 (CLI, `tests/data/merge/`) and 6 (engine, `api/`) touch
  no file in common: two agents at once. 7 needs 6's methods (or the fake
  engine's recordings 6 makes). 8 needs 7 and the Play work on this branch
  committed. 9 can draft after audit A.

| Stage | Files (about) | Lines (about) | Risky part |
|---|---|---|---|
| L | 6 | 600 (300 tests) | duplicates after an older version copies the attribute; history bounds |
| 1 | 6 | 1,900 (900 tests) | shape matching by role; definition text with remaps |
| 2 | 3 | 900 (500 tests) | the key against the solver's equivalence on every grid; hotspot rebasing |
| 3 | 8 | 1,500 (800 tests) | remaps; results rules; verification; snapshots |
| 4 | 4 | 700 (500 tests) | `syncSlidingParts` after appending boards; mark bytes |
| 5 | 6 | 700 (250 tests, fixtures) | none beyond the usual |
| 6 | 9 | 900 | the side document dropped at every replace |
| 7 | 9 | 1,300 | the tree's tri-state and needs; the detail pictures |
| 8 | 4 | 250 | games after undo and redo |
| 9 | 7 | 400 | none |

## Stage 0b: the worktree

**Work.**
- First, the Resume work (branch `feature/resume-dialog`, in
  `feature_slide-relaxed-switch`) committed and on main (open point 9).
  Done 2026-12-07: moot. The Resume work is kept only as
  `tmp/resume-dialog-uncommitted.patch` and its worktree is removed; the
  branch was made from main at 2330008.
- From main, make the branch and its worktree:
  `git -C /Users/colin/git/shapelogic/shapelogic worktree add /Users/colin/git/shapelogic/feature_merge-files -b feature/merge-files main`.
- Build there: `just build` (dev), `just build release`, `just app-install`.
- From here on every stage works only in
  `/Users/colin/git/shapelogic/feature_merge-files`, never in the main checkout
  and never in `/Users/colin/git/shapelogic/feature_slide-relaxed-switch`.
  This plan stays in the worktree's `docs/PLAN_REVIEW/`, where the stages
  keep its Status, until it is finished and moves to `docs/PLAN_FINISHED/`.

**Tests.** None beyond the builds.

## Stage L: identity recorded in files (optional)

Built only if the user says yes to open point 5.

**Work.** Shapes get uids as problems have them (decision 0044):
`Voxel::getUid`, `renewUid` (`grid/voxel.h`), a random one for a new shape
(`Puzzle::addShape`, `Document::createShape`, `duplicateShape`), kept by
edits, moves and saves; `writeVoxel` writes `uid="<16 hex>"`, `readVoxel`
reads it (the `kKnown` list in `puzzle_file_voxel.cpp`), and a file read
without one, or with one an earlier shape has (a ShapeLogic version from
before keeps `uid` as an extra attribute and copies it with Duplicate),
gets one from its place and content, as `giveUids` does for problems. Each
shape and problem also keeps a short history: `was="<hex> <hex> …"`, the
digests of its content at its last eight saves where it had changed (taken
from the digest at open or last save; if docs/PLAN_FINISHED/CHANGES-SINCE-SAVE-PLAN.md's
`ChangeBase` exists by then, from it). The original passes over both.

**Tests.** `test_puzzle_file.cpp` (`[io][merge]`): round trip; a file
without uids gets the same uids twice; duplicate uids repaired; Duplicate
gives a new one; history grows only on a changed save and stops at eight;
`test::withoutUids` extended to shape uids where tests compare with
recordings.

**Done when.** The tests pass; the regression text runs unchanged.

**Commit message.** `Shapes have uids; shapes and problems keep the digests of their last saved states`

## Stage 1: matching and the plan

**Work.** New `core/shapelogic/app/merge.{h,cpp}`: the types of "The
model", `mergePlan` with the matching of pictures, colors, shapes (content,
role, place and name; shape uids first when stage L is built), rod sets,
the tray, problems (uid, definition, name and place), games, notes,
settings, kept XML; the items with subjects, details, choices, defaults and
needs; `mergePreview` (needs resolved, renames, replaces, the summary line).
New `core/shapelogic/app/merge_keys.{h,cpp}` with the shape content key and
the problem definition text (through the `io` function: the definition
without results, beside `writeProblem`). Solutions items carry counts from
a stub key (the raw placements) until stage 2.

**Tests.** New `tests/unit/app/test_merge_plan.cpp` (`[app][merge]`), on
small documents built in the test (as `test_change_audit.cpp` builds its
fixtures): each status of each section; a shape deleted in A (every place
after it moves: all still `equal`); a shape edited in B (matched by role,
"3 cells differ"); renamed; recolored (color `different`, shapes `equal`);
two copies of one piece; a picture with another id; a problem by uid, by
definition (uid 0, a paused file of v1.8.1 from `tests/data/slide_paused_by_v1.8.1`),
by name and place; two problems alike with their own uids (never crossed);
the game and the notes; refusal on another grid; the preview's needs
(a problem pulling in its shape and color), renames, replaces; the wording
of every detail (one test lists them, so a change is seen).

**Done when.** The tests pass; the report gives the plan's text for the
cube fixture pair.

**Commit message.** `Merge 1: the list of what differs between two puzzles`

## Stage 2: the solution key

**Work.** In `merge_keys.{h,cpp}`: the cell form of an assembly (each
piece's cells in the result, from a cache of turned piece cells per
(shape, transformation)), sorted within parts, the smallest under the
result's `selfSymmetries()` through `Assembly::transform`, mirrors as
`RotationFilter` would drop them (`mirrorPairs`, the stored `keepMirrors`,
`containsMirroredPieces`, `validSolution`), none with `keepRotations`; the
path key for sliding and stacking; the 128-bit hash; the hotspot rebasing
of a placement and its check. Stage 1's stub replaced. Read first and say
in the report: that the assemblers keep one of each class of
`smallerRotationExists` (so the key never joins two solutions the solver
kept apart); what `complete` changes; which grids have mirror pairs.

**Tests.** In `tests/unit/app/test_merge_keys.cpp` (`[app][merge]`): for
each grid of `web/tests/helpers/fixtures.ts`'s `SWEEP` (the C++ test opens
the same files), a solved problem's solutions all have distinct keys (the
solver kept them apart), and each solution turned by each symmetry of its
result keeps its key; a solution with its pieces of one part swapped keeps
it; the same solution under a moved hotspot (`initHotspot` on one copy
only) keeps it, and its rebased placements equal the original's;
`keepRotations` stored: rotated copies differ; a mirror case
(`DemoMirrorParadox.xmpuzzle`); sliding: the same start with two paths
differs; a 200-move path (built from `slide_klotski.xmpuzzle`'s solution);
stacking (`test_stacking_hanoi.xmpuzzle`). The budget: 10,000 solutions
(a problem filled by a loop of `Problem::addSolution`, as the changes plan's
test does) keyed under 1 s in release (`[slow]` if over a second in dev).

**Done when.** The tests pass; the budget is measured and written in the
report; the three facts above are said.

**Commit message.** `Merge 2: when two solutions are the same, as the solver tells rotations and mirrors apart`

## Stage 3: applying the merge

**Work.** `Document::applyMerge` (`document.h`, new
`core/shapelogic/app/merge_apply.cpp`) as "The core" says: refusals first
(solving, stale plan, choices that contradict needs, colors past 63), then
one `StepGuard` "Merge “<name>”", the snapshots, the remaps (new
`Problem::remapShapes`, `remapColors`, `remapRodSet`, `adoptSolution` in
`model/problem.{h,cpp}`, `SlideMarks::remap` in `model/slide_marks.h`, the
voxel color map), the results rules of "The results of a matched problem",
names, verification, `lastChange_`, `MergeOutcome` (counts added and
replaced; the solution ids added per problem, for stage 8). The change
audit (`tests/unit/app/test_change_audit.cpp`) finds the new command by
itself (`declaredCommands`): it gets a row in its table (`commands()`)
that merges a second document built from the cube fixture with one shape
edited and a problem added, so every kind is told and undo and redo give
every byte back.

**Tests.** New `tests/unit/app/test_merge_apply.cpp` (`[app][merge]`):
each choice of each section; defaults add and unite; `takeB` replaces in
place and the preview said so; `keepBoth` adds a copy with a new uid; a
problem pulled in with its shapes, colors and pictures, all remapped; B's
solutions with a moved hotspot rebased; every row of the results table;
two paused problems keep one position; counts raised to the saved list; a
stale solution kept and counted; a verification failure (a test hook that
corrupts one remap) changes nothing; undo and redo of the merge, byte for
byte. Property tests (a few random edits of a fixture on each side, a fixed
seed): idempotence (merge B, merge B again: no step, no revision);
commutativity up to order; keys ⊇ union; round trip (save, `openBytes`,
plan against itself: all `equal`).

**Done when.** The tests pass; the change audit passes with the new row
and fails with it taken out.

**Commit message.** `Merge 3: a puzzle merged into the open one, as one undo step`

## Stage 4: sliding, stacking and Tilted Square

**Work.** In `merge_apply.cpp` and `merge.cpp`: on the sliding grid the
boards added go above the pieces (`boardsAbovePieces`), are numbered again
and the parts synced (`syncSliding`), board names keep `sg:<n>:` with the
user's part renamed on a collision, marks past 255 refused in the plan;
stacking rod sets matched, mapped and added; Tilted Square trays compared,
refused when they differ, shape 0 matched to itself; the Paused solves
items' words for sliding and stacking (the folder named by uid and
definition: carried on only on the machine that holds it; `keepBoth`
copies made Unknown on those grids). After `syncSliding`, verification
checks each merged sliding problem's parts and marks against the plan
(it may not drop a solution).

**Tests.** In `test_merge_apply.cpp` (`[merge][sliding]`, `[merge][stacking]`,
`[merge][tilted]`): two copies of a sliding puzzle with two boards, each
solved on another board, with a game each: merged, both boards solved,
both games; a board added in B lands above A's pieces with its marks right;
a mark past 255 refused; a paused sliding problem of B (scratch folders):
paused here, and `continueStartsOver` says it starts over without B's
folder and carries on with it; stacking with an extra rod set; tilted with
equal and with different trays.

**Done when.** The tests pass; the report gives the words of each Paused
solves case.

**Commit message.** `Merge 4: sliding boards, stacking rod sets and Tilted Square trays`

## Audit A: stages L to 4

**Who.** A fresh Fable 5.2 agent at xhigh, told nothing of the stages'
reports.

**What it checks.**
1. **Data lost.** For each part of the file (`io/puzzle_file*.cpp` read
   whole), a merge with the default choices that leaves out something A or
   B had; a `takeB` that replaces more than the preview said; a refused
   merge that changed something. Each found is a failing test.
2. **Wrong matches.** Shapes moved, deleted and edited in both copies;
   problems duplicated in both; two problems alike in every cell; files
   without uids. A match the user would call wrong is a failing test.
3. **Solutions on the wrong problem**, or joined though different (the key
   too loose) or doubled (too strict): every grid of `SWEEP`, mirrors,
   `keepRotations`, hotspots moved.
4. **The properties** run with more seeds (1,000) once, not in the suite.
5. **Paused searches**: no Paused solves item promises a carry-on the code
   does not do.
6. **Cost**: the budgets measured again, one at a time.

**Verdict.** Go, go with fixes, or no-go.

**Verdict (2026-12-08): go with fixes; fixed.** The findings, each a case
of `tests/unit/app/test_merge_audit_a.cpp` that failed until its fix, and
the rule each changed (the note at the top of "Identity" has the rules):

- **F1** Shapes, problems, sliding boards and rod sets that each copy
  added were paired by place and name, and B's left out by default. Two
  parts with uids of their own that differ are two parts; rod sets are
  never matched by place.
- **F2** A take-apart found only there never came: the item was `equal`.
  It is `different` now, and the fuller copy comes by default.
- **F3** A color each copy added read as one color changed, and B's shape
  arrived in A's color. A recolor needs a shape that bears it out.
- **F4** The first problems of two unrelated files from before uids have
  the same uid (place and build) and were one problem. Such a uid counts
  only with the same definition.
- **F5** `keepBoth` of a renamed shape under a problem whose solutions are
  united failed the merge's own check. The check reads the list's pairing.
- **F6** A color rule of a color only B has was dropped unsaid. The rules
  come with the color.
- **F7** The Paused solves item promised a carry-on no choice gave
  (edited since here, paused there, the same solutions). The solutions
  item is `different` and B's results come by default.

The properties ran with 1,000 seeds once, both sides adding colors now;
the audit's random probes (1,000 seeds of edits on both sides, merged by
the defaults and by random choices) no longer find a refusal, a part of
either puzzle lost, or a second default merge with something to do.

## Stage 5: command line and fixtures

**Work.** `cli/options.{h,cpp}` (`--merge`, `--out`, `--prefer`,
`--solutions`, `usage`), `cli/main.cpp` (the mode: open both as
`app::Document`, plan, preview, apply, `save`; the refusals and exit codes
of "The command line"), new `cli/merge_report.{h,cpp}` (the text; `--json`
through `merge.h`'s JSON-free model written by the CLI's own writer).
Fixtures, made by the engine and kept: `tests/data/merge/` with a
`README.md` (how they were made), `cube_a.xmpuzzle` and `cube_b.xmpuzzle`
(PelikanBurr with a second problem; A solved problem 1, B problem 2, B
renamed a shape and added a problem), `slide_a` and `slide_b` (two boards,
each solved on one, a game each), `stack_a` and `stack_b`. They are written
by a hidden Catch2 case, `[.merge-fixtures]`, kept so they can be made
again (`sl_tests "[.merge-fixtures]"`), never run by the suites.

**Tests.** `tests/cli/test_cli.py`: the dry run's report for each pair; the
merge written and opened again (the counts); `--prefer b`; `--solutions a`;
refused on another grid (exit 1); `--out` onto an input refused (exit 2);
`--json` against the plan's fields; the merge done twice changes nothing
(the second report: nothing to add).

**Done when.** The tests pass; the report shows the text for the cube pair.

**Commit message.** `Merge 5: shapelogic_cli --merge, and the fixtures`

## Stage 6: engine and API

**Work.** As "The API" says: `api/merge.json` (the six methods, the item,
plan, preview and choice types; `api/types.json` for what other areas
share), `engine/methods_merge.cpp` with `addMergeMethods` (registered in
`engine/engine.cpp`), `State`'s side document and plan dropped in
`replaceDocument`, `engine/convert.{h,cpp}` (the three enums' `Names`),
`engine/CMakeLists.txt`, `python3 api/gen_api_md.py`, `just app-gen`, `npm
run record` (in `web/`) for the fake engine's sessions,
`web/src/main/path-grants.ts` (`'merge.open': ['path']`; its test that every
schema method with a path is listed).

**Tests.** `tests/contract/test_engine.py`: each method with success
(the coverage check); `merge.open` of a missing file (`io_error`) and of a
file on another grid (the plan's refusal); `merge.plan` while solving
(`invalid_state`); `merge.apply` then `edit.undo` (the snapshot's counts
back); a stale plan refused; `merge.close`; a new document drops the side
one (`merge.plan` then answers `invalid_state`: "open a file to merge
first"). `tests/unit/engine/test_engine.cpp` in process: the same flow.
`test_api_tables.cpp`: the new enums. `api-docs` and the web staleness
test. The main process's path test.

**Done when.** The contract suite and its coverage check pass; the
generated files are current.

**Commit message.** `Engine: merge.open, merge.plan, merge.preview, merge.apply, merge.close, merge.shapeMesh`

## Stage 7: File ▸ Merge 2 Puzzle Files…

**Work.** `web/src/main/menu.ts` (the item, enabled with a document and no
solve), `web/src/engine/app-bridge.ts` (`AppCommand` `mergePuzzle`),
`web/src/renderer/shell/app.ts` (the handler), new
`web/src/renderer/shell/merge.ts` (the flow and the dialog of "The app"),
`merge-tree.ts` (DOM-free: sections, tri-state, filters, needs followed,
choices out), `merge.css`; the detail pane's pictures through the shape
list's thumbnail drawing; the keys of the dialog from
`renderer/shell/keys.ts` (Enter merges, Escape cancels, arrows walk the
tree, Space toggles).

**Tests.** Unit: `web/tests/unit/renderer/merge-tree.test.ts` (each
filter, Select all and none, tri-state, a need checked with its item and an
item unchecked with its need, the choices sent). E2e: new
`web/tests/e2e/merge.e2e.ts` on `tests/data/merge/cube_a` and `cube_b`:
open A, File ▸ Merge 2 Puzzle Files… (the dialog path given as the other
specs give it), the list shows the shape renamed and the problem added,
the summary line, Merge: the Solver lists both problems' solutions; Undo:
as before; Save As, reopen: merged. The sliding pair once (the boards and
games). Run five times in a row.

**Done when.** The unit tests and the spec pass five times; the
screenshots, if any reference one, reviewed.

**Commit message.** `Merge 7: File > Merge 2 Puzzle Files…, the list of differences and the choices`

## Stage 8: Play games and the unsaved-changes list

Starts only once the Play work on this branch is committed.

**Work.** `web/src/renderer/state/store.ts` (`PlaySource.reload`),
`web/src/renderer/play/workspace.ts` (its `reload`: `document.playStates`
into `held`, `inFile` untouched so the games read as unsaved, a game played
since kept unless the engine's for that problem changed), `merge.ts` (calls
it after apply), the store (after an undo or redo of a merge step). If
docs/PLAN_FINISHED/CHANGES-SINCE-SAVE-PLAN.md is built by then: its list words merged
solutions "merged from <file>" from the ids the step recorded (stage 3's
`MergeOutcome`); else that plan gets the note in its stage 1.

**Tests.** `web/tests/unit/` for `reload` (a merged game kept by the next
`toSave()`; a game played since kept); `merge.e2e.ts`: merge the sliding
pair, Save, reopen: both games offered by the Play tab's question; merge,
Undo, Save: B's game not in the file.

**Done when.** The tests pass; the e2e spec five times.

**Commit message.** `Merge 8: games merged reach the Play tab; the unsaved list names a merge`

## Stage 9: decision record, docs, guide

**Work.** `docs/decisions/0058-merging-puzzle-files.md` (the next free
number: 0054 to 0056 are taken and 0057 is the list of changes since the save; the identity
rules, the key, the defaults, into the open document, what paused searches
can and cannot do, what was left: three-way, per-solution picking, a new
file from the dialog); `docs/ARCHITECTURE.md` map lines (`merge.{h,cpp}`,
`merge_keys.{h,cpp}`, `merge_apply.cpp`, `methods_merge.cpp`,
`merge_report.{h,cpp}`, `merge.ts`, `merge-tree.ts`, `merge.css`) and the
`app` rules (a merge is one undo step, verified before it is committed;
B is only read); `docs/webui-spec.md` (§1 Shell: the File menu's item and
the dialog); the guide: new page
`site/src/content/docs/docs/merging-files.md` (the two-people case
start to end: copy the file, solve, merge, Save As; what is matched; the
defaults; paused searches and how to move one with Export and Import
Paused Solver State), `command-line.md` (`--merge`), `getting-started.md`
(a line and a link); `just docs-screenshots` if the page shows the dialog;
the site's demo is stale after stage 6's `api/` change (`just site-demo`,
needs Emscripten; or at the release).

**Done when.** `just site-build` passes; the decision record names the
files.

**Commit message.** `Merge 9: decision record, docs and guide`

## Audit B: stages 5 to 9

**Who.** A fresh Opus 5.5 agent at high, with `/code-review high`.

**What it checks.**
1. The code review's findings on the stages' diff.
2. The flows in the app: merge, undo, redo, Save As, reopen; a refusal
   (another grid); a stale plan (an edit in another window is impossible,
   so a test hook); a game merged and saved; Cancel leaves no side
   document (`merge.plan` answers `invalid_state` after).
3. The path grant: a page naming another path for `merge.open` refused.
4. The words of the dialog, the CLI and the guide agree with the engine's.

**Verdict.** Go, go with fixes, or no-go.

**Verdict (2026-12-08): go with fixes; fixed.** Ten findings. The core's
are cases of `tests/unit/app/test_merge_audit_b.cpp` that failed until
their fixes, the web's of `web/tests/unit/renderer/merge-audit-b.test.ts`,
the engine's a contract test, and the flows in the app are
`web/tests/e2e/merge-audit-b.e2e.ts`:

- **B1** Solutions a merge brought read "found" once the merge's undo step
  was dropped (past the undo depth or budget). They are kept per document
  (`Document::merged_`), as the edit counts are.
- **B2** A rescue copy's base of version 2 (main writes it) was refused.
  It is read as version 3 without merges.
- **B3** Mirror twins split between the two files were taken for one
  solution, and a default merge kept one of the two (stage 2's rule: each
  list read alone). The two lists are read together: see "As built
  (stage 2)" under "Solutions: the key".
- **B4** A late send of the page's old game could overwrite the game a
  merge's step set (an engine slower than 2 s). `GameSender.reread` takes
  those problems out of the round under way.
- **B5** Select all on the All filter replaced this puzzle's versions. It
  turns on only add, union and join; replacing stays with an item's menu,
  or Select all under Different.
- **B6** `merge.open` did not check a name taken from a path. It does.
- **B7** `--out` could be refused with the wrong message where an input's
  folder cannot be read. Each path has its own error code.
- **B8** A doc comment stood above the wrong function in `cli/main.cpp`.
- **B9** `--solutions b` is worded "B's in place of A's where B has some".
- **B10** A list refused at Merge (the puzzle changed since) left the
  dialog on a list that could never be applied. The list is made again
  and shown, saying so.

## Open points

The user accepted every recommendation below on 2026-12-07 (so stage L
is built).

1. **Into the open document, or a new file?** Recommendation: into the
   open document as one undo step (the user sees and checks the result,
   Undo takes it back, Save As writes the combined file; A's file is not
   touched until then). The CLI writes a new file. A "Merge into a New
   File…" button can come later on the same core call.
2. **Both files solved the same problem with different solutions.**
   Recommendation: unite them by key (the default `union`), the counts
   from the finished solve (Solved over paused over Unknown, A's when
   alike), raised to the saved list; never drop either side's solutions
   unless the user picks `keepA` or `takeB`.
3. **Shapes by content, by place or by name?** Recommendation: content
   first (size, cells, colors mapped), then by role through problems
   matched by uid, then same place and same name; places and names alone
   break as soon as one copy deletes, moves or renames a shape.
4. **Merging while a solve runs.** Recommendation: refused, as Save is
   ("pause first"): a running solve writes its problem, and a merge must
   read and may write every problem. Opening B and reading the list while a
   solve runs could be allowed later.
5. **Record identity now, for later merges (and for three-way).** Today
   the file carries problem uids only: no puzzle id, no shape ids, no
   revision, no history, so a later merge cannot know the common ancestor
   and can say only "different", never "changed here" or "changed there".
   A three-way merge is possible today only if the user still has the
   original file and names it as a third input. What would let the files
   themselves tell: shape uids (as problems have), and for each shape and
   problem the digests of its last few saved states (`was`): if B's
   current digest is in A's history, only A changed it (take A's without
   asking); if A's is in B's, only B changed it (take B's by default); if
   neither, both did (ask). Solutions need nothing (a union), except that a
   solution deleted on purpose in one copy comes back; telling that apart
   would need a list of deleted keys, which is not worth it.
   **Recommendation: start recording now (stage L, small, its own commit,
   best before stage 1)**, because every file saved before it can never
   tell; build the two-way merge first; add "changed here / changed there /
   changed in both" once files carry the history (a later plan), and an
   explicit base file as a third input only if the user asks.
6. **Picking single solutions.** The user's words allow picking solutions
   one by one; with 10,000 that is no list. Recommendation: per problem in
   this plan (`union`, `keepA`, `takeB`), the detail naming the counts and
   the fewest moves of those only in B; one by one later if wanted.
7. **The games and the Play tab.** Merging games needs the Play workspace
   to learn of them (stage 8), a change in `play/workspace.ts` after this
   branch's Play work is committed. Recommendation: include games, in
   stage 8 as planned; until then the dialog leaves games out (the Games
   section shown with "not merged yet").
8. **Name collisions.** Recommendation: " (<B's stem>)" after the name of a
   part of B whose name A already uses for another part, listed in the
   preview; never a silent duplicate name.
9. **Where to build it.** This worktree holds the Resume work uncommitted
   and someone else's. Recommendation: a new worktree and branch
   `feature/merge-files` from main once the Resume work is committed (no
   file of it is needed; `play/workspace.ts` and `state/store.ts` meet at
   stage 8).
