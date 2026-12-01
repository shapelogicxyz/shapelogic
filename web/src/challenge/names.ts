// SPDX-License-Identifier: GPL-3.0-or-later
//
// The names a solve may carry on a leaderboard (docs/CHALLENGE-PLAN.md,
// "Names"): cleaned (NFKC, trimmed, inner spaces collapsed) and refused
// when they are empty, too long, hold anything but letters, digits, spaces
// and . _ - ', hold a character drawn blank (the Hangul fillers, the
// default-ignorable code points), mix Latin letters with Cyrillic or Greek
// ones (the look-alikes of a homograph: "аdmin" with a Cyrillic а), look
// like an address or a link, or hit the short block list (checked on a
// folded form, so "B4dW0rd", "b a d w o r d" and look-alikes of one script,
// "ᴀᴅᴍɪɴ" or "ЅЕХ", are caught too: the Checkpoint's finding 4). The page checks a name before it sends it and the API Worker
// again before it stores it, with this one function. Names are shown with
// textContent, never as HTML; moderation beyond this is by hand.
// Platform-free: the page, Node's tests and the API Worker import it.

/** The longest name, in characters. */
export const MAX_NAME = 24;

/** Why a name is refused. */
export type NameRefusal = 'empty' | 'long' | 'characters' | 'mixed' | 'other';

/** What the page shows for each refusal. */
export const NAME_REFUSALS: Readonly<Record<NameRefusal, string>> = {
  empty: 'Type a name, or skip.',
  long: `A name is at most ${String(MAX_NAME)} characters.`,
  characters: "Use letters, digits, spaces and . _ - ' only.",
  mixed: 'Use Latin, Cyrillic or Greek letters, not a mix of them.',
  other: 'Choose another name.',
};

// refused anywhere in the folded name: long enough that no ordinary word or name holds them
const BLOCKED_ANYWHERE = [
  'fuck',
  'bullshit',
  'shithead',
  'nigger',
  'nigga',
  'faggot',
  'retard',
  'whore',
  'bitch',
  'wanker',
  'hitler',
  'porn',
  'penis',
  'vagina',
  'shapelogic',
];

// refused as a whole word, or as the whole folded name: short, or held by ordinary words and
// names (Matsushita, Scunthorpe); Dick is left out, a name
const BLOCKED_WORDS = new Set([
  'shit',
  'shitty',
  'cunt',
  'cunts',
  'ass',
  'asshole',
  'cock',
  'fag',
  'rape',
  'rapist',
  'nazi',
  'kike',
  'spic',
  'chink',
  'slut',
  'tits',
  'cum',
  'sex',
  'admin',
  'administrator',
  'moderator',
  'mod',
]);

// what digits stand in for; the 1 is read both ways
const SWAPS: Readonly<Record<string, string>> = {
  '0': 'o',
  '3': 'e',
  '4': 'a',
  '5': 's',
  '7': 't',
  '8': 'b',
  '9': 'g',
};

// letters read as the Latin letter they look like, by case (Greek Η is H, η is n): Latin small
// capitals and letters NFKD leaves alone, and the common Cyrillic and Greek look-alikes
const LOOKALIKES: readonly (readonly [string, string])[] = [
  ['ıɩ', 'i'],
  ['ȷ', 'j'],
  ['ł', 'l'],
  ['Ł', 'L'],
  ['ø', 'o'],
  ['Ø', 'O'],
  ['đ', 'd'],
  ['Đ', 'D'],
  ['ħ', 'h'],
  ['ŧ', 't'],
  ['ɑ', 'a'],
  ['ɡ', 'g'],
  ['ᴀ', 'a'],
  ['ʙ', 'b'],
  ['ᴄ', 'c'],
  ['ᴅ', 'd'],
  ['ᴇ', 'e'],
  ['ꜰ', 'f'],
  ['ɢ', 'g'],
  ['ʜ', 'h'],
  ['ɪ', 'i'],
  ['ᴊ', 'j'],
  ['ᴋ', 'k'],
  ['ʟ', 'l'],
  ['ᴍ', 'm'],
  ['ɴ', 'n'],
  ['ᴏ', 'o'],
  ['ᴘ', 'p'],
  ['ʀ', 'r'],
  ['ꜱ', 's'],
  ['ᴛ', 't'],
  ['ᴜ', 'u'],
  ['ᴠ', 'v'],
  ['ᴡ', 'w'],
  ['ʏ', 'y'],
  ['ᴢ', 'z'],
  // modifier letters that pass for an apostrophe: read as one, so they part words as it does
  ['ʹʻʼʽʾʿˈˊˋ', "'"],
  // Cyrillic
  ['А', 'A'],
  ['В', 'B'],
  ['Е', 'E'],
  ['Ѕ', 'S'],
  ['ІӀ', 'I'],
  ['Ј', 'J'],
  ['К', 'K'],
  ['М', 'M'],
  ['Н', 'H'],
  ['О', 'O'],
  ['Р', 'P'],
  ['С', 'C'],
  ['Т', 'T'],
  ['Х', 'X'],
  ['УҮ', 'Y'],
  ['Ԛ', 'Q'],
  ['Ԝ', 'W'],
  ['а', 'a'],
  ['ԁ', 'd'],
  ['е', 'e'],
  ['г', 'r'],
  ['һн', 'h'],
  ['іӏ', 'i'],
  ['ј', 'j'],
  ['к', 'k'],
  ['м', 'm'],
  ['п', 'n'],
  ['о', 'o'],
  ['р', 'p'],
  ['ԛ', 'q'],
  ['с', 'c'],
  ['ѕ', 's'],
  ['т', 't'],
  ['уү', 'y'],
  ['ԝш', 'w'],
  ['х', 'x'],
  ['ь', 'b'],
  // Greek
  ['Α', 'A'],
  ['Β', 'B'],
  ['Ϲ', 'C'],
  ['Ε', 'E'],
  ['Ζ', 'Z'],
  ['Η', 'H'],
  ['Ι', 'I'],
  ['Ϳ', 'J'],
  ['Κ', 'K'],
  ['Μ', 'M'],
  ['Ν', 'N'],
  ['Ο', 'O'],
  ['Ρ', 'P'],
  ['Τ', 'T'],
  ['Υ', 'Y'],
  ['Χ', 'X'],
  ['α', 'a'],
  ['β', 'b'],
  ['ϲ', 'c'],
  ['ε', 'e'],
  ['γ', 'y'],
  ['η', 'n'],
  ['ι', 'i'],
  ['κ', 'k'],
  ['ο', 'o'],
  ['ρ', 'p'],
  ['ς', 's'],
  ['τ', 't'],
  ['υμ', 'u'],
  ['ν', 'v'],
  ['ω', 'w'],
  ['χ', 'x'],
];

const LATIN_OF: ReadonlyMap<string, string> = new Map(
  LOOKALIKES.flatMap(([from, to]) => Array.from(from, (c): [string, string] => [c, to])),
);

// a name's letters as they would be read: no accents, look-alikes as Latin letters, lower case,
// digits as the letters they mimic
function folded(name: string, one: string): string {
  return Array.from(name.normalize('NFKD').replace(/\p{M}/gu, ''), (c) => LATIN_OF.get(c) ?? c)
    .join('')
    .toLowerCase()
    .replace(/[0-9]/g, (d) => (d === '1' ? one : (SWAPS[d] ?? d)));
}

// whether a cleaned name hits the block list, or looks like an address or a link
function blocked(name: string): boolean {
  if (/www\./i.test(name)) {
    return true;
  }
  for (const one of ['i', 'l']) {
    const f = folded(name, one);
    const words = f.split(/[^\p{L}\p{N}]+/u).filter((w) => w !== '');
    const joined = words.join('');
    if (BLOCKED_ANYWHERE.some((b) => joined.includes(b))) {
      return true;
    }
    if (BLOCKED_WORDS.has(joined) || words.some((w) => BLOCKED_WORDS.has(w))) {
      return true;
    }
  }
  return false;
}

// a name's characters: letters (with their marks, at most two after a letter, none enclosing),
// digits, space and . _ - '
const ALLOWED = /^(?:\p{L}[\p{Mn}\p{Mc}]{0,2}|\p{Nd}|[ ._'-])+$/u;

// characters drawn blank: the default-ignorable code points (among them the Hangul fillers,
// letters by their category, which NFKC makes U+1160; named too, so a Unicode version that drops
// one from the property still refuses it), so no name is invisible or looks like another
const BLANK = /[\p{Default_Ignorable_Code_Point}\u115F\u1160\u3164\uFFA0]/u;

// the scripts whose letters pass for one another's
const LOOKALIKE_SCRIPTS = [/\p{Script=Latin}/u, /\p{Script=Cyrillic}/u, /\p{Script=Greek}/u];

/**
 * A name as it is stored, or why it is refused: NFKC, trimmed, every run
 * of white space one space; then 1 to MAX_NAME characters of letters,
 * digits, spaces and . _ - ' with a letter or digit among them and none
 * drawn blank; Latin letters not mixed with Cyrillic or Greek ones; no
 * `@`, `://` or `www.`; not on the block list, read with look-alikes as
 * Latin letters. Anything that is no string is refused as empty.
 */
export function cleanName(raw: unknown): { name: string } | { refused: NameRefusal } {
  if (typeof raw !== 'string') {
    return { refused: 'empty' };
  }
  // far past the limit before cleaning: refused at once, so a huge text costs nothing
  if (raw.length > MAX_NAME * 8) {
    return { refused: 'long' };
  }
  const name = raw.normalize('NFKC').trim().replace(/\s+/gu, ' ');
  if (name === '') {
    return { refused: 'empty' };
  }
  // characters are code points: a letter beyond 16 bits is one
  if (Array.from(name).length > MAX_NAME) {
    return { refused: 'long' };
  }
  if (name.includes('@') || name.includes('://')) {
    return { refused: 'other' };
  }
  if (!ALLOWED.test(name) || BLANK.test(name) || !/[\p{L}\p{Nd}]/u.test(name)) {
    return { refused: 'characters' };
  }
  if (LOOKALIKE_SCRIPTS.filter((script) => script.test(name)).length > 1) {
    return { refused: 'mixed' };
  }
  if (blocked(name)) {
    return { refused: 'other' };
  }
  return { name };
}
