// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words of a save made while solves run (solver/save-text.ts): what
// the flash and the status bar's tooltip say the file holds of each kind
// of copy and why an assembly run had no brief save point, several
// problems at once, whether Save asks an assembly run for a brief save
// point, the page's briefSavePoint parameter, and the run card's line
// while a save point is awaited.

import { describe, expect, it } from 'vitest';

import type { SavedSolve } from '../../../src/engine/api.generated.ts';
import {
  atMostText,
  BRIEF_SAVE_POINT_MS,
  briefSavePointParam,
  LINES_SHOWN,
  noBriefWhy,
  problemSubject,
  savedLines,
  savePointLine,
  whyText,
} from '../../../src/renderer/solver/save-text.ts';
import type { NoBriefWhy, SaveTextContext } from '../../../src/renderer/solver/save-text.ts';
import type { Family } from '../../../src/renderer/solver/settings.ts';

const saved = (o: Partial<SavedSolve> = {}): SavedSolve => ({
  problem: 'p1',
  kind: 'move',
  move: 179,
  ageMs: 0,
  assemblies: 1,
  solutions: 0,
  saved: 0,
  why: null,
  ...o,
});

const NAMES: Record<string, string> = {
  p1: 'Problem “Board 1”',
  p2: 'Problem P2',
  p3: 'Problem “Box”',
  p4: 'Problem P4',
  p5: 'Problem P5',
};

const ctx = (family: Family, o: Partial<SaveTextContext> = {}): SaveTextContext => ({
  family,
  subjectOf: (id) => NAMES[id] ?? id,
  ...o,
});

const one = (s: SavedSolve, family: Family, o: Partial<SaveTextContext> = {}): string => {
  const lines = savedLines([s], ctx(family, o));
  expect(lines).toHaveLength(1);
  return lines[0] ?? '';
};

describe('the words of a save while solves run', () => {
  it('a sliding search as of its last finished move, before its first, and while picking its search up', () => {
    expect(one(saved({ move: 179 }), 'sliding')).toBe(
      'Saved. The solve goes on: the file holds it as of move 179, its last finished move, with 0 solutions so far. Opening the file later carries the saved search on from wherever it has got to.',
    );
    expect(one(saved({ move: 1234, solutions: 1 }), 'sliding')).toBe(
      'Saved. The solve goes on: the file holds it as of move 1,234, its last finished move, with 1 solution so far. Opening the file later carries the saved search on from wherever it has got to.',
    );
    expect(one(saved({ move: 0, solutions: 3 }), 'sliding')).toBe(
      'Saved. The solve goes on: the file holds it as it stands, with 3 solutions so far, its search not through its first move yet. Opening the file later carries the saved search on from wherever it has got to.',
    );
    expect(one(saved({ move: null, solutions: 2 }), 'sliding')).toBe(
      'Saved. The solve goes on: the file holds it as it stood when this run carried it on, with 2 solutions so far (the run is still taking its saved search up). Opening the file later carries the saved search on from wherever it has got to.',
    );
  });

  it('an assembly solve at a brief save point: as it stands now', () => {
    expect(one(saved({ kind: 'now', move: null, solutions: 1204 }), 'brick')).toBe(
      'Saved. The solve goes on: the file holds it as it stands now (1,204 solutions).',
    );
    expect(one(saved({ kind: 'now', move: null, solutions: 1 }), 'brick')).toBe(
      'Saved. The solve goes on: the file holds it as it stands now (1 solution).',
    );
  });

  it('as at its last save point, with how long ago', () => {
    const at = (ageMs: number): string =>
      one(saved({ kind: 'savePoint', move: null, ageMs, solutions: 1204 }), 'sliding');
    expect(at(180_000)).toBe(
      'Saved. The solve goes on: the file holds it as it stood 3 min ago (1,204 solutions); what it has found since goes into the next save.',
    );
    expect(at(400)).toContain('as it stood a moment ago (');
    expect(at(42_000)).toContain('as it stood 42 s ago (');
    expect(at(252_000)).toContain('as it stood 4 min 12 s ago (');
    // whole minutes from ten
    expect(at(25 * 60_000 + 20_000)).toContain('as it stood 25 min ago (');
    expect(at(3 * 3_600_000 + 9 * 60_000 + 50_000)).toContain('as it stood 3 h 10 min ago (');
  });

  it('an assembly run as at its last save point says why it had no brief one, each why', () => {
    const at = (why: NoBriefWhy | null, boundMs?: number): string =>
      one(
        saved({ kind: 'savePoint', move: null, ageMs: 180_000, solutions: 1204, why }),
        'brick',
        boundMs === undefined ? {} : { boundMs },
      );
    const head =
      'Saved. The solve goes on: the file holds it as it stood 3 min ago (1,204 solutions); what it has found since goes into the next save';
    expect(at('long')).toBe(
      `${head} (a save point now would take longer than 3 minutes: a take-apart is still running).`,
    );
    expect(at('overran')).toBe(`${head} (it took longer than 3 minutes to reach).`);
    expect(at('unknown')).toBe(`${head} (how long a save point would take is not known yet).`);
    expect(at('preparing')).toBe(`${head} (it is still preparing its search).`);
    // none known (a run stopping, say): no reason
    expect(at(null)).toBe(`${head}.`);
    // the bound lowered by the page's parameter is the one said
    expect(at('long', 20_000)).toContain('would take longer than 20 seconds:');
    expect(at('overran', 1000)).toContain('(it took longer than 1 second to reach)');
    expect(at('overran', 60_000)).toContain('(it took longer than 1 minute to reach)');
  });

  it('the app’s own reason wins over the engine’s, which judges by its own 3 minutes', () => {
    const s = saved({ kind: 'savePoint', move: null, ageMs: 60_000, solutions: 5, why: null });
    // the app judged the run long against a lowered bound; the engine said nothing
    expect(one(s, 'brick', { why: new Map([['p1', 'long']]), boundMs: 2000 })).toContain(
      '(a save point now would take longer than 2 seconds: a take-apart is still running).',
    );
    // the app waited past the bound: overran, whatever the engine judged as the copy was taken
    const e = saved({ ...s, why: 'unknown' });
    expect(one(e, 'brick', { why: new Map([['p1', 'overran']]) })).toContain(
      '(it took longer than 3 minutes to reach).',
    );
    // another problem's reason is not this one's
    expect(one(e, 'brick', { why: new Map([['p2', 'long']]) })).toContain(
      '(how long a save point would take is not known yet).',
    );
    // a sliding run's copy has no reason, whatever is passed
    expect(one(s, 'sliding', { why: new Map([['p1', 'long']]) })).not.toContain('(a save point');
  });

  it('without the solve: the problem as before Solve, and when to save again', () => {
    expect(one(saved({ kind: 'left', move: null, ageMs: 20_000, why: 'unknown' }), 'brick')).toBe(
      'Saved, without the solve of Problem “Board 1”: it goes on, and the file holds the problem as it was before Solve (how long a save point would take is not known yet). Save again in a minute or so to include it.',
    );
    expect(one(saved({ kind: 'left', move: null, why: 'preparing' }), 'brick')).toContain(
      'as it was before Solve (it is still preparing its search). Save again in a minute or so',
    );
    expect(one(saved({ kind: 'left', move: null, why: null }), 'brick')).toContain(
      'as it was before Solve. Save again in a minute or so to include it.',
    );
    // a sliding run before its first start's search: no reason
    expect(one(saved({ problem: 'p2', kind: 'left', move: null }), 'sliding')).toBe(
      'Saved, without the solve of Problem P2: it goes on, and the file holds the problem as it was before Solve. Save again once its search has begun to include it.',
    );
  });

  it('an assembly run of a sliding puzzle (Assemble Only) is worded as an assembly run, not a search', () => {
    // (Audit S, finding 7: the words went by the puzzle type)
    const assembly = new Set(['p1']);
    expect(one(saved({ kind: 'left', move: null, why: 'unknown' }), 'sliding', { assembly })).toBe(
      'Saved, without the solve of Problem “Board 1”: it goes on, and the file holds the problem as it was before Solve (how long a save point would take is not known yet). Save again in a minute or so to include it.',
    );
    expect(
      one(
        saved({ kind: 'savePoint', move: null, ageMs: 60_000, solutions: 3, why: null }),
        'sliding',
        {
          assembly,
          why: new Map([['p1', 'overran']]),
        },
      ),
    ).toContain('goes into the next save (it took longer than 3 minutes to reach).');
    // another problem's run, a search: as a search
    expect(one(saved({ problem: 'p2', kind: 'left', move: null }), 'sliding', { assembly })).toBe(
      'Saved, without the solve of Problem P2: it goes on, and the file holds the problem as it was before Solve. Save again once its search has begun to include it.',
    );
    // several left out: the search's wait and the save point's both said
    const both = savedLines(
      [
        saved({ kind: 'left', move: null, why: 'preparing' }),
        saved({ problem: 'p2', kind: 'left', move: null }),
      ],
      ctx('sliding', { assembly }),
    );
    expect(both).toEqual([
      'Saved. The solves go on, and the file holds each as follows.',
      'Problem “Board 1”: not in the file, which holds the problem as it was before Solve (it is still preparing its search).',
      'Problem P2: not in the file, which holds the problem as it was before Solve.',
      'Save again in a minute or so, and once each search has begun, to include them.',
    ]);
    // only assembly runs left out: a minute or so
    expect(
      savedLines(
        [saved({ kind: 'left', move: null }), saved({ problem: 'p2', kind: 'move', move: 4 })],
        ctx('sliding', { assembly }),
      ).at(-1),
    ).toBe('Save again in a minute or so to include it.');
  });

  it('a stacking search kept in the cache folder', () => {
    expect(one(saved({ kind: 'beforeRun', move: null }), 'stacking')).toBe(
      'Saved. The solve goes on: its search is kept in the cache folder, and the file carries it on from there.',
    );
  });

  it('several problems: a line each, at most three, then and N more', () => {
    const two = savedLines(
      [
        saved({ kind: 'now', move: null, solutions: 12 }),
        saved({
          problem: 'p2',
          kind: 'savePoint',
          move: null,
          ageMs: 120_000,
          solutions: 3,
          why: 'long',
        }),
      ],
      ctx('brick'),
    );
    expect(two).toEqual([
      'Saved. The solves go on, and the file holds each as follows.',
      'Problem “Board 1”: the file holds it as it stands now (12 solutions).',
      'Problem P2: the file holds it as it stood 2 min ago (3 solutions) (a save point now would take longer than 3 minutes: a take-apart is still running).',
    ]);
    const kinds: SavedSolve[] = [
      saved({ move: 12, solutions: 1 }),
      saved({ problem: 'p2', kind: 'left', move: null }),
      saved({ problem: 'p3', move: 4 }),
      saved({ problem: 'p4', move: 7 }),
      saved({ problem: 'p5', move: 9 }),
    ];
    const five = savedLines(kinds, ctx('sliding'));
    expect(LINES_SHOWN).toBe(3);
    expect(five).toEqual([
      'Saved. The solves go on, and the file holds each as follows.',
      'Problem “Board 1”: the file holds it as of move 12, its last finished move, with 1 solution so far.',
      'Problem P2: not in the file, which holds the problem as it was before Solve.',
      'Problem “Box”: the file holds it as of move 4, its last finished move, with 0 solutions so far.',
      'and 2 more.',
      // one was left out: when to save again, once
      'Save again once its search has begun to include it.',
    ]);
    // exactly three: no "more"
    expect(savedLines(kinds.slice(2), ctx('sliding'))).toHaveLength(4);
    // a stacking puzzle's several
    expect(
      savedLines(
        [
          saved({ kind: 'beforeRun', move: null }),
          saved({ problem: 'p2', kind: 'beforeRun', move: null }),
        ],
        ctx('stacking'),
      )[2],
    ).toBe(
      'Problem P2: its search is kept in the cache folder, and the file carries it on from there.',
    );
  });

  it('nothing when no solve ran', () => {
    expect(savedLines([], ctx('brick'))).toEqual([]);
  });

  it('names a problem as the lists do', () => {
    expect(problemSubject('Board 1', 'P1')).toBe('Problem “Board 1”');
    expect(problemSubject('', 'P3')).toBe('Problem P3');
  });

  it('says each why', () => {
    expect(whyText('long')).toBe(
      'a save point now would take longer than 3 minutes: a take-apart is still running',
    );
    expect(whyText('overran', 90_000)).toBe('it took longer than 90 seconds to reach');
    expect(whyText('unknown')).toBe('how long a save point would take is not known yet');
    expect(whyText('preparing')).toBe('it is still preparing its search');
  });
});

describe('the brief save point', () => {
  it('is asked of an assembly run whose estimate is known and under the bound', () => {
    expect(BRIEF_SAVE_POINT_MS).toBe(180_000);
    expect(noBriefWhy({ stage: 'disassemble', savePointMs: 0 })).toBeNull();
    expect(noBriefWhy({ stage: 'assemble', savePointMs: 179_999 })).toBeNull();
    expect(noBriefWhy({ stage: 'assemble', savePointMs: 180_000 })).toBe('long');
    expect(noBriefWhy({ stage: 'assemble', savePointMs: 3_600_000 })).toBe('long');
    expect(noBriefWhy({ stage: 'assemble', savePointMs: null })).toBe('unknown');
    // no progress yet
    expect(noBriefWhy(null)).toBe('unknown');
    // still preparing: the engine would drop the save point
    expect(noBriefWhy({ stage: 'prepare', savePointMs: null })).toBe('preparing');
    expect(noBriefWhy({ stage: 'reduce', savePointMs: null })).toBe('preparing');
    // a lowered bound: the app judges long itself
    expect(noBriefWhy({ stage: 'assemble', savePointMs: 2500 }, 2000)).toBe('long');
    expect(noBriefWhy({ stage: 'assemble', savePointMs: 1500 }, 2000)).toBeNull();
    // 0: never asked
    expect(noBriefWhy({ stage: 'assemble', savePointMs: 0 }, 0)).toBe('long');
  });

  it('reads the page parameter briefSavePoint in seconds', () => {
    expect(briefSavePointParam('')).toBe(BRIEF_SAVE_POINT_MS);
    expect(briefSavePointParam('?briefSavePoint=2')).toBe(2000);
    expect(briefSavePointParam('?autosave=3&briefSavePoint=0.5')).toBe(500);
    expect(briefSavePointParam('?briefSavePoint=0')).toBe(0);
    for (const bad of [
      '?briefSavePoint=',
      '?briefSavePoint=-1',
      '?briefSavePoint=x',
      '?autosave=3',
    ]) {
      expect(briefSavePointParam(bad), bad).toBe(BRIEF_SAVE_POINT_MS);
    }
  });

  it('is told on the run card as long as the estimate says, rounded up', () => {
    expect(atMostText(800)).toBe('a few seconds at most');
    expect(atMostText(5000)).toBe('a few seconds at most');
    expect(atMostText(5001)).toBe('at most about 10 s');
    expect(atMostText(38_200)).toBe('at most about 40 s');
    expect(atMostText(59_999)).toBe('at most about 60 s');
    expect(atMostText(60_000)).toBe('at most about 1 min');
    expect(atMostText(61_000)).toBe('at most about 2 min');
    expect(atMostText(9 * 60_000 + 1)).toBe('at most about 10 min');
    expect(atMostText(10 * 60_000 + 1)).toBe('at most about 15 min');
    expect(atMostText(2 * 3_600_000 + 1)).toBe('at most about 2 h 5 min');
    expect(savePointLine(38_200, true)).toBe(
      'Saving: stopping the solve at a save point (take-aparts finishing, at most about 40 s)…',
    );
    expect(savePointLine(null, true)).toBe(
      'Saving: stopping the solve at a save point (take-aparts finishing)…',
    );
    expect(savePointLine(0, true)).toBe('Saving: stopping the solve at a save point…');
    expect(savePointLine(4000, false)).toBe(
      'Stopping the solve at a save point (take-aparts finishing, a few seconds at most), then carrying it on…',
    );
    // never "paused"
    for (const ms of [null, 0, 4000, 38_200, 600_000]) {
      for (const saving of [true, false]) {
        expect(savePointLine(ms, saving)).not.toMatch(/paus/i);
      }
    }
  });
});
