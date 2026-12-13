# Test suites and how long they take

Every suite the repo has, the commands that run several of them, and the
time each took when it ran alone. Say the expected time before starting
one, and when a run is drastically different (over 1.5 times or under half),
find out why before trusting it: load from another session, a cold build, a
real slowdown or speedup. Update a time here only when the cause is
understood and the run's result was good.

**Measured:** 2026-11-27, on the branch `feature/sl-names` (after the rename
to sl), on a MacBook Air M4 (4 performance and 6 efficiency cores, 32 GB),
nothing else running. Builds were warm unless a row says otherwise. Each
suite ran alone, one after another. Times are wall clock, in seconds, with
minutes beside the long ones. The rows marked * were measured again on
2026-11-29 and 30 on `feature/slide-efficiency` (the runs its stages
recorded in docs/PLAN_FINISHED/SLIDE-EFFICIENCY-PLAN.md): its new `[window]`, `[cells]`,
`[relaxed]` and `[parts]` cases made the unit suites longer, and `just
site-demo` had no row. The rows marked † were measured on 2026-12-01 on
`feature/challenge` (docs/PLAN_FINISHED/CHALLENGE-PLAN.md stage 2): the challenge's
rules tests add 18 s to `just app-test`, nearly all of it the parity test
against the engine (`tests/engine/challenge-parity.test.ts`, 17.8 s
alone); stage 3's solve record and name tests add under 1 s (0.4 s
alone; `just app-test` 49 s with them); stage 4's page tests add under
1 s (`just app-test` 49 s, 909 tests), and its two challenge rows are
new; stage 5's two rows of the challenge's API are new (the API's tests
are not part of `just app-test`), and its one more page spec leaves `just
challenge-e2e` at 6 s; stage 6's unit tests add under 1 s (`just
app-test` 49 s, 930 tests), and its submit spec, with the API it starts
(`wrangler dev --local`, about 3 s to answer), brings `just
challenge-e2e` to 10 s; stage 7's unit tests (the leaderboards, the
replay, the goal pictures, the routes) add under 1 s and the routes
checked in the parity test none to speak of (`just app-test` 51 s, 945
tests), and its leaderboard spec, with the API's three seeded solves
(about 2 s more before it answers), brings `just challenge-e2e` to 14 s
(12 tests; 7 s for the leaderboard spec alone); the Checkpoint's fixes
add 7 unit tests (`just app-test` 50 s, 952 tests) and 15 of the API's
(73, still 5 s), then the page's side 58 unit tests (`just app-test` 50
s, 1010 tests) and 5 specs (`just challenge-e2e` 18 s, 17 tests); stage
9's research export adds 15 of the API's tests (88, still 5 s) and 2
specs (`just challenge-e2e` 19 s, 19 tests; the export spec 1.6 s), and
the gate's `challenge` group is new (26 s); stage 8's `just
challenge-smoke` row is new, its 21 s measured against a local `wrangler
dev --local` with production's settings (its time is its pace: 15
requests 1.5 s apart); stage 11 adds 4 specs and changes one (`just
challenge-e2e` 20 s, 23 tests), 5 unit tests (`just app-test` 48 s, 1015
tests) and the `challenge-look` and `challenge-goals` rows; its layout
work (the buttons beside the board, a phone's screen, no clock) adds
`phone.spec.ts` and a spec to `look.spec.ts` (`just challenge-e2e` 21 s,
29 tests). The rows marked ‡ were measured on 2026-12-03 and 04 on
`feature/slide-relaxed-switch` (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, the
runs its stages recorded): its `[carry]` cases made the sliding unit
shards 62 to 69 s (53 s before), and add ctest tests of their own to `just
test-all` and `just test-asan` (the slow ones about 74, 30, 28, 20 and 58
s; those two rows not measured again); its stage 11 (ranked keys by
default, the switch in one pass) brought the shards to 79 s (270 cases) and
the slow cases to 330 s (17: one more, the identity on more boards, about
30 s). The rows marked § were measured on 2026-12-05 on
`feature/slide-push` (docs/PLAN_FINISHED/SLIDE-PUSH-PLAN.md stage 5): the
parity test's pushes (two pieces at every step, each group, each way,
against `sliding.playPush`) take that test to 32 s alone (18 s before) and
`just app-test` to 64 s (1053 tests); one more submit spec leaves `just
challenge-e2e` at 22 s (30 tests). The long parity row was not measured
again: by the 10-game run it now takes about 1.8 times as long. On
2026-12-06 (main, Minoru Abe's other puzzles as challenges: decision 0051's
amendment) the parity test plays eleven more challenge boards and two
fixtures without nested slides, about 20 s more (its cases add up to about
55 s; 85 s alone with its start), so `just app-test` takes 83 s (1088
tests); `just challenge-api-test` has 89 tests, still 6 s; `just
challenge-e2e` 21 s (30 tests); `just site-build` 7 s. Later that day
Puzzle-ABC added a board to the parity test (its games now seeded by each
subject's name), Climb Pro's trays a spec and challenge-puzzle's --jpeg
a unit test: the parity file alone 55 s, `just app-test` 83 s (1099
tests; 124 s once on a machine loaded by other sessions, load average
8), `just challenge-e2e` 23 s (31 tests). Also on 2026-12-06 `just
test` took 162 s, twice and alone (88 s on 2026-11-27): the
relaxed-switch and sliding plans' unit cases since then, spread over
every shard. The same day `feature/slide-switch-2`
(docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, stages 1 and 2) added 10 quick
cases, Free Disk and Continue's eight at 1 to 3.6 s each, which brought
the shards to 94 s (280 cases); its stage 3 one quick case (281, 87 s
measured) and one slow one of about 9 s (18 slow cases, 332 s measured);
its stage 4 one quick case (282, 86 s measured) and one slow one of about
21 s (19 slow cases, 355 s measured); its stage 5 three quick cases (285,
90 s measured) and one slow one of about 39 s (20 slow cases, 392 s
measured); its stage 6a five quick cases (290, 90 s measured; the slow
cases 380 and 398 s, under a load of 4 to 9); its stage 6b no new C++
case (290, 89 s measured; `just app-test` 49 s, 1043 tests). On 2026-12-08
`feature/merge-files` (docs/PLAN_FINISHED/MERGE-PUZZLE-FILES-PLAN.md, stage
2) added 18 quick `[merge]` cases, 3 s together (`just test` 156 s
measured), and three slow ones of about 8, 6 and 1.4 s in the dev build
(27, 19 and 4 s under the sanitizers; `just test-all` and `just test-asan`
not measured again). The gate's other tables below are still those of
2026-11-27.

## The suites

| Suite | Command | Time | What it checks |
|---|---|---|---|
| Names guard | `just check-names` | 0 s | no tracked file uses a name from before the rename to sl |
| Unit, contract, CLI, Python, quick regression | `just test` | 162 s (2.7 min) | ctest without the `[slow]` cases: the unit shards, the contract suite, the CLI text test, the Python module, `api-docs`, `regression-fast` (2026-12-11, SLIDE-PAUSE-KEEP-WORK-PLAN: 184 to 188 s after D.2, and 194, 198 and 203 s after D.3, three runs back to back, with the sliding plans' quick cases since; 190 s after D.4 and D.5 on a rested machine, and 244, 255 and 253 s for three runs back to back straight after an hour of other suites, the machine having no fan; 188, 195 and 198 s back to back after D.6; 187, 192, 201, 191 and 188 s after D.7; 200, 196 and 197 s back to back after D.8, the first beside `just app-check`) |
| Everything in ctest | `just test-all` | 262 s (4.4 min) * | the same with every `[slow]` case, one ctest test each |
| Everything in ctest, release build | `just test-all release` | 67 s | the same on the release preset (the gate runs it twice) |
| Address and undefined-behavior sanitizers | `just test-asan` | 893 s (14.9 min) * | the whole ctest set on the asan build; the longest suite |
| ThreadSanitizer | `just test-tsan` | 430 s (7.2 min) * | the `[parallel]` cases, then the contract suite against the TSan engine |
| Python module | `just python-test` | 4 s | `python/tests` on the dev module |
| Python wheel | `just python-wheel` | 40 s | the wheel built, installed in a fresh venv, tested there |
| Regression, all tiers | `just regress --tier all` | 5 s | the solver's answers against the recorded ones, all threads |
| Regression, sliding tier | `just regress --tier sliding` | 54 s | the sliding-game solver, all threads |
| Sliding unit cases, quick | `build/dev/tests/sl_tests "[sliding]~[slow]~[.],[window]~[slow]~[.],[cells]~[slow]~[.],[offload]~[slow]~[.],[parts]~[slow]~[.],[relaxed]~[slow]~[.],[carry]~[slow]~[.]"` in 8 shards (`--order rand --rng-seed 1`) | 114 s | the sliding plans' rule-4 filter: 394 cases, the dev build (2026-12-11, SLIDE-PAUSE-KEEP-WORK-PLAN D.6, 116 s, three quick cases of its own, 0.3 to 1.1 s each in one process; 391 after D.4 and D.5, 114 s on a rested machine and 144 to 149 s straight after an hour of other suites, nine quick cases of their own, 0.5 to 1.7 s each in one process, one of them a pure function's; 382 in 109 s after D.3, six quick cases of its own, 0.2 to 1.8 s each beside the others; 376 in 111 s after D.2, three quick cases of its own, 0.2 to 0.9 s each; 373 in 112 s after D.1, three quick cases of its own, 0.7 to 0.9 s each, under a load of 10 from other sessions; 370 in 106 s after group C, three quick cases of its own; 367 in 109 s after group P, one quick case of its own; 358 in 101 s on 2026-12-09, with the seven sliding `[save]` cases; 355 in 98 s before the last three, 351 in 99 s before any, 290 cases in 94 s on 2026-12-04) |
| Sliding unit cases, slow | the `[slow]` cases of `[window]`, `[carry]`, `[offload]`, `[parts]`, `[relaxed]`, `[cells]`, one process | 392 s (6.5 min) ‡ | 20 cases (24 on 2026-12-11, two of them SLIDE-PAUSE-KEEP-WORK-PLAN's, groups P and C, 11 and 6 s; not timed whole since): the oracle's sweeps, the carried-on searches against it, the halves, the deletion, the ranks' identity |
| Sliding pause cases | `build/dev/tests/sl_tests "[pause]"` (`build/asan/…`, `build/tsan/…` with `"[pause][parallel]"`) | 61 s (ASan 144 s, TSan 135 s, both before group P) | 46 cases, 21 of them `[slow]` (`test_sliding_pause.cpp`, five quick ones in `test_sliding_session.cpp`, twelve in `test_slide_forecast.cpp` and one in `tests/unit/engine/test_engine.cpp`; 2026-12-09): what a pause keeps and loses in each phase of the move under way; (step 1.5) a pause as a move's last block is taken; (steps 1.2 and 1.4, 13 cases more: 16, 40 and 39 s before) the pause at the end of the move through a solve session, where it is refused, and the log's lines; and (step 1.3, 10 cases more: 37, 94 and 90 s before) the move's numbers: the estimate's pure function on made-up counts, and the progress's `slideMove` against what a pause then does; (step 2.2, one quick case more in `tests/unit/engine/test_engine.cpp`: 0.6 s, ASan 1 to 3 s, TSan 3 s) `solve.pauseAtLevelEnd` asked and taken back between the engine's polls; (audit A's first fix, three cases more, two of them `[slow]`: 40, 104 and 99 s before) the pause asked as the search already stops at the move's end for a save point, a search that could not be saved as it stopped there, and a run that a save point stops between two starts with the pause still wished for; (audit A's findings 2 to 4, nine cases more, two of them `[slow]`: 45, 115 and 109 s before) the writing of what a pass reached and the levels' sizes in the estimate, never 0; the move the progress names between two moves, the move's own time, each end's split across the runs of a search; and the audit's two sweeps: a pause at the end of every move, and one asked and taken back beside save points, to the end; (SLIDE-PAUSE-KEEP-WORK-PLAN group P, 2026-12-11, two `[slow]` cases, 6 and 1.5 s, one of them in place of the pickup's: 57 s before) a pause in the first move after a Continue, before, in and after the merge of the level that waited, and the progress's `slideMove` there. (group C, 2026-12-11) the cases that pause in a later pass of a move made in parts check that its parts are kept, no case more. The `[keepwork]` cases (that plan's, 28 after D.1 on 2026-12-11; 20 in 35 s after group C, 15 in 26 s before) take 151 s in one process in the dev build, most of it D.1's five `[slow]` sweeps (`test_sliding_keepwork.cpp`: keys of every width 24 s, sets on the disk or offloaded 26 s, levels in parts 14 s, from the start alone 23 s, a window and the relaxed puzzle's 24 s; each a ctest test of its own), then group P's three set-for-set cases (0.8, 4 and 11 s), group P's pause sweep (6.5 s) and group C's keys of every width (6 s); D.1's three quick cases 0.7 to 0.9 s each; D.1's eight cases, each in a process of its own, side by side: ASan 124 s, TSan 84 s. After D.2 (2026-12-11) 34 `[keepwork]` cases take 287 s in one process in the dev build: the harness checks at every stop what the pause kept of the pass it halted, the level search proving it against the level expanded again (`SlideSearch::proveBlocksKept`), which takes D.1's sweeps to 37, 35, 18, 31 and 29 s, and D.2 adds three `[slow]` sweeps that only stop (every grab 29 s, keys of every width 33 s, parts with a window, an offload folder and one end 34 s) and three quick cases (0.9, 0.6 and 0.2 s); the eight `[slow]` ones side by side: ASan 274 s (149 to 274 s each); the thirteen `[keepwork][parallel]` ones side by side: TSan 193 s; the `[pause]` cases, whose search proves what its pauses keep too, 64 s in the dev build (ASan 290 s and TSan 233 s beside those runs, not timed alone). After D.3 (2026-12-11) 42 `[keepwork]` cases take 171 s in three shards side by side (392 s of cases): the harness reads the sidecar of every stop and checks it and the runs it names against what the pause handed over, and D.3 adds six quick cases (0.2 to 1.8 s beside the others) and two `[slow]` ones (every way a sidecar fails to fit 9 s, a run killed at each step of the save 6 s); ASan: the 27 quick ones 49 s in one process, the fifteen `[slow]` ones side by side 300 s (12 to 264 s each); TSan: the 36 `[keepwork][parallel]` ones side by side 220 s, the 30 `[pause][parallel]` ones 56 s; the `[pause]` cases 63 s in the dev build (ASan 157 s alone); every `[slow]` sliding case one after another (`ctest --preset dev -R "^slow: sliding"` with no `-j`, 59 tests) 957 s. After D.4 and D.5 (2026-12-11) 59 `[keepwork]` cases take 239 s in three shards side by side: the harness checks at every stop that the run that carries the search on takes up what the pause kept and expands the rest alone, with one to four threads on each side, and pauses every third stop again in the same pass, which takes D.1's sweeps to 115, 104, 97, 76 and 32 s beside the other `[slow]` cases; D.4 and D.5 add nine quick cases (0.5 to 1.7 s each in one process, where the 36 quick ones take 24 s) and eight `[slow]` ones (7 to 20 s each beside the others: a move paused again and again in files and in parts, the kill images of the take-up, an end's first level after a carry and a sidecar that names a pass of one, every switch at Continue with the saved search deleted or kept, Free Disk's room and cut, other options); ASan: the 36 quick ones 63 s in one process, the 23 `[slow]` ones in four shards 408 s; TSan: the 52 `[keepwork][parallel]` ones in four shards 409 s, the 30 `[pause][parallel]` ones 146 s; the `[pause]` cases, 47 with the estimate's case of a move that went on (`test_slide_forecast.cpp`), 63 s in the dev build (ASan 156 s alone); every `[slow]` sliding case side by side (`ctest --preset dev -R "^slow: sliding" -j 10`, 67 tests) 298 s. After D.6 (2026-12-11) 64 `[keepwork]` cases take 201 s in three shards side by side: D.6 adds four in `test_sliding_keepwork.cpp` (three quick, 0.3 to 1.1 s each, and one `[slow]`, 4.4 s alone and 6.6 s beside the others: the stop before a move carried on) and one in `tests/unit/engine/test_engine.cpp` (0.2 s); those five and the case of a search carried on past its disk budget, in one process: ASan 25 s (0.2 to 12.4 s each), TSan 25 s (0.2 to 11.6 s each); the `[pause]` cases 63 s; every `[slow]` sliding case side by side, 68 tests, 258 s. After D.7 (2026-12-11) 67 `[keepwork]` cases take 205 s in three shards side by side: D.7 adds one in `test_sliding_keepwork.cpp` (a pause told to drop its move before, during and after its flush, 2.1 s), a section of the builder's case (a drop ends the run) and two in `tests/unit/engine/test_engine.cpp` (the stop's progress and the drop, the end of input pausing the solves; under a second each); the four in one process ASan 10 s, TSan 9 s; the `[pause]` cases 62 s. After D.8 (2026-12-11) 70 `[keepwork]` cases take 166 s in three shards side by side, and the 50 `[pause]` cases 64 s: D.8 adds three (a pause that keeps nothing cuts the move whole, `[slow]`, 3.5 s; the move tell says what a pause keeps; the estimate of a pause that keeps the move's work) and checks `slideMove.kept` in four more; those nine in one process ASan 22 s, TSan 20 s |
| Save copy cases | `build/dev/tests/sl_tests "[save]"` (`build/asan/…`, `build/tsan/…` with `"[save][parallel]"`) | 27 s (ASan 72 s, TSan 71 s) | 30 cases, two `[slow]`, each about a second or less in the dev build but for two of step 4.2's and step 4.3's `[slow]` one (fifteen in `tests/unit/solve/test_save_copy.cpp`, two in `tests/unit/solve/test_take_apart_pool.cpp`, one in `tests/unit/model/test_puzzle_model.cpp`, six in `tests/unit/app/test_document_save.cpp`, one in `tests/unit/engine/test_engine.cpp`; 2026-12-09): the problem as a file saved beside a run holds it (`SolveSession::saveCopy`), for each family, the copies taken again and again while a run writes (eleven of the cases are `[parallel]`, one with a symmetry breaker) and carried on to a straight solve's answer, and the sliding search's save asked for the end of its move (`saveSoon`); (step 4.2, three cases more: 3.3 s over its three sections, 1.6 and 0.7 s in the dev build; 7, 22 and 21 s before) a fresh Solve's copies from its first start on: one start with a pause, a pause at the move's end and a save point in its search, many starts each saved once with a position that does not grow, and copies taken beside the solve; (step 4.3, six cases more, all `[parallel]`, about 4.5 s together in the dev build, the one of saves again and again 1.7 s and `[slow]`; 13, 40 and 40 s before) `Document::save` beside a run of each family: the file opened in a second document and carried on to the straight solve's answer, the base of what was written, the list's words, a background job's refusal, and saves again and again beside runs; (steps 4.5 and 4.8, six cases more, four of them `[parallel]`: 17, 51 and 50 s before) how long a save point would take: the drain estimate of a scripted take-apart pool and the pool's times as it works, a copy's `why` from that estimate, an assembly run's `savePointMs` (0 where nothing is taken apart, none on sliding and stacking), and `document.save` beside a run in the engine; (step 4.7, two cases more in `test_document_save.cpp`, both `[parallel]`: 19 s before; 6 and 0.8 s in the dev build, 8 and 2.8 s ASan, 8 and 3.9 s TSan) a sliding run saved at three moves, each file what the file of the solve paused at that move holds and carried on with that solve's folder, and an assembly run saved at three save points (both solvers), each file carried on to the straight solve's solutions as a multiset; (Audit S's fixes, three cases more, all `[parallel]`: 27 cases in 27 s before, the sanitizers' times not taken then) a Continue keeping the solve's take-aparts' mean and Solve forgetting it, a save between a run's end and its poll, and a sliding run saved as of a move and carried on as another search |
| Save during a solve, end to end | `E2E_WORKERS=1 npx playwright test tests/e2e/solve-save.e2e.ts` in `web/` (after `npm run build`) | 29 s (`--repeat-each 5`: 130 s with 5 tests) | 7 tests, one after another (29 s on 2026-12-10, SLIDE-RESUME-PAUSE-PLAN step 5.5; 5 tests and 25 s on 2026-12-09, step 4.7): Save during the fifteen's search (the flash's move, the search past it, the file reopened in a second window and continued), Save during a 2x4x6 box of dominoes at a brief save point, with the bound lowered (the page's `briefSavePoint` 0: the file as at the last pause, and why), a Save asked as the journal's save point ends, the reload's handover of a save point, and (step 5.1) closing during an assembly solve, Cancel then Close and Save, the file opened again and continued (step 5.5), and opening another puzzle during one, Cancel then Close and Don't Save |
| Sliding puzzles, end to end | `E2E_WORKERS=1 npx playwright test tests/e2e/sliding.e2e.ts` in `web/` (after `npm run build`) | 59 s | 21 tests, one after another, most 1 to 2 s, the Performance Analysis test and the two reloads 5 to 10 s (2026-12-10, SLIDE-RESUME-PAUSE-PLAN steps 7.3 to 7.5, with its two Saved Search Found tests and the reload's Continue reworked; the three and the nested fixture's, `--repeat-each 5 -g`: 48 s) |
| The cache window while a solve runs, end to end | `npx playwright test tests/e2e/cache-running.e2e.ts` in `web/` (after `npm run build`) | 20 s (`--repeat-each 5`: 67 s) | 6 tests side by side on the fifteen with two tiles swapped, two threads and 10 MB of search memory each, 7 to 14 s each (2026-12-11, SLIDE-PAUSE-KEEP-WORK-PLAN F.2 and its Audit A; 3 tests and 16 s before): the running search listed from Solve on as Solving now, its size growing with no Refresh, its row updated in place, Abort and Delete's question (Cancel the default) and the solve aborted with its folder gone, its folder in an offload folder used before deleted by the main process with no `deleting-` folder left; a window open before Solve showing the line within 2.5 s and never a line nothing uses; a solve of another window said so, Show Solve bringing that window to its Solver, Abort and Delete aborting it there; a run paused under the open window said in its status line, its search listed as paused and still selected; Abort and Delete of a line listed before a pause and Continue refused, the solve running on; Use Less Disk from a full search (2 GB, nested slides), the source held by the run and kept by its Abort and Delete, the solve paused on it |
| CLI tests | `ctest --preset dev -R "^cli"` | 31 s | `tests/cli/test_cli.py`, its functions side by side; the longest, about 28 s, the three Ctrl-C tests of a sliding search (2026-12-09, SLIDE-RESUME-PAUSE-PLAN stage 6: Ctrl-C once, twice, and twice with `--json`, each run SIGINT sent at the fifteen's move 39, then carried on; about 22 s before them; 26 s on 2026-12-10 with Audit B's Ctrl-C before a start, about 1 s) |
| CLI swaps test | `test_swaps` in `tests/cli/test_cli.py` (ctest `cli`, not run alone) | 1.1 s beside the others (the whole `cli` test 27 s on 2026-12-12) | `--swaps 2` and `3` on the bevel fixture: 11 and 8 groups, every solution in one group, the Details lines, `--json` against `SwapsFound`, `--out` with 11 and 8 saved solutions and the counts kept, the input unchanged, 9 refusals (SWAP-DEDUPLICATION-PLAN stage 3) |
| Regression text | `just regress-text --tier all` | 18 s | the CLI's text output against the recorded runs, byte for byte |
| Vertex merging cases | `build/dev/tests/sl_tests -# "[#test_vertex_merge]"` (`tests/unit/mesh/test_vertex_merge.cpp`, `[mesh]`) | 1.5 s quick, 15 s `[slow]` | the hashed vertex merging of `cellMesh` and `toDrawMesh` against the old `std::map` versions, every array bit for bit, on SWEEP's nine fixtures: the drawing and flat styles quick (1.0 s Debug), the wire frame, STL and uniform styles in one `[slow]` case (15 s Debug, 33 s beside the rest of `just test-all`); and that `cellMesh` makes room only for the cells it draws (2026-12-12, SOLUTION-SELECT-SPEED-PLAN stages 2 and 8) |
| Playback center cases | `build/dev/tests/sl_tests -# "[#test_playback_center]"` (`tests/unit/app/test_playback_center.cpp`, `[playback]`) | 1.7 s quick, 12 s `[slow]` | `drawingCenter` bit for bit the old mesh's center: every shape of the six cell-mesher grids' SWEEP fixtures in every turn (1,992; 1.3 s Debug), all nine grids in one `[slow]` case (2,768; 12 s Debug, 13.6 s in `just test-all`), a shape without cells (2026-12-12, SOLUTION-SELECT-SPEED-PLAN stage 3) |
| Engine mesh cache cases | `build/dev/tests/sl_tests -# "[#test_mesh_cache]"` (`tests/unit/engine/test_mesh_cache.cpp`, `[engine][mesh]`) | 16 s (quick ones 3 s) | the engine's `MeshCache`: every key field, equal hashes kept apart, the byte bound, served from the cache through the engine, each editor task giving a new mesh, the replies the same bytes as without the cache, `playback.mesh` the frame `shape.mesh` sends; 10 cases, 16 s Debug (load 6), 13.4 s of it the audit's "every shape task gives the mesh made without the cache" (`[slow]`, a ctest test of its own), the nine quick ones 3 s together (2026-12-12, SOLUTION-SELECT-SPEED-PLAN stages 4 and 8) |
| Swap cases | `build/dev/tests/sl_tests "[swaps]"` (`~[solving]~[engine]` for the core's alone) | 3.7 s (the core's 3.2 s) | 27 quick cases, none `[slow]` (2026-12-12, SWAP-DEDUPLICATION-PLAN, decision 0065): 21 in `tests/unit/app/test_solution_swaps.cpp` (the bevel fixture's 11 and 8 groups as stored and under `keepMirrors`, 16 and 14 under `keepRotations`, the kept lists and links, `mirrored` as the user sees it, turned copies, the order, a made-up puzzle for each part of the rule, every group and link beside a comparison without a hash, colliding hash values, stop, progress, the job), 4 in `test_document_solving.cpp` (`[solving][swaps]`, 0.3 s: one step each limit, undo in place, the counts, save and reopen, the order and groups given, a sliding list) and 2 in `tests/unit/engine/test_engine.cpp` (`[engine][swaps]`, 0.4 s: `solution.swaps` and `solution.delete`'s `swaps2`/`swaps3`, copies by a turn alone) |
| Swap contract test | `python3 tests/contract/test_engine.py --engine build/dev/engine/shapelogic_engine solution_swaps` | 0.4 s | `solution.swaps` (in the reply and as a job, `solution.swapsProgress`, `solution.swapsEnded`, `solution.swapsStop`) and `solution.delete`'s `swaps2`/`swaps3` on the bevel fixture, every reply and event against `api/` (2026-12-12; part of ctest `contract`) |
| Check | `just check` | 255 s (4.3 min) * | the names guard, then clang-tidy over every C++ source (226 files on 2026-11-27) |
| Web static checks | `just app-check` | 16 s | tsc, ESLint, Prettier |
| Web unit and engine tests | `just app-test` | 93 s § | Vitest: the unit tests and the tests against the release engine (1526 tests in 115 files on 2026-12-12 after SOLUTION-SELECT-SPEED-PLAN stage 5, its time not measured again; 1515 in 114 files the same day, 91 and 90 s, after SLIDE-PAUSE-KEEP-WORK-PLAN Audit D's app fixes; 1481 in 111 files after D.8; 1467 after D.7) |
| The disassembly player's unit test | `npx vitest run tests/unit/dom/player.test.ts` in `web/` | under 1 s | 6 cases on the scripted transport: the playback draws the assembled view's meshes and asks no `playback.mesh`, a chip's style or an edit asks only what it must, choices made while one is at the engine ask only for the last, each mesh disposed once (2026-12-12, SOLUTION-SELECT-SPEED-PLAN stage 5; part of `just app-test`) |
| The swaps' words, unit test | `npx vitest run tests/unit/renderer/swaps-text.test.ts` in `web/` | under 1 s (0.4 s) | 15 cases: the question, every kind of Details line (swapped, moved, rearranged, turned, mirrored), both wordings, singulars, the 500-line cap, the job's words (2026-12-12, SWAP-DEDUPLICATION-PLAN stage 4) |
| Challenge rules parity, long | `cd web && CHALLENGE_PARITY_GAMES=200 npx vitest run tests/engine/challenge-parity.test.ts` | 354 s (5.9 min) † | on request: 200 games a board (10 in `just app-test`) of the challenge's TypeScript rules against the engine's; the time grows with the games |
| End to end | `just app-e2e` | 150 s (2.5 min) | every Playwright spec, 166 tests, side by side |
| End to end, timed | `just app-e2e-timed` | 6 s | the one perf test, alone |
| The Saving dialog, end to end | `npx playwright test tests/e2e/close-saving.e2e.ts` in `web/` (after `npm run build`) | 28 s (`--repeat-each 3`: 60 s, 79 s on 2026-12-12 after Audit D's app fixes; 4 tests with cache-running.e2e.ts's 6: 43 s) | 3 tests side by side on the fifteen with two tiles swapped, two threads each, the engine's pauses held 8 s in their flush (`SHAPELOGIC_TEST_SLIDE_FLUSH_MS`) (2026-12-11, SLIDE-PAUSE-KEEP-WORK-PLAN D.7): Close Now and Don't Save during a long move, the dialog's words, Continue to Wait and the window closing itself with the move's work kept (`partial.bin`); Drop This Move and Close Now, the window gone at once and the search saved without it; an OS shutdown (powerMonitor's) asking nothing, the dialog in a quit's words and the app quitting once the work is written; D.8 adds a fourth, File ▸ New during a long move, the short form's Close, the Saving dialog and New's grid choice once the work is written (22 to 28 s) |
| The Pause question, end to end | `npx playwright test tests/e2e/slide-pause.e2e.ts` in `web/` (after `npm run build`) | 210 s (3.5 min; 87 s with 8 tests, `--repeat-each 5` with step 3.5's 6 tests: 211 s) | 8 tests side by side on the fifteen with two tiles swapped, two threads each, each test 21 to 53 s; 5 workers on the 10-core host, so two rounds (2026-12-09, SLIDE-RESUME-PAUSE-PLAN steps 3.5 and 5.2; 46 s with step 3.5's 6 tests): the question, Cancel, Pause at End of Move and Continue, the question while a pause waits, Abort while it waits, no question under the threshold or in a last merge, the default on each side of its ratio; Close at End of Move closing the window one move further with the kept Save, and Don't Close keeping it after a second close (alone, `E2E_WORKERS=1`: the 6 in 119 s, the 2 in 70 s); step 5.4 adds a ninth, the long search's Use Less Disk waiting for the end of the move and carrying the search on (20 s; all 9 alone 206 s, 2026-12-10); step 5.5 adds five, 20 to 46 s each: the close question's Cancel and Close Now, the short form for a short move with the file continued in a second window, a quit with three windows, Pause Now dropping a waiting switch, a close holding it (the five, `--repeat-each 5` alone: 11.0 min; all 14 alone 5.6 min, 2026-12-10); Audit B's fixes add three, 20 to 30 s each: Close at End of Move asking its pause before the unsaved-changes question and Cancel taking it back, and a close's Save into a folder made read-only after Close Now and after Close at End of Move (the three alone 1.1 min; all 17 alone 6.8 min, 2026-12-10); SLIDE-PAUSE-KEEP-WORK-PLAN D.8 runs the older tests with `SHAPELOGIC_TEST_SLIDE_KEEP_NOTHING` (a pause keeps nothing, so their moves still lose their work) and adds two: a pause mid-move asking nothing, its paused note, the cache window's half-built line, Continue with the move's count, Drop Half-Built Move (37 to 45 s), and Cache Disk Full's Drop the Half-Built Move and Continue (27 to 50 s); the 22 side by side 3.5 min, the two `--repeat-each 3` 65 s (2026-12-11) |
| Remove swaps, end to end | `npx playwright test tests/e2e/solution-swaps.e2e.ts` in `web/` (after `npm run build`) | 8 s | 2 tests side by side (2026-12-12, SWAP-DEDUPLICATION-PLAN stage 4): the bevel fixture's 32 rows marked, Cancel, Remove to 11 with the engine's step name, nothing left flashed, Ctrl+Z to 43, 35 marked and 8 left, the list sorted by number descending keeping the last of each group; a 2x4x5 box of dominoes (83442 assemblies) compared as a job, 4 to 7 s: progress, Cancel, then to its end, 500 Details lines and the rest counted, Remove to 3 |
| Packaged app build | `just app-dist --dir` | 11 s | builds the unpacked app (needed by the smoke test) |
| Packaged app smoke | `just app-smoke` | 3 s | the packaged app starts and works |
| Site | `just site-build` | 8 s | the site and guide build, link check, Help URLs, the tests that the demo and the challenge page are current and that the challenge's pages mark up their leaderboards and say what the plan says |
| Site demo | `just site-demo` | 35 s * | the demo rebuilt: the engine as WebAssembly under the renderer (needs Emscripten); after any change to `core/`, `engine/`, `api/` or `web/src` |
| Site demo, check | `just site-demo --check` | 41 s * | the demo built, then driven in Chrome through its tabs and every puzzle type's example, failing on a page error |
| Challenge look | `just challenge-look <file> <name>`, `--check` | 3 s †, 0.2 s | stage 11: a puzzle version's web pictures and manifest from the user's file (in `tmp/`, through the release engine; it checks the file's games are the version's first); `--check`: the pictures against the manifest (also in the unit tests) |
| Challenge goal pictures | `just challenge-goals` | 3 s † | stage 11: the `/challenge/` cards' goal pictures taken in Chrome from the built page's Show goal (after `just challenge-build`), and `web/src/challenge/goals.json` |
| Challenge page | `just challenge-build` | 0.4 s † | the website's challenge page built into `site/public/challenge/play/` with its manifest; after any change to what its entry imports (`--test`: the specs' build, in `web/out-challenge-test/`) |
| Challenge page specs | `just challenge-e2e` | 22 s § | a `--test` build of the page in Chrome beside an API of its own (`wrangler dev --local`, scratch state; `just challenge-api-install` first): the test challenge solved with the mouse, and with touch (no Carry button); 8 Heart in its look (stage 11: the pictures loaded, the border's logo, no names, goal outlines or cell lines; the header line centered, the buttons at the board's top right in one column and in columns of three with Show goal's finished tray under them at a third of the width; a phone held upright and sideways (`phone.spec.ts`: the counter and Menu, the goal under or beside the board, the menu, touch drags, Restart, turning); no clock on the page, the solve time in the dialog; a game carried with Shift and recorded with the goal shown); Undo, Redo, Restart, a reload; the record limit's line; a game with a full log, or begun over a year ago, begun again; an unknown id; a solve recorded, ranked and named in the congratulations dialog, the API out of reach and the pending solve sent once on the next visit, a solve past the limit not sent, an untimed solve's lost reply sent again with its resend key, a browser without localStorage, a solve with a push of a row (its badge; the push recorded as its moves, the floor apart); axe-core on the dialog; the leaderboards over three seeded solves (their order, a hidden name, "Your best", one request for the boards of ten, an empty board, the API out of reach) and a replay played to the goal, stepped and downloaded; the research export (`site/challenge-api/scripts/export.ts`) run against the specs' API: the seeded solves with their paths, ranks and times, the hidden name blank, the CSV, a second run fetching nothing |
| Challenge API | `just challenge-api-test` | 5 s † | `site/challenge-api`: tsc, ESLint, Prettier (3 s), then 89 tests inside workerd with a local D1 and R2 (1 s): solves verified and stored, every refusal, the tokens, names, the leaderboards' order and what a read costs in rows of D1, CORS, the limits, what the research export writes; nothing of Cloudflare's is reached (`just challenge-api-install` first, once) |
| Challenge API, CPU | `just challenge-api-cpu` | 52 s † | on request, alone: the longest records the format allows timed in new workerd isolates against the free plan's 10 ms of CPU a request (decision 0052); after a change to the challenge's rules, `solve-format.ts` or the API's `solves.ts`, and a wrangler upgrade |
| Challenge API, live smoke | `just challenge-smoke` | 21 s † | after a deploy, against the live API (`--api <origin>` for another): health with its secret, each leaderboard and the combined one, a page not served, no test challenge, CORS for the site only, refused records (one the longest log over the record limit), a 413, no cookie; only refused requests, so nothing is stored; 1.5 s between requests (`--pace`), under the zone's 10 in 10 s |
| BurrTools comparison | `just burrtools-compare` | 7 s | speed and counts against upstream on every puzzle both can solve, best of 3, 1 and 10 threads |
| Speed benchmark | `just bench` | 18 s | the default set against upstream, best of 5, 1 and 10 threads |
| Choosing a solution, timed | `node web/tools/time-select.ts build/release/engine/shapelogic_engine tests/data/puzzles/perf/square-dissection-plates.xmpuzzle` (`--passes N`, `--json FILE`) | 0.5 s release, 2.4 s Debug | on request, alone: what choosing each saved solution costs the engine (`solution.get`, the pieces' `shape.mesh`, `playback.open`, `playback.mesh`), one mesh over 50 turns and the meshes' sizes; it measures, asserts nothing (2026-12-12, SOLUTION-SELECT-SPEED-PLAN) |

`just burrtools-compare` and `just bench` run only on request. Before each
`just burrtools-compare`, delete the build folders in `../burr-tools` and
build again from nothing (`meson setup build-rel --buildtype=release &&
meson compile -C build-rel`, inside `../burr-tools`). That clean build took
52 s on 2026-11-27 and is not in the 7 s or the 18 s. `just bench` ran on
that same fresh build.

More benchmark runs, all on that same fresh upstream build, run on request:

| Command | Time | What it checks |
|---|---|---|
| `just bench --set identical` | 308 s (5.1 min) | boxes of many pieces of one shape, ShapeLogic against upstream, best of 5, 1 and 10 threads |
| `just bench --set identical-long` | 1000 s (16.7 min) | the same on two larger boxes; the README's "about a minute a run" matches |
| `just bench --set glar` | 190 s (3.2 min) | Burr-Glar, 3.1 million assemblies: about 16 s a run on one thread, 3 s on ten, so the README's "minutes" a run is out of date |
| `just bench --session --old-bin <earlier build>` | 20 s | the app's way through a solve (`SolveSession`) of two ShapeLogic builds; run against the cleanup branch's release CLI from before the rename |

Variants inside the regression suite that `just gate` runs, with the times
they took inside the gate: `--threads 1` 21 s; `--solver crowell` 3 s and
4 s on one thread; `--tier sliding --threads 1` 249 s; `--tier stacking`
2 s; `--tier stacking --solver panex` 1 s; `regress-text --solver crowell`
4 s; `regress-text --tier sliding` 255 s; `regress-text --tier stacking`
2 s; `regress-text --tier stacking --solver panex` 1 s.

## The commands that run several

| Command | Time | Runs |
|---|---|---|
| `just test` | 162 s | the ctest set without `[slow]` (see the table above) |
| `just test-all [preset]` | 262 s dev, 67 s release | the whole ctest set |
| `just test-asan` | 893 s | `just test-all asan` (an alias) |
| `just app-e2e` | 150 s + 6 s | every spec, then the timed test (`just app-e2e-timed`) alone; with spec names only those, and no timed test |
| `just check` | 255 s | `just check-names`, then clang-tidy |
| `just gate` (default groups) | 2452 s (40.9 min) | `build`, `unit`, `sanitizers`, `python`, `regression`, `app`, `check`: 26 suites |
| `just gate all` | 2627 s (43.8 min) | the default groups plus `e2e`, `site`, `dist` and `burrtools` (175 s more), and since stage 9 of the challenge `challenge` (26 s more) |
| `just gate <groups>` | the sum of its groups | only the groups named |

The gate's groups and what each one takes (in the gate, seconds):

| Group | Time | Suites |
|---|---|---|
| `build` | 2 s | `just build dev`, `just build release` (warm) |
| `unit` | 387 s | `test-all` 251, `test-all release` 67 and again 69 |
| `sanitizers` | 1165 s | `test-asan` 810, `test-tsan` 355 |
| `python` | 48 s | `python-test` 5, on release 2, `python-wheel` 41 |
| `regression` | 619 s | 13 runs of `just regress` and `just regress-text`; the sliding ones dominate (249 and 255 s) |
| `app` | 47 s | `app-check` 17, `app-test` 30 |
| `check` | 184 s | `just check` |
| `e2e` | 146 s | `just app-e2e` (the gate does not run the timed test) |
| `site` | 7 s | `just site-build` |
| `dist` | 15 s | `just app-dist --dir` 11, `just app-smoke` 4 |
| `challenge` | 27 s † | `just challenge-api-test` 6, `just challenge-e2e` 21 (off unless named, as `e2e`, `site` and `dist` are) |
| `burrtools` | 7 s | `just burrtools-compare` (on the build it finds; the gate does not rebuild upstream) |

A full gate on a cold tree is longer: the first builds of the dev,
release, asan and tsan presets add the time of four builds from scratch (a
warm gate has them at 1 to 2 s). When the files change a lot, expect the
sanitizer suites to grow first.

## Older figures

The notes before this file said about 75 minutes for `just gate` and about
7 minutes for `just app-e2e`. The gate's table has been 41 to 46 minutes
since the oracle was retired, and the e2e suite about 2.5 minutes since its
tests run side by side.
