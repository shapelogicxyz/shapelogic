// SPDX-License-Identifier: GPL-3.0-or-later
//
// The offload folder (Settings ▸ General ▸ Offload folder; decision 0050):
// a folder on another disk (a NAS, say) that the engine's sliding searches
// move their old levels to (settings.set slideOffloadFolder), the levels a
// search keeps only to trace its path back, so that the cache folder's disk
// keeps room for the levels it works on. A folder the user chooses holds a
// `ShapeLogic` folder made inside it, and in that a `sliding` folder, as the
// cache folder does; it is made and written at once, and a folder that
// cannot be written, or that is inside the cache folder (or holds it), is
// refused. Turning it off or choosing another moves nothing: a saved
// search names each of its levels where it is, so the folder used before
// is remembered (`earlier`) for the cache manager, which lists and deletes
// what it holds beside the cache folder's searches. The engine never makes
// the folder: a share that is not connected moves nothing, and a paused
// search with levels there waits for it (the solve's note says so). Free of
// Electron (the engines and the store are given), so the unit tests run it
// in a temporary directory.

import { existsSync } from 'node:fs';
import { mkdir, rm, statfs, writeFile } from 'node:fs/promises';
import { join, resolve } from 'node:path';

import type { DiskUse, OffloadChoice, OffloadFolderInfo } from '../engine/app-bridge.ts';
import { CACHE_NAME, within } from './cache-folder.ts';
import type { CacheFolders } from './cache-folder.ts';
import { errorCode, walk } from './search-folders.ts';

/** The folder in the `ShapeLogic` folder that holds the sliding searches' moved levels. */
export const OFFLOAD_SLIDE = 'sliding';

/** The engine's slideOffloadFolder for a chosen folder ('' for none). */
export const offloadSlideOf = (root: string | undefined): string =>
  root === undefined ? '' : join(root, CACHE_NAME, OFFLOAD_SLIDE);

/** What a folder's files take, and its disk's room; null when it is not there. */
export async function diskUse(dir: string): Promise<DiskUse | null> {
  if (dir === '' || !existsSync(dir)) {
    return null;
  }
  const used = (await walk([dir])).bytes;
  try {
    const s = await statfs(dir);
    return { used, free: s.bavail * s.bsize, size: s.blocks * s.bsize };
  } catch {
    return { used, free: null, size: null };
  }
}

/** Why a folder could not be written, in words for the user. */
function writeError(e: unknown): string {
  switch (errorCode(e)) {
    case 'EACCES':
    case 'EPERM':
      return 'ShapeLogic does not have permission to write there';
    case 'EROFS':
      return 'the disk is read-only';
    case 'ENOSPC':
      return 'the disk is full';
    case 'ENOTDIR':
    case 'EEXIST':
      return 'a file is in the way of the folder';
    case 'ENOENT':
      return 'the folder is no longer there';
    default:
      return e instanceof Error ? e.message : String(e);
  }
}

/** What the offload folder needs of the app. */
export interface OffloadHost {
  /** The folder the user chose, as the store keeps it; undefined for none. */
  stored(): string | undefined;
  /** The offload folders used before (their slide folders), the newest first. */
  earlier(): readonly string[];
  /** Stores the folder chosen (undefined: none) and the earlier ones. */
  store(root: string | undefined, earlier: readonly string[]): void;
  /** The cache folder's folders in use (an offload folder must not be in them). */
  cacheFolders(): CacheFolders;
  /** Gives every running engine this slideOffloadFolder. */
  apply(slide: string): Promise<void>;
}

/** The offload folder in use and its choice. */
export class OffloadFolderManager {
  private readonly host: OffloadHost;
  private root: string | undefined;

  constructor(host: OffloadHost) {
    this.host = host;
    this.root = host.stored();
  }

  /** The engine's slideOffloadFolder ('' for none). */
  get slide(): string {
    return offloadSlideOf(this.root);
  }

  /**
   * Every slide folder that may hold searches' moved levels: the one in use
   * first, then those used before (the cache manager lists them all).
   */
  get folders(): string[] {
    const now = this.slide;
    return [...(now === '' ? [] : [now]), ...this.host.earlier().filter((p) => p !== now)];
  }

  /** The folder in use for the settings, with what it holds. */
  async info(): Promise<OffloadFolderInfo> {
    const slide = this.slide;
    const present = slide !== '' && existsSync(slide);
    return {
      folder: this.root === undefined ? null : join(this.root, CACHE_NAME),
      slide,
      present,
      use: present ? await diskUse(slide) : null,
    };
  }

  /**
   * A new folder (`root`), made and written at once; undefined turns it
   * off. Nothing is moved: the folder used before stays one of `earlier`.
   */
  async choose(root: string | undefined): Promise<OffloadChoice> {
    const was = this.slide;
    if (root !== undefined) {
      const folder = join(root, CACHE_NAME);
      const slide = offloadSlideOf(root);
      const cache = this.host.cacheFolders();
      if (
        [cache.slide, cache.panex].some((c) => c !== '' && (within(slide, c) || within(c, slide)))
      ) {
        return {
          status: 'invalid',
          folder,
          error: 'it is inside the cache folder, or holds it: choose a folder on another disk',
        };
      }
      const made = !existsSync(slide);
      try {
        await mkdir(slide, { recursive: true });
        const probe = join(slide, `.write-test-${String(process.pid)}`);
        await writeFile(probe, 'ShapeLogic', { flag: 'wx' });
        await rm(probe, { force: true });
      } catch (e) {
        if (made) {
          await rm(slide, { recursive: true, force: true }).catch(() => undefined);
        }
        return { status: 'invalid', folder, error: writeError(e) };
      }
    }
    this.root = root;
    const now = this.slide;
    const earlier = [
      ...(was !== '' && resolve(was) !== resolve(now || '.') ? [was] : []),
      ...this.host.earlier().filter((p) => resolve(p) !== resolve(now || '.') && p !== was),
    ];
    this.host.store(root, earlier);
    await this.host.apply(now);
    return { status: 'done', info: await this.info() };
  }
}
