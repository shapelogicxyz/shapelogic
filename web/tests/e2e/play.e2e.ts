// SPDX-License-Identifier: GPL-3.0-or-later
//
// A sliding puzzle played by hand (decision 0039): the Play tab in the
// rail only for a sliding puzzle; a piece dragged over the board, round a
// corner in one move and never through another piece; the same piece
// dragged again going on with its move; "Solved!" at the goal; Undo and
// Redo beside the board and on Ctrl+Z (the game's, not the document's);
// the moves exported to a file, imported again and played back; a file of
// another board refused; the position saved as the Start and as the Goal;
// with nested slides a piece carrying what is nested in it, and moving
// what it is nested in when pushed into its walls; the game saved with the
// puzzle, offered back when the Play tab is shown, and left out of the
// next save after Start Over; a straight drag past a piece's last stop
// pushing the row ahead, one move for each piece pushed, refused at a
// wall, and not made with Push Rows off.

import { mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { gunzipSync } from 'node:zlib';

import { expect, test } from '@playwright/test';
import type { Page } from '@playwright/test';

import {
  answerDialogs,
  BUILT,
  ENGINE,
  engineCall,
  launch,
  menu,
  newDocument,
  openFixture,
} from './app.ts';
import { drag, expectGame, spaceThrice, STAGE, toPlay } from './play.ts';

test.skip(ENGINE === null || !BUILT, 'needs the release engine and `npm run build`');

interface Board {
  problem: string;
  tray: string;
  one: string;
  two: string;
}

interface Start {
  pieces: { piece: string; at: number[] }[];
  solved: boolean;
}

/**
 * A 3x2 board: a domino along the bottom left, a unit above its left cell
 * whose goal is the top right corner.
 */
async function build(page: Page): Promise<Board> {
  await newDocument(page, 'sliding');
  const made = async (size: number[], cells: number[][]): Promise<string> => {
    const { shape } = await engineCall<{ shape: string }>(page, 'shape.create', { size });
    await engineCall(page, 'shape.setCells', { shape, tool: 'fixed', cells });
    return shape;
  };
  const one = await made([1, 1, 1], [[0, 0, 0]]);
  const two = await made(
    [2, 1, 1],
    [
      [0, 0, 0],
      [1, 0, 0],
    ],
  );
  const tray = (await engineCall<{ shape: string }>(page, 'sliding.addStartGoal', { size: [3, 2] }))
    .shape;
  const { problem } = await engineCall<{ problem: string }>(page, 'problem.create');
  await engineCall(page, 'problem.setResult', { problem, shape: tray });
  await engineCall(page, 'sliding.place', { tray, problem, piece: two, at: [0, 0], goal: false });
  await engineCall(page, 'sliding.place', { tray, problem, piece: one, at: [0, 1], goal: false });
  const last = await engineCall<{ revision: number }>(page, 'sliding.place', {
    tray,
    problem,
    piece: one,
    at: [2, 1],
    goal: true,
  });
  await expect(page.locator('#stage')).toHaveAttribute('data-revision', String(last.revision));
  return { problem, tray, one, two };
}

test('a sliding puzzle is played by hand: drags, the count, Solved!, undo and redo', async () => {
  const a = await launch();
  const page = a.page;
  try {
    // no Play tab until a sliding puzzle is open
    await expect(page.locator('.rbtn[data-tab=play]')).toHaveCount(0);
    const b = await build(page);
    await expect(page.locator('.rbtn[data-tab=play]')).toBeVisible();
    await toPlay(page);
    await expect(page.locator(STAGE)).toHaveAttribute('data-problem', b.problem);
    await expectGame(page, 0, 0, false);
    await expect(page.locator('.pl-piece')).toHaveCount(2);
    await expect(page.locator('.pl-cell')).toHaveCount(6);
    await expect(page.locator('.pl-goal')).toHaveCount(1);
    await expect(page.locator('#plSolved')).toBeHidden();
    await expect(page.locator('#plUndo')).toBeDisabled();
    await expect(page.locator('#plRedo')).toBeDisabled();
    await expect(page.locator('#plReset')).toBeDisabled();
    await expect(page.locator('#plReset')).toHaveText('Reset');
    // Hide Goal Shadows leaves the goal's tint off the floor, Hide Goal Lines its outlines; Show brings each back
    await expect(page.locator('#plShades')).toHaveText('Hide Goal Shadows');
    await expect(page.locator('#plLines')).toHaveText('Hide Goal Lines');
    await expect(page.locator('.pl-goal')).toBeVisible();
    await expect(page.locator('.pl-mark')).toHaveCount(2);
    await page.click('#plShades');
    await expect(page.locator('#plShades')).toHaveText('Show Goal Shadows');
    await expect(page.locator('.pl-goal')).toBeHidden();
    await expect(page.locator('.pl-mark').first()).toBeVisible();
    await page.click('#plLines');
    await expect(page.locator('#plLines')).toHaveText('Show Goal Lines');
    await expect(page.locator('.pl-mark').first()).toBeHidden();
    await page.click('#plShades');
    await expect(page.locator('#plShades')).toHaveText('Hide Goal Shadows');
    await expect(page.locator('.pl-goal')).toBeVisible();
    await expect(page.locator('.pl-mark').first()).toBeHidden();
    await page.click('#plLines');
    await expect(page.locator('#plLines')).toHaveText('Hide Goal Lines');
    await expect(page.locator('.pl-mark').first()).toBeVisible();
    // Hide Grid leaves the lines between the floor's cells off; Show Grid brings them back
    await expect(page.locator('#plGrid')).toHaveText('Hide Grid');
    await expect(page.locator('.pl-grid').first()).toBeVisible();
    await page.click('#plGrid');
    await expect(page.locator('#plGrid')).toHaveText('Show Grid');
    await expect(page.locator('.pl-grid').first()).toBeHidden();
    await page.click('#plGrid');
    await expect(page.locator('#plGrid')).toHaveText('Hide Grid');
    await expect(page.locator('.pl-grid').first()).toBeVisible();
    // Hide Piece Labels leaves the pieces' names off; Show Piece Labels brings them back (these pieces have none)
    await expect(page.locator('#plLabels')).toHaveText('Hide Piece Labels');
    await page.click('#plLabels');
    await expect(page.locator('#plLabels')).toHaveText('Show Piece Labels');
    await expect(page.locator('#playBoard')).toHaveClass(/nolabels/);
    await page.click('#plLabels');
    await expect(page.locator('#plLabels')).toHaveText('Hide Piece Labels');
    await expect(page.locator('#playBoard')).not.toHaveClass(/nolabels/);
    // Simple Pieces draws flat square pieces and tray; 3D Pieces brings the sides back
    await expect(page.locator('#plSimple')).toHaveText('Simple Pieces');
    await page.click('#plSimple');
    await expect(page.locator('#plSimple')).toHaveText('3D Pieces');
    await expect(page.locator('#playBoard')).toHaveClass(/simple/);
    await expect(page.locator('.pl-piece')).toHaveCount(2);
    await expect(page.locator('.pl-piece use')).toHaveCount(0);
    await page.click('#plSimple');
    await expect(page.locator('#plSimple')).toHaveText('Simple Pieces');
    await expect(page.locator('#playBoard')).not.toHaveClass(/simple/);
    // the moves made, beside the board
    await expect(page.locator('#plMoves')).toHaveText('0Moves');
    // the 3D view is out of sight under the board, and the Shapes cards are gone
    await expect(page.locator('#left')).toBeHidden();
    await expect(page.locator('#leftPl')).toBeVisible();

    // the domino cannot go up: the unit is in its way
    await drag(page, '0,0,0', [[0, 1]]);
    await expectGame(page, 0, 0, false);
    await expect(page.locator('.pl-piece[data-at="0,0,0"]')).toHaveCount(1);

    // the unit along the top row and round the corner: one move
    await drag(page, '0,1,0', [
      [2, 0],
      [0, -1],
    ]);
    await expectGame(page, 1, 1, false);
    await expect(page.locator('.pl-piece[data-at="2,0,0"]')).toHaveCount(1);
    await expect(page.locator('#plCount')).toHaveText('1 move');
    await expect(page.locator('#plMoves')).toHaveText('1Move');

    // dragged again straight away, it goes on with its move: still one, and at its goal
    await drag(page, '2,0,0', [[0, 1]]);
    await expectGame(page, 1, 1, true);
    await expect(page.locator('#plSolved')).toBeVisible();
    await expect(page.locator('#plSolved')).toHaveText('Solved! — 1 move');

    // Undo and Redo beside the board
    const revision = await page.locator('#stage').getAttribute('data-revision');
    await page.click('#plUndo');
    await expectGame(page, 1, 0, false);
    await expect(page.locator('.pl-piece[data-at="0,1,0"]')).toHaveCount(1);
    await expect(page.locator('#plSolved')).toBeHidden();
    await expect(page.locator('#plUndo')).toBeDisabled();
    await page.click('#plRedo');
    await expectGame(page, 1, 1, true);
    // Reset puts the pieces back at the Start and keeps the move for Redo
    await page.click('#plReset');
    await expectGame(page, 1, 0, false);
    await expect(page.locator('#plReset')).toBeDisabled();
    await page.click('#plRedo');
    await expectGame(page, 1, 1, true);
    // the keys are the game's here: the document is left alone
    await page.locator('#playBoard').focus();
    await page.keyboard.press('ControlOrMeta+z');
    await expectGame(page, 1, 0, false);
    await page.keyboard.press('ControlOrMeta+Shift+z');
    await expectGame(page, 1, 1, true);
    await page.keyboard.press('ArrowLeft');
    await expectGame(page, 1, 0, false);
    await page.keyboard.press('ArrowRight');
    await expectGame(page, 1, 1, true);
    await expect(page.locator('#stage')).toHaveAttribute('data-revision', revision ?? '');
    const names = await engineCall<{ undo: string[] }>(page, 'edit.history');
    expect(names.undo.at(-1)).toBe('Place goal');

    // another piece is another move; the unit taken off its goal and put back leaves the count
    await drag(page, '0,0,0', [[1, 0]]);
    await expectGame(page, 2, 2, true);
    await drag(page, '2,1,0', [[-1, 0]]);
    await expectGame(page, 3, 3, false);
    await drag(page, '1,1,0', [[1, 0]]);
    await expectGame(page, 2, 2, true);
    await expect(page.locator('#plPos')).toHaveText('Move 2 of 2');

    // a move made after an Undo takes the place of the moves undone
    await page.click('#plUndo');
    await expectGame(page, 2, 1, true);
    await drag(page, '0,0,0', [[1, 0]]);
    await expectGame(page, 2, 2, true);

    // another puzzle type has no Play tab: the Shapes tab is shown
    await newDocument(page, 'bricks');
    await expect(page.locator('.rbtn[data-tab=play]')).toHaveCount(0);
    await expect(page.locator('#stage')).toHaveAttribute('data-tab', 'entities');
  } finally {
    await a.close();
  }
});

test('the moves of a game are exported, imported and played back; the position is saved', async () => {
  const a = await launch();
  const page = a.page;
  const dir = mkdtempSync(join(tmpdir(), 'sl-e2e-play-'));
  const path = join(dir, 'game.slmoves');
  try {
    const b = await build(page);
    await toPlay(page);
    await expect(page.locator('#plExport')).toBeDisabled();
    await drag(page, '0,1,0', [[2, 0]]);
    await drag(page, '0,0,0', [[1, 0]]);
    await expectGame(page, 2, 2, true);

    // the moves as a file
    await answerDialogs(page, { save: path });
    await page.click('#plExport');
    await expect(page.locator(STAGE)).toHaveAttribute('data-exported', '1');
    const file = JSON.parse(readFileSync(path, 'utf8')) as {
      format: string;
      version: number;
      board: { size: number[]; cells: string };
      pieces: unknown[];
      moves: { movers: number[]; by: number[] }[];
    };
    expect(file.format).toBe('shapelogic-moves');
    expect(file.version).toBe(1);
    expect(file.board).toEqual({ size: [3, 2, 1], cells: '111111' });
    expect(file.pieces).toHaveLength(2);
    expect(file.moves.map((m) => m.by)).toEqual([
      [2, 0, 0],
      [1, 0, 0],
    ]);

    // the game begun again, then the file read back: its moves, from the start
    await page.click('#plRestart');
    await page.click('#confirm [data-x="ok"]');
    await expectGame(page, 0, 0, false);
    await page.setInputFiles('#plFile', path);
    await expect(page.locator(STAGE)).toHaveAttribute('data-imported', '1');
    await expectGame(page, 2, 0, false);
    await expect(page.locator('.pl-piece[data-at="0,1,0"]')).toHaveCount(1);
    // played back to the end
    await page.click('#plTransport [data-t="play"]');
    await expectGame(page, 2, 2, true);
    await expect(page.locator(STAGE)).toHaveAttribute('data-playing', 'false');
    await expect(page.locator('#plSolved')).toHaveText('Solved! — 2 moves');
    // the seekbar goes to any move
    await page.locator('#plSeek').fill('1');
    await expectGame(page, 2, 1, true);
    await page.click('#plTransport [data-t="start"]');
    await expectGame(page, 2, 0, false);

    // Space three times at once (play, pause, play): one playback, each move
    // drawn once and in order (cleanup item 6.6: the paused one went on beside
    // the new); a game of eight moves, the first one there and back
    const first = file.moves[0];
    const there = join(dir, 'there.slmoves');
    writeFileSync(
      there,
      JSON.stringify({
        ...file,
        moves: [0, 1, 2, 3, 4, 5, 6, 7].map((i) => ({
          movers: first?.movers,
          by: i % 2 === 0 ? [2, 0, 0] : [-2, 0, 0],
        })),
      }),
    );
    await page.setInputFiles('#plFile', there);
    // the moves made here are replaced, asked first
    await page.click('#confirm [data-x="ok"]');
    await expect(page.locator(STAGE)).toHaveAttribute('data-imported', '2');
    await expectGame(page, 8, 0, false);
    await spaceThrice(page, 8);
    // the game of two moves again
    await page.setInputFiles('#plFile', path);
    // the moves made here are replaced, asked first
    await page.click('#confirm [data-x="ok"]');
    await expect(page.locator(STAGE)).toHaveAttribute('data-imported', '3');
    await expectGame(page, 2, 0, false);

    // a file of another board, and one whose move cannot be made, are refused
    const other = join(dir, 'other.slmoves');
    writeFileSync(other, JSON.stringify({ ...file, board: { size: [2, 3, 1], cells: '111111' } }));
    await page.setInputFiles('#plFile', other);
    await expect(page.locator('#notice')).toContainText('another board');
    await page.click('#notice [data-x="ok"]');
    const blocked = join(dir, 'blocked.slmoves');
    writeFileSync(
      blocked,
      JSON.stringify({ ...file, moves: [{ movers: file.moves[1]?.movers, by: [0, 1, 0] }] }),
    );
    await page.setInputFiles('#plFile', blocked);
    await expect(page.locator('#notice')).toContainText('Move 1 of 1 cannot be made here');
    await page.click('#notice [data-x="ok"]');
    writeFileSync(join(dir, 'text.slmoves'), 'not json');
    await page.setInputFiles('#plFile', join(dir, 'text.slmoves'));
    await expect(page.locator('#notice')).toContainText('not a ShapeLogic moves file');
    await page.click('#notice [data-x="ok"]');
    await expectGame(page, 2, 0, false);

    // the position after the first move saved as the Start: a new game from there
    await page.click('#plTransport [data-t="fwd"]');
    await expectGame(page, 2, 1, true);
    await page.click('#plSaveStart');
    await expectGame(page, 0, 0, true);
    await expect(page.locator('#plSolved')).toHaveText('The Start is the Goal already');
    const start = await engineCall<Start>(page, 'sliding.playStart', { problem: b.problem });
    const unit = start.pieces.find((p) => p.piece === b.one);
    expect(unit?.at).toEqual([2, 1, 0]);
    expect(start.solved).toBe(true);
    const history = await engineCall<{ undo: string[] }>(page, 'edit.history');
    expect(history.undo.at(-1)).toBe('Set start position');

    // the position after another move saved as the Goal: every piece's goal where it is
    await drag(page, '0,0,0', [[1, 0]]);
    await expectGame(page, 1, 1, true);
    await page.click('#plSaveGoal');
    await expect(page.locator('.pl-goal')).toHaveCount(3);
    const tray = await engineCall<{ goals: (string | null)[] }>(page, 'sliding.tray', {
      tray: b.tray,
      problem: b.problem,
    });
    expect(tray.goals).toEqual([null, b.two, b.two, null, null, b.one]);
    // the game goes on: its move is still there
    await expectGame(page, 1, 1, true);
  } finally {
    await a.close();
  }
});

test('with nested slides a piece carries what is nested in it, moves what it is in, or moves alone', async () => {
  const a = await launch();
  const page = a.page;
  try {
    // the Cave with the Smile in its pocket (the nested fixture): the Cave
    // can go right alone, leaving the Smile, or carry it
    await openFixture(page, 'sliding/test_sliding_nested.xmpuzzle');
    const snap = await engineCall<{ problems: { id: string }[] }>(page, 'document.get');
    const problem = snap.problems[0]?.id ?? '';
    await toPlay(page);
    await expect(page.locator('.pl-piece')).toHaveCount(6);
    // their names are written on them
    await expect(page.locator('.pl-name')).toHaveText(['1', '2', '3', '4', 'Cave', 'Smile']);
    await expect(page.locator('#plNote')).toHaveText('');

    // the Smile cannot leave the pocket
    await drag(page, '3,4,0', [[-1, 0]]);
    await drag(page, '3,4,0', [[0, 1]]);
    await expectGame(page, 0, 0, false);
    // without nested slides Shift changes nothing: the Cave goes alone
    await drag(page, '3,3,0', [[1, 0]], { shift: true });
    await expectGame(page, 1, 1, false);
    await expect(page.locator('.pl-piece[data-at="4,3,0"]')).toHaveCount(1);
    await expect(page.locator('.pl-piece[data-at="3,4,0"]')).toHaveCount(1);
    await page.click('#plUndo');
    await expectGame(page, 1, 0, false);

    // nested slides stored with the problem: the game is played by them
    const set = await engineCall<{ revision: number }>(page, 'problem.setSolverSettings', {
      problem,
      settings: { nestedSlides: true },
    });
    await expect(page.locator(STAGE)).toHaveAttribute('data-revision', String(set.revision));
    await expect(page.locator('#plNote')).toContainText('Nested slides');
    // the document changed under the game: its move was made again and is still there
    await expectGame(page, 1, 0, false);

    // the Smile pushed into the Cave's wall takes the Cave along: the Cave's move
    await drag(page, '3,4,0', [[2, 0]]);
    await expectGame(page, 1, 1, false);
    await expect(page.locator('.pl-piece[data-at="5,3,0"]')).toHaveCount(1);
    await expect(page.locator('.pl-piece[data-at="5,4,0"]')).toHaveCount(1);
    await page.click('#plUndo');
    await expectGame(page, 1, 0, false);

    // a plain drag still takes the Cave alone where it can go alone
    await drag(page, '3,3,0', [[2, 0]]);
    await expectGame(page, 1, 1, false);
    await expect(page.locator('.pl-piece[data-at="5,3,0"]')).toHaveCount(1);
    await expect(page.locator('.pl-piece[data-at="3,4,0"]')).toHaveCount(1);
    await page.click('#plUndo');
    await expectGame(page, 1, 0, false);
    // Shift: it carries the Smile, and the two are one move
    await drag(page, '3,3,0', [[2, 0]], { shift: true });
    await expectGame(page, 1, 1, false);
    await expect(page.locator('.pl-piece[data-at="5,3,0"]')).toHaveCount(1);
    await expect(page.locator('.pl-piece[data-at="5,4,0"]')).toHaveCount(1);
    // the Cave alone again is another move, the group's own again goes on with it
    await drag(page, '5,3,0', [[1, 0]]);
    await expectGame(page, 2, 2, false);
    await expect(page.locator('.pl-piece[data-at="5,4,0"]')).toHaveCount(1);
  } finally {
    await a.close();
  }
});

test('Show Goal Image opens the board with each piece on its goal in a window of its own', async () => {
  const a = await launch();
  const page = a.page;
  try {
    await build(page);
    await toPlay(page);
    await expect(page.locator('#plGoalWin')).toHaveText('Show Goal Image');
    await expect(page.locator('#plGoalWin')).toBeEnabled();
    const opened = a.app.waitForEvent('window');
    await page.click('#plGoalWin');
    const goal = await opened;
    await expect(goal).toHaveTitle(/^Goal: P1/);
    await expect(goal.locator('img')).toBeVisible();
    // the drawing, an image: only the piece with a goal, standing on it, its styles written in
    const src = (await goal.locator('img').getAttribute('src')) ?? '';
    const svg = Buffer.from(src.replace(/^data:image\/svg\+xml;base64,/, ''), 'base64').toString();
    expect(svg).toMatch(/^<svg /);
    const pieces = [...svg.matchAll(/<g data-i="\d+"[^>]*data-at="([^"]+)"/g)].map((m) => m[1]);
    expect(pieces).toEqual(['2,1,0']);
    // drawn where the board draws its goal's cell (the piece is one cell: its
    // group's corner is the cell's lower left, y down)
    const at = /<g data-i="\d+"[^>]*translate\(([-\d.]+)px,\s*([-\d.]+)px\)/.exec(svg);
    const cell = await page.locator('#playBoard .pl-goal[data-at="2,1,0"]').evaluate((r) => ({
      x: Number(r.getAttribute('x')),
      y: Number(r.getAttribute('y')),
      sc: Number(r.closest('svg')?.dataset.cell),
    }));
    expect(Number(at?.[1])).toBeCloseTo(cell.x, 1);
    expect(Number(at?.[2])).toBeCloseTo(cell.y + cell.sc, 1);
    expect(svg).not.toContain('class=');
    expect(svg).not.toContain('<script');
    // the window goes with the app's: the menus still act on the app window
    expect(a.app.windows()).toHaveLength(2);
  } finally {
    await a.close();
  }
});

test('File ▸ Save keeps the game; it is offered back on the Play tab, or left out after Start Over', async () => {
  const dir = mkdtempSync(join(tmpdir(), 'sl-e2e-play-save-'));
  const file = join(dir, 'played.xmpuzzle');
  const a = await launch();
  const page = a.page;
  const stage = page.locator('#stage');
  const plays = (): string[] =>
    [
      ...gunzipSync(readFileSync(file))
        .toString('utf8')
        .matchAll(/<play( [^>]*)?>([^<]*)<\/play>/g),
    ].map((m) => `${m[1] ?? ''}|${m[2] ?? ''}`);
  // File ▸ Save, waited for: a save has a revision of its own
  const save = async (): Promise<void> => {
    const before = await stage.getAttribute('data-revision');
    await menu(page, 'save');
    await expect(stage).not.toHaveAttribute('data-revision', before ?? '');
    await expect(stage).toHaveAttribute('data-dirty', '0');
  };
  // the file opened again, from another tab: no question until Play is shown
  const reopen = async (): Promise<void> => {
    await page.click('.rbtn[data-tab=puzzle]');
    const before = await stage.getAttribute('data-generation');
    const dirty = (await stage.getAttribute('data-dirty')) === '1';
    await answerDialogs(page, { open: file });
    await menu(page, 'open');
    if (dirty) {
      await page.click('#discard [data-x="drop"]');
    }
    await expect(stage).not.toHaveAttribute('data-generation', before ?? '');
    await expect(stage).toHaveAttribute('data-dirty', '0');
  };
  try {
    await build(page);
    await toPlay(page);
    // the unit to its goal, then the domino along
    await drag(page, '0,1,0', [[2, 0]]);
    await drag(page, '0,0,0', [[1, 0]]);
    await expectGame(page, 2, 2, true);
    await page.click('#plUndo');
    await expectGame(page, 2, 1, true);
    // saved with the puzzle: the moves and the one shown
    await answerDialogs(page, { save: file });
    await menu(page, 'saveAs');
    await expect(stage).toHaveAttribute('data-dirty', '0');
    const saved = plays();
    expect(saved).toHaveLength(1);
    expect(saved[0]).toContain('&quot;at&quot;:1');
    // with its count of moves and the move shown
    expect(saved[0]).toMatch(/^ moves="2" at="1"\|/);
    // a move is an unsaved change, and Save takes it
    await page.click('#plRedo');
    await expectGame(page, 2, 2, true);
    await expect(stage).toHaveAttribute('data-dirty', '1');
    await page.click('#plUndo');
    await expectGame(page, 2, 1, true);
    await expect(stage).toHaveAttribute('data-dirty', '0');

    // opened again: asked only once the Play tab is shown, and Restore gives the game back
    await reopen();
    await expect(page.locator('#playRestore')).toHaveCount(0);
    await page.click('.rbtn[data-tab=play]');
    await expect(page.locator('#playRestore')).toBeVisible();
    await expect(page.locator('#playRestore')).toContainText('2 moves');
    await page.click('#playRestore [data-x="restore"]');
    await expectGame(page, 2, 1, true);
    await expect(stage).toHaveAttribute('data-dirty', '0');
    await page.click('#plRedo');
    await expectGame(page, 2, 2, true);

    // opened again, closed unanswered: a save keeps the file's game, and it is asked again
    await reopen();
    await page.click('.rbtn[data-tab=play]');
    await expect(page.locator('#playRestore')).toBeVisible();
    await page.keyboard.press('Escape');
    await expect(page.locator('#playRestore')).toHaveCount(0);
    await expectGame(page, 0, 0, false);
    await save();
    expect(plays()).toEqual(saved);
    await page.click('.rbtn[data-tab=puzzle]');
    await page.click('.rbtn[data-tab=play]');
    await expect(page.locator('#playRestore')).toBeVisible();

    // Start Over: the game from the Start, nothing unsaved, and the next save leaves it out
    await page.click('#playRestore [data-x="fresh"]');
    await expectGame(page, 0, 0, false);
    await expect(stage).toHaveAttribute('data-dirty', '0');
    await save();
    expect(plays()).toEqual([]);
    // and opened again, nothing is asked
    await reopen();
    await toPlay(page);
    await expectGame(page, 0, 0, false);
    await expect(page.locator('#playRestore')).toHaveCount(0);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a straight drag past the last stop pushes the row ahead: one move a piece, plain moves', async () => {
  const a = await launch();
  const page = a.page;
  const dir = mkdtempSync(join(tmpdir(), 'sl-e2e-play-push-'));
  const path = join(dir, 'push.slmoves');
  try {
    // one row of six cells, no goal: [A][ ][B][C][ ][ ]
    await newDocument(page, 'sliding');
    const tray = (
      await engineCall<{ shape: string }>(page, 'sliding.addStartGoal', { size: [6, 1] })
    ).shape;
    const { problem } = await engineCall<{ problem: string }>(page, 'problem.create');
    await engineCall(page, 'problem.setResult', { problem, shape: tray });
    let revision = 0;
    for (const x of [0, 2, 3]) {
      const { shape } = await engineCall<{ shape: string }>(page, 'shape.create', {
        size: [1, 1, 1],
      });
      await engineCall(page, 'shape.setCells', { shape, tool: 'fixed', cells: [[0, 0, 0]] });
      revision = (
        await engineCall<{ revision: number }>(page, 'sliding.place', {
          tray,
          problem,
          piece: shape,
          at: [x, 0],
          goal: false,
        })
      ).revision;
    }
    await expect(page.locator('#stage')).toHaveAttribute('data-revision', String(revision));
    await toPlay(page);
    const board = page.locator('#playBoard');
    const badge = page.locator('#playBoard > .pl-push');
    // where the pieces stand, by their cells along the row
    const row = async (...xs: number[]): Promise<void> => {
      await expect(page.locator('.pl-piece')).toHaveCount(xs.length);
      for (const x of xs) {
        await expect(page.locator(`.pl-piece[data-at="${String(x)},0,0"]`)).toHaveCount(1);
      }
    };
    await row(0, 2, 3);
    await expect(page.locator('#plPush')).toHaveText('Stop Pushing Rows');

    // A dragged two cells right: one to the row, one more pushing B and C ahead
    const cell = Number(await page.locator('.pl-svg').getAttribute('data-cell'));
    const box = await page.locator('.pl-piece[data-at="0,0,0"]').boundingBox();
    const x = (box?.x ?? 0) + cell / 2;
    const y = (box?.y ?? 0) + (box?.height ?? 0) - cell / 2;
    await page.mouse.move(x, y);
    await page.mouse.down();
    await page.mouse.move(x + 2 * cell, y, { steps: 8 });
    // the badge while the push is drawn, and the moves it would make
    await expect(board).toHaveAttribute('data-push', '3');
    await expect(badge).toHaveText('Push 3 pieces: 3 moves');
    // pulled back to the row: the ordinary drag again, no push
    await page.mouse.move(x + cell, y, { steps: 4 });
    await expect(board).not.toHaveAttribute('data-push');
    await expect(badge).toHaveCount(0);
    // and out again: let go there, the push is made
    await page.mouse.move(x + 2 * cell, y, { steps: 4 });
    await expect(board).toHaveAttribute('data-push', '3');
    await page.mouse.up();
    await expect(board).not.toHaveAttribute('data-drag');
    await expect(board).not.toHaveAttribute('data-push');
    await expect(badge).toHaveCount(0);
    await expectGame(page, 3, 3, false);
    await row(2, 3, 4);
    await expect(page.locator('#plCount')).toHaveText('3 moves');
    await expect(page.locator('#stText')).toHaveText('Pushed 3 pieces: 3 moves');

    // Undo goes back a move at a time: the dragged piece last made, first undone
    await page.click('#plUndo');
    await expectGame(page, 3, 2, false);
    await row(0, 3, 4);
    await page.click('#plUndo');
    await expectGame(page, 3, 1, false);
    await row(0, 2, 4);
    await page.click('#plUndo');
    await expectGame(page, 3, 0, false);
    await row(0, 2, 3);
    await expect(page.locator('#plUndo')).toBeDisabled();
    // Redo makes the front piece's move first
    await page.click('#plRedo');
    await expectGame(page, 3, 1, false);
    await row(0, 2, 4);
    await page.click('#plRedo');
    await page.click('#plRedo');
    await expectGame(page, 3, 3, false);
    await row(2, 3, 4);

    // the file holds three plain moves, one piece each, the front one first
    await answerDialogs(page, { save: path });
    await page.click('#plExport');
    await expect(page.locator(STAGE)).toHaveAttribute('data-exported', '1');
    const file = JSON.parse(readFileSync(path, 'utf8')) as {
      version: number;
      moves: Record<string, unknown>[];
    };
    expect(file.version).toBe(1);
    expect(file.moves.map((m) => m.by)).toEqual([
      [1, 0, 0],
      [1, 0, 0],
      [2, 0, 0],
    ]);
    for (const m of file.moves) {
      expect(Object.keys(m).sort()).toEqual(['by', 'movers']);
      expect(m.movers).toHaveLength(1);
    }
    expect(new Set(file.moves.map((m) => String(m.movers))).size).toBe(3);

    // dragged on by three cells, the row goes the one cell there is: C is at the wall
    await drag(page, '2,0,0', [[3, 0]]);
    await expectGame(page, 6, 6, false);
    await row(3, 4, 5);
    // a push into the wall is refused: nothing moves, no badge
    await drag(page, '3,0,0', [[1, 0]]);
    await expectGame(page, 6, 6, false);
    await row(3, 4, 5);
    await drag(page, '4,0,0', [[1, 0]]);
    await expectGame(page, 6, 6, false);
    await row(3, 4, 5);

    // Push Rows off: back at the start, the same drag stops at the row, one move
    await page.click('#plReset');
    await expectGame(page, 6, 0, false);
    await row(0, 2, 3);
    // Reset glides the pieces back: A is where it began before it is dragged
    await expect(async () => {
      expect((await page.locator('.pl-piece[data-at="0,0,0"]').boundingBox())?.x).toBe(box?.x);
    }).toPass();
    await page.click('#plPush');
    await expect(page.locator('#plPush')).toHaveText('Push Rows');
    await drag(page, '0,0,0', [[2, 0]]);
    await expectGame(page, 1, 1, false);
    await row(1, 2, 3);
    // and on again, the row is pushed from there: three moves more (the front piece's is first)
    await page.click('#plPush');
    await expect(page.locator('#plPush')).toHaveText('Stop Pushing Rows');
    await drag(page, '1,0,0', [[1, 0]]);
    await expectGame(page, 4, 4, false);
    await row(2, 3, 4);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});
