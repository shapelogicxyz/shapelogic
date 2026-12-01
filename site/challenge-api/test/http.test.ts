// SPDX-License-Identifier: GPL-3.0-or-later
//
// The router (src/index.ts, src/http.ts): CORS for the site's origin and
// no other, the preflight, the paths and methods there are, errors as JSON
// that say nothing of what failed, no cookie anywhere, and the key a
// client is rate limited by.

import { describe, expect, it, vi } from 'vitest';

import { clientKey } from '../src/http.ts';
import { originAllowed } from '../src/index.ts';

import { accept, call, fields, SITE } from './call.ts';
import { recordOf, SOLVE3, TEST } from './records.ts';

const from = (origin: string): { headers: Record<string, string> } => ({
  headers: { Origin: origin },
});

describe('CORS', () => {
  it("answers the site's origin with its own name, on reads, writes and refusals", async () => {
    const replies = [
      await call('GET', '/v1/health', undefined, from(SITE)),
      await call('GET', `/v1/leaderboard/${TEST.id}`, undefined, from(SITE)),
      await call('POST', '/v1/start', { challenge: TEST.id, puzzle: TEST.puzzle }, from(SITE)),
      await call('POST', '/v1/solves', recordOf(SOLVE3), from(SITE)),
      await call('POST', '/v1/solves', '{}', from(SITE)),
      await call('GET', '/v1/nothing', undefined, from(SITE)),
    ];
    expect(replies.map((r) => r.status)).toEqual([200, 200, 200, 201, 422, 404]);
    for (const reply of replies) {
      expect(reply.headers.get('Access-Control-Allow-Origin')).toBe(SITE);
      expect(reply.headers.get('Vary')).toBe('Origin');
      expect(reply.headers.get('Access-Control-Allow-Credentials')).toBeNull();
    }
  });

  it('answers a preflight from the site, and refuses one from anywhere else', async () => {
    const ok = await call('OPTIONS', '/v1/solves', undefined, {
      headers: {
        Origin: SITE,
        'Access-Control-Request-Method': 'POST',
        'Access-Control-Request-Headers': 'content-type',
      },
    });
    expect(ok.status).toBe(204);
    expect(ok.headers.get('Access-Control-Allow-Origin')).toBe(SITE);
    expect(ok.headers.get('Access-Control-Allow-Methods')).toBe('GET, POST, PATCH, OPTIONS');
    expect(ok.headers.get('Access-Control-Allow-Headers')).toBe('Content-Type');
    expect(ok.headers.get('Access-Control-Max-Age')).toBe('86400');
    const no = await call('OPTIONS', '/v1/solves', undefined, from('https://evil.example'));
    expect(no.status).toBe(403);
    expect(no.headers.get('Access-Control-Allow-Origin')).toBeNull();
  });

  it('gives another origin no CORS header, and takes no write from it', async () => {
    for (const origin of [
      'https://evil.example',
      'https://shapelogic.xyz.evil.example',
      'https://evil-shapelogic.xyz',
      'http://shapelogic.xyz',
      'https://www.shapelogic.xyz',
      'http://localhost:5173',
      'null',
    ]) {
      const read = await call('GET', `/v1/leaderboard/${TEST.id}`, undefined, from(origin));
      expect(read.headers.get('Access-Control-Allow-Origin'), origin).toBeNull();
      expect(read.headers.get('Vary')).toBe('Origin');
      const write = await call('POST', '/v1/solves', recordOf(SOLVE3), from(origin));
      expect([write.status, await fields(write)], origin).toEqual([403, { reason: 'origin' }]);
      expect(write.headers.get('Access-Control-Allow-Origin')).toBeNull();
    }
    // nothing was stored by any of them
    expect((await accept(recordOf(SOLVE3))).total).toBe(1);
  });

  it('keeps the CORS header out of the cache: each caller gets its own', async () => {
    const site = await call('GET', `/v1/leaderboard/${TEST.id}`, undefined, from(SITE));
    expect(site.headers.get('Access-Control-Allow-Origin')).toBe(SITE);
    const other = await call(
      'GET',
      `/v1/leaderboard/${TEST.id}`,
      undefined,
      from('https://evil.example'),
    );
    expect(other.headers.get('Access-Control-Allow-Origin')).toBeNull();
    const none = await call('GET', `/v1/leaderboard/${TEST.id}`);
    expect(none.headers.get('Access-Control-Allow-Origin')).toBeNull();
    const again = await call('GET', `/v1/leaderboard/${TEST.id}`, undefined, from(SITE));
    expect(again.headers.get('Access-Control-Allow-Origin')).toBe(SITE);
  });

  it('allows local pages only when the Worker is told to', () => {
    const env = (local?: string): Parameters<typeof originAllowed>[0] =>
      ({ ALLOWED_ORIGIN: SITE, ALLOW_LOCAL_ORIGIN: local }) as Parameters<typeof originAllowed>[0];
    const local = [
      'http://localhost:5173',
      'http://localhost:4321',
      'http://127.0.0.1:4791',
      'http://localhost',
    ];
    for (const origin of local) {
      expect(originAllowed(env('1'), origin), origin).toBe(true);
      expect(originAllowed(env(), origin), origin).toBe(false);
      expect(originAllowed(env('0'), origin), origin).toBe(false);
    }
    for (const origin of [
      'https://localhost:5173',
      'http://localhost.evil.example',
      'http://localhost:5173.evil.example',
      'http://evil.example/http://localhost:5173',
      'http://192.168.1.2:5173',
    ]) {
      expect(originAllowed(env('1'), origin), origin).toBe(false);
    }
    expect(originAllowed(env('1'), SITE)).toBe(true);
  });

  it("allows the site's preview copies only when the Worker is told to (staging)", () => {
    const env = (preview?: string): Parameters<typeof originAllowed>[0] =>
      ({ ALLOWED_ORIGIN: SITE, ALLOW_PREVIEW_ORIGIN: preview }) as Parameters<
        typeof originAllowed
      >[0];
    for (const origin of [
      'https://a1b2c3d4-shapelogic.someone.workers.dev',
      'https://feature-x-shapelogic.someone.workers.dev',
    ]) {
      expect(originAllowed(env('1'), origin), origin).toBe(true);
      expect(originAllowed(env(), origin), origin).toBe(false);
      expect(originAllowed(env('0'), origin), origin).toBe(false);
    }
    for (const origin of [
      'http://a1b2c3d4-shapelogic.someone.workers.dev',
      'https://shapelogic.someone.workers.dev',
      'https://a1b2-other.someone.workers.dev',
      'https://a1b2-shapelogic.someone.workers.dev.evil.example',
      'https://a1b2-shapelogic.someone.workers.dev:8443',
      'https://evil.example/https://a1b2-shapelogic.someone.workers.dev',
      'http://localhost:5173',
    ]) {
      expect(originAllowed(env('1'), origin), origin).toBe(false);
    }
    expect(originAllowed(env('1'), SITE)).toBe(true);
  });
});

describe('the router', () => {
  it('answers the health check', async () => {
    const reply = await call('GET', '/v1/health');
    expect([reply.status, await fields(reply)]).toEqual([200, { ok: true, tokens: true }]);
    const bare = await call('GET', '/v1/health', undefined, { env: { TOKEN_SECRET: undefined } });
    expect(await fields(bare)).toEqual({ ok: true, tokens: false });
  });

  it('answers 404 for a path there is not and 405 for a method a path does not take, as JSON', async () => {
    const id = '0000000000000000000000000a';
    const cases: [string, string, number, string | null][] = [
      ['GET', '/', 404, null],
      ['GET', '/v1', 404, null],
      ['GET', '/v2/health', 404, null],
      ['GET', '/v1/health/more', 404, null],
      ['GET', '/v1/solves', 405, 'POST'],
      ['DELETE', '/v1/solves', 405, 'POST'],
      ['GET', '/v1/start', 405, 'POST'],
      ['POST', '/v1/health', 405, 'GET'],
      ['POST', `/v1/leaderboard/${TEST.id}`, 405, 'GET'],
      ['DELETE', `/v1/solves/${id}`, 405, 'GET, PATCH'],
      ['POST', `/v1/solves/${id}/rank`, 405, 'GET'],
      ['GET', `/v1/solves/${id}/more`, 404, null],
      ['GET', `/v1/solves/${id}/rank/more`, 404, null],
      ['GET', '/v1/leaderboard', 404, null],
    ];
    for (const [method, path, status, allow] of cases) {
      const reply = await call(method, path);
      expect([reply.status, reply.headers.get('Allow')], `${method} ${path}`).toEqual([
        status,
        allow,
      ]);
      expect(reply.headers.get('Content-Type')).toBe('application/json; charset=utf-8');
      expect(await fields(reply)).toEqual({ reason: status === 404 ? 'not_found' : 'method' });
    }
  });

  it('never sets a cookie, and marks what must not be kept', async () => {
    const replies = [
      await call('GET', '/v1/health'),
      await call('POST', '/v1/start', { challenge: TEST.id, puzzle: TEST.puzzle }),
      await call('POST', '/v1/solves', recordOf(SOLVE3)),
      await call('GET', `/v1/leaderboard/${TEST.id}`),
      await call('GET', '/v1/nothing'),
    ];
    for (const reply of replies) {
      expect(reply.headers.get('Set-Cookie')).toBeNull();
      expect(reply.headers.get('X-Content-Type-Options')).toBe('nosniff');
    }
    // a token and an edit token are for one client: never cached
    expect(replies.slice(0, 3).map((r) => r.headers.get('Cache-Control'))).toEqual([
      'no-store',
      'no-store',
      'no-store',
    ]);
  });

  it("answers 500 as JSON when a binding fails, and logs the error's words only", async () => {
    const logged = vi.spyOn(console, 'error').mockImplementation(() => undefined);
    const broken = {
      prepare: () => {
        throw new Error('D1 is away');
      },
      batch: () => {
        throw new Error('D1 is away');
      },
    } as unknown as D1Database;
    const record = recordOf(SOLVE3);
    const reply = await call('POST', '/v1/solves', record, {
      env: { DB: broken },
      headers: { Origin: SITE, 'CF-Connecting-IP': '203.0.113.77' },
    });
    expect([reply.status, await fields(reply)]).toEqual([500, { reason: 'internal' }]);
    expect(reply.headers.get('Access-Control-Allow-Origin')).toBe(SITE);
    expect(logged.mock.calls).toEqual([['challenge-api:', 'D1 is away']]);
    const said = JSON.stringify(logged.mock.calls);
    expect(said).not.toContain('203.0.113.77');
    expect(said).not.toContain(record.app);
    logged.mockRestore();
  });
});

describe('the key a client is rate limited by', () => {
  const key = (ip?: string): string =>
    clientKey(
      new Request(
        'https://api.test/',
        ip === undefined ? {} : { headers: { 'CF-Connecting-IP': ip } },
      ),
    );

  it('is an IPv4 address as it is, and an IPv6 address by its /64', () => {
    expect(key('203.0.113.7')).toBe('203.0.113.7');
    expect(key()).toBe('local');
    const same = [
      '2001:db8:1:2:3:4:5:6',
      '2001:0db8:0001:0002:ffff:ffff:ffff:ffff',
      '2001:DB8:1:2::1',
      '2001:db8:1:2::',
    ];
    expect(new Set(same.map(key))).toEqual(new Set(['2001:db8:1:2']));
    expect(key('2001:db8:1:3::1')).toBe('2001:db8:1:3');
    expect(key('2001:db8::1')).toBe('2001:db8:0:0');
    expect(key('::1')).toBe('0:0:0:0');
    expect(key('2001:db8:1::2:0:0:1')).toBe('2001:db8:1:0');
  });
});
