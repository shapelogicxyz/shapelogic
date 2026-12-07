// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge's play rules in TypeScript (src/challenge/rules/) against
// the release engine, which stays the truth (docs/PLAN_FINISHED/CHALLENGE-PLAN.md stage
// 2, decision 0051): seeded random games on every challenge board, on
// Board 1 with a goal taken off, on the sliding fixtures a snapshot can
// hold (two of them without nested slides too) and on hand boards built in
// the engine from pictures (helpers/pictures.ts), the engine asked with each
// board's own rules (nested slides on or off). At every step every piece's
// reach is the engine's (sliding.playReach: the groups, their movers and
// their stops, in its order) and every stop's goal verdict is the
// engine's `solved` mark; then a random stop is made. At the end the
// port's replay gives sliding.playReplay's verdict (the place of the
// first move refused and its words, and whether the end is the goal) on
// the game and on its mutations: a wrong shift, a group without a nested
// piece, a move through a piece; and each move made has the engine's
// route (fewestTurns: the corners a replay draws it along). At every step
// too, a few pieces chosen by a generator of their own (so the games are
// the same with or without it) are pushed with each group they move as,
// each of the four ways (SLIDE-PUSH-PLAN.md stage 5): the port's push is
// sliding.playPush's, its lengths, their moves and its refusal word for
// word, and each move's goal verdict the engine's `solved` mark. Some games
// start from the goal, so the verdicts are not all "no".
// CHALLENGE_PARITY_GAMES=<n> plays n games a board in place of 10.

import { readFileSync } from 'node:fs';
import { resolve } from 'node:path';

import { afterAll, beforeAll, describe, expect, it } from 'vitest';

import { CHALLENGES, problemOf, snapshotOf } from '../../src/challenge/challenges.ts';
import { boardOf, positionOf } from '../../src/challenge/rules/board.ts';
import {
  checkMove,
  isGoal,
  push,
  PUSH_REFUSALS,
  reach,
  REFUSALS,
  replay,
  replayFrom,
  routes,
  routesFrom,
} from '../../src/challenge/rules/play.ts';
import type { Push, Replay, RulesMove } from '../../src/challenge/rules/play.ts';
import { sameGame } from '../../src/challenge/snapshot.ts';
import type { ProblemSnapshot, Xy } from '../../src/challenge/snapshot.ts';
import type { Cell, PlayMove } from '../../src/engine/api.generated.ts';
import type { Reply } from '../../src/engine/client-types.ts';
import { isEngineError } from '../../src/engine/errors.ts';
import { buildSnapshot, problemUids } from '../../tools/challenge-snapshot.ts';
import { ENGINE, FIXTURES, ROOT, Session } from '../helpers/engine.ts';
import { cornerOf, lettersOf, pictureProblem, PICTURES } from '../helpers/pictures.ts';
import type { Picture } from '../helpers/pictures.ts';

const asked = Number(process.env.CHALLENGE_PARITY_GAMES ?? '');
/** Games a challenge board; the fixtures and the board with fewer goals get half (five at least). */
const GAMES = Number.isInteger(asked) && asked > 0 ? asked : 10;
/** Moves a game. */
const MOVES = 150;
/** Pieces pushed at each step of a game, with each of their groups, each of the four ways. */
const PUSHED = 2;
/** The four steps in the layer a push goes by. */
const STEPS: readonly Xy[] = [
  [1, 0],
  [-1, 0],
  [0, 1],
  [0, -1],
];

/**
 * The sliding fixtures a snapshot can hold (one layer, no variable cells,
 * a start/goal board with a start for every piece), played with nested
 * slides: the original's nested test, and boards the challenges are not
 * like (pieces without a goal, uneven pieces that nest in each other).
 * slide_pocket_nested.xmpuzzle, which the plan names, is not among them:
 * its board is no start/goal shape, so the engine itself cannot play it
 * (sliding.playStart: "The problem has no board").
 */
const FIXTURE_FILES = [
  'test_sliding_nested.xmpuzzle',
  'slide_like_pieces.xmpuzzle',
  'slide_klotski.xmpuzzle',
  'slide_wide_keys.xmpuzzle',
  'slide_fuzz_05.xmpuzzle',
  'slide_fuzz_08.xmpuzzle',
  'slide_fuzz_09.xmpuzzle',
  'slide_fuzz_10.xmpuzzle',
];

type Reach = Reply<'sliding.playReach'>;
type Replayed = Reply<'sliding.playReplay'>;
type Pushed = Reply<'sliding.playPush'>;

// a push as text: each length, its moves (movers and shift), then the refusal
const pushText = (
  lengths: { by: number; moves: { movers: number[]; by: readonly number[] }[] }[],
  refused: string,
): string =>
  JSON.stringify([
    lengths.map((l) => [l.by, l.moves.map((m) => [m.movers, m.by[0], m.by[1], m.by[2] ?? 0])]),
    refused,
  ]);

/** A board to play: its snapshot, and the engine's problem of it once its document is open. */
interface Subject {
  name: string;
  games: number;
  /**
   * Opens its document in the engine. `goalOf`: another problem of the same
   * pieces whose goals give the position that fills this one's.
   */
  load(s: Session): Promise<{ problem: ProblemSnapshot; id: string; goalOf?: ProblemSnapshot }>;
}

// the engine's id of the open document's problem `uid`
async function idOf(s: Session, uid: string): Promise<string> {
  const ids = (await s.client.call('problem.list')).problems.map((p) => p.id);
  const id = ids[(await problemUids(s.client)).indexOf(uid)];
  if (id === undefined) {
    throw new Error(`the document has no problem ${uid}`);
  }
  return id;
}

const challengeSubjects: Subject[] = CHALLENGES.map((c) => ({
  name: c.id,
  games: GAMES,
  load: async (s) => {
    const problem = problemOf(c);
    const snapshot = snapshotOf(c.puzzle);
    if (problem === undefined || snapshot === undefined) {
      throw new Error(`${c.id} has no snapshot`);
    }
    const bytes = readFileSync(resolve(ROOT, snapshot.source));
    await s.client.call('document.openBytes', { data: bytes.toString('base64') });
    return { problem, id: await idOf(s, problem.uid) };
  },
}));

/**
 * Fixtures played without nested slides as well (decision 0051's amendment
 * of 2026-12-06: a snapshot keeps a problem's nested slides off): the
 * original's nested test and the uneven pieces that nest in each other, so
 * cups and pockets that would carry are played where they carry nothing.
 */
const FLAT_FIXTURE_FILES = ['test_sliding_nested.xmpuzzle', 'slide_wide_keys.xmpuzzle'];

const fixtureSubject = (file: string, nestedSlides: boolean): Subject => ({
  name: nestedSlides ? file : `${file} without nested slides`,
  games: Math.max(5, Math.round(GAMES / 2)),
  load: async (s) => {
    // the fixture's rules with nested slides on or off, the other two off, as the snapshot tool wants them
    const bytes = readFileSync(resolve(ROOT, FIXTURES, 'sliding', file));
    await s.client.call('document.openBytes', { data: bytes.toString('base64') });
    for (const p of (await s.client.call('problem.list')).problems) {
      const { solverSettings } = await s.client.call('problem.get', { problem: p.id });
      await s.client.call('problem.setSolverSettings', {
        problem: p.id,
        settings: {
          ...solverSettings,
          nestedSlides,
          partialNested: false,
          verticalMoves: false,
        },
      });
    }
    const saved = Buffer.from((await s.client.call('document.saveBytes')).data, 'base64');
    const snapshot = await buildSnapshot(s.client, {
      source: file,
      puzzle: 'fixture-v1',
      bytes: saved,
    });
    const problem = snapshot.problems[0];
    if (problem === undefined) {
      throw new Error(`${file} has no problem`);
    }
    expect(problem.rules.nestedSlides).toBe(nestedSlides);
    return { problem, id: await idOf(s, problem.uid) };
  },
});

const fixtureSubjects: Subject[] = [
  ...FIXTURE_FILES.map((file) => fixtureSubject(file, true)),
  ...FLAT_FIXTURE_FILES.map((file) => fixtureSubject(file, false)),
];

/**
 * Board 1 with the goal of one Hole taken off: a shape with fewer goals
 * than copies, which no challenge and no fixture has. The position is the
 * goal when exactly one Hole fills the goal left, whichever, and the other
 * is anywhere: Board 1's own goal position, either way round.
 */
const fewerGoals: Subject = {
  name: 'heart8-b1 less the goal of one Hole',
  games: Math.max(5, Math.round(GAMES / 2)),
  load: async (s) => {
    const first = CHALLENGES[0];
    const whole = first === undefined ? undefined : problemOf(first);
    const snapshot = first === undefined ? undefined : snapshotOf(first.puzzle);
    const copies = whole?.goals.find((g) => g.pieces.length > 1 && g.at.length > 1);
    const corner = copies?.at[0];
    if (
      whole === undefined ||
      snapshot === undefined ||
      copies === undefined ||
      corner === undefined
    ) {
      throw new Error('no challenge with copies');
    }
    const bytes = readFileSync(resolve(ROOT, snapshot.source));
    await s.client.call('document.openBytes', { data: bytes.toString('base64') });
    const id = await idOf(s, whole.uid);
    const tray = (await s.client.call('sliding.playStart', { problem: id })).board?.shape;
    if (tray === undefined) {
      throw new Error('no board');
    }
    const { cleared } = await s.client.call('sliding.clearAt', {
      tray,
      at: [corner[0], corner[1], 0],
      goal: true,
      problem: id,
    });
    expect(cleared).toBe(true);
    const saved = Buffer.from((await s.client.call('document.saveBytes')).data, 'base64');
    const fewer = await buildSnapshot(s.client, {
      source: 'heart8-b1 less a goal',
      puzzle: 'fewer-v1',
      bytes: saved,
      uids: [whole.uid],
    });
    const problem = fewer.problems[0];
    if (problem === undefined) {
      throw new Error('no problem');
    }
    const { shape, at } = copies;
    const left = problem.goals.find((g) => g.shape === shape);
    expect(left?.pieces).toHaveLength(2);
    expect(left?.at).toEqual(at.slice(1));
    return { problem, id: await idOf(s, problem.uid), goalOf: whole };
  },
};

/**
 * The hand boards (helpers/pictures.ts), each built in the engine from its
 * picture: a new sliding puzzle, its board with the walls taken out, a
 * shape for each piece (one for copies), the starts and the goals placed
 * as the start/goal editor places them. What the engine then says the
 * puzzle is must be the game the picture draws; the games are played on
 * the engine's own list of its pieces.
 */
const pictureSubjects: Subject[] = Object.entries<Picture>(PICTURES).map(([name, picture]) => ({
  name: `the picture "${name}"`,
  games: Math.max(5, Math.round(GAMES / 2)),
  load: async (s) => {
    const drawn = pictureProblem(picture);
    const c = s.client;
    await c.call('document.new', { grid: 'sliding' });
    const tray = (await c.call('sliding.addStartGoal', { size: [drawn.size[0], drawn.size[1]] }))
      .shape;
    const floor = new Set(drawn.floor.map((f) => `${String(f[0])},${String(f[1])}`));
    const walls: Xy[] = [];
    for (let y = 0; y < drawn.size[1]; y++) {
      for (let x = 0; x < drawn.size[0]; x++) {
        if (!floor.has(`${String(x)},${String(y)}`)) {
          walls.push([x, y]);
        }
      }
    }
    if (walls.length > 0) {
      await c.call('shape.setCells', {
        shape: tray,
        tool: 'erase',
        cells: walls.map((w) => [w[0], w[1], 0]),
      });
    }
    const problem = (await c.call('problem.create')).problem;
    await c.call('problem.setResult', { problem, shape: tray });
    // a shape for each shape number, in their order, so the engine numbers them alike
    const shapes = new Map<number, { id: string; height: number }>();
    for (const piece of [...drawn.pieces].sort((a, b) => a.shape - b.shape)) {
      if (shapes.has(piece.shape)) {
        continue;
      }
      const width = Math.max(...piece.cells.map((cell) => cell[0])) + 1;
      const height = Math.max(...piece.cells.map((cell) => cell[1])) + 1;
      const id = (await c.call('shape.create', { size: [width, height, 1] })).shape;
      await c.call('shape.setCells', {
        shape: id,
        tool: 'fixed',
        cells: piece.cells.map((cell) => [cell[0], cell[1], 0]),
      });
      const copies = drawn.pieces.filter((q) => q.shape === piece.shape).length;
      await c.call('problem.setPieceCount', { problem, shape: id, min: copies, max: copies });
      shapes.set(piece.shape, { id, height });
    }
    // the editor's click is on a piece's top-left cell, y rising: the corner's x, its highest y
    const place = async (shape: number, corner: Xy, goal: boolean): Promise<void> => {
      const made = shapes.get(shape);
      if (made === undefined) {
        throw new Error(`no shape ${String(shape)}`);
      }
      const { placed } = await c.call('sliding.place', {
        tray,
        problem,
        piece: made.id,
        at: [corner[0], corner[1] + made.height - 1],
        goal,
      });
      expect(placed, `${name}: shape ${String(shape)} placed`).toBe(true);
    };
    for (const piece of drawn.pieces) {
      await place(piece.shape, piece.at, false);
    }
    const shapeOf = new Map(drawn.pieces.map((q) => [q.name, q.shape]));
    for (const [letter, cells] of lettersOf(picture.goal ?? [])) {
      const word = picture.copies?.find((w) => w.includes(letter));
      await place(shapeOf.get(word?.[0] ?? letter) ?? -1, cornerOf(cells), true);
    }
    const { solverSettings } = await c.call('problem.get', { problem });
    await c.call('problem.setSolverSettings', {
      problem,
      settings: {
        ...solverSettings,
        nestedSlides: true,
        partialNested: false,
        verticalMoves: false,
      },
    });
    const saved = Buffer.from((await c.call('document.saveBytes')).data, 'base64');
    const built = (await buildSnapshot(c, { source: name, puzzle: 'picture-v1', bytes: saved }))
      .problems[0];
    if (built === undefined) {
      throw new Error(`${name}: no problem`);
    }
    // the engine's puzzle is the picture's game: board, pieces, starts and goals
    expect(sameGame(built, drawn), `${name}: the engine's puzzle is the picture's`).toBe(true);
    return { problem: built, id: await idOf(s, built.uid) };
  },
}));

/** A seeded generator of numbers in [0, 1) (mulberry32). */
function seeded(seed: number): () => number {
  let a = seed >>> 0;
  return () => {
    a = (a + 0x6d2b79f5) >>> 0;
    let t = a;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

/**
 * A subject's own number for its games' seeds, from its name (FNV-1a): a
 * subject added to the list leaves the others' games as they were.
 */
function nameSeed(name: string): number {
  let h = 0x811c9dc5;
  for (let i = 0; i < name.length; i++) {
    h = Math.imul(h ^ name.charCodeAt(i), 0x01000193) >>> 0;
  }
  return h % 1_000_000;
}

const pick = <T>(rnd: () => number, list: readonly T[]): T | undefined =>
  list[Math.floor(rnd() * list.length)];

const cells3 = (places: readonly Xy[]): Cell[] => places.map((c): Cell => [c[0], c[1], 0]);

const shifted = (places: readonly Xy[], movers: readonly number[], by: readonly number[]): Xy[] =>
  places.map((c, i): Xy => (movers.includes(i) ? [c[0] + (by[0] ?? 0), c[1] + (by[1] ?? 0)] : c));

// the engine's reach as text: the groups in order, each one's movers and stops in order
const reachText = (groups: Reach['groups']): string =>
  JSON.stringify(groups.map((g) => [g.movers, g.stops.map((x) => [x.by[0], x.by[1]])]));

/** One move of a game played here: where it began, and what the engine said the group could do. */
interface Step {
  places: Xy[];
  move: PlayMove;
  /** The stops of the group moved, as "dx,dy". */
  stops: Set<string>;
}

/** What the mutations of all games came to, and the pushes compared. */
interface Tally {
  steps: number;
  solvedStops: number;
  carried: number;
  wrongShift: number;
  withoutNested: number;
  throughPiece: number;
  /** Pushes asked of both (a group and a way). */
  pushes: number;
  /** Their lengths, and the moves of those. */
  pushLengths: number;
  pushMoves: number;
  /** Moves of a push that move a group of several pieces (a cycle made a group, or a group carried). */
  pushGroupMoves: number;
  /** Lengths whose pieces move by different distances. */
  pushUneven: number;
  /** Pushes refused as interlocked (the others end at a wall). */
  pushInterlocked: number;
  /** Moves of a push whose position is the goal. */
  pushSolved: number;
}

/** The engine's verdict on a list of moves, as the port's Replay. */
const verdictOf = (r: Replayed, moves: number): Replay => ({
  ok: r.illegal === null,
  at: r.illegal ?? moves,
  why: r.why ?? '',
  solved: r.steps.at(-1)?.solved ?? r.solved,
});

/** A subject's document open in the engine, and games played on it. */
class Table {
  readonly s: Session;
  readonly problem: ProblemSnapshot;
  readonly id: string;
  /** The problem whose goals give the goal position. */
  readonly goalOf: ProblemSnapshot;
  readonly tally: Tally = {
    steps: 0,
    solvedStops: 0,
    carried: 0,
    wrongShift: 0,
    withoutNested: 0,
    throughPiece: 0,
    pushes: 0,
    pushLengths: 0,
    pushMoves: 0,
    pushGroupMoves: 0,
    pushUneven: 0,
    pushInterlocked: 0,
    pushSolved: 0,
  };

  /** The rules the engine is asked to play by: the problem's own (nested slides on or off). */
  readonly rules: { nestedSlides: boolean };

  constructor(s: Session, problem: ProblemSnapshot, id: string, goalOf: ProblemSnapshot = problem) {
    this.s = s;
    this.problem = problem;
    this.rules = { nestedSlides: problem.rules.nestedSlides };
    this.id = id;
    this.goalOf = goalOf;
  }

  get start(): Xy[] {
    return this.problem.pieces.map((p): Xy => [p.at[0], p.at[1]]);
  }

  /**
   * A position that fills the goals: each shape's copies on its goals in
   * order (or the other way round), the other pieces where they start.
   * Null when the port and the engine both say it is no position (pieces
   * without a goal may be in the way); they must agree.
   */
  async goalPlaces(swapped: boolean): Promise<Xy[] | null> {
    const places = this.start;
    for (const g of this.goalOf.goals) {
      const copies = swapped ? [...g.pieces].reverse() : g.pieces;
      g.at.forEach((a, k) => {
        const piece = copies[k];
        if (piece !== undefined) {
          places[piece] = [a[0], a[1]];
        }
      });
    }
    const port = positionOf(boardOf(this.problem), places);
    const engine = await this.replayed(places, []);
    expect(typeof port === 'string', 'the goal position refused').toBe(engine === null);
    return engine === null ? null : places;
  }

  /** The engine's replay; null when it refuses the places as no position. */
  async replayed(places: readonly Xy[], moves: readonly PlayMove[]): Promise<Replayed | null> {
    try {
      return await this.s.client.call('sliding.playReplay', {
        problem: this.id,
        places: cells3(places),
        moves: [...moves],
        rules: this.rules,
      });
    } catch (e) {
      if (isEngineError(e, 'invalid_argument')) {
        return null;
      }
      throw e;
    }
  }

  /** The port's verdict on moves from `from` is the engine's. */
  async sameVerdict(
    from: readonly Xy[],
    moves: readonly PlayMove[],
    what: string,
  ): Promise<Replay> {
    const engine = await this.replayed(from, moves);
    if (engine === null) {
      throw new Error(`${what}: the engine refused the places`);
    }
    const position = positionOf(boardOf(this.problem), from);
    if (typeof position === 'string') {
      throw new Error(`${what}: ${position}`);
    }
    const port = replayFrom(position, moves);
    const want = verdictOf(engine, moves.length);
    expect(port, what).toEqual(want);
    // the routes of the moves made, as the engine draws them
    const again = positionOf(boardOf(this.problem), from);
    if (typeof again !== 'string') {
      expect(JSON.stringify(routesFrom(again, moves)), `${what}: the routes`).toBe(
        JSON.stringify(engine.steps.map((x) => x.route.map((c) => [c[0], c[1]]))),
      );
    }
    return want;
  }

  /**
   * The pushes of `pieces` at `places`, each group the engine gave for it
   * (`groups`), each of the four ways: the port's is the engine's, and each
   * move's goal verdict its `solved` mark.
   */
  async samePushes(
    places: readonly Xy[],
    pieces: readonly number[],
    groups: readonly Reach['groups'][],
    at: string,
  ): Promise<void> {
    const { problem, id, s, tally } = this;
    const asks = pieces.flatMap((piece) =>
      (groups[piece] ?? []).flatMap((g) => STEPS.map((dir) => ({ movers: g.movers, dir }))),
    );
    const engine: Pushed[] = await Promise.all(
      asks.map((a) =>
        s.client.call('sliding.playPush', {
          problem: id,
          places: cells3(places),
          movers: a.movers,
          direction: [a.dir[0], a.dir[1], 0],
          rules: this.rules,
        }),
      ),
    );
    asks.forEach((a, k) => {
      const want = engine[k];
      if (want === undefined) {
        return;
      }
      const port: Push = push(problem, places, a.movers, a.dir);
      const what = `${at}: ${JSON.stringify(a.movers)} pushed ${String(a.dir)}`;
      expect(pushText(port.lengths, port.refused), what).toBe(pushText(want.lengths, want.refused));
      tally.pushes++;
      tally.pushInterlocked += want.refused === PUSH_REFUSALS.interlocked ? 1 : 0;
      for (const length of want.lengths) {
        tally.pushLengths++;
        const distances = new Set(length.moves.map((m) => Math.abs(m.by[0]) + Math.abs(m.by[1])));
        tally.pushUneven += distances.size > 1 ? 1 : 0;
        let now: Xy[] = [...places];
        for (const m of length.moves) {
          now = shifted(now, m.movers, m.by);
          const solved = isGoal(problem, now);
          if (solved !== m.solved) {
            expect(solved, `${what}, length ${String(length.by)}: solved`).toBe(m.solved);
          }
          tally.pushMoves++;
          tally.pushGroupMoves += m.movers.length > 1 ? 1 : 0;
          tally.pushSolved += m.solved ? 1 : 0;
        }
      }
    });
  }

  /**
   * One game of up to `count` random moves from `from`, every piece's
   * reach and every stop's goal verdict compared on the way, and the pushes
   * of PUSHED pieces chosen by `pushRnd`; then the replay of the game and
   * of its mutations.
   */
  async game(
    from: Xy[],
    count: number,
    rnd: () => number,
    pushRnd: () => number,
    what: string,
  ): Promise<void> {
    const { problem, id, s, tally } = this;
    const n = problem.pieces.length;
    let places = from;
    const steps: Step[] = [];
    let last: PlayMove | null = null;
    for (let step = 0; step < count; step++) {
      const at = `${what}, step ${String(step)}`;
      const now = cells3(places);
      const answers = await Promise.all(
        problem.pieces.map((_, piece) =>
          s.client.call('sliding.playReach', {
            problem: id,
            places: now,
            piece,
            rules: this.rules,
          }),
        ),
      );
      const choices: { movers: number[]; by: Xy; stops: Set<string> }[] = [];
      for (let piece = 0; piece < n; piece++) {
        const engine = answers[piece]?.groups ?? [];
        const port = reach(problem, places, piece);
        expect(
          JSON.stringify(port.map((g) => [g.movers, g.stops.map((x) => x.by)])),
          `${at}, piece ${String(piece)}`,
        ).toBe(reachText(engine));
        for (const g of engine) {
          const stops = new Set(g.stops.map((x) => `${String(x.by[0])},${String(x.by[1])}`));
          for (const stop of g.stops) {
            const by: Xy = [stop.by[0], stop.by[1]];
            const solved = isGoal(problem, shifted(places, g.movers, by));
            if (solved !== stop.solved) {
              expect(solved, `${at}: ${JSON.stringify(g.movers)} by ${String(by)} solved`).toBe(
                stop.solved,
              );
            }
            tally.solvedStops += stop.solved ? 1 : 0;
            // a group comes up once for each of its pieces: one choice of it
            if (g.movers[0] === piece) {
              choices.push({ movers: g.movers, by, stops });
            }
          }
        }
      }
      const pushed = Array.from({ length: PUSHED }, () => Math.floor(pushRnd() * n));
      await this.samePushes(
        places,
        [...new Set(pushed)],
        answers.map((a) => a.groups),
        at,
      );
      if (choices.length === 0) {
        break;
      }
      // not straight back, when there is another way: the game wanders further
      const back = last;
      const onward =
        back === null
          ? choices
          : choices.filter(
              (c) =>
                !(
                  c.by[0] === -back.by[0] &&
                  c.by[1] === -back.by[1] &&
                  JSON.stringify(c.movers) === JSON.stringify(back.movers)
                ),
            );
      const choice = pick(rnd, onward.length > 0 ? onward : choices);
      if (choice === undefined) {
        break;
      }
      const move: PlayMove = { movers: choice.movers, by: [choice.by[0], choice.by[1], 0] };
      expect(checkMove(problem, places, move), at).toBe('');
      steps.push({ places, move, stops: choice.stops });
      places = shifted(places, move.movers, move.by);
      last = move;
      tally.steps++;
      tally.carried += move.movers.length > 1 ? 1 : 0;
    }

    const moves = steps.map((x) => x.move);
    const whole = await this.sameVerdict(from, moves, `${what}: the game`);
    expect(whole.ok, `${what}: the game`).toBe(true);
    if (JSON.stringify(from) === JSON.stringify(this.start)) {
      expect(replay(problem, moves), `${what}: from the start`).toEqual(whole);
      expect(routes(problem, moves).length, `${what}: the routes from the start`).toBe(
        moves.length,
      );
    }
    if (steps.length === 0) {
      return;
    }

    // the mutated move in place, the game's own moves after it: the engine
    // stops at the first it refuses, and so must the port
    const mutated = async (i: number, move: PlayMove, name: string): Promise<Replay> => {
      const list = moves.map((m, k) => (k === i ? move : m));
      const verdict = await this.sameVerdict(from, list, `${what}: ${name} at move ${String(i)}`);
      const before = steps[i]?.places ?? from;
      if (verdict.at === i) {
        expect(checkMove(problem, before, move), `${what}: ${name}`).toBe(verdict.why);
      } else {
        expect(checkMove(problem, before, move), `${what}: ${name}`).toBe('');
      }
      return verdict;
    };

    // a wrong shift: one the group cannot reach
    {
      const i = Math.floor(rnd() * steps.length);
      const step = steps[i];
      if (step !== undefined) {
        const wrong: Xy[] = [];
        for (let dx = -3; dx <= 3; dx++) {
          for (let dy = -3; dy <= 3; dy++) {
            if ((dx !== 0 || dy !== 0) && !step.stops.has(`${String(dx)},${String(dy)}`)) {
              wrong.push([dx, dy]);
            }
          }
        }
        const by = pick(rnd, wrong);
        if (by !== undefined) {
          const verdict = await mutated(
            i,
            { movers: step.move.movers, by: [by[0], by[1], 0] },
            'a wrong shift',
          );
          expect(verdict.at, `${what}: a wrong shift is refused`).toBe(i);
          expect([REFUSALS.pieceCannot, REFUSALS.piecesCannot]).toContain(verdict.why);
          tally.wrongShift++;
        }
      }
    }

    // a group without a nested piece: what it carried is left behind
    {
      const carrying = steps.flatMap((x, i) => (x.move.movers.length > 1 ? [i] : []));
      const i = pick(rnd, carrying);
      const step = i === undefined ? undefined : steps[i];
      if (i !== undefined && step !== undefined) {
        const drop = 1 + Math.floor(rnd() * (step.move.movers.length - 1));
        const movers = step.move.movers.filter((_, k) => k !== drop);
        await mutated(i, { movers, by: step.move.by }, 'a group without a nested piece');
        tally.withoutNested++;
      }
    }

    // a move through a piece: to where the group would fit, but cannot get
    {
      const floor = new Set(problem.floor.map((c) => `${String(c[0])},${String(c[1])}`));
      const jumps: { i: number; by: Xy }[] = [];
      steps.forEach((step, i) => {
        const taken = new Set<string>();
        const mine: Xy[] = [];
        step.places.forEach((c, piece) => {
          for (const cell of problem.pieces[piece]?.cells ?? []) {
            const xy: Xy = [c[0] + cell[0], c[1] + cell[1]];
            if (step.move.movers.includes(piece)) {
              mine.push(xy);
            } else {
              taken.add(`${String(xy[0])},${String(xy[1])}`);
            }
          }
        });
        for (let dx = -problem.size[0]; dx <= problem.size[0]; dx++) {
          for (let dy = -problem.size[1]; dy <= problem.size[1]; dy++) {
            if ((dx === 0 && dy === 0) || step.stops.has(`${String(dx)},${String(dy)}`)) {
              continue;
            }
            const fits = mine.every((c) => {
              const key = `${String(c[0] + dx)},${String(c[1] + dy)}`;
              return floor.has(key) && !taken.has(key);
            });
            if (fits) {
              jumps.push({ i, by: [dx, dy] });
            }
          }
        }
      });
      const jump = pick(rnd, jumps);
      const step = jump === undefined ? undefined : steps[jump.i];
      if (jump !== undefined && step !== undefined) {
        const verdict = await mutated(
          jump.i,
          { movers: step.move.movers, by: [jump.by[0], jump.by[1], 0] },
          'a move through a piece',
        );
        expect(verdict.at, `${what}: a move through a piece is refused`).toBe(jump.i);
        tally.throughPiece++;
      }
    }
  }
}

describe.skipIf(ENGINE === null)("the challenge's rules against the engine's", () => {
  let s: Session;
  beforeAll(async () => {
    s = await Session.start();
  });
  afterAll(async () => {
    await s.end();
  });

  const subjects = [...challengeSubjects, fewerGoals, ...fixtureSubjects, ...pictureSubjects];

  it.each(subjects.map((x) => [x.name, x] as const))(
    "%s: reach, goal verdicts and replays are the engine's",
    async (_name, subject) => {
      const index = nameSeed(subject.name);
      const { problem, id, goalOf } = await subject.load(s);
      const table = new Table(s, problem, id, goalOf);
      let fromGoal = 0;
      for (let g = 0; g < subject.games; g++) {
        const rnd = seeded(1000 * (index + 1) + g);
        // of every five games, one from the goal and one from it with the copies swapped
        const kind = g % 5;
        let from = table.start;
        let what = `game ${String(g)}`;
        if (kind >= 3) {
          const goal = await table.goalPlaces(kind === 4);
          if (goal !== null) {
            expect(isGoal(problem, goal), 'the goal position is the goal').toBe(true);
            const engine = await table.replayed(goal, []);
            expect(engine?.solved, 'the goal position is the goal').toBe(true);
            from = goal;
            what += ' from the goal';
            fromGoal++;
          }
        }
        await table.game(from, MOVES, rnd, seeded(7919 * (index + 1) + g), what);
      }
      // the start is not the goal, for both
      expect(isGoal(problem, table.start)).toBe(false);
      expect((await table.replayed(table.start, []))?.solved).toBe(false);
      console.log(
        `challenge-parity: ${subject.name}: ${String(subject.games)} games (${String(fromGoal)} from the goal), ${JSON.stringify(table.tally)}`,
      );
      expect(table.tally.steps).toBeGreaterThan(0);
      expect(table.tally.wrongShift).toBeGreaterThan(0);
      if (fromGoal > 0) {
        expect(table.tally.solvedStops, 'stops that give the goal').toBeGreaterThan(0);
      }
      const challenge = CHALLENGES.some((c) => c.id === subject.name) || subject === fewerGoals;
      if (challenge) {
        expect(fromGoal).toBeGreaterThan(0);
        expect(table.tally.throughPiece).toBeGreaterThan(0);
        expect(table.tally.pushLengths).toBeGreaterThan(0);
      }
      if (!problem.rules.nestedSlides) {
        // without nested slides every move and every push's move is of one piece
        expect(table.tally.carried).toBe(0);
        expect(table.tally.pushGroupMoves).toBe(0);
      }
      if (challenge && problem.rules.nestedSlides) {
        // every nested challenge board has cups that carry: all three mutations were made
        expect(table.tally.carried).toBeGreaterThan(0);
        expect(table.tally.withoutNested).toBeGreaterThan(0);
        expect(table.tally.throughPiece).toBeGreaterThan(0);
        // pushes of every kind but the interlocked: pieces moving different
        // distances, groups moved, the goal reached
        expect(table.tally.pushLengths).toBeGreaterThan(0);
        expect(table.tally.pushUneven).toBeGreaterThan(0);
        expect(table.tally.pushGroupMoves).toBeGreaterThan(0);
        expect(table.tally.pushSolved).toBeGreaterThan(0);
      }
      // the chain's group held through a nested piece: pushes refused as interlocked
      if (subject.name === 'the picture "chain"') {
        expect(table.tally.pushInterlocked).toBeGreaterThan(0);
      }
    },
    600_000,
  );

  it('refuses what the engine refuses: places that are no position, moves that are none', async () => {
    const subject = challengeSubjects[0];
    if (subject === undefined) {
      throw new Error('no challenge');
    }
    const { problem, id } = await subject.load(s);
    const table = new Table(s, problem, id);
    const start = table.start;
    const board = boardOf(problem);

    // no position: a piece short, a piece on another, a piece off the floor
    const first = start[0] ?? [0, 0];
    const none: [string, Xy[]][] = [
      ['a piece short', start.slice(1)],
      ['a piece on another', start.map((c, i) => (i === 1 ? first : c))],
      ['off the floor', start.map((c, i): Xy => (i === 0 ? [problem.size[0] - 1, c[1]] : c))],
      ['off the board', start.map((c, i): Xy => (i === 0 ? [-1, c[1]] : c))],
    ];
    for (const [name, places] of none) {
      expect(await table.replayed(places, []), name).toBeNull();
      expect(typeof positionOf(board, places), name).toBe('string');
      expect(() => reach(problem, places, 0), name).toThrow(RangeError);
      expect(() => isGoal(problem, places), name).toThrow(RangeError);
      expect(checkMove(problem, places, { movers: [0], by: [1, 0] }), name).not.toBe('');
      await expect(
        s.client.call('sliding.playReach', {
          problem: id,
          places: cells3(places),
          piece: 0,
          rules: table.rules,
        }),
        name,
      ).rejects.toSatisfy((e) => isEngineError(e, 'invalid_argument'));
    }
    // no such piece
    expect(() => reach(problem, start, problem.pieces.length)).toThrow(RangeError);
    await expect(
      s.client.call('sliding.playReach', {
        problem: id,
        places: cells3(start),
        piece: problem.pieces.length,
        rules: table.rules,
      }),
    ).rejects.toSatisfy((e) => isEngineError(e, 'invalid_argument'));

    // pushes that are none, in the engine's words (no movers at all is the API's to refuse)
    const n = problem.pieces.length;
    const noPush: [string, number[], number[]][] = [
      [PUSH_REFUSALS.names, [n], [1, 0, 0]],
      [PUSH_REFUSALS.names, [0, 0], [1, 0, 0]],
      [PUSH_REFUSALS.notAsOne, [0, 1], [1, 0, 0]],
      // the pieces first, then the direction, as the engine orders them
      [PUSH_REFUSALS.names, [n], [0, 0, 1]],
      [PUSH_REFUSALS.direction, [0], [0, 0, 1]],
      [PUSH_REFUSALS.direction, [0], [1, 1, 0]],
      [PUSH_REFUSALS.direction, [0], [2, 0, 0]],
      [PUSH_REFUSALS.direction, [0], [0, 0, 0]],
    ];
    for (const [why, movers, direction] of noPush) {
      const what = `${JSON.stringify(movers)} pushed ${JSON.stringify(direction)}`;
      const engine = await s.client
        .call('sliding.playPush', {
          problem: id,
          places: cells3(start),
          movers,
          direction: [direction[0] ?? 0, direction[1] ?? 0, direction[2] ?? 0],
          rules: table.rules,
        })
        .then(
          () => '',
          (e: unknown) => (isEngineError(e, 'invalid_argument') ? e.detail : String(e)),
        );
      expect(engine, what).toBe(why);
      expect(() => push(problem, start, movers, direction), what).toThrow(why);
    }
    // places that are no position: both refuse
    for (const [name, places] of none) {
      await expect(
        s.client.call('sliding.playPush', {
          problem: id,
          places: cells3(places),
          movers: [0],
          direction: [1, 0, 0],
          rules: table.rules,
        }),
        name,
      ).rejects.toSatisfy((e) => isEngineError(e, 'invalid_argument'));
      expect(() => push(problem, places, [0], [1, 0]), name).toThrow(RangeError);
    }

    // moves that are none, in the engine's words
    // a piece that can move alone, a group that can, and a stop of each
    const groups = problem.pieces.flatMap((_, piece) => reach(problem, start, piece));
    const alone = groups.find((g) => g.movers.length === 1 && g.stops.length > 0);
    const carried = groups.find((g) => g.movers.length > 1 && g.stops.length > 0);
    const [one, far] = [alone?.stops[0]?.by, carried?.stops[0]?.by];
    if (alone === undefined || carried === undefined || one === undefined || far === undefined) {
      throw new Error('nothing can move');
    }
    for (const move of [
      { movers: alone.movers, by: [one[0], one[1], 0] },
      { movers: carried.movers, by: [far[0], far[1], 0] },
    ] satisfies PlayMove[]) {
      expect((await table.replayed(start, [move]))?.illegal, JSON.stringify(move)).toBeNull();
      expect(checkMove(problem, start, move)).toBe('');
    }
    const bad: [string, RulesMove & PlayMove][] = [
      [REFUSALS.names, { movers: [n], by: [1, 0, 0] }],
      [REFUSALS.names, { movers: [0, 0], by: [1, 0, 0] }],
      [REFUSALS.nowhere, { movers: [0], by: [0, 0, 0] }],
      // names first, then nowhere, then the group, as the engine orders them
      [REFUSALS.names, { movers: [n], by: [0, 0, 0] }],
      [REFUSALS.nowhere, { movers: [0, 1], by: [0, 0, 0] }],
      [REFUSALS.notAsOne, { movers: [0, 1], by: [1, 0, 0] }],
      // the one layer: no way up or down, though the shift in the layer can be made
      [REFUSALS.pieceCannot, { movers: [0], by: [0, 0, 1] }],
      [REFUSALS.pieceCannot, { movers: alone.movers, by: [one[0], one[1], 1] }],
      [REFUSALS.piecesCannot, { movers: carried.movers, by: [far[0], far[1], -1] }],
    ];
    for (const [why, move] of bad) {
      const engine = await table.replayed(start, [move]);
      expect(engine?.illegal, why).toBe(0);
      expect(engine?.why, JSON.stringify(move)).toBe(why);
      expect(checkMove(problem, start, move), JSON.stringify(move)).toBe(why);
      expect(replay(problem, [move])).toEqual({ ok: false, at: 0, why, solved: false });
    }
  });
});
