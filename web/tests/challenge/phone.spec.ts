// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge page on a phone (docs/PLAN_FINISHED/CHALLENGE-PLAN.md, stage 11;
// src/challenge/layout.ts), in Google Chrome with touch over a --test
// build: held upright, the move counter, Undo, Redo (as wide as each other,
// filling the room) and Menu above the board at the full width and the
// goal's board under it, all in the screen; held sideways, the board as
// high as the screen and beside it the goal (in the menu on a small phone,
// 667 x 375) with the counter, Menu, Undo and Redo under it, or the four
// over the tray's top corners where there is no room beside it; the menu (a modal dialog)
// with Restart (no clock), closed by Close, Escape or a tap outside, the
// focus back on Menu; a touch drag moves pieces and the counter follows,
// Undo and Redo on the page; Restart from the menu begins a new game,
// untimed until its first move; turning the phone keeps the game.

import { expect, test } from '@playwright/test';
import type { Browser, BrowserContext, Page } from '@playwright/test';

import { places, touchDrag } from './drag.ts';

/** A box, or a failure. */
async function box(
  page: Page,
  sel: string,
): Promise<{ x: number; y: number; width: number; height: number }> {
  const b = await page.locator(sel).boundingBox();
  if (b === null) {
    throw new Error(`${sel} is not shown`);
  }
  return b;
}

/** A phone's context, held upright (390 x 844) or sideways (844 x 390), every API call failing. */
async function phone(
  browser: Browser,
  width: number,
  height: number,
): Promise<{ context: BrowserContext; page: Page }> {
  const context = await browser.newContext({
    viewport: { width, height },
    hasTouch: true,
    isMobile: true,
  });
  await context.route('**/v1/**', (route) => route.abort());
  return { context, page: await context.newPage() };
}

/**
 * Held sideways, the counter, Menu, Undo and Redo in the column beside the
 * board: right of it, below `under`, in this order (left to right, then
 * top to bottom), all in the screen.
 */
async function expectSideButtons(
  page: Page,
  board: { x: number; width: number },
  width: number,
  height: number,
  under: number,
): Promise<void> {
  const boxes = [];
  for (const sel of ['#chMovesTag', '#chMenuBtn', '#chUndo', '#chRedo']) {
    await expect(page.locator(`#chSideBar > ${sel}`)).toBeVisible();
    boxes.push(await box(page, sel));
  }
  for (const b of boxes) {
    expect(b.x).toBeGreaterThanOrEqual(board.x + board.width + 12);
    expect(b.y).toBeGreaterThanOrEqual(under);
    expect(b.x + b.width).toBeLessThanOrEqual(width);
    expect(b.y + b.height).toBeLessThanOrEqual(height);
    expect(b.height).toBeGreaterThanOrEqual(36);
  }
  for (let i = 1; i < boxes.length; i++) {
    const [a, b] = [boxes[i - 1], boxes[i]];
    if (a !== undefined && b !== undefined) {
      expect(b.y > a.y + 1 || (Math.abs(b.y - a.y) <= 1 && b.x > a.x)).toBe(true);
    }
  }
}

/** When the kept game of the test challenge began: null before its first move. */
async function kept(page: Page): Promise<number | null> {
  return page.evaluate(() => {
    const key = Object.keys(localStorage).find((k) => k.startsWith('sl-challenge:test-nested:'));
    return (JSON.parse(localStorage.getItem(key ?? '') ?? '{"t0":null}') as { t0: number | null })
      .t0;
  });
}

/** The page's errors, from now on. */
function errors(page: Page): string[] {
  const bad: string[] = [];
  page.on('pageerror', (e) => bad.push(e.message));
  return bad;
}

test('held upright: the counter, Undo, Redo and Menu above the board, the goal under it, all in the screen', async ({
  browser,
}) => {
  const { context, page } = await phone(browser, 390, 844);
  const bad = errors(page);
  await page.goto('/challenge/play/?c=heart8-b1');
  await expect(page.locator('#chBoard .pl-piece')).toHaveCount(20);
  await expect(page.locator('body')).toHaveClass(/ch-upright/);
  // no header, no buttons beside the board, no notes on the screen
  await expect(page.locator('.ch-top')).toBeHidden();
  await expect(page.locator('#chSide')).toBeHidden();
  await expect(page.locator('#chNotes')).toBeHidden();
  const board = await box(page, '#chBoard svg');
  const tag = await box(page, '#chMovesTag');
  const menu = await box(page, '#chMenuBtn');
  // the board at the full width
  expect(board.width).toBeGreaterThan(390 - 24);
  expect(board.x + board.width).toBeLessThanOrEqual(390);
  // the counter on the left and Menu on the right, above the board
  await expect(page.locator('#chMovesTag')).toHaveText('0 moves');
  expect(tag.y + tag.height).toBeLessThanOrEqual(board.y);
  expect(menu.y + menu.height).toBeLessThanOrEqual(board.y);
  expect(tag.x).toBeLessThan(40);
  expect(menu.x + menu.width).toBeGreaterThan(390 - 40);
  // Undo and Redo between them, as wide as each other, filling the room they leave
  const undo = await box(page, '#chBoards > #chUndo');
  const redo = await box(page, '#chBoards > #chRedo');
  expect(undo.x).toBeGreaterThan(tag.x + tag.width);
  expect(redo.x).toBeGreaterThan(undo.x + undo.width);
  expect(menu.x).toBeGreaterThan(redo.x + redo.width);
  expect(Math.abs(undo.width - redo.width)).toBeLessThanOrEqual(1);
  expect(menu.x - (tag.x + tag.width) - undo.width - redo.width).toBeLessThanOrEqual(24);
  for (const b of [undo, redo]) {
    expect(b.y + b.height).toBeLessThanOrEqual(board.y);
    expect(Math.abs(b.height - menu.height)).toBeLessThanOrEqual(1);
  }
  // the goal under the board, its label first, all of it in the screen
  await expect(page.locator('#chGoalLabel')).toHaveText('Goal');
  await expect(page.locator('#chGoalBoard .pl-piece')).toHaveCount(20);
  const label = await box(page, '#chGoalLabel');
  const goal = await box(page, '#chGoalBoard svg');
  expect(label.y).toBeGreaterThanOrEqual(board.y + board.height);
  expect(goal.y).toBeGreaterThanOrEqual(label.y + label.height);
  expect(goal.y + goal.height).toBeLessThanOrEqual(844);
  expect(goal.width).toBeLessThanOrEqual(board.width + 1);
  // the menu: Restart and the way back, no clock, no goal in it
  await page.locator('#chMenuBtn').tap();
  const dialog = page.locator('#chMenu');
  await expect(dialog).toBeVisible();
  await expect(page.locator('#chTime')).toHaveCount(0);
  await expect(dialog.locator('#chRestart')).toBeVisible();
  await expect(dialog.locator('#chUndo, #chRedo')).toHaveCount(0);
  await expect(dialog.locator('#chGoal')).toBeHidden();
  await expect(dialog.locator('#chGoalBoard')).toHaveCount(0);
  await expect(dialog.locator('a[href="/challenge/"]')).toBeVisible();
  await expect(dialog.locator('.ch-how summary')).toHaveText('How to play');
  // the focus in the menu; Escape closes it and gives the focus back to Menu
  expect(
    await page.evaluate(() => document.getElementById('chMenu')?.contains(document.activeElement)),
  ).toBe(true);
  await page.keyboard.press('Escape');
  await expect(dialog).toBeHidden();
  await expect(page.locator('#chMenuBtn')).toBeFocused();
  // a tap outside it closes it too, and Close
  await page.locator('#chMenuBtn').tap();
  await expect(dialog).toBeVisible();
  await page.mouse.click(195, 20);
  await expect(dialog).toBeHidden();
  await page.locator('#chMenuBtn').tap();
  await page.locator('#chMenuClose').tap();
  await expect(dialog).toBeHidden();
  expect(bad).toEqual([]);
  await context.close();
});

test('held sideways: the board as high as the screen, the goal beside it, the counter, Menu, Undo and Redo under the goal', async ({
  browser,
}) => {
  const { context, page } = await phone(browser, 844, 390);
  const bad = errors(page);
  await page.goto('/challenge/play/?c=heart8-b1');
  await expect(page.locator('#chBoard .pl-piece')).toHaveCount(20);
  await expect(page.locator('body')).toHaveClass(/ch-sideways/);
  await expect(page.locator('.ch-top')).toBeHidden();
  await expect(page.locator('#chSide')).toBeHidden();
  // the height limits the board: it takes nearly all of it
  const board = await box(page, '#chBoard svg');
  expect(board.height).toBeGreaterThan(390 - 24);
  expect(board.y).toBeGreaterThanOrEqual(0);
  expect(board.y + board.height).toBeLessThanOrEqual(390);
  // the goal with its label in the width the board leaves, a gap between, all in the screen
  await expect(page.locator('body')).toHaveClass(/ch-sidecol/);
  await expect(page.locator('#chGoalBox #chGoalBoard .pl-piece')).toHaveCount(20);
  const label = await box(page, '#chGoalLabel');
  const goal = await box(page, '#chGoalBoard svg');
  expect(goal.x).toBeGreaterThanOrEqual(board.x + board.width + 12);
  expect(label.x).toBeGreaterThanOrEqual(board.x + board.width);
  expect(goal.y).toBeGreaterThanOrEqual(label.y + label.height);
  expect(goal.x + goal.width).toBeLessThanOrEqual(844);
  expect(goal.y + goal.height).toBeLessThanOrEqual(390);
  // at 8 px a cell or more
  const cell = Number(await page.locator('#chBoard svg').getAttribute('data-cell'));
  expect((goal.width / board.width) * cell).toBeGreaterThanOrEqual(8);
  // the four buttons under the goal, beside the board, in the screen
  await expectSideButtons(page, board, 844, 390, goal.y + goal.height);
  // the menu: Restart, no clock, no goal in it
  await page.locator('#chMenuBtn').tap();
  const dialog = page.locator('#chMenu');
  await expect(dialog).toBeVisible();
  await expect(page.locator('#chTime')).toHaveCount(0);
  await expect(dialog.locator('#chRestart')).toBeVisible();
  await expect(dialog.locator('#chUndo, #chRedo')).toHaveCount(0);
  await expect(dialog.locator('#chGoalBoard')).toHaveCount(0);
  await page.locator('#chMenuClose').tap();
  await expect(dialog).toBeHidden();
  expect(bad).toEqual([]);
  await context.close();
});

test('held sideways on a small phone the goal is in the menu, beside its buttons; the four beside the board', async ({
  browser,
}) => {
  const { context, page } = await phone(browser, 667, 375);
  const bad = errors(page);
  await page.goto('/challenge/play/?c=heart8-b1');
  await expect(page.locator('#chBoard .pl-piece')).toHaveCount(20);
  await expect(page.locator('body')).toHaveClass(/ch-sideways/);
  await expect(page.locator('body')).not.toHaveClass(/ch-goalside/);
  await expect(page.locator('#chGoalBox #chGoalBoard')).toHaveCount(0);
  const board = await box(page, '#chBoard svg');
  expect(board.height).toBeGreaterThan(375 - 24);
  // no room for the goal beside the board, but for the buttons: there, the label hidden
  await expect(page.locator('body')).toHaveClass(/ch-sidecol/);
  await expect(page.locator('#chGoalLabel')).toBeHidden();
  await expectSideButtons(page, board, 667, 375, 0);
  await page.locator('#chMenuBtn').tap();
  const dialog = page.locator('#chMenu');
  await expect(dialog).toBeVisible();
  await expect(dialog.locator('#chGoalBoard .pl-piece')).toHaveCount(20);
  // the goal is drawn again once the open menu gives it its room: measured when it has settled
  await expect
    .poll(async () => {
      const a = await page.locator('#chGoalBoard svg').boundingBox();
      await page.waitForTimeout(100);
      const b = await page.locator('#chGoalBoard svg').boundingBox();
      return a !== null && b !== null && a.width === b.width;
    })
    .toBe(true);
  const goal = await box(page, '#chGoalBoard svg');
  const restart = await box(page, '#chRestart');
  expect(goal.x).toBeGreaterThan(restart.x + restart.width);
  expect(goal.y + goal.height).toBeLessThanOrEqual(375);
  await page.locator('#chMenuClose').tap();
  await expect(dialog).toBeHidden();
  expect(bad).toEqual([]);
  await context.close();
});

test("held sideways with no room beside the board, the four over the tray's top corners", async ({
  browser,
}) => {
  // a wide board on a screen held sideways lower than any phone's: the width it leaves is too narrow
  const { context, page } = await phone(browser, 480, 320);
  const bad = errors(page);
  await page.goto('/challenge/play/?c=kuroko-dairu');
  await expect(page.locator('#chBoard .pl-piece').first()).toBeVisible();
  await expect(page.locator('body')).toHaveClass(/ch-sideways/);
  await expect(page.locator('body')).not.toHaveClass(/ch-sidecol/);
  // on the tray's rim above the floor, the counter at the left, Menu, Undo and Redo at the right
  const tray = await box(page, '#chBoard .pl-trayline');
  const floor = await box(page, '#chBoard .pl-hollow');
  const tag = await box(page, '#chMovesTag');
  const undo = await box(page, '#chUndo');
  const redo = await box(page, '#chRedo');
  const menu = await box(page, '#chMenuBtn');
  for (const b of [tag, undo, redo, menu]) {
    expect(b.y).toBeGreaterThanOrEqual(tray.y);
    expect(b.y + b.height).toBeLessThanOrEqual(floor.y + 1);
    expect(b.x).toBeGreaterThanOrEqual(tray.x);
    expect(b.x + b.width).toBeLessThanOrEqual(tray.x + tray.width);
  }
  expect(tag.x + tag.width).toBeLessThan(tray.x + tray.width / 2);
  expect(menu.x).toBeGreaterThan(tag.x + tag.width);
  expect(undo.x).toBeGreaterThan(menu.x + menu.width);
  expect(redo.x).toBeGreaterThan(undo.x + undo.width);
  expect(bad).toEqual([]);
  await context.close();
});

for (const [held, width, height] of [
  ['upright', 390, 844],
  ['sideways', 844, 390],
] as const) {
  test(`held ${held}: a touch drag moves, the counter follows, Restart from the menu begins again`, async ({
    browser,
  }) => {
    const { context, page } = await phone(browser, width, height);
    const bad = errors(page);
    await page.goto('/challenge/play/?c=test-nested');
    await expect(page.locator('#chBoard .pl-piece')).toHaveCount(5);
    const start = await places(page);
    // the cup up alone, leaving its piece
    await touchDrag(page, 0, 0, [[0, 6]]);
    expect(await places(page)).toBe('6,0,0 0,6,0 1,0,0 6,6,0 12,6,0');
    await expect(page.locator('#chMovesTag')).toHaveText('1 move');
    expect(await kept(page)).not.toBeNull();
    // Undo and Redo on the page, Undo off at the start and Redo at the end
    await expect(page.locator('#chRedo')).toBeDisabled();
    await page.locator('#chUndo').tap();
    await expect(page.locator('#chMovesTag')).toHaveText('0 moves');
    await expect(page.locator('#chUndo')).toBeDisabled();
    await page.locator('#chRedo').tap();
    await expect(page.locator('#chMovesTag')).toHaveText('1 move');
    await page.locator('#chMenuBtn').tap();
    await expect(page.locator('#chMenu')).toBeVisible();
    // Restart asks over the menu, then begins a new game, untimed until its first move
    await page.locator('#chRestart').tap();
    await expect(page.locator('#chConfirm')).toBeVisible();
    await page.locator('#chConfirmYes').tap();
    await expect(page.locator('#chConfirm')).toBeHidden();
    await expect(page.locator('#chMovesTag')).toHaveText('0 moves');
    await expect.poll(() => kept(page)).toBeNull();
    expect(await places(page)).toBe(start);
    await page.keyboard.press('Escape');
    await expect(page.locator('#chMenu')).toBeHidden();
    expect(bad).toEqual([]);
    await context.close();
  });
}

test('turning the phone keeps the game and lays the page out again', async ({ browser }) => {
  const { context, page } = await phone(browser, 390, 844);
  await page.goto('/challenge/play/?c=test-nested');
  await expect(page.locator('#chBoard .pl-piece')).toHaveCount(5);
  await touchDrag(page, 0, 0, [[0, 6]]);
  const moved = await places(page);
  await page.setViewportSize({ width: 844, height: 390 });
  await expect(page.locator('body')).toHaveClass(/ch-sideways/);
  await expect(page.locator('#chMovesTag')).toHaveText('1 move');
  expect(await places(page)).toBe(moved);
  await expect(page.locator('#chGoalBox #chGoalFrame')).toHaveCount(1);
  await expect(page.locator('body')).toHaveClass(/ch-goalside/);
  await page.setViewportSize({ width: 390, height: 844 });
  await expect(page.locator('body')).toHaveClass(/ch-upright/);
  await expect(page.locator('#chGoalBox #chGoalFrame')).toHaveCount(1);
  await expect(page.locator('#chGoalBoard .pl-piece')).toHaveCount(5);
  expect(await places(page)).toBe(moved);
  await context.close();
});
