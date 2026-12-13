// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sliding puzzles through the UI (the deferred plan's part 2,
// docs/webui-spec.md section 8): the 81-move test puzzle built from File ▸
// New (a board drawn as any shape, its pieces drawn, put in the puzzle and
// their starts and goal placed in the Puzzle workspace's Start and goal),
// equal to the fixture as the engine
// reads it; solved with each sliding solver, counted and moved as
// `shapelogic_cli --json`; played step by step on the engine's poses with the walls
// drawn; the nested fixture with and without nested slides; what the
// original grayed out hidden; the notices in message boxes; copies of a
// piece placed one by one; problems on one board, each with starts and
// goals of its own, taken along when the board is edited; optimized paths
// asked about before a solve, and the full search offered when they find
// no solution; a paused search that the Solver tab's options do not name
// offered at Continue as it was made (Saved Search Found: Continue as
// <Type>, which sets the boxes to match, or Start Over), and the saved
// searches that Solve would throw away told first.

import {
  copyFileSync,
  cpSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  readdirSync,
  rmSync,
  statSync,
  writeFileSync,
} from 'node:fs';
import { tmpdir } from 'node:os';
import { basename, join, resolve } from 'node:path';

import { expect, test } from '@playwright/test';
import type { Page } from '@playwright/test';

import {
  attr,
  BUILT,
  command,
  continueDropped,
  counted,
  display,
  ENGINE,
  engineCall,
  FIXTURES,
  ORIGINALS,
  launch,
  menu,
  newDocument,
  openFixture,
  openInEngine,
  readCallLog,
  selectShape,
  settle,
  SHAPE_ROWS,
  shapes,
  tmpLog,
} from './app.ts';
import { clickCell, settled, shapeGet } from './editor.ts';
import { currentProblem, definition, problemGet, pzSettled } from './puzzle.ts';
import type { Problem } from './puzzle.ts';
import {
  cliJson,
  confirm,
  enginePoses,
  expectPosesAt,
  pageIds,
  runButton,
  runEnded,
  shownProblem,
  solverSettled,
  toSolver,
} from './solver.ts';

test.skip(ENGINE === null || !BUILT, 'needs the release engine and `npm run build`');

const SOLVER = resolve(FIXTURES, 'test_sliding_solver.xmpuzzle');
const NESTED = resolve(FIXTURES, 'sliding/test_sliding_nested.xmpuzzle');

interface Tray {
  number: number;
  size: [number, number, number];
  starts: (string | null)[];
  goals: (string | null)[];
  error: string | null;
}

/** Opens a puzzle file by its path (fixtures in folders too). */
async function openPath(page: Page, path: string): Promise<void> {
  const before = await page.locator('#stage').getAttribute('data-generation');
  // the question about unsaved changes is the document's being replaced
  const dirty = (await page.locator('#stage').getAttribute('data-dirty')) === '1';
  await command(page, { cmd: 'openPath', path });
  if (dirty) {
    await page.click('#discard [data-x="drop"]');
  }
  await expect(page.locator('#stage')).not.toHaveAttribute('data-generation', before ?? '');
  // the name, with the mark of unsaved changes when opening changed it
  await expect(page.locator('#fname')).toHaveText(
    new RegExp(`^${basename(path).replace('.', '\\.')}●?$`),
  );
  await settled(page);
}

/**
 * A copy of the file `name` of the folder `from`, made anew in the test's
 * folder `dir`: a file of tests/data is never opened in place (one whose
 * repairs are all cleanups is saved as it opens).
 */
function copyOf(from: string, name: string, dir: string): string {
  const file = join(dir, name);
  copyFileSync(join(from, name), file);
  return file;
}

/** Ids replaced by the shapes' labels (two documents' ids differ). */
async function byLabel(page: Page): Promise<(v: unknown) => unknown> {
  const map = new Map((await shapes(page)).map((s) => [s.id, s.label]));
  const swap = (v: unknown): unknown =>
    typeof v === 'string'
      ? (map.get(v) ?? v)
      : Array.isArray(v)
        ? v.map(swap)
        : v !== null && typeof v === 'object'
          ? Object.fromEntries(Object.entries(v).map(([k, x]) => [k, swap(x)]))
          : v;
  return swap;
}

/** The id of the shape with a label. */
async function idOf(page: Page, label: string): Promise<string> {
  const s = (await shapes(page)).find((x) => x.label === label);
  expect(s, label).toBeDefined();
  return s?.id ?? '';
}

/** A new piece (+ New Piece: 6 by 6, one layer to begin with) with cells drawn. */
async function piece(page: Page, cells: [number, number][]): Promise<string> {
  const n = (await shapes(page)).length;
  await page.click('#btnNew');
  await expect(page.locator(SHAPE_ROWS)).toHaveCount(n + 1);
  await settled(page);
  for (const [x, y] of cells) {
    await clickCell(page, [x, y, 0]);
  }
  return page.locator('#shapeList .row.sel').getAttribute('data-id') as Promise<string>;
}

/**
 * A new problem on a board, as the user makes one on the Puzzle tab: New
 * problem, then Change… with the board chosen (only the boards are offered).
 */
async function boardProblem(page: Page, tray: string): Promise<void> {
  await page.click('#pzNew');
  await pzSettled(page);
  await page.click('#pzChange');
  await page.click(`#pop [data-k="${tray}"]`);
  await pzSettled(page);
}

/** The Start or the Goal grid of the Puzzle workspace's Start and goal. */
function gridOf(goal: boolean): string {
  return goal ? '#sgGoalGrid' : '#sgStartGrid';
}

/** Clicks a cell of the Start or Goal grid (the right button takes a copy off). */
async function boardClick(
  page: Page,
  goal: boolean,
  at: [number, number],
  button: 'left' | 'right' = 'left',
): Promise<void> {
  const cell = page.locator(`${gridOf(goal)} .cell[data-at="${String(at[0])},${String(at[1])},0"]`);
  await expect(cell).toHaveCount(1);
  const box = await cell.boundingBox();
  expect(box).not.toBeNull();
  await page.mouse.click(
    (box?.x ?? 0) + (box?.width ?? 0) / 2,
    (box?.y ?? 0) + (box?.height ?? 0) / 2,
    {
      button,
    },
  );
  await pzSettled(page);
}

/** Places a copy of a piece's start or goal: chosen above the grid, its top-left cell clicked. */
async function stamp(
  page: Page,
  pieceId: string,
  at: [number, number],
  goal = false,
): Promise<void> {
  const parts = goal ? '#sgGoalParts' : '#sgStartParts';
  await page.click(`${parts} [data-sp="${pieceId}"]`);
  await expect(page.locator(`${parts} [data-sp="${pieceId}"]`)).toHaveClass(/\bon\b/);
  await boardClick(page, goal, at);
}

test('the 81-move puzzle built from New, solved as shapelogic_cli, played with its walls', async () => {
  test.setTimeout(300_000);
  const { dir, log } = tmpLog();
  const a = await launch({ callLog: log });
  const page = a.page;
  try {
    // the fixture as the engine reads it
    await openFixture(page, 'test_sliding_solver.xmpuzzle');
    const fxSwap = await byLabel(page);
    const fxSnap = await engineCall<{ problems: { id: string }[]; shapes: { id: string }[] }>(
      page,
      'document.get',
    );
    const fxProblem = await problemGet(page, fxSnap.problems[0]?.id ?? '');
    const fxTray = await engineCall<Tray>(page, 'sliding.tray', { tray: fxSnap.shapes[0]?.id });

    // File ▸ New ▸ Sliding: empty, + New Piece and + New Board offered, no palette, no paint
    await newDocument(page, 'sliding');
    await expect(page.locator('#btnNew')).toHaveText('+ New Piece');
    await expect(page.locator('#btnNewBoard')).toBeVisible();

    // + New Board: 6 by 6 (nothing selected); its trash deletes it, then
    // another, made 4 by 5
    await page.click('#btnNewBoard');
    await expect(page.locator('#boardList .row')).toHaveCount(1);
    await expect(page.locator('#shapeList .row')).toHaveCount(0);
    await settled(page);
    await expect(page.locator('#boardList .row.sel .lbl')).toHaveText('Board 1');
    await page.click('#boardList .row.sel [data-a="del"]');
    await expect(page.locator('#boardList .row')).toHaveCount(0);
    await settled(page);
    // (a board no longer takes a problem with it; the calls after this are checked)
    const deleted = readCallLog(log).length;
    await page.click('#btnNewBoard');
    await expect(page.locator('#boardList .row')).toHaveCount(1);
    await settled(page);
    await expect(page.locator('#boardList .row.sel .lbl')).toHaveText('Board 1');
    // a board is drawn with the ordinary tools, which say what its cells are
    await expect(page.locator('#trayRow')).toHaveCount(0);
    await expect(page.locator('#toolStrip [data-t="erase"]')).toHaveAttribute('title', /^Wall/);
    // constraint colors as on every grid (the start marks are apart from
    // them): none yet, so the shape's own color, with only the pencil
    await expect(page.locator('#cEdit')).toBeVisible();
    await expect(page.locator('#cAdd')).toBeVisible();
    await expect(page.locator('#cRm')).toBeDisabled();
    await expect(page.locator('#toolStrip [data-t="paint"]')).toHaveCount(0);
    // one layer to begin with; more may be added
    await expect(page.locator('#sizeSteppers [data-step="2"] [data-sd="-1"]')).toBeDisabled();
    await expect(page.locator('#sizeSteppers [data-step="2"] [data-sd="1"]')).toBeEnabled();
    for (const [d, n] of [
      [0, 2],
      [1, 1],
    ] as const) {
      for (let i = 0; i < n; i++) {
        await page.click(`#sizeSteppers [data-step="${String(d)}"] [data-sd="-1"]`);
        await settled(page);
      }
    }
    const tray = await idOf(page, 'B1');
    expect((await engineCall<Tray>(page, 'sliding.tray', { tray })).size).toEqual([4, 5, 1]);
    // the validity bar is the Puzzle workspace's
    await expect(page.locator('#slideValid')).toBeHidden();

    // the pieces, in the fixture's order: a 2x2 block, four uprights (one
    // drawn, three duplicated), a flat one, four units (duplicated)
    const block = await piece(page, [
      [0, 0],
      [1, 0],
      [0, 1],
      [1, 1],
    ]);
    const upright = [
      await piece(page, [
        [0, 0],
        [0, 1],
      ]),
    ];
    for (let i = 0; i < 3; i++) {
      await page.keyboard.press('Control+d');
      await expect(page.locator(SHAPE_ROWS)).toHaveCount(4 + i);
      await settled(page);
      upright.push((await page.locator('#shapeList .row.sel').getAttribute('data-id')) ?? '');
    }
    const flat = await piece(page, [
      [0, 0],
      [1, 0],
    ]);
    const unit = [await piece(page, [[0, 0]])];
    for (let i = 0; i < 3; i++) {
      await page.keyboard.press('Control+d');
      await expect(page.locator(SHAPE_ROWS)).toHaveCount(9 + i);
      await settled(page);
      unit.push((await page.locator('#shapeList .row.sel').getAttribute('data-id')) ?? '');
    }
    // the Puzzle: no problem came with the board; a new one has none,
    // and Change… offers only the boards
    await page.keyboard.press('Control+2');
    await pzSettled(page);
    await expect(page.locator('#pzProblems .row')).toHaveCount(0);
    await page.click('#pzNew');
    await pzSettled(page);
    await expect(page.locator('#pzProblems .row')).toHaveCount(1);
    await expect(page.locator('#pzResult')).toContainText('Choose the board the pieces slide on');
    await page.click('#pzChange');
    await expect(page.locator('#pop [data-k]:not([data-k="clear"])')).toHaveCount(1);
    await page.click(`#pop [data-k="${tray}"]`);
    await pzSettled(page);
    // Start and goal in the selected piece's place, the view's two trays,
    // nothing on them yet; not solvable yet
    await expect(page.locator('#pzRightTitle')).toHaveText('Start and goal');
    await expect(page.locator('#sgStartHint')).toContainText('Add pieces');
    await expect(page.locator('#vp')).toHaveAttribute(
      'data-tray',
      `-1:${tray}:solid:on -2:${tray}:solid:on`,
    );
    await expect(page.locator('#trayTags span')).toHaveText(['START', 'GOAL']);
    await expect(page.locator('#slideValid')).toHaveAttribute('data-valid', '0');
    await expect(page.locator('#slideValid')).toContainText('Invalid Start/Goal positions - ');
    // the starts, in the order the fixture's problem lists its pieces
    const starts: [string, [number, number]][] = [
      [block, [1, 4]],
      [upright[0] ?? '', [0, 4]],
      [upright[1] ?? '', [0, 2]],
      [flat, [1, 2]],
      [unit[0] ?? '', [1, 1]],
      [unit[1] ?? '', [0, 0]],
      [unit[2] ?? '', [3, 0]],
      [unit[3] ?? '', [2, 1]],
      [upright[2] ?? '', [3, 4]],
      [upright[3] ?? '', [3, 2]],
    ];
    // every piece in the puzzle, one copy each, in that order
    for (const [p] of starts) {
      await page.click(`#pzLib .lc[data-u="${p}"] [data-add]`);
      await pzSettled(page);
    }
    await expect(page.locator('#sgStartParts .sgpart')).toHaveCount(10);
    for (const [p, at] of starts) {
      await stamp(page, p, at);
    }
    // a piece that does not fit is refused with the original's reason
    await page.click(`#sgStartParts [data-sp="${block}"]`);
    const refused = page.locator('#sgStartGrid svg');
    const places = (): string[] =>
      readCallLog(log)
        .filter((c) => c.method === 'sliding.place')
        .map((c) => c.errc ?? 'ok');
    const placed = places().length;
    const why = await engineCall<{ fits: boolean; why: string | null }>(page, 'sliding.preview', {
      tray,
      piece: block,
      at: [3, 3],
      goal: false,
    });
    expect(why.fits).toBe(false);
    await boardClick(page, false, [3, 3]);
    await expect.poll(() => places().slice(placed)).toEqual(['invalid_argument']);
    await expect(page.locator('#stText')).toHaveText(why.why ?? '');
    // the outline follows the mouse: orange where the piece is
    await page.hover(`#sgStartGrid .cell[data-at="1,4,0"]`);
    await expect(refused).toHaveAttribute('data-stamp', /^rgb\(245,150,30\);/);
    await expect(page.locator(`#sgStartParts [data-sp="${block}"] .n`)).toHaveText('1/1');
    // the goal: still invalid until it is placed
    await expect(page.locator('#slideValid')).toHaveAttribute('data-valid', '0');
    await stamp(page, block, [1, 1], true);
    await expect(page.locator('#slideValid')).toHaveAttribute('data-valid', '1');
    await expect(page.locator('#slideValid')).toHaveText(
      'Valid Start/Goal positions for pieces in Start and Goal of this board',
    );

    // what the fixture holds: the tray's starts and goals, the problem's pieces
    const swap = await byLabel(page);
    const built = await engineCall<Tray>(page, 'sliding.tray', { tray });
    expect(swap(built)).toEqual(fxSwap(fxTray));
    const p = (await engineCall<{ problems: { id: string }[] }>(page, 'document.get')).problems[0]
      ?.id;
    expect(p).toBeDefined();
    const before = await problemGet(page, p ?? '');
    expect(swap(before.parts)).toEqual(fxSwap(fxProblem.parts));
    expect(swap(before.result)).toEqual(fxSwap(fxProblem.result));
    // the view: both trays and the eleven copies (ten starts, one goal)
    await expect
      .poll(async () => (await attr(page, '#vp', 'data-tray')).split(' ').length)
      .toBe(13);

    // new, copied and deleted problems and Change… as on other grids; no
    // groups or rules; a placed piece has no fewer copies than are placed
    // while it stays (the − of its only copy takes it out, with its start
    // and goal), and may have more
    await expect(page.locator('#pzNew')).toBeVisible();
    await expect(page.locator('#pzProblems [data-a="dup"]')).toHaveCount(1);
    await expect(page.locator('#pzProblems [data-a="del"]')).toHaveCount(1);
    await expect(page.locator('#pzChange')).toBeVisible();
    await expect(page.locator('#pzRules')).toBeHidden();
    await expect(page.locator('#pzUsed [data-u] [data-d="-1"]').first()).toBeEnabled();
    await expect(page.locator('#pzUsed [data-u] [data-d="1"]').first()).toBeEnabled();

    // solved by the sliding solver: as shapelogic_cli counts and moves it; the problem
    // then is the fixture's (its pieces, the maximum of holes)
    await toSolver(page);
    expect(await shownProblem(page)).toBe(p);
    await page.click('#slvOptHead');
    await expect(page.locator('#slvOpts')).toBeVisible();
    await expect(page.locator('#slvMode .mcard[data-m="dis"]')).toHaveClass(/on/);
    await expect(page.locator('#slvMode')).toContainText('Find Solutions');
    await expect(page.locator('#slvOpts [data-o="keepMirrors"]')).toHaveCount(0);
    // its memory is the Search memory setting, not a box here
    await expect(page.locator('#slvOpts [data-o="highMemory"]')).toHaveCount(0);
    await expect(page.locator('#slvOpts [data-o="partialNested"]')).toHaveClass(/\boff\b/);
    // pieces stay in their layers unless Allow Vertical Moves is on
    await expect(page.locator('#slvOpts [data-o="verticalMoves"]')).toHaveAttribute(
      'aria-checked',
      'false',
    );
    // and are placed as drawn: after Just Count, the orientation switch and
    // under it the mirrored one, grayed until the first is on
    const order = await page
      .locator('#slvOpts .switch[data-o]')
      .evaluateAll((els) => els.map((e) => (e as HTMLElement).dataset.o));
    expect(order.slice(0, 3)).toEqual(['justCount', 'anyOrientation', 'mirroredOrientations']);
    const anyOrientation = page.locator('#slvOpts [data-o="anyOrientation"]');
    const mirrored = page.locator('#slvOpts [data-o="mirroredOrientations"]');
    await expect(anyOrientation).toHaveAttribute('aria-checked', 'false');
    await expect(mirrored).toHaveClass(/\boff\b/);
    await anyOrientation.click();
    await expect(mirrored).not.toHaveClass(/\boff\b/);
    await anyOrientation.click();
    await expect(mirrored).toHaveClass(/\boff\b/);
    // one solver, shown as stacking's is: nothing to choose, nothing stored
    const solvers = page.locator('#slvOpts select[data-o="slidingSolver"] option');
    await expect(solvers).toHaveCount(1);
    await expect(solvers).toHaveText('Sliding Puzzle Solver');
    await runButton(page, 'start');
    await runEnded(page, 'finished');
    const stored = await engineCall<{ solverSettings: { solverType?: string } }>(
      page,
      'problem.get',
      { problem: p },
    );
    expect(stored.solverSettings.solverType).toBeUndefined();
    const fromCli = cliJson(SOLVER) as {
      assemblies: number;
      solutions: number;
      totalmoves: number | null;
    };
    expect(Number(await attr(page, '#leftS', 'data-assemblies'))).toBe(fromCli.assemblies);
    expect(Number(await attr(page, '#leftS', 'data-solutions'))).toBe(fromCli.solutions);
    const rows = await engineCall<{ rows: { moves: number | null }[] }>(page, 'solution.page', {
      problem: p,
      sortBy: 'list',
      limit: 10,
    });
    expect(rows.rows.map((r) => r.moves)).toEqual([fromCli.totalmoves]);
    const after: Problem = await problemGet(page, p ?? '');
    expect(swap(definition(after))).toEqual(fxSwap(definition(fxProblem)));

    // played, step by step, on the engine's poses (routes followed), the walls drawn
    await expect(page.locator('#splayer')).toHaveAttribute('data-ready', '1');
    await expect(page.locator('#vp')).toHaveAttribute('data-solution-view', 'playback');
    await expect.poll(async () => Number(await attr(page, '#vp', 'data-walls'))).toBeGreaterThan(0);
    const poses = await enginePoses(page, p ?? '', await attr(page, '#splayer', 'data-solution'));
    expect(poses.steps).toBe(81);
    await expectPosesAt(page, poses, 0);
    for (let s = 1; s <= 81; s++) {
      await page.click('#splayer [data-t="fwd"]');
      await expectPosesAt(page, poses, s);
    }
    const bad = readCallLog(log).filter(
      (c, i) =>
        c.errc !== null &&
        c.errc !== 'superseded' &&
        c.method !== 'sliding.place' &&
        c.method !== 'sliding.preview' &&
        !(i < deleted && c.method === 'solution.page' && c.errc === 'not_found'),
    );
    expect(bad).toEqual([]);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('the nested fixture with and without nested slides, as shapelogic_cli; partially nested needs nested', async () => {
  test.setTimeout(120_000);
  const a = await launch();
  const page = a.page;
  try {
    const cases: [string, string[][]][] = [
      [NESTED, [[], ['--nested-slides']]],
      [resolve(FIXTURES, 'sliding/slide_pocket_partial.xmpuzzle'), [[], ['--partial-nested']]],
    ];
    let managed = false;
    for (const [file, flags] of cases) {
      await openPath(page, file);
      await toSolver(page);
      if (!(await page.locator('#slvOpts').isVisible())) {
        await page.click('#slvOptHead');
      }
      for (const f of flags) {
        const nested = f.length > 0;
        const partial = f.includes('--partial-nested');
        const sw = async (k: string, on: boolean): Promise<void> => {
          const el = page.locator(`#slvOpts .switch[data-o="${k}"]`);
          if ((await el.getAttribute('aria-checked')) !== String(on)) {
            await el.click();
          }
          await expect(el).toHaveAttribute('aria-checked', String(on));
          await solverSettled(page);
        };
        await sw('nestedSlides', nested);
        await expect(page.locator('#slvOpts .switch[data-o="partialNested"]')).toHaveClass(
          nested ? /^(?!.*\boff\b)/ : /\boff\b/,
        );
        if (nested) {
          await sw('partialNested', partial);
        }
        await runButton(page, 'start');
        await runEnded(page, 'finished');
        const fromCli = cliJson(file, f);
        expect(Number(await attr(page, '#leftS', 'data-assemblies')), f.join(' ')).toBe(
          fromCli.assemblies,
        );
        expect(Number(await attr(page, '#leftS', 'data-solutions')), f.join(' ')).toBe(
          fromCli.solutions,
        );
        // the solver's note (no solution: proven) comes in a message box
        if (fromCli.solutions === 0) {
          await expect(page.locator('#notice')).toBeVisible();
          await page.click('#notice [data-x="ok"]');
        }
        await expect(page.locator('#notice')).toHaveCount(0);
        const sp = await shownProblem(page);
        expect((await pageIds(page, sp)).length).toBe(fromCli.solutions);
        // the Manage menu offers no analysis of a take-apart (cleanup item 6.5)
        if (fromCli.solutions > 0 && !managed) {
          await page.click('#slvAct [data-a="manage"]');
          await expect(page.locator('#pop [data-k="at"]')).toBeVisible();
          await expect(page.locator('#pop [data-k^="ad"]')).toHaveCount(0);
          // nor Remove swaps: a sliding solution is a move sequence, not a layout
          await expect(page.locator('#pop [data-k^="sw"]')).toHaveCount(0);
          await page.keyboard.press('Escape');
          managed = true;
        }
      }
    }
    expect(managed).toBe(true);
  } finally {
    await a.close();
  }
});

test('notices in message boxes; what the original grayed out is not offered or is refused', async () => {
  test.setTimeout(120_000);
  const dir = mkdtempSync(join(tmpdir(), 'sl-e2e-'));
  const a = await launch();
  const page = a.page;
  try {
    // a sliding shape of two layers keeps them on open, and nothing is said
    const deep = join(dir, 'two-layers.xmpuzzle');
    writeFileSync(
      deep,
      '<?xml version="1.0"?>\n<puzzle version="2"><gridType type="5"/><colors/><shapes><voxel x="2" y="1" z="2" type="0">####</voxel></shapes><problems/></puzzle>\n',
    );
    await openPath(page, deep);
    await settled(page);
    await expect(page.locator('#notice')).toHaveCount(0);
    const opened = await engineCall<{ shapes: { size: number[] }[] }>(page, 'document.get', {});
    expect(opened.shapes[0]?.size).toEqual([2, 1, 2]);

    // a stamped piece whose shape changes loses its start: told in a message box
    await openFixture(page, 'test_sliding_solver.xmpuzzle');
    const s3 = await idOf(page, 'S2');
    await selectShape(page, s3);
    // the file's lock colors were converted away: no colors, the Add button
    await expect(page.locator('#cAdd')).toBeVisible();
    await expect(page.locator('#colFoot .sw.c')).toHaveCount(0);
    // the tasks that add layers are offered
    await expect(page.locator('#tmat [data-task="rotate6"]')).toHaveCount(1);
    await clickCell(page, [1, 4, 0]);
    // the solved problem's solutions went too: one dialog of both
    // (dropped.e2e.ts drives it), the start and goal second
    const both = page.locator('#changeNotices');
    await both.locator('[data-x="0:continue"]').click();
    await expect(both.locator('.qs-step[data-step="1"]')).toContainText(
      'S2 changed shape: its start and goal were removed from B1.',
    );
    await both.locator('[data-x="1:ok"]').click();
    await expect(both).toHaveCount(0);
    await page.keyboard.press('Control+z');
    await settled(page);
    // a piece is not renamed as a tray (the engine refuses, the status says why)
    await page.dblclick(`#shapeList .row[data-id="${s3}"] .chip`);
    await page.keyboard.type('sg:5:x');
    await page.keyboard.press('Enter');
    await expect(page.locator('#stText')).toContainText('cannot begin with');
    expect((await shapes(page)).find((s) => s.id === s3)).toBeDefined();
    const snap = await engineCall<{
      shapes: { id: string; name: string; startGoal: number | null }[];
    }>(page, 'document.get');
    expect(snap.shapes.find((s) => s.id === s3)?.startGoal).toBeNull();
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('copies of a piece: a start and a goal for each, placed one by one', async () => {
  test.setTimeout(120_000);
  const a = await launch();
  const page = a.page;
  try {
    // a 4 by 1 board, a unit piece the puzzle has two of, another of one
    await newDocument(page, 'sliding');
    await page.click('#btnNewBoard');
    await settled(page);
    for (const [d, n] of [
      [0, 2],
      [1, 5],
    ] as const) {
      for (let i = 0; i < n; i++) {
        await page.click(`#sizeSteppers [data-step="${String(d)}"] [data-sd="-1"]`);
        await settled(page);
      }
    }
    const tray = await idOf(page, 'B1');
    expect((await engineCall<Tray>(page, 'sliding.tray', { tray })).size).toEqual([4, 1, 1]);
    const one = await piece(page, [[0, 0]]);
    const two = await piece(page, [[0, 0]]);
    await page.keyboard.press('Control+2');
    await pzSettled(page);
    await boardProblem(page, tray);
    await page.click('#pzAll');
    await pzSettled(page);
    await page.click(`#pzUsed [data-u="${two}"] [data-d="1"]`);
    await pzSettled(page);
    await expect(page.locator(`#sgStartParts [data-sp="${two}"] .n`)).toHaveText('0/2');

    // S1 at its start and goal; S2's two starts, a third refused
    await stamp(page, one, [0, 0]);
    await stamp(page, one, [0, 0], true);
    await stamp(page, two, [1, 0]);
    await expect(page.locator('#sgStartHint')).toContainText('2 copies');
    await boardClick(page, false, [2, 0]);
    await expect(page.locator(`#sgStartParts [data-sp="${two}"] .n`)).toHaveText('2/2');
    await boardClick(page, false, [3, 0]);
    await expect(page.locator('#stText')).toContainText('All 2 copies');
    // one copy fewer than placed is refused: − is off
    await expect(page.locator(`#pzUsed [data-u="${two}"] [data-d="-1"]`)).toBeDisabled();
    // a goal for one copy only: valid (S1 has its start and goal; the other copy ends anywhere)
    await stamp(page, two, [3, 0], true);
    await expect(page.locator('#slideValid')).toHaveAttribute('data-valid', '1');
    const t = await engineCall<{ placed: { piece: string; goal: boolean }[] }>(
      page,
      'sliding.tray',
      { tray },
    );
    expect(t.placed.filter((c) => c.piece === two && !c.goal)).toHaveLength(2);
    // the right click takes off the copy under it, not the other
    await boardClick(page, false, [2, 0], 'right');
    await expect(page.locator(`#sgStartParts [data-sp="${two}"] .n`)).toHaveText('1/2');
    // the 3D view: two trays and the four copies
    await expect.poll(async () => (await attr(page, '#vp', 'data-tray')).split(' ').length).toBe(6);
    // solved: S2's other copy starts on 2 or 3; any copy may end on the goal
    await toSolver(page);
    await runButton(page, 'start');
    await runEnded(page, 'finished');
    expect(Number(await attr(page, '#leftS', 'data-assemblies'))).toBe(2);
    expect(Number(await attr(page, '#leftS', 'data-solutions'))).toBeGreaterThan(0);
  } finally {
    await a.close();
  }
});

test('a piece taken out of the puzzle takes its starts and goals off the board', async () => {
  test.setTimeout(120_000);
  const a = await launch();
  const page = a.page;
  try {
    // a 4 by 1 board, two unit pieces, each with a start; S1 with a goal too
    await newDocument(page, 'sliding');
    await page.click('#btnNewBoard');
    await settled(page);
    for (const [d, n] of [
      [0, 2],
      [1, 5],
    ] as const) {
      for (let i = 0; i < n; i++) {
        await page.click(`#sizeSteppers [data-step="${String(d)}"] [data-sd="-1"]`);
        await settled(page);
      }
    }
    const tray = await idOf(page, 'B1');
    const one = await piece(page, [[0, 0]]);
    const two = await piece(page, [[0, 0]]);
    await page.keyboard.press('Control+2');
    await pzSettled(page);
    await boardProblem(page, tray);
    await page.click('#pzAll');
    await pzSettled(page);
    await stamp(page, one, [0, 0]);
    await stamp(page, one, [3, 0], true);
    await stamp(page, two, [1, 0]);
    const placed = async (): Promise<string[]> =>
      (
        await engineCall<{ placed: { piece: string; goal: boolean }[] }>(page, 'sliding.tray', {
          tray,
        })
      ).placed.map((c) => `${c.piece}${c.goal ? ' goal' : ''}`);
    expect((await placed()).sort()).toEqual([one, `${one} goal`, two].sort());

    // the − of S1's only copy: out of the puzzle, its start and goal off both boards
    await page.click(`#pzUsed [data-u="${one}"] [data-d="-1"]`);
    await pzSettled(page);
    await expect(page.locator(`#pzUsed [data-u="${one}"]`)).toHaveCount(0);
    expect(await placed()).toEqual([two]);
    // one undo step brings both back
    await page.keyboard.press('Control+z');
    await pzSettled(page);
    await expect(page.locator(`#pzUsed [data-u="${one}"]`)).toHaveCount(1);
    expect((await placed()).sort()).toEqual([one, `${one} goal`, two].sort());
    // Remove from puzzle (Del) does the same
    await page.click(`#pzUsed [data-u="${two}"] b`);
    await expect(page.locator('#pzSel')).toHaveAttribute('data-shape', two);
    await page.keyboard.press('Delete');
    await pzSettled(page);
    await expect(page.locator(`#pzUsed [data-u="${two}"]`)).toHaveCount(0);
    expect((await placed()).sort()).toEqual([one, `${one} goal`].sort());
  } finally {
    await a.close();
  }
});

test('problems on one board: a copy has starts and goals of its own; an edited board takes both along', async () => {
  test.setTimeout(120_000);
  const a = await launch();
  const page = a.page;
  try {
    // a 4 by 1 board and a unit piece: P1 starts it on the left, its goal on the right
    await newDocument(page, 'sliding');
    await page.click('#btnNewBoard');
    await settled(page);
    for (const [d, n] of [
      [0, 2],
      [1, 5],
    ] as const) {
      for (let i = 0; i < n; i++) {
        await page.click(`#sizeSteppers [data-step="${String(d)}"] [data-sd="-1"]`);
        await settled(page);
      }
    }
    const tray = await idOf(page, 'B1');
    const one = await piece(page, [[0, 0]]);
    await page.keyboard.press('Control+2');
    await pzSettled(page);
    await boardProblem(page, tray);
    await page.click('#pzAll');
    await pzSettled(page);
    await stamp(page, one, [0, 0]);
    await stamp(page, one, [3, 0], true);
    const first = await currentProblem(page);
    const trayOf = (problem: string): Promise<Tray> =>
      engineCall<Tray>(page, 'sliding.tray', { tray, problem });
    const was = await trayOf(first);
    expect(was.starts).toEqual([one, null, null, null]);
    expect(was.goals).toEqual([null, null, null, one]);

    // its copy, on the same board, begins as it is; moved there, P1 stays
    await page.click(`#pzProblems .row[data-id="${first}"] [data-a="dup"]`);
    await pzSettled(page);
    const second = await currentProblem(page);
    expect(second).not.toBe(first);
    expect((await problemGet(page, second)).result).toBe(tray);
    expect(await trayOf(second)).toEqual(was);
    await stamp(page, one, [1, 0]);
    await stamp(page, one, [2, 0], true);
    expect((await trayOf(second)).starts).toEqual([null, one, null, null]);
    expect((await trayOf(second)).goals).toEqual([null, null, one, null]);
    expect(await trayOf(first)).toEqual(was);
    // the right click and the clone are the shown problem's too
    await boardClick(page, true, [2, 0], 'right');
    expect((await trayOf(second)).goals).toEqual([null, null, null, null]);
    expect(await trayOf(first)).toEqual(was);
    // each problem shown has its own in the grids
    const goals = page.locator(`#sgGoalParts [data-sp="${one}"] .n`);
    await expect(goals).toHaveText('0/1');
    await page.click(`#pzProblems .row[data-id="${first}"] .chip`);
    await pzSettled(page);
    await expect(goals).toHaveText('1/1');
    await page.click(`#pzProblems .row[data-id="${second}"] .chip`);
    await pzSettled(page);
    await expect(goals).toHaveText('0/1');
    await stamp(page, one, [2, 0], true);

    // the board's right cell made a wall: P1's goal there goes (and is
    // said), its start and all of P2's stay
    await page.keyboard.press('Control+1');
    await settled(page);
    await selectShape(page, tray);
    await page.click('#toolStrip [data-t="erase"]');
    await clickCell(page, [3, 0, 0]);
    await expect(page.locator('#notice .cb')).toContainText(
      'The board changed under S1: the starts and goals that lost a cell were removed.',
    );
    await page.click('#notice [data-x="ok"]');
    const p1 = await trayOf(first);
    expect(p1.starts).toEqual([one, null, null, null]);
    expect(p1.goals).toEqual([null, null, null, null]);
    const p2 = await trayOf(second);
    expect(p2.starts).toEqual([null, one, null, null]);
    expect(p2.goals).toEqual([null, null, one, null]);
  } finally {
    await a.close();
  }
});

test('More options: Start cloned to Goal and back, asked first when the target has pieces; a board cleared', async () => {
  test.setTimeout(120_000);
  const a = await launch();
  const page = a.page;
  try {
    await newDocument(page, 'sliding');
    await page.click('#btnNewBoard');
    await settled(page);
    const tray = await idOf(page, 'B1');
    const one = await piece(page, [[0, 0]]);
    await page.keyboard.press('Control+2');
    await pzSettled(page);
    await boardProblem(page, tray);
    await page.click('#pzAll');
    await pzSettled(page);
    const tr = (): Promise<Tray> => engineCall<Tray>(page, 'sliding.tray', { tray });
    const clone = async (key: 'goal' | 'start' | 'clearGoal' | 'clearStart'): Promise<void> => {
      await page.click('#pzMore');
      await page.click(`#pop [data-k="${key}"]`);
      await expect(page.locator('#pop')).toBeHidden();
    };

    // an empty Goal: cloned without a question
    await stamp(page, one, [0, 0]);
    await clone('goal');
    await expect(page.locator('#confirm')).toHaveCount(0);
    await expect.poll(async () => (await tr()).goals).toEqual((await tr()).starts);
    expect((await tr()).goals.filter((g) => g === one)).toHaveLength(1);

    // the goal moved; Goal to Start asks, as Start has a piece: Cancel keeps it
    await stamp(page, one, [2, 0], true);
    const before = (await tr()).starts;
    await clone('start');
    await expect(page.locator('#confirm')).toContainText('Pieces were found on the start board');
    await page.click('#confirm [data-x="cancel"]');
    await expect(page.locator('#confirm')).toHaveCount(0);
    expect((await tr()).starts).toEqual(before);
    // the action: Start is the Goal now; one undo step puts it back
    await clone('start');
    await page.click('#confirm [data-x="ok"]');
    await pzSettled(page);
    await expect.poll(async () => (await tr()).starts).toEqual((await tr()).goals);
    await page.keyboard.press('Control+z');
    await pzSettled(page);
    await expect.poll(async () => (await tr()).starts).toEqual(before);

    // Clear Goal position board: asked, the goals off, the starts kept; then off
    await clone('clearGoal');
    await expect(page.locator('#confirm')).toContainText(
      'Every piece will be taken off the goal board',
    );
    await page.click('#confirm [data-x="ok"]');
    await pzSettled(page);
    await expect.poll(async () => (await tr()).goals.every((g) => g === null)).toBe(true);
    expect((await tr()).starts).toEqual(before);
    await page.click('#pzMore');
    await expect(page.locator('#pop [data-k="clearGoal"]')).toBeDisabled();
    await expect(page.locator('#pop [data-k="clearStart"]')).toBeEnabled();
    await page.keyboard.press('Escape');
    await page.keyboard.press('Control+z');
    await pzSettled(page);
    await expect.poll(async () => (await tr()).goals.filter((g) => g === one)).toHaveLength(1);
  } finally {
    await a.close();
  }
});

test('reference screenshots: a board drawn, its Start and goal, its two trays, the walls in the player', async () => {
  test.setTimeout(120_000);
  const a = await launch();
  const page = a.page;
  try {
    await openFixture(page, 'test_sliding_solver.xmpuzzle');
    const tray = await idOf(page, 'B1');
    await selectShape(page, tray);
    await page.mouse.move(2, 2);
    await settle(page);
    await expect(page.locator('#garea')).toHaveScreenshot('sliding-board.png');
    await page.keyboard.press('Control+2');
    await pzSettled(page);
    await expect(page.locator('#vp')).toHaveAttribute('data-tray', /^(\S+ ){12}\S+$/);
    await page.click(`#sgStartParts [data-sp="${await idOf(page, 'S1')}"]`);
    await page.mouse.move(2, 2);
    await settle(page);
    await expect(page.locator('#rightP')).toHaveScreenshot('sliding-start-goal.png');
    await expect(page.locator('#vp')).toHaveScreenshot('sliding-trays.png');
    await toSolver(page);
    await runButton(page, 'start');
    await runEnded(page, 'finished');
    await expect(page.locator('#splayer')).toHaveAttribute('data-ready', '1');
    await expect.poll(async () => Number(await attr(page, '#vp', 'data-walls'))).toBeGreaterThan(0);
    await page.mouse.move(2, 2);
    await settle(page);
    await expect(page.locator('#vp')).toHaveScreenshot('sliding-walls.png');
  } finally {
    await a.close();
  }
});

/** Types a size into an axis's grid size field and waits until the engine has it. */
async function sizeTo(page: Page, shape: string, axis: number, n: number): Promise<void> {
  const field = page.locator(`#sizeSteppers [data-step="${String(axis)}"] input`);
  await field.fill(String(n));
  await field.press('Enter');
  await expect.poll(async () => (await shapeGet(page, shape)).shape.size[axis]).toBe(n);
  await settled(page);
}

test('Focus 2D editor: the tip on a grid of 20 or more; one focus for Shapes and Puzzle, kept across the tabs; the problems in a rail', async () => {
  test.setTimeout(120_000);
  const a = await launch();
  const page = a.page;
  const stage = page.locator('#stage');
  const tip = page.locator('#gridTip');
  const shapesBtn = page.locator('#btnF2D');
  const puzzleBtn = page.locator('#pzF2D');
  const pzTip = page.locator('#pzGridTip');
  const toTab = async (key: string, tab: string): Promise<void> => {
    await page.keyboard.press(`Control+${key}`);
    await expect(stage).toHaveAttribute('data-tab', tab);
    if (tab === 'puzzle') {
      await pzSettled(page);
    }
  };
  try {
    await openFixture(page, 'test_sliding_solver.xmpuzzle');
    const tray = await idOf(page, 'B1');
    await selectShape(page, tray);
    const [x, y] = (await shapeGet(page, tray)).shape.size;
    expect(x).toBeLessThan(20);
    expect(y).toBeLessThan(20);
    await expect(tip).toBeHidden();

    // 20 across: the tip; 19 by 19: none; 20 up: the tip again
    await sizeTo(page, tray, 0, 20);
    // the board of a solved problem resized: its solutions went
    await continueDropped(page);
    await expect(tip).toBeVisible();
    await expect(tip).toHaveText("Tip: Use 'Focus 2D editor' to increase the grid view size");
    await sizeTo(page, tray, 0, 19);
    await sizeTo(page, tray, 1, 19);
    await expect(tip).toBeHidden();
    await sizeTo(page, tray, 1, 20);
    await expect(tip).toBeVisible();

    // the focus on Shapes: the tip goes, the button shows pressed
    await shapesBtn.click();
    await expect(stage).toHaveClass(/\bf2d\b/);
    await expect(shapesBtn).toHaveClass(/\bact\b/);
    await expect(tip).toBeHidden();

    // the same focus on Puzzle: Start and Goal side by side
    await toTab('2', 'puzzle');
    await expect(stage).toHaveClass(/\bf2d\b/);
    await expect(puzzleBtn).toHaveClass(/\bact\b/);
    await expect(page.locator('#pzSlide')).toHaveCSS('display', 'grid');
    await expect(pzTip).toBeHidden();
    // the Problems card a rail, as the Shapes card: a chip per problem, New adds one and shows it
    const rail = page.locator('#leftP > .crail');
    const first = await currentProblem(page);
    await expect(page.locator('#pzProblems')).toBeHidden();
    await expect(rail.locator('.chip')).toHaveText(['P1']);
    await expect(rail.locator('.chip[aria-pressed="true"]')).toHaveText('P1');
    await rail.locator('[data-a="new"]').click();
    await expect(rail.locator('.chip')).toHaveText(['P1', 'P2']);
    await expect(rail.locator('.chip[aria-pressed="true"]')).toHaveText('P2');
    expect(await currentProblem(page)).not.toBe(first);
    await rail.locator('.chip', { hasText: 'P1' }).click();
    await expect(page.locator('#leftP')).toHaveAttribute('data-problem', first);
    await expect(rail.locator('.chip[aria-pressed="true"]')).toHaveText('P1');
    await expect(stage).toHaveClass(/\bf2d\b/);
    // the Solver has no 2D editor; back on Shapes the focus is still on
    await toSolver(page);
    await expect(stage).not.toHaveClass(/\bf2d\b/);
    await toTab('1', 'entities');
    await expect(stage).toHaveClass(/\bf2d\b/);
    await expect(shapesBtn).toHaveClass(/\bact\b/);

    // pressed again on Shapes: off on both tabs, the tip back
    await shapesBtn.click();
    await expect(stage).not.toHaveClass(/\bf2d\b/);
    await expect(shapesBtn).not.toHaveClass(/\bact\b/);
    await expect(tip).toBeVisible();
    await toTab('2', 'puzzle');
    await expect(stage).not.toHaveClass(/\bf2d\b/);
    await expect(puzzleBtn).not.toHaveClass(/\bact\b/);
    await expect(page.locator('#pzSlide')).toHaveCSS('flex-direction', 'column');
    await expect(pzTip).toBeVisible();
    await expect(pzTip).toHaveText(await tip.innerText());

    // turned on in Puzzle: on in Shapes too
    await puzzleBtn.click();
    await expect(stage).toHaveClass(/\bf2d\b/);
    await expect(puzzleBtn).toHaveClass(/\bact\b/);
    await toTab('1', 'entities');
    await expect(stage).toHaveClass(/\bf2d\b/);
    await expect(shapesBtn).toHaveClass(/\bact\b/);
    await expect(tip).toBeHidden();

    // turned off in Puzzle: off in Shapes too
    await toTab('2', 'puzzle');
    await puzzleBtn.click();
    await expect(stage).not.toHaveClass(/\bf2d\b/);
    await toTab('1', 'entities');
    await expect(stage).not.toHaveClass(/\bf2d\b/);
    await expect(shapesBtn).not.toHaveClass(/\bact\b/);
    await expect(tip).toBeVisible();

    // a board under 20 both ways: no tip on Puzzle either
    await sizeTo(page, tray, 1, 19);
    await toTab('2', 'puzzle');
    await expect(pzTip).toBeHidden();
  } finally {
    await a.close();
  }
});

test('Labels: the names in the pieces scene and on Start and Goal; the 2D focus shows the pieces alone', async () => {
  test.setTimeout(120_000);
  const a = await launch();
  const page = a.page;
  try {
    await openFixture(page, 'test_sliding_solver.xmpuzzle');
    const tray = await idOf(page, 'B1');
    const placed = await engineCall<{ placed: { piece: string; goal: boolean }[] }>(
      page,
      'sliding.tray',
      { tray },
    );
    const named = placed.placed.find((c) => !c.goal)?.piece ?? '';
    expect(named).not.toBe('');
    const label = (await shapes(page)).find((s) => s.id === named)?.label ?? '';
    await engineCall(page, 'shape.rename', { shape: named, name: 'Red car' });
    await page.keyboard.press('Control+2');
    await pzSettled(page);
    const lab = page.locator(`#pzScene .pzbox[data-shape="${named}"] .pzlab`).first();
    const startNames = page.locator('#sgStartGrid .names text');
    const goalNames = page.locator('#sgGoalGrid .names text');

    // both on to begin with: "S2 – Red car" in the scene, "Red car" on each grid's copy
    await expect(lab).toContainText(`${label} – Red car`);
    await expect(startNames.filter({ hasText: 'Red car' })).toHaveCount(
      placed.placed.filter((c) => c.piece === named && !c.goal).length,
    );
    await expect(goalNames.filter({ hasText: 'Red car' })).toHaveCount(
      placed.placed.filter((c) => c.piece === named && c.goal).length,
    );
    await expect(page.locator('#sgStartGrid .names rect')).toHaveCount(await startNames.count());

    // each off on its own
    await display(page, 'pieceNames');
    await expect(lab).not.toContainText('Red car');
    await expect(lab).toContainText(label);
    await expect(startNames.filter({ hasText: 'Red car' })).not.toHaveCount(0);
    await display(page, 'gridNames');
    await expect(startNames).toHaveCount(0);
    await expect(goalNames).toHaveCount(0);
    await display(page, 'pieceNames');
    await expect(lab).toContainText(`${label} – Red car`);
    await expect(startNames).toHaveCount(0);
    await display(page, 'gridNames');
    await expect(startNames.filter({ hasText: 'Red car' })).not.toHaveCount(0);

    // the 2D focus: no trays in the view, the pieces over all of it
    await expect(page.locator('#trayTags span')).toHaveText(['START', 'GOAL']);
    await page.click('#pzF2D');
    await expect(page.locator('#stage')).toHaveClass(/\bf2d\b/);
    await expect(page.locator('#trayTags span')).toHaveCount(0);
    await expect(lab).toBeVisible();
    await page.click('#pzF2D');
    await expect(page.locator('#trayTags span')).toHaveText(['START', 'GOAL']);
  } finally {
    await a.close();
  }
});

test('the Boards list: above Shapes with + New Board, four and a half rows before it scrolls', async () => {
  const a = await launch();
  const page = a.page;
  try {
    // other grids have no Boards list
    await newDocument(page, 'bricks');
    await expect(page.locator('#boardsSec')).toBeHidden();
    await newDocument(page, 'sliding');
    const sec = page.locator('#boardsSec');
    const boards = page.locator('#boardList');
    await expect(sec).toBeVisible();
    await expect(sec.locator('#btnNewBoard')).toBeVisible();
    await expect(page.locator('#boardCount')).toHaveText('0');
    // the boards in their list, the pieces in Shapes
    await piece(page, [[0, 0]]);
    const scrolls = (): Promise<boolean> =>
      boards.evaluate((el) => el.scrollHeight > el.clientHeight + 1);
    for (let i = 1; i <= 5; i++) {
      await page.click('#btnNewBoard');
      await expect(page.locator('#boardList .row')).toHaveCount(i);
      await settled(page);
      await expect(page.locator('#boardCount')).toHaveText(String(i));
      // four rows fit; the fifth shows half a row, and the list scrolls
      expect(await scrolls()).toBe(i === 5);
    }
    await expect(page.locator('#shapeList .row')).toHaveCount(1);
    await expect(page.locator('#shapeCount')).toHaveText('1');
    const rowH = await page
      .locator('#boardList .row')
      .first()
      .evaluate((el) => (el as HTMLElement).offsetHeight);
    const listH = await boards.evaluate((el) => el.clientHeight);
    expect(Math.abs(listH - (6 + 4.5 * rowH))).toBeLessThanOrEqual(1);
  } finally {
    await a.close();
  }
});

test('the crash recovery journal writes a sliding search as it runs, never pausing it; its copy reopens paused; Pause stays paused', async () => {
  test.setTimeout(120_000);
  const { dir, log } = tmpLog();
  // a journal every second: each writes the search's save copy (the solve as
  // of its last finished move) while the search goes on, with no save point
  // and no pause (SLIDE-RESUME-PAUSE-PLAN stage 4)
  const a = await launch({ callLog: log, autosave: 1 });
  const page = a.page;
  try {
    // the fifteen with two tiles swapped: one start, searched far longer than the test
    await openFixture(page, 'sliding/slide_swapped_fifteen.xmpuzzle');
    await toSolver(page);
    await page.click('#slvMode [data-m="dis"]');
    await expect(page.locator('#slvMode .mcard[data-m="dis"]')).toHaveClass(/on/);
    await solverSettled(page);
    await runButton(page, 'start');
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    await expect(page.locator('#slvDetails')).toContainText(
      /moves deep\. Scanned .+ arrangements\./,
      {
        timeout: 20_000,
      },
    );
    const deep = async (): Promise<number> =>
      Number(/(\d+) moves deep/.exec((await page.locator('#slvDetails').textContent()) ?? '')?.[1]);
    await expect(page.locator('#leftS')).toHaveAttribute('data-autosaved', '1', {
      timeout: 30_000,
    });
    const before = await deep();
    expect(before).toBeGreaterThan(0);
    // save after save, the search gets deeper: none of them holds it back
    await expect(page.locator('#leftS')).toHaveAttribute('data-autosaved', /^([3-9]|\d\d+)$/, {
      timeout: 60_000,
    });
    await expect.poll(deep, { timeout: 30_000 }).toBeGreaterThan(before);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    await expect(page.locator('#slvActivity')).toHaveText(/^Search active/);
    // nothing stopped it for a save: no save point, no pause, nothing carried on
    const stops = (): string[] =>
      readCallLog(log)
        .map((c) => c.method)
        .filter((m) =>
          ['solve.savePoint', 'solve.pause', 'solve.pauseAtLevelEnd', 'solve.continue'].includes(m),
        );
    expect(stops()).toEqual([]);
    // the copy reopens as the solve paused at a move it had finished (not
    // deeper than the search is now), its start still to search
    const copy = openInEngine(join(a.userData, '__rescue.xmpuzzle'));
    const held = copy.problems.find((p) => p.state === 'solving');
    expect(held).toBeDefined();
    expect(held?.searchDepth).toBeGreaterThan(0);
    expect(held?.searchDepth).toBeLessThanOrEqual(await deep());

    // the user's Pause: paused, the start not searched through
    await runButton(page, 'pause');
    await runEnded(page, 'paused');
    await expect(page.locator('#slvActivity')).toHaveText('Search paused');
    await expect(page.locator('#slvPct')).toHaveText('0.0%');
    // paused, the Details line says it as it did while the search ran, and
    // the note of the move's work the pause kept when it cut one short
    await expect(page.locator('#slvDetails')).toContainText(
      /^\S+ moves deep\. Scanned .+ arrangements\.( Move \S+’s work so far is kept: .+\.)?$/,
    );
    const sp = await shownProblem(page);
    await expect(page.locator(`#slvProbs .row[data-id="${sp}"] .st`)).toHaveText('paused');
    expect(
      await engineCall<{ state: string }>(page, 'solve.status', { problem: sp }),
    ).toMatchObject({ state: 'paused' });
    expect(stops()).toEqual(['solve.pause']);
    expect(readCallLog(log).filter(counted)).toEqual([]);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('optimized paths: asked about before a solve, the full search offered when they find none', async () => {
  test.setTimeout(120_000);
  const { dir, log } = tmpLog();
  const a = await launch({ callLog: log });
  const page = a.page;
  try {
    // a fixed 2x2 block in a corner gives the 4x4 board a grid of 2; units
    // a and b swap along the bottom row only by b waiting in the pocket
    // above its second cell, which is off the grid
    await newDocument(page, 'sliding');
    const cells = (c: [number, number][]) => c.map(([x, y]) => [x, y, 0]);
    const block = (await engineCall<{ shape: string }>(page, 'shape.create', { size: [2, 2, 1] }))
      .shape;
    await engineCall(page, 'shape.setCells', {
      shape: block,
      tool: 'fixed',
      cells: cells([
        [0, 0],
        [1, 0],
        [0, 1],
        [1, 1],
      ]),
    });
    const units: string[] = [];
    for (let k = 0; k < 2; k++) {
      const u = (await engineCall<{ shape: string }>(page, 'shape.create', { size: [1, 1, 1] }))
        .shape;
      await engineCall(page, 'shape.setCells', { shape: u, tool: 'fixed', cells: cells([[0, 0]]) });
      units.push(u);
    }
    const tray = (
      await engineCall<{ shape: string }>(page, 'sliding.addStartGoal', { size: [4, 4] })
    ).shape;
    await engineCall(page, 'shape.setCells', {
      shape: tray,
      tool: 'erase',
      cells: cells([
        [0, 1],
        [2, 1],
        [3, 1],
        [0, 2],
        [1, 2],
        [0, 3],
        [1, 3],
      ]),
    });
    const p = (await engineCall<{ problem: string }>(page, 'problem.create')).problem;
    await engineCall(page, 'problem.setResult', { problem: p, shape: tray });
    const [ua, ub] = units;
    const stamps: [string, [number, number], [number, number]][] = [
      [block, [2, 3], [2, 3]],
      [ua ?? '', [0, 0], [1, 0]],
      [ub ?? '', [1, 0], [0, 0]],
    ];
    for (const [piece, start, goal] of stamps) {
      for (const [at, isGoal] of [
        [start, false],
        [goal, true],
      ] as const) {
        await engineCall(page, 'sliding.place', {
          tray,
          problem: p,
          piece,
          at,
          goal: isGoal,
        });
      }
    }

    await toSolver(page);
    expect(await shownProblem(page)).toBe(p);
    await page.click('#slvOptHead');
    // the switch, off, before Relaxed puzzle, the last before the Solver type
    const sw = page.locator('#slvOpts [data-o="optimizedPaths"]');
    await expect(sw).toHaveAttribute('aria-checked', 'false');
    const order = await page
      .locator('#slvOpts .switch[data-o]')
      .evaluateAll((els) => els.map((e) => (e as HTMLElement).dataset.o));
    expect(order.slice(-2)).toEqual(['optimizedPaths', 'relaxed']);
    const note = page.locator(`#slvProbs .row[data-id="${p}"] .st`);

    // Solve asks; with optimized paths there is no solution, and the full
    // search offered in its place finds the four moves
    await runButton(page, 'start');
    const ask = page.locator('#searchType');
    await expect(ask.locator('h3')).toHaveText('Choose Search Type');
    await expect(ask).toContainText('This board fits a 2-cell grid');
    await expect(ask).toContainText('Automatically use optimized paths');
    await page.click('#searchType [data-x="optimized"]');
    const none = page.locator('#optimizedNoPath');
    await expect(none).toContainText('2-cell grid, none reaches the goal');
    await page.click('#optimizedNoPath [data-x="full"]');
    await runEnded(page, 'finished');
    await expect(note).toHaveText('4 moves');
    const found = (): Promise<{ slideGrid: number; solutions: number | null }> =>
      engineCall(page, 'problem.get', { problem: p });
    expect(await found()).toMatchObject({ slideGrid: 0, solutions: 1 });

    // canceled, nothing is solved
    await runButton(page, 'start');
    await expect(ask).toBeVisible();
    await page.keyboard.press('Escape');
    await expect(ask).toHaveCount(0);
    await solverSettled(page);
    expect((await found()).solutions).toBe(1);
    // and so with its Cancel button, the first
    await runButton(page, 'start');
    await expect(ask.locator('[data-x]').first()).toHaveAttribute('data-x', 'cancel');
    await page.click('#searchType [data-x="cancel"]');
    await expect(ask).toHaveCount(0);
    await solverSettled(page);
    expect((await found()).solutions).toBe(1);

    // with the switch on, Solve does not ask; the switch is stored
    await sw.click();
    await expect(sw).toHaveAttribute('aria-checked', 'true');
    await solverSettled(page);
    await runButton(page, 'start');
    await expect(none).toBeVisible();
    await expect(ask).toHaveCount(0);
    await page.click('#optimizedNoPath [data-x="ok"]');
    await runEnded(page, 'finished');
    await expect(note).toHaveText('no solution (optimized)');
    expect(await found()).toMatchObject({ slideGrid: 2, solutions: 0 });
    const stored = await engineCall<{ solverSettings: { optimizedPaths?: boolean } }>(
      page,
      'problem.get',
      { problem: p },
    );
    expect(stored.solverSettings.optimizedPaths).toBe(true);
    const bad = readCallLog(log).filter(counted);
    expect(bad).toEqual([]);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a search paused in v1.8.1: Continue asks first, Abort then Solve searches from both ends', async () => {
  test.setTimeout(120_000);
  const { dir, log } = tmpLog();
  const a = await launch({ callLog: log });
  const page = a.page;
  try {
    // tests/data/slide_paused_by_v1.8.1: a board paused by release v1.8.1's
    // engine with nested slides on a grid, and the search it saved from the
    // start alone, put in this app's cache folder
    const paused = resolve(ORIGINALS, '../slide_paused_by_v1.8.1');
    const name = 'slide-cafc026be534476e';
    const { slideFolder } = await engineCall<{ slideFolder: string }>(page, 'settings.get');
    const saved = join(slideFolder, name);
    const open = async (): Promise<string> => {
      mkdirSync(slideFolder, { recursive: true });
      cpSync(join(paused, name), saved, { recursive: true });
      // a copy of the file as v1.8.1 wrote it: opened, it is saved with its shapes' uids
      await openFixture(page, copyOf(paused, 'cup_and_blocks.xmpuzzle', dir));
      await toSolver(page);
      await solverSettled(page);
      return shownProblem(page);
    };
    const found = (p: string): Promise<{ slideGrid: number; solutions: number | null }> =>
      engineCall(page, 'problem.get', { problem: p });
    const calls = (): string[] => readCallLog(log).map((c) => c.method);
    const ask = page.locator('#fromStartAlone');

    // the box Automatically use optimized paths is off in the file: the
    // grid the problem keeps says the paused solve used them
    let p = await open();
    await expect(page.locator('#slvOpts [data-o="optimizedPaths"]')).toHaveAttribute(
      'aria-checked',
      'false',
    );
    await runButton(page, 'continue');
    await expect(ask).toContainText('paused in an earlier version');
    await expect(ask).toContainText('likely very close to its end');
    expect(
      await ask
        .locator('[data-x]')
        .evaluateAll((els) => els.map((e) => (e as HTMLElement).dataset.x)),
    ).toEqual(['cancel', 'continue']);
    await expect(ask).toContainText('press Cancel, then Abort and Solve');
    // dismissed: still paused, the saved search kept
    await page.keyboard.press('Escape');
    await expect(ask).toHaveCount(0);
    await solverSettled(page);
    expect(await found(p)).toMatchObject({ solutions: 0 });
    expect(existsSync(saved)).toBe(true);
    expect(calls()).not.toContain('solve.continue');
    expect(calls()).not.toContain('solve.start');
    // canceled: the same
    await runButton(page, 'continue');
    await page.click('#fromStartAlone [data-x="cancel"]');
    await expect(ask).toHaveCount(0);
    await solverSettled(page);
    expect(existsSync(saved)).toBe(true);
    expect(calls()).not.toContain('solve.continue');

    // Abort, then Solve: a new search on the grid, the saved one thrown away
    await runButton(page, 'abort');
    await confirm(page, /^Abort the solve\?$/, true);
    await solverSettled(page);
    // unsolved again: no solution count (the folder stays until Solve replaces it)
    expect(await found(p)).toMatchObject({ solutions: null });
    expect(existsSync(saved)).toBe(true);
    // (Solve after an Abort here asks nothing of the search it left: Saved
    // Search Found is not asked, the search type is)
    await runButton(page, 'start');
    await page.click('#searchType [data-x="optimized"]');
    await expect(page.locator('#dropSaved')).toHaveCount(0);
    await runEnded(page, 'finished');
    await expect(page.locator(`#slvProbs .row[data-id="${p}"] .st`)).toHaveText(
      '3 moves (optimized)',
    );
    expect(await found(p)).toMatchObject({ slideGrid: 3, solutions: 1 });
    expect(existsSync(saved)).toBe(false);
    expect(calls()).toContain('solve.abort');
    expect(calls()).toContain('solve.start');
    expect(calls()).not.toContain('solve.continue');

    // Continue: the saved search carried on to its end, with the question of
    // a search saved from the start alone; this board has no relaxed puzzle
    // (sliding.gridAdvice), so Relaxed puzzle is grayed and nothing asks
    // about it
    p = await open();
    await page.click('#slvOptHead');
    const grid = await engineCall<{ relaxed: boolean; relaxedWhy: string | null }>(
      page,
      'sliding.gridAdvice',
      { problem: p },
    );
    expect(grid.relaxed).toBe(false);
    expect(grid.relaxedWhy).not.toBeNull();
    const relaxed = page.locator('#slvOpts [data-o="relaxed"]');
    await expect(relaxed).toHaveAttribute('aria-checked', 'false');
    await expect(relaxed).toHaveClass(/\boff\b/);
    await runButton(page, 'continue');
    await page.click('#fromStartAlone [data-x="continue"]');
    await runEnded(page, 'finished');
    await expect(page.locator('#switchRelaxed')).toHaveCount(0);
    await expect(page.locator(`#slvProbs .row[data-id="${p}"] .st`)).toHaveText(
      '3 moves (optimized)',
    );
    expect(await found(p)).toMatchObject({ slideGrid: 3, solutions: 1 });
    expect(existsSync(saved)).toBe(false);
    expect(calls()).toContain('solve.continue');
    expect(readCallLog(log).filter(counted)).toEqual([]);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a full search paused at its disk stop, carried on as the relaxed puzzle: Cache Disk Full as rows, its room read again at Continue, one question, the switch, the deletion', async () => {
  test.setTimeout(180_000);
  const { dir, log } = tmpLog();
  const a = await launch({ callLog: log });
  const page = a.page;
  try {
    // docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, stage 6, on the heart that has
    // the relaxed puzzle (the contract's sliding_carried_on_as_relaxed): a
    // full search with optimized paths, paused out of disk once both ends
    // have a move (budgets of a few hundred bytes, as the contract finds them)
    const { slideFolder } = await engineCall<{ slideFolder: string }>(page, 'settings.get');
    await openFixture(page, 'sliding/slide_relaxed_heart.xmpuzzle');
    await toSolver(page);
    await page.click('#slvMode [data-m="dis"]');
    await expect(page.locator('#slvMode .mcard[data-m="dis"]')).toHaveClass(/on/);
    await page.click('#slvOptHead');
    const box = (o: string) => page.locator(`#slvOpts [data-o="${o}"]`);
    await box('nestedSlides').click();
    await expect(box('nestedSlides')).toHaveAttribute('aria-checked', 'true');
    await solverSettled(page);
    const p = await shownProblem(page);
    // Continue with the type changed to Relaxed: the switch from every level
    const switched = {
      disassemble: true,
      sliding: {
        nestedSlides: true,
        optimizedPaths: true,
        relaxed: true,
        newestOnly: true,
        windowFromSaved: true,
        freeDisk: true,
      },
    };
    type Advice = {
      savedAs: string;
      carryOn: string;
      carry: {
        from: [number, number];
        room: number;
        roomWhy: string | null;
        freeDisk: { helps: boolean } | null;
      } | null;
    };
    /** The note's message box at a run's end, answered (a disk stop asks Cache Disk Full). */
    const answerNote = async (): Promise<string> => {
      const box = page.locator('#notice, #diskFull');
      await expect(box).toHaveCount(1);
      // Cache Disk Full's way to leave the solve paused is Pause
      const pause = box.locator('[data-x="stop"]');
      if ((await pause.count()) > 0) {
        await expect(pause).toHaveText('Pause');
      }
      const text = (await box.locator('.cb').textContent()) ?? '';
      await box.locator('[data-x="ok"], [data-x="stop"]').click();
      await expect(box).toHaveCount(0);
      return text;
    };
    let advice: Advice | null = null;
    for (const budget of [3.5e-7, 3e-7, 4e-7, 2.5e-7, 4.5e-7]) {
      await engineCall(page, 'settings.set', { slideDiskGB: budget, searchMemoryGB: 1e-9 });
      await runButton(page, 'start');
      await page.click('#searchType [data-x="optimized"]');
      await runEnded(page, 'paused');
      await answerNote();
      advice = await engineCall<Advice>(page, 'sliding.resumeAdvice', {
        problem: p,
        options: switched,
      });
      if (advice.carryOn !== 'none') {
        break;
      }
      // merely paused: Abort throws it all away, as ever
      await runButton(page, 'abort');
      await expect(page.locator('#confirm')).toContainText('throw away all of it');
      await confirm(page, /^Abort the solve\?$/, true);
      await solverSettled(page);
    }
    expect(advice).toMatchObject({ savedAs: 'full', carryOn: 'relaxed' });
    const from = advice?.carry?.from ?? [0, 0];
    expect(advice?.carry?.freeDisk?.helps).toBe(false);
    const saved = readdirSync(slideFolder).filter((n) => n.startsWith('slide-'));
    expect(saved).toHaveLength(1);
    const stop = await engineCall<{ slideDiskStop: { freeDiskRelaxed: unknown } | null }>(
      page,
      'solve.status',
      { problem: p },
    );

    // the Cache Manager lists the paused full search (beside the crash
    // recovery copy of the options changed, once it is written)
    await menu(page, 'cacheFiles');
    const files = page.locator('#cacheFiles');
    const searches = files.locator('.cf-row', { hasText: 'sliding' });
    await expect(searches).toHaveCount(1);
    await expect(searches).toContainText('Paused sliding solve of slide_relaxed_heart.xmpuzzle');
    await files.locator('[data-x="close"]').click();
    await expect(files).toHaveCount(0);

    // Relaxed puzzle ticked, stored with the problem
    await box('relaxed').click();
    await expect(box('relaxed')).toHaveAttribute('aria-checked', 'true');
    await solverSettled(page);
    const stored = await engineCall<{ solverSettings: { relaxed?: boolean } }>(
      page,
      'problem.get',
      { problem: p },
    );
    expect(stored.solverSettings.relaxed).toBe(true);
    const full = page.locator('#diskFull');
    const ask = page.locator('#switchRelaxed');
    const move = String(from[0] + from[1]);
    const relaxedButton = full.locator('[data-x="freeDiskRelaxed"]');
    const relaxedRow = full.locator('.dlg-row', {
      has: page.locator('[data-x="freeDiskRelaxed"]'),
    });
    expect(stop.slideDiskStop?.freeDiskRelaxed).not.toBeNull();
    // Continue of the solve paused at its disk stop: Cache Disk Full, each
    // button a row with its description beside it, the ways on first; the
    // switches' room read again (sliding.resumeAdvice), grayed with the room
    // they lack under the disk limit set
    await runButton(page, 'continue');
    await expect(full.locator('h3')).toHaveText('Cache Disk Full');
    await expect(full.locator('.dlg-row > .btn')).toHaveText([
      'Free Disk and Continue',
      'Free Disk and Continue as Relaxed',
      'Continue',
      'Cancel',
    ]);
    await expect(relaxedButton).toBeDisabled();
    await expect(relaxedButton).toHaveAttribute('title', /^Needs about .* more disk$/);
    await expect(relaxedRow.locator('.dlg-desc > p').first()).toContainText(
      'Not possible now: it needs about',
    );
    // More info… opens the details in place, the dialog staying open
    const details = relaxedRow.locator('.dlg-details');
    await expect(details).toBeHidden();
    await relaxedRow.locator('.dlg-more').click();
    await expect(details).toBeVisible();
    await expect(details).toContainText(
      `which goes on from move ${move} as the relaxed puzzle keeping only the newest moves, needs about`,
    );
    await expect(relaxedRow.locator('.dlg-more')).toHaveAttribute('aria-expanded', 'true');
    await relaxedRow.locator('.dlg-more').click();
    await expect(details).toBeHidden();
    await full.locator('[data-x="cancel"]').click();
    await expect(full).toHaveCount(0);
    await expect(ask).toHaveCount(0);
    expect(readCallLog(log).map((c) => c.method)).not.toContain('solve.continue');

    // the disk the search may use set to its automatic share: Continue reads
    // the room again, and the switch as the relaxed puzzle has it (the stop's
    // own offer, worked out at the stop, said it had not)
    await engineCall(page, 'settings.set', { slideDiskGB: 0 });
    await runButton(page, 'continue');
    await expect(full.locator('h3')).toHaveText('Cache Disk Full');
    await expect(relaxedButton).toBeEnabled();
    await expect(full.locator('[data-x="freeDisk"]')).toBeEnabled();
    await expect(relaxedRow.locator('.dlg-desc > p').first()).not.toContainText('Not possible');
    await expect(relaxedRow.locator('.dlg-details')).toContainText(
      `goes on from move ${move} keeping only the newest moves, as the relaxed puzzle`,
    );
    await expect(relaxedRow.locator('.dlg-details')).toContainText(
      'The saved search is deleted by itself once the new search has made its first move at each end',
    );
    // carried on as the relaxed puzzle's, with no second question (Continue
    // asks one at most): the search made, the saved search deleted by it
    // once no longer needed, flashed and told in the note
    await relaxedButton.click();
    await expect(full).toHaveCount(0);
    await runEnded(page, 'finished');
    await expect(ask).toHaveCount(0);
    await expect(box('relaxed')).toHaveAttribute('aria-checked', 'true');
    await expect(page.locator('#stText')).toContainText(
      'The search that kept every level is no longer needed: deleted,',
    );
    const note = await answerNote();
    expect(note).toContain(
      `${join(slideFolder, saved[0] ?? '')}) is no longer needed and was deleted.`,
    );
    const status = await engineCall<{
      note: string;
      progress: {
        slideCarriedFrom: [number, number] | null;
        slideFreed: { folder: string; bytes: number } | null;
      };
    }>(page, 'solve.status', { problem: p });
    expect(status.progress.slideCarriedFrom).toEqual(from);
    expect(status.progress.slideFreed?.folder).toBe(join(slideFolder, saved[0] ?? ''));
    await expect(page.locator(`#slvProbs .row[data-id="${p}"] .st`)).toHaveText(
      '3 moves (optimized)',
    );
    expect(readdirSync(slideFolder).filter((n) => n.startsWith('slide-'))).toEqual([]);
    // the Cache Manager's list: the old search's row gone
    const titles = await page.evaluate(() =>
      window.slApp.cacheItems().then((items) => (items ?? []).map((i) => i.title)),
    );
    expect(titles.filter((t) => t.includes('sliding'))).toEqual([]);
    expect(readCallLog(log).map((c) => c.method)).toContain('solve.continue');
    expect(readCallLog(log).filter(counted)).toEqual([]);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a paused search whose saved search is deleted: Continue becomes Solve', async () => {
  test.setTimeout(120_000);
  const { dir, log } = tmpLog();
  const a = await launch({ callLog: log });
  const page = a.page;
  try {
    // the board paused by v1.8.1 (its one start waiting), with and without
    // its saved search in this app's cache folder
    const paused = resolve(ORIGINALS, '../slide_paused_by_v1.8.1');
    const name = 'slide-cafc026be534476e';
    const { slideFolder } = await engineCall<{ slideFolder: string }>(page, 'settings.get');
    const saved = join(slideFolder, name);
    const open = async (keep: boolean): Promise<string> => {
      rmSync(saved, { recursive: true, force: true });
      if (keep) {
        mkdirSync(slideFolder, { recursive: true });
        cpSync(join(paused, name), saved, { recursive: true });
      }
      // a copy of the file as v1.8.1 wrote it: opened, it is saved with its shapes' uids
      await openFixture(page, copyOf(paused, 'cup_and_blocks.xmpuzzle', dir));
      await toSolver(page);
      await solverSettled(page);
      return shownProblem(page);
    };
    const run = page.locator('#leftS #slvRun');
    const startsOver = async (): Promise<void> => {
      await expect(run.locator('[data-r="start"]')).toHaveText('Solve');
      await expect(run.locator('[data-r="continue"]')).toHaveCount(0);
      // the paused state is still the solve's: Abort throws it away
      await expect(run.locator('[data-r="abort"]')).toBeEnabled();
      await expect(page.locator('#slvActivity')).toHaveText(
        'Search aborted. Previous search progress was deleted.',
      );
      // paused no more in the problems list
      await expect(
        page.locator(`#slvProbs .row[data-id="${await shownProblem(page)}"] .st`),
      ).toHaveCount(0);
    };

    // the saved search there: Continue carries it on
    let p = await open(true);
    await expect(run.locator('[data-r="continue"]')).toHaveText('Continue');
    await expect(run.locator('[data-r="start"]')).toHaveCount(0);
    await expect(page.locator('#slvActivity')).toHaveText('Search paused');
    await expect(page.locator(`#slvProbs .row[data-id="${p}"] .st`)).toHaveText('paused');

    // deleted (as the cache's Delete does, which tells the window): Solve
    rmSync(saved, { recursive: true, force: true });
    await page.evaluate(() => window.dispatchEvent(new Event('sl:cache-deleted')));
    await startsOver();

    // a file opened with its saved search gone shows Solve at once, and
    // Solve searches from the beginning to the end
    p = await open(false);
    await startsOver();
    await runButton(page, 'start');
    await page.click('#searchType [data-x="optimized"]');
    await runEnded(page, 'finished');
    await expect(page.locator(`#slvProbs .row[data-id="${p}"] .st`)).toHaveText(
      '3 moves (optimized)',
    );
    const calls = readCallLog(log).map((c) => c.method);
    expect(calls).toContain('solve.start');
    expect(calls).not.toContain('solve.continue');
    expect(readCallLog(log).filter(counted)).toEqual([]);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

/** The note's message box at a run's end, answered (a disk stop may ask Cache Disk Full: Pause). */
async function answerNote(page: Page): Promise<string> {
  const box = page.locator('#notice, #diskFull');
  await expect(box).toHaveCount(1);
  const text = (await box.locator('.cb').textContent()) ?? '';
  await box.locator('[data-x="ok"], [data-x="stop"]').click();
  await expect(box).toHaveCount(0);
  return text;
}

/**
 * The heart that has the relaxed puzzle (slide_relaxed_heart), its search
 * with Allow Nested Slides solved as the search type chosen at Solve and
 * paused out of disk at its first move (a disk budget of a byte, set back
 * to the automatic share after): the problem, and the saved search's
 * folder.
 */
async function pausedHeart(
  page: Page,
  type: 'full' | 'optimized' | 'relaxed',
): Promise<{ p: string; folder: string }> {
  const { slideFolder } = await engineCall<{ slideFolder: string }>(page, 'settings.get');
  await openFixture(page, 'sliding/slide_relaxed_heart.xmpuzzle');
  await toSolver(page);
  await page.click('#slvMode [data-m="dis"]');
  await expect(page.locator('#slvMode .mcard[data-m="dis"]')).toHaveClass(/on/);
  await page.click('#slvOptHead');
  const nested = page.locator('#slvOpts [data-o="nestedSlides"]');
  await nested.click();
  await expect(nested).toHaveAttribute('aria-checked', 'true');
  await solverSettled(page);
  const p = await shownProblem(page);
  await engineCall(page, 'settings.set', { slideDiskGB: 1e-9, searchMemoryGB: 1e-9 });
  await runButton(page, 'start');
  await page.click(`#searchType [data-x="${type}"]`);
  await runEnded(page, 'paused');
  await answerNote(page);
  await engineCall(page, 'settings.set', { slideDiskGB: 0 });
  const saved = readdirSync(slideFolder).filter((n) => n.startsWith('slide-'));
  expect(saved).toHaveLength(1);
  return { p, folder: join(slideFolder, saved[0] ?? '') };
}

test('a Relaxed search paused, its Relaxed puzzle box ticked off, then Allow Nested Slides: Continue offers Saved Search Found, Continue as Relaxed sets the boxes and carries it on', async () => {
  test.setTimeout(120_000);
  const { dir, log } = tmpLog();
  const a = await launch({ callLog: log });
  const page = a.page;
  try {
    const { p, folder } = await pausedHeart(page, 'relaxed');
    const box = (o: string) => page.locator(`#slvOpts [data-o="${o}"]`);
    // Relaxed chosen at Solve: the problem's box
    await expect(box('relaxed')).toHaveAttribute('aria-checked', 'true');
    await box('relaxed').click();
    await expect(box('relaxed')).toHaveAttribute('aria-checked', 'false');
    await solverSettled(page);
    const calls = (): string[] => readCallLog(log).map((c) => c.method);
    const ask = page.locator('#resumeSaved');
    await runButton(page, 'continue');
    await expect(ask.locator('h3')).toHaveText('Saved Search Found');
    await expect(ask).toContainText('This problem’s paused search was found: Relaxed, ');
    await expect(ask).toContainText(
      'The Solver tab’s options are set for another search (Relaxed puzzle off), so Continue can’t carry it on as they are.',
    );
    await expect(ask).toContainText(
      'Continue as Relaxed carries it on from where it is and sets the options to match it.',
    );
    await expect(ask).toContainText('Start Over throws it away');
    await expect(ask).not.toContainText('set them as they were');
    expect(
      await ask
        .locator('[data-x]')
        .evaluateAll((els) => els.map((e) => (e as HTMLElement).dataset.x)),
    ).toEqual(['cancel', 'startOver', 'continue']);
    await expect(ask.locator('[data-x="continue"]')).toHaveText('Continue as Relaxed');
    await expect(ask.locator('[data-x="continue"]')).toBeFocused();
    await expect(ask.locator('[data-x="startOver"]')).toHaveClass(/danger/);
    // its storage, disk and folder behind Details
    const details = ask.locator('.dlg-details');
    await expect(details).toBeHidden();
    await ask.locator('.dlg-more').click();
    await expect(details).toBeVisible();
    await expect(details).toContainText(folder);
    await expect(details).toContainText(/^It (keeps|is being)/);
    // canceled: still paused, nothing carried on, the box as it was
    await ask.locator('[data-x="cancel"]').click();
    await expect(ask).toHaveCount(0);
    await solverSettled(page);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'paused');
    await expect(box('relaxed')).toHaveAttribute('aria-checked', 'false');
    expect(calls()).not.toContain('solve.continue');
    expect(existsSync(folder)).toBe(true);

    // Allow Nested Slides off as well: both told, both set back
    await box('nestedSlides').click();
    await expect(box('nestedSlides')).toHaveAttribute('aria-checked', 'false');
    await solverSettled(page);
    await runButton(page, 'continue');
    await expect(ask).toContainText(
      'set for another search (Allow Nested Slides off, Relaxed puzzle off)',
    );
    // Continue as Relaxed: the boxes set to match (flashed), the saved
    // search carried on to the end (the engine refuses a Continue with
    // other options)
    await ask.locator('[data-x="continue"]').click();
    await expect(ask).toHaveCount(0);
    await expect(page.locator('#stText')).toContainText(
      'Solver tab’s options set to match the saved search: Allow Nested Slides on, Relaxed puzzle on',
    );
    await runEnded(page, 'finished');
    await expect(box('nestedSlides')).toHaveAttribute('aria-checked', 'true');
    await expect(box('relaxed')).toHaveAttribute('aria-checked', 'true');
    const stored = await engineCall<{
      solutions: number | null;
      solverSettings: { nestedSlides?: boolean; relaxed?: boolean };
    }>(page, 'problem.get', { problem: p });
    expect(stored.solverSettings).toMatchObject({ nestedSlides: true, relaxed: true });
    expect(stored.solutions).toBe(1);
    expect(calls().filter((m) => m === 'solve.continue')).toHaveLength(1);
    expect(calls().filter((m) => m === 'solve.start')).toHaveLength(1);
    expect(readCallLog(log).filter(counted)).toEqual([]);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a full search paused, optimized paths ticked: Continue as Full Search offered, Start Over solves anew; Solve warns of the saved search of a copy not paused, Cancel keeps it', async () => {
  test.setTimeout(120_000);
  const { dir, log } = tmpLog();
  const a = await launch({ callLog: log });
  const page = a.page;
  try {
    const { p, folder } = await pausedHeart(page, 'full');
    const paths = page.locator('#slvOpts [data-o="optimizedPaths"]');
    await paths.click();
    await expect(paths).toHaveAttribute('aria-checked', 'true');
    await solverSettled(page);
    const ask = page.locator('#resumeSaved');
    await runButton(page, 'continue');
    await expect(ask).toContainText('This problem’s paused search was found: Full Search');
    await expect(ask).toContainText(
      'set for another search (Automatically use optimized paths on)',
    );
    await expect(ask.locator('[data-x="continue"]')).toHaveText('Continue as Full Search');
    // Start Over: the saved search thrown away, solved anew with the boxes
    // as they are (optimized paths: no question)
    await ask.locator('[data-x="startOver"]').click();
    await expect(ask).toHaveCount(0);
    await expect(page.locator('#searchType')).toHaveCount(0);
    await runEnded(page, 'finished');
    await expect(paths).toHaveAttribute('aria-checked', 'true');
    await expect(page.locator(`#slvProbs .row[data-id="${p}"] .st`)).toHaveText(
      '3 moves (optimized)',
    );
    expect(existsSync(folder)).toBe(false);
    expect(readCallLog(log).map((c) => c.method)).not.toContain('solve.continue');

    // paused again, then the puzzle opened afresh (a copy saved before the
    // pause): its problem is not paused, and Solve would throw the saved
    // search away
    await engineCall(page, 'settings.set', { slideDiskGB: 1e-9, searchMemoryGB: 1e-9 });
    await runButton(page, 'start');
    await runEnded(page, 'paused');
    await answerNote(page);
    await engineCall(page, 'settings.set', { slideDiskGB: 0 });
    const { slideFolder } = await engineCall<{ slideFolder: string }>(page, 'settings.get');
    const saved = (): string[] => readdirSync(slideFolder).filter((n) => n.startsWith('slide-'));
    expect(saved()).toHaveLength(1);
    await openFixture(page, 'sliding/slide_relaxed_heart.xmpuzzle');
    await toSolver(page);
    await page.click('#slvMode [data-m="dis"]');
    await solverSettled(page);
    const warn = page.locator('#dropSaved');
    await runButton(page, 'start');
    await expect(warn.locator('h3')).toHaveText('Saved Search Found');
    await expect(warn).toContainText(
      'A saved search of this problem was found in the cache folder, but this copy of the puzzle holds no paused solve to carry it on: Solve would throw it away.',
    );
    await expect(warn.locator('[data-x="cancel"]')).toBeFocused();
    await warn.locator('.dlg-more').click();
    await expect(warn.locator('.dlg-details')).toContainText(join(slideFolder, saved()[0] ?? ''));
    await expect(warn.locator('.dlg-details')).toContainText(/^It takes .* of disk\./);
    // canceled: nothing solved, the saved search kept
    await warn.locator('[data-x="cancel"]').click();
    await expect(warn).toHaveCount(0);
    await solverSettled(page);
    await expect(page.locator('#searchType')).toHaveCount(0);
    expect(saved()).toHaveLength(1);
    // Start Over: then the search type, and a new search
    await runButton(page, 'start');
    await warn.locator('[data-x="startOver"]').click();
    await page.click('#searchType [data-x="optimized"]');
    await runEnded(page, 'finished');
    expect(saved()).toEqual([]);
    expect(readCallLog(log).filter(counted)).toEqual([]);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('Performance Analysis: the moves’ times and the estimates while a sliding solve runs and is paused', async () => {
  test.setTimeout(120_000);
  const { dir, log } = tmpLog();
  const a = await launch({ callLog: log });
  const page = a.page;
  try {
    // the fifteen with two tiles swapped: one start, searched far longer than the test
    await openFixture(page, 'sliding/slide_swapped_fifteen.xmpuzzle');
    await toSolver(page);
    await page.click('#slvMode [data-m="dis"]');
    await expect(page.locator('#slvMode .mcard[data-m="dis"]')).toHaveClass(/on/);
    await solverSettled(page);
    await runButton(page, 'start');
    // under the empty card, once the moves take measurable time: the move
    // searched, the move under way, then every fifth move to come
    const perf = page.locator('#slvSel #slvPerf');
    await expect(perf.locator('b').first()).toHaveText('Performance Analysis');
    await expect(perf.locator('tbody tr').first()).toBeVisible({ timeout: 30_000 });
    await expect(perf).toContainText(
      /^Performance AnalysisEach move takes about \d+\.\d\d× as long as the one before\./,
    );
    await expect(perf.locator('th').nth(2)).toHaveText('Remaining');
    // the rows read together (the panel follows each progress)
    // (a line of the part of the move that visits nothing, when one runs, is
    // not a move's row)
    const shown = await perf.evaluate((el) =>
      [...el.querySelectorAll<HTMLElement>('tbody tr:not(.slv-perf-phase)')].map((r) => ({
        cls: r.className,
        depth: Number(r.dataset.depth),
        cells: [...r.querySelectorAll('td')].map((td) => td.textContent),
      })),
    );
    const [done, now, ...ahead] = shown;
    const deep = done?.depth ?? 0;
    expect(done?.cls).toBe('slv-perf-done');
    expect(done?.cells[2]).toBe('Complete');
    expect(now?.cls).toMatch(/^slv-perf-now/);
    expect(now?.depth).toBe(deep + 1);
    const depths = ahead.map((r) => r.depth);
    expect(depths[0]).toBe((Math.floor((deep + 1) / 5) + 1) * 5);
    expect(depths.at(-1)).toBe((Math.floor(deep / 5) + 11) * 5);
    expect(depths.every((d, i) => i === 0 || d === (depths[i - 1] ?? 0) + 5)).toBe(true);
    // the move under way counts on between progress reports
    const nowRow = perf.locator('tr.slv-perf-now');
    const ran = await nowRow.locator('td').nth(1).textContent();
    await expect(nowRow.locator('td').nth(1)).not.toHaveText(ran ?? '', { timeout: 5_000 });
    // the card that scrolls is kept as the panel follows: its scroll stays
    await page.locator('#slvSel > .slv-nav').evaluate((el) => {
      el.dataset.kept = '1';
    });
    // worked out again as the search goes deeper
    await expect(perf.locator('tr.slv-perf-done')).not.toHaveAttribute('data-depth', String(deep), {
      timeout: 30_000,
    });
    await expect(page.locator('#slvSel > .slv-nav')).toHaveAttribute('data-kept', '1');

    // paused: kept, counted from when it is continued, and in the file
    await runButton(page, 'pause');
    await runEnded(page, 'paused');
    await expect(perf.locator('th').nth(2)).toHaveText('Once continued');
    const sp = await shownProblem(page);
    const detail = await engineCall<{ slideForecast: { depth: number; levelMs: number[] } | null }>(
      page,
      'problem.get',
      { problem: sp },
    );
    expect(detail.slideForecast?.levelMs.length).toBe(detail.slideForecast?.depth);
    const saved = await engineCall<{ data: string }>(page, 'document.saveBytes');
    const xml = Buffer.from(saved.data, 'base64').toString('latin1');
    expect(xml).toMatch(/ slideLevelMs="\d+( \d+)*"/);

    // the same paused solve as a version that kept no times saved it:
    // opened, its moves searched are there without times; carried on, the
    // estimates start once two moves have been timed
    const old = join(dir, 'no-times.xmpuzzle');
    writeFileSync(old, xml.replace(/ slideLevelMs="[^"]*"/, ''), 'latin1');
    await openPath(page, old);
    await toSolver(page);
    await expect(perf).toContainText(
      new RegExp(
        `Searched ${String(detail.slideForecast?.depth)} moves deep\\. No times were kept for moves 1 to ${String(detail.slideForecast?.depth)}\\.`,
      ),
    );
    await expect(perf).toContainText('Estimates start once two moves in a row have been timed.');
    await expect(perf.locator('table')).toHaveCount(0);
    await runButton(page, 'continue');
    await expect(perf.locator('tbody tr').first()).toBeVisible({ timeout: 60_000 });
    await expect(perf).toContainText(
      `No times were kept for moves 1 to ${String(detail.slideForecast?.depth)}.`,
    );
    await runButton(page, 'pause');
    await runEnded(page, 'paused');

    // thrown away with the solve
    await runButton(page, 'abort');
    await page.locator('#confirm [data-x="ok"]').click();
    await runEnded(page, 'idle');
    await expect(perf).toHaveCount(0);
    const bad = readCallLog(log).filter(counted);
    expect(bad).toEqual([]);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

// The page again (View ▸ Reload in development): the engine and its runs go on.
async function reloadToSolver(page: Page): Promise<void> {
  await page.reload();
  await expect(page.locator('#stage')).toHaveAttribute('data-engine', 'running');
  await page.keyboard.press('Control+3');
  await expect(page.locator('#stage')).toHaveAttribute('data-tab', 'solver');
}

test('a reload of the page while a sliding search runs: the new page takes the run up, the journal carries it on as it ran, and Continue with other search options offers it as it was', async () => {
  test.setTimeout(240_000);
  const { dir, log } = tmpLog();
  const a = await launch({ callLog: log, autosave: 1 });
  const page = a.page;
  try {
    // the fifteen with two tiles swapped: one start, searched far longer than the test
    await openFixture(page, 'sliding/slide_swapped_fifteen.xmpuzzle');
    await toSolver(page);
    await page.click('#slvMode [data-m="dis"]');
    await expect(page.locator('#slvMode .mcard[data-m="dis"]')).toHaveClass(/on/);
    await solverSettled(page);
    // a limit of the page's own (no stored option of the problem): the card
    // of the page that follows shows the default again
    await page.click('#slvOptHead');
    const limit = page.locator('#slvOpts [data-step="keepAtMost"] input');
    await limit.fill('7');
    await limit.press('Tab');
    await runButton(page, 'start');
    await expect(page.locator('#leftS')).toHaveAttribute('data-autosaved', /^[1-9]/, {
      timeout: 30_000,
    });
    const sp = await shownProblem(page);
    const { slideFolder } = await engineCall<{ slideFolder: string }>(page, 'settings.get');
    // the searches saved in the cache folder: one, while the run goes on as
    // the search it is (made at the end of the move after the journal's
    // copy, which never stops the search)
    const searches = (): string[] =>
      existsSync(slideFolder)
        ? readdirSync(slideFolder).filter(
            (n) => n.startsWith('slide-') && statSync(join(slideFolder, n)).isDirectory(),
          )
        : [];
    await expect.poll(() => searches().length, { timeout: 30_000 }).toBe(1);
    const depth = async (): Promise<number> =>
      (
        await engineCall<{ progress: { slideForecast: { depth: number } | null } }>(
          page,
          'solve.status',
          { problem: sp },
        )
      ).progress.slideForecast?.depth ?? 0;
    const before = await depth();

    await reloadToSolver(page);
    // taken up: shown running, Pause offered and Continue not, the pictures of the search drawn
    await expect(page.locator('#leftS')).toHaveAttribute('data-problem', sp);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    await expect(page.locator('#leftS [data-r="pause"]')).toBeEnabled();
    await expect(page.locator('#leftS [data-r="continue"]')).toBeDisabled();
    await expect(page.locator('#slvActivity')).toHaveText(/^Search active/);
    await expect(page.locator('#vp')).toHaveAttribute('data-solution-layer', 'preview', {
      timeout: 20_000,
    });
    // the card shows the default limit again: the page kept nothing of the run
    await expect(limit).toHaveValue('100');
    // the journal of the new page: saves, and the search carried on (without
    // options: the engine carries it on as it ran) is the same search
    await expect(page.locator('#leftS')).toHaveAttribute('data-autosaved', /^([2-9]|\d\d+)$/, {
      timeout: 60_000,
    });
    expect(searches()).toHaveLength(1);
    await expect.poll(depth, { timeout: 30_000 }).toBeGreaterThanOrEqual(before);
    expect(readCallLog(log).filter(counted)).toEqual([]);

    // paused, and its search options changed: Continue would be another
    // search, from the first move. Saved Search Found says so and offers to
    // carry the saved search on as it was; canceled, it is as it was
    await runButton(page, 'pause');
    await runEnded(page, 'paused');
    if (!(await limit.isVisible())) {
      await page.click('#slvOptHead');
    }
    const nested = page.locator('#slvOpts [data-o="nestedSlides"]');
    const was = (await nested.getAttribute('aria-checked')) ?? '';
    const now = was === 'true' ? 'off' : 'on';
    await nested.click();
    await expect(nested).toHaveAttribute('aria-checked', was === 'true' ? 'false' : 'true');
    await solverSettled(page);
    await runButton(page, 'continue');
    const ask = page.locator('#resumeSaved');
    await expect(ask).toContainText('This problem’s paused search was found: Full Search');
    await expect(ask).toContainText(`set for another search (Allow Nested Slides ${now})`);
    await expect(ask).not.toContainText('set them as they were');
    await ask.locator('[data-x="cancel"]').click();
    await expect(ask).toHaveCount(0);
    await solverSettled(page);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'paused');
    await expect(nested).toHaveAttribute('aria-checked', was === 'true' ? 'false' : 'true');
    expect(searches()).toHaveLength(1);
    // Continue as Full Search: the box set back, carried on, the same search
    await runButton(page, 'continue');
    await ask.locator('[data-x="continue"]').click();
    await expect(ask).toHaveCount(0);
    await expect(nested).toHaveAttribute('aria-checked', was);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling', {
      timeout: 15_000,
    });
    await expect(page.locator('#leftS')).toHaveAttribute('data-autosaved', /^[1-9]/, {
      timeout: 60_000,
    });
    expect(searches()).toHaveLength(1);

    await runButton(page, 'pause');
    await runEnded(page, 'paused');
    // (a Pause that meets the run paused for one of the journal's saves, a
    // second apart here, is refused and the save leaves the solve paused)
    expect(
      readCallLog(log).filter(
        (c) => counted(c) && !(c.method === 'solve.pause' && c.errc === 'invalid_state'),
      ),
    ).toEqual([]);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a reload while the run of a problem that is not the one shown goes on: the journal carries it on as it ran, whatever the card shows', async () => {
  test.setTimeout(240_000);
  const { dir, log } = tmpLog();
  const a = await launch({ callLog: log, autosave: 1 });
  const page = a.page;
  try {
    await openFixture(page, 'sliding/slide_swapped_fifteen.xmpuzzle');
    await toSolver(page);
    const sp = await shownProblem(page);
    // a problem before it in the list: the one the page that follows shows
    const first = (await engineCall<{ problem: string }>(page, 'problem.create')).problem;
    await engineCall(page, 'problem.move', { problem: first, toIndex: 0 });
    await solverSettled(page);
    await page.click(`#slvProbs .row[data-id="${sp}"]`);
    await expect(page.locator('#leftS')).toHaveAttribute('data-problem', sp);
    await page.click('#slvMode [data-m="dis"]');
    await expect(page.locator('#slvMode .mcard[data-m="dis"]')).toHaveClass(/on/);
    await solverSettled(page);
    // nested slides the other way than the default: stored with the problem
    await page.click('#slvOptHead');
    const nested = page.locator('#slvOpts [data-o="nestedSlides"]');
    const was = await nested.getAttribute('aria-checked');
    await nested.click();
    await expect(nested).toHaveAttribute('aria-checked', was === 'true' ? 'false' : 'true');
    await solverSettled(page);
    await runButton(page, 'start');
    await expect(page.locator('#leftS')).toHaveAttribute('data-autosaved', /^[1-9]/, {
      timeout: 30_000,
    });
    const { slideFolder } = await engineCall<{ slideFolder: string }>(page, 'settings.get');
    const searches = (): string[] =>
      existsSync(slideFolder)
        ? readdirSync(slideFolder).filter(
            (n) => n.startsWith('slide-') && statSync(join(slideFolder, n)).isDirectory(),
          )
        : [];
    // (made at the end of the move after the journal's copy)
    await expect.poll(() => searches().length, { timeout: 30_000 }).toBe(1);

    await reloadToSolver(page);
    await expect(page.locator('#leftS')).toHaveAttribute('data-problem', first);
    // the journal carries the run on, save after save: the same search (the
    // problem shown is another, and the page sends no options: the engine
    // carries a paused solve on with those of its last run)
    await expect(page.locator('#leftS')).toHaveAttribute('data-autosaved', /^([3-9]|\d\d+)$/, {
      timeout: 60_000,
    });
    expect(searches()).toHaveLength(1);

    await page.click(`#slvProbs .row[data-id="${sp}"]`);
    await expect(page.locator('#leftS')).toHaveAttribute('data-problem', sp);
    await runButton(page, 'pause');
    await runEnded(page, 'paused');
    expect(searches()).toHaveLength(1);
    expect(
      readCallLog(log).filter(
        (c) => counted(c) && !(c.method === 'solve.pause' && c.errc === 'invalid_state'),
      ),
    ).toEqual([]);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});
