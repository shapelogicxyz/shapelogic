// SPDX-License-Identifier: GPL-3.0-or-later
//
// The wait while a close's pauses write the work of their moves
// (solver/saving-wait.ts, Workspace.pauseAll's; SLIDE-PAUSE-KEEP-WORK-PLAN
// D.7 and Audit D's fixes), with a fake dialog and a fake Solver: the hang
// guard from before the pause calls are answered (S2: an engine that never
// answers solve.pause, held while a run tells work), when the dialog shows
// and what it says, Drop This Move letting go the closes that may leave
// (after its calls, or 2 s at most) and the others waiting on, a second
// close joining the wait in the strongest verb's words (M7), a refused
// pause, and the runs paused one by one with a run ended meanwhile no error.

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';

import type { SolveProgress } from '../../../src/engine/api.generated.ts';
import { EngineError } from '../../../src/engine/errors.ts';
import { SAVING_HANG_MS, SAVING_SHOW_MS } from '../../../src/renderer/solver/saving-text.ts';
import type { SavingButton, SavingRun } from '../../../src/renderer/solver/saving-text.ts';
import {
  DROP_WAIT_MS,
  pauseEvery,
  SAVING_TICK_MS,
  SavingWait,
  SavingWaits,
} from '../../../src/renderer/solver/saving-wait.ts';
import type {
  SavingAsk,
  SavingEnd,
  SavingView,
  SavingWaitHost,
} from '../../../src/renderer/solver/saving-wait.ts';

/** The dialog as the wait drives it: opened, its words as they stand, closed. */
class FakeView implements SavingView {
  opened = 0;
  closed = 0;
  title = '';
  line = '';
  buttons: SavingButton[] = [];
  answer: ((key: string) => void) | null = null;

  open(title: string, line: string, buttons: SavingButton[], answer: (key: string) => void): void {
    this.opened++;
    this.answer = answer;
    this.render(title, line, buttons);
  }

  render(title: string, line: string, buttons: SavingButton[]): void {
    this.title = title;
    this.line = line;
    this.buttons = buttons;
  }

  close(): void {
    this.closed++;
  }

  labels(): string[] {
    return this.buttons.map((b) => b.label);
  }
}

/** A deferred promise. */
function later<T = void>(): {
  promise: Promise<T>;
  resolve: (v: T) => void;
  reject: (e: unknown) => void;
} {
  let resolve!: (v: T) => void;
  let reject!: (e: unknown) => void;
  const promise = new Promise<T>((res, rej) => {
    resolve = res;
    reject = rej;
  });
  return { promise, resolve, reject };
}

/** A sliding run's progress as it stops, writing `done` of `total` bytes of move 179. */
function stopping(done: number, total = 1.5e9, move: number | null = 179): SolveProgress {
  return {
    stage: 'stopping',
    elapsedMs: 0,
    searched: 1000,
    slideStop: {
      saving: true,
      doneBytes: done,
      totalBytes: total,
      flushing: false,
      flushDoneBytes: 0,
      flushTotalBytes: 0,
      move,
      dropped: false,
    },
  } as SolveProgress;
}

/** The Solver's side: each run's last progress, its end, the drop's calls. */
class FakeSolver implements SavingWaitHost {
  progress = new Map<string, SolveProgress | null>();
  readonly endedAsks: string[][] = [];
  readonly drops: string[][] = [];
  private readonly ends = later();
  dropAnswer: Promise<void> = Promise.resolve();

  runs(problems: readonly string[]): SavingRun[] {
    return problems
      .filter((p) => this.progress.has(p))
      .map((p) => ({ problem: p, progress: this.progress.get(p) ?? null }));
  }

  ended(problems: readonly string[]): Promise<unknown> {
    this.endedAsks.push([...problems]);
    return this.ends.promise;
  }

  drop(problems: readonly string[]): Promise<void> {
    this.drops.push([...problems]);
    return this.dropAnswer;
  }

  /** Every run ends (and the snapshot shows it). */
  end(): void {
    this.progress.clear();
    this.ends.resolve();
  }
}

/** The end a close's join comes to, read without awaiting it. */
function track(p: Promise<SavingEnd>): { end: SavingEnd | 'refused' | null; error: unknown } {
  const t: { end: SavingEnd | 'refused' | null; error: unknown } = { end: null, error: null };
  p.then(
    (e) => {
      t.end = e;
    },
    (e: unknown) => {
      t.end = 'refused';
      t.error = e;
    },
  );
  return t;
}

const quit: SavingAsk = { verb: 'quit', leaves: true };

let overs = 0;
const make = (solver: FakeSolver, view: FakeView): SavingWait =>
  new SavingWait(solver, view, () => {
    overs++;
  });

beforeEach(() => {
  vi.useFakeTimers({
    toFake: ['setTimeout', 'clearTimeout', 'setInterval', 'clearInterval', 'Date', 'performance'],
  });
  overs = 0;
});

afterEach(() => {
  vi.useRealTimers();
});

describe('the wait while a close’s pauses write (saving-wait.ts)', () => {
  it('gives up after 15 s with no work told when the engine never answers solve.pause (Audit D’s S2)', async () => {
    const solver = new FakeSolver();
    const view = new FakeView();
    const wait = make(solver, view);
    // the pause calls are never answered, and the run tells nothing
    solver.progress.set('p1', null);
    const t = track(wait.join(quit, ['p1'], later().promise));
    await vi.advanceTimersByTimeAsync(SAVING_HANG_MS - SAVING_TICK_MS);
    expect(t.end).toBe(null);
    // shown meanwhile, past 2 s: the time left not known
    expect(view.opened).toBe(1);
    expect(view.line).toBe('Its time left is not known yet.');
    await vi.advanceTimersByTimeAsync(SAVING_TICK_MS);
    expect(t.end).toBe('hung');
    expect([view.closed, overs, wait.over]).toEqual([1, 1, true]);
  });

  it('waits on as long as a run tells work, its pause unanswered or not, and gives up 15 s after the last', async () => {
    const solver = new FakeSolver();
    const view = new FakeView();
    const wait = make(solver, view);
    solver.progress.set('p1', stopping(0));
    const paused = later();
    const t = track(wait.join(quit, ['p1'], paused.promise));
    // the engine is busy in a long call, but its run tells bytes every 10 s
    for (let s = 1; s <= 6; s++) {
      await vi.advanceTimersByTimeAsync(10_000);
      solver.progress.set('p1', stopping(s * 1e8));
    }
    paused.resolve();
    // (the last bytes seen at the next tick)
    await vi.advanceTimersByTimeAsync(SAVING_HANG_MS);
    expect(t.end).toBe(null);
    await vi.advanceTimersByTimeAsync(SAVING_TICK_MS);
    expect(t.end).toBe('hung');
  });

  it('ends once the pauses are answered and the runs have ended, the dialog shown only past 2 s', async () => {
    const solver = new FakeSolver();
    const view = new FakeView();
    const wait = make(solver, view);
    const shown = vi.fn();
    // a short save: 75 MB, 1 s at the first estimate
    solver.progress.set('p1', stopping(0, 75e6));
    const paused = later();
    const t = track(wait.join({ verb: 'close', leaves: true, shown }, ['p1'], paused.promise));
    await vi.advanceTimersByTimeAsync(SAVING_SHOW_MS - SAVING_TICK_MS);
    expect([view.opened, shown.mock.calls.length]).toEqual([0, 0]);
    // the runs ended before the pause's reply was read: not over yet
    solver.end();
    await vi.advanceTimersByTimeAsync(0);
    expect(t.end).toBe(null);
    paused.resolve();
    await vi.advanceTimersByTimeAsync(0);
    expect(t.end).toBe('ended');
    expect([view.opened, view.closed, overs]).toEqual([0, 0, 1]);
    expect(solver.endedAsks).toEqual([['p1']]);
  });

  it('shows at once a long writing, in its words, counted down, and tells the close it shows', async () => {
    const solver = new FakeSolver();
    const view = new FakeView();
    const wait = make(solver, view);
    const shown = vi.fn();
    // 1.5 GB to save at 75 MB a second: 20 s
    solver.progress.set('p1', stopping(0));
    track(wait.join({ verb: 'quit', leaves: true, shown }, ['p1'], Promise.resolve()));
    expect(view.opened).toBe(1);
    expect(shown).toHaveBeenCalledOnce();
    expect(view.title).toBe('Saving move 179’s work to disk');
    expect(view.line).toBe('About 0:20 left.');
    expect(view.labels()).toEqual(['Continue to Wait', 'Drop This Move and Quit Now']);
    // read again each tick with no new progress: counted down all the same
    await vi.advanceTimersByTimeAsync(4000);
    expect(view.line).toBe('About 0:16 left.');
    expect(view.opened).toBe(1);
  });

  it('lets a close that may leave go once Drop This Move’s calls are answered', async () => {
    const solver = new FakeSolver();
    const view = new FakeView();
    const wait = make(solver, view);
    solver.progress.set('p1', stopping(0));
    const told = later();
    solver.dropAnswer = told.promise;
    const t = track(wait.join(quit, ['p1'], Promise.resolve()));
    view.answer?.('wait');
    await vi.advanceTimersByTimeAsync(0);
    expect(solver.drops).toEqual([]);
    view.answer?.('drop');
    view.answer?.('drop');
    await vi.advanceTimersByTimeAsync(0);
    expect(solver.drops).toEqual([['p1']]);
    expect(t.end).toBe(null);
    told.resolve();
    await vi.advanceTimersByTimeAsync(0);
    expect(t.end).toBe('dropped');
    expect([view.closed, overs]).toEqual([1, 1]);
  });

  it('lets it go after 2 s when the drop’s calls are never answered', async () => {
    const solver = new FakeSolver();
    const view = new FakeView();
    const wait = make(solver, view);
    solver.progress.set('p1', stopping(0));
    solver.dropAnswer = later().promise;
    const t = track(wait.join(quit, ['p1'], Promise.resolve()));
    view.answer?.('drop');
    await vi.advanceTimersByTimeAsync(DROP_WAIT_MS - 1);
    expect(t.end).toBe(null);
    await vi.advanceTimersByTimeAsync(1);
    expect(t.end).toBe('dropped');
  });

  it('keeps a close whose Save follows waiting for the runs’ end after the drop', async () => {
    const solver = new FakeSolver();
    const view = new FakeView();
    const wait = make(solver, view);
    solver.progress.set('p1', stopping(0));
    const t = track(wait.join({ verb: 'close', leaves: false }, ['p1'], Promise.resolve()));
    expect(view.labels()).toEqual(['Continue to Wait', 'Drop This Move']);
    view.answer?.('drop');
    await vi.advanceTimersByTimeAsync(DROP_WAIT_MS * 2);
    expect(solver.drops).toEqual([['p1']]);
    expect(t.end).toBe(null);
    expect(view.labels()).toEqual(['Continue to Wait']);
    solver.end();
    await vi.advanceTimersByTimeAsync(0);
    expect(t.end).toBe('ended');
  });

  it('joins a second close to the first’s wait: one dialog, the strongest verb’s words, each ending as it asked (Audit D’s M7)', async () => {
    const solver = new FakeSolver();
    const view = new FakeView();
    const wait = make(solver, view);
    solver.progress.set('p1', stopping(0));
    // New's pauses: the puzzle's close, waiting for the runs' end
    const replace = track(wait.join({ verb: 'replace', leaves: false }, ['p1'], Promise.resolve()));
    expect(view.labels()).toEqual(['Continue to Wait', 'Drop This Move']);
    expect(view.buttons[0]?.tip).toContain('the puzzle closes');
    // the window's Quit Now meanwhile, with a run New had not paused
    const shown = vi.fn();
    solver.progress.set('p2', stopping(0, 3e9, 12));
    const closing = track(
      wait.join({ verb: 'quit', leaves: true, shown }, ['p1', 'p2'], Promise.resolve()),
    );
    expect(shown).toHaveBeenCalledOnce();
    expect(view.opened).toBe(1);
    expect(view.title).toBe('Saving the work of moves 12 and 179 to disk');
    expect(view.labels()).toEqual(['Continue to Wait', 'Drop These Moves and Quit Now']);
    expect(view.buttons[0]?.tip).toContain('the window closes');
    // both runs' end waited for from now
    expect(solver.endedAsks).toEqual([['p1'], ['p1', 'p2']]);
    // Drop: the quit goes at once, New waits for the runs' end
    view.answer?.('drop');
    await vi.advanceTimersByTimeAsync(0);
    expect(solver.drops).toEqual([['p1', 'p2']]);
    expect([replace.end, closing.end]).toEqual([null, 'dropped']);
    expect([view.closed, wait.over]).toEqual([0, false]);
    expect(view.labels()).toEqual(['Continue to Wait']);
    expect(view.buttons[0]?.tip).toContain('the puzzle closes');
    solver.end();
    await vi.advanceTimersByTimeAsync(0);
    expect(replace.end).toBe('ended');
    expect([view.closed, overs]).toEqual([1, 1]);
  });

  it('rejects a close whose pause is refused, the dialog closed with the last close', async () => {
    const solver = new FakeSolver();
    const view = new FakeView();
    const wait = make(solver, view);
    solver.progress.set('p1', stopping(0));
    const refused = new EngineError(-1, 'io_error', 'disk on fire', 'solve.pause');
    const t = track(wait.join(quit, ['p1'], Promise.reject(refused)));
    await vi.advanceTimersByTimeAsync(0);
    expect(t).toEqual({ end: 'refused', error: refused });
    expect([view.closed, overs, wait.over]).toEqual([1, 1, true]);
    // nothing more happens once it is over
    await vi.advanceTimersByTimeAsync(SAVING_HANG_MS * 2);
    expect(overs).toBe(1);
  });
});

describe('one wait at a time in a document (SavingWaits)', () => {
  it('gives a close while one is under way that wait to join (Audit D’s M7), a new one once it is over or in another document', async () => {
    const waits = new SavingWaits();
    const solver = new FakeSolver();
    const view = new FakeView();
    let made = 0;
    const make = (over: () => void): SavingWait => {
      made++;
      return new SavingWait(solver, view, over);
    };
    solver.progress.set('p1', stopping(0));
    const first = waits.of(1, make);
    const t = track(first.join({ verb: 'replace', leaves: false }, ['p1'], Promise.resolve()));
    // a second close of the same document: the same wait, one dialog
    expect(waits.of(1, make)).toBe(first);
    expect(made).toBe(1);
    // another document (the engine started again): a wait of its own
    const other = waits.of(2, make);
    expect(other).not.toBe(first);
    track(other.join(quit, ['p9'], Promise.resolve()));
    solver.end();
    await vi.advanceTimersByTimeAsync(0);
    expect(t.end).toBe('ended');
    // over: the next close makes a new one
    expect(waits.of(1, make)).not.toBe(first);
    expect(made).toBe(3);
  });
});

describe('the runs paused one by one (pauseEvery)', () => {
  it('pauses each, takes a run ended meanwhile as no error, and throws any other refusal', async () => {
    const asked: string[] = [];
    await pauseEvery(['p1', 'p2'], (p) => {
      asked.push(p);
      return p === 'p2'
        ? Promise.reject(new EngineError(-1, 'invalid_state', 'not running', 'solve.pause'))
        : Promise.resolve();
    });
    expect(asked).toEqual(['p1', 'p2']);
    await expect(
      pauseEvery(['p1'], () =>
        Promise.reject(new EngineError(-1, 'io_error', 'disk on fire', 'solve.pause')),
      ),
    ).rejects.toThrow('disk on fire');
  });
});
