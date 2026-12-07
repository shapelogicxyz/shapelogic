// SPDX-License-Identifier: GPL-3.0-or-later
//
// Choose Search Type, Solve's question on a sliding board that fits a grid
// (src/renderer/solver/search-type.ts): its words with nested slides on a
// board with the relaxed puzzle, on one without, and without nested
// slides, and the options each choice sends.

import { describe, expect, it } from 'vitest';

import {
  offersRelaxed,
  searchTypeText,
  withSearchType,
} from '../../src/renderer/solver/search-type.ts';
import type { SearchTypeBoard } from '../../src/renderer/solver/search-type.ts';
import { DEFAULT_LIMITS, readOptions, solveOptions } from '../../src/renderer/solver/settings.ts';

const board = (o: Partial<SearchTypeBoard> = {}): SearchTypeBoard => ({
  grid: 9,
  stops: 12345,
  gridStops: 678,
  nested: true,
  relaxed: true,
  relaxedWhy: null,
  ...o,
});

describe('Choose Search Type', () => {
  it('explains the three types with nested slides on a board with the relaxed puzzle', () => {
    expect(offersRelaxed(board())).toBe(true);
    const t = searchTypeText(board());
    expect(t.startsWith('This board fits a 9-cell grid, so it can be searched three ways.')).toBe(
      true,
    );
    expect(t).toContain(
      'Full Search: every piece may stop anywhere it can slide to (12,345 places).',
    );
    expect(t).toContain('Optimized Paths: every piece stops only on the grid');
    expect(t).toContain('(678 places)');
    expect(t).toContain(
      'Relaxed: optimized paths where a small piece alone in a cell of the grid may be anywhere in it',
    );
    expect(t).toContain('the note says how many at most');
    expect(t).toContain('(Continue with Relaxed puzzle ticked), or at its disk stop.');
    // the storage is no type
    expect(t).toContain('keeps every move on disk while there is room');
    expect(t).toContain('Settings ▸ Solver');
    expect(t).toContain(
      'turn on Automatically use optimized paths in the Search Options: Relaxed puzzle there then says',
    );
    expect(t).not.toMatch(/Efficiency/);
  });

  it('explains two, and why Relaxed is missing', () => {
    const none = board({ relaxed: false, relaxedWhy: 'the tables fit no key' });
    expect(offersRelaxed(none)).toBe(false);
    const t = searchTypeText(none);
    expect(t.startsWith('This board fits a 9-cell grid, so it can be searched two ways.')).toBe(
      true,
    );
    expect(t).toContain(
      'Relaxed is not offered: this board has no relaxed puzzle (the tables fit no key).',
    );
    expect(t).not.toContain('Relaxed: optimized paths');
    const flat = searchTypeText(board({ nested: false }));
    expect(offersRelaxed(board({ nested: false }))).toBe(false);
    expect(flat).toContain('two ways');
    expect(flat).toContain('needs Allow Nested Slides.');
  });

  it('sends each choice’s options for that solve only', () => {
    const base = solveOptions(
      readOptions({ nestedSlides: true, relaxed: true }, undefined, 'sliding'),
      DEFAULT_LIMITS,
      'sliding',
    );
    expect(base.sliding).toMatchObject({ optimizedPaths: false, relaxed: true });
    const full = withSearchType(base, 'full');
    expect(full.sliding?.optimizedPaths).toBe(false);
    const optimized = withSearchType(base, 'optimized');
    expect(optimized.sliding).toMatchObject({ optimizedPaths: true, relaxed: false });
    const relaxed = withSearchType(
      { ...base, sliding: { ...base.sliding, relaxed: false } },
      'relaxed',
    );
    expect(relaxed.sliding).toMatchObject({ optimizedPaths: true, relaxed: true });
    // the type alone: no storage, no switch
    expect(relaxed.sliding?.windowFromSaved).toBeUndefined();
    expect(relaxed.sliding?.efficiency).toBeUndefined();
    // the options given are left as they were
    expect(base.sliding).toMatchObject({ optimizedPaths: false, relaxed: true });
    // nothing for a solve that is not sliding
    const brick = solveOptions(readOptions({}), DEFAULT_LIMITS);
    expect(withSearchType(brick, 'relaxed')).toBe(brick);
  });
});
