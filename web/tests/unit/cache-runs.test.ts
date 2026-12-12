// SPDX-License-Identifier: GPL-3.0-or-later
//
// The running searches in the cache manager (src/main/cache-runs.ts;
// docs/PLAN_FINISHED/SLIDE-PAUSE-KEEP-WORK-PLAN.md, F.2 and audit A): the
// runs each window tells, kept by window, a change said, forgotten as its
// page goes and kept as ending while a closed window's engine ends; the
// abort asked of a window, its answer, none within the grace, or the window
// gone; what the engines say their runs use, failing closed; a run's one
// item, of the items its folders are (Solving now, first, named after the
// run, by an id that names that very run, the asking window's or
// another's, with no files before its search wrote one, the folders its
// engine names too), the saved search a switch carried it on from an item
// of its own that it holds, an item no run is known to use saying whether
// the engines said so; and Abort and Delete, which aborts that very run
// before deleting what it leaves but a saved search the abort kept, and
// leaves the files of a run that did not end.

import { afterEach, describe, expect, it, vi } from 'vitest';

import type { CacheDeleteResult, CacheItem, CacheRun } from '../../src/engine/app-bridge.ts';
import {
  abortAndDelete,
  askEngines,
  CacheRuns,
  dropHalfBuilt,
  HalfBuiltCache,
  halfBuiltAsked,
  inUseOf,
  PAUSE_FIRST,
  runId,
  withRuns,
} from '../../src/main/cache-runs.ts';
import type {
  AbortDelete,
  AskOutcome,
  DropHalfBuilt,
  EngineAsk,
  RunUse,
} from '../../src/main/cache-runs.ts';
import { CLOSING, IN_USE, UNANSWERED } from '../../src/main/search-folders.ts';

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
  it('keeps each window’s runs, the last told, and forgets a window’s as its page goes', () => {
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
    // a page that reloads: told again by the new page
    runs.forget(2);
    expect(runs.all()).toEqual([]);
    expect(runs.ending()).toEqual([]);
  });

  it('says a change of the runs or their folders, not of their progress', () => {
    let changes = 0;
    const runs = new CacheRuns(() => {
      changes++;
    });
    runs.tell(1, [run()]);
    expect(changes).toBe(1);
    // progress only: no change
    runs.tell(1, [run({ usedMs: 5000, moves: 3, doing: '3 moves deep' })]);
    expect(changes).toBe(1);
    // its search named its folder
    runs.tell(1, [run({ folders: ['/c/sliding/slide-a'] })]);
    expect(changes).toBe(2);
    // a later run of the problem (another since) is another run
    runs.tell(1, [run({ since: 2000, folders: ['/c/sliding/slide-a'] })]);
    expect(changes).toBe(3);
    runs.forget(1);
    expect(changes).toBe(4);
    runs.forget(1);
    expect(changes).toBe(4);
  });

  it('keeps a closed window’s runs as ending until its engine has ended', () => {
    let changes = 0;
    const runs = new CacheRuns(() => {
      changes++;
    });
    runs.tell(1, [run({ folders: ['/c/sliding/slide-a'] })]);
    runs.close(1);
    expect(runs.all()).toEqual([]);
    expect(runs.ending().map((r) => [r.window, r.problem])).toEqual([[1, 'p1']]);
    // its folders still walked again at each update
    expect(runs.folders()).toEqual(new Set(['/c/sliding/slide-a']));
    runs.ended(1);
    expect(runs.ending()).toEqual([]);
    expect(runs.folders()).toEqual(new Set());
    expect(changes).toBe(4);
    // a window with no run closes without a word
    runs.close(2);
    runs.ended(2);
    expect(changes).toBe(4);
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
    runs.answer(2, tokens[0] ?? 0, 'ended');
    runs.answer(1, tokens[0] ?? 0, 'ended');
    expect(await first).toBe('ended');
    const second = runs.ask(1, post, 10_000);
    vi.advanceTimersByTime(10_000);
    expect(await second).toBe('timeout');
    // a late answer changes nothing
    runs.answer(1, tokens[1] ?? 0, 'ended');
    const third = runs.ask(1, post, 10_000);
    runs.forget(1);
    expect(await third).toBe('lost');
    const fourth = runs.ask(1, post, 10_000);
    runs.close(1);
    expect(await fourth).toBe('lost');
    // a window that is gone cannot be asked
    expect(await runs.ask(3, () => false, 10_000)).toBe('lost');
    // the window runs no such run
    const fifth = runs.ask(1, post, 10_000);
    runs.answer(1, tokens.at(-1) ?? 0, 'gone');
    expect(await fifth).toBe('gone');
    expect(new Set(tokens).size).toBe(tokens.length);
  });
});

describe('what the engines say their runs use', () => {
  /** An engine with a solve of p1 using slide-a (and its offload folder), p2 using none. */
  const engine = (over: Partial<EngineAsk> = {}): EngineAsk => ({
    running: true,
    document: () =>
      Promise.resolve({
        solving: true,
        path: '/puzzles/Fifteen.xmpuzzle',
        problems: [
          { id: 'p1', name: '', label: 'Problem 1' },
          { id: 'p2', name: 'Other', label: 'Problem 2' },
        ],
      }),
    searchFolders: (problem) =>
      Promise.resolve(
        problem === 'p1'
          ? [
              { folder: '/c/sliding/slide-a', inUse: true, offloaded: ['/o/sliding/slide-a'] },
              { folder: '/c/sliding/slide-old', inUse: false, offloaded: [] },
            ]
          : [{ folder: '/c/sliding/slide-b', inUse: false, offloaded: [] }],
      ),
    ...over,
  });

  it('names each running problem’s folders in use, with their offload folders', async () => {
    const idle = engine({
      document: () => Promise.resolve({ solving: false, path: null, problems: [] }),
    });
    const down = engine({ running: false, document: () => Promise.reject(new Error('gone')) });
    const use = await askEngines(
      () =>
        new Map([
          [1, engine()],
          [2, idle],
          [3, down],
        ]),
      () => 0,
    );
    expect(use).toEqual({
      runs: [
        {
          window: 1,
          problem: 'p1',
          folders: ['/c/sliding/slide-a', '/o/sliding/slide-a'],
          puzzle: 'Fifteen.xmpuzzle',
          problemName: 'Problem 1',
        },
      ],
    });
    expect(inUseOf(use)).toEqual({ folders: ['/c/sliding/slide-a', '/o/sliding/slide-a'] });
  });

  it('fails closed: an engine that does not answer, a window closing, a closed window’s engine ending', async () => {
    const failing = engine({ searchFolders: () => Promise.reject(new Error('timeout')) });
    expect(
      await askEngines(
        () => new Map([[1, failing]]),
        () => 0,
      ),
    ).toEqual({
      refused: UNANSWERED,
    });
    expect(
      await askEngines(
        () => new Map([[1, engine()]]),
        () => 1,
      ),
    ).toEqual({
      refused: CLOSING,
    });
    // a window closes while its engine is asked: read again after the answers
    let closing = 0;
    const hosts = new Map([[1, engine()]]);
    const closes = engine({
      document: async () => {
        hosts.delete(2);
        closing = 1;
        return engine().document();
      },
    });
    hosts.set(2, closes);
    expect(
      await askEngines(
        () => new Map(hosts),
        () => closing,
      ),
    ).toEqual({ refused: CLOSING });
    // a window gone with no engine ending yet counts the same
    const gone = new Map([
      [1, engine()],
      [2, engine()],
    ]);
    const vanishing = engine({
      document: async () => {
        gone.delete(1);
        return engine().document();
      },
    });
    gone.set(2, vanishing);
    expect(
      await askEngines(
        () => new Map(gone),
        () => 0,
      ),
    ).toEqual({ refused: CLOSING });
    expect(inUseOf({ refused: CLOSING })).toEqual({ refused: CLOSING });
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
    expect(listed.map((i) => i.id)).toEqual([
      runId(1, 'p1', 1000),
      'sliding:slide-z',
      'rescue:copy',
    ]);
    expect(listed[0]).toMatchObject({
      id: 'run:1/p1@1000',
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
    expect(listed.map((i) => i.id)).toEqual(['run:1/p2@5000', 'run:1/p1@1000', 'sliding:slide-z']);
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
    expect(later[0]).toMatchObject({ id: 'run:1/p2@5000', bytes: 100, run: { starting: false } });
    // a later run of a problem by the same id (another document's) has another id
    const other = withRuns([], [{ ...fresh, since: 9000 }], 1);
    expect(other[0]?.id).toBe('run:1/p2@9000');
  });

  it('takes the folders its engine names in use too, before its window told them', () => {
    const fresh = { ...run({ since: 5000 }), window: 1 };
    const use: RunUse = {
      runs: [
        {
          window: 1,
          problem: 'p1',
          folders: ['/c/sliding/slide-q'],
          puzzle: 'Fifteen.xmpuzzle',
          problemName: 'Main',
        },
      ],
    };
    const listed = withRuns(
      [item('sliding:slide-q', ['/c/sliding/slide-q'], { state: 'notSaved', title: 'Unfinished' })],
      [fresh],
      1,
      use,
    );
    expect(listed.map((i) => [i.id, i.state])).toEqual([['run:1/p1@5000', 'solving']]);
    expect(listed[0]?.folders).toEqual(['/c/sliding/slide-q']);
  });

  it('marks a folder an engine names in use whose run no window told yet as Solving now, with no buttons to abort it', () => {
    const use: RunUse = {
      runs: [
        {
          window: 3,
          problem: 'p7',
          folders: ['/c/sliding/slide-q'],
          puzzle: null,
          problemName: 'Main',
        },
      ],
    };
    const [it0] = withRuns(
      [item('sliding:slide-q', ['/c/sliding/slide-q'], { state: 'notSaved' })],
      [],
      1,
      use,
    );
    expect(it0).toMatchObject({
      id: 'inuse:3/p7',
      state: 'solving',
      run: null,
      title: 'Sliding solve of an unsaved puzzle, Main',
      folders: ['/c/sliding/slide-q'],
    });
    expect(it0?.about).toContain('A solve is running on this search in another window');
  });

  it('keeps the search a switch carried it on from as an item of its own, held by the run', () => {
    const items = [
      item('sliding:slide-w', ['/c/sliding/slide-w'], { state: 'paused', bytes: 10 }),
      item('sliding:slide-a', ['/c/sliding/slide-a'], { state: 'kept', bytes: 900 }),
      item('sliding:slide-z', ['/c/sliding/slide-z']),
    ];
    const switching = {
      ...run({ folders: ['/c/sliding/slide-w', '/c/sliding/slide-a'] }),
      window: 1,
    };
    const listed = withRuns(items, [switching], 2);
    expect(listed.map((i) => [i.id, i.state])).toEqual([
      ['run:1/p1@1000', 'solving'],
      ['sliding:slide-a', 'kept'],
      ['sliding:slide-z', 'paused'],
    ]);
    // the run's line is the search it writes alone
    expect(listed[0]).toMatchObject({ bytes: 10, folders: ['/c/sliding/slide-w'] });
    expect(listed[1]?.heldBy).toMatchObject({ window: 1, problem: 'p1', since: 1000, here: false });
    expect(listed[1]?.about).toContain('nor by its Abort and Delete');
    // Deleted soon too
    const goes = withRuns(
      [item('sliding:slide-a', ['/c/sliding/slide-a'], { state: 'goes' })],
      [switching],
      1,
    );
    expect(goes.map((i) => [i.state, i.heldBy?.problem])).toEqual([
      ['solving', undefined],
      ['goes', 'p1'],
    ]);
  });

  it('holds the problem’s saved searches beside a switch’s .making folder, as Kept', () => {
    const switching = {
      ...run({ folders: ['/c/sliding/slide-w.making', '/c/sliding/slide-a'] }),
      window: 1,
    };
    const listed = withRuns(
      [
        item('sliding:slide-w.making', ['/c/sliding/slide-w.making'], { state: 'cutShort' }),
        item('sliding:slide-a', ['/c/sliding/slide-a'], { state: 'paused' }),
      ],
      [switching],
      1,
    );
    expect(listed.map((i) => [i.id, i.state])).toEqual([
      ['run:1/p1@1000', 'solving'],
      ['sliding:slide-a', 'kept'],
    ]);
    expect(listed[0]?.folders).toEqual(['/c/sliding/slide-w.making']);
    // without the switch a paused search the run uses is its own: merged
    const own = withRuns(
      [item('sliding:slide-a', ['/c/sliding/slide-a'], { state: 'paused' })],
      [{ ...run({ folders: ['/c/sliding/slide-a'] }), window: 1 }],
      1,
    );
    expect(own.map((i) => i.state)).toEqual(['solving']);
  });

  it('says of a closed window’s run that its engine pauses it', () => {
    const closed = { ...run({ folders: ['/c/sliding/slide-a'] }), window: 4 };
    const [it0] = withRuns(
      [item('sliding:slide-a', ['/c/sliding/slide-a'], { state: 'notSaved' })],
      [],
      1,
      { refused: CLOSING },
      [closed],
    );
    expect(it0?.state).toBe('pausing');
    expect(it0?.about).toContain('Its window closed while its solve ran');
  });

  it('says an item no run is known to use is unused only when every engine said so', () => {
    const items = [
      item('sliding:slide-n', ['/c/sliding/slide-n'], { state: 'notSaved', about: 'Never saved.' }),
      item('sliding:slide-p', ['/c/sliding/slide-p'], { about: 'Paused.' }),
    ];
    const checked = withRuns(items, [], 1, { runs: [] });
    expect(checked[0]?.about).toBe(
      'Never saved. No running solve uses it (every window’s engine was asked as this list was made): deleting it is safe.',
    );
    expect(checked[1]?.about).toBe('Paused.');
    const unknown = withRuns(items, [], 1, { refused: UNANSWERED });
    expect(unknown[0]?.about).toContain('Whether a running solve uses it could not be asked');
    expect(unknown[0]?.about).not.toContain('safe');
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
  /**
   * A cache folder of items; a run of window 1 writes slide-a (its own
   * search) and slide-b (its moved levels), and with `kept` holds slide-k,
   * the saved search a switch carried it on from, until aborted. The abort
   * (`outcome`) deletes slide-a, as the engine's does; slide-b is left for
   * the main process to delete; a kept source stays, as the Solver's Abort
   * leaves it.
   */
  function harness(
    outcome: AskOutcome,
    kept = false,
  ): {
    h: AbortDelete;
    calls: string[];
    disk: CacheItem[];
  } {
    const calls: string[] = [];
    let running = true;
    let disk: CacheItem[] = [
      item('sliding:slide-a', ['/c/sliding/slide-a'], { state: 'notSaved' }),
      item('sliding:slide-b', ['/o/sliding/slide-b'], { state: 'leftover' }),
      ...(kept ? [item('sliding:slide-k', ['/c/sliding/slide-k'], { state: 'kept' })] : []),
      item('sliding:slide-z', ['/c/sliding/slide-z']),
    ];
    const r = {
      ...run({
        folders: [
          '/c/sliding/slide-a',
          '/o/sliding/slide-b',
          ...(kept ? ['/c/sliding/slide-k'] : []),
        ],
      }),
      window: 1,
    };
    const h: AbortDelete = {
      list: () => Promise.resolve(withRuns(disk, running ? [r] : [], 2)),
      abort: (x) => {
        calls.push(`abort ${String(x.window)} ${x.problem} ${String(x.since)}`);
        if (outcome === 'ended') {
          running = false;
          // the engine's abort deletes the run's search; a kept source becomes the problem's paused search
          disk = disk
            .filter((i) => i.id !== 'sliding:slide-a')
            .map((i) => (i.id === 'sliding:slide-k' ? { ...i, state: 'paused' } : i));
        }
        return Promise.resolve(outcome);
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

  it('aborts that very run in its window, then deletes what it left', async () => {
    const t = harness('ended');
    const res = await abortAndDelete('run:1/p1@1000', t.h);
    expect(t.calls).toEqual(['abort 1 p1 1000', 'remove sliding:slide-b']);
    expect(res).toMatchObject({ ok: true });
    expect(res.ok && res.items.map((i) => i.id)).toEqual(['sliding:slide-z']);
    expect(t.disk.map((i) => i.id)).toEqual(['sliding:slide-z']);
  });

  it('keeps the saved search a switch carried the run on from, the solve paused on it', async () => {
    const t = harness('ended', true);
    const listed = await t.h.list();
    expect(listed.map((i) => [i.id, i.state])).toEqual([
      ['run:1/p1@1000', 'solving'],
      ['sliding:slide-k', 'kept'],
      ['sliding:slide-z', 'paused'],
    ]);
    const res = await abortAndDelete('run:1/p1@1000', t.h);
    expect(t.calls).toEqual(['abort 1 p1 1000', 'remove sliding:slide-b']);
    expect(res.ok && res.items.map((i) => [i.id, i.state])).toEqual([
      ['sliding:slide-k', 'paused'],
      ['sliding:slide-z', 'paused'],
    ]);
  });

  it('leaves the files of a run that did not end within the grace, and says the abort goes on', async () => {
    const t = harness('timeout');
    const res = await abortAndDelete('run:1/p1@1000', t.h);
    expect(t.calls).toEqual(['abort 1 p1 1000']);
    expect(res).toEqual({
      ok: false,
      error:
        'The solve of Fifteen.xmpuzzle, Main is being aborted in its window, but had not ended within 10 seconds, so its files are kept for now. The abort deletes its search as it ends; whatever it leaves is listed here then, and can be deleted from there.',
    });
    expect(t.disk).toHaveLength(3);
  });

  it('deletes nothing when the window runs no such run any more, or went before it answered', async () => {
    for (const [outcome, words] of [
      ['gone', 'was no longer running as it was listed'],
      ['lost', 'closed or reloaded before it answered'],
    ] as const) {
      const t = harness(outcome);
      const res = await abortAndDelete('run:1/p1@1000', t.h);
      expect(t.calls).toEqual(['abort 1 p1 1000']);
      expect(res).toEqual({ ok: false, error: expect.stringContaining(words) as unknown });
      expect(t.disk).toHaveLength(3);
    }
  });

  it('refuses a run’s id that names another run of its problem, and says an item that went', async () => {
    const t = harness('ended');
    // the run listed began at 1000: one of the same problem begun later is not it
    expect(await abortAndDelete('run:1/p1@999', t.h)).toEqual({
      ok: false,
      error: expect.stringContaining('That solve is no longer running as it was listed') as unknown,
    });
    expect(await abortAndDelete('run:1/p9@1000', t.h)).toEqual({
      ok: false,
      error: expect.stringContaining('nothing was aborted or deleted') as unknown,
    });
    expect(await abortAndDelete('sliding:slide-q', t.h)).toEqual({
      ok: false,
      error: expect.stringContaining('It is not there any more') as unknown,
    });
    expect(t.calls).toEqual([]);
  });

  it('refuses what a solve uses again after the abort', async () => {
    const t = harness('ended');
    const again = { ...run({ problem: 'p2', folders: ['/o/sliding/slide-b'] }), window: 3 };
    const list = t.h.list.bind(t.h);
    let n = 0;
    t.h.list = async () => (n++ === 0 ? list() : withRuns(t.disk, [again], 2));
    expect(await abortAndDelete('run:1/p1@1000', t.h)).toEqual({ ok: false, error: IN_USE });
    expect(t.calls).toEqual(['abort 1 p1 1000']);
  });

  it('deletes an item no run uses as Delete does', async () => {
    const t = harness('ended');
    const res = await abortAndDelete('sliding:slide-z', t.h);
    expect(t.calls).toEqual(['remove sliding:slide-z']);
    expect(res.ok).toBe(true);
  });
});

describe('the half-built move of a paused search (D.8)', () => {
  const half = (folder: string, move = 179, bytes = 23e9) => ({ folder, move, bytes });

  it('asks an engine per search folder of the paused sliding searches, and asks again only what changed', async () => {
    const asked: string[] = [];
    const ask = (folder: string) => {
      asked.push(folder);
      return Promise.resolve(folder.endsWith('slide-a') ? half(folder) : null);
    };
    const cache = new HalfBuiltCache();
    const items = [
      item('a', ['/c/sliding/slide-a', '/c/other/levels-a']),
      item('b', ['/c/sliding/slide-b']),
      // a running search, one a run holds, a stacking search, the rescue copy: never asked
      item('r', ['/c/sliding/slide-r'], {
        state: 'solving',
        run: {
          window: 1,
          here: true,
          problem: 'p1',
          puzzle: 'F',
          problemName: 'Main',
          starting: false,
          since: 1,
          usedMs: 0,
          moves: 0,
          doing: '',
        },
      }),
      item('h', ['/c/sliding/slide-h'], {
        state: 'kept',
        heldBy: {
          window: 1,
          here: true,
          problem: 'p1',
          puzzle: 'F',
          problemName: 'Main',
          starting: false,
          since: 1,
          usedMs: 0,
          moves: 0,
          doing: '',
        },
      }),
      item('s', ['/c/stacking/x'], { kind: 'stacking' }),
    ];
    const out = await cache.with(items, ask);
    // (a folder not named as a search's is not asked: the engine takes only those)
    expect(asked).toEqual(['/c/sliding/slide-a', '/c/sliding/slide-b']);
    expect(out.find((i) => i.id === 'a')?.halfBuilt).toEqual([half('/c/sliding/slide-a')]);
    expect(out.find((i) => i.id === 'b')?.halfBuilt).toBeUndefined();
    expect(out.find((i) => i.id === 'r')?.halfBuilt).toBeUndefined();
    expect(items.filter(halfBuiltAsked).map((i) => i.id)).toEqual(['a', 'b']);
    // the next update: nothing changed, nothing asked
    asked.length = 0;
    const again = await cache.with(items, ask);
    expect(asked).toEqual([]);
    expect(again.find((i) => i.id === 'a')?.halfBuilt).toEqual([half('/c/sliding/slide-a')]);
    // the item written since, or its folder forgotten after a drop: asked again
    await cache.with([item('a', ['/c/sliding/slide-a'], { modified: 99 })], ask);
    expect(asked).toEqual(['/c/sliding/slide-a']);
    cache.forget(['/c/sliding/slide-a']);
    await cache.with([item('a', ['/c/sliding/slide-a'], { modified: 99 })], ask);
    expect(asked).toEqual(['/c/sliding/slide-a', '/c/sliding/slide-a']);
    // an engine that does not answer: none
    const failed = await new HalfBuiltCache().with([item('a', ['/c/sliding/slide-a'])], () =>
      Promise.reject(new Error('no engine')),
    );
    expect(failed[0]?.halfBuilt).toBeUndefined();
  });

  it('asks again after an ask that failed, and keeps a true none (Audit D’s M5)', async () => {
    const cache = new HalfBuiltCache();
    const items = [item('a', ['/c/sliding/slide-a'])];
    // the engine does not answer (its window closing mid-call), or is not
    // running (main/index.ts throws then): none shown, nothing kept
    expect(
      (await cache.with(items, () => Promise.reject(new Error('disconnected'))))[0]?.halfBuilt,
    ).toBeUndefined();
    expect(
      (await cache.with(items, () => Promise.reject(new Error('The engine is not running.'))))[0]
        ?.halfBuilt,
    ).toBeUndefined();
    // the next update, the folder as it was: asked again, and told
    let asked = 0;
    const told = await cache.with(items, () => {
      asked++;
      return Promise.resolve(half('/c/sliding/slide-a'));
    });
    expect(asked).toBe(1);
    expect(told[0]?.halfBuilt).toEqual([half('/c/sliding/slide-a')]);
    // a true none is kept while the folder stands as it was
    const other = [item('b', ['/c/sliding/slide-b'])];
    await cache.with(other, () => Promise.resolve(null));
    asked = 0;
    const again = await cache.with(other, () => {
      asked++;
      return Promise.resolve(half('/c/sliding/slide-b'));
    });
    expect(asked).toBe(0);
    expect(again[0]?.halfBuilt).toBeUndefined();
  });

  it('drops it by an engine, the search kept, refused while a solve runs', async () => {
    const paused = item('a', ['/c/sliding/slide-a'], { halfBuilt: [half('/c/sliding/slide-a')] });
    const dropped: string[] = [];
    const relisted: (readonly string[])[] = [];
    const h = (items: CacheItem[], drop?: (f: string) => Promise<number>): DropHalfBuilt => ({
      list: () => Promise.resolve(items),
      drop:
        drop ??
        ((f) => {
          dropped.push(f);
          // (what the engine freed, not the listed row's bytes)
          return Promise.resolve(21e9);
        }),
      relist: (folders) => {
        relisted.push(folders);
        return Promise.resolve([{ ...paused, halfBuilt: undefined }] as CacheItem[]);
      },
    });
    const r = await dropHalfBuilt('a', h([paused]));
    expect(dropped).toEqual(['/c/sliding/slide-a']);
    expect(relisted).toEqual([['/c/sliding/slide-a']]);
    expect(r).toMatchObject({ ok: true, freedBytes: 21e9 });
    // gone meanwhile
    expect(await dropHalfBuilt('x', h([paused]))).toMatchObject({ ok: false });
    // a running search's item: pause first, nothing asked
    dropped.length = 0;
    const solving = { ...paused, state: 'solving' as const, run: null };
    expect(await dropHalfBuilt('a', h([{ ...solving, state: 'pausing' }]))).toEqual({
      ok: false,
      error: PAUSE_FIRST,
    });
    expect(dropped).toEqual([]);
    // the engine refuses (a solve of the problem runs elsewhere): pause first
    const refused = Object.assign(new Error('busy'), { errc: 'invalid_state' });
    expect(
      await dropHalfBuilt(
        'a',
        h([paused], () => Promise.reject(refused)),
      ),
    ).toEqual({
      ok: false,
      error: PAUSE_FIRST,
    });
    expect(
      await dropHalfBuilt(
        'a',
        h([paused], () => Promise.reject(new Error('disk on fire'))),
      ),
    ).toEqual({ ok: false, error: 'disk on fire' });
  });
});
