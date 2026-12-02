// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge page's congratulations dialog (docs/CHALLENGE-PLAN.md,
// stage 6): a native <dialog> opened with showModal(), so focus moves into
// it and stays there, and Esc is Skip. It says "Solved in N moves" with the
// solve time ("Solve time: 1:23", the one place the page shows it), then what became of the solve: being recorded, its rank once the
// API answered ("12th of 40 on 8 Heart: Board 1"), that the leaderboard
// could not be reached (with Retry), that it was refused, or, for a solve
// past the record limit, that it is not recorded. While the solve can be
// named, a labeled name field (the last name offered, its refusal in the
// line the field is described by) and Save name. Download my moves, See
// the leaderboard, Skip or Close. It draws a view the page gives it; what
// the buttons do is the page's (page.ts).

import { movesText } from '../renderer/play/game.ts';
import { byId } from '../renderer/shell/dom.ts';
import type { Challenge } from './challenges.ts';
import { clockText, ordinal } from './progress.ts';
import type { FullWhy } from './progress.ts';
import { MAX_LOG } from './solve-format.ts';

/** What became of the solve, as the dialog says it. */
export type DialogState =
  /** Being sent to the API. */
  | { kind: 'sending' }
  /** On the leaderboard. */
  | { kind: 'recorded'; rank: number; total: number; timed: boolean; name?: string }
  /** Not answered (status 0: no answer at all); kept to send again. */
  | { kind: 'unreachable'; status: number }
  /** Refused for good. */
  | { kind: 'refused'; reason: string }
  /** Past the record limit (`moves`), the log's (`log`) or the time's (`time`): never sent. */
  | { kind: 'unrecorded'; why: 'moves' | FullWhy };

/** What the dialog shows. */
export interface DialogView {
  /** The counted moves and the time of the solve. */
  moves: number;
  ms: number;
  state: DialogState;
}

/** What the dialog's buttons ask of the page. */
export interface DialogActions {
  /** Save a name for the recorded solve: the name as saved, or the line that says why not. */
  saveName(name: string): Promise<{ saved: string } | { why: string }>;
  /** Send the solve again. */
  retry(): void;
  /** Download the solve's moves (.slmoves). */
  download(): void;
}

/** What the dialog says of a solve the API refused, by the refusal's reason. */
export function refusalText(reason: string): string {
  switch (reason) {
    case 'duplicate':
      return 'These exact moves are on the leaderboard already, so this solve is not listed again.';
    case 'unknown_challenge':
    case 'unknown_puzzle':
      return 'This version of the puzzle no longer takes solves.';
    case 'over_limit':
      return 'The leaderboard did not take this solve: it has too many moves.';
    default:
      return `The leaderboard did not take this solve (${reason}).`;
  }
}

/** The dialog's line for an unrecorded solve. */
function unrecordedText(challenge: Challenge, why: 'moves' | FullWhy): string {
  switch (why) {
    case 'log':
      return `Games of over ${MAX_LOG.toLocaleString('en-US')} actions are not recorded on the leaderboard.`;
    case 'time':
      return 'Games of over a year from the first move are not recorded on the leaderboard.';
    case 'moves':
      return `Solves over ${challenge.recordLimit.toLocaleString('en-US')} moves are not recorded on the leaderboard.`;
  }
}

/** A note's text: a sentence, or its parts with a name apart. */
type NoteText = string | readonly (string | { name: string })[];

/** The note under the name field when nothing is wrong. */
const NAME_NOTE =
  'Shown on the leaderboard with your solve. Without one it is listed as Anonymous.';

/** The congratulations dialog of one challenge's page (index.html's #chDone). */
export class SolveDialog {
  private readonly challenge: Challenge;
  private readonly actions: DialogActions;
  private readonly dialog: HTMLDialogElement;
  private view: DialogView | null = null;
  private saving = false;
  private saved = false;

  constructor(challenge: Challenge, actions: DialogActions) {
    this.challenge = challenge;
    this.actions = actions;
    this.dialog = byId<HTMLDialogElement>('chDone');
    byId<HTMLAnchorElement>('chBoardLink').href =
      `/challenge/leaderboard/?c=${encodeURIComponent(challenge.id)}`;
    byId('chNameForm').addEventListener('submit', (e) => {
      e.preventDefault();
      void this.save();
    });
    byId('chName').addEventListener('input', () => {
      this.saved = false;
      this.note(this.view === null ? NAME_NOTE : this.nameNote(this.view.state), false);
    });
    byId('chRetry').addEventListener('click', () => {
      this.actions.retry();
    });
    byId('chDownload').addEventListener('click', () => {
      this.actions.download();
    });
    byId('chSkip').addEventListener('click', () => {
      this.dialog.close();
    });
  }

  /** Whether the dialog is open. */
  get isOpen(): boolean {
    return this.dialog.open;
  }

  /** Opens the dialog on `view`, the name field offered `name`, focus in it (or on Close). */
  open(view: DialogView, name: string): void {
    this.saved = false;
    const field = byId<HTMLInputElement>('chName');
    field.value = view.state.kind === 'recorded' ? (view.state.name ?? name) : name;
    this.note(NAME_NOTE, false);
    this.render(view);
    if (!this.dialog.open) {
      this.dialog.showModal();
    }
    const form = byId('chNameForm');
    (form.hidden ? byId('chSkip') : field).focus();
  }

  /** Draws `view` (what became of the solve may change while the dialog is open). */
  render(view: DialogView): void {
    this.view = view;
    const { state } = view;
    byId('chDoneTitle').textContent = `Solved in ${movesText(view.moves)}`;
    byId('chDoneTime').textContent = `Solve time: ${clockText(view.ms)}`;
    const status = byId('chDoneStatus');
    status.textContent = this.statusText(state);
    status.dataset.state = state.kind;
    const nameable =
      state.kind === 'sending' || state.kind === 'recorded' || state.kind === 'unreachable';
    byId('chNameForm').hidden = !nameable;
    byId<HTMLButtonElement>('chSaveName').disabled = state.kind !== 'recorded' || this.saving;
    if (nameable && !this.saving && byId('chNameNote').dataset.bad !== '1') {
      this.note(this.nameNote(state), false);
    }
    byId('chRetry').hidden = state.kind !== 'unreachable';
    byId('chBoardLink').hidden = state.kind === 'unrecorded';
    byId('chSkip').textContent =
      state.kind === 'refused' || state.kind === 'unrecorded' || this.saved ? 'Close' : 'Skip';
  }

  // the note under the name field when nothing is wrong; a name in it is its own part, drawn
  // in a <bdi> so a right-to-left name keeps the sentence around it in its order
  private nameNote(state: DialogState): NoteText {
    if (state.kind !== 'recorded') {
      return `${NAME_NOTE} It can be saved once the solve is recorded.`;
    }
    if (state.name === undefined) {
      return NAME_NOTE;
    }
    return this.saved
      ? ['Saved: your solve is listed as ', { name: state.name }, '.']
      : ['Listed as ', { name: state.name }, '. You can change it for a day.'];
  }

  // the line that says what became of the solve
  private statusText(state: DialogState): string {
    switch (state.kind) {
      case 'sending':
        return 'Recording your solve on the leaderboard…';
      case 'recorded':
        return `${ordinal(state.rank)} of ${String(state.total)} on ${this.challenge.title}.${
          state.timed
            ? ''
            : ' Recorded untimed: the leaderboard could not be reached at the first move.'
        }`;
      case 'unreachable':
        return state.status === 429
          ? 'The leaderboard is busy. Your solve is kept on this device: Retry in a minute, or it is sent on your next visit.'
          : 'Could not reach the leaderboard. Your solve is kept on this device: Retry, or it is sent on your next visit.';
      case 'refused':
        return refusalText(state.reason);
      case 'unrecorded':
        return unrecordedText(this.challenge, state.why);
    }
  }

  // the line under the name field; `bad` marks the field invalid
  private note(text: NoteText, bad: boolean): void {
    const note = byId('chNameNote');
    note.replaceChildren(
      ...(typeof text === 'string' ? [text] : text).map((part) => {
        if (typeof part === 'string') {
          return part;
        }
        const bdi = document.createElement('bdi');
        bdi.textContent = part.name;
        return bdi;
      }),
    );
    note.dataset.bad = bad ? '1' : '0';
    byId('chName').setAttribute('aria-invalid', String(bad));
  }

  // Save name: the page's answer in the note
  private async save(): Promise<void> {
    const asked = this.view;
    if (asked?.state.kind !== 'recorded' || this.saving) {
      return;
    }
    this.saving = true;
    byId<HTMLButtonElement>('chSaveName').disabled = true;
    this.note('Saving…', false);
    const field = byId<HTMLInputElement>('chName');
    let answer: { saved: string } | { why: string };
    try {
      answer = await this.actions.saveName(field.value);
    } finally {
      this.saving = false;
    }
    // the view drawn now: the page may have drawn another while the name was sent
    const view = this.view ?? asked;
    if ('why' in answer) {
      this.note(answer.why, true);
      this.render(view);
      field.focus();
      return;
    }
    this.saved = true;
    field.value = answer.saved;
    if (view.state.kind === 'recorded') {
      this.render({ ...view, state: { ...view.state, name: answer.saved } });
    }
  }
}
