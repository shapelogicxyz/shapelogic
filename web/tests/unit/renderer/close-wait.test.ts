// SPDX-License-Identifier: GPL-3.0-or-later
//
// A close that waits for the end of the move (solver/close-wait.ts;
// docs/PLAN_FINISHED/SLIDE-RESUME-PAUSE-PLAN.md step 5.2): which runs it
// waits for and which it pauses at once, a run that cannot wait after all,
// how the wait ends (every run ended, Close Now, Don't Close), what Don't
// Close takes back and carries on, and a wait the Pause button's Keep
// Searching takes back. Audit B's fixes: the waits asked before the
// unsaved-changes question and the other runs paused only after it, a
// Cancel there taking the waits back (finding 4); a close given up after
// its wait (its Save failed) carrying on what it paused and saying the
// moves it cut (finding 1); and never carrying on a run the user had
// paused, or asked to pause, before the close (finding 2). A fake Solver
// stands in for workspace.ts. Audit D's M7: a second close's pauses at
// once added to what the first's hold.

import { describe, expect, it } from 'vitest';

import { CloseWait, joinPauses, pausedAtOnce } from '../../../src/renderer/solver/close-wait.ts';
import type {
  CarryOn,
  CloseWaitHost,
  CloseWaitRun,
} from '../../../src/renderer/solver/close-wait.ts';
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
    kept: null,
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
  /** The runs a stop asked before is ending (the user's Pause Now, an abort). */
  readonly ending = new Set<string>();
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
      stopping: this.stopping.has(problem) || this.ending.has(problem),
      ending: this.ending.has(problem),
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

  carryOn(problem: string, how: CarryOn): Promise<void> {
    this.calls.push(`carryOn ${problem} ${how}`);
    return Promise.resolve();
  }
}

/** Lets the promises and the zero timers queued so far run. */
const settle = (): Promise<void> => new Promise((resolve) => setTimeout(resolve, 5));

/** The wait's pauses at once, as the unsaved-changes answer comes at once: the waits asked, then the other runs paused. */
async function begin(wait: CloseWait): Promise<readonly string[]> {
  await wait.ask();
  return wait.pauseOthers();
}

describe('a close that waits for the end of the move', () => {
  it('waits for the sliding runs worth waiting for and pauses the rest at once', async () => {
    const asked = [slide('1'), slide('2', 0.5), brick('3'), slide('4', 92, false)];
    const host = new FakeSolver(asked);
    const wait = new CloseWait(host, asked, MIN);
    expect(await begin(wait)).toEqual(['1']);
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
    expect(await begin(wait)).toEqual(['1', '2']);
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
    expect(await begin(wait)).toEqual([]);
    expect(host.calls).toEqual(['pauseAtEnd 1 true', 'pause 1']);
    expect(await wait.done).toBe('ended');
  });

  it('does not pause a refused run that has ended meanwhile', async () => {
    const asked = [slide('1')];
    const host = new FakeSolver(asked);
    host.refuse.add('1');
    host.end('1');
    const wait = new CloseWait(host, asked, MIN);
    expect(await begin(wait)).toEqual([]);
    expect(host.calls).toEqual([]);
    expect(await wait.done).toBe('ended');
  });

  it('Close Now pauses each run still waited for at once', async () => {
    const asked = [slide('1'), slide('2')];
    const host = new FakeSolver(asked);
    const wait = new CloseWait(host, asked, MIN);
    await begin(wait);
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
    expect(await begin(wait)).toEqual(['1', '2']);
    await settle();
    host.calls.length = 0;
    await wait.takeBack();
    expect(await wait.done).toBe('takeBack');
    expect(host.calls.sort()).toEqual(['carryOn 3 now', 'pauseAtEnd 1 false']);
    expect(host.wishes.has('2')).toBe(true);
  });

  it('Don’t Close carries on, where it paused at its move’s end, a run waited for that has ended already', async () => {
    const asked = [slide('1'), slide('2')];
    const host = new FakeSolver(asked);
    const wait = new CloseWait(host, asked, MIN);
    await begin(wait);
    host.end('1');
    await settle();
    host.calls.length = 0;
    await wait.takeBack();
    expect(host.calls.sort()).toEqual(['carryOn 1 atEnd', 'pauseAtEnd 2 false']);
  });

  it('carries on at Don’t Close a run that could not wait and was paused in its place', async () => {
    const asked = [slide('1'), slide('2')];
    const host = new FakeSolver(asked);
    host.refuse.add('2');
    const wait = new CloseWait(host, asked, MIN);
    expect(await begin(wait)).toEqual(['1']);
    await settle();
    host.calls.length = 0;
    await wait.takeBack();
    expect(host.calls.sort()).toEqual(['carryOn 2 now', 'pauseAtEnd 1 false']);
  });

  it('is taken back with a wait the Pause button’s Keep Searching took back', async () => {
    const asked = [slide('1'), slide('2')];
    const host = new FakeSolver(asked);
    const wait = new CloseWait(host, asked, MIN);
    await begin(wait);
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
    expect(await begin(wait)).toEqual([]);
    // neither is known worth waiting for: both are paused at once
    expect(host.calls.sort()).toEqual(['pause 1', 'pause 5']);
  });

  it('asks the waits at once and pauses the other runs only once the unsaved-changes answer is in', async () => {
    const asked = [slide('1'), brick('2')];
    const host = new FakeSolver(asked);
    const wait = new CloseWait(host, asked, MIN);
    expect(await wait.ask()).toEqual(['1']);
    expect(host.calls).toEqual(['pauseAtEnd 1 true']);
    expect(wait.over).toBe(false);
    expect(await wait.pauseOthers()).toEqual(['1']);
    expect(host.calls).toEqual(['pauseAtEnd 1 true', 'pause 2']);
    // asked again: nothing more
    expect(await wait.pauseOthers()).toEqual(['1']);
    expect(host.calls).toHaveLength(2);
  });

  it('given up before the other runs are paused (the unsaved-changes question canceled): the waits taken back, nothing paused', async () => {
    const asked = [slide('1'), slide('3'), brick('2')];
    const host = new FakeSolver(asked);
    // the user's own pause of run 3: left
    host.wishes.add('3');
    const wait = new CloseWait(host, asked, MIN);
    expect(await wait.ask()).toEqual(['1', '3']);
    host.calls.length = 0;
    await wait.giveUp();
    expect(await wait.done).toBe('takeBack');
    expect(host.calls).toEqual(['pauseAtEnd 1 false']);
    expect(host.wishes.has('3')).toBe(true);
    expect(wait.carried).toEqual(['1']);
    // the question's answer coming after all asks nothing
    expect(await wait.pauseOthers()).toEqual([]);
    expect(host.calls).toEqual(['pauseAtEnd 1 false']);
  });

  it('a move waited for that ends while the unsaved-changes question is open: the wait has ended, the others paused', async () => {
    const asked = [slide('1'), brick('2')];
    const host = new FakeSolver(asked);
    const wait = new CloseWait(host, asked, MIN);
    await wait.ask();
    host.end('1');
    await settle();
    expect(await wait.pauseOthers()).toEqual([]);
    expect(host.calls).toEqual(['pauseAtEnd 1 true', 'pause 2']);
    expect(await wait.done).toBe('ended');
  });

  it('a Cancel after the move waited for ended carries the run on, where it paused at its move’s end', async () => {
    const asked = [slide('1')];
    const host = new FakeSolver(asked);
    const wait = new CloseWait(host, asked, MIN);
    await wait.ask();
    host.end('1');
    await settle();
    host.calls.length = 0;
    await wait.giveUp();
    expect(host.calls).toEqual(['carryOn 1 atEnd']);
  });

  it('given up after its wait ended (its Save failed): the runs it paused go on, at once or at the end of their moves, and it says the moves it cut', async () => {
    // run 2 a short move cut at once, run 3 an assembly solve
    const asked = [slide('1'), slide('2', 0.5), brick('3')];
    const host = new FakeSolver(asked);
    const wait = new CloseWait(host, asked, MIN);
    expect(await begin(wait)).toEqual(['1']);
    host.end('1');
    expect(await wait.done).toBe('ended');
    await settle();
    host.calls.length = 0;
    // Don't Close can no longer come: the close goes on
    await wait.takeBack();
    expect(host.calls).toEqual([]);
    expect(wait.ending).toBe('ended');
    const back = { seen: false };
    void wait.takenBack.then(() => {
      back.seen = true;
    });
    await wait.giveUp();
    expect(host.calls.sort()).toEqual(['carryOn 1 atEnd', 'carryOn 2 now', 'carryOn 3 now']);
    expect([...wait.carried].sort()).toEqual(['1', '2', '3']);
    expect(wait.cut).toEqual([{ name: 'Problem 2', level: 179 }]);
    // the switches it held go on
    expect(wait.ending).toBe('takeBack');
    await settle();
    expect(back.seen).toBe(true);
    // once only
    await wait.giveUp();
    expect(host.calls).toHaveLength(3);
  });

  it('given up after Close Now: the runs it cut go on, and it says their moves', async () => {
    const asked = [slide('1'), slide('2')];
    const host = new FakeSolver(asked);
    // the user's pause of run 2, before the close: Close Now cuts it too, but it stays paused
    host.wishes.add('2');
    const wait = new CloseWait(host, asked, MIN);
    await begin(wait);
    await wait.now();
    expect(await wait.done).toBe('now');
    await settle();
    host.calls.length = 0;
    await wait.giveUp();
    expect(host.calls).toEqual(['carryOn 1 now']);
    expect(wait.cut).toEqual([
      { name: 'Problem 1', level: 179 },
      { name: 'Problem 2', level: 179 },
    ]);
  });

  it('Close Now leaves a run waited for whose move has ended, saving itself: nothing is left to cut', async () => {
    const asked = [slide('1'), slide('2')];
    const host = new FakeSolver(asked);
    const wait = new CloseWait(host, asked, MIN);
    await begin(wait);
    host.stopping.add('2');
    host.calls.length = 0;
    await wait.now();
    expect(host.calls).toEqual(['pause 1']);
    expect(wait.cut).toEqual([{ name: 'Problem 1', level: 179 }]);
  });

  it('never carries on a run the user had paused, or asked to pause at its move’s end, before the close (Audit B’s finding 2)', async () => {
    // run 2: Pause Now pressed just before the close, the run stopping (it
    // cannot wait then); run 3: the user's pause at the end of a short
    // move, not worth waiting for; run 4: worth waiting for, the user's
    // pause waiting, but refused (its move ended meanwhile); run 5: the
    // close's own to pause at once
    const asked = [slide('1'), slide('2', 92, false), slide('3', 0.5), slide('4'), brick('5')];
    const host = new FakeSolver(asked);
    host.ending.add('2');
    host.wishes.add('3');
    host.wishes.add('4');
    host.refuse.add('4');
    const wait = new CloseWait(host, asked, MIN);
    expect(await begin(wait)).toEqual(['1']);
    // all of them paused at once all the same, as Close Now pauses them
    expect(host.calls.sort()).toEqual([
      'pause 2',
      'pause 3',
      'pause 4',
      'pause 5',
      'pauseAtEnd 1 true',
      'pauseAtEnd 4 true',
    ]);
    // the move of run 2 was cut by the user's pause, not the close's
    expect(wait.cut).toEqual([
      { name: 'Problem 3', level: 179 },
      { name: 'Problem 4', level: 179 },
    ]);
    await settle();
    host.calls.length = 0;
    await wait.takeBack();
    expect(host.calls.sort()).toEqual(['carryOn 5 now', 'pauseAtEnd 1 false']);
    expect([...wait.carried].sort()).toEqual(['1', '5']);
  });
});

describe('the runs a close pauses at once', () => {
  it('are its own to carry on but one already ending or with a pause of the user’s waiting; their cut moves said', () => {
    const run = (problem: string, solve: MoveEndSolve, ending = false): CloseWaitRun => ({
      problem,
      solve,
      stopping: ending,
      ending,
      ageMs: 0,
    });
    const lastMerge = slide('4');
    if (lastMerge.move !== null) {
      lastMerge.move = { ...lastMerge.move, cut: false, lostMs: 0 };
    }
    const runs = [
      run('1', slide('1')),
      run('2', slide('2'), true),
      run('3', slide('3')),
      run('4', lastMerge),
      run('5', brick('5')),
    ];
    expect(pausedAtOnce(runs, (p) => p === '3')).toEqual({
      mine: ['1', '4', '5'],
      cut: [
        { name: 'Problem 1', level: 179 },
        { name: 'Problem 3', level: 179 },
      ],
    });
  });
});

describe('a second close’s pauses at once, while the first’s are written (Audit D’s M7)', () => {
  it('add to what the first holds: each run and move once, the first’s switches kept', () => {
    const first = {
      generation: 3,
      mine: ['p1', 'p2'],
      cut: [{ name: 'Problem p1', level: 179 }],
      switches: new Map([['p1', 'first switch of p1']]),
    };
    // the shutdown's, while New's Saving dialog shows: the first had
    // emptied the switches, so it holds none; it paused p3 as well
    const second = {
      generation: 3,
      mine: ['p2', 'p3'],
      cut: [
        { name: 'Problem p1', level: 179 },
        { name: 'Problem p3', level: 12 },
      ],
      switches: new Map([
        ['p1', 'second switch of p1'],
        ['p4', 'switch of p4'],
      ]),
    };
    const joined = joinPauses(first, second);
    expect(joined.generation).toBe(3);
    expect(joined.mine).toEqual(['p1', 'p2', 'p3']);
    expect(joined.cut).toEqual([
      { name: 'Problem p1', level: 179 },
      { name: 'Problem p3', level: 12 },
    ]);
    expect([...joined.switches]).toEqual([
      ['p1', 'first switch of p1'],
      ['p4', 'switch of p4'],
    ]);
    // the second holding nothing (as a close after New's pauses does) keeps the first's whole
    const none = joinPauses(first, { generation: 3, mine: [], cut: [], switches: new Map() });
    expect(none).toEqual(first);
  });
});
