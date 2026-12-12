// SPDX-License-Identifier: GPL-3.0-or-later
//
// A close that waits for the end of the move (docs/PLAN_REVIEW/
// SLIDE-RESUME-PAUSE-PLAN.md step 5.2, "While a close waits"): Close at End
// of Move (Quit at End of Move; Close at End of Move before New, Open or
// Import) answered, each sliding run the question found worth waiting for
// that can still wait is asked at once to pause at the end of its move
// (solve.pauseAtLevelEnd, `ask`), before the unsaved-changes question, so
// that the move named cannot end while it is answered (Audit B's finding
// 4). Once that answer is in, every other run under way is paused at once
// (`pauseOthers`), as Close Now would pause it, so that a Save after the
// wait holds each where it stopped; a Cancel there (or of Save As's path)
// takes the waits back (`giveUp`) and has paused nothing. The wait ends
// `ended` once every run waited for has ended (paused at its move's end, or
// finished, out of disk, failed, aborted), `now` on Close Now (each run
// still waited for paused at once, its move cut), or `takeBack` on Don't
// Close. A close taken back (Don't Close, the Cancel above, a wait the
// Pause button's Keep Searching took back: `check`) or given up after its
// wait (its Save failed: Audit B's finding 1; `giveUp`) takes each wait
// still kept back (`on: false`) and carries on again each run it paused,
// at once or at the end of its move, so that the window and the solves go
// on as before;
// never a run the user had paused, or asked to pause at the end of its
// move, before the close (Audit B's finding 2: such a run is not the
// close's to carry on). A run that cannot wait after all (its move ended
// and the next is not under way yet, or it is stopping) is paused at once
// in its place, and with no run to wait for the wait has ended as it
// began. What the window does meanwhile (the banner, the question asked
// again, the kept answer about unsaved changes) is shell/files.ts'; the
// calls are the Solver's (`CloseWaitHost`). DOM-free, for the unit tests.

import { cutMove, worthWaiting } from './move-end-text.ts';
import type { CutMove, MoveEndSolve } from './move-end-text.ts';

/** How a close's wait ended: every run waited for ended, Close Now, or Don't Close. */
export type CloseWaitEnd = 'ended' | 'now' | 'takeBack';

/** A run under way as the wait reads it, from its last progress. */
export interface CloseWaitRun {
  problem: string;
  solve: MoveEndSolve;
  /**
   * The run is stopping: its move ended (or a pause was asked) and the
   * search saves itself, or its end is told and not over yet, or it is not
   * under way yet.
   */
  stopping: boolean;
  /**
   * A stop asked before is under way: a pause (the user's Pause Now, a
   * pause at the end of the move taken), an abort or a save point, or its
   * end is told. Not a run launched and not told under way yet.
   */
  ending: boolean;
  /** How long since its last progress came (the banner counts the time on). */
  ageMs: number;
}

/** How a run a close paused is carried on again: paused at once (`now`), or at the end of its move (`atEnd`). */
export type CarryOn = 'now' | 'atEnd';

/** What the wait needs of the Solver (workspace.ts). */
export interface CloseWaitHost {
  /** The runs under way now. */
  runs(): CloseWaitRun[];
  /**
   * solve.pauseAtLevelEnd: true when the engine took it; false when it
   * refused (the run cannot wait now, or has ended).
   */
  pauseAtEnd(problem: string, on: boolean): Promise<boolean>;
  /** solve.pause, the journal held off carrying it on; a run ended meanwhile is no error. */
  pauseNow(problem: string): Promise<void>;
  /** Resolves once the problem's run has ended (at once with none). */
  whenEnded(problem: string): Promise<unknown>;
  /** Whether the problem's run is under way. */
  running(problem: string): boolean;
  /** Whether a pause waits for the end of the move of the problem's run (this page's wish, or the engine's word). */
  pauseWaits(problem: string): boolean;
  /**
   * Carries a run this close paused on again, once it has ended paused: one
   * it paused at once (`now`), or one it asked to pause at the end of its
   * move (`atEnd`), only where the run paused there (not where it stopped
   * for the disk at that move's end, or ended otherwise).
   */
  carryOn(problem: string, how: CarryOn): Promise<void>;
}

/**
 * The runs a close pauses at once (those a Close at End of Move does not
 * wait for; every run under way at Close Now's Save, Workspace.pauseAll),
 * read before it pauses them: the close's own (`mine`), which a close taken
 * back or given up carries on again, are every run but one already ending
 * (the user's Pause Now, an abort, a save point) or with a pause waiting for
 * the end of its move that is not the close's (`theirs`: the user's; Audit
 * B's finding 2); and the moves the pauses cut (`cut`), not a run's already
 * ending.
 */
export function pausedAtOnce(
  runs: readonly CloseWaitRun[],
  theirs: (problem: string) => boolean,
): { mine: string[]; cut: CutMove[] } {
  return {
    mine: runs.filter((r) => !r.ending && !theirs(r.problem)).map((r) => r.problem),
    cut: runs.flatMap((r) => {
      const c = r.ending ? null : cutMove(r.solve);
      return c === null ? [] : [c];
    }),
  };
}

/**
 * What a close's pauses at once hold (Workspace.pauseAll's), in a
 * document: its own runs, the moves they cut and the switches of the long
 * search's notice it held; carried on if the close is given up.
 */
export interface HeldPauses<S> {
  generation: number;
  mine: string[];
  cut: CutMove[];
  switches: Map<string, S>;
}

/**
 * A second close's pauses (a shutdown's or the window's while New's are
 * written: Audit D's M7) added to what the first's hold, so that a close
 * given up carries on all that either paused or held: each run and move
 * once, the first's switch kept where both name a problem.
 */
export function joinPauses<S>(first: HeldPauses<S>, second: HeldPauses<S>): HeldPauses<S> {
  return {
    generation: first.generation,
    mine: [...new Set([...first.mine, ...second.mine])],
    cut: [
      ...first.cut,
      ...second.cut.filter((c) => !first.cut.some((d) => d.name === c.name && d.level === c.level)),
    ],
    switches: new Map([...second.switches, ...first.switches]),
  };
}

/** The wait of one close, its waits asked by `ask`, the other runs paused by `pauseOthers`. */
export class CloseWait {
  private readonly host: CloseWaitHost;
  /** The problems the close question found worth waiting for (MoveEndSolve.problem). */
  private readonly worth: ReadonlySet<string>;
  /** The runs waited for: their pause at the end of the move taken. */
  private waited: string[] = [];
  /** Of those, the ones whose pause the user had asked for before the close (a take-back leaves it). */
  private wishedBefore = new Set<string>();
  /** The runs this close paused at once, its own (a take-back carries them on again). */
  private pausedHere: string[] = [];
  /** The moves this close's pauses cut. */
  private cutHere: CutMove[] = [];
  /** The runs a take-back carries on again, or whose wait it takes back. */
  private carriedOn: string[] = [];
  /** `pauseOthers` was called. */
  private othersPaused = false;
  private end: CloseWaitEnd | null = null;
  /** Taken back or given up: the long search's switch held by the close goes on. */
  private back = false;
  private finish: (e: CloseWaitEnd) => void = () => undefined;
  private backNow: () => void = () => undefined;
  /** How the wait ended. */
  readonly done: Promise<CloseWaitEnd>;
  /** Resolves once the close is taken back or given up, also after the wait ended (the switches it held go on). */
  readonly takenBack: Promise<void>;

  /**
   * `asked`: the solves the close question was asked about (each with its
   * problem); `askAfterMs`: the work over which a move was worth waiting
   * for (move-end-text.ts' worthWaiting).
   */
  constructor(host: CloseWaitHost, asked: readonly MoveEndSolve[], askAfterMs: number) {
    this.host = host;
    this.worth = new Set(
      asked
        .filter((s) => worthWaiting(s, askAfterMs))
        .flatMap((s) => (s.problem === undefined ? [] : [s.problem])),
    );
    this.done = new Promise((resolve) => {
      this.finish = resolve;
    });
    this.takenBack = new Promise((resolve) => {
      this.backNow = resolve;
    });
  }

  /** Whether the wait has ended (`done` settled or settling), or the close was taken back. */
  get over(): boolean {
    return this.end !== null || this.back;
  }

  /**
   * How the wait ended, or null while it waits: `takeBack` once the close is
   * taken back or given up, also after it had ended (the long search's
   * switch goes on only then).
   */
  get ending(): CloseWaitEnd | null {
    return this.back ? 'takeBack' : this.end;
  }

  /** The moves this close's pauses cut (a close given up says them). */
  get cut(): readonly CutMove[] {
    return this.cutHere;
  }

  /**
   * The runs the close given up carries on again or lets go on (its wait
   * taken back), known as soon as `giveUp` is called (a close given up
   * counts them in its words).
   */
  get carried(): readonly string[] {
    return this.carriedOn;
  }

  /**
   * Asks each run worth waiting for that can wait to pause at the end of
   * its move, as soon as Close at End of Move is answered: the problems
   * whose wait was taken (the runs refused are paused at once by
   * `pauseOthers`).
   */
  async ask(): Promise<readonly string[]> {
    const atEnd = this.host
      .runs()
      .filter((r) => this.worth.has(r.problem) && r.solve.family === 'sliding' && r.solve.canWait);
    this.wishedBefore = new Set(
      atEnd.filter((r) => this.host.pauseWaits(r.problem)).map((r) => r.problem),
    );
    const took = await Promise.all(
      atEnd.map(async (r) => (await this.host.pauseAtEnd(r.problem, true)) && r.problem),
    );
    this.waited = took.filter((p) => p !== false);
    if (this.waited.length > 0) {
      void Promise.all(this.waited.map((p) => this.host.whenEnded(p))).then(() => {
        this.settle('ended');
      });
    }
    return this.waited;
  }

  /**
   * The unsaved-changes answer is in (not Cancel): every run under way but
   * those waited for paused at once, also one whose wait was refused (it
   * cannot wait now: between two moves, stopping). The problems still
   * waited for; none: the wait has ended (`done` is `ended`). Nothing once
   * the close was taken back.
   */
  async pauseOthers(): Promise<readonly string[]> {
    if (this.othersPaused || this.back) {
      return this.back ? [] : this.waited.filter((p) => this.host.running(p));
    }
    this.othersPaused = true;
    const runs = this.host.runs().filter((r) => !this.waited.includes(r.problem));
    // the user's pause waiting, never the close's: it asked none of these
    const { mine, cut } = pausedAtOnce(runs, (p) => this.host.pauseWaits(p));
    this.pausedHere.push(...mine);
    this.cutHere.push(...cut);
    await Promise.all(runs.map((r) => this.host.pauseNow(r.problem)));
    const still = this.waited.filter((p) => this.host.running(p));
    if (still.length === 0) {
      this.settle('ended');
    }
    return still;
  }

  /** The runs still waited for, each from its last progress (the banner's lines, the question asked again). */
  waiting(): CloseWaitRun[] {
    return this.host.runs().filter((r) => this.waited.includes(r.problem));
  }

  /** Of the runs still waited for, the one whose move would lose the most (the question asked again names it), or null. */
  biggest(): CloseWaitRun | null {
    let best: CloseWaitRun | null = null;
    for (const r of this.waiting()) {
      if (best === null || (best.solve.move?.lostMs ?? 0) < (r.solve.move?.lostMs ?? 0)) {
        best = r;
      }
    }
    return best;
  }

  /**
   * Close Now: each run still waited for paused at once (its move cut; not
   * one whose move has ended and that saves itself: nothing is left to
   * cut), then the close goes on as Close Now's does.
   */
  async now(): Promise<void> {
    if (this.end !== null || this.back) {
      return;
    }
    const left = this.waiting().filter((r) => !r.stopping);
    const { mine, cut } = pausedAtOnce(left, (p) => this.wishedBefore.has(p));
    this.pausedHere.push(...mine);
    this.cutHere.push(...cut);
    await Promise.all(left.map((r) => this.host.pauseNow(r.problem)));
    this.settle('now');
  }

  /**
   * Don't Close, while the wait goes on (the banner's, the question asked
   * again, a wait Keep Searching took back: `check`): the close given up
   * (`giveUp`). Nothing once the wait has ended: the close goes on.
   */
  async takeBack(): Promise<void> {
    if (this.end !== null) {
      return;
    }
    await this.giveUp();
  }

  /**
   * The close taken back (Don't Close; the unsaved-changes question or
   * Save As's path canceled after the waits were asked) or given up after
   * its wait (its Save failed): the wait ends at once (the banner goes) if
   * it had not; each wait still kept taken back (`on: false`); each run this
   * close paused carried on again once it has paused, at once or at the end
   * of its move (one waited for that is stopping, its move ended, or has
   * ended); never a pause the user had asked for before the close. What it
   * carries on is `carried` as soon as it is called. Once only.
   */
  async giveUp(): Promise<void> {
    if (this.back) {
      return;
    }
    this.back = true;
    this.settle('takeBack');
    this.backNow();
    const live = this.host.runs();
    const waits = this.waited.filter(
      (p) => !this.wishedBefore.has(p) && !this.pausedHere.includes(p),
    );
    const kept = waits.filter((p) => live.some((r) => r.problem === p && !r.stopping));
    const atEnd = waits.filter((p) => !kept.includes(p));
    this.carriedOn = [...this.pausedHere, ...waits];
    await Promise.all([
      ...kept.map((p) => this.host.pauseAtEnd(p, false)),
      ...atEnd.map((p) => this.host.carryOn(p, 'atEnd')),
      ...this.pausedHere.map((p) => this.host.carryOn(p, 'now')),
    ]);
  }

  /**
   * Looks whether the pause of a run waited for was taken back meanwhile
   * (the Pause button's Keep Searching): its search goes on past the move's
   * end, so the close is taken back with it (`takeBack`). True when it was.
   */
  check(): boolean {
    if (this.end !== null || this.back) {
      return false;
    }
    const gone = this.waiting().some((r) => !r.stopping && !this.host.pauseWaits(r.problem));
    if (gone) {
      void this.giveUp();
    }
    return gone;
  }

  private settle(e: CloseWaitEnd): void {
    if (this.end === null) {
      this.end = e;
      this.finish(e);
    }
  }
}
