// SPDX-License-Identifier: GPL-3.0-or-later
//
// File ▸ Save during an assembly solve through a brief save point
// (solver/autosave.ts, Autosave.saveFile; SLIDE-RESUME-PAUSE-PLAN, "The
// brief save point"), over a scripted store and solves: a run whose
// estimate (savePointMs) is under the bound is asked for a save point, the
// file is written there and the run carried on; one whose save point takes
// longer than the bound to reach (the overrun the e2e tests cannot land:
// the estimate follows the real drain, and below it the engine's own end
// races the write) is written without it at the bound, said so, and
// carried on as soon as it gets there; a run aborted, paused by the user or
// finished meanwhile is left as it ended; a run whose estimate is long, not
// known or still preparing is not asked; a sliding search is never stopped,
// but a sliding puzzle's assembly run (Assemble Only) is, by Save and by
// the journal: the run's kind decides, not the puzzle type. And whether a
// solve goes on (Autosave.goesOn: what the status bar's word of the last
// Save holds to).
// (In tests/unit/dom: it imports renderer code that names the DOM's types.)

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';

import type { SavedSolve, SolveProgress } from '../../../src/engine/api.generated.ts';

const flashed: string[] = [];
vi.mock('../../../src/renderer/shell/status.ts', () => ({
  flash: (text: string) => {
    flashed.push(text);
  },
  reportError: (e: unknown) => {
    throw e;
  },
}));
vi.mock('../../../src/renderer/shell/dom.ts', () => ({
  byId: () => ({ dataset: {} }),
}));

/** The bound of the tests: 50 ms (the page's briefSavePoint, in seconds). */
const BOUND_MS = 50;

vi.stubGlobal('window', {
  // the journal an hour away: no save of its own in a test
  location: { search: `?autosave=3600&briefSavePoint=${String(BOUND_MS / 1000)}` },
  setInterval: (f: () => void, ms: number) => setInterval(f, ms),
  setTimeout: (f: () => void, ms: number) => setTimeout(f, ms),
  clearTimeout: (t: number) => {
    clearTimeout(t);
  },
});

const { Autosave } = await import('../../../src/renderer/solver/autosave.ts');
type StoreArg = ConstructorParameters<typeof Autosave>[0];
type SolvesArg = ConstructorParameters<typeof Autosave>[1];

/** A run's record as the solves keep it (the fields autosave.ts reads). */
interface Rec {
  state: string;
  told: boolean;
  phase: 'none' | 'active' | 'ending';
  launched: boolean;
  progress: Partial<SolveProgress> | null;
}

/** The app's calls of the engine and its saves, in order. */
let calls: string[];
let rec: Rec;
let waiting: ((rev: number) => void)[];
let grid: string;
let continued: string[];

type RanWith = ConstructorParameters<typeof Autosave>[3];

function make(ranWith?: RanWith): InstanceType<typeof Autosave> {
  const store = {
    get snapshot() {
      return { grid, problems: [{ id: 'p1', solve: rec.state }] };
    },
    generation: 1,
    playSent: 0,
    engine: {
      call: (method: string) => {
        calls.push(method);
        return Promise.resolve({});
      },
    },
    save: (path?: string) => {
      calls.push('document.save');
      // the engine's word of the run's copy: paused at the save point (now), else as at its last
      const now = rec.state === 'paused' && rec.progress?.atSavePoint === true;
      const solving: SavedSolve[] = [
        {
          problem: 'p1',
          kind: now ? 'now' : 'savePoint',
          move: null,
          ageMs: 0,
          assemblies: 0,
          solutions: 0,
          saved: 0,
          why: null,
        },
      ];
      return Promise.resolve({ path: path ?? '/tmp/p.xmpuzzle', solving });
    },
    whenRevision: () => Promise.resolve(),
  };
  const solves = {
    peek: (p: string) => (p === 'p1' ? { problem: 'p1', ...rec } : undefined),
    stateOf: () => rec.state,
    whenEnded: () =>
      rec.phase === 'none' && !rec.launched
        ? Promise.resolve(7)
        : new Promise<number>((done) => {
            waiting.push(done);
          }),
    launch: () => {
      rec.launched = true;
      calls.push('launch');
    },
  };
  return new Autosave(
    store as unknown as StoreArg,
    solves as unknown as SolvesArg,
    (p) => {
      continued.push(p);
    },
    ranWith,
  );
}

/** The run ends (its last state and progress told, its revision come). */
function end(state: string, atSavePoint: boolean): void {
  rec.state = state;
  rec.phase = 'none';
  rec.launched = false;
  rec.progress = { ...rec.progress, stage: state === 'finished' ? 'done' : 'paused', atSavePoint };
  const w = waiting;
  waiting = [];
  for (const done of w) {
    done(7);
  }
}

/** The run carried on: under way again. */
function carriedOn(): void {
  rec.state = 'assembling';
  rec.phase = 'active';
  rec.progress = { stage: 'assemble', savePointMs: 10, atSavePoint: false };
}

/** Lets the promises and the timers due by then run. */
async function after(ms = 0): Promise<void> {
  await vi.advanceTimersByTimeAsync(ms);
}

beforeEach(() => {
  vi.useFakeTimers();
  calls = [];
  waiting = [];
  continued = [];
  flashed.length = 0;
  grid = 'bricks';
  rec = {
    state: 'assembling',
    told: true,
    phase: 'active',
    launched: false,
    progress: { stage: 'assemble', savePointMs: 10, atSavePoint: false },
  };
});

afterEach(() => {
  vi.useRealTimers();
});

describe('a Save during an assembly solve', () => {
  it('stops the run at a brief save point, writes the file there, and carries the run on', async () => {
    const a = make();
    expect(a.boundMs).toBe(BOUND_MS);
    const saved = a.saveFile('/tmp/f.xmpuzzle');
    await after();
    expect(calls).toEqual(['solve.savePoint']);
    expect(a.savesAt('p1')).toBe(true);
    expect(a.carriesOn('p1')).toBe(true);
    end('paused', true);
    const r = await saved;
    expect(r?.path).toBe('/tmp/f.xmpuzzle');
    expect(r?.solving.map((s) => s.kind)).toEqual(['now']);
    expect([...(r?.why ?? new Map<string, string>())]).toEqual([]);
    await after();
    expect(calls).toEqual(['solve.savePoint', 'document.save', 'solve.continue', 'launch']);
    expect(continued).toEqual(['p1']);
    expect(a.busy).toBe(false);
  });

  it('past the bound, writes the file without the save point, says it overran, and carries the run on once it gets there', async () => {
    const a = make();
    const saved = a.saveFile();
    await after(BOUND_MS - 10);
    expect(calls).toEqual(['solve.savePoint']);
    await after(20);
    const r = await saved;
    expect(calls).toEqual(['solve.savePoint', 'document.save']);
    expect(r?.solving.map((s) => s.kind)).toEqual(['savePoint']);
    expect(r?.why.get('p1')).toBe('overran');
    // the run still goes to its save point: no save waits there, the run is
    // carried on when it gets there (the run card: "then carrying it on")
    expect(a.savesAt('p1')).toBe(false);
    expect(a.carriesOn('p1')).toBe(true);
    expect(a.busy).toBe(true);
    end('paused', true);
    await after();
    expect(calls).toEqual(['solve.savePoint', 'document.save', 'solve.continue', 'launch']);
    expect(continued).toEqual(['p1']);
    expect(a.busy).toBe(false);
    // the next Save judges the run carried on again
    carriedOn();
    const again = a.saveFile();
    await after();
    end('paused', true);
    expect((await again)?.solving.map((s) => s.kind)).toEqual(['now']);
  });

  it('leaves a run aborted, paused by the user or finished meanwhile as it ended, the file written', async () => {
    for (const ending of ['aborted', 'paused', 'finished'] as const) {
      calls = [];
      continued = [];
      carriedOn();
      const a = make();
      const saved = a.saveFile();
      await after();
      if (ending === 'aborted') {
        a.abort('p1');
        end('idle', false);
      } else if (ending === 'paused') {
        a.hold('p1');
        end('paused', false);
      } else {
        end('finished', false);
      }
      expect(a.carriesOn('p1')).toBe(false);
      const r = await saved;
      await after();
      expect(r).not.toBeNull();
      expect(calls, ending).toEqual(['solve.savePoint', 'document.save']);
      expect(continued, ending).toEqual([]);
      expect(a.busy, ending).toBe(false);
    }
  });

  it('a user’s Pause that meets the save point: left paused', async () => {
    const a = make();
    const saved = a.saveFile();
    await after();
    a.hold('p1');
    end('paused', true);
    await saved;
    await after();
    expect(calls).toEqual(['solve.savePoint', 'document.save']);
    expect(continued).toEqual([]);
  });

  it('asks no save point of a run whose estimate is long, not known, or that is still preparing: the file as at its last save point, and why', async () => {
    const cases: [Partial<SolveProgress>, string][] = [
      [{ stage: 'assemble', savePointMs: BOUND_MS }, 'long'],
      [{ stage: 'assemble', savePointMs: null }, 'unknown'],
      [{ stage: 'prepare', savePointMs: null }, 'preparing'],
    ];
    for (const [progress, why] of cases) {
      calls = [];
      rec.progress = progress;
      const a = make();
      const r = await a.saveFile();
      expect(calls, why).toEqual(['document.save']);
      expect(r?.why.get('p1'), why).toBe(why);
      expect(a.busy).toBe(false);
    }
  });
});

describe('a Save during a sliding search', () => {
  it('writes the file at once, the search never stopped', async () => {
    grid = 'sliding';
    rec.progress = { stage: 'assemble', savePointMs: null, searchDepth: 40 };
    const a = make();
    const r = await a.saveFile();
    await after(BOUND_MS * 2);
    expect(calls).toEqual(['document.save']);
    expect([...(r?.why ?? new Map<string, string>())]).toEqual([]);
    expect([...(r?.assembly ?? new Set<string>())]).toEqual([]);
    expect(continued).toEqual([]);
    expect(a.assemblyRun('p1')).toBe(false);
    // launched by this page as a search (Find Solutions): the same
    calls = [];
    const b = make(() => ({ disassemble: true, justCount: false }));
    expect(b.assemblyRun('p1')).toBe(false);
    await b.saveFile();
    expect(calls).toEqual(['document.save']);
  });
});

// Audit S, finding 7: the brief save point and the journal's save points
// went by the puzzle type, so a sliding puzzle's Assemble Only run was
// written as of its last save point, or before Solve, as a search's copy.
describe('an assembly run of a sliding puzzle', () => {
  it('is told by the options it was launched with, else by its estimate', () => {
    grid = 'sliding';
    rec.progress = { stage: 'assemble', savePointMs: null };
    expect(make(() => ({ disassemble: false, justCount: false })).assemblyRun('p1')).toBe(true);
    expect(make(() => ({ disassemble: true, justCount: true })).assemblyRun('p1')).toBe(true);
    expect(make(() => ({ disassemble: true, justCount: false })).assemblyRun('p1')).toBe(false);
    // a run this page did not launch (met after a reload): only an assembly run tells an estimate
    expect(make().assemblyRun('p1')).toBe(false);
    rec.progress = { stage: 'assemble', savePointMs: 0 };
    expect(make().assemblyRun('p1')).toBe(true);
    // a brick puzzle's runs are, a stacking puzzle's are not
    grid = 'bricks';
    rec.progress = { stage: 'assemble', savePointMs: null };
    expect(make().assemblyRun('p1')).toBe(true);
    grid = 'stacking';
    expect(make(() => ({ disassemble: false })).assemblyRun('p1')).toBe(false);
  });

  it('a Save stops it at a brief save point, writes the file there, and carries it on', async () => {
    grid = 'sliding';
    rec.progress = { stage: 'assemble', savePointMs: 0, atSavePoint: false };
    const a = make(() => ({ disassemble: false, justCount: false }));
    const saved = a.saveFile();
    await after();
    expect(calls).toEqual(['solve.savePoint']);
    end('paused', true);
    const r = await saved;
    expect(r?.solving.map((s) => s.kind)).toEqual(['now']);
    expect([...(r?.assembly ?? new Set<string>())]).toEqual(['p1']);
    await after();
    expect(calls).toEqual(['solve.savePoint', 'document.save', 'solve.continue', 'launch']);
    expect(continued).toEqual(['p1']);
  });

  it('the journal stops it at a save point for its copy, and carries it on; a search it writes as it runs', async () => {
    for (const kind of ['assembly', 'search'] as const) {
      calls = [];
      continued = [];
      grid = 'sliding';
      carriedOn();
      rec.launched = false;
      const a = make(() => ({ disassemble: kind === 'search', justCount: false }));
      a.rescue = () => {
        calls.push('rescue');
        return Promise.resolve(true);
      };
      // (a run met at the page's start: the journal is due at once)
      await after(1000);
      if (kind === 'search') {
        expect(calls, kind).toEqual(['rescue']);
        continue;
      }
      expect(calls, kind).toEqual(['solve.savePoint']);
      end('paused', true);
      await after();
      expect(calls, kind).toEqual(['solve.savePoint', 'rescue', 'solve.continue', 'launch']);
      expect(continued, kind).toEqual(['p1']);
    }
  });
});

describe('whether a solve goes on', () => {
  it('while its run is under way or launched, and while a save carries it on at its save point; not once it has ended', async () => {
    const a = make();
    expect(a.goesOn('p1')).toBe(true);
    end('finished', false);
    expect(a.goesOn('p1')).toBe(false);
    rec.launched = true;
    expect(a.goesOn('p1')).toBe(true);
    // stopped at the save point a Save asked for: carried on there
    carriedOn();
    rec.launched = false;
    const saved = a.saveFile();
    await after();
    end('paused', true);
    await saved;
    expect(a.goesOn('p1')).toBe(true);
    await after();
    expect(a.goesOn('p1')).toBe(true);
    // the user's Pause, or an abort: over
    end('paused', false);
    expect(a.goesOn('p1')).toBe(false);
    end('idle', false);
    expect(a.goesOn('p1')).toBe(false);
    expect(a.goesOn('p2')).toBe(false);
  });
});
