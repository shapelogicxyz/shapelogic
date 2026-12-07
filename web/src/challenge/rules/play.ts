// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge's play rules (docs/CHALLENGE-PLAN.md, decision 0051): where
// one move can take a piece, whether a move can be made, whether a
// position is the goal, and a list of moves made from the start. The
// challenge page plays by them and the API Worker verifies a solve with
// them: one module, so what the page lets a player do the server accepts.
// They are the engine's rules for the snapshots' subset (one layer, no
// variable cells, nested slides on or off, partial nesting and vertical
// moves off), and tests/engine/challenge-parity.test.ts holds them to the
// engine's answers (sliding.playReach, sliding.playReplay, sliding.playPush)
// move by move.
//
// Ported from core/shapelogic/solve/sliding_play.cpp (playMovers,
// movesAsOne, playReach, playReplay, playPush and its Pusher: a push of a
// row, SLIDE-PUSH-PLAN.md's "Why it is right") and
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
  WALL,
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

/** playPush's words, word for word: why a length cannot be pushed, and why a push is no push at all. */
export const PUSH_REFUSALS = {
  wall: 'A piece would be pushed into a wall.',
  interlocked: 'The pieces are interlocked: they cannot be pushed one move each.',
  names: 'The push names pieces the problem does not have.',
  notAsOne: REFUSALS.notAsOne,
  direction: 'A push goes one step in the layer: [1, 0, 0], [-1, 0, 0], [0, 1, 0] or [0, -1, 0].',
} as const;

/** One length of a push (playPush's PlayPushLength, without its `solved` marks). */
export interface PushLength {
  /** How far the dragged group moves, in cells. */
  by: number;
  /** The moves that make it, front unit first and the dragged group last. */
  moves: { movers: number[]; by: Xy }[];
}

/** What pushing a group one way does (playPush): each length past its straight run, nearest first. */
export interface Push {
  lengths: PushLength[];
  /** Why the length after the last one cannot be pushed. */
  refused: string;
}

const copyOf = (p: Position): Position => ({
  board: p.board,
  at: Int32Array.from(p.at),
  occ: Int16Array.from(p.occ),
});

const keyOf = (set: readonly number[]): string => [...set].sort((a, b) => a - b).join(',');

// Ties are broken by the pieces' order: units by their lowest piece.
const lowest = (unit: readonly number[]): number => Math.min(...unit);

/**
 * A push (playPush's Pusher): the pieces in the dragged group's way moved
 * ahead of it one step `d` at a time, one move per unit. Works on copies of
 * the position it is given, which it never changes, and keeps nothing on
 * the board's scratch but what nestedGroup marks with its stamps.
 */
class Pusher {
  private readonly start: Position;
  private readonly drag: readonly number[];
  private readonly dx: number;
  private readonly dy: number;
  /** One step in the push's direction, in grid cells. */
  private readonly d: number;
  /** The groups each piece moves as where the push starts: the only groups a cycle or a carried group may become. */
  private readonly startSets: number[][][];

  constructor(start: Position, drag: readonly number[], dx: number, dy: number) {
    this.start = start;
    this.drag = drag;
    this.dx = dx;
    this.dy = dy;
    this.d = dy * start.board.stride + dx;
    this.startSets = Array.from(start.at, (_, piece) => moverSets(start, piece));
  }

  /** How far the dragged group can go in a straight line before anything is in its way. */
  freeRun(): number {
    let k = 0;
    while (this.wayFree(this.start, this.drag, k + 1)) {
      k++;
    }
    return k;
  }

  /** The moves of a push of length s, in order; a string saying why when it cannot be pushed. */
  push(s: number): { movers: number[]; by: Xy }[] | string {
    const n = this.start.at.length;
    let units: number[][] = [[...this.drag]];
    for (let piece = 0; piece < n; piece++) {
      if (!this.drag.includes(piece)) {
        units.push([piece]);
      }
    }
    // each contraction joins units, so there are at most n of them
    for (let attempt = 0; attempt <= n; attempt++) {
      // stable, as the engine's
      units.sort((a, b) => lowest(a) - lowest(b));
      const amount = this.amounts(units, s);
      if (amount === null) {
        return PUSH_REFUSALS.wall;
      }
      const pending = units.flatMap((_, u) => ((amount[u] ?? 0) > 0 ? [u] : []));
      const at = copyOf(this.start);
      const order = this.greedy(units, amount, pending, at);
      if (pending.length === 0) {
        const carried = this.carry(units, amount, order);
        return this.movesOf(carried.units, carried.amount, carried.order);
      }
      const joined = this.contract(units, amount, pending, at);
      if (joined === null) {
        break;
      }
      units = joined;
    }
    return PUSH_REFUSALS.interlocked;
  }

  // the piece on the cell `k` steps on from cell `step` of piece m at q (WALL off the grid)
  private ahead(q: Position, m: number, step: number, k: number): number {
    return q.occ[(q.at[m] ?? 0) + step + k * this.d] ?? WALL;
  }

  // Whether the unit can go `a` cells straight on, through floor no other piece fills.
  private wayFree(q: Position, unit: readonly number[], a: number): boolean {
    const { cells } = q.board;
    for (let k = 1; k <= a; k++) {
      for (const m of unit) {
        for (const step of cells[m] ?? []) {
          const o = this.ahead(q, m, step, k);
          if (o === WALL || (o >= 0 && !unit.includes(o))) {
            return false;
          }
        }
      }
    }
    return true;
  }

  // The distance rule: the dragged unit moves s, every other unit as far as
  // the units whose way reaches it push it (their distance less the gap
  // between), repeated until nothing changes. Null when a unit's way meets a
  // wall. A unit's way is walked a step at a time from its cells, so the
  // first cell off the board it meets is the grid's ring of walls.
  private amounts(units: readonly (readonly number[])[], s: number): number[] | null {
    const { start } = this;
    const { cells } = start.board;
    const unitOf = new Int32Array(start.at.length);
    units.forEach((unit, u) => {
      for (const m of unit) {
        unitOf[m] = u;
      }
    });
    const amount = units.map(() => 0);
    amount[unitOf[this.drag[0] ?? 0] ?? 0] = s;
    // each distance only grows and none passes s, so this ends
    for (let changed = true; changed;) {
      changed = false;
      for (let u = 0; u < units.length; u++) {
        for (let k = 1; k <= (amount[u] ?? 0); k++) {
          for (const m of units[u] ?? []) {
            for (const step of cells[m] ?? []) {
              const o = this.ahead(start, m, step, k);
              if (o === WALL) {
                return null;
              }
              const w = o < 0 ? u : (unitOf[o] ?? u);
              if (w === u) {
                continue;
              }
              // the gap is k - 1 cells
              const need = (amount[u] ?? 0) - k + 1;
              if (need > (amount[w] ?? 0)) {
                amount[w] = need;
                changed = true;
              }
            }
          }
        }
      }
    }
    return amount;
  }

  // Whether the unit of several pieces is still a group that moves as one at q (a piece alone always is).
  private stillOne(q: Position, unit: readonly number[]): boolean {
    return unit.length === 1 || movesAsOne(q, unit);
  }

  // The greedy order: again and again the first pending unit whose straight
  // way is free and that still moves as one is moved. Moving a unit forward
  // never puts a cell in another's way that was not there, so what is left
  // pending when this stops cannot be pushed one move each. A unit of
  // several pieces goes before a piece alone: a piece moved first could come
  // to lie in its outline, making it no group the search moves. `at` ends as
  // the position reached; `pending` as the units left.
  private greedy(
    units: readonly (readonly number[])[],
    amount: readonly number[],
    pending: number[],
    at: Position,
  ): number[] {
    const order: number[] = [];
    for (let progress = true; progress && pending.length > 0;) {
      progress = false;
      for (const groups of [true, false]) {
        const i = pending.findIndex((u) => {
          const unit = units[u] ?? [];
          return (
            unit.length > 1 === groups &&
            this.wayFree(at, unit, amount[u] ?? 0) &&
            this.stillOne(at, unit)
          );
        });
        const u = pending[i];
        if (u !== undefined) {
          const a = amount[u] ?? 0;
          movePieces(at, units[u] ?? [], a * this.dx, a * this.dy);
          order.push(u);
          pending.splice(i, 1);
          progress = true;
          break;
        }
      }
    }
    return order;
  }

  // The units left pending that wait for each other: a cycle of the "is in
  // the way of" relation among them (a strongly connected set of two or
  // more) becomes the smallest group, where the push starts, that moves as
  // one, holds the whole cycle and carries from one of its pieces. The units
  // then; null when no cycle lies in such a group, or the group would split
  // a unit.
  private contract(
    units: readonly (readonly number[])[],
    amount: readonly number[],
    pending: readonly number[],
    at: Position,
  ): number[][] | null {
    const { cells } = at.board;
    const k = pending.length;
    const unitAt = (i: number): readonly number[] => units[pending[i] ?? 0] ?? [];
    // reach[i][j]: unit pending[j] fills a cell of pending[i]'s way
    const reach = Array.from({ length: k }, () => new Array<boolean>(k).fill(false));
    for (let i = 0; i < k; i++) {
      const unit = unitAt(i);
      const row = reach[i] ?? [];
      for (let step = 1; step <= (amount[pending[i] ?? 0] ?? 0); step++) {
        for (const m of unit) {
          for (const cell of cells[m] ?? []) {
            const w = this.ahead(at, m, cell, step);
            if (w < 0 || unit.includes(w)) {
              continue;
            }
            for (let j = 0; j < k; j++) {
              if (unitAt(j).includes(w)) {
                row[j] = true;
              }
            }
          }
        }
      }
    }
    // the closure: who waits, directly or not, for whom
    for (let m = 0; m < k; m++) {
      for (let i = 0; i < k; i++) {
        const row = reach[i] ?? [];
        for (let j = 0; j < k && row[m] === true; j++) {
          if (reach[m]?.[j] === true) {
            row[j] = true;
          }
        }
      }
    }
    const placed = new Array<boolean>(k).fill(false);
    for (let i = 0; i < k; i++) {
      if (placed[i] === true || reach[i]?.[i] !== true) {
        continue;
      }
      // the cycle through pending[i]: every unit both ways reachable
      const cycle: number[] = [];
      for (let j = 0; j < k; j++) {
        if (j === i || (reach[i]?.[j] === true && reach[j]?.[i] === true)) {
          placed[j] = true;
          cycle.push(...unitAt(j));
        }
      }
      cycle.sort((a, b) => a - b);
      let best: readonly number[] | null = null;
      for (const piece of cycle) {
        for (const set of this.startSets[piece] ?? []) {
          if (cycle.every((c) => set.includes(c)) && (best === null || set.length < best.length)) {
            best = set;
          }
        }
      }
      if (best === null) {
        continue;
      }
      // the units it touches must lie wholly in it
      const group = best;
      const kept: number[][] = [];
      let inside = 0;
      for (const unit of units) {
        const inGroup = unit.filter((m) => group.includes(m)).length;
        if (inGroup === 0) {
          kept.push([...unit]);
        } else if (inGroup === unit.length) {
          inside += unit.length;
        }
      }
      if (inside !== group.length) {
        return null;
      }
      kept.push([...group]);
      return kept;
    }
    return null;
  }

  // Groups whose pieces all move by one distance carried as one move: each
  // group the search moves as where the push starts, of several units that
  // fill it, largest first. The order is made again; when none is found the
  // units stay as they were.
  private carry(
    units: number[][],
    amount: number[],
    order: number[],
  ): { units: number[][]; amount: number[]; order: number[] } {
    const same = { units, amount, order };
    const pieceAmount = new Int32Array(this.start.at.length);
    units.forEach((unit, u) => {
      for (const m of unit) {
        pieceAmount[m] = amount[u] ?? 0;
      }
    });
    const groups: number[][] = [];
    const seen = new Set<string>();
    pieceAmount.forEach((a, piece) => {
      if (a === 0) {
        return;
      }
      for (const set of this.startSets[piece] ?? []) {
        const key = keyOf(set);
        if (set.length > 1 && !seen.has(key)) {
          seen.add(key);
          groups.push(set);
        }
      }
    });
    // stable, as the engine's
    groups.sort((a, b) => b.length - a.length);
    let next = units;
    let nextAmount = amount;
    let carried = false;
    for (const g of groups) {
      const a = pieceAmount[g[0] ?? 0] ?? 0;
      if (g.some((m) => pieceAmount[m] !== a)) {
        continue;
      }
      const inside: number[] = [];
      let filled = 0;
      next.forEach((unit, u) => {
        if (unit.every((m) => g.includes(m))) {
          inside.push(u);
          filled += unit.length;
        }
      });
      if (filled !== g.length || inside.length < 2) {
        continue;
      }
      const joined: number[][] = [];
      const joinedAmount: number[] = [];
      next.forEach((unit, u) => {
        if (!inside.includes(u)) {
          joined.push(unit);
          joinedAmount.push(nextAmount[u] ?? 0);
        }
      });
      joined.push([...g]);
      joinedAmount.push(a);
      next = joined;
      nextAmount = joinedAmount;
      carried = true;
    }
    if (!carried) {
      return same;
    }
    // the same order rule, ties by the pieces' order
    const perm = next
      .map((_, u) => u)
      .sort((a, b) => lowest(next[a] ?? []) - lowest(next[b] ?? []));
    const sortedUnits = perm.map((u) => next[u] ?? []);
    const sortedAmount = perm.map((u) => nextAmount[u] ?? 0);
    const pending = sortedUnits.flatMap((_, u) => ((sortedAmount[u] ?? 0) > 0 ? [u] : []));
    const again = this.greedy(sortedUnits, sortedAmount, pending, copyOf(this.start));
    if (pending.length > 0) {
      return same;
    }
    return { units: sortedUnits, amount: sortedAmount, order: again };
  }

  // The moves of the units in order; the dragged unit's pieces as given.
  private movesOf(
    units: readonly (readonly number[])[],
    amount: readonly number[],
    order: readonly number[],
  ): { movers: number[]; by: Xy }[] {
    const dragKey = keyOf(this.drag);
    return order.map((u) => {
      const unit = units[u] ?? [];
      const a = amount[u] ?? 0;
      return {
        movers: keyOf(unit) === dragKey ? [...this.drag] : [...unit],
        by: [a * this.dx, a * this.dy],
      };
    });
  }
}

/**
 * What a drag of the group `movers` past the last cell it can reach in a
 * straight line does at the position (playPush): it pushes the pieces in
 * its way ahead of it, one step `direction` at a time, one move per unit
 * pushed. Each length past the group's straight free run, nearest first,
 * with its moves (front unit first, the group last), up to the first
 * length that cannot be pushed, whose reason is `refused`. A RangeError in
 * the engine's words when the movers name pieces the problem does not
 * have, are no group that moves as one, or the direction is not one step
 * in the layer (the engine's invalid_argument). The position is not
 * changed.
 */
export function pushAt(p: Position, movers: readonly number[], direction: readonly number[]): Push {
  const n = p.at.length;
  const named = new Set<number>();
  for (const m of movers) {
    if (!Number.isInteger(m) || m < 0 || m >= n || named.has(m)) {
      throw new RangeError(PUSH_REFUSALS.names);
    }
    named.add(m);
  }
  if (named.size === 0) {
    throw new RangeError(PUSH_REFUSALS.names);
  }
  if (!movesAsOne(p, movers)) {
    throw new RangeError(PUSH_REFUSALS.notAsOne);
  }
  const [x, y, z = 0] = direction;
  if (
    direction.length < 2 ||
    direction.length > 3 ||
    x === undefined ||
    y === undefined ||
    z !== 0 ||
    Math.abs(x) + Math.abs(y) !== 1 ||
    !Number.isInteger(x) ||
    !Number.isInteger(y)
  ) {
    throw new RangeError(PUSH_REFUSALS.direction);
  }
  // `| 0`: a -0 of the direction is no part of a move's shift
  const pusher = new Pusher(copyOf(p), [...movers], x | 0, y | 0);
  const out: Push = { lengths: [], refused: '' };
  // every length ends in a wall at the latest, where the group leaves the board
  for (let s = pusher.freeRun() + 1; ; s++) {
    const moves = pusher.push(s);
    if (typeof moves === 'string') {
      out.refused = moves;
      return out;
    }
    out.lengths.push({ by: s, moves });
  }
}

/**
 * What pushing the group `movers` one step `direction` at a time does at
 * the position `places` (pushAt). A RangeError when the places are no
 * position of the problem, or the push is none (pushAt).
 */
export function push(
  problem: ProblemSnapshot,
  places: Places,
  movers: readonly number[],
  direction: readonly number[],
): Push {
  return pushAt(positionAt(problem, places), movers, direction);
}
