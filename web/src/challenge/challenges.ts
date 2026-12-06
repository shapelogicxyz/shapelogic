// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenges (docs/CHALLENGE-PLAN.md): each is one problem of one
// puzzle version, with the rules snapshot of every version (puzzles/*.json,
// tools/challenge-snapshot.ts). A challenge names its version with the
// first 16 hex digits of the file's SHA-256, so a changed file is a new
// version with a new leaderboard; the old versions' snapshots stay, so
// their solves still replay. Platform-free: the page, Node's tests and the
// API Worker import it.

import heart8V1 from './puzzles/heart8-v1.json' with { type: 'json' };
import testNestedV1 from './puzzles/test-nested-v1.json' with { type: 'json' };
import testPushV1 from './puzzles/test-push-v1.json' with { type: 'json' };
import { puzzleVersion, sameGame } from './snapshot.ts';
import type { ProblemSnapshot, PuzzleSnapshot } from './snapshot.ts';

/** One challenge: a problem of a puzzle version, and its leaderboard. */
export interface Challenge {
  /** `heart8-b1`: in the page's `?c=` and the API's paths. */
  id: string;
  /** The puzzle version: `heart8-v1-` and the first 16 hex digits of the file's SHA-256. */
  puzzle: string;
  /** The problem's uid in the file (decision 0044). */
  problemUid: string;
  title: string;
  /** The most moves a solve may count and still be recorded. */
  recordLimit: number;
  /** Only in a build with --test, and only by a Worker with ALLOW_TEST_CHALLENGE=1. */
  test?: true;
}

/** Every puzzle version's snapshot, current or not. */
export const SNAPSHOTS: readonly PuzzleSnapshot[] = [
  heart8V1 as PuzzleSnapshot,
  testNestedV1 as PuzzleSnapshot,
  testPushV1 as PuzzleSnapshot,
];

/** The challenges: the three boards of Minoru Abe's 8 Heart, the specs' test challenge, and a small board for trying pushes. */
export const CHALLENGES: readonly Challenge[] = [
  {
    id: 'heart8-b1',
    puzzle: 'heart8-v1-0ee0214ab0b291e5',
    problemUid: '7b43ddfa3490bf8b',
    title: '8 Heart: Board 1',
    recordLimit: 1000,
  },
  {
    id: 'heart8-b2',
    puzzle: 'heart8-v1-0ee0214ab0b291e5',
    problemUid: 'e418d6f34b33bfea',
    title: '8 Heart: Board 2',
    recordLimit: 1000,
  },
  {
    id: 'heart8-b3',
    puzzle: 'heart8-v1-0ee0214ab0b291e5',
    problemUid: '64ff9e67b8082149',
    title: '8 Heart: Board 3',
    recordLimit: 1000,
  },
  {
    // slide_relaxed_heart.xmpuzzle with nested slides on: solved in 3 moves
    id: 'test-nested',
    puzzle: 'test-nested-v1-bcb1e0189c0f10a8',
    problemUid: '3f8898e56e9f5844',
    title: 'Test: a cup and a heart',
    recordLimit: 5,
    test: true,
  },
  {
    // test-nested's board with a column on the right and a row below: a copy
    // of the cup and its piece on the right, and two more in the new row,
    // turned to face each other; the goal is test-nested's
    id: 'test-push',
    puzzle: 'test-push-v1-34f8ea1518e54d43',
    problemUid: '73e93748ad5f6773',
    title: 'Test: pushing rows',
    recordLimit: 5,
    test: true,
  },
];

/** The challenge of an id; a test challenge only when `test` is asked for. */
export function challengeById(id: string, test = false): Challenge | undefined {
  return CHALLENGES.find((c) => c.id === id && (test || c.test !== true));
}

/** The snapshot of a puzzle version, or undefined. */
export function snapshotOf(puzzle: string): PuzzleSnapshot | undefined {
  return SNAPSHOTS.find((s) => puzzleVersion(s) === puzzle);
}

/** A challenge's problem, or undefined when its version or problem has no snapshot. */
export function problemOf(c: Challenge): ProblemSnapshot | undefined {
  return snapshotOf(c.puzzle)?.problems.find((p) => p.uid === c.problemUid);
}

/**
 * What is wrong with a list of challenges (empty when nothing): an id
 * twice, a version or problem without a snapshot, a record limit that is
 * no positive whole number, and two challenges of the same game (the same
 * start and goal on the same board, as the old file's Board 2 was Board 1).
 */
export function registryProblems(list: readonly Challenge[] = CHALLENGES): string[] {
  const out: string[] = [];
  const seen = new Set<string>();
  const games: { id: string; problem: ProblemSnapshot }[] = [];
  for (const c of list) {
    if (seen.has(c.id)) {
      out.push(`${c.id}: the id is used twice`);
    }
    seen.add(c.id);
    if (!Number.isInteger(c.recordLimit) || c.recordLimit < 1) {
      out.push(`${c.id}: the record limit is ${String(c.recordLimit)}`);
    }
    const problem = problemOf(c);
    if (problem === undefined) {
      out.push(`${c.id}: no snapshot of problem ${c.problemUid} of ${c.puzzle}`);
      continue;
    }
    const twin = games.find((g) => sameGame(g.problem, problem));
    if (twin !== undefined) {
      out.push(`${c.id}: the same start and goal as ${twin.id}`);
    }
    games.push({ id: c.id, problem });
  }
  return out;
}
