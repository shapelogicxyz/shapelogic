// SPDX-License-Identifier: GPL-3.0-or-later
//
// A challenge's goal as a small static picture (docs/CHALLENGE-PLAN.md,
// stage 7): the /challenge/ page's cards draw it as inline SVG when the
// site is built (site/src/pages/challenge/index.astro). The board's floor,
// then every piece on its goal (the larger first, so a piece shows in the
// pocket of the block it sits in), in the colors the app gives the copies,
// each outlined and named by the first word of its name. y is up, as the
// play page's board draws it (renderer/play/board.ts). Copies of a shape
// take its goals in order. A piece with no goal is left out. The floor's
// fill is the page's (`class="floor"`). Platform-free: the site's build
// and Node's tests import it.

import type { ProblemSnapshot, Xy } from './snapshot.ts';

/** A cell's side in the picture's units. */
const CELL = 10;

const escapeXml = (text: string): string =>
  text.replace(/[<>&"']/g, (c) => `&#${String(c.charCodeAt(0))};`);

// whether a color is light: dark text reads on it
function isLight(hex: string): boolean {
  const n = Number.parseInt(hex.slice(1), 16);
  const [r, g, b] = [(n >> 16) & 255, (n >> 8) & 255, n & 255];
  return 0.2126 * r + 0.7152 * g + 0.0722 * b > 140;
}

/**
 * Cells as one path of filled rectangles, a run of cells in a row each,
 * in the picture's units (`height`: the board's rows, for y up).
 */
function fillPath(cells: readonly Xy[], height: number): string {
  const rows = new Map<number, number[]>();
  for (const [x, y] of cells) {
    rows.set(y, [...(rows.get(y) ?? []), x]);
  }
  let d = '';
  for (const [y, xs] of [...rows.entries()].sort((a, b) => a[0] - b[0])) {
    xs.sort((a, b) => a - b);
    for (let i = 0; i < xs.length;) {
      let j = i;
      while (j + 1 < xs.length && xs[j + 1] === (xs[j] ?? 0) + 1) {
        j++;
      }
      const x0 = xs[i] ?? 0;
      const w = ((xs[j] ?? 0) - x0 + 1) * CELL;
      d += `M${String(x0 * CELL)} ${String((height - 1 - y) * CELL)}h${String(w)}v${String(CELL)}h${String(-w)}z`;
      i = j + 1;
    }
  }
  return d;
}

/** The edges of cells that no other of the cells shares: their outline, as one path. */
function outlinePath(cells: readonly Xy[], height: number): string {
  const has = new Set(cells.map(([x, y]) => `${String(x)},${String(y)}`));
  const at = (x: number, y: number): boolean => has.has(`${String(x)},${String(y)}`);
  let d = '';
  for (const [x, y] of cells) {
    const left = x * CELL;
    const top = (height - 1 - y) * CELL;
    if (!at(x, y + 1)) {
      d += `M${String(left)} ${String(top)}h${String(CELL)}`;
    }
    if (!at(x, y - 1)) {
      d += `M${String(left)} ${String(top + CELL)}h${String(CELL)}`;
    }
    if (!at(x - 1, y)) {
      d += `M${String(left)} ${String(top)}v${String(CELL)}`;
    }
    if (!at(x + 1, y)) {
      d += `M${String(left + CELL)} ${String(top)}v${String(CELL)}`;
    }
  }
  return d;
}

/**
 * Where a piece's name goes, in the picture's units, and its size: the
 * middle of a piece that fills its box; else (a cup, whose pockets hold
 * other pieces) the middle of its lowest row on the screen.
 */
function labelAt(cells: readonly Xy[], height: number): { x: number; y: number; size: number } {
  const xs = cells.map((c) => c[0]);
  const ys = cells.map((c) => c[1]);
  const [x0, x1, y0, y1] = [Math.min(...xs), Math.max(...xs), Math.min(...ys), Math.max(...ys)];
  const cx = ((x0 + x1 + 1) / 2) * CELL;
  if (cells.length === (x1 - x0 + 1) * (y1 - y0 + 1)) {
    const size = Math.min(x1 - x0 + 1, y1 - y0 + 1) * CELL * 0.45;
    return { x: cx, y: (height - (y0 + y1 + 1) / 2) * CELL, size };
  }
  return { x: cx, y: (height - y0 - 0.5) * CELL, size: CELL * 0.8 };
}

/** The goal of a problem as an SVG picture; `label` is its accessible name. */
export function goalPicture(problem: ProblemSnapshot, label: string): string {
  const [width, height] = problem.size;
  // each piece on its goal: copies take the shape's goals in order
  const placed: { cells: Xy[]; color: string; name: string }[] = [];
  for (const g of problem.goals) {
    g.pieces.forEach((pi, k) => {
      const piece = problem.pieces[pi];
      const at = g.at[k];
      if (piece !== undefined && at !== undefined) {
        placed.push({
          cells: piece.cells.map((c): Xy => [at[0] + c[0], at[1] + c[1]]),
          color: piece.color,
          name: piece.name.split(' ')[0] ?? '',
        });
      }
    });
  }
  placed.sort((a, b) => b.cells.length - a.cells.length);
  const parts = [
    `<svg xmlns="http://www.w3.org/2000/svg" class="ch-goal" viewBox="0 0 ${String(width * CELL)} ${String(height * CELL)}" role="img" aria-label="${escapeXml(label)}">`,
    `<path class="floor" d="${fillPath(problem.floor, height)}"/>`,
  ];
  for (const p of placed) {
    parts.push(
      `<path fill="${escapeXml(p.color)}" d="${fillPath(p.cells, height)}"/>`,
      `<path fill="none" stroke="#000" stroke-opacity=".45" stroke-width="1" d="${outlinePath(p.cells, height)}"/>`,
    );
  }
  for (const p of placed) {
    if (p.name === '') {
      continue;
    }
    const { x, y, size } = labelAt(p.cells, height);
    parts.push(
      `<text x="${String(x)}" y="${String(y)}" font-size="${String(Math.round(size * 10) / 10)}" fill="${isLight(p.color) ? '#111' : '#fff'}" text-anchor="middle" dominant-baseline="central" font-family="system-ui, sans-serif" font-weight="600">${escapeXml(p.name)}</text>`,
    );
  }
  parts.push('</svg>');
  return parts.join('');
}
