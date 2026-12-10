// SPDX-License-Identifier: GPL-3.0-or-later
//
// The banner over the stage while a close (a quit, the puzzle's close for
// New, Open or Import) waits for the end of the move (docs/PLAN_REVIEW/
// SLIDE-RESUME-PAUSE-PLAN.md step 5.2, shell/files.ts): one line per solve
// waited for (move-end-text.ts' closeWaitLine), drawn again each second so
// that the time left counts down between progress reports, with the close's
// Now and its taking back (Close Now and Don't Close; Quit Now and Don't
// Quit). Not in the mockup or the original. Its words and buttons are given;
// this draws them and tells which button was pressed.

import './close-banner.css';
import type { MoveEndButton } from '../solver/move-end-text.ts';
import { buttonHtml } from './dialog.ts';
import { byId, esc, setHtml } from './dom.ts';

/** The banner's element id (the e2e tests find it, and its buttons by `[data-x]`). */
export const CLOSE_BANNER = 'closeWait';

/** What the banner shows, read again each second. */
export interface CloseBannerView {
  /** Its lines (one per solve waited for). */
  lines(): string[];
  /** Its buttons: `now` and `takeBack`. */
  buttons(): MoveEndButton[];
  /** A button pressed. */
  pressed(key: 'now' | 'takeBack'): void;
  /** Each second, before it is drawn (the wait looks whether it was taken back). */
  tick(): void;
}

/** The banner, shown until `remove`. */
export class CloseBanner {
  private readonly view: CloseBannerView;
  private readonly el: HTMLElement;
  private readonly timer: number;

  constructor(view: CloseBannerView) {
    this.view = view;
    document.getElementById(CLOSE_BANNER)?.remove();
    const el = document.createElement('div');
    el.id = CLOSE_BANNER;
    el.className = 'cw';
    el.setAttribute('role', 'status');
    el.innerHTML = '<div class="cw-lines" aria-live="polite"></div><div class="cw-buttons"></div>';
    el.addEventListener('click', (e) => {
      const b = (e.target as Element).closest<HTMLElement>('[data-x]');
      const key = b?.dataset.x;
      if (key === 'now' || key === 'takeBack') {
        this.view.pressed(key);
      }
    });
    byId('stage').append(el);
    this.el = el;
    this.render();
    this.timer = window.setInterval(() => {
      this.view.tick();
      this.render();
    }, 1000);
  }

  /** Draws the lines and the buttons again (the verb may have changed). */
  render(): void {
    const lines = this.el.querySelector<HTMLElement>('.cw-lines');
    const buttons = this.el.querySelector<HTMLElement>('.cw-buttons');
    if (lines !== null) {
      setHtml(
        lines,
        this.view
          .lines()
          .map((l) => `<p>${esc(l)}</p>`)
          .join(''),
      );
    }
    if (buttons !== null) {
      // (each button drawn as a dialog's, plain or danger)
      setHtml(
        buttons,
        this.view
          .buttons()
          .map((b) => buttonHtml({ ...b, default: false }))
          .join(''),
      );
    }
  }

  /** Takes the banner away. */
  remove(): void {
    window.clearInterval(this.timer);
    this.el.remove();
  }
}
