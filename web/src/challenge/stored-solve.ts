// SPDX-License-Identifier: GPL-3.0-or-later
//
// A recorded solve as the replay plays it (docs/CHALLENGE-PLAN.md, stage
// 7): the API's stored record (GET /v1/solves/:id: the record as it was
// sent, with the id, moves, time, date and name the server added) read
// strictly, its counted path derived from the log as the server derived it
// (solve-format.ts's pathOf), checked again with the rules, and each move's
// route (rules/play.ts's routes, the engine's fewestTurns) and the places
// after it, so the board can draw every move along its way. The record
// names its own puzzle version, so a solve of an older version replays on
// that version's board while its snapshot is in the registry.
// Platform-free: replay.ts draws it, Node's tests run it.

import type { Cell, Move } from '../renderer/play/game.ts';
import { problemOf, snapshotOf } from './challenges.ts';
import type { Challenge } from './challenges.ts';
import { replay, routes } from './rules/play.ts';
import { isRefusal, parseRecord, pathOf } from './solve-format.ts';
import type { SolveRecord } from './solve-format.ts';
import type { ProblemSnapshot, Xy } from './snapshot.ts';

/** The API's stored solve: the record, and what the server added. */
export interface StoredSolve {
  id: string;
  /** '' for a solve without a name and for a hidden one: shown as Anonymous. */
  name: string;
  moves: number;
  durationMs: number;
  timed: boolean;
  /** Milliseconds since 1970. */
  created: number;
  record: SolveRecord;
}

/** A solve ready to replay. */
export interface Replayable {
  problem: ProblemSnapshot;
  /** The counted path. */
  path: Move[];
  /** Each move's route: its corner points as shifts from where the movers were. */
  routes: Xy[][];
  /** Where each piece is after `i` moves, for i from 0 (the start) to the path's length. */
  places: Cell[][];
}

/** Why a stored solve cannot be replayed here. */
export type ReplayRefusal = 'version' | 'broken';

const SERVER_FIELDS = ['id', 'name', 'moves', 'durationMs', 'timed', 'created'] as const;

const isCount = (v: unknown): v is number =>
  typeof v === 'number' && Number.isSafeInteger(v) && v >= 0;

/** The API's reply for a stored solve read, or null when it is not one. */
export function storedSolveOf(body: Record<string, unknown>): StoredSolve | null {
  const { id, name, moves, durationMs, timed, created } = body;
  if (
    typeof id !== 'string' ||
    typeof name !== 'string' ||
    !isCount(moves) ||
    !isCount(durationMs) ||
    typeof timed !== 'boolean' ||
    !isCount(created)
  ) {
    return null;
  }
  // the fields checked above taken off, so the record is read as it was sent
  const added = new Set<string>(SERVER_FIELDS);
  const record = parseRecord(
    Object.fromEntries(Object.entries(body).filter(([k]) => !added.has(k))),
  );
  if (isRefusal(record)) {
    return null;
  }
  return { id, name, moves, durationMs, timed, created, record };
}

/**
 * A stored solve of `challenge` made ready to replay: its version's
 * problem, the counted path, each move's route and the places after it.
 * 'version' when the record is of another challenge or of a version
 * whose snapshot is not here; 'broken' when its path is no solve by the
 * rules (the server checked it, so this is a page and a server that
 * disagree).
 */
export function replayableOf(
  challenge: Challenge,
  record: SolveRecord,
): Replayable | ReplayRefusal {
  if (record.challenge !== challenge.id) {
    return 'version';
  }
  const problem =
    record.puzzle === challenge.puzzle
      ? problemOf(challenge)
      : snapshotOf(record.puzzle)?.problems.find((p) => p.uid === challenge.problemUid);
  if (problem === undefined) {
    return 'version';
  }
  const path = pathOf(problem, record.log);
  const checked = replay(problem, path);
  if (!checked.ok || !checked.solved) {
    return 'broken';
  }
  const ways = routes(problem, path);
  if (ways.length !== path.length) {
    return 'broken';
  }
  let now = problem.pieces.map((p): Cell => [p.at[0], p.at[1], 0]);
  const places = [now];
  for (const m of path) {
    now = now.map((c, i): Cell => (m.movers.includes(i) ? [c[0] + m.by[0], c[1] + m.by[1], 0] : c));
    places.push(now);
  }
  return { problem, path, routes: ways, places };
}
