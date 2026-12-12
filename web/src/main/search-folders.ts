// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the two cache modules (cache-folder.ts: the folder in use and its
// moves; cache-files.ts: its items and the sweep) both know of the search
// folders, in one place (cleanup item 7.3): the names the engine gives a
// search's folder, which names are a solve's lock (decision 0035: never
// listed, moved, counted or swept: only the system knows which are held),
// the words of a running solve and of a delete refused, the walk of a
// folder, macOS's AppleDouble files (`._<name>`, never listed: a search's
// goes with it, one whose file is gone is deleted at a start), and a
// system error's code (export-file.ts's too). Free of Electron.

import { lstat, open, readdir } from 'node:fs/promises';
import { basename, join } from 'node:path';

/**
 * The first bytes of an AppleDouble file: macOS keeps a file's extended
 * attributes (`com.apple.provenance` on every file an app writes) in a
 * `._<name>` file beside it on a drive that cannot hold them (FAT, exFAT,
 * NFS, SMB). On such a drive the system moves and deletes it with its
 * file; copied to the internal drive (a cache folder moved back, a search
 * copied in) it is an ordinary file nothing reads.
 */
const APPLE_DOUBLE_MAGIC = [0x00, 0x05, 0x16, 0x07] as const;

/** Whether a name could be an AppleDouble file's: `._` and the name of the file it belongs to. */
export const isAppleDoubleName = (name: string): boolean =>
  name.startsWith('._') && name.length > 2;

/**
 * Whether the file at this path is macOS's AppleDouble file: its name
 * (`isAppleDoubleName`) and its first bytes, so that a file of another
 * program so named is never taken for one.
 */
export async function isAppleDouble(path: string): Promise<boolean> {
  if (!isAppleDoubleName(basename(path))) {
    return false;
  }
  try {
    const s = await lstat(path);
    if (!s.isFile() || s.size < APPLE_DOUBLE_MAGIC.length) {
      return false;
    }
    const f = await open(path, 'r');
    try {
      const b = Buffer.alloc(APPLE_DOUBLE_MAGIC.length);
      const { bytesRead } = await f.read(b, 0, b.length, 0);
      return bytesRead === b.length && APPLE_DOUBLE_MAGIC.every((v, i) => b[i] === v);
    } finally {
      await f.close();
    }
  } catch {
    return false;
  }
}

/** The names the engine gives a search's folder, by kind: `slide-<key>` and `<key>`. */
export const SEARCH_NAME: Readonly<Record<'sliding' | 'stacking', RegExp>> = {
  sliding: /^slide-[0-9a-f]{16}$/,
  stacking: /^[0-9a-f]{16}$/,
};

/**
 * Whether a name in a search folder is a lock file. Every `*.lock`, not
 * only the names the engine gives a solve's lock (`solve-<key>.lock`,
 * `<key>.lock`): a lock of another version, or of the command line, is
 * never removed by the app.
 */
export function isLockFile(name: string): boolean {
  return name.endsWith('.lock');
}

/** The words of a running solve (a search's files are not changed while one runs). */
export const SOLVING =
  'A solve is running in a ShapeLogic window. Pause or stop it first: its search writes to the cache folder.';

/** The words of a delete refused because a running solve uses the item (cache-files.ts). */
export const IN_USE =
  'A solve running in a ShapeLogic window uses it now: its search writes these files. Pause that solve first, or delete its line marked Solving now with Abort and Delete…, which aborts it.';

/**
 * The words of a delete refused because the item is the saved search a
 * running solve was carried on from by a switch (Kept, or Deleted soon):
 * that solve's Abort goes back to it, and its new search deletes it by
 * itself once it has made its first moves (docs/ARCHITECTURE.md, the
 * switch rules), so it is never deleted under the run.
 */
export const KEPT_IN_USE =
  'The solve carried on from this search is running: its Abort goes back to this search, and its new search deletes it by itself once it has made its first moves. Pause or abort that solve first, then delete it here.';

/** The words of a delete refused while the engine of a window that closed is still ending. */
export const CLOSING =
  'A window that closed is still pausing its solves, which write to the cache folder. Try again in a moment.';

/** The words of a delete refused because an engine did not say what its solves use. */
export const UNANSWERED =
  'A ShapeLogic window did not say which files its running solves use, so nothing of a search is deleted now. Try again in a moment.';

/**
 * What a search's folder is renamed to before it is deleted: a name no
 * search takes up (the engine finds a sliding problem's saved searches by
 * any folder whose name begins `slide-`, a stacking one by its key alone),
 * so a solve started meanwhile never reads a half-deleted search. A
 * deletion cut short leaves the folder so named (cache-files.ts lists it,
 * and the start's sweep finishes it). `token` makes the name new.
 */
export const deletingName = (name: string, token: string): string => `deleting-${name}-${token}`;

/** A name `deletingName` gave: the folder's own name and the deletion's token, or null for another name. */
export function deletingOf(name: string): { name: string; token: string } | null {
  const m = /^deleting-(.+)-([0-9a-f]{8})$/.exec(name);
  return m?.[1] === undefined || m[2] === undefined ? null : { name: m[1], token: m[2] };
}

/** What walking a file or folder found. */
export interface Walked {
  /** Every file under it (its own path for a file), in name order. */
  files: string[];
  bytes: number;
  /** The oldest creation time under it (ms; the change time where the system has none). */
  created: number;
  /** The newest change under it (ms). */
  modified: number;
}

const createdOf = (s: { birthtimeMs: number; mtimeMs: number }): number =>
  s.birthtimeMs > 0 ? s.birthtimeMs : s.mtimeMs;

async function walkInto(path: string, into: Walked): Promise<void> {
  let s;
  try {
    s = await lstat(path);
  } catch {
    return;
  }
  into.created = Math.min(into.created, createdOf(s));
  into.modified = Math.max(into.modified, s.mtimeMs);
  if (!s.isDirectory()) {
    into.files.push(path);
    into.bytes += s.size;
    return;
  }
  for (const name of (await readdir(path).catch(() => [])).sort()) {
    await walkInto(join(path, name), into);
  }
}

/**
 * Every file under these paths (links not followed, a path not there
 * skipped), their bytes and times; `created` is `modified` when nothing
 * was found.
 */
export async function walk(paths: readonly string[]): Promise<Walked> {
  const w: Walked = { files: [], bytes: 0, created: Infinity, modified: 0 };
  for (const p of paths) {
    await walkInto(p, w);
  }
  if (!Number.isFinite(w.created)) {
    w.created = w.modified;
  }
  return w;
}

/**
 * The walks of several paths as one, in their order (what `walk` of them
 * all finds): the files one after the other, the bytes summed, the oldest
 * creation and the newest change of those where something was found.
 */
export function joinWalks(walks: readonly Walked[]): Walked {
  const w: Walked = { files: [], bytes: 0, created: Infinity, modified: 0 };
  for (const one of walks) {
    w.files.push(...one.files);
    w.bytes += one.bytes;
    if (one.files.length > 0 || one.modified > 0) {
      w.created = Math.min(w.created, one.created);
      w.modified = Math.max(w.modified, one.modified);
    }
  }
  if (!Number.isFinite(w.created)) {
    w.created = w.modified;
  }
  return w;
}

/** A system error's code (`ENOENT`, `EACCES`, …), or '' when it has none. */
export function errorCode(e: unknown): string {
  return typeof e === 'object' && e !== null && 'code' in e ? String(e.code) : '';
}
