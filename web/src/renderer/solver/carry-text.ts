// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words around a paused sliding search carried on by a switch (to
// newest moves only, or as the relaxed puzzle: docs/PLAN_FINISHED/
// SLIDE-SWITCH-PLAN.md; the question before it is switch-offer.ts's): the
// flashes at the switch and at the deletion of the search it was made from
// (SolveProgress.slideCarriedFrom, slideFreed), Abort's question while such
// a run goes on, and what a note refusing such a search's path adds.
// DOM-free, for the unit tests.

import type { Methods } from '../../engine/api.generated.ts';
import { sizeText } from '../shell/cache-text.ts';
import { LABEL } from './option-text.ts';

/** What sliding.resumeAdvice says of a paused solve's saved search. */
export type ResumeAdvice = Methods['sliding.resumeAdvice']['result'];

/** "1,234". */
const n = (x: number): string => x.toLocaleString('en-US');

/** The move a saved search of these depths is carried on from: both ends' moves together. */
export function carriedMove(from: readonly [number, number]): number {
  return from[0] + from[1];
}

/** The flash once a run has carried the saved search on as the relaxed puzzle (slideCarriedFrom told). */
export function carriedFlash(from: readonly [number, number]): string {
  return `Carried on as the relaxed puzzle from move ${n(carriedMove(from))}, keeping only the newest moves`;
}

/**
 * The flash once the new search has deleted the saved search it was made
 * from (slideFreed told: its window, 0 for one that kept every level).
 */
export function freedFlash(bytes: number, window = 0): string {
  const which =
    window === 0
      ? 'The search that kept every level'
      : `The search that kept only its newest ${String(window)} levels at each end`;
  return `${which} is no longer needed: deleted, ${sizeText(bytes)} freed`;
}

/**
 * What an Abort would do to the paused search a run under way carries on by
 * a switch: keep it (only the new search goes), throw the whole solve away,
 * or not known (the engine could not be asked, while the app took the run
 * for one that may keep it).
 */
export type AbortKeeps = 'kept' | 'thrown' | 'unknown';

/**
 * Abort's answer from the engine's word (solve.status's abortKeepsPaused:
 * the saved search still there, which the app cannot tell itself, as the
 * deletion it saw is not told again after a restart; null: not read) and,
 * failing that, the app's own guess (`mayKeep`: a run it launched or saw
 * carried on so, no deletion seen).
 */
export function abortKeeps(engineSays: boolean | null, mayKeep: boolean): AbortKeeps {
  if (engineSays !== null) {
    return engineSays ? 'kept' : 'thrown';
  }
  return mayKeep ? 'unknown' : 'thrown';
}

/** Abort's question, by what it would do (abortKeeps). */
export function abortText(keeps: AbortKeeps): string {
  switch (keeps) {
    case 'kept':
      return 'Stop the search the switch made and throw it away. The paused search it was made from is kept as it was, and the solve stays paused: Continue carries it on again, and Abort then throws the whole solve away.';
    case 'unknown':
      return 'Stop the search the switch made and throw it away. The paused search it was made from is kept only if it has not been deleted yet (the new search deletes it once it no longer needs it), and the solve then stays paused; if it has been, the whole solve may be thrown away. This cannot be undone.';
    case 'thrown':
      return 'Stop the solve of this problem if it is running and throw away all of it: its solutions, the paused state and any saved search. This cannot be undone. Solve then starts it again from the beginning.';
  }
}

/**
 * What the engine's note says when a search made by the switch as the
 * relaxed puzzle was refused at its meeting (its path breaks the bound its
 * moves are held to) with the search that kept every level it was made
 * from still there: "… It is kept as it is, and so is the saved search it
 * was made from, in <folder>."
 */
const KEPT_BESIDE = 'and so is the saved search it was made from';

/** Whether a solve's note says the search that kept every level is kept beside a refused one. */
export function keptBeside(note: string): boolean {
  return note.includes(KEPT_BESIDE);
}

/**
 * A solve's note as its message box says it: after such a refusal, how the
 * saved search that kept every level is gone back to (Continue with the
 * Relaxed puzzle box off carries it on, while it is there: its
 * sliding.resumeAdvice is then savedAs full), and what Abort does.
 */
export function noteWithAdvice(note: string): string {
  return keptBeside(note)
    ? `${note}\n\nTo carry on the saved search that kept every level, turn ${LABEL.relaxed} off, then Continue. Abort throws both searches away.`
    : note;
}

/** The flash after an Abort that kept the paused search (the solve is paused after it). */
export const ABORT_KEPT_FLASH =
  'The search the switch made was aborted; the paused search it was made from is kept';
