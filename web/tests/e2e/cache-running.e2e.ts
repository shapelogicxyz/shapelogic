// SPDX-License-Identifier: GPL-3.0-or-later
//
// View ▸ Manage Cache and Autosave Files… while a sliding solve runs
// (docs/PLAN_FINISHED/SLIDE-PAUSE-KEEP-WORK-PLAN.md, F.2 and its Audit A):
// the running search's line is there from Solve on, marked Solving now,
// within moments in a window open before Solve and never meanwhile as a
// search nothing uses; its size kept current while the window is open, the
// row updated in place; Delete is Abort and Delete…, which asks (Cancel
// the default), aborts the solve and deletes its files, the main process
// deleting what the engine's abort leaves (its folder in an offload folder
// used before, which that engine no longer knows of), renamed first so no
// `deleting-` folder is left; a solve of another window is said to run
// there, Show Solve brings that window to its Solver, and Abort and Delete
// aborts it there; an Abort and Delete of a run that is no longer the one
// listed (paused and carried on since) is refused, the solve running on; a
// run that pauses is said in the window's status line, its search listed
// as paused; and of a run that Use Less Disk carried on from a full search,
// the full search is a line of its own held by the run (its Delete… off, a
// Delete refused), and Abort and Delete deletes only the search the switch
// made, with one abort, the full search kept and the solve paused on it,
// as the Solver's Abort leaves it. The fifteen runs with 10 MB of search
// memory, so its search writes its folder within seconds and keeps
// writing (2 GB with nested slides for the switch).

import {
  chmodSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  readdirSync,
  rmSync,
  writeFileSync,
} from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

import { expect, test } from '@playwright/test';
import type { Locator, Page } from '@playwright/test';

import {
  appOf,
  BUILT,
  ENGINE,
  engineCall,
  launch,
  menu,
  nextWindow,
  openFixture,
  readCallLog,
  tmpLog,
} from './app.ts';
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

/** The test's own folders, removed once its app is closed. */
const own: string[] = [];

/** What the test changed that must be undone before its app's folder is removed. */
const undo: (() => void)[] = [];

/** A folder of the test's own in the temp folder. */
function ownDir(prefix: string): string {
  const d = mkdtempSync(join(tmpdir(), prefix));
  own.push(d);
  return d;
}

test.afterEach(async () => {
  for (const u of undo.splice(0)) {
    try {
      u();
    } catch {
      // gone already
    }
  }
  await a.close();
  for (const d of own.splice(0)) {
    rmSync(d, { recursive: true, force: true });
  }
});

/**
 * The fifteen open in a window at the Solver, ready to solve: two threads,
 * 10 MB of search memory (2 GB with `nestedSlides`, which are turned on).
 */
async function readyFifteen(page: Page, nestedSlides = false): Promise<void> {
  await openFixture(page, FIFTEEN);
  await toSolver(page);
  await engineCall(page, 'settings.set', { threads: 2, searchMemoryGB: nestedSlides ? 2 : 0.01 });
  await page.click('#slvMode [data-m="dis"]');
  await expect(page.locator('#slvMode .mcard[data-m="dis"]')).toHaveClass(/on/);
  if (nestedSlides) {
    const nested = page.locator('#slvOpts [data-o="nestedSlides"]');
    if (!(await nested.isVisible())) {
      await page.click('#slvOptHead');
    }
    if ((await nested.getAttribute('aria-checked')) !== 'true') {
      await nested.click();
    }
    await expect(nested).toHaveAttribute('aria-checked', 'true');
  }
  await solverSettled(page);
}

/** The fifteen open in a window and solved: two threads, 10 MB of search memory. */
async function startFifteen(page: Page, nestedSlides = false): Promise<string> {
  await readyFifteen(page, nestedSlides);
  await runButton(page, 'start');
  await expect(page.locator('#leftS')).toHaveAttribute('data-phase', 'active');
  return shownProblem(page);
}

/** The folder dialog (main's) answers this folder. */
async function dialogGives(page: Page, folder: string): Promise<void> {
  await appOf(page).evaluate(({ dialog }, f) => {
    dialog.showOpenDialog = () => Promise.resolve({ canceled: false, filePaths: [f] });
  }, folder);
}

/**
 * An offload folder chosen in `root`, then turned off: one used before,
 * which the engine is no longer told of and the cache manager still lists.
 * Its sliding folder.
 */
async function earlierOffload(page: Page, root: string): Promise<string> {
  await dialogGives(page, root);
  expect(await page.evaluate(() => window.slApp.chooseOffloadFolder(false))).toMatchObject({
    status: 'done',
  });
  expect(await page.evaluate(() => window.slApp.chooseOffloadFolder(true))).toMatchObject({
    status: 'done',
  });
  return join(root, 'ShapeLogic', 'sliding');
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

/** The folders a deletion renamed (deletingName) and left in a folder. */
function renamedLeft(dir: string): string[] {
  return existsSync(dir) ? readdirSync(dir).filter((n) => n.startsWith('deleting-')) : [];
}

/** The folders of the item the main process lists with this id (none when it is not there). */
async function foldersOf(page: Page, id: string): Promise<string[]> {
  const items = await page.evaluate(() => window.slApp.cacheItems());
  return items?.find((i) => i.id === id)?.folders ?? [];
}

/** A row's size as the main process listed it. */
const bytesOf = async (row: Locator): Promise<number> =>
  Number(await row.getAttribute('data-bytes'));

test('the running search is listed from Solve on, its size kept current; Abort and Delete aborts it and deletes its files, the main process too', async () => {
  const { page, userData } = a;
  // an offload folder used before: its folder of the search's name is the
  // search's, and only the main process deletes it (the engine knows it not)
  const root = ownDir('sl-e2e-offload-');
  const off = await earlierOffload(page, root);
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
  // its folder written and growing, with no Refresh: the window updates
  // itself, the row in place (the same element, marked here)
  await expect.poll(() => bytesOf(row), { timeout: 30_000 }).toBeGreaterThan(0);
  await row.evaluate((el) => {
    el.dataset.mark = 'first';
  });
  const first = await bytesOf(row);
  await expect.poll(() => bytesOf(row), { timeout: 30_000 }).not.toBe(first);
  await expect(detail.locator('[data-part="size"]')).toContainText('growing', {
    timeout: 30_000,
  });
  await expect(row).toContainText('written ');
  await expect(row).toHaveAttribute('aria-selected', 'true');
  await expect(row).toHaveAttribute('data-mark', 'first');
  const name = slideFolders(userData)[0] ?? '';
  expect(name).not.toBe('');

  // a folder of its name in the offload folder used before: part of its line
  const stray = join(off, name);
  mkdirSync(stray, { recursive: true });
  writeFileSync(join(stray, 'stray'), 'x'.repeat(1000));
  const id = (await row.getAttribute('data-id')) ?? '';
  await expect.poll(() => foldersOf(page, id), { timeout: 30_000 }).toContain(stray);

  // Delete asks first, Cancel the default; Cancel keeps the solve running
  await detail.locator('[data-act="delete"]').click();
  const ask = page.locator('#cacheFilesAbort');
  await expect(ask).toContainText('Deleting this search aborts the solve of slide_swapped_fifteen');
  await expect(ask).toContainText('running in this window');
  await expect(ask.locator('[data-x="cancel"]')).toBeFocused();
  await ask.locator('[data-x="cancel"]').click();
  await expect(ask).toHaveCount(0);
  await expect(page.locator('#leftS')).toHaveAttribute('data-phase', 'active');

  // Abort and Delete: the solve aborted, its files gone, its line with
  // them; the offload folder's by the main process, renamed first
  await detail.locator('[data-act="delete"]').click();
  await ask.locator('[data-x="delete"]').click();
  await expect(dlg.locator('.cf-row[data-state="solving"]')).toHaveCount(0, {
    timeout: 30_000,
  });
  await expect(dlg.locator('.cf-note')).toContainText('was aborted and its search deleted');
  await expect(page.locator('#leftS')).toHaveAttribute('data-phase', 'none');
  await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'idle');
  expect(slideFolders(userData)).toEqual([]);
  expect(existsSync(stray)).toBe(false);
  expect(renamedLeft(off)).toEqual([]);
  expect(renamedLeft(join(userData, 'sliding'))).toEqual([]);
  await expect(dlg.locator('.cf-row')).toHaveCount(0);
  await dlg.locator('[data-x="close"]').click();
  await expect(dlg).toHaveCount(0);
});

test('a window open before Solve lists the run within moments, never as a search nothing uses, its row kept', async () => {
  const { page } = a;
  await readyFifteen(page);
  const dlg = await openCache(page);
  await expect(dlg.locator('.cf-empty')).toBeVisible();
  // Solve under the open window (its button is behind it); every row
  // watched from then on until the search has written its folder, and some
  // seconds more (an update every 5 s)
  const seen = await page.evaluate(async () => {
    const states = new Set<string>();
    const safe: string[] = [];
    let firstMs: number | null = null;
    let writtenAt: number | null = null;
    let firstRow: Element | null = null;
    let replaced = 0;
    let focused: Element | null = null;
    const t0 = performance.now();
    document.querySelector<HTMLElement>('#leftS [data-r="start"]')?.click();
    for (;;) {
      const now = performance.now() - t0;
      if ((writtenAt !== null && now - writtenAt > 7000) || now > 40_000) {
        break;
      }
      for (const r of document.querySelectorAll<HTMLElement>('#cacheFiles .cf-row')) {
        states.add(r.dataset.state ?? '');
        if (r.dataset.state !== 'solving') {
          continue;
        }
        if (firstRow === null) {
          firstRow = r;
          firstMs = now;
          focused = document.activeElement;
        } else if (r !== firstRow) {
          replaced++;
        }
        if (writtenAt === null && Number(r.dataset.bytes) > 0) {
          writtenAt = now;
        }
      }
      const about =
        document.querySelector('#cacheFiles .cf-detail [data-part="about"]')?.textContent ?? '';
      if (about.includes('safe')) {
        safe.push(about);
      }
      await new Promise((r) => setTimeout(r, 50));
    }
    return {
      states: [...states],
      safe,
      firstMs,
      writtenAt,
      replaced,
      focusKept: focused !== null && document.activeElement === focused,
    };
  });
  // within moments of Solve (the window told at once, not at its 5 s update)
  expect(seen.firstMs).not.toBeNull();
  expect(seen.firstMs).toBeLessThan(2500);
  expect(seen.writtenAt).not.toBeNull();
  // the search's own folder never a line apart (not saved, cut short, leftover)
  expect(seen.states.filter((st) => st !== 'recovery')).toEqual(['solving']);
  expect(seen.safe).toEqual([]);
  // one row all along, updated in place, the focus where it was
  expect(seen.replaced).toBe(0);
  expect(seen.focusKept).toBe(true);
  await expect(dlg.locator('.cf-row[data-state="solving"]')).toHaveAttribute(
    'aria-selected',
    'true',
  );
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

test('Abort and Delete of a run that is no longer the one listed is refused, and the solve runs on', async () => {
  const { page, userData } = a;
  const problem = await startFifteen(page);
  const dlg = await openCache(page);
  const row = dlg.locator('.cf-row[data-state="solving"]');
  await expect.poll(() => bytesOf(row), { timeout: 30_000 }).toBeGreaterThan(0);
  const listed = (await row.getAttribute('data-id')) ?? '';
  expect(listed).toMatch(/^run:\d+\/.+@\d+$/);
  // paused and carried on: a later run of the problem, listed anew
  await engineCall(page, 'solve.pause', { problem });
  await expect(dlg.locator('.cf-row[data-state="paused"]')).toHaveCount(1, { timeout: 30_000 });
  await dlg.locator('[data-x="close"]').click();
  await runButton(page, 'continue');
  await expect(page.locator('#leftS')).toHaveAttribute('data-phase', 'active');
  const again = await openCache(page);
  const now = again.locator('.cf-row[data-state="solving"]');
  await expect(now).toHaveCount(1);
  await expect(now).not.toHaveAttribute('data-id', listed);

  // the earlier line's Abort and Delete, as a list made before the pause asks it
  const r = await page.evaluate((id) => window.slApp.abortAndDeleteCacheItem(id), listed);
  expect(r.ok).toBe(false);
  expect(r.ok ? '' : r.error).toContain(
    'That solve is no longer running as it was listed (it ended, or a later solve of its problem began): nothing was aborted or deleted.',
  );
  await expect(page.locator('#leftS')).toHaveAttribute('data-phase', 'active');
  await expect(now).toHaveCount(1);
  expect(slideFolders(userData).length).toBeGreaterThan(0);
});

test('of a run Use Less Disk carried on from a full search, Abort and Delete deletes only the search it made: the full one stays, the solve paused on it', async () => {
  test.skip(process.platform === 'win32', 'folder permissions differ on Windows');
  test.setTimeout(240_000);
  // the long search's notice at a second of Time used; the engine's calls logged
  await a.close();
  const { dir, log } = tmpLog();
  own.push(dir);
  a = await launch({ autosave: 3600, longSearchAfter: 1, callLog: log });
  const { page, userData } = a;
  const slide = join(userData, 'sliding');
  // nested slides: the search from both ends that a switch to the newest moves takes
  await startFifteen(page, true);
  const notice = page.locator('#longSearch');
  const less = notice.locator('[data-x="lessDisk"]');
  await expect(less).toBeVisible({ timeout: 60_000 });
  expect(slideFolders(userData)).toEqual([]);
  // the search carried on slowly (one thread, 10 MB of search memory)
  await engineCall(page, 'settings.set', { threads: 1, searchMemoryGB: 0.01 });
  // Use Less Disk: the run pauses at the end of the move under way, its
  // full search saved, and is carried on from it keeping only the newest
  // moves, the full search beside the new one until the new one deletes it
  // (once each end has made a move: minutes of a long search, moments
  // here). Its folder made read-only as soon as it is saved, so the new
  // search cannot rename its state and leaves its deletion for later: the
  // full search stays as it does through a long search's first moves.
  await less.click();
  let full = '';
  await expect
    .poll(
      () => {
        full = slideFolders(userData).find((n) => existsSync(join(slide, n, 'state.bin'))) ?? '';
        return full;
      },
      { timeout: 120_000, intervals: [10] },
    )
    .not.toBe('');
  const source = join(slide, full);
  chmodSync(source, 0o555);
  undo.push(() => {
    chmodSync(source, 0o755);
  });
  await expect(page.locator('#stText')).toContainText('newest moves only', { timeout: 120_000 });

  const dlg = await openCache(page);
  const run = dlg.locator('.cf-row[data-state="solving"]');
  await expect(run).toHaveCount(1);
  // the full search a line of its own right after the run, held by it
  const held = dlg.locator('.cf-row:is([data-state="kept"], [data-state="goes"])');
  await expect(held).toHaveCount(1);
  await expect(held).toContainText('held by the solve running in this window');
  await expect(dlg.locator('.cf-row').nth(1)).toHaveAttribute(
    'data-id',
    (await held.getAttribute('data-id')) ?? '',
  );
  const runId = (await run.getAttribute('data-id')) ?? '';
  const heldId = (await held.getAttribute('data-id')) ?? '';
  const made = await foldersOf(page, runId);
  const kept = await foldersOf(page, heldId);
  expect(made.length).toBeGreaterThan(0);
  expect(kept.length).toBeGreaterThan(0);
  expect(kept).toEqual([source]);
  expect(made).not.toContain(source);

  // its Delete… off; a Delete asked all the same is refused, saying why
  await held.click();
  const detail = dlg.locator('.cf-detail');
  await expect(detail.locator('[data-act="show"]')).toHaveText('Show Solve');
  await expect(detail.locator('[data-act="delete"]')).toBeDisabled();
  await expect(detail.locator('[data-part="about"]')).toContainText('its Abort goes back to them');
  const refused = await page.evaluate((id) => window.slApp.deleteCacheItem(id), heldId);
  expect(refused.ok).toBe(false);
  expect(refused.ok ? '' : refused.error).toContain(
    'The solve carried on from this search is running',
  );
  for (const f of kept) {
    expect(existsSync(f)).toBe(true);
  }

  // Abort and Delete of the run: the question says the full search stays
  await run.click();
  await detail.locator('[data-act="delete"]').click();
  const ask = page.locator('#cacheFilesAbort');
  await expect(ask).toContainText('The search its switch made so far is lost.');
  await expect(ask).toContainText(
    'stays, and the solve stays paused on it, as Abort in the Solver leaves it: Continue carries it on.',
  );
  await ask.locator('[data-x="delete"]').click();
  await expect(dlg.locator('.cf-note')).toContainText(
    'The search it was carried on from is kept, and the solve is paused on it',
    { timeout: 30_000 },
  );
  await expect(dlg.locator('.cf-row[data-state="solving"]')).toHaveCount(0);
  await expect(dlg.locator('.cf-row[data-state="paused"]')).toHaveCount(1);
  await expect(page.locator('#leftS')).toHaveAttribute('data-phase', 'none');
  await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'paused');
  for (const f of kept) {
    expect(existsSync(f)).toBe(true);
  }
  for (const f of made) {
    expect(existsSync(f)).toBe(false);
  }
  expect(renamedLeft(join(userData, 'sliding'))).toEqual([]);
  // one abort, the Solver's own: never a second that would throw the full search away
  expect(readCallLog(log).filter((c) => c.method === 'solve.abort')).toHaveLength(1);
});
