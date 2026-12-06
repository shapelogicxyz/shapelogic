# Plan: Efficiency mode for long sliding searches

## Context

Written on 2026-11-29 from a conversation with the user about how to take
the sliding search deeper on "Abe 1 to 8 Heart" (`tmp/Abe.1 to 8 Heart.xmpuzzle`).
Its Problem 1 (Board 1) is paused at 208 moves (104 from each end), after
35 hours and 140,954,178,084 boards. Levels grow by about 1.13 a move at
each end, so the disk and the time a move takes both grow by about 1.85
every 10 moves. The disk runs out first.

Board 1: a 24 x 18 tray, a 4 x 3 grid of 6 x 6 cells. Nine cup blocks (one
cell each, a 4 x 4 pocket that opens upward), the heart block (two cells
side by side, two pockets that open left and right), one empty cell, and
ten 4 x 4 small pieces (two of them copies, the Hole pieces) that sit in
the pockets or in the empty cell. Keys are 100 bits in a 128-bit integer
(decision 0032). The search runs from both ends with nested slides
(decision 0033) and keeps **every level at both ends twice**: once as a
level file for tracing the path back (`Side::stored`) and once merged into
the visited sets for the one-way lookups (`Side::visited`,
`insertVisited`). A visited merge keeps both of its inputs until the merged
set is whole, so for a while there is a third copy, while the next level is
being made.

### What was measured (scratch, 2026-11-28)

The tools and logs are in `tmp/slide-efficiency/` (git-ignored):
`lab.cpp` (its own breadth-first search with the real tables and mover:
modes `exact`, `back`, `relax`, `blocks`), `build_lab.sh <repo root>`
(builds it against a checkout's core in about 25 s), `exact.log`,
`back.log`, `relax.log`, the CLI runs `cli-stops-apart-56.log` and
`cli-loose-56.log`, and `model4.py` (the disk model). The lab's level sizes
equal the CLI's, level for level (2,989,176 at 45 moves from the start).
Everything was measured to 46 moves at each end (about 19 million boards an
end), far short of 208: the factors may move at depth.

| Measurement | Result |
|---|---|
| How far back a one-way move's repeat is found | Start end: all 212,652 exactly 2 levels back from the level expanded, never more. Goal end: none. Relaxed mode: all 235,956 exactly 2 back. |
| Relaxed mode (a small piece alone in a cell with no block is always loose) | 2,427,289 boards at 46 moves against 3,603,713 exact: 33% fewer; 11% fewer than today's loose stops (decision 0031). The same growth a level. |
| Level file bytes a board (zstd 9, 16 KB chunks), level 46 | Today's key 4.85; cell digits (4 bits a piece) 5.60; 64-bit ranked key 2.73 (44% less). All levels to 44 merged: 3.12 against 1.31 (58% less). |
| Relaxed + ranked key | Per level 50% of today's bytes (level 46); all levels merged 38%. |
| The blocks alone on the cell grid | 5,443,200 layouts; 66 block moves start to goal, none more than 85 from the start. Too small to prune anything at 105 moves an end: no heuristic pruning in this plan. |

### What the stages buy (the disk model, `model4.py`)

Rows are cumulative. The model is pessimistic in absolute terms (it puts
today's 1 TB limit at 202 moves; the user reached 208): read the gains.

| | 1 TB | 2 TB | 4 TB |
|---|---|---|---|
| Today | ~202 | ~214 | ~224 |
| Window of levels + split in half (stages 2 to 4) | ~234 | ~246 | ~260 |
| + 64-bit ranked key (stages 5, 6) | ~244 | ~258 | ~272 |
| + relaxed mode (stages 7, 8) | ~248 | ~262 | ~276 |
| + levels made in parts (stage 9) | ~254 | ~268 | ~280 |

Time is then the limit: from 208, 250 moves take about 15 days, 260 about
27, 268 about 42 at today's speed (relaxed mode should cut a third).

## What Efficiency mode is

A sliding option the user turns on for a puzzle with many pieces and many
moves. It applies to a search from both ends (the goal is one arrangement)
with nested slides and optimized paths; anywhere else it is ignored and the
search runs as today. With it the search:

1. keeps only a window of the newest levels at each end, and no level files
   for tracing back; it looks for the board where the two ends meet;
2. then solves start → meeting board and meeting board → goal as two
   smaller searches and joins their paths (split in half);
3. keys a board as one 64-bit number when the board is made of grid cells,
   blocks and pocket pieces (the cell model);
4. treats a small piece alone in a cell with no block as being anywhere in
   that cell (relaxed), and afterwards replays the path, adding the moves
   that place such pieces, so the path is a real one;
5. makes each level in parts when the disk is short.

What the user sees change: a solution of relaxed mode is proven the
shortest only when the replay added no moves; otherwise the note says it
may be up to that many moves longer than the shortest. (Optimized paths
already give up the proof against a full search; the notes say so today.)
With Efficiency mode off, every search is bit for bit what it is now.

Stages 2 to 4 work on any board searched from both ends. Stages 5 to 8 need
the cell model (stage 5 decides which boards have it); without it the mode
is the window and the split only.

## How the orchestrator works (read this first)

This plan is run by an orchestrating agent that spawns one subagent a stage
and does none of the stage's work itself.

1. **One stage at a time, in order.** Stages share the worktree, its build
   folders and each other's code. Never run two at once. Start the first
   stage in Status whose box is empty.
2. **Spawn the stage's agent** with the Agent tool:
   `subagent_type: "general-purpose"`, `model` and `effort` as the stage's
   **Model** line says ("Opus 5.5 High" is `model: "opus"`,
   `effort: "high"`; "Fable 5.2 High" is `model: "fable"`,
   `effort: "high"`). The user asked for these levels, so pass `effort`.
   Its prompt:
   > You are doing stage N of the plan in
   > `/Users/colin/git/shapelogic/feature_slide-efficiency/docs/SLIDE-EFFICIENCY-PLAN.md`.
   > Read the whole plan first: its Context, "Rules for every stage" and
   > stage N. Work only in `/Users/colin/git/shapelogic/feature_slide-efficiency/`.
   > Do the stage's Work, run its Tests, then tick its box and add its Done
   > line as the rules say. Do not commit. Report back: what changed (files),
   > the tests run with their results and times, anything left unrun and
   > why, decisions you made, anything that grew beyond the stage, and the
   > stage's commit message.

   (Stage 0 works in the main checkout first; its own text says how.)
3. **When it returns, check** before telling the user: the stage's box is
   ticked with a Done line; `git -C <worktree> status --short` shows only
   files the stage would touch; the report names its tests and results.
   If something is missing, send the same agent a message (SendMessage)
   asking for it; do not do it yourself.
4. **Stop and report to the user** after every stage: two to five lines on
   what was done, the tests and their results, the stage's **Try it**
   command, and its commit message. Then wait. The user tests and tweaks
   first. Commit only when the user says to (CLAUDE.md): then stage
   everything in the worktree and commit with the stage's message, and go
   on to the next stage only when the user says so.
5. **Scope.** When a stage's agent says the work grew (a core change the
   stage did not name, a long run, another stage needed first), tell the
   user at once and wait.
6. **Checkpoints** are reviews by a fresh agent (Fable 5.2 High) that did
   not write the code. Its prompt names the plan, the checkpoint, and the
   commits or diff range to review, and asks for findings only (no edits).
   Give the findings to the user; fixes are a new agent of the reviewed
   stage's model, then the usual report and commit.
7. **Never touch the user's saved searches or the app's data folders.**
   Every CLI run sets `SHAPELOGIC_SLIDE_DIR` to a folder in the agent's
   scratchpad. The paused 208-move search of Board 1 lives in the app's
   sliding folder and must not be opened, moved or deleted by any stage
   (stage 4 reads only a copy made for its test).

## Rules for every stage

From AGENTS.md, CLAUDE.md and the user's standing instructions.

1. **Where.** All work happens in the worktree
   `/Users/colin/git/shapelogic/feature_slide-efficiency` (branch
   `feature/slide-efficiency`, made by stage 0). Release work stays on main
   in `/Users/colin/git/shapelogic/shapelogic`; do not edit there. The
   worktree has its own `build/`: build it with `just build release`
   (and `just build dev` for the tests). Never rebuild the main checkout's
   `build/release`: the user's app may be running a solve from it.
2. **Confirm before changing.** Function and file names here are as of
   commit eebea50. Read the code a stage names before changing it; if the
   plan is wrong about it, follow the code and say so in the Done line.
3. **Efficiency mode off changes nothing.** Every switch added defaults to
   off. With it off: the same levels, the same paths, the same saved
   searches and folder names, the same CLI text. The regression suite
   (`just regress --tier sliding`, 54 s; `just regress-text --tier all`,
   18 s) and `just test` (79 s) prove it.
4. **Saved searches.** A search saved in Efficiency mode has a state name
   of its own and a fingerprint that mixes the mode's settings, so a normal
   search never picks it up and the reverse. Every saved search of earlier
   versions stays readable (decisions 0040, 0041).
5. **Tests.** `just test` while working; `just test-all` (about 4 min)
   before calling a stage done. A stage that changes the level search or
   its threads (2, 3, 6, 7, 9) also runs, once at its end,
   `just regress --tier sliding` with all threads and with `--threads 1`
   (54 s and 249 s), `just test-asan` (13 min) and `just test-tsan`
   (6 min). Name a new slow case `[slow]` only when it must be; CI runs
   `ctest -LE slow`. A new test is seen failing once without the change
   (a scratch copy with the old file). Times are in `docs/TEST-SUITES.md`:
   tell the user before a run longer than a few minutes, and investigate a
   time far from the table.
6. **Speed runs** (A/B and benchmarks): one solve at a time, nothing else
   running, release build. A stage that changes the level search shows
   normal mode is no slower: `tests/bench/bench.py --session --old-bin
   <main's build/release/cli/shapelogic_cli>` (read only, never rebuilt).
   Write the numbers (before and after) in the Done line.
7. **Checks.** `just check <regex of the changed C++ files>` stays green;
   a suppression needs its reason on the line. American spelling everywhere
   (`spelling.test.ts`).
8. **The front end** (stage 10 only). `just app-check`, `just app-test`,
   and only the e2e spec files the change touches; never the whole e2e
   suite. A stage that changes `core/`, `engine/`, `api/` or `web/src` ends
   with `just site-demo --check`. Saving under `web/src/renderer/` reloads
   a running dev window: check `pgrep -fl "electron-vite dev"` first.
9. **Engine methods and API fields** follow api/README.md's "Adding a
   method": the schema entry, a contract call, `python3 api/gen_api_md.py`,
   `just app-gen`.
10. **Docs.** When a stage adds or moves a file, change its line in
    `docs/ARCHITECTURE.md`. The decision record is stage 11's; until then,
    each Done line holds the decisions made.
11. **No commits by stage agents.** Leave the stage ready to commit. Its
    commit message is `Sliding efficiency N: <summary>`.
12. **Recording.** When a stage is done, tick its box and add under the
    stage: `Done (date): what changed; tests added; the checks run and their
    results; numbers measured; decisions made; anything that differs from
    the stage.` That line and Status are the plan's record.
13. **Names.** Project files never name the user: write "the user".

## Status

- [x] Stage 0: worktree and baseline (Opus 5.5 High)
- [x] Stage 1: a depth limit for test runs (Opus 5.5 High)
- [x] Stage 2: window of levels, meeting board only (Fable 5.2 High)
- [x] Stage 3: split in half: the path from the meeting board (Fable 5.2 High)
- [x] Checkpoint A: review of stages 2 and 3 (Fable 5.2 High; fixes under stage 3)
- [x] Stage 4: carry a saved full search on in window mode (Opus 5.5 High)
- [x] Stage 5: the cell model and its 64-bit rank (Fable 5.2 High; done by Opus 5.5 High)
- [x] Stage 6: ranked keys in the level search (Opus 5.5 High)
- [x] Stage 7: relaxed mode: moves both ways (Fable 5.2 High)
- [x] Stage 8: replaying a relaxed path (Opus 5.5 High)
- [x] Checkpoint B: review of stages 5 to 8 (Fable 5.2 High; fixes under stage 8)
- [x] Stage 9: levels made in parts (Fable 5.2 High)
- [x] Stage 10: Efficiency mode in the app (Opus 5.5 High)
- [x] Stage 11: a long run on 8 Heart, the decision record (Opus 5.5 High)

---

## Stage 0: worktree and baseline

**Model:** Opus 5.5 High.

**Work.**
- `git worktree list`; then, from the main checkout,
  `git worktree add -b feature/slide-efficiency /Users/colin/git/shapelogic/feature_slide-efficiency main`.
  The main checkout may hold other sessions' uncommitted changes: leave
  them there.
- This plan was written in the main checkout, untracked. Copy it to the
  worktree's `docs/PLAN_FINISHED/SLIDE-EFFICIENCY-PLAN.md` and delete the main
  checkout's copy (`rm`, it is untracked), so the plan lives on the branch
  and its ticks go into the branch's commits.
- In the worktree: `just build dev`, `just build release`.
- Baseline on the release CLI, one run at a time, each with its own
  scratch `SHAPELOGIC_SLIDE_DIR`: Board 1 from both ends
  (`shapelogic_cli -d -q --solver sliding -o 0 --nested-slides
  --optimized-paths --slide-trace "<copy of tmp/Abe.1 to 8 Heart.xmpuzzle>"`)
  stopped by `timeout 600`. Record from the trace: moves deep at each end,
  boards visited, the disk the search took at its most, and the bytes of
  its newest levels. Save the trace in the worktree's
  `tmp/slide-efficiency/baseline-both-ends.log` (copy the folder
  `tmp/slide-efficiency/` from the main checkout first; `tmp/` is ignored).
- Build the lab in the worktree: `tmp/slide-efficiency/build_lab.sh
  /Users/colin/git/shapelogic/feature_slide-efficiency`. Run
  `lab "<puzzle>" exact 40 <scratch dir>` and check its level 40 is
  1,041,509.

**Tests.** None beyond the builds and the lab check.

**Try it.** `git -C /Users/colin/git/shapelogic/feature_slide-efficiency log --oneline -1`.

**Commit message.** `Sliding efficiency 0: the plan on its own branch`

Done (2026-11-29): worktree `feature/slide-efficiency` made from main
(eebea50); the plan moved here (the main checkout's untracked copy
removed; its other changes left alone); `tmp/slide-efficiency/` and
`tmp/Abe.1 to 8 Heart.xmpuzzle` copied in. `just build release` 71 s,
`just build dev` 54 s, both clean. Baseline (release CLI, alone, the
default threads, `timeout 600`): reached the start end 66 moves and the goal end
65 (131 in all; the goal's level 66 was under way when stopped), 862,067,621
boards visited; level sizes equal the lab's (start 40: 1,041,509; start
45: 2,989,176); start 60/64/65/66: 31,241,442 / 54,228,961 / 61,993,572 /
71,135,372, goal 60/64/65: 31,296,552 / 54,370,340 / 62,085,365. Disk:
the trace's last line 8.50 GB of kept files (making start 66 took 1.81 GB
at its most, the next level estimated at 3.57 GB); the folder's size at
its most (`du` every 3 s) 9.29 GB; memory at its most 4.24 GB (RSS). The
last save point (start 65, goal 64; `state.bin` read with a scratch
script) gives the newest level files: start 65 298.1 MB (4.81 bytes a
board), start 64 261.7 MB; goal 64 262.9 MB, goal 63 232.8 MB; the four
visited sets 698.9 / 336.9 MB (start) and 702.4 / 334.9 MB (goal). The
timeout's SIGTERM leaves the folder as of the last save point plus the
level under way (no save at the kill). Logs in the worktree's
`tmp/slide-efficiency/`: `baseline-both-ends.log` (the trace and
`/usr/bin/time -l`), `baseline-both-ends-du.log`,
`baseline-both-ends-state.txt`. Lab built in 22 s; `lab exact 40` level 40
is 1,041,509 as expected (17 s; `lab-exact-40.log`). No tests beyond
these, as the stage says.

## Stage 1: a depth limit for test runs

**Model:** Opus 5.5 High.

**Why.** Every later stage compares runs to the same depth. Today a run
can be cut only by time (`timeout`), which lands at a different depth each
time.

**Work.**
- `SlideSearch::maxDepth` (0: none). The level search stops before a level
  that would pass it, both ends counted (`depthNow()` in
  `LevelSearch::loop`), the way a save point stops it (decision 0034): the
  level under way finishes, the search is saved where it has a folder, the
  outcome is `Stopped`. A search carried on with a larger limit goes on.
- CLI `--slide-max-depth N`, in the help text of `-h sliding`.
- With no limit nothing changes.

**Tests.** A unit case: a nested fixture stopped at depth k, saved, carried
on with no limit: the same path and level sizes as one uninterrupted run.
The CLI test for the switch.

**Try it.** `SHAPELOGIC_SLIDE_DIR=$(mktemp -d) build/release/cli/shapelogic_cli -d -q --solver sliding -o 0 --nested-slides --optimized-paths --slide-trace --slide-max-depth 60 "tmp/Abe.1 to 8 Heart.xmpuzzle"`
stops at 60 moves (30 at each end).

**Commit message.** `Sliding efficiency 1: --slide-max-depth stops a search at a depth`

Done (2026-11-29): `maxDepth` (0: none) is a member of `SlideSettings`, so
`SlideSearch::maxDepth` as the stage names it, and it reaches the session's
searches through `slideSearchFor` too (`SlidingOptions` derives from it).
`slideNaming` lists it as no part of a search's name, so a search stopped at
a depth is carried on with a larger limit or none. `LevelSearch::loop`
checks `depthNow() >= maxDepth` beside the save point (after a whole
level, before the autosave) and once before the first level, so a search
carried on at its limit stops before it searches anything; it logs "The
search reached its depth limit of N moves (the start end a, the goal end
b)", ends Stopped and is saved by `run` as a pause is (not saved with no
folder). In the session a Stopped search with no pause asked for is a save
point's cut already (`savePointCut`: the start waits, the run ends). The
search over text keys ignores it (said in its doc comment). CLI
`--slide-max-depth N` (in `-h sliding`; refused on other puzzle kinds); a
start stopped there counts as not searched completely, ends the run (no
other start searched), prints "The search reached its depth limit of N
moves" with "run the same command with a larger --slide-max-depth, or
without it, to carry it on", exit 0, and `--json` gives `cut`, `reason`,
`saved`. The CLI's `slideDiskError` is now `slideCutReason`. The guide's
command-line page has the option and the message. Tests added: the unit
case "sliding: a depth limit stops a search between two levels and saves
it" (`test_sliding_saved.cpp`, 1.2 s, not `[slow]`: `settledBoard(37)`
from both ends stopped at 1, 4, moves-3 and moves-1, carried on at the same
limit (nothing searched) and then with none: the same level lines, visited
count, path places and length as one run; a limit of the path's length
finds it; no folder: Stopped, not saved; Klotski from the start alone
stopped at 30 and carried on to the same 81-move path); the names test
leaves the name unchanged with `maxDepth`; `tests/cli/test_cli.py` runs the
nested fixture to 10, carries it on to 20 (`--json`), then to its 47 moves,
and the refusals. Both new tests seen failing on a scratch copy with the
old `slide_level_search.h` (the search ran to its path). Checks: `just
test-all` 77/77 (276 s, the table's 239 s, with `just site-build` run
beside it); `just regress-text --tier all` 134/134 (17 s); `just regress
--tier sliding` 25 of 34 compared, 0 differ (52 s); `just check` on the
changed C++ files clean; `spelling.test.ts` passes; `just site-demo
--check` (the demo rebuilt for the core change, `site/public/demo/`;
`just app-install` first, the worktree had no `web/node_modules`) and
`just site-build` pass. Speed (release, alone): `bench.py --session
--old-bin` main's CLI: every row 0.95 to 1.06 (pentomino 6x10 one thread
0.939 against 0.993 s; brick solves the change does not reach); Board 1
from both ends to 90 moves, the trace's time at goal level 45, old/new
alternated: 13.4/13.8 s and 14.3/14.1 s. Board 1 with `--slide-max-depth
90`: stops at 45 + 45 (start 45: 2,989,176, as stage 0's baseline), 15.0 s,
757 MB at its most, 195 MB in its folder; the Try it run stops at 30 + 30.
Not run: `just test-asan`/`test-tsan` and `--threads 1` regression (the
rules ask them of stages 2, 3, 6, 7, 9).

## Stage 2: window of levels, meeting board only

**Model:** Fable 5.2 High.

**Why.** The biggest single gain (stages 2 to 4: about +32 moves at 1 TB).
Measured: a one-way move's repeat is never more than 2 levels back from the
level being expanded, at the start end; the goal end has none. Decision
0033 gives the reason: undoing a closing move takes two moves.

**Work.**
- `SlideSearch::window` (0: off; the mode's default 3). With it, each end
  keeps its newest `window` levels (the level being expanded and the
  `window - 1` before it) as separate sets, looks its one-way moves up in
  them, and deletes a level as it leaves the window. No `visited` sets, no
  `stored` levels for tracing back, no thinning (`thin`, `ageOut`,
  `insertVisited` are not used). The meeting test is unchanged (a new level
  of one end against the other end's newest two).
- When the ends meet, the search ends with a new outcome (say `Met`): the
  meeting board (canonical key) and the depth of each end. No path: stage 3
  makes it. `findSlidePath` and its callers must not mistake `Met` for a
  path or for "no path" (find every caller of `SlideOutcome`).
- Only for a search from both ends (`bidirectional_`); a search from one
  end ignores the window. Only for nested slides; without them the search
  already keeps two levels and the window only drops the levels for
  tracing back (allowed: same code path).
- The disk: `nextLevelNeed` and the budget count the window's levels, the
  level being made and its runs. Log lines: the window, and per level how
  many one-way repeats were found in the oldest level of the window (a
  rising count there is the sign the window is tight).
- Saved state: a new state name (after `BTSLSV02`), the window in the
  fingerprint (`nameSpace`), the window's levels named in `state.bin`.
  Pause and carry on work as before.
- CLI `--slide-window N` (0 off). `--json` adds `met` (the depths) when the
  outcome is `Met`.

**Tests.**
- On every nested fixture searched from both ends (6 Heart's problems,
  `test/test_sliding_nested.xmpuzzle`, the generated boards of the 0033
  tests): window 3 gives the same level sizes, level for level, and meets
  at the same total depth as the full search; the meeting board is one the
  full search's path could pass through (its depths add up).
- The hand-made board of decision 0033 (the C with a unit in its pocket),
  whose goal end finds one-way repeats in older levels: with window 2 the
  levels may grow (repeats come back) and the search still ends with the
  same answer; record what happens in the Done line.
- Stopped and carried on at each end: the same meeting as one run.
- One run of Board 1 with `--slide-window 3 --slide-max-depth 80` against
  stage 0's baseline: the same level sizes; the disk at its most (write
  both).

**Try it.** `--slide-window 3 --slide-max-depth 80` on Board 1, then
`du -sh` its scratch folder against a run without `--slide-window`.

**Commit message.** `Sliding efficiency 2: a window of levels, the meeting board found without the levels for tracing back`

Done (2026-11-29): `window` (0: off) is a member of `SlideSettings`, so
`SlideSearch::window` as the stage names it, and it reaches the session's
searches through `slideSearchFor`. `LevelSearch` has a window (`window_`)
where its tables go from both ends from the first level
(`meetsFromTheFirstLevel`: the goal one arrangement, with nested slides the
moves made backwards, no loose stops) and `oneEnd` is off; any other search
logs that the window is not used and runs as it did. The least window is 2
(`kSlideMinWindow`: the level expanded and the one before, which every
level is made from; 1 is taken as 2), and without nested slides it is 2
whatever is asked (no move is one-way). With a window `Side::stored` holds
the window's levels before the newest two, `step` looks the one-way keys up
in them (`Merge::perFilter` and `droppedIn` count what each holds),
`ageOut` lets go what left the window, and there are no visited sets, no
`restoreVisited`, no thinning; the goal end begins with the first level
whatever `meetFrom` says (the start end's first level still finds a goal
one move away by its moves: `Found`, with its path). Where the ends meet
the search ends `SlideOutcome::Met` with `SlideSearch::meeting`
(`SlideMeeting`: the board as a `State` in the assembly's order, which is
what stage 3 needs as a goal and as a start, `fromStart`, `fromGoal`), and
its folder goes as at `Found` (stage 3 keeps it). The guard:
`SlideSearch::windowEdgeRepeats`, each level's trace line (", window 3,
oldest N"), the debug line, and Info lines for the window and the meeting.
The disk: a level that leaves the window goes at once; one the last save
names (pin, decision 0040) would stay until the next save, so the search
saves itself again right then, as thinning does; `store_.used()`,
`nextLevelNeed` and the two budget checks then count the window, the level
being made and its runs without a change to them. Saved state: `BTSLSV03`
(the window and the edge count after the two flags, each end's `stored`
the window's older levels, no visited sets; `resume` refuses a state whose
levels are not the ones its depth has); `SlideNaming::window` (the row
"the window of levels", `kSlideNameValues` 13) goes into the name
(`kWindowFormat`) whenever a window is asked for, used or not, so that the
name follows the options as Continue's refusal does; with `oneEnd` it is 0.
The callers of `SlideOutcome`: the session counts a start that met
(`SlideRun::startsMet`, `metMoves`) and its note says the start slides to
the goal in N moves with no path made, never "no solution"; the CLI prints
`met: N moves (a from the start, b from the goal)` and a summary line (`-x`
the first), `--json` gives `"met":{"starts","moves","fromStart","fromGoal"}`.
CLI `--slide-window N` (0, or 2 to 1000; in `-h sliding` and on the guide's
command-line page, with the `met` field; refused on other puzzle kinds).
`tests/check-names.sh` allows `BTSLSV03`; ARCHITECTURE.md's map line and
the saved-search rule say the window.
Tests added (`[window]`): in `test_sliding.cpp`, "a window of levels meets
where a search that keeps every level does" (block boards, the C boards
without a grid, `test_sliding_nested.xmpuzzle`, boards with two-pocket
blocks, two boards without nested slides; one thread and three: the same
level lines, visited and one-way counts as the full search, `Met` at its
moves, the meeting board equal to the full path's state at `fromStart`
with copies as one; a window of 4 the same with nothing at its edge), the
same "more boards" (`[slow]`, 17 s: the generated boards of the 0033 tests
and 60 two-pocket boards), "a window of two levels searches repeats again
and meets after as many moves", "a window of levels on a board whose goal
end comes back to arrangements" (0033's hand-made board), "a search from
the start alone has no window", "a solve with a window of levels says the
ends met, not that there is no solution" (the session); in
`test_sliding_saved.cpp`, "a search with a window of levels is saved and
carried on" (stopped at 1, 2, 5, 8, moves-3, moves-1 between two levels
and in the middle of one: `BTSLSV03`, at most 7 files, the same meeting,
levels and counts; a full search and a window search never take each
other's saved search up; saved after every level the folder never holds
more than 7 files where the full search's grows); three window names
pinned and the naming walks extended (`test_search_names.cpp`,
`test_sliding_session.cpp`); `tests/cli/test_cli.py` (`--slide-window 3`
text and `--json`, stopped at 12 and carried on beside a full search, a
one-ended search, the refusals). New helper `heartBoard` /
`settledHeartBoard` / `kHeartSeeds` (`sliding_test_helpers.h`): the
generated boards of the 0033 tests have next to no one-way repeat when
searched from both ends (1 board in 600), a block needs two pockets for
them. Seen failing with HEAD's `slide_level_search.h` in its place (8 of
the 13 `[window]` and `[names]` cases, 5 CLI checks).
Checks: `just test` 31/31 three times (84 to 87 s); `just test-all` 78/78
(248 s); `just
regress --tier sliding` 25 of 34 compared, 0 differ (55 s), with
`--threads 1` 34/34 (250 s); `just regress-text --tier all` 134/134
(18 s); `just test-asan` 77/77 (946 s, the table's 805 s, after a cold
build of 62 s); `just test-tsan` 152/152 `[parallel]` cases and the
contract suite (446 s, the table's 355 s, after a cold build of 78 s);
`just check` on the changed C++ sources clean (one finding fixed);
`spelling.test.ts` passes; `just site-demo` (the demo rebuilt for the core
change, `site/public/demo/`), `just site-demo --check` and `just
site-build` pass.
Numbers (release, one run at a time). Board 1 to 80 moves, full against
window 3: the same 80 levels; 5.07 / 4.31 s; memory at its most (RSS) 326 /
187 MB; nothing on the disk while either ran (the trace's disk 0.0 MB, the
sets 117.2 / 43.0 MB in memory); the saved folder 62 MB in 85 files / 24 MB
in 7. To 110 moves, where the levels leave memory: the same 110 levels;
110.8 / 96.1 s; the disk at its most 1,131 / 407 MB by the trace (the
folder 1,499 / 388 MB), the sets in memory 1,187 / 481 MB, RSS 3.70 /
2.40 GB; the saved folder 1,380 MB in 116 files / 388 MB in 7. Every
one-way repeat was found in the window's oldest level: 53,070 to 80 moves,
1,252,176 to 110, all at the start end, as the lab measured. 6 Heart (not
a fixture of the repo: the CLI on a copy of the user's file in `tmp/`),
its three problems full against window 3: the same levels, met after 50
(25 + 25), 56 (27 + 29) and 47 (24 + 23) moves, the full search's; 8.3 /
8.8 s, 17.7 / 17.7 s, 6.0 / 5.9 s; RSS 489 / 400, 994 / 817, 365 / 330 MB.
Normal mode no slower: `bench.py --session --old-bin` main's CLI, every
row 0.83 to 1.03 (pentomino 6x10 one thread 0.931 against 0.939 s; brick
solves the change does not reach); Board 1 from both ends without a
window, the trace's time at goal level 45, old/new alternated in both
orders: old 13.0, 13.5, 13.8, 13.8, 14.0, 14.0 s, new 13.5, 13.9, 14.0,
13.4, 14.0, 14.1 s.
What happened on 0033's hand-made board (no path): window 3 is the full
search, level for level (23,969 arrangements, 16 moves deep, its 4 repeats
all in the window's oldest level). Window 2 does not end: the goal end's
repeats come back and its levels settle into a cycle of three sizes
(7,056, 8,226, 7,518) for as long as it was run (600 levels, 4.5 million
arrangements); the test stops it by a depth limit. So a window that misses
repeats gives the same number of moves where there is a path (every level
holds what the full search's level holds), but a search with no path may
never end; the count at the window's edge is the watch.
Differs from the stage: the meeting test intersects a new level with the
other end's newest level alone (the code as it was; the stage says its
newest two); the stage expected window 2 on 0033's board to end with the
same answer, and it does not end; the levels and the window's counts are
kept in one list (`Side::stored`) rather than a new member; 6 Heart ran by
the CLI, not as a unit test.

## Stage 3: split in half: the path from the meeting board

**Model:** Fable 5.2 High.

**Why.** Without the levels for tracing back, the path comes from two
smaller searches: start → meeting board (a moves) and meeting board → goal
(b moves). Each is about half as deep, so far smaller (on Board 1 a half
of about 104 moves is minutes to an hour, against days for the whole).

**Work.**
- When the window search meets at board x: build a search from the start
  with x as its one-arrangement goal, and one from x (as a start: the
  pieces' positions of x, `SlideSpace::decode`) to the problem's goal. Run
  each as a normal search from both ends with its path; if a half's disk
  need passes the budget, run it in window mode and split it again
  (recursion, depth-limited).
- Join the paths at x. Copies (the two Hole pieces) are one key but the
  path tracks which copy is which (`chainToPath` follows positions,
  decision 0037): the second half must be relabeled so its copies at x are
  where the first half left them.
- Check the joined path: every step a move (the tests' checker), length
  a + b, which equals the full search's fewest moves.
- Saved state: once x is found, `state.bin` (or a file beside it) names x,
  a, b and which half is done, so a pause during a half carries on there.
- The session (`solve_session_sliding.cpp`) and the CLI get the joined
  path as today's path.

**Tests.** On the fixtures of stage 2, with window 3: the path's length
equals the full search's; every step a move; the copies stay themselves
across the join (a fixture with copies, such as 8 Heart's Hole pieces at a
shallow depth or a generated board with copies). Paused in the first half
and in the second, carried on: the same path. A forced recursion (a tiny
budget) on a small board gives the same length.

**Try it.** 6 Heart Problem 1 with `--slide-window 3`: the same number of
moves as without, and `-p` prints the path.

**Commit message.** `Sliding efficiency 3: the path from the meeting board, solved as two halves`

Done (2026-11-29): `findSlidePath` makes the path of a search with a window
of levels from its two halves (`sliding_search.cpp`: `searchSplit`,
`joinHalves`, `searchHalf`; the table searches of a board are now
`searchTables`, and `searchName`'s body `nameOf`). Where the window search
meets, `SlideMeeting` also tells `alike` (for each piece the first of the
pieces the search keeps as one with it, from `SlideSpace::copies`) and
`saved` (the folder the meeting is saved in). The first half goes from the
start to the meeting arrangement x, the second from x (`decode`, as the
meeting gives it) to the problem's goal: each the attempts of any search,
with the whole's pieces, stop grid and options (never the grid worked out
again from the half's own start and goal), from both ends from its first
level, every level kept, its path traced as ever. The first half's goal is
`GoalCheck::endingAt` (new): one arrangement, each piece at its place in x
or at the place of a piece kept as one with it, so the half's tables group
the same copies and its one goal is x's key. The join: the second half's
states are told with every copy of a piece where the first half left it
(`sameBut` matches the places within the pieces kept as one), so the second
half's search and its name do not hang on the first half's path. The
lengths are asserted (`SL_ASSERT`: a and b moves, a + b in all): x is in
level a of the start end and level b of the goal end, the two add up to the
fewest moves, and every level of a window holds what the full search's
holds, so neither half can be shorter, also with a window that misses
repeats. `SlideSearch::meeting` stays set with `Found`.
Recursion: a half is searched with every level kept first; when that ends
out of disk (not a saved search that could not be read) or out of memory,
what it saved is deleted and the half is searched with the whole's window
and split in its turn (`kMaxSplits` 12; a half with no move leaves the
other unsplit, since a window would meet where the whole did). So the need
is measured by the budget's own checks, not forecast; a half that went on
with a window is carried on so (its saved folder is found by its name).
Saved state: at `Met` the level search writes the meeting as its state in
place of the one that names its levels (`LevelSearch::saveMeeting`,
`BTSLSV04`: the window, both depths, x, `alike`, and the first half's path
once made; `tests/check-names.sh` allows the signature) and deletes the
window's levels at once, so the disk is the halves'; `resume` takes such a
state up as `Met` without searching (`Resumed::Met`, the depth told as a
search carried on tells it). `joinHalves` adds the first half's path to
that state (with what it visited, so a run carried on counts as one never
stopped) and deletes the folder when the path is whole; an abort in a half
deletes it too. Each half's search is saved in a folder of its own under
the same problem key (`savedFolders`, `discardSaved` find them), named by
its own start and goal and `kPartFormat` (`SlideBoard::part`), so no search
of a whole start ever takes a half's up, even where x is the goal.
A half does not hear the whole's depth limit, tells no depth
(`onDepth`, `depthProgress` stay at a + b) and prefixes its trace lines
(`first half: start level 3: …`, nested for a half of a half). `visited`
counts the window search and the halves; `oneWayRepeats` and
`windowEdgeRepeats` stay the window search's.
New switch `SlideSettings::meetingOnly` (CLI `--slide-meeting-only`, among
the A/B switches; no part of a name): the search ends at the meeting with
`Met`, as stage 2 left it, which keeps stage 2's tests, the session's
`startsMet` note and the CLI's `met:` line and `--json` `met` reachable
(their texts now say the search was asked for the meeting alone). New test
hook `SlideSearch::onHalf` (a half's settings as its search is set up).
The session and the CLI needed no change for the path: `findSlidePath`
returns it. Help text, the guide's command-line page and ARCHITECTURE.md
(map lines, two rules) say the halves.
The guard for a window of 2 (stage 2's finding): no sound cheap one was
found (a search that goes round cannot be told from one that has not met
yet without the visited sets the window gives up); the level search now
logs a warning when a search with nested slides has the least window, that
a start with no path may never end and that 3 looks the repeats up.
Tests added (`[window]`): `compareWindow` (`test_sliding.cpp`) now also
runs each of stage 2's fixtures with its path (`checkJoinedPath`: the full
search's moves, from the same start to the same end, through the meeting
arrangement, every step a slide by `slideRoute`, on one thread and three,
windows of 2 to 5); "the halves of a search with a window of levels
keep each copy of a piece itself" (six `heartBoard` boards whose unit
pieces are copies of one piece: on each the first half leaves a copy where
the meeting names another); "a half that outgrows its room is searched
with a window and split again" (`onHalf` gives every half that keeps its
levels no memory, then no disk: the nested fixture's 47 moves joined of
single moves, a board with copies and one-way repeats, a board without
nested slides); "a solve with a window of levels has its solution, the
path made of two halves" (the session); in `test_sliding_saved.cpp`, "a
search with a window of levels stopped in a half of its path is carried on
there" (stopped in either half by a pause between two levels, in the
middle of one and at a save point: `BTSLSV04` and nothing else in the
meeting's folder, two saved folders, the same path and visited count as
one run, no level of the whole search or of a finished first half searched
again; stopped in both halves; beside a search that keeps every level;
`resume` off; `discardSaved`; an abort; the meeting alone asked of a saved
meeting; a half of a half stopped and carried on with its window); in
`test_sliding_session.cpp`, "a solve with a window of levels is carried on
through the halves of its path" (a save point at every level, through the
session); `tests/cli/test_cli.py` (`--slide-window 3` prints the 47-move
solution and its pictures, `--json`, carried on after a depth stop,
`--slide-meeting-only` text and `--json`). Stage 2's cases that end at the
meeting now ask for it (`meetingOnly`). Seen failing with the call of
`joinHalves` taken out (in place, then put back: 6 of the 10 quick
`[window]` cases and 5 CLI checks).
Checks, all run after the last code change (a fix to a test): `just test`
31/31 (89 s; 85 s earlier in the stage); `just test-all` 78/78 (257 s);
`just regress --tier sliding` 25 of 34 compared, 0 differ (54 s alone;
87 s with the same answers when it ran straight after `test-all`), with
`--threads 1` 34/34 (250 s); `just regress-text --tier all` 134/134
(17 s); `just test-asan` 77/77 (874 s with its build; the run before it
failed one check of the new saved-halves case, which compared trace lines
with their times: the case now compares the level sizes); `just
test-tsan` 156/156 `[parallel]` cases and the contract suite (417 s with
its build); `just check` on the changed C++ sources and the sources that
include the changed slide headers clean (80 files; one finding fixed, a
lambda that copied a const string); `spelling.test.ts` passes; `just
site-demo` (the demo rebuilt for the core change, `site/public/demo/`),
`just site-demo --check` and `just site-build` pass.
Numbers (release, one run at a time). 6 Heart (the CLI on the copy in
`tmp/`), its three problems, every level kept against window 3 with the
path: 50, 56 and 47 moves both ways; 9.2 / 9.7 s, 19.6 / 19.9 s, 6.5 /
6.7 s; RSS 494 / 400, 970 / 803, 367 / 313 MB (single runs on the final
build, after two hours of suites; a first set, before the last core edits,
was 8.4 / 8.6, 18.1 / 17.6 and 6.1 / 6.1 s); the ends met at 25 + 25,
27 + 29 and 24 + 23, and the two halves together took 0.2 to 0.3 s of
those times (48, 54 and 45 levels, the widest 138,107 arrangements against
6.47 million in the whole search). The three paths saved with `--save`
were checked step by step in a scratch test (`slideRoute` on every step,
29 to 34 of them moves of a piece with what is nested in it; the same
start and end arrangements as the full search's paths; on the build
before the last core edits). Board 1 with
`--slide-window 3 --slide-max-depth 80` stops at 40 + 40 as before (start
40: 1,041,509; 7 files saved). Normal mode no slower: `bench.py --session
--old-bin` main's CLI, every row 0.98 to 1.05 (pentomino 6x10 one thread
0.938 against 0.985 s; brick solves the change does not reach); Board 1
from both ends without a window, the trace's time at goal level 45,
old/new alternated: old 13.1, 13.6, 13.8 s, new 13.3, 13.5, 13.6, 13.7,
14.1 s.
Differs from the stage: a half's disk need is not forecast: the half runs
with every level kept and is searched again with a window only when the
budget's own checks stop it (on the boards tried a half never came near
what the whole window search took, so a forecast had nothing to test it
on; the forced recursion of the tests gives the halves a budget of their
own through `onHalf`, since no small board has a half that outgrows a
budget its whole window search fits); the meeting and the first half's
path are in `state.bin` itself, under a new signature, not in a file
beside it; the copies fixture is a set of generated boards, not 8 Heart at
a shallow depth (its goal is 200 moves away; `tmp/` is no fixture);
beyond the stage: `meetingOnly` with its CLI switch, the `onHalf` test
hook, the warning for a window of 2, and halves that go from both ends
from their first level whatever `meetFrom` says (as the window search
does).

Checkpoint A fixes (2026-11-29): (1) a meeting whose state cannot be
written keeps the last good save (decision 0040): `saveMeeting` keeps the
folder as the last autosave left it (the pinned files kept, as `run`'s
`asLastSaved` branch does) and says so in `SlideMeeting::lastSave`; the
halves are searched all the same, `joinHalves` deletes that folder once
the path is whole, and a run carried on after a stop in a half takes the
last save up, meets again and writes the meeting then. (2) The edge count
told honestly: with window 3 `windowEdgeRepeats` is every one-way repeat,
so it says nothing; only a window of 4 or more has an edge count (0 =
no repeat reached the edge: a sign, not a proof). Fixed in
`SlideSearch::windowEdgeRepeats`'s comment, the debug level line (no edge
count below 4) and the guide; stage 11 now also runs window 4 past depth
46 at each end and needs its edge count to stay 0. The default window
stays 3. (3) Not changed: a window search saves at every level after its
first autosave (the `namedLeft` save of a pinned level that leaves the
window); stage 11 measures what that costs. (4) A half that outgrows its
room is marked in the meeting's folder (`<half>.windowed`, `kHalfMark`)
before its saved search with every level kept is deleted; a run carried
on searches it with its window at once, and `resume` leaves the marks.
(5) A saved meeting (`BTSLSV04`) is taken up only when every piece is at
a place its tables know with a code, no two pieces overlap, the
arrangement is the one the search keeps for it (`decode` of its key),
the copies are the search's own, and an end has no move exactly when the
arrangement is its own; else it is refused with `resumeWhy_` and kept as
it is (decision 0041). Depths that pass and are still wrong show as a
half of another length: `joinHalves` then ends with Disk and
`savedUnread` and keeps the folder, where it asserted before. (6) Left
as it is. (7) The CLI refuses `--slide-window 2` with `--nested-slides`
(unless from the start alone) without `--slide-max-depth`; the level
search's warning stays for the session. Tests added
(`test_sliding_saved.cpp`): "a meeting that cannot be saved leaves the
last good save" (the write made to fail at the meeting by a file size
limit; never stopped, and stopped in the first half then carried on: the
same path and visited count), "a saved meeting that is not this search's
is kept, and nothing is searched" (a piece on another, off the tray, a
copy told apart, no move at the start end, the depths shifted by one),
"a half that went on with a window is carried on so before it saved
anything"; `test_cli.py`: the refusal and window 2 with a depth limit
(47 moves). Each new unit case seen failing with its fix turned off in
place (7 checks; the mark's check; the damaged meeting searched on with
no end). Checks, after the last code change: `just test-all` 78/78
(258 s; the run before failed only the architecture map's 500-line limit,
fixed by shortening the new rule); `just regress --tier sliding` 25 of
34 compared, 0 differ (59 s), `--threads 1` 34/34 (250 s); `just
regress-text --tier all` 134/134 (16 s); `just test-asan` 77/77 (870 s
with its build); `just test-tsan` 159/159 and the contract suite (423 s
with its build); `just check` on the changed C++ sources and the slide
sources that include the changed headers (16 files) clean; `just
site-demo` (31 s, the demo rebuilt for the core change) and `just
site-demo --check` (41 s) pass; `spelling.test.ts` passes. No speed run:
nothing normal mode runs changed.

Follow-up (2026-11-30, `Sliding efficiency 12`): the halves of a split
search run in full mode. `halfSearch` (`HalfMode::Full`) turns off the
window, ranked keys and the relaxed puzzle and makes each level at once
(parts 0 becomes 1); a half that ends out of disk or memory is searched
again with the window and the whole's ranked keys and parts, never relaxed
(`HalfMode::Windowed`), and split again as before. The halves' names leave
the ranked, relaxed and window rows out, so no half saved by the earlier
commits (relaxed or ranked) is taken up; those folders are not read (the
branch was never released). At a relaxed meeting the halves on the board
may come to more than the relaxed a + b (`asMet` takes no fewer); then the
relaxed puzzle's halves are searched too and the shorter path kept (stage
10's follow-up, decision 0049's Follow-up). The meeting's state is
`BTSLSV06` (three paths: the first half on the board, the path on the
board, the relaxed first half); `BTSLSV04` is read as the meeting with no
half made.

## Checkpoint A: review of stages 2 and 3

**Model:** Fable 5.2 High, a fresh agent.

Review the diff of stages 2 and 3 for: a repeat the window could miss and
what happens then (more boards, never a wrong length); `Met` reaching any
caller that reads it as "no path"; the saved state (every file it names
pinned until the next save, decision 0040); the join of the halves with
copies; the disk accounting while a half runs. Findings only.

## Stage 4: carry a saved full search on in window mode

**Model:** Opus 5.5 High.

**Why.** The user's Board 1 search is paused at 208 moves after 35 hours.
A full search from both ends holds every level, so it holds the newest
`window` levels of each end: a window search can start from them instead of
from nothing.

**Work.**
- `convertToWindow(folder, window)` in the core: read the saved full
  search's state (`BTSLSV02`, both ends, nested), make the window search's
  folder (its own name), and put the newest `window` levels of each end in
  it as **hard links** to the full search's level files when both are on
  one volume (instant, no extra disk), else copies. Write its `state.bin`.
  The full search's folder is left exactly as it was: deleting it is the
  user's choice (stage 10 offers it).
- CLI `--slide-window-from-saved` (with `--slide-window N`): converts, then
  carries on in window mode.
- A saved search that is not a full nested search from both ends is refused
  with a message saying why.

**Tests.** A nested fixture searched fully to some depth and saved;
converted; carried on in window mode: the same meeting depth and path
length as an uninterrupted full run, and the full search's folder
unchanged (its files' sizes and times). Never run on the user's folders:
the test makes its own.

**Try it.** Board 1 with `--slide-max-depth 80` (full), then
`--slide-window 3 --slide-window-from-saved --slide-max-depth 90` on the
same scratch folder: it goes on from 80.

**Commit message.** `Sliding efficiency 4: a saved full search carried on in window mode`

Done (2026-11-29): `convertToWindow(full, windowed, window, problemKey,
fullKey, windowKey, copy)` (`slide_saved.cpp`, declared in `slide_store.h`;
more arguments than the stage's `(folder, window)`: the keys check whose
search it is and name the new state, `copy` is the tests'). It reads the
full search's state and refuses one that is not `BTSLSV02` (damaged or of
another start, a window or meeting state, without nested slides, from the
start alone or with an interval), takes each end's newest `window` levels
(the newest two as they are, the ones before from `stored`, every level
named or it is refused), hard-links them (`create_hard_link`, else
`copy_file`) into `<window folder>.making`, writes its `BTSLSV03` state
(the counts and the next file number carried on, the edge count 0) and
renames the folder into place, so a run cut short never leaves a half-made
window folder under the window's name; on any failure that folder goes and
the full search's folder is never written to. The switch is
`SlideSettings::windowFromSaved` (no part of a name, `slideNaming` says
why; the session gets it through `slideSearchFor` for stage 10; a half
never has it), with `SlideSearch::copySavedLevels` (tests), and the out
fields `convertedFrom` and `fromSavedRefused`. Where it acts:
`tableSearch` (`savedForWindow`, `windowFromSaved`, `refuseFromSaved` in
`slide_level_search.h`): with a window asked for and `resume`, the window's
own saved search is carried on as ever; else the full search of the same
tables is named (`searchKeyOf`, split out of `nameSpace`, the same bytes,
the window left out) and, saved, converted with the level search's own
window (`windowOf`, now also what `LevelSearch::run` uses), and the level
search then resumes it as any window search. Refused (nothing searched,
nothing changed): outcome Disk, `fromSavedRefused`, `savedUnread` when a
saved search is there, why in `error` and an Error log line; a start with
neither saved search is refused too (in the first attempt that would
search from the first move), so the switch never starts a search afresh.
`tableProbe` answers a saved-only probe Searched where a convertible full
search is saved. The disk budget counts the window folder's hard-linked
bytes as not its own (`sharedFileBytes`: deleting a link frees nothing),
in `setDiskBudget`; normal mode has no links there, so nothing changes. An
Info line tells the conversion (depths, files, bytes, linked or copied).
CLI `--slide-window-from-saved` (needs `--slide-window N`, refused with
`--restart`, which would throw the saved search away, and on other puzzle
kinds): a line `carried on with a window of N levels from the saved search
in …, which is left as it is`; a refusal prints `shapelogic_cli:
--slide-window-from-saved: <why>` and exits 1; `--json` adds `fromSaved`
(starts converted in the run). Help text, the guide's command-line page
(option row, a paragraph in "A window of levels", the JSON field) and
ARCHITECTURE.md (two map lines, the saved-search rule, shortened to stay
within the 500-line limit) say it.
Tests added: `test_sliding_saved.cpp` "a saved search that keeps every
level is carried on with a window of levels" (`[window][resume][parallel]`,
5.1 s in the dev build, not `[slow]`, like the window cases beside it):
`settledHeartBoard(284)` saved with every level at 1, 2, 3, moves-3 and
moves-1 moves, between two levels and in the middle of one, the levels
linked and (three cases) copied; made and stopped at once at its depth
(`BTSLSV03`, at most 7 files, each the full search's size, link count 2 or
1, the visited count carried), then carried on: the path's moves, every step
a slide, as many arrangements visited and the same level lines as a window
search from the first move (halves included); the full folder's every
file's size, last write time and bytes unchanged throughout, and afterwards
carried on without the window to the full run's path and visited count;
made and carried on in one run; a board with no path carried on to NoPath
with the full search's visited count; refused with nothing changed: no
saved search, one from the start alone (`meetFrom` keeps the goal end from
beginning under the same name), a damaged state, a missing level, one
without nested slides. `tests/cli/test_cli.py`: the help, saved to 20 then
carried on with `--slide-window 3 --slide-window-from-saved` (47 moves,
both texts, the full folder's files unchanged), stopped at 30 and carried on
by the same command (`fromSaved` 1, then absent), the full search carried on
after it, the refusal with nothing saved (exit 1), the usage refusals. Seen
failing with the conversion turned off in place (`savedForWindow` returning
Off at once: 122 failed checks of the unit case, 3 CLI checks), then put
back.
Checks, after the last code change: `just test-all` 78/78 (256 s; the run
before failed only the architecture map's 500-line limit, fixed by
shortening the rule); `just regress --tier
sliding` 25 of 34 compared, 0 differ (54 s); `just regress-text --tier all`
134/134 (16 s); `just check` on the changed sources and the slide sources
that include the changed headers (11 files) clean; `spelling.test.ts`
passes; `just site-demo` (31 s, the demo rebuilt for the core change),
`just site-demo --check` (41 s) and `just site-build` pass. Not run:
`just test-asan`, `just test-tsan` and the `--threads 1` regression (no
threaded code changed: the conversion runs before the level search, which
resumes the folder as any saved window search).
Numbers (release, one run at a time). Try it: Board 1 to 80 with every
level kept (5.0 s, 62 MB in 85 files), then `--slide-window 3
--slide-window-from-saved --slide-max-depth 90`: 6 files, 25.6 MB linked
(no disk taken), taken up in 0.0 s, on from 40 + 40 to 45 + 45 in 10.0 s
(RSS 558 MB), its folder 71 MB beside the full one's 62 MB, which `stat`
(size, mtime, link count) shows unchanged; levels 41 to 45 and their
one-way counts equal the full search carried on from 80 to 90 (start 45:
2,989,176, as stage 0's baseline). Normal mode no slower: `bench.py
--session --old-bin` main's CLI, two runs, every row 0.98 to 1.05
(pentomino 6x10 one thread 0.941 against 0.938 s; brick solves the change
does not reach); Board 1 from both ends without a window, the
trace's time at goal level 45, old/new alternated in both orders: old
13.5, 13.6, 13.9, 13.9, 13.8, 14.1 s, new 13.8, 14.0, 14.1, 13.6, 13.9,
14.0 s.
Differs from the stage: the function's arguments (above); a start with no
saved search at all is refused as well (the stage names only a saved
search of the wrong kind); a refusal exits the CLI with 1, not 0; beyond
the stage, the `.making` folder, `sharedFileBytes` in the budget, the
`--restart` refusal and `--json` `fromSaved`. For stage 10: the session
passes `windowFromSaved` through but tells a refusal only as a Disk outcome
with `savedUnread`; `savedFromStartAlone` with the switch answers as for a
search that would be carried on.

## Stage 5: the cell model and its 64-bit rank

**Model:** Fable 5.2 High.

**Why.** Measured: a board numbered among the boards that can exist takes
63 bits on Board 1 (61 relaxed) against 100, and its level files are 44% to
58% smaller after zstd. Memory a board halves (8 bytes).

**Work** (a self-contained piece of the core, no search change yet).
- `CellModel`, built from a `SlideSpace`'s tables when the board has a grid
  (optimized paths) and:
  - blocks: pieces whose every stop is a cell origin and which cover whole
    cells (one cell, like the cups; or several, like the heart);
  - small pieces: pieces whose every stop lies inside one cell, at most one
    of them in a cell at any time (prove it from the shapes: two cannot fit
    a cell's room), and which in a cell with a block can only be at one
    stop (the pocket's);
  - nothing else. Otherwise the board has no cell model (say why, for the
    log).
- The rank of a board: the places of the blocks that cover several cells,
  numbered together (a table of their possible joint places); the other
  cells as a permutation of the one-cell blocks and the empty cells (a
  multiset permutation: copies of a block, several empty cells); each small
  piece's cell in base (number of cells), copies kept in rising order;
  then, for each small piece in a cell with no block, its stop there
  (exact mode) or nothing (relaxed mode, stage 7). `rank` and `unrank`.
  If the count passes 2^64 the board has no 64-bit rank.
- Board 1's numbers to check against: block layouts 9 x 10! = 32,659,200;
  the small pieces 12^10; the stop value 4 (0 for no small piece in the
  empty cell, else its stop); 63 bits. The scratch `lab.cpp`
  (`Model::ranked`) is a working version for this board only.

**Tests.** `unrank(rank(b)) == b` for every board of the lab's exact
search of Board 1 to 30 moves, of 6 Heart's problems, and of small
generated boards searched completely (every arrangement). Distinct boards
give distinct ranks. Boards that are not cell boards (Klotski, ClimbPro24)
get no model.

**Try it.** None for the user (no visible change). The Done line gives the
bits for 6 Heart's and 8 Heart's boards.

**Commit message.** `Sliding efficiency 5: the cell model and a board's 64-bit rank`

Done (2026-11-29, by Opus 5.5 High: Fable was rate-limited): new
`slide_cells.{h,cpp}` (internal): `CellModel::make(CellBoard)` (the tables,
the tray's size, the grid, the copies, the floor's corner as buildLoose
counts the cells from) gives the model or why not (a line for the log), and
`cellModelOf(space, tray)` makes it from a `SlideSpace`. No search change.
The kinds, from each stop's mask: a block's box is whole cells at every
stop (one cell: Block, several: Wide); a small piece's lies inside one cell
at every stop; anything else, no model. Proven from the masks at build
(what the rank relies on): wherever two blocks' places share a cell their
masks meet (no two blocks in a cell); every stop of one small piece in a
cell meets every stop of another there (no two small pieces in a cell;
so not a loose position either, its mask being the union of its stops); in
each cell of each block place a small piece has at most one stop off the
block (the pocket's, kept in a table; a loose position is never one, as it
stands for two stops or more). Also refused: no grid, more than one layer,
more than 64 pieces or cells, too many joint places (2^20) or pocket
entries (2^24), more blocks than cells, a count above 2^64 - 1. The rank,
most significant first: the joint place of the blocks of several cells (a
table of every place of each, no two in one cell, copies rising); the
other cells as a multiset permutation of the one-cell blocks (copies one
kind) and the empty cells, lexicographic (the lab's Lehmer code where no
block has copies; worked with exact shares P*c/r through a gcd, no
128-bit arithmetic); each small piece's cell, base N (copies rising); for
each empty cell 0 or 1 + its piece's stop among the piece's stops there,
the loose position last (so tables with loose stops rank too). `rank`
checks everything it relies on and refuses rather than mis-ranks (two
blocks in a cell, a small piece off its pocket, two small pieces in a
cell, a row that is no stop); `unrank` refuses a number that is no rank
(a digit pair that disagrees, a stop told for no piece). `bits`,
`relaxedBits` (without the empty cells' digits, for stage 7) and
`describe`. For the tests: `checkCellRanks` (`sliding_search.{h,cpp}`,
beside `checkSlideMovesBack`; `SlideRankSet`, `SlideRankCheck`): the
model over the search's own tables (stops apart or loose, packed or not,
the narrowest key that fits), then every arrangement of the pieces at
their stops none on another, or what the moves reach breadth-first from
the start and backwards from the goal to given depths; each ranked,
unranked and compared with its canonical key, the ranks sorted for
shared ones; it also gives the count and the start's rank.
Tests added (`tests/unit/solve/test_slide_cells.cpp`, `[cells]`, 4 cases,
0.6 s in the dev build): 40 generated cell boards (`cellBoard`: grid 3, up
to two two-cell hearts, cups open left and right, whole blocks, one to
three dominoes in the pockets' row; half the pieces with goals, so copies
of blocks, of hearts and of dominoes come up), every arrangement with the
stops apart and with loose stops, and everything the moves reach in keys
of a code a piece and packed (over 50,000 and 10,000 arrangements); 6 with
a goal for every piece, everything from both ends and to depths 3 and 2;
the numbering pinned on two hand-worked boards (counts 12 and 18, start
ranks 5, 8 and 11), since stage 6 saves it; no model, with the reason, for
Klotski (no grid; on a grid of 2 a piece lies across cells), the boards of
decision 0033's tests (two units fit a cell), a piece across two cells,
two blocks that fit one cell (opposite corners), a unit with two stops in
a cup's pocket, more than 64 cells, and 64^30 arrangements. Seen failing
with the pocket proof and the copies' sort taken out in place (9 checks,
then put back). Scratch (`tmp/slide-efficiency/rank_check.cpp`, the
core's `checkCellRanks` on the user's files; `lab rank`, the core's rank
against the lab's `Model::ranked`), all with 0 refused, 0 wrong, 0
shared: Board 1 from both ends to 30 moves each (722,632 arrangements,
1.7 s) and to 40 (9,712,758, 24.7 s); with loose stops from the start to
30 (288,446); packed, the same 722,632; the lab's exact search from the
start to 30 (360,635) and to 40 (4,847,954) equal to the lab's rank in
every digit (the stop's value aside, numbered by position order here, C
L R there; zero the same) and given back; 6 Heart's three problems over
every arrangement their searches from both ends visit (to 25 + 25,
27 + 29, 24 + 23 moves: 32,388,099, 62,953,291 and 21,457,312
arrangements; 48, 97 and 32 s), Problem 1 with loose stops to 25
(5,885,543). ClimbPro24 (a copy of the user's file in `tmp/`): no model
(no grid; 138-bit keys).
Bits: 8 Heart's three boards (the same start in all three; the file holds
a start for Board 1 only, the others were assembled) 12 cells, 9 cups,
the heart (9 places), 10 small pieces, 3 stops a cell, 1 empty cell: 63
bits (count 8,088,686,326,657,843,200 = 9 x 10! x 12^10 x 4), 61 relaxed,
against 100 in today's key; with loose stops the empty cell's digit takes
5 values and the rank 64 bits. 6 Heart's three problems: 9 cells, 5 cups,
the heart (6 places), 7 small pieces, 2 empty cells: 41 bits, 37 relaxed,
against 58.
Checks, after the last code change: `just test-all` 78/78 (251 s);
`just check` on `slide_cells`, `sliding_search.cpp`, `test_slide_cells`
clean (one finding fixed: a division the analysis could not see was not
by 0); `spelling.test.ts` and the architecture map's web test pass; `just
site-demo` (32 s, the demo rebuilt for the core change) and `just
site-demo --check` (41 s) pass; `just regress-text --tier all` 134/134
(19 s) and `just regress --tier sliding` 25 of 34 compared, 0 differ
(52 s), though no existing code path changed. Not run: `test-asan`,
`test-tsan`, the `--threads 1` regression and the speed runs (nothing
the search runs changed; the model is not used yet).
Differs from the stage: the tests on Board 1 and 6 Heart are scratch
runs, not unit tests (the user's files are no fixtures), and so is
ClimbPro24's; the generated boards are new (`cellBoard`), since the 0033
boards have units that share a cell and so no model; the relaxed rank is
not made (stage 7), only its bits; tables with loose stops are ranked as
well (one more stop value), which the stage did not ask.

## Stage 6: ranked keys in the level search

**Model:** Opus 5.5 High.

**Work.**
- A key form for the level search (`TableForm`, `eachKey`): ranked, in the
  64-bit key, when the board has a cell model with a 64-bit rank and
  `SlideSearch::ranked` is set. `SlideSpace::encode` and `positions` go
  through the cell model; the field operations (`field`, `with`, `lift`,
  `put`, `keyField` on piece fields, `canon`, the goal test on
  `goalSingles`) have no meaning for a ranked key and must go through
  positions instead. Decision 0037 did the same for packed keys ("the mover
  works on positions, and keys are made whole"): follow that path and find
  every use of a field.
- The fingerprint mixes a ranked-format constant.
- Stage 4's conversion re-encodes the kept levels when the window search is
  ranked (a full search's keys are not).
- CLI `--slide-ranked`.

**Tests.** The same level sizes, level for level, ranked and not, on 6
Heart's problems and Board 1 to 50 moves, one thread and three; the same
path lengths; saved and carried on. Not taken up by a search without
ranked keys, nor the reverse.

**Numbers for the Done line** (one run at a time): Board 1 to 80 moves with
`--slide-window 3`, ranked and not: time, memory at its most, the bytes of
the newest levels on disk, bytes a board.

**Try it.** The same Board 1 run with and without `--slide-ranked`: the
scratch folder's size.

**Commit message.** `Sliding efficiency 6: ranked 64-bit keys for cell boards`

Done (2026-11-29): `ranked` (off by default) is a member of `SlideSettings`,
so `SlideSearch::ranked` as the stage names it, and the session's searches
get it through `slideSearchFor` (stage 10). `SlideSpace::build` takes
`rank`: with it the space keeps the board's `CellModel` (`model`;
`rankBy` in place of `layout`, `unrankedWhy` when there is none) and a key
is the arrangement's rank: `encode` ranks the positions, `positions` and
`posOf` unrank (a number that is no rank gives the start: a damaged file),
`canon` has nothing to do (the rank is the same whichever copy sits where,
as a packed key), `isGoal` compares with the goal's rank where the goal is
one arrangement (`rankedGoal`) and else reads the positions, and `own`,
`field` and `with` assert they are never asked. The mover follows decision
0037's path: `SlideSpace::whole` (packed or ranked) takes the place of
`packed` in `emitted`, `undoable`, `floodOver` and `floodShifts` (a group's
arrangement made from the positions), and `lift`/`put` take a `Lifted`
(the mover's scratch: the packed copies' codes, or every position and the
blocks' part of the rank, `Lifted::begin` once an expansion), so a small
piece's move is ranked by `CellModel::smallRank` alone and anything else
whole (`rank` is now `blockRank` + `smallRank`). `CellModel::share` divides
exactly without a division (the odd part's inverse modulo 2^64, where the
compiler has 128-bit numbers; the gcd as before elsewhere): the rank and
unrank of a long search are made billions of times. Never with loose stops
(their moves work on the fields): a search from the start alone with them
runs as it did. `slide_cells.h` no longer includes `slide_space.h` (a
`PosTable` declared; `cellModelOf` moved to `slide_space.h`), since the
space keeps a model now. `eachKey` moved to `slide_level_search.h` and
takes `rank`: ranked keys first, in 64 bits, then the keys as ever (tables
with no cell model do not fit them, so the next key is tried); `TableForm`
has `ranked`. The name (`searchKeyOf`) mixes `kRankedFormat` and whether
the keys are ranked whenever they are asked for, used or not, as the window
does, so a search asked for them never takes up one without them nor the
reverse; `SlideNaming::ranked` (row "ranked keys", `kSlideNameValues` 14),
so Continue's refusal names it. Out: `SlideSearch::rankedKeys`,
`unrankedWhy` (said once in the log as the search begins: "The keys are not
ranked: …"), `SlideSearchName::rankedKeys`; `keyNote` says "ranked", the
board's model is a debug line. Stage 4's conversion: with ranked keys and no
saved search that keeps every level in ranked keys, the one without them
is found in the key it ran in (`unrankedFullSaved`, eachKey's order) and
converted with `convertToWindow`'s new `LevelRecode` hook
(`windowFromUnranked`, `recodeLevel`): each kept level read (its file never
deleted, a guard keeps it), every key unranked from the full search's
tables and ranked, in sorted runs on the search's threads in a folder of
their own beside it, merged into the level's file under its own name (a
file of its own, no link; `WindowConversion::recoded`); the counts must
come out the same. `tableProbe` answers Searched for such a saved search
too. CLI `--slide-ranked` (in `-h sliding`, refused on other puzzle kinds),
`--slide-trace`'s key line says ", ranked"; the guide's command-line page
has the option row, the trace's word and a paragraph in "A window of
levels"; ARCHITECTURE.md's map lines (slide_cells, slide_space,
slide_level_search, slide_store) and the saved-search rule say it.
Tests added: `test_slide_cells.cpp` "ranked keys search a cell board level
for level as its own keys do" (`[cells][parallel]`, 0.4 s: 30 cell boards
with every piece's goal and 30 with it where a path from the start leaves
it, from both ends, every level kept and window 3, on one thread and three:
128 searches, all ranked, the same level lines, visited and one-way counts,
outcome and moves, 24 paths, every step a slide; 25 boards from the start
alone with the stops apart, ranked, the goal not one arrangement; loose
stops never ranked, with why; Klotski: its own keys, why, 81 moves);
`test_sliding_saved.cpp` "a search with ranked keys is saved and carried
on by itself alone" (`deepCellBoard`, a 10-move or longer path; every level
and window 3; stopped at 1, 3 and moves-1: a search without ranked keys
begins afresh beside it and leaves its folder as it was, the ranked one
carries it on to the same path, visited count and level lines; and the
reverse), "a saved search without ranked keys is carried on with a window
of ranked keys" (saved without and with ranked keys at 1, 2, 5 and moves-1:
made at once, `BTSLSV03`, the levels written again (link count 1, the log
says so) or linked (2), the full folder's files unchanged, carried on to
the moves, visited count and level lines of a ranked window search from the
first move); the naming walks (`test_search_names.cpp`,
`test_sliding_session.cpp`) have the row; `tests/cli/test_cli.py`: the help,
the nested fixture's search not ranked with why ("no grid of cells") and on
a grid of 3 ("piece 1 lies across cells"), 47 moves, stopped with ranked
keys and not taken up without them, carried on with them, the refusal on a
brick puzzle. `cellBoard` and its pieces moved to `sliding_test_helpers.h`.
Seen failing with the change turned off in place (no ranked attempt in
eachKey, no `kRankedFormat` in the name, no recode: 3, 1, 1 and 1 failed
checks of the four unit cases, 4 CLI checks), then put back.
Checks, after the last code change: `just test-all` 78/78 (258 s); `just
regress --tier sliding` 25 of 34 compared, 0 differ (56 s), `--threads 1`
34/34 (255 s); `just regress-text --tier all` 134/134 (18 s); `just test-asan` 77/77 (868 s, 895 s with its build; the table's 805 s);
`just test-tsan` 163/163 `[parallel]` cases and the contract suite (426 s with its build); `just check` on the changed C++ sources and the slide sources that include the changed headers (19 files) clean (one finding answered: a guard's destructor, NOLINT with its reason); `spelling.test.ts` and the architecture map's
tests pass; `just site-demo` (33 s, the demo rebuilt for the core change, `site/public/demo/`) and `just site-demo --check` (42 s) pass.
Numbers (release, one run at a time, nothing beside). Board 1 to 80 moves
with `--slide-window 3`, without / with `--slide-ranked`, alternated: the
same 80 levels; 4.29, 4.47 / 4.34, 4.44 s; memory at its most (RSS) 189,
188 / 97, 94 MB, the sets in memory at the last level 43.0 / 20.3 MB (the
trace; nothing on the disk while it ran); the saved folder 24.4 / 14.6 MB
in 7 files; the newest levels as saved at the stop (start 40: 1,041,509
arrangements, goal 40: 1,042,756) 5,241,133 and 5,309,558 / 3,102,039 and
3,158,238 bytes, 5.03 and 5.09 / 2.98 and 3.03 bytes a board (the six level
files 5.00 to 5.09 / 2.98 to 3.06; written once at the stop, so with the
fast compression a save uses). To 90: 13.7 / 13.6 s, RSS 571 / 243 MB, the
folder 71.0 / 41.5 MB, 4.97 to 5.08 / 2.89 to 3.00 bytes a board. (Before
`smallRank` and the exact division the ranked run to 90 took 14.8 s.)
Board 1 to 50, every level kept and window 3, one thread and three: the same
50 levels in all six runs; ranked window 3 stopped at 40 and carried on to
50: the same levels. 6 Heart (the CLI on the copy in `tmp/`), its three
problems, every level kept and window 3, `-t 3` and `-t 1`, without / with
ranked keys: the same levels in all 12 pairs, the window's paths 50, 56 and
47 moves (keys 41 of 64 bits); `-t 3`, every level kept: 17.1 / 19.8 s,
35.4 / 41.0 s, 11.0 / 12.9 s, RSS 466 / 236, 877 / 443, 332 / 170 MB (before
`smallRank`); after it problem 3 with window 3, `-t 3`: 11.8 s against
11.2 s. Stage 4's Try it ranked: Board 1 to 80 with every level kept (62
MB), then `--slide-window 3 --slide-window-from-saved --slide-ranked
--slide-max-depth 90`: 6 levels, 14.6 MB, written again in ranked keys in
0.4 s, on from 40 + 40 to 45 + 45 in 10.0 s (RSS 237 MB), levels 41 to 45
those of the search without ranked keys, the full folder's files (size,
mtime, links) unchanged, the window folder 42 MB. Normal mode no slower:
`bench.py --session --old-bin` main's CLI, every row 0.95 to 1.05 (pentomino
6x10 one thread 0.939 against 0.937 s; brick solves the change does not
reach); Board 1 from both ends without a window or ranked keys, the time to
goal level 45, old/new alternated in both orders: old 13.0, 13.9, 14.1,
14.0, 14.1, 13.9, 13.8, 14.0, 14.1, 14.5, 14.4 s, new 13.7, 14.0, 14.3,
14.7, 14.2, 13.8, 14.1, 14.5, 14.2, 14.3, 14.2 s.
Decisions: ranked keys never with loose stops; asked for, they name the
search whether or not the board has them; a key that is no rank unranks to
the start (as a damaged packed key gives code 0); the conversion writes the
levels again rather than refusing, and checks each level's count.
Differs from the stage: `ranked` is a member of `SlideSettings`, not of
`SlideSearch` alone; the tests on 6 Heart and Board 1 are scratch runs of
the CLI (the user's files are no fixtures), and the unit tests use the
generated cell boards; beyond the stage, the incremental rank (`Lifted`,
`smallRank`) and the exact division, `unrankedWhy`, `rankedKeys` out
fields, and `tableProbe` seeing a saved search without ranked keys.

## Stage 7: relaxed mode: moves both ways

**Model:** Fable 5.2 High.

**Why.** Measured: 33% fewer boards a level than the exact search, 11%
fewer than loose stops. Repeats still come at most 2 levels back.

**Work.**
- `SlideSearch::relaxed` (needs a cell model). After every move, a small
  piece alone in a cell with no block is at that cell's loose position (the
  loose classes of decision 0031, `buildLoose`), whatever stop it reached:
  the relaxation. `lab.cpp`'s `Model::relax` is the scratch version; the
  real one belongs in the mover's emit path, not a decode and re-encode of
  every key. With ranked keys it is the rank without the stop value.
- Forward moves: `expandLoose` already moves loose pieces; check that it
  gives exactly the relaxed rules (a block or the heart may arrive over a
  loose piece if any stop of the cell fits its pocket; the piece is then at
  that stop) and that `dropCovered` has nothing left to do.
- Backward moves for relaxed boards (`movesBack`), so the goal end can run.
  In the relaxed puzzle, "a block leaves and the small piece stays loose"
  reverses "a block arrives over a loose piece", so backward moves are
  close to the forward ones made the other way; one-way group moves are as
  in decision 0033. The goal itself is relaxed (a small piece alone in a
  cell of the goal is loose).
- Exhaustive check, like `checkSlideMovesBack`: on small cell boards, list
  every relaxed board and check the forward and backward moves against
  each other (none missing, none extra).
- CLI `--slide-relaxed`.

**Tests.** The exhaustive check. On every cell fixture: the relaxed
fewest moves ≤ the exact fewest; level sizes of Board 1 from the start to
46 moves equal the lab's `relax.log` (2,427,289 at 46). From both ends,
the search meets.

**Try it.** Board 1 with `--slide-relaxed --slide-max-depth 80`: the
boards visited against the same run without it.

**Commit message.** `Sliding efficiency 7: relaxed mode for cell boards, its moves made both ways`

Done (2026-11-29): `relaxed` (off by default) is a member of `SlideSettings`,
so `SlideSearch::relaxed` as the stage names it, and the session's searches
get it through `slideSearchFor` (stage 10). A relaxed search is always keyed
by the relaxed rank (`CellModel::make`'s `relaxed`: the rank without the
digits of the empty cells, `relaxedBits`, 61 bits on Board 1), whether or
not `ranked` is set: the relaxation then costs nothing in the emit path,
since the rank of the pieces' positions after a move is the relaxed
arrangement whatever stops the small pieces are at. `SlideSpace::build`
takes `relax`: the tables are made with loose stops (`buildLoose`), `unrank`
gives a small piece in an empty cell its loose position there (or its only
stop) and in a block's cell the pocket's stop, `rank` takes it at any
position of its cell, `singleGoal` reads the stops alone (the goal is
relaxed by its rank), and `loose` stays off (no key has a field for a loose
position), so `dropCovered`, `placeChain`, `concretes` and `covers` are
never run: nothing is left for them to do. The relaxed model proves two more things from the tables (else no
relaxed search, with why): a small piece with two stops or more in a cell
has its loose position there, and those stops are joined by steps that stay
inside the cell (one move apart with nothing else in it); and the ways to
place the small pieces of the empty cells stay within 1024
(`kMaxRelaxedPlaces`). The moves are `SlideMover::relaxedAt`, forwards
(`moves`) and backwards (`movesBack`), on positions: a loose piece counts
for the cells all its stops cover; a piece or a group whose way never comes
near a loose piece's other cells is worked out once, one that does for each
way of placing the loose pieces it comes near (`fillFrom`, `setDependent`,
`blockAt`, `floodOver`: expandLoose's own helpers), each arrangement told
once (a small piece's stops in a cell are one). Backwards as decision 0033:
a piece alone as forwards, a group as its outer piece slid away with each
part of what it holds, counted where that part is all it holds there.
One-way: never a piece alone (its move back is a move of an arrangement the
relaxed one stands for), a group forwards when it closed round a piece
(`undoable`, the loose pieces where they were for the move), backwards when
the part is not everything held; reasoned in `relaxedAt`'s comment and
checked exactly (below: none told two-way wrongly, none one-way needlessly).
`expandLoose` itself is not changed and not used: it works on key fields
and tells arrangements with pieces in place; relaxed, it gives the same
moves on every board checked (the check's third opinion), which answers the
stage's question. The search is from both ends only: no relaxed search with
`oneEnd`, without nested slides, with partial nesting or a piece that could
hold too many, or with a goal of more than one arrangement; such a search,
and one of a board without the relaxed model, runs as without the option,
and `SlideSearch::unrelaxedWhy` and an Info line say why
(`relaxedSearch` says it ran). A relaxed puzzle whose start is its goal
(they differ by stops in empty cells alone) is Found with no moves, the path
the start. The name mixes `kRelaxedFormat` and whether the search is
relaxed whenever it is asked for and `oneEnd` is not (`SlideNaming::relaxed`,
row "the relaxed puzzle", `kSlideNameValues` 15), so no search takes up
another's. `eachKey` takes `relax` (`triesRelaxed`): the relaxed puzzle
first, then ranked keys, then the keys as ever; `TableForm::relaxed`.
With a window the halves are relaxed too (the meeting told with loose
pieces at the first stop of their class, which the halves start from and
end at). `windowFromSaved`: a relaxed window search is made from a saved
relaxed search that keeps every level (linked); never from one that tells
every stop apart (its levels are other arrangements: refused as no saved
search). The path of a relaxed search is the relaxed puzzle's
(`chainToPath`): the start as it is, then each arrangement with a small
piece alone in a cell at the first of its stops there (at the last, at a
stop that fills its goal), each copy followed (`emitted`,
`CellModel::settle`); its steps are not all moves of the board, which stage
8's replay mends. CLI `--slide-relaxed` (in `-h sliding`, refused on other
puzzle kinds): `--slide-trace`'s key line says ", relaxed"; a solution of
the relaxed puzzle is told by a line `relaxed: ...` before it and `--json`
`relaxed` (how many). The guide's command-line page has the option row, the
JSON field and a paragraph in "A window of levels"; ARCHITECTURE.md's map
lines (slide_cells, slide_space, slide_level_search, sliding_search) and
the saved-search rule say it (no line added: the prose is at its limit).
For the tests: `checkSlideRelaxed` (`sliding_search.{h,cpp}`,
`SlideRelaxedCheck`), the stage's exhaustive check: every arrangement of the
board (each piece at each stop, none on another) and its own moves, each
end told relaxed, give the relaxed puzzle; over every relaxed arrangement,
whether the start leads to it or not, the relaxed moves are exactly those
(none that is no move of the board, none missing), the moves made backwards
are exactly the moves the other way (none missing, none extra), a move is
told two-way only when a move undoes it and one-way only when none does,
none is told twice, and the moves of the search with loose stops, each
arrangement relaxed, are the same; it also gives the relaxed puzzle's
levels from each end and its fewest moves.
Tests added (`[relaxed]`): `test_slide_cells.cpp`: "the relaxed moves of a
cell board are its own, made both ways" (1.0 s: 16 `cellBoard`s, two
`miniHeartBoard`s, one with copies, `twoStopUnitBoard`: 45,928
arrangements, 26,552 relaxed, 66,624 moves, 344 one-way each way) and "of
more cell boards" (`[slow]`, 4.8 s: 52 boards, 237,348 arrangements,
104,400 relaxed, 221,162 moves, 1,420 one-way each way): every count of a
difference 0; "the relaxed search of a cell board finds the relaxed
puzzle's levels and moves" (1.5 s; and "of more cell boards", `[slow]`,
8.9 s: 192 searches, 612 levels): every level kept and window 3, one thread
and three: each level of each end is the relaxed puzzle's as the check
gives it, the outcome and the fewest moves are its own, never more than the
board's (88 paths, 24 shorter than the board's by a move or more, 38 made
of halves, 4 with no relaxed move, the longest 18), the path from the start
as it is to the goal, the copies in any order; "a search that cannot be the
relaxed puzzle's runs as it is and says why" (Klotski, no nested slides, a
goal of more than one arrangement, the start alone, partial nesting, small
pieces with a hole of their own: the levels and moves of the search without
the option); `test_sliding_saved.cpp` "a relaxed search is saved and
carried on by itself alone" (2.6 s: every level and window 3, stopped at 1,
3 and moves-1; a search that tells every stop apart begins afresh beside it
and the reverse; window from a saved relaxed search linked, from one with
every stop apart refused); the naming walks (`test_search_names.cpp`, with a
pinned name and the `oneEnd` rule, `test_sliding_session.cpp`) have the
row; `tests/cli/test_cli.py`: the help, the nested fixture not relaxed with
why (no grid; no nested slides; the start alone), stopped with the option
and not taken up without it, carried on with it, the refusal on a brick
puzzle. New helpers (`sliding_test_helpers.h`): `miniHeartBoard` (a small
"1 to 8 Heart" on a grid of 6: cups open at the top, a heart of two cells
with a pocket to each side, 4 x 4 small pieces with three stops in a cell,
the goal where a chain of searches leaves the pieces; with copies of the
cups and of the small pieces) and `twoStopUnitBoard` (a unit whose two
stops in a cell share no cell, so that a block comes over it or not by
where it is). Seen failing with the change turned off in place, then put
back (the quick `[relaxed]` cases): never tried as relaxed (11 failed
checks in 3 cases); a group that closed round a piece told two-way (5);
the loose pieces a piece comes near not placed (the rank refuses an
arrangement: 2 cases fail; only `twoStopUnitBoard` shows it, added for
that); backwards, a group counted where the mover holds more (8). Not shown
by a failing test: that a group's moves need the loose pieces placed (no
board of the tests has a group that passes a loose piece's shared cells and
no stop of it; with that left out every case still passes, the results of
the code that does it being among those checked).
Numbers (release, one run at a time; logs in the agent's scratchpad). Board
1 with `--slide-relaxed --slide-max-depth 92`: the start end's levels 1 to
46 equal the lab's `relax.log`, level for level (46: 2,427,289), on all
threads, on one, with `--slide-window 3` and with `--slide-window 4`
(whose edge count stays 0); 20,398,514 arrangements visited against
30,309,892 with every stop told apart (33% fewer); one-way repeats 235,956,
all found 2 levels back, the lab's count exactly (one-way moves told:
303,216 to level 46 against the lab's 4,024,037, which expandLoose tells
far more freely). Time to 46 + 46: 13.7 s (the trace's goal level 46;
14.5 s the run, RSS 357 MB) against 16.1 s (18.3 s, RSS 1,165 MB in 128-bit
keys; with `--slide-ranked` 16.4 s, 465 MB): 15% less time for 33% fewer
arrangements, not the third the plan hoped for. Why: on one thread to 80
moves, 20.3 s for 5,111,697 arrangements against 24.0 s for 7,628,493 with
ranked keys, 3.96 against 3.15 microseconds an arrangement; the
arrangements the relaxed puzzle merges are the ones with a small piece in
the empty cell, which have few moves and are cheap, so the dear ones
remain. Try it, to 80 with every level kept, without / with
`--slide-relaxed`: 7,628,493 / 5,111,697 arrangements visited, 4.75 /
3.79 s, RSS 321 / 113 MB, the saved folder 61.9 / 31.1 MB. With
`--slide-window 3` to 90, `--slide-ranked` / `--slide-relaxed`: 13.68 /
11.50 s, RSS 239 / 196 MB, 24,314,679 / 16,352,656 visited, the saved
folder 41.5 / 37.1 MB in 7 files, its six levels 14,840,206 / 10,016,279
arrangements at 2.93 / 3.88 bytes each (fewer arrangements further apart:
11% fewer bytes a level, as the lab's 3.60 against 2.73 said). 6 Heart
(the CLI on the copy in `tmp/`), its three problems relaxed: 50, 55 and 47
moves (50, 56 and 47 with every stop told apart: problem 2 a move fewer,
for stage 8 to add), keys 37 of 64 bits; 4.7, 7.9 and 3.2 s (8 to 9, 18 to
20 and 6 s without), RSS 100, 137 and 72 MB, 6,487,041, 11,227,491 and
4,277,296 arrangements (28,444,092, 55,003,437 and 18,412,361 without:
two empty cells there); with `--slide-window 3` the same moves, met at
25 + 25, 27 + 28 and 24 + 23, in 4.8, 8.3 and 3.3 s, RSS 75, 114 and 61 MB.
Normal mode no slower: `bench.py --session --old-bin` main's CLI, every row
0.80 to 1.20 (the rows off 1.0 are solves of a few milliseconds; pentomino
6x10 one thread 0.921 against 0.959 s; brick solves the change does not
reach); Board 1 from both ends without any of the options, the trace's
time at goal level 45, old/new alternated in both orders: old 12.7, 13.8,
14.0, 14.4, 14.0, 14.5 s, new 13.7, 13.8, 14.2, 14.2, 14.3, 14.2 s.
Checks, all run after the last code change: `just test-all` 80/80 (253 s;
`just test` 31/31 in 88 s before it); `just regress --tier sliding` 25 of
34 compared, 0 differ (53 s), `--threads 1` 34/34 (255 s); `just
regress-text --tier all` 134/134 (18 s); `just test-asan` 79/79 (877 s,
905 s with its build; the table's 805 s); `just test-tsan` 166/166
`[parallel]` cases (316 s) and the contract suite (434 s in all with its
build); `just check` on the changed C++ sources and the slide sources and
tests that include the changed headers (22 files) clean (one finding fixed,
in a test helper); `spelling.test.ts` and the architecture map's tests
pass; `just site-demo` (36 s, the demo rebuilt for the core change,
`site/public/demo/`), `just site-demo --check` (41 s) and `just site-build`
pass.
Decisions: a relaxed search is always in ranked keys (no relaxed search
with a code for each piece); `relaxedAt` beside `expandLoose`, not a change
to it; asked for, the option names the search whether or not the board has
a relaxed search, but not with `oneEnd`; no relaxed search from the start
alone; the proofs the relaxed model adds (above); a relaxed search's saved
levels are never made from or into another search's; the path given is the
relaxed one until stage 8, and the CLI says so.
Differs from the stage: `relaxed` is a member of `SlideSettings`; the
relaxation is in the rank, not a change to keys in the emit path, and the
moves are a mover of their own, so `expandLoose` and `dropCovered` are as
they were (checked against, not used); the tests on Board 1 and 6 Heart are
scratch runs of the CLI (the user's files are no fixtures; no fixture of
the repo is a cell board, so the CLI's test covers the option's refusals
and names, and the unit tests the searches); the time saved is 15%, not a
third; beyond the stage, `unrelaxedWhy` and `relaxedSearch`, the CLI's
`relaxed` line and JSON field, the relaxed puzzle whose start is its goal,
and the conversion from a saved relaxed search.

Later (2026-12-04): a full search that tells every stop apart is now carried
on as the relaxed puzzle's (decision 0053, docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md);
this record is left as it was.

## Stage 8: replaying a relaxed path

**Model:** Opus 5.5 High.

**Why.** A relaxed path can be one move short of a real one each time a
small piece left behind at one stop (a block slid away from it, it did not
move itself) is swallowed by a block or the heart that needs another stop.
The extra move is always possible: the piece is alone in its cell and one
move goes anywhere it can reach (decision 0029).

**Work.**
- Replay the joined relaxed path (stage 3) on exact boards: keep each
  small piece's real stop; before a move that needs a loose piece at a
  particular stop, add a move of that piece to it; at the end, a move to
  the goal's stop where the goal has one. Count the moves added (r).
- The result: the real path (every step a move), its length D + r, D the
  relaxed fewest moves. Proven the shortest (of the grid's moves) when r is
  0; else at most r more than the shortest. Carry D and r with the
  solution (`Separation` or the session's result) for the note (stage 10),
  and in `--json` (`relaxedMoves`, `addedMoves`).

**Tests.** On every cell fixture: the replayed path checks move by move;
when r is 0 its length equals the exact search's; when r > 0 the exact
fewest is between D and D + r. A hand-made board where a block leaves a
piece behind and the heart then needs another stop: r = 1.

**Try it.** 6 Heart's problems with `--slide-relaxed --slide-window 3 -p`:
the path and, in `--json`, `addedMoves`.

**Commit message.** `Sliding efficiency 8: a relaxed path replayed as a real one, with the moves it added`

Done (2026-11-29): new `slide_replay.h` (internal): `replayRelaxed<Key>`,
compiled with each key width in `sliding_search_{64,...,512}.cpp` (extern
templates at its end). `findSlidePath` replays the path of a search that was
the relaxed puzzle's (`relaxedSearch`), after its halves are joined, so once
for the whole path (`replayPath`, `sliding_search.cpp`): the relaxed puzzle's
tables built again (`nameSpace`, they tell a relaxed arrangement by its rank)
and the board's tables with every stop told apart, in the key `eachKey` gives
with ranked keys asked for and the relaxed puzzle not (ranked where the
board's exact rank fits 64 bits). The replay goes along the relaxed path in
layers: layer k is the board's arrangements that the relaxed path's k-th
stands for, each with the fewest moves added to reach it; a move of the
board to an arrangement of the next relaxed one costs nothing, a move that
keeps the relaxed arrangement (a small piece alone in its cell moved to
another of its stops) costs one; each layer is a Dijkstra search of those
unit moves begun from what the layer before reached, cheapest first, ties in
the order reached; the last layer ends at the goal itself (`GoalCheck::all`).
Each copy of a piece is followed as `SlideMover::emitted` tells it, as
`chainToPath` does. So r is the fewest moves to add to this relaxed path
(not the fewest over every relaxed path of D moves), and the path given is
the board's, D + r moves, every step a move. Asserted (`SL_ASSERT`): the
path's first arrangement is the start, every layer reaches the next (a
layer holds every arrangement its relaxed one stands for, since the relaxed
model proves a piece's stops in a cell one move apart, and each relaxed move
is a move of one of them), the last holds the goal, and the length is D + r.
Nothing is saved for it (it is made again from the relaxed path, cheaply:
part of the times below). Out: `SlideSearch::relaxedMoves` (D) and
`addedMoves` (r), 0 otherwise, and an Info line ("The relaxed puzzle's path
of D moves is replayed on the board: no move added, so it is a path with the
fewest moves." / "r moves added, ...: D + r moves, at most r more than the
fewest."). For stage 10: the session keeps `SlideRun::relaxed`
(`SlideRelaxedPaths`: how many times a replayed solution was kept, and of the
one with the most moves added its D and r; reset as `startsMet` is), read by
`SolveSession::slideRelaxedPaths()`; its log line says "(N arrangements
visited, relaxed; D moves in the relaxed puzzle, r added on the board)"; no
note text yet. CLI: the `relaxed:` line before a solution is now "relaxed: D
moves in the relaxed puzzle, none added to make its path the board's: the
fewest moves" or "..., r added to make its path the board's: at most r more
than the fewest"; `--json` keeps `relaxed` (how many) and adds
`relaxedMoves` and `addedMoves` of the solution `dotlevel` gives, when it is
a replayed one. Help text (`-h sliding`), the guide's command-line page (the
option row, the JSON rows), the doc comments of `SlideSettings::relaxed`,
`relaxedSearch`, `findSlidePath` and `chainToPath`, and ARCHITECTURE.md (a
map line for `slide_replay.h`, `replayPath` on the sliding_search line; the
prose stays at its 500 lines) say it.
Tests added: `test_slide_cells.cpp` "a relaxed path is replayed as the
board's, with the move it adds" (`[relaxed][parallel]`): the hand-made board
`relaxedHeartBoard` (`sliding_test_helpers.h`, on miniHeartBoard's pieces,
three cells by two: a cup holding a small piece, the heart beside it, two
whole blocks below; the cup slides down and leaves the piece at the top of
its cell, and the heart, coming over the cell, holds it only at the left):
the board's fewest 3, the relaxed puzzle's 2 (`checkSlideRelaxed`), every
level kept and window 3 (two halves of a move each), one thread and three:
D 2, r 1, 3 moves, every step a slide (`checkGridPath`), the added move the
piece's to the left of its cell, the log line; the relaxed search cases of
stage 7 (`searchRelaxed`, quick and `[slow]`) now check that D is the relaxed
puzzle's fewest, the path D + r, the board has a path, its fewest between D
and D + r, equal to the path with r 0, and every step a move from the start
to the goal (`checkGridPath`, the copies in any order), and that every
relaxed path shorter than the board's had moves added: quick 60 searches, 24
paths, 4 with a move added (all still the board's fewest); slow 192
searches, 88 paths, 26 with a move added (26 moves; 24 the board's fewest, 2
a move longer: r bounds, it does not prove); `test_sliding.cpp` "a solve of
the relaxed puzzle keeps its path replayed, with the moves added" (the
session with optimized paths: the 3-move solution kept, every step a slide,
`slideRelaxedPaths()` 1 / 2 / 1, the log line; without the option 0);
`test_sliding_saved.cpp`'s relaxed case now compares D (not the path's
length) with the board's and stops at D - 1; `tests/cli/test_cli.py`: the
hand-made board as the new fixture
`tests/data/puzzles/sliding/slide_relaxed_heart.xmpuzzle` (written by the
core's `savePuzzle` from `relaxedHeartBoard`; not in the regression corpus):
without the option 3 moves and no `relaxed`, `relaxedMoves`, `addedMoves`;
with it, and with `--slide-window 3`, `dotlevel` 3, `relaxed` 1,
`relaxedMoves` 2, `addedMoves` 1, and the `relaxed:` line before `level: 3`.
Seen failing with the replay turned off in place (its call skipped): 5 of
the 8 `[relaxed]` cases (330 checks) and 4 CLI checks; then put back.
Checks, all after the last code change: `just test-all` 80/80 (259 s); `just
regress --tier sliding` 25 of 34 compared, 0 differ (74 s with its build);
`just regress-text --tier all` 134/134 (18 s); `just check` on the changed
C++ sources (`sliding_search*.cpp`, `solve_session_sliding.cpp`,
`solve_session.cpp`, `cli/main.cpp`, `cli/options.cpp` and the three test
files; the new header through them) clean; `spelling.test.ts` and the
architecture map's tests pass; `just site-demo` (37 s, the demo rebuilt for
the core change, `site/public/demo/`) and `just site-demo --check` (41 s)
pass.
Numbers (release, one run at a time). Try it, 6 Heart (the CLI on the copy
in `tmp/`) with `--slide-relaxed --slide-window 3`: problem 1 D 50, r 0, 50
moves (4.4 s, RSS 78 MB); problem 2 D 55, r 1, 56 moves, the board's fewest
(7.7 s, 112 MB); problem 3 D 47, r 0, 47 moves (3.1 s, 61 MB); stage 7's
times without the replay 4.8, 8.3 and 3.3 s. The same with every level kept,
saved with `--save` and checked in a scratch test: every step a slide
(`slideRoute`; 29, 30 and 29 of them moves of a group), 50, 56 and 47 moves.
Not run: `just test-asan`, `just test-tsan`, the `--threads 1` regression and
the speed runs: nothing threaded or in the level search changed (the replay
runs on the search's thread after it, only for a relaxed search).
Decisions: the replay is of the path the search found, its fewest added
moves, not a search for the relaxed path that needs fewest (r is an upper
bound, as the slow case shows twice); the board's keys for it are eachKey's
with ranked keys, so it needs no new key; D and r are carried on
`SlideSearch` and the session's run (`SlideRelaxedPaths`), not on the
`Separation`, which files save; failures of its invariants assert.
Differs from the stage: the hand-made board is also a fixture file (for the
CLI's `--json` check); the session's note is stage 10's (the data is there);
beyond the stage, the log lines, the CLI's `relaxed:` wording and
`slideRelaxedPaths()`.

Checkpoint B fixes (2026-11-29): the six findings of the review of stages 5
to 8 (at c8d1564), each seen again in the code, and the two bugs seen in the
reviewer's scratch test before anything was changed (the U block: the board 1
move, the relaxed search NoPath, `checkSlideRelaxed` 2 moves missing; the
group beside an upright domino: `assertion failed: r.has_value()`,
slide_space.h:807).
(1) A block that goes round a cell it does not fill (must-fix). The cause:
the block holds the small piece in that cell at every stop (it lies in the
block's outline), in a cell the model takes for an empty one, so the piece
is loose and in the block's group at once, and `relaxedGroup` placed it as
an obstacle in the way of its own group: no move told. Refused, as the
finding says is the safe default: the relaxed model (`CellModel::make`,
`relaxed`) proves one thing more from the tables, that no stop of a small
piece lies wholly inside the outline of a block's place in a cell that place
does not fill (wholly: relaxed searches have no partial nesting), else no
relaxed search, with why ("piece 2 fits inside the outline of piece 1 in a
cell that block does not fill"), and the search runs as without the option.
So a small piece alone in a cell is nested in none, which `relaxedAt`
assumed. The cell model itself and ranked keys tell every stop and keep
such boards. The Heart boards are taken as before: Board 1 61 bits relaxed
and 63 ranked, 6 Heart 37 and 41 (the CLI on the copies in `tmp/`).
(2) The first flood of `relaxedGroup` (should-fix): it goes against the
cells every stop of a loose piece covers, so it can bring the group over
that piece's cell where each of its stops lies on the group (a block with
no pocket for it there, or one whose pocket holds a piece of the group): no
arrangement of the model, and `encode` asserted. That flood now ranks with
`rankOf` (`SlideMover::unplaced_`): such a shift is passed through and
tells no stop (`untold_`); the group has then come near the piece's other
cells (asserted), so its moves are worked out with the piece placed, where
the shift is never reached. Tolerated, not refused: `twoStopUnitBoard` and
boards like it stay relaxed.
(3) The levels of a saved search written again in ranked keys
(`recodeLevel`, should-fix): it takes the search's `StopToken` and
`SlidePhaseProgress`; a stop, a pause as an abort, ends it between two
grabs of the level's blocks, in its merge (`Merge::abort` with the new
`Merge::abortOnPause`: nothing made there is kept by a pause either) or
between the merge's parts, `convertToWindow` removes its `.making` folder
(`Errc::InvalidState` tells the stop from a failure), and the search ends
Stopped, `saved` unless aborted, nothing searched, the saved search that
keeps every level left as it was by an abort too (it is another search's).
Told as the taking up of a saved search (`pickingUpSince`) and each level
as a merge (`SlidePhase::Merging`: its arrangements ranked, then merged),
with a debug line a level. Before any level is written the disk is asked
(`LevelRecode` is now a struct, `write` and `room`): the files as they are
plus twice the largest (`recodeDiskNeed`: the files written, and a level's
runs and merge) against `diskBudgetFor(workDir, diskBudget)`; with no room
it is refused as any conversion is (Disk, `fromSavedRefused`, the saved
search kept, `diskHeldToFree` as the budget says).
(4) A relaxed search asked for the meeting alone (should-fix): the count is
said to be the relaxed puzzle's, which the board's moves are no fewer than:
`SlideMeeting::relaxed`; the log line ("so the relaxed puzzle's goal is N
moves from its start, and the board's no fewer"); the CLI's `met:` line
("met: N moves in the relaxed puzzle (...): the board takes no fewer"; `-x`
too) and its summary line; `--json` `met` gets `"relaxed":true` (only
then); the session's note ("in N or more moves: the two ends of the
relaxed puzzle's search met after N, and the board takes no fewer"). The
help text of `--slide-meeting-only` and the guide's command-line page say
it.
(5) The name of a relaxed search (minor): `searchKeyOf` leaves the ranked
option out when the search is the relaxed puzzle's (its keys are the
relaxed ranks either way), so `--slide-relaxed` and `--slide-relaxed
--slide-ranked` are one saved search, and a window search asked for both
finds the full relaxed search saved with either (`savedForWindow` names it
over the same tables). Where the search is not the relaxed puzzle's the
two options name it as before, each for itself, and `SlideNaming` (the
session's refusal) still lists both. A relaxed search saved by stage 7 or 8
with both options is not found under its old name: they were never
released, and are not kept readable.
(6) The window's edge count (minor): stage 11's Work says that a block with
three or more pockets closing round two pieces may repeat an arrangement 3
levels back, so the run with `--slide-window 4` is what decides.
Tests added. `test_slide_cells.cpp`: "a search that cannot be the relaxed
puzzle's" has the section "a block that goes round a cell it does not fill"
(`roundBlockBoard`: a U, a ring, an H and a C: refused with why, the 1 move
found with and without a window, the exact model and ranked keys kept);
`groupOverLooseBoard` (the reviewer's second board) in the quick relaxed
moves and relaxed search cases; "the relaxed moves of boards with blocks of
any shape are their own" (0.7 s; and "of more boards", `[slow]`, 7 s):
`pocketBoard(seed)`, blocks of any footprint, their cells whole or with one
of eleven pockets, and small pieces of four shapes: 180 and 1,221 boards
with a relaxed search checked exhaustively (`checkSlideRelaxed`: every
count of a difference 0), 13 and 88 refused for a block round a small
piece's cell; such boards also searched (10 or more in the quick relaxed
search case, 100 or more in the slow one). `test_sliding_saved.cpp`: "a
saved search's levels written again in ranked keys: a stop, and no room"
(0.2 s: a pause and an abort, each after the first level and before any:
Stopped, nothing searched, no window folder nor `.making`, every file of
the saved search as it was, the progress told and ended; a disk budget of
a byte: refused with what is needed; then carried on to the path); the
relaxed case carries a search saved with both options on with the relaxed
puzzle alone, and makes the window search asked for both from the full one
saved with one. `test_search_names.cpp`: "ranked keys are no part of the
name of the relaxed puzzle's search" (the fixture `slide_relaxed_heart`,
two names pinned; Klotski, where the four mixes of the options are four
searches). `test_sliding.cpp`: "a relaxed solve asked for the meeting alone
tells the relaxed puzzle's moves" (the note whole, the log line,
`SlideMeeting::relaxed`; the note without the option now compared whole).
`tests/cli/test_cli.py`: the relaxed meeting's lines and JSON, and the
search saved with both options carried on with one.
Seen failing with each change turned off in place, then put back: (1) the
refusal: 11 checks in 2 cases, and of the pocket boards 4 lose moves (seeds
529, 2115, 2514, 2801; the first and third are in the quick case); (2) the
flood: the assertion in 2 cases, and on pocket boards 2370 and 2503 (both
in the quick case); (3) to (5): the four cases, 60 checks, and 3 CLI checks.
A scratch sweep before the tests were written (the first form of
`pocketBoard`, 6,000 seeds): 2,913 boards checked and 4,458 searched with
no difference, the flood's new path taken 356 times.
Checks, all after the last code change: `just check` (the whole project)
clean (255 s); `just test-all` 81/81 (264 s); `just regress --tier sliding`
25 of 34 compared, 0 differ (82 s), `--threads 1` 34/34 (256 s); `just
regress-text --tier all` 134/134 (17 s); `just test-asan` 80/80 (881 s,
902 s with its build; the table's 805 s); `just test-tsan` 168/168
`[parallel]` cases (321 s) and the contract suite (429 s in all with its
build); `just site-demo` (27 s, the demo rebuilt for the core change,
`site/public/demo/`), `just site-demo --check` (41 s) and `just site-build`
(8 s) pass; `spelling.test.ts` and the architecture map's tests pass
(`docs/ARCHITECTURE.md`: the map lines of slide_cells and
slide_level_search and the saved-search rule, changed in place: the prose
stays at its 500 lines). The same suites had all passed once before, ahead
of a rename (two identifiers that `spelling.test.ts` read as a British
spelling), and were run again whole after it.
Numbers (release, one run at a time): Board 1 with `--slide-relaxed
--slide-max-depth 92`: the start end's levels 1 to 46 the lab's
`relax.log`, level for level (46: 2,427,289), 14.2 s, RSS 340 MB (stage 7:
14.5 s, 357 MB); 6 Heart's problems 2 and 3 with `--slide-relaxed
--slide-window 3`: 55 + 1 and 47 moves in 7.6 and 3.0 s (stage 8: 7.7 and
3.1 s). `bench.py` was not run: the search's hot path gained one branch
(taken only in a relaxed group's first flood) and a merge's stop test one
flag.
Decisions: refuse, not handle, a block round a small piece's cell (the
relaxed moves stay as they are; expandLoose's way, `looseNear`, falls back
to every stop told apart, which a relaxed key cannot say); tolerate, not
refuse, the flood over a loose piece's cell; a stopped conversion keeps the
saved search even on an abort; the disk need is the files as they are plus
twice the largest, against the search's own budget; the name leaves the
ranked option out by what the search is (its tables), not by the options
alone, since a board with no relaxed search still runs in other keys with
ranked asked for than without.
Left as it is: `unrankedFullSaved` keeps the relaxed option in the name it
looks for, as every name does when the option is asked for (stage 7's
decision), so a window search asked for both options on a board with no
relaxed search finds a full search saved with `--slide-relaxed` alone, not
one saved with neither; and a relaxed window search is never made from a
full search that tells every stop apart (stage 7). Stage 10's Continue,
which carries a full search of normal mode on with a window, has to ask
for the window without the relaxed puzzle there. A stop in the middle of a
recode's merge is polled every 65,536 arrangements (`kTellEvery`), more
than the tests' levels hold: the tests stop it between levels and among a
level's blocks.

## Checkpoint B: review of stages 5 to 8

**Model:** Fable 5.2 High, a fresh agent.

Review for: a board the cell model takes that it should not (a piece that
could share a cell, a stop the rank cannot say); a use of a key field that
stage 6 missed; the relaxed rules against `expandLoose` and `movesBack`;
a replay that could produce an impossible move or miscount r. Findings only.

## Stage 9: levels made in parts

**Model:** Fable 5.2 High.

**Why.** Making a level takes about 4 times its bytes on the disk at its
most (decision 0040: the runs of everything the moves reach, and their
merge). Once the window and ranked keys shrink what is kept, that is about
half of the peak.

**Work.**
- `SlideSearch::parts` (0: as the disk needs; 1: one part, today). The next
  level is made in p passes; each expands the whole newest level but keeps
  only the boards whose key falls in its range (the key space cut in p
  ranges of about equal count, found from a sample of the newest level), so
  the parts are written in key order and join without a merge. Each pass's
  runs are about 1/p of today's.
- Choose p from the measured need (`nextLevelNeed`, `noteWork`): the least
  p whose share fits the free disk.
- Applies to every level search with a disk (not only Efficiency mode); off
  by default outside the mode until measured.

**Tests.** p = 1, 2, 5 give the same levels and paths on the fixtures;
saved in the middle of a level (a pause cuts it, as today) and carried on.

**Numbers for the Done line:** Board 1 window + ranked to 90 moves with
p = 1 and p = 4: the disk at its most and the time.

**Try it.** `--slide-parts 4` against no flag on the same run: the trace's
"making it took … of the disk at its most".

**Commit message.** `Sliding efficiency 9: levels made in parts when the disk is short`

Done (2026-11-29): `parts` (1, the default: every level made at once; 0: as
the disk needs; at most `kSlideMaxParts`, 64) is a member of
`SlideSettings`, so `SlideSearch::parts` as the stage names it, and the
session's searches get it through `slideSearchFor` (stage 10); `slideNaming`
lists it as no part of a search's name (the levels are the same, so a saved
search is carried on with any number of parts). `LevelSearch::step` makes a
level in passes: `partCuts` cuts the keys where a sample of the level being
expanded says they hold as many arrangements each (its blocks' first keys;
every key of a level of fewer than 64 blocks, so small levels are cut too;
fewer passes where the level has fewer arrangements than parts); each pass
(`expand` with a `KeyRange`) works out the moves of the whole level and
keeps what they reach in its range, after the goal check, which the first
pass therefore makes for every move; the pass's one-way merge (its look-ups
in the visited sets or in the window's levels) and its last merge run as
those of a level made at once, on a range's share of the runs; the parts of
all the passes, in key order, are the level, joined by `joinParts` as the
parts of one merge are (with loose stops `dropCovered` goes through all of
them first). The arrangements are counted once, in the first pass; a later
pass is told as work of the merge it ends in (`SlidePhase::Merging`: no new
phase for the app). A stop heard while a pass expands cuts the whole level,
the passes done with it, as it cuts a level made at once (the merges still
finish for a pause); nothing new is saved, and the level is made again from
its first pass. The trace line of a level made in parts ends `, parts N`;
the debug line says `making it took X of the disk at its most, in N parts;
the next may take Y in N parts`, and one more gives each pass's
arrangements (how evenly the cuts fell). With one part every line is as it
was.
The need: `nextLevelNeed(side, next, parts)` is the level and one pass's
share of the rest, `1 + (ratio - 1) / parts`, with the margin, at least
`1 + 1 / parts` (for one part the expression as it was, bit for bit).
`noteWork` keeps what a level made in parts took as what one pass would
have taken (`1 + (work / level - 1) * parts`), and such a level never
lowers what the levels before said: a pass's runs may fit the memory where
the whole level's would not (measured: Board 1 with 8 MB of memory in 4
parts showed 1.0 where a level made at once takes 2.4), and a search left
to the disk would then go back to fewer parts on the word of the parts
themselves. Left to the disk (`parts` 0), `partsFor` takes before each
level the fewest passes, at most `kSlideAutoParts` (8), whose need, beside
the reserve and what a save writes, the disk has free (one while the search
has no files); the stop at a level's end asks for the need in the parts the
next level would get, so the search stops for the disk (Disk, saved) only
when 8 passes do not fit; the levels kept for tracing back are thinned
first, by the need of a level made at once. It is chosen before each level,
not only after one, so a search carried on gets its parts at once (nothing
measured yet: five times a level at once, as ever). The budget counts what
the search keeps, as before: parts change only what the making takes of
the free disk. For the tests: `SlideSearch::onPart` (each pass as it
begins) and `pretendDiskBytes` (a disk of that size holding the search's
files alone, wherever the level search asks for the free space, now
`freeDisk`); out: `SlideSearch::levelParts` (the most passes a level of the
run was made in). CLI `--slide-parts N` (0 to 64; in `-h sliding`, refused
on other puzzle kinds) and, among the A/B switches, `--slide-memory-mb N`
(`SlideSettings::memoryBytes`, which the CLI could not set: Board 1 with a
window and ranked keys never touches the disk in 90 moves, so the stage's
numbers and its Try it need it). The guide's command-line page has both
rows and a section "Levels made in parts"; ARCHITECTURE.md's map line of
`slide_level_search.h` and the first rule of the slide search say it (no
line added: the prose stays at its 500 lines).
Tests added (`[parts]`): `test_sliding.cpp` "a level made in parts is the
level made at once" (1.8 s; `compareParts`: a start searched at once on one
thread, then in 2 to 5 parts on one to three threads, in memory and in
files: the same level lines with their one-way counts, visited and one-way
repeat counts, outcome, and path arrangement for arrangement, every level
in as many passes as asked where the level before has that many
arrangements; blocks from both ends with every level kept and with a
window, its halves in parts too; the two-pocket board whose ends come back
by one-way moves, every level kept and window 3; a start with no path; the
8-puzzle from both ends and from the start alone; loose stops; a cell
board in ranked keys and as the relaxed puzzle with a window, replayed: 14
searches) and "more searches" (`[slow]`, 22 s: the same wider, 2 and 5
parts, in files and in memory, windows of 3 and 4, Klotski from the start
alone in files with its levels thinned and the path traced across the
gaps, the nested fixture's 47 moves); `test_sliding_saved.cpp` "a search
whose levels are made in parts is stopped in a pass and carried on" (1.2 s:
every level kept and window 3, paused in the first, second and third pass
of a level 2, 5 and moves-3 deep: saved at its last whole level, the level
cut short not told and not counted, one name whatever the parts; carried
on with 1, 5, 0 and 3 parts to the path, visited count and level lines of
one run), "left to the disk, a level is made in as many parts as its room
asks for" (2.1 s: a window search in files on one thread, on pretended
disks of 140, 110 and 60% of what it takes at its most at once, the need
not measured: every level at once; in parts, where the same disk stops a
search whose levels are made at once; stopped for the disk, saved, and
carried on to the same meeting once there is room; and one disk with the
need measured) and "more disks" (`[slow]`, 12 s: 150 to 20% in steps of
10, measured and not: 3 and 1 disks searched in parts, each further than
at once, 8 and 10 too small); `test_search_names.cpp`: `parts` leaves the
name as it is; `tests/cli/test_cli.py`: the help, `--slide-parts 4
--slide-memory-mb 1` on the nested fixture (47 moves, the level lines of a
run without, each ending `, parts 4`, the debug line), stopped with 4 parts
and carried on with 2 and then with 0, the refusals. Seen failing with the
change turned off in place, then put back (the three quick `[parts]`
cases): every level made at once whatever is asked (40 failed checks, and
2 CLI checks); a pass that keeps the keys below its range too (37); every
pass counted as visited (22).
Checks, all after the last code change: `just test-all` 83/83 (266 s, 271 s
with its build); `just regress --tier sliding` 25 of 34 compared, 0 differ
(54 s), `--threads 1` 34/34 (256 s); `just regress-text --tier all` 134/134
(17 s); `just test-asan` 82/82 (893 s, 921 s with its build; the table's
805 s); `just test-tsan` 171/171 `[parallel]` cases (327 s) and the
contract suite (447 s in all with its build); `just check` on the changed
C++ sources and the slide sources and tests that include the changed
headers (15 files) clean (110 s); `spelling.test.ts` and the architecture
map's tests pass; `just site-demo` (38 s, the demo rebuilt for the core
change, `site/public/demo/`), `just site-demo --check` (41 s) and `just
site-build` (7 s) pass.
Numbers (release, one run at a time, nothing beside; the last suites had
just run, so the machine was warm). Board 1 with `--slide-window 3
--slide-ranked --slide-max-depth 90`, at once / `--slide-parts 4`: the same
90 levels; 14.3 / 53.0 s (13.5 / 52.4 s on a cool machine), RSS 247 /
164 MB, and nothing on the disk either way: the search fits the 2 GB of
memory. With `--slide-memory-mb 8`, so that the levels go to the disk:
15.4 / 57.7 s; the making of a level took at its most 20.1 / 8.9 MB of the
disk (the last level is 8.4 MB: 2.4 times it at once; in 4 parts the level
itself, a pass's runs fitting the memory); the disk at its most (what is
kept and the level under way) 57.8 / 47.3 MB. With `--slide-memory-mb 2`,
where a pass's runs go to the disk as well: 14.8 / 55.8 s; a level's making
23.7 / 12.7 MB (2.9 and 1.5 times the level: the model's 1 + 1.9 / 4), the
disk at its most 61.1 / 50.2 MB, 18% less, and the need a level made in 4
parts told for a level made at once 3.0 against the 2.9 to 3.2 measured at
once. With 8 MB in 2 and in 8 parts (on the build before the last change,
which does not touch what a level takes): 28.4 and 109.2 s, a level's
making 13.9 and 8.6 MB, the disk at its most 51.9 and 47.6 MB. The cuts fall
evenly: the four passes of the levels 44 and 45 each made 22 to 28% of the
level. So the time is the passes: the moves are nearly all of a level's
time, and a level in N parts takes N times as long (3.7 times in 4). With
ranked keys the making of a level is 2.4 to 2.9 times the level, not the 4
of decision 0040 that the Context's table assumes, and the window's six
levels are 4.9 times the newest: the disk allows a newest level about 22%
larger with 4 parts and 27% with 8, which at 1.13 a move is 3 to 4 moves in
all, not the table's 6, for 2 to 8 times the time of the last levels.
Stage 11 measures it at depth. Normal mode no slower: `bench.py --session
--old-bin` main's CLI, every row 0.97 to 1.01 on the final build (0.98 to
1.06 on the run before the last change; pentomino 6x10 one thread 0.940
against 0.945 s; brick solves the change does not reach); Board 1 from both
ends without any of the options, the trace's time at goal level 45,
old/new alternated in both orders: old 13.1, 13.8, 13.9, 14.1, 14.1,
14.3 s, new 13.5, 13.8, 14.0, 14.0, 14.3, 14.3 s, and on the final build
old 13.9, 14.7, 14.9, 14.7 s, new 14.1, 14.5, 14.8, 14.9 s.
Decisions: the default is one part, and `parts` names nothing; left to the
disk the most is 8 passes (each further pass costs a whole expansion and
leaves only the level itself to save); the parts are chosen for the level
about to be made, from its own end's newest level; a level made in parts
never lowers the measured need; the free disk decides, never the budget; a
level cut short keeps none of its passes (nothing new in a saved search);
later passes are told as merging; the halves of a split search take the
whole's `parts`.
Differs from the stage: `parts` is a member of `SlideSettings`; the cuts
come from every key of a small level, not only from a sample; the parts
are joined by `joinParts` (their chunks copied), which is the join "without
a merge" the stage means; beyond the stage, `--slide-memory-mb`, `onPart`,
`pretendDiskBytes`, `levelParts`, the debug line of each pass's size, and
the rule that keeps the measured need from falling. For stage 10:
Efficiency mode asks for `parts` 0; the app shows a later pass as the
merge of the level (its count of arrangements stands still meanwhile), and
`levelParts` tells that a search slowed down for the disk.

## Stage 10: Efficiency mode in the app

**Model:** Opus 5.5 High.

**Work.**
- The option: `SlidingOptions.efficiency` (api/types.json, engine,
  `slideSearchFor`: window 3, ranked and relaxed where the board has a cell
  model, parts by the disk), the Solver's Search Options (a checkbox
  "Efficiency mode" beside Optimized paths, with a short explanation of
  what it gives up), saved with the problem like the other settings
  (`SolverSettings` in types.json, the file's attribute), CLI
  `--slide-efficiency` (all of the above together).
- The notes: a solution from relaxed mode with r > 0 says it may be up to r
  moves longer than the shortest; with r = 0 nothing new. The Performance
  Analysis counts the window's disk.
- Continue: a paused search continues in the mode it was saved in. When a
  full search from both ends is paused and the user turns Efficiency mode
  on, Continue offers to carry it on in window mode (stage 4) and says that
  the full search's folder is kept until the user deletes it (the cache
  file manager lists it; check `web/src/main/cache-files.ts` names the new
  folders).
- The guide's page on the sliding solver: what the mode does and when to
  use it.
- e2e: only the spec files the option touches; contract calls for the new
  fields; `just site-demo --check`.

**Try it.** In the app (`just app-release` from the worktree, its own
build): open 6 Heart, tick Efficiency mode, solve Problem 1.

**Commit message.** `Sliding efficiency 10: Efficiency mode in the Solver`

Done (2026-11-29): two commits' worth. Engine (`Engine: slide efficiency
option`): `SlidingOptions::efficiency` (core) with `efficiencyApplies`
(asked, nested slides, a grid) and `slideSettingsFor` (window
`kSlideEfficiencyWindow` 3 unless one is set, ranked, relaxed unless
`windowFromSaved`, parts 0 unless another number is set); `slideSearchFor`
now takes the grid (`slideSearchFor(options, grid)`, its three callers
changed) and `slideNaming(SlidingOptions)` names the mode's settings, so with
the mode off or not applying every name, search and text is as it was.
`SlideHalfProgress` (`SlideSearch::halves`, set by `joinHalves` for the
whole's two halves only, the half's `onDepth` feeding its depth) and
`SolveProgress::slideHalf*`; API `SolveProgress.slideHalf` (`first`/`second`,
moves, depth, ms; null otherwise). `pendingSavedAs` (`SlideSavedAs`: none,
full, efficiency, window; the mode tried each way, a window search's own
folder only) behind `Document::slideSavedAs` and `sliding.resumeAdvice`'s
new `savedAs`. Session: Continue's refusal takes efficiency with
`windowFromSaved` over a paused search that keeps every level (its window and
ranked keys the mode's), takes the search that keeps every level after a run
that converted it (or was refused), and tells window/ranked/relaxed as one
"Efficiency mode"; a conversion refusal is its own (`SlideRun::fromSavedRefused`,
`savedUnread` not set for it) with the note "The paused search could not be
carried on in Efficiency mode. <why> Nothing was searched. To carry it on as
it was, turn Efficiency mode off, then Continue; to search in Efficiency mode
from the first move, Abort, then Solve."; `savedFromStartAlone` answers false
with `windowFromSaved` and a window (such a search is refused, not carried
on). The relaxed note (r > 0 only): "Efficiency mode found the solution in the
relaxed puzzle, ... its D moves there needed r more on the board, so the
solution of D + r moves may be up to r moves longer than the shortest" (and a
plural form). API: `SlidingOptions.efficiency`, `windowFromSaved` (read only
with efficiency), `SolverSettings.efficiency` (a box of `solverBoxNames`).
CLI `--slide-efficiency` (help, refusal on other kinds; with it
`--slide-window-from-saved` needs no `--slide-window`; the "carried on with a
window of N levels" line prints the search's window). Front end (`Sliding
efficiency 10`): the box "Efficiency mode" after optimized paths (stored by
sliding problems, no settings-dialog default, grayed without nested slides,
sent only with them), its tooltip; Continue goes through
`RunQuestions.askContinue`: in the mode the search was saved in
(`continueMode`, `withEfficiency`; the status line says when the box differs),
and a search saved with the mode off and the box on (with optimized paths)
asks "Carry On in Efficiency Mode?" (Efficiency Mode / Carry On as It Was /
Cancel, saying the saved search is kept until the solve ends or the cache
manager deletes it), not for a search an earlier version saved from the start
alone (its own question follows, mode off); the Performance Analysis, the
Details line, the empty scene and the preview's tag tell the half under way
once the ends met, with no estimates; the Efficiency note is no trouble
(`noteIsTrouble`); the cache manager lists `<folder>.making` as a leftover and
a problem's search kept with the mode off (state `BTSLSV02`, older than every
meeting `BTSLSV04`) as an item of its own beside the mode's (`BTSLSV03`/`04`
and a half's search, which begins after the meeting). Guide: solver-tab.md
(the option, Continue, the halves in the Performance Analysis),
puzzle-types/sliding.md (when to use it), command-line.md (the option row);
ARCHITECTURE.md map lines changed in place.
Tests added: `test_sliding_saved.cpp` "a paused solve is carried on in
Efficiency mode from its saved search" (`deepCellBoard`, paused by the depth
limit: the mode's settings and names, `pendingSavedAs` Full then Window, the
refusals, converted (levels written again in ranked keys), the full folder
kept, finished with the full search's moves), "Efficiency mode refused a
saved search to carry on says why" (the note, still paused, carried on
without the mode), "a solve paused in Efficiency mode is told as the mode's",
"the halves of a search with a window of levels are told as they are made";
`test_sliding.cpp`'s relaxed solve checks the note and solves again in the
mode (window, halves, the same 3 moves and note); `test_api_tables.cpp` ties
the two new enums; contract: `savedAs` in every resumeAdvice check, the
v1.8.1 board continued in the mode (refused with its note, the saved search
kept), solved again in the mode with `slideHalf` checked, the stored
setting; `test_cli.py` the option; web unit tests (settings, continueMode,
performance, run-text, problem-note, cache-files); `sliding.e2e.ts` (the
switches' order, the box on a paused v1.8.1 search: no mode question, the
setting stored). The fake engine's recordings recorded again. Seen failing
with the session's changes turned off in place (the refusal note, the
conversion's naming, the progress): 4 checks in 2 cases; then put back.
Checks, after the last C++ change: `just test-all` 83/83 (263 s; `just test`
31/31 in 99 s earlier); `just regress --tier sliding` 25 of 34 compared, 0
differ (57 s); `just regress-text --tier all` 134/134 (18 s); `just check` on
the 12 changed C++ sources clean (79 s); `just site-demo` (38 s, the demo
rebuilt), `just site-demo --check` (41 s) and `just site-build` pass; after
the last change: `just app-check` passes (16 s), `just app-test` 702/702
(30 s, the `app-gen` staleness test with them), and the e2e specs the box
shows in, `sliding`, `layout` and `tooltips`, 24/24 (26 s). The
worktree's Electron had a broken framework link (its first e2e run could not
launch it): reinstalled from the cache (`node_modules/electron/install.js`).
No screenshot changed (no guide shot opens a sliding puzzle's Search
Options), none retaken. Not run: `test-asan`, `test-tsan`, the `--threads 1`
regression and speed runs (no level search or threaded code changed: the
halves' progress is atomics written on the search's thread), the Python
module's options (it has no efficiency argument), and the Try it in the app.
Decisions: Efficiency mode is a member of `SlidingOptions`, not
`SlideSettings` (it is a set of settings, and the search's own name walk is
unchanged); it applies only with nested slides and a grid, so off-grid names
stay; a search that cannot go from both ends still runs under the mode's
names (each option says so of itself), as the plan's saved-search rule
allows; the paused mode is read from the disk (`savedAs`), not from the
page's memory, so a reloaded page or a reopened file carries it on rightly;
the analysis has no disk figure to count, so "counts the window's disk" is
the cache manager's sizes of the window's folders; the kept full search is
told apart by its `state.bin` signature and age, not by a marker (the folders
stay as stages 2 to 4 left them); a finished solve still deletes every saved
search of its problem, the kept one with them.

Follow-up (2026-11-30, `Sliding efficiency 12`): in Efficiency mode the
two halves where the window search met run in full mode (stage 3's
follow-up). At a relaxed meeting the path on the board P (the fewest moves
through the meeting arrangement) is kept when it has the relaxed D moves
(then the fewest); otherwise the relaxed puzzle's halves are searched too,
replayed, and the shorter kept (P on a tie). `relaxedMoves` is D and
`addedMoves` r = the solution's moves - D, whichever path it is: r 0 only
for a path proven shortest. Texts: the note ("Efficiency mode found the
solution through the relaxed puzzle ...: the goal is D moves from the start
there, and the solution, every step a move of the board, has D + r, so it
may be up to r longer than the shortest"), the log ("r more on the board"),
the CLI's `relaxed:` line ("D moves in the relaxed puzzle, r more on the
board" / "as many on the board"), `-h sliding`, the guide (solver-tab,
command-line). Progress: `slideHalf.moves` is 0 for a half on the board at
a relaxed meeting (not known until found; API description, `halfText`
leaves it out); the cache manager knows the meeting signature `BTSLSV06`
beside `BTSLSV04`. Tests: `test_slide_cells.cpp` "the halves of a relaxed
search with a window of levels are searched on the board" (28 meetings:
the halves' settings by `onHalf`, every path checked move by move, the
path the shorter of the two where both are made, the board's fewest with
D; 0.7 s) and "of more relaxed searches" (`[slow]`, 125 meetings, 4.6 s),
"a half of a relaxed search's meeting that outgrows its room is split on
the board" (windowed halves not relaxed, ranked, window 3; the same moves);
`test_sliding_saved.cpp` "a relaxed search with a window of levels stopped
in a half is carried on there" (each of the four halves, by a pause and at
a save point: `BTSLSV06`, nothing before searched again, the same path and
visited count; a relaxed half out of disk keeps the path on the board) and
a `BTSLSV04` meeting read without its half; the existing texts and the
replay case's window branch updated. Seen failing with the three core
files of HEAD in place (71, 2 and 1 failed checks). Numbers in decision
0049's Follow-up and the commit's report.

Later (2026-12-04): Continue in the mode now carries a full search on as the
relaxed puzzle's where the board has one, and the saved search is deleted by
the search made from it once that no longer needs it, not kept until the
solve ends (decision 0053, docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md); this record is
left as it was.

## Stage 11: a long run on 8 Heart, the decision record

**Model:** Opus 5.5 High.

**Work.**
- Tell the user first: this stage runs for hours on the release build and
  uses up to a few hundred GB in a scratch folder; nothing else should run.
- Board 1 to a fixed depth (`--slide-max-depth`, start at 140, more if the
  user agrees), once with `--slide-efficiency` and once without: time, disk
  at its most, memory, boards visited, and the bytes a board at depth.
  Compare with the model in this plan's Context and correct `model4.py`'s
  factors; give the user the new estimate of the depth for 1, 2 and 4 TB.
- Run the window's guard: the count of repeats found in the window's
  oldest level at each depth (stage 2's log line), and whether it changes
  with depth. With the default window of 3 that count is every one-way
  repeat found (the oldest level is the only one looked in), so it says
  nothing of the window (checkpoint A, finding 2): the run must also be
  done once with `--slide-window 4` past depth 46 at each end (past 92 in
  all), and its count at the edge (`window 4, oldest N`) must stay 0 at
  every depth before window 3 is trusted for the long run. That run is
  what decides it, not the measurement to 46 moves an end (checkpoint B,
  finding 6): every repeat measured so far came exactly 2 levels back, but
  a block with three or more pockets that closes round two pieces, one
  after the other, may repeat an arrangement 3 levels back, which a window
  of 3 no longer holds and so searches again unseen; only window 4's count
  at its edge shows whether that happens on the board.
- Measure what the saves cost with a window: after the first autosave a
  window search saves at every level, since the levels the last save
  pinned that leave the window force another save (the `namedLeft` save
  in `LevelSearch::loop`), bypassing `SaveCadence` (checkpoint A,
  finding 3). Time the saves on the long run (the debug log's "Saved the
  search's state" lines) against the levels' time; if they are more than a
  few percent, make the save of a pinned level that leaves the window wait
  for the cadence (the level's file then stays until the next save).
- The decision record (`docs/decisions/00NN-sliding-efficiency-mode.md`,
  the next free number on main and on the open branches), in the style of
  0033 and 0040: context, decision, measurements, consequences.
- `docs/ARCHITECTURE.md` and `docs/TEST-SUITES.md` where the stages added
  files or suites.

**Try it.** The user's own choice: Board 1 with Efficiency mode in the
app, from 0 or carried on from the paused search (stage 4).

**Commit message.** `Sliding efficiency 11: measured on 8 Heart; decision record`

Done (2026-11-30): measured on Board 1 (a copy of `tmp/Abe.1 to 8
Heart.xmpuzzle`), release build of HEAD 56b3da8 (`just build release`: no
work to do), one run at a time with nothing beside it, each in a scratch
`SHAPELOGIC_SLIDE_DIR` of its own (`SHAPELOGIC_SLIDE_DISK_GB=330`), the
default 2 GB of memory for the sets, ten threads; `-d -q --solver sliding -o
0 --nested-slides --optimized-paths --slide-trace --slide-max-depth N`, with
and without `--slide-efficiency`; stopped at 140 and carried on. The full
search was carried on to 180 (4.8 hours in all), Efficiency mode to 186
(stopped after its goal level 93 was saved, 5.7 hours in all; its depth
limit was 190), both left there and their folders deleted. Logs and the
runner (`run.py`: the trace timestamped, the folder's `du`, the RSS and the
free disk every 5 s; `table.py`, `saves.py`, `levels.py`) in
`tmp/slide-efficiency/stage11/`, the levels in `full-levels.json` and
`eff-levels.json` beside `model4.py`. Full / Efficiency: 140 moves 1,144 /
822 s, 1.63 / 1.15 billion visited, the folder at its most 16.4 / 1.5 GB,
RSS 5.4 / 3.8 GB; 160: 4,558 / 3,441 s, 6.36 / 4.67 billion, 56.3 / 7.7
GB; 172: 10,123 / 7,921 s, 14.1 / 10.6 billion, 109 / 18.2 GB; 180:
17,357 / 13,655 s, 23.8 / 18.2 billion, 191 / 31.0 GB, RSS 4.9 / 6.4 GB
(Efficiency's at its most while its newest levels fit the memory, to about
164 moves; 4.5 GB after); 186 (Efficiency): 20,445 s, 27.1 billion, 45.8
GB. So at 180 a fifth less time (19% less a level at 90 moves an end: 846
and 879 s against 1,051 and 1,085 s; about 0.65 microseconds an
arrangement either way) and 16% of the disk. Bytes a board at 90 moves an
end: 3.87 (128-bit keys, level 6.44 GB) against 2.98 (relaxed ranked, 3.88
GB); the full folder 7.4 bytes a visited arrangement at 180 (visited sets
2.3); the window 5.26 times its newest level; making a level 2.9 to 3.3
times the level in the mode, 4 to 8 in the full search. Surprise: the
relaxed puzzle's levels grow faster than the board's, 0.67 of the board's
level at 40 moves an end, 0.72 at 70, 0.78 at 90, so the third the lab
measured at 46 is a fifth at 90. Projected for the mode: about 23 hours
from the first move to 208 (11 more levels an end at about 1.13 each), its
folder at most about 180 GB there (the full search's about 1.2 TB); the
paused full search has not met at 208, so the meeting is beyond it (the
relaxed puzzle's may be sooner). `model4.py` corrected: the growth fitted
to levels 60 to 90 (1.137 a level at 90, 1.133 at 104, 1.125 at 140; the
old fit said 1.106 at 140), the bytes and ratios above, the relaxed ratio
rising, the window 5.26 times the newest level and the making 3.1, parts as
stage 9's rule; checked against the runs (the full folder at 180: model 198
GB, measured 191; Efficiency at 186: 43.9 GB, measured 45.8). New
estimate, the full search / Efficiency mode / with up to 8 parts: 1 TB
~204 / ~234 (5 days) / ~238 (9 days); 2 TB ~216 / ~246 (11 days) / ~250
(23 days); 4 TB ~226 / ~256 (21 days) / ~260 (36 days), 2 to 4 moves more
with growth 0.005 lower a level; the Context's table said ~254, ~268, ~280.
The trend puts the full search at 1.64 x 10^11 arrangements at 104 + 104 and
1.44 x 10^11 at 103 + 103, where the user's search counted 1.41 x 10^11
"at 208" (the app's depth may count the level under way). The window's
guard: Efficiency mode with `--slide-window 4` to 150 (75 + 75) and the
board's own puzzle in ranked keys (`--slide-window 4 --slide-ranked`) to
124 (62 + 62): the edge count 0 at every level, every level the window-3
or full search's; window 4 took the same time as window 3 to 150 (1,648
against 1,688 s), 25% more disk (3.9 against 3.1 GB). With window 3 every
one-way repeat is in the oldest level: 2.0 to 2.1% of each start level and
0.17 to 0.21% of each goal level (the relaxed goal end has a few, the
board's none), steady from 46 to 93 moves an end. So window 3 stays the
default. The forced save (`namedLeft`): 3.2 to 3.6% of the level time
while the newest level is in memory (each save writes it, 1 to 9 s), 0.0
to 0.1 s (0.25%) once the levels are made on the disk; 0.67% of the whole
run to 186 (137.7 of 20,445 s); the full search's saves by the cadence
0.07% from 140 to 180. Not more than a few percent: left as it is, no code
change. Decision record `docs/decisions/0049-sliding-efficiency-mode.md`
(0049 is free on main, every branch and the cell-search worktree);
ARCHITECTURE.md names 0049 in the slide search's rules and the fixture
`slide_relaxed_heart.xmpuzzle` in the `tests/data/` row (the stages had
given every new source its map line); TEST-SUITES.md: the times the stages
measured (`just test` 88 s, `test-all` 262 s, `test-asan` 893 s,
`test-tsan` 430 s, `just check` 255 s, marked) and rows for `just
site-demo` (35 s) and `--check` (41 s). Checks: `just test-all` 83/83
(262 s, 264 s with its build check; the table's 239 s, now 262). Not run:
the sanitizers, the regression suite and `bench.py` (no code changed), and
the Try it in the app. Differs from the stage: the depths are 180 and 186,
not one fixed depth (each ran to about its 6 hours); the window-4 run went
to 150, not to the long run's depth; the exact window-4 run is beyond the
stage.
