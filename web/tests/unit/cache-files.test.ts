// SPDX-License-Identifier: GPL-3.0-or-later
//
// The cache manager (src/main/cache-files.ts): the search folders and the
// rescue copy as items named after the puzzle a window linked them to,
// the saved searches of one problem's starts as one item, unfinished
// searches, what earlier versions and a cut-short import leave, and stray
// files apart, no lock file listed, every item's state, deleting by id
// (refused for a search a running solve uses, in words of its own for the
// search a running switch was made from, and for every search while a
// closed window's solves still end; a search's folders renamed to names
// no search takes up first, a deletion cut short listed as such and
// finished by the start's sweep), the listing's walks kept between updates
// for the folders no solve writes and that did not change lately, the
// links kept by folder name, and the start's sweep of stray files a week
// old, in a temporary directory.

import {
  chmodSync,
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
import { dirname, join, sep } from 'node:path';

import { afterEach, beforeEach, describe, expect, it } from 'vitest';

import {
  CacheLinks,
  deleteItem,
  kindOf,
  listItems,
  OTHER_MAX_AGE,
  sourceNamed,
  sweepOther,
  usesAny,
  WalkCache,
} from '../../src/main/cache-files.ts';
import type { InUse, RescueFiles } from '../../src/main/cache-files.ts';
import type { CacheFolders } from '../../src/main/cache-folder.ts';
import { CLOSING, IN_USE, KEPT_IN_USE } from '../../src/main/search-folders.ts';
import { STATE_WORDS } from '../../src/renderer/shell/cache-text.ts';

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
/** No running solve uses any folder. */
const noneInUse = (): Promise<InUse> => Promise.resolve({ folders: [] });

describe('the cache items', () => {
  it('lists nothing when there is nothing', async () => {
    expect(await listItems(f, rescue, new CacheLinks(dir))).toEqual([]);
  });

  it('says whether a search’s puzzle file is there, and gives its folders', async () => {
    const a = search(f.slide, S1, 100);
    const puzzle = join(dir, 'Heart.xmpuzzle');
    const links = new CacheLinks(dir);
    await links.record({ folders: [a], path: puzzle, name: 'Heart', problem: 'B1' }, f);
    const there = async (): Promise<boolean | undefined> =>
      (await listItems(f, rescue, links))[0]?.puzzleThere;
    expect(await there()).toBe(false);
    writeFileSync(puzzle, 'a puzzle');
    expect(await there()).toBe(true);
    expect((await listItems(f, rescue, links))[0]?.folders).toEqual([a]);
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
      // (no such file here)
      puzzleThere: false,
      puzzleName: null,
      problem: 'Main',
      moreFiles: 0,
      state: 'paused',
      run: null,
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
    expect(items.map((i) => i.state).sort()).toEqual(['leftover', 'leftover', 'notSaved']);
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
    expect(o?.state).toBe('leftover');
    expect(items.filter((i) => i.title.includes('import')).map((i) => i.state)).toEqual([
      'cutShort',
      'cutShort',
    ]);
    expect(items.every((i) => i.kind !== 'other')).toBe(true);
    // deleted as any item is
    const r = await deleteItem(o?.id ?? '', f, rescue, links, noneInUse);
    expect(r.ok).toBe(true);
    expect(existsSync(older)).toBe(false);
  });

  it.each(['BTSLSV06', 'BTSLSV04'])(
    'lists a search that kept every level apart from the one keeping only its newest moves, and a cut-short switch (meeting %s)',
    async (meeting) => {
      // a paused search switched to newest moves only: the one that kept
      // every level (BTSLSV02), the meeting of the new search's two ends (BTSLSV06, and BTSLSV04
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
      // the switch's search being made from another, stopped part way
      search(f.slide, 'slide-00000000000000bb.making', 5, false);
      const links = new CacheLinks(dir);
      await links.record(
        { folders: [kept, met, half], path: '/p/Heart.xmpuzzle', name: 'Heart', problem: 'B1' },
        f,
      );
      const items = await listItems(f, rescue, links);
      expect(items.map((i) => i.title).sort()).toEqual([
        'Paused sliding solve of Heart.xmpuzzle, B1, keeping only the newest moves',
        'Paused sliding solve of Heart.xmpuzzle, B1, kept with every level',
        'Unfinished switch to newest moves only of a paused sliding solve (puzzle not known)',
      ]);
      const off = items.find((i) => i.title.endsWith('kept with every level'));
      expect(off?.files).toEqual([join(kept, 'f1.lvl'), join(kept, 'state.bin')]);
      expect(off?.state).toBe('kept');
      const newest = items.find((i) => i.title.endsWith('keeping only the newest moves'));
      expect(newest?.about).toContain('searches of 2 starts');
      expect(newest?.state).toBe('paused');
      expect(items.find((i) => i.title.startsWith('Unfinished switch'))?.state).toBe('cutShort');
      // the kept search deleted alone: the new search is one item again
      const r = await deleteItem(off?.id ?? '', f, rescue, links, noneInUse);
      expect(r.ok).toBe(true);
      expect(existsSync(kept)).toBe(false);
      expect(existsSync(met) && existsSync(half)).toBe(true);
      const left = await listItems(f, rescue, links);
      expect(left.map((i) => i.title).sort()).toEqual([
        'Paused sliding solve of Heart.xmpuzzle, B1',
        'Unfinished switch to newest moves only of a paused sliding solve (puzzle not known)',
      ]);
    },
  );

  it('lists a search carried on as the relaxed puzzle’s as keeping its newest moves, and the search it was made from as deleted by itself while its state names it (BTSLSV08, 09)', async () => {
    // docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md: the full search (BTSLSV02) and the
    // search carried on from it (BTSLSV08), whose state ends with the full
    // search still to delete: a byte of 1, its key, its ends' depths, its count
    const kept = search(f.slide, S1, 10);
    const carried = search(f.slide, S2, 20);
    const state = (sig: string, source: string | null, begun = false): Buffer => {
      const body = Buffer.concat([Buffer.from(sig, 'latin1'), Buffer.alloc(40, 7)]);
      if (source === null) {
        return body;
      }
      const record = Buffer.alloc(begun ? 33 : 25);
      record[0] = begun ? 2 : 1;
      record.writeBigUInt64LE(BigInt(`0x${source.slice('slide-'.length)}`), 1);
      record.writeUInt32LE(104, 9);
      record.writeUInt32LE(104, 13);
      record.writeBigUInt64LE(140_954_178_084n, 17);
      if (begun) {
        record.writeBigUInt64LE(851_000_000_000n, 25);
      }
      return Buffer.concat([body, record]);
    };
    expect(sourceNamed(state('BTSLSV08', S1), [S1])).toBe(S1);
    expect(sourceNamed(state('BTSLSV08', S1, true), [S1])).toBe(S1);
    expect(sourceNamed(state('BTSLSV08', S1), [S3])).toBeNull();
    expect(sourceNamed(state('BTSLSV08', null), [S1])).toBeNull();
    expect(sourceNamed(Buffer.from('BTSLSV08'), [S1])).toBeNull();
    writeFileSync(join(carried, 'state.bin'), state('BTSLSV08', S1));
    const links = new CacheLinks(dir);
    await links.record(
      { folders: [kept, carried], path: '/p/Heart.xmpuzzle', name: 'Heart', problem: 'B1' },
      f,
    );
    const going =
      'Paused sliding solve of Heart.xmpuzzle, B1, the search a switch was made from, deleted by itself once the new search has made its first moves';
    let items = await listItems(f, rescue, links);
    expect(items.map((i) => i.title).sort()).toEqual([
      'Paused sliding solve of Heart.xmpuzzle, B1, keeping only the newest moves',
      going,
    ]);
    const off = items.find((i) => i.title === going);
    expect(off?.files).toEqual([join(kept, 'f1.lvl'), join(kept, 'state.bin')]);
    expect(off?.state).toBe('goes');
    expect(off?.about).toContain('Until then Abort while the new search runs goes back to it');
    // its ends met (BTSLSV09), its deletion begun: the same
    writeFileSync(join(carried, 'state.bin'), state('BTSLSV09', S1, true));
    items = await listItems(f, rescue, links);
    expect(items.map((i) => i.title)).toContain(going);
    // a state that names none (deletion refused, so kept for good): kept as before
    writeFileSync(join(carried, 'state.bin'), state('BTSLSV08', null));
    items = await listItems(f, rescue, links);
    expect(items.map((i) => i.title).sort()).toEqual([
      'Paused sliding solve of Heart.xmpuzzle, B1, keeping only the newest moves',
      'Paused sliding solve of Heart.xmpuzzle, B1, kept with every level',
    ]);
    // the full search deleted by the carried-on one: the new search alone
    rmSync(kept, { recursive: true });
    items = await listItems(f, rescue, links);
    expect(items.map((i) => i.title)).toEqual(['Paused sliding solve of Heart.xmpuzzle, B1']);
  });

  it('lists a search cut by Free Disk and Continue as the problem’s, being switched (BTSLSV10)', async () => {
    // docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, item 2: the cut state alone
    const cut = search(f.slide, S1, 10);
    writeFileSync(join(cut, 'state.bin'), 'BTSLSV10');
    const links = new CacheLinks(dir);
    await links.record(
      { folders: [cut], path: '/p/Heart.xmpuzzle', name: 'Heart', problem: 'B1' },
      f,
    );
    const switching = 'Paused sliding solve of Heart.xmpuzzle, B1, being switched';
    let items = await listItems(f, rescue, links);
    expect(items.map((i) => i.title)).toEqual([switching]);
    expect(items[0]?.about).toContain('Continue carries the switch on');
    expect(items[0]?.state).toBe('switching');
    // the switch begun: its window names the cut search as still to delete,
    // and the two stay one item, never the cut one kept apart
    const win = search(f.slide, S2, 20);
    const record = Buffer.alloc(25);
    record[0] = 1;
    record.writeBigUInt64LE(BigInt(`0x${S1.slice('slide-'.length)}`), 1);
    writeFileSync(
      join(win, 'state.bin'),
      Buffer.concat([Buffer.from('BTSLSV08', 'latin1'), Buffer.alloc(40, 7), record]),
    );
    await links.record(
      { folders: [cut, win], path: '/p/Heart.xmpuzzle', name: 'Heart', problem: 'B1' },
      f,
    );
    items = await listItems(f, rescue, links);
    expect(items.map((i) => i.title)).toEqual([switching]);
    expect(items[0]?.files).toHaveLength(4);
    // without a link: its own item, still being switched
    const lone = search(f.slide, S3, 5);
    writeFileSync(join(lone, 'state.bin'), 'BTSLSV10');
    items = await listItems(f, rescue, links);
    expect(items.map((i) => i.title)).toContain(
      'Paused sliding solve (puzzle not known), being switched',
    );
  });

  it('lists the later relaxed switch’s source, a search with a window its new search names, as deleted by itself', async () => {
    const source = search(f.slide, S1, 10);
    const made = search(f.slide, S2, 20);
    writeFileSync(join(source, 'state.bin'), 'BTSLSV07');
    const record = Buffer.alloc(29);
    record[0] = 3;
    record.writeBigUInt64LE(BigInt(`0x${S1.slice('slide-'.length)}`), 1);
    writeFileSync(
      join(made, 'state.bin'),
      Buffer.concat([Buffer.from('BTSLSV08', 'latin1'), Buffer.alloc(40, 7), record]),
    );
    const links = new CacheLinks(dir);
    await links.record(
      { folders: [source, made], path: '/p/Heart.xmpuzzle', name: 'Heart', problem: 'B1' },
      f,
    );
    const items = await listItems(f, rescue, links);
    expect(items.map((i) => [i.state, i.folders]).sort()).toEqual([
      ['goes', [source]],
      ['paused', [made]],
    ]);
    // named by none: one item, as before
    writeFileSync(join(made, 'state.bin'), 'BTSLSV08');
    expect((await listItems(f, rescue, links)).map((i) => i.folders)).toEqual([[source, made]]);
  });

  it('reads the later relaxed switch’s source, a search with a window (markers 3 and 4)', () => {
    // a byte of 3 (or 4 once begun), the key, the ends' depths, the count,
    // the window, and once begun the bytes freed
    const state = (begun: boolean): Buffer => {
      const record = Buffer.alloc(begun ? 37 : 29);
      record[0] = begun ? 4 : 3;
      record.writeBigUInt64LE(BigInt(`0x${S1.slice('slide-'.length)}`), 1);
      record.writeUInt32LE(80, 9);
      record.writeUInt32LE(80, 13);
      record.writeBigUInt64LE(1_000_000n, 17);
      record.writeUInt32LE(3, 25);
      if (begun) {
        record.writeBigUInt64LE(12_000_000_000n, 29);
      }
      return Buffer.concat([Buffer.from('BTSLSV08', 'latin1'), Buffer.alloc(40, 7), record]);
    };
    expect(sourceNamed(state(false), [S1])).toBe(S1);
    expect(sourceNamed(state(true), [S1])).toBe(S1);
    expect(sourceNamed(state(true), [S2])).toBeNull();
  });

  it('names a search whose deletion by the search carried on from it was cut short', async () => {
    // removeSearchFolder renames state.bin to state.deleting first and
    // deletes it last
    const p = search(f.slide, S1, 10, false);
    writeFileSync(join(p, 'state.deleting'), 'BTSLSV02');
    const links = new CacheLinks(dir);
    await links.record({ folders: [p], path: null, name: 'Heart', problem: 'B1' }, f);
    const items = await listItems(f, rescue, links);
    expect(items.map((i) => i.title)).toEqual(['Sliding search of Heart, B1 being deleted']);
    expect(items[0]?.about).toContain('finishes deleting it when that search is next carried on');
    expect(items[0]?.state).toBe('deleting');
    const r = await deleteItem(items[0]?.id ?? '', f, rescue, links, noneInUse);
    expect(r.ok).toBe(true);
    expect(existsSync(p)).toBe(false);
  });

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
      state: 'recovery',
    });
  });

  it('lists a temporary file a crash left of the rescue copy as part of its item (replace-file.ts)', async () => {
    writeFileSync(rescue.file, '<puzzle/>');
    const left = `${rescue.record}.4242.0123456789ab.tmp`;
    writeFileSync(left, '{');
    const [item] = await listItems(f, rescue, new CacheLinks(dir));
    expect(item?.files).toEqual([rescue.file, left]);
    const r = await deleteItem(item?.id ?? '', f, rescue, new CacheLinks(dir), noneInUse);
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

describe('every item’s state', () => {
  it('says each item’s state in words, none left without', async () => {
    const links = new CacheLinks(dir);
    const kept = search(f.slide, S1, 10);
    writeFileSync(join(kept, 'state.bin'), 'BTSLSV02');
    search(f.slide, S2, 10, false);
    const cut = search(f.slide, S3, 10);
    writeFileSync(join(cut, 'state.bin'), 'BTSLSV10');
    search(f.panex, P1, 10);
    search(f.panex, `${P1.slice(0, -2)}ff.import`, 5);
    writeFileSync(join(f.panex, 'stray.txt'), 'x');
    writeFileSync(rescue.file, 'x');
    const items = await listItems(f, rescue, links);
    expect(items.length).toBe(7);
    for (const i of items) {
      expect(STATE_WORDS[i.state].label, i.title).not.toBe('');
    }
    expect(new Set(items.map((i) => i.state))).toEqual(
      new Set(['paused', 'notSaved', 'switching', 'cutShort', 'leftover', 'recovery']),
    );
    // no item of the listing says Solving now: only a run a window tells does (cache-runs.ts)
    expect(items.every((i) => i.state !== 'solving' && i.run === null)).toBe(true);
  });
});

describe('the walks kept between updates', () => {
  it('walks again only the folders a running solve writes, those it wrote at the last listing, and new ones', async () => {
    const a = search(f.slide, S1, 10);
    const b = search(f.slide, S2, 10);
    const links = new CacheLinks(dir);
    // (nothing walked again for its recent change: the next case's; the
    // clock runs a minute ahead, or a file written in the walk's own
    // millisecond, its mtime past the walk's whole one, counts as recent)
    const cache = new WalkCache(0, () => Date.now() + 60_000);
    const list = async (fresh: boolean, used: string[]): Promise<number> => {
      const w = cache.walks(fresh, new Set(used));
      const items = await listItems(f, rescue, links, [], w);
      w.done();
      return items.reduce((n, i) => n + i.bytes, 0);
    };
    expect(await list(true, [a])).toBe(2 * (10 + 8));
    // both grow: only the one in use is seen to
    writeFileSync(join(a, 'f2.lvl'), 'x'.repeat(100));
    writeFileSync(join(b, 'f2.lvl'), 'x'.repeat(100));
    expect(await list(false, [a])).toBe(2 * (10 + 8) + 100);
    // its run ended: walked once more (its last writes), then kept
    writeFileSync(join(a, 'f3.lvl'), 'x'.repeat(1000));
    expect(await list(false, [])).toBe(2 * (10 + 8) + 1100);
    writeFileSync(join(a, 'f4.lvl'), 'x'.repeat(5));
    expect(await list(false, [])).toBe(2 * (10 + 8) + 1100);
    // a new folder is walked; Refresh walks them all
    search(f.slide, S3, 1);
    expect(await list(false, [])).toBe(3 * 8 + 10 + 10 + 1 + 1100);
    expect(await list(true, [])).toBe(3 * 8 + 10 + 10 + 1 + 1205);
  });

  it('walks again what had changed lately when it was walked (a closed window’s engine pausing, a solve of the command line)', async () => {
    const a = search(f.slide, S1, 10);
    const links = new CacheLinks(dir);
    let now = Date.now();
    const cache = new WalkCache(60_000, () => now);
    const list = async (fresh: boolean): Promise<number> => {
      const w = cache.walks(fresh, new Set());
      const items = await listItems(f, rescue, links, [], w);
      w.done();
      return items.reduce((n, i) => n + i.bytes, 0);
    };
    expect(await list(true)).toBe(18);
    // written within the minute before its walk: walked again, no solve told
    writeFileSync(join(a, 'f2.lvl'), 'x'.repeat(100));
    expect(await list(false)).toBe(118);
    writeFileSync(join(a, 'f3.lvl'), 'x'.repeat(1000));
    now += 120_000;
    expect(await list(false)).toBe(1118);
    // walked two minutes after its last change: kept from then on
    writeFileSync(join(a, 'f4.lvl'), 'x'.repeat(5));
    expect(await list(false)).toBe(1118);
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
    const r = await deleteItem(item?.id ?? '', f, rescue, links, noneInUse);
    expect(r.ok).toBe(true);
    expect(existsSync(a) || existsSync(b)).toBe(false);
    expect(existsSync(c)).toBe(true);
    expect(r.ok && r.items.map((i) => i.kind)).toEqual(['stacking']);
  });

  it('refuses only a search a running solve uses, asked just before deleting; never the rescue copy', async () => {
    const a = search(f.slide, S1, 10);
    const b = search(f.slide, S2, 10);
    writeFileSync(rescue.file, 'x');
    const links = new CacheLinks(dir);
    await links.record({ folders: [a], path: null, name: 'A', problem: 'P1' }, f);
    await links.record({ folders: [b], path: null, name: 'B', problem: 'P2' }, f);
    const items = await listItems(f, rescue, links);
    const ofA = items.find((i) => i.folders.includes(a));
    const ofB = items.find((i) => i.folders.includes(b));
    let asked = 0;
    // the solve's folder as the engine may spell it: resolved the same
    const usingA = (): Promise<InUse> => {
      asked++;
      return Promise.resolve({ folders: [`${join(a, '..', S1)}${sep}`] });
    };
    const r = await deleteItem(ofA?.id ?? '', f, rescue, links, usingA);
    expect(r).toEqual({ ok: false, error: IN_USE });
    expect(asked).toBe(1);
    expect(existsSync(a)).toBe(true);
    // another search, which no running solve uses: deleted while that solve runs
    const r2 = await deleteItem(ofB?.id ?? '', f, rescue, links, usingA);
    expect(r2.ok).toBe(true);
    expect(existsSync(b)).toBe(false);
    expect(existsSync(a)).toBe(true);
    // while a closed window's solves still end, no search; the rescue copy all the same
    const closing = (): Promise<InUse> => Promise.resolve({ refused: CLOSING });
    expect(await deleteItem(ofA?.id ?? '', f, rescue, links, closing)).toEqual({
      ok: false,
      error: CLOSING,
    });
    const copy = items.find((i) => i.kind === 'rescue');
    expect((await deleteItem(copy?.id ?? '', f, rescue, links, closing)).ok).toBe(true);
    expect(existsSync(rescue.file)).toBe(false);
    // the run gone: deleted
    expect((await deleteItem(ofA?.id ?? '', f, rescue, links, noneInUse)).ok).toBe(true);
    expect(existsSync(a)).toBe(false);
  });

  it('refuses the search a running switch was made from in words of its own', async () => {
    const kept = search(f.slide, S1, 10);
    const win = search(f.slide, S2, 20);
    writeFileSync(join(kept, 'state.bin'), 'BTSLSV02');
    writeFileSync(join(win, 'state.bin'), 'BTSLSV07');
    const links = new CacheLinks(dir);
    await links.record({ folders: [kept, win], path: null, name: 'H', problem: 'B1' }, f);
    const items = await listItems(f, rescue, links);
    const k = items.find((i) => i.state === 'kept');
    const using = (): Promise<InUse> => Promise.resolve({ folders: [kept, win] });
    expect(await deleteItem(k?.id ?? '', f, rescue, links, using)).toEqual({
      ok: false,
      error: KEPT_IN_USE,
    });
    expect(existsSync(kept)).toBe(true);
  });

  it('renames a search’s folders before deleting them, and changes nothing when it cannot', async () => {
    const a = search(f.slide, S1, 10);
    const links = new CacheLinks(dir);
    const [item] = await listItems(f, rescue, links);
    // a folder that cannot be renamed (its folder read-only here; on
    // Windows, a file in it held open): nothing deleted, nothing renamed
    chmodSync(f.slide, 0o555);
    try {
      const r = await deleteItem(item?.id ?? '', f, rescue, links, noneInUse);
      expect(r).toMatchObject({ ok: false });
      expect(!r.ok && r.error).toContain('It could not be deleted');
      expect(readdirSync(f.slide)).toEqual([S1]);
      expect(existsSync(join(a, 'state.bin'))).toBe(true);
    } finally {
      chmodSync(f.slide, 0o755);
    }
    const r = await deleteItem(item?.id ?? '', f, rescue, links, noneInUse);
    expect(r.ok).toBe(true);
    expect(readdirSync(f.slide)).toEqual([]);
  });

  it('compares folders in use by their resolved paths', () => {
    expect(usesAny(['/a/b'], ['/a/b/'])).toBe(true);
    expect(usesAny(['/a/b'], ['/a/c/../b'])).toBe(true);
    expect(usesAny(['/a/b'], ['/a/bc'])).toBe(false);
    expect(usesAny([], ['/a/b'])).toBe(false);
  });

  it('refuses an id it does not list', async () => {
    search(f.slide, S1, 10);
    const r = await deleteItem(`sliding:${S2}`, f, rescue, new CacheLinks(dir), noneInUse);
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
    expect(gone?.about).toContain('whose search is no longer in the cache folder');
    // without the offload folders, as before
    expect((await listItems(f, rescue, links)).map((i) => i.bytes)).toEqual([108]);

    const r = await deleteItem(mine?.id ?? '', f, rescue, links, noneInUse, [off, earlier]);
    expect(r.ok).toBe(true);
    expect(existsSync(a) || existsSync(moved)).toBe(false);
    expect(existsSync(orphan)).toBe(true);
    expect(existsSync(join(off, 'notes.txt'))).toBe(true);
    const r2 = await deleteItem(gone?.id ?? '', f, rescue, links, noneInUse, [off, earlier]);
    expect(r2.ok).toBe(true);
    expect(existsSync(orphan)).toBe(false);
    expect(r2.ok && r2.items).toEqual([]);
  });

  it('lists a search keeping its newest moves with window levels moved, with them (BTSLSV07)', async () => {
    const off = join(dir, 'nas', 'ShapeLogic', 'sliding');
    // switched to newest moves only from a search that kept every level, some of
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
      'Paused sliding solve of Heart, Board 1, keeping only the newest moves',
      'Paused sliding solve of Heart, Board 1, kept with every level',
    ]);
    const newest = items.find((i) => i.title.endsWith('keeping only the newest moves'));
    expect(newest?.about).toContain('in the offload folder');
    const r = await deleteItem(newest?.id ?? '', f, rescue, links, noneInUse, [off]);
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

describe('a deletion cut short', () => {
  it('is listed under its search’s name as being deleted, its folders everywhere one item, and deleted', async () => {
    const off = join(dir, 'off', 'sliding');
    const a = search(f.slide, S1, 10);
    const links = new CacheLinks(dir);
    await links.record(
      { folders: [a], path: '/p/Heart.xmpuzzle', name: 'Heart', problem: 'B1' },
      f,
    );
    // what a deletion here left when the app stopped: its folders renamed
    rmSync(a, { recursive: true });
    const left = search(f.slide, `deleting-${S1}-0123abcd`, 10);
    const away = search(off, `deleting-${S1}-0123abcd`, 30, false);
    const items = await listItems(f, rescue, links, [off]);
    expect(items).toHaveLength(1);
    expect(items[0]).toMatchObject({
      title: 'Sliding search of Heart.xmpuzzle, B1 being deleted',
      state: 'deleting',
      folders: [left, away],
      bytes: 10 + 8 + 30,
    });
    expect(items[0]?.about).toContain('no search takes them up');
    // its link kept while it is there
    expect((await listItems(f, rescue, links, [off]))[0]?.problem).toBe('B1');
    const r = await deleteItem(items[0]?.id ?? '', f, rescue, links, noneInUse, [off]);
    expect(r).toEqual({ ok: true, items: [] });
    expect(existsSync(left) || existsSync(away)).toBe(false);
  });

  it('is finished by the start’s sweep, however new, there and in the offload folders', async () => {
    const off = join(dir, 'off', 'sliding');
    const left = search(f.slide, `deleting-${S1}-0123abcd`, 10);
    const away = search(off, `deleting-${S1}-0123abcd`, 30, false);
    const kept = search(off, S2, 30, false);
    await sweepOther(f, Date.now(), OTHER_MAX_AGE, [off]);
    expect(existsSync(left) || existsSync(away)).toBe(false);
    expect(existsSync(kept)).toBe(true);
  });
});

describe('macOS’s AppleDouble files (._<name>)', () => {
  /** An AppleDouble file as macOS writes one on a FAT or network drive: its header, padded to 4096 bytes. */
  const appleDouble = (p: string): string => {
    const head = Buffer.concat([
      Buffer.from([0x00, 0x05, 0x16, 0x07, 0x00, 0x02, 0x00, 0x00]),
      Buffer.from('Mac OS X        '),
    ]);
    mkdirSync(dirname(p), { recursive: true });
    writeFileSync(p, Buffer.concat([head, Buffer.alloc(4096 - head.length)]));
    return p;
  };

  it('lists none: each goes with its search’s item, uncounted beside it, counted but not listed in it', async () => {
    const a = search(f.slide, S1, 10);
    const beside = appleDouble(join(f.slide, `._${S1}`));
    const inside = appleDouble(join(a, '._f1.lvl'));
    const p = search(f.panex, P1, 10);
    const besideP = appleDouble(join(f.panex, `._${P1}`));
    const links = new CacheLinks(dir);
    await links.record({ folders: [a], path: null, name: 'Heart', problem: 'Board 1' }, f);
    const items = await listItems(f, rescue, links);
    expect(items.map((i) => i.kind).sort()).toEqual(['sliding', 'stacking']);
    const mine = items.find((i) => i.kind === 'sliding');
    expect(mine?.id).toBe(`sliding:${S1}`);
    expect(mine?.files).toEqual([join(a, 'f1.lvl'), join(a, 'state.bin')]);
    expect(mine?.bytes).toBe(10 + 8 + 4096);

    const r = await deleteItem(mine?.id ?? '', f, rescue, links, noneInUse);
    expect(r.ok).toBe(true);
    expect([a, beside, inside].map((x) => existsSync(x))).toEqual([false, false, false]);
    expect(existsSync(p) && existsSync(besideP)).toBe(true);
  });

  it('goes with an other item’s file; a file so named that is not one is an other file', async () => {
    mkdirSync(f.slide, { recursive: true });
    writeFileSync(join(f.slide, 'notes.txt'), 'mine');
    const double = appleDouble(join(f.slide, '._notes.txt'));
    const fake = join(f.slide, '._mine');
    writeFileSync(fake, 'not macOS’s');
    const items = await listItems(f, rescue, new CacheLinks(dir));
    expect(items.map((i) => i.files)).toEqual([[fake, join(f.slide, 'notes.txt')]]);
    const r = await deleteItem(items[0]?.id ?? '', f, rescue, new CacheLinks(dir), noneInUse);
    expect(r.ok).toBe(true);
    expect(existsSync(double) || existsSync(fake)).toBe(false);
  });

  it('lists none whose file is gone, and the start’s sweep deletes those at once, there and in the offload folders', async () => {
    const off = join(dir, 'nas', 'ShapeLogic', 'sliding');
    const a = search(f.slide, S1, 10);
    const kept = appleDouble(join(f.slide, `._${S1}`));
    const gone = appleDouble(join(f.slide, `._${S2}`));
    const goneP = appleDouble(join(f.panex, `._${P1}`));
    mkdirSync(off, { recursive: true });
    const goneOff = appleDouble(join(off, `._${S3}`));
    const fake = join(f.slide, `._${S3}`);
    writeFileSync(fake, 'not macOS’s');
    const links = new CacheLinks(dir);
    const items = await listItems(f, rescue, links, [off]);
    expect(items.map((i) => i.title).sort()).toEqual([
      'Other files in the sliding search folder',
      'Paused sliding solve (puzzle not known)',
    ]);
    await sweepOther(f, Date.now(), OTHER_MAX_AGE, [off]);
    expect([gone, goneP, goneOff].map((x) => existsSync(x))).toEqual([false, false, false]);
    expect([a, kept, fake].map((x) => existsSync(x))).toEqual([true, true, true]);
  });

  it('goes with a search’s moved levels in an offload folder', async () => {
    const off = join(dir, 'nas', 'ShapeLogic', 'sliding');
    const a = search(f.slide, S1, 100);
    const moved = search(off, S1, 1000, false);
    const double = appleDouble(join(off, `._${S1}`));
    const inside = appleDouble(join(moved, '._f1.lvl'));
    const links = new CacheLinks(dir);
    const [mine] = await listItems(f, rescue, links, [off]);
    expect(mine?.files).not.toContain(inside);
    const r = await deleteItem(mine?.id ?? '', f, rescue, links, noneInUse, [off]);
    expect(r.ok).toBe(true);
    expect([a, moved, double].map((x) => existsSync(x))).toEqual([false, false, false]);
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
