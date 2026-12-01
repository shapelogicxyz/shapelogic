// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge's solve record (docs/CHALLENGE-PLAN.md, "The solve
// record"): every action of a game in order with its time, which the page
// sends at a solve and the API Worker verifies before it stores it. The
// counted path, the moves a solve is ranked by, is derived from the log in
// one way on both sides: the actions go through the app's own game
// (renderer/play/game.ts: `made`, `seek`, `restarted`), so Undo, Redo,
// Restart and merged moves count as they do in the app. The path is built
// without the rules (a game only keeps what was done), so a path longer
// than the challenge's record limit is refused first, before any move is
// checked and whatever else is wrong with the record; within the limit,
// every move of the path is checked with the play rules (rules/play.ts)
// and the last must reach the goal.
// Platform-free: the page, Node's tests and the API Worker import it.

import { made, newGame, restarted, seek } from '../renderer/play/game.ts';
import type { Cell, Game, Move } from '../renderer/play/game.ts';
import { boardOf as fileBoardOf, serialize } from '../renderer/play/moves-file.ts';
import type { Challenge } from './challenges.ts';
import { replay } from './rules/play.ts';
import type { ProblemSnapshot } from './snapshot.ts';

/** The record's `format`. */
export const SOLVE_FORMAT = 'shapelogic-challenge-solve';
/** The record's `version`: a later one may add 3D shifts, never reread these. */
export const SOLVE_VERSION = 1;
/**
 * The most actions a log may hold: four times the boards' record limit.
 * The API Worker verifies a record inside the 10 ms of CPU a request has
 * on Cloudflare's free plan, and what a log costs it grows with its length
 * (decision 0052 has the numbers; site/challenge-api's `npm run cpu`
 * measures them again).
 */
export const MAX_LOG = 4000;
/**
 * The largest request body the API reads, in bytes (checked by the Worker
 * before parsing): room for a full log of moves of a few pieces each with
 * times of a year, and little more, so a body that is no record costs
 * little to turn away.
 */
export const MAX_BODY_BYTES = 128 * 1024;
/** The least time between a move and the action before it, in milliseconds. */
export const MIN_MOVE_MS = 100;
/** The most pieces one move may name. */
export const MAX_MOVERS = 64;
/** The largest number a move may hold (a piece's place, a shift's size). */
export const MAX_STEP = 1000;
/** The latest time a log may give an action, in milliseconds from the first: a year. */
export const MAX_MS = 366 * 24 * 60 * 60 * 1000;
/** The longest start token the record may carry. */
export const MAX_TOKEN = 1024;
/**
 * What a resend key is: 22 to 64 characters of base64url, so 128 random
 * bits or more (16 bytes of `crypto.getRandomValues` are 22 characters).
 */
export const RESEND_KEY = /^[A-Za-z0-9_-]{22,64}$/;

/**
 * One action of a log: a move is `[mover, …, dx, dy]` (at least one mover,
 * by its place in the snapshot's piece list, then the shift); `"u"` Undo,
 * `"r"` Redo, `"0"` Restart.
 */
export type Action = number[] | 'u' | 'r' | '0';

/** A solve as the page sends it. */
export interface SolveRecord {
  format: typeof SOLVE_FORMAT;
  version: typeof SOLVE_VERSION;
  /** The challenge's id (challenges.ts). */
  challenge: string;
  /** The puzzle version it was played on (the challenge's `puzzle`). */
  puzzle: string;
  /** The page's version: the app's version and its inputs hash, `2.2.0+…`. */
  app: string;
  /** Every action, in order. */
  log: Action[];
  /** For each action, milliseconds of wall clock since the first. */
  t: number[];
  /** The start token (POST /v1/start), when the page got one: the server reads it, never stores it. */
  token?: string;
  /**
   * A random key the page makes for this solve and keeps with it until the
   * server has answered (RESEND_KEY). The same record sent again with the
   * same key, after a reply that never arrived, is answered as the first
   * was, with its id and edit token; without one, an untimed solve sent
   * twice is refused as a copy of itself. The server keeps only its hash,
   * and no stored record carries it. Optional: a record without it is as
   * valid as ever (the field joined version 1 before any record of it was
   * stored; a page built before it sends none and is treated as before).
   */
  resendKey?: string;
}

/**
 * Why a record is refused, as the API's 422 says it: `bad_record` (not a
 * record of this format, or past a limit), `unknown_challenge`,
 * `unknown_puzzle` (another version of the challenge's puzzle), `bad_log`
 * (a move naming a piece twice or one the problem does not have),
 * `bad_times` (a time before the one of the action before it, or a first
 * time other than 0), `over_limit` (the counted path is longer than the
 * challenge's record limit), `too_fast` (a move sooner than MIN_MOVE_MS
 * after the action before it), `illegal_move`, `not_solved`.
 */
export type RefusalReason =
  | 'bad_record'
  | 'unknown_challenge'
  | 'unknown_puzzle'
  | 'bad_log'
  | 'bad_times'
  | 'over_limit'
  | 'too_fast'
  | 'illegal_move'
  | 'not_solved';

/** A refused record. */
export interface Refusal {
  reason: RefusalReason;
  /**
   * Where: for `bad_log`, `bad_times` and `too_fast` the action's place in
   * the log; for `illegal_move` the move's place in the counted path.
   */
  at?: number;
  /** What is wrong, for the log of refused records (the rules' words for an illegal move). */
  detail?: string;
}

/** A verified solve: what the server keeps beside the record. */
export interface Verified {
  /** The counted moves (the path's length). */
  moves: number;
  /** The log's length. */
  actions: number;
  /** The last action's time: from the first action to the solve. */
  durationMs: number;
  /** The SHA-256 of the path's canonical text (pathText), hex: one row per path. */
  pathHash: string;
  /** The counted path. */
  path: Move[];
}

/** Whether a parse or a verification gave a refusal. */
export function isRefusal(v: object): v is Refusal {
  return 'reason' in v;
}

// a refusal of the record's form
const bad = (detail: string): Refusal => ({ reason: 'bad_record', detail });

const isInt = (v: unknown): v is number => typeof v === 'number' && Number.isSafeInteger(v);

const FIELDS = new Set([
  'format',
  'version',
  'challenge',
  'puzzle',
  'app',
  'log',
  't',
  'token',
  'resendKey',
]);

// an id or a version: lower case letters, digits and dashes
const ID = /^[a-z0-9][a-z0-9-]{0,63}$/;
// a version text, `2.2.0+0123abcd`
const APP = /^[0-9A-Za-z.+-]{1,64}$/;

// why a log entry is no action; '' when it is one
function actionProblem(v: unknown): string {
  if (v === 'u' || v === 'r' || v === '0') {
    return '';
  }
  if (!Array.isArray(v)) {
    return 'an action is a move or "u", "r", "0"';
  }
  const a = v as unknown[];
  if (a.length < 3 || a.length > MAX_MOVERS + 2) {
    return 'a move is one to 64 movers and a shift';
  }
  if (!a.every((n) => isInt(n) && Math.abs(n) <= MAX_STEP)) {
    return 'a move holds whole numbers of at most 1000';
  }
  return '';
}

/**
 * A record from its JSON text or the value parsed from it, strictly: no
 * field it does not know, every field of its type, the log and the times
 * of one length and within MAX_LOG, every number a whole one within its
 * limit. What the actions mean is verify's.
 */
export function parseRecord(input: unknown): SolveRecord | Refusal {
  let raw = input;
  if (typeof input === 'string') {
    try {
      raw = JSON.parse(input);
    } catch {
      return bad('not JSON');
    }
  }
  if (typeof raw !== 'object' || raw === null || Array.isArray(raw)) {
    return bad('not an object');
  }
  const r = raw as Record<string, unknown>;
  const unknown = Object.keys(r).find((k) => !FIELDS.has(k));
  if (unknown !== undefined) {
    return bad(`unknown field ${unknown.slice(0, 32)}`);
  }
  if (r.format !== SOLVE_FORMAT) {
    return bad('format');
  }
  if (r.version !== SOLVE_VERSION) {
    return bad('version');
  }
  const { challenge, puzzle, app, log, t, token, resendKey } = r;
  if (typeof challenge !== 'string' || !ID.test(challenge)) {
    return bad('challenge');
  }
  if (typeof puzzle !== 'string' || !ID.test(puzzle)) {
    return bad('puzzle');
  }
  if (typeof app !== 'string' || !APP.test(app)) {
    return bad('app');
  }
  if (token !== undefined && (typeof token !== 'string' || token.length > MAX_TOKEN)) {
    return bad('token');
  }
  if (resendKey !== undefined && (typeof resendKey !== 'string' || !RESEND_KEY.test(resendKey))) {
    return bad('resendKey');
  }
  if (!Array.isArray(log) || !Array.isArray(t)) {
    return bad('log and t are lists');
  }
  if (log.length === 0 || log.length > MAX_LOG) {
    return bad(`a log has 1 to ${String(MAX_LOG)} actions`);
  }
  if (t.length !== log.length) {
    return bad('t is as long as the log');
  }
  for (const [i, v] of (log as unknown[]).entries()) {
    const why = actionProblem(v);
    if (why !== '') {
      return bad(`log[${String(i)}]: ${why}`);
    }
  }
  const times = t as unknown[];
  if (!times.every((n) => isInt(n) && n >= 0 && n <= MAX_MS)) {
    return bad('t holds whole milliseconds within a year');
  }
  const record: SolveRecord = {
    format: SOLVE_FORMAT,
    version: SOLVE_VERSION,
    challenge,
    puzzle,
    app,
    log: log as Action[],
    t: times as number[],
  };
  if (token !== undefined) {
    record.token = token;
  }
  if (resendKey !== undefined) {
    record.resendKey = resendKey;
  }
  return record;
}

/** A record's JSON text, its fields in the format's order. */
export function recordText(record: SolveRecord): string {
  const { format, version, challenge, puzzle, app, log, t, token, resendKey } = record;
  const ordered: SolveRecord = { format, version, challenge, puzzle, app, log, t };
  if (token !== undefined) {
    ordered.token = token;
  }
  if (resendKey !== undefined) {
    ordered.resendKey = resendKey;
  }
  return JSON.stringify(ordered);
}

/** A move as a log keeps it: `[mover, …, dx, dy]`. */
export function moveAction(move: { movers: readonly number[]; by: readonly number[] }): number[] {
  return [...move.movers, move.by[0] ?? 0, move.by[1] ?? 0];
}

/** A log's move as a game's. */
export function actionMove(action: readonly number[]): Move {
  return {
    movers: action.slice(0, -2),
    by: [action.at(-2) ?? 0, action.at(-1) ?? 0, 0],
  };
}

/**
 * The game a log leaves, through game.ts as the page plays it: the moves
 * made (those undone too, for Redo) and the place shown. Its `solved`
 * flags are all false: a game only keeps what was done, and whether a
 * position is the goal is the rules'. The actions are taken as they are
 * (verify checks what they name).
 *
 * game.ts copies a game's moves at every move (a game is a value), which
 * would make a long log cost a time that grows with its square; so the
 * moves are kept here in one list, and `made` is given a game of only the
 * move before the place shown (all it looks at: the moves before it are
 * kept as they are, those after it dropped), its answer put in that
 * move's place. `seek` and `restarted` are game.ts's as they are.
 */
export function gameOf(problem: ProblemSnapshot, log: readonly Action[]): Game {
  const start = problem.pieces.map((p): Cell => [p.at[0], p.at[1], 0]);
  const base = newGame(problem.uid, start, false);
  let moves: Move[] = [];
  let at = 0;
  // the game as game.ts sees it; its solved flags are left empty until the end
  const view = (): Game => ({ ...base, moves, at });
  for (const a of log) {
    if (a === 'u') {
      at = seek(view(), at - 1).at;
    } else if (a === 'r') {
      at = seek(view(), at + 1).at;
    } else if (a === '0') {
      ({ moves, at } = restarted(view()));
    } else {
      const last = at > 0 ? moves.slice(at - 1, at) : [];
      const tail = made(
        { ...base, moves: last, solved: [false], at: last.length },
        actionMove(a),
        false,
      );
      moves.length = at - last.length;
      moves.push(...tail.moves);
      at = moves.length;
    }
  }
  return { ...base, moves, solved: moves.map(() => false), at };
}

/**
 * The counted path of a log: the game's moves up to the place shown after
 * the last action (moves undone are not counted; merged moves are one).
 */
export function pathOf(problem: ProblemSnapshot, log: readonly Action[]): Move[] {
  const g = gameOf(problem, log);
  return g.moves.slice(0, g.at);
}

/**
 * A path's canonical text, what its hash is of: a move a line,
 * `movers;dx,dy`, the movers sorted (a group is the same group in any
 * order).
 */
export function pathText(path: readonly Move[]): string {
  return path
    .map((m) => {
      const movers = [...m.movers].sort((a, b) => a - b).join(',');
      return `${movers};${String(m.by[0])},${String(m.by[1])}\n`;
    })
    .join('');
}

/** The SHA-256 of a path's canonical text, hex (Web Crypto: the browser, Node and Workers have it). */
export async function pathHash(path: readonly Move[]): Promise<string> {
  const bytes = new TextEncoder().encode(pathText(path));
  const digest = new Uint8Array(await crypto.subtle.digest('SHA-256', bytes));
  return [...digest].map((b) => b.toString(16).padStart(2, '0')).join('');
}

/**
 * Whether a solve of `moves` counted moves is recorded: no more than the
 * challenge's record limit. The page asks it before it submits and verify
 * before it checks a move, so they never disagree.
 */
export function isRecordable(challenge: Challenge, moves: number): boolean {
  return moves <= challenge.recordLimit;
}

// whether a move's movers are pieces of the problem, each once (a move names a few: no Set)
function moversFit(action: readonly number[], pieces: number): boolean {
  const n = action.length - 2;
  for (let i = 0; i < n; i++) {
    const m = action[i] ?? -1;
    if (m < 0 || m >= pieces || action.indexOf(m) !== i) {
      return false;
    }
  }
  return true;
}

// why the log's moves or its times are not what a page sends; null when they are
function logRefusal(problem: ProblemSnapshot, record: SolveRecord): Refusal | null {
  const pieces = problem.pieces.length;
  for (const [i, a] of record.log.entries()) {
    if (Array.isArray(a) && !moversFit(a, pieces)) {
      return { reason: 'bad_log', at: i, detail: 'a move names a piece twice or one there is not' };
    }
  }
  if (record.t[0] !== 0) {
    return { reason: 'bad_times', at: 0, detail: 'the first action is at 0' };
  }
  for (let i = 1; i < record.t.length; i++) {
    if ((record.t[i] ?? 0) < (record.t[i - 1] ?? 0)) {
      return { reason: 'bad_times', at: i, detail: 'a time before the one before it' };
    }
  }
  return null;
}

// the first move sooner than MIN_MOVE_MS after the action before it; null when none is
function tooFast(record: SolveRecord): Refusal | null {
  for (let i = 1; i < record.log.length; i++) {
    if (Array.isArray(record.log[i]) && (record.t[i] ?? 0) - (record.t[i - 1] ?? 0) < MIN_MOVE_MS) {
      return { reason: 'too_fast', at: i };
    }
  }
  return null;
}

/**
 * Verifies a parsed record as a solve of `challenge` (whose problem is
 * `problem`), in this order: the record is of this challenge and its
 * puzzle version; the counted path (pathOf) is within the record limit
 * (isRecordable), decided before anything else of the log is looked at
 * and before any move is checked, so a record over the limit is
 * `over_limit` whatever else is wrong with it (the API keeps some refused
 * records, never one over the limit: decision 0052); its moves name
 * pieces of the problem, each once, and its times go forward from 0; no
 * move came sooner than MIN_MOVE_MS after the action before it; every
 * move of the path can be made (the rules' replay); and the last reaches
 * the goal.
 */
export async function verify(
  record: SolveRecord,
  challenge: Challenge,
  problem: ProblemSnapshot,
): Promise<Verified | Refusal> {
  if (record.challenge !== challenge.id) {
    return { reason: 'unknown_challenge' };
  }
  if (record.puzzle !== challenge.puzzle || problem.uid !== challenge.problemUid) {
    return { reason: 'unknown_puzzle' };
  }
  // game.ts takes the actions as they are: a move that names no piece of the problem, or one
  // twice, still counts here (it may merge as another would), and is refused below
  const path = pathOf(problem, record.log);
  if (!isRecordable(challenge, path.length)) {
    return { reason: 'over_limit', detail: `${String(path.length)} moves` };
  }
  const wrong = logRefusal(problem, record);
  if (wrong !== null) {
    return wrong;
  }
  const fast = tooFast(record);
  if (fast !== null) {
    return fast;
  }
  const r = replay(problem, path);
  if (!r.ok) {
    return { reason: 'illegal_move', at: r.at, detail: r.why };
  }
  if (!r.solved) {
    return { reason: 'not_solved' };
  }
  return {
    moves: path.length,
    actions: record.log.length,
    durationMs: record.t.at(-1) ?? 0,
    pathHash: await pathHash(path),
    path,
  };
}

/**
 * A path as a moves file (.slmoves, moves-file.ts), so a player can open
 * the game in the desktop app: the challenge's board, start and rules,
 * named by the challenge's title and the problem's name.
 */
export function toSlmoves(
  challenge: Challenge,
  problem: ProblemSnapshot,
  path: readonly Move[],
): string {
  const cell = (c: readonly number[]): Cell => [c[0] ?? 0, c[1] ?? 0, 0];
  return serialize({
    puzzle: challenge.title,
    problem: problem.name,
    board: fileBoardOf({
      size: [problem.size[0], problem.size[1], 1],
      cells: problem.floor.map((at) => ({ at: cell(at), state: 'floor' })),
    }),
    rules: { ...problem.rules },
    pieces: problem.pieces.map((p) => ({ cells: p.cells.map(cell), at: cell(p.at) })),
    moves: path.map((m) => ({ movers: [...m.movers], by: cell(m.by) })),
  });
}
