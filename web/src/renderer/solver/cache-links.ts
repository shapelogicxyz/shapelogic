// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tells the main process which puzzle and problem the cache folder's
// search folders belong to, so View ▸ Manage Cache and Autosave Files
// names them after it (main/cache-files.ts): the engine names a sliding or
// stacking search's folder by the problem's contents, and only the window
// knows the puzzle's file. Asked of the engine (solve.searchFolders) when a
// run of a sliding or stacking problem ends (a pause saves its search, and
// so does the crash recovery journal's pause), now and then while one runs
// (a sliding search saves itself as it goes, which a crash leaves behind),
// and for every problem when such a puzzle opens (searches saved before
// this was told). Nothing is sent for a folder the engine does not name.
//
// It also tells main which of this window's sliding and stacking solves
// run now and which folders their searches write (main/cache-runs.ts,
// docs/PLAN_FINISHED/SLIDE-PAUSE-KEEP-WORK-PLAN.md, F.2), so the cache window
// shows a running search's line from Solve on: at once when a run is
// launched or seen (no folder named yet: the line says Starting), its
// folders asked every half second until its search names one (a fresh
// solve names its search's folder only once its search began), then again
// every few seconds while it runs, what it does now with its progress, and
// the run gone when it ends or the document goes. Each run is told with
// the time this window first saw it (`since`, never the same for two runs
// here), which names it: the cache window's Abort and Delete aborts only
// the run of that time (`sinceOf`).

import type { CacheRun, SlApp } from '../../engine/app-bridge.ts';
import { runDoing } from '../shell/cache-text.ts';
import type { Solves } from '../state/solves.ts';
import type { Store } from '../state/store.ts';

/** The least time between two links of one problem while its run goes on (ms). */
const WHILE_RUNNING_MS = 60_000;

/** The least time between two askings of a running search's folders, and two tellings of its progress (ms). */
const RUN_FOLDERS_MS = 5000;
const RUN_TELL_MS = 2000;

/** How often a run's folders are asked for while its search has named none, and for how long at most (ms). */
export const FIRST_FOLDERS_MS = 500;
const FIRST_FOLDERS_FOR_MS = 30_000;

/** A run of this window as the linker keeps it: the folders its search uses, since when it runs. */
interface Running {
  folders: string[];
  since: number;
  /** When its folders were last asked for. */
  asked: number;
  /** The timer asking for its first folders, while it has none. */
  first: ReturnType<typeof setTimeout> | null;
}

export class CacheLinker {
  private readonly store: Store;
  private readonly solves: Solves;
  private readonly app: SlApp;
  private readonly name: () => string;
  /** When each problem was last linked while its run went on. */
  private readonly last = new Map<string, number>();
  /** This window's sliding and stacking runs, by problem. */
  private readonly runs = new Map<string, Running>();
  /** When the runs were last told (progress tells at most so often). */
  private told = 0;
  /** The last run's `since`: the next is later. */
  private lastSince = 0;

  /** `name`: the name the top bar shows the puzzle by. */
  constructor(store: Store, solves: Solves, app: SlApp, name: () => string) {
    this.store = store;
    this.solves = solves;
    this.app = app;
    this.name = name;
    let generation = -1;
    store.subscribe((c) => {
      if (c.kind !== 'document' || store.snapshot === null || store.generation === generation) {
        return;
      }
      generation = store.generation;
      this.last.clear();
      if (this.runs.size > 0) {
        this.clear();
        this.tell();
      }
      if (this.searching()) {
        for (const p of store.snapshot.problems) {
          void this.link(p.id);
        }
      }
    });
    solves.subscribe((c) => {
      if (c.kind === 'cleared') {
        if (this.runs.size > 0) {
          this.clear();
          this.tell();
        }
        return;
      }
      if (c.problem === null || !this.searching()) {
        return;
      }
      if (c.kind === 'launch' || c.kind === 'state') {
        this.follow(c.problem);
      } else if (c.kind === 'ended') {
        if (this.drop(c.problem)) {
          this.tell();
        }
        void this.link(c.problem);
      } else if (c.kind === 'progress') {
        this.progress(c.problem);
      }
    });
  }

  /** Whether the puzzle's searches keep folders in the cache folder (sliding and stacking). */
  private searching(): boolean {
    const grid = this.store.snapshot?.grid;
    return grid === 'sliding' || grid === 'stacking';
  }

  /** Whether a problem's run is under way here (launched, or told active). */
  private isRunning(problem: string): boolean {
    const r = this.solves.peek(problem);
    return r !== undefined && (r.launched || r.phase === 'active');
  }

  /**
   * When this window first saw the problem's run under way (what it told
   * main), or undefined when none runs here: the cache window's abort names
   * the run by it.
   */
  sinceOf(problem: string): number | undefined {
    return this.runs.get(problem)?.since;
  }

  /** A run gone from the list (its first folders no longer asked for); whether it was there. */
  private drop(problem: string): boolean {
    const run = this.runs.get(problem);
    if (run?.first != null) {
      clearTimeout(run.first);
    }
    return this.runs.delete(problem);
  }

  private clear(): void {
    for (const problem of [...this.runs.keys()]) {
      this.drop(problem);
    }
  }

  /** A run launched or told: kept and told at once, its folders asked for until its search names some. */
  private follow(problem: string): void {
    if (this.runs.has(problem) || !this.isRunning(problem)) {
      return;
    }
    // (later than any run before, in the same millisecond too)
    this.lastSince = Math.max(Date.now(), this.lastSince + 1);
    const run: Running = { folders: [], since: this.lastSince, asked: 0, first: null };
    this.runs.set(problem, run);
    this.tell();
    void this.ask(problem);
    const until = Date.now() + FIRST_FOLDERS_FOR_MS;
    const again = (): void => {
      run.first = null;
      if (this.runs.get(problem) !== run || run.folders.length > 0 || Date.now() >= until) {
        return;
      }
      void this.ask(problem).finally(() => {
        if (this.runs.get(problem) === run && run.folders.length === 0) {
          run.first = setTimeout(again, FIRST_FOLDERS_MS);
        }
      });
    };
    run.first = setTimeout(again, FIRST_FOLDERS_MS);
  }

  /** A run's progress: told now and then, its folders asked for again every few seconds. */
  private progress(problem: string): void {
    const run = this.runs.get(problem);
    if (run === undefined) {
      this.follow(problem);
      return;
    }
    const now = Date.now();
    if (now - run.asked >= RUN_FOLDERS_MS) {
      void this.ask(problem);
    } else if (now - this.told >= RUN_TELL_MS) {
      this.tell();
    }
    if (now - (this.last.get(problem) ?? 0) >= WHILE_RUNNING_MS) {
      this.last.set(problem, now);
      void this.link(problem);
    }
  }

  /**
   * The folders a run's search uses now (in use, and its offloaded
   * moves'), asked of the engine; told with the run, and linked to the
   * puzzle when new ones came.
   */
  private async ask(problem: string): Promise<void> {
    const run = this.runs.get(problem);
    if (run === undefined) {
      return;
    }
    run.asked = Date.now();
    const gen = this.store.generation;
    let searches: { folder: string; inUse: boolean; offloaded: string[] }[];
    try {
      ({ searches } = await this.store.engine.call('solve.searchFolders', { problem }));
    } catch {
      return;
    }
    if (this.store.generation !== gen || this.runs.get(problem) !== run) {
      return;
    }
    const folders: string[] = [];
    for (const s of searches) {
      if (s.inUse) {
        folders.push(s.folder, ...s.offloaded);
      }
    }
    const fresh = folders.some((f) => !run.folders.includes(f));
    run.folders = folders;
    this.tell();
    if (fresh) {
      void this.link(problem);
    }
  }

  /** Tells main this window's runs as they are now (none: the window has none). */
  tell(): void {
    this.told = Date.now();
    const snap = this.store.snapshot;
    const kind = snap?.grid;
    const runs: CacheRun[] = [];
    if (snap !== null && (kind === 'sliding' || kind === 'stacking')) {
      for (const [problem, run] of this.runs) {
        const p = snap.problems.find((x) => x.id === problem);
        if (p === undefined) {
          continue;
        }
        const g = this.solves.peek(problem)?.progress ?? null;
        runs.push({
          problem,
          kind,
          path: snap.path,
          name: this.name(),
          problemName: p.name !== '' ? p.name : p.label,
          folders: run.folders,
          since: run.since,
          usedMs: g?.usedMs ?? 0,
          moves: g?.searchDepth ?? 0,
          doing: runDoing(g),
        });
      }
    }
    this.app.tellCacheRuns(runs);
  }

  private async link(problem: string): Promise<void> {
    const gen = this.store.generation;
    let folders: string[];
    try {
      ({ folders } = await this.store.engine.call('solve.searchFolders', { problem }));
    } catch {
      // the problem went, or the engine with it: nothing to name
      return;
    }
    const snap = this.store.snapshot;
    const p = snap?.problems.find((x) => x.id === problem);
    if (folders.length === 0 || snap === null || p === undefined || this.store.generation !== gen) {
      return;
    }
    this.app.linkCacheFolders({
      folders,
      path: snap.path,
      name: this.name(),
      problem: p.name !== '' ? p.name : p.label,
    });
  }
}
