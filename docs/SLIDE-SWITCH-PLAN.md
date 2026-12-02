# Plan: switching a full search to Efficiency mode to free its disk

## Context

Written on 2026-12-02, on main at 37d5f62, for the user's request: when a
sliding search that keeps every level runs out of disk, offer Efficiency
mode as the way on, and let the switch free the disk the old search holds.

Today (decision 0049, "Saved searches"):
- Efficiency mode is a box in the Solver. A paused full search is carried
  on in it only when the user ticks the box and presses Continue ("Carry On
  in Efficiency Mode?", `run-questions.ts` `askEfficiency`).
- The switch (`convertToWindow`, `slide_saved.cpp`) makes the window
  search's folder from each end's three newest levels and leaves the full
  search's folder "as it was, every file of it", until the solve ends or
  the user deletes it in the Cache Manager.
- On a grid with a cell model the levels are written again in ranked keys
  (`windowFromUnranked`, `slide_level_search.h`). That needs room first:
  `recodeDiskNeed` = the levels' bytes + 2 x the largest, checked against
  the disk the search may take, with nothing freed. On a nearly full disk
  the switch is refused ("Nothing was searched").
- The disk-full dialog ("Cache Disk Full", `offerOffload`) offers only the
  offload folder (decision 0050, and the offload plan's stages 1 to 3).
  The note at a full search's disk stop says to free disk or raise the
  Sliding disk space; it never names Efficiency mode.

So the switch is offered least when it would help most. The old search is
kept so that the user can go back ("Carry On as It Was"), so that an
earlier version can still read a search, and because a run never deletes a
search that is not its own. None of that is worth more to a user whose
disk is full than going on.

What the switch would free (decision 0049's measurements, Board 1 at 180
moves): the full search's folder is 191 GB, its level files and four
visited sets. The window, in ranked keys and without the relaxed puzzle
(a switched search never uses it), is about 5.3 times its newest level:
about 40 GB (an estimate from the relaxed window's 31 GB and the levels'
1.66 against 1.30 billion arrangements). The rest, about 150 GB, is freed.

## What is built

1. **A switch that replaces the full search** (`SlidingOptions::
   replaceSaved`, with `windowFromSaved`; CLI `--slide-replace-saved`).
   Carried on in Efficiency mode, the full search is made into the window
   search and then deleted, every file of it, its offload folder's too.
   No part of a search's name: the window search is the one the switch
   makes today, level for level, and finds the same meeting and path.
2. **Room counted with what is freed.** The switch is refused before
   anything is deleted unless the disk, with the full search's other files
   gone, holds the rewrite and the next level after it (the need the search
   would tell at its next level, in the most parts it may take). The
   refusal says how much more room it needs. A replacing switch needs far
   less room than today's: see the order below.
3. **Safe at every step.** A replacing switch is made in this order, so
   that a crash, a stop or a full disk at any point leaves one search that
   Continue carries on:
   1. Checked: the state read, every level it needs there, the room.
      Nothing changed yet.
   2. The window's level files (each end's newest three) are moved into
      `<window>.making` with the full search's `state.bin` and a mark
      (`from-full`) saying the switch replaces it. A rename on one volume;
      a level the full search moved to the offload folder is read there.
   3. The full search's folder and its offload folder are deleted.
   4. Each level is written again in ranked keys inside `.making`, its
      source deleted once its rewrite is whole (without ranked keys, the
      moved files are the levels as they are). The peak is the sources
      left, one rewrite and its merge.
   5. The window's `state.bin` (`BTSLSV03`) is written, the mark removed,
      and `.making` renamed into place.
   A `.making` folder with the mark is the search until step 5: Continue
   finishes the switch from it, and Abort deletes it. The Cache Manager
   lists it as the problem's search, never as a leftover.
4. **One meaning per name.** Efficiency mode has five parts (decision
   0049), and today the user gets all of them at one time (ticked before
   Solve) and some of them at another (ticked on a paused search), under
   the same name. From here:
   - **Efficiency mode** (the Solver's box) is always every part, from the
     first move: the relaxed puzzle where the board has one, ranked keys,
     the window, the halves, the parts. The box says how a new Solve
     searches; ticking it never changes a paused search.
   - **Free Disk and Continue** is the switch of a paused full search: it
     keeps only the newest moves from where the search is, in ranked keys,
     and the rest of the saved search is deleted. It is never called
     Efficiency mode in the app. The Solver's status line, the Details
     line and the Performance Analysis call such a search "newest moves
     only (from move N)"; Continue's flash says "Carried on keeping only
     the newest moves, as the paused search was saved" (not "with
     Efficiency mode on"), and the box is left as the user set it.
   - Today's switch that keeps the old search beside the new one
     ("Efficiency Mode" in the Continue question) goes from the app: it
     frees nothing, and going back was its only gain. The CLI keeps
     `--slide-window-from-saved` without `--slide-replace-saved` for the
     tests and comparisons.
5. **The choice, at the disk stop and at Continue.** A full search from
   both ends with nested slides, where Efficiency mode applies (optimized
   paths, a grid, `efficiencyApplies`), tells at its disk stop whether
   Free Disk and Continue would let it go on (`SlideDiskStop::switchHelps`,
   `switchFreesBytes`, `switchNeedBytes`) and whether the board has the
   relaxed puzzle (`relaxedApplies`). The app's "Cache Disk Full" dialog
   then offers, in this order:
   - **Free Disk and Continue** (the default, where `switchHelps`): goes on
     from move N with no time lost. Each move keeps about a sixth of the
     disk from here; it is no faster, and the solution still has the
     fewest moves. The saved search cannot go back to keeping every move.
     The disk before and after is told.
   - **Start Over in Efficiency Mode** (where `relaxedApplies`): deletes
     the saved search and solves again from the first move with every
     part. It tells the time the paused search has taken (the run's
     time), and that getting back to move N takes most of that again;
     after that each move is faster (about a fifth on Board 1) and takes
     about a sixth of the disk, and the solution may be a few moves
     longer than the fewest (the note says how many at most). Yes ticks
     the box, aborts, and solves.
   - **Keep Going (Slower)**, where the offload folder helps, as today.
   - **Stop.**
   Where the board has no relaxed puzzle, Start Over is not offered: it
   would cost the time and gain only what Free Disk and Continue gives.
   Where Free Disk and Continue would not fit, it is shown grayed with how
   much more room it needs. The same choice comes when the user ticks
   Efficiency mode on a paused full search and presses Continue (replacing
   today's "Carry On in Efficiency Mode?"), with Continue as It Was in
   place of Stop and the disk-full lines left out.
6. **The CLI.** At a full search's disk stop where the switch helps, the
   text names the switches to carry on with (`--slide-efficiency
   --slide-window-from-saved --slide-replace-saved`) and says that
   `--slide-efficiency` from the start, after deleting the saved search,
   adds the relaxed puzzle; `--json` adds them, as it does the offload
   folder's. The CLI's words follow the app's (`-h sliding`).

With `replaceSaved` off nothing changes: the same levels, states, names
and text (the regression suite and the window tests prove it).

## Rules for every stage

1. Work in the worktree `/Users/colin/git/shapelogic/feature_slide-switch`
   (branch `feature/slide-switch`), never in the main checkout
   (`/Users/colin/git/shapelogic/shapelogic`): the user's app runs from it,
   and saving under `web/src/renderer` reloads its open window. Never read
   or write outside `/Users/colin/git/shapelogic/` and the agent's own
   scratchpad.
2. American English; "the user" in repo files; the engine's changes ready
   as their own commit before the front end's; api/README.md "Adding a
   method" for API changes; ARCHITECTURE.md edited in place.
3. Tests are the sliding ones only: `build/dev/tests/sl_tests` with
   `"[sliding]~[slow]~[.],[window]~[slow]~[.],[cells]~[slow]~[.],[offload]~[slow]~[.],[parts]~[slow]~[.],[relaxed]~[slow]~[.]"`
   in 8 shards (`--order rand --rng-seed 1`, about 50 to 80 s), the
   sliding `[slow]` cases a stage touches, ASan and TSan on the new cases,
   `ctest --preset dev -R "^(contract|cli|api-docs)"`, `just regress --tier
   sliding`, `just check-names`, `just check` on the changed C++ files,
   `just app-check`, `just app-test`, the e2e specs a stage touches. Never
   `just gate`, `test-all`, all of `test-asan`, or the whole e2e suite.
   Tell the user each run's expected time first (docs/TEST-SUITES.md).
4. CLI runs set `SHAPELOGIC_SLIDE_DIR` to a scratch folder; the user's
   saved searches and cache folder are never touched.
5. Each stage ends ready to commit, with the message given: no commit
   until the user asks (CLAUDE.md).

## Who runs each stage

| Stage | Model | Reasoning | Why |
|---|---|---|---|
| 1 | Fable 5.2 | xhigh | The one stage that deletes the user's data: the order of the steps, the resume of a half-made switch and the file-system edge cases (hard links, the offload folder, a stop partway) must be right. |
| Review of stage 1 | a fresh agent, `/code-review high` | high | Not the agent that wrote it, given the diff and not its conclusions. The findings go to the user; fixes are a new Fable 5.2 agent at xhigh. |
| 2 | Opus 5.5 | high | Plumbing along the paths the offload plan's stage 2 laid; it takes stage 1's room sums, never sums of its own. |
| 3 | Opus 5.5 | high | Many touch points of standard UI work; the Cache Manager's marked `.making` is a guard against data loss and needs care. |
| 4 | Opus 5.5 | medium | Runs in the right order and their write-up in the repo's style, one solve at a time, nothing beside the runs. |

## Status

- [x] Stage 0: this plan
- [ ] Stage 1: the replacing switch (core, CLI) — Fable 5.2, xhigh
- [ ] Review of stage 1 — a fresh agent, `/code-review high`
- [ ] Stage 2: the disk stop tells the switch; the API (core, engine, API, CLI) — Opus 5.5, high
- [ ] Stage 3: the offers in the app (front end) — Opus 5.5, high
- [ ] Stage 4: measured on Board 1, the decision record, the guide — Opus 5.5, medium

## Running the plan: the coordinator

The plan is run by a coordinator session (Sonnet 5.5 is enough) that does
no stage's work itself: it starts one agent per stage with the model and
reasoning of "Who runs each stage", checks what comes back, and reports
to the user. A subagent knows only its brief, so the briefs below are
sent as they are, with only the `<...>` filled in.

### Before stage 1 (the coordinator itself)

1. Read this whole plan.
2. `git -C /Users/colin/git/shapelogic/shapelogic status --short`. This
   plan and the Choose Search Type work (`web/src/renderer/solver/
   search-type.ts`, `run-questions.ts`, `workspace.ts`) must be committed
   on main, or the worktree starts without them. If any of them shows as
   changed or untracked, stop and ask the user to commit them (never
   commit yourself).
3. If `/Users/colin/git/shapelogic/feature_slide-switch` is not there:
   `git -C /Users/colin/git/shapelogic/shapelogic worktree add
   /Users/colin/git/shapelogic/feature_slide-switch -b feature/slide-switch`.
4. Tell the user which stage starts, its model and reasoning, and that
   the stage's agent will tell the expected time of each run.

### Rules for the coordinator

- Start every agent with the Agent tool, `subagent_type:
  "general-purpose"`, and the `model` and `effort` of the stage's row
  ("fable" and "xhigh" for stage 1 and its fixes, "opus" and "high" for
  stages 2 and 3 and the review, "opus" and "medium" for stage 4). Never
  `subagent_type: "fork"`: a fork runs on the coordinator's own model,
  whatever is asked. No `isolation`: the agents share the one worktree.
- The prompt is the shared preamble below, then the stage's brief.
- One agent at a time. It runs in the background and a notification
  comes when it ends: wait for it, never poll, never do its work, and run
  nothing beside it (the timings need a quiet machine).
- When it ends, check before believing the report:
  - `git -C /Users/colin/git/shapelogic/feature_slide-switch status
    --short` and `diff --stat`: the files the stage's **Work** names are
    there, and nothing outside it;
  - the report names each run of the stage's **Tests** with its result
    and time, and says what was not run and why;
  - this plan's Status has the stage ticked and a "Done (date)" paragraph.
  If something is missing or failed, send the same agent a message
  (SendMessage, its name) saying what; after two tries, stop and tell the
  user.
- Stop after every stage and after the review, and report to the user:
  what was built, the runs with their times, what was left unrun and why,
  doubts the agent raised, and the commit message. Go on only when the
  user says so. Never commit, merge or push.
- The review agent gets the review brief and nothing of stage 1's report
  or its agent's words: a reviewer told the writer's conclusions tends to
  find them. Give its findings to the user as they came, numbered, and
  ask which to fix. The fixes go to a new agent (the fix brief), never to
  the reviewer or the stage 1 agent.

### The shared preamble (first in every prompt)

```
You are running <stage name> of the plan docs/SLIDE-SWITCH-PLAN.md, in the
git worktree /Users/colin/git/shapelogic/feature_slide-switch (branch
feature/slide-switch). Use absolute paths into the worktree for every
command and file.

Read first: AGENTS.md and CLAUDE.md in the worktree; the plan's Context,
"What is built", "Rules for every stage" and your stage; the sections of
docs/ARCHITECTURE.md for the modules you change; decisions
docs/decisions/0049-sliding-efficiency-mode.md and 0050-slide-offload-
folder.md; for stages 2 and 3 also docs/SLIDE-OFFLOAD-EFFICIENCY-PLAN.md,
whose stages 2 and 3 built the disk stop and the offer this one extends.

Rules:
- Never commit, amend, rebase, switch branches or push. Leave the work in
  the worktree; put the stage's commit message in your report.
- Work only in the worktree. Never read or write outside
  /Users/colin/git/shapelogic/ and your scratchpad. Never touch the main
  checkout /Users/colin/git/shapelogic/shapelogic, the user's cache
  folder or saved searches. Every CLI or engine run sets
  SHAPELOGIC_SLIDE_DIR to a scratch folder of its own.
- Run only the tests the plan's rule 3 allows and your stage names; never
  just gate, just test-all, all of just test-asan, or just app-e2e. Before
  each run, find its expected time in docs/TEST-SUITES.md and say it; a
  run far from it is looked into, and the file updated.
- Timings: one run at a time, nothing else running beside it.
- just check stays clean on the C++ files you change; a suppression has
  its reason on the line above (// NOLINTNEXTLINE(check): reason).
- American English; "the user", never a person's name, in repo files.
- Code and design decisions are yours. If the stage turns out much bigger
  than the plan says, or needs a change the plan does not name, stop and
  say so in your report instead of going on.
- When done: tick your stage in the plan's Status and write its
  "Done (<date>): ..." paragraph as the earlier stages of
  docs/SLIDE-OFFLOAD-EFFICIENCY-PLAN.md do (what was built, the tests,
  each run with its result and time, what was not tested and why). Add an
  ARCHITECTURE.md map line for each file added.

Your final message is all the coordinator reads. Give: the files changed;
each test run with its result and time; what was not run and why; what
you are unsure of; the commit message.
```

### Stage 1's brief (Fable 5.2, xhigh)

```
Stage: "Stage 1: the replacing switch" (core, CLI). Build what the plan's
"What is built" items 1 to 3 and Stage 1's Work say, and its Tests.

First, in the worktree: just build dev, then just build release (they
start empty). This stage is the one that deletes the user's data: before
writing the code, write down for yourself the order of the steps and,
for a stop or crash after each one, which search Continue finds and how
it carries on; the tests must cover each of those points. Show each new
test failing without the change where practical, and say which.
```

### The review's brief (Opus 5.5, high)

```
Stage: "Review of stage 1". You did not write stage 1 and are given
nothing of how it went: judge the code alone. Make no edits.

The changes are the worktree's uncommitted ones (git -C
/Users/colin/git/shapelogic/feature_slide-switch diff HEAD, and the
untracked files git status lists), or, if the user has committed them,
the commit "Sliding switch 1: ..." on feature/slide-switch. Run the
code-review skill with the arguments "high
/Users/colin/git/shapelogic/feature_slide-switch"; if it cannot take
that target, review the diff yourself. Either way, go through the list
in the plan's "Review of stage 1" ("What it looks at first") item by
item, and say for each what you checked.

You may run the stage's tests (the plan's rule 3), but do not change a
file. Your final message: the findings, most severe first, each with the
file and line, what goes wrong and in what case, and how sure you are;
then the items of the list you found nothing in.
```

### The fix brief (Fable 5.2, xhigh; only if the user wants fixes)

```
Stage: "fixes from the review of stage 1". Fix these findings, which the
user chose: <the findings, as the review gave them, numbered>. Leave the
others alone. Each fix gets a test that fails without it where
practical. Then run stage 1's Tests again, and add to stage 1's Done
paragraph a line "Review fixes (<date>): ..." with what changed and the
runs. Commit message: "Sliding switch 1: fixes from the review".
```

### Stage 2's brief (Opus 5.5, high)

```
Stage: "Stage 2: the disk stop tells the switch; the API" (core, engine,
API, CLI). Build what the plan's "What is built" items 5 (the engine's
part: SlideDiskStop's and resumeAdvice's new fields) and 6 say, and
Stage 2's Work and Tests. The room numbers come from stage 1's room
check: call it, never sum them again. Follow api/README.md "Adding a
method" for the API, run python3 api/gen_api_md.py, and just app-gen
(the front end's generated file; nothing else of web/ changes here).
```

### Stage 3's brief (Opus 5.5, high)

```
Stage: "Stage 3: the offers in the app" (front end). Build what the
plan's "What is built" items 4 and 5 say for the app, and Stage 3's Work
and Tests. Read the web section of docs/ARCHITECTURE.md and decisions
0012 and 0013 first.

Setup in the worktree, once: just app-install. If Electron then fails to
start (dyld: "Electron Framework" not loaded), delete
web/node_modules/electron/dist and web/node_modules/electron/path.txt and
run node web/node_modules/electron/install.js outside the sandbox. Build
with npm run build in web/ before the e2e specs. Run only the e2e spec
files the stage touches (sliding.e2e.ts, cache.e2e.ts), never all of
them. After a change to what the engine sends, npm run record in web/.
```

### Stage 4's brief (Opus 5.5, medium)

```
Stage: "Stage 4: measured on Board 1, the decision record, the guide".
Do Stage 4's Work. Copy "tmp/Abe.1 to 8 Heart.xmpuzzle" from the main
checkout into the worktree's tmp/ (git-ignored) and use only that copy;
Board 1 is its Problem 1. Use the worktree's release CLI
(build/release/cli/shapelogic_cli, rebuilt with just build release), as
docs/SLIDE-EFFICIENCY-PLAN.md's runs did: -d -q --solver sliding -o 0
--nested-slides --optimized-paths, --slide-max-depth to stop, a disk
limit the full search stops on, each run's own SHAPELOGIC_SLIDE_DIR, one
run at a time, each under about 20 minutes. Measure the disk with du
every 5 s. Logs go in the worktree's tmp/slide-switch/.

The decision record takes the next free number in docs/decisions/ (0053
when this plan was written; check). Write it as decision 0049 is written:
Status with the files, Context, Decision, Measurements (a table), and
Consequences. Then ARCHITECTURE.md, the guide pages the plan names,
TEST-SUITES.md where times changed, and just site-build.
```

## Stage 0: this plan

**Commit message.** `Plan: switching a full search to Efficiency mode to free its disk`

Done (2026-12-02): this file.

## Stage 1: the replacing switch

**Work.**
- `sliding_search.h`: `SlidingOptions::replaceSaved` and the matching
  `SlideSettings` field, read only with `windowFromSaved`; not part of
  `slideNaming`.
- `slide_store.h`, `slide_saved.cpp`: `convertToWindow` with a replace
  mode in the order above (moves, then the full folder and its offload
  folder deleted, then the rewrites one at a time with each source deleted
  after); the `from-full` mark; `resumeConversion` from a marked
  `.making`; `sharedFileBytes` unchanged.
- `slide_level_search.h`: `windowFromSaved` and `windowFromUnranked` pass
  the mode through; with it the room check counts the freed bytes (the
  full folder less the moved levels) and the next level's need
  (`partsFor`'s need in the most parts), and refuses with the room it
  lacks; a marked `.making` is taken up before a full search's folder.
- `solve_session_sliding.cpp`: with `replaceSaved`, `resumeRefusal` no
  longer offers the full search back once it is gone; `pendingSavedAs`
  answers `window` for a marked `.making`; the note of a refused switch
  says nothing was deleted.
- CLI: `--slide-replace-saved` (needs `--slide-window-from-saved`); `-h
  sliding`.

**Tests** (`test_sliding_saved.cpp`, `[window]`): a replacing switch, with
ranked keys and with links, makes the same window, meeting and path as
today's switch, level for level, and leaves no file of the full search,
in its folder or its offload folder; on a disk budget the full search stops
on, today's switch is refused and the replacing one goes on; a budget too
small even with the freed bytes refuses with nothing deleted; a stop and a
simulated failure after each of steps 2 to 4 leave a marked `.making` that
Continue finishes, to the same path, and that Abort deletes; a refusal or
a stop at step 1 leaves the full search as it was. CLI options. Shown to
fail without the change where practical.

**Commit message.** `Sliding switch 1: Efficiency mode can replace the full search it is made from`

## Review of stage 1

**Who.** A fresh agent that did not write stage 1, with `/code-review
high` on stage 1's diff. It is given the diff and this plan's "What is
built" items 1 to 3, never the writer's report or conclusions. It asks
for findings only, no edits.

**What it looks at first.**
- The order of the steps: nothing deleted before the check of step 1
  passed, and at every point between two steps one search that Continue
  carries on (a full search as it was, or a marked `.making`).
- The room sums: the freed bytes not counted twice (hard links, levels
  moved into `.making`), the next level's need in the most parts it may
  take, and a refusal that leaves every file as it was.
- A stop, an abort, a full disk and a crash after each of steps 2 to 4,
  and a resume of a marked `.making` (with ranked keys and with links).
- The offload folder: the full search's levels there deleted with it, a
  window level read there, a folder not connected.
- That with `replaceSaved` off nothing changes (names, levels, text).
- The tests: each case fails without the change it covers.

**After.** The findings go to the user. Fixes, where the user wants them,
are a new Fable 5.2 agent at xhigh, then the stage's tests again and the
stage's report updated. Stage 2 starts once the findings are settled.

**Commit message** (only for fixes). `Sliding switch 1: fixes from the review`

## Stage 2: the disk stop tells the switch; the API

**Work.**
- `SlideDiskStop`: `switchHelps`, `switchFreesBytes`, `switchNeedBytes`,
  set at a full search's stop (from both ends, nested slides) by the same
  sums as stage 1's room check, and `relaxedApplies` (the board's
  `CellModel` holds the relaxed puzzle). The session sets `switchHelps`
  and `relaxedApplies` only where `efficiencyApplies` to the run's options
  with Efficiency mode on.
- `sliding.resumeAdvice`: the same two answers for a paused full search,
  for the choice at Continue (no disk stop then), and the move the search
  is at.
- `api/types.json`: `SlidingOptions.replaceSaved`, the new
  `SlideDiskStop` and `resumeAdvice` fields; `python3 api/gen_api_md.py`;
  contract calls.
- The note at the stop: where the mode applies but the switch would not
  fit, how much more room it needs.
- CLI: the switches to carry on with at such a stop, and `--json`'s
  `"efficiency"` entry beside `"offload"`.

**Tests.** The stop's switch numbers on a full search stopped by a budget,
with and without the mode applying; the session's status; contract
(`slideDiskStop` with the new fields, `replaceSaved` carried on); the CLI's
hint. If the tests' small boards stop only on margins (as the offload
plan's stage 2 found), say what was left to stage 4.

**Commit message.** `Engine: the disk stop tells whether Efficiency mode would free enough (switchHelps, replaceSaved)`

## Stage 3: the offers in the app

**Work.** `just app-gen`; `run-questions.ts`: at a disk stop of a full
search where the mode applies, "Cache Disk Full" offers Free Disk and
Continue (default where `switchHelps`, else grayed with the room it
lacks), Start Over in Efficiency Mode (where `relaxedApplies`), Keep Going
(Slower) (where `offload`), and Stop. The text in a module of its own
beside `offload-offer.ts`. Free Disk and Continue continues with
`windowFromSaved` and `replaceSaved`, the box left as it is; Start Over
ticks the box (stored with the problem), aborts and solves. The same
choice replaces `askEfficiency` at Continue, from `resumeAdvice`.
`continueMode` and its flash, the status line, the Details line and the
Performance Analysis say "newest moves only (from move N)" for a switched
search, never Efficiency mode. The box's tooltip says it is for a new
Solve. `cache-files.ts`: a marked `.making` is the problem's search
(listed with it, deleted with it), not a leftover. The fake engine's
sessions recorded again.

**Tests.** Unit: the dialog's text and choices by the stop's fields (each
of the four shown or not), what each choice sends, the choice at
Continue, the "newest moves only" words, the cache manager's marked
folder. The e2e specs the change touches (`sliding.e2e.ts`,
`cache.e2e.ts`).

**Commit message.** `Sliding switch 3: the disk-full dialog offers Free Disk and Continue, or Start Over in Efficiency Mode`

## Stage 4: measured on Board 1, the decision record, the guide

**Work.** Board 1 of "1 to 8 Heart" (a scratch copy), nested slides,
optimized paths, a local disk limit the full search stops on, runs under
about 20 minutes each, one at a time: the full search to its stop; the
replacing switch (its time, the disk at its peak and after); carried on to
a deeper limit; a search from the start with window and ranked keys
only, for the same levels; and Efficiency mode from the start to the
stop's depth, for the time Start Over's words promise (its time against
the full search's to the same move). Decision record 0053 (the next free number;
the offload plan's stage 4 still needs one of its own: its text says 0051,
which the challenge rules took). ARCHITECTURE.md; the guide
(puzzle-types/sliding.md, solver-tab.md, command-line.md);
TEST-SUITES.md when times change; `just site-build`.

**Commit message.** `Sliding switch 4: measured on Board 1, decision 0053, the guide`
