// SPDX-License-Identifier: GPL-3.0-or-later
//
// The reads (docs/CHALLENGE-PLAN.md, "What a move is, and what is ranked";
// decision 0052): a challenge's rows in rank order, every challenge's
// first rows in one reply, a solve's rank, and a solve's stored record.
// The order is the index's (migrations/0003_rank_by_date.sql): fewest
// moves, then the earlier solve, the id last, so no two rows tie and a
// rank is one more than the rows that come first. A solve's time and
// whether it was timed rank nothing (a copy of a solve's path made later
// can never pass it, however fast it is replayed); they are given with
// the row. A hidden row keeps its place and its replay; its name is not
// given.
//
// What a read may cost is the other half of this file. D1's free plan
// stops at 5 million rows read a day, for everyone, so no read may cost
// rows in proportion to what a client chooses to ask:
//
// - Only the pages the site shows are served: a leaderboard's first ten
//   rows, and fifty rows from a multiple of fifty that is short of its
//   end. Anything else is refused before D1 is asked.
// - A leaderboard's size and version are a row of `boards` that triggers
//   keep (migrations/0002_boards.sql), read for all leaderboards at once
//   and kept a minute. Nothing is counted.
// - A page and a rank are kept in the cache under their leaderboard's
//   version, for a day: they are read from D1 again only when a solve was
//   added, named or hidden. A minute is how far behind a reply may be.
// - A rank is summed from the `tally` of solves by their moves (some
//   twenty rows, not every row ahead of the solve), and what ranks a solve
//   never changes, so that is kept too.
//
// The cache is this location's own; its entries are under paths no route
// serves (`/_kept/…`), written by this Worker only, without CORS headers
// (the router adds them for each caller).

import { challengeById, CHALLENGES } from '../../../web/src/challenge/challenges.ts';
import type { Challenge } from '../../../web/src/challenge/challenges.ts';

import { allowsTest, CACHE_SECONDS, KEPT_SECONDS, PAGE_ROWS, SUMMARY_ROWS } from './env.ts';
import type { Env } from './env.ts';
import { jsonText, refusal } from './http.ts';
import { ID_PATTERN } from './tokens.ts';

/**
 * A solve's row as far as its standing and an accepted solve's reply read
 * it. What ranks it is its leaderboard (`challenge`, `puzzle`), `moves`,
 * `created` and `id`: none of them ever changes.
 */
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

/** A leaderboard's row of `boards`: how many solves it has, and its version. */
export interface BoardState {
  total: number;
  /** One more at every change a reader can see: a solve added, named, hidden. */
  version: number;
}

/** What a request's reads share: the request, the bindings, and what was read of the leaderboards. */
interface Scope {
  request: Request;
  env: Env;
  ctx: ExecutionContext;
  boards?: Promise<Map<string, BoardState>>;
}

/** Where a solve's record is kept in R2. */
export function recordKey(challenge: string, puzzle: string, id: string): string {
  return `solves/${challenge}/${puzzle}/${id}.json`;
}

/**
 * How many rows of its leaderboard come before a solve, in one statement
 * that reads some twenty rows however long the leaderboard is: the solves
 * of fewer moves are summed from the tally (its spans of 512, 64, 8 and 1
 * moves below the solve's: at most seven rows of each width, and one more
 * a 512 moves), and those of the same moves that come first are two
 * ranges of the rank index: the earlier ones, and those of the same
 * instant with a lesser id. The spans' bounds are worked out here: D1
 * binds a number as a real, and SQL would not divide it as a whole one.
 */
export function beforeQuery(db: D1Database, s: Ranked): D1PreparedStatement {
  const tally = 'SELECT COALESCE(SUM(n), 0) FROM tally WHERE challenge = ?1 AND puzzle = ?2';
  const tied = 'SELECT COUNT(*) FROM solves WHERE challenge = ?1 AND puzzle = ?2 AND moves = ?3';
  return db
    .prepare(
      `SELECT (${tally} AND level = 3 AND bucket < ?6)
            + (${tally} AND level = 2 AND bucket >= ?6 * 8 AND bucket < ?7)
            + (${tally} AND level = 1 AND bucket >= ?7 * 8 AND bucket < ?8)
            + (${tally} AND level = 0 AND bucket >= ?8 * 8 AND bucket < ?3)
            + (${tied} AND created < ?4)
            + (${tied} AND created = ?4 AND id < ?5) AS n`,
    )
    .bind(
      s.challenge,
      s.puzzle,
      s.moves,
      s.created,
      s.id,
      Math.floor(s.moves / 512),
      Math.floor(s.moves / 64),
      Math.floor(s.moves / 8),
    );
}

/** A leaderboard's row of `boards`, in one statement (boardOf reads its answer). */
export function boardQuery(db: D1Database, challenge: string, puzzle: string): D1PreparedStatement {
  return db
    .prepare('SELECT total, version FROM boards WHERE challenge = ?1 AND puzzle = ?2')
    .bind(challenge, puzzle);
}

/**
 * The two queries of a solve's standing, for one batch: how many rows of
 * its leaderboard come before it (countOf), and the leaderboard's size and
 * version (boardOf).
 */
export function standingQueries(
  db: D1Database,
  s: Ranked,
): [D1PreparedStatement, D1PreparedStatement] {
  return [beforeQuery(db, s), boardQuery(db, s.challenge, s.puzzle)];
}

/** A count query's answer. */
export function countOf(result: D1Result | undefined): number {
  const n = (result?.results[0] as { n?: unknown } | undefined)?.n;
  return typeof n === 'number' ? n : 0;
}

/** A boardQuery's answer; a leaderboard without a solve has no row yet. */
export function boardOf(result: D1Result | undefined): BoardState {
  const row = result?.results[0] as Partial<BoardState> | undefined;
  return {
    total: typeof row?.total === 'number' ? row.total : 0,
    version: typeof row?.version === 'number' ? row.version : 0,
  };
}

// the headers of a read: the browser may keep it for a minute
const CACHED = { 'Cache-Control': `public, max-age=${String(CACHE_SECONDS)}` };

/** Where this Worker keeps what it last read of every leaderboard's size and version. */
export const BOARDS_KEPT = '/_kept/boards';

const keptAt = (scope: Scope, path: string): Request =>
  new Request(new URL(path, scope.request.url));

// the text this Worker kept under `path` in this location's cache; null when there is none
async function kept(scope: Scope, path: string): Promise<string | null> {
  const hit = await caches.default.match(keptAt(scope, path));
  return hit === undefined ? null : hit.text();
}

// keeps `text` under `path` for `seconds`
function keep(scope: Scope, path: string, text: string, seconds: number): void {
  const entry = jsonText(200, text, { 'Cache-Control': `public, max-age=${String(seconds)}` });
  scope.ctx.waitUntil(caches.default.put(keptAt(scope, path), entry));
}

const boardKey = (challenge: string, puzzle: string): string => `${challenge}/${puzzle}`;

/**
 * Every leaderboard's size and version, as this location last read them:
 * once a request, from the cache within the minute, else the whole of
 * `boards` (a row a leaderboard: a handful).
 */
function boardStates(scope: Scope): Promise<Map<string, BoardState>> {
  scope.boards ??= (async (): Promise<Map<string, BoardState>> => {
    const had = await kept(scope, BOARDS_KEPT);
    if (had !== null) {
      return new Map(JSON.parse(had) as [string, BoardState][]);
    }
    const { results } = await scope.env.DB.prepare(
      'SELECT challenge, puzzle, total, version FROM boards',
    ).all<BoardState & { challenge: string; puzzle: string }>();
    const read = new Map(
      results.map((r) => [boardKey(r.challenge, r.puzzle), { total: r.total, version: r.version }]),
    );
    keep(scope, BOARDS_KEPT, JSON.stringify([...read]), CACHE_SECONDS);
    return read;
  })();
  return scope.boards;
}

const NO_SOLVES: BoardState = { total: 0, version: 0 };

// a leaderboard's size and version as this request knows them
async function stateOf(scope: Scope, challenge: string, puzzle: string): Promise<BoardState> {
  return (await boardStates(scope)).get(boardKey(challenge, puzzle)) ?? NO_SOLVES;
}

/**
 * What a read of D1 just found of a leaderboard. When that is another
 * version than the one this location went on, what it kept of the
 * leaderboards is dropped, so the next request reads them again and looks
 * under the new version at once (not after the rest of the minute, every
 * request missing until then).
 */
async function learned(
  scope: Scope,
  challenge: string,
  puzzle: string,
  found: BoardState,
): Promise<void> {
  const states = await boardStates(scope);
  const key = boardKey(challenge, puzzle);
  if ((states.get(key) ?? NO_SOLVES).version !== found.version) {
    states.set(key, found);
    scope.ctx.waitUntil(caches.default.delete(keptAt(scope, BOARDS_KEPT)));
  }
}

/**
 * Drops what this location keeps of the leaderboards' versions and of a
 * solve's record, after a solve was accepted or named here: the player's
 * next look is then fresh (the write gave the leaderboard a new version,
 * and its pages are kept by version). Other locations catch up within the
 * minute.
 */
export function forget(request: Request, ctx: ExecutionContext, id: string): void {
  for (const path of [BOARDS_KEPT, `/v1/solves/${id}`]) {
    ctx.waitUntil(caches.default.delete(new Request(new URL(path, request.url))));
  }
}

// a page's reply as JSON text
function pageText(
  challenge: Challenge,
  total: number,
  limit: number,
  offset: number,
  rows: readonly LeaderboardRow[],
): string {
  return JSON.stringify({
    challenge: challenge.id,
    puzzle: challenge.puzzle,
    total,
    offset,
    limit,
    rows,
  });
}

/**
 * A page of a challenge's current leaderboard, as the reply's JSON text:
 * `limit` rows from `offset` (one of the pages there are: pageAsked). A
 * page past the end is empty without a read; one kept under the
 * leaderboard's version is the cache's; else the rows are read (`offset`
 * and `limit` rows of the rank index) with the leaderboard's row in one
 * batch, so the total is the one the rows were read at.
 */
async function page(
  scope: Scope,
  challenge: Challenge,
  limit: number,
  offset: number,
): Promise<string> {
  const state = await stateOf(scope, challenge.id, challenge.puzzle);
  if (offset >= state.total) {
    return pageText(challenge, state.total, limit, offset, []);
  }
  const path = (version: number): string =>
    `/_kept/page/${challenge.id}/${challenge.puzzle}/${String(limit)}/${String(offset)}/${String(version)}`;
  const had = await kept(scope, path(state.version));
  if (had !== null) {
    return had;
  }
  const db = scope.env.DB;
  const [read, board] = await db.batch([
    db
      .prepare(
        `SELECT id, name, hidden, moves, duration_ms, timed, created FROM solves
         WHERE challenge = ?1 AND puzzle = ?2
         ORDER BY moves, created, id
         LIMIT ?3 OFFSET ?4`,
      )
      .bind(challenge.id, challenge.puzzle, limit, offset),
    boardQuery(db, challenge.id, challenge.puzzle),
  ]);
  const rows = (read?.results ?? []) as {
    id: string;
    name: string;
    hidden: number;
    moves: number;
    duration_ms: number;
    timed: number;
    created: number;
  }[];
  const found = boardOf(board);
  const text = pageText(
    challenge,
    found.total,
    limit,
    offset,
    rows.map((r, i): LeaderboardRow => ({
      rank: offset + i + 1,
      id: r.id,
      name: r.hidden === 0 ? r.name : '',
      moves: r.moves,
      durationMs: r.duration_ms,
      timed: r.timed === 1,
      created: r.created,
    })),
  );
  keep(scope, path(found.version), text, KEPT_SECONDS);
  await learned(scope, challenge.id, challenge.puzzle, found);
  return text;
}

// a query's values of `name`, when it has one at most: that one, or `fallback`; else null
function oneOf(url: URL, name: string, fallback: string): string | null {
  const all = url.searchParams.getAll(name);
  return all.length > 1 ? null : (all[0] ?? fallback);
}

/**
 * The page a query asks for, or null when it is none of the pages there
 * are: the first ten rows (`limit=10`, the default, with no offset but 0),
 * or fifty rows from a multiple of fifty (`limit=50&offset=…`). Whatever
 * else the query holds is not read.
 */
export function pageAsked(url: URL): { limit: number; offset: number } | null {
  const limit = oneOf(url, 'limit', String(SUMMARY_ROWS));
  const offset = oneOf(url, 'offset', '0');
  if (limit === null || offset === null || !/^(0|[1-9][0-9]{0,8})$/.test(offset)) {
    return null;
  }
  if (limit === String(SUMMARY_ROWS)) {
    return offset === '0' ? { limit: SUMMARY_ROWS, offset: 0 } : null;
  }
  if (limit === String(PAGE_ROWS) && Number(offset) % PAGE_ROWS === 0) {
    return { limit: PAGE_ROWS, offset: Number(offset) };
  }
  return null;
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
  const asked = pageAsked(new URL(request.url));
  if (asked === null) {
    return refusal(422, 'bad_request', {
      detail: 'limit=10, or limit=50 with an offset that is a multiple of 50',
    });
  }
  return jsonText(
    200,
    await page({ request, env, ctx }, challenge, asked.limit, asked.offset),
    CACHED,
  );
}

// what ranks a solve: kept, since it never changes; null for an id of no solve
async function rankedOf(scope: Scope, id: string): Promise<Ranked | null> {
  const path = `/_kept/solve/${id}`;
  const had = await kept(scope, path);
  if (had !== null) {
    return JSON.parse(had) as Ranked;
  }
  const row = await scope.env.DB.prepare(
    'SELECT id, challenge, puzzle, moves, timed, duration_ms, created FROM solves WHERE id = ?1',
  )
    .bind(id)
    .first<Ranked>();
  if (row !== null) {
    keep(scope, path, JSON.stringify(row), KEPT_SECONDS);
  }
  return row;
}

/**
 * Where a solve stands on its leaderboard, as JSON text: `{id, challenge,
 * puzzle, rank, total}`; null for an id of no solve. Kept under the
 * leaderboard's version, as a page is.
 */
async function standing(scope: Scope, id: string): Promise<string | null> {
  const solve = await rankedOf(scope, id);
  if (solve === null) {
    return null;
  }
  const state = await stateOf(scope, solve.challenge, solve.puzzle);
  const path = (version: number): string => `/_kept/rank/${id}/${String(version)}`;
  const had = await kept(scope, path(state.version));
  if (had !== null) {
    return had;
  }
  const [before, board] = await scope.env.DB.batch(standingQueries(scope.env.DB, solve));
  const found = boardOf(board);
  const text = JSON.stringify({
    id,
    challenge: solve.challenge,
    puzzle: solve.puzzle,
    rank: countOf(before) + 1,
    total: found.total,
  });
  keep(scope, path(found.version), text, KEPT_SECONDS);
  await learned(scope, solve.challenge, solve.puzzle, found);
  return text;
}

/** The challenges this Worker lists: the registry's, the test challenge only where it is allowed. */
function listed(env: Env): Challenge[] {
  return CHALLENGES.filter((c) => c.test !== true || allowsTest(env));
}

/**
 * GET /v1/leaderboard/all: every challenge's first ten rows and total in
 * one reply, `{boards: [...]}`, each as GET /v1/leaderboard/:challenge
 * gives it, in the registry's order. With `?mine=<id>,<id>` (solve ids, a
 * challenge each at most) also `mine`: where each of those solves stands,
 * as GET /v1/solves/:id/rank gives it, those of no solve left out. So the
 * site's page of all the leaderboards, with the visitor's best on each,
 * is one request.
 */
export async function leaderboards(
  request: Request,
  env: Env,
  ctx: ExecutionContext,
): Promise<Response> {
  const challenges = listed(env);
  const url = new URL(request.url);
  const mine = url.searchParams.has('mine') ? oneOf(url, 'mine', '') : undefined;
  const ids = typeof mine === 'string' ? mine.split(',') : [];
  if (
    mine === null ||
    ids.length > challenges.length ||
    new Set(ids).size !== ids.length ||
    !ids.every((id) => ID_PATTERN.test(id))
  ) {
    return refusal(422, 'bad_request', { detail: 'mine: solve ids, a challenge each at most' });
  }
  const scope: Scope = { request, env, ctx };
  // one after another: every board's page is one read of the cache, or one of D1
  const boards: string[] = [];
  for (const c of challenges) {
    boards.push(await page(scope, c, SUMMARY_ROWS, 0));
  }
  const stands: string[] = [];
  for (const id of ids) {
    const text = await standing(scope, id);
    if (text !== null) {
      stands.push(text);
    }
  }
  const more = mine === undefined ? '' : `,"mine":[${stands.join(',')}]`;
  return jsonText(200, `{"boards":[${boards.join(',')}]${more}}`, CACHED);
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
  const text = await standing({ request, env, ctx }, id);
  return text === null ? refusal(404, 'not_found') : jsonText(200, text, CACHED);
}

/**
 * A reply through the Cache API: the one kept under `key` (a path of this
 * Worker's own making, so no query of a client's splits the cache), or
 * `make`'s, kept when it is a 200.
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
