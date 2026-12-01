// SPDX-License-Identifier: GPL-3.0-or-later
//
// The measuring Worker (`npm run cpu`, scripts/cpu.ts): bundled and run by
// `wrangler dev --local` as the API's Worker is, in an isolate warmed up
// the same way (src/index.ts imports src/warmup.ts), so the code is timed
// as production runs it. It is sent a job and answers with its times; it
// is never deployed (test/cpu/wrangler.jsonc has no route).
//
// A job is timed step by step (measure.ts), or as a whole request through
// the API's own handler with bindings that answer at once from memory, so
// the time is the handler's work and not a wait for D1 or R2.

import type { Env } from '../../src/env.ts';
import api from '../../src/index.ts';

import { measure } from './measure.ts';
import type { Job, Timings } from './measure.ts';

// a D1 database that holds nothing: a count is 0, a row is not there, a write is taken
function emptyDatabase(): D1Database {
  const result = (sql: string): D1Result =>
    ({ success: true, meta: {}, results: sql.includes('COUNT(') ? [{ n: 0 }] : [] }) as D1Result;
  const statement = (sql: string): D1PreparedStatement => {
    const s = {
      sql,
      bind: () => s,
      first: () => Promise.resolve(sql.includes('COUNT(') ? 0 : null),
      run: () => Promise.resolve(result(sql)),
      all: () => Promise.resolve(result(sql)),
    };
    return s as unknown as D1PreparedStatement;
  };
  return {
    prepare: statement,
    batch: (statements: (D1PreparedStatement & { sql?: string })[]) =>
      Promise.resolve(statements.map((s) => result(s.sql ?? ''))),
  } as unknown as D1Database;
}

const ENV: Env = {
  DB: emptyDatabase(),
  RECORDS: {
    put: () => Promise.resolve(null),
    delete: () => Promise.resolve(),
  } as unknown as R2Bucket,
  SUBMIT_LIMIT: { limit: () => Promise.resolve({ success: true }) },
  START_LIMIT: { limit: () => Promise.resolve({ success: true }) },
  READ_LIMIT: { limit: () => Promise.resolve({ success: true }) },
  ALLOWED_ORIGIN: 'https://shapelogic.xyz',
  TOKEN_SECRET: 'a secret of the measurement only',
  ALLOW_TEST_CHALLENGE: '1',
};

// a job as whole requests to the API's handler: the reply, and what it left to waitUntil
async function handled(job: Job, url: string): Promise<Timings> {
  const reply: number[] = [];
  const after: number[] = [];
  const bytes = new TextEncoder().encode(job.text);
  for (let pass = 0; pass <= job.passes; pass++) {
    const waiting: Promise<unknown>[] = [];
    const ctx = {
      waitUntil: (p: Promise<unknown>) => void waiting.push(p),
      passThroughOnException: () => undefined,
    } as unknown as ExecutionContext;
    const request = new Request<unknown, IncomingRequestCfProperties>(new URL('/v1/solves', url), {
      method: 'POST',
      body: bytes,
      headers: { Origin: ENV.ALLOWED_ORIGIN, 'CF-Connecting-IP': '198.51.100.1' },
    });
    const t0 = performance.now();
    const response = await api.fetch(request, ENV, ctx);
    const said = await response.text();
    const t1 = performance.now();
    await Promise.all(waiting);
    const t2 = performance.now();
    const expected = job.expect === 'ok' ? 201 : 422;
    if (response.status !== expected || (expected === 422 && !said.includes(job.expect))) {
      throw new Error(`the handler: ${String(response.status)} ${said}`);
    }
    reply.push(t1 - t0);
    after.push(t2 - t1);
  }
  const mean = (list: readonly number[]): number =>
    list.length === 0 ? 0 : list.reduce((a, b) => a + b, 0) / list.length;
  const steps = [
    { step: 'reply', cold: reply[0] ?? 0, warm: mean(reply.slice(1)) },
    { step: 'after', cold: after[0] ?? 0, warm: mean(after.slice(1)) },
  ];
  return {
    cold: steps.reduce((n, s) => n + s.cold, 0),
    warm: steps.reduce((n, s) => n + s.warm, 0),
    steps,
    bytes: bytes.byteLength,
    gzipped: 0,
  };
}

export default {
  async fetch(request): Promise<Response> {
    if (request.method !== 'POST') {
      return new Response('ready');
    }
    const job = await request.json<Job>();
    return Response.json(job.whole ? await handled(job, request.url) : await measure(job));
  },
} satisfies ExportedHandler;
