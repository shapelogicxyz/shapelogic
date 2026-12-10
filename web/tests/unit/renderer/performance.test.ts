// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Solver's Performance Analysis (renderer/solver/performance.ts): the
// times as a person says them, and the panel from the engine's forecast.

import { describe, expect, it } from 'vitest';

import type { SlideForecast } from '../../../src/engine/api.generated.ts';
import {
  counterText,
  durationText,
  halfTag,
  halfText,
  liveCells,
  PENDING_ROW,
  SWITCH_ROW,
  performanceHtml,
  PHASE_NOTE,
  phaseTag,
  phaseText,
  PICKING_UP_NOTE,
  pickingUpText,
  rewriteText,
} from '../../../src/renderer/solver/performance.ts';

const forecast = (f: Partial<SlideForecast>): SlideForecast => ({
  depth: 36,
  levelMs: Array.from({ length: 36 }, () => 190_000),
  runningMs: 0,
  growth: 1.32,
  estimates: [
    { depth: 40, levelMs: 577_000, fromNowMs: 1_500_000 },
    { depth: 100, levelMs: 31_557_600_000_000, fromNowMs: 31_557_600_000_000 },
  ],
  ...f,
});

describe('the Performance Analysis', () => {
  it('says a time in its largest units', () => {
    expect(durationText(400)).toBe('under a second');
    expect(durationText(12_400)).toBe('12 s');
    expect(durationText(59_700)).toBe('1 min');
    expect(durationText(252_000)).toBe('4 min 12 s');
    expect(durationText(3 * 3_600_000 + 20 * 60_000)).toBe('3 h 20 min');
    expect(durationText(2 * 3_600_000)).toBe('2 h');
    expect(durationText(5 * 86_400_000 + 2 * 3_600_000)).toBe('5 days 2 h');
    expect(durationText(86_400_000)).toBe('1 day');
    expect(durationText(200 * 86_400_000)).toBe('200 days');
    expect(durationText(3.4 * 365.25 * 86_400_000)).toBe('3.4 years');
    expect(durationText(250 * 365.25 * 86_400_000)).toBe('250 years');
    expect(durationText(31_557_600_000_000)).toBe('over 1,000 years');
  });

  it('counts whole seconds, and below zero with a minus', () => {
    expect(counterText(0)).toBe('0 s');
    expect(counterText(400)).toBe('0 s');
    expect(counterText(-400)).toBe('0 s');
    expect(counterText(1_600)).toBe('2 s');
    expect(counterText(252_000)).toBe('4 min 12 s');
    expect(counterText(-75_000)).toBe('−1 min 15 s');
  });

  it('shows the move searched, the move under way and every fifth move to come', () => {
    const html = performanceHtml(forecast({ runningMs: 252_000 }), false);
    expect(html.startsWith('<b>Performance Analysis</b>')).toBe(true);
    expect(html).toContain(
      '<b>Performance Analysis</b>Each move takes about 1.32× as long as the one before.<table',
    );
    expect(html).not.toContain('Searched');
    expect(html).not.toContain('has run');
    // the last move: its time, complete
    expect(html).toContain(
      '<tbody><tr class="slv-perf-done" data-depth="36"><td>36</td><td>3 min 10 s</td><td>Complete</td></tr>',
    );
    // the move under way: run so far, and the last move's time × the growth less that
    // (190 s × 1.32 = 250.8 s, 252 s run)
    expect(html).toContain(
      '<tr class="slv-perf-now over" data-depth="37"><td>37</td><td>4 min 12 s</td><td>−1 s</td></tr>',
    );
    expect(html).toContain(
      '<tr data-depth="40"><td>40</td><td>9 min 37 s</td><td>25 min</td></tr>',
    );
    expect(html).toContain('<td>over 1,000 years</td>');
    expect(html).toContain('>Remaining</th>');
    // paused: the time counts from when it is continued
    expect(performanceHtml(forecast({}), true)).toContain('>Once continued</th>');
  });

  it('counts the move under way on from when the forecast came', () => {
    const f = forecast({ runningMs: 10_000 });
    // 250.8 s due: 240.8 s left, 60 s on 180.8 s
    expect(liveCells(f, 0)).toEqual(['10 s', '4 min 1 s']);
    expect(liveCells(f, 60_000)).toEqual(['1 min 10 s', '3 min 1 s']);
    expect(liveCells(f, 300_000)).toEqual(['5 min 10 s', '−59 s']);
    const html = performanceHtml(f, false, 60_000);
    expect(html).toContain(
      '<tr class="slv-perf-now" data-depth="37"><td>37</td><td>1 min 10 s</td><td>3 min 1 s</td></tr>',
    );
  });

  it('says the saved search is being taken up, and for how long, instead of a move that does not run yet', () => {
    // after a Continue: the run reads its saved search back in, no move's
    // clock runs; 47 s into it, by the engine's count
    const html = performanceHtml(forecast({ runningMs: 0 }), false, 0, 47_200);
    expect(html).toContain(
      '<tr class="slv-perf-now picking" data-depth="37"><td>37</td><td colspan="2">Picking up the saved search… 47 s</td></tr>',
    );
    // the move searched and the moves to come stay
    expect(html).toContain('<tr class="slv-perf-done" data-depth="36">');
    expect(html).toContain('<tr data-depth="40">');
    // counted in seconds, however long it takes
    expect(pickingUpText(0)).toBe('Picking up the saved search… 0 s');
    expect(pickingUpText(806_200)).toBe('Picking up the saved search… 13 min 26 s');
    expect(PICKING_UP_NOTE).toBe(
      'This usually takes only a few seconds. In the later moves of a big solve it can occasionally take 2 to 10 minutes or more.',
    );
    // before there are estimates: said in the text
    const early = performanceHtml(
      forecast({ depth: 3, levelMs: [0, 1, 4], growth: null, estimates: [] }),
      false,
      0,
      3_000,
    );
    expect(early).toContain(
      'Searched 3 moves deep; move 3 took under a second. Picking up the saved search… 3 s',
    );
    expect(early).not.toContain('<table');
  });

  it('says which level a switch to newest moves only writes again, and how the search is stored', () => {
    // the switch to newest moves only from a search that kept every level: its
    // newest levels written again before any move (slideRewrite)
    const rewrite = { end: 'goal' as const, level: 102, written: 2, levels: 10 };
    expect(rewriteText(rewrite)).toBe(
      'Writing level 3 of 10 again (level 102 of the saved search’s goal end)…',
    );
    expect(pickingUpText(65_000, rewrite)).toBe(
      'Writing level 3 of 10 again (level 102 of the saved search’s goal end)… 1 min 5 s',
    );
    const html = performanceHtml(forecast({ runningMs: 0 }), false, 0, 65_000, null, null, rewrite);
    expect(html).toContain(
      '<td colspan="2">Writing level 3 of 10 again (level 102 of the saved search’s goal end)… 1 min 5 s</td>',
    );
    // carried on as the relaxed puzzle's from 104 + 104 moves (slideCarriedFrom)
    const carried = performanceHtml(forecast({}), true, 0, null, null, null, null, {
      from: 208,
      relaxed: true,
      carried: true,
    });
    expect(carried).toMatch(
      /^<b>Performance Analysis<\/b>Each move takes about 1\.32× as long as the one before\. Newest moves only \(from move 208\), as the relaxed puzzle\.<table/,
    );
    expect(performanceHtml(forecast({}), true)).not.toContain('Newest moves');
    const early = performanceHtml(
      forecast({ depth: 3, levelMs: [0, 1, 4], growth: null, estimates: [] }),
      true,
      0,
      null,
      null,
      null,
      null,
      { from: 0, relaxed: false },
    );
    expect(early).toContain(
      'Searched 3 moves deep; move 3 took under a second. Newest moves only (from the first move).',
    );
  });

  it('says which part of a move runs while the search visits nothing, and how far it has got', () => {
    // move 37 searched, its arrangements being merged: 8 min past the estimate
    const merging = { part: 'merging' as const, done: 43_000, total: 100_000, ms: 252_000 };
    const html = performanceHtml(forecast({ runningMs: 1_000_000 }), false, 0, null, merging);
    expect(html).toContain('<tr class="slv-perf-now over phased" data-depth="37">');
    expect(html).toContain(
      `<tr class="slv-perf-phase" title="${PHASE_NOTE}"><td></td><td colspan="2">Move 37 searched; merging what it reached into the next level, 43% (4 min 12 s).</td></tr>`,
    );
    // the moves to come stay, after it
    expect(html.indexOf('slv-perf-phase')).toBeLessThan(html.indexOf('<tr data-depth="40">'));
    // each part in its words; no percentage before a total is known
    expect(phaseText({ part: 'visited', done: 0, total: 0, ms: 3_000 }, 202)).toBe(
      'Move 202 searched; adding the earlier moves to the arrangements already seen (3 s).',
    );
    expect(phaseText({ part: 'writing', done: 5, total: 10, ms: 0 }, 202)).toBe(
      'Move 202 done; writing levels to disk to make room for the next, 50% (0 s).',
    );
    expect(phaseText({ part: 'saving', done: 10, total: 10, ms: 61_000 }, 202)).toBe(
      'Move 202 done; saving the search (autosave), 100% (1 min 1 s).',
    );
    // a move that reaches the goal: the level is gone through again for the move to it
    const goal = { part: 'goal' as const, done: 250, total: 1000, ms: 12_000 };
    expect(phaseText(goal, 81)).toBe(
      'Move 81 reaches the goal; finding the move to the goal, 25% (12 s).',
    );
    expect(phaseTag(goal)).toBe('finding the move to the goal, 25%');
    expect(phaseTag(merging)).toBe('merging the level, 43%');
    // waiting for the moves to the offload folder (decision 0050): bytes moved of those to go
    const offloading = { part: 'offloading' as const, done: 3, total: 4, ms: 9_000 };
    expect(phaseText(offloading, 130)).toBe(
      'Move 130 done; waiting for older moves to go to the offload folder, 75% (9 s).',
    );
    expect(phaseTag(offloading)).toBe('moving older moves to the offload folder, 75%');
    // without a part: the row as it was
    expect(performanceHtml(forecast({}), false)).not.toContain('slv-perf-phase');
    // before there are estimates: said in the text
    const early = performanceHtml(
      forecast({ depth: 3, levelMs: [0, 1, 4], growth: null, estimates: [] }),
      false,
      0,
      null,
      merging,
    );
    expect(early).toContain('Move 4 searched; merging what it reached into the next level, 43%');
  });

  it('says which half of the path is made once the two ends met, and estimates no moves to come', () => {
    const half = { half: 'first' as const, moves: 18, depth: 7, ms: 75_000 };
    expect(halfText(half, 36)).toBe(
      'The two ends met after 36 moves. Making the path: its first half, 18 moves, searched 7 deep (1 min 15 s).',
    );
    expect(halfTag({ ...half, half: 'second' })).toBe('making the path, second half');
    // a half searched on the board where the relaxed puzzle's ends met: its
    // moves are not known until it is searched
    expect(halfText({ ...half, moves: 0 }, 36)).toBe(
      'The two ends met after 36 moves. Making the path: its first half, searched 7 deep (1 min 15 s).',
    );
    const html = performanceHtml(forecast({ runningMs: 9_000_000 }), false, 0, null, null, half);
    expect(html).toContain(
      `<tr class="slv-perf-now half" data-depth="36"><td></td><td colspan="2">${halfText(half, 36)}</td></tr>`,
    );
    // the move last searched stays; no move runs, and none is estimated
    expect(html).toContain('<tr class="slv-perf-done" data-depth="36">');
    expect(html).not.toContain('data-depth="37"');
    expect(html).not.toContain('<tr data-depth="40">');
    // the half's own merges, in its words
    const merging = { part: 'merging' as const, done: 50, total: 100, ms: 2_000 };
    const phased = performanceHtml(forecast({}), false, 0, null, merging, half);
    expect(phased).toContain('<tr class="slv-perf-now half phased" data-depth="36">');
    expect(phased).toContain(
      'The half’s search is merging what it reached into the next level, 50% (2 s).',
    );
    expect(phased).not.toContain('Move 37');
    // before there are estimates: said in the text
    const early = performanceHtml(
      forecast({ depth: 3, levelMs: [0, 1, 4], growth: null, estimates: [] }),
      false,
      0,
      null,
      null,
      { ...half, moves: 2, depth: 1 },
    );
    expect(early).toContain(
      'The two ends met after 3 moves. Making the path: its first half, 2 moves',
    );
    expect(early).not.toContain('Estimates');
  });

  it('says on the move under way’s row that it pauses at its end while a pause waits', () => {
    expect(PENDING_ROW).toBe('pauses at its end');
    const f = forecast({ runningMs: 60_000 });
    const html = performanceHtml(f, false, 0, null, null, null, null, null, 'pause');
    expect(html).toContain('<tr class="slv-perf-now pending" data-depth="37">');
    expect(html).toMatch(
      /<tr class="slv-perf-pending" title="[^"]+"><td><\/td><td colspan="2">Pauses at its end<\/td><\/tr>/,
    );
    // right under the move's row, before the moves to come
    expect(html.indexOf('slv-perf-pending')).toBeGreaterThan(html.indexOf('slv-perf-now'));
    expect(html.indexOf('slv-perf-pending')).toBeLessThan(html.indexOf('<tr data-depth="40">'));
    // with the part of the move that visits nothing: both lines, the wait first
    const merging = { part: 'merging' as const, done: 43, total: 100, ms: 2_000 };
    const phased = performanceHtml(f, false, 0, null, merging, null, null, null, 'pause');
    expect(phased).toContain('<tr class="slv-perf-now phased pending" data-depth="37">');
    expect(phased).toContain('<tr class="slv-perf-pending more"');
    expect(phased.indexOf('slv-perf-pending')).toBeLessThan(phased.indexOf('slv-perf-phase'));
    // no pause waiting: nothing of it
    expect(performanceHtml(f, false)).not.toContain('pending');
    expect(performanceHtml(f, false)).not.toContain(PENDING_ROW);
    // while the saved search is taken up no move runs: nothing of it either
    expect(performanceHtml(f, false, 0, 5_000, null, null, null, null, 'pause')).not.toContain(
      'pending',
    );
    // before there are estimates: said in the text
    const early = performanceHtml(
      forecast({ depth: 3, levelMs: [0, 1, 4], growth: null, estimates: [], runningMs: 5_000 }),
      false,
      0,
      null,
      null,
      null,
      null,
      null,
      'pause',
    );
    expect(early).toContain('Move 4 has run 5 s. Move 4 pauses at its end.');
    // the halves of the path: the half's search
    const half = { half: 'first' as const, moves: 18, depth: 7, ms: 75_000 };
    const halves = performanceHtml(f, false, 0, null, null, half, null, null, 'pause');
    expect(halves).toContain('<tr class="slv-perf-now half pending" data-depth="36">');
    expect(halves).toContain('The half’s search pauses at its end');
  });

  it('says the search switches at the move’s end while the long search’s switch waits for it', () => {
    expect(SWITCH_ROW).toBe('switches at its end');
    const f = forecast({ runningMs: 60_000 });
    const html = performanceHtml(f, false, 0, null, null, null, null, null, 'switch');
    expect(html).toContain('<tr class="slv-perf-now pending" data-depth="37">');
    expect(html).toMatch(
      /<tr class="slv-perf-pending" title="The long search’s switch waits for the end of this move[^"]+"><td><\/td><td colspan="2">The search switches at its end<\/td><\/tr>/,
    );
    expect(html).not.toContain(PENDING_ROW);
    expect(html).not.toContain('A pause waits');
    // before there are estimates, and the halves of the path
    const early = performanceHtml(
      forecast({ depth: 3, levelMs: [0, 1, 4], growth: null, estimates: [], runningMs: 5_000 }),
      false,
      0,
      null,
      null,
      null,
      null,
      null,
      'switch',
    );
    expect(early).toContain('Move 4 has run 5 s. The search switches at the end of move 4.');
    expect(early).not.toContain(PENDING_ROW);
    const half = { half: 'first' as const, moves: 18, depth: 7, ms: 75_000 };
    expect(performanceHtml(f, false, 0, null, null, half, null, null, 'switch')).toContain(
      'The half’s search switches at its end',
    );
  });

  it('leaves out the fifth move that is the move under way', () => {
    const html = performanceHtml(
      forecast({
        depth: 39,
        levelMs: Array.from({ length: 39 }, () => 190_000),
        estimates: [
          { depth: 40, levelMs: 250_800, fromNowMs: 250_800 },
          { depth: 45, levelMs: 1_000_000, fromNowMs: 3_000_000 },
        ],
      }),
      false,
    );
    const depths = [...html.matchAll(/data-depth="(\d+)"/g)].map((m) => Number(m[1]));
    expect(depths).toEqual([39, 40, 45]);
  });

  it('says when there is too little to go on', () => {
    const early = performanceHtml(
      forecast({ depth: 3, levelMs: [0, 1, 4], growth: null, estimates: [] }),
      false,
    );
    expect(early).toContain('Searched 3 moves deep; move 3 took under a second.');
    expect(early).toContain(
      'Estimates appear once a few moves in a row have taken measurable time.',
    );
    expect(early).not.toContain('<table');
  });

  it('says which moves were searched before the times were kept', () => {
    // a paused solve opened from a file without times, carried on one move
    const untimed: (number | null)[] = Array.from({ length: 36 }, () => null);
    const one = performanceHtml(
      forecast({ depth: 37, levelMs: [...untimed, 60_000], growth: null, estimates: [] }),
      false,
    );
    expect(one).toContain('Searched 37 moves deep; move 37 took 1 min.');
    expect(one).toContain('No times were kept for moves 1 to 36.');
    expect(one).toContain('Estimates start once two moves in a row have been timed.');
    // opened, before it is carried on
    const opened = performanceHtml(
      forecast({ depth: 36, levelMs: untimed, growth: null, estimates: [] }),
      true,
    );
    expect(opened).toContain('Searched 36 moves deep. No times were kept for moves 1 to 36.');
    // two timed: the estimates
    const two = performanceHtml(
      forecast({ depth: 38, levelMs: [...untimed, 60_000, 90_000] }),
      false,
    );
    expect(two).toContain('No times were kept for moves 1 to 36.');
    expect(two).toContain('<table');
  });
});
