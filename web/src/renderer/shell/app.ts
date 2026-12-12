// SPDX-License-Identifier: GPL-3.0-or-later
//
// The shell put together: the engine proxy, the store and the solve
// records, the top bar, the workspace rail and cards (the Entities
// workspace: entities/workspace.ts; the Puzzle workspace:
// puzzle/workspace.ts; the Solver workspace: solver/workspace.ts),
// the 3D view, the status bar, the settings, the status window and the
// floating panels (stage 5), the menus, the files, the rescue copy, the
// help and the settings and layouts kept across sessions (stage 6), and the
// keys of the one table. From docs/mockup/index.html: its orchestration
// (`renderAll`, the keydown handler's shell rows) and `updateStatus`.

import { EngineProxy } from '../engine-proxy.ts';
import { Exports } from '../export/exports.ts';
import { animationOf } from '../export/exports.ts';
import { StatusWindow } from '../entities/status-window.ts';
import { entitiesStatus, EntitiesWorkspace } from '../entities/workspace.ts';
import { PlayWorkspace } from '../play/workspace.ts';
import { PuzzleWorkspace } from '../puzzle/workspace.ts';
import { CacheLinker } from '../solver/cache-links.ts';
import { installSearchHelp } from '../solver/search-help.ts';
import { openToShapes } from '../solver/to-shapes.ts';
import { SolverWorkspace } from '../solver/workspace.ts';
import type { FileExport } from '../export/exports.ts';
import { isActive } from '../state/solves.ts';
import { Edits } from '../state/edits.ts';
import { Solves } from '../state/solves.ts';
import { Store } from '../state/store.ts';
import { View3D } from '../view3d/view.ts';
import type { StoredState } from '../../engine/app-bridge.ts';
import { dialogOpen, installDialogs, setLogViewer, tell } from './dialog.ts';
import { installChangeNotices } from './dropped-notice.ts';
import { Files } from './files.ts';
import { Imports } from './imports.ts';
import { Merger } from './merge.ts';
import { cacheRunsChanged } from './cache-events.ts';
import { openCacheFiles } from './cache-files.ts';
import type { CacheFilesHost } from './cache-files.ts';
import { openSaveFiles } from './save-files.ts';
import { noticeCacheAtStart } from './cache-notice.ts';
import { openLogFiles } from './log-files.ts';
import { openCliTool } from './cli-tool.ts';
import { openAbout, openKeys, openNotes } from './help.ts';
import { EngineFailure } from './engine-failure.ts';
import { Menus } from './menus.ts';
import { gridInfo, tiltedInfo } from './new-grids.ts';
import { isTilted } from '../state/tilted.ts';
import { keepState } from './persist.ts';
import { keepPicturesOf } from './piece-images.ts';
import { engineSettingsOf, prefs, setPrefs, validPrefs } from './prefs.ts';
import { Rescue } from './rescue.ts';
import { stepBack } from './escape.ts';
import { installKeyboard, onKey, setModal } from './keyboard.ts';
import {
  installLayout,
  onLayout,
  restoreLayout,
  setTab,
  tab,
  toggleCard,
  toggleFocus3d,
} from './layout.ts';
import { installPanels } from './panel.ts';
import { autoCheck, checkNow } from './updates.ts';
import { closePop, installPopover } from './popover.ts';
import { installSettings, openSettings, settingsOpen } from './settings.ts';
import { flash, reportError, setHintTeller, setStatusProvider, updateStatus } from './status.ts';
import { installTheme } from './theme.ts';
import { installTopBar } from './topbar.ts';
import { byId, esc } from './dom.ts';

/**
 * What the status bar says: the engine's state, else the workspace's (the
 * mockup's updateStatus: the shape shown; pzStatus: the problem's fit).
 */
function statusLine(
  store: Store,
  puzzle: PuzzleWorkspace,
  solver: SolverWorkspace,
  play: PlayWorkspace,
): string {
  const s = store.status;
  if (s === null) {
    return 'Starting the engine…';
  }
  if (s.state === 'exited') {
    return `The engine stopped${s.signal !== null ? ` (${esc(s.signal)})` : s.code !== null ? ` (exit ${s.code})` : ''}; starting it again…`;
  }
  if (s.state === 'failed') {
    return `The engine could not be kept running: ${esc(s.reason)} (see Help ▸ Copy Diagnostics)`;
  }
  if (store.snapshot === null) {
    return '';
  }
  return tab === 'puzzle'
    ? puzzle.statusLine()
    : tab === 'solver'
      ? solver.statusLine()
      : tab === 'play'
        ? play.statusLine()
        : entitiesStatus(store);
}

// the grid of the document in the voxel editor's header (the mockup's
// renderVType: fixed when the puzzle is made), named as File ▸ New names it
function renderGridChip(store: Store): void {
  const grid = store.snapshot?.grid;
  // a brick puzzle with a tray is a Tilted Square puzzle
  const label =
    grid === undefined
      ? ''
      : isTilted(store.snapshot)
        ? tiltedInfo.name
        : ((gridInfo as Partial<Record<string, { name: string }>>)[grid]?.name ??
          store.info?.grids.find((g) => g.grid === grid)?.label ??
          grid);
  const chip = byId('vtChip');
  chip.style.display = label === '' ? 'none' : '';
  chip.innerHTML = `Type: ${esc(label)}`;
  chip.title = `Puzzle type: ${label} — fixed when the file is created (File ▸ New); it cannot be changed afterwards.`;
}

/** Starts the app in the page, with the settings and layouts the last session kept. */
export function startApp(saved: StoredState = {}): {
  store: Store;
  view: View3D;
  entities: EntitiesWorkspace;
  puzzle: PuzzleWorkspace;
  solver: SolverWorkspace;
  play: PlayWorkspace;
} {
  const app = window.slApp;
  if (saved.prefs !== undefined) {
    setPrefs(validPrefs(saved.prefs));
  }
  const engine = new EngineProxy(window.sl);
  const store = new Store(engine);
  // each write of the puzzle file is backed up by the main process (none in the demo)
  store.backups = app;
  // each engine gets the settings kept (undo depth, threads, memory, disk)
  store.wantedSettings = () => engineSettingsOf(prefs);
  // settings another window changed (persist.ts) reach this window's
  // engine too; what it has already is not sent again
  const takeEngineSettings = (): void => {
    const now = store.settings;
    if (now === null || !store.running) {
      return;
    }
    const wanted = store.wantedSettings();
    const change = Object.fromEntries(
      Object.entries(wanted).filter(([k, v]) => now[k as keyof typeof now] !== v),
    );
    if (Object.keys(change).length > 0) {
      store.setEngineSettings(change).catch(() => {
        // the engine went: the next one is started with the settings wanted
      });
    }
  };
  const solves = new Solves(engine);
  // another document (or engine): its problems' ids are new; the old
  // document's last idle and analyseEnded come after this. A run already
  // under way (the page reloaded) is taken from the snapshot.
  let generation = store.generation;
  store.subscribe((c) => {
    if (c.kind !== 'document') {
      return;
    }
    if (store.generation !== generation) {
      generation = store.generation;
      solves.clear();
    }
    solves.adopt(store.snapshot?.problems ?? []);
  });

  installTheme();
  installPopover();
  installDialogs();
  installSearchHelp();
  // a failed write Windows may have blocked: a message with the hint (cleanup item 2.5)
  setHintTeller((text) => {
    tell(text, true);
  });
  installPanels();
  installLayout();
  if (saved.layout !== undefined) {
    restoreLayout(saved.layout);
  }
  keepState(app, takeEngineSettings);
  installSettings(store);
  // the unsaved mark's list is the File menu's (files, made below, before any click)
  installTopBar(store, app, () => {
    void files.listChanges();
  });
  const view = new View3D(store);
  const edits = new Edits(store);
  const entities = new EntitiesWorkspace(store, view, edits);
  const puzzle = new PuzzleWorkspace(store, view, edits);
  const solver = new SolverWorkspace(store, view, edits, solves);
  // the status window: View ▸ Status Window
  const status = new StatusWindow(store, edits);
  const runsUnderWay = (): boolean =>
    solver.autosave.runsUnderWay() ||
    (store.snapshot?.problems.some((p) => isActive(p.solve)) ?? false);
  if (app.keepsLog) {
    // the warnings' and errors' View Logs (the rescue copy's offer is one)
    setLogViewer(() => {
      void openLogFiles(app);
    });
  }
  const rescue = new Rescue(
    store,
    app,
    () =>
      edits.idle &&
      !solver.calling &&
      !solver.autosave.busy &&
      // a run launched counts before its first state is told
      !solves.running &&
      !solves.analysisActive &&
      !runsUnderWay() &&
      !(store.snapshot?.problems.some((p) => p.analysing) ?? false),
  );
  // the crash recovery journal writes a puzzle without a file to the rescue copy
  solver.autosave.rescue = () => rescue.saveNow();
  const files = new Files(
    store,
    app,
    {
      get current() {
        return solver.current;
      },
      showProblem: (problem) => {
        setTab('solver');
        solver.selectProblem(problem);
      },
      showSolver: () => {
        setTab('solver');
      },
      runsUnderWay,
      saveFile: (path, why) => solver.autosave.saveFile(path, why),
      goesOn: (problem) => solver.autosave.goesOn(problem),
      get savedSearch() {
        return solver.savedSearch;
      },
      runningSolves: () => solver.runningSolves(),
      askAfterMs: solver.askAfterMs,
      pauseAll: (saving) => solver.pauseAll(saving),
      closeWait: (asked) => solver.closeWait(asked),
      closeGivenUp: (wait) => solver.closeGivenUp(wait),
      showEntities: () => {
        setTab('entities');
      },
    },
    () => rescue.discard(),
  );
  // the cache manager names the search folders after the puzzle and problem,
  // and shows this window's running searches (told to main as they run)
  const linker = new CacheLinker(store, solves, app, () => files.name);
  const cacheHost: CacheFilesHost = {
    openSearch: (path, folders) => files.openSearch(path, folders),
    showSolve: (problem) => {
      if (store.snapshot?.problems.some((p) => p.id === problem) === true) {
        setTab('solver');
        solver.selectProblem(problem);
      }
    },
  };
  // the cache window's Abort and Delete of a run of this window (asked
  // there, in this window or another: only the run it listed, by the time
  // this window first saw it), its Show Solve from another one, and a
  // change of the runs the windows told (an open cache window lists again)
  app.onCacheRequest((r) => {
    if (r.kind === 'changed') {
      cacheRunsChanged();
      return;
    }
    if (r.kind === 'show') {
      cacheHost.showSolve(r.problem);
      return;
    }
    if (linker.sinceOf(r.problem) !== r.since) {
      app.cacheAborted(r.token, 'gone');
      return;
    }
    void solver.abortForCache(r.problem).then(
      (ended) => {
        linker.tell();
        app.cacheAborted(r.token, ended ? 'ended' : 'running');
      },
      () => {
        app.cacheAborted(r.token, 'running');
      },
    );
  });
  const exports = new Exports(store, app, view, {
    get name() {
      return files.name;
    },
    animation: () => animationOf(solver.player),
  });
  const imports = new Imports(store, app, {
    get name() {
      return files.name;
    },
    get problem() {
      return puzzle.current;
    },
    confirmDiscard: (action) => files.confirmDiscard(action),
    showEntities: () => {
      setTab('entities');
    },
  });
  // a sliding or a stacking puzzle played by hand (decisions 0039 and 0042)
  const play = new PlayWorkspace(store, edits, app, {
    get name() {
      return files.name;
    },
  });
  // File ▸ Merge 2 Puzzle Files… (docs/PLAN_FINISHED/MERGE-PUZZLE-FILES-PLAN.md)
  const merger = new Merger(store, app, {
    get name() {
      return files.name;
    },
    merged: (outcome) => {
      // the games the merge set are the engine's: the Play tab takes them,
      // so its next send keeps them (undo and redo: history.ts)
      if (outcome.games.length > 0) {
        void play.reload();
      }
    },
  });
  // the picture caches keep what the document names; after the views, which let go first
  keepPicturesOf(store);
  solver.exportStl = (problem, row) => {
    void exports.solutionStl(problem, row);
  };
  // File ▸ Export's formats, from the menu and from the Solver's Export menu
  const fileExport: Record<FileExport, () => void> = {
    scad: () => void imports.exportScad(),
    image: () => void exports.image(),
    vector: () => void exports.vector(),
    stl: () => void exports.stlFile(),
    glb: () => void exports.animation(),
  };
  solver.fileExport = (k) => {
    fileExport[k]();
  };
  // the window says when its engine cannot start (cleanup item 2.3)
  const engineFailure = new EngineFailure(store, app);
  const menus = new Menus(
    store,
    app,
    view,
    {
      openPath: (c) => {
        void files.openPath(c.path);
      },
      openCopy: (c) => {
        void files.openCopy(c.path, c.name, c.time);
      },
      close: (c) => {
        void files.close(c.quit === true, c.shutdown === true);
      },
      importPaused: () => {
        void files.importPaused();
      },
      exportPaused: () => {
        void files.exportPaused();
      },
      importPs3d: () => {
        void imports.importFile('puzzleSolver3D');
      },
      importScad: () => {
        void imports.importFile('puzzlecad');
      },
      exportScad: fileExport.scad,
      exportImage: fileExport.image,
      exportVector: fileExport.vector,
      exportStl: fileExport.stl,
      exportGlb: fileExport.glb,
      toShapes: () => {
        openToShapes(store, edits, solver.current);
      },
      mergePuzzle: () => {
        void merger.run();
      },
      convertGrid: () => {
        void imports.convertGrid();
      },
      notes: () => {
        openNotes(store);
      },
      statusWindow: () => {
        status.open();
      },
      cacheFiles: () => {
        void openCacheFiles(app, cacheHost);
      },
      saveFiles: () => {
        void openSaveFiles(app, files);
      },
      logFiles: () => {
        void openLogFiles(app);
      },
      about: () => {
        openAbout(store, app.version);
      },
      cliTool: () => {
        void openCliTool(app);
      },
      checkUpdates: () => {
        void checkNow(app);
      },
    },
    {
      animation: () => animationOf(solver.player) !== null,
      solverProblem: () => {
        const p = solver.problem;
        return p === null
          ? null
          : {
              // a stacking problem is paused when its search is saved (problemPaused)
              paused:
                (solver.stacking ? solver.savedSearch !== null : p.state === 'solving') &&
                !isActive(solver.stateOf(p.id)),
            };
      },
      playHistory: () => play.history(),
      engineFailed: () => engineFailure.failed,
      showEngineFailure: () => {
        engineFailure.show();
      },
    },
  );
  // the log's Startup line: the first document shown (cleanup item 2.7)
  const told = store.subscribe((c) => {
    if (c.kind === 'document' && store.snapshot !== null) {
      told();
      requestAnimationFrame(() => {
        app.ready();
      });
    }
  });
  // the Solver's problem and its solve change the menus too: look now and then
  window.setInterval(() => {
    menus.update();
  }, 1000);

  setStatusProvider(() => statusLine(store, puzzle, solver, play));
  store.subscribe((c) => {
    if (c.kind === 'status' || c.kind === 'document' || c.kind === 'selection') {
      updateStatus(c.kind === 'status');
    }
    if (c.kind === 'status') {
      // the engine's state, readable from outside (the e2e tests)
      byId('stage').dataset.engine = store.status?.state ?? '';
    }
    if (c.kind === 'document' || c.kind === 'settings') {
      renderGridChip(store);
    }
    if (c.kind === 'document') {
      if (byId('stage').dataset.generation !== String(store.generation)) {
        // another document: a menu open on the old one's shape or problem (ids repeat) closes
        closePop();
      }
      // which document and revision the page shows (the e2e tests wait on them)
      byId('stage').dataset.generation = String(store.generation);
      byId('stage').dataset.revision = String(store.snapshot?.revision ?? '');
    }
    if (c.kind === 'document' && c.restarted) {
      flash('The engine was started again: a new, empty document', 5000);
    }
  });
  store.onError((e) => {
    reportError(e);
  });
  // what an opened file changed
  store.onNotice(tell);
  // what a change did beyond what was asked: the engine's words, and the
  // solutions and paused solves an edit of shapes removed
  installChangeNotices(store);
  onLayout(() => {
    updateStatus();
  });
  renderGridChip(store);

  setModal(() => settingsOpen() || dialogOpen());
  onKey('workspace.entities', () => {
    setTab('entities');
    return true;
  });
  onKey('workspace.puzzle', () => {
    setTab('puzzle');
    return true;
  });
  onKey('workspace.solver', () => {
    setTab('solver');
    return true;
  });
  // only while a sliding puzzle is open: the tab is in the rail then
  onKey('workspace.play', () => {
    setTab('play');
    return true;
  });
  onKey('settings', () => {
    openSettings();
    return true;
  });
  onKey('help.keys', () => {
    openKeys();
    return true;
  });
  onKey('card.left', () => {
    toggleCard('L');
    return true;
  });
  onKey('card.right', () => {
    toggleCard('R');
    return true;
  });
  onKey('focus3d', () => {
    toggleFocus3d();
    return true;
  });
  onKey('escape', stepBack);
  installKeyboard();
  autoCheck(app);
  // what else the cache folder holds, once the rescue copy's offer is answered
  void rescue.startLooked.then(() =>
    noticeCacheAtStart(app, () => {
      void openCacheFiles(app, cacheHost);
    }),
  );
  return { store, view, entities, puzzle, solver, play };
}
