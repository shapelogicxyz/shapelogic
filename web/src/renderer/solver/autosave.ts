// SPDX-License-Identifier: GPL-3.0-or-later
//
// The crash recovery journal (in the place of the original's "Autosave
// every 20 min"), and the brief save point File ▸ Save takes of an
// assembly solve. The journal: while a solve runs, the puzzle with the
// solve's results is written to the rescue copy now and then, so that a
// crash loses little. It is always on, and it never writes the puzzle's
// own file: that stays what the user last saved (File ▸ Save), whatever
// was edited before the solve and whatever the solve has found. The rescue
// copy (shell/rescue.ts) is in the app's data directory and names the
// puzzle's file; after a crash the next start offers it, and it reopens as
// that puzzle with its unsaved changes, the solve paused where the copy
// was written, to be continued.
//
// How: the engine writes a problem whose solve runs from the run's save
// copy, never pausing it (document.saveRescue, as document.save). A
// sliding search's copy is the solve as of its last finished move (the
// write asks the search to save itself in its folder at the end of the
// move under way, so the folder is never behind the copy), a stacking
// problem's the problem as before the run (its search saves itself, and
// the copy carries the Play tab's games): the journal writes those as they
// run, with no save point and no pause (SLIDE-RESUME-PAUSE-PLAN stage 4;
// it used to stop a sliding search at the end of its move, and the search
// paid for taking its saved search up again at each save, decision 0043).
// An assembly run's copy is only as recent as its last save point or
// pause, so the journal stops assembly runs at a save point (solve.savePoint:
// the assembly stops where it can be saved, the take-aparts handed over
// finish), writes the copy (`rescue`), and carries them on
// (solve.continue): lossless (decision 0024). An assembly run is one of a
// brick puzzle, or of a sliding puzzle that does not search its starts
// (Assemble Only, Just Count): the run's kind decides, not the puzzle
// type (`assemblyRun`).
//
// When: the first save a minute into the solves, then spaced by what the
// last save cost (cadence.ts: its save point, the take-aparts it waited
// for, the write and the restart, 50 times that, never under a minute),
// and only when what the copy would hold has moved since the last one
// (`mark`: a sliding search's last finished move and counts, a stacking
// problem's Play tab games, an assembly run's progress). The original's
// fixed 20 minutes threw away what each thread had done in its task at
// every save, so it could not come more often; a save point costs no
// search work now (decision 0024). The page's `autosave` parameter
// (SHAPELOGIC_AUTOSAVE_SECONDS, which the main process passes in the
// page's address) sets the least time between saves in seconds, for the
// e2e tests. An assembly run still preparing its search (building and
// reducing its placements, minutes for a large puzzle) has no save point
// yet, and the engine drops one asked for then: the journal waits till it
// searches.
//
// File ▸ Save and Save As (`saveFile`) never pause a run either: the
// puzzle goes to its file at once, each running problem as its save copy
// has it (shell/files.ts words what each copy holds, save-text.ts). But an
// assembly run (whatever the puzzle type) is first stopped at a brief save
// point (decided 10), so the file holds it as it stands: when its progress says a save point would
// take under 3 minutes (savePointMs; the page's `briefSavePoint` parameter
// lowers the bound for the e2e tests), Save asks it for one, waits for it
// at most that long from asking, saves, and the run is carried on. Past
// the bound the file is written without the save point (the copy of the
// last one; the engine says why: overran), and the run is carried on as
// soon as it gets there. A run whose estimate is longer or not known, or
// that is still preparing, is not asked: the file holds its last save
// point's copy, and says why.
//
// The save points of this page's saves are one `Stop`: the runs asked, and
// the writes waiting for them (the journal's copy, a Save's file); once
// every run asked has ended the writes are made, then each run paused at
// the save point is carried on. A Save asked while the journal waits joins
// its stop (the file written at the same save point); the journal's save
// due while a Save waits joins the Save's (its copy written there too). A
// Save asked while the stop's runs are carried on waits for that, then
// judges the runs again.
//
// A run is carried on only when it paused for the save: at the save point
// asked for (its last progress says `atSavePoint`). One that ended on its
// own meanwhile (finished, failed) is the user's to see: it is left as it
// is, saved as it is, and its note is told (`carriesOn` is false of it). A
// solve the user pauses or aborts while a save point is awaited is the
// user's (`hold`, `abort`): it stays as the user made it, the file written
// once it has stopped. The problems' stored `autosave` (the original's box)
// is not looked at.
//
// A reload of the page (View ▸ Reload in development, the dev server's
// when a source file is saved) leaves the engine and its runs going, and
// the page that asked a run for a save point may be gone before the run
// gets there; the run then pauses for a save nobody makes, and stands
// still. So a page that came to solves it did not start takes what the
// page before left (`handover`), until a save of its own has asked each of
// them: its journal is due at once, not a minute in, and a solve that
// pauses at a save point meanwhile, or was found paused at one, is carried
// on (`pickUp`). A run is carried on without options: the engine carries a
// solve paused in memory on as it ran (solve.continue), so no page has to
// have kept what it was started with; with other options a sliding search
// would be another search. A solve the user paused is paused by the pause,
// not at a save point, and stays so; one the user paused in the moment a
// save had it at its save point is carried on by the page that follows a
// reload, which cannot tell it from a save left unfinished.

import type { SavedSolve, SolveOptions } from '../../engine/api.generated.ts';
import { isActive } from '../state/solves.ts';
import type { Solves } from '../state/solves.ts';
import type { Store } from '../state/store.ts';
import type { SaveWhy } from '../state/save-backup.ts';
import { byId } from '../shell/dom.ts';
import { flash, reportError } from '../shell/status.ts';
import { FLOOR_MS, nextWait } from './cadence.ts';
import { briefSavePointParam, noBriefWhy } from './save-text.ts';
import type { NoBriefWhy } from './save-text.ts';
import { familyOf } from './settings.ts';

/** The least time between saves in milliseconds: a minute, or the page's `autosave` parameter (seconds). */
function floor(): number {
  const s = Number(new URLSearchParams(window.location.search).get('autosave'));
  return Number.isFinite(s) && s > 0 ? s * 1000 : FLOOR_MS;
}

/** How long a Save's flash stays up (files.ts): the journal's flash does not cover it meanwhile. */
export const SAVED_FLASH_MS = 6000;

/** Of a run's options, what tells whether it is an assembly run (`Autosave.assemblyRun`). */
export type RunKindOptions = Pick<SolveOptions, 'disassemble' | 'justCount'>;

/** A save to the puzzle's file made by `saveFile`: what the engine wrote, and the app's reasons. */
export interface FileSaved {
  /** The file written. */
  path: string;
  /** document.save's `solving`: how each running problem was written. */
  solving: SavedSolve[];
  /**
   * The problems whose run under way was an assembly run (`assemblyRun`),
   * whatever the puzzle type: their copies are as of a save point
   * (save-text.ts's SaveTextContext.assembly).
   */
  assembly: ReadonlySet<string>;
  /**
   * Why an assembly run's copy is of no brief save point, by problem,
   * where the app knows (save-text.ts's SaveTextContext.why): it asked
   * none (the estimate), or waited past the bound (overran).
   */
  why: ReadonlyMap<string, NoBriefWhy>;
  /** The bound the app judged by, in milliseconds. */
  boundMs: number;
  /** Why a backup of this save was not kept, in words (Store.save's; null: kept, or none needed). */
  backup: string | null;
}

/** One write waiting at a stop: the journal's rescue copy, or a Save's file. */
interface StopWrite {
  /** Writes it; made once every run asked has ended. */
  write: () => Promise<void>;
  /** A Save's (the journal's flash gives way to its words). */
  user: boolean;
  /** Taken out: the Save waited past its bound and wrote without the save point. */
  gone: boolean;
}

/**
 * Assembly runs asked for a save point by this page's saves (the
 * journal's, a Save's, or both), and the writes waiting for them.
 */
interface Stop {
  /** The document, by Store.generation: another one in its place is not written. */
  gen: number;
  /** The runs asked. */
  readonly runs: Set<string>;
  /** waiting: for the runs' ends; writing: the writes; carrying: the runs carried on. */
  phase: 'waiting' | 'writing' | 'carrying';
  readonly writes: StopWrite[];
  /** Resolves once the runs are carried on and the stop is over. */
  readonly over: Promise<void>;
  /** Resolves `over`. */
  done: () => void;
}

export class Autosave {
  /** The journal's copies written (readable from outside: `#leftS[data-autosaved]`). */
  saves = 0;
  private readonly store: Store;
  private readonly solves: Solves;
  private readonly floor = floor();
  /**
   * How long a save point may be expected to take for Save to ask an
   * assembly run for one, and how long Save waits once it asked: 3 minutes,
   * or the page's `briefSavePoint` parameter (seconds).
   */
  readonly boundMs = briefSavePointParam(window.location.search);
  /** The wait before the next save, from `since` (cadence.ts). */
  private wait = this.floor;
  /** When the solves under way started or were last saved. */
  private since: number | null = null;
  /** What the copy held at the last save (`mark`). */
  private saved = '';
  /**
   * Writes the rescue copy now (shell/rescue.ts); true when it was written.
   * Set by the shell once the copy exists; without it (the demo, which has
   * nowhere to keep one) there is no journal.
   */
  rescue: (() => Promise<boolean>) | null = null;
  /** A solve paused for the save was continued (the workspace waits for its end again). */
  private readonly continued: (problem: string) => void;
  /**
   * The options this page launched a problem's run with (the workspace's
   * `launched`); undefined where it launched none (a run met after a
   * reload).
   */
  private readonly ranWith: (problem: string) => RunKindOptions | undefined;
  /** The journal's save is under way (its stop, or its write). */
  private journalling = false;
  /** The save points awaited, the writes waiting for them; null when none is. */
  private stop: Stop | null = null;
  /** The solves the user paused while the stop waited: not carried on. */
  private readonly held = new Set<string>();
  /** The solves the user aborted while the stop waited (`abort`). */
  private readonly aborted = new Set<string>();
  /** When a Save last told what it wrote (its flash is left up). */
  private userSavedAt = 0;
  /**
   * The page before this one (a reload) may have left a save unfinished: a
   * save point asked for, its pause not carried on. From the page's start
   * until the engine holds no solve, running or paused, that this page
   * neither started nor asked for a save point itself (`asked`).
   */
  private handover = true;
  /** The solves a save of this page has asked for a save point: their pauses are its own. */
  private readonly asked = new Set<string>();
  /** The page's first look at the engine's solves is still to come. */
  private arrived = false;
  /** The paused solves looked at in the handover (`pickUp`), once each. */
  private readonly picked = new Set<string>();

  constructor(
    store: Store,
    solves: Solves,
    continued: (problem: string) => void = () => undefined,
    ranWith: (problem: string) => RunKindOptions | undefined = () => undefined,
  ) {
    this.store = store;
    this.solves = solves;
    this.continued = continued;
    this.ranWith = ranWith;
    window.setInterval(
      () => {
        this.tick();
      },
      Math.min(1000, this.floor / 4),
    );
  }

  private tick(): void {
    if (this.handover) {
      this.takeOver();
    }
    const active = this.activeRuns();
    const now = Date.now();
    if (active.length === 0) {
      this.since = null;
      this.wait = this.floor;
      this.saved = '';
      return;
    }
    if (this.since === null) {
      this.since = now;
      return;
    }
    if (this.journalling || now - this.since < this.wait) {
      return;
    }
    // nowhere to write
    if (this.rescue === null) {
      return;
    }
    // nothing new since the last save: not yet
    const mark = this.mark(active);
    if (mark === this.saved) {
      return;
    }
    const assembly = active.filter((p) => this.assemblyRun(p));
    if (assembly.length > 0) {
      // an assembly run still preparing its search has no save point yet:
      // the save waits till it searches (`preparing`); a stop whose runs
      // are being carried on is over in a moment
      if (this.stop?.phase === 'carrying' || (this.stop === null && this.preparing(assembly))) {
        return;
      }
    }
    void this.journal(mark);
  }

  // The handover from the page before this one (a reload). Runs under way
  // that this page did not start: their journal is due at once, so that a
  // save point that page asked for and left is asked for again, and its
  // pause is this page's to carry on. A solve paused meanwhile (the save
  // point came before this page's save had begun) or found paused: carried
  // on when it is paused at a save point. Over when the engine holds no
  // solve, running or paused, but those this page started or has asked for
  // a save point itself.
  private takeOver(): void {
    const snap = this.store.snapshot;
    if (snap === null) {
      return;
    }
    // a run this page started or carried on is `launched` until it ends
    const found = this.activeRuns().filter(
      (p) => !this.asked.has(p) && this.solves.peek(p)?.launched !== true,
    );
    if (!this.arrived) {
      this.arrived = true;
      if (found.length > 0) {
        this.since = Date.now() - this.wait;
      }
    }
    const paused = snap.problems
      .map((p) => p.id)
      .filter((p) => !this.asked.has(p) && this.stateOf(p) === 'paused');
    for (const p of paused) {
      if (!this.picked.has(p)) {
        this.picked.add(p);
        void this.pickUp(p);
      }
    }
    if (found.length === 0 && paused.length === 0) {
      this.handover = false;
    }
  }

  // read through a call: the flag changes across the awaits of pickUp()
  private busyNow(): boolean {
    return this.busy;
  }

  // The state of a problem's solve: the events', else the snapshot's.
  private stateOf(problem: string): string {
    return this.solves.stateOf(problem, this.store.snapshot);
  }

  // Carries on a solve paused at a save point that no save of this page
  // asked for: the page before asked, and went before it carried the solve
  // on. Not one paused for anything else (the user's Pause, a slide search
  // out of disk: `atSavePoint` is false). The run's end is waited for
  // first (its revision, then the snapshot that shows it), as a save does.
  private async pickUp(problem: string): Promise<void> {
    const e = this.store.engine;
    const gen = this.store.generation;
    const atSavePoint = async (): Promise<boolean> => {
      const st = await e.call('solve.status', { problem });
      return st.state === 'paused' && st.progress.atSavePoint;
    };
    try {
      if (!(await atSavePoint())) {
        return;
      }
      await this.store.whenRevision(await this.solves.whenEnded(problem));
      if (this.store.generation !== gen || this.asked.has(problem)) {
        return;
      }
      if (this.busyNow()) {
        // a save under way: looked at again after it
        this.picked.delete(problem);
        return;
      }
      // still there: not carried on or thrown away meanwhile
      if (this.solves.peek(problem)?.launched === true || !(await atSavePoint())) {
        return;
      }
      if (this.busyNow() || this.store.generation !== gen) {
        this.picked.delete(problem);
        return;
      }
      // as it ran: the engine keeps a paused solve's options
      await e.call('solve.continue', { problem });
      this.solves.launch(problem);
      this.continued(problem);
      flash('The solve was paused for a save — it carries on');
    } catch (x) {
      reportError(x, 'Continue');
    }
  }

  /**
   * Whether a problem's run is an assembly run, whose copy is as recent as
   * its last save point, so that saves stop it at one: any run of a brick
   * puzzle, and a sliding puzzle's that does not search its starts
   * (Assemble Only, Just Count); a sliding search and a stacking run are
   * written as they run. Of a sliding run, the options this page launched
   * it with say; of one it did not launch (met after a reload), its
   * progress: only an assembly run tells an estimate (savePointMs).
   */
  assemblyRun(problem: string): boolean {
    const family = familyOf(this.store.snapshot?.grid);
    if (family !== 'sliding') {
      return family === 'brick';
    }
    const o = this.ranWith(problem);
    if (o !== undefined) {
      return o.disassemble !== true || o.justCount === true;
    }
    return (this.solves.peek(problem)?.progress?.savePointMs ?? null) !== null;
  }

  // What the copy of the solves under way would hold, as far as their last
  // progress tells: a sliding search's last finished move, counts and
  // starts done (not its arrangements visited in the move under way, which
  // no copy holds); a stacking problem nothing of its run (the copy is the
  // problem as before it); an assembly run's progress. With the Play tab's
  // games answered, which every copy holds.
  private mark(active: readonly string[]): string {
    const family = familyOf(this.store.snapshot?.grid);
    const runs = active.map((p) => {
      const g = this.solves.peek(p)?.progress ?? null;
      if (g === null || family === 'stacking') {
        return String(g?.stage ?? null);
      }
      return family === 'sliding'
        ? [g.stage, g.searchDepth, g.assemblies, g.solutions, g.overall].join(',')
        : JSON.stringify(g);
    });
    return `${runs.join('|')}#${String(this.store.playSent)}`;
  }

  // One save of the journal, timed: the next comes no sooner than its cost allows.
  private async journal(mark: string): Promise<void> {
    const began = Date.now();
    this.journalling = true;
    try {
      if (this.activeRuns().some((p) => this.assemblyRun(p))) {
        await this.journalAtSavePoint();
      } else if (this.rescue !== null && (await this.rescue())) {
        // sliding searches or a stacking run: written as they run
        this.journalled(false);
      }
    } catch (x) {
      reportError(x, 'Crash recovery journal');
    } finally {
      const now = Date.now();
      this.wait = nextWait(now - began, this.floor);
      this.since = now;
      this.saved = mark;
      this.journalling = false;
    }
  }

  // The journal's copy with assembly runs under way: those stopped at a
  // save point (the stop a Save waits on, if there is one), the copy
  // written there, and the runs carried on (a sliding search beside them is
  // written as it runs).
  private async journalAtSavePoint(): Promise<void> {
    const had = this.stop;
    const stop = had ?? this.openStop();
    if (stop.phase === 'waiting') {
      for (const p of this.activeRuns()) {
        if (!stop.runs.has(p) && this.assemblyRun(p) && !this.preparing([p])) {
          void this.ask(stop, p);
        }
      }
    }
    const write: StopWrite = {
      user: false,
      gone: false,
      write: async () => {
        // another document in this one's place, or every solve it stopped
        // aborted meanwhile: nothing to keep
        const runs = [...stop.runs];
        if (
          this.store.generation !== stop.gen ||
          (runs.length > 0 && runs.every((p) => this.aborted.has(p)))
        ) {
          return;
        }
        if (this.rescue !== null && (await this.rescue())) {
          this.journalled(runs.some((p) => this.carriedOn(p)));
        }
      },
    };
    stop.writes.push(write);
    if (had === null) {
      void this.runStop(stop);
    }
    await stop.over;
  }

  // A copy written: counted, and said unless a Save's words are up.
  private journalled(carriesOn: boolean): void {
    this.saves++;
    byId('leftS').dataset.autosaved = String(this.saves);
    if (Date.now() - this.userSavedAt >= SAVED_FLASH_MS) {
      flash(
        carriesOn
          ? 'Crash recovery copy saved — the solve carries on'
          : 'Crash recovery copy saved',
      );
    }
  }

  /** A save (the journal's or a Save's) is under way: its save point, its write, its carry-on. */
  get busy(): boolean {
    return this.journalling || this.stop !== null;
  }

  /** The user paused this solve (Pause): a save point awaited leaves it paused. */
  hold(problem: string): void {
    if (this.stop !== null) {
      this.held.add(problem);
    }
  }

  /**
   * The user aborted this solve: the save point awaited no longer carries
   * it on (`carriesOn` is false), and the journal, if this was all it
   * waited for, writes no copy of a solve thrown away.
   */
  abort(problem: string): void {
    if (this.stop !== null) {
      this.held.add(problem);
      this.aborted.add(problem);
    }
  }

  // Whether one of these runs is still preparing its search (building and
  // reducing its placements, which can take minutes): the engine has no
  // save point before its search begins, and drops a solve.savePoint asked
  // for then, so a save that asked would wait for the whole run's end.
  private preparing(runs: readonly string[]): boolean {
    return runs.some((p) => {
      const r = this.solves.peek(p);
      return r?.phase === 'active' && r.state === 'preparing';
    });
  }

  /**
   * Whether a problem's solve goes on: its run under way (or launched, its
   * first state still to come), or stopped at a save point a save of this
   * page asked for, to be carried on there (`carriesOn`); not one whose
   * run has ended otherwise (finished, failed, paused or aborted by the
   * user). What the last Save said of a solve holds while it goes on
   * (shell/files.ts).
   */
  goesOn(problem: string): boolean {
    const r = this.solves.peek(problem);
    return (r !== undefined && (r.launched || r.phase !== 'none')) || this.carriesOn(problem);
  }

  /**
   * Whether a save point awaited stops this solve and carries it on once
   * the saves are written: not one whose run is over for another reason
   * (finished, failed, or paused or aborted by the user).
   */
  carriesOn(problem: string): boolean {
    const stop = this.stop;
    if (
      stop === null ||
      !stop.runs.has(problem) ||
      this.held.has(problem) ||
      this.aborted.has(problem)
    ) {
      return false;
    }
    const r = this.solves.peek(problem);
    // till the run's end is told whole (its last progress), it is the save's
    if (r?.phase !== 'none' || r.launched) {
      return true;
    }
    return this.pausedForSave(problem);
  }

  /**
   * Whether a save still waits to write at this solve's save point (the
   * run card says "Saving"), not only to carry it on there (a Save that
   * waited past its bound has written without it).
   */
  savesAt(problem: string): boolean {
    const stop = this.stop;
    return stop !== null && stop.runs.has(problem) && stop.writes.some((w) => !w.gone);
  }

  // Whether the run is paused at the save point asked for (not by anything
  // that happened meanwhile).
  private pausedForSave(problem: string): boolean {
    const r = this.solves.peek(problem);
    return r?.state === 'paused' && r.progress?.atSavePoint === true;
  }

  // Whether the stop carries this run on: paused at its save point, not the user's.
  private carriedOn(problem: string): boolean {
    return !this.held.has(problem) && this.pausedForSave(problem);
  }

  /** Whether a run is under way. */
  runsUnderWay(): boolean {
    return this.activeRuns().length > 0;
  }

  /**
   * The problems whose run is under way: an active state told, or a run
   * this page started or carried on whose first state is still to come
   * (`launched`: the engine answered the call, so the run is there).
   */
  activeRuns(): string[] {
    const snap = this.store.snapshot;
    if (snap === null) {
      return [];
    }
    return snap.problems
      .map((p) => p.id)
      .filter((id) => {
        const r = this.solves.peek(id);
        return r !== undefined && (r.launched || (r.phase === 'active' && isActive(r.state)));
      });
  }

  // A stop with no run asked yet; `runStop` once its runs are asked.
  private openStop(): Stop {
    let done: () => void = () => undefined;
    const over = new Promise<void>((resolve) => {
      done = resolve;
    });
    const stop: Stop = {
      gen: this.store.generation,
      runs: new Set(),
      phase: 'waiting',
      writes: [],
      over,
      done,
    };
    this.stop = stop;
    return stop;
  }

  // Asks a run of the stop for its save point; refused, the run ended meanwhile.
  private async ask(stop: Stop, problem: string): Promise<void> {
    stop.runs.add(problem);
    try {
      await this.store.engine.call('solve.savePoint', { problem });
      // from here on its pause is of this page's asking (`takeOver`)
      this.asked.add(problem);
    } catch {
      // the run ended meanwhile: nothing to stop
      stop.runs.delete(problem);
    }
  }

  // A stop's course: each run asked has ended (its revision, then the
  // snapshot that shows it; one asked meanwhile is waited for too), the
  // writes are made (one joining meanwhile too; each looks itself whether
  // another document took the place of this one, and a Save's answers its
  // caller), then the runs paused at the save point are carried on.
  private async runStop(stop: Stop): Promise<void> {
    const waited = new Set<string>();
    let rev = 0;
    try {
      for (;;) {
        const next = [...stop.runs].find((p) => !waited.has(p));
        if (next !== undefined) {
          waited.add(next);
          rev = Math.max(rev, await this.solves.whenEnded(next));
          continue;
        }
        await this.store.whenRevision(rev);
        if ([...stop.runs].every((p) => waited.has(p))) {
          break;
        }
      }
    } finally {
      stop.phase = 'writing';
      // (an array's iterator reads its length at each step: a write pushed
      // meanwhile is made too)
      for (const w of stop.writes) {
        if (!w.gone) {
          await w.write().catch((x: unknown) => {
            reportError(x, 'Crash recovery journal');
          });
        }
      }
      stop.phase = 'carrying';
      for (const p of stop.runs) {
        if (this.store.generation !== stop.gen || this.aborted.has(p) || !this.carriedOn(p)) {
          continue;
        }
        try {
          // as it ran: the engine keeps a paused solve's options
          await this.store.engine.call('solve.continue', { problem: p });
          this.solves.launch(p);
          this.continued(p);
        } catch (x) {
          reportError(x, 'Continue');
        }
      }
      this.held.clear();
      this.aborted.clear();
      if (this.stop === stop) {
        this.stop = null;
      }
      stop.done();
    }
  }

  // The puzzle saved to its file (or `path`) now, each running problem as
  // its save copy has it; `saveWhy` is why, for its backup.
  private async saveNow(
    path: string | undefined,
    saveWhy: SaveWhy | undefined,
    why: ReadonlyMap<string, NoBriefWhy>,
    assembly: ReadonlySet<string>,
  ): Promise<FileSaved> {
    const r = await this.store.save(path, saveWhy);
    this.userSavedAt = Date.now();
    return {
      path: r.path,
      solving: r.solving,
      assembly,
      why,
      boundMs: this.boundMs,
      backup: r.backup,
    };
  }

  /**
   * File ▸ Save and Save As: the puzzle to its file, or to `path`, never
   * pausing a run; an assembly run first stopped at a brief save point
   * where its estimate allows, and carried on. What was written, or null
   * when another document took this one's place meanwhile; the engine's
   * refusal (an analysis or a fit under way) and failures are thrown.
   * `saveWhy` says why, for the save's backup (Store.save: by default Save,
   * or Save As with a path; the cleanup save on open gives `fixOnOpen`).
   */
  async saveFile(path?: string, saveWhy?: SaveWhy): Promise<FileSaved | null> {
    const why = new Map<string, NoBriefWhy>();
    // (a sliding search or a stacking run beside them is written as it runs)
    const runs = this.activeRuns().filter((p) => this.assemblyRun(p));
    const assembly: ReadonlySet<string> = new Set(runs);
    if (runs.length === 0) {
      return this.saveNow(path, saveWhy, why, assembly);
    }
    const had = this.stop;
    if (had !== null && had.phase !== 'waiting') {
      // its runs, at their save point, are being written or carried on (and
      // these runs were not of it): judged again once they are
      await had.over;
      return this.saveFile(path, saveWhy);
    }
    // the runs whose save point is brief (the stop's included: their
    // estimate tells what is left to take apart); the reasons of the others
    const brief: string[] = [];
    for (const p of runs) {
      const reason = noBriefWhy(this.solves.peek(p)?.progress ?? null, this.boundMs);
      if (reason === null) {
        brief.push(p);
      } else {
        why.set(p, reason);
      }
    }
    if (brief.length === 0) {
      return this.saveNow(path, saveWhy, why, assembly);
    }
    const stop = had ?? this.openStop();
    for (const p of brief) {
      if (!stop.runs.has(p)) {
        void this.ask(stop, p);
      }
    }
    const saved = this.saveAtStop(stop, path, saveWhy, brief, why, assembly);
    if (had === null) {
      void this.runStop(stop);
    }
    return saved;
  }

  // A Save's write at a stop: made once its runs have ended, or, past the
  // bound from asking, at once without the save point (each run it waited
  // for and that is not there yet then overran), the stop carrying the
  // runs on when they get there.
  private saveAtStop(
    stop: Stop,
    path: string | undefined,
    saveWhy: SaveWhy | undefined,
    waited: readonly string[],
    why: Map<string, NoBriefWhy>,
    assembly: ReadonlySet<string>,
  ): Promise<FileSaved | null> {
    return new Promise<FileSaved | null>((resolve, reject) => {
      let timer = 0;
      const save = async (): Promise<void> => {
        if (this.store.generation !== stop.gen) {
          // another document in this one's place: not written
          resolve(null);
          return;
        }
        try {
          resolve(await this.saveNow(path, saveWhy, why, assembly));
        } catch (x) {
          // (told by the caller, not by the stop)
          reject(x instanceof Error ? x : new Error(String(x)));
        }
      };
      const write: StopWrite = {
        user: true,
        gone: false,
        // the stop's next write and its carry-on wait for this one
        write: () => {
          window.clearTimeout(timer);
          return save();
        },
      };
      stop.writes.push(write);
      timer = window.setTimeout(() => {
        // its write is under way or made: it is waited for
        if (stop.phase !== 'waiting') {
          return;
        }
        write.gone = true;
        for (const p of waited) {
          if (!this.pausedForSave(p)) {
            why.set(p, 'overran');
          }
        }
        void save();
      }, this.boundMs);
    });
  }
}
