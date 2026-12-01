// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the tests import from `cloudflare:workers`: `env`, the Worker's
// bindings and the migrations vitest.config.ts reads for test/setup.ts,
// and `exports`, whose `default` is the Worker under test (src/index.ts).

import type { D1Migration } from 'cloudflare:test';

import type { Env as WorkerEnv } from '../src/env.ts';

declare global {
  namespace Cloudflare {
    interface Env extends WorkerEnv {
      TEST_MIGRATIONS: D1Migration[];
    }
    interface GlobalProps {
      mainModule: typeof import('../src/index.ts');
    }
  }
}
