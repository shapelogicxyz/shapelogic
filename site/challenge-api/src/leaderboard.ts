// SPDX-License-Identifier: GPL-3.0-or-later
//
// The leaderboards (docs/CHALLENGE-PLAN.md, "What a move is, and what is
// ranked"): a challenge's rows in rank order, a solve's rank, and a solve's
// stored record, each read through the Cache API for a minute. The order
// is the index's (migrations/0001_solves.sql): fewest moves, a timed solve
// before an untimed one, the shorter time, the earlier solve, the id last,
// so no two rows tie and a rank is one more than the rows that come first.
// A hidden row keeps its place and its replay; its name is not given.

import { challengeById } from '../../../web/src/challenge/challenges.ts';

import { allowsTest, CACHE_SECONDS, MAX_OFFSET, MAX_PAGE_ROWS, PAGE_ROWS } from './env.ts';
import type { Env } from './env.ts';
import { json, refusal } from './http.ts';
import { ID_PATTERN } from './tokens.ts';

/** What ranks a solve: its row's ordering columns. */
export interface Ranked {
  id: string;
  challenge: string;
  puzzle: string;
  moves: number;
  timed: number;
  duration_ms: number;
  created: number;
}

/** A leaderboard's row as the API gives it. */
export interface LeaderboardRow {
  rank: number;
  id: string;
  /** '' for a solve without a name, and for a hidden one: shown as Anonymous. */
  name: string;
  moves: number;
  durationMs: number;
  timed: boolean;
  /** Milliseconds since 1970. */
  created: number;
}

/** Where a solve's record is kept in R2. */
export function recordKey(challenge: string, puzzle: string, id: string): string {
  return `solves/${challenge}/${puzzle}/${id}.json`;
}

/**
 * The two queries of a solve's standing, for one batch: how many rows of
 * its leaderboard come before it, and how many rows there are.
 */
export function standingQueries(
  db: D1Database,
  s: Ranked,
): [D1PreparedStatement, D1PreparedStatement] {
  return [
    db
      .prepare(
        `SELECT COUNT(*) AS n FROM solves
         WHERE challenge = ?1 AND puzzle = ?2 AND moves <= ?3 AND (
           moves < ?3 OR timed > ?4 OR (timed = ?4 AND (
             duration_ms < ?5 OR (duration_ms = ?5 AND (
               created < ?6 OR (created = ?6 AND id < ?7))))))`,
      )
      .bind(s.challenge, s.puzzle, s.moves, s.timed, s.duration_ms, s.created, s.id),
    db
      .prepare('SELECT COUNT(*) AS n FROM solves WHERE challenge = ?1 AND puzzle = ?2')
      .bind(s.challenge, s.puzzle),
  ];
}

/** A count query's answer. */
export function countOf(result: D1Result | undefined): number {
  const n = (result?.results[0] as { n?: unknown } | undefined)?.n;
  return typeof n === 'number' ? n : 0;
}

// the headers of a reply kept for a minute, here and by the browser
const CACHED = { 'Cache-Control': `public, max-age=${String(CACHE_SECONDS)}` };

/**
 * A reply through the Cache API: the one kept under `key` (a path and
 * query of this Worker's own making, so no query of a client's splits the
 * cache), or `make`'s, kept when it is a 200. The replies carry no CORS
 * headers: the router adds them for each caller.
 */
async function cached(
  request: Request,
  ctx: ExecutionContext,
  key: string,
  make: () => Promise<Response>,
): Promise<Response> {
  const cacheKey = new Request(new URL(key, request.url));
  const hit = await caches.default.match(cacheKey);
  if (hit !== undefined) {
    return hit;
  }
  const fresh = await make();
  if (fresh.status === 200) {
    ctx.waitUntil(caches.default.put(cacheKey, fresh.clone()));
  }
  return fresh;
}

// a leaderboard page's cache key
const pageKey = (challenge: string, limit: number, offset: number): string =>
  `/v1/leaderboard/${challenge}?limit=${String(limit)}&offset=${String(offset)}`;

/**
 * Drops what this location's cache holds of a challenge's first pages (the
 * page of ten and the page of fifty) and of a solve's own replies, after a
 * solve was accepted or named: the player's next look is then fresh. Other
 * locations catch up within the minute.
 */
export function forget(
  request: Request,
  ctx: ExecutionContext,
  challenge: string,
  id: string,
): void {
  const keys = [
    pageKey(challenge, PAGE_ROWS, 0),
    pageKey(challenge, MAX_PAGE_ROWS, 0),
    `/v1/solves/${id}`,
    `/v1/solves/${id}/rank`,
  ];
  for (const key of keys) {
    ctx.waitUntil(caches.default.delete(new Request(new URL(key, request.url))));
  }
}

// a whole number a query gives, held to [min, max]; `fallback` when it gives none
function queryNumber(url: URL, name: string, fallback: number, min: number, max: number): number {
  const text = url.searchParams.get(name);
  if (text === null || !/^[0-9]{1,9}$/.test(text)) {
    return fallback;
  }
  return Math.max(min, Math.min(max, Number(text)));
}

/** GET /v1/leaderboard/:challenge: the current puzzle version's rows from `offset`, and the total. */
export async function leaderboard(
  request: Request,
  env: Env,
  ctx: ExecutionContext,
  challengeId: string,
): Promise<Response> {
  const challenge = challengeById(challengeId, allowsTest(env));
  if (challenge === undefined) {
    return refusal(404, 'unknown_challenge');
  }
  const url = new URL(request.url);
  const limit = queryNumber(url, 'limit', PAGE_ROWS, 1, MAX_PAGE_ROWS);
  const offset = queryNumber(url, 'offset', 0, 0, MAX_OFFSET);
  return cached(request, ctx, pageKey(challenge.id, limit, offset), async () => {
    const [page, total] = await env.DB.batch([
      env.DB.prepare(
        `SELECT id, name, hidden, moves, duration_ms, timed, created FROM solves
         WHERE challenge = ?1 AND puzzle = ?2
         ORDER BY moves, timed DESC, duration_ms, created, id
         LIMIT ?3 OFFSET ?4`,
      ).bind(challenge.id, challenge.puzzle, limit, offset),
      env.DB.prepare('SELECT COUNT(*) AS n FROM solves WHERE challenge = ?1 AND puzzle = ?2').bind(
        challenge.id,
        challenge.puzzle,
      ),
    ]);
    const rows = (page?.results ?? []) as {
      id: string;
      name: string;
      hidden: number;
      moves: number;
      duration_ms: number;
      timed: number;
      created: number;
    }[];
    return json(
      200,
      {
        challenge: challenge.id,
        puzzle: challenge.puzzle,
        total: countOf(total),
        offset,
        limit,
        rows: rows.map((r, i): LeaderboardRow => ({
          rank: offset + i + 1,
          id: r.id,
          name: r.hidden === 0 ? r.name : '',
          moves: r.moves,
          durationMs: r.duration_ms,
          timed: r.timed === 1,
          created: r.created,
        })),
      },
      CACHED,
    );
  });
}

/** GET /v1/solves/:id/rank: where a solve stands on its leaderboard now. */
export async function rank(
  request: Request,
  env: Env,
  ctx: ExecutionContext,
  id: string,
): Promise<Response> {
  if (!ID_PATTERN.test(id)) {
    return refusal(404, 'not_found');
  }
  return cached(request, ctx, `/v1/solves/${id}/rank`, async () => {
    const row = await env.DB.prepare(
      'SELECT id, challenge, puzzle, moves, timed, duration_ms, created FROM solves WHERE id = ?1',
    )
      .bind(id)
      .first<Ranked>();
    if (row === null) {
      return refusal(404, 'not_found');
    }
    const [before, total] = await env.DB.batch(standingQueries(env.DB, row));
    return json(
      200,
      {
        id,
        challenge: row.challenge,
        puzzle: row.puzzle,
        rank: countOf(before) + 1,
        total: countOf(total),
      },
      CACHED,
    );
  });
}

/**
 * GET /v1/solves/:id: the stored record with what the server added (id,
 * moves, durationMs, timed, created) and the name as it is now ('' when
 * hidden or not set). The object is the record's JSON text, ending in
 * `}`: the name is put in before that brace, so nothing is parsed here.
 */
export async function storedRecord(
  request: Request,
  env: Env,
  ctx: ExecutionContext,
  id: string,
): Promise<Response> {
  if (!ID_PATTERN.test(id)) {
    return refusal(404, 'not_found');
  }
  return cached(request, ctx, `/v1/solves/${id}`, async () => {
    const row = await env.DB.prepare(
      'SELECT challenge, puzzle, name, hidden FROM solves WHERE id = ?1',
    )
      .bind(id)
      .first<{ challenge: string; puzzle: string; name: string; hidden: number }>();
    if (row === null) {
      return refusal(404, 'not_found');
    }
    const object = await env.RECORDS.get(recordKey(row.challenge, row.puzzle, id));
    if (object === null) {
      return refusal(404, 'not_found');
    }
    const stored = new Uint8Array(await object.arrayBuffer());
    const name = row.hidden === 0 ? row.name : '';
    const tail = new TextEncoder().encode(`,"name":${JSON.stringify(name)}}`);
    const body = new Uint8Array(stored.byteLength - 1 + tail.byteLength);
    body.set(stored.subarray(0, -1));
    body.set(tail, stored.byteLength - 1);
    return new Response(body, {
      status: 200,
      headers: {
        'Content-Type': 'application/json; charset=utf-8',
        'X-Content-Type-Options': 'nosniff',
        ...CACHED,
      },
    });
  });
}
