// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge page's calls to the API (src/challenge/api.ts) over a fake
// fetch: what each answer comes to (accepted, refused for good, or out of
// reach and worth trying again), bodies sent as text with no cookies, the
// time limit, the start token's tries within its window, and a refused
// start token answered by sending the record again without it; the reads
// (every leaderboard at once with the player's ranks, a leaderboard's
// page, a rank, a record) with no body, through the
// browser's cache unless a fresh answer is asked for; and which API a page
// calls: the staging one only on the site's preview copies (stage 10).

import { describe, expect, it } from 'vitest';

import {
  apiOriginFor,
  challengeApi,
  fetchStartToken,
  newResendKey,
  sendSolve,
  START_WINDOW_MS,
  untimed,
} from '../../../src/challenge/api.ts';
import type { ChallengeApi, Fetch, Reply } from '../../../src/challenge/api.ts';
import { challengeById } from '../../../src/challenge/challenges.ts';
import type { Challenge } from '../../../src/challenge/challenges.ts';
import { RESEND_KEY, SOLVE_FORMAT, SOLVE_VERSION } from '../../../src/challenge/solve-format.ts';
import type { SolveRecord } from '../../../src/challenge/solve-format.ts';

const BASE = 'http://api.test';

function testChallenge(): Challenge {
  const c = challengeById('test-nested', true);
  if (c === undefined) {
    throw new Error('no test challenge');
  }
  return c;
}

const RECORD: SolveRecord = {
  format: SOLVE_FORMAT,
  version: SOLVE_VERSION,
  challenge: 'test-nested',
  puzzle: 'test-nested-v1-bcb1e0189c0f10a8',
  app: '2.2.0+abc',
  log: [
    [1, 0, 6],
    [2, -1, 1],
    [0, -6, 0],
  ],
  t: [0, 400, 900],
  token: 'start-token',
};

const ACCEPTED = {
  id: '01JTESTID00000000000000000',
  moves: 3,
  durationMs: 900,
  timed: true,
  rank: 2,
  total: 7,
  editToken: 'edit',
};

/** A fetch answering each call in turn, and the calls it got. */
function fakeFetch(...answers: (Response | Error)[]): {
  fetch: Fetch;
  calls: { url: string; init: RequestInit }[];
} {
  const calls: { url: string; init: RequestInit }[] = [];
  return {
    calls,
    fetch: (url, init) => {
      calls.push({ url, init });
      const a = answers.shift() ?? new Error('no answer left');
      return a instanceof Error ? Promise.reject(a) : Promise.resolve(a);
    },
  };
}

const json = (status: number, body: unknown): Response =>
  new Response(JSON.stringify(body), { status, headers: { 'Content-Type': 'application/json' } });

describe('apiOriginFor', () => {
  const API = 'https://api.shapelogic.xyz';
  const STAGING = 'https://api-staging.shapelogic.xyz';
  it("calls staging from the site's preview copies, and the site's API everywhere else", () => {
    for (const host of [
      'a1b2c3d4-shapelogic.someone.workers.dev',
      'feature-x-shapelogic.someone.workers.dev',
    ]) {
      expect(apiOriginFor(host, API, STAGING), host).toBe(STAGING);
    }
    for (const host of [
      'shapelogic.xyz',
      'www.shapelogic.xyz',
      'localhost',
      'workers.dev.example',
    ]) {
      expect(apiOriginFor(host, API, STAGING), host).toBe(API);
    }
  });

  it('keeps the one API of a build without a staging one (a test build)', () => {
    expect(apiOriginFor('x-shapelogic.someone.workers.dev', 'http://localhost:8787', '')).toBe(
      'http://localhost:8787',
    );
  });
});

describe('challengeApi', () => {
  it('posts a solve as text, without cookies, and reads an accepted one', async () => {
    const f = fakeFetch(json(201, ACCEPTED));
    const reply = await challengeApi(BASE, f.fetch).submit(RECORD);
    expect(reply).toEqual({ kind: 'ok', status: 201, body: ACCEPTED });
    const [call] = f.calls;
    expect(call?.url).toBe(`${BASE}/v1/solves`);
    expect(call?.init.method).toBe('POST');
    expect(call?.init.credentials).toBe('omit');
    expect(call?.init.headers).toBeUndefined();
    expect(typeof call?.init.body).toBe('string');
    expect(JSON.parse(call?.init.body as string)).toEqual(RECORD);
  });

  it('asks for a start token of the challenge and its puzzle version', async () => {
    const f = fakeFetch(json(200, { token: 'tok' }));
    const c = testChallenge();
    await challengeApi(BASE, f.fetch).start(c);
    expect(f.calls[0]?.url).toBe(`${BASE}/v1/start`);
    expect(JSON.parse(f.calls[0]?.init.body as string)).toEqual({
      challenge: c.id,
      puzzle: c.puzzle,
    });
  });

  it('sends a name with its edit token to the solve', async () => {
    const f = fakeFetch(json(200, { id: 'a/b', name: 'Ann' }));
    await challengeApi(BASE, f.fetch).rename('a/b', 'Ann', 'edit');
    expect(f.calls[0]?.url).toBe(`${BASE}/v1/solves/a%2Fb`);
    expect(f.calls[0]?.init.method).toBe('PATCH');
    expect(JSON.parse(f.calls[0]?.init.body as string)).toEqual({ name: 'Ann', editToken: 'edit' });
  });

  it('reads leaderboards, ranks and records with no body, through the cache unless fresh', async () => {
    const f = fakeFetch(
      json(200, { rows: [] }),
      json(200, { rows: [] }),
      json(200, { boards: [] }),
      json(200, { boards: [] }),
      json(200, { rank: 1 }),
      json(200, { rank: 1 }),
      json(404, { reason: 'not_found' }),
    );
    const api = challengeApi(BASE, f.fetch);
    expect(await api.leaderboard('heart8-b1', 50, 100)).toEqual({
      kind: 'ok',
      status: 200,
      body: { rows: [] },
    });
    await api.leaderboard('a b', 10, 0, true);
    await api.leaderboards([]);
    await api.leaderboards(['ID1', 'ID2'], true);
    await api.rank('ID1');
    await api.rank('ID1', true);
    expect(await api.solve('x/y')).toMatchObject({ kind: 'refused', reason: 'not_found' });
    expect(f.calls.map((c) => [c.url.slice(BASE.length), c.init.method, c.init.cache])).toEqual([
      ['/v1/leaderboard/heart8-b1?limit=50&offset=100', 'GET', 'default'],
      ['/v1/leaderboard/a%20b?limit=10&offset=0', 'GET', 'reload'],
      ['/v1/leaderboard/all', 'GET', 'default'],
      ['/v1/leaderboard/all?mine=ID1,ID2', 'GET', 'reload'],
      ['/v1/solves/ID1/rank', 'GET', 'default'],
      ['/v1/solves/ID1/rank', 'GET', 'reload'],
      ['/v1/solves/x%2Fy', 'GET', 'default'],
    ]);
    expect(f.calls.every((c) => c.init.body === null && c.init.credentials === 'omit')).toBe(true);
  });

  it('takes a 4xx for a refusal, and 429, 5xx, no answer and no JSON for out of reach', async () => {
    const api = (r: Response | Error): Promise<Reply> =>
      challengeApi(BASE, fakeFetch(r).fetch).submit(RECORD);
    expect(await api(json(422, { reason: 'illegal_move', at: 2 }))).toEqual({
      kind: 'refused',
      status: 422,
      reason: 'illegal_move',
      body: { reason: 'illegal_move', at: 2 },
    });
    expect(await api(new Response('nope', { status: 413 }))).toMatchObject({
      kind: 'refused',
      reason: 'unknown',
    });
    expect(await api(json(429, { reason: 'rate_limited' }))).toEqual({
      kind: 'unreachable',
      status: 429,
    });
    expect(await api(json(503, { reason: 'not_configured' }))).toEqual({
      kind: 'unreachable',
      status: 503,
    });
    expect(await api(new TypeError('Failed to fetch'))).toEqual({ kind: 'unreachable', status: 0 });
  });

  it('gives up on a call past its time limit', async () => {
    const hanging: Fetch = (_url, init) =>
      new Promise((_resolve, reject) => {
        init.signal?.addEventListener('abort', () => {
          reject(new DOMException('aborted', 'AbortError'));
        });
      });
    const reply = await challengeApi(BASE, hanging).start(testChallenge(), 20);
    expect(reply).toEqual({ kind: 'unreachable', status: 0 });
  });
});

/** An API whose calls answer in turn (a test's), and what it was sent. */
function scripted(...replies: Reply[]): { api: ChallengeApi; sent: SolveRecord[] } {
  const sent: SolveRecord[] = [];
  const next = (): Promise<Reply> =>
    Promise.resolve(replies.shift() ?? { kind: 'unreachable', status: 0 });
  return {
    sent,
    api: {
      start: next,
      submit: (record) => {
        sent.push(record);
        return next();
      },
      rename: next,
      leaderboard: next,
      leaderboards: next,
      rank: next,
      solve: next,
    },
  };
}

const refused = (reason: string, body: Record<string, unknown> = {}): Reply => ({
  kind: 'refused',
  status: 422,
  reason,
  body: { reason, ...body },
});

describe('fetchStartToken', () => {
  it('tries again after a failure, within the window after the first move', async () => {
    let now = 1000;
    const waits: number[] = [];
    const { api } = scripted(
      { kind: 'unreachable', status: 0 },
      { kind: 'unreachable', status: 503 },
      { kind: 'ok', status: 200, body: { token: 'tok' } },
    );
    const token = await fetchStartToken(
      api,
      testChallenge(),
      1000,
      () => now,
      (ms) => {
        waits.push(ms);
        now += ms;
        return Promise.resolve();
      },
    );
    expect(token).toBe('tok');
    expect(waits).toEqual([500, 1000]);
  });

  it('stops at the end of the window, and at a refusal', async () => {
    // every try failing: tries at 0, 500, 1500 and 3500 ms, all inside the window
    let now = 0;
    const waits: number[] = [];
    const wait = (ms: number): Promise<void> => {
      waits.push(ms);
      now += ms;
      return Promise.resolve();
    };
    const all = scripted();
    expect(await fetchStartToken(all.api, testChallenge(), 0, () => now, wait)).toBeNull();
    expect(waits).toEqual([500, 1000, 2000]);
    // begun 3 s after the first move: one try more after 500 ms, none after a wait past the window
    now = 3000;
    waits.length = 0;
    let tries = 0;
    const counted: ChallengeApi = {
      ...all.api,
      start: () => {
        tries++;
        return Promise.resolve({ kind: 'unreachable', status: 0 });
      },
    };
    expect(await fetchStartToken(counted, testChallenge(), 0, () => now, wait)).toBeNull();
    expect(waits).toEqual([500]);
    expect(tries).toBe(2);
    expect(now).toBeLessThan(START_WINDOW_MS);
    const late = await fetchStartToken(scripted().api, testChallenge(), 0, () => START_WINDOW_MS);
    expect(late).toBeNull();
    const no = scripted(refused('unknown_challenge'), { kind: 'ok', status: 200, body: {} });
    expect(await fetchStartToken(no.api, testChallenge(), Date.now())).toBeNull();
  });
});

describe('sendSolve', () => {
  it('gives an accepted solve with its rank and edit token', async () => {
    const { api } = scripted({ kind: 'ok', status: 201, body: ACCEPTED });
    expect(await sendSolve(api, RECORD)).toEqual({ kind: 'recorded', solve: ACCEPTED });
  });

  it('sends the record again without its token when the token is refused', async () => {
    for (const reason of ['bad_token', 'token_time', 'token_used']) {
      const { api, sent } = scripted(refused(reason), {
        kind: 'ok',
        status: 201,
        body: { ...ACCEPTED, timed: false },
      });
      const result = await sendSolve(api, RECORD);
      expect(result).toMatchObject({ kind: 'recorded', solve: { timed: false } });
      expect(sent.map((r) => r.token)).toEqual(['start-token', undefined]);
      expect(sent[1]).toEqual(untimed(RECORD));
    }
  });

  it('keeps the resend key when it sends the record again untimed', async () => {
    const keyed: SolveRecord = { ...RECORD, resendKey: 'k'.repeat(22) };
    const { api, sent } = scripted(refused('token_used'), { kind: 'unreachable', status: 0 });
    const result = await sendSolve(api, keyed);
    expect(sent.map((r) => [r.token, r.resendKey])).toEqual([
      ['start-token', 'k'.repeat(22)],
      [undefined, 'k'.repeat(22)],
    ]);
    expect(result).toEqual({
      kind: 'unreachable',
      status: 0,
      record: { ...untimed(RECORD), resendKey: 'k'.repeat(22) },
    });
    expect(untimed(RECORD)).not.toHaveProperty('resendKey');
  });

  it('makes resend keys of 16 random bytes that the record format takes', () => {
    const keys = new Set(Array.from({ length: 50 }, () => newResendKey()));
    expect(keys.size).toBe(50);
    for (const key of keys) {
      expect(key).toMatch(RESEND_KEY);
      expect(key).toHaveLength(22);
    }
    expect(newResendKey((b) => b.fill(255))).toBe('_____________________w');
    expect(newResendKey((b) => b.fill(0xfb))).toBe('-_v7-_v7-_v7-_v7-_v7-w');
  });

  it('keeps the record without its token when the second try finds no one', async () => {
    const { api } = scripted(refused('token_used'), { kind: 'unreachable', status: 0 });
    const result = await sendSolve(api, RECORD);
    expect(result).toEqual({ kind: 'unreachable', status: 0, record: untimed(RECORD) });
  });

  it('gives a refusal for good, with the listed solve of a duplicate', async () => {
    const dup = scripted(refused('duplicate', { id: 'X' }));
    expect(await sendSolve(dup.api, RECORD)).toEqual({
      kind: 'refused',
      reason: 'duplicate',
      id: 'X',
    });
    const bad = scripted(refused('illegal_move', { at: 1 }));
    expect(await sendSolve(bad.api, RECORD)).toEqual({ kind: 'refused', reason: 'illegal_move' });
    expect(bad.sent).toHaveLength(1);
  });

  it('keeps the record as it was when no one answers, or the answer is no solve', async () => {
    const off = scripted({ kind: 'unreachable', status: 429 });
    expect(await sendSolve(off.api, RECORD)).toEqual({
      kind: 'unreachable',
      status: 429,
      record: RECORD,
    });
    const odd = scripted({ kind: 'ok', status: 200, body: { id: 'X' } });
    expect(await sendSolve(odd.api, RECORD)).toMatchObject({ kind: 'unreachable', record: RECORD });
  });
});
