// SPDX-License-Identifier: GPL-3.0-or-later
//
// The research export (site/challenge-api/scripts/export.ts, `just
// challenge-export`; docs/PLAN_FINISHED/CHALLENGE-PLAN.md, stage 9) run against the
// specs' own API (tools/challenge-api-server.ts: `wrangler dev --local`
// with its state in out-challenge-api/ and three solves of the test
// challenge seeded): the index read from that local D1 with `--local
// --persist-to`, each record fetched through `GET /v1/solves/:id`, and
// `solves.jsonl` and `summary.csv` written for the test challenge. The
// seeds are there in their order with their counted paths and the time of
// each move, the hidden name blank, the CSV a line a solve; a second run
// fetches nothing it has. The submit spec records solves beside this one,
// so the seeds are found by id, and every other line is checked by the
// script itself (its record agrees with the index, its path's hash too).
// No browser: the spec only runs the script.

import { spawnSync } from 'node:child_process';
import { mkdtempSync, readdirSync, readFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';

import { expect, test } from '@playwright/test';

import { challengeById } from '../../src/challenge/challenges.ts';
import { seeds } from '../../tools/challenge-seed.ts';

const WEB = resolve(import.meta.dirname, '../..');
const API_DIR = resolve(WEB, '../site/challenge-api');
/** The specs' API (playwright.challenge.config.ts's API_PORT) and its state. */
const API = 'http://localhost:4792';
const STATE = resolve(WEB, 'out-challenge-api');

const TEST = challengeById('test-nested', true);

// the export of the test challenge into `out`: its exit code and what it printed
function exportTo(out: string): { status: number | null; stdout: string; stderr: string } {
  const run = spawnSync(
    process.execPath,
    [
      'scripts/export.ts',
      'test-nested',
      '--local',
      '--persist-to',
      STATE,
      '--api',
      API,
      '--out',
      out,
    ],
    {
      cwd: API_DIR,
      encoding: 'utf8',
      env: { ...process.env, WRANGLER_SEND_METRICS: 'false', CI: '1' },
    },
  );
  return { status: run.status, stdout: run.stdout, stderr: run.stderr };
}

test('the export writes the seeded solves with their paths, ranks and blank hidden name', async () => {
  test.setTimeout(90_000);
  expect(TEST).toBeDefined();
  const out = mkdtempSync(join(tmpdir(), 'sl-challenge-export-'));
  try {
    const first = exportTo(out);
    expect(first.stderr).not.toContain('not exported');
    expect(first.status).toBe(0);
    const dir = join(out, 'test-nested', TEST?.puzzle ?? '');
    expect(readdirSync(dir).sort()).toEqual(['solves.jsonl', 'summary.csv']);

    const lines = readFileSync(join(dir, 'solves.jsonl'), 'utf8')
      .trim()
      .split('\n')
      .map((l) => JSON.parse(l) as Record<string, unknown>);
    const seeded = await seeds();
    const byId = new Map(lines.map((l) => [l.id, l]));
    const found = seeded.map((s) => byId.get(s.id));
    // in the leaderboard's order: by moves, then the date (Ada, Dan, the hidden name)
    const ranks = found.map((l) => Number(l?.rank));
    expect([...ranks].sort((a, b) => a - b)).toEqual([ranks[1], ranks[2], ranks[0]]);
    for (const [k, s] of seeded.entries()) {
      const l = found[k];
      expect(l).toMatchObject({
        challenge: 'test-nested',
        puzzle: TEST?.puzzle,
        name: s.hidden ? '' : s.name,
        moves: s.moves,
        actions: s.actions,
        durationMs: s.durationMs,
        timed: s.timed,
        created: s.created,
        date: new Date(s.created).toISOString(),
        app: s.record.app,
        format: 'shapelogic-challenge-solve',
        version: 1,
        log: s.record.log,
        t: s.record.t,
      });
      // a seed's log is its counted path, a move an action
      expect(l?.path).toEqual(s.record.log);
      expect(l?.pathT).toEqual(s.record.t);
    }
    expect(JSON.stringify(lines)).not.toContain('"Cy"');
    // every line a solve of the leaderboard, in rank order
    expect(lines.map((l) => l.rank)).toEqual(lines.map((_, i) => i + 1));
    for (const l of lines) {
      expect((l.path as unknown[]).length).toBe(l.moves);
      expect((l.pathT as unknown[]).length).toBe(l.moves);
    }

    const csv = readFileSync(join(dir, 'summary.csv'), 'utf8').split('\r\n');
    expect(csv[0]).toBe('rank,id,name,moves,actions,duration_ms,timed,date,app');
    expect(csv.at(-1)).toBe('');
    expect(csv.length).toBe(lines.length + 2);
    const ada = seeded.find((s) => s.name === 'Ada');
    const cy = seeded.find((s) => s.hidden);
    expect(csv).toContain(
      `${String(byId.get(ada?.id)?.rank)},${String(ada?.id)},Ada,5,5,4000,true,2026-12-01T12:00:00.000Z,0.0.0+seed`,
    );
    expect(csv).toContain(
      `${String(byId.get(cy?.id)?.rank)},${String(cy?.id)},,5,5,3000,true,2026-12-01T12:02:00.000Z,0.0.0+seed`,
    );

    // run again: every record it has is kept, none fetched again
    const second = exportTo(out);
    expect(second.status).toBe(0);
    expect(second.stdout).toMatch(/: \d+ solves \(\d+ fetched, \d+ kept from before\)/);
    // only solves the submit spec made between the two runs are fetched
    const kept = /fetched, (\d+) kept/.exec(second.stdout)?.[1];
    expect(Number(kept)).toBe(lines.length);
  } finally {
    rmSync(out, { recursive: true, force: true });
  }
});

test('the export refuses what it cannot do', () => {
  const run = spawnSync(process.execPath, ['scripts/export.ts', 'test-nested', '--api', API], {
    cwd: API_DIR,
    encoding: 'utf8',
  });
  // the test challenge only from a local D1: nothing reaches the account
  expect(run.status).toBe(2);
  expect(run.stderr).toContain('the test challenge only with --local');
  // (the test challenge named here too, so this can never reach the live database)
  const bad = spawnSync(
    process.execPath,
    ['scripts/export.ts', 'test-nested', '--persist-to', STATE],
    {
      cwd: API_DIR,
      encoding: 'utf8',
    },
  );
  expect(bad.status).toBe(2);
  expect(bad.stderr).toContain('add --local');
});
