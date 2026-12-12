// SPDX-License-Identifier: GPL-3.0-or-later
//
// An engine that is ending, given the time its work takes
// (SLIDE-PAUSE-KEEP-WORK-PLAN D.7). A window that closes ends its engine,
// which pauses its solves as it goes; a sliding search's pause writes the
// work of the move it cut short, then saves the search, and on a large
// board that takes many seconds (half a minute and more). The host's kill
// after its grace (engine-host.ts, 10 s) and the quit's cap
// (engine-stops.ts, 15 s) cut that short, losing the move. Both are held
// now while the engine tells work: they fire at their own time, or
// STOP_QUIET_MS after the last work any of its runs told (a change of a
// solve.progress's work mark, engine/work-mark.ts), whichever is later. An
// engine that hangs tells none, and is ended as before. Free of Electron.

import type { SolveProgress } from '../engine/api.generated.ts';
import { workMark } from '../engine/work-mark.ts';

/** How long an ending engine may tell no work before it is ended by force, and a quit stops waiting for it. */
export const STOP_QUIET_MS = 15_000;

/** Whether an event's params are a solve.progress's. */
function isProgress(params: unknown): params is { problem: string; progress: SolveProgress } {
  return (
    typeof params === 'object' &&
    params !== null &&
    'problem' in params &&
    typeof params.problem === 'string' &&
    'progress' in params &&
    typeof params.progress === 'object' &&
    params.progress !== null
  );
}

/** The last work an engine's runs told: the solve.progress events whose work mark changed. */
export class WorkWatch {
  private readonly marks = new Map<string, string>();
  private last: number | null = null;

  /** An event of the engine's (any: those that are no solve.progress are left). */
  seen(event: string, params: unknown): void {
    if (event !== 'solve.progress' || !isProgress(params)) {
      return;
    }
    const mark = workMark(params.progress);
    if (this.marks.get(params.problem) !== mark) {
      this.marks.set(params.problem, mark);
      this.last = Date.now();
    }
  }

  /** When a run last told work (a Date.now() time); null before any did. */
  get lastWorkAt(): number | null {
    return this.last;
  }
}

/**
 * A deadline held while work is told: `fire` is called `graceMs` after it
 * was made, or `quietMs` after the last work (`lastWorkAt`, read when the
 * time comes), whichever is later; never once canceled.
 */
export class HeldDeadline {
  private readonly start = Date.now();
  private readonly graceMs: number;
  private readonly quietMs: number;
  private readonly lastWorkAt: () => number | null;
  private readonly fire: () => void;
  private timer: ReturnType<typeof setTimeout> | null = null;

  constructor(
    graceMs: number,
    lastWorkAt: () => number | null,
    fire: () => void,
    quietMs = STOP_QUIET_MS,
  ) {
    this.graceMs = graceMs;
    this.quietMs = quietMs;
    this.lastWorkAt = lastWorkAt;
    this.fire = fire;
    this.arm();
  }

  /** When it fires as the work stands now (a Date.now() time). */
  get due(): number {
    const last = this.lastWorkAt();
    return Math.max(this.start + this.graceMs, last === null ? 0 : last + this.quietMs);
  }

  /** It will not fire. */
  cancel(): void {
    if (this.timer !== null) {
      clearTimeout(this.timer);
      this.timer = null;
    }
  }

  private arm(): void {
    this.timer = setTimeout(
      () => {
        this.timer = null;
        if (Date.now() >= this.due) {
          this.fire();
        } else {
          this.arm();
        }
      },
      Math.max(0, this.due - Date.now()),
    );
  }
}
