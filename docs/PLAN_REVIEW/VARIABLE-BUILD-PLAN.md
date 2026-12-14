# Plan: building the two Variable Sized modes (the coordinator's plan)

**Not started (2026-12-13).** This plan builds nothing itself. It says in
what order the stages of [VARIABLE-2D-PLAN.md](VARIABLE-2D-PLAN.md) ("the
2D plan") and [VARIABLE-3D-PLAN.md](VARIABLE-3D-PLAN.md) ("the 3D plan")
are built, on which branch, by which agent, what is checked between
them, and when to stop. A coordinator follows it from the top.

## Context

Written on 2026-12-13 for the user's request:

> I will have an Opus agent implement the plans. Should we make a third
> plan that explains how to implement the two plans, with the correct
> order of stages and merging to make it all seamless.

Both modes are built before any release, and the user left the order to
the builder. Nothing here changes what a stage builds: the two plans say
that. Where this plan and a stage's text disagree about order, branch,
commits or what to do at a go or no-go, this plan is right.

## The coordinator

**Agent:** Opus 5.5, high, one session for the whole plan (carried on
from this plan's Status after a break).

The coordinator writes no code of a stage. It makes the worktree, starts
one agent a stage with the model and reasoning the stage names, checks
what comes back, commits, records, and goes on. Stage agents named
Fable 5.2 run on Opus 5.5 at xhigh where Fable cannot be started, and the
Status says so.

Before step 1 the coordinator reads: `AGENTS.md` and `CLAUDE.md`, this
plan, both plans whole, and `lab/variable-sized/README.md`.

## One branch for both plans

One worktree, `/Users/colin/git/shapelogic/feature_variable-sized`, on
one branch, `feature/variable-sized`, from main. Both plans are built on
it, one stage at a time, never two at once.

Why not a branch a plan: the 3D plan follows the 2D plan's model, session
and app code stage by stage, so two branches would be merged into each
other four times, with both plans' Status tables and the lab's README in
every merge. One branch has no merges until the end, one set of builds
and one history in the order things were made.

## The order

| # | Plan | Stage | Agent | Then |
|---|---|---|---|---|
| 1 | this | Step 0: the worktree and its builds | Opus 5.5, low | |
| 2 | 3D | L: speed in the lab | Fable 5.2, xhigh | gate G1 |
| 3 | 2D | L: corner cuts in the lab | Fable 5.2, xhigh | gate G2 |
| 4 | 2D | A: geometry, model and file | Opus 5.5, high | |
| 5 | 2D | B: document rules, engine and API | Opus 5.5, high | |
| 6 | 2D | C: the search and its oracle | Fable 5.2, xhigh | |
| 7 | 2D | D: arrangements | Fable 5.2, high | |
| 8 | 2D | Audit 1, then its fixes | Fable 5.2, xhigh, fresh | |
| 9 | 2D | M: measure and speed | Fable 5.2, xhigh | gate G3 |
| 10 | 2D | E: the solve session | Opus 5.5, xhigh | |
| 11 | 2D | F: command line and regression | Opus 5.5, medium | |
| 12 | 3D | A: model and file | Opus 5.5, high | |
| 13 | 3D | B: document rules, engine and API | Opus 5.5, high | |
| 14 | 3D | C: the search and its oracle | Fable 5.2, xhigh | |
| 15 | 3D | D: arrangements | Fable 5.2, high | |
| 16 | 3D | Audit 1, then its fixes | Fable 5.2, xhigh, fresh | |
| 17 | 3D | E: the solve session, command line and regression | Opus 5.5, xhigh | checkpoint 1 |
| 18 | 2D | G: the app, New and the Shapes tab | Opus 5.5, high | |
| 19 | 2D | H: the app, the Puzzle and Solver tabs | Opus 5.5, high | |
| 20 | 3D | F: the app | Opus 5.5, high | |
| 21 | 2D | Audit 2, then its fixes | Opus 5.5, high, fresh | |
| 22 | 3D | Audit 2, then its fixes | Opus 5.5, high, fresh | |
| 23 | 2D | I: fixtures, guide, demo, decision record | Opus 5.5, medium | |
| 24 | 3D | G: fixtures, guide, demo, decision record | Opus 5.5, medium | checkpoint 2 |
| 25 | this | The hand-over | the coordinator | stop |

Why this order:

- **Both lab stages first.** They decide what each mode can do and need
  nothing built. The 3D one goes first: it is plain engineering on a
  search already proven, and it makes the lab's way of working (change,
  check against the brute force, then time) familiar before the 2D one,
  which has two problems not yet solved.
- **The 2D engine before the 3D engine.** The 2D plan's stages A, B and E
  make what both modes stand on (a shape that carries a size, the mark
  on the puzzle, a search launched by the session). The 3D stages say
  "as the 2D plan's stage".
- **The app last, for both.** The New menu, the size fields and the
  Solver's settings are made with both modes in the code, so the second
  mode reuses the first's parts instead of copying them.

## Step 0: the worktree

**Agent:** Opus 5.5, low.

`git -C /Users/colin/git/shapelogic/shapelogic worktree add
/Users/colin/git/shapelogic/feature_variable-sized -b
feature/variable-sized main`. In it: `just build`, `just build release`,
`just app-install`, then in `web/`: `node node_modules/electron/install.js`
(a new worktree's `npm ci` leaves Electron's binary out), then in
`lab/variable-sized/`: `make`, `python3 check.py` and `python3
check_box.py --cases 100` (both must say 0 failed).

This is step 0 of both plans: neither makes a worktree of its own.

## One stage, start to finish

For every row of "The order" from 2 to 24:

1. **Start the stage's agent** with the brief below, in the worktree.
2. **The agent works.** It does not commit. It leaves its changes
   unstaged, sets its stage's line in its plan's Status, and writes the
   commit message to a file in the scratchpad.
3. **The coordinator checks**, itself, not from the agent's report:
   - a lab stage: `make`, then `python3 check.py --cases 1000` and
     `python3 check_box.py --cases 500` in `lab/variable-sized/`, both 0
     failed;
   - a C++ stage: `just test` and the tests the stage names; for stages C,
     D and M also `just test-tsan`; `just check` on the changed files;
     `python3 tests/docs/test_architecture_map.py`;
   - a stage that changes `api/`: the contract tests and `python3
     api/gen_api_md.py` leaving no change;
   - an app stage: `just app-check`, `just app-test`, and only the e2e
     spec files the stage names;
   - every stage: `git status` shows no file outside what the stage is
     about, and a puzzle without the new marks still saves byte for byte
     (the roundtrip tests).
   The stage's agent has already run AGENTS.md's finishing steps; these
   are the coordinator's own proof that it did.
4. **A check fails:** one new agent of the stage's model and reasoning
   gets the failing output and fixes it; the checks run again. After two
   such rounds that still fail, stop (see "When to stop").
5. **Commit.** `git add -A` in the worktree and one commit on
   `feature/variable-sized` with the agent's message, ending with the
   session's attribution line. An audit is one commit (its report, in the
   plan's Status), its fixes another.
6. **Record.** This plan's Status row: done, the date, the commit, and
   one line of what a later stage must know.

**The brief for a stage's agent** (filled in, nothing left out):

> You are building stage ⟨X⟩ of ⟨plan file⟩ in the worktree
> `/Users/colin/git/shapelogic/feature_variable-sized`. Work only there.
> Read first: `AGENTS.md`, `CLAUDE.md`, the plan (its sections up to "Who
> runs each step", "Rules for every stage", and your stage), and in
> `docs/ARCHITECTURE.md` the sections of the modules you change. What the
> stages before you left: ⟨the Status lines of this plan so far⟩. The
> decisions made at the gates: ⟨G1, G2, G3 as recorded⟩. Do the stage as
> written, with its tests, and AGENTS.md's finishing steps for what you
> changed. Do not commit, switch branches, push, or touch another
> checkout. When done: set your stage's Status line in the plan, write
> the commit message to ⟨scratchpad file⟩, and report what you built,
> which checks you ran with their results, and anything a later stage
> must know. If the stage cannot be done as written, stop and say why:
> do not build something else in its place.

An audit's brief adds: "You have not seen this code. Do not read the
stages' tests first." A fix agent's brief names the finding or the
failing output, and nothing else to change.

## The gates

A gate is decided by the coordinator from the stage's numbers, written
into the stage's plan and this plan's Status, and given to every later
agent. No gate waits for the user: each has a way on.

**G1, after the 3D plan's stage L.** Go: the eight-box sets of
`box_sets.py` with pieces turned run to the end in under a minute on all
threads. No-go: the mode is built with "Pieces may be turned" off by
default and a warning beside it that says what turning costs. Either
way the build goes on.

**G2, after the 2D plan's stage L.** Go: an order that is right for cuts
of any depth is in the lab, `check.py` agrees on at least 2000 cases with
deep cuts, and the stage's samples run to the end in minutes. Then the
largest side and cut that still do is the mode's limit (100 mm unless
the numbers say lower). No-go, when there is no such order or the
samples do not finish: the mode is built with cuts of at most half a
side (the lab has proven those), the designer refuses a deeper cut with
that reason, and its presets that need one (Triangle, Parallelogram,
Diamond) are left out. Either way the build goes on.

**G3, after the 2D plan's stage M.** Go: the stage's samples and the
user's nine pieces in whole units run to the end in a few minutes on all
threads. No-go: the build goes on, the Solver's note says the search may
be long, and the packings limit is on by default.

## The checkpoints

**Checkpoint 1, after row 17** (both engines, no app yet): `just gate
build unit sanitizers python regression check` in the worktree (about an
hour). Every suite must pass before row 18.

**Checkpoint 2, after row 24:** `just gate` (the default groups, about 75
minutes), then `web/tests/e2e/beveled.e2e.ts` and `boxed.e2e.ts` once
more. Not the whole e2e suite: the user runs that when they want it.

A suite that fails at a checkpoint is fixed by a new agent of the model
and reasoning of the stage that wrote the code at issue, as its own
commit, and the failed groups run again.

## Rules for the coordinator

- Only the worktree. The main checkout is read, never written; its
  `tmp/` and the user's search folders are not touched.
- No push, no merge into main, no release, no rebase, no amended commit.
  Commits only on `feature/variable-sized`, one a stage.
- One thing at a time on the machine while anything is being timed: no
  second agent, suite or build beside a benchmark or a lab timing.
- Never the whole e2e suite (`just app-e2e`), and nothing that writes
  production data.
- A stage is not skipped, joined with another or built in another order.
- Nothing is called done on an agent's word: the checks of "One stage,
  start to finish" are run by the coordinator.

## When to stop

Stop, leave the worktree as it is (uncommitted work included), record
where in this plan's Status, and tell the user what happened and what
the choices are:

- a search does not agree with its brute force and two fix rounds have
  not mended it (a search that is fast and wrong is never built on);
- any other check still fails after two fix rounds;
- a stage's agent says the stage cannot be done as written;
- a file of an older version no longer saves byte for byte;
- something outside the worktree would have to change.

## The hand-over

Row 25. With both plans' Status complete and checkpoint 2 passed, the
coordinator writes to the user, and does nothing more:

- the commits on `feature/variable-sized`, one line each;
- what each gate decided, with its numbers, and so what each mode can
  and cannot do;
- what was run and passed, and what was not run (the whole e2e suite);
- how to try it: `just app-release` in the worktree, File ▸ New ▸
  Variable Sized 2D Polygons and Variable Sized 3D Cubes, and the
  fixtures to open;
- each plan's open points that are still open.

The branch is merged into main, and the three plans move to
`docs/PLAN_FINISHED/`, when the user says.

## Status

| # | Stage | Status |
|---|---|---|
| 1 | Step 0 | not started |
| 2 | 3D L | not started |
| G1 | | |
| 3 | 2D L | not started |
| G2 | | |
| 4 | 2D A | not started |
| 5 | 2D B | not started |
| 6 | 2D C | not started |
| 7 | 2D D | not started |
| 8 | 2D Audit 1 | not started |
| 9 | 2D M | not started |
| G3 | | |
| 10 | 2D E | not started |
| 11 | 2D F | not started |
| 12 | 3D A | not started |
| 13 | 3D B | not started |
| 14 | 3D C | not started |
| 15 | 3D D | not started |
| 16 | 3D Audit 1 | not started |
| 17 | 3D E | not started |
| Checkpoint 1 | | |
| 18 | 2D G | not started |
| 19 | 2D H | not started |
| 20 | 3D F | not started |
| 21 | 2D Audit 2 | not started |
| 22 | 3D Audit 2 | not started |
| 23 | 2D I | not started |
| 24 | 3D G | not started |
| Checkpoint 2 | | |
| 25 | The hand-over | not started |
