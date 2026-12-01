// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge page stays a page that only plays (docs/CHALLENGE-PLAN.md,
// stage 4): the import graph from its entry (tools/inputs-hash.ts's
// importGraph, the one the build's manifest lists) reaches none of the
// app's shell, Solver, documents, views or engine, and no package; and the
// built page (site/public/challenge/play/, `just challenge-build`) is
// within its size budget, with a CSP that connects to the API only and
// runs no WebAssembly.

import { readdirSync, readFileSync } from 'node:fs';
import { resolve } from 'node:path';
import { gzipSync } from 'node:zlib';

import { describe, expect, it } from 'vitest';

import { CHALLENGE_ENTRY, importGraph } from '../../../tools/inputs-hash.ts';

const ROOT = resolve(import.meta.dirname, '../../../..');
const BUILT = resolve(ROOT, 'site/public/challenge/play');

/** What the page must not import (from the repository's root). */
const FORBIDDEN = [
  'web/src/renderer/shell/app.ts',
  'web/src/renderer/shell/prefs.ts',
  'web/src/renderer/shell/theme.ts',
  'web/src/renderer/play/sliding.ts',
  'web/src/renderer/play/workspace.ts',
  'web/src/renderer/solver/',
  'web/src/renderer/puzzle/',
  'web/src/renderer/entities/',
  'web/src/renderer/explore/',
  'web/src/renderer/view3d/',
  'web/src/renderer/export/',
  'web/src/renderer/state/',
  'web/src/engine/',
  'web/src/demo/',
  'web/src/main/',
  'web/src/preload/',
];

/** The page's scripts, gzipped, at most (the plan's 150 KB, confirmed lower in stage 4: about 17 KB then). */
const BUDGET_GZIP = 50 * 1024;

describe('the challenge page', () => {
  const graph = importGraph(ROOT, CHALLENGE_ENTRY);

  it('imports none of the app beyond the board and its helpers', () => {
    expect(graph).toContain('web/src/renderer/play/board.ts');
    expect(graph).toContain('web/src/challenge/rules/play.ts');
    const bad = graph.filter((f) => FORBIDDEN.some((x) => f === x || f.startsWith(x)));
    expect(bad).toEqual([]);
  });

  it('imports no package', () => {
    expect(graph.filter((f) => !f.startsWith('web/src/'))).toEqual([]);
  });

  it('is built within its size budget', () => {
    const scripts = readdirSync(resolve(BUILT, 'assets')).filter((f) => f.endsWith('.js'));
    expect(scripts.length).toBeGreaterThan(0);
    const size = scripts.reduce(
      (n, f) => n + gzipSync(readFileSync(resolve(BUILT, 'assets', f))).length,
      0,
    );
    expect(size).toBeLessThan(BUDGET_GZIP);
  });

  it('connects to the API only and runs no WebAssembly', () => {
    const html = readFileSync(resolve(BUILT, 'index.html'), 'utf8');
    const csp = /http-equiv="Content-Security-Policy"\s+content="([^"]*)"/.exec(html)?.[1] ?? '';
    expect(csp).toContain('connect-src https://api.shapelogic.xyz;');
    expect(csp).toContain("script-src 'self';");
    expect(csp).not.toContain('wasm-unsafe-eval');
    expect(html).toContain('src="/challenge/play/assets/');
  });
});
