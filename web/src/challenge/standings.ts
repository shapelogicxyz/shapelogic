// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the leaderboards show (docs/CHALLENGE-PLAN.md, stage 7), apart from
// the page so Node's tests run it: a leaderboard's page as the API answers
// it (GET /v1/leaderboard/:challenge, checked field by field, since the
// rows are drawn from it), the reply of GET /v1/leaderboard/all that fills
// every board of /challenge/ in one request (each board's first rows, and
// the ranks of the player's best solves, asked for by `mine`), the
// player's best solve among those this browser kept (my-solves.ts), and
// the words: a name or Anonymous, a date,
// "Your best: #57, 412 moves". The order is the API's, never worked out
// here. Platform-free: boards.ts draws it.

import type { Challenge } from './challenges.ts';
import type { KeptSolve } from './my-solves.ts';

/** The rows of a leaderboard on /challenge/, and on a page of /challenge/leaderboard/. */
export const SUMMARY_ROWS = 10;
export const PAGE_ROWS = 50;

/** One row as the API gives it. */
export interface Row {
  rank: number;
  id: string;
  /** '' for a solve without a name and for a hidden one: shown as Anonymous. */
  name: string;
  moves: number;
  durationMs: number;
  /** The time was taken with a start token; an untimed solve's time is shown as such. It ranks nothing. */
  timed: boolean;
  /** Milliseconds since 1970. */
  created: number;
}

/** A page of a leaderboard. */
export interface Standings {
  challenge: string;
  puzzle: string;
  /** Every row of the leaderboard, not only this page's. */
  total: number;
  offset: number;
  rows: Row[];
}

const isCount = (v: unknown): v is number =>
  typeof v === 'number' && Number.isSafeInteger(v) && v >= 0;

// a row of the reply, or null when it is not one
function rowOf(v: unknown): Row | null {
  if (typeof v !== 'object' || v === null) {
    return null;
  }
  const { rank, id, name, moves, durationMs, timed, created } = v as Record<string, unknown>;
  if (
    !isCount(rank) ||
    typeof id !== 'string' ||
    typeof name !== 'string' ||
    !isCount(moves) ||
    !isCount(durationMs) ||
    typeof timed !== 'boolean' ||
    !isCount(created)
  ) {
    return null;
  }
  return { rank, id, name, moves, durationMs, timed, created };
}

/** A leaderboard reply read, or null when it is not one of `challenge`'s current version. */
export function standingsOf(body: Record<string, unknown>, challenge: Challenge): Standings | null {
  const { total, offset, rows } = body;
  if (
    body.challenge !== challenge.id ||
    body.puzzle !== challenge.puzzle ||
    !isCount(total) ||
    !isCount(offset) ||
    !Array.isArray(rows)
  ) {
    return null;
  }
  const read = (rows as unknown[]).map(rowOf);
  if (read.some((r) => r === null)) {
    return null;
  }
  return { challenge: challenge.id, puzzle: challenge.puzzle, total, offset, rows: read as Row[] };
}

/** GET /v1/leaderboard/all's reply read: what it holds of the challenges asked about. */
export interface AllStandings {
  /** Each challenge's first rows by its id (a board of another version, or not of the form, left out). */
  boards: Map<string, Standings>;
  /** The rank of each solve asked for by `mine` that the reply places, by its id. */
  ranks: Map<string, number>;
}

/**
 * The reply of GET /v1/leaderboard/all read for `challenges`, or null when
 * it is not one. A board of a challenge not asked about, or of another
 * puzzle version, is left out, as is a rank that is no rank.
 */
export function allStandingsOf(
  body: Record<string, unknown>,
  challenges: readonly Challenge[],
): AllStandings | null {
  const { boards, mine } = body;
  if (!Array.isArray(boards) || (mine !== undefined && !Array.isArray(mine))) {
    return null;
  }
  const out: AllStandings = { boards: new Map(), ranks: new Map() };
  for (const b of boards as unknown[]) {
    if (typeof b !== 'object' || b === null) {
      continue;
    }
    const c = challenges.find((x) => x.id === (b as Record<string, unknown>).challenge);
    const s = c === undefined ? null : standingsOf(b as Record<string, unknown>, c);
    if (s !== null) {
      out.boards.set(s.challenge, s);
    }
  }
  for (const m of (mine ?? []) as unknown[]) {
    if (typeof m !== 'object' || m === null) {
      continue;
    }
    const { id, rank } = m as Record<string, unknown>;
    if (typeof id === 'string' && isCount(rank) && rank > 0) {
      out.ranks.set(id, rank);
    }
  }
  return out;
}

/** The name a row shows. */
export function nameText(name: string): string {
  return name === '' ? 'Anonymous' : name;
}

const MONTHS = [
  'January',
  'February',
  'March',
  'April',
  'May',
  'June',
  'July',
  'August',
  'September',
  'October',
  'November',
  'December',
];

/** A date as the site writes one, in the viewer's time zone: "1 December 2026". */
export function dateText(ms: number): string {
  const d = new Date(ms);
  return `${String(d.getDate())} ${MONTHS[d.getMonth()] ?? ''} ${String(d.getFullYear())}`;
}

/**
 * The player's best recorded solve of a challenge's current version among
 * those this browser kept: fewest moves, then the earlier solve (the
 * leaderboard's order: the times rank nothing).
 */
export function bestOf(kept: readonly KeptSolve[], challenge: Challenge): KeptSolve | undefined {
  const mine = kept.filter(
    (s) =>
      s.state === 'recorded' &&
      s.id !== undefined &&
      s.challenge === challenge.id &&
      s.puzzle === challenge.puzzle,
  );
  mine.sort((a, b) => a.moves - b.moves || a.solvedAt - b.solvedAt);
  return mine[0];
}

/**
 * The ids of the player's best recorded solve on each of `challenges`
 * (bestOf), one a challenge at most: GET /v1/leaderboard/all's `mine`.
 */
export function bestIds(kept: readonly KeptSolve[], challenges: readonly Challenge[]): string[] {
  const ids: string[] = [];
  for (const c of challenges) {
    const id = bestOf(kept, c)?.id;
    if (id !== undefined) {
      ids.push(id);
    }
  }
  return ids;
}

/** The ids of the player's recorded solves of a challenge's current version. */
export function myIds(kept: readonly KeptSolve[], challenge: Challenge): Set<string> {
  const ids = new Set<string>();
  for (const s of kept) {
    if (
      s.state === 'recorded' &&
      s.id !== undefined &&
      s.challenge === challenge.id &&
      s.puzzle === challenge.puzzle
    ) {
      ids.add(s.id);
    }
  }
  return ids;
}

/** "Your best: #57, 412 moves"; without the rank when it is not known. */
export function bestText(moves: number, rank?: number): string {
  const count = `${String(moves)} ${moves === 1 ? 'move' : 'moves'}`;
  return rank === undefined ? `Your best: ${count}` : `Your best: #${String(rank)}, ${count}`;
}

/** How many pages of `rows` a leaderboard of `total` rows has (one at least). */
export function pageCount(total: number, rows: number): number {
  return Math.max(1, Math.ceil(total / rows));
}

/**
 * The page asked for by `?page=` (from 1), held to [1, `pages`]; 1 for
 * anything that is no whole number.
 */
export function pageAsked(text: string | null, pages = Number.MAX_SAFE_INTEGER): number {
  if (text === null || !/^[0-9]{1,6}$/.test(text)) {
    return 1;
  }
  return Math.max(1, Math.min(pages, Number(text)));
}

/**
 * Whether the player saved or named a solve of the challenge within the
 * API's cache time (a minute): the leaderboard is then asked for past the
 * browser's cache, so the solve is on it.
 */
export function freshlySolved(
  kept: readonly KeptSolve[],
  challenge: Challenge,
  now: number,
): boolean {
  return kept.some(
    (s) =>
      s.challenge === challenge.id && s.puzzle === challenge.puzzle && now - s.solvedAt < 60_000,
  );
}
