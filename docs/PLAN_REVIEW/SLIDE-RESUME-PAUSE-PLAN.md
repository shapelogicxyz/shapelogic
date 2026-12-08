# Plan: Pause at the end of the move, and Resume of a paused search the options do not name

## Context

Written on 2026-12-07, on main at 812e9db (the changes since the save,
decision 0057, merged), for two pieces of work on the sliding Solver:

1. **The Pause question.** The user's request, in the user's words: "a
   user pressed pause on a sliding puzzle when 1.5 hours of work had been
   done on a level, and pause immediately deleted the work which the user
   didn't expect. Pause should prompt the user if they want to pause
   immediately and drop all work done on that level (and say how much
   work time will be lost), or wait until the end of the level to pause
   and give the estimated time remaining for the level."
2. **Resume, brought over.** Work built on v2.3, before decision 0055 (the
   search type apart from its storage), never committed and with no plan.
   It sits uncommitted in `/Users/colin/git/shapelogic/feature_slide-relaxed-switch`
   (branch `feature/resume-dialog` at 460e1f6), also saved as
   `/Users/colin/git/shapelogic/shapelogic/tmp/resume-dialog-uncommitted.patch`
   (1,716 lines). It adds "Past Results Found" at Continue, when the
   Solver's options name another search than the paused one, and a
   warning at Solve when the cache holds past results of a problem that is
   not paused. It names searches by Efficiency Mode / Optimized Paths /
   Full Search, which main no longer has. This plan rewrites it against
   main; it does not apply the patch.

The report is confirmed (below, "Pause cuts the move under way"): a pause
during a move's expansion throws that move's work away, every earlier move
kept. The app said otherwise while it happened ("Pausing: finishing the
level under way, which can't be cut short", `run-text.ts:529-530`), which
is likely why the user expected the 1.5 hours to be kept. The engine
already has a stop at the end of a level, the save point of decision 0034,
but only the crash recovery journal uses it. So the question's "wait until
the end of the level" is mostly a matter of offering what is there, made
cancelable and told while it waits; the estimate of the time left needs a
few counts the engine has and does not send.

## Who runs each stage

One agent builds each stage, in one run: Opus 5.5 or Fable 5.2, nothing
else. The numbered parts inside a stage (1.1, 1.2, …) are its order of
work, not separate agents. The reasons say what the care is.

| Stage | What | Agent | Why |
|---|---|---|---|
| 1 | The worktree and its builds; today's pause pinned by tests, phase by phase | Opus 5.5, high | The tests promise what a pause keeps and prove it before anything changes, landing the stop in each phase without timing; the git and build steps come first. |
| 2 | Core: the pending pause at the level end; the move under way's counts, what a pause loses and the time left; the log lines | Fable 5.2, xhigh | Threads and tokens: a flag armed into the save point at the boundary, never a token reset (decision 0004); races with the boundary, with `solve.pause`, with the journal's save point. And the estimate's model (per-pass fractions, levels in parts, the ends taking turns, the merge): wrong numbers here are what the user decides by. |
| 3 | Engine, API and CLI: `solve.pauseAtLevelEnd`, `SolveProgress.slideMove`, `pausedAtLevelEnd`, the words of `solve.pause` corrected; contract and engine tests; the generated files; Ctrl-C in the CLI and its tests | Opus 5.5, high | Plumbing by api/README.md, where the care is what each field promises; a signal handler that only stores atomics, the printing on the main thread. |
| Audit A | Stages 1 to 3 | Fable 5.2, a fresh agent, high | Told nothing of the writers' reports: tries to lose a move through the pending pause, hang it, have the journal carry it on, make the estimate lie, and break the CLI's Ctrl-C. |
| 4 | The app's Pause question: its words; Pause asks; the waiting state (run card, Activity, status line, Performance Analysis, the stopping text, Pause pressed again); Abort, a reload and other ends while a pause waits; the e2e spec | Opus 5.5, high | `Workspace.pause`, `autosave.hold` and the journal's save point, where a slip loses the move without a word; several surfaces kept in step from one progress field. |
| 5 | The other pause paths in the app: File ▸ Save at End of Move; the long-search switch waiting; window close and quit; their e2e specs | Opus 5.5, xhigh | Amends decision 0034's "a save the user asks for does not wait"; timers in two processes for close and quit (the native ask, the quit's cap, the engine's grace), where a slip leaves a window that cannot close or a quit that hangs. |
| 6 | Resume and the docs: `sliding.resumeAdvice`'s `found`, `resume-text.ts`, Past Results Found at Continue, Solve's warning, their tests; the decision record, ARCHITECTURE.md, webui-spec, the guide | Opus 5.5, high | The patch rewritten on main's names, with the engine's own knowledge in place of its probing loop; the docs written last, by the agent that has seen the final code. |
| Audit B | Stages 4 to 6 | Opus 5.5, a fresh agent, `/code-review high` | A code review and the flows run in the e2e specs, given the diff and not the writers' conclusions. |

Fixes after an audit go to a new agent of the model and reasoning of the
stage that wrote the code at issue, never to the auditor or the writer.
Where Fable is not available, its stage runs on Opus 5.5 at xhigh, and the
Status says so.

## What the code does today

All paths are relative to the repo base; line numbers are main at 812e9db.

### Pause cuts the move under way

- `solve.pause` says "nothing is lost" (`api/solve.json`, `solve.pause`),
  while `solve.savePoint` beside it says "solve.pause cuts the level under
  way short, to be searched again". The engine method
  (`engine/methods_solve.cpp:58-64`) calls `SolveSession::pause()`
  (`core/shapelogic/solve/solve_session.cpp:191-198`), which requests
  `StopKind::Pause` on the run's stop source. The sliding search gets that
  token as `search.stop` (`solve_session_sliding.cpp:557`).
- The level search polls it at the top of each level
  (`slide_level_search.h:3674`), in the expansion after every grab of 8
  blocks (`expand`, `slide_level_search.h:2079-2117`; `kBlocksPerGrab`,
  `slide_store.h:877`), and in the visited-sets merge every 4,096 keys
  (`slide_level_search.h:2659-2665`). The merge of a level's runs ignores
  a pause and stops only for an abort (`slide_store.h:739-746`,
  `abortOnPause` false at `:455`).
- What a pause keeps, by phase of the move under way (each step of the
  search from both ends expands one end, the smaller, `:3701`, and is one
  move):
  - **Expanding** (`slidePhase` null): `step()` returns `Stopped`
    (`:2268-2276`); the loop takes the move's arrangements back off the
    count (`uncount`, `:3793-3796`, `:1950-1957`) and returns. The run
    files of the move are deleted with their `KeySet`s
    (`slide_levels.h:277`, `:724-733`). **The move's work is lost.**
  - **visited** (the move expanded, waiting for the older moves to go into
    the visited sets): the merge returns `Stopped`, which halts the step
    (`:2042-2049`). **The whole expansion is lost**; pairs of visited sets
    merged whole before the stop are kept (`:2622-2624`, `:2683-2684`).
  - **merging**, in a move made at once or the last part of one made in
    parts: the merge finishes, the move is whole, and the loop stops at
    the next top (`:3674`). **Nothing is lost.**
  - **merging in an earlier part** of a move made in parts: that part's
    merge finishes, the next part's expansion halts. **The move is lost.**
  - **Picking up** after a Continue (`slidePickingUp`, decision 0043): no
    move is under way yet; what of the pending visited merge is kept is
    for step 1.3 to pin.
- After the stop the search is saved "at its last whole level"
  (`slide_level_search.h:384-423`, the comment at `:384-393`); the
  offload copies done are kept, those in flight dropped (`offloadFinish`,
  `:365`, `:3188-3202`). On the next Continue the files `state.bin` does
  not name are deleted (`:1210-1245`) and the move is expanded again from
  its start. There is no checkpoint inside a move; the search saves
  itself only between moves (`:4214-4221`, by `SaveCadence`).
- The move's time is not recorded anywhere when it is cut:
  `onSlideDepth` (`solve_session_sliding.cpp:802-815`) times only moves
  that end.

So the report holds, for the move under way only: 1.5 hours into a move's
expansion, Pause throws the 1.5 hours away; the moves before it are kept.

### The save point: the end of the move exists already

- Decision 0034: `SlideSearch::savePoint` is a second stop token, polled
  only between two levels, after a level of the run
  (`slide_level_search.h:4198-4204`; documented at
  `sliding_search.h:935-943`). It needs a work folder and is not polled by
  the search over text keys. A stop asked meanwhile wins and cuts the
  level.
- The session gives the search the assembly search's token as its save
  point (`solve_session_sliding.cpp:558`); `solve.savePoint`
  (`engine/methods_solve.cpp:66-78`) calls `pauseAtSavePoint`
  (`solve_session.cpp:201-210`), which does nothing unless the run is
  Assembling or Draining (a run still preparing drops it). A start stopped
  there goes back as pending (`solve_session_sliding.cpp:661-668`).
  `SolveProgress.atSavePoint` is true only when nothing else stopped the
  run (`solve_session.cpp:818-823`, `api/types.json` `atSavePoint`).
- The order at a level's end: the search calls `onDepth`
  (`slide_level_search.h:3856`, the session's `onSlideDepth`), then
  decides the disk stop (`:4085-4129`), then polls the save point
  (`:4198`), then autosaves. **So the session can hold a cancelable
  "pause at the level end" and arm the save point token itself in
  `onSlideDepth`**, the token requested only at the boundary and never
  reset (decision 0004).
- Only the journal asks for a save point (`web/src/renderer/solver/
  autosave.ts:46-62`, `:465-491`). In a long search it asks and waits at
  most moves' ends, then carries the run on; File ▸ Save pauses instead
  (`pause = … (grid === 'sliding' && !journal)`, `:470`), and a save asked
  while the journal waits turns its save point into a pause (`join`,
  `:574-588`). `Autosave.hold` (`:329`) keeps a run the user paused from
  being carried on.

### What the engine knows of the move under way

- **Time on the move**: `slide_.levelStart` and `levelTiming`
  (`solve_session.h:720-726`), set at each move's end by `onSlideDepth`
  and at the loop's start (`slide_level_search.h:3649`, after picking
  up); sent as `SolveProgress.slideForecast.runningMs`
  (`solve_session.cpp:1409-1415`). That is exactly the work time a pause
  in the expansion loses.
- **The moves' times**: `Problem::slideLevelMs` (decision 0030), saved in
  the file; the forecast (`core/shapelogic/solve/slide_forecast.h`) gives
  the growth (the geometric mean of the last 5 ratios of moves of 20 ms or
  more, `:16-26`) and estimates every fifth move. The app already shows
  the move under way's Remaining as last move × growth − running
  (`web/src/renderer/solver/performance.ts:100-118`).
- **Counts within the move**: `searched` grows per block of the first
  pass's expansion (`slide_level_search.h:2100-2111`); `slidePhase`
  `{part, done, total, ms}` covers visited, merging, writing, saving, goal
  and offloading (`api/types.json` `slidePhase`;
  `solve_session_sliding.cpp:470-482`), null while expanding;
  `slideParts` gives the move's number of parts, not which is under way
  (the `onPart` callback is declared and never connected,
  `sliding_search.h:1108`, `slide_level_search.h:2260`).
- **Not sent**: the size of the level being expanded
  (`side.cur->size()`), the count at the move's start, the part under
  way, how a move's time splits between expansion and the merges after it.
- **Unknown on the first moves**: no growth until two measurable moves in
  a row; moves an older version saved are untimed; a Continue starts the
  move's clock only after picking up.

### Where the app and the CLI pause

| Path | Today | Lost mid-move |
|---|---|---|
| Pause button (`run-card.ts:498`, `:645`) | `Workspace.pause` (`workspace.ts:1905-1923`) calls `solve.pause`, no question | yes |
| Stopping text (`run-text.ts:502-540`, `stopDetails`) | "Pausing: finishing the level under way, which can't be cut short" whatever the phase | (wrong words) |
| File ▸ Save (`autosave.ts:465-491`) | pauses (decision 0034's choice) | yes |
| The journal (`autosave.ts`) | save point, waits for the move's end, carries on | no |
| Long-search switch (`workspace.ts:752-831`) | `solve.pause` at `:801`, while its flash (`:793`), doc comment (`:754-756`) and tips (`long-search.ts:153`, `:164`) say the move is finished first | yes |
| Abort (`workspace.ts:1977-2067`) | asks, then `solve.abort` | everything, as meant |
| Window close (`shell/files.ts:474-530`; `main/index.ts:987-1005`, `:1021-1022`) | asks only about unsaved changes; the engine's end pauses its solves (`solve_session.cpp:166-170`, `engine/engine.cpp:480-483`) | yes |
| Quit (`main/index.ts:1158-1174`; `main/engine-stops.ts:16`, 15 s cap; `main/engine-host.ts:149-169`, kill after 10 s) | as close | yes; a save over the cap leaves the last autosave |
| Disk stop (`slide_level_search.h:4085-4129`) | decided between moves | no |
| Free Disk and Continue | a `solve.continue` from the paused state | no move under way |
| A write that fails mid-move | the move lost, saved at its last whole level (`:395`) | yes, unavoidable |
| CLI | no SIGINT handler for sliding (`InterruptStops`, `cli/main.cpp:200-216`, installed for Panex at `:949` and stacking `--save` at `:1943`; "the CLI asks for no pause", `:1410`): Ctrl-C kills the process | the move and anything since the last autosave |

The guide repeats the wrong claim: "A switch finishes the move under way
(as **Pause** does)" (`site/src/content/docs/docs/solver-tab.md:411`).

### The Resume work, against main

What the patch adds (read from `tmp/resume-dialog-uncommitted.patch`):
- `web/src/renderer/solver/resume-text.ts` (new, 332 lines): `SavedKind`
  (efficiency, optimized, full) and `KIND_NAME`; `probes` (up to 35
  option sets near the ones shown, one box changed first), `tabChange`
  (the boxes to set), `foundText`, `resumeQuestion`, `resumeButtons`
  (Cancel, Start Over as danger, Resume in <Kind> the default),
  `matchedFlash`, `dropSavedText` and `dropSavedButtons` (Solve's
  warning: Cancel the default, Start Over).
- `run-questions.ts`: `askContinue` answers `SolveOptions | 'startOver' |
  null`; `findSaved` (probes `sliding.resumeAdvice` until one names a
  saved search), `describe` (kind, depth, bytes from the cache listing,
  folders), `askResume`, `askDropSaved`; `askEfficiency` given Resume
  and Start Over; host methods `searchOptions` and `matchOptions`.
- `carry-text.ts`: the Efficiency question given "what was found",
  Resume in <Kind> and Start Over.
- `workspace.ts`: `run()` handles `startOver` (Solve with the options
  shown), asks `askDropSaved` before a Solve, and an `aborted` set so a
  Solve after an Abort here does not ask again.
- `shell/dialog.ts`: `askChoice(…, wide)`.
- Docs (`ARCHITECTURE.md`, `webui-spec.md` §Run, `solver-tab.md`) and
  tests (`resume-text.test.ts`, `carry-text.test.ts`, three
  `sliding.e2e.ts` specs).

What main covers since (decision 0055, `run-questions.ts:334-449`):
- **Storage is followed silently.** `savedAs` efficiency or cut carries
  the search on in its own storage (`withStorage`, `:377-383`): the
  patch's "Resume in Efficiency Mode" (a search of the mode, the box off)
  has nothing to answer, since there is no box.
- **The Relaxed puzzle box ticked since** on a search of the board's own
  puzzle asks "Continue as the Relaxed Puzzle?" with Continue as It Was,
  which ticks the box off again (`askRelaxed`, `asItWas`, `:463-526`;
  `switch-offer.ts`).
- **Optimized paths at Continue** come from the run that used them
  (`workspace.ts:1778-1786`).
- So `SavedKind` "efficiency", the probes that vary Efficiency mode, the
  `carry-text.ts` changes (main's `carry-text.ts` is 105 lines, the
  Efficiency question gone) and the flash "Carried on with Efficiency mode
  …" are obsolete.

What still applies:
- **Continue when the options name another search** (`resumeAdvice`'s
  `savedAs` none while a saved search exists): nested slides, partially
  nested, vertical moves, any orientation or mirrored changed since; the
  Relaxed puzzle box ticked off since on a relaxed search; "Automatically
  use optimized paths" ticked since on a full search. A solve paused in
  memory is refused (`invalid_argument`, decision 0043,
  `SolveSession::resumeRefusal`, `solve_session_sliding.cpp:102-137`) and
  the Solver shows the refusal. A solve a file left solving has no
  session, so no refusal; whether its Continue then searches from the
  first move, leaving the saved search behind, is step 6.1's first check.
- **Solve's warning** on a problem that is not paused while
  `solve.searchFolders` lists saved searches of it: nothing on main says
  so before `solve.start` drops them.
- **The words**, reworded for the Switch era: a search is a type (Full
  Search, Optimized Paths, Relaxed) kept in a storage (every level; only
  its newest moves; cut, being switched), never "Efficiency Mode format".
- **The probing** is replaced: the engine knows the paused run's options
  when the solve is paused in memory (`runOptions_`, used by
  `resumeRefusal`), and can look among the problem's folders itself
  (`sliding::savedFolders`, `document.cpp:1545-1560`) instead of 35 IPC
  calls.

## Terms

- **Move**: one level of the sliding search, one move deeper at one end
  (the Performance Analysis' word). The app says "move"; the engine and
  the API say "level" (`solve.savePoint`, `slideLevelMs`), as they do now.
- **The move under way**: the level being made: its expansion (each part
  of it, for a move made in parts), then the visited merge, then the
  merge into the next level.
- **Pause now**: `solve.pause`, as today: the move under way is cut short
  unless only its last merge is left.
- **Pause at the end of the move** (the API's level end): the pending
  pause this plan adds: the search goes on, and stops at the move's end,
  saved, nothing to search again.
- **Lost**: what Pause now throws away: the move's time so far
  (`runningMs`), or 0 where the pause would finish the move anyway.
- **Left**: the engine's estimate of the time to the move's end, with
  what it was worked out from; may be unknown.
- **Past results**: a saved search of the problem in the cache folder
  (`solve.searchFolders`).

## Behavior

### The Pause question

Pressing **Pause** on a sliding solve whose move under way would lose a
minute or more (`slideMove.lostMs` ≥ 60 s, open point 2) and can wait for
its end (`slideMove.canWait`) asks:

> **Pause Now or at the End of the Move?**
>
> The search is on move 179, which has run for 1 h 32 min. About 24 min of
> it is left, from how far it has got through the move.
>
> **Pause at End of Move** waits until move 179 is done, then pauses and
> saves it: Continue goes on from move 180, with nothing searched again.
> The search goes on meanwhile; press Pause again to pause at once or to
> keep searching.
>
> **Pause Now** pauses at once. The 1 h 32 min of work on move 179 is
> thrown away and searched again at Continue; the 178 moves before it are
> kept.

Buttons, left to right: **Cancel** (keep searching), **Pause Now**
(danger), **Pause at End of Move** (primary, the default; open point 1).
Escape is Cancel.

The second sentence depends on what the engine knows (`leftFrom`):
- `progress`: "About 24 min of it is left, from how far it has got
  through the move."
- `growth`: "About 24 min of it is left, judged from how the moves' times
  grow."
- unknown: "How long it has left is not known yet." (the first moves, a
  move already longer than the forecast gave it, a move whose counts say
  too little yet).

No question, and Pause pauses at once as today, when:
- the move would lose under a minute (open point 2), or nothing (only its
  last merge is left: `lostMs` 0), or no move is under way (picking up,
  preparing, between moves);
- the search cannot wait for the move's end (`canWait` false: the search
  over text keys, no work folder, a search the save point does not reach);
- the solve is not sliding (assembly solves lose nothing worth asking;
  a Panex search saves itself).

### While a pause waits

- **The engine holds it** (`solve.pauseAtLevelEnd {problem, on: true}`),
  so a reloaded page shows it and the journal knows it; the progress says
  so (`slideMove.pauseAtEnd`).
- **The run card**: the tag reads *solving, pausing at move end*; the
  Pause button stays, its tip "A pause waits for the end of move 179;
  press for the choices".
- **Activity and the status line**: "Pausing at the end of move 179: about
  24 min left (1 h 34 min into the move)", the minutes counted on between
  progress reports as the Performance Analysis counts them. Unknown left:
  "Pausing at the end of move 179 (1 h 34 min into the move); how long it
  has left is not known yet."
- **Performance Analysis**: the move under way's row says "pauses at its
  end".
- **Pause pressed again** asks:

  > **Pause Waiting for the End of Move 179**
  >
  > About 20 min of move 179 is left. Pause Now pauses at once and throws
  > away the 1 h 36 min of work on it. Keep Searching takes the pause back:
  > the search goes on past the move's end.

  Buttons: **Keep Searching** (`on: false`), **Pause Now** (danger),
  **Keep Waiting** (primary, default; Escape).
- **At the move's end** the search stops and is saved as at a save point;
  the run ends paused with `pausedAtLevelEnd`, and a flash says "Paused at
  the end of move 179: nothing will be searched again". The stopping text
  while it saves is today's "Pausing: saving the search to disk for
  Continue, … written".
- **The run ends otherwise meanwhile**: the ends meet or the path is
  found at that boundary (the solve finishes: its note as ever), the disk
  stop at that boundary (paused for the disk: "Cache Disk Full" as ever,
  nothing lost), a failure. The pending pause ends with the run.
- **Abort while it waits**: Abort asks as today and wins; the pending
  pause goes with the run.
- **The journal while it waits**: the journal's save point may be pending
  already (it waits at most moves' ends in a long search). The user's
  pause holds the run (`autosave.hold`), the run ends with
  `pausedAtLevelEnd` and `atSavePoint` false, so the journal writes its
  copy of the paused solve and does not carry it on. **Keep Searching**
  while the journal's save point is pending cannot take that back (a
  token is never reset): the search stops at the move's end for the
  journal and the journal carries it on, as it would have without the
  user's pause (open point 9).

### The stopping text, by phase

`stopDetails` (`run-text.ts:502-540`) stops saying the level "can't be
cut short". While a pause stops: in the expansion or the visited wait
"Pausing: move 179 is cut short (searched again at Continue); then the
search is saved to disk for Continue."; in the last merge "Pausing:
finishing move 179's last merge, which can't be cut short; then …". It
reads the phase from `slideMove` (`cut`, below). The abort and carry-on
variants follow.

### The other pause paths

| Path | After this plan |
|---|---|
| File ▸ Save during a long move (step 5.1) | Asks **Save Now** (the move cut, as today: "the 1 h 32 min of work on move 179 is searched again at Continue") or **Save at End of Move** (default; the journal's save point path, written to the puzzle's file once the move ends, then carried on), and Cancel. Same skip rule. Amends decision 0034's "a save the user asks for does not wait". |
| Long-search switch, "Continue as Relaxed" / "Use Less Disk" (step 5.2) | Waits for the move's end as its words already promise (`pauseAtLevelEnd`, then the switch's `solve.continue`); the flash "Finishing move 179 (about 24 min), then going on keeping only the newest moves"; Pause pressed meanwhile offers Pause Now, which drops the switch. Where it cannot wait (`canWait` false) it pauses as today and its words say the move is searched again. |
| Window close, quit (step 5.3) | With a sliding run whose move would lose a minute or more: **Close When Paused** (default: the pause at the move's end asked, the window says "Closing at the end of move 179", then the usual unsaved-changes question, asked first, is acted on and the window closes), **Close Now** (as today: the move is cut), Cancel. A quit asks each window so, one at a time, as `closeNextForQuit` does. An OS logout or shutdown cannot wait: as today. |
| Disk stop; Free Disk and Continue | Unchanged: nothing is lost. |
| A failed write mid-move | Unchanged; the note already says the search was saved at its last whole level. |
| CLI (step 3.4) | First Ctrl-C: "Stopping at the end of move 179 (about 24 min left). Press Ctrl-C again to stop now: the 1 h 32 min of work on move 179 would be searched again." Second: stop now, saved at its last whole move. Third: the default handler (the process ends). |
| Python module | Has no pause; unchanged. |

### Resume, rewritten for the Switch era

**Past Results Found** at Continue, when `sliding.resumeAdvice` with the
options shown finds nothing under their names (`savedAs` none) and its new
`found` names the paused solve's saved search:

> **Past Results Found**
>
> This problem's paused search was found: a Relaxed search 186 moves deep,
> keeping only its newest moves, made with Allow Nested Slides and Allow
> Vertical Moves, taking 41.2 GB of disk, in /…/sliding/….
>
> The Solver tab's options are set for another search (Allow Vertical
> Moves off, Relaxed puzzle off), so Continue can't carry it on as they
> are.
>
> **Continue as Relaxed** carries the saved search on from where it is,
> and sets the Solver tab's options to match it (Allow Vertical Moves on,
> Relaxed puzzle on), so the next Continue carries it on too.
>
> **Start Over** throws the saved results away and searches again from
> the first move with the Solver tab's options as they are now. This
> can't be undone.

Buttons: **Cancel**, **Start Over** (danger, never default), **Continue as
<Type>** (primary, default). The type is Full Search, Optimized Paths or
Relaxed; the storage is said in the text ("keeping every move", "keeping
only its newest moves", "being switched by Free Disk and Continue"). With
the boxes already as they must be (a page that guessed the options), it is
carried on unasked with a flash. Start Over goes through Solve's own path
(Choose Search Type where the box is off). One question at most per
Continue, as main's `askContinue` keeps it: a disk stop's "Cache Disk
Full" answered with plain Continue asks nothing more. What `found` does
not find is left to the engine's refusal, shown as today.

**Solve's warning.** Solve on a sliding problem that is not paused while
`solve.searchFolders` lists saved searches of it (a copy of the puzzle
saved before the solve was paused, a solve undone) asks **Past Results
Found**: what was found and where, that this copy holds no paused solve to
carry them on, that the copy saved with the solve paused (or its crash
recovery copy) carries them on, **Cancel** (primary, default) and **Start
Over** (danger). Not asked after an Abort in this window of the same
problem since its last run (the patch's `aborted` set), which leaves its
searches for Solve on purpose.

### The API

- `solve.pauseAtLevelEnd {problem, on}` → `Empty`. `on: true` asks the
  sliding run to pause at the end of the level under way, saved, nothing
  cut; `on: false` takes it back while the level has not ended. Refused
  `invalid_state` with no run active; `unsupported` on other grids and
  where the run cannot wait (`slideMove.canWait` false). A `solve.pause`
  meanwhile wins, as today. Never resets a token: the session's flag is
  turned into the save point's request in `onSlideDepth`.
- `SolveProgress.slideMove` (null unless a sliding run is on a level):
  `level` (the move it makes, depth + 1), `runningMs`, `lostMs`, `leftMs`
  (null when not known), `leftFrom` (`progress`, `phase`, `growth` or
  null), `cut` (whether a pause now cuts it: false in the last merge),
  `done` and `total` (the level's arrangements expanded in the pass under
  way, out of the level's size), `part` and `parts`, `canWait`,
  `pauseAtEnd`.
- `SolveProgress.pausedAtLevelEnd`: the run paused at the level end asked
  for and for nothing else (then `atSavePoint` is false).
- `sliding.resumeAdvice` gains `found` (stage 6): with `savedAs` none, the
  paused solve's saved search those options do not name: its naming
  options (as `SlidingOptions`), `type`, `storage`, `depth`, `bytes`,
  `folders`, `differ` (the labels of the options that differ, as the
  refusal names them); null otherwise.
- The words of `solve.pause` and `solve.savePoint` corrected (a pause cuts
  the level under way of a sliding search; `solve.pauseAtLevelEnd` waits
  for it).

### The estimate (step 2.2)

Worked out by the engine, never by the page (AGENTS.md: the engine is the
truth). A pure function beside the forecast (`slide_forecast.h`), fed by
the level search's counts, unit-tested on made-up inputs:

- In pass p of P, the fraction f = done / total of the level expanded in
  this pass, after at least 2% and 5 s of it: the pass's expansion left is
  e · (1 − f) / f (e: the pass's time so far); each pass to come takes
  about e / f; after each expansion the visited wait and the merge take
  r · (its expansion time), r measured from the last whole level of the
  same end (kept in the session, not saved), or of the other end, or
  none. `leftFrom` `progress`.
- In visited, merging or goal: the phase's `done / total` and its `ms`
  give its rate; the passes after it as above. `leftFrom` `phase`.
- Otherwise the forecast's own: last move × growth − running, when
  positive. `leftFrom` `growth`.
- Otherwise null. The first moves of a run, a move already past its
  forecast before 2% of it is expanded, and a move after a Continue whose
  last whole level was another run's (r unknown, growth known) say what
  they can.
- The save after the stop is not counted; the words say "then pauses and
  saves it".

Precision is "about": the page rounds as `counterText` does
(`performance.ts`), and never shows seconds above ten minutes.

### Cost and risks

| Stage | Files (about) | Lines (about) | Risky part |
|---|---|---|---|
| 1 | 6 | 700 (400 tests) | the flag at the boundary; the journal's save point beside it; the estimate's inputs in parts |
| 2 | 9 | 500 | words that promise only what the engine does |
| 3 | 7 | 800 (300 tests) | the journal's hold; the question never skipped when it matters, never asked when it does not |
| 4 | 7 | 700 (300 tests) | the close and quit timers in two processes |
| 5 | 2 | 250 (100 tests) | signal safety |
| 6 | 10 | 1,100 (450 tests) | one question at most beside main's; the file-left-solving case |
| 7 | 6 | 300 | none |

## Rules for every stage

1. Work only in the worktree stage 1 makes,
   `/Users/colin/git/shapelogic/feature_slide-resume-pause` (branch
   `feature/slide-resume-pause`), never in the main checkout
   (`/Users/colin/git/shapelogic/shapelogic`: the user's app runs from it,
   other sessions build there, and saving under `web/src/renderer` reloads
   its open window), and never in
   `/Users/colin/git/shapelogic/feature_slide-relaxed-switch` (it holds
   the Resume work uncommitted). The patch
   `/Users/colin/git/shapelogic/shapelogic/tmp/resume-dialog-uncommitted.patch`
   is read, never applied. Never read or write outside
   `/Users/colin/git/shapelogic/` and the agent's scratchpad.
2. No test writes in the user's cache folder: every engine or CLI run sets
   `SHAPELOGIC_SLIDE_DIR` and `SHAPELOGIC_PANEX_DIR` to scratch folders
   (`ScratchDir` in unit tests); no saved search of the user's is read.
3. American English; "the user" in repo files; api/README.md "Adding a
   method" for API changes; the engine's changes committed before the
   front end's (`Engine: …`); ARCHITECTURE.md edited in place (a map line
   per new file).
4. Tests: `just test` (quick), the sliding cases with
   `"[sliding]~[slow]~[.]"` and the new `[pause]` cases, the sliding
   `[slow]` cases a stage touches, ASan on the new cases and TSan on the
   new `[parallel]` ones, `ctest --preset dev -R "^(contract|cli|api-docs)"`,
   `just regress --tier sliding` after a core change, `just check-names`,
   `just check` on the changed C++ files, `just app-check`, `just
   app-test`, the e2e specs a stage touches (`npx playwright test
   tests/e2e/<file>` in `web/` after `npm run build`). Never `just gate`,
   `just test-all`, all of `just test-asan`, or the whole e2e suite
   unasked. Tell the user each run's expected time first
   (docs/TEST-SUITES.md); a run far from it is looked into, and the file
   updated.
5. New C++ cases carry `[pause]` beside their module's tag (`[solve]`,
   `[engine]`); each is shown to fail without the change it covers where
   practical, and the report says which. A stop is landed in a phase by
   the search's own callbacks (`onDepth`, the phase tell, `onPart`), never
   by sleeping.
6. **Stages commit as they go** (the user's request for this plan): a
   stage whose tests are green and whose Done paragraph is written is
   committed by the coordinator with the messages the stage's agent
   reports. Agents never commit, amend, rebase, switch branches or push.
   An audit's fixes are a commit of their own after it. Nothing is pushed
   or merged into main unasked.
7. A saved search of an earlier version is found and carried on as it was
   (decision 0043); `state.bin` and the level files keep their formats:
   this plan changes no saved file.
8. A stage that turns out much bigger than written, or needs a change the
   plan does not name, stops and says so.

## Status

- [x] Stage 0: this plan (2026-12-07)
- [ ] Stage 1: the worktree (`feature/slide-resume-pause`) from main, its builds, today's pause pinned by tests — Opus 5.5, high
- [ ] Stage 2: the pause at the level end and the move's numbers (core) — Fable 5.2, xhigh
- [ ] Stage 3: engine, API and CLI — Opus 5.5, high
- [ ] Audit A: stages 1 to 3 — Fable 5.2, a fresh agent, high
- [ ] Stage 4: the Pause question in the app (web) — Opus 5.5, high
- [ ] Stage 5: the other pause paths in the app: Save, the long-search switch, close and quit (web, main process) — Opus 5.5, xhigh
- [ ] Stage 6: Resume rewritten against main (engine, web), and the docs — Opus 5.5, high
- [ ] Audit B: stages 4 to 6 — Opus 5.5, a fresh agent, `/code-review high`

## Running the plan: the coordinator

The plan is run by a coordinator session that does no stage's work
itself: it starts one agent per stage with the model and reasoning of
"Who runs each stage", checks what comes back, commits each finished
stage (rule 6), and reports to the user, as
docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md's "Running the plan: the
coordinator" does. Before stage 1 it reads this whole plan and the open
points, and asks the user only those open points marked as the user's.

### The shared preamble (first in every prompt)

```
You are running stage <N> of the plan
docs/PLAN_REVIEW/SLIDE-RESUME-PAUSE-PLAN.md, in the git worktree
/Users/colin/git/shapelogic/feature_slide-resume-pause (branch
feature/slide-resume-pause). Use absolute paths into the worktree for every
command and file. (Stage 1 makes the worktree: until then, read the plan
in the main checkout.)

Read first: AGENTS.md and CLAUDE.md in the worktree; the plan's Context,
"What the code does today", Terms, Behavior, "Rules for every stage" and
your stage; the sections of docs/ARCHITECTURE.md for the modules you
change; decisions 0034, 0043 and 0055 in docs/decisions/ (and 0030 for
stages 1 and 2, 0024 for stages 4 and 5).

Rules:
- Never commit, amend, rebase, switch branches or push. Leave the work in
  the worktree; put the stage's commit messages in your report, with the
  files each covers. The coordinator commits.
- Work only in the worktree. Never read or write outside
  /Users/colin/git/shapelogic/ and your scratchpad. Never touch the main
  checkout (read-only: this plan for stage 1,
  tmp/resume-dialog-uncommitted.patch for stage 6),
  feature_slide-relaxed-switch, the user's cache folder or saved searches.
  Every CLI or engine run sets SHAPELOGIC_SLIDE_DIR to a scratch folder.
- Run only the tests rule 4 allows and your stage names. Before each run,
  find its expected time in docs/TEST-SUITES.md and say it.
- Timings: one run at a time, nothing else running beside it.
- just check stays clean on the C++ files you change.
- American English; "the user", never a person's name, in repo files.
- Code and design decisions are yours. If the stage turns out much bigger
  than the plan says, or needs a change the plan does not name, stop and
  say so in your report instead of going on.
- Work through the stage's parts in order. When done: tick your stage in
  the plan's Status and write its "Done (<date>): ..." paragraph (what was
  built, the tests, each run with its result and time, what was not
  tested and why). Add an ARCHITECTURE.md map line for each file added.

Your final message is all the coordinator reads. Give: the files changed;
each test run with its result and time; what was not run and why; what
you are unsure of; the commit messages.
```

## Order

```
1 ──> 2 ──> 3 ──> Audit A ──> 4 ──> 5 ──> 6 ──> Audit B
```

- 1 before 2: stage 1's tests pass on today's code before stage 2 changes it.
- 2 before 3: the engine and the CLI send what the session holds.
- 4, 5 and 6 share `workspace.ts`, and 3 and 6 both regenerate `api/` docs
  and the recordings: one after another.
- If Resume is wanted first, stage 6 can run right after stage 1 (its
  parts touch nothing of stages 2 to 5 but `workspace.ts`, `api/` and the
  recordings); stages 4 and 5 then follow it, and its docs part (6.6)
  waits for them.

## Stage 0: this plan

**Commit message.** `Plan: Pause at the end of the move, and Resume of a paused search the options do not name`

Done (2026-12-07): this file, written in the main checkout's
`docs/PLAN_REVIEW/` while another session worked there; stage 1 carries
it into the worktree's first commit.

## Stage 1: the worktree, its builds, today's pause pinned (Opus 5.5, high)

**1.1 The worktree.**
- Check that no branch `feature/slide-resume-pause` and no folder
  `/Users/colin/git/shapelogic/feature_slide-resume-pause` exist; if one
  does, stop and say so.
- `git -C /Users/colin/git/shapelogic/shapelogic worktree add /Users/colin/git/shapelogic/feature_slide-resume-pause -b feature/slide-resume-pause main`
- Copy this plan from the main checkout's `docs/PLAN_REVIEW/` into the
  worktree's (it is uncommitted on main); the coordinator commits it as
  stage 0's commit there.

**1.2 The builds.** In the worktree: `just build` (dev), `just build
release`, `just app-install`.

**1.3 Today's pause pinned.** In
`tests/unit/solve/test_sliding_saved.cpp` (or a new
`test_sliding_pause.cpp`, `[solve][pause]`), on fixtures whose levels have
thousands of arrangements (`tests/data/` sliding puzzles; a move made in
parts by `SlideSettings::parts`): a pause asked in the expansion, in the
visited wait, in the last merge of a move made at once, in an earlier
part's merge and in the last part's, and while picking up after a
Continue. Each: what the saved state's depth is, which files remain, the
count after Continue, and that the carried-on search ends with the same
levels and path as one never paused. These are the facts the question
states; if one differs from "What the code does today", stop and report
before stage 2.

**Tests.** The builds; the new `[pause]` cases, ASan on them.

**Commit messages.** Stage 0's (this plan, added in the worktree), then
`Tests: what a sliding search's pause keeps today, phase by phase`.

## Stage 2: the pause at the level end and the move's numbers (core; Fable 5.2, xhigh)

**2.1 The pending pause at the level end.**
- `SolveSession::pauseAtLevelEnd(bool on)`: an atomic flag in `slide_`
  (one per run, cleared at the run's start and end), with `canWaitAtLevelEnd()`
  (a sliding run that searches, with a work folder, not over text keys,
  and in a search that polls the save point; the half searches of a
  window after its meeting and the search from the start alone checked
  and decided). Refusals as "The API" says.
- In `onSlideDepth` (`solve_session_sliding.cpp:802`), called at
  `slide_level_search.h:3856` before the save point's poll at `:4198`:
  with the flag on, request the save point (`assemblyStop_`, as
  `pauseAtSavePoint` does, without its state check, since the run is
  searching) and mark the run `levelEndAsked`. Never reset a token; the
  flag turned off after the request changes nothing.
- The run's end: `pausedAtLevelEnd` true when it paused there and for
  nothing else; `atSavePoint` false then (the journal does not carry it
  on). A `solve.pause` meanwhile wins and cuts, as decision 0034 says. A
  disk stop at that boundary ends it as a disk stop.
- `[parallel]` cases under TSan: the flag set and cleared from another
  thread over many levels; set just before the boundary; set with the
  journal's save point already asked; `solve.pause` after it; abort after
  it.

**2.2 The move's numbers.**
- The level search tells, through the session's progress: the level's
  size at its start and the arrangements expanded in each pass (today only
  the first pass counts to `searched`, `slide_level_search.h:2107-2111`),
  the part under way (connect `onPart`, `sliding_search.h:1108`), and each
  whole level's split of its time between expansion and what follows
  (kept in the session for the next level of each end; not saved).
- `lostMs`, `cut` (false once only the last merge is left), and the
  estimate as "The estimate" says, in a pure function in
  `slide_forecast.{h,cpp}` with its own unit tests: made-up counts for
  each basis, parts, ends taking turns, a move past its forecast, nothing
  known.
- A check on a real fixture: the estimate at 10%, 50% and 90% of a long
  move against the move's actual time (release build, one run at a time),
  recorded in the Done paragraph; a basis that is off by more than half at
  50% is reworked or dropped to the next.

**2.3 Log lines.** "Paused: move 179 cut short after 1 h 32 min, to be
searched again at Continue." and "Paused at the end of move 179, as
asked: nothing to search again." through the session's log, as the other
sliding lines go.

**Tests.** The `[pause]` cases, `"[sliding]~[slow]~[.]"`, the sliding
`[slow]` cases the saved search touches, ASan on `[pause]`, TSan on the
`[pause][parallel]` cases, `just regress --tier sliding`, `just check` on
the changed files.

**Done when.** A pause asked at the level end leaves the search one level
further with nothing to redo, on every fixture of 1.3; taken back before
the boundary it changes nothing; the estimate's check is recorded.

**Commit message.** `Sliding search: a pause at the end of the level under way, and what a pause now would lose and how long the level has left`

## Stage 3: engine, API and CLI (Opus 5.5, high)

**3.1 Engine and API.** `solve.pauseAtLevelEnd` in `api/solve.json` and
`engine/methods_solve.cpp`; `SolveProgress.slideMove` and
`pausedAtLevelEnd` in `api/types.json` and `engine/convert.cpp`; the
summaries of `solve.pause` (no longer "nothing is lost": a sliding
search's level under way is cut short unless only its last merge is left)
and `solve.savePoint` (beside `solve.pauseAtLevelEnd`) corrected.

**3.2 Engine tests.** `tests/contract/test_engine.py`: the method on a
sliding run (on, off, refused with no run, refused on another grid); the
run's end with `pausedAtLevelEnd`; `slideMove` present while a level runs.
`tests/unit/engine/`: a `[engine][pause][parallel]` case asking and taking
back between polls.

**3.3 Generated files.** `python3 api/gen_api_md.py`, `just app-gen`,
`npm run record` in `web/` (the recordings gain the new fields); the
`api-docs` and web staleness tests.

**3.4 The CLI's Ctrl-C.** `cli/main.cpp`: an interrupt handler for a
sliding solve that stores a count (atomics only); the main thread, which
reads progress, turns the first into the search's save point, prints the
first line of "The other pause paths" (move, time left from step 2.2's
function, time lost), the second into the search's stop, and on the third
puts back the default handler and raises it. The end says how the search
stopped and where it is saved (the `slideSaved` lines as for the depth
limit). `--json` adds `"interrupted": "levelEnd" | "now"`.

**3.5 CLI tests.** `tests/cli/test_cli.py`: a sliding solve in a scratch
`SHAPELOGIC_SLIDE_DIR`, SIGINT once (the run ends one level further,
saved; a second run carries it on), twice (saved at its last whole level),
on Windows skipped with a reason.

**Tests.** `ctest --preset dev -R "^(contract|cli|api-docs)"`, the new
engine case with ASan and TSan, `just regress-text` (no change expected),
`just check` on the changed C++ files, `just app-check`, `just app-test`.

**Commit messages.** `Engine: solve.pauseAtLevelEnd and SolveProgress.slideMove` (3.1 to 3.3), then `CLI: Ctrl-C stops a sliding search at the end of its level, a second Ctrl-C at once` (3.4, 3.5).

## Audit A: stages 1 to 3

A fresh Fable 5.2 agent, high, given the diff of stages 1 to 3 and this
plan's Behavior, not the writers' reports. It tries to:
1. lose a level through a pause at the level end (asked at every phase,
   at the boundary itself, with parts, with the offload folder moving
   files, after a Continue while picking up);
2. make a run wait for ever (a search that never polls the save point
   with the flag on; the flag on a run still preparing);
3. have the journal carry on a run the user paused at the level end, or
   leave a run the journal paused waiting;
4. make `lostMs` say 0 where a pause would cut, or `cut` false while
   expanding;
5. make the estimate lie: off by more than half at the move's midpoint on
   a fixture, or given where nothing is known;
6. break a saved search's format or an earlier version's search;
7. make the CLI's Ctrl-C lose a level, fail to save, or fail to quit on
   the third press.
Go, no-go, or go with fixes; fixes by a new agent of the stage's model.

## Stage 4: the Pause question in the app (web; Opus 5.5, high)

**4.1 The question's words.** New `web/src/renderer/solver/pause-text.ts`
(DOM-free): `askPauseWhen(move)` (whether to ask, from `slideMove` and the
threshold), the question's and the pending question's titles, texts and
buttons, the waiting line, the flashes, the stopping lines by phase.
`web/tests/unit/renderer/pause-text.test.ts`: each basis, unknown left,
under and over the threshold, `cut` false, `canWait` false, the move's
number and times in every line.

**4.2 Pause asks.** `Workspace.pause` (`workspace.ts:1905-1923`):
read the run's last `slideMove`; no question where `askPauseWhen` says so
(then `solve.pause` as today); else the question: Pause Now →
`autosave.hold` and `solve.pause`; Pause at End of Move → `autosave.hold`
and `solve.pauseAtLevelEnd {on: true}`; Cancel → nothing. While pending,
Pause asks the pending question: Keep Searching → `on: false` and the hold
released (the journal's own save point, if pending, goes on as before);
Pause Now → `solve.pause`. A page parameter `pauseAskAfter` (seconds,
default 60), passed by the main process from `SHAPELOGIC_PAUSE_ASK_SECONDS`
as `autosave` is, for the e2e tests. The run's end with
`pausedAtLevelEnd`: the flash, the hold kept (the journal leaves it).

**4.3 While a pause waits.** `run-text.ts` (the tag, Activity, the status
line, counted on between progress reports as `liveCells` does),
`performance.ts` (the move under way's row), the Pause button's tip in
`run-card.ts`. `stopDetails` by phase as "The stopping text" says.

**4.4 The edge cases of the waiting state.** Abort while pending (as
today; the pending state cleared with the run); a reload of the page
while pending (the new page reads `slideMove.pauseAtEnd` and shows it; its
journal's `takeOver` leaves a run that ends with `pausedAtLevelEnd`
paused); the run ending otherwise (finished, disk stop, failure): the
pending state cleared, the end told as ever.

**4.5 e2e of the question.** New `web/tests/e2e/slide-pause.e2e.ts` with
`pauseAskAfter` 0 and a fixture whose moves take seconds in the release
engine: Pause asks; Cancel goes on; Pause at End of Move waits, shows the
waiting line, ends paused one move further, Continue goes on with nothing
searched again (the depth and count); Pause again → Keep Searching goes
on past the move's end; Pause again → Pause Now cuts (the depth as
before); a move under the threshold pauses without asking; Abort while
pending. Each spec run five times.

**Tests.** `just app-check`, `just app-test`, `slide-pause.e2e.ts`, and
the specs of `sliding.e2e.ts` that pause (found by grep, run alone); five
runs each of the new specs.

**Commit message.** `Solver: Pause asks whether to pause now or at the end of the move`

## Stage 5: the other pause paths in the app (web, main process; Opus 5.5, xhigh)

**5.1 File ▸ Save.** Save and Save As with a sliding run whose move would
lose a minute or more: Save Now (as today) or Save at End of Move (the
journal's save point path, `toLevelEnd`, written to the puzzle's file,
then carried on; `join` keeps turning a waiting save point into a pause
only for Save Now). The words in `pause-text.ts`.

**5.2 The long-search switch.** `switchLongSearch`
(`workspace.ts:752-831`): `solve.pauseAtLevelEnd` in place of
`solve.pause` where `canWait`, the switch's `solve.continue` after the run
ends with `pausedAtLevelEnd`; the flash with the move and the time left;
Pause meanwhile offers Pause Now (which drops the switch, said so) and
Keep Waiting; where it cannot wait, today's pause, with tips and flash
saying the move is searched again. `long-search.ts`'s tips and
descriptions made true.

**5.3 Window close and quit.** `Files.close` (`shell/files.ts:474-530`):
with a sliding run whose move would lose a minute or more, the close
question (Close When Paused, Close Now, Cancel) before the unsaved-changes
one; Close When Paused asks the unsaved-changes question at once, then the
pause at the level end, shows "Closing at the end of move 179" (with a
Close Now in it), and closes once paused (and saved, where Save was
chosen). The main process's native ask after `CLOSE_TAKEN_MS`
(`main/index.ts:987-1005`) must not fire while the window waits by the
user's choice (`closeTaken` held); a quit asks each window in turn and
waits for one that waits. `engine-stops.ts`'s cap is untouched: by the
time the window closes its run is paused.

**5.4 e2e of 5.1 to 5.3.** File ▸ Save at End of Move (the file holds the
solve one move further, the run carried on); the long-search switch
waiting; a close that waits and then closes; Close Now; Cancel. In
`slide-pause.e2e.ts` and `files.e2e.ts`.

**Tests.** `just app-check`, `just app-test` (with the main-process
tests), the specs above in `slide-pause.e2e.ts` and `files.e2e.ts`, five
runs each, and `slide-pause.e2e.ts` whole once more (stage 4's specs
beside the new ones).

**Commit message.** `Solver: Save, the long-search switch and closing the window wait for the end of the move when asked`

## Stage 6: Resume rewritten against main, and the docs (Opus 5.5, high)

**6.1 Engine: `sliding.resumeAdvice`'s `found`.** First, check what main
does at Continue of a solve a file left solving (no session) with options
that name another search: does it search from the first move and leave
the saved search behind? Record it. Then `sliding.resumeAdvice`'s
`found`: for a solve paused in memory, the naming options of its last run
(`runOptions_`) and `namesDiffer`'s labels; for one a file left solving,
the engine looks among the problem's saved folders
(`sliding::savedFolders`) for the names of the option sets that differ in
the naming members (nested, partially nested, vertical, orientations, the
grid, relaxed), nearest first, as the patch's `probes` ordered them, in
process; the type (Relaxed where relaxed, Optimized Paths where a grid,
else Full Search), the storage (`savedAs` of those options), the depth,
the bytes (the saved summary decision 0057 uses), the folders. If the
file-left-solving Continue does leave a search behind, it is refused as
the in-memory one is (decision 0043's rule, extended), said in the Done
paragraph. API, contract case, `gen_api_md`, `app-gen`, recordings.

**6.2 `resume-text.ts`.** New `web/src/renderer/solver/resume-text.ts`
from the patch's, rewritten: no `SavedKind` "efficiency" and no probes;
the type's and storage's names; `tabChange` over main's `SearchOptions`
(the Relaxed puzzle box, optimized paths, the naming boxes; none for
storage); `foundText`, `resumeQuestion`, `resumeButtons` ("Continue as
<Type>"), `matchedFlash`, `dropSavedText`, `dropSavedButtons`.
`web/tests/unit/renderer/resume-text.test.ts` from the patch's, reworked.
`shell/dialog.ts`: `askChoice`'s `wide` (or `openDialog` wide, as the
changes list does).

**6.3 Continue asks "Past Results Found".** `run-questions.ts`
`askContinue`: on `savedAs` none with `found`, Past Results Found (after
"Cache Disk Full", and never as a second question); Continue as <Type>
sets the boxes through the host (`setOption`, as `storeRelaxed` does) and
carries on with `found`'s options and storage; Start Over answers
`'startOver'`. `workspace.ts` `run()`: `'startOver'` becomes Solve with
the options shown (Choose Search Type where the box is off).

**6.4 Solve warns.** `askDropSaved` before `solve.start` on a sliding
problem that is not paused, with the patch's `aborted` set (`abortSolve`
adds the problem when the solve is gone, a new run removes it).

**6.5 e2e of Resume.** In `sliding.e2e.ts`, from the patch's three: a
search paused, a naming box changed, Continue offers Continue as <Type>,
which sets the box and carries it on; the Relaxed box ticked off on a
relaxed search; optimized paths ticked on a full search, Start Over
solves anew; Solve warns of past results of a problem not paused (a copy
saved before the pause), Cancel keeps them; a reload while a search runs,
then Continue with other options offers it as it was.

**6.6 The docs.**
- A decision record at the next free number (0058 is named by
  docs/PLAN_FINISHED/MERGE-PUZZLE-FILES-PLAN.md): the pause at the level
  end, the question and its skip rule, the estimate and its bases, File ▸
  Save, the switch, close and quit, the CLI; amends decision 0034 (a save
  the user asks for may wait) and names 0043 for Resume. What was not
  done: keeping a move's work through a pause (open point 8).
- `docs/ARCHITECTURE.md`: map lines for `pause-text.ts`,
  `resume-text.ts`, a new test file; the sliding module's rule on the
  pause at the level end.
- `docs/webui-spec.md` §Run: the question, the pending state, Past Results
  Found, Solve's warning.
- The guide, `solver-tab.md`: Pause (what it keeps, the question, the
  wait), line 175 (Save), line 411 (the switch "finishes the move under
  way (as Pause does)", made true), the Run table's Pause row (`:576`),
  Past Results Found; `docs/API.md` is generated.

**Tests.** The contract case, `ctest --preset dev -R "^(contract|api-docs)"`,
`just app-check`, `just app-test`, the specs above (five runs each),
`just site-build` (the link check), `npm run test -- spelling`.

**Commit messages.** `Engine: sliding.resumeAdvice tells the paused search the options do not name` (6.1), then `Solver: Past Results Found at Continue and at Solve` (6.2 to 6.5), then `Docs: Pause at the end of the move, and Past Results Found (decision 00NN)` (6.6).

## Audit B: stages 4 to 6

A fresh Opus 5.5 agent, `/code-review high`, on the diff of stages 4 to
6, then the flows in the e2e specs: Pause asked and answered each way;
pending, reloaded, aborted; Save at End of Move; the switch waiting; a
close and a quit that wait; Past Results Found each way; Solve's warning.
It checks that no path pauses a sliding move of a minute or more without
saying what is lost, that the words match the engine's fields, and that
the docs say what the code does. Go, no-go, or go with fixes; fixes by a
new agent of the stage's model. Then the plan moves to
`docs/PLAN_FINISHED/`.

## Open points

Marked **(the user)** where the user's decision is needed; the rest are
Claude's to settle in the stage, recorded in its Done paragraph.

1. **(the user)** The default button: **Pause at End of Move** (proposed:
   it loses nothing, and the user's complaint was a loss) or **Pause
   Now** (what Pause did until now). Should the default flip to Pause Now
   when the time left is far longer than the time lost (say left > 3 ×
   lost), or never?
2. **(the user)** When to skip the question: proposed under one minute
   of work on the move (and always when nothing would be lost). Another
   threshold (five minutes?), or a share of the last move's time?
3. **(the user)** "Move" or "level" in the question. The Performance
   Analysis says move; the user's request says level; the stopping text
   says level today. Proposed: move, everywhere the Solver speaks.
4. **(the user)** A setting beside "When the disk fills": "When Pause
   is pressed during a long move: Ask / Pause now / Wait for the move's
   end" (default Ask)? Not in the stages; a small addition to stage 4.
5. **(the user)** Window close and quit (step 5.3): build the wait
   (Close When Paused), or only say in the close question what Close
   loses (much less work, no waiting window)? An OS logout or shutdown
   cannot wait either way.
6. **(the user)** File ▸ Save at End of Move (step 5.1) amends decision
   0034, which chose that a save never waits. Keep the old rule (Save
   always pauses at once, now with the time lost said)?
7. **(the user)** The CLI's Ctrl-C (step 3.4): wanted? Today Ctrl-C kills
   the sliding CLI with nothing saved since the last autosave.
8. **(the user)** Keeping a move's work through a pause, as an
   alternative or a later addition (the user asked for the prompt, so the
   plan builds the prompt). Rough costs, estimates not measured:
   (a) a pause in the visited wait finishes the visited merge instead of
   dropping the whole expansion: about half a day to a day; "Pause Now"
   would then lose nothing once the expansion is done, but could take
   minutes; (b) a checkpoint per part of a move made in parts (parts are
   whole files already; `state.bin` would name them and the part index):
   2 to 4 days, and it helps only moves made in parts, which happen only
   on a tight disk; (c) a checkpoint inside the expansion (blocks are
   taken out of order, so a done bitmap; each thread's buffered runs
   flushed; the run files several times the level's size kept on a disk
   that may be full; a new `state.bin` version with the conversions and
   `.slsolve` export of decision 0041; partial runs dropped by every
   switch and conversion): 1 to 2 weeks or more.
9. Keep Searching while the journal's save point is pending: the search
   still stops at the move's end for the journal, which carries it on
   (picking up: mostly seconds, now and then minutes, decision 0043's
   counts). Accepted as is; the journal would have done it anyway.
10. **(the user)** Resume's words: the title "Past Results Found" (the
    patch's) and the button "Continue as <Type>" (main says "Continue as
    Relaxed", "Continue as It Was"); and Start Over at Continue, which
    main leaves to Abort, then Solve.
11. Resume for a solve a file left solving: if main's Continue there
    searches from the first move and leaves the saved search behind, step
    6.1 refuses it as decision 0043 refuses the in-memory case; that is a
    change of engine behavior, said in the decision record.
12. **(the user)** What becomes of `feature/resume-dialog` and its
    uncommitted work in `feature_slide-relaxed-switch`, and of
    `tmp/resume-dialog-uncommitted.patch`, once stage 6 is merged: left as
    they are until the user says.
13. The estimate's quality: the split of a move's time between expansion
    and merges is measured from the last level of the same end only;
    step 2.2's check decides whether a range ("20 to 30 min") reads
    better than "about 24 min".
