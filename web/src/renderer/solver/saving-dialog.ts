// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Saving dialog (SLIDE-PAUSE-KEEP-WORK-PLAN D.7): while the solves a
// close paused write the work of their moves, shown once the writing will
// take more than about 2 s or has taken that long (saving-text.ts has its
// words and timer). "Saving move 179's work to disk", the time left counted
// down each second, Continue to Wait (the default: the dialog stays) and
// Drop This Move and Quit Now: each run still stopping is told to keep
// nothing of its move (solve.pause dropMove: the engine saves the search
// at its last whole move), and the window goes at once; where a Save is
// to be written after the pause the dialog stays until the runs have
// ended. It closes itself when they have ended, and the wait ends too
// when no run has told work for 15 s (hung: the window goes, and the main
// process ends a hung engine).

import { buttonHtml, closeDialog, openDialog } from '../shell/dialog.ts';
import type { CloseVerb } from './move-end-text.ts';
import { savingButtons, savingLine, savingTitle, SavingWatch } from './saving-text.ts';
import type { SavingButton, SavingRun } from './saving-text.ts';

/** The dialog's element id (the tests find it by it). */
export const SAVING_DIALOG = 'savingDlg';

/** How often the dialog reads the runs and counts down. */
const TICK_MS = 250;

/** How long a drop's calls are waited for before the window goes all the same (an engine that does not answer). */
const DROP_WAIT_MS = 2000;

/**
 * How a wait while saving ended: every run ended; dropped (the drop asked
 * where the window may go at once: the runs not waited for); hung (no run
 * told work for SAVING_HANG_MS).
 */
export type SavingEnd = 'ended' | 'dropped' | 'hung';

/** What a wait while saving needs. */
export interface SavingWait {
  verb: CloseVerb;
  /** The window may go without waiting for the runs' end (no Save follows). */
  leaves: boolean;
  /** The runs still waited for, with their last progress. */
  runs(): SavingRun[];
  /** Resolves once every run has ended. */
  ended: Promise<unknown>;
  /** Tells each run still stopping to keep nothing of its move (solve.pause dropMove). */
  drop(): Promise<void>;
  /** The dialog shows (a window's close says it waits: a quit goes on to the next window). */
  shown?(): void;
}

/** The dialog's element, while it is open. */
function dialogEl(): HTMLElement | null {
  return document.getElementById(SAVING_DIALOG);
}

/**
 * Waits for the runs' end, showing the Saving dialog while they write as
 * the module's comment says; how the wait ended.
 */
export function waitWhileSaving(w: SavingWait): Promise<SavingEnd> {
  const watch = new SavingWatch(performance.now());
  return new Promise((resolve) => {
    let shown = false;
    let over = false;
    let dropped = false;
    let lastButtons = '';
    const buttons = (): SavingButton[] =>
      savingButtons(w.verb, dropped ? 0 : watch.moves.length, w.leaves && !dropped);
    const finish = (end: SavingEnd): void => {
      if (over) {
        return;
      }
      over = true;
      window.clearInterval(timer);
      closeDialog(SAVING_DIALOG);
      resolve(end);
    };
    const drop = async (): Promise<void> => {
      dropped = true;
      const told = w.drop().catch(() => undefined);
      if (!w.leaves) {
        render();
        return;
      }
      // (the calls sent before the window goes; an engine that does not
      // answer them does not hold it)
      await Promise.race([told, new Promise((r) => window.setTimeout(r, DROP_WAIT_MS))]);
      finish('dropped');
    };
    const render = (): void => {
      const el = dialogEl();
      if (el === null) {
        return;
      }
      const now = performance.now();
      const title = savingTitle(watch.moves, watch.runCount);
      const head = el.querySelector('h3');
      if (head !== null && head.textContent !== title) {
        head.textContent = title;
        el.querySelector('[role="dialog"]')?.setAttribute('aria-label', title);
      }
      const line = el.querySelector('[data-saving-left]');
      if (line !== null) {
        line.textContent = savingLine(watch.leftMs(now));
      }
      const b = buttons();
      const key = JSON.stringify(b);
      const bar = el.querySelector('.bt');
      if (bar !== null && key !== lastButtons) {
        lastButtons = key;
        bar.innerHTML = b.map(buttonHtml).join('');
      }
    };
    const open = (): void => {
      const b = buttons();
      lastButtons = JSON.stringify(b);
      void openDialog({
        id: SAVING_DIALOG,
        title: savingTitle(watch.moves, watch.runCount),
        body: '<p data-saving-left></p>',
        buttons: b,
        modalOnly: true,
        onAnswer: (key) => {
          if (key === 'drop' && !dropped) {
            void drop();
          }
          // (it stays: it closes itself when the wait ends)
          return false;
        },
      });
      render();
      w.shown?.();
    };
    const tick = (): void => {
      if (over) {
        return;
      }
      const now = performance.now();
      watch.update(w.runs(), now);
      if (watch.hung(now)) {
        finish('hung');
        return;
      }
      if (!shown && watch.shows(now)) {
        shown = true;
        open();
      } else if (shown) {
        render();
      }
    };
    const timer = window.setInterval(tick, TICK_MS);
    void Promise.resolve(w.ended).then(() => {
      finish('ended');
    });
    tick();
  });
}
