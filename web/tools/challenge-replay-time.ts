// SPDX-License-Identifier: GPL-3.0-or-later
//
// How long the challenge's rules take to replay a long game
// (docs/PLAN_FINISHED/CHALLENGE-PLAN.md, stage 2; src/challenge/rules/): a seeded random
// game of 20,000 moves on a challenge's board, replayed in plain Node, the
// modules run as they are. The API Worker verifies a solve with the same
// replay inside 10 ms of CPU, so this is the number to look at again after
// a change to the rules.
//
//   node tools/challenge-replay-time.ts [challenge] [moves]
//
// (npm run challenge-replay-time). The first challenge and 20,000 moves
// when left out. Under Vitest the same replay takes about twice as long
// (its modules are transformed), so the tests assert nothing on time.

import { resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

import { CHALLENGES, challengeById, problemOf } from '../src/challenge/challenges.ts';
import { boardOf, movePieces, startPosition } from '../src/challenge/rules/board.ts';
import { reachAt, replay } from '../src/challenge/rules/play.ts';
import type { RulesMove } from '../src/challenge/rules/play.ts';
import type { ProblemSnapshot } from '../src/challenge/snapshot.ts';

/**
 * A game of `count` random moves from the problem's start, the same for
 * the same seed: a random piece, a random group of its reach that can
 * move, a random stop.
 */
export function randomGame(problem: ProblemSnapshot, count: number, seed: number): RulesMove[] {
  let state = seed >>> 0;
  const next = (n: number): number => {
    state = (Math.imul(state, 1664525) + 1013904223) >>> 0;
    return Math.floor((state / 4294967296) * n);
  };
  const position = startPosition(boardOf(problem));
  const moves: RulesMove[] = [];
  // a board where nothing can move would never fill the list
  for (let tries = 0; moves.length < count && tries < 100 * count + 1000; tries++) {
    const groups = reachAt(position, next(problem.pieces.length)).filter((g) => g.stops.length > 0);
    const group = groups[next(groups.length)];
    const stop = group?.stops[next(group.stops.length)];
    if (group === undefined || stop === undefined) {
      continue;
    }
    moves.push({ movers: group.movers, by: stop.by });
    movePieces(position, group.movers, stop.by[0], stop.by[1]);
  }
  return moves;
}

/** The fastest of `runs` replays of the moves from the problem's start, in milliseconds. */
export function replayTime(
  problem: ProblemSnapshot,
  moves: readonly RulesMove[],
  runs = 10,
): number {
  let best = Infinity;
  for (let run = 0; run < runs; run++) {
    const t0 = performance.now();
    const r = replay(problem, moves);
    best = Math.min(best, performance.now() - t0);
    if (!r.ok || r.at !== moves.length) {
      throw new Error(`the replay stopped at move ${String(r.at)}: ${r.why}`);
    }
  }
  return best;
}

function main(argv: readonly string[]): number {
  const challenge = argv[0] === undefined ? CHALLENGES[0] : challengeById(argv[0], true);
  const problem = challenge === undefined ? undefined : problemOf(challenge);
  const count = argv[1] === undefined ? 20_000 : Number(argv[1]);
  if (challenge === undefined || problem === undefined || !Number.isInteger(count) || count < 1) {
    console.error('usage: challenge-replay-time [challenge] [moves]');
    return 2;
  }
  const moves = randomGame(problem, count, 20261201);
  const ms = replayTime(problem, moves);
  const carried = moves.filter((m) => m.movers.length > 1).length;
  console.log(
    `challenge-replay-time: ${challenge.id}: ${String(moves.length)} moves (${String(carried)} of a group) replayed in ${ms.toFixed(2)} ms: ${((ms * 5000) / moves.length).toFixed(2)} ms per 5,000 moves, ${((ms * 1000) / moves.length).toFixed(2)} ms per 1,000`,
  );
  return 0;
}

if (process.argv[1] !== undefined && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  process.exitCode = main(process.argv.slice(2));
}
