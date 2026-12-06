// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge page's solves recorded (docs/PLAN_FINISHED/CHALLENGE-PLAN.md, stage 6),
// in Google Chrome over a --test build that calls the specs' own API
// (playwright.challenge.config.ts: `wrangler dev --local`, a scratch
// state, the test challenge allowed): a solve sent and ranked, the
// congratulations dialog with focus in its name field, a refused name and
// a saved one; the API out of reach (its calls failed by the browser), the
// dialog's Retry and the pending solve sent once on the next visit; a
// solve past the record limit neither sent nor named, its moves
// downloaded; an untimed solve whose reply was lost, sent again with its
// resend key and named; a solve in a browser that refuses localStorage,
// timed and named all the same (the Checkpoint's findings 5 and 6); a
// solve with a push of a row (SLIDE-PUSH-PLAN.md stage 5), its badge, and
// the push recorded as its moves, each the record's floor after the one
// before. axe-core finds nothing wrong in the open dialog.

import { readFileSync } from 'node:fs';

import AxeBuilder from '@axe-core/playwright';
import { expect, test } from '@playwright/test';
import type { Page, Request } from '@playwright/test';

import { drag, way } from './drag.ts';
import type { Step } from './drag.ts';

const PLAY = '/challenge/play/?c=test-nested';

/** The specs' API (playwright.challenge.config.ts's API_PORT). */
const API = 'http://localhost:4792';

/** A drag: the floor cell it starts on, and its way in cells. */
type Drag = [number, number, Step[]];

// the test challenge: piece 0 the Heart at (6,0), 1 the cup at (0,0), 2 the
// piece in the cup at (1,0); each solve a path of its own, since the API
// takes a path once
/** The known solution, 3 moves. */
const SOLVE_3: Drag[] = [
  [0, 0, [[0, 6]]],
  [
    1,
    0,
    [
      [0, 1],
      [-1, 1],
    ],
  ],
  [6, 0, [[-6, 0]]],
];
/** 4 moves: the Heart a step left before the piece goes round, then the rest of the way. */
const SOLVE_4: Drag[] = [
  [0, 0, [[0, 6]]],
  [6, 0, [[-1, 0]]],
  [
    1,
    0,
    [
      [0, 1],
      [-1, 1],
    ],
  ],
  [6, 0, [[-5, 0]]],
];
/** 3 moves another way: the piece straight into the Heart's pocket, then the Heart carrying it. */
const SOLVE_3B: Drag[] = [
  [0, 0, [[0, 6]]],
  [
    1,
    0,
    [
      [0, 1],
      [5, 1],
    ],
  ],
  [6, 0, [[-6, 0]]],
];
/** 4 moves: the piece up a step, the Heart round it, then the Heart carrying it. */
const SOLVE_4B: Drag[] = [
  [0, 0, [[0, 6]]],
  [1, 0, [[0, 1]]],
  [6, 0, [[-5, 0]]],
  [1, 0, [[-1, 0]]],
];
/** 6 moves, past the test challenge's record limit of 5. */
const SOLVE_6: Drag[] = [
  [0, 0, [[0, 1]]],
  [1, 0, [[0, 1]]],
  [0, 1, [[0, 5]]],
  [6, 0, [[-1, 0]]],
  [1, 1, [[-1, 0]]],
  [6, 0, [[-5, 0]]],
];

/** One kept solve, as my-solves.ts keeps it. */
interface Kept {
  state: string;
  id?: string;
  moves: number;
  record?: { token?: string; resendKey?: string };
}

async function open(page: Page): Promise<void> {
  await page.goto(PLAY);
  await expect(page.locator('#chBoard .pl-piece')).toHaveCount(5);
}

async function play(page: Page, drags: Drag[]): Promise<void> {
  for (const [i, [x, y, path]] of drags.entries()) {
    await drag(page, x, y, path);
    await expect(page.locator('#chMoves')).toHaveText(
      `${String(i + 1)} ${i === 0 ? 'move' : 'moves'}`,
    );
  }
  await expect(page.locator('#chBoard')).toHaveAttribute('data-solved', '1');
}

/** The solves the page keeps. */
function kept(page: Page): Promise<Kept[]> {
  return page.evaluate(
    () => JSON.parse(localStorage.getItem('sl-challenge-solves') ?? '[]') as Kept[],
  );
}

/** The POSTs of solves the page makes from now on. */
function solvesSent(page: Page): Request[] {
  const sent: Request[] = [];
  page.on('request', (r) => {
    if (r.method() === 'POST' && new URL(r.url()).pathname === '/v1/solves') {
      sent.push(r);
    }
  });
  return sent;
}

/** axe-core's violations in the open dialog. */
async function axe(page: Page): Promise<string[]> {
  const result = await new AxeBuilder({ page }).include('#chDone').analyze();
  return result.violations.map((v) => `${v.id}: ${v.help}`);
}

const RANKED = /^\d+(st|nd|rd|th) of \d+ on Test: a cup and a heart\.$/;
const RANKED_UNTIMED =
  /^\d+(st|nd|rd|th) of \d+ on Test: a cup and a heart\. Recorded untimed: the leaderboard could not be reached at the first move\.$/;

test('a solve is recorded and ranked, and named from the dialog', async ({ page, request }) => {
  const errors: string[] = [];
  page.on('pageerror', (e) => errors.push(e.message));
  await open(page);
  await play(page, SOLVE_3);
  const dialog = page.locator('#chDone');
  await expect(dialog).toBeVisible();
  await expect(page.locator('#chDoneTitle')).toHaveText('Solved in 3 moves');
  await expect(page.locator('#chDoneTime')).toHaveText(/^Solve time: \d+:\d\d$/);
  await expect(page.locator('#chName')).toBeFocused();
  // timed: the start token came at the first move
  await expect(page.locator('#chDoneStatus')).toHaveText(RANKED);
  expect(await axe(page)).toEqual([]);
  await page.emulateMedia({ colorScheme: 'dark' });
  expect(await axe(page)).toEqual([]);
  await page.emulateMedia({ colorScheme: 'light' });
  // a name the rules refuse says why, and nothing is saved
  await page.locator('#chName').fill('admin');
  await page.keyboard.press('Enter');
  await expect(page.locator('#chNameNote')).toHaveText('Choose another name.');
  await expect(page.locator('#chName')).toHaveAttribute('aria-invalid', 'true');
  await expect(page.locator('#chName')).toBeFocused();
  // a good one is saved
  await page.locator('#chName').fill('  Spec   Player ');
  await page.locator('#chSaveName').click();
  await expect(page.locator('#chNameNote')).toHaveText(
    'Saved: your solve is listed as Spec Player.',
  );
  // the name apart in the sentence, so a right-to-left one keeps the sentence's order
  await expect(page.locator('#chNameNote bdi')).toHaveText('Spec Player');
  await expect(page.locator('#chName')).toHaveAttribute('aria-invalid', 'false');
  await expect(page.locator('#chSkip')).toHaveText('Close');
  const [mine] = await kept(page);
  expect(mine?.state).toBe('recorded');
  const stored = await request.get(`${API}/v1/solves/${mine?.id ?? ''}`);
  expect(stored.ok()).toBe(true);
  expect(await stored.json()).toMatchObject({ name: 'Spec Player', moves: 3, timed: true });
  // Esc closes it; "Your solve" opens it again, with the name
  await page.keyboard.press('Escape');
  await expect(dialog).toBeHidden();
  await page.locator('#chYours').click();
  await expect(dialog).toBeVisible();
  await expect(page.locator('#chName')).toHaveValue('Spec Player');
  await expect(page.locator('#chDoneStatus')).toHaveText(RANKED);
  // the leaderboard's link and the last name offered next time
  await expect(page.locator('#chBoardLink')).toHaveAttribute(
    'href',
    '/challenge/leaderboard/?c=test-nested',
  );
  expect(await page.evaluate(() => localStorage.getItem('sl-challenge-name'))).toBe('Spec Player');
  expect(errors).toEqual([]);
});

test('with the API out of reach the solve is kept, Retry is offered, and the next visit sends it once', async ({
  page,
  request,
}) => {
  await page.route('**/v1/solves', (route) => route.abort());
  await open(page);
  await play(page, SOLVE_4);
  const status = page.locator('#chDoneStatus');
  await expect(page.locator('#chDone')).toBeVisible();
  await expect(status).toHaveText(/^Could not reach the leaderboard\./);
  await expect(page.locator('#chRetry')).toBeVisible();
  await expect(page.locator('#chSaveName')).toBeDisabled();
  expect(await axe(page)).toEqual([]);
  // Retry, still out of reach
  await page.locator('#chRetry').click();
  await expect(status).toHaveAttribute('data-state', 'unreachable');
  await expect(status).toHaveText(/^Could not reach the leaderboard\./);
  // kept to send again, with its start token
  const [pending] = await kept(page);
  expect(pending?.state).toBe('pending');
  expect(typeof pending?.record?.token).toBe('string');

  // the next visit, the API back: the solve sent once, the dialog open again
  await page.unroute('**/v1/solves');
  const sent = solvesSent(page);
  await page.reload();
  await expect(page.locator('#chDone')).toBeVisible();
  await expect(status).toHaveText(RANKED);
  const [mine] = await kept(page);
  expect(mine?.state).toBe('recorded');
  expect(mine?.record).toBeUndefined();
  const stored = await request.get(`${API}/v1/solves/${mine?.id ?? ''}`);
  expect(await stored.json()).toMatchObject({ moves: 4, timed: true });
  await page.waitForTimeout(500);
  expect(sent).toHaveLength(1);
  // and the visit after sends nothing
  await page.reload();
  await expect(page.locator('#chBoard .pl-piece')).toHaveCount(5);
  await expect(page.locator('#chBoard')).toHaveAttribute('data-solved', '1');
  await page.waitForTimeout(1000);
  expect(sent).toHaveLength(1);
  await expect(page.locator('#chDone')).toBeHidden();
});

test('a solve past the record limit is neither sent nor named; its moves download', async ({
  page,
}) => {
  const sent = solvesSent(page);
  await open(page);
  await play(page, SOLVE_6);
  await expect(page.locator('#chDone')).toBeVisible();
  await expect(page.locator('#chDoneTitle')).toHaveText('Solved in 6 moves');
  // not sent, but its solve time is said as for any solve
  await expect(page.locator('#chDoneTime')).toHaveText(/^Solve time: \d+:\d\d$/);
  await expect(page.locator('#chDoneStatus')).toHaveText(
    'Solves over 5 moves are not recorded on the leaderboard.',
  );
  await expect(page.locator('#chName')).toBeHidden();
  await expect(page.locator('#chRetry')).toBeHidden();
  await expect(page.locator('#chBoardLink')).toBeHidden();
  await expect(page.locator('#chSkip')).toHaveText('Close');
  await expect(page.locator('#chSkip')).toBeFocused();
  expect(await axe(page)).toEqual([]);
  const [download] = await Promise.all([
    page.waitForEvent('download'),
    page.locator('#chDownload').click(),
  ]);
  expect(download.suggestedFilename()).toBe('test-nested-6-moves.slmoves');
  const file = JSON.parse(readFileSync(await download.path(), 'utf8')) as {
    format: string;
    moves: unknown[];
  };
  expect(file.format).toBe('shapelogic-moves');
  expect(file.moves).toHaveLength(6);
  await page.locator('#chSkip').click();
  await expect(page.locator('#chDone')).toBeHidden();
  await page.waitForTimeout(500);
  expect(sent).toEqual([]);
  expect(await kept(page)).toEqual([]);
});

test('an untimed solve whose reply was lost is known again by its resend key, and named', async ({
  page,
  request,
}) => {
  // no start token: the solve is untimed
  await page.route('**/v1/start', (route) => route.abort());
  // the first solve sent reaches the API, and its reply is lost on the way back
  let lost = false;
  await page.route('**/v1/solves', async (route) => {
    if (route.request().method() === 'POST' && !lost) {
      lost = true;
      await route.fetch();
      await route.abort();
      return;
    }
    await route.continue();
  });
  const sent = solvesSent(page);
  await open(page);
  await play(page, SOLVE_3B);
  const status = page.locator('#chDoneStatus');
  await expect(status).toHaveText(/^Could not reach the leaderboard\./);
  const [pending] = await kept(page);
  expect(pending?.state).toBe('pending');
  expect(pending?.record?.token).toBeUndefined();
  const key = pending?.record?.resendKey ?? '';
  expect(key).toMatch(/^[A-Za-z0-9_-]{22}$/);
  // Retry: the same record and key, answered as the first was, with its edit token
  await page.locator('#chRetry').click();
  await expect(status).toHaveText(RANKED_UNTIMED);
  expect(sent).toHaveLength(2);
  const keys = sent.map(
    (r) => (JSON.parse(r.postData() ?? '{}') as { resendKey?: string }).resendKey,
  );
  expect(keys).toEqual([key, key]);
  // so it can be named
  await page.locator('#chName').fill('Lost Reply');
  await page.locator('#chSaveName').click();
  await expect(page.locator('#chNameNote')).toHaveText(
    'Saved: your solve is listed as Lost Reply.',
  );
  const [mine] = await kept(page);
  expect(mine?.state).toBe('recorded');
  const stored = await request.get(`${API}/v1/solves/${mine?.id ?? ''}`);
  expect(await stored.json()).toMatchObject({ name: 'Lost Reply', moves: 3, timed: false });
});

test('in a browser that refuses localStorage a solve is timed, named and shown again unsent', async ({
  page,
  request,
}) => {
  await page.addInitScript(() => {
    Object.defineProperty(window, 'localStorage', {
      get() {
        throw new DOMException('The operation is insecure.', 'SecurityError');
      },
    });
  });
  const errors: string[] = [];
  page.on('pageerror', (e) => errors.push(e.message));
  const sent = solvesSent(page);
  await open(page);
  await play(page, SOLVE_4B);
  const status = page.locator('#chDoneStatus');
  // timed: the start token was kept in memory
  await expect(status).toHaveText(RANKED);
  await page.locator('#chName').fill('No Storage');
  await page.locator('#chSaveName').click();
  await expect(page.locator('#chNameNote')).toHaveText(
    'Saved: your solve is listed as No Storage.',
  );
  // "Your solve" shows the same answer, and sends nothing again
  await page.keyboard.press('Escape');
  await page.locator('#chYours').click();
  await expect(page.locator('#chDone')).toBeVisible();
  await expect(status).toHaveText(RANKED);
  await expect(page.locator('#chName')).toHaveValue('No Storage');
  await page.waitForTimeout(500);
  expect(sent).toHaveLength(1);
  const reply = (await sent[0]?.response())?.json() as Promise<{ id: string }> | undefined;
  const id = (await reply)?.id ?? '';
  const stored = await request.get(`${API}/v1/solves/${id}`);
  expect(await stored.json()).toMatchObject({ name: 'No Storage', moves: 4, timed: true });
  expect(errors).toEqual([]);
});

test('a solve with a push of a row is recorded, the push as its moves', async ({
  page,
  request,
}) => {
  const errors: string[] = [];
  page.on('pageerror', (e) => errors.push(e.message));
  await open(page);
  // the cup up alone
  await drag(page, 0, 0, [[0, 6]]);
  await expect(page.locator('#chMoves')).toHaveText('1 move');
  // the Heart dragged two cells left: one cell is its own way, the second
  // pushes the cup's piece ahead of it, the badge saying so before the release
  const board = page.locator('#chBoard');
  const [from, ...rest] = await way(page, 6, 0, [[-2, 0]]);
  if (from === undefined) {
    throw new Error('no way');
  }
  await page.mouse.move(from.x, from.y);
  await page.mouse.down();
  for (const p of rest) {
    await page.mouse.move(p.x, p.y);
  }
  await expect(board).toHaveAttribute('data-push', '2');
  await expect(page.locator('#chBoard > .pl-push')).toHaveText('Push 2 pieces: 2 moves');
  await page.mouse.up();
  await expect(page.locator('#chBoard > .pl-push')).toHaveCount(0);
  await expect(page.locator('#chMoves')).toHaveText('3 moves');
  // the piece by one, the Heart by two
  await expect(board).toHaveAttribute('data-places', '4,0,0 0,6,0 0,0,0 6,6,0 12,6,0');
  // the piece up into the Heart's pocket's place, the Heart left onto its goal
  await drag(page, 0, 0, [[0, 1]]);
  await expect(page.locator('#chMoves')).toHaveText('4 moves');
  await drag(page, 4, 0, [[-4, 0]]);
  await expect(board).toHaveAttribute('data-solved', '1');
  await expect(page.locator('#chDoneTitle')).toHaveText('Solved in 5 moves');
  // recorded, timed: the server took the push's moves, each the floor after the one before
  await expect(page.locator('#chDoneStatus')).toHaveText(RANKED);
  const [mine] = await kept(page);
  expect(mine?.state).toBe('recorded');
  const stored = await request.get(`${API}/v1/solves/${mine?.id ?? ''}`);
  const record = (await stored.json()) as { log: unknown[]; t: number[]; moves: number };
  expect(record.moves).toBe(5);
  expect(record.log).toEqual([
    [1, 0, 6],
    [2, -1, 0],
    [0, -2, 0],
    [2, 0, 1],
    [0, -4, 0],
  ]);
  const [, atPiece = 0, atHeart = 0] = record.t;
  expect(atHeart - atPiece).toBeGreaterThanOrEqual(100);
  expect(errors).toEqual([]);
});
