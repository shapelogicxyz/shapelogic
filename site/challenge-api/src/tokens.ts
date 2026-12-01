// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Worker's two tokens (docs/CHALLENGE-PLAN.md, "Times you can trust a
// little"; decision 0052), both an HMAC-SHA-256 under TOKEN_SECRET (Web
// Crypto), checked in constant time by `crypto.subtle.verify`:
//
// - the start token, given at a game's first move: `s1.<challenge>.
//   <puzzle>.<issued>.<nonce>.<mac>`. A solve sent with it is timed: its
//   time cannot be longer than the time since `issued`, and the nonce is
//   used for one solve. It proves only that; a client that waits in real
//   time can still send any time it likes above the floor between moves.
// - the edit token, given with an accepted solve: `e1.<expires>.<mac>` over
//   the solve's id. Who holds it may set the solve's name until it expires.
//
// The two are signed over different first lines, so one never passes for
// the other. Also the solves' ids, and the hash a record's resend key is
// stored as.

const encoder = new TextEncoder();

// the secret's key, made once an isolate (a secret changed gives a new one)
let imported: { secret: string; key: CryptoKey } | undefined;

async function keyOf(secret: string): Promise<CryptoKey> {
  if (imported?.secret !== secret) {
    const key = await crypto.subtle.importKey(
      'raw',
      encoder.encode(secret),
      { name: 'HMAC', hash: 'SHA-256' },
      false,
      ['sign', 'verify'],
    );
    imported = { secret, key };
  }
  return imported.key;
}

// bytes as base64url, no padding
function base64url(bytes: Uint8Array): string {
  let text = '';
  for (const b of bytes) {
    text += String.fromCharCode(b);
  }
  return btoa(text).replaceAll('+', '-').replaceAll('/', '_').replaceAll('=', '');
}

// base64url as bytes; null when it is none
function bytesOf(text: string): Uint8Array | null {
  if (!/^[A-Za-z0-9_-]*$/.test(text)) {
    return null;
  }
  try {
    const raw = atob(text.replaceAll('-', '+').replaceAll('_', '/'));
    return Uint8Array.from(raw, (c) => c.charCodeAt(0));
  } catch {
    return null;
  }
}

async function mac(secret: string, text: string): Promise<string> {
  const key = await keyOf(secret);
  return base64url(new Uint8Array(await crypto.subtle.sign('HMAC', key, encoder.encode(text))));
}

async function macFits(secret: string, text: string, given: string): Promise<boolean> {
  const bytes = bytesOf(given);
  // 32 bytes in their one spelling: base64 leaves the last character's low bits unused, and a
  // token is not to have four texts
  if (bytes?.byteLength !== 32 || base64url(bytes) !== given) {
    return false;
  }
  return crypto.subtle.verify('HMAC', await keyOf(secret), bytes, encoder.encode(text));
}

// a whole number of milliseconds as a token writes it; NaN when it is none
function timeOf(text: string): number {
  return /^[1-9][0-9]{0,15}$/.test(text) ? Number(text) : NaN;
}

/** What a start token says. */
export interface StartClaims {
  challenge: string;
  puzzle: string;
  /** When it was given, in milliseconds since 1970. */
  issued: number;
  /** Used for one solve. */
  nonce: string;
}

/** A start token for a game of `challenge` on `puzzle`, given at `now`. */
export async function startToken(
  secret: string,
  challenge: string,
  puzzle: string,
  now: number,
): Promise<string> {
  const nonce = base64url(crypto.getRandomValues(new Uint8Array(16)));
  const body = `s1.${challenge}.${puzzle}.${String(now)}.${nonce}`;
  return `${body}.${await mac(secret, `start\n${body}`)}`;
}

/** What a start token says, or null when it is not one this Worker signed. */
export async function readStartToken(secret: string, token: string): Promise<StartClaims | null> {
  const parts = token.split('.');
  const [version, challenge, puzzle, issuedText, nonce, given] = parts;
  if (
    parts.length !== 6 ||
    version !== 's1' ||
    challenge === undefined ||
    puzzle === undefined ||
    issuedText === undefined ||
    nonce === undefined ||
    given === undefined
  ) {
    return null;
  }
  const issued = timeOf(issuedText);
  const body = parts.slice(0, 5).join('.');
  if (Number.isNaN(issued) || !(await macFits(secret, `start\n${body}`, given))) {
    return null;
  }
  return { challenge, puzzle, issued, nonce };
}

/** The edit token of solve `id`, good until `expires`. */
export async function editToken(secret: string, id: string, expires: number): Promise<string> {
  return `e1.${String(expires)}.${await mac(secret, `edit\n${id}\n${String(expires)}`)}`;
}

/** Whether `token` is solve `id`'s edit token at `now`: `ok`, `expired`, or `bad`. */
export async function checkEditToken(
  secret: string,
  id: string,
  token: string,
  now: number,
): Promise<'ok' | 'expired' | 'bad'> {
  const parts = token.split('.');
  const [version, expiresText, given] = parts;
  if (parts.length !== 3 || version !== 'e1' || expiresText === undefined || given === undefined) {
    return 'bad';
  }
  const expires = timeOf(expiresText);
  if (Number.isNaN(expires) || !(await macFits(secret, `edit\n${id}\n${String(expires)}`, given))) {
    return 'bad';
  }
  return now <= expires ? 'ok' : 'expired';
}

// Crockford's base 32, lower case: no i, l, o or u
const ALPHABET = '0123456789abcdefghjkmnpqrstvwxyz';

/** What a solve's id looks like. */
export const ID_PATTERN = /^[0-9a-hjkmnp-tv-z]{26}$/;

/**
 * A new id made at `now`: ten characters of the time, then sixteen random
 * ones (80 bits), so ids sort by the time they were made and cannot be
 * guessed.
 */
export function newId(now: number): string {
  let time = '';
  let ms = now;
  for (let i = 0; i < 10; i++) {
    time = (ALPHABET[ms % 32] ?? '0') + time;
    ms = Math.floor(ms / 32);
  }
  let random = '';
  for (const b of crypto.getRandomValues(new Uint8Array(16))) {
    random += ALPHABET[b % 32] ?? '0';
  }
  return time + random;
}

/**
 * What a record's resend key is stored as: its SHA-256, hex. The key is a
 * secret of the page's own making (who shows it again is given the solve's
 * edit token again), so the row keeps only this.
 */
export async function resendHash(key: string): Promise<string> {
  const digest = new Uint8Array(await crypto.subtle.digest('SHA-256', encoder.encode(key)));
  let hex = '';
  for (const b of digest) {
    hex += b.toString(16).padStart(2, '0');
  }
  return hex;
}
