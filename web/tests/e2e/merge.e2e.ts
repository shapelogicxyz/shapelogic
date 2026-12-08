// SPDX-License-Identifier: GPL-3.0-or-later
//
// File ▸ Merge 2 Puzzle Files… (stage 7 of
// docs/PLAN_FINISHED/MERGE-PUZZLE-FILES-PLAN.md) on the fixtures of
// tests/data/merge: the cube pair (the list shows the shape renamed and
// the problem added, the summary line, a choice changing it, the detail
// with the shape's two pictures; Merge: both problems' solutions and the
// problem added; Undo takes it back, Redo again; Save As and reopen:
// merged; Cancel drops the other file) and the sliding pair (the boards'
// solutions and the game only the other file had: stage 8, the Play tab
// takes it, a save keeps it, and Undo takes it back from the tab and the
// file).

import { copyFileSync, mkdtempSync, readFileSync, rmSync } from 'node:fs';
import { gunzipSync } from 'node:zlib';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';

import { expect, test } from '@playwright/test';
import type { Page } from '@playwright/test';

import type { PlayState, Snapshot } from '../../src/engine/api.generated.ts';
import {
  answerDialogs,
  BUILT,
  docOf,
  ENGINE,
  engineCall,
  launch,
  menu,
  menuItem,
  openFixture,
} from './app.ts';
import { expectGame, STAGE } from './play.ts';

test.skip(ENGINE === null || !BUILT, 'needs the release engine and `npm run build`');

const MERGE = resolve(import.meta.dirname, '../../../tests/data/merge');

/** The pair copied into a folder of the test's own (the window takes the file it opens). */
function pair(dir: string, stem: string): { a: string; b: string } {
  const a = join(dir, `${stem}_a.xmpuzzle`);
  const b = join(dir, `${stem}_b.xmpuzzle`);
  copyFileSync(join(MERGE, `${stem}_a.xmpuzzle`), a);
  copyFileSync(join(MERGE, `${stem}_b.xmpuzzle`), b);
  return { a, b };
}

/** Each problem's name and saved solutions. */
function saved(doc: Snapshot): Record<string, number> {
  return Object.fromEntries(doc.problems.map((p) => [p.name, p.saved]));
}

/** Waits for the document to show these problems with these saved solutions. */
async function problemsAre(page: Page, want: Record<string, number>): Promise<void> {
  await expect.poll(async () => saved(await docOf(page))).toEqual(want);
}

/** File ▸ Merge 2 Puzzle Files… with the other file given to the open dialog; the dialog shown. */
async function openMerge(page: Page, other: string): Promise<void> {
  await answerDialogs(page, { open: other });
  await menu(page, 'mergePuzzle');
  await expect(page.locator('#mergeFiles .mg-tree')).toBeVisible();
}

/** A puzzle file's XML (gzip or plain). */
function fileText(path: string): string {
  const bytes = readFileSync(path);
  return (bytes[0] === 0x1f && bytes[1] === 0x8b ? gunzipSync(bytes) : bytes).toString('utf8');
}

/** The games a puzzle file holds: each <play>'s count of moves. */
function fileGames(path: string): string[] {
  return [...fileText(path).matchAll(/<play [^>]*moves="(\d+)"[^>]*>/g)].map((m) => m[1] ?? '');
}

/** Shows the Play tab (its question about the file's games may come up). */
async function showPlay(page: Page): Promise<void> {
  await page.click('.rbtn[data-tab=play]');
  await expect(page.locator('#stage')).toHaveAttribute('data-tab', 'play');
}

/** Plays another problem on the Play tab, by its name. */
async function playProblem(page: Page, name: string): Promise<void> {
  await page.locator('#plProbs .row', { hasText: name }).click();
  await expect(page.locator('#plProbs .row.sel')).toContainText(name);
  await expect(page.locator(STAGE)).toHaveAttribute('data-game', '1');
}

/** File ▸ Save, waited for: the puzzle shown saved. */
async function save(page: Page): Promise<void> {
  await menu(page, 'save');
  await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '0');
}

/** The row of an item whose subject is this (the first). */
function row(page: Page, subject: string) {
  return page.locator('#mergeFiles .mg-row', { hasText: subject }).first();
}

test('File ▸ Merge 2 Puzzle Files: the list, a choice, Merge, Undo, Save As', async () => {
  const dir = mkdtempSync(join(tmpdir(), 'sl-e2e-merge-'));
  const { a, b } = pair(dir, 'cube');
  const app = await launch();
  const page = app.page;
  try {
    await openFixture(page, a);
    expect((await menuItem(page, 'mergePuzzle'))?.enabled).toBe(true);
    await problemsAre(page, { 'Pelikan 1': 1, 'Pelikan 2': 0 });

    // Cancel: nothing merged, the other file dropped by the engine
    await openMerge(page, b);
    await page.click('#mergeFiles [data-x="cancel"]');
    await expect(page.locator('#mergeFiles')).toHaveCount(0);
    await expect
      .poll(() =>
        engineCall(page, 'merge.plan').then(
          () => 'made',
          (e: unknown) => String(e),
        ),
      )
      .toContain('invalid_state');
    expect((await docOf(page)).dirty).toBe(false);

    await openMerge(page, b);
    const dlg = page.locator('#mergeFiles');
    await expect(dlg.locator('h3')).toHaveText('Merge “cube_b.xmpuzzle” into “cube_a.xmpuzzle”');
    // the shape renamed, the problem added, the solutions only there; the summary
    const cage = row(page, 'Shape “Cage”');
    await expect(cage).toContainText('renamed: “Cage” here, “Box” there');
    await expect(cage.locator('select')).toHaveValue('keepA');
    const grouped = row(page, 'Problem “Pelikan grouped”');
    await expect(grouped.locator('input')).toBeChecked();
    await expect(dlg.locator('[data-f="summary"]')).toHaveText(
      'Adds 1 problem, 1 solution; leaves 1 difference as it is.',
    );
    // the shapes alike folded; neither file holds unrecognized data: no checkbox of it
    await expect(dlg.locator('.mg-row[data-kind="same"]')).toContainText('7 the same in both');
    await expect(dlg.locator('.mg-keep')).toHaveCount(0);

    // the detail: the engine's words and the shape's two pictures
    await cage.locator('.mg-t').click();
    await expect(dlg.locator('.mg-detail h4')).toHaveText('Shape “Cage”');
    await expect(dlg.locator('.mg-detail canvas[data-pic="a"]')).toBeVisible();
    await expect(dlg.locator('.mg-detail canvas[data-pic="b"]')).toBeVisible();

    // a filter shows only what the other file alone has
    await dlg.locator('[data-filter="onlyB"]').click();
    await expect(dlg.locator('.mg-row[data-kind="item"]:not(.ctx)')).toHaveCount(2);
    await expect(cage).toHaveCount(0);
    // Select none there: the problem left out, the summary says so
    await dlg.locator('[data-sel="none"]').click();
    await expect(grouped.locator('input')).not.toBeChecked();
    await expect(dlg.locator('[data-f="summary"]')).not.toContainText('1 problem');
    await dlg.locator('[data-sel="all"]').click();
    await expect(grouped.locator('input')).toBeChecked();
    await dlg.locator('[data-filter="all"]').click();

    // a choice changes the summary: the other file's shape kept beside this one's
    await cage.locator('select').selectOption('keepBoth');
    await expect(dlg.locator('[data-f="summary"]')).toContainText('1 shape');
    await cage.locator('select').selectOption('keepA');
    await expect(dlg.locator('[data-f="summary"]')).toHaveText(
      'Adds 1 problem, 1 solution; leaves 1 difference as it is.',
    );

    // the keys of the list: Space turns the row over, Enter merges
    await page.locator('#mergeFiles .mg-tree').focus();
    await grouped.locator('.mg-t').click();
    await page.keyboard.press('Space');
    await expect(grouped.locator('input')).not.toBeChecked();
    await page.keyboard.press('Space');
    await expect(grouped.locator('input')).toBeChecked();
    await expect(dlg.locator('[data-f="summary"]')).toHaveText(
      'Adds 1 problem, 1 solution; leaves 1 difference as it is.',
    );
    await page.keyboard.press('Enter');
    await expect(dlg).toHaveCount(0);

    // merged: both problems' solutions, the problem added, one undo step
    await problemsAre(page, { 'Pelikan 1': 1, 'Pelikan 2': 1, 'Pelikan grouped': 0 });
    await expect(page.locator('#stText')).toContainText('Merged “cube_b.xmpuzzle”');
    await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '1');
    await expect
      .poll(async () => (await menuItem(page, 'undo'))?.label)
      .toBe('Undo Merge “cube_b.xmpuzzle”');
    // the other file is dropped once the dialog closed
    await expect
      .poll(() =>
        engineCall(page, 'merge.plan').then(
          () => 'made',
          (e: unknown) => String(e),
        ),
      )
      .toContain('invalid_state');

    // the Solver lists the solutions of both problems
    for (const name of ['Pelikan 1', 'Pelikan 2']) {
      const p = (await docOf(page)).problems.find((x) => x.name === name);
      const rows = await engineCall<{ rows: unknown[] }>(page, 'solution.page', {
        problem: p?.id,
        offset: 0,
        limit: 10,
      });
      expect(rows.rows.length, name).toBe(1);
    }

    // Undo: as before; Redo: merged again
    await menu(page, 'undo');
    await problemsAre(page, { 'Pelikan 1': 1, 'Pelikan 2': 0 });
    await expect
      .poll(async () => (await menuItem(page, 'redo'))?.label)
      .toBe('Redo Merge “cube_b.xmpuzzle”');
    await menu(page, 'redo');
    await problemsAre(page, { 'Pelikan 1': 1, 'Pelikan 2': 1, 'Pelikan grouped': 0 });

    // Save As, then open the file again: merged
    const out = join(dir, 'merged.xmpuzzle');
    await answerDialogs(page, { save: out });
    await menu(page, 'saveAs');
    await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '0');
    await openFixture(page, a);
    await problemsAre(page, { 'Pelikan 1': 1, 'Pelikan 2': 0 });
    await openFixture(page, out);
    await problemsAre(page, { 'Pelikan 1': 1, 'Pelikan 2': 1, 'Pelikan grouped': 0 });

    // merged again: nothing left to take
    await openMerge(page, b);
    await expect(page.locator('#mergeFiles [data-f="summary"]')).not.toContainText('Adds');
    await expect(page.locator('#mergeFiles .mg-check:checked')).toHaveCount(0);
    await page.click('#mergeFiles [data-x="cancel"]');
  } finally {
    await app.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('File ▸ Merge 2 Puzzle Files: a sliding pair, its boards’ solutions and games', async () => {
  const dir = mkdtempSync(join(tmpdir(), 'sl-e2e-merge-'));
  const { a, b } = pair(dir, 'slide');
  const app = await launch();
  const page = app.page;
  try {
    await openFixture(page, a);
    await problemsAre(page, { 'Board 1': 1, 'Board 2': 0 });
    await openMerge(page, b);
    const dlg = page.locator('#mergeFiles');
    // the game only the other file has, to add; this puzzle's own shown, with nothing to choose
    const games = dlg.locator('.mg-row', { hasText: 'Game' });
    await expect(games).toHaveCount(2);
    await expect(games.nth(0)).toContainText('here 2 moves');
    await expect(games.nth(1)).toContainText('there 3 moves');
    await expect(games.nth(1).locator('input')).toBeChecked();
    await expect(dlg.locator('[data-f="summary"]')).toHaveText('Adds 1 solution, 1 game.');
    await dlg.locator('[data-x="go"]').click();
    await expect(dlg).toHaveCount(0);
    await problemsAre(page, { 'Board 1': 1, 'Board 2': 1 });
    // the engine holds both games
    const doc = await docOf(page);
    const play = await engineCall<{ play: PlayState[] }>(page, 'document.playStates');
    expect(play.play.map((g) => doc.problems.find((p) => p.id === g.problem)?.name)).toEqual([
      'Board 1',
      'Board 2',
    ]);
    // and the Play tab: the file's game and the one merged, asked about
    // together (neither played yet), each given back as it is shown
    await showPlay(page);
    const ask = page.locator('#playRestore');
    await expect(ask).toBeVisible();
    await expect(ask).toContainText('2 moves');
    await expect(ask).toContainText('3 moves');
    await page.click('#playRestore [data-x="restore"]');
    await expectGame(page, 2, 2, false);
    await playProblem(page, 'Board 2');
    await expectGame(page, 3, 3, false);

    // saved, opened again: both games offered by the Play tab's question
    await save(page);
    expect(fileGames(a)).toEqual(['2', '3']);
    await page.click('.rbtn[data-tab=puzzle]');
    await openFixture(page, b);
    await openFixture(page, a);
    await showPlay(page);
    await expect(ask).toBeVisible();
    await expect(ask).toContainText('2 moves');
    await expect(ask).toContainText('3 moves');
    await page.click('#playRestore [data-x="restore"]');
    await expectGame(page, 2, 2, false);
    await playProblem(page, 'Board 2');
    await expectGame(page, 3, 3, false);
  } finally {
    await app.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('File ▸ Merge 2 Puzzle Files: a game merged, then Undo and Redo: the Play tab and the file follow', async () => {
  const dir = mkdtempSync(join(tmpdir(), 'sl-e2e-merge-'));
  const { a, b } = pair(dir, 'slide');
  const app = await launch();
  const page = app.page;
  try {
    await openFixture(page, a);
    // the file's game restored and shown, Board 2 played from its Start
    await showPlay(page);
    await page.click('#playRestore [data-x="restore"]');
    await expectGame(page, 2, 2, false);
    await playProblem(page, 'Board 2');
    await expectGame(page, 0, 0, false);

    // merged from the Play tab: Board 2 takes the other file's game at once
    await openMerge(page, b);
    await page.locator('#mergeFiles [data-x="go"]').click();
    await expect(page.locator('#mergeFiles')).toHaveCount(0);
    await problemsAre(page, { 'Board 1': 1, 'Board 2': 1 });
    await expectGame(page, 3, 3, false);
    await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '1');
    await playProblem(page, 'Board 1');
    await expectGame(page, 2, 2, false);
    await playProblem(page, 'Board 2');
    await expectGame(page, 3, 3, false);

    // Undo (the document's, from another tab: Ctrl+Z on Play is the game's):
    // Board 2 back at its Start, and the save leaves the other file's game out
    await page.click('.rbtn[data-tab=puzzle]');
    await menu(page, 'undo');
    await problemsAre(page, { 'Board 1': 1, 'Board 2': 0 });
    await showPlay(page);
    await expectGame(page, 0, 0, false);
    await save(page);
    expect(fileGames(a)).toEqual(['2']);
    await playProblem(page, 'Board 1');
    await expectGame(page, 2, 2, false);

    // Redo: the game merged again, on the tab and in the next save
    await page.click('.rbtn[data-tab=puzzle]');
    await expect
      .poll(async () => (await menuItem(page, 'redo'))?.label)
      .toBe('Redo Merge “slide_b.xmpuzzle”');
    await menu(page, 'redo');
    await problemsAre(page, { 'Board 1': 1, 'Board 2': 1 });
    await showPlay(page);
    await expectGame(page, 2, 2, false);
    await playProblem(page, 'Board 2');
    await expectGame(page, 3, 3, false);
    await save(page);
    expect(fileGames(a)).toEqual(['2', '3']);
  } finally {
    await app.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('File ▸ Merge 2 Puzzle Files: each file’s unrecognized data, More info, kept in the file saved', async () => {
  const dir = mkdtempSync(join(tmpdir(), 'sl-e2e-merge-'));
  const { a, b } = pair(dir, 'unknown');
  const app = await launch();
  const page = app.page;
  try {
    await openFixture(page, a);
    await openMerge(page, b);
    const dlg = page.locator('#mergeFiles');
    // a checkbox for each file, this puzzle's checked, the other's not;
    // nothing of it in the list
    const boxA = dlg.locator('[data-keep="a"]');
    const boxB = dlg.locator('[data-keep="b"]');
    await expect(dlg.locator('.mg-keeprow').nth(0)).toContainText(
      'Keep unrecognized data from unknown_a.xmpuzzle',
    );
    await expect(dlg.locator('.mg-keeprow').nth(1)).toContainText(
      'Keep unrecognized data from unknown_b.xmpuzzle',
    );
    await expect(boxA).toBeChecked();
    await expect(boxB).not.toBeChecked();
    await expect(dlg.locator('.mg-row', { hasText: 'Other' })).toHaveCount(0);
    await expect(dlg.locator('[data-f="summary"]')).toHaveText(
      'Adds 1 problem, 1 solution; leaves 1 difference as it is.',
    );

    // More info: the other file's data as XML in its tags; Esc goes back
    await dlg.locator('[data-info="b"]').click();
    const info = page.locator('#mergeUnrecognized');
    await expect(info.locator('h3')).toHaveText('Unrecognized data in unknown_b.xmpuzzle');
    await expect(info).toContainText('such as BurrTools, or by a newer version of ShapeLogic');
    const code = info.locator('pre.mg-xml');
    await expect(code).toContainText('<printer model="Mk4"/>');
    await expect(code).toContainText('<problem name="Pelikan grouped"> <!-- P3 -->');
    expect(await code.evaluate((el) => el.children.length)).toBe(0);
    await page.keyboard.press('Escape');
    await expect(info).toHaveCount(0);
    await expect(dlg).toBeVisible();

    // the other file's kept: said by the summary, merged, saved, opened again
    await boxB.check();
    await expect(dlg.locator('[data-f="summary"]')).toHaveText(
      'Adds 1 problem, 1 solution; keeps the unrecognized data of unknown_b.xmpuzzle; leaves 1 difference as it is.',
    );
    await dlg.locator('[data-x="go"]').click();
    await expect(dlg).toHaveCount(0);
    await problemsAre(page, { 'Pelikan 1': 1, 'Pelikan 2': 1, 'Pelikan grouped': 0 });
    const out = join(dir, 'merged.xmpuzzle');
    await answerDialogs(page, { save: out });
    await menu(page, 'saveAs');
    await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '0');
    const text = fileText(out);
    for (const piece of [
      'madeWith="Tool 3"',
      '<printer model="Mk4"/>',
      '<laterTool version="3">',
      'finish="gloss"',
      '<hint text="corner first"/>',
      '<hint text="group 1 first"/>',
    ]) {
      expect(text.split(piece).length - 1, piece).toBe(1);
    }
    await openFixture(page, out);
    await problemsAre(page, { 'Pelikan 1': 1, 'Pelikan 2': 1, 'Pelikan grouped': 0 });
    const again = await engineCall<{ unrecognized: { a: { pieces: number } } }>(
      page,
      'merge.open',
      {
        path: b,
      },
    ).then(() => engineCall<{ unrecognized: { a: { pieces: number } } }>(page, 'merge.plan'));
    expect(again.unrecognized.a.pieces).toBe(8);
    await engineCall(page, 'merge.close');
  } finally {
    await app.close();
    rmSync(dir, { recursive: true, force: true });
  }
});
