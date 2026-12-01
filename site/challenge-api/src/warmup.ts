// SPDX-License-Identifier: GPL-3.0-or-later
//
// Warms the isolate up when it starts (decision 0052): a solve's
// verification is the one piece of real work this Worker does, and code
// that has never run is several times slower than code V8 has compiled. A
// Worker called this rarely meets most solves in a new isolate, where a
// 1000-move path would cost more of the free plan's 10 ms of CPU a request
// than it has to. A Worker's start has a budget of its own (a second), so
// the start is where the cost goes: a made-up game of Board 1 is parsed
// and verified a few times before any request, through the same functions
// a real record takes. It reads nothing and writes nothing, and a failure
// in it is swallowed: the Worker then starts cold, as it would without it.

import { CHALLENGES, problemOf } from '../../../web/src/challenge/challenges.ts';
import type { Challenge } from '../../../web/src/challenge/challenges.ts';
import { boardOf, movePieces, startPosition } from '../../../web/src/challenge/rules/board.ts';
import { reachAt } from '../../../web/src/challenge/rules/play.ts';
import type { ProblemSnapshot } from '../../../web/src/challenge/snapshot.ts';
import {
  isRefusal,
  parseRecord,
  SOLVE_FORMAT,
  SOLVE_VERSION,
  verify,
} from '../../../web/src/challenge/solve-format.ts';
import type { Action } from '../../../web/src/challenge/solve-format.ts';

/** The made-up game's moves, and how often each board's game is verified. */
export const WARM_MOVES = 400;
export const WARM_ROUNDS = 6;

/** What the warm-up verifies: a record's text, with the challenge and the problem it is of. */
export interface WarmUp {
  text: string;
  challenge: Challenge;
  problem: ProblemSnapshot;
}

/**
 * The made-up record of a challenge: a random game of its board (the same
 * every time), each move followed by what a log holds besides moves (Undo
 * and Redo, a move taken back and made again), an action every second. It
 * is a legal game that ends nowhere near the goal, so `verify` goes
 * through every step up to the goal's check.
 */
export function warmUpRecord(challenge: Challenge, moves = WARM_MOVES): WarmUp | undefined {
  const problem = problemOf(challenge);
  if (problem === undefined) {
    return undefined;
  }
  let state = 20261201;
  const next = (n: number): number => {
    state = (Math.imul(state, 1664525) + 1013904223) >>> 0;
    return Math.floor((state / 4294967296) * n);
  };
  const position = startPosition(boardOf(problem));
  const log: Action[] = [];
  for (let made = 0, tries = 0; made < moves && tries < 100 * moves; tries++) {
    const groups = reachAt(position, next(problem.pieces.length)).filter((g) => g.stops.length > 0);
    const group = groups[next(groups.length)];
    const stop = group?.stops[next(group.stops.length)];
    if (group === undefined || stop === undefined) {
      continue;
    }
    movePieces(position, group.movers, stop.by[0], stop.by[1]);
    const move = [...group.movers, stop.by[0], stop.by[1]];
    log.push(move, 'u', 'r', [...group.movers, -stop.by[0], -stop.by[1]], move);
    made++;
  }
  return {
    text: JSON.stringify({
      format: SOLVE_FORMAT,
      version: SOLVE_VERSION,
      challenge: challenge.id,
      puzzle: challenge.puzzle,
      app: 'warm-up',
      log,
      t: log.map((_, i) => i * 1000),
    }),
    // the limit out of the way: every move is checked
    challenge: { ...challenge, recordLimit: 5 * moves },
    problem,
  };
}

/**
 * Verifies a made-up record of every challenge (the test challenge left
 * out) WARM_ROUNDS times: each board's own, because the compiled code is
 * as slow on a problem it has not met as code that never ran. The
 * verifications done.
 */
export function warmUp(): number {
  let done = 0;
  try {
    for (const challenge of CHALLENGES) {
      const job = challenge.test === true ? undefined : warmUpRecord(challenge);
      for (let round = 0; job !== undefined && round < WARM_ROUNDS; round++) {
        const record = parseRecord(job.text);
        if (isRefusal(record)) {
          break;
        }
        // not awaited: a game that is not solved is refused before the one
        // step that waits (the path's hash), so all of it has run by now
        void verify(record, job.challenge, job.problem);
        done++;
      }
    }
  } catch {
    // the Worker starts as it would without a warm-up
  }
  return done;
}

/** The verifications the warm-up did when this isolate started. */
export const WARMED = warmUp();
