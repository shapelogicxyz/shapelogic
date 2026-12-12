// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pauses a close makes before the window or the puzzle goes (Files,
// shell/files.ts; SLIDE-PAUSE-KEEP-WORK-PLAN D.7, D.8 and Audit D's fixes):
// Close Now, the short form's Close, Quit Now and New or Open without a
// Save pause every run under way first (`pauseBeforeClosing`), a close's
// Save pauses them before it writes (`pauseBeforeSave`), and an OS
// shutdown asks nothing (`closeForShutdown`). Each waits through the
// Solver's pauseAll, which shows the Saving dialog while the pauses write
// the work of their moves, waits as long as a run tells work, and gives
// up after 15 s with none told, counted from before the pause calls are
// answered: so no close waits for ever on an engine that does not answer.
// A window's close tells the main process it waits once the dialog shows
// (`savingShown`: a quit goes on to the next window, and no native
// question comes). DOM-free, for the unit tests.

import type { CloseVerb } from '../solver/move-end-text.ts';
import type { SavingAsk, SavingEnd } from '../solver/saving-wait.ts';

/** What a close's pauses need of the window. */
export interface ClosePausesHost {
  /** The engine runs: a document is open. */
  readonly running: boolean;
  /** Whether a run is under way. */
  runsUnderWay(): boolean;
  /** Every run under way paused, and waited for (Workspace.pauseAll). */
  pauseAll(saving: SavingAsk): Promise<SavingEnd | 'gone'>;
  /** The close waiting for the end of the move (Close at End of Move), or null. */
  waiting(): { now(): Promise<void> } | null;
  /** The main process told: the page took the window's close. */
  closeTaken(): void;
  /** The main process told: the window's close waits on its own. */
  closeWaits(): void;
  /** The window closes. */
  closeWindow(): void;
  /** A refused pause's words (status.ts' errorText). */
  errorText(e: unknown): string | null;
}

/** A close's Save given up when no run told work for 15 s (the Saving dialog's hang guard). */
export const SOLVES_HUNG = 'The solves did not stop: nothing was heard of them for 15 seconds';

/**
 * What the Saving dialog does as it shows: a window's close tells the main
 * process it waits (a quit goes on to the next window meanwhile, and no
 * native question comes); a puzzle's close for New or Open nothing.
 */
export function savingShown(h: ClosePausesHost, verb: CloseVerb): { shown?: () => void } {
  return verb === 'replace'
    ? {}
    : {
        shown: () => {
          h.closeWaits();
        },
      };
}

/**
 * Close Now (the short form's Close, Quit Now): every run under way paused
 * before the window goes, so that a sliding search's pause writes the work
 * of the move it cut short while the window waits, the Saving dialog
 * showing where that takes more than about 2 s (Drop This Move and Quit
 * Now lets the window go at once). The window goes whatever happens: a
 * refused pause, a run that hangs, an engine gone (its end pauses the
 * runs, as it always did). Before New or Open (`replace`, D.8) the same,
 * the puzzle closing once the runs ended.
 */
export async function pauseBeforeClosing(h: ClosePausesHost, verb: CloseVerb): Promise<void> {
  if (!h.running || !h.runsUnderWay()) {
    return;
  }
  try {
    // (the puzzle's close for New or Open waits for the runs' end: the
    // engine would wait for it as the document is replaced)
    await h.pauseAll({ verb, leaves: verb !== 'replace', ...savingShown(h, verb) });
  } catch (e) {
    console.error('files: a pause before the window closes was refused', e);
  }
}

/**
 * A close's Save: the runs under way paused first and waited for, so that
 * the file holds each solve where it stopped (Audit S, finding 5). Write
 * once they have ended; else why the close is given up: a refused pause,
 * no work told for 15 s (the wait gives up as the rule says: waited for as
 * long as a run tells work), or null with the document gone.
 */
export async function pauseBeforeSave(
  h: ClosePausesHost,
  verb: CloseVerb,
): Promise<{ write: true } | { write: false; why: string | null }> {
  if (!h.runsUnderWay()) {
    return { write: true };
  }
  let end: SavingEnd | 'gone';
  try {
    end = await h.pauseAll({ verb, leaves: false, ...savingShown(h, verb) });
  } catch (e) {
    return { write: false, why: h.errorText(e) };
  }
  if (end === 'hung') {
    return { write: false, why: SOLVES_HUNG };
  }
  if (end === 'gone') {
    return { write: false, why: null };
  }
  return { write: true };
}

/**
 * An OS shutdown or logout (the main process's `shutdown`): nothing is
 * asked. A close waiting for the end of the move pauses its runs now
 * (Close Now: the work of their moves kept; not waited for alone, the
 * pauses below wait for every run with the hang guard); every run is
 * paused, the Saving dialog showing while they write; then the window
 * closes, the rescue copy kept as the main process's shutdown always kept
 * it (any question that was open goes with the window).
 */
export async function closeForShutdown(h: ClosePausesHost): Promise<void> {
  h.closeTaken();
  const w = h.waiting();
  if (w !== null) {
    w.now().catch((e: unknown) => {
      console.error('files: a pause at the shutdown was refused', e);
    });
  }
  if (h.running && h.runsUnderWay()) {
    try {
      await h.pauseAll({ verb: 'quit', leaves: true });
    } catch (e) {
      console.error('files: a pause at the shutdown was refused', e);
    }
  }
  h.closeWindow();
}
