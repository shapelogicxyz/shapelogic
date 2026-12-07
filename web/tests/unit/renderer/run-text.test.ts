// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Solver's words for a run (solver/run-text.ts) over a view made by
// hand: the module is DOM-free since cleanup item 13.2, so the tag, the
// empty scene's message, the status bar, the counters and the Activity and
// Details lines are checked without a page.

import { describe, expect, it } from 'vitest';

import type { ProblemSummary, Snapshot, SolveProgress } from '../../../src/engine/api.generated.ts';
import type { SolveRecord } from '../../../src/renderer/state/solves.ts';
import {
  activity,
  counts,
  details,
  emptyText,
  savingFor,
  statusLine,
  tagHtml,
} from '../../../src/renderer/solver/run-text.ts';
import type { RunView } from '../../../src/renderer/solver/run-text.ts';
import { DEFAULT_OPTIONS } from '../../../src/renderer/solver/settings.ts';

type Mutable<T> = { -readonly [K in keyof T]: T[K] };

const summary = (o: Partial<ProblemSummary> = {}): ProblemSummary =>
  ({
    id: 'p1',
    label: 'P1',
    name: 'Box',
    state: 'unknown',
    assemblies: 3,
    solutions: 2,
    timeMs: 1500,
    saved: 2,
    searched: 0,
    searchDepth: 0,
    triedApart: 0,
    ...o,
  }) as unknown as ProblemSummary;

function view(o: Partial<Mutable<RunView>> = {}): RunView {
  const problem = o.problem === undefined ? summary() : o.problem;
  const problems = problem === null ? [] : [problem];
  return {
    store: { snapshot: { problems, revision: 5 } as unknown as Snapshot, info: null },
    current: problem?.id ?? null,
    problem,
    record: null,
    options: { ...DEFAULT_OPTIONS, disassemble: true },
    family: 'brick',
    sliding: false,
    stacking: false,
    analysing: false,
    tilting: false,
    tiltTab: null,
    savedSearch: null,
    continueStartsOver: false,
    readyToSolve: true,
    stackingSolver: 'stacking',
    pickingUpMs: null,
    slidePhase: null,
    slideHalf: null,
    slideStorage: null,
    previewShown: false,
    sel: -1,
    pager: null,
    player: { row: null },
    explorer: { mode: null, tag: () => '' },
    autosave: { carriesOn: () => false, worksOn: () => false },
    stateOf: () => 'idle',
    isAborting: () => false,
    probChip: () => 'background:#123',
    ...o,
  };
}

const running = (progress: Partial<SolveProgress>): SolveRecord =>
  ({
    problem: 'p1',
    state: 'assembling',
    told: true,
    phase: 'active',
    launched: true,
    solver: 'classic',
    progress: {
      stage: 'assemble',
      assemblies: 40,
      solutions: 7,
      usedMs: 9000,
      secondsLeft: 12,
      overall: 0.5,
      activity: '',
      iterations: 0,
      ...progress,
    },
    failure: null,
    added: null,
    preview: null,
    analysis: null,
    endRevision: -1,
  }) as unknown as SolveRecord;

describe('run-text', () => {
  it('names the solve state on the Activity line', () => {
    expect(activity(view())).toBe('Ready to Solve (the puzzle changed)');
    expect(activity(view({ readyToSolve: false }))).toBe('Not ready to solve');
    expect(activity(view({ analysing: true }))).toBe('Analysing disassemblies');
    expect(activity(view({ isAborting: () => true }))).toBe('Aborting the search…');
    expect(activity(view({ problem: summary({ state: 'solved' }) }))).toBe('Search finished');
    expect(
      activity(view({ problem: summary({ state: 'solving' }), continueStartsOver: true })),
    ).toBe('Search paused, its saved search gone');
    expect(activity(view({ savedSearch: {} }))).toBe('Search paused and saved');
    expect(activity(view({ record: running({}) }))).toBe(
      'Search active with the Complete (ShapeLogic) solver',
    );
    expect(activity(view({ record: running({ stage: 'stopping', stopKind: 'pause' }) }))).toBe(
      'Pausing the search…',
    );
  });

  it('says a save that carries the run on', () => {
    const r = running({ stage: 'stopping', stopKind: 'pause' });
    const v = view({ record: r, autosave: { carriesOn: () => true, worksOn: () => false } });
    expect(savingFor(v, r)).toBe(true);
    expect(activity(v)).toBe('Saving the search, then carrying on…');
    // an abort is no save
    const a = running({ stage: 'stopping', stopKind: 'abort' });
    expect(savingFor(view({ autosave: v.autosave }), a)).toBe(false);
  });

  it('counts a run from its progress, else the problem', () => {
    expect(counts(view())).toEqual({
      assemblies: 3,
      solutions: 2,
      timeMs: 1500,
      secondsLeft: null,
      overall: 0,
    });
    expect(counts(view({ record: running({}) }))).toEqual({
      assemblies: 40,
      solutions: 7,
      timeMs: 9000,
      secondsLeft: 12,
      overall: 0.5,
    });
  });

  it('writes the status bar and the Details line', () => {
    expect(statusLine(view())).toBe(
      'Problem <b>P1</b> — 3 assemblies found, 2 can be disassembled · Activity: Ready to Solve (the puzzle changed)',
    );
    expect(statusLine(view({ problem: null }))).toBe(
      'No problems — make one in the <b>Puzzle</b> workspace',
    );
    expect(details(view({ problem: summary({ searched: 2_500_000, triedApart: 928 }) }))).toBe(
      'Scanned 2.5 million search steps. Tried to take apart 928 assemblies.',
    );
    expect(details(view({ record: running({ activity: 'assemble', iterations: 1234 }) }))).toBe(
      'Assemble. Scanned 1,234 search steps.',
    );
  });

  it('says which half of the path a search makes once its two ends met', () => {
    const half = { half: 'second' as const, moves: 30, depth: 12, ms: 4_000 };
    const merging = { part: 'merging' as const, done: 1, total: 4, ms: 1_000 };
    const record = running({
      stage: 'search',
      searched: 5_000,
      searchDepth: 58,
      slidePhase: merging,
      slideHalf: half,
    });
    expect(details(view({ sliding: true, family: 'sliding', record }))).toBe(
      '58 moves deep. Scanned 5,000 arrangements. The two ends met after 58 moves. Making the path: its second half, 30 moves, searched 12 deep (4 s). The half’s search is merging what it reached into the next level, 25% (1 s).',
    );
    expect(tagHtml(view({ slideHalf: half, previewShown: true }))).toContain(
      '· Live preview (making the path, second half)',
    );
    expect(
      emptyText(view({ record, slideHalf: half, slidePhase: null, stateOf: () => 'assembling' })),
    ).toBe(
      'Searching…\nThe two ends met after 58 moves. Making the path: its second half, 30 moves, searched 12 deep (4 s).',
    );
  });

  it('says a search keeping only its newest moves, and the levels its switch writes again', () => {
    // carried on as the relaxed puzzle's from 104 + 104 moves: the move, and
    // the count's two kinds
    const record = running({
      stage: 'search',
      searched: 141_000_000_000,
      searchDepth: 212,
      slidePhase: null,
      slideHalf: null,
      slideRewrite: null,
      slideCarriedFrom: [104, 104],
    });
    const storage = { from: 208, relaxed: true, carried: true };
    expect(details(view({ sliding: true, family: 'sliding', record, slideStorage: storage }))).toBe(
      '212 moves deep, newest moves only (from move 208), as the relaxed puzzle. Scanned 141.00 billion arrangements: the board’s to move 208, the relaxed puzzle’s after it.',
    );
    // paused: the last run's progress still tells it
    const paused = { ...record, phase: 'none', state: 'paused' } as SolveRecord;
    expect(
      details(
        view({
          sliding: true,
          family: 'sliding',
          record: paused,
          problem: summary({ state: 'solving', searched: 141_000_000_000, searchDepth: 212 }),
          slideStorage: storage,
        }),
      ),
    ).toBe(
      '212 moves deep, newest moves only (from move 208), as the relaxed puzzle. Scanned 141.00 billion arrangements: the board’s to move 208, the relaxed puzzle’s after it.',
    );
    // the switch writing the saved search's levels again
    const rewrite = { end: 'start' as const, level: 104, written: 0, levels: 10 };
    const writing = running({
      stage: 'search',
      searched: 140_954_178_084,
      searchDepth: 208,
      slidePhase: null,
      slideHalf: null,
      slideRewrite: rewrite,
      slideCarriedFrom: null,
    });
    expect(details(view({ sliding: true, family: 'sliding', record: writing }))).toBe(
      'Writing level 1 of 10 again (level 104 of the saved search’s start end)…',
    );
    expect(
      emptyText(view({ record: writing, pickingUpMs: 12_000, stateOf: () => 'assembling' })),
    ).toBe(
      'Writing level 1 of 10 again (level 104 of the saved search’s start end)… 12 s\nBefore a search that kept every level goes on keeping only its newest moves, those levels are read and written again in the keys of the new search. Deep in a big solve this can take hours.',
    );
    // a progress recorded before the fields (the fake engine's): as before
    const older = running({
      stage: 'search',
      searched: 5_000,
      searchDepth: 58,
      slidePhase: null,
      slideHalf: null,
    });
    expect(details(view({ sliding: true, family: 'sliding', record: older }))).toBe(
      '58 moves deep. Scanned 5,000 arrangements.',
    );
  });

  it('tells a level made in parts and the window’s edge (stages 1 and 4), on the Details and status lines', () => {
    const parts = {
      end: 'start' as const,
      level: 212,
      parts: 3,
      freeBytes: 1.2e9,
      needBytes: 3.3e9,
    };
    const record = running({
      stage: 'search',
      searched: 5_000,
      searchDepth: 211,
      slidePhase: null,
      slideHalf: null,
      slideParts: parts,
      slideWindowEdge: null,
    });
    const v = view({ sliding: true, family: 'sliding', record });
    expect(details(v)).toBe(
      '211 moves deep. Scanned 5,000 arrangements. Level 212 in 3 parts: the disk is tight (1.2 GB free, 3.3 GB needed at once).',
    );
    expect(statusLine(v)).toContain(' · level 212 in 3 parts: the disk is tight');
    // a full search switched with a window of 4: its edge
    const edge = running({
      stage: 'search',
      searched: 5_000,
      searchDepth: 150,
      slidePhase: null,
      slideHalf: null,
      slideParts: null,
      slideWindowEdge: { window: 4, repeats: 0 },
    });
    const storage = { from: 140, relaxed: false };
    const w = view({ sliding: true, family: 'sliding', record: edge, slideStorage: storage });
    expect(details(w)).toBe(
      '150 moves deep, newest moves only (from move 140). Scanned 5,000 arrangements. Keeping 4 levels at each end: no repeat at the window’s edge.',
    );
    expect(statusLine(w)).toContain(' · newest moves only (from move 140)');
    expect(statusLine(w)).not.toContain('parts');
    const seen = running({ ...edge.progress, slideWindowEdge: { window: 4, repeats: 2 } });
    expect(details(view({ sliding: true, family: 'sliding', record: seen }))).toContain(
      'Keeping 4 levels at each end: 2 repeats at the window’s edge, so a start with no solution might not end (the moves found are right).',
    );
    // not sliding: nothing of it
    expect(statusLine(view({ slideStorage: storage }))).not.toContain('newest');
  });

  it('draws the tag and the empty scene', () => {
    expect(emptyText(view())).toBe('Run the solver to see solutions here');
    expect(emptyText(view({ pager: { total: 3 } }))).toBe(
      'Choose a solution in the list to see it here',
    );
    expect(emptyText(view({ problem: null }))).toBe(
      'No problems — make one in the Puzzle workspace',
    );
    const shown = tagHtml(
      view({
        problem: summary({ name: '<Box>' }),
        sel: 1,
        pager: { total: 3 },
        player: { row: {} },
      }),
    );
    expect(shown).toContain('&lt;Box&gt;');
    expect(shown).toContain('· Solution 2 of 3');
    expect(shown).toContain('background:#123');
  });
});
