// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge page's side of the Play board (renderer/play/board.ts):
// what the board draws, made from the puzzle version's snapshot instead of
// the engine's sliding.playStart (the floor, each goal's cells in its
// shape's color, each piece in its color with its name; no pictures, no
// border), and a BoardHost over the TypeScript rules (rules/play.ts,
// decision 0051) in place of sliding.playReach: `reach` answers at once.
// The rules give no `solved` marks of stops (they would point at the
// winning drop), so every stop is unmarked and the page asks isGoal after
// each move instead (progress.ts).

import type { BoardHost, BoardModel, ReachGroup as BoardReach } from '../renderer/play/board.ts';
import type { Cell, Move } from '../renderer/play/game.ts';
import { fromHex } from '../renderer/shell/piece-colors.ts';
import { reach } from './rules/play.ts';
import type { ProblemSnapshot, Xy } from './snapshot.ts';

const cell = (c: Xy): Cell => [c[0], c[1], 0];

/** The board a problem's snapshot draws: one layer, the theme's tray color. */
export function boardModel(problem: ProblemSnapshot): BoardModel {
  return {
    size: [problem.size[0], problem.size[1], 1],
    color: null,
    floor: problem.floor.map((at) => ({ at: cell(at), variable: false })),
    border: null,
    goals: problem.goals.flatMap((g) => {
      const shape = problem.pieces[g.pieces[0] ?? -1]?.cells ?? [];
      return g.at.map((at) => ({
        color: fromHex(g.color),
        cells: shape.map((c): Cell => [at[0] + c[0], at[1] + c[1], 0]),
      }));
    }),
    pieces: problem.pieces.map((p) => ({
      cells: p.cells.map(cell),
      origin: [0, 0, 0],
      color: fromHex(p.color),
      name: p.name,
      picture: null,
    })),
  };
}

/** What the board's host asks of the page. */
export interface ChallengeBoard {
  /** Where each piece is now; null when nothing may move (the game is solved). */
  places(): readonly Cell[] | null;
  /** The Carry toggle: try the carrying groups first, as Shift does. */
  carry(): boolean;
  /** A drag ended somewhere new: the move made. */
  moved(move: Move): void;
}

/**
 * A BoardHost over the rules: `reach` gives the rules' groups (with Carry
 * the other way round, so a drag carries first) and unmarked stops; a
 * move goes to the page, which logs it and asks the goal.
 */
export function challengeHost(problem: ProblemSnapshot, page: ChallengeBoard): BoardHost {
  return {
    reach(piece: number): Promise<BoardReach[] | null> {
      const places = page.places();
      if (places === null) {
        return Promise.resolve(null);
      }
      let groups;
      try {
        groups = reach(problem, places, piece, page.carry());
      } catch {
        // places that are no position: nothing moves (the board drops the drag)
        return Promise.resolve(null);
      }
      return Promise.resolve(
        groups.map((g) => ({
          movers: g.movers,
          stops: g.stops.map((s) => ({ by: [s.by[0], s.by[1], 0], solved: false })),
        })),
      );
    },
    moved(move: Move): void {
      page.moved(move);
    },
  };
}
