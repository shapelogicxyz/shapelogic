// SPDX-License-Identifier: GPL-3.0-or-later
//
// The records the CPU measurement times (docs/CHALLENGE-PLAN.md, stage 5):
// the longest logs the format allows, built to cost the most.
//
// No one has a solve of an 8 Heart board to send, so the worst accepted
// record is made two ways. `walked`: a seeded random game of Board 1,
// `moves` counted moves long, with filler between the moves until the log
// is full. It is a legal game that ends off the goal: verify does all its
// work on it (the path, the floor between moves, every move by the rules,
// the goal's check) and says `not_solved`; storing it (the hash, the text)
// is timed besides. `padded`: the test challenge's real solve behind
// a log full of filler, which the Worker itself accepts and stores.

import type { Challenge } from '../../../../web/src/challenge/challenges.ts';
import { boardOf, movePieces, startPosition } from '../../../../web/src/challenge/rules/board.ts';
import { reachAt } from '../../../../web/src/challenge/rules/play.ts';
import { moveAction, pathOf } from '../../../../web/src/challenge/solve-format.ts';
import type { Action, SolveRecord } from '../../../../web/src/challenge/solve-format.ts';
import type { Move } from '../../../../web/src/renderer/play/game.ts';

import { challenge, problemFor, recordOf, SOLVE3, TEST } from '../records.ts';

/** What fills a log between the moves that count. */
export type Filler = 'undo-redo' | 'there-and-back' | 'mixed';

/** A record to time, as the text a page would send, what verify must say of it and what follows. */
export interface Case {
  name: string;
  /** The challenge, with the record limit the case is verified under. */
  challenge: Challenge;
  record: SolveRecord;
  text: string;
  expect: string;
  /** Timed after verify: as an accepted record (hash, write), a kept refusal (write), or nothing. */
  then: 'store' | 'keep' | 'refuse';
}

// a seeded generator of whole numbers below n
function seeded(seed: number): (n: number) => number {
  let state = seed >>> 0;
  return (n) => {
    state = (Math.imul(state, 1664525) + 1013904223) >>> 0;
    return Math.floor((state / 4294967296) * n);
  };
}

// `count` actions that leave the path as it was
function filler(kind: Filler, count: number, last: readonly number[], i: number): Action[] {
  const out: Action[] = [];
  const back = [...last.slice(0, -2), -(last.at(-2) ?? 0), -(last.at(-1) ?? 0)];
  while (out.length + 2 <= count) {
    const moves = kind === 'there-and-back' || (kind === 'mixed' && (i + out.length) % 4 === 0);
    // the last move taken back and made again: as two moves they merge into it
    out.push(...(moves ? [back, [...last]] : (['u', 'r'] as Action[])));
  }
  if (out.length < count) {
    out.push('r');
  }
  return out;
}

/**
 * A board of 8 Heart walked: `moves` counted moves in a log of `entries` actions,
 * under a record limit of `moves`. The walk is random moves of the rules'
 * own choosing; its counted path (the same pieces twice in a row are one
 * move) is what the log plays, with filler after each move. With
 * `illegal`, the log ends in one move more that cannot be made.
 */
export function walked(
  moves: number,
  entries: number,
  kind: Filler,
  illegal = false,
  board = 'heart8-b1',
): Case {
  const real = challenge(board);
  const problem = problemFor(real);
  const next = seeded(4711);
  const walk = startPosition(boardOf(problem));
  const raw: Action[] = [];
  let path: Move[] = [];
  while (path.length < moves) {
    for (let i = 0; i < 2 * moves;) {
      const groups = reachAt(walk, next(problem.pieces.length)).filter((g) => g.stops.length > 0);
      const group = groups[next(groups.length)];
      const stop = group?.stops[next(group.stops.length)];
      if (group !== undefined && stop !== undefined) {
        movePieces(walk, group.movers, stop.by[0], stop.by[1]);
        raw.push([...group.movers, stop.by[0], stop.by[1]]);
        i++;
      }
    }
    path = pathOf(problem, raw);
  }
  const log: Action[] = [];
  const each = Math.floor(entries / moves) - 1;
  for (const [i, m] of path.slice(0, moves).entries()) {
    const move = moveAction(m);
    log.push(move, ...filler(kind, each, move, i));
  }
  if (illegal) {
    // one move more, off the board: every move before it is checked, then the record is kept
    const last = log.findLast((a) => typeof a !== 'string');
    log[log.length - 1] = [last?.[0] === 0 ? 1 : 0, 500, 0];
  }
  const record = recordOf(log, {}, 1000, real);
  return {
    name: `${real.title} walked: ${String(moves)} moves in ${String(log.length)} actions, ${kind}${illegal ? ', then an illegal move' : ''}`,
    challenge: { ...real, recordLimit: moves + (illegal ? 1 : 0) },
    record,
    text: JSON.stringify(record),
    expect: illegal ? 'illegal_move' : 'not_solved',
    then: illegal ? 'keep' : 'store',
  };
}

/** The test challenge's 3-move solve behind `entries - 3` actions of filler: the Worker accepts it. */
export function padded(entries: number, kind: Filler | 'restart'): Case {
  let log: Action[];
  if (kind === 'restart') {
    // moves that all count, then Restart: the longest path a log can build and throw away
    log = [];
    for (let i = 0; log.length < entries - 4; i++) {
      log.push(i % 2 === 0 ? [1, 0, 1 + (i % 3)] : [2, 0, 1 + (i % 2)]);
    }
    log.push('0', ...SOLVE3);
  } else {
    const first: number[] = [1, 0, 1];
    log = [first, ...filler(kind, entries - 5, first, 0), 'u', ...SOLVE3];
  }
  const record = recordOf(log);
  return {
    name: `test challenge padded: 3 moves in ${String(log.length)} actions, ${kind}`,
    challenge: TEST,
    record,
    text: JSON.stringify(record),
    expect: 'ok',
    then: 'store',
  };
}

/** The worst refused record: `entries` moves that all count, so the path is over any limit. */
export function overLimit(entries: number): Case {
  const real = challenge('heart8-b1');
  const log: Action[] = [];
  for (let i = 0; i < entries; i++) {
    // a different piece from the move before: none merge
    log.push([i % 20, (i % 7) - 3, (i % 5) - 2 || 1]);
  }
  const record = recordOf(log, {}, 1000, real);
  return {
    name: `Board 1 over the limit: ${String(entries)} moves that all count`,
    challenge: real,
    record,
    text: JSON.stringify(record),
    expect: 'over_limit',
    then: 'refuse',
  };
}

/**
 * The largest body that is no record: a log longer than the limit, as
 * many bytes as the Worker reads. It is parsed as JSON and refused by its
 * length before any action is looked at.
 */
export function tooLong(bytes: number): Case {
  const real = challenge('heart8-b1');
  const record = recordOf([], {}, 1000, real);
  const empty = JSON.stringify(record).length;
  // every action and its time are 10 bytes: `[1,0,1],` and `0,`
  const count = Math.floor((bytes - empty) / 10);
  record.log = Array.from({ length: count }, (): Action => [1, 0, 1]);
  record.t = record.log.map(() => 0);
  return {
    name: `a body of ${String(bytes)} bytes that is no record: a log of ${String(count)} actions`,
    challenge: real,
    record,
    text: JSON.stringify(record),
    expect: 'bad_record',
    then: 'refuse',
  };
}
