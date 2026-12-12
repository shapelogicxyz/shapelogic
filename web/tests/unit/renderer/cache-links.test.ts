// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a window tells the main process of its running searches
// (solver/cache-links.ts; docs/PLAN_FINISHED/SLIDE-PAUSE-KEEP-WORK-PLAN.md,
// F.2), over a scripted store, solves and engine: a run told at once when
// it is launched, before its search names a folder; its folders asked for
// every half second until its search names some, then every few seconds
// while it runs (those in use, their offloaded ones too), linked to the
// puzzle when new; what it does told with its progress; each run told with
// a time no other run of the window has (`sinceOf`, which names it to an
// abort); and the run gone at its end or with the document. An assembly
// puzzle's runs are not told.

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';

import type { CacheLink, CacheRun, SlApp } from '../../../src/engine/app-bridge.ts';
import type { SolveProgress } from '../../../src/engine/api.generated.ts';
import { CacheLinker, FIRST_FOLDERS_MS } from '../../../src/renderer/solver/cache-links.ts';
import type { Solves, SolvesChange } from '../../../src/renderer/state/solves.ts';
import type { Store } from '../../../src/renderer/state/store.ts';

interface Rec {
  phase: 'none' | 'active' | 'ending';
  launched: boolean;
  progress: Partial<SolveProgress> | null;
}

let told: CacheRun[][];
let links: CacheLink[];
let records: Map<string, Rec>;
let emit: (c: SolvesChange) => void;
let searches: { folder: string; inUse: boolean; offloaded: string[] }[];
let grid: string;
let asks: number;

function linker(): CacheLinker {
  const store = {
    get snapshot() {
      return {
        grid,
        path: '/p/Fifteen.xmpuzzle',
        problems: [{ id: 'p1', name: '', label: 'Problem 1' }],
      };
    },
    generation: 1,
    subscribe: () => () => undefined,
    engine: {
      call: (method: string) => {
        expect(method).toBe('solve.searchFolders');
        asks++;
        return Promise.resolve({ folders: searches.map((s) => s.folder), searches });
      },
    },
  } as unknown as Store;
  const solves = {
    subscribe: (l: (c: SolvesChange) => void) => {
      emit = l;
      return () => undefined;
    },
    peek: (p: string) => records.get(p),
  } as unknown as Solves;
  const app = {
    tellCacheRuns: (runs: CacheRun[]) => {
      told.push(runs);
    },
    linkCacheFolders: (l: CacheLink) => {
      links.push(l);
    },
  } as unknown as SlApp;
  return new CacheLinker(store, solves, app, () => 'Fifteen');
}

/** The promises the linker's engine calls left: settled. */
const settle = async (): Promise<void> => {
  for (let i = 0; i < 5; i++) {
    await Promise.resolve();
  }
};

beforeEach(() => {
  told = [];
  links = [];
  records = new Map();
  searches = [];
  grid = 'sliding';
  asks = 0;
  vi.useFakeTimers();
  vi.setSystemTime(1_000_000);
});

afterEach(() => {
  vi.useRealTimers();
});

describe('a window’s running searches', () => {
  it('tells a run at once from its launch, its folders as its search names them, and its end', async () => {
    linker();
    records.set('p1', { phase: 'none', launched: true, progress: null });
    emit({ problem: 'p1', kind: 'launch' });
    // at once, before its search names a folder
    expect(told).toHaveLength(1);
    expect(told[0]).toEqual([
      {
        problem: 'p1',
        kind: 'sliding',
        path: '/p/Fifteen.xmpuzzle',
        name: 'Fifteen',
        problemName: 'Problem 1',
        folders: [],
        since: 1_000_000,
        usedMs: 0,
        moves: 0,
        doing: '',
      },
    ]);
    await settle();
    expect(told.at(-1)?.[0]?.folders).toEqual([]);
    // its search begun: asked again with its progress, every few seconds
    searches = [
      { folder: '/c/slide-a', inUse: true, offloaded: ['/o/slide-a'] },
      { folder: '/c/slide-old', inUse: false, offloaded: [] },
    ];
    records.set('p1', {
      phase: 'active',
      launched: false,
      progress: { usedMs: 4000, searchDepth: 3, stage: 'search', slideMove: null },
    });
    vi.setSystemTime(1_002_000);
    emit({ problem: 'p1', kind: 'progress' });
    await settle();
    // not yet asked: told with what it does
    expect(told.at(-1)?.[0]).toMatchObject({
      folders: [],
      usedMs: 4000,
      moves: 3,
      doing: '3 moves deep',
    });
    vi.setSystemTime(1_006_000);
    emit({ problem: 'p1', kind: 'progress' });
    await settle();
    expect(told.at(-1)?.[0]?.folders).toEqual(['/c/slide-a', '/o/slide-a']);
    // the new folders linked to the puzzle
    expect(links.at(-1)).toMatchObject({ path: '/p/Fifteen.xmpuzzle', problem: 'Problem 1' });
    // its end: no run
    records.set('p1', { phase: 'none', launched: false, progress: null });
    emit({ problem: 'p1', kind: 'ended' });
    expect(told.at(-1)).toEqual([]);
  });

  it('tells a run it sees under way that it did not launch, and none when the document goes', () => {
    linker();
    records.set('p1', { phase: 'active', launched: false, progress: null });
    emit({ problem: 'p1', kind: 'state' });
    expect(told.at(-1)?.map((r) => r.problem)).toEqual(['p1']);
    emit({ problem: null, kind: 'cleared' });
    expect(told.at(-1)).toEqual([]);
  });

  it('asks every half second for a run’s first folders, until its search names some', async () => {
    linker();
    records.set('p1', { phase: 'active', launched: true, progress: null });
    emit({ problem: 'p1', kind: 'launch' });
    await settle();
    const first = asks;
    // no folder named yet: asked again on its own, without progress
    await vi.advanceTimersByTimeAsync(FIRST_FOLDERS_MS);
    expect(asks).toBe(first + 1);
    await vi.advanceTimersByTimeAsync(FIRST_FOLDERS_MS);
    expect(asks).toBe(first + 2);
    expect(told.at(-1)?.[0]?.folders).toEqual([]);
    // its search began: told at once, and no longer asked so often
    searches = [{ folder: '/c/slide-a', inUse: true, offloaded: [] }];
    await vi.advanceTimersByTimeAsync(FIRST_FOLDERS_MS);
    expect(told.at(-1)?.[0]?.folders).toEqual(['/c/slide-a']);
    const named = asks;
    await vi.advanceTimersByTimeAsync(10 * FIRST_FOLDERS_MS);
    expect(asks).toBe(named);
    // its end stops the asking of a run with none
    searches = [];
    records.set('p2', { phase: 'active', launched: true, progress: null });
    emit({ problem: 'p2', kind: 'launch' });
    records.set('p2', { phase: 'none', launched: false, progress: null });
    emit({ problem: 'p2', kind: 'ended' });
    await settle();
    const ended = asks;
    await vi.advanceTimersByTimeAsync(10 * FIRST_FOLDERS_MS);
    expect(asks).toBe(ended);
  });

  it('tells each run with a time no run of the window had before, which names it to an abort', () => {
    const l = linker();
    records.set('p1', { phase: 'active', launched: true, progress: null });
    emit({ problem: 'p1', kind: 'launch' });
    const since = l.sinceOf('p1');
    expect(since).toBe(1_000_000);
    // it ends, and another of the same problem begins in the same millisecond
    records.set('p1', { phase: 'none', launched: false, progress: null });
    emit({ problem: 'p1', kind: 'ended' });
    expect(l.sinceOf('p1')).toBeUndefined();
    records.set('p1', { phase: 'active', launched: true, progress: null });
    emit({ problem: 'p1', kind: 'launch' });
    expect(l.sinceOf('p1')).toBe(1_000_001);
    expect(told.at(-1)?.[0]?.since).toBe(1_000_001);
  });

  it('tells nothing of an assembly puzzle’s runs', () => {
    grid = 'cubic';
    linker();
    records.set('p1', { phase: 'active', launched: true, progress: null });
    emit({ problem: 'p1', kind: 'launch' });
    expect(told).toEqual([]);
  });
});
