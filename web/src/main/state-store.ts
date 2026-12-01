// SPDX-License-Identifier: GPL-3.0-or-later
//
// The main process's store (stage 6): the renderer's settings and layouts,
// the recent files, the window's bounds, the folder a file dialog gave
// last, the release the update check is told to skip and the cache folder
// the user chose (cache-folder.ts), kept in one JSON file in the
// app's data directory (`state.json`). Read once when the app starts (a
// file that is missing or not JSON is an empty store); written a moment
// after a change, whole, through replace-file.ts (a temporary file of its
// own, synced and renamed over the old one), so a crash mid-write leaves
// the old file; synchronously, as the last write is made while the app
// quits. A write that fails is told to `onError` (the app log). Free of
// Electron (the directory is given), so the unit tests run it in a
// temporary directory.

import { mkdirSync, readFileSync } from 'node:fs';
import { join } from 'node:path';

import { replaceFileSync } from './replace-file.ts';

/** How many recent files are kept. */
export const RECENT_MAX = 10;

/** The most earlier offload folders kept (the cache manager lists what they hold). */
export const OFFLOAD_EARLIER_MAX = 20;

/** The window's place on the screen. */
export interface Bounds {
  x: number;
  y: number;
  width: number;
  height: number;
}

interface Data {
  prefs?: Record<string, unknown>;
  layout?: Record<string, unknown>;
  recent?: string[];
  bounds?: Bounds;
  lastDir?: string;
  /** The update check (updates.ts): the release Skip This Version named. */
  updates?: { skip?: string };
  /** The folder the cache folder was made in (cache-folder.ts); none for the defaults. */
  cacheRoot?: string;
  /** The folder the offload folder was made in (offload-folder.ts); none for no offload folder. */
  offloadRoot?: string;
  /** Offload folders used before, which may still hold saved searches' levels (the cache manager lists them). */
  offloadEarlier?: string[];
}

const isRecord = (v: unknown): v is Record<string, unknown> =>
  typeof v === 'object' && v !== null && !Array.isArray(v);

function isBounds(v: unknown): v is Bounds {
  return (
    isRecord(v) &&
    ['x', 'y', 'width', 'height'].every((k) => typeof v[k] === 'number' && Number.isFinite(v[k]))
  );
}

/** Reads what a file held, keeping only what is well formed. */
function parse(text: string): Data {
  let v: unknown;
  try {
    v = JSON.parse(text);
  } catch {
    return {};
  }
  if (!isRecord(v)) {
    return {};
  }
  const d: Data = {};
  if (isRecord(v.prefs)) {
    d.prefs = v.prefs;
  }
  if (isRecord(v.layout)) {
    d.layout = v.layout;
  }
  if (Array.isArray(v.recent)) {
    d.recent = v.recent
      .filter((p): p is string => typeof p === 'string' && p !== '')
      .slice(0, RECENT_MAX);
  }
  if (isBounds(v.bounds)) {
    d.bounds = v.bounds;
  }
  if (typeof v.lastDir === 'string' && v.lastDir !== '') {
    d.lastDir = v.lastDir;
  }
  if (isRecord(v.updates) && typeof v.updates.skip === 'string' && v.updates.skip !== '') {
    d.updates = { skip: v.updates.skip };
  }
  if (typeof v.cacheRoot === 'string' && v.cacheRoot !== '') {
    d.cacheRoot = v.cacheRoot;
  }
  if (typeof v.offloadRoot === 'string' && v.offloadRoot !== '') {
    d.offloadRoot = v.offloadRoot;
  }
  if (Array.isArray(v.offloadEarlier)) {
    d.offloadEarlier = v.offloadEarlier
      .filter((p): p is string => typeof p === 'string' && p !== '')
      .slice(0, OFFLOAD_EARLIER_MAX);
  }
  return d;
}

/** How a store writes. */
export interface StateStoreOptions {
  /** The wait before a change is written (default 300 ms). */
  delayMs?: number;
  /** Hears why a write failed (default the console). */
  onError?: (message: string) => void;
}

export class StateStore {
  readonly file: string;
  private readonly dir: string;
  private data: Data;
  private timer: ReturnType<typeof setTimeout> | null = null;
  private readonly delayMs: number;
  private readonly onError: (message: string) => void;
  private readonly listeners = new Set<() => void>();

  /** The store of a directory. */
  constructor(dir: string, options: StateStoreOptions = {}) {
    this.dir = dir;
    this.file = join(dir, 'state.json');
    this.delayMs = options.delayMs ?? 300;
    this.onError =
      options.onError ??
      ((message) => {
        console.error(message);
      });
    let text = '';
    try {
      text = readFileSync(this.file, 'utf8');
    } catch {
      // no store yet
    }
    this.data = parse(text);
  }

  get prefs(): Record<string, unknown> | undefined {
    return this.data.prefs;
  }

  get layout(): Record<string, unknown> | undefined {
    return this.data.layout;
  }

  get bounds(): Bounds | undefined {
    return this.data.bounds;
  }

  /** The folder a file dialog gave last (ipc/register.ts's startDir starts the next dialog there). */
  get lastDir(): string | undefined {
    return this.data.lastDir;
  }

  /** The release the update check at startup does not show (Skip This Version). */
  get skipVersion(): string | undefined {
    return this.data.updates?.skip;
  }

  setSkipVersion(version: string): void {
    if (version !== this.data.updates?.skip) {
      this.data.updates = { skip: version };
      this.schedule();
    }
  }

  /** The folder the user made the cache folder in; undefined for the defaults. */
  get cacheRoot(): string | undefined {
    return this.data.cacheRoot;
  }

  setCacheRoot(root: string | undefined): void {
    if (root !== this.data.cacheRoot) {
      if (root === undefined) {
        delete this.data.cacheRoot;
      } else {
        this.data.cacheRoot = root;
      }
      this.schedule();
    }
  }

  /** The folder the user made the offload folder in; undefined for none. */
  get offloadRoot(): string | undefined {
    return this.data.offloadRoot;
  }

  /** The offload folders used before (their `ShapeLogic` folders' slide folders), the newest first. */
  get offloadEarlier(): readonly string[] {
    return this.data.offloadEarlier ?? [];
  }

  setOffload(root: string | undefined, earlier: readonly string[]): void {
    if (root === undefined) {
      delete this.data.offloadRoot;
    } else {
      this.data.offloadRoot = root;
    }
    this.data.offloadEarlier = earlier.slice(0, OFFLOAD_EARLIER_MAX);
    this.schedule();
  }

  /** The recent files, the newest first. */
  get recent(): readonly string[] {
    return this.data.recent ?? [];
  }

  /** Listens to changes of the recent files (the menu shows them). */
  onRecent(listener: () => void): () => void {
    this.listeners.add(listener);
    return () => {
      this.listeners.delete(listener);
    };
  }

  /** Stores the renderer's settings or layouts. */
  set(key: 'prefs' | 'layout', value: Record<string, unknown>): void {
    this.data[key] = value;
    this.schedule();
  }

  setBounds(bounds: Bounds): void {
    this.data.bounds = bounds;
    this.schedule();
  }

  setLastDir(dir: string): void {
    if (dir !== this.data.lastDir) {
      this.data.lastDir = dir;
      this.schedule();
    }
  }

  /** A file opened or saved goes first in the recent files. */
  addRecent(path: string): void {
    const list = [path, ...this.recent.filter((p) => p !== path)].slice(0, RECENT_MAX);
    this.setRecent(list);
  }

  removeRecent(path: string): void {
    if (this.recent.includes(path)) {
      this.setRecent(this.recent.filter((p) => p !== path));
    }
  }

  clearRecent(): void {
    this.setRecent([]);
  }

  /** Writes now what is waiting (the app quits). */
  flush(): void {
    if (this.timer !== null) {
      clearTimeout(this.timer);
      this.timer = null;
      this.write();
    }
  }

  private setRecent(list: string[]): void {
    this.data.recent = list;
    this.schedule();
    for (const l of [...this.listeners]) {
      l();
    }
  }

  private schedule(): void {
    if (this.timer !== null) {
      return;
    }
    this.timer = setTimeout(() => {
      this.timer = null;
      this.write();
    }, this.delayMs);
  }

  private write(): void {
    try {
      mkdirSync(this.dir, { recursive: true });
      replaceFileSync(this.file, JSON.stringify(this.data, null, 1));
    } catch (e) {
      this.onError(`could not store the settings in ${this.file}: ${String(e)}`);
    }
  }
}
