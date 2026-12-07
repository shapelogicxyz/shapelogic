// SPDX-License-Identifier: GPL-3.0-or-later
//
// A Tilted Square puzzle in the front end (decision 0045): the words for a
// tray, the map from the board's grid to the tray's frame, the tray's
// picture, File ▸ New's order, the piece colors around the board, the
// Solver's Pieces may be turned over, and its other tilts (decision 0056):
// the switch, the tabs' labels and states, the words of another tilt's
// card and of the Run section, the try's record, the pager with a tilt.

import { describe, expect, it } from 'vitest';

import { LIMITS } from '../../../src/engine/api.generated.ts';
import type { OtherTilt, Tray } from '../../../src/engine/api.generated.ts';
import type { EngineApi } from '../../../src/engine/client-types.ts';
import { SolutionPager } from '../../../src/renderer/solver/pager.ts';
import { BOXES } from '../../../src/renderer/solver/boxes.ts';
import { boxesShown } from '../../../src/renderer/solver/settings.ts';
import {
  sameTilt,
  tiltEmptyText,
  tiltFoot,
  tiltLabel,
  tiltName,
  tiltProgress,
  tiltTabs,
  tiltsIdleText,
  tiltsRunText,
} from '../../../src/renderer/state/other-tilts.ts';
import { Solves } from '../../../src/renderer/state/solves.ts';
import { newOrder } from '../../../src/renderer/shell/files-order.ts';
import { chipColor, setBoardCount, shapeColor } from '../../../src/renderer/shell/piece-colors.ts';
import {
  DEFAULT_LIMITS,
  DEFAULT_OPTIONS,
  readOptions,
  solveOptions,
  writeOptions,
} from '../../../src/renderer/solver/settings.ts';
import {
  SHIFT_MAX,
  TRAY_MAX,
  boardToTray,
  cellState,
  isTiltBoard,
  isTilted,
  parseAllowance,
  sizeText,
  slopeText,
  squareOf,
  trayFacts,
  trayPicture,
  unfitIds,
  unfitNote,
} from '../../../src/renderer/state/tilted.ts';
import {
  checkerBlocks,
  prismEdges,
  prismTriangles,
  wholeSquares,
} from '../../../src/renderer/view3d/tray3d.ts';

/** A 2 by 2 tray turned 45° (1 down, 1 over), as the engine would send it. */
function diamond(): Tray {
  const r = Math.SQRT1_2;
  // the tray's corner (0, 0) at board point (1, 0.5); its x edge along (r, -r), its y edge along (r, r)
  const c0: [number, number] = [1, 0.5];
  return {
    width: 2,
    height: 2,
    over: 1,
    down: 1,
    allowance: 0,
    placement: 'best',
    shiftX: 0,
    shiftY: 0,
    walls: [[1, 0]],
    degrees: 45,
    whole: 1,
    cut: 2,
    box: [3, 2],
    cells: 'cwcooo',
    corners: [
      c0,
      [c0[0] + 2 * r, c0[1] - 2 * r],
      [c0[0] + 4 * r, c0[1]],
      [c0[0] + 2 * r, c0[1] + 2 * r],
    ],
    wallPolygons: [],
  };
}

/**
 * A straight 3 by 2 tray (3 wide, 2 high) with a wall at (2, 1), as the
 * engine would send it: the board is the tray, cell for cell.
 */
function lying(): Tray {
  return {
    width: 3,
    height: 2,
    over: 1,
    down: 0,
    allowance: 0,
    placement: 'best',
    shiftX: 0,
    shiftY: 0,
    walls: [[2, 1]],
    degrees: 0,
    whole: 5,
    cut: 1,
    box: [3, 2],
    cells: 'wwwwwc',
    corners: [
      [0, 0],
      [3, 0],
      [3, 2],
      [0, 2],
    ],
    wallPolygons: [
      [
        [2, 1],
        [3, 1],
        [3, 2],
        [2, 2],
      ],
    ],
  };
}

describe('a tilted tray in words', () => {
  it('names the slope, the angle and what the tray gives', () => {
    expect(slopeText(1, 2)).toBe('1 down, 2 over');
    expect(slopeText(0, 1)).toBe('straight');
    expect(sizeText(8, 6)).toBe('8 by 6');
    expect(trayFacts({ width: 8, height: 8, whole: 45, degrees: 26.565051, walls: [] })).toEqual([
      'Tray: 8 by 8',
      'Whole cells: 45',
      'Tilt angle: 26.57°',
    ]);
    expect(trayFacts({ width: 8, height: 6, whole: 1, degrees: 45, walls: [[0, 0]] })).toEqual([
      'Tray: 8 by 6',
      'Whole cells: 1',
      'Tilt angle: 45.00°',
      'Walls: 1',
    ]);
  });

  it('reads the fields, refusing what the engine would', () => {
    expect(parseAllowance('0.05')).toBe(0.05);
    expect(parseAllowance('0,025')).toBe(0.025);
    expect(parseAllowance('0')).toBe(0);
    expect(parseAllowance(String(LIMITS.tray.allowance))).toBe(LIMITS.tray.allowance);
    expect(parseAllowance('0.3')).toBeNull();
    expect(parseAllowance('-1')).toBeNull();
    expect(parseAllowance('')).toBeNull();
    expect(parseAllowance('a')).toBeNull();
    expect(TRAY_MAX).toBe(LIMITS.tray.side);
    expect(SHIFT_MAX).toBe(LIMITS.tray.shift);
    expect(squareOf('3,7')).toEqual([3, 7]);
    expect(squareOf('3')).toBeNull();
    expect(squareOf(undefined)).toBeNull();
  });

  it('knows a tilted puzzle and its board', () => {
    expect(isTilted(null)).toBe(false);
    expect(isTiltBoard({ board: true })).toBe(true);
    expect(isTiltBoard({ board: false })).toBe(false);
    expect(isTiltBoard(undefined)).toBe(false);
  });
});

describe('the tray in its own frame', () => {
  it('maps the board grid onto the tray: its corners onto the tray corners', () => {
    const t = diamond();
    const toTray = boardToTray(t);
    const near = (p: readonly [number, number], q: [number, number]): void => {
      expect(p[0]).toBeCloseTo(q[0], 9);
      expect(p[1]).toBeCloseTo(q[1], 9);
    };
    near(toTray(t.corners[0]), [0, 0]);
    near(toTray(t.corners[1]), [2, 0]);
    near(toTray(t.corners[2]), [2, 2]);
    near(toTray(t.corners[3]), [0, 2]);
  });

  it('maps a rectangular tray by its width and its height', () => {
    // 3 wide and 5 high, turned 1 down 2 over: its x edge along (2, -1) / √5 in the board's grid
    const h = Math.sqrt(5);
    const c0: [number, number] = [0.3, 1.7];
    const ex = [2 / h, -1 / h] as const;
    const ey = [1 / h, 2 / h] as const;
    const at = (u: number, v: number): [number, number] => [
      c0[0] + u * ex[0] + v * ey[0],
      c0[1] + u * ex[1] + v * ey[1],
    ];
    const toTray = boardToTray({
      width: 3,
      height: 5,
      corners: [at(0, 0), at(3, 0), at(3, 5), at(0, 5)],
    });
    for (const [u, v] of [
      [0, 0],
      [3, 0],
      [3, 5],
      [0, 5],
      [1.25, 4.5],
    ] as const) {
      const p = toTray(at(u, v));
      expect(p[0]).toBeCloseTo(u, 9);
      expect(p[1]).toBeCloseTo(v, 9);
    }
  });

  it('reads the board cells row by row from the bottom', () => {
    const t = diamond();
    expect(cellState(t, 0, 0)).toBe('c');
    expect(cellState(t, 1, 0)).toBe('w');
    expect(cellState(t, 0, 1)).toBe('o');
    expect(cellState(t, 3, 0)).toBe('o');
    expect(cellState(t, -1, 0)).toBe('o');
  });

  it('draws both views alike, the turned cells under the squares, and names which stands out', () => {
    const t = diamond();
    for (const view of ['tray', 'cells'] as const) {
      const svg = trayPicture(t, { px: 100, view, id: 'c1', editable: true });
      expect(svg).toContain(`class="tpic tp-${view}"`);
      // the squares to click, the wall among them
      expect(svg.match(/data-sq="/g)?.length).toBe(4);
      expect(svg).toContain('class="tp-sq wall" data-sq="1,0"');
      // the turned cells, clipped to the tray, with the wall over them
      expect(svg.match(/tp-whole/g)?.length).toBe(1);
      expect(svg.match(/tp-cut/g)?.length).toBe(2);
      expect(svg.match(/class="tp-wall wall"/g)?.length).toBe(1);
      expect(svg).toContain('clip-path="url(#c1)"');
      // the squares drawn after the cells, so they take the pointer
      expect(svg.indexOf('tp-sq')).toBeGreaterThan(svg.indexOf('tp-whole'));
    }
    // without hit targets (the New dialog's example)
    expect(trayPicture(t, { px: 100, view: 'cells', id: 'c2' })).not.toContain('data-sq');
    // a square tray's picture is square: px and the margin on each side
    expect(trayPicture(t, { px: 100, view: 'cells', id: 'c3', margin: 5 })).toContain(
      'viewBox="0 0 110 110" width="110" height="110"',
    );
  });

  it('draws a rectangular tray as a rectangle, its longer side px long', () => {
    const t = lying();
    const svg = trayPicture(t, { px: 150, view: 'tray', id: 'r1', margin: 5, editable: true });
    // 3 by 2 squares of 50 pixels, and the margin
    expect(svg).toContain('viewBox="0 0 160 110" width="160" height="110"');
    expect(svg).toContain('data-size="3x2"');
    // the floor, the clip and the outline are the tray's rectangle
    const rect = 'x="5.00" y="5.00" width="150.00" height="100.00"';
    expect(svg).toContain(`<rect class="tp-floor" ${rect}/>`);
    expect(svg).toContain(`<clipPath id="r1"><rect ${rect}/></clipPath>`);
    expect(svg).toContain(`<rect class="tp-edge" ${rect}/>`);
    // a square a tray square, y up: (0, 0) at the bottom left, the wall (2, 1) at the top right
    expect(svg.match(/data-sq="/g)?.length).toBe(6);
    expect(svg).toContain(
      '<rect class="tp-sq" data-sq="0,0" x="5.00" y="55.00" width="50.00" height="50.00"/>',
    );
    expect(svg).toContain(
      '<rect class="tp-sq wall" data-sq="2,1" x="105.00" y="5.00" width="50.00" height="50.00"/>',
    );
    // the cells: five whole, the one under the wall cut
    expect(svg.match(/tp-whole/g)?.length).toBe(5);
    expect(svg.match(/tp-cut/g)?.length).toBe(1);
    expect(svg).toContain(
      '<polygon class="tp-cut" points="105.00,55.00 155.00,55.00 155.00,5.00 105.00,5.00"/>',
    );

    // higher than wide: px is the height
    const upright: Tray = {
      ...t,
      width: 2,
      height: 3,
      walls: [],
      box: [2, 3],
      cells: 'wwwwww',
      corners: [
        [0, 0],
        [2, 0],
        [2, 3],
        [0, 3],
      ],
      wallPolygons: [],
    };
    const tall = trayPicture(upright, { px: 150, view: 'cells', id: 'r2', margin: 5 });
    expect(tall).toContain('viewBox="0 0 110 160" width="110" height="160"');
    expect(tall).toContain('data-size="2x3"');
    expect(tall).toContain(
      '<rect class="tp-edge" x="5.00" y="5.00" width="100.00" height="150.00"/>',
    );
  });
});

describe('File ▸ New', () => {
  it('lists Tilted Square after Stacking', () => {
    const kinds = ['cairo', 'tilted', 'bricks', 'stacking', 'sliding', 'prisms'] as const;
    expect([...kinds].sort((a, b) => newOrder(a) - newOrder(b)).slice(0, 4)).toEqual([
      'bricks',
      'sliding',
      'stacking',
      'tilted',
    ]);
  });
});

describe('the colors around the board', () => {
  it('give the board the board color and the pieces the colors from the first', () => {
    setBoardCount(1);
    try {
      expect(chipColor({ color: null, board: true }, 0)).toEqual(
        chipColor({ color: null, startGoal: 1 }, 0),
      );
      expect(chipColor({ color: null }, 1)).toEqual(shapeColor(null, 1));
      setBoardCount(0);
      const plain = shapeColor(null, 0);
      setBoardCount(1);
      expect(shapeColor(null, 1)).toEqual(plain);
    } finally {
      setBoardCount(0);
    }
  });
});

describe('Pieces may be turned over', () => {
  it('is on unless a problem stored it off', () => {
    expect(DEFAULT_OPTIONS.flipPieces).toBe(true);
    expect(readOptions({}).flipPieces).toBe(true);
    expect(readOptions({ flipPieces: false }).flipPieces).toBe(false);
  });

  it('is stored only for a tilted puzzle’s problem', () => {
    const off = { ...DEFAULT_OPTIONS, flipPieces: false };
    expect(writeOptions(off, {}, 'brick', true).flipPieces).toBe(false);
    expect(writeOptions(off, {}, 'brick').flipPieces).toBeUndefined();
  });

  it('reaches the solve only when off', () => {
    expect(solveOptions(DEFAULT_OPTIONS, DEFAULT_LIMITS).flipPieces).toBeUndefined();
    expect(solveOptions({ ...DEFAULT_OPTIONS, flipPieces: false }, DEFAULT_LIMITS).flipPieces).toBe(
      false,
    );
  });
});

describe('the tray in 3D', () => {
  const square: [number, number][] = [
    [0, 0],
    [1, 0],
    [1, 1],
    [0, 1],
  ];
  it('makes each wall square a block: 12 triangles, 12 edges', () => {
    const tri = prismTriangles([square, square], 0, 1);
    // two blocks, 12 triangles each, 3 corners of 3 numbers
    expect(tri.length).toBe(2 * 12 * 9);
    expect(prismEdges([square], 0, 1).length).toBe(12 * 6);
    // from z0 to z1, moved by the offset
    const moved = prismTriangles([square], 0, 1, [10, 20, -0.5]);
    const zs = [...moved].filter((_, i) => i % 3 === 2);
    expect(Math.min(...zs)).toBe(-0.5);
    expect(Math.max(...zs)).toBe(0.5);
    const xs = [...moved].filter((_, i) => i % 3 === 0);
    expect(Math.min(...xs)).toBe(10);
    expect(Math.max(...xs)).toBe(11);
  });

  it('leaves out what is not four-sided', () => {
    expect(prismTriangles([square.slice(0, 3)], 0, 1).length).toBe(0);
    expect(prismEdges([square.slice(0, 3)], 0, 1).length).toBe(0);
  });

  it('draws the board as its whole cells, blocks in a checker of two colors', () => {
    const t = { box: [3, 2] as [number, number], cells: 'wwcwoo' };
    const sq = wholeSquares(t);
    // the whole cells (0,0), (1,0) and (0,1); cut and outside cells left out
    expect(sq.map((s) => s.quad[0])).toEqual([
      [0, 0],
      [1, 0],
      [0, 1],
    ]);
    expect(sq.map((s) => s.tone)).toEqual([0, 1, 1]);
    const b = checkerBlocks(t, 0, 1, ['#1919f3', '#62e03e']);
    expect(b.positions.length).toBe(3 * 12 * 9);
    expect(b.colors.length).toBe(b.positions.length);
    // the top faces (the second six corners of a block) in the two colors, unshaded
    const top = (i: number): number[] => [
      ...b.colors.slice((i * 36 + 6) * 3, (i * 36 + 6) * 3 + 3),
    ];
    expect(top(1)).toEqual(top(2));
    expect(top(0)).not.toEqual(top(1));
  });
});

describe('the pieces a tray change leaves off the board', () => {
  const shapes = [
    { id: 'b', label: 'B', fits: true },
    { id: 'p1', label: 'S1', fits: false },
    { id: 'p2', label: 'S2', fits: false },
    { id: 'p3', label: 'S3', fits: false },
  ];
  it('names those that fitted before', () => {
    expect([...unfitIds(shapes)]).toEqual(['p1', 'p2', 'p3']);
    expect(unfitNote(new Set(['p1', 'p2', 'p3']), shapes)).toBeNull();
    expect(unfitNote(new Set(['p1', 'p2']), shapes)).toBe(
      'S3 no longer fits the board: no place has every cell on a whole cell',
    );
    expect(unfitNote(new Set(), shapes)).toBe(
      'S1, S2 and S3 no longer fit the board: no place has every cell on a whole cell',
    );
    expect(unfitNote(new Set(['p1']), shapes)).toBe(
      'S2 and S3 no longer fit the board: no place has every cell on a whole cell',
    );
  });
});

/** One of the other tilts as the engine sends it. */
const tilt = (o: Partial<OtherTilt> & Pick<OtherTilt, 'down' | 'over'>): OtherTilt => ({
  degrees: (Math.atan2(o.down, o.over) * 180) / Math.PI,
  state: 'finished',
  assemblies: 0,
  atLeast: false,
  boards: 1,
  tried: 1,
  ...o,
});

/** Triple Play's tray at 1 down 3 over: its six other tilts, every one tried. */
const SIX: OtherTilt[] = [
  tilt({ down: 0, over: 1, boards: 1, tried: 1 }),
  tilt({ down: 1, over: 1, boards: 3, tried: 3 }),
  tilt({ down: 1, over: 2, boards: 4, tried: 4 }),
  tilt({ down: 1, over: 4, boards: 9, tried: 9 }),
  tilt({ down: 1, over: 5, boards: 10, tried: 10 }),
  tilt({ down: 1, over: 6, boards: 12, tried: 12 }),
];

describe('Also try other tilts', () => {
  it('is on unless a problem stored it off, shown and stored for a tilted puzzle only', () => {
    expect(DEFAULT_OPTIONS.otherTilts).toBe(true);
    expect(readOptions({}).otherTilts).toBe(true);
    expect(readOptions({ otherTilts: false }).otherTilts).toBe(false);
    const off = { ...DEFAULT_OPTIONS, otherTilts: false };
    expect(writeOptions(off, {}, 'brick', true).otherTilts).toBe(false);
    expect(writeOptions(off, {}, 'brick').otherTilts).toBeUndefined();
    // under Pieces may be turned over, on the tilted card only
    const shown = boxesShown('tilted', 'options');
    expect(shown.indexOf('otherTilts')).toBe(shown.indexOf('flipPieces') + 1);
    expect(boxesShown('brick', 'options')).not.toContain('otherTilts');
    expect(BOXES.find((b) => b.name === 'otherTilts')?.setting).toBe(false);
  });

  it('never reaches the solve: the engine reads the stored setting', () => {
    expect(
      'otherTilts' in solveOptions({ ...DEFAULT_OPTIONS, otherTilts: false }, DEFAULT_LIMITS),
    ).toBe(false);
  });
});

describe('the other tilts in words', () => {
  it('names a tilt short and in words', () => {
    expect(tiltLabel(0, 1)).toBe('Straight');
    expect(tiltLabel(1, 3)).toBe('1:3');
    expect(tiltLabel(2, 3)).toBe('2:3');
    expect(tiltName(0, 1)).toBe('straight');
    expect(tiltName(1, 2)).toBe('1 down 2 over');
    expect(sameTilt({ down: 1, over: 2 }, { down: 1, over: 2 })).toBe(true);
    expect(sameTilt({ down: 1, over: 2 }, null)).toBe(false);
    expect(sameTilt(null, null)).toBe(true);
  });

  it('labels the tabs: the own tilt first with the solve’s count, then six zeros', () => {
    const tabs = tiltTabs({ down: 1, over: 3, degrees: 18.43, assemblies: 2 }, SIX);
    expect(tabs.map((t) => `${t.label} · ${t.count}`)).toEqual([
      '1:3 · 2',
      'Straight · 0',
      '1:1 · 0',
      '1:2 · 0',
      '1:4 · 0',
      '1:5 · 0',
      '1:6 · 0',
    ]);
    expect(tabs[0]).toMatchObject({ key: 'own', own: true, has: true, state: 'own' });
    expect(tabs[0]?.title).toBe(
      '1 down 3 over (18.43°), this tray’s placement: 2 assemblies as the solve counts them',
    );
    // the zeros are plain, the angle in the title; and they count arrangements
    expect(tabs[3]).toMatchObject({ key: '1:2', has: false, state: 'finished' });
    expect(tabs[3]?.title).toBe(
      '1 down 2 over (26.57°), every placement of the grid: 0 assemblies, each arrangement of the pieces once; 4 boards tried',
    );
    // an unsolved problem: a dash on its own tab
    expect(tiltTabs({ down: 1, over: 3, degrees: 18.43, assemblies: null }, [])[0]?.count).toBe(
      '–',
    );
  });

  it('shows each state: a dash not tried, progress under way, at least when stopped or at the limit', () => {
    const tabs = tiltTabs(
      { down: 1, over: 2, degrees: 26.57, assemblies: 0 },
      [
        tilt({ down: 0, over: 1, assemblies: 99363, atLeast: true, boards: 1, tried: 0 }),
        tilt({ down: 1, over: 3, assemblies: 1, boards: 6, tried: 6 }),
        tilt({ down: 1, over: 4, state: 'running', boards: 6, tried: 2 }),
        tilt({ down: 1, over: 5, state: 'stopped', assemblies: 3, boards: 10, tried: 4 }),
        tilt({ down: 1, over: 6, state: 'waiting', boards: 0, tried: 0 }),
      ],
      0.5,
    );
    expect(tabs.map((t) => t.count)).toEqual(['0', '≥ 99,363', '1', '41%', '≥ 3', '–']);
    expect(tabs.map((t) => t.has)).toEqual([false, true, true, false, true, false]);
    expect(tabs[3]?.progress).toBeCloseTo(2.5 / 6);
    expect(tabs[3]?.title).toBe('1 down 4 over (14.04°): trying board 3 of 6');
    expect(tabs[4]?.title).toBe(
      '1 down 5 over (11.31°): stopped, 4 of 10 boards tried; at least 3 assemblies',
    );
    expect(tabs[5]?.title).toBe('1 down 6 over (9.46°): not tried yet');
    expect(tiltProgress(tilt({ down: 1, over: 4, state: 'running', boards: 0, tried: 0 }), 1)).toBe(
      0,
    );
  });

  it('says plainly why another tilt lists nothing, and what its list holds', () => {
    expect(tiltEmptyText(tilt({ down: 1, over: 2, boards: 4, tried: 4 }))).toEqual({
      head: 'No assemblies at 1 down 2 over',
      body: 'The pieces fit no placement of the grid at this tilt.',
    });
    expect(tiltEmptyText(tilt({ down: 1, over: 2, state: 'waiting' })).head).toBe(
      'Not tried at 1 down 2 over yet',
    );
    expect(
      tiltEmptyText(tilt({ down: 1, over: 2, state: 'running', boards: 6, tried: 2 })),
    ).toEqual({
      head: 'Trying 1 down 2 over…',
      body: 'Board 3 of 6: the assemblies appear here when the tilt is through.',
    });
    expect(
      tiltEmptyText(tilt({ down: 0, over: 1, state: 'stopped', boards: 6, tried: 2 })).head,
    ).toBe('Stopped with the grid straight');
    expect(tiltFoot(tilt({ down: 1, over: 3, assemblies: 2, boards: 6, tried: 6 }), 2)).toBe(
      '2 assemblies · 6 boards tried',
    );
    expect(
      tiltFoot(
        tilt({ down: 0, over: 1, assemblies: 99363, atLeast: true, boards: 1, tried: 0 }),
        100,
      ),
    ).toBe('at least 99,363 assemblies · 100 kept · 0 of 1 board tried');
  });

  it('tells the try in the Run section, and offers it where tilts are not tried', () => {
    expect(
      tiltsRunText([
        tilt({ down: 0, over: 1 }),
        tilt({ down: 1, over: 4, state: 'running', boards: 6, tried: 2 }),
      ]),
    ).toBe('Other tilts: 1:4, board 3 of 6');
    expect(tiltsRunText([tilt({ down: 0, over: 1, state: 'waiting' })])).toBe(
      'Other tilts: starting…',
    );
    expect(tiltsIdleText(SIX)).toBeNull();
    expect(tiltsIdleText([])).toBeNull();
    expect(tiltsIdleText(SIX.map((t) => ({ ...t, state: 'waiting' as const })))).toEqual({
      text: 'Other tilts not tried',
      untried: 6,
    });
    expect(
      tiltsIdleText([
        ...SIX.slice(0, 4),
        tilt({ down: 1, over: 5, state: 'stopped', boards: 10, tried: 3 }),
        tilt({ down: 1, over: 6, state: 'waiting', boards: 0, tried: 0 }),
      ]),
    ).toEqual({ text: 'Other tilts: 4 of 6 tried, the try stopped', untried: 2 });
  });
});

describe('the try of the other tilts as its events tell it', () => {
  /** Events made up for the solve records. */
  function eventBus(): { on: EngineApi['on']; emit: (event: string, params: unknown) => void } {
    const handlers = new Map<string, ((p: unknown) => void)[]>();
    return {
      on: ((event: string, h: (p: unknown) => void) => {
        handlers.set(event, [...(handlers.get(event) ?? []), h]);
        return () => undefined;
      }) as EngineApi['on'],
      emit: (event, params) => {
        for (const h of handlers.get(event) ?? []) {
          h(params);
        }
      },
    };
  }
  const told = (tilts: OtherTilt[], o: object = {}): object => ({
    problem: 'p1',
    total: tilts.length,
    done: 0,
    current: 0.25,
    stopped: false,
    failure: null,
    tilts,
    ...o,
  });

  it('is under way from its progress to its end, and a new run drops it', () => {
    const bus = eventBus();
    const s = new Solves(bus);
    const kinds: string[] = [];
    s.subscribe((c) => kinds.push(c.kind));
    expect(s.get('p1').tilts).toBeNull();
    bus.emit('tray.tiltsProgress', told(SIX));
    expect(s.get('p1').tilts).toMatchObject({ active: true, current: 0.25 });
    bus.emit('tray.tiltsEnded', told(SIX, { stopped: true }));
    expect(s.get('p1').tilts).toMatchObject({ active: false, stopped: true });
    expect(kinds).toEqual(['tilts', 'tilts']);
    // one this client started is under way at once, its end always told
    s.tiltsStarting('p1');
    expect(s.get('p1').tilts?.active).toBe(true);
    bus.emit('solve.state', { problem: 'p1', state: 'assembling' });
    expect(s.get('p1').tilts).toBeNull();
  });
});

describe('a tilt’s assemblies paged', () => {
  it('asks solution.page with the tilt, sorted by the found order or the pieces only', async () => {
    const asked: unknown[] = [];
    const engine = {
      call: (method: string, params: unknown) => {
        asked.push([method, params]);
        return Promise.resolve({
          total: 1,
          disassembled: 0,
          offset: 0,
          solutionsVersion: 3,
          rows: [],
        });
      },
    } as unknown as Pick<EngineApi, 'call'>;
    const pager = new SolutionPager(engine, 'p1', 'moves', true, { down: 1, over: 3 });
    expect(pager.sortBy).toBe('list');
    pager.want(0, 10);
    await Promise.resolve();
    expect(asked[0]).toEqual([
      'solution.page',
      {
        problem: 'p1',
        tilt: { down: 1, over: 3 },
        sortBy: 'list',
        descending: true,
        offset: 0,
        limit: 100,
      },
    ]);
    // the problem's own: no tilt
    new SolutionPager(engine, 'p1', 'moves', false).want(0, 10);
    expect(asked[1]).toEqual([
      'solution.page',
      { problem: 'p1', sortBy: 'moves', descending: false, offset: 0, limit: 100 },
    ]);
  });
});
