// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge page's side of the Play board (renderer/play/board.ts):
// what the board draws, made from the puzzle version's snapshot instead of
// the engine's sliding.playStart (the floor and each piece in its color),
// dressed in the version's look when it has one (look.ts: the pieces'
// pictures, the tray's floor picture and its border; stage 11), with no
// goals and no names (the goal is a board of its own beside this one:
// goalBoard); and a BoardHost over the TypeScript rules (rules/play.ts,
// decision 0051) in place of sliding.playReach and sliding.playPush: `reach`
// and `pushes` answer at once, so a straight drag past a piece's last stop
// pushes the row ahead as in the app (always: the page has no Push Rows
// button). The rules give no `solved` marks of stops or of a push's moves
// (they would point at the winning drop), so every one is unmarked and the
// page asks isGoal after each move instead (progress.ts).

import type { ShapeImage } from '../engine/api.generated.ts';
import type {
  BoardBorder,
  BoardHost,
  BoardModel,
  BoardPiece,
  PushAnswer,
  ReachGroup as BoardReach,
} from '../renderer/play/board.ts';
import type { Cell, Move } from '../renderer/play/game.ts';
import { fromHex } from '../renderer/shell/piece-colors.ts';
import { trayLook } from './look.ts';
import type { LookBorder, LookPicture, PuzzleLook } from './look.ts';
import { push, reach } from './rules/play.ts';
import type { ProblemSnapshot, Xy } from './snapshot.ts';

const cell = (c: Xy): Cell => [c[0], c[1], 0];

/** The playable board's smallest cells, in pixels: a tray with a thick border fits a phone held upright. */
export const PLAY_CELL_MIN = 10;

/** The goal's board (Show goal) takes a third of the width or less: its cells may be small. */
export const GOAL_CELL_MIN = 4;

/** A look's picture as the board draws it, named by its URL. */
export function boardPicture(look: PuzzleLook, p: LookPicture): NonNullable<BoardPiece['picture']> {
  const image: ShapeImage = {
    image: 0,
    hash: p.sha256,
    width: p.width,
    height: p.height,
    fit: p.fit,
    src: [0, 0, p.width, p.height],
    box: [...p.box],
    turn: p.turn,
  };
  return { image, dataUrl: `${look.base}${p.file}`, width: p.width, height: p.height };
}

/** A look's border as the board draws it (its own, or one tray's of its `trays`). */
export function boardBorder(
  look: PuzzleLook,
  b: LookBorder | null = look.border,
): BoardBorder | null {
  if (b === null) {
    return null;
  }
  return {
    round: b.round,
    material: b.material,
    color: b.color === null ? null : fromHex(b.color),
    thickness: b.thickness,
    picture: b.picture === null ? null : boardPicture(look, b.picture),
  };
}

/**
 * The board a problem's snapshot draws: one layer, the theme's tray color,
 * no goals and no names; with `look`, its pictures and its tray's floor and
 * border (the problem's own tray's, for a look with several).
 */
export function boardModel(problem: ProblemSnapshot, look?: PuzzleLook): BoardModel {
  const shapes = new Map((look?.shapes ?? []).map((s) => [s.shape, s]));
  const tray = look === undefined ? undefined : trayLook(look, problem.uid);
  return {
    size: [problem.size[0], problem.size[1], 1],
    color: null,
    floor: problem.floor.map((at) => ({ at: cell(at), variable: false })),
    picture: look === undefined || tray?.floor == null ? null : boardPicture(look, tray.floor),
    border: look === undefined || tray === undefined ? null : boardBorder(look, tray.border),
    goals: [],
    pieces: problem.pieces.map((p) => {
      const s = look === undefined ? undefined : shapes.get(p.shape);
      return {
        cells: p.cells.map(cell),
        origin: s === undefined ? [0, 0, 0] : cell(s.origin),
        color: fromHex(p.color),
        name: '',
        picture: look === undefined || s === undefined ? null : boardPicture(look, s.picture),
      };
    }),
  };
}

/**
 * The goal as a board of its own (Show goal): the problem's board with
 * each piece on its goal, copies taking their shape's goals in order, and
 * the places to show it at. A piece with no goal is left out.
 */
export function goalBoard(
  problem: ProblemSnapshot,
  look?: PuzzleLook,
): { model: BoardModel; places: Cell[] } {
  const all = boardModel(problem, look);
  const at = new Map<number, Xy>();
  for (const g of problem.goals) {
    g.pieces.forEach((pi, k) => {
      const corner = g.at[k];
      if (corner !== undefined) {
        at.set(pi, corner);
      }
    });
  }
  const kept = [...at.keys()].sort((a, b) => a - b);
  return {
    model: { ...all, pieces: kept.flatMap((i) => all.pieces[i] ?? []) },
    places: kept.map((i) => cell(at.get(i) ?? [0, 0])),
  };
}

/** What the board's host asks of the page. */
export interface ChallengeBoard {
  /** Where each piece is now; null when nothing may move (the game is solved). */
  places(): readonly Cell[] | null;
  /** A drag ended somewhere new: the move made. */
  moved(move: Move): void;
  /** A drag ended on a push of a row: its moves, made one after another. */
  pushed(moves: Move[]): void;
}

/**
 * A BoardHost over the rules: `reach` gives the rules' groups in their
 * order (the board tries them the other way round while Shift is held, so
 * a drag carries first) and unmarked stops, `pushes` the rules' push with
 * unmarked moves; a move, or a push's moves, go to the page, which logs
 * them and asks the goal.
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
        groups = reach(problem, places, piece);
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
    pushes(movers: readonly number[], direction: Cell): Promise<PushAnswer | null> {
      const places = page.places();
      if (places === null) {
        return Promise.resolve(null);
      }
      let answer;
      try {
        answer = push(problem, places, movers, [direction[0], direction[1]]);
      } catch {
        // places that are no position, or a group the rules do not push: no push
        return Promise.resolve(null);
      }
      return Promise.resolve({
        lengths: answer.lengths.map((l) => ({
          by: l.by,
          moves: l.moves.map((m) => ({
            movers: m.movers,
            by: [m.by[0], m.by[1], 0],
            solved: false,
          })),
        })),
        refused: answer.refused,
      });
    },
    pushed(moves: Move[]): void {
      page.pushed(moves);
    },
  };
}
