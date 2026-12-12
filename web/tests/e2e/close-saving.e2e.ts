// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Saving dialog (SLIDE-PAUSE-KEEP-WORK-PLAN D.7): Close Now during a
// sliding move pauses the run before the window goes, and the pause keeps
// the work of the move it cut short; while that is written the window
// stays and, once it has taken 2 s, says so: "Saving move N's work to
// disk", the time left, Continue to Wait (the default) and Drop This Move
// and Close Now. Continue to Wait: the dialog closes itself, and the
// window, once the work is written, the search's folder holding it beside
// its state (partial.bin). Drop: the engine is told to keep nothing of the
// move (solve.pause dropMove) and the window goes at once; the engine saves
// the search at its last whole move, with no partial.bin. An OS shutdown
// (powerMonitor's, as macOS and Linux tell it) asks nothing, pauses the
// same way with the dialog in a quit's words, and the app quits once the
// work is written. The apps run the fifteen with two tiles swapped, two
// threads (its moves take seconds from about move 49), with the engine's
// test switch SHAPELOGIC_TEST_SLIDE_FLUSH_MS holding each pause's flush 8
// s (unless a drop or an abort ends it), so that the dialog has seconds to
// be seen in on any machine.

import { existsSync, rmSync, statSync } from 'node:fs';
import { join } from 'node:path';

import { expect, test } from '@playwright/test';
import type { Page } from '@playwright/test';

import type { SolveProgress } from '../../src/engine/api.generated.ts';
import {
  appOf,
  attr,
  BUILT,
  counted,
  ENGINE,
  engineCall,
  launch,
  openFixture,
  readCallLog,
  tmpLog,
  windowCount,
} from './app.ts';
import type { App } from './app.ts';
import { runButton, shownProblem, solverSettled, toSolver } from './solver.ts';

test.skip(ENGINE === null || !BUILT, 'needs the release engine and `npm run build`');

/** The fifteen with two tiles swapped: one start, searched far longer than any test. */
const FIFTEEN = 'sliding/slide_swapped_fifteen.xmpuzzle';

/** The first move that takes seconds with two threads (about 5 s alone). */
const LONG_MOVE = 49;

/** How long the engine holds each pause's flush (its test switch). */
const FLUSH_MS = 8000;

const SAVING = '#savingDlg';

type Move = NonNullable<SolveProgress['slideMove']>;

interface Run {
  a: App;
  page: Page;
  dir: string;
  log: string;
  problem: string;
}

/**
 * The fifteen solving in an app of its own, its pauses' flushes held
 * FLUSH_MS: two threads and 2 GB of search memory, the crash recovery
 * journal an hour away, every move that loses work asked about.
 */
async function solveFifteen(): Promise<Run> {
  const { dir, log } = tmpLog();
  const a = await launch({
    callLog: log,
    autosave: 3600,
    pauseAskAfter: 0,
    env: { SHAPELOGIC_TEST_SLIDE_FLUSH_MS: String(FLUSH_MS) },
  });
  const page = a.page;
  await openFixture(page, FIFTEEN);
  await toSolver(page);
  await engineCall(page, 'settings.set', { threads: 2, searchMemoryGB: 2 });
  await page.click('#slvMode [data-m="dis"]');
  await expect(page.locator('#slvMode .mcard[data-m="dis"]')).toHaveClass(/on/);
  await solverSettled(page);
  await runButton(page, 'start');
  await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
  return { a, page, dir, log, problem: await shownProblem(page) };
}

/** The app closed (unless it quit), its folder removed, after no call of the page was refused. */
async function finish(r: Run): Promise<void> {
  try {
    expect(readCallLog(r.log).filter((c) => counted(c))).toEqual([]);
  } finally {
    await r.a.close();
    rmSync(r.dir, { recursive: true, force: true });
  }
}

/** Waits until the page's move under way is a long one early in its expansion, and gives it. */
async function longMove(page: Page): Promise<Move> {
  const box: { m: Move | null } = { m: null };
  await expect
    .poll(
      async () => {
        const v = await attr(page, '#leftS', 'data-slide-move');
        const m = v === '' ? null : (JSON.parse(v) as Move | null);
        box.m =
          m !== null &&
          !m.made &&
          m.part >= 1 &&
          m.cut &&
          m.level >= LONG_MOVE &&
          m.total > 0 &&
          m.done / m.total <= 0.4
            ? m
            : null;
        return box.m !== null;
      },
      { message: 'a long move expanding', timeout: 200_000, intervals: [100] },
    )
    .toBe(true);
  if (box.m === null) {
    throw new Error('no long move');
  }
  return box.m;
}

/** The run's search folder, as the engine names it. */
async function searchFolder(r: Run): Promise<string> {
  const f = await engineCall<{ folders: string[] }>(r.page, 'solve.searchFolders', {
    problem: r.problem,
  });
  const folder = f.folders[0];
  if (folder === undefined) {
    throw new Error('no search folder');
  }
  return folder;
}

/** The native question about a page that does not take its close, counted and answered Cancel. */
async function countNativeAsks(page: Page): Promise<() => Promise<number>> {
  await appOf(page).evaluate(({ dialog }) => {
    const g = globalThis as unknown as { boxes: number };
    g.boxes = 0;
    dialog.showMessageBox = () => {
      g.boxes++;
      return Promise.resolve({ response: 0, checkboxChecked: false });
    };
  });
  return () => appOf(page).evaluate(() => (globalThis as unknown as { boxes: number }).boxes);
}

/**
 * The window closed as its close button closes it, Close Now answered on
 * move `level` and Don't Save after it (a solve makes the puzzle unsaved).
 */
async function closeNow(page: Page, level: number): Promise<void> {
  const win = await appOf(page).browserWindow(page);
  await win.evaluate((w: Electron.BrowserWindow) => {
    w.close();
  });
  const q = page.locator('#moveEndClose');
  await expect(q).toBeVisible();
  await expect(q).toContainText(`is solving, on move ${String(level)}, which has run for`);
  await q.locator('[data-x="now"]').click();
  await page.locator('#closeAsk [data-x="drop"]').click();
}

/** The Saving dialog shown, in a close's or a quit's words: the move it names (from `from` on). */
async function savingShown(page: Page, verb: 'Close' | 'Quit', from: number): Promise<number> {
  const d = page.locator(SAVING);
  await expect(d).toBeVisible({ timeout: 30_000 });
  const title = (await d.locator('h3').textContent()) ?? '';
  const m = /^Saving move (\d+)’s work to disk$/.exec(title);
  expect(m, title).not.toBeNull();
  const move = Number(m?.[1]);
  expect(move).toBeGreaterThanOrEqual(from);
  await expect(d.locator('[data-x]')).toHaveText([
    'Continue to Wait',
    `Drop This Move and ${verb} Now`,
  ]);
  await expect(d.locator('[data-x="wait"]')).toBeFocused();
  await expect(d.locator('[data-saving-left]')).toHaveText(
    /^(About \d+:\d\d left\.|Taking longer than estimated\.|Its time left is not known yet\.)$/,
  );
  return move;
}

test('Close Now during a sliding move: the Saving dialog shows while the move’s work is written, Continue to Wait keeps it, and it closes itself with the window, the work kept', async () => {
  test.setTimeout(400_000);
  const r = await solveFifteen();
  const page = r.page;
  try {
    const boxes = await countNativeAsks(page);
    const folder = await searchFolder(r);
    const cut = await longMove(page);
    await closeNow(page, cut.level);
    await savingShown(page, 'Close', cut.level);
    // Continue to Wait: it stays, and so does the window
    await page.locator(`${SAVING} [data-x="wait"]`).click();
    await expect(page.locator(SAVING)).toBeVisible();
    expect(await windowCount(appOf(page))).toBe(1);
    // the work written, the search saved: the dialog and the window gone
    await expect.poll(() => windowCount(appOf(page)), { timeout: 120_000 }).toBe(0);
    expect(existsSync(join(folder, 'state.bin'))).toBe(true);
    expect(existsSync(join(folder, 'partial.bin'))).toBe(true);
    const pauses = readCallLog(r.log).filter((c) => c.method === 'solve.pause');
    expect(pauses).toHaveLength(1);
    expect(await boxes()).toBe(0);
  } finally {
    await finish(r);
  }
});

test('Close Now during a sliding move, then Drop This Move and Close Now: the window goes at once, and the search is saved at its last whole move', async () => {
  test.setTimeout(400_000);
  const r = await solveFifteen();
  const page = r.page;
  try {
    const boxes = await countNativeAsks(page);
    const folder = await searchFolder(r);
    const state = join(folder, 'state.bin');
    const before = existsSync(state) ? statSync(state).mtimeMs : 0;
    const cut = await longMove(page);
    await closeNow(page, cut.level);
    await savingShown(page, 'Close', cut.level);
    await page.locator(`${SAVING} [data-x="drop"]`).click();
    await expect.poll(() => windowCount(appOf(page)), { timeout: 60_000 }).toBe(0);
    // the pause, and the drop asked of it
    expect(readCallLog(r.log).filter((c) => c.method === 'solve.pause')).toHaveLength(2);
    // the engine, ending, saves the search without the move's work
    await expect
      .poll(() => (existsSync(state) ? statSync(state).mtimeMs : 0), { timeout: 120_000 })
      .toBeGreaterThan(before);
    expect(existsSync(join(folder, 'partial.bin'))).toBe(false);
    expect(await boxes()).toBe(0);
  } finally {
    await finish(r);
  }
});

test('an OS shutdown during a sliding move asks nothing: the Saving dialog shows in a quit’s words, and the app quits once the move’s work is written', async () => {
  test.setTimeout(400_000);
  const r = await solveFifteen();
  const page = r.page;
  try {
    const boxes = await countNativeAsks(page);
    const folder = await searchFolder(r);
    const cut = await longMove(page);
    const app = appOf(page);
    const quit = app.waitForEvent('close', { timeout: 180_000 });
    // as Electron tells it on macOS and Linux (powerMonitor), its delay asked
    await app.evaluate(({ powerMonitor }) => {
      powerMonitor.emit('shutdown', { preventDefault: () => undefined });
    });
    await expect(page.locator('#moveEndClose')).toHaveCount(0);
    await expect(page.locator('#closeAsk')).toHaveCount(0);
    await savingShown(page, 'Quit', cut.level);
    expect(await boxes()).toBe(0);
    await quit;
    expect(existsSync(join(folder, 'state.bin'))).toBe(true);
    expect(existsSync(join(folder, 'partial.bin'))).toBe(true);
    expect(readCallLog(r.log).filter((c) => c.method === 'solve.pause')).toHaveLength(1);
  } finally {
    await finish(r);
  }
});
