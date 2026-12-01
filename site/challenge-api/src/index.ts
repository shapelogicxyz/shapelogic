// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge's API (docs/CHALLENGE-PLAN.md; decision 0052), a Cloudflare
// Worker on api.shapelogic.xyz (and its staging copy on
// api-staging.shapelogic.xyz, plan stage 10): the router, CORS, and errors
// as JSON.
//
//   POST  /v1/start                    {challenge, puzzle} → {token}
//   POST  /v1/solves                   a solve record → 201 {id, moves, …}
//   PATCH /v1/solves/:id               {name, editToken} → {id, name}
//   GET   /v1/leaderboard/all          ?mine=<id>,… → {boards: […], mine?: […]}
//   GET   /v1/leaderboard/:challenge   ?limit=10, or ?limit=50&offset=… → {total, rows, …}
//   GET   /v1/solves/:id/rank          → {rank, total}
//   GET   /v1/solves/:id               → the stored record
//   GET   /v1/health                   → {ok: true}
//
// No cookies, no client address stored or logged: an address only keys the
// rate limiters. Every reply is JSON; a refusal is `{reason, …}`.

import { secretOf } from './env.ts';
import type { Env } from './env.ts';
import { clientKey, json, rateLimited, refusal } from './http.ts';
import { leaderboard, leaderboards, rank, storedRecord } from './leaderboard.ts';
import { rename, start, submit } from './solves.ts';
// run when the isolate starts, before any request
import './warmup.ts';

// a page served by a local dev or preview server
const LOCAL_ORIGIN = /^http:\/\/(localhost|127\.0\.0\.1)(:[0-9]{1,5})?$/;

// a preview copy of the site's Worker (named shapelogic): a version's or a
// branch's, on the account's workers.dev subdomain
const PREVIEW_ORIGIN = /^https:\/\/[a-z0-9-]+-shapelogic\.[a-z0-9-]+\.workers\.dev$/;

/**
 * Whether pages of `origin` may call the API: the site's, and local ones
 * and the site's preview copies when the Worker allows them (staging).
 */
export function originAllowed(env: Env, origin: string): boolean {
  return (
    origin === env.ALLOWED_ORIGIN ||
    (env.ALLOW_LOCAL_ORIGIN === '1' && LOCAL_ORIGIN.test(origin)) ||
    (env.ALLOW_PREVIEW_ORIGIN === '1' && PREVIEW_ORIGIN.test(origin))
  );
}

// a reply with the CORS headers of a caller that is allowed; every reply varies by Origin
function withCors(response: Response, origin: string | null, allowed: boolean): Response {
  const out = new Response(response.body, response);
  out.headers.append('Vary', 'Origin');
  if (origin !== null && allowed) {
    out.headers.set('Access-Control-Allow-Origin', origin);
    out.headers.set('Access-Control-Expose-Headers', 'Retry-After');
  }
  return out;
}

// the reply to a preflight from an allowed origin
function preflight(): Response {
  return new Response(null, {
    status: 204,
    headers: {
      'Access-Control-Allow-Methods': 'GET, POST, PATCH, OPTIONS',
      'Access-Control-Allow-Headers': 'Content-Type',
      'Access-Control-Max-Age': '86400',
    },
  });
}

// a read, rate limited
async function read(request: Request, env: Env, serve: () => Promise<Response>): Promise<Response> {
  if (!(await env.READ_LIMIT.limit({ key: clientKey(request) })).success) {
    return rateLimited();
  }
  return serve();
}

async function route(
  request: Request,
  env: Env,
  ctx: ExecutionContext,
  foreign: boolean,
): Promise<Response> {
  const { method } = request;
  const parts = new URL(request.url).pathname.split('/').slice(1);
  if (parts[0] !== 'v1' || parts.length < 2 || parts.length > 4) {
    return refusal(404, 'not_found');
  }
  if (method === 'OPTIONS') {
    return foreign ? refusal(403, 'origin') : preflight();
  }
  // a page of another origin reads nothing it can use (no CORS header) and writes nothing
  if (foreign && method !== 'GET') {
    return refusal(403, 'origin');
  }
  const [, what, id, more] = parts;
  const allow = (...methods: string[]): Response =>
    refusal(405, 'method', {}, { Allow: methods.join(', ') });

  if (what === 'health' && id === undefined) {
    return method === 'GET'
      ? json(200, { ok: true, tokens: secretOf(env) !== undefined })
      : allow('GET');
  }
  if (what === 'start' && id === undefined) {
    return method === 'POST' ? start(request, env) : allow('POST');
  }
  if (what === 'solves' && id === undefined) {
    return method === 'POST' ? submit(request, env, ctx) : allow('POST');
  }
  if (what === 'solves' && id !== undefined && more === undefined) {
    if (method === 'PATCH') {
      return rename(request, env, ctx, id);
    }
    return method === 'GET'
      ? read(request, env, () => storedRecord(request, env, ctx, id))
      : allow('GET', 'PATCH');
  }
  if (what === 'solves' && id !== undefined && more === 'rank') {
    return method === 'GET' ? read(request, env, () => rank(request, env, ctx, id)) : allow('GET');
  }
  if (what === 'leaderboard' && id !== undefined && more === undefined) {
    if (method !== 'GET') {
      return allow('GET');
    }
    // no challenge is called `all` (test/leaderboard.test.ts holds the registry to that)
    return read(request, env, () =>
      id === 'all' ? leaderboards(request, env, ctx) : leaderboard(request, env, ctx, id),
    );
  }
  return refusal(404, 'not_found');
}

export default {
  async fetch(request, env, ctx): Promise<Response> {
    const origin = request.headers.get('Origin');
    const allowed = origin !== null && originAllowed(env, origin);
    let response: Response;
    try {
      response = await route(request, env, ctx, origin !== null && !allowed);
    } catch (e) {
      // the error's own words only: never a body, a name or an address
      console.error('challenge-api:', e instanceof Error ? e.message : 'error');
      response = refusal(500, 'internal');
    }
    return withCors(response, origin, allowed);
  },
} satisfies ExportedHandler<Env>;
