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

/** One move of a push: the pieces that go as one and how far. */
type PushMove = { movers: number[]; by: Xy };

// no order: more moves than any push has
const NONE = 1 << 20;
// the search gave up: more states than MOST_STATES
const GAVE_UP = NONE + 1;
// the most states the search over the orders of one part looks at before it takes the first move it finds at each one
const MOST_STATES = 500;

/** The search over orders for one set of units and distances (Pusher's Orders). */
interface Orders {
  readonly units: readonly (readonly number[])[];
  readonly amount: readonly number[];
  /** The unit of each piece. */
  readonly unitOf: Int32Array;
  /** Each unit that is one piece whose moves change no group (inert). */
  readonly free: boolean[];
  /** The units of the part searched. */
  active: boolean[];
  /** For each set of units moved (after the free ones went): the fewest moves left and the move that starts them. */
  readonly best: Map<string, { least: number; first: number[] }>;
}

const movedKey = (moved: readonly boolean[]): string => moved.map((m) => (m ? '1' : '0')).join('');

/**
 * A push (playPush's Pusher): the pieces in the dragged group's way moved
 * ahead of it one step `d` at a time, one move per unit: the least
 * distances any order of straight moves, each piece in at most one, can
 * give (pieces that wait for each other moving together), and of the
 * orders that give them one of the fewest moves (SLIDE-PUSH-PLAN.md's "Why
 * it is right"). Works on copies of the position it is given, which it
 * never changes, and keeps nothing on the board's scratch but what
 * nestedGroup marks with its stamps.
 */
class Pusher {
  private readonly start: Position;
  private readonly drag: readonly number[];
  private readonly dragKey: string;
  private readonly dx: number;
  private readonly dy: number;
  /** One step in the push's direction, in grid cells. */
  private readonly d: number;
  /** The groups each piece moves as where the push starts: the groups a cycle no order can push may become. */
  private readonly startSets: number[][][];

  constructor(start: Position, drag: readonly number[], dx: number, dy: number) {
    this.start = start;
    this.drag = drag;
    this.dragKey = keyOf(drag);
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
  push(s: number): PushMove[] | string {
    const n = this.start.at.length;
    let units: number[][] = [[...this.drag]];
    for (let piece = 0; piece < n; piece++) {
      if (!this.drag.includes(piece)) {
        units.push([piece]);
      }
    }
    // whether every unit joined so far lies in a group the search moves as where the push starts
    const groups = { all: true };
    // each pass but the last joins units, so there are at most n of them
    for (let pass = 0; pass <= n; pass++) {
      // stable, as the engine's
      units.sort((a, b) => lowest(a) - lowest(b));
      const amount = this.amounts(units, s);
      if (amount === null) {
        // the distance rule meets a wall, or pieces that go as one would; pieces that cannot go as one are interlocked
        if (!groups.all) {
          break;
        }
        return PUSH_REFUSALS.wall;
      }
      const joined = this.joinCycles(units, amount, groups);
      if (joined !== null) {
        units = joined;
        continue;
      }
      const moves = this.fewestOrder(units, amount);
      if (moves !== null) {
        return moves;
      }
      const carried = this.joinGroup(units);
      if (carried === null) {
        break;
      }
      units = carried;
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

  private unitsOf(units: readonly (readonly number[])[]): Int32Array {
    const unitOf = new Int32Array(this.start.at.length);
    units.forEach((unit, u) => {
      for (const m of unit) {
        unitOf[m] = u;
      }
    });
    return unitOf;
  }

  // The distance rule: the dragged unit moves s, every other unit as far as
  // the units whose way reaches it push it (their distance less the gap
  // between), repeated until nothing changes. Null when a unit's way meets a
  // wall. A unit's way is walked a step at a time from its cells, so the
  // first cell off the board it meets is the grid's ring of walls.
  private amounts(units: readonly (readonly number[])[], s: number): number[] | null {
    const { start } = this;
    const { cells } = start.board;
    const unitOf = this.unitsOf(units);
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

  // waits[u][v]: unit v fills a cell of u's way where the push starts, each
  // unit going its distance, so v moves before u or with it.
  private waitsOf(units: readonly (readonly number[])[], amount: readonly number[]): boolean[][] {
    const { start } = this;
    const { cells } = start.board;
    const unitOf = this.unitsOf(units);
    const waits = units.map(() => new Array<boolean>(units.length).fill(false));
    units.forEach((unit, u) => {
      const row = waits[u] ?? [];
      for (let k = 1; k <= (amount[u] ?? 0); k++) {
        for (const m of unit) {
          for (const step of cells[m] ?? []) {
            const w = this.ahead(start, m, step, k);
            if (w >= 0 && unitOf[w] !== u) {
              row[unitOf[w] ?? 0] = true;
            }
          }
        }
      }
    });
    return waits;
  }

  // the closure of a "waits for" relation: who waits, directly or not, for whom
  private static closure(waits: boolean[][]): boolean[][] {
    const k = waits.length;
    for (let m = 0; m < k; m++) {
      for (let i = 0; i < k; i++) {
        const row = waits[i] ?? [];
        for (let j = 0; j < k && row[m] === true; j++) {
          if (waits[m]?.[j] === true) {
            row[j] = true;
          }
        }
      }
    }
    return waits;
  }

  // Units that wait for each other, a cycle of "fills a cell of the other's
  // way" with each unit going its distance, can only go in one move, so by
  // one distance: each strongly connected set of two or more becomes one
  // unit. The units then, null when none did; `groups.all` made false when
  // one lies in no group the search moves as where the push starts.
  private joinCycles(
    units: readonly (readonly number[])[],
    amount: readonly number[],
    groups: { all: boolean },
  ): number[][] | null {
    const k = units.length;
    const waits = Pusher.closure(this.waitsOf(units, amount));
    const joined: number[][] = [];
    const placed = new Array<boolean>(k).fill(false);
    let any = false;
    for (let i = 0; i < k; i++) {
      if (placed[i] === true) {
        continue;
      }
      const unit: number[] = [];
      for (let j = i; j < k; j++) {
        if (j === i || (waits[i]?.[j] === true && waits[j]?.[i] === true)) {
          placed[j] = true;
          unit.push(...(units[j] ?? []));
        }
      }
      if (unit.length > (units[i] ?? []).length) {
        any = true;
        groups.all = groups.all && this.inStartGroup(unit);
      }
      joined.push(unit);
    }
    return any ? joined : null;
  }

  // Whether the pieces lie in one group the search moves as where the push starts.
  private inStartGroup(pieces: readonly number[]): boolean {
    return this.startSets.some((sets) => sets.some((set) => pieces.every((m) => set.includes(m))));
  }

  // When no order gives the distances: the first unit of several pieces,
  // other than the dragged group, that a larger group the search moves as
  // where the push starts holds, with whole units besides, becomes the
  // smallest such group, whose pieces then move by one distance. The units
  // then; null when there is none.
  private joinGroup(units: readonly (readonly number[])[]): number[][] | null {
    const unitOf = this.unitsOf(units);
    for (const unit of units) {
      if (unit.length < 2 || keyOf(unit) === this.dragKey) {
        continue;
      }
      let best: readonly number[] | null = null;
      for (const piece of unit) {
        for (const set of this.startSets[piece] ?? []) {
          const whole = set.every((m) =>
            (units[unitOf[m] ?? 0] ?? []).every((q) => set.includes(q)),
          );
          if (
            set.length > unit.length &&
            unit.every((m) => set.includes(m)) &&
            whole &&
            (best === null || set.length < best.length)
          ) {
            best = set;
          }
        }
      }
      if (best === null) {
        continue;
      }
      const group = best;
      const kept = units
        .filter((other) => !group.includes(other[0] ?? -1))
        .map((other) => [...other]);
      kept.push([...group]);
      return kept;
    }
    return null;
  }

  // The pieces [q, p] with p in a hole of q's outline at places they can
  // hold at one time, each before or after its move (`after[u][v]`: unit u
  // moves after unit v, so u's place after its move never meets v's
  // before): where a move of one can change the groups the other moves in.
  // A piece in no such pair is inert: its moves change no group the search
  // moves as.
  private holdings(
    units: readonly (readonly number[])[],
    amount: readonly number[],
    after: readonly (readonly boolean[])[],
  ): [number, number][] {
    const { start } = this;
    const { cells, holes } = start.board;
    const n = start.at.length;
    const unitOf = this.unitsOf(units);
    const moves = (p: number): number => amount[unitOf[p] ?? 0] ?? 0;
    // the cells of a piece at its place before (false) or after its move, from its cells or its holes
    const cellsAt = (p: number, moved: boolean, of: Int32Array): number[] => {
      const corner = (start.at[p] ?? 0) + (moved ? moves(p) * this.d : 0);
      return Array.from(of, (step) => corner + step);
    };
    // whether q's place (moved or not) and p's can be held at one time
    const together = (q: number, qMoved: boolean, p: number, pMoved: boolean): boolean => {
      const uq = unitOf[q] ?? 0;
      const up = unitOf[p] ?? 0;
      if (qMoved === pMoved) {
        return true;
      }
      return uq !== up && (pMoved ? after[up]?.[uq] !== true : after[uq]?.[up] !== true);
    };
    const pairs: [number, number][] = [];
    for (let q = 0; q < n; q++) {
      const own = holes[q] ?? new Int32Array(0);
      for (let p = 0; p < n && own.length > 0; p++) {
        let holds = false;
        for (const qMoved of [false, true]) {
          for (const pMoved of [false, true]) {
            if (
              holds ||
              p === q ||
              (qMoved && moves(q) === 0) ||
              (pMoved && moves(p) === 0) ||
              !together(q, qMoved, p, pMoved)
            ) {
              continue;
            }
            const hole = cellsAt(q, qMoved, own);
            holds = cellsAt(p, pMoved, cells[p] ?? new Int32Array(0)).some((i) => hole.includes(i));
          }
        }
        if (holds) {
          pairs.push([q, p]);
        }
      }
    }
    return pairs;
  }

  // The move of a group by `a`: the dragged group's pieces as given.
  private moveOf(movers: readonly number[], a: number): PushMove {
    return {
      movers: keyOf(movers) === this.dragKey ? [...this.drag] : [...movers],
      by: [a * this.dx, a * this.dy],
    };
  }

  // The position with the units moved.
  private placed(o: Orders, moved: readonly boolean[]): Position {
    const at = copyOf(this.start);
    moved.forEach((m, u) => {
      if (m) {
        const a = o.amount[u] ?? 0;
        movePieces(at, o.units[u] ?? [], a * this.dx, a * this.dy);
      }
    });
    return at;
  }

  // Whether every unit of the part that moves has moved.
  private static done(o: Orders, moved: readonly boolean[]): boolean {
    return moved.every((m, u) => m || o.active[u] !== true || (o.amount[u] ?? 0) === 0);
  }

  // The free units go as soon as their way is free, the first in the
  // pieces' order each time: moving a unit forward never puts a cell in the
  // way of a unit still to move, and a free unit changes no group, so some
  // order of the fewest moves makes its move at once.
  private freeGo(o: Orders, moved: boolean[], at: Position, out: PushMove[] | null): void {
    for (let progress = true; progress;) {
      progress = false;
      for (let u = 0; u < moved.length; u++) {
        const a = o.amount[u] ?? 0;
        const unit = o.units[u] ?? [];
        if (
          o.active[u] === true &&
          moved[u] !== true &&
          a > 0 &&
          o.free[u] === true &&
          this.wayFree(at, unit, a)
        ) {
          movePieces(at, unit, a * this.dx, a * this.dy);
          moved[u] = true;
          out?.push(this.moveOf(unit, a));
          progress = true;
          break;
        }
      }
    }
  }

  // The moves that can be made at `at`: each group the search moves as
  // there that is whole units of the part still to move, all of one
  // distance, whose straight way is free. Groups of several pieces first,
  // then the pieces' order.
  private movesAt(o: Orders, moved: readonly boolean[], at: Position): number[][] {
    const groups: number[][] = [];
    const singles: number[][] = [];
    const seen = new Set<string>();
    for (let piece = 0; piece < at.at.length; piece++) {
      const u = o.unitOf[piece] ?? 0;
      const a = o.amount[u] ?? 0;
      if (o.active[u] !== true || moved[u] === true || a === 0) {
        continue;
      }
      for (const set of moverSets(at, piece)) {
        const touched: number[] = [];
        let covered = 0;
        let ok = true;
        for (const m of set) {
          const v = o.unitOf[m] ?? 0;
          if (o.active[v] !== true || moved[v] === true || o.amount[v] !== a) {
            ok = false;
            break;
          }
          if (!touched.includes(v)) {
            touched.push(v);
            covered += (o.units[v] ?? []).length;
          }
        }
        // a unit only partly in the group would be split
        if (!ok || covered !== set.length) {
          continue;
        }
        const key = keyOf(set);
        if (seen.has(key)) {
          continue;
        }
        seen.add(key);
        if (this.wayFree(at, set, a)) {
          (set.length > 1 ? groups : singles).push(set);
        }
      }
    }
    return [...groups, ...singles];
  }

  // The fewest moves that finish the part from the units `moved` (a copy is
  // changed); NONE when no order does, GAVE_UP past MOST_STATES.
  private fewest(o: Orders, moved: boolean[]): number {
    const at = this.placed(o, moved);
    const before = moved.filter(Boolean).length;
    this.freeGo(o, moved, at, null);
    const went = moved.filter(Boolean).length - before;
    if (Pusher.done(o, moved)) {
      return went;
    }
    const key = movedKey(moved);
    const had = o.best.get(key);
    if (had !== undefined) {
      return had.least >= NONE ? NONE : went + had.least;
    }
    if (o.best.size >= MOST_STATES) {
      return GAVE_UP;
    }
    let least = NONE;
    let first: number[] = [];
    for (const set of this.movesAt(o, moved, at)) {
      const next = [...moved];
      for (const m of set) {
        next[o.unitOf[m] ?? 0] = true;
      }
      const rest = this.fewest(o, next);
      if (rest === GAVE_UP) {
        return GAVE_UP;
      }
      if (rest < NONE && rest + 1 < least) {
        least = rest + 1;
        first = set;
        // no order finishes in fewer than one move
        if (least === 1) {
          break;
        }
      }
    }
    o.best.set(key, { least, first });
    return least >= NONE ? NONE : went + least;
  }

  // The moves of one part from the units `moved`, an order of the fewest
  // (past MOST_STATES, the first move found at each state); null when no
  // order makes them.
  private partOrder(o: Orders, moved: boolean[]): PushMove[] | null {
    o.best.clear();
    const least = this.fewest(o, [...moved]);
    if (least >= NONE && least !== GAVE_UP) {
      return null;
    }
    const moves: PushMove[] = [];
    const at = this.placed(o, moved);
    for (;;) {
      this.freeGo(o, moved, at, moves);
      if (Pusher.done(o, moved)) {
        return moves;
      }
      const set =
        least === GAVE_UP ? this.movesAt(o, moved, at)[0] : o.best.get(movedKey(moved))?.first;
      if (set === undefined || set.length === 0) {
        return null;
      }
      const a = o.amount[o.unitOf[set[0] ?? 0] ?? 0] ?? 0;
      moves.push(this.moveOf(set, a));
      movePieces(at, set, a * this.dx, a * this.dy);
      for (const m of set) {
        moved[o.unitOf[m] ?? 0] = true;
      }
    }
  }

  // An order of the fewest moves that moves each unit by its distance, a
  // group the search moves as at each move; null when there is no such
  // order. The units fall into parts that cannot change each other's moves:
  // no unit of one in the way of another's, no piece of one in a hole of
  // another's (pieces that stay joining the parts they touch), but for the
  // dragged unit, which every unit pushed goes before. Each part is searched
  // alone, the dragged unit's last with the others moved; their moves are
  // then made in turn, of the parts' next moves whose way is free a group of
  // several pieces first, then the pieces' order.
  private fewestOrder(
    units: readonly (readonly number[])[],
    amount: readonly number[],
  ): PushMove[] | null {
    const n = this.start.at.length;
    const k = units.length;
    const unitOf = this.unitsOf(units);
    // the parts: pieces joined by a unit, a wait or a hole
    const root = Array.from({ length: n }, (_, p) => p);
    const find = (p: number): number => {
      let r = p;
      while (root[r] !== r) {
        root[r] = root[root[r] ?? r] ?? r;
        r = root[r] ?? r;
      }
      return r;
    };
    const join = (p: number, q: number): void => {
      root[find(p)] = find(q);
    };
    const dragUnit = unitOf[this.drag[0] ?? 0] ?? 0;
    const waits = this.waitsOf(units, amount);
    units.forEach((unit, u) => {
      for (const m of unit) {
        join(m, unit[0] ?? m);
      }
      for (let v = 0; v < k && u !== dragUnit; v++) {
        if (waits[u]?.[v] === true) {
          join(unit[0] ?? 0, units[v]?.[0] ?? 0);
        }
      }
    });
    // who moves after whom: the waits, directly or not
    const after = Pusher.closure(waits.map((row) => [...row]));
    const inert = new Array<boolean>(n).fill(true);
    for (const [q, p] of this.holdings(units, amount, after)) {
      join(q, p);
      inert[q] = false;
      inert[p] = false;
    }
    const o: Orders = {
      units,
      amount,
      unitOf,
      free: units.map((unit) => unit.length === 1 && inert[unit[0] ?? 0] === true),
      active: [],
      best: new Map(),
    };
    // each part's units that move, the parts in the order of their first unit, the dragged unit's last
    const parts: number[][] = [];
    const partRoot: number[] = [];
    units.forEach((unit, u) => {
      if ((amount[u] ?? 0) === 0) {
        return;
      }
      const r = find(unit[0] ?? 0);
      const at = partRoot.indexOf(r);
      if (at < 0) {
        partRoot.push(r);
        parts.push([u]);
      } else {
        parts[at]?.push(u);
      }
    });
    const dragRoot = find(this.drag[0] ?? 0);
    const ordered = [
      ...parts.filter((part) => find(units[part[0] ?? 0]?.[0] ?? 0) !== dragRoot),
      ...parts.filter((part) => find(units[part[0] ?? 0]?.[0] ?? 0) === dragRoot),
    ];
    const orders: PushMove[][] = [];
    for (const [i, part] of ordered.entries()) {
      const active = new Array<boolean>(k).fill(false);
      for (const u of part) {
        active[u] = true;
      }
      o.active = active;
      // the dragged unit's part with the others moved
      const last = i === ordered.length - 1;
      const moves = this.partOrder(
        o,
        units.map((_, u) => last && !active[u] && (amount[u] ?? 0) > 0),
      );
      if (moves === null) {
        return null;
      }
      orders.push(moves);
    }
    // the parts' moves in turn
    const moves: PushMove[] = [];
    const next = orders.map(() => 0);
    const at = copyOf(this.start);
    const rank = (m: PushMove): [number, number] => [m.movers.length > 1 ? 0 : 1, lowest(m.movers)];
    for (;;) {
      let pick = -1;
      let more = false;
      for (let i = 0; i < orders.length; i++) {
        const m = orders[i]?.[next[i] ?? 0];
        if (m === undefined) {
          continue;
        }
        more = true;
        if (!this.wayFree(at, m.movers, Math.abs(m.by[0]) + Math.abs(m.by[1]))) {
          continue;
        }
        const was = pick < 0 ? undefined : orders[pick]?.[next[pick] ?? 0];
        const [g, l] = rank(m);
        const [wg, wl] = was === undefined ? [2, 0] : rank(was);
        if (g < wg || (g === wg && l < wl)) {
          pick = i;
        }
      }
      if (!more) {
        return moves;
      }
      const m = orders[pick]?.[next[pick] ?? 0];
      if (m === undefined) {
        // the engine asserts a part's next move is never kept waiting by the others
        throw new Error("a part's next move is kept waiting by the others");
      }
      next[pick] = (next[pick] ?? 0) + 1;
      movePieces(at, m.movers, m.by[0], m.by[1]);
      moves.push(m);
    }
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
