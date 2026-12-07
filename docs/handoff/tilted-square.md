# Handoff: the Tilted Square mode, stages A to H

The stages of [docs/PLAN_FINISHED/TILTED-SQUARE-PLAN.md](../PLAN_FINISHED/TILTED-SQUARE-PLAN.md),
decision 0045. A to E (geometry, document and engine, front end, drawing,
rectangular trays) are described in the plan's Status and in
docs/ARCHITECTURE.md; this note is Stage F's (fixture, guide and finish)
and, at its end, Stage G's (every placement), the last of the plan. Stage H
(the other tilts, core and engine) is the first of
[docs/PLAN_FINISHED/TILTED-SQUARE-DEEP-CHECKS.md](../PLAN_FINISHED/TILTED-SQUARE-DEEP-CHECKS.md),
decision 0056; its note is the last section.

## Done (Stage F)

### Fixtures (`tests/data/puzzles/tilted/`)
- `make_fixtures.py` makes them through the engine as the front end does
  (`python3 tests/data/puzzles/tilted/make_fixtures.py
  build/release/engine/shapelogic_engine`); no test runs it.
- `TriplePlay.xmpuzzle`: "Triple Play (IPP34)" by Goh Pit Khiam and Jerry
  Loo. 6 by 6, walls (5, 0) and (0, 5), 1 down 3 over, allowance 0.05: 24
  whole cells. Problem 0 (pieces turned over): **1 assembly**, not the 2
  the plan's Stage F text says: the two ways are one another turned half
  round, as the board is, and the symmetry breaker keeps one (Stage B found
  the same). Problem 1, "One face up" (`flipPieces` off, stored): S4 to S6
  are the pieces' mirror images; the script tries all eight mixes, checks
  exactly one goes, and gives the problem that mix (S3, S4, S5): 2
  assemblies (no symmetry breaker with the turns limited).
- `EightByEight.xmpuzzle`: an open 8 by 8 tray, 1 down 2 over, strict: 45
  whole cells filled by five pieces of nine (a split of the board, written
  in the script as a picture): 2 assemblies, 0.3 s.
- The script also writes the demo's example,
  `site/public/examples/demo/tilted.xmpuzzle` (Triple Play's first problem
  and its shapes), and the guide's download,
  `site/public/examples/TriplePlay.xmpuzzle`, a copy of the fixture.
- The folder is below the top level, so the tests that compare every
  top-level fixture with the original skip it, as they skip `new-grids/`.

### Tests
- `tests/unit/io/test_puzzle_file.cpp`: the tilted fixtures are saved byte
  for byte as written (uids aside) and read back to themselves.
- `tests/unit/app/test_document_tilted.cpp`: each fixture opens without a
  notice, its board is the tray's (not made again), its pieces fit, and
  each problem solved again with its stored `flipPieces` gives the file's
  assemblies, as a multiset.
- `tests/cli/test_cli.py` `test_tilted`: the CLI solves every problem to
  the file's count (see the fixes below).
- `web/tests/engine/tilted.test.ts`: each fixture through the client,
  opened quietly, each problem solved with `readOptions` and
  `solveOptions` of its stored settings, as the Solver does.
- `web/tests/e2e/tilted.e2e.ts`: a second test opens Triple Play, checks
  each problem's stored switch and count, resets and solves both. With
  the first test (New, tilt, walls, a piece, the Solver's options) it is
  the plan's e2e spec.

### Guide, demo, docs
- `site/src/content/docs/docs/puzzle-types/tilted-square.md`, in the
  sidebar after Stacking and in the overview's table; the demo page's
  table. Pictures `site/src/assets/screens/tilted-*.png`, taken by
  `web/tests/docs/screenshots.docs.ts`'s "the tilted screenshots".
- The demo (`web/src/demo/main.ts`): a Tilted Square example after
  Stacking (`Example.grid` is a `NewKind`, named by `kindName`), played
  as Assemble Only. The demo rebuilt (`just site-demo`, `--check` passed:
  every example opens and plays).
- `docs/ARCHITECTURE.md` (the fixtures folder, the web section),
  `docs/webui-spec.md` section 13, `RELEASE_NOTES.md` (an Unreleased
  section for the next release to retitle).

## Gates
- `just check` on the two changed C++ test sources, `just app-check`.
- The tilted C++ cases (`bt_tests "[tilted]"`), `test_cli.py`, the new
  engine test and the tilted e2e spec: passed.
- `just gate build unit app site`: all passed (test-all on dev, and twice
  on release; app-check, app-test; site-build with the rebuilt demo). The
  tilted e2e spec passed three times.
- Not run: the oracle (nothing it reads changed; `oracle-roundtrip` still
  waits on the reference checkout, as under Stage A), the sanitizers (only
  test code changed in C++), the other e2e specs.

## Fixed after the stage's first pass (the user: "fix the issues")
- **The CLI keeps pieces one face up.** On a puzzle with a tray it
  follows each problem's stored `flipPieces` (`bt::storedFlipPieces`), in
  the plain solve and with `--save`; `--flip on|off` goes over it and is
  refused on a puzzle without a tray. The quarter turns are worked out in
  one place, `bt::trayPlaneTurns` (`solve_session.h`), which `SolveSession`
  and the CLI share. `test_cli.py` `test_tilted` checks every problem, both
  overrides, the refusals and `--save`.
- **A piece that fits nowhere is marked.** Its row says **Doesn't fit**
  (`shapes-list.ts`, `ShapeSummary.fits`), and a tray change or a wall
  that leaves pieces off the board names them in the status bar
  (`state/tilted.ts` `unfitIds`, `unfitNote`; `tilt-card.ts`,
  `tray-view.ts`). Tests: `tilted.test.ts`, the third test of
  `tilted.e2e.ts`.
- **The disassembly player offers no analysis without a take-apart.**
  On a tilted puzzle it says there is nothing to take apart; on Spheres,
  which had the same button, that the grid has no disassembler
  (`solutions-card.ts`).

- **A rare race in a sliding-session test.** Under load, "sliding
  session: starts not searched completely stay counted over a pause"
  failed once: its run finished before `untilSearching` saw a start
  searched, and that wait fails rather than letting the test's loop try
  again. `searchingOrEnded` lets it try again, as the loop meant to.
- Gates of the fixes: `just gate build unit app` (the race above came up
  in its second release run; fixed, then `just test-all release` twice
  passed), `just check` on the changed sources, the tilted, solver,
  entities, shapes and view e2e specs (tilted three times), `just
  site-demo --check` and `just site-build`.

## Known issues
- The site's research page is what the Tilted Square Tutorial header
  opens; the guide page links to it but the app does not link to the guide
  page.

## Done (Stage G: every placement)

### Core
- `tilted::placements(tray, stop, limits)` (`model/tilted_tray.{h,cpp}`):
  every board the tray gives over every place the grid can lie, each
  once, none that is part of another; the best placement's first with its
  shift; `inUse` the board the tray lies at; `complete` false when
  `PlacementLimits` (boards kept, cells looked at) or the stop cut it
  short. It sweeps the lines `bestShift` sweeps (`sweepLines`,
  `piecesOnLine`, now shared): a cell's whole shifts are a closed set, so
  the cells whole anywhere are all whole on one of those lines where
  pieces have begun and the next thing is an end. `bestShift` gives the
  answers it gave (its tests are unchanged and pass).
- Boards are compared as shapes: moved by whole cells or turned by quarter
  turns they are one, and "part of" is meant the same way. Mirror images
  stay apart (a problem may keep its pieces face up).
- `app/placement_fit.{h,cpp}`: `PlacementFit`, a thread that solves one
  problem on each board with an ordinary `SolveSession` (count only) on a
  puzzle of its own. `Document::trayPlacements`, `fitPlacementsStart`,
  `fitPlacementsStop`, `fitPlacementsProgress`, `fittingPlacements`;
  `solving()` is true while one runs (the document is frozen), `poll()`
  notes its end as a revision of the problem alone and keeps how it ended
  until the tray, a piece or the problem changes.
- A board with fewer cells than the pieces, or one a piece fits nowhere
  on, ends a solve in an error (`TooManyUnits`, `CannotPlace`); the fit
  counts it as taking none and goes on.

### Engine
`tray.placements` (the list: shift and whole cells of each board,
`complete`, `inUse`), `tray.fitPlacements` (the job, with the solve's
options), `tray.fitPlacementsStop`, `tray.fitPlacementsStatus`, the events
`tray.fitProgress` (four times a second at most) and `tray.fitEnded`. The
end is told only once the document is free again (a fit that ends between
the poll's taking in and its telling is told at the next poll), so a client
that hears it can change the tray at once. A replaced document's fit gets a
`tray.fitEnded` with `stopped` true.

### Front end
- `entities/placements-dialog.ts` (words in `state/placements.ts`): the
  list with a picture a board (`tray.preview` at its shift), **Count
  assemblies** / **Stop**, **Pieces of** with several problems, **Use**
  (one `tray.set`: the first board the best placement, another a custom
  shift), **Show more** past 40 rows.
- **Placements…** in Tilt & tolerance (`tilt-card.ts`, the Every
  placement row); **Try every placement** in the Solver's empty card after
  a solve with no assembly (`solutions-card.ts`, `workspace.ts`
  `tryPlacements`), counting at once with the options shown.
- The demo refuses the count as it refuses a solve (`engine-bridge.ts`);
  the list works there.

### Fixture, guide, docs
- `tests/data/puzzles/tilted/OtherDiagonal.xmpuzzle` (made by
  `make_fixtures.py other_diagonal`, which now takes the names of the
  fixtures to make): Triple Play's pieces, the walls at (0, 0) and (5, 5).
  Six boards (24, 24, 24, 24, 24 and 23 whole cells); the best takes no
  pieces, the fifth takes them in 1 way, the others in none.
- The guide's page has an **Every placement** section with a picture
  (`tilted-placements.png`, taken by "the tilted placements screenshot"),
  `docs/webui-spec.md` 13.5, `docs/ARCHITECTURE.md`, decision 0045,
  `RELEASE_NOTES.md`, `docs/API.md` (generated).

### Tests
- `tests/unit/model/test_tilted_tray.cpp`: the best placement first and in
  use; each board listed has its count at its shift, a canonical shift,
  and is part of no other; asked again, the same answer; **the board of
  every shift of a net (60 by 60, 80 by 80 for Triple Play's trays) is part
  of a board listed**, for ten trays (open, with an allowance, 1:1, a
  rectangle, corner walls, scattered walls); a straight tray has one
  board; the board in use; the stop and both limits.
- `tests/unit/app/test_document_tilted.cpp`: the other diagonal (the best
  placement solves to 0, the list has 6 boards, the fit's count of each
  board equals the solve of a puzzle made at that placement, the document
  unchanged but for one revision, the board that takes the pieces used and
  solved), the solve's options (turned over and face up, all eight mixes),
  the refusals, a long fit told as it runs and stopped, a document closed
  with its fit running, a board too small for the pieces; the new fixture
  in the fixtures' case.
- `tests/contract/test_engine.py` `tilted_placements`: the four methods
  and both events, the freeze, the stop, the end with a new document.
- `web/tests/unit/renderer/placements.test.ts`,
  `web/tests/engine/tilted.test.ts` (the fixture and its fit through the
  client), `web/tests/e2e/tilted.e2e.ts` (the list from Tilt & tolerance,
  Try every placement, Use, the solve, Undo).
- Added after a review of the stage: `tests/unit/engine/test_engine.cpp`
  "a fit that ends inside a poll is told once the document is free" (the
  end is not told by the poll it ended in, the document still frozen; the
  next poll tells it before its revision, and a `tray.set` then goes
  through; it fails with the hold in `pollFit` taken out); three more
  tests in `tilted.e2e.ts`: the count for the problem chosen with **Pieces
  of**, each with its stored options (Triple Play: 1 assembly turned over,
  2 one face up, on the board in use); a count of twenty dominoes told as
  it runs, stopped ("or more", "Not tried"), a board used while a count
  runs (the count stopped first, one undo step) and the dialog closed
  while counting; a 16 by 16 tray of about a hundred boards shown forty
  at a time with **Show more**.

## Gates (Stage G)
All on 2026-11-23, after the last change, one after the other:
- `just test-all` (21 of 21: the unit shards, the contract suite with its
  coverage of 150 methods, the CLI, the Python module, the API docs),
  `just test-asan` (20 of 20), `just test-tsan` (the `[parallel]` cases,
  the fit's among them, and the contract suite on the TSan engine): passed.
- `just check` on the ten changed C++ sources: no finding.
- `just app-check`; `just app-test` (53 files, 555 tests, the engine tests
  on the release engine): passed.
- The tilted, solver and entities e2e specs (24 tests), three times:
  passed each time.
- `just site-demo` (the demo rebuilt: the renderer changed, and the site's
  test "the demo is the current app" fails until it is), `just site-demo
  --check`, `just site-build`: passed.
- Not run: the oracle (nothing it reads changed; `bestShift`, whose sweep
  was split into shared parts, is pinned by its own tests, which pass
  unchanged; `oracle-roundtrip` still waits on the reference checkout, as
  under Stage A), the benchmarks, the other e2e specs.
- The first `just test-all` of the stage failed in two places, both counts
  of the files in `tests/data/puzzles/tilted` (two, now three):
  `test_puzzle_file.cpp` and `test_cli.py`. Fixed, then everything above
  was run again.

## After the review (2026-11-23)
- In the dialog's pictures the tray's straight squares are not outlined
  (`.plc-row .plc-pic .tpic .tp-sq`): at that size their lines, bright in
  the dark theme, hid the cells. The walls and the outline stay. The
  guide's picture was taken again.
- The tests above. Checked by hand in the built demo, dark theme: the
  list, its pictures and Use work there; Count assemblies says "Searches
  run in the app, not in this demo".
- Gates after these: the tilted e2e spec (7 tests) three times, `just
  app-check`, `just app-test`, `just test-all`, the tilted `[parallel]`
  cases under TSan, `just check` on `test_engine.cpp`, `just site-demo`
  with `--check`, `just site-build`: all passed.

## Known issues (Stage G)
- **Placements…** is the last row of Tilt & tolerance: in a window 800
  pixels high it lies below the left card's visible part, and the section
  must be scrolled to reach it.
- A fit counts every assembly of every board; there is no "stop at the
  first assembly". Stop ends it and keeps the counts.
- A board and its mirror image are both listed, and both tried, even for
  a problem whose pieces may be turned over (their counts are then equal).
- The five boards of 24 cells of Triple Play's trays look much alike at
  the size of the list's pictures: they differ by a cell or two along the
  rim.
- A solve that ends in an error because the pieces have more cells than
  the board in use ("Pieces contain too many units") offers no Try every
  placement; only a solve that ends with no assembly does. With the best
  placement in use no other board has more cells, so nothing is missed
  there; with a custom placement of fewer cells, Placements… in Tilt &
  tolerance is the way.

## Done (Stage H: the other tilts, core and engine; 2026-12-07)

Decision 0056 says what was built and why; this is what stage I, the
Solver's part, needs to know.

### What a client sees
- A tilted problem's summary and detail carry `otherTilts`: every other
  tilt of the tray in order (straight, 1:1 to 1:6, without the tray's
  own), each `waiting`, `running`, `finished` or `stopped`, with
  `assemblies`, `atLeast`, `boards`, `tried`, `degrees`. `[]` on a puzzle
  without a tray. A problem from a file made before this, or solved
  before it, has six tilts waiting.
- After `solve.state` `finished` of a tilted problem whose stored
  `otherTilts` setting is not off, the engine starts the try in the poll
  that takes the solve in. The `document.changed` of the solve's results
  then comes with `solving` still true and the tilts `running` or
  `waiting`; `tray.tiltsProgress` follows at most four times a second (the
  first at once), a `document.changed` as each tilt ends, and
  `tray.tiltsEnded` at the end. A quick try (Triple Play) may end before
  any progress event.
- While it runs the document is frozen as while solving: edits, undo, a
  new solve of that problem, a fit and `document.save` answer
  `invalid_state` (a solve or a fit of that problem with a message that
  names the other tilts; the rest with "a problem is being solved: pause
  it first", as during a fit or a take-apart). `tray.tiltsStop` ends it. The Solver must show the try and its Stop from the moment the
  solve ends, or an edit right after a solve is refused without a reason
  in sight. The front end as it is shows neither.
- `tray.tiltsStart` is the try by hand: `{total, revision}`, one undo
  step ("Try other tilts P1"). The try the engine starts has no step of
  its own: undo of the solve takes the tilts out with the solutions.
- `solution.page` with `tilt: {down, over}` lists a tilt's kept
  assemblies (`sortBy` `list`, `assembly` or `pieces`; `level` and
  `moves` are refused); a row's `id` is its place in that list (`sol1`…)
  and is good for `solution.get` with the same `tilt` only.
  `solution.get` with `tilt` adds `board`, a whole `Tray` as
  `Snapshot.tray` is: the tray at that tilt with `placement` `custom` at
  the assembly's shift. The placements are of the shapes as they are now,
  in that board's grid, so the pieces' own meshes draw it. "Use this
  tilt" is `tray.set` with the board's `over`, `down`, `placement`,
  `shiftX`, `shiftY`.
- A tilt's count is of arrangements. A solve whose symmetry breaker is
  off lists an arrangement twice on a board that lies on itself turned
  half around: Triple Play's "One face up" has 2 assemblies on the tray's
  own tab and 1 at 1 down 3 over when tried from 1 down 2 over. The two
  numbers are not the same count, and the tabs should not suggest they
  are.

### The fixtures' times (release build, 2026-12-07, a loaded machine)
- `TriplePlay.xmpuzzle`, both problems, and `OtherDiagonal.xmpuzzle`: the
  six other tilts (1, 3, 4, 9, 10 and 12 boards) in 0.06 s, every one
  finished with no assembly. 0.16 s in the dev build.
- `EightByEight.xmpuzzle`: 0.96 s (4.5 s in the dev build). Its straight
  tilt holds more than the limit: 99,363 arrangements among the 100,000
  assemblies compared, "at least", 0 of 1 boards tried to the end; the
  five others (1, 3, 5, 8 and 10 boards) take no pieces.
- Triple Play set to 1 down 2 over: no assembly there, one at 1 down 3
  over on one of its six boards, none at the other five.

### What changed beside the new code
- `make_fixtures.py` turns the switch off while it solves and stores the
  settings without it after, so the fixtures are made as before (checked:
  made again, only the uids, `timeMs` and the order of two solutions
  differ; the fixtures in the tree are the old ones).
- Tests that solve a tilted problem and then go on at once either turn
  the stored setting off (`test_document_tilted.cpp`, the contract tests
  `tilted_tray` and `tilted_placements`) or wait for `tray.tiltsEnded`
  (`web/tests/engine/tilted.test.ts`). The change audit's run case waits
  until nothing runs and a poll takes nothing in.
- The site's demo (the engine as WebAssembly) is not rebuilt: stage I's
  `just site-demo` does that.

### Gates (Stage H)
The suites the stage touches, on a machine other sessions loaded; all
passed.
- Unit, dev build: the `[app]`, `[io]`, `[model]`, `[engine]` and tilted
  cases, 345 cases (the 15 new ones among them: 12 in
  `tests/unit/app/test_tilt_fit.cpp`, one in `test_puzzle_model.cpp`, two
  in `test_roundtrip.cpp`). With the comparison of the forms taken out of
  `TiltFit`, four of the new cases fail.
- The new cases and the two changed ones under ASan (17 cases), the
  threaded ones under TSan (11 cases, no report), and the contract tests
  `tilted_tilts`, `tilted_tray` and `tilted_placements` against both
  sanitizer engines.
- `ctest --preset dev -R "^(contract|api-docs)"`, `just regress --tier
  all` (31 of 31), `just regress-text --tier all` (134 of 134), `just
  check` (232 files), `just check-names`, `just app-check`, `just
  app-test` (91 files, 1135 tests).
- `web/tests/e2e/tilted.e2e.ts` as it is, three times (7 tests): the
  tries its solves start are over before the spec goes on (0.06 s), which
  is luck, not a rule; stage I's Solver must wait for the try. The first
  run in this worktree failed at launch: `npm ci` had left out Electron's
  binary, and the five apps starting at once each tried to download it.
  It is installed now.
- Not run: `just test-all`, the whole of `just test-asan` and `just
  test-tsan`, the rest of the e2e suite, `just site-demo`.

### Known issues (Stage H)
- The limit of 100,000 assemblies compared is written in the code
  (`TiltLimits`), not a setting. A problem with very many assemblies at
  several tilts keeps the document frozen for up to six such tilts after
  each solve.
- A stop is not instant: the tilt under way first compares what its board
  had found (at most the limit).
- A board and its mirror image are both solved even when the pieces may
  be turned over; the one list removes what that finds twice.
- The CLI does not try the other tilts, and the tray's own tilt is not
  tried on its other placements: both are left for the review of stage I.

## Done (Stage I: the other tilts in the Solver; 2026-12-07)

The front end of decision 0056; docs/webui-spec.md section 13.4 says what
each part does, the guide's "The other tilts" section how it reads.

### What was built
- `web/src/renderer/state/other-tilts.ts`: the words (DOM-free): the tabs
  (`tiltTabs`: the own tilt with the solve's count, the others with "0",
  "–", "41%", "≥ n"; titles that say which count is which), another tilt's
  empty card and foot, the Run section's line and its offer.
- `Solves` keeps the try's events per problem (`tilts`:
  `tray.tiltsProgress`, `tray.tiltsEnded`; `tiltsStarting` for a try this
  client started; a new run drops it). `SolverWorkspace.tilting` is the
  record's `active` or a tilt `running` in the snapshot (a quick try may
  end before any progress; the first snapshot after the solve may show
  every tilt `waiting` while its progress already came). `analysing`
  counts it, so Solve, the options, Reset, Manage and the placements'
  offer are grayed while it runs.
- The Solutions card: `#slvTiltTabs` over the list; `tiltTab` picks the
  list (`SolutionPager` with `tilt`; level and moves sorts fall back to
  the saved order); rows # and Pcs; Use this tilt in Manage's place;
  Export's Solution Pieces off on those rows; Delete and the analyses do
  nothing there; the explorers are not offered another tilt's row.
- The player reads a tilt's row with `solution.get` and its `tilt`, frames
  it on the board's box and opens no playback; `View3D.setTiltBoard` puts
  the board in the tray's place for `TiltedLayer` (the turn, the outline
  and walls around the pieces; the Shapes and Puzzle views keep the
  tray's own). `#vp[data-tray-turn]` and `#splayer[data-tilt]` are the
  e2e marks.
- The Run section: `#slvTiltRun` with "Other tilts: 1:4, board 3 of 6" and
  Stop while a try runs, "Other tilts not tried" with Try other tilts on a
  solved problem with tilts not finished; `#leftS[data-tilts]`.
- The switch: `otherTilts` in `solver/boxes.ts` (tilted puzzles, stored,
  default on, no setting of the settings dialog), after Pieces may be
  turned over. It never goes into `SolveOptions`: the engine reads the
  stored setting.
- The demo refuses `tray.tiltsStart` with the other searches
  (`web/src/demo/engine-bridge.ts`); its played runs start no try, so the
  demo's tabs show dashes.

### What differs from the plan's text
- The tabs' progress of the tilt under way is a percentage of its boards
  with a bar under the tab, not "board 3 of 6" (that is the Run section's
  line), so a tab never reads like a count.
- The tilt tab's assemblies have no playback (the engine has no
  `playback.open` with a tilt; a tilted tray's pieces are not taken apart
  anyway): the player says which tilt it is drawn at.
- Starting a new Solve goes back to the own tab.
- The e2e race is fixed in `tests/e2e/solver.ts`'s `solverSettled` (which
  `runEnded` ends with): it waits until the cards show the engine's
  revision with no try under way, for every spec, not only tilted's.

### Tests
- `tests/unit/renderer/tilted.test.ts`: the switch, the words (labels,
  each state, the empty cards, the foot, the Run section's line and offer),
  the try's record, the pager with a tilt (9 new cases).
- `tests/e2e/tilted.e2e.ts`, a new test: Triple Play's One face up opened
  (six dashes, Try other tilts offered), solved again (2 and six zeros, the
  try waited for), a zero's card, the tray set to 1:2 and solved (0, and 1
  at 1:3 standing out), the 1:3 tab's list and foot, its row drawn at
  18.43°, back to 26.57° on the own tab, Use this tilt (the board's shift)
  and a solve that finds it, two undos back to 1:2 with the results, the
  switch off (nothing tried, dashes) and Try other tilts by hand.
- `tests/docs/screenshots.docs.ts`: `tilted-other-tilts.png` for the
  guide; `tilted-solver.png` and `tilted-placements.png` retaken (the tabs
  show in them).

### Gates (Stage I)
On a machine other sessions loaded: `just app-check`; `just app-test` (91
files, 1144 tests, 116 s against 83 s expected); `npm run build`, then
`tilted.e2e.ts` three times (8 tests each) and `solver.e2e.ts` once (10
tests); `just site-demo`, `just site-build`. All passed. The C++ changed
only in comments (the plan's new path, in `tilt_fit.{h,cpp}` and
`test_tilt_fit.cpp`): `just check` on those sources passed.
Not run: the rest of the e2e suite (every spec waits in `solverSettled`,
which now also reads `#leftS[data-tilts]`), `just site-demo --check`.

### Left open
- The plan's questions for the review of stage I: whether the tray's own
  tilt should also try its other placements, and whether the CLI should
  run the other tilts.
- The EightByEight fixture's straight tilt counted 99,353 in one run here
  and 99,363 in stage H's: the arrangements among the first 100,000
  assemblies found depend on the order the threads find them in.
