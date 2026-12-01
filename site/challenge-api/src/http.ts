// SPDX-License-Identifier: GPL-3.0-or-later
//
// What every route shares: replies as JSON, a refusal's shape, a body read
// with its bytes counted, and the key a client is rate limited by.

/** A reply of JSON text already written; never cached unless `headers` says so. */
export function jsonText(
  status: number,
  text: string,
  headers: Record<string, string> = {},
): Response {
  return new Response(text, {
    status,
    headers: {
      'Content-Type': 'application/json; charset=utf-8',
      'Cache-Control': 'no-store',
      'X-Content-Type-Options': 'nosniff',
      ...headers,
    },
  });
}

/** A JSON reply; never cached unless `headers` says so. */
export function json(
  status: number,
  body: unknown,
  headers: Record<string, string> = {},
): Response {
  return jsonText(status, JSON.stringify(body), headers);
}

/** A refusal: `{reason, …}` with its status. */
export function refusal(
  status: number,
  reason: string,
  more: Record<string, unknown> = {},
  headers: Record<string, string> = {},
): Response {
  return json(status, { reason, ...more }, headers);
}

/** 429 from a rate limiter: try again in a minute. */
export function rateLimited(): Response {
  return refusal(429, 'rate_limited', {}, { 'Retry-After': '60' });
}

/** What a body read gives besides its text. */
export type BodyProblem = 'too_large' | 'not_text';

/**
 * A request's body as text, read no further than `max` bytes: refused by
 * its Content-Length before anything is read, and by the bytes counted as
 * they come (a body sent in chunks has no length to trust).
 */
export async function readText(
  request: Request,
  max: number,
): Promise<{ text: string } | { problem: BodyProblem }> {
  const declared = request.headers.get('Content-Length');
  if (declared !== null && !(Number(declared) <= max)) {
    return { problem: 'too_large' };
  }
  if (request.body === null) {
    return { text: '' };
  }
  const reader = request.body.getReader() as ReadableStreamDefaultReader<Uint8Array>;
  const chunks: Uint8Array[] = [];
  let total = 0;
  for (;;) {
    const { done, value } = await reader.read();
    if (done) {
      break;
    }
    total += value.byteLength;
    if (total > max) {
      await reader.cancel();
      return { problem: 'too_large' };
    }
    chunks.push(value);
  }
  const bytes = new Uint8Array(total);
  let at = 0;
  for (const c of chunks) {
    bytes.set(c, at);
    at += c.byteLength;
  }
  try {
    return { text: new TextDecoder('utf-8', { fatal: true, ignoreBOM: false }).decode(bytes) };
  } catch {
    return { problem: 'not_text' };
  }
}

/**
 * The key a client is rate limited by: its address as Cloudflare gives it,
 * an IPv6 address by its /64 (one client holds the whole of one). It goes
 * to the rate limiter only: never stored, never logged.
 */
export function clientKey(request: Request): string {
  const ip = request.headers.get('CF-Connecting-IP') ?? '';
  if (!ip.includes(':')) {
    return ip === '' ? 'local' : ip;
  }
  // the first four groups, `::` written out
  const [head = '', tail] = ip.toLowerCase().split('::');
  const groups = head === '' ? [] : head.split(':');
  if (tail !== undefined) {
    const rest = tail === '' ? [] : tail.split(':');
    while (groups.length + rest.length < 8) {
      groups.push('0');
    }
    groups.push(...rest);
  }
  return groups
    .slice(0, 4)
    .map((g) => g.replace(/^0+(?=.)/, ''))
    .join(':');
}
