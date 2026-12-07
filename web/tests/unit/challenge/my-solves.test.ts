// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the challenge page keeps besides the game (src/challenge/
// my-solves.ts): the player's solves, one a game, pending with their
// record until answered; the caps; text that is no solve left out; a
// storage that refuses or throws; the last name; the start token kept for
// its game only.

import { describe, expect, it } from 'vitest';

import { challengeById } from '../../../src/challenge/challenges.ts';
import type { Challenge } from '../../../src/challenge/challenges.ts';
import {
  keepName,
  keepSolve,
  keepToken,
  keptSolve,
  keptSolves,
  keptToken,
  lastName,
  NAME_KEY,
  MAX_KEPT,
  MAX_PENDING,
  SOLVES_KEY,
  tokenKey,
  withMemory,
} from '../../../src/challenge/my-solves.ts';
import type { KeptSolve, KeyValue } from '../../../src/challenge/my-solves.ts';
import { SOLVE_FORMAT, SOLVE_VERSION } from '../../../src/challenge/solve-format.ts';

/** localStorage in a Map. */
function memory(): KeyValue & { map: Map<string, string> } {
  const map = new Map<string, string>();
  return {
    map,
    getItem: (k) => map.get(k) ?? null,
    setItem: (k, v) => {
      map.set(k, v);
    },
    removeItem: (k) => {
      map.delete(k);
    },
  };
}

/** A storage that throws at every access, as a browser that refuses it does. */
const refusing: KeyValue = {
  getItem: () => {
    throw new Error('denied');
  },
  setItem: () => {
    throw new Error('denied');
  },
  removeItem: () => {
    throw new Error('denied');
  },
};

function testChallenge(): Challenge {
  const c = challengeById('test-nested', true);
  if (c === undefined) {
    throw new Error('no test challenge');
  }
  return c;
}

function pending(game: number, c = testChallenge()): KeptSolve {
  return {
    challenge: c.id,
    puzzle: c.puzzle,
    game,
    moves: 3,
    durationMs: 900,
    solvedAt: game + 900,
    state: 'pending',
    record: {
      format: SOLVE_FORMAT,
      version: SOLVE_VERSION,
      challenge: c.id,
      puzzle: c.puzzle,
      app: '2.2.0+abc',
      log: [
        [1, 0, 6],
        [2, -1, 1],
        [0, -6, 0],
      ],
      t: [0, 400, 900],
      token: 'tok',
    },
  };
}

describe('kept solves', () => {
  it('keeps a pending solve with its record, then its answer in its place without it', () => {
    const store = memory();
    const c = testChallenge();
    keepSolve(store, pending(1000));
    expect(keptSolves(store)).toEqual([pending(1000)]);
    keepSolve(store, { ...pending(1000), state: 'recorded', id: 'A', rank: 1, total: 1 });
    const list = keptSolves(store);
    expect(list).toHaveLength(1);
    expect(list[0]).toMatchObject({ state: 'recorded', id: 'A', rank: 1 });
    expect(list[0]?.record).toBeUndefined();
    expect(store.map.get(SOLVES_KEY)).not.toContain('"record"');
    expect(keptSolve(store, c, 1000)?.id).toBe('A');
    expect(keptSolve(store, c, 2000)).toBeUndefined();
  });

  it('keeps one entry a game, of a challenge and its version', () => {
    const store = memory();
    const c = testChallenge();
    const other = { ...c, id: 'heart8-b1', puzzle: 'heart8-v2-8f161ff63706fab6' };
    keepSolve(store, pending(1000));
    keepSolve(store, pending(1000, other));
    keepSolve(store, pending(2000));
    expect(keptSolves(store).map((s) => `${s.challenge}@${String(s.game)}`)).toEqual([
      'test-nested@1000',
      'heart8-b1@1000',
      'test-nested@2000',
    ]);
  });

  it('drops the oldest pending solves past the cap, and the oldest of all past theirs', () => {
    const store = memory();
    keepSolve(store, { ...pending(1), state: 'recorded' });
    for (let g = 2; g <= MAX_PENDING + 3; g++) {
      keepSolve(store, pending(g));
    }
    const list = keptSolves(store);
    expect(list.filter((s) => s.state === 'pending')).toHaveLength(MAX_PENDING);
    expect(list[0]?.game).toBe(1);
    expect(list[1]?.game).toBe(4);
    for (let g = 100; g < 100 + MAX_KEPT; g++) {
      keepSolve(store, { ...pending(g), state: 'refused', reason: 'duplicate' });
    }
    const all = keptSolves(store);
    expect(all).toHaveLength(MAX_KEPT);
    expect(all[0]?.game).toBe(100);
  });

  it('leaves out what is no solve, and a pending one whose record is broken', () => {
    const store = memory();
    const broken = { ...pending(2), record: { ...pending(2).record, log: 'x' } };
    store.setItem(
      SOLVES_KEY,
      JSON.stringify([
        pending(1),
        { state: 'recorded' },
        broken,
        7,
        null,
        { ...pending(3), state: 'won' },
      ]),
    );
    expect(keptSolves(store).map((s) => s.game)).toEqual([1]);
    store.setItem(SOLVES_KEY, '{not json');
    expect(keptSolves(store)).toEqual([]);
    store.setItem(SOLVES_KEY, '{}');
    expect(keptSolves(store)).toEqual([]);
  });

  it('keeps nothing and throws nothing when storage refuses', () => {
    expect(() => {
      keepSolve(refusing, pending(1));
    }).not.toThrow();
    expect(keptSolves(refusing)).toEqual([]);
    expect(keptSolves(null)).toEqual([]);
    expect(lastName(refusing)).toBe('');
    expect(keptToken(refusing, testChallenge(), 1)).toBeUndefined();
    expect(() => {
      keepName(refusing, 'Ann');
      keepToken(refusing, testChallenge(), 1, 'tok');
    }).not.toThrow();
  });
});

describe('the last name and the start token', () => {
  it('offers the last name saved', () => {
    const store = memory();
    expect(lastName(store)).toBe('');
    keepName(store, 'Ann Lee');
    expect(lastName(store)).toBe('Ann Lee');
  });

  it("gives a start token only for its own game, one kept for each challenge's version", () => {
    const store = memory();
    const c = testChallenge();
    keepToken(store, c, 1000, 'tok');
    expect(keptToken(store, c, 1000)).toBe('tok');
    expect(keptToken(store, c, 1001)).toBeUndefined();
    keepToken(store, c, 2000, 'new');
    expect(keptToken(store, c, 1000)).toBeUndefined();
    expect(keptToken(store, c, 2000)).toBe('new');
    expect(tokenKey(c)).toBe(`sl-challenge-token:${c.id}:${c.puzzle}`);
    store.setItem(tokenKey(c), '[1]');
    expect(keptToken(store, c, 2000)).toBeUndefined();
  });
});

describe('a store that keeps in memory what storage refuses', () => {
  it("keeps the start token and the solve's answer where storage refuses them", () => {
    const c = testChallenge();
    for (const backing of [refusing, null]) {
      const store = withMemory(backing);
      keepToken(store, c, 1, 'tok');
      expect(keptToken(store, c, 1)).toBe('tok');
      keepSolve(store, pending(1));
      keepSolve(store, { ...pending(1), state: 'recorded', id: 'X', editToken: 'e', rank: 1 });
      expect(keptSolve(store, c, 1)).toMatchObject({ state: 'recorded', id: 'X', editToken: 'e' });
      keepName(store, 'Ann');
      expect(lastName(store)).toBe('Ann');
      store.removeItem(NAME_KEY);
      expect(lastName(store)).toBe('');
    }
  });

  it('writes through to storage that takes them, and reads what another tab wrote there', () => {
    const backing = memory();
    const store = withMemory(backing);
    keepName(store, 'Ann');
    expect(backing.map.get(NAME_KEY)).toBe('Ann');
    backing.setItem(NAME_KEY, 'Bo');
    expect(lastName(store)).toBe('Bo');
  });

  it('keeps a write storage refused once it is full, over what storage still holds', () => {
    const backing = memory();
    const store = withMemory(backing);
    keepName(store, 'Ann');
    const full: KeyValue = {
      ...backing,
      setItem: () => {
        throw new Error('QuotaExceededError');
      },
    };
    const later = withMemory(full);
    keepName(later, 'Bo');
    expect(lastName(later)).toBe('Bo');
    expect(backing.map.get(NAME_KEY)).toBe('Ann');
    expect(lastName(store)).toBe('Ann');
  });
});
