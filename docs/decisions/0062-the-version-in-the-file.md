# 0062: The version in the file

**Status:** accepted (2026-12-10); built by stage A of
`docs/PLAN_FINISHED/FILE-REPAIRS-AND-BACKUPS-PLAN.md` (the user's item 5).
Builds on 0006 (compatibility is one way: a file ShapeLogic writes need not
open in BurrTools) and 0008 (what a newer version wrote is kept).
`core/shapelogic/io/puzzle_file.{h,cpp}` (`Release`, `parseRelease`,
`kFormatVersion`, `fileVersionFor`, `FileOrigin`, `ShapeLogicMark`,
`kShapeLogicMarks`, `LoadReport`, `PuzzleWrite::version`, `readVersion`,
`fileMarks`), `io/puzzle_file_voxel.cpp` (`voxelMarks`),
`io/puzzle_file_problem.cpp` (`problemMarks`), `io/paused_solve.{h,cpp}`
(the `version` of `writePausedSolve`, `savePausedSolve`),
`core/shapelogic/app/document.{h,cpp}` (`DocumentSettings::fileVersion`,
`Document::fileVersion`, `openReport`), `cli/main.cpp` (`fileWrite`).

## Context
Every file BurrTools and ShapeLogic wrote said `<puzzle version="2">`
(BurrTools' format mark; a very old one says 1). So a file did not say which
program or which release wrote it: a file from a newer ShapeLogic opened
without a word, and what this version does not read of it was dropped by
the next save (the lists that do not keep unknown data, decision 0008); a
BurrTools file could not be told from ShapeLogic's own. The user asked that
the file say the full version that wrote it, so that the app can say "this
file was made with x.y.z and will be changed", and that a file without one
be taken as most likely BurrTools'.

Every reader released so far (BurrTools, ShapeLogic v2.3 and earlier)
reads `version` with `atoi` (`strtol`), which stops at the first character
that is not a digit, and refuses anything but 1 and 2.

## Decision
**The writer writes the release that saves:** `<puzzle version="2.4.0">`,
`versionString()` (always X.Y.Z, `cmake/ProjectVersion.cmake`). Older
readers read it as 2 (the major) and open it as before; nothing else in the
file changes. The core never reads the release itself (no global state in
`core/`): the writers take it, one field for every form
(`io::PuzzleWrite::version`; the paused solve's writers a `version`
argument), and a caller that gives none writes `kFormatVersion`, "2". The
`Document` gives `fileVersionFor(versionString())`, which is "2" for a
build without a tag (`0.0.0`, which an older reader would refuse), unless
its `DocumentSettings::fileVersion` names another; Save, Save As, the
rescue copy (`writeBytes`) and `.slsolve` export write it alike. The CLI's
`--save` writes it too. The Python module writes "2", as the original's
module did. The tests write "2", so that every comparison of written bytes
(with the original's recordings, with a reread file) stays byte for byte.
The text the document hashes for its changes since the save (`restText`)
writes "2" whatever a save writes: which release writes a file is no change
of what it holds.

**The major is the format's mark.** A reader takes `version` as "1" or "2"
(the mark alone: no release named), or as a release, "X.Y.Z" ("X.Y" and a
single other number are read as X.Y.0 and X.0.0), and refuses only what is
not a number. What reads as 1 or 2 the original's way ("2 ", "2abc") is the
mark too, so every file that opened before still does. A release above the
reader's opens (it was refused as "can only load files of version 1 and
2").

**Where the file came from** (`io::FileOrigin`, in the `io::LoadReport`
the readers fill; the `Document` keeps the report of the file it opened,
`openReport()`, read against `versionString()`, with the repairs opening
made, the FILE-REPAIRS plan's stage B):

| Origin | When |
|---|---|
| `Current` | the file names a release no newer than the reader's |
| `Newer` | it names a newer one (never for a reader without a release, 0.0.0) |
| `OlderShapeLogic` | it names none, but holds a mark only ShapeLogic writes |
| `BurrTools` | it names none and holds none of those marks |

A report no file was read for (a new puzzle, an import, a `.slsolve`
imported) says `Current`: what was made here is this build's.

The marks (`ShapeLogicMark`, `kShapeLogicMarks`) were fixed from the
writer's history (`git log -p` of `core/shapelogic/io/puzzle_file*.cpp`).
v1.0's writer was the port of the original's, so everything it wrote is
BurrTools' too, `timeMs`, `<solverOptions>`, `<pending>`, `searched`, the
Panex rod set's `panex`, `pocket` and `channel` and a shape's `color`
among them. What ShapeLogic began writing after it, each with the first
release that wrote it:

| Mark | What | Since |
|---|---|---|
| `kMarkShapeStarts` | a shape's `start` attribute (its sliding starts; written up to 1.7.1, converted on load since) | 1.6 |
| `kMarkNewGrid` | a hexagonal or cairo grid, `<gridType type="7">` or `"8"` (decision 0023) | 1.7 |
| `kMarkSlideMarks` | the puzzle's `slideMarks` attribute, a problem's `<slideMarks>` (decision 0027) | 1.7.2 |
| `kMarkSlideCounts` | a problem's `slideGrid` or `slideLevelMs` | 1.8.1 |
| `kMarkImages` | `<images>`, a shape's `image…` attributes (decision 0038) | 2.0 |
| `kMarkTray` | `<tray>`, a shape's `border…` attributes (decisions 0045, 0046) | 2.1 |
| `kMarkUid` | a problem's `uid` (decision 0044); a shape's since after 2.3 | 2.1 |
| `kMarkPlay` | a problem's `<play>` (decision 0039) | 2.3 |
| `kMarkHistory` | a shape's or a problem's `was` (0044 amended) | after 2.3 |
| `kMarkOtherTilts` | a problem's `<otherTilts>` (decision 0056) | after 2.3 |

The sliding and stacking grids (types 5 and 6) are no mark: the original
has them (decisions 0014, 0015) and wrote them as ShapeLogic still does.
The hexagonal and cairo grids' mark was added by the plan's audit (stage
I): without it, such a file from before 2.1 read as BurrTools'.

From 2.1 every file with a problem holds a uid, so a file that names no
release and holds no mark is BurrTools', or a ShapeLogic's before 2.1 that
used none of the features above (it wrote what BurrTools writes). The last
two marks were written only by builds made after v2.3 and before this
decision, which already write their release.

## Consequences
- The builds released before this decision (v2.3 and earlier, and
  BurrTools) accept only a `version` that reads as 1 or 2. They open every
  file a 2.x writes ("2.4.0" reads as 2), but refuse one a 3.x writes
  ("3.0.0" reads as 3: "can only load files of version 1 and 2"). The
  builds made from this decision on refuse no number: they open a 3.x file
  as `Newer`. So a 3.0 cuts off only those old builds; if it should not,
  it keeps writing a major of 2 by a constant beside the writer (the
  `version` given to `PuzzleWrite`).
- A file a newer release wrote is known as such: the open report (stage B
  of the plan) sends its origin and version, and the app tells the user
  before a save drops what this version does not know (stage G).
- A `version` of 1 or 2 now says "no release named". A ShapeLogic file
  written before this decision is told apart from a BurrTools file only by
  the marks; one that holds none is taken as BurrTools'.
- Tests that compare a document's written bytes give
  `DocumentSettings::fileVersion` "2" (`io::kFormatVersion`); the
  `io::writePuzzle` forms without a version write "2" as before.

## What was not done
- The version is not written into a saved search's files (`state.bin`,
  the level files): they have formats of their own with their own
  signatures.
- The reader does not check the format against the release (a file named
  2.4.0 with a major of 2 and BurrTools' content is simply `Current`).
