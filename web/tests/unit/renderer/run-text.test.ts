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
  halfBuiltNote,
  savingFor,
  statusLine,
  stopDetails,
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
    slideHalfBuilt: null,
    previewShown: false,
    sel: -1,
    pager: null,
    player: { row: null },
    explorer: { mode: null, tag: () => '' },
    autosave: { carriesOn: () => false, savesAt: () => false },
    stateOf: () => 'idle',
    isAborting: () => false,
    pausePending: () => false,
    switchPending: () => null,
    switchCarriesOn: () => false,
    progressAgeMs: 0,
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
    ).toBe('Search aborted. Previous search progress was deleted.');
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
    const v = view({ record: r, autosave: { carriesOn: () => true, savesAt: () => true } });
    expect(savingFor(v, r)).toBe(true);
    // an assembly run on its way to the save point: never "paused"
    expect(activity(v)).toBe('Saving: stopping the solve at a save point (take-aparts finishing)…');
    // an abort is no save
    const a = running({ stage: 'stopping', stopKind: 'abort' });
    expect(savingFor(view({ autosave: v.autosave }), a)).toBe(false);
  });

  it('says how long an assembly run takes to reach the save point a save asked for', () => {
    const at = (savePointMs: number | null, savesAt = true): string =>
      activity(
        view({
          record: running({ stage: 'disassemble', savePointMs }),
          autosave: { carriesOn: () => true, savesAt: () => savesAt },
        }),
      );
    expect(at(38_200)).toBe(
      'Saving: stopping the solve at a save point (take-aparts finishing, at most about 40 s)…',
    );
    expect(at(0)).toBe('Saving: stopping the solve at a save point…');
    // the save written without it (past the bound): the run is carried on there
    expect(at(95_000, false)).toBe(
      'Stopping the solve at a save point (take-aparts finishing, at most about 2 min), then carrying it on…',
    );
    // at the save point: the save, then the run carried on
    const paused = {
      ...running({ stage: 'paused', atSavePoint: true }),
      phase: 'none',
      state: 'paused',
    };
    const v = (savesAt: boolean): RunView =>
      view({
        record: paused as unknown as SolveRecord,
        autosave: { carriesOn: () => true, savesAt: () => savesAt },
      });
    expect(activity(v(true))).toBe('Saving the search, then carrying on…');
    expect(activity(v(false))).toBe('Carrying the search on…');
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

  it('says, while a pause waits for the end of the move, how long the move has left, counted on', () => {
    const MIN = 60_000;
    const move = {
      level: 179,
      made: false,
      runningMs: 94 * MIN,
      cut: true,
      lostMs: 94 * MIN,
      kept: null,
      leftMs: 24 * MIN,
      leftFrom: 'progress' as const,
      done: 500,
      total: 1000,
      part: 1,
      parts: 1,
    };
    const record = running({
      stage: 'search',
      searched: 5_000,
      searchDepth: 178,
      slidePhase: null,
      slideHalf: null,
      slideParts: null,
      slideWindowEdge: null,
      slideMove: move,
      slideCanWait: true,
      slidePauseAtEnd: true,
    });
    const waiting = { sliding: true, family: 'sliding' as const, record, pausePending: () => true };
    const v = view(waiting);
    expect(activity(v)).toBe(
      'Pausing at the end of move 179: about 24 min left (1 h 34 min into the move)',
    );
    expect(statusLine(v)).toContain(
      'Activity: Pausing at the end of move 179: about 24 min left (1 h 34 min into the move)',
    );
    // counted on between progress reports
    expect(activity(view({ ...waiting, progressAgeMs: 2 * MIN }))).toBe(
      'Pausing at the end of move 179: about 22 min left (1 h 36 min into the move)',
    );
    // the time left unknown
    const unknown = running({
      ...record.progress,
      slideMove: { ...move, leftMs: null, leftFrom: null },
    });
    expect(activity(view({ ...waiting, record: unknown }))).toBe(
      'Pausing at the end of move 179 (1 h 34 min into the move); how long it has left is not known yet.',
    );
    // no pause waiting (or not shown so: stopping, aborting): as before
    expect(activity(view({ ...waiting, pausePending: () => false }))).toMatch(/^Search active/);
    // the Details line is the search's, as ever
    expect(details(v)).toBe('178 moves deep. Scanned 5,000 arrangements.');
    // a switch of the long search's notice waiting for the end of the move
    const switching = { ...waiting, switchPending: () => 'lessDisk' as const };
    expect(activity(view(switching))).toBe(
      'Switching to Use Less Disk (keeping only the newest moves) at the end of move 179: about 24 min left (1 h 34 min into the move)',
    );
    expect(statusLine(view(switching))).toContain(
      'Activity: Switching to Use Less Disk (keeping only the newest moves) at the end of move 179',
    );
    expect(activity(view({ ...switching, switchPending: () => 'relaxed' as const }))).toMatch(
      /^Switching to Continue as Relaxed \(the relaxed puzzle, keeping only the newest moves\) at the end of move 179: about 24 min left/,
    );
  });

  it('says what a stop does to the move under way, by its phase, from the move last told', () => {
    const move = {
      level: 179,
      made: false,
      runningMs: 60_000,
      cut: true,
      lostMs: 60_000,
      kept: null,
      leftMs: null,
      leftFrom: null,
      done: 0,
      total: 0,
      part: 1,
      parts: 1,
    };
    const stopping = {
      stage: 'stopping' as const,
      stopKind: 'pause' as const,
      searched: 5_000,
      searchDepth: 178,
      slidePhase: null,
      slideHalf: null,
      slideParts: null,
      slideWindowEdge: null,
      slideStop: {
        saving: false,
        doneBytes: 0,
        totalBytes: 0,
        flushing: false,
        flushDoneBytes: 0,
        flushTotalBytes: 0,
        move: null,
        dropped: false,
      },
      slideMove: null,
    };
    const v = (lastMove: Partial<SolveProgress> | null, o: Partial<SolveProgress> = {}): RunView =>
      view({
        sliding: true,
        family: 'sliding',
        record: { ...running({ ...stopping, ...o }), lastMove } as SolveRecord,
      });
    // the progress tells no move while it stops: the last one told
    expect(details(v({ slideMove: move, slidePhase: null }))).toBe(
      '178 moves deep. Scanned 5,000 arrangements. Pausing: move 179 is cut short (searched again at Continue); then the search is saved to disk for Continue.',
    );
    expect(details(v({ slideMove: { ...move, cut: false }, slidePhase: null }))).toContain(
      'Pausing: finishing move 179’s last merge, which can’t be cut short; then',
    );
    expect(
      details(v({ slideMove: { ...move, made: true, part: 0, cut: false }, slidePhase: null })),
    ).toContain('Pausing at the end of move 179; then the search is saved to disk for Continue.');
    // none told: the move is not named, and nothing says it can't be cut short
    const none = details(v(null));
    expect(none).toContain('Pausing: waiting for the search to stop; then');
    expect(none).not.toContain('can’t be cut short');
    // the progress's own move first
    expect(details(v(null, { slideMove: move }))).toContain('move 179 is cut short');
    // an abort keeps nothing
    expect(details(v({ slideMove: move, slidePhase: null }, { stopKind: 'abort' }))).toContain(
      'Aborting: move 179 is cut short; nothing is saved.',
    );
    // stopping for the long search's switch: the search carries on after
    const switched = (lastMove: Partial<SolveProgress>): RunView =>
      view({
        sliding: true,
        family: 'sliding',
        record: { ...running(stopping), lastMove } as SolveRecord,
        switchCarriesOn: () => true,
      });
    const atEnd = switched({
      slideMove: { ...move, made: true, part: 0, cut: false },
      slidePhase: null,
    });
    expect(activity(atEnd)).toBe('Pausing the search to switch it…');
    expect(details(atEnd)).toContain(
      'At the end of move 179; then the search is saved to disk and carries on.',
    );
    expect(details(switched({ slideMove: move, slidePhase: null }))).toContain(
      'Move 179 is cut short (searched again as the search carries on); then the search is saved to disk and carries on.',
    );
    // an abort meanwhile is an abort
    expect(
      details(
        view({
          sliding: true,
          family: 'sliding',
          record: {
            ...running({ ...stopping, stopKind: 'abort' }),
            lastMove: { slideMove: move, slidePhase: null },
          } as SolveRecord,
          switchCarriesOn: () => true,
        }),
      ),
    ).toContain('Aborting: move 179 is cut short; nothing is saved.');
  });

  it('says a stop saves the work of the move it cuts where the pause keeps it (D.8)', () => {
    const move = {
      level: 179,
      made: false,
      runningMs: 92 * 60_000,
      cut: true,
      lostMs: 2000,
      kept: { workMs: 92 * 60_000, bytes: 23e9 },
      leftMs: null,
      leftFrom: null,
      done: 0,
      total: 0,
      part: 1,
      parts: 1,
    };
    const stop: NonNullable<SolveProgress['slideStop']> = {
      saving: false,
      doneBytes: 0,
      totalBytes: 0,
      flushing: true,
      flushDoneBytes: 1e9,
      flushTotalBytes: 23e9,
      move: 179,
      dropped: false,
    };
    const g = (s: Partial<typeof stop>) =>
      ({ stopKind: 'pause' as const, slideStop: { ...stop, ...s }, panexSearch: false }) as const;
    const last = { slideMove: move, slidePhase: null };
    expect(stopDetails(g({}), 'sliding', false, last)).toBe(
      'Pausing: saving move 179’s work so far, 23.0 GB, for Continue.',
    );
    expect(stopDetails(g({}), 'sliding', true, last)).toBe(
      'Saving move 179’s work so far, 23.0 GB; then the search is saved to disk and carries on with it.',
    );
    // the save, with the move's work named beside it
    expect(
      stopDetails(
        g({ flushing: false, saving: true, doneBytes: 1e9, totalBytes: 2e9 }),
        'sliding',
        false,
        last,
      ),
    ).toBe(
      'Pausing: saving the search to disk with move 179’s work so far for Continue, 1.0 GB of 2.0 GB written.',
    );
    // Drop This Move: searched again
    expect(stopDetails(g({ dropped: true, move: null }), 'sliding', false, last)).toBe(
      'Pausing: move 179 is cut short (searched again at Continue); then the search is saved to disk for Continue.',
    );
  });

  it('says what a paused sliding solve’s pause kept of the move it cut short (D.8)', () => {
    const paused = summary({ state: 'solving', searched: 5_000, searchDepth: 178 });
    const v = (h: { move: number; bytes: number } | null): RunView =>
      view({ sliding: true, family: 'sliding', problem: paused, slideHalfBuilt: h });
    expect(details(v({ move: 179, bytes: 23e9 }))).toBe(
      '178 moves deep. Scanned 5,000 arrangements. Move 179’s work so far is kept: 23.0 GB.',
    );
    expect(details(v(null))).toBe('178 moves deep. Scanned 5,000 arrangements.');
    expect(halfBuiltNote({ move: 1204, bytes: 320e6 })).toBe(
      'Move 1,204’s work so far is kept: 320 MB.',
    );
    // a solve that is through says nothing of it
    expect(
      details(
        view({
          sliding: true,
          family: 'sliding',
          problem: summary({ state: 'solved', searched: 5_000, searchDepth: 178 }),
          slideHalfBuilt: { move: 179, bytes: 23e9 },
        }),
      ),
    ).not.toContain('kept');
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
