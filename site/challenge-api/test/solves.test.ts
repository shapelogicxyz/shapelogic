// SPDX-License-Identifier: GPL-3.0-or-later
//
// POST /v1/start and POST /v1/solves (src/solves.ts), in workerd with a
// local D1 database and R2 bucket: a solve of the test challenge verified
// and stored (the row, the object, the rank); every refusal with what it
// leaves behind (a refused record kept under rejected/ only when the page
// and the Worker must have disagreed; nothing for a path over the record
// limit); the limits on a body before it is parsed; the start token (used
// once, the time it allows, the same solve sent twice); the day's cap.

import { env } from 'cloudflare:workers';
import { describe, expect, it } from 'vitest';

import { MAX_BODY_BYTES, MAX_LOG } from '../../../web/src/challenge/solve-format.ts';
import type { Action } from '../../../web/src/challenge/solve-format.ts';

import { recordKey } from '../src/leaderboard.ts';
import { startToken as signStart } from '../src/tokens.ts';

import { accept, API, call, fields, limiter, newClient, SECRET, startToken } from './call.ts';
import { recordOf, SOLVE3, SOLVE3B, SOLVE3C, SOLVE4, SOLVE5, SOLVE6, TEST } from './records.ts';

const rows = async (table: 'solves' | 'rejected'): Promise<Record<string, unknown>[]> =>
  (await env.DB.prepare(`SELECT * FROM ${table} ORDER BY id`).all()).results;

const objects = async (): Promise<string[]> => (await env.RECORDS.list()).objects.map((o) => o.key);

// nothing was written anywhere
async function expectNothingStored(): Promise<void> {
  expect(await rows('solves')).toEqual([]);
  expect(await rows('rejected')).toEqual([]);
  expect(await objects()).toEqual([]);
}

describe('POST /v1/start', () => {
  it('gives a token for a challenge and its puzzle version', async () => {
    const reply = await call('POST', '/v1/start', { challenge: TEST.id, puzzle: TEST.puzzle });
    expect(reply.status).toBe(200);
    const { token } = await reply.json<{ token: string }>();
    expect(token).toMatch(new RegExp(`^s1\\.${TEST.id}\\.${TEST.puzzle}\\.[0-9]+\\.`));
    expect(reply.headers.get('Cache-Control')).toBe('no-store');
  });

  it('refuses another version, an unknown challenge and a body that is not the two fields', async () => {
    const cases: [unknown, number, string][] = [
      [{ challenge: TEST.id, puzzle: 'test-nested-v0-0000000000000000' }, 422, 'unknown_puzzle'],
      [{ challenge: 'nothing', puzzle: TEST.puzzle }, 422, 'unknown_challenge'],
      [{ challenge: TEST.id }, 422, 'bad_request'],
      [{ challenge: TEST.id, puzzle: TEST.puzzle, more: '1' }, 422, 'bad_request'],
      [{ challenge: 1, puzzle: TEST.puzzle }, 422, 'bad_request'],
      ['[]', 422, 'bad_request'],
      ['{', 422, 'bad_request'],
      ['x'.repeat(3000), 413, 'too_large'],
    ];
    for (const [body, status, reason] of cases) {
      const reply = await call('POST', '/v1/start', body);
      expect([reply.status, (await fields(reply)).reason], JSON.stringify(body)).toEqual([
        status,
        reason,
      ]);
    }
  });

  it('knows the test challenge only when the Worker allows it', async () => {
    const off = { env: { ALLOW_TEST_CHALLENGE: undefined } };
    const reply = await call('POST', '/v1/start', { challenge: TEST.id, puzzle: TEST.puzzle }, off);
    expect([reply.status, (await fields(reply)).reason]).toEqual([422, 'unknown_challenge']);
    const solve = await call('POST', '/v1/solves', recordOf(SOLVE3), off);
    expect([solve.status, (await fields(solve)).reason]).toEqual([422, 'unknown_challenge']);
    const board = await call('GET', `/v1/leaderboard/${TEST.id}`, undefined, off);
    expect(board.status).toBe(404);
    await expectNothingStored();
  });

  it('answers 503 without a secret fit to sign with, as do the other writes', async () => {
    for (const TOKEN_SECRET of [undefined, 'short']) {
      const off = { env: { TOKEN_SECRET } };
      for (const [method, path] of [
        ['POST', '/v1/start'],
        ['POST', '/v1/solves'],
        ['PATCH', '/v1/solves/01jdk2g8w0abcdefghjkmnpqrs'],
      ] as const) {
        const reply = await call(method, path, {}, off);
        expect([reply.status, (await fields(reply)).reason]).toEqual([503, 'not_configured']);
      }
    }
  });
});

describe('POST /v1/solves: an accepted solve', () => {
  it('stores a row and an object and answers with the rank and an edit token', async () => {
    const before = Date.now();
    const token = await startToken();
    const reply = await call('POST', '/v1/solves', { ...recordOf(SOLVE3), token });
    expect(reply.status).toBe(201);
    const got = await fields(reply);
    expect(got).toEqual({
      id: expect.stringMatching(/^[0-9a-hjkmnp-tv-z]{26}$/) as string,
      moves: 3,
      durationMs: 2000,
      timed: true,
      rank: 1,
      total: 1,
      editToken: expect.stringMatching(/^e1\.[0-9]+\./) as string,
    });
    const id = got.id as string;

    const [row] = await rows('solves');
    expect(row).toMatchObject({
      id,
      challenge: TEST.id,
      puzzle: TEST.puzzle,
      moves: 3,
      actions: 3,
      duration_ms: 2000,
      timed: 1,
      name: '',
      hidden: 0,
      app: '2.2.0+0123abcd',
      format: 1,
    });
    expect(row?.path_hash).toMatch(/^[0-9a-f]{64}$/);
    expect(row?.nonce).toBe(token.split('.')[4]);
    expect(row?.created).toBeGreaterThanOrEqual(before);

    // the object: the record as sent and what the server added; never the token
    const key = recordKey(TEST.id, TEST.puzzle, id);
    expect(await objects()).toEqual([key]);
    const object = await env.RECORDS.get(key);
    expect(object?.httpMetadata).toEqual({ contentType: 'application/json' });
    const stored = await object?.json<Record<string, unknown>>();
    expect(stored).toEqual({
      ...recordOf(SOLVE3),
      id,
      moves: 3,
      durationMs: 2000,
      timed: true,
      created: row?.created,
    });
    expect(JSON.stringify(stored)).not.toContain(token);
    expect(await rows('rejected')).toEqual([]);
  });

  it('is untimed without a token; among solves of the same length the earlier ranks first, timed or not', async () => {
    const untimed = await accept(recordOf(SOLVE3, {}, 2000));
    expect(untimed).toMatchObject({ moves: 3, timed: false, rank: 1, total: 1 });
    expect((await rows('solves'))[0]).toMatchObject({ timed: 0, nonce: null });
    // later: second, though it is timed and four times as fast
    const timed = await accept({ ...recordOf(SOLVE3B, {}, 500), token: await startToken() });
    expect(timed).toMatchObject({ moves: 3, timed: true, durationMs: 1000, rank: 2, total: 2 });
    // a longer solve: last, whatever its time
    const longer = await accept({ ...recordOf(SOLVE4, {}, 200), token: await startToken() });
    expect(longer).toMatchObject({ moves: 4, rank: 3, total: 3 });
    // a shorter one: first, however late
    const shorter = await accept(recordOf(SOLVE3C));
    expect(shorter).toMatchObject({ moves: 3, rank: 3, total: 4 });
  });

  it('counts the path, not the log: Undo, a merge and a Restart', async () => {
    const log: Action[] = [
      [3, 0, 1],
      'u',
      [2, -1, 0],
      '0',
      [1, 0, 3],
      [1, 0, 3],
      ...SOLVE3.slice(1),
    ];
    const got = await accept(recordOf(log, {}, 500));
    expect(got).toMatchObject({ moves: 3, durationMs: 3500 });
    expect((await rows('solves'))[0]).toMatchObject({ moves: 3, actions: 8 });
  });

  it('takes a solve of the record limit, and a time as long as the token is old', async () => {
    expect((await accept(recordOf(SOLVE5))).moves).toBe(TEST.recordLimit);
    // begun an hour ago, solved in fifty minutes
    const token = await signStart(SECRET, TEST.id, TEST.puzzle, Date.now() - 3_600_000);
    const t = SOLVE3.map((_, i) => i * 1_500_000);
    expect(await accept({ ...recordOf(SOLVE3, { t }), token })).toMatchObject({
      timed: true,
      durationMs: 3_000_000,
    });
  });
});

describe('POST /v1/solves: a refused record', () => {
  it('refuses an illegal move with its place and keeps the record under rejected/', async () => {
    // the cup's piece through the cup's wall
    const log: Action[] = [
      [1, 0, 6],
      [2, -3, 1],
      [0, -6, 0],
    ];
    const token = await startToken();
    const reply = await call('POST', '/v1/solves', { ...recordOf(log), token });
    expect(reply.status).toBe(422);
    const got = await fields(reply);
    expect(got).toMatchObject({ reason: 'illegal_move', at: 1 });
    expect(typeof got.detail).toBe('string');
    expect(await rows('solves')).toEqual([]);

    const [kept] = await rows('rejected');
    expect(kept).toMatchObject({
      challenge: TEST.id,
      puzzle: TEST.puzzle,
      reason: 'illegal_move',
      at: 1,
      detail: got.detail,
      app: '2.2.0+0123abcd',
      actions: 3,
    });
    const day = new Date().toISOString().slice(0, 10);
    expect(kept?.day).toBe(day);
    const key = `rejected/${day}/${String(kept?.id)}.json`;
    expect(await objects()).toEqual([key]);
    const body = await (await env.RECORDS.get(key))?.text();
    expect(JSON.parse(body ?? '')).toEqual({
      id: kept?.id,
      created: kept?.created,
      reason: 'illegal_move',
      at: 1,
      detail: got.detail,
      record: recordOf(log),
    });
    // the start token is not kept
    expect(body).not.toContain(token);
  });

  it('refuses a path over the record limit as over_limit and stores nothing', async () => {
    const reply = await call('POST', '/v1/solves', recordOf(SOLVE6));
    expect(reply.status).toBe(422);
    expect(await fields(reply)).toEqual({ reason: 'over_limit', detail: '6 moves' });
    await expectNothingStored();
    // the same game undone back within the limit is recorded
    const back: Action[] = [...SOLVE6, 'u', 'u', 'u', 'u', 'u', 'u', ...SOLVE3];
    expect((await accept(recordOf(back, {}, 300))).moves).toBe(3);
  });

  it('never keeps a record whose path is over the record limit, whatever else is wrong with it', async () => {
    // six counted moves with a limit of five, and besides: times that go back, a first time
    // that is not 0, a move too fast, a piece named twice, a piece there is not, a move no
    // piece can make
    const t = [0, 1000, 2000, 3000, 4000, 5000];
    const cases: Partial<ReturnType<typeof recordOf>>[] = [
      { t: [0, 1000, 2000, 1500, 4000, 5000] },
      { t: [7, 1000, 2000, 3000, 4000, 5000] },
      { t: [0, 1000, 2000, 2001, 4000, 5000] },
      { log: [...SOLVE6.slice(0, 5), [0, 0, -6, 0]], t },
      { log: [...SOLVE6.slice(0, 5), [9, -6, 0]], t },
      { log: [...SOLVE6.slice(0, 5), [0, -60, 0]], t },
    ];
    for (const more of cases) {
      const reply = await call('POST', '/v1/solves', recordOf(SOLVE6, more));
      expect([reply.status, await fields(reply)], JSON.stringify(more)).toEqual([
        422,
        { reason: 'over_limit', detail: '6 moves' },
      ]);
    }
    await expectNothingStored();
  });

  it('refuses a game that ends off the goal, and keeps it', async () => {
    const reply = await call('POST', '/v1/solves', recordOf(SOLVE3.slice(0, 2)));
    expect([reply.status, await fields(reply)]).toEqual([422, { reason: 'not_solved' }]);
    expect(await rows('solves')).toEqual([]);
    expect((await rows('rejected')).map((r) => r.reason)).toEqual(['not_solved']);
  });

  it('refuses a move too soon after the action before it, bad times and a bad log, and keeps them', async () => {
    const cases: [Partial<ReturnType<typeof recordOf>>, Record<string, unknown>][] = [
      [{ t: [0, 99, 1000] }, { reason: 'too_fast', at: 1 }],
      [{ t: [0, 2000, 1000] }, { reason: 'bad_times', at: 2 }],
      [{ t: [5, 1000, 2000] }, { reason: 'bad_times', at: 0 }],
      [
        {
          log: [
            [1, 0, 6],
            [2, 2, -1, 1],
            [0, -6, 0],
          ],
        },
        { reason: 'bad_log', at: 1 },
      ],
      [
        {
          log: [
            [1, 0, 6],
            [9, -1, 1],
            [0, -6, 0],
          ],
        },
        { reason: 'bad_log', at: 1 },
      ],
    ];
    for (const [more, refusal] of cases) {
      const reply = await call('POST', '/v1/solves', recordOf(SOLVE3, more));
      expect([reply.status, await fields(reply)]).toMatchObject([422, refusal]);
    }
    expect(await rows('solves')).toEqual([]);
    expect((await rows('rejected')).map((r) => r.reason).sort()).toEqual([
      'bad_log',
      'bad_log',
      'bad_times',
      'bad_times',
      'too_fast',
    ]);
  });

  it('refuses another puzzle version, an unknown challenge and a record of no form, keeping nothing', async () => {
    const cases: [unknown, Record<string, unknown>][] = [
      [
        recordOf(SOLVE3, { puzzle: 'test-nested-v0-0000000000000000' }),
        { reason: 'unknown_puzzle' },
      ],
      [recordOf(SOLVE3, { challenge: 'nothing' }), { reason: 'unknown_challenge' }],
      // a challenge that is: another's puzzle version
      [recordOf(SOLVE3, { challenge: 'heart8-b1' }), { reason: 'unknown_puzzle' }],
      ['{', { reason: 'bad_record', detail: 'not JSON' }],
      ['[]', { reason: 'bad_record' }],
      [
        { ...recordOf(SOLVE3), name: 'me' },
        { reason: 'bad_record', detail: 'unknown field name' },
      ],
      [
        { ...recordOf(SOLVE3), version: 2 },
        { reason: 'bad_record', detail: 'version' },
      ],
      [recordOf([[1, 0, 6.5]]), { reason: 'bad_record' }],
      [recordOf([[1, 0, 1e9]]), { reason: 'bad_record' }],
      [recordOf([[[[1]], 0, 6]] as unknown as Action[]), { reason: 'bad_record' }],
      [recordOf(SOLVE3, { t: [0, 1000] }), { reason: 'bad_record' }],
      [`{"a":${'['.repeat(20_000)}${']'.repeat(20_000)}}`, { reason: 'bad_record' }],
    ];
    for (const [i, [body, refusal]] of cases.entries()) {
      if (i % 8 === 0) {
        // more requests than one address may send in a minute
        newClient();
      }
      const reply = await call('POST', '/v1/solves', body);
      expect([reply.status, await fields(reply)], JSON.stringify(body).slice(0, 80)).toMatchObject([
        422,
        refusal,
      ]);
    }
    await expectNothingStored();
  });

  it('refuses a log over its limit as a record of no form', async () => {
    const log: Action[] = [];
    for (let i = 0; i <= MAX_LOG; i++) {
      log.push(i % 2 === 0 ? 'u' : 'r');
    }
    const reply = await call('POST', '/v1/solves', recordOf(log, {}, 1));
    expect(reply.status).toBe(422);
    expect(await fields(reply)).toMatchObject({ reason: 'bad_record' });
    // a log of the limit is read (and refused for what it is: nothing was solved)
    const full = await call('POST', '/v1/solves', recordOf(log.slice(1), {}, 1));
    expect(await fields(full)).toEqual({ reason: 'not_solved' });
  });

  it('refuses a body over the limit with 413 before it is parsed: by its length, and counted', async () => {
    const big = `{"format":"${'x'.repeat(MAX_BODY_BYTES)}"}`;
    const declared = await call('POST', '/v1/solves', big);
    expect([declared.status, await fields(declared)]).toEqual([413, { reason: 'too_large' }]);
    // a length that lies: nothing of the body is read
    const lying = await call('POST', '/v1/solves', '{}', {
      headers: { 'Content-Length': String(MAX_BODY_BYTES + 1) },
    });
    expect(lying.status).toBe(413);
    // sent in chunks, with no length to trust: counted as it comes, and dropped once over
    let sent = 0;
    const chunk = new TextEncoder().encode('x'.repeat(64 * 1024));
    const stream = new ReadableStream<Uint8Array>({
      pull(controller) {
        if (sent > 4 * MAX_BODY_BYTES) {
          controller.close();
          return;
        }
        sent += chunk.byteLength;
        controller.enqueue(chunk);
      },
    });
    const { default: worker } = await import('../src/index.ts');
    const { createExecutionContext } = await import('cloudflare:test');
    const chunked = await worker.fetch(
      new Request<unknown, IncomingRequestCfProperties>(`${API}/v1/solves`, {
        method: 'POST',
        body: stream,
        duplex: 'half',
      } as RequestInit<IncomingRequestCfProperties>),
      env,
      createExecutionContext(),
    );
    expect([chunked.status, await fields(chunked)]).toEqual([413, { reason: 'too_large' }]);
    expect(sent).toBeLessThanOrEqual(MAX_BODY_BYTES + 2 * chunk.byteLength);
    // a body of the limit exactly is read
    const exact = await call('POST', '/v1/solves', ' '.repeat(MAX_BODY_BYTES));
    expect([exact.status, (await fields(exact)).reason]).toEqual([422, 'bad_record']);
    // and one that is not text
    const bytes = await call('POST', '/v1/solves', new Uint8Array([0x7b, 0xff, 0xfe, 0x7d]));
    expect([bytes.status, await fields(bytes)]).toEqual([
      422,
      { reason: 'bad_record', detail: 'not UTF-8' },
    ]);
    await expectNothingStored();
  });
});

describe('POST /v1/solves: one row a path', () => {
  it('refuses the same path a second time as a duplicate, naming the row', async () => {
    const first = await accept(recordOf(SOLVE3));
    // the same path from another log: other times, an Undo, the movers the other way round
    const log: Action[] = [[1, 0, 6], [2, -1, 1], 'u', 'r', [0, -6, 0]];
    const again = await call('POST', '/v1/solves', recordOf(log, {}, 700));
    expect([again.status, await fields(again)]).toEqual([
      422,
      { reason: 'duplicate', id: first.id },
    ]);
    const group = await accept(recordOf(SOLVE3B));
    const turned: Action[] = [
      [1, 0, 6],
      [2, 5, 1],
      [2, 0, -6, 0],
    ];
    const sameGroup = await call('POST', '/v1/solves', recordOf(turned));
    expect(await fields(sameGroup)).toEqual({ reason: 'duplicate', id: group.id });
    expect((await rows('solves')).length).toBe(2);
    expect((await objects()).length).toBe(2);
    expect(await rows('rejected')).toEqual([]);
  });

  it('answers the same solve sent twice with its token as it answered the first', async () => {
    const record = { ...recordOf(SOLVE3), token: await startToken() };
    const first = await accept(record);
    // a faster solve of the same length in between: later, so behind it
    await accept({ ...recordOf(SOLVE3B, {}, 500), token: await startToken() });
    const again = await call('POST', '/v1/solves', record);
    expect(again.status).toBe(200);
    // the same solve, the same edit token; its standing as it is now
    expect(await fields(again)).toEqual({ ...first, rank: 1, total: 2 });
    expect((await rows('solves')).length).toBe(2);
    // without the token, or with another, it is anyone's copy of the path
    const bare = recordOf(SOLVE3);
    for (const copy of [bare, { ...bare, token: await startToken() }]) {
      const reply = await call('POST', '/v1/solves', copy);
      expect(await fields(reply)).toEqual({ reason: 'duplicate', id: first.id });
    }
  });

  it('answers an untimed solve sent twice with its resend key as it answered the first', async () => {
    // 16 random bytes as base64url, made by the page and kept with the solve until it is answered
    const resendKey = 'q2hhbGxlbmdlLXJlc2VuZA';
    const record = { ...recordOf(SOLVE3), resendKey };
    const first = await accept(record);
    expect(first.timed).toBe(false);
    await accept({ ...recordOf(SOLVE3B, {}, 500), token: await startToken() });
    const again = await call('POST', '/v1/solves', record);
    expect(again.status).toBe(200);
    // the same solve, the same edit token, which still sets its name; its standing as it is now
    const told = await fields(again);
    expect(told).toEqual({ ...first, rank: 1, total: 2 });
    const named = await call('PATCH', `/v1/solves/${first.id}`, {
      name: 'Twice',
      editToken: told.editToken,
    });
    expect(named.status).toBe(200);
    expect((await rows('solves')).length).toBe(2);
    expect((await objects()).length).toBe(2);
    // the row keeps the key's hash, and nothing keeps the key: not the row, the object, the record given back
    const [row] = (await rows('solves')).filter((r) => r.id === first.id);
    const digest = await crypto.subtle.digest('SHA-256', new TextEncoder().encode(resendKey));
    const hex = [...new Uint8Array(digest)].map((b) => b.toString(16).padStart(2, '0')).join('');
    expect(row?.resend).toBe(hex);
    const stored = await (await env.RECORDS.get(recordKey(TEST.id, TEST.puzzle, first.id)))?.text();
    const given = await (await call('GET', `/v1/solves/${first.id}`)).text();
    for (const text of [JSON.stringify(await rows('solves')), stored ?? '', given]) {
      expect(text).not.toContain(resendKey);
      expect(text).not.toContain('resendKey');
    }
    expect(JSON.parse(stored ?? '')).toMatchObject(recordOf(SOLVE3));
    // with another key, or none, it is anyone's copy of the path: no edit token
    const bare = recordOf(SOLVE3);
    for (const copy of [
      bare,
      { ...bare, resendKey: 'YW5vdGhlci1rZXktMTIzNDU' },
      { ...bare, resendKey: hex },
    ]) {
      const reply = await call('POST', '/v1/solves', copy);
      expect([reply.status, await fields(reply)]).toEqual([
        422,
        { reason: 'duplicate', id: first.id },
      ]);
    }
    // a solve sent without a key has none to be known by
    const keyless = await accept(recordOf(SOLVE3C));
    const [none] = (await rows('solves')).filter((r) => r.id === keyless.id);
    expect(none?.resend).toBeNull();
    newClient();
    const guess = await call('POST', '/v1/solves', { ...recordOf(SOLVE3C), resendKey });
    expect(await fields(guess)).toEqual({ reason: 'duplicate', id: keyless.id });
  });

  it('knows a timed solve sent again without its token by its resend key', async () => {
    // the page sends a record again without its token when the token is refused
    const resendKey = 'dGltZWQtdGhlbi11bnRpbWVk';
    const timed = { ...recordOf(SOLVE4), token: await startToken(), resendKey };
    const first = await accept(timed);
    expect(first.timed).toBe(true);
    const again = await call('POST', '/v1/solves', { ...recordOf(SOLVE4), resendKey });
    expect([again.status, await fields(again)]).toEqual([200, first]);
    // and with both, by either
    const both = await call('POST', '/v1/solves', timed);
    expect([both.status, await fields(both)]).toEqual([200, first]);
    expect((await rows('solves')).length).toBe(1);
  });

  it('refuses a resend key that is not 22 to 64 characters of base64url', async () => {
    for (const resendKey of [
      '',
      'short',
      'a'.repeat(21),
      'a'.repeat(65),
      `${'a'.repeat(21)}+`,
      12345,
      null,
    ]) {
      const reply = await call('POST', '/v1/solves', { ...recordOf(SOLVE3), resendKey });
      expect([reply.status, await fields(reply)], String(resendKey)).toEqual([
        422,
        { reason: 'bad_record', detail: 'resendKey' },
      ]);
    }
    await expectNothingStored();
    expect((await accept({ ...recordOf(SOLVE3), resendKey: 'a'.repeat(22) })).moves).toBe(3);
    expect((await accept({ ...recordOf(SOLVE3B), resendKey: '-_'.repeat(32) })).moves).toBe(3);
  });
});

describe('POST /v1/solves: the start token', () => {
  it('is used for one solve', async () => {
    const token = await startToken();
    await accept({ ...recordOf(SOLVE3), token });
    const reply = await call('POST', '/v1/solves', { ...recordOf(SOLVE3B), token });
    expect([reply.status, await fields(reply)]).toEqual([422, { reason: 'token_used' }]);
    expect((await rows('solves')).length).toBe(1);
    expect((await objects()).length).toBe(1);
  });

  it('refuses a time longer than the time since it was given', async () => {
    const token = await startToken();
    // a minute of play, with a token seconds old
    const reply = await call('POST', '/v1/solves', { ...recordOf(SOLVE3, {}, 30_000), token });
    expect([reply.status, await fields(reply)]).toEqual([422, { reason: 'token_time' }]);
    // five seconds over the token's age are allowed for (the clocks, the first move's request)
    const close = await signStart(SECRET, TEST.id, TEST.puzzle, Date.now() - 56_000);
    expect((await accept({ ...recordOf(SOLVE3, {}, 30_000), token: close })).timed).toBe(true);
    await expectRejectedEmpty();
  });

  it('refuses a token changed, of another challenge or version, of another secret, or from the future', async () => {
    const good = await startToken();
    const other = await signStart(SECRET, 'heart8-b1', 'heart8-v2-8f161ff63706fab6', Date.now());
    const version = await signStart(SECRET, TEST.id, 'test-nested-v0-0000000000000000', Date.now());
    const forged = await signStart('another secret entirely', TEST.id, TEST.puzzle, Date.now());
    const future = await signStart(SECRET, TEST.id, TEST.puzzle, Date.now() + 3_600_000);
    const ancient = await signStart(SECRET, TEST.id, TEST.puzzle, Date.now() - 400 * 86_400_000);
    for (const token of [
      `${good}x`,
      good.slice(0, -1),
      'token',
      '',
      other,
      version,
      forged,
      future,
      ancient,
    ]) {
      const reply = await call('POST', '/v1/solves', { ...recordOf(SOLVE3), token });
      expect([reply.status, await fields(reply)], token).toEqual([422, { reason: 'bad_token' }]);
    }
    await expectNothingStored();
    // (more requests than one address may send in a minute)
    newClient();
    // a token of another board of the same puzzle version, on a record of this one
    const board1 = await signStart(SECRET, 'heart8-b1', 'heart8-v2-8f161ff63706fab6', Date.now());
    const board2 = recordOf([[0, 0, 1]], {
      challenge: 'heart8-b2',
      puzzle: 'heart8-v2-8f161ff63706fab6',
    });
    const crossed = await call('POST', '/v1/solves', { ...board2, token: board1 });
    expect([crossed.status, await fields(crossed)]).toEqual([422, { reason: 'bad_token' }]);
    // sent again without it, the solve is recorded, untimed
    expect((await accept(recordOf(SOLVE3))).timed).toBe(false);
  });

  // nothing refused was kept
  async function expectRejectedEmpty(): Promise<void> {
    expect(await rows('rejected')).toEqual([]);
  }
});

describe('POST /v1/solves: the caps', () => {
  it("refuses a solve past the day's cap of its challenge with 429", async () => {
    const capped = { env: { DAILY_CAP: '2' } };
    await accept(recordOf(SOLVE3), capped);
    await accept(recordOf(SOLVE3B), capped);
    const reply = await call('POST', '/v1/solves', recordOf(SOLVE3C), capped);
    expect([reply.status, await fields(reply)]).toEqual([429, { reason: 'daily_cap' }]);
    expect(reply.headers.get('Retry-After')).toBe('3600');
    expect((await rows('solves')).length).toBe(2);
    expect((await objects()).length).toBe(2);
    // yesterday's solves do not count
    await env.DB.prepare('UPDATE solves SET created = created - 86400000').run();
    expect((await accept(recordOf(SOLVE3C), capped)).total).toBe(3);
  });

  it("keeps refused records up to the day's cap", async () => {
    const capped = { env: { REJECTED_CAP: '2' } };
    for (let i = 0; i < 4; i++) {
      const reply = await call(
        'POST',
        '/v1/solves',
        recordOf(SOLVE3.slice(0, 2), {}, 1000 + i),
        capped,
      );
      expect(reply.status).toBe(422);
    }
    expect((await rows('rejected')).length).toBe(2);
    expect((await objects()).length).toBe(2);
  });

  it('answers 429 from the rate limiter before the body is read', async () => {
    const limited = { env: { SUBMIT_LIMIT: limiter(false) } };
    const reply = await call('POST', '/v1/solves', recordOf(SOLVE3), limited);
    expect([reply.status, await fields(reply)]).toEqual([429, { reason: 'rate_limited' }]);
    expect(reply.headers.get('Retry-After')).toBe('60');
    const start = await call(
      'POST',
      '/v1/start',
      { challenge: TEST.id, puzzle: TEST.puzzle },
      {
        env: { START_LIMIT: limiter(false) },
      },
    );
    expect(start.status).toBe(429);
    // each route has its own limiter
    expect(
      (await call('POST', '/v1/start', { challenge: TEST.id, puzzle: TEST.puzzle }, limited))
        .status,
    ).toBe(200);
    await expectNothingStored();
  });

  it('lets ten solves a minute through from one address (the binding of wrangler.jsonc)', async () => {
    // the local limiter counts by the minute of the wall clock: not across the turn of one
    const left = 60_000 - (Date.now() % 60_000);
    if (left < 3000) {
      await new Promise((resolve) => setTimeout(resolve, left + 50));
    }
    const statuses: number[] = [];
    for (let i = 0; i < 12; i++) {
      statuses.push((await call('POST', '/v1/solves', '{}')).status);
    }
    expect(statuses).toEqual([...Array<number>(10).fill(422), 429, 429]);
    // another address is not held back; an IPv6 client is counted by its /64
    const v6 = (host: string): Promise<Response> =>
      call('POST', '/v1/solves', '{}', { headers: { 'CF-Connecting-IP': `2001:db8:1:2:${host}` } });
    for (let i = 0; i < 10; i++) {
      expect((await v6(`${String(i)}::1`)).status).toBe(422);
    }
    expect((await v6('ffff::2')).status).toBe(429);
    expect(
      (
        await call('POST', '/v1/solves', '{}', {
          headers: { 'CF-Connecting-IP': '2001:db8:1:3::1' },
        })
      ).status,
    ).toBe(422);
  });
});
