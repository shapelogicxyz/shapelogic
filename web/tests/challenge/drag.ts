// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge page's specs' hands on the board (play.spec.ts,
// submit.spec.ts): drags with the mouse or a finger from a floor cell along
// shifts in cells, and where the board says each piece is.

import type { Page } from '@playwright/test';

/** A shift in cells, y up as the board draws it. */
export type Step = [number, number];

/** The middle of the board's floor cell (x, y), in the page's pixels. */
export async function cellAt(page: Page, x: number, y: number): Promise<{ x: number; y: number }> {
  const box = await page
    .locator(`#chBoard .pl-cell[data-at="${String(x)},${String(y)},0"]`)
    .boundingBox();
  if (box === null) {
    throw new Error(`no floor cell ${String(x)},${String(y)}`);
  }
  return { x: box.x + box.width / 2, y: box.y + box.height / 2 };
}

/** The board's cell size in pixels. */
export async function cellSize(page: Page): Promise<number> {
  return Number(await page.locator('#chBoard svg').getAttribute('data-cell'));
}

/**
 * The pointer's way from cell (x, y): through each point of `path` (shifts
 * in cells from there, y up), a few small steps between them.
 */
export async function way(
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
export async function drag(page: Page, x: number, y: number, path: Step[]): Promise<void> {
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
export async function touchDrag(page: Page, x: number, y: number, path: Step[]): Promise<void> {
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
export async function places(page: Page): Promise<string> {
  return (await page.locator('#chBoard').getAttribute('data-places')) ?? '';
}
