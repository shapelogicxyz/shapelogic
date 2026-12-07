# 0051: The challenge's play rules in TypeScript

**Status:** accepted; amended 2026-12-05 (a push of a row, below) and
2026-12-06 (nested slides off, below);
`web/src/challenge/rules/board.ts` (`boardOf`,
`positionOf`, `startPosition`, `movePieces`, `isGoalPosition`),
`web/src/challenge/rules/play.ts` (`reach`, `checkMove`, `isGoal`, `replay`,
`reachAt`, `checkMoveAt`, `replayFrom`, `nestedGroup`, `REFUSALS`, `push`,
`pushAt`, `PUSH_REFUSALS`), `web/src/challenge/host.ts` and
`web/src/challenge/page.ts` (the push on the page),
`web/src/challenge/snapshot.ts` and `web/tools/challenge-snapshot.ts` (what
a snapshot can hold), `web/tests/engine/challenge-parity.test.ts`,
`web/tests/unit/challenge/rules.test.ts`, `web/tests/helpers/pictures.ts`,
`web/tools/challenge-replay-time.ts`; the plan is docs/PLAN_FINISHED/CHALLENGE-PLAN.md

## Context
The website's challenge (docs/PLAN_FINISHED/CHALLENGE-PLAN.md) is a page on which a
visitor plays one board of Minoru Abe's 8 Heart, and a Cloudflare Worker
that checks every recorded solve move by move before it is listed. Both
need the rules of a sliding game played by hand: where one move can take a
piece, with what it carries; whether a move can be made; whether a
position is the goal.

Those rules live in the engine (decision 0039: `sliding.playStart`,
`playReach`, `playReplay`, the slide search's own code), and AGENTS.md
says the UI never computes what the engine can answer. But here there is
no engine to ask:

| Option | Size in a Worker | Drift from the app's rules | Verdict |
|---|---|---|---|
| The engine as WebAssembly (the demo's build) | 7 MB, over the free plan's Worker size limit; and 7 MB for a page that plays one board | none | no |
| A small WebAssembly of `playReplay` alone | unknown until built: it pulls in the slide search, the XML reader, zlib | none | the fallback |
| The command line program | cannot run in a Worker | none | no |
| The rules in TypeScript, one module for the page and the Worker | 6 KB minified, under 3 KB gzipped | guarded by a test against the engine | **chosen** |

## Decision
**One TypeScript module is the rules of the page and of the server.**
`web/src/challenge/rules/` is platform-free (no DOM, Node or Cloudflare
types; ESLint holds it to that): the page answers a drag with `reach` and
the Worker verifies a record with `replay`, so whatever the page lets a
player do the server accepts, and nothing else.

**It is a port, not a second set of rules.** Each function is the
engine's, read from the code and cited at the top of the file:

- `nestedGroup`: a piece and everything nested inside it, repeated inward
  (`slide_board.cpp`). A piece is nested when all its cells lie in the
  outline of a piece of the group: that piece's cells and every empty cell
  with cells of it on both sides in the same row or the same column
  (`outlineOf`), so the inside of a pocket, open or closed. The outer piece
  comes first, then what each member holds in the pieces' order.
- `reachAt` (`playReach`): the piece alone; with what is nested in it, when
  anything is; then the groups of the pieces it is nested in, smallest
  first, their movers starting with the outer piece. Each group's stops
  are `reachableShifts`' flood, a step at a time in the engine's order of
  steps, so nearest first and in the engine's order.
- `checkMoveAt` and `replayFrom` (`playReplay`, `movesAsOne`): the movers
  are pieces of the problem, each once; the move goes somewhere; they are a
  group that moves as one, in any order; the shift is one they can reach.
  The refusals are the engine's, in its order and word for word
  (`REFUSALS`). One is the port's own: a shift that is not whole cells,
  which the engine's API refuses before its rules see it.
- `isGoalPosition` (`GoalCheck`): every copy of a shape with goals fills
  one (any copy on any goal); of a shape with fewer goals than copies,
  exactly as many copies as it has goals; a piece without a goal ends
  anywhere; never without goals.
- `positionOf` (`layoutRefusal`): places are a position when there is one
  for each piece, every cell on the floor and no cell covered twice.

A position is a corner for each piece, as decision 0039 has it. The page
gets no `solved` marks on its stops (they would point at the winning
drop): it asks `isGoal` of the position a move gave.

**The subset is what a snapshot can hold.** The port covers one layer, no
variable cells, whole nesting (nested slides on, partial nesting off) and
no vertical moves, and the snapshot tool (`web/tools/challenge-snapshot.ts`)
refuses a problem outside that, a goal that is no whole piece, and more
goals than copies. So the port has no code for the engine's other cases
rather than untested code for them.

**The engine stays the truth; a test holds the port to it.**
`web/tests/engine/challenge-parity.test.ts` (in `just app-test`, against
the release engine) plays seeded random games of 150 moves and compares, at
every step, every piece's reach with `sliding.playReach` (the groups, their
movers and their stops, in order) and every stop's verdict with its
`solved` mark, then the replay of the game with `sliding.playReplay` (the
place of the first move refused, its words, whether the end is the goal),
and the same for three mutations of it: a wrong shift, a group without a
nested piece, a move through a piece. Some games start from the goal, the
copies either way round, so the verdicts are not all "no". It plays:

- every challenge board, ten games each (five each on the boards below):
  since 2026-12-06 also Kuroko & Dairu, Climb Pro and Runaway;
- Board 1 with the goal of one Hole taken off (a shape with fewer goals
  than copies);
- eight sliding fixtures a snapshot can hold, with nested slides on: the
  original's nested test, and boards with pieces without goals and uneven
  pieces;
- ten hand boards drawn as pictures and built in the engine through its
  API (`web/tests/helpers/pictures.ts`): a group held together only
  through a nested piece, cups in cups, a closed ring, the one-way move of
  decision 0033, copies on either goal, goals side by side.

`CHALLENGE_PARITY_GAMES=<n>` plays n games a board. The same hand boards
are checked by hand in `web/tests/unit/challenge/rules.test.ts`, which
runs without an engine.

**The fallback.** If a rule the challenge needs cannot be brought to
parity, the Worker verifies with a small WebAssembly build of
`playReplay` instead, and the page keeps the port for its drags only.
Nothing so far needs it.

**Outside AGENTS.md's rule, and only here.** "The UI never computes what
the engine can answer" keeps the app from growing a second opinion on
cells, fits and counts while an engine is one call away. The challenge
page and the Worker have no engine at all, the puzzles are fixed files
frozen as snapshots, and the one thing computed is held to the engine by a
test that fails the next front-end run after a drift. The app itself
(`web/src/renderer/`) still asks the engine, and does not import
`challenge/rules/`.

## Consequences
- A change to the sliding play rules in `core/` must be followed by the
  port: the parity test fails in `just app-test` until it is. The Worker
  keeps refused records for 30 days (stage 5), which shows a drift in
  production.
- A new challenge puzzle must be within the subset, or the port grows the
  case together with a parity board that has it.
- No route is ported (`fewestTurns` answers only whether a shift is
  reached): the page follows a drag along the stops, as the app does. A
  replay that should draw a move round its corners needs that port, and
  the parity test's replays compared by route as well.
- The goal is judged cell by cell, as the engine judges it. For whole
  goals that is the same as "at a goal's corner": copies that fill every
  goal cover the marked cells exactly, and pieces that only shift can do
  that in one way.
- Cost (`npm run challenge-replay-time`, plain Node, MacBook Air M4): a
  random game of 20,000 moves of Board 1 replays in 12 ms, 3.0 ms per
  5,000 moves and 0.6 ms for the 1,000 a record may count; on the test
  challenge's open board 4.2 ms per 5,000. Under Vitest the same replay
  takes about twice as long (transformed modules), so no test asserts on
  time.
- The module keeps working arrays on a board (made once for each
  snapshot): its functions are not reentrant, which neither a page's event
  loop nor a Worker's request needs. But a call may never end (an
  exception; a Worker's request stopped at its CPU limit while its isolate
  serves the next), so nothing in those arrays is a flag set and cleared
  again (the Checkpoint's review, 2026-12-01: a mover's flag left set made
  the piece no obstacle to every later replay on that board, and a move
  through it legal). A mark is the stamp of the call that made it
  (`stampsOf` in `rules/board.ts`), which no later call is given, so what
  a call leaves behind, finished or not, none reads; the unit test cuts
  every entry of the rules off at every read of its arguments and compares
  what the rules answer afterwards. The replay costs what it did (12.2 ms
  for the 20,000 moves).

## Amendment (2026-12-05): a push of a row

The Play tab gained a push (docs/PLAN_FINISHED/SLIDE-PUSH-PLAN.md, the
engine's `sliding.playPush`): a straight drag past a group's last stop
moves the pieces in its way ahead of it, one move per unit pushed, each
length's moves front unit first. The user chose to have it on the
challenge page too (the plan's open point 5), so the port grew it:

- `pushAt` (`push` of places) is `playPush` and its `Pusher` read from
  `sliding_play.cpp`, within the subset (one layer, whole nesting): the
  units (the dragged group, every other piece alone), the distance rule
  repeated to a fixed point, a wall in any unit's way ending the lengths,
  a cycle of waiting units made one unit and the distances found again,
  then a search over the orders that give those distances for one of the
  fewest moves, any group that moves as one at each moment, all its
  pieces by one distance, being a move (free pieces moved at once, parts
  that cannot change each other's moves searched apart, at most 500
  states a part), and only when no order gives them a cycle made the
  smallest group where the push starts that holds it. (Until 2026-12-07 a
  greedy order, groups of several pieces first; the plan's Audit A found
  pushes it refused or counted too high, and the port changed with the
  engine.) Its refusals are
  the engine's word for word (`PUSH_REFUSALS`): a length pushed into a
  wall or interlocked ends the lengths; movers that name no pieces, are no
  group, or a direction that is no step in the layer are a RangeError, as
  the engine's `invalid_argument`. It gives no `solved` marks, as `reach`
  gives none: the page asks the goal after each move. It works on copies
  of the position and marks the scratch only through `nestedGroup`'s
  stamps, and the unit test's cut-off check covers it.
- The page offers it always (no Push Rows button): `challengeHost` answers
  `pushes` from `push` and hands `pushed` moves to the page, which logs
  them as k move actions made at one moment (`actAll`); a move that gives
  the goal ends the game, so the moves after it are not made.
- The record, `verify` and the Worker are unchanged, and the Worker never
  pushes: a push is plain moves in the log. `progress.ts`'s `act` already
  logs each move at least `MIN_MOVE_MS` (100 ms) after the action before
  it, which is exactly the Worker's `too_fast` floor, so k moves at one
  moment are logged 100 ms apart and accepted; the logged times then run
  ahead of the clock by (k − 1) × 100 ms until the player pauses, which a
  timed solve's 5 s of slack (decision 0052) absorbs unless some 50 pushed
  moves come without a pause. `npm run cpu` need not run again: what a
  record costs the Worker did not change.
- The parity test pushes too: at every step of every game, two pieces
  chosen by a generator of their own (so the games are the ones they
  were), with each group the engine gives them, each of the four ways,
  are pushed by the port and by `sliding.playPush`, and must agree on
  every length, its moves (movers in order, shifts) and the refusal, and
  each move's goal verdict with the engine's `solved` mark; refusals of
  what is no push are compared word for word. In `just app-test` that is
  205,696 pushes, 34,533 lengths and 63,345 moves, among them 10,811
  lengths whose pieces move different distances, 23,604 moves of a group
  (carried, or a cycle made one), 3,476 moves that give the goal, and 83
  pushes refused as interlocked (the chain picture, the nested test
  fixture and three of the fuzz fixtures).
  The unit test has the engine's hand cases of `[push]` within the subset.
  The parity test takes about 14 s more for it (32 s alone).

## Amendment (2026-12-06): nested slides off

The user asked for more of Minoru Abe's puzzles on the site: Kuroko &
Dairu, Climb Pro 12, 15 and 24, and Runaway. Every problem of Kuroko &
Dairu and of Climb Pro is saved with nested slides off, and the snapshot
tool refused them for that alone. Turning nested slides on in the shipped
files would have changed the puzzles' rules, so the port grew the case
instead, as the Consequences above allow:

- The snapshot keeps the problem's own setting (`SnapshotRules.nestedSlides`
  is a boolean; partial nesting and vertical moves are still refused).
- `boardOf` keeps no holes in a piece's outline when nested slides are off,
  as the engine's `PlayBoard::place` keeps no outline (`nested ?
  outlineOf(v) : Cell3List()`). `nestedGroup` then finds every piece
  alone, so `reachAt` gives the piece alone and no group (`playMovers`),
  `checkMoveAt` refuses a move of several pieces as no group
  (`movesAsOne`), and a push carries no group and makes no cycle one
  (`Pusher::carry` returns at once, and no start set holds two pieces):
  pieces that wait on each other are refused as interlocked. Nothing else
  of the rules reads the setting.
- None of Kuroko & Dairu's or Climb Pro's pieces has a pocket, so on those
  boards the play is the same either way; the setting is kept as the file
  has it all the same, and the moves file of a solve carries it.
- The parity test asks the engine with each subject's own rules, plays the
  eleven new boards as every challenge board is played, and plays two
  fixtures with pockets without nested slides
  (`test_sliding_nested.xmpuzzle`, `slide_wide_keys.xmpuzzle`), where the
  difference shows: 22 pushes refused as interlocked on the first, agreed
  with the engine. A nested-off board must make no move or push of several
  pieces. The unit test has the cup and its piece without nested slides.
- The challenge records, `verify` and the Worker are unchanged; the Worker
  bundles the new snapshots (it must be deployed again for the new boards).
