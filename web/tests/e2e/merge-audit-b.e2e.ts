// SPDX-License-Identifier: GPL-3.0-or-later
//
// Audit B of docs/PLAN_FINISHED/MERGE-PUZZLE-FILES-PLAN.md (stages 5 to 9):
// the flows merge.e2e.ts leaves out. Two puzzles on other grids refused in
// a box, with nothing changed and the other file dropped; a list made stale
// by an edit after it was made (the test's own engine call stands in for
// the edit another window cannot make) refused at Merge, with nothing
// merged, and the list made again; Esc cancels and drops the other file; and the path grant: a page
// that names a file for merge.open that no dialog gave is refused before
// the engine reads it.

import { copyFileSync, mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';

import { expect, test } from '@playwright/test';
import type { Page } from '@playwright/test';

import type { Snapshot } from '../../src/engine/api.generated.ts';
import {
  answerDialogs,
  BUILT,
  docOf,
  ENGINE,
  engineCall,
  launch,
  menu,
  openFixture,
} from './app.ts';

test.skip(ENGINE === null || !BUILT, 'needs the release engine and `npm run build`');

const MERGE = resolve(import.meta.dirname, '../../../tests/data/merge');

/** The fixtures copied into a folder of the test's own. */
function copies(dir: string, ...names: string[]): string[] {
  return names.map((n) => {
    const to = join(dir, `${n}.xmpuzzle`);
    copyFileSync(join(MERGE, `${n}.xmpuzzle`), to);
    return to;
  });
}

/** Each problem's name and saved solutions. */
function saved(doc: Snapshot): Record<string, number> {
  return Object.fromEntries(doc.problems.map((p) => [p.name, p.saved]));
}

/** How merge.plan answers now: 'made', or the engine's error. */
async function planAnswer(page: Page): Promise<string> {
  return engineCall(page, 'merge.plan').then(
    () => 'made',
    (e: unknown) => String(e),
  );
}

test('audit B: another grid is refused in a box; nothing changes and the other file is dropped', async () => {
  const dir = mkdtempSync(join(tmpdir(), 'sl-e2e-merge-b-'));
  const [a, other] = copies(dir, 'cube_a', 'slide_b') as [string, string];
  const app = await launch();
  const page = app.page;
  try {
    await openFixture(page, a);
    const before = await docOf(page);
    await answerDialogs(page, { open: other });
    await menu(page, 'mergePuzzle');
    const box = page.locator('#mergeRefused');
    await expect(box).toBeVisible();
    // the engine's words, as the command line gives them
    await expect(box).toContainText(
      'This puzzle is on the bricks grid and slide_b.xmpuzzle on the sliding grid: only puzzles on the same grid can be merged',
    );
    await expect(page.locator('#mergeFiles')).toHaveCount(0);
    await box.locator('[data-x="ok"]').click();
    await expect(box).toHaveCount(0);
    await expect.poll(() => planAnswer(page)).toContain('invalid_state');
    const after = await docOf(page);
    expect(after.dirty).toBe(false);
    expect(after.revision).toBe(before.revision);
    expect(saved(after)).toEqual(saved(before));
  } finally {
    await app.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('audit B: a list made stale by an edit is refused at Merge, made again, and merges', async () => {
  const dir = mkdtempSync(join(tmpdir(), 'sl-e2e-merge-b-'));
  const [a, b] = copies(dir, 'cube_a', 'cube_b') as [string, string];
  const app = await launch();
  const page = app.page;
  try {
    await openFixture(page, a);
    await answerDialogs(page, { open: b });
    await menu(page, 'mergePuzzle');
    const dlg = page.locator('#mergeFiles');
    await expect(dlg.locator('.mg-tree')).toBeVisible();
    await expect(dlg.locator('[data-f="summary"]')).toHaveText(
      'Adds 1 problem, 1 solution; leaves 1 difference as it is.',
    );
    // the test hook: an edit the dialog does not see (another window cannot make one)
    await engineCall(page, 'document.setNotes', { text: 'edited after the list' });
    await dlg.locator('[data-x="go"]').click();
    // the list is made again and shown, saying why (audit B, B10)
    const again = dlg.locator('[data-f="again"]');
    await expect(again).toBeVisible();
    await expect(again).toContainText('The merge was not made');
    await expect(again).toContainText('changed since the list was made');
    await expect(page.locator('#notice')).toHaveCount(0);
    // nothing merged: the problem only the other file has is not here
    const doc = await docOf(page);
    expect(saved(doc)).toEqual({ 'Pelikan 1': 1, 'Pelikan 2': 0 });
    expect(doc.notes).toBe('edited after the list');
    // the list made again merges
    await expect(dlg.locator('[data-f="summary"]')).toHaveText(
      'Adds 1 problem, 1 solution; leaves 2 differences as they are.',
    );
    await dlg.locator('[data-x="go"]').click();
    await expect(dlg).toHaveCount(0);
    const merged = await docOf(page);
    expect(saved(merged)).toEqual({ 'Pelikan 1': 1, 'Pelikan 2': 1, 'Pelikan grouped': 0 });
    expect(merged.notes).toBe('edited after the list');
    await expect.poll(() => planAnswer(page)).toContain('invalid_state');
  } finally {
    await app.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('audit B: Esc cancels the dialog: nothing merged, the other file dropped', async () => {
  const dir = mkdtempSync(join(tmpdir(), 'sl-e2e-merge-b-'));
  const [a, b] = copies(dir, 'cube_a', 'cube_b') as [string, string];
  const app = await launch();
  const page = app.page;
  try {
    await openFixture(page, a);
    await answerDialogs(page, { open: b });
    await menu(page, 'mergePuzzle');
    const dlg = page.locator('#mergeFiles');
    await expect(dlg.locator('.mg-tree')).toBeVisible();
    await dlg.locator('.mg-tree').focus();
    await page.keyboard.press('Escape');
    await expect(dlg).toHaveCount(0);
    await expect.poll(() => planAnswer(page)).toContain('invalid_state');
    const doc = await docOf(page);
    expect(doc.dirty).toBe(false);
    expect(saved(doc)).toEqual({ 'Pelikan 1': 1, 'Pelikan 2': 0 });
  } finally {
    await app.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('audit B: merge.open naming a file no dialog gave is refused before the engine', async () => {
  const dir = mkdtempSync(join(tmpdir(), 'sl-e2e-merge-b-'));
  const [a, b, other] = copies(dir, 'cube_a', 'cube_b', 'stack_b') as [string, string, string];
  const app = await launch();
  const page = app.page;
  try {
    await openFixture(page, a);
    const refused =
      /invalid_argument: \S+ was not chosen in a file dialog or dropped on the window/;
    await expect(engineCall(page, 'merge.open', { path: b })).rejects.toThrow(refused);
    await expect.poll(() => planAnswer(page)).toContain('invalid_state');
    // a file the open dialog gave is read; another one still is not
    await answerDialogs(page, { open: b });
    await menu(page, 'mergePuzzle');
    await expect(page.locator('#mergeFiles .mg-tree')).toBeVisible();
    await expect(engineCall(page, 'merge.open', { path: other })).rejects.toThrow(refused);
    await page.click('#mergeFiles [data-x="cancel"]');
    await expect(page.locator('#mergeFiles')).toHaveCount(0);
  } finally {
    await app.close();
    rmSync(dir, { recursive: true, force: true });
  }
});
