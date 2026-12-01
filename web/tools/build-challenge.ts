// SPDX-License-Identifier: GPL-3.0-or-later
//
// Builds the website's challenge page (docs/CHALLENGE-PLAN.md, stage 4)
// with challenge.vite.config.ts into site/public/challenge/play/ (served
// at /challenge/play/?c=<id>), then manifest.json beside it: the version,
// what the page is built from (inputs-hash.ts's challengeInputs: the files
// its entry's imports reach) and their hash, so that the site's test
// (site/tests/challenge.test.mjs) can tell a page older than its code.
// The page's version for the solve record is the project's and the hash's
// first 12 digits.
//
//   node tools/build-challenge.ts [--test]     (npm run challenge; just challenge-build)
//
// --test adds the test challenge to the registry, points the page at the
// local API and writes to out-challenge-test/ (the specs' build) instead.

import { writeFileSync } from 'node:fs';
import { resolve } from 'node:path';

import { build } from 'vite';

import { CHALLENGE_OUT, CHALLENGE_TEST_OUT } from '../challenge.vite.config.ts';
import { challengeInputs, inputsHash } from './inputs-hash.ts';
import { projectVersion } from './project-version.ts';

const WEB = resolve(import.meta.dirname, '..');
const ROOT = resolve(WEB, '..');

async function main(): Promise<void> {
  const test = process.argv.slice(2).includes('--test');
  const inputs = challengeInputs(ROOT);
  const hash = inputsHash(ROOT, inputs);
  const version = projectVersion(ROOT);
  process.env.SL_CHALLENGE_TEST = test ? '1' : '0';
  process.env.SL_CHALLENGE_APP = `${version}+${hash.slice(0, 12)}`;
  await build({ configFile: resolve(WEB, 'challenge.vite.config.ts'), logLevel: 'warn' });
  const out = test ? CHALLENGE_TEST_OUT : CHALLENGE_OUT;
  const manifest = { version, test, inputs, hash };
  writeFileSync(resolve(out, 'manifest.json'), `${JSON.stringify(manifest, null, 2)}\n`);
  console.log(`built the challenge page in ${out} (${process.env.SL_CHALLENGE_APP})`);
}

await main();
