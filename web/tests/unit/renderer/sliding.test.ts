// SPDX-License-Identifier: GPL-3.0-or-later
//
// The sliding front end's DOM-free parts (docs/webui-spec.md, section 8):
// the Solver's sliding options over the stored settings (the original's
// boxes, its solver names, Find Solutions at first), the Details line's
// counts and the Activity line's solver, the tray's marks and stamps from sliding.tray, the stamp
// outline's colors and the validity bar's words, and the walls around a
// tray's floor (voxelframe.cpp's buildSlidingWalls).

import { describe, expect, it } from 'vitest';

import type { ShapeSummary } from '../../../src/engine/api.generated.ts';
import { newOrder } from '../../../src/renderer/shell/files-order.ts';
import {
  chipColor,
  fromHex,
  boardColor,
  setBoardColor,
  viewColor,
} from '../../../src/renderer/shell/piece-colors.ts';
import {
  DEFAULT_LIMITS,
  normalize,
  readOptions,
  boxesShown,
  continueMode,
  solveOptions,
  withEfficiency,
  withOptimizedPaths,
  writeOptions,
} from '../../../src/renderer/solver/settings.ts';
import {
  savedDetails,
  searchActive,
  shortCount,
  slidingDetails,
  stopDetails,
} from '../../../src/renderer/solver/run-text.ts';
import { marksOf, outlineColor, copiesOf, validity } from '../../../src/renderer/entities/tray.ts';
import type { TrayReply } from '../../../src/renderer/entities/tray.ts';
import { WALL_GAP, wallOutline, wallSegments } from '../../../src/renderer/view3d/walls.ts';

const shape = (id: string, label: string, startGoal: number | null = null): ShapeSummary => ({
  id,
  label,
  name: '',
  size: [2, 2, 1],
  fixed: 1,
  variable: 0,
  weight: 1,
  color: null,
  startGoal,
  disc: null,
  discColor: null,
  images: [],
  border: null,
  board: false,
  fits: true,
});

describe('the sliding options', () => {
  it('start with Find Solutions; read the sliding boxes, not a solver', () => {
    const o = readOptions({}, undefined, 'sliding');
    expect(o).toMatchObject({
      disassemble: true,
      nestedSlides: false,
      verticalMoves: false,
    });
    // a brick puzzle's defaults are as they were
    expect(readOptions({}).disassemble).toBe(false);
    // High Memory is the Search memory setting now, not an option
    expect('highMemory' in readOptions({ highMemory: true }, undefined, 'sliding')).toBe(false);
    const s = readOptions(
      {
        solverType: 'deep',
        nestedSlides: true,
        partialNested: true,
        verticalMoves: true,
        highMemory: true,
      },
      undefined,
      'sliding',
    );
    expect(s).toMatchObject({
      nestedSlides: true,
      partialNested: true,
      verticalMoves: true,
      solver: 'classic',
    });
    // the one sliding solver: a stored solver type plays no part
    expect('slidingSolver' in s).toBe(false);
    expect(readOptions({ solverType: 'crowell' }, undefined, 'sliding').solver).toBe('classic');
    // the original's sliding solver names on a brick puzzle keep the default
    expect(readOptions({ solverType: 'fast' }).solver).toBe('classic');
  });

  it('store the sliding boxes with a sliding puzzle only, and no solver', () => {
    const o = readOptions({}, undefined, 'sliding');
    const w = writeOptions(
      { ...o, verticalMoves: true },
      { other: 'x', highMemory: false, solverType: 'deep' },
      'sliding',
    );
    expect(w).toMatchObject({
      // as the problem stored them
      solverType: 'deep',
      highMemory: false,
      nestedSlides: false,
      partialNested: false,
      verticalMoves: true,
      other: 'x',
    });
    const b = writeOptions(readOptions({}), { highMemory: true });
    expect(b.solverType).toBe('classic');
    // a brick puzzle keeps what it stored of them
    expect(b.highMemory).toBe(true);
    expect('nestedSlides' in b).toBe(false);
    expect('verticalMoves' in b).toBe(false);
  });

  it('follow updateSolverOptionCheckboxes: no symmetry, levels or colors; partial needs nested', () => {
    const o = {
      ...readOptions({}, undefined, 'sliding'),
      keepMirrors: true,
      keepRotations: true,
      deepSymmetry: true,
      strictColors: true,
      justLevels: true,
      checkRotations: true,
      partialNested: true,
    };
    const n = normalize(o, null, 'sliding');
    expect(n.options).toMatchObject({
      keepMirrors: false,
      keepRotations: false,
      deepSymmetry: false,
      strictColors: false,
      justLevels: false,
      checkRotations: false,
      partialNested: true,
    });
    expect(n.disabled.has('partialNested')).toBe(true);
    expect(
      normalize({ ...o, nestedSlides: true }, null, 'sliding').disabled.has('partialNested'),
    ).toBe(false);
    const counted = normalize({ ...o, justCount: true }, 'justCount', 'sliding');
    expect(counted.options.disassemble).toBe(false);
    expect(counted.disabled.has('disassemble')).toBe(true);
  });

  it('map to SolveOptions.sliding, partially nested only with nested', () => {
    const o = { ...readOptions({}, undefined, 'sliding'), partialNested: true };
    expect(solveOptions(o, DEFAULT_LIMITS, 'sliding')).toEqual({
      disassemble: true,
      justCount: false,
      keepAtMost: 100,
      keepEach: 1,
      sliding: {
        nestedSlides: false,
        partialNested: false,
        verticalMoves: false,
        anyOrientation: false,
        mirroredOrientations: false,
        optimizedPaths: false,
        efficiency: false,
      },
    });
    expect(
      solveOptions({ ...o, verticalMoves: true }, DEFAULT_LIMITS, 'sliding').sliding?.verticalMoves,
    ).toBe(true);
    expect(
      solveOptions({ ...o, nestedSlides: true }, DEFAULT_LIMITS, 'sliding').sliding?.partialNested,
    ).toBe(true);
    expect(solveOptions(readOptions({}), DEFAULT_LIMITS).sliding).toBeUndefined();
  });

  it('Efficiency mode: its box after optimized paths, stored, with nested slides only, and the mode of one Continue', () => {
    const o = readOptions({}, undefined, 'sliding');
    expect(o.efficiency).toBe(false);
    expect(boxesShown('sliding').slice(-2)).toEqual(['optimizedPaths', 'efficiency']);
    expect(boxesShown('brick').includes('efficiency')).toBe(false);
    // grayed without nested slides (its tick kept), and off for the search
    const on = readOptions({ efficiency: true }, undefined, 'sliding');
    expect(on.efficiency).toBe(true);
    expect(normalize(on, null, 'sliding').disabled.has('efficiency')).toBe(true);
    expect(solveOptions(on, DEFAULT_LIMITS, 'sliding').sliding?.efficiency).toBe(false);
    const nested = { ...on, nestedSlides: true };
    expect(normalize(nested, null, 'sliding').disabled.has('efficiency')).toBe(false);
    expect(solveOptions(nested, DEFAULT_LIMITS, 'sliding').sliding?.efficiency).toBe(true);
    expect(normalize(on, null, 'stacking').options.efficiency).toBe(false);
    // stored with a sliding puzzle's problems only
    expect(writeOptions(on, {}, 'sliding').efficiency).toBe(true);
    expect('efficiency' in writeOptions(readOptions({}), {})).toBe(false);
    // the mode a paused search was saved in, for one Continue
    const run = solveOptions(nested, DEFAULT_LIMITS, 'sliding');
    expect(withEfficiency(run, false).sliding?.efficiency).toBe(false);
    expect(withEfficiency(run, true, true).sliding).toMatchObject({
      efficiency: true,
      windowFromSaved: true,
    });
    expect('windowFromSaved' in (withEfficiency(run, true).sliding ?? {})).toBe(false);
    expect(
      'windowFromSaved' in
        (withEfficiency(withEfficiency(run, true, true), false, true).sliding ?? {}),
    ).toBe(false);
    expect(run.sliding?.windowFromSaved).toBeUndefined();
    const brick = solveOptions(readOptions({}), DEFAULT_LIMITS);
    expect(withEfficiency(brick, true)).toBe(brick);
    // Continue: in the mode the paused search was saved in, whatever the box
    // says; one saved with it off asked about with the box on
    for (const box of [false, true]) {
      expect(continueMode('efficiency', box)).toBe('efficiency');
      expect(continueMode('window', box)).toBe('window');
      expect(continueMode('none', box)).toBe('asIs');
    }
    expect(continueMode('full', false)).toBe('off');
    expect(continueMode('full', true)).toBe('ask');
  });

  it('use optimized paths only when asked: the stored box, or one solve', () => {
    const o = readOptions({}, undefined, 'sliding');
    expect(o.optimizedPaths).toBe(false);
    expect(boxesShown('sliding').includes('optimizedPaths')).toBe(true);
    const on = readOptions({ optimizedPaths: true }, undefined, 'sliding');
    expect(on.optimizedPaths).toBe(true);
    expect(solveOptions(on, DEFAULT_LIMITS, 'sliding').sliding?.optimizedPaths).toBe(true);
    // stored with a sliding puzzle's problems only
    expect(writeOptions(on, {}, 'sliding').optimizedPaths).toBe(true);
    expect('optimizedPaths' in writeOptions(readOptions({}), {})).toBe(false);
    // the Solve dialog's choice, for that solve only
    const full = solveOptions(o, DEFAULT_LIMITS, 'sliding');
    expect(withOptimizedPaths(full, true).sliding?.optimizedPaths).toBe(true);
    expect(full.sliding?.optimizedPaths).toBe(false);
    expect(withOptimizedPaths(solveOptions(on, DEFAULT_LIMITS, 'sliding'), false).sliding).toEqual(
      full.sliding,
    );
    // nothing for a solve that is not sliding
    const brick = solveOptions(readOptions({}), DEFAULT_LIMITS);
    expect(withOptimizedPaths(brick, true)).toBe(brick);
  });

  it('place every piece as drawn unless unplaced ones may turn; mirrored only with that', () => {
    const o = readOptions({}, undefined, 'sliding');
    expect(o).toMatchObject({ anyOrientation: false, mirroredOrientations: false });
    expect(boxesShown('sliding').includes('anyOrientation')).toBe(true);
    expect(boxesShown('sliding').includes('mirroredOrientations')).toBe(true);
    // the sub-option is grayed, its tick kept, until its parent is on
    const mirrored = { ...o, mirroredOrientations: true };
    const n = normalize(mirrored, null, 'sliding');
    expect(n.options.mirroredOrientations).toBe(true);
    expect(n.disabled.has('mirroredOrientations')).toBe(true);
    expect(solveOptions(mirrored, DEFAULT_LIMITS, 'sliding').sliding).toMatchObject({
      anyOrientation: false,
      mirroredOrientations: false,
    });
    const both = { ...mirrored, anyOrientation: true };
    expect(normalize(both, null, 'sliding').disabled.has('mirroredOrientations')).toBe(false);
    expect(solveOptions(both, DEFAULT_LIMITS, 'sliding').sliding).toMatchObject({
      anyOrientation: true,
      mirroredOrientations: true,
    });
    // stored with a sliding puzzle's problem, read back
    const w = writeOptions(both, {}, 'sliding');
    expect(w).toMatchObject({ anyOrientation: true, mirroredOrientations: true });
    expect(readOptions(w, undefined, 'sliding')).toMatchObject({
      anyOrientation: true,
      mirroredOrientations: true,
    });
    expect('anyOrientation' in writeOptions(readOptions({}), {})).toBe(false);
    // a stacking puzzle has neither
    expect(normalize({ ...both }, null, 'stacking').options).toMatchObject({
      anyOrientation: false,
      mirroredOrientations: false,
    });
  });

  it('say the search as the original’s Activity line, on the Details line', () => {
    expect(shortCount(0)).toBe('0');
    expect(shortCount(999_999)).toBe('999,999');
    expect(shortCount(1_234_567)).toBe('1.2 million');
    expect(shortCount(999_960_000)).toBe('1.00 billion');
    expect(shortCount(23_534_000_000)).toBe('23.53 billion');
    expect(slidingDetails(12_345, 7)).toBe('7 moves deep. Scanned 12,345 arrangements.');
    expect(slidingDetails(5, 0)).toBe('Scanned 5 arrangements.');
  });

  it('say, as a search is paused, what keeps it from stopping at once', () => {
    const stop = (
      slideStop: { saving: boolean; doneBytes: number; totalBytes: number } | null,
    ) => ({
      stopKind: 'pause' as const,
      slideStop,
      panexSearch: false,
    });
    expect(stopDetails(stop({ saving: false, doneBytes: 0, totalBytes: 0 }), 'sliding')).toBe(
      'Pausing: finishing the level under way, which can’t be cut short; then the search is saved to disk for Continue.',
    );
    expect(
      stopDetails(stop({ saving: true, doneBytes: 1.25e9, totalBytes: 4.5e9 }), 'sliding'),
    ).toBe('Pausing: saving the search to disk for Continue, 1.3 GB of 4.5 GB written.');
    // paused by a save that carries it on
    expect(
      stopDetails(stop({ saving: true, doneBytes: 2e8, totalBytes: 4.5e9 }), 'sliding', true),
    ).toBe('Saving the search to disk, 200 MB of 4.5 GB written; then it carries on.');
    expect(stopDetails(stop({ saving: false, doneBytes: 0, totalBytes: 0 }), 'sliding', true)).toBe(
      'Finishing the level under way, which can’t be cut short; then the search is saved to disk and carries on.',
    );
    expect(stopDetails(stop(null), 'sliding')).toBe('Pausing: waiting for the search to stop.');
    expect(stopDetails({ ...stop(null), panexSearch: true }, 'stacking')).toBe(
      'Pausing: the search is saving itself for Continue.',
    );
    // an abort writes nothing
    expect(
      stopDetails(
        { ...stop({ saving: false, doneBytes: 0, totalBytes: 0 }), stopKind: 'abort' },
        'sliding',
      ),
    ).toBe('Aborting: finishing the level under way; nothing is saved.');
  });

  it('say what the solves went through as the original’s finished Activity line', () => {
    expect(savedDetails('sliding', 181_440, 31, 0)).toBe(
      'Scanned 181,440 arrangements. Searched 31 moves deep.',
    );
    expect(savedDetails('brick', 2_500_000, 0, 928)).toBe(
      'Scanned 2.5 million search steps. Tried to take apart 928 assemblies.',
    );
    expect(savedDetails('stacking', 12, 0, 0)).toBe('Scanned 12 states.');
    expect(savedDetails('stacking', 4_870_733_506, 5359, 0)).toBe(
      'Scanned 4.87 billion states. Search depth: 2,679',
    );
    expect(savedDetails('stacking', 0, 0, 0)).toBe('');
    expect(savedDetails('brick', 0, 0, 0)).toBe('');
  });

  it('say what a paused sliding solve went through as it said while it ran', () => {
    expect(savedDetails('sliding', 52_620_000_000, 31, 0, true)).toBe(
      '31 moves deep. Scanned 52.62 billion arrangements.',
    );
    expect(savedDetails('sliding', 5, 0, 0, true)).toBe(slidingDetails(5, 0));
    expect(savedDetails('sliding', 0, 0, 0, true)).toBe('');
  });

  it('name the solver of a search under way', () => {
    expect(searchActive('Complete (ShapeLogic)')).toBe(
      'Search active with the Complete (ShapeLogic) solver',
    );
    expect(searchActive('Sliding Puzzle Solver')).toBe(
      'Search active with the Sliding Puzzle Solver',
    );
  });
});

describe('a start/goal shape', () => {
  // a 3 by 2 tray: S2 starts at (0,0) and (1,0), its goal at (1,1) and (2,1)
  const tray: TrayReply = {
    number: 1,
    name: '',
    size: [3, 2, 1],
    starts: ['s2', 's2', null, null, null, 's3'],
    goals: [null, null, null, null, 's2', 's2'],
    error: null,
    overflow: null,
    floor: 6,
    placed: [
      {
        piece: 's2',
        goal: false,
        cells: [
          [0, 0, 0],
          [1, 0, 0],
        ],
      },
      { piece: 's3', goal: false, cells: [[2, 1, 0]] },
      {
        piece: 's2',
        goal: true,
        cells: [
          [1, 1, 0],
          [2, 1, 0],
        ],
      },
    ],
  };
  const shapes = [shape('s1', 'S1', 1), shape('s2', 'S2'), shape('s3', 'S3')];

  it('marks its cells in the pieces’ colors, the starts or the goals', () => {
    const starts = marksOf(tray, false, shapes);
    expect([...starts.keys()]).toEqual(['0,0,0', '1,0,0', '2,1,0']);
    expect(starts.get('0,0,0')).toEqual(viewColor(shapes[1], 1));
    expect([...marksOf(tray, true, shapes).keys()]).toEqual(['1,1,0', '2,1,0']);
    // a mark of a shape the snapshot does not have is left out
    expect(
      marksOf({ ...tray, starts: ['s9', null, null, null, null, null] }, false, shapes).size,
    ).toBe(0);
  });

  it('gives each copy’s cells on START and GOAL, as the engine split them', () => {
    expect(copiesOf(tray, false)).toEqual([
      {
        piece: 's2',
        cells: [
          [0, 0, 0],
          [1, 0, 0],
        ],
      },
      { piece: 's3', cells: [[2, 1, 0]] },
    ]);
    expect(copiesOf(tray, true)).toEqual([
      {
        piece: 's2',
        cells: [
          [1, 1, 0],
          [2, 1, 0],
        ],
      },
    ]);
    // two copies of one piece side by side are two entries
    const two: TrayReply = {
      ...tray,
      placed: [
        { piece: 's3', goal: false, cells: [[0, 0, 0]] },
        { piece: 's3', goal: false, cells: [[1, 0, 0]] },
      ],
    };
    expect(copiesOf(two, false).map((c) => c.piece)).toEqual(['s3', 's3']);
    // a tray of layers: the marks of every layer
    const deep = {
      ...tray,
      size: [1, 1, 3] as [number, number, number],
      starts: [null, 's2', 's2'],
      goals: [null, null, null],
    };
    expect([...marksOf(deep, false, shapes).keys()]).toEqual(['0,0,1', '0,0,2']);
  });

  it('has the colors, outline and validity as the original', () => {
    // a board with no color of its own takes the theme's board color
    setBoardColor('#c8c8c8');
    expect(chipColor(shapes[0], 0)).toEqual(boardColor());
    expect(viewColor(shapes[0], 0)).toEqual(fromHex('#c8c8c8'));
    setBoardColor('#383838');
    expect(viewColor(shapes[0], 0)).toEqual(fromHex('#383838'));
    // a board the user gave a color shows it
    const painted = { ...shapes[0], color: '#336699' };
    expect(chipColor(painted, 0)).toEqual(fromHex('#336699'));
    expect(viewColor(painted, 0)).toEqual(fromHex('#336699'));
    expect(outlineColor({ fits: true, there: true })).toBe('rgb(245,150,30)');
    expect(outlineColor({ fits: true, there: false })).toBe('rgb(60,210,80)');
    expect(outlineColor({ fits: false, there: false })).toBe('rgb(230,40,40)');
    expect(validity(null)).toEqual({
      text: 'Valid Start/Goal positions for pieces in Start and Goal of this board',
      valid: true,
    });
    expect(validity('S2 has 3 starts but the puzzle has 2 copies of it.')).toEqual({
      text: 'Invalid Start/Goal positions - S2 has 3 starts but the puzzle has 2 copies of it.',
      valid: false,
    });
  });

  it('is offered second by New, as the original’s grid selector', () => {
    const grids = ['bricks', 'prisms', 'spheres', 'rhombic', 'tetraOcta', 'sliding'] as const;
    expect([...grids].sort((a, b) => newOrder(a) - newOrder(b))).toEqual([
      'bricks',
      'sliding',
      'prisms',
      'spheres',
      'rhombic',
      'tetraOcta',
    ]);
  });
});

describe('the walls', () => {
  it('outline one cell with four sides a gap outside it and four posts', () => {
    const o = wallOutline(1, 1, () => true);
    expect(o.lines).toHaveLength(16);
    const g = WALL_GAP;
    // each corner of the cell (three walls around it) moves out one gap along both axes
    const want = [-g, -g, 1 + g, -g, -g, 1 + g, 1 + g, 1 + g];
    expect(o.posts).toHaveLength(want.length);
    o.posts.forEach((v, i) => {
      expect(v).toBeCloseTo(want[i] ?? NaN, 9);
    });
  });

  it('run straight past a wall cell and turn at an inner corner (an L of three cells)', () => {
    // cells (0,0), (1,0), (0,1) open; (1,1) a wall
    const open = new Set(['0,0', '1,0', '0,1']);
    const o = wallOutline(2, 2, (x, y) => open.has(`${String(x)},${String(y)}`));
    // eight sides: the L's outline cut at each grid corner
    expect(o.lines).toHaveLength(8 * 4);
    // the inner corner (1,1) has three wall cells around it: a post, moved one gap along each axis
    const posts: [number, number][] = [];
    for (let i = 0; i < o.posts.length; i += 2) {
      posts.push([o.posts[i] ?? 0, o.posts[i + 1] ?? 0]);
    }
    expect(posts).toHaveLength(6);
    expect(
      posts.some(
        ([x, y]) => Math.abs(x - (1 + WALL_GAP)) < 1e-9 && Math.abs(y - (1 + WALL_GAP)) < 1e-9,
      ),
    ).toBe(true);
  });

  it('stand at the floor’s bottom and top, the posts between, centerd on the tray', () => {
    const o = wallOutline(1, 1, () => true);
    const s = wallSegments(o, 1, 1, 1);
    // 4 sides twice and 4 posts, two points each
    expect(s.length).toBe((4 * 2 + 4) * 6);
    const zs = new Set<number>();
    for (let i = 2; i < s.length; i += 3) {
      zs.add(s[i] ?? NaN);
    }
    expect([...zs].sort()).toEqual([-0.5, 0.5]);
  });
});
