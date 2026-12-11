// SPDX-License-Identifier: GPL-3.0-or-later
//
// The save backups (FILE-REPAIRS-AND-BACKUPS-PLAN, items 4 and 6): each
// write of a puzzle file (File ▸ Save and Save As, the cleanup save on
// open, a Save after Restore) leaves a copy of the bytes written in the
// app's data folder, beside the rescue copies and cache-links.json, with a
// record of when, why and what changed at that save, for 90 days; View ▸
// Manage Save Files lists them, opens one and deletes them. The rescue
// copies are not backups, and the cache folder is not used (it can be
// moved and cleared, and holds searches, not files).
//
// `save-backups/<16 hex>/` for each file, named by a SHA-256 of its path as
// the system names the file (path-owners.ts's pathKey: one folder for every
// spelling of it), holds `file.json` (its path and name, as last backed up)
// and for each backup `<UTC time>-<n>.xmpuzzle`, the bytes as the engine
// wrote them (gzip), and `<UTC time>-<n>.json`, its record (app-bridge.ts's
// BackupRecord, JSON a person can read). The time is to the second
// (`20261210T153012Z`); n counts that second's backups from 1.
//
// Around each write the renderer asks (ipc/backups.ts checks first that the
// window may save to the path): before it, the file as it is now is kept as
// a `before` backup when its bytes differ from the newest backup of its
// path (the first write over a BurrTools file, over one changed outside
// the app, over one never backed up: its original is kept); after it, the
// file read back as written is kept with the reason and what changed,
// unless its bytes are the newest backup's (a save that wrote the same
// again makes none; compared with the newest backup's own bytes, never its
// record's digest alone, so a backup changed since cannot stand for a state
// it no longer holds). The bytes are read from the disk here: nothing the
// renderer sends becomes a backup's bytes. They are written first and the
// record after, each replacing whole (replace-file.ts), so a crash between
// leaves a backup without its record: it lists with its file's time, and is
// swept by it.
//
// At each start the backups kept 90 days or more are deleted (by the time in
// their record, or their file's when the record cannot be read), with what
// this store's own writes left unfinished that long (their temporary files),
// and the folders left with no backup; anything else in `save-backups/` (a
// name that is not a backup's, a folder that is not 16 hex digits) is left
// alone, and only plain files are deleted. A backup is deleted by its id
// (`<folder>/<time>-<n>`), checked against those names before a path is
// made of it, so no id reaches outside the folder. A file in the folder is
// never a document's own file: a call that would write into the folder (a
// save, a rescue copy, a paused solve's export, a document opened to stand
// for a file there, or opened by its own path there without `as`) is
// refused before the engine sees it (`writeRefusal`); such a file opened as
// a file (File ▸ Open, the system, a drop, Open Recent, the command line)
// opens as an untitled copy (`copyOf`, the name and time of that copy), and
// is never backed up itself. A file whose newest backup's bytes are what
// is on the disk now is `current`: the list marks that backup as the
// current version. The operations run one after another. Free of
// Electron (the folder is given), so the unit tests run it in a temporary
// directory.

import { createHash } from 'node:crypto';
import { readFileSync } from 'node:fs';
import { lstat, mkdir, readdir, readFile, rm, rmdir } from 'node:fs/promises';
import { basename, dirname, join, sep } from 'node:path';

import { backupRecordOf } from '../engine/app-bridge.ts';
import type {
  BackupAt,
  BackupChanges,
  BackupCopy,
  BackupEntry,
  BackupFile,
  BackupReason,
  BackupRecord,
  SaveReason,
} from '../engine/app-bridge.ts';
import { pathKey } from './path-owners.ts';
import { replaceFile } from './replace-file.ts';

/** The folder of the backups, in the app's data folder. */
export const BACKUPS_FOLDER = 'save-backups';

/** How long a backup is kept: a start deletes those 90 days old or more. */
export const BACKUP_MAX_AGE = 90 * 24 * 60 * 60 * 1000;

/** A file's folder: 16 hex digits of its path's SHA-256. */
const FOLDER = /^[0-9a-f]{16}$/;
/** A backup's file or record: `<UTC time>-<n>` and its ending. */
const BACKUP_NAME = /^(\d{8}T\d{6}Z)-([1-9]\d{0,5})\.(xmpuzzle|json)$/;
/** A backup's id: its file's folder and its name without the ending. */
const BACKUP_ID = /^([0-9a-f]{16})\/(\d{8}T\d{6}Z-[1-9]\d{0,5})$/;
/** A file's folder's record of the file. */
const FILE_RECORD = 'file.json';
/** replace-file.ts's temporary file of a write to `<base>`. */
const TEMP = /^(.+)\.\d+\.[0-9a-f]{12}\.tmp$/;

/** What a `before` backup records of what changed: nothing (it is the file as it was). */
const NO_CHANGES: BackupChanges = { entries: null, more: 0, origin: null, repairs: [] };

const sha = (data: Uint8Array | string): string => createHash('sha256').update(data).digest('hex');

/** The UTC time to the second as a backup's name has it: `20261210T153012Z`. */
export function stampOf(time: number): string {
  // 2026-12-10T15:30:12.345Z
  const iso = new Date(time).toISOString();
  return `${iso.slice(0, 19).replace(/[-:]/g, '')}Z`;
}

/** The time a backup's name says (stampOf's text read back), or null when it is not one. */
function timeOfStamp(stamp: string): number | null {
  const m = /^(\d{4})(\d\d)(\d\d)T(\d\d)(\d\d)(\d\d)Z$/.exec(stamp);
  if (m === null) {
    return null;
  }
  const [, y, mo, d, h, mi, se] = m.map(Number);
  const t = Date.UTC(y ?? 0, (mo ?? 1) - 1, d ?? 1, h ?? 0, mi ?? 0, se ?? 0);
  return Number.isFinite(t) ? t : null;
}

/** A small JSON file read at once (the main process's own, in the backups' folder), or undefined. */
function jsonAtSync(path: string): unknown {
  try {
    return JSON.parse(readFileSync(path, 'utf8'));
  } catch {
    return undefined;
  }
}

/** A backup's name without its ending, as its time and count (for the order). */
interface Stem {
  stem: string;
  stamp: string;
  n: number;
}

/** A file's backups in the order they were made: by their names' time, then count. */
const byStem = (a: Stem, b: Stem): number =>
  a.stamp === b.stamp ? a.n - b.n : a.stamp < b.stamp ? -1 : 1;

/** A folder's backups by name: which of their two files are there (plain files only). */
function stemsOf(
  files: readonly string[],
): Map<string, Stem & { bytes: boolean; record: boolean }> {
  const out = new Map<string, Stem & { bytes: boolean; record: boolean }>();
  for (const name of files) {
    const m = BACKUP_NAME.exec(name);
    if (m === null) {
      continue;
    }
    const [, stamp = '', n = '', ext] = m;
    const stem = `${stamp}-${n}`;
    const s = out.get(stem) ?? { stem, stamp, n: Number(n), bytes: false, record: false };
    if (ext === 'xmpuzzle') {
      s.bytes = true;
    } else {
      s.record = true;
    }
    out.set(stem, s);
  }
  return out;
}

/** Whether a name is a temporary file of this store's own writes (a backup's, or the file record's). */
function isOwnTemp(name: string): boolean {
  const base = TEMP.exec(name)?.[1];
  return base !== undefined && (BACKUP_NAME.test(base) || base === FILE_RECORD);
}

/** The plain files of a folder, by name (none when it is not there or not a folder). */
async function filesIn(dir: string): Promise<string[]> {
  try {
    return (await readdir(dir, { withFileTypes: true }))
      .filter((e) => e.isFile())
      .map((e) => e.name);
  } catch {
    return [];
  }
}

/** A plain file's size and last change, or null when it is not one. */
async function fileStat(path: string): Promise<{ size: number; modified: number } | null> {
  try {
    const s = await lstat(path);
    return s.isFile() ? { size: s.size, modified: s.mtimeMs } : null;
  } catch {
    return null;
  }
}

/** A backup's record, or null when it is not there or cannot be read. */
async function recordAt(path: string): Promise<BackupRecord | null> {
  try {
    return backupRecordOf(JSON.parse(await readFile(path, 'utf8')));
  } catch {
    return null;
  }
}

/** A file's folder's record of the file, or null when it cannot be read. */
async function fileRecordAt(dir: string): Promise<{ path: string; name: string } | null> {
  try {
    const v: unknown = JSON.parse(await readFile(join(dir, FILE_RECORD), 'utf8'));
    const r = v as { path?: unknown; name?: unknown } | null;
    return typeof r?.path === 'string' && r.path !== '' && typeof r.name === 'string'
      ? { path: r.path, name: r.name }
      : null;
  } catch {
    return null;
  }
}

/** A file's bytes, or null when there is no file at the path. */
async function bytesIfThere(path: string): Promise<Uint8Array | null> {
  try {
    return new Uint8Array(await readFile(path));
  } catch (e) {
    const code = (e as { code?: unknown }).code;
    if (code === 'ENOENT' || code === 'ENOTDIR') {
      return null;
    }
    throw e;
  }
}

/** Whether two files hold the same bytes (false when either cannot be read). */
async function sameBytes(a: string, b: string): Promise<boolean> {
  const [x, y] = await Promise.all([bytesIfThere(a), bytesIfThere(b)]).catch(() => [null, null]);
  return x !== null && y !== null && Buffer.from(x).equals(y);
}

/** The first line of what changed at a backup's save, and how many lines there are. */
function changedLines(r: BackupRecord): { first: string | null; lines: number } {
  const entry = r.entries?.[0];
  const first =
    r.repairs[0]?.text ?? (entry === undefined ? null : `${entry.subject}: ${entry.text}`);
  return { first, lines: r.repairs.length + (r.entries?.length ?? 0) + r.more };
}

/**
 * The calls that write a file, and the parameter naming it (document.open's
 * `as` and document.openBytes' `path` are the file a save then writes; a
 * document.open without `as` stands for the file it opens, `path`).
 */
const WRITES: Readonly<Record<string, string>> = {
  'document.save': 'path',
  'document.saveRescue': 'path',
  'solve.exportPaused': 'path',
  'document.open': 'as',
  'document.openBytes': 'path',
};

/** The save backups in the app's data folder. */
export class SaveBackups {
  /** `save-backups/` in the data folder. */
  readonly root: string;
  private readonly version: string;
  private readonly keyOf: (path: string) => string;
  /** The operations, one after the other. */
  private chain: Promise<unknown> = Promise.resolve();

  /** `version`: the app's, written in each record. */
  constructor(dataDir: string, version: string, keyOf: (path: string) => string = pathKey) {
    this.root = join(dataDir, BACKUPS_FOLDER);
    this.version = version;
    this.keyOf = keyOf;
  }

  /** The folder of a file's backups: 16 hex digits of the SHA-256 of its path as the system names it. */
  folderOf(path: string): string {
    return sha(this.keyOf(path)).slice(0, 16);
  }

  /**
   * Before a write of the puzzle file at `path`: the file as it is now kept
   * as a `before` backup, unless its bytes are the newest backup's of that
   * path or there is no file. The backup's id, or null when none was made;
   * rejects when the file could not be read or the backup written.
   */
  keepBefore(path: string, now: number = Date.now()): Promise<string | null> {
    if (this.holds(path)) {
      return Promise.reject(this.ownFileError(path));
    }
    return this.then(async () => {
      const bytes = await bytesIfThere(path);
      return bytes === null ? null : this.keepBytes(path, bytes, 'before', NO_CHANGES, now);
    });
  }

  /**
   * After a write of the puzzle file at `path`: the file read back and kept
   * with why and what changed, unless its bytes are the newest backup's.
   * The backup's id, or null when none was made; rejects when the file
   * could not be read (it is not there) or the backup written.
   */
  keep(
    path: string,
    reason: SaveReason,
    changes: BackupChanges,
    now: number = Date.now(),
  ): Promise<string | null> {
    if (this.holds(path)) {
      return Promise.reject(this.ownFileError(path));
    }
    return this.then(async () => {
      const bytes = new Uint8Array(await readFile(path));
      return this.keepBytes(path, bytes, reason, changes, now);
    });
  }

  /** Every file's backups, the file saved last first, each file's newest first. */
  list(): Promise<BackupFile[]> {
    return this.then(() => this.listNow());
  }

  /** One backup by its id: its file, the file it is of, its record; null when it is not there. */
  read(id: string): Promise<BackupCopy | null> {
    const m = BACKUP_ID.exec(id);
    if (m === null) {
      return Promise.resolve(null);
    }
    const [, folder = '', stem = ''] = m;
    return this.then(async () => {
      const dir = join(this.root, folder);
      const file = join(dir, `${stem}.xmpuzzle`);
      if ((await fileStat(file)) === null) {
        return null;
      }
      const info = await fileRecordAt(dir);
      return {
        file,
        path: info?.path ?? null,
        name: info?.name ?? '',
        record: await recordAt(join(dir, `${stem}.json`)),
      };
    });
  }

  /** Deletes one backup (its file and record); false when it is not there. */
  remove(id: string): Promise<boolean> {
    const m = BACKUP_ID.exec(id);
    if (m === null) {
      return Promise.resolve(false);
    }
    const [, folder = '', stem = ''] = m;
    return this.then(async () => {
      const dir = join(this.root, folder);
      const files = await filesIn(dir);
      const names = [`${stem}.xmpuzzle`, `${stem}.json`].filter((n) => files.includes(n));
      if (names.length === 0) {
        return false;
      }
      for (const n of names) {
        await rm(join(dir, n), { force: true });
      }
      await this.tidy(dir);
      return true;
    });
  }

  /** Deletes every backup of a file (its folder's id), with its record of the file; false when there is none. */
  removeFile(folder: string): Promise<boolean> {
    if (!FOLDER.test(folder)) {
      return Promise.resolve(false);
    }
    return this.then(async () => {
      const dir = join(this.root, folder);
      const files = await filesIn(dir);
      if (!files.some((n) => BACKUP_NAME.test(n))) {
        return false;
      }
      for (const n of files) {
        if (BACKUP_NAME.test(n) || n === FILE_RECORD || isOwnTemp(n)) {
          await rm(join(dir, n), { force: true });
        }
      }
      // (what is not this store's stays, and keeps the folder)
      await rmdir(dir).catch(() => undefined);
      return true;
    });
  }

  /**
   * Deletes the backups kept `maxAge` or longer ago (by their record's
   * time, or their file's when the record cannot be read), this store's
   * temporary files that old, and the folders left with no backup. Run at
   * the start; what cannot be deleted is left for the next start.
   */
  sweep(now: number = Date.now(), maxAge: number = BACKUP_MAX_AGE): Promise<void> {
    return this.then(async () => {
      let folders: string[];
      try {
        folders = (await readdir(this.root, { withFileTypes: true }))
          .filter((e) => e.isDirectory() && FOLDER.test(e.name))
          .map((e) => e.name);
      } catch {
        return;
      }
      for (const folder of folders) {
        await this.sweepFolder(join(this.root, folder), now, maxAge).catch(() => undefined);
      }
    });
  }

  /**
   * Why a call to a window's engine may not go (it would write a file in the
   * backups' folder, or stand for one there), or null.
   */
  writeRefusal(method: string, params: unknown): string | null {
    const k = WRITES[method];
    if (k === undefined || typeof params !== 'object' || params === null) {
      return null;
    }
    const given = params as Record<string, unknown>;
    if (method === 'document.open' && given.as === undefined) {
      // opened by its own path: a Save would write it
      const opened = given.path;
      return typeof opened === 'string' && this.holds(opened)
        ? `${basename(opened)} is a save backup: it opens only as a copy, never as its own file`
        : null;
    }
    const p = given[k];
    if (typeof p !== 'string' || !this.holds(p)) {
      return null;
    }
    return `${basename(p)} is a save backup: it is never written over (save the puzzle to its own file)`;
  }

  /**
   * A path in the backups' folder opened as a file (File ▸ Open, the
   * system, a drop, Open Recent, the command line), which opens as an
   * untitled copy, as Open as Copy's: the name of the file it is a backup
   * of ('' when not known) and the backup's time (its record's, else its
   * name's; null when neither says), for the copy's name. Null for a path
   * outside the folder. Read at once: the menus' commands are sent so.
   */
  copyOf(path: string): BackupAt | null {
    if (!this.holds(path)) {
      return null;
    }
    const dir = dirname(path);
    const file = jsonAtSync(join(dir, FILE_RECORD)) as { name?: unknown } | null | undefined;
    const m = BACKUP_NAME.exec(basename(path));
    let time: number | null = null;
    if (m !== null) {
      const [, stamp = '', n = ''] = m;
      time =
        backupRecordOf(jsonAtSync(join(dir, `${stamp}-${n}.json`)))?.time ?? timeOfStamp(stamp);
    }
    return { name: typeof file?.name === 'string' ? file.name : '', time };
  }

  /** Whether a path is in the backups' folder. */
  holds(path: string): boolean {
    const root = this.keyOf(this.root);
    const key = this.keyOf(path);
    return key === root || key.startsWith(root.endsWith(sep) ? root : root + sep);
  }

  /** A save backup's path given as a file a backup is kept of: never (it is no document's own file). */
  private ownFileError(path: string): Error {
    return new Error(`${basename(path)} is a save backup: no backup is kept of a backup`);
  }

  private async keepBytes(
    path: string,
    bytes: Uint8Array,
    reason: BackupReason,
    changes: BackupChanges,
    now: number,
  ): Promise<string | null> {
    const folder = this.folderOf(path);
    const dir = join(this.root, folder);
    const digest = sha(bytes);
    const files = await filesIn(dir);
    if ((await this.newestDigest(dir, files)) === digest) {
      return null;
    }
    await mkdir(dir, { recursive: true });
    const info = await fileRecordAt(dir);
    if (info?.path !== path) {
      await replaceFile(join(dir, FILE_RECORD), JSON.stringify({ path, name: basename(path) }));
    }
    const stamp = stampOf(now);
    const used = [...stemsOf(files).values()].filter((s) => s.stamp === stamp).map((s) => s.n);
    const stem = `${stamp}-${String(Math.max(0, ...used) + 1)}`;
    const record: BackupRecord = {
      time: now,
      reason,
      version: this.version,
      size: bytes.length,
      sha256: digest,
      ...changes,
    };
    // the bytes first: a record names a whole file
    await replaceFile(join(dir, `${stem}.xmpuzzle`), bytes);
    await replaceFile(join(dir, `${stem}.json`), JSON.stringify(record, null, 2));
    return `${folder}/${stem}`;
  }

  /**
   * The SHA-256 of a file's newest backup, of the bytes it holds now (never
   * its record's digest alone: a backup changed since its record was written
   * would make a later state of the file be taken for kept, and skipped), or
   * null when it has none or it cannot be read.
   */
  private async newestDigest(dir: string, files: readonly string[]): Promise<string | null> {
    const newest = [...stemsOf(files).values()]
      .filter((s) => s.bytes)
      .sort(byStem)
      .at(-1);
    if (newest === undefined) {
      return null;
    }
    const bytes = await bytesIfThere(join(dir, `${newest.stem}.xmpuzzle`)).catch(() => null);
    return bytes === null ? null : sha(bytes);
  }

  private async listNow(): Promise<BackupFile[]> {
    let folders: string[];
    try {
      folders = (await readdir(this.root, { withFileTypes: true }))
        .filter((e) => e.isDirectory() && FOLDER.test(e.name))
        .map((e) => e.name);
    } catch {
      return [];
    }
    const out: BackupFile[] = [];
    for (const folder of folders) {
      const f = await this.fileAt(folder);
      if (f !== null) {
        out.push(f);
      }
    }
    return out.sort((a, b) => (b.backups[0]?.time ?? 0) - (a.backups[0]?.time ?? 0));
  }

  /** A file's backups, newest first; null when its folder holds none. */
  private async fileAt(folder: string): Promise<BackupFile | null> {
    const dir = join(this.root, folder);
    const stems = [...stemsOf(await filesIn(dir)).values()]
      .filter((s) => s.bytes)
      .sort(byStem)
      .reverse();
    const backups: BackupEntry[] = [];
    for (const s of stems) {
      const st = await fileStat(join(dir, `${s.stem}.xmpuzzle`));
      if (st === null) {
        continue;
      }
      const record = s.record ? await recordAt(join(dir, `${s.stem}.json`)) : null;
      backups.push({
        id: `${folder}/${s.stem}`,
        time: record?.time ?? st.modified,
        reason: record?.reason ?? null,
        version: record?.version ?? null,
        size: st.size,
        ...(record === null ? { first: null, lines: 0 } : changedLines(record)),
      });
    }
    if (backups.length === 0) {
      return null;
    }
    const info = await fileRecordAt(dir);
    const disk = info === null ? null : await fileStat(info.path);
    const newest = backups[0];
    // the sizes first, so a file changed since is told without reading it
    const current =
      info !== null &&
      disk?.size === newest?.size &&
      (await sameBytes(info.path, join(this.root, `${newest?.id ?? ''}.xmpuzzle`)));
    return {
      id: folder,
      path: info?.path ?? null,
      name: info?.name ?? '',
      present: disk !== null,
      current,
      bytes: backups.reduce((sum, b) => sum + b.size, 0),
      backups,
    };
  }

  private async sweepFolder(dir: string, now: number, maxAge: number): Promise<void> {
    const files = await filesIn(dir);
    for (const s of stemsOf(files).values()) {
      const bytes = join(dir, `${s.stem}.xmpuzzle`);
      const record = join(dir, `${s.stem}.json`);
      const kept = s.record ? await recordAt(record) : null;
      // the record's time; else the file's (the bytes', or the record's alone)
      const time = kept?.time ?? (await fileStat(s.bytes ? bytes : record))?.modified;
      if (time !== undefined && now - time >= maxAge) {
        await rm(bytes, { force: true });
        await rm(record, { force: true });
      }
    }
    for (const n of files.filter(isOwnTemp)) {
      const st = await fileStat(join(dir, n));
      if (st !== null && now - st.modified >= maxAge) {
        await rm(join(dir, n), { force: true });
      }
    }
    await this.tidy(dir);
  }

  /** A file's folder that holds nothing but its record of the file: removed, record and all. */
  private async tidy(dir: string): Promise<void> {
    let names: string[];
    try {
      names = await readdir(dir);
    } catch {
      return;
    }
    if (names.some((n) => n !== FILE_RECORD)) {
      return;
    }
    await rm(join(dir, FILE_RECORD), { force: true });
    await rmdir(dir).catch(() => undefined);
  }

  /** Runs `step` after the operations before it; a failure is its own caller's. */
  private then<T>(step: () => Promise<T>): Promise<T> {
    const p = this.chain.then(step);
    this.chain = p.catch(() => undefined);
    return p;
  }
}
