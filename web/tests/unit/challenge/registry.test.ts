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
      'other: no snapshot of problem 0000000000000000 of heart8-v1-0ee0214ab0b291e5',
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

  it('finds a board whose goal is another board’s (the old file’s Board 2)', () => {
    const b1 = problem('heart8-b1');
    const b2 = problem('heart8-b2');
    expect(sameGame(b1, { ...b2, goals: b1.goals })).toBe(true);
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
