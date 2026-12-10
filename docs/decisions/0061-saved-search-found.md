# 0061: Saved Search Found

**Status:** accepted (2026-12-10); built by stage 7 of
`docs/PLAN_FINISHED/SLIDE-RESUME-PAUSE-PLAN.md` (7.1 to 7.5), with the
words the user chose (the plan's Decided 16). Extends decision 0043 (a
paused solve is carried on as it ran: its refusal now also covers a solve
a file left solving); builds on 0055 (the search type apart from its
storage, whose names the question uses), 0057 (the saved summary of a
search, its depth and disk) and 0035 (a problem's saved searches).
`core/shapelogic/solve/sliding_search.{h,cpp}` (`sliding::foundSaved`,
`SlideFound`), `core/shapelogic/app/document.{h,cpp}` (`slideFound`, the
refusal of a Continue with no session), `engine/methods_sliding.cpp`
(`sliding.resumeAdvice`'s `found`), `api/sliding.json`,
`web/src/renderer/solver/resume-text.ts` (`TYPE_NAME`, `resumeOptions`,
`tabChange`, `resumeQuestion`, `resumeButtons`, `matchedFlash`,
`dropSavedText`, `dropSavedButtons`, `folderBytes`),
`web/src/renderer/solver/run-questions.ts` (`askContinue`, `askResume`,
`askDropSaved`, the `aborted` set), `web/src/renderer/solver/workspace.ts`
(`run`'s Start Over, `setOptions`, `track`),
`web/src/renderer/shell/dialog.ts` (`askChoice`'s `wide` and Details
fold).

## Context
A paused sliding search is named by the options it depends on (nested
slides, partially nested slides, vertical moves, the orientations, the
optimized paths' grid, the relaxed puzzle). Change one of those boxes on
the Solver tab while the search is paused and Continue no longer names it:
decision 0043 refuses that Continue for a solve paused in memory, in a
message box listing the options that differ, and the user has to find and
set the boxes back by hand. Work built on v2.3 and never committed
offered to carry the search on instead, but probed
for it by calling the engine for each option set and named searches by
the pre-0055 types.

Checking main for this work found worse: Continue of a solve that a file
left solving (opened from the file, no session) with options naming
another search was not refused. It searched from the first move beside the
saved search, and threw the saved search away once through (a v1.8.1
fixture: "no solution", the folder gone).

## Decision
**The engine finds the search** (`sliding.resumeAdvice`'s `found`). Where
the options shown name none of a paused sliding solve's saved search
(`savedAs` none), the engine looks for it under the option sets that name
one: for a solve paused in memory its last run's options first; then, and
for a solve a file left solving, the nearest sets of those boxes, one box
changed first, in the order the old probes had, each looked up in process
(`sliding::foundSaved`). A set counts only where what is saved under it is
the type it names, so `type` (full, optimized, relaxed) is true and
`storage` is the found options' `savedAs`. It tells the options, the type,
the storage, the depth, the disk and the folders of that search alone (the
saved summary of decision 0057 over its own folders, `SlideFound::folders`,
not over all of the problem's saved searches: a relaxed switch keeps the old
one beside it for a while, decision 0055; Audit B's fix) and `differ`, the
refusal's labels of the options that differ. Null otherwise.

**Saved Search Found at Continue.** With `found`, Continue asks:

> **Saved Search Found**
>
> This problem's paused search was found: Relaxed, 186 moves deep. The
> Solver tab's options are set for another search (Allow Vertical Moves
> off, Relaxed puzzle off), so Continue can't carry it on as they are.
>
> Continue as Relaxed carries it on from where it is and sets the options
> to match it.
>
> Start Over throws it away and searches again from the first move with
> the options as they are now. This can't be undone.

Under a **Details** fold: how it is kept ("It keeps every move", "… keeps
only its newest moves", "… is being switched by Free Disk and Continue to
keep only its newest moves"), its disk and its folders. A wide dialog.
Buttons **Cancel** (leaves the solve paused), **Start Over** (danger,
never the default), **Continue as <Type>** (Full Search, Optimized Paths
or Relaxed; primary, the default).
- **Continue as <Type>** sets the boxes to match through the workspace's
  own `setOption` (as the relaxed question's box is stored), flashes them
  ("Solver tab's options set to match the saved search: …") and carries
  the search on as it was made, in the storage it is kept in. A search
  kept with a window goes on from it, with no Continue as the Relaxed
  Puzzle? question after.
- **Start Over** is Solve with the options shown (through Choose Search
  Type where optimized paths are off).
- **Carried on unasked**, with the flash, when the boxes already match (a
  page that guessed the run's options), and after Cache Disk Full answered
  with a plain Continue: **one question at most** per Continue, and a
  question asked here also keeps Carry On the Slower Search? from
  following it.
- What `found` does not name is left to the engine's refusal, shown as
  before.

**Solve's warning.** Solve on a sliding problem that is not paused, while
the cache folder holds saved searches of it (`solve.searchFolders`: a copy
of the puzzle saved before the solve was paused, a solve undone), asks
**Saved Search Found**: "A saved search of this problem was found in the
cache folder, but this copy of the puzzle holds no paused solve to carry
it on: Solve would throw it away.", that the copy saved with the solve
paused (or its crash recovery copy) carries it on, and that Start Over
cannot be undone; the disk (from the cache listing) and the folders under
Details. Buttons **Cancel** (primary, the default: the search stays) and
**Start Over** (danger: solves, which deletes it). Not asked after an
Abort of that problem in this window since its last run (the `aborted`
set: Abort leaves the searches for Solve on purpose); a run launched takes
the problem out of the set, a new document clears it. The lookups between
Solve's click and its call (`solve.searchFolders`, Choose Search Type's
`sliding.gridAdvice`) count as edits under way, so the page is busy from
the click to the call.

**A Continue that names another search is refused, file or not** (decision
0043, extended). A Continue of a solve a file left solving, with options
that name another search, is refused where `foundSaved` finds the saved
search, with the in-memory refusal's words, and the search is kept. The
Solver shows Saved Search Found before it comes to that.

## Consequences
- A search is never begun again, and never thrown away, because a box was
  changed while it was paused; the way back is one button, and the boxes
  follow.
- `sliding.resumeAdvice` has `found` (and the API tables its enums); the
  fake engine's recordings did not change.
- After decision 0060 a file saved during a solve holds that solve, so
  Solve's warning comes mostly from older files and from undo.

## What was not done
- Saved Search Found after Cache Disk Full is covered by unit tests only:
  no fixture gives both on one board within the disk budget's offers.
- No search for a saved search under options that are not the Solver's
  boxes (the A/B switches of the CLI).
