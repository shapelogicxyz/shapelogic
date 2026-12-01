// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge page's calls to the challenge API (docs/CHALLENGE-PLAN.md,
// stage 6; site/challenge-api/README.md, "What a client should know"): a
// start token at a game's first move, the solve record at its end, a name
// after it; and the reads of stage 7: every leaderboard's first rows with
// the player's ranks in one request (/challenge/), a leaderboard's page, a
// solve's rank and a solve's record (the replay), which the browser may answer from its
// cache for the API's minute unless asked for a fresh one. Every call has a time limit and never throws: it answers with
// what the server said, or that it could not be reached (no answer, a
// timeout, 429 or a 5xx, all worth trying again later). Bodies go as
// strings (text/plain), so a POST makes no preflight; no cookies are sent.
// The game never waits for any of this. Platform-free besides `fetch`,
// which the caller may pass (the unit tests' fake).

import type { Challenge } from './challenges.ts';
import type { SolveRecord } from './solve-format.ts';
import { recordText } from './solve-format.ts';

/** What a call came to. */
export type Reply =
  /** A 2xx answer and its JSON object. */
  | { kind: 'ok'; status: number; body: Record<string, unknown> }
  /** A 4xx refusal (but 429): `reason` from its body. Sending the same again would be refused again. */
  | { kind: 'refused'; status: number; reason: string; body: Record<string, unknown> }
  /** No answer, a timeout (status 0), 429 or a 5xx: worth trying again later. */
  | { kind: 'unreachable'; status: number };

/** The fetch a ChallengeApi calls (the browser's, or a test's). */
export type Fetch = (url: string, init: RequestInit) => Promise<Response>;

/** How long each call may take, in milliseconds. */
export const TIMEOUTS = { start: 3000, submit: 15_000, rename: 10_000, read: 10_000 } as const;

/**
 * How long after a game's first move a start token is still worth asking
 * for: the server accepts a solve's time only when it is no longer than
 * the time since its token was given and 5 s, so a token given later than
 * that could not cover the game's time (decision 0052).
 */
export const START_WINDOW_MS = 4000;

/** The waits between the tries of a start token, in milliseconds. */
const START_PAUSES = [0, 500, 1000, 2000];

/** The refusals of a start token: the page sends the record again without it, as untimed. */
const TOKEN_REFUSALS = new Set(['bad_token', 'token_time', 'token_used']);

/** The challenge API, as the page calls it. */
export interface ChallengeApi {
  /** POST /v1/start, within `timeoutMs`. */
  start(challenge: Challenge, timeoutMs?: number): Promise<Reply>;
  /** POST /v1/solves. */
  submit(record: SolveRecord): Promise<Reply>;
  /** PATCH /v1/solves/:id. */
  rename(id: string, name: string, editToken: string): Promise<Reply>;
  /**
   * GET /v1/leaderboard/:challenge: `limit` rows from `offset`. `fresh`
   * asks past the browser's cache (the player's own solve is newer than it).
   */
  leaderboard(challenge: string, limit: number, offset: number, fresh?: boolean): Promise<Reply>;
  /**
   * GET /v1/leaderboard/all: every leaderboard's first ten rows, and where
   * the solves `mine` (one a challenge at most) stand; `fresh` as above.
   */
  leaderboards(mine: readonly string[], fresh?: boolean): Promise<Reply>;
  /** GET /v1/solves/:id/rank. */
  rank(id: string, fresh?: boolean): Promise<Reply>;
  /** GET /v1/solves/:id: the stored record, with what the server added and the name. */
  solve(id: string): Promise<Reply>;
}

const isObject = (v: unknown): v is Record<string, unknown> =>
  typeof v === 'object' && v !== null && !Array.isArray(v);

/**
 * The API origin a page served on `hostname` calls: `staging` on the site's
 * preview copies (`<version or branch>-shapelogic.<account>.workers.dev`),
 * when the build has one, and `api` everywhere else.
 */
export function apiOriginFor(hostname: string, api: string, staging: string): string {
  return staging !== '' && hostname.endsWith('.workers.dev') ? staging : api;
}

/**
 * The API at `base` (the page's: `apiOriginFor(location.hostname,
 * __SL_CHALLENGE_API__, __SL_CHALLENGE_API_STAGING__)`), over `fetchFn`.
 */
export function challengeApi(
  base: string,
  fetchFn: Fetch = (url, init) => fetch(url, init),
): ChallengeApi {
  async function call(
    method: string,
    path: string,
    body: string | null,
    ms: number,
    cache: RequestInit['cache'] = 'no-store',
  ): Promise<Reply> {
    const controller = new AbortController();
    const timer = setTimeout(() => {
      controller.abort();
    }, ms);
    try {
      const res = await fetchFn(base + path, {
        method,
        body,
        signal: controller.signal,
        cache,
        credentials: 'omit',
        mode: 'cors',
      });
      let parsed: unknown = null;
      try {
        parsed = await res.json();
      } catch {
        // no JSON: the status says enough
      }
      const out = isObject(parsed) ? parsed : {};
      if (res.ok) {
        return { kind: 'ok', status: res.status, body: out };
      }
      if (res.status === 429 || res.status >= 500) {
        return { kind: 'unreachable', status: res.status };
      }
      const reason = typeof out.reason === 'string' ? out.reason : 'unknown';
      return { kind: 'refused', status: res.status, reason, body: out };
    } catch {
      return { kind: 'unreachable', status: 0 };
    } finally {
      clearTimeout(timer);
    }
  }
  return {
    start: (challenge, timeoutMs = TIMEOUTS.start) =>
      call(
        'POST',
        '/v1/start',
        JSON.stringify({ challenge: challenge.id, puzzle: challenge.puzzle }),
        timeoutMs,
      ),
    submit: (record) => call('POST', '/v1/solves', recordText(record), TIMEOUTS.submit),
    rename: (id, name, editToken) =>
      call(
        'PATCH',
        `/v1/solves/${encodeURIComponent(id)}`,
        JSON.stringify({ name, editToken }),
        TIMEOUTS.rename,
      ),
    leaderboard: (challenge, limit, offset, fresh = false) =>
      call(
        'GET',
        `/v1/leaderboard/${encodeURIComponent(challenge)}?limit=${String(limit)}&offset=${String(offset)}`,
        null,
        TIMEOUTS.read,
        fresh ? 'reload' : 'default',
      ),
    leaderboards: (mine, fresh = false) =>
      call(
        'GET',
        `/v1/leaderboard/all${mine.length > 0 ? `?mine=${mine.map(encodeURIComponent).join(',')}` : ''}`,
        null,
        TIMEOUTS.read,
        fresh ? 'reload' : 'default',
      ),
    rank: (id, fresh = false) =>
      call(
        'GET',
        `/v1/solves/${encodeURIComponent(id)}/rank`,
        null,
        TIMEOUTS.read,
        fresh ? 'reload' : 'default',
      ),
    solve: (id) =>
      call('GET', `/v1/solves/${encodeURIComponent(id)}`, null, TIMEOUTS.read, 'default'),
  };
}

const pause = (ms: number): Promise<void> =>
  new Promise((resolve) => {
    setTimeout(resolve, ms);
  });

/**
 * A start token for a game whose first move was at `firstMove` (the wall
 * clock), tried a few times until START_WINDOW_MS after it; null when none
 * came (the solve is then recorded untimed) or the server refused.
 */
export async function fetchStartToken(
  api: ChallengeApi,
  challenge: Challenge,
  firstMove: number,
  clock: () => number = Date.now,
  wait: (ms: number) => Promise<void> = pause,
): Promise<string | null> {
  const deadline = firstMove + START_WINDOW_MS;
  for (const ms of START_PAUSES) {
    if (ms > 0) {
      if (clock() + ms >= deadline) {
        return null;
      }
      await wait(ms);
    }
    const left = deadline - clock();
    if (left <= 0) {
      return null;
    }
    const reply = await api.start(challenge, Math.min(left, TIMEOUTS.start));
    if (reply.kind === 'ok') {
      return typeof reply.body.token === 'string' ? reply.body.token : null;
    }
    if (reply.kind === 'refused') {
      return null;
    }
  }
  return null;
}

/** An accepted solve, as POST /v1/solves answers it. */
export interface Accepted {
  id: string;
  moves: number;
  durationMs: number;
  timed: boolean;
  rank: number;
  total: number;
  editToken: string;
}

/** What sending a solve came to. */
export type Sent =
  | { kind: 'recorded'; solve: Accepted }
  /** Refused for good (`id`: the solve already listed, for a duplicate). */
  | { kind: 'refused'; reason: string; id?: string }
  /** Not answered: `record` is what to send next time (without its token once that was refused). */
  | { kind: 'unreachable'; status: number; record: SolveRecord };

// an accepted solve's reply, or null when it is not one
function acceptedOf(body: Record<string, unknown>): Accepted | null {
  const { id, moves, durationMs, timed, rank, total, editToken } = body;
  if (
    typeof id !== 'string' ||
    typeof editToken !== 'string' ||
    typeof timed !== 'boolean' ||
    ![moves, durationMs, rank, total].every((n) => typeof n === 'number')
  ) {
    return null;
  }
  return {
    id,
    editToken,
    timed,
    moves: moves as number,
    durationMs: durationMs as number,
    rank: rank as number,
    total: total as number,
  };
}

/**
 * The record without its start token: what is sent when the token was
 * refused. Its resend key stays, so the untimed record sent again after a
 * lost reply is still known as this one (the Checkpoint's finding 5).
 */
export function untimed(record: SolveRecord): SolveRecord {
  const { format, version, challenge, puzzle, app, log, t, resendKey } = record;
  const out: SolveRecord = { format, version, challenge, puzzle, app, log, t };
  if (resendKey !== undefined) {
    out.resendKey = resendKey;
  }
  return out;
}

/**
 * A new resend key for a solve (solve-format.ts's RESEND_KEY): 16 random
 * bytes as base64url, 22 characters. The page makes one at each solve and
 * keeps it with the pending record, so whichever reply is lost, the server
 * knows the record sent again as the one it took and answers with its id
 * and edit token, untimed or timed.
 */
export function newResendKey(
  random: (bytes: Uint8Array<ArrayBuffer>) => void = (b) => {
    crypto.getRandomValues(b);
  },
): string {
  const bytes = new Uint8Array(16);
  random(bytes);
  return btoa(String.fromCharCode(...bytes))
    .replace(/\+/g, '-')
    .replace(/\//g, '_')
    .replace(/=+$/, '');
}

/**
 * Sends a solve record. A refused start token (`bad_token`, `token_time`,
 * `token_used`) sends it again at once without the token, as untimed; the
 * same record sent again with its token or its resend key after a lost
 * reply is answered as the first time (200), so a retry never makes a
 * second row and the solve can still be named.
 */
export async function sendSolve(api: ChallengeApi, record: SolveRecord): Promise<Sent> {
  let sent = record;
  let reply = await api.submit(sent);
  if (reply.kind === 'refused' && TOKEN_REFUSALS.has(reply.reason) && sent.token !== undefined) {
    sent = untimed(sent);
    reply = await api.submit(sent);
  }
  if (reply.kind === 'ok') {
    const solve = acceptedOf(reply.body);
    return solve === null
      ? { kind: 'unreachable', status: reply.status, record: sent }
      : { kind: 'recorded', solve };
  }
  if (reply.kind === 'refused') {
    const id = reply.body.id;
    return typeof id === 'string'
      ? { kind: 'refused', reason: reply.reason, id }
      : { kind: 'refused', reason: reply.reason };
  }
  return { kind: 'unreachable', status: reply.status, record: sent };
}
