// SPDX-License-Identifier: GPL-3.0-or-later
//
// The names a solve may carry on a leaderboard (docs/CHALLENGE-PLAN.md,
// "Names"): cleaned (NFKC, trimmed, inner spaces collapsed) and refused
// when they are empty, too long, hold anything but letters, digits, spaces
// and . _ - ', look like an address or a link, or hit the short block list
// (checked on a folded form, so "B4dW0rd" and "b a d w o r d" are caught
// too). The page checks a name before it sends it and the API Worker
// again before it stores it, with this one function. Names are shown with
// textContent, never as HTML; moderation beyond this is by hand.
// Platform-free: the page, Node's tests and the API Worker import it.

/** The longest name, in characters. */
export const MAX_NAME = 24;

/** Why a name is refused. */
export type NameRefusal = 'empty' | 'long' | 'characters' | 'other';

/** What the page shows for each refusal. */
export const NAME_REFUSALS: Readonly<Record<NameRefusal, string>> = {
  empty: 'Type a name, or skip.',
  long: `A name is at most ${String(MAX_NAME)} characters.`,
  characters: "Use letters, digits, spaces and . _ - ' only.",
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

// a name's letters as they would be read: lower case, no accents, digits as the letters they mimic
function folded(name: string, one: string): string {
  return name
    .normalize('NFKD')
    .replace(/\p{M}/gu, '')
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

// a name's characters: letters (with their marks, at most two after a letter), digits, space and . _ - '
const ALLOWED = /^(?:\p{L}\p{M}{0,2}|\p{Nd}|[ ._'-])+$/u;

/**
 * A name as it is stored, or why it is refused: NFKC, trimmed, every run
 * of white space one space; then 1 to MAX_NAME characters of letters,
 * digits, spaces and . _ - ' with a letter or digit among them; no `@`,
 * `://` or `www.`; not on the block list. Anything that is no string is
 * refused as empty.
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
  if (!ALLOWED.test(name) || !/[\p{L}\p{Nd}]/u.test(name)) {
    return { refused: 'characters' };
  }
  if (blocked(name)) {
    return { refused: 'other' };
  }
  return { name };
}
