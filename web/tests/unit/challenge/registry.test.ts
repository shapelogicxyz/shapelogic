// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge registry (src/challenge/challenges.ts) and its snapshots:
// each snapshot is of the file it names (its SHA-256), each challenge
// finds its problem, ids are unique, and no two challenges are the same
// game (the old file's Board 2 was Board 1 cell for cell).

import { createHash } from 'node:crypto';
import { readFileSync } from 'node:fs';
import { resolve } from 'node:path';

import { describe, expect, it } from 'vitest';

import {
  CHALLENGES,
  challengeById,
  problemOf,
  registryProblems,
  SNAPSHOTS,
} from '../../../src/challenge/challenges.ts';
import { puzzleVersion, sameGame } from '../../../src/challenge/snapshot.ts';
import type { ProblemSnapshot } from '../../../src/challenge/snapshot.ts';

const ROOT = resolve(import.meta.dirname, '../../../..');

const problem = (id: string): ProblemSnapshot => {
  const c = challengeById(id, true);
  const p = c === undefined ? undefined : problemOf(c);
  if (p === undefined) {
    throw new Error(`no problem for ${id}`);
  }
  return p;
};

describe('the challenge snapshots', () => {
  it.each(SNAPSHOTS.map((s) => [s.puzzle, s] as const))(
    '%s is of the file it names',
    (_name, s) => {
      expect(s.format).toBe('shapelogic-challenge-snapshot');
      expect(s.version).toBe(1);
      const bytes = readFileSync(resolve(ROOT, s.source));
      expect(createHash('sha256').update(bytes).digest('hex')).toBe(s.sha256);
    },
  );

  it('ship the real challenges from site/public/challenge/puzzles/', () => {
    for (const c of CHALLENGES.filter((x) => x.test !== true)) {
      const s = SNAPSHOTS.find((x) => puzzleVersion(x) === c.puzzle);
      expect(s?.source, c.id).toBe(`site/public/challenge/puzzles/${s?.puzzle ?? ''}.xmpuzzle`);
    }
  });

  it('have versions of their own', () => {
    const versions = SNAPSHOTS.map(puzzleVersion);
    expect(new Set(versions).size).toBe(versions.length);
    expect(new Set(SNAPSHOTS.map((s) => s.puzzle)).size).toBe(SNAPSHOTS.length);
  });
});

describe('the challenges', () => {
  it('have unique ids, their problems, record limits and no two alike', () => {
    expect(registryProblems()).toEqual([]);
    expect(CHALLENGES.map((c) => c.id)).toEqual([
      'heart8-b1',
      'heart8-b2',
      'heart8-b3',
      'kuroko-dairu',
      'climb12-b1',
      'climb12-b2',
      'climb12-b3',
      'climb12-b4',
      'climb15-b1',
      'climb15-b2',
      'climb15-b3',
      'climb15-b4',
      'climb24',
      'runaway',
      'puzzle-abc',
      'test-nested',
      'test-push',
    ]);
    for (const c of CHALLENGES) {
      expect(c.recordLimit, c.id).toBe(c.test === true ? 5 : 1000);
    }
  });

  it('are the three boards of 8 Heart, with nested slides on one layer', () => {
    for (const id of ['heart8-b1', 'heart8-b2', 'heart8-b3']) {
      const p = problem(id);
      expect(p.rules).toEqual({ nestedSlides: true, partialNested: false, verticalMoves: false });
      expect(p.size).toEqual([24, 18]);
      expect(p.floor).toHaveLength(24 * 18);
      // nine cups, the Heart, eight pieces and two Holes
      expect(p.pieces).toHaveLength(20);
      expect(p.goals.find((g) => g.pieces.length === 2)?.at).toHaveLength(2);
    }
    expect(problem('heart8-b1').name).toBe('Board 1 - Start / Goal');
  });

  it('are Kuroko & Dairu, Climb Pro, Runaway and Puzzle-ABC with their own rules on one layer', () => {
    const off = { nestedSlides: false, partialNested: false, verticalMoves: false };
    // Kuroko & Dairu: two crocodiles of four pieces and two big blocks, every piece with a goal
    const kd = problem('kuroko-dairu');
    expect(kd.rules).toEqual(off);
    expect(kd.size).toEqual([13, 9]);
    expect(kd.pieces).toHaveLength(10);
    expect(kd.goals).toHaveLength(10);
    // Climb Pro: one goal, the T piece's; the boards of a size share it and differ in their starts
    const climb = (id: string): ProblemSnapshot => problem(id);
    for (const [ids, size, pieces] of [
      [['climb12-b1', 'climb12-b2', 'climb12-b3', 'climb12-b4'], [5, 6], 11],
      [['climb15-b1', 'climb15-b2', 'climb15-b3', 'climb15-b4'], [5, 8], 14],
      [['climb24'], [7, 10], 23],
    ] as const) {
      for (const id of ids) {
        const p = climb(id);
        expect(p.rules, id).toEqual(off);
        expect(p.size, id).toEqual(size);
        expect(p.pieces, id).toHaveLength(pieces);
        expect(
          p.goals.map((g) => g.at.length),
          id,
        ).toEqual([1]);
        expect(p.pieces[p.goals[0]?.pieces[0] ?? -1]?.name, id).toBe('T Goal');
        // the same goal; the boards' pieces differ, so the T's place in the list may too
        const where = (q: ProblemSnapshot): unknown => q.goals.map((g) => [g.shape, g.at]);
        expect(where(p), id).toEqual(where(climb(ids[0])));
      }
    }
    expect(problem('climb12-b1').name).toBe('Climb Pro 12 (p1)');
    expect(problem('climb24').name).toBe('Climb Pro 24 (p1)');
    // Runaway: the Runner rides in the Car, so nested slides are on
    const run = problem('runaway');
    expect(run.rules).toEqual({ ...off, nestedSlides: true });
    expect(run.size).toEqual([32, 16]);
    expect(run.pieces.map((q) => q.name)).toEqual(['1', '2', '3', '4', 'Runner', 'Car']);
    // Puzzle-ABC: twelve pieces carrying the letters A to Z, every piece with a goal
    const abc = problem('puzzle-abc');
    expect(abc.rules).toEqual(off);
    expect(abc.size).toEqual([5, 6]);
    expect(abc.pieces.map((q) => q.name).join('')).toHaveLength(26);
    expect(abc.goals).toHaveLength(12);
    expect(challengeById('puzzle-abc')?.title).toBe('Puzzle-ABC');
    expect(challengeById('kuroko-dairu')?.title).toBe('Kuroko & Dairu');
    expect(challengeById('climb15-b3')?.title).toBe('Climb Pro 15: Board 3');
  });

  it('hide the test challenge unless asked', () => {
    expect(challengeById('test-nested')).toBeUndefined();
    expect(challengeById('test-nested', true)?.test).toBe(true);
    expect(challengeById('heart8-b1')?.title).toBe('8 Heart: Board 1');
    expect(challengeById('nope', true)).toBeUndefined();
  });

  it('refuse an id twice, a missing problem, a bad limit and the same game twice', () => {
    const [b1, b2] = CHALLENGES;
    if (b1 === undefined || b2 === undefined) {
      throw new Error('no challenges');
    }
    expect(
      registryProblems([
        b1,
        { ...b1, title: 'again' },
        { ...b2, id: 'other', problemUid: '0000000000000000' },
        { ...b2, recordLimit: 0 },
        { ...b1, id: 'twin' },
      ]),
    ).toEqual([
      'heart8-b1: the id is used twice',
      'heart8-b1: the same start and goal as heart8-b1',
      'other: no snapshot of problem 0000000000000000 of heart8-v2-8f161ff63706fab6',
      'heart8-b2: the record limit is 0',
      'twin: the same start and goal as heart8-b1',
    ]);
  });
});

describe('sameGame', () => {
  it('tells the three boards apart', () => {
    expect(sameGame(problem('heart8-b1'), problem('heart8-b2'))).toBe(false);
    expect(sameGame(problem('heart8-b1'), problem('heart8-b3'))).toBe(false);
    expect(sameGame(problem('heart8-b2'), problem('heart8-b3'))).toBe(false);
  });

  it('finds a board whose start is another board’s, with the same goal (8 Heart’s boards share one)', () => {
    const b1 = problem('heart8-b1');
    const b2 = problem('heart8-b2');
    expect(sameGame(b1, b2)).toBe(false);
    expect(sameGame(b1, { ...b2, pieces: b1.pieces })).toBe(true);
  });

  it('does not depend on the order the parts are listed in', () => {
    const b1 = problem('heart8-b1');
    const n = b1.pieces.length;
    const reversed: ProblemSnapshot = {
      ...b1,
      pieces: [...b1.pieces].reverse(),
      goals: [...b1.goals].reverse().map((g) => ({ ...g, pieces: g.pieces.map((i) => n - 1 - i) })),
    };
    expect(sameGame(b1, reversed)).toBe(true);
    // a piece's start moved is another game
    const moved = b1.pieces.map((q, i) => (i === 0 ? { ...q, at: [q.at[0] + 1, q.at[1]] } : q));
    expect(sameGame(b1, { ...b1, pieces: moved as ProblemSnapshot['pieces'] })).toBe(false);
  });
});
