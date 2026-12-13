// SPDX-License-Identifier: GPL-3.0-or-later
//
// Manage solutions ▸ Remove swaps of 2 / 2 or 3 similar pieces
// (solver/swaps-text.ts): the question's title and text for both items,
// every kind of Details line, the cap on the Details, the progress box's
// words and the flash of a job that ended without groups; and what
// becomes of a job's groups once the user may have moved on (swapsOffer:
// asked, waiting, or dropped and said).

import { describe, expect, it } from 'vitest';

import type { SwapRemoved, SwapsFound } from '../../../src/engine/api.generated.ts';
import {
  NO_SWAPS,
  SWAPS_CHANGED,
  SWAPS_DETAIL_LINES,
  SWAPS_SORTED,
  swapLine,
  swapsDetails,
  swapsEndedFlash,
  swapsOffer,
  swapsProgressText,
  swapsQuestion,
} from '../../../src/renderer/solver/swaps-text.ts';

/** Pieces of the bevel fixture, by label. */
const P = {
  s1: { label: 'S1', name: '22 x 24' },
  s5: { label: 'S5', name: '24 x 25' },
  s6: { label: 'S6', name: '17 x 20' },
  s7: { label: 'S7', name: '22 x 25' },
  s8: { label: 'S8', name: '20 x 25' },
  s9: { label: 'S9', name: '' },
};

const link = (o: Partial<SwapRemoved> & Pick<SwapRemoved, 'solution' | 'like'>): SwapRemoved => ({
  mirrored: false,
  turned: false,
  pieces: [],
  ...o,
});

// the list shows each solution's number: here the id's own (sol3 is #3)
const num = (id: string): string => id.replace(/^sol/, '');

/** A list of `total` solutions in `groups` groups, the rest each linked to its group's first. */
function found(total: number, groups: number, removed: SwapRemoved[]): SwapsFound {
  return {
    solutionsVersion: 1,
    total,
    remove: total - groups,
    groups: Array.from({ length: groups }, (_, k) => [`sol${String(k + 1)}`]),
    removed,
  };
}

describe('the Details lines', () => {
  it('names two pieces swapped, with the numbers the list shows', () => {
    expect(swapLine(link({ solution: 'sol3', like: 'sol2', pieces: [P.s5, P.s8] }), num)).toBe(
      '#3: #2 with 24 x 25 and 20 x 25 swapped',
    );
  });

  it('says mirrored, then the pieces', () => {
    expect(
      swapLine(
        link({ solution: 'sol34', like: 'sol1', mirrored: true, pieces: [P.s6, P.s8] }),
        num,
      ),
    ).toBe('#34: #1 mirrored, with 17 x 20 and 20 x 25 swapped');
  });

  it('says turned, with one piece moved', () => {
    expect(
      swapLine(link({ solution: 'sol9', like: 'sol4', turned: true, pieces: [P.s7] }), num),
    ).toBe('#9: #4 turned, with 22 x 25 moved');
  });

  it('names three pieces rearranged', () => {
    expect(
      swapLine(link({ solution: 'sol5', like: 'sol1', pieces: [P.s1, P.s5, P.s7] }), num),
    ).toBe('#5: #1 with 22 x 24, 24 x 25 and 22 x 25 rearranged');
  });

  it('says a copy by a turn alone, turned or mirrored', () => {
    expect(swapLine(link({ solution: 'sol44', like: 'sol1', turned: true }), num)).toBe(
      '#44: #1 turned',
    );
    expect(swapLine(link({ solution: 'sol45', like: 'sol1', mirrored: true }), num)).toBe(
      '#45: #1 mirrored',
    );
  });

  it('names a piece without a name by its label', () => {
    expect(swapLine(link({ solution: 'sol7', like: 'sol6', pieces: [P.s9, P.s8] }), num)).toBe(
      '#7: #6 with S9 and 20 x 25 swapped',
    );
  });

  it('numbers the solutions by the list, not by their ids', () => {
    const shown = new Map([
      ['sol3', '12'],
      ['sol2', '7'],
    ]);
    expect(
      swapLine(
        link({ solution: 'sol3', like: 'sol2', pieces: [P.s5, P.s8] }),
        (id) => shown.get(id) ?? '?',
      ),
    ).toBe('#12: #7 with 24 x 25 and 20 x 25 swapped');
  });

  it('lists every removed solution, a line each', () => {
    const f = found(4, 2, [
      link({ solution: 'sol3', like: 'sol2', pieces: [P.s5, P.s8] }),
      link({ solution: 'sol4', like: 'sol1', mirrored: true, pieces: [P.s6, P.s8] }),
    ]);
    expect(swapsDetails(f, num)).toBe(
      '#3: #2 with 24 x 25 and 20 x 25 swapped\n#4: #1 mirrored, with 17 x 20 and 20 x 25 swapped',
    );
  });

  it('stops after SWAPS_DETAIL_LINES lines and says how many more', () => {
    const extra = 1234;
    const removed = Array.from({ length: SWAPS_DETAIL_LINES + extra }, (_, k) =>
      link({ solution: `sol${String(k + 2)}`, like: 'sol1', pieces: [P.s5, P.s8] }),
    );
    const lines = swapsDetails(found(removed.length + 1, 1, removed), num).split('\n');
    expect(lines).toHaveLength(SWAPS_DETAIL_LINES + 1);
    expect(lines[0]).toBe('#2: #1 with 24 x 25 and 20 x 25 swapped');
    expect(lines.at(-1)).toBe('… and 1,234 solutions more');
  });
});

describe('the question', () => {
  // the bevel fixture: 43 solutions in 11 groups by two pieces, 8 by three
  const removed = (k: number): SwapRemoved[] =>
    Array.from({ length: k }, (_, i) =>
      link({ solution: `sol${String(i + 2)}`, like: 'sol1', pieces: [P.s5, P.s8] }),
    );

  it('reads as the plan writes it for two pieces', () => {
    const q = swapsQuestion(found(43, 11, removed(32)), 2, num);
    expect(q?.title).toBe('Remove 32 solutions?');
    expect(q?.text).toBe(
      '43 solutions form 11 groups of solutions that differ only by a swap of 2 similar pieces. The first solution of each group in the list stays. Undo (Ctrl+Z) brings them back.',
    );
    expect(q?.details.split('\n')).toHaveLength(32);
  });

  it('says 2 or 3 for three pieces', () => {
    const q = swapsQuestion(found(43, 8, removed(35)), 3, num);
    expect(q?.title).toBe('Remove 35 solutions?');
    expect(q?.text).toBe(
      '43 solutions form 8 groups of solutions that differ only by a swap of 2 or 3 similar pieces. The first solution of each group in the list stays. Undo (Ctrl+Z) brings them back.',
    );
  });

  it('counts one solution and one group in the singular, and big counts with commas', () => {
    const one = swapsQuestion(found(2, 1, removed(1)), 2, num);
    expect(one?.title).toBe('Remove 1 solution?');
    expect(one?.text).toMatch(/^2 solutions form 1 group of solutions that /);
    const big = swapsQuestion(found(12345, 1001, removed(3)), 2, num);
    expect(big?.title).toBe('Remove 11,344 solutions?');
    expect(big?.text).toMatch(/^12,345 solutions form 1,001 groups /);
  });

  it('asks nothing when nothing would go (the flash instead)', () => {
    expect(swapsQuestion(found(5, 5, []), 2, num)).toBeNull();
    expect(NO_SWAPS).toBe('No swapped solutions');
  });
});

describe('the job', () => {
  it('says what is compared and how far', () => {
    expect(swapsProgressText(2, 0.4)).toEqual(['Finding swaps of 2 similar pieces', '40%']);
    expect(swapsProgressText(3, 1.2)).toEqual(['Finding swaps of 2 or 3 similar pieces', '100%']);
  });

  it('flashes a stop or a failure', () => {
    expect(swapsEndedFlash(true, null)).toBe('Finding swapped solutions canceled');
    expect(swapsEndedFlash(false, 'too long')).toBe(
      'Swapped solutions could not be found: too long',
    );
  });
});

describe("a job's groups, when they come", () => {
  // the Solver shows the problem's list as it was compared, nothing is open
  const still = {
    sameDocument: true,
    canceled: false,
    dialogOpen: false,
    shown: true,
    changed: false,
    sameSort: true,
  };

  it('are asked about where nothing changed and the list is shown', () => {
    expect(swapsOffer(still)).toBe('ask');
  });

  it('wait while a dialog is open or the Solver shows something else', () => {
    expect(swapsOffer({ ...still, dialogOpen: true })).toBe('wait');
    expect(swapsOffer({ ...still, shown: false })).toBe('wait');
    // (said only where the question would have come)
    expect(swapsOffer({ ...still, shown: false, changed: true })).toBe('wait');
    expect(swapsOffer({ ...still, dialogOpen: true, sameSort: false })).toBe('wait');
  });

  it('are dropped, and said, when Cancel was pressed as the job ended', () => {
    expect(swapsOffer({ ...still, canceled: true })).toBe('canceled');
    expect(swapsOffer({ ...still, canceled: true, dialogOpen: true, shown: false })).toBe(
      'canceled',
    );
  });

  it('are dropped, and said, when the document changed or the list was sorted again', () => {
    expect(swapsOffer({ ...still, changed: true })).toBe('changed');
    expect(swapsOffer({ ...still, sameSort: false })).toBe('sorted');
    expect(swapsOffer({ ...still, changed: true, sameSort: false })).toBe('changed');
    expect(SWAPS_CHANGED).toBe(
      'The puzzle changed since its solutions were compared: nothing removed',
    );
    expect(SWAPS_SORTED).toBe(
      'The list was sorted again since its solutions were compared: nothing removed',
    );
  });

  it('are dropped without a word when another document is open', () => {
    expect(swapsOffer({ ...still, sameDocument: false })).toBe('drop');
    expect(swapsOffer({ ...still, sameDocument: false, canceled: true, changed: true })).toBe(
      'drop',
    );
  });
});
