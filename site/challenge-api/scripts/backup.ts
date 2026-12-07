// SPDX-License-Identifier: GPL-3.0-or-later
//
// A backup of the challenge's production data (README.md, "Backups"):
// `just challenge-backup [label]`, taken before any change to it. It writes
// <out>/shapelogic-challenge/<UTC time>[-label]/ with
//
//   d1.sql         the whole D1 database (`wrangler d1 export --remote`)
//   records/       every solve's record from R2, under its bucket key
//                  (records/solves/<challenge>/<puzzle>/<id>.json), so one
//                  is put back with `wrangler r2 object put
//                  shapelogic-challenge/<its path under records/>`
//   manifest.json  when, the label, the counts, and D1's Time Travel
//                  bookmark at the start
//
// It only reads (as the user logged in to wrangler). R2 keeps no deleted
// object and Time Travel goes back 30 days at most, so this folder is the
// only copy that lasts. A record the index names but R2 lacks is listed in
// the manifest and the script exits with 1; the folder is kept.

import { spawnSync } from 'node:child_process';
import { mkdirSync, writeFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const HERE = fileURLToPath(new URL('..', import.meta.url));
const DATABASE = 'shapelogic-challenge';
const BUCKET = 'shapelogic-challenge';
/** A label goes into a folder's name: nothing else. */
const LABEL = /^[a-z0-9][a-z0-9-]{0,47}$/;
/** What the index may hold in a key's parts (ids, challenge ids, puzzle versions). */
const PART = /^[a-z0-9-]+$/;

interface Run {
  status: number;
  stdout: string;
}

function wrangler(args: readonly string[], quiet = false): Run {
  const run = spawnSync(process.execPath, ['node_modules/wrangler/bin/wrangler.js', ...args], {
    cwd: HERE,
    encoding: 'utf8',
    stdio: ['ignore', 'pipe', quiet ? 'pipe' : 'inherit'],
    maxBuffer: 256 * 1024 * 1024,
  });
  return { status: run.status ?? 1, stdout: run.stdout };
}

/** `wrangler d1 execute --json`'s rows: its output is a list of results, after any banner. */
function rowsOf(stdout: string): Record<string, unknown>[] {
  const parsed: unknown = JSON.parse(stdout.slice(stdout.indexOf('[')));
  if (!Array.isArray(parsed)) {
    throw new Error('wrangler d1 execute gave no list');
  }
  const first: unknown = parsed[0];
  if (typeof first !== 'object' || first === null || !('results' in first)) {
    throw new Error('wrangler d1 execute gave no results');
  }
  const { results } = first;
  if (!Array.isArray(results)) {
    throw new Error('wrangler d1 execute gave no rows');
  }
  return results as Record<string, unknown>[];
}

/** 2026-12-07_085600Z: sorts by time, and a folder's name may hold it. */
function stamp(at: Date): string {
  return `${at.toISOString().slice(0, 19).replace('T', '_').replaceAll(':', '')}Z`;
}

function main(argv: readonly string[]): number {
  let out: string | undefined;
  let label: string | undefined;
  for (let i = 0; i < argv.length; i++) {
    const a = argv[i];
    if (a === '--out') {
      out = argv[++i];
    } else if (a !== undefined && label === undefined && LABEL.test(a)) {
      label = a;
    } else {
      out = undefined;
      break;
    }
  }
  if (out === undefined) {
    console.error('usage: backup --out <folder> [label: a-z, 0-9 and -]');
    return 2;
  }
  const made = new Date();
  const folder = resolve(
    out,
    DATABASE,
    label === undefined ? stamp(made) : `${stamp(made)}-${label}`,
  );
  mkdirSync(join(folder, 'records'), { recursive: true });
  console.log(`backup into ${folder}`);

  const travel = wrangler(['d1', 'time-travel', 'info', DATABASE], true);
  const bookmark = /bookmark is '([^']+)'/.exec(travel.stdout)?.[1] ?? null;

  const dump = wrangler(['d1', 'export', DATABASE, '--remote', '--output', join(folder, 'd1.sql')]);
  if (dump.status !== 0) {
    console.error('wrangler d1 export failed');
    return 1;
  }

  const index = wrangler(
    [
      'd1',
      'execute',
      DATABASE,
      '--remote',
      '--json',
      '--command',
      'SELECT challenge, puzzle, id FROM solves ORDER BY id',
    ],
    true,
  );
  if (index.status !== 0) {
    console.error('wrangler d1 execute failed');
    return 1;
  }
  const keys = rowsOf(index.stdout).map((r) => {
    const parts = [r.challenge, r.puzzle, r.id];
    if (!parts.every((p): p is string => typeof p === 'string' && PART.test(p))) {
      throw new Error(`a row of an unexpected shape: ${JSON.stringify(r)}`);
    }
    return `solves/${parts.join('/')}.json`;
  });

  const missing: string[] = [];
  keys.forEach((key, i) => {
    const file = join(folder, 'records', key);
    mkdirSync(dirname(file), { recursive: true });
    const got = wrangler(
      ['r2', 'object', 'get', `${BUCKET}/${key}`, '--remote', '--file', file],
      true,
    );
    if (got.status !== 0) {
      missing.push(key);
    }
    process.stdout.write(`\rrecords ${String(i + 1)} of ${String(keys.length)}`);
  });
  if (keys.length > 0) {
    process.stdout.write('\n');
  }

  writeFileSync(
    join(folder, 'manifest.json'),
    `${JSON.stringify(
      {
        database: DATABASE,
        bucket: BUCKET,
        made: made.toISOString(),
        label: label ?? null,
        bookmark,
        solves: keys.length,
        records: keys.length - missing.length,
        missing,
      },
      null,
      2,
    )}\n`,
  );
  console.log(
    `${String(keys.length)} solves, ${String(keys.length - missing.length)} records; bookmark ${bookmark ?? 'unknown'}`,
  );
  if (missing.length > 0) {
    console.error(`records missing from R2: ${missing.join(', ')}`);
    return 1;
  }
  return 0;
}

process.exitCode = main(process.argv.slice(2));
