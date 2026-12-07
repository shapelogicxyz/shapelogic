// SPDX-License-Identifier: GPL-3.0-or-later
//
// The rules snapshot of a challenge puzzle (docs/CHALLENGE-PLAN.md): what
// the page and the API Worker know of a puzzle version without the engine,
// written by tools/challenge-snapshot.ts from the shipped file through the
// release engine (sliding.playStart, the problem's goals and its stored
// rules) and checked against it by tests/engine/challenge-snapshot.test.ts.
// Platform-free: the page, Node's tests and the Worker import it.

/** A cell or a shift [x, y] on the board's one layer. */
export type Xy = [number, number];

/** The rules a challenge is played by: the subset the TypeScript rules cover. */
export interface SnapshotRules {
  /**
   * The problem's own: true, a piece carries what is nested in its outline;
   * false, every move is of one piece (the engine's rules without nesting).
   */
  nestedSlides: boolean;
  /** Always false. */
  partialNested: false;
  /** Always false (one layer). */
  verticalMoves: false;
}

/** A piece of the problem, in sliding.playStart's order (a move names a piece by its place here). */
export interface SnapshotPiece {
  /** The shape's number in the file (its place in the shapes list, from 0): copies share it. */
  shape: number;
  /** The shape's name, written on the piece; '' for none. */
  name: string;
  /** Its color (`#rrggbb`), as the app draws this copy. */
  color: string;
  /** The cells it fills, from its lowest corner. */
  cells: Xy[];
  /** Where it starts: the lowest corner of its cells. */
  at: Xy;
}

/** The goals of one shape: the position is solved when its copies fill every corner here. */
export interface SnapshotGoal {
  shape: number;
  /** The goal's color in the app (the shape's, not a copy's). */
  color: string;
  /** The copies that may fill these goals, by their places in the pieces list. */
  pieces: number[];
  /** The lowest corner of each goal, sorted. */
  at: Xy[];
}

/** One problem of a puzzle version, as a challenge plays it. */
export interface ProblemSnapshot {
  /** The problem's uid in the file (decision 0044), 16 hex digits. */
  uid: string;
  name: string;
  rules: SnapshotRules;
  /** The board's width and height in cells. */
  size: Xy;
  /** Every cell of the board that is no wall (none is variable). */
  floor: Xy[];
  pieces: SnapshotPiece[];
  /** By shape, in the order of the engine's goals. */
  goals: SnapshotGoal[];
}

/** A puzzle version's snapshot: `web/src/challenge/puzzles/<puzzle>.json`. */
export interface PuzzleSnapshot {
  format: 'shapelogic-challenge-snapshot';
  version: 1;
  /** The version's name, `heart8-v1`; a challenge's puzzle is this and the first 16 digits of sha256. */
  puzzle: string;
  /** The file it was made from, from the repository's root. */
  source: string;
  /** The SHA-256 of that file's bytes, hex. */
  sha256: string;
  problems: ProblemSnapshot[];
}

const xyKey = (c: Xy): string => `${String(c[0])},${String(c[1])}`;

const sortedKeys = (cells: readonly Xy[]): string => cells.map(xyKey).sort().join(' ');

/**
 * What decides a game, as one string: the rules, the board, each piece's
 * shape and start, and each shape's goals. Pieces are told apart by their
 * shape's number (copies are alike), not by their place in the list, so
 * two problems that list their parts in another order are still alike.
 */
export function gameKey(p: ProblemSnapshot): string {
  const start = p.pieces.map((q) => `${String(q.shape)}[${sortedKeys(q.cells)}]@${xyKey(q.at)}`);
  const goals = p.goals.map((g) => `${String(g.shape)}:${sortedKeys(g.at)}`);
  return JSON.stringify([p.rules, xyKey(p.size), sortedKeys(p.floor), start.sort(), goals.sort()]);
}

/** Whether two problems are the same game: the same start and the same goal on the same board. */
export function sameGame(a: ProblemSnapshot, b: ProblemSnapshot): boolean {
  return gameKey(a) === gameKey(b);
}

/** The puzzle version a challenge names: `<puzzle>-<the first 16 hex digits of sha256>`. */
export function puzzleVersion(s: PuzzleSnapshot): string {
  return `${s.puzzle}-${s.sha256.slice(0, 16)}`;
}
