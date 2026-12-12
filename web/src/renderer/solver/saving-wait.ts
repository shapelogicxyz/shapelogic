// SPDX-License-Identifier: GPL-3.0-or-later
//
// The wait while the solves a close paused write the work of their moves
// (SLIDE-PAUSE-KEEP-WORK-PLAN D.7, and Audit D's fixes): Close Now, a quit
// that closes at once, an OS shutdown, a close's Save and New or Open pause
// every run under way and wait here for the runs' end, the Saving dialog
// showing once the writing will take more than about 2 s or has taken that
// long (saving-text.ts has its words and timer, saving-dialog.ts draws it).
//
// The hang guard runs from before the pause calls are answered: a wait
// goes on as long as a run tells work (engine/work-mark.ts) and is given
// up once none has for SAVING_HANG_MS, so an engine that never answers
// solve.pause does not hold a window, or an OS shutdown, for ever (Audit
// D's S2). A second close while the dialog shows (a shutdown's or the
// window's beside New's) joins the wait (Audit D's M7): one dialog, in the
// words of the strongest verb (quit, close, then the puzzle's close), with
// the drop's Now while any of them may leave; each ends as it asked: Drop
// This Move lets go at once only those that may leave (no Save follows),
// after its calls are answered or DROP_WAIT_MS, the others waiting for the
// runs' end. DOM-free, for the unit tests: the dialog is a `SavingView`.

import { EngineError } from '../../engine/errors.ts';
import type { CloseVerb } from './move-end-text.ts';
import { savingButtons, savingLine, savingTitle, SavingWatch } from './saving-text.ts';
import type { SavingButton, SavingRun } from './saving-text.ts';

/** How often the wait reads the runs and counts down. */
export const SAVING_TICK_MS = 250;

/** How long a drop's calls are waited for before the windows that may leave go all the same (an engine that does not answer). */
export const DROP_WAIT_MS = 2000;

/**
 * How a wait while saving ended: every run ended (and the snapshot shows
 * it); dropped (the drop asked where the close may go at once: the runs
 * not waited for); hung (no run told work for SAVING_HANG_MS).
 */
export type SavingEnd = 'ended' | 'dropped' | 'hung';

/** What a close asks of the wait. */
export interface SavingAsk {
  verb: CloseVerb;
  /** The close may go without waiting for the runs' end (no Save follows). */
  leaves: boolean;
  /** The dialog shows (a window's close says it waits: a quit goes on to the next window). */
  shown?: () => void;
}

/** What the wait needs of the Solver. */
export interface SavingWaitHost {
  /** The runs of these problems still under way, with their last progress (none once the document has gone). */
  runs(problems: readonly string[]): SavingRun[];
  /** Resolves once every one of these runs has ended and the snapshot shows it (or the document has gone). */
  ended(problems: readonly string[]): Promise<unknown>;
  /** Tells each of these runs still stopping to keep nothing of its move (solve.pause dropMove). */
  drop(problems: readonly string[]): Promise<void>;
}

/** The Saving dialog, as the wait drives it (saving-dialog.ts; the tests' own). */
export interface SavingView {
  /** Shows it; `answer` is called with the key of a button pressed (it stays open). */
  open(title: string, line: string, buttons: SavingButton[], answer: (key: string) => void): void;
  /** Its words as they stand now. */
  render(title: string, line: string, buttons: SavingButton[]): void;
  close(): void;
}

/**
 * Each run paused (solve.pause through `pause`), side by side: a run ended
 * meanwhile is no error (invalid_state: nothing to pause; decision 0011,
 * never retried); any other refusal is thrown.
 */
export async function pauseEvery(
  problems: readonly string[],
  pause: (problem: string) => Promise<unknown>,
): Promise<void> {
  await Promise.all(
    problems.map(async (problem) => {
      try {
        await pause(problem);
      } catch (e) {
        if (!(e instanceof EngineError && e.errc === 'invalid_state')) {
          throw e;
        }
      }
    }),
  );
}

/** A close joined to the wait: what it asked, whether its pause calls are answered, and its end. */
interface Joiner {
  ask: SavingAsk;
  paused: boolean;
  resolve: (end: SavingEnd) => void;
  reject: (e: unknown) => void;
}

/** quit, then close, then the puzzle's close: the dialog speaks for the strongest. */
const STRENGTH: Readonly<Record<CloseVerb, number>> = { quit: 2, close: 1, replace: 0 };

/** The wait itself, made as the first close's pause calls are sent; over once every close joined to it has ended. */
export class SavingWait {
  private readonly host: SavingWaitHost;
  private readonly view: SavingView;
  private readonly now: () => number;
  private readonly watch: SavingWatch;
  private readonly problems: string[] = [];
  private readonly joiners: Joiner[] = [];
  private readonly timer: ReturnType<typeof setInterval>;
  /** The latest `ended` asked of the host, for the problems as they were then. */
  private endedAsk = 0;
  private allEnded = false;
  private shown = false;
  private dropped = false;
  private over_ = false;
  private readonly onOver: () => void;

  /**
   * The hang guard starts now (`now`: performance.now(), or the tests'
   * clock); `over` is called once every close joined has ended.
   */
  constructor(
    host: SavingWaitHost,
    view: SavingView,
    over: () => void,
    now: () => number = () => performance.now(),
  ) {
    this.host = host;
    this.view = view;
    this.onOver = over;
    this.now = now;
    this.watch = new SavingWatch(now());
    this.timer = setInterval(() => {
      this.tick();
    }, SAVING_TICK_MS);
  }

  /** Whether every close joined has ended (a new close makes a new wait). */
  get over(): boolean {
    return this.over_;
  }

  /**
   * A close's runs (`problems`) joined to the wait, its pause calls sent
   * (`paused`: a refusal rejects this close's end with it): how it ended.
   */
  join(ask: SavingAsk, problems: readonly string[], paused: Promise<unknown>): Promise<SavingEnd> {
    return new Promise<SavingEnd>((resolve, reject) => {
      const j: Joiner = { ask, paused: false, resolve, reject };
      this.joiners.push(j);
      const added = problems.filter((p) => !this.problems.includes(p));
      if (added.length > 0 || this.endedAsk === 0) {
        this.problems.push(...added);
        this.askEnded();
      }
      paused.then(
        () => {
          j.paused = true;
          this.check();
        },
        (e: unknown) => {
          if (this.leave(j)) {
            reject(e instanceof Error ? e : new Error(String(e)));
          }
        },
      );
      if (this.shown) {
        ask.shown?.();
        this.render();
      }
      this.tick();
    });
  }

  // The runs' end asked of the host, for every problem joined so far.
  private askEnded(): void {
    const ask = ++this.endedAsk;
    this.allEnded = false;
    void this.host.ended([...this.problems]).then(() => {
      if (ask === this.endedAsk) {
        this.allEnded = true;
        this.check();
      }
    });
  }

  // The closes whose pauses are answered end once the runs have ended.
  private check(): void {
    if (this.over_ || !this.allEnded) {
      return;
    }
    for (const j of this.joiners.filter((x) => x.paused)) {
      this.end(j, 'ended');
    }
  }

  private tick(): void {
    if (this.over_) {
      return;
    }
    const now = this.now();
    this.watch.update(this.host.runs(this.problems), now);
    if (this.watch.hung(now)) {
      for (const j of [...this.joiners]) {
        this.end(j, 'hung');
      }
      return;
    }
    if (!this.shown && this.watch.shows(now)) {
      this.shown = true;
      this.view.open(this.title(), this.line(now), this.buttons(), (key) => {
        if (key === 'drop') {
          void this.drop();
        }
      });
      for (const j of this.joiners) {
        j.ask.shown?.();
      }
    } else if (this.shown) {
      this.render();
    }
  }

  // Drop This Move (or the verb's Now with no move to drop): each run
  // told to keep nothing of its move; the closes that may leave go once
  // the calls are answered (DROP_WAIT_MS at most), the others wait on.
  private async drop(): Promise<void> {
    if (this.dropped || this.over_) {
      return;
    }
    this.dropped = true;
    const told = this.host.drop([...this.problems]).catch(() => undefined);
    this.render();
    const leaving = this.joiners.filter((j) => j.ask.leaves);
    if (leaving.length === 0) {
      return;
    }
    // (the calls sent before the window goes; an engine that does not
    // answer them does not hold it)
    await Promise.race([told, new Promise((r) => setTimeout(r, DROP_WAIT_MS))]);
    for (const j of leaving) {
      this.end(j, 'dropped');
    }
  }

  private end(j: Joiner, end: SavingEnd): void {
    if (this.leave(j)) {
      j.resolve(end);
    }
  }

  // A close taken out of the wait (its end told by the caller): the wait
  // is over with the last; false when it had left already.
  private leave(j: Joiner): boolean {
    const i = this.joiners.indexOf(j);
    if (i < 0) {
      return false;
    }
    this.joiners.splice(i, 1);
    if (this.joiners.length === 0) {
      this.over_ = true;
      clearInterval(this.timer);
      if (this.shown) {
        this.view.close();
      }
      this.onOver();
    } else if (this.shown) {
      this.render();
    }
    return true;
  }

  private render(): void {
    if (!this.over_) {
      this.view.render(this.title(), this.line(this.now()), this.buttons());
    }
  }

  private verb(): CloseVerb {
    let v: CloseVerb = 'replace';
    for (const j of this.joiners) {
      if (STRENGTH[j.ask.verb] > STRENGTH[v]) {
        v = j.ask.verb;
      }
    }
    return v;
  }

  private title(): string {
    return savingTitle(this.watch.moves, this.watch.runCount);
  }

  private line(now: number): string {
    return savingLine(this.watch.leftMs(now));
  }

  private buttons(): SavingButton[] {
    const leaves = this.joiners.some((j) => j.ask.leaves);
    return savingButtons(
      this.verb(),
      this.dropped ? 0 : this.watch.moves.length,
      leaves && !this.dropped,
    );
  }
}

/**
 * The one wait at a time of a document (Workspace.pauseAll's): a close
 * while one is under way joins it (Audit D's M7); a new one once it is
 * over, or in another document.
 */
export class SavingWaits {
  private live: { generation: number; wait: SavingWait } | null = null;

  /** The wait under way in this document, else a new one (`make`, told what to call once it is over). */
  of(generation: number, make: (over: () => void) => SavingWait): SavingWait {
    const live = this.live;
    if (live !== null && live.generation === generation && !live.wait.over) {
      return live.wait;
    }
    const entry: { generation: number; wait: SavingWait | null } = { generation, wait: null };
    const wait = make(() => {
      if (this.live?.wait === entry.wait) {
        this.live = null;
      }
    });
    entry.wait = wait;
    this.live = { generation, wait };
    return wait;
  }
}
