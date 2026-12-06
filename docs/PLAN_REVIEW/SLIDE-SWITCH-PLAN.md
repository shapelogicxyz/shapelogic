# Plan: the disk stop of a long sliding search, and what the user picks apart from how it is stored

## Context

Written on 2026-12-02, on main at 37d5f62, for the user's request: when a
sliding search that keeps every level runs out of disk, offer Efficiency
mode as the way on, and let the switch free the disk the old search holds.
**Rewritten on 2026-12-04** (stage 9 of docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md)
around that plan's "The direction after this plan": the model of the
search type apart from the storage, and its five answers, are this plan's
design now. The first version's stages (the replacing switch, the disk
stop's fields, the offers, the measurements) are reworked below; none of
it is built. This plan is on hold: it follows docs/SLIDE-RELAXED-SWITCH-
PLAN.md and that plan's stage 11, and starts once both are merged.

What is there when this plan starts (decisions 0049, 0050, 0053):
- Efficiency mode is a box in the Solver and a type in Choose Search Type
  (`search-type.ts`): optimized paths with a window of 3 levels, ranked
  keys, the relaxed puzzle where the board has one, levels made in parts
  as the disk needs, the path as two halves.
- A paused full search (both ends, nested slides, a grid) is carried on in
  the mode only when the user ticks the box and presses Continue ("Carry On
  in Efficiency Mode?", `run-questions.ts` `askEfficiency`, its words in
  `carry-text.ts`). Since decision 0053 that switch makes the mode's own
  search: on a board with the relaxed puzzle each end's newest e + 4 levels
  are written again relaxed (the window and a wall below it, the oldest a
  guard), on a board with ranked keys and no relaxed puzzle the window's
  levels in ranked keys, else hard links. The room it needs
  (`carryRoomFor`: the levels' bytes and twice the largest, against the
  search's own disk budget) is told before by `sliding.resumeAdvice`
  (`carryOn`, `carry`) and the CLI's `--slide-carry-check`.
- The full search is kept through the switch and deleted by the search
  made from it once that no longer needs it (each end has made a level
  since the switch, or the path through an early meeting is joined: stage
  6b of that plan). Abort during such a run, while the full search is
  there, throws away only the new search. On a nearly full disk the switch
  is refused for room: nothing is freed before it.
- The disk-full dialog ("Cache Disk Full", `offerOffload`) offers only the
  offload folder (decision 0050). The note at a full search's disk stop
  says to free disk or raise the Sliding disk space; it never names
  Efficiency mode.

So the switch is still offered least when it would help most: at the
disk stop, where it is refused for the room the full search holds.

What a switch frees (decision 0049, Board 1 at 180 moves): the full
search's folder is 191 GB, its level files and four visited sets; the
window about 5.3 times its newest level. On the user's Board 1 at 208
moves the full search is 913 GB and the switched search about 100 GB
(decision 0053's forecast).

## The model

Two things the user sees, kept apart (settled with the user on
2026-12-02):

- **The search type**: what is searched, chosen by the user, the only
  thing that can change the answer. Full Search; Optimized Paths; and,
  where the board has the relaxed puzzle, **Relaxed** (optimized paths
  with the relaxed puzzle). Decided here: Relaxed is a third button in
  Choose Search Type where the board has the relaxed puzzle, and a box
  "Relaxed puzzle" beside "Automatically use optimized paths" in the
  Search Options (grayed where the board has none), since it is the one
  layer of Efficiency mode that can cost moves.
- **The storage**: how the search is kept, never a type the user picks.
  Every level while it fits; levels made in parts when the disk is tight;
  then the offload folder where one is set; then, at the disk stop, Free
  Disk and Continue (newest moves only from there), with the relaxed
  puzzle as its second button where the board has it. Keeping only the
  newest moves from the first move stays an option in Settings ▸ Solver
  ("Keep only the newest moves from the first move", off by default), for
  a search known to be very long.

The Efficiency mode box goes: a problem saved with it on reads as Relaxed
(where the board has the relaxed puzzle, else Optimized Paths) with newest
moves only from the first move, so the same search is found and carried on
(the names do not change: `slideNaming` is the same options).

| Layer | What it changes | What it costs the answer |
|---|---|---|
| Optimized paths (type) | where pieces may stop | may be more moves than the full search's fewest; finding none proves nothing |
| Newest moves only, compact keys, parts, halves (storage) | how the same search is kept | nothing; but a start with no solution may never end, and the path is two more small searches |
| The relaxed puzzle (type) | which arrangements are searched | may be a few moves more than optimized paths' fewest; the note says how many at most |

## The five answers, and what the data decided

1. **Efficient disk is what a search does when its disk fills, not a
   search type.** Asked once at the disk stop, Free Disk and Continue the
   default, never done silently: it is one way, and it gives up ending
   with "no solution" on a start that has none, and the path at once. A
   setting "When the disk fills: ask / switch by itself" (default ask)
   serves the user who wants it hands-off. With stage 11's compact keys
   (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md) the switch of an optimized-paths
   search is links for the board's own window and one pass of division
   for the relaxed one; for a search in the old keys it writes the levels
   again (1 to 4 hours on the user's Board 1).
2. **The relaxed puzzle offered apart, at that switch and at a later
   Continue.** At the switch from a search that keeps every level: built
   (decision 0053). At a later Continue of a search already keeping only
   its newest moves: such a search keeps 3 levels an end (d, d - 1,
   d - 2), where the argument (C2) asks e + 3 and the guard one more.
   - The data: no first-level repeat in a level older than d - 2 in any
     run of the relaxed switch plan's stage 8 (6 Heart's three problems at
     15 pairs of cuts, both ends; Board 1 switched at 140 and carried on to
     160, and the stop and Continue of it), on the 1,773 generated boards
     of the oracle's tests, or on audit A's boards with 1 or 2 empty
     cells (about 1,000). On boards with 3 or more empty cells and a block
     of more than one cell, audit A found R3 broken on 91 of 285 boards and
     3 first-level repeats at d - 3.
   - Decided: the later relaxed switch is offered with the window's 3
     levels as its wall, and no guard, where the board has 1 or 2 empty
     cells (6 Heart, 8 Heart). Where it has 3 or more, the data does not
     decide, and the safe default holds: not offered (Continue says why,
     and Abort and Solve in Relaxed is the way). A wall too thin is slow,
     never wrong (decision 0053), so a wrong offer costs time, not moves;
     but there would be no guard to say so, which is why it is held to the
     boards measured. Stage 5 builds it.
3. **Newest moves only for the searches Efficiency mode does not cover:**
   the full search with nested slides, yes (answer 4). Searches without
   nested slides, no: their thinning leaves the older levels less than the
   newest one, so a window would buy about one move. Searches that cannot
   go from both ends cannot have it.
4. **The full search with nested slides offered its switch at the disk
   stop**, with a window of 4: the oldest level's count watches the
   window's safety as the search goes, which suits the search whose point
   is to be exact. Its words: it keeps the fewest moves and finds the path
   after the ends meet, and it can no longer prove there is no solution.
   - The data (the relaxed switch plan's stage 8, item 8): a full search
     (no optimized paths) with nested slides from both ends and a window of
     4, the edge count 0 at every level of every run: the fixtures
     `layers_blocks` (104 moves), `test_sliding_nested` (47),
     `carried_cells` (10), `relaxed_heart` (3), `shorter_path` and
     `caterpillar` (2), the moves the full search's on each;
     `swapped_eight` (no solution: the window search ended at 31 an end, as
     the full search says); `swapped_fifteen` to 60 moves; 6 Heart's three
     problems to 34 (17 an end, not met: their full search would meet near
     25 an end, beyond any time limit). Switched by links from a full
     search stopped at 60 (`layers_blocks`) and 24 (`test_sliding_nested`):
     the same meeting and moves, the edge 0.
   - Decided: measured safe on these boards, so it is offered. What the
     data does not cover (a full search to its meeting on a large board):
     the safe default is that the window of 4's edge count is told in the
     progress and the log at every level, and a count above 0 says so in
     the solve's note at its end ("a repeat reached the edge of the window:
     the moves found are right, but a start with no solution might not have
     ended"). Stage 4 builds it, at a low priority.
5. **Levels made in parts by themselves for every search when the disk is
   tight**: yes, the easiest gain. The same levels, the same name, decided
   level by level, only where the free disk is short, so only where the
   search would otherwise stop. Its price is time (a level in k parts takes
   about k times its expansion), so the status line says so ("Level 212 in
   3 parts: the disk is tight"). At the disk stop the order is: parts
   first, then the offload folder where one is set, then Free Disk and
   Continue. Stage 1 builds it.

## What is built

1. **Parts by themselves** (answer 5): every sliding search takes `parts`
   0 by default, as Efficiency mode does today (`partsFor`: the fewest
   passes, at most 8, whose need the disk has free), the search with
   every level kept too; a level that fits is made at once, so a search
   with room is the same run as before. `--slide-parts N` keeps a number.
   The progress tells the parts of the level under way and why
   (`SolveProgress.slideParts`), and the status line says so.
2. **Free Disk and Continue** (answer 1) at a full search's disk stop
   where newest moves only applies (both ends, nested slides): the switch
   decision 0053 built (relaxed, ranked or linked), with the room counted
   with what is freed, and one rule for the deletion:
   - Where the disk has room for the switch beside the full search, it is
     the switch as built: the full search kept until the new search has
     made a level at each end, then deleted by itself; Abort until then
     goes back to it.
   - Where it has not, Free Disk and Continue frees first what the switch
     never reads: the visited sets and every level file below those it
     takes (e + 4 an end for the relaxed switch, the window's 3 for the
     others), and their copies in an offload folder. On Board 1 at 208
     moves that is all but about 260 GB of 913. The levels it takes stay
     until the new search has made its first level at each end, as now,
     then go by themselves. The question says that there is no way back
     from then on. A guard refusal after that frees nothing more and
     carries the search on as the board's own (the ranked or linked
     window from the levels kept, which have the window's 3), with the
     note saying so.
   - The order, so that a crash, a stop or a full disk at any point leaves
     one search that Continue carries on: (1) checked, nothing changed:
     the state, every level it needs, the room with what is freed; (2) the
     full search's `state.bin` rewritten as a state that names only the
     levels it keeps and says it was cut (a new signature after
     `BTSLSV09`, listed in `tests/check-names.sh`), written and synced before
     anything is deleted, so that from then on it is a search that only
     this switch takes up (the Cache Manager lists it as the problem's,
     "being switched"); (3) the files it no longer names deleted; (4) the
     switch as decision 0053 has it, from that state; Continue from a cut
     state goes on at (3) or (4). Abort of a cut state throws it away
     (there is nothing to go back to).
   - The first version's `replaceSaved` (stage 1 of this plan as written
     on 2026-12-02: the window's files moved into `.making`, the full
     folder deleted, then the rewrite) is replaced by this order: it
     deleted the levels the wall needs and gave no guard a way out. If the
     `feature/slide-switch` worktree holds uncommitted work of it, it is
     read for its tests and file-system cases, not merged.
   - Where the board has the relaxed puzzle, the dialog's second button is
     the same switch as the relaxed puzzle: **Free Disk and Continue** keeps
     the type (Optimized Paths: the ranked or linked window), **Free Disk
     and Continue as Relaxed** changes it (the relaxed switch), with its
     words (a few moves more at most, the note says how many).
3. **The disk stop tells the switch** (`SlideDiskStop::switchHelps`,
   `switchFreesBytes`, `switchNeedBytes`, `relaxedApplies`), by the switch's
   own room function (`carryRoomFor`, given what is freed): never summed
   again. `sliding.resumeAdvice` the same for a paused search. The CLI's
   text at such a stop names the switches (`--slide-window-from-saved
   --slide-free-disk`, and `--slide-relaxed` for the second), and `--json`
   adds them beside `"offload"`.
4. **The model in the app**: Choose Search Type offers Full Search,
   Optimized Paths and Relaxed; the Search Options have the Relaxed puzzle
   box; Settings ▸ Solver has "Keep only the newest moves from the first
   move" and "When the disk fills: Ask / Switch by itself"; the Efficiency
   mode box and the "Carry On in Efficiency Mode?" question go (a paused
   full search is switched at its disk stop, or by Continue with the type
   changed to Relaxed: the same question as the disk stop's, without the
   disk lines). The Details line, the status line and the Performance
   Analysis call a switched search "newest moves only (from move N)", and
   "as the relaxed puzzle" where it is. "Start Over in Efficiency Mode" is
   not offered: a late switch costs little and bounds better (decision
   0053: Board 1 switched at 140 reached 160 in 3,278 s, against 3,336 s
   from the first move in the mode; H nearer the board's fewest the later
   the switch).
5. **The full search's switch** (answer 4): at the disk stop of a full
   search (no optimized paths) with nested slides from both ends, Free Disk
   and Continue with a window of 4 (links, `convertToWindow` as built), the
   edge count told at every level and in the note when above 0.
6. **The later relaxed switch** (answer 2): Continue with the type changed
   to Relaxed on a paused search that keeps only its newest moves (ranked,
   not relaxed), on a board with 1 or 2 empty cells: its 3 levels an end
   made relaxed (one pass of division in ranked keys, stage 11's
   `relaxedOf`), the window's 3 levels its wall, no guard, the first level
   looked up in all three for every arrangement (`wallLook` with no guard
   level). Elsewhere refused with why.

With none of the new options set nothing changes but item 1 (parts where
the disk is short, which changes no level, name or answer): the regression
suite and the window tests prove it.

## Rules for every stage

1. Work in a worktree of this plan's own,
   `/Users/colin/git/shapelogic/feature_slide-switch` (branch
   `feature/slide-switch`, made again from main once
   docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md and its stage 11 are merged; the
   branch as it is was made at 6bffdc7 and holds nothing of this
   version), never in the main checkout
   (`/Users/colin/git/shapelogic/shapelogic`): the user's app runs from
   it, and saving under `web/src/renderer` reloads its open window. Never
   read or write outside `/Users/colin/git/shapelogic/` and the agent's
   own scratchpad.
2. American English; "the user" in repo files; the engine's changes ready
   as their own commit before the front end's; api/README.md "Adding a
   method" for API changes; ARCHITECTURE.md edited in place.
3. Tests are the sliding ones only: `build/dev/tests/sl_tests` with
   `"[sliding]~[slow]~[.],[window]~[slow]~[.],[cells]~[slow]~[.],[offload]~[slow]~[.],[parts]~[slow]~[.],[relaxed]~[slow]~[.],[carry]~[slow]~[.]"`
   in 8 shards (`--order rand --rng-seed 1`, about 66 to 69 s), the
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
6. A saved search of an earlier version is found and carried on as it was
   (decision 0043); a paused problem without a uid stays paused through
   every short ending (decision 0044; docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md,
   "The one saved search to carry over").

## Who runs each stage

| Stage | Model | Reasoning | Why |
|---|---|---|---|
| 0b The worktree | Opus 5.5 | low | Git and a build; the care is the uncommitted work already there. |
| 1 Parts by themselves | Opus 5.5 | high | `partsFor` exists; the work is the default for every search, the progress and the proof that a search with room is the same run. |
| 2 Free Disk and Continue (core, CLI) | Fable 5.2 | xhigh | It deletes the user's data before the switch: the cut state, the order, a crash at every point, the guard's way out. |
| Review of stage 2 | a fresh agent, `/code-review high` | high | Not the writer, given the diff and not its conclusions. |
| 3 The disk stop tells it; the API | Opus 5.5 | high | Plumbing; the room comes from stage 2's function. |
| 4 The full search's switch, window of 4 | Opus 5.5 | high | Low priority; the switch exists, the offer, its count and its note are new. |
| 5 The later relaxed switch | Fable 5.2 | high | A wall of the window's 3 levels with no guard: the condition (1 or 2 empty cells) must be checked where the switch is chosen, and the levels compared with the oracle. |
| 6 The model in the app | Opus 5.5 | high | Many touch points of standard UI work: the types, the settings, the dialog's buttons, the old box read as the new options. |
| 7 Measured on Board 1, the decision record, the guide | Opus 5.5 | medium | Runs in the right order, one at a time, and their write-up. |

## Status

This plan follows docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md and that plan's stage
11 (optimized paths in compact keys), and starts when both are merged.

- [x] Stage 0: this plan (written 2026-12-02, rewritten 2026-12-04)
- [ ] Stage 0b: the worktree: the existing `feature_slide-switch`, or made again (rule 1)
- [ ] Stage 1: parts by themselves for every search (core, engine, API, CLI) — Opus 5.5, high
- [ ] Stage 2: Free Disk and Continue: the switch at the disk stop, with what it frees (core, CLI) — Fable 5.2, xhigh
- [ ] Review of stage 2 — a fresh agent, `/code-review high`
- [ ] Stage 3: the disk stop tells the switch; the API (core, engine, API, CLI) — Opus 5.5, high
- [ ] Stage 4: the full search's switch with a window of 4 (core, engine, CLI) — Opus 5.5, high
- [ ] Stage 5: the later relaxed switch from a search keeping its newest moves (core, CLI) — Fable 5.2, high
- [ ] Stage 6: the model in the app (front end) — Opus 5.5, high
- [ ] Stage 7: measured on Board 1, the decision record, the guide — Opus 5.5, medium

## Running the plan: the coordinator

The plan is run by a coordinator session that does no stage's work itself:
it starts one agent per stage with the model and reasoning of "Who runs
each stage", checks what comes back, and reports to the user, as
docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md's "Running the plan: the coordinator"
does (its rules hold here word for word, with this plan's worktree and
stages). Before stage 1 it reads this whole plan, checks that main has
docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md's stages to 11 and audit D merged, and
makes the worktree again (rule 1).

### The shared preamble (first in every prompt)

```
You are running <stage name> of the plan docs/PLAN_REVIEW/SLIDE-SWITCH-PLAN.md, in the
git worktree /Users/colin/git/shapelogic/feature_slide-switch (branch
feature/slide-switch). Use absolute paths into the worktree for every
command and file.

Read first: AGENTS.md and CLAUDE.md in the worktree; the plan's Context,
"The model", "The five answers", "What is built", "Rules for every stage"
and your stage; the sections of docs/ARCHITECTURE.md for the modules you
change; decisions 0049, 0050 and 0053 in docs/decisions/; for stages 2 and
5 also docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md's stages 3, 4 and 6b (the switch,
the wall and the deletion this plan builds on).

Rules:
- Never commit, amend, rebase, switch branches or push. Leave the work in
  the worktree; put the stage's commit message in your report.
- Work only in the worktree. Never read or write outside
  /Users/colin/git/shapelogic/ and your scratchpad. Never touch the main
  checkout, the user's cache folder or saved searches. Every CLI or engine
  run sets SHAPELOGIC_SLIDE_DIR to a scratch folder of its own.
- Run only the tests the plan's rule 3 allows and your stage names. Before
  each run, find its expected time in docs/TEST-SUITES.md and say it; a
  run far from it is looked into, and the file updated.
- Timings: one run at a time, nothing else running beside it.
- just check stays clean on the C++ files you change.
- American English; "the user", never a person's name, in repo files.
- Code and design decisions are yours. If the stage turns out much bigger
  than the plan says, or needs a change the plan does not name, stop and
  say so in your report instead of going on.
- When done: tick your stage in the plan's Status and write its
  "Done (<date>): ..." paragraph (what was built, the tests, each run with
  its result and time, what was not tested and why). Add an
  ARCHITECTURE.md map line for each file added.

Your final message is all the coordinator reads. Give: the files changed;
each test run with its result and time; what was not run and why; what
you are unsure of; the commit message.
```

Each stage's brief is "Stage: <its heading>. Build what its Work says,
and its Tests." with what the stage's section adds. The review's brief is
docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md's audit brief with this plan's "Review
of stage 2" list.

## Stage 0: this plan

**Commit message.** `Plan: switching a full search to Efficiency mode to free its disk`

Done (2026-12-02): this file. Rewritten (2026-12-04, by
docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md's stage 9): around the model and the five
answers, with what that plan's stage 8 and audit A decided for answers 2
and 4; the stages reworked.

## Stage 0b: the worktree

**Work.**
- Use the existing worktree `/Users/colin/git/shapelogic/feature_slide-switch`
  (branch `feature/slide-switch`). It was made at 6bffdc7 and holds,
  uncommitted, a build of this plan's first version (2026-12-02; its
  `docs/SLIDE-SWITCH-PLAN.md` is that older text, edited), none of this
  version. Before stage 1 it is brought to main's head as rule 1 says;
  what of the uncommitted work is kept is the user's call, and nothing of
  it is thrown away unasked.
- If the worktree is gone, make it again from main:
  `git -C /Users/colin/git/shapelogic/shapelogic worktree add /Users/colin/git/shapelogic/feature_slide-switch -b feature/slide-switch main`
  (if the branch is still there, `worktree add` it without `-b`, then
  bring it to main as above).
- Build there: `just build` (dev), `just build release`, `just app-install`.
- From here on every stage works only in that worktree, never in the main
  checkout. This plan stays in the worktree's `docs/PLAN_REVIEW/`, where
  the stages keep its Status, until it is finished and moves to
  `docs/PLAN_FINISHED/`.

## Stage 1: parts by themselves for every search

**Work.**
- `sliding_search.{h,cpp}`: `SlideSettings::parts` 0 by default for every
  sliding search (`slideSettingsFor`); `--slide-parts N` keeps a number.
  No part of a name (as today).
- `slide_level_search.h`: `partsFor` for a search that keeps every level
  (its need counts the visited sets' merge, `nextLevelNeed`); the level's
  parts and the reason told (`SlidePartsProgress`).
- API: `SolveProgress.slideParts` (the level, its parts, the free disk it
  had); `python3 api/gen_api_md.py`; contract.
- CLI: the trace's parts line; `-h sliding`.

**Tests.** A full search on a disk budget that would stop it today goes on
in parts and makes the same levels and path (level files compared), with
and without an offload folder; a search with room makes the same files as
with `--slide-parts 1`; the progress. `just regress --tier sliding`
unchanged.

**Commit message.** `Sliding switch 1: every sliding search makes a level in parts when the disk is tight`

## Stage 2: Free Disk and Continue: the switch at the disk stop, with what it frees

**Work.** "What is built" item 2.
- `slide_store.h`, `slide_saved.cpp`: the cut state (a new signature
  after `BTSLSV09`): the full search's state naming only the levels it
  keeps, marked cut; `planWindow` with what is freed; `convertToWindow`
  from a cut state.
- `slide_level_search.h`: `windowWrittenAgain` and the linked and ranked
  switches with `SlidingOptions::freeDisk` (CLI `--slide-free-disk`, with
  `--slide-window-from-saved`); the room by `carryRoomFor` given the freed
  bytes; a cut state taken up before a full one; the guard refusal's way
  on from a cut state (the board's own window).
- `solve_session_sliding.cpp`: Abort of a cut state throws it away;
  `resumeRefusal` and `pendingSavedAs` know it; the note.

**Tests** (`test_sliding_saved.cpp`, `[window][carry]`): on a budget the
full search stops on, the switch as built is refused and Free Disk goes on,
to the same levels, wall, meeting and path as the switch with room (and
the oracle's); a budget too small even so refuses with nothing deleted; a
stop, a kill and a failing disk after each step leave one search Continue
carries on; the guard refusal from a cut state goes on as the board's own
window; the offload folder's levels; a problem without a uid stays paused.

**Commit message.** `Sliding switch 2: Free Disk and Continue frees what the switch never reads, then switches`

## Review of stage 2

**Who.** A fresh agent that did not write stage 2, with `/code-review
high` on its diff, given "What is built" item 2 and never the writer's
report. Findings only.

**What it looks at first.**
- The order: nothing deleted before step 1's check passed and the cut
  state is synced; at every point one search Continue carries on.
- The room sums: the freed bytes not counted twice (hard links, offload
  copies), the rewrite's need, a refusal that leaves every file as it was.
- The guard's way out from a cut state; Abort of a cut state.
- That with `freeDisk` off nothing changes.
- The tests: each fails without the change it covers.

**Commit message** (only for fixes). `Sliding switch 2: fixes from the review`

## Stage 3: the disk stop tells the switch; the API

**Work.** "What is built" item 3: `SlideDiskStop`'s four fields by stage
2's room function; `sliding.resumeAdvice` the same; `api/types.json`
(`SlidingOptions.freeDisk`, the new fields); contract; the CLI's text and
`--json` at such a stop.

**Tests.** The stop's numbers on a full search stopped by a budget, with and
without the relaxed puzzle; the session's status; contract; the CLI's lines.

**Commit message.** `Engine: the disk stop tells whether Free Disk and Continue would let the search go on (switchHelps, freeDisk)`

## Stage 4: the full search's switch with a window of 4

**Work.** "What is built" item 5: the disk stop of a full search with
nested slides from both ends (no optimized paths) offers the switch with a
window of 4 (`switchHelps` there too); the edge count in the progress
(`SolveProgress.slideWindowEdge`) and the log; the note at the solve's end
when it was ever above 0.

**Tests.** The fixtures of the relaxed switch plan's stage 8 item 8 switched
by links at a full search's disk stop: the same moves, the edge 0; a board
where a window of 4 sees a repeat at its edge (`turningHeartBoard` with a
window of 3 does, decision 0053): the count told and the note.

**Commit message.** `Sliding switch 4: a full search's disk stop offers the switch with a window of 4`

## Stage 5: the later relaxed switch from a search keeping its newest moves

**Work.** "What is built" item 6: `windowFromRankedWindow` (or a branch of
stage 11's `windowFromRanked`): a paused ranked window search (not relaxed)
on a board with 1 or 2 empty cells, its 3 levels an end divided into the
relaxed puzzle's keys, the window's levels its wall with no guard, the
state `BTSLSV08` with the cuts; refused with why on 3 or more empty cells,
or a search in the old keys (written again, as decision 0053's switch, if
it proves worth it: say so).

**Tests.** Against the oracle (`checkSlideCarriedOn` with a wall of 3 and
no guard) on the generated boards with 1 and 2 empty cells, set for set to
the meeting; the refusal on 3; the meeting's words (H); stops and kills.

**Commit message.** `Sliding switch 5: a search keeping its newest moves carried on as the relaxed puzzle's`

## Stage 6: the model in the app

**Work.** "What is built" item 4, and the dialog's buttons of items 2 and 5
(`run-questions.ts`, the text in a module of its own beside
`offload-offer.ts` and `carry-text.ts`): "Cache Disk Full" offers parts'
note, Keep Going (Slower) where the offload folder helps, Free Disk and
Continue (default where `switchHelps`, else grayed with the room it lacks),
Free Disk and Continue as Relaxed where `relaxedApplies`, and Stop; the
setting "When the disk fills" switches by itself with the default button.
Choose Search Type's three types; the Relaxed puzzle box; Settings ▸
Solver's newest-moves option; the old Efficiency mode box read as the new
options (a problem saved with it). `cache-files.ts`: the cut state is the
problem's search, "being switched". The fake engine's sessions recorded
again.

**Tests.** Unit: the dialog's text and buttons by the stop's fields, what
each sends, the setting, the types, the old box read. The e2e specs the
change touches (`sliding.e2e.ts`, `cache.e2e.ts`).

**Commit message.** `Sliding switch 6: the search type apart from its storage; Free Disk and Continue at the disk stop`

## Stage 7: measured on Board 1, the decision record, the guide

**Work.** Board 1 of "1 to 8 Heart" (a scratch copy), nested slides,
optimized paths, a disk limit the full search stops on, runs under about
20 minutes each, one at a time: the full search to its stop; Free Disk and
Continue as Relaxed (its time, the disk at its peak and after); carried on
to a deeper limit; the same without the relaxed puzzle. The decision
record (the next free number in docs/decisions/: 0054 or later; the
offload plan's stage 4 still needs one of its own, its text saying 0051,
which the challenge rules took). ARCHITECTURE.md; the guide
(puzzle-types/sliding.md's "Which search to use", solver-tab.md,
command-line.md); TEST-SUITES.md when times change; `just site-build`.

**Commit message.** `Sliding switch 7: measured on Board 1, the decision record, the guide`
