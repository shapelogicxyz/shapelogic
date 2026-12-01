// SPDX-License-Identifier: GPL-3.0-or-later
//
// Times what the Worker does with a record, step by step: the body's bytes
// read as text, the text parsed and checked, the record verified, the
// path's hash, and the record written again without its token. With
// `gzip`, also what gzipping the record would cost (the Worker stores it
// as it is: decision 0052).
// Local workerd's clock runs during a request (production's stands still
// between I/O) but counts whole milliseconds, so one pass is the sum of
// its steps' spans, fair on average over a few isolates. A pass is timed
// from cold (the first in the isolate) and then again and again, each on
// the text parsed anew, as a request would.
//
// The challenge and its problem are the registry's own objects, the ones
// the Worker's warm-up ran on (src/warmup.ts): a problem made up for the
// measurement would be an object the compiled code has not met, and its
// first replay costs about 3 ms more for that alone. So a record that
// should count as accepted is a legal game that ends off the goal: verify
// checks every move and says `not_solved`, and the hash it would then
// take is timed as a step of its own.

import { challengeById, problemOf } from '../../../../web/src/challenge/challenges.ts';
import {
  isRefusal,
  parseRecord,
  pathHash,
  pathOf,
  recordText,
  verify,
} from '../../../../web/src/challenge/solve-format.ts';
import type { SolveRecord } from '../../../../web/src/challenge/solve-format.ts';
import type { Move } from '../../../../web/src/renderer/play/game.ts';

/** What the measuring Worker is sent. */
export interface Job {
  /** The challenge's id; its record limit is `recordLimit` for this job. */
  challenge: string;
  recordLimit: number;
  /** The record as a page would send it. */
  text: string;
  /** What verify must say: a refusal's reason, or `ok`; `bad_record` when the text is no record at all. */
  expect: string;
  /** Whether the Worker would store it (hash, write) or keep it as refused (write). */
  then: 'store' | 'keep' | 'refuse';
  /** Also time the record gzipped, which the Worker does not do. */
  gzip?: boolean;
  /** The passes after the first. */
  passes: number;
  /** Timed as whole requests to the API's handler (worker.ts), under the challenge's own limit. */
  whole?: boolean;
}

/** A job's times, in milliseconds. */
export interface Timings {
  /** The first pass in the isolate. */
  cold: number;
  /** The mean of the passes after it. */
  warm: number;
  /** Each step: its span in the first pass, and its mean in the others. */
  steps: { step: string; cold: number; warm: number }[];
  bytes: number;
  gzipped: number;
}

async function gzip(text: string): Promise<ArrayBuffer> {
  const stream = new Blob([text]).stream().pipeThrough(new CompressionStream('gzip'));
  return new Response(stream).arrayBuffer();
}

/** The steps of a job, timed. */
export async function measure(job: Job): Promise<Timings> {
  const real = challengeById(job.challenge, true);
  const problem = real === undefined ? undefined : problemOf(real);
  if (real === undefined || problem === undefined) {
    throw new Error(`no challenge ${job.challenge}`);
  }
  const challenge = { ...real, recordLimit: job.recordLimit };
  const bytes = new TextEncoder().encode(job.text);
  let text = '';
  let record: SolveRecord | undefined;
  let path: Move[] = [];
  let written = '';
  let gzipped = 0;
  const parsed = (): SolveRecord => {
    if (record === undefined) {
      throw new Error('not parsed');
    }
    return record;
  };
  // `before` is not timed: what the step is given that the Worker would have by then
  const steps: { step: string; before?: () => void; run: () => unknown }[] = [
    {
      step: 'read',
      run: () => {
        text = new TextDecoder('utf-8', { fatal: true, ignoreBOM: false }).decode(bytes);
      },
    },
    {
      step: 'parse',
      run: () => {
        const r = parseRecord(text);
        if (isRefusal(r)) {
          if (job.expect !== 'bad_record') {
            throw new Error(`parse: ${r.detail ?? r.reason}`);
          }
          return;
        }
        record = r;
      },
    },
  ];
  // a body that is no record goes no further
  if (job.expect !== 'bad_record') {
    steps.push({
      step: 'verify',
      run: async () => {
        const v = await verify(parsed(), challenge, problem);
        const got = isRefusal(v) ? v.reason : 'ok';
        if (got !== job.expect) {
          throw new Error(`verify: ${got}, not ${job.expect}`);
        }
      },
    });
  }
  if (job.then === 'store') {
    steps.push({
      step: 'hash',
      before: () => {
        path = pathOf(problem, parsed().log);
      },
      run: () => pathHash(path),
    });
  }
  if (job.then !== 'refuse') {
    steps.push({
      step: 'write',
      run: () => {
        written = recordText(parsed());
      },
    });
  }
  if (job.then === 'store' && job.gzip === true) {
    steps.push({
      step: 'gzip',
      run: async () => {
        gzipped = (await gzip(written)).byteLength;
      },
    });
  }
  const spans = steps.map(() => [] as number[]);
  for (let pass = 0; pass <= job.passes; pass++) {
    for (const [i, s] of steps.entries()) {
      s.before?.();
      const t0 = performance.now();
      await s.run();
      spans[i]?.push(performance.now() - t0);
    }
  }
  const mean = (list: readonly number[]): number =>
    list.length === 0 ? 0 : list.reduce((a, b) => a + b, 0) / list.length;
  const timed = steps.map((s, i) => ({
    step: s.step,
    cold: spans[i]?.[0] ?? 0,
    warm: mean(spans[i]?.slice(1) ?? []),
  }));
  return {
    cold: timed.reduce((n, s) => n + s.cold, 0),
    warm: timed.reduce((n, s) => n + s.warm, 0),
    steps: timed,
    bytes: bytes.byteLength,
    gzipped,
  };
}
