# Architecture

What exists, and the rules that keep it right. Each module has a map (one
line per file: what it is for) and its rules (invariants, threads, file
formats, what must stay identical with the original), with the decisions
that govern it. Read the sections of the modules a piece of work changes
(AGENTS.md); the history is in docs/PLAN_FINISHED/PLAN.md, docs/PLAN_FINISHED/FRONTEND-PLAN.md,
docs/PLAN_FINISHED/DEFERRED-PLAN.md and docs/handoff/.

A map is a list under a line "Files in `<dir>/`:", one item per file or
group of files (`x.{h,cpp}`), each one line. `tests/docs/test_architecture_map.py`
(ctest `architecture-map`, and the web unit test `architecture-map.test.ts`)
fails when a source file (`.h`, `.cpp`, `.ts`, `.html`, `.css` under
`core/`, `engine/`, `cli/`, `python/src/`, `web/src/`) has no map line, when
a map line names a path that does not exist, and when the lines besides the
map pass 500. A new file costs a map line; a new invariant goes into its
module's rules, shortly. No prose sections, no stage labels.

## Big picture

```
 web front end (web/: Electron + TypeScript + three.js; the client, the shell, the 3D view)
        │  JSON-RPC 2.0 over stdio, binary frames for meshes   (decisions 0003, 0012)
        ▼
 shapelogic_engine  (engine/)        shapelogic_cli  (cli/, burrTxt-compatible)    shapelogic  (python/, the Python module)
        │                         │                                                       │
        └──────────┬──────────────┴───────────────────────────────────────────────────────┘
                   ▼
            libsl_core (core/)
   app     Document, undo/redo, editing commands, queries, playback, explorers
   solve   assemblers, take-apart, rotation rules, slide and stacking searches, SolveSession
   mesh    half-edge meshes, drawing and STL meshes for all grids
   io      XML, gzip, .xmpuzzle reader/writer, paused solves, imports
   model   Puzzle, Problem, Assembly, Disassembly, Solution, sliding, stacking, tilted trays
   grid    grid types, voxel spaces, symmetry tables
   base    StopToken, SolveState, Result/Error, SL_ASSERT, thread pool
```

Dependencies point downwards only: `app` may use everything below it, `base`
uses nothing. `core/` has no UI, does not print, has no global state (but
the sphere grid's registry of symmetry lists, decision 0020) and reads no
environment variable (`base/system.h`'s `userCacheDirectory()` does, for the
programs: nothing in the core calls it).

## Directory layout

| Path | Contents |
|---|---|
| `core/shapelogic/<module>/` | the library, headers and sources together; include as `"shapelogic/<module>/x.h"` |
| `engine/` | `shapelogic_engine`: JSON-RPC 2.0 over stdio around one `Document` (decision 0012); `sl_engine`, the same as a library for the unit tests; the WebAssembly build for the site's demo |
| `cli/` | `shapelogic_cli`: the original's burrTxt (the same options and text, `--json`) and burrTxt2's solve-and-save mode (`--save`); `--merge`, two puzzle files merged |
| `python/` | `shapelogic`, the Python module (pybind11, decision 0018): `src/` the bindings, `tests/` its tests, `pyproject.toml` its wheel; see `python/README.md` |
| `api/` | the JSON Schema of the engine's methods and events, its validator (`apischema.py`) and the generator of `docs/API.md`; see `api/README.md` |
| `web/` | the front end (decision 0013): `src/` (the map below), `tools/` (the API types' generator, packaging, the demo's build, the recorded sessions, the challenge's puzzle files and rules snapshots: `challenge-puzzle.ts`, `challenge-snapshot.ts`, its looks' pictures: `challenge-look.ts`, and the `/challenge/` pages' board pictures, each board's goal and start: `challenge-goals.ts`, how long its rules take to replay a game: `challenge-replay-time.ts`, and its page's build: `build-challenge.ts` over `challenge.vite.config.ts`, its inputs in `inputs-hash.ts`; `challenge-api-server.ts`, the API its specs call: `wrangler dev --local` with a scratch state; `challenge-seed.ts`, three solves of the test challenge put into a local API's D1 and R2: `just challenge-seed`), `fake-engine/` (recorded sessions replayed as a transport), `tests/` (unit, engine, e2e, docs; `challenge/`, the test challenge's puzzle file and the page's specs, `drag.ts` their drags, `leaderboard.html` the site's leaderboard markup the leaderboard spec fills, `playwright.challenge.config.ts`); see `web/README.md`; Node 22, the packages pinned in `web/package.json` (three.js 0.186.1, Playwright 1.64.0, gltf-validator for the tests) |
| `site/challenge-api/` | the website challenge's API, a Cloudflare Worker on `api.shapelogic.xyz` (decision 0052; `README.md` there: the API, local runs, the data, go-live): `src/index.ts` (the router, CORS, errors as JSON), `solves.ts` (a start token; a solve verified with `web/src/challenge/solve-format.ts` and stored: the index in D1, the record in R2; a solve's name), `leaderboard.ts` (the ranked reads: the pages there are, every challenge's first rows in one reply, a rank, a stored record; what each may cost in rows of D1: kept under its leaderboard's version, a minute behind at most), `tokens.ts` (the HMAC start and edit tokens, the solves' ids, a resend key's hash), `http.ts` (JSON replies, a body read with its bytes counted, the rate limiters' key), `env.ts` (the bindings and the Worker's own limits), `warmup.ts` (a made-up game of every board verified when an isolate starts); `migrations/` (the D1 schema: `0001_solves.sql` the index, `0002_boards.sql` the counts triggers keep of it, a leaderboard's total and version and its tally by moves, `0003_rank_by_date.sql` the rank index: moves, then the earlier solve); `wrangler.jsonc` (the bindings; no secret); `test/` (Vitest inside workerd with a local D1 and R2: `just challenge-api-test`; `cpu/`, the measuring Worker and its records; `meter.ts`, a D1 binding that counts the rows a request read); `scripts/` (`cpu.ts`: `just challenge-api-cpu`, the CPU a record costs against the free plan's 10 ms; `hide.ts`: `just challenge-hide`; `backup.ts`: `just challenge-backup`, the whole D1 as SQL and every record from R2, kept in `backups/production/database/` beside the repo before any change to the live data; `export.ts`: `just challenge-export`, the solves for research, the index from D1 and each record through the public API, as `solves.jsonl` and `summary.csv`, written by `export-data.ts`, which `test/export.test.ts` checks inside workerd and `web/tests/challenge/export.spec.ts` runs against the specs' local API; `smoke.ts`: `just challenge-smoke`, the live API checked from outside after a deploy with requests it refuses or only reads, paced under the zone's rate limiting rule) |
| `tests/unit/<module>/` | Catch2 tests, one binary `sl_tests` (`app`, `base`, `engine`, `grid`, `io`, `mesh`, `model`, `solve`): every `.cpp` under `tests/unit` is built (a glob), the helpers are headers; `tests/unit/scratch_dir.h`'s `ScratchDir` is the tests' one way to a temp folder (a name of the process's own) |
| `tests/contract/` | the engine's contract tests: `shapelogic_engine` driven as a subprocess, every message checked against `api/` |
| `tests/cli/` | `test_cli.py` (ctest `cli`): `shapelogic_cli`'s options, refusals and modes on the fixtures |
| `tests/docs/` | `test_architecture_map.py` (ctest `architecture-map`): this file's map against the tree |
| `tests/regression/` | `regress.py`: the solver's answers and text against the recorded ones, on `corpus.txt` (files of this repo; `tests/regression/README.md`) |
| `tests/bench/` | `bench.py`, run on request only: speed and counts against upstream BurrTools, or two ShapeLogic builds (`tests/bench/README.md`) |
| `tests/data/` | fixtures: `puzzles/` (copied from the original; `regression/`, the regression suite's take-apart cases, named by what each tests; `new-grids/`, the hexagonal and cairo puzzles made by this engine; `tilted/`, Tilted Square puzzles made through the engine by its `make_fixtures.py`, which also writes the site demo's example: decision 0045); the original's recordings (`grid_dump.txt`, `model_dump.txt`, `app_dump.txt`, `stl_dump.txt`, `saved_by_original/`, `positions_by_original.txt`, `analysed_by_original/`, `imports_by_original/`, `slide_routes.txt`, `slide_solved_by_original/`, `stl_solution_by_original/`); `imports/` (other programs' files); `movement_checks_by_v2.txt` (BurrTools V2's); `slide_paused_by_v1.8.1/` (a sliding solve paused by v1.8.1's engine, with the script that made it: decision 0033); `puzzles/sliding/slide_relaxed_heart.xmpuzzle` (made by the core's `savePuzzle`: a board whose relaxed path needs a move added, decision 0049); `puzzles/sliding/slide_carried_cells.xmpuzzle` (the same way: `test_sliding_saved.cpp`'s deep cell board, whose search carried on as the relaxed puzzle's makes a level at each end, for the CLI's lines of it); `merge/` (pairs of copies of one puzzle, each solved and edited apart, for `--merge` and the app's merge: written by the hidden case `[.merge-fixtures]`, `tests/unit/app/test_merge_fixtures.cpp`; its `README.md`) |
| `docs/` | this file, the plans (`PLAN_FINISHED/*.md` finished, `PLAN_REVIEW/*.md` not yet), API.md (generated), decisions/, handoff/, webui-spec.md, mockup/ (vendored), core-api.md (the draft API.md replaced) |
| `cmake/` | warnings, sanitizers, dependencies, the version from the git tag (`ProjectVersion.cmake`), whether the Python module is built (`Python.cmake`) |

## base

Files in `core/shapelogic/base/`:
- `assert.{h,cpp}`: `SL_ASSERT`, `SL_ASSERT_MSG`, `InternalError`; on in every build.
- `base64.{h,cpp}`: base64 for the engine's JSON and a puzzle file's images (decision 0038).
- `cache_line.h`: `kCacheLine`, `CacheLineAllocator`, `CacheLineVector`: arrays in cache lines no other thread's data shares, for what a search thread writes all the time; `CacheLineBox<T>`, one object so, made on the heap alone (`make`): no type is aligned beyond the platform's own otherwise, so none over-aligned is ever a local variable (mingw-w64's GCC does not realign the stack for one).
- `clone_ptr.h`: `ClonePtr<T>`, an owning pointer that copies its object (`clone()` when T has one), so classes with polymorphic or recursive members keep `= default` copies.
- `compress.{h,cpp}`: zstd blocks for the slide search's level files (decision 0040); the only code that sees the library.
- `error.{h,cpp}`: `Errc`, `Error`, `Result<T>` (`std::expected`), `fail()`.
- `binary_io.h`: `binary::put` / `binary::get`, a value's raw bytes to a stream and back (the saved searches' state files).
- `file_lock.{h,cpp}`: `FileLock`, a lock two holders (programs or threads) cannot have at once: one solve per search folder (decision 0035).
- `fnv1a.h`: `Fnv1a`, `kFnvOffset`, `kFnvPrime`: the hash that names the saved searches (each value at a named width; Panex's from the original's basis) and signs reported assemblies.
- `int_cast.h`: `asInt()` / `asUnsigned()`, the spelled-out conversions ported code needs under `-Wsign-conversion`.
- `log_line.h`: `LogLine`, a line a search or solve tells for the app's log.
- `memory_share.h`: `MemoryShare`, the memory the sliding and stacking searches running at once share (decision 0028).
- `save_cadence.h`: `SaveCadence`, when a long search saves itself as it runs.
- `search_memory.{h,cpp}`: `memoryBudget`, `memoryStates`, `kSearchMemoryBytes`: the memory a sliding or stacking search may fill.
- `solve_state.{h,cpp}`: `SolveState`, `SolveStateCell` and the transition table (decision 0004).
- `stop.h`: `StopSource`, `StopToken`, `StopKind` (decision 0004).
- `system.{h,cpp}`: the machine: memory, free disk, `diskBudgetFor`, `gbToBytes`, `folderWriteError`, the bytes below folders with a file of several names counted once (`folderFileBytes`), the cache folder.
- `thread_pool.{h,cpp}`: `ThreadPool`, the threads of one solve; `kMaxThreads` (256), `hardwareThreads()`, `splitThreads()`, `takeApartThreads()`.
- `version.{h,cpp}`: `versionString()`, from CMake; only version.cpp sees the define, so a new tag recompiles one file.

Rules (decisions 0004, 0009):
- One `StopSource` per run; nothing resets a source; a search that must end
  its own run makes a source from the token it was given, never a flag.
- A `SolveStateCell` has one writer at a time: the run's worker while it
  runs, the owner under the session's control lock before the run's thread
  starts and after it is joined. Others read it and stop runs by the source.
  `advance()` asserts that no other thread moved it meanwhile.
- `ThreadPool`s are made by a solve's owner with its budget, never global (no
  process-wide limit, no `SHAPELOGIC_THREADS`); nesting cannot deadlock.
- `SaveCadence`'s rule is also the front end journal's (`solver/cadence.ts`).

## grid

Files in `core/shapelogic/grid/`:
- `bitfield.h`: `Bitfield<N>`, a constexpr bit set (the sphere tables).
- `cairo_lattice.{h,cpp}`, `hex_lattice.h`: the cairo and hexagonal prism lattices (decision 0023): where a cell is and which cell holds a point.
- `grid_traits.h`: `GridTraits`, one row per grid kind (`kGridTraits`): the API name and label, capabilities, mesher, cube-like, scale buttons, default size and size unit; what differs by kind and is no geometry goes here, and a switch over `GridKind` lists every kind with no `default:` (`-Wswitch` finds the switches a new kind must join).
- `grid_type.{h,cpp}`: `GridKind` (the file format's numbers; `kNumGridKinds` checked against the enum), `GridType` (capabilities, `getSymmetries()`, `makeVoxel()`, the voxel factory).
- `shape_image.h`: `ShapeImage`, a shape's picture (decision 0038), moved with its cells.
- `symmetries.h`: `Symmetries`, a grid's transformation and symmetry-group tables (`transAdd`, `minimizeTransformation`, `calculateSymmetry`, …).
- `symmetries_impl.h`, `symmetries_0.cpp`, `symmetries_1.cpp`: the table-driven implementation over `tabs_0/` (cubes, rhombic, tetra-octa) and `tabs_1/` (triangular prisms).
- `symmetries_2.{h,cpp}`: the sphere grid's lists (decision 0020).
- `symmetries_derived.{h,cpp}`: the hexagonal and cairo grids' tables, derived at first use from their matrices (decision 0023).
- `symmetries_tables.h`: the three table sets, as constant-initialized pointers.
- `tabs_0/`, `tabs_1/`, `tabs_2/`: the original's generated tables, copied as they are.
- `TABLES.md`: where the tables come from, and the one syntax change.
- `tray_border.h`: `TrayBorder`, a sliding tray's border (decision 0046), kept on the `Voxel`.
- `types.h`: the module's basic types and the symmetry macros.
- `voxel.{h,cpp}`: `Voxel`, the abstract voxel space: cells (state and color per byte), box, hotspot, name, uid (0 until a puzzle holds it; a copy keeps it, so a copy that is a shape of its own renews it) and saved states' digests (decision 0044, amended), weight, per-transformation queries, comparison, connectivity, editing (`set` works the box out again, a pass over the space: a loop of `set`, `setState` or `setColor` runs inside a `Voxel::BatchEdit`, which does it once at its end; `clearMarks()` for a whole shape's marks). `remapColors` numbers the cells' colors as another puzzle's list has them (a merge of two files).
- `voxel_{bricks,prisms,spheres,rhombic,tetra_octa}.{h,cpp}`: one class per grid of the original (`voxel_0` … `voxel_4`); rhombic and tetra-octa derive from bricks, a 5- or 6-aligned super-grid over cubes.
- `voxel_{hex,cairo}.{h,cpp}`: the hexagonal and cairo prism grids (decision 0023, after BurrTools V2).
- `voxel_table.{h,cpp}`: `VoxelTable`, a shape found in any orientation through a callback from index to shape.

Rules (decisions 0020, 0023, 0025, 0027, 0038, 0044, 0046):
- Checked value for value against the original (`tests/data/grid_dump.txt`)
  and against the cells' geometry (`tests/unit/grid/test_grid_oracle.cpp` on
  `mesh/cell_geometry.h`: neighbors, transformations and groups rebuilt
  from the face polygons). The original's grids have no geometry here
  (`mesh/` has it); the hexagonal and cairo lattices do.
- `GridKind` numbers are the file format's (7 hexagonal and 8 cairo are this
  program's own). Cubes, prisms, rhombic, tetra-octa, hexagonal and cairo
  assemble and take apart (the last four by derived movement checks);
  spheres only assemble; sliding assembles (the slide search replaces the
  take-apart); stacking does neither. Sliding and stacking are cube spaces.
- The table sets' symmetry instances are `constinit` statics behind
  constant-initialized pointers: `getSymmetries()` is an inline load with no
  guard, called in the assemblers' inner loops (the hexagonal and cairo
  grids' are derived at first use, behind a call).
- A `Voxel` holds its grid by value and is copied with `clone()`. It keeps
  the file attributes it does not know, so files round-trip; its start and
  goal marks only carry a sliding file's or an edited board's marks to the
  problems (0027), on the sliding grid alone; rebuilds move them (`moveMarks`).
- **Caches and threads.** `Voxel` computes its symmetry group and each
  transformation's hotspot and box lazily inside const functions: a shape
  read by several threads has `warmCaches()` called first (a split search
  calls `warmShapeCaches()` before its threads start, a disassembler when it
  is made); editing invalidates them.
- Deliberate differences from the original (docs/handoff/stage-1.md):
  `getHotspot` of a transformation the shape cannot take fails whatever the
  call order; the cube transform drops the transformation cache.

## model

Files in `core/shapelogic/model/`:
- `assembly.{h,cpp}`: `Placement`, `MirrorInfo`, `Assembly` (`transform`, `smallerRotationExists`, `createSpace`, `sort`, the editing helpers).
- `disassembly.{h,cpp}`: `Disassembly` (level and move counts), `State`, `Separation` (the tree), `SeparationInfo` (the compact pre-order form), `movesText()` (cut at the original's 256 bytes); `kMaxSeparationDepth`, how deep a tree may nest (the reader refuses a deeper one, the take-apart makes none): no walk of a tree but its copy depends on its depth.
- `grid_convert.{h,cpp}`: `convertGrid`: a cube-grid puzzle on the rhombic (5x5x5 cells a cube) or tetra-octa (3x3x3) grid, with its colors, notes and problems; `convertTargets`; `kMaxConvertedCells`.
- `movement_values.h`: the movement analysis' special values (`movement::kFree`, the removal step, the states' mark of a removed piece, the original's), with `static_assert`s of how they relate.
- `problem.{h,cpp}`: `Problem`: parts (at most `kMaxPartCount` pieces each), result, goal, color rules, holes, state, counts, the saved position, pending assemblies, solutions and their sort orders (`solutionSortOrder`), stored solver options, stacks, slide marks, a sliding solve's moves' times and the time a pause cut short of the next move (`SlideCutTime`), the uid and the saved states' digests (decision 0044, amended); for a merge of two files (`app/merge_apply.cpp`) its numbers named by another puzzle's places (`remapShapes`, `remapColors`, `remapRodSet`), a solution found elsewhere taken (`adoptSolution`), and the results of the same problem in another copy (`takeResultsFrom`, `sameResultsAs`, `raiseCounts`, `definitionChanged`); for a file saved beside a run (`solve/solve_session_save.cpp`) the solve moved out whole, nothing copied (`takeSolveOut`), one solution moved out (`takeSolution`) and a list of solutions put back with the ids and stamps they have (`setSavedSolutions`).
- `puzzle.{h,cpp}`: `Puzzle`: grid, shapes (`ClonePtr<Voxel>`; `addShape` gives one without a uid a random one), constraint colors, problems, comment, rod sets, images, a tilted tray.
- `puzzle_image.{h,cpp}`: the puzzle's table of pictures (decision 0038).
- `slide_marks.h`: per cell of a sliding board a start mark and a goal mark (at most `SlideMarks::kMaxMark`), per problem (decisions 0021, 0027); `remap` names the pieces by another list's places.
- `sliding.{h,cpp}`: sliding puzzles (decision 0014): start/goal shapes, stamps, the problems kept in step, start locks, layouts, `prepareForSolving` (a solve's own problem's maximum of holes, nothing else); `convertLegacyStarts` and `adoptBoardMarks` say what they converted and dropped (`LegacyStarts`, `AdoptedMarks`), for the open report.
- `solution.{h,cpp}`: `Solution`: an assembly, an optional `Separation` or `SeparationInfo`, its numbers, a runtime id.
- `stacking.{h,cpp}`: stacking puzzles (decision 0015): discs, stacks, `setupError`, `layoutBoard`, what the searches read and make; `stacking_play.h`'s functions at its end.
- `stacking_play.h`: a stacking puzzle played by hand (decision 0042): `playStart`, `playMoves`, `playReplay`, `positionRefusal`, `positionMap`.
- `stacking_types.h`: `RodSet` (rods, height, size and distance rules, Panex columns with a pocket and an outside channel), `DiskRef`, `StackMap`.
- `tilt_result.h`: what trying a tilted problem's pieces at another tilt of its tray found (decision 0056): `TiltSlope`, `kOtherTilts`, `TiltResult` with its kept `TiltAssembly`s; `Problem::otherTilts` holds them.
- `tilted_tray.{h,cpp}`: a Tilted Square tray (decision 0045, namespace `tilted`): `Tray`, `layout`, `bestShift`, `canonicalShift`, `placements`.
- `xml_element.h`: `XmlElement` (the tree the reader builds) and `PreservedXml` (file content kept without being modeled).

Rules (decisions 0014, 0015, 0021, 0027, 0042, 0044, 0045, 0056):
- Checked value for value against the original (`tests/data/model_dump.txt`).
- No locks and no atomics (the original's problem had both). While a
  `SolveSession` runs it alone writes its problem, under its own lock;
  others read through `readProblem()`.
- A problem holds no reference to its puzzle: what needs shapes or colors
  takes the `Puzzle`. Removing or swapping shapes and rod sets goes through
  the puzzle, which updates every problem (and the stacks: `trimStacks`).
  Pieces are numbered part by part; assemblies and solutions follow that
  order and are renumbered when parts change.
- Sliding: starts and goals are each problem's own, apart from the colors,
  so problems share a board; the assembler holds each piece to its start
  marks (start locks), so it finds only start layouts; a file of the
  original's, its starts in cell colors, is converted as it loads
  (`convertLegacyStarts`). A layout is, per piece, the lowest corner of its
  cells on the board, which no hotspot moves.
- Played by hand (`stacking_play.h`, `solve/sliding_play.h`): asked one
  position at a time, no game kept.
- A Tilted Square rectangle is by rule the square with the rows or columns
  beyond it walled; the tests hold the two equal, cell for cell and in the
  best count. The board's shape is made by `app/document_tilted.cpp`.
- A tilted problem's other tilts (`Problem::otherTilts`) are solutions to the
  model: dropped with them (`removeAllSolutions`, any edit of the problem),
  renumbered with the pieces, not copied by `copyWithoutSolutions`.
- Solutions are placements in the result: removing its shape drops them, and a
  lower maximum drops those that place any copy past it (`problem.cpp`).

## io

Files in `core/shapelogic/io/`:
- `blockpack.{h,cpp}`: files packed in chunks on a pool's threads, sorted 16-byte keys as variable-length gaps: byte for byte the original's packing.
- `gzip_file.{h,cpp}`: whole files through zlib (level 9) and the same in memory (`gzipCompress`, `gunzipIfCompressed`: the one inflate, to 256 MiB at most, a stream cut short refused; `readMaybeGzipFile` is `readPlainFile` and it); `writeFileWhole`, `writeFileStreamed`, `replaceWith`, `saveTarget`, `syncDescriptor`, `syncFolder`.
- `imports.h`, `ps3d_file.cpp`, `scad_file.cpp`: other programs' files (decision 0017): `readPuzzleSolver3D`, `readPuzzlecad`, `writePuzzlecad` (puzzlecad's `burr_plate`) and `puzzlecadRefusal` (every caller's refusals), line for line the original's loaders; `kMaxImportCells`.
- `paused_solve.{h,cpp}`: the paused solve file (`.slsolve`, the original's BTSOLVE2), both ways, streamed, its puzzle written with the `version` given (decision 0062); `readPausedSolve`, the one reader (a file's stream or bytes'), each section held to what is left of the file.
- `puzzle_file.{h,cpp}`: `loadPuzzle`, `parsePuzzle`, `readPuzzle`, `savePuzzle`, `writePuzzle`: the `<puzzle>` around its elements, with what a save writes in the place of the puzzle's own (`PuzzleWrite`: the live games, a problem by place with its `was`, `ProblemWrite`, and the shapes' `was`, so a save beside a run never reads the problem the run writes, and the `version`); the version in the file (decision 0062): `Release`, `parseRelease`, `kFormatVersion`, `fileVersionFor`, and what a read found, `LoadReport` (the version, the release, the ShapeLogic-only marks `ShapeLogicMark` with `kShapeLogicMarks`, the `FileOrigin` against the reader's release; `readVersion`, `fileMarks`; and the open report's repairs, each kind once with its count: `Repair`, `RepairKind` up to `kLastRepairKind`, its `RepairClass` by `repairClass`, `add`, `count`, `has`); and the parts of the file as text, by the writers themselves (`problemText` by `ProblemPart`, under the document's ids with `PlaceNames`, the color rules then in the names' order; `shapeAttributesText`, `trayText`, `rodSetText`, `notesText`, `restText`), which the document hashes to compare itself with its saved state (`app/unsaved_changes.h`); `problemDefinitionText` (what a problem is, under `PlaceNames`, without name, uid, results or settings) and `placeMadeShapeUid` (the uid a file without shape uids gets for a shape) and `problemUidIsPlaceMade` (whether a problem's uid is the one such a file gets for it), for the merge (`app/merge.h`); `unrecognizedData`, what a puzzle holds that this version does not read (kept XML and unknown attributes) counted in pieces and as XML in the elements it stands in, those shown by their tags alone (a merge's More info).
- `puzzle_file_internal.h`: what the element files share (internal): the model's write access, `Keeper`, the unknown data a list without one drops counted into the report (`unknownIn`, `dropUnknown`, `dropUnknownValue`), the slot enums, the bounds on a file's numbers (`kMaxFileCoordinate`, `kMaxSlideDepth`; a tree's depth is the model's `kMaxSeparationDepth`), each element's reader and writer.
- `puzzle_file_{voxel,solution,problem,tray}.cpp`: one element each, its reader, its writer and its known attributes (`_voxel` with the uids' and histories' text, `giveShapeUids` and its hash `placeUid`, `voxelMarks`; `_problem` with stacking, slide marks, rod sets, `giveUids` and `uidIsPlaceMade`, `problemMarks`; `_tray` with a problem's `<otherTilts>`).
- `xml_document.{h,cpp}`: the tree built from the parser, within `XmlLimits` (16 million elements, 4096 attributes an element, 5000 levels), and a tree written back.
- `xml_pull_parser.{h,cpp}`: the original's parser (internal; its `XmlParseError` never leaves the module).
- `xml_writer.{h,cpp}`: `XmlWriter`, the original's output layout; it refuses an attribute given twice in a tag (a writer's new attribute goes into its reader's list of known ones, or the next save would hold it twice).

Rules (decisions 0006, 0008, 0017, 0038, 0044, 0045, 0046, 0056, 0062):
- `.xmpuzzle` is gzip-compressed XML; plain XML is read too. Errors are
  `Result` values (`ParseError` with the line, `IoError`). **A file is
  untrusted**, a saved search's too: what is read from one is bounded where
  it is read (the map names the bounds); no reader of a puzzle throws.
- **Compatibility is one way** (0006, amended): every file the original wrote opens, converted on
  load; the original need not read our saves. Unknown attributes and elements of `<puzzle>`,
  `<problem>` and `<solution>`, and unknown attributes of `<voxel>`, are kept and written back in
  place. Stacking rod sets and stacks are written as the original wrote them.
- **The version in the file** (0062): `<puzzle version>` is the release that wrote it (X.Y.Z), given to the writers (`PuzzleWrite::version`, the paused solve's `version`), never read by the core itself; a writer given none, and so every test, writes `kFormatVersion` ("2"), which `restText` hashes too. The major is the format: v2.3 and earlier take only what `atoi` reads as 1 or 2, so a 3.x that should stay readable by them writes a major of 2. The reader takes "1" and "2" (or what `atoi` reads as them) as no release named, any other number as a release (a newer one opens), and refuses only what is not a number; `LoadReport::origin` is `Current`, `Newer`, `OlderShapeLogic` (no release, but a mark only ShapeLogic writes, `kShapeLogicMarks`, each with the release that began writing it) or `BurrTools`. Whatever the writer begins writing that BurrTools never wrote gets a mark there (the hexagonal and cairo grids do; the sliding and stacking grids are BurrTools' own). The open report: a read that writes into the model what the file did not hold (a uid, a converted layout, a fixed count) or leaves out what it held (a dropped picture, unknown data no `Keeper` keeps, an unknown value of a known attribute) counts it in the `LoadReport` (`add`, one `RepairKind` a case); a file this version wrote reads with no repair, which `tests/unit/app/test_open_report.cpp` holds for every fixture saved and reopened. A repair that removes what the file holds (a picture it has, a tilt's results, a game, a waiting entry with something in it) is a `Loss`, never saved on open; one that drops only a reference to nothing (a picture or a shape the file does not have, an empty entry) is a `Cleanup`. What a save writes back as it was read is no repair.
- Saves are the original's bytes but for what this program adds; each problem's and shape's `uid`
  (0044, amended) is one: tests compare saves `withoutUids`. `giveUids`, `giveShapeUids` give a part
  without one (or with an earlier one's) a uid from its place and text, the same at every open; the
  first problem of a definition paused before uids keeps none (its search's name has none). Such a
  uid is equal in any two files with the same text at the same place, so it names no part by itself: a
  merge asks which it is (`placeMadeShapeUid`, `problemUidIsPlaceMade`). `was` (the saved states' digests) is in no hashed text.
- What this program adds is written only when present, so other files are written as before:
  pictures (`<images>`, a PNG or JPEG in base64 each, and `image…` attributes on a `<voxel>`), a
  game played by hand (`<play moves at>` last in a `<problem>`: the front end's text, dropped past
  `Problem::kMaxPlayStateBytes`, its count of moves and the move shown, not known in a v2.3 file), a
  tray's border (`border…` attributes on the board's `<voxel>` where not none), the tilted tray
  (`<tray>` after `<gridType>`: `size` for a square, else `width` and `height`, `over`, `down`,
  `allowance`, `placement`, `shiftX`, `shiftY` in as few digits as read back alike, `walls` row by
  row, `#` a wall). A `<tray>` the reader cannot take is kept as it is; another grid's is dropped. A
  tilted problem's other tilts (`<otherTilts>` after its solutions, 0056): a `<tilt down over boards
  tried assemblies atLeast finished>` each, its kept assemblies `<solution shiftX shiftY>`; a tilt
  the reader cannot take is left out.
- **Safe writes** (`gzip_file.h`): beside the file, checked once closed,
  synced, then renamed over it (the folder synced), puzzle, paused solve and
  saved searches' `state.bin` alike, so a failed save leaves the old file;
  a saved search's level files are synced plainly before the `state.bin`
  naming them is synced fully (macOS `F_FULLFSYNC` empties the drive's cache,
  theirs too); the temporary file made exclusively; a link followed, a
  read-only file refused, the permissions kept (the original's rename
  replaced the link and the read-only file). The main process's writes also
  go through a temporary file.
- A paused solve file is streamed both ways (a saved search's levels can be
  gigabytes); imports read the file as it is (`readPlainFile`, never
  decompressed) within a budget of cells the original lacked.

## solve

Files in `core/shapelogic/solve/`:
- `assembler.{h,cpp}`: `Assembler`, the interface (`createMatrix` with its stop token, `reduce`, `assemble -> RunEnd`, `savePosition` / `restorePosition`, the placement browser, the debugger); `SearchOptions`; `AssemblerError`; the problem hooks `beginSolving`, `storePosition`, `canStartSolving`; `warmShapeCaches()`.
- `assembler_0.{h,cpp}`: `Assembler0`, dancing links (every part exactly one piece): plain (flag 0), split into subtree tasks (flag 2), vector (flag 3).
- `assembler_1.{h,cpp}`: `Assembler1`, Wei-Hwa Huang's cover with counts (every other problem): a state machine over explicit stacks (`searchMachine`, one template for the plain search, the workers and the task maker; flag 0), tasks (flags 4, 2, 5, 6), vector (flag 3).
- `CROWELL.md`: Crowell's solver, feature by feature against the Fortran original.
- `disasm_to_moves.{h,cpp}`: `DisasmToMoves`, piece positions at any step of a tree (turns as angles about a pivot), and `FixedPositions`, behind `PiecePositions`.
- `disassembler.{h,cpp}`: `Disassembler`, the take-apart of one problem's assemblies (the parts still to take apart wait on the heap, not on the stack); `DisassemblerOptions`; `TakeApartResult` (a tree, stopped, or `tooDeep` past `maxDepth`) and `tooDeepMessage()`; `canDisassemble()`, the one rule for whether a puzzle has a take-apart.
- `disassembler_node.{h,cpp}`: `DisassemblerNode` (places, orientations, the position it came from, the move) and `NodeRef`, a counted reference.
- `dlx_matrix.{h,cpp}`: `DlxMatrix`, assembler 0's matrix (`build`, `reduce`, `clumpify`, the placement browser), and `DlxNodes`, the node arrays a thread copies, with the search's column choice (`chooseColumn`).
- `matrix_build.{h,cpp}`: what both assemblers' matrices are built with: `RowPlacement`, `placeParts` (every part's placements, to a `PlacementSink`), `mirrorPairs`, `columnTwins`, `makeRowCheck` / `rowCheckRejects`, `getInt`.
- `grouping.{h,cpp}`: `Grouping`, the groups of pieces that may stay together, keyed by part.
- `movement_analysator.{h,cpp}`: `MovementAnalysator`, Bill Cutler's moves from one position; one per thread.
- `movement_cache.{h,cpp}`, `movement_cache_{bricks,prisms,derived}.cpp`: `MovementCache` and its grids' kinds, `makeMovementCache()`.
- `movement_checks.{h,cpp}`: the movement checks derived from the cells (decision 0025): `movementDirections`, `deriveMovementChecks`, `movementChecks`.
- `node_hash.{h,cpp}`: `NodeHash`, `CountingNodeHash`: sets of take-apart positions.
- `panex_search.{h,cpp}`: the Panex search (`panex::solve`, `PanexSearch`, `Outcome`), `runsOnPanexSearch` (which stacking solves run on it) and its saved searches (decision 0015; `savedFolderNamed`: one by its folder's name alone, for the list of changes), a `state.bin`'s keys checked (`Rules::holds`) before one is decoded.
- `placement_finder.{h,cpp}`: `PlacementFinder`, a rotated piece's placements in the result, in the original's order.
- `prepare_progress.h`: `PrepareCounters` / `PrepareProgress`, the preparation's counts for progress displays.
- `resume_state.h`: `SplitSearchState<Task>` and the saved position's tail (`K` / `T C S`, then the weights `W`).
- `rotation_filter.h`: `RotationFilter`, the check that drops rotated or mirrored copies of assemblies.
- `rotation_moves.{h,cpp}`: `RotationMoves`, the 90 degree turns' generator interface, and what its generators share: a piece's cells, the moving body's box, the turned position (`turnedNode`, with the one cell turn, `RotationRules::rotateCell`).
- `rotation_moves_classic.{h,cpp}`: `RotationMovesClassic`, complete: every group about every pivot.
- `rotation_moves_crowell.{h,cpp}`: `RotationMovesCrowell`, the Fortran solver's heuristics (`CROWELL.md`).
- `rotation_rules.{h,cpp}`: `RotationRules`, whether a 90 degree turn is possible: bit for bit the original's answers.
- `row_rotation_check.{h,cpp}`: `RowRotationCheck`, the rotation check answered from a cover's rows (decision 0024).
- `search_run.{h,cpp}`: the run layer (decision 0009): `SearchRun`, `TaskProgress`, `SplitTasks<Task>`, `runSplitTasks()`, `effectiveThreads()`.
- `search_sample.h`: `SearchSample`, the live preview's meeting point (`request`, `claim`, `put`, `take`).
- `simd_bitset.h`, `simd_exact_cover.{h,cpp}`, `simd_huang_cover.{h,cpp}`: the vector covers of assemblers 0 and 1 (256 to 32768 columns), `SimdKernels`.
- `slide_board.{h,cpp}`: the slide search's board rules (internal, `sliding::detail`): steps, cells and outlines, `GoalCheck` (`endingAt`: one arrangement for a goal, what the first half of a split search goes to), `StopGrid`, `reachableShifts`, `fewestTurns`, `nestedGroup`.
- `slide_cells.{h,cpp}`: `CellModel` (internal): a board of grid cells, its blocks, small pieces and empty cells proven from the tables (`make`, or why not), and an arrangement as one number below 2^64, `rank` and `unrank` (`tests/unit/solve/test_slide_cells.cpp` pins the numbering, which ranked keys save; `checkCellRanks` checks it over a board); a `SlideSpace` with ranked keys keeps one. The relaxed model (`make`'s `relaxed`, `SlideSettings::relaxed`): no digits for the stops in the empty cells (a small piece there is anywhere in its cell), proven besides that such stops are searched as one (a loose position) and one move apart inside the cell, and that no block's outline takes in a small piece's stop in a cell the block does not fill (a small piece alone in a cell is nested in none). `emptyCells` (e, the cells no block fills) and `wallLevelsFor` (e + 3 and what is taken past them: the levels of an end a full search carried on as the relaxed puzzle's takes with it, decision 0053). `relaxedOf` (the relaxed model's rank of an arrangement from the board's: the rank without its last digits, the stops in the empty cells, so divided by `relaxedDivisor`; `checkRelaxedOf` checks it over a board).
- `slide_forecast.{h,cpp}`: `slideForecast`, the Performance Analysis from each depth's time (decision 0030); `slideMoveEstimate`, a pure function: what a pause now would lose of the move under way and how long the move has left (`SlideMoveNow`, `SlideMoveEstimate`, `SlideLeftFrom`: from the pass's progress through its level, with the writing of what it reached at the last level's share of the expansion, from the part after the expansion, or from the last whole level's time scaled by the levels' sizes, else the moves' growth, `slideNextLevelMs`; never 0 for a move under way, nothing between two moves; `SlideLevelSplit`, a whole level's time split between expanding, writing what was reached, merging and what followed its last pass, with the level's size).
- `slide_offload.{h,cpp}`: the offload folder's moves (internal, decision 0050): `offloadCopy` (through a `.partial` file, synced, its size and signature checked, then renamed), `OffloadMover` (the copies on a thread of its own, the search taking what is done between two levels; the deletes there, `remove`), `isOffloadName`, `kOffloadReadAhead`.
- `slide_key.h`: `BigKey`, the slide search's keys of 192, 256 and 512 bits (decision 0037).
- `slide_level_search.h`: `LevelSearch` (with an offload folder its old levels moved there as it runs, `offloadQueue`, `offloadCommit`, and waited for while its disk is short, `offloadWait`; a window's older levels moved when its disk is full, `queueWindow`, `windowMovable`, `roomLacking`, read there and deleted by the mover, `awaySets_`, `offloadSweep`, decision 0054; a stop for the disk told, `noteDiskStop`; a save asked for the end of the level under way, `takeSaveSoon`, which any save of the state at a level's end answers; with a window of levels, `SlideSettings::window`, it keeps each end's newest levels alone and ends where the ends meet, `SlideOutcome::Met`, the meeting saved as its state in place of its levels: `saveMeeting`), `nameSpace`, `eachKey` (the keys a search tries, the narrowest first; the relaxed puzzle, then ranked keys, first when asked, or where they fit by default, `triesRanked`), `tableSearch` (with `windowFromSaved`, a saved search that keeps every level made into one with the window first; one named with ranked keys or the relaxed puzzle asked for and not used, linked to the board's own saved search named without them, in ranked keys or on a board with no cell model, `askedFullLinked`; none where the relaxed puzzle's start is its goal, whose search is over at once, `relaxedAtGoal`; for ranked keys from one without them its levels written again, `recodeLevel`: refused when the disk has no room for them, ended by the stop token with nothing left behind; in the relaxed puzzle's keys, from the board's own search, the stops of one relaxed arrangement merged into one key, so a level comes to fewer arrangements, never more: `RecodedLevel`; so the relaxed puzzle's search is carried on from the board's own saved search, `boardFullSaved`, `windowFromBoard`, decision 0053, and from that search saved in ranked keys in one pass a level, no runs, `rankedFullSaved`, `windowFromRanked`, `relaxedLevel`, and from the board's own search with a window, the later relaxed switch, `rankedWindowSaved`, `boardWindowSaved`, `windowFromWindow`, refused by `relaxedFromWindowWhy`, while a window of ranked keys is linked to it, `askedFullLinked`: each end's newest `wallLevelsFor` levels, the window's and the wall, `Side::wall`, read from the state and saved again; before a level is made the ends are looked through for an arrangement both hold, a meeting at their depths, `commonAtCuts`; then the first level of each end is looked up, every arrangement of it, in the levels below the newest two, the wall's among them, `wallLook`, what is found told by level, `SlideSearch::wallRepeats`, and the oldest a guard that ends the search when it holds one, `guardRefused`; the wall goes once that level is whole; a search made from a saved search deletes that one by itself once it no longer needs it: `sourceDue`, `freeSource` right after the save that says so, `takeUpSource` as a search is taken up), `tableProbe` (internal), `tableCarry` and `planCarry` (what the switch would make of a saved search, with the same `planWindow` and room check, `carryRoomFor`: the level search's own disk budget, `searchDiskFor`, held to leave `diskMinFree`, what a switch cut short left behind counted as free, `leftoverMakingBytes`; nothing written: `slideCarryPlan`; of a search with the window saved, what it was made from, `madeFrom`; a cut saved search taken up before a full one, `cutFound`; Free Disk and Continue's room for that switch by `switchRoomFor`, `SlideCarryPlan::freeDisk`); Free Disk and Continue before a switch (`SlideSettings::freeDisk`, `freeDiskFirst`: the room beside the saved search and with what its cut frees, `switchRoomFor`, `switchCarryRoom`, then the cut, `cutForSwitch`; a stop there, `switchStopped`; the relaxed switch from a cut search that cannot go on, its guard, `guardRefused`, `sourceCut`, or levels the cut did not keep, told in `SlideSearch::boardWindowWhy`); a level made in parts (`SlideSettings::parts`, `step`, `partCuts`: each pass expands the newest level and keeps one range of the keys, the passes' parts joined in key order; a pause in a later pass keeps the passes done for the stop's save, `levelKept_`, `saveKept`, taken up again by `takeUpKept`, `SlideSearch::partsKept`, `partsTakenUp`; a pause that halts a pass keeps what the blocks it expanded reached, `expand`'s `keepHalt`: the threads' last pieces written as runs, `keepPieces`, told in `SlideStopProgress::flushing`, and the first arrangement not expanded, `LevelKept::blocks`, `BlocksKept::next`, from which an expansion can take the level up, `ExpandFrom`, `blockFrom`; handed to the stop's save, `saveBlocks`, `SlideSearch::blocksKept`, which names their runs in the sidecar, `saveKept`, its steps told to the tests, `SlideSearch::onKeptSave`; read and checked by `takeUpKept`, and gone on from by `step`: the rest of the pass expanded from that arrangement and the runs kept given to its merges, the sidecar left on the disk until that expansion ends, `sidecarThere_`, `forgetSidecar`, `dropKept`, told to the tests, `SlideSearch::onKeptTakeUp`, `blocksTakenUp`, `keysTakenUp`, `takenUpRest`; the move's room reckoned again before it goes on, its kept runs on the disk already and out of the budget's count, `halfBuiltHasRoom`, a disk stop there leaving the folder as it was found, `Resumed::NoRoom`, what was taken up told only once the move has that room, `keptTold_`, `SlideDiskStop::halfBuilt`, `SlideSearch::halfBuiltRoom`; a stop's save that cannot be written with the kept work written without it, `SlideKeptStep::Unsaved`, and a write that fails in the move keeping none; checked for the tests against a pass never stopped, `proveKept`, `SlideSearch::proveBlocksKept`; left to the disk, every search's default, `partsFor` takes the fewest passes whose need, `nextLevelNeed`, the disk has free, the merge into a full search's visited sets counted undivided, `visitedMergeBytes`, the free space as last seen where it is plenty, `freeDiskSeen`, and the level told, `tellParts`); a saved search taken up (`resume`, `restoreVisited`: the level its state left waiting for the visited sets handed back as `Side::pending`, so it goes in beside the first move as any level's, `insertVisited`; older missing levels of an earlier version's save first, serially; `SlideSearch::takeUpSerially`, the serial path, for the tests); templates over the key, each width compiled in `sliding_search_{64,128,192,256,512}.cpp` and seen elsewhere through extern templates.
- `slide_levels.h`: `KeySet`, `ReadFile`, `WriteGate`: the slide search's sorted, delta-coded sets, in memory or in files; a file's index checked as it opens (`tablesHold`: `SetFault::Damaged`), each block as it is read; a level in the offload folder taken without reading it (`openLater`) and a set read from its copy there (`relocate`, its index kept for a window's level), its readers' least read-ahead (`setReadAhead`), reads paced as over a network (`ReadThrottle`, an A/B switch).
- `slide_phase.h`: the parts of a slide move that visit no arrangement (the merges, the writes, the saves, the pass for the first move to the goal), `SlidePhase`; where the move under way stands, `SlideMoveStage`.
- `slide_replay.h`: `replayRelaxed` (internal): the relaxed puzzle's path replayed on the board (`SlideSettings::relaxed`), every small piece at its real stop: the board's path with the fewest moves through the relaxed path's arrangements in order, a move added where a piece must change stops in its cell (`SlideSearch::relaxedMoves`, `addedMoves`; with none added a path with the fewest moves); a template over the key, compiled with each width in `sliding_search_{64,128,192,256,512}.cpp`.
- `slide_space.h`: `PosTable`, `SlideSpace`, `SlideMover`, `chainToPath` (internal): the position tables, the keys (a code for each piece, the copies packed, or ranked: an arrangement's number in the board's `CellModel`, `SlideSettings::ranked`; the moves work on positions) and the moves; the relaxed puzzle (`SlideSettings::relaxed`: ranked keys over the relaxed model, tables with loose positions and no key field for one; `SlideMover::relaxedAt` makes its moves forwards and backwards, each the move of an arrangement the relaxed one stands for, one-way exactly when no move undoes it).
- `slide_store.h`, `slide_saved.cpp`: `SearchFolder`, `SetStore` (what is in the offload folder counted apart: `away`, `offloadUsed`), `runMerge` (`Merge`: the keys found in each filter set, `droppedIn`, and by the first set that holds each, `droppedFirst`; the key met is one the filter leaves), `RunBuilder` (internal; `keep`: its last pieces written as a run, a file at once, for a pause that keeps what a halted pass reached, told as it goes and ended by an abort; a run that cannot be written loses only that, `SetStore::forgive`); `problemKeyOf`, `folderName`, the state file (`readState`, `writeState`; each kept level where it is, `storedPath`, `levelPath`, `offloadFoldersOf`), `removeSearchFolder` (the state renamed first, `kStateDeleting`: no saved search from then on; `cutShortFolders`), what a pause kept of the level it cut short beside the state (`kPartsFile`, `SavedParts` with the blocks of the pass halted, `SavedBlocks`; `writeSavedParts`, `readSavedParts`, which reads both versions and checks the second's checksum, `dropSavedParts`, the bytes that frees, `savedPartsBytes`, the sidecar alone taken away, `removeSavedParts`), `freeSavedSource` (the saved search a search was made from, `SavedSource`, deleted only while it is still that search as it was; `freeSourceTold`: with what the search tells of it); `convertToWindow`, a saved search that keeps every level made into one with a window of levels (its levels linked, copied, or written again in other keys: `LevelRecode`; what it takes worked out first with nothing written, `planWindow`, `WindowPlan`, with the cut state Free Disk and Continue would write and the files it would delete, `WindowPlan::cut`, `cutFiles`, `cutBytes`, `cutStateOf`; what a conversion cut short left, which the next removes first, `leftoverMakingBytes`; with `wallLevels` the levels below the window too, as the wall of a search carried on as the relaxed puzzle's, `SavedSide::wall`, `carriedFrom`, state `BTSLSV08`; with `fromWindow` from the board's own search with a window, its window's levels alone, `WindowPlan::sourceWindow`, the source named with it, `SavedSource::window`); the cut for a switch (`cutForSwitch`, `SwitchCut`: the cut state written, `SavedSearch::cutForSwitch`, state `BTSLSV10`, then what it does not name deleted, each step told, `SlideCutStep`).
- `sliding_play.{h,cpp}`: a sliding puzzle played by hand (decision 0039): `playStart`, `playReach`, `playReplay`, `playPush` (a row of pieces pushed ahead of a dragged group, one move per unit, each list checked as moves of the game before it is returned).
- `sliding_search.{h,cpp}`, `sliding_search_{64,128,192,256,512}.cpp`: the slide search (decision 0014), each key width's level search in a file of its own: `findSlidePath`, `SlideSearch`, `SlideOutcome`, its saved searches and what names them (a name is made of the problem's key and of the options in `SlideNaming` alone, which Continue's refusal walks by `namesDiffer`, decision 0043, each value hashed at a named width; `searchName` tells a name without a search, and `tests/unit/solve/test_search_names.cpp` pins the names, which never change); the path of a search with a window of levels, made of two halves that are searches of their own, of the board's own puzzle without Efficiency mode's settings (`HalfMode`), and joined where the ends met (`joinHalves`, `searchHalf`; told as they are made, `SlideHalfProgress`); a level made in parts because the disk is short, told while it is made (`SlidePartsProgress`, `SlideSearch::partsTell`); the move under way told by the level search (`SlideMoveTell`, `SlideSearch::moveTell`: its stage, the level and how far the pass is through it, the pass of how many, when it began, whether a pause now would cut it, the time its threads spent writing what they reached (`writing`, called by `RunBuilder::onWrite`), between two moves the move just made until a pause at its end can no longer be taken (`made`, `pastEnd`), and each end's last whole level's split of its time, kept across the runs of one search); a save of the state asked for the end of the level under way, the search going on (`SlideSearch::saveSoon`); a window of 4 levels or more, whose oldest level is its edge (`kSlideEdgeWindow`), its edge count told as it goes (`SlideWindowEdgeProgress`, `SlideSearch::windowEdgeTell`, from `windowEdgeRepeats`; `LevelSearch::tellEdge`, and once a run in the log); the folders a run's searches work in, read or may delete, told as they go for `solve.searchFolders` (`SlideFolderUse`, `SlideSearch::folderUse`: a level search's own folder and its folder in the offload folder held while it lives, named before they are made; a switch's `.making` folder held while it is made, its source and the search it makes seen, `windowFromSaved`'s `FolderHold`; the source a search made by a switch deletes, `LevelSearch::useSource`; the halves' too); the search type apart from its storage (decision 0055: `SlidingOptions::relaxedPuzzle`, the type Relaxed, and `newestOnly`, a window of `freeDiskWindow` levels from the first move; whether a solve's options keep a window, `windowApplies`; the switch Continue's plans ask for, `windowOptionsOf`; whether a board has the relaxed puzzle, and why not, `slideRelaxedWhy`, for sliding.gridAdvice; the options of the search a switch is made from, `fullOptionsOf`) and Efficiency mode, the two together where it applies, the settings they give a solve's searches (`slideSettingsFor`, `efficiencyApplies`; without the mode, ranked keys where they fit for a search with nested slides on a grid, `SlideSettings::rankedDefault`, `kSlideRankedByDefault`, which `SlidingOptions::packedKeys` turns off, the log then saying where a search saved in ranked keys is left alone, `SlideSearch::packedKeysAsked`), the mode a paused solve was saved in (`pendingSavedAs`; a saved search cut for Free Disk and Continue's switch, `SlideSavedAs::Cut`, `savedCutFolder`; the cut and what it freed, `SlideSearch::cutFrom`, `cutFreedBytes`; what Free Disk and Continue would do, told at the disk stop of a search that keeps every level, keeping its puzzle and as the relaxed puzzle, `freeDiskOffers`, `SlideDiskStop::freeDisk`, `freeDiskRelaxed`, `SlideFreeDisk`, the window it keeps, `freeDiskWindow`: 3 on a grid, 4 for a full search, `kSlideFullWindow`) and what its Continue would make of a saved search that keeps every level (`slideCarryPlan`, `pendingCarryPlan`: `SlideCarryOn`, the levels and the room; the switch's levels and cuts told as it runs, `SlideCarryProgress`; the saved search a run of a start carries on from, `carrySource`; what became of it once no longer needed, `SlideFreed`, `SlideSettings::keepSaved`; the later relaxed switch's, from a search with a window, `SlideSettings::relaxedFromWindow`, `SlideSearch::convertedWindow`, `SlideCarryPlan::window`, `SlideFreed::window`; `pendingSavedNamed`); the paused search options do not name, found under the Solver's boxes that name it, nearest first, of the type it is (`foundSaved`, `SlideFound`, `SlideSearchType`: `sliding.resumeAdvice`'s found, with that search's own folders, `SlideFound::folders`, and Continue's refusal of a solve a file left solving), and the refusal's words (`otherSearchRefusal`); what names a problem's saved searches and what they hold on the disk, for the list of unsaved changes (`savedSearchesKey`, `savedFoldersNamed`; a saved search's folders in offload folders, `savedOffloadFolders`; `savedSummary`: the folders, those an offload folder holds too, their bytes, the deepest one's depths; `savedSummaryOf`, the same of some folders alone); `bytesText`; a relaxed search's path replayed on the board (`replayPath`), and at a relaxed meeting the shorter of the halves' path on the board and the relaxed puzzle's halves replayed; `slideRoute`, `applySlideRoutes`, `finalPlacementKey`; `legacySearch`, the text-key search; for the tests `checkSlideMovesBack`, `checkCellRanks`, `checkRelaxedOf` (a rank without its stops is the relaxed puzzle's rank: decision 0053's follow-up), `checkSlideRelaxed` (the relaxed moves over every relaxed arrangement of a small board, against the board's own moves, the search with loose stops and each other) and `checkSlideCarriedOn` (decision 0053's oracle: the board's own search from both ends in memory, cut at pairs of depths, its levels told relaxed and the relaxed puzzle searched outward from them until the ends meet, each level against everything seen; what a carried-on search's levels must be, what a window of three levels and a wall of so many levels would miss, and what the level search's own lookups of a first level count in each level, `SlideCarriedCheck`; the level search's levels are compared with its sets in `tests/unit/solve/test_sliding_saved.cpp`, `carriedOnAsOracle`, and `SlideSettings::thinWall` is the tests' thinner wall); and the half-built move a pause kept (D.6), told from a folder alone as a run would take it up, `halfBuiltIn`, `SlideHalfBuilt`, of the search Continue carries on, `pendingHalfBuilt`, its room, `halfBuiltFit`, again as the disk is now, `halfBuiltFitNow`, and dropped under the problem's lock, refused while a solve of it runs, `dropHalfBuilt`; `recodeSavedLevels` (declared in `slide_store.h`: level files of a saved full search written again by `recodeLevel`, relaxed or ranked, or from ranked keys by `relaxedLevel`).
- `solve_progress.{h,cpp}`: `SolveProgress` (with `SlideMove`, a sliding run's move under way: what a pause now would lose and how long it has left; `savePointMs`, how long an assembly run's save point would take now) and `SolveStats`.
- `solve_session_internal.h`, `solve_session_{save,sliding,stacking}.cpp`: the copy of a running problem for a save (`saveCopy`: the run's record made at launch, `SaveStart`, `keepSaveStart`, `dropEarlierSolve`; the solutions it must still give, `dropSolution`; a run's results thrown away, `dropRunResults`; a sliding run's solve as it stands from the first start it searches, `slideCopyNow`; `saveSoon`); the session's sliding flow (its state in `SlideRun`; the last run's options while paused, `pausedSlideOptions`; Continue's refusal, which tells Efficiency mode as one option where a run asked for it, takes a search with a window made by a switch from one saved without it (any whose options keep a window, `windowApplies`; the later relaxed switch from a search with that window, `relaxedFromWindow`), goes back to the search it was made from while that is saved, and leaves a search cut for the switch to the switch alone; of a run with such a switch, the saved search an abort keeps (or the search with a window the later relaxed switch is made from, `SlideCarrySource::fromWindow`), the one its search carries on from: `carrySources`, `keptFull`, `trackCarried`, `abortKeepsFull`, `abortKeptFull`, and asked while the run goes on, `slideAbortKeepsPaused`, `keptFullSaved`, never a cut one; that saved search deleted by the search made from it, told in the note and the progress: `onSlideFreed`; what Free Disk and Continue's cut deleted, in the note: `slideCutNote_`; a window of 4 levels or more, its edge count in the progress, `SlideRun::edge`, and in the note where it was ever above 0, `SlideRun::edgeRepeats`) and stacking flow, the same class; the notes' shared words.
- `solve_session.{h,cpp}`: `SolveSession`, the solve of one problem across its runs (decision 0010; `abort` throws the solve away, but of a run whose search is carried on by a switch from a saved search (decisions 0053, 0055) it cancels only that search, the solve left paused, while that saved search is there, decision 0053); `SolveOptions`, `SolveFailure`, `PauseReason`; the pause at the end of a slide search's level under way (`pauseAtLevelEnd`, `canWaitAtLevelEnd`; decision 0059); the folders the run under way uses, while it works in the problem's search folders, its lock held or not to be had (`foldersInUse`, `searchesOurs_`, `SearchesLock`, from the run's `SlideFolderUse`); the problem as a file saved beside a run holds it (`SaveCopy`, `saveCopy`; why an assembly run's copy has no save point, `noSavePointWhy`, from the one estimate the progress tells, `savePointEstimateLocked`, and `kBriefSavePointMs`) and the search's own save asked with it (`saveSoon`; decision 0060); a sliding run's starts searched on the run's thread with the assembly search stopped, those waiting from an earlier run first, then each one the assembler finds (`searchWaiting`, `searchStarts`, `onSlideStart`); `solveSetup`, the rules that build a solve's matrix (a sliding puzzle's, a tilted tray's face-up pieces), with `trayPlaneTurns` and `storedFlipPieces`.
- `solver_type.{h,cpp}`: `SolverType` (Classic and Crowell, labeled Complete (ShapeLogic) and Fast (Crowell)), `chooseAssembler()`, `makeAssembler()` (decision 0019: the original's BurrTools 2 solver is not kept; where decisions 0009 to 0011 describe it, 0019 holds).
- `stack_search.{h,cpp}`: `findStackPath`, the Stacking Solver's own search, and `StackingOptions`.
- `subtree_split.h`: `SubtreeSplitter`, through which the vector searches hand branches on.
- `task_search.h`: what both assemblers' searches hand the run layer alike: `reportSplitAssembly`, `SplitTaskSearch<Policy>` (a thread's search of its tasks), `vectorSearchWhole`.
- `take_apart_pool.{h,cpp}`: `TakeApartPool`, a search's assemblies taken apart side by side: the CLI's (results in order) and the session's (as they come, numbered); a stop gives back what was not taken apart, as stopped; its take-aparts finished, under way and waiting with their times (`times`, `TakeApartTimes`: counted as a worker hands its batch in, no lock or clock read added) and how long it would take to finish what it was handed (`drainEstimateMs`: what a save point waits for, from the mean of `kTimedTakeAparts` or more; 0 with none under way or waiting, however few finished).

Rules of the assemblers (decisions 0009, 0024, 0041, 0048):
- Checked by the regression suite: assembly counts on every tier, one
  and all threads (tests never assert iteration counts).
- A run polls only its run's token; a callback answering false pauses it,
  an exception aborts it; nothing is reset, the next `assemble()` carries on;
  `RunEnd::Finished` only from the search itself; a stopped split or vector
  search continues the way it ran. Assemblies handed over after a pause was
  asked for are not found again. The assembler never writes the `Problem`.
- A position that cannot be restored is an error; the problem keeps it and
  what was found (0041: Solve starts over).
- The vector searches recurse a level for each piece: past
  `SearchOptions::vectorStackBudget` (a level's stack is measured,
  `stackPerLevel()`) the plain search runs, which keeps its own stacks.
- `DlxMatrix::reduce` removes only rows the placement check after it
  removes, so the reduced matrix is the original's (0048).

Rules of the take-apart (decision 0025):
- Checked by the regression suite: every summary field on every corpus
  puzzle, Classic and Crowell, one and all threads. The rhombic, tetra-octa, hexagonal and cairo grids' take-apart
  is not the original's (it has none): derived from the cells, after
  BurrTools V2, and the same derivation gives the original's answers on
  cubes and prisms (`--derived-checks`). Spheres are assembled only, and so is a puzzle with a tilted tray (its walls are not cells): `canDisassemble()` is the one rule, for the session, the analysis, the explorer, the CLI and Python.
- Spread over threads it gives exactly one thread's result: a level's
  positions are expanded on several threads and put together in one
  thread's order. Levels nest inside the assembler's callback without
  deadlock; the shapes' caches are warmed when a disassembler is made.
- A stopped take-apart returns no separation and says so (`stopped`), which
  is not "cannot come apart".

Rules of the slide search (decisions 0014, 0029-0034, 0037, 0040, 0041, 0044, 0049, 0050, 0053, 0054, 0055; the `sliding` tier compares summaries, solved files state by state, text and routes):
- One solver, no limit on arrangements visited (the original's Fast and Deep solvers and its queue search are not kept); any number of threads finds the same path; memory stays flat and the disk is the limit. A level made in parts (`SlideSettings::parts`) is the same level, whatever the passes: they are no part of a search's name, and a level cut short is made again from its first pass, but where a pause cut it in a later pass (SLIDE-PAUSE-KEEP-WORK-PLAN, group C): the stop's save keeps the passes done beside `state.bin`, which is as ever (`kPartsFile`, `partial.bin`: the cuts, the pass the pause came in, the parts, the first pass's count, the one-way counts, the meeting, the identity of the level expanded), and the run that takes it up goes on from that pass in those cuts (`levelKept_`, `takeUpKept`; the level that waited for the visited sets beside that pass), set for set the level made at once; it is dropped whole with a Warning, its files leftovers as a build without it takes them, where it does not read or does not fit the state (another level, the other end elsewhere, a file not whole or not its own, an earlier version's files), at a save that cannot keep it (an abort, a disk stop, a save that fits only without it, a write failure), at passes done of an end's first level after a carry, where an earlier version's files are written again first, and at a switch that will delete the saved search (`convertToWindow` drops it, `dropSavedParts`, once the switch has its room, which counts its bytes as freed, `savedPartsBytes`: a switch refused leaves it, one asked to keep the saved search leaves it to that search, and Free Disk's cut deletes it with the rest). A pause that halts a pass (group D) keeps what the blocks it expanded reached, in the first pass of any level and in a later pass whose passes done are kept: the blocks are handed out a grab at a time by one counter and a thread leaves a grab it took only at the goal or a failure, so the blocks below the counter are expanded whole, once, and none from it on is touched, which is counted and not taken on trust (`blocksDone`: where the count is not the counter nothing is kept); what is kept is handed over by the first arrangement not expanded, never by a block's number (a level held in memory is cut into other blocks as the stop's save writes its file); an abort, a search with nowhere to save, and a flush an abort ends or whose run cannot be written keep nothing, the pause saved all the same. The sidecar names both: signature `BTSLPT02` is written (the first version's fields, of a level made at once too, then the other end's depth, the arrangements expanded, the first one not expanded, each kind's runs with their counts, the flush's bytes, and FNV-1a of every byte before it) and `BTSLPT01` (passes done alone) still read; the order is the files (each synced as it is finished), `state.bin`, then the sidecar through a temporary file, so a sidecar is only ever beside the state it was written for and a run killed anywhere leaves the state of before or the new one with files it does not name, which the leftover sweep deletes: the level is made again, the search never lost; the sweep keeps what `takeUpKept` took up and nothing else, and a stop's save that keeps nothing leaves none. The run that takes the search up goes on from the blocks kept: `takeUpKept` reads and checks them (each run whole and of the count named, the arrangement to go on from one of the level's, as far in as the count allows), and `step` expands the rest of the pass from that arrangement, inside its block where the save cut the level anew, and gives the runs kept to the pass's merges with its own, the arrangements before it counted once and the goal looked for in the rest alone; the level that waited for the visited sets goes in beside that expansion, and an end's first level after a carry goes on so in its first pass (its merges, which look in the wall, are all still to come). The sidecar stays on the disk, every file it names as it was written, until that expansion ends, and is taken away, synced, before a merge takes a run (`forgetSidecar`): a run killed before then leaves the folder as the pause left it, one killed after it leaves leftovers, and a pause in the same pass again keeps what was taken up with what its run expanded, the totals the level's, its save putting the new sidecar in the old one's place at one stroke. From the take-up on the kept runs count in what the search takes (`store_.adopt`), and before the move goes on its room is reckoned again (D.6: the move's need less the kept runs, beside the reserve and memory; the budget holds the levels without them, as before the move began): without it the run stops for the disk with nothing written, the folder as found, and says whether the move made again in more passes would have the room (`SlideHalfBuiltFit::dropMakesRoom`); only `dropHalfBuilt` drops the work otherwise, under the problem's lock. A search carried on with other options that name the same search (parts, threads, memory, files, an offload folder, compression) goes on from it; options that name another search never reach it. Every search leaves its parts to the disk by default (parts 0: one while the disk has room, so a search with room makes the run it made at once); a number asked for is kept. With an offload folder (`SlideSettings::offload`, 0050) only levels kept for tracing back move there, once `kOffloadKeepNewest` old and in no visited set, and a window's older levels only when its disk is full and `SlideOffload::whenFull` asks (0054: never an end's newest, read there in order, never copied back); the state names each where it is (`BTSLSV05`, a window's `BTSLSV07`, only then), a file goes only after a save names its copy, a saved search goes with its folders there (`removeSearchFolder`), and a folder not there or on workDir's disk moves nothing. The disk a search may take is the smaller of the bytes and the share of the disk asked for, held to the free space (`searchDiskFor`); the switches below are held to it too, and to the free space asked to be left.
- **Saved searches must stay readable by later versions**: the folder names (`slide-<fingerprint>`, the fingerprint from `problemKeyOf`, which mixes in the uid) and `state.bin`. A saved search is never deleted by its age or because it cannot be carried on (0041: Disk with `savedUnread`, the solve pauses, Solve throws it away); one saved from the start alone by v1.8.1 or earlier goes on that way (`sliding.resumeAdvice`); level files up to 1.9 (`BTSLKEY2`) are read and converted under their own names. A window search has its own name and signature (`BTSLSV03`), never taking up a full search's or the reverse, and so has one asked for ranked keys or the relaxed puzzle (`kRankedFormat`, `kRelaxedFormat`: a relaxed search's levels are no other search's, so none is linked from or into one, and its name leaves the ranked option out, its keys being ranks either way; a search in ranked keys by `rankedDefault` is the ranked search by name, and one in other keys under it has the name it always had: `searchKeyOf`); asked (`windowFromSaved`, `convertToWindow`), a new window folder gets the newest levels of a full one (`BTSLSV02`) as hard links or copies (written again for ranked keys from one without, where the disk has room; a stop ends that with no window folder made), the full one left as it was through the switch. A saved search with visited sets is taken up without merging (`restoreVisited`; 0043's pickup): the level its state left out of an end's sets (a level is in them whole or not at all, found by its first key) becomes that end's `Side::pending` and goes in beside the first move, so the sets after that move are a serial merge's, set for set, and the move's merges read them only once it is in; only a save that left several levels out (an earlier version's) merges at the pickup, the older ones. A stop in that move is any move's (the level in the sets whole, or still out, which the next run finds), told as the move cut (`slideMove`, the merge in `lostMs`), not as `slidePickingUp`.
- A window search made from a saved full search (`windowFromSaved`: relaxed, ranked or linked) deletes that search by itself, with its folders in offload folders, once it no longer needs it (0053; `SlideSettings::keepSaved` keeps it). Its state names it meanwhile, with the depths and count it stood at (`SavedSearch::source`: `BTSLSV08` or `09` whatever the keys, the window's own signature again after). At the first save after which each end has made a level since the switch (no wall left), and only once that save is whole on the disk, `freeSource` deletes it through `freeSavedSource`, never once a stop was asked for (looked at again right before the deletion begins); a search taken up whose state says so does it then (`takeUpSource`). Ends that meet before that keep it through the halves, the meeting's state naming it: `joinHalves` deletes it once the path is joined, or for a half that stops for the disk, and refuses a path that breaks the carried-on bound only while it is there (with none there the path is given, with a warning and no bound). Only a folder whose state.bin is still that search as it was is deleted (the problem, the name, every level kept, no meeting, as deep, as much visited): anything else is kept and told, and one whose state cannot be read or renamed just now is left for another time. The bytes it frees are in the state before anything goes (`SavedSource::bytes`). `removeSearchFolder` renames state.bin first, so a deletion cut short leaves no saved search (`discardSaved` takes what it left, `cutShortFolders`).
- Ranked keys are the default where they fit (0053's follow-up; `SlideSettings::rankedDefault`, set by `slideSettingsFor` for nested slides on a grid without Efficiency mode): a new search from both ends on a board with a cell model, and no other; every other search runs and is named as it always was. A saved search is found before a new one is begun, in ranked keys first, then in the keys of before, and carried on in the keys it has (`triesRanked`, `eachKey`); the halves of a path searched with every level kept run without it (`halfSearch`). The switch to the relaxed puzzle from ranked keys rests on `CellModel::relaxedOf` (the stops in the empty cells are the rank's last digits, so the relaxed rank is the rank divided, in the same order): a digit added to `rank` goes above them or the switch changes with it.
- Free Disk and Continue (`SlideSettings::freeDisk`, CLI `--slide-free-disk`, with `windowFromSaved`; decision 0055): where the disk has room for a switch beside the full search it is the switch as built, nothing deleted first. Where it has not, but has once what the switch never reads is gone (`switchRoomFor`: the switch's writes and its first level against `carryRoomFor` with the freed bytes counted as free, a file with another name or in an offload folder on another disk freeing nothing here), the order is: checked, nothing changed (`planWindow`); the full search's state written again as the cut state, naming only the levels the switch takes, no visited sets (`BTSLSV10`), synced before anything is deleted; the files it does not name deleted, in its folder and its offload folders; then the switch. Without room even so it is refused with every file as it was. A cut state is carried on by the switch alone, whatever `freeDisk` says (the deletion finished, never cut again; `LevelSearch::resume` refuses it), and is taken up before a full one; so a stop, a kill or a failing disk at any step leaves one search Continue carries on. Abort of a run from it throws it away (`keptFullSaved`), and `keepSaved` keeps none: the window made from it names it as its source and deletes it, so a later run's guard knows where it came from (`sourceCut`). The relaxed switch from a cut search that cannot go on (its guard, or levels the cut did not keep) deletes nothing more and goes on in the same run as the board's own window from the levels kept (`searchTables`; `boardWindowWhy`, told only where that window was made or carried on, a stop before it ending the run Stopped), which later relaxed runs carry on as it is. `pretendDiskBytes` (a setting, so that sessions can be given one) is the tests' small disk for this check, holding the work folder's files; the other switches' checks do not take it. What it would do is told beforehand by the same sums, never summed again: at the disk stop of a search that keeps every level (`freeDiskOffers`, from `findSlidePath`: the plans of the two switches, `slideCarryPlan`, with the search's settings and its `diskReserve`; a full search, no grid, has only the switch keeping its puzzle, with a window of 4, `freeDiskWindow`, whose edge count the progress, the log and the note tell, answer 4 of the plan), and for Continue (`SlideCarryPlan::freeDisk`, `sliding.resumeAdvice`'s carry); a cut state is `savedAs` "cut" in the API.
- The relaxed puzzle's window search is made so from the board's own full search, saved without ranked keys or the relaxed puzzle (`windowFromBoard`, 0053, which amends 0049's "never"), or saved in ranked keys (`windowFromRanked`: one pass a level, the room its levels' bytes; it comes first where both are saved): each end's newest `wallLevelsFor` levels (`SlideSettings::wallExtra`) written again relaxed, the window's and below them the wall (`SavedSide::wall`), under the relaxed search's name, state `BTSLSV08` with each end's cut (`carriedFrom`), the wall never offloaded. It comes before the ranked switch and never falls through to it; the full search is only read by the switch (`planWindow`, `recodeLevel`), and a switch cut short removes its own `.making` folder alone. A window search made from a full one before that switch (`SlideSavedAs::Window`) is carried on as it is (`searchTables`).
- The later relaxed switch (`SlideSettings::relaxedFromWindow`, CLI `--slide-relaxed-from-window`; decision 0055, answer 2) carries the board's own search with a window of levels, saved without the relaxed puzzle, in ranked keys (one pass) or the keys of before (sorted again), on as the relaxed puzzle's in place of as it is, before a full search where both are saved. Its window's levels are all it has: they are the wall, with no guard, and the first level made at each end is looked up in them alone (`wallLook`). That holds only where no first level comes back below the window's, which the oracle (`checkSlideCarriedOn` with a wall of the window's levels) finds on boards of 1 or 2 empty cells and not of 3 (a move that takes three to undo): so it is refused where it is chosen, before anything is read, on more than `kSlideRelaxedFromWindowCells` empty cells (`relaxedFromWindowWhy`, in `windowFromWindow` and `planCarry`), and from a search whose ends met. State `BTSLSV08` with each end's cut; the source is named with its window (`SavedSource::window`) and deleted only while it is still that search with that window. On a board without the relaxed puzzle the setting plays no part (`relaxedFromWindowFound`).
- The search type apart from its storage (decision 0055): `SlidingOptions::relaxedPuzzle` (the API's `relaxed`) and `newestOnly` give the settings Efficiency mode gave, and Efficiency mode is the two together where it applies (nested slides on a grid), so it names the same saved searches and they are found and carried on as they were; without a grid it plays no part, where `newestOnly` keeps a window of 4. `newestOnly` alone names the search Free Disk and Continue's own switch makes (`freeDiskOffers`: the window of `freeDiskWindow` in the search's default keys), and with `relaxedPuzzle` the relaxed one, so the options of the search a switch made carry it on. The relaxed puzzle and ranked keys asked for name a search whether or not the board can have them (as Efficiency mode named it); a switch named so on a board that cannot links the board's own saved search named without them (`askedFullLinked`; never in an attempt with loose stops on a board with none to make loose, which tries neither and has the tables of the attempt with the stops apart, so it does not take the search that attempt switches). Every switch is asked by `windowFromSaved` with options that keep a window (`windowApplies`), and the session's refusal, `carrySource`, Abort's keeping and `pendingCarryPlan` take each the same way.
- The carried-on search (`LevelSearch`): while both ends stand at their cuts they are looked through for an arrangement in common (the levels within the board's empty cells less one of the two cuts together, C5), a meeting at those depths. An end's first level is looked up, every arrangement of it, in its newest two levels, those below that it can come back to (the empty cells and three in all, C2) and `wallExtra` more, as far as the end holds them; where that is more than it can come back to and not every level, the oldest is the guard: an arrangement found there and in no newer level ends the search before the level is kept (`SlideOutcome::Disk`, `fromSavedRefused`: the carried-on folder deleted, the full search as it was). The wall's files go once that level is whole and saved (never while the last save names them: `pin`); a stop or failure before then keeps the wall, and the level is made again; from the second level on the window is looked in as in any search. Its levels are the oracle's (`checkSlideCarriedOn`), set for set, wherever a window of three levels sees every repeat: R3, a move undone in two, is measured, not proven, never broken with 1 or 2 empty cells, broken with 3 or more and a block of more than one cell (`turningHeartBoard`), where the switch does nothing different (a thin wall or window is slow, never wrong).
- Once its ends have met, a window search's state is the meeting (`BTSLSV06`, `BTSLSV04` read without its half: the arrangement, the depths, the paths of the halves made so far; of a carried-on search `BTSLSV09`, with each end's cut and what the full search had visited, `SavedSearch::carriedVisited`), no level named, taken up only when its arrangement and depths can be the search's (else kept: 0041); unwritten, the last save stays (0040, `lastSave`). A half is a search of its own name (`SlideBoard::part`) and folder under the problem key (`savedFolders`), marked when windowed (`kHalfMark`).
- A path of a search with a window of levels is the join of its halves' paths: the same pieces, stops and options in each half (searched as the board's own puzzle, never relaxed, 0049), the first half's goal the meeting arrangement with the pieces the search keeps as one free to swap (`SlideMeeting::alike`), and the second half's states told with each copy of a piece where the first half left it. Each half has its end's depth in moves, or on the board at a relaxed meeting no fewer.
- At a carried-on meeting (`SlideMeeting::carriedFrom`) the depths H are only an upper bound of the relaxed puzzle's (C4): a relaxed half has no more, a half on the board any number, a path on the board (searched, or the relaxed one replayed) no fewer than H (one that breaks a bound is refused as a saved search that cannot be carried on, the meeting kept: never an assert, which would end the user's run); what is said of H is "the board's fewest are at least H", never the relaxed puzzle's fewest (`SlideSearch::relaxedMoves`).

Rules of the stacking searches (decision 0015; the `stacking` tier compares
both solvers; `panex-resume` stops searches at a sweep of depths in one
program and carries them on in the other, the saved folders byte for byte
alike):
- The Panex search's saved folder is the original's bytes (`BTPANEX4`),
  named by the rules, the stacks and the uid (none for a problem paused
  before uids); its steps run on a pool a core larger than the levels'
  threads, as the original had a writer thread. It saves itself by
  `SaveCadence` (`StackingOptions::autosave`) and when it stops, but for an
  abort; a save that fails is a disk error, the folder kept as last saved.

Rules of the solve session (decision 0010; checked by `compare-files` and pause/continue stress tests):
- A sliding problem: the assembler (Classic, mirrors and rotations kept, pieces held to their starts) finds the start layouts. A run that searches them stops the assembly search at each one: the callback keeps the start aside (`SlideRun::found`) and answers no, which ends that `assemble()` call alone as a pause, no token asked (0009), and the run's thread searches the start before it calls `assemble()` again (`searchStarts`), so a start under search always has the assembler's position right after it beside it; that assembly search is the plain one on one thread (no vector search, no split: stopped at every start, those would leave a position that grows with the starts found), so the starts come in one order whatever the thread count, and a position an earlier run left as a split or vector search's is carried on that way; of a matrix that holds one assembly at the most (every part as many placements as pieces, `oneAssemblyAtMost_`) it goes on to its end right after the hand-over, whatever save point is asked for, so a pause leaves a finished search's position and the solve finishes when its start's search ends, as with the vector search; a run that only counts or keeps the starts takes them in the callback. A stopped search puts its start back pending, not counted; one out of disk or unable to write ends the run. At a save point the search stops at the end of its level (0034). The pause at the end of the level under way (`pauseAtLevelEnd`) is a wish the session keeps for the run (`SlideRun::levelEnd`, cleared as a run begins and ends), not a request: it becomes the save point's request only on the search's thread as a level ends (`SlideSearch::onLevelEnd`, told right before the level search looks at `savePoint`; the halves of a path keep it), by one exchange, so taken back before then it leaves the run as if never asked, and no token is reset (0004). The run then ends Paused with `pausedAtLevelEnd`, never `atSavePoint` (nobody who asked for a save point carries it on); so does a run that stops at somebody else's save point with the wish still kept (asked while its search already stopped at a level's end for that save point and saved itself, or waiting for the next start's search: taken on the run's thread, `takeLevelEndAtSavePoint`), and a run whose search is not saved as it stopped (`SlideSearch::savedAsStopped` off: not saved, or left as its last save while it ran) says neither, the pause still the user's; a pause or an abort meanwhile wins and cuts the level (0034); a search that ends by itself at that level's end (found, met, nothing left, the disk full) ends as that. Refused where no level with a save point at its end is under way (`canWaitAtLevelEnd`). The log says which move a pause cut short and after how long (`SlideSearch::levelCut`, `PauseReason`), or that the run paused at a move's end as asked. The progress tells the move under way (`SolveProgress::slideMove`) while the search makes levels and times them (not while it takes a saved search up, nor in a path's halves): whether a pause now cuts it is the level search's own word (`SlideMoveTell::State::cut`, set where `expand` decides it: off once every block of the last pass is taken and the merge into the visited sets beside it is whole, on again for the goal's pass, off between two moves), never read off `slidePhase`, which tells a later pass's expansion as Merging; it may say cut for a moment after a pause would no longer cut, never the reverse. Between two moves it names the move just made (`SlideMove::made`, `level` that move) until the level search is past the point where a pause at its end is taken (`SlideMoveTell::pastEnd`, right after the save point is looked at), then the next move: a pause at the move's end asked on that word stops at that move's end, but for the instants between the look and `pastEnd`. `runningMs` and `lostMs` count the move's own work from where it began (`SlideMoveTell::begin`), never the saves, the offload wait and the checks between two moves, which a pause does not lose; `slideLevelRunningMs` and the saved `slideLevelMs` keep counting from the last level's end (0030). A pause that cuts the move keeps its time so far, to when the pause was asked, on the problem (`Problem::getSlideCut`, the file's `slideCutMs` with its `slideCutMove` and the solve's `timeMs` it was written with, `slideCutSolveMs`; only of a search saved as it stopped, not in a path's halves), and the run that makes that move adds it to the move's time, once (`onSlideDepth`; `slideLevelRunningMs` includes it); two pauses in one move add up; it is dropped once that move is timed, where the next run's search goes on from another depth (a switch at Continue from the same depth keeps it: the move is still the solve's next), and with the times (Abort, Solve, a solve through). A Move save copy keeps what a pause then would (`slideCutAt`, only where `SlideMoveTell::State::cut` says a pause cuts). A file read with the cut of another move (an older version, which keeps the attributes it does not know, carried the search on) or beside another solve time (an older version solved over and paused at the same move) drops it. The time left is `slideMoveEstimate`'s, from the level search's counts (the visited wait is told by the blocks expanded, not by counting threads: the pool may lend fewer than asked; the threads' writing of their runs is timed apart from the expansion, by thread time while blocks are expanded and by the clock after the last), never 0 and not given between two moves; each end's last level's split is kept in the session across the runs of one search at one depth (`SlideMoveTell::searching`, forgotten when Solve starts anew, `forget`), not saved. A stacking problem: no assembler, one start searched; `prepare()` refused, a save point does nothing.
- A solve that searches holds `FileLock` on the problem's search folders for its run; a second solve of the same problem, here or in another program, is refused with `IoError` before anything is dropped (0035). While it works in them (its lock held, or none to be had where the folder's file system has no locks: still in use), `solve.searchFolders` names every folder of the problem in use: its saved searches and each folder its searches told (`SlideFolderUse`), made yet or not; a folder a search works in, reads or may delete is told before it is touched, so the app never deletes one under the run. A solve that starts afresh drops the problem's saved searches first (0033). Abort drops them too, but for the saved search a run's search was carried on from by a switch (`carrySource`; never a cut one): that abort leaves it and the other starts' searches, the solve paused, while that search is there; once the search made from it has deleted it (the run's note and `SolveProgress::slideFreedFolder` say so) Abort is as ever, and Continue without the switch is refused (`pendingSavedNamed`).
- The owner's calls come one at a time; the first state move of a run is made before its thread starts. One `StopSource` per run, a child for the assembly. A run with counted assemblies still waiting ends Paused. `saveCopy()` (any thread) gives the problem as a file saved while a run is active holds it, never the live one: a state Solving never without its position. From the first start a sliding run searches to the run's end (`SlideRun::idle`) the copy is the solve as it stands (`Move`): the assembler's position where its search last stopped (`SlideRun::idleAt`: where the run found it, for the starts an earlier run left waiting, then right after each start found), the start under search (`SlideRun::current`) first among the pending, then those still waiting, the solutions and counts as they are; so a start found and the position after it are taken in one hold of the results lock (a start still in `SlideRun::found` is no part of a copy, whose position is the one before it: carried on, the search finds it again), a start leaves `waiting_` and becomes `current` in one hold, and its outcome, its count and `current`'s end are written in one hold (`countSlideStart`): a copy sees each start pending or counted, never both or neither. Otherwise (a sliding run before its first start, one that only counts or keeps the starts, the other families) the copy is the run's record made at launch (`SaveStart`): the solve as its last pause left it (`SavePoint`: the problem without its solutions, their ids in order, and each one the run removes since kept aside, so a run removes a solution only through `dropSolution` and never changes a saved one in place, which lets the copy take them in parts across holds of the lock, `saveChunkBytes_`), the problem as before a fresh Solve (`Left`: moved out by `takeSolveOut`, never copied, freed as the run's thread ends) or as before a stacking run (`BeforeRun`); a run that throws its results away does it through `dropRunResults`, and its copy is the emptied problem. `saveSoon` asks the sliding search under way for a save of its state at the end of its level (`SlideSearch::saveSoon`, one exchange where the autosave is looked at): never a stop, no token reset (0004). A save point drains every take-apart the assembly search handed over, waiting ones too: `savePointMs` and a copy's `why` are one estimate of that drain (`drainEstimateMs`), read under `runMutex_`, never under the results lock, from the mean of the solve's take-aparts since its Solve (the earlier runs' kept as each run's pool is made, `earlierTakeAparts_`, forgotten by Solve and Prepare).
- **Lock order** (outer before inner; no session lock is taken under an assembler's or disassembler's): the control lock around the results, run and failure locks; the results lock around `beginSolving` (an assembler 1 replay holds up `readProblem` and `progress()` meanwhile) and `storePosition`; the run lock around the assembler's `finished()` / `iterations()` and the take-apart pool's progress and times (outside its own lock); the pool's lock is never held around the result function.

## mesh

Files in `core/shapelogic/mesh/`:
- `cell_geometry.{h,cpp}`: the cells of any grid as convex polyhedra (`CellPolyhedron`) and `CellGeometry`, a space's cells with the walks between them (`run`, `derivedNeighbors`).
- `cell_sweep.{h,cpp}`: `sweepEnters`, `sweptCells`: the cells a moved cell passes through (decision 0025).
- `cube_mesh.{h,cpp}`: the cube grids' STL mesh (`cubeSurface`, `cubePolyhedron`) from the chamfer table.
- `draw_mesh.{h,cpp}`: `DrawMesh`, a mesh as plain arrays for a binary frame; `shapeDrawMesh`.
- `grid_geometry.{h,cpp}`, `grid_geometry_tables.h`: `connectionFace`, `calculateSize`, `recalcSpaceCoordinates` for every grid; `spaceRule`, the last two as linear rules (engine.info's `cellToMesh` and `extent`), held to them by a test.
- `grid_geometry_{0,1,3,4}.cpp`: the original's grids' faces, each with its `meshverts.inc`.
- `grid_geometry_{7,8}.cpp`: the hexagonal and cairo cells' faces (decision 0023).
- `mink_mesh.{h,cpp}`: the prism, rhombic and tetra-octa grids' STL mesh: Minkowski sums and differences on Manifold.
- `modifiers.{h,cpp}`: `fillPolyhedronHoles`, `scalePolyhedron`, `mergeCoplanarFaces`, `volume`.
- `polyhedron.{h,cpp}`: `Polyhedron`, the half-edge mesh by numbers; `VertexList`, `FaceFlag`, `finalize()`.
- `sphere_mesh.cpp`: the sphere grid's meshes (`sphereMesh`).
- `stl.{h,cpp}`: the STL export (decision 0016): `stlParameters`, `stlMesh`, `stlFile`.
- `tabs_{0,1,3,4}/`, `tabs_cube/`: the original's tables, copied unchanged.
- `triangulate.{h,cpp}`: ear clipping with holes bridged (Eberly's rule), for the cube mesher.
- `uniform_mesh.{h,cpp}`: the uniform mesher for every polyhedral grid (decision 0022).
- `vec3.{h,cpp}`: `Vec3`, with the original's float arithmetic.
- `voxel_mesh.{h,cpp}`: `shapeMesh(voxel, MeshStyle)`, `cellMesh`.

Rules (decisions 0016, 0022, 0023, 0025):
- The drawing meshes are the original 3D view's (`tests/data/app_dump.txt`:
  every fixture shape face by face, the wire frame by its Euler
  characteristic). The STL meshes are the original's shapes for every
  fixture shape (`tests/data/stl_dump.txt`): compared by box, area and
  volume within 1e-5, not by triangles, which differ between compilers
  (`tests/unit/mesh/stl_invariants.h`); each closed and manifold.
  `Polyhedron` keeps the original's list order; the sphere mesher its float
  and double expressions as they were (the conversion warnings off for
  that file).
- Manifold 3.5.2 is the meshers' library; the core's others are zlib (`io`)
  and zstd (`base/compress`).
- The uniform mesher's STL switches are off by default, so the defaults
  stay the original's; more than 6 sphere recursions are refused.

## app

Files in `core/shapelogic/app/`:
- `analysis.{h,cpp}`: `Analysis`, saved assemblies taken apart afterwards on a thread of its own.
- `background_job.{h,cpp}`: `BackgroundJob`, what `Analysis`, `PlacementFit`, `TiltFit` and `AssemblyExplorerBuild` share (the thread, the stop, active, the done count, the failure); the document keeps the first three in one map by (problem, kind), the engine the last by its handle.
- `document.{h,cpp}`: `Document` (`slideCarryPlan`, `slideFound` and `slideHalfBuilt`, `SlideHalfBuiltInfo`, for `sliding.resumeAdvice`; `searchFolderUse`, `SearchFolderUse` for `solve.searchFolders`: the problem's saved searches and, while a run holds its search folders (its own, or a copy's of the same name), that run's folders, every one in use, with each search's folders in offload folders; Continue of a sliding solve with none paused in memory refused where `foundSaved` finds its search under other options, decision 0043 extended): the puzzle, ids, revision, dirty flag, undo history, the queries, solving, analyses, files, playback and explorers; `ChangeSet::dropped`, what an edit of shapes threw away (`shapeChanged`, a shape deleted; a disc's size too, 0015 amended 2026-12-08), told once the step is whole (a group's at `endGroup`, none inside it, none on undo or redo); each kind's own commands are its friends `SlidingEdits`, `TrayEdits` and `StackingEdits` (below), which only their engine methods and tests include; `save` puts the base's digest of each part changed since first in its history (`was`, decision 0044 amended: `historiesFor`), the histories as saved kept by id (`savedHistory_`), given back by undo and redo and put back by a failed save; `save`, `saveBytes` and `writeBytes` (the rescue copy's bytes with the base of what they hold) beside live runs: each running problem written as its session's save copy (`takeSaveCopies`, `writtenReader`, `io::PuzzleWrite`), what each wrote told back (`SaveReport`, `SavedSolve`, `WrittenBytes`) and kept for the list (`fileRuns_`, with a sliding solve's search options, `runNamings_`, to tell a run carried on as another search since), a run's end written whole by a save before poll() saw it no change after it (`savedEnded_`), a running problem's history and game and the shapes' histories put in once the runs are over (`savedWhileRunning_`, `shapeHistoriesHeld_`, `catchUpSaved`); the version its files get (`fileVersion`, `DocumentSettings::fileVersion`: this build's release, or "2" without one, decision 0062) and what opening its file found and repaired (`openReport`, an `io::LoadReport` read against `versionString()`, to which the constructor adds its own repairs: the tray refitted or dropped, the boards moved, the other tilts cleared), never changed after; `saveOnOpen` (`app/open_report.h`'s rule), cleared by `save`, `markUnsaved`, `adoptChangeBase` and `openedAsCopy`; and what opening dropped or converted that no save has written (`openedChanges`, `openDirty_`: decision 0057's amendment of 2026-12-10), by which the document is `dirty()` from the open on whatever is undone, set by the constructor from the report, taken on from a rescue copy's base by `adoptChangeBase`, kept by `markUnsaved`, cleared by `save` and by `openedUntitled` (a document that stands for no file); the first save's question (`firstSave`, `FirstSave`: a BurrTools or a newer file), set by the constructor from the origin, kept by `convertGrid`, carried by a rescue copy (its base, or the engine's `firstSave` given back), cleared by `save` and `openedUntitled`. The constructor's order is the rule: the cleanups, then the base (`takeBase`), then the losses (`dropTray`, the other tilts; the base of a sliding puzzle past 255 shapes before its boards move, kept when a mark was lost), so the base holds what a save would remove.
- `document_commands.cpp`: the editing commands, from the original GUI's callbacks; what each tells of its change is audited against what the saved file shows changed (`tests/unit/app/test_change_audit.cpp`, which finds the commands in `document.h` and the three kinds' headers: a new one gets its row there), and a call that changes nothing leaves no step and no revision.
- `document_play.cpp`: the Play tab's games held by the document (decision 0039, amended): `setPlayState`, `playStates`, `playUnsaved`; the live games beside the problems (`play_`) and the file's games they are compared with (`playFile_`: a hash and a count each, `FileGame::holds`: a count the file does not know, a v2.3 file's, matches any), the live ones given to the writers (`liveGames`, `io::PlayGames`).
- `document_internal.h`: the undo steps, a run's among them (internal to `document*.cpp`): a step holds what its command changed (`touchProblemSettings` where no solution changes: the problem without them) and the ids it named (`Step::ids`: the edit counts of the list of changes), and the steps are kept to the depth and to `DocumentSettings::undoBytes` (512 MiB; the newest always stays); the commands' shared forms (`editShapeField`, `editProblemField`, `moveInList`).
- `document_sliding.cpp`, `sliding_edits.h`: the sliding commands (decision 0014), `SlidingEdits`: start/goal shapes, starts and goals, stamps, layouts; and what the generic commands do for a sliding puzzle (its problems following an edited board, `syncSliding`).
- `document_stacking.cpp`, `stacking_edits.h`: the stacking commands (decision 0015), `StackingEdits`: rod sets, disc sizes, stacks; and the generic commands' stacking parts (`refuseOnStacking`, a new disc, the shared saved searches).
- `document_tilted.cpp`, `tray_edits.h`: a document with a tilted tray (decision 0045): its queries (`Document::trayLayout`, `trayPlacements`, `fitsTray`) and its commands, `TrayEdits` (the tray, its walls, the trying of every placement, the trying of the other tilts: decision 0056, `Document::otherTilts`, `startTilts`).
- `explorers.{h,cpp}`: `AssemblyExplorer` (its matrix the solve's, `solveSetup`; made in two steps: `copy()` under the problem's lock, `build()` from the copy alone) with `AssemblyExplorerBuild`, its build as a job the engine keeps, and `MovementExplorer`, each on a copy of the puzzle.
- `layer_geometry.{h,cpp}`: `layerGeometry`, the grid editor's drawing of a layer.
- `list_words.h`: how the lists a document gives name its parts and counts (internal; `words::subjectOf`, `shapeLabel`, `counted`, `joined`, `inQuotes`, `byteSize`): shared by `unsaved_changes.cpp` and `merge.cpp`, so both say "Shape S3" and "Problem “Board 2”" alike.
- `merge.{h,cpp}`: merging two puzzle files (decision 0058): `mergePlan`, the open document's parts matched with another document's (pictures by bytes; shapes by uid unless both uids are the hash of place and element, `io::placeMadeShapeUid`; colors by RGB, then by place where a shape bears out a recolor; shapes by content; problems by uid, one that is the hash of place and build in both, `io::problemUidIsPlaceMade`, only with the same definition, any other unless the two have no shape in common; shapes by role in a problem matched by uid, then by place and name, and the problems left by definition, then name and place, never two parts that each carry a uid of their own and not the same one; rod sets by their rules, by role, by their rules under another name, never by place) and the list of what differs: `MergePlan` of `MergeItem`s with section, status, choices, the default one, the items an item needs, and all the words (a matched problem's solutions by their keys, `savedSolutionKeys`, with those of the other file that no longer fit their pieces counted, and those both have whose copy there holds more of its take-apart, `takeApartRank`: the same only when a merge would change nothing, `resultsRank`); `mergePreview`, the dry run (needs pulled in, the names added parts get, what is replaced, the summary line, which says when a merge keeps B's unrecognized data or leaves out A's). Only what the user sees is compared (decision 0058's amendment of 2026-12-08): a part the same in all of it paired with its equal before a pair the uids made (`preferEqualShapes`, `preferEqualProblems`); the Solver settings as the dialog shows them (`shownSettings`: its boxes by puzzle kind with their defaults); no uid, history, unknown attribute or kept XML makes an item or words, and no Other item is made (`MergePlan::unrecognized` instead). On the sliding grid a board is matched only with a board, what would put a start or a goal past the 255th place is not offered (`slidingRoom`), and a board that would move the pieces of a paused problem is left out unless chosen; the Paused solves items say where a sliding or stacking search is and under which name (`searchNameOf`). Changes no document; `MergeOutcome` is what the merge itself answers (`merge_apply.cpp`).
- `merge_apply.cpp`: `Document::applyMerge`, a puzzle merged into the open one as one undo step ("Merge “<file>”"): the refusals first (solving, a list of another state: `MergePlan::revisionA`/`revisionB`, a choice against what a taken item needs, a list not of these two documents), the choices as `mergePreview` resolves them, then the other puzzle's parts in the order colors, shapes with their pictures, rod sets, problems (settings, solutions, results, games), notes, each number of them through a map to this puzzle's places (`Problem::remapShapes`, `remapColors`, `remapRodSet`, `SlideMarks::remap`, `Voxel::remapColors`); a matched problem's solutions united by their keys (`Problem::adoptSolution`, placements moved to this puzzle's hotspots by `SolutionRebaser`; of a solution both have the copy with more of its take-apart), the rules of a color the merge adds brought to the problems both have (`bringRules`), its results whole from one side (`takeResultsFrom`, the counts raised to the list kept); what was taken keyed again and compared with the other puzzle's before the step is kept (`verify`: a failure leaves nothing changed); `lastChange_` and `MergeOutcome` (the ids added, the solutions brought by problem, the games set); in the same step the identities reconciled (`reconcileIdentity`: one uid for each part both have, A's unless missing or place-made against one of B's own, a paused problem's the one its search goes by; then every part a uid none other has; the histories A's then B's, `unitedHistory`; for the app only where something the user sees changed, `MergeChoices::reconcileAlone` for the command line's `--out`) and the unrecognized data kept or left out by file (`leaveOutA`, `bringB`, B's with the parts and solutions taken). On the sliding grid a merge that adds or changes shapes or problems ends as a sliding edit does (`syncSliding`: the boards above the pieces, the parts following the starts and goals; the maps follow the shapes, `slidingOrder`, and every problem must be after it what it was before), a start or a goal past the 255th place is refused before anything changes (`slidingPlaces`), a piece of other cells taken in place drops the starts and goals that are not it (`sliding::dropChangedStamps`), a board of other cells keeps those that fit (`sliding::applyBoardEdit`); a rod set replaced gives this puzzle's problems on it their stacks again and takes their counts; no saved search is moved, and the notes say where a paused sliding or stacking problem no longer goes by the name of its search (`searchNameOf`). The other document is only read, no part of this one is removed, and a game the merge sets is part of its step (`SnapshotKind::Game`, `touchGame`: undo gives it back, and its problem is told as changed).
- `merge_unrecognized.{h,cpp}`: the unrecognized data of a merge (internal; decision 0058's amendment of 2026-12-08): `planUnrecognized`, each file's pieces and their text (`io::unrecognizedData`, labels by `words::shapeLabel`) and B's pieces A lacks with the item whose choice brings each (`MergeUnrecognized::fresh`); `unitedKept`, `unitedExtras` (B's where it stood, an attribute A has keeping A's value, an element never twice; `sameElement`), `freshPieces`; what `merge_apply.cpp` keeps or leaves out by `MergeChoices::keepUnrecognizedA` and `keepUnrecognizedB`.
- `merge_keys.{h,cpp}`: what a merge compares by: `MergeKey` and `MergeHasher`, `MergeMaps` (B's places in A), `shapeContentKey`, `problemDefinitionText` under `DefinitionNames` (the rules of a color only one puzzle has left out, and a sliding problem's hole limit, which a solve sets); the solution key, `SolutionKeyer`: an assembly's cell form (each piece's cells and look, from a cache of the shapes turned; the placed pieces of a part sorted), the smallest over the solution turned by the result's own rotations and, where the solver drops mirror images, its mirrors, so that what `RotationFilter` drops as a copy is the same solution (`solutionSymmetry`, from the problem and its stored Solver settings; `Assembly::transform`, each placement turned alone once and kept); a sliding or stacking solution by its start and its path; `fits` (whether a solution still fits its pieces); `savedSolutionKeys` (a problem's keys under each symmetry, the symmetry its saved list bears out, its stale solutions) and `commonSymmetry` of two problems' lists read together, by which their solutions are compared (no two solutions that differ, in either list or one in each, share a key); `SolutionRebaser` (a solution's placements and its states' places moved to another puzzle's hotspots; none when a piece is not the same there).
- `open_report.{h,cpp}`: the open report's words and rule: `repairText`, a repair as the front end shows it (`words::counted`; a loss says Save removes it from the file), `savesOnOpen`, whether a document is saved as it opens (a ShapeLogic file no newer than this build, with cleanups only), and `openedChanges`, what of a report leaves the document unsaved instead and is listed (`OpenedChange`: a BurrTools origin, `burrToolsText`, each loss and each conversion); `firstSaveOf`, what its first save asks (`FirstSave`).
- `placement_fit.{h,cpp}`: `PlacementFit`, a problem's assemblies counted on each board of the tray's placements.
- `playback.{h,cpp}`: `PlaybackSampler` and `orientedMesh`.
- `queries.{h,cpp}`: `problemFit`, `shapeTable`, `shapeInfo` (one row of it), `shapeStatusLine`, `isNotchable`, `isMillable`, `problemKind`, `rodSetLayout`, `stlPieces`.
- `shape_tools.{h,cpp}`: the tool tabs' tasks per grid (`isNudge` the one test of a nudge) and the grid editor's cell tools.
- `solve_setup.{h,cpp}`: `solveRefusal` and `prepareShapesForSolving`, the Document's rules before a solve, which the Python module and the CLI's `--save` call too.
- `tilt_fit.{h,cpp}`: `TiltFit`, a problem's pieces tried at the other tilts of the tray (decision 0056): every board of each tilt solved, the boards' assemblies one list through `AssemblyForms`.
- `tray_board.h`: a tilted tray's board and the pieces on it (`fillTrayBoard`, `onTray`, `keepOnTray`, `fitToTray`; `setScratchBoard` and `boardTakesNone` for the jobs' own puzzles; internal, defined in `document_tilted.cpp`).
- `unsaved_changes.{h,cpp}`: what changed since the save (`Document::unsavedChanges`): `ChangeBase`, a digest of each part of the saved state by the document's ids (the writer's text of the part hashed, the parts a problem names under their places in the base, a shape's cells from the voxel's bytes, a problem's solutions by their ids and disassembly stamps, and where they are few by the text the file writes of them, `ResultsBase::content`, so that the same solutions found again are the file's), `changeStateOf` (a part removed and made again the same stands under the base's id) and `compareChanges`, the list of how the document differs from it: its kinds, severities, words, the rows made one, the limit and the caps; and the line of a solve that runs or of a paused sliding or stacking search: what the cache folders hold of it (`searchOnDisk`) and whether the saved file carries it on, by the name the file's problem gives its searches (`SearchBase`) and the solve as its session has it (`RunNow`; of a running one, what a save made beside it wrote, `RunInFile`), and the line of a search saved under a name the problem had that the document no longer finds (`searchOnDiskNamed`: the saved file's name, which Save would leave behind, and those the document's own solves started under, `SearchesMade` from `Document::searchNames_`, with whether an undo or a redo brings the solve back); the solutions a merge brought told "merged from <file>" under a line for that file (`ChangeKind::Merge`; `ChangeContext::merged`, from `Document::merged_`: kept per document as the edit counts are, by the merges' steps, their undo and redo, and what a rescue copy carried); and the base a rescue copy carries (`changeBaseText`, `changeBaseFromText`: versioned text keyed by the copy's places (version 2, from before merges, read as 3 with none; 2 and 3 hashed a problem's uid into its definition, version 4 does not: `ChangeBase::uidInDefinitions`, `io::kProblemUid`), a problem's new solutions and those merges brought as runs of them; version 5 adds what opening the file dropped or converted, `ChangeCarried::opened`, version 4 read as one with none; version 6 the first save's question, `ChangeCarried::firstSave`, `FirstSave` defined here); the entries of what opening dropped or converted (`OpenedChange`, `ChangeContext::opened`, `ChangeKind::Opened`, `openedEntry`: the one part of the list that is told, not compared, the first of its severity); `historyDigest`, what a shape's or a problem's saved state is remembered by in the file (`was`, decision 0044 amended): saved in files, so the hash and the texts behind it never change.

Rules (decisions 0011, 0014, 0015, 0027, 0033, 0039, 0044, 0045, 0056, 0057, 0058, 0062):
- The owner calls the document from one thread. A command checks first and changes after, so a
  refused one changes nothing; each is one undo step (a drag's group still gives every change a
  revision), the start of a run or a take-apart too (0011's amendment; `solveAbort` is not
  undoable), and adds its bits to `lastChange_` beside its helpers', never over them. `poll()`
  puts in what background work did as a revision of its own.
- While a run, an analysis, a tray's placement fit or a try of its other tilts is active
  (`solving()`), shapes, lists and the solving problems are frozen; runs and analyses only read
  shapes (hotspots reset and caches warmed before the first starts) and write their own problem,
  so they run side by side. `solveAbort` is the hard stop of a solve under way and refused
  otherwise: a finished run's solutions go by `deleteSolutions` or the undo of its run. A save is
  refused by a background job, never by a run: a running problem is written as its run's save
  copy, never read live; its `was` and game, and the shapes' `was`, wait for the runs' end; and
  the document stays unsaved while a run the file is behind is active.
- A solution is found by its id under the solve's lock (a run moves solutions about); ids and
  `Problem::solutionsVersion()` never repeat (a problem an undo swaps in counts on, `countOnFrom`).
  Names and notes refuse what a file cannot hold (control characters; line breaks in names).
- Sliding: a command works on one problem's starts and goals; an edit of a
  board keeps, in every problem on it, the stamps whose cells survive and
  removes the others with a notice (`ChangeSet::notice`). What the
  original grayed out is refused (groups, the count of a piece a stamp
  needs), but for its problems: made, copied and deleted as on other grids.
- The Play tab's games are held beside the document (`play_`, by problem id),
  in no undo step or `ChangeSet` but a merge's (`SnapshotKind::Game`): `setPlayState`
  moves no revision, sends nothing, leaves `dirty()`, works during a run (the writers
  take the live games). `playUnsaved()`: a game differs from the file's; a removed problem keeps its.
- The list of unsaved changes (0057) compares the document with the base taken at an open, a
  New or a save (`takeBase`, of what was written), never a log: it is empty exactly when the file
  would be the same, but for a hotspot, the move a game shows, a running solve, equal shapes
  swapped and a cache search (the change audit). A take-apart set in place stamps its solution.
  A paused search is carried on only where the file's problem names its searches as this one's;
  any doubt, or a search nothing finds now, is lost. Folders are only read; a rescue copy's
  unfit base is refused. An open with a loss, a conversion or a BurrTools origin leaves the document unsaved (`openDirty_`, the list's `Opened` entries, `openedChanges`) until a save; cleanups alone leave it clean. `firstSave_` (burrTools, newer or none) is set at the open, kept by Convert grid, carried by a rescue copy and cleared only by a save.
- A merge (0058) is one undo step, verified before it is kept (each part taken keyed again
  and compared with the other document's; a mismatch puts all back). The other document is
  only read and no part of this one is removed; a stale list or a running solve refuses it.
- Stacking: since decision 0044 each problem's uid names its search folder, so copies
  have their own. Two problems share one only when both were paused before uids with the
  same rules and stacks; then one run at a time works on it (`sharedSearchActive`: Solve,
  Continue and Abort of the other refused, its saved search not told meanwhile).
- Tilted trays: the board is shape 0, never deleted, copied, moved, edited or a piece.
  A cell edit keeps to whole cells and a shape task that would not is refused; a tray
  change moves each piece to its nearest whole-cell place, and one with none stays where
  it was (`fitsTray()` tells). `PlacementFit` runs an ordinary `SolveSession` per board,
  so a count is what the Solver would find there.
- The other tilts (0056): `poll()` starts a `TiltFit` on a tilted problem's
  finished solve unless its stored `otherTilts` is off (no undo step: the
  solve's); `TrayEdits::tiltsStart` does it by hand for the unfinished tilts
  (a step, `RunKind::Tilts`). Each tilt's result goes in at a `poll()`, a
  revision each, and goes and comes back with the solutions. A tilt counts
  arrangements: one moved by whole cells, quarter-turned (or mirrored) is one.
- Checked against the original: the analysis (`tests/data/analysed_by_original/`, byte
  for byte), the layer drawing (its corner formulas), the playback's tracks (`app_dump.txt`).

## engine

Files in `engine/`:
- `app_log.{h,cpp}`: the engine's lines for the app's log (the `log` setting: `off`, `info`, `debug`).
- `convert_solve.cpp`: `convert.h`'s solving part: the stored solver settings, the solve options in, progress, stats and failures out, and how a save wrote each running problem (`savedSolveJson`, document.save's `solving`).
- `convert.{h,cpp}`: the schema's enum names, the engine's own bounds of its inputs and the JSON of the items (snapshot with the open report, `repairsJson`; summaries, fit, meshes as frames, solution rows, placements, the list of what changed since the save; the solving part in `convert_solve.cpp`, the tray's in `methods_tray.cpp` beside `readTraySettings`).
- `engine.{h,cpp}`: `Engine` (the dispatcher: `handleLine`, `poll`, `run`), `State`, `Settings`, the method table.
- `events.cpp`: `document.changed` and the poll's events (solves, analyses, fits, assembly explorers being prepared).
- `main.cpp`: the process's entry.
- `methods_{color,document,engine,explore,export,merge,playback,problem,shape,sliding,solution,solve,stacking,tray}.cpp`: one file per schema file in `api/` (`document.*` with `edit.*`, `engine.*` with `settings.*`, `shape.*` with `grid.*`); the sliding play calls (`sliding.playStart`, `playReach`, `playReplay`, `playPush`, `setLayout`) in `methods_sliding.cpp`, and the half-built move a pause kept (`sliding.halfBuilt`, `dropHalfBuilt`: a `folder`, never a `path`, held to a `slide-` folder right in `slideFolder`, `slideSearchFolderOf`; the engine reads `partial.bin` for the app); `methods_merge.cpp`: another puzzle file merged into the open one (`merge.*`: the other file read into `State::merge`, a document no window shows and never saved, with the list `app::mergePlan` made of it; `merge.apply` sends `Document::applyMerge` every item's choice as `app::mergePreview` resolves the choices given; `keepUnrecognized` read into `MergeChoices`, the plan's `unrecognized` sent).
- `output.{h,cpp}`: `Output` (lines and frames), `FrameBuilder` (typed arrays at multiples of four, described for the reply).
- `rpc.{h,cpp}`: the error codes (`Errc` → `-32001`…, `data.errc` on every error), `Params`, the ids, `SLE_TRY` / `SLE_CHECK`.
- `wasm_main.cpp`: the engine compiled with Emscripten for the site's demo.

Rules (decisions 0012, 0028, 0043):
- The methods are `api/*.json`, documented in the generated `docs/API.md`;
  a new method follows `api/README.md` (schema, a contract call that
  succeeds, `gen_api_md.py`, `just app-gen`).
- Requests run one at a time in order on the main thread, which alone
  touches the document and stdout. A reply comes before the events it
  caused, a frame before the reply that refers to it (so a notification gets
  no frame); a run's last `solve.state` and an analysis's end come before
  the `document.changed` of their results. The revision clients see never goes back (a new document
  counts on from the old one). Handles hold copies and survive edits; a new
  document drops them, and a merge's other file and its list. Long work (a solve, an analysis, a fit, a try of the other tilts, an assembly explorer's matrix: `explore.ready`) runs on a thread of its own, its stop asked for on the main thread, never waited for there; `solution.page` keeps its order in `State` (`PageOrder`). A write of the document given a revision (`document.save`, `saveRescue`) refuses, writing nothing, when the document held is not that one: an open came first.
- A malformed or oversized line is answered, never fatal; `Params` refuses
  missing, mistyped and unknown fields as the schema does; `core/` never
  sees JSON. An exception outside a handler is logged; the engine ends by
  letting its document go (at end of input, shutdown or a refused write).
- `Settings` carry what the core may not read from the environment (the
  search folders, disk budgets, `searchMemoryGB`: one `MemoryShare` for all
  running searches, 0028) into every solve's options and `document.changes`;
  a `solve.continue` without options of a solve paused in memory goes on
  with its last run's (0043) and these settings as they are now.
- Tested in process (`tests/unit/engine/`) and as a subprocess
  (`tests/contract/`: every message against the schema, every errc one the
  method declares, every method called with success; against the dev, ASan
  and TSan engines).

## cli

Files in `cli/`:
- `dot_level.h`: the level text as burrTxt `--json` read it, and the best level of a solve.
- `main.cpp`: the modes: the solve, `-x`, `-a`, `--save` (the file's version this build's release, `fileWrite`, decision 0062), `--progress`, `--merge` (`mergeMode`: both files opened as documents, `app::mergePlan`, the choices of `--prefer`, `--solutions` and `--keep-unrecognized`, `app::mergePreview`, and with `--out` `Document::applyMerge` with every choice as the preview resolved it, then the save; never onto an input), sliding and stacking puzzles (`--slide-carry-check`, read-only: `printCarryCheck`, `carryCheckJson`; a carried-on search's lines, `printWall`, `wallJson`, and the saved search it deleted, `printFreed`, `freedJson`); Ctrl-C in a sliding `-d` solve (`SlideInterrupts`, the handler that only counts; `SlideInterruptWatch`, the thread that acts on the count, which with no start's search under way stops the assembly search through the run's token, and the next Ctrl-C quits; `SlideStartStops`, a start's stop, save point and move tells, the estimate as the solve session works it out; `interruptEnd`, the run's end): the first stops the search at the end of its move, the second at once, the third quits; `--json`'s `interrupted`.
- `options.{h,cpp}`: `Options`, `parseArgs`, `usage(kind)`: burrTxt's options and rules, burrTxt2's as long options for `--save`, the A/B switches.
- `merge_report.{h,cpp}`: `--merge`'s report, as text (`mergeReportText`: by section each item with its status, the choice made and the others, and the core's words as they are; a line for each file that holds unrecognized data, kept or left out, its text below with `--show-unrecognized`) or JSON (`mergeReportJson`: the plan, the preview and the outcome in the engine API's fields and names, `api/merge.json`, which `tests/cli/test_cli.py` checks it against).
- `text_print.{h,cpp}`: burrTxt's text drawings.

Rules:
- Checked by the regression suite: `just regress` reads its `--json` (the
  best level of equals is the greater text, so it is the same on any
  number of threads), `just regress-text` its text byte for byte.
  `--original-drawings` draws as burrTxt did (wrong shapes below the
  first separation).
- The CLI reads the environment the core does not (`SHAPELOGIC_SLIDE_DIR`,
  `SHAPELOGIC_SLIDE_DISK_GB`, `SHAPELOGIC_PANEX_DIR`,
  `SHAPELOGIC_PANEX_DISK_GB`), and prints what the original's library said on
  stderr from what the core returns.

## python

Files in `python/src/`:
- `module.cpp`: the module's classes, names, docstrings and reprs as the original's; new arguments are keywords.
- `py_{puzzle,shape,problem}.{h,cpp}`: `PyPuzzle` (a `shared_ptr<Puzzle>`), `PyShape` and `PyProblem` (the puzzle and an index).
- `py_solution.h`: the plain values handed out for an assembly or a solution.
- `solution_iterator.{h,cpp}`: `SolutionIterator`, the solve behind `Problem.solve`.

Rules (decision 0018):
- Built when `SL_PYTHON` is `ON`, or `AUTO` and CMake finds Python's headers
  outside sanitizer and cross-architecture builds (`cmake/Python.cmake`, which
  then builds everything position independent). The names are the original
  module's, so its scripts run unchanged: change them only with a reason.
- Python sees only copies or the shared puzzle through an index, read
  afresh at each call; nothing the worker thread reads is reachable from
  Python; the module reads no environment variable (`work_dir`).
- Checked by `python/tests/` (ctest `python`) and by hand under the
  sanitizers (docs/handoff/deferred-7.md).

## web

Files in `web/src/engine/`:
- `api.generated.ts`: the types of `api/*.json` (`tools/gen-api.ts`, `just app-gen`), committed; a test fails when it is stale.
- `app-bridge.ts`: what crosses between the main process and the renderer besides the engine (`window.slApp`'s interface and the checks of what crosses).
- `base64.ts`: `toBase64`, `fromBase64`, without Node (the one copy).
- `bridge.ts`: the engine's messages between the host and the renderer's proxy (decision 0013).
- `client-types.ts`: `EngineApi`, `Reply<M>`: what the client and the proxy both offer.
- `client.ts`: `EngineClient`: `engine.hello` first, typed calls pipelined in order and bounded, errors as `EngineError`, coalescing by key, typed events.
- `dispatch.ts`: `OrderedInbox` (a reply settles before the events behind it are dispatched) and `makeDefer`.
- `errors.ts`: the errors a call ends with.
- `explore-open.ts`: `openAssemblyExplorer`: `explore.openAssembly`, the wait for `explore.ready`, the progress meanwhile, and the cancel that ends the engine's build; for the renderer's explorers and the tests.
- `frames.ts`: `viewFrame` (typed-array views without copies), `attachFrame`, `meshArrays`, `poseArrays`.
- `framing.ts`: `FrameParser` (stdout as lines and frames), `StderrRing`.
- `handlers.ts`: `EventHandlers`, `Listeners`: the one registry of event, status and problem handlers (the client, the host, the proxy), each handler guarded.
- `node-transport.ts`: `NodeTransport`, the engine as a child process (the only Node file here).
- `recorder.ts`: `RecordingTransport`, a session recorded byte for byte.
- `serve.ts`: `serveEngine`: the host's side of the bridge, `admit` for paths (the main process's and the demo's).
- `spawn-failure.ts`: `SpawnFailure`, `EngineStartError`: a failed start with every field the system gave.
- `start-diagnosis.ts`: a failed start's likely cause by code, the Windows exit codes.
- `transport.ts`: `Transport`, the byte pipe the client speaks over; `setOnce`, its handlers set once.
- `write-hint.ts`: the Controlled Folder Access hint of a write Windows refused.

Files in `web/src/main/`:
- `app-ipc.ts`: `window.slApp`'s main side: `installAppIpc` over the groups in `ipc/`, `AppIpcHost` their interfaces joined.
- `app-log.ts`: the app's log file (`logs/shapelogic.log`; one handle, a tick's lines written together), its rotation and the Log File Manager's pages; the engines' stderr and protocol problems in it.
- `cache-files.ts`: View ▸ Manage Cache and Autosave Files: the items (the search a switch was made from an item apart from the search keeping only its newest moves, by their `state.bin` signatures, said to be deleted by itself while the new search's state names it, `sourceNamed`; a search cut by Free Disk and Continue, `BTSLSV10`, the problem's, "being switched"; a deletion of it cut short, `state.deleting`; a search's folders in offload folders part of its item, or one of their own when it is gone; the folders of a deletion here cut short, `deleting-<name>-<token>`, one item being deleted, swept at the next start), every item's state (`CacheItemState`: paused, being switched, kept, deleted soon, not saved, cut short, being deleted, leftover, crash recovery; no words of its own on whether a running solve uses it), `CacheLinks`; the walks an update keeps for the folders no running solve writes, walked again while they changed in the last minute (`WalkCache`, `RECENT_MS`); `deleteItem` refuses only an item a running solve uses (`InUse`, asked of the engines just before the files go: `usesAny`; a kept or deleted-soon search its switch's run holds, `KEPT_IN_USE`), and every search while a closed window's solves still end; a sliding or stacking item's folders renamed first (`renameAway`, one token for all, to a name no search takes up) and then removed.
- `cache-runs.ts`: the running searches in the cache manager (SLIDE-PAUSE-KEEP-WORK F.2 and its Audit A): the runs each window tells (`CacheRuns`, by window; a change told, `changed`, so an open manager lists again; forgotten as its page loads again; a closed window's kept as ending until its engine has ended; an abort asked of a window and its answer, `AskOutcome`: ended, gone, still running, lost, or none within the engine's grace); what every engine says its running solves use, asked at each listing after the walk (`askEngines`, `RunUse`: failing closed, a window closing or an engine that cannot answer counts as in use); a run's one item of the items its folders are (`withRuns`: Solving now, first, its id `run:<window>/<problem>@<since>`, the run's own, with no files before its search wrote one; an engine's run its window has not told, `inuse:`; a switch's source the run holds, by its state (kept, deleted soon, or paused beside a `.making`), an item of its own right after it, `heldBy`; a closed window's runs being paused; whether no running solve uses an item said only after every engine was asked), and Abort and Delete (`abortAndDelete`: refused for a run no longer listed as it was; the run aborted in its window, then the items holding its folders deleted but for the saved searches its abort leaves: a switch's source stays, the solve paused on it).
- `cache-folder.ts`: the cache folder (`CacheFolderManager`): the engines' `slideFolder` and `panexFolder`, moves and deletes.
- `offload-folder.ts`: the offload folder (`OffloadFolderManager`, decision 0050): the engines' `slideOffloadFolder`, chosen or turned off, the folders used before (the cache manager lists them), `diskUse`.
- `cli-tool.ts`: the command line tool the app ships, and its install.
- `diagnostics.ts`: Help ▸ Copy Diagnostics: the report, the system checks on request.
- `engine-hash.ts`: the engine's SHA-256 against `engine.sha256`.
- `engine-host.ts`: `EngineHost`: one engine per window, restarted when it dies, its status told; `STOP_GRACE_MS`, how long a stop (and Abort and Delete) waits for a run to end.
- `engine-stops.ts`: `EngineStops`: the engines of closed windows until they have ended (their solves pause first; `stop`'s `ended`, told once one has, after it is no longer counted); a quit waits for them, up to `QUIT_WAIT_MS`.
- `engine-path.ts`: where the programs are (`programFile`, `builtProgram`, `findProgram`, `findEngine`): the `.exe` and `build/<preset>/{engine,cli}/` rule of the app, the tools and the tests.
- `env.d.ts`: what electron-vite puts into the main process at build.
- `export-file.ts`: `writeFileSafely`, an export written as the core writes a puzzle; `ExportGrants`.
- `goal-window.ts`: `GoalWindows`, the Play tab's goal picture in a window of its own.
- `gpu-check.ts`: WebGL2 at start-up on Linux.
- `health.ts`: the "App Health" block logged at every start.
- `index.ts`: Electron's main process: windows, hosts, IPC, menus, files the system opens, the app's scheme, the OS shutdown (powerMonitor's `shutdown`, Windows' `session-end`).
- `ipc/backups.ts`: the save backups around a write of the puzzle file (only of a path the window may save to: handed it, and `PathOwners.mayWrite`), listed, read (its file and the file it is of granted for Restore; a record for the details, granting nothing), opened as a copy in a new window (`openCopy`, the file named by main from the id) and deleted by id; a backup handed to the window as a file to open told as one (`sl:backup-at`: its untitled copy's name and time).
- `ipc/cache.ts`: the cache folder's choice and its disk's use; the offload folder's choice; the cache manager's items (the offload folders' with their searches; the update walking again only what running solves write, the closing windows' engines' and the folders the engines named last; every engine asked after the walk, `engineUse`), deletes, links, each window's runs under way, Abort and Delete (the abort asked of the run's window, naming the run by its `since`) and Show Solve (that window raised and told).
- `ipc/cli.ts`: the command line tool's info, install and uninstall.
- `ipc/engine.ts`: the window's engine: `sl:call`, the first document, Try Again, held commands, Copy and Save Diagnostics.
- `ipc/files.ts`: the open, save and folder dialogs (`KINDS`), the export grants and writes, a dropped file's grant.
- `ipc/log.ts`: the Log File Manager's pages, Clear, close and Export.
- `ipc/register.ts`: `registrar` (`handle`, `on`, `sync`: the sender checked once), `post`, `startDir`, `logRefusedWrite`.
- `ipc/rescue.ts`: the rescue copy's record: written by the window's engine, read, cleared.
- `ipc/store.ts`: the stored settings and layouts, recent files, the app's info, the update check.
- `ipc/window.ts`: the menus' state, the close (and its wait for the end of a move, `sl:close-waits`), New Window, a file's owner (`sl:claim-path` answers whether the window holds it read-only; a save backup read-only, claimed by none), the goal window, the help links (`openHelp`).
- `menu.ts`: the menus' template from the menu state (Electron's types only).
- `path-grants.ts`: `PathGrants`, the files a window's engine may be given; `settingsRefusal`.
- `path-owners.ts`: `PathOwners`, which window owns a file (decision 0036); `mayWrite`, the files a window may save to.
- `renderer-watch.ts`: `RendererWatch`: a window's page that crashed reloaded (three times a minute, then asked), one that hangs asked about; `CLOSE_TAKEN_MS`, how long a page may take to take a close.
- `replace-file.ts`: `replaceFile`, `replaceFileSync`: the one way the main process replaces a file (a temporary file of its own, synced, renamed); `tempName`, `isTempOf`: those files' names (the log's compression streams into one).
- `rescue.ts`: `RescueStore`, `RescueSlots`: the rescue copies (the window's engine writes and opens each one: `document.saveRescue`, `document.open` with `as`); the record keeps the engine's `base` (at most `MAX_RESCUE_BASE`), or else its `firstSave`, which the reopen gives back.
- `save-backups.ts`: `SaveBackups`, the save backups in the app's data folder (`save-backups/<16 hex of the path>/`: `file.json`, each backup's bytes and record): kept around each write of a puzzle file (a `before` copy of a file not the newest backup; none for the same bytes), listed, read, deleted by id, swept at the start at 90 days (a broken record by its file's time; what is not a backup left alone); the same bytes judged by the newest backup's own bytes, never its record's digest; `writeRefusal`, no call writes into the folder or opens a file there as its own (without `as`); `copyOf`, such a file opened as a file is an untitled copy (its name and time), never backed up itself.
- `search-folders.ts`: what both cache modules know of the search folders: the engine's names, `isLockFile`, the walk (`joinWalks`), `errorCode`, the refusals of a search in use (`IN_USE`, `KEPT_IN_USE`, `CLOSING`, `UNANSWERED`), the name a deletion renames a folder to (`deletingName`, `deletingOf`).
- `security.ts`: the Electron security checklist as data and pure functions.
- `startup-line.ts`: each window's Startup line.
- `state-store.ts`: `StateStore`, `state.json`.
- `updates.ts`: whether a newer ShapeLogic is out (GitHub's latest release); `VERSION_PATTERN`, the app's and the tools' one version pattern.
- `window-closes.ts`: `WindowCloses` (Electron-free): each window's close held until its page takes it (else the native question after `CLOSE_TAKEN_MS`), kept taken while the page waits for the end of a move (`waits`, until the page closes the window or gives it up, or a reload); the quit asking the windows in turn, the focused first, going on past one that waits, quitting once the last has closed; an OS shutdown or logout closing every window at once with no question, once however often it is told (`shutdown`, `shuttingDown`, `delayShutdown`).

Files in `web/src/preload/`:
- `index.ts`: exposes `window.sl` and `window.slApp`; keeps the commands that come before the page listens.

Files in `web/src/demo/`:
- `demo-app.ts`: the demo's `window.slApp`: no menus, dialogs or files.
- `engine-bridge.ts`: the demo's `window.sl` over the browser engine; refuses a search.
- `engine/shapelogic_engine.d.ts`: the Emscripten module's types.
- `main.ts`: the demo page's entry (`site/public/demo/`, `just site-demo`): the examples and their played runs.
- `wasm-transport.ts`: the browser engine as a `Transport`.

Files in `web/src/challenge/`:
- `api.ts`: the page's calls to the challenge API (`site/challenge-api/README.md`), each with a time limit, never throwing (`ok`, `refused`, or `unreachable`: no answer, 429, 5xx); `fetchStartToken` (tried within 4 s of the first move), `sendSolve` (a refused start token sent again without it, as untimed, its resend key kept), `newResendKey`; the reads (`leaderboards`: every board's first rows and the player's ranks in one request; `leaderboard`, `rank`, `solve`) through the browser's cache unless fresh.
- `boards.ts`: the leaderboards of the site's Astro pages `site/src/pages/challenge/[set].astro` (`/challenge/<slug>/`, a puzzle's page: its boards, their pictures, their leaderboards, its file; the cards of `/challenge/`, `index.astro`, with how moves count, the credit and `#privacy`, grouped and worded by `site/src/challenge-sets.ts`) and `leaderboard.astro` (`/challenge/leaderboard/?c=`, fifty rows a page), built beside the play page as `/challenge/play/boards.js`: it fills each `data-ch-board` element (the rows as text: rank, name, moves, date, replay, no time, names in a `<bdi>`, the player's own marked, "Your best", "No solves recorded here yet", "Leaderboard unavailable"); the boards of ten from one request (`/v1/leaderboard/all` with the player's best solves), a paged board from its page.
- `challenge.css`: the challenge page's look: the app's light and dark tokens by the system's theme, the Play board's rules from `styles.css`, the header line centered, the board fitted to the viewport (touch moves pieces, never the page) with the game's buttons at its top right (one column; columns of three filled top to bottom with the goal shown, the goal under them), a phone's screen and menu (`body.ch-phone`, `layout.ts`), the congratulations dialog, the replay's transport.
- `challenges.ts`: the website challenge's registry (docs/PLAN_FINISHED/CHALLENGE-PLAN.md): each challenge a problem of a puzzle version, every version's snapshot, `registryProblems` (ids, snapshots, limits, no two challenges one game); platform-free.
- `dialog.ts`: `SolveDialog`, the congratulations dialog (a modal `<dialog>`, Esc is Skip): the moves and the solve time (the only place the page shows it), what became of the solve (being sent, its rank, out of reach with Retry, refused, past the record limit), the name field and Save name once recorded, Download my moves, See the leaderboard.
- `env.d.ts`: the page's build-time constants (`challenge.vite.config.ts`'s `define`: the test challenge, the API's origin, the page's version).
- `goals.json`: the `/challenge/` pages' board pictures (`tools/challenge-goals.ts`: the play page's Show goal, `goals`, and its board at the start, `starts`, taken in Chrome; each file's size and SHA-256, and the look's it was drawn in, null for a version without a look), read by `site/src/challenge-sets.ts` and the challenge pages.
- `host.ts`: the page's side of `renderer/play/board.ts`: `boardModel` (the board drawn from the snapshot in the version's look, its problem's own tray's floor and border, no goals, no names), `goalBoard` (Show goal's board: every piece on its goal), `boardPicture`, `boardBorder`, `challengeHost` (a `BoardHost` whose `reach` and `pushes` are the rules' at once, stops and a push's moves unmarked: the page asks the goal after a move; a straight drag past a piece's last stop pushes the row ahead, always, and `pushed` hands the push's moves to the page).
- `index.html`, `main.ts`: the challenge page (`/challenge/play/?c=<id>`, built into `site/public/challenge/play/` by `tools/build-challenge.ts`): its markup and CSP (`connect-src` the API's origin, written at build), and the entry that finds `?c=` (an unknown id links to `/challenge/`) and `&replay=` (`replay.ts`); its imports reach no shell, Solver, document or engine module (`tests/unit/challenge/imports.test.ts`).
- `layout.ts`: `PageLayout`, where the play page's parts go for the screen (stage 11): wide (the buttons beside the board), upright (a phone or a narrow window: the counter, Undo, Redo and Menu above the board, the goal under it), sideways (a phone: the board as high as the screen; beside it, where there is room, a column with the goal (in the menu where it would be too small) and the counter, Menu, Undo and Redo under it, otherwise the four over the tray's top corners); the menu, a modal `<dialog>` the parts are moved into (Restart, the notes); followed as the screen turns.
- `look.ts`, `looks/`: a puzzle version's look (stage 11): its pieces', floor's and tray border's pictures as web-sized files in `site/public/challenge/puzzles/<name>/` (each tray's, `trays`, where the problems lie in trays of their own: Climb Pro), the manifest `looks/<name>.json` (`tools/challenge-look.ts` from the user's file, through the release engine; the source's and each file's SHA-256, checked by `tests/unit/challenge/look.test.ts`), `lookOf`, `trayLook`, `lookFiles`; a presentation layer the rules never read; platform-free.
- `my-solves.ts`: what the page keeps besides the game: the player's solves (pending with their record until the API answers, then recorded with id, rank and edit token, or refused; capped), the last name, the game's start token; `withMemory`, a store that keeps in memory what localStorage refuses; platform-free, the store passed in.
- `names.ts`: the names a challenge solve may carry: `cleanName` (NFKC, trimmed, spaces collapsed; 1 to 24 letters, digits, spaces and `. _ - '`, none drawn blank; Latin not mixed with Cyrillic or Greek; no address or link; a short block list on a folded form, look-alikes read as Latin letters), `NAME_REFUSALS`; the page and the API Worker both check with it; platform-free.
- `page.ts`: `ChallengePage`: one challenge played: the board, the counter (the record's counted moves), Undo, Redo, Restart (asked first; a new game after a solve and once no solve of the game can be recorded), Show goal (the finished tray as a second board beside it, a third of the width, under the buttons; on a phone always shown, `layout.ts`), a push of a row logged as its moves, one action each, made at one moment (`actAll`: the moves after one that gives the goal are not made), the line past the record limit, the Solved banner and its live announcement; the game timed from its first move with no clock shown (the dialog says the solve time); the game kept in `localStorage` after each action; the start token asked for at the first move, a solve within the limits kept with a resend key and sent at once (`dialog.ts` says how it went), pending solves sent again by Retry and on each load; what localStorage refuses kept in memory.
- `progress.ts`: the page's game: each action logged with its time as the solve record wants it (`act`; a move at least the 100 ms floor after the action before it, so a push's k moves made at one moment are logged 100 ms apart and its times run ahead of the clock by (k − 1) × 100 ms until the player pauses), the game through `renderer/play/game.ts`, the solve that ends it (`isGoal`), `recordable`, `gameFull` (a log past `MAX_LOG`, or a game begun more than `MAX_MS` ago: Restart then begins a new game), the text kept per challenge and version (`progressText`, `restoreProgress`: a game the rules refuse is dropped); platform-free.
- `puzzles/`: each puzzle version's rules snapshot (`<puzzle>.json`, `tools/challenge-snapshot.ts`, checked against the release engine by `tests/engine/challenge-snapshot.test.ts`: `heart8-v1`, `heart8-v2`, `kuroko-dairu-v1`, `climb-pro-v1`, `runaway-v1`, `puzzle-abc-v1` and the two test puzzles); never edited once shipped.
- `replay.ts`: `ReplayPage`, a recorded solve played back on the page's board, read only (`?c=<id>&replay=<solve id>`): who (in a `<bdi>`), moves, date (no time, as on the leaderboards); Start, Back, Play, Step, End, a slider and the speed, each move drawn along its route; Download moves.
- `rules/board.ts`: the challenge's play rules, the board (decision 0051): a snapshot's problem made ready (`boardOf`: cells, the holes of each outline, none with nested slides off, the goals), a `Position` (`positionOf`, `startPosition`, `placesOf`, `movePieces`), `isGoalPosition`, and the scratch play.ts works in, marked by stamps (`stampsOf`) so a call cut off mid-way leaves nothing a later one reads; ported from `slide_board.{h,cpp}`, `sliding_play.cpp` and `layoutRefusal`; platform-free.
- `rules/play.ts`: the rules the challenge page plays by and the API Worker verifies with (decision 0051): `reach` (playReach's groups and stops, in its order), `checkMove`, `isGoal`, `replay` (playReplay's refusals, word for word), `routes` (fewestTurns: the route a replay draws a move along), `push` (playPush: a row pushed ahead of a dragged group, one move per unit, its lengths and refusals word for word, `PUSH_REFUSALS`; the page's only, never the Worker's), and the same of a `Position` (`reachAt`, `checkMoveAt`, `replayFrom`, `routeAt`, `routesFrom`, `pushAt`, `nestedGroup`); ported from `sliding_play.cpp` (with its `Pusher`) and `slide_board.cpp`; platform-free.
- `snapshot.ts`: the snapshot's types, `sameGame`, `puzzleVersion`; platform-free.
- `solve-format.ts`: the challenge's solve record (`shapelogic-challenge-solve` 1): `parseRecord` (strict, with the limits and the optional `token` and `resendKey` the server reads and never stores: a log of `MAX_LOG` 4000 actions, a body of `MAX_BODY_BYTES` 128 KB, set by the CPU the API Worker has: decision 0052), `pathOf` (the log through `renderer/play/game.ts`, so Undo, Redo, Restart and merges count as in the app), `isRecordable`, `verify` (the record limit before anything else of the log, then its moves and times, the 100 ms floor, the rules' replay and the goal; `pathHash`, SHA-256 by Web Crypto), `toSlmoves`; platform-free.
- `standings.ts`: what the leaderboards show: a leaderboard reply read field by field (`standingsOf`), every leaderboard's in one (`allStandingsOf`), the player's best kept solve (`bestOf`, `bestIds`, `bestText`), names, dates, pages; platform-free.
- `stored-solve.ts`: a stored solve as the replay plays it: the API's reply read back as the record sent (`storedSolveOf`), its counted path checked with the rules, each move's route and the places after it (`replayableOf`); platform-free.

Files in `web/src/renderer/`:
- `assets.d.ts`, `env.d.ts`: the renderer's ambient types (pictures by URL, Vite's environment).
- `engine-proxy.ts`: `EngineProxy`, the client's interface over `window.sl`.
- `index.html`, `styles.css`: the page and its shared sheet (the mockup's body and style, compact, left alone by Prettier: the tokens, the shared controls, the layout, the densities, the static markup's rules). A rule naming what one module writes is in that module's sheet (`<module>.css`, imported by it, after `styles.css`); a section a module draws is an empty mount point here.
- `main.ts`: the renderer's entry: the stored settings and layouts, then the shell.

Files in `web/src/renderer/state/`:
- `edits.ts`: `Edits`: a mutating call awaited until the page shows its revision; `refuse`, `refuseList`; `#stage[data-busy]`.
- `other-tilts.ts`: the words of a tilted problem's other tilts (decision 0056): the Solutions card's tabs (`tiltTabs`), another tilt's empty card and foot, the Run section's line and its offer (DOM-free).
- `placements.ts`: the words of a tray's Placements dialog.
- `revision-waits.ts`: `RevisionWaits` and `whenShown`: calls waiting for a view to show a revision, released by a newer document too (DOM-free).
- `save-backup.ts`: a save's backups (`beforeSave`: the changes list and the `before` copy before the write, the file backed up after it with the list or the repairs and the reason, `SaveWhy`); a backup not kept fails no Save or Save As, its words come back; a cleanup save on open, and the first save over a BurrTools or newer file (unless Save Anyway: `withoutBackup`), are made only once the `before` copy is kept (`backupFirst`) (DOM-free).
- `solves.ts`: `Solves`, the solve records, one per problem: the run, an analysis, the try of the other tilts (DOM-free).
- `stacking.ts`: what the stacking screens work out (DOM-free).
- `store.ts`: `Store`, the mirror of the engine: status, info, settings, `Snapshot`, `generation`, `whenRevision`, the documents' replacements (`rescuedAt`: the revision of the rescue copy reopened), `save` (`playSource.flush()` first: the Play tab's last changes sent; backed up around the write, `backups`: save-backup.ts; the revision the store showed given, so an open the engine took first makes it `superseded`), `flushPlay` (the same flush waited for at most a given time, before a question), `sendGame` (`document.setPlayState`; `playSent` counts the answers), `unsaved` (`dirty`, or `playUnsaved`: the newest of the snapshot's and a sent game's answer, or `unsavedRepairs`: what a failed cleanup save on open did not write, until a save does), `wantedSettings`.
- `tilted.ts`: a Tilted Square puzzle's words and `trayPicture`.

Files in `web/src/renderer/shell/`:
- `app.ts`: the shell put together; the status line.
- `cache-events.ts`: the word that cache files were deleted in this window, and that the runs a window told changed (`CACHE_RUNS_CHANGED`, from the main process).
- `cache-files.{ts,css}`: the Manage Cache and Autosave Files dialog: updated every 5 s while open and at once when a window's runs change, its rows updated in place by id (`drawList`, `patchRow`: selection, scroll, focus and the details' parts kept), the state badges (Solving now with its activity mark, still under reduced motion), a running search's Show Solve and Abort and Delete…, the status line of a run that ended.
- `cache-notice.{ts,css}`: the notice at the start of what the cache folder holds.
- `cache-text.ts`: the cache files' words (DOM-free): every state's badge (`STATE_WORDS`), the rows (`rowParts`; a search a run holds, `heldOf`), the details as parts, the buttons (a held search's Delete… off), the question before a delete or an Abort and Delete (the switch's source said to stay), which item stays selected (`followSelection`), a run's end (`endedNote`) and what a run does now (`runDoing`).
- `changes-list.ts`: `showChanges`, the list of unsaved changes (`document.changes`, with `Store.unsavedRepairs`) drawn into the Unsaved changes question and the unsaved mark's dialog: listing, then the answer, or "could not be listed" after 2 s or an error, never holding the question up; asked again while shown.
- `changes-text.ts`: that list's words (DOM-free): the groups (lost if you don't save; the searches, whose lines say which choice loses them; the changes), the origins, the changes undone, Don't Save's tooltip, the unsaved mark's tooltip (its first four lines).
- `cli-tool.ts`: the Command Line Tool dialog.
- `close-banner.{ts,css}`: `CloseBanner`, the banner over the stage while a close (a quit, the puzzle's close) waits for the end of the move: a line per solve, counted on each second, Close Now and Don't Close.
- `color-picker.{ts,css}`: the color picker in the popover.
- `command-gate.ts`: document commands held for the first document or while a dialog is open, or dropped once the engine failed.
- `confirm.ts`: a question before an action that cannot be taken back.
- `cursors.ts`: the editing tools' pictures and data-URL cursors.
- `dialog.{ts,css}`: modal dialogs (`askChoice`, `tell`, `VIEW_LOGS`, `onDialogsClosed`, `trapTab`); the confirmations and the bulk range dialog are of them. Buttons with a description are rows of the body (`choiceRowsHtml`: the button, its description beside it, More info… opening its details in place). `askChoice`'s extras: modal only, the wide card, and words behind a Details fold below the text (`detailsFoldHtml`).
- `dark-theme.ts`: `isDarkTheme` apart from the settings (`theme.ts` re-exports it), so `play/board.ts` draws on the challenge page without `prefs.ts`.
- `dom.ts`: the DOM helpers (`setHtml`, `markSelected`).
- `dropped-notice.{ts,css}`: what a change did beyond what was asked (`document.changed`'s `notice`, and the solutions or paused solves an edit of shapes removed, its `dropped`, told once a step): Undo through `history.ts`'s `undoStep`, Continue, and Don't notify me again for this puzzle, a flag in the page's memory until another document takes its place; both at once are one dialog of `questions.ts`.
- `dropped-text.ts`: that notice's words (DOM-free).
- `engine-failure.ts`: the dialog when the engine cannot start.
- `escape.ts`: Esc's step-back order.
- `files-order.ts`: the order File ▸ New lists the grids in.
- `files.{ts,css}`: `Files`: New, Open, Save, Save As (with solves running too, none paused: `savedForGood`, a solve running on behind the file no change to save again; each backed up, a backup not kept said at each save: `write`'s `why`), the cleanup save on open (`fixOnOpen`: a file opened by its path with the engine's `saveOnOpen`, not where it is held read-only; a failure keeps the repairs unsaved), the first save's question of a BurrTools or newer file (`askFirstSave`: the snapshot's `firstSave` alone; then its original kept first, else "Save without a backup?": `keepOriginal`), the Unsaved changes question (its list, `changes-list.ts`) and the same list from the unsaved mark, the window's close (at the end of the move: the pauses at the moves' ends asked before the Unsaved changes question, `askSolves`, then `waitForMoveEnds`, the banner, the kept answer carried out after; a close's Save that fails gives the close up, `giveUp`, the solves it paused carried on and the error saying so; Audit B's findings 1 and 4), recent files, drops, paused solves, read-only files, a save backup restored (`restoreBackup`) or opened as an untitled copy (`openCopy`, and a backup opened as a file: `load`).
- `help.{ts,css}`: the F1 dialog over the one table, About, the Notes dialog.
- `history.ts`: undo and redo, named by `edit.history` (the step is `Store.undoRedo`'s: a merge's step sends the Play tab's games before it and reloads them after); `undoStep`, the undo key's undo for a dialog's Undo.
- `html.ts`: `esc`, for modules the unit tests run without a DOM.
- `icons.ts`: the line icons.
- `imports.{ts,css}`: `Imports`: File ▸ Import and Export ▸ Puzzlecad, Edit ▸ Convert Brick Grid Type.
- `keyboard.ts`: the keydown handler: an action from the table, handlers per action.
- `keys.ts`: **the one keyboard table** (webui-spec.md section 6).
- `layout.{ts,css}`: the rail, cards, 3D focus, layouts per workspace; `setWorkspaceShown`.
- `log-export.ts`, `log-files.{ts,css}`, `log-rows.ts`: the Log File Manager: its Export choices, the dialog, its rows.
- `menus.ts`: `Menus`: the menu state sent to the main process; commands to their handlers.
- `merge-tree.ts`: `MergeTree`, File ▸ Merge 2 Puzzle Files…'s list as a tree (sections; a problem's solutions, game, settings and paused solve under it; what is the same folded), each item's choice and checkbox, a section's tri-state, the filters, Select all and none over the items shown, the needs only the other file has followed (the rest are the engine's to resolve), the choices sent (`mergeParams`, with whose unrecognized data is kept); the checkboxes of each file's unrecognized data (`keepBoxes`, `KEEP_DEFAULTS`) and More info's words (`unrecognizedWords`); the words of a merge made (DOM-free).
- `merge.{ts,css}`: `Merger`, File ▸ Merge 2 Puzzle Files…: the other file chosen and read (`merge.open`), the list (`merge.plan`, the Play tab's games flushed first) or the refusal, the dialog (the tree and its keys from the one table, the detail pane with a shape's two pictures in the STL dialog's preview, `merge.preview`'s summary asked again after each change; below the list a checkbox "Keep unrecognized data from <file>" for each file that holds some, with More info…, a dialog over it, `#mergeUnrecognized`, the data as text in a code view), Merge (`merge.apply` with the choices the preview resolved, its revision waited for), `merge.close` however it ends; `MergeHost.merged` is where the Play tab hears of the games merged (stage 8).
- `new-grid-images/`: File ▸ New's example pictures.
- `new-grids.ts`: what File ▸ New says about each grid (`NewKind`).
- `open-text.ts`: what opening a file did, in words (DOM-free): the cleanup save on open's flash (`fixedText`) and its failure's (`notFixedText`); the repairs a failed one left, among the edits of the list of unsaved changes (`withRepairs`).
- `paths.ts`: `baseName`, `puzzleStem`: file names as the dialogs show and propose them (DOM-free).
- `panel.{ts,css}`: a non-modal window over the workspace (status window, debug statistics).
- `persist.ts`: the settings and layouts kept across sessions.
- `picture-keep.ts`: what the picture cache keeps: the hashes and stack keys a snapshot names, the pictures a dialog holds; the rest let go, textures first (DOM-free).
- `picture-math.ts`: a sliding piece's picture to its cells (DOM-free).
- `piece-colors.ts`: the original's `pieceColor` table and jitter; board colors.
- `piece-images.ts`: pictures fetched once per hash and decoded once (decision 0038); `stackPicture`; only what the document names is kept (`keepPicturesOf`).
- `popover.ts`: the popover menu, drawn over the dialogs (a dialog's menu takes the arrow keys, Tab and Esc first).
- `prefs.ts`: the settings as the client holds them: one record per setting (`PREFS`: default, kind, choices or range, the engine's name), from which the type, the defaults, `validPrefs` and the one engine map (`engineSettingsOf`) come; a disk held one way at a time (`diskLimitChange`, decision 0050).
- `questions.{ts,css}`: `askQuestions`, several questions or notices one action raised as one dialog: numbered tabs naming each from the start, one shown at a time with its own buttons, an answer moving to the next (`closesRest` closing the rest), ← / → between them.
- `release-notes.ts`: a release's notes as HTML for the update dialog.
- `rescue.ts`: `Rescue`: the rescue copy written while `Store.unsaved` (the Play tab's games flushed first, written again when one was answered during the write: `#stage[data-rescued-play]`) and offered.
- `save-files.{ts,css}`: View ▸ Manage Save Files: the backups by file, a backup's details, Restore (`Files.restoreBackup`: `document.open` with `as` and `dirty`), Open as Copy (a new window, `Files.openCopy`), Delete and Delete All, Refresh.
- `save-files-text.ts`: that dialog's words (DOM-free): the reasons, the rows, the total, what changed at a save, the copy's name.
- `settings.{ts,css}`: the settings dialog (the cache and offload folders' rows with what their searches take of their disks; `chooseOffloadFolder`, `useOffloadWhenFull` for the Solver's offer).
- `status.ts`: the status bar, flashes, `reportError` (its words alone, `errorText`, and their telling, `tellError`, for an error followed by more words).
- `theme.ts`: theme, density, font size, card widths.
- `tooltip.{ts,css}`: tooltips the page draws itself, the settings read at each hover ("Show tooltips", Minimal's captions).
- `topbar.{ts,css}`: the file's name (ellipsized in `#fname > .fn`), path and unsaved mark (a button after the name, never cut off: its tooltip names the first changes, a click lists them); the window's title.
- `tray-border.ts`: a tray's border as the views share it (decision 0046).
- `updates.{ts,css}`: the update check and its dialog.
- `widgets.ts`: the one stepper (`stepperHtml`, `wireSteppers`), switch (`switchHtml`; Space and Enter by `pressSwitch`), rename in place, list keys and keyboard map (`keysHtml`).

Files in `web/src/renderer/view3d/`:
- `board.ts`: a stacking board in 3D (`boardBoxes`, `BoardScene`, `BoardView`).
- `camera.ts`: one orientation quaternion; orbit, pan, zoom, Home and Fit; the arc-ball.
- `depth-order.ts`: `paintingOrder`, the vector image's back-to-front order (DOM-free).
- `extent.ts`: a space's size in mesh units (`gridExtent`), `cellToMesh`, `placedAt`, `isCubeGrid`; held to `engine.info`'s rules by `tests/engine/extent.test.ts`.
- `labels.ts`: the Solver view's piece labels, and a tray title's texture (decision 0046).
- `layer.ts`: `ViewLayer`, one puzzle kind's part of the view (reload, resolution, look, the Puzzle view's drawing), `LayerHost`.
- `material.ts`: the faces' shader: the original's colors and light.
- `mesh.ts`: a `MeshFrame` as three.js geometry through `meshArrays()`; `disposeBuilt`.
- `meshcache.ts`: meshes by shape, style and transformation with their revision.
- `overlays.ts`: axes, bounds, the layer's slab, drawn again only when their options change.
- `picking.ts`: a raycast's triangle to its cell and side.
- `pieces.{ts,css}`: `PiecesScene`, the Puzzle workspace's pieces scene.
- `pointer.ts`: `ViewPointer`: navigation, picking (one ray a pointer event), the edit host's hover and click, Alt-drags of the Solver's pieces; `ViewMods`, `EditHost`.
- `preview.ts`: the 3D edit's preview, made again only when its ghosts change.
- `renderer.ts`: `ViewRenderer`: three.js, the cameras, render on demand, `capture`, `band`, `tilt`, `turn`.
- `scene.ts`: `ShapeScene`: one shape, its passes, marks, edge lines, overlays.
- `shape-meshes.ts`: `ShapeMeshes`, one built copy of each shape mesh, shared and counted; `MeshSlot`, one asker's loads (the shape view, the pieces scene, the trays, the board).
- `sliding-layer.ts`: `SlidingLayer`: a sliding board's trays in the Puzzle view, the walls and borders.
- `solution.ts`: `SolutionScene`: a solution's pieces posed, framed on the result.
- `stacking-layer.ts`: `StackingLayer`: a stacking puzzle's board (the rod set, the Puzzle's stacking, the player's pegs).
- `svg.ts`: the vector image (File ▸ Export ▸ Vector Image).
- `tilted-layer.ts`: `TiltedLayer`: a Tilted Square puzzle's turn, tray, home view and board cells; in the Solver, another tilt's board in the tray's place (`View3D.setTiltBoard`).
- `toolbar.{ts,css}`: the view's toolbar and Display menu.
- `tray-border.ts`: a tray's border in 3D (decision 0046).
- `tray3d.ts`: `TrayScene`, a tilted tray's outline, walls and cells (decision 0045).
- `trays.ts`: `TrayView`, a sliding board's START and GOAL trays in the Puzzle view.
- `view.ts`: `View3D`: the view put together over its layers and pointer (the look worked out once a task); its state as `#vp`'s `data-*`.
- `viewcube.ts`: the view cube, drawn again only when what it shows changed.
- `walls.ts`: a sliding tray's walls in the Solver's view.

Files in `web/src/renderer/entities/`:
- `border-card.{ts,css}`: `BorderCard`, a sliding board's Tray border section (decision 0046).
- `edit3d.ts`: `Edit3D`, 3D editing.
- `editor-card.{ts,css}`: the voxel editor's card: tools, planes, layers, selection, size, palette.
- `editor-state.ts`: `EditorState`; `planeMap`; `expand` (mirror and span as the core makes them).
- `glyphs.ts`: the editor's pictures.
- `grid2d.{ts,css}`: `Grid2D`, one SVG renderer for every grid over a layer drawing; `buildTilted`.
- `image-dialog.{ts,css}`: Apply image (decisions 0038 and 0047).
- `inspector.{ts,css}`: Transform, Fit & scale, Repair & surface: the buttons of `shape.taskSet`.
- `layer-geometry.ts`: `grid.geometry` by grid, size and layer; the cube's XZ and YZ planes.
- `placements-dialog.{ts,css}`: a tilted tray's Placements dialog (decision 0045).
- `rods-card.{ts,css}`: `RodsCard`, a stacking puzzle's rod sets.
- `shape-cells.ts`: `ShapeCells`, the shape's cells as the engine has them.
- `shapes-list.{ts,css}`: the shapes list (the disc list on a stacking puzzle, the board first on a tilted one).
- `status-window.{ts,css}`: `StatusWindow`, the original's status window over `shape.table`.
- `stroke.ts`: `Stroke`, a drag as one undo step.
- `tilt-card.{ts,css}`: a tilted tray's Tilt & tolerance section.
- `tools.ts`: which tool a press uses; the cube's faces.
- `tray-view.{ts,css}`: a tilted board's Tray and Cells views.
- `tray.ts`: `TrayState`, a sliding board as the Start and goal card shows it (DOM-free).
- `workspace.{ts,css}`: `EntitiesWorkspace`, put together; the frozen state.

Files in `web/src/renderer/puzzle/`:
- `counts.ts`: a part's count as the chips write it, `nextCount`, the groups.
- `layout.ts`: `puzLayout`, `arrange`: the pieces scene's items and labels.
- `piece-card.{ts,css}`: `PieceCard`: the selected piece, its group, the color rules.
- `pieces-card.{ts,css}`: `PiecesCard`: the result, the parts, the library, the fit summary.
- `problems.ts`: `ProblemsList`.
- `slide-card.{ts,css}`: `SlideCard`, a sliding problem's Start and goal card.
- `stacks-card.{ts,css}`: `StacksCard`, a stacking problem's board and stacks.
- `workspace.ts`: `PuzzleWorkspace`, put together; the frozen state.

Files in `web/src/renderer/solver/`:
- `autosave.ts`: `Autosave`, the crash recovery journal (sliding searches and stacking solves written as they run, assembly runs at a save point: the run's kind decides, a sliding puzzle's Assemble Only run is one, `assemblyRun`) and File ▸ Save's brief save point of an assembly solve (`saveFile`: asked when its estimate is under 3 minutes, waited for at most that long, the run carried on; a Save and the journal's save join one `Stop`); decisions 0024, 0034, 0043.
- `boxes.ts`: the Search Options' check boxes in one ordered table (`BOXES`): where each shows, what stores it, its default and setting (DOM-free).
- `cache-links.ts`: tells the main process which puzzle and problem each search folder belongs to, and this window's sliding and stacking runs under way with the folders they use (from Solve on, each run named by when this window first saw it, `sinceOf`, its first folders asked every 500 ms until its search names some, `FIRST_FOLDERS_MS`, then asked again every 5 s while they run).
- `cadence.ts`: when the journal saves (base/save_cadence.h's rule).
- `close-wait.ts`: `CloseWait`, a close waiting for the end of the move (DOM-free): the pause at the move's end for each sliding run worth waiting for that can wait, asked before the Unsaved changes question (`ask`), every other run paused at once once it is answered (`pauseOthers`); ended when every run waited for has, at Close Now (`now`) or Don't Close (`takeBack`), or with a wait Keep Searching took back (`check`); a close taken back or given up after its Save failed (`giveUp`): the waits taken back, the runs it paused carried on, at once or at the end of the move (`CarryOn`), never one the user had paused or was pausing (`pausedAtOnce`, which also names the moves cut; Audit B's findings 1, 2 and 4).
- `carry-text.ts`: the words around a paused sliding search carried on by a switch (decision 0053): the flashes of the switch and the deletion, Abort's words by the engine's word (`abortKeeps`: solve.status's abortKeepsPaused), a refusal's advice (DOM-free).
- `live-preview.ts`: `LivePreview`, the newest `solve.preview` on the view's preview layer (a picture that comes before its problem's parts are read is not kept: the workspace shows it again once they are).
- `long-search.ts`: the notice when a sliding search's Time used crosses 5 and 25 hours in this page (`LongSearchClock`), the ways of searching it offers for the search under way (Continue as Relaxed, Use Less Disk, Start Over with Optimized Paths, Skip for Now; none: no notice; no switch for a search from the start alone, a piece without a goal by sliding.tray's placed) and the options each sends (DOM-free), and a switch's words while it waits for the end of the move (the flash, Activity, the tag and tip, the question Pause asks: Pause Now drops it, or Keep Waiting) and what decides its carry-on (`switchUnderClose`, `switchTakes`); `SolverWorkspace` shows it and makes the choice (a switch: `solve.pauseAtLevelEnd` where the run can wait, else a pause, then Continue with the switch's options, held by a close that waits or a close's Save and switched only if the close is given up; Abort, then Solve).
- `move-end-question.ts`: the dialog runner of that question, shared by Pause and the closes: `askMoveEnd` (Pause: the full question, or null where it pauses at once), `askClose` (the window's close, a quit, New, Open, Import: the full question or the short form in a dialog of its own, `moveEndClose`), `askPending` (while a pause waits for the end of the move), `askClosePending` (a close while a close waits, `moveEndCloseWait`), the answer as `now`, `atEnd`, `cancel`, `keepWaiting` or `takeBack` (Esc: the one that does nothing), `closeMoveEndQuestion` when the run ends.
- `move-end-text.ts`: the words of the question Pause, closing, quitting and closing the puzzle for another (`replace`) ask while a solve runs (decision 0059): `askWhen` (Pause: a sliding move losing over a minute that can wait; the closes: always, full or short), `closeSolves` (each run under way, an assembly run of a sliding puzzle worded as one), what closing does to each kind of solve and what a Save then keeps (it pauses them first), `defaultChoice` (Now when the time left is 4 times the work, 8 from growth), the full and short questions, the question while a pause waits, the waiting line, the flash and the stopping lines by the move's phase; the banner's lines, buttons and flashes while a close waits (`closeWaitLine`, `closeWaitButtons`); a close given up after its Save failed, the solves going on and the moves cut (`cutMove`, `closeGivenUpText`); what Pause does (`pauseStep`, `pauseWaits`) and the page's `pauseAskAfter` parameter (DOM-free).
- `option-text.ts`: the Search Options' names and help.
- `pager.ts`: `SolutionPager`, `solution.page` in pages of 100 by `solutionsVersion`, or one other tilt's kept assemblies (DOM-free).
- `performance.ts`: the Performance Analysis of a sliding solve (once the ends of a search keeping only its newest moves met, the half of the path being made; how such a search is stored, `SlideStorage`, and the level its switch writes again; the move under way's row says it pauses at its end while a pause waits, or that the search switches at its end while the long search's switch waits, `PendingEnd`).
- `player.ts`: `Player`, the disassembly player; another tilt's assembly drawn on its board.
- `poses.ts`: `PoseTrack`, a playback's poses in chunks, interpolated (DOM-free).
- `offload-offer.ts`: the words of the offer to keep a sliding search going with the offload folder when its next move does not fit the cache disk (decision 0054).
- `resume-text.ts`: Saved Search Found (decision 0061): Continue's question on a paused sliding search the Solver tab's options do not name (`resumeAdvice`'s found: its type, depth and the options that differ, its storage, disk and folders under Details; Continue as <Type>'s options and the boxes it sets, `tabChange`; Start Over), and Solve's warning on saved searches of a problem that is not paused (DOM-free).
- `switch-offer.ts`: the words and buttons of Cache Disk Full (Keep Going (Slower), Free Disk and Continue, as Relaxed, Pause, by the stop's fields) and of Continue with the type changed to Relaxed, each button with a plain description and its details; the default, and what Switch by itself makes (DOM-free; decision 0055).
- `search-help.{ts,css}`: About the Search Types, a dialog that only explains (Close, the guide's section by the `searchTypes` help link), opened by any `data-search-help` element (`installSearchHelp`): the Solver card's link on a sliding puzzle, and the foot links of Choose Search Type and the long search's notice, over the question, which stays unanswered.
- `search-help-text.ts`: that dialog's words (DOM-free): which to pick, then each choice under the app's own name (the search types, the disk stop's and the long search notice's ways on, the Search Options' boxes, Settings ▸ Solver's rows), the sliding rules as not search types; `searchHelpShown` (sliding puzzles only).
- `search-type.ts`: the words of Choose Search Type, Solve's question on a sliding board that fits a grid (full search, optimized paths, and with nested slides where the board has the relaxed puzzle Relaxed: sliding.gridAdvice's relaxed), and the options each choice sends.
- `problem-note.ts`: the note beside each problem in the Solver's list (*solving, pausing at move end* while a pause waits).
- `run-card.{ts,css}`: the left card: problems, options (About the search types under them, on a sliding puzzle), the run, the other tilts' try (its Stop, Try other tilts).
- `run-questions.ts`: `RunQuestions`: a run's note at its end, Choose Search Type, Full Search, optimized paths, Continue in the storage the search was saved in (`askContinue`; with the type changed to Relaxed, `askRelaxed`), a search from the start alone, a cache folder that cannot be written, Cache Disk Full at a disk stop and at Continue after it (`offerSwitch`, decisions 0054, 0055; Settings ▸ Solver's When the disk fills; at Continue the switches' room read again from sliding.resumeAdvice and the disk's free space from the main process, `freshOffers`), Saved Search Found at Continue on options that name none of the paused search (`askResume`: resumeAdvice's found, the boxes set through the host, or Start Over; one question at most, none after Cache Disk Full) and at Solve on saved searches of a problem that is not paused (`savedFolders`, `askDropSaved`; not after an Abort here, the workspace's `aborted`); the lookups before a Solve's call counted as edits under way (the host's `track`).
- `run-text.ts`: a run's words over `RunView`: the tag, the empty scene, the status bar, the counters, Activity and Details (a sliding search's storage, a level made in parts, the window's edge; the waiting line while a pause waits for the end of the move, counted on between progress reports; the stopping text by the move's phase, from the solve record's `lastMove`) (DOM-free).
- `save-text.ts`: the words of a save made while solves run (decision 0060; the flash and the status bar's tooltip, from document.save's `solving`), whether Save asks an assembly run for a brief save point (`noBriefWhy`; the page's `briefSavePoint` parameter), the run card's line while one is awaited (DOM-free).
- `settings.ts`: the options over a problem's stored `SolverSettings`; `defaultsOf`; the solvers' names.
- `solutions-card.{ts,css}`: the right card: the list, the player's controls, analysis, Manage; a tilted problem's tabs of its other tilts and their lists, Use this tilt.
- `span.ts`: the time counters as words.
- `stats-panel.ts`: `StatsPanel`, the debug statistics.
- `to-shapes-form.ts`, `to-shapes.ts`: Edit ▸ Convert Assemblies to Pieces.
- `workspace.ts`: `SolverWorkspace`, put together.

Files in `web/src/renderer/explore/`:
- `debug-stats.ts`: the debug panel's report (DOM-free).
- `explorer.{ts,css}`: `Explorer`: the drawer with Placements, Step and Movements.
- `handle-slot.ts`: `HandleSlot`: an assembler handle opened once, closed when its reply comes after the drawer closed (DOM-free).
- `tree.ts`: `MovementTree`, `dragDirection` (DOM-free).

Files in `web/src/renderer/export/`:
- `exports.ts`: `Exports`: Image, Vector Image, STL, Solution Animation; `#stage[data-exported]`.
- `form.ts`: the dialogs' numbers.
- `glb.ts`: `animationGlb`, the solution animation as binary glTF (DOM-free).
- `shape-picker.{ts,css}`: the lists the exports pick shapes in.
- `stl-dialogs.{ts,css}`, `stl-form.ts`, `stl-preview.ts`: the STL dialogs, their words and fields (DOM-free), the preview.

Files in `web/src/renderer/play/`:
- `board.{ts,css}`: a sliding board seen from above as SVG (decision 0039); `PlayBoardOptions` (the smallest cells, a prefix for the drawing's ids so two boards share a page: the challenge page's); a straight drag past the last stop pushes the row ahead only for a `BoardHost` with `pushes` and `pushed` (asked once per group and direction as the pointer first passes the end; the pieces drawn where the engine's moves take them, the `.pl-push` badge, `#playBoard[data-push]`).
- `board-shell.ts`: `BoardShell`, what both boards share (the frame's resize, the pointer, a drag's end, a move's frame loop `animateFor`), `translate`, and `toggleButton` for the buttons beside them.
- `follow.ts`: how a dragged piece follows the pointer, and a push's pure parts: `pushesOn`, `pushAim`, `straightRun`, `pushAt` (the length nearest the pointer, more than half a cell past the one before), `pushDrawn`, `pushText` (DOM-free).
- `game.ts`: `GameOf`, a game's moves and place in them; `madeAll`, a push's moves made one by one (DOM-free).
- `goal-picture.ts`, `goal-places.ts`: the goal's picture for its own window, and what it is told.
- `kind.ts`: `PlayKind`, what the workspace asks of a kind of puzzle.
- `moves-file.ts`: the `.slmoves` file of a sliding game.
- `outline.ts`: a set of cells' outline as one SVG path.
- `room.ts`: where a board stands in its frame.
- `game-sender.ts`: `GameSender`, the Play tab's games sent to the engine (`document.setPlayState`, decision 0039's second amendment of 2026-12-07): the whole game each time, 250 ms after the last change and at least once a second, one call in flight, `flush()` before every reader, the refusals dropped or told once; `reread`, the engine's games taken where a merge (its undo or redo) changed them (DOM-free). Called sending, never pushing: a push is the row gesture.
- `saved-game.ts`: a game as the puzzle's file keeps it (a problem's `<play moves at>`): `playGameOf` (a `PlayState` with its counts, read from the text of a v2.3 file's game, which held `at` inside: `savedGameAt`, `savedGameMoves`).
- `sliding.ts`, `stacking.{ts,css}`: the two kinds (decisions 0039 and 0042); the sliding kind's `pushes` (`sliding.playPush`) and Push Rows (prefs.ts's `playPushRows`, on by default).
- `stack-board.{ts,css}`, `stack-game.ts`, `stack-look.ts`, `stack-moves-file.ts`: a stacking game's board, moves, drawing (DOM-free) and `.slmoves` file.
- `workspace.{ts,css}`: the Play workspace (shown only for a sliding or stacking puzzle); its games sent to the engine as they are played (`game-sender.ts`; `Store.playSource` flushes them), so saves and the rescue copy hold them; offered back the first time the tab is shown after a file with games opens (Restore: the text read kept while the game's moves are the file's, `restored`, so a v2.3 file's game stays saved; Start Over: set aside, an unsaved change), and without the question when the engine's games are not all the file's (a reload of the page, a rescue copy reopened); after the engine's death the games it held sent again over the reopened copy's (the copy this page last wrote, `Store.rescueWritten`, with the same problems in order); after a merge, its undo or its redo, the engine's games read again (`reload`), those it changed replacing the page's.

Rules (AGENTS.md's; decisions 0012, 0013, 0034, 0036, 0043, 0051, 0057, 0063):
- The engine is the truth; the client computes only what the engine cannot
  be asked for in time (the cube planes' squares, the cube's faces, the
  preview's mirror and span cells, a space's size and its cells' spacing:
  `view3d/extent.ts`), each checked against the engine by a test; and, with no engine to ask, the website
  challenge's play rules (`challenge/rules/`, 0051), held to `sliding.playReach` and `playReplay` move by move
  (`tests/engine/challenge-parity.test.ts`). Every mutating call waits for its revision (a new document
  releases the waits); an id kept across an await checks `Store.generation` again (ids repeat).
- `src/engine/` is platform-free (Node only in `node-transport.ts`). The renderer is sandboxed and reaches only `window.sl` and `window.slApp`.
- Decision 0011's frozen parts are refused before any call ("Pause the
  solve first"). While anything solves (`Snapshot.solving`): every shape
  edit, a problem's delete or move, undo and redo; a new or duplicated
  problem still goes in at the end. A problem's own edits only while it is
  itself solved or analysed.
- Undo depth, threads, search memory and the searches' disk space are the
  engine's settings (`Store.wantedSettings` on every new engine); the rest
  are the client's. The main process gives each engine its folders before
  the page may call it, and refuses a page's `settings.set` naming one.
- A path reaches an engine only from a dialog, the rescue record or copy, a drop,
  Open Recent or the system (`PathGrants`); an export is written by the main process only
  to a path its save dialog gave that window for that kind, once; it replaces any file through `replace-file.ts`. A save backup is never a document's own file (main refuses that open; opened as a file, it is an untitled copy). Each write of a puzzle file is backed up (0063): a `before` copy first when the file is not its newest backup, none for the same bytes, a failed backup told at each save and never stopping it, but for the cleanup save on open and the first save over a BurrTools or newer file, made only once the `before` copy is kept (or Save Anyway); swept at 90 days.
- One engine, rescue slot and goal window per window; the first window to
  hold a file owns it, the others hold it read-only (0036).
- The Play tab's games (0039, amended): the engine holds each one's latest
  copy, sent whole and coalesced (`play/game-sender.ts`), flushed
  (`Store.playSource.flush()`) before a save, the Unsaved changes question
  (2 s at most), the rescue write, and a merge's list and the merge (2 s at most); a send is no edit. `Store.unsaved` is `dirty` or
  `playUnsaved`, and the rescue copy follows it.
- The version is the git tag's (`tools/project-version.ts` and
  `cmake/ProjectVersion.cmake`, one rule; `__SL_VERSION__`): the app's,
  packaging's, and the one `NodeTransport.start` requires of the engine;
  `dist.test.ts` holds it to the tag and to the release engine's
  `--version` (`package.json`'s stays 0.0.0; a tree with no tag, 0.0.0, is not packed: `tools/dist.ts`). A packaged app runs only
  the engine in its resources (on Windows linked statically, on Linux with
  libstdc++ and libgcc linked in: `engine/CMakeLists.txt`).
- Tests (Vitest): `tests/unit/` (no engine; those importing renderer code
  that names the DOM's types in `tests/unit/dom/`, checked by
  tsconfig.e2e.json), `tests/engine/`, `tests/e2e/`
  (Playwright on out/ or SHAPELOGIC_OUT_DIR), on a run's copy of the engine (`tests/helpers/engine-path.ts`)
  and, e2e and the guide's shots, of the fixtures as it saves them, which open clean (`saved-fixtures.ts`); after an engine change, `npm run record`.

## Testing against recorded answers

`tests/regression/` (decision 0007, amended) solves the corpus with
`shapelogic_cli` and compares with the answers in its `baseline/`,
recorded from the original BurrTools until 2026-11-27 or, where marked,
ShapeLogic's own: the summaries (`just regress`; `--tier`, `--threads`,
`--solver crowell`, `--solver panex`) and the text byte for byte (`just
regress-text`). A sliding puzzle whose count depends on the order of its
starts is compared on one thread (flag `O`); each sliding or stacking run
has a search folder of its own. An answer changed on purpose is recorded
with `--update`. No suite reads or runs BurrTools: `just burrtools-compare`
(`tests/bench/bench.py`) times upstream's and compares counts, on request
only. The unit tests compare with recordings the retired harness made from
the original (`tests/data/*_by_original/`, the dumps), fixed data now.

## Rules that hold everywhere

AGENTS.md has the full list; the load-bearing ones:
1. Cancellation only through `StopToken`; nothing resets a stop request.
2. A `SolveStateCell` has one writer at a time (base's rules).
3. Recoverable errors are `Result<T>`; broken invariants are `SL_ASSERT`.
4. No owning raw pointers; value types and `unique_ptr`.
5. No global state or environment switches in `core/`.
6. Ported code keeps the recorded answers (the regression suite) before it is reshaped.
7. File compatibility is one way: everything the original wrote opens.

## Build and test

The recipes are AGENTS.md's. ctest runs the unit shards, the `[slow]` cases
(one test each), `api-schema` (the schema checks itself), `api-docs`
(`docs/API.md` is current), `architecture-map` (this file's map), `contract`,
`cli` and, when the module is built, `python`. Presets: `CMakePresets.json`;
strict warnings are errors in `dev` and `release` (and `release-x64`,
`release-arm64`: one Mac architecture each, for the packaged app); macOS
builds target 13.0 (`base`: Electron 44's lowest), so a newer library call
fails to compile. Dependencies (`cmake/Dependencies.cmake`): zlib from the
system or a pinned release; zstd 1.5.7 (pinned, built from source as a static
library, one thread a call); nlohmann/json 3.12.0 (the engine only); pybind11
3.0.0 (the Python module only); Manifold 3.5.2 (built optimized, without its
cross sections or parallel backend, as the original builds it; uninstrumented under ASan, decision 0016); Catch2.
