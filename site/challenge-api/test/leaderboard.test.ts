// SPDX-License-Identifier: GPL-3.0-or-later
//
// The reads (src/leaderboard.ts): a leaderboard's order with every tie
// broken (moves, a timed solve first, the time, the date, the id), hidden
// rows, pages, a solve's rank, the stored record, and the minute each
// reply is kept in the cache.

import { env } from 'cloudflare:workers';
import { describe, expect, it } from 'vitest';

import { parseRecord } from '../../../web/src/challenge/solve-format.ts';

import type { LeaderboardRow } from '../src/leaderboard.ts';

import { accept, call, fields, limiter, newClient, startToken } from './call.ts';
import { recordOf, SOLVE3, SOLVE3B, SOLVE4, TEST } from './records.ts';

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

async function board(query = ''): Promise<Board> {
  const reply = await call('GET', `/v1/leaderboard/${TEST.id}${query}`);
  expect(reply.status).toBe(200);
  return reply.json<Board>();
}

// in rank order: each differs from the one before in the first thing that breaks their tie
const RANKED: Seed[] = [
  { id: id(9), moves: 3, timed: 1, ms: 5000, created: 900, name: 'Ada' },
  { id: id(8), moves: 3, timed: 1, ms: 6000, created: 100 }, // slower
  { id: id(2), moves: 3, timed: 1, ms: 6000, created: 200, name: 'Hidden', hidden: 1 }, // later
  { id: id(3), moves: 3, timed: 1, ms: 6000, created: 200 }, // the same instant: by id
  { id: id(1), moves: 3, timed: 0, ms: 10, created: 50, name: 'Untimed' }, // untimed, however fast
  { id: id(7), moves: 3, timed: 0, ms: 20, created: 10 },
  { id: id(4), moves: 4, timed: 1, ms: 1, created: 1, name: 'Longer' }, // more moves, however fast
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

  it('orders by moves, timed before untimed, time, date, then id; a hidden row keeps its place without its name', async () => {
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
    expect(got.rows.map((r) => r.name)).toEqual(['Ada', '', '', '', 'Untimed', '', 'Longer', '']);
    expect(got.rows[0]).toEqual({
      rank: 1,
      id: id(9),
      name: 'Ada',
      moves: 3,
      durationMs: 5000,
      timed: true,
      created: 900,
    });
    expect(got.rows[4]).toMatchObject({ timed: false, durationMs: 10 });
    // nothing says which row is hidden
    expect(JSON.stringify(got)).not.toContain('idden');
  });

  it('gives pages: limit and offset, held to their bounds', async () => {
    await seed(RANKED);
    const page = await board('?limit=3&offset=2');
    expect(page).toMatchObject({ total: 8, limit: 3, offset: 2 });
    expect(page.rows.map((r) => [r.rank, r.id])).toEqual([
      [3, id(2)],
      [4, id(3)],
      [5, id(1)],
    ]);
    expect((await board('?offset=8')).rows).toEqual([]);
    expect(await board('?limit=0')).toMatchObject({ limit: 1 });
    expect(await board('?limit=5000')).toMatchObject({ limit: 50 });
    expect(await board('?offset=99999999')).toMatchObject({ offset: 100_000, rows: [] });
    // what is no number is the default
    for (const query of [
      '?limit=abc',
      '?limit=-1',
      '?limit=1e3',
      '?limit=',
      '?offset=x&limit=10',
    ]) {
      expect(await board(query), query).toMatchObject({ limit: 10, offset: 0 });
    }
  });

  it('is kept for a minute, whatever else the query says; an accepted solve or a new name drops it', async () => {
    await seed(RANKED.slice(0, 2));
    const first = await call('GET', `/v1/leaderboard/${TEST.id}`);
    expect(first.headers.get('Cache-Control')).toBe('public, max-age=60');
    expect((await first.json<Board>()).total).toBe(2);
    // a row behind the cache's back is not seen yet, under any spelling of the same page
    await seed(RANKED.slice(2, 3));
    for (const query of ['', '?limit=10', '?offset=0&limit=10&x=1', '?limit=10&cachebust=2']) {
      expect((await board(query)).total, query).toBe(2);
    }
    // another page is another entry
    expect((await board('?limit=11')).total).toBe(3);
    // a solve accepted here drops the first pages
    const solved = await accept(recordOf(SOLVE3));
    expect((await board()).total).toBe(4);
    await seed(RANKED.slice(3, 4));
    expect((await board()).total).toBe(4);
    const named = await call('PATCH', `/v1/solves/${solved.id}`, {
      name: 'Grace',
      editToken: solved.editToken,
    });
    expect(named.status).toBe(200);
    const fresh = await board();
    expect(fresh.total).toBe(5);
    expect(fresh.rows.find((r) => r.id === solved.id)?.name).toBe('Grace');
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

  it('agrees with what an accepted solve was told, and with the leaderboard', async () => {
    const a = await accept({ ...recordOf(SOLVE4, {}, 200), token: await startToken() });
    const b = await accept(recordOf(SOLVE3));
    const c = await accept({ ...recordOf(SOLVE3B, {}, 400), token: await startToken() });
    expect([a.rank, b.rank, c.rank]).toEqual([1, 1, 1]);
    expect((await board()).rows.map((r) => r.id)).toEqual([c.id, b.id, a.id]);
    for (const [solve, rank] of [
      [c, 1],
      [b, 2],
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
