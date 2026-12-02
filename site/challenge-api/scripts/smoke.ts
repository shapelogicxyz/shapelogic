// SPDX-License-Identifier: GPL-3.0-or-later
//
// The live API checked from outside (docs/CHALLENGE-PLAN.md, stage 8):
// `just challenge-smoke`. Run after a deploy, before the pages that call
// it are published. It asks what a visitor's page asks and what an
// attacker would try, and checks the answers: health (the secret set),
// each leaderboard and `/v1/leaderboard/all`, a page the API does not
// serve, no test challenge, CORS for https://shapelogic.xyz and for no
// other origin, refused records (one of them the longest log over the
// record limit, so the dashboard shows the CPU of the worst refused
// record), a body too large, and no cookie on any reply.
//
// It writes nothing: every record it sends is one the API refuses before
// anything is stored (an unknown challenge or puzzle version, a path over
// the record limit, a body too large: none of them kept under rejected/),
// and each is built so that, were one check to let it through, the next
// would still refuse it without storing it. It starts no game (no start
// token) and sets no name. Its requests go one at a time, `--pace` apart
// (1.5 s by default), so it stays far under the zone's rate limiting rule
// (10 requests in 10 seconds from one address) and the Worker's own (4 of
// its 10 writes a minute). It takes about 25 seconds.
//
//   node scripts/smoke.ts [--api <origin>] [--pace <ms>]
//
// `--api` is https://api.shapelogic.xyz by default; a local `wrangler dev
// --local` started without the test challenge and local origins (the
// production settings) passes it too. Exits 1 when a check fails.

import { parseArgs } from 'node:util';

import { CHALLENGES } from '../../../web/src/challenge/challenges.ts';
import { MAX_BODY_BYTES, MAX_LOG } from '../../../web/src/challenge/solve-format.ts';
import type { SolveRecord } from '../../../web/src/challenge/solve-format.ts';

import { overLimit } from '../test/cpu/cases.ts';
import { recordOf, SOLVE6, TEST } from '../test/records.ts';

/** The live API. */
const LIVE_API = 'https://api.shapelogic.xyz';
/** The one origin whose pages may call it (wrangler.jsonc's ALLOWED_ORIGIN). */
const SITE = 'https://shapelogic.xyz';
/** An origin that may not. */
const OTHER = 'https://example.com';
/** Time between two requests: the zone's rule lets 10 through in 10 s. */
const PACE_MS = 1500;
/** What the records it sends say they come from. */
const APP = '0.0.0+smoke';

const USAGE = 'usage: smoke [--api <origin>] [--pace <ms>]';

/** A reply as the checks read it. */
interface Reply {
  status: number;
  headers: Headers;
  body: unknown;
}

let failures = 0;
let requests = 0;
let last = 0;

// one check's verdict, printed
function check(ok: boolean, what: string, why = ''): void {
  if (!ok) {
    failures++;
  }
  console.log(`${ok ? 'ok  ' : 'FAIL'} ${what}${ok || why === '' ? '' : `: ${why}`}`);
}

const sleep = (ms: number): Promise<void> =>
  new Promise((done) => {
    setTimeout(done, ms);
  });

// a field of a JSON object, or undefined
function field(body: unknown, name: string): unknown {
  return typeof body === 'object' && body !== null && !Array.isArray(body)
    ? (body as Record<string, unknown>)[name]
    : undefined;
}

// a request, paced, its reply read whole; every reply is checked for a cookie
async function ask(
  api: string,
  paceMs: number,
  path: string,
  init: RequestInit & { origin?: string } = {},
): Promise<Reply | null> {
  const wait = last + paceMs - Date.now();
  if (wait > 0) {
    await sleep(wait);
  }
  last = Date.now();
  requests++;
  const { origin, ...rest } = init;
  const headers = new Headers(rest.headers);
  if (origin !== undefined) {
    headers.set('Origin', origin);
  }
  const what = `${rest.method ?? 'GET'} ${path}${origin === undefined ? '' : ` from ${origin}`}`;
  let response: Response;
  try {
    response = await fetch(`${api}${path}`, {
      ...rest,
      headers,
      redirect: 'manual',
      signal: AbortSignal.timeout(20_000),
    });
  } catch (e) {
    check(false, what, `no answer (${e instanceof Error ? e.message : String(e)})`);
    return null;
  } finally {
    last = Date.now();
  }
  const text = await response.text();
  let body: unknown = text;
  try {
    body = JSON.parse(text);
  } catch {
    // not JSON: the checks say what they expected
  }
  const cookies = response.headers.getSetCookie();
  check(cookies.length === 0, `${what}: no Set-Cookie`, cookies.join('; '));
  if (response.status === 429 && field(body, 'reason') === undefined) {
    console.log(
      '     (a 429 with no reason is the zone rule: wait a minute, then run it with a larger --pace)',
    );
  }
  return { status: response.status, headers: response.headers, body };
}

// a reply's body as a failed check shows it: a page of Cloudflare's own
// (the Worker did not answer: 1101 it threw, 1102 over its CPU limit) by
// its title and error code, anything else as JSON, cut short
function shown(body: unknown): string {
  if (typeof body === 'string' && body.includes('<html')) {
    const title = /<title>([^<]*)<\/title>/i.exec(body)?.[1]?.trim() ?? 'no title';
    const code =
      /Error code:?\s*(?:<[^>]*>\s*)*([0-9]{3,4})|cf-error-code[^>]*>\s*([0-9]{3,4})|Error\s+([0-9]{4})/i.exec(
        body,
      );
    const n = code?.[1] ?? code?.[2] ?? code?.[3];
    return `a Cloudflare page, "${title}"${n === undefined ? '' : `, error ${n}`}`;
  }
  return JSON.stringify(body).slice(0, 200);
}

// a reply's status and `reason`, against what was expected
function expect(reply: Reply | null, what: string, status: number, reason?: string): boolean {
  if (reply === null) {
    return false;
  }
  const got = field(reply.body, 'reason');
  const ok = reply.status === status && (reason === undefined || got === reason);
  check(
    ok,
    `${what}: ${String(status)}${reason === undefined ? '' : ` ${reason}`}`,
    `${String(reply.status)} ${shown(reply.body)}`,
  );
  if (reply.status === 201) {
    // a refusal accepted: say so loudly, with the row's id, so it can be found and taken off
    console.log(`     A ROW WAS STORED: id ${String(field(reply.body, 'id'))}`);
  }
  return ok;
}

// the CORS header of a reply, checked: the site's origin echoed, or none
function cors(reply: Reply | null, what: string, allowed: string | null): void {
  if (reply === null) {
    return;
  }
  const got = reply.headers.get('Access-Control-Allow-Origin');
  check(
    got === allowed,
    `${what}: ${allowed === null ? 'no CORS header' : `CORS for ${allowed}`}`,
    `Access-Control-Allow-Origin: ${String(got)}`,
  );
}

// a leaderboard reply of a challenge, its first ten rows
function boardOk(body: unknown, id: string, puzzle: string): string {
  const rows = field(body, 'rows');
  const total = field(body, 'total');
  if (field(body, 'challenge') !== id) {
    return `challenge ${JSON.stringify(field(body, 'challenge'))}`;
  }
  if (field(body, 'puzzle') !== puzzle) {
    return `puzzle ${JSON.stringify(field(body, 'puzzle'))}, not ${puzzle}`;
  }
  if (!Array.isArray(rows) || rows.length > 10) {
    return 'rows: not a list of ten at most';
  }
  if (typeof total !== 'number' || !Number.isSafeInteger(total) || total < rows.length) {
    return `total ${JSON.stringify(total)}`;
  }
  return '';
}

// a record's text as a page sends it: no Content-Type header, so text/plain, no preflight
function post(record: SolveRecord | string, origin = SITE): RequestInit & { origin: string } {
  return {
    method: 'POST',
    body: typeof record === 'string' ? record : JSON.stringify(record),
    origin,
  };
}

async function main(): Promise<void> {
  const { values } = parseArgs({
    options: { api: { type: 'string' }, pace: { type: 'string' }, help: { type: 'boolean' } },
  });
  if (values.help === true) {
    console.log(USAGE);
    return;
  }
  const api = new URL(values.api ?? LIVE_API).origin;
  const paceMs = Number(values.pace ?? PACE_MS);
  if (!Number.isSafeInteger(paceMs) || paceMs < 0) {
    throw new Error('--pace is a whole number of milliseconds');
  }
  const boards = CHALLENGES.filter((c) => c.test !== true);
  const started = Date.now();
  console.log(`challenge-smoke: ${api}, a request every ${String(paceMs)} ms`);
  const go = (path: string, init?: RequestInit & { origin?: string }): Promise<Reply | null> =>
    ask(api, paceMs, path, init);

  // the Worker answers, with its secret set
  const health = await go('/v1/health');
  if (expect(health, 'health', 200) && health !== null) {
    check(field(health.body, 'ok') === true, 'health: ok', shown(health.body));
    check(
      field(health.body, 'tokens') === true,
      'health: tokens (TOKEN_SECRET is set)',
      shown(health.body),
    );
  }

  // each leaderboard, read as the site's pages read it
  for (const c of boards) {
    const reply = await go(`/v1/leaderboard/${c.id}`, { origin: SITE });
    if (expect(reply, `leaderboard ${c.id}`, 200) && reply !== null) {
      const why = boardOk(reply.body, c.id, c.puzzle);
      check(why === '', `leaderboard ${c.id}: its puzzle version, rows and total`, why);
      cors(reply, `leaderboard ${c.id}`, SITE);
    }
  }
  const all = await go('/v1/leaderboard/all', { origin: SITE });
  if (expect(all, 'leaderboard all', 200) && all !== null) {
    const got = field(all.body, 'boards');
    const ids = Array.isArray(got) ? got.map((b) => field(b, 'challenge')) : [];
    check(
      JSON.stringify(ids) === JSON.stringify(boards.map((c) => c.id)),
      'leaderboard all: the three boards, in order, and no test challenge',
      JSON.stringify(ids),
    );
    const wrong = Array.isArray(got)
      ? boards.map((c, i) => boardOk(got[i], c.id, c.puzzle)).find((w) => w !== '')
      : 'no boards';
    check(wrong === undefined, 'leaderboard all: each board as its own read gives it', wrong);
    cors(all, 'leaderboard all', SITE);
  }
  expect(
    await go(`/v1/leaderboard/${boards[0]?.id ?? ''}?limit=7`),
    'a page the API does not serve (?limit=7)',
    422,
    'bad_request',
  );
  expect(
    await go(`/v1/leaderboard/${TEST.id}`),
    'no test challenge in production: its leaderboard',
    404,
    'unknown_challenge',
  );

  // CORS: the site's pages may call, others get no header and write nothing
  const preflight = await go('/v1/solves', {
    method: 'OPTIONS',
    origin: SITE,
    headers: {
      'Access-Control-Request-Method': 'PATCH',
      'Access-Control-Request-Headers': 'content-type',
    },
  });
  if (expect(preflight, `preflight from ${SITE}`, 204) && preflight !== null) {
    cors(preflight, `preflight from ${SITE}`, SITE);
    const methods = preflight.headers.get('Access-Control-Allow-Methods') ?? '';
    check(
      ['GET', 'POST', 'PATCH'].every((m) => methods.includes(m)),
      `preflight from ${SITE}: GET, POST, PATCH allowed`,
      methods,
    );
  }
  const foreignPreflight = await go('/v1/solves', {
    method: 'OPTIONS',
    origin: OTHER,
    headers: { 'Access-Control-Request-Method': 'POST' },
  });
  expect(foreignPreflight, `preflight from ${OTHER}`, 403, 'origin');
  cors(foreignPreflight, `preflight from ${OTHER}`, null);
  const foreignRead = await go('/v1/health', { origin: OTHER });
  expect(foreignRead, `a read from ${OTHER}`, 200);
  cors(foreignRead, `a read from ${OTHER}`, null);
  const foreignWrite = await go('/v1/solves', post(recordOf(SOLVE6, { app: APP }), OTHER));
  expect(foreignWrite, `a record from ${OTHER}`, 403, 'origin');
  cors(foreignWrite, `a record from ${OTHER}`, null);

  // refused records, none of them kept: the test challenge's (over its record limit too)
  const test = await go('/v1/solves', post(recordOf(SOLVE6, { app: APP })));
  expect(test, 'a record of the test challenge', 422, 'unknown_challenge');
  cors(test, 'a refused record', SITE);
  // the longest log over the record limit: the worst refused record's CPU
  const worst = overLimit(MAX_LOG).record;
  expect(
    await go('/v1/solves', post({ ...worst, app: APP })),
    `a record of ${String(MAX_LOG)} moves on ${worst.challenge}`,
    422,
    'over_limit',
  );
  // another puzzle version (its path over the limit as well)
  expect(
    await go(
      '/v1/solves',
      post({ ...overLimit(1001).record, app: APP, puzzle: 'heart8-v0-0000000000000000' }),
    ),
    'a record of another puzzle version',
    422,
    'unknown_puzzle',
  );
  // a body over the limit, refused by its length before it is read
  expect(
    await go('/v1/solves', post('x'.repeat(MAX_BODY_BYTES + 1))),
    `a body of ${String(MAX_BODY_BYTES + 1)} bytes`,
    413,
    'too_large',
  );

  const seconds = ((Date.now() - started) / 1000).toFixed(1);
  console.log(
    `challenge-smoke: ${String(requests)} requests in ${seconds} s, ${failures === 0 ? 'all checks passed' : `${String(failures)} failed`}`,
  );
  if (failures > 0) {
    process.exitCode = 1;
  }
}

await main();
