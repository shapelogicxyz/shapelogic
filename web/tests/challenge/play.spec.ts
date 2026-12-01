// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge page played (docs/CHALLENGE-PLAN.md, stage 4), in Google
// Chrome over a --test build (playwright.challenge.config.ts): the test
// challenge's known solution dragged with the mouse, then with touch and
// Carry; Solved, the counter and the timer; Undo, Redo and Restart; the
// game kept over a reload; the line past the record limit; a game with too
// many actions, or begun over a year ago, begun again; an unknown id. The API is out of reach here
// (every call to it fails): what the page sends is submit.spec.ts's.

import { expect, test } from '@playwright/test';
import type { BrowserContext, Page } from '@playwright/test';

import { drag, places, touchDrag } from './drag.ts';
import type { Step } from './drag.ts';

const PLAY = '/challenge/play/?c=test-nested';

/** The most actions a recorded game's log may hold (src/challenge/solve-format.ts's MAX_LOG). */
const MAX_LOG = 4000;

/** Every call to the challenge API fails, as with no network. */
async function offline(context: BrowserContext): Promise<void> {
  await context.route('**/v1/**', (route) => route.abort());
}

test.beforeEach(async ({ context }) => {
  await offline(context);
});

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
  // the congratulations dialog (submit.spec.ts), closed with Esc
  await expect(page.locator('#chDone')).toBeVisible();
  await page.keyboard.press('Escape');
  await expect(page.locator('#chDone')).toBeHidden();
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
  await offline(context);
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

test('a game begun over a year ago says it will not be recorded, and is begun again by Restart', async ({
  page,
}) => {
  const sent: string[] = [];
  page.on('request', (r) => {
    if (new URL(r.url()).pathname === '/v1/solves') {
      sent.push(r.url());
    }
  });
  await open(page);
  await drag(page, 0, 0, [[0, 6]]);
  await expect(page.locator('#chMoves')).toHaveText('1 move');
  // the game as the page keeps it, its first move a year and two days ago (a record's times
  // reach 366 days: solve-format.ts's MAX_MS)
  await page.evaluate(() => {
    const key = Object.keys(localStorage).find((k) => k.startsWith('sl-challenge:test-nested:'));
    if (key === undefined) {
      throw new Error('the game is not kept');
    }
    const kept = JSON.parse(localStorage.getItem(key) ?? '{}') as { t0: number };
    kept.t0 = Date.now() - 367 * 24 * 3600 * 1000;
    localStorage.setItem(key, JSON.stringify(kept));
  });
  await page.reload();
  await expect(page.locator('#chMoves')).toHaveText('1 move');
  await expect(page.locator('#chOver')).toHaveText(
    'Begun over a year ago: this game will not be recorded. Restart begins a new one',
  );
  // solved: the dialog says it is not recorded, and nothing is sent
  await drag(page, 1, 0, [
    [0, 1],
    [-1, 1],
  ]);
  await drag(page, 6, 0, [[-6, 0]]);
  await expect(page.locator('#chBoard')).toHaveAttribute('data-solved', '1');
  await expect(page.locator('#chDone')).toBeVisible();
  await expect(page.locator('#chDoneStatus')).toHaveText(
    'Games of over a year from the first move are not recorded on the leaderboard.',
  );
  await expect(page.locator('#chName')).toBeHidden();
  await page.keyboard.press('Escape');
  // Restart begins a new game, which can be recorded
  await page.locator('#chRestart').click();
  await expect(page.locator('#chConfirmText')).toContainText('A new game');
  await page.locator('#chConfirmYes').click();
  await expect(page.locator('#chOver')).toBeHidden();
  await expect(page.locator('#chMoves')).toHaveText('0 moves');
  await expect(page.locator('#chTime')).toHaveText('0:00');
  expect(sent).toEqual([]);
});

test('Restart of an unsolved game begun over a year ago says it begins a new one', async ({
  page,
}) => {
  await open(page);
  await drag(page, 0, 0, [[0, 1]]);
  await expect(page.locator('#chMoves')).toHaveText('1 move');
  await page.evaluate(() => {
    const key = Object.keys(localStorage).find((k) => k.startsWith('sl-challenge:test-nested:'));
    const kept = JSON.parse(localStorage.getItem(key ?? '') ?? '{}') as { t0: number };
    kept.t0 = Date.now() - 367 * 24 * 3600 * 1000;
    localStorage.setItem(key ?? '', JSON.stringify(kept));
  });
  await page.reload();
  await expect(page.locator('#chOver')).toBeVisible();
  await page.locator('#chUndo').click();
  await expect(page.locator('#chMoves')).toHaveText('0 moves');
  await expect(page.locator('#chOver')).toBeVisible();
  await expect(page.locator('#chRestart')).toBeEnabled();
  await page.locator('#chRestart').click();
  await expect(page.locator('#chConfirmText')).toContainText('began over a year ago');
  await page.locator('#chConfirmYes').click();
  await expect(page.locator('#chOver')).toBeHidden();
  await expect(page.locator('#chMoves')).toHaveText('0 moves');
});

test('an unknown challenge links to the challenges', async ({ page }) => {
  await page.goto('/challenge/play/?c=nothing');
  await expect(page.locator('#chUnknown')).toBeVisible();
  await expect(page.locator('#chUnknown a')).toHaveAttribute('href', '/challenge/');
  await expect(page.locator('#chMain')).toBeHidden();
});
