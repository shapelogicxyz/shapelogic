// SPDX-License-Identifier: GPL-3.0-or-later
//
// Choose Search Type, Solve's question on a sliding board that fits a grid
// (src/renderer/solver/search-type.ts): its words with nested slides and
// without, and the options each choice sends.

import { describe, expect, it } from 'vitest';

import { searchTypeText, withSearchType } from '../../src/renderer/solver/search-type.ts';
import { DEFAULT_LIMITS, readOptions, solveOptions } from '../../src/renderer/solver/settings.ts';

describe('Choose Search Type', () => {
  it('explains the three types with nested slides', () => {
    const t = searchTypeText(9, 12345, 678, true);
    expect(t.startsWith('This board fits a 9-cell grid, so it can be searched three ways.')).toBe(
      true,
    );
    expect(t).toContain(
      'Full Search: every piece may stop anywhere it can slide to (12,345 places).',
    );
    expect(t).toContain('Optimized Paths: every piece stops only on the grid');
    expect(t).toContain('(678 places)');
    expect(t).toContain('Efficiency Mode: optimized paths, made for long searches');
    expect(t).toContain('the note says how many at most');
    expect(t).toContain('Automatically use optimized paths');
    expect(t).not.toContain('needs Allow Nested Slides');
  });

  it('explains two, and why Efficiency mode is missing, without them', () => {
    const t = searchTypeText(2, 40, 12, false);
    expect(t.startsWith('This board fits a 2-cell grid, so it can be searched two ways.')).toBe(
      true,
    );
    expect(t).not.toContain('Efficiency Mode:');
    expect(t).toContain(
      'Efficiency mode, for long searches that would fill the disk, needs Allow Nested Slides.',
    );
  });

  it('sends each choice’s options for that solve only', () => {
    const base = solveOptions(
      readOptions({ nestedSlides: true, efficiency: true }, undefined, 'sliding'),
      DEFAULT_LIMITS,
      'sliding',
    );
    expect(base.sliding?.optimizedPaths).toBe(false);
    expect(base.sliding?.efficiency).toBe(true);
    const full = withSearchType(base, 'full');
    expect(full.sliding?.optimizedPaths).toBe(false);
    const optimized = withSearchType(base, 'optimized');
    expect(optimized.sliding).toMatchObject({ optimizedPaths: true, efficiency: false });
    const off = withSearchType(
      { ...base, sliding: { ...base.sliding, efficiency: false } },
      'efficiency',
    );
    expect(off.sliding).toMatchObject({ optimizedPaths: true, efficiency: true });
    expect(off.sliding?.windowFromSaved).toBeUndefined();
    // the options given are left as they were
    expect(base.sliding).toMatchObject({ optimizedPaths: false, efficiency: true });
    // nothing for a solve that is not sliding
    const brick = solveOptions(readOptions({}), DEFAULT_LIMITS);
    expect(withSearchType(brick, 'efficiency')).toBe(brick);
  });
});
