// SPDX-License-Identifier: GPL-3.0-or-later
//
// The tokens (src/tokens.ts): a start token says what it was given for and
// when, an edit token is one solve's until it expires, and neither passes
// when a character of it is changed, under another secret, or for the
// other's job. The solves' ids.

import { describe, expect, it } from 'vitest';

import {
  checkEditToken,
  editToken,
  ID_PATTERN,
  newId,
  readStartToken,
  startToken,
} from '../src/tokens.ts';

const SECRET = 'a secret of sixteen characters or more';
const NOW = 1_800_000_000_000;
const BASE64URL = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_';

describe('the start token', () => {
  it('says the challenge, the puzzle, the time and a nonce of its own', async () => {
    const a = await startToken(SECRET, 'heart8-b1', 'heart8-v1-0ee0214ab0b291e5', NOW);
    const b = await startToken(SECRET, 'heart8-b1', 'heart8-v1-0ee0214ab0b291e5', NOW);
    const claims = await readStartToken(SECRET, a);
    expect(claims).toEqual({
      challenge: 'heart8-b1',
      puzzle: 'heart8-v1-0ee0214ab0b291e5',
      issued: NOW,
      nonce: expect.stringMatching(/^[A-Za-z0-9_-]{22}$/) as string,
    });
    expect((await readStartToken(SECRET, b))?.nonce).not.toBe(claims?.nonce);
    expect(a.length).toBeLessThan(200);
  });

  it('is refused with any part changed, under another secret, or when it is no token', async () => {
    const token = await startToken(SECRET, 'heart8-b1', 'heart8-v1-0ee0214ab0b291e5', NOW);
    const parts = token.split('.');
    const mac = parts[5] ?? '';
    const changed = [
      ['s2', ...parts.slice(1)],
      [parts[0], 'heart8-b2', ...parts.slice(2)],
      [...parts.slice(0, 2), 'heart8-v2-0ee0214ab0b291e5', ...parts.slice(3)],
      [...parts.slice(0, 3), String(NOW - 60_000), ...parts.slice(4)],
      [...parts.slice(0, 4), 'AAAAAAAAAAAAAAAAAAAAAA', parts[5]],
      [...parts.slice(0, 5), `${mac.startsWith('A') ? 'B' : 'A'}${mac.slice(1)}`],
      // the last character's low two bits are no part of the signature's bytes: the three
      // other spellings of the same bytes are refused too
      ...[1, 2, 3].map((k) => [
        ...parts.slice(0, 5),
        `${mac.slice(0, -1)}${BASE64URL[BASE64URL.indexOf(mac.at(-1) ?? '') + k] ?? ''}`,
      ]),
      [...parts.slice(0, 5), ''],
      parts.slice(0, 5),
      [...parts, 'more'],
    ].map((p) => p.join('.'));
    // a signature as this Worker writes it ends on a character whose low two bits are 0
    expect(BASE64URL.indexOf(mac.at(-1) ?? '') % 4).toBe(0);
    for (const bad of [...changed, '', 'token', '.....', 's1.a.b.1.c.!!!']) {
      expect(await readStartToken(SECRET, bad), bad).toBeNull();
    }
    expect(await readStartToken(`${SECRET}.`, token)).toBeNull();
    expect(await readStartToken(SECRET, token)).not.toBeNull();
  });
});

describe('the edit token', () => {
  const ID = newId(NOW);

  it("is one solve's, until it expires", async () => {
    const token = await editToken(SECRET, ID, NOW + 1000);
    expect(await checkEditToken(SECRET, ID, token, NOW)).toBe('ok');
    expect(await checkEditToken(SECRET, ID, token, NOW + 1000)).toBe('ok');
    expect(await checkEditToken(SECRET, ID, token, NOW + 1001)).toBe('expired');
    expect(await checkEditToken(SECRET, newId(NOW), token, NOW)).toBe('bad');
    expect(await checkEditToken(`${SECRET}.`, ID, token, NOW)).toBe('bad');
  });

  it('is refused with its time moved on, cut short, or when it is no token', async () => {
    const token = await editToken(SECRET, ID, NOW + 1000);
    const [version = '', expires = '', mac = ''] = token.split('.');
    for (const bad of [
      [version, String(NOW + 999_999), mac].join('.'),
      [version, expires, mac.slice(0, -2)].join('.'),
      [version, expires].join('.'),
      ['e2', expires, mac].join('.'),
      '',
      'e1..',
    ]) {
      expect(await checkEditToken(SECRET, ID, bad, NOW), bad).toBe('bad');
    }
  });

  it("never passes for a start token, nor a start token's signature for it", async () => {
    const start = await startToken(SECRET, 'heart8-b1', 'heart8-v1-0ee0214ab0b291e5', NOW);
    expect(await checkEditToken(SECRET, ID, start, NOW)).toBe('bad');
    const edit = await editToken(SECRET, ID, NOW);
    expect(await readStartToken(SECRET, edit)).toBeNull();
    // a start token whose signed text would read as an edit token's cannot be made: the
    // two are signed over different first lines
    const mac = start.split('.')[5] ?? '';
    expect(await checkEditToken(SECRET, ID, `e1.${String(NOW)}.${mac}`, NOW)).toBe('bad');
  });
});

describe('a solve id', () => {
  it('is 26 characters that sort by the time it was made', () => {
    const early = newId(NOW);
    const late = newId(NOW + 1);
    expect(early).toMatch(ID_PATTERN);
    expect(early.length).toBe(26);
    expect(early < late).toBe(true);
    expect(newId(NOW).slice(0, 10)).toBe(early.slice(0, 10));
    expect(newId(NOW)).not.toBe(early);
  });
});
