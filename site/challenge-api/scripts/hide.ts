// SPDX-License-Identifier: GPL-3.0-or-later
//
// Hides a solve's name on the live leaderboard, or shows it again
// (docs/CHALLENGE-PLAN.md, "Names": moderation is by hand): `just
// challenge-hide <id> [--show]`. A hidden row keeps its place and its
// replay; its name is not given out, and it takes no new name. This is the
// one script here that talks to the Cloudflare account (`wrangler d1
// execute --remote`, as the user logged in): it changes one column of one
// row, and the leaderboards follow within the minute their replies are
// cached.

import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const HERE = fileURLToPath(new URL('..', import.meta.url));
/** A solve's id (src/tokens.ts's ID_PATTERN): nothing else reaches the SQL. */
const ID = /^[0-9a-hjkmnp-tv-z]{26}$/;

function main(argv: readonly string[]): number {
  const [id, flag] = argv;
  if (
    id === undefined ||
    !ID.test(id) ||
    (flag !== undefined && flag !== '--show') ||
    argv.length > 2
  ) {
    console.error('usage: hide <solve id> [--show]');
    return 2;
  }
  const hidden = flag === '--show' ? 0 : 1;
  const sql = `UPDATE solves SET hidden = ${String(hidden)} WHERE id = '${id}' RETURNING id, challenge, name, hidden`;
  const run = spawnSync(
    process.execPath,
    [
      'node_modules/wrangler/bin/wrangler.js',
      'd1',
      'execute',
      'shapelogic-challenge',
      '--remote',
      '--command',
      sql,
    ],
    { cwd: HERE, stdio: 'inherit' },
  );
  return run.status ?? 1;
}

process.exitCode = main(process.argv.slice(2));
