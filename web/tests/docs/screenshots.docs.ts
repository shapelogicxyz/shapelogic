// SPDX-License-Identifier: GPL-3.0-or-later
//
// The screenshots of the user guide (site/src/content/docs): the app at the
// e2e tests' window size, a fixture opened, each workspace shown and a
// solve run, written to site/src/assets/screens. Not a test of the app:
// run it when the UI changes (`just docs-screenshots`) and commit the PNGs
// the guide shows.

import { mkdirSync } from 'node:fs';
import { basename, resolve } from 'node:path';

import { expect, test } from '@playwright/test';
import type { Page } from '@playwright/test';

import {
  BUILT,
  command,
  continueDropped,
  docOf,
  ENGINE,
  engineCall,
  FIXTURES,
  launch,
  openFixture,
  ROOT,
  settle,
} from '../e2e/app.ts';
import { runButton, runEnded, toSolver } from '../e2e/solver.ts';

test.skip(ENGINE === null || !BUILT, 'needs the release engine and `npm run build`');

const OUT = resolve(ROOT, 'site/src/assets/screens');
const FIXTURE = process.env.DOCS_FIXTURE ?? 'CubeInCage.xmpuzzle';

async function shot(page: Page, name: string): Promise<void> {
  await settle(page);
  await page.screenshot({ path: resolve(OUT, `${name}.png`) });
}

test('the guide screenshots', async () => {
  mkdirSync(OUT, { recursive: true });
  const app = await launch({ scale: 2 });
  const { page } = app;
  try {
    await openFixture(page, FIXTURE);
    await shot(page, 'entities');

    await page.keyboard.press('Control+2');
    await expect(page.locator('#stage')).toHaveAttribute('data-tab', 'puzzle');
    await shot(page, 'puzzle');

    await toSolver(page);
    await shot(page, 'solver-ready');
    await runButton(page, 'start');
    await runEnded(page, 'finished');
    await shot(page, 'solver-done');
  } finally {
    await app.close();
  }
});

/** Opens a fixture in a folder of tests/data/puzzles (openFixture takes top-level names only). */
async function openNested(page: Page, name: string): Promise<void> {
  const before = await page.locator('#stage').getAttribute('data-generation');
  await command(page, { cmd: 'openPath', path: resolve(FIXTURES, name) });
  await expect(page.locator('#stage')).not.toHaveAttribute('data-generation', before ?? '');
  await expect(page.locator('#fname')).toHaveText(basename(name));
  await settle(page);
}

for (const [kind, fixture] of [
  ['sliding', 'sliding/slide_klotski.xmpuzzle'],
  ['stacking', 'stacking/stack_hanoi_3.xmpuzzle'],
] as const) {
  test(`the ${kind} screenshots`, async () => {
    mkdirSync(OUT, { recursive: true });
    const app = await launch({ scale: 2 });
    const { page } = app;
    try {
      await openNested(page, fixture);
      await shot(page, `${kind}-entities`);
      await page.keyboard.press('Control+2');
      await expect(page.locator('#stage')).toHaveAttribute('data-tab', 'puzzle');
      await shot(page, `${kind}-puzzle`);
      await toSolver(page);
      await runButton(page, 'start');
      await runEnded(page, 'finished');
      await shot(page, `${kind}-solver`);
    } finally {
      await app.close();
    }
  });
}

// a Tilted Square puzzle (decision 0045): Triple Play, its board with Tilt &
// tolerance, a piece on the turned grid, the Puzzle workspace, and the
// Solver showing its assembly (the file holds it solved)
test('the tilted screenshots', async () => {
  mkdirSync(OUT, { recursive: true });
  const app = await launch({ scale: 2 });
  const { page } = app;
  try {
    await openNested(page, 'tilted/TriplePlay.xmpuzzle');
    await shot(page, 'tilted-entities');
    const piece = page.locator('#shapeList .row').first();
    await piece.locator('.chip').click();
    await expect(piece).toHaveClass(/\bsel\b/);
    await shot(page, 'tilted-piece');
    await page.keyboard.press('Control+2');
    await expect(page.locator('#stage')).toHaveAttribute('data-tab', 'puzzle');
    await shot(page, 'tilted-puzzle');
    await toSolver(page);
    await page.click('#slvList .lrow[data-i="0"]');
    await shot(page, 'tilted-solver');
  } finally {
    await app.close();
  }
});

// every placement of a tilted tray (stage G): Triple Play's pieces with the
// walls on the other diagonal, where the best placement takes no pieces:
// the Solver's Try every placement has counted the assemblies on each board
test('the tilted placements screenshot', async () => {
  mkdirSync(OUT, { recursive: true });
  const app = await launch({ scale: 2 });
  const { page } = app;
  try {
    await openNested(page, 'tilted/OtherDiagonal.xmpuzzle');
    await toSolver(page);
    await page.click('#slvSel [data-tryplaces]');
    await expect(page.locator('#placementsDlg [data-plc="sum"]')).toHaveText(
      '1 of 6 placements takes the pieces',
    );
    await expect(page.locator('#placementsDlg .plc-row .plc-pic svg')).toHaveCount(6);
    await shot(page, 'tilted-placements');
  } finally {
    await app.close();
  }
});

// the other tilts (decision 0056): Triple Play's second problem with its
// tray set to 1 down 2 over and solved, the 1:3 tab chosen and its one
// assembly drawn at that tilt
test('the tilted other tilts screenshot', async () => {
  mkdirSync(OUT, { recursive: true });
  const app = await launch({ scale: 2 });
  const { page } = app;
  try {
    await openNested(page, 'tilted/TriplePlay.xmpuzzle');
    await toSolver(page);
    const problem = (await docOf(page)).problems[1]?.id ?? '';
    await page.click(`#slvProbs .row[data-id="${problem}"]`);
    await engineCall(page, 'tray.set', { tray: { over: 2, down: 1 } });
    // the tray's change drops both problems' solutions: the notice says so
    await continueDropped(page);
    await settle(page);
    await runButton(page, 'start');
    await runEnded(page, 'finished');
    await page.click('#slvTiltTabs [data-tilt="1:3"]');
    await page.click('#slvList .lrow[data-i="0"]');
    await expect(page.locator('#vp')).toHaveAttribute('data-tray-turn', '18.43');
    await shot(page, 'tilted-other-tilts');
  } finally {
    await app.close();
  }
});
