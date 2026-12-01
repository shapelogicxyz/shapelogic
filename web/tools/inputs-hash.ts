// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the website's demo and its challenge page are built from, and a
// hash of it: the builds (tools/build-demo.ts, tools/build-challenge.ts)
// write it into their manifests, and the site's tests
// (site/tests/demo.test.mjs and challenge.test.mjs, which import this
// file) compare the working tree's with it, so a page older than the code
// it shows fails there (cleanup item 12.11: the hash was written in both).
// The challenge page's inputs are the files its entry's imports reach
// (importGraph), so a change to the app that the page does not use leaves
// it current. Node only; erasable syntax, so Node runs it by stripping its
// types.

import { createHash } from 'node:crypto';
import { execFileSync } from 'node:child_process';
import { existsSync, readFileSync } from 'node:fs';
import { dirname, relative, resolve } from 'node:path';

/**
 * What the demo is built from (paths from the repository's root, git
 * pathspecs): the challenge page is no part of it, so a change there asks
 * for no Emscripten build.
 */
export const DEMO_INPUTS = [
  'CMakeLists.txt',
  'CMakePresets.json',
  'cmake',
  'core',
  'engine',
  'api',
  'web/src',
  ':(exclude)web/src/challenge',
  'web/demo.vite.config.ts',
  'web/package-lock.json',
  'site/public/examples/demo',
];

/** A hash of the files under the inputs (tracked or not yet, never ignored), as they are in the working tree. */
export function inputsHash(root: string, inputs: readonly string[]): string {
  const files = execFileSync(
    'git',
    ['ls-files', '-z', '--cached', '--others', '--exclude-standard', '--', ...inputs],
    { cwd: root },
  )
    .toString('utf8')
    .split('\0')
    .filter((f) => f !== '')
    .sort();
  const h = createHash('sha256');
  for (const f of files) {
    const path = resolve(root, f);
    if (!existsSync(path)) {
      continue;
    }
    h.update(f);
    h.update('\0');
    h.update(readFileSync(path));
    h.update('\0');
  }
  return h.digest('hex');
}

/** The challenge page's entry, from the repository's root. */
export const CHALLENGE_ENTRY = 'web/src/challenge/main.ts';

/** The leaderboards' script (the site's /challenge/ pages), the build's other entry. */
export const BOARDS_ENTRY = 'web/src/challenge/boards.ts';

/** What the challenge page is built from besides the files its entry's imports reach. */
export const CHALLENGE_INPUTS = [
  'web/src/challenge/index.html',
  'web/challenge.vite.config.ts',
  'web/tools/build-challenge.ts',
  'web/package-lock.json',
];

// an import's or re-export's module, not a type's: `import x from '…'`,
// `import '…'`, `export { x } from '…'`, over several lines too
const IMPORT = /^(?:import|export)\s+(type\s+)?(?:[^'";]*?\s+from\s+)?['"]([^'"]+)['"]/gm;

/**
 * The files a module's imports reach (it included), from the repository's
 * root, sorted: every relative import followed (stylesheets and JSON too),
 * those of types only left out (the build drops them). A bare import (a
 * package) is listed as it is written.
 */
export function importGraph(root: string, entry: string): string[] {
  const seen = new Set<string>();
  const todo = [entry];
  for (let f = todo.pop(); f !== undefined; f = todo.pop()) {
    if (seen.has(f)) {
      continue;
    }
    seen.add(f);
    if (!f.endsWith('.ts')) {
      continue;
    }
    const text = readFileSync(resolve(root, f), 'utf8');
    for (const m of text.matchAll(IMPORT)) {
      const spec = m[2] ?? '';
      if (m[1] !== undefined) {
        continue;
      }
      todo.push(
        spec.startsWith('.')
          ? relative(root, resolve(root, dirname(f), spec))
              .split('\\')
              .join('/')
          : spec,
      );
    }
  }
  return [...seen].sort();
}

/** What the challenge page is built from: CHALLENGE_INPUTS and its two entries' import graphs. */
export function challengeInputs(root: string): string[] {
  const graph = new Set([
    ...importGraph(root, CHALLENGE_ENTRY),
    ...importGraph(root, BOARDS_ENTRY),
  ]);
  return [...CHALLENGE_INPUTS, ...[...graph].sort()];
}
