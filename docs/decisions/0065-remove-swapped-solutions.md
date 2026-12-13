# 0065: Removing the solutions that are swaps of similar pieces

**Status:** accepted (2026-12-12); built by
`docs/PLAN_FINISHED/SWAP-DEDUPLICATION-PLAN.md` (stages 1 to 5). Builds on
0004 (a stop token, never reset), 0011 ("pause first"), 0012 (the order of
a call's reply and its events) and 0058 (the solution key of a merge, whose
piece forms and symmetry this reuses).
`core/shapelogic/app/solution_swaps.{h,cpp}` (`findSwaps`,
`findSwapsInOrder`, `SwapGroups`, `SwapLink`, `swapComparisons`,
`kSwapComparisonsInPlace`, `SwapSearch`, `detail::findSwapsHashed`),
`core/shapelogic/app/merge_keys.{h,cpp}` (`SolutionKeyer::turns`,
`pieceForms`; `solutionSymmetry`), `core/shapelogic/app/document.h`
(`SolutionsToDelete::Swaps2`, `Swaps3`, `SwapsToDelete`), `api/solution.json`
(`solution.swaps`, `solution.swapsStop`, the events
`solution.swapsProgress` and `solution.swapsEnded`, `SwapsFound`;
`solution.delete`'s `swaps2` and `swaps3` with `sortBy` and `descending`),
`engine/methods_solution.cpp`, `cli/main.cpp` (`swapsMode`),
`cli/swaps_report.{h,cpp}`, `cli/options.cpp` (`--swaps`, `--problem`); in
the app `web/src/renderer/solver/solutions-card.ts` (the two menu items),
`web/src/renderer/solver/swaps-text.ts` and `web/src/renderer/workspace.ts`
(`removeSwaps`, `askSwaps`, `SwapsJob`).

## Context
A solve keeps one solution of each set the result's symmetry makes the same
(rotations, and mirror images unless **Keep mirrors** is on). It keeps as
different two solutions in which two pieces of the same width trade places,
leaving the same overall shape. The user's square dissection
`SquareDissection-bevel1.xmpuzzle` (the fixture
`tests/data/puzzles/swaps/SquareDissection-bevel1.xmpuzzle`) has 43 saved
solutions; to the user they are 11, the rest being one of those with two
similar pieces swapped (solutions 2 and 3: two pieces of width 25 trading
places in a column). The user asked for an "aggressive de-duplication" in
the application that removes such solutions from the saved list.

## Decision
**The rule.** With a limit k of 2 or 3, two saved solutions of a problem
are **similar** when one of them, turned by a symmetry the solve drops
copies by, has **every piece but at most k** on exactly the cells, with
the same look, that it has in the other (the pieces' forms,
`SolutionKeyer::pieceForms`: the cells filled and the smallest
transformation with that look, whatever the shape's hotspot; the pieces of
one part are interchangeable). So limit 2 counts one piece moved or two
swapped, limit 3 also three rearranged. Each piece that differs is placed
in both solutions: **pieces left out** (a problem with piece ranges) must
match exactly, so a piece placed in one and unplaced in the other never
links two solutions, even where another piece fills its cells. Both are
assemblies of the same result, so when all the others fill the same cells
the k pieces fill the same region: "same overall shape" and "similar
pieces" need no test of their own. A solution that no longer fits its
pieces (`SolutionKeyer::fits` false) is in no group but its own;
take-aparts play no part; every solution of a sliding or stacking puzzle,
or of a problem without a valid result, is alone. A limit other than 2 or 3
is `InvalidArgument`.

**Why not stricter.** The bevel file's pieces are rectangles with their
corner cells cut off. When two pieces stacked in a column trade places the
notches where they meet move, so "the swapped pieces' cells together are
the same" holds for none of its 33 swaps. In four pairs (7/8, 10/11, 17/18,
32/33) each swapped piece also moves one cell sideways, which the cut
corners allow, so even their bounding boxes differ; the user counted them
the same. "Everything else identical" needs no knowledge of the shapes and
gives the user's answer; a rule on bounding boxes would only suit
rectangles.

**Chains.** Links are joined transitively (union-find): when A is like B
and B like C, all three are one group, even where A and C differ in more
pieces than the limit (the bevel file's group 6 to 11: two pieces of width
25 and two of height 18 swap independently). Each group is walked from its
first solution outward, so a removed solution's link leads to the kept one
by the fewest steps; between two solutions the turn with the fewest pieces
is named, then the earliest. The links do not depend on the hash values.

**The symmetry** is `solutionSymmetry(puzzle, problem)`, the merge's: the
result's rotations, and its mirrors where the solve drops mirror images by
the stored Solver settings (`keepRotations` stored: no turn; `keepMirrors`:
rotations only). So a list solved keeping rotations or mirrors links only
what that solve also treats as one. On a **flat result** (one layer of
cells) a mirror image in the plane is the result turned over, which is a
rotation of the grid: such a result has 8 rotations, a solve with Keep
mirrors on still drops those copies, and so `keepMirrors` stored still
links mirror images there (the fixture gives 11 and 8 groups as stored and
under `keepMirrors`; 16 and 14 only under `keepRotations`).

**"Mirrored" as the user sees it.** A link's `mirrored` is true for a
mirror of the grid, or, on the cube grid with a result one cell thick along
exactly one axis, for a turn that reverses that axis (the layout's mirror
image in its plane); a mirror that reverses it shows the layout turned in
its plane and is not mirrored. Other grids keep the grid's flag. The
bevel file's #34 reads "#1 mirrored, with 17 x 20 and 20 x 25 swapped".

**Exact turned copies.** A solution that is another one by a turn alone is
in its group with **no piece named** (`pieces` empty; "#k: #j turned" or
"mirrored"). A solve never saves one, but a list saved with more kept than
the stored settings say can hold them.

**The first in list order stays.** The list is taken in the order it is
shown in: the Solver tab passes its current sort (`solution.page`'s
`sortBy` and `descending`) to `solution.swaps` and `solution.delete`, so
sorting by level or moves first keeps the hardest (or easiest) of each
group. The command line takes the saved order.

**Only the saved list changes.** The problem's run counts (`assemblies`,
`solutions` in the file) stay as the run counted them, as with the other
Remove tools. The removal is one undo step, "Remove swaps of 2 similar
pieces" or "Remove swaps of 2 or 3 similar pieces"; none when nothing goes.

**The engine recomputes on delete.** `solution.delete` with `swaps2` or
`swaps3` takes no list of ids from the caller: it works the groups out
again on the list as it is, or reuses the groups of the problem's last
`solution.swaps` with the same limit and order while the document's
revision and the list's version are those it was found on. A list changed
between the question and the delete cannot lose a solution it should keep.

**Found by hash, decided by comparison.** Each solution's pieces make a
multiset hash; the hash less each set of 1 to k pieces is a key. The keys
of the solutions as they are go in one table, the solutions under every
turn are looked up in it, and a pair sharing a key is compared piece by
piece (the 128-bit forms) before it is joined. The work is
`swapComparisons`: solutions x turns x sets of 1 to k pieces.

**A job above 10⁷ comparisons.** Measured at 7 to 11 ns a comparison in
the release build on made-up lists and 17 ns on a solve's list of few,
long groups (Audit A: 5,952 assemblies of a box of 20 dominoes, 0.17 s),
10⁷ (`kSwapComparisonsInPlace`) holds the engine for 0.1 to 0.2 s. A long
list takes longer for each: 5,000 solutions of 20 pieces under 16 turns
0.16 s by two pieces and 1.05 s by three (9.6 ns), the 83,442 assemblies of
the dominoes 3.9 s and 25.8 s (28 ns), with 0.5 and 1.9 GB of memory (some
14 bytes for each set of pieces of each solution). Above it, or with `background`, `solution.swaps` replies
at once with `job` true and runs a `SwapSearch` (a `BackgroundJob` on its
own copy of the problem and shapes): `solution.swapsProgress`, then
`solution.swapsEnded` with the groups; `solution.swapsStop` stops it. The
Solver tab shows its progress and Cancel in the analysis box. Over 2^32 keys
(some 50 GB) the list is refused as `unsupported`.

**A job's question comes only where it is still true (Audit A).** The
window is free while a job runs, so when `solution.swapsEnded` brings the
groups the Solver tab asks only if the document and the list's sort are
those the comparison was asked on (no `document.changed` since, the list
still of `found.solutionsVersion`: the engine's own rule for reusing its
groups), no dialog is open and the Solver shows the problem's list. It
waits for the dialogs to close and for the tab and the problem to be shown
again (an open "Delete 1 solution?" had been replaced by "Remove 83,439
solutions?" in the same place); groups of a changed document or another
sort are dropped and a flash says so, as are groups that come though
Cancel was pressed as the job ended (`swapsOffer` in `swaps-text.ts`).
`solution.delete` with `swaps2` or `swaps3` on a long list the engine holds
no groups for compares it in the call, with no progress and no stop (1 s
for 5,000 solutions of 20 pieces by three, 4 s for the 60,000 of a box of
dominoes); the Solver tab never asks for that, a client of the API calls
`solution.swaps` first.

**The user's decisions (2026-12-12).**
1. One piece moved counts too.
2. Two items in the Solutions card's **Manage solutions** menu, section
   "Remove assemblies", after "All without a disassembly": **Remove swaps
   of 2 similar pieces** and **Remove swaps of 2 or 3 similar pieces**,
   shown for brick puzzles only (tilted trays included).
3. The first one stays.
4. Only the saved list changes.
5. Three-piece shuffles count, but only in "Remove swaps of 2 or 3 similar
   pieces".

**What the user sees.** Either item marks the rows that would go and asks
"Remove 32 solutions? 43 solutions form 11 groups of solutions that differ
only by a swap of 2 similar pieces. The first solution of each group in the
list stays. Undo (Ctrl+Z) brings them back." with a **Details** fold of one
line a removed solution (at most 500, then "… and N solutions more");
nothing to remove flashes "No swapped solutions". The command line's
`shapelogic_cli FILE --swaps 2|3 [--problem N] [--out OUT] [--json]` prints
the same line, the groups and the Details lines, and with `--out` writes
the file without them.

## Consequences
- On the bevel file: 11 groups (32 removed) with limit 2, 8 (35 removed)
  with limit 3; 30,960 and 88,752 comparisons (T is 16), answered at once.
- Two solutions that leave out different pieces, and a stale solution, are
  never removed by this: the rule errs toward keeping.
- A chain can group two solutions that differ in many pieces; that is what
  the user asked ("one at a time against all the rest").

## Alternatives rejected
- **The swapped pieces' cells, or bounding boxes, the same:** none of the
  bevel file's swaps passes the first, four fail the second (above).
- **The caller's list of ids to delete:** a list edited in between could
  lose the wrong solutions; the engine recomputes or reuses its own groups.
- **The counts lowered to the list kept** (as the hand-made unique file
  did): the counts are the run's, as with every Remove tool.
- **The stored order rather than the one shown:** the Solver tab's sort is
  a view; keeping the first as stored would not keep the row the user sees
  first.
- **A test of pairwise comparisons, O(n²·T):** kept only as the tests'
  cross-check; the hash keeps a typical list well under the job's bound.
