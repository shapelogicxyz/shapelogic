# Plan: choosing a solution without the wait (faster piece meshes)

**Finished (2026-12-12).** Stages 0 to 5, the audit (8) and the docs (9)
were built on `feature/select-speed`, in the worktree
`/Users/colin/git/shapelogic/feature_select-speed`, from the plan
committed on main (43d43fba); the checkpoint found stages 6 and 7 not
needed. A choice on the plates fixture now costs the engine 5.8 ms
(release) and 8.8 ms (Debug) at the median, against 258 ms and 1,995 ms
before. As the user asked (2026-12-12), the branch is merged into main
(not pushed) once everything is clean and passing, and the worktree and
branch are then removed.

## Context

Written on 2026-12-12, on main at 2e2596d7. The user opened
`tmp/SquareDissection-bevel1-unique.xmpuzzle` (9 flat plates of about 340
to 600 cells in a 65 x 65 tray, 11 assemblies, no disassemblies stored)
on the Solver tab. Each time they chose another assembly in the
Solutions card, the view paused for a second or two before it showed it.

What a choice costs, measured by driving the engine with the calls the
Solver makes (`Player.show` → `loadAssembled` → `openPlayback` →
`showPlayback`, in `web/src/renderer/solver/player.ts`), for each of the 11
assemblies:

| Engine | `shape.mesh` x 9 | `playback.open` | `playback.mesh` x 9 | A choice |
|---|---|---|---|---|
| `build/release` | 0.20 to 0.59 s | 0.08 to 0.25 s | 0.24 to 0.58 s | 0.6 to 1.3 s |
| `build/dev` (Debug, what `just app-dev` runs) | 2.3 to 4.1 s | 0.64 to 1.3 s | 2.4 to 4.2 s | 5.5 to 9 s |

`solution.get` takes under 1 ms. The time is the pieces' meshes, for
three reasons:

1. **Each piece's mesh is made three times per choice.** `shape.mesh` for
   the assembled view (the renderer's `MeshCache` holds 48 entries, by
   shape, style and transformation, so a new assembly's turned pieces
   miss it); `playback.open`, whose `PlaybackSampler::make` makes a
   whole drawing mesh of each piece only to find its center
   (`meshCenter`, `core/shapelogic/app/playback.cpp`); and
   `playback.mesh`, the same meshes again for the playback. The engine
   keeps no mesh between calls.
2. **One mesh is slow, and the time is not the geometry.** A profile of
   the release engine making the 24 x 25 plate's drawing mesh (596 cells,
   21,652 triangles, 48,072 vertices, about 1.8 MB of arrays; 15 ms):
   `toDrawMesh`'s merge of vertices by position and normal in a
   `std::map<std::array<float, 6>>` about 64%, `cellMesh`'s
   `VertexList::get` (a `std::map<Vec3>`) most of the other 36%, the
   corners themselves (`connectionFace`) about 1%, the reply about 3%.
   The Debug build's `std::map` is why it is 7 times slower.
3. **One core does it.** The engine runs one call at a time on its main
   loop (`Engine::run`), so the 9 pieces (27 meshes) go one after another.

And the meshes are big: the drawing style (ported from the original's
`voxel_c::getDrawingMesh`) draws every cell as a beveled tile with a
0.005 gap, 36 triangles a cell (top and bottom 4, 12 edge bevels 24, 8
corner bevels 8). Cells with no empty neighbor are skipped, but a plate
one cell thick has empty space above and below every cell. About a
quarter of the triangles, the bevels along an edge between filled cells,
are never seen. The tray's mesh is about 152,000 triangles (115 ms).

The measuring scripts are in the main checkout's
`tmp/select-timing/` (`time-select.ts`, `mesh-loop.ts`, the profile
`sample.txt`); stage 1 turns them into a tool of the repo.

**Targets.** On the release engine a choice on this puzzle under 0.3 s,
and on the Debug engine under 1.5 s, measured as in stage 1. Stages 2 to
5 are expected to reach them; stages 6 and 7 are built only if they do
not (the checkpoint after stage 5).

## Who runs each stage

Every stage names its agent: Opus 5.5 or Fable 5.2, with its reasoning
effort. Where Fable is not available its stage runs on Opus 5.5 at
xhigh, and the Status says so.

| Stage | What | Agent | Why |
|---|---|---|---|
| 0 | Worktree, branch, builds | Opus 5.5, low | Git and `just` recipes; nothing to decide. |
| 1 | The timing tool and the baseline, engine and renderer | Opus 5.5, medium | A small tool and careful numbers to compare every stage with. |
| 2 | Faster vertex merging in `cellMesh` and `toDrawMesh`, the same output | Opus 5.5, high | Hot-path C++; the output must stay byte for byte the same. |
| 3 | The playback's piece centers without a mesh | Opus 5.5, xhigh | Must give the same numbers on every grid and every turn as `meshCenter` does. |
| 4 | A mesh cache in the engine | Opus 5.5, high | The key must hold everything a mesh depends on; memory bounded. |
| 5 | The renderer: meshes reused, superseded choices dropped | Opus 5.5, high | Player and view code with picking, styles and chips to keep working. |
| — | Checkpoint: measure against the targets | the coordinator | Decides whether 6 and 7 are built. |
| 6 | A choice's meshes built side by side (`shape.meshes`) | Opus 5.5, xhigh | An engine method on a thread pool; threading rules, the API's steps. |
| 7 | Fewer triangles: the bevels nobody sees left out | Fable 5.2, high | Which faces can be seen, on every grid the cell mesher draws; departs from the original's mesh. |
| 8 | Audit | Opus 5.5, a fresh agent, high | Looks for output that changed, a cache key that misses a field, a test loosened. |
| 9 | Docs and the plan finished | Opus 5.5, low | ARCHITECTURE.md's map and rules, TEST-SUITES.md, the plan moved. |

## Rules for every stage

1. Work only in the worktree stage 0 makes,
   `/Users/colin/git/shapelogic/feature_select-speed` (branch
   `feature/select-speed`), made from main; never in the main checkout
   (the user's app runs from it). Never read or write outside
   `/Users/colin/git/shapelogic/` and the agent's scratchpad.
2. Change only what the stage names. No test is skipped, deleted,
   loosened or given a longer timeout. A recorded answer that changes
   (`tests/data/app_dump.txt`, the fake engine's recordings, a reference
   screenshot) changes only in stage 7 and only as its decision record
   says.
3. Each stage ends with the timing tool of stage 1 on the release and the
   Debug engine, its numbers in the stage's Done paragraph beside the
   baseline's, and with the finishing steps of AGENTS.md for what it
   changed (below). Tell the expected time before each suite
   (docs/TEST-SUITES.md): `just test` about 3 min, `just test-all` about
   4.5 min, `just test-asan` about 15 min, `just test-tsan` about 7 min,
   `just check` about 4.5 min, `just app-check` 16 s, `just app-test`
   about 1.5 min.
4. Timing runs one at a time, nothing else of this plan running beside
   them, the machine as quiet as it gets (other sessions share it: note
   the 1-minute load before each run).
5. No test writes in the user's cache folder; a new suite that starts an
   engine sets `SHAPELOGIC_SLIDE_DIR` and `SHAPELOGIC_PANEX_DIR` as
   AGENTS.md says.
6. Stages commit as they go: each finished stage is committed by the
   coordinator on the plan's branch, with the message the stage's agent
   writes to a file in its scratchpad (one commit per stage; stage 6 makes
   two, `Engine: shape.meshes` first). Agents never commit, stage or `git
   stash`. No commit is made on main; nothing is pushed. The merge into
   main comes after stage 9, when everything is clean and passing (the
   user asked for it on 2026-12-12).
7. A stage that turns out much bigger than written stops and says so.

## Status

Finished: stages 0 to 5, 8 and 9 built; the checkpoint met both targets,
so stages 6 and 7 were not needed. Final numbers, the timing tool's "a
choice" in the engine (median / worst over the 11 choices, ms), beside
the baseline: release 5.8 / 23.4 (baseline 258 / 263, target 300), Debug
8.8 / 246 (baseline 1,995 / 2,259, target 1,500). In the app (release):
the assembled view drawn 29 to 31 ms after the click (35 before), the
playback 144 ms (344 to 352 before), 12.5 MB of meshes over IPC a choice
at most (25 MB before).

- [x] Stage 0: worktree, branch, builds — Opus 5.5, low (the dev and release builds took 3.4 min)
- [x] Stage 1: timing tool and baseline — Opus 5.5, medium
- [x] Stage 2: faster vertex merging — Opus 5.5, high
- [x] Stage 3: playback centers without a mesh — Opus 5.5, xhigh
- [x] Stage 4: engine mesh cache — Opus 5.5, high
- [x] Stage 5: renderer reuse, superseded choices dropped — Opus 5.5, high
- [x] Checkpoint: targets met — the coordinator (2026-12-12, 1-minute load
  2.1). Timing tool, a choice in the engine, median / worst over the 11:
  release 5.8 / 23.4 ms (target 300; baseline 258 / 263), Debug 8.8 /
  246 ms (target 1,500; baseline 1,995 / 2,259); the worst is the first
  choice, whose meshes are all new. The tool still asks `playback.mesh`,
  which the app no longer does. Renderer (stage 5's measurement, release):
  the assembled view drawn 29 to 31 ms after the click, the playback 144
  ms (120 of it `OPEN_AFTER_MS`'s rest), no mesh moved twice over IPC.
- [ ] ~~Stage 6: `shape.meshes`, side by side~~ — not needed (checkpoint)
- [ ] ~~Stage 7: fewer triangles~~ — not needed (checkpoint)
- [x] Stage 8: audit — Opus 5.5, a fresh agent, high (one fix: cellMesh's room for corners; tests added)
- [x] Stage 9: docs, plan finished — Opus 5.5, low (the site's demo rebuilt too)

## Order

```
0 ──> 1 ──> 2 ──> 3 ──> 4 ──> 5 ──> checkpoint ──> (6) ──> (7) ──> 8 ──> 9
```

- The baseline first, so every gain is measured, not guessed.
- Stage 2 before the cache: it speeds every mesh the cache cannot save
  (the first of each, the editor's, the tray's, the exports), and its
  output must be checked identical while nothing else has moved.
- Stage 3 before 4: with the centers no longer a mesh, the cache holds
  only the meshes that are sent.
- Stage 5 after 4: the renderer's changes are then measured on top of an
  engine that already shares its meshes.
- Stage 6 needs stage 4's cache to be safe from more than one thread.
  Stage 7 changes what is drawn and the recorded meshes, so it comes
  last and only if the numbers ask for it.
- One worktree, so the stages run one after another.

## Stage 0: the worktree (Opus 5.5, low)

**Agent:** Opus 5.5, low.

1. This plan is committed on main (43d43fba); nothing is copied or
   deleted in the main checkout, and no commit is made there.
2. `git worktree add -b feature/select-speed
   /Users/colin/git/shapelogic/feature_select-speed main`.
3. The coordinator commits this note (no commit on main) on the new
   branch.
4. `just build dev`, `just build release`, `just app-install`, then `node
   web/node_modules/electron/install.js` (a new worktree's install skips
   Electron's download).

**Commit message.** `Plan: choosing a solution without the wait, built on
feature/select-speed; no commit on main`

## Stage 1: the timing tool and the baseline (Opus 5.5, medium)

**Agent:** Opus 5.5, medium.

1. Copy `tmp/SquareDissection-bevel1-unique.xmpuzzle` from the main
   checkout to `tests/data/puzzles/perf/square-dissection-plates.xmpuzzle`
   (or the folder the perf fixtures use; it is 1 KB gzipped). It is the
   fixture every stage times.
2. Write `web/tools/time-select.ts` from the main checkout's
   `tmp/select-timing/time-select.ts` and `mesh-loop.ts`: for an engine
   and a puzzle, open it, and for every solution of its first problem
   time `solution.get`, `shape.mesh` for each placed piece (its shape and
   transformation as `piecesOf` in player.ts finds them, not by piece
   number), `playback.open` and `playback.mesh`, as the Solver asks them
   (the meshes all at once); then the per-mesh time of the biggest piece
   alone over 50 turns. Print a table with the median and the worst; a
   `--json` switch writes it for comparing. It runs with `node
   web/tools/time-select.ts <engine> <puzzle>` like the other tools.
3. The renderer's share, which was not measured: in a scratch copy of the
   app started with the release engine (not the user's), time from a
   click on a row of the Solutions card to the assembled view drawn and
   to the playback shown, with `performance.mark` around `loadAssembled`,
   `buildMesh` and `showPlayback`, read through the Playwright Electron
   driver in a one-off script under `tmp/` (not a test: only the timed
   e2e project may assert on time). Note the bytes a choice moves over
   IPC (9 meshes of about 1.8 MB, twice).
4. Record the baseline in the Done paragraph: engine table for release
   and Debug, renderer times, and the triangles and vertices of each
   piece and of the tray.
5. Change no source file but the tool and the fixture.

**Commit message.** `Tools: time-select.ts, what choosing a solution costs
the engine; a plates fixture to time`

## Stage 2: faster vertex merging, the same output (Opus 5.5, high)

**Agent:** Opus 5.5, high.

1. `VertexList` (`core/shapelogic/mesh/polyhedron.{h,cpp}`): replace the
   `std::map<Vec3, int>` with a hash map. Two points must count as the
   same vertex exactly when the map's `Vec3` ordering said so (check
   how it treats -0.0 and 0.0 before keying on bit patterns, and say in
   a comment). Indices stay in first-seen order, so the polyhedron is
   the same, vertex for vertex. Reserve from the cell count where the
   caller knows it.
2. `toDrawMesh` (`core/shapelogic/mesh/draw_mesh.cpp`): the same for the
   `std::map<std::array<float, 6>, std::uint32_t>`. Reserve the output
   arrays from the polyhedron's face and half-edge counts.
3. Look at what else the profile shows in these two functions
   (`std::vector` inserts of three floats, the per-face `std::vector<int>`
   in `addCornerFace` and `Polyhedron::addFace`); change only what the
   profile shows to matter, and keep the output identical.
4. Tests: `tests/unit/app/test_app_dump.cpp` passes unchanged (its
   "ordered" hash covers the polyhedron's vertex order). Add a `[mesh]`
   test that keeps the old `std::map` versions in the test file as the
   reference and compares the new `toDrawMesh` with it, array for array,
   for every shape of a fixture of each grid (`web/tests/helpers/
   fixtures.ts`'s `SWEEP` names one per grid) in every style. The web
   recordings (`npm run record`) must not change: run it and check `git
   diff` is empty.
5. Profile the release engine again on the plates fixture (`sample` on
   macOS, as in the Context) and write the new split in the Done
   paragraph.
6. Finishing: `just test-all`, `just test-asan`, `just check` on the
   changed files, `just app-test`; the timing tool.

**Commit message.** `Meshes: vertices merged in hash maps, the same meshes
several times faster`

## Stage 3: the playback's piece centers without a mesh (Opus 5.5, xhigh)

**Agent:** Opus 5.5, xhigh.

`PlaybackSampler::make` and `Piece::orient` call `meshCenter`, which
makes a whole drawing polyhedron of the turned piece to take the middle
of the bounding box of its outer faces. The center depends only on the
cells and the grid's cell geometry, not on the bevels: a bevel or gap is
inset the same on both sides of the box, so it does not move its
middle.

1. Find the cheapest way that gives the same numbers: the bounding box of
   the filled cells' corners from the grid's geometry
   (`core/shapelogic/mesh/grid_geometry*.cpp`, `cell_geometry.cpp`), or
   `mesh::calculateSize` and `recalcSpaceCoordinates` as the rest of
   playback.cpp uses. Check it on the grids where a cell is not a cube
   (triangular prisms, rhombic dodecahedra, the spheres grid, the new
   grids of `tests/data/puzzles/new-grids/`) as well as bricks.
2. A `[playback]` test: for every shape of a fixture of each grid and
   every transformation it takes, the new center equals `meshCenter`'s.
   Keep `meshCenter` in the test as the reference. Equal means bit for bit
   if it can be; if the float sums differ in the last place, the
   tolerance the app dump's playback lines already allow, and say so.
3. `test_app_dump.cpp`'s playback lines pass unchanged; so do the engine
   and e2e tests of the player.
4. Finishing: `just test-all`, `just test-asan`, `just check` on the
   changed files, `just app-test`; the timing tool (`playback.open`
   should drop to a few milliseconds).

**Commit message.** `Playback: a piece's center from its cells, not a
mesh made only for it`

## Stage 4: a mesh cache in the engine (Opus 5.5, high)

**Agent:** Opus 5.5, high.

1. A cache of `DrawMesh` in the engine's `State` (engine/, not core:
   core keeps no global state), used by `shape.mesh` and `playback.mesh`
   alike: the playback's mesh in its assembly orientation is
   `orientedMesh(shape, trans0, style)`, the same call `shape.mesh` with
   a transformation makes.
2. The key holds everything the mesh depends on, compared in full (not
   only a hash): the shape's cells and colors, its size, the grid's type
   and parameters, the hotspot (`shapeDrawMesh` sets it), the pictures
   (`imageUv`), the transformation and the style. A content key, not the
   document's revision: a running solve changes the revision and must not
   empty the cache, and the playback's shape is a copy that outlives
   edits. If a field is missed, an edit shows a stale mesh, so write a
   test for each one.
3. Bounded by bytes, least recently used first out (start at 256 MB;
   measure the tray's and the plates' sizes and choose; say why in a
   comment). `document.open`, `document.new` and closing a document
   empty it.
4. Only the main loop touches it now. Stage 6 may build meshes from a
   pool, so keep the interface one that a mutex can guard later (get,
   put) and write that rule in ARCHITECTURE.md's engine section.
5. Tests in `tests/unit/engine/`: a second `shape.mesh` of the same shape,
   turn and style is served from the cache (a counter the test can read,
   not a time); a `playback.mesh` after the `shape.mesh` of the same
   piece is too; an edit of cells, color, hotspot or picture, and a grid
   change, gives a new mesh. The contract suite passes; the replies are
   the same bytes as before.
6. Finishing: `just test-all`, `just test-asan`, `just check` on the
   changed files, the contract tests, `just app-test`; the timing tool
   (a second visit to an assembly should cost almost nothing in the
   engine).

**Commit message.** `Engine: meshes kept by content, so a piece's mesh is
made once`

## Stage 5: the renderer: meshes reused, superseded choices dropped (Opus 5.5, high)

**Agent:** Opus 5.5, high.

1. **The playback from the assembled view's meshes.** `showPlayback`
   asks `playback.mesh` for every piece although `loadAssembled` just
   built the same meshes (same shape, turn and style). Reuse those
   `BuiltMesh`es for the playback, so a choice moves its meshes over IPC
   once instead of twice. Picking and hover tell a playback's mesh by its
   tag (`{ kind: 'playback', handle, piece }` in `buildMesh`); keep
   whatever they need working (`picking.e2e.ts`, the chips' solid → wire
   frame → hidden in `cycle`, `restyle`, Show all). Ask `playback.mesh`
   only where the reuse cannot serve (a style the assembled view did not
   build, a mesh the cache dropped).
2. **A bigger renderer cache.** `MeshCache` holds 48 entries
   (`web/src/renderer/view3d/meshcache.ts`): 9 pieces of 11 assemblies are
   99 keys, so going back to an earlier assembly misses. Bound it by
   bytes (the meshes' array sizes) instead of a count, and choose the
   bound from stage 1's numbers.
3. **Superseded choices dropped.** Holding an arrow key or dragging the
   slider asks for every assembly passed over; the engine builds each
   one's meshes in order before the last one's. Wait until the choice
   rests (as `OPEN_AFTER_MS` already does for the playback; a short
   delay, measured, not guessed) before asking for the meshes, or drop
   the asks of a choice left before they are sent (the client's
   `coalesce` already drops a request overtaken before it is sent; use
   it or the same idea). A single click must not wait longer than now.
4. Tests: unit tests in `web/tests/unit/` with the scripted transport (a
   choice asks no `playback.mesh` when the assembled meshes serve; a run
   of choices asks meshes only for the last). The e2e specs this touches
   (`picking.e2e.ts`, `view.e2e.ts`, `explore.e2e.ts`, `tilted.e2e.ts`,
   and the Solver specs that play a disassembly; `npx playwright test
   tests/e2e/<file>` in `web/` after `npm run build`), not the whole
   suite. Another tilt's assembly (`tilt !== null`) has no playback:
   leave its path as it is.
5. Finishing: `just app-check`, `just app-test`, the specs above; the
   timing tool and stage 1's renderer measurement again.

**Commit message.** `Solver: the playback draws the assembled view's
meshes, and a choice passed over asks for none`

## Checkpoint: the targets (the coordinator)

Run the timing tool on the release and the Debug engine, and stage 1's
renderer measurement, and compare with the targets in the Context. Write
the numbers in the Status.

- Both met: stages 6 and 7 are not built. Mark them "not needed" with
  the numbers, and go on to stage 8.
- Not met: build stage 6, measure; then stage 7 only if the targets are
  still not met, or if the renderer's share (building and uploading
  the triangles) is the larger part of what is left.

## Stage 6: a choice's meshes built side by side (Opus 5.5, xhigh)

**Agent:** Opus 5.5, xhigh. Only if the checkpoint says so.

1. **The engine method first, a commit of its own** (AGENTS.md: `Engine:
   <method>`, following api/README.md's "Adding a method"):
   `shape.meshes`, a list of `{shape, style, transformation}` in one
   call, one MeshFrame per item in the reply. The meshes the cache lacks
   are built side by side on an `sl::ThreadPool` the engine owns (passed
   in, never global; threads clamped to `kMaxThreads`, and fewer while a
   solve runs so it is not slowed), then put in the cache under its
   mutex. The schema entry in `api/shape.json`, a contract call that
   succeeds, `python3 api/gen_api_md.py`, `just app-gen`.
2. **The renderer**: `loadAssembled` asks the whole choice in one
   `shape.meshes`, through `MeshCache` (its entries filled from the
   reply).
3. Tests: a `[parallel]` engine case that builds a list with repeats and
   checks every mesh equals the one-at-a-time mesh, byte for byte; run
   `just test-tsan`. The contract and engine tests.
4. Finishing: `just test-all`, `just test-asan`, `just test-tsan`, `just
   check` on the changed files, the contract tests, `npm run record` if
   the recordings take the new method, `just app-check`, `just app-test`,
   the e2e specs of stage 5; the timing tool.

**Commit messages.** `Engine: shape.meshes, a list of meshes built side by
side`, then `Solver: a choice's meshes asked in one call`

## Stage 7: fewer triangles, the bevels nobody sees left out (Fable 5.2, high)

**Agent:** Fable 5.2, high (Opus 5.5 xhigh if Fable is not available).
Only if the checkpoint says so.

The drawing mesh (`cellMesh(v, 0.03, 0.005, true)`,
`core/shapelogic/mesh/voxel_mesh.cpp`) gives every cell all its bevel
faces (`connectionFace` with negative numbers). A bevel along an edge or
at a corner where every cell around it is filled sits inside the solid,
seen at most through the 0.005 gap. On the plates fixture those are about
a quarter of the triangles.

1. **A decision record first** (`docs/decisions/0065-…md` or the next
   number): the drawing mesh departs from the original's, which faces it
   leaves out and why, and what the app dump compares from now on. The
   meshes of `tests/data/app_dump.txt` are the original's
   (`oracle.py app-dump`, decision 0007): the drawing lines are recorded
   again from this engine with `--update` (or the test compares the
   drawing mesh before the trim), and the wireframe and flat lines stay
   the original's. Write the record before the code and keep to it.
2. The rule: for each bevel face, which cells meet along its edge or
   corner, from the grid's neighbor tables (the cell mesher draws the
   bricks grid and the other grids `GridMesher::Cubes` and `Minkowski`
   cover: check each, and leave a grid as it is where the rule cannot be
   shown right). Leave a face out only when every one of those cells is
   filled. The wireframe style (`fast` false) is not changed.
3. Nothing the app reads may change but the triangles left out: picking
   (each triangle's `voxel` and `voxelFace`; bevels carry -1), the light
   and dark checker (`kFaceColorLight`), colors, the variable marks,
   pictures (`imageUv`). The existing mesh tests pass: closed meshes
   where they were closed, or the record says why not.
4. Look at it: the reference screenshots the change touches (the
   `bricks-colors-*` set and the Solver's) taken again and reviewed one by
   one beside the old ones, close up as well (a zoomed view of a plate's
   top, where the grooves are). Any difference other than none goes in
   the Done paragraph with the pictures, and the user reviews it before
   the commit.
5. Finishing: `just test-all`, `just test-asan`, `just check` on the
   changed files, `npm run record` (the meshes change), `just app-test`,
   the e2e specs with screenshots that changed; the timing tool, with the
   triangle counts before and after.

**Commit message.** `Meshes: the drawing style leaves out the bevels inside
a solid (decision 0065)`

## Stage 8: audit (Opus 5.5, a fresh agent, high)

**Agent:** Opus 5.5, high, a fresh agent that did not build the stages.

Read the plan's diff against main. Look for:
- an output that changed where the plan says it must not (meshes before
  stage 7, the replies' bytes, the recordings, the app dump);
- a cache key that misses something a mesh depends on (try each edit the
  editor offers on a shape whose mesh is cached, in the engine tests);
- memory: the caches' bounds hold with a big puzzle open (the tray of
  this fixture, a 3D puzzle of many pieces);
- a test skipped, loosened or timed;
- with stage 6: shared state outside the mutex, a pool started per call,
  a solve slowed by mesh building;
- the renderer: a mesh disposed while still drawn, or never disposed
  (reused meshes now have two users); picking and the chips after a
  choice, a restyle and a tilt tab.

Fix what is found, as a commit of its own after the audit's report in
the Done paragraph.

**Commit message.** `Audit fixes: choosing a solution without the wait`
(or no commit, said in the Status).

## Stage 9: docs and the plan finished (Opus 5.5, low)

**Agent:** Opus 5.5, low.

1. `docs/ARCHITECTURE.md`: map lines for the files added (the timing
   tool, any new source file), and the rules changed: the engine keeps
   meshes by content (and the mutex rule if stage 6 was built); the
   playback's centers come from cells; with stage 7, the drawing mesh's
   rule.
2. `docs/TEST-SUITES.md`: any suite time that moved (the tests added).
3. The Status and Done lines complete, with the final numbers beside
   the baseline. Move this plan to `docs/PLAN_FINISHED/` and fix links
   to it.
4. The coordinator merges `feature/select-speed` into main once every
   suite of the stages is clean and passing (the user asked for this on
   2026-12-12; not pushed), then removes the worktree and the branch.

**Commit message.** `Docs: choosing a solution without the wait, the plan
finished`

## Done

(Each stage writes its paragraph here: what it changed, the timing
tool's numbers beside the baseline, the suites run and their results.)

**Stage 1 (2026-12-12): the timing tool and the baseline.** Added
`web/tools/time-select.ts` (`node web/tools/time-select.ts <engine>
<puzzle> [--json FILE] [--turns N]`; the engine's search folders in a
scratch folder) and the fixture
`tests/data/puzzles/perf/square-dissection-plates.xmpuzzle` (the main
checkout's `tmp/SquareDissection-bevel1-unique.xmpuzzle`, 895 bytes;
only the recursive fixture sweeps see the new folder: the open-report
case and the web tests' saved copies). ARCHITECTURE.md names both in the
`web/` and `tests/data/` rows. The baseline, on the fixture's 11 saved
solutions of 9 placed pieces (ms; median / worst over the 11 choices;
1-minute load 2.2 before the release run, 2.1 before the Debug one):

| Engine | `solution.get` | `shape.mesh` x 9 | `playback.open` | `playback.mesh` x 9 | A choice | 24 x 25 alone, 50 turns |
|---|---|---|---|---|---|---|
| `build/release` | 0.1 / 0.2 | 108 / 114 | 41 / 43 | 109 / 111 | 258 / 263 | 15.4 / 17.1 |
| `build/dev` (Debug) | 0.2 / 0.2 | 874 / 1080 | 248 / 287 | 872 / 987 | 1995 / 2259 | 131 / 192 |

These are well below the Context's numbers (0.6 to 1.3 s release, 5.5 to
9 s Debug), which were taken on a busy machine (the load was 10 to 28
minutes before these runs). So on this quiet machine the release
engine's choice already meets the 0.3 s target (0.26 s); the Debug
engine's 2.0 s does not meet 1.5 s. The drawing meshes, untransformed
(triangles, vertices, the frame's bytes):

| Shape | Triangles | Vertices | Bytes |
|---|---|---|---|
| S1 22 x 24 | 19,048 | 42,288 | 1.57 MB |
| S2 18 x 25 | 16,228 | 36,024 | 1.34 MB |
| S3 18 x 20 | 12,968 | 28,784 | 1.07 MB |
| S4 21 x 23 | 17,420 | 38,672 | 1.43 MB |
| S5 24 x 25 | 21,652 | 48,072 | 1.78 MB |
| S6 17 x 20 | 12,244 | 27,176 | 1.01 MB |
| S7 22 x 25 | 19,844 | 44,056 | 1.63 MB |
| S8 20 x 25 | 18,036 | 40,040 | 1.48 MB |
| S9 18 x 23 | 14,924 | 33,128 | 1.23 MB |
| S10 Tray | 152,620 | 339,040 | 12.56 MB (122 ms release, 1.17 s Debug) |

IPC: a choice moves 25.07 MB of meshes from the engine, 12.5 MB for the
assembled view and the same again for the playback. The 99 placed pieces
of the 11 solutions are only 15 different (shape, turn) meshes (the
plates lie flat in few turns), so the renderer's `MeshCache` (48 entries)
already serves most assembled views. The renderer's share, measured with
a scratch build of the app (`tmp/select-timing/marks.patch`:
`performance.mark` in `loadAssembled`, around each `buildMesh`, in
`openPlayback` and `showPlayback`, and two `requestAnimationFrame`s after
each `setSolution` for "drawn"; built to `web/out-timing`, run hidden with
the release engine by `tmp/select-timing/renderer-select.ts`, two passes
over the 11 rows, the window closed after), ms from the click, median
(worst, a choice whose meshes missed the cache):

| From the click to | ms |
|---|---|
| `solution.get` answered | 4 (5) |
| the assembled meshes in (cache hit / miss) | 4 / 68 to 76 |
| the 9 `buildMesh`es of the assembled view (sum) | 25 (11 when the meshes came new) |
| the assembled view drawn | 35 (98) |
| `playback.open` asked (the 120 ms `OPEN_AFTER_MS` rest included) | 151 (208) |
| `playback.open` answered | 218 (263) |
| the playback's meshes in and built (`buildMesh` sum 11) | 332 (376) |
| the playback drawn | 344 to 352 (385) |

So in the app a choice shows its assembled view in 35 to 100 ms and its
playback in about 0.35 s, of which 120 ms is the rest before the
playback is asked, about 70 ms `playback.open` and about 115 ms the
nine `playback.mesh` calls (the playback's meshes are never cached in the
renderer). Suites: `just app-check` passed; `just app-test` passed (114
files, 1,519 tests); ctest `architecture-map` passed; the `[slow]` case
"open report: a file this version wrote has nothing to repair", which
opens every file under `tests/data/puzzles` recursively, passed.

**Stage 2 (2026-12-12): faster vertex merging, the same output.**
`VertexList` and `toDrawMesh` find the points they have seen in
`PointHash<N>` (new header `core/shapelogic/mesh/point_hash.h`, a map
line in ARCHITECTURE.md), an open-addressing table with linear probing,
at most half full, keyed by the floats' bits with -0.0 taken as 0.0
(the old maps' float order held -0.0 and 0.0 equal; a NaN, which no
corner is, is one key). A vertex keeps the first point's sign and
vertices are numbered in the order met, as before. `cellMesh` reserves
the table from its cell count (24 corners a cell with bevels or a gap),
`toDrawMesh` its arrays and table from the half-edge and face counts.
After the hash maps the profile showed the per-face allocations as
about 28% of the time (`addCornerFace`'s corner vector, grown one by one,
and `Polyhedron::addFace`'s vector of its half-edges), so those went too:
the corner numbers go in a vector `cellMesh` keeps, and `addFace` links
its half-edges by their ids, which follow one another. Nothing else
changed. The output is the same: the new
`tests/unit/mesh/test_vertex_merge.cpp` keeps the `std::map` versions of
both as the reference and compares every `DrawMesh` array bit for bit
(with both edge-line choices) and the vertex numbering (each corner fed
again with its zeros as -0.0) for every shape of one fixture of each
grid (SWEEP's nine), the drawing and flat styles in the quick case (1.0
s at -O0), the wire frame, STL and uniform styles in a `[slow]` one (15
s at -O0, the STL meshes' Manifold work); a mutation check (no -0.0
rule) makes it fail. `test_app_dump.cpp` passes unchanged. `npm run
record` changes the recordings on every run (the time fields, and the
counts of a solve paused while it runs, which differ between two runs of
the same engine too), so it was checked as: every mesh frame of the
recordings has the same checksum, layout, triangles and vertices as the
committed ones, and nothing but those time and paused-solve fields
differs; the recordings were then put back as committed.

The profile (`sample` on the release engine during the 24 x 25 plate's
turn loop): of the engine's main loop, `toDrawMesh` 52% (its `PointHash`
31%), `cellMesh` 32% (`VertexList` 17%, the corners from
`connectionFace` 6%, `addFace` 4%), the reply 16% (nearly all of it the
pipe's write). No `malloc` is left in the mesh's own loops. Before this
stage the same profile had the two `std::map` lookups and their tree
inserts at about three quarters of the loop (the Context's split).

The timing tool, beside stage 1's baseline (ms; median / worst over the
11 choices; 1-minute load 4.1 before the release run, 3.9 before the
Debug one):

| Engine | `solution.get` | `shape.mesh` x 9 | `playback.open` | `playback.mesh` x 9 | A choice | 24 x 25 alone, 50 turns |
|---|---|---|---|---|---|---|
| `build/release`, baseline | 0.1 / 0.2 | 108 / 114 | 41 / 43 | 109 / 111 | 258 / 263 | 15.4 / 17.1 |
| `build/release`, stage 2 | 0.1 / 0.1 | 18.4 / 20.2 | 7.0 / 7.1 | 18.0 / 19.6 | 43.7 / 46.8 | 2.7 / 3.6 |
| `build/dev` (Debug), baseline | 0.2 / 0.2 | 874 / 1080 | 248 / 287 | 872 / 987 | 1995 / 2259 | 131 / 192 |
| `build/dev` (Debug), stage 2 | 0.1 / 0.2 | 252 / 261 | 112 / 115 | 252 / 258 | 618 / 624 | 35.7 / 39.1 |

So a choice is 5.9 times faster on the release engine and 3.2 times on
the Debug one, which now meets its 1.5 s target (0.62 s); the tray's
drawing mesh takes 35 ms (was 122) on the release engine and 272 ms (was
1170) on the Debug one. The meshes are the same sizes as in stage 1's
table. Suites, on a machine other sessions loaded heavily (1-minute load
14 to 70 during them): `just test-all` passed, 157 of 157, before the
allocation change and again on the final code (607 and 615 s, the load's
doing, not the new tests': the `[slow]` vertex-merge case took 33 s
beside the rest, 106 s under ASan); `just test-asan` passed but for one
contract case, `assembly_explorer_prepared_beside_the_calls`, whose first
`explore.preparing` came with 0 placements at a load of about 50 (the
explorer's matrix build, no mesh in it): alone it passed three times out
of three, and the whole ASan contract suite rerun passed; `just check` on
the four changed sources and the test passed (no suppressions); `just
app-test` passed (114 files, 1,519 tests). TEST-SUITES.md is unchanged:
no suite time moved for a reason of this stage's.

**Stage 3 (2026-12-12): the playback's piece centers without a mesh.**
The plan's premise holds only in part. A center from the cells' own
corners (the flat cells) is not the drawing mesh's: measured over every
shape and transformation of SWEEP's nine fixtures and the plates, it is
off by up to
6e-8 on bricks, 1.4e-6 on the plates, 9e-8 on the hexagonal grid, but
0.0175 on the prisms, 0.007 on the rhombic grid, 0.022 on the tetra-octa
grid, 0.0018 on the spheres and 0.007 on the cairo grid. A bevel or gap
is not inset the same on both sides of a cell that is not a box, and the
sphere mesher rounds its corners to 1/256. So the new
`mesh::drawingBox` (`voxel_mesh.{h,cpp}`) takes the corners of the faces
`cellMesh(v, 0.03, 0.005, true)` would make, from `connectionFace`, as
the mesh does: the same cells (those with an empty neighbor), their bevel
faces and the faces toward empty neighbors, a face without a normal left
out as `Polyhedron::faceNormal` finds it. No vertex list, no polyhedron.
On the six grids the cell mesher draws (bricks, sliding, stacking,
prisms, rhombic, tetra-octa) that is the mesh's box float for float, and
`app::drawingCenter`, its middle, is the old `meshCenter` bit for bit.
On the sphere grid and the new grids the meshers place their corners by
arithmetic of their own (the 1/256 rounding; insets by each corner's
angles in the uniform mesher), which a box from cells could match only
by doing that arithmetic again, so there `drawingBox` is still the
mesh's box. Their playbacks never need it (below). The drawing style's
bevel and gap are named once in `voxel_mesh.cpp` (`kDrawBevel`,
`kDrawOffset`, the same numbers).

The center also became lazy, the cheapest way of all: it only lines up a
piece's mesh in another orientation with its assembly orientation's
(`Piece::orient`, t != trans0), so `PlaybackSampler::make` no longer
works it out. The first turn of a piece does. Only the cube grid's
take-aparts (rotation moves) turn pieces, so a playback without turns,
the plates' and every grid but bricks', makes no center and no mesh at
`playback.open`. `make` still refuses a placed piece that has no cell on
its grid ("A piece mesh could not be generated."), the case in which the
mesh was empty. For a turned piece the center costs 0.24 ms instead of
1.04 ms (release) and 5.5 ms instead of 17.9 ms (Debug) on the 24 x 25
plate.

The new `tests/unit/app/test_playback_center.cpp` keeps `meshCenter` as
the reference, with the box it took the middle of. Its quick case
compares `drawingCenter` bit for bit on every shape of the six cell-mesher
grids' SWEEP fixtures in every transformation each takes (1,992 turned
shapes; 1.3 s at -O0). A `[slow]` case (12 s at -O0) does all nine grids
(2,768), `drawingBox` float for float as well. A third case checks that a
shape without cells has no center. A mutation check (the gap 0.0051
instead of 0.005 in `drawingBox`) fails all 1,992 centers of the quick
case. `test_app_dump.cpp` passes unchanged, its playback lines with
turns included (the quick fixture `test_rotation_solvers_solved` and the
two `[slow]` cases), and so does every other `[playback]` case. ARCHITECTURE.md's `voxel_mesh` and
`playback` map lines say what the two functions do and that a playback
makes no mesh to place its pieces.

The timing tool, beside the baseline and stage 2 (ms; median / worst over
the 11 choices; 1-minute load 4.3 before the release run, 4.2 before the
Debug one):

| Engine | `solution.get` | `shape.mesh` x 9 | `playback.open` | `playback.mesh` x 9 | A choice | 24 x 25 alone, 50 turns |
|---|---|---|---|---|---|---|
| `build/release`, baseline | 0.1 / 0.2 | 108 / 114 | 41 / 43 | 109 / 111 | 258 / 263 | 15.4 / 17.1 |
| `build/release`, stage 2 | 0.1 / 0.1 | 18.4 / 20.2 | 7.0 / 7.1 | 18.0 / 19.6 | 43.7 / 46.8 | 2.7 / 3.6 |
| `build/release`, stage 3 | 0.1 / 0.1 | 19.1 / 21.6 | 0.1 / 0.2 | 18.9 / 20.5 | 38.3 / 41.6 | 2.8 / 3.9 |
| `build/dev` (Debug), baseline | 0.2 / 0.2 | 874 / 1080 | 248 / 287 | 872 / 987 | 1995 / 2259 | 131 / 192 |
| `build/dev` (Debug), stage 2 | 0.1 / 0.2 | 252 / 261 | 112 / 115 | 252 / 258 | 618 / 624 | 35.7 / 39.1 |
| `build/dev` (Debug), stage 3 | 0.2 / 0.2 | 256 / 267 | 0.3 / 0.3 | 256 / 261 | 512 / 526 | 36.7 / 38.9 |

So `playback.open` drops from 7.0 to 0.1 ms on the release engine and
from 112 to 0.3 ms on the Debug one. A choice now costs 38 ms and 0.51 s.
The meshes' columns are unchanged within the noise of a busier machine.
Suites, on a machine loaded by other sessions and by the suites' own
parallel cases (1-minute load up to about 90): `just test-all` passed,
158 of 158 (641 s; the new `[slow]` case 13.6 s). `just test-asan` passed
but for the contract case that failed in stage 2,
`assembly_explorer_prepared_beside_the_calls`. Its first
`explore.preparing` again came with 0 placements, at a load of about 90;
the case makes no playback or mesh call. Alone it passed three times out
of three, and the whole ASan contract suite rerun passed (91 s; the
ASan run took 1,956 s). `just check` on the three changed sources passed
(no suppressions). `just app-test` passed (114 files, 1,519 tests, none
skipped). After `npm run build`, the player's e2e specs (`solver`,
`exports`, `explore`, `tilted`, `sliding`) passed 44 of 45. The one
failure is `sliding.e2e.ts`'s "the crash recovery journal writes a sliding
search as it runs…; Pause stays paused". It fails alone too
(`E2E_WORKERS=1`), and also against a release engine built with this
stage's four core files put back as committed. Its Details pattern,
anchored at the end, predates c1c5f2be ("a pause mid-move keeps its
work"), whose note "Move 47's work so far is kept: 73 MB." now follows a
mid-move pause. So it fails on main since that commit and is left as it
was. `npm run record` was not run: no reply changes (a turned piece's
pose comes from the same centers, bit for bit). TEST-SUITES.md is
unchanged. The site's demo has been stale since stage 2's core change
(`site/tests/demo.test.mjs`): `just site-demo` is needed before the
merge.

**Stage 4 (2026-12-12): a mesh cache in the engine.** `shape.mesh` and
`playback.mesh` now get their drawing meshes from `MeshCache`
(`engine/mesh_cache.{h,cpp}`, `State::meshes`), through
`cachedMeshReply` in `convert.cpp`. The key is the content of the space
that is drawn: its grid (`GridType`, compared with its `==`, so a field
added to it later is compared too), size, cells (states and colors),
hotspot, all its pictures (`ShapeImages`, though `imageUv` reads only the
bottom one's box and turn) and the style, compared in full; the 64-bit
hash only finds the candidates (a test makes two keys collide by hand).
The meshers read nothing else of a `Voxel` (checked by reading every
member they call: no marks, border, shape color or weight). The plan
lists the transformation as a field. It is in the key another way: a
turned piece's key is its turned copy's. `app::orientedShape` was split
out of `orientedMesh` (which now calls it), and `PlaybackSampler::pieceShape`
gives the engine a piece's untransformed shape. So the transformation
shows in the key's cells, size, hotspot and pictures' turn, and two asks
that draw the same space share a mesh: `shape.mesh` with transformation 0
or without one (the renderer leaves 0 out, `playback.mesh` always turns),
the mirror turns of a flat plate, and two shapes of the same content. The
key is never the revision: a solve's run keeps the cache (tested), and a
playback's copies keep their meshes after an edit (tested). Bounded at
128 MiB (`kDefaultMaxBytes`, and why is in its comment), least recently
used out first. Measured on the plates fixture: a choice keeps 12.5 MB,
all 11 solutions 15 meshes and 21.8 MB. Every one of its 10 shapes in the
three styles a view draws is 39 MB (drawing 25.1, flat 2.8, wire frame
11.1). So the bound holds such a puzzle's every mesh three times over and
stays small beside the solves' memory. The bytes counted are the arrays'
capacities (stage 2's note). For the drawing style they equal the frames'
bytes within 0.1%, so the meshes are not shrunk. A mesh bigger than the
bound is sent without being kept. `replaceDocument` (open, openBytes, new,
import, convertGrid) empties the cache. The engine has no close of its
own: the app's close is a `document.new`. `get`, `put`, `clear` and
`stats` are each whole and hand out `shared_ptr<const DrawMesh>`, so a
mesh outlives its eviction. ARCHITECTURE.md's engine rules now say that
meshes built on other threads take a mutex inside those calls and nowhere
else. The engine's map has a line for `mesh_cache`, and the playback line
names `orientedShape`.

The new `tests/unit/engine/test_mesh_cache.cpp` (quick, 1.2 s at -O0 for
all seven cases) checks:
- every key field compared (cells, a cell's state, a color, the size, the
  grid, the hotspot, the pictures and their turn, the style, a turn);
- equal hashes kept apart;
- the byte bound, the order things leave in, a mesh bigger than the bound,
  a held mesh outliving `clear`;
- through the engine, a second `shape.mesh` served from the cache (the
  hit and miss counters), a duplicate shape served too, a refused
  transformation kept out, and the cache emptied by `document.new` and
  `document.open`;
- `playback.mesh` after the `shape.mesh` of each piece served from the
  cache;
- each edit giving a new mesh: cells (an undo is served the first mesh
  again), a variable cell, two colors, a resize, the hotspot (from a file
  with `hx="1"`, then `solve.prepare` puts it at the origin: same cells,
  new mesh), a picture added, turned with the shape, undone, another part
  shown and cleared, and a grid conversion;
- the replies the same bytes as before: every mesh, asked twice, compared
  with `meshReply` of the mesh `Document::shapeMesh` or
  `PlaybackSampler::pieceMesh` makes, frame and reply both, on SWEEP's
  nine fixtures and their playbacks.

A one-off run of that last case in release, widened to the drawing style
in all 48 turns and the flat, wire-frame and uniform styles in five, the
plates, DraculasDentalDesaster and SolidSixPieceBurrs added, and 20
playbacks a fixture, passed 92,438 checks (6 min). A mutation check (each
of the six key fields taken out of `==` and the hash in turn) fails the
tests every time.

`web/tools/time-select.ts` got `--passes N`: the second pass goes
through the solutions again, every mesh one made before. The table now
has a header for each pass, and the JSON a `passes` list beside
`summary`, which stays pass 1's. The timing tool (ms; median / worst over
the 11 choices; 1-minute load 4.7 before the release run, 4.6 before the
Debug one, after other sessions' load of 225):

| Engine | `solution.get` | `shape.mesh` x 9 | `playback.open` | `playback.mesh` x 9 | A choice | 24 x 25 alone, 50 turns |
|---|---|---|---|---|---|---|
| `build/release`, baseline | 0.1 / 0.2 | 108 / 114 | 41 / 43 | 109 / 111 | 258 / 263 | 15.4 / 17.1 |
| `build/release`, stage 3 | 0.1 / 0.1 | 19.1 / 21.6 | 0.1 / 0.2 | 18.9 / 20.5 | 38.3 / 41.6 | 2.8 / 3.9 |
| `build/release`, stage 4, first visit | 0.1 / 0.2 | 3.8 / 29.2 | 0.1 / 0.4 | 4.1 / 5.7 | 8.1 / 35.3 | 0.8 / 16.3 |
| `build/release`, stage 4, second visit | 0.1 / 0.1 | 3.0 / 5.5 | 0.1 / 0.1 | 3.1 / 4.2 | 6.9 / 8.4 | |
| `build/dev` (Debug), baseline | 0.2 / 0.2 | 874 / 1080 | 248 / 287 | 872 / 987 | 1995 / 2259 | 131 / 192 |
| `build/dev` (Debug), stage 3 | 0.2 / 0.2 | 256 / 267 | 0.3 / 0.3 | 256 / 261 | 512 / 526 | 36.7 / 38.9 |
| `build/dev` (Debug), stage 4, first visit | 0.1 / 0.2 | 5.2 / 261 | 0.3 / 0.4 | 4.7 / 6.8 | 9.6 / 267 | 0.8 / 40.1 |
| `build/dev` (Debug), stage 4, second visit | 0.1 / 0.2 | 4.9 / 5.3 | 0.3 / 0.3 | 4.0 / 5.2 | 9.5 / 10.1 | |

On the first visit the first choice makes all 9 of its meshes: 35 ms
release (`shape.mesh` 29, `playback.mesh` 5.5, all served by the
cache), and 267 ms Debug instead of 512. Choices 2 and 5 make the 3 new
meshes each needs; the others make none. A second visit costs 6.9 ms
release and 9.5 ms Debug, almost all of it the 25 MB of frames through
the pipe. The plates' 15 meshes are the only work, and no choice makes a
mesh twice. The "50 turns" column now mixes kinds: the 24 mirror turns of
a flat plate draw the same spaces as the 24 rotations, so they are hits.
A new mesh (the rotations' median) costs 4.1 ms release and 37.4 ms
Debug in this run. A second release run at a load of 3.9 gave 2.9 ms
(stage 3: 2.8) and a first choice of 26.5 ms. So a miss costs what it did
before, plus a key of about 600 bytes. Suites, on a machine other
sessions loaded (1-minute load 13 to 225):
- `just test-all` passed, 158 of 158 (576 s); it includes the contract
  suite against the dev engine.
- `just test-asan` passed 156 of 157 (1,795 s), the contract suite with
  it. The one failure was `slow: merge keys: 10,000 solutions keyed`, a
  time bound: the list of two copies took 20.8 s against ASan's 20 s,
  at a load of about 225. Alone it passed (7.9 s, load about 100). The
  merge's keys make no mesh and touch no code of this stage.
- `just check` on the six changed sources and the test passed (no
  suppressions).
- `just app-check` passed; `just app-test` passed (114 files, 1,519
  tests, none skipped).

`npm run record` was not run: the replies are the same bytes (above).
TEST-SUITES.md is unchanged.

**Stage 5 (2026-12-12): the renderer: meshes reused, superseded choices
dropped.** Only `web/src/renderer/solver/player.ts` and
`web/src/renderer/view3d/meshcache.ts` changed, with their tests.
- **The playback draws the assembled view's meshes.** `playback.open`'s
  pieces carry their shape and `orientation`, and the engine's
  `playback.mesh` is `orientedMesh` of that shape in that turn, the same
  geometry as `shape.mesh {transformation}` (a stacking disc's ensured
  hotspot differs only in the reply's `hotspot`, which a `BuiltMesh` does
  not hold). So `showPlayback` takes the assembled view's `BuiltMesh` of
  the same shape, style and turn while `MeshCache.kept` is still the
  reply it was built from (no edit dropped it, nor the bound), and asks
  `playback.mesh` only otherwise: a style the assembled view did not
  draw (a chip's wire frame, the Display menu's style changed during the
  playback) or a dropped mesh. A reused mesh keeps its `shape` source, so
  the vector image asks its flat mesh through `shape.mesh`, the same
  geometry. Picking and hover never read the source: `SolutionScene.pieceAt`
  tells a piece by its draw's `Mesh` object, which is per piece. The
  chips' cycle, `restyle` and Show all are unchanged; a style drawn once
  stays in `playMeshes` as before.
- **Built meshes drawn again and disposed once.** A choice also takes a
  `BuiltMesh` built before from the same cached reply (the solution left,
  copies of a part, another piece's chip restyled), so a revisited choice
  builds only the meshes it does not share. One owner set, `owned`, and
  `sweep()` after the view's model is replaced: a mesh is disposed only
  when neither the model nor the player holds it, once. `close()` no
  longer disposes the meshes the view still draws (they are disposed at
  the next model, or by `show(null)`), so a choice shows the solution
  before it until its own is drawn.
- **`MeshCache` bounded by bytes:** 64 MiB (`MESH_CACHE_BYTES`) of frames,
  least recently used out first; a reply weighs its frame's bytes once it
  comes, a mesh bigger than the bound is handed out and not kept. Why 64
  MiB: stage 1's numbers (a choice 12.5 MB, all 11 solutions 15 meshes and
  21.8 MB, every shape of the fixture in the three styles 39 MB, the tray
  12.6 MB of it) all fit, where the old 48 meshes of 1 to 1.8 MB were up
  to about 85 MB with no bound on bytes; it is half the engine's 128 MiB,
  whose meshes these copy.
- **Superseded choices dropped, no settle delay.** Chosen over a delay so
  that a single click never waits: one choice's asks (`solution.get` and
  its `shape.mesh`es) are at the engine at a time (`load()`). A choice made
  while they are waits for their answers, and only the newest of those
  made meanwhile is then asked for; the engine answers in order, so the
  wait is what the engine's queue would have cost anyway, and a passed
  choice whose answers come is still not built (the token check, as
  before). Measured (below): a single click asks `solution.get` 4 ms after
  it, as before.

Tests: the new `web/tests/unit/dom/player.test.ts` (6 cases, the engine
played on the scripted transport, in order, holding a method when told):
the playback asks no `playback.mesh` and draws the very `BuiltMesh`es of
the assembled view, none disposed; a chip's wire frame asks one
`playback.mesh`, for that piece and style only, and Show all draws the
first meshes again; an edit's `document.changed` makes the playback ask
`playback.mesh` for that shape's piece only; a single choice asks at
once; a run of choices made while one is at the engine asks
`solution.get` and meshes only for the last, and a choice passed over
while its meshes are asked for is not drawn; going back to a choice asks
no mesh, and each mesh is disposed once, when nothing draws it. Five of
the six fail on the committed player (the one that passes: a single
choice asks at once). `store.test.ts` has a byte-bound case for
`MeshCache`. ARCHITECTURE.md's `meshcache.ts` and `player.ts` map lines
say the rules.

The renderer, measured as in stage 1 (`tmp/select-timing/stage5/`: the
marks of stage 1 on the new code, `marks-stage5.patch`, plus a mark per
`shape.mesh` and `playback.mesh` asked with its bytes; built to
`web/out-timing`, the source put back and the build deleted). The
committed player with stage 1's patch, built to `web/out-timing-base`,
was timed the same minutes, on the stage 4 engine: the engine's cache
had already taken the playback from about 345 to 200 ms. ms from the
click, median of the second pass (every mesh in the renderer's cache),
release engine, 1-minute load 1.7 to 2.3:

| From the click to | Stage 1 | Stage 4 (committed player) | Stage 5 |
|---|---|---|---|
| `solution.get` answered | 4 | 4 | 4 |
| the assembled meshes in | 4 | 4 | 4 |
| `buildMesh` sum, assembled view | 25 | 25 | 11 (the shared meshes not built again) |
| the assembled view drawn | 35 | 34 | 29 to 31 |
| `playback.open` asked (after the 120 ms rest) | 151 | 151 | 138 |
| the playback's meshes in and built | 332 | 191 | 140 (none asked) |
| the playback drawn | 344 to 352 | 198 to 200 | 144 |
| `playback.mesh` asked / bytes over IPC | 9 / 12.5 MB | 9 / 12.5 MB | 0 / 0 |

The first pass (some meshes new to the renderer) is the same within 1 to
5 ms; its worst choice, which asks 3 meshes (5 MB), drew the assembled
view at 63 ms (75 committed) and the playback at 170 (209). So a choice
moves its meshes over IPC once, at most 12.5 MB, instead of 25 MB, and
the playback is now the 120 ms rest plus about 20 ms. A run of choices
(ArrowDown, 10 presses 33 ms apart, from the first row, three times
each): with every mesh cached each press is drawn before the next in
both builds (the last drawn 18 to 23 ms after the last press, its
playback 141 to 152 ms, committed 163 to 170). On a fresh app (the
rows' 6 new meshes not made yet) with the Debug engine, the committed
player asked `solution.get` for all 10 rows and the new one for 7 (the
others passed over while one was at the engine), the last drawn 26 to
27 ms after the last press either way (23 to 24 committed); with the
release engine nothing is at the engine long enough to pass a choice
over. This fixture shares most meshes between its solutions, so the run
gains little here; the unit test shows what it saves where each choice
is new.

The timing tool still asks what the Solver asked before (the playback's
meshes by `playback.mesh` too), so its "A choice" is now the engine's
work for a choice without that column. Its numbers, beside stage 4's
(ms; median / worst over the 11 choices; 1-minute load 1.7 before the
release run, 1.8 before the Debug one), no engine code changed:

| Engine | `solution.get` | `shape.mesh` x 9 | `playback.open` | `playback.mesh` x 9 | A choice |
|---|---|---|---|---|---|
| `build/release`, stage 4, first visit | 0.1 / 0.2 | 3.8 / 29.2 | 0.1 / 0.4 | 4.1 / 5.7 | 8.1 / 35.3 |
| `build/release`, stage 5, first visit | 0.1 / 0.1 | 3.8 / 23.7 | 0.1 / 0.2 | 3.7 / 4.4 | 6.7 / 27.9 |
| `build/release`, stage 5, second visit | 0.0 / 0.1 | 2.6 / 3.7 | 0.1 / 0.1 | 2.6 / 3.8 | 6.4 / 6.5 |
| `build/dev` (Debug), stage 4, first visit | 0.1 / 0.2 | 5.2 / 261 | 0.3 / 0.4 | 4.7 / 6.8 | 9.6 / 267 |
| `build/dev` (Debug), stage 5, first visit | 0.1 / 0.6 | 3.7 / 243 | 0.2 / 0.3 | 4.6 / 5.1 | 8.5 / 249 |
| `build/dev` (Debug), stage 5, second visit | 0.1 / 0.1 | 3.6 / 4.6 | 0.2 / 0.2 | 3.6 / 4.6 | 8.4 / 8.5 |

Suites (1-minute load 2 to 9): `just app-check` passed; `just app-test`
passed (115 files, 1,526 tests, none skipped); after `npm run build`, the
e2e specs `picking`, `view`, `explore` and `tilted` (29 tests, 28 s;
the view's reference screenshots unchanged), `solver`, `exports`,
`keymap`, `stacking` and `tray-border` (21 tests, 26 s) and `sliding`
alone (`E2E_WORKERS=1`, 21 tests, 59 s; stage 3's failure is gone since
956be24f) all passed. No test was changed but the two named above
(added to). The player's own unit test was run five times more: no
flake.

**Stage 8 (2026-12-12): audit.** A fresh agent read `git diff
main...HEAD -- core engine web tests` and the log cold, against each
stage's promises, and checked:
- **Outputs.** `tests/data/app_dump.txt`, the reference screenshots and
  the fake engine's recordings are unchanged on the branch. `npm run
  record` against the release engine: every `shape.mesh` and
  `playback.mesh` frame (17 in `basic`, with the reply's counts, box and
  hotspot) and every `playback.poses` / `playback.track` frame has the
  committed bytes; the transcripts differ only in time fields and the
  counts of a solve paused while it runs. The recordings were put back.
- **The engine's key.** The meshers read only the grid's kind, the size,
  the cells (state and color, through `isEmpty`, `isFilled`,
  `isVariable`, `getColor`, `countState`, `getNeighbor`,
  `validCoordinate`), the hotspot and the bottom picture's box and turn:
  all in `MeshKey`, and `GridType` is its kind alone. So the cache is a
  memo of a function of its key, and keying on the turned copy (stage 4)
  is sound whatever `transform` does to it (hotspot, picture turn,
  stacking's ensured hotspot, sphere cells). Added tests, all passing on
  the stages' code: every `shape.task` the editor offers, and its undo,
  on one fixture of each grid but stacking (the sliding shape with a
  picture), gives the mesh made without the cache, in three asks; so do a
  disc's new size and a color removed (cells renumbered); and
  `playback.mesh` sends the very frame `shape.mesh` sends for the piece's
  shape in its orientation, drawing, flat and wire frame, on the nine
  grids (what stage 5's reuse relies on; only a disc's hotspot differs).
- **Memory.** Driving the release engine with every shape of the plates
  fixture in 48 turns, drawing and flat (2.4 GiB of frames), the engine's
  RSS levelled at 228 to 269 MB with the cache full (92 MB with one turn
  each: the rest is the tray's mesh being made and the allocator's
  high-water). `SolidSixPieceBurrs` (26 shapes, 48 turns) 105 MB,
  `HexSticks` (90,000 cells) 39 MB. The accounting counts the arrays'
  capacities, keys, list and index nodes. The renderer's bound counts
  each reply's own frame buffer once it comes. Both hold.
  **Found (medium, fixed):** stage 2's `cellMesh` made room for 24
  corners a filled cell, inside a solid too, where the drawing and flat
  meshes draw only cells with an empty neighbor. A solid 64-cube's
  drawing mesh reserved a 256 MiB table for about 10 MB of corners (the
  engine's peak RSS 576 MB, 331 MB after the fix); a 256-cube, inside the
  16M-cell limit, would have asked 16 GiB. `cellMeshRoom` (voxel_mesh.h)
  now counts the cells that will have faces. The plates reserve what
  they did, and the timing tool's first choice (25 ms) and tray (32 ms)
  are as in stages 4 and 5. Test: "cellMesh makes room for the corners of
  the cells it draws" (fails on the old rule).
- **Tests.** None skipped, timed or given a longer timeout. The one
  loosened, `sliding.e2e.ts`'s paused Details line (956be24f), allows
  exactly the "Move N's work so far is kept" note c1c5f2be added on main,
  where the test had failed since: sound.
- **The renderer.** A mesh is disposed only by `sweep()`, after the view's
  model was replaced or set to null, and only when neither `assembled` nor
  `playMeshes` holds it; every model the player hands the view is drawn
  from those two, so nothing drawn is disposed; a `playback.mesh` that
  comes for a passed-over choice is disposed at once. Materials are per
  piece (`SolutionScene.set`), so two pieces sharing one geometry hover,
  fade and pick apart. Chips: in the assembled view a chip's wire frame is
  a new `shape.mesh`, the copies' shared solid stays held; in the playback
  `assembled` is empty, so a chip or Display style asks `playback.mesh`.
  The flagged leak is not one: on another document the workspace's
  `documentChanged` follows `player.close()` with `newPager(true)`, which
  calls `show(null, null)` and so `sweep()`, whichever tab is shown; at
  most one choice's meshes wait, still the view's player layer's, until
  the next model. Not fixed.
- **Centers.** `drawingBox` walks the same cells, bevel faces and empty
  sides as `cellMesh(…, true)` with the same NaN-normal rule; only the
  cube grid's take-aparts turn pieces, and the sphere and new grids use
  the mesh's own box. The lazy `center0` is the trans0 copy's, as before;
  stage 3's tests cover every turn.
- **Concurrency.** `load()` resets `loading` in a `finally` on every path
  (an error, `superseded`, an engine exit: the client rejects every
  pending call), runs the newest choice after the one at the engine (the
  token is read when it starts), and `close()` clears `waiting`; every
  await in `loadAssembled`, `openPlayback` and `showPlayback` is followed
  by the token check. No stale draw, lost choice or stuck queue found.

Outside the plan, seen in passing: the wire frame (`fillPolyhedronHoles`,
untouched here) takes about 0.5 to 1 s a plate and 46 s for the 65 x 65
tray on the release engine.

Suites after the fix (1-minute load 2 to 19, other sessions'): `just
test-all` passed, 158 of 158 (601 s); `just test-asan` passed, 157 of
157 (2,023 s); `just check` on the three changed sources passed (no
suppressions); `just app-test` passed (115 files, 1,526 tests, none
skipped). No web source changed, so no e2e spec was run. The fix and the
tests are left uncommitted, with the message in
`build/commit-msg-stage8.txt`. Stage 9 should give `cellMeshRoom` its
words in ARCHITECTURE.md's `voxel_mesh` line.

**Stage 9 (2026-12-12): docs and the plan finished.** ARCHITECTURE.md
already had a map line for every source the branch added
(`point_hash.h`, `mesh_cache.{h,cpp}`, `time-select.ts` in the `web/`
row, the `perf/` fixture in the `tests/data/` row) and the rules the
stages wrote (the engine's meshes kept by content with the mutex rule for
meshes built on other threads, the playback's lazy centers from cells,
the renderer's `MeshCache` byte bound and the player's reuse of the
assembled meshes); this stage added `cellMeshRoom` to the `voxel_mesh`
line and the engine bound (128 MiB) to the `mesh_cache` line, in map
lines (the prose is at the map test's 500-line cap). TEST-SUITES.md has
rows for the vertex-merge, playback-center and mesh-cache cases, the
player's unit test and the timing tool (0.5 s release, 2.4 s Debug a
run), and the app-test row's count (1,526 tests in 115 files); no suite
time was changed, since the stages' suite times were taken on a loaded
machine. Measured for the rows (Debug, load about 6): the quick cases of
`test_vertex_merge.cpp` 1.5 s, of `test_playback_center.cpp` 1.7 s, of
`test_mesh_cache.cpp` 16 s, 13.4 s of it the audit's "engine: every shape
task gives the mesh made without the cache", which has no `[slow]` tag
though it runs over a second. The plan moved to `docs/PLAN_FINISHED/`, and
the links to it were fixed (`time-select.ts`, two test headers,
SWAP-DEDUPLICATION-PLAN.md). The site's demo was rebuilt (`just
site-demo`, 2.3 min with the WebAssembly build), stale since stage 2's
core change, as its own commit. Checks: ctest `architecture-map` passed
(500 prose lines, the cap); `spelling.test.ts` passed; `npm run demo --
--check` passed (every puzzle type's example opens and plays, 45 s);
`just site-build` passed (20 tests, "the demo is the current app" among
them, and the link check; 9 s).
