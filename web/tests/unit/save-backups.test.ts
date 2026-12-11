// SPDX-License-Identifier: GPL-3.0-or-later
//
// The save backups (src/main/save-backups.ts, FILE-REPAIRS-AND-BACKUPS-PLAN
// stage E) in a temporary directory: a save's backup with its record and
// the file's; the `before` copy of a file changed outside (or never backed
// up), and none when its bytes are the newest backup's; a write of the same
// bytes again makes none; the list, a backup read, deleted, a file's
// deleted; the start's sweep at 90 days (89 kept), a broken record listed
// and swept by its file's time, and what is not a backup left alone; no id
// reaching outside the folder, and no call writing into it, a backup never a
// document's own file (opened by its path it is refused, and named for its
// untitled copy) nor backed up itself; the same-bytes rule reading the
// newest backup's bytes, not trusting its record; and the IPC
// group (src/main/ipc/backups.ts): a path the window may not save to is
// refused (not handed it, another window's, its own read-only), what
// changed is kept as far as it is well formed, a failure is logged; a
// backup's record for the details grants nothing, Open as Copy has main
// open a window with the backup's file named by main from the id, and a
// backup handed to the window as a file to open is told as one.

import { createHash } from 'node:crypto';
import {
  existsSync,
  mkdirSync,
  mkdtempSync,
  readdirSync,
  readFileSync,
  rmSync,
  utimesSync,
  writeFileSync,
} from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

import { afterEach, beforeEach, describe, expect, it } from 'vitest';

import type {
  BackupChanges,
  BackupKept,
  BackupRecord,
  ChannelOf,
} from '../../src/engine/app-bridge.ts';
import { backupChangesOf } from '../../src/engine/app-bridge.ts';
import { installBackupsIpc } from '../../src/main/ipc/backups.ts';
import type { Registrar } from '../../src/main/ipc/register.ts';
import { PathGrants } from '../../src/main/path-grants.ts';
import { PathOwners } from '../../src/main/path-owners.ts';
import {
  BACKUP_MAX_AGE,
  BACKUPS_FOLDER,
  SaveBackups,
  stampOf,
} from '../../src/main/save-backups.ts';

const DAY = 24 * 60 * 60 * 1000;
/** A fixed moment, so that names and ages are known. */
const T0 = Date.UTC(2026, 11, 10, 15, 30, 12, 345);

let dir: string;
let data: string;
let puzzles: string;

beforeEach(() => {
  dir = mkdtempSync(join(tmpdir(), 'sl-backups-'));
  data = join(dir, 'data');
  puzzles = join(dir, 'puzzles');
  mkdirSync(data);
  mkdirSync(puzzles);
});

afterEach(() => {
  rmSync(dir, { recursive: true, force: true });
});

const sha = (b: string | Uint8Array): string => createHash('sha256').update(b).digest('hex');

const CHANGES: BackupChanges = {
  entries: [{ kind: 'notes', severity: 'edit', subject: 'Notes', text: 'changed' }],
  more: 0,
  origin: 'opened',
  repairs: [],
};

/** A puzzle file with these bytes. */
function puzzle(name: string, bytes: string): string {
  const p = join(puzzles, name);
  writeFileSync(p, bytes);
  return p;
}

/** The names in a file's backup folder, sorted. */
function namesOf(store: SaveBackups, path: string): string[] {
  const d = join(store.root, store.folderOf(path));
  return existsSync(d) ? readdirSync(d).sort() : [];
}

describe('the save backups', () => {
  it('keep a save’s bytes with its record, and the file’s path and name', async () => {
    const store = new SaveBackups(data, '2.4.0');
    const p = puzzle('Bermuda.xmpuzzle', 'saved bytes');
    const id = await store.keep(p, 'save', CHANGES, T0);
    const folder = store.folderOf(p);
    expect(folder).toMatch(/^[0-9a-f]{16}$/);
    expect(id).toBe(`${folder}/20261210T153012Z-1`);
    expect(stampOf(T0)).toBe('20261210T153012Z');
    expect(store.root).toBe(join(data, BACKUPS_FOLDER));
    const d = join(store.root, folder);
    expect(readdirSync(d).sort()).toEqual([
      '20261210T153012Z-1.json',
      '20261210T153012Z-1.xmpuzzle',
      'file.json',
    ]);
    expect(readFileSync(join(d, '20261210T153012Z-1.xmpuzzle'), 'utf8')).toBe('saved bytes');
    expect(JSON.parse(readFileSync(join(d, '20261210T153012Z-1.json'), 'utf8'))).toEqual({
      time: T0,
      reason: 'save',
      version: '2.4.0',
      size: 11,
      sha256: sha('saved bytes'),
      ...CHANGES,
    });
    expect(JSON.parse(readFileSync(join(d, 'file.json'), 'utf8'))).toEqual({
      path: p,
      name: 'Bermuda.xmpuzzle',
    });
    // another backup in the same second is counted on
    writeFileSync(p, 'other bytes');
    expect(await store.keep(p, 'saveAs', CHANGES, T0 + 300)).toBe(`${folder}/20261210T153012Z-2`);
  });

  it('keep the file as it was before the first save over it, and before a save after a change outside', async () => {
    const store = new SaveBackups(data, '2.4.0');
    // a file never backed up (a BurrTools file, one from before backups): its original is kept
    const p = puzzle('Old.xmpuzzle', 'the original');
    const before = await store.keepBefore(p, T0);
    expect(before).not.toBeNull();
    writeFileSync(p, 'first save');
    await store.keep(p, 'save', CHANGES, T0 + 1000);
    // the next save over it: the file is the newest backup, no `before`
    expect(await store.keepBefore(p, T0 + 2000)).toBeNull();
    writeFileSync(p, 'second save');
    await store.keep(p, 'save', CHANGES, T0 + 3000);
    // changed outside the app: the next save keeps what was there
    writeFileSync(p, 'changed outside');
    const outside = await store.keepBefore(p, T0 + 4000);
    expect(outside).not.toBeNull();
    writeFileSync(p, 'third save');
    await store.keep(p, 'save', CHANGES, T0 + 5000);
    const [file] = await store.list();
    expect(file?.current).toBe(true);
    expect(file?.backups.map((b) => [b.reason, b.time])).toEqual([
      ['save', T0 + 5000],
      ['before', T0 + 4000],
      ['save', T0 + 3000],
      ['save', T0 + 1000],
      ['before', T0],
    ]);
    const kept = await store.read(outside ?? '');
    expect(kept === null ? null : readFileSync(kept.file, 'utf8')).toBe('changed outside');
    expect(kept?.record?.reason).toBe('before');
    // a `before` has no list of what changed
    expect(kept?.record?.entries).toBeNull();
    // nothing there (a Save As to a new file): nothing kept
    expect(await store.keepBefore(join(puzzles, 'New.xmpuzzle'), T0)).toBeNull();
    // changed outside since the last save: its newest backup is no longer the current version
    writeFileSync(p, 'third sav!');
    expect((await store.list())[0]?.current).toBe(false);
    writeFileSync(p, 'longer than the third save');
    expect((await store.list())[0]?.current).toBe(false);
    writeFileSync(p, 'third save');
    expect((await store.list())[0]?.current).toBe(true);
  });

  it('make no backup of a write whose bytes are the newest backup’s', async () => {
    const store = new SaveBackups(data, '2.4.0');
    const p = puzzle('Same.xmpuzzle', 'bytes');
    expect(await store.keep(p, 'save', CHANGES, T0)).not.toBeNull();
    expect(await store.keep(p, 'save', CHANGES, T0 + 1000)).toBeNull();
    expect(await store.keepBefore(p, T0 + 2000)).toBeNull();
    // the newest's bytes are compared even when its record cannot be read
    const d = join(store.root, store.folderOf(p));
    writeFileSync(join(d, '20261210T153012Z-1.json'), '{not json');
    expect(await store.keep(p, 'save', CHANGES, T0 + 3000)).toBeNull();
    expect(namesOf(store, p)).toEqual([
      '20261210T153012Z-1.json',
      '20261210T153012Z-1.xmpuzzle',
      'file.json',
    ]);
    // other bytes: a backup
    writeFileSync(p, 'other');
    expect(await store.keep(p, 'save', CHANGES, T0 + 4000)).not.toBeNull();
  });

  it('compare with the newest backup’s own bytes, so a backup changed since never stands for a state it lost', async () => {
    const store = new SaveBackups(data, '2.4.0');
    const p = puzzle('Tampered.xmpuzzle', 'the state');
    const first = (await store.keep(p, 'save', CHANGES, T0)) ?? '';
    const d = join(store.root, store.folderOf(p));
    const backup = join(store.root, `${first}.xmpuzzle`);
    // the backup changed after its record was written (its record still names the state)
    writeFileSync(backup, 'changed since');
    const record = JSON.parse(readFileSync(join(store.root, `${first}.json`), 'utf8')) as {
      sha256: string;
    };
    expect(record.sha256).toBe(sha('the state'));
    // the file as it is now is no backup's bytes: the `before` copy is kept
    const before = await store.keepBefore(p, T0 + 1000);
    expect(before).not.toBeNull();
    expect(readFileSync(join(store.root, `${before ?? ''}.xmpuzzle`), 'utf8')).toBe('the state');
    // and, the newest changed again, a save of the same state is kept as well
    writeFileSync(join(store.root, `${before ?? ''}.xmpuzzle`), 'changed again');
    const again = await store.keep(p, 'save', CHANGES, T0 + 2000);
    expect(again).not.toBeNull();
    expect(readFileSync(join(store.root, `${again ?? ''}.xmpuzzle`), 'utf8')).toBe('the state');
    // the newest whole: the same bytes make none
    expect(await store.keep(p, 'save', CHANGES, T0 + 3000)).toBeNull();
    expect(readdirSync(d).filter((n) => n.endsWith('.xmpuzzle'))).toHaveLength(3);
  });

  it('fail a keep whose file is not there, and keep nothing then', async () => {
    const store = new SaveBackups(data, '2.4.0');
    await expect(store.keep(join(puzzles, 'gone.xmpuzzle'), 'save', CHANGES, T0)).rejects.toThrow();
    expect(await store.list()).toEqual([]);
    // the store goes on after a failure
    const p = puzzle('After.xmpuzzle', 'x');
    expect(await store.keep(p, 'save', CHANGES, T0)).not.toBeNull();
  });

  it('list each file with its backups, the newest first, and what changed in a line', async () => {
    const store = new SaveBackups(data, '2.4.0');
    const a = puzzle('A.xmpuzzle', 'a1');
    const b = puzzle('B.xmpuzzle', 'b1');
    await store.keep(a, 'save', CHANGES, T0);
    await store.keep(b, 'fixOnOpen', { ...backupChangesOf({}), repairs: [] }, T0 + 1000);
    writeFileSync(a, 'a2');
    await store.keep(
      a,
      'saveAs',
      {
        entries: [
          { kind: 'shape', severity: 'edit', subject: 'Shape S1', text: 'cells changed' },
          { kind: 'notes', severity: 'edit', subject: 'Notes', text: 'changed' },
        ],
        more: 3,
        origin: 'opened',
        repairs: [],
      },
      T0 + 2000,
    );
    rmSync(b);
    const files = await store.list();
    expect(files.map((f) => [f.name, f.present, f.current, f.backups.length, f.bytes])).toEqual([
      ['A.xmpuzzle', true, true, 2, 4],
      // a file gone still lists, and is never the current version
      ['B.xmpuzzle', false, false, 1, 2],
    ]);
    expect(files[0]?.path).toBe(a);
    expect(files[0]?.backups.map((x) => [x.reason, x.first, x.lines, x.size])).toEqual([
      ['saveAs', 'Shape S1: cells changed', 5, 2],
      ['save', 'Notes: changed', 1, 2],
    ]);
    expect(files[1]?.backups[0]?.first).toBeNull();
  });

  it('record a cleanup save on open by its repairs', async () => {
    const store = new SaveBackups(data, '2.4.0');
    const p = puzzle('Fixed.xmpuzzle', 'fixed');
    const id = await store.keep(
      p,
      'fixOnOpen',
      backupChangesOf({
        entries: [],
        more: 0,
        origin: 'opened',
        repairs: [{ kind: 'shapeUids', cls: 'cleanup', count: 3, text: '3 shapes given a uid' }],
      }),
      T0,
    );
    const [file] = await store.list();
    expect(file?.backups[0]?.first).toBe('3 shapes given a uid');
    const copy = await store.read(id ?? '');
    expect(copy?.record?.repairs).toEqual([
      { kind: 'shapeUids', cls: 'cleanup', count: 3, text: '3 shapes given a uid' },
    ]);
    expect(copy?.path).toBe(p);
  });

  it('read and delete a backup and a file’s by the ids the list gave, none outside the folder', async () => {
    const store = new SaveBackups(data, '2.4.0');
    const p = puzzle('D.xmpuzzle', 'one');
    const first = (await store.keep(p, 'save', CHANGES, T0)) ?? '';
    writeFileSync(p, 'two');
    const second = (await store.keep(p, 'save', CHANGES, T0 + DAY)) ?? '';
    const copy = await store.read(second);
    expect(copy?.file).toBe(join(store.root, second + '.xmpuzzle'));
    expect(copy?.name).toBe('D.xmpuzzle');
    // ids that are not a backup's reach nothing
    for (const bad of [
      '../x',
      `${store.folderOf(p)}/../../puzzles/D`,
      `${store.folderOf(p)}/20261210T153012Z-0`,
      // a file's id is no backup's
      store.folderOf(p),
      '',
    ]) {
      expect(await store.read(bad)).toBeNull();
      expect(await store.remove(bad)).toBe(false);
    }
    for (const bad of [
      '..',
      '../data',
      first,
      `${store.folderOf(p)}/`,
      store.folderOf(p).slice(1),
    ]) {
      expect(await store.removeFile(bad)).toBe(false);
    }
    expect((await store.list())[0]?.backups).toHaveLength(2);
    expect(await store.remove(first)).toBe(true);
    expect(await store.remove(first)).toBe(false);
    expect((await store.list())[0]?.backups.map((b) => b.id)).toEqual([second]);
    // the last one deleted: the folder goes with its record of the file
    expect(await store.remove(second)).toBe(true);
    expect(existsSync(join(store.root, store.folderOf(p)))).toBe(false);
    expect(readFileSync(p, 'utf8')).toBe('two');

    // a file's deleted: what is not the store's stays, and keeps the folder
    await store.keep(p, 'save', CHANGES, T0);
    const d = join(store.root, store.folderOf(p));
    writeFileSync(join(d, 'notes.txt'), 'mine');
    expect(await store.removeFile(store.folderOf(p))).toBe(true);
    expect(readdirSync(d)).toEqual(['notes.txt']);
    expect(await store.list()).toEqual([]);
    expect(await store.removeFile(store.folderOf(p))).toBe(false);
  });

  it('sweep the backups 90 days old at the start and keep those of 89, by their record’s time', async () => {
    const store = new SaveBackups(data, '2.4.0');
    const p = puzzle('Old.xmpuzzle', 'old');
    const old = await store.keep(p, 'save', CHANGES, T0);
    writeFileSync(p, 'newer');
    const newer = await store.keep(p, 'save', CHANGES, T0 + DAY);
    // the files' own times say nothing when the record is read
    const d = join(store.root, store.folderOf(p));
    for (const n of readdirSync(d)) {
      utimesSync(join(d, n), new Date(T0 + 400 * DAY), new Date(T0 + 400 * DAY));
    }
    await store.sweep(T0 + 89 * DAY);
    expect((await store.list())[0]?.backups.map((b) => b.id)).toEqual([newer, old]);
    await store.sweep(T0 + 90 * DAY);
    expect((await store.list())[0]?.backups.map((b) => b.id)).toEqual([newer]);
    expect(BACKUP_MAX_AGE).toBe(90 * DAY);
    // the last one swept: the folder goes
    await store.sweep(T0 + 91 * DAY);
    expect(await store.list()).toEqual([]);
    expect(existsSync(d)).toBe(false);
    expect(existsSync(store.root)).toBe(true);
  });

  it('list a backup whose record is broken by its file’s time, and sweep it by that time', async () => {
    const store = new SaveBackups(data, '2.4.0');
    const p = puzzle('Broken.xmpuzzle', 'bytes');
    const id = (await store.keep(p, 'save', CHANGES, T0)) ?? '';
    const d = join(store.root, store.folderOf(p));
    // a crash between the bytes and the record, or a record that is not ours
    writeFileSync(join(d, '20261210T153012Z-1.json'), '{"time": "yesterday"}');
    const fileTime = T0 - 10 * DAY;
    utimesSync(join(d, '20261210T153012Z-1.xmpuzzle'), new Date(fileTime), new Date(fileTime));
    const [file] = await store.list();
    expect(file?.backups).toEqual([
      { id, time: fileTime, reason: null, version: null, size: 5, first: null, lines: 0 },
    ]);
    expect((await store.read(id))?.record).toBeNull();
    // 90 days from the file's time, not the name's
    await store.sweep(fileTime + 89 * DAY);
    expect(await store.list()).toHaveLength(1);
    await store.sweep(fileTime + 90 * DAY);
    expect(await store.list()).toEqual([]);
    // a record alone (its bytes gone) is swept by its own time
    const q = puzzle('Alone.xmpuzzle', 'q');
    await store.keep(q, 'save', CHANGES, T0);
    const e = join(store.root, store.folderOf(q));
    rmSync(join(e, '20261210T153012Z-1.xmpuzzle'));
    await store.sweep(T0 + 89 * DAY);
    expect(readdirSync(e)).toContain('20261210T153012Z-1.json');
    await store.sweep(T0 + 90 * DAY);
    expect(existsSync(e)).toBe(false);
  });

  it('leave alone at the sweep anything that is not a backup', async () => {
    const store = new SaveBackups(data, '2.4.0');
    const p = puzzle('Keep.xmpuzzle', 'k');
    await store.keep(p, 'save', CHANGES, T0);
    const d = join(store.root, store.folderOf(p));
    const ancient = new Date(T0 - 1000 * DAY);
    // in a file's folder: a name not a backup's, a folder named like one
    writeFileSync(join(d, 'notes.txt'), 'mine');
    mkdirSync(join(d, '20200101T000000Z-1.xmpuzzle'));
    // in the backups' folder: a file, a folder not 16 hex digits
    writeFileSync(join(store.root, 'readme.txt'), 'mine');
    mkdirSync(join(store.root, 'mine'));
    writeFileSync(join(store.root, 'mine', '20200101T000000Z-1.xmpuzzle'), 'x');
    // a temporary file of the store's own (a write cut short), and one not its own
    writeFileSync(join(d, '20200101T000000Z-1.xmpuzzle.123.0123456789ab.tmp'), 't');
    writeFileSync(join(d, 'other.123.0123456789ab.tmp'), 't');
    for (const n of [
      'notes.txt',
      '20200101T000000Z-1.xmpuzzle',
      '20200101T000000Z-1.xmpuzzle.123.0123456789ab.tmp',
      'other.123.0123456789ab.tmp',
    ]) {
      utimesSync(join(d, n), ancient, ancient);
    }
    await store.sweep(T0 + 100 * DAY);
    expect(readdirSync(d).sort()).toEqual([
      '20200101T000000Z-1.xmpuzzle',
      'file.json',
      'notes.txt',
      'other.123.0123456789ab.tmp',
    ]);
    expect(readdirSync(store.root).sort()).toEqual([store.folderOf(p), 'mine', 'readme.txt']);
    expect(readdirSync(join(store.root, 'mine'))).toEqual(['20200101T000000Z-1.xmpuzzle']);
    // nothing to sweep at all: no folder made
    rmSync(store.root, { recursive: true });
    await store.sweep(T0);
    expect(existsSync(store.root)).toBe(false);
  });

  it('refuse a call that would write into the backups’ folder', async () => {
    const store = new SaveBackups(data, '2.4.0');
    const p = puzzle('W.xmpuzzle', 'w');
    const id = (await store.keep(p, 'save', CHANGES, T0)) ?? '';
    const inside = join(store.root, `${id}.xmpuzzle`);
    expect(store.holds(inside)).toBe(true);
    expect(store.holds(p)).toBe(false);
    expect(store.holds(`${store.root}-other/x.xmpuzzle`)).toBe(false);
    for (const [method, params] of [
      ['document.save', { path: inside }],
      ['document.saveRescue', { path: inside, revision: 1 }],
      ['solve.exportPaused', { path: join(store.root, 'x.slsolve') }],
      ['document.open', { path: p, as: inside }],
      ['document.openBytes', { data: '', path: inside }],
    ] as const) {
      expect(store.writeRefusal(method, params), method).toMatch(/is a save backup/);
    }
    // Restore opens a backup to stand for its file; a save to the file is the file's
    expect(store.writeRefusal('document.open', { path: inside, as: p, dirty: true })).toBeNull();
    expect(store.writeRefusal('document.save', { path: p })).toBeNull();
    expect(store.writeRefusal('document.save', {})).toBeNull();
    expect(store.writeRefusal('document.get', { path: inside })).toBeNull();
    // a backup is never a document's own file: opened by its own path (no
    // `as`), a Save would write it; as an untitled copy (`as` null) it may
    for (const params of [{ path: inside }, { path: inside, as: undefined }]) {
      expect(store.writeRefusal('document.open', params)).toMatch(
        /^20261210T153012Z-1\.xmpuzzle is a save backup: it opens only as a copy/,
      );
    }
    expect(store.writeRefusal('document.open', { path: inside, as: null })).toBeNull();
    expect(store.writeRefusal('document.open', { path: p })).toBeNull();
  });

  it('never keep a backup of a backup, and name a backup opened as a file for its untitled copy', async () => {
    const store = new SaveBackups(data, '2.4.0');
    const p = puzzle('Named.xmpuzzle', 'n');
    const id = (await store.keepBefore(p, T0)) ?? '';
    const inside = join(store.root, `${id}.xmpuzzle`);
    const listed = await store.list();
    await expect(store.keepBefore(inside, T0 + 1000)).rejects.toThrow(
      /is a save backup: no backup is kept of a backup/,
    );
    await expect(store.keep(inside, 'save', CHANGES, T0 + 1000)).rejects.toThrow(
      /is a save backup/,
    );
    // nothing made for it: no folder of its own, its bytes and record as they were
    expect(await store.list()).toEqual(listed);
    expect(readFileSync(inside, 'utf8')).toBe('n');
    // its copy's name: the file it is a backup of, the backup's time (its record's)
    expect(store.copyOf(inside)).toEqual({ name: 'Named.xmpuzzle', time: T0 });
    expect(store.copyOf(p)).toBeNull();
    // the record unreadable: the time its name says (to the second); the file's record gone: no name
    writeFileSync(join(store.root, `${id}.json`), '{not json');
    rmSync(join(store.root, store.folderOf(p), 'file.json'));
    expect(store.copyOf(inside)).toEqual({ name: '', time: Date.UTC(2026, 11, 10, 15, 30, 12) });
    // anything else in the folder: a copy too, with nothing known
    expect(store.copyOf(join(store.root, 'mine.xmpuzzle'))).toEqual({ name: '', time: null });
  });
});

/** The IPC group over a registrar that keeps the handlers. */
function ipc(store: SaveBackups): {
  invoke: (channel: ChannelOf<'invoke'>, sender: object, ...args: unknown[]) => Promise<unknown>;
  paths: PathGrants<object>;
  owners: PathOwners<number>;
  logged: string[];
  opened: { file: string; name: string; time: number | null }[];
} {
  const handlers = new Map<string, (...a: unknown[]) => unknown>();
  const r = {
    handle: (channel: string, _refused: unknown, fn: (...a: unknown[]) => unknown) => {
      handlers.set(channel, fn);
    },
    on: () => undefined,
    sync: () => undefined,
  } as unknown as Registrar;
  const paths = new PathGrants<object>();
  const owners = new PathOwners<number>(() => undefined);
  const logged: string[] = [];
  const opened: { file: string; name: string; time: number | null }[] = [];
  installBackupsIpc(r, {
    backups: store,
    // (a window's web contents is any key here)
    paths,
    owners,
    log: {
      warn: (_source: string, event: string, text: string) => {
        logged.push(`${event}: ${text}`);
      },
    },
    openCopyWindow: (file, name, time) => {
      opened.push({ file, name, time });
    },
  });
  return {
    invoke: (channel, sender, ...args) => {
      const h = handlers.get(channel);
      if (h === undefined) {
        throw new Error(`no handler ${channel}`);
      }
      return Promise.resolve(h({ sender }, {}, ...args));
    },
    paths,
    owners,
    logged,
    opened,
  };
}

describe('the save backups’ IPC', () => {
  it('copy only a file the window may save to, never one it only names', async () => {
    const store = new SaveBackups(data, '2.4.0');
    const { invoke, paths, owners, logged } = ipc(store);
    const one = { id: 1 };
    const two = { id: 2 };
    const p = puzzle('Owned.xmpuzzle', 'bytes');
    const refused: BackupKept = { ok: false, error: 'not a file this window may save' };
    // named alone (no dialog gave it to the window): refused, nothing copied
    expect(await invoke('sl:backup-before', one, p)).toEqual(refused);
    expect(await invoke('sl:backup-keep', one, p, 'save', CHANGES)).toEqual(refused);
    expect(await invoke('sl:backup-keep', one, 42, 'save', CHANGES)).toEqual(refused);
    expect(existsSync(store.root)).toBe(false);
    expect(logged).toHaveLength(3);
    expect(logged[0]).toBe(`Backup Refused: ${p}: not a file this window may save`);
    // handed to both windows; the first owns it, the second holds it read-only
    paths.grant(one, p);
    paths.grant(two, p);
    owners.claim(1, p);
    owners.claim(2, p);
    expect(owners.readOnly(2)).toBe(true);
    expect(await invoke('sl:backup-before', two, p)).toEqual(refused);
    expect(await invoke('sl:backup-keep', two, p, 'save', CHANGES)).toEqual(refused);
    expect(existsSync(store.root)).toBe(false);
    // the owner may
    const before = (await invoke('sl:backup-before', one, p)) as BackupKept;
    expect(before.ok && before.kept !== null).toBe(true);
    writeFileSync(p, 'saved');
    const after = (await invoke('sl:backup-keep', one, p, 'save', CHANGES)) as BackupKept;
    expect(after.ok && after.kept !== null).toBe(true);
    // a Save As's new file, which no window holds: the window it was handed to may
    const q = join(puzzles, 'Copy.xmpuzzle');
    paths.grant(two, q);
    expect(await invoke('sl:backup-before', two, q)).toEqual({ ok: true, kept: null });
    writeFileSync(q, 'copy');
    const copy = (await invoke('sl:backup-keep', two, q, 'saveAs', CHANGES)) as BackupKept;
    expect(copy.ok && copy.kept !== null).toBe(true);
    // but not once another window owns it
    owners.claim(1, q);
    writeFileSync(q, 'copy again');
    expect(await invoke('sl:backup-keep', two, q, 'saveAs', CHANGES)).toEqual(refused);
    expect((await store.list()).map((f) => [f.name, f.backups.length]).sort()).toEqual([
      ['Copy.xmpuzzle', 1],
      ['Owned.xmpuzzle', 2],
    ]);
  });

  it('keep what changed as far as it is well formed, refuse an unknown reason, and log a failure', async () => {
    const store = new SaveBackups(data, '2.4.0');
    const { invoke, paths, owners, logged } = ipc(store);
    const one = { id: 1 };
    const p = puzzle('Checked.xmpuzzle', 'bytes');
    paths.grant(one, p);
    owners.claim(1, p);
    expect(await invoke('sl:backup-keep', one, p, 'before', CHANGES)).toEqual({
      ok: false,
      error: 'not a reason for a save',
    });
    const r = (await invoke('sl:backup-keep', one, p, 'save', {
      entries: [
        CHANGES.entries?.[0],
        { kind: 'nonsense', severity: 'edit', subject: 'x', text: 'y' },
        { kind: 'notes', severity: 'edit', subject: 'x'.repeat(5000), text: 'y' },
        'not an entry',
      ],
      more: -1,
      origin: 'somewhere',
      repairs: 'none',
      extra: { big: true },
    })) as BackupKept;
    const copy = await store.read(r.ok ? (r.kept ?? '') : '');
    expect(copy?.record?.entries).toEqual(CHANGES.entries);
    expect([copy?.record?.more, copy?.record?.origin, copy?.record?.repairs]).toEqual([
      0,
      null,
      [],
    ]);
    // a list that is not one: kept as none, the bytes kept still
    writeFileSync(p, 'more bytes');
    const none = (await invoke('sl:backup-keep', one, p, 'save', 'garbage')) as BackupKept;
    expect((await store.read(none.ok ? (none.kept ?? '') : ''))?.record?.entries).toBeNull();
    // the file not there (a save that wrote elsewhere): not kept, logged, said
    rmSync(p);
    const failed = (await invoke('sl:backup-keep', one, p, 'save', CHANGES)) as BackupKept;
    expect(failed.ok).toBe(false);
    expect(logged.at(-1)).toMatch(/^Backup Not Kept: .*Checked\.xmpuzzle: /);
  });

  it('grant a backup read to the window, and delete by id', async () => {
    const store = new SaveBackups(data, '2.4.0');
    const { invoke, paths } = ipc(store);
    const one = { id: 1 };
    const p = puzzle('R.xmpuzzle', 'r');
    const id = (await store.keep(p, 'save', CHANGES, T0)) ?? '';
    expect(await invoke('sl:backup-read', one, 7)).toBeNull();
    const copy = (await invoke('sl:backup-read', one, id)) as { file: string; path: string };
    expect(paths.allows(one, copy.file)).toBe(true);
    expect(paths.allows(one, p)).toBe(true);
    expect(((await invoke('sl:backup-list', one)) as unknown[]).length).toBe(1);
    expect(await invoke('sl:backup-delete', one, id)).toEqual({ ok: true, files: [] });
    expect(await invoke('sl:backup-delete', one, id)).toEqual({
      ok: false,
      error: 'It is not there any more: another window may have deleted it.',
    });
    await store.keep(p, 'save', CHANGES, T0);
    expect(await invoke('sl:backup-delete-file', one, store.folderOf(p))).toEqual({
      ok: true,
      files: [],
    });
    expect(await invoke('sl:backup-delete-file', one, null)).toMatchObject({ ok: false });
  });

  it('give a backup’s record for the details without a grant, and open a copy in a new window by id', async () => {
    const store = new SaveBackups(data, '2.4.0');
    const { invoke, paths, opened } = ipc(store);
    const one = { id: 1 };
    const p = puzzle('C.xmpuzzle', 'c');
    const id = (await store.keep(p, 'save', CHANGES, T0)) ?? '';
    const record = (await invoke('sl:backup-record', one, id)) as BackupRecord | null;
    expect(record?.reason).toBe('save');
    expect(record?.time).toBe(T0);
    expect(record?.entries).toEqual(CHANGES.entries);
    // the details grant nothing: neither the backup nor its file
    expect(paths.allows(one, p)).toBe(false);
    expect(await invoke('sl:backup-record', one, 7)).toBeNull();
    expect(await invoke('sl:backup-record', one, `${store.folderOf(p)}/nothing`)).toBeNull();
    // Open as Copy: the new window is named the backup's file by main, from the id
    expect(await invoke('sl:backup-open-copy', one, id)).toBe(true);
    expect(opened).toHaveLength(1);
    expect(opened[0]?.file.startsWith(store.root)).toBe(true);
    expect(opened[0]?.file.endsWith('.xmpuzzle')).toBe(true);
    expect(opened[0]?.name).toBe('C.xmpuzzle');
    expect(opened[0]?.time).toBe(T0);
    // the asking window is granted nothing
    expect(paths.allows(one, opened[0]?.file ?? '')).toBe(false);
    expect(await invoke('sl:backup-open-copy', one, '../x')).toBe(false);
    expect(await invoke('sl:backup-open-copy', one, null)).toBe(false);
    expect(opened).toHaveLength(1);
  });

  it('tell a backup handed to the window as a file to open, which opens as an untitled copy', async () => {
    const store = new SaveBackups(data, '2.4.0');
    const { invoke, paths } = ipc(store);
    const one = { id: 1 };
    const p = puzzle('At.xmpuzzle', 'a');
    const id = (await store.keep(p, 'save', CHANGES, T0)) ?? '';
    const inside = join(store.root, `${id}.xmpuzzle`);
    // not handed to the window (no dialog, drop or command gave it): nothing said
    expect(await invoke('sl:backup-at', one, inside)).toBeNull();
    paths.grant(one, inside);
    paths.grant(one, p);
    expect(await invoke('sl:backup-at', one, inside)).toEqual({ name: 'At.xmpuzzle', time: T0 });
    // a file of the user's own: not a backup
    expect(await invoke('sl:backup-at', one, p)).toBeNull();
    expect(await invoke('sl:backup-at', one, 7)).toBeNull();
  });
});
