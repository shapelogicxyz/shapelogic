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

  // the review's examples (the Checkpoint, finding 4): letters drawn blank, alone or after a name
  it.each([
    ['ㅤ', 'U+3164 alone'],
    ['ﾠ', 'U+FFA0 alone'],
    ['ᅠ', 'U+1160 alone'],
    ['ᅟ', 'U+115F alone'],
    ['adminㅤ', 'admin and U+3164'],
    ['Adaᅠ', 'a name and U+1160'],
    ['modᅠ', 'mod and U+1160'],
    ['a͏b', 'the combining grapheme joiner'],
    ['a឵', 'a Khmer vowel drawn blank'],
    ['a️b', 'a variation selector'],
    ['a⃣', 'an enclosing mark'],
  ])('%j is refused as characters (%s)', (raw) => {
    expect(refusedAs(raw)).toBe('characters');
  });

  // look-alikes of Latin letters: names mixing Latin with Cyrillic or Greek are refused, and
  // look-alikes are read as the Latin letters before the block list
  it.each([
    ['аdmin', 'Cyrillic а'],
    ['fuсk', 'Cyrillic с'],
    ['ShаpeLogic', 'Cyrillic а'],
    ['Ada Лена', 'a Latin and a Cyrillic word'],
    ['Nίkos', 'Greek ί'],
    ['Ηitler', 'Greek Η'],
  ])('%j is refused as mixed (%s)', (raw) => {
    expect(refusedAs(raw)).toBe('mixed');
  });

  it.each([
    ['admın', 'dotless i'],
    ['ᴀᴅᴍɪɴ', 'small capitals'],
    ['ᴍᴏᴅ', 'small capitals'],
    ['ꜱʜɪᴛ', 'small capitals'],
    ['adminʼ', 'a modifier letter for the apostrophe'],
    ['аԁміп', 'all Cyrillic'],
    ['ѕех', 'all Cyrillic'],
    ['ЅЕХ', 'all Cyrillic, upper case'],
    ['АЅЅ', 'all Cyrillic, upper case'],
    ['ΝΑΖΙ', 'all Greek'],
    ['ΚΙΚΕ', 'all Greek'],
  ])('%j is on the block list (%s)', (raw) => {
    expect(refusedAs(raw)).toBe('other');
  });

  it.each([
    'Иван Петров',
    'Наташа',
    'Сергей 2',
    'Γιώργος',
    'Ελένη Παπαδοπούλου',
    'Αλέξανδρος',
    'محمد',
    'נועה כהן',
    'א 3',
    'さくら',
    'スライダー',
    '김민준',
    'Łukasz',
    'Søren',
    'José Martínez',
    'François',
    'Ærøskøbing',
    'Nguyễn Văn An',
    'İlker',
    'Kılıç',
    'Ольга-Мария',
  ])('%j in a single script is kept', (raw) => {
    expect(cleanName(raw)).toEqual({ name: raw.normalize('NFKC') });
  });

  it('says why in a sentence for each refusal', () => {
    for (const why of ['empty', 'long', 'characters', 'mixed', 'other'] as const) {
      expect(NAME_REFUSALS[why]).toMatch(/^[A-Z].*\.$/);
    }
    expect(NAME_REFUSALS.other).toBe('Choose another name.');
  });
});
