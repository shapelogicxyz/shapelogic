// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Play workspace's DOM-free parts (decision 0039): the game (the moves
// made, the place in them, the merge of a piece moved again), the drag that
// follows the pointer over the places the engine gave, a push of the row
// ahead past the drag's end (the engine's moves drawn, then made one by
// one; on the challenge page the rules' push), a route's points
// for the playback, the moves file written, read and matched, and a game
// as the puzzle's file keeps it.

import { describe, expect, it } from 'vitest';

import {
  aim,
  alongRoute,
  follow,
  groupFor,
  pushAim,
  pushAt,
  pushDrawn,
  pushesOn,
  pushShifts,
  pushText,
  routeLength,
  slide,
  stopsIn,
  straightRun,
} from '../../../src/renderer/play/follow.ts';
import type { PushMove } from '../../../src/renderer/play/follow.ts';
import {
  canMerge,
  made,
  madeAll,
  movesText,
  newGame,
  placesAt,
  seek,
  solvedAt,
  withMoves,
} from '../../../src/renderer/play/game.ts';
import type { Cell, Move } from '../../../src/renderer/play/game.ts';
import { loops, roundedOutline } from '../../../src/renderer/play/outline.ts';
import {
  boardOf,
  matchStart,
  MOVES_FORMAT,
  MOVES_VERSION,
  parse,
  remap,
  serialize,
} from '../../../src/renderer/play/moves-file.ts';
import { playGameOf, savedGameAt, savedGameMoves } from '../../../src/renderer/play/saved-game.ts';

const START: Cell[] = [
  [0, 0, 0],
  [0, 1, 0],
];
const move = (piece: number, x: number, y: number): Move => ({ movers: [piece], by: [x, y, 0] });

describe('a game played by hand', () => {
  it('starts with no moves, at its start', () => {
    const g = newGame('k', START, false);
    expect(g.moves).toEqual([]);
    expect(g.at).toBe(0);
    expect(placesAt(g)).toEqual(START);
    expect(solvedAt(g)).toBe(false);
    expect(solvedAt(newGame('k', START, true))).toBe(true);
    // the start is the game's own
    START[0] = [9, 9, 9];
    expect(g.start[0]).toEqual([0, 0, 0]);
    START[0] = [0, 0, 0];
  });

  it('counts a move for each piece moved, and moves the pieces', () => {
    let g = newGame('k', START, false);
    g = made(g, move(1, 2, 0), false);
    g = made(g, move(0, 1, 0), true);
    expect(g.moves).toHaveLength(2);
    expect(g.at).toBe(2);
    expect(placesAt(g)).toEqual([
      [1, 0, 0],
      [2, 1, 0],
    ]);
    expect(placesAt(g, 1)).toEqual([
      [0, 0, 0],
      [2, 1, 0],
    ]);
    expect([solvedAt(g, 0), solvedAt(g, 1), solvedAt(g, 2)]).toEqual([false, false, true]);
  });

  it('goes on with a piece’s move when the piece is moved again straight away', () => {
    let g = newGame('k', START, false);
    g = made(g, move(1, 2, 0), false);
    // round the corner in a second drag: still one move, as the solver counts
    g = made(g, move(1, 0, -1), true);
    expect(g.moves).toEqual([{ movers: [1], by: [2, -1, 0] }]);
    expect(solvedAt(g)).toBe(true);
    // put back where the move began: the move is gone
    g = made(g, move(1, -2, 1), false);
    expect(g.moves).toEqual([]);
    expect(g.at).toBe(0);
    expect(placesAt(g)).toEqual(START);
    // another piece between is another move
    g = made(made(made(g, move(1, 1, 0), false), move(0, 1, 0), false), move(1, 1, 0), false);
    expect(g.moves).toHaveLength(3);
    // a group merges only with the same group, in any order
    expect(canMerge({ movers: [0, 1], by: [1, 0, 0] }, { movers: [1, 0], by: [1, 0, 0] })).toBe(
      true,
    );
    expect(canMerge({ movers: [0, 1], by: [1, 0, 0] }, move(0, 1, 0))).toBe(false);
  });

  it('undoes and redoes by its place in the moves; a new move drops those undone', () => {
    let g = newGame('k', START, false);
    g = made(made(made(g, move(1, 1, 0), false), move(0, 1, 0), false), move(1, 1, 0), true);
    g = seek(g, 1);
    expect(g.at).toBe(1);
    expect(g.moves).toHaveLength(3);
    expect(placesAt(g)).toEqual([
      [0, 0, 0],
      [1, 1, 0],
    ]);
    expect(seek(g, 99).at).toBe(3);
    expect(seek(g, -4).at).toBe(0);
    // a move from here: the two undone are gone, and it merges with the one kept
    g = made(g, move(1, 1, 0), false);
    expect(g.moves).toEqual([{ movers: [1], by: [2, 0, 0] }]);
    expect(g.solved).toEqual([false]);
    // a move that goes nowhere is none
    expect(made(newGame('k', START, false), move(0, 0, 0), false).moves).toEqual([]);
  });

  it('takes moves read from a file, shown from the start', () => {
    const g = withMoves(
      newGame('k', START, false),
      [move(1, 1, 0), move(0, 1, 0)],
      [false, true],
      0,
    );
    expect(g.at).toBe(0);
    expect(g.moves).toHaveLength(2);
    expect(solvedAt(seek(g, 2))).toBe(true);
    expect(withMoves(g, [], [], 5).at).toBe(0);
    expect(movesText(1)).toBe('1 move');
    expect(movesText(12)).toBe('12 moves');
  });
});

describe('the outline of a piece or a floor', () => {
  it('goes round the cells clockwise, by their corners only', () => {
    // an L: two cells in a row and one below the first (y down)
    expect(
      loops([
        [0, 0],
        [1, 0],
        [0, 1],
      ]),
    ).toEqual([
      [
        [0, 0],
        [2, 0],
        [2, 1],
        [1, 1],
        [1, 2],
        [0, 2],
      ],
    ]);
  });

  it('keeps cells that touch at a corner in loops of their own', () => {
    const two = loops([
      [0, 0],
      [1, 1],
    ]);
    expect(two).toHaveLength(2);
    expect(two.map((l) => l.length)).toEqual([4, 4]);
  });

  it('goes round a hole the other way', () => {
    const ring: [number, number][] = [];
    for (let x = 0; x < 3; x++) {
      for (let y = 0; y < 3; y++) {
        if (x !== 1 || y !== 1) {
          ring.push([x, y]);
        }
      }
    }
    const all = loops(ring);
    expect(all).toHaveLength(2);
    const area = (l: [number, number][]): number =>
      l.reduce((a, p, i) => {
        const q = l[(i + 1) % l.length] ?? p;
        return a + p[0] * q[1] - q[0] * p[1];
      }, 0) / 2;
    // clockwise on the screen is a positive area with y down
    expect(all.map(area).sort((a, b) => a - b)).toEqual([-1, 9]);
  });

  it('draws each side inset by the way it faces, its corners rounded', () => {
    const d = roundedOutline([[0, 0]], {
      scale: 10,
      at: [0, 0],
      inset: (into) => (into[0] < 0 || into[1] < 0 ? 3 : 1),
      radius: 2,
    });
    // the square from (1, 1) to (7, 7), each corner an arc of radius 2
    expect(d).toBe('M1 3A2 2 0 0 1 3 1L5 1A2 2 0 0 1 7 3L7 5A2 2 0 0 1 5 7L3 7A2 2 0 0 1 1 5Z');
  });
});

describe('a dragged piece', () => {
  // an L of places: along the row y = 0 to x = 2, then up the column x = 2
  const stops = stopsIn([
    { by: [1, 0, 0] },
    { by: [2, 0, 0] },
    { by: [2, 1, 0] },
    { by: [2, 2, 0] },
    // another layer's stop plays no part in a drag
    { by: [0, 1, 1] },
  ]);

  it('follows the pointer a step at a time over the places it can be', () => {
    expect(follow([0, 0], [2, 0], stops)).toEqual([2, 0]);
    // past the end: as far as it goes
    expect(follow([0, 0], [5, 0], stops)).toEqual([2, 0]);
    // straight up is no place: it stays
    expect(follow([0, 0], [0, 2], stops)).toEqual([0, 0]);
    // the pointer cut the corner: the piece goes along the row, then up
    expect(follow([0, 0], [2, 2], stops)).toEqual([2, 2]);
    expect(follow([0, 0], [1, 2], stops)).toEqual([1, 0]);
    // and back the way it came
    expect(follow([2, 2], [0, 0], stops)).toEqual([0, 0]);
    expect(follow([2, 1], [2, 1], stops)).toEqual([2, 1]);
  });

  it('never jumps what is in its way', () => {
    // two places with a gap between: the far one is not reached in a straight drag
    const gap = stopsIn([{ by: [1, 0, 0] }, { by: [3, 0, 0] }]);
    expect(follow([0, 0], [3, 0], gap)).toEqual([1, 0]);
  });

  it('moves alone when it can step that way, else with what it carries', () => {
    const alone = stopsIn([{ by: [1, 0, 0] }]);
    const carrying = stopsIn([{ by: [0, 1, 0] }, { by: [1, 0, 0] }]);
    expect(groupFor([alone, carrying], [0, 1], [1, 0])).toBe(0);
    expect(groupFor([alone, carrying], [0, 1], [0, 1])).toBe(1);
    // Shift: the carrying group first
    expect(groupFor([alone, carrying], [1, 0], [1, 0])).toBe(1);
    expect(groupFor([alone, carrying], [0, 1], [-1, 0])).toBe(-1);
    expect(groupFor([alone, carrying], [0, 1], [0, 0])).toBe(-1);
  });

  it('moves with the pointer between stops, toward the next one only', () => {
    // a little way along the row: drawn that far
    expect(slide([0, 0], [0.1, 0], stops)).toEqual([0.1, 0]);
    // never more than half a cell: past that the next stop is the nearest
    expect(slide([0, 0], [0.8, 0], stops)).toEqual([0.5, 0]);
    // nothing to the left or above the start: it stays
    expect(slide([0, 0], [-0.3, 0], stops)).toEqual([0, 0]);
    expect(slide([0, 0], [0.05, 0.3], stops)).toEqual([0.05, 0]);
    // one axis at a time: the one the pointer went further along
    expect(slide([2, 1], [2.125, 1.25], stops)).toEqual([0, 0.25]);
    expect(slide([2, 0], [1.625, 0.25], stops)).toEqual([-0.375, 0]);
  });

  it('chooses which way it goes from the pointer’s first movement', () => {
    expect(aim([0.004, 0])).toBeNull();
    expect(aim([0.1, -0.03])).toEqual([1, 0]);
    expect(aim([-0.02, -0.2])).toEqual([0, -1]);
    expect(aim([1.4, 0.6])).toEqual([1, 1]);
  });

  it('is drawn along a move’s route at an even pace', () => {
    const route = [
      [0, 0, 0],
      [2, 0, 0],
      [2, 2, 0],
    ];
    expect(routeLength(route)).toBe(4);
    expect(alongRoute(route, 0)).toEqual([0, 0, 0]);
    expect(alongRoute(route, 0.25)).toEqual([1, 0, 0]);
    expect(alongRoute(route, 0.5)).toEqual([2, 0, 0]);
    expect(alongRoute(route, 0.75)).toEqual([2, 1, 0]);
    expect(alongRoute(route, 1)).toEqual([2, 2, 0]);
    expect(alongRoute(route, 7)).toEqual([2, 2, 0]);
    expect(alongRoute([[0, 0, 0]], 0.5)).toEqual([0, 0, 0]);
    expect(routeLength([])).toBe(0);
  });
});

describe('the moves file', () => {
  const board = {
    size: [3, 2, 1],
    cells: [
      { at: [0, 0, 0], state: 'fixed' },
      { at: [1, 0, 0], state: 'fixed' },
      { at: [2, 0, 0], state: 'variable' },
      { at: [0, 1, 0], state: 'fixed' },
      { at: [2, 1, 0], state: 'fixed' },
    ],
  };
  const pieces: { cells: Cell[]; at: Cell }[] = [
    {
      cells: [
        [0, 0, 0],
        [1, 0, 0],
      ],
      at: [0, 0, 0],
    },
    { cells: [[0, 0, 0]], at: [0, 1, 0] },
  ];
  const moves = [move(1, 0, 0), move(0, 1, 0)];
  const text = serialize({
    puzzle: 'box.xmpuzzle',
    problem: 'P1 Corner',
    board: boardOf(board),
    rules: { nestedSlides: true, partialNested: false, verticalMoves: false },
    pieces,
    moves,
  });

  it('keeps the board a character a cell: a wall, floor, a corridor', () => {
    expect(boardOf(board)).toEqual({ size: [3, 2, 1], cells: '112101' });
  });

  it('is read back as it was written', () => {
    const file = parse(text);
    expect(typeof file).toBe('object');
    if (typeof file === 'string') {
      return;
    }
    expect(file.format).toBe(MOVES_FORMAT);
    expect(file.version).toBe(MOVES_VERSION);
    expect(file.problem).toBe('P1 Corner');
    expect(file.rules.nestedSlides).toBe(true);
    expect(file.pieces).toEqual(pieces);
    expect(file.moves).toEqual(moves);
    expect(matchStart(file, board, pieces)).toEqual([0, 1]);
  });

  it('names its pieces as the problem lists them now', () => {
    const file = parse(text);
    if (typeof file === 'string') {
      throw new Error(file);
    }
    // the same start with its pieces listed the other way round
    const turned = [pieces[1], pieces[0]].filter((p) => p !== undefined);
    const map = matchStart(file, board, turned);
    expect(map).toEqual([1, 0]);
    expect(remap(file.moves, map as number[])).toEqual([move(0, 0, 0), move(1, 1, 0)]);
  });

  it('is refused for another board or another start', () => {
    const file = parse(text);
    if (typeof file === 'string') {
      throw new Error(file);
    }
    const walled = { ...board, cells: board.cells.slice(1) };
    expect(matchStart(file, walled, pieces)).toBe('These moves are for another board.');
    expect(matchStart(file, { ...board, size: [2, 3, 1] }, pieces)).toBe(
      'These moves are for another board.',
    );
    const moved = [pieces[0], { cells: [[0, 0, 0]] as Cell[], at: [2, 1, 0] as Cell }].filter(
      (p) => p !== undefined,
    );
    expect(matchStart(file, board, moved)).toBe('These moves start from another position.');
    expect(matchStart(file, board, pieces.slice(0, 1))).toBe(
      'These moves start from another position.',
    );
  });

  it('says what is wrong with a text that is no moves file', () => {
    const notOne = 'This is not a ShapeLogic moves file.';
    expect(parse('not json')).toBe(notOne);
    expect(parse('[]')).toBe(notOne);
    expect(parse('{"format":"other","version":1}')).toBe(notOne);
    const whole = JSON.parse(text) as Record<string, unknown>;
    expect(parse(JSON.stringify({ ...whole, version: MOVES_VERSION + 1 }))).toBe(
      'These moves were written by a newer version of ShapeLogic.',
    );
    const damaged = 'The moves file is damaged.';
    expect(parse(JSON.stringify({ ...whole, board: { size: [3, 2, 1], cells: '11' } }))).toBe(
      damaged,
    );
    expect(parse(JSON.stringify({ ...whole, pieces: [{ at: [0, 0], cells: [[0, 0, 0]] }] }))).toBe(
      damaged,
    );
    expect(parse(JSON.stringify({ ...whole, moves: [{ movers: [5], by: [1, 0, 0] }] }))).toBe(
      damaged,
    );
    expect(parse(JSON.stringify({ ...whole, moves: [{ movers: [], by: [1, 0, 0] }] }))).toBe(
      damaged,
    );
    expect(parse(JSON.stringify({ ...whole, moves: [{ movers: [0], by: [1.5, 0, 0] }] }))).toBe(
      damaged,
    );
    // names and rules left out are no damage
    const bare = { ...whole };
    delete bare.puzzle;
    delete bare.problem;
    delete bare.rules;
    const read = parse(JSON.stringify(bare));
    expect(typeof read).toBe('object');
    if (typeof read !== 'string') {
      expect(read.puzzle).toBe('');
      expect(read.rules).toEqual({
        nestedSlides: false,
        partialNested: false,
        verticalMoves: false,
      });
    }
  });
});

describe('a game as the file keeps it', () => {
  const text = serialize({
    puzzle: 'p.xmpuzzle',
    problem: 'P1',
    board: { size: [3, 2, 1], cells: '111111' },
    rules: { nestedSlides: false, partialNested: false, verticalMoves: false },
    pieces: [{ cells: [[0, 0, 0]], at: [0, 1, 0] }],
    moves: [move(0, 1, 0), move(0, 0, -1)],
  });

  it('is the moves file, its counts beside it (document.playStates)', () => {
    expect(playGameOf({ problem: 'p1', text, moves: 2, at: 1, saved: true })).toEqual({
      text,
      moves: 2,
      at: 1,
    });
  });

  it('of a v2.3 file, has its counts read from the text, which a moves file reader takes', () => {
    // v2.3 wrote the move shown into the text and no counts beside it
    const kept = JSON.stringify({ ...(JSON.parse(text) as object), at: 1 });
    expect(savedGameAt(kept)).toBe(1);
    expect(savedGameMoves(kept)).toBe(2);
    expect(playGameOf({ problem: 'p1', text: kept, saved: true })).toEqual({
      text: kept,
      moves: 2,
      at: 1,
    });
    // a move shown past the moves is taken as the last
    const past = JSON.stringify({ ...(JSON.parse(text) as object), at: 9 });
    expect(playGameOf({ problem: 'p1', text: past, saved: false }).at).toBe(2);
    const file = parse(kept);
    expect(typeof file === 'string' ? file : file.moves).toEqual(
      (parse(text) as { moves: Move[] }).moves,
    );
  });

  it('says none for a text that is not one', () => {
    for (const bad of ['', 'nonsense', '[]', '{"at":-3,"moves":4}', '{"at":1.5}']) {
      expect(savedGameAt(bad)).toBe(0);
      expect(savedGameMoves(bad)).toBe(0);
    }
  });
});

describe('a push of the row ahead', () => {
  // the plan's worked example, one row with a wall at the right:
  // [A][B][ ][C][ ][ ]| with A (0) dragged right, B (1) touching it, C (2)
  // a cell further: lengths 1, 2 and 3, as sliding.playPush gives them
  const pushMove = (piece: number, x: number): PushMove => ({ movers: [piece], by: [x, 0, 0] });
  const LENGTHS: PushMove[][] = [
    [pushMove(1, 1), pushMove(0, 1)],
    [pushMove(2, 1), pushMove(1, 2), pushMove(0, 2)],
    [pushMove(2, 2), pushMove(1, 3), pushMove(0, 3)],
  ];

  it("is offered only by a host that answers pushes: on the challenge page the rules'", async () => {
    const reach = (): Promise<null> => Promise.resolve(null);
    const moved = (): void => undefined;
    const pushes = (): Promise<null> => Promise.resolve(null);
    interface Host {
      reach: unknown;
      moved: unknown;
      pushes?: unknown;
      pushed?: unknown;
    }
    const plain: Host = { reach, moved };
    const half: Host = { reach, moved, pushes };
    const both: Host = { reach, moved, pushes, pushed: moved };
    expect([pushesOn(plain), pushesOn(half), pushesOn(both)]).toEqual([false, false, true]);
    // the challenge page's host: host.ts draws with the DOM's types, which
    // these tests are type-checked without, so it is imported by a name
    // the checker does not follow
    const hostFile = '../../../src/challenge/host.ts';
    const { challengeHost } = (await import(/* @vite-ignore */ hostFile)) as {
      challengeHost: (
        problem: unknown,
        page: {
          places: () => Cell[] | null;
          moved: () => void;
          pushed: (moves: PushMove[]) => void;
        },
      ) => {
        reach: unknown;
        pushes?: (movers: number[], direction: Cell) => Promise<unknown>;
        pushed?: (moves: PushMove[], solved: boolean[]) => void;
      };
    };
    // the plan's worked example as a snapshot: [A][B][ ][C][ ][ ], no goals
    const unit = (x: number): unknown => ({
      shape: x + 1,
      name: String(x),
      color: '#808080',
      cells: [[0, 0]],
      at: [x, 0],
    });
    const row = {
      size: [6, 1],
      floor: [0, 1, 2, 3, 4, 5].map((x) => [x, 0]),
      pieces: [unit(0), unit(1), unit(3)],
      goals: [],
      rules: { nestedSlides: true, partialNested: false, verticalMoves: false },
    };
    let shown: Cell[] | null = [
      [0, 0, 0],
      [1, 0, 0],
      [3, 0, 0],
    ];
    const made: PushMove[][] = [];
    const host = challengeHost(row, {
      places: () => shown,
      moved,
      pushed: (moves) => made.push(moves),
    });
    expect(typeof host.reach).toBe('function');
    expect(pushesOn(host)).toBe(true);
    // the rules' lengths, every move unmarked (the page asks the goal itself)
    // board.ts's PushAnswer, which these tests cannot import either
    const answer = (await host.pushes?.([0], [1, 0, 0])) as {
      lengths: { moves: (PushMove & { solved: boolean })[] }[];
      refused: string;
    } | null;
    expect(
      answer?.lengths.map((l) => l.moves.map((m) => ({ movers: m.movers, by: m.by }))),
    ).toEqual(LENGTHS);
    expect(answer?.lengths.flatMap((l) => l.moves.map((m) => m.solved))).not.toContain(true);
    expect(answer?.refused).toBe('A piece would be pushed into a wall.');
    // the moves go to the page, which logs them
    host.pushed?.(LENGTHS[1] ?? [], [false, false, false]);
    expect(made).toEqual([LENGTHS[1]]);
    // nothing moves once the game is solved, and a group the rules do not push is none
    expect(await host.pushes?.([0, 1], [1, 0, 0])).toBeNull();
    shown = null;
    expect(await host.pushes?.([0], [1, 0, 0])).toBeNull();
  });

  it('runs straight along one axis, or is no push', () => {
    expect(pushAim([2.3, 0.1])).toEqual({ dir: [1, 0], along: 2.3 });
    expect(pushAim([-1.2, -0.4])).toEqual({ dir: [-1, 0], along: 1.2 });
    // along the other axis
    expect(pushAim([0.2, -3])).toEqual({ dir: [0, -1], along: 3 });
    // half a cell or more off the axis: not straight
    expect(pushAim([2.3, 0.5])).toBeNull();
    expect(pushAim([0.6, 1.4])).toBeNull();
    // hardly moved
    expect(pushAim([0.01, 0])).toBeNull();
  });

  it('keeps a push shown while the pointer stays within 45 degrees of its way', () => {
    // a drift of 1.2 cells on a 3.5-cell drag: no push to start, kept once shown
    expect(pushAim([3.5, 1.2])).toBeNull();
    expect(pushAim([3.5, 1.2], [1, 0])).toEqual({ dir: [1, 0], along: 3.5 });
    expect(pushAim([-1.5, 3], [0, 1])).toEqual({ dir: [0, 1], along: 3 });
    // past the diagonal, or turned back: the strict band decides again
    expect(pushAim([2, 2.1], [1, 0])).toBeNull();
    expect(pushAim([-2, 0.1], [1, 0])).toEqual({ dir: [-1, 0], along: 2 });
  });

  it('starts at the end of the straight run from where the drag began', () => {
    // the L of stops: two along the row, then up
    const has = stopsIn([{ by: [1, 0, 0] }, { by: [2, 0, 0] }, { by: [2, 1, 0] }]);
    expect(straightRun(has, [1, 0])).toBe(2);
    expect(straightRun(has, [0, 1])).toBe(0);
    expect(straightRun(has, [-1, 0])).toBe(0);
  });

  it('is at a length once the pointer is more than half a cell past the one before', () => {
    // not past the end of a run of 1: the ordinary drag
    expect(pushAt(1, 1, 4)).toBeNull();
    expect(pushAt(0.4, 1, 4)).toBeNull();
    // past it but not by half a cell: still the run's end, drawn toward the first length
    expect(pushAt(1.25, 1, 4)).toEqual({ length: 1, part: 0.25 });
    expect(pushAt(1.5, 1, 4)).toEqual({ length: 1, part: 0.5 });
    // more than half a cell: the first length, drawn back toward the end or on toward the next
    expect(pushAt(1.75, 1, 4)).toEqual({ length: 2, part: -0.25 });
    expect(pushAt(2.25, 1, 4)).toEqual({ length: 2, part: 0.25 });
    expect(pushAt(3.625, 1, 4)).toEqual({ length: 4, part: -0.375 });
    // past the last length: held there
    expect(pushAt(7, 1, 4)).toEqual({ length: 4, part: 0 });
    // back below the half cell: no push again
    expect(pushAt(1.45, 1, 4)?.length).toBe(1);
    // no lengths at all: nothing to draw past the end
    expect(pushAt(2.4, 1, 1)).toEqual({ length: 1, part: 0 });
  });

  it('draws each piece where the length takes it, part of the way to the next', () => {
    expect(pushShifts(LENGTHS[1] ?? [])).toEqual(
      new Map([
        [2, [1, 0]],
        [1, [2, 0]],
        [0, [2, 0]],
      ]),
    );
    // at the end of the run (0 cells): only the dragged piece, drawn toward length 1
    expect(pushDrawn([0], [1, 0], 0, LENGTHS, 0, 0)).toEqual(new Map([[0, [0, 0]]]));
    expect(pushDrawn([0], [1, 0], 0, LENGTHS, 0, 0.25)).toEqual(
      new Map([
        [0, [0.25, 0]],
        [1, [0.25, 0]],
      ]),
    );
    // between lengths 1 and 2: C begins to move, absorbing the gap
    expect(pushDrawn([0], [1, 0], 0, LENGTHS, 1, 0.5)).toEqual(
      new Map([
        [1, [1.5, 0]],
        [0, [1.5, 0]],
        [2, [0.5, 0]],
      ]),
    );
    // back from length 3 toward 2
    expect(pushDrawn([0], [1, 0], 0, LENGTHS, 3, -0.5).get(2)).toEqual([1.5, 0]);
  });

  it('says how many pieces and moves', () => {
    expect(pushText(LENGTHS[1] ?? [], false)).toBe('Push 3 pieces: 3 moves');
    expect(pushText(LENGTHS[0] ?? [], true)).toBe('Pushed 2 pieces: 2 moves');
    // a cup carried with what is in it: three pieces, one move
    expect(pushText([{ movers: [4, 5, 6], by: [1, 0, 0] }], true)).toBe('Pushed 3 pieces: 1 move');
  });

  it('is made a move at a time, merged with the move before as any move is', () => {
    const start: Cell[] = [
      [0, 0, 0],
      [1, 0, 0],
      [3, 0, 0],
    ];
    const asMoves = (moves: readonly PushMove[]): Move[] =>
      moves.map((m) => ({ movers: [...m.movers], by: [m.by[0] ?? 0, m.by[1] ?? 0, 0] }));
    // a push of 3: three moves
    let g = madeAll(newGame('k', start, false), asMoves(LENGTHS[2] ?? []), [false, false, true]);
    expect(g.moves).toHaveLength(3);
    expect(g.solved).toEqual([false, false, true]);
    expect(placesAt(g)).toEqual([
      [3, 0, 0],
      [4, 0, 0],
      [5, 0, 0],
    ]);
    // C moved just before: the push's first step goes on with C's move
    g = madeAll(
      made(newGame('k', start, false), move(2, 1, 0), false),
      asMoves([pushMove(2, 1), pushMove(1, 3), pushMove(0, 3)]),
      [false, false, false],
    );
    expect(g.moves).toEqual([
      { movers: [2], by: [2, 0, 0] },
      { movers: [1], by: [3, 0, 0] },
      { movers: [0], by: [3, 0, 0] },
    ]);
    // C moved back just before: merged, its move goes nowhere and is dropped
    const back: Cell[] = [
      [0, 0, 0],
      [1, 0, 0],
      [3, 0, 0],
    ];
    g = madeAll(made(newGame('k', back, false), move(1, 1, 0), false), asMoves([pushMove(1, -1)]), [
      false,
    ]);
    expect(g.moves).toEqual([]);
    expect(g.at).toBe(0);
    // Undo takes one move back at a time
    g = madeAll(newGame('k', start, false), asMoves(LENGTHS[1] ?? []), [false, false, false]);
    expect(placesAt(seek(g, 2))).toEqual([
      [0, 0, 0],
      [3, 0, 0],
      [4, 0, 0],
    ]);
  });
});
