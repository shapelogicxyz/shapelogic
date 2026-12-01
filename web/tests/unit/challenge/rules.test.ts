// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge's play rules (src/challenge/rules/) on boards small enough
// to check by hand: a piece alone and round a corner, a cup that carries
// its piece, a piece shut in a ring, cups in cups, the one-way move of
// decision 0033 (a group closes round a piece and cannot go back as it
// came), the goal with copies on either goal, and what is refused, in the
// engine's words. tests/engine/challenge-parity.test.ts holds the same
// rules to the engine itself; here no engine runs.

import { describe, expect, it } from 'vitest';

import { CHALLENGES, problemOf } from '../../../src/challenge/challenges.ts';
import {
  boardOf,
  movePieces,
  placesOf,
  positionOf,
  startPosition,
} from '../../../src/challenge/rules/board.ts';
import type { Position } from '../../../src/challenge/rules/board.ts';
import {
  checkMove,
  checkMoveAt,
  isGoal,
  nestedGroup,
  reach,
  reachableShifts,
  reachAt,
  REFUSALS,
  replay,
  replayFrom,
  routeAt,
  routes,
  routesFrom,
} from '../../../src/challenge/rules/play.ts';
import type { RulesMove } from '../../../src/challenge/rules/play.ts';
import type { ProblemSnapshot, Xy } from '../../../src/challenge/snapshot.ts';
import { made, newGame, placesAt } from '../../../src/renderer/play/game.ts';
import type { Move } from '../../../src/renderer/play/game.ts';
import { randomGame, replayTime } from '../../../tools/challenge-replay-time.ts';
import { pictureProblem, PICTURES } from '../../helpers/pictures.ts';
import type { Picture } from '../../helpers/pictures.ts';

// a problem from a picture drawn here
const problem = (start: readonly string[], extras: Omit<Picture, 'start'> = {}): ProblemSnapshot =>
  pictureProblem({ start, ...extras });

// places, corners or shifts from text: '1,1 2,0' is [[1, 1], [2, 0]]
const pairs = (text: string): Xy[] =>
  text.split(' ').map((word): Xy => {
    const [x, y] = word.split(',').map(Number);
    return [x ?? 0, y ?? 0];
  });

const startOf = (p: ProblemSnapshot): Xy[] => p.pieces.map((q): Xy => [q.at[0], q.at[1]]);

// the groups of a reach as text: "movers: dx,dy dx,dy ..."
const shown = (groups: readonly { movers: number[]; stops: { by: Xy }[] }[]): string[] =>
  groups.map((g) => `${g.movers.join('+')}: ${g.stops.map((s) => s.by.join(',')).join(' ')}`);

const moversOf = (groups: readonly { movers: number[] }[]): number[][] =>
  groups.map((g) => g.movers);

describe('a piece alone', () => {
  it('goes anywhere it can reach in one move, nearest first, each step in the order up, down, left, right', () => {
    const p = problem(['a..', '...']);
    expect(shown(reach(p, startOf(p), 0))).toEqual(['0: 0,1 1,0 1,1 2,0 2,1']);
  });

  it('goes round a corner in one move, and not through a wall or a piece', () => {
    const p = pictureProblem(PICTURES.corridor);
    const groups = reach(p, startOf(p), 0);
    expect(shown(groups)).toEqual(['0: 1,0 1,1 1,2 2,2 3,2 4,2 4,1 4,0 3,0']);
    // round two corners, one move
    expect(checkMove(p, startOf(p), { movers: [0], by: [4, 2] })).toBe('');
    expect(replay(p, [{ movers: [0], by: [3, 0] }])).toEqual({
      ok: true,
      at: 1,
      why: '',
      solved: false,
    });
    // on a wall, on a piece, off the board
    for (const by of pairs('2,0 3,1 -1,0 0,3 40,0')) {
      expect(checkMove(p, startOf(p), { movers: [0], by }), String(by)).toBe(REFUSALS.pieceCannot);
    }
    // b has only its room when a stands in the door
    const shut = replay(p, [
      { movers: [0], by: [1, 2] },
      { movers: [1], by: [1, 0] },
      { movers: [1], by: [-2, 1] },
    ]);
    expect(shut).toEqual({ ok: true, at: 3, why: '', solved: false });
    const door = replay(p, [
      { movers: [0], by: [2, 2] },
      { movers: [1], by: [-2, 1] },
    ]);
    expect(door).toEqual({ ok: false, at: 1, why: REFUSALS.pieceCannot, solved: false });
  });

  it('goes round the corners by the route of fewest straight runs, which a replay draws', () => {
    const p = pictureProblem(PICTURES.corridor);
    const at = startPosition(boardOf(p));
    expect(routeAt(at, [0], [3, 0])).toEqual(pairs('0,0 1,0 1,2 4,2 4,0 3,0'));
    expect(routeAt(at, [0], [1, 2])).toEqual(pairs('0,0 1,0 1,2'));
    // a run goes past a corner reached already: straight down the corridor's side
    expect(routeAt(at, [0], [1, 1])).toEqual(pairs('0,0 1,0 1,1'));
    // what cannot be reached has no route
    expect(routeAt(at, [0], [2, 0])).toEqual([]);
    expect(routeAt(at, [0], [40, 0])).toEqual([]);
    // the routes of a game, each from where the one before left the piece, up to the first refused
    expect(
      routes(p, [
        { movers: [0], by: [1, 2] },
        { movers: [0], by: [2, -2] },
        { movers: [0], by: [-1, 0] },
        { movers: [0], by: [1, 0] },
      ]),
    ).toEqual([pairs('0,0 1,0 1,2'), pairs('0,0 3,0 3,-2 2,-2')]);
  });

  it('that fills its room cannot move', () => {
    const p = problem(['aa#', 'aa#', '##.']);
    expect(shown(reach(p, startOf(p), 0))).toEqual(['0: ']);
  });
});

describe('a cup and its piece', () => {
  // the cup opens upward; a sits in its pocket (the picture's cup without its loose piece)
  const p = problem(['.....', 'cac..', 'ccc..'], { order: 'ca' });
  const [CUP, A] = [0, 1];

  it('the cup alone is held by what it holds; with it, it moves', () => {
    expect(shown(reach(p, startOf(p), CUP))).toEqual([
      `${String(CUP)}: `,
      `${String(CUP)}+${String(A)}: 0,-1 1,0 1,-1 2,0 2,-1`,
    ]);
  });

  it('the piece leaves through the opening alone, or takes the cup along', () => {
    const groups = reach(p, startOf(p), A);
    // alone first, then the cup's group, the cup first: the cup's move
    expect(moversOf(groups)).toEqual([[A], [CUP, A]]);
    expect(groups[0]?.stops.map((s) => s.by)).toContainEqual([3, 1]);
    expect(groups[0]?.stops.map((s) => s.by)).not.toContainEqual([-1, 0]);
    expect(groups[1]?.stops).toEqual(reach(p, startOf(p), CUP)[1]?.stops);
  });

  it('carryFirst gives the groups the other way round', () => {
    expect(moversOf(reach(p, startOf(p), A, true))).toEqual([[CUP, A], [A]]);
    expect(moversOf(reach(p, startOf(p), A, false))).toEqual([[A], [CUP, A]]);
  });

  it('a move names a group in any order, and no other pieces', () => {
    const at = startOf(p);
    expect(checkMove(p, at, { movers: [A, CUP], by: [2, -1] })).toBe('');
    expect(checkMove(p, at, { movers: [CUP, A], by: [2, -1] })).toBe('');
    // the cup alone is a group too: it cannot get past its piece
    expect(checkMove(p, at, { movers: [CUP], by: [1, 0] })).toBe(REFUSALS.pieceCannot);
    expect(checkMove(p, at, { movers: [CUP, A], by: [0, 1] })).toBe(REFUSALS.piecesCannot);
    // once the piece is out, the two are no group
    const out = [at[CUP] ?? [0, 0], [3, 1]];
    expect(checkMove(p, out, { movers: [CUP, A], by: [0, -1] })).toBe(REFUSALS.notAsOne);
    expect(moversOf(reach(p, out, A))).toEqual([[A]]);
    expect(moversOf(reach(p, out, CUP))).toEqual([[CUP]]);
    // the empty cup goes up; the piece that left stands in its way to the right
    expect(shown(reach(p, out, CUP))).toEqual(['0: 0,-1']);
    expect(checkMove(p, out, { movers: [CUP], by: [1, -1] })).toBe(REFUSALS.pieceCannot);
  });

  it('a cup can slide off its piece through its opening', () => {
    // the opening downward: the cup lifts off, the piece stays
    const q = pictureProblem(PICTURES.lid);
    expect(shown(reach(q, startOf(q), 0))).toEqual(['0: 0,-1', '0+1: 0,-1 0,1']);
    const lifted = replay(q, [{ movers: [0], by: [0, -1] }]);
    expect(lifted.ok).toBe(true);
    // a piece that merely touches is not nested
    expect(moversOf(reach(q, pairs('0,0 1,2'), 0))).toEqual([[0]]);
  });
});

describe('a piece shut in', () => {
  const p = pictureProblem(PICTURES.ring);

  it('cannot leave a closed pocket; the ring carries it', () => {
    expect(shown(reach(p, startOf(p), 1))).toEqual(['1: ', '0+1: 1,0 2,0']);
    expect(shown(reach(p, startOf(p), 0))).toEqual(['0: ', '0+1: 1,0 2,0']);
    expect(checkMove(p, startOf(p), { movers: [1], by: [2, 0] })).toBe(REFUSALS.pieceCannot);
    expect(checkMove(p, startOf(p), { movers: [1, 0], by: [2, 0] })).toBe('');
  });

  it('moves inside a roomy pocket alone', () => {
    const q = problem(['rrrr', 'ra.r', 'rrrr'], { order: 'ra' });
    expect(shown(reach(q, startOf(q), 1))).toEqual(['1: 1,0', '0+1: ']);
  });
});

describe('cups in cups', () => {
  // a in the small ring s in the big ring B; the list is a, B, s
  const p = pictureProblem(PICTURES.cupsInCups);
  const [A, BIG, SMALL] = [0, 1, 2];

  it("a group is the outer piece first, then what each member holds in the list's order", () => {
    const position = startPosition(boardOf(p));
    expect(nestedGroup(position, BIG)).toEqual([BIG, A, SMALL]);
    expect(nestedGroup(position, SMALL)).toEqual([SMALL, A]);
    expect(nestedGroup(position, A)).toEqual([A]);
  });

  it('a nested piece also has the groups of the pieces it is nested in, smallest first', () => {
    expect(moversOf(reach(p, startOf(p), A))).toEqual([[A], [SMALL, A], [BIG, A, SMALL]]);
    expect(moversOf(reach(p, startOf(p), SMALL))).toEqual([[SMALL], [SMALL, A], [BIG, A, SMALL]]);
    expect(moversOf(reach(p, startOf(p), BIG))).toEqual([[BIG], [BIG, A, SMALL]]);
    expect(shown(reach(p, startOf(p), A)).at(-1)).toBe('1+0+2: 1,0 2,0');
    expect(moversOf(reach(p, startOf(p), A, true))).toEqual([[BIG, A, SMALL], [SMALL, A], [A]]);
  });

  it("a group follows the nesting inward, past what the outer piece's outline reaches", () => {
    // B's outline holds s (each cell between B's cells above and below) but not a
    const q = pictureProblem(PICTURES.chain);
    const [B, S, INNER] = [0, 1, 2];
    const position = startPosition(boardOf(q));
    // B's holes: between its two top parts, and above its floor under them; not a's cell [2, 1]
    const { holes, stride } = boardOf(q);
    expect(Array.from(holes[B] ?? [])).toEqual([2, stride + 1, stride + 3, stride + 4]);
    expect(nestedGroup(position, B)).toEqual([B, S, INNER]);
    expect(nestedGroup(position, S)).toEqual([S, INNER]);
    expect(moversOf(reach(q, startOf(q), INNER))).toEqual([[INNER], [S, INNER], [B, S, INNER]]);
    expect(shown(reach(q, startOf(q), B))).toEqual(['0: ', '0+1+2: 1,0 2,0']);
    expect(checkMove(q, startOf(q), { movers: [B, S], by: [1, 0] })).toBe(REFUSALS.notAsOne);
    expect(checkMove(q, startOf(q), { movers: [INNER, B, S], by: [2, 0] })).toBe('');
  });

  it("only whole groups move: the big ring cannot leave the small one's piece behind", () => {
    const at = startOf(p);
    expect(checkMove(p, at, { movers: [BIG, SMALL], by: [1, 0] })).toBe(REFUSALS.notAsOne);
    expect(checkMove(p, at, { movers: [BIG, A], by: [1, 0] })).toBe(REFUSALS.notAsOne);
    expect(checkMove(p, at, { movers: [A, SMALL, BIG], by: [2, 0] })).toBe('');
    expect(checkMove(p, at, { movers: [A, SMALL], by: [1, 0] })).toBe(REFUSALS.piecesCannot);
  });
});

describe('the one-way move (decision 0033)', () => {
  // the cup opens to the right and holds a; b stands in its way
  const p = pictureProblem(PICTURES.oneWay);
  const [CUP, A, B] = [0, 1, 2];
  const close: RulesMove = { movers: [CUP, A], by: [1, 0] };

  it('a cup that carries a piece closes round another', () => {
    const at = startOf(p);
    expect(moversOf(reach(p, at, B))).toEqual([[B]]);
    expect(shown(reach(p, at, CUP))).toEqual(['0: ', '0+1: 1,0']);
    expect(checkMove(p, at, close)).toBe('');
  });

  it('and cannot go back as it came: the group is now all three', () => {
    // the picture's goal is the closed cup: one move
    const closed = replay(p, [close]);
    expect(closed).toEqual({ ok: true, at: 1, why: '', solved: true });
    const back = replay(p, [close, { movers: [CUP, A], by: [-1, 0] }]);
    // refused; what was made stands, and it is the goal
    expect(back).toEqual({ ok: false, at: 1, why: REFUSALS.notAsOne, solved: true });

    const at: Xy[] = pairs('1,0 2,1 3,1');
    expect(moversOf(reach(p, at, CUP))).toEqual([[CUP], [CUP, A, B]]);
    expect(moversOf(reach(p, at, B))).toEqual([[B], [CUP, A, B]]);
    expect(moversOf(reach(p, at, A))).toEqual([[A], [CUP, A, B]]);
    // what leads away: the cup alone, back off both, or all three
    expect(shown(reach(p, at, CUP))).toEqual(['0: -1,0', '0+1+2: -1,0 1,0']);
    expect(replay(p, [close, { movers: [CUP], by: [-1, 0] }]).ok).toBe(true);
    expect(replay(p, [close, { movers: [B, A, CUP], by: [-1, 0] }]).ok).toBe(true);
  });
});

describe('the goal', () => {
  it('is every piece on its goal; a piece without one ends anywhere', () => {
    const p = problem(['a.b', '..c'], { goal: ['..a', 'b..'] });
    expect(isGoal(p, startOf(p))).toBe(false);
    const there: Xy[] = pairs('2,0 0,1 2,1');
    expect(isGoal(p, there)).toBe(true);
    // c may be anywhere
    expect(isGoal(p, pairs('2,0 0,1 1,0'))).toBe(true);
    // b off its goal
    expect(isGoal(p, pairs('2,0 1,1 2,1'))).toBe(false);
  });

  it('takes any copy on any of its goals (the Holes)', () => {
    const p = pictureProblem(PICTURES.holes);
    expect(p.goals).toEqual([
      {
        shape: 1,
        color: '#808080',
        pieces: [0, 1],
        at: pairs('0,1 2,1'),
      },
    ]);
    expect(isGoal(p, pairs('0,1 2,1'))).toBe(true);
    expect(isGoal(p, pairs('2,1 0,1'))).toBe(true);
    expect(isGoal(p, pairs('0,1 1,1'))).toBe(false);
    expect(isGoal(p, startOf(p))).toBe(false);
  });

  it('with fewer goals than copies wants exactly that many copies on them', () => {
    // x and y are copies with one goal; w has its own (a snapshot wants a piece wholly placed)
    const p = pictureProblem(PICTURES.fewerGoals);
    expect(isGoal(p, pairs('1,1 2,0 0,1'))).toBe(true);
    expect(isGoal(p, pairs('0,0 1,1 0,1'))).toBe(true);
    expect(isGoal(p, startOf(p))).toBe(false);
    // w off its goal
    expect(isGoal(p, pairs('1,1 2,0 0,0'))).toBe(false);
  });

  it('judges a copy by its cells: between two goals side by side it fills one', () => {
    // three dominoes x, y, z, goals on cells 0-1 and 2-3 of the top row; u stays put
    const p = pictureProblem(PICTURES.dominoes);
    expect(boardOf(p).goals[0]?.need).toBe(2);
    expect(isGoal(p, pairs('0,0 2,0 0,1 5,1'))).toBe(true);
    expect(isGoal(p, pairs('2,0 4,0 0,0 5,1'))).toBe(true);
    // one between the goals, the others off them: one filled, two wanted
    expect(isGoal(p, pairs('1,0 4,0 0,1 5,1'))).toBe(false);
    // two on the goals, the third anywhere
    expect(isGoal(p, pairs('0,0 2,0 4,0 5,1'))).toBe(true);
    // one on a goal only
    expect(isGoal(p, pairs('0,0 4,0 0,1 5,1'))).toBe(false);
  });

  it('is never reached without goals', () => {
    const p = problem(['a.']);
    expect(isGoal(p, startOf(p))).toBe(false);
    expect(replay(p, [{ movers: [0], by: [1, 0] }]).solved).toBe(false);
  });

  it('replay says whether the moves end on it', () => {
    const p = pictureProblem(PICTURES.holes);
    const moves: RulesMove[] = [
      { movers: [0], by: [2, 1] },
      { movers: [1], by: [-2, 1] },
    ];
    expect(replay(p, moves)).toEqual({ ok: true, at: 2, why: '', solved: true });
    expect(replay(p, moves.slice(0, 1))).toEqual({ ok: true, at: 1, why: '', solved: false });
    expect(replay(p, [])).toEqual({ ok: true, at: 0, why: '', solved: false });
    // on the goal, and off it again
    expect(replay(p, [...moves, { movers: [1], by: [1, 0] }]).solved).toBe(false);
  });
});

describe('what is refused', () => {
  const p = pictureProblem(PICTURES.cup);
  const at = startOf(p);

  it("in the engine's order: the pieces named, then nowhere, then the group, then the way", () => {
    expect(checkMove(p, at, { movers: [], by: [1, 0] })).toBe(REFUSALS.names);
    expect(checkMove(p, at, { movers: [3], by: [1, 0] })).toBe(REFUSALS.names);
    expect(checkMove(p, at, { movers: [-1], by: [1, 0] })).toBe(REFUSALS.names);
    expect(checkMove(p, at, { movers: [0.5], by: [1, 0] })).toBe(REFUSALS.names);
    expect(checkMove(p, at, { movers: [Number.NaN], by: [1, 0] })).toBe(REFUSALS.names);
    expect(checkMove(p, at, { movers: [1, 1], by: [1, 0] })).toBe(REFUSALS.names);
    expect(checkMove(p, at, { movers: [0, 1, 2, 0], by: [1, 0] })).toBe(REFUSALS.names);
    expect(checkMove(p, at, { movers: [3], by: [0, 0] })).toBe(REFUSALS.names);
    expect(checkMove(p, at, { movers: [0, 2], by: [0, 0] })).toBe(REFUSALS.nowhere);
    expect(checkMove(p, at, { movers: [2], by: [0, 0, 0] })).toBe(REFUSALS.nowhere);
    expect(checkMove(p, at, { movers: [0, 2], by: [1, 0] })).toBe(REFUSALS.notAsOne);
    expect(checkMove(p, at, { movers: [2], by: [-2, 0] })).toBe(REFUSALS.pieceCannot);
    expect(checkMove(p, at, { movers: [0, 1], by: [2, 0] })).toBe(REFUSALS.piecesCannot);
  });

  it('a shift that is not whole cells on the one layer', () => {
    for (const by of [
      [1],
      [],
      [1, 0, 0, 0],
      [0.5, 0],
      [Number.NaN, 0],
      [1, Infinity],
      [1, 0, 0.5],
    ]) {
      expect(checkMove(p, at, { movers: [2], by }), JSON.stringify(by)).toBe(REFUSALS.shift);
    }
    // a whole step up or down is a shift, and the one layer has no way there
    expect(checkMove(p, at, { movers: [2], by: [0, 0, 1] })).toBe(REFUSALS.pieceCannot);
    expect(checkMove(p, at, { movers: [2], by: [0, 1, -1] })).toBe(REFUSALS.pieceCannot);
    expect(checkMove(p, at, { movers: [2], by: [0, 1, 0] })).toBe('');
    expect(checkMove(p, at, { movers: [2], by: [-0, 1] })).toBe('');
  });

  it('replay stops at the first move refused and leaves the later ones', () => {
    const moves: RulesMove[] = [
      { movers: [2], by: [0, 1] },
      { movers: [2], by: [1, 0] },
      { movers: [2], by: [0, -1] },
    ];
    expect(replay(p, moves)).toEqual({
      ok: false,
      at: 1,
      why: REFUSALS.pieceCannot,
      solved: false,
    });
    // the same list again: nothing was kept from the first run
    expect(replay(p, moves)).toEqual({
      ok: false,
      at: 1,
      why: REFUSALS.pieceCannot,
      solved: false,
    });
    expect(startOf(p)).toEqual(at);
  });

  it('places that are no position', () => {
    const board = boardOf(p);
    const no = (places: readonly (readonly number[])[]): string => {
      const position = positionOf(board, places);
      expect(typeof position, JSON.stringify(places)).toBe('string');
      expect(() => reach(p, places, 0)).toThrow(RangeError);
      expect(() => isGoal(p, places)).toThrow(RangeError);
      expect(checkMove(p, places, { movers: [2], by: [0, 1] })).toBe(position);
      return typeof position === 'string' ? position : '';
    };
    expect(no(at.slice(1))).toBe('The position places 2 pieces; the problem has 3.');
    expect(no([])).toBe('The position places 0 pieces; the problem has 3.');
    expect(no(pairs('0,1 1,1 1,1'))).toBe('Piece 2 would cover another piece.');
    const off = 'Piece 0 does not fit there: part of it would be off the floor.';
    // the cup is three wide: at x = 3 it would hang over the edge, not wrap into the next row
    expect(no(pairs('3,0 1,1 4,1'))).toBe(off);
    expect(no(pairs('-1,1 1,1 4,1'))).toBe(off);
    expect(no(pairs('0,2 1,1 4,1'))).toBe(off);
    expect(
      no([
        [0, 1.5],
        [1, 1],
        [4, 1],
      ]),
    ).toBe(off);
    expect(
      no([
        [0, 1, 1],
        [1, 1],
        [4, 1],
      ]),
    ).toBe(off);
    expect(no([[0], [1, 1], [4, 1]])).toBe(off);
    // a wall under a piece
    const walled = problem(['a#.']);
    expect(typeof positionOf(boardOf(walled), [[1, 0]])).toBe('string');
    // a piece in two parts, three columns apart: past the edge its far part is off the
    // board, not on the next row's first cell
    const parted = problem(['g..g.', '.....']);
    expect(typeof positionOf(boardOf(parted), [[1, 0]])).toBe('object');
    expect(typeof positionOf(boardOf(parted), [[4, 0]])).toBe('string');
    expect(typeof positionOf(boardOf(parted), [[2, 1]])).toBe('string');
    expect(shown(reach(parted, [[0, 0]], 0))).toEqual(['0: 0,1 1,0 1,1']);
    // a game's places, [x, y, 0], are a position
    expect(
      typeof positionOf(
        board,
        at.map((c) => [c[0], c[1], 0]),
      ),
    ).toBe('object');
    expect(() => reach(p, at, 3)).toThrow(RangeError);
    expect(() => reach(p, at, -1)).toThrow(RangeError);
    expect(() => reach(p, at, 0.5)).toThrow(RangeError);
  });
});

describe('the board and its positions', () => {
  it('a position gives its places back, and moves in place', () => {
    const p = pictureProblem(PICTURES.cup);
    const position = startPosition(boardOf(p));
    expect(placesOf(position)).toEqual(startOf(p));
    movePieces(position, [0, 1], 1, -1);
    expect(placesOf(position)).toEqual(pairs('1,0 2,0 4,1'));
    // the cells they left are free: b walks through them
    expect(shown(reachAt(position, 2))).toEqual(['2: 0,-1 0,1 -1,1 -2,1 -3,1 -4,1 -4,0 -4,-1']);
    // and the board is made once
    expect(boardOf(p)).toBe(boardOf(p));
    // only of a snapshot with the rules ported: a snapshot is JSON, whatever its type says
    for (const rules of [
      { nestedSlides: false, partialNested: false, verticalMoves: false },
      { nestedSlides: true, partialNested: true, verticalMoves: false },
      { nestedSlides: true, partialNested: false, verticalMoves: true },
    ]) {
      const other = { ...p, rules } as unknown as ProblemSnapshot;
      expect(() => boardOf(other), JSON.stringify(rules)).toThrow(RangeError);
      expect(() => replay(other, [])).toThrow(RangeError);
    }
  });

  it("takes a game's moves and places as they are (play/game.ts)", () => {
    const p = pictureProblem(PICTURES.cup);
    let game = newGame(
      'k',
      p.pieces.map((q) => [q.at[0], q.at[1], 0]),
      false,
    );
    const move: Move = { movers: [0, 1], by: [1, -1, 0] };
    expect(checkMove(p, placesAt(game), move)).toBe('');
    game = made(game, move, false);
    expect(moversOf(reach(p, placesAt(game), 1))).toEqual([[1], [0, 1]]);
    expect(replay(p, game.moves)).toEqual({ ok: true, at: 1, why: '', solved: false });
  });
});

describe('on the challenge boards', () => {
  const first = CHALLENGES[0];
  const board1 = first === undefined ? undefined : problemOf(first);

  it('every challenge starts as a position that is not the goal, each piece with its stops', () => {
    for (const c of CHALLENGES) {
      const p = problemOf(c);
      expect(p, c.id).toBeDefined();
      if (p === undefined) {
        continue;
      }
      const at = startOf(p);
      expect(isGoal(p, at), c.id).toBe(false);
      for (let piece = 0; piece < p.pieces.length; piece++) {
        for (const g of reach(p, at, piece)) {
          for (const stop of g.stops) {
            expect(checkMove(p, at, { movers: g.movers, by: stop.by }), c.id).toBe('');
          }
        }
      }
    }
  });

  it('8 Heart starts with the cups holding their pieces and only the pieces by the empty cell free', () => {
    expect(board1).toBeDefined();
    if (board1 === undefined) {
      return;
    }
    const at = startOf(board1);
    const position = startPosition(boardOf(board1));
    // every cup holds one piece; the Heart holds two
    const holds = board1.pieces.map((_, i) => nestedGroup(position, i).length - 1);
    expect(holds).toEqual([1, 1, 1, 1, 0, 2, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]);
    // a corner cup cannot move at all, alone or with its piece
    expect(shown(reach(board1, at, 0))).toEqual(['0: ', '0+10: ']);
    const movable = board1.pieces.flatMap((_, i) =>
      reach(board1, at, i).some((g) => g.stops.length > 0) ? [i] : [],
    );
    expect(movable.length).toBeGreaterThan(0);
    expect(movable.length).toBeLessThan(board1.pieces.length);
  });

  it('replays a long game of every challenge, and finds a move changed in the middle', () => {
    // the time such a replay takes is tools/challenge-replay-time.ts's to say
    for (const c of CHALLENGES) {
      const p = problemOf(c);
      expect(p, c.id).toBeDefined();
      if (p === undefined) {
        continue;
      }
      const moves = randomGame(p, 5000, 20261201);
      expect(moves, c.id).toHaveLength(5000);
      expect(moves.some((m) => m.movers.length > 1)).toBe(true);
      expect(replay(p, moves), c.id).toEqual({ ok: true, at: 5000, why: '', solved: false });
      // the timing tool replays it too, and would stop on a move refused
      expect(() => replayTime(p, moves, 1)).not.toThrow();
      const i = 2345;
      const wrong = moves.map((m, k) => (k === i ? { movers: m.movers, by: [40, 0] } : m));
      const r = replay(p, wrong);
      expect([r.ok, r.at], c.id).toEqual([false, i]);
    }
  });
});

describe('a call cut off mid-way', () => {
  // The board of a problem is made once and its scratch is every call's (board.ts), in the
  // API Worker every request's of an isolate. A call that never ends (a request stopped at
  // its CPU limit, an exception) must leave nothing a later call reads.
  const [first] = CHALLENGES;
  const board1 = first === undefined ? undefined : problemOf(first);
  const game = board1 === undefined ? [] : randomGame(board1, 300, 20261201);

  // what the rules answer about Board 1: every piece's reach at the start and after the
  // game, the game replayed with its routes, and a move through a piece that stays
  const answers = (p: ProblemSnapshot): string => {
    const start = startPosition(boardOf(p));
    const end = startPosition(boardOf(p));
    const played = replayFrom(end, game);
    return JSON.stringify([
      p.pieces.map((_, i) => [reachAt(start, i), nestedGroup(start, i)]),
      p.pieces.map((_, i) => [reachAt(end, i), nestedGroup(end, i)]),
      played,
      routes(p, game.slice(0, 40)),
      p.pieces.map((_, i) =>
        pairs('6,0 -6,0 0,6 0,-6').map((by) => checkMove(p, startOf(p), { movers: [i], by })),
      ),
    ]);
  };

  // `target` behind a counter shared by a call's arguments: the read that brings the count
  // past `cut` throws, so the call ends there, wherever that is
  class Cut extends Error {}
  const cutting = <T extends object>(target: T, count: { n: number; cut: number }): T =>
    new Proxy(target, {
      get(t, key, receiver): unknown {
        if (++count.n > count.cut) {
          throw new Cut();
        }
        const v: unknown = Reflect.get(t, key, receiver);
        return typeof v === 'function' ? (v.bind(t) as unknown) : v;
      },
    });

  // runs `call` cut off after 1, 2, 3, ... reads of its arguments, until it gets through;
  // after each cut, `check`. How many cuts were made
  const cutEverywhere = (
    call: (p: Position, movers: number[]) => unknown,
    movers: number[],
    check: () => void,
  ): number => {
    if (board1 === undefined) {
      return 0;
    }
    for (let cut = 1; ; cut++) {
      const count = { n: 0, cut };
      const p = startPosition(boardOf(board1));
      try {
        call(cutting(p, count), cutting(movers, count));
        return cut - 1;
      } catch (e) {
        if (!(e instanceof Cut)) {
          throw e;
        }
      }
      check();
    }
  };

  it('leaves every later answer as it was, wherever the call stopped', () => {
    expect(board1).toBeDefined();
    if (board1 === undefined) {
      return;
    }
    const p = board1;
    const want = answers(p);
    expect(want).toContain('{"ok":true,"at":300,');
    // a board of its own answers the same: the scratch is no part of an answer
    expect(answers(structuredClone(p))).toBe(want);
    // the Heart with its two Holes, and a piece beside the empty cell
    const heart = nestedGroup(startPosition(boardOf(p)), 5);
    expect(heart).toHaveLength(3);
    const free = p.pieces.findIndex((_, i) => reach(p, startOf(p), i)[0]?.stops.length);
    const [stop] = reach(p, startOf(p), free)[0]?.stops ?? [];
    expect(stop).toBeDefined();
    const to = stop?.by ?? [0, 0];
    // an answer checked after every cut would take a minute: the reach of every piece at
    // the start reads all a stale flag could change, and the whole of `answers` ends each entry
    const quick = (): string => JSON.stringify(p.pieces.map((_, i) => reach(p, startOf(p), i)));
    const quickWant = quick();
    const calls: [string, (at: Position, movers: number[]) => unknown, number[]][] = [
      ['nestedGroup', (at) => nestedGroup(at, 5), heart],
      ['reachableShifts', (at, movers) => reachableShifts(at, movers), heart],
      ['reachableShifts of one', (at, movers) => reachableShifts(at, movers), [free]],
      ['routeAt', (at, movers) => routeAt(at, movers, to), [free]],
      ['reachAt', (at) => reachAt(at, 15), heart],
      ['checkMoveAt', (at, movers) => checkMoveAt(at, { movers, by: [6, 0] }), heart],
      ['checkMoveAt of one', (at, movers) => checkMoveAt(at, { movers, by: to }), [free]],
      ['replayFrom', (at) => replayFrom(at, game.slice(0, 6)), heart],
      ['routesFrom', (at) => routesFrom(at, game.slice(0, 4)), heart],
    ];
    for (const [name, call, movers] of calls) {
      const cuts = cutEverywhere(call, movers, () => {
        expect(quick(), name).toBe(quickWant);
      });
      // the call was cut in many places, and went through in the end
      expect(cuts, name).toBeGreaterThan(3);
      expect(answers(p), name).toBe(want);
    }
  });

  it('leaves every later answer as it was with the scratch full of what earlier calls wrote', () => {
    expect(board1).toBeDefined();
    if (board1 === undefined) {
      return;
    }
    const p = board1;
    const want = answers(p);
    expect(want).toContain('{"ok":true,"at":300,');
    const { scratch } = boardOf(p);
    const lists = Object.values(scratch).filter((v): v is Uint8Array => ArrayBuffer.isView(v));
    expect(lists.length).toBeGreaterThan(2);
    // a flag left set, and the marks of the very last call: one list at a time, then all
    for (const mark of [1, scratch.stamp]) {
      for (const list of [...lists, null]) {
        for (const l of list === null ? lists : [list]) {
          l.fill(mark);
        }
        expect(answers(p), String(mark)).toBe(want);
      }
    }
    // and when the stamps run out and begin again, mid-game too
    for (const left of [0, 1, 2, 7, 50, 1000]) {
      scratch.stamp = 0xffff_fff0 - left;
      expect(answers(p), String(left)).toBe(want);
    }
    expect(scratch.stamp).toBeLessThan(0xffff_0000);
  });
});
