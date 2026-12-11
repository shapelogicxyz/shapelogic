// SPDX-License-Identifier: GPL-3.0-or-later
//
// What opening a file repairs (FILE-REPAIRS-AND-BACKUPS-PLAN stages C and
// F). An older file whose repairs are all cleanups (no shape uids) opens
// with no unsaved mark and is written at once, its original kept first (a
// `before` and a `fixOnOpen` backup), the flash saying what was fixed;
// opened again, it is not written. A file whose tray no shape fits, a
// BurrTools file and a newer one are never written on open, the first two
// unsaved from the open on. A read-only copy of an older file opens unsaved,
// the error in the status line and the repairs in the list of unsaved
// changes; the close asks, and a Save writes them once it can. A window
// that holds such a file read-only (another window owns it) does not write
// it. Every file is a copy in the test's own folder, from tests/data's
// originals (helpers/saved-fixtures.ts's ORIGINALS: the run's saved copies
// have nothing to repair) or written here.

import { chmodSync, copyFileSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { gunzipSync } from 'node:zlib';

import { expect, test } from '@playwright/test';
import type { Page } from '@playwright/test';

import {
  answerDialogs,
  appOf,
  BUILT,
  command,
  docOf,
  ENGINE,
  launch,
  menu,
  nextWindow,
  ORIGINALS,
  saveBackups,
} from './app.ts';

test.skip(ENGINE === null || !BUILT, 'needs the release engine and `npm run build`');

function tmp(): string {
  return mkdtempSync(join(tmpdir(), 'sl-e2e-open-repairs-'));
}

/** An older ShapeLogic file whose one repair is its 6 shapes' uids (tests/data/puzzles/tilted). */
const OLDER = 'tilted/EightByEight.xmpuzzle';
const OLDER_NAME = 'EightByEight.xmpuzzle';
const OLDER_FIXED = 'Fixed and saved EightByEight.xmpuzzle: 6 shapes given a uid';

/** A copy of a file of tests/data/puzzles in `dir`, under its own name. */
function copyOf(dir: string, name: string): string {
  const file = join(dir, name.slice(name.lastIndexOf('/') + 1));
  copyFileSync(join(ORIGINALS, name), file);
  return file;
}

/**
 * A Tilted Square puzzle written by a release (uids and all), whose second
 * shape is two cells high: it cannot lie on the board, so the tray is
 * dropped as the file opens (a loss).
 */
const THICK = `<?xml version="1.0"?>
<puzzle version="1.0.0"><gridType type="0"/><tray size="4" over="1" down="0" allowance="0" placement="best" shiftX="0" shiftY="0"/><colors/><shapes><voxel x="1" y="1" z="1" type="0" uid="0000000000005b01">#</voxel><voxel x="1" y="1" z="2" type="0" uid="0000000000005b02">##</voxel></shapes><problems/><comment/></puzzle>
`;

/** A file a newer release wrote, its shapes without uids: a cleanup, which a newer file never saves on open. */
const NEWER = `<?xml version="1.0"?>
<puzzle version="9.0.0"><gridType type="0"/><colors/><shapes><voxel x="2" y="1" z="1" type="0">##</voxel><voxel x="1" y="1" z="1" type="0">#</voxel></shapes><problems/><comment/></puzzle>
`;

/** Empties the status line, so that the next flash is told apart. */
async function clearStatus(page: Page): Promise<void> {
  await page.evaluate(() => {
    const st = document.getElementById('stText');
    if (st !== null) {
      st.textContent = '';
    }
  });
}

/**
 * Opens a file by its path as the system does (the window handed it, as
 * Open Recent and a drop are), unsaved changes given up first, and waits
 * for it to be the window's document.
 */
async function openFile(page: Page, file: string): Promise<void> {
  const stage = page.locator('#stage');
  const before = await stage.getAttribute('data-generation');
  const dirty = (await stage.getAttribute('data-dirty')) === '1';
  await clearStatus(page);
  await command(page, { cmd: 'openPath', path: file });
  if (dirty) {
    await page.click('#discard [data-x="drop"]');
  }
  await expect(stage).not.toHaveAttribute('data-generation', before ?? '');
  await expect(stage).toHaveAttribute('data-path', file);
}

/** The shapes of a puzzle file that carry a uid. */
function shapeUids(file: string): number {
  const bytes = readFileSync(file);
  const xml = (bytes[0] === 0x1f ? gunzipSync(bytes) : bytes).toString('utf8');
  return [...xml.matchAll(/<voxel [^>]*\buid="/g)].length;
}

test('an older file with cleanups alone opens saved and is written at once, its original kept first', async () => {
  const dir = tmp();
  const file = copyOf(dir, OLDER);
  const original = readFileSync(file);
  expect(shapeUids(file)).toBe(0);
  const a = await launch();
  try {
    const { page } = a;
    await openFile(page, file);
    // written once its backups are kept: the flash says what was fixed
    await expect(page.locator('#stText')).toHaveText(OLDER_FIXED);
    await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '0');
    await expect(page.locator('#fname')).toHaveText(OLDER_NAME);
    const written = readFileSync(file);
    expect(written.equals(original)).toBe(false);
    expect(shapeUids(file)).toBe(6);
    const snap = await docOf(page);
    expect(snap.dirty).toBe(false);
    expect(snap.saveOnOpen).toBe(false);
    expect(snap.repairs.map((r) => r.text)).toEqual(['6 shapes given a uid']);
    // the file as it was, then what the cleanup save wrote, with the repairs as what changed
    const [kept] = saveBackups(a.userData);
    expect(kept?.path).toBe(file);
    expect(kept?.backups.map((b) => b.record.reason)).toEqual(['before', 'fixOnOpen']);
    expect(kept?.backups[0]?.bytes.equals(original)).toBe(true);
    expect(kept?.backups[1]?.bytes.equals(written)).toBe(true);
    expect(kept?.backups[1]?.record.repairs.map((r) => r.text)).toEqual(['6 shapes given a uid']);

    // opened again: nothing to repair, nothing written
    await openFile(page, file);
    await expect(page.locator('#stText')).toHaveText(`Opened ${OLDER_NAME}`);
    expect((await docOf(page)).repairs).toEqual([]);
    expect(readFileSync(file).equals(written)).toBe(true);
    expect(saveBackups(a.userData)[0]?.backups).toHaveLength(2);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a file whose tray no shape fits, a BurrTools file and a newer file are not written on open', async () => {
  const dir = tmp();
  const thick = join(dir, 'thick.xmpuzzle');
  writeFileSync(thick, THICK);
  const burr = copyOf(dir, 'CubeInCage.xmpuzzle');
  const newer = join(dir, 'newer.xmpuzzle');
  writeFileSync(newer, NEWER);
  const bytes = new Map([thick, burr, newer].map((f) => [f, readFileSync(f)]));
  const a = await launch();
  try {
    const { page } = a;
    const stage = page.locator('#stage');

    // the tray dropped: told, unsaved at once, and its loss listed
    await openFile(page, thick);
    await expect(page.locator('#notice')).toContainText('does not fit its tilted tray');
    await page.click('#notice [data-x="ok"]');
    await expect(stage).toHaveAttribute('data-dirty', '1');
    await expect(page.locator('#fname')).toHaveText('thick.xmpuzzle●');
    const dropped = await docOf(page);
    expect(dropped.saveOnOpen).toBe(false);
    expect(dropped.repairs.map((r) => [r.kind, r.cls])).toEqual([['trayDropped', 'loss']]);
    await expect(page.locator('#stText')).toHaveText('Opened thick.xmpuzzle');

    // a BurrTools file: unsaved at once, not written
    await openFile(page, burr);
    await expect(stage).toHaveAttribute('data-dirty', '1');
    await expect(page.locator('#stText')).toHaveText('Opened CubeInCage.xmpuzzle');
    const burrTools = await docOf(page);
    expect(burrTools.origin).toBe('burrTools');
    expect(burrTools.saveOnOpen).toBe(false);

    // a newer file: its cleanups not saved on open (stage G asks at its first save)
    await openFile(page, newer);
    await expect(page.locator('#stText')).toHaveText('Opened newer.xmpuzzle');
    const fromNewer = await docOf(page);
    expect(fromNewer.origin).toBe('newer');
    expect(fromNewer.repairs.map((r) => r.cls)).toEqual(['cleanup']);
    expect(fromNewer.saveOnOpen).toBe(false);
    await expect(stage).toHaveAttribute('data-dirty', '0');

    // none of them written, none backed up
    for (const [f, b] of bytes) {
      expect(readFileSync(f).equals(b), f).toBe(true);
    }
    expect(saveBackups(a.userData)).toEqual([]);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a read-only copy of an older file opens unsaved with the error, the close asks, and a Save writes it once it can', async () => {
  const dir = tmp();
  const file = copyOf(dir, OLDER);
  const original = readFileSync(file);
  chmodSync(file, 0o444);
  const a = await launch();
  try {
    const { page } = a;
    const stage = page.locator('#stage');
    await openFile(page, file);
    await expect(page.locator('#stText')).toHaveText(
      /^Opened EightByEight\.xmpuzzle, but what opening it fixed could not be saved: .*read-only.*\. It is kept until you save\.$/,
    );
    // the repairs kept, unsaved: the mark, though the engine's document is not dirty
    await expect(stage).toHaveAttribute('data-dirty', '1');
    await expect(page.locator('#fname')).toHaveText(`${OLDER_NAME}●`);
    expect((await docOf(page)).dirty).toBe(false);
    expect(readFileSync(file).equals(original)).toBe(true);
    // (the file as it was kept before the write was tried)
    expect(saveBackups(a.userData)[0]?.backups.map((b) => b.record.reason)).toEqual(['before']);

    // the mark's list names them
    await page.click('#fname button.dirty');
    const list = page.locator('#unsavedList');
    await expect(list.locator('.chg li')).toHaveText([
      'File: 6 shapes given a uid as it opened, not saved yet',
    ]);
    await list.locator('[data-x=""]').click();
    await expect(list).toHaveCount(0);

    // the window's close asks about them; Cancel keeps it
    const win = await appOf(page).browserWindow(page);
    await win.evaluate((w: Electron.BrowserWindow) => {
      w.close();
    });
    const ask = page.locator('#closeAsk');
    await expect(ask).toBeVisible();
    await expect(ask.locator('.chg li')).toHaveText([
      'File: 6 shapes given a uid as it opened, not saved yet',
    ]);
    await ask.locator('[data-x="cancel"]').click();
    await expect(ask).toHaveCount(0);

    // writable again: Save writes them, the mark goes, the backup records them
    chmodSync(file, 0o644);
    await clearStatus(page);
    await menu(page, 'save');
    await expect(page.locator('#stText')).toHaveText(`Saved ${OLDER_NAME}`);
    await expect(stage).toHaveAttribute('data-dirty', '0');
    await expect(page.locator('#fname')).toHaveText(OLDER_NAME);
    expect(shapeUids(file)).toBe(6);
    const backups = saveBackups(a.userData)[0]?.backups;
    expect(backups?.map((b) => b.record.reason)).toEqual(['before', 'save']);
    expect(backups?.[1]?.record.repairs.map((r) => r.text)).toEqual(['6 shapes given a uid']);
    expect(backups?.[1]?.bytes.equals(readFileSync(file))).toBe(true);
  } finally {
    await a.close();
    chmodSync(file, 0o644);
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a window that holds an older file read-only does not write it', async () => {
  const dir = tmp();
  const file = copyOf(dir, OLDER);
  const original = readFileSync(file);
  // the first window owns the file without having fixed it: read-only as it opened
  chmodSync(file, 0o444);
  const a = await launch();
  try {
    const { app, page } = a;
    await openFile(page, file);
    await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '1');
    chmodSync(file, 0o644);

    // the second window holds it read-only: not written there
    const b = await nextWindow(app, () => menu(page, 'newWindow'));
    await clearStatus(b);
    await answerDialogs(b, { open: file });
    await b.keyboard.press('Control+o');
    await expect(b.locator('#stage')).toHaveAttribute('data-path', file);
    await expect(b.locator('#stage')).toHaveAttribute('data-read-only', '1');
    await expect(b.locator('#stText')).toHaveText(
      'Open in another window: read-only here; Save As keeps your changes',
    );
    await expect(b.locator('#stage')).toHaveAttribute('data-dirty', '0');
    expect((await docOf(b)).saveOnOpen).toBe(true);
    expect(readFileSync(file).equals(original)).toBe(true);
    expect(saveBackups(a.userData)[0]?.backups.map((x) => x.record.reason)).toEqual(['before']);
  } finally {
    await a.close();
    chmodSync(file, 0o644);
    rmSync(dir, { recursive: true, force: true });
  }
});
