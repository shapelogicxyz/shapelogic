// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge's solves for research (docs/CHALLENGE-PLAN.md, stage 9):
// `just challenge-export [challenge…]`. Reads the leaderboard index from D1
// (`wrangler d1 execute --json`, as the user logged in), fetches each
// record through the public `GET /v1/solves/:id` (no key needed), and
// writes, for each challenge and puzzle version, `solves.jsonl` (each
// record with its counted path, the time of each of its moves and its
// rank) and `summary.csv` (a line a solve), hidden names blank
// (scripts/export-data.ts; README.md's "Research export" says what each
// field is and the license). Records never change, so a record already in
// the export folder is taken from there and not fetched again: a second
// run asks the API only for the solves made since.
//
// The live API stands behind the zone's rate limiting rule (10 requests in
// 10 seconds from one address) and its own (120 reads a minute), so the
// records are fetched one at a time, 1.5 s apart, and a 429 is waited out.
// `--local` reads a local D1 instead (`wrangler dev --local`'s, or the
// state `--persist-to` names) and the API of `just challenge-api-dev`
// (http://localhost:8787, or `--api`), without waiting; nothing then
// reaches the Cloudflare account.
//
//   node scripts/export.ts [challenge…] [--local [--persist-to <state>]] [--api <origin>]
//                          [--out <folder>] [--pace <ms>]
//
// With no challenge named, every challenge of the registry (the test
// challenge only with --local, and only when named). Relative paths are
// from this folder (site/challenge-api), as the recipe runs it; `--out`
// is `export/` by default (git-ignored).

import { spawnSync } from 'node:child_process';
import { existsSync, mkdirSync, readFileSync, renameSync, writeFileSync } from 'node:fs';
import { resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { parseArgs } from 'node:util';

import { CHALLENGES, challengeById, snapshotOf } from '../../../web/src/challenge/challenges.ts';
import type { Challenge } from '../../../web/src/challenge/challenges.ts';
import { storedSolveOf } from '../../../web/src/challenge/stored-solve.ts';
import type { StoredSolve } from '../../../web/src/challenge/stored-solve.ts';
import {
  exportLine,
  indexRowsOf,
  indexSql,
  solvesJsonl,
  summaryCsv,
  timedPathOf,
} from './export-data.ts';
import type { ExportLine, IndexRow } from './export-data.ts';

const HERE = fileURLToPath(new URL('..', import.meta.url));
const WRANGLER = resolve(HERE, 'node_modules/wrangler/bin/wrangler.js');

/** The live API, and `just challenge-api-dev`'s. */
const LIVE_API = 'https://api.shapelogic.xyz';
const LOCAL_API = 'http://localhost:8787';
/** Time between two record reads of the live API: the zone's rule lets 10 through in 10 s. */
const LIVE_PACE_MS = 1500;
/** How often a read answered 429 is tried again, and the wait when it does not say. */
const TRIES = 6;
const RETRY_AFTER_S = 10;

const USAGE =
  'usage: export [challenge…] [--local [--persist-to <state>]] [--api <origin>] [--out <folder>] [--pace <ms>]';

interface Options {
  challenges: Challenge[];
  local: boolean;
  persistTo: string | undefined;
  api: string;
  out: string;
  paceMs: number;
}

function optionsOf(argv: readonly string[]): Options {
  const { values, positionals } = parseArgs({
    args: [...argv],
    allowPositionals: true,
    options: {
      local: { type: 'boolean', default: false },
      'persist-to': { type: 'string' },
      api: { type: 'string' },
      out: { type: 'string', default: 'export' },
      pace: { type: 'string' },
    },
  });
  const local = values.local;
  if (values['persist-to'] !== undefined && !local) {
    throw new Error('--persist-to is for a local D1: add --local');
  }
  const challenges = (
    positionals.length > 0
      ? positionals
      : CHALLENGES.filter((c) => c.test !== true).map((c) => c.id)
  ).map((id) => {
    const c = challengeById(id, local);
    if (c === undefined) {
      throw new Error(
        `no challenge ${id}${local ? '' : ' (the test challenge only with --local)'}`,
      );
    }
    return c;
  });
  const api = new URL(values.api ?? (local ? LOCAL_API : LIVE_API)).origin;
  const paceMs = Number(values.pace ?? (local ? 0 : LIVE_PACE_MS));
  if (!Number.isSafeInteger(paceMs) || paceMs < 0) {
    throw new Error('--pace is a whole number of milliseconds');
  }
  return {
    challenges,
    local,
    persistTo: values['persist-to'] === undefined ? undefined : resolve(values['persist-to']),
    api,
    out: resolve(values.out),
    paceMs,
  };
}

// the index's rows, from D1 by wrangler: the live database, or a local one
function readIndex(o: Options): IndexRow[] {
  const where = o.local
    ? ['--local', ...(o.persistTo === undefined ? [] : ['--persist-to', o.persistTo])]
    : ['--remote'];
  const sql = indexSql(o.challenges.map((c) => c.id));
  const run = spawnSync(
    process.execPath,
    [WRANGLER, 'd1', 'execute', 'shapelogic-challenge', ...where, '--json', '--command', sql],
    {
      cwd: HERE,
      env: { ...process.env, WRANGLER_SEND_METRICS: 'false' },
      encoding: 'utf8',
      maxBuffer: 256 * 1024 * 1024,
      stdio: ['ignore', 'pipe', 'inherit'],
    },
  );
  if (run.status !== 0) {
    throw new Error('wrangler d1 execute failed');
  }
  return indexRowsOf(JSON.parse(run.stdout));
}

const sleep = (ms: number): Promise<void> =>
  new Promise((done) => {
    setTimeout(done, ms);
  });

// a stored record through the API, a 429 waited out
async function fetchStored(api: string, id: string): Promise<StoredSolve> {
  for (let attempt = 1; ; attempt++) {
    const reply = await fetch(`${api}/v1/solves/${id}`, {
      headers: { Accept: 'application/json' },
    });
    if (reply.status === 429 && attempt < TRIES) {
      const after = Number(reply.headers.get('Retry-After') ?? RETRY_AFTER_S);
      await reply.body?.cancel();
      await sleep(1000 * (Number.isFinite(after) && after > 0 ? after : RETRY_AFTER_S));
      continue;
    }
    if (reply.status !== 200) {
      throw new Error(`${id}: the API answered ${String(reply.status)}`);
    }
    const stored = storedSolveOf((await reply.json()) as Record<string, unknown>);
    if (stored === null) {
      throw new Error(`${id}: the API's reply is no stored solve`);
    }
    return stored;
  }
}

// the records of an earlier export of a version, by id, read back as the API gives them
function keptRecords(file: string): Map<string, StoredSolve> {
  const kept = new Map<string, StoredSolve>();
  if (!existsSync(file)) {
    return kept;
  }
  for (const text of readFileSync(file, 'utf8').split('\n')) {
    if (text.trim() === '') {
      continue;
    }
    const l = JSON.parse(text) as Partial<ExportLine>;
    const stored = storedSolveOf({
      format: l.format,
      version: l.version,
      challenge: l.challenge,
      puzzle: l.puzzle,
      app: l.app,
      log: l.log,
      t: l.t,
      id: l.id,
      moves: l.moves,
      durationMs: l.durationMs,
      timed: l.timed,
      created: l.created,
      name: '',
    });
    if (stored !== null) {
      kept.set(stored.id, stored);
    }
  }
  return kept;
}

// a file written whole or not at all
function writeWhole(file: string, text: string): void {
  writeFileSync(`${file}.part`, text);
  renameSync(`${file}.part`, file);
}

async function main(argv: readonly string[]): Promise<number> {
  let o: Options;
  try {
    o = optionsOf(argv);
  } catch (e) {
    console.error(`${(e as Error).message}\n${USAGE}`);
    return 2;
  }
  if (!existsSync(WRANGLER)) {
    console.error('no packages here: run `just challenge-api-install`');
    return 1;
  }
  const rows = readIndex(o);
  const versions = new Map<string, IndexRow[]>();
  for (const row of rows) {
    const key = `${row.challenge}/${row.puzzle}`;
    versions.set(key, [...(versions.get(key) ?? []), row]);
  }
  const problems: string[] = [];
  let fetches = 0;
  for (const c of o.challenges) {
    if (![...versions.keys()].some((k) => k.startsWith(`${c.id}/`))) {
      console.log(`${c.id}: no solves`);
    }
  }
  for (const [key, list] of versions) {
    const first = list[0];
    const challenge = first === undefined ? undefined : challengeById(first.challenge, true);
    const problem =
      first === undefined || challenge === undefined
        ? undefined
        : snapshotOf(first.puzzle)?.problems.find((p) => p.uid === challenge.problemUid);
    if (problem === undefined) {
      problems.push(`${key}: no snapshot of this puzzle version in the registry`);
      continue;
    }
    const dir = resolve(o.out, key);
    mkdirSync(dir, { recursive: true });
    const jsonl = resolve(dir, 'solves.jsonl');
    const kept = keptRecords(jsonl);
    const lines: ExportLine[] = [];
    let fetched = 0;
    let reused = 0;
    for (const [i, row] of list.entries()) {
      try {
        let stored = kept.get(row.id);
        if (stored !== undefined) {
          reused++;
        } else {
          if (fetches > 0 && o.paceMs > 0) {
            await sleep(o.paceMs);
          }
          fetches++;
          fetched++;
          stored = await fetchStored(o.api, row.id);
        }
        const timed = timedPathOf(problem, stored.record.log, stored.record.t);
        lines.push(await exportLine(row, i + 1, stored, timed));
      } catch (e) {
        problems.push((e as Error).message);
      }
    }
    writeWhole(jsonl, solvesJsonl(lines));
    writeWhole(resolve(dir, 'summary.csv'), summaryCsv(lines));
    console.log(
      `${key}: ${String(lines.length)} solves (${String(fetched)} fetched, ${String(reused)} kept from before) in ${dir}`,
    );
  }
  for (const p of problems) {
    console.error(`not exported: ${p}`);
  }
  return problems.length > 0 ? 1 : 0;
}

process.exitCode = await main(process.argv.slice(2));
