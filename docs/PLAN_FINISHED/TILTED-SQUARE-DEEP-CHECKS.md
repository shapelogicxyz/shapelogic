# Plan: the Tilted Square deep checks (the other tilts)

## Context
Split out of `docs/PLAN_FINISHED/TILTED-SQUARE-PLAN.md` on 2026-12-05. That
plan's stages A to G are built and shipped (v2.1 and after); its stages H
and I, "the other tilts", were planned on 2026-11-24 and never started, and
live here now. Read that plan's Decisions section and stages A and G first:
the tray, its placements and the Placements job (`tilted::placements()`,
`PlacementFit`) are what this plan builds on. Choosing a tilt by hand is
already built (Tilt & tolerance); this plan adds the automatic "try every
tilt" after a solve.

## Status
- [x] Stage 0: the worktree (`feature/tilted-tilts`), 2026-12-07, made from
  e75c9e0 (main plus the sliding Switch merge). `just build`, `just build
  release` and `just app-install` passed there.
- [x] Stage H: the other tilts, core and engine (2026-12-07; decision
  0056). `core/shapelogic/model/tilt_result.h` and `Problem::otherTilts`;
  `core/shapelogic/app/tilt_fit.{h,cpp}` (`TiltFit`, `AssemblyForms`, the
  limit in `TiltLimits`); `TrayEdits::tiltsStart`, `tiltsStop`,
  `tiltsProgress` and the start in `Document::poll`
  (`document_tilted.cpp`, `document.cpp`); `<otherTilts>` in
  `io/puzzle_file_tray.cpp`; `SolverSettings.otherTilts`,
  `ProblemSummary.otherTilts`, `tray.tiltsStart`, `tray.tiltsStop`,
  `tray.tiltsStatus`, `tray.tiltsProgress`, `tray.tiltsEnded`, and
  `solution.page` and `solution.get` with `tilt`. What stage I needs is in
  `docs/handoff/tilted-square.md` (its last section), with the fixtures'
  times: Triple Play 0.06 s, the eight by eight tray 0.96 s (release).
  What differs from the stage's text below:
  - Each tilt's result goes into the problem as the tilt ends (a revision
    each), not at the job's end. The try the document starts has no undo
    step, its results belong to its solve's; a try by hand is one step
    ("Try other tilts P1"), and it tries the tilts without a finished
    result (every one when all are finished).
  - The count is of arrangements within one board too: Triple Play's "One
    face up" has 2 assemblies as solved at 1 down 3 over (the second the
    first turned half around; that solve has no symmetry breaker) and 1 at
    that tilt when tried from 1 down 2 over, on one of its six boards.
  - The limit is on the assemblies compared, in the order found; at the
    limit the count is the arrangements among them (the eight by eight
    tray's straight tilt: 99,363, "at least"). "At least" also when the
    list of a tilt's boards is not complete.
  - The results go with any edit of the problem's pieces and any change
    of the tray (its tilt and placement too: each changes the board), not
    only with its width, height, walls and allowance.
  - `<tilt>` has `finished` beside the attributes named; the summary
    lists every other tilt, those not tried as `waiting`; `solution.get`'s
    `board` is a whole `Tray`; `tray.tiltsStart` answers `{total,
    revision}`.
  - One piece of work for the core and the engine, not a commit for each
    engine addition; the site's demo is not rebuilt (stage I's `just
    site-demo`).
  Tests: `tests/unit/app/test_tilt_fit.cpp` (12 cases: the form against
  a comparison written apart, Triple Play at 1 down 3 over and set to 1
  down 2 over with and without turning over, one list a tilt against the
  boards solved one by one, the limit and the kept assemblies, the start
  by hand, a stop, the switch, what drops the results, the file), one
  model and two file cases, rows in `test_api_tables.cpp` and
  `test_change_audit.cpp`, the contract test `tilted_tilts`. With the
  comparison of the forms taken out four of the new cases fail (the two
  of one list a tilt, Triple Play at 1 down 2 over, the start by hand);
  the start after a solve showed in two existing cases (one turns the
  switch off now, the change audit's run case waits for the try), and the
  audit asked for the rows of the two new commands.
  Gates (the suites the stage touches, on a machine other sessions
  loaded): the `[app]`, `[io]`, `[model]`, `[engine]` and tilted unit
  cases (345 cases), the new cases under ASan (17) and the threaded ones
  under TSan (11), the tilted contract tests against both sanitizer
  engines, `ctest --preset dev -R "^(contract|api-docs)"`, `just regress
  --tier all` (31 of 31), `just regress-text --tier all` (134 of 134),
  `just check`, `just check-names`, `just app-check`, `just app-test`
  (1135 tests), the tilted e2e spec as it is (7 tests, three times): all
  passed. Not run: `just test-all`, the whole of `just test-asan` and
  `just test-tsan`, the rest of the e2e suite.
- [x] Stage I: the other tilts in the Solver (2026-12-07). The switch
  (`otherTilts` in `solver/boxes.ts`), the tabs over the Solutions list
  and another tilt's list (`state/other-tilts.ts`, `solutions-card.ts`,
  `SolutionPager` with `tilt`), its rows drawn on their own board
  (`Player`, `View3D.setTiltBoard`), Use this tilt, the try's progress and
  Stop and Try other tilts in the Run section (`run-card.ts`, `Solves`'
  `tilts`); the guide's "The other tilts" section and screenshot, webui-spec
  13.4, the release notes, the demo rebuilt (and refusing
  `tray.tiltsStart`). What differs (a tab's progress is a percentage, no
  playback for another tilt's row, the e2e race fixed in `solverSettled`
  for every spec) and the gates are in `docs/handoff/tilted-square.md`'s
  last section: `just app-check`, `just app-test` (1144 tests), the tilted
  e2e spec three times (8 tests), the solver spec once, `just site-demo`,
  `just site-build`, all passed. The two questions below are still for
  the review.

## Who builds each stage

| Stage | Work | Complexity | Model | State |
|---|---|---|---|---|
| 0 | The worktree and its builds | Low | Opus 5.5 High | Done |
| H | The other tilts: the job, the kept assemblies, the file, the engine | High: assemblies of many boards made one list without losing or doubling one | Fable 5.2 High | Done |
| I | The other tilts in the Solver | Medium: tabs, a second list, the 3D view at another tilt | Opus 5.5 High | Done |

The rule behind the choice: Fable for the stages where a wrong answer is
hard to see (counts and boards that tests must pin exactly), Opus for the
stages whose mistakes show on screen or in a failing test.

## What the user asked for

The user, 2026-11-24: when a tilted problem is solved, also check whether
the pieces fit at the other tilts, and show in the Solver's Solutions
card which tilt each assembly belongs to, the tilts that take none
included ("0 results" at every other tilt is the good news a designer
wants). The user's answers to the four questions asked that day:
- **Every placement** at each other tilt (stage G's boards), not the best
  one alone: a 0 must mean the pieces fit nowhere at that tilt.
- **The assemblies themselves**, listed and shown in 3D at their own
  tilt, not counts alone.
- **After every solve**, by itself, behind a switch of the problem's
  Search Options that is on at first.
- **Saved in the file** with the problem, as its solutions are.

**The tilts tried.** Straight (0 down 1 over) and 1 down 1 over to 1
down 6 over: seven tilts. The tray's own tilt is the ordinary solve and
is not tried again; a tray at a tilt outside the seven (2 down 3 over)
has all seven tried. Everything else is the tray's: width, height, walls,
allowance, and the problem's Pieces may be turned over. Only the slope
and the shift change.

**One list per tilt.** At one tilt the pieces may fit on several boards,
and an arrangement small enough fits on more than one of them (the boards
overlap). Sliding the grid does not change how the pieces lie against
one another, so such an arrangement is one assembly of that tilt, kept
once. Two assemblies of a tilt are the same when one is the other moved
by whole cells or turned by quarter turns in the tray's plane (stage G's
rule for boards), and also mirrored when the pieces may be turned over.
The count of a tilt is of these, and each kept assembly remembers the
board (its shift) it was first found on, which is where it is drawn.

## Stage 0: the worktree

Stages A to G of the finished plan are on main; H and I are built in a
worktree of their own.
1. From main, make the branch and its worktree:
   `git -C /Users/colin/git/shapelogic/shapelogic worktree add /Users/colin/git/shapelogic/feature_tilted-tilts -b feature/tilted-tilts main`.
2. Build there: `just build` (dev), `just build release`, `just app-install`.
3. From here on stages H and I work only in
   `/Users/colin/git/shapelogic/feature_tilted-tilts`, never in the main
   checkout (`/Users/colin/git/shapelogic/shapelogic`): the user's app runs
   from it, and saving under `web/src/renderer` reloads its open window.
   This plan stays in the worktree's `docs/PLAN_REVIEW/`, where the stages
   keep its Status, until it is finished and moves to
   `docs/PLAN_FINISHED/`.

## Stage H: the other tilts, core and engine

1. **The job** (`core/shapelogic/app/tilt_fit.{h,cpp}`, `TiltFit`, on
   `PlacementFit`'s pattern, sharing its board loop where it can). For
   each tilt in turn: `tilted::placements()` of the tray at that slope,
   then an ordinary solve of the problem on each board, on a puzzle of
   the job's own, its assemblies kept (not `justCount`). The boards'
   assemblies go into the tilt's one list through a canonical form (the
   pieces' cells moved to the origin, the least of the four or eight
   turns), which the tests check against a form written separately. A
   written limit on the assemblies kept per tilt for the comparison
   (100,000 to start); past it the count says "at least". The assemblies
   kept to show follow the problem's own solution limit and drop, as the
   ordinary solve's do. Progress: the tilt, the board of how many, the
   solve's fraction. A stop keeps the tilts finished; the one under way
   and those after it are marked not finished.
2. **When it runs.** The document starts it when a tilted problem's solve
   ends finished (not paused, stopped or failed) and the problem's
   `otherTilts` setting is on (in its solver options, as `flipPieces`
   is: `"otherTilts"`, absent meaning on). It is an analysis to the
   document: the document is frozen while it runs (decision 0011), so an
   edit waits for it or stops it. It can also be started by hand, for a
   problem solved with the switch off or a run that was stopped. The
   tilt results go wherever the problem's solutions go (`solve.start`,
   `solve.reset`, `removeAllSolutions`), and also when the tray's width,
   height, walls or allowance change.
3. **The model and the file.** `Problem` holds the results: for each tilt
   tried, its slope, finished or not, the boards tried of how many, the
   count (exact, or at least) and the kept assemblies with their shifts.
   A ShapeLogic-only `<otherTilts>` element of the problem, after its
   solutions, one `<tilt>` each (`down`, `over`, `boards`, `tried`,
   `assemblies`, `atLeast`), its assemblies written as the solutions'
   are, with `shiftX` and `shiftY`. Written only when there are results,
   so every other file is written as before; the original skips it (it
   need not read our files).
4. **The engine** (each addition its own `Engine:` commit):
   - `SolverSettings.otherTilts` with `flipPieces`;
   - the problem's summary in the snapshot: `otherTilts`, one entry a
     tilt (`down`, `over`, `degrees`, `state` waiting, running,
     finished or stopped, `assemblies`, `atLeast`, `boards`, `tried`);
   - `tray.tiltsStart`, `tray.tiltsStop`, `tray.tiltsStatus` and the
     events `tray.tiltsProgress` and `tray.tiltsEnded`, as the fit's;
   - `solution.page` and `solution.get` take an optional `tilt` (`down`,
     `over`): that tilt's assemblies (found order and Pcs only), the
     placements in that tilt's grid, and with `solution.get` the board to
     draw them in: `degrees`, `box`, `corners`, `wallPolygons`, as
     `Snapshot.tray` has them;
   - using another tilt needs no method of its own: `tray.set` with its
     `down`, `over`, placement custom and the assembly's shift.
5. **Tests.** Triple Play at 1 down 3 over: every other tilt finished
   with 0 assemblies and every board tried (the plan's own finding: the
   pieces fit at 1:3 only). Triple Play set to 1 down 2 over: no assembly
   there, and the 1:3 entry equals its own solve over every placement
   with the duplicates removed by the separate form; the same with
   flipping off ("One face up"). An arrangement that fits on two boards
   of a tilt counted once. The limit, a stop, the start by hand, the
   results dropped with the solutions and with a wall changed, the file
   round trip, a file without results written as before; the contract
   test `tilted_tilts`, `python3 api/gen_api_md.py`, `just app-gen`,
   `npm run record`. The time of each fixture measured: the e2e of
   stage I uses Triple Play, and the eight by eight fixture's run is
   noted in the handoff.
6. **Decision record**: 0056, "Other tilts" (`docs/decisions/0056-other-tilts.md`;
   0054 and 0055 went to the sliding Switch plan).
7. **Gates.** Stage G's (`just test-all`, `just test-asan`, `just check`
   on the changed sources, the contract suite), `just app-test`.

## Stage I: the other tilts in the Solver

1. **The switch.** "Also try other tilts" in the Solver's Search Options
   under Pieces may be turned over, tilted problems only, on at first.
2. **The tabs.** Above the Solutions card's list, for a tilted problem, a
   row of tabs that wraps in a narrow card: the tray's own tilt first
   ("1:3 · 2", its title "1 down 3 over, this tray's placement"), then
   the others in the order straight, 1:1 … 1:6, each with its count
   ("Straight · 0", "1:2 · 0"; the angle in its title). A tilt under way
   shows its progress, one not tried yet a dash, one stopped "≥ n". A
   tilt with assemblies stands out; the zeros are quiet but plain.
3. **Another tilt's tab.** Its assemblies as a list (# and Pcs; no DA
   column and no Manage menu: a tilted problem is assembled only), a foot
   such as "2 assemblies · 6 boards tried". Empty, it says so plainly: "No
   assemblies at 1 down 2 over: the pieces fit no placement of the grid
   at this tilt." A row is drawn in 3D at its own tilt: the scene's turn
   and the Solver's tray (outline and walls) from `solution.get`'s board
   in place of the snapshot's (`View3D.syncTurn` takes the override; back
   to the tray's own on the first tab). **Use this tilt** sets the tray to
   it at the assembly's board (`tray.set`, one undo step), after which a
   solve lists those assemblies as the ordinary solutions.
4. **The run card.** The job's progress after the solve's ("Other tilts:
   1:4, board 3 of 6") with its Stop, and Try other tilts on a solved
   problem that has none.
5. **Tests.** `tilted.test.ts` (the tab labels, the states);
   `tilted.e2e.ts`: Triple Play solved, its tabs 2 and six zeros; set to
   1:2 and solved, 0 on its own tab and the 1:3 tab listing the
   assembly, drawn at 1:3, Use this tilt, Undo; the switch off runs
   nothing.
6. **Documents.** The guide's page `puzzle-types/tilted-square.md` (a
   section and a screenshot), `docs/webui-spec.md` section 13,
   `docs/ARCHITECTURE.md`, `docs/handoff/tilted-square.md`,
   `RELEASE_NOTES.md`; `just site-demo` (the renderer changed).
7. **Gates.** `just app-check`, `just app-test`, the tilted e2e spec three
   times, the solver spec once.

**Left for the review of stage I** (asked then, never settled silently):
whether the tray's own tilt should also try its other placements (stage
G's Try every placement does it by hand today), and whether the CLI should
run the other tilts (it solves the tray's own tilt only).

## Not in this plan
- A tray body in the Puzzlecad or STL export.
- Tilts other than straight and 1:1 to 1:6 in the other tilts (2 down 3
  over and the like), and the exports of another tilt's assembly beyond
  the view's own image.
- The Play tab.
- Turning an existing Brick puzzle into a tilted one.
- Tilting the other way. The slope turns the grid one way only; the
  mirror image is had by mirroring the walls and flipping the pieces.
