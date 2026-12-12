// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Saving dialog's words and timer (SLIDE-PAUSE-KEEP-WORK-PLAN D.7).
// Close Now, a quit that closes at once and an OS shutdown pause every
// solve under way, and a sliding search's pause keeps the work of the move
// it cut short: its threads write what the move's blocks reached (the
// flush), then the search is saved; on a large board that takes many
// seconds. The window stays while they write, and when the writing will
// take more than SAVING_SHOW_MS (or has taken that long already) the
// dialog says so: "Saving move 179's work to disk", the time left counted
// down, Continue to Wait (the default) and Drop This Move and Quit Now.
//
// The time left is each run's flush and save left at their rates (the
// engine's slideStop: the bytes written of the bytes to write), the first
// estimates FLUSH_BYTES_PER_S and SAVE_BYTES_PER_S until a run's own rate
// is measured; the longest of the runs, reckoned again only when a run
// tells work and counted down between (the dialog reads the runs every
// tick, and a progress told again unchanged does not hold the countdown:
// Audit D's M6). A wait in which no run tells work (engine/work-mark.ts) for
// SAVING_HANG_MS is hung: the window closes all the same (the main
// process's own guard, main/stop-progress.ts, ends such an engine). DOM-free,
// for the unit tests; solver/saving-dialog.ts shows it.

import type { SolveProgress } from '../../engine/api.generated.ts';
import { workMark } from '../../engine/work-mark.ts';
import type { CloseVerb } from './move-end-text.ts';

/** How long the writing must take (by the estimate, or by the clock) before the dialog shows. */
export const SAVING_SHOW_MS = 2000;

/**
 * The first estimate of a flush's rate, in bytes of keys a second (stage
 * M's and D.2's measurements: 0.9 to 1.2 GB a second on ten threads).
 */
export const FLUSH_BYTES_PER_S = 1.0e9;

/**
 * The first estimate of a stop's save, in bytes of sets a second (stage
 * M: a stop's save wrote 2.4 GB in 31.8 s).
 */
export const SAVE_BYTES_PER_S = 75e6;

/** How long no run may tell work before the wait is given up as hung (the main process's STOP_QUIET_MS). */
export const SAVING_HANG_MS = 15_000;

/** How much of a flush or a save must be timed before its own rate replaces the first estimate. */
const RATE_AFTER_MS = 500;

/** A run waited for: its problem and its last progress (null: none told yet). */
export interface SavingRun {
  problem: string;
  progress: SolveProgress | null;
}

/** Where a run's flush or save began to be timed: its bytes written then, and when. */
interface Since {
  bytes: number;
  at: number;
}

/** What is known of a run's writing. */
interface RunWriting {
  /** Its work mark at the last update. */
  mark: string;
  /** What its time left was last reckoned from (the work mark and the totals to write). */
  reckoned: string;
  flushFrom: Since | null;
  saveFrom: Since | null;
  flushRate: number | null;
  saveRate: number | null;
  /** Its time left as last reckoned, and when (counted down from then); null where nothing tells it. */
  left: { ms: number; at: number } | null;
}

/** The rate (bytes a second) from `from` to `bytes` now, once long enough; null before. */
function rateSince(from: Since | null, bytes: number, now: number): number | null {
  if (from === null || now - from.at < RATE_AFTER_MS || bytes <= from.bytes) {
    return null;
  }
  return ((bytes - from.bytes) * 1000) / (now - from.at);
}

/**
 * How long a run's stop has left to write, from its slideStop: the flush's
 * bytes left at the flush's rate and the save's at the save's; null where
 * nothing tells (no slideStop, or a stop that has not begun to write and
 * knows no save yet: winding down).
 */
export function stopLeftMs(
  stop: SolveProgress['slideStop'],
  flushRate: number = FLUSH_BYTES_PER_S,
  saveRate: number = SAVE_BYTES_PER_S,
): number | null {
  if (stop === null || (!stop.flushing && !stop.saving && stop.totalBytes === 0)) {
    return null;
  }
  const flushLeft = stop.flushing ? Math.max(0, stop.flushTotalBytes - stop.flushDoneBytes) : 0;
  const saveLeft = Math.max(0, stop.totalBytes - stop.doneBytes);
  return (flushLeft * 1000) / flushRate + (saveLeft * 1000) / saveRate;
}

/**
 * The runs' writing, from their progress as it comes (`update`, as often
 * as the caller likes): the time left, reckoned when a run tells work and
 * counted down between (`leftMs`), whether the dialog shows, whether the
 * wait is hung, and the moves whose work is written.
 */
export class SavingWatch {
  private readonly started: number;
  private lastWorkAt: number;
  private readonly runs = new Map<string, RunWriting>();
  /** The runs of the last update that told a progress. */
  private current: RunWriting[] = [];
  private moves_: number[] = [];
  private count = 0;

  /** The wait began at `now` (a performance.now() time, as every time given it). */
  constructor(now: number) {
    this.started = now;
    this.lastWorkAt = now;
  }

  /** The runs still waited for, as they stand at `now`. */
  update(runs: readonly SavingRun[], now: number): void {
    this.count = runs.length;
    const moves = new Set<number>();
    const current: RunWriting[] = [];
    for (const r of runs) {
      const p = r.progress;
      if (p === null) {
        continue;
      }
      const mark = workMark(p);
      const stop = p.slideStop;
      const reckoned = JSON.stringify([mark, stop?.totalBytes, stop?.flushTotalBytes]);
      let w = this.runs.get(r.problem);
      if (w === undefined) {
        w = {
          mark,
          reckoned: '',
          flushFrom: null,
          saveFrom: null,
          flushRate: null,
          saveRate: null,
          left: null,
        };
        this.runs.set(r.problem, w);
      } else if (w.mark !== mark) {
        w.mark = mark;
        this.lastWorkAt = now;
      }
      current.push(w);
      if (stop?.move != null) {
        moves.add(stop.move);
      }
      if (w.reckoned === reckoned) {
        // nothing new told: its time left counts down from the last reckoning
        continue;
      }
      w.reckoned = reckoned;
      if (stop?.flushing === true) {
        w.flushFrom ??= { bytes: stop.flushDoneBytes, at: now };
        w.flushRate = rateSince(w.flushFrom, stop.flushDoneBytes, now) ?? w.flushRate;
      }
      if (stop?.saving === true) {
        w.saveFrom ??= { bytes: stop.doneBytes, at: now };
        w.saveRate = rateSince(w.saveFrom, stop.doneBytes, now) ?? w.saveRate;
      }
      const left = stopLeftMs(
        stop,
        w.flushRate ?? FLUSH_BYTES_PER_S,
        w.saveRate ?? SAVE_BYTES_PER_S,
      );
      w.left = left === null ? null : { ms: left, at: now };
    }
    this.current = current;
    this.moves_ = [...moves].sort((a, b) => a - b);
  }

  /** The time left at `now`: the longest run's, counted down since it was reckoned (0 once it has run out); null when not known. */
  leftMs(now: number): number | null {
    let longest: number | null = null;
    for (const w of this.current) {
      if (w.left !== null) {
        const ms = Math.max(0, w.left.ms - (now - w.left.at));
        longest = longest === null ? ms : Math.max(longest, ms);
      }
    }
    return longest;
  }

  /** Whether the dialog shows at `now`: the writing will take more than SAVING_SHOW_MS by a run's last reckoning, or has taken that long. */
  shows(now: number): boolean {
    return (
      now - this.started >= SAVING_SHOW_MS ||
      this.current.some((w) => w.left !== null && w.left.ms > SAVING_SHOW_MS)
    );
  }

  /** Whether no run has told work for SAVING_HANG_MS by `now` (the wait began as work). */
  hung(now: number): boolean {
    return now - this.lastWorkAt >= SAVING_HANG_MS;
  }

  /** The moves whose work the runs write (slideStop.move), each once, in order. */
  get moves(): readonly number[] {
    return this.moves_;
  }

  /** The runs waited for, at the last update. */
  get runCount(): number {
    return this.count;
  }
}

/** "179", "12 and 179", "3, 12 and 179". */
function listText(moves: readonly number[]): string {
  const names = moves.map((m) => m.toLocaleString('en-US'));
  return names.length <= 1
    ? (names[0] ?? '')
    : `${names.slice(0, -1).join(', ')} and ${names.at(-1) ?? ''}`;
}

/** The dialog's title: the moves whose work is written, or the searches. */
export function savingTitle(moves: readonly number[], runs: number): string {
  if (moves.length === 1) {
    return `Saving move ${listText(moves)}’s work to disk`;
  }
  if (moves.length > 1) {
    return `Saving the work of moves ${listText(moves)} to disk`;
  }
  return runs > 1 ? 'Saving the searches to disk' : 'Saving the search to disk';
}

/** m:ss (h:mm:ss from an hour), the seconds rounded up: "0:25", "1:05", "1:00:00". */
export function clockText(ms: number): string {
  const all = Math.max(0, Math.ceil(ms / 1000));
  const h = Math.floor(all / 3600);
  const m = Math.floor((all % 3600) / 60);
  const s = String(all % 60).padStart(2, '0');
  return h > 0 ? `${String(h)}:${String(m).padStart(2, '0')}:${s}` : `${String(m)}:${s}`;
}

/** The dialog's line of the time left (null: not known; 0: the estimate has run out). */
export function savingLine(leftMs: number | null): string {
  if (leftMs === null) {
    return 'Its time left is not known yet.';
  }
  if (leftMs <= 0) {
    return 'Taking longer than estimated.';
  }
  return `About ${clockText(leftMs)} left.`;
}

/** A button of the dialog (shell/dialog.ts' DialogButton, which the dialog's runner hands on). */
export interface SavingButton {
  key: 'wait' | 'drop';
  label: string;
  kind?: 'danger';
  default?: boolean;
  tip: string;
}

/** What the verb's Now does: "Close Now", "Quit Now" (a puzzle's close for New or Open: "Close Now"). */
const NOW: Readonly<Record<CloseVerb, string>> = {
  close: 'Close Now',
  quit: 'Quit Now',
  replace: 'Close Now',
};

/**
 * The dialog's buttons: Continue to Wait, the default, and the drop of the
 * moves whose work is written. With no move to drop, the verb's Now where
 * the window may go without waiting (`leaves`: no Save is to be written
 * once the solves have paused; the engine finishes saving by itself), and
 * else nothing more.
 */
export function savingButtons(verb: CloseVerb, moves: number, leaves: boolean): SavingButton[] {
  const now = NOW[verb];
  const what = verb === 'replace' ? 'the puzzle closes' : 'the window closes';
  const wait: SavingButton = {
    key: 'wait',
    label: 'Continue to Wait',
    default: true,
    tip: `Wait while the work is written: ${what} by itself once it is saved`,
  };
  if (moves === 0) {
    return leaves
      ? [
          wait,
          {
            key: 'drop',
            label: now,
            kind: 'danger',
            tip: `Do not wait: ${what} now, and the search finishes saving by itself`,
          },
        ]
      : [wait];
  }
  const it = moves === 1 ? 'the move' : 'the moves';
  return [
    wait,
    {
      key: 'drop',
      label: `Drop ${moves === 1 ? 'This Move' : 'These Moves'}${leaves ? ` and ${now}` : ''}`,
      kind: 'danger',
      tip: `Keep nothing of ${it} under way: the search is saved at its last whole move, which Continue makes again, and ${leaves ? `${what} now` : `${what} once it is saved`}`,
    },
  ];
}
