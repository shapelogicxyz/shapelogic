// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge snapshots (src/challenge/puzzles/*.json) against the
// release engine: each equals, byte for byte, what tools/challenge-
// snapshot.ts makes now from its file through sliding.playStart and the
// problem's goals and rules. And the shipped puzzles are clean (no solve's
// traces, every problem with its uid), the tool keeps a problem's nested
// slides off, and refuses two problems that are one game. A
// solve's moves file (solve-format.ts's toSlmoves) is taken by the app's
// reader against the engine's own start, and the engine says it solves.

import { readFileSync } from 'node:fs';
import { resolve } from 'node:path';
import { gunzipSync, gzipSync } from 'node:zlib';

import { afterAll, beforeAll, describe, expect, it } from 'vitest';

import { challengeById, problemOf, snapshotOf } from '../../src/challenge/challenges.ts';
import { pathOf, toSlmoves } from '../../src/challenge/solve-format.ts';
import { matchStart, parse, remap } from '../../src/renderer/play/moves-file.ts';
import { notClean } from '../../tools/challenge-puzzle.ts';
import {
  buildSnapshot,
  problemUids,
  readSnapshot,
  snapshotFiles,
  snapshotText,
  sourceOf,
} from '../../tools/challenge-snapshot.ts';
import { ENGINE, ROOT, Session } from '../helpers/engine.ts';

const HEART8 = resolve(ROOT, 'site/public/challenge/puzzles/heart8-v1.xmpuzzle');

describe.skipIf(ENGINE === null)('the challenge snapshots', () => {
  let s: Session;
  beforeAll(async () => {
    s = await Session.start();
  });
  afterAll(async () => {
    await s.end();
  });

  it.each(snapshotFiles().map((f) => [f.slice(f.lastIndexOf('/') + 1), f]))(
    '%s is what the engine gives now',
    async (_name, path) => {
      const had = readSnapshot(path);
      const now = await buildSnapshot(s.client, sourceOf(had));
      expect(now).toEqual(had);
      expect(snapshotText(now)).toBe(readFileSync(path, 'utf8'));
    },
  );

  it('ships 8 Heart clean, every problem unsolved and with its uid', async () => {
    const bytes = readFileSync(HEART8);
    const xml = gunzipSync(bytes).toString('utf8');
    expect(notClean(xml)).toBeNull();
    expect(xml.match(/<problem\s[^>]*uid="[0-9a-f]{16}"/g)).toHaveLength(3);
    await s.client.call('document.openBytes', { data: bytes.toString('base64') });
    const problems = (await s.client.call('problem.list')).problems;
    expect(problems.map((p) => [p.name, p.state, p.saved])).toEqual([
      ['Board 1 - Start / Goal', 'unsolved', 0],
      ['Board 2 - Start / Goal', 'unsolved', 0],
      ['Board 3 - Start / Goal', 'unsolved', 0],
    ]);
  });

  it("keeps a problem's nested slides off, as its file has them", async () => {
    const bytes = readFileSync(
      resolve(ROOT, 'tests/data/puzzles/sliding/slide_relaxed_heart.xmpuzzle'),
    );
    const snap = await buildSnapshot(s.client, { source: 'fixture', puzzle: 'relaxed-v1', bytes });
    expect(snap.problems.map((p) => p.rules)).toEqual([
      { nestedSlides: false, partialNested: false, verticalMoves: false },
    ]);
    // the test challenge is the same board with nested slides on: another game
    const c = challengeById('test-nested', true);
    const nested = c === undefined ? undefined : problemOf(c);
    expect(nested?.rules.nestedSlides).toBe(true);
    expect(snap.problems[0]?.floor).toEqual(nested?.floor);
  });

  it.each([
    ['kuroko-dairu-v1', ['']],
    ['runaway-v1', ['']],
    ['puzzle-abc-v1', ['Problem 1']],
    [
      'climb-pro-v1',
      [1, 2, 3, 4]
        .map((n) => `Climb Pro 12 (p${String(n)})`)
        .concat(
          [1, 2, 3, 4].map((n) => `Climb Pro 15 (p${String(n)})`),
          ['Climb Pro 24 (p1)'],
        ),
    ],
  ] as const)('ships %s clean, every problem unsolved and with its uid', async (name, problems) => {
    // Climb Pro without the user's four problems that held Climb Pro 24's solutions (--drop)
    const bytes = readFileSync(resolve(ROOT, `site/public/challenge/puzzles/${name}.xmpuzzle`));
    const xml = gunzipSync(bytes).toString('utf8');
    expect(notClean(xml)).toBeNull();
    expect(xml.match(/<problem\s[^>]*uid="[0-9a-f]{16}"/g)).toHaveLength(problems.length);
    await s.client.call('document.openBytes', { data: bytes.toString('base64') });
    const listed = (await s.client.call('problem.list')).problems;
    expect(listed.map((p) => [p.name, p.state, p.saved])).toEqual(
      problems.map((n) => [n, 'unsolved', 0]),
    );
  });

  it('refuses two problems of one file that are the same game', async () => {
    // Board 2's goal made Board 1's, as the file was before the user's correction
    const xml = gunzipSync(readFileSync(HEART8)).toString('utf8');
    const goals = [...xml.matchAll(/ goal="[^"]*"/g)].map((m) => m[0]);
    const [b1, b2] = goals;
    expect(b1).toBeDefined();
    expect(b2).not.toBe(b1);
    const old = xml.replace(b2 ?? '', b1 ?? '');
    await expect(
      buildSnapshot(s.client, { source: 'old', puzzle: 'old-v1', bytes: gzipSync(old) }),
    ).rejects.toThrow(/are the same game/);
  });

  it('refuses a name that is no version', async () => {
    await expect(
      buildSnapshot(s.client, { source: 'x', puzzle: 'Heart 8', bytes: readFileSync(HEART8) }),
    ).rejects.toThrow(/named like heart8-v1/);
  });

  it("writes a solve's moves file that fits the engine's start and solves", async () => {
    const c = challengeById('test-nested', true);
    const problem = c === undefined ? undefined : problemOf(c);
    const snapshot = c === undefined ? undefined : snapshotOf(c.puzzle);
    if (c === undefined || problem === undefined || snapshot === undefined) {
      throw new Error('no test challenge');
    }
    await s.client.call('document.openBytes', {
      data: readFileSync(resolve(ROOT, snapshot.source)).toString('base64'),
    });
    const ids = (await s.client.call('problem.list')).problems.map((p) => p.id);
    const id = ids[(await problemUids(s.client)).indexOf(problem.uid)] ?? '';
    const start = await s.client.call('sliding.playStart', { problem: id });
    expect(start.error).toBeNull();
    // the shortest solve, with a move undone and two that merge
    const path = pathOf(problem, [[3, 0, 1], 'u', [1, 0, 2], [1, 0, 4], [2, -1, 1], [0, -6, 0]]);
    const file = parse(toSlmoves(c, problem, path));
    if (typeof file === 'string') {
      throw new Error(file);
    }
    const map = matchStart(file, start.board ?? { size: [], cells: [] }, start.pieces);
    if (typeof map === 'string') {
      throw new Error(map);
    }
    const r = await s.client.call('sliding.playReplay', {
      problem: id,
      places: start.pieces.map((p) => p.at),
      moves: remap(file.moves, map),
      rules: { nestedSlides: true },
    });
    expect(r.illegal).toBeNull();
    expect(r.steps.map((x) => x.solved)).toEqual([false, false, true]);
  });
});
