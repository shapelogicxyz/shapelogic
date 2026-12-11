// SPDX-License-Identifier: GPL-3.0-or-later
//
// View ▸ Manage Cache and Autosave Files… while a sliding solve runs
// (docs/PLAN_REVIEW/SLIDE-PAUSE-KEEP-WORK-PLAN.md, F.2): the running
// search's line is there from Solve on, marked Solving now, its size
// kept current while the window is open; Delete is Abort and Delete…,
// which asks (Cancel the default), aborts the solve and deletes its
// files; a solve of another window is said to run there, Show Solve
// brings that window to its Solver, and Abort and Delete aborts it there;
// a run that pauses is said in the window's status line, its search
// listed as paused. The fifteen runs with 10 MB of search memory, so its
// search writes its folder within seconds and keeps writing.

import { existsSync, readdirSync } from 'node:fs';
import { join } from 'node:path';

import { expect, test } from '@playwright/test';
import type { Locator, Page } from '@playwright/test';

import { appOf, BUILT, ENGINE, engineCall, launch, menu, nextWindow, openFixture } from './app.ts';
import type { App } from './app.ts';
import { runButton, shownProblem, solverSettled, toSolver } from './solver.ts';

test.skip(ENGINE === null || !BUILT, 'needs the release engine and `npm run build`');

/** The fifteen with two tiles swapped: searched far longer than any test. */
const FIFTEEN = 'sliding/slide_swapped_fifteen.xmpuzzle';

let a: App;

test.beforeEach(async () => {
  // the crash recovery journal an hour away: its save points do not stop the run
  a = await launch({ autosave: 3600 });
});

test.afterEach(async () => {
  await a.close();
});

/** The fifteen open in a window and solved: two threads, 10 MB of search memory. */
async function startFifteen(page: Page): Promise<string> {
  await openFixture(page, FIFTEEN);
  await toSolver(page);
  await engineCall(page, 'settings.set', { threads: 2, searchMemoryGB: 0.01 });
  await page.click('#slvMode [data-m="dis"]');
  await expect(page.locator('#slvMode .mcard[data-m="dis"]')).toHaveClass(/on/);
  await solverSettled(page);
  await runButton(page, 'start');
  await expect(page.locator('#leftS')).toHaveAttribute('data-phase', 'active');
  return shownProblem(page);
}

/** View ▸ Manage Cache and Autosave Files… in this window (the menu goes to the focused one). */
async function openCache(page: Page): Promise<Locator> {
  const w = await appOf(page).browserWindow(page);
  await w.evaluate((win: Electron.BrowserWindow) => {
    win.webContents.send('sl:command', { cmd: 'cacheFiles' });
  });
  const dlg = page.locator('#cacheFiles');
  await expect(dlg).toBeVisible();
  return dlg;
}

/** The search folders in the test's sliding search folder. */
function slideFolders(userData: string): string[] {
  const dir = join(userData, 'sliding');
  return existsSync(dir) ? readdirSync(dir).filter((n) => n.startsWith('slide-')) : [];
}

/** A row's size as the main process listed it. */
const bytesOf = async (row: Locator): Promise<number> =>
  Number(await row.getAttribute('data-bytes'));

test('the running search is listed from Solve on, its size kept current; Abort and Delete aborts it and deletes its files', async () => {
  const { page, userData } = a;
  await startFifteen(page);
  const dlg = await openCache(page);
  // at once, marked running, and selected (the running ones come first)
  const row = dlg.locator('.cf-row[data-state="solving"]');
  await expect(row).toHaveCount(1);
  await expect(row.locator('.cf-st.run')).toHaveText('Solving now');
  await expect(row.locator('.cf-spin')).toHaveCount(1);
  await expect(row).toHaveAttribute('aria-selected', 'true');
  const detail = dlg.locator('.cf-detail');
  await expect(detail.locator('h4')).toHaveText(/^Solving now: slide_swapped_fifteen/);
  await expect(detail.locator('[data-part="about"]')).toContainText(
    'This search is running: its files are being written as it goes',
  );
  await expect(detail.locator('[data-act="show"]')).toHaveText('Show Solve');
  await expect(detail.locator('[data-act="delete"]')).toHaveText('Abort and Delete…');
  // its folder written and growing, with no Refresh: the window updates itself
  await expect.poll(() => bytesOf(row), { timeout: 30_000 }).toBeGreaterThan(0);
  const first = await bytesOf(row);
  await expect.poll(() => bytesOf(row), { timeout: 30_000 }).not.toBe(first);
  await expect(detail.locator('[data-part="size"]')).toContainText('growing', {
    timeout: 30_000,
  });
  await expect(row).toContainText('written ');
  await expect(row).toHaveAttribute('aria-selected', 'true');
  expect(slideFolders(userData).length).toBeGreaterThan(0);

  // Delete asks first, Cancel the default; Cancel keeps the solve running
  await detail.locator('[data-act="delete"]').click();
  const ask = page.locator('#cacheFilesAbort');
  await expect(ask).toContainText('Deleting this search aborts the solve of slide_swapped_fifteen');
  await expect(ask).toContainText('running in this window');
  await expect(ask.locator('[data-x="cancel"]')).toBeFocused();
  await ask.locator('[data-x="cancel"]').click();
  await expect(ask).toHaveCount(0);
  await expect(page.locator('#leftS')).toHaveAttribute('data-phase', 'active');

  // Abort and Delete: the solve aborted, its files gone, its line with them
  await detail.locator('[data-act="delete"]').click();
  await ask.locator('[data-x="delete"]').click();
  await expect(dlg.locator('.cf-row[data-state="solving"]')).toHaveCount(0, { timeout: 30_000 });
  await expect(dlg.locator('.cf-note')).toContainText('was aborted and its search deleted');
  await expect(page.locator('#leftS')).toHaveAttribute('data-phase', 'none');
  await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'idle');
  expect(slideFolders(userData)).toEqual([]);
  await dlg.locator('[data-x="close"]').click();
  await expect(dlg).toHaveCount(0);
});

test('a solve of another window is said to run there; Show Solve shows it, Abort and Delete aborts it there', async () => {
  const { page, userData } = a;
  await startFifteen(page);
  // the first window at another tab, for Show Solve to bring back
  await page.keyboard.press('Control+1');
  await expect(page.locator('#stage')).toHaveAttribute('data-tab', 'entities');
  const second = await nextWindow(a.app, () => menu(page, 'newWindow'));
  const dlg = await openCache(second);
  const row = dlg.locator('.cf-row[data-state="solving"]');
  await expect(row).toHaveCount(1);
  await expect(row).toContainText('in another window');
  const detail = dlg.locator('.cf-detail');
  await expect(detail.locator('[data-part="about"]')).toContainText(
    'This search is running in another window',
  );
  await expect.poll(() => bytesOf(row), { timeout: 30_000 }).toBeGreaterThan(0);

  // Show Solve: the other window at its Solver, this one's list open still
  await detail.locator('[data-act="show"]').click();
  await expect(page.locator('#stage')).toHaveAttribute('data-tab', 'solver');
  await expect(dlg).toBeVisible();

  // Abort and Delete asks, naming the other window, and aborts the solve there
  await detail.locator('[data-act="delete"]').click();
  const ask = second.locator('#cacheFilesAbort');
  await expect(ask).toContainText('running in another window');
  await ask.locator('[data-x="delete"]').click();
  await expect(dlg.locator('.cf-row[data-state="solving"]')).toHaveCount(0, { timeout: 30_000 });
  await expect(page.locator('#leftS')).toHaveAttribute('data-phase', 'none');
  await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'idle');
  expect(slideFolders(userData)).toEqual([]);
});

test('a run that pauses is said in the status line, its search listed as paused', async () => {
  const { page } = a;
  const problem = await startFifteen(page);
  const dlg = await openCache(page);
  const row = dlg.locator('.cf-row[data-state="solving"]');
  await expect.poll(() => bytesOf(row), { timeout: 30_000 }).toBeGreaterThan(0);
  // paused under the open window (its Pause button is behind it)
  await engineCall(page, 'solve.pause', { problem });
  await expect(dlg.locator('.cf-note')).toContainText(
    'paused: its search is kept, and Continue carries it on',
    { timeout: 30_000 },
  );
  await expect(row).toHaveCount(0);
  const paused = dlg.locator('.cf-row[data-state="paused"]');
  await expect(paused).toHaveCount(1);
  // the selection followed the search to its paused line
  await expect(paused).toHaveAttribute('aria-selected', 'true');
  await expect(dlg.locator('.cf-detail [data-act="delete"]')).toHaveText('Delete…');
  await expect(dlg.locator('.cf-detail [data-act="open"]')).toHaveText('Open');
});
