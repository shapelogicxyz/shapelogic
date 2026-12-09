// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words of the notice after an edit of shapes removed results
// (shell/dropped-text.ts): what each problem lost (solutions, a paused
// solve with its time and depth when known, both), the lines in the
// problems' order with a problem gone left out, the title by what went,
// the reason above the list for one problem and for several, the body
// with its checkbox (for this puzzle), escaped, and the words of the
// dialog that holds it beside the engine's notice.

import { describe, expect, it } from 'vitest';

import type { DroppedResults, ProblemSummary } from '../../../src/engine/api.generated.ts';
import {
  CHANGE_NOTICE_TAB,
  droppedHtml,
  droppedIntro,
  droppedLines,
  droppedTitle,
  droppedWhat,
  noticesTitle,
  problemName,
  QUIET_LABEL,
  QUIET_TIP,
} from '../../../src/renderer/shell/dropped-text.ts';

function dropped(over: Partial<DroppedResults> & { problem: string }): DroppedResults {
  return { solutions: 0, paused: false, ms: 0, depth: 0, ...over };
}

function problem(id: string, label: string, name: string): ProblemSummary {
  return { id, label, name } as ProblemSummary;
}

describe('dropped-text', () => {
  it('says what one problem lost', () => {
    expect(droppedWhat(dropped({ problem: 'p1', solutions: 1 }))).toBe('1 solution');
    expect(droppedWhat(dropped({ problem: 'p1', solutions: 12_345 }))).toBe('12,345 solutions');
    expect(droppedWhat(dropped({ problem: 'p1', paused: true }))).toBe('a paused solve');
    expect(droppedWhat(dropped({ problem: 'p1', paused: true, ms: 252_000 }))).toBe(
      'a paused solve (4 min 12 s)',
    );
    expect(droppedWhat(dropped({ problem: 'p1', paused: true, ms: 7_800_000, depth: 54 }))).toBe(
      'a paused solve (2 h 10 min, 54 moves deep)',
    );
    expect(droppedWhat(dropped({ problem: 'p1', paused: true, depth: 1 }))).toBe(
      'a paused solve (1 move deep)',
    );
    expect(droppedWhat(dropped({ problem: 'p1', solutions: 3, paused: true, ms: 12_000 }))).toBe(
      '3 solutions and a paused solve (12 s)',
    );
  });

  it('names a problem by its label and its name', () => {
    expect(problemName({ label: 'P1', name: '' })).toBe('P1');
    expect(problemName({ label: 'P2', name: 'Board 1' })).toBe('P2 “Board 1”');
  });

  it('lists the problems in their order, leaving out one that is gone', () => {
    const problems = [problem('p1', 'P1', 'Box'), problem('p2', 'P2', ''), problem('p3', 'P3', '')];
    const lines = droppedLines(
      [
        dropped({ problem: 'p3', paused: true }),
        dropped({ problem: 'p9', solutions: 4 }),
        dropped({ problem: 'p1', solutions: 2 }),
      ],
      problems,
    );
    expect(lines).toEqual(['P1 “Box”: 2 solutions', 'P3: a paused solve']);
    // a row that lost nothing says nothing
    expect(droppedLines([dropped({ problem: 'p2' })], problems)).toEqual([]);
  });

  it('titles the notice by what went', () => {
    expect(droppedTitle([dropped({ problem: 'p1', solutions: 1 })])).toBe('Solutions removed');
    expect(
      droppedTitle([
        dropped({ problem: 'p1', paused: true }),
        dropped({ problem: 'p2', solutions: 1 }),
      ]),
    ).toBe('Solutions removed');
    expect(droppedTitle([dropped({ problem: 'p1', paused: true })])).toBe('Paused solve removed');
    expect(
      droppedTitle([
        dropped({ problem: 'p1', paused: true }),
        dropped({ problem: 'p2', paused: true }),
      ]),
    ).toBe('Paused solves removed');
  });

  it('says why, for one problem and for several', () => {
    expect(droppedIntro(1)).toContain('A shape this problem uses was changed');
    expect(droppedIntro(2)).toContain('A shape these problems use was changed');
  });

  it('writes the body escaped, with the checkbox unticked', () => {
    const html = droppedHtml(['P1 “<b>”: 2 solutions']);
    expect(html).toContain('<li>P1 “&lt;b&gt;”: 2 solutions</li>');
    expect(html).toContain('<input type="checkbox" data-quiet>');
    expect(html).not.toContain('checked');
    expect(html).toContain('Don’t notify me again for this puzzle');
    expect(QUIET_LABEL).toBe('Don’t notify me again for this puzzle');
    expect(QUIET_TIP).toContain('until another puzzle is opened or made in this window');
    expect(html).toContain('Undo puts the edit back');
  });

  it('words the dialog of the notice beside the engine’s', () => {
    expect(noticesTitle(2)).toBe('2 notices about this edit');
    expect(CHANGE_NOTICE_TAB).toBe('Starts and goals');
  });
});
