// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge API (site/challenge-api, docs/PLAN_FINISHED/CHALLENGE-PLAN.md) for the
// challenge page's specs (playwright.challenge.config.ts's webServer): its
// state in a scratch folder emptied first (out-challenge-api/, git-ignored),
// the schema applied there and three solves of the test challenge put in
// for the leaderboard's spec (challenge-seed.ts), then `wrangler dev
// --local` on a port of its own with the switches production never sets
// (the test challenge, local pages) and a throwaway secret, as
// site/challenge-api/README.md's "Run it locally" shows. The variables are an env file in the scratch folder
// (`--env-file`), so a developer's own site/challenge-api/.dev.vars is
// neither read nor written. Nothing reaches a Cloudflare account. Runs
// until it is stopped; wrangler stops with it.
//
//   node tools/challenge-api-server.ts [port]     (default 4792)

import { spawn, spawnSync } from 'node:child_process';
import { existsSync, mkdirSync, rmSync, writeFileSync } from 'node:fs';
import { createServer } from 'node:net';
import { resolve } from 'node:path';

import { seed } from './challenge-seed.ts';

const WEB = resolve(import.meta.dirname, '..');
const API = resolve(WEB, '../site/challenge-api');
const WRANGLER = resolve(API, 'node_modules/wrangler/bin/wrangler.js');
/** The API's state: D1 and R2 as workerd keeps them, new for each run. */
const STATE = resolve(WEB, 'out-challenge-api');

/** The API's variables for the specs: the test challenge, pages on localhost, a throwaway secret. */
const VARS = [
  'ALLOW_TEST_CHALLENGE=1',
  'ALLOW_LOCAL_ORIGIN=1',
  'TOKEN_SECRET=challenge-page-specs-only-secret',
];

/** The port the specs' page calls (playwright.challenge.config.ts's API_PORT). */
const DEFAULT_PORT = 4792;

// a port no one listens on, for wrangler's inspector (9229 may be taken by another wrangler)
function freePort(): Promise<number> {
  return new Promise((done, fail) => {
    const server = createServer();
    server.once('error', fail);
    server.listen(0, '127.0.0.1', () => {
      const address = server.address();
      server.close(() => {
        done(typeof address === 'object' && address !== null ? address.port : 0);
      });
    });
  });
}

async function main(): Promise<void> {
  const port = Number(process.argv[2] ?? DEFAULT_PORT);
  if (!existsSync(WRANGLER)) {
    throw new Error('site/challenge-api has no packages: run `just challenge-api-install`');
  }
  rmSync(STATE, { recursive: true, force: true });
  mkdirSync(STATE, { recursive: true });
  const vars = resolve(STATE, 'vars.env');
  writeFileSync(vars, `${VARS.join('\n')}\n`);
  const env = { ...process.env, WRANGLER_SEND_METRICS: 'false', CI: '1' };
  const migrate = spawnSync(
    process.execPath,
    [
      WRANGLER,
      'd1',
      'migrations',
      'apply',
      'shapelogic-challenge',
      '--local',
      '--persist-to',
      STATE,
    ],
    { cwd: API, env, stdio: 'inherit' },
  );
  if (migrate.status !== 0) {
    throw new Error('the schema could not be applied');
  }
  await seed(STATE);
  const child = spawn(
    process.execPath,
    [
      WRANGLER,
      'dev',
      '--local',
      '--persist-to',
      STATE,
      '--port',
      String(port),
      '--inspector-port',
      String(await freePort()),
      '--show-interactive-dev-session=false',
      '--env-file',
      vars,
    ],
    { cwd: API, env, stdio: 'inherit' },
  );
  const stop = (): void => {
    child.kill('SIGTERM');
  };
  process.on('SIGTERM', stop);
  process.on('SIGINT', stop);
  child.on('exit', (code) => {
    process.exit(code ?? 0);
  });
}

await main();
