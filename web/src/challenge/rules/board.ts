// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge's play rules, the board (docs/CHALLENGE-PLAN.md, decision
// 0051): a problem's snapshot made ready to be played (each piece's cells
// and the holes of its outline, the goals), and a position of its pieces
// with the cells they cover. play.ts asks the rules of it. Narrowed to
// what a snapshot can hold: one layer, no variable cells, nested slides on
// or off.
//
// Ported from core/shapelogic/solve/slide_board.cpp (cellsOf, outlineOf,
// freeCells), core/shapelogic/solve/slide_board.h (GoalCheck: the
// start/goal shape's branch of `at`, `reached`, `all`),
// core/shapelogic/solve/sliding_play.cpp (PlayBoard::place, shifted,
// playSolved) and core/shapelogic/model/sliding.cpp (layoutRefusal).
// tests/engine/challenge-parity.test.ts holds it to the engine's answers.
// Platform-free: the page, Node's tests and the API Worker import it.

import type { ProblemSnapshot, Xy } from '../snapshot.ts';

/** A grid cell no piece covers. */
export const FREE = -1;

/** A grid cell that is a wall, or off the board. */
export const WALL = -2;

/** The goals of one shape (GoalCheck's color and group of a piece). */
export interface GoalGroup {
  /** Its copies, by their places in the pieces list. */
  readonly pieces: readonly number[];
  /**
   * For each grid cell: 1 when a copy with its corner there has every cell
   * on a cell marked as this shape's goal.
   */
  readonly on: Uint8Array;
  /**
   * The shape has fewer goals than copies: the position is solved when
   * exactly `need` copies fill a goal, the others ending anywhere. Else
   * every copy must fill one.
   */
  readonly counted: boolean;
  /** How many goals the shape has: its marked cells over a copy's cells. */
  readonly need: number;
}

/**
 * What play.ts works in, kept with the board so no move allocates. One
 * board serves every call about its problem (in the API Worker every
 * request an isolate takes), so nothing here is a flag a call sets and
 * clears again: a call that never ends (an exception, a request stopped
 * at its CPU limit) would leave it set for the next. A mark is the stamp
 * of the call that made it (stampsOf), which no later call is given, so
 * what a call leaves behind, finished or not, no other reads.
 */
export interface Scratch {
  /** The last stamp given out. */
  stamp: number;
  /** For each piece: the stamp of the call it is a mover of, or a member of the group gathered. */
  readonly moving: Uint32Array;
  /** For each piece: how many of its cells lie in the holes looked at, while `counted` holds that look's stamp. */
  readonly count: Int16Array;
  /** For each piece: the stamp of the look its `count` is of. */
  readonly counted: Uint32Array;
  /** For each shift [-width..width] x [-height..height]: the stamp of the flood that saw it. */
  readonly seen: Uint32Array;
  /** The shifts waiting, x then y. */
  readonly queue: Int32Array;
}

/** The last stamp a list of marks can hold, less room to spare. */
const MAX_STAMP = 0xffff_fff0;

/**
 * `n` stamps no call has had: the first of them (the rest follow it). A
 * call takes all it needs at once, before it writes a mark. When they run
 * out the marks are wiped and the stamps begin again; the wipe comes
 * first, so a call stopped inside it leaves the next to wipe again.
 */
export function stampsOf(scratch: Scratch, n = 1): number {
  if (scratch.stamp + n > MAX_STAMP) {
    scratch.moving.fill(0);
    scratch.counted.fill(0);
    scratch.seen.fill(0);
    scratch.stamp = 0;
  }
  const first = scratch.stamp + 1;
  scratch.stamp += n;
  return first;
}

/** A problem's snapshot ready to be played: made once for each (boardOf). */
export interface Board {
  readonly problem: ProblemSnapshot;
  readonly width: number;
  readonly height: number;
  /** The grid's cells in a row: the board's width and a wall on each side. */
  readonly stride: number;
  /** The grid with no pieces: FREE for a floor cell, WALL for the others and the ring round the board. */
  readonly ground: Int16Array;
  /** Each piece's cells, as grid steps from its lowest corner. */
  readonly cells: readonly Int32Array[];
  /**
   * The holes of each piece's outline, as grid steps from its corner: the
   * empty cells that have cells of the piece on both sides of them in
   * their row or in their column (outlineOf less the piece's cells); none
   * without nested slides.
   */
  readonly holes: readonly Int32Array[];
  /** How far each piece's cells reach from its corner: its width, then its height. */
  readonly box: Int32Array;
  /** The goals by shape; a piece of no shape here may end anywhere. */
  readonly goals: readonly GoalGroup[];
  readonly scratch: Scratch;
}

/** A position: where each piece is, and what covers each cell. Changed in place by movePieces. */
export interface Position {
  readonly board: Board;
  /** The grid cell of each piece's lowest corner. */
  readonly at: Int32Array;
  /** For each grid cell: the piece on it, FREE or WALL. */
  readonly occ: Int16Array;
}

/** A position as lists: for each piece its corner [x, y], or [x, y, 0] as a game keeps it. */
export type Places = readonly (readonly number[])[];

const boards = new WeakMap<ProblemSnapshot, Board>();

// the holes of a piece's outline (outlineOf): its cells are from its lowest corner
function holesOf(cells: readonly Xy[]): Xy[] {
  const sx = Math.max(...cells.map((c) => c[0])) + 1;
  const sy = Math.max(...cells.map((c) => c[1])) + 1;
  const filled = new Uint8Array(sx * sy);
  for (const c of cells) {
    filled[c[1] * sx + c[0]] = 1;
  }
  const is = (x: number, y: number): boolean => filled[y * sx + x] === 1;
  const out: Xy[] = [];
  for (let y = 0; y < sy; y++) {
    for (let x = 0; x < sx; x++) {
      if (is(x, y)) {
        continue;
      }
      let left = false;
      let right = false;
      let up = false;
      let down = false;
      for (let k = 0; k < x; k++) {
        left = left || is(k, y);
      }
      for (let k = x + 1; k < sx; k++) {
        right = right || is(k, y);
      }
      for (let k = 0; k < y; k++) {
        up = up || is(x, k);
      }
      for (let k = y + 1; k < sy; k++) {
        down = down || is(x, k);
      }
      if ((left && right) || (up && down)) {
        out.push([x, y]);
      }
    }
  }
  return out;
}

/**
 * The board of a problem's snapshot, made on the first call and kept. A
 * RangeError for a snapshot whose rules are not the ones ported here.
 */
export function boardOf(problem: ProblemSnapshot): Board {
  const had = boards.get(problem);
  if (had !== undefined) {
    return had;
  }
  // the types say so already; a snapshot is JSON, and other rules would be played wrongly
  const rules: { nestedSlides: unknown; partialNested: boolean; verticalMoves: boolean } =
    problem.rules;
  if (typeof rules.nestedSlides !== 'boolean' || rules.partialNested || rules.verticalMoves) {
    throw new RangeError(
      'the challenge rules play nested slides on or off, without partial nesting or vertical moves',
    );
  }
  const [width, height] = problem.size;
  const stride = width + 2;
  const ground = new Int16Array(stride * (height + 2)).fill(WALL);
  for (const c of problem.floor) {
    if (c[0] >= 0 && c[0] < width && c[1] >= 0 && c[1] < height) {
      ground[(c[1] + 1) * stride + c[0] + 1] = FREE;
    }
  }
  const steps = (cells: readonly Xy[]): Int32Array =>
    Int32Array.from(cells, (c) => c[1] * stride + c[0]);
  const n = problem.pieces.length;
  const cells = problem.pieces.map((p) => steps(p.cells));
  // without nested slides an outline is no more than the piece's cells, as the engine's
  // PlayBoard::place keeps none: nestedGroup then finds every piece alone, so each move
  // is of one piece and a push carries no group (Pusher::carry's early return)
  const holes = problem.pieces.map((p) =>
    steps(rules.nestedSlides === true ? holesOf(p.cells) : []),
  );
  const box = new Int32Array(2 * n);
  problem.pieces.forEach((p, i) => {
    box[2 * i] = Math.max(0, ...p.cells.map((c) => c[0] + 1));
    box[2 * i + 1] = Math.max(0, ...p.cells.map((c) => c[1] + 1));
  });

  // GoalCheck: a shape's marked cells are its goals' cells, and a piece
  // fills a goal where all its cells are marked. That is judged cell by
  // cell, as the engine judges it, and so also between goals side by side;
  // no verdict hangs on that: copies that fill every goal cover the marked
  // cells exactly, which whole pieces can do only at the goals' corners
  const goals: GoalGroup[] = [];
  for (const g of problem.goals) {
    const own = problem.pieces[g.pieces[0] ?? -1]?.cells ?? [];
    if (own.length === 0 || g.at.length === 0) {
      continue;
    }
    const marked = new Uint8Array(width * height);
    let count = 0;
    for (const a of g.at) {
      for (const c of own) {
        const x = a[0] + c[0];
        const y = a[1] + c[1];
        if (x >= 0 && y >= 0 && x < width && y < height && marked[y * width + x] === 0) {
          marked[y * width + x] = 1;
          count++;
        }
      }
    }
    const on = new Uint8Array(ground.length);
    for (let y = 0; y < height; y++) {
      for (let x = 0; x < width; x++) {
        on[(y + 1) * stride + x + 1] = own.every(
          (c) =>
            x + c[0] < width && y + c[1] < height && marked[(y + c[1]) * width + x + c[0]] === 1,
        )
          ? 1
          : 0;
      }
    }
    const need = Math.floor(count / own.length);
    goals.push({
      pieces: g.pieces.filter((i) => i >= 0 && i < n),
      on,
      counted: need < g.pieces.length,
      need,
    });
  }

  const shifts = (2 * width + 1) * (2 * height + 1);
  const board: Board = {
    problem,
    width,
    height,
    stride,
    ground,
    cells,
    holes,
    box,
    goals,
    scratch: {
      stamp: 0,
      moving: new Uint32Array(n),
      count: new Int16Array(n),
      counted: new Uint32Array(n),
      seen: new Uint32Array(shifts),
      queue: new Int32Array(2 * shifts),
    },
  };
  boards.set(problem, board);
  return board;
}

const isInt = (v: unknown): v is number => typeof v === 'number' && Number.isInteger(v);

/**
 * The position that puts each piece's corner at its place, or why the
 * places are no position of the board (layoutRefusal: another number of
 * places, a piece off the floor, two on one cell; here also a place that
 * is not whole numbers on the one layer).
 */
export function positionOf(board: Board, places: Places): Position | string {
  const n = board.cells.length;
  if (places.length !== n) {
    return `The position places ${String(places.length)} ${
      places.length === 1 ? 'piece' : 'pieces'
    }; the problem has ${String(n)}.`;
  }
  const at = new Int32Array(n);
  const occ = Int16Array.from(board.ground);
  for (let i = 0; i < n; i++) {
    const place = places[i] ?? [];
    const [x, y] = place;
    const off = `Piece ${String(i)} does not fit there: part of it would be off the floor.`;
    if (!isInt(x) || !isInt(y) || place.length > 3 || (place.length === 3 && place[2] !== 0)) {
      return off;
    }
    // on the board, so that a step from the corner is a cell of the grid
    const w = board.box[2 * i] ?? 0;
    const h = board.box[2 * i + 1] ?? 0;
    if (x < 0 || y < 0 || x + w > board.width || y + h > board.height) {
      return off;
    }
    const corner = (y + 1) * board.stride + x + 1;
    for (const step of board.cells[i] ?? []) {
      const o = occ[corner + step];
      if (o === FREE) {
        occ[corner + step] = i;
      } else if (o === WALL) {
        return off;
      } else {
        return `Piece ${String(i)} would cover another piece.`;
      }
    }
    at[i] = corner;
  }
  return { board, at, occ };
}

/** The position a game starts from: each piece at the snapshot's start. */
export function startPosition(board: Board): Position {
  const p = positionOf(
    board,
    board.problem.pieces.map((q) => q.at),
  );
  if (typeof p === 'string') {
    throw new RangeError(`the snapshot's start is no position: ${p}`);
  }
  return p;
}

/** Each piece's corner [x, y]. */
export function placesOf(p: Position): Xy[] {
  const { stride } = p.board;
  return Array.from(p.at, (corner): Xy => [(corner % stride) - 1, Math.floor(corner / stride) - 1]);
}

/**
 * Shifts the movers by [dx, dy] in place (`shifted`). Nothing is checked:
 * the shift must be one the movers can make (play.ts's checkMoveAt).
 */
export function movePieces(p: Position, movers: readonly number[], dx: number, dy: number): void {
  const { cells, stride } = p.board;
  const { at, occ } = p;
  for (const m of movers) {
    const corner = at[m] ?? 0;
    for (const step of cells[m] ?? []) {
      occ[corner + step] = FREE;
    }
  }
  const by = dy * stride + dx;
  for (const m of movers) {
    const corner = (at[m] ?? 0) + by;
    at[m] = corner;
    for (const step of cells[m] ?? []) {
      occ[corner + step] = m;
    }
  }
}

/**
 * Whether the position is the goal, as the search judges it (GoalCheck's
 * `all`): every copy of a shape with goals fills one of them (any copy on
 * any), or, of a shape with fewer goals than copies, exactly as many
 * copies as it has goals; a piece without a goal ends anywhere. Never
 * without goals (playSolved). The engine's rule that no piece rests on a
 * variable cell has nothing to say here: a snapshot has none.
 */
export function isGoalPosition(p: Position): boolean {
  const { goals } = p.board;
  if (goals.length === 0) {
    return false;
  }
  for (const g of goals) {
    let filled = 0;
    for (const i of g.pieces) {
      filled += g.on[p.at[i] ?? 0] ?? 0;
    }
    if (filled !== (g.counted ? g.need : g.pieces.length)) {
      return false;
    }
  }
  return true;
}
