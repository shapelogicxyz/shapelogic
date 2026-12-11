# Plan: proving the fewest moves of a relaxed search

**Not built (2026-12-09).** Nothing of this plan is built, and no worktree
or branch exists yet: step 0 makes them.

## Context

Written on 2026-12-09, on main at 531acb9. A player finished a sliding
search in Efficiency mode, carried on as the relaxed puzzle, and read this
note: "Efficiency mode found the solution carried on from move 165 of the
paused search as the relaxed puzzle, where a small piece alone in a cell
may be anywhere in it: the board's fewest moves are at least 210, and the
solution, every step a move of the board, has 212, at most 2 moves more
than the fewest." They found it confusing: was it 210 or 212?

Both are right: 212 is the solution's length, every step a real move, and
210 is a proven lower bound. Whether a real path of 210 or 211 exists is
unknown, because the search tried one meeting point and stopped. The
user proposed checking every meeting point, and the next level where
needed, until the result is proven. This plan builds that, as an option,
and rewords the note either way.

## What the code does today

Paths relative to the repo base. S is
`core/shapelogic/solve/slide_level_search.h`, J is
`core/shapelogic/solve/sliding_search.cpp`.

- **The meeting.** In Efficiency mode the search grows from both ends with
  a window of levels. A level made in parts stops at the first part that
  meets (S:2364-2369), and `first = m.met` keeps one meeting arrangement,
  the lowest key of that part (S:2372-2383). The search then ends
  (`SlideOutcome::Met`, S:3873-3877), and its levels are replaced by the
  meeting (`saveMeeting`).
- **The path.** `joinHalves` (J:993ff) searches two halves on the board,
  from the start to the meeting arrangement and from it to the goal. The
  meeting is a relaxed arrangement, told with each small piece at the
  first of its stops in its cell (`SlideMeeting::board`), so the halves aim
  at that one real arrangement. Where they come to more than the
  relaxed moves, the relaxed puzzle's halves are searched too and
  replayed on the board (`replayRelaxed`, `slide_replay.h:32-62`), and
  the shorter path is given (J:613-625). `SlideSearch::relaxedMoves` and
  `addedMoves` hold the result.
- **The note.** `core/shapelogic/solve/solve_session_sliding.cpp:922-960`
  words it (the carried-on case at :942-955; `carriedText` at :57-66 for
  the shorter form).
- **Carried on.** A search carried on from a paused full search
  (decision 0053) takes the board's levels, told relaxed, as each end's
  region K up to its cut d. H, the moves at the meeting, satisfies DR <= H
  <= DB (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, "Why it is
  right", C1 to C6).

## Why the proof works

Terms: L is the moves at the meeting (DR for a search relaxed from the
start, H for one carried on). B is the length of the best real path found
so far. A *meeting point* is a relaxed arrangement held by a level of each
end. Its *class* is the real arrangements it stands for (each small piece
alone in a cell at any of its stops there, copies swapped as
`SlideMeeting::alike` says). fwd(y) and bwd(y) are the levels of each end
that hold y first.

**Lemma.** Fix a *cut*: one level c of one end, say the start end. Every
real path P of R moves passes through some y with fwd(y) = c and
L - c <= bwd(y) <= R - c.

Proof. Blur P step by step into relaxed arrangements P'_0 .. P'_R (a real
move is a relaxed move or leaves the arrangement as it is, R1 and R2).

1. fwd(P'_i) <= i for every i. Inside K, a level holds the arrangements
   of that real depth, told relaxed, and P_i is at most i deep. Outside
   K, each step raises the level by at most one, and a step that leaves K
   lands on level d + 1 from a real stop at least d deep (C1).
2. Beyond K, fwd rises by at most one a step. So when c > d, the first i
   with fwd(P'_i) = c exists, and i >= c by (1). Take y = P'_i.
3. The same as (1) from the goal end: bwd(P'_k) <= R - k, so bwd(y) <=
   R - i <= R - c. And fwd(y) + bwd(y) >= L, since the ends first met at L.

So every real path shorter than B passes through a meeting point of
level c with the other end's levels L - c to B - 1 - c. If the best real
path through each of those classes is known exactly, the smallest of them
is the board's fewest moves.

What it asks of the cut: c must be a level made after the carry (c > d),
so for a search relaxed from the start any level works. When both ends
met at their cuts (C5, no level made since the carry) no cut qualifies,
and the result is not proven.

**The procedure.**

1. Take the cut c as the level the meeting was found in, at the end that
   made it. That end has always made a level since the carry, except in
   the C5 case.
2. List every meeting point of level c with the other end's newest level
   (L - c). For each one, find the best real path through its class
   (below). Stop at the first that comes to L: that is proven.
3. If the best found is L + 1, it is proven.
4. Otherwise grow only the other end, one level at a time, up to level
   B - 1 - c. For each new level, check its meeting points with level c,
   looking only for paths shorter than B, and lower B when one is found.
   The cut end does not grow, so level c stays in the window.
5. When the other end has passed B - 1 - c, B is the fewest moves.

With B = L + 2 (the player's case) that is one extra level, checked for
paths of L + 1.

**The best real path through a class** is the smallest, over the class's
real arrangements m, of dist(start, m) + dist(m, goal) on the board.
Aiming at one real arrangement, as joinHalves does now, is not exact.
Taking the best of each half separately is not either, since they may end
at different arrangements. The stops of a small piece in a cell are one
move apart (R2), so a class's arrangements are at most e moves apart (e,
the empty cells), and a half search that runs e levels past its first hit
has reached all of them.

## Cost

Two real half searches for each meeting point checked, each about half
as deep as the whole search (around 105 moves on the player's board), and
at most a few levels of the other end grown with no narrower-end choice.
A level can hold many meeting points. The proof is cheapest when one of
the first meeting points gives L, and dearest when the answer is L + 2 or
more and every point is checked. Stage M measures it before the rest is
built.

Halves can be bounded: once the first half of a point is known, the
second need only search to B - 1 minus it, and a point whose lower bound
(fwd + bwd, or the first half's result plus the other end's level) is
already B or more is skipped.

## Who runs each step

Every step names the agent that builds it: Opus 5.5 or Fable 5.2, with its
reasoning effort. Each step's section repeats it on its **Agent:** line.

| Step | What | Agent | Why |
|---|---|---|---|
| 0.1 | The worktree `feature_slide-prove-fewest` and its branch from main | Opus 5.5, low | Git commands; nothing to decide. |
| 0.2 | The builds there | Opus 5.5, low (the agent of 0.1, same run) | `just build`, `just build release`, `just app-install`. |
| 1 | The note reworded (no proof) | Opus 5.5, medium | Words only, in the engine's note; buildable on its own. |
| 2 | The oracle: small boards with the fewest moves known exactly | Opus 5.5, high | The proof of every later stage; boards where the first meeting point is not the best. |
| M | Measure: meeting points per level, class sizes, the time of one pair of halves | Opus 5.5, medium | Runs one at a time and a write-up; go or no-go, and the option's default. |
| 3 | Exact halves through a class | Opus 5.5, xhigh | Per-arrangement distances, the e extra levels, the bounds; replaces the representative and the replay when proving. |
| 4 | Every meeting point of a level | Opus 5.5, high | The level finished whole, the intersection written to a set, not one key. |
| 5 | The proof loop | Fable 5.2, xhigh | The cut, the other end grown alone, the window kept instead of the meeting, the C5 case. |
| Audit A | Stages 3 to 5 | Fable 5.2, a fresh agent, xhigh | Tries to find a board where the proof gives more than the fewest, or claims proof it does not have. |
| 6 | Pause, resume and abort during the proof | Opus 5.5, xhigh | A new saved state, one-way compatible; the disk; Free Disk and the other switches at resume. |
| 7 | Engine, API, CLI | Opus 5.5, high | The option, the progress, the result, the note; the contract and the API docs. |
| 8 | The app | Opus 5.5, high | The option where Relaxed applies, the progress line, the note. |
| Audit B | Stages 6 to 8 | Opus 5.5, a fresh agent, high | Pauses at every phase of the proof, older builds, the words. |
| 9 | Decision record, ARCHITECTURE.md, the guide | Opus 5.5, medium | Writing from what the stages recorded. |

Fixes after an audit go to a new agent of the model and reasoning of the
step that wrote the code at issue (Opus or Fable, as that step's line
says). Where Fable is not available its steps run on Opus 5.5 at xhigh,
and the Status says so.

## Rules for every stage

- AGENTS.md's finishing steps for the C++ side, and for the front end in
  stages 7 and 8. Only the e2e specs a stage touches.
- A search without the option behaves exactly as now: same path, same
  note words apart from stage 1's, same saved files. The regression suite
  shows it.
- **Commit after every finished stage.** The user asked for it for this
  plan (2026-12-09); it is the plan's permission to commit, on its branch
  only. The stage's agent does not commit: it leaves its changes
  unstaged and writes the commit message to a file in the scratchpad.
  Once the stage's checks pass, the coordinator stages every change in
  the worktree and commits it on `feature_slide-prove-fewest` with that
  message, the trailer set to the session's attribution line. One commit
  per stage, step or audit; an audit's fixes are a commit of their own.
  No push, and no merge into main, until the user says.

## Step 0: the worktree

**Agent:** Opus 5.5, low (0.1 and 0.2 in one run).

0.1. `git worktree add ../feature_slide-prove-fewest -b
feature_slide-prove-fewest main`.

0.2. In it: `just build`, `just build release`, `just app-install`.

## Stage 1: the note reworded

**Agent:** Opus 5.5, medium.

The note's order is what confused the player: the bound comes first and
both numbers are called moves. Reword every relaxed case in
`solve_session_sliding.cpp:922-960` and `carriedText` (:57-66) so the
solution comes first and the bound is named as the least possible:

> Efficiency mode found a solution of 212 moves, carried on from move 165
> of the paused search as the relaxed puzzle. No solution can have fewer
> than 210 moves, so this one is at most 2 more than the fewest. A
> shorter one may exist; the search did not look for it.

The same order for the other relaxed cases (relaxed from the start, more
than one path, the bound broken). The CLI's `met:` line
(`cli/main.cpp:423`) keeps its form. Update the tests that hold the words
(`web/tests/unit/renderer/problem-note.test.ts`, the engine's note tests,
`just regress-text` if a recorded run prints them).

This stage can be built and merged on its own, before the rest.

## Stage 2: the oracle

**Agent:** Opus 5.5, high.

A test-only function, beside `checkSlideRelaxed` and
`checkSlideCarriedOn`, that for a small board gives DB by a full search
with optimized paths, and runs the relaxed search with the option on,
both relaxed from the start and carried on from a pause at several
depths, and compares them.

The boards that matter: ones where the relaxed path adds at least one
move, and among them ones where the first meeting point is not the best
(so a proof that checks one point fails the test), and one where the
answer needs the extra level (best L + 2 at level L, L + 1 one level
later). Look in `tests/data/` first. Where none fits, make small boards
by a script in `tmp/prove-fewest/` and add the ones that fit to
`tests/data/` with a line in their folder's README on why.

Until stage 5 the tests that run the option are skipped.

## Stage M: measurements

**Agent:** Opus 5.5, medium.

On a board the size of the player's (the user's Board 1 of decision
0049, or the largest one in `tests/data` that adds moves), with a release
build, one solve at a time:

- the meeting points in the meeting level, and in the next level of each
  end;
- the class sizes (real arrangements per meeting point);
- the time and disk of one pair of halves, and of one with the bounds of
  "Cost".

Write it up in this plan. From it: whether to go on, whether the option
is off by default, and whether a cap on meeting points checked is needed
(Open points).

## Stage 3: exact halves through a class

**Agent:** Opus 5.5, xhigh.

In `joinHalves` (J:993ff) and the half searches (`searchHalf`), when
proving: each half aims at every real arrangement of the class, runs e
levels past its first hit, and returns each arrangement's distance. The
point's result is the smallest sum, and its path is the two halves at
that arrangement. Use the bounds of "Cost". The replay of the relaxed
halves is not needed when proving.

Whether one half search with many targets or one per arrangement is
cheaper depends on stage M's class sizes; the stage chooses and says why.
The halves' own window and splits (`HalfMode::Windowed`) work as now.

Tests: on the oracle's boards, each class's result against a brute force
over its arrangements.

## Stage 4: every meeting point of a level

**Agent:** Opus 5.5, high.

When proving: a level that meets is finished whole (no stop at the first
part, S:2364-2369), and every arrangement of the intersection is written
to a set of its own, not only `first`. The intersection is with one other
level, chosen by the caller (stage 5 needs level c against the other
end's levels in turn). Its count goes to the log.

Tests: the set against a brute-force intersection on small boards; a
level made in parts gives the same set as one made whole.

## Stage 5: the proof loop

**Agent:** Fable 5.2, xhigh (Opus 5.5, xhigh where Fable is not available).

The procedure of "Why the proof works", in `LevelSearch` and
`joinHalves`:

- At the meeting, when proving, the levels stay in the window instead of
  being replaced by the meeting.
- The cut is the end and level the meeting was found in. A carried-on
  end at its cut (C5) gives no proof: the search goes on as now and says
  so.
- The meeting points are checked in key order, each with stage 3. A
  result of L ends the proof.
- Then the other end grows alone, one level at a time up to B - 1 - c,
  each level's meeting points with level c checked for less than B.
- The result: the path, B, and whether it is proven
  (`SlideSearch::provenFewest`, a new field), with L and the meeting
  points checked for the log and the note.

Tests: the oracle on every board of stage 2, relaxed from the start and
carried on, with all threads and with one; the result equals DB and is
proven, except in the C5 case, which says it is not.

## Audit A: stages 3 to 5

**Agent:** Fable 5.2, xhigh, a fresh agent (Opus 5.5, xhigh where Fable is not available).

A fresh agent with the lemma and the code, not this plan's conclusions:
it tries to make the proof give more than DB, claim proof in the C5 case,
skip a meeting point (parts, threads, one-way moves, copies kept as one),
or check a class inexactly.

## Stage 6: pause, resume and abort during the proof

**Agent:** Opus 5.5, xhigh.

The proof can take hours, so it is saved as it goes: the cut, the
meeting points' set, how many are checked, B and its path, and the other
end's levels grown so far. A new `state.bin` signature after the newest
in `slide_saved.cpp` (and its line in `tests/check-names.sh`), so an
older build takes the folder for none of its own (AGENTS.md rule 5).
Resume carries on at the next meeting point. Abort throws the proof away
with the search, as now. A disk too full to grow the other end ends the
proof with the best path found, not proven, and says so.

Tests: stops at each phase (listing, checking, growing), resumed, give
the same result as a run without stops.

## Stage 7: engine, API, CLI

**Agent:** Opus 5.5, high.

- `SlidingOptions::proveFewest` (default from stage M), offered only where
  the search is relaxed. It can be changed while paused, before the
  meeting.
- `SolveProgress`: the proof's phase, meeting points checked of the total,
  and B so far.
- The result: `provenFewest`, and the note's words for it: "a solution of
  212 moves, the fewest: every path through the relaxed puzzle's meeting
  points was checked on the board." The not-proven words are stage 1's.
- CLI: `--slide-prove-fewest`, and a `proof:` line.
- The schema entries, a contract call, `python3 api/gen_api_md.py`,
  `just app-gen`.

## Stage 8: the app

**Agent:** Opus 5.5, high.

The option beside the search type where Relaxed applies, with its
tooltip (it can take much longer, and only matters when the relaxed path
adds moves). The progress line during the proof. The note. The e2e spec
for the solve options.

## Audit B: stages 6 to 8

**Agent:** Opus 5.5, high, a fresh agent.

A fresh agent: pauses at every phase, a folder read by an older build,
the option changed while paused, the words against what was checked.

## Step 9: decision record and docs

**Agent:** Opus 5.5, medium.

The next free decision number (0059 to 0063 are taken): the lemma, the procedure, the
measurements, what is not proven (C5). ARCHITECTURE.md's map lines and
rules for the changed files. The guide's page on Efficiency mode. This
plan's Status, and the plan moved to docs/PLAN_FINISHED/.

## Status

| Step | Status |
|---|---|
| 0 | not started |
| 1 | not started |
| 2 | not started |
| M | not started |
| 3 | not started |
| 4 | not started |
| 5 | not started |
| Audit A | not started |
| 6 | not started |
| 7 | not started |
| 8 | not started |
| Audit B | not started |
| 9 | not started |

## Open points

- **The default.** Off unless stage M shows the proof costs little next
  to the search.
- **A cap.** Stop after so many meeting points or so long, with the best
  path found and "not proven"? Decide from stage M.
- **A finished search cannot be proven afterwards.** Its folder is gone
  once the path is made. The option must be on before the meeting, so the
  player's 212 cannot be proven now; carrying the paused Optimized Paths
  search on to level 211 still could, at its full cost.
- **Ordering.** Key order is simplest. An order that tries likely +0
  points first (for example the one today's halves already found) would
  only change the time, not the result.
- **The C5 case.** Both ends met at their cuts: rare (8 Heart can only do
  it at the two edges). Growing one end one level and proving from there
  would cover it; left out unless it turns up.
