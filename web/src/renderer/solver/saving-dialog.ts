// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Saving dialog (SLIDE-PAUSE-KEEP-WORK-PLAN D.7): while the solves a
// close paused write the work of their moves, "Saving move 179's work to
// disk", the time left counted down each second, Continue to Wait (the
// default: the dialog stays) and Drop This Move and Quit Now (or Close
// Now; Drop This Move alone where a Save follows). When it shows, what its
// buttons do and when it closes is the wait's (saving-wait.ts, DOM-free);
// its words and timer are saving-text.ts'. This draws it: a SavingView.

import { buttonHtml, closeDialog, openDialog } from '../shell/dialog.ts';
import type { SavingButton } from './saving-text.ts';
import type { SavingView } from './saving-wait.ts';

/** The dialog's element id (the tests find it by it). */
export const SAVING_DIALOG = 'savingDlg';

/** The dialog's element, while it is open. */
function dialogEl(): HTMLElement | null {
  return document.getElementById(SAVING_DIALOG);
}

/** The Saving dialog as a wait shows it: opened once, its words redrawn in place, closed by the wait. */
export function savingDialog(): SavingView {
  let lastButtons = '';
  const render = (title: string, line: string, buttons: SavingButton[]): void => {
    const el = dialogEl();
    if (el === null) {
      return;
    }
    const head = el.querySelector('h3');
    if (head !== null && head.textContent !== title) {
      head.textContent = title;
      el.querySelector('[role="dialog"]')?.setAttribute('aria-label', title);
    }
    const left = el.querySelector('[data-saving-left]');
    if (left !== null) {
      left.textContent = line;
    }
    const key = JSON.stringify(buttons);
    const bar = el.querySelector('.bt');
    if (bar !== null && key !== lastButtons) {
      lastButtons = key;
      bar.innerHTML = buttons.map(buttonHtml).join('');
    }
  };
  return {
    open(title, line, buttons, answer) {
      lastButtons = JSON.stringify(buttons);
      void openDialog({
        id: SAVING_DIALOG,
        title,
        body: '<p data-saving-left></p>',
        buttons,
        modalOnly: true,
        onAnswer: (key) => {
          if (key !== null) {
            answer(key);
          }
          // (it stays: it closes itself when the wait ends)
          return false;
        },
      });
      render(title, line, buttons);
    },
    render,
    close() {
      closeDialog(SAVING_DIALOG);
    },
  };
}
