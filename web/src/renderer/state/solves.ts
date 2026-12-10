// SPDX-License-Identifier: GPL-3.0-or-later
//
// The solve records (decision 0013, "State": a record per problem being
// solved, since several problems may run): what the engine's events told
// of each problem's solve and analysis, kept by its id. Platform-free (no
// DOM), so the fake engine's recordings drive it in the unit tests.
//
// The rules of decision 0012 it follows:
// - The state is the events' (solve.state, and solve.progress's state),
//   fresher than the snapshot between two document.changed.
// - A run's end is its revision, not its state: after a run's last
//   solve.state (finished, paused, error, idle) comes its progress, its
//   solutionsAdded and then the run's own document.changed, which names
//   the problem; only then is the run over (`phase` none, `endRevision`),
//   and what waits for it (`whenEnded`) goes on. A run that starts and
//   ends between two polls shows no active state at all: the client knows
//   it started one (`launch`), or the state moved between two ends (idle
//   to finished), so it waits all the same. An abort of a run yields two
//   document.changed: the abort's own comes while the run is still active
//   here and does not end it; the run's end comes after its idle. A move
//   to idle from a state that is not active, not launched, ends no run: an
//   abort of a solve paused in memory or finished, or an edit of the
//   problem that drops its results, has one document.changed, before the
//   idle, so waiting for another would wait for ever.
// - A new document ends the old one's work: its problems get a last idle
//   and analyseEnded {stopped} after the replacing call's reply, when the
//   store already shows the new document (whose ids may be the same); the
//   records are cleared then (`clear`), so a last idle met by no record is
//   no run, and an analyseEnded without an analysis under way is ignored.
// - A run no event has told of, under way in the snapshot, is taken as
//   seen (`adopt`): a reload of the page meets the engine's runs already
//   going, and their state is told again only when it changes.
// - solve.solutionsAdded is kept as told (`added`); whether the list must
//   be paged again is the pager's business (its solutionsVersion).
// - A Tilted Square problem's try of the other tilts (decision 0056) is told
//   by tray.tiltsProgress and tray.tiltsEnded (`tilts`); its end is the
//   document.changed after tiltsEnded, as a run's. A quick try may end
//   before any progress is told: the snapshot's otherTilts show it under
//   way meanwhile (a tilt `running`). A new run of the problem drops it.

import type {
  OtherTilt,
  Snapshot,
  SolveFailure,
  SolveProgress,
  SolveState,
} from '../../engine/api.generated.ts';
import type { EngineApi, EventParams } from '../../engine/client-types.ts';

/** Whether a run is under way: preparing, assembling, draining (the core's isActive). */
export function isActive(s: SolveState): boolean {
  return s === 'preparing' || s === 'assembling' || s === 'draining';
}

/** A run of a problem: none, under way, or over and waiting for its revision. */
export type RunPhase = 'none' | 'active' | 'ending';

/** An analysis (solution.analyse) as its events told it. */
export interface AnalysisRecord {
  active: boolean;
  total: number;
  done: number;
  separated: number;
  stopped: boolean;
  failure: string | null;
}

/** A try of a tilted problem's other tilts as its events told it (tray.tiltsProgress, tray.tiltsEnded). */
export interface TiltsRecord {
  /** Under way: a progress came and no end since. */
  active: boolean;
  /** How far the board under way is. */
  current: number;
  stopped: boolean;
  failure: string | null;
  tilts: OtherTilt[];
}

/** What the events told of one problem's solve. */
export interface SolveRecord {
  readonly problem: string;
  /** The state as the events last told it ('idle' until one did). */
  state: SolveState;
  /** Whether an event told the state (else the snapshot's is the better guess). */
  told: boolean;
  phase: RunPhase;
  /** This client started a run whose last state has not come yet. */
  launched: boolean;
  /** The last solve.progress (null before the first). */
  progress: SolveProgress | null;
  /**
   * The run's last progress that told a sliding move under way
   * (slideMove), kept while the search stops and saves (slideMove is null
   * then), so that the stopping text can say which move and in what phase
   * the stop found it; null before one, and from a launch or a new run on.
   */
  lastMove: SolveProgress | null;
  /** The failure of a run that ended in error (solve.error); cleared by the next launch. */
  failure: SolveFailure | null;
  /** The last solve.solutionsAdded. */
  added: EventParams<'solve.solutionsAdded'> | null;
  /** The last solve.preview of the run under way (the live preview); null when none has come or the run is over. */
  preview: EventParams<'solve.preview'> | null;
  analysis: AnalysisRecord | null;
  /** The last try of the other tilts told (null: none, or a run began since). */
  tilts: TiltsRecord | null;
  /** The revision of the last run's end (its document.changed); -1 before one. */
  endRevision: number;
}

/** What changed in a record. */
export interface SolvesChange {
  problem: string | null;
  kind:
    | 'state'
    | 'progress'
    | 'preview'
    | 'added'
    | 'error'
    | 'ended'
    | 'analysis'
    | 'tilts'
    | 'launch'
    | 'cleared';
}

export class Solves {
  private readonly records = new Map<string, SolveRecord>();
  private readonly listeners = new Set<(c: SolvesChange) => void>();
  private ended: { problem: string; done: (revision: number) => void }[] = [];

  constructor(events: Pick<EngineApi, 'on'>) {
    events.on('solve.state', (p) => {
      this.state(p.problem, p.state);
    });
    events.on('solve.progress', (p) => {
      const r = this.get(p.problem);
      r.progress = p.progress;
      if (p.progress.slideMove !== null) {
        r.lastMove = p.progress;
      }
      this.emit({ problem: p.problem, kind: 'progress' });
    });
    events.on('solve.preview', (p) => {
      const r = this.get(p.problem);
      // one that crossed the run's last state is not shown
      if (!isActive(r.state) && !r.launched) {
        return;
      }
      r.preview = p;
      this.emit({ problem: p.problem, kind: 'preview' });
    });
    events.on('solve.solutionsAdded', (p) => {
      this.get(p.problem).added = p;
      this.emit({ problem: p.problem, kind: 'added' });
    });
    events.on('solve.error', (p) => {
      this.get(p.problem).failure = p.failure;
      this.emit({ problem: p.problem, kind: 'error' });
    });
    events.on('solution.analyseProgress', (p) => {
      const r = this.get(p.problem);
      r.analysis = { ...analysisOf(p), active: true };
      this.emit({ problem: p.problem, kind: 'analysis' });
    });
    events.on('solution.analyseEnded', (p) => {
      const r = this.records.get(p.problem);
      // a last analyseEnded of a replaced document meets no analysis here
      if (r?.analysis?.active !== true) {
        return;
      }
      r.analysis = { ...analysisOf(p), active: false };
      this.emit({ problem: p.problem, kind: 'analysis' });
    });
    events.on('tray.tiltsProgress', (p) => {
      this.get(p.problem).tilts = { ...tiltsOf(p), active: true };
      this.emit({ problem: p.problem, kind: 'tilts' });
    });
    events.on('tray.tiltsEnded', (p) => {
      this.get(p.problem).tilts = { ...tiltsOf(p), active: false };
      this.emit({ problem: p.problem, kind: 'tilts' });
    });
    events.on('document.changed', (p) => {
      for (const r of this.records.values()) {
        if (r.phase === 'ending' && (p.problems.length === 0 || p.problems.includes(r.problem))) {
          r.phase = 'none';
          r.endRevision = p.revision;
          this.emit({ problem: r.problem, kind: 'ended' });
          const ready = this.ended.filter((w) => w.problem === r.problem);
          this.ended = this.ended.filter((w) => w.problem !== r.problem);
          for (const w of ready) {
            w.done(p.revision);
          }
        }
      }
    });
  }

  /** The record of a problem (made when first asked for). */
  get(problem: string): SolveRecord {
    let r = this.records.get(problem);
    if (r === undefined) {
      r = {
        problem,
        state: 'idle',
        told: false,
        phase: 'none',
        launched: false,
        progress: null,
        lastMove: null,
        failure: null,
        added: null,
        preview: null,
        analysis: null,
        tilts: null,
        endRevision: -1,
      };
      this.records.set(problem, r);
    }
    return r;
  }

  /** The record of a problem, if one was made. */
  peek(problem: string): SolveRecord | undefined {
    return this.records.get(problem);
  }

  /** The state of a problem's solve: the events', once they told it, else the snapshot's. */
  stateOf(problem: string, snapshot: Snapshot | null): SolveState {
    const r = this.records.get(problem);
    if (r?.told === true) {
      return r.state;
    }
    return snapshot?.problems.find((p) => p.id === problem)?.solve ?? 'idle';
  }

  /**
   * This client started or carried on a run (its call was answered): its
   * end is waited for even if no active state is seen.
   */
  launch(problem: string): void {
    const r = this.get(problem);
    r.launched = true;
    r.lastMove = null;
    r.failure = null;
    r.preview = null;
    r.tilts = null;
    this.emit({ problem, kind: 'launch' });
  }

  /**
   * The snapshot's solve states: a run under way of a problem no event has
   * told the state of is taken as one told (after a reload of the page, the
   * engine's runs go on, and their next solve.state comes only when the
   * state changes); what an event told is fresher than the snapshot.
   */
  adopt(problems: readonly { id: string; solve: SolveState }[]): void {
    for (const p of problems) {
      if (isActive(p.solve) && this.records.get(p.id)?.told !== true) {
        this.state(p.id, p.solve);
      }
    }
  }

  /** This client started an analysis (its call was answered: total assemblies). */
  analysing(problem: string, total: number): void {
    this.get(problem).analysis = {
      active: true,
      total,
      done: 0,
      separated: 0,
      stopped: false,
      failure: null,
    };
    this.emit({ problem, kind: 'analysis' });
  }

  /**
   * This client started a try of the problem's other tilts (tray.tiltsStart
   * answered): under way until its tray.tiltsEnded, which always follows.
   */
  tiltsStarting(problem: string): void {
    this.get(problem).tilts = {
      active: true,
      current: 0,
      stopped: false,
      failure: null,
      tilts: [],
    };
    this.emit({ problem, kind: 'tilts' });
  }

  /** Forgets every record (another document: its ids are new). */
  clear(): void {
    this.records.clear();
    // nothing of the old document ends any more; resolve anyone waiting for
    // a run's end (autosave) with -1, since its document.changed will never
    // come now — a dropped waiter would hang the caller forever
    const waiting = this.ended;
    this.ended = [];
    for (const w of waiting) {
      w.done(-1);
    }
    this.emit({ problem: null, kind: 'cleared' });
  }

  /**
   * Resolves with the revision of the problem's run's end when the run is
   * over (at once when none is under way or ending).
   */
  whenEnded(problem: string): Promise<number> {
    const r = this.records.get(problem);
    // a run this client launched is waited for before its first state came
    if (r === undefined || (r.phase === 'none' && !r.launched)) {
      return Promise.resolve(r?.endRevision ?? -1);
    }
    return new Promise((done) => {
      this.ended.push({ problem, done });
    });
  }

  /** Whether any run is under way or ending (or launched and not yet told). */
  get running(): boolean {
    for (const r of this.records.values()) {
      if (r.phase !== 'none' || r.launched) {
        return true;
      }
    }
    return false;
  }

  /** Whether an analysis this client started or was told of is active. */
  get analysisActive(): boolean {
    for (const r of this.records.values()) {
      if (r.analysis?.active === true) {
        return true;
      }
    }
    return false;
  }

  /** Listens to changes; returns the unsubscribe. */
  subscribe(listener: (c: SolvesChange) => void): () => void {
    this.listeners.add(listener);
    return () => {
      this.listeners.delete(listener);
    };
  }

  private state(problem: string, state: SolveState): void {
    const r = this.get(problem);
    const before = r.state;
    const wasTold = r.told;
    r.state = state;
    r.told = true;
    if (isActive(state)) {
      if (!isActive(before) && !r.launched) {
        // a new run this client did not launch (launch() forgets for those it did)
        r.lastMove = null;
      }
      r.phase = 'active';
      // a new run: the try of the last one is over
      r.tilts = null;
    } else if (r.phase === 'active' || r.launched) {
      r.phase = 'ending';
    } else if (wasTold && before !== state && state !== 'idle') {
      // the state moved between two ends: a run started and ended between
      // two polls. Not a move to idle: a run unseen here never ends there
      // (an abort ends a run seen or launched), so it is a solve cleared or
      // its problem edited, which ends no run; a state told again, as a
      // replaced document's last idle, is none either
      r.phase = 'ending';
    }
    if (!isActive(state)) {
      r.launched = false;
      r.preview = null;
    }
    this.emit({ problem, kind: 'state' });
  }

  private emit(c: SolvesChange): void {
    for (const l of [...this.listeners]) {
      try {
        l(c);
      } catch (e) {
        console.error('solves: a listener threw', e);
      }
    }
  }
}

function tiltsOf(p: EventParams<'tray.tiltsEnded'>): Omit<TiltsRecord, 'active'> {
  return { current: p.current, stopped: p.stopped, failure: p.failure, tilts: p.tilts };
}

function analysisOf(p: EventParams<'solution.analyseEnded'>): Omit<AnalysisRecord, 'active'> {
  return {
    total: p.total,
    done: p.done,
    separated: p.separated,
    stopped: p.stopped,
    failure: p.failure,
  };
}
