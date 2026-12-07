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
- [x] Stage 0b: the worktree: made again as `/Users/colin/git/shapelogic/feature_slide-switch-2` (branch `feature/slide-switch-2`); the older `feature_slide-switch` is left as it is
- [x] Stage 1: parts by themselves for every search (core, engine, API, CLI) — Opus 5.5, high
- [x] Stage 2: Free Disk and Continue: the switch at the disk stop, with what it frees (core, CLI) — Fable 5.2, xhigh (ran on Opus 5.5, xhigh: Fable was not available)
- [x] Review of stage 2 — a fresh agent, `/code-review high` (no serious bug; its fixes ran on Opus 5.5, xhigh)
- [x] Stage 3: the disk stop tells the switch; the API (core, engine, API, CLI) — Opus 5.5, high
- [x] Stage 4: the full search's switch with a window of 4 (core, engine, CLI) — Opus 5.5, high
- [x] Stage 5: the later relaxed switch from a search keeping its newest moves (core, CLI) — Fable 5.2, high (ran on Opus 5.5, xhigh: Fable was not available)
- [x] Stage 6a: the search type apart from its storage, and every switch, in the API (core, engine, API) — Opus 5.5, high
- [x] Stage 6: the model in the app (front end; 6b, with two small engine additions) — Opus 5.5, high
- [x] Stage 7: measured on Board 1, the decision record, the guide — Opus 5.5, medium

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
You are running <stage name> of the plan docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, in the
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

Done (2026-12-05), in `/Users/colin/git/shapelogic/feature_slide-switch-2`
(branch `feature/slide-switch-2`; stage 0b made it again from main at
a3e1941, the older `feature_slide-switch` left as it was): `SlideSettings::
parts` is 0 by default, so every sliding search leaves its parts to the
disk (`slideSettingsFor` no longer sets it for Efficiency mode alone, and a
path's `HalfMode::Full` halves keep the whole's parts instead of 1); a
number asked for is kept. `partsFor` serves the search that keeps every
level: `nextLevelNeed` counts the merge into its visited sets
(`visitedMergeBytes`: the set the last merge makes and the level again),
which passes do not divide, and `noteWork` leaves that share undivided when
it measures a level made in parts; with no merge to come (a window search,
a search without nested slides) the need is what it was. `partsFor` asks
the system for the free space only when the space last seen, less what the
search's files took since (`freeDiskSeen`), is under twice what the level
made at once needs: on macOS that question is slow (it asks what can be
purged), and asking it before every level made the sliding shards three
times slower under load. A level the disk splits is told (`tellParts`): an
Info line in the log ("The goal end's level 13 is made in 3 parts: the
disk is tight (... free, and made at once it may need ...)"), and
`SlidePartsProgress` (`SlideSearch::partsTell`) while it is made, which the
session reads into `SolveProgress::slideParts` and the engine sends as
`SolveProgress.slideParts` (`{end, level, parts, freeBytes, needBytes}` or
null; api/types.json, docs/API.md, `api.generated.ts`, the demo's progress).
CLI: `--slide-parts` defaults to 0 (`slidePartsAsked` says it was given),
`-h sliding` says so, and `--progress` adds "[start level 212 in 3 parts:
the disk is tight, 1.2 GB free]" to its line, in the session's run
(`--save`) and the plain one. The guide's command-line page says the new
default (stage 7 does the rest of the guide). The app's Details line does
not tell the parts yet: that is front-end work, left to stage 6.

Tests: `test_sliding_saved.cpp`, "a search that keeps every level goes on
in parts where the disk would stop it" (`settledHeartBoard(284)`, levels
in files, one thread: on disks of 13 tenths down of what the search made at
once took at its most, each disk that stops the search made at once is
gone further on with parts left to the disk; on the largest it reaches its
end in parts with the same levels, arrangements visited and path, and with
an offload folder too; on the next it stops later, saved, its level files
key for key those of the search with room stopped as deep, under the same
name; each level split is told in the log and by `partsTell`, with its
free space under its need, and nothing told once it is made); "with room
parts left to the disk make the same files as every level at once" (the
level files byte for byte, nothing told). `test_slide_cells.cpp`: a Full
half has the whole's parts (0). `test_api_tables.cpp`: the new enum.
`test_engine.py`: `slideParts` null while paused (every event's progress
is checked against the schema). `test_cli.py`: `--slide-parts 1` makes the
default's levels with room, nothing said of parts, the help's default, and
`--slide-parts 0` and `1` refused on a brick puzzle.

Runs (another session's `shapelogic_cli` took about 9 cores during most of
them, load average 30 to 68, so the times are long; the old and new release
builds of `sl_tests` timed one after another on the shards came to 89 and
96 s against 95 and 96 s, so the change costs no time there):
- the sliding unit filter of rule 3 in 8 shards, dev: all passed (272
  cases), 223 s and again 134 s under that load (79 s in
  docs/TEST-SUITES.md; not updated, the cause being the load); a first run
  before `freeDiskSeen` was stopped after 4 minutes;
- the sliding `[slow]` cases of `[window]`, `[carry]`, `[offload]`,
  `[parts]`, `[relaxed]`, `[cells]`, one process: 17 passed, 578 s under the
  load (330 s in the file);
- `ctest --preset dev -R "^(contract|cli|api-docs)"`: 3 passed, 130 s
  (contract 54 s, cli 76 s);
- `build/dev/tests/sl_tests "[engine][api]"`: passed;
- `just regress --tier sliding`: 25 of 25 match, 0 differ, 138 s under the
  load (54 s in the file);
- `just check-names`: clean; `just check` on the 9 changed sources (with
  `sliding_search_64.cpp` for `slide_level_search.h`): clean, 371 s;
- `just app-gen`; `just app-check`: clean, 60 s; `just app-test`: 1033
  passed, 91 s (16 s and 50 s in the file, under the load);
- ASan (`just build asan`, 172 s, the worktree's first): the two new cases
  passed, 5 s.

Not run: TSan (the new cases run on one thread and are not `[parallel]`;
`SlidePartsProgress` is atomics written by the search and read by the
session, as `SlideCarryProgress` is); the e2e specs (no front-end change
but the demo's progress literal); a disk stop through the session or the
engine with the parts told (the session has no pretended disk: the level
search's `partsTell` is tested, the session's copy of it and the JSON by
reading).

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

Done (2026-12-06), in `/Users/colin/git/shapelogic/feature_slide-switch-2`
on stage 1 (both uncommitted), on Opus 5.5, xhigh (Fable was not
available). The cut state is `BTSLSV10` (`kStateMagicCut`, listed in
`tests/check-names.sh`): `BTSLSV01`'s layout up to the sides, then the
offload folders, and no visited sets. `SavedSearch::cutForSwitch` marks it,
and `LevelSearch::resume` refuses it, so only the switch carries it on.
`planWindow` says what a cut frees (`WindowPlan::cut`, `cutFiles`,
`cutBytes` on the search's disk, `cutAwayBytes` in the offload folder;
`cutFilesOf`). `cutForSwitch` (`cutStateOf`) writes the cut state, synced
and renamed into place, and then deletes the files it does not name. It
tells each step to `SlideSearch::onCutStep` (`SlideCutStep`: Checked,
Written, Deleting, Deleted) and can stop between two files.
`convertToWindow` takes a cut state as it takes a full one. In
`slide_level_search.h`, `freeDiskFirst` runs before `windowFromSaved`'s
switch: the relaxed one (`windowWrittenAgain`), the ranked one and the
linked one. With `SlideSettings::freeDisk` and not `keepSaved`, it first
checks, with nothing changed (`planWindow`, `switchRoomFor`). The switch
needs what it writes (`carryDiskNeed`; nothing where it links) plus the
first level after it (the reserve and 1 + 4/parts times the largest newest
level). The room is `switchCarryRoom`: `carryRoomFor` with the pretended
disk counted over the whole work folder (`workFolderBytes`), once beside
the saved search and once with the freed bytes. With room beside it,
nothing is cut. Without room even with the cut, the switch is refused with
nothing deleted (`diskHeldToFree` where more disk helps). Otherwise the
search is cut, then switched. A saved search already cut is taken up
whatever `freeDisk` says: the files its state does not name are deleted,
it is never cut again, and `cutFrom` is set at once. Where a cut search
and an uncut one are both saved for the switch, the cut one is taken first
(`cutFound` and `savedCutAt` in `tableSearch` and `tableCarry`). Where the
relaxed switch from a cut search cannot go on, `SlideSearch::boardWindowWhy`
is set and `searchTables` carries the search on as the board's own window
(the relaxed puzzle off, `windowFromSaved` on; `OptionFor` replaces
`RelaxedOff`). That happens when the cut kept too few levels for the wall
(`planWindow` refused) or when the guard of decision 0053 refuses
(`guardRefused`, by `sourceCut`). `pretendDiskBytes` moved from
`SlideSearch` into `SlideSettings`, and only `switchCarryRoom` reads it now,
so with `freeDisk` off nothing changes. The session: Abort throws a cut
search away (`keptFullSaved` leaves it out), `pendingSavedAs` says
`SlideSavedAs::Cut` (`savedCutFolder`), and `resumeRefusal` says that only
the switch carries it on. The note at the solve's end says what was deleted
(`slideCutNote_`), and the board's window where it was taken.
`slidingSummary` says it while paused. Until stage 3, the engine sends
`Cut` as "full". CLI: `--slide-free-disk` needs
`--slide-window-from-saved`, and is refused with `--slide-keep-saved` and on
other puzzles. A cut run prints "cut:" and "board window:" lines, and
`--json` gets `switchCut`. Also changed: the guide's command-line page (the
option), ARCHITECTURE.md (the maps and a rule) and docs/TEST-SUITES.md (the
shards' time).

Tests: `test_sliding_saved.cpp`, all `[window][carry]`. Each finds its
pretended disks by halving: the smallest disk the switch has room on beside
the saved search, and the smallest Free Disk goes on with. They differ by
exactly the bytes the cut frees, so freed bytes are counted once.
- "cuts the saved search where the switch has no room beside it, and goes
  on as the switch with room" (deep cell board, relaxed switch): from the
  first disk up, the switch as built; below it, down to the second, the cut
  (BTSLSV10 written before anything is deleted) and the same levels, wall,
  meeting and path as the switch with room, and the oracle's meeting; a
  byte smaller, refused with every file as it was; with the option off, the
  switch as built.
- "stopped or killed at each step" (ranked switch, three files deleted): a
  pause, an abort and a kill (the work folder copied as the step is told)
  at Checked, Written, each deletion and Deleted. Each leaves one search,
  which a plain run carries on to that switch's meeting. A run that would
  carry the cut search on without the switch is refused. A cut state
  damaged in its file is not read.
- "goes on as the board's own window": the guard's case (walked cell board
  4, thinWall 2) cut for the relaxed switch goes on in ranked keys to the
  meeting and path of that window made with room. So does the guard in a
  later run, a cut kept for the ranked window and asked for the relaxed
  puzzle, and one stopped once that window is made.
- "deletes the levels the switch never reads in the offload folder too".
- "cuts for the linked window too" (settled heart board 284, window 3):
  the window's files are linked to those the cut keeps, and the path is
  the one the switch with room makes.
- "a saved search cut for the switch is taken up before a full one": a cut
  search in the board's keys beside a full one in ranked keys. The cut one
  is carried on, to the meeting of the switch with room, and the ranked one
  is left byte for byte.
- "on a failing disk" (not on Windows: chmod): read-only at Checked,
  Written and a deletion, and a write failing in the first level after the
  switch. Each leaves one search that Continue carries on.
- "sliding session: a problem paused before uids stays paused through Free
  Disk and Continue": refused for room with nothing deleted, and the note
  says why; a run cut short at Written stays paused, told as Cut; the
  `resumeRefusal` words; Continue to the path with the cut note; Abort
  throws the cut search away.
- `test_cli.py`: the option's refusals and help, and a run with room
  (nothing cut, no "cut:" line, the folder left empty).

Runs (the machine fairly quiet, load average 4 to 9):
- the sliding unit filter of rule 3 in 8 shards, dev: all passed, 278
  cases in 90 s, then 280 in 94 s with the final code (79 s for 270 in
  docs/TEST-SUITES.md, now 94 s for 280: the 10 cases of stages 1 and 2,
  Free Disk's eight at 1 to 3.6 s each);
- the sliding `[slow]` cases of `[window]`, `[carry]`, `[offload]`,
  `[parts]`, `[relaxed]`, `[cells]`, one process: 17 passed, 329 s, and
  again with the final code: 17 passed, 330 s (330 s in the file);
- `ctest --preset dev -R "^(contract|cli|api-docs)"`: 3 passed, 62 s, and
  again 61 s with the final code (contract 25 s, cli 36 s);
- `just regress --tier sliding`: 25 of 25 match, 61 s (54 s in the file);
- `just check-names`: clean, 0.1 s;
- `just check` on the 8 changed sources (with `sliding_search_64.cpp` for
  `slide_level_search.h`): one finding, a search moved inside Catch2's
  `CHECK` (use after move), fixed; then clean, 135 s;
- ASan: the 6 first new cases passed, 26 s, and the 2 added after, 8 s;
  TSan: 24 s and 8 s, no reports.

Not tested:
- `just app-check` and `just app-test`: this stage changes nothing in
  `web/`, and the engine's `Cut` reaches no event without a cut through
  the session, which the engine cannot pretend a disk for.
- The CLI's "cut:" and "board window:" lines and `switchCut`: the CLI has
  no pretended disk, and a real cut needs a nearly full disk. The
  printing was read, not run.
- The room of the copying switch (`copySavedLevels`), where the writes are
  the levels' bytes, was not tried on a disk that needs the cut.
- The failing-disk case does not run on Windows.
- The Cache Manager's view of a cut search is left to stages 3 and 6.

Review fixes (2026-12-06), commit `Sliding switch 2: fixes from the
review`, on Opus 5.5, xhigh:
- A stop asked for as the relaxed switch from a cut search is refused
  (its guard, or levels the cut did not keep), before the board's own
  window is begun, now ends the run Stopped (`switchStopped`) with no
  error, no refusal and `boardWindowWhy` empty. Before, the run kept the
  guard's words that it was carried on as the board's own search.
  `boardWindowWhy` also stays only where that window was made or carried
  on (`convertedFrom` or `resumed`), not where a stop or a refusal came
  first, so the CLI's "board window:" line, `switchCut.boardWindow` and
  the session's note tell only a window that exists.
- `searchTables` also resets `wallRepeats` (and the counts of the refused
  level) before the board's own window. The relaxed guard's record no
  longer shows as "wall:" for a run that went on as the board's window.
- A search made from a cut search names it as its source whatever
  `keepSaved` says (`windowFromSaved`), keeps it named when taken up with
  `keepSaved` (`takeUpSource`), and deletes it (the meeting's `freeHeld`).
  There is nothing in a cut search to go back to, so `keepSaved` keeps
  none. So `sourceCut` knows in a later run where the search came from,
  and the guard goes on as the board's own window instead of advising
  `--slide-wall-extra`. The docs of `keepSaved` and `freeDisk`, and
  ARCHITECTURE.md's Free Disk rule (with the board's window told only once
  it exists), say so.
- `pendingSavedAs`'s doc says it is Cut where any pending start's search
  is cut.
- Stage 1's `test_cli.py` check of the `--slide-parts 1` run looks at that
  run's stderr (and still the default run's).
- The review's finding 4 (`sliding.resumeAdvice` tells a cut search as
  "full") is left to stage 3.

Tests: the guard case ("goes on as the board's own window") has three new
parts. Runs with `keepSaved` go on as the board's window where the guard
refuses in the later run. A stop at the guard's refusal ends Stopped,
with nothing told, the cut search alone left. A stop as the board's
window is begun ends the same way, and the next run goes on as the board's
window. Each part failed with its fix undone (built once without the three
fixes and once without the first two).

Runs (load average about 3):
- the sliding unit filter of rule 3 in 8 shards: 280 passed, 87 s (94 s in
  the file);
- `ctest --preset dev -R "^(contract|cli|api-docs)"`: 3 passed, 60 s;
- `just check` on `sliding_search.cpp`, `sliding_search_64.cpp` and
  `test_sliding_saved.cpp`: clean, 125 s;
- ASan and TSan on the guard case: passed, 9 s and 8 s, no reports.

Not rerun: the sliding `[slow]` cases. No slow case was changed, and the
fixes change only runs that meet a search cut for the switch, which no
slow case makes. `just regress --tier sliding` was not rerun for the same
reason.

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

Done (2026-12-06), in `/Users/colin/git/shapelogic/feature_slide-switch-2`
on stages 1 and 2 (all uncommitted), on Opus 5.5, high. The four fields
became one struct told twice: `SlideFreeDisk` (`helps`, `cuts`,
`freesBytes`, `needBytes`, `roomBytes`; the plan's switchHelps is
`freeDisk.helps`, its relaxedApplies `freeDiskRelaxed` being there), so the
front end has the room the switch lacks (`needBytes - roomBytes`) and
whether it deletes first. `planCarry` fills `SlideCarryPlan::freeDisk` with
the sums `freeDiskFirst` makes before it cuts (`switchRoomFor`, the same
writes and leftover; `cuts` also where the state is cut already), so
`slideCarryPlan`, `pendingCarryPlan` and `sliding.resumeAdvice` tell it.
`freeDiskOffers` (sliding_search.h) plans the two switches from a full
search's settings and its `diskReserve` and `copySavedLevels`: `freeDisk`,
a window of 3 in the search's own keys (ranked only where the search asks
for them: asked by name on a board without a cell model, ranked keys name
a window for which no saved search is found, so Efficiency mode's switch
finds nothing there); `freeDiskRelaxed`, Efficiency mode's switch (ranked,
relaxed) where its plan is `Relaxed`. `findSlidePath` calls it at a saved
disk stop (`SlideDiskStop::freeDisk`, `freeDiskRelaxed`), so the session's
`slideDiskStop()` and the CLI have them; a window search, one without
nested slides, a grid or both ends, tells neither. API: `SlidingOptions.
freeDisk` (with `windowFromSaved`), the `SlideFreeDisk` def,
`slideDiskStop.freeDisk` and `freeDiskRelaxed` (object or null),
`resumeAdvice`'s `carry.freeDisk`, and `savedAs` "cut" (stage 2's `Cut`
was sent as "full"); docs/API.md, `api.generated.ts`, and the front end's
`continueMode` takes "cut" as "window" (Continue in the mode from the saved
search, which is all a cut search allows) so the types check. CLI: at such
a stop, a line for each switch ("or let it go on keeping only its newest
moves from here ...: run the same command with --slide-window 3
--slide-window-from-saved --slide-free-disk; it ...", the relaxed one
adding `--slide-ranked --slide-relaxed`, or "would not help either" with
the room it lacks), `--json` `freeDisk` and `freeDiskRelaxed` with their
`switches`, and `--slide-carry-check` says it too (and `freeDisk` in its
JSON). `-h sliding` and the guide's command-line page say so.
ARCHITECTURE.md's maps and the Free Disk rule are edited in place.

Tests: `test_sliding_saved.cpp`, "the disk stop of a search that keeps
every level tells Free Disk and Continue" (`[slow]`, about 9 s: the
offers ask the disk's free space, which is slow on macOS): the deep cell
board's full search stopped by a small disk (`pretendDiskBytes`, found by
halving) tells both. On that disk and every other, the offers are
Continue's plan of that switch, and from the smallest disk it helps on
(a byte less: no room, the room a byte short) to the smallest it has room
beside on (a byte less: cut), the two apart by `freesBytes` exactly, the
switch itself (stage 2's `switchRoomOn`) is refused, cut and made as built
on those disks, for the linked window and the relaxed switch; the offers
write nothing. The settled heart board (no relaxed puzzle) tells only the
linked window, checked the same; a window search and one without nested
slides stopped for the disk tell neither. "sliding session: a solve paused
at a disk stop tells Free Disk and Continue": the session's
`slideDiskStop()` is `freeDiskOffers` of its saved search with the solve's
settings, and `pendingCarryPlan`'s `freeDisk` is the relaxed one; there the
relaxed switch lacks room even with the cut, and Continue with
`freeDisk` is refused, still paused, the search still `Full`; on a disk
larger by exactly the room it lacked it cuts and finishes with the path.
`test_engine.py`: the heart's stop tells both, `freeDiskRelaxed` equal to
`resumeAdvice`'s `carry.freeDisk`, neither with room on that budget; with
room `carry.freeDisk` helps beside; Continue with `freeDisk: true`; the
stop of a search without nested slides has both null. `test_cli.py`: the
carried cells board stopped by a disk budget tells both in `--json` (with
their switches) and in text, the carry check tells it, and the switches
told carry the search on to its 10 moves. `sliding.test.ts`: "cut".

Runs (load average 2 to 4, but where said):
- the sliding unit filter of rule 3 in 8 shards: 281 passed, 87 s (94 s in
  docs/TEST-SUITES.md);
- the sliding `[slow]` cases of `[window]`, `[carry]`, `[offload]`,
  `[parts]`, `[relaxed]`, `[cells]`, one process: 18 passed, 332 s (330 s);
- `ctest --preset dev -R "^(contract|cli|api-docs)"`: 3 passed, 59 s
  (contract 23 s, cli 36 s);
- `just regress --tier sliding`: 25 of 25 match, 107 s, and again 58 s
  (54 s in the file; the first beside a system process at 94% of a core,
  its user time 14 min against 8.6 min);
- `just check-names`: clean; `just check` on the 8 changed sources (with
  `sliding_search_64.cpp` for `slide_level_search.h`): clean, 132 s;
- `just app-gen`; `just app-check`: clean, 19 s; `just app-test`: 1033
  passed, 50 s;
- ASan and TSan on the two new cases: passed, 16 s and 15 s, no reports.

Not tested:
- savedAs "cut" through the engine: a cut needs a nearly full disk, and
  the engine has no pretended one; the name is one line of a switch, and
  the session's `pendingSavedAs` Cut is stage 2's test.
- A stop whose Free Disk and Continue has room in the CLI or the engine:
  the room counts the search's reserve (100 MB) against the budget, so a
  budget that stops these small boards gives the switch no room; the core
  and session tests cover the room on a pretended disk.
- The e2e specs (no UI change beyond the type).
- The app cannot ask for `freeDisk`'s switch (the board's own window) on
  a board with the relaxed puzzle: `efficiency` always sets the relaxed
  puzzle, and on a board without a cell model it sets ranked keys, for
  which no saved search is found. Stage 6 needs an option for it (a
  `relaxed` box, as "The model" says); the API's description says which
  options make each.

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

Done (2026-12-06), in `/Users/colin/git/shapelogic/feature_slide-switch-2`
on stages 1 to 3 (all uncommitted), on Opus 5.5, high. `freeDiskOffers` no
longer asks for a grid. For a full search (no optimized paths) with nested
slides from both ends it offers the switch that keeps the board's puzzle
with a window of 4 (`kSlideFullWindow`; `freeDiskWindow(grid)`: 3 on a
grid, 4 without), its levels linked to the saved search's files. It offers
no relaxed switch: the relaxed puzzle is a puzzle of optimized paths.
`SlideFreeDisk` has the switch's `window` (set by `planCarry`, so
`sliding.resumeAdvice`'s `carry.freeDisk` has it too). The edge count
(`windowEdgeRepeats`, which already existed and is saved in the state) is
now told while the search runs. A window of 4 or more (`kSlideEdgeWindow`)
tells it to `SlideSearch::windowEdgeTell` (`SlideWindowEdgeProgress`) as the
search is taken up and after every level. A half of the path tells nothing.
The session reads it into `SolveProgress::slideWindow` and
`slideWindowEdge`, and the engine sends `SolveProgress.slideWindowEdge`
(`{window, repeats}` or null). The log: the debug line of every level
already had the level's count. Now the first level in a run whose count is
above 0 also adds a Warning ("... reached the edge of the window of 4
levels (its oldest level): the moves found are right, but older repeats may
go unseen, so a start with no solution might not end."). The note at a
solve's end (a run that went through, the disk stop's included) adds "A
repeat reached the edge of the window of 4 levels the search keeps (N
one-way repeats found in its oldest level): the moves found are right, but
a start with no solution might not have ended." where any search's count
over the whole search is above 0. API: `SlideFreeDisk.window`,
`SolveProgress.slideWindowEdge`, and `slideDiskStop.freeDisk`'s
description; docs/API.md, `api.generated.ts`, the demo's progress, a unit
test's literal. CLI changes:
- The disk stop's switches name the offer's window (`--slide-window 4
  --slide-window-from-saved --slide-free-disk` for a full search). For the
  window of 4 its words add that the path is found once the ends meet, and
  that the line "edge:" tells a repeat at the window's edge.
- `--json`'s `freeDisk` has `window`.
- A search with a window of 4 or more prints "edge: N one-way repeats found
  in the oldest level of the window of 4 levels: ..." when its count is
  above 0, and `--json` has `"windowEdge":{"window":4,"repeats":N}` (0 or
  more).
- `-h sliding` and the guide's command-line page say so.

ARCHITECTURE.md's maps and the Free Disk rule are edited in place; no file
was added.

Tests:
- `test_sliding_saved.cpp`, "a full search's disk stop offers the switch
  with a window of 4" (`[slow]`, about 21 s: the disk's free space is asked
  often, which is slow on macOS). It runs on the fixtures of the relaxed
  switch plan's stage 8 item 8: `layers_blocks` (104 moves),
  `test_sliding_nested` (47), `carried_cells` (10), `relaxed_heart` (3),
  `shorter_path` (its first start that slides, 3), `caterpillar` (2).
  - On each, a window of 4 from the first move makes the full search's
    moves, with the edge 0 and told as 0.
  - On the three deep enough, the full search is stopped by a small disk,
    the stop nearest 3/5 of its moves being taken (46 of 104, 31 of 47, 9
    of 10). The stop offers the window of 4 and no relaxed switch, and the
    offer is Continue's plan of it (Linked). The switch by links with room
    goes on to the full search's moves, the edge 0, nothing in the log.
  - On `test_sliding_nested`, the offer is the switch's own room on every
    disk (stage 3's `offerIsTheSwitch`: refused, cut first, made beside).
  - Stage 3's case also checks that on a grid both offers keep a window of
    3.
- "a window of 4 that sees a repeat at its edge tells it" (0.5 s):
  `turningHeartBoard` (the board's own puzzle on its grid) with a window of
  4 counts one or more repeats, tells them to `windowEdgeTell`, and says so
  once in the log; a window of 3 tells nothing. Through a solve with a
  window of 4, the progress has `slideWindow` 4 and the count, and the note
  has the sentence. A solve with no window tells nothing, and one with a
  window of 4 on `test_sliding_nested` tells 0 and no note.
- `test_engine.py`: the heart's stop offers both with a window of 3;
  `slideWindowEdge` null while paused (and every progress against the
  schema).
- `test_cli.py`: `test_sliding_nested` stopped by `--slide-disk-gb
  0.00003` tells `freeDisk` with window 4, its switches, and no
  `freeDiskRelaxed`, in JSON and in text. Those switches carry it on to 47
  moves with `windowEdge` 0 and the folder left empty. A window of 4 prints
  no "edge:" line, and the help says "edge:".

Runs (load average about 2, but where said):
- the sliding unit filter of rule 3 in 8 shards: 282 passed, 86 s (94 s in
  docs/TEST-SUITES.md);
- the sliding `[slow]` cases of `[window]`, `[carry]`, `[offload]`,
  `[parts]`, `[relaxed]`, `[cells]`, one process: 19 passed, 355 s (332 s
  and the new case's 21.5 s; the file now says 355 s for 19);
- `ctest --preset dev -R "^(contract|cli|api-docs)"`: 3 passed, 61 s
  (contract 23 s, cli 38 s);
- `just regress --tier sliding`: 25 of 25 match, 109 s, and again 63 s (54
  s in the file). The first ran with a load average near 15 from another
  process: its user time was 14.5 min against 9.6 min the second time;
- `just check-names`: clean; `just check` on the 7 changed sources (with
  `sliding_search_64.cpp` for `slide_level_search.h`): clean, 132 s;
- `python3 api/gen_api_md.py`, `just app-gen`; `just app-check`: clean, 19
  s; `just app-test`: 1033 passed, 51 s;
- ASan and TSan on the two new cases: passed, 34 s and 35 s, no reports.

Not tested:
- `slideWindowEdge` other than null through the engine, and the engine's
  switch with a window of 4. The API has no option that asks for a window
  of 4 (`efficiency` plays no part without a grid, and `windowFromSaved` is
  ignored without it), and the session refuses to carry a full search on
  with a window it was not saved with (`resumeRefusal`). The session test
  sets the core's `SlidingOptions::window`. So the engine now offers
  `freeDisk` at the disk stop of every full search with nested slides,
  which the app cannot take yet. Stage 6 needs a way to ask for it: for
  instance `windowFromSaved` and `freeDisk` without `efficiency` making the
  switch with `freeDiskWindow(searchGrid)`, with `resumeRefusal` and
  `carrySource` taking it as they take Efficiency mode's switch.
  `SlideFreeDisk.window` and `freeDiskWindow` are there for it.
- The CLI's "edge:" line with a count above 0: no fixture file has a repeat
  at the edge (`turningHeartBoard` is made in the tests). The line was read,
  and the session's note and the level search's count and log were tested.
- A cut (Free Disk and Continue with too little room beside) of a full
  search for the window of 4, run to its path: `offerIsTheSwitch` makes the
  cut on `test_sliding_nested` and stops it at once. Stage 2's cases run the
  cut to the path on grids, by the same code.
- 6 Heart and `swapped_fifteen` (long), and a full search to its meeting on
  a large board: as answer 4 says, that is what the count and the note are
  for.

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

Done (2026-12-06), in `/Users/colin/git/shapelogic/feature_slide-switch-2`
on stages 1 to 4 (all uncommitted), on Opus 5.5, xhigh (Fable was not
available). What was built:
- `SlideSettings::relaxedFromWindow` (CLI `--slide-relaxed-from-window`,
  with `--slide-window-from-saved` or `--slide-carry-check`, and
  `--slide-relaxed` or `--slide-efficiency`; no part of a search's name).
  With it, where the relaxed puzzle's search with the window is not saved,
  the board's own search of the start with the same window, named without
  the relaxed puzzle, is carried on as the relaxed puzzle's: in ranked keys
  (`rankedWindowSaved`) or in the keys of before (`boardWindowSaved`). It
  comes before a saved search that keeps every level (that one is less
  deep: the window was made from it, or begun beside it). Without the
  setting, stage 3's decision 2 holds: the window search is carried on as
  it is. On a board without the relaxed puzzle the setting plays no part
  (`relaxedFromWindowFound`, in `searchTables` and `slideCarryPlan`).
- `windowFromWindow`: each end's window levels are written again in the
  relaxed puzzle's keys. From ranked keys that is one pass (`relaxedLevel`).
  From the keys of before they are sorted again, as decision 0053's switch
  does (`recodeLevel`). The Work's "if it proves worth it": it does. Three
  levels an end are a small part of a search that ran for days, the code
  is the switch's own, and the oracle's tests pass in both keys.
  `planWindow` and `convertToWindow` take `fromWindow`: every window level
  is taken (the wall levels are the window), with no wall below, no cut
  plan, and the window's edge count carried on. A search with no window, a
  met one or a cut one is refused. The state is `BTSLSV08`, each end's cut
  its depth. `wallLook` is unchanged: for the window of 3 the first level
  is looked up in the window's levels alone, with no guard.
- The condition is checked where the switch is chosen, before anything of
  the saved search is read (`relaxedFromWindowWhy`, in `windowFromWindow`
  and `planCarry`). On more than `kSlideRelaxedFromWindowCells` (2) empty
  cells the run is refused with why ("... where it can come back to E+3,
  and on a board of more than 2 empty cells the levels a search with a
  window keeps have not been found to be enough. It is kept as it is:
  carry it on as it is, or solve the relaxed puzzle from the first
  move."), nothing written.
- Deletion as after any switch. `SavedSource::window` is the source's
  window, in two new records of the state (markers 3 and 4, the window
  after the depths). `freeSavedSource` and `savedSourceThere` ask for the
  same window, so a window search with another window, a met one or one
  carried on since is kept, with why. The log line, `SlideFreed::window`
  and the CLI's `freed:` say "which kept only its newest 3 levels at each
  end". `guardRefused` has words for a window source (a guard exists only
  for a window larger than the levels a first level can come back to).
  `tableCarry` reads `madeFrom` from the relaxed search's state.
- `SlideSearch::convertedWindow` and `SlideCarryPlan::window`. CLI: the
  option, its refusals and help; the carried line adds ", which kept only
  its newest 3 levels at each end"; the carry check's line says the same
  (with `--json`, `window`); the run's JSON has `fromWindow`.
- command-line.md (a row and a section), ARCHITECTURE.md (the map lines of
  `slide_level_search.h`, `slide_store.h` and `sliding_search.h`, and a
  rule), TEST-SUITES.md. No file added.

Tests (`tests/unit/solve/test_sliding_saved.cpp`, `tests/cli/test_cli.py`):
- Against the oracle (`checkSlideCarriedOn` with a wall of the window's 3
  levels and no guard), set for set to the meeting, with `leaked == 0`
  required at each end:
  - one quick case of 21 runs (walked cell boards 4 and 125, mini hearts 1,
    3 with copies and 24, cell board 14 without a path, the deep cell board,
    `slide_relaxed_heart`, the wide heart with copies). Stepped, in one run,
    in parts on the disk; a pause and an abort in a level's second pass and
    a failing disk; ranked keys and the keys of before. 69 levels compared,
    28 first levels, none with a guard, 17 met, 4 without a path.
  - one slow case on the generated boards of 1 and 2 empty cells (walked
    cell boards 1-300, mini hearts 1-24 with and without copies, cell
    boards 1-240, pocket boards 1-2400): 255 searches, 656 levels compared,
    no guard, nothing leaked.
- Stops and kills, on cell board 14 (2 empty cells) saved 16 moves deep:
  - the log line and the state;
  - refused for room with nothing written;
  - a pause and an abort before each of the 6 levels and after the last;
  - a disk failing at growing marks;
  - a `.making` folder left by a kill;
  - carried on as it is without the option.
  The deletion, on the deep cell board saved 3 + 3 moves deep:
  - the record with window 3, deleted at the save after each end's level;
  - killed between that save and the deletion;
  - carried on since, or another window there: kept.
- The refusal on 3 empty cells (`turningHeartBoard`): why, nothing changed,
  `slideCarryPlan` with the same why, carried on as it is without the
  option. A met window search refused; `planWindow` from a window search.
  The state's window record read back, cut short, a window of 1, an unknown
  marker.
- The CLI on `slide_carried_cells` saved with a window in ranked keys and in
  the keys of before:
  - the carry check;
  - the switch (6 levels "in one pass", or sorted), `BTSLSV08`, `fromWindow`,
    `freed`;
  - the meeting's words (H) at the path: "relaxed: carried on from move 6 as
    the relaxed puzzle; the board's fewest moves are at least 10, and this
    path has 10: the fewest moves".

Finding, not fixed (outside the plan): on a board whose relaxed puzzle's
start is its goal (pocket board 1035) a switch (stage 4's too) is made, and
then the search ends at once with the relaxed path of 0 moves. The folder
the switch made is left behind. The sweeps leave such boards out (the
relaxed search has no meeting there). The fix would be to make no switch
there, or to remove that folder.

Runs (one at a time; the load average was 3 to 8 before the runs, and
near 15 after a build):
- the sliding unit filter of rule 3 in 8 shards: 285 passed, 90 s (94 s in
  docs/TEST-SUITES.md);
- the sliding `[slow]` cases, one process: 20 passed, 392 s, twice (the
  first run's result line was cut off by my filter; the new case 39 s
  alone; the file now says 392 s for 20);
- `ctest --preset dev -R "^(contract|cli|api-docs)"`: 3 passed, 62 s;
- `just regress --tier sliding`: 25 of 25 match, 50 s;
- `just check-names`: clean; `just check` on the 6 changed sources (with
  `sliding_search_64.cpp` for `slide_level_search.h`): clean, 132 s;
- ASan on the 5 new or changed cases: passed, 101 s; TSan on the 3
  `[parallel]` ones: passed, 81 s; no reports.

Not tested:
- `just app-check`, `just app-test` and the e2e specs: nothing of the
  engine, the API or the front end changed (stage 6).
- Large boards (6 Heart, Board 1): stage 7.
- A window other than 3. Only `--slide-window N` asks for one, and a
  window larger than the levels a first level can come back to has a guard,
  whose words for a window source were read, not run.
- For stage 6:
  - the API needs an option for it (`SlidingOptions.relaxedFromWindow`,
    passed through `slideSettingsFor`);
  - Continue of a paused window search needs to offer keeping the type or
    changing it to Relaxed;
  - `resumeRefusal` must accept that run, and `carrySource` and
    `abortKeepsFull` must take the window search as its source, so Abort
    keeps it;
  - `resumeAdvice` must tell a window search on a board of 3 or more empty
    cells as not switchable (`slideCarryPlan`'s why), and its carry needs
    `SlideCarryPlan::window`;
  - the session's `onSlideFreed` note says "The search that kept every
    level" and should use `SlideFreed::window`.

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

### 6a: the engine and the API

Done (2026-12-06): the search type apart from its storage, and every
switch reachable from the API.
- `SlidingOptions::relaxedPuzzle` and `newestOnly` in core
  (`slideSettingsFor`). Efficiency mode is read as the two together where
  it applies (nested slides on a grid), with the same settings, so it names
  the same saved searches. `newestOnly` alone keeps a window of 3 on a grid
  and 4 for a full search, in the default keys: the search Free Disk and
  Continue's own switch makes. The helpers `windowApplies`,
  `windowOptionsOf` and `fullOptionsOf` let `pendingSavedAs`,
  `pendingCarryPlan`, `carrySource`, `resumeRefusal`, `resetSlideRun`
  and `Document::slideFullSaved` take every switch, not only Efficiency
  mode's.
- The bug where Efficiency mode on a board with no cell model found no
  saved search is fixed. The ranked or relaxed name asked for and not used
  now links the board's own saved search (`askedFullLinked`, which
  generalizes `rankedFullLinked`), in `tableSearch`, `tableProbe` and
  `tableCarry`. It is never used in an attempt with loose stops on a board
  with none to make loose: that attempt tries neither form and has the
  tables of the stops-apart attempt. The first slow run caught this; the
  fix came before the runs below.
- The later relaxed switch through the session:
  - `resumeRefusal` accepts it;
  - `carrySource` gives `fromWindow` from `SlideCarryPlan::madeFromWindow`,
    so Abort keeps the window search;
  - `SlideCarrySource::fromWindow` is new;
  - `onSlideFreed` names the window ("The search that kept only its newest
    N levels at each end");
  - `SolveProgress::slideFreedWindow` is new.
- Pocket board 1035 bug fixed: no switch is made where the relaxed
  puzzle's start is its goal (`relaxedAtGoal`). An attempt that only
  carries a saved search on also ends there with the start alone, so a
  later key cannot link the board's own window.
- The engine and the API:
  - `SlidingOptions.relaxed`, `newestOnly` and `relaxedFromWindow`;
  - `efficiency` described as the alias, with the rule for reading the old
    box;
  - `SolverSettings.relaxed` and `newestOnly`;
  - `windowFromSaved` and `freeDisk` accept `newestOnly`;
  - `resumeAdvice` gains `carryWhy` and `carry.window`, and its
    `carry.freeDisk` may be null (the later relaxed switch has no Free Disk
    offer);
  - `SolveProgress.slideFreed.window`;
  - `docs/API.md` and `api.generated.ts` regenerated;
  - two literals fixed in `carry-text.test.ts`.
- The setting "When the disk fills: ask / switch by itself" needs no
  engine change: at the stop the front end calls `solve.continue` with the
  options of the default offer.

Tests:
- Unit (`test_sliding_saved.cpp`, 5 cases):
  - Efficiency mode equals relaxed plus newest only, by name and by
    search;
  - the link on a board with no cell model (settled heart);
  - no switch where the relaxed start is its goal (pocket board 1035);
  - a session case over 4 switches on the deep cell board: the own window
    of 3, the relaxed switch, the window of 4 without a grid, and the later
    relaxed switch. Each is refused or accepted, aborted with the source
    kept, and carried on, with the freed note and its window checked;
  - the later relaxed switch refused on 3 empty cells, with the why.
  - The two bug-fix cases were seen to fail with the fixes taken out.
- Contract:
  - `sliding_switches_by_type_and_storage`: the old `efficiency` read as
    relaxed plus newest only; the newest-only offer, linked, its window
    matching the stop's `freeDisk`; carried on to its path;
  - `sliding_full_search_window_of_four`;
  - `sliding_relaxed_from_window`: `savedAs` window, `carry.window` 3,
    `freeDisk` null, `slideFreed.window` 3, the note words;
  - every exact `resumeAdvice` reply gets `carryWhy`.

Runs (one at a time; load average 3 to 9, near 19 after a build):
- the sliding unit filter in 8 shards: 290 passed, 90 s (before the
  loose-stops fix);
- `ctest --preset dev -R "^unit-"` (every quick unit case): 24 shards
  passed, 122 s and 118 s (Activity Monitor was taking a core);
- the sliding `[slow]` cases:
  - first run: 2 failed, 380 s (the loose-stops link above);
  - then 20 passed, 398 s, and 20 passed, 399 s after the condition was
    narrowed (392 s in docs/TEST-SUITES.md);
- `ctest --preset dev -R "^(contract|cli|api-docs)"`: 3 passed, 52 s (one
  failure first, from the condition before it was narrowed);
- `just build release` 51 s; `just regress --tier sliding`: 25 of 25
  match, 56 s;
- `just app-check`: clean, 18 s; `just app-test`: 1033 passed, 51 s;
- `just check-names`: clean;
- `just check` on the 7 changed sources (with `sliding_search_64.cpp` for
  `slide_level_search.h`): clean, 131 s;
- ASan on the 5 new cases: passed, 7 s; TSan on the `[parallel]` session
  case: passed, 5 s; no reports.

Not tested:
- The e2e specs and the fake engine's recordings: 6b's.
- `just test-all`, the gate and the Python module: rule 3.
- Large boards (6 Heart, Board 1): stage 7.
- Free Disk's cut before the later relaxed switch: that switch has no
  Free Disk offer (`carry.freeDisk` null).

What 6b needs to know:
- Search types:
  - Full = nested slides without `optimizedPaths`;
  - Optimized Paths = `optimizedPaths`;
  - Relaxed = `optimizedPaths` plus `relaxed`.
  `relaxed` plays a part only with nested slides on a grid. It names the
  search even on a board without the relaxed puzzle, so keep its value as
  the user set it.
- Storage: `newestOnly` keeps only the newest moves from the first move: a
  window of 3 on a grid, 4 for a full search (watch
  `SolveProgress.slideWindowEdge`). `SolverSettings.relaxed` and
  `newestOnly` are the defaults for new problems.
- The old `efficiency` box: read it as `relaxed: true`, and also
  `newestOnly: true` where nested and `optimizedPaths` and the grid is
  above 1 (`ProblemSummary.slideGrid`, or `sliding.gridAdvice`'s `grid`).
  Elsewhere it played no part. Then write the new options and drop it.
- Free Disk and Continue at a disk stop (`solve.status.slideDiskStop`): call
  `solve.continue` with the run's options plus `newestOnly`,
  `windowFromSaved` and `freeDisk` true.
  - `freeDisk` offer: `relaxed` as the run had it.
  - `freeDiskRelaxed` offer: `relaxed: true`.
  - Each offer's `helps`, `cuts`, `needBytes`, `roomBytes` and `window`
    say whether it fits and with what.
  - Keep those options on the problem afterward: they name the search the
    switch made.
- The later relaxed switch (Continue of a paused newest-only search, the
  type changed to Relaxed): `relaxed`, `newestOnly`, `windowFromSaved` and
  `relaxedFromWindow` true.
  - `sliding.resumeAdvice` with those options gives `carryOn`,
    `carry.window`, and `carryWhy` where it is refused (3 or more empty
    cells; offer Abort then Solve as Relaxed there).
  - `carry.freeDisk` is null for it.
- `resumeAdvice.savedAs` is one of none, full, efficiency, window, cut.
  `carryWhy` is non-null only when `carryOn` is none and a why exists.
- `SolveProgress.slideFreed.window`: 0 when the deleted source kept every
  level, else its window.
- Open: the API cannot say before a solve whether a board has the relaxed
  puzzle (to gray the Relaxed type). It needs an engine addition, e.g. a
  `relaxed` field (or a why) in `sliding.gridAdvice`, built from the
  board's `SlideSetup`. Not built in 6a.
- Engine notes still say "Efficiency mode":
  - the abort note, which `problem-note.ts` matches by its first words;
  - the switch refusals ("turn Efficiency mode off");
  - "Efficiency mode found ...".
  The new freed words ("The search that kept only its newest N levels at
  each end (") are not among `problem-note.ts`'s information prefixes.
  Rewording these is 6b's call, together with the front end's matches.

### 6b: the app

Done (2026-12-06), in `/Users/colin/git/shapelogic/feature_slide-switch-2`
on stages 1 to 6a (all uncommitted), on Opus 5.5, high.

Engine additions (their own commit, both small):
- `sliding.gridAdvice` tells whether the board has the relaxed puzzle:
  `relaxed` and `relaxedWhy` (`slideRelaxedWhy` in `sliding_search.cpp`:
  the board's grid, its start layout placed, `SlideSetup`'s tables, then
  the relaxed cell model built in the first key that fits; with nested
  slides alone and the default options). Contract: the three gridAdvice
  boards, and `slide_relaxed_heart` has it.
- The engine's notes in the words of the type and its storage: the abort
  note ("The search the switch made was aborted and deleted. …"), the
  refusals ("The paused search could not be switched. …", "Continue it
  without the switch"), and "The search found …" for "Efficiency mode
  found …". The C++ tests' strings and `problem-note.ts`'s prefixes follow
  (the freed note's window form among them). resumeRefusal's list still
  names "(Efficiency mode)" where options differ: left.

The front end:
- `switch-offer.ts` (new, beside `offload-offer.ts`, which is split into
  `diskRoomText` and `offloadKeepText`): "Cache Disk Full" by the stop's
  fields: Stop (or Cancel and Continue at Continue), Keep Going (Slower)
  where the offload folder helps, Free Disk and Continue (the default
  where it helps, else grayed with "Needs about X more disk"), Free Disk
  and Continue as Relaxed. The same at Continue with the type changed to
  Relaxed ("Continue as the Relaxed Puzzle?", no disk lines): from a full
  search the switch with `freeDisk`, from one keeping its newest moves the
  later relaxed switch, grayed with `carryWhy` where refused; Continue as
  It Was ticks the box off. `switchByItself`: Settings ▸ Solver's "When
  the disk fills: Ask / Switch by itself" takes the default button where
  it is a switch, with a flash; the offload folder is always asked.
- `run-questions.ts`: `offerSwitch` at the stop's note and at Continue;
  `askContinue` goes by `savedAs` (efficiency: newest; cut: the switch;
  window: as it was or the later relaxed switch; full: with the box on,
  the question, unless saved from the start alone); `askRelaxed`; Choose
  Search Type offers Full Search, Optimized Paths and Relaxed (Relaxed
  where `gridAdvice` says the board has it, else why not), and stores the
  type chosen in the box.
- `settings.ts`, `boxes.ts`: the Relaxed puzzle box (grayed without nested
  slides or where `gridAdvice` says no relaxed puzzle), `newestOnly`
  stored but not on the card; `withRelaxed`, `withStorage` (full, newest,
  switch, fromWindow, laterRelaxed), `freeDiskOptions`; the old
  `efficiency` read as `relaxed` and, with optimized paths, `newestOnly`,
  never written again. Settings ▸ Solver: "When the disk fills" and "Keep
  only the newest moves from the first move" (`prefs.slideNewestOnly`, sent
  with every new Solve); "Use cache free space" went with the old question.
- `run-text.ts`, `performance.ts`: "N moves deep, newest moves only (from
  move M)[, as the relaxed puzzle]" on the Details line, the status line
  and the Performance Analysis (`SlideStorage`: the move from this page's
  launch, or `slideCarriedFrom`); a level made in parts ("Level 212 in 3
  parts: the disk is tight", Details and status line) and the window's edge
  count (Details).
- `cache-files.ts`: `BTSLSV10` is the problem's search, "being switched";
  `sourceNamed` reads markers 3 and 4; the titles in newest-moves words.
- `carry-text.ts` keeps the flashes, Abort's words and the refusal advice;
  the old question went.
- The fake engine's sessions recorded again (with the recorder's neutral
  folders: scratch folders there end up in the recordings).

Decisions: Free Disk and Continue stores only `relaxed` on the problem
(for Free Disk and Continue as Relaxed), not `newestOnly`: Continue finds
the search by `savedAs`, and a stored `newestOnly` would make Abort then
Solve keep only the newest moves from the first move, against the late
switch. The legacy read takes the optimized paths box for "a grid above 1"
(readOptions has no grid).

Tests: `switch-offer.test.ts` (new: text, buttons, defaults, Switch by
itself, `relaxedOffer`), `carry-text`, `search-type`, `sliding` (the box,
the old box read, `withStorage`, `freeDiskOptions`, the two settings),
`run-text` (storage, parts, edge), `performance`, `problem-note`,
`cache-files` (`BTSLSV10`, markers 3 and 4); `sliding.e2e.ts`: the box
order, a board with no relaxed puzzle grays the box, and the relaxed switch
at the disk stop through Cache Disk Full and the type changed (grayed for
room, then with room, carried on, the full search deleted).

Runs (one at a time; load 2 to 6, 8 to 11 during the e2e runs from another
session):
- `just build` 25 s, `just build release` 51 s;
- the sliding unit filter in 8 shards: 290 passed, 89 s;
- `ctest --preset dev -R "^(contract|cli|api-docs)"`: 3 passed, 64 s;
- `just check` on the 5 changed C++ sources (names guard first): clean,
  127 s;
- `just app-check`: clean, 19 s;
- `just app-test`: first 1 failed (the recordings made with scratch
  folders), then 1043 passed, 49 s;
- `sliding.e2e.ts`: first 6 failed (5 at Electron's first launch in this
  worktree, its install racing between workers; 1 real: the v1.8.1 board
  has no relaxed puzzle, so the box is grayed there), then 22 passed,
  26 s; `cache.e2e.ts`: 6 passed, 5 s.

Not tested:
- `just regress --tier sliding`, ASan and TSan: no solver change, no new
  C++ case (gridAdvice is checked by the contract).
- `dialogs.e2e.ts`: its Settings screenshot is of the General page.
- The site demo (`just site-demo`, Emscripten) and the guide: stage 7.
- The whole e2e suite: rule 3.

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

Done (2026-12-06), in `/Users/colin/git/shapelogic/feature_slide-switch-2`
on stages 1 to 6 (all uncommitted), on Opus 5.5, medium.

Board 1 (a scratch copy of the copy the user put in the worktree's `tmp/`;
release build, one run at a time, each with a scratch
`SHAPELOGIC_SLIDE_DIR`; nested slides, optimized paths, `--slide-disk-gb
4`; another session's CLI had taken 8 cores until a minute before the
first run, nothing beside them after). Plain `-d --json --slide-trace`, not
`--save`: `--save` on this file carries on the paused solve the file holds
(the user's, 126,245 s) instead of searching from the first move, and no run
reached a meeting, so each stop left its search saved.
- The full search stopped for the disk at 132 moves (66 + 66) after 736 s,
  the folder 4.83 GB at its most and 3.84 GB after. Its stop offered both
  switches with room, no cut: `freeDisk` (window 3, linked) need 0.39 GB,
  frees 2.82 GB; `freeDiskRelaxed` need 1.90 GB (1.51 GB of writes), frees
  2.34 GB; room 4.00 GB.
- Free Disk and Continue as Relaxed, to 134: the switch about 26 s, 10
  levels written as 1.27 GB (0.84 of the 1.51 GB offered; 0.705 to 0.721 of
  the arrangements); the first level made in 0.18 GB (0.39 offered); the
  wall at d - 2 5,470,180 two-way (and 1,263,459 one-way at the start end),
  0 first at d - 3 and the guard; the folder 5.21 GB at its most. Only the
  start end made levels (67, 68), so the full search was kept.
- Carried on to 144: 576 s; the goal end's first level the same wall
  counts, then the full search deleted by itself (3.84 GB freed); 1.79 GB at
  144.
- The same switch without the relaxed puzzle, from a copy of the stopped
  search, to 136: the levels linked, 206 s for four levels, the first made
  in 0.22 GB; the full search deleted after the goal end's first level
  (3.12 GB freed); 4.25 GB at its most, 1.33 GB at 136. At 68 an end its
  levels are 93.1 million arrangements against the relaxed search's 58.8.
- Every offer was at least what its switch took, and `freesBytes` was
  exactly the full search less the levels each switch takes. The cut was not
  made on Board 1: a disk budget holds each search's own folder, so the
  switch had its own room beside the full search; the cut needs a disk
  that is itself short (tested on pretended disks in stages 2 and 3).
  Nothing was wrong: no crash, no refusal, the moves as deep as asked.

Written: decision 0055 (docs/decisions/0055-search-type-apart-from-storage.md;
written as 0054 and renumbered when main, whose offload decision took 0054,
was merged in:
the model, the five answers, Free Disk and Continue, the offers, the
fixtures' and Board 1's measurements); the guide (puzzle-types/sliding.md's
disk stop and "Which search to use", solver-tab.md's Relaxed puzzle box,
Choose Search Type, parts, "When the disk fills: Free Disk and Continue",
"Carrying a paused search on as the relaxed puzzle" and Abort's row,
command-line.md's `--slide-efficiency` and a table from the app's types and
storage to the options, getting-started.md's offload folder); the numbers
changed none of it. ARCHITECTURE.md: decision 0055 in the rules and in
place of this plan's links; the session's Abort rules in a switch's words.
This plan moved to docs/PLAN_FINISHED/ and the links to it fixed.

Runs:
- `just site-demo` (the demo stale since 6b): 82 s, the worktree's first
  wasm build (35 s in docs/TEST-SUITES.md for a rebuild; not updated);
- `just site-build`: first 17 passed and 1 failed (that stale demo), then
  18 passed, links valid, 7 s;
- after the plan moved (its links fixed in comments of core, web and the
  tests, and in api/types.json, whose generated docs/API.md and
  `api.generated.ts` came out byte for byte the same): `just site-build`
  17 passed and 1 failed (the demo's hash covers the comments), `just
  site-demo` again 59 s (the core files whose comments changed recompiled),
  then `just site-build` 18 passed, links valid, 9 s;
- `web/tests/unit/spelling.test.ts`: passed.

Not run: C++, contract and e2e tests (no code changed in this stage); the
cut on a real disk (above); a switch at the user's size.
