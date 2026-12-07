// SPDX-License-Identifier: GPL-3.0-or-later
//
// The notice when a sliding search has run a long time
// (solver/long-search.ts): when Time used crosses 5 and 25 hours as this
// page sees it (never at the first sight), which ways of searching are
// offered for the search under way (none: no notice), Skip for Now the
// default, and the options each choice sends.

import { describe, expect, it } from 'vitest';

import type { SolveOptions } from '../../../src/engine/api.generated.ts';
import {
  LongSearchClock,
  longSearchButtons,
  longSearchText,
  longSwitchOptions,
  pieceWithoutGoal,
  startOverOptions,
  stillPast,
} from '../../../src/renderer/solver/long-search.ts';
import type { LongSearchRun } from '../../../src/renderer/solver/long-search.ts';

const H = 3_600_000;

/** A sliding run's options with nested slides, the rest as given. */
const opts = (sliding: NonNullable<SolveOptions['sliding']>): SolveOptions => ({
  disassemble: true,
  sliding: { nestedSlides: true, ...sliding },
});

const run = (sliding: NonNullable<SolveOptions['sliding']>, o: Partial<LongSearchRun> = {}) => ({
  options: opts(sliding),
  grid: 4,
  boardRelaxed: true,
  ...o,
});

const keys = (r: LongSearchRun): string[] => longSearchButtons(r).map((b) => b.key);

describe('the long search clock', () => {
  it('tells each mark once, when the run crosses it', () => {
    const c = new LongSearchClock();
    expect(c.seen('P1', 0)).toBeNull();
    expect(c.seen('P1', 4.9 * H)).toBeNull();
    expect(c.seen('P1', 5 * H)).toBe(5);
    expect(c.seen('P1', 5.1 * H)).toBeNull();
    expect(c.seen('P1', 24.99 * H)).toBeNull();
    expect(c.seen('P1', 25.01 * H)).toBe(25);
    expect(c.seen('P1', 30 * H)).toBeNull();
  });

  it('tells nothing at the first sight, so a solve opened past 5 hours is told only 25', () => {
    const c = new LongSearchClock();
    expect(c.seen('P1', 6 * H)).toBeNull();
    expect(c.seen('P1', 7 * H)).toBeNull();
    expect(c.seen('P1', 25 * H)).toBe(25);
  });

  it('keeps problems apart, tells the higher mark where two are crossed, and forgets on clear', () => {
    const c = new LongSearchClock();
    c.seen('P1', 4 * H);
    c.seen('P2', 4 * H);
    expect(c.seen('P1', 26 * H)).toBe(25);
    // a new solve of the problem begins again at 0, and crosses 5 again
    expect(c.seen('P1', 0)).toBeNull();
    expect(c.seen('P1', 5 * H)).toBe(5);
    expect(c.seen('P2', 4.5 * H)).toBeNull();
    c.clear();
    expect(c.seen('P2', 6 * H)).toBeNull();
  });

  it('keeps a notice due only while Time used is past its mark (not once a new solve began)', () => {
    expect(stillPast(5 * H, 5)).toBe(true);
    expect(stillPast(6 * H, 5)).toBe(true);
    expect(stillPast(10_000, 5)).toBe(false);
  });
});

describe('the long search notice', () => {
  it('says how long it has run', () => {
    expect(longSearchText(5)).toMatch(/^This search has been running for 5 hours/);
  });

  it('offers Optimized Paths keeping every level the relaxed puzzle and less disk', () => {
    const r = run({ optimizedPaths: true });
    expect(keys(r)).toEqual(['relaxed', 'lessDisk', 'skip']);
    const b = longSearchButtons(r);
    expect(b.map((x) => x.label)).toEqual(['Continue as Relaxed', 'Use Less Disk', 'Skip for Now']);
    // Skip for Now the default: the notice comes unasked
    expect(b.filter((x) => x.default === true).map((x) => x.key)).toEqual(['skip']);
    for (const x of b) {
      expect(x.description.length, x.key).toBeGreaterThan(20);
    }
    // without the relaxed puzzle on the board, less disk alone
    expect(keys({ ...r, boardRelaxed: false })).toEqual(['lessDisk', 'skip']);
  });

  it('offers a relaxed search keeping every level less disk alone', () => {
    expect(keys(run({ optimizedPaths: true, relaxed: true }))).toEqual(['lessDisk', 'skip']);
  });

  it('offers a full search on a grid Start Over and less disk', () => {
    const r = run({ optimizedPaths: false });
    expect(keys(r)).toEqual(['lessDisk', 'startOver', 'skip']);
    expect(longSearchButtons(r).find((b) => b.key === 'startOver')).toMatchObject({
      label: 'Start Over with Optimized Paths',
    });
    expect(longSearchButtons(r).find((b) => b.key === 'startOver')?.details).toContain(
      'this board fits a 4-cell grid',
    );
    // from the start alone (partly nested pieces): Start Over only
    expect(keys(run({ optimizedPaths: false, partialNested: true }))).toEqual([
      'startOver',
      'skip',
    ]);
    // a piece without a goal (from the start alone): Start Over only, and
    // no switch for optimized paths either
    expect(keys({ ...r, noGoal: true })).toEqual(['startOver', 'skip']);
    expect(longSearchButtons(run({ optimizedPaths: true }, { noGoal: true }))).toEqual([]);
    // without nested slides: no window, Start Over only
    expect(
      keys({
        ...r,
        options: { disassemble: true, sliding: { nestedSlides: false } },
      }),
    ).toEqual(['startOver', 'skip']);
    // no grid: less disk alone
    expect(keys({ ...r, grid: 0 })).toEqual(['lessDisk', 'skip']);
  });

  it('shows nothing where nothing applies', () => {
    // a search keeping only its newest moves (the later relaxed switch is
    // not offered: the board's empty cells are not known while it runs)
    expect(longSearchButtons(run({ optimizedPaths: true, newestOnly: true }))).toEqual([]);
    expect(
      longSearchButtons(run({ optimizedPaths: true, relaxed: true, newestOnly: true })),
    ).toEqual([]);
    // a full search without a grid, keeping only its newest moves
    expect(longSearchButtons(run({ newestOnly: true }, { grid: 0 }))).toEqual([]);
    // no sliding options at all
    expect(longSearchButtons({ options: {}, grid: 4, boardRelaxed: true })).toEqual([]);
  });

  it('sends the options of Free Disk and Continue for a switch', () => {
    const r = run({ optimizedPaths: true });
    expect(longSwitchOptions(r, 'relaxed')?.sliding).toMatchObject({
      optimizedPaths: true,
      relaxed: true,
      newestOnly: true,
      windowFromSaved: true,
      freeDisk: true,
    });
    const less = longSwitchOptions(r, 'lessDisk')?.sliding;
    expect(less).toMatchObject({ newestOnly: true, windowFromSaved: true, freeDisk: true });
    expect(less?.relaxed).toBeUndefined();
    expect(longSwitchOptions(r, 'startOver')).toBeNull();
    expect(longSwitchOptions(r, 'skip')).toBeNull();
  });

  it('starts over as Optimized Paths, as a new Solve keeps it', () => {
    const plain = startOverOptions(opts({ optimizedPaths: false, relaxed: true }));
    expect(plain.sliding).toMatchObject({
      optimizedPaths: true,
      relaxed: false,
      newestOnly: false,
    });
    // kept only its newest moves from the first move: so again
    expect(startOverOptions(opts({ newestOnly: true })).sliding?.newestOnly).toBe(true);
    // made by a switch: every level again
    const switched = startOverOptions(
      opts({ newestOnly: true, windowFromSaved: true, freeDisk: true }),
    ).sliding;
    expect(switched).toMatchObject({ newestOnly: false, optimizedPaths: true });
    expect(switched?.windowFromSaved).toBeUndefined();
    expect(switched?.freeDisk).toBeUndefined();
  });
});

describe('a piece without a goal', () => {
  it('is one with more copies at starts than at goals', () => {
    const at = (piece: string, goal: boolean) => ({ piece, goal });
    expect(
      pieceWithoutGoal([at('S1', false), at('S1', true), at('S2', false), at('S2', true)]),
    ).toBe(false);
    expect(pieceWithoutGoal([at('S1', false), at('S1', true), at('S2', false)])).toBe(true);
    expect(pieceWithoutGoal([at('S1', false), at('S1', false), at('S1', true)])).toBe(true);
    expect(pieceWithoutGoal([])).toBe(false);
  });
});
