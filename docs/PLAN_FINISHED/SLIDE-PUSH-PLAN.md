# Plan: pushing a row of pieces on the Play tab

## Context

The user's idea (2026-12-05): "If there are multiple pieces in a line with
an empty spot at the end, can I drag a farther one to push multiple at a
time toward the empty spot? Probably moves would have to be counted as if
each piece was moved one at a time: it just adds a shortcut that allows
the user to make multiple moves at once."

Today a drag on the Play tab moves one group (decision 0039): at the press
the page asks `sliding.playReach` for the stops of the piece alone and of
the groups it can move as, the drag walks those stops toward the pointer
(`web/src/renderer/play/follow.ts`), and the release makes one move
`{movers, by}` (`board.ts` `finish`) that `game.ts` `made` adds to the
game, merged with the move before when the same pieces move (`canMerge`).
A piece with another touching it in the way cannot go that way at all.

**Verdict: feasible, with four corrections to the idea as stated.**
1. A push is one move per pushed *unit*, which is one per piece except
   with nested slides: a cup and everything wholly nested in it, moving
   by one distance, is one move, as the solver counts it.
2. The pieces do not all move by the same distance. Each moves by the
   push length less the gaps behind it (the distance rule below); only a
   row of touching pieces moves all alike.
3. Pieces that hook into each other without one being nested in the
   other cannot be pushed one move each: the push is refused there.
4. The answer comes from the engine (a new query, `sliding.playPush`),
   not from the renderer: AGENTS.md's "the engine is the truth". That is a
   core change, and this plan says so before any work starts.

With those, a push of k units is exactly k legal moves of the solver,
counted by the game as k moves, written as k plain moves: files, saved
games, the playback and older versions read them unchanged. The website
challenge keeps playing without it until the user decides otherwise
(open point 5).

## Terms

- **Push**: a drag that, past the last stop the dragged group can reach
  in a straight line, moves the pieces in its way ahead of it, in the
  drag's direction only (one of the four in the layer).
- **Push length** `s`: how far the dragged group moves in the push, in
  cells, from where the drag began. Only lengths past the dragged group's
  straight free run are pushes; shorter ones are ordinary stops.
- **Unit**: what moves as one move in a push: a piece alone, or a mover
  set the search itself moves as one at that moment (`playMovers` in
  `core/shapelogic/solve/sliding_play.cpp`: the piece with what is wholly
  nested in it, with partial nesting the wider group), its pieces all
  moving by one distance. The dragged unit is the group the drag already
  chose (`groupFor`, Shift choosing the carrying group first, as today).
- **Gap** `gap(R, U)`: how many cells unit R can go in the push's
  direction before one of its cells would enter a cell of unit U, every
  other piece ignored; R "pushes" U when R's way at its distance reaches
  U. Walls are not gaps: a unit whose way meets a wall ends the push
  lengths there.
- **Distance** `a(U)`: how far unit U moves in the push.
- **Interlocked**: units each of which needs the other to move first
  (a cycle of "must move before"), which no order of one move each can
  push.

## Why it is right

**What one move is.** The slide search counts one move as one mover set
going anywhere it can reach while the others stay put, round corners
included (`sliding_search.cpp`, the comment at the search's move loop:
"One move is one piece going anywhere it can reach"). The reach is
`reachableShifts` (`slide_board.cpp`): a flood of single steps through
free cells. The Play tab uses the same code (`playReach`, `playReplay`,
`movesAsOne`) and merges a piece's moves made one after the other
(`game.ts` `canMerge`), so its count is the solver's.

**The distance rule.** With `a(dragged) = s`, every other unit moves

    a(U) = max(0, max over pushers R of a(R) - gap(R, U))

found by repeating the rule until nothing changes (each value only grows
and none passes `s`, so it ends). A unit with `a(U) = 0` does not move
and is not counted.

**A worked example: a row with a gap.** One row, a wall at the right:

    [A][B][ ][C][ ][ ]|

Drag A right. A touches B (gap 0); B is one cell from C (gap 1); C has
two free cells.
- `s = 1`: a(B) = 1 - 0 = 1, a(C) = max(0, 1 - 1) = 0. Moves: B by 1,
  then A by 1: **2 moves**; C stays.
- `s = 2`: a(B) = 2, a(C) = 2 - 1 = 1. Moves: C by 1, B by 2, A by 2:
  **3 moves**, giving `[ ][ ][A][B][C][ ]`.
- `s = 3`: a(B) = 3, a(C) = 2. C by 2, B by 3, A by 3, giving
  `[ ][ ][ ][A][B][C]`: 3 moves.
- `s = 4`: C's way meets the wall: refused. The longest push is the sum
  of the gaps ahead, 3.
So the pieces move by different distances, and the farther ones (from
the dragged piece) absorb the gaps.

**The order.** The front unit (nearest the empty space) moves first, the
dragged unit last. Moving a unit forward never puts a cell in another
unit's way that its old cells were not already in (a cell of the unit's
new place in a line ahead of another unit lies further along the same
line than its old cell, so that line's way covered the old cell first).
So with pieces alone (nested slides off), picking any unit whose straight
way is free, moving it and repeating finds an order whenever one exists.
With nested slides that is not enough (Audit A, 2026-12-07): a move must
also be a group the search moves at that moment, and that is not
monotone. A piece moved early can come to lie in a group's outline, so
the group is no longer one (the case "a piece moved first must not break
a group that moves later"), or leave it, so a group forms (A and B are a
group once C has left A's outline: one move, not two). Stage 2's greedy
order missed both. So the push is found in three steps.
- *The least distances.* In any order of straight moves in the push's
  direction, each piece moving at most once, a piece moves at least what
  the distance rule gives it: a piece whose way at its distance reaches a
  cell of another would pass through that cell in its one move, before
  the other leaves it or after it arrives. Pieces that wait for each other
  (a cycle of "fills a cell of the other's way") can only go in one move,
  so by one distance: each such strongly connected set becomes one unit
  and the distances are found again. Longer ways only add waits, so every
  order's distances are at least the ones found: they are the least any
  order can give, and with them the order is all that is left to choose.
  With those distances every move's way is free once the units it waits
  for have moved, and a unit that has moved is in no way still to be
  made.
- *The search over orders.* With the distances fixed, a position is given
  by which units have moved, and a search over those sets (each answer
  kept) finds an order of the fewest moves: at each set, every group the
  search moves as there that is whole units still to move, all of one
  distance, whose straight way is free. Ties go to a group of several
  pieces, then the pieces' order. Two reductions keep it small and keep
  the fewest moves. A piece that at no time lies in a hole of another's
  outline or holds one in its own (free) goes as soon as its way is free:
  it changes no group, and moving it early blocks nothing, so some order
  of the fewest moves does so. And units that cannot change each other's
  moves (none in another's way, none holding another; pieces that stay
  join the parts they touch) are searched apart, the dragged unit's part
  last, since every unit pushed goes before the dragged one; their moves
  are then made in turn by the same tie rule. On every board tried a part
  needed at most 7 states; past 500 the search takes the first move it
  finds at each state, which keeps the push legal but no longer surely
  the fewest (only on boards made for it, such as a deep cup holding a
  dozen loose pieces and one that blocks the cup's group: about 6 ms a
  length then, release build).
- *When no order gives them.* The first cycle made one unit that a larger
  group, where the push starts, holds with whole units besides becomes
  the smallest such group, its pieces then moving by one distance, and
  the search runs again; with none, the length is refused as interlocked.
  Then a piece goes farther than it is pushed, on purpose: no order of
  one move per unit gives the least distances.
- *Rigid cycles.* A cycle made one unit moves by the larger distance of
  its pieces. P in a cup's mouth with a cell to spare (`KP.K` over
  `KKKK`), dragged right by 2: P's way gives the cup 1, but the cup needs
  P gone first and P the cup, so they go as one move by 2, the cup a cell
  farther than the distance rule alone would give it. A piece goes
  farther than it is pushed only in these two cases.
- *The refusals.* "A piece would be pushed into a wall" when the distance
  rule meets a wall, or when pieces that must go together and could (they
  lie in one group where the push starts) would; "the pieces are
  interlocked" otherwise.

**Each step is one solver move.** Each step moves one unit in a straight
line through free cells, so its shift is in `reachableShifts`, and the
unit is a mover set at that moment (checked with `movesAsOne` at the
position the step starts from). The units of a push are distinct, so no
two of its steps merge; the push adds k moves to the game, less one when
its first step merges with the move before it (the same pieces: the
solver's rule too, and a piece put back where its move began takes that
move off). Dragging the pushing piece again straight after merges with
the push's last step, as any move does.

**Nested slides.** Two things make a push one move per unit, not one per
piece:
- *Cycles become groups.* A piece in a cup's mouth pushed into the cup's
  far wall needs the cup to move first, and the cup needs the piece to
  move first: they are one unit, moved as a group the search moves at
  that moment; with no such group the push is refused.
- *Groups carried whole.* A group whose pieces all move by one distance
  can be one move, whether it is a group where the push starts or forms
  during it; the search over orders takes the fewest. Without carrying a
  push can cost 2 moves where the solver needs 1 (14 of 1,479 random
  nested pushes in the scripts below).
They do not make the count the solver's fewest in every case (Audit A's
F2(c)): the game can reach a push's end in fewer moves with a move that
is no step of a push. `.AAA..` over `.CDA..` over `.BDA..` over `.AAA..`,
nested slides, B dragged right by 1: the push is A, D, B (3 moves); the
game moves the whole cup and what it holds right by 1, then C back by 1
(2). A push moves its pieces forward only, each once, so it cannot do
that.

**Where the idea breaks: interlocked pieces.** A bar with a tooth
hooked into a hook-shaped piece, neither nested in the other by
`outlineOf`:

    A A A B
    B . A B
    B B B B

Pushed right by 1: B by 1, then A by 1, 2 moves. Pushed by 2: B can
only go 1 before its left tooth meets A's tooth, and A cannot move until
B does: B, A, B, A, 4 moves for 2 pieces. The push is refused at length
2 ("the pieces are interlocked: they cannot be pushed one move each").

**What does not need a special case.**
- Pieces of different sizes, a space only partly free, a 2-cell-tall
  piece pushing two stacked pieces: the units pushed are found cell by
  cell, so a piece beside the line is pushed when the dragged one's way
  meets it, and a wall in any pushed unit's way ends the lengths there.
- A pushed piece that could also slide sideways: a push moves pieces
  along its direction only.
- Grids: sliding exists on the cubic grid only, four directions in a
  layer (`slide_board.h` `kDx`, `kDy`); the Play tab sends `verticalMoves`
  off. The Tilted Square mode is a packing mode with no sliding play.
  Optimized paths and their stop grid play no part in a game (decision
  0039), so there are no steps larger than a cell.

**Measured** (throwaway Python ports of `reachableShifts`, `nestedGroup`,
`outlineOf` and `movesAsOne`, 2026-12-05; stage 1 copies them to
`tmp/slide-push/`):
- `push_check.py 20000 2`: 20,000 random boards (3 to 7 by 2 to 6, a few
  wall cells, 2 to 7 pieces among bars, squares, L, S and Z, U and C cups
  and a large C), every piece, every group it moves as, every direction,
  every length past its free run, nested slides off and on: 469,923
  lengths tried, 437,984 ending at a wall, 30,053 pushes made, **every one
  replayed as legal solver moves** (each step `movesAsOne` and in the
  reach), 0 merges inside a push, 1,886 refused as interlocked, 305
  needing a cycle made a group, 5,466 (18%) with pieces moving different
  distances, at most 5 units.
- `bfs_check2.py`: for each push of 2 moves or more, a breadth-first
  search of the solver's moves for a shorter way from the start to the
  push's end. Nested slides off: 0 of 1,479 had one. Nested slides on,
  pieces pushed one at a time: 14 of 1,479 had one (a cup and its
  contents moved as two moves).
- `push2.py`: with whole nested groups carried as one move: 1,475 nested
  pushes, 0 illegal steps, **0 with a shorter way**.

So a push's count is the fewest among the orders of one move per unit
that give its end, at the least distances such an order can give.
Without nested slides that is also the fewest moves the solver needs
between the two positions (a move moves one piece, and each pushed piece
must move); with nested slides the game can sometimes do it in fewer with
a move that is no push step (F2(c) above; about 2 lengths in a thousand
on Audit A's random nested boards). It is never fewer than the solver
needs: the count is of real moves.

**Measured again after Audit A** (2026-12-07; the auditor's oracle
`push_audit.cpp`, a scratch tool beside the engine: on each board every
group, each direction, plain, nested and partial rules, each length
replayed by `playReplay`, its count against a search of the game's
groups over orders of one move per unit to its end, its distances
against the least ones, each refused length against that search at its
least distances and against a search letting pieces go farther): six
seeds of 10,000 random boards with pieces put into the holes of others
(1.95 million `playPush` calls, 415,000 lengths), 20,000 boards of the
property test's shapes, and positions of the 32 one-layer sliding
fixtures: 0 illegal pushes, 0 refusals an order of one move per unit
contradicts, 0 counts above the fewest such order, 0 pieces carried
farther than such an order needs. Every call's lengths and refusal
reason are stage 2's; only the moves changed where the audit found them
wrong. What remains is F2(c), outside the claim. A `playPush` call on the
fixtures takes 0.0071 ms on average and 0.25 ms at most in the release
build (0.0066 and 0.14 ms before).

**One thing the count cannot hide.** Sliding a piece up to the row in one
drag and pushing in a second counts the piece twice (A, then B, then A
again); doing it in one drag counts it once, as the push's last step.
That is the game recording what was done, as today.

## Design

1. **The engine query.** `sliding.playPush {problem, places, rules,
   movers, direction}`, where `movers` is the dragged group (it must be a
   mover set at `places`) and `direction` one of the four in the layer.
   The reply has, for each push length past the group's straight free
   run, in order: the length and its plain moves (`{movers, by}`, front
   unit first) with, for each move, whether the position after it is the
   goal; then, for the first length refused, the reason ("a piece would
   be pushed into a wall", "the pieces are interlocked: they cannot be
   pushed one move each"). It changes nothing. Before answering, the
   engine replays every list it gives through `playReplay`'s own checks
   (an `SL_ASSERT` that each step is legal), so a wrong answer cannot
   reach the page.
2. **Units and distances** as in "Why it is right": pieces alone; a cycle
   one unit, by one distance; the least distances; a search over orders
   for the fewest moves, any group the search moves as at each moment
   whose pieces move by one distance being a move; when no order gives
   the least distances, a cycle made the smallest group holding it where
   the push starts, else refused; ties broken by groups of several pieces,
   then the pieces' order, so the answer is the same every time.
3. **When the page asks.** At the press, beside `sliding.playReach`, once
   for each direction the chosen group could be pushed (or once at the
   moment the drag first passes its last straight stop: stage 3 measures
   which feels immediate). The page computes no rule: it only draws what
   the engine gave.
4. **The gesture: automatic past the end.** A drag that runs straight
   along one axis from where it began and goes more than half a cell past
   the chosen group's last straight stop becomes a push: every pushed
   piece is drawn moving to its place for that length, and a badge says
   "Push 3 pieces: 3 moves". Pulling back cancels the push and gives the
   ordinary drag back. When the pointer can still go on by an ordinary
   stop (round a corner), the ordinary drag wins. Shift keeps its
   meaning (carry first). Touch works the same way: no key is needed. A
   Play tab button turns pushing off ("Push Rows", on by default; the
   setting kept with the other Play buttons' settings).
5. **Committing.** On release the k moves go through `made` one by one
   (merges exactly as now) and the game is shown once; the status line
   says "Pushed 3 pieces: 3 moves". Undo and Redo take one move at a time,
   as the count, the playback bar and its slider do.
6. **Nothing saved changes.** The moves are plain moves: the `.slmoves`
   format stays at version 1, the saved games in `<play>` are the same
   text, `playReplay` and the playback read them as any others, and an
   older version opens them unchanged.
7. **The challenge page keeps playing without pushes.** `PlayBoard` offers
   pushing only when its host provides a `pushes` answer; the challenge's
   host (`web/src/challenge/host.ts`) does not, so nothing there changes.
   Stage 5, only if the user wants it, adds it (open point 5).
8. **Docs.** The guide's `play-tab.md` (a "Pushing a row" section), an
   amendment to decision 0039, `docs/API.md` regenerated, the Play row of
   `docs/webui-spec.md`'s key table, and `docs/ARCHITECTURE.md`'s map and
   rules where a file or an invariant changes.

## Rules for every stage

1. **Work only in the worktree** `/Users/colin/git/shapelogic/feature_slide-push`
   (branch `feature/slide-push`), made by stage 1. Never edit the main
   checkout (`/Users/colin/git/shapelogic/shapelogic`): the user's app runs
   from it, and saving under `web/src/renderer` there reloads its open
   window. Never read or write outside `/Users/colin/git/shapelogic/` and
   the agent's own scratchpad, except stage 1's copy from the scratchpad
   named there.
2. Every engine or CLI run sets `SHAPELOGIC_SLIDE_DIR` to a scratch
   folder of its own; nothing touches the user's cache folder or saved
   searches.
3. American English; "the user" in repo files, never a person's name; the
   engine's addition ready as its own commit before the front end's
   (`Engine: sliding.playPush`), following api/README.md's "Adding a
   method", then `just app-gen`; `docs/ARCHITECTURE.md` edited in place.
4. Tests are the ones a stage touches, never `just gate`, `just test-all`,
   all of `just test-asan` or the whole e2e suite: the sliding unit cases
   (`build/dev/tests/sl_tests "[sliding]~[slow]~[.]"` and the new `[push]`
   cases, slow ones included), ASan on the new cases, `ctest --preset dev
   -R "^(contract|api-docs)"`, `just regress --tier sliding` (it must not
   change: the search is untouched), `just check` on the changed C++
   files, `just app-check`, `just app-test` (with the release engine
   built), and `npx playwright test tests/e2e/play.e2e.ts` in `web/` after
   `npm run build`. Tell the user each run's expected time first
   (docs/TEST-SUITES.md).
5. New C++ cases carry `[sliding][play][push]`; new web tests sit beside
   the play ones (`web/tests/unit/renderer/play.test.ts`). Each new case is
   shown to fail without the change it covers where practical, and the
   report says which.
6. Each stage ends ready to commit, with the message given: no commit
   until the user asks (CLAUDE.md).
7. A stage that turns out much bigger than written, or needs a change this
   plan does not name, stops and says so.

## Who runs each stage

| Step | Model | Reasoning | Why |
|---|---|---|---|
| 1 Worktree and scratch | Opus 5.5 | low | Commands only: a worktree, a branch, a copy. |
| 2 Engine: `sliding.playPush` | Opus 5.5 | high | New code along lines that are there (`playMovers`, `reachableShifts`, `movesAsOne`), with the care in the cycles, the nested groups and the property test that proves them. |
| **Audit A** (stage 2) | Fable 5.2, a fresh agent | high | Judges the argument against the code, independently of the writer: a wrong push is a wrong count, which no other test would notice. |
| 3 The Play tab | Opus 5.5 | high | The drag's interplay (ordinary stops first, the half cell, cancel by pulling back, Shift, touch) is subtle UI work in a few touch points. |
| 4 e2e, guide, decision | Fable 5.2 | medium | One spec and writing in the repo's style from what the stages recorded. |
| 5 The challenge (only if the user wants it) | Opus 5.5 | high | A port of the push into the challenge's rules with the parity test extended: the drift risk decision 0051 guards against. |

Fixes after the audit go to a new agent of stage 2's model and reasoning,
never to the auditor or the writer.

## Status

- [x] Stage 0: this plan
- [x] Stage 1: worktree and scratch — Opus 5.5, low
- [x] Stage 2: engine: `sliding.playPush` (core, engine, API, tests) — Opus 5.5, high
  (2026-12-05; not committed). As planned, with one change to "The order":
  among the units whose way is free, a unit of several pieces goes before
  a piece alone (then the pieces' order), and a unit of several pieces
  moves only while it is still a group the search moves. With the pieces'
  order alone, a piece moved first can come to lie in a carried group's
  outline, so the group is no longer a mover set and the push is refused
  though an order exists (the case "a group moves before a piece can enter
  its outline"). A cycle becomes the smallest group, where the push starts,
  that holds a strongly connected set of waiting units and carries from
  one of them. 13 `[push]` cases (12 by hand, one property test of 2,000
  random boards, `[slow]`, about 9 s in the dev build: 3,953 pushes, 3,687
  checked against a breadth-first search, none with a shorter way). Shown
  to fail: without carrying (58 fewest-moves failures, and the carried
  cases), without cycle grouping (the cup's mouth case refused), without
  groups first (the outline case refused).
- [x] Audit A: stage 2 — Fable 5.2, a fresh agent, high
  (2026-12-07). No-go, fixed by a new agent (Opus 5.5, high) the same day.
  The audit found: a push refused as interlocked though an order of one
  move per unit makes it (a piece moved first entered a group's outline,
  F1); counts above the fewest such order (a group forming during the
  push not carried, F2(a); of two overlapping groups only one tried,
  F2(b)); pieces carried farther than pushed though an order without it
  exists (F3); the claim of the solver's fewest moves false with nested
  slides (F2(c)); and a property test that could see none of it (F4).
  The fix: the least distances (the distance rule, cycles made one unit
  and the distances found again), then a search over the orders that give
  them for the fewest moves, any group the search moves as at each moment
  being a move, with free pieces moved at once and parts that cannot
  change each other's moves searched apart (a cap of 500 states a part);
  the old contraction into the smallest group where the push starts only
  when no order gives the least distances ("Why it is right", "The
  order"). The claims narrowed to the fewest among orders of one move per
  unit (here, `sliding_play.h`, `api/sliding.json`, `docs/API.md`). The
  challenge's port (`rules/play.ts`) follows, decision 0051's amendment
  says so. Tests: 6 new `[push]` hand cases (the auditor's boards, the
  rigid cup, the parts' order); the property test rewritten (3,000
  boards, half of them pieces nested in others' holes; each length's
  count against a search of the game's groups over orders of one move per
  unit, its distances against the least ones, each refused length against
  that search; about 7 s in the dev build, 12,665 pushes, 2,141 refusals
  checked); 6 TypeScript cases. Shown to fail on stage 2's engine: F1,
  F2(a), F2(b), F3's second board and the property test (and the outline
  case, whose order changed: the free piece C now goes as soon as its way
  is free). Measured as "Measured again after Audit A" says.
- [x] Stage 3: the Play tab (front end) — Opus 5.5, high
  (2026-12-05; not committed). As planned, with these choices. The page
  asks `sliding.playPush` when the pointer first passes the end of the
  chosen group's straight run, once per group and direction for the drag,
  not at the press: a call takes about 0.07 ms in the engine (0.3 ms at
  most on the Klotski fixture, release build), so the answer is there long
  before the pointer has gone the half cell a push needs, and an ordinary
  drag costs no extra calls; a drag let go while a push is asked waits for
  the answer (a quick flick pushes). Past the end the pieces are drawn
  between lengths as `slide` draws them between stops (no jump at the half
  cell), a length counting once the pointer is more than half a cell past
  the one before. When no group can step that way (the dragged piece
  touches the row), the push takes the group the drag would try first (the
  piece alone; with Shift the carrying group). `BoardHost` gained
  `pushes(movers, direction)` and `pushed(moves, solved)`, not
  `pushes(piece, movers)`, since the direction is known when it asks.
  Refusals show nothing (nothing moves, no badge): a reason on every drag
  that overshoots into a wall would be noise. Push Rows is kept across
  sessions as the setting `playPushRows` (prefs.ts, no row in the settings
  dialog, as `imageSnap`); the other Play buttons are kept only for the
  session. Its label says what a click does, as its neighbors' do:
  "Stop Pushing Rows" while on, "Push Rows" while off. The badge reads
  "Push 3 pieces: 3 moves" (", the goal" when the length ends on the goal),
  the status line "Pushed 3 pieces: 3 moves"; `#playBoard[data-push]` holds
  the moves while a push is drawn, for stage 4's spec. 7 new unit tests
  (the challenge host has no `pushes`), one engine test
  (`tests/engine/play-push.test.ts`); a scratch e2e check (not kept) pushed
  the plan's worked example row, pulled back, went off the axis, let go
  on the goal, undid and redid one move at a time, turned Push Rows off.
- [x] Stage 4: e2e, guide, decision 0039 amended — Fable 5.2, medium
  (2026-12-07). As planned, except that the decision says the challenge
  page has the push too (stage 5, decision 0051), not that it is left
  without it. The spec (`play.e2e.ts`, a row `[A][ ][B][C][ ][ ]`): A
  dragged two cells pushes B and C (the badge, pulled back and out again,
  3 moves, the status line), Undo three times, Redo, the exported file's
  three moves of one piece each; the row pushed on to the wall, then a
  push there refused; Push Rows off, the same drag one move to the row,
  and on again. A drag straight after Reset must wait for the pieces to
  glide back (Reset sets no `data-anim`): the spec waits for the piece's
  place. No screenshot in the guide. Every stage and Audit A done: the
  plan moved to `docs/PLAN_FINISHED/`.
- [x] Stage 5: the challenge page (the user said yes to open point 5) — Opus 5.5, high
  (2026-12-05; not committed). As planned. `pushAt` (and `push` of places)
  in `rules/play.ts` ports `playPush` and its `Pusher` with stage 2's order
  rule (groups of several pieces first, and only while they move as one);
  it gives no `solved` marks, as `reach` gives none, and works on copies of
  the position. The page always pushes (no Push Rows button);
  `challengeHost` answers `pushes` and `pushed`, and the page logs a push
  as k move actions made at one moment (`page.ts`'s `actAll`); a move that
  gives the goal ends the game there, so the push's later moves are not
  made. The claim about `progress.ts` holds: `act` logs a move at
  `max(now − t0, last + MIN_MOVE_MS)`, and the Worker's `tooFast` refuses
  only a gap under `MIN_MOVE_MS`, so a push's moves 100 ms apart pass; no
  format or Worker change, and `npm run cpu` was not run (`verify` is
  unchanged). The parity test pushes two pieces at every step (a generator
  of their own, so the games are unchanged), each group, each way: 205,696
  pushes agree with `sliding.playPush`, refusals word for word, every
  move's goal verdict with its `solved` mark (the file 18 s to 32 s, `just
  app-test` 64 s). 11 unit cases (the engine's `[push]` hand boards within
  the subset, refusals, nothing changed), `pushAt` in the cut-off check, a
  progress case (a push's log verified, and refused 1 ms closer), stage
  3's host test now saying the challenge host pushes, and a submit spec
  (the badge, a 5-move solve with a push recorded, its moves 100 ms apart).
  Shown to fail: without groups first, without carrying, without cycle
  grouping (unit cases), and the first two in the parity test. The badge's
  `--fs` is set (0) in `challenge.css`. Decision 0051 amended.

## Stage 0: this plan

Written on 2026-12-05 from a read-only study of the Play tab, the slide
search's moves, the challenge's rules, record and Worker (decisions 0039,
0051, 0052), and the scratch checks in "Why it is right". It sits in
`docs/PLAN_REVIEW/` on main; the worktree made from main holds it at the
same path, where the later stages keep its Status.

## Stage 1: worktree and scratch

**Work.**
- From main, make the branch and its worktree:
  `git -C /Users/colin/git/shapelogic/shapelogic worktree add /Users/colin/git/shapelogic/feature_slide-push -b feature/slide-push main`.
- Copy the scratch checks into the worktree's `tmp/slide-push/` (git
  ignores `tmp/`): `push_check.py`, `bfs_check.py`, `bfs_check2.py` and
  `push2.py` from
  `/Users/colin/git/shapelogic/shapelogic/tmp/slide-push/` (the main
  checkout's git-ignored copy).
  If that folder is gone, say so: stage 2 writes its own property test
  anyway, and "Why it is right" says what the scripts did.
- Run `python3 -I tmp/slide-push/push_check.py 2000 1` once there to see
  it works (a few seconds).
- Build in the worktree: `just build` (dev) and `just build release`
  (the release engine `just app-test` uses), and `just app-install`.
- From here on every stage works only in
  `/Users/colin/git/shapelogic/feature_slide-push`, never in the main
  checkout.

**Tests.** None beyond the builds and the script's run.

**Done when.** The worktree is on `feature/slide-push` at main's head,
builds, holds the plan and `tmp/slide-push/`.

**Commit message.** `Slide push 1: the plan` (only the plan's copy in
`docs/`; `tmp/` is ignored).

## Stage 2: engine: `sliding.playPush`

**Work.**
- `core/shapelogic/solve/sliding_play.h`: `PlayPushLength {int by;
  std::vector<PlayMove> moves; std::vector<bool> solved;}`, `PlayPush
  {std::vector<PlayPushLength> lengths; std::string refused;}` and
  `Result<PlayPush> playPush(puzzle, problem, places, movers, direction,
  rules)`, each with its doc comment. InvalidArgument for places that are
  no position, movers that are no mover set there, or a direction off the
  layer.
- `sliding_play.cpp`: the push as "Why it is right" has it, on the
  `PlayBoard` the other queries use: the units (pieces alone, the dragged
  group as one), the distances by the rule repeated to a fixed point, a
  wall in any unit's way ending the lengths, the greedy front-first order
  (ties by the pieces' order), a stuck set made the smallest mover set
  holding it or else refused as interlocked, then whole nested groups
  moving one distance carried as one move and the order made again. The
  lengths start past the dragged group's straight free run and end at the
  first refused one, whose reason is `refused`. Every list is replayed
  through the same checks as `playReplay` (`movesAsOne`, the reach) under
  `SL_ASSERT` before it is returned. In-layer only (`verticalMoves`
  ignored for the push, as the page sends it off).
- `engine/methods_sliding.cpp`: the method; `api/sliding.json`: its
  schema (summary in the style of `playReach`'s); `python3
  api/gen_api_md.py`; a contract call in `tests/contract/test_engine.py`
  that succeeds; `just app-gen`.
- `docs/ARCHITECTURE.md`: the solve module's map line for
  `sliding_play.cpp` names `playPush`; the engine's line names the method.

**Tests** (`tests/unit/solve/test_sliding_play.cpp`,
`[sliding][play][push]`):
- By hand, each board drawn as a picture: a row of three touching single
  cells into two free cells (lengths 1 and 2, three moves each, all
  moving alike); the row with a gap of the worked example (2, 3, 3 moves;
  length 4 refused at the wall; the distances 1/1, 2/2/1, 3/3/2); a
  2-cell-tall piece pushing two stacked pieces, and the same with one of
  them blocked by a wall (refused); pieces of different widths; the
  interlocked bar and hook (length 1 two moves, length 2 refused as
  interlocked); with nested slides, a piece in a cup's mouth pushed into
  the far wall (one group move), a cup and its contents pushed by a piece
  behind (carried as one move), cups in cups; with partial nesting the
  wider group; a goal reached at a push's last step and one passed in the
  middle (the `solved` flags per move); refusals for bad places, movers
  that are no group, a vertical direction.
- A property test (`[slow]` when over a second): random small boards
  from a fixed seed (the shapes of `tmp/slide-push/push_check.py`), every
  piece, each group it moves as, every direction, nested slides off and
  on: every list `playPush` gives replays through `playReplay` with no
  error, ends with the dragged group moved by the length, has no two
  steps with the same movers, and its count equals the fewest moves a
  breadth-first search of the solver's moves (`playReach` at each
  position, bounded at the push's count less one) needs between the two
  positions, on boards of at most five pieces.
- Shown to fail: without the nested-group carrying (the fewest-moves
  check fails on a cup), and without the cycle grouping (the cup's mouth
  case is refused).

**Done when.** All the above pass; `just regress --tier sliding` is
unchanged; `just check` is clean on the changed files; the contract and
`api-docs` tests pass; nothing else in the engine changed.

**Commit message.** `Engine: sliding.playPush, a push of a row of pieces as one move per unit`

## Audit A: stage 2

**Who.** A fresh Fable 5.2 agent at high, told nothing of stage 2's
report. It asks for findings only.

**What it checks.**
1. **The argument.** "Why it is right" read against the code: the
   distance rule, the greedy order's completeness (the claim that moving
   a unit forward never blocks a way it did not already block), each step
   being one solver move, the cycle grouping and the carrying of whole
   nested groups. For each claim: true as written, true with a condition
   the plan misses, or false.
2. **Break it.** New boards, not the tests' seed: at least 2,000 random
   boards and the sliding fixtures under `tests/data/` that are played on
   one layer, through a scratch test or the engine: every push legal,
   none counting more than the fewest moves, no length refused that a
   one-move-per-unit order could make.
3. **Partial nesting.** Whether the wider group can make a cycle grouping
   choose a set that leaves a partly nested piece behind, and what the
   push then does.
4. **The tests fail when they should.** For three of the new cases chosen
   by the auditor: undo the change each covers in a scratch copy and see
   it fail.
5. **Nothing else changed.** `playReach` and `playReplay` give the same
   answers (the challenge parity test still passes in `just app-test`).

**Verdict.** Go, go with fixes, or no-go. A claim found false is a no-go
until the plan or the code is corrected.

## Stage 3: the Play tab

**Work.**
- `web/src/renderer/play/board.ts`: `BoardHost` gains an optional
  `pushes(piece, movers)`; the drag asks it beside `reach` (or when the
  drag first passes its last straight stop: measure which shows the push
  without a wait, and say which was chosen); in `step`, when the pointer
  runs straight along one axis more than half a cell past the chosen
  group's last straight stop and no ordinary stop leads on, the push's
  length nearest the pointer is drawn: every pushed piece at its place
  for that length, part of the way as `slide` does today, and the badge;
  pulling back below the threshold gives the ordinary drag back; `finish`
  hands the push's moves to the host. No push when the host has no
  `pushes`.
- `web/src/renderer/play/follow.ts`: the pure parts (whether the pointer
  is past the end on one axis, the length nearest it), so the unit tests
  run them without a DOM.
- `web/src/renderer/play/sliding.ts`: `pushes` calls `sliding.playPush`
  with the page's rules (`readOptions`), and the host's commit makes the
  moves through `made` one by one and shows the game once.
- `web/src/renderer/play/game.ts`: a `madeAll(g, moves, solved)` that is
  `made` applied in turn (no new rule).
- `workspace.ts` / the Play buttons: "Push Rows" on by default, its
  setting kept with the other Play buttons'; the status line's "Pushed 3
  pieces: 3 moves"; the badge's CSS in `board.css` with the theme's
  tokens.
- `docs/ARCHITECTURE.md`: the web map lines of the files changed.

**Tests.**
- `web/tests/unit/renderer/play.test.ts`: the pure helpers (past the end
  or not, along the other axis, the half cell, back below it); `madeAll`
  merging with the move before and dropping a merged move of no
  distance; a push off when the host has none.
- `web/tests/engine/`: one test against the release engine that a push's
  moves replay through `sliding.playReplay` and that its count is what
  the page shows.
- `just app-check`, `just app-test`; `npx playwright test
  tests/e2e/play.e2e.ts` still passes (the drag without a push unchanged).

**Done when.** On a Klotski-like fixture a straight drag past a touching
row pushes it, the count rises by the units, Undo takes one move back,
the export holds plain moves; an ordinary drag behaves as before; the
challenge page is unchanged (`just challenge-e2e` not needed: its host
has no `pushes`, and a unit test says so).

**Commit message.** `Slide push 3: a straight drag past the end pushes the row ahead (Play tab)`

## Stage 4: e2e, guide, decision

**Work.**
- `web/tests/e2e/play.e2e.ts`: one spec: a push of three pieces with the
  mouse (the badge, the count +3, Undo three times back to the start,
  Redo, Export's file read back with three plain moves), a push refused
  at a wall (nothing moves), Push Rows off (the drag stops at the row).
- `site/src/content/docs/docs/play-tab.md`: "Pushing a row": what to
  drag, the badge, that each pushed piece counts as a move (a cup with
  what is in it as one, with nested slides), that pulling back cancels,
  that Undo goes back a move at a time, that sliding up to the row in one
  drag and pushing in another counts the piece twice, Push Rows; the
  screenshot only if the user wants one.
- `docs/decisions/0039-playing-a-sliding-puzzle.md`: an amendment, "A
  push of a row" (2026-12-…): the query, the units and the distance rule,
  the refusals, k plain moves, the challenge left without it and why.
- `docs/webui-spec.md`: the Play row of the key and gesture table.
- This plan's Status and Done lines.

**Tests.** The new spec three times in a row (a flaky test is a bug of
the work); `just site-build` for the guide's links (tell the user its
time first).

**Done when.** The spec passes three times; the guide builds; the
decision and the spec read true against the code.

**Commit message.** `Slide push 4: the guide, decision 0039 amended, an e2e spec`

## Stage 5: the challenge page (only if the user decides so)

Not part of the plan unless the user answers open point 5 with yes.

**Work.**
- `web/src/challenge/rules/play.ts`: `pushAt`, a port of `playPush`
  (cited at the top, as the file's other functions are), within the
  challenge's subset (one layer, whole nesting).
- `web/tests/engine/challenge-parity.test.ts`: at every step of its games,
  the pushes of a few pieces compared with `sliding.playPush` (lengths,
  moves, refusals, word for word); `web/tests/unit/challenge/rules.test.ts`
  the hand boards.
- `web/src/challenge/host.ts`: `pushes` answered from `pushAt`; the page
  logs a push as k move actions. `progress.ts` `act` already logs each
  move at least `MIN_MOVE_MS` (100 ms) after the action before, so the
  Worker's `tooFast` passes and no format or Worker change is needed; the
  cost is that the logged times run ahead of the clock by (k − 1) × 100 ms
  until the player pauses, which a timed solve's 5 s slack (decision
  0052) absorbs unless some 50 pushed moves come without a pause.
- Decision 0051 amended: the push in the port, its parity cases.

**Tests.** `just app-test` (the parity test), `just challenge-e2e` (tell
the user its time first), one new challenge spec pushing a row; `npm run
cpu` in `site/challenge-api/` is not needed (`verify` is unchanged), and
the report says so.

**Done when.** Parity holds on every board of the test; the page's push
is recorded and accepted by the specs' API.

**Commit message.** `Slide push 5: the challenge page pushes rows too`

## Open points

1. **Automatic past the end, or only with a key held?** Shift already
   chooses the carrying group, and touch has no keys. *Recommended:*
   automatic past the end with the half-cell threshold, the preview of
   every pushed piece and the badge, so nothing happens unseen; Push Rows
   turns it off for those who want the old drag.
2. **Undo a push as one step, or a move at a time?** One step needs marks
   in the game that no file keeps, and differs from the playback and the
   challenge's log, where Undo is one move. *Recommended:* a move at a
   time, matching the count.
3. **Interlocked pieces: refuse, or split into more moves?** The bar and
   hook would take B, A, B, A. *Recommended:* refuse with the reason; the
   user can make those moves by hand, and a push that silently counts
   more moves than pieces would surprise.
4. **Pushes only straight from where the drag began, or also from a stop
   after a corner?** *Recommended:* straight only at first; from a corner
   the dragged piece's one move would be its route plus the push, which
   is legal but harder to show and to explain.
5. **The challenge page?** It plays by a TypeScript port held to the
   engine by the parity test; a push there needs a port of `playPush` and
   new parity cases, no change of the record or the Worker, and makes the
   logged times run slightly ahead of the clock. Ranking is unaffected: a
   push makes moves faster, not fewer. *Recommended:* not now; stage 5
   later if the user wants it.
6. **A push that passes through the goal?** A middle step of a push can
   give the goal and the last step take a piece off it again; the `solved`
   flags are there for every step. *Recommended:* make every move, as the
   drag asked, and say "Solved!" only for the position shown; the badge
   marks a length whose end is the goal, as the drag's stops are marked
   today, and Undo shows the middle position.
