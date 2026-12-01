// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge page played (docs/CHALLENGE-PLAN.md, stage 4), in Google
// Chrome over a --test build (playwright.challenge.config.ts): the test
// challenge's known solution dragged with the mouse, then with touch and
// Carry; Solved, the counter and the timer; Undo, Redo and Restart; the
// game kept over a reload; the line past the record limit; a game with too
// many actions begun again; an unknown id.

import { expect, test } from '@playwright/test';
import type { Page } from '@playwright/test';

const PLAY = '/challenge/play/?c=test-nested';

/** The most actions a recorded game's log may hold (src/challenge/solve-format.ts's MAX_LOG). */
const MAX_LOG = 4000;

/** A shift in cells, y up as the board draws it. */
type Step = [number, number];

/** The middle of the board's floor cell (x, y), in the page's pixels. */
async function cellAt(page: Page, x: number, y: number): Promise<{ x: number; y: number }> {
  const box = await page
    .locator(`#chBoard .pl-cell[data-at="${String(x)},${String(y)},0"]`)
    .boundingBox();
  if (box === null) {
    throw new Error(`no floor cell ${String(x)},${String(y)}`);
  }
  return { x: box.x + box.width / 2, y: box.y + box.height / 2 };
}

/** The board's cell size in pixels. */
async function cellSize(page: Page): Promise<number> {
  return Number(await page.locator('#chBoard svg').getAttribute('data-cell'));
}

/**
 * The pointer's way from cell (x, y): through each point of `path` (shifts
 * in cells from there, y up), a few small steps between them.
 */
async function way(
  page: Page,
  x: number,
  y: number,
  path: Step[],
): Promise<{ x: number; y: number }[]> {
  const from = await cellAt(page, x, y);
  const sc = await cellSize(page);
  const points = [from];
  let last: Step = [0, 0];
  for (const to of path) {
    for (let k = 1; k <= 6; k++) {
      const dx = last[0] + ((to[0] - last[0]) * k) / 6;
      const dy = last[1] + ((to[1] - last[1]) * k) / 6;
      points.push({ x: from.x + dx * sc, y: from.y - dy * sc });
    }
    last = to;
  }
  return points;
}

/** Drags the piece on cell (x, y) with the mouse along `path`. */
async function drag(page: Page, x: number, y: number, path: Step[]): Promise<void> {
  const points = await way(page, x, y, path);
  const [first, ...rest] = points;
  if (first === undefined) {
    return;
  }
  await page.mouse.move(first.x, first.y);
  await page.mouse.down();
  for (const p of rest) {
    await page.mouse.move(p.x, p.y);
  }
  await page.mouse.up();
}

/** Drags the piece on cell (x, y) with a finger along `path` (Chrome's touch events). */
async function touchDrag(page: Page, x: number, y: number, path: Step[]): Promise<void> {
  const points = await way(page, x, y, path);
  const cdp = await page.context().newCDPSession(page);
  const [first, ...rest] = points;
  if (first === undefined) {
    return;
  }
  await cdp.send('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: [first] });
  for (const p of rest) {
    await cdp.send('Input.dispatchTouchEvent', { type: 'touchMove', touchPoints: [p] });
  }
  await cdp.send('Input.dispatchTouchEvent', { type: 'touchEnd', touchPoints: [] });
  await cdp.detach();
}

/** Where each piece is, as the board says. */
async function places(page: Page): Promise<string> {
  return (await page.locator('#chBoard').getAttribute('data-places')) ?? '';
}

// the test challenge (slide_relaxed_heart with nested slides): piece 0 the
// Heart at (6,0), 1 the cup at (0,0), 2 the piece in the cup at (1,0)
const START = '6,0,0 0,0,0 1,0,0 6,6,0 12,6,0';

async function open(page: Page): Promise<void> {
  await page.goto(PLAY);
  await expect(page.locator('#chBoard .pl-piece')).toHaveCount(5);
  await expect(page.locator('#chTitle')).toHaveText('Test: a cup and a heart');
}

async function solved(page: Page): Promise<void> {
  await expect(page.locator('#chSolved')).toHaveText(/^Solved in 3 moves, in \d+:\d\d$/);
  await expect(page.locator('#chBoard')).toHaveAttribute('data-solved', '1');
  await expect(page.locator('#chLive')).toHaveText(/^Solved in 3 moves, in \d+:\d\d\.$/);
  await expect(page.locator('#chMoves')).toHaveText('3 moves');
  await expect(page.locator('#chOver')).toBeHidden();
  // the timer stopped at the solve; nothing moves any more
  const time = await page.locator('#chTime').textContent();
  await page.waitForTimeout(1100);
  await expect(page.locator('#chTime')).toHaveText(time ?? '');
  await expect(page.locator('#chUndo')).toBeDisabled();
  await expect(page.locator('#chRedo')).toBeDisabled();
  const before = await places(page);
  await drag(page, 0, 6, [[0, -6]]);
  expect(await places(page)).toBe(before);
}

test('the known solution dragged with the mouse solves the test challenge', async ({ page }) => {
  const errors: string[] = [];
  page.on('pageerror', (e) => errors.push(e.message));
  await open(page);
  expect(await places(page)).toBe(START);
  await expect(page.locator('#chTime')).toHaveText('0:00');
  // the cup up alone, leaving its piece
  await drag(page, 0, 0, [[0, 6]]);
  await expect(page.locator('#chMoves')).toHaveText('1 move');
  // the timer runs from the first move
  await expect(page.locator('#chTime')).toHaveText('0:01', { timeout: 3000 });
  // the piece up and round the corner into the Heart's pocket's place
  await drag(page, 1, 0, [
    [0, 1],
    [-1, 1],
  ]);
  await expect(page.locator('#chMoves')).toHaveText('2 moves');
  // the Heart left, round the piece
  await drag(page, 6, 0, [[-6, 0]]);
  await solved(page);
  expect(errors).toEqual([]);
});

test('with touch and Carry the cup carries its piece', async ({ browser }) => {
  const context = await browser.newContext({
    hasTouch: true,
    viewport: { width: 900, height: 700 },
  });
  const page = await context.newPage();
  await open(page);
  await page.locator('#chCarry').tap();
  await expect(page.locator('#chCarry')).toHaveAttribute('aria-pressed', 'true');
  // the cup up with its piece in it
  await touchDrag(page, 0, 0, [[0, 6]]);
  expect(await places(page)).toBe('6,0,0 0,6,0 1,6,0 6,6,0 12,6,0');
  await page.locator('#chCarry').tap();
  // the piece down out of the cup and left, then the Heart left
  await touchDrag(page, 2, 7, [
    [0, -5],
    [-1, -5],
  ]);
  await touchDrag(page, 6, 0, [[-6, 0]]);
  await solved(page);
  await context.close();
});

test('Undo, Redo and Restart; the game kept over a reload', async ({ page }) => {
  await open(page);
  await expect(page.locator('#chUndo')).toBeDisabled();
  await expect(page.locator('#chRestart')).toBeDisabled();
  await drag(page, 0, 0, [[0, 6]]);
  await drag(page, 1, 0, [[0, 1]]);
  await expect(page.locator('#chMoves')).toHaveText('2 moves');
  const two = await places(page);
  await page.locator('#chUndo').click();
  await expect(page.locator('#chMoves')).toHaveText('1 move');
  expect(await places(page)).toBe('6,0,0 0,6,0 1,0,0 6,6,0 12,6,0');
  await page.locator('#chRedo').click();
  await expect(page.locator('#chMoves')).toHaveText('2 moves');
  expect(await places(page)).toBe(two);
  // the piece dragged again goes on with its move: still two
  await drag(page, 1, 1, [[-1, 0]]);
  await expect(page.locator('#chMoves')).toHaveText('2 moves');
  const kept = await places(page);
  // a reload keeps the game, its timer running
  await page.reload();
  await expect(page.locator('#chBoard .pl-piece')).toHaveCount(5);
  await expect(page.locator('#chMoves')).toHaveText('2 moves');
  expect(await places(page)).toBe(kept);
  await expect(page.locator('#chUndo')).toBeEnabled();
  await expect(page.locator('#chTime')).not.toHaveText('0:00', { timeout: 3000 });
  // Restart asks first; Cancel keeps the game
  await page.locator('#chRestart').click();
  await expect(page.locator('#chConfirm')).toBeVisible();
  await page.locator('#chConfirmNo').click();
  await expect(page.locator('#chConfirm')).toBeHidden();
  expect(await places(page)).toBe(kept);
  await page.locator('#chRestart').click();
  await page.locator('#chConfirmYes').click();
  await expect(page.locator('#chMoves')).toHaveText('0 moves');
  expect(await places(page)).toBe(START);
  await expect(page.locator('#chRestart')).toBeDisabled();
  // the Restart is kept too
  await page.reload();
  await expect(page.locator('#chBoard .pl-piece')).toHaveCount(5);
  expect(await places(page)).toBe(START);
});

test('past the record limit a line says the solve will not be recorded', async ({ page }) => {
  await open(page);
  // six moves, the cup and its piece in turn (the test challenge's limit is 5)
  const steps: [number, number, Step][] = [
    [0, 0, [0, 1]],
    [1, 0, [0, 1]],
    [0, 1, [0, 1]],
    [1, 1, [0, -1]],
    [0, 2, [0, -1]],
    [1, 0, [0, 1]],
  ];
  for (const [i, [x, y, by]] of steps.entries()) {
    await drag(page, x, y, [by]);
    await expect(page.locator('#chMoves')).toHaveText(
      `${String(i + 1)} ${i === 0 ? 'move' : 'moves'}`,
    );
    await expect(page.locator('#chOver')).toBeVisible({ visible: i + 1 > 5 });
  }
  await expect(page.locator('#chOver')).toHaveText('Over 5 moves: this solve will not be recorded');
  await page.locator('#chUndo').click();
  await expect(page.locator('#chOver')).toBeHidden();
});

test('a game with too many actions to be recorded can be begun again with Restart', async ({
  page,
}) => {
  await open(page);
  await drag(page, 0, 0, [[0, 1]]);
  await expect(page.locator('#chMoves')).toHaveText('1 move');
  // the game as the page keeps it, with a log one action past the limit: the move, then
  // Undo and Redo in turn
  await page.evaluate((limit) => {
    const key = Object.keys(localStorage).find((k) => k.startsWith('sl-challenge:test-nested:'));
    if (key === undefined) {
      throw new Error('the game is not kept');
    }
    const kept = JSON.parse(localStorage.getItem(key) ?? '{}') as { log: unknown[]; t: number[] };
    while (kept.log.length <= limit) {
      kept.log.push(kept.log.length % 2 === 1 ? 'u' : 'r');
      kept.t.push(kept.t.length * 200);
    }
    localStorage.setItem(key, JSON.stringify(kept));
  }, MAX_LOG);
  await page.reload();
  await expect(page.locator('#chBoard .pl-piece')).toHaveCount(5);
  await expect(page.locator('#chOver')).toHaveText(
    `Over ${MAX_LOG.toLocaleString('en-US')} actions: this game will not be recorded. Restart begins a new one`,
  );
  // nothing undoes it
  await page.locator('#chUndo').click();
  await expect(page.locator('#chMoves')).toHaveText('0 moves');
  await expect(page.locator('#chOver')).toBeVisible();
  // Restart is offered even with the pieces at the start, and says it is a new game
  await expect(page.locator('#chRestart')).toBeEnabled();
  await page.locator('#chRestart').click();
  await expect(page.locator('#chConfirmText')).toContainText('too many actions to be recorded');
  await page.locator('#chConfirmYes').click();
  await expect(page.locator('#chOver')).toBeHidden();
  await expect(page.locator('#chMoves')).toHaveText('0 moves');
  await expect(page.locator('#chTime')).toHaveText('0:00');
  await expect(page.locator('#chRestart')).toBeDisabled();
  // the new game has a log of its own
  await drag(page, 0, 0, [[0, 1]]);
  await expect(page.locator('#chMoves')).toHaveText('1 move');
  await expect(page.locator('#chOver')).toBeHidden();
  const kept = await page.evaluate(() => {
    const key = Object.keys(localStorage).find((k) => k.startsWith('sl-challenge:test-nested:'));
    return (JSON.parse(localStorage.getItem(key ?? '') ?? '{}') as { log: unknown[] }).log.length;
  });
  expect(kept).toBe(1);
});

test('an unknown challenge links to the challenges', async ({ page }) => {
  await page.goto('/challenge/play/?c=nothing');
  await expect(page.locator('#chUnknown')).toBeVisible();
  await expect(page.locator('#chUnknown a')).toHaveAttribute('href', '/challenge/');
  await expect(page.locator('#chMain')).toBeHidden();
});
