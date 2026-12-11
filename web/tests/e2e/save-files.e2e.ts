// SPDX-License-Identifier: GPL-3.0-or-later
//
// View ▸ Manage Save Files… (shell/save-files.ts; FILE-REPAIRS-AND-BACKUPS-
// PLAN stage H) over the save backups the app keeps in its data folder
// (main/save-backups.ts): two saves keep two backups with what changed at
// each; Restore asks about the window's unsaved changes first, then opens
// the older backup as the file with the unsaved mark, the file untouched
// until Save, which writes it and keeps a third; Delete and Delete All
// Backups of This File ask first; a file that is gone lists in gray, cannot
// be restored, and opens as a copy in a new, untitled window.

import { copyFileSync, mkdtempSync, readFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

import { expect, test } from '@playwright/test';
import type { Locator, Page } from '@playwright/test';

import {
  answerDialogs,
  appOf,
  BUILT,
  docOf,
  ENGINE,
  engineCall,
  FIXTURES,
  launch,
  menu,
  nextWindow,
  openInEngine,
  saveBackups,
  settled,
} from './app.ts';

test.skip(ENGINE === null || !BUILT, 'needs the release engine and `npm run build`');

/** A directory of the test's own, with a copy of Bermuda (the engine's own save of it). */
function bermuda(): { dir: string; file: string } {
  const dir = mkdtempSync(join(tmpdir(), 'sl-e2e-savefiles-'));
  const file = join(dir, 'Bermuda.xmpuzzle');
  copyFileSync(join(FIXTURES, 'Bermuda.xmpuzzle'), file);
  return { dir, file };
}

/** Opens a file by File ▸ Open. */
async function open(page: Page, file: string): Promise<void> {
  await answerDialogs(page, { open: file });
  await menu(page, 'open');
  await expect(page.locator('#fname')).toHaveText('Bermuda.xmpuzzle');
  await settled(page);
}

/** The notes changed, then File ▸ Save, waited for until its flash says it saved (its backups are kept by then). */
async function saveNotes(page: Page, notes: string): Promise<void> {
  await engineCall(page, 'document.setNotes', { text: notes });
  await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '1');
  await save(page);
}

async function save(page: Page): Promise<void> {
  await page.evaluate(() => {
    const st = document.getElementById('stText');
    if (st !== null) {
      st.textContent = '';
    }
  });
  await menu(page, 'save');
  await expect(page.locator('#stText')).toHaveText('Saved Bermuda.xmpuzzle');
  await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '0');
}

/** View ▸ Manage Save Files…, shown with this many backups listed. */
async function openDialog(page: Page, rows: number): Promise<Locator> {
  await menu(page, 'saveFiles');
  const dlg = page.locator('#saveFiles');
  await expect(dlg.locator('.sf-row')).toHaveCount(rows);
  return dlg;
}

test('two saves keep two backups with their changes; Restore opens the older with the dot, asking first, and Save keeps a third', async () => {
  const { dir, file } = bermuda();
  const a = await launch();
  const { page } = a;
  try {
    await open(page, file);
    await saveNotes(page, 'the first save');
    await saveNotes(page, 'the second save');
    const second = readFileSync(file);
    // the file as it was, then each save with what changed
    const kept = saveBackups(a.userData)[0]?.backups ?? [];
    expect(kept.map((b) => b.record.reason)).toEqual(['before', 'save', 'save']);
    for (const b of kept.slice(1)) {
      expect(b.record.entries?.map((e) => `${e.subject}: ${e.text}`)).toEqual(['Notes: changed']);
    }

    const dlg = await openDialog(page, 3);
    await expect(dlg.locator('.sf-total')).toHaveText(/^1 file, 3 backups, .+ in all$/);
    await expect(dlg.locator('.sf-fhead .sf-ft')).toHaveText('Bermuda.xmpuzzle');
    await expect(dlg.locator('.sf-fhead .sf-path')).toHaveText(file);
    await expect(dlg.locator('.sf-fhead .sf-path.gone')).toHaveCount(0);
    // the newest first: two saves, then the file as it was
    const rows = dlg.locator('.sf-row');
    await expect(rows.nth(0).locator('.sf-t')).toContainText('Saved');
    await expect(rows.nth(0).locator('.sf-m')).toContainText('Notes: changed');
    await expect(rows.nth(1).locator('.sf-m')).toContainText('Notes: changed');
    await expect(rows.nth(2).locator('.sf-t')).toContainText('The file before a save');
    await expect(rows.nth(0)).toHaveAttribute('aria-selected', 'true');
    // the older save's details: what changed, its file
    await rows.nth(1).click();
    await expect(rows.nth(1)).toHaveAttribute('aria-selected', 'true');
    const detail = dlg.locator('.sf-detail');
    await expect(detail.locator('.sf-changes li')).toHaveText(['Notes: changed']);
    await expect(detail.locator('.sf-dl code')).toHaveText(file);

    // the window's unsaved changes are asked about first: Cancel keeps them and the dialog
    await engineCall(page, 'document.setNotes', { text: 'not saved' });
    await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '1');
    await detail.locator('[data-act="restore"]').click();
    await page.locator('#discard [data-x="cancel"]').click();
    await expect(page.locator('#discard')).toHaveCount(0);
    await expect(dlg).toBeVisible();
    expect((await docOf(page)).notes).toBe('not saved');
    // Don't Save: the older backup opened as the file, unsaved, the file untouched
    await detail.locator('[data-act="restore"]').click();
    await page.locator('#discard [data-x="drop"]').click();
    await expect(dlg).toHaveCount(0);
    // the file's name with the unsaved mark (the dot)
    await expect(page.locator('#fname')).toHaveText('Bermuda.xmpuzzle●');
    await expect(page.locator('#fname button.dirty')).toBeVisible();
    await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '1');
    await expect(page.locator('#stText')).toContainText(
      'Restored Bermuda.xmpuzzle from its backup',
    );
    const restored = await docOf(page);
    expect(restored.notes).toBe('the first save');
    expect(restored.path).toBe(file);
    expect(readFileSync(file).equals(second)).toBe(true);

    // Save writes it over the file, and keeps a third save's backup
    await save(page);
    expect(openInEngine(file).notes).toBe('the first save');
    const after = saveBackups(a.userData)[0]?.backups ?? [];
    expect(after.map((b) => b.record.reason)).toEqual(['before', 'save', 'save', 'save']);
    expect(after[3]?.bytes.equals(readFileSync(file))).toBe(true);
    // the dialog lists it, the newest first
    const again = await openDialog(page, 4);
    await expect(again.locator('.sf-row').nth(0).locator('.sf-t')).toContainText('Saved');
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('Delete asks and deletes; a file gone lists in gray and opens as a copy in a new untitled window; Delete All asks', async () => {
  const { dir, file } = bermuda();
  const a = await launch();
  const { page } = a;
  try {
    await open(page, file);
    await saveNotes(page, 'kept');
    const dlg = await openDialog(page, 2);
    const detail = dlg.locator('.sf-detail');
    // Delete asks: Cancel keeps it
    await detail.locator('[data-act="delete"]').click();
    const ask = page.locator('#saveFilesDelete');
    await expect(ask).toContainText('Bermuda.xmpuzzle');
    await ask.locator('[data-x="cancel"]').click();
    await expect(ask).toHaveCount(0);
    await expect(dlg.locator('.sf-row')).toHaveCount(2);
    expect(saveBackups(a.userData)[0]?.backups).toHaveLength(2);
    // Delete: the newest (selected) goes, the file as it was stays
    await detail.locator('[data-act="delete"]').click();
    await ask.locator('[data-x="delete"]').click();
    await expect(dlg.locator('.sf-row')).toHaveCount(1);
    expect(saveBackups(a.userData)[0]?.backups.map((b) => b.record.reason)).toEqual(['before']);

    // the file gone: its path in gray, no Restore, Open as Copy still
    rmSync(file);
    await dlg.locator('[data-x="refresh"]').click();
    await expect(dlg.locator('.sf-fhead .sf-path.gone')).toHaveText(file);
    await expect(dlg.locator('.sf-fhead .sf-fm')).toContainText('not there any more');
    await expect(detail.locator('[data-act="restore"]')).toBeDisabled();
    await expect(detail.locator('.sf-dl code.gone')).toHaveText(file);
    const copy = await nextWindow(appOf(page), () => detail.locator('[data-act="copy"]').click());
    await expect(copy.locator('#fname')).toHaveText(
      /^Bermuda \(backup \d{4}-\d\d-\d\d \d\d\.\d\d\)\.xmpuzzle$/,
    );
    await expect(copy.locator('#stage')).toHaveAttribute('data-dirty', '0');
    const shown = await docOf(copy);
    expect(shown.path).toBeNull();
    // the file as it was before the save (the fixture's notes)
    expect(shown.notes).not.toBe('kept');

    // Delete All Backups of This File asks, then the list is empty
    await detail.locator('[data-act="deleteAll"]').click();
    const all = page.locator('#saveFilesDeleteAll');
    await expect(all).toContainText(file);
    await all.locator('[data-x="delete"]').click();
    await expect(dlg.locator('.sf-empty')).toBeVisible();
    await expect(dlg.locator('.sf-total')).toHaveText('');
    expect(saveBackups(a.userData)).toEqual([]);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});
