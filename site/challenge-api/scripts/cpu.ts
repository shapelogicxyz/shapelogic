// SPDX-License-Identifier: GPL-3.0-or-later
//
// How much CPU the Worker's work on a record takes, in workerd
// (docs/CHALLENGE-PLAN.md, stage 5; `npm run cpu`): the free plan gives a
// request 10 ms. The longest logs the format allows (test/cpu/cases.ts)
// are sent to the measuring Worker (test/cpu/worker.ts), which `wrangler
// dev --local` bundles and runs as it does the API's. Each record is timed
// from cold in a few isolates of their own (a Worker that is rarely called
// starts cold, so that is the number that must fit), then warm.
//
//   node scripts/cpu.ts [entries] [case] [--gzip]
//
// `entries` is the log's length (MAX_LOG when left out); `case`, a part of
// a case's name, times only the cases named so; `--gzip` also times the
// record gzipped, which the Worker does not do (decision 0052 says why). Nothing here
// reaches the Cloudflare account. The numbers are this machine's: a
// Cloudflare server's core is slower, so read them against a budget well
// under 10 ms (README.md, "CPU").

import { spawn } from 'node:child_process';
import type { ChildProcess } from 'node:child_process';
import { createServer } from 'node:net';
import { fileURLToPath } from 'node:url';

import { challengeById } from '../../../web/src/challenge/challenges.ts';
import { MAX_BODY_BYTES, MAX_LOG } from '../../../web/src/challenge/solve-format.ts';

import { overLimit, padded, tooLong, walked } from '../test/cpu/cases.ts';
import type { Case } from '../test/cpu/cases.ts';
import type { Job, Timings } from '../test/cpu/measure.ts';

const HERE = fileURLToPath(new URL('..', import.meta.url));
/** The isolates each record is timed in. */
const ISOLATES = 5;
/** The passes after the first, in each isolate. */
const PASSES = 20;

// a port nothing listens on
async function freePort(): Promise<number> {
  return new Promise((resolve, reject) => {
    const server = createServer();
    server.once('error', reject);
    server.listen(0, '127.0.0.1', () => {
      const address = server.address();
      server.close(() => {
        resolve(typeof address === 'object' && address !== null ? address.port : 0);
      });
    });
  });
}

// the measuring Worker in a new workerd, once it answers
async function startWorker(): Promise<{ url: string; child: ChildProcess }> {
  const port = await freePort();
  const inspector = await freePort();
  const child = spawn(
    process.execPath,
    [
      'node_modules/wrangler/bin/wrangler.js',
      'dev',
      '--local',
      '--config',
      'test/cpu/wrangler.jsonc',
      '--ip',
      '127.0.0.1',
      '--port',
      String(port),
      '--inspector-port',
      String(inspector),
      '--show-interactive-dev-session=false',
    ],
    { cwd: HERE, stdio: 'ignore', env: { ...process.env, WRANGLER_SEND_METRICS: 'false' } },
  );
  const url = `http://127.0.0.1:${String(port)}/`;
  for (let tries = 0; tries < 200; tries++) {
    try {
      if ((await fetch(url)).ok) {
        return { url, child };
      }
    } catch {
      // not listening yet
    }
    await new Promise((r) => setTimeout(r, 100));
  }
  child.kill();
  throw new Error('wrangler dev did not start');
}

async function stop(child: ChildProcess): Promise<void> {
  await new Promise<void>((resolve) => {
    child.once('exit', () => {
      resolve();
    });
    child.kill();
  });
}

// a case's times in one new isolate
async function timed(c: Case, passes: number, whole: boolean, gzip: boolean): Promise<Timings> {
  const { url, child } = await startWorker();
  try {
    const job: Job = {
      challenge: c.challenge.id,
      recordLimit: c.challenge.recordLimit,
      text: c.text,
      expect: c.expect,
      then: c.then,
      passes,
      whole,
      gzip,
    };
    const reply = await fetch(url, { method: 'POST', body: JSON.stringify(job) });
    if (!reply.ok) {
      throw new Error(`${c.name}: ${await reply.text()}`);
    }
    return (await reply.json()) as Timings;
  } finally {
    await stop(child);
  }
}

async function main(args: readonly string[]): Promise<number> {
  const gzip = args.includes('--gzip');
  const argv = args.filter((a) => a !== '--gzip');
  const entries = argv[0] === undefined ? MAX_LOG : Number(argv[0]);
  if (!Number.isInteger(entries) || entries < 40) {
    console.error('usage: cpu [entries] [case] [--gzip]');
    return 2;
  }
  // a walk no longer than the log has room for (every move with one action of filler at least)
  const moves = Math.min(1000, Math.floor(entries / 2));
  const cases: Case[] = [
    walked(moves, entries, 'there-and-back'),
    walked(moves, entries, 'undo-redo'),
    walked(moves, entries, 'mixed'),
    walked(moves, entries, 'there-and-back', false, 'heart8-b3'),
    padded(entries, 'there-and-back'),
    padded(entries, 'restart'),
    walked(moves, entries, 'there-and-back', true),
    // only a log longer than the record limit can be all moves and over it
    ...(entries > 1000 ? [overLimit(entries)] : []),
    tooLong(MAX_BODY_BYTES),
  ].filter((c) => argv[1] === undefined || c.name.includes(argv[1]));
  const ms = (n: number): string => n.toFixed(2);
  const mean = (list: readonly number[]): number => list.reduce((a, b) => a + b, 0) / list.length;
  console.log(
    `log entries: ${String(entries)}; each record in ${String(ISOLATES)} new isolates: the first pass (cold), then ${String(PASSES)} more (warm)`,
  );
  let worst = 0;
  for (const c of cases) {
    console.log(`${c.name} (verify: ${c.expect}; then: ${c.then})`);
    // step by step, then as whole requests where the handler takes the record as it is (the
    // challenge's own record limit)
    const real = c.challenge.recordLimit === challengeById(c.challenge.id, true)?.recordLimit;
    for (const whole of real ? [false, true] : [false]) {
      const runs: Timings[] = [];
      for (let run = 0; run < ISOLATES; run++) {
        runs.push(await timed(c, PASSES, whole, gzip));
      }
      const cold = runs.map((r) => r.cold);
      const steps = (runs[0]?.steps ?? []).map((s, i) => {
        const of = (key: 'cold' | 'warm'): number => mean(runs.map((r) => r.steps[i]?.[key] ?? 0));
        return `${s.step} ${ms(of('cold'))}/${ms(of('warm'))}`;
      });
      if (!whole) {
        worst = Math.max(worst, mean(cold));
        const gzipped = runs[0]?.gzipped ?? 0;
        console.log(
          `  ${String(runs[0]?.bytes ?? 0)} bytes${gzipped > 0 ? `, ${String(gzipped)} gzipped` : ''}`,
        );
      }
      console.log(
        `  ${whole ? 'the handler' : 'the steps'}: cold ${ms(mean(cold))} ms (worst ${ms(Math.max(...cold))}), warm ${ms(mean(runs.map((r) => r.warm)))} ms; cold/warm: ${steps.join(', ')}`,
      );
    }
  }
  console.log(`the worst cold mean of the steps: ${ms(worst)} ms`);
  return 0;
}

process.exitCode = await main(process.argv.slice(2));
