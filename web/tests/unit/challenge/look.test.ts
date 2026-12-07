// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge puzzles' looks (src/challenge/look.ts, docs/PLAN_FINISHED/CHALLENGE-PLAN.md
// stage 11): each manifest dresses a registered puzzle version, names
// every piece's shape as the rules snapshot does, and agrees with its
// pictures in site/public/challenge/puzzles/<name>/ (their SHA-256, sizes
// and pixels; no picture unnamed), all within the size budget, and with
// the play page's scripts and sheet within what the page may load; and
// the /challenge/ page's goal pictures (goals.json) drawn in the look as
// it is now. What host.ts draws from a look is tests/challenge/look.spec.ts's
// (it needs the DOM's types).

import { readdirSync, readFileSync } from 'node:fs';
import { join, resolve } from 'node:path';

import { describe, expect, it } from 'vitest';

import { CHALLENGES, SNAPSHOTS } from '../../../src/challenge/challenges.ts';
import goals from '../../../src/challenge/goals.json' with { type: 'json' };
import { lookFiles, lookOf, LOOKS, trayLook } from '../../../src/challenge/look.ts';
import { puzzleVersion } from '../../../src/challenge/snapshot.ts';
import {
  LOOK_BUDGET,
  LOOK_DIR,
  lookProblems,
  PUZZLE_DIR,
  webpSize,
} from '../../../tools/challenge-look.ts';
import { sha256 } from '../../../tools/challenge-snapshot.ts';

const ROOT = resolve(import.meta.dirname, '../../../..');

/** What the play page may load in all: its scripts, its sheet and its look's pictures. */
const PAGE_BUDGET = 1_500_000;

describe('the looks', () => {
  it('every manifest on disk is in LOOKS', () => {
    const onDisk = readdirSync(LOOK_DIR).filter((f) => f.endsWith('.json'));
    expect(onDisk.sort()).toEqual(LOOKS.map((l) => `${l.name}.json`).sort());
  });

  it.each(LOOKS.map((l) => [l.name, l] as const))(
    '%s dresses a registered version, every piece of it',
    (_name, look) => {
      expect(look.format).toBe('shapelogic-challenge-look');
      expect(look.version).toBe(1);
      expect(look.sourceSha256).toMatch(/^[0-9a-f]{64}$/);
      expect(look.source.startsWith('tmp/')).toBe(true);
      const snap = SNAPSHOTS.find((s) => puzzleVersion(s) === look.puzzle);
      expect(snap?.puzzle).toBe(look.name);
      expect(CHALLENGES.some((c) => c.puzzle === look.puzzle)).toBe(true);
      // every piece in its picture, but Climb Pro's, whose pictures are only its trays'
      const pieces = (snap?.problems ?? []).flatMap((p) => p.pieces);
      if (look.name === 'climb-pro-v1') {
        expect(look.shapes).toEqual([]);
        expect(look.trays).toHaveLength(3);
      }
      for (const piece of look.name === 'climb-pro-v1' ? [] : pieces) {
        const s = look.shapes.find((x) => x.shape === piece.shape);
        expect(s?.name, `shape ${String(piece.shape)}`).toBe(piece.name);
      }
      for (const s of look.shapes) {
        expect(pieces.find((q) => q.shape === s.shape)?.name).toBe(s.name);
      }
      expect(lookFiles(look).length).toBeGreaterThan(0);
      // 8 Heart's tray has a floor picture and a border with its logo
      if (look.name.startsWith('heart8-')) {
        expect(look.floor).not.toBeNull();
        expect(look.border?.picture).not.toBeNull();
      }
      // a look with trays of its own: every problem in one of them, the first's the look's own
      if (look.trays !== undefined) {
        const uids = look.trays.flatMap((t) => t.problems);
        expect(uids.sort()).toEqual((snap?.problems ?? []).map((p) => p.uid).sort());
        const first = snap?.problems[0]?.uid ?? '';
        expect(trayLook(look, first)).toMatchObject({ floor: look.floor, border: look.border });
      }
    },
  );

  it.each(LOOKS.map((l) => [l.name, l] as const))(
    "%s's pictures are the files its manifest names, within the budget",
    (_name, look) => {
      expect(lookProblems(look)).toEqual([]);
      const total = lookFiles(look).reduce((n, p) => n + p.bytes, 0);
      expect(total).toBeLessThanOrEqual(LOOK_BUDGET);
      // the files' own sizes, read again, so a manifest that lies about them fails too
      const read = lookFiles(look).reduce(
        (n, p) => n + readFileSync(join(PUZZLE_DIR, look.name, p.file)).length,
        0,
      );
      expect(read).toBe(total);
    },
  );

  it('the play page loads within its budget: scripts, sheet and the largest look', () => {
    const assets = resolve(ROOT, 'site/public/challenge/play/assets');
    const page = readdirSync(assets).reduce(
      (n, f) => n + readFileSync(join(assets, f)).length,
      readFileSync(resolve(ROOT, 'site/public/challenge/play/index.html')).length,
    );
    const largest = Math.max(...LOOKS.map((l) => lookFiles(l).reduce((n, p) => n + p.bytes, 0)));
    expect(page + largest).toBeLessThanOrEqual(PAGE_BUDGET);
  });
});

describe("the /challenge/ pages' board pictures", () => {
  const boards = CHALLENGES.filter((c) => c.test !== true);
  // a picture of goals.json: the file it names, drawn in the look as it is, or in the
  // pieces' colors for a version without a look (in a folder of the version's name)
  const check = (g: (typeof goals.goals)[number], folder: string): void => {
    const c = boards.find((x) => x.id === g.challenge);
    expect(c, g.challenge).toBeDefined();
    const look = lookOf(c?.puzzle ?? '');
    const name = look?.name ?? SNAPSHOTS.find((s) => puzzleVersion(s) === c?.puzzle)?.puzzle;
    expect(g.src).toBe(`/challenge/puzzles/${name ?? ''}/${folder}/${g.challenge}.webp`);
    const bytes = readFileSync(resolve(ROOT, 'site/public', g.src.slice(1)));
    expect(sha256(bytes)).toBe(g.sha256);
    expect(bytes.length).toBe(g.bytes);
    expect(webpSize(bytes)).toEqual([g.width, g.height]);
    // drawn in this look: a changed look asks for `just challenge-goals`
    expect(g.look).toBe(
      look === undefined ? null : sha256(readFileSync(join(LOOK_DIR, `${look.name}.json`))),
    );
  };

  it('one goal a board, each the file goals.json names, drawn in the look as it is', () => {
    expect(goals.goals.map((g) => g.challenge)).toEqual(boards.map((c) => c.id));
    for (const g of goals.goals) {
      check(g, 'goals');
    }
  });

  it('the starts it lists (the boards whose cards show them), each the file it names', () => {
    // every Climb Pro board at least: their cards show the start (site/src/challenge-sets.ts)
    for (const c of boards.filter((x) => x.id.startsWith('climb'))) {
      expect(goals.starts.map((g) => g.challenge)).toContain(c.id);
    }
    for (const g of goals.starts) {
      check(g, 'starts');
    }
  });
});
