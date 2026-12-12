// SPDX-License-Identifier: GPL-3.0-or-later
//
// File ▸ Save and Save As while a solve runs
// (docs/PLAN_FINISHED/SLIDE-RESUME-PAUSE-PLAN.md, "Save during a solve"):
// a save never pauses a run. A sliding search goes on through the save
// and past it, the flash names the move the file holds it as of (the
// status bar's tooltip too, until the search is paused), and the file,
// opened in a second window once the run is paused, offers Continue,
// which takes the saved search up. An assembly solve is stopped at a brief
// save point and carried on at once, the file holding it as it stands; with
// the bound lowered (the page's `briefSavePoint`) so that no save point is
// brief, the file holds the solve as its last pause left it, and the flash
// says why; with the bound below what reaching any save point takes, the
// save does not wait for the one it asked for, and the run is carried on
// all the same. The crash recovery journal's save points of an assembly
// run: a Save asked as one ends waits for the run to be carried on, then
// saves; and a save point the page before a reload asked for is the new
// page's to carry on. Closing the window or opening another puzzle with an
// assembly solve running asks first (stage 5's short form, Cancel its
// default), and a Save answered then pauses the run before it writes, so
// the file holds the solve where it stopped (Audit S, finding 5: with no
// brief save point it used to hold the problem unsolved), and Continue
// carries it on when the file is opened again. A save beside a running
// search is backed up as any save is (FILE-REPAIRS-AND-BACKUPS-PLAN stage
// E). The apps run with the journal an hour away unless a test is about
// it, so that its save points do not mix with the saves'.

import { readFileSync, rmSync } from 'node:fs';
import { join } from 'node:path';

import { expect, test } from '@playwright/test';
import type { Page } from '@playwright/test';

import {
  answerDialogs,
  BUILT,
  command,
  counted,
  ENGINE,
  engineCall,
  FIXTURES,
  launch,
  menu,
  newDocument,
  nextWindow,
  openFixture,
  openInEngine,
  readCallLog,
  saveBackups,
  tmpLog,
} from './app.ts';
import type { App } from './app.ts';
import { dominoBox, runButton, runEnded, shownProblem, solverSettled, toSolver } from './solver.ts';

test.skip(ENGINE === null || !BUILT, 'needs the release engine and `npm run build`');

interface Run {
  a: App;
  page: Page;
  dir: string;
  log: string;
  problem: string;
}

/** The app closed, its folder removed, after no call of the app was refused. */
async function finish(r: Run): Promise<void> {
  try {
    expect(readCallLog(r.log).filter(counted)).toEqual([]);
  } finally {
    await r.a.close();
    rmSync(r.dir, { recursive: true, force: true });
  }
}

/** What the app asked of its solves that stops or carries one on, and its saves, in order. */
function stops(log: string): string[] {
  return readCallLog(log)
    .map((c) => c.method)
    .filter((m) =>
      [
        'solve.savePoint',
        'solve.pause',
        'solve.pauseAtLevelEnd',
        'solve.continue',
        'document.save',
      ].includes(m),
    );
}

/** The flash and the status bar's tooltip of a save. */
function saveWords(page: Page): ReturnType<Page['locator']> {
  return page.locator('#stText');
}

/** The text a locator shows now. */
async function textOf(l: ReturnType<Page['locator']>): Promise<string> {
  return (await l.textContent()) ?? '';
}

/** "1,204" as a number. */
function countOf(s: string | undefined): number {
  return Number((s ?? '').replaceAll(',', ''));
}

// ---- a sliding search ------------------------------------------------------------

/** How many moves deep the shown search is, as its Details line says (0: not said). */
async function depth(page: Page): Promise<number> {
  const m = /(\d+) moves deep/.exec(await textOf(page.locator('#slvDetails')));
  return m === null ? 0 : Number(m[1]);
}

/**
 * The fifteen with two tiles swapped (one start, searched far longer than
 * the test) solved in an app of its own, two threads and 2 GB of search
 * memory as slide-pause.e2e.ts has it; Pause never asks (its threshold an
 * hour of work).
 */
async function solveFifteen(): Promise<Run> {
  const { dir, log } = tmpLog();
  const a = await launch({ callLog: log, autosave: 3600, pauseAskAfter: 3600 });
  const page = a.page;
  await openFixture(page, 'sliding/slide_swapped_fifteen.xmpuzzle');
  await toSolver(page);
  await engineCall(page, 'settings.set', { threads: 2, searchMemoryGB: 2 });
  await page.click('#slvMode [data-m="dis"]');
  await expect(page.locator('#slvMode .mcard[data-m="dis"]')).toHaveClass(/on/);
  await solverSettled(page);
  await runButton(page, 'start');
  await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
  return { a, page, dir, log, problem: await shownProblem(page) };
}

test('Save during a sliding search: the search goes on, the flash names its move, and the file opened in a second window once paused offers Continue', async () => {
  test.setTimeout(180_000);
  const r = await solveFifteen();
  const { a, page } = r;
  try {
    await expect.poll(() => depth(page), { timeout: 60_000 }).toBeGreaterThanOrEqual(20);
    const file = join(r.dir, 'fifteen.xmpuzzle');
    await answerDialogs(page, { save: file });
    await page.keyboard.press('Control+Shift+s');
    await expect(page.locator('#stage')).toHaveAttribute('data-path', file);
    // no question: saved as of the last move the search finished
    const words =
      /^Saved\. The solve goes on: the file holds it as of move (\d+), its last finished move, with 0 solutions so far\. Opening the file later carries the saved search on from wherever it has got to\.$/;
    await expect(saveWords(page)).toHaveText(words);
    const move = Number(words.exec(await textOf(saveWords(page)))?.[1]);
    expect(move).toBeGreaterThan(0);
    await expect(page.locator('#savePoint')).toHaveCount(0);
    // the status bar's tooltip keeps the words after the flash
    await expect(saveWords(page)).toHaveAttribute('title', words);
    // the file is behind the search at once: the document stays unsaved
    await expect(page.locator('#fname')).toHaveText('fifteen.xmpuzzle●');
    // the search goes on past the move the file holds, never stopped for the save
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    await expect.poll(() => depth(page), { timeout: 60_000 }).toBeGreaterThan(move);
    expect(stops(r.log)).toEqual(['document.save']);
    // the file holds the solve paused at that move, its start still to search
    const held = openInEngine(file).problems.find((p) => p.state === 'solving');
    expect(held?.searchDepth).toBe(move);
    // and the save beside the search is backed up as any is: the bytes written, Save As's
    const kept = saveBackups(a.userData).find((f) => f.path === file)?.backups;
    expect(kept?.map((b) => b.record.reason)).toEqual(['saveAs']);
    expect(kept?.[0]?.bytes.equals(readFileSync(file))).toBe(true);

    // paused: the file, opened in a second window (read-only: the first owns
    // it), is a paused solve, and Continue takes its saved search up from the
    // cache folder, as deep as the file says or deeper
    await runButton(page, 'pause');
    await runEnded(page, 'paused');
    // the solve goes on no more: the tooltip no longer says it does
    await expect(saveWords(page)).toHaveAttribute('title', '');
    const b = await nextWindow(a.app, () => menu(page, 'newWindow'));
    await answerDialogs(b, { open: file });
    await b.keyboard.press('Control+o');
    await expect(b.locator('#stage')).toHaveAttribute('data-path', file);
    await expect(b.locator('#stage')).toHaveAttribute('data-read-only', '1');
    await toSolver(b);
    // (paused from the file: no run in memory)
    await expect(b.locator('#slvActivity')).toHaveText('Search paused');
    await expect(b.locator('#leftS [data-r="continue"]')).toBeEnabled();
    await runButton(b, 'continue');
    await expect(b.locator('#leftS')).toHaveAttribute('data-state', 'assembling', {
      timeout: 30_000,
    });
    await expect.poll(() => depth(b), { timeout: 60_000 }).toBeGreaterThanOrEqual(move);
    await runButton(b, 'pause');
    await runEnded(b, 'paused');
  } finally {
    await finish(r);
  }
});

// ---- an assembly solve -----------------------------------------------------------

/**
 * A 2x4x6 box of dominoes solved on one thread with its assemblies taken
 * apart (Assemble and Disassemble: each comes apart), which runs for
 * minutes, in an app of its own.
 */
async function solveDominoes(opts: { autosave?: number; briefSavePoint?: number }): Promise<Run> {
  const { dir, log } = tmpLog();
  const a = await launch({ callLog: log, ...opts });
  const page = a.page;
  await newDocument(page, 'bricks');
  await engineCall(page, 'settings.set', { threads: 1 });
  const { problem } = await dominoBox(page, 2, 4, 6);
  await toSolver(page);
  await expect(page.locator('#leftS')).toHaveAttribute('data-problem', problem);
  await page.click('#slvMode [data-m="dis"]');
  await expect(page.locator('#slvMode .mcard[data-m="dis"]')).toHaveClass(/on/);
  await solverSettled(page);
  await runButton(page, 'start');
  await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling', {
    timeout: 30_000,
  });
  return { a, page, dir, log, problem };
}

/** The solutions the page shows. */
async function shownSolutions(page: Page): Promise<number> {
  return Number(await page.getAttribute('#leftS', 'data-solutions'));
}

/**
 * Waits until the page shows `n` solutions or more. The run's estimate of
 * a save point (savePointMs) is known once five take-aparts are done in
 * it, and each domino's take-apart is a solution: five solutions found in
 * the run, as the page last heard of it, and the page knows the estimate.
 */
async function solutionsAtLeast(page: Page, n: number): Promise<void> {
  await expect.poll(() => shownSolutions(page), { timeout: 30_000 }).toBeGreaterThanOrEqual(n);
}

test('Save during an assembly solve: a brief save point, the file holding the solve as it stands, the run carried on at once', async () => {
  test.setTimeout(120_000);
  const r = await solveDominoes({ autosave: 3600 });
  const { page } = r;
  try {
    await solutionsAtLeast(page, 5);
    const file = join(r.dir, 'dominoes.xmpuzzle');
    await answerDialogs(page, { save: file });
    // (no file yet: Save is Save As)
    await page.keyboard.press('Control+s');
    await expect(page.locator('#stage')).toHaveAttribute('data-path', file);
    const words =
      /^Saved\. The solve goes on: the file holds it as it stands now \(([\d,]+) solutions?\)\.$/;
    await expect(saveWords(page)).toHaveText(words);
    const n = countOf(words.exec(await textOf(saveWords(page)))?.[1]);
    expect(n).toBeGreaterThanOrEqual(5);
    // stopped at a save point for the save, saved there, and carried on at once
    await expect
      .poll(() => stops(r.log))
      .toEqual(['solve.savePoint', 'document.save', 'solve.continue']);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    await expect.poll(() => shownSolutions(page), { timeout: 30_000 }).toBeGreaterThan(n);
    // carried on at the save point: the solve goes on, and the tooltip says so still
    await expect(saveWords(page)).toHaveAttribute('title', words);
    // behind the run at once: the document stays unsaved
    await expect(page.locator('#fname')).toHaveText('dominoes.xmpuzzle●');
    // the file holds the solve paused at that save point, with the solutions the flash says
    const held = openInEngine(file).problems.find((p) => p.state === 'solving');
    expect(held?.solutions).toBe(n);
  } finally {
    await finish(r);
  }
});

test('Save during an assembly solve whose save point would outlast the bound: the file holds the solve as its last pause left it, and the flash says why', async () => {
  test.setTimeout(120_000);
  // a bound of 0: no save point is brief enough to ask for
  const r = await solveDominoes({ autosave: 3600, briefSavePoint: 0 });
  const { page } = r;
  try {
    // a pause and Continue: the run's save copy is the solve as the pause left it
    await solutionsAtLeast(page, 5);
    await runButton(page, 'pause');
    await runEnded(page, 'paused');
    const paused = await shownSolutions(page);
    await runButton(page, 'continue');
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling', {
      timeout: 30_000,
    });
    // the estimate known in the run carried on
    await solutionsAtLeast(page, paused + 5);
    const file = join(r.dir, 'dominoes.xmpuzzle');
    await answerDialogs(page, { save: file });
    await page.keyboard.press('Control+s');
    await expect(page.locator('#stage')).toHaveAttribute('data-path', file);
    const words =
      /^Saved\. The solve goes on: the file holds it as it stood (.+) ago \(([\d,]+) solutions?\); what it has found since goes into the next save \(a save point now would take longer than 0 seconds: a take-apart is still running\)\.$/;
    await expect(saveWords(page)).toHaveText(words);
    expect(countOf(words.exec(await textOf(saveWords(page)))?.[2])).toBe(paused);
    await expect(saveWords(page)).toHaveAttribute('title', words);
    // no save point asked: the run never stopped for the save
    expect(stops(r.log)).toEqual(['solve.pause', 'solve.continue', 'document.save']);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    const held = openInEngine(file).problems.find((p) => p.state === 'solving');
    expect(held?.solutions).toBe(paused);
  } finally {
    await finish(r);
  }
});

test('a Save asked as the journal’s save point ends waits for the run to be carried on, then saves; the run goes on', async () => {
  test.setTimeout(120_000);
  // a journal every second, each at a save point of the run
  const r = await solveDominoes({ autosave: 1 });
  const { page } = r;
  try {
    await expect(page.locator('#leftS')).toHaveAttribute('data-autosaved', '1', {
      timeout: 30_000,
    });
    const file = join(r.dir, 'dominoes.xmpuzzle');
    await answerDialogs(page, { save: file });
    // Save (its key) pressed by the page itself the moment the journal
    // counts its next copy: the journal is then writing at its save point,
    // to carry the run on after; the save waits for that, then judges the
    // run again (it used to find a run the page had not been told of yet)
    const from = stops(r.log).length;
    await page.evaluate(() => {
      const left = document.querySelector('#leftS');
      if (left === null) {
        throw new Error('no #leftS');
      }
      const seen = new MutationObserver(() => {
        seen.disconnect();
        document.dispatchEvent(
          new KeyboardEvent('keydown', { key: 's', code: 'KeyS', ctrlKey: true, bubbles: true }),
        );
      });
      seen.observe(left, { attributes: true, attributeFilter: ['data-autosaved'] });
    });
    await expect(page.locator('#stage')).toHaveAttribute('data-path', file, { timeout: 60_000 });
    // after the journal's save point and its carry-on (the one before it may
    // still be carrying on): the save's own brief save point, or the file
    // written as at the journal's, the run carried on either way
    await expect
      .poll(() => stops(r.log).slice(from).join(' '))
      .toMatch(
        /^(solve\.continue )?solve\.savePoint solve\.continue (solve\.savePoint document\.save solve\.continue|document\.save)( |$)/,
      );
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling', {
      timeout: 30_000,
    });
    // and the journal goes on, its runs carried on each time
    const saves = Number(await page.getAttribute('#leftS', 'data-autosaved'));
    await expect
      .poll(async () => Number(await page.getAttribute('#leftS', 'data-autosaved')), {
        timeout: 30_000,
      })
      .toBeGreaterThan(saves);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling', {
      timeout: 30_000,
    });
  } finally {
    await finish(r);
  }
});

/** Reloads the page (View ▸ Reload) and shows the Solver. */
async function reloadToSolver(page: Page): Promise<void> {
  await page.reload();
  await expect(page.locator('#stage')).toHaveAttribute('data-engine', 'running');
  await page.keyboard.press('Control+3');
  await expect(page.locator('#stage')).toHaveAttribute('data-tab', 'solver');
}

test('a save point the page before a reload asked for: the new page saves at once, and carries on an assembly solve it finds paused there', async () => {
  test.setTimeout(240_000);
  // the journal's own saves are a minute apart: none of them falls in the test
  const r = await solveDominoes({});
  const { page, problem } = r;
  try {
    const methods = (m: string): number => readCallLog(r.log).filter((c) => c.method === m).length;
    expect(methods('solve.continue')).toBe(0);

    // a page that comes to a run under way saves at once, not a minute in:
    // a save point the page before asked for is asked for again, and the
    // pause is this page's to carry on
    await reloadToSolver(page);
    await expect.poll(() => methods('solve.savePoint'), { timeout: 15_000 }).toBe(1);
    await expect.poll(() => methods('solve.continue'), { timeout: 60_000 }).toBe(1);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling', {
      timeout: 15_000,
    });

    // a save point nobody waits at (the page before went between the pause
    // and the continue): the run pauses there, and this page, which did not
    // ask, leaves it
    const status = (): Promise<{ state: string; progress: { atSavePoint: boolean } }> =>
      engineCall(page, 'solve.status', { problem });
    await engineCall(page, 'solve.savePoint', { problem });
    await expect
      .poll(async () => (await status()).progress.atSavePoint, { timeout: 60_000 })
      .toBe(true);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'paused');
    await page.waitForTimeout(1500);
    expect(await status()).toMatchObject({ state: 'paused', progress: { atSavePoint: true } });
    expect(methods('solve.continue')).toBe(1);
    // the page that follows carries it on
    await reloadToSolver(page);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling', {
      timeout: 30_000,
    });
    expect(methods('solve.continue')).toBe(2);
    await expect(page.locator('#leftS [data-r="pause"]')).toBeEnabled();

    // the user's Pause is no save point: the page that follows leaves it paused
    await runButton(page, 'pause');
    await runEnded(page, 'paused');
    await reloadToSolver(page);
    await solverSettled(page);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'paused');
    await page.waitForTimeout(1500);
    expect(await status()).toMatchObject({ state: 'paused', progress: { atSavePoint: false } });
    expect(methods('solve.continue')).toBe(2);
  } finally {
    await finish(r);
  }
});

// ---- closing with a solve running ------------------------------------------------

/** The close question's dialog (solver/move-end-question.ts, MOVE_END_CLOSE_DIALOG). */
function closeQuestion(page: Page): ReturnType<Page['locator']> {
  return page.locator('#moveEndClose');
}

const SHORT_FORM =
  /^A Solve Is RunningProblem .+ is solving \([\d,]+ solutions? so far\)\. Closing pauses it where it stands\. Save the puzzle \(asked next\) to keep it: it is paused first and saved where it stops, and Continue carries it on when the file is opened again\. Without saving, what it has done since the last save is lost\./;

test('closing the window during an assembly solve asks first; Cancel keeps it running; Close, then Save, pauses it first so the file holds it where it stopped', async () => {
  test.setTimeout(120_000);
  // no brief save point (the bound 0), so a save beside the run would hold
  // the problem as before Solve: Audit S's finding 5
  const r = await solveDominoes({ autosave: 3600, briefSavePoint: 0 });
  const { a, page } = r;
  const windows = (): Promise<number> =>
    a.app.evaluate(({ BrowserWindow }) => BrowserWindow.getAllWindows().length);
  try {
    await solutionsAtLeast(page, 5);
    // Cancel is the default (Esc): the window and the run go on, nothing more asked
    await page.keyboard.press('Control+w');
    const q = closeQuestion(page);
    await expect(q).toBeVisible();
    await expect(q).toHaveText(SHORT_FORM);
    await expect(q.locator('[data-x="cancel"]')).toHaveClass(/pri/);
    await page.keyboard.press('Escape');
    await expect(q).toHaveCount(0);
    await expect(page.locator('#closeAsk')).toHaveCount(0);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    expect(await windows()).toBe(1);

    // Close, then Save (Save As: no file yet, its path asked first): the run
    // paused, then the file written, then the window closed
    const file = join(r.dir, 'dominoes.xmpuzzle');
    await answerDialogs(page, { save: file });
    await page.keyboard.press('Control+w');
    await q.locator('[data-x="now"]').click();
    await page.locator('#closeAsk [data-x="save"]').click();
    await expect.poll(windows, { timeout: 30_000 }).toBe(0);
    expect(stops(r.log)).toEqual(['solve.pause', 'document.save']);
    const held = openInEngine(file).problems.find((p) => p.state === 'solving');
    expect(held?.solutions).toBeGreaterThanOrEqual(5);

    // the file opened again (in an app of its own): Continue, not Solve,
    // carries the solve on from where it stopped, its solutions kept
    const b = await launch();
    try {
      await answerDialogs(b.page, { open: file });
      await menu(b.page, 'open');
      await expect(b.page.locator('#stage')).toHaveAttribute('data-path', file);
      await engineCall(b.page, 'settings.set', { threads: 1 });
      await toSolver(b.page);
      await expect(b.page.locator('#leftS [data-r="start"]')).toHaveCount(0);
      await runButton(b.page, 'continue');
      await expect(b.page.locator('#leftS')).toHaveAttribute('data-state', 'assembling', {
        timeout: 30_000,
      });
      await solutionsAtLeast(b.page, held?.solutions ?? 5);
    } finally {
      await b.close();
    }
  } finally {
    await finish(r);
  }
});

test('opening another puzzle during an assembly solve asks first (closing the puzzle); Cancel keeps it; Close, then Don’t Save, opens the other', async () => {
  test.setTimeout(120_000);
  const r = await solveDominoes({ autosave: 3600 });
  const { page } = r;
  try {
    const before = await page.getAttribute('#stage', 'data-generation');
    const open = (): Promise<void> =>
      command(page, { cmd: 'openPath', path: join(FIXTURES, 'Bermuda.xmpuzzle') });
    await open();
    const q = closeQuestion(page);
    await expect(q).toBeVisible();
    await expect(q).toContainText('Closing the puzzle pauses it where it stands.');
    await q.locator('[data-x="cancel"]').click();
    await expect(q).toHaveCount(0);
    await expect(page.locator('#discard')).toHaveCount(0);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    expect(await page.getAttribute('#stage', 'data-generation')).toBe(before);

    await open();
    await q.locator('[data-x="now"]').click();
    await page.locator('#discard [data-x="drop"]').click();
    await expect(page.locator('#fname')).toHaveText('Bermuda.xmpuzzle');
    await expect(page.locator('#stage')).not.toHaveAttribute('data-generation', before ?? '');
    // the puzzle's close pauses the run first, as Close Now does
    // (SLIDE-PAUSE-KEEP-WORK-PLAN D.8), and saves nothing
    expect(stops(r.log)).toEqual(['solve.pause']);
  } finally {
    await finish(r);
  }
});
