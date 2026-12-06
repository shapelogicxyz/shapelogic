// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge's leaderboards and replays (docs/PLAN_FINISHED/CHALLENGE-PLAN.md, stage
// 7), in Google Chrome over the specs' --test build and their own API,
// which tools/challenge-api-server.ts starts with three solves of the test
// challenge seeded (tools/challenge-seed.ts: three 5-move solves, in the
// order they were made: Ada timed in 4 s, Dan untimed in 2 s, a hidden
// name timed in 3 s). The site's
// leaderboard page is Astro's (site/src/pages/challenge/leaderboard.astro),
// so here it is its markup served beside the build (leaderboard.html;
// site/tests/challenge.test.mjs checks the built page has it), filled by
// the build's boards.js. The seeded rows come in rank order, the hidden name as
// Anonymous, no time column (stage 11), the player's own solve marked and
// "Your best" with its rank; the boards of /challenge/ filled from one
// request; a board with no solves says so; a replay
// plays a seeded solve to the goal, steps back and forth and downloads its
// moves; an unknown solve and an API out of reach say so. The submit spec
// records solves of the test challenge beside this one (3 and 4 moves,
// ranked first), so the rows are checked by their order, not their ranks.

import { readFileSync } from 'node:fs';

import AxeBuilder from '@axe-core/playwright';
import { expect, test } from '@playwright/test';
import type { Page } from '@playwright/test';

import { challengeById } from '../../src/challenge/challenges.ts';
import { replayableOf } from '../../src/challenge/stored-solve.ts';
import { seeds } from '../../tools/challenge-seed.ts';
import type { Seed } from '../../tools/challenge-seed.ts';
import { places } from './drag.ts';

/** The specs' API (playwright.challenge.config.ts's API_PORT). */
const API = 'http://localhost:4792';

/** The site's leaderboard page's address, as the boards link to it. */
const BOARD = '/challenge/leaderboard/?c=test-nested';

/**
 * Its markup, and two boards as /challenge/ marks them up: the test
 * challenge's and one with no solves (leaderboard.html, served beside the
 * build).
 */
const BOARDS = '/challenge/play/leaderboard.html';

const TEST = challengeById('test-nested', true);

/** Keeps `kept` as the player's solves, for every page the test opens. */
async function keep(page: Page, kept: object[]): Promise<void> {
  await page.addInitScript((list) => {
    localStorage.setItem('sl-challenge-solves', JSON.stringify(list));
  }, kept);
}

/** Ada's solve, as my-solves.ts keeps a recorded one, an hour old. */
function adaKept(ada: Seed): object {
  return {
    challenge: ada.record.challenge,
    puzzle: ada.record.puzzle,
    game: ada.created - 4000,
    moves: ada.moves,
    durationMs: ada.durationMs,
    solvedAt: Date.now() - 3_600_000,
    state: 'recorded',
    id: ada.id,
    editToken: 'not-needed',
    rank: 2,
    total: 3,
    timed: true,
  };
}

/** The seeds by name. */
async function seeded(): Promise<{ cy: Seed; ada: Seed; dan: Seed }> {
  const [cy, ada, dan] = await seeds();
  if (cy === undefined || ada === undefined || dan === undefined) {
    throw new Error('three seeds');
  }
  return { cy, ada, dan };
}

test('the rows in rank order, the hidden name Anonymous, and the best solve of mine', async ({
  page,
}) => {
  const errors: string[] = [];
  page.on('pageerror', (e) => errors.push(e.message));
  const { cy, ada, dan } = await seeded();
  await keep(page, [adaKept(ada)]);
  const asked: string[] = [];
  page.on('request', (r) => {
    const url = new URL(r.url());
    if (url.origin === API) {
      asked.push(url.pathname + url.search);
    }
  });
  await page.goto(`${BOARDS}?c=test-nested`);
  const paged = page.locator('#paged');
  await expect(paged).toHaveAttribute('data-state', 'shown');
  await expect(page.locator('h1')).toHaveText('Test: a cup and a heart leaderboard');
  await expect(page.locator('a[data-ch-play]')).toHaveAttribute(
    'href',
    '/challenge/play/?c=test-nested',
  );
  // the seeds in their order among whatever the submit spec has added
  const ids = await paged
    .locator('tbody tr')
    .evaluateAll((rows) => rows.map((r) => (r as HTMLElement).dataset.id ?? ''));
  const mine = new Set([cy.id, ada.id, dan.id]);
  // the earlier solve first: not the timed ones, nor the fastest
  expect(ids.filter((id) => mine.has(id))).toEqual([ada.id, dan.id, cy.id]);
  const row = (s: Seed) => paged.locator(`tr[data-id="${s.id}"]`);
  await expect(row(cy).locator('td.name')).toHaveText('Anonymous');
  await expect(row(ada).locator('td.name')).toHaveText('Ada (you)');
  await expect(row(ada)).toHaveClass('mine');
  await expect(row(dan).locator('td.name')).toHaveText('Dan');
  await expect(row(cy).locator('td').nth(2)).toHaveText('5');
  // rank, name, moves, date, replay: no time (stage 11), though the API sends it
  await expect(paged.locator('thead th')).toHaveText(['Rank', 'Name', 'Moves', 'Date', 'Replay']);
  await expect(row(cy).locator('td')).toHaveCount(5);
  await expect(row(dan).locator('td').nth(3)).toHaveText(/^\d{1,2} [A-Z][a-z]+ \d{4}$/);
  await expect(paged.locator('.untimed')).toHaveCount(0);
  await expect(row(ada).locator('a')).toHaveAttribute(
    'href',
    `/challenge/play/?c=test-nested&replay=${ada.id}`,
  );
  // Your best: Ada's rank as the rows give it
  const rank = await row(ada).locator('td').first().textContent();
  await expect(paged.locator('.ch-best')).toHaveText(`Your best: #${rank ?? ''}, 5 moves`);
  await expect(paged.locator('.ch-pages')).toContainText('Page 1 of 1');
  await expect(paged.locator('.ch-state')).toHaveText(/^\d+ solves recorded$/);
  // ten rows on /challenge/, with the way to the rest
  const summary = page.locator('#summary');
  await expect(summary).toHaveAttribute('data-state', 'shown');
  await expect(summary.locator('.ch-all a')).toHaveAttribute('href', BOARD);
  await expect(summary.locator('.ch-best')).toHaveText(`Your best: #${rank ?? ''}, 5 moves`);
  // a board with no solves
  await expect(page.locator('#empty')).toHaveAttribute('data-state', 'empty');
  await expect(page.locator('#empty .ch-state')).toHaveText('No solves recorded here yet');
  await expect(page.locator('#empty .ch-best')).toBeHidden();
  // a request for the paged board, and one for both boards of ten with the best solve's rank
  expect(asked.sort()).toEqual(
    [`/v1/leaderboard/all?mine=${ada.id}`, '/v1/leaderboard/test-nested?limit=50&offset=0'].sort(),
  );
  expect(errors).toEqual([]);
});

test("the boards of ten take the best solve's rank from the one request when it is not among their rows", async ({
  page,
}) => {
  const { ada } = await seeded();
  // the best solve kept here: Ada's, as if it had more moves than the rows shown
  await keep(page, [adaKept(ada)]);
  const asked: string[] = [];
  page.on('request', (r) => {
    const url = new URL(r.url());
    if (url.origin === API) {
      asked.push(url.pathname);
    }
  });
  // the reply's rows cut to none, its ranks left as the API gave them
  await page.route(`${API}/v1/leaderboard/all**`, async (route) => {
    const res = await route.fetch();
    const body = (await res.json()) as { boards: { rows: unknown[] }[]; mine: { rank: number }[] };
    expect(body.mine).toHaveLength(1);
    for (const b of body.boards) {
      b.rows = [];
    }
    await route.fulfill({ response: res, json: body });
  });
  await page.goto(`${BOARDS}?c=nothing`);
  const summary = page.locator('#summary');
  await expect(summary).toHaveAttribute('data-state', 'shown');
  await expect(summary.locator('.ch-best')).toHaveText(/^Your best: #\d+, 5 moves$/);
  expect(asked).toEqual(['/v1/leaderboard/all']);
});

test('a replay plays the solve to the goal, steps back and forth, and downloads its moves', async ({
  page,
}) => {
  const errors: string[] = [];
  page.on('pageerror', (e) => errors.push(e.message));
  const { ada } = await seeded();
  if (TEST === undefined) {
    throw new Error('no test challenge');
  }
  const ready = replayableOf(TEST, ada.record);
  if (typeof ready === 'string') {
    throw new Error(`the seed cannot be replayed: ${ready}`);
  }
  const at = (i: number): string => (ready.places[i] ?? []).map((c) => c.join(',')).join(' ');
  await page.goto(`${BOARDS}?c=test-nested`);
  await page.locator(`#paged tr[data-id="${ada.id}"] a`).click();
  await expect(page).toHaveURL(`/challenge/play/?c=test-nested&replay=${ada.id}`);
  await expect(page.locator('#chTitle')).toHaveText('Test: a cup and a heart replay');
  await expect(page.locator('#chReplayWho')).toHaveText('Ada · 5 moves · 1 December 2026');
  // the name in a <bdi> of its own, so a right-to-left one keeps the line's order
  await expect(page.locator('#chReplayWho bdi')).toHaveText('Ada');
  await expect(page.locator('#chRpAt')).toHaveText('Move 0 of 5');
  await expect(page.locator('#chPlayBar')).toBeHidden();
  expect(await places(page)).toBe(at(0));
  // drawn as the play page draws it: no lines between the floor's cells (stage 11)
  await expect(page.locator('#chBoard .pl-cell').first()).toBeAttached();
  await expect(page.locator('#chBoard .pl-floor g .pl-grid')).toHaveCount(0);
  // read only: a drag moves nothing
  const piece = page.locator('#chBoard .pl-piece').first();
  const box = await piece.boundingBox();
  if (box !== null) {
    await page.mouse.move(box.x + 4, box.y + 4);
    await page.mouse.down();
    await page.mouse.move(box.x + 60, box.y + 4, { steps: 5 });
    await page.mouse.up();
  }
  expect(await places(page)).toBe(at(0));
  const axe = await new AxeBuilder({ page }).include('#chReplay').analyze();
  expect(
    axe.violations.map((v) => `${v.id}: ${v.nodes.map((n) => String(n.target)).join(' ')}`),
  ).toEqual([]);
  // played to the goal, fast
  await page.locator('#chRpSpeed').selectOption('4');
  await page.locator('#chRpPlay').click();
  await expect(page.locator('#chRpPlay')).toHaveText('Pause');
  await expect(page.locator('#chBoard')).toHaveAttribute('data-solved', '1');
  await expect(page.locator('#chRpAt')).toHaveText('Move 5 of 5');
  await expect(page.locator('#chSolved')).toHaveText('Solved in 5 moves');
  await expect(page.locator('#chRpPlay')).toHaveText('Play');
  expect(await places(page)).toBe(at(5));
  // a step back along its route, then the slider, then a step on
  await page.locator('#chRpBack').click();
  await expect(page.locator('#chRpAt')).toHaveText('Move 4 of 5');
  await expect(page.locator('#chBoard')).toHaveAttribute('data-solved', '0');
  expect(await places(page)).toBe(at(4));
  await page.locator('#chRpSlider').fill('2');
  await expect(page.locator('#chRpAt')).toHaveText('Move 2 of 5');
  expect(await places(page)).toBe(at(2));
  await page.locator('#chRpStep').click();
  await expect(page.locator('#chRpAt')).toHaveText('Move 3 of 5');
  expect(await places(page)).toBe(at(3));
  await page.locator('#chRpStart').click();
  await expect(page.locator('#chRpAt')).toHaveText('Move 0 of 5');
  await expect(page.locator('#chRpStart')).toBeDisabled();
  await page.locator('#chRpEnd').click();
  await expect(page.locator('#chRpAt')).toHaveText('Move 5 of 5');
  // its moves for the desktop app
  const [download] = await Promise.all([
    page.waitForEvent('download'),
    page.locator('#chRpDownload').click(),
  ]);
  expect(download.suggestedFilename()).toBe(`test-nested-${ada.id}-5-moves.slmoves`);
  const file = JSON.parse(readFileSync(await download.path(), 'utf8')) as {
    format: string;
    moves: unknown[];
  };
  expect(file.format).toBe('shapelogic-moves');
  expect(file.moves).toHaveLength(5);
  await expect(page.locator('#chRpBoard')).toHaveAttribute('href', BOARD);
  expect(errors).toEqual([]);
});

test('an unknown solve, and an API out of reach, say so', async ({ page, context }) => {
  const { ada } = await seeded();
  await page.goto('/challenge/play/?c=test-nested&replay=0000000000zzzzzzzzzzzzzzzz');
  await expect(page.locator('#chReplayState')).toHaveText('There is no such solve here.');
  await expect(page.locator('#chFrame')).toBeHidden();
  await page.goto('/challenge/play/?c=test-nested&replay=not-an-id');
  await expect(page.locator('#chReplayState')).toHaveText('There is no such solve here.');
  // the API out of reach: the browser fails its calls
  await context.route(`${API}/**`, (route) => route.abort());
  await page.goto(`/challenge/play/?c=test-nested&replay=${ada.id}`);
  await expect(page.locator('#chReplayState')).toHaveText(
    'Could not reach the leaderboard: try again later.',
  );
  await keep(page, [adaKept(ada)]);
  await page.goto(`${BOARDS}?c=test-nested`);
  for (const id of ['#paged', '#summary', '#empty']) {
    await expect(page.locator(id)).toHaveAttribute('data-state', 'unavailable');
    await expect(page.locator(`${id} .ch-state`)).toHaveText('Leaderboard unavailable');
  }
  // the best solve kept here, without its rank
  await expect(page.locator('#paged .ch-best')).toHaveText('Your best: 5 moves');
  // an unknown board says so
  await page.goto(`${BOARDS}?c=nothing`);
  await expect(page.locator('#paged')).toHaveAttribute('data-state', 'unknown');
  await expect(page.locator('#paged')).toContainText('There is no such challenge here.');
});
