// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the challenge page keeps in localStorage besides the game in
// progress (progress.ts), as the plan's Privacy allows: the player's
// solves (one entry a solved game within the record limit: pending until
// the API has answered, then recorded with its id, rank and edit token, or
// refused), the last name typed, and the start token of the game in
// progress. A pending entry holds its record, so a solve that could not be
// sent is sent again on the next visit. A game is known by the wall clock
// of its first move (progress.ts's t0). Every access is in a try/catch,
// and the page's store keeps in memory what storage refused (withMemory):
// in a browser that refuses localStorage the start token and the solve's
// answer last as long as the page, so a solve is timed and can be named
// (the Checkpoint's finding 6), and only a reload loses them. Stage 7's
// "Your best" reads the recorded entries. Platform-free: the store is
// passed in.

import type { Challenge } from './challenges.ts';
import { isRefusal, parseRecord } from './solve-format.ts';
import type { SolveRecord } from './solve-format.ts';

/** The part of localStorage used here (a Map-backed one in the tests). */
export interface KeyValue {
  getItem(key: string): string | null;
  setItem(key: string, value: string): void;
  removeItem(key: string): void;
}

/** One solve of the player's. */
export interface KeptSolve {
  challenge: string;
  puzzle: string;
  /** The game: the wall clock of its first move, in milliseconds since 1970. */
  game: number;
  /** The counted moves and the time, as the page showed them at the solve. */
  moves: number;
  durationMs: number;
  /** The wall clock at the solve. */
  solvedAt: number;
  state: 'pending' | 'recorded' | 'refused';
  /** While pending: the record to send (with its start token, if any). */
  record?: SolveRecord;
  /** Once recorded: the API's answer. */
  id?: string;
  editToken?: string;
  rank?: number;
  total?: number;
  timed?: boolean;
  /** The name saved for it. */
  name?: string;
  /** Once refused: why (`id` is then the solve already listed, for a duplicate). */
  reason?: string;
}

/** Where the solves are kept. */
export const SOLVES_KEY = 'sl-challenge-solves';
/** Where the last name typed is kept. */
export const NAME_KEY = 'sl-challenge-name';
/** The most solves kept (the oldest go first), and the most of them pending (a record is up to 80 KB). */
export const MAX_KEPT = 200;
export const MAX_PENDING = 10;

const STATES = new Set(['pending', 'recorded', 'refused']);

/**
 * A store over `backing` (the page's localStorage, or null where the
 * browser refuses it) that keeps in memory what `backing` refused to
 * write, and reads it back from there: so a page whose storage is refused
 * or full still knows, until it is left, the start token it was given and
 * what became of its solve. A key `backing` took is read from `backing`
 * again (another tab may write it).
 */
export function withMemory(backing: KeyValue | null): KeyValue {
  // what backing refused: a value, or null for a key removed
  const kept = new Map<string, string | null>();
  return {
    getItem(key) {
      if (kept.has(key)) {
        return kept.get(key) ?? null;
      }
      try {
        return backing?.getItem(key) ?? null;
      } catch {
        return null;
      }
    },
    setItem(key, value) {
      try {
        if (backing === null) {
          throw new Error('no storage');
        }
        backing.setItem(key, value);
        kept.delete(key);
      } catch {
        kept.set(key, value);
      }
    },
    removeItem(key) {
      try {
        if (backing === null) {
          throw new Error('no storage');
        }
        backing.removeItem(key);
        kept.delete(key);
      } catch {
        kept.set(key, null);
      }
    },
  };
}

const isNumber = (v: unknown): v is number => typeof v === 'number' && Number.isFinite(v);
const optional = (v: unknown, type: 'string' | 'number' | 'boolean'): boolean =>
  v === undefined || typeof v === type;

// a kept entry read back, or null when it is not one
function solveOf(v: unknown): KeptSolve | null {
  if (typeof v !== 'object' || v === null) {
    return null;
  }
  const s = v as Record<string, unknown>;
  if (
    typeof s.challenge !== 'string' ||
    typeof s.puzzle !== 'string' ||
    !isNumber(s.game) ||
    !isNumber(s.moves) ||
    !isNumber(s.durationMs) ||
    !isNumber(s.solvedAt) ||
    typeof s.state !== 'string' ||
    !STATES.has(s.state) ||
    !optional(s.id, 'string') ||
    !optional(s.editToken, 'string') ||
    !optional(s.rank, 'number') ||
    !optional(s.total, 'number') ||
    !optional(s.timed, 'boolean') ||
    !optional(s.name, 'string') ||
    !optional(s.reason, 'string')
  ) {
    return null;
  }
  if (s.state === 'pending') {
    const record = parseRecord(s.record);
    if (isRefusal(record)) {
      return null;
    }
    return { ...(s as unknown as KeptSolve), record };
  }
  const kept = { ...s } as unknown as KeptSolve;
  delete kept.record;
  return kept;
}

/** Every solve kept, oldest first; entries that are not solves are left out. */
export function keptSolves(store: KeyValue | null): KeptSolve[] {
  try {
    const raw: unknown = JSON.parse(store?.getItem(SOLVES_KEY) ?? '[]');
    if (!Array.isArray(raw)) {
      return [];
    }
    return (raw as unknown[]).map(solveOf).filter((s): s is KeptSolve => s !== null);
  } catch {
    return [];
  }
}

const sameGame = (a: KeptSolve, challenge: string, puzzle: string, game: number): boolean =>
  a.challenge === challenge && a.puzzle === puzzle && a.game === game;

/** The kept solve of a game of a challenge, if any. */
export function keptSolve(
  store: KeyValue | null,
  challenge: Challenge,
  game: number,
): KeptSolve | undefined {
  return keptSolves(store).find((s) => sameGame(s, challenge.id, challenge.puzzle, game));
}

/**
 * Keeps a solve in place of the kept one of its game, or after the
 * others; then drops the oldest pending entries past MAX_PENDING and the
 * oldest of all past MAX_KEPT. A recorded or refused entry holds no record.
 */
export function keepSolve(store: KeyValue | null, solve: KeptSolve): void {
  const entry: KeptSolve = { ...solve };
  if (entry.state !== 'pending') {
    delete entry.record;
  }
  let list = keptSolves(store).filter(
    (s) => !sameGame(s, entry.challenge, entry.puzzle, entry.game),
  );
  list.push(entry);
  const pending = list.filter((s) => s.state === 'pending');
  if (pending.length > MAX_PENDING) {
    const dropped = new Set(pending.slice(0, pending.length - MAX_PENDING));
    list = list.filter((s) => !dropped.has(s));
  }
  list = list.slice(-MAX_KEPT);
  try {
    store?.setItem(SOLVES_KEY, JSON.stringify(list));
  } catch {
    // storage refused or full: the entry is not kept
  }
}

/** The last name the player saved, or ''. */
export function lastName(store: KeyValue | null): string {
  try {
    return store?.getItem(NAME_KEY) ?? '';
  } catch {
    return '';
  }
}

/** Keeps the name the player saved, to offer it next time. */
export function keepName(store: KeyValue | null, name: string): void {
  try {
    store?.setItem(NAME_KEY, name);
  } catch {
    // not kept
  }
}

/** Where a challenge's start token is kept: one, of the game in progress. */
export function tokenKey(challenge: Challenge): string {
  return `sl-challenge-token:${challenge.id}:${challenge.puzzle}`;
}

/** The start token kept for a game of a challenge, or undefined. */
export function keptToken(
  store: KeyValue | null,
  challenge: Challenge,
  game: number,
): string | undefined {
  try {
    const raw: unknown = JSON.parse(store?.getItem(tokenKey(challenge)) ?? 'null');
    if (typeof raw !== 'object' || raw === null) {
      return undefined;
    }
    const { game: g, token } = raw as Record<string, unknown>;
    return g === game && typeof token === 'string' ? token : undefined;
  } catch {
    return undefined;
  }
}

/** Keeps a game's start token (in place of an earlier game's). */
export function keepToken(
  store: KeyValue | null,
  challenge: Challenge,
  game: number,
  token: string,
): void {
  try {
    store?.setItem(tokenKey(challenge), JSON.stringify({ game, token }));
  } catch {
    // not kept: the solve is recorded untimed after a reload
  }
}
