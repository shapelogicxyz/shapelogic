// SPDX-License-Identifier: GPL-3.0-or-later
//
// The running searches in the cache manager (src/main/cache-runs.ts;
// docs/PLAN_REVIEW/SLIDE-PAUSE-KEEP-WORK-PLAN.md, F.2): the runs each
// window tells, kept by window and forgotten as it closes; the abort asked
// of a window, its answer or none within the grace; a run's one item, of
// the items its folders are (Solving now, first, named after the run, the
// asking window's or another's, with no files before its search wrote
// one); and Abort and Delete, which aborts the run before deleting what it
// leaves, and leaves the files of a run that did not end.

import { afterEach, describe, expect, it, vi } from 'vitest';

import type { CacheDeleteResult, CacheItem, CacheRun } from '../../src/engine/app-bridge.ts';
import { abortAndDelete, CacheRuns, runId, withRuns } from '../../src/main/cache-runs.ts';
import type { AbortDelete } from '../../src/main/cache-runs.ts';
import { IN_USE } from '../../src/main/search-folders.ts';

afterEach(() => {
  vi.useRealTimers();
});

const run = (over: Partial<CacheRun> = {}): CacheRun => ({
  problem: 'p1',
  kind: 'sliding',
  path: '/puzzles/Fifteen.xmpuzzle',
  name: 'Fifteen',
  problemName: 'Main',
  folders: [],
  since: 1000,
  usedMs: 0,
  moves: 0,
  doing: '',
  ...over,
});

const item = (id: string, folders: string[], over: Partial<CacheItem> = {}): CacheItem => ({
  id,
  kind: 'sliding',
  title: `Paused sliding solve of ${id}`,
  about: '',
  bytes: 100,
  puzzle: null,
  puzzleThere: false,
  puzzleName: null,
  problem: null,
  created: 10,
  modified: 20,
  files: folders.map((f) => `${f}/f1.lvl`),
  moreFiles: 0,
  folders,
  state: 'paused',
  run: null,
  ...over,
});

describe('the runs the windows tell', () => {
  it('keeps each window’s runs, the last told, and forgets a window’s as it closes', () => {
    const runs = new CacheRuns();
    runs.tell(1, [run({ folders: ['/c/sliding/slide-a'] })]);
    runs.tell(2, [run({ problem: 'p2', folders: ['/c/sliding/slide-b/'] })]);
    expect(runs.all().map((r) => [r.window, r.problem])).toEqual([
      [1, 'p1'],
      [2, 'p2'],
    ]);
    // the folders resolved
    expect(runs.folders()).toEqual(new Set(['/c/sliding/slide-a', '/c/sliding/slide-b']));
    expect(runs.find(2, 'p2')?.window).toBe(2);
    expect(runs.find(1, 'p2')).toBeUndefined();
    // what a window tells replaces what it told
    runs.tell(1, []);
    expect(runs.all().map((r) => r.window)).toEqual([2]);
    runs.forget(2);
    expect(runs.all()).toEqual([]);
  });

  it('hears the asked window’s answer to an abort, or none within the grace, or the window going', async () => {
    vi.useFakeTimers();
    const runs = new CacheRuns();
    const tokens: number[] = [];
    const post = (t: number): boolean => {
      tokens.push(t);
      return true;
    };
    const first = runs.ask(1, post, 10_000);
    // another window's answer to it is not heard
    runs.answer(2, tokens[0] ?? 0, true);
    runs.answer(1, tokens[0] ?? 0, true);
    expect(await first).toBe(true);
    const second = runs.ask(1, post, 10_000);
    vi.advanceTimersByTime(10_000);
    expect(await second).toBe(false);
    // a late answer changes nothing
    runs.answer(1, tokens[1] ?? 0, true);
    const third = runs.ask(1, post, 10_000);
    runs.forget(1);
    expect(await third).toBe(false);
    // a window that is gone cannot be asked
    expect(await runs.ask(3, () => false, 10_000)).toBe(false);
    expect(new Set(tokens).size).toBe(tokens.length);
  });
});

describe('a run’s item', () => {
  const r = { ...run({ folders: ['/c/sliding/slide-a', '/c/sliding/slide-b'] }), window: 1 };

  it('is the items its folders are, merged, named after the run, Solving now and first', () => {
    const items = [
      item('sliding:slide-z', ['/c/sliding/slide-z'], { modified: 99 }),
      item('sliding:slide-a', ['/c/sliding/slide-a'], { created: 5, modified: 30 }),
      item('sliding:slide-b', ['/c/sliding/slide-b'], { bytes: 50 }),
      item('rescue:copy', ['/c/sliding/slide-a'], { kind: 'rescue' }),
    ];
    const listed = withRuns(items, [r], 1);
    expect(listed.map((i) => i.id)).toEqual([runId(1, 'p1'), 'sliding:slide-z', 'rescue:copy']);
    expect(listed[0]).toMatchObject({
      id: 'run:1/p1',
      title: 'Sliding solve of Fifteen.xmpuzzle, Main',
      state: 'solving',
      bytes: 150,
      created: 5,
      modified: 30,
      puzzle: '/puzzles/Fifteen.xmpuzzle',
      problem: 'Main',
      folders: ['/c/sliding/slide-a', '/c/sliding/slide-b'],
      files: ['/c/sliding/slide-a/f1.lvl', '/c/sliding/slide-b/f1.lvl'],
      run: { window: 1, here: true, starting: false, puzzle: 'Fifteen.xmpuzzle' },
    });
    expect(listed[0]?.about).toContain(
      'This search is running: its files are being written as it goes',
    );
    // the others keep their state
    expect(listed.slice(1).every((i) => i.state === 'paused' && i.run === null)).toBe(true);
  });

  it('says another window’s run is in another window', () => {
    const [mine] = withRuns([item('sliding:slide-a', ['/c/sliding/slide-a'])], [r], 2);
    expect(mine?.run?.here).toBe(false);
    expect(mine?.about).toContain('running in another window');
    expect(mine?.about).toContain('Show Solve brings that window forward');
  });

  it('is there from Solve on, by the same id, with no files before its search wrote one', () => {
    const fresh = { ...run({ problem: 'p2', since: 5000 }), window: 1 };
    const listed = withRuns([item('sliding:slide-z', ['/c/sliding/slide-z'])], [r, fresh], 1);
    // the newest run first
    expect(listed.map((i) => i.id)).toEqual(['run:1/p2', 'run:1/p1', 'sliding:slide-z']);
    expect(listed[0]).toMatchObject({
      state: 'solving',
      bytes: 0,
      files: [],
      folders: [],
      created: 5000,
      run: { starting: true },
    });
    expect(listed[0]?.about).toContain('has no files on the disk yet');
    // its folder made: the same id
    const later = withRuns(
      [item('sliding:slide-q', ['/c/sliding/slide-q'])],
      [{ ...fresh, folders: ['/c/sliding/slide-q'] }],
      1,
    );
    expect(later[0]).toMatchObject({ id: 'run:1/p2', bytes: 100, run: { starting: false } });
  });

  it('keeps a puzzle without a file by its name', () => {
    const [it0] = withRuns([], [{ ...run({ path: null, name: 'Untitled' }), window: 1 }], 1);
    expect(it0).toMatchObject({
      title: 'Sliding solve of Untitled, Main',
      puzzle: null,
      puzzleName: 'Untitled',
    });
  });
});

describe('Abort and Delete', () => {
  /** A cache folder of items; a run of window 1 uses slide-a and slide-b until aborted. */
  function harness(
    ends: boolean,
    keeps = false,
  ): {
    h: AbortDelete;
    calls: string[];
    disk: CacheItem[];
  } {
    const calls: string[] = [];
    let running = true;
    let disk: CacheItem[] = [
      item('sliding:slide-a', ['/c/sliding/slide-a']),
      item('sliding:slide-b', ['/c/sliding/slide-b']),
      item('sliding:slide-z', ['/c/sliding/slide-z']),
    ];
    const r = { ...run({ folders: ['/c/sliding/slide-a', '/c/sliding/slide-b'] }), window: 1 };
    const h: AbortDelete = {
      list: () => Promise.resolve(withRuns(disk, running ? [r] : [], 2)),
      abort: (x) => {
        calls.push(`abort ${String(x.window)} ${x.problem}`);
        if (ends) {
          running = false;
          // the abort deletes the search it made; a switch's source stays
          disk = disk.filter(
            (i) => i.id !== 'sliding:slide-b' && (keeps || i.id !== 'sliding:slide-a'),
          );
        }
        return Promise.resolve(ends);
      },
      remove: (id): Promise<CacheDeleteResult> => {
        calls.push(`remove ${id}`);
        disk = disk.filter((i) => i.id !== id);
        return Promise.resolve({ ok: true, items: withRuns(disk, [], 2) });
      },
      graceMs: 10_000,
    };
    return {
      h,
      calls,
      get disk() {
        return disk;
      },
    };
  }

  it('aborts the run in its window, then deletes what it left', async () => {
    const t = harness(true, true);
    const res = await abortAndDelete('run:1/p1', t.h);
    expect(t.calls).toEqual(['abort 1 p1', 'remove sliding:slide-a']);
    expect(res).toMatchObject({ ok: true });
    expect(res.ok && res.items.map((i) => i.id)).toEqual(['sliding:slide-z']);
    expect(t.disk.map((i) => i.id)).toEqual(['sliding:slide-z']);
  });

  it('deletes nothing more when the abort took it all', async () => {
    const t = harness(true);
    const res = await abortAndDelete('run:1/p1', t.h);
    expect(t.calls).toEqual(['abort 1 p1']);
    expect(res.ok && res.items.map((i) => i.id)).toEqual(['sliding:slide-z']);
  });

  it('leaves the files of a run that did not end within the grace, and says so', async () => {
    const t = harness(false);
    const res = await abortAndDelete('run:1/p1', t.h);
    expect(t.calls).toEqual(['abort 1 p1']);
    expect(res).toEqual({
      ok: false,
      error:
        "The solve of Fifteen.xmpuzzle, Main did not end within 10 seconds, so its files were left on the disk. Abort it in its window's Solver, then delete them here.",
    });
    expect(t.disk).toHaveLength(3);
  });

  it('says a run that ended meanwhile, and an item that went', async () => {
    const t = harness(true);
    expect(await abortAndDelete('run:1/p9', t.h)).toEqual({
      ok: false,
      error: expect.stringContaining('The solve ended meanwhile') as unknown,
    });
    expect(await abortAndDelete('sliding:slide-q', t.h)).toEqual({
      ok: false,
      error: expect.stringContaining('It is not there any more') as unknown,
    });
    expect(t.calls).toEqual([]);
  });

  it('refuses what a solve uses again after the abort', async () => {
    const t = harness(true, true);
    const again = { ...run({ problem: 'p2', folders: ['/c/sliding/slide-a'] }), window: 3 };
    const list = t.h.list.bind(t.h);
    let n = 0;
    t.h.list = async () => (n++ === 0 ? list() : withRuns(t.disk, [again], 2));
    expect(await abortAndDelete('run:1/p1', t.h)).toEqual({ ok: false, error: IN_USE });
    expect(t.calls).toEqual(['abort 1 p1']);
  });

  it('deletes an item no run uses as Delete does', async () => {
    const t = harness(true);
    const res = await abortAndDelete('sliding:slide-z', t.h);
    expect(t.calls).toEqual(['remove sliding:slide-z']);
    expect(res.ok).toBe(true);
  });
});
