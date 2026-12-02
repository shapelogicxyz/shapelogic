// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where the challenge page's parts go on the screen it is shown on
// (docs/CHALLENGE-PLAN.md, stage 11), page.ts's play page only (a replay
// keeps the page's own flow). Wide, a desktop's or a tablet's: the game's
// buttons stacked at the board's top right as in the app's Play, the goal
// under them (challenge.css lays them out). Upright, a phone or a narrow
// window held so: the page is the screen, the move counter and a Menu
// button above the board at its full width, the goal's board under it
// with its label, always shown, in the room left. Sideways, a phone held
// so: the board as high as the screen, the move counter and the Menu
// button over its tray's top corners, and the goal's board with its label
// in the width left beside it, or in the menu where that width would draw
// it at less than GOAL_CELL_SIDE a cell. The menu, a modal dialog, holds
// Undo, Redo, Restart, the link to all the challenges and the
// notes (How to play, what is recorded). The parts
// are moved, not copied, so the page's order is the order seen and every
// id stays one element.

import { byId } from '../renderer/shell/dom.ts';

/** How the page is laid out. */
export type Layout = 'wide' | 'upright' | 'sideways';

/** A window held upright no wider than a large phone: a phone held upright, or a narrow window. */
export const UPRIGHT_QUERY = '(orientation: portrait) and (max-width: 640px)';

/**
 * A phone held sideways: a finger for a pointer on a screen held sideways
 * at most 640 CSS px high, which a phone is (430 px at most) and a tablet
 * (744 px and more) or a desktop (a fine pointer) is not.
 */
export const SIDEWAYS_QUERY =
  '(pointer: coarse) and (orientation: landscape) and (max-height: 640px)';

/** The overlays' height over the tray's rim, held sideways, in CSS px: the least and the most. */
const TAG_MIN = 24;
const TAG_MAX = 34;

/** The least cell, in CSS px, the goal's board may have beside the board held sideways. */
export const GOAL_CELL_SIDE = 8;

/** The board's frame's padding, both sides together, and the gap before the goal (challenge.css). */
const FRAME_PAD = 8;
const GOAL_GAP = 16;

/** The board's height to its width before it is first drawn (8 Heart's is about 0.79). */
const ASPECT_GUESS = 0.8;

const px = (n: number): string => `${String(Math.round(n))}px`;

/** The play page's layout, followed as the screen turns or the window changes size. */
export class PageLayout {
  /** The layout now. */
  mode: Layout = 'wide';
  private readonly upright = matchMedia(UPRIGHT_QUERY);
  private readonly sideways = matchMedia(SIDEWAYS_QUERY);
  private raf = 0;
  /** The board drawing's height to its width, as last set on the page. */
  private aspect = ASPECT_GUESS;
  /** Held sideways, the goal is beside the board (else in the menu). */
  private goalSide = false;

  /** Follows the screen; `changed` runs after the layout changed (the boards drawn again). */
  constructor(changed: () => void) {
    const follow = (): void => {
      if (this.apply()) {
        changed();
      }
      this.fitTags();
    };
    this.upright.addEventListener('change', follow);
    this.sideways.addEventListener('change', follow);
    const fit = (): void => {
      this.fitTags();
    };
    window.addEventListener('resize', fit);
    // the board's root hugs its drawing: it changes size whenever the board is drawn again
    const ro = new ResizeObserver(fit);
    ro.observe(byId('chBoard'));
    ro.observe(byId('chBoards'));
    const menu = byId<HTMLDialogElement>('chMenu');
    byId('chMenuBtn').addEventListener('click', () => {
      menu.showModal();
    });
    byId('chMenuClose').addEventListener('click', () => {
      menu.close();
    });
    // a tap on the backdrop: the dialog itself, its content filling it
    menu.addEventListener('click', (e) => {
      if (e.target === menu) {
        menu.close();
      }
    });
    menu.addEventListener('close', () => {
      if (this.mode !== 'wide') {
        byId('chMenuBtn').focus();
      }
    });
    byId('chBoards').style.setProperty('--ch-aspect', String(this.aspect));
  }

  /** Puts the parts where the screen has them; true when the layout changed. */
  apply(): boolean {
    const mode: Layout = this.upright.matches
      ? 'upright'
      : this.sideways.matches
        ? 'sideways'
        : 'wide';
    // the page's markup is the wide layout
    if (mode === this.mode) {
      return false;
    }
    this.mode = mode;
    const side = byId('chSide');
    const bar = byId('chPlayBar');
    const goal = byId('chGoalFrame');
    const notes = byId('chNotes');
    const how = notes.querySelector('details');
    const body = document.body.classList;
    body.toggle('ch-phone', mode !== 'wide');
    body.toggle('ch-upright', mode === 'upright');
    body.toggle('ch-sideways', mode === 'sideways');
    // held sideways the goal starts in the menu; fit puts it beside the board when there is room
    this.goalSide = false;
    body.remove('ch-goalside');
    if (mode === 'wide') {
      const menu = byId<HTMLDialogElement>('chMenu');
      if (menu.open) {
        menu.close();
      }
      side.append(bar, byId('chLines'), goal);
      byId('chMain').append(notes);
      how?.setAttribute('open', '');
    } else {
      byId('chMenuGame').append(bar);
      byId('chBoards').before(byId('chLines'));
      byId(mode === 'upright' ? 'chGoalBox' : 'chMenuGoal').append(goal);
      byId('chMenuNotes').append(notes);
      // the menu kept short: How to play opens on a tap
      how?.removeAttribute('open');
    }
    side.hidden = mode !== 'wide';
    return true;
  }

  /** The move counter and the Menu button fitted to the board, once a frame at most. */
  fitTags(): void {
    if (this.raf !== 0) {
      return;
    }
    this.raf = requestAnimationFrame(() => {
      this.raf = 0;
      this.fit();
    });
  }

  private fit(): void {
    const tag = byId('chMovesTag');
    const btn = byId('chMenuBtn');
    if (this.mode !== 'sideways') {
      for (const e of [tag, btn]) {
        e.style.removeProperty('top');
        e.style.removeProperty('left');
        e.style.removeProperty('right');
        e.style.removeProperty('height');
        e.style.removeProperty('font-size');
      }
    }
    if (this.mode === 'upright') {
      this.fitAspect();
    } else if (this.mode === 'sideways') {
      this.fitAspect();
      this.placeGoal();
      this.overTray(tag, btn);
    }
  }

  // held sideways: the goal beside the board when the width the board
  // leaves at the full height (the frame as wide as the board, from
  // --ch-aspect) draws the goal's columns at GOAL_CELL_SIDE a cell or more,
  // else in the menu; known from the board's proportion, not the room it
  // has now, so moving the goal does not change the answer
  private placeGoal(): void {
    const svg = byId('chBoard').firstElementChild;
    const cell = Number(svg?.getAttribute('data-cell'));
    if (!(svg instanceof SVGSVGElement) || !(cell > 0)) {
      return;
    }
    const cols = svg.width.baseVal.value / cell;
    const boards = byId('chBoards');
    const style = getComputedStyle(boards);
    const n = (v: string): number => Number.parseFloat(v) || 0;
    const r = boards.getBoundingClientRect();
    const w = r.width - n(style.paddingLeft) - n(style.paddingRight);
    const h = r.height - n(style.paddingTop) - n(style.paddingBottom);
    const board = (h - FRAME_PAD) / this.aspect + FRAME_PAD;
    const beside = w - board - GOAL_GAP >= cols * GOAL_CELL_SIDE;
    if (beside !== this.goalSide) {
      this.goalSide = beside;
      document.body.classList.toggle('ch-goalside', beside);
      byId(beside ? 'chGoalBox' : 'chMenuGoal').append(byId('chGoalFrame'));
    }
  }

  // held upright the board's frame is as high as the board at the full
  // width, held sideways with the goal beside it as wide as the board at
  // the full height (challenge.css, from --ch-aspect): the drawing's own
  // proportion, set again only when it changed by more than a rounding
  private fitAspect(): void {
    const svg = byId('chBoard').firstElementChild;
    if (!(svg instanceof SVGSVGElement)) {
      return;
    }
    const w = svg.width.baseVal.value;
    const h = svg.height.baseVal.value;
    if (w <= 0 || h <= 0) {
      return;
    }
    const aspect = h / w;
    if (Math.abs(aspect - this.aspect) > 0.01) {
      this.aspect = aspect;
      byId('chBoards').style.setProperty('--ch-aspect', aspect.toFixed(3));
    }
  }

  // held sideways, over the tray's top corners: on its rim when it is thick
  // enough (a border such as 8 Heart's, its logo in the middle), else just
  // above the tray, else over its top; left and right as far in as the
  // floor, so not over a playable cell
  private overTray(tag: HTMLElement, btn: HTMLElement): void {
    const tray = document.querySelector('#chBoard .pl-trayline');
    const floor = document.querySelector('#chBoard .pl-hollow');
    if (tray === null || floor === null) {
      return;
    }
    const b = byId('chBoards').getBoundingClientRect();
    const t = tray.getBoundingClientRect();
    const f = floor.getBoundingClientRect();
    const rim = f.top - t.top;
    const h = Math.min(TAG_MAX, Math.max(TAG_MIN, rim * 0.72));
    const top =
      rim >= TAG_MIN ? (t.top + f.top - h) / 2 : t.top - b.top >= h + 8 ? t.top - h - 6 : t.top + 4;
    const inset = Math.max(f.left - t.left, h / 2);
    for (const e of [tag, btn]) {
      e.style.top = px(top - b.top);
      e.style.height = px(h);
      e.style.fontSize = px(h * 0.5);
    }
    tag.style.left = px(t.left + inset - b.left);
    btn.style.right = px(b.right - t.right + inset);
  }
}
