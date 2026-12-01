// SPDX-License-Identifier: GPL-3.0-or-later
//
// The cache manager (src/main/cache-files.ts): the search folders and the
// rescue copy as items named after the puzzle a window linked them to,
// the saved searches of one problem's starts as one item, unfinished
// searches, what earlier versions and a cut-short import leave, and stray
// files apart, no lock file listed, deleting by id (refused for a search
// while a solve runs), the links kept by folder name, and the start's
// sweep of stray files a week old, in a temporary directory.

import {
  existsSync,
  mkdirSync,
  mkdtempSync,
  readFileSync,
  rmSync,
  utimesSync,
  writeFileSync,
} from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

import { afterEach, beforeEach, describe, expect, it } from 'vitest';

import {
  CacheLinks,
  deleteItem,
  kindOf,
  listItems,
  OTHER_MAX_AGE,
  sweepOther,
} from '../../src/main/cache-files.ts';
import type { RescueFiles } from '../../src/main/cache-files.ts';
import type { CacheFolders } from '../../src/main/cache-folder.ts';

let dir: string;
let f: CacheFolders;
let rescue: RescueFiles;

beforeEach(() => {
  dir = mkdtempSync(join(tmpdir(), 'sl-cachefiles-'));
  f = { slide: join(dir, 'sliding'), panex: join(dir, 'panex') };
  rescue = { file: join(dir, '__rescue.xmpuzzle'), record: join(dir, '__rescue.json') };
});

afterEach(() => {
  rmSync(dir, { recursive: true, force: true });
});

/** A search's folder: `state.bin` when saved, and a level file of `bytes` bytes. */
function search(folder: string, name: string, bytes: number, saved = true): string {
  const p = join(folder, name);
  mkdirSync(p, { recursive: true });
  writeFileSync(join(p, 'f1.lvl'), 'x'.repeat(bytes));
  if (saved) {
    writeFileSync(join(p, 'state.bin'), 'BTSLSV01');
  }
  return p;
}

const S1 = 'slide-0123456789abcdef';
const S2 = 'slide-fedcba9876543210';
const S3 = 'slide-00000000000000aa';
const P1 = '0123456789abcdef';
const never = (): Promise<boolean> => Promise.resolve(false);

describe('the cache items', () => {
  it('lists nothing when there is nothing', async () => {
    expect(await listItems(f, rescue, new CacheLinks(dir))).toEqual([]);
  });

  it('names linked searches after their puzzle and problem, a problem’s starts as one item', async () => {
    const a = search(f.slide, S1, 100);
    const b = search(f.slide, S2, 50);
    search(f.slide, S3, 7);
    search(f.panex, P1, 30);
    const links = new CacheLinks(dir);
    await links.record(
      { folders: [a, b], path: '/puzzles/Block 15.xmpuzzle', name: 'Block 15', problem: 'Main' },
      f,
    );
    await links.record(
      { folders: [join(f.panex, P1)], path: null, name: 'Untitled', problem: 'P1' },
      f,
    );
    const items = await listItems(f, rescue, links);
    const sliding = items.find((i) => i.title.includes('Block 15'));
    expect(sliding).toMatchObject({
      kind: 'sliding',
      title: 'Paused sliding solve of Block 15.xmpuzzle, Main',
      bytes: 150 + 16,
      puzzle: '/puzzles/Block 15.xmpuzzle',
      puzzleName: null,
      problem: 'Main',
      moreFiles: 0,
    });
    expect(sliding?.about).toContain('searches of 2 starts');
    expect(sliding?.files).toEqual([
      join(a, 'f1.lvl'),
      join(a, 'state.bin'),
      join(b, 'f1.lvl'),
      join(b, 'state.bin'),
    ]);
    expect(sliding?.created).toBeGreaterThan(0);
    expect(sliding?.modified).toBeGreaterThanOrEqual(sliding?.created ?? 0);
    // not linked: a puzzle not known, an item of its own
    expect(items.find((i) => i.files[0]?.includes(S3))?.title).toBe(
      'Paused sliding solve (puzzle not known)',
    );
    expect(items.find((i) => i.kind === 'stacking')).toMatchObject({
      title: 'Paused stacking solve of Untitled, P1',
      puzzle: null,
      puzzleName: 'Untitled',
      problem: 'P1',
    });
    expect(items).toHaveLength(3);
  });

  it('tells an unfinished search and stray files apart', async () => {
    search(f.slide, S1, 10, false);
    writeFileSync(join(f.slide, 'state.tmp'), 'half');
    mkdirSync(join(f.panex, 'not-a-search'), { recursive: true });
    const items = await listItems(f, rescue, new CacheLinks(dir));
    expect(items.map((i) => i.title).sort()).toEqual([
      'Other files in the sliding search folder',
      'Other files in the stacking search folder',
      'Unfinished sliding search (puzzle not known)',
    ]);
    expect(items.every((i) => i.kind === 'other' || i.kind === 'sliding')).toBe(true);
  });

  it('names what earlier versions and a cut-short import leave, and lists no lock file', async () => {
    const links = new CacheLinks(dir);
    // a sliding search of 1.5 or earlier, left by a crash: never saved
    const older = search(f.slide, 'search-0123456789abcdef', 10, false);
    // imports cut short: one of a linked search, one of a stacking search
    search(f.slide, `${S1}.import`, 5);
    await links.record(
      { folders: [join(f.slide, S1)], path: '/p/Climb.xmpuzzle', name: 'Climb', problem: 'Main' },
      f,
    );
    search(f.panex, `${P1}.import`, 5);
    // the lock files solves that crashed left, and the file browser's own
    writeFileSync(join(f.slide, 'solve-0123456789abcdef.lock'), '');
    writeFileSync(join(f.panex, `${P1}.lock`), '');
    // any other lock: another version's, the command line's (cleanup item 7.3)
    writeFileSync(join(f.slide, 'foo.lock'), '');
    writeFileSync(join(f.panex, 'foo.lock'), '');
    writeFileSync(join(f.slide, '.DS_Store'), 'x');
    await listItems(f, rescue, links);
    // listed again: the import keeps its search's link
    const items = await listItems(f, rescue, links);
    expect(items.map((i) => i.title).sort()).toEqual([
      'Unfinished import of a paused sliding solve of Climb.xmpuzzle, Main',
      'Unfinished import of a paused stacking solve (puzzle not known)',
      'Unfinished sliding search from version 1.5 or earlier',
    ]);
    const o = items.find((i) => i.title.includes('version 1.5'));
    expect(o?.kind).toBe('sliding');
    expect(o?.files).toEqual([join(older, 'f1.lvl')]);
    expect(items.every((i) => i.kind !== 'other')).toBe(true);
    // deleted as any item is
    const r = await deleteItem(o?.id ?? '', f, rescue, links, never);
    expect(r.ok).toBe(true);
    expect(existsSync(older)).toBe(false);
  });

  it.each(['BTSLSV06', 'BTSLSV04'])(
    'lists a search kept with Efficiency mode off apart from the search in the mode, and a cut-short carrying on (meeting %s)',
    async (meeting) => {
      // a paused search carried on in Efficiency mode: the one kept with it off
      // (BTSLSV02), the meeting of the mode's two ends (BTSLSV06, and BTSLSV04
      // as earlier builds wrote it) and the search of a half of its path,
      // which begins after the meeting
      const kept = search(f.slide, S1, 10);
      const met = search(f.slide, S2, 20);
      const half = search(f.slide, S3, 30);
      const at = (folder: string, sig: string, s: number): void => {
        writeFileSync(join(folder, 'state.bin'), sig);
        utimesSync(join(folder, 'state.bin'), s, s);
      };
      at(kept, 'BTSLSV02', 1000);
      at(met, meeting, 2000);
      at(half, 'BTSLSV02', 3000);
      // the mode's search being made from another, stopped part way
      search(f.slide, 'slide-00000000000000bb.making', 5, false);
      const links = new CacheLinks(dir);
      await links.record(
        { folders: [kept, met, half], path: '/p/Heart.xmpuzzle', name: 'Heart', problem: 'B1' },
        f,
      );
      const items = await listItems(f, rescue, links);
      expect(items.map((i) => i.title).sort()).toEqual([
        'Paused sliding solve of Heart.xmpuzzle, B1, in Efficiency mode',
        'Paused sliding solve of Heart.xmpuzzle, B1, kept with Efficiency mode off',
        'Unfinished carrying on in Efficiency mode of a paused sliding solve (puzzle not known)',
      ]);
      const off = items.find((i) => i.title.endsWith('kept with Efficiency mode off'));
      expect(off?.files).toEqual([join(kept, 'f1.lvl'), join(kept, 'state.bin')]);
      const mode = items.find((i) => i.title.endsWith('in Efficiency mode'));
      expect(mode?.about).toContain('searches of 2 starts');
      // the kept search deleted alone: the mode's search is one item again
      const r = await deleteItem(off?.id ?? '', f, rescue, links, never);
      expect(r.ok).toBe(true);
      expect(existsSync(kept)).toBe(false);
      expect(existsSync(met) && existsSync(half)).toBe(true);
      const left = await listItems(f, rescue, links);
      expect(left.map((i) => i.title).sort()).toEqual([
        'Paused sliding solve of Heart.xmpuzzle, B1',
        'Unfinished carrying on in Efficiency mode of a paused sliding solve (puzzle not known)',
      ]);
    },
  );

  it('names the rescue copy from its record', async () => {
    writeFileSync(rescue.file, '<puzzle/>');
    writeFileSync(
      rescue.record,
      JSON.stringify({ path: '/p/Dad.xmpuzzle', name: 'Dad', revision: 3, time: 1 }),
    );
    const [item] = await listItems(f, rescue, new CacheLinks(dir));
    expect(item).toMatchObject({
      kind: 'rescue',
      title: 'Crash recovery copy of Dad.xmpuzzle',
      puzzle: '/p/Dad.xmpuzzle',
      problem: null,
      files: [rescue.file, rescue.record],
    });
  });

  it('lists a temporary file a crash left of the rescue copy as part of its item (replace-file.ts)', async () => {
    writeFileSync(rescue.file, '<puzzle/>');
    const left = `${rescue.record}.4242.0123456789ab.tmp`;
    writeFileSync(left, '{');
    const [item] = await listItems(f, rescue, new CacheLinks(dir));
    expect(item?.files).toEqual([rescue.file, left]);
    const r = await deleteItem(item?.id ?? '', f, rescue, new CacheLinks(dir), never);
    expect(r.ok).toBe(true);
    expect(existsSync(left)).toBe(false);
  });

  it('keeps only links of folders in the folders in use, and keeps them across a restart', async () => {
    const a = search(f.slide, S1, 1);
    const links = new CacheLinks(dir);
    await links.record(
      {
        folders: [a, join(dir, 'elsewhere', S2), join(f.slide, 'slide-nothex')],
        path: null,
        name: 'X',
        problem: 'P1',
      },
      f,
    );
    const kept = JSON.parse(readFileSync(join(dir, 'cache-links.json'), 'utf8')) as {
      links: Record<string, unknown>;
    };
    expect(Object.keys(kept.links)).toEqual([`sliding/${S1}`]);
    expect((await new CacheLinks(dir).get('sliding', S1))?.name).toBe('X');
    expect(kindOf(a, f)).toBe('sliding');
    expect(kindOf(join(f.panex, P1), f)).toBe('stacking');
    expect(kindOf(join(f.panex, P1, 'state.bin'), f)).toBeNull();
  });

  it('drops the links of folders that are gone', async () => {
    const a = search(f.slide, S1, 1);
    const links = new CacheLinks(dir);
    await links.record({ folders: [a], path: null, name: 'X', problem: 'P1' }, f);
    rmSync(a, { recursive: true });
    expect(await listItems(f, rescue, links)).toEqual([]);
    search(f.slide, S1, 1);
    expect((await listItems(f, rescue, links))[0]?.title).toBe(
      'Paused sliding solve (puzzle not known)',
    );
  });
});

describe('deleting an item', () => {
  it('deletes its files and lists what is left', async () => {
    const a = search(f.slide, S1, 10);
    const b = search(f.slide, S2, 10);
    const c = search(f.panex, P1, 10);
    const links = new CacheLinks(dir);
    await links.record({ folders: [a, b], path: null, name: 'X', problem: 'P1' }, f);
    const [item] = (await listItems(f, rescue, links)).filter((i) => i.kind === 'sliding');
    const r = await deleteItem(item?.id ?? '', f, rescue, links, never);
    expect(r.ok).toBe(true);
    expect(existsSync(a) || existsSync(b)).toBe(false);
    expect(existsSync(c)).toBe(true);
    expect(r.ok && r.items.map((i) => i.kind)).toEqual(['stacking']);
  });

  it('refuses a search while a solve runs, but not the rescue copy', async () => {
    const a = search(f.slide, S1, 10);
    writeFileSync(rescue.file, 'x');
    const links = new CacheLinks(dir);
    const items = await listItems(f, rescue, links);
    const solving = (): Promise<boolean> => Promise.resolve(true);
    const slide = items.find((i) => i.kind === 'sliding');
    const r = await deleteItem(slide?.id ?? '', f, rescue, links, solving);
    expect(r).toMatchObject({ ok: false });
    expect(!r.ok && r.error).toContain('Pause or stop it first');
    expect(existsSync(a)).toBe(true);
    const copy = items.find((i) => i.kind === 'rescue');
    expect((await deleteItem(copy?.id ?? '', f, rescue, links, solving)).ok).toBe(true);
    expect(existsSync(rescue.file)).toBe(false);
  });

  it('refuses an id it does not list', async () => {
    search(f.slide, S1, 10);
    const r = await deleteItem(`sliding:${S2}`, f, rescue, new CacheLinks(dir), never);
    expect(r).toMatchObject({ ok: false });
    expect(existsSync(join(f.slide, S1))).toBe(true);
  });
});

describe('the offload folders (decision 0050)', () => {
  it('lists a search’s moved levels with its item, an unfinished copy said, and deletes them with it', async () => {
    const off = join(dir, 'nas', 'ShapeLogic', 'sliding');
    const earlier = join(dir, 'old-nas', 'ShapeLogic', 'sliding');
    const a = search(f.slide, S1, 100);
    const moved = search(off, S1, 1000, false);
    writeFileSync(join(moved, '000007.keys.partial'), 'x'.repeat(10));
    // another search's moved levels, whose search is gone, in a folder used before
    const orphan = search(earlier, S2, 500, false);
    // something else there is no search's
    writeFileSync(join(off, 'notes.txt'), 'mine');
    const links = new CacheLinks(dir);
    await links.record({ folders: [a], path: null, name: 'Heart', problem: 'Board 1' }, f);
    const items = await listItems(f, rescue, links, [off, earlier]);
    const mine = items.find((i) => i.title.startsWith('Paused sliding solve of Heart'));
    expect(mine?.bytes).toBe(100 + 8 + 1000 + 10);
    expect(mine?.id).toBe(`sliding:${S1}+${S1}`);
    expect(mine?.about).toContain('in the offload folder');
    expect(mine?.about).toContain('One copy there was cut short (.partial): Continue deletes it.');
    expect(mine?.files).toContain(join(moved, '000007.keys.partial'));
    const gone = items.find((i) => i.title.startsWith('Moved levels of a sliding search'));
    expect(gone?.bytes).toBe(500);
    expect(gone?.about).toContain('Nothing uses them');
    // without the offload folders, as before
    expect((await listItems(f, rescue, links)).map((i) => i.bytes)).toEqual([108]);

    const r = await deleteItem(mine?.id ?? '', f, rescue, links, never, [off, earlier]);
    expect(r.ok).toBe(true);
    expect(existsSync(a) || existsSync(moved)).toBe(false);
    expect(existsSync(orphan)).toBe(true);
    expect(existsSync(join(off, 'notes.txt'))).toBe(true);
    const r2 = await deleteItem(gone?.id ?? '', f, rescue, links, never, [off, earlier]);
    expect(r2.ok).toBe(true);
    expect(existsSync(orphan)).toBe(false);
    expect(r2.ok && r2.items).toEqual([]);
  });

  it('lists an Efficiency mode search with window levels moved as the mode’s, with them (BTSLSV07)', async () => {
    const off = join(dir, 'nas', 'ShapeLogic', 'sliding');
    // carried on in Efficiency mode from a search kept with it off, some of
    // the window's levels moved to the offload folder
    const kept = search(f.slide, S1, 10);
    const win = search(f.slide, S2, 100);
    writeFileSync(join(kept, 'state.bin'), 'BTSLSV02');
    utimesSync(join(kept, 'state.bin'), 1000, 1000);
    writeFileSync(join(win, 'state.bin'), 'BTSLSV07');
    utimesSync(join(win, 'state.bin'), 2000, 2000);
    const moved = search(off, S2, 1000, false);
    const links = new CacheLinks(dir);
    await links.record({ folders: [kept, win], path: null, name: 'Heart', problem: 'Board 1' }, f);
    const items = await listItems(f, rescue, links, [off]);
    expect(items.map((i) => i.title).sort()).toEqual([
      'Paused sliding solve of Heart, Board 1, in Efficiency mode',
      'Paused sliding solve of Heart, Board 1, kept with Efficiency mode off',
    ]);
    const mode = items.find((i) => i.title.endsWith('in Efficiency mode'));
    expect(mode?.about).toContain('in the offload folder');
    const r = await deleteItem(mode?.id ?? '', f, rescue, links, never, [off]);
    expect(r.ok).toBe(true);
    expect(existsSync(win) || existsSync(moved)).toBe(false);
    expect(existsSync(kept)).toBe(true);
  });

  it('lists nothing of an offload folder that is not there', async () => {
    search(f.slide, S1, 10);
    const items = await listItems(f, rescue, new CacheLinks(dir), [join(dir, 'unplugged')]);
    expect(items.map((i) => i.bytes)).toEqual([18]);
  });
});

describe('the start’s sweep of other files', () => {
  /** Sets a path's times this many days before `now`. */
  const age = (p: string, now: number, days: number): void => {
    const t = new Date(now - days * 24 * 60 * 60 * 1000);
    utimesSync(p, t, t);
  };

  it('deletes the other files a week old, keeps newer ones and every search', async () => {
    const now = Date.now();
    const old = search(f.slide, S1, 10, false);
    age(join(old, 'f1.lvl'), now, 30);
    age(old, now, 30);
    const saved = search(f.panex, P1, 10);
    for (const n of ['f1.lvl', 'state.bin', '']) {
      age(join(saved, n), now, 30);
    }
    writeFileSync(join(f.slide, 'state.tmp'), 'half');
    age(join(f.slide, 'state.tmp'), now, 8);
    writeFileSync(join(f.slide, 'fresh.tmp'), 'half');
    age(join(f.slide, 'fresh.tmp'), now, 6);
    // a stray folder goes by the newest change under it
    const stray = join(f.panex, 'not-a-search');
    mkdirSync(stray, { recursive: true });
    writeFileSync(join(stray, 'a'), 'x');
    writeFileSync(join(stray, 'b'), 'x');
    age(join(stray, 'a'), now, 20);
    age(stray, now, 20);
    await sweepOther(f, now);
    expect(existsSync(join(f.slide, 'state.tmp'))).toBe(false);
    expect(existsSync(join(f.slide, 'fresh.tmp'))).toBe(true);
    expect(existsSync(stray)).toBe(true);
    expect(existsSync(old) && existsSync(saved)).toBe(true);
    await sweepOther(f, now + OTHER_MAX_AGE + 1000);
    expect(existsSync(stray) || existsSync(join(f.slide, 'fresh.tmp'))).toBe(false);
    expect(existsSync(old) && existsSync(saved)).toBe(true);
  });

  it('deletes an older version’s search and a cut-short import a week old, never a lock file', async () => {
    const now = Date.now();
    const older = search(f.slide, 'search-0123456789abcdef', 10, false);
    const imported = search(f.panex, `${P1}.import`, 5);
    const lock = join(f.slide, 'solve-0123456789abcdef.lock');
    writeFileSync(lock, '');
    // a lock of a name the engine does not give (cleanup item 7.3)
    const other = [join(f.slide, 'foo.lock'), join(f.panex, 'foo.lock')];
    for (const p of other) {
      writeFileSync(p, '');
    }
    for (const p of [
      join(older, 'f1.lvl'),
      older,
      join(imported, 'f1.lvl'),
      join(imported, 'state.bin'),
      imported,
      lock,
      ...other,
    ]) {
      age(p, now, 30);
    }
    await sweepOther(f, now);
    expect(existsSync(older) || existsSync(imported)).toBe(false);
    expect(existsSync(lock)).toBe(true);
    expect(other.map((p) => existsSync(p))).toEqual([true, true]);
  });

  it('does nothing without the folders', async () => {
    await expect(sweepOther({ slide: '', panex: join(dir, 'none') })).resolves.toBeUndefined();
  });
});
