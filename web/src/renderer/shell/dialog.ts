// SPDX-License-Identifier: GPL-3.0-or-later
//
// A modal dialog over the window (stage 6): the question about unsaved
// changes, the rescue copy's offer, the save point's offer, New's grid,
// the notes, Convert assemblies to pieces, the keyboard shortcuts (F1)
// and About. In the look of the mockup's confirmation (`askConfirm`, the
// `.cfm` card: a title, text, buttons on the right, the action in red or
// blue); one at a time, the newest on top. Esc and a click beside it
// cancel (unless it says otherwise), Tab stays inside it, Enter in a
// one-line field takes the default button, and the keyboard focus goes
// back to where it was when it closes. While one is open the keyboard
// map's keys do not act (keyboard.ts: `setModal`). A button with a
// description is listed as a row of the body (the button, its description
// beside it, and More info… opening its details in place), for a choice
// whose ways need saying to a user who does not know them; a question may
// keep what it leaves out behind a Details fold below its text.

import './dialog.css';
import { byId, esc } from './dom.ts';
import { addEscapeStep, ESC_ORDER } from './escape.ts';
import { closePop } from './popover.ts';

/** A button of a dialog. */
export interface DialogButton {
  /** What the dialog answers when it is pressed. */
  key: string;
  label: string;
  /** `pri` (blue) or `danger` (red); plain otherwise. */
  kind?: 'pri' | 'danger';
  /** Enter in a field presses it, and it has the focus first unless a field takes it. */
  default?: boolean;
  /** Its tooltip; Cancel, Close and OK have one of their own when it is left out. */
  tip?: string;
  /** Grayed: shown, never pressed (its tooltip says why). */
  disabled?: boolean;
  /**
   * A short, plain description: the button is listed as a row of the body
   * with these words beside it (`choiceRowsHtml`), not in the bar.
   */
  description?: string;
  /** Longer words behind the description's More info… link, opened in place. */
  details?: string;
}

/** The tooltips of the buttons most dialogs share. */
const SHARED_TIPS: Readonly<Record<string, string>> = {
  Cancel: 'Close this dialog without doing anything',
  Close: 'Close this window',
  OK: 'Accept and close this dialog',
  Ok: 'Close this message',
};

/** A dialog button's tooltip. */
function tipOf(b: DialogButton): string {
  return b.tip ?? SHARED_TIPS[b.label] ?? '';
}

/** A dialog button's element (questions.ts puts each step's in its own row). */
export function buttonHtml(b: DialogButton): string {
  return `<button class="btn${b.kind === undefined ? '' : ` ${b.kind}`}" data-x="${esc(b.key)}" title="${esc(tipOf(b))}"${b.disabled === true ? ' disabled' : ''}>${esc(b.label)}</button>`;
}

/**
 * The rows of the buttons that have a description, in their order: each
 * button, its description beside it, and where it has details a More info…
 * link at the description's end that opens them below it (`data-more`
 * names the details' id: the dialog's id, then the button's key).
 */
export function choiceRowsHtml(id: string, buttons: readonly DialogButton[]): string {
  const rows = buttons.map((b) => {
    const more = `${id}-more-${b.key}`;
    const link =
      b.details === undefined
        ? ''
        : ` <button type="button" class="dlg-more" data-more="${esc(more)}" aria-expanded="false" aria-controls="${esc(more)}">More info…</button>`;
    const details = b.details === undefined ? '' : detailsHtml(more, b.details);
    return `<div class="dlg-row${b.disabled === true ? ' off' : ''}">${buttonHtml(b)}<div class="dlg-desc"><p>${esc(b.description ?? '')}${link}</p>${details}</div></div>`;
  });
  return `<div class="dlg-rows">${rows.join('')}</div>`;
}

/** Details' words, hidden until their link opens them: a paragraph each, its newlines kept. */
function detailsHtml(id: string, text: string): string {
  return `<div class="dlg-details" id="${esc(id)}" hidden>${text
    .split('\n\n')
    .map((p) => `<p>${esc(p).replace(/\n/g, '<br>')}</p>`)
    .join('')}</div>`;
}

/** The label of a question's Details fold, closed and open. */
const FOLD_LABEL = { shut: 'Details', open: 'Hide Details' } as const;

/**
 * A question's Details fold, below its text: the Details link and the
 * words it opens in place (`data-more` names them: the dialog's id, then
 * "-details"), for what a short question leaves out (a folder, the disk).
 */
export function detailsFoldHtml(id: string, text: string): string {
  const box = `${id}-details`;
  return `<p class="dlg-fold"><button type="button" class="dlg-more" data-more="${esc(box)}" data-shut="${FOLD_LABEL.shut}" data-open="${FOLD_LABEL.open}" aria-expanded="false" aria-controls="${esc(box)}">${FOLD_LABEL.shut}</button></p>${detailsHtml(box, text)}`;
}

export interface DialogOptions {
  /** The dialog's element id (the tests find it by it). */
  id: string;
  title: string;
  /** The body: HTML, already escaped. */
  body: string;
  buttons: readonly DialogButton[];
  /** A wider card that scrolls (the keyboard shortcuts, the convert dialog). */
  wide?: boolean;
  /** HTML at the right of the title (the log's Pretty and Raw), already escaped. */
  head?: string;
  /** HTML at the left of the buttons, at the bottom (the log's line about reporting a problem), already escaped. */
  foot?: string;
  /**
   * A button was pressed: return false to keep the dialog open (a field
   * that is not right yet). Esc and a click beside the card answer null.
   */
  onAnswer?: (key: string | null, el: HTMLElement) => boolean | undefined;
  /** Esc and a click beside it do nothing (a question that must be answered). */
  modalOnly?: boolean;
}

interface Open {
  el: HTMLElement;
  options: DialogOptions;
  returnFocus: HTMLElement | null;
  done: (key: string | null) => void;
}

const stack: Open[] = [];

/** What waits for the last dialog to close (onDialogsClosed). */
const whenClosed: (() => void)[] = [];

/**
 * Runs `cb` once no dialog is open: at once when none is, else when the
 * last one closes (a command that replaces the document waits so, cleanup
 * item 6.2: the dialog would act on the new document's ids).
 */
export function onDialogsClosed(cb: () => void): void {
  if (stack.length === 0) {
    cb();
  } else {
    whenClosed.push(cb);
  }
}

// the last dialog closed: what waited for it runs, after the code that
// awaited the dialog's answer went on (it may open another: then it waits
// for that one too)
function closed(): void {
  if (stack.length > 0 || whenClosed.length === 0) {
    return;
  }
  window.setTimeout(() => {
    if (stack.length > 0) {
      return;
    }
    // one at a time: one that opens a dialog leaves the rest waiting for it
    while (stack.length === 0) {
      const cb = whenClosed.shift();
      if (cb === undefined) {
        break;
      }
      try {
        cb();
      } catch (e) {
        console.error('dialog: a callback for the dialogs closed threw', e);
      }
    }
  }, 0);
}

/**
 * The button of a warning or an error that opens View ▸ Log File Manager…
 * over it; the dialog stays open, to be answered once the log is read.
 * Left out where nothing opens the log (setLogViewer not called).
 */
export const VIEW_LOGS: DialogButton = {
  key: 'viewLogs',
  label: 'View Logs',
  tip: 'Open the Log File Manager: what ShapeLogic did and what went wrong',
};

/** The words of a warning or an error with View Logs. */
export const LOGS_HINT =
  'The log files can help to understand the problem further, or to ask for help: View Logs shows them.';

let logViewer: (() => void) | null = null;

/** What View Logs opens (the app's Log File Manager). */
export function setLogViewer(view: () => void): void {
  logViewer = view;
}

/** Whether a dialog is open (the keyboard map waits). */
export function dialogOpen(): boolean {
  return stack.length > 0;
}

/** The newest dialog's element, or null. */
export function topDialog(): HTMLElement | null {
  return stack.at(-1)?.el ?? null;
}

function close(o: Open, key: string | null): void {
  const i = stack.indexOf(o);
  if (i < 0) {
    return;
  }
  if (key === VIEW_LOGS.key) {
    // over the dialog, which stays open
    logViewer?.();
    return;
  }
  if (o.options.onAnswer?.(key, o.el) === false) {
    return;
  }
  stack.splice(i, 1);
  o.el.remove();
  const r = o.returnFocus;
  if (r?.isConnected === true) {
    r.focus({ preventScroll: true });
  }
  o.done(key);
  closed();
}

/**
 * Opens a dialog; resolves with the key of the button pressed, or null
 * when it was canceled (Esc, a click beside it) or closed by `closeDialog`.
 */
export function openDialog(options: DialogOptions): Promise<string | null> {
  return new Promise((done) => {
    // one of an id at a time
    const same = stack.find((o) => o.options.id === options.id);
    if (same !== undefined) {
      close(same, null);
    }
    // a menu open under it would be drawn over it (the popover is above the dialogs)
    closePop();
    const active = document.activeElement;
    const el = document.createElement('div');
    el.className = 'cfm-scrim dlg-scrim';
    el.id = options.id;
    const buttons = options.buttons.filter((b) => b.key !== VIEW_LOGS.key || logViewer !== null);
    const foot = options.foot === undefined ? '' : `<div class="dlg-foot">${options.foot}</div>`;
    // the buttons with a description are rows of the body, the others the bar
    const rowed = buttons.filter((b) => b.description !== undefined);
    const barred = buttons.filter((b) => b.description === undefined);
    const rows = rowed.length === 0 ? '' : choiceRowsHtml(options.id, rowed);
    const bar =
      barred.length === 0 && foot === ''
        ? ''
        : `<div class="bt">${foot}${barred.map(buttonHtml).join('')}</div>`;
    const wide = options.wide === true ? ' wide' : rowed.length > 0 ? ' rows' : '';
    el.innerHTML = `<div class="cfm${wide}" role="dialog" aria-modal="true" aria-label="${esc(options.title)}">${options.head === undefined ? `<h3>${esc(options.title)}</h3>` : `<div class="cfm-head"><h3>${esc(options.title)}</h3>${options.head}</div>`}<div class="cb">${options.body}${rows}</div>${bar}</div>`;
    byId('stage').appendChild(el);
    const o: Open = {
      el,
      options,
      returnFocus: active instanceof HTMLElement && active !== document.body ? active : null,
      done,
    };
    stack.push(o);
    el.addEventListener('click', (e) => {
      const more = (e.target as Element).closest<HTMLElement>('[data-more]');
      if (more !== null && el.contains(more)) {
        toggleDetails(el, more);
        return;
      }
      const b = (e.target as Element).closest<HTMLElement>('[data-x]');
      if (b !== null && el.contains(b)) {
        close(o, b.dataset.x ?? null);
      } else if (e.target === el && options.modalOnly !== true) {
        close(o, null);
      }
    });
    el.addEventListener('keydown', (e) => {
      if (e.key === 'Tab') {
        trapTab(el, e);
      } else if (
        e.key === 'Enter' &&
        e.target instanceof HTMLInputElement &&
        e.target.type !== 'checkbox' &&
        e.target.type !== 'radio'
      ) {
        const def = options.buttons.find((b) => b.default === true && b.disabled !== true);
        if (def !== undefined) {
          e.preventDefault();
          close(o, def.key);
        }
      }
    });
    const field = el.querySelector<HTMLElement>('[data-focus]');
    const def =
      options.buttons.find((b) => b.default === true && b.disabled !== true) ??
      options.buttons.find((b) => b.disabled !== true);
    (
      field ??
      (def === undefined
        ? null
        : el.querySelector<HTMLElement>(`[data-x="${CSS.escape(def.key)}"]`))
    )?.focus();
  });
}

/** A row's More info… (or a question's Details) pressed: its details opened in place, or closed again. */
function toggleDetails(el: HTMLElement, more: HTMLElement): void {
  const box = el.querySelector<HTMLElement>(`#${CSS.escape(more.dataset.more ?? '')}`);
  if (box === null) {
    return;
  }
  const open = box.hidden;
  box.hidden = !open;
  // a row's link, or a question's Details fold (its labels on it)
  more.textContent = open
    ? (more.dataset.open ?? 'Less info')
    : (more.dataset.shut ?? 'More info…');
  more.setAttribute('aria-expanded', String(open));
}

/** Closes the dialog of an id, as if canceled. */
export function closeDialog(id: string): void {
  const o = stack.find((x) => x.options.id === id);
  if (o !== undefined) {
    stack.splice(stack.indexOf(o), 1);
    o.el.remove();
    o.done(null);
    closed();
  }
}

/** Text as a dialog's paragraph, its newlines kept; with View Logs among the buttons, its hint below. */
function textHtml(text: string, buttons: readonly DialogButton[]): string {
  const logs = logViewer !== null && buttons.some((b) => b.key === VIEW_LOGS.key);
  return (
    `<p>${esc(text).replace(/\n/g, '<br>')}</p>` +
    (logs ? `<p class="dlg-logs">${esc(LOGS_HINT)}</p>` : '')
  );
}

/** What else a question may have (askChoice). */
export interface ChoiceExtras {
  /** Esc and a click beside it do nothing (DialogOptions.modalOnly). */
  modalOnly?: boolean;
  /** The wider card whose text scrolls, for a long question. */
  wide?: boolean;
  /** Words behind a Details fold below the text (detailsFoldHtml); none when left out or empty. */
  details?: string;
  /**
   * HTML at the left of the bar, already escaped (a link that opens help
   * over the question, which stays unanswered).
   */
  foot?: string;
}

/**
 * A question with buttons; resolves with the key of the one pressed, or
 * null. With VIEW_LOGS among them, its hint is said below the text. Buttons
 * with a description are listed as rows below the text (choiceRowsHtml).
 * `extras`: modalOnly alone, or the ChoiceExtras.
 */
export function askChoice(
  id: string,
  title: string,
  text: string,
  buttons: readonly DialogButton[],
  extras: boolean | ChoiceExtras = false,
): Promise<string | null> {
  const x: ChoiceExtras = typeof extras === 'boolean' ? { modalOnly: extras } : extras;
  const fold = x.details === undefined || x.details === '' ? '' : detailsFoldHtml(id, x.details);
  return openDialog({
    id,
    title,
    body: textHtml(text, buttons) + fold,
    buttons,
    modalOnly: x.modalOnly === true,
    wide: x.wide === true,
    ...(x.foot === undefined ? {} : { foot: x.foot }),
  });
}

/** Keeps Tab inside `root` (a dialog): from the last control to the first, and back with Shift. */
export function trapTab(root: HTMLElement, e: KeyboardEvent): void {
  const all = [
    ...root.querySelectorAll<HTMLElement>(
      'button:not(:disabled),input:not(:disabled),select:not(:disabled),textarea,[tabindex="0"]',
    ),
  ].filter((x) => x.offsetParent !== null);
  const first = all[0];
  const last = all.at(-1);
  if (first === undefined || last === undefined) {
    return;
  }
  if (e.shiftKey && document.activeElement === first) {
    e.preventDefault();
    last.focus();
  } else if (!e.shiftKey && document.activeElement === last) {
    e.preventDefault();
    first.focus();
  }
}

const told: { text: string; logs: boolean }[] = [];

/**
 * A message box (the original's bt_message): the text and OK; `logs`, a
 * warning or an error, with View Logs too. Messages come one at a time, in
 * the order they were told.
 */
export function tell(text: string, logs = false): void {
  told.push({ text, logs });
  if (told.length === 1) {
    showTold();
  }
}

function showTold(): void {
  const t = told[0];
  if (t === undefined) {
    return;
  }
  const buttons: DialogButton[] = [
    ...(t.logs ? [VIEW_LOGS] : []),
    { key: 'ok', label: 'OK', kind: 'pri', default: true },
  ];
  void openDialog({
    id: 'notice',
    title: 'ShapeLogic',
    body: t.logs ? textHtml(t.text, buttons) : `<p>${esc(t.text)}</p>`,
    buttons,
  }).then(() => {
    told.shift();
    showTold();
  });
}

/** Esc cancels the newest dialog (one that must be answered stays). */
export function installDialogs(): void {
  addEscapeStep(ESC_ORDER.dialog - 2, () => {
    const o = stack.at(-1);
    if (o === undefined) {
      return false;
    }
    if (o.options.modalOnly !== true) {
      close(o, null);
    }
    return true;
  });
}
