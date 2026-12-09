// SPDX-License-Identifier: GPL-3.0-or-later
//
// Several questions or notices that one action raised, in ONE dialog of
// dialog.ts (not in the mockup or the original, which opened a message box
// for each): small numbered tabs at the top name every question from the
// start ("1 of 2" beside the title), and one question is shown at a time
// with its own text and buttons. Answering one moves to the next one not
// answered yet, and the dialog closes once each has its answer; an answer
// that makes the others moot (the Undo of the edit they are about) closes
// it at once. The tabs, or ← and → (the keys table's `move.back` and
// `move.forward`), move between them; Esc and a click beside it close it
// with the questions not answered left null, which each caller reads as
// its default. A stepped dialog rather than one card with every question
// on it: a question can be long (a list, a checkbox), and one at a time
// keeps the buttons beside the words they answer.

import './questions.css';
import type { DialogButton } from './dialog.ts';
import { buttonHtml, openDialog } from './dialog.ts';
import { esc } from './html.ts';
import { actionOf } from './keys.ts';

/** One question of a dialog of several. */
export interface Question {
  /** Its tab's name, short ("Solutions removed"). */
  tab: string;
  /** Its words: HTML, already escaped. */
  body: string;
  /** Its buttons, in its own row below the words; the default has the focus. */
  buttons: readonly DialogButton[];
  /** Whether an answer makes the questions left moot: the dialog closes on it. */
  closesRest?: (key: string) => boolean;
  /** Reads the question's controls (a checkbox) when it is answered. */
  onAnswer?: (key: string, step: HTMLElement) => void;
}

/** The words beside the title: which question is shown, of how many. */
export function stepCount(at: number, of: number): string {
  return `${String(at + 1)} of ${String(of)}`;
}

/** A question's tab: its number, its name, a check once answered. */
function tabHtml(id: string, q: Question, i: number): string {
  return `<button type="button" class="qs-tab${i === 0 ? ' on' : ''}" role="tab" id="${esc(id)}-tab-${String(i)}" data-step="${String(i)}" aria-selected="${String(i === 0)}" aria-controls="${esc(id)}-step-${String(i)}" tabindex="${i === 0 ? '0' : '-1'}"><span class="qs-n">${String(i + 1)}</span>${esc(q.tab)}</button>`;
}

/** A question's words and its row of buttons (keys made unique: the step, then the key). */
function stepHtml(id: string, q: Question, i: number): string {
  const buttons = q.buttons.map((b) => buttonHtml({ ...b, key: `${String(i)}:${b.key}` }));
  return `<div class="qs-step" role="tabpanel" id="${esc(id)}-step-${String(i)}" aria-labelledby="${esc(id)}-tab-${String(i)}" data-step="${String(i)}"${i === 0 ? '' : ' hidden'}>${q.body}<div class="bt">${buttons.join('')}</div></div>`;
}

/** The dialog's body: the tabs, then each question's words and buttons, the first shown. */
export function questionsHtml(id: string, title: string, questions: readonly Question[]): string {
  return `<div class="qs-tabs" role="tablist" aria-label="${esc(title)}">${questions.map((q, i) => tabHtml(id, q, i)).join('')}</div>${questions.map((q, i) => stepHtml(id, q, i)).join('')}`;
}

/**
 * Asks several questions in one dialog, one at a time behind numbered tabs;
 * resolves with each question's answer (the key of its button), null for
 * one not answered (Esc, or closed by another's `closesRest`).
 */
export async function askQuestions(
  id: string,
  title: string,
  questions: readonly Question[],
): Promise<(string | null)[]> {
  const answers: (string | null)[] = questions.map(() => null);
  let at = 0;
  let el: HTMLElement | null = null;
  const show = (i: number): void => {
    if (el === null || i < 0 || i >= questions.length) {
      return;
    }
    at = i;
    for (const t of el.querySelectorAll<HTMLElement>('.qs-tab')) {
      const on = t.dataset.step === String(i);
      t.classList.toggle('on', on);
      t.setAttribute('aria-selected', String(on));
      t.tabIndex = on ? 0 : -1;
    }
    for (const s of el.querySelectorAll<HTMLElement>('.qs-step')) {
      s.hidden = s.dataset.step !== String(i);
    }
    const count = el.querySelector('.qs-count');
    if (count !== null) {
      count.textContent = stepCount(i, questions.length);
    }
    const q = questions[i];
    const def = q?.buttons.find((b) => b.default === true) ?? q?.buttons[0];
    if (def !== undefined) {
      el.querySelector<HTMLElement>(`[data-x="${CSS.escape(`${String(i)}:${def.key}`)}"]`)?.focus();
    }
  };
  const answered = openDialog({
    id,
    title,
    head: `<span class="qs-count" aria-live="polite">${esc(stepCount(0, questions.length))}</span>`,
    body: questionsHtml(id, title, questions),
    buttons: [],
    onAnswer: (key, root) => {
      if (key === null) {
        return undefined;
      }
      const cut = key.indexOf(':');
      const i = Number(key.slice(0, cut));
      const k = key.slice(cut + 1);
      const q = questions[i];
      if (q === undefined) {
        return undefined;
      }
      answers[i] = k;
      const step = root.querySelector<HTMLElement>(`.qs-step[data-step="${String(i)}"]`);
      if (step !== null) {
        q.onAnswer?.(k, step);
      }
      root.querySelector(`.qs-tab[data-step="${String(i)}"]`)?.classList.add('done');
      if (q.closesRest?.(k) === true) {
        return undefined;
      }
      // the next one not answered, after this one and then from the first
      const order = [...questions.keys()].map((n) => (i + 1 + n) % questions.length);
      const next = order.find((n) => answers[n] === null);
      if (next === undefined) {
        return undefined;
      }
      show(next);
      return false;
    },
  });
  // openDialog has put the card in place by now
  el = document.getElementById(id);
  el?.addEventListener('click', (e) => {
    const tab = (e.target as Element).closest<HTMLElement>('.qs-tab');
    if (tab !== null) {
      show(Number(tab.dataset.step));
    }
  });
  el?.addEventListener('keydown', (e) => {
    if (e.target instanceof HTMLInputElement && e.target.type !== 'checkbox') {
      return;
    }
    const action = actionOf(e);
    if (action === 'move.back' || action === 'move.forward') {
      e.preventDefault();
      show(Math.min(questions.length - 1, Math.max(0, at + (action === 'move.back' ? -1 : 1))));
    }
  });
  show(0);
  await answered;
  return answers;
}
