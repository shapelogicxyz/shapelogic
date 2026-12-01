// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge's play rules (docs/CHALLENGE-PLAN.md, decision 0051): where
// one move can take a piece, whether a move can be made, whether a
// position is the goal, and a list of moves made from the start. The
// challenge page plays by them and the API Worker verifies a solve with
// them: one module, so what the page lets a player do the server accepts.
// They are the engine's rules for the snapshots' subset (one layer, no
// variable cells, nested slides on, partial nesting and vertical moves
// off), and tests/engine/challenge-parity.test.ts holds them to the
// engine's answers (sliding.playReach, sliding.playReplay) move by move.
//
// Ported from core/shapelogic/solve/sliding_play.cpp (playMovers,
// movesAsOne, playReach, playReplay) and
// core/shapelogic/solve/slide_board.cpp (nestedGroup, groupFits,
// reachableShifts, fewestTurns: the route a replay draws a move along).
// Faithful to the order of their answers and to the words of their
// refusals.
// Platform-free: the page, Node's tests and the API Worker import it.

import type { ProblemSnapshot, Xy } from '../snapshot.ts';

import {
  boardOf,
  FREE,
  isGoalPosition,
  movePieces,
  positionOf,
  stampsOf,
  startPosition,
} from './board.ts';
import type { Places, Position } from './board.ts';

/** One move: the pieces that move as one, by their places in the snapshot's list, and how far. */
export interface RulesMove {
  readonly movers: readonly number[];
  /** [dx, dy], or [dx, dy, 0] as a game keeps it. */
  readonly by: readonly number[];
}

/** Pieces that can move as one, and where one move can take them (playReach's group, without its `solved` marks). */
export interface ReachGroup {
  /** The piece that carries the others first, then what it carries. */
  movers: number[];
  /** Every shift they can reach while the others stay put, nearest first. */
  stops: { by: Xy }[];
}

/** What a list of moves came to. */
export interface Replay {
  /** Every move could be made. */
  ok: boolean;
  /** How many moves were made: the place of the first that could not be, when not ok. */
  at: number;
  /** Why move `at` cannot be made; '' when all were. */
  why: string;
  /** The position after the moves made is the goal. */
  solved: boolean;
}

/** playReplay's refusals, word for word. */
export const REFUSALS = {
  names: 'The move names pieces the problem does not have.',
  nowhere: 'The move goes nowhere.',
  notAsOne: 'Those pieces do not move as one.',
  pieceCannot: 'The piece cannot get there.',
  piecesCannot: 'The pieces cannot get there.',
  /** Not the engine's: its API refuses such a call before the rules see it. */
  shift: "The move's shift is not whole cells.",
} as const;

// the steps a piece takes, in the engine's order (kDx, kDy): up, down, left, right
const DX = [0, 0, -1, 1];
const DY = [-1, 1, 0, 0];

/**
 * `outer` and everything nested inside it (nestedGroup, whole nesting):
 * the pieces whose cells all lie in the outline of a piece already in the
 * group, so in its holes; repeated until no more join. `outer` first, then
 * what each member holds in the order of the pieces list.
 */
export function nestedGroup(p: Position, outer: number): number[] {
  const { cells, holes, scratch } = p.board;
  const { moving: inGroup, count, counted } = scratch;
  // one stamp marks the group's members, and each member's holes are looked at under the next
  const mark = stampsOf(scratch, cells.length + 1);
  let look = mark;
  const group = [outer];
  inGroup[outer] = mark;
  // the group grows as it is gone through: what a member holds is looked at in its turn
  for (const a of group) {
    look++;
    const corner = p.at[a] ?? 0;
    const touched: number[] = [];
    for (const step of holes[a] ?? []) {
      const b = p.occ[corner + step] ?? FREE;
      if (b >= 0 && inGroup[b] !== mark) {
        if (counted[b] !== look) {
          counted[b] = look;
          count[b] = 0;
          touched.push(b);
        }
        count[b] = (count[b] ?? 0) + 1;
      }
    }
    touched.sort((x, y) => x - y);
    for (const b of touched) {
      // pieces do not overlap, so its cells in a's outline are those in a's holes
      if (count[b] === cells[b]?.length) {
        group.push(b);
        inGroup[b] = mark;
      }
    }
  }
  return group;
}

// The groups piece `pi` may move as (playMovers): alone, and with what is
// nested in it when anything is.
function moverSets(p: Position, pi: number): number[][] {
  const group = nestedGroup(p, pi);
  return group.length > 1 ? [[pi], group] : [[pi]];
}

// Whether the movers fit when shifted by `by` grid steps as one rigid
// group (groupFits over freeCells): every cell on the floor, covered by no
// piece that stays. The movers are those `moving` marks with `stamp`.
function fits(p: Position, movers: readonly number[], by: number, stamp: number): boolean {
  const { cells, scratch } = p.board;
  const { moving } = scratch;
  const { at, occ } = p;
  for (const m of movers) {
    const corner = (at[m] ?? 0) + by;
    for (const step of cells[m] ?? []) {
      const o = occ[corner + step] ?? 0;
      if (o !== FREE && (o < 0 || moving[o] !== stamp)) {
        return false;
      }
    }
  }
  return true;
}

// The flood of reachableShifts: every shift the movers can reach as one
// group, a step at a time, while the others stay put. Each is added to
// `out` when there is one, nearest first; the answer is whether [wantX,
// wantY] is among them (without `out` the flood ends there). The movers
// must be pieces of the board, each once.
function flood(
  p: Position,
  movers: readonly number[],
  wantX: number,
  wantY: number,
  out: { by: Xy }[] | null,
): boolean {
  const { width, height, stride, scratch } = p.board;
  const { moving, seen, queue } = scratch;
  // the flood's stamp marks its movers and the shifts it has seen
  const stamp = stampsOf(scratch);
  for (const m of movers) {
    moving[m] = stamp;
  }
  // a shift that fits is less than the board's size each way, and one step
  // on is a cell of `seen`, and of the grid with its ring of walls
  const span = 2 * width + 1;
  seen[height * span + width] = stamp;
  queue[0] = 0;
  queue[1] = 0;
  let head = 0;
  let tail = 2;
  let found = false;
  search: while (head < tail) {
    const cx = queue[head++] ?? 0;
    const cy = queue[head++] ?? 0;
    for (let d = 0; d < 4; d++) {
      const nx = cx + (DX[d] ?? 0);
      const ny = cy + (DY[d] ?? 0);
      const key = (ny + height) * span + nx + width;
      if (seen[key] === stamp) {
        continue;
      }
      // seen, whether it fits or not: the answer is the same the next time
      seen[key] = stamp;
      if (!fits(p, movers, ny * stride + nx, stamp)) {
        continue;
      }
      if (out !== null) {
        out.push({ by: [nx, ny] });
      }
      if (nx === wantX && ny === wantY) {
        found = true;
        if (out === null) {
          break search;
        }
      }
      queue[tail++] = nx;
      queue[tail++] = ny;
    }
  }
  return found;
}

/**
 * The route of a move (fewestTurns, in the layer): the corner points, as
 * shifts from where the movers are, start and end included, of a way to
 * `to` with the fewest straight runs, each run a slide of the movers as
 * one group while the others stay put. Empty when `to` cannot be reached.
 * The engine's search in its order, so its route and this are the same
 * (tests/engine/challenge-parity.test.ts).
 */
export function routeAt(p: Position, movers: readonly number[], to: Xy): Xy[] {
  const { width, height, stride, scratch } = p.board;
  const { moving } = scratch;
  // a shift that fits is less than the board's size each way
  if (Math.abs(to[0]) >= width || Math.abs(to[1]) >= height) {
    return [];
  }
  const span = 2 * width + 1;
  const keyOf = (x: number, y: number): number => (y + height) * span + x + width;
  const xyOf = (k: number): Xy => [(k % span) - width, Math.floor(k / span) - height];
  const stamp = stampsOf(scratch);
  for (const m of movers) {
    moving[m] = stamp;
  }
  const origin = keyOf(0, 0);
  const target = keyOf(to[0], to[1]);
  // each shift reached, and the corner its run came from
  const came = new Map<number, number>([[origin, origin]]);
  const queue = [0, 0];
  for (let head = 0; head < queue.length && !came.has(target);) {
    const cx = queue[head++] ?? 0;
    const cy = queue[head++] ?? 0;
    const from = keyOf(cx, cy);
    for (let d = 0; d < 4; d++) {
      let nx = cx;
      let ny = cy;
      // a run goes on past the shifts already reached, and ends where the movers no longer fit
      for (;;) {
        nx += DX[d] ?? 0;
        ny += DY[d] ?? 0;
        if (!fits(p, movers, ny * stride + nx, stamp)) {
          break;
        }
        const k = keyOf(nx, ny);
        if (!came.has(k)) {
          came.set(k, from);
          queue.push(nx, ny);
        }
      }
    }
  }
  if (!came.has(target)) {
    return [];
  }
  const route: Xy[] = [];
  for (let k = target; ; k = came.get(k) ?? origin) {
    route.push(xyOf(k));
    if (k === origin) {
      break;
    }
  }
  return route.reverse();
}

/** Every shift the movers can reach as one group in one move, nearest first (reachableShifts). */
export function reachableShifts(p: Position, movers: readonly number[]): { by: Xy }[] {
  const out: { by: Xy }[] = [];
  flood(p, movers, 0, 0, out);
  return out;
}

const sortedKey = (set: readonly number[]): string => [...set].sort((a, b) => a - b).join(',');

/**
 * Where one move can take piece `piece` of a position (playReach): the
 * piece alone; then with what is nested in its outline, when anything is;
 * then the groups of the pieces it is nested in, smallest first (their
 * movers start with the outer piece: pushed into the walls it sits in, a
 * piece takes them along, and that is the outer piece's move).
 */
export function reachAt(p: Position, piece: number): ReachGroup[] {
  const n = p.at.length;
  const sets = moverSets(p, piece);
  const seen = new Set(sets.map(sortedKey));
  const outer: number[][] = [];
  for (let q = 0; q < n; q++) {
    if (q === piece) {
      continue;
    }
    // q alone is never a group of `piece`; its nested group may be
    const group = nestedGroup(p, q);
    if (group.length > 1 && group.includes(piece)) {
      const key = sortedKey(group);
      if (!seen.has(key)) {
        seen.add(key);
        outer.push(group);
      }
    }
  }
  // stable, as the engine's: groups of one size stay in the pieces' order
  outer.sort((a, b) => a.length - b.length);
  return [...sets, ...outer].map((movers) => ({ movers, stops: reachableShifts(p, movers) }));
}

// Whether the pieces are a group that moves as one (movesAsOne): one piece
// alone, or one of them with exactly what is nested in it.
function movesAsOne(p: Position, movers: readonly number[]): boolean {
  if (movers.length === 1) {
    return true;
  }
  for (const outer of movers) {
    const group = nestedGroup(p, outer);
    // the movers are each named once, so a group of their size holding them all is theirs
    if (group.length === movers.length && movers.every((m) => group.includes(m))) {
      return true;
    }
  }
  return false;
}

/**
 * Why a move cannot be made from a position, in playReplay's words and in
 * its order; '' when it can: its pieces are pieces of the problem, each
 * once; it goes somewhere; they are a group that moves as one (in any
 * order); and the shift is one they can reach. The position is not
 * changed.
 */
export function checkMoveAt(p: Position, move: RulesMove): string {
  const n = p.at.length;
  const { movers, by } = move;
  const { scratch } = p.board;
  const { moving } = scratch;
  // more movers than pieces name one twice
  if (movers.length === 0 || movers.length > n) {
    return REFUSALS.names;
  }
  const named = stampsOf(scratch);
  for (const m of movers) {
    if (!Number.isInteger(m) || m < 0 || m >= n || moving[m] === named) {
      return REFUSALS.names;
    }
    moving[m] = named;
  }
  const [dx, dy] = by;
  const dz = by.length === 3 ? by[2] : 0;
  if (
    by.length < 2 ||
    by.length > 3 ||
    !Number.isInteger(dx) ||
    !Number.isInteger(dy) ||
    !Number.isInteger(dz) ||
    dx === undefined ||
    dy === undefined
  ) {
    return REFUSALS.shift;
  }
  if (dx === 0 && dy === 0 && dz === 0) {
    return REFUSALS.nowhere;
  }
  if (!movesAsOne(p, movers)) {
    return REFUSALS.notAsOne;
  }
  // the one layer has no way up or down
  if (dz !== 0 || !flood(p, movers, dx, dy, null)) {
    return movers.length === 1 ? REFUSALS.pieceCannot : REFUSALS.piecesCannot;
  }
  return '';
}

/**
 * Makes `moves` one after another from the position (playReplay), which
 * is changed to where they lead: it stops at the first that cannot be
 * made (checkMoveAt).
 */
export function replayFrom(p: Position, moves: readonly RulesMove[]): Replay {
  for (let i = 0; i < moves.length; i++) {
    const move = moves[i];
    const why = move === undefined ? REFUSALS.names : checkMoveAt(p, move);
    if (why !== '' || move === undefined) {
      return { ok: false, at: i, why, solved: isGoalPosition(p) };
    }
    movePieces(p, move.movers, move.by[0] ?? 0, move.by[1] ?? 0);
  }
  return { ok: true, at: moves.length, why: '', solved: isGoalPosition(p) };
}

// the position of the places, or a RangeError saying why they are none
function positionAt(problem: ProblemSnapshot, places: Places): Position {
  const p = positionOf(boardOf(problem), places);
  if (typeof p === 'string') {
    throw new RangeError(p);
  }
  return p;
}

/**
 * Where one move can take piece `piece` of the position `places`, in
 * playReach's order (reachAt), each group's stops nearest first; with
 * `carryFirst` the groups the other way round, as the board tries them
 * with Shift held (the widest carrying group first, the piece alone last).
 * A RangeError when the places are no position of the problem or there is
 * no such piece (the engine's invalid_argument).
 */
export function reach(
  problem: ProblemSnapshot,
  places: Places,
  piece: number,
  carryFirst = false,
): ReachGroup[] {
  const p = positionAt(problem, places);
  if (!Number.isInteger(piece) || piece < 0 || piece >= p.at.length) {
    throw new RangeError(`The problem has no piece ${String(piece)}.`);
  }
  const groups = reachAt(p, piece);
  return carryFirst ? groups.reverse() : groups;
}

/**
 * Why `move` cannot be made from the position `places`; '' when it can:
 * its movers are a group reach gives for one of them, in any order, and
 * its shift one of that group's stops. Places that are no position of the
 * problem are a reason too.
 */
export function checkMove(problem: ProblemSnapshot, places: Places, move: RulesMove): string {
  const p = positionOf(boardOf(problem), places);
  return typeof p === 'string' ? p : checkMoveAt(p, move);
}

/**
 * Whether the position `places` is the goal: any copy of a piece on any of
 * its goals (isGoalPosition). A RangeError when the places are no position
 * of the problem.
 */
export function isGoal(problem: ProblemSnapshot, places: Places): boolean {
  return isGoalPosition(positionAt(problem, places));
}

/** Makes `moves` one after another from the problem's start (replayFrom). */
export function replay(problem: ProblemSnapshot, moves: readonly RulesMove[]): Replay {
  return replayFrom(startPosition(boardOf(problem)), moves);
}

/**
 * The routes of `moves` made one after another from the position (which
 * is changed to where they lead), each move's routeAt: up to the first
 * that cannot be made (checkMoveAt), so a list shorter than the moves says
 * where that is.
 */
export function routesFrom(p: Position, moves: readonly RulesMove[]): Xy[][] {
  const out: Xy[][] = [];
  for (const move of moves) {
    if (checkMoveAt(p, move) !== '') {
      break;
    }
    const by: Xy = [move.by[0] ?? 0, move.by[1] ?? 0];
    out.push(routeAt(p, move.movers, by));
    movePieces(p, move.movers, by[0], by[1]);
  }
  return out;
}

/** The routes of `moves` made one after another from the problem's start (routesFrom). */
export function routes(problem: ProblemSnapshot, moves: readonly RulesMove[]): Xy[][] {
  return routesFrom(startPosition(boardOf(problem)), moves);
}
