// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge page in its puzzle's look (docs/PLAN_FINISHED/CHALLENGE-PLAN.md, stage
// 11), in Google Chrome over a --test build (playwright.challenge.config.ts,
// whose preview server serves the site's puzzle folder): 8 Heart's pieces,
// floor and tray border drawn with their pictures, every one loaded (no
// broken picture, no failed request), the logo's border picture on the
// tray, no names, no goal outlines or tint, no lines between the floor's
// cells, no Carry button; the header line centered; the game's buttons at
// the board's top right, one column, in their order, no clock (the goal,
// shown at first, hidden); Show goal
// puts them in columns of three (a seventh would start a third) and the finished tray
// under them, about a third of the width with a gap; Hide goal takes it
// away. A phone's screen is phone.spec.ts's.
// With the goal shown a game of the test challenge carries with Shift and
// is recorded by the specs' API as before. Climb Pro's boards, in trays
// of three sizes, each draw their own tray's floor and border.

import { expect, test } from '@playwright/test';
import type { Page } from '@playwright/test';

import { drag, places } from './drag.ts';

/** The specs' API (playwright.challenge.config.ts's API_PORT). */
const API = 'http://localhost:4792';

/** What failed to load, from now on: the page's errors and every 4xx or 5xx reply. */
function failures(page: Page): string[] {
  const bad: string[] = [];
  page.on('pageerror', (e) => bad.push(e.message));
  page.on('response', (r) => {
    if (r.status() >= 400 && !r.url().endsWith('/favicon.jpg')) {
      bad.push(`${String(r.status())} ${r.url()}`);
    }
  });
  return bad;
}

/** The pictures drawn in `board` that did not load (a broken picture), and how many there are. */
async function brokenPictures(page: Page, board: string): Promise<{ n: number; broken: string[] }> {
  return page.evaluate(async (sel) => {
    const hrefs = [...document.querySelectorAll(`${sel} image`)].map(
      (im) => im.getAttribute('href') ?? '',
    );
    const broken: string[] = [];
    for (const href of new Set(hrefs)) {
      const probe = new Image();
      probe.src = href;
      try {
        await probe.decode();
      } catch {
        broken.push(href);
      }
      if (probe.naturalWidth === 0) {
        broken.push(href);
      }
    }
    return { n: hrefs.length, broken };
  }, board);
}

/** An element's box, or a failure. */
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

/** The game's five, in their order: Moves, Undo, Redo, Restart, Show goal (no clock: stage 11). */
const GAME = ['#chMoves', '#chUndo', '#chRedo', '#chRestart', '#chGoal'];

/** The boxes of the game's five, in their order. */
async function buttons(
  page: Page,
): Promise<{ x: number; y: number; width: number; height: number }[]> {
  const out = [];
  for (const sel of GAME) {
    out.push(await box(page, sel));
  }
  return out;
}

test.describe('8 Heart in its look', () => {
  test.beforeEach(async ({ context }) => {
    // the API is not this spec's: every call fails, as with no network
    await context.route('**/v1/**', (route) => route.abort());
  });

  test('the pieces, the floor and the border with their pictures; no names, goals or Carry', async ({
    page,
  }) => {
    await page.setViewportSize({ width: 1400, height: 900 });
    const bad = failures(page);
    await page.goto('/challenge/play/?c=heart8-b1');
    await expect(page.locator('#chBoard .pl-piece')).toHaveCount(20);
    await page.waitForLoadState('networkidle');
    const { n, broken } = await brokenPictures(page, '#chBoard');
    // 20 pieces, the floor and the border
    expect(n).toBe(22);
    expect(broken).toEqual([]);
    await expect(page.locator('#chBoard .pl-borderpic image')).toHaveAttribute(
      'href',
      '/challenge/puzzles/heart8-v2/tray-border.webp',
    );
    await expect(page.locator('#chBoard .pl-tray')).toHaveAttribute(
      'data-border',
      /^round:smooth:#[0-9a-f]{6}:image:2$/,
    );
    await expect(page.locator('#chBoard .pl-picture image')).toHaveAttribute(
      'href',
      '/challenge/puzzles/heart8-v2/tray-floor.webp',
    );
    await expect(page.locator('#chBoard .pl-name')).toHaveCount(0);
    await expect(page.locator('#chBoard .pl-goal')).toHaveCount(0);
    await expect(page.locator('#chBoard .pl-mark')).toHaveCount(0);
    await expect(page.locator('#chCarry')).toHaveCount(0);
    // no lines between the floor's cells (the walls' foot, the floor's own edge, stays)
    await expect(page.locator('#chBoard .pl-floor g .pl-grid')).toHaveCount(0);
    await expect(page.locator('#chBoard .pl-floor > .pl-grid')).toHaveCount(1);
    // the logo's rim: the tray reaches two cells past the floor at the top
    const cell = Number(await page.locator('#chBoard svg').getAttribute('data-cell'));
    const tray = await box(page, '#chBoard .pl-trayline');
    const floor = await box(page, '#chBoard .pl-hollow');
    expect(floor.y - tray.y).toBeGreaterThan(1.8 * cell);
    expect(bad).toEqual([]);
  });

  test("the header centered on one line; the buttons at the board's top right, one column", async ({
    page,
  }) => {
    await page.setViewportSize({ width: 1400, height: 900 });
    await page.goto('/challenge/play/?c=heart8-b1');
    await expect(page.locator('#chBoard .pl-piece')).toHaveCount(20);
    // the goal is shown at first: hidden, the buttons are one column
    await page.locator('#chGoal').click();
    await expect(page.locator('#chGoalFrame')).toBeHidden();
    // the link, the title and the credit on one line, twice their first size, centered as one
    const back = await box(page, '.ch-top .ch-back');
    const title = await box(page, '#chTitle');
    const credit = await box(page, '#chCredit');
    expect(Math.abs(back.y + back.height / 2 - (title.y + title.height / 2))).toBeLessThan(8);
    expect(Math.abs(credit.y + credit.height / 2 - (title.y + title.height / 2))).toBeLessThan(8);
    const left = back.x;
    const right = credit.x + credit.width;
    expect(Math.abs((left + right) / 2 - 700)).toBeLessThan(3);
    expect(await page.locator('#chTitle').evaluate((e) => getComputedStyle(e).fontSize)).toBe(
      '40px',
    );
    // Moves, Undo, Redo, Restart, Show goal: one column, top to bottom; no clock
    await expect(page.locator('#chTime')).toHaveCount(0);
    const order = await buttons(page);
    for (const [i, b] of order.entries()) {
      expect(b.x).toBe(order[0]?.x);
      expect(b.width).toBe(order[0]?.width);
      if (i > 0) {
        expect(b.y).toBeGreaterThan((order[i - 1]?.y ?? 0) + (order[i - 1]?.height ?? 0) - 1);
      }
    }
    // right of the board, a gap between, level with its top
    const board = await box(page, '#chBoard svg');
    const first = order[0] ?? board;
    expect(first.x).toBeGreaterThanOrEqual(board.x + board.width + 16);
    expect(Math.abs(first.y - board.y)).toBeLessThan(12);
  });

  test('Show goal: the buttons in columns of three, the goal under them, a third of the width', async ({
    page,
  }) => {
    await page.setViewportSize({ width: 1400, height: 900 });
    const bad = failures(page);
    await page.goto('/challenge/play/?c=heart8-b1');
    await expect(page.locator('#chBoard .pl-piece')).toHaveCount(20);
    // shown at first; hidden, the board as wide as it gets
    await expect(page.locator('#chGoalFrame')).toBeVisible();
    await expect(page.locator('#chGoal')).toHaveText('Hide goal');
    await page.locator('#chGoal').click();
    await expect(page.locator('#chGoalFrame')).toBeHidden();
    await expect(page.locator('#chGoal')).toHaveText('Show goal');
    await expect(page.locator('#chGoal')).toHaveAttribute('aria-expanded', 'false');
    // the board drawn again in its wider room: measured once it has settled
    await expect
      .poll(async () => {
        const a = (await box(page, '#chBoard svg')).width;
        await page.waitForTimeout(100);
        return a === (await box(page, '#chBoard svg')).width;
      })
      .toBe(true);
    const before = await box(page, '#chBoard svg');
    const all = (await box(page, '#chBoards')).width;
    await page.locator('#chGoal').click();
    await expect(page.locator('#chGoal')).toHaveAttribute('aria-expanded', 'true');
    await expect(page.locator('#chGoal')).toHaveText('Hide goal');
    await expect(page.locator('#chGoalBoard .pl-piece')).toHaveCount(20);
    await page.waitForLoadState('networkidle');
    // Moves, Undo, Redo in the first column; Restart, Hide goal in the second
    const [moves, undo, redo, restart, goalButton] = await buttons(page);
    for (const b of [undo, redo]) {
      expect(b?.x).toBe(moves?.x);
    }
    expect(goalButton?.x).toBe(restart?.x);
    expect(restart?.x ?? 0).toBeGreaterThan((moves?.x ?? 0) + (moves?.width ?? 0));
    expect(restart?.y).toBe(moves?.y);
    expect(goalButton?.y).toBe(undo?.y);
    // the goal's side about a third of the width, the board on its left, a gap between
    const side = await box(page, '#chSide');
    const board = await box(page, '#chBoard svg');
    expect(side.width / all).toBeGreaterThan(0.28);
    expect(side.width / all).toBeLessThan(0.38);
    expect(side.x).toBeGreaterThanOrEqual(board.x + board.width + 16);
    expect(board.width).toBeLessThan(before.width);
    // the goal's board under the buttons, inside the side, overlapping nothing
    const bar = await box(page, '#chPlayBar');
    const drawn = await box(page, '#chGoalBoard svg');
    expect(drawn.y).toBeGreaterThanOrEqual(bar.y + bar.height);
    expect(drawn.x).toBeGreaterThanOrEqual(side.x - 1);
    expect(drawn.x + drawn.width).toBeLessThanOrEqual(side.x + side.width + 1);
    expect(drawn.y + drawn.height).toBeLessThanOrEqual(900);
    expect(drawn.width / all).toBeGreaterThan(0.25);
    await expect(page.locator('#chGoalBoard .pl-floor g .pl-grid')).toHaveCount(0);
    const { n, broken } = await brokenPictures(page, '#chGoalBoard');
    expect(n).toBe(22);
    expect(broken).toEqual([]);
    // more buttons go on in columns of three: a sixth under Hide goal, a seventh starts a third
    // column at the top (not a fixed two)
    const more = await page.evaluate(() => {
      const bar = document.getElementById('chPlayBar');
      const extras = [1, 2].map((i) => {
        const b = document.createElement('button');
        b.textContent = `Extra ${String(i)}`;
        bar?.append(b);
        return b;
      });
      const [sixth, seventh] = extras.map((b) => b.getBoundingClientRect());
      const style = bar === null ? null : getComputedStyle(bar);
      for (const b of extras) {
        b.remove();
      }
      return {
        sixth: { x: sixth?.x, y: sixth?.y },
        seventh: { x: seventh?.x, y: seventh?.y },
        flow: style?.gridAutoFlow,
        rows: style?.gridTemplateRows.split(' ').length,
      };
    });
    expect(more.flow).toBe('column');
    expect(more.rows).toBe(3);
    expect(more.sixth.x).toBe(restart?.x);
    expect(more.sixth.y).toBe(redo?.y);
    expect(more.seventh.y).toBe(moves?.y);
    expect(more.seventh.x ?? 0).toBeGreaterThan((restart?.x ?? 0) + (restart?.width ?? 0));
    // nothing on it moves; the board beside it still plays
    const goalPlaces = await page.locator('#chGoalBoard').getAttribute('data-places');
    const start = await places(page);
    // the Heart, with the pieces in its pockets, into the empty cell on its right
    await drag(page, 6, 6, [[6, 0]]);
    await expect(page.locator('#chMoves')).toHaveText('1 move');
    expect(await places(page)).not.toBe(start);
    await expect(page.locator('#chGoalBoard')).toHaveAttribute('data-places', goalPlaces ?? '');
    // Hide goal: one column again, the board as wide as before
    await page.locator('#chGoal').click();
    await expect(page.locator('#chGoalFrame')).toBeHidden();
    await expect(page.locator('#chGoal')).toHaveText('Show goal');
    await expect.poll(async () => (await box(page, '#chBoard svg')).width).toBe(before.width);
    const again = await buttons(page);
    expect(new Set(again.map((b) => b.x)).size).toBe(1);
    expect(bad).toEqual([]);
  });
});

test.describe("Climb Pro's trays", () => {
  test.beforeEach(async ({ context }) => {
    await context.route('**/v1/**', (route) => route.abort());
  });

  test("each board's tray in its own floor and border, the picture cropped to its size", async ({
    page,
  }) => {
    await page.setViewportSize({ width: 1400, height: 900 });
    const bad = failures(page);
    for (const [id, tray] of [
      ['climb12-b2', 'tray'],
      ['climb15-b1', 'tray-5x8'],
      ['climb24', 'tray-7x10'],
    ] as const) {
      await page.goto(`/challenge/play/?c=${id}`);
      await expect(page.locator('#chBoard .pl-picture image')).toHaveAttribute(
        'href',
        `/challenge/puzzles/climb-pro-v1/${tray}-floor.webp`,
      );
      await expect(page.locator('#chBoard .pl-borderpic image')).toHaveAttribute(
        'href',
        `/challenge/puzzles/climb-pro-v1/${tray}-border.webp`,
      );
      // the goal's board is the same tray's
      await expect(page.locator('#chGoalBoard .pl-picture image')).toHaveAttribute(
        'href',
        `/challenge/puzzles/climb-pro-v1/${tray}-floor.webp`,
      );
      await page.waitForLoadState('networkidle');
      expect((await brokenPictures(page, '#chBoard')).broken, id).toEqual([]);
    }
    expect(bad).toEqual([]);
  });
});

test('with the goal shown, a game that carries with Shift is recorded as before', async ({
  page,
  request,
}) => {
  const errors: string[] = [];
  page.on('pageerror', (e) => errors.push(e.message));
  await page.goto('/challenge/play/?c=test-nested');
  await expect(page.locator('#chBoard .pl-piece')).toHaveCount(5);
  // the goal is shown from the start
  await expect(page.locator('#chGoalBoard .pl-piece')).toHaveCount(5);
  // the board drawn again in its narrower room (its ResizeObserver's, two frames on at most)
  await page.evaluate(
    () =>
      new Promise<void>((done) => {
        requestAnimationFrame(() => {
          requestAnimationFrame(() => {
            done();
          });
        });
      }),
  );
  // Shift held: the cup carries its piece up (a path no other spec sends)
  await page.keyboard.down('Shift');
  await drag(page, 0, 0, [[0, 6]]);
  await page.keyboard.up('Shift');
  expect(await places(page)).toBe('6,0,0 0,6,0 1,6,0 6,6,0 12,6,0');
  await drag(page, 2, 7, [
    [0, -5],
    [-1, -5],
  ]);
  await drag(page, 6, 0, [[-6, 0]]);
  await expect(page.locator('#chBoard')).toHaveAttribute('data-solved', '1');
  await expect(page.locator('#chMoves')).toHaveText('3 moves');
  await expect(page.locator('#chDone')).toBeVisible();
  await expect(page.locator('#chDoneStatus')).toHaveText(
    /^\d+(st|nd|rd|th) of \d+ on Test: a cup and a heart\.$/,
  );
  const kept = await page.evaluate(
    () =>
      JSON.parse(localStorage.getItem('sl-challenge-solves') ?? '[]') as {
        state: string;
        moves: number;
        id?: string;
      }[],
  );
  expect(kept[0]?.state).toBe('recorded');
  expect(kept[0]?.moves).toBe(3);
  // as the API stores it: the first move names the cup and its piece, carried with Shift
  const stored = await request.get(`${API}/v1/solves/${kept[0]?.id ?? ''}`);
  expect(stored.ok()).toBe(true);
  const record = (await stored.json()) as { moves: number; log: unknown[] };
  expect(record.moves).toBe(3);
  const first = record.log[0];
  expect(Array.isArray(first) ? first.length : 0).toBe(4);
  expect(Array.isArray(first) ? first.slice(-2) : first).toEqual([0, 6]);
  expect(errors).toEqual([]);
});
