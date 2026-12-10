# 0059: Pause at the end of the move

**Status:** accepted (2026-12-09); built by the stages of
`docs/PLAN_REVIEW/SLIDE-RESUME-PAUSE-PLAN.md` (1 to 3 and 6, Audit A's
fixes; the close and quit question, stage 5, below). Builds on decision
0034 (the slide search's save point, which the pause at the end of the
move is), 0030 (the moves' times and the forecast, which the estimate of
the time left goes on from), 0004 (no token is reset) and 0024 (the crash
recovery journal). `core/shapelogic/solve/sliding_search.{h,cpp}`
(`SlideSearch::onLevelEnd`, `moveTell`, `onGrab`, `savedAsStopped`,
`levelCut`, `SlideMoveTell`), `core/shapelogic/solve/slide_level_search.h`
(`expand`'s stop before each grab, the tell's calls),
`core/shapelogic/solve/slide_forecast.{h,cpp}` (`SlideMoveNow`,
`slideMoveEstimate`),
`core/shapelogic/solve/solve_session.{h,cpp}`,
`solve_session_sliding.cpp` (`pauseAtLevelEnd`, `canWaitAtLevelEnd`,
`takeLevelEndAtSavePoint`, `logSlidePause`, `PauseReason::Shutdown`),
`core/shapelogic/solve/solve_progress.h` (`SolveProgress::slideMove`,
`slideCanWait`, `slidePauseAtEnd`, `pausedAtLevelEnd`, `state`),
`core/shapelogic/app/document.{h,cpp}` (`solvePauseAtLevelEnd`),
`api/solve.json` (`solve.pauseAtLevelEnd`; the words of `solve.pause` and
`solve.savePoint`), `api/types.json` (`SolveProgress.slideMove`,
`slideCanWait`, `slidePauseAtEnd`, `pausedAtLevelEnd`),
`engine/methods_solve.cpp`, `web/src/renderer/solver/move-end-text.ts`
(`askWhen`, `worthWaiting`, `defaultChoice`, `FLIP_RATIO`, `movePhase`,
the questions, `waitingLine`, `pausedFlash`, `slideStopLine`),
`web/src/renderer/solver/move-end-question.ts` (`askMoveEnd`,
`askPending`), `web/src/renderer/solver/workspace.ts` (`pause`,
`pausePending`), `run-text.ts`, `run-card.ts`, `performance.ts`
(`PENDING_ROW`), `problem-note.ts`, `cli/main.cpp` (`SlideInterrupts`,
`SlideInterruptWatch`, `SlideStartStops`).

## Context
A user pressed Pause on a sliding solve when a level had run for an hour
and a half, and the pause threw that work away, which the user did not
expect. The user asked that Pause ask first: pause at once and drop the
work on the level (saying how much), or wait until the level ends (saying
about how long that is).

A pause during a move's expansion cuts the move short: every earlier move
is kept in the cache folder, and the move under way is searched again at
Continue. Only a pause in the move's last merge kept it. The app said
otherwise while it happened ("Pausing: finishing the level under way,
which can't be cut short"), which is likely why the user expected the work
to be kept. The engine already had a stop at the end of a level, the save
point of decision 0034, but only the journal used it, and the engine told
nothing of the move under way: how long it had run, how far it had got,
what a pause would lose.

The word in the Solver is **move**, one level of the search, one move
deeper at one end (the Performance Analysis' word); the engine and the API
keep "level".

## Decision
**A pending pause at the end of the move.** `solve.pauseAtLevelEnd
{problem, on}` asks a sliding run to pause at the end of the level under
way: the search goes on and stops there, saved as at a save point, with
nothing to search again. `on: false` takes it back while the level has not
ended, and always succeeds while a run is active. The session keeps the
wish per run (`SolveSession::pauseAtLevelEnd`); it becomes the save point's
request in `SlideSearch::onLevelEnd`, told right before the level search
polls its save point, so no token is reset (decision 0004) and the wish can
be taken back until that poll. The run ends Paused with `pausedAtLevelEnd`,
never `atSavePoint`, so the journal does not carry it on. A `solve.pause`
or an abort meanwhile wins (after a `solve.pause`, `pausedAtLevelEnd` is
false even when nothing was cut); a run that finds its path, meets, has
nothing left or stops for the disk at that level end ends as itself. A wish
still kept when the run stops at the journal's save point is taken there
(`takeLevelEndAtSavePoint`: Audit A's finding 1, where it was taken, then
dropped and the run carried on). `pausedAtLevelEnd` and its log line are
told only for a search saved as it stopped (`savedAsStopped`). The wish
outlives a start whose search ends by itself.

The search from the start alone and the halves of a window search can
wait; a run cannot wait (`slideCanWait` false, the method refused
`unsupported`) without a work folder, over text keys, in a count-only run,
before the search tells its depth (preparing, picking up, a switch), and
once it is stopping. `invalid_state` with no run.

**The move under way is told.** `SolveProgress.slideMove` (null while
picking up and in a path's halves): `level` (the move it makes; between two
moves the move just made while `made` is true, until the search is past
the point where a pause at its end is taken, so "Pausing at the end of
move `level`" is true when read), `made`, `runningMs` (the move's own time
since it began, not since the last autosave: Audit A's finding 3),
`cut` (whether a pause now cuts it: false in its last merge), `lostMs` (what
a pause now throws away: `runningMs`, or 0 where it would not cut),
`leftMs` and `leftFrom` (the estimate below; null when not known and
between two moves, never 0), `done` and `total` (the level's arrangements
expanded in the pass under way, of the level's size), `part` and `parts`
(a move made in parts where the disk is short). `slideCanWait` and
`slidePauseAtEnd` are top-level fields, told where `slideMove` is null.
`cut` and `part` are the truth over `slidePhase`, which still tells a later
part's expansion as merging. The engine tells the state and the progress
from one picture (`SolveProgress::state`): `solve.status` read them apart,
and a run that paused between the two was told paused with running
progress.

**The estimate of the time left** is the engine's (`slideMoveEstimate`, a
pure function beside the forecast), from what the level search tells
(`SlideMoveTell`: the stage, the level's size, the pass of how many, each
end's split of its last level into expansion, merges and the threads'
writing). Its basis is `leftFrom`:
- `progress`: in the expansion, after at least 2% and 5 s of the pass, the
  pass's rest from how far it has got, each pass to come at the same rate,
  the threads' writing of what they reached at the share of the expansion
  it had in the passes before or in the last whole level, and the merges at
  the share they had in the passes before or in the last level of the same
  end (or of the other end);
- `phase`: in the visited wait, the merge or the goal's pass, that phase's
  rest at its rate (its done/total only a floor), then what follows it;
- `growth`: otherwise the same end's last whole level scaled by the two
  levels' sizes, where the engine has timed one (each end's split outlives
  the run, so the first move after a Continue has it), else the forecast's
  last move times the growth (decision 0030) less what has run;
- otherwise none.

The check on `slide_swapped_fifteen` (10 threads, release, moves 55 to 62
of 11 to 68 s, after Audit A's fixes): `progress` 0.79 to 1.01 of the true
time left at a move's midpoint, `growth` 0.90 to 0.98 in a move's first
seconds, `phase` 0.76 to 1.03 at three quarters of a move. The visited wait
and the goal's pass were not measured: no fixture's visited merge outlasts
its expansion. The page says "about", never a range, and whole minutes from
ten minutes up.

**The Pause question.** Pressing Pause on a sliding solve whose move under
way would lose more than a minute, that can wait and that a pause would
cut asks **Pause Now or at the End of the Move?**: the move, how long it has
run, the time left and what it was judged from ("About 24 min of it is
left, from how far it has got through the move.", "… judged from how the
moves' times grow.", "… its last merge, from how far that has got.", or
"How long it has left is not known yet."), what Pause at End of Move does
(waits, then pauses and saves it, Continue going on from the next move with
nothing searched again) and what Pause Now throws away (the time, and that
the moves before it are kept). Buttons **Cancel**, **Pause Now** (danger),
**Pause at End of Move**; Escape is Cancel.
- **The skip rule.** No question, and Pause pauses at once as before, when
  a minute or less of work would be lost (`lostMs` ≤ 60 s), when nothing
  would (the last merge), when no move is told (picking up, preparing, a
  path's halves), when the run cannot wait, and on every solve that is not
  a sliding search. The minute is the page parameter `pauseAskAfter`
  (`SHAPELOGIC_PAUSE_ASK_SECONDS` in unpackaged builds) for the tests.
- **The default** is Pause at End of Move, and flips to Pause Now (still
  drawn as danger) when the time left is far longer than the work it
  saves: at least 4 times `lostMs` from a `progress` or `phase` basis, 8
  times from `growth`, the roughest (`FLIP_RATIO`, kept from the check
  above); with the time left unknown it stays at the end of the move.
  Where Pause Now is the default the text adds "Waiting would take far
  longer than the work it saves."
- **The visited wait** (the move expanded, waiting for the merge into the
  arrangements already seen) asks the same question with its numbers:
  Pause Now loses the whole expansion, and the time left is the visited
  merge's rest, then the move's last merge ("About 6 min of it is left: its
  merge into the arrangements already seen, then its last merge."). No
  special case.

**While a pause waits.** The engine holds it, so a reloaded page shows it
(`slidePauseAtEnd`). The run card's tag and the problems list read
*solving, pausing at move end*; the Pause button's tip "A pause waits for
the end of move 179; press for the choices"; Activity and the status line
"Pausing at the end of move 179: about 24 min left (1 h 34 min into the
move)", counted on each second ("… it is taking longer than estimated."
once past it); the Performance Analysis' row of the move "pauses at its
end". Pause pressed again asks **Pause Waiting for the End of Move 179**:
**Keep Searching** (takes the pause back), **Pause Now** (danger), **Keep
Waiting** (the default; Escape). At the move's end the run ends paused and
a flash says "Paused at the end of move 179: nothing will be searched
again". An Abort, the run finishing or failing, or a disk stop meanwhile
ends the pending pause with the run; no answer acts once the run has
stopped, and the question closes with its run. The journal no longer stops
a sliding run (decision 0060), so Keep Searching is a true take-back.

**The stopping text** says what a pause does by the move's phase: in the
expansion or the visited wait "Pausing: move 179 is cut short (searched
again at Continue); then the search is saved to disk for Continue.", in the
last merge "Pausing: finishing move 179's last merge, which can't be cut
short; then …", between two moves "Pausing at the end of move 179; then …";
the abort's and a save point's carry-on lines follow the same phases.

**The log** says which: "Paused at the end of move 179, as asked: nothing
to search again." or "Paused: move 180 cut short after 1 h 32 min, to be
searched again at Continue." (with "at shutdown" for the OS case below).

**The last-block fix.** A pause heard as the threads finished a move's
last block threw the fully expanded move away. `expand` now looks at the
stop before each grab: a pause heard once no block of the last pass is left
lets the threads finish and flush, and the move goes on to its merges. The
rule is "no block left", not the last grab's thread (which is not always
the last to finish), and the look is before the grab (after it, a small
level's last pass paused as it began was kept).

**The CLI** (`shapelogic_cli -d` on a sliding puzzle). The first Ctrl-C
stops the search at the end of its move and prints "Stopping at the end of
move 39 (about 24 min left). Press Ctrl-C again to stop now: the 1 h 32 min
of work on move 39 would be searched again.", the numbers from
`slideMoveEstimate` over the search's own tells; the second stops now, the
move cut and the search saved at its last whole move; the third restores
the default handler and raises it (the process ends, the search as it was
last saved). A search that cannot wait stops on the first, and the second
then quits. The end says how the search stopped and where it is saved
("the search is saved at move 39, with nothing to search again", or "…,
its last whole move, and move 40 is searched again"), `--json` adds
`"interrupted": "levelEnd"` or `"now"`, and the exit code is 0. The
handler only stores lock-free atomics; a watching thread acts on the count,
since the CLI drives `findSlidePath` itself, not through a `SolveSession`.

## Close and quit

*To be written when stage 5 is built: the close and quit question (Close
Now, Close at End of Move, Cancel; the short form, Close and Cancel, for
every other running solve, with no skip rule), New, Open and the rest of
`confirmDiscard` asking it (step 5.1, commit 2a9d2fd), the waiting window
and its banner, a second close, quit across windows, the OS shutdown or
logout (no question; `PauseReason::Shutdown`), the engine's 10 s, and the
long-search switch waiting for the move's end.*

## Consequences
- Saved searches are untouched: a pause at the end of a move saves the
  search as a save point does (decision 0034). A pause at the end of every
  move, carried on each time to the end, gives the solve never paused
  (Audit A).
- `SolveProgress` has `slideMove`, `slideCanWait`, `slidePauseAtEnd` and
  `pausedAtLevelEnd`; the fake engine's recordings were made again.
- The words of `solve.pause` and `solve.savePoint` no longer say nothing
  is lost: a pause cuts the level under way of a sliding search unless only
  its last merge is left; `solve.pauseAtLevelEnd` waits for it.
- In a path's halves no move is told, so Pause pauses at once there with no
  question (accepted: the halves are short beside the search).
- The CLI keeps a copy of the session's `slideMoveNow` (about 50 lines kept
  in step by a comment), since it drives the search without a session.
- `shapelogic_cli --save` on a sliding puzzle, which runs a `SolveSession`,
  still ends at the first Ctrl-C.

## What was not done
- **Keeping a move's work through a pause.** Pause Now still throws the
  move under way away; a pause that keeps what the move has expanded is a
  plan of its own, `docs/PLAN_REVIEW/SLIDE-PAUSE-KEEP-WORK-PLAN.md`, a
  draft not scheduled.
- No setting for what Pause does: it asks, or pauses at once, by the rule
  above.
- The estimate gives no range, and the visited wait's and the goal's pass's
  estimates are unmeasured.
