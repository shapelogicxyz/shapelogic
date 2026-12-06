// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge page's game (src/challenge/progress.ts): actions logged
// with their times as the solve record wants them, the counted moves as
// the record derives them, the solve that ends the game, the record
// limit, and the game kept as text and read back (or dropped).

import { describe, expect, it } from 'vitest';

import { challengeById, problemOf } from '../../../src/challenge/challenges.ts';
import type { Challenge } from '../../../src/challenge/challenges.ts';
import {
  act,
  canAct,
  clockText,
  countedMoves,
  elapsed,
  freshProgress,
  gameFull,
  ordinal,
  progressText,
  recordable,
  restoreProgress,
  storageKey,
} from '../../../src/challenge/progress.ts';
import type { Progress } from '../../../src/challenge/progress.ts';
import { push } from '../../../src/challenge/rules/play.ts';
import {
  MAX_LOG,
  MAX_MS,
  MIN_MOVE_MS,
  parseRecord,
  pathOf,
  verify,
} from '../../../src/challenge/solve-format.ts';
import type { Action } from '../../../src/challenge/solve-format.ts';
import type { ProblemSnapshot } from '../../../src/challenge/snapshot.ts';
import { placesAt } from '../../../src/renderer/play/game.ts';

function testChallenge(): { challenge: Challenge; problem: ProblemSnapshot } {
  const challenge = challengeById('test-nested', true);
  const problem = challenge === undefined ? undefined : problemOf(challenge);
  if (challenge === undefined || problem === undefined) {
    throw new Error('no test challenge');
  }
  return { challenge, problem };
}

const { challenge, problem } = testChallenge();

// the test challenge's solution: the cup up alone, its piece round into
// the Heart's pocket's place, the Heart left
const SOLUTION: Action[] = [
  [1, 0, 6],
  [2, -1, 1],
  [0, -6, 0],
];

/** The actions made one after another, a second apart from T0. */
const T0 = 1_700_000_000_000;
function play(
  actions: readonly Action[],
  gap = 1000,
  from: Progress = freshProgress(problem),
): Progress {
  let p = from;
  for (const [i, a] of actions.entries()) {
    p = act(problem, p, a, T0 + i * gap);
  }
  return p;
}

describe('progress', () => {
  it('logs each action with its time from the first', () => {
    const p = play([[1, 0, 6], 'u', 'r']);
    expect(p.log).toEqual([[1, 0, 6], 'u', 'r']);
    expect(p.t).toEqual([0, 1000, 2000]);
    expect(p.t0).toBe(T0);
    expect(countedMoves(p)).toBe(1);
    expect(elapsed(p, T0 + 5000)).toBe(5000);
  });

  it('logs a move at least the record floor after the action before it, and never back in time', () => {
    const p = play([[1, 0, 6], 'u', 'r', [2, 0, 1]], 10);
    expect(p.t).toEqual([0, 10, 20, 20 + MIN_MOVE_MS]);
    const q = act(problem, p, 'u', T0 - 5000);
    expect(q.t.at(-1)).toBe(20 + MIN_MOVE_MS);
  });

  it('ends at the solve: the timer stops and nothing more is taken', async () => {
    const p = play(SOLUTION);
    expect(p.solved).toBe(true);
    expect(countedMoves(p)).toBe(3);
    expect(elapsed(p, T0 + 99_000)).toBe(2000);
    for (const a of ['u', 'r', '0', [0, 6, 0]] as Action[]) {
      expect(canAct(p, a)).toBe(false);
      expect(act(problem, p, a, T0 + 3000)).toBe(p);
    }
    // the page's log and times are a record the server verifies
    const record = parseRecord({
      format: 'shapelogic-challenge-solve',
      version: 1,
      challenge: challenge.id,
      puzzle: challenge.puzzle,
      app: '0.0.0+test',
      log: p.log,
      t: p.t,
    });
    if ('reason' in record) {
      throw new Error(record.reason);
    }
    const v = await verify(record, challenge, problem);
    expect('reason' in v ? v : v.moves).toBe(3);
  });

  it('logs a push of a row as its moves, each the record floor after the one before, which the server accepts', async () => {
    // the cup up alone; the Heart dragged left pushes the cup's piece ahead
    // of it (the rules' push: the piece by 1, then the Heart by 2); the piece
    // up into the Heart's pocket's place; the Heart left onto its goal
    const cupUp = play([[1, 0, 6]]);
    const pushed = push(problem, placesAt(cupUp.game), [0], [-1, 0]);
    expect(pushed.lengths.map((l) => l.moves)).toEqual([
      [
        { movers: [2], by: [-1, 0] },
        { movers: [0], by: [-2, 0] },
      ],
    ]);
    const row: Action[] = [
      [2, -1, 0],
      [0, -2, 0],
    ];
    // the page makes a push's moves at one moment (page.ts's actAll)
    let p = cupUp;
    for (const a of row) {
      p = act(problem, p, a, T0 + 1000);
    }
    expect(p.t).toEqual([0, 1000, 1000 + MIN_MOVE_MS]);
    expect(countedMoves(p)).toBe(3);
    // moves made at one moment as the game's first actions: from 0, the floor apart
    let first = freshProgress(problem);
    for (const a of [
      [1, 0, 1],
      [2, 0, 1],
    ] as Action[]) {
      first = act(problem, first, a, T0);
    }
    expect(first.t).toEqual([0, MIN_MOVE_MS]);
    // the clock runs ahead of the game's time by the floor a pushed move, until a pause
    expect(elapsed(first, T0)).toBe(MIN_MOVE_MS);
    expect(elapsed(first, T0 + 5000)).toBe(5000);
    p = act(problem, p, [2, 0, 1], T0 + 2000);
    p = act(problem, p, [0, -4, 0], T0 + 3000);
    expect(p.solved).toBe(true);
    expect(countedMoves(p)).toBe(5);
    const record = parseRecord({
      format: 'shapelogic-challenge-solve',
      version: 1,
      challenge: challenge.id,
      puzzle: challenge.puzzle,
      app: '0.0.0+test',
      log: p.log,
      t: p.t,
    });
    if ('reason' in record) {
      throw new Error(record.reason);
    }
    const v = await verify(record, challenge, problem);
    expect('reason' in v ? v : v.moves).toBe(5);
    // a log with the push's moves closer than the floor is refused
    const quick = parseRecord({ ...record, t: [0, 1000, 1000 + MIN_MOVE_MS - 1, 2000, 3000] });
    if ('reason' in quick) {
      throw new Error(quick.reason);
    }
    expect(await verify(quick, challenge, problem)).toMatchObject({ reason: 'too_fast', at: 2 });
  });

  it('counts the moves as the record does: merges, Undo, Redo and Restart', () => {
    const p = play([[1, 0, 6], [2, 0, 1], [2, -1, 0], 'u', '0', [1, 0, 3], 'u', 'r']);
    expect(countedMoves(p)).toBe(pathOf(problem, p.log).length);
    expect(countedMoves(p)).toBe(1);
    expect(p.solved).toBe(false);
  });

  it('Undo, Redo and Restart only when they change the game', () => {
    const fresh = freshProgress(problem);
    expect(canAct(fresh, 'u')).toBe(false);
    expect(canAct(fresh, 'r')).toBe(false);
    expect(canAct(fresh, '0')).toBe(false);
    expect(act(problem, fresh, 'u', T0)).toBe(fresh);
    const p = play([[1, 0, 6], 'u']);
    expect(canAct(p, 'u')).toBe(false);
    expect(canAct(p, 'r')).toBe(true);
    expect(canAct(p, '0')).toBe(true);
  });

  it('has a full log past MAX_LOG actions: nothing of that game is recorded, whatever is undone', () => {
    // one move, then Undo and Redo in turn up to the limit
    const actions: Action[] = [[1, 0, 6]];
    while (actions.length < MAX_LOG) {
      actions.push(actions.length % 2 === 1 ? 'u' : 'r');
    }
    let p = play(actions);
    const now = T0 + 1000 * MAX_LOG;
    expect(p.log.length).toBe(MAX_LOG);
    expect(gameFull(p, now)).toBe(null);
    expect(recordable(challenge, p, now)).toBe(true);
    const last = actions.length % 2 === 1 ? 'u' : 'r';
    p = act(problem, p, last, now);
    expect(p.log.length).toBe(MAX_LOG + 1);
    expect(gameFull(p, now)).toBe('log');
    expect(recordable(challenge, p, now)).toBe(false);
    // the counted moves are within the limit all the while, and Undo does not help
    expect(countedMoves(p)).toBeLessThanOrEqual(1);
    const undone = act(problem, p, canAct(p, 'u') ? 'u' : 'r', now + 1000);
    expect(recordable(challenge, undone, now + 1000)).toBe(false);
    // a game begun again has room
    expect(gameFull(freshProgress(problem), now)).toBe(null);
  });

  it('is full once its first move is further back than a record may reach (MAX_MS)', () => {
    // two moves of the solution, the game left open
    const p = play(SOLUTION.slice(0, 2));
    const last = T0 + 1000;
    expect(gameFull(p, last + 60_000)).toBe(null);
    expect(gameFull(p, T0 + MAX_MS)).toBe(null);
    // a year and a day on: not recordable before any action, nor after one
    const late = T0 + MAX_MS + 1;
    expect(gameFull(p, late)).toBe('time');
    expect(recordable(challenge, p, late)).toBe(false);
    const solved = act(problem, p, SOLUTION[2] ?? 'u', late);
    expect(solved.solved).toBe(true);
    expect(solved.t.at(-1)).toBe(MAX_MS + 1);
    expect(gameFull(solved, late)).toBe('time');
    expect(recordable(challenge, solved, late + 5000)).toBe(false);
    // as the server would have it: the record is no record
    const record = parseRecord({
      format: 'shapelogic-challenge-solve',
      version: 1,
      challenge: challenge.id,
      puzzle: challenge.puzzle,
      app: '0.0.0',
      log: solved.log,
      t: solved.t,
    });
    expect(record).toMatchObject({ reason: 'bad_record' });
    // a solve within the year is recordable, whenever it is looked at after
    const inTime = act(problem, p, SOLUTION[2] ?? 'u', T0 + MAX_MS);
    expect(recordable(challenge, inTime, T0 + 3 * MAX_MS)).toBe(true);
    // a game begun again has its year
    expect(gameFull(freshProgress(problem), late)).toBe(null);
  });

  it('is recordable within the record limit, and again after Undo', () => {
    // the cup and its piece up and down in turn: six moves, the limit five
    const six: Action[] = [
      [1, 0, 1],
      [2, 0, 1],
      [1, 0, 1],
      [2, 0, -1],
      [1, 0, -1],
      [2, 0, 1],
    ];
    const p = play(six.slice(0, 5));
    expect(recordable(challenge, p, T0 + 9000)).toBe(true);
    const over = play(six);
    expect(countedMoves(over)).toBe(6);
    expect(recordable(challenge, over, T0 + 9000)).toBe(false);
    expect(recordable(challenge, act(problem, over, 'u', T0 + 9000), T0 + 9000)).toBe(true);
  });

  it('is kept as text and read back, solved or not', () => {
    for (const actions of [[], [[1, 0, 6], 'u'], SOLUTION] as Action[][]) {
      const p = play(actions);
      const back = restoreProgress(problem, progressText(p));
      expect(back).toEqual(p);
    }
  });

  it('drops kept text that is no game of this problem', () => {
    const good = JSON.parse(progressText(play([[1, 0, 6]]))) as Record<string, unknown>;
    const bad = [
      'not json',
      '[]',
      JSON.stringify({ ...good, v: 2 }),
      JSON.stringify({ ...good, t: [] }),
      JSON.stringify({ ...good, t0: 'then' }),
      JSON.stringify({ ...good, log: [[9, 0, 6]] }),
      JSON.stringify({ ...good, log: [[1, 0, 7]] }),
      JSON.stringify({ ...good, log: ['x'] }),
      JSON.stringify({ ...good, log: [[1, 0.5, 6]] }),
      JSON.stringify({ v: 1, t0: T0, log: [[1, 0, 6], 'u'], t: [5, 1] }),
    ];
    for (const text of bad) {
      expect(restoreProgress(problem, text), text).toBeNull();
    }
  });

  it('is kept per challenge and puzzle version', () => {
    expect(storageKey(challenge)).toBe(`sl-challenge:test-nested:${challenge.puzzle}`);
  });

  it('shows the time as minutes and seconds, then hours', () => {
    expect(clockText(0)).toBe('0:00');
    expect(clockText(7999)).toBe('0:07');
    expect(clockText(750_000)).toBe('12:30');
    expect(clockText(3_723_000)).toBe('1:02:03');
  });
});

describe('ordinal', () => {
  it('says a rank as the dialog does', () => {
    const cases: [number, string][] = [
      [1, '1st'],
      [2, '2nd'],
      [3, '3rd'],
      [4, '4th'],
      [11, '11th'],
      [12, '12th'],
      [13, '13th'],
      [21, '21st'],
      [22, '22nd'],
      [101, '101st'],
      [111, '111th'],
      [112, '112th'],
      [1003, '1003rd'],
    ];
    expect(cases.map(([n]) => ordinal(n))).toEqual(cases.map(([, text]) => text));
  });
});
