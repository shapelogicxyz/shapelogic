# 0039: A sliding puzzle played by hand

**Status:** accepted (decision 0042 plays stacking puzzles in the same
workspace: `workspace.ts` now keeps what both share, and the sliding
puzzle's part of it is `sliding.ts`; the amendment of 2026-12-07 adds a
push of a row, `playPush` and `sliding.playPush`; a second one of that day
has the engine hold the game as it is played, `document.setPlayState` and
`play/game-sender.ts`; the amendment of 2026-12-08 puts the games a merge
sets in its undo step, decision 0058); `core/shapelogic/solve/sliding_play.h` (`playStart`,
`playReach`, `playReplay`, `PlayRules`; defined at the end of
`sliding_search.cpp`), `core/shapelogic/model/sliding.h` (`layoutPieces`,
`layoutCells`, `startLayout`, `layoutRefusal`, `layoutMarks`, `setLayout`),
`core/shapelogic/app/document_sliding.cpp` (`Document::setSlideLayout`),
`api/sliding.json` (`sliding.playStart`, `sliding.playReach`,
`sliding.playReplay`, `sliding.setLayout`), `web/src/renderer/play/`
(`workspace.ts`, `board.ts`, `game.ts`, `follow.ts`, `moves-file.ts`),
`web/src/renderer/shell/layout.ts` (`setWorkspaceShown`) and `keys.ts`
(the Play rows), `web/src/main/app-ipc.ts` (`KINDS.moves`, `.slmoves`)

## Context
A sliding problem with a Start could only be solved by the search. The
user asked to play one by hand: a fourth tab, Play, to the right of
Solver; a problem picked at the top; its pieces on the tray, dragged in
2D; "Solved!" when a Goal is defined and reached; the moves played back,
exported and imported by someone else; the moves counted as sliding
puzzles count them (one full movement, round a corner too, is one move);
Undo and Redo clearly visible next to the board; and a button to save the
board's position as the problem's Start or Goal. The original program has
nothing like it.

Decided with the user: a piece dragged again straight after its own move
goes on with that move (the solver's count, so a game's total compares
with the fewest moves the solver finds); the Play tab is shown only while
a sliding puzzle is open; Save position as Goal gives every piece a goal
where it is.

## Decision
**The engine answers; the page keeps the game.** The rules are the slide
search's own code, asked of one position at a time, and the engine keeps
no game:

- `sliding.playStart`: the board, the pieces where the starts put them
  (in the order a solve numbers them), the goals, or why the problem
  cannot be played (no board, a piece without a start for every copy).
- `sliding.playReach`: everywhere one move can take a piece
  (`reachableShifts`), for the piece alone and, with nested slides, for
  the piece with what is nested in it (the search's mover sets), each
  stop marked when it gives the goal (`GoalCheck`; never without goals).
- `sliding.playReplay`: a list of moves made from a position, each with
  the corner points of its route (`fewestTurns`, as a solution's moves are
  drawn) and whether its position is the goal; it stops at the first move
  that cannot be made. It checks a file's moves, gives the playback its
  routes, and checks a game again after the document changed.
- `sliding.setLayout`: a position as the problem's starts or goals, one
  undo step, refused while solving and for a goal on a corridor; nothing
  changes, and nothing found is lost, when that side is the position
  already.

A session in the engine (as the explorers have) was not taken: a game has
no state the engine needs between calls, and a stateless call cannot go
stale when the document changes.

**A position is a corner for each piece**: the lowest corner of its cells
on the board. Not the hotspot's cell an assembly has: a solve's start
moves hotspots (`prepareShapesForSolving`), which would shift the pieces
under a game. The rules the problem does not fix (nested slides, partial
nesting, vertical moves) are params: the engine does not read a problem's
stored Solver settings, the page does (`readOptions`).

**The game is a value in the page** (`game.ts`): the start, the moves
(`{movers, by}`) and the place in them shown. One place serves Undo, Redo
and the playback. A move made from a place before the end drops the moves
after it. A move merges with the one before it when the same pieces move
(`canMerge`), and a merged move of no distance is taken off. Games are
kept for each problem while the document is open and are not written to
the `.xmpuzzle` (amended below: Save writes them): the moves file is how a game is kept or shared. After a
change of the document the start is read again: a game of the same start
is replayed and goes on (or starts anew when a move can no longer be
made); any other start is a new game, which is also how Save position as
Start begins one.

**The board** (`board.ts`) is an SVG drawing of one layer, made for whole
pieces that move (the 2D grid paints cells and has no piece to move). At
the press the page asks `sliding.playReach` once; the drag then walks the
stops a step at a time toward the pointer (`follow.ts`), so a piece
slides along what is in its way and never jumps it. With nested slides
the first step chooses the group: the piece alone when it can step that
way, else with what it carries; Shift chooses the carrying group first.

**Ctrl+Z and Shift+Ctrl+Z are the game's on the Play tab**, never the
document's: a document undo from there would take back an edit out of
sight. Save position as Start or Goal is a document step and is undone
from another tab.

**The moves file** (`.slmoves`, JSON, `moves-file.ts`): format and
version, the puzzle's and problem's names (for the reader), the board, the
rules, the pieces at their start and the moves. A file is taken only for
the same board and the same start, its pieces matched by their cells and
places whatever their order, and only when the engine can make every
move; otherwise the user is told which move fails and why. Export goes
through the save dialog as the other exports do; Import reads the file
chosen in the page.

## Consequences
- A piece stays in its layer when played by hand: the API carries
  `verticalMoves`, the page sends it off, and a deeper board is shown a
  layer at a time. A problem that needs vertical moves cannot be played
  to its goal yet.
- With partial nesting, Shift cannot choose the wider group while the
  wholly nested group can step: the groups are tried in order.
- Play is allowed while a solve runs (the queries change nothing); the
  Save buttons then say to pause first.
- Saving a position removes what the problem had found, as every change
  of its starts or goals does: the page asks first when there is
  something to lose.
- Optimized paths play no part: they narrow a search, not the moves there
  are, so a game may rest a piece where the search would not stop it.
- A problem whose pieces do not all have a start is not played; the tab
  says which piece is missing one and offers the Puzzle tab.
- The website's demo has the tab (it is the same renderer); its Export
  does nothing there, as the demo has no save dialog.

## Amendment (2026-12-02): the games are saved with the puzzle

The user asked that File ▸ Save keep a game in progress, and that a file
opened with one ask whether to restore it, only once the Play tab is
shown. Each problem's game is written in the problem's `<play>` element
(`core/shapelogic/io/puzzle_file_problem.cpp`; `Problem::getPlayState`),
as the front end's text, which the engine never reads: the game's moves
file with `at`, the move shown (`web/src/renderer/play/saved-game.ts`).
The engine takes the games with the save (`document.save`'s and
`saveBytes`'s `play`: the problems listed get theirs, the others none;
without it the file's stay) and gives them back with `document.playStates`.
Setting them is no edit (no undo step, no revision, no dirtier document):
the page holds the games, and `Store.unsaved` counts a game changed since
the last save as an unsaved change of its own (the top bar's mark, the
close question). The question (Restore, Start Over) comes the first time
the Play tab is shown after the file opens; Restore gives each problem its
game back as it is played, read as a moves file is imported, so a game the
puzzle no longer allows starts again; Start Over leaves the games out of
the next save; a question closed unanswered is asked again, and a save
until then keeps the file's games. The rescue copy holds the games the
file had or the last save gave (the main process writes it, without the
page's games): no longer so, see the amendment "the engine holds the game
as it is played" below.

## Amendment (2026-12-07): a push of a row

The user asked whether a piece dragged into a line of pieces with free
space at its end could push them all, counted as if each were moved on its
own. It can (docs/PLAN_FINISHED/SLIDE-PUSH-PLAN.md, whose "Why it is
right" has the argument and what was measured), with the answer the
engine's, as every rule of the game is.

**The query.** `sliding.playPush {problem, places, rules, movers,
direction}` (`playPush` in `sliding_play.cpp`): `movers` is the dragged
group, a mover set at `places`, `direction` one of the four in the layer.
It gives, for each push length past the group's straight free run, the
plain moves that make it (`{movers, by}`, the front unit first, the
dragged group last), each marked when its position is the goal, and for
the first length it cannot make the reason. It changes nothing, and every
list it gives has gone through `playReplay`'s checks under `SL_ASSERT`.

**Units and distances.** What moves as one move in a push is a unit: a
piece alone, or a group the search moves as one at that moment, all its
pieces by one distance. With the dragged group moving the length `s`,
every other unit moves `max(0, max over its pushers R of a(R) −
gap(R, U))`, the rule repeated until nothing changes: touching pieces
move alike, and a piece standing off moves less by the gap before it.
Pieces that wait for each other (each fills a cell of the other's way)
can only go in one move, so they become one unit and the distances are
found again. These are the least distances any order of straight moves,
each piece moving once, can give.

**The order.** With the distances fixed, a search over which units have
moved finds an order of the fewest moves: at each step any group the
search moves as there, made of whole units still to move by one distance
with a free straight way, is a move (ties: a group of several pieces
first, then the pieces' order). A piece that never lies in another's
outline or holds one in its own goes as soon as its way is free, and
parts that cannot change each other's moves are searched apart; past 500
states a part takes the first move found, still legal. Only when no order
gives the least distances does a cycle become the smallest group, where
the push starts, that holds it. A first version ordered the units
greedily; the plan's Audit A (2026-12-07) found pushes it refused or
counted too high with nested slides, since a piece moved early can break
a group or form one.

**What the count is.** The fewest moves among the orders of one move per
unit that give the push's end. Without nested slides that is the fewest
the solver needs between the two positions. With nested slides the game
can sometimes do it in fewer with a move that is no step of a push (the
whole cup moved, then a piece moved back): the count is never below the
solver's, as its moves are real ones, and not always equal to it.

**The refusals.** "A piece would be pushed into a wall" when a unit's way
meets a wall (the lengths end there), and "the pieces are interlocked:
they cannot be pushed one move each" for pieces hooked into each other
that are no group: making them more moves than pieces would count what
the user did not see. The page shows no reason: nothing moves.

**k plain moves.** The page (`board.ts`, `follow.ts`) asks when the
pointer first passes the end of the chosen group's straight run, draws
the length nearest the pointer with a badge ("Push 3 pieces: 3 moves"),
and on release makes the moves through `madeAll` (`game.ts`), which is
`made` in turn: they merge as any moves do, Undo, Redo and the playback
take them one at a time, and nothing saved changes (the `.slmoves` file
stays at version 1, `<play>` holds the same text, an older version reads
both). A push goes only straight from where the drag began, more than
half a cell past the last stop; pulling back gives the ordinary drag.
**Push Rows** (on by default, the setting `playPushRows`) turns it off.

**The challenge page has it too.** The user chose so (the plan's open
point 5): the challenge's rules port the push (`pushAt` in
`web/src/challenge/rules/play.ts`), held to the engine by the parity
test, and the page logs a push as its moves (decision 0051's amendment
of 2026-12-05).

## Amendment (2026-12-07): the engine holds the game as it is played

The user asked that a game in progress be part of the rescue copy (it
held none: a crash, or a reload of the page, lost every move played since
the last save) and, later, that the list of unsaved changes name it
(docs/PLAN_FINISHED/CHANGES-SINCE-SAVE-PLAN.md, stages 1 and 2). The page
still keeps the game (`game.ts`: the board, Undo, Redo, the playback);
the engine keeps the latest copy of each problem's game beside the
document (`core/shapelogic/app/document_play.cpp`), as text it never
reads, and writes it into every file it writes: File ▸ Save, and the
rescue copy, so the crash recovery journal's copy too. It is no edit: no
undo step, no revision, no `document.changed`, `dirty` untouched; the
snapshot's `playUnsaved` says whether a game differs from the file's by
its text or its count of moves (the move shown alone is no unsaved
change), and `Store.unsaved` is `dirty` or that. (2026-12-10,
FILE-REPAIRS-AND-BACKUPS-PLAN.md stage D: a count the file does not
know, a v2.3 file's, matches any (`FileGame::holds`), and a game
Restored keeps the text it was read from while its moves are the
file's, so Restore alone leaves the file saved.)

The page sends each problem's whole game (`document.setPlayState`: the
moves file's text, its count of moves and the move shown, which the file
keeps as `<play moves at>`; the text no longer holds `at`) through
`play/game-sender.ts`: 250 ms after the last change and at least once a
second while changes go on, one call in flight, and flushed before every
reader (a save, the Unsaved changes question, the rescue copy's write, a
problem switch, the tab left, the page hidden). It is called sending, not
pushing: a push is the gesture of the amendment above. A send names the
snapshot's revision, so one that reaches another document is refused
(`invalid_state`) and dropped; one for a problem removed meanwhile too; a
game too long to keep is told once. The rescue copy is written while
`Store.unsaved`, so a game played on a saved puzzle writes one, and again
when a game was answered while it was written. The games the engine
holds come back without the Restore question when they are not all the
file's: after a reload of the page (the engine kept them) and in a rescue
copy reopened; the question stays for a file just opened. After the
engine's death the page keeps the games it held, by problem position,
and sends them again once the copy is reopened when the copy is the last
one this page wrote of that document (the record's revision is the one
it wrote at), that copy had the same problems in the same order as the
page last saw, and the reopened document has as many: so the moves of
the last moments are kept too, also when a solve was carried on after
the journal's copy (a revision the copy does not have). Start Over sets
the file's games aside: the engine holds none for those problems, an
unsaved change. While a solve runs the game is sent as ever (allowed then:
the games are the document's, never the problem a run holds), but the
copy is written only at the journal's save points, and never while a
stacking solve runs.

## Amendment (2026-12-08): the games a merge sets are in its step

Decision 0058 merges another puzzle file into the open one as one undo
step, games included. The games stay out of every other step, but a
merge's holds the games it set (`SnapshotKind::Game`, `touchGame` in
`core/shapelogic/app/merge_apply.cpp`): an undo that took the merge back
and left B's games would leave games of problems the puzzle no longer
has, or of B's version of one, and a redo would need them again. Undo and
redo of the merge give back the games as they were, and tell their
problems as changed. The page reads the engine's games again after the
merge and after its undo or redo (`PlaySource.reload` in
`web/src/renderer/play/workspace.ts`, `GameSender.reread`: those problems
take the engine's game, the others keep what the page played; the games
waiting are sent before the step), so its next send does not overwrite
them. The engine still never reads a game: the merge compares the two
files' texts as bytes, and one problem keeps one game (`keepA` or
`takeB`).
