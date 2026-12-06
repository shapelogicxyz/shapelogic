// SPDX-License-Identifier: GPL-3.0-or-later
//
// Three recorded solves of the test challenge put straight into a local
// challenge API's D1 and R2 (docs/PLAN_FINISHED/CHALLENGE-PLAN.md, stage 7), for the
// leaderboard's spec (tests/challenge/leaderboard.spec.ts, through
// challenge-api-server.ts) and for trying the pages with `just
// challenge-dev` (`just challenge-seed`). Each is a real 5-move solve of
// `test-nested` (the first three such paths the rules give), verified with
// solve-format.ts's verify, so its row and its record are what the API
// would have stored: its counted path's hash, its moves, its record with
// the server's fields. They tie on moves, and the earlier solve ranks first
// whatever its time: Ada (timed in 4 s), a minute later Dan (untimed in
// 2 s), a minute later a hidden name (timed in 3 s). Nothing reaches a
// Cloudflare account: wrangler's `--local` commands write the scratch
// state given.
//
//   node tools/challenge-seed.ts [state folder]     (default site/challenge-api/.wrangler/state)

import { spawnSync } from 'node:child_process';
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

import { challengeById, problemOf } from '../src/challenge/challenges.ts';
import type { Challenge } from '../src/challenge/challenges.ts';
import { isGoal, reach } from '../src/challenge/rules/play.ts';
import type { RulesMove } from '../src/challenge/rules/play.ts';
import {
  isRefusal,
  moveAction,
  recordText,
  SOLVE_FORMAT,
  SOLVE_VERSION,
  verify,
} from '../src/challenge/solve-format.ts';
import type { SolveRecord } from '../src/challenge/solve-format.ts';
import type { ProblemSnapshot, Xy } from '../src/challenge/snapshot.ts';

const WEB = resolve(import.meta.dirname, '..');
const API = resolve(WEB, '../site/challenge-api');
const WRANGLER = resolve(API, 'node_modules/wrangler/bin/wrangler.js');

/** The seeds' length: within the test challenge's record limit (5), longer than the submit spec's solves (3 and 4 moves). */
const MOVES = 5;

/** One seeded solve: its row and record as the API keeps them. */
export interface Seed {
  id: string;
  /** The name kept; `hidden` rows show Anonymous. */
  name: string;
  hidden: boolean;
  moves: number;
  actions: number;
  durationMs: number;
  timed: boolean;
  created: number;
  pathHash: string;
  record: SolveRecord;
}

/** The seeds' names, times and dates. The leaderboard lists them by date, whatever their times: Ada, Dan, Cy. */
const PLAN = [
  { name: 'Cy', hidden: true, durationMs: 3000, timed: true, minute: 2 },
  { name: 'Ada', hidden: false, durationMs: 4000, timed: true, minute: 0 },
  { name: 'Dan', hidden: false, durationMs: 2000, timed: false, minute: 1 },
] as const;

/** When the seeds were made: 1 December 2026, noon UTC, a minute apart. */
const CREATED = Date.UTC(2026, 11, 1, 12, 0, 0);

// an id as the API makes them (site/challenge-api/src/tokens.ts's newId):
// ten characters of the time, then sixteen; here not random, so a seed is
// the same in every run
function seedId(created: number, k: number): string {
  const alphabet = '0123456789abcdefghjkmnpqrstvwxyz';
  let time = '';
  let ms = created;
  for (let i = 0; i < 10; i++) {
    time = (alphabet[ms % 32] ?? '0') + time;
    ms = Math.floor(ms / 32);
  }
  return `${time}seed${String(k).padStart(12, '0')}`;
}

/**
 * The first `count` solves of `length` moves of a small problem, in a
 * fixed order: every position one move can lead to is found (the rules'
 * reach, a group once), then the paths are walked from the start toward
 * the goal, only through positions near enough to it. No two moves in a
 * row move the same pieces (they would merge into one move).
 */
export function solvesOf(problem: ProblemSnapshot, length: number, count: number): RulesMove[][] {
  const keyOf = (places: readonly Xy[]): string => JSON.stringify(places);
  const start = problem.pieces.map((p): Xy => [p.at[0], p.at[1]]);
  // every position, the moves from it, and the goals
  const edges = new Map<string, { move: RulesMove; to: string }[]>();
  const places = new Map<string, Xy[]>([[keyOf(start), start]]);
  const todo = [start];
  for (let at = todo.pop(); at !== undefined; at = todo.pop()) {
    const out: { move: RulesMove; to: string }[] = [];
    for (let piece = 0; piece < at.length; piece++) {
      for (const g of reach(problem, at, piece)) {
        if (g.movers[0] !== piece) {
          continue;
        }
        for (const stop of g.stops) {
          const next = at.map((c, k): Xy =>
            g.movers.includes(k) ? [c[0] + stop.by[0], c[1] + stop.by[1]] : c,
          );
          const to = keyOf(next);
          if (!places.has(to)) {
            places.set(to, next);
            todo.push(next);
          }
          out.push({ move: { movers: g.movers, by: stop.by }, to });
        }
      }
    }
    edges.set(keyOf(at), out);
  }
  // how far each position is from a goal, moving backward along the moves
  const toGoal = new Map<string, number>();
  let level = [...places.entries()].filter(([, p]) => isGoal(problem, p)).map(([k]) => k);
  for (let d = 0; level.length > 0; d++) {
    for (const k of level) {
      toGoal.set(k, d);
    }
    const reached = new Set(level);
    level = [...edges.entries()]
      .filter(([k, out]) => !toGoal.has(k) && out.some((e) => reached.has(e.to)))
      .map(([k]) => k);
  }
  const found: RulesMove[][] = [];
  const walk = (at: string, path: RulesMove[]): void => {
    if (found.length >= count) {
      return;
    }
    if (path.length === length) {
      if (toGoal.get(at) === 0) {
        found.push([...path]);
      }
      return;
    }
    const last = path.at(-1);
    for (const e of edges.get(at) ?? []) {
      const near = (toGoal.get(e.to) ?? Infinity) <= length - path.length - 1;
      const merges =
        last?.movers.length === e.move.movers.length &&
        last.movers.every((m) => e.move.movers.includes(m));
      if (near && !merges) {
        walk(e.to, [...path, e.move]);
      }
    }
  };
  walk(keyOf(start), []);
  return found;
}

/** The seeds, verified as the API verifies a solve. */
export async function seeds(): Promise<Seed[]> {
  const challenge: Challenge | undefined = challengeById('test-nested', true);
  const problem = challenge === undefined ? undefined : problemOf(challenge);
  if (challenge === undefined || problem === undefined) {
    throw new Error('the registry has no test challenge');
  }
  const paths = solvesOf(problem, MOVES, PLAN.length);
  if (paths.length < PLAN.length) {
    throw new Error(`the test challenge has too few solves of ${String(MOVES)} moves`);
  }
  const out: Seed[] = [];
  for (const [k, plan] of PLAN.entries()) {
    const path = paths[k] ?? [];
    const created = CREATED + plan.minute * 60_000;
    const record: SolveRecord = {
      format: SOLVE_FORMAT,
      version: SOLVE_VERSION,
      challenge: challenge.id,
      puzzle: challenge.puzzle,
      app: '0.0.0+seed',
      log: path.map(moveAction),
      t: path.map((_, i) => Math.round((plan.durationMs * i) / (path.length - 1))),
    };
    const v = await verify(record, challenge, problem);
    if (isRefusal(v)) {
      throw new Error(`seed ${plan.name} refused: ${v.reason} ${v.detail ?? ''}`);
    }
    out.push({
      id: seedId(created, k),
      name: plan.name,
      hidden: plan.hidden,
      moves: v.moves,
      actions: v.actions,
      durationMs: v.durationMs,
      timed: plan.timed,
      created,
      pathHash: v.pathHash,
      record,
    });
  }
  return out;
}

/** The R2 object of a seed: the record and the server's fields, as src/solves.ts writes it. */
export function seedObject(s: Seed): string {
  const added = JSON.stringify({
    id: s.id,
    moves: s.moves,
    durationMs: s.durationMs,
    timed: s.timed,
    created: s.created,
  });
  return `${recordText(s.record).slice(0, -1)},${added.slice(1)}`;
}

const sql = (v: string): string => `'${v.replace(/'/g, "''")}'`;

/**
 * The D1 rows of the seeds, as SQL: each row put in after the one it would
 * replace is deleted (the same id, or the same path), not by `INSERT OR
 * REPLACE`, which takes a row out without its DELETE trigger, and the
 * leaderboard's counts are kept by triggers (migrations/0002_boards.sql).
 */
export function seedSql(list: readonly Seed[]): string {
  return list
    .map(
      (s) =>
        `DELETE FROM solves WHERE id = ${sql(s.id)} OR (challenge = ${sql(s.record.challenge)} AND puzzle = ${sql(s.record.puzzle)} AND path_hash = ${sql(s.pathHash)});\n` +
        `INSERT INTO solves (id, challenge, puzzle, moves, actions, duration_ms, timed, name, hidden, path_hash, nonce, app, format, created) VALUES (${[
          sql(s.id),
          sql(s.record.challenge),
          sql(s.record.puzzle),
          String(s.moves),
          String(s.actions),
          String(s.durationMs),
          s.timed ? '1' : '0',
          sql(s.name),
          s.hidden ? '1' : '0',
          sql(s.pathHash),
          'NULL',
          sql(s.record.app),
          String(SOLVE_VERSION),
          String(s.created),
        ].join(', ')});`,
    )
    .join('\n');
}

// one wrangler command in the API's folder, all local
function wrangler(args: readonly string[]): void {
  const r = spawnSync(process.execPath, [WRANGLER, ...args], {
    cwd: API,
    env: { ...process.env, WRANGLER_SEND_METRICS: 'false', CI: '1' },
    stdio: ['ignore', 'ignore', 'inherit'],
  });
  if (r.status !== 0) {
    throw new Error(`wrangler ${args.slice(0, 3).join(' ')} failed`);
  }
}

/** Puts the seeds into the local state at `state` (its schema applied already). */
export async function seed(state: string): Promise<Seed[]> {
  const list = await seeds();
  const dir = mkdtempSync(join(tmpdir(), 'sl-challenge-seed-'));
  try {
    const file = join(dir, 'seed.sql');
    writeFileSync(file, `${seedSql(list)}\n`);
    wrangler([
      'd1',
      'execute',
      'shapelogic-challenge',
      '--local',
      '--persist-to',
      state,
      '--file',
      file,
    ]);
    for (const s of list) {
      const body = join(dir, `${s.id}.json`);
      writeFileSync(body, seedObject(s));
      const key = `solves/${s.record.challenge}/${s.record.puzzle}/${s.id}.json`;
      wrangler([
        'r2',
        'object',
        'put',
        `shapelogic-challenge/${key}`,
        '--local',
        '--persist-to',
        state,
        '--file',
        body,
        '--content-type',
        'application/json',
      ]);
    }
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
  return list;
}

async function main(argv: readonly string[]): Promise<void> {
  const state = resolve(argv[0] ?? resolve(API, '.wrangler/state'));
  const list = await seed(state);
  for (const s of list) {
    console.log(
      `seeded ${s.id}: ${s.hidden ? `${s.name} (hidden)` : s.name}, ${String(s.moves)} moves, ${String(s.durationMs)} ms${s.timed ? '' : ' untimed'}`,
    );
  }
}

if (process.argv[1] !== undefined && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  await main(process.argv.slice(2));
}
