// SPDX-License-Identifier: GPL-3.0-or-later
//
// A run's work mark (SLIDE-PAUSE-KEEP-WORK-PLAN D.7): what of a solve's
// progress changes only as the run does work (its counters, the bytes its
// stop has written, its phase), never with the clock. A stop that tells
// progress is not hung: the main process holds an engine's kill while the
// mark of one of its runs changes (main/stop-progress.ts), and the Saving
// dialog's hang guard the same (solver/saving-text.ts). Platform-free.

import type { SolveProgress } from './api.generated.ts';

/**
 * The mark of a run's progress: equal for two progresses between which the
 * run did no work (its times and estimates left out), different once it
 * has done some.
 */
export function workMark(p: SolveProgress): string {
  const stop = p.slideStop;
  const move = p.slideMove;
  return JSON.stringify([
    p.stage,
    p.piece,
    p.iterations,
    p.assemblies,
    p.solutions,
    p.disasmCompleted,
    p.searched,
    p.searchDepth,
    p.searchTraced,
    p.prepare?.pass ?? null,
    p.prepare?.done ?? null,
    move?.level ?? null,
    move?.part ?? null,
    move?.done ?? null,
    p.slidePhase?.part ?? null,
    p.slidePhase?.done ?? null,
    p.slideRewrite?.written ?? null,
    stop?.saving ?? null,
    stop?.doneBytes ?? null,
    stop?.flushing ?? null,
    stop?.flushDoneBytes ?? null,
    stop?.move ?? null,
    stop?.dropped ?? null,
  ]);
}
