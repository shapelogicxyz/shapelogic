// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge snapshots (src/challenge/puzzles/*.json) against the
// release engine: each equals, byte for byte, what tools/challenge-
// snapshot.ts makes now from its file through sliding.playStart and the
// problem's goals and rules. And the shipped 8 Heart is clean (no solve's
// traces, every problem with its uid), and the tool refuses what the
// challenge rules cannot play and two problems that are one game.

import { readFileSync } from 'node:fs';
import { resolve } from 'node:path';
import { gunzipSync, gzipSync } from 'node:zlib';

import { afterAll, beforeAll, describe, expect, it } from 'vitest';

import { notClean } from '../../tools/challenge-puzzle.ts';
import {
  buildSnapshot,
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

  it('refuses a problem with nested slides off', async () => {
    const bytes = readFileSync(
      resolve(ROOT, 'tests/data/puzzles/sliding/slide_relaxed_heart.xmpuzzle'),
    );
    await expect(
      buildSnapshot(s.client, { source: 'fixture', puzzle: 'relaxed-v1', bytes }),
    ).rejects.toThrow(/nested slides are off/);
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
});
