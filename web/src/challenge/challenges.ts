// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenges (docs/CHALLENGE-PLAN.md): each is one problem of one
// puzzle version, with the rules snapshot of every version (puzzles/*.json,
// tools/challenge-snapshot.ts). A challenge names its version with the
// first 16 hex digits of the file's SHA-256, so a changed file is a new
// version with a new leaderboard; the old versions' snapshots stay, so
// their solves still replay. Platform-free: the page, Node's tests and the
// API Worker import it.

import climbProV1 from './puzzles/climb-pro-v1.json' with { type: 'json' };
import heart8V1 from './puzzles/heart8-v1.json' with { type: 'json' };
import heart8V2 from './puzzles/heart8-v2.json' with { type: 'json' };
import kurokoDairuV1 from './puzzles/kuroko-dairu-v1.json' with { type: 'json' };
import puzzleAbcV1 from './puzzles/puzzle-abc-v1.json' with { type: 'json' };
import runawayV1 from './puzzles/runaway-v1.json' with { type: 'json' };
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
  heart8V2 as PuzzleSnapshot,
  kurokoDairuV1 as PuzzleSnapshot,
  climbProV1 as PuzzleSnapshot,
  runawayV1 as PuzzleSnapshot,
  puzzleAbcV1 as PuzzleSnapshot,
  testNestedV1 as PuzzleSnapshot,
  testPushV1 as PuzzleSnapshot,
];

/**
 * The challenges: Minoru Abe's puzzles (the three boards of 8 Heart, from
 * heart8-v2: the user's file of 2026-12-07 gave Boards 2 and 3 their own
 * starts and Board 1's goal, where heart8-v1's started them from Board 1's
 * start with goals of their own; Board 1, the same in both, stays on
 * heart8-v1; Kuroko
 * & Dairu, the four boards each of Climb Pro 12 and Climb Pro 15, Climb Pro
 * 24, Runaway and Puzzle-ABC; the site groups them into its cards), the specs' test
 * challenge, and a small board for trying pushes. Kuroko & Dairu and Climb
 * Pro are played with nested slides off, as their files have it (none of
 * their pieces has a pocket).
 */
export const CHALLENGES: readonly Challenge[] = [
  {
    id: 'heart8-b1',
    // heart8-v1, not v2: the same board in both, so its leaderboard and its
    // solves stay (a leaderboard is its puzzle version's)
    puzzle: 'heart8-v1-0ee0214ab0b291e5',
    problemUid: '7b43ddfa3490bf8b',
    title: '8 Heart: Board 1',
    recordLimit: 1000,
  },
  {
    id: 'heart8-b2',
    puzzle: 'heart8-v2-8f161ff63706fab6',
    problemUid: 'b379b6858eb58381',
    title: '8 Heart: Board 2',
    recordLimit: 1000,
  },
  {
    id: 'heart8-b3',
    puzzle: 'heart8-v2-8f161ff63706fab6',
    problemUid: 'a0ca41a803261d49',
    title: '8 Heart: Board 3',
    recordLimit: 1000,
  },
  {
    id: 'kuroko-dairu',
    puzzle: 'kuroko-dairu-v1-10feebb55d3a7e63',
    problemUid: 'a1df4106ec08bb1f',
    title: 'Kuroko & Dairu',
    recordLimit: 1000,
  },
  {
    id: 'climb12-b1',
    puzzle: 'climb-pro-v1-f1a37edbcf4f31cb',
    problemUid: 'c32164127fe4426e',
    title: 'Climb Pro 12: Board 1',
    recordLimit: 1000,
  },
  {
    id: 'climb12-b2',
    puzzle: 'climb-pro-v1-f1a37edbcf4f31cb',
    problemUid: '78f9bd6dce9f3caf',
    title: 'Climb Pro 12: Board 2',
    recordLimit: 1000,
  },
  {
    id: 'climb12-b3',
    puzzle: 'climb-pro-v1-f1a37edbcf4f31cb',
    problemUid: 'fa522e1575b8e3bb',
    title: 'Climb Pro 12: Board 3',
    recordLimit: 1000,
  },
  {
    id: 'climb12-b4',
    puzzle: 'climb-pro-v1-f1a37edbcf4f31cb',
    problemUid: '3a43b12d479a85ad',
    title: 'Climb Pro 12: Board 4',
    recordLimit: 1000,
  },
  {
    id: 'climb15-b1',
    puzzle: 'climb-pro-v1-f1a37edbcf4f31cb',
    problemUid: '7ba57bf4a04d3226',
    title: 'Climb Pro 15: Board 1',
    recordLimit: 1000,
  },
  {
    id: 'climb15-b2',
    puzzle: 'climb-pro-v1-f1a37edbcf4f31cb',
    problemUid: '148d0a4a23987227',
    title: 'Climb Pro 15: Board 2',
    recordLimit: 1000,
  },
  {
    id: 'climb15-b3',
    puzzle: 'climb-pro-v1-f1a37edbcf4f31cb',
    problemUid: 'e5a8000028825ae4',
    title: 'Climb Pro 15: Board 3',
    recordLimit: 1000,
  },
  {
    id: 'climb15-b4',
    puzzle: 'climb-pro-v1-f1a37edbcf4f31cb',
    problemUid: '406ea1d7f999c505',
    title: 'Climb Pro 15: Board 4',
    recordLimit: 1000,
  },
  {
    id: 'climb24',
    puzzle: 'climb-pro-v1-f1a37edbcf4f31cb',
    problemUid: '42dcb7053de5bb96',
    title: 'Climb Pro 24',
    recordLimit: 1000,
  },
  {
    id: 'runaway',
    puzzle: 'runaway-v1-25b254251eefff7c',
    problemUid: '1a5fabf61c4dbed7',
    title: 'Runaway',
    recordLimit: 1000,
  },
  {
    id: 'puzzle-abc',
    puzzle: 'puzzle-abc-v1-cb448bfec6eb2409',
    problemUid: '9dc3f7c837d1b930',
    title: 'Puzzle-ABC',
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
