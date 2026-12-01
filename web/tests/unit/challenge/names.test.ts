// SPDX-License-Identifier: GPL-3.0-or-later
//
// The names a challenge solve may carry (src/challenge/names.ts): cleaned
// as they are stored (NFKC, trimmed, spaces collapsed), letters of any
// script allowed, and refused when empty, too long, of other characters,
// like a link, or on the block list, also when it is disguised (digits for
// letters, accents, spaces between the letters); words that only hold a
// blocked one (Scunthorpe, Matsushita) stay allowed.

import { describe, expect, it } from 'vitest';

import { cleanName, MAX_NAME, NAME_REFUSALS } from '../../../src/challenge/names.ts';
import type { NameRefusal } from '../../../src/challenge/names.ts';

const refusedAs = (raw: unknown): NameRefusal | null => {
  const r = cleanName(raw);
  return 'refused' in r ? r.refused : null;
};

describe('a name', () => {
  it.each([
    ['Ada', 'Ada'],
    ['  Ada   Lovelace  ', 'Ada Lovelace'],
    ['Ada\tLovelace\n', 'Ada Lovelace'],
    ["O'Brien", "O'Brien"],
    ['j.r._smith-2', 'j.r._smith-2'],
    ['R2D2', 'R2D2'],
    ['Zoë', 'Zoë'],
    // a decomposed accent is composed
    ['Zoë', 'Zoë'],
    // full-width letters and digits are made plain
    ['Ｓｌｉｄｅｒ１', 'Slider1'],
    ['安部 実', '安部 実'],
    ['Ελένη', 'Ελένη'],
    ['नमस्ते', 'नमस्ते'],
    ['Matsushita', 'Matsushita'],
    ['Scunthorpe United', 'Scunthorpe United'],
    ['Dick Smith', 'Dick Smith'],
    ['Classic', 'Classic'],
    ['x'.repeat(MAX_NAME), 'x'.repeat(MAX_NAME)],
    [`${'x'.repeat(MAX_NAME)} `, 'x'.repeat(MAX_NAME)],
    ['\u{20000}'.repeat(MAX_NAME), '\u{20000}'.repeat(MAX_NAME)],
  ])('%j is kept as %j', (raw, name) => {
    expect(cleanName(raw)).toEqual({ name });
  });

  it.each([
    ['', 'empty'],
    ['    ', 'empty'],
    [null, 'empty'],
    [42, 'empty'],
    [['Ada'], 'empty'],
    ['x'.repeat(MAX_NAME + 1), 'long'],
    ['x'.repeat(10_000), 'long'],
    // a letter beyond the 16-bit range is one character
    ['\u{20000}'.repeat(MAX_NAME + 1), 'long'],
    ['ada@example', 'other'],
    ['http://x', 'other'],
    ['www.example', 'other'],
    ['WWW.x', 'other'],
    ['<b>Ada</b>', 'characters'],
    ['Ada!', 'characters'],
    ['Ada & Bob', 'characters'],
    ['a/b', 'characters'],
    ['...', 'characters'],
    ['- _ -', 'characters'],
    ['Ada​Lovelace', 'characters'],
    ['‮Ada', 'characters'],
    ['😀', 'characters'],
    // a pile of marks on one letter
    ['Z̀́̂', 'characters'],
    ['́Ada', 'characters'],
  ])('%j is refused as %s', (raw, why) => {
    expect(refusedAs(raw)).toBe(why);
  });

  it.each([
    'fuck',
    'FUCKER',
    'Fück you',
    'f u c k',
    'f.u.c.k',
    'fu_ck',
    'b1tch',
    'Bitch',
    'sh1t',
    'shit head',
    'Bullsh1t',
    '4ss',
    'a s s',
    'nazi',
    'N4Z1',
    'Hitler fan',
    'admin',
    'Mod',
    'ShapeLogic',
    'Shape Logic team',
    'Ｆｕｃｋ',
  ])('%j is on the block list', (raw) => {
    expect(refusedAs(raw)).toBe('other');
  });

  it('says why in a sentence for each refusal', () => {
    for (const why of ['empty', 'long', 'characters', 'other'] as const) {
      expect(NAME_REFUSALS[why]).toMatch(/^[A-Z].*\.$/);
    }
    expect(NAME_REFUSALS.other).toBe('Choose another name.');
  });
});
