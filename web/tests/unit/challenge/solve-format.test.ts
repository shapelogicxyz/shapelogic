// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge's solve record (src/challenge/solve-format.ts): the record
// read strictly and written back, each limit, the counted path derived
// from the log as the app's game counts it (Undo, Redo, Restart, merges),
// the verification in its order (the record limit decided before the rules
// are asked anything: a spy on the rules module), and a path written as a
// moves file the app's reader takes.

import { describe, expect, it, vi } from 'vitest';

import { challengeById, problemOf } from '../../../src/challenge/challenges.ts';
import type { Challenge } from '../../../src/challenge/challenges.ts';
import * as rules from '../../../src/challenge/rules/play.ts';
import {
  actionMove,
  gameOf,
  isRecordable,
  isRefusal,
  MAX_LOG,
  MAX_MOVERS,
  MAX_MS,
  MAX_STEP,
  MAX_TOKEN,
  MIN_MOVE_MS,
  moveAction,
  parseRecord,
  pathHash,
  pathOf,
  pathText,
  recordText,
  RESEND_KEY,
  toSlmoves,
  verify,
} from '../../../src/challenge/solve-format.ts';
import type {
  Action,
  Refusal,
  SolveRecord,
  Verified,
} from '../../../src/challenge/solve-format.ts';
import type { ProblemSnapshot } from '../../../src/challenge/snapshot.ts';
import { made, newGame, restarted, sameMovers, seek } from '../../../src/renderer/play/game.ts';
import type { Cell, Game } from '../../../src/renderer/play/game.ts';
import { matchStart, parse, remap } from '../../../src/renderer/play/moves-file.ts';

// every function of the rules module a spy, still doing its work
vi.mock(import('../../../src/challenge/rules/play.ts'), async (original) => {
  const m = await original();
  return {
    ...m,
    reach: vi.fn(m.reach),
    reachAt: vi.fn(m.reachAt),
    checkMove: vi.fn(m.checkMove),
    checkMoveAt: vi.fn(m.checkMoveAt),
    isGoal: vi.fn(m.isGoal),
    replay: vi.fn(m.replay),
    replayFrom: vi.fn(m.replayFrom),
  };
});

const challenge = (id: string): Challenge => {
  const c = challengeById(id, true);
  if (c === undefined) {
    throw new Error(`no challenge ${id}`);
  }
  return c;
};
const problemFor = (c: Challenge): ProblemSnapshot => {
  const p = problemOf(c);
  if (p === undefined) {
    throw new Error(`no problem for ${c.id}`);
  }
  return p;
};

const TEST = challenge('test-nested');
const TEST_PROBLEM = problemFor(TEST);
const BOARD1 = challenge('heart8-b1');
const BOARD1_PROBLEM = problemFor(BOARD1);

// the test challenge's shortest solve, and solves of its record limit (5) and one more
const SOLVE3: Action[] = [
  [1, 0, 6],
  [2, -1, 1],
  [0, -6, 0],
];
const SOLVE5: Action[] = [
  [1, 0, 1],
  [2, 0, 1],
  [1, 0, 5],
  [0, -5, 0],
  [0, 2, -1, 0],
];
const SOLVE6: Action[] = [
  [1, 0, 1],
  [2, 0, 1],
  [1, 0, 4],
  [2, -1, 0],
  [1, 0, 1],
  [0, -6, 0],
];

// a record of the test challenge, an action every second
const recordOf = (log: Action[], c: Challenge = TEST, t?: number[]): SolveRecord => ({
  format: 'shapelogic-challenge-solve',
  version: 1,
  challenge: c.id,
  puzzle: c.puzzle,
  app: '2.2.0+0123abcd',
  log,
  t: t ?? log.map((_, i) => i * 1000),
});

const refusal = (v: SolveRecord | Refusal | Verified): Refusal => {
  if (!isRefusal(v)) {
    throw new Error('not refused');
  }
  return v;
};
const verified = (v: Verified | Refusal): Verified => {
  if (isRefusal(v)) {
    throw new Error(`refused: ${JSON.stringify(v)}`);
  }
  return v;
};
describe('the record read and written', () => {
  it('reads back what it writes, from the text or the value', () => {
    const r = recordOf([...SOLVE3, 'u', 'r', '0', ...SOLVE3]);
    expect(parseRecord(recordText(r))).toEqual(r);
    expect(parseRecord(JSON.parse(recordText(r)))).toEqual(r);
    const withToken = { ...r, token: 'abc.def' };
    expect(parseRecord(recordText(withToken))).toEqual(withToken);
    // a resend key, with a token and without; a record without one is the record it always was
    for (const resendKey of ['a'.repeat(22), 'q2hhbGxlbmdlLXJlc2VuZA', '-_'.repeat(32)]) {
      expect(RESEND_KEY.test(resendKey)).toBe(true);
      for (const keyed of [
        { ...r, resendKey },
        { ...withToken, resendKey },
      ]) {
        expect(parseRecord(recordText(keyed))).toEqual(keyed);
      }
    }
    expect(recordText({ ...withToken, resendKey: 'a'.repeat(22) })).toBe(
      `${recordText(withToken).slice(0, -1)},"resendKey":"${'a'.repeat(22)}"}`,
    );
    expect(recordText(r)).not.toContain('resendKey');
  });

  it('writes the fields in the format order', () => {
    const r = recordOf(SOLVE3);
    const shuffled = Object.fromEntries(Object.entries(r).reverse()) as unknown as SolveRecord;
    expect(Object.keys(JSON.parse(recordText(shuffled)) as object)).toEqual([
      'format',
      'version',
      'challenge',
      'puzzle',
      'app',
      'log',
      't',
    ]);
  });

  it('keeps a move as the page logs it', () => {
    const move = { movers: [3, 14], by: [6, 0, 0] as Cell };
    expect(moveAction(move)).toEqual([3, 14, 6, 0]);
    expect(actionMove([3, 14, 6, 0])).toEqual(move);
  });

  it.each([
    ['text that is no JSON', '{"format":'],
    ['a list', '[]'],
    ['null', 'null'],
    ['an unknown field', { extra: 1 }],
    ['another format', { format: 'shapelogic-moves' }],
    ['a newer version', { version: 2 }],
    ['a challenge that is no id', { challenge: 'Heart 8' }],
    ['a number for the puzzle', { puzzle: 7 }],
    ['an app with a space', { app: '2.2 beta' }],
    ['a token that is no string', { token: 5 }],
    ['a token too long', { token: 'x'.repeat(MAX_TOKEN + 1) }],
    ['a resend key that is no string', { resendKey: 5 }],
    ['a resend key too short', { resendKey: 'a'.repeat(21) }],
    ['a resend key too long', { resendKey: 'a'.repeat(65) }],
    ['a resend key of other characters', { resendKey: `${'a'.repeat(22)}+` }],
    ['a log that is no list', { log: 'u' }],
    ['an empty log', { log: [], t: [] }],
    ['times shorter than the log', { t: [0, 1000] }],
    ['an unknown action', { log: [[1, 0, 6], 'x', [0, -6, 0]] }],
    [
      'a move without a shift',
      {
        log: [
          [1, 0],
          [2, -1, 1],
          [0, -6, 0],
        ],
      },
    ],
    [
      'a move of a fraction',
      {
        log: [
          [1, 0, 0.5],
          [2, -1, 1],
          [0, -6, 0],
        ],
      },
    ],
    [
      'a move past the largest step',
      {
        log: [
          [1, 0, MAX_STEP + 1],
          [2, -1, 1],
          [0, -6, 0],
        ],
      },
    ],
    [
      'a move of a string',
      {
        log: [
          ['1', 0, 6],
          [2, -1, 1],
          [0, -6, 0],
        ],
      },
    ],
    ['a time below 0', { t: [0, -1, 2000] }],
    ['a time past a year', { t: [0, 1000, MAX_MS + 1] }],
    ['a time of a fraction', { t: [0, 1000.5, 2000] }],
  ])('refuses %s', (_what, change) => {
    const input =
      typeof change === 'string' ? change : JSON.stringify({ ...recordOf(SOLVE3), ...change });
    expect(refusal(parseRecord(input)).reason).toBe('bad_record');
  });

  it('holds a log to MAX_LOG actions and a move to MAX_MOVERS movers', () => {
    const long = (n: number): SolveRecord =>
      recordOf(
        Array.from({ length: n }, (): Action => 'u'),
        TEST,
        Array.from({ length: n }, (_, i) => i),
      );
    expect(isRefusal(parseRecord(recordText(long(MAX_LOG))))).toBe(false);
    expect(refusal(parseRecord(recordText(long(MAX_LOG + 1)))).reason).toBe('bad_record');
    const movers = (n: number): Action[] => [[...Array.from({ length: n }, (_, i) => i), 1, 0]];
    expect(isRefusal(parseRecord(recordText(recordOf(movers(MAX_MOVERS)))))).toBe(false);
    expect(refusal(parseRecord(recordText(recordOf(movers(MAX_MOVERS + 1))))).reason).toBe(
      'bad_record',
    );
  });
});

describe('the counted path', () => {
  it('is the moves made, one each', () => {
    expect(pathOf(TEST_PROBLEM, SOLVE3).map(moveAction)).toEqual(SOLVE3);
  });

  it('drops the moves undone, and the redo branch when a new move follows Undo', () => {
    const log: Action[] = [[1, 0, 6], [2, -1, 1], 'u', 'u', 'r', [3, 0, 1]];
    expect(pathOf(TEST_PROBLEM, log).map(moveAction)).toEqual([
      [1, 0, 6],
      [3, 0, 1],
    ]);
    // Redo with the branch gone, and Undo at the start, change nothing
    expect(pathOf(TEST_PROBLEM, [...log, 'r']).map(moveAction)).toEqual([
      [1, 0, 6],
      [3, 0, 1],
    ]);
    expect(pathOf(TEST_PROBLEM, ['u', [1, 0, 6], 'u', 'u']).length).toBe(0);
  });

  it('keeps moves undone at the end out of it, and puts them back with Redo', () => {
    expect(pathOf(TEST_PROBLEM, [...SOLVE3, 'u']).length).toBe(2);
    expect(pathOf(TEST_PROBLEM, [...SOLVE3, 'u', 'u', 'r', 'r']).map(moveAction)).toEqual(SOLVE3);
  });

  it('merges the same pieces moved again at once, in any order', () => {
    const log: Action[] = [
      [0, 2, 1, 0],
      [2, 0, 0, 2],
    ];
    expect(pathOf(TEST_PROBLEM, log).map(moveAction)).toEqual([[0, 2, 1, 2]]);
  });

  it('drops a merged move that comes to no distance', () => {
    const log: Action[] = [
      [1, 0, 6],
      [3, 0, 1],
      [3, 0, -1],
    ];
    expect(pathOf(TEST_PROBLEM, log).map(moveAction)).toEqual([[1, 0, 6]]);
  });

  it('starts again after Restart', () => {
    expect(pathOf(TEST_PROBLEM, [[3, 0, 1], [4, 1, 0], '0', ...SOLVE3]).map(moveAction)).toEqual(
      SOLVE3,
    );
    expect(pathOf(TEST_PROBLEM, [...SOLVE3, '0']).length).toBe(0);
  });

  it("counts as the app's game counts the same actions", () => {
    // random play on Board 1 with the app's game kept beside the log, its solved flags from the rules
    // mulberry32
    let seed = 7;
    const random = (n: number): number => {
      seed = (seed + 0x6d2b79f5) | 0;
      let x = Math.imul(seed ^ (seed >>> 15), 1 | seed);
      x = (x + Math.imul(x ^ (x >>> 7), 61 | x)) ^ x;
      return Math.floor((((x ^ (x >>> 14)) >>> 0) / 4294967296) * n);
    };
    const problem = BOARD1_PROBLEM;
    const start = problem.pieces.map((p): Cell => [p.at[0], p.at[1], 0]);
    let g: Game = newGame('b1', start, false);
    const log: Action[] = [];
    let longest = 0;
    let merged = 0;
    for (let i = 0; i < 2000; i++) {
      const roll = random(200);
      if (roll === 0) {
        g = restarted(g);
        log.push('0');
      } else if (roll < 16) {
        g = seek(g, g.at - 1);
        log.push('u');
      } else if (roll < 24) {
        g = seek(g, g.at + 1);
        log.push('r');
      } else {
        const places = pathOf(problem, log).reduce<number[][]>(
          (ps, m) => {
            for (const k of m.movers) {
              const p = ps[k];
              if (p !== undefined) {
                ps[k] = [(p[0] ?? 0) + m.by[0], (p[1] ?? 0) + m.by[1]];
              }
            }
            return ps;
          },
          problem.pieces.map((p) => [p.at[0], p.at[1]]),
        );
        const piece = random(problem.pieces.length);
        // mostly another group than the last move's, which would merge with it (one in ten does)
        const last = g.moves[g.at - 1];
        const groups = rules
          .reach(problem, places, piece)
          .filter((x) => x.stops.length > 0)
          .filter((x) => roll >= 180 || last === undefined || !sameMovers(x.movers, last.movers));
        const group = groups[random(Math.max(1, groups.length))];
        const stop = group?.stops[random(group.stops.length)];
        if (group !== undefined && stop !== undefined) {
          const move = { movers: group.movers, by: [stop.by[0], stop.by[1], 0] as Cell };
          const moved = places.map((p, k) =>
            move.movers.includes(k) ? [(p[0] ?? 0) + stop.by[0], (p[1] ?? 0) + stop.by[1]] : p,
          );
          const before = g.at;
          g = made(g, move, rules.isGoal(problem, moved));
          merged += g.at <= before ? 1 : 0;
          log.push(moveAction(move));
        }
      }
      const kept = gameOf(problem, log);
      expect(kept.moves).toEqual(g.moves);
      expect(kept.at).toBe(g.at);
      longest = Math.max(longest, g.at);
    }
    expect(pathOf(problem, log)).toEqual(g.moves.slice(0, g.at));
    expect(longest).toBeGreaterThan(30);
    expect(merged).toBeGreaterThan(5);
    expect(log.filter((a) => a === '0').length).toBeGreaterThan(3);
  });

  it('has one canonical text and hash whatever the movers order', async () => {
    const a = pathOf(TEST_PROBLEM, [[0, 2, 1, 0]]);
    const b = pathOf(TEST_PROBLEM, [[2, 0, 1, 0]]);
    expect(pathText(a)).toBe('0,2;1,0\n');
    expect(pathText(b)).toBe(pathText(a));
    expect(await pathHash(b)).toBe(await pathHash(a));
    // SHA-256 of the text, hex
    expect(await pathHash([])).toBe(
      'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855',
    );
    expect(await pathHash(a)).not.toBe(await pathHash(pathOf(TEST_PROBLEM, [[0, 2, 0, 1]])));
  });
});

describe('verify', () => {
  it('accepts a solve, with its counts, time and path hash', async () => {
    const r = recordOf(SOLVE3);
    const v = verified(await verify(r, TEST, TEST_PROBLEM));
    expect(v.moves).toBe(3);
    expect(v.actions).toBe(3);
    expect(v.durationMs).toBe(2000);
    expect(v.path.map(moveAction)).toEqual(SOLVE3);
    expect(v.pathHash).toMatch(/^[0-9a-f]{64}$/);
    expect(v.pathHash).toBe(await pathHash(v.path));
  });

  it('gives the same path hash to the same path played another way', async () => {
    const plain = verified(await verify(recordOf(SOLVE3), TEST, TEST_PROBLEM));
    const winding = recordOf([
      [3, 0, 1],
      'u',
      [1, 0, 2],
      [1, 0, 4],
      [2, -1, 1],
      'u',
      'r',
      [0, -6, 0],
    ]);
    const v = verified(await verify(winding, TEST, TEST_PROBLEM));
    expect(v.moves).toBe(3);
    expect(v.actions).toBe(8);
    expect(v.pathHash).toBe(plain.pathHash);
  });

  it('refuses a solve that ends off the goal', async () => {
    expect(await verify(recordOf(SOLVE3.slice(0, 2)), TEST, TEST_PROBLEM)).toEqual({
      reason: 'not_solved',
    });
    expect(await verify(recordOf([...SOLVE3, 'u']), TEST, TEST_PROBLEM)).toEqual({
      reason: 'not_solved',
    });
  });

  it('refuses an illegal move at its place in the path, in the rules words', async () => {
    // the cup's piece cannot go through the cup's wall to the left
    const log: Action[] = [[3, 0, 1], 'u', [2, -1, 0], ...SOLVE3];
    expect(await verify(recordOf(log), TEST, TEST_PROBLEM)).toEqual({
      reason: 'illegal_move',
      at: 0,
      detail: rules.REFUSALS.pieceCannot,
    });
  });

  it('refuses a record of another challenge or puzzle version', async () => {
    expect(
      refusal(await verify({ ...recordOf(SOLVE3), challenge: 'heart8-b1' }, TEST, TEST_PROBLEM))
        .reason,
    ).toBe('unknown_challenge');
    expect(
      refusal(await verify({ ...recordOf(SOLVE3), puzzle: 'test-nested-v0-0' }, TEST, TEST_PROBLEM))
        .reason,
    ).toBe('unknown_puzzle');
    expect(refusal(await verify(recordOf(SOLVE3), TEST, BOARD1_PROBLEM)).reason).toBe(
      'unknown_puzzle',
    );
  });

  it('refuses a move naming a piece twice or one there is not', async () => {
    const pieces = TEST_PROBLEM.pieces.length;
    for (const bad of [
      [pieces, 0, 1],
      [-1, 0, 1],
      [2, 2, 1, 0],
    ]) {
      expect(await verify(recordOf([...SOLVE3, bad]), TEST, TEST_PROBLEM)).toMatchObject({
        reason: 'bad_log',
        at: 3,
      });
    }
  });

  it('refuses times that do not start at 0 or go back', async () => {
    expect(await verify(recordOf(SOLVE3, TEST, [5, 1000, 2000]), TEST, TEST_PROBLEM)).toMatchObject(
      { reason: 'bad_times', at: 0 },
    );
    expect(await verify(recordOf(SOLVE3, TEST, [0, 2000, 1500]), TEST, TEST_PROBLEM)).toMatchObject(
      { reason: 'bad_times', at: 2 },
    );
  });

  it('refuses a move sooner than 100 ms after the action before it, but not an Undo', async () => {
    const t = (gap: number): number[] => [0, 1000, 1000 + gap];
    expect(await verify(recordOf(SOLVE3, TEST, t(MIN_MOVE_MS - 1)), TEST, TEST_PROBLEM)).toEqual({
      reason: 'too_fast',
      at: 2,
    });
    expect(
      isRefusal(await verify(recordOf(SOLVE3, TEST, t(MIN_MOVE_MS)), TEST, TEST_PROBLEM)),
    ).toBe(false);
    const log: Action[] = [...SOLVE3, 'u', 'r'];
    const r = recordOf(log, TEST, [0, 1000, 2000, 2010, 2020]);
    expect(isRefusal(await verify(r, TEST, TEST_PROBLEM))).toBe(false);
  });
});

describe('the record limit', () => {
  it('records a solve of the limit and not one more', async () => {
    expect(TEST.recordLimit).toBe(5);
    expect(isRecordable(TEST, 5)).toBe(true);
    expect(isRecordable(TEST, 6)).toBe(false);
    const five = verified(await verify(recordOf(SOLVE5), TEST, TEST_PROBLEM));
    expect(five.moves).toBe(5);
    // the six-move solve is legal: it is refused for its length alone
    expect(rules.replay(TEST_PROBLEM, pathOf(TEST_PROBLEM, SOLVE6))).toMatchObject({
      ok: true,
      solved: true,
    });
    expect(await verify(recordOf(SOLVE6), TEST, TEST_PROBLEM)).toEqual({
      reason: 'over_limit',
      detail: '6 moves',
    });
  });

  it('says over_limit for a path over the limit whatever else is wrong with the record', async () => {
    // a path over the limit is never looked at further (and never kept by the API): its
    // times going back, a first time that is not 0, a piece named twice, one there is not
    const pieces = TEST_PROBLEM.pieces.length;
    const long: [Action[], number[]][] = [
      [SOLVE6, [0, 1000, 2000, 1500, 4000, 5000]],
      [SOLVE6, [7, 1000, 2000, 3000, 4000, 5000]],
      [SOLVE6, [0, 1000, 2000, 2001, 4000, 5000]],
      [
        [...SOLVE6.slice(0, 5), [0, 0, -6, 0]],
        [0, 1000, 2000, 3000, 4000, 5000],
      ],
      [
        [...SOLVE6.slice(0, 5), [pieces, -6, 0]],
        [0, 1000, 2000, 3000, 4000, 5000],
      ],
    ];
    for (const [log, t] of long) {
      expect(await verify(recordOf(log, TEST, t), TEST, TEST_PROBLEM), JSON.stringify(t)).toEqual({
        reason: 'over_limit',
        detail: '6 moves',
      });
    }
    // within the limit the same faults are said
    expect(
      await verify(recordOf(SOLVE5, TEST, [0, 1000, 2000, 1500, 4000]), TEST, TEST_PROBLEM),
    ).toMatchObject({ reason: 'bad_times', at: 3 });
    expect(
      await verify(recordOf([...SOLVE5.slice(0, 4), [0, 0, -1, 0]]), TEST, TEST_PROBLEM),
    ).toMatchObject({ reason: 'bad_log', at: 4 });
  });

  it('refuses a path over the limit before the rules are asked anything', async () => {
    const spies = [
      rules.reach,
      rules.reachAt,
      rules.checkMove,
      rules.checkMoveAt,
      rules.isGoal,
      rules.replay,
      rules.replayFrom,
    ].map((f) => vi.mocked(f));
    for (const s of spies) {
      s.mockClear();
    }
    expect(refusal(await verify(recordOf(SOLVE6), TEST, TEST_PROBLEM)).reason).toBe('over_limit');
    // 1001 moves on Board 1, too fast and illegal too: the limit is what is said
    const log: Action[] = Array.from({ length: BOARD1.recordLimit + 1 }, (_, i) => [i % 2, 99, 0]);
    const r = recordOf(
      log,
      BOARD1,
      log.map(() => 0),
    );
    expect(refusal(await verify(r, BOARD1, BOARD1_PROBLEM))).toEqual({
      reason: 'over_limit',
      detail: '1001 moves',
    });
    for (const s of spies) {
      expect(s).not.toHaveBeenCalled();
    }
    // the same path one move shorter is within the limit: then the rules are asked
    const within = recordOf(
      log.slice(1),
      BOARD1,
      log.slice(1).map((_, i) => i * 1000),
    );
    expect(refusal(await verify(within, BOARD1, BOARD1_PROBLEM)).reason).toBe('illegal_move');
    expect(vi.mocked(rules.replay)).toHaveBeenCalledTimes(1);
  });

  it('records a long game again once Undo brings it back within the limit', async () => {
    expect(isRecordable(TEST, pathOf(TEST_PROBLEM, SOLVE6).length)).toBe(false);
    const log: Action[] = [...SOLVE6, 'u', 'u', 'u', 'u', 'u', 'u', ...SOLVE3];
    const v = verified(await verify(recordOf(log), TEST, TEST_PROBLEM));
    expect(v.moves).toBe(3);
    expect(v.actions).toBe(15);
  });
});

describe('the moves file', () => {
  it("is taken by the app's reader, fits the start and solves", () => {
    const path = pathOf(TEST_PROBLEM, SOLVE5);
    const file = parse(toSlmoves(TEST, TEST_PROBLEM, path));
    if (typeof file === 'string') {
      throw new Error(file);
    }
    expect(file.puzzle).toBe(TEST.title);
    expect(file.problem).toBe(TEST_PROBLEM.name);
    expect(file.rules).toEqual({ nestedSlides: true, partialNested: false, verticalMoves: false });
    expect(file.board.size).toEqual([...TEST_PROBLEM.size, 1]);
    expect(file.board.cells.replace(/0/g, '')).toHaveLength(TEST_PROBLEM.floor.length);
    // the board and pieces as sliding.playStart gives them (tests/engine/challenge-snapshot.test.ts)
    const board = {
      size: [...TEST_PROBLEM.size, 1],
      cells: TEST_PROBLEM.floor.map((c) => ({ at: [c[0], c[1], 0], state: 'empty' })),
    };
    const pieces = TEST_PROBLEM.pieces.map((p) => ({
      cells: p.cells.map((c) => [c[0], c[1], 0]),
      at: [p.at[0], p.at[1], 0],
    }));
    const map = matchStart(file, board, pieces);
    expect(map).toEqual(TEST_PROBLEM.pieces.map((_, i) => i));
    if (typeof map === 'string') {
      throw new Error(map);
    }
    const moves = remap(file.moves, map);
    expect(moves).toEqual(path);
    expect(rules.replay(TEST_PROBLEM, moves)).toMatchObject({ ok: true, solved: true });
  });
});
