// SPDX-License-Identifier: GPL-3.0-or-later
//
// Stage 6's files, recovery and persistence (FRONTEND-PLAN.md, its gate):
// File ▸ New on every grid; every fixture opened by File ▸ Open and saved
// as a copy by File ▸ Save As, with no document.changed on open and the
// copy's bytes the engine's own save of the fixture; a document edited,
// its engine killed, and the rescue copy offered and reopened with the
// edits (its file and its unsaved changes); a copy left by a session that
// died offered at the start; the window's close asking about unsaved
// changes (Cancel keeps the window, Save saves, Don't Save closes); the
// settings and layouts kept across a restart; a save while solving, which
// asks nothing and pauses no run; the paused solver state exported and imported;
// the notes, Convert Assemblies to Pieces, About, the help links, Open
// Recent, a file dropped without a path. The file dialogs are answered
// in the main process (answerDialogs), as a user would answer them. The
// audit of the stage added: the rescue copy kept until its offer is
// answered (another death, the window closed), a close while the engine
// cannot run, a quit and a close of the window's own, a close whose save
// does not end, a window destroyed while the menus are built, and a second
// start while the app runs. Stage 8: a file the window was not handed is
// refused before the engine sees it; a file given on the command line
// opens at the start. The question about unsaved changes lists them
// (CHANGES-SINCE-SAVE-PLAN.md, stage 8): what Don't Save loses first and
// its tooltip naming it, a run undone said so, an edit undone asking
// nothing, and an engine that does not answer leaving the question as it
// was, its list said not to be had. Closing with a stacking solve running
// (SLIDE-RESUME-PAUSE-PLAN step 5.5): the short form first, Cancel its
// default, then Close and the unsaved-changes question, the file opened
// again carrying the search on; with no solve running, the unsaved-changes
// question alone. Each save keeps a backup in the app's data folder
// (FILE-REPAIRS-AND-BACKUPS-PLAN stage E): the file as it was before the
// first save over it, then what the save wrote with what changed; the same
// bytes again none; Save As one of its own file.

import { spawn, spawnSync } from 'node:child_process';
import {
  copyFileSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  readFileSync,
  rmSync,
  writeFileSync,
} from 'node:fs';
import { createRequire } from 'node:module';
import { tmpdir } from 'node:os';
import { basename, join } from 'node:path';
import { gunzipSync } from 'node:zlib';

import AxeBuilder from '@axe-core/playwright';
import { expect, test } from '@playwright/test';
import type { Page } from '@playwright/test';

import type { Snapshot, UnsavedChanges } from '../../src/engine/api.generated.ts';
import { CLOSE_TAKEN_MS } from '../../src/main/renderer-watch.ts';
import { fileName, opensUnsaved, savedOnOpen, SWEEP } from '../helpers/fixtures.ts';
import {
  answerDialogs,
  APP_MAIN,
  appOf,
  BUILT,
  command,
  counted,
  docOf,
  ENGINE,
  engineCall,
  engines,
  FIXTURES,
  killForOffer,
  launch,
  menu,
  menuItem,
  newDocument,
  nextWindow,
  openFixture,
  openInEngine,
  ORIGINALS,
  readCallLog,
  rescued,
  saveBackups,
  settled,
  windowCount,
} from './app.ts';
import {
  dominoBox,
  panexSwap,
  runButton,
  runEnded,
  shownProblem,
  solverSettled,
  toSolver,
} from './solver.ts';

test.skip(ENGINE === null || !BUILT, 'needs the release engine and `npm run build`');

/** A directory of the test's own. */
function tmp(): string {
  return mkdtempSync(join(tmpdir(), 'sl-e2e-files-'));
}

/** The engine's own save of a puzzle file: a shapelogic_engine of the test's own opens it and saves it. */
function engineSave(file: string, out: string): void {
  const line = (id: number, method: string, params: unknown): string =>
    JSON.stringify({ jsonrpc: '2.0', id, method, params }) + '\n';
  const r = spawnSync(ENGINE ?? '', [], {
    input: line(1, 'document.open', { path: file }) + line(2, 'document.save', { path: out }),
    encoding: 'utf8',
  });
  const replies = r.stdout
    .split('\n')
    .filter((l) => l !== '')
    .map((l) => JSON.parse(l) as { id?: number; error?: unknown });
  expect(replies.filter((x) => x.error !== undefined)).toEqual([]);
}

/** Starts collecting the document.changed events the page's bridge receives. */
async function watchChanges(page: Page): Promise<void> {
  await page.evaluate(() => {
    const w = window as unknown as { changes: unknown[]; offChanges?: () => void };
    w.offChanges?.();
    w.changes = [];
    w.offChanges = window.sl.onMessage((m) => {
      if (m.kind === 'event' && m.event === 'document.changed') {
        w.changes.push(m.params);
      }
    });
  });
}

async function changes(page: Page): Promise<unknown[]> {
  return page.evaluate(() => (window as unknown as { changes: unknown[] }).changes);
}

/** Closes this page's window as its close button does. */
async function closeTheWindow(page: Page): Promise<void> {
  const win = await appOf(page).browserWindow(page);
  await win.evaluate((w: Electron.BrowserWindow) => {
    w.close();
  });
}

/** Opens a puzzle file by File ▸ Open, changes its notes, and waits for the rescue copy. */
async function editFile(page: Page, file: string, notes: string): Promise<void> {
  await answerDialogs(page, { open: file });
  await menu(page, 'open');
  await expect(page.locator('#fname')).toHaveText(basename(file));
  await settled(page);
  await engineCall(page, 'document.setNotes', { text: notes });
  await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '1');
  await settled(page);
  await rescued(page);
}

/** The names New lists the grids by (the original's grid selector). */
const NEW_NAMES: Record<string, string> = {
  bricks: 'Brick',
  sliding: 'Sliding',
  stacking: 'Stacking',
  prisms: 'Triangular Prism',
  spheres: 'Spheres',
  rhombic: 'Rhombic',
  tetraOcta: 'Tetrahedra-Octahedra',
  hexagonal: 'Hexagonal Prism',
  cairo: 'Cairo Prism',
};

test('File ▸ New on every grid: the grid chosen once, an empty clean puzzle, shown on Shapes', async () => {
  const a = await launch();
  try {
    const { page } = a;
    const info = await engineCall<{ grids: { grid: string; label: string; supported: boolean }[] }>(
      page,
      'engine.info',
    );
    // every grid this version solves, sliding and stacking second and third (the original's order)
    const grids = info.grids.filter((g) => g.supported);
    expect(grids.length).toBe(9);
    // Cancel keeps the puzzle
    await openFixture(page, 'Bermuda.xmpuzzle');
    await page.keyboard.press('Control+3');
    await expect(page.locator('#stage')).toHaveAttribute('data-tab', 'solver');
    await menu(page, 'new');
    expect(
      await page
        .locator('#newPuzzle [data-grid]')
        .evaluateAll((els) => els.map((e) => (e as HTMLElement).dataset.grid)),
    ).toEqual([
      'bricks',
      'sliding',
      'stacking',
      'tilted',
      'prisms',
      'spheres',
      'rhombic',
      'tetraOcta',
      'hexagonal',
      'cairo',
    ]);
    for (const g of grids) {
      await expect(page.locator(`#newPuzzle [data-grid="${g.grid}"]`)).toHaveText(
        NEW_NAMES[g.grid] ?? '',
      );
    }
    // the first grid is selected, with its description and picture; OK and Cancel, nothing else
    await expect(page.locator('#newPuzzle [data-grid="bricks"]')).toHaveAttribute(
      'aria-selected',
      'true',
    );
    await expect(page.locator('#newInfo')).toContainText('Pieces are made of cubes.');
    await expect(page.locator('#newInfo img')).toBeVisible();
    await page.click('#newPuzzle [data-grid="spheres"]');
    await expect(page.locator('#newInfo')).toContainText('Pieces are made of balls.');
    await expect(page.locator('#newInfo')).toContainText('Warning:');
    expect(await page.locator('#newPuzzle .bt button').allTextContents()).toEqual(['Cancel', 'OK']);
    await page.keyboard.press('Escape');
    await expect(page.locator('#newPuzzle')).toHaveCount(0);
    expect((await docOf(page)).grid).toBe('prisms');
    // Cancel keeps the workspace too
    await expect(page.locator('#stage')).toHaveAttribute('data-tab', 'solver');
    for (const [i, g] of grids.entries()) {
      // a new puzzle starts on Shapes, whichever workspace was shown
      await page.keyboard.press(i % 2 === 0 ? 'Control+2' : 'Control+3');
      await expect(page.locator('#stage')).not.toHaveAttribute('data-tab', 'entities');
      const gen = await page.getAttribute('#stage', 'data-generation');
      await page.keyboard.press('Control+n');
      const name = (await page.textContent(`#newPuzzle [data-grid="${g.grid}"]`)) ?? '';
      await page.click(`#newPuzzle [data-grid="${g.grid}"]`);
      await page.click('#newPuzzle [data-x="ok"]');
      await expect(page.locator('#stage')).not.toHaveAttribute('data-generation', gen ?? '');
      await expect(page.locator('#stage')).toHaveAttribute('data-tab', 'entities');
      const snap = await docOf(page);
      expect(snap.grid).toBe(g.grid);
      expect(snap.shapes).toEqual([]);
      expect(snap.dirty).toBe(false);
      expect(snap.path).toBeNull();
      await expect(page.locator('#fname')).toHaveText('Untitled');
      // the type's name as File ▸ New lists it
      await expect(page.locator('#vtChip')).toHaveText(`Type: ${name}`);
      expect(name).not.toBe('');
    }
  } finally {
    await a.close();
  }
});

test('a fixture of each grid opened and saved as a copy: no change on open, the engine’s bytes', async () => {
  test.setTimeout(240_000);
  const dir = tmp();
  const log = join(dir, 'calls.log');
  const a = await launch({ callLog: log });
  try {
    const { page } = a;
    // one fixture of each grid (the C++ tests save every file as the original does): copies of
    // the files themselves, not of the run's saved copies, so a BurrTools file is opened as one;
    // copies, since an older file with cleanups alone is written as it opens (stage F)
    const files = SWEEP.map((x) => fileName(x.file));
    for (const { file } of SWEEP) {
      const f = fileName(file);
      const fixture = join(dir, f);
      copyFileSync(join(ORIGINALS, file), fixture);
      await watchChanges(page);
      await answerDialogs(page, { open: fixture });
      const gen = await page.getAttribute('#stage', 'data-generation');
      await menu(page, 'open');
      await expect(page.locator('#stage')).not.toHaveAttribute('data-generation', gen ?? '');
      // (the unsaved mark follows the name of a file that opens unsaved)
      await expect(page.locator('#fname')).toHaveText(
        new RegExp(`^${f.replace(/[.*+?^${}()|[\]\\]/g, '\\$&')}●?$`),
      );
      await settled(page);
      // an older file with cleanups alone (the new grids' files, from before their mark) is
      // written as it opens: the flash says so once it is
      const first = await docOf(page);
      if (savedOnOpen(first)) {
        await expect(page.locator('#stText'), f).toContainText(`Fixed and saved ${f}: `);
      }
      // the workspace shown has read what it shows; nothing was changed by opening (the
      // cleanup save's own change says nothing of the puzzle changed)
      await page.waitForTimeout(300);
      expect(await changes(page), f).toEqual(
        savedOnOpen(first) ? [expect.objectContaining({ what: [], shapes: [], problems: [] })] : [],
      );
      const opened = await docOf(page);
      expect(opened.repairs, f).toEqual(first.repairs);
      // (a BurrTools file is unsaved from the open on, with no edit and no undo step)
      expect(opened.dirty, f).toBe(opensUnsaved(opened));
      expect(opened.canUndo, f).toBe(false);
      expect(opened.path).toBe(fixture);
      await expect(page.locator('#stage')).toHaveAttribute(
        'data-dirty',
        opensUnsaved(opened) ? '1' : '0',
      );
      // and the list of changes says why, by entries of the file's own
      const listed = await engineCall<UnsavedChanges>(page, 'document.changes');
      expect(
        listed.entries.map((e) => e.kind),
        f,
      ).toEqual(opensUnsaved(opened) ? expect.arrayContaining(['opened']) : []);
      if (opened.origin === 'burrTools') {
        expect(listed.entries.map((e) => `${e.subject}: ${e.text}`)).toContain(
          'File: From BurrTools (or ShapeLogic before 2.1): Save rewrites the file in ShapeLogic’s format',
        );
      }

      // Save As: the copy, then the document is the copy's, clean
      const copy = join(dir, `copy-${f}`);
      await answerDialogs(page, { save: copy });
      await page.keyboard.press('Control+Shift+s');
      await expect(page.locator('#fname')).toHaveText(`copy-${f}`);
      await expect(page.locator('#stage')).toHaveAttribute('data-path', copy);
      await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '0');
      const own = join(dir, `own-${f}`);
      engineSave(join(ORIGINALS, file), own);
      expect(readFileSync(copy).equals(readFileSync(own)), f).toBe(true);
      expect(existsSync(`${copy}.tmp`)).toBe(false);
    }
    // the last copy is first in Open Recent
    const recent = await menuItem(page, 'recent.0');
    expect(recent?.label).toContain(`copy-${files.at(-1) ?? ''}`);
    // a name without the extension gets it
    await answerDialogs(page, { save: join(dir, 'plain') });
    await menu(page, 'saveAs');
    await expect(page.locator('#fname')).toHaveText('plain.xmpuzzle');
    expect(existsSync(join(dir, 'plain.xmpuzzle'))).toBe(true);
    // a canceled dialog changes nothing
    await answerDialogs(page, { save: null, open: null });
    await menu(page, 'saveAs');
    await menu(page, 'open');
    await expect(page.locator('#fname')).toHaveText('plain.xmpuzzle');
    const refused = readCallLog(log).filter(counted);
    expect(refused).toEqual([]);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('an engine killed after edits: restarted, the rescue copy offered and reopened', async () => {
  const dir = tmp();
  const file = join(dir, 'Bermuda.xmpuzzle');
  copyFileSync(join(FIXTURES, 'Bermuda.xmpuzzle'), file);
  const log = join(dir, 'calls.log');
  const a = await launch({ callLog: log });
  try {
    const { app, page } = a;
    await answerDialogs(page, { open: file });
    await menu(page, 'open');
    await expect(page.locator('#fname')).toHaveText('Bermuda.xmpuzzle');
    await settled(page);
    const before = await docOf(page);
    // a game played by hand on the first problem (as the Play tab sends it;
    // the edits below write the copy that holds it)
    const problem = before.problems[0]?.id ?? '';
    await engineCall(page, 'document.setPlayState', {
      problem,
      revision: before.revision,
      game: { text: 'a game of three moves', moves: 3, at: 2 },
    });
    // edits: a shape duplicated by its key, the notes by their dialog
    await page.click('#shapeList .row >> nth=0');
    await page.keyboard.press('Control+d');
    await expect(page.locator('#shapeList .row')).toHaveCount(before.shapes.length + 1);
    await menu(page, 'notes');
    await page.locator('#notes textarea').fill('rescued notes');
    await page.click('#notes [data-x="save"]');
    await expect(page.locator('#notes')).toHaveCount(0);
    await settled(page);
    await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '1');
    await rescued(page);
    const edited = await docOf(page);
    expect(existsSync(join(a.userData, '__rescue.xmpuzzle'))).toBe(true);
    // the list of changes since the file was opened, the game's line among
    // it; the rescue record carries what it is compared with (stage 7)
    const listed = await engineCall<UnsavedChanges>(page, 'document.changes', {});
    expect(listed.origin).toBe('opened');
    expect(listed.entries.find((e) => e.kind === 'game')?.moves).toBe(3);
    expect(listed.entries.map((e) => e.kind)).toContain('notes');
    const record = JSON.parse(readFileSync(join(a.userData, '__rescue.json'), 'utf8')) as {
      base?: unknown;
    };
    expect(typeof record.base).toBe('string');
    // gzip-compressed (cleanup item 4.5): a large document's plain XML, in
    // base64, was too long a line for the engine to open again
    expect([...readFileSync(join(a.userData, '__rescue.xmpuzzle')).subarray(0, 2)]).toEqual([
      0x1f, 0x8b,
    ]);

    const main = app.process().pid ?? 0;
    const [pid] = engines(main);
    process.kill(pid ?? 0, 'SIGKILL');
    const ask = page.locator('#rescueAsk');
    await expect(ask).toBeVisible({ timeout: 15_000 });
    await expect(ask).toContainText('The engine stopped');
    await expect(ask).toContainText('Bermuda.xmpuzzle');
    // a question that must be answered: Esc does not take it away
    await page.keyboard.press('Escape');
    await expect(ask).toBeVisible();
    await ask.locator('[data-x="open"]').click();
    // its name, and the mark of unsaved changes
    await expect(page.locator('#fname')).toHaveText('Bermuda.xmpuzzle●');
    await expect(page.locator('#shapeList .row')).toHaveCount(before.shapes.length + 1);
    const back = await docOf(page);
    expect(back.path).toBe(file);
    expect(back.dirty).toBe(true);
    expect(back.notes).toBe('rescued notes');
    expect(back.shapes.map((s) => s.name)).toEqual(edited.shapes.map((s) => s.name));
    // the same list as before the death, from the file as it was opened
    // (ids by place: the reopened document's are its own)
    const relisted = await engineCall<UnsavedChanges>(page, 'document.changes', {});
    expect(relisted.origin).toBe('rescued');
    const words = (u: UnsavedChanges): unknown[] =>
      u.entries.map((e) => [e.kind, e.severity, e.subject, e.text, e.edits, e.moves]);
    expect(words(relisted)).toEqual(words(listed));
    expect(relisted.entries.find((e) => e.kind === 'game')?.moves).toBe(3);
    await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '1');
    // the document never crossed IPC (cleanup item 10.11): the engine wrote
    // the copy (the main process's call) and opened it by its path
    const calls = readCallLog(log).map((c) => c.method);
    expect(calls).not.toContain('document.saveBytes');
    expect(calls).not.toContain('document.openBytes');
    expect(calls).toContain('document.open');

    // Save writes the puzzle's own file; clean, the copy goes
    await page.keyboard.press('Control+s');
    await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '0');
    await expect.poll(() => existsSync(join(a.userData, '__rescue.xmpuzzle'))).toBe(false);
    const saved = join(dir, 'check.xmpuzzle');
    engineSave(file, saved);
    const reread = spawnSync(ENGINE ?? '', [], {
      input:
        JSON.stringify({ jsonrpc: '2.0', id: 1, method: 'document.open', params: { path: file } }) +
        '\n',
      encoding: 'utf8',
    });
    const snap = (JSON.parse(reread.stdout.split('\n')[0] ?? '{}') as { result: Snapshot }).result;
    expect(snap.notes).toBe('rescued notes');
    expect(snap.shapes.length).toBe(before.shapes.length + 1);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a rescue copy left by a session that died is offered at the start', async () => {
  const dir = tmp();
  const userData = join(dir, 'data');
  mkdirSync(userData);
  // the session before: its copy written, then it died without closing
  const file = join(dir, 'CubeInCage.xmpuzzle');
  copyFileSync(join(FIXTURES, 'CubeInCage.xmpuzzle'), file);
  const first = await test.step('the session that dies', () => launch({ userData }));
  try {
    await answerDialogs(first.page, { open: file });
    await menu(first.page, 'open');
    await expect(first.page.locator('#fname')).toHaveText('CubeInCage.xmpuzzle');
    await settled(first.page);
    await engineCall(first.page, 'document.setNotes', { text: 'from the session that died' });
    await expect(first.page.locator('#stage')).toHaveAttribute('data-dirty', '1');
    await rescued(first.page);
  } finally {
    // the app dies: no close, no question
    process.kill(first.app.process().pid ?? 0, 'SIGKILL');
  }
  const a = await test.step('the next start', () => launch({ userData }));
  try {
    const { page } = a;
    const ask = page.locator('#rescueAsk');
    await expect(ask).toBeVisible();
    await expect(ask).toContainText('did not close properly');
    await expect(ask).toContainText('CubeInCage.xmpuzzle');
    // View Logs: the Log File Manager over the question, which stays to be answered
    await expect(ask).toContainText('The log files can help to understand the problem further');
    await ask.locator('[data-x="viewLogs"]').click();
    const logs = page.locator('#logFiles');
    await expect(logs).toBeVisible();
    await logs.locator('[data-x="close"]').click();
    await expect(logs).toHaveCount(0);
    await expect(ask).toBeVisible();
    await ask.locator('[data-x="open"]').click();
    await expect(page.locator('#fname')).toHaveText('CubeInCage.xmpuzzle●');
    const snap = await docOf(page);
    expect(snap.notes).toBe('from the session that died');
    expect(snap.path).toBe(file);
    expect(snap.dirty).toBe(true);
  } finally {
    await a.close();
  }
  // Discard removes it
  const b = await test.step('the start after it', () => launch({ userData }));
  try {
    await expect(b.page.locator('#rescueAsk')).toBeVisible();
    await b.page.locator('#rescueAsk [data-x="drop"]').click();
    await expect.poll(() => existsSync(join(userData, '__rescue.xmpuzzle'))).toBe(false);
  } finally {
    await b.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('the window’s close asks about unsaved changes: Cancel keeps it, Save saves, Don’t Save closes', async () => {
  const dir = tmp();
  const file = join(dir, 'Bermuda.xmpuzzle');
  copyFileSync(join(FIXTURES, 'Bermuda.xmpuzzle'), file);
  const a = await launch();
  const { app, page } = a;
  const windows = (): Promise<number> =>
    app.evaluate(({ BrowserWindow }) => BrowserWindow.getAllWindows().length);
  const closeWindow = (): Promise<void> =>
    app.evaluate(({ BrowserWindow }) => {
      BrowserWindow.getAllWindows()[0]?.close();
    });
  try {
    await answerDialogs(page, { open: file });
    await menu(page, 'open');
    await expect(page.locator('#fname')).toHaveText('Bermuda.xmpuzzle');
    await settled(page);
    await engineCall(page, 'document.setNotes', { text: 'not saved yet' });
    await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '1');

    // the native question is for a window that does not answer: counted, never wanted here
    await app.evaluate(({ dialog }) => {
      const g = globalThis as unknown as { boxes: number };
      g.boxes = 0;
      dialog.showMessageBox = () => {
        g.boxes++;
        return Promise.resolve({ response: 0, checkboxChecked: false });
      };
    });
    const boxes = (): Promise<number> =>
      app.evaluate(() => (globalThis as unknown as { boxes: number }).boxes);
    // Cancel keeps the window and the changes; no solve runs, so the
    // unsaved-changes question is the only one
    await closeWindow();
    const ask = page.locator('#closeAsk');
    await expect(ask).toBeVisible();
    await expect(page.locator('#moveEndClose')).toHaveCount(0);
    await expect(ask).toContainText('Bermuda.xmpuzzle');
    await expect(ask.locator('.chg li')).toHaveText(['Notes: changed']);
    await ask.locator('[data-x="cancel"]').click();
    await expect(ask).toHaveCount(0);
    // longer than the main process waits for a close to be taken
    await page.waitForTimeout(CLOSE_TAKEN_MS + 500);
    expect(await windows()).toBe(1);
    expect(await boxes()).toBe(0);
    await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '1');
    // Esc is Cancel too; and Ctrl+W asks the same
    await page.keyboard.press('Control+w');
    await expect(ask).toBeVisible();
    await page.keyboard.press('Escape');
    await expect(ask).toHaveCount(0);
    expect(await windows()).toBe(1);

    // Save: the file written, then the window closes
    await rescued(page);
    await closeWindow();
    await ask.locator('[data-x="save"]').click();
    await expect.poll(windows).toBe(0);
    const out = spawnSync(ENGINE ?? '', [], {
      input:
        JSON.stringify({ jsonrpc: '2.0', id: 1, method: 'document.open', params: { path: file } }) +
        '\n',
      encoding: 'utf8',
    });
    expect(out.stdout).toContain('not saved yet');
    // a window closed with its changes saved leaves no rescue copy
    expect(existsSync(join(a.userData, '__rescue.xmpuzzle'))).toBe(false);
  } finally {
    await a.close();
  }

  // Don't Save closes without saving; a clean document closes without a question
  const b = await launch();
  try {
    await answerDialogs(b.page, { open: file });
    await menu(b.page, 'open');
    await expect(b.page.locator('#fname')).toHaveText('Bermuda.xmpuzzle');
    await settled(b.page);
    await engineCall(b.page, 'document.setNotes', { text: 'given up' });
    await expect(b.page.locator('#stage')).toHaveAttribute('data-dirty', '1');
    await rescued(b.page);
    await b.app.evaluate(({ BrowserWindow }) => {
      BrowserWindow.getAllWindows()[0]?.close();
    });
    await b.page.locator('#closeAsk [data-x="drop"]').click();
    await expect
      .poll(() => b.app.evaluate(({ BrowserWindow }) => BrowserWindow.getAllWindows().length))
      .toBe(0);
    expect(readFileSync(file).includes(Buffer.from('given up'))).toBe(false);
    expect(existsSync(join(b.userData, '__rescue.xmpuzzle'))).toBe(false);
  } finally {
    await b.close();
  }
  const c = await launch();
  try {
    await openFixture(c.page, 'Bermuda.xmpuzzle');
    await c.app.evaluate(({ BrowserWindow }) => {
      BrowserWindow.getAllWindows()[0]?.close();
    });
    await expect
      .poll(() => c.app.evaluate(({ BrowserWindow }) => BrowserWindow.getAllWindows().length))
      .toBe(0);
  } finally {
    await c.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('each save keeps a backup: the file as it was, then what the save wrote and what changed; the same bytes again none; Save As its own', async () => {
  const dir = tmp();
  const file = join(dir, 'Bermuda.xmpuzzle');
  copyFileSync(join(FIXTURES, 'Bermuda.xmpuzzle'), file);
  const original = readFileSync(file);
  const a = await launch();
  const { page } = a;
  /** File ▸ Save or Save As, waited for until its flash says it saved (its backups are kept by then). */
  const save = async (item: 'save' | 'saveAs', name: string): Promise<void> => {
    await page.evaluate(() => {
      const st = document.getElementById('stText');
      if (st !== null) {
        st.textContent = '';
      }
    });
    await menu(page, item);
    await expect(page.locator('#stText')).toHaveText(`Saved ${name}`);
  };
  try {
    await answerDialogs(page, { open: file });
    await menu(page, 'open');
    await expect(page.locator('#fname')).toHaveText('Bermuda.xmpuzzle');
    await settled(page);
    await engineCall(page, 'document.setNotes', { text: 'kept in a backup' });
    await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '1');
    await save('save', 'Bermuda.xmpuzzle');
    await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '0');
    // the file was never backed up: as it was, then as the save wrote it
    const [kept] = saveBackups(a.userData);
    expect(kept?.path).toBe(file);
    expect(kept?.backups.map((b) => b.record.reason)).toEqual(['before', 'save']);
    expect(kept?.backups[0]?.bytes.equals(original)).toBe(true);
    expect(kept?.backups[0]?.record.entries).toBeNull();
    const saved = kept?.backups[1];
    expect(saved?.bytes.equals(readFileSync(file))).toBe(true);
    expect(saved?.record.entries?.map((e) => `${e.subject}: ${e.text}`)).toEqual([
      'Notes: changed',
    ]);
    expect(saved?.record.version).toBe(await page.evaluate(() => window.slApp.version));
    // nothing changed since: the same bytes, no backup
    await save('save', 'Bermuda.xmpuzzle');
    expect(saveBackups(a.userData)[0]?.backups).toHaveLength(2);
    // Save As: a backup of the new file, in a folder of its own
    const copy = join(dir, 'copy.xmpuzzle');
    await answerDialogs(page, { save: copy });
    await save('saveAs', 'copy.xmpuzzle');
    const all = saveBackups(a.userData);
    expect(all.map((f) => f.path).sort()).toEqual([file, copy].sort());
    const ofCopy = all.find((f) => f.path === copy)?.backups;
    expect(ofCopy?.map((b) => b.record.reason)).toEqual(['saveAs']);
    expect(ofCopy?.[0]?.bytes.equals(readFileSync(copy))).toBe(true);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('closing the window during a stacking solve asks the short form, Cancel its default; Close, then Save; the file opened again carries the search on', async () => {
  test.setTimeout(240_000);
  const dir = tmp();
  const file = join(dir, 'swap7.xmpuzzle');
  writeFileSync(file, panexSwap(7));
  const log = join(dir, 'calls.log');
  const a = await launch({ callLog: log, autosave: 3600 });
  try {
    const { app, page } = a;
    // one thread: the search runs for a minute or more
    await engineCall(page, 'settings.set', { threads: 1 });
    await answerDialogs(page, { open: file });
    await menu(page, 'open');
    await expect(page.locator('#fname')).toHaveText('swap7.xmpuzzle');
    await settled(page);
    await toSolver(page);
    await runButton(page, 'start');
    const active = 'Search active with the Panex Solver';
    await expect(page.locator('#slvActivity')).toHaveText(active, { timeout: 20_000 });
    await expect(page.locator('#slvDetails')).toContainText(/^Scanned .+ states\. Search depth: /, {
      timeout: 20_000,
    });
    // a second window, where the file is opened again once the first has closed
    const b = await nextWindow(app, () => menu(page, 'newWindow'));

    // the short form, Cancel its default (Esc): nothing else asked, the search goes on
    await closeTheWindow(page);
    const q = page.locator('#moveEndClose');
    await expect(q.locator('h3')).toHaveText('A Solve Is Running');
    await expect(q).toContainText(
      'Closing pauses it; its search is kept in the cache folder, and Continue carries it on from there when the file is opened again, while the folder is there.',
    );
    await expect(q.locator('[data-x]')).toHaveText(['Close', 'Cancel']);
    await expect(q.locator('[data-x="cancel"]')).toBeFocused();
    await page.keyboard.press('Escape');
    await expect(q).toHaveCount(0);
    await expect(page.locator('#closeAsk')).toHaveCount(0);
    await expect(page.locator('#slvActivity')).toHaveText(active);
    expect(await windowCount(app)).toBe(2);

    // Close, then Save: the window closes, the file holding the solve paused
    await closeTheWindow(page);
    await q.locator('[data-x="now"]').click();
    await page.locator('#closeAsk [data-x="save"]').click();
    await expect.poll(() => windowCount(app), { timeout: 30_000 }).toBe(1);
    // a stacking run that stops short is saved as solved with no solution
    // (its search is in the Panex folder, not the file), as deep as it went
    const held = openInEngine(file).problems[0];
    expect(held?.solutions ?? 0).toBe(0);
    expect(held?.searchDepth ?? 0).toBeGreaterThan(0);

    // opened again in the second window: Continue carries the saved search
    // on from its folder, as deep as the file says or deeper
    await answerDialogs(b, { open: file });
    await b.keyboard.press('Control+o');
    await expect(b.locator('#stage')).toHaveAttribute('data-path', file);
    await toSolver(b);
    await expect(b.locator('#slvActivity')).toHaveText('Search paused and saved');
    await runButton(b, 'continue');
    await expect(b.locator('#slvActivity')).toHaveText(active, { timeout: 20_000 });
    const problem = await shownProblem(b);
    await expect
      .poll(
        async () =>
          (
            await engineCall<{ progress: { searchDepth: number } }>(b, 'solve.status', {
              problem,
            })
          ).progress.searchDepth,
        { timeout: 20_000 },
      )
      .toBeGreaterThanOrEqual(Math.max(1, held?.searchDepth ?? 0));
    expect(readCallLog(log).filter(counted)).toEqual([]);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('the question lists what changed, the lost first; undone: no question, or it says so', async () => {
  const dir = tmp();
  const file = join(dir, 'dominoes.xmpuzzle');
  const other = join(dir, 'Bermuda.xmpuzzle');
  copyFileSync(join(FIXTURES, 'Bermuda.xmpuzzle'), other);
  const a = await launch();
  try {
    const { page } = a;
    const stage = page.locator('#stage');
    const ask = page.locator('#discard');
    const list = ask.locator('.chg');
    const drop = ask.locator('[data-x="drop"]');
    const newDialog = page.locator('#newPuzzle');
    await newDocument(page, 'bricks');
    const { problem, domino } = await dominoBox(page, 2, 2, 2);
    await answerDialogs(page, { save: file, open: other });
    await menu(page, 'saveAs');
    await expect(stage).toHaveAttribute('data-path', file);
    await expect(stage).toHaveAttribute('data-dirty', '0');
    const solved = async (): Promise<void> => {
      await engineCall(page, 'solve.start', { problem });
      await expect
        .poll(async () => (await docOf(page)).problems.find((p) => p.id === problem)?.state)
        .toBe('solved');
      await settled(page);
    };

    // an edit undone back to the saved state: clean, so no question
    await engineCall(page, 'shape.rename', { shape: domino, name: 'Domino' });
    await expect(stage).toHaveAttribute('data-dirty', '1');
    await engineCall(page, 'edit.undo');
    await expect(stage).toHaveAttribute('data-dirty', '0');
    await menu(page, 'new');
    await expect(newDialog).toBeVisible();
    await expect(ask).toHaveCount(0);
    await page.keyboard.press('Escape');
    await expect(newDialog).toHaveCount(0);

    // a run undone: still unsaved, and the question says the changes were undone
    await solved();
    await engineCall(page, 'edit.undo');
    await expect.poll(async () => (await docOf(page)).problems[0]?.state).toBe('unsolved');
    await expect(stage).toHaveAttribute('data-dirty', '1');
    await menu(page, 'new');
    await expect(ask).toBeVisible();
    await expect(list).toHaveText('The changes were undone: the puzzle is as it was saved.');
    await expect(drop).toHaveAttribute('title', 'Throw the unsaved changes away');
    // Cancel keeps the puzzle
    await ask.locator('[data-x="cancel"]').click();
    await expect(ask).toHaveCount(0);
    await expect(newDialog).toHaveCount(0);
    await expect(stage).toHaveAttribute('data-path', file);
    await expect(stage).toHaveAttribute('data-dirty', '1');

    // a shape edited and solutions found, then Open: the question lists
    // both, what Don't Save loses first, and its tooltip names the solutions
    await engineCall(page, 'shape.rename', { shape: domino, name: 'Domino' });
    await solved();
    await menu(page, 'open');
    await expect(ask).toBeVisible();
    await expect(ask).toContainText('The puzzle “dominoes.xmpuzzle” has unsaved changes.');
    const region = page.getByRole('region', { name: 'What changed' });
    await expect(region.locator('h4')).toHaveText(['Lost if you don’t save (2)', 'Changes (1)']);
    await expect(region.locator('li')).toHaveText([
      'Problem P1: 2 solutions found',
      // the run's time only when it took a millisecond or more
      /^Problem P1: solve finished( \(under a second\))?$/,
      'Shape “Domino”: name changed (1 edit)',
    ]);
    await expect(list.locator('.chg-lost li')).toHaveCount(2);
    await expect(drop).toHaveAttribute(
      'title',
      'Throw the unsaved changes away, with 2 solutions found and the rest listed under “Lost if you don’t save”',
    );
    // axe-core finds nothing wrong in the question, its buttons too, in
    // either theme (the shared buttons' fills under white text, Don't Save's
    // red and Save's blue, are the same in both: the dark theme's lighter
    // accent and danger left them below 4.5:1, in every dialog)
    for (const theme of ['light', 'dark'] as const) {
      await page.evaluate((t) => {
        document.documentElement.dataset.theme = t;
      }, theme);
      await expect(ask.locator('.btn.danger')).toBeVisible();
      await expect(ask.locator('.btn.pri')).toBeVisible();
      // (legacy mode: axe runs in the page; its other mode opens a page, which Electron refuses)
      const axe = await new AxeBuilder({ page })
        .setLegacyMode(true)
        .include('#discard .cfm')
        .analyze();
      expect(axe.violations.map((v) => `${theme}: ${v.id}: ${v.help}`)).toEqual([]);
    }
    await page.evaluate(() => {
      delete document.documentElement.dataset.theme;
    });
    // a change while the question is on screen is listed (as a solve's solutions would be)
    await engineCall(page, 'document.setNotes', { text: 'while asked' });
    await expect(region.locator('h4')).toHaveText(['Lost if you don’t save (2)', 'Changes (2)']);
    await expect(region.locator('li').last()).toHaveText('Notes: changed');
    // Save is the default and has the focus; the list can be scrolled by keyboard
    await expect(ask.locator('[data-x="save"]')).toBeFocused();
    await expect(list).toHaveAttribute('tabindex', '0');
    // Save saves, then opens the other file
    await ask.locator('[data-x="save"]').click();
    await expect(ask).toHaveCount(0);
    await expect(page.locator('#fname')).toHaveText('Bermuda.xmpuzzle');
    await expect(stage).toHaveAttribute('data-dirty', '0');
    const saved = gunzipSync(readFileSync(file)).toString('utf8');
    expect(saved).toContain('Domino');
    expect(saved).toContain('<solution');
    expect(saved).toContain('while asked');
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('settings and layouts survive a restart', async () => {
  const dir = tmp();
  const userData = join(dir, 'data');
  mkdirSync(userData);
  const a = await launch({ userData });
  try {
    const { page } = a;
    await openFixture(page, 'Bermuda.xmpuzzle');
    await page.keyboard.press('Control+,');
    await page.click('#setPg [data-k="theme"][data-o="Dark"]');
    await page.click('#setPg [data-k="density"][data-o="Minimal"]');
    await page.selectOption('#setPg select[data-k="undo"]', '100');
    await page.click('#setNav [data-p="view"]');
    // the defaults of a new data folder
    await expect(page.locator('#setPg [data-k="rot"][data-o="Free Spin"]')).toHaveClass(/\bon\b/);
    await expect(page.locator('#setPg [data-k="zAxis"][data-o="Z Toward"]')).toHaveClass(/\bon\b/);
    await page.click('#setPg [data-k="rot"][data-o="Top Up"]');
    await page.click('#setPg [data-k="zAxis"][data-o="Z Up"]');
    await page.click('#setPg .switch[data-k="cube"]');
    await page.click('#setNav [data-p="grid"]');
    await expect(page.locator('#setPg [data-k="gridPlane"][data-o="XY"]')).toHaveClass(/\bon\b/);
    for (const k of ['newX', 'newY', 'newZ']) {
      await expect(page.locator(`#setPg [data-step="${k}"] input`)).toHaveValue('4');
    }
    for (const [k, v] of [
      ['slideX', '6'],
      ['slideY', '6'],
      ['slideZ', '1'],
    ] as const) {
      await expect(page.locator(`#setPg [data-step="${k}"] input`)).toHaveValue(v);
    }
    await page.click('#setPg [data-step="newZ"] [data-sd="-1"]');
    await expect(page.locator('#setPg [data-step="newZ"] input')).toHaveValue('3');
    await page.click('#setNav [data-p="perf"]');
    await page.locator('#setPg input[data-k="threads"]').fill('1');
    await page.keyboard.press('Escape');
    // layouts: Puzzle with its left card collapsed, Solver with its right one, Solver shown last
    await page.keyboard.press('Control+2');
    await page.keyboard.press('Control+[');
    await page.keyboard.press('Control+3');
    await page.keyboard.press('Control+]');
    await expect(page.locator('#stage')).toHaveClass(/\brc\b/);
    await expect
      .poll(() => engineCall<{ undoDepth: number; threads: number }>(page, 'settings.get'))
      .toMatchObject({ undoDepth: 100, threads: 1 });
    // the store writes a moment after a change
    await expect
      .poll(() => {
        try {
          const s = JSON.parse(readFileSync(join(userData, 'state.json'), 'utf8')) as {
            layout?: { tab?: string };
          };
          return s.layout?.tab;
        } catch {
          return undefined;
        }
      })
      .toBe('solver');
  } finally {
    await a.close();
  }
  const b = await launch({ userData });
  try {
    const { page } = b;
    const html = page.locator('html');
    await expect(html).toHaveAttribute('data-theme', 'dark');
    await expect(html).toHaveAttribute('data-density', 'minimal');
    // the app opens on Shapes, whichever workspace was shown last; each keeps its cards
    await expect(page.locator('#stage')).toHaveAttribute('data-tab', 'entities');
    await expect(page.locator('#stage')).not.toHaveClass(/\blc\b|\brc\b/);
    await page.keyboard.press('Control+2');
    await expect(page.locator('#stage')).toHaveClass(/\blc\b/);
    await expect(page.locator('#stage')).not.toHaveClass(/\brc\b/);
    await page.keyboard.press('Control+3');
    await expect(page.locator('#stage')).toHaveClass(/\brc\b/);
    await expect(page.locator('#stage')).not.toHaveClass(/\blc\b/);
    // the engine's settings went to the new engine
    expect(await engineCall(page, 'settings.get')).toMatchObject({ undoDepth: 100, threads: 1 });
    await page.keyboard.press('Control+,');
    await page.click('#setNav [data-p="view"]');
    await expect(page.locator('#setPg [data-k="rot"][data-o="Top Up"]')).toHaveClass(/\bon\b/);
    await expect(page.locator('#setPg [data-k="zAxis"][data-o="Z Up"]')).toHaveClass(/\bon\b/);
    await expect(page.locator('#setPg .switch[data-k="cube"]')).not.toHaveClass(/\bon\b/);
    await page.click('#setNav [data-p="grid"]');
    await expect(page.locator('#setPg [data-step="newZ"] input')).toHaveValue('3');
    await page.keyboard.press('Escape');
  } finally {
    await b.close();
  }
  // a store that is not JSON is an empty one: the defaults
  writeFileSync(join(userData, 'state.json'), '{not json');
  const c = await launch({ userData });
  try {
    await expect(c.page.locator('html')).not.toHaveAttribute('data-theme', /./);
    await expect(c.page.locator('#stage')).toHaveAttribute('data-tab', 'entities');
  } finally {
    await c.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('Sidebar width: Static widths as chosen; Variable grows past a 1600 pixel window', async () => {
  const a = await launch();
  try {
    const { page } = a;
    await openFixture(page, 'Bermuda.xmpuzzle');
    // the side cards' widths and the window's, as laid out (after the grid's transition)
    const columns = (): Promise<string> =>
      page.evaluate(() => {
        const body = document.querySelector<HTMLElement>('#stage .body');
        const [l = '', , r = ''] = getComputedStyle(
          body ?? document.body,
        ).gridTemplateColumns.split(' ');
        return `${l} ${r}`;
      });
    const resize = (width: number): Promise<void> =>
      a.app.evaluate(({ BrowserWindow }, w) => {
        BrowserWindow.getAllWindows()[0]?.setContentSize(w, 900);
      }, width);
    await page.keyboard.press('Control+,');
    await expect(page.locator('#setPg [data-k="sidebar"][data-o="Variable"]')).toHaveClass(
      /\bon\b/,
    );
    await page.click('#setPg [data-k="sidebar"][data-o="Static"]');
    await expect(page.locator('#setPg [data-step="sideL"] input')).toHaveValue('340');
    await expect(page.locator('#setPg [data-step="sideR"] input')).toHaveValue('374');
    await expect.poll(columns).toBe('340px 374px');
    await page.fill('#setPg [data-step="sideL"] input', '450');
    await page.keyboard.press('Tab');
    await page.click('#setPg [data-step="sideR"] [data-sd="1"]');
    await expect(page.locator('#setPg [data-step="sideR"] input')).toHaveValue('384');
    await expect.poll(columns).toBe('450px 384px');
    // out of range: held to 200 to 600
    await page.fill('#setPg [data-step="sideL"] input', '9000');
    await page.keyboard.press('Tab');
    await expect(page.locator('#setPg [data-step="sideL"] input')).toHaveValue('600');
    // a wide window leaves Static as it is
    await resize(1900);
    await expect.poll(columns).toBe('600px 384px');
    await page.click('#setPg [data-k="sidebar"][data-o="Variable"]');
    await expect(page.locator('#setPg [data-step="sideL"] input')).toHaveCount(0);
    // 300 pixels past 1600: a third each (the right card 10% wider)
    await expect.poll(columns).toBe('440px 484px');
    await resize(1500);
    await expect.poll(columns).toBe('340px 374px');
    // both cards reach their widest (600, the right 660) at 2380
    await resize(2350);
    await expect.poll(columns).toBe('590px 649px');
    await resize(3000);
    await expect.poll(columns).toBe('600px 660px');
    await page.keyboard.press('Escape');
  } finally {
    await a.close();
  }
});

test('a save while solving asks nothing and the solve goes on; the paused solver state exported and imported', async () => {
  test.setTimeout(180_000);
  const dir = tmp();
  const log = join(dir, 'calls.log');
  const a = await launch({ callLog: log });
  try {
    const { page } = a;
    await page.keyboard.press('Control+n');
    await page.click('#newPuzzle [data-x="ok"]');
    await expect(page.locator('#fname')).toHaveText('Untitled');
    // one thread (the setting): the 2x4x6 box of dominoes runs for minutes
    await page.keyboard.press('Control+,');
    await page.click('#setNav [data-p="perf"]');
    await page.locator('#setPg input[data-k="threads"]').fill('1');
    await page.keyboard.press('Escape');
    await expect
      .poll(() => engineCall<{ threads: number }>(page, 'settings.get'))
      .toMatchObject({ threads: 1 });
    const { problem } = await dominoBox(page, 2, 4, 6);
    await toSolver(page);
    await expect(page.locator('#leftS')).toHaveAttribute('data-problem', problem);
    // its assemblies taken apart: a run of minutes
    await page.click('#slvMode [data-m="dis"]');
    await expect(page.locator('#slvMode .mcard[data-m="dis"]')).toHaveClass(/on/);
    await solverSettled(page);
    await runButton(page, 'start');
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling', {
      timeout: 30_000,
    });
    // how long a save point would take is known once five take-aparts are
    // done (every box of dominoes comes apart: five solutions shown): the
    // save stops the run at a brief one, and carries it on
    await expect
      .poll(async () => Number(await page.getAttribute('#leftS', 'data-solutions')), {
        timeout: 30_000,
      })
      .toBeGreaterThanOrEqual(5);
    // Save (no file yet: Save As) while the solve runs: no question, the file written
    const file = join(dir, 'dominoes.xmpuzzle');
    await answerDialogs(page, { save: file });
    await page.keyboard.press('Control+s');
    await expect.poll(() => existsSync(file), { timeout: 60_000 }).toBe(true);
    await expect(page.locator('#savePoint')).toHaveCount(0);
    // its file now, behind the solve, which goes on: still unsaved
    await expect(page.locator('#stage')).toHaveAttribute('data-path', file);
    await expect(page.locator('#fname')).toHaveText('dominoes.xmpuzzle●');
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling', {
      timeout: 30_000,
    });
    // the copy saved holds the solve with its position, to be continued
    const saved = openInEngine(file);
    expect(saved.problems.find((p) => p.state === 'solving')).toBeDefined();

    // Export ▸ Paused Solver State: refused while it runs, offered once paused
    // (the menus follow the solve now and then: the save point's pause may still show)
    await expect.poll(async () => (await menuItem(page, 'exportPaused'))?.enabled).toBe(false);
    await runButton(page, 'pause');
    await runEnded(page, 'paused');
    await expect.poll(async () => (await menuItem(page, 'exportPaused'))?.enabled).toBe(true);
    const paused = join(dir, 'dominoes');
    await answerDialogs(page, { save: paused });
    await menu(page, 'exportPaused');
    await expect.poll(() => existsSync(`${paused}.slsolve`)).toBe(true);

    // Import ▸ Paused Solver State: a new, untitled document; Continue carries it on
    await answerDialogs(page, { open: `${paused}.slsolve` });
    await menu(page, 'importPaused');
    // the document has unsaved changes (the solve since the save): asked first
    await page.click('#discard [data-x="drop"]');
    // a new, untitled puzzle, not saved anywhere yet
    await expect(page.locator('#fname')).toHaveText('Untitled●');
    await expect(page.locator('#stage')).toHaveAttribute('data-tab', 'solver');
    await solverSettled(page);
    const imported = await docOf(page);
    expect(imported.path).toBeNull();
    const p = imported.problems.find((x) => x.state === 'solving');
    expect(p).toBeDefined();
    await expect(page.locator('#leftS')).toHaveAttribute('data-problem', p?.id ?? '');
    // paused from the file, no run in memory: Abort is offered
    await expect(page.locator('#slvActivity')).toHaveText('Search paused');
    await expect(page.locator('#slvRun [data-r="abort"]')).toBeEnabled();
    await runButton(page, 'continue');
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling', {
      timeout: 30_000,
    });
    await runButton(page, 'abort');
    await page.locator('#confirm [data-x="ok"]').click();
    await runEnded(page, 'idle');
    // refusals the app asks for and shows nothing of: a hover preview of a
    // task the shape cannot take (the mouse rests on the Shapes tab's tools
    // when the New dialog closes), and a solution's playback asked as the
    // document changes (the player treats not_found as gone)
    const refused = readCallLog(log).filter(
      (c) =>
        counted(c) &&
        c.method !== 'shape.taskPreview' &&
        !(c.method === 'playback.open' && c.errc === 'not_found'),
    );
    expect(refused).toEqual([]);
    // the save stopped the run only at the brief save point it asked for:
    // the one pause is the user's
    const methods = readCallLog(log).map((c) => c.method);
    expect(methods.filter((m) => m === 'solve.savePoint')).toHaveLength(1);
    expect(methods.filter((m) => m === 'solve.pause')).toHaveLength(1);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('notes, Convert Assemblies to Pieces, About, the help links, a file dropped without a path', async () => {
  const a = await launch();
  try {
    const { app, page } = a;
    await openFixture(page, 'Bermuda.xmpuzzle');
    // Notes: the dialog, saved as one undo step named by the engine
    await menu(page, 'notes');
    await page.locator('#notes textarea').fill('first line\nsecond line');
    await page.click('#notes [data-x="save"]');
    await expect(page.locator('#notes')).toHaveCount(0);
    expect((await docOf(page)).notes).toBe('first line\nsecond line');
    const history = await engineCall<{ undo: string[] }>(page, 'edit.history');
    await expect
      .poll(async () => (await menuItem(page, 'undo'))?.label)
      .toBe(`Undo ${history.undo.at(-1) ?? ''}`);
    // a control character is refused by the engine: the dialog stays
    await menu(page, 'notes');
    await page.locator('#notes textarea').fill('bad \u0001');
    await page.click('#notes [data-x="save"]');
    await expect(page.locator('#stText')).toContainText('Notes:');
    await expect(page.locator('#notes')).toBeVisible();
    await page.keyboard.press('Escape');

    // Convert Assemblies to Pieces: Bermuda's saved solution as shapes
    const before = await docOf(page);
    const source = before.problems.find((p) => p.saved > 0);
    expect(source).toBeDefined();
    expect((await menuItem(page, 'toShapes'))?.enabled).toBe(true);
    await menu(page, 'toShapes');
    const d = page.locator('#toShapes');
    await expect(d.locator('[data-d="dropDisconnected"]')).toBeChecked();
    await expect(d.locator('[data-d="dropIdentical"]')).toBeChecked();
    // prisms: no millable or notchable filters
    await expect(d.locator('[data-d="dropNonMillable"]')).toHaveCount(0);
    await d.locator('input[name="addTo"][value="newProblem"]').check();
    await d.locator('[data-f="max"]').fill('2');
    await d.locator('[data-x="go"]').click();
    await expect(d).toHaveCount(0);
    await expect
      .poll(async () => (await docOf(page)).shapes.length)
      .toBe(before.shapes.length + (source?.saved ?? 0));
    const after = await docOf(page);
    expect(after.problems.length).toBe(before.problems.length + 1);
    const newProblem = after.problems.at(-1)?.id ?? '';
    const detail = await engineCall<{ parts: { shape: string; min: number; max: number }[] }>(
      page,
      'problem.get',
      { problem: newProblem },
    );
    expect(detail.parts.map((p) => [p.min, p.max])).toEqual(
      after.shapes.slice(before.shapes.length).map(() => [0, 2]),
    );

    // About: the app's version and the engine's
    const info = await engineCall<{ version: string }>(page, 'engine.info');
    await appOf(page).evaluate(({ BrowserWindow }) => {
      BrowserWindow.getAllWindows()[0]?.webContents.send('sl:command', { cmd: 'about' });
    });
    await expect(page.locator('#about')).toContainText(`shapelogic_engine ${info.version}`);
    // the stack: the engine's language, the window's, and the protocol between
    await expect(page.locator('#about')).toContainText('Backend: C++');
    await expect(page.locator('#about')).toContainText('Frontend: Electron');
    await expect(page.locator('#about')).toContainText(/Linking language: JSON \(protocol \d+\)/);
    // the author, his page (a link the app opens itself) and the contact
    await expect(page.locator('#about')).toContainText(
      'Created and actively managed by Colin Deisenroth',
    );
    await expect(page.locator('#about a[data-help="author"]')).toHaveText('github.com/hypnoz');
    await expect(page.locator('#about')).toContainText('Contact: shapelogic.xyz@gmail.com');
    await page.keyboard.press('Escape');

    // the command line tool's dialog: what it is, its options, where it is,
    // the command; Install is never pressed here (it would link the tool
    // into /usr/local/bin of the machine running the test)
    await appOf(page).evaluate(({ BrowserWindow }) => {
      BrowserWindow.getAllWindows()[0]?.webContents.send('sl:command', { cmd: 'cliTool' });
    });
    const cli = page.locator('#cliTool');
    await expect(cli).toContainText('shapelogic_cli');
    await expect(cli).toContainText('burrTxt');
    await expect(cli).toContainText('--json');
    await expect(cli).toContainText('Where it is');
    await expect(cli).toContainText('/cli/shapelogic_cli');
    await expect(cli.locator('[data-x="install"], [data-x="uninstall"]')).toHaveCount(1);
    await expect(cli.locator('[data-x="cancel"], [data-x="close"]')).toHaveCount(1);
    await page.keyboard.press('Escape');
    await expect(cli).toHaveCount(0);

    // the help links: the main process's addresses, in the system's browser
    await app.evaluate(({ shell }) => {
      const opened: string[] = [];
      (globalThis as unknown as { opened: string[] }).opened = opened;
      shell.openExternal = (url: string) => {
        opened.push(url);
        return Promise.resolve();
      };
    });
    await menu(page, 'guide');
    await menu(page, 'tutorial');
    expect(
      await app.evaluate(() => (globalThis as unknown as { opened: string[] }).opened),
    ).toEqual(['https://shapelogic.xyz/docs/', 'https://shapelogic.xyz/docs/getting-started/']);

    // grayed: what this version does not have (the imports and grid
    // conversion came with deferred part 6: imports.e2e.ts)
    for (const id of ['anaglyph', 'anaglyph.swapped']) {
      expect((await menuItem(page, id))?.enabled, id).toBe(false);
    }

    // a file dropped with no path (from another application): opened by its bytes
    const bytes = [...readFileSync(join(FIXTURES, 'CubeInCage.xmpuzzle'))];
    await page.evaluate((b) => {
      const dt = new DataTransfer();
      dt.items.add(new File([new Uint8Array(b)], 'CubeInCage.xmpuzzle'));
      document
        .getElementById('stage')
        ?.dispatchEvent(new DragEvent('drop', { dataTransfer: dt, bubbles: true }));
    }, bytes);
    await page.click('#discard [data-x="drop"]');
    await expect(page.locator('#fname')).toHaveText('CubeInCage.xmpuzzle');
    expect((await docOf(page)).path).toBeNull();
  } finally {
    await a.close();
  }
});

test('the rescue copy is kept until its offer is answered: another death, the window closed', async () => {
  const dir = tmp();
  const userData = join(dir, 'data');
  mkdirSync(userData);
  const copy = join(userData, '__rescue.xmpuzzle');
  const file = join(dir, 'Bermuda.xmpuzzle');
  copyFileSync(join(FIXTURES, 'Bermuda.xmpuzzle'), file);
  const a = await test.step('the session whose engine dies', () => launch({ userData }));
  try {
    const { page } = a;
    await editFile(page, file, 'kept until answered');
    await killForOffer(page);
    // the engine dies again while the offer waits: the newer offer takes the
    // question's place and the copy stays for it (it was removed as if Discarded)
    await killForOffer(page);
    await page.waitForTimeout(500); // a removal comes at once
    expect(existsSync(copy)).toBe(true);
    await page.locator('#rescueAsk [data-x="open"]').click();
    await expect(page.locator('#fname')).toHaveText('Bermuda.xmpuzzle●');
    const back = await docOf(page);
    expect(back.notes).toBe('kept until answered');
    expect(back.path).toBe(file);
    // the window closed while an offer waits: the copy stays for the next start
    await settled(page);
    await rescued(page);
    await killForOffer(page);
    await closeTheWindow(page);
    await expect.poll(() => windowCount(appOf(page))).toBe(0);
    expect(existsSync(copy)).toBe(true);
  } finally {
    await a.close();
  }
  // the next start offers it, and closing the window unanswered keeps it too
  const b = await test.step('the next start, closed unanswered', () => launch({ userData }));
  try {
    await expect(b.page.locator('#rescueAsk')).toContainText('did not close properly');
    await closeTheWindow(b.page);
    await expect.poll(() => windowCount(appOf(b.page))).toBe(0);
    expect(existsSync(copy)).toBe(true);
  } finally {
    await b.close();
  }
  const c = await test.step('the start after it, answered', () => launch({ userData }));
  try {
    await c.page.locator('#rescueAsk [data-x="open"]').click();
    await expect(c.page.locator('#fname')).toHaveText('Bermuda.xmpuzzle●');
    expect((await docOf(c.page)).notes).toBe('kept until answered');
  } finally {
    await c.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a window closed while the engine cannot run keeps the rescue copy, and says so', async () => {
  const dir = tmp();
  const file = join(dir, 'Bermuda.xmpuzzle');
  copyFileSync(join(FIXTURES, 'Bermuda.xmpuzzle'), file);
  const a = await launch();
  try {
    const { app, page } = a;
    await editFile(page, file, 'not saved: the engine is gone');
    // four quick deaths, each offering the copy; the last offer answered Reopen
    for (let i = 0; i < 4; i++) {
      await killForOffer(page);
    }
    await page.locator('#rescueAsk [data-x="open"]').click();
    await expect(page.locator('#fname')).toHaveText('Bermuda.xmpuzzle●');
    await settled(page);
    await rescued(page);
    // the fifth: the host gives up, and nothing can be saved
    const [pid] = engines(app.process().pid ?? 0);
    process.kill(pid ?? 0, 'SIGKILL');
    await expect(page.locator('#stage')).toHaveAttribute('data-engine', 'failed', {
      timeout: 15_000,
    });
    const ask = page.locator('#closeAsk');
    await closeTheWindow(page);
    await expect(ask).toContainText('the engine is not running');
    await ask.locator('[data-x="cancel"]').click();
    await expect(ask).toHaveCount(0);
    expect(await windowCount(appOf(page))).toBe(1);
    // Close: the window goes, the copy stays for the next start
    await closeTheWindow(page);
    await ask.locator('[data-x="drop"]').click();
    await expect.poll(() => windowCount(appOf(page))).toBe(0);
    expect(existsSync(join(a.userData, '__rescue.xmpuzzle'))).toBe(true);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a quit asked about: Cancel keeps the app; a close of the window meanwhile does not give it up', async () => {
  const dir = tmp();
  const file = join(dir, 'Bermuda.xmpuzzle');
  copyFileSync(join(FIXTURES, 'Bermuda.xmpuzzle'), file);
  const a = await launch();
  const app = { exited: false };
  a.app.process().once('exit', () => {
    app.exited = true;
  });
  try {
    const { page } = a;
    await editFile(page, file, 'a quit asked about');
    const ask = page.locator('#closeAsk');
    // Cmd+Q, then Cancel: the app stays
    await a.app.evaluate(({ app: electron }) => {
      electron.quit();
    });
    await ask.locator('[data-x="cancel"]').click();
    await expect(ask).toHaveCount(0);
    await page.waitForTimeout(500);
    expect(app.exited).toBe(false);
    expect(await windowCount(appOf(page))).toBe(1);
    // Cmd+Q again; the window's close button pressed while it asks; Don't Save: the app quits
    await a.app.evaluate(({ app: electron }) => {
      electron.quit();
    });
    await expect(ask).toBeVisible();
    await closeTheWindow(page);
    await ask.locator('[data-x="drop"]').click();
    await expect.poll(() => app.exited, { timeout: 15_000 }).toBe(true);
  } finally {
    if (!app.exited) {
      await a.close();
    }
    rmSync(a.userData, { recursive: true, force: true });
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a close whose save does not end: another close asks natively, and the window can go', async () => {
  const dir = tmp();
  const file = join(dir, 'Bermuda.xmpuzzle');
  copyFileSync(join(FIXTURES, 'Bermuda.xmpuzzle'), file);
  const a = await launch();
  let stopped = 0;
  try {
    const { app, page } = a;
    await editFile(page, file, 'the save does not end');
    await app.evaluate(({ dialog }) => {
      const g = globalThis as unknown as { boxes: number };
      g.boxes = 0;
      dialog.showMessageBox = () => {
        g.boxes++;
        // Close Anyway
        return Promise.resolve({ response: 1, checkboxChecked: false });
      };
    });
    // the engine stops answering: the close's Save waits for ever
    stopped = engines(app.process().pid ?? 0)[0] ?? 0;
    process.kill(stopped, 'SIGSTOP');
    await closeTheWindow(page);
    // the question is not held up by the list the engine cannot give: it
    // says it is listing, then that it could not list them
    await expect(page.locator('#closeAsk .chg')).toHaveText('Listing the changes…');
    await expect(page.locator('#closeAsk .chg')).toHaveText('The changes could not be listed.');
    await expect(page.locator('#closeAsk [data-x="drop"]')).toHaveAttribute(
      'title',
      'Throw the unsaved changes away',
    );
    await page.locator('#closeAsk [data-x="save"]').click();
    await expect(page.locator('#closeAsk')).toHaveCount(0);
    // the close button again: no question on screen takes it, so the main
    // process asks natively a few seconds later
    await closeTheWindow(page);
    await expect.poll(() => windowCount(appOf(page)), { timeout: 10_000 }).toBe(0);
    expect(await app.evaluate(() => (globalThis as unknown as { boxes: number }).boxes)).toBe(1);
    // the page did not end its close: the copy stays for the next start
    expect(existsSync(join(a.userData, '__rescue.xmpuzzle'))).toBe(true);
  } finally {
    if (stopped !== 0) {
      process.kill(stopped, 'SIGCONT');
    }
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('the menus outlive a window destroyed while they are built (as closeApp does)', async () => {
  const a = await launch();
  try {
    const { app, page } = a;
    await app.evaluate(({ Menu }) => {
      const g = globalThis as unknown as { errors: string[]; building: boolean };
      g.errors = [];
      g.building = false;
      // what Electron would show in a dialog that holds the main process
      process.on('uncaughtException', (e: unknown) => {
        g.errors.push(e instanceof Error ? (e.stack ?? e.message) : String(e));
      });
      // a slow menu (a busy main process): 600 ms in setApplicationMenu
      const set = Menu.setApplicationMenu.bind(Menu);
      Menu.setApplicationMenu = (m) => {
        g.building = true;
        const t = Date.now();
        while (Date.now() - t < 600) {
          // busy
        }
        set(m);
        g.building = false;
      };
    });
    // a change: the page sends its menu state and the main process builds the menus
    await engineCall(page, 'document.setNotes', { text: 'the menus change' });
    // the test's code runs through the inspector, in the middle of the build: the
    // window destroyed there, as closeApp destroys it at every test's end
    await expect
      .poll(
        () =>
          app.evaluate(({ BrowserWindow }) => {
            if (!(globalThis as unknown as { building: boolean }).building) {
              return false;
            }
            for (const w of BrowserWindow.getAllWindows()) {
              w.destroy();
            }
            return true;
          }),
        { intervals: [20], timeout: 5000 },
      )
      .toBe(true);
    await new Promise((done) => setTimeout(done, 1500));
    expect(
      await app.evaluate(() => (globalThis as unknown as { errors: string[] }).errors),
    ).toEqual([]);
  } finally {
    await a.close();
  }
});

test('a second start while the app runs hands its file over and quits: the copy stays', async () => {
  const dir = tmp();
  const userData = join(dir, 'data');
  mkdirSync(userData);
  const file = join(dir, 'Bermuda.xmpuzzle');
  copyFileSync(join(FIXTURES, 'Bermuda.xmpuzzle'), file);
  const other = join(dir, 'CubeInCage.xmpuzzle');
  copyFileSync(join(FIXTURES, 'CubeInCage.xmpuzzle'), other);
  const a = await launch({ userData });
  try {
    const { page } = a;
    await editFile(page, file, 'the running app’s changes');
    // a second start on the same data, given a file (as a file manager starts
    // one on Windows and Linux): it offered the running app's copy as left by
    // a session that died, and its Discard removed it
    const env = Object.fromEntries(
      Object.entries(process.env).filter(
        (e): e is [string, string] => e[0] !== 'ELECTRON_RUN_AS_NODE' && e[1] !== undefined,
      ),
    );
    env.SHAPELOGIC_USER_DATA = userData;
    env.SHAPELOGIC_ENGINE = ENGINE ?? '';
    const electron = createRequire(import.meta.url)('electron') as string;
    const second = spawn(electron, [APP_MAIN, other], {
      env,
      stdio: 'ignore',
    });
    const code = await new Promise<number | null>((done) => {
      const timer = setTimeout(() => {
        second.kill('SIGKILL');
        done(-1);
      }, 20_000);
      second.once('exit', (c) => {
        clearTimeout(timer);
        done(c);
      });
    });
    expect(code, 'the second start quits').toBe(0);
    // the running app was handed the file: it asks about its own changes first
    const ask = page.locator('#discard');
    await expect(ask).toBeVisible();
    await ask.locator('[data-x="cancel"]').click();
    expect((await docOf(page)).notes).toBe('the running app’s changes');
    expect(existsSync(join(userData, '__rescue.xmpuzzle'))).toBe(true);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a file the window was not handed is refused before the engine; the dialog’s opens', async () => {
  const dir = tmp();
  const file = join(dir, 'Bermuda.xmpuzzle');
  copyFileSync(join(FIXTURES, 'Bermuda.xmpuzzle'), file);
  const a = await launch();
  try {
    const { page } = a;
    // stage 8: the main process lets a call name only a file its dialogs, a
    // drop or the system handed the window (main/path-grants.ts)
    for (const [method, params] of [
      ['document.open', { path: file }],
      ['document.save', { path: join(dir, 'new.xmpuzzle') }],
      ['solve.importPaused', { path: join(dir, 'x.slsolve') }],
    ] as const) {
      await expect(engineCall(page, method, params), method).rejects.toThrow(
        /invalid_argument: \S+ was not chosen in a file dialog or dropped on the window/,
      );
    }
    expect(existsSync(join(dir, 'new.xmpuzzle'))).toBe(false);
    expect((await docOf(page)).path).toBeNull();
    // the same file from the open dialog: opened, then saved where it is
    await answerDialogs(page, { open: file });
    await menu(page, 'open');
    await expect(page.locator('#fname')).toHaveText('Bermuda.xmpuzzle');
    expect((await docOf(page)).path).toBe(file);
    await engineCall(page, 'document.save', { path: file });
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a file given on the command line opens at the start', async () => {
  const dir = tmp();
  const file = join(dir, 'Bermuda.xmpuzzle');
  copyFileSync(join(FIXTURES, 'Bermuda.xmpuzzle'), file);
  // stage 8: the command was sent when the page had loaded, before it listened, and lost
  const a = await launch({ args: [file] });
  try {
    const { page } = a;
    await expect(page.locator('#fname')).toHaveText('Bermuda.xmpuzzle');
    expect((await docOf(page)).path).toBe(file);
    await expect(page.locator('#shapeList .row')).not.toHaveCount(0);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a file opened under an open dialog waits until it closes (ids repeat in each document)', async () => {
  const a = await launch();
  const page = a.page;
  try {
    await openFixture(page, 'CubeInCage.xmpuzzle');
    const generation = await page.locator('#stage').getAttribute('data-generation');
    await menu(page, 'export.stl');
    const dlg = page.locator('#exportStl');
    await expect(dlg).toBeVisible();
    // Open Recent, as the menu sends it, then a command that shows when it
    // was read: the two come in order, so the open was heard first
    await command(page, { cmd: 'openPath', path: join(FIXTURES, 'Bermuda.xmpuzzle') });
    await command(page, { cmd: 'theme', theme: 'Dark' });
    await expect(page.locator('html')).toHaveAttribute('data-theme', 'dark');
    // held: the dialog still exports the shapes of the document it opened on
    await expect(dlg).toBeVisible();
    await expect(page.locator('#stage')).toHaveAttribute('data-generation', generation ?? '');
    await expect(page.locator('#fname')).toHaveText('CubeInCage.xmpuzzle');
    // closed: the open goes on
    await dlg.locator('[data-x="close"]').click();
    await expect(page.locator('#stage')).not.toHaveAttribute('data-generation', generation ?? '');
    await expect(page.locator('#fname')).toHaveText('Bermuda.xmpuzzle');
    await command(page, { cmd: 'theme', theme: 'System' });
  } finally {
    await a.close();
  }
});
