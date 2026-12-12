# 0059: Pause at the end of the move

**Status:** accepted (2026-12-09); built by the stages of
`docs/PLAN_FINISHED/SLIDE-RESUME-PAUSE-PLAN.md` (1 to 3, 5 and 6, Audit A's
and Audit B's fixes). Builds on decision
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
`SlideInterruptWatch`, `SlideStartStops`); the close and quit:
`web/src/renderer/shell/files.ts` (`close`, `confirmDiscard`),
`web/src/renderer/solver/close-wait.ts` (`CloseWait`),
`web/src/renderer/shell/close-banner.{ts,css}` (`CloseBanner`),
`web/src/renderer/solver/move-end-question.ts` (`askClose`,
`askClosePending`), `web/src/main/window-closes.ts` (`WindowCloses`,
`delayShutdown`), `web/src/main/ipc/window.ts` (`sl:close-waits`),
`web/src/main/index.ts`; the switch:
`web/src/renderer/solver/long-search.ts` (`switchFlash`,
`switchUnderClose`, `switchTakes`, `switchShown`, `changeChoiceButtons`),
`workspace.ts` (`switchLongSearch`, `changeSwitch`).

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
then quits. With no start's search under way (preparing, or the assembly
search finding the next start or ending after the last) the first Ctrl-C
stops the assembly search through its token, so the run ends promptly with
no more starts searched, those searched so far kept as they ended, and the
second quits (Audit B's fix; before, the assembly went on to its next start
and only a third Ctrl-C ended it). The end says how the search stopped and
where it is saved ("the search is saved at move 39, with nothing to search
again", or "…, its last whole move, and move 40 is searched again"),
`--json` adds `"interrupted": "levelEnd"` or `"now"`, and the exit code is
0. The
handler only stores lock-free atomics; a watching thread acts on the count,
since the CLI drives `findSlidePath` itself, not through a `SolveSession`.

## Close and quit
**Closing with a solve running always asks first** (the user: "if a solve
is running we should say that before closing"), whatever the solve and
however little would be lost: the 1-minute skip rule is Pause's alone.
Closing the window, quitting, and closing the puzzle for another (New,
Open, Open Recent, a dropped file, Import: `Files.close` and
`confirmDiscard`) ask through the same code as Pause, before the
unsaved-changes question, with a verb each (`close`, `quit`, and
`replace`, whose words say "the puzzle", never "the window").
- **The full question**, where a sliding move would lose more than a
  minute and can wait: **Close Now or at the End of the Move?** (Quit …,
  Close the Puzzle …), with the Pause question's lines for the move, the
  time left and its basis, the visited wait and the default flip (a
  default judged on the move that would lose the most). **Close at End of
  Move** waits until the move is done, then pauses the solve, saves it and
  closes the window by itself; **Close Now** throws the move's work away.
  Buttons **Cancel**, **Close Now** (danger), **Close at End of Move**
  (**Quit Now**, **Quit at End of Move** when quitting). With several
  solves, one line each; the others are paused at once.
- **The short form** for every other running solve (an assembly or
  stacking solve, a sliding move of a minute or less, in its last merge, or
  between moves): **A Solve Is Running** (**Solves Are Running**), a line
  each saying what closing does to it, checked against what it really does
  (`~SolveSession` pauses and joins the run, for the engine's end and for
  `replaceDocument` alike): an assembly solve "pauses it where it stands",
  and its position is kept only by a save, so the line asks for one; a
  stacking search saves itself in the cache folder; a sliding search keeps
  its finished moves there and the move under way, if any, is searched
  again. Buttons **Close** (**Quit**) and **Cancel**, the default (Escape).
  The draft's "losing no work" for an assembly solve went: without a save
  what it found since the last one is lost.

**A Save after the question pauses first.** The unsaved-changes question
follows a Close answer at once, and its answer is kept. A Save there asks
the Save As path first where there is none, then pauses every run
(`Workspace.pauseAll`) and saves, so the file holds each solve where it
stopped (decision 0060). Don't Save closes; Cancel cancels the close.
After Close Now and the short form's Close nothing is paused before that
question is answered, so its Cancel costs nothing.

**A close's Save that fails gives the close up** (Audit B's finding 1: the
solves stayed paused, a waiting switch was dropped, and nothing said so).
The window stays open, the solves the close paused go on
(`solve.continue`: a run waited for once it has paused at its move's end,
and only if it did), and a switch the close held carries its search on. A
run the user had paused, or asked to pause at the end of its move, before
the close stays as the user left it. The error says so after its own
words, with the move a pause cut ("Save: could not open … for writing:
Permission denied (errno 13). The window stays open, and the solve goes
on; move 52 was cut short and is searched again."). A save written but not
for good (the Play tab's last moves, or a change, after it) gives the
close up the same way.

**Close at End of Move.** Each sliding run worth waiting for that can wait
is asked to pause at the end of its move (`solve.pauseAtLevelEnd`) as soon
as the answer is given, before the unsaved-changes question, so that the
move named cannot end while that is answered (Audit B's finding 4: the
close then waited a whole move more). Every other run is paused at once
only once that question (and Save As's path) is answered; Cancel there
takes the waits back (`on: false`) and ends the close. Then a banner over
the stage gives a line per solve ("Closing when move 179 ends: about 24
min left (1 h 34 min into the move)", counted on each second; once the
move is done, "Closing: move 179 is done, and the search is being saved.")
with **Close Now** and **Don't Close**. When every run waited for has
ended (paused at its move's end, or otherwise: finished, a disk stop, a
failure, an Abort), the kept answer is carried out: Save writes the file
then, one move further (a failed save gives the close up, as above); Don't
Save closes.
- Closing again (the close button, Cmd-W) asks **Close Waiting for the End
  of Move 179**: **Keep Waiting** (the default), **Close Now**, **Don't
  Close**.
- **Don't Close** takes back each wait the close asked (a pause the user
  had asked for before the close stays) and carries on every run the
  close paused, at once, or once paused at the end of a move waited for (a
  choice the plan left open). A run the user had paused, or was pausing,
  before the close is not the close's to carry on (Audit B's finding 2).
  **Close Now** pauses each run still waited for at once, cutting its
  move, and closes.
- The Pause button's Keep Searching, taking a wait back, takes the close
  back with it ("The close is taken back: the search goes on past the
  move's end").
- New, Open or Import asked while a close waits are refused with a flash;
  closing the window while the puzzle's close waits closes the window then,
  in its place.
- The main process keeps a waiting close taken (`sl:close-waits`,
  `main/window-closes.ts`), so the native question after `CLOSE_TAKEN_MS`
  does not come; a page that dies or hangs still gets it, so a window can
  always be closed. A reload of the page ends the close; the engine keeps
  its pending pauses, and the new page shows them as Pause's.

**Quit across windows.** A quit asks the windows in turn, the focused
first. A window answered Quit at End of Move waits on its own and the quit
goes on to the next; the app quits once the last window has closed, and
quitting again asks the first waiting window again. Cancel in a window ends
the quit there: the windows closed stay closed, those waiting close
themselves when their moves end, the rest stay open.

**An OS shutdown or logout** cannot wait for a move: `powerMonitor`'s
`shutdown` (held by `delayShutdown`) and Windows' `session-end` close every
window at once, as Close Now does, with no question, once however often
they are told. The main process logs "System Shutdown: every window closes
now, with no question". Not done: the engine's own log line of a move "cut
short at shutdown" (`PauseReason::Shutdown` exists, but no API call sets
it); the main process's line was judged enough.

**The engine's 10 s** (the engine host's wait for the engine to end, and
the quit's 15 s cap) is unchanged and matters only for Close Now, a short
form's Close and the OS case. After Close at End of Move the solves are
paused and saved before the window closes, so the engine ends at once.

**The long-search switch waits for the end of the move.** Continue as
Relaxed and Use Less Disk, chosen from the notice "This Search Is Taking a
Long Time", ask `solve.pauseAtLevelEnd` where the run can wait, and carry
the paused search on with the switch's options once the run ends with
`pausedAtLevelEnd`: nothing is searched again, as the notice always said.
The flash names the move and the time left ("Finishing move 179 (about 24
min left), then going on keeping only the newest moves"); while it waits,
Activity, the status line, the problems list, the Pause button's tip and
the Performance Analysis ("The search switches at its end") say so. Pause
meanwhile asks **Switch Waiting for the End of Move 179**: **Pause Now**,
which drops the switch, or **Keep Waiting**. Where the run cannot wait
(or the engine says it cannot now) the switch pauses at once as before,
and its flash and the notice's tips say the move under way is searched
again. A close that waits meanwhile holds the switch: the run stays paused
for the close's Save and is switched only if the close is given up (Don't
Close, or its Save failed), also when the close cut it; a close's Save
holds every switch the same way, so one that fails carries the switches
on (before Audit B's finding 1, it dropped them). The
notice is not shown while a pause or a close waits. A reload during the
switch's wait leaves a plain pause. Added 2026-12-10: while the switch
waits, the run card's **Switch** row has **Change Choice**, the notice's
choices again: the other switch changes it in place (the engine's wait
kept), Start Over drops it first, and **Keep Searching as Before** drops it
and takes the wait back (`on: false`), the search running on.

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
  plan of its own, `docs/PLAN_FINISHED/SLIDE-PAUSE-KEEP-WORK-PLAN.md`, a
  draft not scheduled. (Since built: decision 0064, after which a pause
  keeps the move's work and this question is rarely asked.)
- No setting for what Pause does: it asks, or pauses at once, by the rule
  above.
- The estimate gives no range, and the visited wait's and the goal's pass's
  estimates are unmeasured.
