// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Saving dialog as a wait draws it (solver/saving-dialog.ts, a
// SavingView; what it shows and when is saving-wait.ts', tested in
// tests/unit/renderer/saving-wait.test.ts): opened once as a question that
// must be answered, a button's key handed to the wait and the dialog kept
// open, its title, time left and buttons redrawn in place (the buttons
// only when they change), and closed by the wait. dialog.ts is a fake and
// the element a few stand-ins. (In tests/unit/dom: it imports renderer
// code that names the DOM's types.)

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';

import type { SavingButton } from '../../../src/renderer/solver/saving-text.ts';

interface Opened {
  id: string;
  title: string;
  body: string;
  buttons: SavingButton[];
  modalOnly?: boolean;
  onAnswer?: (key: string | null) => boolean | undefined;
}
const opened: Opened[] = [];
const closed: string[] = [];

vi.mock('../../../src/renderer/shell/dialog.ts', () => ({
  openDialog: (o: Opened) => {
    opened.push(o);
    return new Promise(() => undefined);
  },
  closeDialog: (id: string) => {
    closed.push(id);
  },
  buttonHtml: (b: SavingButton) => `[${b.label}]`,
}));

const { SAVING_DIALOG, savingDialog } =
  await import('../../../src/renderer/solver/saving-dialog.ts');

/** The open dialog's parts the view writes: its title, its label, its line, its bar. */
class Parts {
  h3 = { textContent: '' };
  card = { label: '', setAttribute: (_n: string, v: string) => (this.card.label = v) };
  left = { textContent: '' };
  bar = { innerHTML: '', writes: 0 };
  querySelector(s: string): unknown {
    switch (s) {
      case 'h3':
        return this.h3;
      case '[role="dialog"]':
        return this.card;
      case '[data-saving-left]':
        return this.left;
      case '.bt':
        return this.bar;
      default:
        return null;
    }
  }
}

const WAIT: SavingButton = { key: 'wait', label: 'Continue to Wait', default: true, tip: 'Wait' };
const DROP: SavingButton = {
  key: 'drop',
  label: 'Drop This Move and Quit Now',
  kind: 'danger',
  tip: 'Drop',
};

let parts: Parts | null = null;

beforeEach(() => {
  opened.length = 0;
  closed.length = 0;
  parts = null;
  vi.stubGlobal('document', {
    getElementById: (id: string) => (id === SAVING_DIALOG ? parts : null),
  });
});

afterEach(() => {
  vi.unstubAllGlobals();
});

describe('the Saving dialog (saving-dialog.ts)', () => {
  it('opens as a question that must be answered, hands a key to the wait and stays open', () => {
    const view = savingDialog();
    const keys: string[] = [];
    view.open('Saving move 179’s work to disk', 'About 0:20 left.', [WAIT, DROP], (k) =>
      keys.push(k),
    );
    expect(opened).toHaveLength(1);
    const o = opened[0];
    expect(o).toMatchObject({
      id: 'savingDlg',
      title: 'Saving move 179’s work to disk',
      body: '<p data-saving-left></p>',
      buttons: [WAIT, DROP],
      modalOnly: true,
    });
    expect(o?.onAnswer?.('drop')).toBe(false);
    expect(o?.onAnswer?.('wait')).toBe(false);
    expect(o?.onAnswer?.(null)).toBe(false);
    expect(keys).toEqual(['drop', 'wait']);
    view.close();
    expect(closed).toEqual(['savingDlg']);
  });

  it('redraws its title, time left and buttons in place, the buttons only when they change', () => {
    const view = savingDialog();
    view.open('Saving the search to disk', 'Its time left is not known yet.', [WAIT, DROP], () => {
      // (nothing pressed)
    });
    // the element appears once openDialog has made it
    const p = new Parts();
    parts = p;
    p.h3.textContent = 'Saving the search to disk';
    view.render('Saving move 179’s work to disk', 'About 0:20 left.', [WAIT, DROP]);
    expect(p.h3.textContent).toBe('Saving move 179’s work to disk');
    expect(p.card.label).toBe('Saving move 179’s work to disk');
    expect(p.left.textContent).toBe('About 0:20 left.');
    // the buttons it was opened with are not written again
    expect(p.bar.innerHTML).toBe('');
    view.render('Saving move 179’s work to disk', 'About 0:19 left.', [WAIT]);
    expect(p.left.textContent).toBe('About 0:19 left.');
    expect(p.bar.innerHTML).toBe('[Continue to Wait]');
    p.bar.innerHTML = 'untouched';
    view.render('Saving move 179’s work to disk', 'About 0:18 left.', [WAIT]);
    expect(p.bar.innerHTML).toBe('untouched');
    // gone: nothing to draw
    parts = null;
    expect(() => {
      view.render('x', 'y', [WAIT]);
    }).not.toThrow();
  });
});
