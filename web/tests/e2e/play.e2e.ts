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
// next save after Start Over (an unsaved change), the move shown alone
// none, and a v2.3 file's game (no counts) Restored none; the game sent to
// the engine as it is played, so the rescue copy keeps it: Reopen after the
// engine or the whole app was killed, and a reload of the page, give it
// back without the question, and a game played while a sliding solve runs
// reaches the journal's copy, the moves played after it coming back over it
// after the engine's death; a straight drag past a piece's last stop
// pushing the row ahead, one move for each piece pushed, refused at a wall,
// and not made with Push Rows off. The question about unsaved changes lists
// a game played by hand with its count of moves
// (CHANGES-SINCE-SAVE-PLAN.md, stage 8), and so does the unsaved mark's
// tooltip, told again while the pointer stays on it (stage 9); a stalled
// engine never holds that question up (audit B).

import { existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { gunzipSync, gzipSync } from 'node:zlib';

import { expect, test } from '@playwright/test';
import type { Page } from '@playwright/test';

import {
  answerDialogs,
  BUILT,
  ENGINE,
  engineCall,
  engines,
  killForOffer,
  launch,
  menu,
  newDocument,
  openFixture,
} from './app.ts';
import { drag, expectGame, spaceThrice, STAGE, toPlay } from './play.ts';
import { runButton, solverSettled, toSolver } from './solver.ts';

test.skip(ENGINE === null || !BUILT, 'needs the release engine and `npm run build`');

interface Board {
  problem: string;
  tray: string;
  one: string;
  two: string;
}

interface PlayStates {
  play: { problem: string; text: string; moves?: number; at?: number; saved: boolean }[];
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

test('File ▸ Save keeps the game; it is offered back on the Play tab, or set aside by Start Over', async () => {
  const dir = mkdtempSync(join(tmpdir(), 'sl-e2e-play-save-'));
  const file = join(dir, 'played.xmpuzzle');
  const a = await launch();
  const page = a.page;
  const stage = page.locator('#stage');
  const mark = page.locator('#fname .dirty');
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
    // saved with the puzzle: the moves file, its count of moves and the move shown beside it
    await answerDialogs(page, { save: file });
    await menu(page, 'saveAs');
    await expect(stage).toHaveAttribute('data-dirty', '0');
    await expect(mark).toHaveCount(0);
    const saved = plays();
    expect(saved).toHaveLength(1);
    expect(saved[0]).toMatch(/^ moves="2" at="1"\|/);
    // the text is the moves file alone (v2.3 kept the move shown inside it)
    const text = (saved[0] ?? '').split('|')[1]?.replaceAll('&quot;', '"') ?? '';
    expect(Object.keys(JSON.parse(text) as object)).not.toContain('at');
    // the move shown alone is no unsaved change: the engine has it, the puzzle stays saved
    await page.click('#plRedo');
    await expectGame(page, 2, 2, true);
    await expect
      .poll(async () => (await engineCall<PlayStates>(page, 'document.playStates')).play[0]?.at)
      .toBe(2);
    await expect(stage).toHaveAttribute('data-dirty', '0');
    // a move is an unsaved change: the top bar's mark, which Save takes away
    await drag(page, '2,1,0', [[-1, 0]]);
    await expectGame(page, 3, 3, false);
    await expect(stage).toHaveAttribute('data-dirty', '1');
    await expect(mark).toBeVisible();
    await save();
    await expect(mark).toHaveCount(0);
    const third = plays();
    expect(third).toHaveLength(1);
    expect(third[0]).toMatch(/^ moves="3" at="3"\|/);

    // opened again: asked only once the Play tab is shown, and Restore gives the game back
    await reopen();
    await expect(page.locator('#playRestore')).toHaveCount(0);
    await page.click('.rbtn[data-tab=play]');
    await expect(page.locator('#playRestore')).toBeVisible();
    await expect(page.locator('#playRestore')).toContainText('3 moves');
    await page.click('#playRestore [data-x="restore"]');
    await expectGame(page, 3, 3, false);
    await expect(stage).toHaveAttribute('data-dirty', '0');
    await page.click('#plUndo');
    await expectGame(page, 3, 2, true);

    // opened again, closed unanswered: a save keeps the file's game, and it is asked again
    await reopen();
    await page.click('.rbtn[data-tab=play]');
    await expect(page.locator('#playRestore')).toBeVisible();
    await page.keyboard.press('Escape');
    await expect(page.locator('#playRestore')).toHaveCount(0);
    await expectGame(page, 0, 0, false);
    await expect(stage).toHaveAttribute('data-dirty', '0');
    await save();
    expect(plays()).toEqual(third);
    await page.click('.rbtn[data-tab=puzzle]');
    await page.click('.rbtn[data-tab=play]');
    await expect(page.locator('#playRestore')).toBeVisible();

    // Start Over: the game from the Start, the saved game set aside (an
    // unsaved change), and the next save leaves it out
    await page.click('#playRestore [data-x="fresh"]');
    await expectGame(page, 0, 0, false);
    await expect(stage).toHaveAttribute('data-dirty', '1');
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

// FILE-REPAIRS-AND-BACKUPS-PLAN.md, stage D: v2.3 kept a game as its text
// alone, the move shown inside it, and the engine does not know its counts.
// Restore gives the file's game back unchanged, so the puzzle stays saved,
// whatever move is shown; a move played is an unsaved change.
test('Restore of a v2.3 file’s game leaves the file saved; a move played does not', async () => {
  const dir = mkdtempSync(join(tmpdir(), 'sl-e2e-play-v23-'));
  const file = join(dir, 'played.xmpuzzle');
  const a = await launch();
  const page = a.page;
  const stage = page.locator('#stage');
  const mark = page.locator('#fname .dirty');
  const held = async (): Promise<PlayStates['play'][number] | undefined> =>
    (await engineCall<PlayStates>(page, 'document.playStates')).play[0];
  try {
    await build(page);
    await toPlay(page);
    await drag(page, '0,1,0', [[2, 0]]);
    await drag(page, '0,0,0', [[1, 0]]);
    await page.click('#plUndo');
    await expectGame(page, 2, 1, true);
    await answerDialogs(page, { save: file });
    await menu(page, 'saveAs');
    await expect(stage).toHaveAttribute('data-dirty', '0');

    // the file's game written as v2.3 wrote it: no counts, `at` in the text
    // (its savedGameText); the version and the uids stay, so it opens clean
    const xml = gunzipSync(readFileSync(file)).toString('utf8');
    const play = /<play moves="2" at="1">([^<]*)<\/play>/.exec(xml);
    expect(play).not.toBeNull();
    const moves = JSON.parse((play?.[1] ?? '').replaceAll('&quot;', '"')) as object;
    const old = JSON.stringify({ ...moves, at: 1 });
    writeFileSync(
      file,
      gzipSync(xml.replace(play?.[0] ?? '', `<play>${old.replaceAll('"', '&quot;')}</play>`)),
    );

    // opened again (from the Puzzle tab: asked once Play is shown)
    await page.click('.rbtn[data-tab=puzzle]');
    const before = await stage.getAttribute('data-generation');
    await answerDialogs(page, { open: file });
    await menu(page, 'open');
    await expect(stage).not.toHaveAttribute('data-generation', before ?? '');
    await expect(stage).toHaveAttribute('data-dirty', '0');
    // as the file has it: the text, no counts
    const opened = await held();
    expect(opened).toMatchObject({ text: old, saved: true });
    expect(opened?.moves).toBeUndefined();
    await page.click('.rbtn[data-tab=play]');
    await expect(page.locator('#playRestore')).toContainText('2 moves');
    await page.click('#playRestore [data-x="restore"]');
    await expectGame(page, 2, 1, true);
    // another move shown: the page sends it (the engine holds at 0 once it
    // landed), with the file's text, and the file's game it stays
    await page.click('#plUndo');
    await expectGame(page, 2, 0, false);
    await engineHolds(page, 2, 0);
    expect(await held()).toMatchObject({ text: old, moves: 2, at: 0, saved: true });
    await expect(stage).toHaveAttribute('data-dirty', '0');
    await expect(mark).toHaveCount(0);
    await page.click('#plRedo');
    await page.click('#plRedo');
    await expectGame(page, 2, 2, true);
    await engineHolds(page, 2, 2);
    await expect(stage).toHaveAttribute('data-dirty', '0');

    // a move played: another game, the mark; taken back, still another
    await drag(page, '2,1,0', [[-1, 0]]);
    await expectGame(page, 3, 3, false);
    await expect(stage).toHaveAttribute('data-dirty', '1');
    await expect(mark).toBeVisible();
    await page.click('#plUndo');
    await expectGame(page, 3, 2, true);
    await engineHolds(page, 3, 2);
    await expect(stage).toHaveAttribute('data-dirty', '1');
    expect((await held())?.saved).toBe(false);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

/** The <play> elements of the rescue copy in an app's data folder: their attributes and text. */
function copyPlays(userData: string): string[] {
  const copy = join(userData, '__rescue.xmpuzzle');
  if (!existsSync(copy)) {
    return [];
  }
  return [
    ...gunzipSync(readFileSync(copy))
      .toString('utf8')
      .matchAll(/<play( [^>]*)?>([^<]*)<\/play>/g),
  ].map((m) => `${m[1] ?? ''}|${m[2] ?? ''}`);
}

/** Waits until the engine holds the problem's game with these counts (sent and answered). */
async function engineHolds(page: Page, moves: number, at: number): Promise<void> {
  await expect
    .poll(async () => {
      const g = (await engineCall<PlayStates>(page, 'document.playStates')).play[0];
      return `${String(g?.moves)} ${String(g?.at)}`;
    })
    .toBe(`${String(moves)} ${String(at)}`);
}

/** Waits until the rescue copy was written after every game the engine answered. */
async function rescuedPlay(page: Page): Promise<void> {
  const stage = page.locator('#stage');
  const sent = Number(await stage.getAttribute('data-play-sent'));
  expect(sent).toBeGreaterThan(0);
  await expect
    .poll(async () => Number(await stage.getAttribute('data-rescued-play')), { timeout: 10_000 })
    .toBeGreaterThanOrEqual(sent);
}

/** The puzzle built, saved under `file` (clean), and three moves played with one taken back. */
async function playedOnSaved(page: Page, file: string): Promise<void> {
  const stage = page.locator('#stage');
  await build(page);
  await answerDialogs(page, { save: file });
  await menu(page, 'saveAs');
  await expect(stage).toHaveAttribute('data-dirty', '0');
  await toPlay(page);
  await drag(page, '0,1,0', [[2, 0]]);
  await drag(page, '0,0,0', [[1, 0]]);
  await drag(page, '2,1,0', [[-1, 0]]);
  await expectGame(page, 3, 3, false);
  await page.click('#plUndo');
  await expectGame(page, 3, 2, true);
  // only the game differs from the file: unsaved all the same
  await expect(stage).toHaveAttribute('data-dirty', '1');
  await expect(page.locator('#fname .dirty')).toBeVisible();
  await engineHolds(page, 3, 2);
}

test('the question before New lists the game played by hand with its moves; the move shown alone asks nothing', async () => {
  const dir = mkdtempSync(join(tmpdir(), 'sl-e2e-play-ask-'));
  const file = join(dir, 'played.xmpuzzle');
  const one = join(dir, 'one.slmoves');
  const long = join(dir, 'long.slmoves');
  const a = await launch();
  const page = a.page;
  const stage = page.locator('#stage');
  const ask = page.locator('#discard');
  const newDialog = page.locator('#newPuzzle');
  try {
    await build(page);
    await answerDialogs(page, { save: file });
    await menu(page, 'saveAs');
    await expect(stage).toHaveAttribute('data-dirty', '0');
    await toPlay(page);
    // one move exported: the moves file a game of 34 is written from
    await drag(page, '0,1,0', [[2, 0]]);
    await expectGame(page, 1, 1, true);
    await answerDialogs(page, { save: one });
    await page.click('#plExport');
    await expect(page.locator(STAGE)).toHaveAttribute('data-exported', '1');
    const moves = JSON.parse(readFileSync(one, 'utf8')) as { moves: { movers: number[] }[] };
    const movers = moves.moves[0]?.movers;
    writeFileSync(
      long,
      JSON.stringify({
        ...moves,
        moves: Array.from({ length: 34 }, (_, i) => ({
          movers,
          by: i % 2 === 0 ? [2, 0, 0] : [-2, 0, 0],
        })),
      }),
    );
    // imported over the game (asked first), then played to its end
    await page.setInputFiles('#plFile', long);
    await page.click('#confirm [data-x="ok"]');
    await expect(page.locator(STAGE)).toHaveAttribute('data-imported', '1');
    await expectGame(page, 34, 0, false);
    await page.click('#plTransport [data-t="end"]');
    await expectGame(page, 34, 34, false);

    // File ▸ New: the question's lost group has the game, from the engine's words
    await menu(page, 'new');
    await expect(ask).toBeVisible();
    const lost = ask.locator('.chg-lost');
    await expect(lost.locator('h4')).toHaveText('Lost if you don’t save (1)');
    await expect(lost.locator('li')).toHaveText(/: game played by hand, 34 moves, not saved$/);
    await expect(ask.locator('[data-x="drop"]')).toHaveAttribute(
      'title',
      'Throw the unsaved changes away, with a game of 34 moves',
    );
    // Save: the game saved, then New goes on (canceled here)
    await ask.locator('[data-x="save"]').click();
    await expect(newDialog).toBeVisible();
    await page.keyboard.press('Escape');
    await expect(newDialog).toHaveCount(0);
    await expect(stage).toHaveAttribute('data-dirty', '0');
    expect(gunzipSync(readFileSync(file)).toString('utf8')).toMatch(/<play moves="34" at="34"/);

    // two moves back with Undo: the move shown alone is no change, so New asks nothing
    await page.click('#plUndo');
    await page.click('#plUndo');
    await expectGame(page, 34, 32, false);
    await menu(page, 'new');
    await expect(newDialog).toBeVisible();
    await expect(ask).toHaveCount(0);
    await page.keyboard.press('Escape');
    await expect(newDialog).toHaveCount(0);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a stalled engine never holds the question up: a game not answered in time is asked about', async () => {
  const dir = mkdtempSync(join(tmpdir(), 'sl-e2e-play-stall-'));
  const file = join(dir, 'stalled.xmpuzzle');
  const a = await launch();
  const page = a.page;
  const stage = page.locator('#stage');
  const ask = page.locator('#discard');
  let stopped = 0;
  try {
    await build(page);
    await answerDialogs(page, { save: file });
    await menu(page, 'saveAs');
    await expect(stage).toHaveAttribute('data-dirty', '0');
    await toPlay(page);
    await drag(page, '0,1,0', [[2, 0]]);
    await expectGame(page, 1, 1, true);
    // the move sent and answered: unsaved
    await expect(stage).toHaveAttribute('data-dirty', '1');
    // the engine stops answering; Reset changes the game, whose send waits for ever
    stopped = engines(a.app.process().pid ?? 0)[0] ?? 0;
    expect(stopped).not.toBe(0);
    process.kill(stopped, 'SIGSTOP');
    await page.click('#plReset');
    await expectGame(page, 1, 0, false);
    // File ▸ New: the question comes after the send's bounded wait, its
    // list saying it could not be had
    await menu(page, 'new');
    await expect(ask).toBeVisible({ timeout: 5000 });
    await expect(ask.locator('.chg')).toHaveText('The changes could not be listed.');
    await ask.locator('[data-x="cancel"]').click();
    await expect(ask).toHaveCount(0);
    // the mark's list too
    await page.getByRole('button', { name: /Unsaved changes/ }).click();
    await expect(page.locator('#unsavedList')).toBeVisible({ timeout: 5000 });
    await expect(page.locator('#unsavedList .chg')).toHaveText('The changes could not be listed.');
    await page.keyboard.press('Escape');
    await expect(page.locator('#unsavedList')).toHaveCount(0);
  } finally {
    if (stopped !== 0) {
      process.kill(stopped, 'SIGCONT');
    }
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('the unsaved mark’s tooltip names the game with its count; told again while the pointer stays', async () => {
  const dir = mkdtempSync(join(tmpdir(), 'sl-e2e-play-mark-'));
  const file = join(dir, 'marked.xmpuzzle');
  const a = await launch();
  const page = a.page;
  const stage = page.locator('#stage');
  const tip = page.locator('.hovertip');
  const mark = page.getByRole('button', { name: /Unsaved changes/ });
  try {
    await build(page);
    await answerDialogs(page, { save: file });
    await menu(page, 'saveAs');
    await expect(stage).toHaveAttribute('data-dirty', '0');
    await expect(mark).toHaveCount(0);
    await toPlay(page);
    await drag(page, '0,1,0', [[2, 0]]);
    await drag(page, '0,0,0', [[1, 0]]);
    await drag(page, '2,1,0', [[-1, 0]]);
    await expectGame(page, 3, 3, false);
    // hovered: the game sent first, so its line has the board's count
    await mark.hover();
    await expect(tip).toBeVisible();
    await expect(tip).toHaveText(
      /^Unsaved changes:\s*Problem P1: game played by hand, 3 moves, not saved$/,
    );
    // one move back by key while the pointer stays: the line follows the
    // game the engine answered (a key hides the tip; the held text is what it shows next)
    await page.keyboard.press('ArrowLeft');
    await expectGame(page, 3, 2, true);
    await expect(mark).toHaveAttribute(
      'data-hover-title',
      /: game played by hand, 3 moves \(shown at move 2\), not saved$/,
    );
    // forward again and a fourth move: hovered again, the count has grown
    await page.keyboard.press('ArrowRight');
    await expectGame(page, 3, 3, false);
    // (another piece: the same one dragged again goes on with its move)
    await drag(page, '1,0,0', [[-1, 0]]);
    await expectGame(page, 4, 4, false);
    await mark.hover();
    await expect(tip).toBeVisible();
    await expect(tip).toContainText('game played by hand, 4 moves, not saved');
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a game in progress is kept by the rescue copy: the engine killed, Reopen gives it back without the question', async () => {
  const dir = mkdtempSync(join(tmpdir(), 'sl-e2e-play-rescue-'));
  const file = join(dir, 'kept.xmpuzzle');
  const a = await launch();
  const page = a.page;
  try {
    await playedOnSaved(page, file);
    // the saved puzzle had no copy; the game alone wrote one, with the moves and the move shown
    await rescuedPlay(page);
    const kept = copyPlays(a.userData);
    expect(kept).toHaveLength(1);
    expect(kept[0]).toMatch(/^ moves="3" at="2"\|/);
    // another move in place of the one taken back, and the engine killed at
    // once, before the game is sent or the copy written: the page keeps it
    await drag(page, '2,1,0', [[-2, 0]]);
    await expectGame(page, 3, 3, false);
    await killForOffer(page);
    // the copy offered and reopened: its game, with the moves of the last
    // moments the page sent again, back on the Play tab, not asked about
    await page.locator('#rescueAsk [data-x="open"]').click();
    await expect(page.locator('#fname')).toHaveText('kept.xmpuzzle●');
    await toPlay(page);
    await expectGame(page, 3, 3, false);
    await expect(page.locator('.pl-piece[data-at="0,1,0"]')).toHaveCount(1);
    await expect(page.locator('#playRestore')).toHaveCount(0);
    await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '1');
    await engineHolds(page, 3, 3);
    // the game goes on from there
    await page.click('#plUndo');
    await expectGame(page, 3, 2, true);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a game in progress survives the whole app killed: the copy offered at the next start gives it back', async () => {
  const dir = mkdtempSync(join(tmpdir(), 'sl-e2e-play-died-'));
  const userData = join(dir, 'data');
  mkdirSync(userData);
  const file = join(dir, 'died.xmpuzzle');
  const first = await launch({ userData });
  try {
    await playedOnSaved(first.page, file);
    await rescuedPlay(first.page);
  } finally {
    // the app dies: no close, no question
    process.kill(first.app.process().pid ?? 0, 'SIGKILL');
  }
  const a = await launch({ userData });
  const page = a.page;
  try {
    const ask = page.locator('#rescueAsk');
    await expect(ask).toBeVisible();
    await expect(ask).toContainText('did not close properly');
    await ask.locator('[data-x="open"]').click();
    await expect(page.locator('#fname')).toHaveText('died.xmpuzzle●');
    await toPlay(page);
    await expectGame(page, 3, 2, true);
    await expect(page.locator('#playRestore')).toHaveCount(0);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a reload of the page takes the games back from the engine, without the question', async () => {
  const dir = mkdtempSync(join(tmpdir(), 'sl-e2e-play-reload-'));
  const file = join(dir, 'reloaded.xmpuzzle');
  const a = await launch();
  const page = a.page;
  try {
    await playedOnSaved(page, file);
    // View ▸ Reload: the page goes, the engine and its document stay
    await page.reload();
    await expect(page.locator('#stage')).toHaveAttribute('data-engine', 'running');
    await expect(page.locator('#fname')).toHaveText('reloaded.xmpuzzle●');
    await toPlay(page);
    await expectGame(page, 3, 2, true);
    await expect(page.locator('#playRestore')).toHaveCount(0);
    // still unsaved (the copy follows it), and Save takes it
    await expect
      .poll(() => copyPlays(a.userData).map((p) => p.split('|')[0]))
      .toEqual([' moves="3" at="2"']);
    await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '1');
    await menu(page, 'save');
    await expect(page.locator('#stage')).toHaveAttribute('data-dirty', '0');
    const saved = [
      ...gunzipSync(readFileSync(file))
        .toString('utf8')
        .matchAll(/<play( [^>]*)>/g),
    ].map((m) => m[1]);
    expect(saved).toEqual([' moves="3" at="2"']);
    // saved, the rescue copy the game wrote goes
    await expect.poll(() => existsSync(join(a.userData, '__rescue.xmpuzzle'))).toBe(false);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

/**
 * The swapped fifteen opened and its search started, then on the Play tab a
 * tile slid into the empty cell: one move, sent and held by the engine
 * while the search goes on. Answers the cell the tile left (empty now).
 */
async function slidWhileSolving(page: Page): Promise<[number, number]> {
  // the fifteen with two tiles swapped: searched far longer than the test
  await openFixture(page, 'sliding/slide_swapped_fifteen.xmpuzzle');
  await toSolver(page);
  await page.click('#slvMode [data-m="dis"]');
  await solverSettled(page);
  await runButton(page, 'start');
  await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
  // a tile slid into the empty cell on the Play tab while the search runs
  await toPlay(page);
  const cells = await page
    .locator('.pl-piece')
    .evaluateAll((els) => els.map((e) => e.getAttribute('data-at') ?? ''));
  expect(cells).toHaveLength(15);
  let empty: number[] = [];
  for (let x = 0; x < 4; x++) {
    for (let y = 0; y < 4; y++) {
      if (!cells.includes(`${String(x)},${String(y)},0`)) {
        empty = [x, y];
      }
    }
  }
  const [ex = 0, ey = 0] = empty;
  const dx = ex > 0 ? -1 : 1;
  await drag(page, `${String(ex + dx)},${String(ey)},0`, [[-dx, 0]]);
  await expectGame(page, 1, 1, false);
  // accepted while solving: the engine holds it, and the run goes on
  await engineHolds(page, 1, 1);
  await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
  return [ex + dx, ey];
}

test('a game played while a sliding solve runs is sent, and the journal’s copy at its save point holds it', async () => {
  test.setTimeout(120_000);
  const a = await launch({ autosave: 1 });
  const page = a.page;
  try {
    await slidWhileSolving(page);
    // the journal's save point writes the copy, with the game
    await expect
      .poll(() => copyPlays(a.userData).map((p) => p.split('|')[0]), { timeout: 60_000 })
      .toEqual([' moves="1" at="1"']);
  } finally {
    await a.close();
  }
});

test('the moves played after the journal’s copy, the solve carried on since, come back over it after the engine died', async () => {
  test.setTimeout(120_000);
  // the journal's saves 10 s apart: the engine is killed long before the next
  const a = await launch({ autosave: 10 });
  const page = a.page;
  try {
    const [x, y] = await slidWhileSolving(page);
    await expect
      .poll(() => copyPlays(a.userData).map((p) => p.split('|')[0]), { timeout: 60_000 })
      .toEqual([' moves="1" at="1"']);
    // the solve carried on after the save: the document's revision is past the copy's
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    // another tile into the cell the first one left, and the engine killed at
    // once, before the journal's next copy: the page keeps the game
    const dy = y > 0 ? -1 : 1;
    await drag(page, `${String(x)},${String(y + dy)},0`, [[0, -dy]]);
    await expectGame(page, 2, 2, false);
    await killForOffer(page);
    expect(copyPlays(a.userData).map((p) => p.split('|')[0])).toEqual([' moves="1" at="1"']);
    // reopened: the copy's game of one move, and the second the page sent again
    await page.locator('#rescueAsk [data-x="open"]').click();
    await toPlay(page);
    await expectGame(page, 2, 2, false);
    await expect(page.locator('#playRestore')).toHaveCount(0);
    await engineHolds(page, 2, 2);
  } finally {
    await a.close();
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
