# Plan: Pause at the end of the move, Save that never pauses, and Resume of a paused search the options do not name

## Context

Written on 2026-12-07, on main at 812e9db (the changes since the save,
decision 0057, merged); committed on main in 2330008. **Revised on
2026-12-08** with the user's answers to the open points ("Decided
(2026-12-08)" below): the Pause question's default and skip rule, the
close and quit question, the CLI kept, and File ▸ Save, which must never
pause or cancel a running solve. **Revised again on 2026-12-08** with the
user's second answers: Save may use a brief, lossless save point for
assembly solves; closing and quitting ask the Pause question's twin
(Close Now, Close at End of Move, Cancel), which replaces the first
round's "no wait-then-close"; the visited wait uses the same Pause
question; and the fix for a pause on a move's last block (dropping the
whole expansion) moved here from the other plan, into stage 1. Keeping a
move's work through a pause went to a plan of its own,
docs/PLAN_FINISHED/SLIDE-PAUSE-KEEP-WORK-PLAN.md, a draft not scheduled.

The plan covers three pieces of work on the Solver:

1. **The Pause question.** The user's request, in the user's words: "a
   user pressed pause on a sliding puzzle when 1.5 hours of work had been
   done on a level, and pause immediately deleted the work which the user
   didn't expect. Pause should prompt the user if they want to pause
   immediately and drop all work done on that level (and say how much
   work time will be lost), or wait until the end of the level to pause
   and give the estimated time remaining for the level."
2. **Save never pauses a solve.** The user's decision (2026-12-08): File ▸
   Save must never cancel or pause a running solve, which the user called
   too destructive. Save writes the file with the solve up to its last
   finished move, and the solve goes on; where that is not possible, Save
   writes everything but the solve, and the solve goes on. For assembly
   solves Save may ask for a save point (a stop and an immediate carry-on
   that loses nothing, decision 0024) when it is brief, under about 3
   minutes.
3. **Resume, brought over.** Work built on v2.3, before decision 0055 (the
   search type apart from its storage), never committed and with no plan.
   It sits uncommitted in `/Users/colin/git/shapelogic/feature_slide-relaxed-switch`
   (branch `feature/resume-dialog` at 460e1f6), also saved as
   `/Users/colin/git/shapelogic/shapelogic/tmp/resume-dialog-uncommitted.patch`
   (1,716 lines). It adds "Past Results Found" at Continue, when the
   Solver's options name another search than the paused one, and a
   warning at Solve when the cache holds past results of a problem that is
   not paused. It names searches by Efficiency Mode / Optimized Paths /
   Full Search, which main no longer has. This plan rewrites it against
   main; it does not apply the patch. Its wording is still open (open
   point 1).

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

**Scope.** Save that never pauses is not a front-end change: the engine
refuses the document's bytes while a run is active because the run writes
the document's own problem as it goes, and what the problem holds mid-run
cannot be continued (below, "Save during a solve"). It needs a copy of each
running problem as a file would hold it, made by the solve session, and a
writer that takes it: stage 4, about 6 to 9 days (rough) with the brief
save point for assembly solves, the largest stage of the plan.

## Who runs each step

Every step names the agent that builds it: Opus 5.5 or Fable 5.2, with its
reasoning effort. "The agent of X" means the step is done by the agent of
step X, in the same run. The reasons say what the care is.

| Step | What | Agent | Why |
|---|---|---|---|
| 0b.1 | The worktree and branch from main | Opus 5.5, low | Git commands from the plan; nothing to decide. |
| 0b.2 | The builds there | Opus 5.5, low (the agent of 0b.1) | `just build`, `just build release`, `just app-install`. |
| 1.1 | Today's pause pinned by tests, phase by phase | Opus 5.5, high | The question promises what a pause keeps; these cases prove it before anything changes, and must land the stop in a phase without timing. |
| 1.2 | The pending pause at the level end in the session | Fable 5.2, xhigh | Threads and tokens: a flag armed into the save point at the boundary, never a token reset (decision 0004); races with the boundary, with `solve.pause`, with the journal's save point, and the run's end telling which stop it was. |
| 1.3 | The move under way: its counts, what a pause loses, the time left | Fable 5.2, high | The estimate's model: per-pass fractions, levels in parts, the ends taking turns, the merge after the expansion; wrong numbers here are what the user decides by. |
| 1.4 | Log lines of a cut move and of a pause at its end | Fable 5.2, xhigh (the agent of 1.2) | Two lines where 1.2's code already is. |
| 1.5 | The last-block fix: a pause on a move's last block no longer drops the fully expanded move | Opus 5.5, xhigh | A small change in the expansion's stop handling (`slide_level_search.h:2116-2123`); threads, a stop landed on the last grab, TSan. |
| 2.1 | Engine and API: `solve.pauseAtLevelEnd`, `SolveProgress.slideMove`, `pausedAtLevelEnd`; the words of `solve.pause` corrected | Opus 5.5, high | Plumbing by api/README.md; the care is the wording of what each field promises. |
| 2.2 | Contract and in-process engine tests | Opus 5.5, high (the agent of 2.1) | The coverage check needs a call that succeeds; a `[parallel]` case for TSan. |
| 2.3 | `gen_api_md`, `app-gen`, the fake engine's recordings | Opus 5.5, medium | Mechanical regeneration, checked by the staleness tests. |
| Audit A | Stages 1 and 2 | Fable 5.2, a fresh agent, high | Told nothing of the writers' reports: tries to lose a move through the pending pause, hang it, have the journal carry it on, and make the estimate lie. |
| 3.1 | `move-end-text.ts`: the question's words, buttons and default, for Pause and (stage 5) Close and Quit (DOM-free) | Opus 5.5, medium | Words and a small decision table (skip, default flip), unit-tested; written for the three verbs from the start. |
| 3.2 | Pause asks: `move-end-question.ts` (the dialog runner Close shares), the skip rule, the calls, the journal | Opus 5.5, high | `Workspace.pause`, `autosave.hold`, the save point the journal may be waiting on already; a slip here loses the move without a word. |
| 3.3 | While a pause waits: the run card, Activity, the status line, Performance Analysis; Pause pressed again; the stopping text by phase | Opus 5.5, high | Several surfaces kept in step from one progress field; today's wrong stopping text replaced. |
| 3.4 | Abort, a reload of the page, the run ending otherwise while a pause waits | Opus 5.5, high (the agent of 3.3) | The edge cases of the same state. |
| 3.5 | e2e spec `slide-pause.e2e.ts` | Opus 5.5, high | A real engine, a fixture whose moves take seconds, the threshold set by a page parameter; flake-free. |
| 4.1 | The save copy of a running problem, per family (core) | Fable 5.2, xhigh | Position, pending starts, solutions and counts of one moment, taken under the results lock while the run writes them; a copy that Continue cannot carry on, or carries on twice, loses or duplicates solutions. |
| 4.2 | A sliding start searched with the assembler idle, so a fresh Solve's first start has a position to save | Fable 5.2, xhigh | Restructures the sliding run's flow (a start put in pending, the assembler stopped, the start searched from pending); `deliverOnce`, counts and the sliding regression tier. |
| 4.3 | `Document::save` and `saveBytes` while runs are active: the writer's per-problem copy, the 0057 base, the play states, the dirty flag | Opus 5.5, xhigh | The refusal goes for sessions only (jobs still refused); the base must hash what was written; the file is behind at once, so the document stays unsaved. |
| 4.4 | A search's own save at the next level end, without stopping | Fable 5.2, xhigh (the agent of 4.1) | A flag beside the autosave so `state.bin` catches up soon after a Save. |
| 4.5 | Engine and API: `document.save`'s answer says how each solving problem was written; the refusals' words | Opus 5.5, high | Plumbing; the words of "Refused while a solve runs" go. |
| 4.6 | The app: Save and Save As save at once; the journal stops pausing sliding solves; the words the user sees per case; close and Open after a Save during a run | Opus 5.5, high | `files.ts`, `autosave.ts` (`byUser`, `join`, the `pause =` line go), `unsaved_changes.cpp`'s running line, `confirmDiscard`. |
| 4.7 | Tests: save mid-run, reopen, Continue, compare with a straight solve; e2e specs | Opus 5.5, high | Multisets of assemblies, never counts alone; TSan; the specs that encode today's flow rewritten. |
| 4.8 | Save's brief save point for assembly solves: the engine's estimate of a save point's time, the 3-minute bound before and the cap while it runs | Opus 5.5, xhigh | A save point cannot be taken back (a token is never reset): the estimate before asking, and what happens when it overruns, must never leave a run paused or the file wrong. |
| Audit S | Stage 4 | Fable 5.2, a fresh agent, xhigh | Tries to save a file whose Continue loses or repeats a solution, races the copy with the run, and finds a case the words misdescribe. |
| 5.1 | Close and quit always ask with a solve running: the full question (Close Now, Close at End of Move, Cancel) or the short form (Close, Cancel), on stage 3's shared code | Opus 5.5, high | `Files.close` before the unsaved-changes question; what closing really does to each kind of solve checked first and said truly; the default and words from `move-end-text.ts`. |
| 5.2 | A close waiting for the end of the move: the window's banner, a second close, Close Now, Don't Close, the save chosen up front done after the pause | Opus 5.5, xhigh | Timers in two processes (the native ask, `closeTaken`), a window that must always be closable, the unsaved-changes answer kept across the wait. |
| 5.3 | Quit with several windows; an OS shutdown or logout | Opus 5.5, xhigh (the agent of 5.2) | `closeNextForQuit` asks each window and goes on while some wait; the OS case closes at once with no question. |
| 5.4 | The long-search switch waits for the move's end, as its words promise | Opus 5.5, high | `switchLongSearch` pauses (cuts) while its flash and tips say the move is finished first. |
| 5.5 | e2e specs of 5.1 to 5.4 | Opus 5.5, xhigh (the agent of 5.2) | Specs beside the code they check. |
| 6.1 | The CLI: Ctrl-C stops at the level end, a second Ctrl-C at once, a third quits | Opus 5.5, high | A signal handler that only stores atomics; the printing on the main thread; the sliding search has none today. |
| 6.2 | CLI tests (`tests/cli/test_cli.py`) | Opus 5.5, high (the agent of 6.1) | SIGINT sent to a child; the saved search carried on. |
| 7.1 | Engine: `sliding.resumeAdvice` tells the saved search the options do not name (`found`) | Opus 5.5, high | Replaces the patch's probing loop with the engine's own knowledge (the paused run's options; the problem's folders); the care is a solve a file left solving. |
| 7.2 | `resume-text.ts` rewritten for the Switch-era names (DOM-free) | Opus 5.5, medium | Words and the boxes to match, from the patch, reworded as open point 1 settles; unit-tested. |
| 7.3 | Continue asks "Past Results Found" | Opus 5.5, high | `askContinue` beside `offerSwitch` and `askRelaxed`, one question at most, the boxes set to match. |
| 7.4 | Solve warns of past results of a problem that is not paused | Opus 5.5, high (the agent of 7.3) | The same module; the Abort rule. |
| 7.5 | Unit tests and e2e specs of stage 7 | Opus 5.5, high (the agent of 7.3) | The patch's three specs reworked. |
| 8.1 | Decision records, ARCHITECTURE.md, webui-spec, the guide | Opus 5.5, medium | Writing in the repo's style from what the stages recorded. |
| Audit B | Stages 3, 5, 6, 7 and 8 | Opus 5.5, a fresh agent, `/code-review high` | A code review and the flows run in the e2e specs, given the diff and not the writers' conclusions. |

Fixes after an audit go to a new agent of the model and reasoning of the
step that wrote the code at issue, never to the auditor or the writer.
Where Fable is not available, its steps run on Opus 5.5 at xhigh, and the
Status says so.

## Decided (2026-12-08)

The user's answers to the first version's open points:

1. **The default button** is **Pause at End of Move**, and it flips to
   **Pause Now** when the time left in the move is far longer than the
   time already spent on it. "Far longer": the engine's estimate of the
   time left is at least 4 times the time spent (`leftMs ≥ 4 × lostMs`),
   from a `progress` or `phase` basis; a `growth` basis flips only at 8
   times, being rougher; with the time left unknown the default stays
   Pause at End of Move. The ratios are a detail step 3.1 settles from
   stage 1.3's estimate check, and the Done paragraph records what was
   chosen.
2. **No question when 1 minute or less of work on the move would be
   lost** (`lostMs ≤ 60 s`): Pause pauses at once, as today.
3. **The word is "move"** everywhere the Solver speaks (the question, the
   waiting line, the stopping text, the close question, the guide). The
   engine and the API keep "level" as they have it.
4. **No setting** for what Pause does.
5. ~~**Window close and quit while a solve runs**: a question says that a
   solve is in progress and how much work on the move under way would be
   lost. There is no wait-then-close: Close pauses at once, as today.~~
   Replaced by 14 below.
6. **File ▸ Save never cancels or pauses a running solve.** Save writes
   the file with the solve as of its last finished move (sliding) or its
   last save point (other solves), the solve going on; where that is not
   possible, the file holds everything but the solve, the solve going on.
   Stage 4, with the amendment of decision 0034 (and of 0010 and 0024)
   and the words the user sees in each case ("Save during a solve" in
   Behavior). Refined by 10 below for assembly solves.
7. **The CLI's Ctrl-C stage is kept** (stage 6).
8. **Keeping a move's work through a pause** went to its own plan,
   docs/PLAN_FINISHED/SLIDE-PAUSE-KEEP-WORK-PLAN.md.
9. **Resume's wording** is still open: open point 1 lays out the choices.
   Answered on 2026-12-09, see 16.

The user's third answers (2026-12-09), open point 1 (Resume's wording):

16. **The title** is **Saved Search Found** (a(ii)), for Continue's
    question and Solve's warning alike. **The main button** is
    **Continue as <Type>** (b(i)). **Start Over is offered** in the
    dialog, as danger and never the default (c(i)). **What it tells** is
    short: the type, the depth and the options that differ, with the
    disk and folder under a **Details** fold (d(ii)). Not asked, so the
    proposed choices stand: the boxes are set silently with a flash
    (e(i)), and Solve's warning defaults to Cancel (f). Where Behavior's
    draft ("Resume, rewritten for the Switch era") says "Past Results
    Found" or lists every detail in the text, these answers win.

The user's second answers (2026-12-08):

10. **Save during an assembly solve may stop at a save point** (a stop
    and an immediate carry-on that loses nothing, decision 0024) when it
    is brief, under about 3 minutes, so the file is current. Save asks for
    one only when the engine's estimate of its time is under 3 minutes;
    with no estimate, or a longer one, or a save point that cannot be had
    (a run still preparing), Save writes the solve as of its last save
    point, or the file without the solve, and says so; one that overruns
    3 minutes once asked is not waited for (the same fallback), and the
    run is carried on as soon as it reaches it. "Save during a solve" in
    Behavior, step 4.8.
11. **SLIDE-PAUSE-KEEP-WORK-PLAN is not being built now**; the user will
    discuss new plans in a separate chat. It stays a draft, not scheduled,
    apart from 12.
12. **The last-block fix comes here**: a pause that lands as a thread
    finishes a move's last block drops the fully expanded move today
    (`slide_level_search.h:2116-2123`). Step 1.5 fixes it, with its test.
13. **A pause during the visited wait** (the move expanded, waiting for
    the merge into the visited sets) asks the same Pause question with
    that phase's numbers, with no special case: Pause Now loses the whole
    expansion (`lostMs` the move's time so far), Pause at End of Move
    gives the time left before the automatic pause (the visited merge's
    rest from its done/total, then the move's merge), Cancel does not
    pause.
14. **Close and quit ask the Pause question's twin**: **Close Now**
    (losing the move's work, with the amount), **Close at End of Move**
    (waits, then closes by itself; with the time left), **Cancel**. The
    same information, skip rule (no question when 1 minute or less would
    be lost) and default flip (1 above) as Pause, on the same code. This
    replaces 5. Stage 5: the waiting state, quit with several windows, the
    OS shutdown or logout, and the engine's 10 s, which applies to Close
    Now only. Amended by 15: close and quit have no skip rule.
15. **Closing or quitting with any solve running always asks first**
    (the user: "if a solve is running we should say that before
    closing"), whatever kind of solve it is and however little would be
    lost; the 1-minute skip rule is Pause's alone. A sliding solve with
    more than a minute of work at stake gets 14's full question (Close
    Now, Close at End of Move, Cancel, with the work lost and the time
    left); when nothing or almost nothing would be lost (an assembly or
    stacking solve, a sliding move of 1 minute or less, or in its last
    merge) a short form says a solve is running and what closing does to
    it, with **Close** and **Cancel** (the default). The unsaved-changes
    question follows as planned. An OS shutdown or logout still closes
    without asking.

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
    for step 1.1 to pin.
- After the stop the search is saved "at its last whole level"
  (`slide_level_search.h:384-423`, the comment at `:384-393`); the
  offload copies done are kept, those in flight dropped (`offloadFinish`,
  `:365`, `:3188-3202`). On the next Continue the files `state.bin` does
  not name are deleted (`:1210-1245`) and the move is expanded again from
  its start. There is no checkpoint inside a move.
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
  (`:4198`), then autosaves when `SaveCadence` says it is due
  (`:4214-4228`; a minute in, then at least 50 times the last save's
  cost, `base/save_cadence.h:14-38`), so `state.bin` may stand some moves
  behind, always at a finished one. **So the session can hold a
  cancelable "pause at the level end" and arm the save point token itself
  in `onSlideDepth`**, the token requested only at the boundary and never
  reset (decision 0004).
- Only the journal asks for a save point (`web/src/renderer/solver/
  autosave.ts:46-62`, `:465-491`). In a long search it asks and waits at
  most moves' ends, then carries the run on, each time paying the picking
  up of the saved search (decision 0043: mostly seconds, now and then
  minutes). File ▸ Save pauses instead (`:470-471`), and a save asked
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

### Save during a solve

- **The app.** `files.ts:417 saveTo`: with `store.solving` it goes to
  `saveWhileSolving` (`files.ts:437-470`), which asks (`#savePoint`: "Pause
  it to save?" for stacking, "Save at a save point?" otherwise), then
  `solver.saveAtSavePoint(path)` (`app.ts:229`) → `autosave.ts:430` →
  `save()` (`:452`): sliding and stacking runs are paused (`solve.pause`;
  a sliding move under way is cut), assembly runs stopped at a save point;
  each run's end waited for (`:500-504`), `store.save` (`:533`), then
  `solve.continue` for each (`:545-556`). An `invalid_state` answer (a run
  started meanwhile) goes the same way (`files.ts:425-428`). Save As is
  the same with a path.
- **The engine refuses.** `Document::save` (`document.cpp:242-262`) and
  `saveBytes` (`:435-441`, also behind `document.saveRescue`) call
  `checkNotSolving()` (`:1001-1006`): any session active, or any
  background job (analysis, fits). `api/document.json` says "Refused while
  a solve runs: save at a save point".
- **Why.** A session holds `Problem& problem_` (`solve_session.h:578`),
  the document's own problem, and writes it live under `resultsMutex_`
  (`:617`); readers go through `readProblem` (`solve_session.h:447`,
  `document.h:838`), but `io::writePuzzle` reads `puzzle.getProblem(i)`
  directly (`puzzle_file.cpp:380-389`): a data race. And what the problem
  holds mid-run cannot be continued: the run clears the assembler state
  at its start (`solve_session.cpp:663`) and takes the pending starts
  (`:717-738`); time and statistics are added only at the run's end
  (`:814-840`); the position is written only on pause (`storePosition`,
  `:837`). A file in state Solving without `<assembler>` makes Continue
  begin again ("saved without its position", `solve_session.cpp:404-408`;
  `assembler.cpp:65-69`). Decision 0010 says so.
- **Per family.**
  - *Assembly solves* (classic, crowell): a position can be taken only by
    stopping the search (decision 0024; `Assembler::savePosition` is not
    thread-safe while assembling, `assembler.h:181-183`). What exists
    without stopping is the problem as it stood at the run's start, which
    is the last save point or pause.
  - *Sliding*: the search lives in the cache folder; a file needs state
    Solving, the start-finding assembler's position (`canStartSolving`),
    the pending starts (the one under search and those not yet searched),
    the solutions and counts. While a run carries on a pending start, the
    assembler is idle (`solve_session.cpp:717-738`) and its position could
    be copied (today it is cleared first, `:663`); the start under search
    is held only in `onSlidingAssembly` (`solve_session_sliding.cpp:548-590`).
    In a fresh Solve the first start's search runs inside the assembler's
    callback, so there is no position to copy: the common case of a long
    search of one start. A file opened later takes up whatever `state.bin`
    the folder has (its name holds no depth), so the file need not match
    the folder's depth; with the folder gone, `continueStartsOver`
    (`document.cpp:1594-1608`) offers Solve where nothing was counted.
  - *Stacking* (Panex): the run clears the solutions and marks solving
    (`solve_session_stacking.cpp:98-102`); paused-ness is the folder's
    existence (`Document::savedSearch`, `:1514-1537`), and the search saves
    itself as it runs (`panex_search.cpp:1336`, `:1454`). The file needs
    nothing of the run.
- **The dirty flag.** `dirty()` is `solveDirty_ || stamp`
  (`document.cpp:443`); `solveDirty_` is set at each launch (`:1305`) and
  each run's end (`:1823`), cleared by `save` (`:257`). Today a save
  during a solve is dirty again at once (its `solve.continue` is a
  launch). Decision 0057's running line "Save pauses it at a save point
  and saves it." (`unsaved_changes.cpp:1341-1342`) is pinned by
  `tests/unit/app/test_unsaved_changes.cpp:1602`, `:1672`, `:2065-2099`.
- **The other writers.** The journal (`autosave.ts:302`, tick
  `:161-200`): assembly runs at save points, sliding at the move's end,
  stacking never. The rescue copy on change (`rescue.ts:208-219`) never
  writes while a run is active. `solve.exportPaused` needs a pause
  (`files.ts:561`).
- **Tests that encode today's flow**: `test_document_solving.cpp:142`
  (`saveBytes` refused), `files.e2e.ts:826-860`, `sliding.e2e.ts:1105-1280`
  and `:2051-2110`, `web/tests/engine/solving.test.ts:80-130`.

### Where the app and the CLI pause

| Path | Today | Lost mid-move |
|---|---|---|
| Pause button (`run-card.ts:498`, `:645`) | `Workspace.pause` (`workspace.ts:1905-1923`) calls `solve.pause`, no question | yes |
| Stopping text (`run-text.ts:502-540`, `stopDetails`) | "Pausing: finishing the level under way, which can't be cut short" whatever the phase | (wrong words) |
| File ▸ Save, Save As | pauses (decision 0034's choice) | yes |
| The journal (`autosave.ts`) | save point, waits for the move's end, carries on | no (picking up each time) |
| Long-search switch (`workspace.ts:752-831`) | `solve.pause` at `:801`, while its flash (`:793`), doc comment (`:754-756`) and tips (`long-search.ts:153`, `:164`) say the move is finished first | yes |
| Abort (`workspace.ts:1977-2067`) | asks, then `solve.abort` | everything, as meant |
| Window close (`shell/files.ts:474-530`; `main/index.ts:987-1005`, `:1021-1022`) | asks only about unsaved changes; the engine's end pauses its solves (`solve_session.cpp:166-170`, `engine/engine.cpp:480-483`) | yes, unsaid |
| Quit (`main/index.ts:1158-1174`; `main/engine-stops.ts:16`, 15 s cap; `main/engine-host.ts:149-169`, kill after 10 s) | as close | yes, unsaid |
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
  first move, leaving the saved search behind, is step 7.1's first check.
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
  (the Performance Analysis' word). The app says "move" everywhere
  (decided); the engine and the API say "level" (`solve.savePoint`,
  `slideLevelMs`), as they do now.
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
- **Save copy**: a running problem as a file holds it, taken by its solve
  session at one moment while the run goes on: the solve as of its last
  finished move (sliding), its last save point (other solves), or none.
- **Past results**: a saved search of the problem in the cache folder
  (`solve.searchFolders`).

## Behavior

### The Pause question

Pressing **Pause** on a sliding solve whose move under way would lose more
than a minute (`slideMove.lostMs > 60 s`) and can wait for its end
(`slideMove.canWait`) asks:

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
(danger), **Pause at End of Move**. Escape is Cancel.

**The default** (decided): Pause at End of Move, primary; Pause Now
instead, still drawn as danger, when the time left is far longer than the
time spent: `leftMs ≥ 4 × lostMs` with `leftFrom` `progress` or `phase`,
`≥ 8 × lostMs` with `growth`; with the time left unknown, Pause at End of
Move. Where Pause Now is the default the text adds a line: "Waiting would
take far longer than the work it saves." (The ratios are step 3.1's to
settle.)

The second sentence depends on what the engine knows (`leftFrom`):
- `progress`: "About 24 min of it is left, from how far it has got
  through the move."
- `phase`: "About 3 min of it is left: its last merge, from how far that
  has got."
- `growth`: "About 24 min of it is left, judged from how the moves' times
  grow."
- unknown: "How long it has left is not known yet." (the first moves, a
  move already longer than the forecast gave it, a move whose counts say
  too little yet).

**The same question in every phase that cuts** (decided, 13): during the
expansion and during the visited wait alike. In the visited wait the move
is expanded and waits for the merge into the visited sets; a pause there
drops the whole expansion, so `lostMs` is the move's time so far, and
`leftMs` comes from the `phase` basis (the visited merge's rest at its
rate, then the move's merge estimated as "The estimate" says). The words
differ only where the numbers do ("About 6 min of it is left: its merge
into the arrangements already seen, then its last merge."); the skip rule
and the default are the same, and there is no special-case wait.

No question, and Pause pauses at once as today, when:
- 1 minute or less of work on the move would be lost (decided), or
  nothing (only its last merge is left: `lostMs` 0), or no move is under
  way (picking up, preparing, between moves);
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
- **The journal while it waits**: until stage 4 lands, the journal's save
  point may be pending already. The user's pause holds the run
  (`autosave.hold`), the run ends with `pausedAtLevelEnd` and `atSavePoint`
  false, so the journal writes its copy of the paused solve and does not
  carry it on; Keep Searching cannot take the journal's save point back (a
  token is never reset), so the search stops at the move's end for the
  journal, which carries it on. Once stage 4 lands the journal no longer
  stops sliding solves, and Keep Searching is a true cancel.
- **File ▸ Save while it waits** (after stage 4): saves without touching
  the solve or the pending pause.

### The stopping text, by phase

`stopDetails` (`run-text.ts:502-540`) stops saying the move "can't be cut
short". While a pause stops: in the expansion or the visited wait
"Pausing: move 179 is cut short (searched again at Continue); then the
search is saved to disk for Continue."; in the last merge "Pausing:
finishing move 179's last merge, which can't be cut short; then …". It
reads the phase from `slideMove` (`cut`, below). The abort variant
follows; the carry-on variant (a save's pause) goes with stage 4.

### Save during a solve

File ▸ Save and Save As with solves running write the file and pause no
run (decided, 6): no question first, and no stop of a sliding or stacking
search. An assembly solve alone may be stopped at a brief save point and
carried on at once (decided, 10, below). Each running problem is written
from its save copy:

| Running problem | What the file holds | The solve |
|---|---|---|
| Sliding, the assembler idle (a run carrying on pending starts; and every run once step 4.2 is built) | State Solving: the assembler's position, the pending starts (the one under search first), the solutions and counts found so far, the moves' times; the search itself is the cache folder's, at its last finished move | goes on |
| Sliding, the assembler busy (before step 4.2: the first start of a fresh Solve) | The problem as it stood at the run's start (its last pause or save point), or with none, everything but the solve | goes on |
| Assembly solve (classic, crowell), a brief save point to be had | The solve as of now: Save asks for a save point, writes the copy taken there (position, pending take-aparts, solutions, counts) and carries the run on at once | stops for seconds, goes on, nothing lost |
| Assembly solve, no brief save point (estimate unknown or 3 minutes or more; still preparing; overran 3 minutes once asked) | The problem as at its last save point or pause (the journal's, a minute in, then minutes apart); none before the first: everything but the solve | goes on (one asked and overrun is carried on as soon as it is reached) |
| Stacking (Panex) | The problem as before the run: the search is the cache folder's, carried on from the file while the folder is there | goes on |
| Analysis or fit under way | Refused as today ("wait for it to finish") | — |

**The brief save point** (decided, 10; step 4.8). An assembly run's save
point is the assembly threads stopping where they stand (milliseconds:
each task is left exactly, decision 0024) plus the take-aparts under way
finishing (the queued ones are written as pending), then the copy, then
`solve.continue`. Its length is the longest take-apart under way, so the
engine can bound it before asking:
- **Before**: `SolveProgress.savePointMs`, the engine's estimate of how
  long a save point would take now: for each take-apart under way, the
  mean time of the take-aparts finished in this run (at least 5 of them)
  less the time it has run, the largest of these; 0 with none under way;
  null when not known (fewer than 5 finished, a run still preparing).
  Save asks for a save point only when it is known and under 3 minutes
  (`kBriefSavePointMs`, the app's constant).
- **While it runs**: the app waits at most 3 minutes from asking. Past
  that it writes the fallback copy (the last save point's, or without the
  solve) and tells it; the run, which cannot be un-asked, is carried on by
  the app as soon as it reaches the save point (as the journal does,
  `atSavePoint`), and nothing is lost.
- **Meanwhile** the run card says "Saving: stopping the solve at a save
  point (take-aparts finishing, at most about 40 s)…", not "paused", and
  Pause, Abort and the close question work as ever (an Abort wins and the
  save writes the fallback).
- The journal keeps its own save points for assembly runs as today; a
  Save asked while the journal waits for one joins it (the copy taken
  there written to the file too).

"Everything but the solve" is the problem as it was before this Solve:
the definition, and the results of an earlier solve where Solve has not
dropped them yet; never a state Solving without its position. A search
asked by Save to catch up: the sliding search writes `state.bin` at the
next level end without stopping (step 4.4), so a crash after a Save loses
little of what the file names.

What the user sees after the Save (a flash of 6 s, and the same line in
the status bar's tooltip until the next save):
- Sliding, at its last finished move: "Saved. The solve goes on: the file
  holds it as of move 179, its last finished move, with 0 solutions so
  far. Opening the file later carries the saved search on from wherever
  it has got to."
- Assembly, at a brief save point: "Saved. The solve goes on: the file
  holds it as it stands now (1,204 solutions)."
- Sliding or assembly, as at its last save point: "Saved. The solve goes
  on: the file holds it as it stood 3 min ago (1,204 solutions); what it
  has found since goes into the next save." For an assembly run, with the
  reason: "(a save point now would take longer than 3 minutes: a
  take-apart is still running)", "(it took longer than 3 minutes to
  reach)", or "(how long a save point would take is not known yet)".
- Without the solve: "Saved, without the solve of Problem 1: it goes on,
  and the file holds the problem as it was before Solve. Save again in a
  minute or so to include it." (assembly; sliding before step 4.2: "…
  Save again once the search has finished its first start, or pause it
  and save.")
- Stacking: "Saved. The solve goes on: its search is kept in the cache
  folder, and the file carries it on from there."
- Several problems: one line each, at most three, then "and N more".

The document stays unsaved while a solve runs after such a Save (the file
is behind at once, as it is today after Save at a save point): the
unsaved mark stays, and its list (decision 0057) says "Problem 1 is
solving: saved as of move 179; what it finds after that is not in the
file." Closing or opening another puzzle then asks the close question
(below) and, for the rest, the unsaved-changes question, which does not
count a running solve as a change the user must save again.

**The other writers.**
- **Save As**: the same as Save, to the new path.
- **The crash recovery journal**: sliding solves are written from their
  save copy, with no save point and no pause (no more picking up at each
  move's end); assembly solves keep the journal's save points, which are
  lossless and are what makes their save copy recent; stacking solves are
  written from their save copy for the first time (their Play tab games
  reach the copy too).
- **The rescue copy on change** (`rescue.ts`): as today, it does not write
  while a run is active; the journal covers that time.
- **`solve.exportPaused`**: still needs a paused solve (unchanged).

Decision 0034's last paragraph ("A save the user asks for does not wait
for a level's end: it pauses the search") is amended: a save the user asks
for never stops a sliding search, and the journal no longer asks a sliding
search for a save point. 0010's "a puzzle saved while a solve runs has
none" and 0024's "File ▸ Save during a solve pauses" are amended with it:
an assembly solve is stopped by Save only at a save point known to take
under about 3 minutes, and carried on at once.

### The close and quit question

Closing a window, or quitting, while any solve of its puzzle runs always
asks first (decided, 14 and 15), before the unsaved-changes question,
from the same code as Pause (`move-end-text.ts`, `move-end-question.ts`).
A sliding solve with more than a minute of work at stake gets the full
question:

> **Close Now or at the End of the Move?**
>
> Problem 1 is solving, on move 179, which has run for 1 h 32 min. About
> 24 min of it is left, from how far it has got through the move.
>
> **Close at End of Move** waits until move 179 is done, then pauses the
> solve, saves it and closes the window by itself.
>
> **Close Now** closes at once. The 1 h 32 min of work on move 179 is
> thrown away and searched again at Continue; the 178 moves before it are
> kept.

Buttons: **Cancel** (the window stays, the solve goes on), **Close Now**
(danger), **Close at End of Move**; **Quit Now** and **Quit at End of
Move** when quitting. The words for the time left, the phases (the
visited wait included) and the default flip are the Pause question's
(decided 1, 13); the skip rule is not (decided 15).
- **The short form**, when nothing or almost nothing would be lost (an
  assembly or stacking solve; a sliding move of 1 minute or less, or in
  its last merge):

  > **A Solve Is Running**
  >
  > Problem 1 is solving (1,204 solutions so far). Closing pauses it where
  > it stands, losing no work. Save the puzzle (asked next) to keep it:
  > Continue carries it on when the file is opened again. Without saving,
  > what it found since the last save is lost.

  Buttons: **Close** (**Quit** when quitting) and **Cancel**, the default
  (Escape). The middle sentences by kind, from what closing really does
  (the engine's end pauses each run, `~SolveSession` calling `pause()`,
  `solve_session.cpp:166-170`; the window then discards its rescue copy,
  `files.ts` `discardRescue`; step 5.1 checks each before it words them):
  - assembly: as above; the run's position lives only in the document,
    so only a save keeps it;
  - stacking: "Closing pauses it; its search is kept in the cache folder,
    and Continue carries it on from there when the file is opened again,
    while the folder is there.";
  - sliding, 1 minute or less of the move: "Closing pauses it on move 12;
    the 40 s of work on that move are searched again at Continue, and the
    moves before it are kept in the cache folder. Save the puzzle (asked
    next) so that the file carries the search on."
- **Several solves** in the window: one line each; the full question when
  any sliding move would lose more than a minute (the others' lines in
  the short form's words inside it), else the short form; the default
  flip is judged on the move that would lose the most; Close at End of
  Move waits for each long move to end and pauses the rest at once.
- A sliding solve that cannot wait (`canWait` false): its line says the
  work is lost; Close at End of Move is offered only if another can wait.

**The unsaved-changes question comes next, at once**, so the user can
leave: its answer is kept, and acted on after the solves have paused (Save
then writes the file with the solves paused one move further; Don't Save
closes; Cancel there cancels the close and the pending pauses).

**While a close waits** (5.2):
- The engine holds a pending pause for each solve (stage 1's
  `solve.pauseAtLevelEnd`); the window shows a banner over the stage:
  "Closing when move 179 ends: about 24 min left. [Close Now] [Don't
  Close]", the time counted on as the Pause wait's is, and the run card
  shows the pending pause as stage 3 does.
- **Don't Close** takes the close and the pending pauses back; the window
  and the solves go on. **Close Now** pauses at once (cutting the move,
  as the question said) and closes.
- Closing the window again (its close button, Cmd-W) shows the same
  choices as a question: **Keep Waiting** (default), **Close Now**,
  **Don't Close**.
- Pause, Abort and the rest of the window work as during any pending
  pause; an Abort that leaves no solve running closes the window (the
  close was asked).
- A run that ends otherwise meanwhile (finished, a disk stop, a failure)
  counts as ended; the window closes once every waited solve has ended
  and the kept save answer is done. A save that fails then keeps the
  window open and says why.
- The main process's native ask (`CLOSE_TAKEN_MS`, `main/index.ts:987-1005`)
  does not fire while the window waits by the user's choice: the close is
  held as taken, and released when the window closes or Don't Close is
  chosen.

**Quit with several windows** (5.3): the quit asks each window in turn
(`closeNextForQuit`); a window answered Quit at End of Move waits on its
own while the quit goes on to the next; the app quits when the last
window has closed (the dock icon and the menus stay meanwhile). Cancel
in any window ends the quit there: the windows that close now have
closed, those already waiting keep waiting and close themselves (each
was answered), and the rest stay open.

**An OS shutdown or logout** cannot wait for a move: it closes at once
with no question (Electron's `powerMonitor` `shutdown` on macOS and Linux,
`session-end` on Windows), each solve paused as today, the move cut and
written to the log by step 1.4's line ("cut short at shutdown").

**The engine's 10 s** (`main/engine-host.ts:149-169`, the quit's 15 s cap,
`main/engine-stops.ts:16`) applies to Close Now and the OS case only:
after Close at End of Move the solves are paused and saved before the
window closes, so the engine ends at once.

### The other pause paths

| Path | After this plan |
|---|---|
| File ▸ Save, Save As | Never pause (stage 4, above). |
| Long-search switch, "Continue as Relaxed" / "Use Less Disk" (step 5.2) | Waits for the move's end as its words already promise (`pauseAtLevelEnd`, then the switch's `solve.continue`); the flash "Finishing move 179 (about 24 min), then going on keeping only the newest moves"; Pause pressed meanwhile offers Pause Now, which drops the switch. Where it cannot wait (`canWait` false) it pauses as today and its words say the move is searched again. |
| Window close, quit (stage 5) | The close and quit question, above: Close Now, Close at End of Move, Cancel. |
| Disk stop; Free Disk and Continue | Unchanged: nothing is lost. |
| A failed write mid-move | Unchanged; the note already says the search was saved at its last whole move. |
| CLI (stage 6) | First Ctrl-C: "Stopping at the end of move 179 (about 24 min left). Press Ctrl-C again to stop now: the 1 h 32 min of work on move 179 would be searched again." Second: stop now, saved at its last whole move. Third: the default handler (the process ends). |
| Python module | Has no pause; unchanged. |

### Resume, rewritten for the Switch era

The behavior; the words (title, buttons, how much is told) are open point
1, and the draft below uses its proposed choices.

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
searches for Solve on purpose. (After stage 4 a file saved during a solve
holds that solve, so this case comes mostly from older files and undo.)

### The API

- `solve.pauseAtLevelEnd {problem, on}` → `Empty`. `on: true` asks the
  sliding run to pause at the end of the level under way, saved, nothing
  cut; `on: false` takes it back while the level has not ended. Refused
  `invalid_state` with no run active; `unsupported` on other grids and
  where the run cannot wait (`slideMove.canWait` false). A `solve.pause`
  meanwhile wins, as today. Never resets a token: the session's flag is
  turned into the save point's request in `onSlideDepth`.
- `SolveProgress.slideMove` (null unless a sliding run is on a level):
  `level` (the move it makes, depth + 1; between two moves the move just
  made while `made` is true, so a pause at the move's end asked or
  waiting is always taken at the end of move `level`), `made`,
  `runningMs` (the move's own work, since it began; 0 between two moves),
  `lostMs`, `leftMs` (null when not known and between two moves; never
  0), `leftFrom` (`progress`, `phase`, `growth` or null), `cut` (whether
  a pause now cuts it: false in the last merge), `done` and `total` (the
  level's arrangements expanded in the pass under way, out of the level's
  size), `part` and `parts`, `canWait`, `pauseAtEnd`.
- `SolveProgress.pausedAtLevelEnd`: the run paused at the level end asked
  for and for nothing else (then `atSavePoint` is false).
- `SolveProgress.savePointMs` (stage 4): of an assembly run, the engine's
  estimate of how long a save point would take now (the longest
  take-apart under way's expected rest, from the mean of those finished
  in the run, at least 5); 0 with none under way; null when not known and
  on sliding and stacking runs.
- `document.save` and `document.saveBytes` (and `saveRescue`) accepted
  while solves run (stage 4); still refused while an analysis or fit runs.
  `document.save`'s answer gains `solving`: for each running problem how
  it was written (`kind`: `move`, `now` (a brief save point), `savePoint`
  (the last one), `beforeRun`, `left`; the move or the age; the solutions
  written; with `savePoint` or `left` of an assembly run, why no brief
  save point: `long`, `unknown`, `overran`, `preparing`), for the app's
  words. The brief save point itself is the app's: it asks
  `solve.savePoint`, waits for `atSavePoint` at most 3 minutes, saves,
  and continues the run, as the journal does.
- `sliding.resumeAdvice` gains `found` (stage 7): with `savedAs` none, the
  paused solve's saved search those options do not name: its naming
  options (as `SlidingOptions`), `type`, `storage`, `depth`, `bytes`,
  `folders`, `differ` (the labels of the options that differ, as the
  refusal names them); null otherwise.
- The words of `solve.pause` and `solve.savePoint` corrected (a pause cuts
  the level under way of a sliding search; `solve.pauseAtLevelEnd` waits
  for it).

### The estimate (step 1.3)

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

As built after Audit A (its findings 2 to 4, below): the pass's time is
split between expanding and the threads' writing of what they reached
(runs sorted and written, in the pass and after its last block), the
writing estimated at the share of the expansion it had in the passes
before or in the last whole level; each end's split of its last level
outlives the run (one search, one depth; not saved); `growth` is that
level's time scaled by the two levels' sizes where the engine has timed
one, the forecast's time otherwise; nothing is told between two moves and
0 never.

Precision is "about": the page rounds as `counterText` does
(`performance.ts`), and never shows seconds above ten minutes.

### Cost and risks

| Stage | Files (about) | Lines (about) | Risky part |
|---|---|---|---|
| 1 | 6 | 700 (400 tests) | the flag at the boundary; the journal's save point beside it; the estimate's inputs in parts |
| 2 | 9 | 500 | words that promise only what the engine does |
| 3 | 7 | 800 (300 tests) | the journal's hold; the question never skipped when it matters, never asked when it does not |
| 4 | 20 | 2,300 (1,000 tests) | a save copy Continue cannot carry on, or carries on twice; the sliding flow restructured (4.2); writing beside a live run; the brief save point's bound and overrun (4.8); the many tests of today's flow (rough: 6 to 9 days) |
| 5 | 9 | 900 (400 tests) | the close timers in two processes; a window that waits and must stay closable; quit across windows; the save answer kept across the wait |
| 6 | 2 | 250 (100 tests) | signal safety |
| 7 | 10 | 1,100 (450 tests) | one question at most beside main's; the file-left-solving case |
| 8 | 8 | 400 | none |

## Rules for every stage

1. Work only in the worktree stage 0b makes,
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
   `"[sliding]~[slow]~[.]"` and the new `[pause]` and `[save]` cases, the
   sliding `[slow]` cases a stage touches, ASan on the new cases and TSan
   on the new `[parallel]` ones, `ctest --preset dev -R
   "^(contract|cli|api-docs)"`, `just regress --tier sliding` after a core
   change (stage 4 also `--tier all` with `--solver classic` and
   `crowell`, the session being shared), `just check-names`, `just check`
   on the changed C++ files, `just app-check`, `just app-test`, the e2e
   specs a stage touches (`npx playwright test tests/e2e/<file>` in
   `web/` after `npm run build`). Never `just gate`, `just test-all`, all
   of `just test-asan`, or the whole e2e suite unasked. Tell the user each
   run's expected time first (docs/TEST-SUITES.md); a run far from it is
   looked into, and the file updated.
5. New C++ cases carry `[pause]` or `[save]` beside their module's tag
   (`[solve]`, `[app]`, `[engine]`); each is shown to fail without the
   change it covers where practical, and the report says which. A stop is
   landed in a phase by the search's own callbacks (`onDepth`, the phase
   tell, `onPart`), never by sleeping.
6. **Stages commit as they go** (the user's request for this plan): a
   stage whose tests are green and whose Done paragraph is written is
   committed by the coordinator with the message the stage's agent
   reports. Agents never commit, amend, rebase, switch branches or push.
   An audit's fixes are a commit of their own after it. Nothing is pushed
   or merged into main unasked.
7. A saved search of an earlier version is found and carried on as it was
   (decision 0043); `state.bin` and the level files keep their formats,
   and a puzzle file saved during a solve is one an earlier version reads
   (the same elements, written from the save copy).
8. A stage that turns out much bigger than written, or needs a change the
   plan does not name, stops and says so.

## Status

- [x] Stage 0: this plan (2026-12-07; revised 2026-12-08 with the user's answers)
- [x] Stage 0b: the worktree (`feature/slide-resume-pause`), from main — Opus 5.5, low (done 2026-12-09)
- [x] Stage 1: the pause at the level end, the move's numbers and the last-block fix (core) (done 2026-12-09) — Opus 5.5 high (1.1), Fable 5.2 xhigh (1.2, 1.4), Fable 5.2 high (1.3), Opus 5.5 xhigh (1.5)
- [x] Stage 2: engine and API — Opus 5.5, high (2.1, 2.2), medium (2.3) (done 2026-12-09)
- [x] Audit A: stages 1 and 2 — Fable 5.2, a fresh agent, high (done 2026-12-09: go with fixes, fixed)
- [x] Stage 3: the Pause question in the app (web) — Opus 5.5, medium (3.1), high (3.2 to 3.5) (done 2026-12-09)
- [x] Stage 4: Save never pauses a solve (core, engine, web) — Fable 5.2 xhigh (4.1, 4.2, 4.4), Opus 5.5 xhigh (4.3, 4.5 with 4.8, 4.6 with 4.8), high (4.7) (done 2026-12-09)
- [x] Audit S: stage 4 — Fable 5.2, a fresh agent, xhigh (done 2026-12-09: go with fixes, fixed in 554ff9f; finding 5 in step 5.1)
- [x] Stage 5: Close Now or at the End of the Move; quit; the long-search switch (web, main process) — Opus 5.5, high (5.1, 5.4), xhigh (5.2, 5.3, 5.5) (done 2026-12-10)
- [x] Stage 6: the CLI — Opus 5.5, high (done 2026-12-09)
- [x] Stage 7: Resume, rewritten against main (engine, web) — Opus 5.5, high (7.1, 7.3 to 7.5), medium (7.2); open point 1 answered (Decided 16) (done 2026-12-10)
- [x] Stage 8: decision records, docs, guide — Opus 5.5, medium (done 2026-12-10)
- [x] Audit B: stages 3, 5, 6, 7 and 8 — Opus 5.5, a fresh agent, `/code-review high` (done 2026-12-10: go with fixes, fixed)
- [x] The final `just gate` (2026-12-10): every group passed but `test-all release`, whose two timing-bound save tests were made robust in a1a95c9 (Opus 5.5 xhigh; Fable 5.2 was unavailable); the plan moved to `docs/PLAN_FINISHED/`

## Running the plan: the coordinator

The plan is run by a coordinator session that does no step's work itself:
it starts one agent per step (or per group of steps marked "the agent of X")
with the model and reasoning of "Who runs each step", checks what comes
back, commits each finished stage (rule 6), and reports to the user, as
docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md's "Running the plan: the
coordinator" does. Before stage 0b it reads this whole plan; stage 7 waits
for the user's answer to open point 1.

### The shared preamble (first in every prompt)

```
You are running <step(s)> of the plan
docs/PLAN_FINISHED/SLIDE-RESUME-PAUSE-PLAN.md, in the git worktree
/Users/colin/git/shapelogic/feature_slide-resume-pause (branch
feature/slide-resume-pause). Use absolute paths into the worktree for every
command and file.

Read first: AGENTS.md and CLAUDE.md in the worktree; the plan's Context,
"Decided (2026-12-08)", "What the code does today", Terms, Behavior,
"Rules for every stage" and your stage; the sections of
docs/ARCHITECTURE.md for the modules you change; decisions 0034, 0043 and
0055 in docs/decisions/ (and 0030 for stage 1, 0010 and 0024 for stage 4,
0057 for stages 4 and 5).

Rules:
- Never commit, amend, rebase, switch branches or push. Leave the work in
  the worktree; put the stage's commit message in your report. The
  coordinator commits.
- Work only in the worktree. Never read or write outside
  /Users/colin/git/shapelogic/ and your scratchpad. Never touch the main
  checkout (read-only: tmp/resume-dialog-uncommitted.patch for stage 7),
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
- When done: tick your stage in the plan's Status and write its
  "Done (<date>): ..." paragraph (what was built, the tests, each run with
  its result and time, what was not tested and why). Add an
  ARCHITECTURE.md map line for each file added.

Your final message is all the coordinator reads. Give: the files changed;
each test run with its result and time; what was not run and why; what
you are unsure of; the commit message.
```

## Order, and what can be built apart

```
0b ──> 1 ──> 2 ──> Audit A ──> 3 ──> 5 ───────────────┐
 │      └────────> 6 (after 1) ───────────────────────┤
 ├──> 4.1, 4.2 ──> 4.3, 4.4 ──> 4.5 ──> 4.6 (after 3) ──> 4.7 ──> Audit S ─┤
 └──> 7.1 (after 2) ──> 7.2 ──> 7.3-7.5 (after 4.6, open point 1) ────────┴──> 8 ──> Audit B
```

- 1 before 2: the engine sends what the session holds.
- 4.1 to 4.4 (core) can begin beside 1: they share the solve session's
  files with 1.2 and 1.3 (`solve_session*.cpp`), so they go one after
  another or in separate agents that merge with care; 4.5 after 2 (one
  `api-docs` and one recording run at a time).
- 6 needs only stage 1's core (the CLI drives the search, not the
  engine), and touches `cli/` alone.
- 3, 4.6, 5 and 7.3 to 7.5 share `workspace.ts` or `autosave.ts`: one
  after another.
- 7.1 (engine) touches nothing of stages 1 to 6 but `api/` and the
  recordings.
- 8 drafts after Audit A and finishes after 7.

## Stage 0: this plan

**Commit message.** `Plan: Pause at the end of the move, Save that never pauses, and Resume of a paused search the options do not name`

Done (2026-12-07): this file, committed on main in 2330008. Revised
(2026-12-08) with the user's answers; stage 0b carries it into the
worktree's first commit. Revised again (2026-12-09) with the user's answer to open point 1
(Decided 16).

Done (2026-12-09), stage 0b: the worktree and branch made from main at
455077f; `just build` (69 s), `just build release` (110 s) and `just
app-install` (27 s) passed with no warnings.

## Stage 0b: the worktree

**0b.1 (Opus 5.5, low).**
- Check that no branch `feature/slide-resume-pause` and no folder
  `/Users/colin/git/shapelogic/feature_slide-resume-pause` exist; if one
  does, stop and say so.
- `git -C /Users/colin/git/shapelogic/shapelogic worktree add /Users/colin/git/shapelogic/feature_slide-resume-pause -b feature/slide-resume-pause main`
- If main's copy of this plan is older than the revised one, copy the
  revised plan into the worktree's `docs/PLAN_REVIEW/`; the coordinator
  commits it there as stage 0's revision.

**0b.2 (Opus 5.5, low, the agent of 0b.1).** In the worktree: `just build` (dev), `just build
release`, `just app-install`.

**Tests.** None beyond the builds.

## Stage 1: the pause at the level end, the move's numbers and the last-block fix (core)

**1.1 Today's pause pinned (Opus 5.5, high).** In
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
before 1.2.

**1.2 The pending pause at the level end (Fable 5.2, xhigh).**
- `SolveSession::pauseAtLevelEnd(bool on)`: an atomic flag in `slide_`
  (one per run, cleared at the run's start and end), with
  `canWaitAtLevelEnd()` (a sliding run that searches, with a work folder,
  not over text keys, and in a search that polls the save point; the half
  searches of a window after its meeting and the search from the start
  alone checked and decided). Refusals as "The API" says.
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

**1.3 The move's numbers (Fable 5.2, high).**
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
  recorded in the Done paragraph with each basis's error, for step 3.1's
  default ratios; a basis off by more than half at 50% is reworked or
  dropped to the next.

**1.3, added after 1.1 (2026-12-09).** Step 1.1 found two differences
in the phase tell (not in what a pause keeps), both 1.3's to fix or work
around: (a) with the session's pool (`search.threads` 0, so `threads_`
equals the pool's cores), `expand` counts one expanding thread more than
`pool_->run(threads_ + 1)` runs (`slide_level_search.h:2038-2039`,
`:2125`), so `SlidePhase::Visited` is never told and the visited wait
reads as expanding: fix the count; (b) a later part's expansion is told
as Merging (`:2265`), so the phase alone cannot say only the last merge
is left: `cut` comes from `onPart` and the phase together.

**1.4 Log lines (Fable 5.2, xhigh, the agent of 1.2).** "Paused: move 179 cut short after
1 h 32 min, to be searched again at Continue." and "Paused at the end of
move 179, as asked: nothing to search again." through the session's log,
as the other sliding lines go; at an OS shutdown (stage 5) "cut short at
shutdown".

**1.5 The last-block fix (Opus 5.5, xhigh).** Decided (12), moved from
docs/PLAN_FINISHED/SLIDE-PAUSE-KEEP-WORK-PLAN.md. In `expand`
(`slide_level_search.h:2116-2123`): a thread checks the stop after it
finishes a grab, and a pause that lands as the last grab ends sets the
halt after every block is done, so `finishAll` is skipped and the fully
expanded move is dropped. A halt seen when the thread's grab was the last
(`b1 >= blocks`, no block left to take) is not a halt of the step: every
thread flushes (`finishAll`), the expansion returns not halted, and the
move goes on to its visited wait and merges as any expanded move does (a
pause there then asks or cuts as Behavior says). A test that lands a stop
on the last grab (a test hook at the grab's end, beside `onVisitedMerge`,
`sliding_search.h:1107-1112`, never on in the app; shown to fail without
the fix): the move kept as far as the pause allows, the level files those
of a run never stopped; `[solve][pause][parallel]` under TSan. Step 1.1's
cases are run again after it.

**Tests.** The `[pause]` cases, `"[sliding]~[slow]~[.]"`, the sliding
`[slow]` cases the saved search touches, ASan on `[pause]`, TSan on the
`[pause][parallel]` cases, `just regress --tier sliding`, `just check` on
the changed files.

**Done when.** A pause asked at the level end leaves the search one level
further with nothing to redo, on every fixture of 1.1; taken back before
the boundary it changes nothing; a pause on the last block no longer
drops the expansion; the estimate's check is recorded.

**Commit messages.** `Sliding search: a pause on a move's last block no longer drops the expanded move` (1.5, first: a bug fix that stands alone), then `Sliding search: a pause at the end of the level under way, and what a pause now would lose and how long the level has left` (1.1 to 1.4).

Done (2026-12-09), in five commits on the branch (1.1 db48f6b, 1.5
837772b, 1.2 and 1.4 41fe8b1, 1.3 after them), each step by its agent:

- **1.1** pinned today's pause in `tests/unit/solve/test_sliding_pause.cpp`
  on `settledHeartBoard(1)` with no grid (nested, both ends; the moves
  from depth 8 to 12 expand 4,199 to 19,013 arrangements; every set a
  file). Every phase is as "What the code does today" says: the expansion
  and the visited wait lose the move, the last merge keeps it, an earlier
  part's merge loses it, a pause while picking up leaves the saved search
  byte for byte. Two differences in the phase tell, both given to 1.3: the
  visited wait was never told with the session's pool, and a later part's
  expansion is told as Merging. The board's depth-13 level has no fixed
  bytes with two threads (`runMerge` cuts its merge by the runs' blocks),
  so bytes are compared up to depth 11.
- **1.5** `expand` looks at the stop before each grab: a pause heard once
  no block of the last pass is left to take lets the threads finish and
  flush, and the move goes on to its merges (the visited merge beside it,
  if still running, cuts it there). The rule is "no block left", not
  `b1 >= blocks` (the last grab's thread is not always the last to
  finish); the check went before the grab (after it, a small level's last
  pass paused as it began was kept). Test hook `SlideSearch::onGrab`;
  shown to fail without the fix.
- **1.2 and 1.4** `SolveSession::pauseAtLevelEnd(on)` and
  `canWaitAtLevelEnd()`; the wish (per run) becomes the save point's
  request in a new `SlideSearch::onLevelEnd`, told right before the level
  search polls `savePoint`, not in `onSlideDepth` as written (the halves
  of a path replace `onDepth` but keep `onLevelEnd`, and the wish can be
  taken back until the poll). The run ends Paused with `pausedAtLevelEnd`,
  never `atSavePoint`; a `solve.pause` or abort meanwhile wins (after a
  `solve.pause`, `pausedAtLevelEnd` is false even when nothing was cut);
  found, met, nothing left and the disk stop at that level end end as
  themselves. Decided: the halves of a window search and the search from
  the start alone can wait; refused `unsupported` without a work folder,
  over text keys, before the search tells its depth (preparing, picking
  up, a switch), in a count-only run and once stopping; `invalid_state`
  with no run; `on: false` always succeeds while a run is active; the
  wish outlives a start whose search ends by itself. Progress:
  `slideCanWait`, `slidePauseAtEnd`, `pausedAtLevelEnd`. Log lines as
  written, with `PauseReason::Shutdown` for stage 5 and `levelCut` telling
  a cut; only for a saved search.
- **1.3** `SlideMoveTell` (`SlideSearch::moveTell`): stage, level size,
  arrangements of the pass, pass of how many, whether a pause now cuts,
  each end's last level's split (expansion, merges, tail; not saved).
  `slideMoveEstimate` in `slide_forecast.{h,cpp}` (pure, unit-tested)
  gives `cut`, `lostMs`, `leftMs`, `leftFrom`; `SolveProgress::slideMove`
  carries them with `level`, `runningMs`, `done`, `total`, `part`,
  `parts`, `canWait`, `pauseAtEnd` (absent while picking up and in a
  path's halves). The visited wait is now told (counted by blocks, not
  threads). The phase still tells a later part's expansion as Merging:
  stage 2 and the app read `slideMove.cut` and `part`, never
  `slidePhase`. Departures from "The estimate": `onPart` not connected
  (the tell is called at the same point); the visited wait at its own
  merge's rate; the merges timed from earlier passes or the last level's
  split, their done/total only a floor (alone it told 37% too little).
  **The check** (`slide_swapped_fifteen`, nested, 256 MB memory, release,
  10 threads, moves 53 to 62, 21 to 122 s): `progress` mean -5% (at once)
  and -13% (later parts), worst -34%; `phase` where a pause cuts -7%
  (-17 to +5%); the last merges -11% to -33%; `growth` +7%, -40 to +53%
  (the two ends' moves come in pairs). None off by more than half at 50%.
  The visited wait never occurred in the check and the goal's pass could
  not: unmeasured. **For 3.1:** keep 4x (`progress`, `phase`) and 8x
  (`growth`); **open point 8:** "about", no range.

Tests (the last run of each): `[pause]` 30 cases, dev 40 s, ASan 104 s,
TSan `[pause][parallel]` 99 s, no race; the forecast cases; the quick
sliding filter, 343 cases, 100 s; the sliding `[slow]` cases the steps
touch; `just test` 31 of 31, 161 s; `just regress --tier sliding` 25 of
25, 58 to 63 s (the table's 54 s not investigated); `just check` clean on
the changed sources. Not run: `just test-all`, the whole sanitizer
suites.

The speed of two builds, after the stage: sliding solves with ten
threads ran about 10% slower than main (slide_fuzz_11 46.0 against
50.3 s). Not the stage's code: the threads' `SlideMover` scratch arrays
were plain vectors that the allocator packed side by side (up to eight
threads' words in one 128-byte line), a lottery main draws too, and the
stage's binary drew the bad placement in most runs. Fixed in a commit of
its own (`base/cache_line.h`, `CacheLineVector` for the mover's arrays,
the mover and `RunBuilder` aligned): slide_fuzz_03 3.51 (main) / 3.83 /
3.33 s, slide_fuzz_11 46.8 / 53.9 / 43.9 s, no change at 1 or 4
threads; `regress --tier sliding` 25 of 25 in 48 s, `--threads 1` 34 of
34.

## Stage 2: engine and API

**2.1 (Opus 5.5, high).** `solve.pauseAtLevelEnd` in `api/solve.json` and
`engine/methods_solve.cpp`; `SolveProgress.slideMove` and
`pausedAtLevelEnd` in `api/types.json` and `engine/convert.cpp`; the
summaries of `solve.pause` (no longer "nothing is lost": a sliding
search's level under way is cut short unless only its last merge is left)
and `solve.savePoint` (beside `solve.pauseAtLevelEnd`) corrected.

**2.2 (Opus 5.5, high, the agent of 2.1).** `tests/contract/test_engine.py`: the method on a
sliding run (on, off, refused with no run, refused on another grid); the
run's end with `pausedAtLevelEnd`; `slideMove` present while a level runs.
`tests/unit/engine/`: a `[engine][pause][parallel]` case asking and taking
back between polls.

**2.3 (Opus 5.5, medium).** `python3 api/gen_api_md.py`, `just app-gen`,
`npm run record` in `web/` (the recordings gain the new fields); the
`api-docs` and web staleness tests.

**Tests.** `ctest --preset dev -R "^(contract|api-docs)"`, the new engine
case with ASan and TSan, `just app-check`, `just app-test`.

**Commit message.** `Engine: solve.pauseAtLevelEnd and SolveProgress.slideMove`

Done (2026-12-09), in two commits (2.1 and 2.2 a72b5f7, 2.3 after it):
`solve.pauseAtLevelEnd` (the engine's handler over a
`Document::solvePauseAtLevelEnd` pass-through the plan did not name, the
engine reaching sessions only through Document; app log lines) and
`SolveProgress.slideMove`, `slideCanWait`, `slidePauseAtEnd`,
`pausedAtLevelEnd`. Decided: `canWait` and `pauseAtEnd` are not inside
`slideMove` but the top-level `slideCanWait` and `slidePauseAtEnd`, told
where `slideMove` is null (a path's halves; stopping after the level end
was taken). `slideMove` holds `level`, `runningMs`, `cut`, `lostMs`,
`leftMs`, `leftFrom`, `done`, `total`, `part`, `parts`; `cut` and `part`
are documented as the truth over `slidePhase`. Between two moves
`slideMove.level` already named the next move, and a level-end pause
asked then may stop at the end of the move just made (found by the
engine case); changed after Audit A (finding 4, below): `slideMove.made`,
and `level` the move just made until the search is past its end, so
"Pausing at the end of move `level`" is true when read. **The app's
flash still names the depth the run paused at** (stage 3). The words of `solve.pause`,
`solve.savePoint`, `stopKind`, `slideStop`, `atSavePoint` and
`slidePhase` corrected. 2.3: `just app-gen`, `npm run record` (four
sessions, none sliding, under the tool's neutral home), the demo's
`idleProgress` given the fields.

Tests: contract `sliding_pause_at_level_end` and api-docs, 24.7 s; the
engine case `[engine][pause][parallel]` (100 asks and take-backs between
polls), dev, ASan and TSan, no race; `just test` 168 s (the change-audit
shard needed the new Document method listed, fixed and re-run);
`just check` clean; `just app-check` 21 s; `just app-test` 1,214 tests
with the engine tests, 90 s.

## Audit A: stages 1 and 2

A fresh Fable 5.2 agent, high, given the diff of stages 1 and 2 and this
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
6. break a saved search's format or an earlier version's search.
Go, no-go, or go with fixes; fixes by a new agent of the step's model.

Verdict (2026-12-09): go with fixes. Nothing lost a level, nothing
waited for ever, no race, no format change (a pause at the end of every
move carried on to the end gives the solve never paused; the offload in
flight, parts, the halves, many starts tried). Findings and what became
of them:
1. **Bug: a pause at the move's end asked while the search was already
   stopping for the journal's save point was taken, then dropped** (the
   run ended `atSavePoint`, the journal carried it on; the same between
   two starts). Fixed by a new Fable 5.2 xhigh agent (commit 6dd7d5f): a
   wish still kept when the run stops at a save point is taken there
   (`takeLevelEndAtSavePoint`); `pausedAtLevelEnd` and its log line only
   for a search saved as it stopped (`SlideSearch::savedAsStopped`).
2. to 4. Fixed below.
5. **No `slideMove` in a path's halves**, so no question there: accepted
   (the halves are short beside the search); Pause pauses at once there.
6. Nits: the API names (`slideCanWait`, `slidePauseAtEnd` top-level, as
   stage 2 decided; stage 3 reads them so); a comment fixed with 1;
   `PauseReason::Shutdown` waits for stage 5.

Found on the way: step 2.2's engine case and the contract test assumed
no state change between two calls under load (fixed, 36d7ec2), and
`solve.status` read the progress before the state, so a run that paused
between the two was told paused with running progress; the poll had the
other order. The engine now tells both from one picture
(`SolveProgress::state`, 936e6f3).

Fixes to findings 2 to 4 (2026-12-09, a new agent; nothing saved changes):
- **2, the estimate ran low** (`progress` 0.51 to 0.60 of the true time
  left at the midpoint on 6 of 8 moves; `growth` 0.45 on the first move
  after a Continue). The threads' writing of what they reached (runs
  sorted and written, stalling the expansion mid-level or following its
  last block) was in no part of the model, and each end's split was
  dropped at every run. Now `RunBuilder::onWrite` tells the writing to
  the tell (thread time over the threads while blocks are expanded, the
  clock after the last), the estimate adds it at the share of the
  expansion it had in the passes before or in the last whole level, the
  splits outlive the run (one search, one depth; `forget` when Solve
  starts anew), and `growth` is the same end's last whole level by the
  two levels' sizes where the engine has timed one (so no autosave is in
  it; the saved times, 0030, are as they were). Nothing is told between
  two moves, and never 0.
- **3, `lostMs` counted what a pause does not lose** (32.7 s told 9.8 s
  into a move after an autosave). `slideMove.runningMs` and `lostMs` now
  count from where the move began (`SlideMoveTell::begin`), as the log's
  "cut short after" does; `slideForecast.runningMs` and the saved times
  still count from the last level's end.
- **4, between two moves `slideMove.level` named the next move** while a
  pause was about to be taken at the end of the one just made. Now
  `slideMove.made`, and `level` that move until the level search is past
  the point where the pause is taken (`SlideMoveTell::pastEnd`).
- The movers' alignment (commit 633b984): `SlideMover` and `RunBuilder`
  carry no alignment of their own; the level search keeps each in a
  `CacheLineBox`, which is made on the heap alone, so no object aligned
  beyond the platform's own is ever a local variable (mingw-w64's GCC
  does not realign the stack). slide_fuzz_03 with ten threads, the two
  builds interleaved, ten rounds: 3.18 s before, 3.19 s after (medians);
  through a session with a saved search, eight rounds: 3.22 and 3.21 s.

The check again (`slide_swapped_fifteen`, the default options, release,
10 threads, a pause at the move's end asked at 150 s and carried on; the
estimate over the true time left):

| Move | Seconds | At the midpoint | Ratio | |
|---|---|---|---|---|
| 55 | 10.8 | `progress` | 0.96 | |
| 56 | 11.1 | `progress` | 0.95 | |
| 57 | 20.1 | `progress` | 0.89 | |
| 58 | 20.3 | `progress` | 0.99 | after 22.9 s between moves (an autosave) |
| 59 | 38.7 | `progress` | 0.96 | |
| 60 | 38.2 | `progress` | 0.79 | paused at its end |
| 61 | 67.8 | `progress` | 0.91 | the first after Continue |
| 62 | 68.3 | `progress` | 1.01 | after 17.6 s between moves |

`growth` (a move's first 5 s): 0.90 to 0.98, the first move after
Continue 0.98. `phase` (the last merges, from 70 to 75% of a move on,
never at its midpoint here): 0.76 to 1.03 at three quarters, 0.40 to 1.08
at nine tenths and 0.38 to 1.75 in the last seconds, 2.3 s off at most.
No estimate of 0; 195 reports between two moves, none with a time left or
a running time; `lostMs` 0.6 s as move 58 began, 22.9 s after move 57's end. The visited wait and
the goal's pass stay unmeasured.

## Stage 3: the Pause question in the app (web)

**3.1 (Opus 5.5, medium).** New `web/src/renderer/solver/move-end-text.ts`
(DOM-free), written for three verbs from the start (`pause`, `close`,
`quit`; stage 5 uses the last two): `askWhen(verb, solves)`: for `pause`,
whether to ask (a move losing more than 60 s, `canWait`, `cut`); for
`close` and `quit`, never "no": `full` (a sliding move losing more than
60 s that can wait) or `short` (every other running solve, decided 15);
`defaultChoice(moves)` (the flip by the ratios of "The Pause question",
judged on the move that would lose the most, settled from stage 1.3's
check and recorded), the question's and the pending question's titles,
texts and buttons per verb and phase (the visited wait included, decided
13), the short close form's words per kind of solve (decided 15), the
waiting lines, the flashes, the stopping lines by phase.
`web/tests/unit/renderer/move-end-text.test.ts`: each basis and phase,
unknown left, at, under and over 60 s, `cut` false, `canWait` false, the
default on each side of each ratio and with left unknown, several moves,
each verb; for `close` and `quit` never "no question": `full` or `short`
for every mix of solves (assembly, stacking, short and long sliding
moves); the move's number and times in every line.

**3.2 (Opus 5.5, high).** New `web/src/renderer/solver/move-end-question.ts`:
the dialog runner over `move-end-text.ts` that Pause and (stage 5) Close
share (the question, the pending question, the answer as `now`, `atEnd`,
`cancel`, `keepWaiting`, `takeBack`). `Workspace.pause`
(`workspace.ts:1905-1923`): read the run's last `slideMove`; no question
where `askWhen` says so (then `solve.pause` as today); else the question,
the same in the expansion and the visited wait: Pause Now →
`autosave.hold` and `solve.pause`; Pause at End of Move → `autosave.hold`
and `solve.pauseAtLevelEnd {on: true}`; Cancel → nothing. While pending,
Pause asks the pending question: Keep Searching → `on: false` and the hold
released (the journal's own save point, if pending, goes on as before);
Pause Now → `solve.pause`. A page parameter `pauseAskAfter` (seconds,
default 60), passed by the main process from `SHAPELOGIC_PAUSE_ASK_SECONDS`
as `autosave` is, for the e2e tests. The run's end with
`pausedAtLevelEnd`: the flash, the hold kept (the journal leaves it).

**3.3 (Opus 5.5, high).** While pending: `run-text.ts` (the tag, Activity,
the status line, counted on between progress reports as `liveCells` does),
`performance.ts` (the move under way's row), the Pause button's tip in
`run-card.ts`. `stopDetails` by phase as "The stopping text" says, "move"
throughout.

**3.4 (Opus 5.5, high, the agent of 3.3).** Abort while pending (as today; the pending
state cleared with the run); a reload of the page while pending (the new
page reads `slideMove.pauseAtEnd` and shows it; its journal's `takeOver`
leaves a run that ends with `pausedAtLevelEnd` paused); the run ending
otherwise (finished, disk stop, failure): the pending state cleared, the
end told as ever.

**3.5 (Opus 5.5, high).** New `web/tests/e2e/slide-pause.e2e.ts` with
`pauseAskAfter` 0 and a fixture whose moves take seconds in the release
engine: Pause asks; Cancel goes on; Pause at End of Move waits, shows the
waiting line, ends paused one move further, Continue goes on with nothing
searched again (the depth and count); Pause again → Keep Searching goes
on past the move's end; Pause again → Pause Now cuts (the depth as
before); a move at or under the threshold pauses without asking; the
default button on each side of the ratio (a fixture or a scripted
progress); a pause in the visited wait asks the same question with its
numbers (a fixture with nested slides whose visited merge takes seconds);
Abort while pending. Each spec run five times.

**Tests.** `just app-check`, `just app-test`, `slide-pause.e2e.ts`, and
the specs of `sliding.e2e.ts` that pause (found by grep, run alone).

**Commit message.** `Solver: Pause asks whether to pause now or at the end of the move`

Done (2026-12-09), in four commits (3.1 f08a1d4, 3.2 9156e1e, 3.3 and
3.4 8889ab9, 3.5 after them):

- **3.1** `move-end-text.ts` (DOM-free; 19 unit tests, close and quit
  checked full or short over every mix of seven kinds of solve): the
  ratios kept from step 1.3's check, 4x for `progress` and `phase`, 8x
  for `growth` (`FLIP_RATIO`); "about", never a range (open point 8);
  whole minutes from ten minutes up. The visited wait is `slidePhase`
  `visited` with `slideMove.cut` true, the last merge `cut` false,
  between two moves `made` or `part` 0. The short close form's words are
  the draft's, for 5.1 to check.
- **3.2** `move-end-question.ts` (`askMoveEnd`, `askPending`; Esc answers
  the choice that does nothing) and `Workspace.pause` through `pauseStep`:
  Pause Now holds the journal and pauses; Pause at End of Move holds it
  and asks `solve.pauseAtLevelEnd`; while pending, Keep Searching takes
  it back and releases the hold (`Autosave.release`). No answer acts once
  the run stops; the question closes with its run; an `unsupported`
  refusal is flashed and the hold released, `invalid_state` says the
  solve has stopped; the end flashes `pausedFlash` of the run's last
  depth, also after a reload. `SHAPELOGIC_PAUSE_ASK_SECONDS` →
  `pauseAskAfter` (unpackaged builds). Left for stage 4: File ▸ Save
  while a pause waits still pauses and carries the run on.
- **3.3 and 3.4** while pending (`Workspace.pausePending`, false once
  stopping): the note, the Pause tip, Activity and the status line
  counted on each second, the Performance Analysis row; the stopping
  text by the phase of the last `slideMove` told
  (`SolveRecord.lastMove`), "can't be cut short" only in the last merge,
  the carry-on wording written too. Abort, the run's other ends and a
  reload needed no new code. Fixed: a run at the journal's save point
  with a pause waiting was shown as saving, and the journal's flash said
  "carries on" when nothing did.
- **3.5** `web/tests/e2e/slide-pause.e2e.ts`, six tests on
  `slide_swapped_fifteen` (two threads, 2 GB, the journal an hour away):
  the question and Cancel; Pause at End of Move (every surface), paused
  one move further, Continue searching nothing again; Pause Now cuts; the
  pending question each way; Abort while pending; no question under the
  minute or in a last merge; the default on each side of the ratio.
  `#leftS[data-slide-move]` added for the tests. Not landable in e2e: the
  visited wait (no fixture's visited merge outlasts its expansion; the
  unit tests and the C++ `[pause]` case cover it), the exact threshold
  and the brief stopping text (unit tests).

Tests: `just app-check`; `just app-test` 1,247 tests, 88 s;
`slide-pause.e2e.ts` 30 of 30 with `--repeat-each 5`, 211 s; the eight
sliding specs that pause, alone, 20 s (run side by side, seven launches
failed under load once and passed alone).

## Stage 4: Save never pauses a solve

**4.1 The save copy (Fable 5.2, xhigh).** `SolveSession::saveCopy()`:
the problem's solve as a file holds it, taken under `resultsMutex_` as a
record (no full copy of a large problem under the lock: a mark of the
solutions to write, `lastSolutionId`, and the position, pending, counts
and time as values), written outside the lock.
- Assembly solves: a record taken at each launch (the run's start is the
  last pause or save point): position text, pending take-aparts, counts,
  time, the solution mark. Before any save point of a fresh Solve: `left`
  (everything but the solve: the problem as before Solve).
- Sliding with the assembler idle: the assembler's position copied before
  the pending starts run (in place of clearing it first,
  `solve_session.cpp:663`), the pending starts with the one under search
  first (held where `onSlidingAssembly` can give it,
  `solve_session_sliding.cpp:548-590`), the live solutions and counts,
  `slideLevelMs`, `searchDepth` of the last finished move, time with
  `runMs()`. Otherwise the run-start record, or `left`.
- Stacking: `beforeRun` (the problem as before the run).
- `[save][parallel]` cases: copies taken again and again while runs of
  each family write, under TSan.

**4.2 A sliding start searched with the assembler idle (Fable 5.2,
xhigh).** The sliding run's callback puts each start the assembler finds
in pending and stops the assembler at a save point, then searches pending
starts with the assembler idle, so that the first start of a fresh Solve
has a position to save. Check `deliverOnce` (a start taken is not found
again), the counts, the multi-start problems, the save point and stage
1's level-end pause. If it turns out much bigger than this, stop and
report: Save then writes such a solve as `left` (open point 3).
`just regress --tier sliding` and `--tier all` with `--threads 1`.

**4.3 Saving beside a live run (Opus 5.5, xhigh).** `Document::save` and
`saveBytes` (`document.cpp:242-262`, `:435-441`): `checkNotSolving` keeps
refusing background jobs only; the writer (`io::writePuzzle`,
`puzzle_file.cpp:380-389`) takes a per-problem override (as `PlayGames`
does) filled from each running problem's save copy; `takeBase` and the
0057 base hash what was written (the overridden problems), not the live
puzzle; the play states of solving problems set without touching the live
problem; `solveDirty_` kept while runs are active (the file is behind at
once); `unsaved_changes.cpp`'s running line reworded ("Problem 1 is
solving: saved as of move 179; what it finds after that is not in the
file", or "not saved: the file holds it as before Solve") and its tests
(`test_unsaved_changes.cpp:1602`, `:1672`, `:2065-2099`) updated;
`test_document_solving.cpp:142` rewritten.

**4.4 The search catches up (Fable 5.2, xhigh, the agent of 4.1).** A flag beside the
autosave (`slide_level_search.h:4222`): "save at the next level end",
set by a Save, so `state.bin` stands at the next finished move without the
search stopping. Polled like the save point, never a stop.

**4.5 Engine and API (Opus 5.5, high).** `document.save`, `saveBytes` and
`saveRescue` accepted while solves run (still refused while an analysis or
fit runs); `document.save`'s answer gains `solving` as "The API" says; the
summaries' "Refused while a solve runs: save at a save point" replaced;
contract cases (a save while a sliding run goes on, reopened in a second
engine: the solve paused at the move written, Continue takes up the
folder; an assembly save before and after a save point); `gen_api_md`,
`app-gen`, `npm run record`.

**4.6 The app (Opus 5.5, high).** `files.ts`: `saveTo` saves with runs
going (no `#savePoint` question; `saveWhileSolving` only for an analysis
or fit), assembly runs first through 4.8's brief save point, the flash
and tooltip words of "Save during a solve"
from `document.save`'s `solving`, in a DOM-free `save-text.ts`;
`confirmDiscard` and `close` do not count a running solve as a change to
save again (the close question of stage 5 tells it). `autosave.ts`: the
user's save role goes (`byUser`, `join`, the `pause =` line,
`saveAtSavePoint` for the user); the journal writes sliding solves from
their save copy without a save point or pause, keeps save points for
assembly solves, and journals stacking solves; stage 3's hold logic
simplified where the journal no longer stops sliding runs.

**4.7 Tests (Opus 5.5, high).** C++: for each family, save mid-run, open
the bytes in a second document, Continue to the end, and compare the
assembly multiset and the solutions with a straight solve (and with a
solve paused there), at several moments, `[save]`; the file saved during
a sliding run read by the previous release's reader (the same elements).
Web: `files.e2e.ts:826-860`, `sliding.e2e.ts:1105-1280` and `:2051-2110`,
`web/tests/engine/solving.test.ts:80-130` rewritten for the new flow; a
new spec: Save during a sliding search keeps it running (the move count
goes on), the flash names the move, the file reopened in a second window
after the run is paused offers Continue; Save during an assembly solve
writes it as it stands (a brief save point, the run going on after it)
and, with take-aparts that would outlast the bound (a scripted
`savePointMs`, or the bound lowered by a page parameter
`briefSavePoint`, seconds, for the tests), writes the last save point's
copy and says why.

**4.8 The brief save point (Opus 5.5, xhigh).** Decided (10).
- Engine: `SolveProgress.savePointMs` for assembly runs, from the
  session's take-apart pool (`TakeApartPool`: the start time of each
  take-apart under way, and the mean time of those finished in the run,
  counted once 5 have finished), as "The brief save point" says; null on
  sliding and stacking runs and while preparing. Unit cases with a
  scripted pool; a contract check that it is present and null or
  non-negative.
- App (`autosave.ts`'s save point path, kept for this): with
  `savePointMs` known and under `kBriefSavePointMs` (3 minutes), Save asks
  `solve.savePoint` for each assembly run, waits for `atSavePoint` at most
  3 minutes from asking, saves (the copy taken there), and sends
  `solve.continue`; past the cap it saves the fallback copy and carries
  each run on as soon as it reaches the save point (the journal's
  `carriesOn`, extended); an Abort or a user's Pause meanwhile wins (the
  fallback written, the run left as the user made it). The run card's
  "Saving: stopping the solve at a save point …" line, never "paused".
- A Save asked while the journal waits for an assembly save point joins
  it; a journal save asked during a Save's waits for it.
- Tests: `[save]` cases of the estimate; e2e as in 4.7; the save point's
  run carried on in every ending (reached in time, overrun, aborted,
  paused by the user, finished meanwhile).

**Tests.** `[save]` and `[pause]`, `"[sliding]~[slow]~[.]"`, ASan and TSan
on the new cases, `ctest --preset dev -R "^(contract|api-docs)"`, `just
regress --tier sliding`, `--tier all` (and `--solver classic`, `crowell`,
`--threads 1`), `just check`, `just app-check`, `just app-test`, the
specs above, five runs each.

**Commit messages.** `Solve sessions: a copy of a running problem for a save` (4.1, 4.2, 4.4), `Document: save while solves run` (4.3), `Engine: document.save while solving, and how long a save point would take` (4.5, 4.8's engine part), `Solver: Save and Save As never pause a solve; an assembly solve saved at a brief save point` (4.6, 4.7, 4.8's app part).

Done (2026-12-09), in six commits (4.1 and 4.4 5aa084b, 4.2 983c6d9,
4.3 471cc09, 4.5 and 4.8's engine part 2a8def4, 4.6 and 4.8's app part
46e5e5a, 4.7 0c52bfd; 4.7 was committed apart from 4.6, so 46e5e5a
leaves the old Save flow's five e2e tests failing until 0c52bfd):

- **4.1, 4.4** `SolveSession::saveCopy()` (`SaveCopy`: kind None, Now,
  Move, SavePoint, BeforeRun or Left; the problem, null for None and
  Now; the move, age, counts, `why`), from a record made at each launch
  and, for a sliding run searching its waiting starts, the solve as it
  stands; solutions copied about 4 MiB per hold of the results lock. A
  fresh Solve's Left keeps the earlier results until the run's thread
  ends (accepted: the memory of both during the run). `saveSoon()` sets
  a flag the autosave takes by one exchange, never a stop.
- **4.2** A sliding run stops the assembly search at each start and
  searches it on the run's thread, so its copy is Move from the first
  start of a fresh Solve. That assembly search is the plain one on one
  thread (a stopped split search grew with the starts: 12.7 s against
  0.76 s on 16,559 starts), which fixes the order of starts across
  thread counts: multi-start with a limit gives the one-thread answer
  at any thread count (a visible change). Speed 0.99 and 1.00 on
  slide_fuzz_03 and 11 at 10 threads; files saved at one thread
  identical to the earlier build's on 37 fixtures.
- **4.3** `Document::save`, `saveBytes` and the new `writeBytes` (which
  `document.saveRescue` uses) write beside live runs, refused only by a
  background job. Each running problem is written from its copy through
  `io::PuzzleWrite`, never read live; the 0057 base is of what was
  written; `was` histories and games of running problems go in once the
  runs end (`catchUpSaved`); the document stays dirty while a run the
  file is behind is active, and the list's running line says what the
  file holds (`RunInFile`).
- **4.5, 4.8 (engine)** `document.save` answers `solving` (`SavedSolve`
  per problem; `why` long, unknown, overran or preparing on an assembly
  run's savePoint or left copy). `SolveProgress.savePointMs` from the
  take-apart pool: null before five have finished, while preparing,
  after a stop, and on sliding and stacking runs. A save point drains the
  waiting take-aparts as well as those under way (this plan's "the
  queued ones are written as pending" was wrong), so the estimate places
  the waiting ones on the workers. `kBriefSavePointMs` (180 s) is in
  core and `why` comes from the same estimate. Rescue writes still ask
  `saveSoon` (requests coalesce, one save per level end).
- **4.6, 4.8 (app)** Save and Save As go through `Autosave.saveFile`:
  an assembly run through the brief save point (3 minutes before and as
  the cap; the page parameter `briefSavePoint`, from
  `SHAPELOGIC_BRIEF_SAVE_POINT_SECONDS` in unpackaged builds, lowers
  both), the overrun fallback, Abort and Pause win, one stop serving the
  journal and Save. The journal writes sliding and stacking solves from
  their copy without pausing, assembly solves at save points. The flash
  (6 s) and the status bar's tooltip from `save-text.ts`; `savedForGood`
  is stage 5's hook for the close question. Stage 3's hold and release
  are gone.
- **4.7** The C++ gaps (a sliding run saved at three moves, each file
  the paused solve's file at that move; an assembly run saved at three
  save points, both solvers, multisets); the old flow's e2e tests
  rewritten or moved to assembly runs; `solve-save.e2e.ts` (5 tests) and
  `brief-save-point.test.ts` (6, the overrun among them, checked to fail
  with the overrun line removed).

Runs, by the steps: `[save]` 27 cases 27 s (ASan and TSan on each
step's cases, no reports); `[pause]` 43, 56 s; the quick sliding cases;
`just test` 31/31 (twice in 4.1, 4.2 and 4.3); the contract suite; `just
regress` sliding 25/25, `--threads 1` 34/34, all tiers 31/31 (also one
thread and classic), crowell 30/30, stacking 40/40, panex 11/11;
`regress-text` 134/134; `just check` clean on every changed file; `just
app-check`; `just app-test` 1268; `solve-save.e2e.ts` x5,
`sliding.e2e.ts` 19, `files.e2e.ts` 19, `slide-pause`, `solver`,
`stacking`, `play`, `windows`, `keymap`. Not covered: the overrun end
to end (no fixture outlasts the estimate it was judged by; unit-covered);
Windows and Emscripten not built. Open, for Audit S and stage 5: a Save
just after Continue may see `why` unknown and skip the brief save point;
the stacking line can say the search is kept in the cache folder before
the Panex autosave's first save; the unsaved-changes question is still
asked on close with a run going and nothing saved since (stage 5); the
lowered test bound reads "longer than 0 seconds".

## Audit S: stage 4

A fresh Fable 5.2 agent, xhigh, given the diff of stage 4 and "Save during
a solve", not the writers' reports. It tries to:
1. save a file whose Continue loses a solution, repeats one, or begins
   again (each family; a save at a run's start, end, save point and level
   end; a limit that thins solutions; several starts);
2. race the copy with the run (TSan; a save every few milliseconds);
3. make the file name a search that cannot be carried on, while the run
   goes on (a switch, Free Disk and Continue, the run finishing and
   deleting its folder), and check the words then;
4. find a case where the flash, the tooltip or the unsaved list says
   something other than what the file holds;
5. find a path that still pauses a run on Save (Save As, the menu, a
   shortcut, a close's Save, the journal with sliding runs);
6. make the brief save point leave an assembly run paused (overrun,
   abort, pause, the run finishing, the window closed while it waits), or
   take far longer than its estimate said (a take-apart much longer than
   the mean).
Go, no-go, or go with fixes; fixes by a new agent of the step's model.

Verdict (2026-12-09): go with fixes. No save lost a solution, repeated
one or left a run paused; no race showed; no path of the app pauses a run
for a save. One bug keeps the brief save point from the solves that need
it most (1); one leaves a false unsaved mark (2); three are words that
stay after they stopped being true (3, 4, 7); two are risks to weigh (5,
6). Stage 4 must not ship without stage 5 (5). Findings, none fixed yet:
1. **Bug: the save point estimate is "not known" while nothing is being
   taken apart.** `drainEstimateMs` (`take_apart_pool.cpp:436-439`)
   answers none while fewer than five take-aparts have finished, before
   it looks at what is under way or waiting, and the pool with its counts
   is made anew at every launch (`solve_session.cpp:1535-1544`), so each
   carry-on (a Save's, the journal's) starts the count again. Behavior
   says "0 with none under way". Evidence: a 12x12 board less two
   opposite corners, 71 dominoes, Assemble and Disassemble, the release
   engine, two threads: 2, 6 and 14 s into the run `savePointMs` is null
   (0 assemblies) and `document.save` writes kind `left`, why `unknown`;
   a `solve.savePoint` asked then is reached in 55 ms; carried on, 2 s
   later the estimate is null again and a save writes `savePoint`,
   `unknown`. So Save never asks a run that has taken apart fewer than
   five assemblies since it was last carried on (a long search with few
   assemblies): the file holds nothing of the solve in its first minute,
   then the journal's last save point, "(how long a save point would take
   is not known yet)". Medium. Step 4.8's engine code (commit 2a8def4):
   with nothing under way and nothing waiting the answer is 0 whatever
   has finished, with a unit case; the mean could also be kept over the
   session's runs.
2. **Bug: a save made between a run's end and the engine's next poll
   leaves the document unsaved with nothing to list.** `Document::save`
   clears `solveDirty_` (`document.cpp:305`) and writes the ended run's
   results; `poll` then sets `solveDirty_ = solveDirty_ || results` for
   that run (`:2286`); the engine handles a request before its poll
   (`engine.cpp:487-497`: up to 50 ms after the run's end). Evidence: at
   Document level, klotski and DemoPieceGenerator: `dirty()` false after
   the save, true after `poll()`, `unsavedChanges()` empty, the file
   holding the finished solve; through the release engine, klotski solved
   with a save every 2 ms: 29 of 30 tries end with `document.get` dirty
   and `document.changes` saying `sameAsSaved: true, entries: []`
   (DemoPieceGenerator: 2 of 30); the next save clears it. In the app:
   the unsaved mark, a list that says "The changes were undone: the
   puzzle is as it was saved.", and a needless question at close. The
   logic is older than stage 4, but until stage 4 the app paused first.
   Low. Step 4.3's code (commit 471cc09).
3. **Words: "Saved as of move N" stays on the running line after the
   search was carried on as another search** (the relaxed switch).
   `fileRuns_` changes only at a save, at a Solve or Prepare and with a
   new base (`document.cpp:326`, `:1751`, `:420`, `:511`), and
   `runInFileText` (`unsaved_changes.cpp:1063-1105`) compares the
   search's name only for stacking. Evidence (`slide_carried_cells`,
   nested slides and optimized paths, one thread): saved beside the full
   search at move 2, paused at 3, Continue in Efficiency mode from the
   saved search; at the switched run's level end 7 the full search's
   folder is gone (the switch deletes it once its ends have met) and the
   list says "solve running, 7 moves deep. Saved as of move 2; what it
   finds after that is not in the file."; the file holds the full search
   at move 2, and with no folder left its Continue begins at move 0.
   While the full search's folder is there the file's Continue takes it
   up (from move 3), so the words hold until the deletion. A Continue
   with other settings that would make another search is refused ("the
   paused search was made with other search options (nested slides)"),
   so the switch is the only way there. Low: the next Save puts it right.
   Step 4.3's code.
4. **Words: the status bar's tooltip stays as written after the run is
   gone.** `sayBehind` (`shell/files.ts`) is cleared only by the next
   save or another document. Evidence (the built app, the fifteen): after
   an Abort the tooltip still says "Saved. The solve goes on: the file
   holds it as of move 28, its last finished move, with 0 solutions so
   far. Opening the file later carries the saved search on from wherever
   it has got to.", while the list says "results of the solve removed
   (Save removes them from the file)" and the search's folder is deleted.
   The same code keeps it after a run finishes (`slide_fuzz_03` saved at
   move 10 through the engine, the run finished: the folder gone, the
   file's Continue begins again and ends with the same answer). Behavior
   says "until the next save", so the code does what the plan says; the
   words are untrue once the run has ended. Low. Step 4.6's code (commit
   46e5e5a): clear the tooltip when a run it names ends.
5. **Risk, until stage 5: Save in the close question, or before New or
   Open, counts a save behind a running solve as enough**
   (`savedForGood`, as step 4.6 says). Evidence (the built app, a 2x4x6
   box of dominoes, `briefSavePoint` 0, the journal an hour away): the
   window's close answered Save: the window closed, the page had shown
   3,117 solutions, the file holds the problem unsolved. With the bound
   at 3 minutes the same happens to an assembly run with no brief save
   point (finding 1's runs, a run in its first take-aparts, a long
   take-apart); until stage 4 this Save paused the run first. Stage 5's
   close question covers `Files.close`; step 5.1's text does not name
   `confirmDiscard` (New, Open, Open Recent, a dropped file, Import),
   after whose Save the engine's `replaceDocument` throws the running
   solve away, though Behavior says "Closing or opening another puzzle
   then asks the close question". Medium: stage 4 must not ship without
   stage 5, and step 5.1 should name `confirmDiscard`. Step 4.6's code,
   step 5.1's text.
6. **Risk: a take-apart that has outrun the mean counts as nothing
   left** (`take_apart_pool.cpp:448`, `max(mean - running, 0)`; the unit
   case's "one past the mean is due now" pins it). The run most likely
   to overrun is so judged brief: Save asks, says nothing for the whole
   bound, writes "(it took longer than 3 minutes to reach)", and the
   assembly search stands still until that take-apart ends; each further
   Save meanwhile waits its whole bound again (the scripted page, a bound
   of 50 ms: `solve.savePoint@0 document.save@50 document.save@105`).
   Nothing is lost, and the journal's save points wait for the same
   take-apart with no bound, as they did before stage 4. Low, for the
   user to weigh: a take-apart far past the mean (several times it, or
   longer than the bound) could make the estimate long. Step 4.8's engine
   code.
7. **Words: a sliding puzzle's Assemble Only run is never asked for a
   save point** (`Autosave.assembly()` goes by the puzzle type), by Save
   or by the journal, which asked until stage 4; the engine writes it as
   `left` with no reason, and the flash says "Save again once its search
   has begun to include it", though no search begins. Evidence: the
   scripted page (grid `sliding`, an assembly run: no `solve.savePoint`,
   the journal's copy written as it runs); the dev engine, each sliding
   fixture solved Assemble Only and saved at once: kind `left`, why null
   wherever the save caught the run. Each of those runs is over within
   0.3 s, so low. Step 4.6's code (`autosave.ts`, `save-text.ts`'s
   `againText`).

Tried and found sound:
- Try 1 (a file whose Continue loses, repeats or begins again). Sliding,
  459 starts: a copy taken at searches 0, 3, 40, 200 and 440, the run
  going on 0, 1 or 7 searches further before it is paused (the folder
  ahead of the file), carried on from the copy: the straight solve's
  counts, endings and starts with no limit and with limit 40, and with
  limit 5 (thinning) what the solve paused at that moment gives.
  Assembly, classic and Crowell, 1 and 3 threads, Unsorted with limits 7
  and 30: the file saved beside the run, 15 or more solutions after a
  save point and with solutions of before it thinned away meanwhile, is
  the file written at that save point to the letter, and the final
  counts are the straight solve's. The fifteen through the engine: saved
  at move 38, the engine killed 0.3 s later (`state.bin` written by then,
  step 4.4), the file in a second engine: solving at move 38, its saved
  search found, Continue's first move 42. Stacking (Panex swap 5): saved
  beside the run (`beforeRun`), then the engine killed, the run paused,
  or the run finished: the file's Continue gives the straight solve's
  answer each time. The stage's `[save]` cases (27) pass.
- Try 2 (races). `build/tsan`, `[save][parallel]`: 23 cases, no warning.
  The TSan engine with a save, a rescue copy, the list and the status
  every few milliseconds beside cycles of pause, save point, pause at the
  move's end, abort and continue, 45 s a family: 946, 3,279 and 2,232
  saves, every kind seen, no warning, no refusal, each file opened.
- Try 3 (a file naming a search that cannot be carried on). The switch
  and the run's end are findings 3 and 4; Free Disk and Continue gives
  what the switch without it gives; a run aborted and solved afresh says
  "Not saved: the file holds it as before Solve."
- Try 4 (words against the file). The list through a save, a pause,
  Continue, an abort, Solve afresh and a second save says what the file
  holds at each step, but for findings 2 to 4.
- Try 5 (a path that pauses). The app's only `solve.pause` calls are
  Pause and the long-search switch, its only `solve.savePoint` the
  assembly save point. In the built app, five saves during the fifteen's
  search (Save and Save As, by shortcut and by menu) and the close
  question's Save: `document.save` alone in the call log, the search
  going on. The journal writes sliding and stacking runs as they run.
- Try 6 (the brief save point). The scripted page: after an overrun, an
  Abort, a Pause (plain, or meeting the save point) and the run
  finishing each leave the run as it ended; a run that reaches its save
  point in the bound's last millisecond is written once and carried on;
  another document meanwhile is not written and nothing is carried on; a
  Save that joins the journal's unbounded wait writes at its own bound,
  and the run is carried on when it gets there. Closing the window ends
  its engine, so no run stays paused behind it. The stage's e2e spec
  passes (5 tests).

Beside the stage: with a limit that thins, a sliding solve paused and
carried on counts 341 to 344 solutions where the straight solve counts
343 (the 459 starts, limit 5): a start's ending is compared with the kept
solutions only (`solve_session_sliding.cpp:882-927`), older code, and a
save copy does as the pause does. A solve that finished from the file in
a second document deleted the first document's paused relaxed search of
the same problem with its own. `build/tsan` and `build/release` held an
older `test_document_save.cpp` object until this audit built them, so the
final step 4.7 cases may not have run under TSan before; they pass.

Fixes (2026-12-09): 1 fixed: `drainEstimateMs` answers 0 with nothing
under way or waiting, however few have finished, and the session keeps
the finished take-aparts' count and time across the runs of a solve
(`earlierTakeAparts_`, added as each run's pool is made, forgotten by
Solve and Prepare), so a carried-on run knows its estimate from its first
take-apart (the scripted pool's 0 cases; "a Continue keeps the solve's
take-aparts' mean, Solve forgets it", which fails without the carry). 6
fixed as decided: a take-apart past the mean is expected to need as long
again as it has run (its rest `max(mean - running, running)`, which from
half the mean on is the time it has run); the pinned case and
`savePointMs`'s words changed. 2 fixed: a save that writes a problem with
no run active, its run's end not polled yet, marks it (`savedEnded_`), and
that poll does not make the document unsaved again; a run launched since
takes the mark away ("between a run's end and its poll, the file holds it
whole": klotski and DemoPieceGenerator, and an assembly run at a save
point; clean and an empty list after the poll). 3 fixed: a save records
the options that name a sliding run's search (`FileRun::naming`, the
launch's `runNamings_`); while a run goes on as another search the running
line says "Saved as of move N of the search it was carried on from, which
the file takes up only while that is kept.", and once that run has deleted
it (`slideFreedFolder`) "Not saved: the file holds the search it was
carried on from, which is deleted, so Continue begins it again."; where
no save recorded the search (the file's own paused solve, opened and
carried on as the relaxed puzzle's), the run's `slideCarriedFrom` tells
it (the auditor's A8 as a case: saved beside the run, saved paused, and
that file opened in a second document; and the words' unit checks). 4 fixed: the tooltip keeps what the last Save wrote
and drops a solve's line once its run has ended other than at a save point
it is carried on from (`Autosave.goesOn`, looked at on each document
change), the rest said again or nothing (unit cases of `goesOn`;
`solve-save.e2e.ts` checks the title empty after the Pause, and kept
through a brief save point). 7 fixed: `Autosave.assemblyRun` goes by the
run (a brick puzzle's runs; a sliding puzzle's that do not search, by the
options the page launched them with, else by a told estimate), so a
sliding puzzle's Assemble Only run gets the brief save point and the
journal's save points, and the words give its reason and "Save again in a
minute or so" (unit cases in `brief-save-point.test.ts` and
`save-text.test.ts`); the engine tells such a run's `savePointMs` (0) and
its copy's `why` too. 5 is stage 5's. Beside the stage: the counts of a
thinning solve paused and carried on vary on main as well (a scratch case
on a build of 455077f, the 459 starts with limit 5, paused at 66 points in
three rounds: 330 to 352 against the straight 343; with no limit, 102
every time), so it predates this branch: the ending compared with the kept
solutions only. The second document's finished solve deleting the first
document's paused search is decision 0035's sharing (a problem's saved
searches belong to the problem, not the document, and a paused solve holds
no lock; `sliding::discardSaved` at a finish, on main), not a bug.

## Stage 5: Close Now or at the End of the Move; quit; the long-search switch

Decided (14, amended by 15): the Pause question's twin for close and
quit, with Close at End of Move, and with any solve running always a
question (the full one, or the short form with Close and Cancel); this
replaces the first round's question without a wait.
Stage 3's `move-end-text.ts` and `move-end-question.ts` are the code.

**5.1 The question (Opus 5.5, high).** `Files.close`
(`shell/files.ts:474-530`), and `confirmDiscard` (New, Open, Open Recent,
a dropped file, Import: after its Save the engine's `replaceDocument`
throws the running solve away; Audit S finding 5): before the unsaved-changes question, read
each running solve's last progress (`slideMove` for sliding) and ask
through `move-end-question.ts` with the `close` verb (`quit` when the
main process says the close is a quit's), always when any solve runs
(decided 15): the full question or the short form as `askWhen` says, the
full question's default by `defaultChoice`, the short form's Cancel.
First, check what closing does to each kind (the engine's end pausing the
runs, the sliding and stacking folders kept, the assembly position kept
only by a save, the rescue copy discarded) and word the short form from
what is found; a difference from Behavior is said in the Done paragraph.
Close Now and Close go on as today (the engine's end pauses the solves:
the engine's 10 s apply). Cancel ends the close (`closeCanceled`). Close
at End of Move goes to 5.2. The unsaved-changes question is asked right
after a Close answer; with Close at End of Move its answer is kept for
5.2.

**5.2 The waiting close (Opus 5.5, xhigh).**
- `solve.pauseAtLevelEnd {on: true}` for each running sliding solve that
  can wait (and `autosave.hold`, as Pause does); the banner over the
  stage ("Closing when move 179 ends: about 24 min left. [Close Now]
  [Don't Close]"), counted on as stage 3's waiting line, one line per
  solve; the run card's pending state as stage 3's.
- The window closes when every waited solve's run has ended (paused at
  the move's end, or ended otherwise: finished, a disk stop, a failure,
  an Abort), after the kept unsaved-changes answer is done: Save writes
  the file then (the solves paused one move further; a failed save keeps
  the window open with the error, the close ended); Don't Save closes.
- Don't Close: `on: false` for each, the hold released, the banner gone,
  `closeCanceled`. Close Now: `solve.pause` for each, then the close as
  today. A second close of the window asks the pending question (Keep
  Waiting, the default; Close Now; Don't Close).
- The main process: the close stays taken while the window waits
  (`closeTaken`, so the native ask after `CLOSE_TAKEN_MS`,
  `main/index.ts:987-1005`, does not fire), released by the close or
  Don't Close; if the renderer dies while waiting, the native ask comes
  as today (the window can always be closed).
- A page reload while a close waits ends the close (the pending pauses
  stay the engine's and show as Pause's do); said in the Done paragraph.

**5.3 Quit and the OS (Opus 5.5, xhigh, the agent of 5.2).**
- `closeNextForQuit` asks each window in turn; a window that answers Quit
  at End of Move waits on its own and the quit goes on to the next
  window; the app quits when the last window has closed (`before-quit`
  with no window left, then `engineStops`'s hold as today). Cancel in a
  window ends the quit: windows already closed stay closed, those
  waiting keep waiting and close themselves, the rest stay open.
- An OS shutdown or logout (`powerMonitor` `shutdown` on macOS and Linux;
  `session-end` on Windows): no question, every window closes at once as
  Close Now does, and the cut moves are logged by step 1.4's line.
- The engine's 10 s (`main/engine-host.ts:149-169`) and the quit's 15 s
  cap (`main/engine-stops.ts:16`) unchanged: they apply to Close Now and
  the OS case; after Close at End of Move the engine ends at once.

**5.4 The long-search switch (Opus 5.5, high).** `switchLongSearch`
(`workspace.ts:752-831`): `solve.pauseAtLevelEnd` in place of
`solve.pause` where `canWait`, the switch's `solve.continue` after the
run ends with `pausedAtLevelEnd`; the flash with the move and the time
left; Pause meanwhile offers Pause Now (which drops the switch, said so)
and Keep Waiting; where it cannot wait, today's pause, with tips and
flash saying the move is searched again. `long-search.ts`'s tips and
descriptions made true.

**5.5 (Opus 5.5, xhigh, the agent of 5.2).** e2e in `slide-pause.e2e.ts` and
`files.e2e.ts`, with `pauseAskAfter` 0: the close question during a
sliding search (Cancel keeps it running; Close Now closes, and the
reopened puzzle's solve is paused one move short; Close at End of Move
shows the banner, closes by itself one move further, the kept Save done
first); Don't Close and a second close while waiting; a short sliding
move, an assembly solve and a stacking solve each ask the short form
(Cancel the default and keeps the solve running; Close then the
unsaved-changes question; the reopened file carries the solve on after
Save); a window with no solve running closes with only the
unsaved-changes question; quit with two windows, one waiting, one
closing now, then Cancel in a third; the long-search switch waiting. Main-process unit tests for the held close
and the quit's order (`app.test.ts`). The OS shutdown path by a unit test
of its handler (not by shutting down).

**Tests.** `just app-check`, `just app-test` (with the main-process
tests), the specs above, five runs each.

**Commit message.** `Solver: closing or quitting with a solve running always asks (Close Now or at the End of the Move, as Pause does, or a short form); the long-search switch waits for the end of the move`

Done (2026-12-10), in five commits (5.1 2a9d2fd, 5.2 and 5.3 dd4f4a1,
5.4 fefc369, 5.5 20fd3c6):

- **5.1** `Files.close` and `confirmDiscard` (New, Open, Open Recent, a
  dropped file, Import) ask through `askClose` (`#moveEndClose`)
  whenever a solve runs, before the unsaved-changes question, whose
  answer is kept; a third verb, `replace`, words the puzzle's close for
  another (never "window"). A Save answered after the question asks the
  Save As path first, then pauses every run (`Workspace.pauseAll`) and
  saves, so the file holds each solve where it stopped (Audit S finding
  5). What closing does, checked: `~SolveSession` pauses and joins the
  run for the engine's end and `replaceDocument` alike; an assembly
  position is kept only by a save (the rescue copy is discarded); a
  sliding search cuts the move under way and keeps its folder at the
  last whole move; a stacking search saves itself. So the short form's
  words differ from Behavior: an assembly solve's line no longer says
  "losing no work" but asks for the Save, and with Don't Save a sliding
  search's last save is subject to the engine's 10 s.
- **5.2, 5.3** Close (Quit) at End of Move: `solve.pauseAtLevelEnd` for
  each sliding run worth waiting for that can wait, the others paused at
  once; the banner `#closeWait` (one counted line per solve, Close Now,
  Don't Close); after the wait the kept answer (Save writes one move
  further; a failed save keeps the window and ends the close). A second
  close asks `#moveEndCloseWait` (Keep Waiting, the default; Close Now;
  Don't Close). Don't Close takes each wait back (not a pause the user
  asked before) and carries on the runs the close paused at once (a
  choice the plan left open). The Pause button's Keep Searching takes
  the close back with it. The main process's closes and the quit are in
  `main/window-closes.ts` (Electron-free, unit-tested): a waiting close
  stays taken (`sl:close-waits`), a reload of the page ends it (the
  engine keeps its pauses and the new page shows them), a crashed or
  hung page gets the native ask. A quit asks the windows in turn, the
  focused first, goes past one that waits and quits after the last;
  Cancel ends it there. An OS shutdown or logout (`powerMonitor`
  'shutdown' through `delayShutdown`; Windows' 'session-end') closes
  every window at once. Not done: the engine's "cut short at shutdown"
  log line (`PauseReason::Shutdown` has no API path; the main process
  logs a System Shutdown line instead, judged enough).
- **5.4** The long-search switch asks `solve.pauseAtLevelEnd` where the
  run can wait and continues with the switch's options after
  `pausedAtLevelEnd`; else it pauses at once, its flash and tips saying
  the move is searched again. Pause meanwhile asks Pause Now (dropping
  the switch) or Keep Waiting. A close waiting meanwhile holds the
  switch (switched only on Don't Close); a close's Save drops every
  switch. `SHAPELOGIC_LONG_SEARCH_SECONDS` (development builds) brings
  the notice sooner for tests. No take-back of a chosen switch but Pause
  Now; a reload during its wait leaves a plain pause.
- **5.5** e2e: in `slide-pause.e2e.ts` Cancel, Close Now with Save (the
  file one move short), the short form of a short move (the file
  carried on in a second window), Close at End of Move with the kept
  Save, Don't Close and a second close, a quit across three windows (one
  waiting, one closing now, Cancel in the third), the switch waiting,
  Pause Now dropping it and a close during its wait; in `files.e2e.ts`
  a stacking solve's short form, saved and carried on, and a window with
  no solve closing with only the unsaved-changes question; in
  `solve-save.e2e.ts` an assembly solve closed with Save and carried on
  by Continue. Main-process unit tests for the held close, the quit's
  order, Cancel, a reload, a second quit and the shutdown handler.
  Performance Analysis says the search switches (not pauses) at the
  move's end while a switch waits.

Runs: `just app-check`; `just app-test` 1323; `slide-pause.e2e.ts` 14
(5.6 min alone), `files.e2e.ts` 20, `solve-save.e2e.ts` 7,
`stacking.e2e.ts` 6, `windows.e2e.ts` 6, `sliding.e2e.ts` 19; each new
test five runs. Not covered end to end: the OS shutdown (unit tests of
its handler), macOS's order of terminate and shutdown.

## Stage 6: the CLI

**6.1 (Opus 5.5, high).** `cli/main.cpp`: an interrupt handler for a
sliding solve that stores a count (atomics only); the main thread, which
reads progress, turns the first into the search's save point, prints the
first line of "The other pause paths" (move, time left from stage 1.3's
function, time lost), the second into the search's stop, and on the third
puts back the default handler and raises it. The end says how the search
stopped and where it is saved (the `slideSaved` lines as for the depth
limit). `--json` adds `"interrupted": "levelEnd" | "now"`.

**6.2 (Opus 5.5, high, the agent of 6.1).** `tests/cli/test_cli.py`: a sliding solve in a
scratch `SHAPELOGIC_SLIDE_DIR`, SIGINT once (the run ends one level
further, saved; a second run carries it on), twice (saved at its last
whole level), on Windows skipped with a reason.

**Tests.** `ctest --preset dev -R "^cli"`, `just regress-text` (no change
expected), `just check` on `cli/main.cpp`.

**Commit message.** `CLI: Ctrl-C stops a sliding search at the end of its move, a second Ctrl-C at once`

Done (2026-12-09): `cli/main.cpp` counts Ctrl-C in a sliding `-d` solve
with a handler that only stores lock-free atomics (`SlideInterrupts`; on
Windows it reinstalls itself, since `signal()` resets there). A thread
(`SlideInterruptWatch`, every 20 ms; the solve's thread is inside
`findSlidePath`, which the CLI drives directly, not through
`SolveSession`) acts on the count. The first Ctrl-C requests the start's
own save-point token and prints "Stopping at the end of move N (about …
left). Press Ctrl-C again to stop now: the … of work on move N would be
searched again.", with the time left and the work lost from stage 1.3's
`slideMoveEstimate`. Each start's `SlideStartStops` holds its stop and
save point, its `SlideMoveTell` and phase, and the moves' times by
`onSlideDepth`'s rule; `moveNow` copies the session's `slideMoveNow`
(about 50 lines kept in step by a comment: for Audit B, whether to move
it into core). The second Ctrl-C requests the stop, saved at the last
whole move. The third restores the default handler and raises it; after
a first that could not wait (no depth told yet, text keys, no work
folder) the second does. A Ctrl-C between starts stops the next start
from being searched. The end says how the search stopped and where it is
saved ("the search is saved at move N, with nothing to search again" /
"…, its last whole move, and move N+1 is searched again"), and `--json`
adds `"interrupted": "levelEnd" | "now"`; the exit code is 0. The
sliding help says so. Tests in `tests/cli/test_cli.py`, on the fifteen
with two tiles swapped (`-t 2`, SIGINT sent at the trace line of move
39), skipped on Windows with a reason: once (`levelEnd`, saved one move
further with the last level made, then carried on with exactly one level
made), twice in text (the two lines and the end's lines word for word,
the cut move made again on carrying on) and twice with `--json` (`now`).
All three fail on a CLI without the change (killed, rc -2). Runs: `ctest
--preset dev -R "^cli"` passed, 31 s (row added to TEST-SUITES.md); the
new tests five times, 5 of 5, 20 to 27 s; `regress.py --cli
build/dev/cli/shapelogic_cli text` 86 of 86, 4 s; `just check
cli/main.cpp cli/options.cpp` clean, 9 s; by hand, three Ctrl-Cs end the
process by SIGINT. Not run: the text check with `--tier all` on the
Debug build (stopped after 3 minutes; the default tier passed), a release
build of the change (the shared `build/release` was in use by step 5.1)
and Windows. Not done: `--save` of a sliding puzzle (a `SolveSession`)
still ends at Ctrl-C, being outside this stage's text; the guide's
`command-line.md:813` still says Ctrl-C ends a sliding run at once
(added to stage 8's list).

## Stage 7: Resume, rewritten against main

Waits for open point 1; the words below are its proposed choices.

**7.1 (Opus 5.5, high).** First, check what main does at Continue of a
solve a file left solving (no session) with options that name another
search: does it search from the first move and leave the saved search
behind? Record it. Then `sliding.resumeAdvice`'s `found`: for a solve
paused in memory, the naming options of its last run (`runOptions_`) and
`namesDiffer`'s labels; for one a file left solving, the engine looks
among the problem's saved folders (`sliding::savedFolders`) for the names
of the option sets that differ in the naming members (nested, partially
nested, vertical, orientations, the grid, relaxed), nearest first, as the
patch's `probes` ordered them, in process; the type (Relaxed where
relaxed, Optimized Paths where a grid, else Full Search), the storage
(`savedAs` of those options), the depth, the bytes (the saved summary
decision 0057 uses), the folders. If the file-left-solving Continue does
leave a search behind, it is refused as the in-memory one is (decision
0043's rule, extended), said in the Done paragraph. API, contract case,
`gen_api_md`, `app-gen`, recordings.

**7.2 (Opus 5.5, medium).** New `web/src/renderer/solver/resume-text.ts`
from the patch's, rewritten: no `SavedKind` "efficiency" and no probes;
the type's and storage's names; `tabChange` over main's `SearchOptions`
(the Relaxed puzzle box, optimized paths, the naming boxes; none for
storage); `foundText`, `resumeQuestion`, `resumeButtons`, `matchedFlash`,
`dropSavedText`, `dropSavedButtons`, worded as open point 1 settles.
`web/tests/unit/renderer/resume-text.test.ts` from the patch's, reworked.
`shell/dialog.ts`: `askChoice`'s `wide` (or `openDialog` wide, as the
changes list does).

**7.3 (Opus 5.5, high).** `run-questions.ts` `askContinue`: on `savedAs`
none with `found`, Past Results Found (after "Cache Disk Full", and never
as a second question); the main button sets the boxes through the host
(`setOption`, as `storeRelaxed` does) and carries on with `found`'s
options and storage; Start Over (if kept) answers `'startOver'`.
`workspace.ts` `run()`: `'startOver'` becomes Solve with the options shown
(Choose Search Type where the box is off).

**7.4 (Opus 5.5, high, the agent of 7.3).** `askDropSaved` before `solve.start` on a
sliding problem that is not paused, with the patch's `aborted` set
(`abortSolve` adds the problem when the solve is gone, a new run removes
it).

**7.5 (Opus 5.5, high, the agent of 7.3).** e2e in `sliding.e2e.ts`, from the patch's
three: a search paused, a naming box changed, Continue offers to carry it
on as it was, which sets the box and carries it on; the Relaxed box
ticked off on a relaxed search; optimized paths ticked on a full search,
Start Over solves anew; Solve warns of past results of a problem not
paused (a copy saved before the pause), Cancel keeps them; a reload while
a search runs, then Continue with other options offers it as it was.

**Tests.** The contract case, `ctest --preset dev -R "^(contract|api-docs)"`,
`just app-check`, `just app-test`, the specs above, five runs each.

**Commit messages.** `Engine: sliding.resumeAdvice tells the paused search the options do not name` (7.1), then `Solver: Past Results Found at Continue and at Solve` (7.2 to 7.5).

Done (2026-12-10), in three commits: 5b2c1c0 (7.1), 1041a62 (7.2), then
`Solver: Saved Search Found at Continue and at Solve` (7.3 to 7.5; the
title is the decided one, Decided 16, not "Past Results Found").
**7.1** (5b2c1c0, 15 files, +706 −25): `sliding.resumeAdvice` gains
`found` where the options name none of a paused sliding solve's saved
search (`savedAs` none): the search found under the boxes that name one
(nested, partially nested, vertical moves, the orientations, optimized
paths, the relaxed puzzle). For a solve paused in memory its last run's
options are tried first; then, and for one a file left solving, the
nearest sets of those boxes, one changed first, in the old probes' order,
each looked up in process (`sliding::foundSaved`), a set counting only
where what is saved under it is the type it names. It tells the options,
`type`, `storage`, depth, bytes and folders (the saved summary of decision
0057) and `differ`, the refusal's labels. The first check found that main's
Continue of a solve a file left solving, with options naming another
search, was not refused: it searched from the first move beside the saved
search and threw it away once through (the v1.8.1 fixture: "no
solution", the folder gone). Such a Continue is refused now where
`foundSaved` finds the search, with the in-memory refusal's words
(decision 0043, extended; open point 6), and the search is kept. Tests:
the contract case (found set and null, the refused Continue), an
in-process engine case (paused in memory, saved and reopened, refused,
carried on with the options found), a `[slow]` core case for the types
and storages found, the API tables' enums; `api.generated.ts` regenerated
(the recordings unchanged). **7.2** (1041a62, 5 files, +543 −15):
`web/src/renderer/solver/resume-text.ts` (DOM-free: `TYPE_NAME`,
`resumeOptions`, `tabChange`, `resumeQuestion`, `resumeButtons`,
`matchedFlash`, `dropSavedText`, `dropSavedButtons`, `folderBytes`) and
its unit test, and `askChoice`'s extras in `shell/dialog.ts` (modal only,
wide, a Details fold). **7.3**: `run-questions.ts` `askContinue` answers
`ContinueAnswer` (options, `'startOver'` or null). On `savedAs` none with
`found` it asks Saved Search Found (`askResume`, dialog id `resumeSaved`,
wide, the storage, disk and folders under Details): Continue as <Type>
(the default, as Behavior has it) sets the boxes `tabChange` names through
the host's new `setOptions` (the workspace's `setOption`, as `storeRelaxed`
does), flashes `matchedFlash` and carries on with `resumeOptions`. A found
search kept with a window goes on `fromWindow`, never on to Continue as the
Relaxed Puzzle?. Start Over (danger) answers `'startOver'`, Cancel null.
It is not asked, but carried on so, when the boxes are already as they
must be (a page that guessed the run's options) and after Cache Disk Full
answered with a plain Continue (one question at most). A question asked
here also keeps Carry On the Slower Search? from following it. What
`found` does not name is left to the engine's refusal, shown as before.
`workspace.ts` `run()`: `'startOver'` becomes Solve with the options shown
(Choose Search Type where the box is off). **7.4**: before `solve.start`
on a sliding problem that is not paused (not `abortMode`) and not in the
new `aborted` set, `savedFolders` (`solve.searchFolders`), then, with
folders, `askDropSaved` (dialog id `dropSaved`; the disk from the cache
listing through `folderBytes`, the folders under Details; Cancel the
default, Start Over solves). `abortSolve` adds the problem when the solve
is gone afterwards, a launched run removes it, a new document clears it.
The extra lookup before Solve's call widened an old race: the nested
fixture's e2e test, which Solves a problem that is already finished
again, read the old run's counts once (`runEnded` matched the finished
state before the new run began). The lookups between Solve and its call
(`solve.searchFolders` and Choose Search Type's `sliding.gridAdvice`) now
count as edits under way through the host's new `track`
(`Edits.track`), so `#stage[data-busy]` holds from the click to the
call. That closes the older `gridAdvice` gap too. **7.5**: in
`sliding.e2e.ts`, two new tests on the heart that has the relaxed puzzle,
paused out of disk (helpers `answerNote` and `pausedHeart`): a Relaxed
search with its Relaxed puzzle box ticked off (the words, the buttons'
order, the default, the danger, the Details fold with the folder, Cancel
leaving it paused), then Allow Nested Slides off too (both told),
Continue as Relaxed setting both boxes (the flash, the stored settings)
and carrying the search on to its one solution; and a full search with
optimized paths ticked (Continue as Full Search offered), Start Over
solving anew with no type question and the folder gone, then paused
again, the fixture opened afresh (the copy saved before the pause), Solve
warning with Cancel focused and the folder under Details, Cancel keeping
it, Start Over then Choose Search Type solving and deleting it. The reload
test's Continue with other options now offers the search as it was
(Cancel, then Continue as Full Search setting the box back) instead of
the refusal; and the v1.8.1 test's Abort, then Solve, now asserts that
the folder is still there and Solve asks only the search type (the
`aborted` set). Unit tests in `web/tests/unit/dom/run-questions.test.ts`
(11 new): the question's buttons, default and extras; Continue as <Type>
setting the boxes and carrying on; Start Over; unasked when the boxes
match; a window found; none after Cache Disk Full or before Carry On the
Slower Search?; nothing found; Solve's warning with none, Cancel and
Start Over. Runs: `just app-check` passed (21 s); `just app-test` passed
(92 s, 1334 tests); `npm run build`; `sliding.e2e.ts` whole, alone (first
run 20 of 21, the nested fixture's race above; after the fix 21 passed,
59 s); the three new and changed tests and the nested fixture's,
`--repeat-each 5 -g`, alone: 20 passed (48 s); the other specs that Solve
sliding puzzles (`cache`, `keymap`, `play`, `solve-save`, `solver`,
`slide-pause`, `tray-border`), side by side: 53 passed (2.6 min); the
v1.8.1 test with its new assertion, `--repeat-each 5`, alone: 5 passed
(8 s). Not run: the C++ suites (no C++ change in 7.3 to 7.5; 7.1's runs
are its own); the whole e2e suite (not asked). Not tested end to end:
Saved Search Found after Cache Disk Full, which is covered only by the
unit test (getting both on one heart depends on the disk budget's
offers).

## Stage 8: decision records, docs, guide

**8.1 (Opus 5.5, medium).**
- Decision records at the next free numbers (0058 is named by
  docs/PLAN_FINISHED/MERGE-PUZZLE-FILES-PLAN.md):
  - **Pause at the end of the move**: the pending pause, the question,
    its skip rule (1 minute) and default (the ratios chosen), the
    estimate and its bases, the visited wait asked the same, the
    last-block fix, close and quit asked the same (Close Now, Close at
    End of Move, the waiting window, quit across windows, the OS case),
    the long-search switch, the CLI. Names 0034 and 0030. What was not
    done: keeping a move's work through a pause
    (docs/PLAN_FINISHED/SLIDE-PAUSE-KEEP-WORK-PLAN.md, a draft not
    scheduled).
  - **Save never pauses a solve**: the save copy per family, what the
    file holds in each case and the words, the dirty flag, the journal
    without save points for sliding and with stacking, Save As and the
    rescue copy. Amends 0034's last paragraph ("A save the user asks
    for … pauses the search": it never does now), 0010's "Results" (a
    puzzle saved while a solve runs holds the solve as of its last save
    point or finished move) and 0024 (File ▸ Save during an assembly
    solve stops it only at a save point known to take under about 3
    minutes, carried on at once; the estimate, the cap and the
    fallback).
  - Resume's choices go into the first record or a third, as open point 1
    settles; names 0043.
- `docs/ARCHITECTURE.md`: map lines for `move-end-text.ts`,
  `move-end-question.ts`, `save-text.ts`,
  `resume-text.ts`, the new test files; the rules of the solve module
  (the save copy, the level-end pause) and of `app` (save beside a live
  run).
- `docs/webui-spec.md` §Run and §1: the question, the pending state, Save
  during a solve (the brief save point), the close and quit question and
  the waiting window, Past Results Found, Solve's warning.
- The guide, `solver-tab.md`: Pause (what it keeps, the question, the
  wait), line 175 (Save: the solve goes on), line 411 (the switch
  "finishes the move under way (as Pause does)", made true), the Run
  table's Pause row (`:576`), Past Results Found; `getting-started.md`'s
  Unsaved changes (a running solve's line); `docs/API.md` is generated.
- The guide, `command-line.md:813`: Ctrl-C in a sliding `-d` run stops
  at the end of the move, a second at once, a third quits (stage 6).

**Tests.** `just site-build` (the link check), `npm run test -- spelling`.

**Commit message.** `Docs: Pause at the end of the move, Save that never pauses, and Past Results Found (decisions 00NN to 00NN)`

Done (2026-12-10), drafted in d11db75 after stages 1 to 4 and 6,
finished after 5 and 7: decisions 0059 (Pause at the end of the move,
with close and quit and the long-search switch), 0060 (Save never pauses
a solve) and 0061 (Saved Search Found; the decided title replaces "Past
Results Found"); 0043 has an amendment section and the 0061 note in its
Status, and 0034, 0010 and 0024 have amendment notes. 0059 records that
the engine's "cut short at shutdown" log line was not done (the main
process logs System Shutdown), and 0061 takes step 7.1's refused
Continue (0043 extended). `docs/webui-spec.md` §1 (the close and quit
question and the waiting window; Save during a solve), §5, §8.3 (Pause;
the switch's wait; Saved Search Found and Solve's warning) and §9.3. The
guide: `solver-tab.md` (new sections Pause, Saving during a solve and
Closing with a solve running; the switch's wait, Saved Search Found and
Solve's warning, the crash recovery copy, the Run table, the running
line, the stopping text), `getting-started.md` (a running solve's line,
the close question, quit across windows), `command-line.md` (Ctrl-C) and
`code-base/commands.md` (`SHAPELOGIC_LONG_SEARCH_SECONDS`).
`docs/ARCHITECTURE.md`: every added file has its map line; decision
numbers added in place (prose at 500 lines). Runs: `just site-build`'s
build and link check passed, its demo test failed (the demo predates the
branch's `web/src`: `just site-demo`, which needs Emscripten, at the
release); the spelling test; the architecture map, ctest and vitest.
Decision numbers 0059 and 0060 were also claimed by the unbuilt
FILE-REPAIRS-AND-BACKUPS-PLAN, and 0059 by SLIDE-PROVE-FEWEST-PLAN: they
take the next free numbers when built.

## Audit B: stages 3, 5, 6, 7 and 8

A fresh Opus 5.5 agent, `/code-review high`, on the diff of those stages,
then the flows in the e2e specs: Pause asked and answered each way, the
default on each side of the ratio, the visited wait; pending, reloaded,
aborted; Close Now and Close at End of Move, the waiting window, Don't
Close, quit across windows; the switch waiting; Past Results Found each way;
Solve's warning; the CLI's Ctrl-C twice. It checks that no path pauses a
sliding move of more than a minute without saying what is lost, that Save
never pauses, and that the words match the engine's fields. Go, no-go, or
go with fixes; fixes by a new agent of the step's model. Then the plan
moves to `docs/PLAN_FINISHED/`.

Verdict (2026-12-10): go with fixes. No path pauses a sliding move of
more than a minute without first saying what is lost; Save never paused a
sliding or stacking run; the words read the engine's fields as the API
describes them; every spec of the flows passes, and four flows they did
not cover pass too. One bug leaves the solves paused after a close that
failed (1); one carries on a run against the user's earlier pause (2); one
is the CLI's Ctrl-C outside a search (3); two are words that go stale or
say more than the engine tells (4, 5). None fixed yet:
1. **Bug: a close's Save that fails leaves every solve paused, and drops
   a waiting long-search switch, without a word.** `saveBeforeClosing`
   (`shell/files.ts:491-503`) calls `pauseAll` first, then `saveTo`; when
   the write fails (or `savedForGood` is false: the Play tab's games still
   unsaved), `closeAfter` (`:512-518`) and `confirmDiscard` end the close
   and keep the window, but nothing carries on the runs `pauseAll` paused.
   `pauseAll` has also cleared every switch (`workspace.ts:2339`), and a
   switch whose run paused after a close's wait ended is dropped by
   `switchUnderClose` ('drop', `workspace.ts:961`), so a Continue as Relaxed
   that waited is lost too. Inputs: a solve running, the window closed,
   Close (or Close Now), then Save, and a write that fails (a read-only or
   full disk): the window stays, a sliding move already cut (as the
   question said, since the window was to close), every run paused. The
   guide says only "If the save fails, the window stays open and says
   why." Low (needs a failed write). Steps 5.1 (`saveBeforeClosing`,
   2a9d2fd) and 5.4 (the switch, fefc369): carry the runs `pauseAll`
   paused on again when the close is given up (as `carryOnAfterClose`
   does), or at least say they are paused.
2. **Bug: Don't Close carries on a run the user had paused, or had asked
   to pause at the end of its move, before the close.** `CloseWait.begin`
   (`solver/close-wait.ts:117-124`) puts every run that is not waited for
   into `pausedHere`, also one already stopping by the user's Pause (its
   `slideCanWait` is false then) and one whose own pause at the move's end
   waits but whose move loses a minute or less (not worth waiting for);
   `wishedBefore` is kept only for the runs waited for. `takeBack`
   (`:183-192`) then calls `carryOn`, and `carryOnAfterCloseNow` continues
   each once it has ended paused. Inputs: two sliding runs in one window;
   Pause Now on B (or Pause at End of Move on a short move of B); the
   window closed, Close at End of Move for A; Don't Close: B is continued,
   against the user's Pause. Low (two runs in one window and a Pause just
   before a close). Step 5.2 (dd4f4a1): leave out of `pausedHere` the runs
   already stopping or with a pause of the user's waiting, as
   `wishedBefore` does for the runs waited for.
3. **Bug: in the CLI, Ctrl-C while no start's search runs does not stop
   the program.** For the whole of a sliding `-d` solve the handler only
   counts. With no search under way (`SlideInterruptWatch::act`,
   `cli/main.cpp:550-556`: preparing, the assembler finding the next start
   or exhausting its space after the last) the first Ctrl-C prints
   "Stopping: no more start layouts are searched." and the assembler goes
   on until its next assembly, whose callback then stops it; the second
   Ctrl-C does nothing, and only the third ends the process. Before stage
   6 one Ctrl-C ended it. Also, a Ctrl-C counted between the check at
   `:1732` and `ctrlCWatch.searching(&stops)` at `:1751`, with the
   watcher waking in that window, is taken as "between searches" and the
   start's whole search runs (microseconds a start: theoretical). Low.
   Step 6.1 (2df08fe): with no search under way, stop the assembly (or
   quit on the second Ctrl-C), and look at the count again once
   `searching` is set. (The exit code 0 after a Ctrl-C is as 0059
   decided, not a finding.)
4. **Words: the questions' numbers are those of the moment they open,
   and the next dialogs come before anything is asked of the engine.**
   The close question, then the unsaved-changes question (and a Save As
   path for a puzzle with no file) are answered before `solve.pause`
   (Close Now, the short form's Close, through `pauseAll` or the engine's
   end) or `solve.pauseAtLevelEnd` (Close at End of Move, `waitForMoveEnds`
   after `askSave` in `files.ts` `close` and `confirmDiscard`). The move
   goes on meanwhile: the short form's "the 40 s of work on that move is
   searched again" can be minutes by the time Close and Save are
   answered, and the move a Close at End of Move named can end while the
   unsaved-changes question is open, so the close waits for the next
   move, about twice as long (the banner names it, so this is not
   silent). The Pause question and the pending questions keep the numbers
   they opened with too. Property (a) holds when the question opens. Low.
   Steps 3.2 and 5.1/5.2 (as the plan ordered them): ask
   `pauseAtLevelEnd` as soon as Close at End of Move is answered, and keep
   the save answer for after; or say again in a flash what was cut.
5. **Words: Saved Search Found's depth and disk are of all the problem's
   saved searches, not the one found.** `slideFoundJson`
   (`engine/methods_sliding.cpp`) takes `savedSummary` of the problem
   (the deepest search's depth, every folder's bytes and folders), as the
   API says, while the question says "This problem's paused search was
   found: Relaxed, 186 moves deep" (`resume-text.ts` `foundText`) and its
   Details list every folder. A problem with two saved searches (a relaxed
   switch keeps the old one until the new search has made its first move
   at each end, decision 0055) is told the other one's depth. Low. Step
   7.1 (5b2c1c0): the summary of the found search's own folders. A nit
   with it: `closingDoes` on move 1 reads "is searched again at Continue in
   the cache folder" (`move-end-text.ts`, no moves before it to keep).

Tried and found sound:
- The code review (`/code-review high` over the fourteen commits, then
  each finding checked in the code): its six findings are 1 (two of
  them), 2, 3 (two) and the CLI's exit code; nothing else held up. The
  dialogs and the engine's events: the Pause question closes with its run,
  no answer acts on a run that has stopped or on another document, and a
  run that ends during the close question or its wait settles the wait
  (`solves.whenEnded`, released by `clear` for a new document). The main
  process's closes (`window-closes.ts`): a waiting window never gets the
  native ask, a page that died still does, a quit goes past a waiting
  window and quits after the last, Cancel ends it there, a reload ends
  the close.
- (a) Every `solve.pause` the app sends: Pause (no question only at a
  minute or less, in a last merge, between moves, with no move told, or
  where the run cannot wait: text keys or no work folder, which the plan
  allows), the pending questions' Pause Now, the close questions (the full
  question says the amount, the short form's sliding line says it too,
  with "this search cannot wait for the move's end" where so), a close's
  Save after them, and the long-search switch where it cannot wait (its
  tips say the move is searched again, its flash how much).
- (b) The app's only `solve.savePoint` is the assembly save point
  (`autosave.ts`); a Save while a pause waits writes the file, the pause
  stays and the run ends paused at the move's end (flow T2 below, the call
  log holding no `solve.pause` or `solve.savePoint`); Audit S's try 5
  stands.
- (c) `askWhen`, `worthWaiting`, `defaultChoice` and `movePhase` read
  `cut`, `made`, `part`, `canWait`, `lostMs` and `leftFrom` as
  api/types.json describes them; the CLI's lines read `slideMoveEstimate`
  as the session does.
- Flows driven beyond the specs (a throwaway spec, deleted): T1, a reload
  while a pause waits: the new page shows it (the tag, Activity), Keep
  Searching from it, then a pause waited for across a second reload ends
  paused at that move's end with the flash; T2 above; T3, a pause of the
  user's waiting, then Close at End of Move and the banner's Don't Close:
  the user's pause stays and ends the run paused at the move's end, no
  `solve.continue`; T4, the banner's Close Now with the kept Save: the
  window closes, the file one move short. 4 passed, 2.5 min.
- Runs, one at a time after the sanitizer runs had ended:
  `slide-pause.e2e.ts` alone 14 passed, 5.6 min (as TEST-SUITES.md);
  `sliding.e2e.ts` and `solve-save.e2e.ts` 27 of 28, 1.7 min; the close
  and quit tests of `files.e2e.ts` and `windows.e2e.ts` 6 passed, 24 s;
  `ctest --preset dev -R "^cli"` passed, 25 s. The one failure is the
  reload test of `sliding.e2e.ts` (line 2076, the search's pictures
  awaited for 20 s after the reload), which failed once more in three
  runs alone: the assertion is older than this branch, which changes
  neither the preview nor its event, and the engine sends a picture only
  when the search has one, so a reload into a long move likely waits past
  the 20 s. A flake to look into, not traced to these stages.

Fixes (2026-12-10), findings 3 and 5 (Opus 5.5):
- **3** (`cli/main.cpp`). The assembly search runs on a token of the run
  (`assemblyStop`, also given to `reduce`). With no start's search under
  way, the first Ctrl-C stops it, prints "Stopping: the search for start
  layouts ends here, and no more of them are searched; those searched so
  far are kept as they ended. Press Ctrl-C again to quit at once.", and
  the second quits (the handler's `gSlideQuitAt` 2; two counted before
  the watcher woke quit at once). The run ends at once, exit 0, saying
  "Ctrl-C stopped the solve between start layouts' searches: …" (also
  after a start cut for memory before it), `--json` `"interrupted":
  "now"`. A start's search that a Ctrl-C was taken by but that ended by
  itself (found, met) stops the assembly search too as it ends
  (`SlideInterruptWatch::searched`), and the next Ctrl-C quits. The race:
  `searching(stops)` acts on the count under the watcher's lock before it
  sets the start, and answers false where a Ctrl-C came (the start is not
  searched), so a Ctrl-C is taken either before the search or in it,
  never lost between. `createMatrix` still runs without the token (a
  sliding matrix is quick; a stopped one would need its own end): a
  Ctrl-C there takes effect as it returns. The help, the guide
  (`command-line.md`) and decision 0059 say so. Test
  `test_sliding_ctrl_c_before_a_start` (a board of 11 by 11 with 26
  two-by-two pieces, made by the test, whose assembly search finds no
  start for hours; SIGINT at "using assembler", and with `--json
  --progress` at the first progress line): the run ends at once with the
  two lines; on the CLI before the fix it ran on until killed (60 s). The
  second Ctrl-C's quit is not tested (the first ends the run within
  milliseconds, and two signals sent together may merge into one).
- **5** (core `sliding_search`, `engine/methods_sliding.cpp`).
  `SlideFound::folders`: the found search's own folders, every start's
  (`pendingSaved`, the body of `pendingSavedAs` with the folders of the
  lookup that answered, from `savedSearchOf` and `tableProbe`'s new
  `folder`), and `savedSummaryOf` over them; `found`'s `depth`, `bytes`
  and `folders` are that search's alone, not the problem's
  (`api/sliding.json`, `docs/API.md`, decision 0061). `resume-text.ts`
  needed no change ("Relaxed, 186 moves deep", "It takes … of disk. Its
  folder:" now read the found search's numbers). Tests: the Efficiency
  mode session case, after the relaxed switch with the board's own search
  kept beside it, finds the relaxed window alone (its folder, disk and 5
  moves) from two option sets; the `[slow]` foundSaved case checks its
  one folder; the engine case and the contract case put a copy of the
  saved search beside it (a second saved search of the problem no box
  names) and get the same `found`; both fail with the old
  `slideFoundJson` (two folders, twice the bytes). The case of a found
  search shallower than another could not be set up (the window a switch
  makes is the deeper and hides the old one), so the depth is checked
  only through the same summary.
- The nit with 5 (`move-end-text.ts`, left to the app's agent):
  `closingDoes` on move 1 reads "Closing pauses it on move 1; the 40 s of
  work on that move is searched again at Continue in the cache folder."
  Suggested: "… is searched again at Continue." on move 1, and "… at
  Continue; the 3 moves before it are kept in the cache folder." after it
  (` in the cache folder` moved into the `keptBefore` part).
- Runs (dev): the changed cases 3 of 3 (ASan 3 of 3, 20 s);
  `ctest --preset dev -R "^(cli|contract|api-docs)"` passed, 52 s; the
  CLI text check 86 of 86, 4 s; the new CLI test 5 of 5, 1.1 s each (and
  on the ASan CLI with the twice test, 59 s); `just test` passed, 183 s;
  clang-tidy (`just check`'s step) on the 11 changed C++ files clean,
  3 min. `just check-names` fails on the banner's button row class in
  `close-banner.{ts,css}` (since renamed `cw-buttons`)
  (dd4f4a1, stage 5), not these fixes.

Fixes (2026-12-10), findings 1, 2 and 4, the Ctrl+W words, the reload
test, the banner's class and the nit with 5 (Opus 5.5):
- **1** (`shell/files.ts`, `solver/workspace.ts`, `solver/close-wait.ts`,
  `solver/long-search.ts`, `shell/status.ts`). A close's Save that fails,
  or that is written but not for good, gives the close up
  (`Files.giveUp`): the Solver's `closeGivenUp` carries on what `pauseAll`
  paused (kept in `savePauses`, by generation) and what the close's wait
  paused (`CloseWait.giveUp`), with `solve.continue`: at once, or, for a
  run waited for, once it has paused at its move's end
  (`pausedAtLevelEnd`). A run the user had paused, or asked to pause,
  before the close stays as it was. `pauseAll` no longer drops the
  long-search switches: it holds them (`cutByClose` where it pauses their
  run), and a close given up carries them on (`carrySwitch`);
  `switchUnderClose` answers `hold` for `ended` and `now` (no more
  `drop`). The error is said with what followed (`errorText` and
  `tellError`, split out of `reportError`; `closeGivenUpText`, `cutMove`),
  for 10 s: "Save: could not open … for writing: Permission denied (errno
  13). The window stays open, and the solve goes on; move 52 was cut short
  and is searched again." Tests: move-end-text cases for the words;
  close-wait cases for the give-up (after the wait ended, after Close Now,
  before the other runs were paused); two e2e tests in
  `slide-pause.e2e.ts`, the run's file saved into a folder made read-only
  (0555) before the close. After Close Now, the flash names the move cut,
  the run is carried on (`solve.continue` after the failed
  `document.save`) and searches past that move. After Close at End of
  Move, the move ends, the save fails, and the search goes on from the
  next move, with no `solve.pause`.
- **2** (`close-wait.ts`). `pausedAtOnce`: a run already stopping
  (`CloseWaitRun.ending`: a pause, an abort or a save point under way, or
  its end told) or with the user's pause at the move's end waiting is not
  put in `pausedHere`, at the wait's start (`pauseOthers`) and at Close
  Now; `wishedBefore` is kept as before for the runs waited for. Don't
  Close and a give-up carry on only `pausedHere` and the waits the close
  asked. One change on purpose: with several runs waited for, one that has
  already paused at its move's end when Don't Close is pressed is now
  carried on from its next move (before, it stayed paused). Unit tests in
  `close-wait.test.ts`: the finding's two inputs (a Pause Now under way,
  and the user's pause at the end of a short move), and `pausedAtOnce`
  alone.
- **4** (`files.ts` `askSolves`; `close-wait.ts` `ask`, `pauseOthers`).
  Close at End of Move sends `solve.pauseAtLevelEnd` as soon as it is
  answered, before the unsaved-changes question; the at-once pauses of the
  runs that cannot wait come only after the save answer (and Save As's
  path). A Cancel there, or of Save As, takes the waits back (`on: false`)
  and ends the close, with nothing paused. Close Now and the short form's
  Close keep their order. Decision 0059's close section (and 0060's line
  on the close's Save), `docs/webui-spec.md`, the guide (`solver-tab.md`),
  the comments and `ARCHITECTURE.md` say so. Unit tests: the order, a
  Cancel before the move ended and after it. An e2e test:
  `solve.pauseAtLevelEnd` is in the log, and `data-pause-waits` is 1,
  while `#closeAsk` is open; after Cancel, `data-pause-waits` is 0,
  `slidePauseAtEnd` is false, the search goes past the move, and no
  `solve.pause` is sent.
- **Ctrl+W** (`keys.ts`, `keyboard-shortcuts.md`): "Close the window
  (asks about a running solve and unsaved changes)". No test compares the
  guide's table with the key table (`keys.test.ts` checks the keys of
  webui-spec section 6, not the words).
- **The reload test** (`sliding.e2e.ts`, the 20 s wait for the preview
  layer). The cause was in the app, not the test. After a reload the
  engine still sends the search's pictures (its watch outlives the page),
  and the first can come before the page has read the problem's parts
  (the tab's `showPreview` runs while `detail` is still null).
  `LivePreview.drawShot` then kept its key with no pieces, so nothing was
  drawn until the next revision, and the layer stayed the player's. Now a
  picture that comes before its problem's parts is not kept
  (`live-preview.ts`), and the workspace shows the last picture again once
  they are read (`loaded`). The test is unchanged.
- **The banner's class**, its button row's, ended in the old two-letter
  prefix: it is now `cw-buttons` (`close-banner.ts`, `close-banner.css`,
  with its variable renamed `buttons`), and `just check-names` passes. The check reads this plan too, so the line of the
  paragraph above that named the old class now says it was renamed.
- **The nit with 5** (`move-end-text.ts` `closingDoes`): " in the cache
  folder" moved into the kept part. On move 1 it reads "… is searched
  again at Continue."; on later moves "… at Continue; the 11 moves before
  it are kept in the cache folder." Two unit cases.
- Runs (build/release not rebuilt after fe13fa9, whose engine change
  these tests do not reach): the changed unit files 82 of 82; `just
  app-check` passed, 21 s (the first run, 46 s, failed only on Prettier
  for two files, then formatted); `just app-test` passed, 1345 tests,
  91 s; `npm run build` 1.4 s; `just check-names` passed. Alone, with
  `E2E_WORKERS=1`: `slide-pause.e2e.ts` 17 passed, 6.8 min;
  `files.e2e.ts` 20 passed, 52 s; `solve-save.e2e.ts` 7 passed, 29 s;
  `sliding.e2e.ts` 21 passed, 61 s. Five runs each: the three new
  slide-pause tests 15 of 15, 5.6 min; the reload test of `sliding.e2e.ts`
  5 of 5, 25 s (before the fix it failed one run in three).

## Open points

Marked **(the user)** where the user's decision is needed; the rest are
Claude's to settle in the stage, recorded in its Done paragraph.

1. (Answered 2026-12-09: Decided 16.) Resume's wording, for a discussion. The choices, each
   with its trade-off:
   - **a. The title.**
     (i) "Past Results Found" (the patch's): plain, says something was
     found, but "results" may read as solutions found, which a paused
     search may have none of.
     (ii) "Saved Search Found": exact (it is a saved search), close to the
     Cache Manager's words.
     (iii) "Continue the Saved Search?": a question, in the style of
     main's "Continue as the Relaxed Puzzle?" and "Carry On the Slower
     Search?"; says what the dialog decides rather than what happened.
     The same title is used by Solve's warning, so (iii) fits it least.
   - **b. The main button** (carry the found search on and set the boxes).
     (i) "Continue as <Type>" ("Continue as Relaxed"): matches main's
     "Continue as Relaxed" in the long-search notice; names the type, but
     not that the boxes change.
     (ii) "Continue as It Was": main's existing label in "Continue as the
     Relaxed Puzzle?", so one label for one meaning across dialogs; does
     not name the type.
     (iii) "Resume in <Type>" (the patch's): "Resume" is a new verb beside
     the Continue button it answers.
     (iv) "Match and Continue": says the boxes change; longest, and
     vague about what they become.
   - **c. Start Over in the dialog.**
     (i) Offer it (danger, never the default): one click to the common
     next step, but a destructive choice beside the safe one.
     (ii) Leave it out, and say "to search with the options shown,
     Abort, then Solve": main's convention (decision 0043), two
     deliberate steps, nothing destructive in the dialog.
   - **d. How much it tells.**
     (i) All of it: type, storage, depth, the options it was made with,
     disk, folder (the patch's): complete, long.
     (ii) Type, depth and the options that differ, the rest under a
     "Details" fold: short, but a fold to open for the disk and folder.
   - **e. The boxes.** (i) Set them silently with a flash (the patch's,
     and main's Continue as It Was for the Relaxed box), or (ii) list
     them in the button's text. (i) proposed.
   - **f. Solve's warning.** Default Cancel (proposed: Solve would throw
     the saved search away) or Start Over (fewer clicks for a user who
     meant to start over); and whether it is asked at all once stage 4
     makes files saved during a solve hold it (it then comes mostly from
     older files and undo).
   Proposed as a starting point: a(ii), b(i), c(i), d(i), e(i), f Cancel.
2. (Answered 2026-12-08: Decided 10, a brief save point of under about 3
   minutes; step 4.8.) The 3 minutes and the estimate's minimum of 5
   finished take-aparts are step 4.8's to tune; a take-apart far longer
   than the mean can still overrun, which the cap covers.
3. Step 4.2 (a sliding start searched with the assembler idle) is what
   lets Save write a fresh Solve's first start, the usual long search of
   one start. Without it, Save writes such a solve as before Solve
   ("without the solve"), every time, until the run is paused once. The
   plan builds it; if it proves much bigger than 1 to 2 days, the stage
   stops and asks.
4. After a Save during a solve, the document stays unsaved (the run goes
   on finding things the file lacks), as it is today after Save at a save
   point. The unsaved mark therefore does not clear; its list says why.
5. Keep Searching while the journal's save point is pending (before stage
   4 lands): the search still stops at the move's end for the journal,
   which carries it on. Accepted; stage 4 removes it.
6. Resume for a solve a file left solving: if main's Continue there
   searches from the first move and leaves the saved search behind, step
   7.1 refuses it as decision 0043 refuses the in-memory case; that is a
   change of engine behavior, said in the decision record.
7. **(the user)** What becomes of `feature/resume-dialog` and its
   uncommitted work in `feature_slide-relaxed-switch`, and of
   `tmp/resume-dialog-uncommitted.patch`, once stage 7 is merged: left as
   they are until the user says.
8. The estimate's quality: the split of a move's time between expansion
   and merges is measured from the last level of the same end only;
   stage 1.3's check decides whether a range ("20 to 30 min") reads
   better than "about 24 min", and step 3.1 the default's ratios.
