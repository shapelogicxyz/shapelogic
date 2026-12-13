# Plan: remove swaps of similar pieces (aggressive de-duplication)

**To be built (2026-12-12), after [SOLUTION-SELECT-SPEED-PLAN](../PLAN_FINISHED/SOLUTION-SELECT-SPEED-PLAN.md).** The plan
is committed on main. Its worktree `feature_swap-dedupe` (branch
`feature/swap-dedupe`) is made from main once the select-speed branch has
been merged into it. **No commit is made on the main branch** while the
plan is built: every stage's commit goes on `feature/swap-dedupe`. The
user asked (2026-12-12) that, once every stage is clean and passing, the
guide's screenshots are retaken (`just docs-screenshots`), the
documentation updated and the site's demo rebuilt (`just site-demo`), and
then the branch is merged into main (not pushed); after the merge the
worktree and branch are removed and the main checkout's builds rebuilt.

## Context

Written on 2026-12-12 on `main` at 47f6484, for the user's request:

> For the file tmp/SquareDissection-bevel1.xmpuzzle, compare each of the
> 43 solutions with the rest to check whether two solutions are the same
> except that two pieces have swapped places, leaving the same overall
> shape (solutions 2 and 3: two pieces of the same width, 25, flipped in
> position). Those are the same solution to me and only one should stay.
> … Is this something we could code into the application? If so, add it
> as an "aggressive de-duplication" feature.

The first part was done by hand that day with scratch scripts. It reduced
the 43 solutions to 11 and wrote them to
`tmp/SquareDissection-bevel1-unique.xmpuzzle`. This plan turns that analysis
into a feature of the core, the engine, the command line and the Solver
tab. Nothing is built by it.

`tmp/swap-dedupe/groups.py` recomputes the fixture's expected groups for the
tests below (`python3 groups.py FILE 2|3 [all|rot|none]`). It is a check
for this one file only: it compares pieces by bounding box, which is valid
there because every piece is a rectangle that looks the same turned half
way round.

### The user's decisions (2026-12-12)

1. **One piece moved counts too.** A solution that is another with one
   piece moved (the rest identical) goes as well.
2. **Two menu items.** In the **Manage solutions ▾** menu of the Solutions
   card, the "Remove assemblies" section gets **Remove swaps of 2 similar
   pieces** and **Remove swaps of 2 or 3 similar pieces**.
3. **The first one stays.** When two solutions are found similar, the first
   one stays.
4. **Only the saved list changes**, as with the other Remove tools.
5. **Three-piece shuffles** (such as #1 and #5, three pieces reordered)
   count, but only in "Remove swaps of 2 or 3 similar pieces".

## What the user gets

On the Solver tab, the **Manage solutions ▾** menu's "Remove assemblies"
section gains two items, after "All without a disassembly" and before
"All solutions":

- **Remove swaps of 2 similar pieces**: the limit is 2 (below).
- **Remove swaps of 2 or 3 similar pieces**: the limit is 3.

Choosing either:

1. works out the groups of similar solutions (below);
2. marks the rows that would go in the list (the menu's existing
   `will-del` preview);
3. asks, for the bevel file with the first item: *"Remove 32 solutions?
   43 solutions form 11 groups of solutions that differ only by a swap of
   2 similar pieces. The first solution of each group in the list stays.
   Undo (Ctrl+Z) brings them back."* A **Details** fold lists each removed
   solution and why, for example *"#3: #2 with 24 x 25 and 20 x 25
   swapped"*, *"#34: #1 mirrored, with 18 x 25 and 18 x 20 swapped"* or
   *"#5: #1 with 22 x 24, 24 x 25 and 22 x 25 rearranged"*;
4. on **Remove**, deletes them as one undo step named "Remove swaps of 2
   similar pieces" (or "… 2 or 3 …").

When there is nothing to remove it flashes "No swapped solutions". Both
items are hidden for sliding and stacking puzzles, whose solutions are
move sequences, not layouts.

The command line gets the same thing for a saved file (stage 3).

## The rule

### What "similar" means here

With a **limit** k (2 or 3), two saved solutions of one problem are
**similar** when one of them, after being turned by a symmetry the solver
itself uses to drop duplicates (below), has **every piece but at most k
lying exactly where it lies in the other** (the same cells, the same look).
Each of the one to k pieces that differ is placed in both solutions.

- Limit 2: one piece moved, or two pieces swapped.
- Limit 3: the same, or three pieces rearranged.

Why this captures "swapped, same overall shape": both solutions are
complete assemblies of the same result. If all the other pieces fill the
same cells in both, the k pieces fill what is left, which is the same
region in both. So their overall shape is the same, apart from the small
gaps a puzzle with holes or variable cells allows. "Similar pieces" needs
no test of its own: pieces that can trade places within the same region
are similar by definition (in the bevel file every swap is between pieces
that share a side, 25 or 18).

The user's file shows why the rule is not stricter. Its pieces are
rectangles with their four corner cells cut off:

- **The exact cells of the pieces differ.** When two pieces of width 25
  stacked in a column trade places, the notches where they meet move. So
  "the swapped pieces' cells together are the same" holds for none of its
  33 swaps.
- **Four swaps also shift the pieces sideways.** In solutions 7/8, 10/11,
  17/18 and 32/33 each swapped piece also moves one cell sideways, which
  the cut corners allow. The bounding boxes of the pair then differ too.
  The user counted these as the same.

A rule about bounding boxes would also only make sense for rectangles. The
"everything else is identical" rule needs no shape knowledge and gives the
user's answer.

**One piece moved** can happen only where the result leaves room (holes or
variable cells). None of the 43 solutions has one.

**Pieces left out** (problems with piece ranges) must match exactly: a
piece placed in one solution and unplaced in the other is a difference the
rule does not forgive, even if another piece fills the same cells. That
would be a different set of pieces, not a rearrangement.

### Chains

Links are joined into groups transitively (union-find): if A is similar to
B and B to C, all three are one group, even when A and C differ in more
pieces than the limit. In the user's file, group 6–11 is such a chain:
two pieces of width 25 and two of height 18 swap independently. This is
what the user asked for ("one at a time against all the rest").

### Symmetry

The turns applied are those of `solutionSymmetry(puzzle, problem)`
(`core/shapelogic/app/merge_keys.h`): the result's rotations, plus its
mirrors when the solver drops mirror images for this problem. A problem
solved with **Keep rotations** or **Keep mirrors** stored therefore links
only what that solve also treats as one. The solver had already dropped
exact mirror images in the user's file, so "solution 1 mirrored, then two
pieces swapped" (= solution 34) is similar exactly when the solver would
have dropped that mirror image.

### The fixture's groups

`tests/data/puzzles/swaps/SquareDissection-bevel1.xmpuzzle` (stage 0; moved
into `swaps/` by stage 1, since the tests that compare every top-level
fixture with the original's recordings have none for it), solutions
numbered from 1 in the saved order:

| Limit | Turns | Groups |
|---|---|---|
| 2 | as stored (rotations and mirrors) | 11: `{1,12,34,37} {2,3,13,14} {4,15,35,38} {5,16,36,39} {6,7,8,9,10,11} {17,18,32,33} {19,20,30,31} {21,22,24,25} {23} {26,27,28,29} {40,41,42,43}` |
| 2 | `keepMirrors` stored (rotations only) | 16: `{1,12} {2,3,13,14} {4,15} {5,16} {6..11} {17,18} {19,20} {21,22,24,25} {23} {26..29} {30,31} {32,33} {34,37} {35,38} {36,39} {40..43}` |
| 3 | as stored | 8: `{1,5,12,16,34,36,37,39} {2,3,6,7,8,9,10,11,13,14} {4,15,35,38} {17,18,32,33} {19,20,30,31} {21,22,24,25,26,27,28,29} {23} {40,41,42,43}` |
| 3 | `keepMirrors` stored | 14: `{1,5,12,16} {2,3,13,14} {4,15} {6..11} {17,18} {19,20} {21,22,24,25} {23} {26..29} {30,31} {32,33} {34,36,37,39} {35,38} {40..43}` |

`keepRotations` stored (no turns) gives the same as `keepMirrors` here: no
rotation alone links two of its solutions.

**Stage 1 finding (2026-12-12): rows 2 and 4 are what `keepRotations`
stored gives, not `keepMirrors`.** The tray is one layer of cells, so its
mirror image in the plane is the tray turned over, and that is a rotation
of the grid: the result has 8 rotations, not 4, and a solve with **Keep
mirrors** on still drops those copies (checked on the solver with a small
flat puzzle, `test_solution_swaps.cpp`). With `keepMirrors` stored the
turns of `solutionSymmetry` are those 8 rotations and the groups are rows
1 and 3 (11 and 8). The 16 and 14 groups come only with no turn at all
(`keepRotations` stored). `groups.py … rot` models the 4 turns in the plane
only. The rows are left as written; the tests assert rows 1 and 3 as
stored and under `keepMirrors`, and the groups of rows 2 and 4 under
`keepRotations`. For the same reason the link of #34 (#1 seen in a mirror,
with `17 x 20` and `20 x 25` swapped) is found under a rotation, so its
`mirrored` is false: see "Stage 1 notes".

The three-piece links (limit 3) are #1–#5, #12–#16, #34–#36 and #37–#39
(`22 x 24`, `24 x 25`, `22 x 25`, no turn); #6–#8 and #9–#11 (`18 x 25`,
`22 x 25`, `18 x 23`, no turn); and #2–#6, #3–#9, #21–#26, #22–#28,
#24–#27 and #25–#29 (`18 x 20`, `17 x 20`, `18 x 23`, after the diagonal
mirror).

### Which solution stays

The first of each group **in the list's order** (user decision 3). The
list's order is its current sort, so sorting by level or moves first keeps
the hardest (or easiest) of each group.

### What does not change

- The problem's run counts (`assemblies`, `solutions` in the file;
  `Problem::getNumSolutions`) stay as the run counted them. Only the saved
  list shrinks, as with the other Remove tools (user decision 4). (The
  hand-made `tmp/…-unique.xmpuzzle` set `assemblies="11"`; the feature does
  not.)
- Take-aparts play no part in the comparison. The same layout with and
  without a disassembly is the same, as in `SolutionKeyer`.
- Stale solutions (`SolutionKeyer::fits` false: the pieces were edited after
  the solve) are never grouped; they stay.

## How it is computed

### Piece forms (reused from the merge)

`SolutionKeyer` (`core/shapelogic/app/merge_keys.{h,cpp}`) already works out,
for each placed piece, its **form**: the cells it fills and its look (the
smallest transformation with that look). The form does not depend on the
shape's hotspot, or on which of a symmetric piece's equivalent
transformations the placement names. Its `Impl` computes it under each
turn (`Image` rows, `rowsOf`). The merge key is the smallest sorted form
over the turns.

Stage 1 adds to `SolutionKeyer` a public
`pieceForms(const Solution&) -> PieceForms`. For each turn of `symmetry()`
(identity first), it gives the list of `(part, form)` of the placed pieces
plus each part's unplaced count, or none when the turn gives no valid
solution (as `key()` skips it). It reuses the cached `Image` rows, so no new
geometry is written. The key code stays untouched; `key()` may be rewritten
on top of `pieceForms` only if that is a clear simplification and
`test_merge_keys` stays green.

### Finding the links

For n saved solutions, P placed pieces, T turns and the limit k:

1. Mix each `(part, form)` into a 64-bit value `m(e)`. The multiset hash
   of a solution under a turn is `H = Σ m(e)` (mod 2^64). This is
   order-free, and identical pieces in one part are handled because the
   multiset keeps both copies.
2. **Identity side:** for each solution i, for every set R of 1 to k of its
   entries, insert into a hash map the key `H − Σ_{e∈R} m(e)`, with i and R.
   That is n·(C(P,1) + … + C(P,k)) entries.
3. **Turned side:** for each turn t (identity included) and each solution j,
   generate the same keys from j's entries under t, for sets of the same
   size, and look each up. A hit (i, j) with i ≠ j is a **candidate**.
4. **Verify** each candidate exactly: compare the multisets with R removed
   on both sides (no trust in the hash) and check the unplaced counts are
   equal. Then record the link (i, j, turn, the pieces that differ).
5. Union-find over the links; groups in list order; keep the first of each.

The map holds only the identity side and the turned side is streamed, so
memory is O(n·P^k) and time O(n·T·P^k).

| Case | Map entries | Lookups |
|---|---|---|
| Bevel file, limit 2 (n 43, P 9, T 8) | 1,935 | about 15,500 |
| Bevel file, limit 3 | 5,547 | about 44,000 |
| 10,000 solutions, 30 pieces, cube grid with mirrors (T 48), limit 2 | 4.65·10⁶ | 2.2·10⁸ |
| The same, limit 3 | 4.5·10⁷ | 2.2·10⁹ |

The last row is too slow to wait for, so the function takes an
`sl::StopToken` (decision 0004) and a progress callback. Stage 2 runs it as
a job with progress and Cancel when `n·T·(C(P,1)+…+C(P,k))` passes about
10⁷. Typical saved lists (tens to thousands of solutions of under 15
pieces) stay well under that.

### The result

```cpp
namespace sl::app {
/// Why one removed solution is in its group.
struct SwapLink {
  unsigned int solution;      // index in the saved list (removed)
  unsigned int like;          // the index it was linked to
  unsigned char turn;         // 0: as it is; else the symmetry applied
  bool mirrored;              // the turn is a mirror
  std::vector<unsigned int> pieces;  // the 1 to k pieces (problem piece order) that differ
};
/// The groups of similar saved solutions of a problem.
struct SwapGroups {
  std::vector<std::vector<unsigned int>> groups;  // indices, list order; [0] stays
  std::vector<SwapLink> removed;                  // one per removed solution: the link that put it in its group
};
/// Groups the saved solutions that differ by at most `limit` (2 or 3) pieces.
[[nodiscard]] Result<SwapGroups> findSwaps(const Puzzle&, const Problem&, unsigned int limit,
                                           StopToken stop = {},
                                           const std::function<void(double)>& progress = {});
}
```

It lives in a new `core/shapelogic/app/solution_swaps.{h,cpp}`. For a sliding
or stacking puzzle, or a problem with no valid result, it returns every
solution as its own group. A limit other than 2 or 3 is an
`invalid_argument` error.

### Stage 1 notes (as built, for the later stages)

- **The signature** takes the token by reference, as the core does
  elsewhere: `findSwaps(puzzle, problem, limit, const StopToken& stop = {},
  progress = {})`. Errors: `InvalidArgument` (the limit), `InvalidState`
  (stopped; no groups), `Unsupported` (more than 2^32 keys, some 50 GB).
- **`swapComparisons(puzzle, problem, limit)`** gives the bound
  `n·T·(C(P,1)+…+C(P,k))` for stage 2's choice of a job. For the bevel file
  T is 16 (8 rotations and as many mirrors), so 30,960 and 88,752 lookups,
  twice the table's.
- **`SwapLink::turn`** is the grid's transformation number and `mirrored`
  whether that is a mirror of the grid. **On a flat puzzle a mirror image
  in the plane is a rotation** (the result turned over), so the bevel
  file's links to mirrored solutions have `mirrored` false: by the flags
  the Details would read "#34: #1 turned, with 17 x 20 and 20 x 25
  swapped", not "mirrored". Open for the user: keep "turned", or have
  stage 2 tell a flat result's turn-over from a turn in the plane.
  **Stage 2 (the coordinator's decision):** `mirrored` is now what the
  user sees: a mirror of the grid, or, on the cube grid with a result one
  cell thick along exactly one axis, a turn that reverses that axis (a
  mirror that reverses it is a turn in the plane). #34, #37 and #6 read
  "mirrored".
- **`SwapLink::pieces`** are the removed solution's own pieces, ascending,
  and **may be empty**: a copy of a solution by a turn alone is in its
  group with no piece named. A solve never saves one, but a list can hold
  them (saved with more kept than the stored settings say). The Details
  needs a line for it ("#k: #j turned"). Open for the user: whether such
  lists should be read by the symmetry they bear out
  (`savedSolutionKeys().symmetry`) instead of the stored one.
- **Which link a solution gets:** each group is walked from its first
  solution outward, so a link leads to the kept solution by the fewest
  steps; between two solutions the turn with the fewest pieces, then the
  earliest (none, the rotations, the mirrors). It does not depend on the
  hash values.
- **No more pieces than the limit:** when a problem places 3 pieces or
  fewer (2 with limit 2), every two of its solutions that leave out the
  same pieces are similar, so they are one group: the rule lets every piece
  differ.
- **The hash** is only the way pairs are found; a pair is compared piece
  by piece (the 128-bit forms the merge compares solutions by) before it
  is joined. `detail::findSwapsHashed` cuts the hash values to a mask: the
  audit's hook for collisions, already used by a test.

## Status

| Stage | State |
|---|---|
| 0 Worktree | done 2026-12-12: worktree from main at 96cd6f12 (select-speed merged), dev and release built, fixture copied (6 min) |
| 1 Core | done 2026-12-12: `SolutionKeyer::turns` and `pieceForms` (`key()` untouched); `app/solution_swaps.{h,cpp}` with `findSwaps` (hash, then a piece-by-piece comparison; stop and progress), `swapComparisons` (stage 2's bound) and `detail::findSwapsHashed` (the hash cut to a mask, for tests); the fixture moved to `tests/data/puzzles/swaps/` (at the top level the `imports` case failed on it and the `app dump` case ran over 9 minutes on it without ending: there are no recordings for it). `tests/unit/app/test_solution_swaps.cpp`: 18 `[swaps]` cases, 3 s together in the dev build, none `[slow]`: the fixture's 11 and 8 groups, kept lists and links; the order; a made-up puzzle for each part of the rule; every group and link beside a comparison without a hash; the forms beside the cells on four grids; colliding hash values; stop; progress. Suites: `just test-all` 159 of 159 (558 s on a loaded machine), `just test` 31 of 31 (187 s), `just check` on the four changed sources and `check-names` clean with no suppression, ASan and UBSan on `[swaps],[merge]` 157 cases clean (161 s). The table's rows 2 and 4 hold under `keepRotations`, not `keepMirrors`: see the finding under the table and "Stage 1 notes" |
| 2 Document and engine | done 2026-12-12 (suites below): `SolutionsToDelete::Swaps2`/`Swaps3`, `deleteSolutions` one step "Remove swaps of 2 similar pieces" / "… 2 or 3 …" (none when nothing goes, counts untouched), with `SwapsToDelete` (the order the list is taken in; groups the engine already found on that same list). Core additions: `findSwapsInOrder` (the list in a given order, so the first of each group **as shown** stays: the Solver tab's sort is `solution.page`'s view, not the stored order, so the plan's `{problem, limit}` gained `sortBy`/`descending`), `SwapSearch` (a `BackgroundJob` on its own copy of the problem and shapes), `kSwapComparisonsInPlace`. **`mirrored` as the user sees it** (coordinator's decision): a mirror of the grid, or on the cube grid with a result one cell thick along exactly one axis a turn that reverses that axis, a mirror that reverses it counting as a turn in the plane; other grids and bars keep the grid's flag. Engine: `solution.swaps {problem, limit, sortBy?, descending?, background?}` → `{job, comparisons, found}`, `found` = `{solutionsVersion, total, remove, groups, removed: [{solution, like, mirrored, turned, pieces: [{label, name}]}]}` (`pieces: []` for a copy by a turn alone); `solution.swapsStop`; events `solution.swapsProgress`, `solution.swapsEnded` (with `found`); `solution.delete` `which` gains `swaps2`/`swaps3` with `sortBy`/`descending`, recomputing unless the engine holds that problem's last groups for the same revision, list version, limit and order. **Job threshold: 10⁷ comparisons** (`swapComparisons`), measured 7 to 11 ns each in the release build (strips of 12 to 30 pieces, 2,000 to 10,000 solutions), so the reply blocks the engine for at most some 0.1 s; above it, or with `background`, a job. Tests: `test_solution_swaps.cpp` 21 cases (the mirrored rule beside one from the result's cells; #34, #37, #6 mirrored; #1 turned in the plane not mirrored, turned over mirrored, both with no piece; the order; the job), 4 in `test_document_solving.cpp` (one step each limit, undo in place, counts, save/reopen 11 and 8, order and given groups, turned copies, a sliding list), 2 in the engine's `test_engine.cpp`, the API tables, the contract's `solution_swaps`. Suites: `just test-all` 159 of 159 (545 s, loaded machine), `just test-asan` 157 of 158 (30 min, loaded): the known load flake `assembly_explorer_prepared_beside_the_calls` in the contract, which passed alone on the ASan engine with `solution_swaps`, `just check` on the 10 changed sources clean (no suppression), contract and `api-docs` (in test-all), `just app-gen` (the staleness test in app-test), `just app-check` clean, `just app-test` 1525 of 1526 then clean (the one a British spelling of "canceling" in ARCHITECTURE.md, fixed; `spelling.test.ts` passed after). No recording needed the new methods (`npm run record` not run) |
| 3 Command line | done 2026-12-12: `shapelogic_cli FILE --swaps 2|3 [--problem N] [--out OUT] [--json]` (`swapsMode` in `cli/main.cpp`, the report in a new `cli/swaps_report.{h,cpp}`): a line as the dialog's ("43 solutions form 11 groups of solutions that differ only by a swap of 2 similar pieces. The first solution of each group in the list stays; 32 solutions go.", or "No swapped solutions: …"), each group with the kept one first, then each removed solution's Details line (`swapReason`, the same words as stage 4's `swapLine`: pieces by shape name, or label where unnamed; solutions numbered from 1 in the saved order); `--json` the engine's `found` (`SwapsFound`); `--out` the file written through `Document::deleteSolutions` with the groups found (FILE only read and refused as `--out`; counts kept). `--problem N` counts from 0 like `-o`, goes with `--swaps` only; `--swaps` takes only `--problem`, `--out`, `--json`; sliding and stacking puzzles refused. `--merge`'s same-file check and document opening became helpers both modes use; `merge_report`'s JSON escaping is public (`jsonString`); `--out` alone now says it goes with `--merge or --swaps`. No core or engine change. Help text in `options.cpp`; the guide's command-line page is left to stage 5. Tests: `test_cli.py` `test_swaps` (11 and 8 groups, every solution in one group, three Details lines, `--json` against `solution.json#/$defs/SwapsFound`, `--out` with 11 and 8 saved solutions and `assemblies="43"` that loads with nothing left to remove, the input unchanged, 9 refusals) and the help check. Suites: `just test` 30 of 31, the one failure `architecture-map` on stage 4's new `web/src/renderer/solver/swaps-text.ts` (no map line yet; not this stage's), 182 s; the `cli` test alone after the last change all passed (29 s); `just regress-text` 86 of 86 runs match (it builds `build/release` first); `just check` on the four changed sources clean, no suppression |
| 4 Solver tab | done 2026-12-12: `solutions-card.ts` MENU gains `sw2` "Remove swaps of 2 similar pieces" and `sw3` "Remove swaps of 2 or 3 similar pieces" after `nda` (`brickOnly`: `manageMenu(takeApart, brick)`, shown for the brick family, tilted trays included); `workspace.ts` `RemoveWhich` gains `swaps2`/`swaps3`: `removeSwaps` calls `solution.swaps` in the pager's sort, `askSwaps` reads the list's numbers (`solution.page`, assembly + 1), marks the rows that go (`SolutionsCard.mark`, kept as the list scrolls; `#slvSpace[data-marked]`), asks with a Details fold (`askChoice` on the `confirm` dialog, Remove in red), Remove sends `solution.delete` `swaps2`/`swaps3` with the same `sortBy`/`descending`, Cancel clears the marks, `remove` 0 flashes "No swapped solutions"; a job (`SwapsJob`): its progress and Cancel in the analysis box (`#slvAna[data-swaps]`, `solution.swapsStop`), the question on `solution.swapsEnded` (a stop or failure flashed). The words in a new DOM-free `solver/swaps-text.ts` (`swapsQuestion`, `swapLine`, `swapsDetails` capped at 500 lines then "… and N solutions more"). On the fixture: "Remove 32 solutions?" / "Remove 35 solutions?", Details "#3: #2 with 24 x 25 and 20 x 25 swapped", "#34: #1 mirrored, with 17 x 20 and 20 x 25 swapped", "#5: #1 with 22 x 24, 24 x 25 and 22 x 25 rearranged". Tests: `web/tests/unit/renderer/swaps-text.test.ts` (15: every line kind, both wordings, singulars, the cap, the job's words); `web/tests/e2e/solution-swaps.e2e.ts` (2 tests, 8 s side by side: the fixture's 32 marked, Cancel, Remove to 11 with the engine's step name, nothing left flashed, Ctrl+Z to 43, 35 marked and 8 left, the list sorted by number descending keeping the last of each group; a 2x4x5 box of dominoes, 83442 assemblies, compared as a job: progress, Cancel, then to its end, the question with 500 Details lines and the rest counted, Remove to 3); one line each in `solver.e2e.ts` (shown on a brick puzzle), `tilted.e2e.ts` (shown on a tilted tray), `sliding.e2e.ts` (hidden). Suites: `just app-check` clean, `just app-test` 1541 of 1541 after the plan's British "canceling" spelling in stage 2's row was reworded, `solution-swaps.e2e.ts` 4 runs all passed, `solver.e2e.ts` + `tilted.e2e.ts` + `security.e2e.ts` 19 of 19 (13 s), `sliding.e2e.ts` 21 of 21 (`E2E_WORKERS=1`, 64 s). The guide's `solutions-manage` crop (`guide-pages.docs.ts`) gains the two items: retaken with the other screenshots |
| 5 Documentation | done 2026-12-12: decision record `docs/decisions/0065-remove-swapped-solutions.md` (the rule, why not stricter, chains, the symmetry with the stage 1 finding on flat results, "mirrored" as the user sees it, turned copies with no piece, the first in the order shown stays, the counts kept, the engine recomputing or reusing its groups on delete, the job above 10⁷ comparisons, the user's five decisions); there is no decisions index, so it is named on ARCHITECTURE.md's map lines of `solution_swaps`, `swaps_report` and `swaps-text.ts` and in the app section's Rules list (no new prose). The guide: `solver-tab.md`'s Manage solutions gains the two items and a "Removing swaps of similar pieces" part (the bevel file's question, Details, Remove, Cancel, undo, the list's order, the counts, the job, brick only); `command-line.md` gains the Swaps mode, `--swaps 2\|3` and `--problem n` in the options table, a `--swaps` section (`--problem`, `--out`, `--json`, the report) and the exit codes. No new screenshot references. `docs/API.md` was already current (`api-docs` passed). `docs/TEST-SUITES.md`: rows for the `[swaps]` cases (27, 3.7 s; the core's 21 3.2 s, the document's 4 0.3 s, the engine's 2 0.4 s), the contract's `solution_swaps` (0.4 s), the CLI's `test_swaps` (1.1 s beside the others, the `cli` test 27 s), `swaps-text.test.ts` (15, 0.4 s) and `solution-swaps.e2e.ts` (8 s, stage 4's figure). Checks: `ctest -R "architecture-map\|api-docs"` passed, `spelling.test.ts` passed, `just site-build` built with every internal link valid and 19 of 20 site tests: "the demo is the current app" fails until the demo is rebuilt (`just site-demo`, the coordinator's) |
| A Audit | done 2026-12-12 (Fable 5.2, which built none of it; fixes in the working tree, message in `build/commit-msg-A.txt`). **Checked and sound, nothing changed:** the rule against the decision and the guide at both limits (an unplaced piece never links, a stale solution stays, the turns are `solutionSymmetry`'s, exact turned copies are one group; a 20-piece list on the cube grid with mirrors against the comparison without a hash); the hash cannot link by itself (every candidate is compared piece by piece: with `detail::findSwapsHashed` and the hash cut to three bits the groups are the same, and a comparison made to pass by mistake fails the tests); delete removes what the query showed on an unchanged list in every sort order, and the engine takes its kept groups only for the same revision, list version, limit and order (three new engine sections; taking them by limit alone trips the document's assert); undo, redo, save, reopen and the counts; the job (progress, `solution.swapsStop`, a second call, a document replaced, a problem removed); the stop against the end, which is inherent and no fault (660 runs on the release engine in both orders: always one `solution.swapsEnded`, the one the stop's reply says, so the contract test's retry hides nothing); the command line (each refusal, `--out` never the input, by name, symlink or hard link, the counts kept). **Found and fixed, all in the Solver tab's handling of a job (`workspace.ts` `offerSwaps`, `swaps-text.ts` `swapsOffer`):** (1, medium) the job's question took an open question's place: "Delete 1 solution?" became "Remove 83,439 solutions?" with the red button where Delete was; it now waits for the dialogs to close. (2, low) it came over another tab; it now waits for the Solver tab to show the problem's own list. (3, medium) it was asked of a list changed during the job, with the old count and marks, and Remove took another set; any change now drops the groups with "The puzzle changed since its solutions were compared: nothing removed". (4, low) the list sorted again during the job made "the first in the list stays" untrue; dropped with its own line. (5, low) Cancel pressed as the job ended still brought the question; dropped with the cancel's line (covered by `swapsOffer`'s unit test alone: the race cannot be made in an e2e test). (6, low, wording) the times said 7 to 11 ns a comparison and 0.1 s at the bound; a solve's list of few, long groups takes 17 ns there (0.17 s) and 28 ns for the whole box of dominoes: header, decision 0065, ARCHITECTURE.md and the API's summaries corrected. **Found, written down, not changed:** `solution.delete` with `swaps2`/`swaps3` and no groups kept compares in its call, with no progress and no stop (1 s for 5,000 solutions of 20 pieces by three, 4 s and 26 s for the 83,442 dominoes); the Solver tab no longer reaches it for a long list, and the API and the decision now tell clients to call `solution.swaps` first. Memory is about 14 bytes a key: 0.5 GB and 1.9 GB for the dominoes by two and three, and some 19 GB for a million solutions of 20 pieces by three, bounded only by the 2³² keys the plan chose. **Tests added:** `solution-swaps.e2e.ts`'s third test (five jobs on the box of dominoes; fails without fix 1), 5 `swapsOffer` cases, 3 engine sections, the 20-slab list beside the comparison without a hash, a flat layout with its thin axis along x, y and z (the fixtures had z alone: a wrong axis in `MirrorSeen` passed every test), two hidden benchmarks (`[.bench][swaps-speed]`). No test skipped, loosened or given more time. **Speed (release, quiet machine; docs/TEST-`just test-all` 159 of 159 (13.6 min beside other work on the machine); `just test-asan` 157 of 158 in 40 min, the one the known load flake of the contract suite (`assembly_explorer_prepared_beside_the_calls`), whose ASan run alone then passed (110 s); `just check` on the two changed test files clean; `just app-check` passed; `just app-test` 116 files, 1,546 tests passed (98 s, the engine tests on the release build); `solution-swaps.e2e.ts` 3 passed (30 s) and again three times over (9 passed); `just site-build` built, every internal link valid, 19 of 20 site tests ("the demo is the current app" until the coordinator rebuilds the demo). Not run: `just app-e2e`, `just test-tsan` (no threaded code changed), the regression tiers (no solver code changed).md "Swap speed"):** 5,000 solutions of 20 pieces under 16 turns 0.16 s by two (16.8 million comparisons) and 1.05 s by three (108 million), 9.6 ns each; both run as jobs in the engine (the reply in 1 ms, 0.22 s and 1.15 s to the end, Cancel answered in the stop's reply); 5,952 domino assemblies (10 million comparisons, the bound) 0.17 s in the reply; all 83,442 3.9 s and 25.8 s (the jobs 5.3 s and 27.7 s); the command line 0.55 s and 1.06 s (124 MB) for the made-up list, 4.5 s and 25.8 s for the dominoes. **Suites on the final tree:** `just test-all` 159 of 159 (13.6 min beside other work on the machine); `just test-asan` 157 of 158 in 40 min, the one the known load flake of the contract suite (`assembly_explorer_prepared_beside_the_calls`), whose ASan run alone then passed (110 s); `just check` on the two changed test files clean; `just app-check` passed; `just app-test` 116 files, 1,546 tests passed (98 s, the engine tests on the release build); `solution-swaps.e2e.ts` 3 passed (30 s) and again three times over (9 passed); `just site-build` built, every internal link valid, 19 of 20 site tests ("the demo is the current app" until the coordinator rebuilds the demo). Not run: `just app-e2e`, `just test-tsan` (no threaded code changed), the regression tiers (no solver code changed) |

## Stages

**Commits:** commit after every finished stage, on the plan's branch
only; no commit is made on main. Never push. The merge into main comes
after stage 5, the audit, the screenshots and the demo, when everything
is clean and passing (the user asked for it on 2026-12-12). The stage agent
writes its commit message to `build/commit-msg-<stage>.txt`; the
coordinator stages everything and commits with it.

**Agents:**

| Stage | What | Agent | Effort |
|---|---|---|---|
| 0 | Worktree and branch | Opus 5.5 (coordinator) | medium |
| 1 | Core: piece forms, `findSwaps`, unit tests | Fable 5.2 (Opus 5.5 xhigh as fallback) | high |
| 2 | Document command, engine API, contract tests | Opus 5.5 | high |
| 3 | Command line | Opus 5.5 | medium |
| 4 | Solver tab: menu items, dialog, preview | Opus 5.5 | high |
| 5 | Decision record, guide, API docs, test times | Opus 5.5 | medium |
| A | Audit of the rule and the whole feature | Fable 5.2 (Opus 5.5 xhigh as fallback) | high |

Per the test-suite rule, tell the user the expected time (docs/TEST-SUITES.md)
before each suite run, and run only the e2e specs a change touches.

### Stage 0: worktree

**Agent:** Opus 5.5, medium.

- `git worktree add ../feature_swap-dedupe -b feature/swap-dedupe main`.
- `just app-install` in it, then `node web/node_modules/electron/install.js`
  (a new worktree's install skips Electron's script).
- `just build dev`.
- Copy `tmp/SquareDissection-bevel1.xmpuzzle` (1 KB, the user's puzzle) to
  `tests/data/puzzles/swaps/SquareDissection-bevel1.xmpuzzle` as the fixture
  (stage 1 moved it there from the top level: see "The fixture's groups").

### Stage 1: core

**Agent:** Fable 5.2, high.

- `SolutionKeyer::pieceForms` as above (merge_keys.{h,cpp}).
- `app/solution_swaps.{h,cpp}` with `findSwaps`; add to the core's CMake
  source list.
- Unit tests `tests/unit/app/test_solution_swaps.cpp` (`[swaps]`):
  - **The fixture:** the four rows of "The fixture's groups", exactly
    (`keepMirrors` set through the stored Solver settings). Kept with
    limit 2: 1 2 4 5 6 17 19 21 23 26 40; with limit 3: 1 2 4 17 19 21 23 40.
    The link of #3 is #2 with `24 x 25` and `20 x 25`, turn 0; the link of
    #34 or #37 is mirrored; with limit 2, #1 and #5 are in different groups.
  - **The kept one follows the order:** the list sorted another way
    (`Problem::sortSolutions`) keeps the first of each group in that order.
  - Small made-up puzzles: two identical pieces (one part, count 2)
    swapping with a third; one piece moved within a hole (linked at both
    limits); a three-piece cycle (linked at 3, not at 2); a piece unplaced
    in one solution and placed in the other (not linked); a stale solution
    (stays alone); `keepRotations` stored (no turns); a sliding puzzle (all
    alone); an empty list; one solution; limit 1 or 4 (error).
  - **A hash-free cross-check:** a brute-force O(n²·T) comparison of the
    multisets, for both limits, on the fixture and on a random shuffle of
    its saved order, gives the same groups.
  - Stop: a stopped token returns promptly with an error, no groups.
- `test_merge_keys` stays green.
- `docs/ARCHITECTURE.md`: a map line for `app/solution_swaps.{h,cpp}` and
  the test file.
- Done when `just test` passes (162 s) and `just check` passes (4.3 min)
  with no new suppressions.

### Stage 2: document and engine

**Agent:** Opus 5.5, high.

- `SolutionsToDelete::Swaps2` and `Swaps3` (`app/document.h`).
  `deleteSolutions` computes `findSwaps` with the limit and removes every
  index but each group's first, as one step "Remove swaps of 2 similar
  pieces" or "Remove swaps of 2 or 3 similar pieces". Nothing to remove:
  no step (as the other kinds).
- Engine (`api/solution.json`, `engine/methods_solution.cpp`,
  `engine/convert.cpp`):
  - `solution.swaps` `{problem, limit: 2|3}` → `{groups: [[SolutionId…]…],
    removed: [{solution, like, mirrored, turned, pieces: [shape names]}],
    total, remove}`: read only, for the dialog. A long run is a job
    reporting progress and taking Cancel, as `solution.analyse` does;
    decide from stage 1's bound.
  - `solution.delete` `which` gains `"swaps2"` and `"swaps3"`. The engine
    recomputes rather than taking a list of ids, so a list edited between
    the query and the delete cannot remove the wrong solutions.
- Regenerate `web/src/engine/api.generated.ts`; `api-docs` stays green.
- Tests in `test_document_solving.cpp`:
  - one undo step for each limit;
  - undo brings every removed solution back in its place;
  - the counts are unchanged;
  - save and reopen keeps 11 (limit 2) or 8 (limit 3) solutions.

  Engine and contract tests for both methods on the fixture.

### Stage 3: command line

**Agent:** Opus 5.5, medium.

- `shapelogic_cli FILE --swaps 2|3 [--problem N] [--out OUT] [--json]`:
  prints each group (kept first) and each removed solution's reason, the
  same lines the dialog's Details shows. With `--out` it writes the file
  with them removed (FILE is only read). With `--json` it prints the
  engine's `solution.swaps` result. Follow `--merge`'s pattern in
  `cli/main.cpp` and `cli/options.cpp` (help text included).
- A CLI test in `tests/cli/test_cli.py`: the fixture prints 11 groups with
  `--swaps 2` and 8 with `--swaps 3`; `--out` writes a file with that many
  saved solutions, which loads.

### Stage 4: Solver tab

**Agent:** Opus 5.5, high.

- `web/src/renderer/solver/solutions-card.ts`, `MENU`'s "Remove assemblies"
  section, after `nda`:
  - `k: 'sw2'`, label "Remove swaps of 2 similar pieces", title "Remove
    the solutions that are another solution with one piece moved or two
    similar pieces swapped; the first of each stays", kb "Swaps 2";
  - `k: 'sw3'`, label "Remove swaps of 2 or 3 similar pieces", title "The
    same, also counting three similar pieces rearranged", kb "Swaps 3".

  Shown only when the problem's family is brick (as `canTakeApart` reads
  the family; tilted trays included).
- `workspace.ts`: `RemoveWhich` gains `'swaps2'` and `'swaps3'`. Choosing
  an item:
  1. calls `solution.swaps`;
  2. marks the removed rows `will-del`;
  3. opens the confirm dialog with the text above and the Details fold.
     Each removed solution reads "#k: #j [mirrored|turned,] with A and B
     swapped", "with A moved" or "with A, B and C rearranged".

  Remove calls `solution.delete` with the matching `which`. Cancel clears
  the marks. "No swapped solutions" flashes when `remove` is 0.
- Renderer edits reload the user's open window. If a solve is running
  there, build and test in a scratch copy first.
- Tests: a unit test for the dialog's text and Details lines; one e2e
  spec `tests/e2e/solution-swaps.e2e.ts` (open the fixture; Manage
  solutions ▸ Remove swaps of 2 similar pieces: 32 rows marked, Remove, 11
  rows, Ctrl+Z, 43; then the 2-or-3 item: 35 marked, Remove, 8 rows). Run
  that spec alone, not `just app-e2e`.

### Stage 5: documentation

**Agent:** Opus 5.5, medium.

- A decision record `docs/decisions/00NN-remove-swapped-solutions.md` (the
  next free number; 0064 is taken on feature/slide-pause-keep-work). It
  records:
  - the rule: all but at most 2 or 3 pieces identical, one moved piece
    included;
  - why not stricter: the bevel file's notches and one-cell shifts;
  - chains;
  - the symmetry, from `solutionSymmetry`;
  - the first in list order stays;
  - the counts are unchanged;
  - the engine recomputes on delete;
  - the user's five decisions.
- The guide: `site/src/content/docs/docs/solver-tab.md`, the two new items
  of the Manage solutions menu, with the bevel file as the example.
- `docs/API.md` for the engine changes. In `docs/TEST-SUITES.md`, the new
  unit cases, the CLI test and the e2e spec with their measured times.

### Audit A

**Agent:** Fable 5.2, high.

Read the code and tests cold, without this plan's reasoning. Check:

- **The rule matches the docs** for both limits: a piece unplaced on one
  side never links, stale solutions stay, and the turns are exactly
  `solutionSymmetry`'s.
- **The hash cannot cause a false link.** Every candidate is verified.
  Build a collision on purpose with a test hook.
- **Delete removes exactly what the query showed** on an unchanged list,
  and is safe on a changed one.
- **Undo, save, reopen and the counts behave as documented.**
- **Speed:** time `findSwaps` on a large made-up list (5,000 solutions, 20
  pieces, cube grid with mirrors) at both limits, check that the job and
  Cancel take over above the bound, and record the times in TEST-SUITES.md.

Fixes go in as audit commits with tests.
