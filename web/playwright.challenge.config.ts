// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge page's specs (tests/challenge/*.spec.ts, docs/CHALLENGE-PLAN.md):
// `just challenge-e2e`. Google Chrome (Playwright's `chrome` channel, as
// tools/build-demo.ts --check) over a --test build of the page
// (out-challenge-test/, the test challenge in its registry) served by Vite's
// static preview server on a port of its own.

import { defineConfig } from '@playwright/test';

/** The preview server's port: not the dev server's 5173 nor wrangler's 8787. */
const PORT = 4791;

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
  webServer: {
    command: `node tools/build-challenge.ts --test && npx vite preview -c challenge.vite.config.ts --port ${String(PORT)} --strictPort`,
    env: { SL_CHALLENGE_TEST: '1' },
    url: `http://localhost:${String(PORT)}/challenge/play/`,
    reuseExistingServer: false,
    timeout: 60_000,
  },
});
