// SPDX-License-Identifier: GPL-3.0-or-later
//
// The notice after an edit of shapes removed solutions (shell/dropped-
// notice.ts, the engine's document.changed `dropped`): a click in the grid
// on a shape of a solved puzzle tells which problem lost how many, and its
// Undo brings them back with the shape; a stroke of several cells is one
// step and one notice, after it ends, whose Continue keeps the edit; the
// next stroke finds nothing to remove and says nothing; Ctrl+Z in the
// notice is its Undo; Don't notify me again for this puzzle stops it for
// the puzzle open, and another file opened brings it back. An edit that
// also takes a sliding piece's start and goal off is one dialog of two
// questions (shell/questions.ts): Continue moves on to the start and goal's
// OK, a tab moves to its question, Undo closes it all and puts everything
// back, Esc keeps the edit.

import { expect, test } from '@playwright/test';
import type { Page } from '@playwright/test';

import { BUILT, ENGINE, engineCall, launch, newDocument, openFixture, selectShape } from './app.ts';
import { clickCell, dragCells, history, settled, shapeGet, tool } from './editor.ts';
import type { Cell } from './editor.ts';
import { dominoBox } from './solver.ts';

test.skip(ENGINE === null || !BUILT, 'needs the release engine and `npm run build`');

const NOTICE = '#droppedNotice';

interface ProblemGet {
  saved: number;
  state: string;
}

/** A 2x2x2 box of dominoes solved (a moment's run): its problem, its box and the count found. */
async function solvedBox(page: Page): Promise<{ problem: string; box: string; saved: number }> {
  await newDocument(page, 'bricks');
  const { problem, box } = await dominoBox(page, 2, 2, 2);
  await engineCall(page, 'solve.start', {
    problem,
    options: { threads: 1, disassemble: true },
  });
  await expect
    .poll(async () => (await engineCall<ProblemGet>(page, 'problem.get', { problem })).state, {
      timeout: 30_000,
    })
    .toBe('solved');
  await settled(page);
  const saved = (await engineCall<ProblemGet>(page, 'problem.get', { problem })).saved;
  expect(saved).toBeGreaterThan(0);
  await page.click(`#shapeList .row[data-id="${box}"]`);
  await expect(page.locator('#vp')).toHaveAttribute('data-shown', new RegExp(`^${box}:`));
  return { problem, box, saved };
}

/** Counts the notices opened in the page from now (window.droppedOpened). */
async function countNotices(page: Page): Promise<void> {
  await page.evaluate((id) => {
    const w = window as unknown as { droppedOpened: number };
    w.droppedOpened = 0;
    new MutationObserver((records) => {
      for (const r of records) {
        for (const n of r.addedNodes) {
          if (n instanceof HTMLElement && n.id === id) {
            w.droppedOpened++;
          }
        }
      }
    }).observe(document.getElementById('stage') ?? document.body, { childList: true });
  }, NOTICE.slice(1));
}

function opened(page: Page): Promise<number> {
  return page.evaluate(() => (window as unknown as { droppedOpened: number }).droppedOpened);
}

async function savedOf(page: Page, problem: string): Promise<number> {
  return (await engineCall<ProblemGet>(page, 'problem.get', { problem })).saved;
}

/** Waits for the problem's saved solutions to be `n` (an undo the page sends lands a moment later). */
async function expectSaved(page: Page, problem: string, n: number): Promise<void> {
  await expect.poll(() => savedOf(page, problem)).toBe(n);
  await settled(page);
}

/** Waits for the step on top of the redo stack to be `label`: the undo landed. */
async function expectRedo(page: Page, label: string): Promise<void> {
  await expect.poll(async () => (await history(page)).redo[0]).toBe(label);
  await settled(page);
}

/** Presses the undo key in the workspace and waits for it to undo `label`. */
async function undoKey(page: Page, label: string): Promise<void> {
  await page.keyboard.press('ControlOrMeta+z');
  await expectRedo(page, label);
}

function stateAt(cells: { at: number[]; state: string }[], at: Cell): string | undefined {
  return cells.find((c) => c.at.join(',') === at.join(','))?.state;
}

test('an edit that removes solutions says so: Undo, Continue, and quiet for the puzzle open', async () => {
  test.setTimeout(180_000);
  const a = await launch();
  const page = a.page;
  try {
    const { problem, box, saved } = await solvedBox(page);
    await countNotices(page);
    await tool(page, 'variable');

    // ---- a click: the notice names the problem and the count; Undo ----
    await clickCell(page, [0, 0, 0]);
    const notice = page.locator(NOTICE);
    await expect(notice).toBeVisible();
    await expect(notice.locator('h3')).toHaveText('Solutions removed');
    await expect(notice.locator('.dn-list li')).toHaveText([
      `P1: ${String(saved)} ${saved === 1 ? 'solution' : 'solutions'}`,
    ]);
    await expect(notice).toContainText('A shape this problem uses was changed');
    await expect(notice.locator('.dn-quiet')).toHaveText('Don’t notify me again for this puzzle');
    // the edit is in already: the solutions are gone until Undo
    expect(await savedOf(page, problem)).toBe(0);
    // Continue is the default
    await expect(notice.locator('[data-x="continue"]')).toBeFocused();
    await notice.locator('[data-x="undo"]').click();
    await expect(notice).toHaveCount(0);
    await expectRedo(page, 'Draw variable voxels');
    await expectSaved(page, problem, saved);
    expect(stateAt((await shapeGet(page, box)).cells, [0, 0, 0])).toBe('fixed');
    await expect(page.locator('#stText')).toContainText('Undone: Draw variable voxels');

    // ---- a stroke: one step, one notice after it ends; Continue keeps it ----
    await dragCells(page, [
      [0, 0, 0],
      [1, 0, 0],
      [1, 1, 0],
    ]);
    await expect(notice).toBeVisible();
    await notice.locator('[data-x="continue"]').click();
    await expect(notice).toHaveCount(0);
    await settled(page);
    expect(await opened(page)).toBe(2);
    expect(await savedOf(page, problem)).toBe(0);
    const drawn = (await shapeGet(page, box)).cells;
    expect(stateAt(drawn, [1, 1, 0])).toBe('variable');

    // ---- the next stroke has nothing left to remove: no notice ----
    await tool(page, 'fixed');
    await dragCells(page, [
      [0, 0, 0],
      [1, 0, 0],
    ]);
    await settled(page);
    await expect(notice).toHaveCount(0);
    expect(await opened(page)).toBe(2);

    // ---- both strokes undone: solved again; Ctrl+Z in the notice is Undo ----
    await undoKey(page, 'Draw fixed voxels');
    await undoKey(page, 'Draw variable voxels');
    await expectSaved(page, problem, saved);
    await tool(page, 'variable');
    await clickCell(page, [0, 0, 0]);
    await expect(notice).toBeVisible();
    await page.keyboard.press('ControlOrMeta+z');
    await expect(notice).toHaveCount(0);
    await expectRedo(page, 'Draw variable voxels');
    await expectSaved(page, problem, saved);

    // ---- Don't notify me again for this puzzle: no notice while it is open ----
    await clickCell(page, [0, 0, 0]);
    await expect(notice).toBeVisible();
    await notice.locator('[data-quiet]').check();
    await notice.locator('[data-x="continue"]').click();
    await expect(notice).toHaveCount(0);
    await settled(page);
    expect(await savedOf(page, problem)).toBe(0);
    await undoKey(page, 'Draw variable voxels');
    await expectSaved(page, problem, saved);
    const before = await opened(page);
    await clickCell(page, [0, 0, 0]);
    await settled(page);
    expect(await savedOf(page, problem)).toBe(0);
    await expect(notice).toHaveCount(0);
    expect(await opened(page)).toBe(before);

    // ---- another file opened in the window: told again ----
    await openFixture(page, 'PelikanBurr.xmpuzzle');
    const doc = await engineCall<{ problems: { id: string; saved: number }[] }>(
      page,
      'document.get',
    );
    const solved = doc.problems.find((p) => p.saved > 0);
    expect(solved).toBeDefined();
    const pieces = await engineCall<{ parts: { shape: string }[] }>(page, 'problem.get', {
      problem: solved?.id,
    });
    const piece = pieces.parts[0]?.shape ?? '';
    const filled = (await shapeGet(page, piece)).cells.find((c) => c.state === 'fixed');
    expect(filled).toBeDefined();
    await engineCall(page, 'shape.setCells', {
      shape: piece,
      tool: 'variable',
      cells: [filled?.at],
    });
    await expect(notice).toBeVisible();
    await expect(notice.locator('[data-quiet]')).not.toBeChecked();
    await notice.locator('[data-x="continue"]').click();
    await expect(notice).toHaveCount(0);
    await settled(page);
    expect(await savedOf(page, solved?.id ?? '')).toBe(0);
  } finally {
    await a.close();
  }
});

/** The tray of the sliding fixture's board B1: the shape at each start. */
async function starts(page: Page, tray: string): Promise<(string | null)[]> {
  return (await engineCall<{ starts: (string | null)[] }>(page, 'sliding.tray', { tray })).starts;
}

test('an edit that removes solutions and a start and goal asks both in one dialog', async () => {
  test.setTimeout(120_000);
  const a = await launch();
  const page = a.page;
  try {
    await openFixture(page, 'test_sliding_solver.xmpuzzle');
    const doc = await engineCall<{
      shapes: { id: string; label: string }[];
      problems: { id: string; saved: number }[];
    }>(page, 'document.get');
    const id = (label: string): string => doc.shapes.find((s) => s.label === label)?.id ?? '';
    const piece = id('S2');
    const board = id('B1');
    const problem = doc.problems.find((p) => p.saved > 0)?.id ?? '';
    const saved = await savedOf(page, problem);
    expect(saved).toBeGreaterThan(0);
    const startsBefore = await starts(page, board);
    expect(startsBefore).toContain(piece);
    await selectShape(page, piece);
    const dlg = page.locator('#changeNotices');
    const tab = (i: number) => dlg.locator(`.qs-tab[data-step="${String(i)}"]`);
    const step = (i: number) => dlg.locator(`.qs-step[data-step="${String(i)}"]`);

    // ---- both named from the start; Continue moves on to the start and goal's OK ----
    await clickCell(page, [1, 4, 0]);
    await expect(dlg).toBeVisible();
    await expect(page.locator('#notice')).toHaveCount(0);
    await expect(page.locator(NOTICE)).toHaveCount(0);
    await expect(dlg.locator('h3')).toHaveText('2 notices about this edit');
    await expect(dlg.locator('.qs-tab')).toHaveText(['1Solutions removed', '2Starts and goals']);
    await expect(dlg.locator('.qs-count')).toHaveText('1 of 2');
    await expect(step(0)).toBeVisible();
    await expect(step(0)).toContainText('A shape this problem uses was changed');
    await expect(step(1)).toBeHidden();
    await expect(dlg.locator('[data-x="0:continue"]')).toBeFocused();
    await dlg.locator('[data-x="0:continue"]').click();
    await expect(step(1)).toBeVisible();
    await expect(step(1)).toHaveText(
      'S2 changed shape: its start and goal were removed from B1.OK',
    );
    await expect(tab(0)).toHaveClass(/\bdone\b/);
    await expect(dlg.locator('.qs-count')).toHaveText('2 of 2');
    await expect(dlg.locator('[data-x="1:ok"]')).toBeFocused();
    await dlg.locator('[data-x="1:ok"]').click();
    await expect(dlg).toHaveCount(0);
    await settled(page);
    expect(await savedOf(page, problem)).toBe(0);
    expect(await starts(page, board)).not.toContain(piece);
    await undoKey(page, 'Draw fixed voxels');
    await expectSaved(page, problem, saved);

    // ---- the second tab first: its OK goes back to the first; Undo there puts all back ----
    await clickCell(page, [1, 4, 0]);
    await expect(dlg).toBeVisible();
    await tab(1).click();
    await expect(step(1)).toBeVisible();
    await expect(tab(1)).toHaveAttribute('aria-selected', 'true');
    await dlg.locator('[data-x="1:ok"]').click();
    await expect(step(0)).toBeVisible();
    await expect(tab(1)).toHaveClass(/\bdone\b/);
    await dlg.locator('[data-x="0:undo"]').click();
    await expect(dlg).toHaveCount(0);
    await expectRedo(page, 'Draw fixed voxels');
    await expectSaved(page, problem, saved);
    expect(await starts(page, board)).toEqual(startsBefore);

    // ---- Undo answered before the other: it closes the rest at once ----
    await clickCell(page, [1, 4, 0]);
    await expect(dlg).toBeVisible();
    await page.keyboard.press('ControlOrMeta+z');
    await expect(dlg).toHaveCount(0);
    await expectRedo(page, 'Draw fixed voxels');
    expect(await starts(page, board)).toEqual(startsBefore);

    // ---- Esc keeps the edit ----
    await clickCell(page, [1, 4, 0]);
    await expect(dlg).toBeVisible();
    await page.keyboard.press('Escape');
    await expect(dlg).toHaveCount(0);
    await settled(page);
    expect(await savedOf(page, problem)).toBe(0);
  } finally {
    await a.close();
  }
});
