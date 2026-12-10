// SPDX-License-Identifier: GPL-3.0-or-later
//
// A close that waits for the end of the move (solver/close-wait.ts;
// docs/PLAN_REVIEW/SLIDE-RESUME-PAUSE-PLAN.md step 5.2): which runs it
// waits for and which it pauses at once, a run that cannot wait after all,
// how the wait ends (every run ended, Close Now, Don't Close), what Don't
// Close takes back and carries on, and a wait the Pause button's Keep
// Searching takes back. A fake Solver stands in for workspace.ts.

import { describe, expect, it } from 'vitest';

import { CloseWait } from '../../../src/renderer/solver/close-wait.ts';
import type { CloseWaitHost, CloseWaitRun } from '../../../src/renderer/solver/close-wait.ts';
import type { MoveEndSolve } from '../../../src/renderer/solver/move-end-text.ts';

const MIN = 60_000;

/** A sliding run losing `lostMin` minutes of its move 179. */
const slide = (problem: string, lostMin = 92, canWait = true): MoveEndSolve => ({
  problem,
  name: `Problem ${problem}`,
  family: 'sliding',
  move: {
    level: 179,
    made: false,
    runningMs: lostMin * MIN,
    cut: true,
    lostMs: lostMin * MIN,
    leftMs: 24 * MIN,
    leftFrom: 'progress',
    done: 500,
    total: 1000,
    part: 1,
    parts: 1,
  },
  canWait,
  phase: null,
  depth: 178,
  solutions: 0,
});

const brick = (problem: string): MoveEndSolve => ({
  problem,
  name: `Problem ${problem}`,
  family: 'brick',
  move: null,
  canWait: false,
  phase: null,
  depth: 0,
  solutions: 12,
});

/** The fake Solver: the runs under way, the calls made, and each run's end. */
class FakeSolver implements CloseWaitHost {
  readonly calls: string[] = [];
  /** The problems whose solve.pauseAtLevelEnd is refused. */
  readonly refuse = new Set<string>();
  /** The pauses waiting for the end of the move (the page's wishes). */
  readonly wishes = new Set<string>();
  readonly stopping = new Set<string>();
  private readonly live = new Map<string, MoveEndSolve>();
  private readonly ends = new Map<string, () => void>();
  private readonly ended = new Map<string, Promise<void>>();

  constructor(solves: MoveEndSolve[]) {
    for (const s of solves) {
      this.start(s);
    }
  }

  start(s: MoveEndSolve): void {
    const p = s.problem ?? '';
    this.live.set(p, s);
    this.ended.set(
      p,
      new Promise((resolve) => {
        this.ends.set(p, resolve);
      }),
    );
  }

  /** The run ends (paused at the end of its move, or finished). */
  end(problem: string): void {
    this.live.delete(problem);
    this.wishes.delete(problem);
    this.ends.get(problem)?.();
  }

  runs(): CloseWaitRun[] {
    return [...this.live].map(([problem, solve]) => ({
      problem,
      solve,
      stopping: this.stopping.has(problem),
      ageMs: 0,
    }));
  }

  pauseAtEnd(problem: string, on: boolean): Promise<boolean> {
    this.calls.push(`pauseAtEnd ${problem} ${String(on)}`);
    if (this.refuse.has(problem) || !this.live.has(problem)) {
      return Promise.resolve(false);
    }
    if (on) {
      this.wishes.add(problem);
    } else {
      this.wishes.delete(problem);
    }
    return Promise.resolve(true);
  }

  pauseNow(problem: string): Promise<void> {
    this.calls.push(`pause ${problem}`);
    // a pause takes a moment: the run ends after the call
    setTimeout(() => {
      this.end(problem);
    }, 0);
    return Promise.resolve();
  }

  whenEnded(problem: string): Promise<unknown> {
    return this.ended.get(problem) ?? Promise.resolve();
  }

  running(problem: string): boolean {
    return this.live.has(problem);
  }

  pauseWaits(problem: string): boolean {
    return this.wishes.has(problem);
  }

  carryOn(problem: string): Promise<void> {
    this.calls.push(`carryOn ${problem}`);
    return Promise.resolve();
  }
}

/** Lets the promises and the zero timers queued so far run. */
const settle = (): Promise<void> => new Promise((resolve) => setTimeout(resolve, 5));

describe('a close that waits for the end of the move', () => {
  it('waits for the sliding runs worth waiting for and pauses the rest at once', async () => {
    const asked = [slide('1'), slide('2', 0.5), brick('3'), slide('4', 92, false)];
    const host = new FakeSolver(asked);
    const wait = new CloseWait(host, asked, MIN);
    expect(await wait.begin()).toEqual(['1']);
    // the short move, the assembly run and the one that cannot wait: at once
    expect(host.calls.sort()).toEqual(['pause 2', 'pause 3', 'pause 4', 'pauseAtEnd 1 true']);
    expect(wait.waiting().map((r) => r.problem)).toEqual(['1']);
    expect(wait.over).toBe(false);
    host.end('1');
    expect(await wait.done).toBe('ended');
    expect(wait.over).toBe(true);
    expect(wait.waiting()).toEqual([]);
  });

  it('ends only once every run waited for has ended', async () => {
    const asked = [slide('1'), slide('2', 30)];
    const host = new FakeSolver(asked);
    const wait = new CloseWait(host, asked, MIN);
    expect(await wait.begin()).toEqual(['1', '2']);
    expect(wait.biggest()?.problem).toBe('1');
    host.end('1');
    await settle();
    expect(wait.over).toBe(false);
    expect(wait.biggest()?.problem).toBe('2');
    host.end('2');
    expect(await wait.done).toBe('ended');
    expect(wait.biggest()).toBeNull();
  });

  it('pauses at once a run that cannot wait after all, and with none to wait for has ended', async () => {
    const asked = [slide('1')];
    const host = new FakeSolver(asked);
    host.refuse.add('1');
    const wait = new CloseWait(host, asked, MIN);
    expect(await wait.begin()).toEqual([]);
    expect(host.calls).toEqual(['pauseAtEnd 1 true', 'pause 1']);
    expect(await wait.done).toBe('ended');
  });

  it('does not pause a refused run that has ended meanwhile', async () => {
    const asked = [slide('1')];
    const host = new FakeSolver(asked);
    host.refuse.add('1');
    host.end('1');
    const wait = new CloseWait(host, asked, MIN);
    expect(await wait.begin()).toEqual([]);
    expect(host.calls).toEqual([]);
    expect(await wait.done).toBe('ended');
  });

  it('Close Now pauses each run still waited for at once', async () => {
    const asked = [slide('1'), slide('2')];
    const host = new FakeSolver(asked);
    const wait = new CloseWait(host, asked, MIN);
    await wait.begin();
    host.end('2');
    await settle();
    host.calls.length = 0;
    await wait.now();
    expect(host.calls).toEqual(['pause 1']);
    expect(await wait.done).toBe('now');
    // the runs ending afterwards change nothing
    await settle();
    await wait.now();
    await wait.takeBack();
    expect(host.calls).toEqual(['pause 1']);
  });

  it('Don’t Close takes each wait back and carries on the runs it paused at once', async () => {
    const asked = [slide('1'), slide('2'), brick('3')];
    const host = new FakeSolver(asked);
    // the user had asked run 2's pause before the close: it is left
    host.wishes.add('2');
    const wait = new CloseWait(host, asked, MIN);
    expect(await wait.begin()).toEqual(['1', '2']);
    await settle();
    host.calls.length = 0;
    await wait.takeBack();
    expect(await wait.done).toBe('takeBack');
    expect(host.calls.sort()).toEqual(['carryOn 3', 'pauseAtEnd 1 false']);
    expect(host.wishes.has('2')).toBe(true);
  });

  it('Don’t Close leaves a run waited for that has ended already as it ended', async () => {
    const asked = [slide('1'), slide('2')];
    const host = new FakeSolver(asked);
    const wait = new CloseWait(host, asked, MIN);
    await wait.begin();
    host.end('1');
    await settle();
    host.calls.length = 0;
    await wait.takeBack();
    expect(host.calls).toEqual(['pauseAtEnd 2 false']);
  });

  it('carries on at Don’t Close a run that could not wait and was paused in its place', async () => {
    const asked = [slide('1'), slide('2')];
    const host = new FakeSolver(asked);
    host.refuse.add('2');
    const wait = new CloseWait(host, asked, MIN);
    expect(await wait.begin()).toEqual(['1']);
    await settle();
    host.calls.length = 0;
    await wait.takeBack();
    expect(host.calls.sort()).toEqual(['carryOn 2', 'pauseAtEnd 1 false']);
  });

  it('is taken back with a wait the Pause button’s Keep Searching took back', async () => {
    const asked = [slide('1'), slide('2')];
    const host = new FakeSolver(asked);
    const wait = new CloseWait(host, asked, MIN);
    await wait.begin();
    expect(wait.check()).toBe(false);
    // a run whose move has ended and saves itself: still waited for
    host.stopping.add('1');
    host.wishes.delete('1');
    expect(wait.check()).toBe(false);
    host.wishes.delete('2');
    expect(wait.check()).toBe(true);
    expect(await wait.done).toBe('takeBack');
    expect(wait.check()).toBe(false);
  });

  it('asks nothing of a solve with no problem id, or of a run that started after the question', async () => {
    const noId = slide('1');
    delete noId.problem;
    const host = new FakeSolver([slide('1'), slide('5')]);
    const wait = new CloseWait(host, [noId], MIN);
    expect(await wait.begin()).toEqual([]);
    // neither is known worth waiting for: both are paused at once
    expect(host.calls.sort()).toEqual(['pause 1', 'pause 5']);
  });
});
