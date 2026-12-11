// SPDX-License-Identifier: GPL-3.0-or-later
//
// What opening a file repairs (FILE-REPAIRS-AND-BACKUPS-PLAN stages C, F
// and G). An older file whose repairs are all cleanups (no shape uids) opens
// with no unsaved mark and is written at once, its original kept first (a
// `before` and a `fixOnOpen` backup), the flash saying what was fixed;
// opened again, it is not written. A file whose tray no shape fits, a
// BurrTools file and a newer one are never written on open, the first two
// unsaved from the open on. A read-only copy of an older file opens unsaved,
// the error in the status line and the repairs in the list of unsaved
// changes; the close asks, and a Save writes them once it can. A window
// that holds such a file read-only (another window owns it) does not write
// it. A newer file is told as it opens (with the count of what it dropped),
// and its first save asks (Save Anyway, Save As…, Cancel), once; a
// BurrTools file's first save says it is rewritten (a rescue copy of one
// too, its record carrying the question when it has no comparison, and one
// converted to another grid); Save As to another path asks nothing; a
// close's Save asks before it writes. A Save with a file the system opens
// right behind it never writes that file (the audit's finding 3). With no
// backup to be had (the backups' folder cannot be written), the first save
// over a BurrTools file asks "Save without a backup?" at each Save until
// one writes it, and every save says its backup was not kept (finding 4). Every
// file is a copy in the test's own folder, from tests/data's originals
// (helpers/saved-fixtures.ts's ORIGINALS: the run's saved copies have
// nothing to repair) or written here.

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
  engineCall,
  killForOffer,
  launch,
  menu,
  nextWindow,
  ORIGINALS,
  rescued,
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

/**
 * A file a newer release wrote with data this version does not know: two
 * attributes of the grid and an element of the colors (3 pieces dropped, a
 * loss: unsaved from the open on).
 */
const NEWER_UNKNOWN = `<?xml version="1.0"?>
<puzzle version="9.0.0"><gridType type="0" a="1" b="2"/><colors><x/></colors><shapes><voxel x="2" y="1" z="1" type="0">##</voxel><voxel x="1" y="1" z="1" type="0">#</voxel></shapes><problems/><comment/></puzzle>
`;

/**
 * A BurrTools file whose shape's name is past 1 MiB: its comparison with the
 * file (the rescue record's `base`) is past its longest, so the record keeps
 * the first save's question itself.
 */
const LONG_NAME = `<?xml version="1.0"?>
<puzzle version="2"><gridType type="0"/><colors/><shapes><voxel x="1" y="1" z="1" type="0" name="${'x'.repeat(1 << 20)}">#</voxel></shapes><problems/><comment/></puzzle>
`;

/** A BurrTools file of `shapes` shapes of 4 by 4 by 4 cells: the more, the longer it takes to open. */
function burrToolsOf(shapes: number): string {
  const shape = `<voxel x="4" y="4" z="4" type="0">${'#'.repeat(64)}</voxel>`;
  return `<?xml version="1.0"?>
<puzzle version="2"><gridType type="0"/><colors/><shapes>${shape.repeat(shapes)}</shapes><problems/><comment/></puzzle>
`;
}

/** The newer file's notice, before this version's number. */
const NEWER_HEAD = 'Made with ShapeLogic 9.0.0, newer than this version (';

/** Answers the notice of a newer file as it opens, after checking its words. */
async function newerTold(page: Page, tail: string): Promise<void> {
  const notice = page.locator('#notice');
  await expect(notice).toContainText(NEWER_HEAD);
  await expect(notice).toContainText(
    `). What this version does not know may be dropped when you save it${tail}`,
  );
  await notice.locator('[data-x="ok"]').click();
  await expect(notice).toHaveCount(0);
}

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

    // a newer file: its cleanups not saved on open (its first save asks)
    await openFile(page, newer);
    await expect(page.locator('#stText')).toHaveText('Opened newer.xmpuzzle');
    await newerTold(page, '.');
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

test('a newer file is told as it opens, and its first save asks once', async () => {
  const dir = tmp();
  const newer = join(dir, 'newer.xmpuzzle');
  writeFileSync(newer, NEWER_UNKNOWN);
  const other = join(dir, 'other.xmpuzzle');
  writeFileSync(other, NEWER);
  const third = join(dir, 'third.xmpuzzle');
  writeFileSync(third, NEWER);
  const original = readFileSync(newer);
  const a = await launch();
  try {
    const { page } = a;
    const stage = page.locator('#stage');
    const ask = page.locator('#newerSave');

    // told, with the count of what it dropped; unsaved by that loss
    await openFile(page, newer);
    await newerTold(page, ': 3 pieces of data.');
    await expect(stage).toHaveAttribute('data-dirty', '1');

    // its first save asks; Cancel writes nothing
    await menu(page, 'save');
    await expect(ask).toBeVisible();
    await expect(ask).toContainText('“newer.xmpuzzle” was made with ShapeLogic 9.0.0');
    await expect(ask.locator('[data-x]')).toHaveText(['Cancel', 'Save Anyway', 'Save As…']);
    await ask.locator('[data-x="cancel"]').click();
    await expect(ask).toHaveCount(0);
    await expect(stage).toHaveAttribute('data-dirty', '1');
    expect(readFileSync(newer).equals(original)).toBe(true);
    expect(saveBackups(a.userData)).toEqual([]);

    // Save Anyway writes it
    await clearStatus(page);
    await menu(page, 'save');
    await ask.locator('[data-x="save"]').click();
    await expect(page.locator('#stText')).toHaveText('Saved newer.xmpuzzle');
    await expect(stage).toHaveAttribute('data-dirty', '0');
    expect(readFileSync(newer).equals(original)).toBe(false);
    expect(saveBackups(a.userData)[0]?.backups.map((b) => b.record.reason)).toEqual([
      'before',
      'save',
    ]);

    // a second Save does not ask
    await clearStatus(page);
    await menu(page, 'save');
    await expect(page.locator('#stText')).toHaveText('Saved newer.xmpuzzle');
    await expect(ask).toHaveCount(0);

    // Save As to another path asks nothing, nor a Save after it
    const copy = join(dir, 'copy.xmpuzzle');
    await openFile(page, other);
    await newerTold(page, '.');
    const otherBytes = readFileSync(other);
    await answerDialogs(page, { save: copy });
    await clearStatus(page);
    await menu(page, 'saveAs');
    await expect(page.locator('#stText')).toHaveText('Saved copy.xmpuzzle');
    await expect(ask).toHaveCount(0);
    await clearStatus(page);
    await menu(page, 'save');
    await expect(page.locator('#stText')).toHaveText('Saved copy.xmpuzzle');
    await expect(ask).toHaveCount(0);
    expect(readFileSync(other).equals(otherBytes)).toBe(true);

    // the question's Save As… saves as another file, the newer one left as it is
    const asked = join(dir, 'asked.xmpuzzle');
    await openFile(page, third);
    await newerTold(page, '.');
    const thirdBytes = readFileSync(third);
    await answerDialogs(page, { save: asked });
    await clearStatus(page);
    await menu(page, 'save');
    await ask.locator('[data-x="saveAs"]').click();
    await expect(page.locator('#stText')).toHaveText('Saved asked.xmpuzzle');
    await expect(stage).toHaveAttribute('data-path', asked);
    expect(readFileSync(third).equals(thirdBytes)).toBe(true);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a BurrTools file’s first save says it is rewritten, and a close’s Save asks first', async () => {
  const dir = tmp();
  const burr = copyOf(dir, 'CubeInCage.xmpuzzle');
  const original = readFileSync(burr);
  const second = join(dir, 'second.xmpuzzle');
  copyFileSync(burr, second);
  const a = await launch();
  try {
    const { page } = a;
    const stage = page.locator('#stage');
    const note = page.locator('#burrSave');

    // the note; Cancel writes nothing
    await openFile(page, burr);
    await expect(stage).toHaveAttribute('data-dirty', '1');
    expect((await docOf(page)).origin).toBe('burrTools');
    await menu(page, 'save');
    await expect(note).toHaveText(
      /This file is from BurrTools \(or an early ShapeLogic\)\. Saving writes it in ShapeLogic’s format; BurrTools may not open it again\. The original is kept for 90 days in View ▸ Manage Save Files\./,
    );
    await expect(note.locator('[data-x]')).toHaveText(['Cancel', 'Save As…', 'Save']);
    await note.locator('[data-x="cancel"]').click();
    await expect(note).toHaveCount(0);
    expect(readFileSync(burr).equals(original)).toBe(true);

    // Save writes it, its original kept; a second Save does not ask
    await clearStatus(page);
    await menu(page, 'save');
    await note.locator('[data-x="save"]').click();
    await expect(page.locator('#stText')).toHaveText('Saved CubeInCage.xmpuzzle');
    await expect(stage).toHaveAttribute('data-dirty', '0');
    expect(readFileSync(burr).equals(original)).toBe(false);
    const kept = saveBackups(a.userData)[0];
    expect(kept?.backups.map((b) => b.record.reason)).toEqual(['before', 'save']);
    expect(kept?.backups[0]?.bytes.equals(original)).toBe(true);
    await clearStatus(page);
    await menu(page, 'save');
    await expect(page.locator('#stText')).toHaveText('Saved CubeInCage.xmpuzzle');
    await expect(note).toHaveCount(0);

    // a close's Save asks before it writes; Cancel keeps the window and the file
    await openFile(page, second);
    await expect(stage).toHaveAttribute('data-dirty', '1');
    const win = await appOf(page).browserWindow(page);
    await win.evaluate((w: Electron.BrowserWindow) => {
      w.close();
    });
    const ask = page.locator('#closeAsk');
    await ask.locator('[data-x="save"]').click();
    await expect(note).toBeVisible();
    await note.locator('[data-x="cancel"]').click();
    await expect(note).toHaveCount(0);
    await expect(ask).toHaveCount(0);
    await expect(stage).toHaveAttribute('data-path', second);
    await expect(stage).toHaveAttribute('data-dirty', '1');
    expect(readFileSync(second).equals(original)).toBe(true);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a rescue copy of a BurrTools file reopened: its first save says it is rewritten', async () => {
  const dir = tmp();
  const burr = copyOf(dir, 'CubeInCage.xmpuzzle');
  const original = readFileSync(burr);
  const a = await launch();
  try {
    const { page } = a;
    await openFile(page, burr);
    await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '1');
    await rescued(page);
    // the copy's comparison with the file carries the question; the record does not
    const record = rescueRecord(a.userData);
    expect(record.base).toBeDefined();
    expect(record.firstSave).toBeUndefined();
    await killForOffer(page);
    await page.locator('#rescueAsk [data-x="open"]').click();
    await expect(page.locator('#fname')).toHaveText('CubeInCage.xmpuzzle●');
    // the reopened copy's origin is its own; the list's line says BurrTools,
    // and the engine still holds the first save's question
    const reopened = await docOf(page);
    expect(reopened.origin).toBe('current');
    expect(reopened.firstSave).toBe('burrTools');
    await menu(page, 'save');
    const note = page.locator('#burrSave');
    await expect(note).toBeVisible();
    await note.locator('[data-x="cancel"]').click();
    await expect(note).toHaveCount(0);
    expect(readFileSync(burr).equals(original)).toBe(true);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

/** The rescue record of an app's first window (main/rescue.ts). */
function rescueRecord(userData: string): { base?: string; firstSave?: string } {
  return JSON.parse(readFileSync(join(userData, '__rescue.json'), 'utf8')) as {
    base?: string;
    firstSave?: string;
  };
}

test('a rescue copy of a BurrTools file too long to compare: its record carries the question', async () => {
  test.setTimeout(90_000);
  const dir = tmp();
  const long = join(dir, 'long-name.xmpuzzle');
  writeFileSync(long, LONG_NAME);
  const original = readFileSync(long);
  const a = await launch();
  try {
    const { page } = a;
    await openFile(page, long);
    await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '1');
    await rescued(page);
    const record = rescueRecord(a.userData);
    expect(record.base).toBeUndefined();
    expect(record.firstSave).toBe('burrTools');
    await killForOffer(page);
    await page.locator('#rescueAsk [data-x="open"]').click();
    await expect(page.locator('#fname')).toHaveText('long-name.xmpuzzle●');
    expect((await docOf(page)).firstSave).toBe('burrTools');
    await menu(page, 'save');
    const note = page.locator('#burrSave');
    await expect(note).toBeVisible();
    await note.locator('[data-x="cancel"]').click();
    await expect(note).toHaveCount(0);
    expect(readFileSync(long).equals(original)).toBe(true);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a BurrTools file converted to another grid: its Save still says the file is rewritten', async () => {
  const dir = tmp();
  const burr = copyOf(dir, 'CubeInCage.xmpuzzle');
  const original = readFileSync(burr);
  const a = await launch();
  try {
    const { page } = a;
    const stage = page.locator('#stage');
    const note = page.locator('#burrSave');
    await openFile(page, burr);
    await expect(stage).toHaveAttribute('data-dirty', '1');
    const before = await stage.getAttribute('data-generation');
    await menu(page, 'convertGrid');
    await page.click('#convertGrid [data-x="go"]');
    await expect(stage).not.toHaveAttribute('data-generation', before ?? '');
    // the converted puzzle is this version's, its Save writes over the BurrTools file
    expect(await docOf(page)).toMatchObject({
      grid: 'rhombic',
      origin: 'current',
      path: burr,
      firstSave: 'burrTools',
    });
    await menu(page, 'save');
    await expect(note).toBeVisible();
    await note.locator('[data-x="cancel"]').click();
    await expect(note).toHaveCount(0);
    expect(readFileSync(burr).equals(original)).toBe(true);
    // Save writes it, the original kept first; a second Save does not ask
    await clearStatus(page);
    await menu(page, 'save');
    await note.locator('[data-x="save"]').click();
    await expect(page.locator('#stText')).toHaveText('Saved CubeInCage.xmpuzzle');
    expect(readFileSync(burr).equals(original)).toBe(false);
    expect(saveBackups(a.userData)[0]?.backups[0]?.bytes.equals(original)).toBe(true);
    expect((await docOf(page)).firstSave).toBeNull();
    await clearStatus(page);
    await menu(page, 'save');
    await expect(page.locator('#stText')).toHaveText('Saved CubeInCage.xmpuzzle');
    await expect(note).toHaveCount(0);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

// the audit's finding 3: File ▸ Save of a saved document, and a file the
// system opens right behind it (here a BurrTools file, whose save would ask
// and keep its original first). The save named the revision it saw: the
// engine refuses it once the open came first, and the file opened is never
// written over (no question, no backup, no unsaved mark lost). The larger
// the file opened, the longer its open, the wider the window.
for (const shapes of [20000, 2000, 200]) {
  test(`a Save, then a BurrTools file of ${String(shapes)} shapes opened at once: that file is not written`, async () => {
    const dir = tmp();
    const one = copyOf(dir, OLDER);
    const two = join(dir, 'big.xmpuzzle');
    writeFileSync(two, burrToolsOf(shapes));
    const original = readFileSync(two);
    const a = await launch();
    try {
      const { page } = a;
      const stage = page.locator('#stage');
      await openFile(page, one);
      await expect(page.locator('#stText')).toHaveText(OLDER_FIXED);
      await expect(stage).toHaveAttribute('data-dirty', '0');
      await clearStatus(page);
      // both in one turn of the main process, as a click and the system's open would come
      await a.app.evaluate(({ app, Menu }, path) => {
        (Menu.getApplicationMenu()?.getMenuItemById('save')?.click as () => void)();
        app.emit('open-file', { preventDefault: () => undefined }, path);
      }, two);
      await expect(stage).toHaveAttribute('data-path', two);
      // the save's answer and its words come after the open's: give them time
      await page.waitForTimeout(2500);
      expect(readFileSync(two).equals(original)).toBe(true);
      expect(saveBackups(a.userData).map((f) => f.path)).not.toContain(two);
      await expect(page.locator('#stText')).not.toHaveText('Saved big.xmpuzzle');
      await expect(page.locator('#burrSave')).toHaveCount(0);
      // the file opened is as it opens: a BurrTools file, unsaved, its question still to ask
      await expect(stage).toHaveAttribute('data-dirty', '1');
      expect((await docOf(page)).firstSave).toBe('burrTools');
    } finally {
      await a.close();
      rmSync(dir, { recursive: true, force: true });
    }
  });
}

// the audit's finding 4: the backups' folder cannot be written (a file in
// its place, as a full disk or a permission would). The BurrTools note's
// Save does not write over the original silently: "Save without a backup?"
// asks, saying why, Cancel its default; Cancel writes nothing, Save Anyway
// writes. Asked again at each save that cannot keep the original (a second
// file too), and each save says its backup was not kept.
test('the first save over a BurrTools file that cannot keep its original asks first, at each save', async () => {
  const dir = tmp();
  const burr = copyOf(dir, 'CubeInCage.xmpuzzle');
  const other = copyOf(dir, 'Bermuda.xmpuzzle');
  const bytes = new Map([burr, other].map((f) => [f, readFileSync(f)]));
  const a = await launch();
  try {
    const { page } = a;
    const stage = page.locator('#stage');
    const note = page.locator('#burrSave');
    const ask = page.locator('#noBackup');
    writeFileSync(join(a.userData, 'save-backups'), 'not a folder');
    const notKept =
      /No backup was kept of this save: ENOTDIR.*No backup was kept of the file as it was before: ENOTDIR/;

    await openFile(page, burr);
    await expect(stage).toHaveAttribute('data-dirty', '1');
    await menu(page, 'save');
    await note.locator('[data-x="save"]').click();
    // asked, with why; Cancel the default: nothing written
    await expect(ask).toContainText('Save without a backup?');
    await expect(ask).toContainText(
      '“CubeInCage.xmpuzzle” could not be backed up before it is saved over: ENOTDIR',
    );
    await expect(ask).toContainText(
      'Save Anyway writes over it with no copy of the original kept; Cancel leaves the file as it is.',
    );
    await expect(ask.locator('[data-x]')).toHaveText(['Cancel', 'Save Anyway']);
    await expect(ask.locator('[data-x="cancel"]')).toBeFocused();
    await ask.locator('[data-x="cancel"]').click();
    await expect(ask).toHaveCount(0);
    await expect(stage).toHaveAttribute('data-dirty', '1');
    expect(readFileSync(burr).equals(bytes.get(burr) ?? Buffer.alloc(0))).toBe(true);
    // the next Save asks again (the note was answered); Save Anyway writes, saying no backup was kept
    await clearStatus(page);
    await menu(page, 'save');
    await expect(note).toHaveCount(0);
    await ask.locator('[data-x="save"]').click();
    await expect(page.locator('#stText')).toHaveText(notKept);
    await expect(page.locator('#stText')).toContainText('Saved CubeInCage.xmpuzzle.');
    await expect(stage).toHaveAttribute('data-dirty', '0');
    expect(readFileSync(burr).equals(bytes.get(burr) ?? Buffer.alloc(0))).toBe(false);
    expect((await docOf(page)).firstSave).toBeNull();
    // a later save of it asks nothing, and says again that no backup was kept
    await engineCall(page, 'document.setNotes', { text: 'edited' });
    await expect(stage).toHaveAttribute('data-dirty', '1');
    await clearStatus(page);
    await menu(page, 'save');
    await expect(page.locator('#stText')).toHaveText(
      /^Saved CubeInCage\.xmpuzzle\. No backup was kept of this save: ENOTDIR/,
    );
    await expect(ask).toHaveCount(0);

    // a second BurrTools file: asked again, not once a session
    await openFile(page, other);
    await menu(page, 'save');
    await note.locator('[data-x="save"]').click();
    await expect(ask).toContainText('“Bermuda.xmpuzzle” could not be backed up');
    await clearStatus(page);
    await ask.locator('[data-x="save"]').click();
    await expect(page.locator('#stText')).toHaveText(notKept);
    expect(readFileSync(other).equals(bytes.get(other) ?? Buffer.alloc(0))).toBe(false);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});
