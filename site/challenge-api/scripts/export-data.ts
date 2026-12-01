// SPDX-License-Identifier: GPL-3.0-or-later
//
// What `just challenge-export` writes (scripts/export.ts; docs/CHALLENGE-PLAN.md,
// stage 9), apart from where it reads it: the index's query and rows, a
// solve's line of `solves.jsonl` (the stored record, its counted path and
// the time each of the path's moves was put in place, its rank) and
// `summary.csv`, whose cells a spreadsheet never takes for a formula. No
// Node and no Cloudflare import: the export runs it in Node, the tests
// (test/export.test.ts) inside workerd.

import { made, newGame, restarted, seek } from '../../../web/src/renderer/play/game.ts';
import type { Cell, Game, Move } from '../../../web/src/renderer/play/game.ts';
import {
  actionMove,
  moveAction,
  pathHash,
  pathOf,
} from '../../../web/src/challenge/solve-format.ts';
import type { Action } from '../../../web/src/challenge/solve-format.ts';
import type { ProblemSnapshot } from '../../../web/src/challenge/snapshot.ts';
import type { StoredSolve } from '../../../web/src/challenge/stored-solve.ts';

/** One row of D1's `solves` as the export reads it. */
export interface IndexRow {
  id: string;
  challenge: string;
  puzzle: string;
  moves: number;
  actions: number;
  duration_ms: number;
  timed: number;
  name: string;
  hidden: number;
  path_hash: string;
  app: string;
  created: number;
}

const COLUMNS = [
  'id',
  'challenge',
  'puzzle',
  'moves',
  'actions',
  'duration_ms',
  'timed',
  'name',
  'hidden',
  'path_hash',
  'app',
  'created',
] as const;

/** What a challenge id is (the registry's are such): nothing else reaches the SQL. */
export const CHALLENGE_ID = /^[a-z0-9-]{1,40}$/;

/**
 * The query of the index: the solves of the challenges named, every
 * puzzle version, in the leaderboard's order (fewest moves, the earlier
 * solve, the id: migrations/0003_rank_by_date.sql), so a solve's place in
 * its version is its rank. A hidden row keeps its place, as on the
 * leaderboard.
 */
export function indexSql(challenges: readonly string[]): string {
  for (const c of challenges) {
    if (!CHALLENGE_ID.test(c)) {
      throw new RangeError(`not a challenge id: ${c}`);
    }
  }
  const list = challenges.map((c) => `'${c}'`).join(', ');
  return (
    `SELECT ${COLUMNS.join(', ')} FROM solves WHERE challenge IN (${list}) ` +
    'ORDER BY challenge, puzzle, moves, created, id'
  );
}

const isInt = (v: unknown): v is number => typeof v === 'number' && Number.isSafeInteger(v);

/**
 * The rows in `wrangler d1 execute --json`'s output (a list of results,
 * one a statement, each with its `results`), each checked field by field;
 * throws on anything else.
 */
export function indexRowsOf(output: unknown): IndexRow[] {
  if (!Array.isArray(output)) {
    throw new Error('wrangler gave no list of results');
  }
  const rows: IndexRow[] = [];
  for (const result of output as unknown[]) {
    const results = (result as { results?: unknown } | null)?.results;
    if (!Array.isArray(results)) {
      throw new Error('a result without rows');
    }
    for (const r of results as unknown[]) {
      const row = r as Record<string, unknown>;
      const texts = ['id', 'challenge', 'puzzle', 'name', 'path_hash', 'app'] as const;
      const ints = ['moves', 'actions', 'duration_ms', 'timed', 'hidden', 'created'] as const;
      if (!texts.every((k) => typeof row[k] === 'string') || !ints.every((k) => isInt(row[k]))) {
        throw new Error(`a row of the index is not one of solves: ${JSON.stringify(r)}`);
      }
      rows.push(row as unknown as IndexRow);
    }
  }
  return rows;
}

/** A counted path with, for each of its moves, the time it was put in place. */
export interface TimedPath {
  path: Move[];
  /**
   * For each move of the path, the time (ms from the first action) of the
   * last action that put it in place: the move made, the move after it
   * merged into it, or the move redone. Never decreasing.
   */
  times: number[];
}

/**
 * A log's counted path, as solve-format.ts's pathOf gives it, and the
 * time each of its moves was put in place. The actions go through
 * game.ts as gameOf takes them (`made` given the move before the place
 * shown); beside the moves, each one's time: set when it is made, when
 * the next merges into it, and when it is redone; dropped with it. The
 * path is checked against pathOf's, so the two cannot drift apart.
 */
export function timedPathOf(
  problem: ProblemSnapshot,
  log: readonly Action[],
  t: readonly number[],
): TimedPath {
  const start = problem.pieces.map((p): Cell => [p.at[0], p.at[1], 0]);
  const base = newGame(problem.uid, start, false);
  let moves: Move[] = [];
  let times: number[] = [];
  let at = 0;
  const view = (): Game => ({ ...base, moves, at });
  for (const [i, a] of log.entries()) {
    const now = t[i] ?? 0;
    if (a === 'u') {
      at = seek(view(), at - 1).at;
    } else if (a === 'r') {
      const next = seek(view(), at + 1).at;
      if (next > at) {
        times[at] = now;
      }
      at = next;
    } else if (a === '0') {
      ({ moves, at } = restarted(view()));
      times = [];
    } else {
      const last = at > 0 ? moves.slice(at - 1, at) : [];
      const lastTime = at > 0 ? times.slice(at - 1, at) : [];
      const tail = made(
        { ...base, moves: last, solved: [false], at: last.length },
        actionMove(a),
        false,
      );
      moves.length = at - last.length;
      times.length = moves.length;
      moves.push(...tail.moves);
      if (tail.moves.length > last.length) {
        // the move before kept, this one added
        times.push(...lastTime, now);
      } else if (tail.moves.length === last.length && last.length > 0) {
        // merged into the move before
        times.push(now);
      }
      at = moves.length;
    }
  }
  const path = moves.slice(0, at);
  const counted = pathOf(problem, log);
  if (JSON.stringify(counted) !== JSON.stringify(path)) {
    throw new Error('the timed path is not the counted path');
  }
  return { path, times: times.slice(0, at) };
}

/** A solve's line of `solves.jsonl`. */
export interface ExportLine {
  id: string;
  challenge: string;
  puzzle: string;
  /** Its place on its puzzle version's leaderboard (hidden rows keep theirs). */
  rank: number;
  /** '' when the solve has no name or its name is hidden. */
  name: string;
  moves: number;
  actions: number;
  durationMs: number;
  timed: boolean;
  /** Milliseconds since 1970, and the same as ISO 8601 (UTC). */
  created: number;
  date: string;
  /** The page's version. */
  app: string;
  format: string;
  version: number;
  /** The counted path: a move a list, `[mover, …, dx, dy]`, as the log has them. */
  path: number[][];
  /** For each move of the path, when it was put in place (TimedPath's `times`). */
  pathT: number[];
  /** The record's every action and its time (ms from the first), as it was sent. */
  log: Action[];
  t: number[];
}

/**
 * A solve's line from its row of the index, its rank and its stored
 * record (the API's `GET /v1/solves/:id`, read by stored-solve.ts). The
 * name is the index's, blank when hidden; the rest is the record's, which
 * must agree with the row on everything both hold, its counted path
 * (`timed`, from timedPathOf) included: its length and its hash.
 */
export async function exportLine(
  row: IndexRow,
  rank: number,
  stored: StoredSolve,
  timed: TimedPath,
): Promise<ExportLine> {
  const r = stored.record;
  const disagree = [
    stored.id !== row.id && 'id',
    r.challenge !== row.challenge && 'challenge',
    r.puzzle !== row.puzzle && 'puzzle',
    stored.moves !== row.moves && 'moves',
    timed.path.length !== row.moves && 'the counted path',
    r.log.length !== row.actions && 'actions',
    stored.durationMs !== row.duration_ms && 'durationMs',
    stored.timed !== (row.timed === 1) && 'timed',
    stored.created !== row.created && 'created',
    r.app !== row.app && 'app',
    (await pathHash(timed.path)) !== row.path_hash && 'the path hash',
  ].filter((k) => k !== false);
  if (disagree.length > 0) {
    throw new Error(`${row.id}: the record and the index disagree on ${disagree.join(', ')}`);
  }
  return {
    id: row.id,
    challenge: row.challenge,
    puzzle: row.puzzle,
    rank,
    name: row.hidden === 0 ? row.name : '',
    moves: row.moves,
    actions: row.actions,
    durationMs: row.duration_ms,
    timed: row.timed === 1,
    created: row.created,
    date: new Date(row.created).toISOString(),
    app: r.app,
    format: r.format,
    version: r.version,
    path: timed.path.map(moveAction),
    pathT: timed.times,
    log: r.log,
    t: r.t,
  };
}

/** `summary.csv`'s columns. */
export const SUMMARY_COLUMNS = [
  'rank',
  'id',
  'name',
  'moves',
  'actions',
  'duration_ms',
  'timed',
  'date',
  'app',
] as const;

// the first characters by which a spreadsheet takes a cell for a formula (a tab and a
// carriage return too, as OWASP lists them; a name or an app cannot hold either)
const FORMULA_START = /^[=+\-@\t\r]/;

/**
 * One cell of `summary.csv`: RFC 4180's quoting (a cell with a comma, a
 * quote or a line break in quotes, its quotes doubled), and a cell that
 * begins with `=`, `+`, `-` or `@` quoted and prefixed with `'`, so a
 * spreadsheet shows it as text and never runs it as a formula (a name may
 * begin with `-`, and an app version may be `+1+1`).
 */
export function csvCell(value: string | number | boolean): string {
  const text = String(value);
  if (FORMULA_START.test(text)) {
    return `"'${text.replace(/"/g, '""')}"`;
  }
  return /[",\r\n]/.test(text) ? `"${text.replace(/"/g, '""')}"` : text;
}

/** `summary.csv` of a puzzle version's lines: a header, then a line a solve, in rank order; CRLF. */
export function summaryCsv(lines: readonly ExportLine[]): string {
  const rows = lines.map((l) =>
    [l.rank, l.id, l.name, l.moves, l.actions, l.durationMs, l.timed, l.date, l.app].map(csvCell),
  );
  return [SUMMARY_COLUMNS.join(','), ...rows.map((r) => r.join(','))]
    .map((line) => `${line}\r\n`)
    .join('');
}

/** `solves.jsonl` of a puzzle version's lines: one JSON object a line, in rank order. */
export function solvesJsonl(lines: readonly ExportLine[]): string {
  return lines.map((l) => `${JSON.stringify(l)}\n`).join('');
}
