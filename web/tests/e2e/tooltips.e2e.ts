// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every control has a tooltip: each button, switch, check box, radio
// button, list, number field and slider shown in the three workspaces (a
// brick puzzle with solutions, a sliding and a stacking one; the search
// options open, the pieces as a table), the Display menu and the settings
// pages carries a title, its own or one of a near ancestor's (a label's or
// a row's), which the page shows on hover (held in data-hover-title while
// the pointer is on it). The unsaved mark after the puzzle's name names
// the changes in its tooltip, told again while the pointer stays, and
// opens their list by a click, Enter or Space, with "Show tooltips" off
// too (CHANGES-SINCE-SAVE-PLAN.md, stage 9).

import { copyFileSync, mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

import { expect, test } from '@playwright/test';
import type { Page } from '@playwright/test';

import {
  BUILT,
  command,
  ENGINE,
  engineCall,
  FIXTURES,
  launch,
  menu,
  openFixture,
  shapes,
} from './app.ts';
import type { App } from './app.ts';

test.skip(ENGINE === null || !BUILT, 'needs the release engine and `npm run build`');

let a: App;
test.beforeEach(async () => {
  a = await launch();
});
test.afterEach(async () => {
  await a.close();
});

/** The controls shown without a tooltip, described for the failure message. */
async function untitled(page: Page): Promise<string[]> {
  return page.evaluate(() => {
    const out: string[] = [];
    const sel = 'button, [role=switch], [role=listbox], input, select, textarea, [tabindex="0"]';
    for (const el of document.querySelectorAll<HTMLElement>(sel)) {
      const r = el.getBoundingClientRect();
      if (r.width === 0 || r.height === 0 || el.closest('[aria-hidden="true"]') !== null) {
        continue;
      }
      // the browser shows the nearest title; a label's or a row's counts, a card's does not
      let tipped = false;
      for (let p: HTMLElement | null = el, d = 0; p !== null && d < 4; p = p.parentElement, d++) {
        tipped ||= p.title !== '' || p.dataset.hoverTitle !== undefined;
      }
      if (!tipped) {
        const text = el.textContent.trim().replace(/\s+/g, ' ').slice(0, 30);
        const attrs = [...el.attributes]
          .filter((x) => x.name === 'id' || x.name.startsWith('data-'))
          .map((x) => `[${x.name}=${x.value}]`)
          .join('');
        out.push(`${el.tagName.toLowerCase()}${attrs} "${text}"`);
      }
    }
    return out;
  });
}

test('every control shown has a tooltip', async () => {
  test.setTimeout(180_000);
  const { page } = a;
  const missing = new Set<string>();
  const check = async (where: string): Promise<void> => {
    for (const m of await untitled(page)) {
      missing.add(`${where}: ${m}`);
    }
  };
  for (const f of [
    'BallRoom_solved.xmpuzzle',
    'test_sliding_solver.xmpuzzle',
    'test_stacking_hanoi.xmpuzzle',
  ]) {
    await openFixture(page, f);
    await page.keyboard.press('Control+1');
    await check(`${f} entities`);
    await page.click('#bDisp');
    await check(`${f} display menu`);
    await page.keyboard.press('Escape');
    await page.keyboard.press('Control+2');
    await check(`${f} puzzle`);
    // a stacking puzzle has no Groups section
    if (await page.locator('#pzGrpHead').isVisible()) {
      await page.click('#pzGrpHead');
      await check(`${f} puzzle groups`);
      await page.click('#pzGrpHead');
    }
    await page.keyboard.press('Control+3');
    if (await page.locator('#slvOpts').isHidden()) {
      await page.click('#slvOptHead');
    }
    // a solution chosen shows the player (the stacking fixture has none stored)
    const row = page.locator('#slvList .lrow[data-id]').first();
    if ((await row.count()) > 0) {
      await row.click();
    }
    await check(`${f} solver`);
    // the Play workspace: a sliding and a stacking puzzle have it
    if (await page.locator('.rbtn[data-tab=play]').isVisible()) {
      await page.keyboard.press('Control+4');
      await expect(page.locator('#playStage')).toHaveAttribute('data-game', '1');
      await check(`${f} play`);
    }
  }
  await menu(page, 'settings');
  for (const b of await page.locator('#setNav button').all()) {
    await b.click();
    await check('settings');
  }
  expect([...missing]).toEqual([]);
});

test('the page draws the tooltip of the control under the pointer', async () => {
  const { page } = a;
  const tip = page.locator('.hovertip');
  const btn = page.locator('#btnSettings');
  const title = await btn.getAttribute('title');
  expect(title).toMatch(/Settings/);
  await btn.hover();
  await expect(tip).toBeVisible();
  await expect(tip).toHaveText(title ?? '');
  // held while the pointer is on it, so the native tooltip has nothing to show
  await expect(btn).not.toHaveAttribute('title', /./);
  await page.mouse.move(2, 300);
  await expect(tip).toBeHidden();
  await expect(btn).toHaveAttribute('title', title ?? '');
  // "Show tooltips" off: none
  await page.keyboard.press('Control+,');
  await page.click('#setPg .switch[data-k="tips"]');
  await page.keyboard.press('Escape');
  await btn.hover();
  await page.waitForTimeout(1000);
  await expect(tip).toBeHidden();
});

test('the unsaved mark names the changes in its tooltip and opens their list', async () => {
  const { page } = a;
  const dir = mkdtempSync(join(tmpdir(), 'sl-e2e-mark-'));
  const file = join(dir, 'Bermuda.xmpuzzle');
  copyFileSync(join(FIXTURES, 'Bermuda.xmpuzzle'), file);
  try {
    const stage = page.locator('#stage');
    const tip = page.locator('.hovertip');
    const list = page.locator('#unsavedList');
    await command(page, { cmd: 'openPath', path: file });
    await expect(page.locator('#fname')).toHaveText('Bermuda.xmpuzzle');
    const mark = page.getByRole('button', { name: /Unsaved changes/ });
    await expect(mark).toHaveCount(0);

    // an edit: the mark, named for a screen reader; on hover its tooltip names the edit
    await engineCall(page, 'document.setNotes', { text: 'a note' });
    await expect(stage).toHaveAttribute('data-dirty', '1');
    await expect(page.locator('#fname')).toHaveText('Bermuda.xmpuzzle●');
    await expect(mark).toHaveAccessibleName('Unsaved changes: show the list');
    await mark.hover();
    await expect(tip).toBeVisible();
    await expect(tip).toHaveText(/^Unsaved changes:\s*Notes: changed$/);
    // another edit while the pointer stays: the tooltip says it too, the
    // mark kept (not drawn anew) through the document's change
    const shape = (await shapes(page))[0];
    expect(shape).toBeDefined();
    await engineCall(page, 'shape.rename', { shape: shape?.id, name: 'Renamed' });
    await expect(tip).toContainText('Shape “Renamed”: name changed (1 edit)');
    await expect(tip).toContainText('Notes: changed');
    await expect(tip).toBeVisible();

    // a click opens the list, Close closes it
    await mark.click();
    await expect(list).toBeVisible();
    const region = list.getByRole('region', { name: 'What changed' });
    await expect(region.locator('li')).toHaveText([
      'Shape “Renamed”: name changed (1 edit)',
      'Notes: changed',
    ]);
    await expect(list.locator('[data-x=""]')).toBeFocused();
    await list.locator('[data-x=""]').click();
    await expect(list).toHaveCount(0);

    // by keyboard: Shift+Tab from the Settings button to the mark, Enter
    // opens the list, Enter on Close (focused) closes it, the focus back on
    // the mark; Space opens it too
    await page.mouse.move(2, 300);
    await page.locator('#btnSettings').focus();
    await page.keyboard.press('Shift+Tab');
    await expect(mark).toBeFocused();
    await page.keyboard.press('Enter');
    await expect(list).toBeVisible();
    await expect(region.locator('li')).toHaveCount(2);
    await page.keyboard.press('Enter');
    await expect(list).toHaveCount(0);
    await expect(mark).toBeFocused();
    await page.keyboard.press('Space');
    await expect(list).toBeVisible();
    await page.keyboard.press('Escape');
    await expect(list).toHaveCount(0);

    // "Show tooltips" off: no tooltip, the mark still opens the list
    await page.keyboard.press('Control+,');
    await page.click('#setPg .switch[data-k="tips"]');
    await page.keyboard.press('Escape');
    await mark.hover();
    await page.waitForTimeout(1000);
    await expect(tip).toBeHidden();
    await mark.click();
    await expect(list).toBeVisible();
    // Save saves the puzzle: the mark goes
    await list.locator('[data-x="save"]').click();
    await expect(list).toHaveCount(0);
    await expect(stage).toHaveAttribute('data-dirty', '0');
    await expect(mark).toHaveCount(0);
    await expect(page.locator('#fname')).toHaveText('Bermuda.xmpuzzle');
    // the mark went with the changes: the focus is on the name it followed, not lost to the page
    await expect(page.locator('#fname')).toBeFocused();
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a long name is cut short, never the unsaved mark after it', async () => {
  const { page } = a;
  const dir = mkdtempSync(join(tmpdir(), 'sl-e2e-mark-long-'));
  const name =
    'A puzzle whose name is far longer than the top bar has room for, so it is cut short.xmpuzzle';
  const file = join(dir, name);
  copyFileSync(join(FIXTURES, 'Bermuda.xmpuzzle'), file);
  try {
    await command(page, { cmd: 'openPath', path: file });
    await expect(page.locator('#fname')).toHaveText(name);
    await engineCall(page, 'document.setNotes', { text: 'a note' });
    await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '1');
    await expect(page.locator('#fname')).toHaveText(`${name}●`);
    const mark = page.getByRole('button', { name: /Unsaved changes/ });
    // the name ellipsized; the mark whole inside the bar's name, and the
    // element under its middle (so what takes the focus can be seen and clicked)
    const seen = await mark.evaluate((m) => {
      const fname = document.getElementById('fname');
      const text = fname?.querySelector<HTMLElement>('.fn');
      const r = m.getBoundingClientRect();
      const f = fname?.getBoundingClientRect();
      return {
        cut: text !== null && text !== undefined && text.scrollWidth > text.clientWidth,
        inside: f !== undefined && r.width > 0 && r.left >= f.left && r.right <= f.right + 0.5,
        onTop: document.elementFromPoint(r.left + r.width / 2, r.top + r.height / 2) === m,
      };
    });
    expect(seen).toEqual({ cut: true, inside: true, onTop: true });
    await mark.click();
    await expect(page.locator('#unsavedList')).toBeVisible();
    await page.keyboard.press('Escape');
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});
