// SPDX-License-Identifier: GPL-3.0-or-later
//
// The writes (docs/CHALLENGE-PLAN.md; decision 0052): a start token for a
// game, a solve verified and stored, a solve's name. The client is not
// trusted with anything: a solve is its log, the counted path is derived
// from the log here and every move of it checked with the same rules the
// page plays by (web/src/challenge/solve-format.ts's `verify`, over
// rules/play.ts), before a row or an object is written.
//
// A solve's checks, in order: the body's size, the record's form, the
// challenge, the start token when one is sent (signed by this Worker, for
// this challenge and puzzle version, and the solve's time no longer than
// the time since it was given), `verify` (the puzzle version, the log, the
// record limit before any move is checked, the floor between moves, the
// rules, the goal), then the index: the path not stored already, the nonce
// not used, the day's cap. Then the object is put, then the row.
//
// A solve sent twice (its reply never arrived) is told apart from a copy by
// what only its sender has: the start token it was timed with, or the
// resend key the page made for it (`resendKey`, stored as a hash). Either
// gets the first reply again; a copy without them is a `duplicate`.

import { challengeById, problemOf } from '../../../web/src/challenge/challenges.ts';
import type { Challenge } from '../../../web/src/challenge/challenges.ts';
import { cleanName, NAME_REFUSALS } from '../../../web/src/challenge/names.ts';
import {
  isRefusal,
  MAX_BODY_BYTES,
  MAX_MS,
  parseRecord,
  recordText,
  SOLVE_VERSION,
  verify,
} from '../../../web/src/challenge/solve-format.ts';
import type { Refusal, SolveRecord, Verified } from '../../../web/src/challenge/solve-format.ts';

import {
  allowsTest,
  dailyCap,
  EDIT_MS,
  MAX_RENAMES,
  MAX_SMALL_BODY,
  rejectedCap,
  secretOf,
  TOKEN_SLACK_MS,
} from './env.ts';
import type { Env } from './env.ts';
import { clientKey, json, rateLimited, readText, refusal } from './http.ts';
import { boardOf, countOf, forget, recordKey, standingQueries } from './leaderboard.ts';
import type { Ranked } from './leaderboard.ts';
import {
  checkEditToken,
  editToken,
  ID_PATTERN,
  newId,
  readStartToken,
  resendHash,
  startToken,
} from './tokens.ts';
import type { StartClaims } from './tokens.ts';

const DAY_MS = 24 * 60 * 60 * 1000;

/**
 * The refusals of `verify` whose records are kept under rejected/: the
 * page checks all of these before it sends a solve, so one that arrives
 * is a page and a Worker that disagree (or a record made by hand).
 */
const KEPT = new Set(['bad_log', 'bad_times', 'too_fast', 'illegal_move', 'not_solved']);

// a body's JSON object with exactly these string fields; null when it is anything else
function stringFields<K extends string>(
  text: string,
  names: readonly K[],
): Record<K, string> | null {
  let raw: unknown;
  try {
    raw = JSON.parse(text);
  } catch {
    return null;
  }
  if (typeof raw !== 'object' || raw === null || Array.isArray(raw)) {
    return null;
  }
  const r = raw as Record<string, unknown>;
  if (Object.keys(r).length !== names.length || !names.every((n) => typeof r[n] === 'string')) {
    return null;
  }
  return r as Record<K, string>;
}

// a small body's text, or the reply that refuses it
async function smallBody(request: Request): Promise<string | Response> {
  const body = await readText(request, MAX_SMALL_BODY);
  if ('problem' in body) {
    return body.problem === 'too_large' ? refusal(413, 'too_large') : refusal(422, 'bad_request');
  }
  return body.text;
}

/** POST /v1/start: `{challenge, puzzle}` → `{token}`, the start token of a game begun now. */
export async function start(request: Request, env: Env): Promise<Response> {
  const secret = secretOf(env);
  if (secret === undefined) {
    return refusal(503, 'not_configured');
  }
  if (!(await env.START_LIMIT.limit({ key: clientKey(request) })).success) {
    return rateLimited();
  }
  const text = await smallBody(request);
  if (typeof text !== 'string') {
    return text;
  }
  const asked = stringFields(text, ['challenge', 'puzzle']);
  if (asked === null) {
    return refusal(422, 'bad_request');
  }
  const challenge = challengeById(asked.challenge, allowsTest(env));
  if (challenge === undefined) {
    return refusal(422, 'unknown_challenge');
  }
  if (asked.puzzle !== challenge.puzzle) {
    return refusal(422, 'unknown_puzzle');
  }
  return json(200, { token: await startToken(secret, challenge.id, challenge.puzzle, Date.now()) });
}

// a refusal of the record as the API says it
function refused(r: Refusal): Response {
  return refusal(422, r.reason, {
    ...(r.at === undefined ? {} : { at: r.at }),
    ...(r.detail === undefined ? {} : { detail: r.detail }),
  });
}

// the record without its start token and its resend key, which are never stored
function withoutToken(record: SolveRecord): SolveRecord {
  const { format, version, challenge, puzzle, app, log, t } = record;
  return { format, version, challenge, puzzle, app, log, t };
}

// the day of a time, YYYY-MM-DD (UTC)
const dayOf = (ms: number): string => new Date(ms).toISOString().slice(0, 10);

/**
 * Keeps a refused record to look at: `rejected/<day>/<id>.json` (the
 * refusal and the record) and its row, up to the day's cap. Never the
 * start token.
 */
async function keepRejected(
  env: Env,
  record: SolveRecord,
  why: Refusal,
  now: number,
): Promise<void> {
  const day = dayOf(now);
  const kept = await env.DB.prepare('SELECT COUNT(*) AS n FROM rejected WHERE day = ?1')
    .bind(day)
    .first<number>('n');
  if ((kept ?? 0) >= rejectedCap(env)) {
    return;
  }
  const id = newId(now);
  const head = JSON.stringify({
    id,
    created: now,
    reason: why.reason,
    at: why.at,
    detail: why.detail,
  });
  await env.RECORDS.put(
    `rejected/${day}/${id}.json`,
    `${head.slice(0, -1)},"record":${recordText(withoutToken(record))}}`,
    { httpMetadata: { contentType: 'application/json' } },
  );
  await env.DB.prepare(
    `INSERT INTO rejected (id, day, challenge, puzzle, reason, at, detail, app, actions, created)
     VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10)`,
  )
    .bind(
      id,
      day,
      record.challenge,
      record.puzzle,
      why.reason,
      why.at ?? null,
      why.detail ?? null,
      record.app,
      record.log.length,
      now,
    )
    .run();
}

// a solve's row, as far as the checks before a write read it
interface Row extends Ranked {
  nonce: string | null;
  resend: string | null;
}

const ROW = 'id, challenge, puzzle, moves, timed, duration_ms, created, nonce, resend';

// what an accepted solve is answered with
async function accepted(
  env: Env,
  secret: string,
  status: 200 | 201,
  row: Ranked,
  standing: readonly (D1Result | undefined)[],
): Promise<Response> {
  return json(status, {
    id: row.id,
    moves: row.moves,
    durationMs: row.duration_ms,
    timed: row.timed === 1,
    rank: countOf(standing[0]) + 1,
    total: boardOf(standing[1]).total,
    editToken: await editToken(secret, row.id, row.created + EDIT_MS),
  });
}

/**
 * What the index says against storing a solve, as the reply; null when
 * nothing does. The same path sent again by the sender of the row it made
 * is that solve sent twice (a reply that never arrived): it is answered as
 * it was, with the same edit token. The sender is known by the row's start
 * token, or by its resend key (`resend`, the hash of the one this record
 * came with; null when it came with none). Any other copy of a path is a
 * duplicate.
 */
async function standsAgainst(
  env: Env,
  secret: string,
  challenge: Challenge,
  verified: Verified,
  claims: StartClaims | null,
  resend: string | null,
  now: number,
): Promise<Response | null> {
  const db = env.DB;
  const [twins, used, today] = await db.batch([
    db
      .prepare(`SELECT ${ROW} FROM solves WHERE challenge = ?1 AND puzzle = ?2 AND path_hash = ?3`)
      .bind(challenge.id, challenge.puzzle, verified.pathHash),
    db.prepare('SELECT id FROM solves WHERE nonce = ?1').bind(claims?.nonce ?? null),
    db
      .prepare('SELECT COUNT(*) AS n FROM solves WHERE challenge = ?1 AND created >= ?2')
      .bind(challenge.id, now - (now % DAY_MS)),
  ]);
  const twin = twins?.results[0] as Row | undefined;
  if (twin !== undefined) {
    if (
      (claims !== null && twin.nonce === claims.nonce) ||
      (resend !== null && twin.resend === resend)
    ) {
      return accepted(env, secret, 200, twin, await db.batch(standingQueries(db, twin)));
    }
    return refusal(422, 'duplicate', { id: twin.id });
  }
  if ((used?.results.length ?? 0) > 0) {
    return refusal(422, 'token_used');
  }
  if (countOf(today) >= dailyCap(env)) {
    return refusal(429, 'daily_cap', {}, { 'Retry-After': '3600' });
  }
  return null;
}

/**
 * POST /v1/solves: a record, verified and stored. 201 `{id, moves,
 * durationMs, timed, rank, total, editToken}`; 422 `{reason, at?, detail?}`
 * for a record refused; 413 for a body over the limit; 429 for the rate
 * limit and the day's cap.
 */
export async function submit(request: Request, env: Env, ctx: ExecutionContext): Promise<Response> {
  const secret = secretOf(env);
  if (secret === undefined) {
    return refusal(503, 'not_configured');
  }
  if (!(await env.SUBMIT_LIMIT.limit({ key: clientKey(request) })).success) {
    return rateLimited();
  }
  const body = await readText(request, MAX_BODY_BYTES);
  if ('problem' in body) {
    return body.problem === 'too_large'
      ? refusal(413, 'too_large')
      : refusal(422, 'bad_record', { detail: 'not UTF-8' });
  }
  const record = parseRecord(body.text);
  if (isRefusal(record)) {
    return refused(record);
  }
  const challenge = challengeById(record.challenge, allowsTest(env));
  const problem = challenge === undefined ? undefined : problemOf(challenge);
  if (challenge === undefined || problem === undefined) {
    return refusal(422, 'unknown_challenge');
  }
  const now = Date.now();
  let claims: StartClaims | null = null;
  if (record.token !== undefined) {
    claims = await readStartToken(secret, record.token);
    if (
      claims?.challenge !== challenge.id ||
      claims.puzzle !== record.puzzle ||
      claims.issued > now + TOKEN_SLACK_MS ||
      now - claims.issued > MAX_MS + DAY_MS
    ) {
      return refusal(422, 'bad_token');
    }
    if ((record.t.at(-1) ?? 0) > now - claims.issued + TOKEN_SLACK_MS) {
      return refusal(422, 'token_time');
    }
  }
  const verified = await verify(record, challenge, problem);
  if (isRefusal(verified)) {
    if (KEPT.has(verified.reason)) {
      // a failure to keep it changes nothing of the refusal
      ctx.waitUntil(keepRejected(env, record, verified, now).catch(() => undefined));
    }
    return refused(verified);
  }

  const resend = record.resendKey === undefined ? null : await resendHash(record.resendKey);
  const id = newId(now);
  const row: Ranked = {
    id,
    challenge: challenge.id,
    puzzle: challenge.puzzle,
    moves: verified.moves,
    timed: claims === null ? 0 : 1,
    duration_ms: verified.durationMs,
    created: now,
  };
  // the stored record: the record as sent, without its token, and what the server knows of
  // it, as JSON text. Not gzipped: compressing a full log would take a tenth of the CPU a
  // request has, and a record is 80 KB at most
  const added = JSON.stringify({
    id,
    moves: row.moves,
    durationMs: row.duration_ms,
    timed: row.timed === 1,
    created: now,
  });
  const key = recordKey(challenge.id, challenge.puzzle, id);
  const insert = env.DB.prepare(
    `INSERT INTO solves (id, challenge, puzzle, moves, actions, duration_ms, timed, path_hash,
                         nonce, app, format, created, resend)
     VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13)`,
  ).bind(
    id,
    row.challenge,
    row.puzzle,
    row.moves,
    verified.actions,
    row.duration_ms,
    row.timed,
    verified.pathHash,
    claims?.nonce ?? null,
    record.app,
    SOLVE_VERSION,
    now,
    resend,
  );
  const against = await standsAgainst(env, secret, challenge, verified, claims, resend, now);
  if (against !== null) {
    return against;
  }
  await env.RECORDS.put(key, `${recordText(withoutToken(record)).slice(0, -1)},${added.slice(1)}`, {
    httpMetadata: { contentType: 'application/json' },
  });
  try {
    const [, ...standing] = await env.DB.batch([insert, ...standingQueries(env.DB, row)]);
    forget(request, ctx, id);
    return await accepted(env, secret, 201, row, standing);
  } catch (e) {
    // no row: the object goes again
    ctx.waitUntil(env.RECORDS.delete(key));
    if (e instanceof Error && e.message.includes('UNIQUE constraint failed')) {
      // another request stored the same path or nonce between the look and the write: the
      // look now says which
      const lost = await standsAgainst(env, secret, challenge, verified, claims, resend, now);
      if (lost !== null) {
        return lost;
      }
    }
    throw e;
  }
}

/**
 * PATCH /v1/solves/:id: `{name, editToken}` → 200 `{id, name}`. 403 for an
 * edit token that is not this solve's or has expired, for a hidden solve,
 * and for a solve named MAX_RENAMES times already (`name_changes`); 422
 * `{reason: 'name', refused, message}` for a name refused.
 */
export async function rename(
  request: Request,
  env: Env,
  ctx: ExecutionContext,
  id: string,
): Promise<Response> {
  const secret = secretOf(env);
  if (secret === undefined) {
    return refusal(503, 'not_configured');
  }
  if (!(await env.SUBMIT_LIMIT.limit({ key: clientKey(request) })).success) {
    return rateLimited();
  }
  if (!ID_PATTERN.test(id)) {
    return refusal(404, 'not_found');
  }
  const text = await smallBody(request);
  if (typeof text !== 'string') {
    return text;
  }
  const asked = stringFields(text, ['name', 'editToken']);
  if (asked === null) {
    return refusal(422, 'bad_request');
  }
  const token = await checkEditToken(secret, id, asked.editToken, Date.now());
  if (token !== 'ok') {
    return refusal(403, token === 'expired' ? 'edit_token_expired' : 'bad_edit_token');
  }
  const cleaned = cleanName(asked.name);
  if ('refused' in cleaned) {
    return refusal(422, 'name', {
      refused: cleaned.refused,
      message: NAME_REFUSALS[cleaned.refused],
    });
  }
  const changed = await env.DB.prepare(
    `UPDATE solves SET name = ?1, renames = renames + 1
     WHERE id = ?2 AND hidden = 0 AND renames < ?3 RETURNING challenge`,
  )
    .bind(cleaned.name, id, MAX_RENAMES)
    .first<string>('challenge');
  if (changed === null) {
    const there = await env.DB.prepare('SELECT hidden FROM solves WHERE id = ?1')
      .bind(id)
      .first<number>('hidden');
    if (there === null) {
      return refusal(404, 'not_found');
    }
    return there === 0 ? refusal(403, 'name_changes') : refusal(403, 'hidden');
  }
  forget(request, ctx, id);
  return json(200, { id, name: cleaned.name });
}
