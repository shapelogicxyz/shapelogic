# ShapeLogic: the web front end

An Electron + TypeScript application that drives `shapelogic_engine` over JSON-RPC
(decisions 0003, 0012 and 0013), built in stages on Girish Sharma's mockup
(`../docs/mockup/`). The plan is `../docs/PLAN_FINISHED/FRONTEND-PLAN.md`; what exists is
the `web` section of `../docs/ARCHITECTURE.md`.

**Status:** stage 8: the toolchain, the types generated from `../api/`,
the engine client with its host, bridge and proxy, the app's shell
(top bar, workspace rail, cards, status bar, settings, keyboard map), the
3D view in three.js, the Entities, Puzzle and Solver workspaces with the
player and the explorers, and Electron's menus: File (New, Open, Open
Recent, Save, Save As, Import PuzzleSolver3D and Puzzlecad, the paused
solver state, Close), Edit (Undo and Redo, Notes, Convert Brick Grid Type
to Other, Convert Assemblies to Pieces, Settings), View (the status
window, the display modes and styles), Help (the keyboard shortcuts on
F1, the user guide, About). The settings and layouts are kept in the
app's data directory, with the rescue copy of a puzzle with unsaved
changes (`__rescue.xmpuzzle`), offered after the engine or the app died.
The exports (stage 7): image, vector image, STL (the engine's STL meshes
since deferred part 5, with Solutions ▸ Export to STL), solution animation,
Puzzlecad (deferred part 6).
Packaging (stage 8): electron-builder for macOS, Windows and Linux, the
engine inside the app, the Electron security checklist.

## Running

Needs Node 22 (`brew install node@22`) and, for the engine tests, the
release engine (`just build release`). From the repository's root:

```bash
just app-install   # npm ci: the pinned packages
just app-gen       # src/engine/api.generated.ts from api/*.json (after a schema change)
just app-check     # type checks (node and renderer projects), ESLint, Prettier
just app-test      # unit tests; the engine tests too when the release engine exists
just app-dev       # the app (electron-vite dev, reloads on change)
just app-release   # the same with the release engine (built first): the fast one for long solves
just app-e2e       # build, then the end-to-end tests (Playwright's Electron driver), then the timed one
just app-e2e-timed # only the timed test (perf.e2e.ts), alone
```

`just app-e2e -g picking` passes arguments to Playwright;
`--update-snapshots` records the reference screenshots again (look at them
first: `tests/e2e/__screenshots__`). The e2e tests run several apps at
a time: each test has an app, an engine and a data directory of its own,
and `E2E_WORKERS` apps run at once (half the cores by default;
`E2E_WORKERS=1` for one at a time). Their windows stay hidden and they
have no Dock icon (`SHAPELOGIC_BACKGROUND`), so another app can be used
meanwhile; `SHAPELOGIC_BACKGROUND=` (empty) shows them on the screen, to
watch a run. The test that times the
app (`perf.e2e.ts`) is the `timed` project, run alone after the others.
Both recipes clear `ELECTRON_RUN_AS_NODE`, which
some editors' terminals set and which turns Electron into plain Node, and
build into a folder of the run's own (`out-e2e-<pid>`, `SHAPELOGIC_OUT_DIR`,
removed at the end), so another session's `npm run build` cannot swap the
app under a run. By hand: `SHAPELOGIC_OUT_DIR=out-mine npm run build`,
then `SHAPELOGIC_OUT_DIR=out-mine npx playwright test tests/e2e/<file>` (a
folder name under `web/`).

Inside `web/`: `npm run format` reformats, `npm run record` records the
fake engine's sessions again (after a change to what the engine sends),
`npm run build` bundles with electron-vite into `out/`.

## Packaging

```bash
just app-dist          # the installers for this machine: macOS .dmg and .zip, Windows NSIS, Linux AppImage and .deb
just app-dist --dir    # the unpacked app only (dist/mac-arm64/, dist/win-unpacked/, dist/linux-unpacked/)
just build release-x64 && just app-dist --arch x64   # an Intel Mac's app, on an Apple silicon Mac
just app-smoke         # the smoke test of the unpacked app (after `just app-dist --dir`)
```

`tools/dist.ts` builds for the platform it runs on only (the engine is
built natively); it puts `build/release/engine/shapelogic_engine` (on macOS
`build/release-<arch>/` for the other architecture) into the app's
resources, after checking its architecture and that `--version` says
the project's version, which the app takes too (read at build): the
newest `vX.Y` git tag's (`v1.4` is 1.4.0), or `SHAPELOGIC_VERSION` when
it is set (`cmake/ProjectVersion.cmake`, `tools/project-version.ts`). The
output is in `dist/`. `app-smoke` starts the unpacked app as a user would,
with a fixture on its command line, and drives its page over Chromium's
DevTools protocol (the app's fuses turn `--inspect` off, so Playwright's
Electron driver cannot reach it): the fuses, the archive, the engine's
version, the development switches ignored, the page on the app's own
scheme (`sl-app://app/`, served from the renderer's directory only) with
its CSP, a file: script refused, no file read outside the renderer, a
path no dialog gave refused, the fixture solved.
`SHAPELOGIC_PACKAGED_APP=<executable>` tests another copy (an installed one).

**Signing.** On macOS the app is signed ad hoc (it runs on the machine
that built it; elsewhere Gatekeeper refuses a downloaded copy until the
user allows it in System Settings ▸ Privacy & Security). With a Developer
ID certificate in the keychain and `CSC_NAME="Developer ID Application:
…"` (or `CSC_LINK`, `CSC_KEY_PASSWORD` for a .p12), electron-builder signs
with the hardened runtime, and notarises when `APPLE_API_KEY` (the .p8
file), `APPLE_API_KEY_ID` and `APPLE_API_ISSUER` are set. On Windows the
installer is unsigned (SmartScreen warns) unless `CSC_LINK` (or
`WIN_CSC_LINK`) and `CSC_KEY_PASSWORD` name a code-signing certificate.
docs/handoff/web-8.md has the steps by hand. In CI, Release
(`.github/workflows/release.yml`, started by a `vX.Y` tag that `just
release` pushes) signs the macOS builds, sends the `.dmg` for
notarisation, waits for Apple (up to an hour) and staples the tickets;
on a tag, Publish (`publish.yml`) then attaches the renamed installers to
the tag's draft release. Staple (`staple.yml`, given that run's id) is
the fallback when Apple takes longer. A patch (`just release vX.Y.Z`)
builds the same way, and publishing its draft folds it into the published
vX.Y release (Patch, `patch.yml`): one release page, moved to the new tag
with the new files. `just release` with no version prints the steps.

**Updates.** The app asks GitHub for the latest release
(`src/main/updates.ts`, on a session of its own) a few seconds after it
starts, when it is packaged and the setting is on, and from Check for
Updates… (Help; the application menu on macOS); a newer one is offered
in a dialog (`src/renderer/shell/updates.ts`).

## The website's demo

`just site-demo` builds the app for the browser into `../site/public/demo/`
(served at shapelogic.xyz/demo/): the engine compiled to WebAssembly by
the `wasm` CMake preset (`../engine/wasm_main.cpp`; needs Emscripten,
`brew install emscripten`), then `npm run demo` (`tools/build-demo.ts`)
copies it into `src/demo/engine/` and builds the renderer's page with
`src/demo/main.ts` as its entry (`demo.vite.config.ts`). In the page,
`src/demo/wasm-transport.ts` is the engine's stdio, `engine-bridge.ts`
serves the client to the renderer as the main process does (it refuses a
search: an analysis, an explorer or another problem's solve would hold
the page's one thread), and `demo-app.ts` stands in for Electron's menus,
dialogs and files. The demo opens one of eleven examples,
`../site/public/examples/demo/<key>.xmpuzzle` (the URL names the key; the
brick one, PelikanBurr, by default: `EXAMPLES` in `src/demo/main.ts`),
and takes every edit; nothing is kept. Its problem's Solve plays a run
without a search (the bridge answers `solve.start` and `main.ts` sends a
run's events for about three seconds), then opens the puzzle again with
the file's pieces and problem (its saved solution) among the visitor's
other shapes, problems and colors, spliced into the saved document. `manifest.json` records a hash of the
demo's inputs: `site/tests/demo.test.mjs` (run by `just site-build`)
fails when the app changed since, so the demo is rebuilt and committed
with the change. `just site-demo --check` drives the built demo in Google
Chrome (`--headed` shows it).

## The website's challenge page

`just challenge-build` (`npm run challenge`, `tools/build-challenge.ts`)
builds `src/challenge/` (docs/PLAN_FINISHED/CHALLENGE-PLAN.md) into
`../site/public/challenge/play/` (served at
shapelogic.xyz/challenge/play/?c=heart8-b1): the Play board over the
challenge's TypeScript rules, no engine. Its `manifest.json` lists the
files the page's imports reach and their hash, and
`site/tests/challenge.test.mjs` fails when they changed since: rebuild
and commit the page with the change (no Emscripten needed). `just
challenge-dev` serves it with live reload (the test challenge too,
`?c=test-nested`); `just challenge-e2e` runs its specs
(`tests/challenge/`) in Chrome over a `--test` build.

## Where the engine comes from

- The tests run `build/release/engine/shapelogic_engine`, or
  `SHAPELOGIC_ENGINE` when it is set, from the repository's root (fixtures
  are opened by relative path):
  a copy of it, made in a temp folder as the run starts and removed at its
  end (`tests/helpers/engine-path.ts`), so a build of the release preset
  meanwhile cannot change the engine under a run.
  Without one the engine tests are skipped and the run says so; so are the
  e2e tests, which also need `npm run build` (`just app-e2e` builds).
- The app in development (`src/main/engine-path.ts`) runs `SHAPELOGIC_ENGINE`,
  else `build/dev/engine/shapelogic_engine`, else the release one. A
  packaged app runs the copy in its resources and nothing else: it ignores
  `SHAPELOGIC_ENGINE`, `SHAPELOGIC_CALL_LOG`, `SHAPELOGIC_AUTOSAVE_SECONDS`,
  `SHAPELOGIC_PAUSE_ASK_SECONDS`, `SHAPELOGIC_BRIEF_SAVE_POINT_SECONDS`,
  `SHAPELOGIC_LONG_SEARCH_SECONDS`, `SHAPELOGIC_BACKGROUND` and
  electron-vite's `ELECTRON_RENDERER_URL` (`src/main/security.ts`); only `SHAPELOGIC_USER_DATA` is taken (or, when
  it is not set, its name up to v2.1, `BT_USER_DATA`). Either way the
  engine must say the app's version.

## Layout

- `src/engine/`: the client, platform-free: `framing.ts` (stdout to
  messages and frames), `frames.ts` (typed-array views), `client.ts`
  (`EngineClient`), `dispatch.ts` (replies before their events),
  `client-types.ts`, `errors.ts`, `bridge.ts` (what crosses IPC),
  `recorder.ts`, `transport.ts`, `handlers.ts` (the event handlers),
  `serve.ts` (the host's side of the bridge), `api.generated.ts`; and
  `node-transport.ts` (the child process, Node only).
- `src/main/`: Electron's main process: `engine-host.ts` (one engine,
  restarted when it dies), `engine-path.ts`, `security.ts` (the window's options, the switches a
  packaged app takes, the requests and permissions allowed, the help
  links), `path-grants.ts` (the files a window's engine may be given),
  `app-ipc.ts` (over `ipc/`, one module per group), `menu.ts`, `export-file.ts`, `rescue.ts`,
  `state-store.ts`, `index.ts` (with `SHAPELOGIC_CALL_LOG=<file>` every call
  of the renderer is logged there with how it ended; the e2e tests read it;
  `SHAPELOGIC_AUTOSAVE_SECONDS=<n>` shortens the Solver's autosave from 20
  minutes, `SHAPELOGIC_PAUSE_ASK_SECONDS=<n>` the work a sliding move must
  lose before Pause asks, from a minute,
  `SHAPELOGIC_BRIEF_SAVE_POINT_SECONDS=<n>` how long a save point File ▸ Save
  asks of an assembly run may take, from 3 minutes, and
  `SHAPELOGIC_LONG_SEARCH_SECONDS=<n>` the Time used at which the notice of
  a long sliding search comes, from 5 hours, for the e2e tests).
- `src/preload/`: `window.sl` and `window.slApp`.
- `src/renderer/`: `index.html` and `styles.css` (the mockup's body and
  stylesheet; a module's own rules sit beside it as `<module>.css`), `main.ts`, `engine-proxy.ts` (the client's interface over
  `window.sl`); `shell/` (the app's frame: `app.ts`, `keys.ts` the one
  keyboard table, `keyboard.ts`, `layout.ts`, `settings.ts`, `prefs.ts`,
  `theme.ts`, `status.ts`, `escape.ts`, `history.ts` (undo and redo),
  `popover.ts`, `confirm.ts`, `topbar.ts`, `icons.ts`, `cursors.ts`,
  `piece-colors.ts`, `dom.ts`),
  `state/` (`store.ts` the mirror of the engine, `edits.ts` the edits
  under way, `solves.ts` the solve records), `view3d/` (the 3D view:
  `view.ts`, `renderer.ts`, `camera.ts`, `viewcube.ts`, `mesh.ts`,
  `material.ts`, `scene.ts`, `pieces.ts`, `solution.ts`, `overlays.ts`,
  `picking.ts`, `meshcache.ts`, `extent.ts`, `toolbar.ts`, `preview.ts`),
  `entities/` (the Entities workspace: `workspace.ts`, `shapes-list.ts`,
  `inspector.ts`, `editor-card.ts`, `grid2d.ts`, `layer-geometry.ts`,
  `shape-cells.ts`, `stroke.ts`, `edit3d.ts`, `tools.ts`,
  `editor-state.ts`, `glyphs.ts`), `puzzle/` (the Puzzle workspace),
  `solver/` (the Solver workspace: `workspace.ts`, `run-card.ts`,
  `solutions-card.ts`, `player.ts`, `poses.ts`, `pager.ts`, `settings.ts`,
  `autosave.ts`), `play/` (the Play workspace, a sliding or a stacking puzzle
  played by hand: `workspace.ts` and `kind.ts`; a sliding puzzle's
  `sliding.ts`, `board.ts`, `game.ts`, `follow.ts`, `moves-file.ts`; a
  stacking puzzle's `stacking.ts`, `stack-board.ts`, `stack-look.ts`,
  `stack-game.ts`, `stack-moves-file.ts`).
- `tools/`: `gen-api.ts` (the types), `sessions.ts` and
  `record-sessions.ts` (the recorded sessions), `dist.ts` (the packaged
  app), `project-version.ts` (the project's version, from the git tag).
- `packaging/`: the icons (the original's).
- `fake-engine/`: `fake-engine.ts` (a recording replayed as a transport),
  `recordings/`.
- `tests/`: `unit/` (`unit/renderer/` for the app's pure parts), `engine/`
  (against the real engine), `e2e/` (Playwright: `app.ts` launches the
  built app and calls its engine through the page's bridge, `editor.ts`
  drives the voxel editor, `puzzle.ts` the Puzzle's cards, `solver.ts` the
  Solver's; `packaged.smoke.ts` the packaged app's smoke test;
  `__screenshots__/` the reference screenshots),
  `helpers/` (`engine-path.ts` the engine every suite runs and the run's
  copy of it, `png.ts` the pictures the tests put on pieces).

## Rules

See AGENTS.md, "The web front end": the engine is the truth; every
mutating call waits for its revision; `invalid_state` is "pause first";
the renderer never sees Node; frames are never parsed by hand; files taken
from the mockup cite it.
