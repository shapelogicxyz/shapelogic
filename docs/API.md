# shapelogic_engine API

*Generated from `api/*.json` by `api/gen_api_md.py`; do not edit. The schema
is the contract (decision 0012); this page is its reference.*

`shapelogic_engine` speaks JSON-RPC 2.0 over stdio: one request per line on stdin,
one response or notification per line on stdout, logs on stderr. Binary
data (meshes, poses) comes as a **frame**: the notification
`{"jsonrpc":"2.0","method":"frame","params":{"frame":N,"bytes":L}}`, then
exactly L raw bytes; the reply referring to frame N follows. A frame holds
little-endian typed arrays at offsets that are multiples of 4, described by
the reply's `Frame` object.

**Ids** are strings: shapes `s7`, colors `c2`, problems `p1`, solutions
`sol42` (unique within their problem), playbacks `pb1`, explorers `ax1` and
`mx1`. Labels (`S1`, `C1`, `P1`) follow the list order.

**Errors** carry `data.errc`:

| code | errc | meaning |
|---|---|---|
| -32700 | parse_error | the line is not JSON |
| -32600 | invalid_request | not a JSON-RPC request (batches are refused) |
| -32601 | method_not_found | no such method |
| -32602 | invalid_params | a parameter is missing, of the wrong type, or unknown |
| -32001 | invalid_argument | a value out of range or malformed |
| -32002 | not_found | no such shape, color, problem, solution or handle |
| -32003 | parse_error | a file or bytes that are no puzzle |
| -32004 | io_error | reading or writing a file failed |
| -32005 | unsupported | valid, but not for this puzzle (what a grid or a solver lacks: a take-apart, an assembler, Panex columns) |
| -32006 | invalid_state | not now: pause the solve first, close the edit group... |
| -32603 | internal | a broken invariant in the engine or the core |

Every mutating method returns the document's new `revision` and is one undo
step (or part of the `edit.begin` / `edit.end` group); `document.changed`
follows it.

## Contents

- [Engine and settings](#engine-and-settings)
- [Document and history](#document-and-history)
- [Shapes and cells](#shapes-and-cells)
- [Colors](#colors)
- [Problems](#problems)
- [Sliding puzzles](#sliding-puzzles)
- [Stacking puzzles](#stacking-puzzles)
- [Tilted trays](#tilted-trays)
- [Solving](#solving)
- [Solutions](#solutions)
- [Playback](#playback)
- [Explorers](#explorers)
- [Exports](#exports)
- [Merging puzzle files](#merging-puzzle-files)
- [Types](#types)

## Engine and settings

What the engine can do, its settings (kept across documents), and the frame announcement.

### `engine.hello`

Tells the engine which protocol the client speaks; a client calls it first. The engine answers with the protocol it will speak (this version: 1) or refuses one it does not know (unsupported), so that when the protocol changes, old and new clients can be told apart.

Params:

| name | type | | description |
|---|---|---|---|
| `protocol` | integer | required | The protocol the client speaks. |

Result:

| name | type | | description |
|---|---|---|---|
| `protocol` | integer | required |  |
| `name` | `"shapelogic_engine"` | required |  |
| `version` | string | required |  |

Errors: `unsupported`

### `engine.info`

The engine's version, the grids and solvers it knows, the machine's threads, and its methods.

Params:

(none)

Result:

| name | type | | description |
|---|---|---|---|
| `name` | `"shapelogic_engine"` | required |  |
| `version` | string | required |  |
| `protocol` | integer | required | Raised when a change breaks clients. |
| `grids` | object[] | required |  |
| `solvers` | object[] | required |  |
| `slidingSolvers` | object[] | required | The solver of sliding puzzles, one: the Sliding Puzzle Solver (the Solver Type a sliding puzzle shows; there is none to choose). |
| `stackingSolvers` | object[] | required | The solvers of stacking puzzles (SolveOptions.stacking.solver), with the original's menu labels. The original offered one, by the problem's rod set: the Panex Solver for Panex columns, else the Stacking Solver, which a solve without a solver named uses too. |
| `hardwareThreads` | integer | required |  |
| `maxThreads` | integer | required |  |
| `memoryBytes` | integer | required | The machine's physical memory in bytes; 0 when it cannot be read. The automatic searchMemoryGB is half of it. |
| `methods` | string[] | required |  |

`grids`:

| name | type | | description |
|---|---|---|---|
| `grids.grid` | [Grid](#grid) | required | The grid of a puzzle, fixed for its life. hexagonal (hexagonal prisms in rows) and cairo (prisms on the Cairo pentagonal tiling) are this program's own (file type numbers 7 and 8): assembled and taken apart, with movement checks derived from their cells (decision 0025). |
| `grids.label` | string | required |  |
| `grids.assemble` | boolean | required | It has an assembler. |
| `grids.disassemble` | boolean | required | It has a take-apart. |
| `grids.supported` | boolean | required | This version solves its puzzles: every grid (stacking since the deferred plan's part 3b). |
| `grids.defaultSize` | integer | required | The size of a new shape in each direction, in cells. |
| `grids.sizeUnit` | integer | required | shape.resize counts in blocks of this many cells. |
| `grids.convertsTo` | [Grid](#grid)[] | required | The grids document.convertGrid converts its puzzles to (the original's Convert brick grid type to other): rhombic and tetraOcta for bricks, none for the others. |
| `grids.cubeLike` | boolean | required | Its cells are the cube grid's, one mesh unit each (bricks, sliding, stacking): a layer of the editor's plane is one unit thick, and a mesh's cells are its unit cubes. |
| `grids.cellToMesh` | Matrix3 | required | Where a cell lies in mesh units (the original's recalcSpaceCoordinates): this matrix times the cell's coordinates. Linear, so a cell minus a hotspot maps as one: where a placed piece's mesh goes. |
| `grids.extent` | object | required | The size in mesh units of a space of size s (the original's calculateSize: the box the meshes lie in, from 0): offset + matrix · u, where u is s in whole blocks of `unit` cells per axis, rounded up. |

`grids.extent`:

| name | type | | description |
|---|---|---|---|
| `grids.extent.unit` | integer | required | Cells per block: 5 on the rhombic grid, 3 on the tetra-octa grid, else 1. |
| `grids.extent.matrix` | Matrix3 | required | A 3x3 matrix by rows: row i times a vector [x, y, z] gives the result's axis i. |
| `grids.extent.offset` | number[] | required |  |

`solvers`:

| name | type | | description |
|---|---|---|---|
| `solvers.solver` | [Solver](#solver) | required | Complete (ShapeLogic), or Fast (Crowell): Andrew Crowell's take-apart. |
| `solvers.label` | string | required |  |

`slidingSolvers`:

| name | type | | description |
|---|---|---|---|
| `slidingSolvers.solver` | [SlidingSolver](#slidingsolver) | required | The one solver of sliding puzzles, the Sliding Puzzle Solver: no limit on the arrangements it visits (it keeps its older levels on disk and spreads each over threads), so it finds the fewest moves or proves there is no solution. The original's Fast and Deep solvers, which stopped at 250,000 and 1,000,000 arrangements, are not offered. |
| `slidingSolvers.label` | string | required |  |

`stackingSolvers`:

| name | type | | description |
|---|---|---|---|
| `stackingSolvers.solver` | [StackingSolver](#stackingsolver) | required | The Stacking Solver (the fewest rod transfers: the Panex search whenever the puzzle fits it, which pauses, carries on and saves itself, else a search of its own) or the Panex Solver (the Panex search alone, for rod sets with Panex columns; a puzzle it cannot take is refused with its reason). |
| `stackingSolvers.label` | string | required |  |

### `engine.shutdown`

Replies, then ends the engine: its solves pause and are waited for (end of input does the same).

Params:

(none)

Result: [Empty](#empty)

### `settings.get`

The engine's settings.

Params:

(none)

Result: Settings

### `settings.set`

Changes some settings; the others stay. A smaller undo depth drops the oldest steps.

Params:

| name | type | | description |
|---|---|---|---|
| `undoDepth` | integer |  |  |
| `threads` | integer |  |  |
| `solver` | [Solver](#solver) |  | Complete (ShapeLogic), or Fast (Crowell): Andrew Crowell's take-apart. |
| `slideFolder` | string |  |  |
| `slideDiskGB` | number |  |  |
| `slideDiskPercent` | number |  |  |
| `slideMinFreeGB` | number |  |  |
| `slideOffloadFolder` | string |  |  |
| `slideOffloadDiskGB` | number |  |  |
| `slideOffloadDiskPercent` | number |  |  |
| `slideOffloadMinFreeGB` | number |  |  |
| `slideOffloadWhenFull` | boolean |  |  |
| `panexFolder` | string |  |  |
| `panexDiskGB` | number |  |  |
| `searchMemoryGB` | number |  |  |
| `log` | LogSetting |  | How much of the application's log the engine writes (Settings.log). |

Result: Settings

### event `frame`

Announces a binary frame: exactly 'bytes' raw bytes follow this line at once; the reply that refers to it comes after.

| name | type | | description |
|---|---|---|---|
| `frame` | integer | required |  |
| `bytes` | integer | required |  |

#### Settings

| name | type | | description |
|---|---|---|---|
| `undoDepth` | integer | required | Undo steps kept (default 25). |
| `threads` | integer | required | The threads of a solve when its options do not say; 0 every hardware thread (default). |
| `solver` | [Solver](#solver) | required | The solver when a solve's or analysis's options do not say (default classic). |
| `slideFolder` | string | required | Where a sliding search keeps its levels once they outgrow the search memory, in a folder of its own that goes when the search ends, unless the search was paused or stopped on disk (its budget filled, or the disk down to 100 MB and the room to save itself): then it stays, and the next search of the same start carries it on (solve.continue) (the original's SHAPELOGIC_SLIDE_DIR); empty keeps everything in memory and makes the search memory the limit. Default: the user's cache folder's sliding folder. |
| `slideDiskGB` | number | required | The disk those levels may take, in GB (SHAPELOGIC_SLIDE_DISK_GB); 0, the default: half the free space, at most 200 GB. More than the disk has room for is held to its free space but a reserve (2 GB or a twentieth of it). On macOS the free space counts what the system frees on demand, as Finder does. |
| `slideDiskPercent` | number | required | The most those levels may take in percent of the size of slideFolder's disk; 0, the default: no such limit. With slideDiskGB as well, the smaller counts; held to the free space as slideDiskGB is (decision 0050). |
| `slideMinFreeGB` | number | required | The free space a sliding search leaves on slideFolder's disk, in GB: it stops, saved, before the free space would fall below it (and the room it needs for its next level); 0, the default: only its own reserve of 100 MB (decision 0050). |
| `slideOffloadFolder` | string | required | A folder on another disk (a network share, say) that a sliding search which keeps every level moves its old levels to (decision 0050): those it keeps only to trace its path back, once 4 levels old, copied there as it runs (synced, the size and the end checked, then the first copy deleted once no saved state names it), in a folder named as its folder in slideFolder. What the search compares against stays in slideFolder; a search with a window of levels (SlidingOptions.efficiency) moves nothing unless slideOffloadWhenFull. Between two levels the search waits for the copies when slideFolder's disk is short of room (solve.progress slidePhase offloading). A paused search's state names each level where it is, so solve.continue reads them there whatever this setting is then; with that folder not there the saved search is kept and nothing is searched. The path is traced back reading the levels there. The engine never makes this folder: one that is not there, or that is on slideFolder's disk (as a network share's mount point is once the share is gone), moves nothing. Empty, the default: nothing is moved. |
| `slideOffloadDiskGB` | number | required | The most the levels a sliding search moved to slideOffloadFolder may take there, in GB; 0, the default: no such limit. Once full, the older levels stay in slideFolder. |
| `slideOffloadDiskPercent` | number | required | The most they may take there in percent of the size of slideOffloadFolder's disk; 0, the default: no such limit. |
| `slideOffloadMinFreeGB` | number | required | The free space the levels moved leave on slideOffloadFolder's disk, in GB; 0, the default: 2 GB or a twentieth of what was free when the search began. |
| `slideOffloadWhenFull` | boolean | required | Whether a sliding search with a window of levels (SlidingOptions.efficiency) whose disk in slideFolder has no room for its next level moves its window's older levels to slideOffloadFolder instead of stopping (decision 0054): each end's levels before its newest, only as many as the room lacks (waited for: solve.progress slidePhase offloading; those the level after will lack moved while it is made), never an end's newest level, read there in order from then on, so that each level takes longer by what reading them over the network takes (about 1.5 to 2 times over a 1 Gb network share). A paused search's state (BTSLSV07) names each where it is: solve.continue reads them there whatever this setting is then. False, the default: such a search stops, saved, and solve.status's slideDiskStop says whether this would let it go on. A search that keeps every level moves its old levels whether or not. |
| `panexFolder` | string | required | Where a stacking solve's Panex search saves itself, in a folder per puzzle (the original's SHAPELOGIC_PANEX_DIR): a paused stacking solve is its saved search there, which solve.continue carries on (also after the engine or the document ended), solve.start and solve.abort throw away, solve.status describes, and the paused solve's export and import carry. Empty saves nothing (a search that outgrows its memory then finds its path by solving halves again). Default: the user's cache folder's panex folder. |
| `panexDiskGB` | number | required | The disk a saved search's levels may take, in GB (SHAPELOGIC_PANEX_DISK_GB); 0, the default: half the free space, at most 200 GB. The fuller it gets, the fewer levels are kept and the longer finding the path at the end takes. More than the disk has room for is held to its free space but a reserve, as slideDiskGB is. |
| `searchMemoryGB` | number | required | The memory the sliding and stacking searches running at once share, in GB; 0, the default: half the machine's memory (engine.info's memoryBytes), at least 2 GB. Each search running gets an equal part, which shrinks when another starts and grows when one ends; a sliding search moves older levels to its files to keep to it, a stacking search stops at it (decision 0028). A change reaches the searches already running. It decides every solve's memory: a solve's highMemory plays no part, and a note of a search that ran out of memory or disk names Settings ▸ Solver. |
| `log` | LogSetting | required | Write a line on the engine's log stream (stderr) for each thing that helps to understand afterwards what happened, for the app's log file: a file opened or saved, or not and why; a solve started (the problem by its label and name, `P5 "Board 1"`; its options; the solver it runs; the threads it runs with and, for a sliding or stacking solve, the search memory and disk, automatic ones as the amounts they come to), paused, continued, aborted, and how its runs ended; the settings changed; what the sliding searches told (the key each start layout's search runs in and what that means for its speed, a saved search carried on and how deep, one that could not be and why, a stop at the disk budget); every call that failed. Each line is `shapelogic_engine: LEVEL: Event: text`, LEVEL one of DEBUG, INFO, WARN, ERROR, and Event what happened in a few capitalised words (`File Opened`, `Solve Paused`). `off` (the default) writes only what went wrong in a notification or an analysis; `info` every line but DEBUG; `debug` also the sliding searches' step by step lines (each level done: its width, the arrangements visited, the disk used against its budget and the space free; each save of the search's state and what it names; a saved search read back, file by file; the levels thinned out to make room). |

## Document and history

The puzzle being edited (one per engine): new, open, import, save, the Puzzlecad export, grid conversion, the notes, undo and redo. A new document drops every playback and explorer handle.

### `document.new`

A new empty puzzle on a grid, or with tray a new Tilted Square puzzle (invalid_argument for a tray on another grid than bricks, or a slope with down above over); the grid never changes. The open document goes (as with document.open, document.openBytes and solve.importPaused): its solves pause and are waited for, its analyses stop, its handles are dropped, and after the reply its problems whose work the events were reporting get a last solve.state idle and solution.analyseEnded (stopped); the revision counts on.

Params:

| name | type | | description |
|---|---|---|---|
| `grid` | [Grid](#grid) | required | The grid of a puzzle, fixed for its life. hexagonal (hexagonal prisms in rows) and cairo (prisms on the Cairo pentagonal tiling) are this program's own (file type numbers 7 and 8): assembled and taken apart, with movement checks derived from their cells (decision 0025). |
| `tray` | [TraySettings](#traysettings) |  | A new Tilted Square puzzle (decision 0045), on the bricks grid only: the puzzle has this tray, its board as the first shape and one problem whose result is the board. |

Result: [Snapshot](#snapshot)

Errors: `invalid_argument`

### `document.open`

Opens a .xmpuzzle file (gzip or plain XML; one that inflates to more than 256 MiB is refused as parse_error); what this version does not model is kept. The document's path is the file read, unless `as` says otherwise (a rescue copy, document.saveRescue, reopened with `dirty` and its `base`). The open document goes as with document.new. Its snapshot says who wrote the file (`origin`, `fileVersion`), what opening it repaired (`repairs`) and whether the front end saves it at once (`saveOnOpen`: never with `as`, `dirty` or `base`) and what its first save asks (`firstSave`). A file opened with a loss among its repairs or a conversion, or a BurrTools file, is `dirty` at once and document.changes lists why (kind opened), unless the document stands for no file (`as` null).

Params:

| name | type | | description |
|---|---|---|---|
| `path` | string | required |  |
| `as` | string or null |  | The file the document stands for instead of `path`: the document's path, where document.save writes (a rescue copy of a puzzle that has a file); null for none (a rescue copy of an untitled puzzle). |
| `dirty` | boolean |  | The document starts with unsaved changes (a rescue copy): dirty until saved. |
| `base` | string |  | Only with `dirty` (else invalid_params): the base the rescue copy carried (document.saveRescue's `base`, as it was given), so that document.changes lists what it listed before the copy was written. One that is empty, of another version, cut short or not of this copy is no error: the changes are then not known in detail (document.changes's origin rescuedUnknown), as without it. |
| `firstSave` | [FirstSave](#firstsave) |  | Only with `dirty` (else invalid_params): the first save's question the rescue copy's record kept (document.saveRescue's `firstSave`), for a copy whose `base` is empty: the reopened document's first save asks it (Snapshot's firstSave). A `base` carries it too. |

Result: [Snapshot](#snapshot)

Errors: `io_error`, `parse_error`

### `document.openBytes`

Opens a puzzle from its file's bytes (gzip or plain XML; gzip that inflates to more than 256 MiB is refused as parse_error), base64; the document has no path unless one is given. The open document goes as with document.new, with the open report as document.open's (`saveOnOpen` only with a path, and so `dirty` for what opening dropped or converted).

Params:

| name | type | | description |
|---|---|---|---|
| `data` | string | required |  |
| `path` | string |  | The file these bytes stand for: the document's path, where document.save writes (a rescue copy of a puzzle that has a file). |
| `dirty` | boolean |  | The document starts with unsaved changes (a rescue copy): dirty until saved. |
| `base` | string |  | Only with `dirty` (else invalid_params): the base the rescue copy carried (document.saveRescue's `base`, as it was given), so that document.changes lists what it listed before the copy was written. One that is empty, of another version, cut short or not of this copy is no error: the changes are then not known in detail (document.changes's origin rescuedUnknown), as without it. |
| `firstSave` | [FirstSave](#firstsave) |  | Only with `dirty` (else invalid_params): the first save's question the rescue copy's record kept (document.saveRescue's `firstSave`), for a copy whose `base` is empty: the reopened document's first save asks it (Snapshot's firstSave). A `base` carries it too. |

Result: [Snapshot](#snapshot)

Errors: `invalid_argument`, `parse_error`

### `document.import`

Imports another program's puzzle file (File ▸ Import ▸ PuzzleSolver3D or Puzzlecad (OpenSCAD)) as a new, untitled document with unsaved changes: a cube-grid puzzle with one problem, its pieces one of each; Save then asks where to write the ShapeLogic file, never over the source. The file is read by its path or from its bytes, exactly one of the two, as it is (never decompressed), at most 256 MiB; one whose shapes would hold more than 2^27 cells together is refused (parse_error), as is one the format's reader cannot take (the original's "Could not load puzzle, sorry!"). The open document goes as with document.new.

Params:

| name | type | | description |
|---|---|---|---|
| `format` | `"puzzleSolver3D"` \| `"puzzlecad"` | required | puzzleSolver3D: a PuzzleSolver3D file (.puz): PIECE and RESULT size lines, each followed by the shape's rows, its layers side by side. puzzlecad: a puzzlecad OpenSCAD file (.scad): the pieces of its burr_plate and burr_piece calls, its first packing_box as the result (else a cube of variable cells). |
| `path` | string |  |  |
| `data` | string |  | The file's bytes, base64. |

Result: [Snapshot](#snapshot)

Errors: `invalid_argument`, `io_error`, `parse_error`

### `document.exportPuzzlecad`

The puzzlecad OpenSCAD file of a problem's pieces (File ▸ Export ▸ Puzzlecad (OpenSCAD)): the distinct shapes of its parts but the result, or with `copies` each part as many times as the problem has it (its maximum count; at most 4096 pieces); when that leaves none, every shape but the result; every shape when no problem is given (or the `shapes` listed). Each is the layers of its bounding box in one burr_plate, in the layout of puzzlecad's MagellanTIC.scad. A sliding puzzle's start/goal shapes are never pieces; with `tray` (sliding puzzles only, else invalid_argument) its trays are written too: the problem's board, else every board. A tray is a floor layer under its bounding box with wall layers on it, the cells it leaves empty: `lip` of them (at least one; none when it has no empty cell), and a lip grows the floor by a cell on each side and walls the ring around it. On the cube grid the file is the original's, its "burr_scal" comment typo fixed and without its disabled packing_box placeholder; on the sliding grid each tray is a packing_box (all but the first disabled with *), then the pieces' burr_plate (disabled while a box is written), scaled to [16, 16, 5.6] mm with beveled units and no inset. The header comment names the document's file, or `name` when it has none ("unknown" without either). Only for cube-grid and sliding puzzles with shapes (the original's "Puzzlecad export is only available for cube-grid puzzles.", "Nothing to export."), and some shape must have a cell ("Could not export puzzlecad file."): invalid_argument. Allowed while solving.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) |  | A problem; also names its solve and its analysis. |
| `name` | string |  | The file being written, for the header when the document has no file. At most 255 bytes, no control characters. |
| `copies` | boolean |  | With a problem, each part as many times as the problem has it, not each distinct shape once. Default false. |
| `tray` | boolean |  | A sliding puzzle's trays (its boards) as packing boxes; only on the sliding grid. Default false. |
| `lip` | integer |  | The height in cells of the wall around a tray (the tray grown by a cell on each side); 0, the default, for none. |
| `shapes` | [ShapeId](#shapeid)[] |  | Without a problem (giving both: invalid_params): the shapes to write as pieces, in this order, rather than every shape; a start/goal shape is left out. |

Result:

| name | type | | description |
|---|---|---|---|
| `text` | string | required |  |

Errors: `invalid_argument`, `not_found`

### `document.convertGrid`

The puzzle on another grid (Edit ▸ Convert brick grid type to other): each cube of a cube-grid puzzle becomes the cells that fill it (5x5x5 on the rhombic grid, 3x3x3 on the tetra-octa grid), the shapes keep their names, the colors and the notes stay, and each problem's definition is copied with its name, without its solutions. As the original, the document is replaced: it has unsaved changes, nothing to undo, and keeps its path, so document.save writes the converted puzzle over the file it came from. The grids a puzzle converts to are engine.info's grids[].convertsTo; another is unsupported. Refused while solving (invalid_state), and when the converted shapes would hold more than 2^27 cells together (invalid_argument). The open document goes as with document.new.

Params:

| name | type | | description |
|---|---|---|---|
| `grid` | [Grid](#grid) | required | The grid of a puzzle, fixed for its life. hexagonal (hexagonal prisms in rows) and cairo (prisms on the Cairo pentagonal tiling) are this program's own (file type numbers 7 and 8): assembled and taken apart, with movement checks derived from their cells (decision 0025). |

Result: [Snapshot](#snapshot)

Errors: `unsupported`, `invalid_argument`, `invalid_state`

### `document.save`

Saves (gzip, as the original) to the path given, or to the document's path; the document is clean afterwards, but while a solve the file is behind runs. Never pauses, stops or waits for a solve: each problem whose solve runs is written from its save copy, taken as the run goes on, and `solving` says how (SavedSolve: a sliding search as of its last finished move, which then saves itself in its folder at the end of the move under way; an assembly solve as at its last pause or save point; a stacking problem as before its run; or the problem as before Solve). An assembly solve is saved as it stands by a brief save point first: solve.savePoint while progress.savePointMs is under 3 minutes, document.save once the run says atSavePoint (kind now), then solve.continue. Refused (invalid_state) while solutions are taken apart afterwards (solution.analyse), the tray's placements are tried or its other tilts. The problems' games are the live ones (document.setPlayState), which are the file's from then on (playUnsaved false). `revision` is the revision the caller last saw: when it is not of the open document (another was opened since: an open sent while the caller made ready to save), the save would write another puzzle, over that document's own file, and is refused (not_found: the document of that revision is gone); nothing is written. A save clears the first save's question (Snapshot's firstSave).

Params:

| name | type | | description |
|---|---|---|---|
| `path` | string |  |  |
| `revision` | [Revision](#revision) |  | The revision of the document the caller means to save (the app always gives it); none: whatever document is open. |

Result:

| name | type | | description |
|---|---|---|---|
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |
| `path` | string | required |  |
| `solving` | [SavedSolve](#savedsolve)[] | required | Each problem written from its solve's save copy, in list order: those whose solve was running, and those paused at the save point asked for (kind now). Empty when no solve ran. |

Errors: `invalid_state`, `io_error`, `invalid_argument`, `not_found`

### `document.saveBytes`

The file's bytes as plain XML, base64, without marking the document clean, with the problems' live games (document.setPlayState): what document.save would write now, a problem whose solve runs as its save copy has it (never by pausing the run; a sliding search so written saves itself at the end of its move, as after document.save), refused (invalid_state) as document.save is. document.openBytes takes them (or gzip-compressed bytes, as a .xmpuzzle file is).

Params:

(none)

Result:

| name | type | | description |
|---|---|---|---|
| `data` | string | required |  |

Errors: `invalid_state`

### `document.saveRescue`

Writes the rescue copy (the app's crash copy of a document with unsaved changes, as the original's __rescue.xmpuzzle) to the path given: the file's bytes, with the problems' live games (document.setPlayState), gzip-compressed at the fastest level (not a save's level 9, so the bytes differ from a saved file's), replacing the file only once the new one is whole (a temporary file beside it, synced and renamed over it); the document is not marked clean. document.open with `as` and `dirty` reopens it. `revision` is the revision the caller last saw: when it is not of the open document (another was opened since, or a new engine runs after a crash), the copy would hold another puzzle and is refused (invalid_state). Written while solves run, as saveBytes is: each problem whose solve runs as its save copy has it, never by pausing the run (a sliding search so written saves itself at the end of the move under way, so that its folder holds it at least as far as the copy says); refused (invalid_state) as document.save is. `base` goes with the copy: document.open with it lists the changes as they were.

Params:

| name | type | | description |
|---|---|---|---|
| `path` | string | required | The copy's file (the app's, in its data folder). |
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |

Result:

| name | type | | description |
|---|---|---|---|
| `revision` | [Revision](#revision) | required | The revision the copy holds. |
| `base` | string | required | What document.changes compares the document with (the file as opened or last saved), as this copy needs it: text for document.open's or openBytes's `base` when the copy is reopened, to keep as it is beside the copy and read nothing of. At most 1 MiB; empty when the changes are not known in detail (a copy reopened without its base) or it would be longer. |
| `firstSave` | [FirstSave](#firstsave) or null | required | The question the document's first save still asks (Snapshot's firstSave), for the copy's record: document.open's `firstSave` gives it back when the copy is reopened without a `base` (none known, or past its longest), which carries it otherwise. |

Errors: `invalid_state`, `io_error`

### `document.get`

The document's lists and state.

Params:

(none)

Result: [Snapshot](#snapshot)

### `document.changes`

How the document differs from its saved state (the file as opened or last saved, or what it began as: `origin`), worked out when asked by comparing the two, never from a log of the edits: an edit undone lists nothing. Each entry is one part and kind ("Problem “Board 1”": "1 solution found (212 moves)"; the solutions a merge still done brought "merged from Bob.xmpuzzle", under one line for that file, "Merged from “Bob.xmpuzzle”": "41 solutions in 2 problems"), the lost ones first (what Don't Save throws away: solutions found, a solve's results, a search no saved file carries on, a game played by hand), then the removed ones (what Save takes out of the file), the edits and the minor ones; at most `limit` (default 100), `more` telling how many were left out and `moreLost` how many of those are lost. A paused sliding or stacking search is told with what it has saved in the settings' folders (slideFolder, panexFolder), which are read, never written. A query: no revision, no document.changed. Allowed while solving: a run's solutions are counted as they come, without a revision, and its problem told as running. `revision` is the document's when the answer was worked out: an answer is of that revision and of the games sent before it (document.setPlayState).

Params:

| name | type | | description |
|---|---|---|---|
| `limit` | integer |  | The most entries to answer (default 100); 0 for the counts alone. |

Result: [UnsavedChanges](#unsavedchanges)

### `document.playStates`

The problems' live games (the Play tab's, as the file had them or the page last sent them: document.setPlayState), in the problems' order; problems without one are left out. `saved`: the game is the one the file has. Allowed while solving.

Params:

(none)

Result:

| name | type | | description |
|---|---|---|---|
| `play` | [PlayState](#playstate)[] | required |  |

### `document.setPlayState`

Sets a problem's live game, the Play tab's game as it is played (decision 0039), or none (null): the page sends the whole game after its changes, and the engine keeps the latest copy beside the document, as text it never reads, to write into every file it writes (document.save, saveBytes, saveRescue). No edit: no undo step, no revision, no document.changed, `dirty` unchanged; `unsaved` is the snapshot's `playUnsaved` after it. Allowed while solving (the files are written only when no run is active). `revision` is the revision the caller last saw: when it is not of the open document (another was opened since, or a new engine runs after a crash), the game is of another puzzle and is refused (invalid_state). The text's CR LF and lone CR are kept as LF, as the file gives them back, so the game saved and read again is the same. A text with control characters other than tab and line breaks, one over 16 MiB, or `at` above `moves` is refused (invalid_argument).

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |
| `game` | [PlayGame](#playgame) or null | required |  |

Result:

| name | type | | description |
|---|---|---|---|
| `unsaved` | boolean | required | A live game differs from the file's (Snapshot.playUnsaved) after the call. |

Errors: `not_found`, `invalid_argument`, `invalid_state`

### `document.setNotes`

The puzzle's comment. Allowed while solving. Control characters other than tab, newline and carriage return are refused (the file is XML 1.0); a name (shape.rename, problem.rename) refuses line breaks as well, since an attribute would give them back as spaces.

Params:

| name | type | | description |
|---|---|---|---|
| `text` | string | required |  |

Result: [Changed](#changed)

Errors: `invalid_argument`

### `edit.undo`

Undoes the last step. Refused while solving or inside edit.begin / edit.end.

Params:

(none)

Result: [Changed](#changed)

Errors: `invalid_state`

### `edit.redo`

Redoes the last undone step.

Params:

(none)

Result: [Changed](#changed)

Errors: `invalid_state`

### `edit.history`

The labels of the undo and redo steps.

Params:

(none)

Result:

| name | type | | description |
|---|---|---|---|
| `undo` | string[] | required | Oldest first; the last is undone next. |
| `redo` | string[] | required | The first is redone next. |

### `edit.begin`

Groups the following calls into one undo step (a drag across cells); groups do not nest.

Params:

| name | type | | description |
|---|---|---|---|
| `label` | string |  |  |

Result: [Empty](#empty)

Errors: `invalid_state`

### `edit.end`

Ends the group; an empty group leaves no step.

Params:

(none)

Result: [Changed](#changed)

Errors: `invalid_state`

### event `document.changed`

The document changed: after a call that changed it, and when a solve run ended or an analysis was applied. Empty id lists mean the lists themselves changed (or anything of that kind).

| name | type | | description |
|---|---|---|---|
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |
| `what` | [ChangeKind](#changekind)[] | required |  |
| `shapes` | [ShapeId](#shapeid)[] | required |  |
| `problems` | [ProblemId](#problemid)[] | required |  |
| `notice` | string |  | What the change did beyond what was asked, to tell the user: a sliding piece whose new shape lost its starts and goals. For a group (edit.begin, edit.end) told with edit.end's change, beside its dropped, never with the changes of the commands inside it (several, a line each). Only when there is something to tell. |
| `dropped` | [DroppedResults](#droppedresults)[] |  | The results an edit of shapes threw away (an edit of a shape's cells, size or turn, a disc's size, a shape or a color deleted, the tray changed): each problem that lost saved solutions or an unfinished solve, once. Told when the undo step is whole: with the change of a command outside a group, and for a group (edit.begin, edit.end) summed with edit.end's change, never with the changes of the commands inside it; never with an undo or a redo. Undo gives them back. Only when there is something to tell. |

## Shapes and cells

The shapes of the puzzle, their cells, the tool tabs' operations, the status window, the 3D drawing mesh and the grid editor's layer drawing. Editing shapes is refused while a solve runs (invalid_state, decision 0011); an edit of a shape removes the solutions of the problems that use it.

### `shape.list`

The shapes in list order.

Params:

(none)

Result:

| name | type | | description |
|---|---|---|---|
| `shapes` | [ShapeSummary](#shapesummary)[] | required |  |

### `shape.get`

A shape with its non-empty cells (of one layer, when asked).

Params:

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `layer` | integer |  | Only the cells with this z (the grid editor's XY plane; the cube editor's XZ and YZ planes are the client's: filter the cells by y or x). |

Result:

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeSummary](#shapesummary) | required |  |
| `cells` | object[] | required |  |

`cells`:

| name | type | | description |
|---|---|---|---|
| `cells.at` | [Cell](#cell) | required | A cell [x, y, z] in the grid's own coordinates. |
| `cells.state` | [CellState](#cellstate) | required |  |
| `cells.color` | [ColorId](#colorid) |  | Absent: the shape's own color. |

Errors: `not_found`

### `shape.create`

Adds an empty shape at the end: of a size in cells, or of the grid's default size. On a stacking puzzle a disc of size 1 (the original's New), and no size may be given (invalid_argument).

Params:

| name | type | | description |
|---|---|---|---|
| `size` | [Size](#size) |  | A size [x, y, z]. |

Result: Made

Errors: `invalid_argument`, `invalid_state`

### `shape.duplicate`

Adds a copy of a shape at the end.

Params:

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |

Result: Made

Errors: `not_found`, `invalid_state`, `invalid_argument`

### `shape.delete`

Removes a shape; the problems drop it.

Params:

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_state`, `invalid_argument`

### `shape.move`

Moves a shape to a place in the list; labels renumber. On a sliding puzzle the boards stay above the pieces (a move across them is refused, invalid_argument), the boards are numbered by place again, and the starts and goals follow; a stamped piece moved past the 255th place (a mark is a byte) loses them, told in document.changed.notice.

Params:

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `toIndex` | integer | required |  |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`

### `shape.rename`

The shape's name (empty for none). On a sliding puzzle a start/goal shape's name is the user's part (its board number stays; the name 'Board n' it shows without one, or its problem's 'Board n - Start / Goal', leaves it empty), its problem is named after it, and a piece's name may not begin with "sg:" or "__sggoal:" (invalid_argument).

Params:

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `name` | string | required |  |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`

### `shape.setWeight`

The weight: heavier shapes stay in place when taken apart.

Params:

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `weight` | integer | required |  |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_state`

### `shape.setColor`

The shape's own color, or null for the default one.

Params:

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `rgb` | [Rgb](#rgb) or null | required |  |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_state`

### `shape.setImage`

Lays a picture over the shape's bounding box, upright, on a sliding puzzle (decision 0038): on a piece, or on a board (a start/goal shape), whose floor shows it under the pieces; new image bytes (a PNG or JPEG, at most 8192 pixels a side) or one the puzzle has, by its number. The picture then turns, flips and moves with the cells; it takes the place of the ones the shape had. Refused (invalid_argument) on other grids, for a shape without cells, bytes that are not such a picture, or a part that misses it.

Params:

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `data` | string |  | The image file, base64. Give this or 'image'. |
| `image` | integer |  | A picture the puzzle has (ShapeImage.image). Give this or 'data'. |
| `fit` | [ImageFit](#imagefit) | required | How a picture was fitted to the shape when it was applied: cut to the rectangle's proportions, squashed to it, or sized and placed by hand (src is then whatever part the user chose). |
| `src` | [PixelRect](#pixelrect) | required | The part of the picture shown, in its pixels. |
| `border` | boolean |  | The picture of the tray's border (decision 0046) instead of the shape's own: laid over the whole tray and shown on its border. A board only (invalid_argument otherwise). Default false. |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`

### `shape.setImages`

Lays a stack of pictures over the shape's bounding box (decision 0047), the bottom one first, in place of the ones it has: one undo step, none when nothing differs; an empty list takes them off. Each is as for shape.setImage; all share the box, and turn, flip and move with the cells together. Refused (invalid_argument) as shape.setImage is, and for more than 16 pictures.

Params:

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `layers` | [ImageLayer](#imagelayer)[] | required | The pictures, the bottom one first. |
| `border` | boolean |  | The pictures of the tray's border (decision 0046) instead of the shape's own. A board only. Default false. |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`

### `shape.clearImage`

Takes the shape's pictures off, or with 'border' the pictures of its tray's border (nothing changes when it has none).

Params:

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `border` | boolean |  | The border's picture instead of the shape's own. Default false. |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_state`

### `shape.setBorder`

Changes the border of a sliding puzzle's board (decision 0046): whether its tray shows one, its corners, its material, its thickness, its color and its title. Only the fields given change; one undo step. Refused (invalid_argument) for a shape that is no sliding puzzle's board.

Params:

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `enabled` | boolean |  |  |
| `corners` | [BorderCorners](#bordercorners) |  | The outer corners of a tray's border: rounded, or square. |
| `material` | [BorderMaterial](#bordermaterial) |  | The surface of a tray's border: plain, a fine grain, or wood grain (light brown unless the border has a color or a picture of its own). |
| `thickness` | integer |  | 0 for a thin rim, else the rim's width in voxels. |
| `color` | [Rgb](#rgb) or null |  | The border's own color, or null for none. |
| `titlePlace` | [BorderTitlePlace](#bordertitleplace) |  | Where a tray's title is written on its border: nowhere, along the rim's top edge (the board's far side) or along its bottom edge. |
| `title` | string |  | The tray's title, written on the rim where 'titlePlace' says; one line (a control character becomes a space). Refused (invalid_argument) over 200 bytes of UTF-8. |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`

### `shape.imageData`

A picture of the puzzle: its file, which the client decodes and keeps by its hash (the snapshot carries only the number and hash).

Params:

| name | type | | description |
|---|---|---|---|
| `image` | integer | required |  |

Result:

| name | type | | description |
|---|---|---|---|
| `type` | `"image/png"` \| `"image/jpeg"` | required |  |
| `width` | integer | required |  |
| `height` | integer | required |  |
| `hash` | string | required |  |
| `data` | string | required | The file, base64. |

Errors: `not_found`

### `shape.setCells`

Applies a tool to cells, each with the mirror and span options (the grid editor); cells outside the space or not cells of the grid are left out. Several calls inside edit.begin / edit.end are one undo step. Refused (invalid_argument) on a stacking puzzle, whose shapes are discs (stacking.setDiscSize).

Params:

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `tool` | [CellTool](#celltool) | required | The grid editor's tools; paint changes only the color of non-empty cells. |
| `color` | [ColorId](#colorid) |  | The color put on the cells; absent: none (the shape's own). |
| `mirror` | [Axes](#axes) |  | Mirror or span axes. |
| `span` | [Axes](#axes) |  | Mirror or span axes. |
| `cells` | [Cell](#cell)[] | required |  |

Result: CellsChanged

Errors: `not_found`, `invalid_argument`, `invalid_state`

### `shape.setBox`

The same for every cell of a box, corners included, clamped to the space (the box selection's fill and clear). Refused (invalid_argument) on a stacking puzzle, whose shapes are discs (stacking.setDiscSize).

Params:

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `tool` | [CellTool](#celltool) | required | The grid editor's tools; paint changes only the color of non-empty cells. |
| `color` | [ColorId](#colorid) |  | A constraint color. |
| `mirror` | [Axes](#axes) |  | Mirror or span axes. |
| `span` | [Axes](#axes) |  | Mirror or span axes. |
| `from` | [Cell](#cell) | required | A cell [x, y, z] in the grid's own coordinates. |
| `to` | [Cell](#cell) | required | A cell [x, y, z] in the grid's own coordinates. |

Result: CellsChanged

Errors: `not_found`, `invalid_argument`, `invalid_state`

### `shape.resize`

Sets the size in the editor's units (engine.info's sizeUnit); shrinking drops cells outside. With toAll the other shapes grow by as much (they never shrink). Refused (invalid_argument) on a stacking puzzle, whose shapes are discs (stacking.setDiscSize).

Params:

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `size` | [Size](#size) | required | A size [x, y, z]. |
| `toAll` | boolean |  |  |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`

### `shape.taskSet`

The tool tabs' operations the document's grid offers, in the original's button order. The sliding grid leaves out what would give a shape more layers (the nudges along Z, the turns about X and Y, double, triple, the grid scale), as the original grayed them out.

Params:

(none)

Result:

| name | type | | description |
|---|---|---|---|
| `tasks` | object[] | required |  |

`tasks`:

| name | type | | description |
|---|---|---|---|
| `tasks.task` | [ShapeTask](#shapetask) | required | A button of the tool tabs; what the numbered ones do depends on the grid (shape.taskSet gives each one's group and label). |
| `tasks.group` | `"Flip"` \| `"Nudge"` \| `"Rotate"` \| `"Grid"` \| `"Shape"` \| `"Constrain"` \| `"Tools"` | required |  |
| `tasks.label` | string | required | The original's tooltip. |
| `tasks.toAll` | boolean | required | It can be applied to every shape at once. |

### `shape.task`

A tool tab operation on a shape (and, with toAll and a task that allows it, on every shape): flip, rotate, nudge (refused when cells would leave the grid), prune, center, to origin, minimize, double, triple, fill holes, the surface. Refused (invalid_argument) on a stacking puzzle, whose shapes are discs (stacking.setDiscSize).

Params:

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `task` | [ShapeTask](#shapetask) | required | A button of the tool tabs; what the numbered ones do depends on the grid (shape.taskSet gives each one's group and label). |
| `toAll` | boolean |  |  |

Result:

| name | type | | description |
|---|---|---|---|
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |
| `changed` | boolean | required | The shape changed at all (cells, size or hotspot). |
| `cellsChanged` | integer | required | Cells whose state or color changed (fill holes: the holes filled). |

Errors: `not_found`, `unsupported`, `invalid_argument`, `invalid_state`

### `shape.taskPreview`

The mesh (as shape.mesh, the drawing style) the shape would have after shape.task, worked out on a copy: nothing changes. The client draws it as a ghost over the shape while the pointer is on a tool tab button. The same refusals as shape.task (a nudge out of the grid is invalid_argument), but allowed while solving.

Params:

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `task` | [ShapeTask](#shapetask) | required | A button of the tool tabs; what the numbered ones do depends on the grid (shape.taskSet gives each one's group and label). |

Result: [MeshFrame](#meshframe)

Errors: `not_found`, `unsupported`, `invalid_argument`

### `shape.info`

The status window's row for one shape, with its status line.

Params:

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |

Result: [ShapeInfo](#shapeinfo)

Errors: `not_found`

### `shape.table`

The status window: a row per shape, in list order.

Params:

(none)

Result:

| name | type | | description |
|---|---|---|---|
| `rows` | [ShapeInfo](#shapeinfo)[] | required |  |

### `shape.mesh`

The shape's mesh as the original's 3D view drew it, as a binary frame: in its own orientation, or turned by a transformation of the grid (a Placement's), which is how an assembled solution, a placement of the assembly explorer or a position of the movement explorer is drawn: the mesh of the piece's transformation, at its cell minus the turned shape's hotspot (MeshFrame.hotspot). Allowed while solving.

Params:

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `style` | [MeshStyle](#meshstyle) |  | Default drawing. |
| `transformation` | integer |  | A number of the grid's symmetry table, mirrors included (bricks 0 to 47); absent or 0 is the shape as it is. Beyond the table: invalid_argument. |

Result: [MeshFrame](#meshframe)

Errors: `not_found`, `invalid_argument`

### `grid.geometry`

The grid editor's drawing of one layer of a space of the document's grid (at most 65536 cells a layer): each cell's outline (a circle on the sphere grid) and the cell across each edge. Units: a cube 1 by 1, prism triangles of side 1, spheres 1 apart, rhombic 5 by 5 cells and tetrahedra-octahedra 3 by 3 cells to 1 by 1.

Params:

| name | type | | description |
|---|---|---|---|
| `size` | [Size](#size) | required | A size [x, y, z]. |
| `layer` | integer | required |  |

Result:

| name | type | | description |
|---|---|---|---|
| `width` | number | required |  |
| `height` | number | required |  |
| `cells` | object[] | required |  |

`cells`:

| name | type | | description |
|---|---|---|---|
| `cells.at` | [Cell](#cell) | required | A cell [x, y, z] in the grid's own coordinates. |
| `cells.polygon` | [Point2](#point2)[] |  | Counter-clockwise, y up. |
| `cells.neighbors` | integer[] |  | Per edge (corner i to i + 1): the index in cells of the cell across it, -1 for none. |
| `cells.circle` | object |  |  |

`cells.circle`:

| name | type | | description |
|---|---|---|---|
| `cells.circle.center` | [Point2](#point2) | required | A point [x, y] of a layer drawing, y up. |
| `cells.circle.radius` | number | required |  |

Errors: `invalid_argument`

### `grid.neighbor`

The cell across a side of a cell, in a space of the document's grid (the 3D view's tools that add a cell at a face): the sides are numbered as a MeshFrame's voxelFace (Voxel::getNeighbor, faces). Null when the cell across is outside the space. A cell outside the space or not a cell of the grid, or a side the cell does not have: invalid_argument.

Params:

| name | type | | description |
|---|---|---|---|
| `size` | [Size](#size) | required | A size [x, y, z]. |
| `cell` | [Cell](#cell) | required | A cell [x, y, z] in the grid's own coordinates. |
| `face` | integer | required | The side, a MeshFrame's voxelFace. |

Result:

| name | type | | description |
|---|---|---|---|
| `cell` | [Cell](#cell) or null | required | The cell across the side, or null when it is outside the space. |

Errors: `invalid_argument`

#### ShapeParam

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |

#### Made

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |

#### CellsChanged

| name | type | | description |
|---|---|---|---|
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |
| `changed` | integer | required | Cells changed; 0 leaves no undo step. |

## Colors

The constraint colors: cells carry them, problems have rules about which piece color may sit on which result color.

### `color.list`

The colors in list order.

Params:

(none)

Result:

| name | type | | description |
|---|---|---|---|
| `colors` | [Color](#color)[] | required |  |

### `color.add`

Adds a color (at most 63); every problem allows it on itself.

Params:

| name | type | | description |
|---|---|---|---|
| `rgb` | [Rgb](#rgb) | required | A color, #rrggbb (the engine writes lower case). |

Result:

| name | type | | description |
|---|---|---|---|
| `color` | [ColorId](#colorid) | required | A constraint color. |
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |

Errors: `invalid_argument`, `invalid_state`

### `color.edit`

Changes how a color looks. Allowed while solving.

Params:

| name | type | | description |
|---|---|---|---|
| `color` | [ColorId](#colorid) | required | A constraint color. |
| `rgb` | [Rgb](#rgb) | required | A color, #rrggbb (the engine writes lower case). |

Result: [Changed](#changed)

Errors: `not_found`

### `color.delete`

Removes a color: its cells revert to the shape's own color, the colors after it move up, the problems with shapes using it lose their solutions.

Params:

| name | type | | description |
|---|---|---|---|
| `color` | [ColorId](#colorid) | required | A constraint color. |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`

## Problems

The problems: a result shape, pieces with counts or ranges, groups, color rules. A problem being solved cannot be edited (invalid_state); editing one ends its paused solve, which carries on from its saved position (decision 0011). A sliding problem's result is a start/goal shape (a board) the user chooses (problem.setResult refuses any other shape); the problems on a board keep its stamped pieces as parts (sliding.json), it has no groups (refused), and a piece with a start or goal keeps its count (Part.required). A stacking problem stands on a rod set and holds its discs on the rods at its start and goal (stacking.json; problem.get's stacks): its result, piece counts and groups are refused, the stacking commands set them.

### `problem.list`

The problems in list order.

Params:

(none)

Result:

| name | type | | description |
|---|---|---|---|
| `problems` | [ProblemSummary](#problemsummary)[] | required |  |

### `problem.get`

A problem in full (read under the solve's lock while it runs).

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |

Result: [ProblemDetail](#problemdetail)

Errors: `not_found`

### `problem.create`

Adds a problem; it allows each color on itself. Allowed while solving: the solves go on.

Params:

(none)

Result: Made

Errors: `invalid_argument`

### `problem.duplicate`

Adds a copy of a problem's definition (no name, no solutions), of one being solved too. Allowed while solving: the solves go on.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |

Result: Made

Errors: `not_found`, `invalid_argument`

### `problem.delete`

Removes a problem.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`

### `problem.move`

Moves a problem to a place in the list.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `toIndex` | integer | required |  |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`

### `problem.rename`

The problem's name.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `name` | string | required |  |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`

### `problem.setResult`

Makes a shape the result (it stops being a piece); a different result removes the solutions. On a sliding puzzle the result is a start/goal shape (a board; another shape is refused, invalid_argument), and the pieces stamped on it become parts. Refused (invalid_argument) on a stacking puzzle, whose problems stand on a rod set instead (stacking.setProblemRodSet).

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`

### `problem.clearResult`

Leaves the problem without a result (not in the original); the solutions go. Nothing changes when it has none. Refused (invalid_argument) on a stacking puzzle, as problem.setResult.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`

### `problem.setPieceCount`

The count range of a shape as pieces; max 0 removes it. The solutions stay, the counts become unknown. Refused (invalid_argument) on a stacking puzzle, whose pieces follow its stacks (stacking.json), and for a sliding puzzle's board, which is no piece.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `min` | integer | required |  |
| `max` | integer | required |  |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`

### `problem.addPiece`

One more of a shape (minimum and maximum). Refused (invalid_argument) on a stacking puzzle, whose pieces follow its stacks (stacking.json).

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`

### `problem.removePiece`

One fewer of a shape. Refused (invalid_argument) on a stacking puzzle, whose pieces follow its stacks (stacking.json).

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`

### `problem.setRangeAll`

One count range for every piece (the bulk range; a maximum below the minimum is raised to it). Removes the solutions. Refused (invalid_argument) on a stacking puzzle, whose pieces follow its stacks (stacking.json).

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `min` | integer | required |  |
| `max` | integer | required |  |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`

### `problem.addOneOfEach`

One more of every shape but the result. Refused (invalid_argument) on a stacking puzzle, whose pieces follow its stacks (stacking.json).

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`

### `problem.removeAllPieces`

Removes every piece and the solutions. Refused (invalid_argument) on a stacking puzzle, whose pieces follow its stacks (stacking.json).

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`

### `problem.movePart`

Moves a shape's part one place earlier (-1) or later (+1): the pieces renumber. Refused (invalid_argument) on a stacking puzzle, whose pieces follow its stacks (stacking.json).

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `delta` | `-1` \| `1` | required |  |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`

### `problem.setGroup`

Puts all pieces of a shape in one exclusive group, or none (0). Refused (invalid_argument) on sliding and stacking puzzles, which have no groups.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `group` | integer | required |  |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`

### `problem.setGroupCount`

Puts 'count' pieces of a shape in group 'group' (0 takes them out): the groups editor. Refused (invalid_argument) on sliding and stacking puzzles, which have no groups.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `group` | integer | required |  |
| `count` | integer | required |  |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`

### `problem.deleteGroup`

Removes a group from every shape. Refused (invalid_argument) on sliding and stacking puzzles, which have no groups.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `group` | integer | required |  |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`

### `problem.setColorRule`

Allows or forbids piece color on result color; removes the solutions.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `pieceColor` | [ColorId](#colorid) | required | A constraint color. |
| `resultColor` | [ColorId](#colorid) | required | A constraint color. |
| `allowed` | boolean | required |  |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_state`

### `problem.setColorRules`

Sets every color rule at once: each color on itself, all on all, or none.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `preset` | `"eachOnItself"` \| `"allowAll"` \| `"clear"` | required |  |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_state`

### `problem.fit`

Whether the pieces can fill the result, and the original's status line.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |

Result: [FitStats](#fitstats)

Errors: `not_found`

### `problem.kind`

Brick, sliding or stacking; this version solves all three (supported is always true, kept for clients that read it).

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |

Result:

| name | type | | description |
|---|---|---|---|
| `kind` | `"brick"` \| `"sliding"` \| `"stacking"` | required |  |
| `supported` | boolean | required |  |

Errors: `not_found`

### `problem.setSolverSettings`

Stores the Solver tab's settings with the problem (saved in the file; the original's cb_SolverOptions). Replaces them all. Not while the problem is being solved.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `settings` | [SolverSettings](#solversettings) | required |  |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_state`

#### ProblemParam

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |

#### ProblemShape

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |

#### Made

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |

## Sliding puzzles

A sliding puzzle's start/goal shapes and the starts and goals stamped on them (decision 0014; the original's Start/Goal tab). A start/goal shape is a tray: its empty cells are walls, its variable cells corridors a piece may cross but not stop on (both edited with shape.setCells); each piece may have a start and a goal on it for each copy the problem has, the whole piece at a time; any copy may end on any of its goals, and the copies without a start start anywhere, those without a goal end anywhere. Trays and pieces may be more than one layer deep: a stamp marks every cell of its piece, and on a tray of several layers a piece may also move up and down as it slides when the solve allows it (SlidingOptions.verticalMoves). The start/goal shapes (boards, labeled B1, B2, ...) stay above the pieces in the list and are numbered 1, 2, ... by place, renumbered when one is deleted or moved. The problems are the user's (problem.create), each with a board chosen as its result (problem.setResult; the original gave each board a problem of its own); several may share a board, each with starts and goals of its own (they are the problem's, not the board's: the sliding.* calls take the problem, and without one mean the board's first; a board no problem uses has none, and the calls that change them are refused, invalid_argument). An edit of a board (shape.setCells, shape.resize, shape.task) takes the starts and goals of its problems along with its cells: one whose cells are all still floor stays, where they now are, one that lost a cell is removed whole, with a notice; a problem given another board (problem.setResult) keeps those that fit it at the same cells. A problem on a board keeps the pieces it has stamped as parts and its color locks follow them; no board is a piece of any problem; the shape commands keep the stamps in step (shape.delete, shape.move, shape.duplicate, shape.rename, and an edit that changes a piece's shape takes its stamps off). A problem with a start for every piece can also be played by hand (decision 0039): sliding.playStart, sliding.playReach and sliding.playReplay answer what a position allows by the search's rules and keep no game, and sliding.setLayout makes a position the problem's starts or goals. Refused (unsupported) on other grids.

### `sliding.addStartGoal`

Adds a start/goal shape (the original's New Start/Goal) of 'size' cells (default 6 by 6 by 1, the original took the selected shape's; a size [x, y] is one layer), all floor, numbered after the others. No problem is made for it: a problem chooses it as its result (problem.setResult).

Params:

| name | type | | description |
|---|---|---|---|
| `size` | TraySize |  | A size [x, y, z] in cells; [x, y] is one layer. |

Result:

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |

Errors: `unsupported`, `invalid_argument`, `invalid_state`

### `sliding.place`

The start/goal editor's click: the whole of a piece as its start (goal false) or its goal, placed from a click on cell 'at' (y rises upwards, as in the grid editor): the piece's slice on that layer with its top-left cell there, at the lowest height that puts a layer of the piece on that layer and fits (on a tray of one layer, the piece's top-left cell there). A piece the problem has one copy of moves there if it was elsewhere; one of several copies is one more copy's start or goal, beside the others, refused once every copy has one; a copy that is exactly there already is taken off. Refused (invalid_argument) with the reason when it does not fit: off the floor, on another piece's or another copy's start or goal, a goal on a corridor, every copy placed. The problem loses what it had found. One undo step.

Params:

| name | type | | description |
|---|---|---|---|
| `tray` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `piece` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `at` | TrayCell | required | A cell [x, y, z] of a start/goal shape, y up; [x, y] is on its first layer (z = 0). |
| `goal` | boolean | required |  |
| `problem` | [ProblemId](#problemid) |  | The problem shown, whose result must be this board (refused otherwise, invalid_argument): the starts and goals are its own, its counts the copies. Without it, the board's first problem. |

Result:

| name | type | | description |
|---|---|---|---|
| `placed` | boolean | required | The piece is there now (false: it was there and was taken off). |
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |

Errors: `not_found`, `unsupported`, `invalid_argument`, `invalid_state`

### `sliding.clearAt`

Takes off a problem's start or goal of the copy that covers a cell (the editor's right click), not the piece's other copies. One undo step; nothing when none covers it.

Params:

| name | type | | description |
|---|---|---|---|
| `tray` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `at` | TrayCell | required | A cell [x, y, z] of a start/goal shape, y up; [x, y] is on its first layer (z = 0). |
| `goal` | boolean | required |  |
| `problem` | [ProblemId](#problemid) |  | The problem whose starts and goals these are, whose result must be this board (refused otherwise, invalid_argument). Without it, the board's first problem. |

Result:

| name | type | | description |
|---|---|---|---|
| `cleared` | boolean | required |  |
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |

Errors: `not_found`, `unsupported`, `invalid_argument`, `invalid_state`

### `sliding.clone`

Copies every start a problem has on its start/goal shape onto its goals (toGoal true), or every goal onto its starts, replacing what that side had (the Puzzle workspace's Clone start to goal and Clone goal to start). Refused (invalid_argument) with the reason when a start is on a variable cell (a goal cannot be on one). The problem loses what it had found. One undo step.

Params:

| name | type | | description |
|---|---|---|---|
| `tray` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `toGoal` | boolean | required |  |
| `problem` | [ProblemId](#problemid) |  | The problem whose starts and goals these are, whose result must be this board (refused otherwise, invalid_argument). Without it, the board's first problem. |

Result:

| name | type | | description |
|---|---|---|---|
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |

Errors: `not_found`, `unsupported`, `invalid_argument`, `invalid_state`

### `sliding.clear`

Takes every start (goal false) or every goal a problem has off its start/goal shape (the Puzzle workspace's Clear Start position board and Clear Goal position board); cleared is false, and nothing changes, when that side had none. The problem loses what it had found. One undo step.

Params:

| name | type | | description |
|---|---|---|---|
| `tray` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `goal` | boolean | required |  |
| `problem` | [ProblemId](#problemid) |  | The problem whose starts and goals these are, whose result must be this board (refused otherwise, invalid_argument). Without it, the board's first problem. |

Result:

| name | type | | description |
|---|---|---|---|
| `cleared` | boolean | required |  |
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |

Errors: `not_found`, `unsupported`, `invalid_argument`, `invalid_state`

### `sliding.tray`

What a start/goal shape holds for a problem: its number and name, each cell's start and goal (the piece stamped there, cells indexed x + X*(y + Y*z)), each copy placed with its cells, whether it can be solved (the validity bar: null, or why not: starts or goals that are not whole pieces, more of them than the problem has copies, or no piece with every copy at a start and at a goal), the stamps larger than their pieces' copies (null, or the message), and its floor cells.

Params:

| name | type | | description |
|---|---|---|---|
| `tray` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `problem` | [ProblemId](#problemid) |  | The problem shown, whose result must be this board (refused otherwise, invalid_argument): the starts and goals are its own, its counts the copies. Without it, the board's first problem. |

Result:

| name | type | | description |
|---|---|---|---|
| `number` | integer | required |  |
| `name` | string | required | The user's part of its name; the board shows it, or 'Board n' while it is empty. |
| `size` | [Size](#size) | required | A size [x, y, z]. |
| `starts` | [ShapeId](#shapeid) or null[] | required |  |
| `goals` | [ShapeId](#shapeid) or null[] | required |  |
| `error` | string or null | required |  |
| `overflow` | string or null | required |  |
| `floor` | integer | required |  |
| `placed` | object[] | required | Each copy of a piece placed, at a start (goal false) or a goal, its cells sorted lowest layer first, top row first, left to right; marks that are not whole pieces come as one entry. |

`placed`:

| name | type | | description |
|---|---|---|---|
| `placed.piece` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `placed.goal` | boolean | required |  |
| `placed.cells` | [Cell](#cell)[] | required |  |

Errors: `not_found`, `unsupported`, `invalid_argument`

### `sliding.preview`

Where sliding.place would put a piece: the cells, every layer (when no height fits, the lowest that puts a layer of the piece on the layer of 'at'; none when no layer of the piece can be there), whether it fits (and the original's reason when not), and whether a copy is exactly there already (then the click takes it off). Changes nothing.

Params:

| name | type | | description |
|---|---|---|---|
| `tray` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `piece` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `at` | TrayCell | required | A cell [x, y, z] of a start/goal shape, y up; [x, y] is on its first layer (z = 0). |
| `goal` | boolean | required |  |
| `problem` | [ProblemId](#problemid) |  | The problem shown, whose result must be this board (refused otherwise, invalid_argument): the starts and goals are its own, its counts the copies. Without it, the board's first problem. |

Result:

| name | type | | description |
|---|---|---|---|
| `cells` | [Cell](#cell)[] | required |  |
| `fits` | boolean | required |  |
| `why` | string or null | required |  |
| `there` | boolean | required |  |

Errors: `not_found`, `unsupported`, `invalid_argument`

### `sliding.gridAdvice`

Whether optimized paths would narrow a sliding problem's search (decision 0029), from its board and the starts and goals stamped: the largest grid that divides the board's floor, whose cells some piece (a block) measures a multiple of and on whose lines every such piece starts and fills its goals, and that leaves fewer stops; with it, every piece stops only where pieces of its cells start or fill a goal, or where it fits in a block's hole. The Solver asks before a solve whether to use it (SlidingOptions.optimizedPaths), and whether the board has the relaxed puzzle (relaxed). Changes nothing.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |

Result:

| name | type | | description |
|---|---|---|---|
| `grid` | integer | required | Cells a side; 0 when the board fits no such grid (or the problem has no board or no starts), and optimized paths would search every stop. |
| `stops` | integer | required | The places the problem's pieces can stop on the empty board, summed over the pieces (each copy counted); 0 without a grid. |
| `gridStops` | integer | required | Those the grid leaves (fewer than stops); 0 without a grid. |
| `relaxed` | boolean | required | True when the board has the relaxed puzzle (SlidingOptions.relaxed: the search type Relaxed) for a search with nestedSlides alone (not partialNested, the other options at their defaults) on that grid, worked out from the layout the problem's starts give, nothing searched; the Solver offers the type and its box only then. False without a grid, and where relaxedWhy says why not. |
| `relaxedWhy` | string or null | required | With a grid and relaxed false, why the board has no relaxed puzzle, in the engine's words (no whole start layout, no cell model, stops in a cell that are not one move apart, a goal of more than one arrangement and the like); null otherwise. |

Errors: `not_found`, `unsupported`

### `sliding.resumeAdvice`

Whether solve.continue with these options would carry a paused sliding solve's saved search on from the start alone where solve.start would search from the start and from the goal until the two meet (decision 0033), which is far faster: a search with nested slides and optimized paths that a version before the two ends saved. Such a search is carried on as it was begun, so the Solver asks before Continue whether to solve again from the start instead. And which mode the saved search was made in (savedAs), so that Continue carries it on in that mode, or offers to carry one of Efficiency mode off on in it; and what that would make of it (carryOn: the relaxed puzzle's search where the board has one), with the levels it takes and the room it needs (carry), so that the Solver can say so before it asks. And where these options name none of the paused search, the one found under other options (found: its type, storage, depth, disk and folders, and the options that differ), so that the Solver can offer to carry it on as it was made rather than show solve.continue's refusal. Changes nothing: the saved searches' states are read and their files looked at.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `options` | [SolveOptions](#solveoptions) |  |  |

Result:

| name | type | | description |
|---|---|---|---|
| `fromStartAlone` | boolean | required | True when a start the paused solve keeps for its next run has a search saved in slideFolder that goes on from the start alone, and a new search of it would go from both ends. False otherwise: nothing paused or saved, a search saved from both ends, a problem that is searched from the start alone anyway (a piece that may end anywhere, partly nested pieces), other options (no nested slides, no grid), with SlidingOptions.efficiency and windowFromSaved (such a search is refused, not carried on), and while the problem's run is active. |
| `savedAs` | `"none"` \| `"full"` \| `"efficiency"` \| `"window"` \| `"cut"` | required | How the saved searches of the paused solve's starts are kept, the options' storage tried each way: with a window of levels as these options keep it (SlidingOptions.newestOnly; where they keep every level, as Efficiency mode, efficiency, kept it), then keeping every level (newestOnly and efficiency off; with relaxed, of the relaxed puzzle, then of the board's own). efficiency, a search with the window these options name, begun so or made by a switch (Continue carries it on with them); window, one with that window named without the relaxed puzzle: carried on in Efficiency mode from a saved search with it off before such a search was carried on as the relaxed puzzle's (Continue carries it on with efficiency and windowFromSaved), or the board's own search with newest moves only where these options ask for relaxed (Continue carries it on as it is with windowFromSaved, or as the relaxed puzzle's with relaxedFromWindow); full, one with Efficiency mode off (Continue carries it on so, or with efficiency and windowFromSaved in Efficiency mode); cut, one with Efficiency mode off cut by Free Disk and Continue (SlidingOptions.freeDisk), told so where any start's search is: it names only the levels the switch takes, so Continue carries it on only with efficiency and windowFromSaved (the switch made from it, freeDisk or not), and with Efficiency mode off is refused; none, nothing saved under these names, nothing paused, and while the problem's run is active. Where no window applies (no nested slides; efficiency without a grid) full, cut or none. |
| `fullSaved` | boolean | required | True when a start the paused solve keeps for its next run has a search saved that keeps every level, under the name these options give it keeping every level (SlidingOptions.newestOnly, efficiency, windowFromSaved and relaxedFromWindow off, whatever they say; with relaxed, as it is or off): what solve.continue with those options carries on, beside whatever else is saved (savedAs full, or efficiency where a search of the mode was refused at its meeting with that saved search kept beside it: the solve's note says so). False otherwise: nothing paused or saved so, the saved search deleted (by the search made from it in Efficiency mode, or from the cache), and while the problem's run is active. |
| `carryOn` | `"none"` \| `"relaxed"` \| `"ranked"` \| `"linked"` | required | What solve.continue with the switch to newest moves only these options ask for (SlidingOptions.newestOnly, with relaxed or not, and windowFromSaved on whatever it says; where they keep every level, Efficiency mode's switch: efficiency on) would make of the paused solve's saved search that keeps every level (savedAs full), or with relaxedFromWindow of its search with a window as the relaxed puzzle's (savedAs window), worked out with the switch's own plan and room check, nothing written: relaxed, the relaxed puzzle's search carried on from it (each end's newest levels written again in the relaxed puzzle's keys, the moves counted on from its depth: SolveProgress.slideCarriedFrom; docs/SLIDE-RELAXED-SWITCH-PLAN.md); ranked, the board's own search with a window in ranked keys (the window's levels written again in them: a board with ranked keys and no relaxed puzzle, its search saved in other keys by an earlier version); linked, the board's own search with a window whose levels are hard links to the saved search's files (no disk taken; copies where the volume has no links: such a board's search saved in ranked keys, as a solve with nested slides on a grid saves it there); none, nothing that would be made: nothing paused or saved, a search with the window saved already (carried on as it is), no window applying (no nested slides), a saved search the switch would refuse (not from both ends, a level missing, for relaxedFromWindow a board of 3 or more empty cells: carryWhy), and while the problem's run is active. |
| `carry` | object or null | required | With carryOn other than none: the saved search's depths and what the switch takes of it. from: how many moves deep its start end and goal end are (the move carried on from is their sum); levels: the level files it takes (each end's newest; for relaxed the window's and, below them, the wall's: wallLevels of them, looked up by the first level made at each end and then deleted); bytes: what they take as they are, read and written again (for linked, linked); room: the disk the switch takes at its most while it writes them again (the files written, and the runs of the one under way; of a saved search in ranked keys, which is written in one pass with no runs, bytes itself), roomFree: the disk the search may use in the engine's slideFolder (slideDiskGB and slideDiskPercent, the smaller counting, or the automatic share; held to leave slideMinFreeGB free there), both 0 for linked; roomWhy: why the switch would be refused for room, in its own words, which name the limit that holds it (null when it has room: the switch then writes room bytes at most and nothing of the saved search). What an earlier switch that was cut short left behind counts as free: the switch removes it first. The saved search is kept through the switch and deleted by the search made from it once each end of that search has made its first level, or, where its ends meet before that, once the path through their meeting is joined (SolveProgress.slideFreed; SlidingOptions.windowFromSaved says when exactly): the disk it takes is free for the search from then on. freeDisk: what Free Disk and Continue (SlidingOptions.freeDisk) would do before this switch, by the switch's own room check, whatever the options say of freeDisk: where the disk has no room for the switch beside the saved search, whether it has once the cut has freed what the switch never reads (null for the later relaxed switch, which cuts nothing: its room is room and roomWhy). window: the window of levels the saved search keeps, 0 for one that keeps every level, its window (3) for the later relaxed switch (relaxedFromWindow). Null with carryOn none. |
| `carryWhy` | string or null | required | With carryOn none, why the switch would be refused, in its own words, where a start has a saved search it refuses: above all with relaxedFromWindow, a search with a window on a board of 3 or more empty cells (it is kept as it is: carried on as it is, or Abort, then Solve with relaxed), or a saved search the switch cannot read. Null otherwise: a switch that would be made, nothing to switch. |
| `found` | object or null | required | With savedAs none, the paused solve's saved search that these options do not name, found under the options the Solver's boxes set that name a search (nestedSlides, partialNested, verticalMoves, anyOrientation, mirroredOrientations, optimizedPaths, relaxed): of a solve paused in memory, its last run's first; then, and for a solve a file left solving, the sets of those the boxes can make nearest these options (one box changed first, then two and so on, the earlier box first in that order), each counting only where what is saved under it is of the type it names. options: those boxes as the saved search was made with them (the rest of the options given, its storage, is what Continue sends with them; resumeAdvice with these options set says savedAs storage); type: what it searches (full, every stop; optimized, the grid's stops of the board's own puzzle; relaxed, the relaxed puzzle on them); storage: savedAs of those options (never none); depth: how many moves deep the saved search found is (the deepest of its starts' searches), its two ends together; bytes and folders: what that search alone takes and where, not the problem's other saved searches (such as the one a relaxed switch keeps until the search made from it has made its first move at each end): its starts' own folders in slideFolder, then those in offload folders their states name, a level two of them share counted once (the saved summary the list of changes tells for all of the problem's, document.changes, of these folders alone); differ: the labels of the boxes that differ between these options and the found ones, in that order, as solve.continue's refusal names them (nested slides, partially nested slides, vertical moves, any orientation for unplaced pieces, mirrored orientations, optimized paths, the relaxed puzzle). solve.continue with these options is refused (invalid_argument) where this is set, for a solve paused in memory and, since this was added, for one a file left solving (no run of it paused in memory), which before searched from the first move beside the saved search and threw it away once through. Null with savedAs other than none, with nothing paused or saved, where no set of the boxes names what is saved (a search named by an A/B switch of the command line: solve.continue's refusal of a solve paused in memory still names it), and while the problem's run is active. |
| `halfBuilt` | object or null | required | The half-built move of the saved search that solve.continue with these options carries on (savedAs other than none: the first of its starts' folders that has one): what a pause kept of the move it cut short, which Continue goes on from rather than making the move again (sliding.halfBuilt's fields, its folder among them). A switch at Continue (carryOn, Free Disk and Continue) drops it and makes the move again, as sliding.dropHalfBuilt does. workMs: the time held in what is kept: the problem's runs' work on that move that this work holds, the pause's save left out (a run's work that its pause did not keep, or that was dropped since, is not in it; the move's whole time is added to it once it is made); null where the problem does not keep it, as a file saved by an earlier version. room: where the problem's last run stopped for the disk as it took the search up, before that move went on from what was kept (solve.status's slideDiskStop then: the folder and every file left as they were found), the move's room as the disk and the disk settings are now: fits, it goes on from what was kept; byLimit, held by the disk the search may take (slideDiskGB, slideDiskPercent: its levels take more than that without what is kept, so dropping it does not help); dropMakesRoom, it has not the room, but made again from its start, what is kept dropped, in the most passes it may be made in (SlidingOptions.parts, else up to 8 where parts are left to the disk), it has (never with parts asked for that are those it was cut in, nor byLimit); needBytes and freeBytes: what the rest of the move needs (with the free space, the reserve and what memory holds besides) and the room there is, as slideDiskStop has them. Null where no such stop came: nothing reckoned yet, and solve.continue reckons it before the move goes on, stopping for the disk where it does not fit. Null with nothing kept, savedAs none, and while the problem's run is active. |

Errors: `not_found`, `unsupported`, `invalid_argument`

### `sliding.halfBuilt`

The half-built move of the saved search in a folder of slideFolder (a folder solve.searchFolders names, or any search's folder there, as View ▸ Manage Cache and Autosave Files lists them): what a pause kept of the move it cut short beside the saved state (partial.bin and the runs and parts it names), which solve.continue goes on from rather than making the move again, as a run would take it up (of the state beside it, every file it names there; what a run would drop is not told). The engine reads the folder for the app, which never reads partial.bin itself. Changes nothing.

Params:

| name | type | | description |
|---|---|---|---|
| `folder` | string | required | A saved search's folder right in the engine's slideFolder (slide-…), its full path, as solve.searchFolders gives it; another is refused (invalid_argument). |

Result:

| name | type | | description |
|---|---|---|---|
| `halfBuilt` | HalfBuilt or null | required | Null where nothing is kept there. |

Errors: `invalid_argument`

### `sliding.dropHalfBuilt`

Drops the half-built move of the saved search in a folder of slideFolder (sliding.halfBuilt): partial.bin, then the runs and parts it names that the state does not. The saved search stays as it is, and solve.continue makes the move again from its start. For a paused solve of the open document and for a search only in the cache folder alike. Refused (invalid_state, pause first) while a solve of the search's problem runs: in this engine, whether or not that solve holds the problem's lock; in another, by that lock (decision 0035), which the call takes while it drops. Where the lock cannot be taken (a file system without locks, a lock file that cannot be made), refused with io_error, nothing changed: a solve elsewhere may be running there. Nothing kept there: dropped false, nothing changed. Once dropped, sliding.resumeAdvice's halfBuilt is null and the next run's slideMove.kept counts none of the dropped work's time (the move's whole time is still added to it once it is made).

Params:

| name | type | | description |
|---|---|---|---|
| `folder` | string | required | A saved search's folder right in the engine's slideFolder (slide-…), its full path, as solve.searchFolders gives it; another is refused (invalid_argument). |

Result:

| name | type | | description |
|---|---|---|---|
| `dropped` | boolean | required | A half-built move was there and is gone. |
| `freedBytes` | integer | required | What it freed on the disk (its bytes, as sliding.halfBuilt told them); 0 when nothing was dropped. |

Errors: `invalid_argument`, `invalid_state`, `io_error`

### `sliding.playStart`

How a game of a problem played by hand starts (decision 0039): its board, its pieces where its starts put them, and its goals. The pieces are in the order a solve numbers them (the problem's parts in order, copy by copy; the copies of a piece in the order sliding.tray lists their starts), and the play calls name a piece by its place in this list. A piece is placed by the lowest corner of its cells on the board (the least x, y and z of a cell it fills), which does not change when the piece is redrawn in its grid or a solve moves its hotspot; a position is such a cell for each piece. A problem that cannot be played is no error of the call: 'error' says why (its result is no board, it has no pieces, a start is not a whole piece, a piece has starts for fewer or more than its copies) and there are no pieces. Changes nothing.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |

Result:

| name | type | | description |
|---|---|---|---|
| `error` | string or null | required | Why the problem cannot be played; null when it can. |
| `board` | object or null | required | The problem's board (its result, a start/goal shape); null when its result is none. |
| `pieces` | object[] | required |  |
| `goals` | object[] | required | Each goal stamped, a whole piece, with its board cells (goals that are not whole pieces are left out). |
| `hasGoal` | boolean | required | The problem has goals; without any, no position is solved. |
| `solved` | boolean | required | The start is the goal already. |

`pieces`:

| name | type | | description |
|---|---|---|---|
| `pieces.piece` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `pieces.at` | [Cell](#cell) | required | Where it starts: the lowest corner of its cells. |
| `pieces.cells` | [Cell](#cell)[] | required | The cells it fills, from that corner (none negative). |
| `pieces.origin` | [Cell](#cell) | required | That corner in the shape's own grid: a cell [x, y, z] of 'cells' is the shape's cell origin + [x, y, z]. It places the shape's picture (ShapeImage.box, in the grid's cells) on the piece. |

`goals`:

| name | type | | description |
|---|---|---|---|
| `goals.piece` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `goals.cells` | [Cell](#cell)[] | required |  |

Errors: `not_found`, `unsupported`

### `sliding.playReach`

Where one move can take a piece of a position, by the slide search's rules: one move is the piece going anywhere it can reach while the others stay put, round corners included, in its layer unless 'rules' allows vertical moves. The groups are those the search moves: the piece alone; with nested slides also the piece with what is nested in its outline (when anything is); with partial nesting also the wider group (when it is wider); with either, then the groups of the pieces it is nested in, smallest first (pushed into the walls it sits in, a piece takes them along: the outer piece's move, the same as dragging it). Each stop says whether the position it gives is the goal, as the search judges it (any copy of a piece on any of its goals, a piece without a goal anywhere, no piece resting on a variable cell; never when the problem has no goals). The stops of a group are joined by single steps to the place it is at: a drag follows them. Refused (invalid_argument) with the reason when 'places' is no position of the problem's pieces on its board (another number of places, a piece off the floor, two on one cell) or there is no such piece. Changes nothing.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `places` | PlayPlaces | required | A position of a problem's pieces: for each piece of sliding.playStart's list, the lowest corner of its cells on the board. |
| `piece` | integer | required | The piece, by its place in sliding.playStart's list. |
| `rules` | PlayRules |  |  |

Result:

| name | type | | description |
|---|---|---|---|
| `groups` | object[] | required |  |

`groups`:

| name | type | | description |
|---|---|---|---|
| `groups.movers` | integer[] | required | The piece that carries the others first (the piece asked about, unless it is nested in it), then what it carries. |
| `groups.stops` | object[] | required | Every shift the group can reach in one move, nearest first; none when it cannot move. |

`groups.stops`:

| name | type | | description |
|---|---|---|---|
| `groups.stops.by` | SlideShift | required | A shift [dx, dy, dz] in cells. |
| `groups.stops.solved` | boolean | required |  |

Errors: `not_found`, `unsupported`, `invalid_argument`

### `sliding.playReplay`

Makes a list of moves one after another from a position, and tells each one's route: what checks moves read from a file, plays moves back, and checks them again after the problem changed. A move is the pieces that move as one (a group sliding.playReach gives for one of them, in any order) and their shift, which must be one they can reach. Each step has the corner points of the move's route as shifts from where the pieces were, start and end included, with the fewest straight runs (as a solution's moves are drawn), and whether the position after it is the goal. It stops at the first move that cannot be made: 'illegal' is its place in the list and 'why' the reason, and 'steps' has the moves before it. With no moves it tells whether the position is the goal. Refused (invalid_argument) with the reason when 'places' is no position of the problem's pieces. Changes nothing.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `places` | PlayPlaces | required | A position of a problem's pieces: for each piece of sliding.playStart's list, the lowest corner of its cells on the board. |
| `moves` | PlayMove[] | required |  |
| `rules` | PlayRules |  |  |

Result:

| name | type | | description |
|---|---|---|---|
| `solved` | boolean | required | The position the moves start from is the goal. |
| `steps` | object[] | required |  |
| `illegal` | integer or null | required | The first move that cannot be made (from 0); null when all were. |
| `why` | string or null | required |  |

`steps`:

| name | type | | description |
|---|---|---|---|
| `steps.route` | SlideShift[] | required |  |
| `steps.solved` | boolean | required |  |

Errors: `not_found`, `unsupported`, `invalid_argument`

### `sliding.playPush`

What a drag of a group past the last cell it can reach in a straight line does: it pushes the pieces in its way ahead of it, in that direction only, as one move per unit pushed (the slide search's moves, made one after another, each piece in one of them at most). Each piece moves by the push's length less the gaps behind it, so the farther pieces take up the gaps; pieces each of which needs the other to move first go in one move, by the larger distance. A move is any group sliding.playReach gives at that moment whose pieces all move by one distance (with nested slides also a group that forms during the push), and of the orders that give those distances the push takes one of the fewest moves: the fewest among orders of one move per unit, which with nested slides can be more than the fewest moves of the game between the two positions. When no such order gives them, pieces that wait for each other become the smallest group sliding.playReach gives where the push starts that holds them. 'lengths' has each length past the group's straight free run, nearest first: 'by' is how far the group moves and 'moves' the moves that make it, front unit first and the group's last, each with whether the position after it is the goal. They end at the first length that cannot be pushed, and 'refused' says why: a piece would be pushed into a wall, or the pieces are interlocked so that no order of one move per unit makes the push. In the layer only, whatever 'rules' says of vertical moves. Refused (invalid_argument) with the reason when 'places' is no position of the problem's pieces, 'movers' is no group that moves as one there, or 'direction' is not one step in the layer. Changes nothing.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `places` | PlayPlaces | required | A position of a problem's pieces: for each piece of sliding.playStart's list, the lowest corner of its cells on the board. |
| `movers` | integer[] | required | The group dragged: a group sliding.playReach gives, its pieces in any order. |
| `direction` | SlideShift | required | One step in the layer: [1, 0, 0], [-1, 0, 0], [0, 1, 0] or [0, -1, 0]. |
| `rules` | PlayRules |  |  |

Result:

| name | type | | description |
|---|---|---|---|
| `lengths` | object[] | required |  |
| `refused` | string | required | Why the length after the last one cannot be pushed. |

`lengths`:

| name | type | | description |
|---|---|---|---|
| `lengths.by` | integer | required | How far the dragged group moves, in cells. |
| `lengths.moves` | object[] | required |  |

`lengths.moves`:

| name | type | | description |
|---|---|---|---|
| `lengths.moves.movers` | integer[] | required | The pieces that move as one: the dragged group as given, else the carrying piece first. |
| `lengths.moves.by` | SlideShift | required | A shift [dx, dy, dz] in cells. |
| `lengths.moves.solved` | boolean | required | The position after the move is the goal. |

Errors: `not_found`, `unsupported`, `invalid_argument`

### `sliding.setLayout`

Makes a position a problem's starts (goal false) or its goals, replacing what that side had: every piece marked where the position puts it (the Play workspace's Save position as Start and as Goal). Refused (invalid_argument) with the reason when 'places' is no position of the problem's pieces on its board, or a goal would be on a variable cell. 'changed' is false, and nothing changes, when that side is the position already; otherwise the problem loses what it had found. One undo step.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `goal` | boolean | required |  |
| `places` | PlayPlaces | required | A position of a problem's pieces: for each piece of sliding.playStart's list, the lowest corner of its cells on the board. |

Result:

| name | type | | description |
|---|---|---|---|
| `changed` | boolean | required |  |
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |

Errors: `not_found`, `unsupported`, `invalid_argument`, `invalid_state`

#### FolderParam

| name | type | | description |
|---|---|---|---|
| `folder` | string | required | A saved search's folder right in the engine's slideFolder (slide-…), its full path, as solve.searchFolders gives it; another is refused (invalid_argument). |

#### HalfBuilt

What a pause kept of the move it cut short (SLIDE-PAUSE-KEEP-WORK-PLAN, group D): the passes done of a move made in parts and the blocks done of the pass it halted, beside the saved state.

| name | type | | description |
|---|---|---|---|
| `folder` | string | required | The saved search's folder, as given. |
| `move` | integer | required | The move: the saved search's two ends' depths, and one (as SolveProgress.slideMove numbers it). |
| `end` | `"start"` \| `"goal"` | required | The end whose newest level the move expands. |
| `bytes` | integer | required | What it takes on the disk and dropping it frees: partial.bin and the files it names that no other name holds. |
| `passes` | integer | required | The passes the move is made in (SlidingOptions.parts; 1: at once). |
| `passesDone` | integer | required | The finished passes kept. |
| `blockKeys` | integer | required | Of the pass the pause halted, the arrangements of the level it had expanded (0: only finished passes kept). |
| `levelKeys` | integer | required | The arrangements of the level the move expands; each pass expands them all. |
| `share` | number | required | The share of the move's expansion kept: (passesDone × levelKeys + blockKeys) / (passes × levelKeys). |

#### PlayMove

One move of a game played by hand.

| name | type | | description |
|---|---|---|---|
| `movers` | integer[] | required | The pieces that move as one, by their places in sliding.playStart's list. |
| `by` | SlideShift | required | A shift [dx, dy, dz] in cells. |

#### PlayRules

The rules of a game that the problem does not fix, each off when left out: SlidingOptions' of the same names. The engine does not read the problem's stored solver settings for them.

| name | type | | description |
|---|---|---|---|
| `nestedSlides` | boolean |  | A piece may carry what is nested in its outline. |
| `partialNested` | boolean |  | And what is partly nested in it; implies nestedSlides. |
| `verticalMoves` | boolean |  | On a board more than one layer deep, a piece may also move up and down. |

## Stacking puzzles

A stacking puzzle's rod sets, discs and stacks (decision 0015; the original's Rods panel, disc list and the stacking branches of its Problems tab). Its shapes are discs: shape.create makes one of size 1, stacking.setDiscSize sizes it; the cell editor and the tool tabs are refused, as the original hid them. A puzzle has one rod set at least; a problem stands on one (its rodSet) and holds the discs of each rod at its start and its goal (problem.get's stacks); its pieces are the discs on them, so the Problems tab's brick commands (problem.setResult, the counts and ranges, problem.movePart, the groups) are refused and these are used instead. Each command is one undo step; a rod set is not changed while anything is solved, a problem's stacks not while it is. Refused (unsupported) on other grids. The play calls (stacking.playStart, playMoves, playReplay and setStacks, decision 0042) let a problem be played by hand: the engine keeps no game, each call is asked of one position (PlayStacks), and the rules are the Stacking Solver's.

### `stacking.addRodSet`

Adds a rod set with the default rules (the original's New: three rods that grow, size matters), unnamed, at the end. One undo step.

Params:

(none)

Result:

| name | type | | description |
|---|---|---|---|
| `rodSet` | [RodSetId](#rodsetid) | required | A stacking puzzle's rod set (a board), stable while the document is open. |
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |

Errors: `unsupported`, `invalid_state`

### `stacking.duplicateRodSet`

Adds a copy of a rod set, its name and rules, at the end (the original's Copy).

Params:

| name | type | | description |
|---|---|---|---|
| `rodSet` | [RodSetId](#rodsetid) | required | A stacking puzzle's rod set (a board), stable while the document is open. |

Result:

| name | type | | description |
|---|---|---|---|
| `rodSet` | [RodSetId](#rodsetid) | required | A stacking puzzle's rod set (a board), stable while the document is open. |
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |

Errors: `unsupported`, `not_found`, `invalid_state`

### `stacking.deleteRodSet`

Removes a rod set (the original's Delete); the problems on it stand on none afterwards, their stacks kept. The last one is kept (invalid_argument: 'Keep at least one rod set').

Params:

| name | type | | description |
|---|---|---|---|
| `rodSet` | [RodSetId](#rodsetid) | required | A stacking puzzle's rod set (a board), stable while the document is open. |

Result: [Changed](#changed)

Errors: `unsupported`, `not_found`, `invalid_argument`, `invalid_state`

### `stacking.renameRodSet`

Names a rod set (the original's Label); names cannot hold line breaks or control characters.

Params:

| name | type | | description |
|---|---|---|---|
| `rodSet` | [RodSetId](#rodsetid) | required | A stacking puzzle's rod set (a board), stable while the document is open. |
| `name` | string | required |  |

Result: [Changed](#changed)

Errors: `unsupported`, `not_found`, `invalid_argument`, `invalid_state`

### `stacking.moveRodSet`

Moves a rod set to a place in the list, one place at a time as the original's arrows did; labels renumber, the problems keep their board.

Params:

| name | type | | description |
|---|---|---|---|
| `rodSet` | [RodSetId](#rodsetid) | required | A stacking puzzle's rod set (a board), stable while the document is open. |
| `toIndex` | integer | required |  |

Result: [Changed](#changed)

Errors: `unsupported`, `not_found`, `invalid_argument`, `invalid_state`

### `stacking.setRules`

Sets a rod set's rules (the Rods panel's fields): the fields given, over the rod set's as shown (RodSet). The pocket column needs Panex columns, the outside channel Panex columns and three rods or more: without them they are off. The problems on the rod set get its rods in their stacks (discs on rods past the count are kept, setupError tells) and lose their solutions. Refused while anything is solved. One undo step.

Params:

| name | type | | description |
|---|---|---|---|
| `rodSet` | [RodSetId](#rodsetid) | required | A stacking puzzle's rod set (a board), stable while the document is open. |
| `rules` | Rules | required |  |

Result: [Changed](#changed)

Errors: `unsupported`, `not_found`, `invalid_state`

### `stacking.setDiscSize`

A disc's size (the disc list's size field, 1 to 100): the disc is made anew, a square of 2 size + 1 cells one cell thick with its center empty, its color kept. The problems with the disc lose their solutions and paused solves, as with any shape edit (the original kept them). One undo step.

Params:

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `size` | integer | required |  |

Result: [Changed](#changed)

Errors: `unsupported`, `not_found`, `invalid_argument`, `invalid_state`

### `stacking.setProblemRodSet`

The board a problem stands on (the original's Set Start/Goal Rods); its stacks get the board's rods. The problem loses its solutions (the original kept them).

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `rodSet` | [RodSetId](#rodsetid) | required | A stacking puzzle's rod set (a board), stable while the document is open. |

Result: [Changed](#changed)

Errors: `unsupported`, `not_found`, `invalid_state`

### `stacking.placeDisc`

Puts a copy of a disc on top of a rod of the start or the goal (the Problems tab's Add): the next copy not on that stacking, or one copy more when every copy is (the count of the disc follows). The rules are not checked here, so a stacking can be built step by step: stacking.board's error tells what breaks them. The problem loses its solutions. Refused (invalid_argument) for a problem without a rod set ('Choose a rod set with Set Start/Goal Rods') and a rod not on the board.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `rod` | integer | required | A rod of the problem's stack map (the pocket column is the last). |
| `goal` | boolean | required | The goal's stacking; false the start's. |

Result: [Changed](#changed)

Errors: `unsupported`, `not_found`, `invalid_argument`, `invalid_state`

### `stacking.placeAll`

Puts a copy of every disc on a rod, largest first so a size rule can still stack them (the Problems tab's Add all); what went before a refusal stays. The problem loses its solutions when any disc went.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `rod` | integer | required | A rod of the problem's stack map (the pocket column is the last). |
| `goal` | boolean | required | The goal's stacking; false the start's. |

Result:

| name | type | | description |
|---|---|---|---|
| `placed` | integer | required |  |
| `error` | string or null | required | Why the next disc did not go; null when all went. |
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |

Errors: `unsupported`, `not_found`, `invalid_argument`, `invalid_state`

### `stacking.removeDisc`

Takes a disc off (the Problems tab's Remove): that copy goes from the start and the goal, the later copies renumbered, one copy fewer; the problem loses its solutions. Refused (invalid_argument) on an empty rod ('That rod is empty').

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `goal` | boolean | required | The goal's stacking; false the start's. |
| `rod` | integer | required | A rod of the problem's stack map (the pocket column is the last). |
| `index` | integer | required | The disc's place on the rod, from the bottom (0). |

Result: [Changed](#changed)

Errors: `unsupported`, `not_found`, `invalid_argument`, `invalid_state`

### `stacking.clear`

Empties the start's or the goal's rods (the Problems tab's Remove all); the counts stay, shared by both. The problem loses its solutions. Nothing to do on an empty stacking.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `goal` | boolean | required | The goal's stacking; false the start's. |

Result: [Changed](#changed)

Errors: `unsupported`, `not_found`, `invalid_state`

### `stacking.moveDisc`

Swaps a disc with the one above (delta 1) or below (-1) it on its rod (the Problems tab's arrows). The problem loses its solutions (the original kept them).

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `goal` | boolean | required | The goal's stacking; false the start's. |
| `rod` | integer | required | A rod of the problem's stack map (the pocket column is the last). |
| `index` | integer | required | The disc's place on the rod, from the bottom (0). |
| `delta` | integer | required |  |

Result:

| name | type | | description |
|---|---|---|---|
| `index` | integer | required | The disc's place now. |
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |

Errors: `unsupported`, `not_found`, `invalid_argument`, `invalid_state`

### `stacking.board`

A problem's board as the Problems tab showed it: its rods (names, the pocket, capacities), the start's or the goal's stacks, where the rods and discs stand, the validity bar's sentence, and the center a playback's poses are placed around (playback.json: a stacking solution is centerd on its board).

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `goal` | boolean | required | The goal's stacking; false the start's. |

Result:

| name | type | | description |
|---|---|---|---|
| `rodSet` | [RodSetId](#rodsetid) or null | required |  |
| `rods` | Rod[] | required | The board's rods in the stack map's order; empty without a rod set. |
| `stacks` | [Stacks](#stacks) | required | Each rod of a stack map, its discs bottom to top; rods past the board's count are kept while they hold discs. |
| `layout` | [BoardLayout](#boardlayout) or null | required | Null without a rod set. |
| `error` | string or null | required | Why the problem cannot be solved as it stands (the original's setupError: a rule broken, a disc missing from the start or the goal, no rod set); null when it is ready. |
| `center` | number[] or null | required | The middle of the board, half the rods' height up, in cells; null without a rod set. |

Errors: `unsupported`, `not_found`

### `stacking.rodSetLayout`

A rod set drawn alone, without discs (the Entities tab's view of it): rods that grow drawn five high, spaced for the puzzle's largest disc.

Params:

| name | type | | description |
|---|---|---|---|
| `rodSet` | [RodSetId](#rodsetid) | required | A stacking puzzle's rod set (a board), stable while the document is open. |

Result: [BoardLayout](#boardlayout)

Errors: `not_found`

### `stacking.playStart`

How a problem's game starts when it is played by hand (the Play workspace): its rods, its discs numbered as a solve numbers them (the problem's pieces: parts, then copies), the start's stacking with where each disc rests, and the goal's. A problem is played once its start is a position of all its discs under the board's rules: otherwise 'error' says why ('S2 is not on the start.', a rule broken, no rod set) and 'stacks' is empty. The goal is played to only when the problem is ready to solve (stacking.board's error is null); otherwise 'goal' is null and the game counts moves without an end, 'goalError' saying why when the goal's rods hold discs. Changes nothing.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |

Result:

| name | type | | description |
|---|---|---|---|
| `error` | string or null | required | Why the problem cannot be played; null when it can. |
| `rods` | Rod[] | required | The board's rods in the stack map's order; empty without a rod set. |
| `panex` | boolean | required | The rods are Panex columns (the pocket is a plain rod): a disc may rest above the ones below it, and one disc more than a column's height may wait raised into the bridge. |
| `discs` | object[] | required | The problem's discs; a disc's number is its place here. |
| `stacks` | PlayResting | required | The start's stacking. |
| `goal` | PlayResting or null | required | The goal's stacking; null when there is no goal to play to. |
| `goalError` | string or null | required | Why the goal the problem has is not played to (stacking.board's error); null with a goal, and when the goal's rods are empty. |
| `solved` | boolean | required | The start is the goal already. |

`discs`:

| name | type | | description |
|---|---|---|---|
| `discs.shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `discs.instance` | integer | required | Which copy of the shape (from 0). |
| `discs.size` | integer | required |  |

Errors: `not_found`, `unsupported`

### `stacking.playMoves`

Every transfer a position allows: the top disc of one rod onto another, under the board's rules (the Stacking Solver's move rule: the rods' heights, the size rule, the distance rule, a Panex column's depths and the discs raised into its bridge, the outside channel), rod by rod as the solver tries them. Each has where the disc comes to rest and whether the position it gives is the goal (never without a goal). Refused (invalid_argument) with the reason when 'stacks' is no position of the problem's discs. Changes nothing.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `stacks` | PlayStacks | required | A position of a game: each rod of the board (the pocket column last), its discs bottom to top by their numbers (stacking.playStart's discs). |

Result:

| name | type | | description |
|---|---|---|---|
| `moves` | object[] | required |  |

`moves`:

| name | type | | description |
|---|---|---|---|
| `moves.from` | integer | required |  |
| `moves.to` | integer | required |  |
| `moves.z` | integer | required | The height the disc comes to rest at on 'to'. |
| `moves.solved` | boolean | required |  |

Errors: `not_found`, `unsupported`, `invalid_argument`

### `stacking.playReplay`

Makes a list of transfers one after another from a position: what checks moves read from a file, and checks a game again after the problem changed. Each step has the disc that moved, where it came to rest and whether the position after it is the goal. It stops at the first transfer the rules refuse: 'illegal' is its place in the list and 'why' the reason ('Rod 2 is empty.', 'A larger disc cannot sit on a smaller one.'), and 'steps' has the transfers before it. With no moves it tells whether the position is the goal. Refused (invalid_argument) with the reason when 'stacks' is no position of the problem's discs. Changes nothing.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `stacks` | PlayStacks | required | A position of a game: each rod of the board (the pocket column last), its discs bottom to top by their numbers (stacking.playStart's discs). |
| `moves` | PlayTransfer[] | required |  |

Result:

| name | type | | description |
|---|---|---|---|
| `solved` | boolean | required | The position the moves start from is the goal. |
| `steps` | object[] | required |  |
| `illegal` | integer or null | required | The first transfer that cannot be made (from 0); null when all were. |
| `why` | string or null | required |  |

`steps`:

| name | type | | description |
|---|---|---|---|
| `steps.disc` | integer | required | The disc that moved, by its number. |
| `steps.z` | integer | required | The height it came to rest at. |
| `steps.solved` | boolean | required |  |

Errors: `not_found`, `unsupported`, `invalid_argument`

### `stacking.setStacks`

Makes a position a problem's start (goal false) or its goal, replacing what that side had (the Play workspace's Save position as Start and as Goal). Refused (invalid_argument) with the reason when 'stacks' is no position of all the problem's discs under the board's rules. 'changed' is false, and nothing changes, when that side is the position already; otherwise the problem loses its solutions. Refused while the problem is solved. One undo step.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `goal` | boolean | required |  |
| `stacks` | PlayStacks | required | A position of a game: each rod of the board (the pocket column last), its discs bottom to top by their numbers (stacking.playStart's discs). |

Result:

| name | type | | description |
|---|---|---|---|
| `changed` | boolean | required |  |
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |

Errors: `not_found`, `unsupported`, `invalid_argument`, `invalid_state`

#### Rules

A rod set's rules to change (RodSet's fields; absent ones stay).

| name | type | | description |
|---|---|---|---|
| `rodCount` | integer |  |  |
| `growHeight` | boolean |  |  |
| `definedHeight` | integer |  |  |
| `sizeMatters` | boolean |  |  |
| `distanceMatters` | boolean |  |  |
| `panexColumns` | boolean |  |  |
| `pocketColumn` | boolean |  |  |
| `pocketHeight` | integer |  |  |
| `outsideChannel` | boolean |  |  |

#### Rod

| name | type | | description |
|---|---|---|---|
| `name` | string | required | 'rod 2' or 'the pocket column', as the original's messages name it. |
| `pocket` | boolean | required |  |
| `position` | integer | required | Where it stands along the board: rod r at r, the pocket at -1. |
| `capacity` | integer | required | The discs it holds: a Panex column one more than its height. |

#### PlayTransfer

One transfer: the top disc of rod 'from' onto rod 'to'.

| name | type | | description |
|---|---|---|---|
| `from` | integer | required |  |
| `to` | integer | required |  |

## Tilted trays

A Tilted Square puzzle's tray (decision 0045; not in the original): a cube-grid puzzle with a tray (Snapshot.tray), made by document.new with tray. Its first shape is the board, made from the tray and never edited: shape.delete, shape.duplicate, shape.move, shape.setCells, shape.setBox and shape.task refuse it, and it is no piece. Every shape has the board's size, one layer: shape.create makes one of that size, shape.resize is refused. A piece's cells lie on the board's whole cells: an edit changes nothing elsewhere, and a shape task that would leave a piece off them is refused. A problem's result is the board (problem.create sets it; problem.setResult to another shape and problem.clearResult are refused). solution.toShapes is unsupported. All refusals here are invalid_argument unless said. The grid can lie in the tray in more ways than the one in use: tray.placements lists every board worth trying, and tray.fitPlacements counts a problem's assemblies on each. The pieces may also fit at another tilt (decision 0056): after a solve that ends finished, or by tray.tiltsStart, a problem's pieces are tried at the other tilts of the tray, and each tilt's assemblies are the problem's (ProblemSummary.otherTilts, solution.page and solution.get with tilt).

### `tray.set`

Sets the tray's settings (Tilt & tolerance): the fields given, over the tray's. The board is made again; every piece gets its size and is moved by whole cells to the place nearest its old one where all its cells are whole cells (one with no such place stays near its old place, and its fits is false); the problems lose their solutions. A new width or height keeps the walls still inside the tray. invalid_argument when a piece is larger than the new board (the message names it) or down is above over. unsupported on a puzzle without a tray. Refused while anything is solved. One undo step; nothing changes, no step.

Params:

| name | type | | description |
|---|---|---|---|
| `tray` | [TraySettings](#traysettings) | required |  |

Result: [Changed](#changed)

Errors: `unsupported`, `invalid_argument`, `invalid_state`

### `tray.setWalls`

Makes squares of the tray walls, or open again: each [x, y] inside the tray. A wall belongs to the tray and stays where it is at every tilt. The board and the pieces follow as with tray.set (with the best placement the grid is placed again). Returns how many squares changed. One undo step; none changed, no step.

Params:

| name | type | | description |
|---|---|---|---|
| `squares` | integer[][] | required |  |
| `wall` | boolean | required |  |

Result:

| name | type | | description |
|---|---|---|---|
| `changed` | integer | required |  |
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |

Errors: `unsupported`, `invalid_argument`, `invalid_state`

### `tray.preview`

What a tray with these settings would be, changing nothing: the fields given over the open puzzle's tray (walls included), or over the defaults when it has none; with the best placement the shift worked out (the New puzzle dialog's picture and count, and the Tilt & tolerance section's).

Params:

| name | type | | description |
|---|---|---|---|
| `tray` | [TraySettings](#traysettings) | required |  |

Result: [Tray](#tray)

Errors: `invalid_argument`

### `tray.placements`

Every board the tray can give that is worth trying, changing nothing: the grid slid over every place it can lie, each board once (boards that are one another moved by whole cells or turned by quarter turns are one), and no board that is part of another (the pieces need only fit, so it holds nothing the larger one cannot). The most whole cells first, the best placement's board before the others with as many. A board is used with tray.set (placement custom, its shiftX and shiftY) and drawn with tray.preview. unsupported on a puzzle without a tray.

Params:

(none)

Result:

| name | type | | description |
|---|---|---|---|
| `boards` | PlacedBoard[] | required |  |
| `complete` | boolean | required | False when the looking was cut short (a large tray at a steep slope with many walls): boards may be missing. |
| `inUse` | integer or null | required | The place in boards of the board the tray lies at (as it is, or turned); null when that board is none of them (a part of one). |

Errors: `unsupported`

### `tray.fitPlacements`

Counts the assemblies of a problem's pieces on every board of tray.placements, one board after the other, by the ordinary solve on a copy: the document is not changed. A job: returns at once, reports through tray.fitProgress and tray.fitEnded, stops with tray.fitPlacementsStop. options are the solve's (flipPieces, threads, solver); the count alone is taken. Refused (invalid_state) while the problem is being solved, analyzed or tried already; invalid_argument when the problem has no pieces; unsupported on a puzzle without a tray. While it runs the document is frozen as while solving.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `options` | [SolveOptions](#solveoptions) |  |  |

Result:

| name | type | | description |
|---|---|---|---|
| `total` | integer | required | Boards to try. |

Errors: `not_found`, `invalid_argument`, `invalid_state`, `unsupported`

### `tray.fitPlacementsStop`

Stops a fit; what it counted is kept. Does not wait: tray.fitEnded follows.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |

Result: [Empty](#empty)

Errors: `not_found`, `invalid_state`

### `tray.fitPlacementsStatus`

Where a fit stands: running, or how the problem's last one ended (kept until the next one starts or the tray, a shape of the problem or the problem changes); inactive with no boards when there is none.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |

Result: FitProgress

Errors: `not_found`

### `tray.tiltsStart`

Tries a problem's pieces at the other tilts of the tray (decision 0056): for each tilt in turn, every board the tray gives at that slope, the problem solved on each by the ordinary solve on a copy, and the boards' assemblies made one list (OtherTilt). What the engine starts by itself when a tilted problem's solve ends finished (SolverSettings.otherTilts), started by hand: for a problem solved with that off, or a try that was stopped. The tilts with a finished result are kept and the others tried (every one when all are finished). A job: returns at once, reports through tray.tiltsProgress and tray.tiltsEnded, stops with tray.tiltsStop; each tilt's result goes into the problem as the tilt ends (a document.changed each: ProblemSummary.otherTilts, solution.page with tilt). options are the solve's (flipPieces, threads, solver; keepAtMost and keepEach for the assemblies kept to show). Refused (invalid_state) while the problem is being solved, analyzed or tried already; invalid_argument when the problem has no pieces; unsupported on a puzzle without a tray. While it runs the document is frozen as while solving. One undo step ("Try other tilts P1", as a take-apart's): undo takes its results out and gives back those they replaced; the try the engine starts itself has none, its results go with its solve's step.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `options` | [SolveOptions](#solveoptions) |  |  |

Result:

| name | type | | description |
|---|---|---|---|
| `total` | integer | required | Tilts to try. |
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |

Errors: `not_found`, `invalid_argument`, `invalid_state`, `unsupported`

### `tray.tiltsStop`

Stops a try of the other tilts; the tilts finished are kept, the one under way keeps what it found (state stopped). Does not wait: tray.tiltsEnded follows.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |

Result: [Empty](#empty)

Errors: `not_found`, `invalid_state`

### `tray.tiltsStatus`

Where the other tilts of a problem stand: a try running, or every tilt as the problem holds it and how the last try ended (kept until the next one starts). No tilts on a puzzle without a tray.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |

Result: TiltsProgress

Errors: `not_found`

### event `tray.fitProgress`

A fit's progress; at most four times a second.

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `complete` | boolean | required | False when the boards are not every one there is (tray.placements). |
| `total` | integer | required |  |
| `done` | integer | required | Boards tried to the end. |
| `current` | number | required | How far the solve of the board under way is. |
| `stopped` | boolean | required | Ended before every board was tried (stopped, or by an error). |
| `failure` | string or null | required | What ended it early, when it was no stop: a solve that could not start, or an internal error. |
| `boards` | FitBoard[] | required | The boards in tray.placements' order. |

### event `tray.fitEnded`

A fit ended (through, stopped, or ended early by an error: failure says what). document.changed follows (nothing changed but solving). The problems of a document that is replaced get one with stopped true after the replacing call's reply.

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `complete` | boolean | required | False when the boards are not every one there is (tray.placements). |
| `total` | integer | required |  |
| `done` | integer | required | Boards tried to the end. |
| `current` | number | required | How far the solve of the board under way is. |
| `stopped` | boolean | required | Ended before every board was tried (stopped, or by an error). |
| `failure` | string or null | required | What ended it early, when it was no stop: a solve that could not start, or an internal error. |
| `boards` | FitBoard[] | required | The boards in tray.placements' order. |

### event `tray.tiltsProgress`

A try of the other tilts as it goes (the one tray.tiltsStart started, or the one a finished solve started); at most four times a second.

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `total` | integer | required | The other tilts there are: tilts' length. |
| `done` | integer | required | The tilts finished, those kept from an earlier try with them. |
| `current` | number | required | How far the solve of the board under way is. |
| `stopped` | boolean | required | Ended before every tilt was finished (stopped, or by an error). |
| `failure` | string or null | required | What ended it early, when it was no stop: a solve that could not start, or an internal error. |
| `tilts` | [OtherTilt](#othertilt)[] | required | Every other tilt of the tray, as ProblemSummary.otherTilts has them: the one under way running (the board under way is its tried plus one, of its boards). |

### event `tray.tiltsEnded`

A try of the other tilts ended (through, stopped, or ended early by an error: failure says what). document.changed follows (the last tilt's result, and solving is over). The problems of a document that is replaced get one with stopped true after the replacing call's reply.

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `total` | integer | required | The other tilts there are: tilts' length. |
| `done` | integer | required | The tilts finished, those kept from an earlier try with them. |
| `current` | number | required | How far the solve of the board under way is. |
| `stopped` | boolean | required | Ended before every tilt was finished (stopped, or by an error). |
| `failure` | string or null | required | What ended it early, when it was no stop: a solve that could not start, or an internal error. |
| `tilts` | [OtherTilt](#othertilt)[] | required | Every other tilt of the tray, as ProblemSummary.otherTilts has them: the one under way running (the board under way is its tried plus one, of its boards). |

#### PlacedBoard

A board the tray gives and a shift that gives it (tray.set with placement custom).

| name | type | | description |
|---|---|---|---|
| `shiftX` | number | required |  |
| `shiftY` | number | required |  |
| `whole` | integer | required | Its whole cells. |

#### FitBoard

A board of a fit and what was found on it.

| name | type | | description |
|---|---|---|---|
| `shiftX` | number | required |  |
| `shiftY` | number | required |  |
| `whole` | integer | required |  |
| `counted` | boolean | required | The board was tried to the end: assemblies is its count. |
| `assemblies` | integer | required | The assemblies of the pieces on it; of the board under way, or the one a fit was stopped on, those found so far. |

#### FitProgress

| name | type | | description |
|---|---|---|---|
| `active` | boolean | required |  |
| `complete` | boolean | required | False when the boards are not every one there is (tray.placements). |
| `total` | integer | required |  |
| `done` | integer | required | Boards tried to the end. |
| `current` | number | required | How far the solve of the board under way is. |
| `stopped` | boolean | required | Ended before every board was tried (stopped, or by an error). |
| `failure` | string or null | required | What ended it early, when it was no stop: a solve that could not start, or an internal error. |
| `boards` | FitBoard[] | required | The boards in tray.placements' order. |

#### FitEvent

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `complete` | boolean | required | False when the boards are not every one there is (tray.placements). |
| `total` | integer | required |  |
| `done` | integer | required | Boards tried to the end. |
| `current` | number | required | How far the solve of the board under way is. |
| `stopped` | boolean | required | Ended before every board was tried (stopped, or by an error). |
| `failure` | string or null | required | What ended it early, when it was no stop: a solve that could not start, or an internal error. |
| `boards` | FitBoard[] | required | The boards in tray.placements' order. |

#### TiltsProgress

| name | type | | description |
|---|---|---|---|
| `active` | boolean | required |  |
| `total` | integer | required | The other tilts there are: tilts' length. |
| `done` | integer | required | The tilts finished, those kept from an earlier try with them. |
| `current` | number | required | How far the solve of the board under way is. |
| `stopped` | boolean | required | Ended before every tilt was finished (stopped, or by an error). |
| `failure` | string or null | required | What ended it early, when it was no stop: a solve that could not start, or an internal error. |
| `tilts` | [OtherTilt](#othertilt)[] | required | Every other tilt of the tray, as ProblemSummary.otherTilts has them: the one under way running (the board under way is its tried plus one, of its boards). |

#### TiltsEvent

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `total` | integer | required | The other tilts there are: tilts' length. |
| `done` | integer | required | The tilts finished, those kept from an earlier try with them. |
| `current` | number | required | How far the solve of the board under way is. |
| `stopped` | boolean | required | Ended before every tilt was finished (stopped, or by an error). |
| `failure` | string or null | required | What ended it early, when it was no stop: a solve that could not start, or an internal error. |
| `tilts` | [OtherTilt](#othertilt)[] | required | Every other tilt of the tray, as ProblemSummary.otherTilts has them: the one under way running (the board under way is its tried plus one, of its boards). |

## Solving

One solve per problem (decision 0010), named by the problem's id. Starting calls return at once; what happens comes as events. A sliding problem is solved as the original's solve thread did: the assembler finds the start layouts, and each is searched to the goal (decision 0014). A stacking problem too (decision 0015): one search from its start stacking to its goal, its path the one solution; a paused stacking solve is its search saved in the engine's panexFolder, which outlives the run, the document and the engine: solve.continue carries it on (also on a reopened file), solve.start and solve.abort throw it away, solve.status describes it (savedSearch), and the paused solve's export and import carry it.

### `solve.start`

Solves from the start, dropping what the problem holds of earlier solving (a stacking problem's saved search too: the original's Solve asked first, solve.status.savedSearch tells it). Refused (invalid_argument) with the original's message when the problem cannot be solved as it stands (no result, no pieces; a stacking problem without a rod set, with neither disassemble nor justCount, or whose stacks break its rules), and (unsupported) when its grid or solver cannot take it. Refused (io_error) before anything is dropped while another solve of the same problem works in its search folders: a sliding solve that searches or a stacking solve the Panex search takes, of a copy of the problem in this document or of the problem in another engine or shapelogic_cli with the same slideFolder or panexFolder. One solve of a problem at a time holds its folders, from the call till its run ends (paused, finished, aborted); so do solve.prepare and solve.continue (decision 0035). Solves of different problems run side by side, sliding ones too. A run that starts (this one, solve.prepare's, solve.continue's) records an undo step named after the problem (edit.history: 'Solve P1') that holds the problem as it was, so edit.undo takes a run's results out before the edits made before it and edit.redo brings them back (decision 0011); while that step is the last one, the problem's further runs record no other, and a run that starts leaves nothing to redo.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `options` | [SolveOptions](#solveoptions) |  |  |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`, `unsupported`, `io_error`

### `solve.prepare`

Drops what the problem holds, builds the search (placements, reduce) and pauses. A stacking search has nothing to build (unsupported). Refused (io_error) while another solve of the same problem holds its search folders, as solve.start is.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `options` | [SolveOptions](#solveoptions) |  |  |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`, `unsupported`, `io_error`

### `solve.continue`

Carries on a paused solve, one saved in the file, a stacking problem's saved search, or an unsolved problem from the start. Without options, a solve paused in memory (solve.pause, a save point) goes on with the options of its last run, so the one who carries it on need not have kept them (the autosave; a page that was reloaded), but in the folders and with the disk and the search memory of the settings as they are now (settings.set), as a solve with options has them: a run that paused because its folder could not be written goes on once another folder is set; any other solve gets the defaults, as solve.start does. Refused (invalid_argument) when the options name another search than the one a sliding solve paused in memory has saved (the nested slides, the vertical moves, the orientations, the optimized paths), which would search from the first move with the saved search left behind: carry it on with its own options, or solve.abort and solve.start. Refused (io_error) while another solve of the same problem holds its search folders, as solve.start is.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `options` | [SolveOptions](#solveoptions) |  |  |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`, `unsupported`, `io_error`

### `solve.pause`

Asks the run to pause where it can be continued. The assembly search and the take-aparts under way stop and lose nothing. A sliding search cuts the level it is making short and keeps its work so far: the search is saved at its last whole level in its folder, and beside it what the level's expansion has reached (its passes done and the blocks of the part under way, written out first), which solve.continue goes on from (sliding.halfBuilt, sliding.dropHalfBuilt); where it cannot keep that work (no slideFolder, where it saves nothing and its start is searched again from the first move; the goal's pass of a search from the start alone; a later part of an end's first level after a carry; a disk too full for the save beside it; dropMove) the level is searched again from its start at solve.continue. Only that level's last merge left (every block of its last part taken and the merge into the visited sets beside it whole), the pause lets it finish and cuts nothing. progress.slideMove tells which (cut), what a pause now keeps (kept) and the work it throws away (lostMs). solve.pauseAtLevelEnd waits for the level's end instead and loses nothing. Wins over a pause at the level end or a save point asked before it. With dropMove the pause keeps nothing of a sliding search's level under way; asked again so while the run is stopping (stage stopping, a pause under way), it tells that pause the same: the flush of what the level's blocks reached ends, and the search is saved at its last whole level with no work of that level beside it (once that work is written, nothing changes); progress.slideStop tells the stop's flush and save, the level whose work it writes, and the drop heard (the app's Saving dialog at a close, Drop This Move and Quit Now). Does not wait: solve.state 'paused' follows. Refused when no run is under way.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `dropMove` | boolean |  | A sliding run: the pause keeps nothing of the level its search is making, also a pause already under way (default false). No other solve keeps such work: it changes nothing there. |

Result: [Empty](#empty)

Errors: `not_found`, `invalid_state`

### `solve.savePoint`

Asks the assembly search alone to pause where the solve can be saved; what it has handed over is taken apart (the take-aparts under way and those waiting), then 'paused'. How long that would take an assembly run now: progress.savePointMs. A sliding solve's search stops at the end of the level it is on, saved in its folder (the engine's slideFolder): no level is cut short, and each run that stops here is at least a level further, so saving a long search again and again cannot hold it in place (solve.pause cuts the level under way short, to be searched again, unless only its last merge is left). That can take as long as a level does. The autosave, and a save that writes an assembly solve as it stands (document.save): when the run's last progress has atSavePoint, save, then solve.continue. The user's own wait for the level's end is solve.pauseAtLevelEnd beside it, which stops the search at the same point but can be taken back and ends with pausedAtLevelEnd, never atSavePoint: a run paused there with a save point asked as well is not the autosave's to carry on. Refused (unsupported) on a stacking solve, which the original never autosaved: its search saves itself as it runs (StackingOptions.autosave: a minute in, then each save at least 50 times the last one's time after it) and when it stops.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |

Result: [Empty](#empty)

Errors: `not_found`, `invalid_state`, `unsupported`

### `solve.pauseAtLevelEnd`

A sliding run's pause at the end of the level its search is making (on: true), or that wish taken back (on: false): the search goes on, and as the level ends it stops there, saved in its folder as at a save point (solve.savePoint), with nothing to search again; 'paused' follows, with progress.pausedAtLevelEnd (never atSavePoint, so the autosave does not carry it on). Until the level ends the wish is only kept (progress.slidePauseAtEnd) and on: false leaves the run as if it had never been asked; once the level has ended the run is pausing (stage stopping) and on: false changes nothing. It lasts for the run: where the search of a start ends by itself first (the goal found, a start with no solution) it waits for the end of the next start's first level, and it goes with the run when that ends for another reason (finished, out of disk at that level's end, failed). A run that a save point (solve.savePoint) stops while the wish is kept has paused as wished, with nothing cut, and is the user's, not the autosave's: 'paused' follows with pausedAtLevelEnd, never atSavePoint. That is a wish asked while the search already stops at a level's end for the save point and saves itself (progress tells the run as searching, slideCanWait true, until the search is saved; on: false before then gives the stop back to the save point), and a wish that waits for the next start's search when the save point stops the run between two starts. Where the search could not save itself as it stopped at the level's end (the log says so; it is searched again from the first move, or from the last save made while it ran), 'paused' follows with neither pausedAtLevelEnd nor atSavePoint. solve.pause and solve.abort meanwhile win, as ever (the pause cuts the level short). The wait can be as long as a level: progress.slideMove.leftMs estimates it. Refused (unsupported) on other grids, and for on: true where the run cannot wait now (progress.slideCanWait false: no slideFolder, the search over text keys, a run that only counts its starts, a run that prepares, finds its next start or takes a saved search up, a run already stopping), a wish already kept being left as it is; (invalid_state) when no run is under way. on: false is taken whenever a run is under way. Does not wait.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `on` | boolean | required | true: pause at the end of the level under way; false: take that back. |

Result: [Empty](#empty)

Errors: `not_found`, `invalid_state`, `unsupported`

### `solve.abort`

The hard stop of a solve under way (a run active, or paused in memory): throws it away (results, paused state, saved position) and waits for the run to end. Refused (invalid_state) when the problem has no such solve, so a finished run's solutions are never lost by a late click: remove them with solution.delete {which: all}, which can be undone. Two document.changed follow: the abort's own, then the run's end from the poll. A paused solve with no run in memory is a solve under way too, as the original's Abort judged it: a problem a file left solving (its saved assembler position), and a stacking problem whose search is saved (solve.status.savedSearch); its results, the position and the search go, and one document.changed follows.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_state`

### `solve.reset`

Throws away the results of a problem whose solve is over (finished, stopped at a limit, failed, or with results from a file): its solutions, counts and solve state, so it is unsolved again, as one undo step (the original's Reset). Nothing changes when it has none. Refused (invalid_state) while a solve is under way, paused included, which is solve.abort's, so a Reset that a run's pause overtook throws nothing away; and while its solutions are being taken apart.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_state`

### `solve.status`

Where the solve stands, its statistics, and why it failed.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |

Result:

| name | type | | description |
|---|---|---|---|
| `state` | [SolveState](#solvestate) | required | decision 0004; 'stopping' is an active state with a stop requested (SolveProgress.stage). |
| `progress` | [SolveProgress](#solveprogress) | required |  |
| `stats` | [SolveStats](#solvestats) | required |  |
| `failure` | [SolveFailure](#solvefailure) or null | required |  |
| `note` | string or null | required | What a sliding or stacking solve's last run said when it was through, or a stacking search when it paused: whether a missing solution is proven, the search gave up at a limit, or where it was saved (the original's solver note, shown in a message box); and of a sliding run, however it ended (paused too), that its search deleted the saved search it was made from, no longer needing it (SolveProgress.slideFreed: 'The search that kept every level (…) is no longer needed and was deleted.'), or kept what it found in that folder and why ('The search that kept every level is no longer needed, but its folder … was not deleted: …'), or could not delete some of its files yet ('The search that kept every level is no longer needed and is being deleted, but …': slideFreed stays null until they are gone), after the rest where there is one; null otherwise. |
| `folderFailure` | object or null | required |  |
| `savedSearch` | object or null | required | Null while the problem's run is active, when there is none, and on other grids. |
| `slideDiskStop` | object or null | required | Null otherwise: no such stop, another kind of puzzle, and once another run begins. |
| `continueStartsOver` | boolean | required | True when solve.continue would search a sliding problem all over again, as solve.start would: its solve is paused (in memory, or left solving by a file) with its starts waiting, none of them searched to its end, and no search of them saved in slideFolder (deleted from the cache, say, or saved in another folder); the Solver then offers Solve. False otherwise: while the problem's run is active, after a run that found a start's saved search unreadable (solve.continue tries it again), and on other grids. |
| `abortKeepsPaused` | boolean | required | True when solve.abort now would cancel only the search a sliding run made by a switch from a saved search that keeps every level (or, with SlidingOptions.relaxedFromWindow, from a search with a window), and leave the solve paused with that saved search (SlidingOptions.windowFromSaved): the run is active, its search carries such a saved search on, and that search is still saved as one, not yet deleted by the search made from it (SolveProgress.slideFreed, which a restart of the engine does not keep). What the run's end judges at the abort itself, read now: the saved search may be deleted between the two. False otherwise: solve.abort throws the solve away. |

Errors: `not_found`

### `solve.preview`

Turns the live preview of a problem's solve on or off: while it is on and a run is active, each solve.progress is followed by a solve.preview with where the pieces stand in an arrangement the search is looking at, when it has one (a sliding or stacking search, or a take-apart under way; the assembly search gives none). Off by default; it stays as set across runs, and a document that is replaced turns it off. Taking the pictures costs the search next to nothing.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `on` | boolean | required |  |

Result: [Empty](#empty)

Errors: `not_found`

### `solve.searchFolders`

The folders of the cache folder that hold this problem's searches: on the sliding grid one in slideFolder for each start whose search was saved there (paused, or saved as it ran), on the stacking grid its search's folder in panexFolder when it is there; none on the other grids. While a run that holds the problem's search folders is active (its own, or that of another problem whose searches go by the same name: a copy of it; decision 0035), also the folders that run uses, saved or not and made yet or not: a sliding run's search of each start from the moment that search begins (a Solve names none until its first start is found, moments on a sliding board), the folder a switch to newest moves only or to the relaxed puzzle is made in (`<search>.making`) while it is made, and the saved search a switch or the search made by one carries on from and may delete; a stacking run's one folder from the start. The answer changes as the run goes on (a start's search begins, a switch, a narrower key given up): ask again while it runs. The app names these folders after the puzzle in its cache manager (View ▸ Manage Cache and Autosave Files), and does not delete those in use without aborting the run.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |

Result:

| name | type | | description |
|---|---|---|---|
| `folders` | string[] | required | Full paths, sorted: the folder of each of `searches` (kept for the callers of before, to whom it named the saved searches alone: so it still does while no run holds the problem's folders). |
| `searches` | object[] | required | Each of `folders`, in the same order, with what the run under way does with it. |

`searches`:

| name | type | | description |
|---|---|---|---|
| `searches.folder` | string | required | Its full path. |
| `searches.inUse` | boolean | required | The run under way holds it and may read, write or delete it before it ends; it may not be made yet (a search held in memory so far, a switch's folder before its first file). Every folder named is in use while such a run is active, a saved search of the problem the run has not come to yet too (one solve of a problem at a time in its folders: decision 0035); none once it has ended. |
| `searches.offloaded` | string[] | required | The search's folders in offload folders (decision 0050), full paths, sorted, each named as the search's own folder: those its state names and, while in use, those the run under way moves its levels to; deleted with it. |

Errors: `not_found`

### `solve.exportPaused`

Writes a paused solve as a .slsolve file (the original's BTSOLVE2: the puzzle and the problem's number) to carry it on elsewhere. A stacking problem is paused when its search is saved (solve.status.savedSearch): the file carries the search, packed.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `path` | string | required |  |
| `withLevels` | boolean |  | A stacking search's saved levels go into the file too (default true): left out, the file is far smaller, but finding the path at the end takes longer. |

Result: [Empty](#empty)

Errors: `not_found`, `invalid_state`, `io_error`

### `solve.importPaused`

Opens a .slsolve file as a new, untitled document (the open one goes as with document.new); solve.continue on the problem carries the solve on. A stacking search it carries goes into its folder in the engine's panexFolder, replacing what was there; without a panexFolder such a file is refused (parse_error), and so is any import (invalid_state) while the open document is a stacking puzzle being solved, whose search would write the same folder as it stops.

Params:

| name | type | | description |
|---|---|---|---|
| `path` | string | required |  |

Result:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `document` | [Snapshot](#snapshot) | required |  |

Errors: `io_error`, `parse_error`, `invalid_state`

### event `solve.state`

A solve's state changed, as the engine's poll saw it: states a run passes through within one poll (50 ms) are skipped, the last state of a run (finished, paused, error, or idle after an abort) is always sent, and it comes before the document.changed that gives the run's end its revision. A client waits for that revision, not the state, before reloading the lists. The problems of a document that is replaced get a last 'idle' after the replacing call's reply.

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `state` | [SolveState](#solvestate) | required | decision 0004; 'stopping' is an active state with a stop requested (SolveProgress.stage). |

### event `solve.progress`

Where a running solve stands; at most four times a second, and once when a run ends (after its last solve.state). The live counters of the Solver card (assemblies, solutions, time) come from here.

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `state` | [SolveState](#solvestate) | required | decision 0004; 'stopping' is an active state with a stop requested (SolveProgress.stage). |
| `progress` | [SolveProgress](#solveprogress) | required |  |

### event `solve.solutionsAdded`

The saved solutions changed while solving (new ones, or the list thinned or re-sorted): page them again. At most four times a second, and once when the run ends; the last one of a run carries the final count. The counts are those at the time; the live counters are solve.progress's.

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `saved` | integer | required |  |
| `solutionsVersion` | [SolutionsVersion](#solutionsversion) | required | A counter the problem moves on every change of its saved list (a solution added, removed, re-sorted or edited), kept while the document is open: solution.page and solve.solutionsAdded carry it, so pages read at one value belong together and a client knows when to page again. |
| `assemblies` | integer | required |  |
| `solutions` | integer | required |  |

### event `solve.preview`

Where the pieces stand in an arrangement a running solve's search is looking at, for a live preview (solve.preview turns it on): after a solve.progress, at most four times a second. source 'search' is a sliding or stacking search's arrangement, 'takeApart' a position of a take-apart (only the pieces of the part it is taking apart are placed). The placements are a saved solution's assembly's (Placement.at where solution.get would put the piece); like pieces may swap places from one picture to the next.

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `source` | `"search"` \| `"takeApart"` | required |  |
| `placements` | [Placement](#placement)[] | required |  |

### event `solve.error`

A run ended in error.

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `failure` | [SolveFailure](#solvefailure) | required |  |

#### ProblemParam

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |

#### Launch

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `options` | [SolveOptions](#solveoptions) |  |  |

## Solutions

A problem's saved solutions: paged and sorted by the engine (a view: the stored order does not change), removed, taken apart afterwards, turned into shapes.

### `solution.page`

A slice of the saved solutions, sorted: list (the stored order), assembly (found order), level, moves or pieces (the original's sort buttons); descending sorts by the swapped comparison, so ties keep their order. With tilt, a slice of the assemblies kept of one of a tilted problem's other tilts (ProblemSummary.otherTilts) instead: rows without a disassembly, each id its place in that tilt's list (only solution.get with the same tilt takes it), in the order found (list, assembly) or by pieces; none for a tilt that holds no result. invalid_argument for level or moves with tilt, and for a tilt on a puzzle without a tray.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `tilt` | [TiltSlope](#tiltslope) |  |  |
| `sortBy` | `"list"` \| `"assembly"` \| `"level"` \| `"moves"` \| `"pieces"` |  |  |
| `descending` | boolean |  |  |
| `offset` | integer |  |  |
| `limit` | integer |  | Default 100. |

Result:

| name | type | | description |
|---|---|---|---|
| `total` | integer | required |  |
| `disassembled` | integer | required | The saved solutions with a disassembly (its moves or its level summary); the rest are assemblies only. |
| `offset` | integer | required |  |
| `solutionsVersion` | [SolutionsVersion](#solutionsversion) | required | A counter the problem moves on every change of its saved list (a solution added, removed, re-sorted or edited), kept while the document is open: solution.page and solve.solutionsAdded carry it, so pages read at one value belong together and a client knows when to page again. |
| `rows` | [SolutionRow](#solutionrow)[] | required |  |

Errors: `not_found`, `invalid_argument`

### `solution.get`

A solution: its row and the placement of every piece. With tilt, an assembly kept of one of a tilted problem's other tilts (its id from solution.page with the same tilt): the placements are of the pieces' shapes as they are now, in the grid of the board it was found on, and board is that board, the tray at the tilt with a custom placement at the assembly's shift, to draw it in and to give tray.set to use it.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `solution` | [SolutionId](#solutionid) | required | A saved solution, unique within its problem. |
| `tilt` | [TiltSlope](#tiltslope) |  |  |

Result:

| name | type | | description |
|---|---|---|---|
| `row` | [SolutionRow](#solutionrow) | required |  |
| `placements` | [Placement](#placement)[] | required |  |
| `board` | [Tray](#tray) |  | Only with tilt: the board the assembly lies on. |

Errors: `not_found`, `invalid_argument`

### `solution.delete`

Removes saved solutions: one, all before or after one (in the stored order), all without a disassembly, or all; or, with swaps2 and swaps3, all but the first of each group of solutions that are one another with one piece moved or two similar pieces swapped (swaps3: or three rearranged), as solution.swaps finds them, in the order sortBy and descending give (the first of each group in it stays). Those are worked out again on the list as it is (or taken from the last solution.swaps of the problem with the same limit and order, while the document's revision and the list's version are the ones it was found on), never taken from the caller, so a list that changed in between loses no solution it should keep. A list the engine holds no such groups for is compared in this call, however long it is, with no progress and no stop (the 83,442 assemblies of a box of 20 dominoes: 4 s by two pieces, 26 s by three): a client calls solution.swaps first and deletes when its groups have come. One undo step ("Remove assemblies"; "Remove swaps of 2 similar pieces", "Remove swaps of 2 or 3 similar pieces"); none when nothing goes. The problem's counts of assemblies and solutions stay.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `which` | `"one"` \| `"before"` \| `"after"` \| `"withoutDisassembly"` \| `"all"` \| `"swaps2"` \| `"swaps3"` | required |  |
| `solution` | [SolutionId](#solutionid) |  | Needed for one, before and after. |
| `sortBy` | `"list"` \| `"assembly"` \| `"level"` \| `"moves"` \| `"pieces"` |  | Only with swaps2 and swaps3 (invalid_argument with another which): the order the list is taken in, solution.page's; default list. |
| `descending` | boolean |  | Only with swaps2 and swaps3, as sortBy. |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_argument`, `invalid_state`, `unsupported`

### `solution.deleteDisassembly`

Drops the moves of one solution (or of all), keeping their level summary.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `solution` | [SolutionId](#solutionid) |  | Absent: every solution. |

Result: [Changed](#changed)

Errors: `not_found`, `invalid_state`

### `solution.toShapes`

Turns assemblies into new shapes (Convert assemblies to pieces), filtered, optionally added as pieces to a new or an existing problem.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `solution` | [SolutionId](#solutionid) |  | Absent: every saved solution. |
| `dropDisconnected` | boolean |  |  |
| `dropMirror` | boolean |  | Shapes whose symmetry contains a mirror. |
| `dropSymmetric` | boolean |  |  |
| `dropNonMillable` | boolean |  |  |
| `dropNonNotchable` | boolean |  |  |
| `dropIdentical` | boolean |  |  |
| `minCells` | integer |  |  |
| `maxCells` | integer |  |  |
| `addTo` | `"nothing"` \| `"newProblem"` \| `"problem"` |  |  |
| `target` | [ProblemId](#problemid) |  | For addTo problem. |
| `min` | integer |  |  |
| `max` | integer |  |  |

Result:

| name | type | | description |
|---|---|---|---|
| `shapes` | [ShapeId](#shapeid)[] | required |  |
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |

Errors: `not_found`, `invalid_argument`, `invalid_state`, `unsupported`

### `solution.analyse`

Takes saved assemblies apart afterwards (Add disassembly): all, the ones without the moves stored, or one. A job: returns at once, reports through events, stops with solution.analyseStop; the results go in when it ends (kept when stopped). Refused while the problem is being solved; while it runs, the document is frozen as while solving. When there is anything to take apart, it records an undo step named after the problem (edit.history: 'Take apart P1'), as a solve's run does (solve.start): edit.undo takes out the disassemblies it found; a document.changed that names nothing follows the reply for the step, another the results.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `which` | `"all"` \| `"missing"` \| `"one"` | required |  |
| `solution` | [SolutionId](#solutionid) |  | For one. |
| `solver` | [Solver](#solver) |  | Complete (ShapeLogic), or Fast (Crowell): Andrew Crowell's take-apart. |
| `rotations` | boolean |  | Try 90 degree turns. |
| `threads` | integer |  |  |

Result:

| name | type | | description |
|---|---|---|---|
| `total` | integer | required | Assemblies to take apart. |

Errors: `not_found`, `invalid_argument`, `invalid_state`, `unsupported`

### `solution.analyseStop`

Stops an analysis; what it finished is kept. Does not wait: solution.analyseEnded follows.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |

Result: [Empty](#empty)

Errors: `not_found`, `invalid_state`

### `solution.swaps`

The groups of saved solutions that are one another with one piece moved or two similar pieces swapped (limit 2), or with three rearranged too (limit 3), changing nothing: what solution.delete's swaps2 and swaps3 would remove. Two solutions are similar when one, turned by a symmetry the problem's solve drops copies by (the result's rotations; its mirrors where mirror images are dropped, by the stored Solver settings), has every piece but at most limit on the same cells, looking the same, as in the other; the pieces of one part are interchangeable, a piece placed in one and left out of the other never links them, a solution that no longer fits its pieces is alone, and similar solutions are joined through each other. The list is taken in the order sortBy and descending give (solution.page's); the first of each group in it stays. Every solution of a sliding or stacking puzzle, or of a problem without a result, is alone. A list whose work (comparisons: solutions x turns x sets of 1 to limit pieces) is above 10 million (0.1 to 0.2 s), or any with background, is compared as a job: the reply comes at once with job true and found null, solution.swapsProgress tells how far it is and solution.swapsEnded brings the groups; solution.swapsStop stops it. Else found holds them. Allowed while the problem's solve runs (the list as it is then). invalid_state while a job of the problem runs; unsupported for a list too long to compare (over 4 thousand million sets of pieces).

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `limit` | `2` \| `3` | required | How many pieces may differ. |
| `sortBy` | `"list"` \| `"assembly"` \| `"level"` \| `"moves"` \| `"pieces"` |  | The order the list is taken in, solution.page's; default list. |
| `descending` | boolean |  |  |
| `background` | boolean |  | A job whatever the work; default false. |

Result:

| name | type | | description |
|---|---|---|---|
| `job` | boolean | required | Compared as a job: solution.swapsEnded brings the groups. |
| `comparisons` | number | required | The work: the saved solutions times the turns times the sets of 1 to limit pieces. |
| `found` | SwapsFound or null | required | The groups; null for a job. |

Errors: `not_found`, `invalid_state`, `unsupported`

### `solution.swapsStop`

Stops the comparison of a problem's solutions that solution.swaps started as a job: solution.swapsEnded follows the reply at once, stopped, with no groups. Does not wait for the job's thread. invalid_state when no job of the problem runs (one that has ended was told by its solution.swapsEnded).

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |

Result: [Empty](#empty)

Errors: `not_found`, `invalid_state`

### `solution.analyseStatus`

Where an analysis stands.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |

Result: AnalyseProgress

Errors: `not_found`

### event `solution.analyseProgress`

An analysis's progress; at most four times a second.

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `total` | integer | required |  |
| `done` | integer | required |  |
| `separated` | integer | required |  |
| `stopped` | boolean | required | Ended before it was through (stopped, or by an internal error). |
| `failure` | string or null | required | What an internal error on the analysis's thread said; null otherwise. |

### event `solution.analyseEnded`

An analysis ended (through, stopped, or ended by an internal error: failure says what); its results are in the problem (document.changed follows). The problems of a document that is replaced get one with stopped true after the replacing call's reply.

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `total` | integer | required |  |
| `done` | integer | required |  |
| `separated` | integer | required |  |
| `stopped` | boolean | required | Ended before it was through (stopped, or by an internal error). |
| `failure` | string or null | required | What an internal error on the analysis's thread said; null otherwise. |

### event `solution.swapsProgress`

How far a comparison of a problem's solutions run as a job (solution.swaps) is; at most four times a second, and not at all for one that ends sooner.

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `limit` | integer | required | 2 or 3, as asked. |
| `progress` | number | required | 0 to 1. |

### event `solution.swapsEnded`

A comparison of a problem's solutions run as a job ended: found holds the groups, of the list as it was when solution.swaps was called (found.solutionsVersion), or it was stopped (solution.swapsStop, after whose reply it comes; the problem removed; the document replaced, after the replacing call's reply), or failed (failure says why).

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `limit` | integer | required | 2 or 3, as asked. |
| `stopped` | boolean | required |  |
| `failure` | string or null | required | Why there are no groups when it was not stopped (a list too long to compare, an internal error); null otherwise. |
| `found` | SwapsFound or null | required |  |

#### SolutionParam

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `solution` | [SolutionId](#solutionid) | required | A saved solution, unique within its problem. |
| `tilt` | [TiltSlope](#tiltslope) |  |  |

#### AnalyseProgress

| name | type | | description |
|---|---|---|---|
| `active` | boolean | required |  |
| `total` | integer | required |  |
| `done` | integer | required |  |
| `separated` | integer | required | Taken apart so far (the others do not come apart). |
| `stopped` | boolean | required | Ended before it was through (stopped, or by an internal error). |
| `failure` | string or null | required | What an internal error on the analysis's thread said; what was done before it stays. |
| `current` | [TakeApartProgress](#takeapartprogress) or null | required |  |

#### SwapsFound

The groups of similar saved solutions (solution.swaps).

| name | type | | description |
|---|---|---|---|
| `solutionsVersion` | [SolutionsVersion](#solutionsversion) | required | The list they are of. |
| `total` | integer | required | The saved solutions compared. |
| `remove` | integer | required | The solutions that would go: total less the groups. |
| `groups` | [SolutionId](#solutionid)[][] | required | Every saved solution, group by group, each group in the order asked and the groups by their first; a group's first stays. |
| `removed` | SwapRemoved[] | required | One for each solution that would go, in the order asked. |

#### SwapRemoved

Why a solution is in its group: it is like another solution of the group (the first, or one that leads there link by link), seen as it is or turned, but for one to limit pieces. No piece: the same solution turned, which a list saved with more copies kept than the stored Solver settings say can hold.

| name | type | | description |
|---|---|---|---|
| `solution` | [SolutionId](#solutionid) | required | A saved solution, unique within its problem. |
| `like` | [SolutionId](#solutionid) | required | A saved solution, unique within its problem. |
| `mirrored` | boolean | required | like is seen as in a mirror: turned by a mirror, or, a flat result (one cell thick on the cube grid), turned over. |
| `turned` | boolean | required | like is turned, not mirrored. |
| `pieces` | SwapPiece[] | required | The pieces of solution that lie otherwise, in the problem's piece order: one moved, two swapped, three rearranged. |

#### SwapPiece

| name | type | | description |
|---|---|---|---|
| `label` | string | required | The shape's label (S1...). |
| `name` | string | required | The shape's name; may be empty. |

#### AnalyseEvent

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `total` | integer | required |  |
| `done` | integer | required |  |
| `separated` | integer | required |  |
| `stopped` | boolean | required | Ended before it was through (stopped, or by an internal error). |
| `failure` | string or null | required | What an internal error on the analysis's thread said; null otherwise. |

## Playback

The disassembly player: a solution's pieces and their poses at any step (turns tumble about their pivots), as binary frames. A playback keeps copies of what it needs: it survives edits until closed or a new document.

### `playback.open`

Opens the playback of a saved solution. With its moves stored the poses follow the steps; without them (not taken apart, found not to come apart, or only the level summary kept) steps is 0 and every pose is the assembled one, so every solution is shown through one path.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `solution` | [SolutionId](#solutionid) | required | A saved solution, unique within its problem. |

Result:

| name | type | | description |
|---|---|---|---|
| `handle` | [PlaybackHandle](#playbackhandle) | required | A playback opened by playback.open. |
| `steps` | integer | required | Moves and turns: step 0 is assembled, 'steps' apart; 0 without a disassembly. |
| `movesText` | string or null | required | The level text; null without a disassembly. |
| `pieces` | object[] | required |  |

`pieces`:

| name | type | | description |
|---|---|---|---|
| `pieces.piece` | integer | required | The problem's piece number. |
| `pieces.part` | integer | required |  |
| `pieces.shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `pieces.name` | string | required | S1, or the shape's name, with ' #2' for the second piece of a part. |
| `pieces.orientation` | integer | required | The orientation of the piece's mesh (playback.mesh). |

Errors: `not_found`, `invalid_argument`, `unsupported`

### `playback.mesh`

The mesh of piece i (of playback.open's pieces) in its assembly orientation, centerd as the poses expect; in any style (wireframe pieces, showing through solid ones).

Params:

| name | type | | description |
|---|---|---|---|
| `handle` | [PlaybackHandle](#playbackhandle) | required | A playback opened by playback.open. |
| `piece` | integer | required | An index into pieces. |
| `style` | [MeshStyle](#meshstyle) |  | Default drawing. |

Result: [MeshFrame](#meshframe)

Errors: `not_found`, `invalid_argument`

### `playback.poses`

Every piece's pose at steps from 'from' to 'to' (default the whole disassembly), samplesPerStep samples a step (default 8), as a frame: step (f32 per sample), translation (f32, xyz per sample and piece), rotation (f32, quaternion xyzw), visible (u8, padded).

Params:

| name | type | | description |
|---|---|---|---|
| `handle` | [PlaybackHandle](#playbackhandle) | required | A playback opened by playback.open. |
| `from` | integer |  |  |
| `to` | integer |  |  |
| `samplesPerStep` | integer |  |  |

Result: Poses

Errors: `not_found`, `invalid_argument`, `internal`

### `playback.track`

The keyframes of an animation (the glTF export's sampler): time (f32 seconds per keyframe), translation, rotation, visible as playback.poses; forward, holds, and back again with reassemble.

Params:

| name | type | | description |
|---|---|---|---|
| `handle` | [PlaybackHandle](#playbackhandle) | required | A playback opened by playback.open. |
| `samplesPerStep` | integer |  |  |
| `secondsPerStep` | number |  |  |
| `reassemble` | boolean |  |  |

Result: Poses

Errors: `not_found`, `internal`

### `playback.close`

Closes a playback.

Params:

| name | type | | description |
|---|---|---|---|
| `handle` | [PlaybackHandle](#playbackhandle) | required | A playback opened by playback.open. |

Result: [Empty](#empty)

Errors: `not_found`

#### Poses

| name | type | | description |
|---|---|---|---|
| `samples` | integer | required |  |
| `pieces` | integer | required |  |
| `frame` | [Frame](#frame) | required |  |

## Explorers

The step-by-step explorers of the solver: the placements of each piece and the assembly search one step at a time (on an assembler of their own, never a solve's), and the take-apart's positions as a tree. Each works on a copy of the puzzle behind a handle, until closed or a new document. An assembly explorer's matrix is built on a thread of its own: explore.openAssembly answers at once, and explore.ready tells when the handle can be used.

### `explore.openAssembly`

Starts preparing an assembly search of a problem to explore (Prepare in the original): the reply gives the handle at once, and the matrix is built on a thread of the explorer's own, from a copy of the puzzle. explore.ready tells when the handle can be used, or why it cannot; explore.preparing tells how far the build is meanwhile; explore.close ends a build under way. Until explore.ready the handle's other methods answer invalid_state.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `solver` | [Solver](#solver) |  | Complete (ShapeLogic), or Fast (Crowell): Andrew Crowell's take-apart. |
| `keepMirrors` | boolean |  |  |
| `keepRotations` | boolean |  |  |
| `completeRotations` | boolean |  |  |
| `strictColors` | boolean |  |  |
| `reduce` | boolean |  | Default true. |

Result:

| name | type | | description |
|---|---|---|---|
| `handle` | [AssemblyExplorerHandle](#assemblyexplorerhandle) | required | An assembly explorer opened by explore.openAssembly. |
| `pieces` | integer | required |  |

Errors: `not_found`, `invalid_argument`, `unsupported`

### `explore.placements`

Every placement of a piece in the result, in the assembler's order.

Params:

| name | type | | description |
|---|---|---|---|
| `handle` | [AssemblyExplorerHandle](#assemblyexplorerhandle) | required | An assembly explorer opened by explore.openAssembly. |
| `piece` | integer | required |  |

Result:

| name | type | | description |
|---|---|---|---|
| `placements` | object[] | required |  |

`placements`:

| name | type | | description |
|---|---|---|---|
| `placements.transformation` | integer | required |  |
| `placements.at` | [Cell](#cell) | required | A cell [x, y, z] in the grid's own coordinates. |

Errors: `not_found`, `invalid_argument`, `unsupported`, `invalid_state`

### `explore.step`

Advances the search 'steps' steps (default 1) and returns the pieces placed now.

Params:

| name | type | | description |
|---|---|---|---|
| `handle` | [AssemblyExplorerHandle](#assemblyexplorerhandle) | required | An assembly explorer opened by explore.openAssembly. |
| `steps` | integer |  |  |

Result:

| name | type | | description |
|---|---|---|---|
| `finished` | number | required | How far the search is, 0 to 1. |
| `placements` | [Placement](#placement)[] | required |  |

Errors: `not_found`, `invalid_state`

### `explore.openMovements`

Opens the movement browser on a saved solution's assembly: the root position.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `solution` | [SolutionId](#solutionid) | required | A saved solution, unique within its problem. |
| `rotations` | boolean |  | The analysis also tries 90 degree turns. |

Result:

| name | type | | description |
|---|---|---|---|
| `handle` | [MovementExplorerHandle](#movementexplorerhandle) | required | A movement explorer opened by explore.openMovements. |
| `root` | [MovementNode](#movementnode) | required |  |
| `directions` | string[] | required | The grid's movement directions as labeled ('x', '-x', ...): direction d forward is label 2d, reversed 2d + 1. |
| `vectors` | [Cell](#cell)[] | required | Direction d's step in grid coordinates (reversed: negated), one per direction: what explore.findMatching's delta is one of (a label does not say how far a step goes: a prism's x step is 2). |

Errors: `not_found`, `unsupported`

### `explore.node`

A position of the tree.

Params:

| name | type | | description |
|---|---|---|---|
| `handle` | [MovementExplorerHandle](#movementexplorerhandle) | required | A movement explorer opened by explore.openMovements. |
| `node` | integer | required |  |

Result: [MovementNode](#movementnode)

Errors: `not_found`

### `explore.analyse`

Adds every position one move away from a node (Analyze); returns the new ones.

Params:

| name | type | | description |
|---|---|---|---|
| `handle` | [MovementExplorerHandle](#movementexplorerhandle) | required | A movement explorer opened by explore.openMovements. |
| `node` | integer | required |  |

Result:

| name | type | | description |
|---|---|---|---|
| `nodes` | [MovementNode](#movementnode)[] | required |  |

Errors: `not_found`

### `explore.addMove`

Adds the position where the given pieces moved one step in a direction (Add Movement), valid or not; returns it (or the child already there).

Params:

| name | type | | description |
|---|---|---|---|
| `handle` | [MovementExplorerHandle](#movementexplorerhandle) | required | A movement explorer opened by explore.openMovements. |
| `node` | integer | required |  |
| `pieces` | integer[] | required |  |
| `direction` | integer | required |  |
| `reverse` | boolean |  |  |

Result: [MovementNode](#movementnode)

Errors: `not_found`, `invalid_argument`

### `explore.findMatching`

The first valid move that moves a piece by a vector, taking as few others as needed; its position.

Params:

| name | type | | description |
|---|---|---|---|
| `handle` | [MovementExplorerHandle](#movementexplorerhandle) | required | A movement explorer opened by explore.openMovements. |
| `node` | integer | required |  |
| `piece` | integer | required |  |
| `delta` | [Cell](#cell) | required | A cell [x, y, z] in the grid's own coordinates. |

Result: [MovementNode](#movementnode)

Errors: `not_found`, `invalid_argument`

### `explore.prune`

Keeps only the path from the root to a node (Prune Tree).

Params:

| name | type | | description |
|---|---|---|---|
| `handle` | [MovementExplorerHandle](#movementexplorerhandle) | required | A movement explorer opened by explore.openMovements. |
| `node` | integer | required |  |

Result: [Empty](#empty)

Errors: `not_found`

### `explore.close`

Closes an explorer of either kind. An assembly explorer still being prepared is stopped: no explore.ready follows.

Params:

| name | type | | description |
|---|---|---|---|
| `handle` | [AssemblyExplorerHandle](#assemblyexplorerhandle) or [MovementExplorerHandle](#movementexplorerhandle) | required |  |

Result: [Empty](#empty)

Errors: `not_found`

### event `explore.preparing`

An assembly explorer's matrix is being built (explore.openAssembly): how far it is; at most four times a second, and not at all for a build that ends sooner.

| name | type | | description |
|---|---|---|---|
| `handle` | [AssemblyExplorerHandle](#assemblyexplorerhandle) | required | An assembly explorer opened by explore.openAssembly. |
| `reducing` | boolean | required | The matrix is built and being reduced. |
| `progress` | [PrepareProgress](#prepareprogress) | required |  |

### event `explore.ready`

An assembly explorer's preparation ended (explore.openAssembly). ready: the handle can be used. Not ready: the matrix could not be made (message says why: the pieces' units, a piece that fits nowhere) and the handle is closed. None for an explorer that was closed, or whose document was replaced, while it was prepared.

| name | type | | description |
|---|---|---|---|
| `handle` | [AssemblyExplorerHandle](#assemblyexplorerhandle) | required | An assembly explorer opened by explore.openAssembly. |
| `ready` | boolean | required |  |
| `placementsSupported` | boolean | required | The assembler has a placement browser (false when not ready). |
| `finished` | number | required | How far the search is, 0 to 1 (0 when not ready). |
| `message` | string or null | required | Why the explorer could not be prepared; null when ready. |

#### NodeParam

| name | type | | description |
|---|---|---|---|
| `handle` | [MovementExplorerHandle](#movementexplorerhandle) | required | A movement explorer opened by explore.openMovements. |
| `node` | integer | required |  |

## Exports

The STL export (deferred part 5; the original's File ▸ Export STL and Export Solution Pieces to STL, src/lib/stl*.cpp, cubemesh, minkmesh): each grid's mesher parameters, a shape's STL mesh for the dialog's preview with its volume, the STL file as bytes (the client writes it where its user chose), and the pieces of a solution's export with their file names. The cube, prism, rhombic and tetra-octa grids share six parameters (the cube grids' mesh comes from a table of chamfered corners, the others' from Minkowski sums with the Manifold library, seconds for large shapes in a release build), the sphere grid has eight. Allowed while solving: they only read shapes.

### `export.stlParameters`

The STL parameters of a grid, in order, as the original's export dialog showed them: name, kind of value, default, tooltip. The values of export.stlMesh and export.stl follow this order.

Params:

| name | type | | description |
|---|---|---|---|
| `grid` | [Grid](#grid) |  | Default: the document's. |

Result:

| name | type | | description |
|---|---|---|---|
| `parameters` | StlParameter[] | required |  |

### `export.stlMesh`

A shape's STL mesh for the parameter values, as a binary frame with the arrays of a MeshFrame (the export dialog's preview: the mesh before its coplanar faces are merged for the file), with the volume it encloses (the dialog's 'Volume: x cubic-units'). Refused with the original's words for a shape with variable cells, a value out of range, more than 6 recursions on the sphere grid (not a limit of the original: its mesh failed from 6 on), or a mesh that comes out faulty ('The generated mesh is faulty in some way, try to tweak the parameter').

Params:

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `parameters` | StlValues |  | One value per parameter of the document's grid, in export.stlParameters' order (another count: invalid_argument). Default: the defaults. |

Result:

| name | type | | description |
|---|---|---|---|
| `frame` | [Frame](#frame) | required |  |
| `triangles` | integer | required |  |
| `vertices` | integer | required |  |
| `lo` | number[] | required |  |
| `hi` | number[] | required |  |
| `hotspot` | [Cell](#cell) | required | A cell [x, y, z] in the grid's own coordinates. |
| `volume` | number | required | In cubic units of the unit size (the mesh's own units). |

Errors: `not_found`, `invalid_argument`

### `export.stl`

A shape's STL file, as a binary frame with one array, file (u8): the mesh for the parameter values with its coplanar faces merged and triangulated again, each face a fan of triangles, binary or text as the original wrote it. Refused as export.stlMesh.

Params:

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `parameters` | StlValues |  | One value per parameter of the document's grid, in export.stlParameters' order (another count: invalid_argument). Default: the defaults. |
| `binary` | boolean |  | Binary STL (the dialog's 'Binary STL'); default true. Otherwise text. |
| `name` | string |  | What the file says its solid is: the binary header (its first 80 bytes) or the text's 'solid' line; the original wrote the file's name there. Default empty. No control characters, at most 255 bytes. |

Result:

| name | type | | description |
|---|---|---|---|
| `frame` | [Frame](#frame) | required |  |

Errors: `not_found`, `invalid_argument`

### `export.solutionPieces`

What the original's Export Solution Pieces to STL writes for a saved solution: the distinct shapes its assembly places (not the problem's counts), in shape order, with how many copies and their file's name: the shape's name, or S<n> without one, every byte but ASCII letters, digits, '-' and '_' made '_', '-S<n>' added when an earlier piece's file has that name, then '.stl'. Allowed while solving.

Params:

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `solution` | [SolutionId](#solutionid) | required | A saved solution, unique within its problem. |

Result:

| name | type | | description |
|---|---|---|---|
| `pieces` | object[] | required |  |

`pieces`:

| name | type | | description |
|---|---|---|---|
| `pieces.shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `pieces.count` | integer | required |  |
| `pieces.fileName` | string | required |  |

Errors: `not_found`

### `export.stlFileNames`

The file names of shapes' STL files when several are exported together (File ▸ Export ▸ STL with several shapes, a file each in one folder), in the order given, named as export.solutionPieces names them: the shape's name, or S<n> without one, every byte but ASCII letters, digits, '-' and '_' made '_', '-S<n>' added when an earlier shape's file has that name, then '.stl'. Allowed while solving.

Params:

| name | type | | description |
|---|---|---|---|
| `shapes` | [ShapeId](#shapeid)[] | required |  |

Result:

| name | type | | description |
|---|---|---|---|
| `fileNames` | string[] | required |  |

Errors: `not_found`

#### StlParameter

One parameter of a grid's STL mesher (stlExporter_c's getParameterName, getParameterType, getParameter of a new exporter, getParameterTooltip).

| name | type | | description |
|---|---|---|---|
| `name` | string | required | The original's label: Unit Size, Unit Size Y, Unit Size Z, Bevel, Offset, Interior chamfers, then this core's Uniform bevels and Unit Beveled (the uniform mesher, both off by default); on the sphere grid Sphere radius, Connection radius, Curvature radius, Offset, Recursions, Inner radius, Hole diameter, Square Hole. |
| `type` | `"number"` \| `"positiveNumber"` \| `"positiveInteger"` \| `"switch"` | required | The field: any number, a number of 0 or more, a whole number of 0 or more, or a check box (1 on, 0 off). |
| `default` | number | required |  |
| `tooltip` | string | required |  |

## Merging puzzle files

Another puzzle file (B) merged into the open one (A): B is read into a side document that no window shows and that is never saved, the list of what differs is made (merge.plan), the choices tried (merge.preview, the dry run) and the merge made (merge.apply), one undo step, which edit.history names Merge “<name>”. The engine words every subject, detail, warning and summary; the page works nothing out (docs/PLAN_FINISHED/MERGE-PUZZLE-FILES-PLAN.md). A new document (document.new, open, openBytes, import, convertGrid, solve.importPaused) drops the side document and its list. The Play tab's games are compared and merged as the engine holds them (document.setPlayState): a page sends what it still holds back (its flush) before merge.plan and merge.apply.

### `merge.open`

Reads B, the other file, into the side document, in place of an earlier one (and its list): from its `path` (as document.open reads it; its last part, the name its words give it, held to `name`'s rules), or from its file's bytes in base64 (`data`) with the `name` its words give it. B is only read; it may be on another grid (merge.plan then answers with a refusal). Allowed while solving.

Params:

| name | type | | description |
|---|---|---|---|
| `path` | string |  |  |
| `data` | string |  | B's file's bytes, base64, with `name`; instead of `path`. |
| `name` | string |  | Only with `data`: B's file name as the words name it ("Bob.xmpuzzle"); at most 255 bytes, no control characters. |

Result:

| name | type | | description |
|---|---|---|---|
| `name` | string | required | B's file name, as the list's words give it: `path`'s last part, or `name`. |
| `grid` | [Grid](#grid) | required | The grid of a puzzle, fixed for its life. hexagonal (hexagonal prisms in rows) and cairo (prisms on the Cairo pentagonal tiling) are this program's own (file type numbers 7 and 8): assembled and taken apart, with movement checks derived from their cells (decision 0025). |
| `shapes` | integer | required |  |
| `problems` | integer | required |  |
| `solutions` | integer | required | The saved solutions of all of B's problems. |

Errors: `io_error`, `parse_error`, `invalid_argument`

### `merge.plan`

Makes the list of what differs between the open puzzle and B (merge.open), in place of an earlier one: one item for each part both have and for each part only one has, with its status, the choices it allows, the default one and what it needs. The list is of this revision of the document only: merge.apply refuses it once the document changed. Two puzzles on different grids, or with different trays, give a list with a `refusal` and no items. Refused while solving (a solve writes its problem): pause first; the list made before stays.

Params:

(none)

Result: MergePlan

Errors: `invalid_state`

### `merge.preview`

What merge.apply would do with these choices, changing nothing (the dry run): the choices with what a chosen item needs pulled in, the names B's parts get where this puzzle uses theirs, what of this puzzle would be replaced, and the summary line (which says whether the unrecognized data of either file is kept or left out, as `keepUnrecognized` has it). Allowed while solving.

Params:

| name | type | | description |
|---|---|---|---|
| `choices` | MergeChoiceList | required | The choices made, each item at most once; an item left out keeps its default (MergeItem.choice). Only items with choices, and only those choices: else invalid_argument. |
| `keepUnrecognized` | MergeKeepUnrecognized |  |  |

Result: MergePreview

Errors: `invalid_state`, `invalid_argument`

### `merge.apply`

Merges B into the open puzzle as merge.preview of the same choices shows it: what a chosen item needs comes with it, as the preview pulled it in, so the choices (and `keepUnrecognized`) sent to merge.preview are the ones to send here. One undo step, verified before it is kept (a mismatch puts everything back and is internal); then document.changed. A merge that changes nothing (B holds nothing this puzzle lacks, or every choice keeps this puzzle's) makes no step and keeps the revision. Refused while solving, and for a list made before the document last changed (make it again).

Params:

| name | type | | description |
|---|---|---|---|
| `choices` | MergeChoiceList | required | The choices made, each item at most once; an item left out keeps its default (MergeItem.choice). Only items with choices, and only those choices: else invalid_argument. |
| `keepUnrecognized` | MergeKeepUnrecognized |  |  |

Result: MergeOutcome

Errors: `invalid_state`, `invalid_argument`, `internal`

### `merge.close`

Drops the side document and its list (none open: nothing to do).

Params:

(none)

Result: [Empty](#empty)

### `merge.shapeMesh`

A shape of B as shape.mesh draws one of the open puzzle's: for the list's detail, beside A's (an item's `b`).

Params:

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | B's shape, by the side document's id (an item's `b`). |
| `style` | [MeshStyle](#meshstyle) |  | Default drawing. |
| `transformation` | integer |  | As shape.mesh's. |

Result: [MeshFrame](#meshframe)

Errors: `invalid_state`, `not_found`, `invalid_argument`

#### MergeUnrecognized

The data a file holds that this version of ShapeLogic does not read or use (written by another program that uses the .xmpuzzle format, such as BurrTools, or by a newer ShapeLogic), which it keeps and saves back unchanged.

| name | type | | description |
|---|---|---|---|
| `pieces` | integer | required | Each unknown attribute and each unknown element is one; 0: the file has none. |
| `text` | string | required | The pieces as XML in the elements they stand in (of those only the start and end tags, with a shape's or a problem's name and a comment with its label; each level indented two spaces): what a page shows as text. Empty with no pieces. |

#### MergeKeepUnrecognized

Whose unrecognized data (MergePlan.unrecognized) the merged puzzle keeps: `a` the open puzzle's (default true; false removes it, in the merge's step), `b` B's (default false; true brings it in where it stood: into the puzzle, the shapes and problems both have, and with the parts and solutions of B added, none twice).

| name | type | | description |
|---|---|---|---|
| `a` | boolean |  |  |
| `b` | boolean |  |  |

#### MergeSolutionCounts

The saved solutions of a matched problem with the same definition in both puzzles, by what the solver tells apart: only here, only there, in both; staleB those of B that no longer fit their pieces (found before the pieces were changed; a merge takes them as they are); fullerB those in both whose copy in B holds more of its take-apart (a merge keeps the fuller copy).

| name | type | | description |
|---|---|---|---|
| `onlyA` | integer | required |  |
| `onlyB` | integer | required |  |
| `common` | integer | required |  |
| `staleB` | integer | required |  |
| `fullerB` | integer | required |  |

#### MergeItem

One line of the list: a part both puzzles have, or one only one has.

| name | type | | description |
|---|---|---|---|
| `key` | integer | required | Names the item in its list (its place in `items`). |
| `section` | MergeSection | required | What an item is about. solutions (a matched problem's saved solutions and what its solve left), games (its game played by hand), settings (its stored Solver settings) and pausedSolves (its solve paused in either puzzle) belong to a problem's item (`parent`); other is no longer given (what a file holds that this version does not read is the list's `unrecognized`, which no item is about). |
| `status` | MergeStatus | required | How the two puzzles stand on an item: only the open one (A) has it, only B, both alike, both but differently. |
| `a` | [ShapeId](#shapeid) or [ColorId](#colorid) or [RodSetId](#rodsetid) or [ProblemId](#problemid) |  | The part in the open puzzle: a shape's, a color's, a rod set's or a problem's id (a problem's also on its solutions, game, settings and paused solve items); absent where it has none, and for pictures and the notes. |
| `b` | [ShapeId](#shapeid) or [ColorId](#colorid) or [RodSetId](#rodsetid) or [ProblemId](#problemid) |  | The part in B, by the side document's ids (merge.shapeMesh draws a shape of it), as `a`. |
| `parent` | integer |  | The problem item a solutions, game, settings or paused solve item belongs to. |
| `subject` | string | required | "Shape “Heart”", "Problem “Board 2”", "Color C3". |
| `detail` | string | required | "3 cells differ", "here 3, there 5; 2 in common"; may be empty. |
| `choices` | MergeChoice[] | required | The choices the item allows; empty when there is nothing to choose (an item only A has, an equal one, one that cannot be taken: its detail says why). |
| `choice` | MergeChoice | required | The default choice; keepA where there is none to make. |
| `needs` | integer[] | required | The items (keys) this one cannot be taken from B without: the shapes a problem names, the colors a shape's cells and a problem's rules use, the pictures a shape shows, a problem's rod set; only those this puzzle does not have the same. |
| `solutions` | MergeSolutionCounts |  | A solutions item of two problems with the same definition. |
| `warnings` | string[] | required |  |

#### MergePlan

The list of what differs. Items come in the order Colors, Pictures, Shapes, Rod sets, Problems (each followed by its settings, solutions, game and paused solve), Notes, so that an item comes after those it needs; within a section this puzzle's parts in its order, then those only B has in B's.

| name | type | | description |
|---|---|---|---|
| `revision` | [Revision](#revision) | required | The document's revision the list is of. |
| `otherName` | string | required | B's file name, as the words name it. |
| `refusal` | string |  | Why nothing can be merged (the grids or the trays differ); `items` is then empty. |
| `items` | MergeItem[] | required |  |
| `unrecognized` | object | required | What each file holds that this version does not read (`a` the open puzzle's, `b` B's): no item is about it; merge.preview and merge.apply keep the open puzzle's and leave out B's unless `keepUnrecognized` says otherwise. |

`unrecognized`:

| name | type | | description |
|---|---|---|---|
| `unrecognized.a` | MergeUnrecognized | required |  |
| `unrecognized.b` | MergeUnrecognized | required |  |

#### MergeCounts

What a merge adds, or replaces, by kind; takeAparts: the solutions both have that come in B's copy, which holds more of its take-apart (counted under added only).

| name | type | | description |
|---|---|---|---|
| `shapes` | integer | required |  |
| `colors` | integer | required |  |
| `pictures` | integer | required |  |
| `rodSets` | integer | required |  |
| `problems` | integer | required |  |
| `solutions` | integer | required |  |
| `takeAparts` | integer | required |  |
| `games` | integer | required |  |
| `notes` | integer | required |  |
| `settings` | integer | required |  |

#### MergePreview

What a merge with the choices would do.

| name | type | | description |
|---|---|---|---|
| `summary` | string | required | "Adds 3 shapes, 2 problems, 41 solutions; replaces 1 shape; leaves 2 differences as they are." |
| `choices` | MergeChoiceList | required | Every item with choices and its choice once the needs are resolved: the choices sent, the defaults of those not sent, and what a chosen item pulled in. |
| `pulledIn` | integer[] | required | The items taken though not chosen, because a chosen one needs them. |
| `names` | object[] | required | The name each part of B added under a name this puzzle uses gets. |
| `renames` | string[] | required | "Problem “Board 1” of Bob.xmpuzzle is added as “Board 1 (Bob)”". |
| `replaces` | string[] | required | What of this puzzle a takeB replaces, and what follows from it. |
| `differencesLeft` | integer | required | The different items left as this puzzle has them. |
| `added` | MergeCounts | required |  |
| `replaced` | MergeCounts | required |  |

`names`:

| name | type | | description |
|---|---|---|---|
| `names.item` | integer | required |  |
| `names.name` | string | required |  |

#### MergeOutcome

What merge.apply did.

| name | type | | description |
|---|---|---|---|
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |
| `changed` | boolean | required | False when the merge changed nothing: no undo step, the revision as it was. |
| `summary` | string | required | The preview's summary of the choices as resolved. |
| `added` | MergeCounts | required | As it was done (the preview's, but for the solutions in `notMerged`). |
| `replaced` | MergeCounts | required |  |
| `shapes` | [ShapeId](#shapeid)[] | required | The shapes added, in the order added. |
| `problems` | [ProblemId](#problemid)[] | required | The problems added, in the order added. |
| `solutions` | object[] | required | The solutions the merge brought, by problem (a problem added whole has all of its solutions here), in the list's order. |
| `games` | [ProblemId](#problemid)[] | required | The problems whose game played by hand the merge set (a problem added with its game among them): a page that holds the games reads them again (document.playStates). Undo of the merge gives back the games it replaced. |
| `notMerged` | integer | required | Solutions of B left out because they could not be told to fill the same cells over this puzzle's shapes. |
| `notes` | string[] | required | What the merge did that the list did not say: "Problem “Board 1”: the solve counted 5 solutions; the merge keeps 7". |

`solutions`:

| name | type | | description |
|---|---|---|---|
| `solutions.problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `solutions.solutions` | [SolutionId](#solutionid)[] | required |  |

## Types

### ShapeId

A shape, stable while the document is open.

string matching `^s[1-9][0-9]*$`

### ColorId

A constraint color.

string matching `^c[1-9][0-9]*$`

### ProblemId

A problem; also names its solve and its analysis.

string matching `^p[1-9][0-9]*$`

### RodSetId

A stacking puzzle's rod set (a board), stable while the document is open.

string matching `^r[1-9][0-9]*$`

### SolutionId

A saved solution, unique within its problem.

string matching `^sol[1-9][0-9]*$`

### PlaybackHandle

A playback opened by playback.open.

string matching `^pb[1-9][0-9]*$`

### AssemblyExplorerHandle

An assembly explorer opened by explore.openAssembly.

string matching `^ax[1-9][0-9]*$`

### MovementExplorerHandle

A movement explorer opened by explore.openMovements.

string matching `^mx[1-9][0-9]*$`

### Revision

The document's revision; every change increments it.

integer

### PlayGame

A problem's game played by hand (the Play tab's), as the page sends it (document.setPlayState) and the file keeps it (the problem's <play moves at>): the front end's text, which the engine only keeps and writes, at most 16 MiB with no control characters other than tab and line breaks, its CR LF and lone CR kept as LF (as a file read back gives them); its count of moves (those taken back with Undo among them) and the move the board shows, at most `moves`.

| name | type | | description |
|---|---|---|---|
| `text` | string | required |  |
| `moves` | integer | required |  |
| `at` | integer | required |  |

### PlayState

A problem's live game (document.playStates): PlayGame's fields, `moves` and `at` absent when not known (a game a file of v2.3 kept: its text alone), and `saved` when it is the game the file has (by text and count of moves; the move shown aside).

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `text` | string | required |  |
| `moves` | integer |  |  |
| `at` | integer |  |  |
| `saved` | boolean | required |  |

### SavedSolve

How document.save wrote a problem whose solve was running, or stood paused at the save point asked for: from the solve's save copy, taken while the run went on, never by pausing or stopping it. For the words of whoever saved. The document stays unsaved while such a run goes on (the file is behind it at once; document.changes says what the file holds of the solve), but for kind now.

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `kind` | `"move"` \| `"now"` \| `"savePoint"` \| `"beforeRun"` \| `"left"` | required | What the file holds of the solve. move: a sliding run that searches its starts, the solve as it stands with its search as of the last move it finished (move): the assembler's position, the starts still to search (the one under search first), the solutions, counts and moves' times so far; the search goes on, and saves itself in its folder at the end of the move under way, so that the folder holds it at least as far as the file says; the file opened later carries the search on from wherever its folder has got to. now: no run was active, the solve having paused at the save point asked for (solve.savePoint) and for nothing else: written as it stands, nothing behind (solve.continue then carries it on). savePoint: the solve as at its last pause or save point, where this run began: what the run has found since is not in the file. beforeRun: a stacking run, the problem as before the run; its search is the one in its folder (panexFolder), which a solve.continue of the file carries on while the folder is there. left: without the solve, the problem as it was before this Solve (with the results of an earlier solve where Solve had not dropped them yet), the run having no save point behind it yet, or being aborted; never a state solving without its position. |
| `move` | integer or null | required | Kind move: the last move the search under way had finished (0: none yet). Null while that search takes its saved search up (the file then holds the solve as the searches before it left it), and for the other kinds. |
| `ageMs` | integer | required | How long the run had been going, in milliseconds: for savePoint, beforeRun and left, how old what the file holds of the solve is; for move, the run's time, which the file's time used counts; 0 for now. |
| `assemblies` | integer | required | The assemblies the problem written counts (0 where it does not know). |
| `solutions` | integer | required | The solutions it counts (0 where it does not know). |
| `saved` | integer | required | The solutions in its list. |
| `why` | `"long"` \| `"unknown"` \| `"overran"` \| `"preparing"` \| `null` | required | Kind savePoint or left of an assembly run (classic, Crowell; on a sliding puzzle a run that does not search its starts, Assemble Only or a count): why the file holds no save point taken for the save, from the estimate the run's progress tells (savePointMs) as the copy was taken. long: a save point would have taken 3 minutes or more; unknown: how long one would take is not known yet (fewer than 5 take-aparts finished in the solve's runs since Solve, and some under way or waiting); overran: one was asked for (solve.savePoint) and is not reached yet; preparing: the run has not begun to search. Null for the other kinds, for a sliding run that searches its starts and a stacking run, for a run that is stopping, and where a save point would have taken under 3 minutes and none was asked for. |

### Changed

The result of a mutating call: the revision after it (unchanged when the call changed nothing).

| name | type | | description |
|---|---|---|---|
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |

### Empty

No result.

(none)

### Rgb

A color, #rrggbb (the engine writes lower case).

string matching `^#[0-9a-fA-F]{6}$`

### Cell

A cell [x, y, z] in the grid's own coordinates.

integer[]

### Size

A size [x, y, z].

integer[]

### Point2

A point [x, y] of a layer drawing, y up.

number[]

### Grid

The grid of a puzzle, fixed for its life. hexagonal (hexagonal prisms in rows) and cairo (prisms on the Cairo pentagonal tiling) are this program's own (file type numbers 7 and 8): assembled and taken apart, with movement checks derived from their cells (decision 0025).

`"bricks"` \| `"prisms"` \| `"spheres"` \| `"rhombic"` \| `"tetraOcta"` \| `"sliding"` \| `"stacking"` \| `"hexagonal"` \| `"cairo"`

### Solver

Complete (ShapeLogic), or Fast (Crowell): Andrew Crowell's take-apart.

`"classic"` \| `"crowell"`

### SlidingSolver

The one solver of sliding puzzles, the Sliding Puzzle Solver: no limit on the arrangements it visits (it keeps its older levels on disk and spreads each over threads), so it finds the fewest moves or proves there is no solution. The original's Fast and Deep solvers, which stopped at 250,000 and 1,000,000 arrangements, are not offered.

`"sliding"`

### StackingSolver

The Stacking Solver (the fewest rod transfers: the Panex search whenever the puzzle fits it, which pauses, carries on and saves itself, else a search of its own) or the Panex Solver (the Panex search alone, for rod sets with Panex columns; a puzzle it cannot take is refused with its reason).

`"stacking"` \| `"panex"`

### SolveState

decision 0004; 'stopping' is an active state with a stop requested (SolveProgress.stage).

`"idle"` \| `"preparing"` \| `"assembling"` \| `"draining"` \| `"paused"` \| `"finished"` \| `"error"`

### SolveStage

What a solve is doing; search is a sliding puzzle's search from a start to the goal, or a stacking puzzle's from its start stacking (SolveProgress.searched, searchDepth, searchTraced, panexSearch).

`"idle"` \| `"prepare"` \| `"reduce"` \| `"assemble"` \| `"disassemble"` \| `"stopping"` \| `"paused"` \| `"done"` \| `"error"` \| `"search"`

### ProblemState

What the problem holds of solving: nothing, a started solve (maybe paused), a finished one, or counts lost by an edit.

`"unsolved"` \| `"solving"` \| `"solved"` \| `"unknown"`

### CellState

`"fixed"` \| `"variable"`

### CellTool

The grid editor's tools; paint changes only the color of non-empty cells.

`"fixed"` \| `"variable"` \| `"erase"` \| `"paint"`

### Axes

Mirror or span axes.

`"x"` \| `"y"` \| `"z"`[]

### ShapeTask

A button of the tool tabs; what the numbered ones do depends on the grid (shape.taskSet gives each one's group and label).

`"nudge0"` \| `"nudge1"` \| `"nudge2"` \| `"nudge3"` \| `"nudge4"` \| `"nudge5"` \| `"rotate6"` \| `"rotate7"` \| `"rotate8"` \| `"rotate9"` \| `"rotate10"` \| `"rotate11"` \| `"flip12"` \| `"flip13"` \| `"flip14"` \| `"prune"` \| `"insideFixed"` \| `"outsideFixed"` \| `"insideVariable"` \| `"outsideVariable"` \| `"insideDecolor"` \| `"outsideDecolor"` \| `"double"` \| `"triple"` \| `"toOrigin"` \| `"center"` \| `"minimize"` \| `"nudge27"` \| `"nudge28"` \| `"nudge29"` \| `"nudge30"` \| `"nudge31"` \| `"nudge32"` \| `"fillHoles"` \| `"gridScale"`

### MeshStyle

The 3D view's bevelled cells, the same closed with the wire-frame faces flagged, flat faces with edge lines, the STL export's mesh at the view's own parameters, or the uniform mesher's solid (every edge of the piece chamfered to one width whatever its angle, concave edges too; neighboring cells joined by flat strips, so the checker alone shows the cells; closed; on the sphere grid the drawing mesh). The STL style is (the original's "Draw pieces like STL export": gap 0.02 and bevel 0.05 of a cell with the interior chamfers, the sphere grid's balls at two recursions; closed; the flat mesh where the mesher fails). The STL style's cell faces carry the checker flag, as the others', and bevels are flagged 16; the original drew it in one color. It is made with the Manifold library on the prism, rhombic and tetra-octa grids and takes a while for large shapes (seconds in a release build).

`"drawing"` \| `"wireframe"` \| `"flat"` \| `"stl"` \| `"uniform"`

### ChangeKind

`"shapes"` \| `"colors"` \| `"problems"` \| `"solutions"` \| `"notes"` \| `"rodSets"` \| `"tray"`

### DroppedResults

What an edit of shapes threw away of one problem's results (document.changed's dropped).

| name | type | | description |
|---|---|---|---|
| `problem` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `solutions` | integer | required | Saved solutions removed. |
| `paused` | boolean | required | A solve started and not finished (paused, or saved so in the file) was reset: the next Solve starts anew. |
| `ms` | integer | required | That solve's time spent, in milliseconds (0 when not paused). |
| `depth` | integer | required | That sliding or stacking search's depth in moves; 0 when unknown or not paused. |

### ChangeEntryKind

What an entry of document.changes is about: a file merged in (merge.apply), heading the lines of the solutions it brought that the saved file does not have; solutions the saved file does not have; what a solve found beside them; a solve that runs, a paused search and what carries it on, or a saved search that nothing in the document finds any more (one the saved file's paused solve alone finds, which Save would leave behind; one of a solve since undone); a game played by hand the file does not have, or the file's game set aside; solutions taken apart or their take-aparts removed; the file's solutions removed; a problem added, removed, or its definition (name, pieces, result, groups, color rules), its starts, goals or stacks, its stored Solver settings changed; a shape added, removed, or changed (cells, name, weight, color), its pictures, a board's border; a color added, removed or changed; the notes; the tray; the rod sets; a list in another order; whatever else the file holds; what opening the file dropped or converted (opened, of the subject "File": each loss of the open report, severity removed, its text the Repair's; each conversion and a BurrTools file, severity edit), listed until a save writes it.

`"merge"` \| `"solutions"` \| `"solve"` \| `"search"` \| `"game"` \| `"gameRemoved"` \| `"disassemblies"` \| `"solutionsRemoved"` \| `"problemAdded"` \| `"problemRemoved"` \| `"problem"` \| `"layout"` \| `"solverSettings"` \| `"shapeAdded"` \| `"shapeRemoved"` \| `"shape"` \| `"images"` \| `"border"` \| `"colorAdded"` \| `"colorRemoved"` \| `"color"` \| `"notes"` \| `"tray"` \| `"rodSets"` \| `"order"` \| `"other"` \| `"opened"`

### ChangeSeverity

What becomes of an entry of document.changes: lost, Don't Save throws away what took computing or playing (of a search entry: the saved search is left with nothing to carry it on, by Don't Save, by Save or by either: its text says which); removed, Save takes it out of the file; edit, an edit; minor, only an order or a number.

`"lost"` \| `"removed"` \| `"edit"` \| `"minor"`

### ChangeOrigin

What document.changes compares with: opened, the file as opened or last saved; new, a new, empty puzzle (the list is what was added); imported, another program's file (no ShapeLogic file holds it yet); converted, a puzzle converted to another grid (the file holds the puzzle it was); importedPaused, a paused solve file opened; rescued, the file a rescue copy was of, by the base the copy carried; rescuedUnknown, a rescue copy reopened without it: the changes are not known in detail (one entry says so).

`"opened"` \| `"new"` \| `"imported"` \| `"converted"` \| `"importedPaused"` \| `"rescued"` \| `"rescuedUnknown"`

### FileOrigin

Who wrote the file a document was opened from, by the version in it and what it holds (decision 0062): current, a release no newer than this one (its version is X.Y.Z), or a document no file was read for; newer, a later release (what this one does not know may be in it); olderShapeLogic, a ShapeLogic before 2.4 (version 1 or 2, with what only ShapeLogic writes); burrTools, BurrTools or a ShapeLogic before 2.1 that wrote what BurrTools writes.

`"current"` \| `"newer"` \| `"olderShapeLogic"` \| `"burrTools"`

### FirstSave

The question the first save over a file asks before it writes (the front end's): burrTools, a BurrTools file (or an early ShapeLogic's), which the save writes in ShapeLogic's format; newer, a newer version's file, which may lose what this version does not know.

`"burrTools"` \| `"newer"`

### RepairKind

What opening the file repaired (Repair): problems or shapes given the uid the file lacked; a sliding puzzle's starts held as cell colors (BurrTools' layout) made start marks; starts and goals on the shapes moved to their problems (an older layout); starts and goals on shapes no problem uses dropped; pictures missing from the file taken off their shapes; pictures the file holds taken off their shapes, broken (refused, a part shown that misses them, an attribute that cannot be read, past the most a stack holds); a tilted tray on a grid other than Brick dropped; a stacking puzzle's missing board added; a solve time given in seconds alone kept in milliseconds; a paused sliding search's moves listed without times; a paused solve's waiting entries without an assembly dropped, those that hold something else and those that hold nothing; a game played by hand longer than any game dropped; results at other tilts unreadable or given twice dropped; a problem's result or goal naming no shape cleared; data this version does not know dropped (a newer version's, counted by element or attribute); shapes fitted to the tray; a tray no shape fits dropped; sliding boards moved above the pieces; starts and goals of pieces moved past the 255th shape dropped; results at other tilts of a puzzle without a tray dropped.

`"problemUids"` \| `"shapeUids"` \| `"slideColorStarts"` \| `"shapeStarts"` \| `"shapeMarksDropped"` \| `"picturesDropped"` \| `"picturesLost"` \| `"trayOffGrid"` \| `"stackingBoard"` \| `"secondsOnly"` \| `"slideTimesPadded"` \| `"pendingDropped"` \| `"emptyPendingDropped"` \| `"gameDropped"` \| `"otherTiltsDropped"` \| `"shapeRefsCleared"` \| `"unknownDropped"` \| `"trayRefit"` \| `"trayDropped"` \| `"boardsMoved"` \| `"slideMarksLost"` \| `"otherTiltsCleared"`

### RepairClass

What a repair is: cleanup, the data was missing or broken and is now what the file should have held (nothing the file holds is lost: what is dropped is a reference to what the file does not have, or an entry that holds nothing); loss, something the file holds is dropped, which a save removes from the file; conversion, BurrTools' layout written in ShapeLogic's.

`"cleanup"` \| `"loss"` \| `"conversion"`

### Repair

One repair opening the file made (Document::openReport): the front end shows `text` and works nothing out.

| name | type | | description |
|---|---|---|---|
| `kind` | [RepairKind](#repairkind) | required | What opening the file repaired (Repair): problems or shapes given the uid the file lacked; a sliding puzzle's starts held as cell colors (BurrTools' layout) made start marks; starts and goals on the shapes moved to their problems (an older layout); starts and goals on shapes no problem uses dropped; pictures missing from the file taken off their shapes; pictures the file holds taken off their shapes, broken (refused, a part shown that misses them, an attribute that cannot be read, past the most a stack holds); a tilted tray on a grid other than Brick dropped; a stacking puzzle's missing board added; a solve time given in seconds alone kept in milliseconds; a paused sliding search's moves listed without times; a paused solve's waiting entries without an assembly dropped, those that hold something else and those that hold nothing; a game played by hand longer than any game dropped; results at other tilts unreadable or given twice dropped; a problem's result or goal naming no shape cleared; data this version does not know dropped (a newer version's, counted by element or attribute); shapes fitted to the tray; a tray no shape fits dropped; sliding boards moved above the pieces; starts and goals of pieces moved past the 255th shape dropped; results at other tilts of a puzzle without a tray dropped. |
| `cls` | [RepairClass](#repairclass) | required | What a repair is: cleanup, the data was missing or broken and is now what the file should have held (nothing the file holds is lost: what is dropped is a reference to what the file does not have, or an entry that holds nothing); loss, something the file holds is dropped, which a save removes from the file; conversion, BurrTools' layout written in ShapeLogic's. |
| `count` | integer | required | How many things it repaired (problems, shapes, boards, pieces of data); 1 for a repair that has no count. |
| `text` | string | required | What was repaired, a line without a final period ("2 problems given a uid"); a loss ends saying a save removes it from the file. |

### ChangeEntry

One line of document.changes: the front end shows `subject`: `text` and works nothing out. The ids are of the parts it is about that the document still has.

| name | type | | description |
|---|---|---|---|
| `kind` | [ChangeEntryKind](#changeentrykind) | required | What an entry of document.changes is about: a file merged in (merge.apply), heading the lines of the solutions it brought that the saved file does not have; solutions the saved file does not have; what a solve found beside them; a solve that runs, a paused search and what carries it on, or a saved search that nothing in the document finds any more (one the saved file's paused solve alone finds, which Save would leave behind; one of a solve since undone); a game played by hand the file does not have, or the file's game set aside; solutions taken apart or their take-aparts removed; the file's solutions removed; a problem added, removed, or its definition (name, pieces, result, groups, color rules), its starts, goals or stacks, its stored Solver settings changed; a shape added, removed, or changed (cells, name, weight, color), its pictures, a board's border; a color added, removed or changed; the notes; the tray; the rod sets; a list in another order; whatever else the file holds; what opening the file dropped or converted (opened, of the subject "File": each loss of the open report, severity removed, its text the Repair's; each conversion and a BurrTools file, severity edit), listed until a save writes it. |
| `severity` | [ChangeSeverity](#changeseverity) | required | What becomes of an entry of document.changes: lost, Don't Save throws away what took computing or playing (of a search entry: the saved search is left with nothing to carry it on, by Don't Save, by Save or by either: its text says which); removed, Save takes it out of the file; edit, an edit; minor, only an order or a number. |
| `subject` | string | required | What it is about, as the lists name it ("Problem “Board 1”", "Shape S3", "Notes"); of several entries made one, "12 shapes". At most 80 bytes. |
| `text` | string | required | What changed ("1 solution found (212 moves)", "cells and name changed"). At most 160 bytes. |
| `problem` | [ProblemId](#problemid) |  | A problem; also names its solve and its analysis. |
| `shape` | [ShapeId](#shapeid) |  | A shape, stable while the document is open. |
| `color` | [ColorId](#colorid) |  | A constraint color. |
| `edits` | integer |  | How many edits of the part can be undone back to the saved state; absent when none or not known. |
| `moves` | integer |  | A game's count of moves, when known. |
| `folders` | string[] |  | Of a search saved in the cache folders (a paused solve's, or one nothing in the document finds any more): its folders' full paths (those in the cache folder, then those in an offload folder). |
| `bytes` | integer |  | With `folders`: the bytes of their files. |

### UnsavedChanges

document.changes's answer: how the document differs from its saved state.

| name | type | | description |
|---|---|---|---|
| `revision` | [Revision](#revision) | required | The document's revision the answer is of. |
| `dirty` | boolean | required | The document has unsaved changes: the snapshot's `dirty` or `playUnsaved`. |
| `sameAsSaved` | boolean | required | Dirty, and nothing is listed: changes made and undone (an edit and its reverse; a solve undone, unless its saved search is still in the cache folders, which is a search entry). Never of a state no file holds (imported, converted, importedPaused). |
| `origin` | [ChangeOrigin](#changeorigin) | required | What document.changes compares with: opened, the file as opened or last saved; new, a new, empty puzzle (the list is what was added); imported, another program's file (no ShapeLogic file holds it yet); converted, a puzzle converted to another grid (the file holds the puzzle it was); importedPaused, a paused solve file opened; rescued, the file a rescue copy was of, by the base the copy carried; rescuedUnknown, a rescue copy reopened without it: the changes are not known in detail (one entry says so). |
| `entries` | [ChangeEntry](#changeentry)[] | required | At most the limit asked: the lost ones first (by problem), then the removed ones, the edits and the minor ones, each in the lists' order. |
| `more` | integer | required | How many entries the limit left out. |
| `moreLost` | integer | required | Of those, how many are lost. |

### SolutionsVersion

A counter the problem moves on every change of its saved list (a solution added, removed, re-sorted or edited), kept while the document is open: solution.page and solve.solutionsAdded carry it, so pages read at one value belong together and a client knows when to page again.

integer

### SortBy

Where a new solution goes in the saved list while solving: the original's sort-by choice.

`"unsorted"` \| `"moves"` \| `"level"` \| `"rotations"`

### ArrayRef

A typed array inside a binary frame, little-endian, its offset a multiple of 4.

| name | type | | description |
|---|---|---|---|
| `type` | `"f32"` \| `"u32"` \| `"i32"` \| `"u8"` | required |  |
| `offset` | integer | required |  |
| `length` | integer | required | Elements, not bytes. |

### Frame

A binary frame sent before the reply (decision 0012): its number, its size, and the arrays in it.

| name | type | | description |
|---|---|---|---|
| `frame` | integer | required |  |
| `bytes` | integer | required |  |
| `arrays` | map of [ArrayRef](#arrayref) | required |  |

### MeshFrame

A drawing mesh: arrays positions and normals (f32, xyz per vertex), indices (u32, three per triangle), and per triangle voxel (u32, the cell index x + X*(y + Y*z)), voxelFace (i32, its side, -1 for bevels and gaps), flags (u32, FaceFlag bits: 1 light checker color, 2 variable mark, 4 the variable marker face, 8 wire frame, 16 bevel, 32 gap, 128 inside), color (u8, color number, 0 none; padded), polygon (u32); edgeLines (f32, two points per line, flat style only); and imageUv (f32, two per vertex: where a vertex on a face looking up lies in the shape's picture, as fractions (s, t) across its part shown, s right and t down; -1, -1 elsewhere; empty for a shape without a picture, decision 0038).

| name | type | | description |
|---|---|---|---|
| `frame` | [Frame](#frame) | required |  |
| `triangles` | integer | required |  |
| `vertices` | integer | required |  |
| `lo` | number[] | required |  |
| `hi` | number[] | required |  |
| `hotspot` | [Cell](#cell) | required | The hotspot of the shape in the mesh's orientation, in grid coordinates: an assembly puts it on a Placement's cell, so the mesh is drawn moved by the cell minus the hotspot (in mesh units: the grid's cell spacing). |

### RodSet

A stacking puzzle's board: a row of rods and the rules of a move (the original's rod set; its fields as the Rods panel showed them).

| name | type | | description |
|---|---|---|---|
| `id` | [RodSetId](#rodsetid) | required | A stacking puzzle's rod set (a board), stable while the document is open. |
| `label` | string | required | R1, R2, ... by place (shown as 'R1 - name' with a name). |
| `name` | string | required |  |
| `rodCount` | integer | required | How many rods (the pocket column not counted). |
| `rods` | integer | required | The rods of a stack map: rodCount, and one more with the pocket column (the last; it stands left of rod 1). |
| `growHeight` | boolean | required | Grow to the height of all pieces: a rod holds every disc of the problem. |
| `definedHeight` | integer | required | Defined height: the discs a rod holds when it does not grow. |
| `sizeMatters` | boolean | required | Disc size matters - no large on small (equal sizes stack); Panex columns ignore it. |
| `distanceMatters` | boolean | required | Disc can only move over 1 rod: to a neighboring rod only. |
| `panexColumns` | boolean | required | Panex Style Columns: a disc of size s sits at most s places below the top, in any order; one disc more may wait raised into the bridge, blocking moves that pass over it. |
| `pocketColumn` | boolean | required | Add pocket column (with Panex columns): an extra rod beside rod 1 that holds any disc. |
| `pocketHeight` | integer | required | The discs the pocket column holds. |
| `outsideChannel` | boolean | required | Extra outside channel (with Panex columns and three rods or more): the first and last rods are joined outside the bridge. |

### DiscRef

One copy of a disc on a rod: the shape, and which of its copies (from 0).

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) or null | required | Null for a shape the file names that the puzzle does not have (only an edited file; setupError says so). |
| `instance` | integer | required |  |

### Stacks

Each rod of a stack map, its discs bottom to top; rods past the board's count are kept while they hold discs.

[DiscRef](#discref)[][]

### BoardLayout

Where the rods and the discs of a stacking stand (the original's layoutBoard), in cells: what the 3D view draws around the discs' meshes.

| name | type | | description |
|---|---|---|---|
| `spacing` | integer | required | The distance between neighboring rods. |
| `rodCount` | integer | required | The rods drawn, the pocket column included. |
| `rodHeight` | integer | required | The rods' drawn height. |
| `rodX` | integer[] | required | x of each rod, in the stack map's order (the pocket last, standing left of rod 1). |
| `rodHeights` | integer[] | required | The drawn height of each rod; the pocket column is shorter. |
| `panex` | boolean | required | Panex columns: drawn with a V that narrows to the bottom. |
| `pocket` | boolean | required | The last rod is the pocket column, drawn as a plain peg. |
| `maxSize` | integer | required | The largest disc size, so the V stays inside the rod spacing. |
| `discs` | object[] | required | Each disc of the problem (its pieces: parts, then copies) and the cell its hotspot (its center) stands on; null for a disc on no rod. Empty for a rod set drawn alone. |

`discs`:

| name | type | | description |
|---|---|---|---|
| `discs.shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `discs.instance` | integer | required |  |
| `discs.size` | integer | required |  |
| `discs.at` | [Cell](#cell) or null | required |  |

### ShapeSummary

| name | type | | description |
|---|---|---|---|
| `id` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `label` | string | required | S1, S2, ... by place; on a sliding puzzle B1, B2, ... for the start/goal shapes (boards) and S1, S2, ... for the pieces, each by place among its kind. |
| `name` | string | required | A start/goal shape's is the user's part: the board shows it, or 'Board n' while it is empty. |
| `size` | [Size](#size) | required | A size [x, y, z]. |
| `fixed` | integer | required |  |
| `variable` | integer | required |  |
| `weight` | integer | required |  |
| `color` | [Rgb](#rgb) or null | required | The shape's own color, or null for the default one. |
| `startGoal` | integer or null | required | A sliding puzzle's start/goal shape: its number n (sliding.json); null for any other shape. |
| `disc` | integer or null | required | A stacking puzzle's disc: its size, the radius, which the size rule compares (stacking.setDiscSize); null for any other shape. |
| `discColor` | [ColorId](#colorid) or null | required | A stacking puzzle's disc: the palette color of its first colored cell, which the 3D view draws the disc in (the original's diskTint); null for a disc without one, or for any other shape. |
| `images` | [ShapeImage](#shapeimage)[] | required | The pictures on the shape's top faces (sliding puzzles, shape.setImage and shape.setImages), the bottom one first, the later ones on top (decision 0047); all lie over the same box with the same turn. Empty for none. |
| `border` | [TrayBorder](#trayborder) or null | required | A sliding puzzle's board: the border of its tray (shape.setBorder, decision 0046); null for any other shape. |
| `board` | boolean | required | A Tilted Square puzzle's board (its first shape, label B): made from the tray, never edited. False for any other shape. |
| `fits` | boolean | required | A Tilted Square puzzle's piece: every cell of it lies on a whole cell of the board (a tray change can leave a piece that has no such place). True for the board and off such a puzzle. |

### BorderCorners

The outer corners of a tray's border: rounded, or square.

`"round"` \| `"sharp"`

### BorderMaterial

The surface of a tray's border: plain, a fine grain, or wood grain (light brown unless the border has a color or a picture of its own).

`"smooth"` \| `"textured"` \| `"wood"`

### BorderTitlePlace

Where a tray's title is written on its border: nowhere, along the rim's top edge (the board's far side) or along its bottom edge.

`"none"` \| `"top"` \| `"bottom"`

### TrayBorder

The border of a sliding puzzle's tray (decision 0046): the tray's body around its floor, a rim round the board's rectangle and the cells that are no floor. The views draw it when 'enabled'; the look is kept while it is off.

| name | type | | description |
|---|---|---|---|
| `enabled` | boolean | required |  |
| `corners` | [BorderCorners](#bordercorners) | required | The outer corners of a tray's border: rounded, or square. |
| `material` | [BorderMaterial](#bordermaterial) | required | The surface of a tray's border: plain, a fine grain, or wood grain (light brown unless the border has a color or a picture of its own). |
| `color` | [Rgb](#rgb) or null | required | The border's own color; null for the board's (the wood's with the wood material). |
| `thickness` | integer | required | The rim round the board's rectangle: 0 for thin (0.28 of a cell), else its width in voxels. |
| `titlePlace` | [BorderTitlePlace](#bordertitleplace) | required | Where a tray's title is written on its border: nowhere, along the rim's top edge (the board's far side) or along its bottom edge. |
| `title` | string | required | The tray's title, written on the rim where 'titlePlace' says (kept while it is 'none'); empty for none. |
| `images` | [ShapeImage](#shapeimage)[] | required | Pictures over the whole tray, the rim included, shown on the border only (shape.setImage or shape.setImages with 'border'), the bottom one first; empty for none. Their 'src' and 'turn' count: the views lay them over the tray's outer rectangle as it is now, and 'box' is the board's rectangle when they were applied. |

### ImageFit

How a picture was fitted to the shape when it was applied: cut to the rectangle's proportions, squashed to it, or sized and placed by hand (src is then whatever part the user chose).

`"crop"` \| `"stretch"` \| `"manual"`

### PixelRect

[x, y, width, height] in a picture's pixels, x to the right and y down from its top left corner. The sizes are at least 1; it may reach past the picture's edges (x or y below 0, or past its width or height: a picture smaller than its box, decision 0047) but always overlaps it.

integer[]

### ImageLayer

One picture of a stack for shape.setImages (decision 0047): new image bytes or one the puzzle has, its fit and the part shown.

| name | type | | description |
|---|---|---|---|
| `data` | string |  | The image file, base64. Give this or 'image'. |
| `image` | integer |  | A picture the puzzle has (ShapeImage.image). Give this or 'data'. |
| `fit` | [ImageFit](#imagefit) | required | How a picture was fitted to the shape when it was applied: cut to the rectangle's proportions, squashed to it, or sized and placed by hand (src is then whatever part the user chose). |
| `src` | [PixelRect](#pixelrect) | required | The part of the picture shown, in its pixels. |

### ShapeImage

A shape's picture (decision 0038). Seen from above, the part 'src' is laid over the cell rectangle 'box', turned by 'turn': q = M(turn) (u - 1/2, 1/2 - v), point = box corner + (q + 1/2) box size, for (u, v) in [0, 1] across src (u right, v down the picture). M(turn) is (turn mod 4) quarter turns counter-clockwise after a mirror in x when turn >= 4; turn 0 has the picture's top at the high-y side.

| name | type | | description |
|---|---|---|---|
| `image` | integer | required | The puzzle's picture (shape.imageData). |
| `hash` | string | required | Of the picture's file: the same hash, the same picture. |
| `width` | integer | required |  |
| `height` | integer | required |  |
| `fit` | [ImageFit](#imagefit) | required | How a picture was fitted to the shape when it was applied: cut to the rectangle's proportions, squashed to it, or sized and placed by hand (src is then whatever part the user chose). |
| `src` | [PixelRect](#pixelrect) | required | [x, y, width, height] in a picture's pixels, x to the right and y down from its top left corner. The sizes are at least 1; it may reach past the picture's edges (x or y below 0, or past its width or height: a picture smaller than its box, decision 0047) but always overlaps it. |
| `box` | integer[] | required | [x, y, width, height] in cells of the shape's own grid; it may reach outside the grid after a nudge. |
| `turn` | integer | required |  |

### Color

| name | type | | description |
|---|---|---|---|
| `id` | [ColorId](#colorid) | required | A constraint color. |
| `label` | string | required | C1, C2, ... by place. |
| `rgb` | [Rgb](#rgb) | required | A color, #rrggbb (the engine writes lower case). |

### ProblemSummary

| name | type | | description |
|---|---|---|---|
| `id` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `label` | string | required | P1, P2, ... by place. |
| `name` | string | required |  |
| `result` | [ShapeId](#shapeid) or null | required |  |
| `rodSet` | [RodSetId](#rodsetid) or null | required | A stacking problem's board (stacking.setProblemRodSet, the original's Set Start/Goal Rods); null for none and on other grids. |
| `pieces` | integer | required | The number of pieces (the parts' maxima summed). |
| `state` | [ProblemState](#problemstate) | required | What the problem holds of solving: nothing, a started solve (maybe paused), a finished one, or counts lost by an edit. |
| `solve` | [SolveState](#solvestate) | required | decision 0004; 'stopping' is an active state with a stop requested (SolveProgress.stage). |
| `analysing` | boolean | required |  |
| `assemblies` | integer or null | required | Assemblies found, when known. |
| `solutions` | integer or null | required | Solutions found, when known. |
| `saved` | integer | required | Saved solutions. |
| `timeMs` | integer or null | required | Time spent solving, when known. |
| `searched` | integer | required | How much the solves of the problem went through, kept with it in the file (the original's recordSearchStats): the assembler's search steps, a sliding solve's arrangements (every run of the solve: what SolveProgress.searched showed when its last run stopped; solve.start begins it at 0), a stacking search's stackings (found, for the Panex search); 0 when unknown. |
| `searchDepth` | integer | required | How many moves deep a sliding solve's searches went (the deepest), or a Panex search; 0 when unknown or for the other searches. |
| `triedApart` | integer | required | The assemblies the solves tried to take apart; 0 when unknown. |
| `slideGrid` | integer | required | The grid a sliding solve held its stops to (optimized paths: cells a side; SlidingOptions.optimizedPaths), kept with the problem in the file and dropped with its results: its solutions were found on that grid, so a shorter one may exist, and its 'no solution' proves nothing. 0 when every stop was searched. |
| `otherTilts` | [OtherTilt](#othertilt)[] | required | A Tilted Square puzzle's problem (decision 0056): the other tilts of the tray, straight and 1 down 1 over to 1 down 6 over without the tray's own, each with what trying the problem's pieces there found. Tried after a solve that ends finished (SolverSettings.otherTilts) or by tray.tiltsStart; dropped with the problem's solutions. Empty on a puzzle without a tray. |

### Snapshot

Everything a front end shows of the document's lists.

| name | type | | description |
|---|---|---|---|
| `revision` | [Revision](#revision) | required | The document's revision; every change increments it. |
| `dirty` | boolean | required | The document has changes its file does not hold: edits not undone, a solve's results, a save made while a solve ran on, a rescue copy reopened, an import or a conversion; and, from the open on, a file opened with something dropped (a loss among `repairs`) or converted, or a BurrTools file (`origin` burrTools), whose save rewrites the file: no undo clears that, a save does, and document.changes lists each (kind opened). Not for a document that stands for no file (document.open's `as` null, document.openBytes without a path). |
| `playUnsaved` | boolean | required | A live game of the Play tab differs from the file's (document.setPlayState): an unsaved change beside `dirty`, which the games never move. Every live game counts after a rescue copy is reopened (document.open's `dirty`). |
| `grid` | [Grid](#grid) | required | The grid of a puzzle, fixed for its life. hexagonal (hexagonal prisms in rows) and cairo (prisms on the Cairo pentagonal tiling) are this program's own (file type numbers 7 and 8): assembled and taken apart, with movement checks derived from their cells (decision 0025). |
| `path` | string or null | required | The file it was opened from or last saved to. |
| `notes` | string | required |  |
| `canUndo` | boolean | required |  |
| `canRedo` | boolean | required |  |
| `solving` | boolean | required | A solve or an analysis is active: shapes and lists are frozen (decision 0011). |
| `shapes` | [ShapeSummary](#shapesummary)[] | required |  |
| `colors` | [Color](#color)[] | required |  |
| `problems` | [ProblemSummary](#problemsummary)[] | required |  |
| `rodSets` | [RodSet](#rodset)[] | required | A stacking puzzle's boards (at least one); empty on other grids. |
| `tray` | [Tray](#tray) or null | required | A Tilted Square puzzle's tray (tray.json); null on any other puzzle. A puzzle with a tray is on the bricks grid. |
| `notice` | string |  | What opening the file changed, to tell the user (the original's load message). Only in the result of document.open, document.openBytes and solve.importPaused, and only when there is something to tell. |
| `origin` | [FileOrigin](#fileorigin) | required | Who wrote the file the document was opened from; current for a document no file was read for (new, imported, converted). |
| `fileVersion` | string or null | required | The file's version as written (cut to 32 bytes): the release that wrote it ("2.4.0"), or the format's mark alone ("1" or "2", as BurrTools and ShapeLogic before 2.4 wrote it); null for a document no file was read for. |
| `repairs` | [Repair](#repair)[] | required | What opening the file repaired, in the order of RepairKind, one entry a kind; empty when nothing needed it. It stays the same until another file is opened: a save does not clear it. |
| `saveOnOpen` | boolean | required | The front end saves the document at once, through its usual save: a ShapeLogic file of this version or an older one whose repairs are all cleanups. False with no repairs, a loss or a conversion, a newer or BurrTools file, a document that is not the file's own (document.open's `as`, `dirty` or `base`; document.openBytes without a path; an import) and after a save. |
| `firstSave` | [FirstSave](#firstsave) or null | required | What the first save over the document's file asks first (FirstSave): set as a BurrTools or a newer version's file opens, kept by document.convertGrid (Save writes over the file it was read from) and by a rescue copy reopened (its `base`, or document.open's `firstSave`); null once a save wrote, for a document that stands for no file (document.open's `as` null, openBytes without a path) and for any other. |

### TrayPlacement

How the grid is placed in a tilted tray: where the most cells are whole, or where the user put it.

`"best"` \| `"custom"`

### TiltSlope

One of the other tilts tried (decision 0056): straight (0 down 1 over) or 1 down 1 over to 1 down 6 over.

| name | type | | description |
|---|---|---|---|
| `down` | integer | required |  |
| `over` | integer | required |  |

### TiltState

Where a tilt of the other tilts stands: not tried; under way (or ended, its result not yet taken into the document); tried to the end, its assemblies the problem's (solution.page with tilt); begun and not finished (the try was stopped or failed on it), with what it found.

`"waiting"` \| `"running"` \| `"finished"` \| `"stopped"`

### OtherTilt

One of the other tilts of a tilted tray and what trying a problem's pieces there found (decision 0056): every board the tray gives at that slope (as tray.placements lists the tray's own), the problem solved on each, and the boards' assemblies as one list. An arrangement of the pieces that fits on several boards is one assembly: two are the same when one is the other moved by whole cells or turned by quarter turns in the tray's plane, and mirrored when the pieces may be turned over.

| name | type | | description |
|---|---|---|---|
| `down` | integer | required |  |
| `over` | integer | required |  |
| `degrees` | number | required | The turn of the grid at this tilt, atan2(down, over). |
| `state` | [TiltState](#tiltstate) | required | Where a tilt of the other tilts stands: not tried; under way (or ended, its result not yet taken into the document); tried to the end, its assemblies the problem's (solution.page with tilt); begun and not finished (the try was stopped or failed on it), with what it found. |
| `assemblies` | integer | required | The assemblies found so far; of a finished tilt with atLeast false, all there are: 0 says the pieces fit no placement of the grid at this tilt. |
| `atLeast` | boolean | required | The count may be short though the tilt is finished: more assemblies than are compared with one another were found (100,000), or the boards are not every one there is. A tilt that is not finished has found at least its count too. |
| `boards` | integer | required | The boards the tray gives at this tilt; 0 until the tilt is begun. |
| `tried` | integer | required | The boards tried to the end. |

### TraySettings

The settings of a tilted tray a client may give (tray.set, tray.preview, document.new): each over what the tray has, or for a new tray over the defaults (8 by 8, straight, strict, best placement). The tray is width by height squares: size sets both sides, and width or height given with it goes over it. The slope is down/over and is put in lowest terms (down 0 is a straight tray).

| name | type | | description |
|---|---|---|---|
| `size` | integer |  | Both of the tray's sides in cells: a square tray. |
| `width` | integer |  | The tray's side along x in cells. A smaller side keeps the walls still inside the tray. |
| `height` | integer |  | The tray's side along y in cells; as width. |
| `over` | integer |  |  |
| `down` | integer |  | At most over. |
| `allowance` | number |  | How far a cell may reach past the tray's edge or into a wall, in cell widths; 0 is strict. |
| `placement` | [TrayPlacement](#trayplacement) |  | How the grid is placed in a tilted tray: where the most cells are whole, or where the user put it. |
| `shiftX` | number |  | With the custom placement: where grid point (0, 0) lies in the tray. With the best placement it is worked out and what is given is ignored. |
| `shiftY` | number |  |  |

### Tray

A Tilted Square puzzle's tray (decision 0045): width by height straight unit squares (a square or any rectangle), some of them walls, with the cube grid turned inside it by atan2(down, over). The board (the puzzle's first shape) is the box of every cell that reaches into the tray; its whole cells are those within the allowance of an open square everywhere.

| name | type | | description |
|---|---|---|---|
| `width` | integer | required | The tray's side along x, in squares. |
| `height` | integer | required | The tray's side along y, in squares. |
| `over` | integer | required |  |
| `down` | integer | required |  |
| `allowance` | number | required |  |
| `placement` | [TrayPlacement](#trayplacement) | required | How the grid is placed in a tilted tray: where the most cells are whole, or where the user put it. |
| `shiftX` | number | required | The shift in use, whichever the placement, in its canonical form. |
| `shiftY` | number | required |  |
| `walls` | integer[][] | required | The tray's wall squares, [x, y] each, row by row. |
| `degrees` | number | required | The turn of the grid in the tray. |
| `whole` | integer | required | The board's whole cells. |
| `cut` | integer | required | The cells the tray's edge or a wall cuts. |
| `box` | integer[] | required | The board's size [x, y] in cells: every shape's. |
| `cells` | string | required | The board's cells row by row from y = 0, x * y characters: w whole, c cut, o outside the tray. |
| `corners` | [Point2](#point2)[] | required | The tray's corners (0, 0), (width, 0), (width, height), (0, height) in the board's grid (cell (x, y) is the unit square at (x, y), y up). |
| `wallPolygons` | [Point2](#point2)[][] | required | Each wall square's corners in the board's grid, in the order of walls. |

### ShapeInfo

A row of the status window.

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `fixed` | integer | required |  |
| `variable` | integer | required |  |
| `identicalMirror` | [ShapeId](#shapeid) or null | required | An earlier shape it is identical to, mirrors allowed. |
| `identicalShape` | [ShapeId](#shapeid) or null | required | ... in any orientation, not mirrored. |
| `identicalComplete` | [ShapeId](#shapeid) or null | required | ... colors included. |
| `connectedFace` | boolean | required |  |
| `connectedEdge` | boolean | required |  |
| `connectedCorner` | boolean | required |  |
| `holes2D` | boolean | required |  |
| `holes3D` | boolean | required |  |
| `notchable` | boolean or null | required | Cube grid only. |
| `millable` | boolean or null | required | Cube grid only. |
| `symmetry` | integer or null | required | The symmetry group number, when the grid's tables know it. |
| `statusLine` | string | required | The original's status line for the shape. |

### Part

| name | type | | description |
|---|---|---|---|
| `shape` | [ShapeId](#shapeid) | required | A shape, stable while the document is open. |
| `min` | integer | required |  |
| `max` | integer | required |  |
| `groups` | object[] | required |  |
| `required` | boolean | required | A sliding piece with a start or goal on the problem's start/goal shape: it stays in the problem (the range and all-pieces commands leave it). |
| `placed` | integer | required | A sliding piece's copies placed on the problem's start/goal shape, the more of its starts and its goals (0 on other grids): problem.setPieceCount refuses a minimum below it. |

`groups`:

| name | type | | description |
|---|---|---|---|
| `groups.group` | integer | required |  |
| `groups.count` | integer | required |  |

### SolverSettings

The Solver tab's settings stored with a problem (saved in the file, the original's names; the front end decides what they mean). Settings of other versions are kept as strings. These names are the file's and stay: SolveOptions uses the API's (deepSymmetry is completeRotations, strictColors is strictColors, justLevels is justLevels; nestedSlides, partialNested, verticalMoves, anyOrientation, mirroredOrientations, optimizedPaths, efficiency, relaxed, newestOnly and highMemory are sliding's nestedSlides, partialNested, verticalMoves, anyOrientation, mirroredOrientations, optimizedPaths, efficiency, relaxed, newestOnly and highMemory, a sliding puzzle's solverType, the original's fast, deep or full, is kept as stored and plays no part: there is one sliding solver). highMemory belongs to the stacking solvers too.

| name | type | | description |
|---|---|---|---|
| `disassemble` | boolean |  |  |
| `checkRotations` | boolean |  |  |
| `justCount` | boolean |  |  |
| `justLevels` | boolean |  |  |
| `deepSymmetry` | boolean |  |  |
| `keepMirrors` | boolean |  |  |
| `keepRotations` | boolean |  |  |
| `strictColors` | boolean |  |  |
| `nestedSlides` | boolean |  |  |
| `partialNested` | boolean |  |  |
| `verticalMoves` | boolean |  |  |
| `anyOrientation` | boolean |  |  |
| `mirroredOrientations` | boolean |  |  |
| `optimizedPaths` | boolean |  | Automatically use optimized paths (not in the original). |
| `efficiency` | boolean |  | A sliding puzzle's Efficiency mode (SlidingOptions.efficiency; not in the original): read as relaxed and newestOnly (see there). |
| `relaxed` | boolean |  | A sliding puzzle's search type Relaxed (SlidingOptions.relaxed; not in the original). |
| `newestOnly` | boolean |  | A sliding puzzle's search keeping only the newest moves from the first move (SlidingOptions.newestOnly; not in the original). |
| `highMemory` | boolean |  |  |
| `autosave` | boolean |  |  |
| `keepAssemblies` | boolean |  | Always show Assemblies (not in the original). |
| `flipPieces` | boolean |  | A Tilted Square puzzle: Pieces may be turned over (not in the original). |
| `otherTilts` | boolean |  | A Tilted Square puzzle: Also try other tilts (not in the original; decision 0056). The engine reads this one itself: when a solve of the problem ends finished, the pieces are tried at the other tilts of the tray (ProblemSummary.otherTilts) unless it is stored false. |
| `solverType` | string |  | classic, crowell (sliding: the original's fast, deep or full, kept as stored and not written). |
| `sortBy` | string |  | unsorted, moves, level, rotations. |
| *other* | string | | |

### ProblemDetail

| name | type | | description |
|---|---|---|---|
| `id` | [ProblemId](#problemid) | required | A problem; also names its solve and its analysis. |
| `label` | string | required |  |
| `name` | string | required |  |
| `result` | [ShapeId](#shapeid) or null | required |  |
| `rodSet` | [RodSetId](#rodsetid) or null | required | A stacking problem's board (stacking.setProblemRodSet, the original's Set Start/Goal Rods); null for none and on other grids. |
| `pieces` | integer | required |  |
| `state` | [ProblemState](#problemstate) | required | What the problem holds of solving: nothing, a started solve (maybe paused), a finished one, or counts lost by an edit. |
| `solve` | [SolveState](#solvestate) | required | decision 0004; 'stopping' is an active state with a stop requested (SolveProgress.stage). |
| `analysing` | boolean | required |  |
| `assemblies` | integer or null | required |  |
| `solutions` | integer or null | required |  |
| `saved` | integer | required |  |
| `timeMs` | integer or null | required |  |
| `searched` | integer | required |  |
| `searchDepth` | integer | required |  |
| `triedApart` | integer | required |  |
| `slideGrid` | integer | required |  |
| `otherTilts` | [OtherTilt](#othertilt)[] | required |  |
| `parts` | [Part](#part)[] | required |  |
| `colorRules` | object[] | required | The allowed pairs: a piece cell of color 'piece' may sit on a result cell of color 'result'. |
| `maxHoles` | integer or null | required |  |
| `savedPosition` | boolean | required | A paused search position is stored (solve.continue carries on from it). |
| `solverSettings` | [SolverSettings](#solversettings) | required |  |
| `stacks` | object or null | required | Null on other grids. |
| `slideForecast` | [SlideForecast](#slideforecast) or null | required | A sliding solve that is open (under way or paused, kept in the file): the forecast from the times of the moves its search has searched (runningMs 0; while it runs, solve.progress has the live one). Null when there are none, and once the solve is through. |

`colorRules`:

| name | type | | description |
|---|---|---|---|
| `colorRules.piece` | [ColorId](#colorid) | required | A constraint color. |
| `colorRules.result` | [ColorId](#colorid) | required | A constraint color. |

### FitStats

Whether the pieces can fill the result (the fit summary).

| name | type | | description |
|---|---|---|---|
| `verdict` | `"noResult"` \| `"fits"` \| `"tooLarge"` \| `"tooSmall"` | required |  |
| `resultMin` | integer | required | The result's fixed cells. |
| `resultMax` | integer | required | Fixed plus variable. |
| `piecesMin` | integer | required |  |
| `piecesMax` | integer | required |  |
| `cellsMin` | integer | required |  |
| `cellsMax` | integer | required |  |
| `holesMin` | integer | required |  |
| `holesMax` | integer | required |  |
| `maxHoles` | integer or null | required |  |
| `statusLine` | string | required |  |

### SolveOptions

What a solve does (the solve thread's flags); a missing field takes the engine's setting or the default.

| name | type | | description |
|---|---|---|---|
| `solver` | [Solver](#solver) |  | Complete (ShapeLogic), or Fast (Crowell): Andrew Crowell's take-apart. |
| `disassemble` | boolean |  | Take each assembly apart; only those that come apart are solutions. A solve with it is refused (unsupported) on a grid without a take-apart and on a puzzle with a tilted tray, whose pieces lie flat. |
| `checkRotations` | boolean |  | Try 90 degree turns while taking apart. |
| `justCount` | boolean |  | Count, keep no solutions. |
| `keepAssemblies` | boolean |  | With disassemble: also keep the assemblies that do not come apart, without a disassembly, after every solution. |
| `flipPieces` | boolean |  | A Tilted Square puzzle (a puzzle with a tray): the pieces may be turned over (default true). Off, each piece is placed only in the four quarter turns in the tray's plane, and the search runs without its symmetry breaker: assemblies that are one another turned are found each and left to the rotation filter. No part on other puzzles. |
| `justLevels` | boolean |  | Keep the level summary of each take-apart, not its moves. |
| `keepMirrors` | boolean |  |  |
| `keepRotations` | boolean |  |  |
| `completeRotations` | boolean |  | The thorough rotation check (the original's deep symmetry check). |
| `strictColors` | boolean |  |  |
| `reduce` | boolean |  | Drop placements that can never be part of an assembly first (default true). |
| `sortBy` | [SortBy](#sortby) |  | Where a new solution goes in the saved list while solving: the original's sort-by choice. |
| `keepAtMost` | integer |  | Keep at most this many solutions; 0 all (default 10). |
| `keepEach` | integer |  | Unsorted, keep every n-th (0 and 1: each). |
| `threads` | integer |  | Assembly and take-apart together; 0 every hardware thread. |
| `takeApartWorkers` | integer |  | 0 chooses. |
| `sliding` | [SlidingOptions](#slidingoptions) |  |  |
| `stacking` | [StackingOptions](#stackingoptions) |  |  |

### SlidingOptions

A sliding puzzle's search (the solve thread's sliding flags). A sliding solve always keeps mirrored and rotated starts and holds each piece to its start marks (the start locks), whatever the brick fields say; the color rules apply as on every grid; disassemble (the GUI's Find Solutions) searches each start to the goal; solver, checkRotations, justLevels and sortBy play no part (a path found goes at the end of the list). There is one sliding solver (engine.info's slidingSolvers), so there is none to choose. Where the search keeps its levels is the engine's setting (slideFolder, slideDiskGB).

| name | type | | description |
|---|---|---|---|
| `nestedSlides` | boolean |  | A piece may carry what is nested in its outline (Allow Nested Slides). |
| `partialNested` | boolean |  | And what is partly nested in it (Allow Partially Nested); implies nestedSlides. |
| `verticalMoves` | boolean |  | On a tray more than one layer deep, a piece may also move up and down (Allow Vertical Moves); off (the default), every piece stays in its layer. |
| `anyOrientation` | boolean |  | A piece with neither a start nor a goal on the board may be placed in any quarter turn in its layers (Allow any orientation for unplaced pieces); off (the default), every piece is placed as drawn. Either way a piece keeps its orientation as it slides, and a piece with a start or a goal keeps the one drawn. |
| `mirroredOrientations` | boolean |  | With anyOrientation, those pieces may also be placed as the mirror images of those turns: turned over, on a tray one layer deep (Include mirrored orientations). |
| `optimizedPaths` | boolean |  | Automatically use optimized paths: when the board fits a grid (sliding.gridAdvice), every piece stops only on it, blocks on its lines and smaller pieces at the offsets where pieces of their cells start or fill a goal or fit in a block's hole; pieces still pass through the cells between. The grid is worked out as each run begins and kept with the problem (ProblemSummary.slideGrid). A far smaller search that limits the search space: a path it finds is real but may have more than the fewest moves, and 'no solution' proves nothing (the note says so). Off (the default), every stop is searched; with no grid found, too. |
| `efficiency` | boolean |  | Efficiency mode, kept for older clients and problems saved with it (docs/SLIDE-EFFICIENCY-PLAN.md): the same as relaxed and newestOnly together where it applies, with nestedSlides and a grid (optimizedPaths): a window of 3 levels at each end, the relaxed puzzle in its ranked keys where the board has one. So it names the same saved searches as they do there, and those are found and carried on as they were. Without nested slides or a grid it plays no part, nor for a search that cannot go from both ends (where relaxed and newestOnly differ: newestOnly keeps a window of 4 for a full search). A problem saved with it on reads as relaxed and newestOnly where its search ran with nestedSlides on a grid (ProblemSummary.slideGrid, or sliding.gridAdvice's grid, above 1), relaxed kept even where the board has no relaxed puzzle (it names the search so), and as neither elsewhere. Off (the default), every search is as the other options say. |
| `windowFromSaved` | boolean |  | With newestOnly (or efficiency), at solve.continue: the switch to newest moves only (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md). A start whose search was saved keeping every level, from both ends (with these options but newestOnly off; with relaxed, also the board's own search, relaxed off), is carried on with a window of levels from the depth it reached, the search these options make of it: with relaxed the relaxed puzzle's where the board has one, else the board's own with a window of 3 (optimizedPaths) or 4 (a full search, SolveProgress.slideWindowEdge watching its edge) (sliding.resumeAdvice's carryOn tells which, with the levels it takes and the room it needs): where the board has the relaxed puzzle, the relaxed puzzle's search, each end's newest levels (the window's and, below them, the wall its first level is looked up in) written again in the relaxed puzzle's keys, the moves counted on from that depth (SolveProgress.slideCarriedFrom; docs/SLIDE-RELAXED-SWITCH-PLAN.md), so that the solution's note says the board's fewest moves are at least the moves where its ends met; else the window's levels written again in ranked keys, or hard links to the saved search's files. Refused before anything is written where the disk has no room for the levels written again. The saved search is left as it is through the switch, and deleted by the search made from it, with its files in the offload folder, once that search no longer needs it: at its first save after each of its ends has made a level since the switch (for the relaxed puzzle's search its first level, looked up in the levels taken along), the save whole on the disk first; or, where its two ends meet before that, once the path through their meeting is joined (a path that breaks the bound of the relaxed puzzle's search is refused with the saved search still there: solve.continue with Efficiency mode off then carries that one on), or earlier for a half of the path that stops for the disk (SolveProgress.slideFreed tells it, and the run's note; a folder that no longer holds that saved search as it was is kept, and the note says why). Until then solve.abort while such a run is under way cancels only the search made from it: the solve stays paused with that saved search (solve.status's abortKeepsPaused tells which an abort would do). Once it is deleted solve.abort throws the solve away as ever, and solve.continue with Efficiency mode off is refused (the search it would carry on is gone). A start whose Efficiency mode search was made so is carried on with this too, and so is one made before such a search was carried on as the relaxed puzzle's (sliding.resumeAdvice's savedAs window). A start with neither is refused before anything is searched: the run pauses, the solve's note says why, and the saved search is kept. Ignored without newestOnly or efficiency. |
| `freeDisk` | boolean |  | With windowFromSaved, at solve.continue: Free Disk and Continue (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md), the switch at the disk stop of a search that keeps every level. Where the disk of slideFolder has room for the switch beside the saved search, it is the switch as without this. Where it has not, but has once what the switch never reads of the saved search is gone, the saved search is cut first: its state written again naming only the levels the switch takes (written and synced before anything is deleted), then its visited sets and its older levels deleted, with their copies in the offload folder; then the switch is made. There is no way back to the saved search as it was: sliding.resumeAdvice's savedAs is cut from then on, solve.continue carries it on only with windowFromSaved and the options of a switch from it (with this or not), and solve.abort throws it away. Where even that leaves too little room, the run is refused with nothing deleted, and the note says why. solve.status's slideDiskStop (freeDisk, freeDiskRelaxed) and sliding.resumeAdvice's carry (freeDisk) tell beforehand which it would be. Where the relaxed puzzle's switch from a cut search cannot go on (its guard finds an arrangement, or the cut kept too few levels for its wall), the search is carried on as the board's own with the window instead, and the note says so. Ignored without windowFromSaved. |
| `relaxed` | boolean |  | The search type Relaxed (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, "The model"): with nestedSlides and a grid (optimizedPaths), the relaxed puzzle: a small piece alone in a cell of the grid counts as anywhere in it (about a third fewer arrangements); its path is replayed on the board, adding a move wherever a small piece must go to another stop, so a solution may have up to that many more moves than the fewest (the note says how many at most). Its keys are ranked. Part of which saved search a solve finds whenever it applies, whether or not the board has the relaxed puzzle: where it has none (no cell model, stops in a cell not one move apart, a goal of more than one arrangement and the like) the search is optimizedPaths' own, but named apart, as Efficiency mode named it, so a front end keeps this as it was on such a board. Without nested slides or a grid it plays no part, in the search or its name. Off (the default): the board's own puzzle. |
| `newestOnly` | boolean |  | Keep only the newest moves from the first move (the storage, docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, "The model"): with nestedSlides, a search from both ends keeps only its newest levels at each end, 3 on a grid (optimizedPaths), 4 for a full search (whose oldest level is the window's edge: SolveProgress.slideWindowEdge), and makes its path of two halves that join where the ends met: far less disk and the same moves, but a start with no solution may never end, and the path is two more small searches once the ends meet. A search that cannot go from both ends keeps every level whatever this says. With these options it names the search Free Disk and Continue makes at a disk stop (solve.status's slideDiskStop: freeDisk with relaxed as the search had it, freeDiskRelaxed with relaxed), so that search is carried on with it from then on. Off (the default): every level kept while the disk has room. |
| `relaxedFromWindow` | boolean |  | With relaxed (or efficiency), newestOnly and windowFromSaved, at solve.continue: the later relaxed switch (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, answer 2). A start whose search was saved with the window of these options but of the board's own puzzle (relaxed off: sliding.resumeAdvice's savedAs window) is carried on as the relaxed puzzle's from the depth it reached: each end's window levels written again in the relaxed puzzle's keys (one pass from ranked keys), the first level made at each end looked up in them, the moves counted on from that depth (SolveProgress.slideCarriedFrom), so that the note says the board's fewest moves are at least the moves where its ends met. Only on a board of 1 or 2 empty cells: on one of more it is refused before anything is written, the run pauses and the note says why (sliding.resumeAdvice's carryWhy says it beforehand); Abort, then Solve with relaxed, is the way there. The search it was made from is kept until each end of the search made has made a level, then deleted (SolveProgress.slideFreed, with its window); solve.abort until then cancels only the search made and keeps the solve paused (solve.status's abortKeepsPaused). Without it such a search is carried on as it is. Ignored without windowFromSaved and relaxed or efficiency. |
| `highMemory` | boolean |  | Hold up to half the machine's memory in arrangements, not about 2 GB (the original's Enable High Memory). The engine's searchMemoryGB setting decides the memory instead, so this plays no part. |

### SlideFreeDisk

What Free Disk and Continue (SlidingOptions.freeDisk) would do with a paused sliding search that keeps every level, worked out by the switch's own room check, nothing written: told at its disk stop (solve.status's slideDiskStop) and for Continue (sliding.resumeAdvice's carry).

| name | type | | description |
|---|---|---|---|
| `helps` | boolean | required | True when the switch has room, beside the saved search or once its cut has freed what the switch never reads: the run goes on. False: it is refused with nothing deleted. |
| `cuts` | boolean | required | True when the saved search is cut first, its files the switch never reads deleted (the disk has no room for the switch beside it), or was cut by an earlier run: there is no way back to it as it was. False: nothing of it is deleted before the switch (it is deleted by the search made from it once that no longer needs it, as after any switch). |
| `freesBytes` | integer | required | What the cut deletes on the disk of slideFolder: the saved search's visited sets and its levels below those the switch takes (their copies in the offload folder not counted). |
| `needBytes` | integer | required | What the switch needs on that disk: what it writes (nothing where it links the levels) and the first level the search made then makes. |
| `roomBytes` | integer | required | The room it has for that: beside the saved search, or with cuts once the cut has freed freesBytes (the disk the search may use: slideDiskGB, slideDiskPercent, slideMinFreeGB). helps is needBytes at most roomBytes; the room it lacks otherwise is the difference. |
| `window` | integer | required | The window of levels the search made by the switch keeps: 3 for a search with optimized paths (Efficiency mode's), 4 for a full search, whose oldest level is the window's edge (SolveProgress.slideWindowEdge). |

### StackingOptions

A stacking puzzle's search (the solve thread's stacking flags). A stacking solve has no assembler and no take-apart: one search from the start stacking to the goal, whose path is the one solution (its assembly the start stacking). disassemble (the GUI's Find Solutions) or justCount must be on; threads count; the brick fields play no part. solve.prepare is refused (unsupported), and so is solve.savePoint: the search saves itself. Where it is saved is the engine's setting (panexFolder, panexDiskGB).

| name | type | | description |
|---|---|---|---|
| `solver` | [StackingSolver](#stackingsolver) |  | Default: the Panex Solver for a problem on Panex columns, else the Stacking Solver (the original's menu offered only that one). |
| `highMemory` | boolean |  | Hold up to half the machine's memory in stackings (the original's Enable High Memory). The engine's searchMemoryGB setting decides the memory instead, so this plays no part. |
| `autosave` | boolean |  | The Panex search saves itself as it runs (default true): a minute in, then as often as saving costs it no more than about 2% of its time; off, only when it stops (the app leaves it on). |

### TakeApartProgress

One take-apart under way.

| name | type | | description |
|---|---|---|---|
| `elapsedMs` | integer | required |  |
| `pieces` | integer | required |  |
| `searchPieces` | integer | required |  |
| `separations` | integer | required |  |
| `depth` | integer | required |  |
| `level` | integer | required |  |
| `levelDone` | integer | required |  |
| `levelSize` | integer | required |  |
| `nextLevelSize` | integer | required |  |
| `nodes` | integer | required |  |
| `threads` | integer | required |  |

### PrepareProgress

How far the building of an assembler's matrix, or its reduce, is (solve.progress's prepare, explore.preparing). pass: the reduce's step, 0 while the matrix is built and while the reduce sweeps the columns, then the placement check's pass from 1. done of total: what this pass has checked (columns in pass 0, placements after); total can shrink as placements go. placements: the placements found so far (the build) or still left (the reduce); removed: what the reduce has removed so far. passMs: how long the pass under way has run.

| name | type | | description |
|---|---|---|---|
| `pass` | integer | required |  |
| `done` | integer | required |  |
| `total` | integer | required |  |
| `placements` | integer | required |  |
| `removed` | integer | required |  |
| `passMs` | integer | required |  |
| `passSecondsLeft` | number or null | required | The seconds the pass under way has still to go, from its pace so far; null in its first seconds. Rough: some columns and placements cost more than others, and the passes after it are not counted. |

### SolveProgress

| name | type | | description |
|---|---|---|---|
| `stage` | [SolveStage](#solvestage) | required | What a solve is doing; search is a sliding puzzle's search from a start to the goal, or a stacking puzzle's from its start stacking (SolveProgress.searched, searchDepth, searchTraced, panexSearch). |
| `elapsedMs` | integer | required |  |
| `usedMs` | integer | required | The problem's time used: this run's and the earlier runs' of a continued solve or a saved search. |
| `piece` | integer | required |  |
| `pieces` | integer | required |  |
| `prepare` | [PrepareProgress](#prepareprogress) or null | required | Stages prepare and reduce: how far they are, finer than piece of pieces (the reduce's piece can take minutes on a large board). pass: the reduce's step, 0 while it sweeps the columns (a cell every placement of a column fills belongs to no other column), then the placement check's pass from 1, which goes round again as long as its last pass removed a placement, so how many passes there will be is not known. done of total: what this pass has checked (columns in pass 0, placements after); total can shrink as placements go. placements: the placements found so far (prepare) or still left (reduce); removed: what the reduce has removed so far. passMs: how long the pass under way has run, passSecondsLeft how long it may still take. Null in the other stages. |
| `assemblyFraction` | number | required |  |
| `iterations` | integer | required |  |
| `assemblerThreads` | integer | required |  |
| `assemblies` | integer | required |  |
| `solutions` | integer | required |  |
| `disassembly` | boolean | required |  |
| `disasmCompleted` | integer | required |  |
| `disasmPending` | integer | required |  |
| `disasmWorkers` | integer | required |  |
| `savePointMs` | integer or null | required | An assembly run (classic, Crowell; on a sliding puzzle a run that does not search its starts, Assemble Only or a count) assembling or taking apart: about how long a save point asked now (solve.savePoint) would take to be reached, in milliseconds. The assembly search stops at once and what it handed over is taken apart, the take-aparts under way and those waiting, on the run's take-apart workers: each waiting at the mean time of the take-aparts finished in the solve's runs since Solve (a Continue keeps it), each under way at that mean less the time it has run but at least as long again as it has run (one that has outrun the mean is likely to run on). 0 with none under way or waiting, however few have finished, and for a run that takes nothing apart. Null while fewer than 5 take-aparts have finished in the solve's runs and some are under way or waiting, while it prepares or is stopping, on a sliding run that searches its starts and a stacking run, and with no run active. An estimate, not a bound: a take-apart can run far past it. A save writes an assembly solve as it stands only through a brief save point, under 3 minutes (document.save's SavedSolve.why says long otherwise). |
| `overall` | number | required | The whole solve, 0 to 1; never goes back during a run. A sliding puzzle's counts its starts searched through: a start still searched, or left for solve.continue by a pause, is not done. |
| `overallKnown` | boolean | required |  |
| `levelFraction` | number | required |  |
| `secondsLeft` | number or null | required |  |
| `activity` | string | required | The original's status text (empty in the search stage, which the original GUI told as 'Sliding search, N moves deep. Scanned N arrangements.', 'Panex search, N moves deep. Found N stackings.', 'Panex search, tracing the path. Traced N of M moves.' or 'Stacking search. Scanned N stackings.'). |
| `searched` | integer | required | A sliding solve: the arrangements its searches have visited, its runs before this one included (ProblemSummary.searched, which a run's end sets to it; a search carried on from its folder adds only what it visits now); the stacking search: the stackings it has searched (found, for the Panex search). |
| `searchDepth` | integer | required | How many moves deep a sliding solve's searches have gone, the deepest (0 before the first one's first level, and for the other searches); how many moves deep both ends of the Panex search are together. |
| `searchTraced` | integer | required | Once the ends of the Panex search have met: how many moves of the path are traced back (of searchDepth); 0 before. |
| `panexSearch` | boolean | required | The run is on the Panex search: the Panex Solver's, or the Stacking Solver's on a puzzle that search can hold. It saves itself as it pauses, and traces its path back once its ends meet (searchTraced). |
| `stopKind` | `"pause"` \| `"abort"` \| `null` | required | Stage stopping: what the stop was asked for, a pause (solve.pause, or solve.pauseAtLevelEnd once the level has ended: the solve is kept, to be continued) or an abort (solve.abort); null in every other stage. |
| `slideStop` | object or null | required |  |
| `atSavePoint` | boolean | required | Stage paused: the run paused at the save point asked for (solve.savePoint) and for no other reason, so the one who asked saves and carries it on (solve.continue). False when it paused for anything else meanwhile (solve.pause; a pause at the end of a level asked for, solve.pauseAtLevelEnd, taken there or still kept as the save point stopped the run: pausedAtLevelEnd; a slide search that ran out of disk), which is the user's to see, and in every other stage. |
| `pausedAtLevelEnd` | boolean | required | Stage paused: the sliding run paused at the end of the level its search was making, as solve.pauseAtLevelEnd asked, and for no other reason: solve.continue searches nothing again. atSavePoint is false then, so that whoever asked for a save point meanwhile (the autosave) does not carry on a solve the user paused. True as well of a run that a save point (solve.savePoint) stopped while the pause was still asked for (slidePauseAtEnd): asked as the search already stopped at a level's end for the save point, or waiting for the next start's search, which the save point did not let begin (the run paused between two starts); nothing is cut there either. False when it paused for anything else (solve.pause or solve.abort asked as well, even where the pause cut nothing; a slide search out of disk), where the search could not save itself as it stopped at the level's end (it is searched again from the first move, or from the last save made while it ran; atSavePoint is false too, the pause being the user's), and in every other stage. |
| `slideCanWait` | boolean | required | A sliding run: whether solve.pauseAtLevelEnd {on: true} would be taken now. True while its slide search makes levels with a save point at each one's end (a slideFolder set; not the search over text keys, nor a run that only counts its starts), from the moment the search tells its depth until the search of its start ends, the halves of a path (slideHalf) included, where slideMove is null, and a search that stops at a level's end for a save point (solve.savePoint) until it has saved itself (a pause asked then is that stop's). False while the run prepares, finds its next start, takes a saved search up or switches one, once it is stopping (a pause or an abort asked, or its pause at the level end taken), with no run active, and on other grids. |
| `slidePauseAtEnd` | boolean | required | A sliding run: a pause at the end of the level under way is asked for (solve.pauseAtLevelEnd): the search goes on, and pauses as the level ends, saved, with nothing to search again. It stays true while the run then stops there (stage stopping, stopKind pause); false once taken back, with no run active, and on other grids. Asked while the search already stops at a level's end for a save point (solve.savePoint) and saves itself, the pause is that stop's: the stage stays as it is told (searching) until the search is saved, then 'paused' follows with pausedAtLevelEnd. |
| `slideMove` | object or null | required | A sliding run whose slide search is making levels and timing them: the move under way (the API's level), what solve.pause now would lose and keep of it, and how long it has left (the Solver's Pause question); between two moves (part 0: the search saves itself, writes sets to the disk, waits for its offload folder) the move just made, then the one to come, with nothing to lose and no time left told. Null with no run active, on other grids, while the run prepares or finds its next start, while it takes a saved search up (slidePickingUp), in the halves of a path (slideHalf), whose moves are not timed, and once the search has stopped making levels (stage stopping while it saves itself: searchDepth is the move it stopped at the end of). Whether a pause could wait for the move's end, and is asked to, are slideCanWait and slidePauseAtEnd, told with or without a move; a pause at the level end (solve.pauseAtLevelEnd) asked or waiting now is taken at the end of move 'level', whatever the move's state. cut and part, not slidePhase, say where the move stands: slidePhase tells a later part's expansion as merging. |
| `slideForecast` | [SlideForecast](#slideforecast) or null | required | A sliding solve: the forecast from the times of the moves the slide search under way (or paused) has searched, and how long the move it is on has run. Null before a move is timed, and on other grids. |
| `slidePickingUp` | boolean | required | A sliding solve's run is taking up the search it saved (after solve.continue: its level files opened, the arrangements visited read back) and searches no move yet, so the forecast's move has not begun to run and no solve.preview comes. A few seconds: the level that waited to go among the arrangements visited is put there beside the first move, as that move's work (slideMove, slidePhase). Longer only for a search an earlier version saved without them, and for one switched to another search (slideRewrite). False otherwise. |
| `slidePickingUpMs` | integer | required | With slidePickingUp: how long the run has been taking its saved search up, in milliseconds. 0 otherwise. |
| `slidePhase` | object or null | required | A sliding solve: the part of the move under way that visits no arrangement, while one runs, so that searched stands still and no solve.preview comes meanwhile (deep in a big search, for many minutes at a move's end). part: visited (the move's arrangements all expanded, it waits for the older moves to go into the arrangements already seen, a merge on one thread, with nested slides), merging (what the move reached merged into the next move's level, less the levels before it, and written; in a move made in parts, a later part is told as merging from its start, its expansion included: slideMove.part and slideMove.cut say where the move stands), writing (levels in memory written to the disk to leave room for the next), saving (the search saved, so that a crash loses no more than this: autosave) goal (a move of the level reaches the goal, in a search from the start alone: the level is gone through again for its first arrangement that does, from which the path is read, so that every run gives the same path) or offloading (between two moves the disk of the engine's slideFolder is short of room, and the search waits for its old levels to be moved to slideOffloadFolder, which gives that room back; decision 0050; with slideOffloadWhenFull, an Efficiency mode search's window levels, decision 0054). done of total: arrangements for visited, merging and goal, bytes for writing, saving and offloading (total: what was to be moved as the part began; done: what has been moved since); total is known as the part begins and may shrink as a merge's stages come out smaller than they went in (goal ends before its total where the arrangement is found early). ms: how long the part has run. Null while the search expands a move, and on other grids. |
| `slideHalf` | object or null | required | A sliding solve whose search keeps a window of levels (SlidingOptions.efficiency), once its two ends have met: which half of the path it is making (first: from the start to the arrangement the ends met at; second: from it to the goal), each a search of its own of so many moves (0 where they are not known until it is searched: a half searched on the board where the relaxed puzzle's search met, which takes that many or more, or where a search carried on as the relaxed puzzle's met (slideCarriedFrom) fewer as well; and at such a meeting a half searched in the relaxed puzzle, which takes no more than its end's depth, maybe fewer), how deep that search has gone (both of its ends) and for how long it has run. searchDepth stays where the ends met meanwhile, and slidePhase and searched tell of the half's search. Null otherwise, and on other grids. |
| `slideCarriedFrom` | integer[] or null | required | A sliding solve whose search was carried on as the relaxed puzzle's from a saved search that keeps every level (SlidingOptions.efficiency with windowFromSaved, where sliding.resumeAdvice's carryOn is relaxed; docs/SLIDE-RELAXED-SWITCH-PLAN.md): how many moves deep the start end and the goal end of that saved search were, the move it was carried on from being their sum. Told once this run (or, while paused, the last run) has taken such a search up; null before, for any other search, after an abort or a refusal, and on other grids. |
| `slideRewrite` | object or null | required | While a sliding solve's run carries a saved search that keeps every level on in Efficiency mode and writes its newest levels again in the keys of the search it makes (carryOn relaxed or ranked; slidePickingUp is true meanwhile, and slidePhase merging tells the level's arrangements): the level under way, level of the start or goal end of the saved search, with written of levels written before it. Null otherwise. |
| `slideParts` | object or null | required | While a sliding solve's search makes the level under way in parts because the disk is short (every search's levels are made as the disk needs: at once while it has room, else in the fewest passes, at most 8, whose need fits the free space; docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, stage 1): which level of the start or goal end it is (its depth there), in how many parts, the space the disk had free as it began and what making it at once would need there (with what the search holds in memory, which a save writes). Each part works out the level's moves again, so the level takes about that many times as long; the levels, the solution and the saved search are those of a level made at once. Null otherwise, and on other grids. |
| `slideWindowEdge` | object or null | required | A sliding solve whose search keeps a window of 4 levels or more (the switch of a full search by Free Disk and Continue keeps 4; docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, answer 4): the window, and the one-way repeats found in its oldest level over the whole search (a search carried on counts on from its saved count), told as the search is taken up and after every level. 0 says no repeat reached the window's edge; above 0, older repeats may go unseen, so a start with no solution might not end (the moves found are right), and the solve's note says so at its end. Told while the run is under way and once it stopped; null for any other search, before such a search has begun in this run, and on other grids. |
| `slideFreed` | object or null | required | A sliding solve whose search was made by a switch to newest moves only from a saved search that keeps every level, or by the later relaxed switch from a search with a window (SlidingOptions.windowFromSaved, relaxedFromWindow), and has deleted that saved search, no longer needing it: the folder it was in and the bytes that freed on the disk (a file the search made holds a link to frees nothing). Told from the run that deleted it while the solve is carried on; null until then, for any other solve, where what was in the folder was kept (the run's note says why), after solve.abort and a new solve, and on other grids. |

### SlideForecast

How long a slide search will take to go deeper (the Solver's Performance Analysis): the time each move deep took, the rate the times grow at (the geometric mean of the newest five ratios of moves that took 20 ms or more), and from it every fifth move past the search's depth, eleven of them (the first multiple of 5 past it and the ten after: 58 deep, 60 to 110): the next move takes the last one's time times the growth, or as long as it has run when that is longer, each move after it the one before times the growth. Times are held to a thousand years.

| name | type | | description |
|---|---|---|---|
| `depth` | integer | required | The moves searched to (the times known). |
| `levelMs` | integer or null[] | required | How long each move took: entry k is move k + 1; null for a move not timed (searched before the times were kept: a paused solve opened from a file without them has its moves so, and the times go on from them). The growth and the estimates start once two moves in a row have been timed. |
| `runningMs` | integer | required | How long the move under way has run; 0 when none is. |
| `growth` | number or null | required | Each move's time over the one before; null when fewer than two measurable moves follow one another (then there are no estimates). |
| `estimates` | object[] | required |  |

`estimates`:

| name | type | | description |
|---|---|---|---|
| `estimates.depth` | integer | required | Moves deep: a multiple of 5. |
| `estimates.levelMs` | integer | required | How long that move will take. |
| `estimates.fromNowMs` | integer | required | How long until the search has searched that deep, from now. |

### SolveStats

The debug statistics panel.

| name | type | | description |
|---|---|---|---|
| `state` | [SolveState](#solvestate) | required | decision 0004; 'stopping' is an active state with a stop requested (SolveProgress.stage). |
| `solver` | [Solver](#solver) | required | Complete (ShapeLogic), or Fast (Crowell): Andrew Crowell's take-apart. |
| `disassemblyEnabled` | boolean | required |  |
| `rotationsEnabled` | boolean | required |  |
| `hardwareThreads` | integer | required |  |
| `assemblerThreads` | integer | required |  |
| `disasmWorkers` | integer | required |  |
| `assembliesFound` | integer | required |  |
| `solutionsFound` | integer | required |  |
| `inseparable` | integer | required |  |
| `iterations` | integer | required |  |
| `assemblyProgress` | number | required |  |
| `pending` | integer | required |  |
| `peakPending` | integer | required |  |
| `disasmCompleted` | integer | required |  |
| `elapsedMs` | integer | required |  |
| `prepareMs` | integer | required |  |
| `reduceMs` | integer | required |  |
| `assemblyMs` | integer | required |  |
| `disasmWorkMs` | integer | required |  |
| `linearSearchMs` | integer | required |  |
| `rotationSearchMs` | integer | required |  |
| `drainMs` | integer | required |  |
| `avgDisasmSeconds` | number | required |  |
| `running` | [TakeApartProgress](#takeapartprogress)[] | required |  |

### SolveFailure

Why a run ended in error.

| name | type | | description |
|---|---|---|---|
| `assembler` | `"tooManyUnits"` \| `"tooFewUnits"` \| `"cannotPlace"` \| `"cannotRestoreVersion"` \| `"cannotRestoreSyntax"` \| `"cannotRestoreInterrupted"` \| `"puzzleUnhandable"` \| `null` | required | The preparation's or the saved position's error; null for an internal error. |
| `param` | integer | required | The piece or number the error names. |
| `message` | string | required |  |
| `file` | string | required |  |
| `line` | integer | required |  |

### Placement

Where a piece is in an assembly.

| name | type | | description |
|---|---|---|---|
| `piece` | integer | required | The problem's piece number (pieces are numbered part by part). |
| `placed` | boolean | required |  |
| `transformation` | integer | required |  |
| `at` | [Cell](#cell) | required | A cell [x, y, z] in the grid's own coordinates. |

### SolutionRow

| name | type | | description |
|---|---|---|---|
| `id` | [SolutionId](#solutionid) | required | A saved solution, unique within its problem. |
| `index` | integer | required | Its place in the saved list. |
| `assembly` | integer | required | The assembly number (the original shows it plus one). |
| `solution` | integer | required | The solution number (0 without a disassembly). |
| `pieces` | integer | required | Pieces placed. |
| `disassembly` | `"tree"` \| `"summary"` \| `"none"` | required | The moves are stored; only the level summary; not taken apart (or found not to come apart). |
| `moves` | integer or null | required | A stacking solution's: its rod transfers (each three frames of its path), as the original counted them; steps and movesText the same. |
| `rotations` | integer or null | required |  |
| `steps` | integer or null | required | Moves plus rotations. |
| `movesText` | string or null | required | The level text, e.g. 3.1.1. |

### MovementNode

A position of a movement explorer's tree.

| name | type | | description |
|---|---|---|---|
| `node` | integer | required |  |
| `parent` | integer | required | The root is its own parent. |
| `label` | string | required | The direction and the pieces moved, e.g. 'x: S1, S2.2'; empty for the root. |
| `pieces` | object[] | required |  |
| `children` | integer[] | required |  |

`pieces`:

| name | type | | description |
|---|---|---|---|
| `pieces.piece` | integer | required |  |
| `pieces.at` | [Cell](#cell) | required | A cell [x, y, z] in the grid's own coordinates. |
