// SPDX-License-Identifier: GPL-3.0-or-later
//
// window.slApp's cache folder and cache manager (a group of ../app-ipc.ts,
// cleanup item 13.4). The cache folder (cache-folder.ts) is chosen in this
// process's folder dialog, and what to do with the data there is the
// renderer's answer to the choice it was handed, never a path of its own.
// The cache manager (cache-files.ts) lists what the cache folder and the
// rescue copies hold and deletes an item by the id it listed it by; a
// window's links of its search folders name only folders in the cache
// folder in use, and a puzzle file only one the window was handed. Each
// window tells its runs under way (cache-runs.ts), which mark the items
// they use for every window's list, and every listing asks the engines
// too (after the folders were read), so a folder a running solve uses is
// never listed as idle; a change of the runs told has every window's open
// cache manager list again at once (`sl:cache-request` `changed`). The
// update a cache manager asks for while it is open walks again only what
// they write (cache-files.ts's WalkCache). An item a running solve uses is
// deleted by Abort and Delete: its window asked to abort that very run,
// its end waited for within the engine's grace; and before any search's
// files go, the engines are asked again what their runs use. A paused
// sliding search's half-built move is asked of the asking window's engine
// (sliding.halfBuilt) and dropped by it (Drop Half-Built Move).

import { resolve } from 'node:path';

import { app, dialog } from 'electron';
import type { WebContents } from 'electron';

import {
  isCacheAbortOutcome,
  isCacheAction,
  isCacheLink,
  isCacheRuns,
} from '../../engine/app-bridge.ts';
import type { CacheDeleteResult, CacheHalfBuilt, CacheItem } from '../../engine/app-bridge.ts';
import type { CacheFolderManager } from '../cache-folder.ts';
import type { OffloadFolderManager } from '../offload-folder.ts';
import { diskUse } from '../offload-folder.ts';
import { deleteItem, listItems, WalkCache } from '../cache-files.ts';
import type { CacheLinks } from '../cache-files.ts';
import { abortAndDelete, dropHalfBuilt, HalfBuiltCache, inUseOf, withRuns } from '../cache-runs.ts';
import type { CacheRuns, RunUse } from '../cache-runs.ts';
import { STOP_GRACE_MS } from '../engine-host.ts';
import type { PathGrants } from '../path-grants.ts';
import type { RescueSlots } from '../rescue.ts';
import { post } from './register.ts';
import type { Registrar } from './register.ts';

/** What the cache folder and the cache manager need of the main process. */
export interface CacheIpc {
  /** The cache folder in use and its choices. */
  cache: CacheFolderManager<WebContents>;
  /** The offload folder in use (decision 0050), and those used before. */
  offload: OffloadFolderManager;
  /** The search folders' links to their puzzles (the cache manager's names). */
  cacheLinks: CacheLinks;
  /** The windows' rescue copies, which the cache manager lists too. */
  rescue: Pick<RescueSlots<number>, 'all'>;
  /** The files each window was handed (a link names only those). */
  paths: Pick<PathGrants<WebContents>, 'allows'>;
  /** The runs each window told under way, and the aborts asked of them (cache-runs.ts). */
  cacheRuns: CacheRuns;
  /** What the windows' running solves use now, asked of their engines (cache-runs.ts's askEngines): each listing's, and a delete's last check. */
  engineUse(): Promise<RunUse>;
  /**
   * A window's engine's answers of a saved search's folder in the cache
   * folder: its half-built move (sliding.halfBuilt; null with none; thrown
   * with no engine running, so that it is asked again), and the drop
   * (sliding.dropHalfBuilt: what it freed; its errors thrown).
   */
  halfBuilt(window: number, folder: string): Promise<CacheHalfBuilt | null>;
  dropHalfBuilt(window: number, folder: string): Promise<number>;
  /** A window's renderer by its id (its web contents' id), or null when it is gone. */
  contents(window: number): Pick<WebContents, 'send'> | null;
  /** Show Solve: a window brought forward (not in the tests' background mode). */
  raise(window: number): void;
}

/** Registers the cache folder's and the cache manager's channels. */
export function installCacheIpc(r: Registrar, h: CacheIpc): void {
  // the cache folder: the renderer names an operation, never a path
  r.handle('sl:cache-folder', null, () => h.cache.info());
  r.handle('sl:cache-choose', null, async (e, win, useDefault) => {
    if (typeof useDefault !== 'boolean') {
      return null;
    }
    if (useDefault) {
      return h.cache.choose(e.sender, undefined);
    }
    const res = await dialog.showOpenDialog(win, {
      title: 'Choose the Cache Folder',
      buttonLabel: 'Use This Folder',
      message: 'ShapeLogic makes a ShapeLogic folder for its cache data in the folder you choose.',
      properties: ['openDirectory', 'createDirectory'],
      defaultPath: h.cache.chosen ?? app.getPath('home'),
    });
    const folder = res.canceled ? undefined : res.filePaths[0];
    if (folder === undefined) {
      return { status: 'canceled' };
    }
    return h.cache.choose(e.sender, folder);
  });
  r.handle('sl:cache-finish', null, (e, _win, action) =>
    isCacheAction(action) ? h.cache.finish(e.sender, action) : null,
  );
  r.handle('sl:cache-use', null, async () => {
    await h.cache.start();
    return diskUse(h.cache.folders.slide);
  });

  // the offload folder: chosen in this process's folder dialog, or turned off
  r.handle('sl:offload-folder', null, () => h.offload.info());
  r.handle('sl:offload-choose', null, async (_e, win, off) => {
    if (typeof off !== 'boolean') {
      return null;
    }
    if (off) {
      return h.offload.choose(undefined);
    }
    const res = await dialog.showOpenDialog(win, {
      title: 'Choose the Offload Folder',
      buttonLabel: 'Use This Folder',
      message:
        'ShapeLogic makes a ShapeLogic folder in the folder you choose, on another disk, for the older moves of its sliding searches.',
      properties: ['openDirectory', 'createDirectory'],
      defaultPath: app.getPath('home'),
    });
    const folder = res.canceled ? undefined : res.filePaths[0];
    if (folder === undefined) {
      return { status: 'canceled' };
    }
    return h.offload.choose(folder);
  });

  // the cache manager: the renderer names an item by its id, never a path
  const walks = new WalkCache();
  const halves = new HalfBuiltCache();
  /** The folders the engines named in use at the last listing: walked again at the next. */
  let named = new Set<string>();
  const hot = (): Set<string> => new Set([...h.cacheRuns.folders(), ...named]);
  const remember = (use: RunUse): void => {
    named = new Set(
      'refused' in use ? [] : use.runs.flatMap((e) => e.folders.map((f) => resolve(f))),
    );
  };
  /** The items marked with the runs, as a window sees them (its runs here, the others' elsewhere). */
  const shown = (items: readonly CacheItem[], asker: number, use: RunUse): CacheItem[] =>
    withRuns(items, h.cacheRuns.all(), asker, use, h.cacheRuns.ending());
  /**
   * The items as a window sees them; `fresh`: every folder walked again.
   * The engines are asked once the folders were read, so a folder a run
   * made before then is named by its engine.
   */
  const listFor = async (
    asker: number,
    fresh: boolean,
    also: readonly string[] = [],
  ): Promise<CacheItem[]> => {
    await h.cache.start();
    const w = walks.walks(fresh, new Set([...hot(), ...also.map((f) => resolve(f))]));
    const items = await listItems(
      h.cache.folders,
      h.rescue.all(),
      h.cacheLinks,
      h.offload.folders,
      w,
    );
    w.done();
    const use = await h.engineUse();
    remember(use);
    return halves.with(shown(items, asker, use), (folder) => h.halfBuilt(asker, folder));
  };
  /** Deletes an item no running solve uses, the engines asked just before (the list after it marked by that answer). */
  const removeFor = async (asker: number, id: string): Promise<CacheDeleteResult> => {
    await h.cache.start();
    const asked: { use?: RunUse } = {};
    const r = await deleteItem(
      id,
      h.cache.folders,
      h.rescue.all(),
      h.cacheLinks,
      async () => {
        asked.use = await h.engineUse();
        return inUseOf(asked.use);
      },
      h.offload.folders,
    );
    if (!r.ok) {
      return r;
    }
    // (the rescue copy's delete asks no engine: they are asked for the list)
    const items = shown(r.items, asker, asked.use ?? (await h.engineUse()));
    return { ok: true, items: await halves.with(items, (folder) => h.halfBuilt(asker, folder)) };
  };
  let startListed = false;
  r.handle('sl:cache-items', null, (e) => listFor(e.sender.id, true));
  r.handle('sl:cache-items-update', null, (e) => listFor(e.sender.id, false));
  r.handle('sl:cache-items-start', null, async (e) => {
    await h.cache.start();
    // the notice at the start: once a run, to the first window that asks
    if (startListed) {
      return [];
    }
    startListed = true;
    return listFor(e.sender.id, true);
  });
  r.handle('sl:cache-delete', null, (e, _win, id) =>
    typeof id === 'string' ? removeFor(e.sender.id, id) : { ok: false, error: 'unknown item' },
  );
  r.handle('sl:cache-drop-half-built', null, (e, _win, id) => {
    if (typeof id !== 'string') {
      return { ok: false, error: 'unknown item' };
    }
    const asker = e.sender.id;
    return dropHalfBuilt(id, {
      list: () => listFor(asker, false),
      drop: (folder) => h.dropHalfBuilt(asker, folder),
      relist: (folders) => {
        halves.forget(folders);
        return listFor(asker, false, folders);
      },
    });
  });
  r.handle('sl:cache-abort-delete', null, (e, _win, id) => {
    if (typeof id !== 'string') {
      return { ok: false, error: 'unknown item' };
    }
    const asker = e.sender.id;
    return abortAndDelete(id, {
      list: () => listFor(asker, false),
      abort: (run) =>
        h.cacheRuns.ask(
          run.window,
          (token) => {
            const c = h.contents(run.window);
            if (c === null) {
              return false;
            }
            post(c, 'sl:cache-request', {
              kind: 'abort',
              token,
              problem: run.problem,
              since: run.since,
            });
            return true;
          },
          STOP_GRACE_MS,
        ),
      remove: (item) => removeFor(asker, item),
      graceMs: STOP_GRACE_MS,
    });
  });
  // each window's runs under way: a puzzle's file kept only when the window was handed it
  r.on('sl:cache-runs', (e, _win, runs) => {
    if (!isCacheRuns(runs)) {
      return;
    }
    h.cacheRuns.tell(
      e.sender.id,
      runs.map((x) => ({
        ...x,
        path: x.path !== null && h.paths.allows(e.sender, x.path) ? x.path : null,
      })),
    );
  });
  r.on('sl:cache-aborted', (e, _win, token, outcome) => {
    if (typeof token === 'number' && isCacheAbortOutcome(outcome)) {
      h.cacheRuns.answer(e.sender.id, token, outcome);
    }
  });
  // Show Solve: only a run its window told
  r.on('sl:cache-show', (_e, _win, window, problem) => {
    if (typeof window !== 'number' || typeof problem !== 'string') {
      return;
    }
    const c = h.contents(window);
    if (c === null || h.cacheRuns.find(window, problem) === undefined) {
      return;
    }
    h.raise(window);
    post(c, 'sl:cache-request', { kind: 'show', problem });
  });

  r.on('sl:cache-link', (e, _win, link) => {
    if (!isCacheLink(link)) {
      return;
    }
    // the puzzle's file only when the window was handed it, as the rescue record's
    const path = link.path !== null && h.paths.allows(e.sender, link.path) ? link.path : null;
    void h.cache.start().then(() => h.cacheLinks.record({ ...link, path }, h.cache.folders));
  });
}
