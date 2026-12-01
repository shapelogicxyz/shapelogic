// SPDX-License-Identifier: GPL-3.0-or-later
//
// Before each test: everything the bindings hold thrown away (the D1
// database, the R2 bucket, the cache), the schema (migrations/) applied
// again, and a client address of the test's own, so no test meets
// another's rows, cached replies or rate limits.

import { applyD1Migrations, reset } from 'cloudflare:test';
import { env } from 'cloudflare:workers';
import { beforeEach } from 'vitest';

import { newClient } from './call.ts';

beforeEach(async () => {
  await reset();
  await applyD1Migrations(env.DB, env.TEST_MIGRATIONS);
  newClient();
});
