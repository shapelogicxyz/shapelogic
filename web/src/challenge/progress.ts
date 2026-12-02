// SPDX-License-Identifier: GPL-3.0-or-later
//
// The game in progress on the challenge page (docs/CHALLENGE-PLAN.md,
// stage 4): every action with its time, as the solve record keeps them
// (solve-format.ts's log and t), the game they leave (renderer/play/game.ts,
// so Undo, Redo, Restart and merged moves count as in the app) and whether
// it is solved (the rules' isGoal). A solve ends the game: no action is
// taken after it. Kept as text in the page's localStorage, per challenge
// and puzzle version, so a long solve survives a reload; text that is no
// game of this problem (another version's, a broken copy) is dropped.
// Platform-free: the page passes the clock.

import { made, newGame, placesAt, restarted, seek } from '../renderer/play/game.ts';
import type { Cell, Game } from '../renderer/play/game.ts';
import type { Challenge } from './challenges.ts';
import { isGoal, replay } from './rules/play.ts';
import { actionMove, gameOf, isRecordable, MAX_LOG, MAX_MS, MIN_MOVE_MS } from './solve-format.ts';
import type { Action } from './solve-format.ts';
import type { ProblemSnapshot } from './snapshot.ts';

/** A game on the challenge page: what was done, when, and what it left. */
export interface Progress {
  /** Every action, in order (the solve record's `log`). */
  readonly log: readonly Action[];
  /** For each action, milliseconds since the first (the record's `t`). */
  readonly t: readonly number[];
  /** The wall clock at the first action, in milliseconds since 1970; null before it. */
  readonly t0: number | null;
  /** The game the actions leave: its moves (those undone too, for Redo) and the place shown. */
  readonly game: Game;
  /** The position shown is the goal: the game is over. */
  readonly solved: boolean;
}

/** The version of the text progressText writes. */
const SAVED_VERSION = 1;

/** Where a challenge's game is kept in localStorage: one per challenge and puzzle version. */
export function storageKey(challenge: Challenge): string {
  return `sl-challenge:${challenge.id}:${challenge.puzzle}`;
}

const startOf = (problem: ProblemSnapshot): Cell[] =>
  problem.pieces.map((p): Cell => [p.at[0], p.at[1], 0]);

/** A game not yet begun. */
export function freshProgress(problem: ProblemSnapshot): Progress {
  return {
    log: [],
    t: [],
    t0: null,
    game: newGame(problem.uid, startOf(problem), false),
    solved: false,
  };
}

/** The counted moves: the game's moves up to the place shown, as the record's path counts them. */
export function countedMoves(p: Progress): number {
  return p.game.at;
}

/** Why no solve of a game can be recorded any more (gameFull). */
export type FullWhy = 'log' | 'time';

/**
 * Why no solve of this game can be recorded any more, whatever is undone,
 * or null while one can: its log is past what a record may hold (MAX_LOG,
 * 'log'), or its time at the wall clock `now` is past a record's (MAX_MS,
 * 'time': begun over a year ago, so its next action, or its solve, is
 * further from its first than a record may say). The page then lets
 * Restart begin a new game, with a new log and clock, and never sends a
 * solve of it (the server would refuse it as bad_record).
 */
export function gameFull(p: Progress, now: number): FullWhy | null {
  if (p.log.length > MAX_LOG) {
    return 'log';
  }
  return elapsed(p, now) > MAX_MS ? 'time' : null;
}

/** Whether a solve of this game, as it stands at `now`, would be recorded: within the record limit, the log's and the time's. */
export function recordable(challenge: Challenge, p: Progress, now: number): boolean {
  return isRecordable(challenge, countedMoves(p)) && gameFull(p, now) === null;
}

/** Whether an action would change the game now (Undo with nothing to undo, or anything after the solve, would not). */
export function canAct(p: Progress, action: Action): boolean {
  if (p.solved) {
    return false;
  }
  switch (action) {
    case 'u':
      return p.game.at > 0;
    case 'r':
      return p.game.at < p.game.moves.length;
    case '0':
      return p.game.moves.length > 0;
    default:
      return true;
  }
}

/**
 * The game after `action` at the wall clock `now`, logged with its time.
 * The first action is at 0; a time never goes back, and a move is logged
 * at least MIN_MOVE_MS after the action before it (the record's floor:
 * only a drag quicker than a human's is moved later, by under 100 ms).
 * An action canAct refuses leaves the game as it is.
 */
export function act(problem: ProblemSnapshot, p: Progress, action: Action, now: number): Progress {
  if (!canAct(p, action)) {
    return p;
  }
  let game: Game;
  if (action === 'u') {
    game = seek(p.game, p.game.at - 1);
  } else if (action === 'r') {
    game = seek(p.game, p.game.at + 1);
  } else if (action === '0') {
    game = restarted(p.game);
  } else {
    game = made(p.game, actionMove(action), false);
  }
  const t0 = p.t0 ?? now;
  const last = p.t.at(-1);
  const time =
    last === undefined ? 0 : Math.max(now - t0, last + (Array.isArray(action) ? MIN_MOVE_MS : 0));
  return {
    log: [...p.log, action],
    t: [...p.t, time],
    t0,
    game,
    solved: game.at > 0 && isGoal(problem, placesAt(game)),
  };
}

/** The game's time at `now`, in milliseconds: from the first action, stopped at the solve (the solve time). */
export function elapsed(p: Progress, now: number): number {
  const last = p.t.at(-1) ?? 0;
  if (p.t0 === null || p.solved) {
    return last;
  }
  return Math.max(last, now - p.t0);
}

/** "0:07", "12:30", "1:02:03". */
export function clockText(ms: number): string {
  const s = Math.floor(Math.max(0, ms) / 1000);
  const two = (n: number): string => String(n).padStart(2, '0');
  const h = Math.floor(s / 3600);
  const m = Math.floor((s % 3600) / 60);
  return h > 0 ? `${String(h)}:${two(m)}:${two(s % 60)}` : `${String(m)}:${two(s % 60)}`;
}

/** A rank's words: "1st", "2nd", "3rd", "4th", "11th", "21st", "112th". */
export function ordinal(n: number): string {
  const tens = n % 100;
  const ones = n % 10;
  const suffix =
    tens >= 11 && tens <= 13
      ? 'th'
      : ones === 1
        ? 'st'
        : ones === 2
          ? 'nd'
          : ones === 3
            ? 'rd'
            : 'th';
  return `${String(n)}${suffix}`;
}

/** A game as the text localStorage keeps. */
export function progressText(p: Progress): string {
  return JSON.stringify({ v: SAVED_VERSION, t0: p.t0, log: p.log, t: p.t });
}

// whether a value is an action of a log, in form (what it names is checked by the replay)
const isAction = (v: unknown): v is Action =>
  v === 'u' ||
  v === 'r' ||
  v === '0' ||
  (Array.isArray(v) && v.length >= 3 && v.every((n) => Number.isSafeInteger(n)));

/**
 * The game kept as `text` (progressText), or null when it is none of this
 * problem: not of the form, times out of order, or a move the rules refuse
 * (every move made, those undone too).
 */
export function restoreProgress(problem: ProblemSnapshot, text: string): Progress | null {
  let raw: unknown;
  try {
    raw = JSON.parse(text);
  } catch {
    return null;
  }
  if (typeof raw !== 'object' || raw === null) {
    return null;
  }
  const { v, t0, log, t } = raw as Record<string, unknown>;
  if (v !== SAVED_VERSION || !Array.isArray(log) || !Array.isArray(t) || log.length !== t.length) {
    return null;
  }
  const actions = log as unknown[];
  const times = t as unknown[];
  if (log.length === 0) {
    return t0 === null ? freshProgress(problem) : null;
  }
  if (typeof t0 !== 'number' || !Number.isFinite(t0) || !actions.every(isAction)) {
    return null;
  }
  if (
    !times.every((n, i) => typeof n === 'number' && n >= (i === 0 ? 0 : (times[i - 1] as number)))
  ) {
    return null;
  }
  const game = gameOf(problem, actions);
  if (!replay(problem, game.moves).ok) {
    return null;
  }
  return {
    log: actions,
    t: times as number[],
    t0,
    game,
    solved: game.at > 0 && isGoal(problem, placesAt(game)),
  };
}
