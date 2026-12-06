// SPDX-License-Identifier: GPL-3.0-or-later
//
// A challenge's puzzle file (docs/PLAN_FINISHED/CHALLENGE-PLAN.md, stage 1): a copy of a
// puzzle with everything a solve saved in it thrown away, through the
// release engine, so the bytes are the engine's own save. Each problem's
// solve goes (solve.abort for one a file left paused, solve.reset for one
// with results: the state, counts, times, the levels' times, the
// assembler's position, the pending work, the solutions), the document is
// saved and opened again, so a problem without a uid gets the one the
// engine gives it (decision 0044), and is saved with document.save
// (gzip, as the app saves). With --nested-slides, every problem's stored
// rules turn nested slides on (for a fixture saved without them). The
// result is checked before it is written, and an existing file is never
// replaced: a shipped puzzle version is never edited.
//
//   node tools/challenge-puzzle.ts <source> <out> [--nested-slides]
//
// Run once for heart8-v1 (from the user's tmp/Abe.1 to 8 Heart.xmpuzzle of
// 2026-12-01) and for the test challenge (slide_relaxed_heart.xmpuzzle with
// --nested-slides); kept for the next version. The engine runs with search
// folders of the run's own (withEngine): aborting a paused problem may
// delete its saved search, and must never reach the user's.

import { existsSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { gunzipSync } from 'node:zlib';

import { fromBase64, toBase64 } from '../src/engine/base64.ts';
import type { EngineClient } from '../src/engine/client.ts';
import { problemUids, SnapshotError, withEngine } from './challenge-snapshot.ts';

/** What a cleaned file must not hold any more: a solve's traces. */
const TRACES = [
  /<problem(?=[\s>/])[^>]*\s(?:assemblies|solutions|time|timeMs|searched|searchDepth|triedApart|slideGrid|slideLevelMs)="/,
  /<problem(?=[\s>/])[^>]*\sstate="[^0]/,
  /<assembler[\s>]/,
  /<pending[\s>]/,
  /<solutions(?:WithRotations)?[\s>]/,
];

/** Why a cleaned file's XML is not clean, or null. */
export function notClean(xml: string): string | null {
  for (const t of TRACES) {
    const m = t.exec(xml);
    if (m !== null) {
      return `it still holds ${m[0].slice(0, 60)}`;
    }
  }
  return null;
}

/** The open document's problems with their solves thrown away and, when asked, nested slides on. */
async function clean(client: EngineClient, nestedSlides: boolean): Promise<void> {
  for (const p of (await client.call('problem.list')).problems) {
    if (p.state === 'solving') {
      await client.call('solve.abort', { problem: p.id });
    } else if (p.state !== 'unsolved' || p.saved > 0) {
      await client.call('solve.reset', { problem: p.id });
    }
    if (nestedSlides) {
      const { solverSettings } = await client.call('problem.get', { problem: p.id });
      await client.call('problem.setSolverSettings', {
        problem: p.id,
        settings: { ...solverSettings, nestedSlides: true },
      });
    }
  }
}

/** The cleaned file's bytes (gzip, as document.save writes them). */
export async function cleanPuzzle(bytes: Uint8Array, nestedSlides: boolean): Promise<Uint8Array> {
  return withEngine(async (client) => {
    await client.call('document.openBytes', { data: toBase64(bytes) });
    await clean(client, nestedSlides);
    // opened again from its own save: a problem read without a uid gets one
    const once = (await client.call('document.saveBytes')).data;
    await client.call('document.openBytes', { data: once });
    const uids = await problemUids(client);
    if (new Set(uids).size !== uids.length) {
      throw new SnapshotError('two problems have one uid');
    }
    const dir = mkdtempSync(join(tmpdir(), 'sl-challenge-puzzle-'));
    try {
      const path = join(dir, 'puzzle.xmpuzzle');
      await client.call('document.save', { path });
      const out = readFileSync(path);
      const xml = new TextDecoder().decode(gunzipSync(out));
      const why = notClean(xml);
      if (why !== null) {
        throw new SnapshotError(`the cleaned file is not clean: ${why}`);
      }
      if (
        xml !== new TextDecoder().decode(fromBase64((await client.call('document.saveBytes')).data))
      ) {
        throw new SnapshotError('the saved file is not the document');
      }
      return new Uint8Array(out);
    } finally {
      rmSync(dir, { recursive: true, force: true });
    }
  });
}

async function main(argv: readonly string[]): Promise<number> {
  const nested = argv.includes('--nested-slides');
  const [source, out] = argv.filter((a) => !a.startsWith('--'));
  if (source === undefined || out === undefined) {
    console.error('usage: challenge-puzzle <source> <out> [--nested-slides]');
    return 2;
  }
  if (existsSync(resolve(out))) {
    console.error(`challenge-puzzle: ${out} exists: a shipped puzzle version is never edited`);
    return 1;
  }
  const bytes = await cleanPuzzle(readFileSync(resolve(source)), nested);
  writeFileSync(resolve(out), bytes);
  console.log(`challenge-puzzle: wrote ${out} (${String(bytes.length)} bytes)`);
  return 0;
}

if (process.argv[1] !== undefined && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  main(process.argv.slice(2)).then(
    (code) => {
      process.exitCode = code;
    },
    (e: unknown) => {
      console.error(`challenge-puzzle: ${e instanceof Error ? e.message : String(e)}`);
      process.exitCode = 1;
    },
  );
}
