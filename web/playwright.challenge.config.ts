// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge page's specs (tests/challenge/*.spec.ts, docs/PLAN_FINISHED/CHALLENGE-PLAN.md):
// `just challenge-e2e`. Google Chrome (Playwright's `chrome` channel, as
// tools/build-demo.ts --check) over a --test build of the page
// (out-challenge-test/, the test challenge in its registry) served by Vite's
// static preview server on a port of its own (with the leaderboard spec's
// page beside it), and the challenge API (tools/challenge-api-server.ts:
// `wrangler dev --local` with a scratch state, the test challenge allowed,
// three solves of it seeded) on another, which that build calls.

import { defineConfig } from '@playwright/test';

/** The preview server's port: not the dev server's 5180 nor wrangler's 8787. */
const PORT = 4791;

/** The specs' API's port: not `just challenge-api-dev`'s 8787 either. */
export const API_PORT = 4792;

export default defineConfig({
  testDir: 'tests/challenge',
  testMatch: '**/*.spec.ts',
  fullyParallel: true,
  workers: 2,
  retries: 0,
  timeout: 60_000,
  use: {
    channel: 'chrome',
    baseURL: `http://localhost:${String(PORT)}`,
    actionTimeout: 15_000,
  },
  expect: { timeout: 10_000 },
  reporter: [['list']],
  webServer: [
    {
      // the leaderboard spec's page is served beside the build's (tests/challenge/leaderboard.html)
      command: `node tools/build-challenge.ts --test && node -e "require('fs').copyFileSync('tests/challenge/leaderboard.html', 'out-challenge-test/leaderboard.html')" && npx vite preview -c challenge.vite.config.ts --port ${String(PORT)} --strictPort`,
      env: { SL_CHALLENGE_TEST: '1', SL_CHALLENGE_API: `http://localhost:${String(API_PORT)}` },
      url: `http://localhost:${String(PORT)}/challenge/play/`,
      reuseExistingServer: false,
      timeout: 60_000,
    },
    {
      command: `node tools/challenge-api-server.ts ${String(API_PORT)}`,
      url: `http://localhost:${String(API_PORT)}/v1/health`,
      reuseExistingServer: false,
      timeout: 90_000,
      stdout: 'ignore',
    },
  ],
});
