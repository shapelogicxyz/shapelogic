// SPDX-License-Identifier: GPL-3.0-or-later
//
// A push of a row on the Play tab (sliding.playPush) against the release
// engine: the moves the engine gives for each length replay through
// sliding.playReplay as legal moves with the same goal marks, and the game
// the page makes of them (game.ts's madeAll) counts what the badge and the
// status line say (follow.ts's pushText) and ends where the push does.

import { afterAll, beforeAll, describe, expect, it } from 'vitest';

import { pushText } from '../../src/renderer/play/follow.ts';
import { madeAll, newGame, placesAt } from '../../src/renderer/play/game.ts';
import type { Cell, Move } from '../../src/renderer/play/game.ts';
import { ENGINE, Session } from '../helpers/engine.ts';

describe.skipIf(ENGINE === null)('a push of a row', () => {
  let s: Session;
  beforeAll(async () => {
    s = await Session.start();
  });
  afterAll(async () => {
    await s.end();
  });

  it('replays move by move, and the page counts what it says', async () => {
    const c = s.client;
    await c.call('document.new', { grid: 'sliding' });
    // [A][B][ ][C][ ][ ] in a 6x1 board; C's goal the right end, A and B none
    const unit = async (): Promise<string> => {
      const { shape } = await c.call('shape.create', { size: [1, 1, 1] });
      await c.call('shape.setCells', { shape, tool: 'fixed', cells: [[0, 0, 0]] });
      return shape;
    };
    const pieces = [await unit(), await unit(), await unit()];
    const tray = (await c.call('sliding.addStartGoal', { size: [6, 1] })).shape;
    const { problem } = await c.call('problem.create');
    await c.call('problem.setResult', { problem, shape: tray });
    const at = [0, 1, 3];
    for (const [i, piece] of pieces.entries()) {
      await c.call('sliding.place', { tray, problem, piece, at: [at[i] ?? 0, 0], goal: false });
    }
    await c.call('sliding.place', {
      tray,
      problem,
      piece: pieces[2] ?? '',
      at: [5, 0],
      goal: true,
    });
    const start = await c.call('sliding.playStart', { problem });
    expect(start.error).toBeNull();
    const places = start.pieces.map((p): Cell => [p.at[0], p.at[1], p.at[2]]);
    // the pieces in the start's order: A, B and C by where they start
    const [a, b, cc] = [0, 1, 3].map((x) => places.findIndex((p) => p[0] === x));
    expect([a, b, cc].every((i) => i !== undefined && i >= 0)).toBe(true);

    // A cannot move right alone: the push begins at once
    const rules = { nestedSlides: false, partialNested: false, verticalMoves: false };
    const push = await c.call('sliding.playPush', {
      problem,
      places,
      movers: [a ?? 0],
      direction: [1, 0, 0],
      rules,
    });
    expect(push.lengths.map((l) => [l.by, l.moves.length])).toEqual([
      [1, 2],
      [2, 3],
      [3, 3],
    ]);
    expect(push.refused).not.toBe('');

    for (const length of push.lengths) {
      const moves = length.moves.map((m): Move => ({
        movers: [...m.movers],
        by: [m.by[0], m.by[1], m.by[2]],
      }));
      const solved = length.moves.map((m) => m.solved);
      // the moves are the solver's: playReplay makes each, with the same goal marks
      const replay = await c.call('sliding.playReplay', { problem, places, moves, rules });
      expect(replay.illegal).toBeNull();
      expect(replay.steps.map((x) => x.solved)).toEqual(solved);
      // the page's game: one move each, ending where the push does
      const g = madeAll(newGame('k', places, start.solved), moves, solved);
      expect(g.moves).toHaveLength(moves.length);
      // C stays put in the push of 1
      expect(pushText(moves, true)).toBe(
        `Pushed ${length.by === 1 ? '2' : '3'} pieces: ${String(moves.length)} moves`,
      );
      expect(placesAt(g)[a ?? 0]?.[0]).toBe(length.by);
    }
    // the longest: C passes onto its goal at the first move and stays there
    const last = push.lengths.at(-1);
    expect(last?.moves.map((m) => m.solved)).toEqual([true, true, true]);
    expect(last?.moves[0]?.movers).toEqual([cc]);
  });
});
