// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the leaderboards show (src/challenge/standings.ts) and what a replay
// plays (src/challenge/stored-solve.ts, stage 7), without a page: a
// leaderboard reply read field by field (a row of the wrong kind refuses
// the page), the player's best solve among those kept and its words, the
// pages; a stored solve read back as the record that was sent and made
// ready to replay (its path, routes and places), and refused when it is of
// another board or version or is no solve; and the goal pictures of the
// /challenge/ page (src/challenge/goal-picture.ts).

import { describe, expect, it } from 'vitest';

import { CHALLENGES, challengeById, problemOf } from '../../../src/challenge/challenges.ts';
import type { Challenge } from '../../../src/challenge/challenges.ts';
import { goalPicture } from '../../../src/challenge/goal-picture.ts';
import type { KeptSolve } from '../../../src/challenge/my-solves.ts';
import { routes } from '../../../src/challenge/rules/play.ts';
import { recordText, SOLVE_FORMAT, SOLVE_VERSION } from '../../../src/challenge/solve-format.ts';
import type { SolveRecord } from '../../../src/challenge/solve-format.ts';
import {
  allStandingsOf,
  bestIds,
  bestOf,
  bestText,
  dateText,
  freshlySolved,
  myIds,
  nameText,
  pageAsked,
  pageCount,
  standingsOf,
} from '../../../src/challenge/standings.ts';
import { replayableOf, storedSolveOf } from '../../../src/challenge/stored-solve.ts';

function challenge(id: string): Challenge {
  const c = challengeById(id, true);
  if (c === undefined) {
    throw new Error(id);
  }
  return c;
}

const TEST = challenge('test-nested');

const ROW = {
  rank: 1,
  id: '01m8rqkqg0seed000000000001',
  name: 'Ada',
  moves: 5,
  durationMs: 4000,
  timed: true,
  created: 1_796_126_400_000,
};

const reply = (rows: unknown[], extra: Record<string, unknown> = {}): Record<string, unknown> => ({
  challenge: TEST.id,
  puzzle: TEST.puzzle,
  total: rows.length,
  offset: 0,
  limit: 10,
  rows,
  ...extra,
});

function kept(over: Partial<KeptSolve>): KeptSolve {
  return {
    challenge: TEST.id,
    puzzle: TEST.puzzle,
    game: 1,
    moves: 5,
    durationMs: 4000,
    solvedAt: 1000,
    state: 'recorded',
    id: 'a',
    ...over,
  };
}

describe('a leaderboard reply', () => {
  it('is read row by row', () => {
    expect(standingsOf(reply([ROW, { ...ROW, rank: 2, id: 'b', name: '' }]), TEST)).toEqual({
      challenge: TEST.id,
      puzzle: TEST.puzzle,
      total: 2,
      offset: 0,
      rows: [ROW, { ...ROW, rank: 2, id: 'b', name: '' }],
    });
  });

  it("is refused when it is another board's or version's, or a row is no row", () => {
    expect(standingsOf(reply([ROW], { challenge: 'heart8-b1' }), TEST)).toBeNull();
    expect(standingsOf(reply([ROW], { puzzle: 'test-nested-v0-0' }), TEST)).toBeNull();
    expect(standingsOf(reply([ROW], { total: -1 }), TEST)).toBeNull();
    expect(standingsOf(reply([ROW], { rows: 'none' }), TEST)).toBeNull();
    for (const bad of [
      { ...ROW, name: 7 },
      { ...ROW, moves: 1.5 },
      { ...ROW, timed: 1 },
      { ...ROW, created: '2026' },
      null,
    ]) {
      expect(standingsOf(reply([ROW, bad]), TEST), JSON.stringify(bad)).toBeNull();
    }
  });

  it('names a blank name Anonymous, and dates a row in words', () => {
    expect(nameText('')).toBe('Anonymous');
    expect(nameText('<b>Ada</b>')).toBe('<b>Ada</b>');
    expect(dateText(new Date(2026, 11, 1, 12).getTime())).toBe('1 December 2026');
    expect(dateText(new Date(2027, 0, 31).getTime())).toBe('31 January 2027');
  });

  it('pages fifty at a time, the page asked for held to those there are', () => {
    expect(pageCount(0, 50)).toBe(1);
    expect(pageCount(50, 50)).toBe(1);
    expect(pageCount(51, 50)).toBe(2);
    expect(pageAsked(null)).toBe(1);
    expect(pageAsked('3')).toBe(3);
    expect(pageAsked('3', 2)).toBe(2);
    for (const bad of ['0', '-1', 'x', '1.5', '9999999']) {
      expect(pageAsked(bad), bad).toBe(1);
    }
  });
});

describe('the reply of every leaderboard at once', () => {
  const B1 = challenge('heart8-b1');
  const b1 = (rows: unknown[]): Record<string, unknown> =>
    reply(rows, { challenge: B1.id, puzzle: B1.puzzle });

  it("is read board by board, with the ranks of the player's solves", () => {
    const all = allStandingsOf(
      {
        boards: [b1([]), reply([ROW])],
        mine: [{ id: ROW.id, challenge: TEST.id, puzzle: TEST.puzzle, rank: 1, total: 1 }],
      },
      [B1, TEST],
    );
    expect(all?.boards.get(TEST.id)?.rows).toEqual([ROW]);
    expect(all?.boards.get(B1.id)?.total).toBe(0);
    expect([...(all?.ranks ?? [])]).toEqual([[ROW.id, 1]]);
    // without mine: no ranks
    expect(allStandingsOf({ boards: [reply([ROW])] }, [TEST])?.ranks.size).toBe(0);
  });

  it('leaves out the boards not asked about, of another version or not of the form, and ranks that are none', () => {
    const all = allStandingsOf(
      {
        boards: [
          b1([]),
          reply([ROW], { puzzle: 'test-nested-v0-0' }),
          reply([{ ...ROW, rank: 'first' }]),
          null,
          7,
        ],
        mine: [
          { id: 'a', rank: 0 },
          { id: 'b', rank: 1.5 },
          { rank: 3 },
          null,
          { id: 'c', rank: 4 },
        ],
      },
      [TEST],
    );
    expect([...(all?.boards.keys() ?? [])]).toEqual([]);
    expect([...(all?.ranks ?? [])]).toEqual([['c', 4]]);
    expect(allStandingsOf({ boards: 'none' }, [TEST])).toBeNull();
    expect(allStandingsOf({}, [TEST])).toBeNull();
    expect(allStandingsOf({ boards: [], mine: {} }, [TEST])).toBeNull();
  });

  it("asks for the player's best solve on each board, one a board", () => {
    const list = [
      kept({ id: 'long', moves: 9 }),
      kept({ id: 'best', moves: 5 }),
      kept({ id: 'b1', challenge: B1.id, puzzle: B1.puzzle, moves: 400 }),
      kept({ id: 'b1-old', challenge: B1.id, puzzle: 'heart8-v0-0', moves: 300 }),
      kept({ id: 'pending', state: 'pending', moves: 1 }),
    ];
    expect(bestIds(list, [B1, challenge('heart8-b2'), TEST])).toEqual(['b1', 'best']);
    expect(bestIds([], CHALLENGES)).toEqual([]);
  });
});

describe("the player's best", () => {
  it('is the fewest moves, then the earlier solve, whatever the times', () => {
    const list = [
      kept({ id: 'long', moves: 9, solvedAt: 100 }),
      kept({ id: 'fast', moves: 5, timed: true, durationMs: 1000, solvedAt: 3000 }),
      kept({ id: 'late', moves: 5, timed: true, durationMs: 4000, solvedAt: 2000 }),
      kept({ id: 'best', moves: 5, timed: false, durationMs: 9000, solvedAt: 1500 }),
    ];
    expect(bestOf(list, TEST)?.id).toBe('best');
    expect(bestOf(list.slice(0, 3), TEST)?.id).toBe('late');
    expect(bestText(5, 57)).toBe('Your best: #57, 5 moves');
    expect(bestText(1)).toBe('Your best: 1 move');
  });

  it("counts only recorded solves of this board's version", () => {
    const list = [
      kept({ id: 'pending', state: 'pending', moves: 3 }),
      kept({ id: 'refused', state: 'refused', moves: 3 }),
      kept({ id: 'old', puzzle: 'test-nested-v0-0', moves: 3 }),
      kept({ id: 'other', challenge: 'heart8-b1', moves: 3 }),
      kept({ moves: 3, id: undefined }),
      kept({ id: 'mine', moves: 4 }),
    ];
    expect(bestOf(list, TEST)?.id).toBe('mine');
    expect([...myIds(list, TEST)]).toEqual(['mine']);
    expect(bestOf([], TEST)).toBeUndefined();
  });

  it('asks for a fresh leaderboard within a minute of a solve', () => {
    const list = [kept({ solvedAt: 100_000 })];
    expect(freshlySolved(list, TEST, 159_000)).toBe(true);
    expect(freshlySolved(list, TEST, 161_000)).toBe(false);
    expect(freshlySolved(list, challenge('heart8-b1'), 101_000)).toBe(false);
  });
});

/** The test challenge's known solution, as a log. */
const LOG = [
  [1, 0, 6],
  [2, -1, 1],
  [0, -6, 0],
];

const RECORD: SolveRecord = {
  format: SOLVE_FORMAT,
  version: SOLVE_VERSION,
  challenge: TEST.id,
  puzzle: TEST.puzzle,
  app: '2.2.0+abc',
  // an undone move and a merge on the way: the path is the three moves
  log: [[1, 0, 2], [1, 0, 4], [2, -1, 1], 'u', 'r', ...LOG.slice(2)],
  t: [0, 300, 700, 900, 1000, 1400],
};

/** The record as GET /v1/solves/:id gives it: the server's fields after the record's. */
const stored = (
  record: SolveRecord,
  extra: Record<string, unknown> = {},
): Record<string, unknown> =>
  JSON.parse(
    `${recordText(record).slice(0, -1)},${JSON.stringify({
      id: '01m8rqkqg0seed000000000001',
      moves: 3,
      durationMs: 1400,
      timed: true,
      created: 1_796_126_400_000,
      name: 'Ada',
      ...extra,
    }).slice(1)}`,
  ) as Record<string, unknown>;

describe('a stored solve', () => {
  it('is read back as the record that was sent and what the server added', () => {
    expect(storedSolveOf(stored(RECORD))).toEqual({
      id: '01m8rqkqg0seed000000000001',
      name: 'Ada',
      moves: 3,
      durationMs: 1400,
      timed: true,
      created: 1_796_126_400_000,
      record: RECORD,
    });
  });

  it('is refused when a field of either is missing or wrong', () => {
    expect(storedSolveOf(stored(RECORD, { name: null }))).toBeNull();
    expect(storedSolveOf(stored(RECORD, { timed: 'yes' }))).toBeNull();
    expect(storedSolveOf(stored(RECORD, { extra: 1 }))).toBeNull();
    expect(storedSolveOf(stored({ ...RECORD, log: [] }))).toBeNull();
    const noDate = stored(RECORD);
    delete noDate.created;
    expect(storedSolveOf(noDate)).toBeNull();
  });

  it('replays its counted path, each move along its route, the places after each', () => {
    const ready = replayableOf(TEST, RECORD);
    if (typeof ready === 'string') {
      throw new Error(ready);
    }
    expect(ready.path.map((m) => [...m.movers, m.by[0], m.by[1]])).toEqual(LOG);
    expect(ready.routes).toEqual(routes(ready.problem, ready.path));
    expect(ready.routes.map((r) => [r[0], r.at(-1)])).toEqual(
      LOG.map((m) => [
        [0, 0],
        [m.at(-2), m.at(-1)],
      ]),
    );
    expect(ready.places).toHaveLength(4);
    const start = ready.problem.pieces.map((p) => [p.at[0], p.at[1], 0]);
    expect(ready.places[0]).toEqual(start);
    // the cup and then its piece moved, the Heart last
    expect(ready.places[1]?.[1]).toEqual([0, 6, 0]);
    expect(ready.places[3]?.[0]).toEqual([0, 0, 0]);
  });

  it('is not replayed on another board, another version, or when it is no solve', () => {
    expect(replayableOf(challenge('heart8-b1'), RECORD)).toBe('version');
    expect(replayableOf(TEST, { ...RECORD, puzzle: 'test-nested-v0-0123456789abcdef' })).toBe(
      'version',
    );
    expect(replayableOf(TEST, { ...RECORD, log: LOG.slice(0, 2), t: [0, 300] })).toBe('broken');
    expect(replayableOf(TEST, { ...RECORD, log: [[0, 5, 5]], t: [0] })).toBe('broken');
  });
});

describe('the goal pictures', () => {
  it('draw the floor and every piece on its goal, named, y up', () => {
    const c = challenge('heart8-b1');
    const problem = problemOf(c);
    if (problem === undefined) {
      throw new Error('no problem');
    }
    const svg = goalPicture(problem, 'The goal of <Board 1>');
    expect(svg).toMatch(
      /^<svg [^>]*viewBox="0 0 240 180" role="img" aria-label="The goal of &#60;Board 1&#62;">/,
    );
    expect(svg).toContain('<path class="floor" d="M0 170h240v10h-240z');
    // every piece filled in its color, the blocks first, so the pieces show in their pockets
    const fills = [...svg.matchAll(/<path fill="(#[0-9a-f]{6})"/g)].map((m) => m[1]);
    expect(fills).toHaveLength(problem.pieces.length);
    const sizeOf = new Map(problem.pieces.map((p) => [p.color, p.cells.length]));
    const sizes = fills.map((f) => sizeOf.get(f ?? '') ?? 0);
    expect(sizes).toEqual([...sizes].sort((a, b) => b - a));
    expect(new Set(fills)).toEqual(new Set(problem.pieces.map((p) => p.color)));
    // names by their first word: the Holes twice, a block on its rim
    expect([...svg.matchAll(/>Hole</g)]).toHaveLength(2);
    expect(svg).toContain('>Blank<');
    // the 1 block's goal is its lowest corner (0, 12): its rim's middle, near the top as drawn
    expect(svg).toMatch(/<text x="30" y="55"[^>]*>1<\/text>/);
  });

  it('give each board its own goal, and draw unnamed pieces without names', () => {
    const pictures = CHALLENGES.map((c) => {
      const p = problemOf(c);
      return p === undefined ? '' : goalPicture(p, c.title);
    });
    expect(new Set(pictures).size).toBe(CHALLENGES.length);
    expect(pictures.at(-1)).not.toContain('<text');
  });
});
