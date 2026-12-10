// SPDX-License-Identifier: GPL-3.0-or-later
//
// The question Pause, a window's close, the app's quit and closing the
// puzzle for another (New, Open, Import; stage 5 of
// docs/PLAN_FINISHED/SLIDE-RESUME-PAUSE-PLAN.md) ask while a solve runs, shown with the app's dialogs
// (shell/dialog.ts): the full question (Now, at the End of the Move,
// Cancel) or the short form where move-end-text.ts says to ask one, and
// the question asked again while a pause or a close waits for the end of
// the move (Keep Waiting, Now, take the wait back). The words, the buttons
// and the default are move-end-text.ts'; this only shows them and answers
// which button was pressed. Esc and a click beside the card answer what
// does nothing: Cancel, or Keep Waiting. What an answer does (the calls)
// is the caller's.

import { closeDialog, openDialog } from '../shell/dialog.ts';
import type { DialogButton } from '../shell/dialog.ts';
import { esc } from '../shell/dom.ts';
import { moveEndQuestion, pendingQuestion } from './move-end-text.ts';
import type {
  CloseVerb,
  MoveEndChoice,
  MoveEndQuestion,
  MoveEndSolve,
  MoveEndVerb,
} from './move-end-text.ts';

/** The question's dialog id (the e2e tests find its buttons by their answer: `[data-x="atEnd"]`). */
export const MOVE_END_DIALOG = 'moveEnd';

/** The id of the question asked while a pause or a close waits for the end of the move. */
export const MOVE_END_WAIT_DIALOG = 'moveEndWait';

/**
 * The close question's dialog id: apart from the Pause question's, which
 * closes when its run ends (closeMoveEndQuestion) and may be under it.
 */
export const MOVE_END_CLOSE_DIALOG = 'moveEndClose';

/**
 * The id of the question a close of the window asks while a close waits
 * for the end of the move (Keep Waiting, Close Now, Don't Close): apart
 * from the Pause question's, which closes when its own run ends.
 */
export const MOVE_END_CLOSE_WAIT_DIALOG = 'moveEndCloseWait';

/**
 * Shows a question and answers the button pressed; `escape` when it is
 * canceled (Esc, a click beside it) or closed by `closeMoveEndQuestion`.
 */
export async function askQuestion(
  id: string,
  q: MoveEndQuestion,
  escape: MoveEndChoice,
): Promise<MoveEndChoice> {
  const buttons: DialogButton[] = q.buttons.map((b) => ({
    key: b.key,
    label: b.label,
    tip: b.tip,
    ...(b.kind === undefined ? {} : { kind: b.kind }),
    ...(b.default === true ? { default: true } : {}),
  }));
  const key = await openDialog({
    id,
    title: q.title,
    body: q.paragraphs.map((p) => `<p>${esc(p)}</p>`).join(''),
    buttons,
  });
  return q.buttons.find((b) => b.key === key)?.key ?? escape;
}

/**
 * The question a verb asks of the solves under way (move-end-text.ts'
 * `moveEndQuestion`), and its answer: `now`, `atEnd` or `cancel`. Null
 * when none is asked (Pause: pause at once).
 */
export async function askMoveEnd(
  verb: MoveEndVerb,
  solves: readonly MoveEndSolve[],
  askAfterMs?: number,
): Promise<MoveEndChoice | null> {
  const q = moveEndQuestion(verb, solves, askAfterMs);
  return q === null ? null : askQuestion(MOVE_END_DIALOG, q, 'cancel');
}

/**
 * The question a close asks of the solves under way (shell/files.ts: the
 * window's close, a quit, New, Open, Import), before the unsaved-changes
 * question: `now` (Close Now, or the short form's Close), `atEnd` or
 * `cancel` (also Esc); null when no solve runs, so nothing is asked.
 */
export async function askClose(
  verb: CloseVerb,
  solves: readonly MoveEndSolve[],
  askAfterMs?: number,
): Promise<'now' | 'atEnd' | 'cancel' | null> {
  const q = moveEndQuestion(verb, solves, askAfterMs);
  if (q === null) {
    return null;
  }
  const a = await askQuestion(MOVE_END_CLOSE_DIALOG, q, 'cancel');
  return a === 'now' || a === 'atEnd' ? a : 'cancel';
}

/**
 * The question asked while a pause (a close) waits for the end of the
 * move and the verb is asked again: `keepWaiting` (the default, and Esc),
 * `now` or `takeBack`.
 */
export function askPending(verb: MoveEndVerb, s: MoveEndSolve): Promise<MoveEndChoice> {
  return askQuestion(MOVE_END_WAIT_DIALOG, pendingQuestion(verb, s), 'keepWaiting');
}

/**
 * The question a close of the window asks while a close (a quit, the
 * puzzle's close) waits for the end of the move, of the move that would
 * lose the most: `keepWaiting` (the default, and Esc), `now` or `takeBack`.
 * shell/files.ts closes it when the wait ends.
 */
export function askClosePending(verb: CloseVerb, s: MoveEndSolve): Promise<MoveEndChoice> {
  return askQuestion(MOVE_END_CLOSE_WAIT_DIALOG, pendingQuestion(verb, s), 'keepWaiting');
}

/**
 * Closes the question if it is open, as if canceled (its answer does
 * nothing): the run it asked about ended meanwhile.
 */
export function closeMoveEndQuestion(): void {
  closeDialog(MOVE_END_DIALOG);
  closeDialog(MOVE_END_WAIT_DIALOG);
}
