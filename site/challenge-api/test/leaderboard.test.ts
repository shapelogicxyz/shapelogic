// SPDX-License-Identifier: GPL-3.0-or-later
//
// The reads (src/leaderboard.ts): a leaderboard's order with every tie
// broken (the fewest moves, then the earlier solve, then the id: never by
// time taken, nor by whether the solve was timed), hidden rows, the pages there are, every challenge's first rows in one reply, a
// solve's rank, the stored record; how far behind a reply may be (a
// minute), and what a read costs in rows of D1 (test/meter.ts): nothing a
// second time, and never the length of the leaderboard for a count.

import { env } from 'cloudflare:workers';
import { describe, expect, it } from 'vitest';

import { CHALLENGES } from '../../../web/src/challenge/challenges.ts';
import { parseRecord } from '../../../web/src/challenge/solve-format.ts';

import { BOARDS_KEPT } from '../src/leaderboard.ts';
import type { LeaderboardRow } from '../src/leaderboard.ts';

import { accept, API, call, fields, limiter, newClient, startToken } from './call.ts';
import { metered } from './meter.ts';
import { challenge, recordOf, SOLVE3, SOLVE3B, SOLVE4, TEST } from './records.ts';

interface Board {
  challenge: string;
  puzzle: string;
  total: number;
  offset: number;
  limit: number;
  rows: LeaderboardRow[];
}

// a row put straight into the index: what ranks it, and a name
interface Seed {
  id: string;
  moves: number;
  timed: 0 | 1;
  ms: number;
  created: number;
  name?: string;
  hidden?: 0 | 1;
  puzzle?: string;
  challenge?: string;
}

// ids as the Worker makes them: 26 characters
const id = (n: number): string => `0000000000000000000000${String(n).padStart(4, '0')}`;

async function seed(rows: readonly Seed[]): Promise<void> {
  for (let from = 0; from < rows.length; from += 100) {
    await seedBatch(rows.slice(from, from + 100));
  }
}

async function seedBatch(rows: readonly Seed[]): Promise<void> {
  await env.DB.batch(
    rows.map((r) =>
      env.DB.prepare(
        `INSERT INTO solves (id, challenge, puzzle, moves, actions, duration_ms, timed, name, hidden,
                             path_hash, app, format, created)
         VALUES (?1, ?2, ?3, ?4, ?4, ?5, ?6, ?7, ?8, ?1, 'seed', 1, ?9)`,
      ).bind(
        r.id,
        r.challenge ?? TEST.id,
        r.puzzle ?? TEST.puzzle,
        r.moves,
        r.ms,
        r.timed,
        r.name ?? '',
        r.hidden ?? 0,
        r.created,
      ),
    ),
  );
}

async function board(query = '', db?: D1Database): Promise<Board> {
  const reply = await call(
    'GET',
    `/v1/leaderboard/${TEST.id}${query}`,
    undefined,
    db === undefined ? {} : { env: { DB: db } },
  );
  expect(reply.status, query).toBe(200);
  return reply.json<Board>();
}

// a minute later: what this location kept of the leaderboards' versions has run out
async function minutePasses(): Promise<void> {
  await caches.default.delete(new Request(`${API}${BOARDS_KEPT}`));
}

// `n` rows of every length from 100 to 999 moves and of every kind of tie, as no order
function spread(n: number): Seed[] {
  return Array.from({ length: n }, (_, i) => ({
    id: id(i),
    moves: 100 + ((i * 7919) % 900),
    timed: i % 2 === 0 ? 1 : 0,
    ms: 1000 + (i % 13),
    created: 5000 + (i % 5),
  }));
}

// the ids of the test challenge's rows in rank order
async function ranked(): Promise<string[]> {
  const { results } = await env.DB.prepare(
    `SELECT id FROM solves WHERE challenge = ?1 AND puzzle = ?2
     ORDER BY moves, created, id`,
  )
    .bind(TEST.id, TEST.puzzle)
    .all<{ id: string }>();
  return results.map((r) => r.id);
}

// in rank order: each differs from the one before in the first thing that breaks their tie
const RANKED: Seed[] = [
  { id: id(7), moves: 3, timed: 0, ms: 20_000, created: 10 }, // the first to solve in 3: untimed and slow
  { id: id(1), moves: 3, timed: 0, ms: 10, created: 50, name: 'Untimed' }, // later, however fast
  { id: id(8), moves: 3, timed: 1, ms: 6000, created: 100 }, // later, though timed
  { id: id(2), moves: 3, timed: 1, ms: 9000, created: 200, name: 'Hidden', hidden: 1 },
  { id: id(3), moves: 3, timed: 1, ms: 6000, created: 200 }, // the same instant: by id, not by time
  { id: id(9), moves: 3, timed: 1, ms: 5000, created: 900, name: 'Ada' }, // the fastest in 3, and the last
  { id: id(4), moves: 4, timed: 1, ms: 1, created: 1, name: 'Longer' }, // more moves, however early and fast
  { id: id(5), moves: 5, timed: 0, ms: 1, created: 1 },
];

describe('GET /v1/leaderboard/:challenge', () => {
  it('is empty before any solve', async () => {
    expect(await board()).toEqual({
      challenge: TEST.id,
      puzzle: TEST.puzzle,
      total: 0,
      offset: 0,
      limit: 10,
      rows: [],
    });
  });

  it('orders by moves, then the earlier solve, then id, whatever the times; a hidden row keeps its place without its name', async () => {
    // put in out of order, with rows of another version and another challenge among them
    await seed([
      ...[...RANKED].reverse(),
      {
        id: id(20),
        moves: 1,
        timed: 1,
        ms: 1,
        created: 1,
        puzzle: 'test-nested-v0-0000000000000000',
      },
      { id: id(21), moves: 1, timed: 1, ms: 1, created: 1, challenge: 'heart8-b1' },
    ]);
    const got = await board();
    expect(got.total).toBe(8);
    expect(got.rows.map((r) => r.id)).toEqual(RANKED.map((r) => r.id));
    expect(got.rows.map((r) => r.rank)).toEqual([1, 2, 3, 4, 5, 6, 7, 8]);
    expect(got.rows.map((r) => r.name)).toEqual(['', 'Untimed', '', '', '', 'Ada', 'Longer', '']);
    // a copy of the first solve's path made later ranks behind it, however fast it is replayed
    expect(got.rows[0]).toEqual({
      rank: 1,
      id: id(7),
      name: '',
      moves: 3,
      durationMs: 20_000,
      timed: false,
      created: 10,
    });
    expect(got.rows[5]).toMatchObject({ name: 'Ada', timed: true, durationMs: 5000 });
    // nothing says which row is hidden
    expect(JSON.stringify(got)).not.toContain('idden');
  });

  it('serves only the pages the site shows: ten rows, or fifty from a multiple of fifty', async () => {
    await seed(RANKED);
    const meter = metered(env.DB);
    const refused = [
      '?limit=1',
      '?limit=2',
      '?limit=7&offset=99999',
      '?limit=11',
      '?limit=49',
      '?limit=0',
      '?limit=5000',
      '?limit=abc',
      '?limit=-1',
      '?limit=1e3',
      '?limit=',
      '?limit=010',
      '?limit=10&offset=10',
      '?limit=10&offset=5',
      '?offset=10',
      '?offset=x',
      '?offset=',
      '?limit=50&offset=25',
      '?limit=50&offset=31337',
      '?limit=50&offset=-50',
      '?limit=50&offset=050',
      '?limit=50&offset=1e2',
      '?limit=50&offset=50.0',
      '?limit=50&offset=99999999950',
      '?limit=10&limit=50',
      '?limit=50&offset=0&offset=50',
    ];
    for (const [i, query] of refused.entries()) {
      if (i % 20 === 0) {
        newClient();
      }
      const reply = await call('GET', `/v1/leaderboard/${TEST.id}${query}`, undefined, {
        env: { DB: meter.db },
      });
      expect([reply.status, (await fields(reply)).reason], query).toEqual([422, 'bad_request']);
      expect(reply.headers.get('Cache-Control'), query).toBe('no-store');
    }
    // refused before D1 is asked anything
    expect(meter.queries).toBe(0);
    for (const [query, limit] of [
      ['', 10],
      ['?limit=10', 10],
      ['?limit=10&offset=0', 10],
      ['?offset=0', 10],
      ['?limit=50', 50],
      ['?limit=50&offset=0', 50],
      ['?x=1&limit=50&y=2', 50],
    ] as const) {
      const page = await board(query);
      expect(page, query).toMatchObject({ total: 8, limit, offset: 0 });
      expect(page.rows.map((r) => r.id)).toEqual(RANKED.map((r) => r.id));
    }
  });

  it('gives fifty rows a page in rank order, and an empty page past the end without a read', async () => {
    await seed(spread(120));
    const order = await ranked();
    const meter = metered(env.DB);
    const pages = [
      await board('?limit=50', meter.db),
      await board('?limit=50&offset=50', meter.db),
      await board('?limit=50&offset=100', meter.db),
    ];
    expect(pages.map((p) => [p.total, p.offset, p.limit, p.rows.length])).toEqual([
      [120, 0, 50, 50],
      [120, 50, 50, 50],
      [120, 100, 50, 20],
    ]);
    expect(pages.flatMap((p) => p.rows.map((r) => r.id))).toEqual(order);
    expect(pages.flatMap((p) => p.rows.map((r) => r.rank))).toEqual(order.map((_, i) => i + 1));
    expect((await board()).rows.map((r) => r.id)).toEqual(order.slice(0, 10));
    // past the end: the total, no rows, and nothing read
    meter.reset();
    for (const query of [
      '?limit=50&offset=150',
      '?limit=50&offset=200',
      '?limit=50&offset=999999950',
    ]) {
      const past = await board(query, meter.db);
      expect([past.total, past.rows], query).toEqual([120, []]);
    }
    expect(meter.queries).toBe(0);
  });

  it('is a minute behind at most: a row put in behind its back is seen then, a solve or a name made here at once', async () => {
    await seed(RANKED.slice(0, 2));
    const first = await call('GET', `/v1/leaderboard/${TEST.id}`);
    expect(first.headers.get('Cache-Control')).toBe('public, max-age=60');
    expect((await first.json<Board>()).total).toBe(2);
    // a row behind the cache's back is not seen yet, under any spelling of the same page
    await seed(RANKED.slice(2, 3));
    for (const query of ['', '?limit=10', '?offset=0&limit=10&x=1', '?limit=10&cachebust=2']) {
      expect((await board(query)).total, query).toBe(2);
    }
    // a minute later it is
    await minutePasses();
    expect((await board()).total).toBe(3);
    // a page this location had not read brings the news of a new version with it
    await seed(RANKED.slice(3, 4));
    expect((await board()).total).toBe(3);
    expect((await board('?limit=50')).total).toBe(4);
    expect((await board()).total).toBe(4);
    // a solve accepted here is seen here at once
    const solved = await accept(recordOf(SOLVE3));
    expect((await board()).total).toBe(5);
    await seed(RANKED.slice(4, 5));
    expect((await board()).total).toBe(5);
    // and so is its name
    const named = await call('PATCH', `/v1/solves/${solved.id}`, {
      name: 'Grace',
      editToken: solved.editToken,
    });
    expect(named.status).toBe(200);
    const fresh = await board();
    expect(fresh.total).toBe(6);
    expect(fresh.rows.find((r) => r.id === solved.id)?.name).toBe('Grace');
    expect((await board('?limit=50')).rows.find((r) => r.id === solved.id)?.name).toBe('Grace');
    // a name hidden by hand (just challenge-hide) is gone within the minute
    await env.DB.prepare('UPDATE solves SET hidden = 1 WHERE id = ?1').bind(solved.id).run();
    expect((await board()).rows.find((r) => r.id === solved.id)?.name).toBe('Grace');
    await minutePasses();
    for (const query of ['', '?limit=50']) {
      expect((await board(query)).rows.find((r) => r.id === solved.id)?.name, query).toBe('');
    }
    // and a row deleted by hand
    await env.DB.prepare('DELETE FROM solves WHERE id = ?1').bind(solved.id).run();
    await minutePasses();
    const after = await board();
    expect([after.total, after.rows.some((r) => r.id === solved.id)]).toEqual([5, false]);
  });

  it('answers 404 for a challenge there is not, and 429 from its rate limiter', async () => {
    const none = await call('GET', '/v1/leaderboard/nothing');
    expect([none.status, await fields(none)]).toEqual([404, { reason: 'unknown_challenge' }]);
    const limited = await call('GET', `/v1/leaderboard/${TEST.id}`, undefined, {
      env: { READ_LIMIT: limiter(false) },
    });
    expect([limited.status, await fields(limited)]).toEqual([429, { reason: 'rate_limited' }]);
    // a hit in the cache is limited too
    await board();
    const again = await call('GET', `/v1/leaderboard/${TEST.id}`, undefined, {
      env: { READ_LIMIT: limiter(false) },
    });
    expect(again.status).toBe(429);
  });
});

describe('what a read costs in rows of D1', () => {
  it('reads a page once for each version of its leaderboard, and counts nothing', async () => {
    await seed(spread(300));
    const meter = metered(env.DB);
    // the first ten rows: the leaderboards' versions (a row each), the rows, the board's row
    await board('', meter.db);
    expect([meter.queries, meter.read]).toEqual([3, 12]);
    // a later page reads the rows before it too, and no more
    meter.reset();
    await board('?limit=50&offset=250', meter.db);
    expect([meter.queries, meter.read]).toEqual([2, 301]);
    // again, under any spelling, and a minute later: nothing but the versions
    meter.reset();
    for (const query of ['', '?limit=10', '?limit=50&offset=250', '?offset=250&limit=50&x=1']) {
      await board(query, meter.db);
    }
    expect(meter.queries).toBe(0);
    await minutePasses();
    await board('', meter.db);
    await board('?limit=50&offset=250', meter.db);
    expect([meter.queries, meter.read]).toEqual([1, 1]);
    // a solve more is a new version: its pages are read again, once
    await seed([{ id: id(9000), moves: 50, timed: 1, ms: 1, created: 1 }]);
    await minutePasses();
    meter.reset();
    expect((await board('', meter.db)).rows[0]?.id).toBe(id(9000));
    expect((await board('', meter.db)).total).toBe(301);
    expect([meter.queries, meter.read]).toEqual([3, 12]);
  });

  it('reads some twenty rows for a rank, however long the leaderboard, and nothing the second time', async () => {
    await seed(spread(600));
    const order = await ranked();
    const meter = metered(env.DB);
    let worst = 0;
    for (const [i, at] of [0, 1, 9, 299, 598, 599].entries()) {
      meter.reset();
      const reply = await call('GET', `/v1/solves/${order[at] ?? ''}/rank`, undefined, {
        env: { DB: meter.db },
      });
      expect(await fields(reply)).toMatchObject({ rank: at + 1, total: 600 });
      // the solve's row and its standing; the first also read the versions
      expect(meter.queries, String(at)).toBe(i === 0 ? 4 : 3);
      worst = Math.max(worst, meter.read);
    }
    expect(worst).toBeLessThanOrEqual(40);
    meter.reset();
    for (const at of [0, 1, 9, 299, 598, 599]) {
      await call('GET', `/v1/solves/${order[at] ?? ''}/rank`, undefined, { env: { DB: meter.db } });
    }
    await minutePasses();
    await call('GET', `/v1/solves/${order[599] ?? ''}/rank`, undefined, { env: { DB: meter.db } });
    expect([meter.queries, meter.read]).toEqual([1, 1]);
  });

  it('reads no row for the pages and ids there are not', async () => {
    await seed(spread(60));
    await board();
    const meter = metered(env.DB);
    for (const path of [
      `/v1/leaderboard/${TEST.id}?limit=50&offset=100`,
      `/v1/leaderboard/${TEST.id}?limit=3`,
      '/v1/leaderboard/nothing',
      `/v1/solves/${id(7777)}/rank`,
      '/v1/solves/x/rank',
      `/v1/leaderboard/all?mine=${id(7777)},${id(7778)}`,
    ]) {
      await call('GET', path, undefined, { env: { DB: meter.db } });
    }
    expect(meter.read).toBe(0);
  });
});

describe('GET /v1/leaderboard/all', () => {
  const B1 = challenge('heart8-b1');
  const onB1 = { challenge: B1.id, puzzle: B1.puzzle };

  it('is no challenge', () => {
    expect(CHALLENGES.map((c) => c.id)).not.toContain('all');
  });

  it("gives every challenge's first ten rows and its total, as each leaderboard gives them", async () => {
    await seed([
      ...spread(12),
      { id: id(500), moves: 400, timed: 1, ms: 9, created: 9, name: 'Abe', ...onB1 },
      { id: id(501), moves: 1, timed: 1, ms: 1, created: 1, ...onB1, puzzle: 'heart8-v0-0000' },
    ]);
    const reply = await call('GET', '/v1/leaderboard/all');
    expect(reply.status).toBe(200);
    expect(reply.headers.get('Cache-Control')).toBe('public, max-age=60');
    const got = await reply.json<{ boards: Board[]; mine?: unknown }>();
    expect(Object.keys(got)).toEqual(['boards']);
    // in the registry's order, the test challenges with them here
    expect(got.boards.map((b) => b.challenge)).toEqual(CHALLENGES.map((c) => c.id));
    expect(got.boards.map((b) => b.challenge).slice(0, 4)).toEqual([
      'heart8-b1',
      'heart8-b2',
      'heart8-b3',
      'kuroko-dairu',
    ]);
    expect(got.boards.map((b) => [b.total, b.offset, b.limit, b.rows.length])).toEqual(
      CHALLENGES.map((c) =>
        c.id === B1.id ? [1, 0, 10, 1] : c.id === TEST.id ? [12, 0, 10, 10] : [0, 0, 10, 0],
      ),
    );
    expect(got.boards[0]?.rows[0]).toMatchObject({ rank: 1, id: id(500), name: 'Abe' });
    for (const b of got.boards) {
      const one = await call('GET', `/v1/leaderboard/${b.challenge}`);
      expect(await one.json(), b.challenge).toEqual(b);
    }
    // the test challenge only where the Worker allows it
    const live = await call('GET', '/v1/leaderboard/all', undefined, {
      env: { ALLOW_TEST_CHALLENGE: undefined },
    });
    expect((await live.json<{ boards: Board[] }>()).boards.map((b) => b.challenge)).toEqual(
      CHALLENGES.filter((c) => c.test !== true).map((c) => c.id),
    );
  });

  it("says where the visitor's solves stand, with mine", async () => {
    await seed([
      ...spread(12),
      { id: id(500), moves: 400, timed: 1, ms: 9, created: 9, ...onB1 },
      { id: id(501), moves: 300, timed: 1, ms: 9, created: 9, ...onB1 },
    ]);
    const last = (await ranked())[11] ?? '';
    const reply = await call('GET', `/v1/leaderboard/all?mine=${last},${id(500)},${id(7777)}`);
    expect(reply.status).toBe(200);
    const got = await reply.json<{ boards: Board[]; mine: unknown[] }>();
    expect(got.boards).toHaveLength(CHALLENGES.length);
    // the twelfth is not among the ten rows shown; an id of no solve is left out
    expect(got.boards.find((b) => b.challenge === TEST.id)?.rows.some((r) => r.id === last)).toBe(
      false,
    );
    expect(got.mine).toEqual([
      { id: last, challenge: TEST.id, puzzle: TEST.puzzle, rank: 12, total: 12 },
      { id: id(500), challenge: B1.id, puzzle: B1.puzzle, rank: 2, total: 2 },
    ]);
    for (const m of got.mine as { id: string }[]) {
      expect(await fields(await call('GET', `/v1/solves/${m.id}/rank`))).toEqual(m);
    }
    expect(await fields(await call('GET', `/v1/leaderboard/all?mine=${id(7777)}`))).toMatchObject({
      mine: [],
    });
    // ids only, each once, a challenge each at most, in one `mine`
    for (const mine of [
      '',
      'x',
      `${last},`,
      `${last},${last}`,
      `${last}&mine=${id(500)}`,
      // more ids than there are challenges
      Array.from({ length: CHALLENGES.length + 1 }, (_, i) => id(i + 1)).join(','),
      `${last}%20`,
    ]) {
      const bad = await call('GET', `/v1/leaderboard/all?mine=${mine}`);
      expect([bad.status, (await fields(bad)).reason], mine).toEqual([422, 'bad_request']);
    }
  });

  it('costs one request, a row a board the first time and nothing the second', async () => {
    await seed([...spread(300), { id: id(500), moves: 400, timed: 1, ms: 9, created: 9, ...onB1 }]);
    const last = (await ranked())[299] ?? '';
    const meter = metered(env.DB);
    const path = `/v1/leaderboard/all?mine=${last},${id(500)}`;
    await call('GET', path, undefined, { env: { DB: meter.db } });
    // the versions (2 rows), two boards' rows (10 + 1 and 1 + 1), two solves and their standings
    expect(meter.queries).toBe(1 + 2 * 2 + 2 * 3);
    expect(meter.read).toBeLessThanOrEqual(2 + 11 + 2 + 2 * 40);
    meter.reset();
    await call('GET', path, undefined, { env: { DB: meter.db } });
    await call('GET', '/v1/leaderboard/all', undefined, { env: { DB: meter.db } });
    expect(meter.queries).toBe(0);
  });

  it('takes GET only, and answers 429 from the rate limiter', async () => {
    const post = await call('POST', '/v1/leaderboard/all', '{}');
    expect([post.status, post.headers.get('Allow')]).toEqual([405, 'GET']);
    const limited = await call('GET', '/v1/leaderboard/all', undefined, {
      env: { READ_LIMIT: limiter(false) },
    });
    expect([limited.status, await fields(limited)]).toEqual([429, { reason: 'rate_limited' }]);
  });
});

describe('GET /v1/solves/:id/rank', () => {
  it("is each row's place on its leaderboard", async () => {
    await seed([
      ...RANKED,
      {
        id: id(20),
        moves: 1,
        timed: 1,
        ms: 1,
        created: 1,
        puzzle: 'test-nested-v0-0000000000000000',
      },
    ]);
    for (const [i, row] of RANKED.entries()) {
      if (i % 4 === 0) {
        newClient();
      }
      const reply = await call('GET', `/v1/solves/${row.id}/rank`);
      expect([reply.status, await fields(reply)], row.id).toEqual([
        200,
        { id: row.id, challenge: TEST.id, puzzle: TEST.puzzle, rank: i + 1, total: 8 },
      ]);
    }
    // a solve of an old version stands on that version's leaderboard
    expect(await fields(await call('GET', `/v1/solves/${id(20)}/rank`))).toMatchObject({
      puzzle: 'test-nested-v0-0000000000000000',
      rank: 1,
      total: 1,
    });
  });

  it('counts the solves of fewer moves across every span of the tally', async () => {
    // moves on both sides of 8, 64 and 512 and their multiples, some twice
    const moves = [1, 7, 8, 9, 15, 16, 63, 64, 65, 127, 128, 511, 512, 513, 575, 576, 999, 1000];
    await seed(
      [...moves, ...moves.filter((_, i) => i % 3 === 0)].map((m, i) => ({
        id: id(i),
        moves: m,
        timed: 1 as const,
        ms: 1000,
        created: 1,
      })),
    );
    const order = await ranked();
    expect(order).toHaveLength(24);
    for (const [i, solve] of order.entries()) {
      if (i % 10 === 0) {
        newClient();
      }
      expect(await fields(await call('GET', `/v1/solves/${solve}/rank`)), solve).toMatchObject({
        rank: i + 1,
        total: 24,
      });
    }
    // a row deleted by hand leaves the counts right
    await env.DB.prepare('DELETE FROM solves WHERE id = ?1').bind(order[5]).run();
    await minutePasses();
    newClient();
    expect(await fields(await call('GET', `/v1/solves/${order[23] ?? ''}/rank`))).toMatchObject({
      rank: 23,
      total: 23,
    });
    expect(await fields(await call('GET', `/v1/solves/${order[2] ?? ''}/rank`))).toMatchObject({
      rank: 3,
      total: 23,
    });
  });

  it('agrees with what an accepted solve was told, and with the leaderboard', async () => {
    const a = await accept({ ...recordOf(SOLVE4, {}, 200), token: await startToken() });
    const b = await accept(recordOf(SOLVE3));
    // as short as b, timed and faster, but later: behind it
    const c = await accept({ ...recordOf(SOLVE3B, {}, 400), token: await startToken() });
    expect([a.rank, b.rank, c.rank]).toEqual([1, 1, 2]);
    expect((await board()).rows.map((r) => r.id)).toEqual([b.id, c.id, a.id]);
    for (const [solve, rank] of [
      [b, 1],
      [c, 2],
      [a, 3],
    ] as const) {
      expect(await fields(await call('GET', `/v1/solves/${solve.id}/rank`))).toMatchObject({
        rank,
        total: 3,
      });
    }
  });

  it('answers 404 for an id there is not, or that is none', async () => {
    for (const bad of [
      id(99),
      'x',
      'DROP TABLE solves',
      `${id(1)}0`,
      id(1).toUpperCase().replace('0', 'O'),
    ]) {
      const reply = await call('GET', `/v1/solves/${encodeURIComponent(bad)}/rank`);
      expect([reply.status, await fields(reply)], bad).toEqual([404, { reason: 'not_found' }]);
    }
  });
});

describe('GET /v1/solves/:id', () => {
  it('gives the stored record with what the server added and the name as it is now', async () => {
    const token = await startToken();
    const solved = await accept({ ...recordOf(SOLVE3), token });
    const reply = await call('GET', `/v1/solves/${solved.id}`);
    expect(reply.status).toBe(200);
    expect(reply.headers.get('Content-Type')).toBe('application/json; charset=utf-8');
    expect(reply.headers.get('Cache-Control')).toBe('public, max-age=60');
    const text = await reply.text();
    expect(text).not.toContain(token);
    const got = JSON.parse(text) as Record<string, unknown>;
    expect(got).toEqual({
      ...recordOf(SOLVE3),
      id: solved.id,
      moves: 3,
      durationMs: 2000,
      timed: true,
      created: expect.any(Number) as number,
      name: '',
    });
    // without what the server added it is the record again, as the page's own reader takes it
    const added = new Set(['id', 'moves', 'durationMs', 'timed', 'created', 'name']);
    const record = Object.fromEntries(Object.entries(got).filter(([k]) => !added.has(k)));
    expect(parseRecord(record)).toEqual(recordOf(SOLVE3));
  });

  it('shows a name once set, and none for a hidden solve', async () => {
    const solved = await accept(recordOf(SOLVE3));
    const named = await call('PATCH', `/v1/solves/${solved.id}`, {
      name: "  O'Neil   Jr _x ",
      editToken: solved.editToken,
    });
    expect(named.status).toBe(200);
    expect((await fields(await call('GET', `/v1/solves/${solved.id}`))).name).toBe("O'Neil Jr _x");
    await env.DB.prepare('UPDATE solves SET hidden = 1 WHERE id = ?1').bind(solved.id).run();
    // within the minute the reply is the cache's; then the name is gone
    await caches.default.delete(new Request(`https://api.test/v1/solves/${solved.id}`));
    const hidden = await fields(await call('GET', `/v1/solves/${solved.id}`));
    expect(hidden.name).toBe('');
    expect(hidden.log).toEqual(SOLVE3);
  });

  it('answers 404 for an id there is not, one that is none, and a row whose object is gone', async () => {
    for (const bad of [id(99), 'x', '..', `${id(1)}.json`]) {
      const reply = await call('GET', `/v1/solves/${encodeURIComponent(bad)}`);
      expect([reply.status, await fields(reply)], bad).toEqual([404, { reason: 'not_found' }]);
    }
    await seed(RANKED.slice(0, 1));
    expect((await call('GET', `/v1/solves/${id(9)}`)).status).toBe(404);
  });
});
