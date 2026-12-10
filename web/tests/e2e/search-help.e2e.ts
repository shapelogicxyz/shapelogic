// SPDX-License-Identifier: GPL-3.0-or-later
//
// About the Search Types (solver/search-help.ts, docs/webui-spec.md section
// 8.3): the Solver card's link on a sliding puzzle opens the dialog, which
// only explains, scrolls, and closes with Escape or Close; its foot opens
// the guide's section through the main process; Choose Search Type's foot
// link opens it over the question, which stays open and unanswered; a
// brick puzzle's card has no link.

import { expect, test } from '@playwright/test';

import { BUILT, ENGINE, launch, openFixture } from './app.ts';
import { runButton, solverSettled, toSolver } from './solver.ts';

test.skip(ENGINE === null || !BUILT, 'needs the release engine and `npm run build`');

test('About the search types: from the Solver card and Choose Search Type, closed by Escape and Close', async () => {
  test.setTimeout(90_000);
  const a = await launch();
  const { page, app } = a;
  try {
    await openFixture(page, 'sliding/slide_relaxed_heart.xmpuzzle');
    await toSolver(page);
    const link = page.locator('#slvHelp [data-search-help]');
    const dlg = page.locator('#searchHelp');

    // the link, under the folded Search Options card
    await expect(page.locator('#slvOpts')).toBeHidden();
    await expect(link).toBeVisible();
    await expect(link).toHaveText('About the search types');
    await link.click();
    await expect(dlg.locator('h3')).toHaveText('About the Search Types');
    await expect(dlg).toContainText('Which should I pick?');
    for (const name of ['Full Search', 'Optimized Paths', 'Relaxed', 'Free Disk and Continue']) {
      await expect(dlg.locator('dt', { hasText: name }).first()).toBeVisible();
    }
    // information only: one button, Close, which has the focus; the body scrolls
    await expect(dlg.locator('[data-x]')).toHaveCount(1);
    await expect(dlg.locator('[data-x="close"]')).toBeFocused();
    const body = dlg.locator('.cb');
    expect(await body.evaluate((el) => getComputedStyle(el).overflowY)).toBe('auto');
    // the card inside the window, the body scrolling within it
    const card = await dlg.locator('.cfm').boundingBox();
    const view =
      page.viewportSize() ??
      (await page.evaluate(() => ({ width: innerWidth, height: innerHeight })));
    expect(card).not.toBeNull();
    expect(card?.y ?? -1).toBeGreaterThanOrEqual(0);
    expect((card?.y ?? 0) + (card?.height ?? Infinity)).toBeLessThanOrEqual(view.height);
    expect(await body.evaluate((el) => el.scrollHeight > el.clientHeight)).toBe(true);
    await page.keyboard.press('Escape');
    await expect(dlg).toHaveCount(0);

    // Close closes it too; the guide's link goes to the system's browser
    await link.click();
    await expect(dlg).toBeVisible();
    await app.evaluate(({ shell }) => {
      const opened: string[] = [];
      (globalThis as unknown as { opened: string[] }).opened = opened;
      shell.openExternal = (url: string) => {
        opened.push(url);
        return Promise.resolve();
      };
    });
    await dlg.locator('a[data-help="searchTypes"]').click();
    await expect
      .poll(() => app.evaluate(() => (globalThis as unknown as { opened: string[] }).opened))
      .toEqual(['https://shapelogic.xyz/docs/puzzle-types/sliding/#which-search-to-use']);
    await expect(dlg).toBeVisible();
    await dlg.locator('[data-x="close"]').click();
    await expect(dlg).toHaveCount(0);

    // over Choose Search Type, which stays open and unanswered under it
    await page.click('#slvMode [data-m="dis"]');
    await expect(page.locator('#slvMode .mcard[data-m="dis"]')).toHaveClass(/on/);
    await solverSettled(page);
    await runButton(page, 'start');
    const ask = page.locator('#searchType');
    await expect(ask.locator('h3')).toHaveText('Choose Search Type');
    await ask.locator('[data-search-help]').click();
    await expect(dlg).toBeVisible();
    await expect(ask).toBeVisible();
    await page.keyboard.press('Escape');
    await expect(dlg).toHaveCount(0);
    await expect(ask).toBeVisible();
    await ask.locator('[data-x="cancel"]').click();
    await expect(ask).toHaveCount(0);
    await solverSettled(page);
    // nothing was solved: Solve is offered again
    await expect(page.locator('#leftS [data-r="start"]')).toBeEnabled();

    // a brick puzzle's card has no link
    await openFixture(page, 'CubeInCage.xmpuzzle');
    await toSolver(page);
    await expect(page.locator('#slvHelp')).toBeEmpty();
  } finally {
    await a.close();
  }
});
