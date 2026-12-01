// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the Worker is given (wrangler.jsonc, and .dev.vars for local runs):
// its bindings, its settings, and the limits that are this Worker's own
// (the record's limits are web/src/challenge/solve-format.ts's).

/** The Worker's bindings and variables. */
export interface Env {
  /** D1: the leaderboard index (migrations/). */
  DB: D1Database;
  /** R2: the records, `solves/<challenge>/<puzzle>/<id>.json`, and `rejected/<day>/<id>.json`. */
  RECORDS: R2Bucket;
  /** Solves and names, per client address. */
  SUBMIT_LIMIT: RateLimit;
  /** Start tokens, per client address. */
  START_LIMIT: RateLimit;
  /** Leaderboards, ranks and records read, per client address. */
  READ_LIMIT: RateLimit;
  /** The one origin whose pages may call the API. */
  ALLOWED_ORIGIN: string;
  /** Signs start and edit tokens (a secret; never in the repo). */
  TOKEN_SECRET?: string;
  /** `1`: pages on localhost may call the API too. Never set in production. */
  ALLOW_LOCAL_ORIGIN?: string;
  /** `1`: the site's preview copies (`*-shapelogic.<account>.workers.dev`) may call the API too. Staging only. */
  ALLOW_PREVIEW_ORIGIN?: string;
  /** `1`: the test challenge is accepted. Never set in production. */
  ALLOW_TEST_CHALLENGE?: string;
  /** Accepted solves a day for each challenge. */
  DAILY_CAP?: string;
  /** Refused records kept a day. */
  REJECTED_CAP?: string;
}

/** The shortest TOKEN_SECRET the Worker signs with. */
export const MIN_SECRET = 16;
/** Accepted solves a day for each challenge, when DAILY_CAP does not say. */
export const DAILY_CAP = 500;
/** Refused records kept a day, when REJECTED_CAP does not say. */
export const REJECTED_CAP = 50;
/** The largest body of a start or a name, in bytes. */
export const MAX_SMALL_BODY = 2048;
/**
 * How long a reply may be behind, in seconds: what the browser keeps a
 * read, and how long this Worker goes on what it last read of the
 * leaderboards' versions (and keeps a record's reply).
 */
export const CACHE_SECONDS = 60;
/**
 * How long a leaderboard's page and a solve's rank are kept under the
 * version of the leaderboard they were read at, in seconds: until then
 * they are read from D1 again only when the version has changed.
 */
export const KEPT_SECONDS = 24 * 60 * 60;
/** The two pages a leaderboard is read by: its first ten rows, and fifty rows from a multiple of fifty. */
export const SUMMARY_ROWS = 10;
export const PAGE_ROWS = 50;
/**
 * How many times a solve's name may be set. Every new name is a new
 * version of its leaderboard, read again by whoever looks: without a
 * limit, whoever holds one edit token could have every page read from D1
 * again as often as the token is taken.
 */
export const MAX_RENAMES = 5;
/** How much longer than the time since its start token a solve's time may be, in milliseconds. */
export const TOKEN_SLACK_MS = 5000;
/** How long a solve's name can be set, in milliseconds. */
export const EDIT_MS = 24 * 60 * 60 * 1000;

/** The secret the tokens are signed with, or undefined when none fit to sign with is set. */
export function secretOf(env: Env): string | undefined {
  const s = env.TOKEN_SECRET;
  return s !== undefined && s.length >= MIN_SECRET ? s : undefined;
}

/** Whether this Worker accepts the test challenge. */
export function allowsTest(env: Env): boolean {
  return env.ALLOW_TEST_CHALLENGE === '1';
}

// a cap from its variable: a whole number of 0 or more, else the default
function capOf(text: string | undefined, fallback: number): number {
  const n = text === undefined ? NaN : Number(text);
  return Number.isSafeInteger(n) && n >= 0 ? n : fallback;
}

/** Accepted solves a day for each challenge. */
export function dailyCap(env: Env): number {
  return capOf(env.DAILY_CAP, DAILY_CAP);
}

/** Refused records kept a day. */
export function rejectedCap(env: Env): number {
  return capOf(env.REJECTED_CAP, REJECTED_CAP);
}
