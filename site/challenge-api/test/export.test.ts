// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the research export writes (scripts/export-data.ts; the script,
// scripts/export.ts, is run against a local API by the page's
// tests/challenge/export.spec.ts): the index's query and rows, a counted
// path with the time each move was put in place (equal to pathOf's path
// whatever the log), a solve's line and its refusal of a record that
// disagrees with the index, and summary.csv, whose cells a spreadsheet
// never takes for a formula.

import { describe, expect, it } from 'vitest';

import { pathHash, pathOf } from '../../../web/src/challenge/solve-format.ts';
import type { Action } from '../../../web/src/challenge/solve-format.ts';
import type { StoredSolve } from '../../../web/src/challenge/stored-solve.ts';

import {
  csvCell,
  exportLine,
  indexRowsOf,
  indexSql,
  solvesJsonl,
  summaryCsv,
  timedPathOf,
} from '../scripts/export-data.ts';
import type { IndexRow } from '../scripts/export-data.ts';
import { problemFor, recordOf, SOLVE3, SOLVE5, TEST } from './records.ts';

const PROBLEM = problemFor(TEST);

const timesOf = (log: Action[]): number[] => log.map((_, i) => i * 100);

describe('the index', () => {
  it('asks for the named challenges in the leaderboard order', () => {
    expect(indexSql(['heart8-b1', 'test-nested'])).toBe(
      'SELECT id, challenge, puzzle, moves, actions, duration_ms, timed, name, hidden, path_hash, app, created ' +
        "FROM solves WHERE challenge IN ('heart8-b1', 'test-nested') ORDER BY challenge, puzzle, moves, created, id",
    );
  });

  it('takes no id that is not one', () => {
    expect(() => indexSql(["x'; DROP TABLE solves; --"])).toThrow(RangeError);
    expect(() => indexSql(['Heart8'])).toThrow(RangeError);
  });

  it("reads wrangler's results, field by field", () => {
    const row = {
      id: 'a',
      challenge: 'test-nested',
      puzzle: 'p',
      moves: 3,
      actions: 3,
      duration_ms: 2000,
      timed: 1,
      name: 'Ada',
      hidden: 0,
      path_hash: 'h',
      app: '2.2.0',
      created: 5,
    };
    expect(indexRowsOf([{ results: [row], success: true }])).toEqual([row]);
    expect(indexRowsOf([{ results: [] }])).toEqual([]);
    expect(() => indexRowsOf({ results: [row] })).toThrow();
    expect(() => indexRowsOf([{}])).toThrow();
    expect(() => indexRowsOf([{ results: [{ ...row, moves: '3' }] }])).toThrow();
    expect(() => indexRowsOf([{ results: [{ ...row, name: null }] }])).toThrow();
  });
});

describe('the counted path and its times', () => {
  it('gives each move the time of the action that made it', () => {
    const r = timedPathOf(PROBLEM, SOLVE3, [0, 700, 1500]);
    expect(r.path).toEqual(pathOf(PROBLEM, SOLVE3));
    expect(r.times).toEqual([0, 700, 1500]);
  });

  it('a merged move takes the time of the last action merged into it', () => {
    const log: Action[] = [
      [1, 0, 2],
      [1, 0, 4],
      [2, -1, 1],
      [0, -6, 0],
    ];
    const r = timedPathOf(PROBLEM, log, [0, 300, 900, 1200]);
    expect(r.path.map((m) => m.by)).toEqual([
      [0, 6, 0],
      [-1, 1, 0],
      [-6, 0, 0],
    ]);
    expect(r.times).toEqual([300, 900, 1200]);
  });

  it('a merge of no distance drops the move and its time', () => {
    const log: Action[] = [
      [1, 0, 2],
      [1, 0, -2],
      [1, 0, 6],
      [2, -1, 1],
      [0, -6, 0],
    ];
    const r = timedPathOf(PROBLEM, log, [0, 300, 900, 1200, 1500]);
    expect(r.path).toHaveLength(3);
    expect(r.times).toEqual([900, 1200, 1500]);
  });

  it('a redone move takes the time it was redone; undone moves are dropped', () => {
    const log: Action[] = [[1, 0, 6], [2, -1, 1], 'u', 'u', 'r', [2, -1, 1], [0, -6, 0]];
    const r = timedPathOf(PROBLEM, log, [0, 200, 400, 600, 800, 1000, 1200]);
    expect(r.path).toEqual(pathOf(PROBLEM, log));
    expect(r.times).toEqual([800, 1000, 1200]);
    // Redo past the last move, Undo past the start: nothing
    const edges: Action[] = ['u', [1, 0, 6], 'r', [2, -1, 1], [0, -6, 0]];
    expect(timedPathOf(PROBLEM, edges, [0, 100, 200, 300, 400]).times).toEqual([100, 300, 400]);
  });

  it('Restart drops every move and its time', () => {
    const log: Action[] = [[1, 0, 6], [2, -1, 1], '0', ...SOLVE3];
    const r = timedPathOf(PROBLEM, log, [0, 100, 200, 300, 400, 500]);
    expect(r.path).toEqual(pathOf(PROBLEM, SOLVE3));
    expect(r.times).toEqual([300, 400, 500]);
  });

  it("is pathOf's path for any log, its times never going back", () => {
    // a fixed random walk of moves, merges, Undo, Redo and Restart over the test board's pieces
    let seed = 7;
    const random = (n: number): number => {
      seed = (seed * 1103515245 + 12345) % 2147483648;
      return seed % n;
    };
    for (let game = 0; game < 50; game++) {
      const log: Action[] = [];
      for (let i = 0; i < 200; i++) {
        const k = random(20);
        if (k === 0) {
          log.push('0');
        } else if (k < 4) {
          log.push('u');
        } else if (k < 6) {
          log.push('r');
        } else {
          log.push([random(PROBLEM.pieces.length), random(5) - 2, random(5) - 2]);
        }
      }
      const r = timedPathOf(PROBLEM, log, timesOf(log));
      expect(r.path).toEqual(pathOf(PROBLEM, log));
      expect(r.times).toHaveLength(r.path.length);
      expect(r.times).toEqual([...r.times].sort((a, b) => a - b));
    }
  });
});

describe("a solve's line", () => {
  const record = recordOf(SOLVE5);
  const stored: StoredSolve = {
    id: '01m8rqkqg0seed000000000001',
    name: '',
    moves: 5,
    durationMs: 4000,
    timed: true,
    created: Date.UTC(2026, 11, 1, 12),
    record,
  };
  const timed = timedPathOf(PROBLEM, record.log, record.t);
  const rowOf = async (more: Partial<IndexRow> = {}): Promise<IndexRow> => ({
    id: stored.id,
    challenge: TEST.id,
    puzzle: TEST.puzzle,
    moves: 5,
    actions: 5,
    duration_ms: 4000,
    timed: 1,
    name: 'Ada',
    hidden: 0,
    path_hash: await pathHash(pathOf(PROBLEM, record.log)),
    app: record.app,
    created: stored.created,
    ...more,
  });

  it('holds the record, its path and times, its rank and the name of the index', async () => {
    const line = await exportLine(await rowOf(), 2, stored, timed);
    expect(line).toEqual({
      id: stored.id,
      challenge: TEST.id,
      puzzle: TEST.puzzle,
      rank: 2,
      name: 'Ada',
      moves: 5,
      actions: 5,
      durationMs: 4000,
      timed: true,
      created: stored.created,
      date: '2026-12-01T12:00:00.000Z',
      app: record.app,
      format: 'shapelogic-challenge-solve',
      version: 1,
      path: [
        [1, 0, 1],
        [2, 0, 1],
        [1, 0, 5],
        [0, -5, 0],
        [0, 2, -1, 0],
      ],
      pathT: [0, 1000, 2000, 3000, 4000],
      log: record.log,
      t: record.t,
    });
    expect(solvesJsonl([line])).toBe(`${JSON.stringify(line)}\n`);
  });

  it('blanks a hidden name', async () => {
    const line = await exportLine(await rowOf({ hidden: 1 }), 1, stored, timed);
    expect(line.name).toBe('');
  });

  it('refuses a record that disagrees with the index', async () => {
    for (const [more, what] of [
      [{ moves: 4 }, 'moves'],
      [{ actions: 6 }, 'actions'],
      [{ duration_ms: 3999 }, 'durationMs'],
      [{ timed: 0 }, 'timed'],
      [{ created: 1 }, 'created'],
      [{ app: 'other' }, 'app'],
      [{ puzzle: 'other' }, 'puzzle'],
      [{ path_hash: '0'.repeat(64) }, 'the path hash'],
    ] as const) {
      await expect(exportLine(await rowOf(more), 1, stored, timed)).rejects.toThrow(what);
    }
    const shorter = timedPathOf(PROBLEM, SOLVE3, [0, 1, 2]);
    await expect(exportLine(await rowOf(), 1, stored, shorter)).rejects.toThrow('the counted path');
  });
});

describe('summary.csv', () => {
  it('quotes a cell that would be read as a formula, with a leading apostrophe', () => {
    expect(csvCell('-2-3')).toBe(`"'-2-3"`);
    expect(csvCell('+1+1')).toBe(`"'+1+1"`);
    expect(csvCell('=HYPERLINK("x")')).toBe(`"'=HYPERLINK(""x"")"`);
    expect(csvCell('@SUM(A1)')).toBe(`"'@SUM(A1)"`);
    expect(csvCell('\tx')).toBe(`"'\tx"`);
  });

  it('quotes commas, quotes and line breaks as RFC 4180 does, and nothing else', () => {
    expect(csvCell('Ada')).toBe('Ada');
    expect(csvCell("O'Brien")).toBe("O'Brien");
    expect(csvCell('a,b')).toBe('"a,b"');
    expect(csvCell('say "hi"')).toBe('"say ""hi"""');
    expect(csvCell('a\nb')).toBe('"a\nb"');
    expect(csvCell(12)).toBe('12');
    expect(csvCell(false)).toBe('false');
    expect(csvCell('')).toBe('');
  });

  it('is a header and a line a solve, in rank order, with CRLF', async () => {
    const record = recordOf(SOLVE3, { app: '+1+1' });
    const stored: StoredSolve = {
      id: 'b',
      name: '',
      moves: 3,
      durationMs: 2000,
      timed: false,
      created: Date.UTC(2026, 11, 1),
      record,
    };
    const line = await exportLine(
      {
        id: 'b',
        challenge: TEST.id,
        puzzle: TEST.puzzle,
        moves: 3,
        actions: 3,
        duration_ms: 2000,
        timed: 0,
        name: '-2-3',
        hidden: 0,
        path_hash: await pathHash(pathOf(PROBLEM, SOLVE3)),
        app: '+1+1',
        created: stored.created,
      },
      1,
      stored,
      timedPathOf(PROBLEM, record.log, record.t),
    );
    expect(summaryCsv([line])).toBe(
      'rank,id,name,moves,actions,duration_ms,timed,date,app\r\n' +
        `1,b,"'-2-3",3,3,2000,false,2026-12-01T00:00:00.000Z,"'+1+1"\r\n`,
    );
    expect(summaryCsv([])).toBe('rank,id,name,moves,actions,duration_ms,timed,date,app\r\n');
  });
});
