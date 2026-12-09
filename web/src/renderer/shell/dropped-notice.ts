// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a change did beyond what was asked, told after it (not in the mockup
// or the original, which removed solutions without a word and told the
// rest in a message box each): the engine's words of the change
// (document.changed's `notice`: a sliding piece that lost its starts and
// goals) and the solutions and paused solves an edit of shapes removed
// (`dropped`, decision 0015 amended 2026-12-08), which the engine tells
// once the undo step is whole, so a stroke or a drag is told once, after
// its edit.end, and undo and redo are never told.
//
// The removed results' notice names the problems and what each lost
// (dropped-text.ts); Undo undoes the step as the undo key does
// (history.ts), bringing the solutions and the paused solves back;
// Continue (the default; Esc too) keeps the edit. Don't notify me again for
// this puzzle stops it for the document open in this window: a flag in the
// page's memory, never stored, that a document put in its place (New, Open,
// a recent file, an import, the rescue copy, the store's `generation`)
// turns off again; other windows keep their own. A change with both is one
// dialog of two questions (questions.ts), the removed results first: its
// Undo makes the other moot (the edit is put back) and closes the dialog.

import './dropped-notice.css';
import type { DroppedResults } from '../../engine/api.generated.ts';
import type { Store } from '../state/store.ts';
import { openDialog, tell } from './dialog.ts';
import type { DialogButton } from './dialog.ts';
import {
  CHANGE_NOTICE_TAB,
  droppedHtml,
  droppedLines,
  droppedTitle,
  noticesTitle,
} from './dropped-text.ts';
import { esc } from './html.ts';
import { undoStep } from './history.ts';
import { actionOf, keyLabel } from './keys.ts';
import { askQuestions } from './questions.ts';
import { flash } from './status.ts';

/** The removed results' notice alone. */
const ID = 'droppedNotice';
/** The removed results' notice and the engine's words, as one dialog of two questions. */
const BOTH_ID = 'changeNotices';

/** The document (the store's generation) in which Don't notify me again was ticked, or null. */
let quietIn: number | null = null;

function quiet(store: Store): boolean {
  return quietIn === store.generation;
}

/** The removed results' notice's buttons. */
function droppedButtons(): DialogButton[] {
  const undoKey = keyLabel('undo');
  return [
    {
      key: 'undo',
      label: 'Undo',
      tip: `Put the edit back, with the solutions and paused solves${undoKey === '' ? '' : ` (${undoKey})`}`,
    },
    {
      key: 'continue',
      label: 'Continue',
      kind: 'pri',
      default: true,
      tip: 'Keep the edit; the solutions stay removed',
    },
  ];
}

/** Turns the notice off for this document when its checkbox is ticked. */
function readQuiet(store: Store, generation: number, el: HTMLElement): void {
  if (el.querySelector<HTMLInputElement>('[data-quiet]')?.checked === true) {
    quietIn = generation;
  }
}

/**
 * Tells what a change removed, once the snapshot shows it, with the
 * engine's words of the change when it has them (`notice`).
 */
async function show(
  store: Store,
  revision: number,
  dropped: readonly DroppedResults[],
  notice: string | undefined,
): Promise<void> {
  const generation = store.generation;
  await store.whenRevision(revision);
  const snap = store.snapshot;
  if (generation !== store.generation || snap === null) {
    return;
  }
  const lines = quiet(store) ? [] : droppedLines(dropped, snap.problems);
  if (lines.length === 0) {
    if (notice !== undefined) {
      tell(notice);
    }
    return;
  }
  let undo: boolean;
  if (notice === undefined) {
    const answer = await openDialog({
      id: ID,
      title: droppedTitle(dropped),
      body: droppedHtml(lines),
      buttons: droppedButtons(),
      onAnswer: (_key, el) => {
        readQuiet(store, generation, el);
        return undefined;
      },
    });
    undo = answer === 'undo';
  } else {
    const [answer] = await askQuestions(BOTH_ID, noticesTitle(2), [
      {
        tab: droppedTitle(dropped),
        body: droppedHtml(lines),
        buttons: droppedButtons(),
        closesRest: (key) => key === 'undo',
        onAnswer: (_key, step) => {
          readQuiet(store, generation, step);
        },
      },
      {
        tab: CHANGE_NOTICE_TAB,
        body: `<p>${esc(notice)}</p>`,
        buttons: [{ key: 'ok', label: 'OK', kind: 'pri', default: true }],
      },
    ]);
    undo = answer === 'undo';
  }
  if (!undo) {
    return;
  }
  // only the step the notice is about: nothing came after it
  if (generation !== store.generation || store.snapshot?.revision !== revision) {
    flash('Not undone: the puzzle changed since', 4000);
    return;
  }
  await undoStep(store);
}

/** The undo key pressed in a notice of removed results presses its Undo. */
function undoByKey(e: KeyboardEvent): void {
  const open = [ID, BOTH_ID]
    .map((id) => document.getElementById(id))
    .find((el) => el?.contains(e.target as Node | null) === true);
  if (open === undefined || open === null || actionOf(e) !== 'undo') {
    return;
  }
  e.preventDefault();
  e.stopPropagation();
  open.querySelector<HTMLElement>('[data-x="undo"], [data-x$=":undo"]')?.click();
}

/** Listens to the changes, and tells what one removed and the engine's words of it. */
export function installChangeNotices(store: Store): void {
  document.addEventListener('keydown', undoByKey, true);
  store.subscribe((c) => {
    if (c.kind !== 'changed') {
      return;
    }
    const { notice, dropped } = c.change;
    if (dropped === undefined || dropped.length === 0 || quiet(store)) {
      if (notice !== undefined) {
        tell(notice);
      }
      return;
    }
    void show(store, c.change.revision, dropped, notice);
  });
}
