// SPDX-License-Identifier: GPL-3.0-or-later
//
// Requests to the Worker under test, in the tests' own isolate: its
// handler called as workerd calls it, with the bindings of wrangler.jsonc
// (or the ones a test gives), and everything it left to `waitUntil` done
// before the reply comes back.

import { createExecutionContext, waitOnExecutionContext } from 'cloudflare:test';
import { env } from 'cloudflare:workers';

import type { SolveRecord } from '../../../web/src/challenge/solve-format.ts';

import type { Env } from '../src/env.ts';
import worker from '../src/index.ts';

/** The API's address in the tests (any host: the Worker routes by path). */
export const API = 'https://api.test';

/** The site's origin, as wrangler.jsonc allows it. */
export const SITE = 'https://shapelogic.xyz';

/** The TOKEN_SECRET of vitest.config.ts. */
export const SECRET = 'a secret of the tests only';

let clients = 0;

/** A new client address for the requests that follow (test/setup.ts, before each test). */
export function newClient(): string {
  clients++;
  return address();
}

// the address the requests come from: of the range kept for documentation
function address(): string {
  return `198.51.100.${String(clients % 250)}`;
}

/** What a request may say besides its method and path. */
export interface CallOptions {
  headers?: Record<string, string>;
  /** Bindings and variables in place of the Worker's own. */
  env?: Partial<Env>;
}

/** A request to the Worker; a body that is neither a string nor bytes is sent as JSON. */
export async function call(
  method: string,
  path: string,
  body?: unknown,
  options: CallOptions = {},
): Promise<Response> {
  const request = new Request<unknown, IncomingRequestCfProperties>(`${API}${path}`, {
    method,
    headers: { 'CF-Connecting-IP': address(), ...options.headers },
    ...(body === undefined
      ? {}
      : {
          body:
            typeof body === 'string' || body instanceof Uint8Array ? body : JSON.stringify(body),
        }),
  });
  const ctx = createExecutionContext();
  const response = await worker.fetch(request, { ...env, ...options.env }, ctx);
  await waitOnExecutionContext(ctx);
  return response;
}

/** A reply's JSON as a record of fields. */
export async function fields(response: Response): Promise<Record<string, unknown>> {
  return response.json<Record<string, unknown>>();
}

/** What an accepted solve is answered with. */
export interface Accepted {
  id: string;
  moves: number;
  durationMs: number;
  timed: boolean;
  rank: number;
  total: number;
  editToken: string;
}

/** A start token of the test challenge (or of what `body` names). */
export async function startToken(body?: unknown, options?: CallOptions): Promise<string> {
  const { TEST } = await import('./records.ts');
  const reply = await call(
    'POST',
    '/v1/start',
    body ?? { challenge: TEST.id, puzzle: TEST.puzzle },
    options,
  );
  if (reply.status !== 200) {
    throw new Error(`start: ${String(reply.status)} ${await reply.text()}`);
  }
  return (await reply.json<{ token: string }>()).token;
}

// when the last solve was accepted here
let lastAccepted = 0;

/**
 * A record sent and accepted: the reply's fields. Sent a millisecond or
 * more after the solve accepted before it, so the solves of a test rank in
 * the order they were accepted (equal moves rank by when they were made,
 * and two of one millisecond by their ids, which are random).
 */
export async function accept(record: SolveRecord, options?: CallOptions): Promise<Accepted> {
  while (Date.now() <= lastAccepted) {
    await new Promise((resolve) => setTimeout(resolve, 1));
  }
  const reply = await call('POST', '/v1/solves', record, options);
  lastAccepted = Date.now();
  if (reply.status !== 201) {
    throw new Error(`not accepted: ${String(reply.status)} ${await reply.text()}`);
  }
  return reply.json<Accepted>();
}

/** A rate limiter that lets everything through, or nothing. */
export function limiter(success: boolean): RateLimit {
  return { limit: () => Promise.resolve({ success }) };
}
