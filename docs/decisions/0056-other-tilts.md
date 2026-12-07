# 0056: Other tilts: a tilted problem tried at the tray's other tilts

**Status:** accepted (2026-12-07); stage H of
`docs/PLAN_FINISHED/TILTED-SQUARE-DEEP-CHECKS.md` (the core and the engine)
is in the code; the Solver's part is stage I. Builds on decision 0045 (the
tray, its placements, `PlacementFit`) and follows decision 0011 (an
analysis freezes the document). `core/shapelogic/model/tilt_result.h`
(`TiltSlope`, `kOtherTilts`, `TiltResult`, `TiltAssembly`),
`core/shapelogic/model/problem.h` (`Problem::otherTilts`, `setOtherTilt`,
`clearOtherTilt`), `core/shapelogic/app/tilt_fit.{h,cpp}` (`TiltFit`,
`AssemblyForms`, `TiltLimits`, `otherTiltsOf`),
`core/shapelogic/app/document_tilted.cpp` (`Document::otherTilts`,
`startTilts`, `trayScratch`; `TrayEdits::tiltsStart`, `tiltsStop`,
`tiltsProgress`, `tryingTilts`; `setScratchBoard`), `Document::poll`
(`core/shapelogic/app/document.cpp`), `storedOtherTilts`
(`core/shapelogic/solve/solve_session.h`),
`core/shapelogic/io/puzzle_file_tray.cpp` (`readOtherTilts`,
`writeOtherTilts`, `kSlotOtherTilts`), `api/tray.json` (`tray.tiltsStart`,
`tray.tiltsStop`, `tray.tiltsStatus`, `tray.tiltsProgress`,
`tray.tiltsEnded`), `api/types.json` (`SolverSettings.otherTilts`,
`ProblemSummary.otherTilts`, `OtherTilt`, `TiltSlope`, `TiltState`),
`api/solution.json` (`solution.page` and `solution.get` with `tilt`),
`engine/methods_tray.cpp`, `engine/methods_solution.cpp`,
`engine/events.cpp` (`pollTilts`).

## Context
A Tilted Square puzzle is designed for one tilt of its tray. A designer
wants to know that the pieces go in at that tilt only: an assembly at
another tilt is a second solution nobody meant. Choosing a tilt by hand
(Tilt & tolerance) and trying its placements (decision 0045's Placements)
answers that one tilt at a time. The user asked (2026-11-24) for the check
after every solve: every placement at each other tilt, the assemblies
themselves and not counts alone, behind a switch that is on at first, and
saved with the problem.

## Decision
**The tilts.** Straight (0 down 1 over) and 1 down 1 over to 1 down 6
over: seven (`kOtherTilts`), without the tray's own, so six for most trays
and seven for a tray at a tilt that is none of them (2 down 3 over).
Everything else is the tray's: width, height, walls, allowance. Only the
slope and the shift change.

**The job.** `TiltFit`, a `BackgroundJob` on `PlacementFit`'s pattern, on a
puzzle of its own (`Document::trayScratch`, which the fit now shares, with
`setScratchBoard` and `boardTakesNone`). For each tilt in turn it lists
the boards the tray gives at that slope (`tilted::placements()`: stage G's
boards, the best placement first) and solves the problem on each by an
ordinary `SolveSession` that keeps every assembly, so that a board's
assemblies are what the Solver would find with that placement in use. The
pieces are turned over or not as the solve's options say.

**One list a tilt.** The boards of a tilt overlap, and an arrangement of
the pieces that is small enough fits on several of them. Sliding the grid
under the pieces does not change how they lie against one another, so such
an arrangement is one assembly of the tilt. Two assemblies are the same
when one is the other moved by whole cells or turned by quarter turns in
the tray's plane, and mirrored too when the pieces may be turned over.
`AssemblyForms::form` makes that a comparison of strings: each piece's
cells (with their state and color) where the assembly puts them, the piece
named by its part, the least x and y moved to 0, the pieces in order, and
of the four turns (eight with the mirror images) the least. The first
board an arrangement is found on is the one it is kept with (its shift),
which is where it is drawn.

The rule holds within one board too. A board that lies on itself when
turned (Triple Play's, half around) gives a solve whose symmetry breaker
is off (pieces not turned over: decision 0045) the same arrangement twice;
the tilt has it once. So the count of a tilt can be less than the solve's
own count would be with that tilt in use: Triple Play's "One face up" has
2 assemblies as solved at 1 down 3 over, and 1 at that tilt when tried
from another.

**The limit.** At most 100,000 assemblies of a tilt are compared
(`TiltLimits::maxCompared`), in the order found; a board's solve is paused
once it has found more than are left to compare. Past the limit the tilt
ends there, finished, its count that of the arrangements among those
compared and said to be "at least" (`TiltResult::atLeast`). The count is
"at least" too when the list of the tilt's boards is not complete
(`tilted::Placements::complete`). The assemblies kept to show follow the
solve's `solutionLimit` and `solutionDrop` as a solve that saves its
assemblies keeps them (spread evenly over those found); each keeps its
number among the tilt's assemblies.

**When it runs.** `Document::poll()` starts it as it takes in a tilted
problem's solve that ended finished (not paused, stopped or failed), when
the problem's stored solver option `"otherTilts"` is not `"0"` (absent
means on: `storedOtherTilts`), with the options of that solve.
`TrayEdits::tiltsStart` starts it by hand: it tries the tilts that have no
finished result, and every tilt when all are finished. It is an analysis
to the document: while it runs the document is frozen (`solving()`), and
its problem refuses a solve, a fit and an edit until it is stopped or
over. A stop keeps the tilts finished; the tilt under way keeps what it
had found, marked not finished, and those after it have no result.

**Where the results live.** In the problem (`Problem::otherTilts`), one
`TiltResult` for each tilt begun: the slope, finished or not, the boards
and how many were tried to the end, the count, "at least", and the kept
assemblies with their shifts. They are solutions to the model and to the
undo: dropped by a solve's start, by Reset, and by any edit of the
problem's pieces or of the tray (which changes the board, so every piece);
left out of the copy a settings step keeps and brought back by the undo of
what dropped them. Each tilt's result goes into the problem at the poll
after the tilt ended, as a revision of its own, so a client sees the tilts
fill in one by one. The try the document starts has no undo step: its
results belong to its solve's step (undo of the solve takes them out with
the solutions, redo brings both back). A try started by hand is one step,
"Try other tilts P1", as a take-apart's (decision 0011, amended): the
problem as it was, so that undo gives back the results the try replaced.

**The file.** A ShapeLogic-only `<otherTilts>` element of a `<problem>`,
after its solutions: a `<tilt>` each with `down`, `over`, `boards`,
`tried`, `assemblies`, `atLeast` and `finished`, its kept assemblies as
`<solution>` elements with `shiftX`, `shiftY`, `asmNum` (the number, when
not 0) and the `<assembly>` as a solution's. Written only when there are
results, so every other file is written as before. A tilt the reader
cannot take (not one of the seven, numbers that are none, a shift out of
range) is left out; an assembly that does not place the problem's pieces
is an error of the file, as a solution's is. A puzzle without a tray drops
them when it is opened.

**The engine.** `SolverSettings.otherTilts`; `ProblemSummary.otherTilts`
and `ProblemDetail.otherTilts`, every other tilt of the tray in order with
its state (`waiting`, `running`, `finished`, `stopped`), an empty list on
a puzzle without a tray; `tray.tiltsStart`, `tray.tiltsStop`,
`tray.tiltsStatus` and the events `tray.tiltsProgress` and
`tray.tiltsEnded`, as the fit's; `solution.page` and `solution.get` with
`tilt` read a tilt's kept assemblies (the order found or by the pieces),
and `solution.get` gives the board to draw one in, a whole `Tray`: the
tray at that tilt with a custom placement at the assembly's shift, which
is also what `tray.set` takes to use the tilt.

## Consequences
- After every finished solve of a tilted problem the document stays
  frozen until the other tilts are through: 0.06 s for Triple Play and
  about a second for the 8 by 8 fixture in a release build (its straight
  tilt reaches the limit). A puzzle with many assemblies at many tilts
  pays up to six times the limit. Stop ends it; the switch turns it off.
- A tilt's kept assemblies place the pieces as their shapes are now, in
  the grid of the board they were found on. Using the tilt (`tray.set`)
  lays the pieces' cells in the new board's box, so the same assembly
  solved there has other numbers.
- The results cost memory as solutions do (`Problem::solutionBytes`
  counts them for the undo steps' budget).
- A problem solved before this, or opened from an older file, has no
  results: every tilt waits until a solve or a start by hand.

## What was not done
- The tray's own tilt is not tried on its other placements (Placements
  does that by hand), and the CLI solves the tray's own tilt only. Both
  are left for the review of stage I.
- Tilts beyond the seven, and tilting the other way (the mirror image is
  had by mirroring the walls and turning the pieces over).
- The limit is written in the code, not a setting.
- A board and its mirror image are both solved even when the pieces may
  be turned over (as the fit does); the one list removes what that finds
  twice.
- The site's demo (the engine as WebAssembly) is not rebuilt by stage H.
