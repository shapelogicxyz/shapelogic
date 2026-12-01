// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Worker's tests (test/*.test.ts, `just challenge-api-test`): Vitest
// inside workerd (@cloudflare/vitest-plugin) with the bindings of
// wrangler.jsonc, all local: a D1 database and an R2 bucket of Miniflare's,
// made new for the run. Nothing here reaches the Cloudflare account. Every
// variable a test relies on is set here, so a developer's .dev.vars (read
// by the plugin as wrangler dev reads it) changes no result.

import { fileURLToPath } from 'node:url';

import { cloudflareTest, readD1Migrations } from '@cloudflare/vitest-plugin';
import { defineConfig } from 'vitest/config';

const here = (path: string): string => fileURLToPath(new URL(path, import.meta.url));

export default defineConfig({
  plugins: [
    cloudflareTest(async () => ({
      wrangler: { configPath: here('./wrangler.jsonc') },
      remoteBindings: false,
      miniflare: {
        bindings: {
          TOKEN_SECRET: 'a secret of the tests only',
          ALLOW_TEST_CHALLENGE: '1',
          // production's: pages on localhost may not call the API
          ALLOW_LOCAL_ORIGIN: '0',
          // the schema, applied by test/setup.ts
          TEST_MIGRATIONS: await readD1Migrations(here('./migrations')),
        },
      },
    })),
  ],
  test: {
    include: ['test/**/*.test.ts'],
    setupFiles: ['test/setup.ts'],
  },
});
