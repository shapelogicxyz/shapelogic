// SPDX-License-Identifier: GPL-3.0-or-later
//
// A close that waits for the end of the move (docs/PLAN_REVIEW/
// SLIDE-RESUME-PAUSE-PLAN.md step 5.2, "While a close waits"): Close at End
// of Move (Quit at End of Move; Close at End of Move before New, Open or
// Import) answered, each sliding run the question found worth waiting for
// that can still wait is asked to pause at the end of its move
// (solve.pauseAtLevelEnd), and every other run under way is paused at once,
// as Close Now would pause it, so that a Save after the wait holds each
// where it stopped. The wait ends `ended` once every run waited for has
// ended (paused at its move's end, or finished, out of disk, failed,
// aborted), `now` on Close Now (each run still waited for paused at once,
// its move cut), or `takeBack` on Don't Close: each wait taken back
// (`on: false`, unless the user had asked that pause before the close) and
// each run this close paused at once carried on again once it has paused,
// so the window and the solves go on as before. A wait the Pause button's
// Keep Searching takes back (`check`) takes the close back with it: the
// search goes on past the move's end, and the close would wait for ever.
// A run that cannot wait after all (its move ended and the next is not
// under way yet, or it is stopping) is paused at once in its place, and
// with no run to wait for the wait has ended as it began. What the window
// does meanwhile (the banner, the question asked again, the kept answer
// about unsaved changes) is shell/files.ts'; the calls are the Solver's
// (`CloseWaitHost`). DOM-free, for the unit tests.

import { worthWaiting } from './move-end-text.ts';
import type { MoveEndSolve } from './move-end-text.ts';

/** How a close's wait ended: every run waited for ended, Close Now, or Don't Close. */
export type CloseWaitEnd = 'ended' | 'now' | 'takeBack';

/** A run under way as the wait reads it, from its last progress. */
export interface CloseWaitRun {
  problem: string;
  solve: MoveEndSolve;
  /**
   * The run is stopping: its move ended (or a pause was asked) and the
   * search saves itself, or its end is told and not over yet.
   */
  stopping: boolean;
  /** How long since its last progress came (the banner counts the time on). */
  ageMs: number;
}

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
  /** Carries a run this close paused at once on again, once it has ended paused. */
  carryOn(problem: string): Promise<void>;
}

/** The wait of one close, begun by `begin`. */
export class CloseWait {
  private readonly host: CloseWaitHost;
  /** The problems the close question found worth waiting for (MoveEndSolve.problem). */
  private readonly worth: ReadonlySet<string>;
  /** The runs waited for: their pause at the end of the move taken. */
  private waited: string[] = [];
  /** Of those, the ones whose pause the user had asked for before the close (Don't Close leaves it). */
  private wishedBefore = new Set<string>();
  /** The runs this close paused at once (Don't Close carries them on again). */
  private pausedHere: string[] = [];
  private end: CloseWaitEnd | null = null;
  private finish: (e: CloseWaitEnd) => void = () => undefined;
  /** How the wait ended. */
  readonly done: Promise<CloseWaitEnd>;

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
  }

  /** Whether the wait has ended (`done` settled or settling). */
  get over(): boolean {
    return this.end !== null;
  }

  /** How the wait ended, or null while it waits (the long search's switch goes on only after `takeBack`). */
  get ending(): CloseWaitEnd | null {
    return this.end;
  }

  /**
   * Asks the pauses: at the end of the move for each run worth waiting for
   * that can wait, at once for every other run. The problems waited for;
   * none: the wait has ended (`done` is `ended`), and nothing is left to
   * wait for.
   */
  async begin(): Promise<readonly string[]> {
    const runs = this.host.runs();
    const atEnd = runs.filter(
      (r) => this.worth.has(r.problem) && r.solve.family === 'sliding' && r.solve.canWait,
    );
    const now = runs.filter((r) => !atEnd.includes(r));
    this.wishedBefore = new Set(
      atEnd.filter((r) => this.host.pauseWaits(r.problem)).map((r) => r.problem),
    );
    this.pausedHere = now.map((r) => r.problem);
    const [took] = await Promise.all([
      Promise.all(atEnd.map(async (r) => (await this.host.pauseAtEnd(r.problem, true)) && r)),
      Promise.all(now.map((r) => this.host.pauseNow(r.problem))),
    ]);
    const waited = took.flatMap((r) => (r === false ? [] : [r.problem]));
    // refused: it cannot wait now (between two moves, stopping), so it is
    // paused at once, as Close Now would pause it; or its run has ended
    const instead = atEnd.filter(
      (r) => !waited.includes(r.problem) && this.host.running(r.problem),
    );
    this.pausedHere.push(...instead.map((r) => r.problem));
    await Promise.all(instead.map((r) => this.host.pauseNow(r.problem)));
    this.waited = waited;
    if (waited.length === 0) {
      this.settle('ended');
      return [];
    }
    void Promise.all(waited.map((p) => this.host.whenEnded(p))).then(() => {
      this.settle('ended');
    });
    return waited;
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
   * Close Now: each run still waited for paused at once (its move cut),
   * then the close goes on as Close Now's does.
   */
  async now(): Promise<void> {
    if (this.end !== null) {
      return;
    }
    const left = this.waited.filter((p) => this.host.running(p));
    await Promise.all(left.map((p) => this.host.pauseNow(p)));
    this.settle('now');
  }

  /**
   * Don't Close: the close ends at once (the banner goes), each wait still
   * kept taken back (but a pause the user had asked for before the close),
   * and each run this close paused at once carried on again once it has
   * paused. A run waited for that has ended already stays as it ended.
   */
  async takeBack(): Promise<void> {
    if (this.end !== null) {
      return;
    }
    this.settle('takeBack');
    const kept = this.waited.filter((p) => !this.wishedBefore.has(p) && this.host.running(p));
    await Promise.all([
      ...kept.map((p) => this.host.pauseAtEnd(p, false)),
      ...this.pausedHere.map((p) => this.host.carryOn(p)),
    ]);
  }

  /**
   * Looks whether the pause of a run waited for was taken back meanwhile
   * (the Pause button's Keep Searching): its search goes on past the move's
   * end, so the close is taken back with it (`takeBack`). True when it was.
   */
  check(): boolean {
    if (this.end !== null) {
      return false;
    }
    const gone = this.waiting().some((r) => !r.stopping && !this.host.pauseWaits(r.problem));
    if (gone) {
      void this.takeBack();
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
