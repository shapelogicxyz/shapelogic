// SPDX-License-Identifier: GPL-3.0-or-later
//
// Continue of a paused sliding search asks one question at most
// (solver/run-questions.ts, askContinue): a plain Continue in "Cache Disk
// Full" carries the search on as it was saved, with neither "Continue as the
// Relaxed Puzzle?" nor "Carry On the Slower Search?" after it, and ticks the
// Relaxed puzzle box off again as Continue as It Was does. (In tests/unit/dom:
// it imports renderer code that names the DOM's types, so tsconfig.e2e.json
// checks it, not tsconfig.node.json.)

import { beforeEach, describe, expect, it, vi } from 'vitest';

import type { SlideFreeDisk, SolveOptions } from '../../../src/engine/api.generated.ts';
import type { ResumeAdvice } from '../../../src/renderer/solver/carry-text.ts';
import type { SlideDiskStop } from '../../../src/renderer/solver/offload-offer.ts';

const asked: string[] = [];
/** The buttons each question was asked with, by its id. */
type Shown = {
  key: string;
  label: string;
  description?: string;
  disabled?: boolean;
  default?: boolean;
};
const shown: Record<string, Shown[]> = {};
let answers: Record<string, string | null> = {};

vi.mock('../../../src/renderer/shell/dialog.ts', () => ({
  askChoice: (id: string, _title: string, _text: string, buttons: Shown[]) => {
    asked.push(id);
    shown[id] = buttons;
    return Promise.resolve(answers[id] ?? null);
  },
  tell: () => undefined,
  VIEW_LOGS: 'View Logs',
}));
vi.mock('../../../src/renderer/shell/status.ts', () => ({
  flash: () => undefined,
  reportError: (e: unknown) => {
    throw e;
  },
}));
vi.mock('../../../src/renderer/shell/settings.ts', () => ({
  chooseCacheFolder: () => Promise.resolve(false),
  chooseOffloadFolder: () => Promise.resolve(false),
  useOffloadWhenFull: () => Promise.resolve(),
}));

const { RunQuestions } = await import('../../../src/renderer/solver/run-questions.ts');
type Host = ConstructorParameters<typeof RunQuestions>[0];

const room: SlideFreeDisk = {
  helps: true,
  cuts: false,
  freesBytes: 650e9,
  needBytes: 330e9,
  roomBytes: 391e9,
  window: 3,
};

/** Board 1 stopped at move 140 for the disk, both switches offered. */
const diskStop: SlideDiskStop = {
  needBytes: 51e9,
  freeBytes: 12e9,
  byLimit: false,
  movableBytes: 80e9,
  offload: false,
  freeDisk: room,
  freeDiskRelaxed: room,
};

/** An Optimized Paths search of the board's own puzzle, the Relaxed puzzle box ticked since. */
const ticked = {
  sliding: { nested: true, optimizedPaths: true, relaxed: true },
} as unknown as SolveOptions;

const advice = (o: Partial<ResumeAdvice>): ResumeAdvice =>
  ({
    savedAs: 'full',
    fromStartAlone: false,
    carryOn: 'relaxed',
    carry: { from: [70, 70], bytes: 1e9, freeDisk: room, window: 3 },
    carryWhy: null,
    ...o,
  }) as unknown as ResumeAdvice;

function host(
  stop: SlideDiskStop | null,
  resume: ResumeAdvice | ((options: SolveOptions) => ResumeAdvice),
  free: number | null = null,
): { host: Host; relaxed: boolean[] } {
  const relaxed: boolean[] = [];
  const call = (method: string, params: { options?: SolveOptions }): Promise<unknown> => {
    if (method === 'solve.status') {
      return Promise.resolve({ progress: { searchDepth: 140 }, slideDiskStop: stop });
    }
    if (method === 'sliding.resumeAdvice') {
      return Promise.resolve(typeof resume === 'function' ? resume(params.options ?? {}) : resume);
    }
    return Promise.reject(new Error(`unexpected ${method}`));
  };
  const h = {
    store: { generation: 1, engine: { call } },
    setRelaxed: (_problem: string, on: boolean) => {
      relaxed.push(on);
      return Promise.resolve();
    },
    diskFree: () => Promise.resolve(free),
  } as unknown as Host;
  return { host: h, relaxed };
}

beforeEach(() => {
  asked.length = 0;
  answers = {};
  for (const k of Object.keys(shown)) {
    shown[k] = [];
  }
});

describe('Continue asks one question at most', () => {
  it('a plain Continue at the disk stop carries the search on as it was, the box ticked off', async () => {
    answers = { diskFull: 'plain' };
    const { host: h, relaxed } = host(diskStop, advice({}));
    const o = await new RunQuestions(h).askContinue('P1', ticked);
    expect(asked).toEqual(['diskFull']);
    expect(relaxed).toEqual([false]);
    expect(o?.sliding?.relaxed).toBe(false);
    expect(o?.sliding?.newestOnly).toBe(false);
    expect(o?.sliding?.freeDisk).toBeUndefined();
    // asked as rows: every button with its description beside it
    expect(shown.diskFull?.map((b) => b.key)).toEqual([
      'freeDisk',
      'freeDiskRelaxed',
      'plain',
      'cancel',
    ]);
    for (const b of shown.diskFull ?? []) {
      expect(b.description, b.key).toBeTruthy();
    }
  });

  it('the same from a search keeping its newest moves', async () => {
    answers = { diskFull: 'plain' };
    const { host: h, relaxed } = host(diskStop, advice({ savedAs: 'window' }));
    const o = await new RunQuestions(h).askContinue('P1', ticked);
    expect(asked).toEqual(['diskFull']);
    expect(relaxed).toEqual([false]);
    expect(o?.sliding?.relaxedFromWindow).toBeUndefined();
  });

  it('a search saved from the start alone is not asked about after the disk stop', async () => {
    answers = { diskFull: 'plain' };
    // (the switches' own advice still makes them, so the disk stop asks)
    const { host: h } = host(diskStop, (o) =>
      o.sliding?.freeDisk === true
        ? advice({})
        : advice({ fromStartAlone: true, carryOn: 'none', carry: null }),
    );
    const o = await new RunQuestions(h).askContinue('P1', {
      sliding: { nested: true, optimizedPaths: true },
    } as unknown as SolveOptions);
    expect(asked).toEqual(['diskFull']);
    expect(o).not.toBeNull();
  });

  it('without a disk stop the type changed to Relaxed is still asked, once', async () => {
    answers = { switchRelaxed: 'asItWas' };
    const { host: h, relaxed } = host(null, advice({}));
    const o = await new RunQuestions(h).askContinue('P1', ticked);
    expect(asked).toEqual(['switchRelaxed']);
    expect(relaxed).toEqual([false]);
    expect(o?.sliding?.relaxed).toBe(false);
  });

  it('a switch chosen at the disk stop is sent with no question after it', async () => {
    answers = { diskFull: 'freeDiskRelaxed' };
    const { host: h, relaxed } = host(diskStop, advice({}));
    const o = await new RunQuestions(h).askContinue('P1', ticked);
    expect(asked).toEqual(['diskFull']);
    expect(relaxed).toEqual([true]);
    expect(o?.sliding).toMatchObject({ relaxed: true, newestOnly: true, freeDisk: true });
  });
});

describe('Cache Disk Full at Continue reads the disk again', () => {
  const grayed: SlideFreeDisk = { ...room, helps: false, needBytes: 500e9 };
  const stale: SlideDiskStop = { ...diskStop, freeDisk: grayed, freeDiskRelaxed: grayed };

  it('takes the switches’ room from resumeAdvice, not the stop’s', async () => {
    answers = { diskFull: null };
    const { host: h } = host(stale, advice({}));
    await new RunQuestions(h).askContinue('P1', ticked);
    const b = shown.diskFull ?? [];
    expect(b.find((x) => x.key === 'freeDisk')?.disabled).toBeUndefined();
    expect(b.find((x) => x.key === 'freeDiskRelaxed')?.disabled).toBeUndefined();
    expect(b.find((x) => x.key === 'freeDisk')?.default).toBe(true);
  });

  it('a switch resumeAdvice no longer makes is not offered', async () => {
    answers = { diskFull: null };
    const { host: h } = host(stale, advice({ carryOn: 'none', carry: null }));
    await new RunQuestions(h).askContinue('P1', ticked);
    // nothing offered: no Cache Disk Full (the type changed is asked instead)
    expect(asked).toEqual(['switchRelaxed']);
  });

  it('makes the plain Continue the default where the next move fits now', async () => {
    answers = { diskFull: null };
    const { host: h } = host(diskStop, advice({}), 100e9);
    await new RunQuestions(h).askContinue('P1', ticked);
    const b = shown.diskFull ?? [];
    expect(b.find((x) => x.default === true)?.key).toBe('plain');
    expect(b.find((x) => x.key === 'plain')?.description).toBe(
      'Carries the search on as it is: the next move fits on the disk now.',
    );
  });

  it('Free Disk and Continue goes on as the board’s own search, the box ticked off again', async () => {
    answers = { diskFull: 'freeDisk' };
    const { host: h, relaxed } = host(diskStop, advice({}));
    const o = await new RunQuestions(h).askContinue('P1', ticked);
    expect(asked).toEqual(['diskFull']);
    expect(relaxed).toEqual([false]);
    expect(o?.sliding).toMatchObject({ relaxed: false, newestOnly: true, freeDisk: true });
  });
});
