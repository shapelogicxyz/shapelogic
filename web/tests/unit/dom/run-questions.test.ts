// SPDX-License-Identifier: GPL-3.0-or-later
//
// Continue of a paused sliding search asks one question at most
// (solver/run-questions.ts, askContinue): a plain Continue in "Cache Disk
// Full" carries the search on as it was saved, with neither "Continue as the
// Relaxed Puzzle?" nor "Carry On the Slower Search?" after it, and ticks the
// Relaxed puzzle box off again as Continue as It Was does. Options that name
// none of the paused search ask "Saved Search Found" (resumeAdvice's found):
// Continue as <Type> sets the boxes and carries it on as it was made, Start
// Over answers so, Cancel leaves it; and Solve on a problem that is not
// paused tells the saved searches it would throw away. Audit D's M10: the
// relaxed switch question names the board's own search's half-built move,
// a switch made by itself says it drops it, and an answer at the stop's
// note that cannot carry the solve on says so. (In tests/unit/dom:
// it imports renderer code that names the DOM's types, so tsconfig.e2e.json
// checks it, not tsconfig.node.json.)

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';

import type { SlideFreeDisk, SolveOptions } from '../../../src/engine/api.generated.ts';
import type { ResumeAdvice } from '../../../src/renderer/solver/carry-text.ts';
import type { SlideDiskStop } from '../../../src/renderer/solver/offload-offer.ts';
import type { FoundSearch } from '../../../src/renderer/solver/resume-text.ts';
import { DEFAULT_SLIDING } from '../../../src/renderer/solver/settings.ts';
import type { SearchOptions } from '../../../src/renderer/solver/settings.ts';

const asked: string[] = [];
const flashed: string[] = [];
/** The words each question was asked with, by its id. */
const texts: Record<string, string> = {};
/** The extras each question was asked with, by its id. */
const extras: Record<string, unknown> = {};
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
  askChoice: (id: string, _title: string, text: string, buttons: Shown[], x: unknown) => {
    asked.push(id);
    texts[id] = text;
    shown[id] = buttons;
    extras[id] = x;
    return Promise.resolve(answers[id] ?? null);
  },
  tell: () => undefined,
  VIEW_LOGS: 'View Logs',
}));
vi.mock('../../../src/renderer/shell/status.ts', () => ({
  flash: (text: string) => {
    flashed.push(text);
  },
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
const { prefs } = await import('../../../src/renderer/shell/prefs.ts');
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
    found: null,
    halfBuilt: null,
    ...o,
  }) as unknown as ResumeAdvice;

/** The options of an answer that carries the solve on (not Start Over, not canceled). */
function carried(o: SolveOptions | 'startOver' | null): SolveOptions {
  if (o === null || o === 'startOver') {
    throw new Error(`not carried on: ${String(o)}`);
  }
  return o;
}

function host(
  stop: SlideDiskStop | null,
  resume: ResumeAdvice | ((options: SolveOptions) => ResumeAdvice),
  free: number | null = null,
  tab: SearchOptions = { ...DEFAULT_SLIDING },
  folders: string[] = [],
): { host: Host; relaxed: boolean[]; set: Partial<SearchOptions>[] } {
  const relaxed: boolean[] = [];
  const set: Partial<SearchOptions>[] = [];
  const call = (method: string, params: { options?: SolveOptions }): Promise<unknown> => {
    if (method === 'solve.status') {
      return Promise.resolve({ progress: { searchDepth: 140 }, slideDiskStop: stop });
    }
    if (method === 'sliding.resumeAdvice') {
      return Promise.resolve(typeof resume === 'function' ? resume(params.options ?? {}) : resume);
    }
    if (method === 'solve.searchFolders') {
      return Promise.resolve({
        folders,
        searches: folders.map((folder) => ({ folder, inUse: false, offloaded: [] })),
      });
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
    searchOptions: () => tab,
    setOptions: (change: Partial<SearchOptions>) => {
      set.push(change);
      return Promise.resolve();
    },
    track: <T>(p: Promise<T>) => p,
  } as unknown as Host;
  return { host: h, relaxed, set };
}

beforeEach(() => {
  asked.length = 0;
  flashed.length = 0;
  answers = {};
  for (const k of Object.keys(shown)) {
    shown[k] = [];
  }
});

describe('Continue asks one question at most', () => {
  it('a plain Continue at the disk stop carries the search on as it was, the box ticked off', async () => {
    answers = { diskFull: 'plain' };
    const { host: h, relaxed } = host(diskStop, advice({}));
    const o = carried(await new RunQuestions(h).askContinue('P1', ticked));
    expect(asked).toEqual(['diskFull']);
    expect(relaxed).toEqual([false]);
    expect(o.sliding?.relaxed).toBe(false);
    expect(o.sliding?.newestOnly).toBe(false);
    expect(o.sliding?.freeDisk).toBeUndefined();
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
    const o = carried(await new RunQuestions(h).askContinue('P1', ticked));
    expect(asked).toEqual(['diskFull']);
    expect(relaxed).toEqual([false]);
    expect(o.sliding?.relaxedFromWindow).toBeUndefined();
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
    const o = carried(await new RunQuestions(h).askContinue('P1', ticked));
    expect(asked).toEqual(['switchRelaxed']);
    expect(relaxed).toEqual([false]);
    expect(o.sliding?.relaxed).toBe(false);
  });

  it('a switch chosen at the disk stop is sent with no question after it', async () => {
    answers = { diskFull: 'freeDiskRelaxed' };
    const { host: h, relaxed } = host(diskStop, advice({}));
    const o = carried(await new RunQuestions(h).askContinue('P1', ticked));
    expect(asked).toEqual(['diskFull']);
    expect(relaxed).toEqual([true]);
    expect(o.sliding).toMatchObject({ relaxed: true, newestOnly: true, freeDisk: true });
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
    const o = carried(await new RunQuestions(h).askContinue('P1', ticked));
    expect(asked).toEqual(['diskFull']);
    expect(relaxed).toEqual([false]);
    expect(o.sliding).toMatchObject({ relaxed: false, newestOnly: true, freeDisk: true });
  });
});

describe('Saved Search Found at Continue', () => {
  /** A Relaxed search made with Allow Nested Slides, 12 moves deep, keeping its newest moves. */
  const found: FoundSearch = {
    options: {
      nestedSlides: true,
      partialNested: false,
      verticalMoves: false,
      anyOrientation: false,
      mirroredOrientations: false,
      optimizedPaths: true,
      relaxed: true,
    },
    type: 'relaxed',
    storage: 'efficiency',
    depth: 12,
    bytes: 3e6,
    folders: ['/cache/sliding/slide-0123456789abcdef'],
    differ: ['the relaxed puzzle'],
  };
  /** The options shown: the Relaxed puzzle box ticked off since. */
  const shownTab: SearchOptions = {
    ...DEFAULT_SLIDING,
    nestedSlides: true,
    optimizedPaths: true,
    relaxed: false,
  };
  const off = {
    sliding: { nestedSlides: true, optimizedPaths: true, relaxed: false },
  } as unknown as SolveOptions;
  /** resumeAdvice: none under the options shown, the search found; the found options name it. */
  const resume = (o: SolveOptions): ResumeAdvice =>
    o.sliding?.relaxed === true
      ? advice({ savedAs: 'efficiency', carryOn: 'none', carry: null })
      : advice({ savedAs: 'none', carryOn: 'none', carry: null, found });

  it('asks once, Continue as <Type> the default and Start Over never; its storage, disk and folder behind Details', async () => {
    answers = { resumeSaved: null };
    const { host: h, set } = host(null, resume, null, shownTab);
    expect(await new RunQuestions(h).askContinue('P1', off)).toBeNull();
    expect(asked).toEqual(['resumeSaved']);
    const b = shown.resumeSaved ?? [];
    expect(b.map((x) => x.key)).toEqual(['cancel', 'startOver', 'continue']);
    expect(b.find((x) => x.default === true)?.key).toBe('continue');
    expect(b.find((x) => x.key === 'continue')?.label).toBe('Continue as Relaxed');
    expect(extras.resumeSaved).toMatchObject({ wide: true });
    expect((extras.resumeSaved as { details: string }).details).toContain(
      '/cache/sliding/slide-0123456789abcdef',
    );
    // canceled: nothing set
    expect(set).toEqual([]);
    expect(flashed).toEqual([]);
  });

  it('Continue as <Type> sets the boxes, flashes them, and carries the search on as it was made', async () => {
    answers = { resumeSaved: 'continue' };
    const { host: h, set } = host(null, resume, null, shownTab);
    const o = carried(await new RunQuestions(h).askContinue('P1', off));
    expect(asked).toEqual(['resumeSaved']);
    expect(set).toEqual([{ relaxed: true }]);
    expect(flashed).toEqual([
      'Solver tab’s options set to match the saved search: Relaxed puzzle on',
    ]);
    expect(o.sliding).toMatchObject({ ...found.options, newestOnly: true });
  });

  it('Start Over answers so, nothing set', async () => {
    answers = { resumeSaved: 'startOver' };
    const { host: h, set } = host(null, resume, null, shownTab);
    expect(await new RunQuestions(h).askContinue('P1', off)).toBe('startOver');
    expect(set).toEqual([]);
  });

  it('with the boxes as they must be already, carries it on unasked, with a flash', async () => {
    const { host: h, set } = host(null, resume, null, { ...shownTab, relaxed: true });
    const o = carried(await new RunQuestions(h).askContinue('P1', off));
    expect(asked).toEqual([]);
    expect(set).toEqual([]);
    expect(flashed).toEqual(['Carrying on the saved search as Relaxed']);
    expect(o.sliding?.relaxed).toBe(true);
  });

  it('a found search kept with a window goes on from it, not to Continue as the Relaxed Puzzle?', async () => {
    answers = { resumeSaved: 'continue' };
    const window: FoundSearch = {
      ...found,
      options: { ...found.options, relaxed: false },
      type: 'optimized',
      storage: 'window',
    };
    const { host: h, set } = host(
      null,
      (o) =>
        o.sliding?.windowFromSaved === true
          ? advice({ savedAs: 'window', carryOn: 'none', carry: null })
          : advice({ savedAs: 'none', carryOn: 'none', carry: null, found: window }),
      null,
      { ...shownTab, relaxed: true },
    );
    const o = carried(
      await new RunQuestions(h).askContinue('P1', {
        sliding: { nestedSlides: true, optimizedPaths: true, relaxed: true },
      }),
    );
    expect(asked).toEqual(['resumeSaved']);
    expect(set).toEqual([{ relaxed: false }]);
    expect(o.sliding).toMatchObject({ relaxed: false, newestOnly: true, windowFromSaved: true });
  });

  it('after Cache Disk Full answered with a plain Continue, no second question: carried on as it was made', async () => {
    answers = { diskFull: 'plain' };
    // (the switches' own advice makes them, so the disk stop asks)
    const { host: h, set } = host(
      diskStop,
      (o) => (o.sliding?.freeDisk === true ? advice({}) : resume(o)),
      null,
      shownTab,
    );
    const o = carried(await new RunQuestions(h).askContinue('P1', off));
    expect(asked).toEqual(['diskFull']);
    expect(set).toEqual([{ relaxed: true }]);
    expect(o.sliding?.relaxed).toBe(true);
  });

  it('a search from the start alone is not asked about after it', async () => {
    answers = { resumeSaved: 'continue' };
    const { host: h } = host(
      null,
      (o) =>
        o.sliding?.relaxed === true
          ? advice({ savedAs: 'efficiency', fromStartAlone: true, carryOn: 'none', carry: null })
          : advice({ savedAs: 'none', carryOn: 'none', carry: null, found }),
      null,
      shownTab,
    );
    carried(await new RunQuestions(h).askContinue('P1', off));
    expect(asked).toEqual(['resumeSaved']);
  });

  it('nothing found: no question, the options as they are (the engine refuses what they do not name)', async () => {
    const { host: h } = host(null, advice({ savedAs: 'none', carryOn: 'none', carry: null }));
    expect(await new RunQuestions(h).askContinue('P1', off)).toBe(off);
    expect(asked).toEqual([]);
  });
});

describe('Saved Search Found at Solve', () => {
  const folder = '/cache/sliding/slide-0123456789abcdef';
  afterEach(() => {
    vi.unstubAllGlobals();
  });
  const listing = (): void => {
    vi.stubGlobal('window', {
      slApp: {
        cacheItems: () => Promise.resolve([{ files: [`${folder}/state.bin`], bytes: 2.5e9 }]),
      },
    });
  };

  it('asks nothing with no saved search', async () => {
    const { host: h } = host(null, advice({}));
    const q = new RunQuestions(h);
    expect(await q.savedFolders('P1')).toEqual([]);
    expect(await q.askDropSaved([])).toBe(true);
    expect(asked).toEqual([]);
  });

  it('tells the saved searches, Cancel the default, the disk and folders behind Details', async () => {
    listing();
    answers = { dropSaved: null };
    const { host: h } = host(null, advice({}), null, { ...DEFAULT_SLIDING }, [folder]);
    const q = new RunQuestions(h);
    expect(await q.askDropSaved(await q.savedFolders('P1'))).toBe(false);
    expect(asked).toEqual(['dropSaved']);
    const b = shown.dropSaved ?? [];
    expect(b.map((x) => x.key)).toEqual(['cancel', 'startOver']);
    expect(b.find((x) => x.default === true)?.key).toBe('cancel');
    const details = (extras.dropSaved as { details: string }).details;
    expect(details).toContain(folder);
    expect(details).toContain('2.5 GB');
  });

  it('Start Over solves', async () => {
    listing();
    answers = { dropSaved: 'startOver' };
    const { host: h } = host(null, advice({}), null, { ...DEFAULT_SLIDING }, [folder]);
    expect(await new RunQuestions(h).askDropSaved([folder])).toBe(true);
  });
});

describe('the half-built move in the switch questions (Audit D’s M10)', () => {
  type HalfBuilt = NonNullable<ResumeAdvice['halfBuilt']>;
  const half = (move: number, room: HalfBuilt['room'] = null): HalfBuilt => ({
    folder: `/cache/sliding/slide-${String(move)}`,
    move,
    end: 'start',
    bytes: 23e9,
    passes: 1,
    passesDone: 0,
    blockKeys: 5,
    levelKeys: 10,
    share: 0.5,
    workMs: null,
    room,
  });
  const noRoom = {
    fits: false,
    byLimit: false,
    dropMakesRoom: true,
    needBytes: 40e9,
    freeBytes: 30e9,
  };

  afterEach(() => {
    prefs.slideWhenFull = 'Ask';
  });

  /** The host, with what an answer at the stop's note does: a call under way or not, the carry-ons made, the drops. */
  function noteHost(
    resume: (options: SolveOptions) => ResumeAdvice,
    calling: boolean,
  ): { host: Host; carried: string[]; dropped: string[] } {
    const base = host(null, resume).host as unknown as Record<string, unknown>;
    const carried: string[] = [];
    const dropped: string[] = [];
    const engine = (base.store as { engine: { call: (m: string, p: unknown) => Promise<unknown> } })
      .engine;
    const call = (method: string, params: { folder?: string }): Promise<unknown> => {
      if (method === 'sliding.dropHalfBuilt') {
        dropped.push(params.folder ?? '');
        return Promise.resolve({ dropped: true, freedBytes: 23e9 });
      }
      return engine.call(method, params);
    };
    const h = {
      ...base,
      store: { generation: 1, engine: { call } },
      calling: () => calling,
      carryOn: (p: string) => {
        carried.push(`carryOn ${p}`);
        return Promise.resolve();
      },
      carryOnWith: (p: string) => {
        carried.push(`carryOnWith ${p}`);
        return Promise.resolve();
      },
      optionsOf: () => ticked,
    } as unknown as Host;
    return { host: h, carried, dropped };
  }

  it('names the board’s own search’s half-built move in the relaxed switch question, not the ticked box’s', async () => {
    answers = { switchRelaxed: null };
    // the ticked box's advice finds a search of its own with a move 55
    // half-built; the box off finds the board's own, the paused one, with 179
    const { host: h } = host(null, (o) =>
      o.sliding?.relaxed === true && o.sliding.freeDisk !== true
        ? advice({ halfBuilt: half(55) })
        : advice({ halfBuilt: half(179) }),
    );
    expect(await new RunQuestions(h).askContinue('P1', ticked)).toBeNull();
    expect(asked).toEqual(['switchRelaxed']);
    expect(texts.switchRelaxed).toContain('The pause kept move 179’s work so far');
    expect(texts.switchRelaxed).not.toContain('move 55');
  });

  it('names it in the relaxed switch question of a search keeping its newest moves', async () => {
    answers = { switchRelaxed: null };
    const { host: h } = host(null, advice({ savedAs: 'window', halfBuilt: half(179) }));
    await new RunQuestions(h).askContinue('P1', ticked);
    expect(texts.switchRelaxed).toContain(
      'The pause kept move 179’s work so far (23.0 GB): Continue goes on with it, while a switch drops it',
    );
  });

  it('says a switch made by itself at the stop’s note drops the half-built move', async () => {
    prefs.slideWhenFull = 'Switch by itself';
    const { host: h, carried } = noteHost(() => advice({ halfBuilt: half(140) }), false);
    expect(await new RunQuestions(h).offerSwitch('P1', null, diskStop, 140, 'note', ticked)).toBe(
      true,
    );
    expect(asked).toEqual([]);
    expect(flashed).toEqual([
      'The cache disk is full: going on from move 140 keeping only the newest moves; move 140’s work so far (23.0 GB) is dropped, the move made again (Settings ▸ Solver ▸ When the disk fills)',
    ]);
    expect(carried).toEqual(['carryOnWith P1']);
  });

  it('says so when Drop the Half-Built Move and Continue cannot carry the solve on, a call being under way', async () => {
    answers = { diskFull: 'dropHalfBuilt' };
    const busy = noteHost(() => advice({ halfBuilt: half(140, noRoom) }), true);
    expect(
      await new RunQuestions(busy.host).offerSwitch('P1', null, diskStop, 140, 'note', ticked),
    ).toBe(true);
    expect(busy.dropped).toEqual(['/cache/sliding/slide-140']);
    expect(busy.carried).toEqual([]);
    expect(flashed).toEqual([
      'The half-built move is dropped, but the solve stays paused: another solve call was under way. Press Continue to go on.',
    ]);
    // with none under way: dropped and carried on, nothing flashed
    flashed.length = 0;
    const idle = noteHost(() => advice({ halfBuilt: half(140, noRoom) }), false);
    await new RunQuestions(idle.host).offerSwitch('P1', null, diskStop, 140, 'note', ticked);
    expect([idle.dropped, idle.carried, flashed]).toEqual([
      ['/cache/sliding/slide-140'],
      ['carryOn P1'],
      [],
    ]);
  });
});
