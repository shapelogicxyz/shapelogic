// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sliding boards small enough to check by hand, drawn as pictures, for the
// tests of the challenge's play rules (src/challenge/rules/): the unit
// tests ask the rules of them (tests/unit/challenge/rules.test.ts), and
// the engine test builds each in the release engine and holds the rules to
// the engine's answers on it (tests/engine/challenge-parity.test.ts). They
// have what the challenge boards and the fixtures do not: a group that is
// held together only through a nested piece, goals side by side, a shape
// with fewer goals than copies, a closed ring.

import type { ProblemSnapshot, SnapshotGoal, Xy } from '../../src/challenge/snapshot.ts';

/**
 * A board as a picture of its start, a row a string: '#' a wall, '.'
 * floor, a letter a cell of that piece. Row 0 is y = 0, the row a step
 * "up" (the engine's first step) goes toward.
 */
export interface Picture {
  start: readonly string[];
  /** The pieces' order in the list (every letter of the start); by letter when left out. */
  order?: string;
  /** The goals, as a picture: a piece's letter where a goal of its shape is, a letter a goal. */
  goal?: readonly string[];
  /** Letters that are copies of one shape, as words: 'xy' makes y a copy of x. */
  copies?: readonly string[];
}

/** The cells of each letter of a picture. */
export function lettersOf(rows: readonly string[]): Map<string, Xy[]> {
  const out = new Map<string, Xy[]>();
  rows.forEach((row, y) => {
    row.split('').forEach((ch, x) => {
      if (ch !== '#' && ch !== '.') {
        out.set(ch, [...(out.get(ch) ?? []), [x, y]]);
      }
    });
  });
  return out;
}

/** The lowest corner of cells. */
export const cornerOf = (cells: readonly Xy[]): Xy => [
  Math.min(...cells.map((c) => c[0])),
  Math.min(...cells.map((c) => c[1])),
];

/**
 * The problem a picture draws, as a snapshot: the shapes are numbered from
 * 1 in the order of their letters (a copy has its first letter's shape),
 * as the engine numbers them after the board when they are made in that
 * order.
 */
export function pictureProblem(picture: Picture): ProblemSnapshot {
  const { start } = picture;
  const width = start[0]?.length ?? 0;
  const letters = lettersOf(start);
  const order = picture.order?.split('') ?? [...letters.keys()].sort();
  // a copy is its word's first letter; the shapes are numbered from 1 in the order's order
  const first = (ch: string): string => picture.copies?.find((w) => w.includes(ch))?.[0] ?? ch;
  const shapes = order.filter((ch) => first(ch) === ch);
  const shapeOf = (ch: string): number => shapes.indexOf(first(ch)) + 1;
  const floor: Xy[] = [];
  start.forEach((row, y) => {
    row.split('').forEach((ch, x) => {
      if (ch !== '#') {
        floor.push([x, y]);
      }
    });
  });
  const pieces = order.map((ch) => {
    const cells = letters.get(ch) ?? [];
    const at = cornerOf(cells);
    return {
      shape: shapeOf(ch),
      name: ch,
      color: '#808080',
      cells: cells.map((c): Xy => [c[0] - at[0], c[1] - at[1]]),
      at,
    };
  });
  const goals: SnapshotGoal[] = [];
  for (const [ch, cells] of lettersOf(picture.goal ?? [])) {
    const shape = shapeOf(ch);
    let g = goals.find((x) => x.shape === shape);
    if (g === undefined) {
      g = {
        shape,
        color: '#808080',
        pieces: pieces.flatMap((p, i) => (p.shape === shape ? [i] : [])),
        at: [],
      };
      goals.push(g);
    }
    g.at.push(cornerOf(cells));
  }
  return {
    uid: '0000000000000000',
    name: 'a picture',
    rules: { nestedSlides: true, partialNested: false, verticalMoves: false },
    size: [width, start.length],
    floor,
    pieces,
    goals,
  };
}

/** The hand boards, by name. */
export const PICTURES = {
  /** A corridor round a wall; b shuts the far room off. */
  corridor: { start: ['a.#..', '#.#b.', '#....'], goal: ['..#.a', '#.#..', '#....'] },
  /** A cup that opens upward (toward y = 0) with a in its pocket, and b loose. */
  cup: { start: ['.....', 'cac.b', 'ccc..'], order: 'cab', goal: ['...b.', '..cac', '..ccc'] },
  /** A cup that opens downward: it can lift off its piece. */
  lid: { start: ['...', 'ccc', 'cac', '...'], order: 'ca', goal: ['ccc', 'c.c', '.a.', '...'] },
  /** A closed ring: its piece cannot leave. */
  ring: { start: ['rrr..', 'rar..', 'rrr..'], order: 'ra', goal: ['..rrr', '..rar', '..rrr'] },
  /** a in the small ring s in the big ring B; the list is a, B, s. */
  cupsInCups: {
    start: ['BBBBB..', 'BsssB..', 'BsasB..', 'BsssB..', 'BBBBB..'],
    order: 'aBs',
    goal: ['..BBBBB', '..BsssB', '..BsasB', '..BsssB', '..BBBBB'],
  },
  /**
   * Decision 0033's one-way move: the cup opens to the right and holds a;
   * moved right with a, it closes round b, and the two cannot go back as
   * they came.
   */
  oneWay: { start: ['ccc..', 'ca.b.', 'ccc..'], order: 'cab', goal: ['.ccc.', '.cab.', '.ccc.'] },
  /**
   * A group held together only through a nested piece: B (in two parts)
   * has s in its outline, cell by cell between B's cells above and below,
   * but not a, which s holds between its two cells. B's group is B, s, a.
   */
  chain: {
    start: ['BB.BB..', 'Bsas...', 'BBBBB..'],
    order: 'Bsa',
    goal: ['..BB.BB', '..Bsas.', '..BBBBB'],
  },
  /** Two copies with a goal each: either copy on either goal. */
  holes: { start: ['x.y', '...'], copies: ['xy'], goal: ['...', 'x.y'] },
  /** Two copies and one goal: exactly one copy on it. w is wholly placed, as a snapshot wants one piece to be. */
  fewerGoals: { start: ['x.y', 'w..'], order: 'xyw', copies: ['xy'], goal: ['...', 'wx.'] },
  /** Three dominoes, two goals side by side: a copy between them covers goal cells only. u stays put. */
  dominoes: {
    start: ['xx..yy', 'zz...u'],
    order: 'xyzu',
    copies: ['xyz'],
    goal: ['xxyy..', '.....u'],
  },
} as const satisfies Record<string, Picture>;
