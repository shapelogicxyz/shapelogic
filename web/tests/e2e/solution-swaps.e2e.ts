// SPDX-License-Identifier: GPL-3.0-or-later
//
// Manage solutions ▸ Remove swaps of 2 similar pieces and Remove swaps of
// 2 or 3 similar pieces (docs/PLAN_FINISHED/SWAP-DEDUPLICATION-PLAN.md,
// stage 4) in the built app with the release engine. The bevel fixture
// (43 solutions): the items after "All without a disassembly"; the rows
// that go marked, the question's words and its Details, Cancel clearing
// the marks; Remove leaving 11 (one undo step the engine names, Ctrl+Z
// bringing back 43), then 8 by three pieces; the list sorted the other
// way keeping the first of each group as shown; nothing left to remove
// flashed. A box of dominoes (83442 assemblies) compared as a job: its
// progress and Cancel in the analysis box, then the question when the
// job brings the groups. And a job while the user goes on (Audit A): its
// question waits for an open question to be answered and for the Solver
// tab to be shown again, and its groups are dropped, and said, when the
// list changed or was sorted again meanwhile. Each test's call log holds
// no refusal.

import { rmSync } from 'node:fs';

import { expect, test } from '@playwright/test';
import type { Page } from '@playwright/test';

import {
  BUILT,
  counted,
  ENGINE,
  engineCall,
  launch,
  newDocument,
  openFixture,
  readCallLog,
  tmpLog,
} from './app.ts';
import {
  dominoBox,
  manage,
  pageIds,
  runButton,
  runEnded,
  shownProblem,
  solverSettled,
  toSolver,
} from './solver.ts';

test.skip(ENGINE === null || !BUILT, 'needs the release engine and `npm run build`');

const BEVEL = 'swaps/SquareDissection-bevel1.xmpuzzle';

interface Found {
  total: number;
  remove: number;
  groups: string[][];
  removed: { solution: string }[];
}

/** solution.swaps' groups as the engine finds them (a list small enough to answer in its reply). */
async function swaps(
  page: Page,
  problem: string,
  limit: 2 | 3,
  sortBy = 'list',
  descending = false,
): Promise<Found> {
  const r = await engineCall<{ job: boolean; found: Found | null }>(page, 'solution.swaps', {
    problem,
    limit,
    sortBy,
    descending,
  });
  expect(r.job).toBe(false);
  if (r.found === null) {
    throw new Error('solution.swaps found nothing');
  }
  return r.found;
}

/** The rows drawn are marked exactly where they go, and the list says how many are marked. */
async function expectMarked(page: Page, removed: ReadonlySet<string>): Promise<void> {
  await expect(page.locator('#slvSpace')).toHaveAttribute('data-marked', String(removed.size));
  const rows = await page.$$eval('#slvList .lrow[data-id]', (els) =>
    els.map((r) => ({
      id: (r as HTMLElement).dataset.id ?? '',
      del: r.classList.contains('will-del'),
    })),
  );
  expect(rows.length).toBeGreaterThan(0);
  for (const r of rows) {
    expect(r.del, r.id).toBe(removed.has(r.id));
  }
}

/** The Details fold opened: its lines. */
async function detailLines(page: Page): Promise<string[]> {
  const d = page.locator('#confirm');
  await d.locator('.dlg-more').click();
  const box = d.locator('#confirm-details');
  await expect(box).toBeVisible();
  return (await box.innerText()).split('\n').filter((l) => l !== '');
}

/** The newest undo step's name. */
async function lastStep(page: Page): Promise<string | undefined> {
  return (await engineCall<{ undo: string[] }>(page, 'edit.history')).undo.at(-1);
}

test('Remove swaps on the bevel file: marked, asked with its Details, removed as one step, undone', async () => {
  test.setTimeout(120_000);
  const { dir, log } = tmpLog();
  const a = await launch({ callLog: log });
  const page = a.page;
  try {
    await openFixture(page, BEVEL);
    await toSolver(page);
    const p = await shownProblem(page);
    await expect(page.locator('#slvCount')).toHaveText('43');
    const ids = await pageIds(page, p);

    // the two items after "All without a disassembly", before "All solutions"
    await page.click('#slvAct [data-a="manage"]');
    const keys = await page.$$eval('#pop [data-k]', (bs) =>
      bs.map((b) => (b as HTMLElement).dataset.k ?? ''),
    );
    expect(keys.slice(keys.indexOf('nda'), keys.indexOf('all') + 1)).toEqual([
      'nda',
      'sw2',
      'sw3',
      'all',
    ]);
    await expect(page.locator('#pop [data-k="sw2"]')).toHaveText(
      'Remove swaps of 2 similar piecesSwaps 2',
    );
    await expect(page.locator('#pop [data-k="sw3"]')).toHaveText(
      'Remove swaps of 2 or 3 similar piecesSwaps 3',
    );
    await page.keyboard.press('Escape');

    // two pieces: 32 of 43 marked and asked about; Cancel clears the marks
    const two = await swaps(page, p, 2);
    expect([two.total, two.remove, two.groups.length]).toEqual([43, 32, 11]);
    const gone2 = new Set(two.removed.map((r) => r.solution));
    await manage(page, 'sw2');
    const d = page.locator('#confirm');
    await expect(d.locator('h3')).toHaveText('Remove 32 solutions?');
    await expect(d.locator('p').first()).toHaveText(
      '43 solutions form 11 groups of solutions that differ only by a swap of 2 similar pieces. The first solution of each group in the list stays. Undo (Ctrl+Z) brings them back.',
    );
    await expect(d.locator('[data-x="ok"]')).toHaveText('Remove');
    await expectMarked(page, gone2);
    const lines = await detailLines(page);
    expect(lines).toHaveLength(32);
    expect(lines[0]).toBe('#3: #2 with 24 x 25 and 20 x 25 swapped');
    expect(lines).toContain('#34: #1 mirrored, with 17 x 20 and 20 x 25 swapped');
    expect(lines).toContain('#8: #7 with 18 x 25 and 22 x 25 swapped');
    await d.locator('[data-x="cancel"]').click();
    await expect(d).toHaveCount(0);
    await expectMarked(page, new Set());
    expect(await pageIds(page, p)).toEqual(ids);

    // Remove: the first of each group stays, one step named by the engine; Ctrl+Z brings them back
    await manage(page, 'sw2');
    await expect(d.locator('h3')).toHaveText('Remove 32 solutions?');
    await d.locator('[data-x="ok"]').click();
    await expect(d).toHaveCount(0);
    await solverSettled(page);
    await expect(page.locator('#slvCount')).toHaveText('11');
    expect(await pageIds(page, p)).toEqual(two.groups.map((g) => g[0]));
    await expectMarked(page, new Set());
    expect(await lastStep(page)).toBe('Remove swaps of 2 similar pieces');
    // nothing left to remove: flashed, nothing asked
    await manage(page, 'sw2');
    await expect(page.locator('#stText')).toHaveText('No swapped solutions');
    await expect(d).toHaveCount(0);
    await page.keyboard.press('ControlOrMeta+z');
    await expect(page.locator('#slvCount')).toHaveText('43');
    await solverSettled(page);
    expect(await pageIds(page, p)).toEqual(ids);

    // two or three pieces: 35 marked, 8 left
    const three = await swaps(page, p, 3);
    expect([three.remove, three.groups.length]).toEqual([35, 8]);
    await manage(page, 'sw3');
    await expect(d.locator('h3')).toHaveText('Remove 35 solutions?');
    await expect(d.locator('p').first()).toHaveText(
      '43 solutions form 8 groups of solutions that differ only by a swap of 2 or 3 similar pieces. The first solution of each group in the list stays. Undo (Ctrl+Z) brings them back.',
    );
    await expectMarked(page, new Set(three.removed.map((r) => r.solution)));
    expect(await detailLines(page)).toContain(
      '#5: #1 with 22 x 24, 24 x 25 and 22 x 25 rearranged',
    );
    await d.locator('[data-x="ok"]').click();
    await solverSettled(page);
    await expect(page.locator('#slvCount')).toHaveText('8');
    expect(await pageIds(page, p)).toEqual(three.groups.map((g) => g[0]));
    expect(await lastStep(page)).toBe('Remove swaps of 2 or 3 similar pieces');
    await page.keyboard.press('ControlOrMeta+z');
    await expect(page.locator('#slvCount')).toHaveText('43');
    await solverSettled(page);

    // sorted by number, highest first: the first of each group as shown stays (the last saved)
    await page.click('#slvHead [data-sort="assembly"]');
    await page.click('#slvHead [data-sort="assembly"]');
    await expect(page.locator('#slvSel')).toHaveAttribute('data-sort', 'assembly:desc');
    await expect(page.locator('#slvList .lrow[data-i="0"] .c1')).toHaveText('43');
    const down = await swaps(page, p, 2, 'assembly', true);
    expect(down.groups.map((g) => g[0])).not.toEqual(two.groups.map((g) => g[0]));
    await manage(page, 'sw2');
    await expect(d.locator('h3')).toHaveText('Remove 32 solutions?');
    await expectMarked(page, new Set(down.removed.map((r) => r.solution)));
    await d.locator('[data-x="ok"]').click();
    await solverSettled(page);
    await expect(page.locator('#slvCount')).toHaveText('11');
    expect(new Set(await pageIds(page, p))).toEqual(new Set(down.groups.map((g) => g[0])));

    expect(readCallLog(log).filter(counted)).toEqual([]);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

/** A box of dominoes solved and kept whole (Limit 0, 83442 assemblies): some 10^8 comparisons by two pieces, a job. */
async function solvedDominoes(page: Page): Promise<string> {
  await newDocument(page, 'bricks');
  const box = await dominoBox(page, 2, 4, 5);
  await toSolver(page);
  expect(await shownProblem(page)).toBe(box.problem);
  await page.click('#slvOptHead');
  await page.fill('#slvOpts [data-step="keepAtMost"] input', '0');
  await page.locator('#slvOpts [data-step="keepAtMost"] input').press('Tab');
  await runButton(page, 'start');
  await runEnded(page, 'finished');
  await expect(page.locator('#slvCount')).toHaveText('83442');
  return box.problem;
}

test('Remove swaps on a box of dominoes: compared as a job with progress and Cancel, then asked', async () => {
  test.setTimeout(180_000);
  const { dir, log } = tmpLog();
  const a = await launch({ callLog: log });
  const page = a.page;
  try {
    const box = { problem: await solvedDominoes(page) };

    // the job's progress in the analysis box; Cancel stops it, nothing asked or removed
    const ana = page.locator('#slvAna');
    await manage(page, 'sw2');
    await expect(ana).toHaveAttribute('data-swaps', '1');
    await expect(ana.locator('b')).toHaveText('Finding swaps of 2 similar pieces');
    await expect(page.locator('#slvAnaN')).toHaveText(/^\d+%$/);
    await ana.locator('[data-a="stopSwaps"]').click();
    await expect(ana).toHaveAttribute('data-swaps', '0');
    await expect(page.locator('#stText')).toHaveText('Finding swapped solutions canceled');
    await expect(page.locator('#confirm')).toHaveCount(0);
    expect(
      (await engineCall<{ saved: number }>(page, 'problem.get', { problem: box.problem })).saved,
    ).toBe(83442);

    // again, to its end: the question when solution.swapsEnded brings the groups
    await manage(page, 'sw2');
    await expect(ana).toHaveAttribute('data-swaps', '1');
    await expect
      .poll(async () => Number(((await page.textContent('#slvAnaN')) ?? '0').replace('%', '')), {
        timeout: 60_000,
      })
      .toBeGreaterThan(0);
    const d = page.locator('#confirm');
    await expect(d.locator('h3')).toHaveText(/^Remove [\d,]+ solutions\?$/, { timeout: 120_000 });
    await expect(ana).toHaveAttribute('data-swaps', '0');
    const remove = Number(((await d.locator('h3').textContent()) ?? '').replace(/[^\d]/g, ''));
    expect(remove).toBeGreaterThan(0);
    await expect(page.locator('#slvSpace')).toHaveAttribute('data-marked', String(remove));
    // the Details: 500 lines, then how many more
    const lines = await detailLines(page);
    expect(lines).toHaveLength(501);
    expect(lines.at(-1)).toBe(`… and ${(remove - 500).toLocaleString('en-US')} solutions more`);
    await d.locator('[data-x="ok"]').click();
    await solverSettled(page);
    await expect(page.locator('#slvCount')).toHaveText(String(83442 - remove));
    expect(await lastStep(page)).toBe('Remove swaps of 2 similar pieces');

    expect(readCallLog(log).filter(counted)).toEqual([]);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('Remove swaps as a job while the user goes on: the question waits its turn, and is dropped when the list changed', async () => {
  test.setTimeout(240_000);
  const { dir, log } = tmpLog();
  const a = await launch({ callLog: log });
  const page = a.page;
  try {
    const p = await solvedDominoes(page);
    const ana = page.locator('#slvAna');
    const d = page.locator('#confirm');
    const asked = /^Remove [\d,]+ solutions\?$/;
    const saved = async (): Promise<number> =>
      (await engineCall<{ saved: number }>(page, 'problem.get', { problem: p })).saved;
    /** Remove swaps of 2 chosen: the job under way. */
    const startJob = async (): Promise<void> => {
      await manage(page, 'sw2');
      await expect(ana).toHaveAttribute('data-swaps', '1');
    };
    /** The job has ended (its box gone). */
    const jobEnded = async (): Promise<void> => {
      await expect(ana).toHaveAttribute('data-swaps', '0', { timeout: 120_000 });
    };

    // another question open when the job ends: it stays, the job's question comes once it is answered
    await startJob();
    await page.click('#slvList .lrow[data-i="0"]');
    await manage(page, 'at');
    await expect(d.locator('h3')).toHaveText('Delete 1 solution?');
    await jobEnded();
    await expect(ana).toHaveAttribute('data-swaps-due', '1');
    await expect(d.locator('h3')).toHaveText('Delete 1 solution?');
    await expect(page.locator('#slvSpace')).toHaveAttribute('data-marked', '0');
    await d.locator('[data-x="cancel"]').click();
    await expect(d.locator('h3')).toHaveText(asked);
    await expect(ana).toHaveAttribute('data-swaps-due', '0');
    const remove = Number(((await d.locator('h3').textContent()) ?? '').replace(/[^\d]/g, ''));
    await expect(page.locator('#slvSpace')).toHaveAttribute('data-marked', String(remove));
    await d.locator('[data-x="cancel"]').click();
    await expect(d).toHaveCount(0);
    await expect(page.locator('#slvSpace')).toHaveAttribute('data-marked', '0');
    expect(await saved()).toBe(83442);

    // another tab shown when the job ends: asked when the Solver is shown again
    await startJob();
    await page.keyboard.press('Control+1');
    await expect(page.locator('#stage')).toHaveAttribute('data-tab', 'entities');
    await jobEnded();
    await expect(ana).toHaveAttribute('data-swaps-due', '1');
    await expect(d).toHaveCount(0);
    await page.keyboard.press('Control+3');
    await expect(page.locator('#stage')).toHaveAttribute('data-tab', 'solver');
    await expect(d.locator('h3')).toHaveText(`Remove ${remove.toLocaleString('en-US')} solutions?`);
    await expect(page.locator('#slvSpace')).toHaveAttribute('data-marked', String(remove));
    await d.locator('[data-x="cancel"]').click();
    await expect(d).toHaveCount(0);

    // the list changed while it was compared (a solution removed): nothing asked, and said
    const first = (await pageIds(page, p))[0];
    await startJob();
    await engineCall(page, 'solution.delete', { problem: p, which: 'one', solution: first });
    await jobEnded();
    await expect(page.locator('#stText')).toHaveText(
      'The puzzle changed since its solutions were compared: nothing removed',
    );
    await expect(ana).toHaveAttribute('data-swaps-due', '0');
    await expect(d).toHaveCount(0);
    await expect(page.locator('#slvSpace')).toHaveAttribute('data-marked', '0');
    expect(await saved()).toBe(83441);
    await solverSettled(page);

    // the list sorted again while it was compared: the first of each group as shown would not stay
    await startJob();
    await page.click('#slvHead [data-sort="assembly"]');
    await expect(page.locator('#slvSel')).toHaveAttribute('data-sort', /^assembly:/);
    await jobEnded();
    await expect(page.locator('#stText')).toHaveText(
      'The list was sorted again since its solutions were compared: nothing removed',
    );
    await expect(d).toHaveCount(0);
    expect(await saved()).toBe(83441);

    // and once more, left alone: asked in the order now shown, removed
    await startJob();
    await jobEnded();
    await expect(d.locator('h3')).toHaveText(asked);
    const now = Number(((await d.locator('h3').textContent()) ?? '').replace(/[^\d]/g, ''));
    await d.locator('[data-x="ok"]').click();
    await solverSettled(page);
    await expect(page.locator('#slvCount')).toHaveText(String(83441 - now));
    expect(await lastStep(page)).toBe('Remove swaps of 2 similar pieces');

    expect(readCallLog(log).filter(counted)).toEqual([]);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});
