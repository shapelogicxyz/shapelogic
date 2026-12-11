// SPDX-License-Identifier: GPL-3.0-or-later
//
// The fixtures as this version saves them, for the tests that drive the
// app (e2e, the guide's screenshots). Most files of tests/data/puzzles are
// BurrTools' own, and a BurrTools file opened by its path is unsaved from
// the open on (its save rewrites it in ShapeLogic's format; decision 0057
// amended 2026-12-10), as is a file opened with something dropped; a file
// with cleanups alone is saved as it opens. A spec that opens a fixture to
// edit it, solve it or look at it wants neither: a clean document, and no
// fixture written. So a run opens copies of them saved by its engine (one
// open and one save each, in a temp folder of the run's own, the folders
// kept), which open with nothing to repair. The specs about what opening a
// file repairs take the files themselves (ORIGINALS), copied where they
// would be written.

import { spawnSync } from 'node:child_process';
import { copyFileSync, mkdirSync, mkdtempSync, readdirSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join, relative, resolve } from 'node:path';

import { ROOT, testEngine } from './engine-path.ts';

/** tests/data/puzzles: the fixtures as the repository holds them. */
export const ORIGINALS = resolve(ROOT, 'tests/data/puzzles');

/** Where useSavedFixtures tells the run's workers its copies are. */
const ENV = 'SHAPELOGIC_TEST_FIXTURES';

/** The fixtures a run opens: its saved copies (useSavedFixtures), else the files themselves. */
export function fixturesRoot(): string {
  const dir = process.env[ENV];
  return dir !== undefined && dir !== '' ? dir : ORIGINALS;
}

/** Every file under `dir`, as paths from it. */
function filesUnder(dir: string): string[] {
  return readdirSync(dir, { recursive: true, withFileTypes: true })
    .filter((e) => e.isFile())
    .map((e) => relative(dir, join(e.parentPath, e.name)))
    .sort();
}

/**
 * Saves a copy of every fixture with the engine the tests run (any other
 * file of the folder is copied as it is) and points the run at the copies,
 * for this process and those it starts (the test workers). Nothing is
 * copied without an engine: the tests skip. The function returned removes
 * the copies. A fixture the engine cannot open or save fails the run.
 */
export function useSavedFixtures(tag: string): () => void {
  const engine = testEngine();
  if (engine === null) {
    return () => undefined;
  }
  const dir = mkdtempSync(join(tmpdir(), `${tag}-fixtures-`));
  const remove = (): void => {
    rmSync(dir, { recursive: true, force: true });
  };
  try {
    const puzzles: string[] = [];
    for (const file of filesUnder(ORIGINALS)) {
      mkdirSync(dirname(join(dir, file)), { recursive: true });
      if (file.endsWith('.xmpuzzle')) {
        puzzles.push(file);
      } else {
        copyFileSync(join(ORIGINALS, file), join(dir, file));
      }
    }
    // one engine for all of them: each opened (call 2k+1), then saved (2k+2)
    const calls = puzzles.flatMap((file, k) => [
      {
        jsonrpc: '2.0',
        id: 2 * k + 1,
        method: 'document.open',
        params: { path: join(ORIGINALS, file) },
      },
      { jsonrpc: '2.0', id: 2 * k + 2, method: 'document.save', params: { path: join(dir, file) } },
    ]);
    const folders = join(dir, '.searches');
    const out = spawnSync(engine, [], {
      input: calls.map((c) => `${JSON.stringify(c)}\n`).join(''),
      encoding: 'utf8',
      maxBuffer: 1 << 30,
      env: {
        ...process.env,
        SHAPELOGIC_SLIDE_DIR: join(folders, 'sliding'),
        SHAPELOGIC_PANEX_DIR: join(folders, 'panex'),
      },
    });
    const failed = new Map<number, string>();
    const answered = new Set<number>();
    for (const line of out.stdout.split('\n')) {
      if (!line.startsWith('{')) {
        continue;
      }
      const reply = JSON.parse(line) as { id?: number; error?: { message: string } };
      if (reply.id === undefined) {
        continue;
      }
      answered.add(reply.id);
      if (reply.error !== undefined) {
        failed.set(reply.id, reply.error.message);
      }
    }
    for (const [k, file] of puzzles.entries()) {
      for (const id of [2 * k + 1, 2 * k + 2]) {
        if (!answered.has(id) || failed.has(id)) {
          throw new Error(
            `the saved copy of ${file} could not be made: ${failed.get(id) ?? `the engine did not answer (${out.stderr.trim().split('\n').pop() ?? ''})`}`,
          );
        }
      }
    }
    rmSync(folders, { recursive: true, force: true });
  } catch (e) {
    remove();
    throw e;
  }
  process.env[ENV] = dir;
  return remove;
}
