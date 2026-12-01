// SPDX-License-Identifier: GPL-3.0-or-later
//
// The records the tests send: the test challenge's solves (of 3, 5 and 6
// moves as web/tests/unit/challenge/solve-format.test.ts has them, and more
// paths of 3 and 4). No Cloudflare import: the CPU measurement builds its
// records in Node with these too.

import { challengeById, problemOf } from '../../../web/src/challenge/challenges.ts';
import type { Challenge } from '../../../web/src/challenge/challenges.ts';
import type { ProblemSnapshot } from '../../../web/src/challenge/snapshot.ts';
import type { Action, SolveRecord } from '../../../web/src/challenge/solve-format.ts';

/** A challenge of the registry, the test challenge too. */
export function challenge(id: string): Challenge {
  const c = challengeById(id, true);
  if (c === undefined) {
    throw new Error(`no challenge ${id}`);
  }
  return c;
}

/** A challenge's problem. */
export function problemFor(c: Challenge): ProblemSnapshot {
  const p = problemOf(c);
  if (p === undefined) {
    throw new Error(`no problem for ${c.id}`);
  }
  return p;
}

/** The test challenge: a cup and a heart, solved in 3 moves, recorded up to 5. */
export const TEST = challenge('test-nested');

/** The test challenge's shortest solve. */
export const SOLVE3: Action[] = [
  [1, 0, 6],
  [2, -1, 1],
  [0, -6, 0],
];
/** A solve of the test challenge's record limit. */
export const SOLVE5: Action[] = [
  [1, 0, 1],
  [2, 0, 1],
  [1, 0, 5],
  [0, -5, 0],
  [0, 2, -1, 0],
];
/** A legal solve one move over the test challenge's record limit. */
export const SOLVE6: Action[] = [
  [1, 0, 1],
  [2, 0, 1],
  [1, 0, 4],
  [2, -1, 0],
  [1, 0, 1],
  [0, -6, 0],
];
/** Three more shortest solves and three of 4 moves: each a path of its own. */
export const SOLVE3B: Action[] = [
  [1, 0, 6],
  [2, 5, 1],
  [0, 2, -6, 0],
];
export const SOLVE3C: Action[] = [
  [1, 2, 0, 6],
  [2, -1, -5],
  [0, -6, 0],
];
export const SOLVE3D: Action[] = [
  [1, 2, 0, 6],
  [2, 5, -5],
  [0, 2, -6, 0],
];
export const SOLVE4: Action[] = [
  [1, 0, 5],
  [2, -1, 1],
  [1, 0, 1],
  [0, -6, 0],
];
export const SOLVE4B: Action[] = [
  [1, 0, 6],
  [0, -1, 0],
  [2, -1, 1],
  [0, -5, 0],
];
export const SOLVE4C: Action[] = [
  [1, 0, 6],
  [2, 0, 1],
  [0, -5, 0],
  [0, 2, -1, 0],
];

/** A record of a log, an action every `step` milliseconds (a second when left out). */
export function recordOf(
  log: Action[],
  more: Partial<SolveRecord> = {},
  step = 1000,
  c: Challenge = TEST,
): SolveRecord {
  return {
    format: 'shapelogic-challenge-solve',
    version: 1,
    challenge: c.id,
    puzzle: c.puzzle,
    app: '2.2.0+0123abcd',
    log,
    t: log.map((_, i) => i * step),
    ...more,
  };
}
