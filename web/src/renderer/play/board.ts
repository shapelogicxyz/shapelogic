// SPDX-License-Identifier: GPL-3.0-or-later
//
// The board of the Play workspace (decision 0039): a sliding problem's
// board seen from above as an SVG drawing, one layer at a time, y up as
// the 2D grids draw it. The floor's tiles in the board's chequer
// (entities/grid2d.ts's tray), corridors dashed, walls left out; each goal
// as an outline in its piece's color; each piece one group that moves
// whole, with its name and its picture (decision 0038) as the 2D grid
// draws them. A piece is dragged with the pointer: when the drag begins
// the host asks the engine where one move can take it, and the piece then
// follows the pointer over those places (follow.ts), so the page works
// out no move of its own. A move made again (Undo, Redo, the playback) is
// drawn along its route. A drag straight past the last stop pushes the row
// ahead when the host answers `pushes` (sliding.playPush; on the challenge
// page the rules' port of it): the pieces are drawn where the engine's moves for
// the length nearest the pointer take them, with a badge, and let go there
// the moves are handed to the host.

import './board.css';
import type { BorderMaterial, ShapeImage } from '../../engine/api.generated.ts';
import { esc } from '../shell/dom.ts';
import { compose, pictureToCells } from '../shell/picture-math.ts';
import type { Affine } from '../shell/picture-math.ts';
import { boardColor, contrast, dark, hex, light } from '../shell/piece-colors.ts';
import type { Rgb3 } from '../shell/piece-colors.ts';
import { isDarkTheme } from '../shell/dark-theme.ts';
import { borderColor, borderImage } from '../shell/tray-border.ts';
import type { BorderTitle } from '../shell/tray-border.ts';
import {
  aim,
  alongRoute,
  follow,
  groupFor,
  pushAim,
  pushAt,
  pushDrawn,
  pushesOn,
  pushText,
  routeLength,
  slide,
  stopsIn,
  straightRun,
} from './follow.ts';
import type { Has } from './follow.ts';
import type { Cell, Move } from './game.ts';
import { roundedOutline } from './outline.ts';
import type { Square } from './outline.ts';
import { BoardShell, translate } from './board-shell.ts';
import { boardRoom, insetBoard } from './room.ts';
import type { BoardRoom } from './room.ts';

/** A piece as the board draws it. */
export interface BoardPiece {
  /** The cells it fills, from its lowest corner. */
  cells: Cell[];
  /** That corner in the shape's own grid (its picture's box is in those cells). */
  origin: Cell;
  color: Rgb3;
  /** The piece's name, written on it; '' for none. */
  name: string;
  /** Its picture, once decoded. */
  picture: { image: ShapeImage; dataUrl: string; width: number; height: number } | null;
}

/** A tray's border: its outer corners, its surface, its own color and its picture (once decoded). */
export interface BoardBorder {
  round: boolean;
  material: BorderMaterial;
  /** Its own color; null: the tray's (the wood's with the wood material). */
  color: Rgb3 | null;
  /** 0 for a thin rim, else the rim's width in voxels. */
  thickness: number;
  /** Its picture, over the whole tray; the floor covers it. */
  picture: BoardPiece['picture'];
  /** Its title on the rim's top or bottom edge; absent or null: none. */
  title?: BorderTitle | null;
}

/** What the board draws. */
export interface BoardModel {
  size: Cell;
  /** The board's own color, or null for the theme's. */
  color: Rgb3 | null;
  floor: { at: Cell; variable: boolean }[];
  /** The board's picture on its floor, under the goals and the pieces, once decoded. */
  picture?: BoardPiece['picture'];
  /**
   * The tray's border as the board's Tray border section chose it (decision
   * 0046); absent or null: the tray as it is drawn without one, in the
   * board's color with a fine grain.
   */
  border?: BoardBorder | null;
  goals: { color: Rgb3; cells: Cell[] }[];
  pieces: BoardPiece[];
}

/** Pieces that move as one and where one move can take them (sliding.playReach). */
export interface ReachGroup {
  movers: number[];
  stops: { by: number[]; solved: boolean }[];
}

/** What a push of a group one way can do (sliding.playPush): each length past its straight run, nearest first. */
export interface PushAnswer {
  lengths: { by: number; moves: { movers: number[]; by: number[]; solved: boolean }[] }[];
  /** Why the length after the last one cannot be pushed. */
  refused: string;
}

/** What the board asks of the workspace. */
export interface BoardHost {
  /** Where one move can take a piece now; null when no piece can be moved now. */
  reach(piece: number): Promise<ReachGroup[] | null>;
  /** A drag ended somewhere new: the move made, and whether it gives the goal. */
  moved(move: Move, solved: boolean): void;
  /**
   * What pushing the group `movers` one step `direction` at a time past its
   * straight run does now; null for no push (Push Rows off). Without it
   * a drag never pushes.
   */
  pushes?(movers: readonly number[], direction: Cell): Promise<PushAnswer | null>;
  /** A drag ended on a push: its moves, one by one, and after each whether the position is the goal. */
  pushed?(moves: Move[], solved: boolean[]): void;
}

const CELL_MIN = 14;
const CELL_MAX = 120;

/** How a board is set up beyond its defaults (the challenge page's; the app takes the defaults). */
export interface PlayBoardOptions {
  /** The smallest cells it is drawn at, in pixels (14 by default). */
  cellMin?: number;
  /** Put before every id in its drawing, so that two boards can share a page ('' by default). */
  ids?: string;
  /** The lines between the floor's cells (true by default; the challenge page draws none). */
  grid?: boolean;
}

/** The tray's measures at a cell size, in pixels. */
interface TrayLook {
  /** Its rim's width. */
  rim: number;
  /** How far its sides drop to the lower right. */
  depth: number;
  /** Where the cells begin, from the drawing's top left corner. */
  at: number;
}

// a border's title (decision 0046) along the middle of the rim's top or
// bottom edge, in white or black, whichever reads on the border; squeezed
// to the straight part of the rim when it is longer (an estimate: the
// drawing is a string, nothing is measured)
function titleSvg(
  title: BorderTitle | null,
  at: { x: number; ow: number; top: number; bottom: number; rim: number; r: number; sc: number },
  color: Rgb3,
): string {
  if (title === null) {
    return '';
  }
  const { x, ow, top, bottom, rim, r, sc } = at;
  const size = Math.max(6, Math.min(rim * 0.7, sc * 0.45));
  const cy = (title.place === 'top' ? top : bottom) + rim / 2;
  const room = ow - 2 * Math.max(r, rim * 0.5);
  const squeeze =
    title.text.length * size * 0.56 > room
      ? ` textLength="${fmt(Math.max(1, room))}" lengthAdjust="spacingAndGlyphs"`
      : '';
  return `<text class="pl-title" data-title="${title.place}" x="${fmt(x + ow / 2)}" y="${fmt(cy)}" font-size="${fmt(size)}" fill="${contrast(color)}" text-anchor="middle" dominant-baseline="central" pointer-events="none"${squeeze}>${esc(title.text)}</text>`;
}

// with `flat`, Simple Pieces: no sides; `thickness`: a thick border's, in
// voxels (0: the thin rim)
function trayLook(sc: number, flat: boolean, thickness = 0): TrayLook {
  const rim = thickness > 0 ? thickness * sc : Math.max(8, Math.min(30, Math.round(sc * 0.28)));
  const depth = flat ? 0 : Math.max(3, Math.min(14, Math.round(sc * 0.11)));
  // room for the outer line
  return { rim, depth, at: rim + 2 };
}

/** A tile's measures at a cell size, in pixels. */
interface TileLook {
  /** The gap round a tile, on each side. */
  gap: number;
  /** How far its sides drop to the lower right (and the tray's inner walls). */
  lift: number;
  /** Its corners' radius. */
  radius: number;
}

// with `flat`, Simple Pieces: square tiles with no sides
function tileLook(sc: number, flat: boolean): TileLook {
  if (flat) {
    return { gap: Math.max(1, Math.round(sc * 0.02)), lift: 0, radius: 0 };
  }
  return {
    gap: Math.max(1, Math.round(sc * 0.03)),
    lift: Math.max(2, Math.min(8, Math.round(sc * 0.07))),
    radius: Math.max(2, Math.round(sc * 0.13)),
  };
}

/** A color darkened, for the sides. */
function shade(c: Rgb3, f: number): Rgb3 {
  return [c[0] * f, c[1] * f, c[2] * f];
}

const fmt = (v: number): string => String(Math.round(v * 100) / 100);

interface Drag {
  token: number;
  piece: number;
  pointer: number;
  x0: number;
  y0: number;
  /** Shift held: carry what is nested before moving alone. */
  carry: boolean;
  /** Where the pointer went, in cells, kept until the engine's answer came. */
  waiting: [number, number][];
  groups: ReachGroup[] | null;
  has: Has[];
  chosen: number;
  /** The stop the pieces are at or nearest to. */
  shift: [number, number];
  /** How far past it they are drawn, toward the pointer (under half a cell). */
  slide: [number, number];
  ended: boolean;
  /** Where the pointer was last, in cells: a push's answer is drawn there. */
  last: [number, number];
  /** The pushes asked, by group and direction: the answer (null: none), undefined while asked. */
  pushes: Map<string, PushAnswer | null | undefined>;
  /** How many pushes are asked and not answered: a drag let go waits for them. */
  asking: number;
  /** The push the pieces are drawn at, made when let go there; null for none. */
  push: { moves: Move[]; solved: boolean[] } | null;
  /** The pieces the push drew (put back when it no longer moves them). */
  pushDrawn: number[];
  /** The way of the push shown, held while the pointer stays within 45 degrees of it; null for none. */
  pushDir: [number, number] | null;
}

export class PlayBoard extends BoardShell<Drag> {
  private readonly host: BoardHost;
  private model: BoardModel | null = null;
  private places: Cell[] = [];
  private layer = 0;
  private sc = 0;
  /** Where the cells begin in the drawing, in pixels. */
  private at = 0;
  private groups: SVGGElement[] = [];
  /** The pieces' names, each in its own group, by piece. */
  private labels: SVGGElement[] = [];
  private tokens = 0;
  /** Simple Pieces is on. */
  private simple = false;

  /** The smallest cells, in pixels. */
  private readonly cellMin: number;
  /** Put before every id in the drawing. */
  private readonly ids: string;
  /** The lines between the floor's cells are drawn. */
  private readonly grid: boolean;

  constructor(
    root: HTMLElement,
    frame: HTMLElement,
    host: BoardHost,
    options: PlayBoardOptions = {},
  ) {
    super(root, frame);
    this.host = host;
    this.cellMin = options.cellMin ?? CELL_MIN;
    this.ids = options.ids ?? '';
    this.grid = options.grid ?? true;
  }

  protected fit(): void {
    if (this.cellSize() !== this.sc) {
      this.draw();
    } else {
      this.inset();
    }
  }

  protected redraw(): void {
    this.draw();
  }

  protected dropped(): void {
    this.place(this.places);
  }

  /** Simple Pieces: flat square pieces and a flat square tray. */
  setSimple(on: boolean): void {
    this.root.classList.toggle('simple', on);
    if (on !== this.simple) {
      this.simple = on;
      this.stop();
      this.cancelDrag();
      this.draw();
    }
  }

  /** Shows a board (null: none) with its pieces at `places`, layer `layer`. */
  show(model: BoardModel | null, places: readonly Cell[], layer: number): void {
    this.stop();
    this.cancelDrag();
    this.model = model;
    this.places = places.map((c): Cell => [c[0], c[1], c[2]]);
    this.layer = layer;
    this.draw();
  }

  /** Puts the pieces at `places` (the board shown stays). */
  place(places: readonly Cell[]): void {
    this.places = places.map((c): Cell => [c[0], c[1], c[2]]);
    this.groups.forEach((g, i) => {
      this.put(g, this.places[i] ?? [0, 0, 0], [0, 0]);
    });
    this.root.dataset.places = this.places.map((c) => c.join(',')).join(' ');
  }

  /**
   * Draws a move along its route, from the pieces' places before it (the
   * board's now) or with `back` from its end to them; the caller places
   * the pieces when it is done. Resolves false when it was cut short.
   * `pace` draws it that many times as fast (the challenge's replay's speed).
   */
  animate(
    movers: readonly number[],
    route: readonly number[][],
    back: boolean,
    pace = 1,
  ): Promise<boolean> {
    this.stop();
    const cells = routeLength(route);
    if (this.model === null || cells === 0 || this.sc === 0) {
      return Promise.resolve(true);
    }
    // the places before the move: with `back` the board shows those after it
    const end = route.at(-1) ?? [0, 0, 0];
    const base = movers.map((m): Cell => {
      const p = this.places[m] ?? [0, 0, 0];
      return back ? [p[0] - (end[0] ?? 0), p[1] - (end[1] ?? 0), p[2] - (end[2] ?? 0)] : p;
    });
    const ms = Math.max(180, Math.min(620, 150 + 70 * cells)) / Math.max(0.25, pace);
    return this.animateFor(ms, (e) => {
      const by = alongRoute(route, back ? 1 - e : e);
      movers.forEach((m, k) => {
        const g = this.groups[m];
        if (g !== undefined) {
          this.put(g, base[k] ?? [0, 0, 0], [by[0], by[1]]);
        }
      });
    });
  }

  /**
   * The style transform of a piece's group at `at` plus `shift` (in cells),
   * as the board shown draws it (the goal's picture moves copies so).
   */
  transformAt(at: Cell, shift: readonly [number, number] = [0, 0]): string {
    const Y = this.model?.size[1] ?? 0;
    return translate(
      this.at + (at[0] + shift[0]) * this.sc,
      this.at + (Y - at[1] - shift[1]) * this.sc,
    );
  }

  // the cells' size the root has room for, in pixels (0: no board)
  private cellSize(): number {
    const m = this.model;
    if (m === null) {
      return 0;
    }
    const { w, h } = this.room();
    // the largest cells the board fits at, with its tray round them
    const [X, Y] = m.size;
    let sc = Math.min(CELL_MAX, Math.floor(Math.min(w / X, h / Y)));
    for (; sc > this.cellMin; sc--) {
      const t = trayLook(sc, this.simple, m.border?.thickness ?? 0);
      const room = 2 * t.at + t.depth;
      if (X * sc + room <= w && Y * sc + room <= h) {
        break;
      }
    }
    return Math.max(this.cellMin, sc);
  }

  // the board's room in its frame (room.ts)
  private room(): BoardRoom {
    return boardRoom(this.frame, this.root);
  }

  // the board at its distance from the card's left, and at the foot of its room
  private inset(): void {
    insetBoard(this.frame, this.root);
  }

  // a piece's group at its place plus a shift, in cells
  private put(g: SVGGElement, at: Cell, shift: readonly [number, number]): void {
    g.style.transform = this.transformAt(at, shift);
    g.dataset.at = at.join(',');
    // its name, over the goals' outlines, goes with it
    const label = this.labels[Number(g.dataset.i)];
    if (label !== undefined) {
      label.style.transform = g.style.transform;
      label.classList.toggle('drag', g.classList.contains('drag'));
    }
  }

  // the whole drawing, at the size the root has room for
  private draw(): void {
    const m = this.model;
    const root = this.root;
    if (m === null) {
      root.innerHTML = '';
      root.style.marginLeft = '';
      root.style.marginBottom = '';
      this.labels = [];
      this.groups = [];
      this.sc = 0;
      delete root.dataset.places;
      return;
    }
    const [X, Y] = m.size;
    const sc = this.cellSize();
    this.sc = sc;
    this.resized = false;
    const look = trayLook(sc, this.simple, m.border?.thickness ?? 0);
    const at = look.at;
    this.at = at;
    const z = this.layer;
    // the tray in one color: the chequer's lighter one in the Dark theme
    // (a light gray board there), its darker one in the Light theme
    const base = m.color ?? boardColor();
    const trayColor = isDarkTheme() ? light(base) : dark(base);
    const lightTray = 3 * trayColor[0] + 6 * trayColor[1] + trayColor[2] > 5;
    let floor = '';
    let grid = '';
    const floorAt = new Set(
      m.floor.filter((c) => c.at[2] === z).map((c) => `${String(c.at[0])},${String(c.at[1])}`),
    );
    const onFloor = (x: number, y: number): boolean => floorAt.has(`${String(x)},${String(y)}`);
    const squares: Square[] = [];
    for (const c of m.floor) {
      if (c.at[2] !== z) {
        continue;
      }
      const x = at + c.at[0] * sc;
      const y = at + (Y - 1 - c.at[1]) * sc;
      squares.push([c.at[0], Y - 1 - c.at[1]]);
      // the grid: a line between two cells of the floor, none round its edge
      if (onFloor(c.at[0] + 1, c.at[1])) {
        grid += `M${String(x + sc)} ${String(y)}v${String(sc)}`;
      }
      if (onFloor(c.at[0], c.at[1] - 1)) {
        grid += `M${String(x)} ${String(y + sc)}h${String(sc)}`;
      }
      floor += `<rect class="pl-cell${c.variable ? ' var' : ''}" data-at="${c.at.join(',')}" x="${String(x)}" y="${String(y)}" width="${String(sc)}" height="${String(sc)}" fill="${hex(trayColor)}"/>`;
    }
    // the floor sunk into the rim, its corners those of a tile with the
    // gap round it; its inner walls show on its upper and left edges,
    // dropping as the tiles' sides do, and its bottom is the rest
    const tile = tileLook(sc, this.simple);
    const floorRadius = tile.radius + tile.gap;
    const outlineOf = (cells: readonly Square[], inset: number, radius: number): string =>
      roundedOutline(cells, { scale: sc, at: [at, at], inset: () => inset, radius });
    const hollow = outlineOf(squares, 0, floorRadius);
    const tray = this.traySvg(m, look, trayColor, hollow);
    const wall = tile.lift;
    const fall = Math.max(1.5, sc * 0.03);
    // each goal: its cells tinted in the piece's color on the bottom,
    // under the pieces, and its outline over them, so a goal shows
    // whatever stands on it; its corners round as a tile's
    let goals = '';
    let goalClips = '';
    let marks = '';
    // the outline: the top face of a piece standing on the goal, drawn
    // inside it by half the line's width so it never lies on the sides
    const line = 1.5;
    const markStyle = {
      scale: sc,
      at: [at, at] as [number, number],
      inset: (into: readonly [number, number]): number =>
        (into[0] < 0 || into[1] < 0 ? tile.gap + tile.lift : tile.gap) + line,
      radius: Math.max(1, tile.radius - line),
    };
    m.goals.forEach((g, k) => {
      const cells = g.cells.filter((c) => c[2] === z);
      if (cells.length === 0) {
        return;
      }
      const own = cells.map((c): Square => [c[0], Y - 1 - c[1]]);
      const id = `${this.ids}pl-goal${String(k)}`;
      goalClips += `<clipPath id="${id}"><path d="${outlineOf(own, 0, floorRadius)}"/></clipPath>`;
      let rects = '';
      for (const c of cells) {
        const x = at + c[0] * sc;
        const y = at + (Y - 1 - c[1]) * sc;
        rects += `<rect class="pl-goal" data-at="${c.join(',')}" x="${String(x)}" y="${String(y)}" width="${String(sc)}" height="${String(sc)}" fill="${hex(g.color)}"/>`;
      }
      goals += `<g clip-path="url(#${id})">${rects}</g>`;
      // a solid line in the piece's color, edged dark so it shows over other pieces
      const outline = roundedOutline(own, markStyle);
      marks += `<path class="pl-mark under" d="${outline}"/><path class="pl-mark" d="${outline}" stroke="${hex(g.color)}"/>`;
    });
    const drawn = m.pieces.map((p, i) => this.pieceSvg(p, i));
    const pieces = drawn.map((d) => d.body).join('');
    const labels = drawn.map((d) => d.label).join('');
    const w = X * sc + 2 * at + look.depth;
    const h = Y * sc + 2 * at + look.depth;
    const defs =
      // a fine grain of light and dark specks
      `<filter id="${this.ids}pl-grain" x="0" y="0" width="100%" height="100%"><feTurbulence type="fractalNoise" baseFrequency="0.85" numOctaves="3" seed="7" stitchTiles="stitch" result="n"/>` +
      `<feColorMatrix in="n" type="matrix" values="0 0 0 0 1 0 0 0 0 1 0 0 0 0 1 0 0 2.6 0 -1.25" result="w"/>` +
      `<feColorMatrix in="n" type="matrix" values="0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 -2.6 0 0 1.25" result="k"/>` +
      `<feMerge><feMergeNode in="w"/><feMergeNode in="k"/></feMerge></filter>` +
      `<filter id="${this.ids}pl-soft"><feGaussianBlur stdDeviation="${fmt(fall * 0.9)}"/></filter>` +
      `<linearGradient id="${this.ids}pl-sheen" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#fff" stop-opacity=".3"/><stop offset=".5" stop-color="#fff" stop-opacity="0"/><stop offset="1" stop-color="#000" stop-opacity=".08"/></linearGradient>` +
      `<clipPath id="${this.ids}pl-hollow"><path d="${hollow}"/></clipPath>` +
      `<clipPath id="${this.ids}pl-bottom"><path d="${hollow}" transform="translate(${String(wall)} ${String(wall)})"/></clipPath>` +
      // the walls: the floor less its bottom
      `<mask id="${this.ids}pl-walls" maskUnits="userSpaceOnUse" x="0" y="0" width="${String(w)}" height="${String(h)}"><path d="${hollow}" fill="#fff"/><path d="${hollow}" transform="translate(${String(wall)} ${String(wall)})" fill="#000"/></mask>` +
      goalClips;
    const gridColor = lightTray ? 'rgba(0,0,0,.16)' : 'rgba(255,255,255,.1)';
    root.innerHTML =
      `<svg class="pl-svg" width="${String(w)}" height="${String(h)}" viewBox="0 0 ${String(w)} ${String(h)}" data-cell="${String(sc)}" style="--pl-grid:${gridColor}"><defs>${defs}</defs>` +
      tray.under +
      // the floor's bottom with its grid, and the bottom's edge: the foot of
      // the walls, its corners rounded as the floor's are
      `<g class="pl-floor" clip-path="url(#${this.ids}pl-hollow)"><g clip-path="url(#${this.ids}pl-bottom)">${floor}${this.floorPicture(m, at, sc)}${this.grid ? `<path class="pl-grid" d="${grid}"/>` : ''}</g>` +
      `<path class="pl-grid" d="${hollow}" transform="translate(${String(wall)} ${String(wall)})"/></g>${tray.over}` +
      `<g class="pl-goals" clip-path="url(#${this.ids}pl-hollow)"><g clip-path="url(#${this.ids}pl-bottom)">${goals}</g></g>` +
      // the walls: the band between the floor's edge and its bottom, and
      // their shadow a little way onto the bottom
      (wall > 0
        ? `<g class="pl-sunk" clip-path="url(#${this.ids}pl-hollow)"><path class="pl-shadow" d="${hollow}" transform="translate(${fmt(wall + fall / 2)} ${fmt(wall + fall / 2)})" stroke-width="${fmt(2 * fall)}" filter="url(#${this.ids}pl-soft)"/>` +
          `<path class="pl-wall" d="${hollow}" mask="url(#${this.ids}pl-walls)"/></g>`
        : '') +
      `<path class="pl-hollow" d="${hollow}"/>` +
      `<g class="pl-pieces">${pieces}</g><g class="pl-marks">${marks}</g><g class="pl-labels">${labels}</g></svg>`;
    this.groups = [...root.querySelectorAll<SVGGElement>('.pl-piece')];
    this.labels = [...root.querySelectorAll<SVGGElement>('.pl-label')];
    this.place(this.places);
    this.inset();
  }

  // the tray round the board's cells: what goes under the floor (its
  // sides, its body) and over it (its grain, its outer lines). With a
  // border (decision 0046) the body takes its color and its picture, its
  // corners may be square, and its surface lies on the body only (`hollow`:
  // the floor's outline), not on the floor: none for smooth, the grain
  // stronger for textured, streaks along x for wood.
  private traySvg(
    m: BoardModel,
    look: TrayLook,
    trayColor: Rgb3,
    hollow: string,
  ): { under: string; over: string } {
    const sc = this.sc;
    const { rim, depth, at } = look;
    const border = m.border ?? null;
    const color = border === null ? trayColor : borderColor(border, trayColor);
    const x = at - rim;
    const y = at - rim;
    const ow = m.size[0] * sc + 2 * rim;
    const oh = m.size[1] * sc + 2 * rim;
    // square corners for Simple Pieces, and for a border with sharp ones;
    // a thick border's a quarter circle of its rim, as the 3D views draw it
    const r =
      this.simple || border?.round === false
        ? 0
        : (border?.thickness ?? 0) > 0
          ? rim
          : Math.round(rim * 1.3 + this.sc * 0.06);
    const rect = (dx: number, inflate: number, extra: string): string =>
      `<rect x="${fmt(x + dx - inflate)}" y="${fmt(y + dx - inflate)}" width="${fmt(ow + 2 * inflate)}" height="${fmt(oh + 2 * inflate)}" rx="${fmt(r === 0 ? 0 : Math.max(0, r + inflate))}"${extra}/>`;
    // the sides: the tray drawn again a pixel further down and right each
    // time, the lowest with its outline
    let sides = depth > 0 ? rect(depth, 0, ' class="pl-trayfoot"') : '';
    for (let k = depth - 1; k >= 1; k--) {
      sides += rect(k, 0, '');
    }
    // the border's picture over the whole tray, its rim included
    let picture = '';
    const p = border?.picture ?? null;
    if (p !== null) {
      const image = borderImage(p.image, m.size, rim / sc);
      const toBoard: Affine = [sc, 0, 0, -sc, at, at + m.size[1] * sc];
      const t = compose(toBoard, pictureToCells(image))
        .map((n) => n.toFixed(4))
        .join(' ');
      const [sx, sy, sw, sh] = image.src;
      picture = `<g class="pl-borderpic" clip-path="url(#${this.ids}pl-trayclip)" pointer-events="none"><clipPath id="${this.ids}pl-borderpicsrc"><rect x="${String(sx)}" y="${String(sy)}" width="${String(sw)}" height="${String(sh)}"/></clipPath><g transform="matrix(${t})"><image href="${p.dataUrl}" width="${String(p.width)}" height="${String(p.height)}" preserveAspectRatio="none" clip-path="url(#${this.ids}pl-borderpicsrc)"/></g></g>`;
    }
    const under =
      `<clipPath id="${this.ids}pl-trayclip">${rect(0, 0, '')}</clipPath>` +
      `<g class="pl-tray" data-border="${border === null ? '' : `${border.round ? 'round' : 'sharp'}:${border.material}:${hex(color)}:${p === null ? '-' : 'image'}${border.thickness > 0 ? `:${String(border.thickness)}` : ''}`}"><g fill="${hex(shade(color, 0.6))}">${sides}</g>${rect(0, 0, ` fill="${hex(color)}"`)}</g>` +
      picture;
    let surface: string;
    if (border === null) {
      surface = `<g class="pl-grain" clip-path="url(#${this.ids}pl-trayclip)">${rect(0, 0, ' filter="url(#${this.ids}pl-grain)"')}</g>`;
    } else if (border.material === 'smooth') {
      surface = '';
    } else {
      // on the body only: the tray less the floor
      const wood = border.material === 'wood';
      surface =
        `<mask id="${this.ids}pl-body" maskUnits="userSpaceOnUse" x="${fmt(x)}" y="${fmt(y)}" width="${fmt(ow)}" height="${fmt(oh)}">${rect(0, 0, ' fill="#fff"')}<path d="${hollow}" fill="#000"/></mask>` +
        (wood
          ? `<filter id="${this.ids}pl-woodgrain" x="0" y="0" width="100%" height="100%"><feTurbulence type="fractalNoise" baseFrequency="${(0.5 / sc).toFixed(4)} ${(6 / sc).toFixed(4)}" numOctaves="4" seed="11" result="n"/>` +
            `<feColorMatrix in="n" type="matrix" values="0 0 0 0 0.24 0 0 0 0 0.12 0 0 0 0 0.03 0 3.2 0 0 -1.25" result="k"/>` +
            `<feColorMatrix in="n" type="matrix" values="0 0 0 0 1 0 0 0 0 0.93 0 0 0 0 0.8 0 -3.2 0 0 1.35" result="w"/>` +
            `<feMerge><feMergeNode in="w"/><feMergeNode in="k"/></feMerge></filter>`
          : '') +
        `<g class="${wood ? 'pl-wood' : 'pl-grain tex'}" mask="url(#${this.ids}pl-body)">${rect(0, 0, ` filter="url(#${this.ids}${wood ? 'pl-woodgrain' : 'pl-grain'})"`)}</g>`;
    }
    const over =
      surface +
      rect(0, -1, ' class="pl-trayedge"') +
      rect(0, 0.5, ' class="pl-trayline"') +
      titleSvg(
        border?.title ?? null,
        { x, ow, top: y, bottom: at + m.size[1] * sc, rim, r, sc },
        color,
      );
    return { under, over };
  }

  // one piece: a tile over its cells of the layer shown (filled, or its
  // picture) with its sides dropping to the lower right, and its name
  // the board's picture over its floor, '' for none: its pixels to the
  // board's cells, then to the drawing (y down, the floor's corner at `at`);
  // the floor's bottom clips it, so it shows on no wall
  private floorPicture(m: BoardModel, at: number, sc: number): string {
    const p = m.picture ?? null;
    if (p === null) {
      return '';
    }
    const toBoard: Affine = [sc, 0, 0, -sc, at, at + m.size[1] * sc];
    const t = compose(toBoard, pictureToCells(p.image))
      .map((n) => n.toFixed(4))
      .join(' ');
    const [sx, sy, sw, sh] = p.image.src;
    return `<g class="pl-picture" pointer-events="none"><clipPath id="${this.ids}pl-floorpic"><rect x="${String(sx)}" y="${String(sy)}" width="${String(sw)}" height="${String(sh)}"/></clipPath><g transform="matrix(${t})"><image href="${p.dataUrl}" width="${String(p.width)}" height="${String(p.height)}" preserveAspectRatio="none" clip-path="url(#${this.ids}pl-floorpic)"/></g></g>`;
  }

  private pieceSvg(p: BoardPiece, i: number): { body: string; label: string } {
    const sc = this.sc;
    const at = this.places[i] ?? [0, 0, 0];
    const cells = p.cells.filter((c) => at[2] + c[2] === this.layer);
    const id = `${this.ids}plc${String(i)}`;
    // a small gap between tiles; the top face sits up and left of the
    // cells by its sides' depth
    const { gap, lift, radius } = tileLook(sc, this.simple);
    const top = roundedOutline(
      cells.map((c): Square => [c[0], -(c[1] + 1)]),
      {
        scale: sc,
        at: [0, 0],
        inset: (into) => (into[0] < 0 || into[1] < 0 ? gap + lift : gap),
        radius,
      },
    );
    // where the pointer takes the piece: its cells whole, gaps and all
    let hit = '';
    for (const c of cells) {
      hit += `<rect x="${String(c[0] * sc)}" y="${String(-(c[1] + 1) * sc)}" width="${String(sc)}" height="${String(sc)}"/>`;
    }
    let sides = '';
    for (let k = lift; k >= 1; k--) {
      sides += `<use href="#${id}t" x="${String(k)}" y="${String(k)}"/>`;
    }
    let picture = '';
    if (p.picture !== null && cells.length > 0) {
      // the picture's pixels to the shape's cells, then to this group's
      // drawing: the piece's corner at the origin, y down
      const toGroup: Affine = [sc, 0, 0, -sc, -p.origin[0] * sc, p.origin[1] * sc];
      const t = compose(toGroup, pictureToCells(p.picture.image))
        .map((n) => n.toFixed(4))
        .join(' ');
      const [sx, sy, sw, sh] = p.picture.image.src;
      picture = `<g clip-path="url(#${id})"><clipPath id="${id}s"><rect x="${String(sx)}" y="${String(sy)}" width="${String(sw)}" height="${String(sh)}"/></clipPath><g transform="matrix(${t})"><image href="${p.picture.dataUrl}" width="${String(p.picture.width)}" height="${String(p.picture.height)}" preserveAspectRatio="none" clip-path="url(#${id}s)"/></g></g>`;
    }
    let name = '';
    if (p.name !== '' && cells.length > 0) {
      // at the bottom center of its lowest cells' top face, as the 2D grids write it
      const low = Math.min(...cells.map((c) => c[1]));
      const row = cells.filter((c) => c[1] === low).map((c) => c[0]);
      const x = ((Math.min(...row) + Math.max(...row) + 1) / 2) * sc - lift / 2;
      // up to half a cell high (15 at most, as a stacking disc's), narrowed
      // to the row's width: on a board of many small cells a quarter cell
      // left the names unreadable
      const across = (Math.max(...row) - Math.min(...row) + 1) * sc - 2 * (gap + lift) - 6;
      const size = Math.max(
        9,
        Math.min(15, Math.floor(sc * 0.5), Math.floor(across / (p.name.length * 0.62))),
      );
      // clear of the goal's outline along the top face's lower edge, the
      // descenders (a quarter of the size) too
      const above = Math.round(sc * 0.13 + size * 0.25);
      name = `<text class="pl-name" x="${x.toFixed(1)}" y="${String(-low * sc - lift - gap - above)}" font-size="${String(size)}" fill="${contrast(p.color)}">${esc(p.name)}</text>`;
    }
    return {
      body:
        `<g class="pl-piece" data-i="${String(i)}"><defs><path id="${id}t" d="${top}"/><clipPath id="${id}"><path d="${top}"/></clipPath></defs>` +
        `<g class="pl-hit">${hit}</g><g class="pl-body"><g fill="${hex(shade(p.color, 0.62))}">${sides}</g>` +
        `<path d="${top}" fill="${hex(p.color)}"/>${picture}<path class="pl-face" d="${top}"/></g></g>`,
      // its name in a layer of its own over the goals' outlines, moved with it
      label: `<g class="pl-label" data-i="${String(i)}">${name}</g>`,
    };
  }

  // where the pointer is from where the drag began, in cells (not whole ones)
  private pointerAt(d: Drag, e: PointerEvent): [number, number] {
    return [(e.clientX - d.x0) / this.sc, (d.y0 - e.clientY) / this.sc];
  }

  protected down(e: PointerEvent): void {
    if (e.button !== 0 || this.busy || this.sc === 0) {
      return;
    }
    const g = (e.target as Element).closest<SVGGElement>('.pl-piece');
    const piece = Number(g?.dataset.i ?? -1);
    if (g === null || piece < 0) {
      return;
    }
    e.preventDefault();
    this.root.focus({ preventScroll: true });
    this.root.setPointerCapture(e.pointerId);
    const d: Drag = {
      token: ++this.tokens,
      piece,
      pointer: e.pointerId,
      x0: e.clientX,
      y0: e.clientY,
      carry: e.shiftKey,
      waiting: [],
      groups: null,
      has: [],
      chosen: -1,
      shift: [0, 0],
      slide: [0, 0],
      ended: false,
      last: [0, 0],
      pushes: new Map(),
      asking: 0,
      push: null,
      pushDrawn: [],
      pushDir: null,
    };
    this.drag = d;
    g.classList.add('drag');
    // drawn last: over the pieces it passes, and its name over theirs
    g.parentNode?.appendChild(g);
    const label = this.labels[piece];
    label?.parentNode?.appendChild(label);
    this.root.dataset.drag = String(piece);
    void this.host.reach(piece).then(
      (groups) => {
        if (this.drag !== d) {
          return;
        }
        if (groups === null) {
          this.cancelDrag();
          return;
        }
        d.groups = groups;
        d.has = groups.map((x) => stopsIn(x.stops));
        // what the pointer did meanwhile, in order: a quick flick is not lost
        for (const target of d.waiting) {
          this.step(d, target);
        }
        d.waiting = [];
        if (d.ended && d.asking === 0) {
          this.finish(d);
        }
      },
      () => {
        if (this.drag === d) {
          this.cancelDrag();
        }
      },
    );
  }

  protected move(e: PointerEvent): void {
    const d = this.drag;
    if (d?.pointer !== e.pointerId || d.ended) {
      return;
    }
    const target = this.pointerAt(d, e);
    if (d.groups === null) {
      d.waiting.push(target);
    } else {
      this.step(d, target);
    }
  }

  protected up(e: PointerEvent, canceled: boolean): void {
    const d = this.drag;
    if (d?.pointer !== e.pointerId) {
      return;
    }
    if (canceled) {
      this.cancelDrag();
      return;
    }
    const target = this.pointerAt(d, e);
    d.ended = true;
    if (d.groups === null) {
      d.waiting.push(target);
    } else {
      this.step(d, target);
      // a push asked and not answered yet: let go when it is
      if (d.asking === 0) {
        this.finish(d);
      }
    }
  }

  // the pieces follow the pointer: the ordinary drag, then past its
  // straight run the push of the row ahead
  private step(d: Drag, pointer: [number, number]): void {
    d.last = pointer;
    this.follows(d, pointer);
    this.pushStep(d, pointer);
  }

  // the pieces follow the pointer, as far as they can go: to the stop
  // nearest it, and from there part of the way to the next toward it
  private follows(d: Drag, pointer: [number, number]): void {
    const groups = d.groups ?? [];
    // twice at most: a group back where it began lets the pointer choose again
    for (let pass = 0; pass < 2; pass++) {
      if (d.chosen < 0) {
        // which pieces move is settled by the way the pointer first goes:
        // the piece alone when it can go that way, else with what it
        // carries (Shift: the other way round)
        const toward = aim(pointer);
        const order = groups.map((_, i) => i);
        d.chosen =
          toward === null ? -1 : groupFor(d.has, d.carry ? order.reverse() : order, toward);
        if (d.chosen < 0) {
          return;
        }
      }
      const has = d.has[d.chosen];
      const movers = groups[d.chosen]?.movers ?? [];
      if (has === undefined) {
        return;
      }
      d.shift = follow(d.shift, [Math.round(pointer[0]), Math.round(pointer[1])], has);
      d.slide = slide(d.shift, pointer, has);
      const by: [number, number] = [d.shift[0] + d.slide[0], d.shift[1] + d.slide[1]];
      for (const m of movers) {
        const g = this.groups[m];
        if (g !== undefined) {
          g.classList.add('drag');
          this.put(g, this.places[m] ?? [0, 0, 0], by);
        }
      }
      if (by[0] !== 0 || by[1] !== 0) {
        return;
      }
      // back where it began: the pointer chooses again
      for (const m of movers) {
        if (m !== d.piece) {
          this.groups[m]?.classList.remove('drag');
        }
      }
      d.chosen = -1;
    }
  }

  // past the end of the drag's straight run, by more than half a cell: the
  // row ahead pushed, every pushed piece drawn where the push's length
  // nearest the pointer takes it and part of the way to the next, with the
  // badge; back below that, the ordinary drag again. The engine is asked
  // once for each group and direction, when the pointer first passes the
  // end: its answer comes while the pointer still has half a cell to go.
  private pushStep(d: Drag, pointer: [number, number]): void {
    const ordinary = d.chosen < 0 ? [] : (d.groups?.[d.chosen]?.movers ?? []);
    const was = d.pushDrawn;
    const drawn = this.pushFor(d, pointer);
    d.pushDrawn = [...drawn.keys()];
    for (const [m, by] of drawn) {
      const g = this.groups[m];
      if (g !== undefined) {
        g.classList.add('drag');
        this.put(g, this.places[m] ?? [0, 0, 0], by);
      }
    }
    // what the push drew and draws no longer goes back (the ordinary drag's own pieces are drawn by it)
    for (const m of was) {
      const g = this.groups[m];
      if (g !== undefined && !drawn.has(m) && !ordinary.includes(m)) {
        if (m !== d.piece) {
          g.classList.remove('drag');
        }
        this.put(g, this.places[m] ?? [0, 0, 0], [0, 0]);
      }
    }
    this.badge(d, pointer);
  }

  // where the push the pointer is at draws each piece (none: no push), and
  // the push made if let go there in `d.push`
  private pushFor(d: Drag, pointer: [number, number]): Map<number, [number, number]> {
    d.push = null;
    const held = d.pushDir;
    d.pushDir = null;
    const none = new Map<number, [number, number]>();
    const aimed = pushAim(pointer, held);
    const groups = d.groups ?? [];
    if (!pushesOn(this.host) || aimed === null) {
      return none;
    }
    // the group the drag chose; when none can go that way, the one it would
    // try first (Shift: the carrying group)
    const i = d.chosen >= 0 ? d.chosen : d.carry ? groups.length - 1 : 0;
    const group = groups[i];
    const has = d.has[i];
    if (group === undefined || has === undefined) {
      return none;
    }
    const { dir, along } = aimed;
    const run = straightRun(has, dir);
    // only straight from where the drag began, at the end of that run (the
    // ordinary drag goes on round a corner when it can)
    if (d.shift[0] !== run * dir[0] || d.shift[1] !== run * dir[1] || along <= run) {
      return none;
    }
    const key = `${String(i)}:${String(dir[0])},${String(dir[1])}`;
    if (!d.pushes.has(key)) {
      this.askPush(d, key, group.movers, dir);
      return none;
    }
    const answer = d.pushes.get(key) ?? null;
    if (answer === null) {
      return none;
    }
    const at = pushAt(along, run, run + answer.lengths.length);
    if (at === null) {
      return none;
    }
    const length = answer.lengths[at.length - run - 1];
    if (length !== undefined) {
      d.push = {
        moves: length.moves.map((m) => ({
          movers: [...m.movers],
          by: [m.by[0] ?? 0, m.by[1] ?? 0, m.by[2] ?? 0],
        })),
        solved: length.moves.map((m) => m.solved),
      };
      d.pushDir = dir;
    }
    return pushDrawn(
      group.movers,
      dir,
      run,
      answer.lengths.map((l) => l.moves),
      at.length,
      at.part,
    );
  }

  // the engine asked what pushing `movers` one way does; the drag drawn
  // again when it answers, and let go then when it was meanwhile
  private askPush(d: Drag, key: string, movers: readonly number[], dir: [number, number]): void {
    const ask = this.host.pushes?.bind(this.host);
    if (ask === undefined) {
      return;
    }
    d.pushes.set(key, undefined);
    d.asking++;
    const answered = (a: PushAnswer | null): void => {
      if (this.drag !== d) {
        return;
      }
      d.asking--;
      d.pushes.set(key, a);
      this.step(d, d.last);
      if (d.ended && d.asking === 0) {
        this.finish(d);
      }
    };
    void ask([...movers], [dir[0], dir[1], 0]).then(answered, () => {
      answered(null);
    });
  }

  // the badge over the pointer while a push is drawn: how many pieces it
  // moves and how many moves that is, marked when it gives the goal
  private badge(d: Drag, pointer: [number, number]): void {
    let b = this.root.querySelector<HTMLElement>(':scope > .pl-push');
    const push = d.push;
    if (push === null) {
      b?.remove();
      delete this.root.dataset.push;
      return;
    }
    if (b === null) {
      b = document.createElement('div');
      b.className = 'pl-push';
      this.root.appendChild(b);
    }
    const goal = push.solved.at(-1) === true;
    b.textContent = `${pushText(push.moves, false)}${goal ? ', the goal' : ''}`;
    b.classList.toggle('goal', goal);
    const r = this.root.getBoundingClientRect();
    b.style.left = `${fmt(d.x0 + pointer[0] * this.sc - r.left)}px`;
    // clear of the piece under the pointer: from the middle of its cell, over its top
    b.style.top = `${fmt(d.y0 - (pointer[1] + 0.5) * this.sc - r.top)}px`;
    this.root.dataset.push = String(push.moves.length);
  }

  // the drag is over: a move, when the pieces ended somewhere new, or the
  // push drawn
  private finish(d: Drag): void {
    const push = d.push;
    if (push !== null && this.host.pushed !== undefined) {
      this.endDrag();
      this.host.pushed(push.moves, push.solved);
      return;
    }
    const group = d.chosen < 0 ? undefined : d.groups?.[d.chosen];
    const stop = group?.stops.find(
      (s) => s.by[0] === d.shift[0] && s.by[1] === d.shift[1] && (s.by[2] ?? 0) === 0,
    );
    this.endDrag();
    if (group !== undefined && stop !== undefined) {
      this.host.moved({ movers: [...group.movers], by: [d.shift[0], d.shift[1], 0] }, stop.solved);
    } else {
      this.place(this.places);
    }
  }

  protected override endDrag(): void {
    super.endDrag();
    for (const g of this.groups) {
      g.classList.remove('drag');
    }
    this.root.querySelector(':scope > .pl-push')?.remove();
    delete this.root.dataset.push;
  }
}
