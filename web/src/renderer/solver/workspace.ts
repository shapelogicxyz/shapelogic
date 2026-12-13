// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Solver workspace put together (FRONTEND-PLAN.md, stage 4): the
// problem, what to check, the search options and the run in the left card
// (run-card.ts), the solutions as a list or a slider, the player, the
// sort, the actions and the piece chips in the right (solutions-card.ts),
// the solution in the view (player.ts over view3d/solution.ts), the keys,
// the status bar and the view's tag (their words are run-text.ts', the
// questions around a run run-questions.ts'). The problem shown is read from the
// engine (problem.get) after every change; its solve
// is the solve record's (state/solves.ts: the events', a run's end its
// revision); its solutions are paged by the engine (pager.ts) and read
// again when its solutionsVersion moves. Every action is a call: a run's
// start waits for its reply (then the run is the record's), a removal or
// a stored option for its revision. What the engine would refuse as
// invalid_state is refused first: the options of a problem being solved,
// a pause with no run under way, an abort once the run has ended (the
// button grays out, as the original's); the frozen document says "pause
// the solve first". A stacking puzzle (docs/webui-spec.md, section 9.3):
// its options and its one solver by the board, Solve and Continue off
// without a board or with invalid stacks, Continue in Solve's place and
// Abort for a saved search (not the original's cb_BtnStart question,
// Continue or Start Over: starting over is Abort, then Solve) (solve.status.savedSearch, the
// original's abortable), the Panex or stacking search on the Activity
// line, the board (stacking.board) for the player. A Tilted Square problem
// (decision 0056): its other tilts in tabs over the solutions (`tiltTab`:
// that tilt's kept assemblies paged, each drawn on its own board), the try
// of them after a finished solve or by hand (`tilting`, which freezes the
// problem as an analysis does), its Stop, and Use this tilt (tray.set at
// the board an assembly lies on). From docs/mockup/index.html:
// `renderSolver`, `svSelect`, `svManage`, `svTag`, `svStatus`, `svKey`
// and the Solver keydown handlers, and `SV`.

import { LIMITS } from '../../engine/api.generated.ts';
import type {
  Methods,
  OtherTilt,
  ProblemDetail,
  ProblemSummary,
  SolutionRow,
  SolveOptions,
  SolveProgress,
  SolveState,
  SwapsFound,
  TiltSlope,
} from '../../engine/api.generated.ts';
import { EngineError, isQuietError } from '../../engine/errors.ts';
import type { Edits } from '../state/edits.ts';
import { RevisionWaits, whenShown } from '../state/revision-waits.ts';
import { isActive } from '../state/solves.ts';
import type { SolveRecord, Solves } from '../state/solves.ts';
import type { Store } from '../state/store.ts';
import { CACHE_DELETED } from '../shell/cache-events.ts';
import { askConfirm, CONFIRM_ID } from '../shell/confirm.ts';
import { askChoice, closeDialog, dialogOpen, onDialogsClosed, tell } from '../shell/dialog.ts';
import { byId } from '../shell/dom.ts';
import { addEscapeStep, ESC_ORDER } from '../shell/escape.ts';
import { onKey } from '../shell/keyboard.ts';
import { onLayout, tab } from '../shell/layout.ts';
import { isTray } from '../shell/piece-colors.ts';
import { onPrefs, prefs } from '../shell/prefs.ts';
import { flash, reportError, updateStatus } from '../shell/status.ts';
import type { View3D } from '../view3d/view.ts';
import { problemChipStyle } from '../puzzle/counts.ts';
import { Explorer } from '../explore/explorer.ts';
import { Autosave } from './autosave.ts';
import { CloseWait, joinPauses, pausedAtOnce } from './close-wait.ts';
import type { CarryOn, CloseWaitRun, HeldPauses } from './close-wait.ts';
import { ABORT_KEPT_FLASH, abortKeeps, abortText, carriedFlash, freedFlash } from './carry-text.ts';
import type { AbortKeeps } from './carry-text.ts';
import { LivePreview } from './live-preview.ts';
import {
  askMoveEnd,
  askPending,
  askQuestion,
  closeMoveEndQuestion,
  MOVE_END_WAIT_DIALOG,
} from './move-end-question.ts';
import {
  askAfterParam,
  closeSolves,
  moveEndSolve,
  pausedFlash,
  pauseStep,
  pauseWaits,
} from './move-end-text.ts';
import type { CutMove, MoveEndChoice, MoveEndSolve, PauseWish } from './move-end-text.ts';
import { savingDialog } from './saving-dialog.ts';
import { pauseEvery, SavingWait, SavingWaits } from './saving-wait.ts';
import type { SavingAsk, SavingEnd } from './saving-wait.ts';
import {
  CHANGE_CHOICE_DIALOG,
  changeChoiceButtons,
  changeChoiceText,
  changeStep,
  changeSwitchTo,
  LONG_SEARCH_TITLE,
  LongSearchClock,
  longSearchButtons,
  longSearchHours,
  longSearchText,
  longSwitchOptions,
  pieceWithoutGoal,
  startOverOptions,
  stillPast,
  switchChangedFlash,
  switchDroppedFlash,
  switchFlash,
  switchPendingQuestion,
  switchShown,
  switchTakenBackFlash,
  switchTakes,
  switchUnderClose,
} from './long-search.ts';
import type { ChangeChoice, LongChoice, LongSearchRun, LongSwitch } from './long-search.ts';
import { SolutionPager } from './pager.ts';
import type { SortKey } from './pager.ts';
import { Player } from './player.ts';
import { problemSubject } from './save-text.ts';
import type { SlideHalf, SlidePhase } from './performance.ts';
import type { SlideStorage } from './performance.ts';
import { RunCard } from './run-card.ts';
import { RunQuestions } from './run-questions.ts';
import { searchHelpLinkHtml } from './search-help.ts';
import { withSearchType } from './search-type.ts';
import { emptyText, statusLine, tagHtml } from './run-text.ts';
import {
  NO_SWAPS,
  SWAPS_CHANGED,
  SWAPS_OK,
  SWAPS_SORTED,
  swapsEndedFlash,
  swapsOffer,
  swapsQuestion,
} from './swaps-text.ts';
import type { SwapLimit } from './swaps-text.ts';
import { openPlacements } from '../entities/placements-dialog.ts';
import { sameTilt, tiltName } from '../state/other-tilts.ts';
import { unfitIds, unfitNote } from '../state/tilted.ts';
import {
  defaultLimits,
  DEFAULT_OPTIONS,
  defaultsOf,
  familyOf,
  normalize,
  readOptions,
  sameOptions,
  solveOptions,
  stackingSolverOf,
  withOptimizedPaths,
  writeOptions,
} from './settings.ts';
import type { BoxName, Family, Limits, SearchOptions } from './settings.ts';
import type { FileExport } from '../export/exports.ts';
import { SolutionsCard } from './solutions-card.ts';
import { StatsPanel } from './stats-panel.ts';
import { ic } from '../shell/icons.ts';

/** A stacking problem's board as the engine draws it (stacking.board). */
export type Board = Methods['stacking.board']['result'];

/** A stacking problem's saved search (solve.status.savedSearch). */
export type SavedSearch = NonNullable<Methods['solve.status']['result']['savedSearch']>;

/** What the Remove menu removes (solution.delete's `which`). */
export type RemoveWhich =
  'one' | 'before' | 'after' | 'withoutDisassembly' | 'swaps2' | 'swaps3' | 'all';

/** Remove swaps' order: the list's sort when it was asked (so the first of each group as shown stays). */
interface SwapsOrder {
  sortBy: SortKey;
  descending: boolean;
}

/** A Remove swaps comparison the engine runs as a job (solution.swaps' `job`): its progress, then its question. */
export interface SwapsJob extends SwapsOrder {
  problem: string;
  limit: SwapLimit;
  /** 0 to 1 (solution.swapsProgress). */
  progress: number;
  /** The store's generation when it was asked: its groups are another document's once that moved. */
  generation: number;
  /**
   * The document changed since it was asked (any document.changed): its
   * groups are of a list the engine no longer holds them for, and the
   * rows they would mark may be gone.
   */
  changed: boolean;
  /** Cancel was pressed: groups that come all the same (it ended first) are not asked about. */
  canceled: boolean;
}

/** An analysis this client started: what it takes apart, for the ones that did not come apart. */
interface AnalysisRun {
  problem: string;
  /** The solutions it takes apart, in the stored order; null while being read. */
  targets: string[] | null;
}

/**
 * A switch of the long search's notice under way (`switchLongSearch`): the
 * run waits for the end of its move, or pauses at once where it cannot,
 * then is continued with the switch's options. Change Choice changes its
 * choice and options in place (`changeSwitch`): the code knows a switch by
 * its identity.
 */
interface SwitchUnderWay {
  choice: LongSwitch;
  /** The options the paused search is continued with (longSwitchOptions). */
  options: SolveOptions;
  /** The search as the notice saw it: Change Choice offers its choices again. */
  run: LongSearchRun;
  /** Waits for the end of the move (solve.pauseAtLevelEnd); else paused at once (solve.pause). */
  waits: boolean;
  /**
   * A close that waited for the end of the move asked meanwhile: the
   * switch goes on only if that close is taken back.
   */
  close: CloseWait | null;
  /** A close paused the run at once meanwhile (its move cut): carried on even so if the close is taken back. */
  cutByClose: boolean;
}

/** How a sort key sorts first (the mockup's svDefDir: the number ascending, the others hardest first). */
export function firstDescending(k: SortKey): boolean {
  return k !== 'assembly' && k !== 'list';
}

export class SolverWorkspace {
  readonly store: Store;
  readonly edits: Edits;
  readonly solves: Solves;
  readonly player: Player;
  /** The live preview of a run of the problem shown (under the player and the explorers). */
  readonly preview: LivePreview;
  /** The problem shown, or null when the puzzle has none. */
  current: string | null = null;
  detail: ProblemDetail | null = null;
  /** The options shown (the problem's stored ones until changed). */
  options: SearchOptions = { ...DEFAULT_OPTIONS };
  /** The original's Display Limit and Keep Each: not stored with a problem. */
  limits: Limits = defaultLimits();
  /** The limits were changed here: the settings' defaults no longer move them. */
  private limitsSet = false;
  /** Whether "Search options" is open. */
  optOpen = false;
  /** The solutions: the stored order or a sort, as a list or a slider. */
  sortBy: SortKey = 'list';
  descending = false;
  view: 'list' | 'slider' = 'list';
  pager: SolutionPager | null = null;
  /** A Remove swaps comparison run as a job, until solution.swapsEnded; null otherwise. */
  swapsJob: SwapsJob | null = null;
  /**
   * The groups a job brought whose question is still to be asked: at once
   * where the Solver shows the problem's list and no dialog is open, else
   * when that is so again (offerSwaps).
   */
  private swapsDue: { job: SwapsJob; found: SwapsFound } | null = null;
  /** offerSwaps waits for the dialogs to close (onDialogsClosed asked once). */
  private swapsWaits = false;

  /** A job's groups wait for their question (`#slvAna[data-swaps-due]`, for the e2e tests). */
  get swapsWaiting(): boolean {
    return this.swapsDue !== null;
  }
  /**
   * The Solutions card's tab of a Tilted Square problem: null for the tray's
   * own tilt (the solve's solutions), else one of the other tilts (its kept
   * assemblies).
   */
  tiltTab: TiltSlope | null = null;
  /** The solution selected: its place in the sorted list and its id. */
  sel = -1;
  selId: string | null = null;
  /** A run call under way (Solve, Continue, Pause, Abort). */
  calling = false;
  /**
   * The problem whose Abort is under way, from the user's yes until the
   * snapshot shows it: the engine answers nothing else until the run has
   * stopped, so its last progress (a save waiting, a search going on) is
   * not what it does.
   */
  private aborting: string | null = null;
  /** The snapshot revision the cards show, or -1 while loading. */
  shown = -1;
  readonly autosave: Autosave;
  /** The step-by-step explorers (the drawer over the view). */
  readonly explorer: Explorer;
  /** The debug statistics panel. */
  readonly stats: StatsPanel;
  /** Solutions ▸ Export to STL: the exports' dialog for a solution (set by the app). */
  exportStl: ((problem: string, row: SolutionRow) => void) | null = null;
  /** Solutions ▸ Export ▸ File ▸ Export's items (set by the app). */
  fileExport: ((k: FileExport) => void) | null = null;
  private readonly view3d: View3D;
  private readonly runCard: RunCard;
  private readonly solCard: SolutionsCard;
  private readonly questions: RunQuestions;
  /** Solutions found not to come apart by an analysis, per problem (the client remembers). */
  private readonly inseparables = new Map<string, Set<string>>();
  private analysisRun: AnalysisRun | null = null;
  /** The options of the runs this client started, by problem (autosave carries them on). */
  private readonly launched = new Map<string, ReturnType<typeof solveOptions>>();
  /**
   * Problems whose solve was aborted here since their last run, the solve
   * gone: an Abort of a solve a file left solving leaves its sliding
   * searches in the cache, and Solve throws them away without asking
   * (askDropSaved), since Abort, then Solve, is the way to start over.
   */
  private readonly aborted = new Set<string>();
  /** Waiting for a document.changed of a problem's solutions. */
  private changeWaiters: { problem: string; done: () => void }[] = [];
  private generation = -1;
  /**
   * What each problem's progress last told of a search carried on by a
   * switch from one that keeps every level (slideCarriedFrom, slideFreed),
   * so that the switch and the deletion are each flashed once.
   */
  private readonly carrySeen = new Map<string, { carried: boolean; freed: boolean }>();
  /**
   * The move each problem's search was switched to newest moves only from,
   * as this page launched the switch (the paused search's depth then): the
   * Details line and the Performance Analysis say it (the engine tells it
   * only of a switch as the relaxed puzzle: slideCarriedFrom).
   */
  private readonly switchedAt = new Map<string, number>();
  /** Each problem's Time used as last seen, for the long search's notice (long-search.ts). */
  private readonly longClock = new LongSearchClock(longSearchHours(window.location.search));
  /**
   * The switches of the long search's notice under way, by problem: the run
   * waits for the end of its move (or is pausing), to be continued with the
   * switch's options. Their pause's note is not told (the run goes on); a
   * switch dropped (Pause Now, a close's Save) is taken out, and its run's
   * end told as ever.
   */
  private readonly switches = new Map<string, SwitchUnderWay>();
  /**
   * Switches whose run paused while a close waited (close-wait.ts), by
   * problem: carried on if that close is taken back (Don't Close), else
   * left paused for the close.
   */
  private readonly closeSwitches = new Map<string, { wait: CloseWait; sw: SwitchUnderWay }>();
  /** The problems a close taken back is carrying on (`carryOnAfterClose`), so only one call does. */
  private readonly afterClose = new Set<string>();
  /**
   * What the last close's Save paused at once (`pauseAll`), in this
   * document: its own runs, the moves it cut, and the switches of the long
   * search's notice it held (with a second close's while the first's are
   * written: `joinPauses`); carried on if the close is given up
   * (`closeGivenUp`: its Save failed), else gone with the window or the
   * document.
   */
  private savePauses: HeldPauses<SwitchUnderWay> | null = null;
  /** The `pauseAll` calls under way (a second joins the first's wait, and adds to what it holds). */
  private pausingAll = 0;
  /** The last close that waited for the end of the move (`closeWait`), or null. */
  private closeLive: CloseWait | null = null;
  /** A close's wait while its pauses write the work of their moves (the Saving dialog), one at a time in a document: a second joins it. */
  private readonly savingWaits = new SavingWaits();
  /** The long search's notices due and not yet shown: the mark crossed, by problem. */
  private readonly longDue = new Map<string, number>();
  /** The problem whose long search's notice is being made or is open, or null. */
  private longFor: string | null = null;
  /**
   * The work Pause asks before throwing away, and the closes' question
   * judges a move worth waiting for by (move-end-text.ts: a minute, or the
   * page's `pauseAskAfter` parameter, for the e2e tests).
   */
  readonly askAfterMs = askAfterParam(window.location.search);
  /** The pause at the end of the move this page last asked for or took back, by problem (`pauseWaiting`). */
  private readonly pauseWishes = new Map<string, PauseWish>();
  /** The problem the Pause question is open for, or null: closed when its run ends. */
  private moveEndFor: string | null = null;
  /**
   * The problem Change Choice is open for, or null: closed once its switch
   * no longer waits (the move ended, the run stopped, a close took it).
   */
  private changeFor: string | null = null;
  /** The notice open was closed as its run stopped. */
  private longClosed = false;
  /** A due notice waits for the dialogs to close (onDialogsClosed asked once). */
  private longWaits = false;
  /**
   * Whether the shown problem's board has the relaxed puzzle
   * (sliding.gridAdvice's relaxed), by problem and the revision it was read
   * at; null until it is read.
   */
  private relaxedRead: { problem: string; revision: number; relaxed: boolean } | null = null;
  /**
   * The half-built move of the shown problem's paused sliding search (what
   * its pause kept of the move it cut short: sliding.halfBuilt of its
   * folders), by problem; null with none, or not read.
   */
  private halfBuiltRead: { problem: string; move: number; bytes: number } | null = null;
  /** The progress that last told the saved search is taken up, and when it came (`pickingUpMs`). */
  private pickSeen: { progress: SolveProgress; at: number } | null = null;
  private pickTimer: number | null = null;
  /** The last progress of the problem shown and when it came (`progressAgeMs`). */
  private progressSeen: { progress: SolveProgress; at: number } | null = null;
  /** Counts the waiting line on each second while a pause waits for the end of the move (`followPauseWait`). */
  private waitTimer: number | null = null;
  /** Each running problem's last progress and when it came, for a close's banner (`closeRuns`). */
  private readonly progressAt = new Map<string, { progress: SolveProgress; at: number }>();
  private loads = 0;
  private readonly waits = new RevisionWaits();
  /**
   * The document changed while the tab was out of sight: nothing was read
   * or drawn for it (cleanup item 10.5); the tab reads it when shown.
   */
  private stale = false;
  /** The problem the engine sends live preview pictures of (solve.preview), in a document's generation. */
  private previewFor: { generation: number; problem: string | null } = {
    generation: -1,
    problem: null,
  };

  constructor(store: Store, view: View3D, edits: Edits, solves: Solves) {
    this.store = store;
    this.view3d = view;
    this.edits = edits;
    this.solves = solves;
    this.player = new Player({
      store,
      view,
      detail: () => this.detail,
      changed: () => {
        this.solCard.renderPlayer();
        this.solCard.renderChips();
        this.renderTag();
      },
      inseparable: (id) => this.inseparable(id),
      current: (id) => id === this.selId && this.pager?.current(this.sel, this.sel + 1) === true,
      board: () => {
        const layout = this.board?.layout ?? null;
        const center = this.board?.center ?? null;
        return layout === null || center === null ? null : { layout, center };
      },
    });
    this.preview = new LivePreview({
      store,
      view,
      detail: () => this.detail,
      board: () => {
        const layout = this.board?.layout ?? null;
        const center = this.board?.center ?? null;
        return layout === null || center === null ? null : { layout, center };
      },
      changed: () => {
        this.renderTag();
      },
    });
    this.runCard = new RunCard(this);
    this.solCard = new SolutionsCard(this);
    this.questions = new RunQuestions({
      store,
      whenEnded: (p) => solves.whenEnded(p),
      carriesOn: (p) => this.autosave.carriesOn(p) || this.switches.has(p),
      family: () => this.family,
      calling: () => this.calling,
      searchFully: (p) => this.searchFully(p),
      carryOn: (p) => this.launchRun(p, 'continue', this.launchOptions(p)),
      optionsOf: (p) => this.launchOptions(p),
      carryOnWith: (p, o) => this.launchRun(p, 'continue', o),
      setRelaxed: (p, on) => this.storeRelaxed(p, on),
      abortSolve: (p) => this.abortSolve(p),
      diskFree: () =>
        window.slApp
          .cacheUse()
          .then((u) => u?.free ?? null)
          .catch(() => null),
      searchOptions: () => this.options,
      setOptions: (change) => this.setOption(change),
      track: (p) => this.edits.track(p),
    });
    this.autosave = new Autosave(
      store,
      solves,
      (p) => {
        // a sliding run carried on after an autosave tells its note at its end too
        if (this.family !== 'brick') {
          void this.questions.tellNote(p);
        }
      },
      // (a sliding puzzle's run is an assembly run or a search by its options)
      (p) => this.launched.get(p),
    );
    this.explorer = new Explorer({
      store,
      view,
      problem: () => this.current,
      detail: () => this.detail,
      options: () => this.optionsNow(),
      // (another tilt's assembly is no solution of the problem's)
      solution: () =>
        this.selId !== null && this.player.row?.id === this.selId && this.player.tilt === null
          ? this.player.row
          : null,
      assemblable: () =>
        this.detail !== null && this.detail.result !== null && this.detail.pieces > 0,
      changed: () => {
        this.explorer.renderButtons();
        this.renderTag();
      },
    });
    this.stats = new StatsPanel(store, solves, () => this.current);
    // a paused sliding solve's saved search deleted, in this window or in
    // another (read again as this one comes to the front): Continue may
    // have become Solve
    window.addEventListener(CACHE_DELETED, () => {
      this.readSavedState();
    });
    window.addEventListener('focus', () => {
      this.readSavedState();
    });
    for (const c of document.querySelectorAll('.slv-fold .chev')) {
      c.innerHTML = ic('chevD', 14);
    }
    byId('slvAdvHead').addEventListener('click', () => {
      byId('slvAdvSec').classList.toggle('closed');
    });
    byId('slvStats').addEventListener('click', () => {
      this.stats.open();
    });
    view.solver = {
      tag: () => tagHtml(this),
      empty: () => emptyText(this),
      styleChanged: () => {
        this.player.restyle();
        this.explorer.restyle();
        this.preview.restyle();
      },
      movesPieces: () => this.explorer.movesPieces,
      pieceDragged: (piece, dx, dy) => {
        this.explorer.pieceDragged(piece, dx, dy);
      },
    };
    store.engine.on('solution.swapsProgress', (p) => {
      const job = this.swapsJob;
      if (job?.problem === p.problem && job.limit === p.limit) {
        job.progress = p.progress;
        this.solCard.renderAnalysis();
      }
    });
    store.engine.on('solution.swapsEnded', (p) => {
      const job = this.swapsJob;
      if (job?.problem !== p.problem || job.limit !== p.limit) {
        return;
      }
      this.swapsJob = null;
      this.solCard.renderAnalysis();
      if (p.found === null) {
        flash(swapsEndedFlash(p.stopped, p.failure), 5000);
      } else {
        this.swapsDue = { job, found: p.found };
        this.offerSwaps();
      }
    });
    store.subscribe((c) => {
      if (c.kind === 'document') {
        this.documentChanged();
        // (groups of another document that wait for their question go)
        this.offerSwaps();
      } else if (c.kind === 'changed') {
        const p = c.change;
        // a comparison under way, or one whose question waits, is of the document as it was
        for (const job of [this.swapsJob, this.swapsDue?.job]) {
          if (job !== null && job !== undefined) {
            job.changed = true;
          }
        }
        const named = (id: string): boolean => p.problems.length === 0 || p.problems.includes(id);
        const ready = this.changeWaiters.filter(
          (w) => named(w.problem) && p.what.includes('solutions'),
        );
        this.changeWaiters = this.changeWaiters.filter((w) => !ready.includes(w));
        for (const w of ready) {
          w.done();
        }
        if (
          this.current !== null &&
          (p.problems.length === 0 || p.problems.includes(this.current)) &&
          (p.what.includes('solutions') || p.what.includes('problems'))
        ) {
          // the list may have changed (a removal, a run's end, an analysis)
          this.pager?.refresh();
        }
      } else if (c.kind === 'status') {
        if (!store.running) {
          this.shown = -1;
          // an engine that stopped ends its jobs without a word
          if (this.swapsJob !== null) {
            this.swapsJob = null;
            this.solCard.renderAnalysis();
          }
        }
        // an engine started again knows nothing of the preview asked of the last
        this.previewFor = { generation: -1, problem: null };
        this.syncPreview();
      }
    });
    solves.subscribe((c) => {
      if (this.longFor !== null && dialogOpen() && !this.longRunning(this.longFor)) {
        // the run the notice is about paused or ended meanwhile: shown again
        // once it goes on (dropped where a new solve began)
        this.longClosed = true;
        closeDialog('longSearch');
      }
      this.closeChangeIfGone();
      if (c.kind === 'cleared') {
        this.preview.clear();
        this.longClock.clear();
        this.longDue.clear();
        this.closeSwitches.clear();
        this.savePauses = null;
      } else if (c.problem !== null && c.problem === this.current) {
        if (c.kind === 'preview') {
          // a picture only: nothing else to draw
          this.showPreview();
          return;
        }
        if (c.kind === 'state' || c.kind === 'launch' || c.kind === 'ended') {
          this.showPreview();
        }
      }
      if (c.kind === 'added' && c.problem !== null && c.problem === this.current) {
        const a = solves.peek(c.problem)?.added;
        if (a !== null && a !== undefined) {
          this.pager?.added(a.solutionsVersion);
        }
      }
      if (c.kind === 'analysis' && c.problem !== null) {
        this.analysisChanged(c.problem);
      }
      if (c.kind === 'tilts' && c.problem !== null && c.problem === this.current) {
        // the tabs' counts and the tilt under way
        this.solCard.render();
        this.tiltsChanged(c.problem);
      }
      if (c.kind === 'progress' && c.problem !== null) {
        this.followCarry(c.problem);
        this.followLong(c.problem);
      }
      if (c.kind === 'error' && c.problem !== null && c.problem === this.current) {
        const f = solves.peek(c.problem)?.failure;
        if (f !== null && f !== undefined) {
          flash(`The solve failed: ${f.message}`, 6000);
        }
      }
      if (c.kind === 'ended' && c.problem === this.current && this.sel < 0) {
        this.pageChanged();
      }
      if (c.kind === 'ended' && c.problem !== null) {
        this.endedAtMoveEnd(c.problem);
      }
      if (this.moveEndFor !== null && solves.peek(this.moveEndFor)?.phase !== 'active') {
        // the run the Pause question asks about is over: nothing to answer
        closeMoveEndQuestion();
      }
      if (c.kind === 'ended' && c.problem !== null && this.family !== 'brick') {
        void this.questions.askFolder(c.problem);
      }
      if (c.problem === null || c.problem === this.current) {
        this.runCard.render();
        this.solCard.renderActions();
        this.solCard.renderProgress();
        this.explorer.refresh();
        if (tab === 'solver') {
          updateStatus();
          this.renderTag();
        }
        this.followPickingUp();
        this.followPauseWait();
      } else {
        // another problem's run: its note in the problems list
        this.runCard.renderProblems();
      }
    });
    onLayout(() => {
      if (tab === 'solver') {
        if (this.stale) {
          // what the cards show is older than the document: read it now
          this.stale = false;
          byId('leftS').dataset.revision = '';
          this.load();
        }
        this.render();
        this.showPreview();
        this.showSelected();
        this.offerSwaps();
      } else {
        // out of sight: the playback stops, and so do the live preview's pictures
        this.player.pause();
        this.syncPreview();
      }
    });
    onPrefs((changed) => {
      if (changed.includes('fade')) {
        this.player.restyle();
      }
      if (changed.includes('livePreview')) {
        this.syncPreview();
        this.showPreview();
        this.runCard.render();
      }
      // the Search Options' defaults (the settings dialog): shown at once for
      // a problem that stored none of its own, and for the limits (which no
      // problem stores) until they are changed here
      const defaults = changed.filter((k) => k === 'solverType' || k.startsWith('opt'));
      if (defaults.length === 0) {
        return;
      }
      if (!this.limitsSet) {
        this.limits = defaultLimits();
      }
      const d = this.detail;
      if (d !== null && !this.editingOptions) {
        this.options = readOptions(d.solverSettings, undefined, this.family, this.canDisassemble);
      }
      this.render();
    });
    this.installKeys();
    this.documentChanged();
  }

  // ---- what is shown ----

  /** The summary of the problem shown, as the snapshot has it. */
  get problem(): ProblemSummary | null {
    return this.store.snapshot?.problems.find((p) => p.id === this.current) ?? null;
  }

  /** The solve record of the problem shown. */
  get record(): SolveRecord | null {
    return this.current === null ? null : this.solves.get(this.current);
  }

  /** The state of a problem's solve: the events', else the snapshot's. */
  stateOf(problem: string): SolveState {
    return this.solves.stateOf(problem, this.store.snapshot);
  }

  /**
   * For how long the run of the problem shown has been taking its saved
   * search up (SolveProgress.slidePickingUp: after a Continue), searching
   * no move yet, so that no move's clock runs
   * and no picture comes; null when it is not. The engine's count, with
   * the time since its progress came: it is drawn again each second
   * (`pickTimer`), so that a pause of minutes is seen to be at work.
   */
  get pickingUpMs(): number | null {
    const id = this.current;
    const p = id === null ? null : (this.solves.peek(id)?.progress ?? null);
    if (id === null || p === null || !p.slidePickingUp || !isActive(this.stateOf(id))) {
      this.pickSeen = null;
      return null;
    }
    if (this.pickSeen?.progress !== p) {
      this.pickSeen = { progress: p, at: performance.now() };
    }
    return p.slidePickingUpMs + (performance.now() - this.pickSeen.at);
  }

  /**
   * The part of a move the run of the problem shown is in while its slide
   * search visits no arrangement (SolveProgress.slidePhase: the merges
   * between moves, a save of its own), so that neither the counts nor the live
   * preview move; null while it expands a move, or runs no slide search.
   */
  get slidePhase(): SlidePhase | null {
    const id = this.current;
    if (id === null || !isActive(this.stateOf(id))) {
      return null;
    }
    return this.solves.peek(id)?.progress?.slidePhase ?? null;
  }

  /**
   * The half of its path the run of the problem shown makes once the two
   * ends of its search met (SolveProgress.slideHalf: a search that keeps
   * only its newest moves); null otherwise.
   */
  get slideHalf(): SlideHalf | null {
    const id = this.current;
    if (id === null || !isActive(this.stateOf(id))) {
      return null;
    }
    return this.solves.peek(id)?.progress?.slideHalf ?? null;
  }

  // Counts the taking up of the saved search on, each second, in the view,
  // the empty solutions card and the Performance Analysis.
  private followPickingUp(): void {
    if (this.pickingUpMs === null) {
      if (this.pickTimer !== null) {
        window.clearInterval(this.pickTimer);
        this.pickTimer = null;
      }
      return;
    }
    this.pickTimer ??= window.setInterval(() => {
      this.solCard.renderProgress();
      if (tab === 'solver') {
        this.renderTag();
      }
      this.followPickingUp();
    }, 1000);
  }

  /**
   * How long since the last progress of the problem shown came (0 with
   * none): what the waiting line counts on between progress reports.
   */
  get progressAgeMs(): number {
    const p = this.current === null ? null : (this.solves.peek(this.current)?.progress ?? null);
    if (p === null) {
      this.progressSeen = null;
      return 0;
    }
    if (this.progressSeen?.progress !== p) {
      this.progressSeen = { progress: p, at: performance.now() };
    }
    return performance.now() - this.progressSeen.at;
  }

  // While a pause waits for the end of the move of the problem shown, its
  // Activity and status lines are drawn again each second, so that the time
  // left counts down and the time into the move on between progress reports.
  private followPauseWait(): void {
    const id = this.current;
    if (id === null || !this.pausePending(id)) {
      if (this.waitTimer !== null) {
        window.clearInterval(this.waitTimer);
        this.waitTimer = null;
      }
      return;
    }
    this.waitTimer ??= window.setInterval(() => {
      if (tab === 'solver') {
        this.runCard.renderActivity();
        updateStatus();
      }
      this.followPauseWait();
    }, 1000);
  }

  /**
   * Flashes a run's switch as the relaxed puzzle from a saved search
   * (slideCarriedFrom told in the run Continue launched with
   * windowFromSaved) and the deletion of that search once the new one no
   * longer needs it (slideFreed told), each once: a problem's first
   * progress after a restart of the page is taken as seen.
   */
  private followCarry(problem: string): void {
    const g = this.solves.peek(problem)?.progress ?? null;
    if (g === null) {
      return;
    }
    const was = this.carrySeen.get(problem);
    // (`?? null`: a progress recorded before the fields)
    const carried = g.slideCarriedFrom ?? null;
    const freed = g.slideFreed ?? null;
    const now = { carried: carried !== null, freed: freed !== null };
    this.carrySeen.set(problem, now);
    if (was === undefined) {
      return;
    }
    if (
      carried !== null &&
      !was.carried &&
      this.launched.get(problem)?.sliding?.windowFromSaved === true
    ) {
      flash(carriedFlash(carried), 5000);
    }
    if (freed !== null && !was.freed) {
      flash(freedFlash(freed.bytes, freed.window), 6000);
    }
  }

  /**
   * A sliding run's Time used crossing 5 or 25 hours in this page: the long
   * search's notice is due (long-search.ts), shown once the run goes on
   * (not while it pauses) and no other dialog is open.
   */
  private followLong(problem: string): void {
    const g = this.solves.peek(problem)?.progress ?? null;
    if (g === null || !this.sliding) {
      return;
    }
    const hours = this.longClock.seen(problem, g.usedMs);
    if (hours !== null) {
      this.longDue.set(problem, hours);
    }
    this.showLongDue(problem);
  }

  /**
   * Shows a problem's due notice where it may be now; else it stays due,
   * tried again at the run's next progress and when the dialogs close
   * (once: `longWaits`). Dropped where the problem's Time used is no longer
   * past its mark (a new solve began).
   */
  private showLongDue(problem: string): void {
    const hours = this.longDue.get(problem);
    if (hours === undefined) {
      return;
    }
    const used = this.solves.peek(problem)?.progress?.usedMs ?? 0;
    if (!stillPast(used, hours)) {
      this.longDue.delete(problem);
      return;
    }
    if (!this.longRunning(problem) || this.longFor !== null) {
      return;
    }
    if (dialogOpen()) {
      if (!this.longWaits) {
        this.longWaits = true;
        onDialogsClosed(() => {
          this.longWaits = false;
          for (const p of [...this.longDue.keys()]) {
            this.showLongDue(p);
          }
        });
      }
      return;
    }
    this.longDue.delete(problem);
    void this.offerLongSearch(problem, hours);
  }

  /**
   * Whether a problem's sliding run is under way and not stopping (no
   * pause or abort asked, no pause, close or switch waiting for the end of
   * its move, no run call of this page under way): the notice is shown,
   * and its choice made, only then.
   */
  private longRunning(problem: string): boolean {
    const r = this.solves.peek(problem);
    return (
      this.sliding &&
      !this.calling &&
      this.aborting !== problem &&
      !this.switches.has(problem) &&
      // a pause or a close waiting for the end of the move: the run is to stop there
      !this.pauseWaiting(problem) &&
      this.closeLive?.over !== false &&
      r?.phase === 'active' &&
      isActive(this.stateOf(problem)) &&
      (r.progress?.stopKind ?? null) === null
    );
  }

  /**
   * The long search's notice for a problem's run that crossed `hours` of
   * Time used: the ways of searching that suit it (sliding.gridAdvice
   * tells the board's grid and relaxed puzzle), Skip for Now; nothing where
   * none suits it, for a run this page did not launch (its options are not
   * known), or once the run stopped meanwhile.
   */
  private async offerLongSearch(problem: string, hours: number): Promise<void> {
    const gen = this.store.generation;
    const options = this.launched.get(problem);
    if (options === undefined) {
      return;
    }
    this.longFor = problem;
    const advice = await this.store.engine
      .call('sliding.gridAdvice', { problem })
      .catch(() => null);
    // a piece without a goal: the search goes from the start alone
    const result = this.store.snapshot?.problems.find((q) => q.id === problem)?.result ?? null;
    const tray =
      result === null
        ? null
        : await this.store.engine.call('sliding.tray', { tray: result, problem }).catch(() => null);
    this.longFor = null;
    if (gen !== this.store.generation) {
      return;
    }
    if (!this.longRunning(problem) || dialogOpen()) {
      // the run stopped meanwhile, or a dialog came up: due again
      this.longDue.set(problem, hours);
      this.showLongDue(problem);
      return;
    }
    const run: LongSearchRun = {
      options,
      grid: advice?.grid ?? 0,
      boardRelaxed: advice?.relaxed ?? false,
      noGoal: tray !== null && pieceWithoutGoal(tray.placed),
      canWait: this.solves.peek(problem)?.progress?.slideCanWait !== false,
    };
    const buttons = longSearchButtons(run);
    if (buttons.length === 0) {
      return;
    }
    this.longFor = problem;
    this.longClosed = false;
    // About the Search Types opens over the notice, which stays open
    const k = await askChoice('longSearch', LONG_SEARCH_TITLE, longSearchText(hours), buttons, {
      foot: searchHelpLinkHtml(),
    }).finally(() => {
      this.longFor = null;
    });
    if (k === null && this.closedAsRunStopped() && gen === this.store.generation) {
      // closed as its run stopped (a pause, say): due again for when it goes on
      this.longDue.set(problem, hours);
      return;
    }
    if (
      (k !== 'relaxed' && k !== 'lessDisk' && k !== 'startOver') ||
      gen !== this.store.generation ||
      !this.longRunning(problem)
    ) {
      return;
    }
    await this.switchLongSearch(problem, k, run);
  }

  /**
   * A choice of the long search's notice made: Start Over aborts the run and
   * solves again with optimized paths; a switch waits for the end of the
   * move under way where the run can (solve.pauseAtLevelEnd: nothing is
   * searched again), else pauses it at once (the move cut), and once the
   * run has paused so continues it with the switch's options (as the
   * relaxed puzzle, the Relaxed puzzle box ticked). Pause meanwhile asks
   * Pause Now (which drops the switch) or Keep Waiting (`pause`). A close
   * that waits for the end of the move meanwhile holds the switch: the run
   * stays paused for the close, and is switched only if the close is taken
   * back or given up (`carryOnAfterClose`); so does a close's Save
   * (`pauseAll`), switched only if that save fails (`closeGivenUp`). Where
   * the run ended otherwise meanwhile (solved, a disk stop, aborted), its
   * note is told as ever; a switch the engine refuses says why as at the
   * disk stop.
   */
  private async switchLongSearch(
    problem: string,
    k: Exclude<LongChoice, 'skip'>,
    run: LongSearchRun,
  ): Promise<void> {
    const gen = this.store.generation;
    if (k === 'startOver') {
      await this.abortSolve(problem);
      if (gen !== this.store.generation || this.callingNow()) {
        return;
      }
      if (run.options.sliding?.relaxed === true) {
        // the type on the grid is the problem's Relaxed puzzle box
        await this.storeRelaxed(problem, false);
        if (gen !== this.store.generation || this.callingNow()) {
          return;
        }
      }
      if (problem === this.current) {
        this.sel = -1;
        this.selId = null;
        this.player.show(null, null);
      }
      await this.launchRun(problem, 'start', startOverOptions(run.options));
      return;
    }
    const options = longSwitchOptions(run, k);
    if (options === null) {
      return;
    }
    const sw: SwitchUnderWay = {
      choice: k,
      options,
      run,
      waits: this.solves.peek(problem)?.progress?.slideCanWait === true,
      close: null,
      cutByClose: false,
    };
    this.switches.set(problem, sw);
    if (!(await this.askSwitchPause(problem, sw))) {
      return;
    }
    flash(switchFlash(k, this.moveEndSolveOf(problem), sw.waits), 8000);
    await this.solves.whenEnded(problem);
    if (this.switches.get(problem) !== sw) {
      // dropped meanwhile (Pause Now; its end told as ever), or held by a close's Save
      return;
    }
    if (gen !== this.store.generation) {
      this.switches.delete(problem);
      return;
    }
    if (sw.close !== null && switchUnderClose(sw.close.ending) === 'hold') {
      // a close waits for the end of the move, or is closing: the run stays
      // paused for it (its Save holds the solve there); switched if that
      // close is taken back or given up yet
      this.switches.delete(problem);
      this.closeSwitches.set(problem, { wait: sw.close, sw });
      return;
    }
    await this.carrySwitch(problem, sw);
  }

  /**
   * A switch's pause: at the end of the move where the run can wait (its
   * wish kept as Pause's, so the run card, Activity and the Pause button
   * show it), else at once, as where the engine says it cannot wait now
   * (between two moves, stopping). False when neither was taken (the run
   * ended meanwhile: its note as ever; another refusal reported), the
   * switch then gone.
   */
  private async askSwitchPause(problem: string, sw: SwitchUnderWay): Promise<boolean> {
    this.calling = true;
    this.render();
    try {
      if (sw.waits) {
        try {
          await this.edits.track(
            this.store.engine.call('solve.pauseAtLevelEnd', { problem, on: true }),
          );
          this.pauseWishes.set(problem, {
            on: true,
            seen: this.solves.peek(problem)?.progress ?? null,
          });
          return true;
        } catch (e) {
          if (!(e instanceof EngineError && e.errc === 'unsupported')) {
            throw e;
          }
          sw.waits = false;
        }
      }
      await this.edits.track(this.store.engine.call('solve.pause', { problem }));
      return true;
    } catch (e) {
      this.switches.delete(problem);
      if (e instanceof EngineError && e.errc === 'invalid_state') {
        // ended meanwhile (decision 0011: never retried)
        void this.questions.tellNote(problem);
      } else {
        reportError(e, 'Pause');
      }
      return false;
    } finally {
      this.calling = false;
      this.render();
      this.followPauseWait();
    }
  }

  /**
   * A switch's run has ended: continued with the switch's options when it
   * paused for the switch (at the end of its move as asked, at once where
   * it could not wait, or at once by a close taken back since), else (it
   * finished, stopped for the disk, was aborted, or another call came
   * first) its note told as ever.
   */
  private async carrySwitch(problem: string, sw: SwitchUnderWay): Promise<void> {
    const gen = this.store.generation;
    const st = await this.store.engine.call('solve.status', { problem }).catch(() => null);
    if (this.switches.get(problem) !== sw) {
      // dropped meanwhile (Pause Now as the move ended), or held by a close's Save
      return;
    }
    if (gen !== this.store.generation) {
      this.dropSwitch(problem, sw);
      return;
    }
    const paused =
      st !== null &&
      switchTakes({ state: st.state, pausedAtLevelEnd: st.progress.pausedAtLevelEnd }, sw);
    if (!paused || this.callingNow()) {
      this.dropSwitch(problem, sw);
      void this.questions.tellNote(problem);
      return;
    }
    if (sw.choice === 'relaxed') {
      await this.storeRelaxed(problem, true);
      if (gen !== this.store.generation || this.callingNow() || this.switches.get(problem) !== sw) {
        this.dropSwitch(problem, sw);
        return;
      }
    }
    this.dropSwitch(problem, sw);
    await this.launchRun(problem, 'continue', sw.options);
  }

  /** Takes a switch out of those under way, if it is still the problem's. */
  private dropSwitch(problem: string, sw: SwitchUnderWay): void {
    if (this.switches.get(problem) === sw) {
      this.switches.delete(problem);
    }
  }

  /**
   * The switch of the long search's notice that waits for the end of the
   * move of a problem's run, shown so (the tag, Activity, the Pause
   * button): not while a close holds it (the close's banner and Pause's
   * waiting words show then), nor once the run is stopping.
   */
  switchPending(problem: string): LongSwitch | null {
    return switchShown(this.switches.get(problem), this.pausePending(problem));
  }

  /**
   * Whether a problem's run is stopping or waiting for a switch of the long
   * search's notice that will carry it on (the stopping text's carry-on
   * words), not held by a close.
   */
  switchCarriesOn(problem: string): boolean {
    const sw = this.switches.get(problem);
    return sw !== undefined && (sw.close === null || sw.close.ending === 'takeBack');
  }

  /**
   * Change Choice, the run card's button while a switch of the long
   * search's notice waits for the end of the move of the problem shown: the
   * notice's choices again (changeChoiceButtons), the one chosen the
   * default. The other switch changes the switch in place, the engine's
   * wait kept (nothing is called); the same one, or Esc, changes nothing;
   * Start Over drops the switch first (so that it cannot carry the old run
   * on), then does what it does from the notice; Keep Searching as Before
   * drops it and takes the engine's wait back (solve.pauseAtLevelEnd off,
   * as a close's Cancel does): the search runs on as it was. No pause the
   * user asked for can wait beside a switch (the notice is not shown while
   * one waits, and Pause meanwhile asks only Pause Now or Keep Waiting), so
   * the wait taken back is the switch's own. The box closes by itself once
   * the switch no longer waits (`closeChangeIfGone`), and an answer that
   * comes after that does nothing.
   */
  async changeSwitch(): Promise<void> {
    const problem = this.current;
    if (problem === null || this.calling) {
      return;
    }
    const sw = this.switches.get(problem);
    const k = this.switchPending(problem);
    const s = this.moveEndSolveOf(problem);
    if (sw === undefined || k === null || s === null) {
      return;
    }
    const gen = this.store.generation;
    this.changeFor = problem;
    let c: ChangeChoice | null;
    try {
      c = (await askChoice(
        CHANGE_CHOICE_DIALOG,
        LONG_SEARCH_TITLE,
        changeChoiceText(k, s, this.progressAgeMs),
        changeChoiceButtons(sw.run, k),
        { foot: searchHelpLinkHtml() },
      )) as ChangeChoice | null;
    } finally {
      this.changeFor = null;
    }
    if (
      gen !== this.store.generation ||
      this.switches.get(problem) !== sw ||
      this.switchPending(problem) === null ||
      this.callingNow()
    ) {
      return;
    }
    const level = this.moveEndSolveOf(problem)?.move?.level ?? s.move?.level ?? s.depth + 1;
    switch (changeStep(k, c)) {
      case 'none':
        break;
      case 'switch':
        if ((c === 'relaxed' || c === 'lessDisk') && changeSwitchTo(sw, c)) {
          flash(switchChangedFlash(c, level), 6000);
          this.render();
        }
        break;
      case 'startOver':
        this.dropSwitch(problem, sw);
        await this.switchLongSearch(problem, 'startOver', sw.run);
        break;
      case 'keep':
        this.dropSwitch(problem, sw);
        if (await this.pauseAtMoveEnd(problem, false, s)) {
          flash(switchTakenBackFlash(sw.choice), 6000);
        }
        break;
    }
  }

  /** Closes Change Choice once its switch no longer waits (as if canceled: its late answer does nothing). */
  private closeChangeIfGone(): void {
    if (this.changeFor !== null && this.switchPending(this.changeFor) === null) {
      closeDialog(CHANGE_CHOICE_DIALOG);
    }
  }

  /**
   * Whether an Abort of the problem shown may keep its paused search (stage
   * 6 of docs/SLIDE-RELAXED-SWITCH-PLAN.md), as the app sees it: a run under
   * way carries on by a switch a saved search that keeps every level
   * (the run Continue launched with windowFromSaved, or one whose search was
   * carried on so), its deletion not seen; the engine then throws only the
   * new search away. Only the engine knows whether that search is still
   * there (a deletion before a restart is not told again): abort() asks it,
   * and takes this only when it cannot.
   */
  private get abortKeepsPaused(): boolean {
    const problem = this.current;
    const r = this.record;
    const g = r?.progress ?? null;
    if (problem === null || r?.phase !== 'active' || !isActive(this.stateOf(problem))) {
      return false;
    }
    // (a run just launched may show the run before's progress, or none)
    if ((g?.slideFreed ?? null) !== null) {
      return false;
    }
    return (
      this.launched.get(problem)?.sliding?.windowFromSaved === true ||
      (g?.slideCarriedFrom ?? null) !== null
    );
  }

  /**
   * Whether the problem shown is analysed now: a take-apart, or a Tilted
   * Square problem's other tilts tried (`tilting`): either freezes it.
   */
  get analysing(): boolean {
    const r = this.record;
    return (this.problem?.analysing ?? false) || r?.analysis?.active === true || this.tilting;
  }

  /**
   * Whether the other tilts of the problem shown are being tried (decision
   * 0056): its try's progress came and its end not yet, or the snapshot
   * shows a tilt under way (a quick try may end before any progress).
   */
  get tilting(): boolean {
    const p = this.problem;
    return (
      p !== null &&
      (this.record?.tilts?.active === true || p.otherTilts.some((t) => t.state === 'running'))
    );
  }

  /**
   * The other tilts of the problem shown as freshest known: the try's last
   * progress while it runs, else the snapshot's ([] off a tilted puzzle).
   */
  get otherTilts(): OtherTilt[] {
    const live = this.record?.tilts;
    if (live?.active === true && live.tilts.length > 0) {
      return live.tilts;
    }
    return this.problem?.otherTilts ?? [];
  }

  /** How far the board under way of the tilts' try is (0 to 1). */
  get tiltCurrent(): number {
    const live = this.record?.tilts;
    return live?.active === true ? live.current : 0;
  }

  /** The other tilt of the tab shown, or null on the tray's own. */
  get shownTilt(): OtherTilt | null {
    const t = this.tiltTab;
    return t === null ? null : (this.otherTilts.find((x) => sameTilt(x, t)) ?? null);
  }

  /** Whether a run of the problem shown is under way or ending. */
  get running(): boolean {
    const r = this.record;
    return r !== null && r.phase !== 'none';
  }

  /** Whether a run of the problem shown changes its list now (started here and not over). */
  private get runUnderWay(): boolean {
    const r = this.record;
    return r !== null && (r.phase !== 'none' || r.launched);
  }

  /** Why a sliding problem's start/goal shape cannot be solved yet (null: it can, or no sliding problem). */
  slideError: string | null = null;

  /** Whether the puzzle is a sliding one (its own options, decision 0014). */
  get sliding(): boolean {
    return this.store.snapshot?.grid === 'sliding';
  }

  /** Whether the puzzle is a stacking one (its own options, decision 0015). */
  get stacking(): boolean {
    return this.store.snapshot?.grid === 'stacking';
  }

  /** The family of the puzzle's options. */
  get family(): Family {
    return familyOf(this.store.snapshot?.grid);
  }

  /**
   * Whether the puzzle's grid has a take-apart (spheres have none). A
   * Tilted Square puzzle's pieces lie flat in a tray: they are not taken
   * apart either.
   */
  get canDisassemble(): boolean {
    const grid = this.store.snapshot?.grid;
    return (
      !this.tilted && this.store.info?.grids.find((g) => g.grid === grid)?.disassemble !== false
    );
  }

  /**
   * Whether the shown sliding problem's board has the relaxed puzzle
   * (sliding.gridAdvice's relaxed): the Relaxed puzzle box is grayed where
   * it has not; null while not known (another grid, not read yet).
   */
  get boardRelaxed(): boolean | null {
    const r = this.relaxedRead;
    return this.sliding && r !== null && r.problem === this.current ? r.relaxed : null;
  }

  /**
   * The shown sliding problem's half-built move while its solve is paused
   * (the paused note: "Move 179's work so far is kept: 23 GB"); null with
   * none.
   */
  get slideHalfBuilt(): { move: number; bytes: number } | null {
    const h = this.halfBuiltRead;
    return h !== null && h.problem === this.current && this.sliding ? h : null;
  }

  /**
   * How the shown sliding problem's search is stored, as the Details line
   * and the Performance Analysis say it (SlideStorage): only its newest
   * moves, from which move (the switch this page launched, or the engine's
   * slideCarriedFrom), and whether as the relaxed puzzle; null for a search
   * that keeps every level, or not known (a run this page did not start).
   */
  get slideStorage(): SlideStorage | null {
    const id = this.current;
    if (id === null || !this.sliding) {
      return null;
    }
    const carried = this.solves.peek(id)?.progress?.slideCarriedFrom ?? null;
    if (carried !== null) {
      return { from: carried[0] + carried[1], relaxed: true, carried: true };
    }
    const o = this.launched.get(id)?.sliding;
    if (o?.newestOnly !== true) {
      return null;
    }
    return {
      from: this.switchedAt.get(id) ?? null,
      relaxed: o.relaxed === true && o.optimizedPaths === true && this.boardRelaxed === true,
    };
  }

  /** Whether the puzzle is a Tilted Square puzzle (decision 0045). */
  get tilted(): boolean {
    return this.store.snapshot?.tray != null;
  }

  /** A stacking problem's board (null: none read, or another grid). */
  board: Board | null = null;

  /** A stacking problem's saved search, as the last read found it (null: none). */
  savedSearch: SavedSearch | null = null;

  /**
   * A paused sliding solve that Continue would search all over again, as
   * Solve would (solve.status.continueStartsOver: its saved search was
   * deleted from the cache, say), as the last read found it: the run card
   * offers Solve.
   */
  continueStartsOver = false;

  /** The one solver of a stacking problem's board (syncSolverTypeMenu). */
  get stackingSolver(): 'stacking' | 'panex' {
    const id = this.detail?.rodSet ?? null;
    const set = this.store.snapshot?.rodSets.find((r) => r.id === id);
    return stackingSolverOf(set?.panexColumns ?? false);
  }

  /**
   * Why a stacking problem cannot be solved as it stands (no board, a rule
   * broken: Solve's and Continue's tooltip in the original); null when it
   * can, or on other grids.
   */
  get stackError(): string | null {
    if (!this.stacking || this.detail === null) {
      return null;
    }
    if (this.detail.rodSet === null) {
      return 'Choose a rod set with Set Start/Goal Rods';
    }
    return this.board?.error ?? null;
  }

  /** The SolveOptions of the options shown. */
  private optionsNow(o: SearchOptions = this.options): ReturnType<typeof solveOptions> {
    return solveOptions(o, this.limits, this.family, this.stackingSolver);
  }

  /** The label of a shape (S1...), or its id. */
  labelOf(shape: string): string {
    return this.store.snapshot?.shapes.find((s) => s.id === shape)?.label ?? shape;
  }

  /** Whether an analysis this session found a solution not to come apart. */
  inseparable(id: string): boolean {
    return this.current !== null && (this.inseparables.get(this.current)?.has(id) ?? false);
  }

  /** The row selected, if its page came. */
  get selected(): SolutionRow | null {
    return this.sel < 0 ? null : (this.pager?.row(this.sel) ?? null);
  }

  /**
   * The moves of a sliding or stacking problem's solution (it has one at
   * most: the fewest moves); null without one, or before its row came.
   */
  moves(): number | null {
    return this.pager?.row(0)?.moves ?? null;
  }

  /** Shows another problem. */
  selectProblem(id: string): void {
    if (id === this.current) {
      return;
    }
    this.current = id;
    this.detail = null;
    this.board = null;
    this.savedSearch = null;
    this.continueStartsOver = false;
    this.tiltTab = null;
    this.preview.clear();
    byId('leftS').dataset.revision = '';
    this.newPager(true);
    this.load();
    this.render();
    this.offerSwaps();
  }

  /** Draws the cards, the tag and the status. */
  render(): void {
    this.syncPreview();
    this.runCard.render();
    this.solCard.render();
    this.explorer.refresh();
    this.renderTag();
    if (tab === 'solver') {
      updateStatus();
    }
  }

  private renderTag(): void {
    this.view3d.renderLabels();
  }

  /** Whether the view shows the live preview (nothing chosen, no explorer open, a picture drawn). */
  get previewShown(): boolean {
    return this.view3d.solutionLayer === 'preview';
  }

  // the newest picture of the problem shown's run, while the preview is on
  private showPreview(): void {
    if (tab !== 'solver') {
      return;
    }
    const shot = this.current === null ? null : (this.solves.peek(this.current)?.preview ?? null);
    this.preview.show(prefs.livePreview && shot?.problem === this.current ? shot : null);
  }

  // the engine sends pictures of the problem shown's runs, while the preview is on
  private syncPreview(): void {
    const store = this.store;
    if (!store.running) {
      return;
    }
    // only while the Solver is shown: elsewhere no picture is drawn
    const want = prefs.livePreview && tab === 'solver' ? this.current : null;
    const generation = store.generation;
    const was = this.previewFor.generation === generation ? this.previewFor.problem : null;
    if (this.previewFor.generation === generation && was === want) {
      return;
    }
    this.previewFor = { generation, problem: want };
    // a problem gone, or an engine without the method (an older demo): nothing to tell
    const quiet = (): void => undefined;
    if (was !== null && store.snapshot?.problems.some((q) => q.id === was) === true) {
      store.engine.call('solve.preview', { problem: was, on: false }).catch(quiet);
    }
    if (want !== null) {
      store.engine.call('solve.preview', { problem: want, on: true }).catch(quiet);
    }
  }

  /** The shown problem's chip style, by its place in the list. */
  probChip(id: string | undefined = this.problem?.id): string {
    return problemChipStyle(this.store.snapshot?.problems.findIndex((q) => q.id === id) ?? 0);
  }

  /** The status bar in the Solver workspace (HTML): run-text.ts'. */
  statusLine(): string {
    return statusLine(this);
  }

  /** Whether this problem's Abort is under way (the user said yes, the snapshot does not show it yet). */
  isAborting(problem: string): boolean {
    return this.aborting === problem;
  }

  /**
   * Whether the problem shown can be solved: it has its result (a stacking
   * one its board), and a sliding puzzle's start and goal or a stacking
   * one's stacks are valid (Solve is grayed otherwise, its tooltip saying why).
   */
  get readyToSolve(): boolean {
    const p = this.problem;
    const board = this.stacking ? p?.rodSet != null : p?.result != null;
    return p !== null && board && (this.slideError ?? this.stackError) === null;
  }

  // ---- loading ----

  private documentChanged(): void {
    const store = this.store;
    const snap = store.snapshot;
    if (store.generation !== this.generation) {
      this.generation = store.generation;
      // the old document's edits wait no more; its revisions are not this one's
      this.waits.release(-1, store.generation);
      this.shown = -1;
      this.current = null;
      this.detail = null;
      this.board = null;
      this.savedSearch = null;
      this.continueStartsOver = false;
      this.inseparables.clear();
      this.analysisRun = null;
      this.halfBuiltRead = null;
      this.launched.clear();
      this.aborted.clear();
      this.tiltTab = null;
      this.changeWaiters = [];
      this.player.close();
      this.preview.clear();
      this.pager?.close();
      this.pager = null;
    }
    if (snap !== null) {
      const ids = snap.problems.map((p) => p.id);
      if (this.current === null || !ids.includes(this.current)) {
        this.current = snap.problems[0]?.id ?? null;
        this.tiltTab = null;
        this.detail = null;
        this.board = null;
        this.savedSearch = null;
        this.continueStartsOver = false;
        this.newPager(true);
      }
    }
    // out of sight, an edit of the same document is read when the tab is
    // shown (another document is read at once)
    if (tab !== 'solver' && snap !== null && store.running && this.shown >= 0) {
      this.stale = true;
      this.keepRevision();
      // the menus ask whether a stacking problem's search is saved (Export ▸ Paused Solver State)
      if (snap.grid === 'stacking') {
        this.readSavedState();
      }
      return;
    }
    this.stale = false;
    this.load();
    this.render();
  }

  /**
   * Out of sight: the page says the cards are at the snapshot's revision
   * (`#leftS[data-revision]`, which the e2e tests wait on), and the edits
   * waiting for it go on: nothing is drawn for them until the tab is shown.
   */
  private keepRevision(): void {
    const snap = this.store.snapshot;
    if (snap === null) {
      return;
    }
    const left = byId('leftS');
    left.dataset.problem = this.current ?? '';
    left.dataset.revision = String(snap.revision);
    this.waits.release(snap.revision, this.store.generation);
  }

  /**
   * Reads again only what the cache folder holds of the solve shown
   * (solve.status: savedSearch, continueStartsOver), when its files may
   * have been deleted; the run card is drawn again when that changed.
   */
  private readSavedState(): void {
    const id = this.current;
    const grid = this.store.snapshot?.grid;
    if (id === null || !this.store.running || (grid !== 'sliding' && grid !== 'stacking')) {
      return;
    }
    this.store.engine
      .call('solve.status', { problem: id }, { coalesce: 'solver:saved-state' })
      .then(
        (st) => {
          if (id !== this.current) {
            return;
          }
          const changed =
            st.continueStartsOver !== this.continueStartsOver ||
            JSON.stringify(st.savedSearch) !== JSON.stringify(this.savedSearch);
          this.savedSearch = st.savedSearch;
          this.continueStartsOver = st.continueStartsOver;
          if (changed) {
            this.render();
          }
          if (this.sliding) {
            this.readHalfBuilt(id);
          }
        },
        (err: unknown) => {
          if (!isQuietError(err)) {
            reportError(err, 'The solve’s state could not be read');
          }
        },
      );
  }

  /** Reads the problem shown again (problem.get); the newest load wins. */
  private load(): void {
    const store = this.store;
    const snap = store.snapshot;
    if (snap === null || !store.running) {
      return;
    }
    const n = ++this.loads;
    const revision = snap.revision;
    const generation = store.generation;
    const id = this.current;
    if (id === null) {
      this.loaded(n, revision, generation, null);
      return;
    }
    // a sliding problem's start/goal shape: whether Solve can start (its validity bar)
    const result = snap.problems.find((q) => q.id === id)?.result ?? null;
    const tray =
      snap.grid === 'sliding' && result !== null && isTray(snap.shapes.find((x) => x.id === result))
        ? result
        : null;
    // a stacking problem's board (its validity, its center for the player)
    // and its saved search; whether a sliding problem's Continue would
    // start over
    const stacking = snap.grid === 'stacking';
    const status = stacking || snap.grid === 'sliding';
    Promise.all([
      store.engine.call('problem.get', { problem: id }, { coalesce: 'solver:problem.get' }),
      tray === null
        ? Promise.resolve(null)
        : store.engine.call(
            'sliding.tray',
            { tray, problem: id },
            { coalesce: 'solver:sliding.tray' },
          ),
      stacking
        ? store.engine.call(
            'stacking.board',
            { problem: id, goal: false },
            { coalesce: 'solver:stacking.board' },
          )
        : Promise.resolve(null),
      status
        ? store.engine.call('solve.status', { problem: id }, { coalesce: 'solver:solve.status' })
        : Promise.resolve(null),
    ]).then(
      ([d, t, b, st]) => {
        // only the newest load of this document writes what it read (cleanup item 6.7)
        if (n !== this.loads || generation !== store.generation) {
          return;
        }
        if (id === this.current) {
          this.slideError = t?.error ?? null;
          // a solution shown before the board came is placed again around its middle
          const first = this.board === null && b !== null;
          this.board = b;
          if (first) {
            this.player.restyle();
          }
          this.savedSearch = st?.savedSearch ?? null;
          this.continueStartsOver = st?.continueStartsOver ?? false;
          this.loaded(n, revision, generation, d);
        }
      },
      (err: unknown) => {
        // a newer load answers for the edits waiting (it was asked for a later revision)
        if (n !== this.loads) {
          return;
        }
        // the problem went meanwhile, or the engine stopped: no news; any
        // other failure is said; either way the edits waiting for this
        // revision go on (a restarted engine never comes back to it)
        if (!isQuietError(err)) {
          reportError(err, 'The problem could not be read');
        }
        this.waits.release(revision, generation);
      },
    );
  }

  private loaded(n: number, revision: number, generation: number, d: ProblemDetail | null): void {
    if (n !== this.loads) {
      return;
    }
    const before = this.detail;
    this.detail = d;
    this.shown = revision;
    // the stored options, unless the problem's are being changed here
    if (d !== null && (before?.id !== d.id || !this.editingOptions)) {
      this.options = readOptions(d.solverSettings, undefined, this.family, this.canDisassemble);
    }
    if (d !== null && this.sliding) {
      this.readRelaxed(d.id, revision);
      this.readHalfBuilt(d.id);
    }
    const left = byId('leftS');
    left.dataset.problem = this.current ?? '';
    left.dataset.revision = String(revision);
    if (this.tiltTab !== null && this.shownTilt === null) {
      // the tray's tilt changed: the tab's tilt is no other tilt now
      this.tiltTab = null;
      this.newPager(true);
    }
    if (this.pager === null && this.current !== null) {
      this.newPager(false);
    }
    this.render();
    // the live preview's last picture, drawn now that the problem's parts
    // are known (one that came before them was not: a reloaded page)
    this.showPreview();
    this.waits.release(revision, generation);
    // a load that was under way when the tab was left: the page stays at the snapshot's revision
    if (this.stale) {
      this.keepRevision();
    }
  }

  /** Resolves when the cards show a revision at least this one (or another document came). */
  whenShown(revision: number): Promise<void> {
    // out of sight, nothing is drawn for an edit: it waits for the snapshot only
    return whenShown(
      this.store,
      this.waits,
      () => (this.stale ? Number.POSITIVE_INFINITY : this.shown),
      revision,
    );
  }

  // ---- the solutions list ----

  /** A new pager for the problem shown and the sort (`reset`: the selection too). */
  private newPager(reset: boolean): void {
    this.pager?.close();
    this.pager = null;
    if (reset) {
      this.sel = -1;
      this.selId = null;
      this.player.show(null, null);
    }
    const id = this.current;
    if (id === null || !this.store.running) {
      this.solCard.render();
      return;
    }
    const pager = new SolutionPager(
      this.store.engine,
      id,
      this.sortBy,
      this.descending,
      this.tiltTab,
    );
    pager.onError((e) => {
      reportError(e, 'The solutions could not be read');
    });
    pager.onChange(() => {
      if (pager === this.pager) {
        this.pageChanged();
      }
    });
    this.pager = pager;
    this.solCard.render();
    pager.want(0, 100);
  }

  // new rows: keep the solution selected where it went, or select the first
  private pageChanged(): void {
    const pager = this.pager;
    if (pager === null) {
      return;
    }
    const total = pager.total ?? 0;
    if (total === 0) {
      this.sel = -1;
      this.selId = null;
    } else if (this.selId !== null) {
      const at = pager.indexOf(this.selId);
      if (at >= 0) {
        this.sel = at;
      } else {
        this.sel = Math.min(Math.max(this.sel, 0), total - 1);
        this.selId = pager.row(this.sel)?.id ?? null;
      }
    } else if (this.sel >= 0 || !this.runUnderWay) {
      // the first solution, unless a run is changing the list (it is chosen once the run is over)
      this.sel = Math.min(Math.max(this.sel, 0), total - 1);
      this.selId = pager.row(this.sel)?.id ?? null;
    }
    this.solCard.render();
    if (this.sliding || this.stacking) {
      // the Moves line reads the solution's row
      this.runCard.render();
    }
    this.showSelected();
    this.renderTag();
    if (tab === 'solver') {
      updateStatus();
    }
  }

  // the player shows the solution selected: only while the Solver is shown,
  // and only a row of the list's newest version (an older one may be gone)
  private showSelected(): void {
    const row = this.selected;
    if (this.sel < 0) {
      this.player.show(null, null);
      this.explorer.refresh();
      return;
    }
    if (row === null || tab !== 'solver' || this.pager?.current(this.sel, this.sel + 1) !== true) {
      return;
    }
    this.player.show(this.current, row, this.tiltTab);
    this.explorer.refresh();
  }

  /** Selects the solution at a place of the sorted list (clamped). */
  select(i: number): void {
    const total = this.pager?.total ?? 0;
    if (total === 0) {
      return;
    }
    this.sel = Math.max(0, Math.min(total - 1, i));
    const row = this.pager?.row(this.sel);
    this.selId = row?.id ?? null;
    this.pager?.want(this.sel - 50, this.sel + 50);
    this.solCard.selectionChanged();
    this.showSelected();
    this.renderTag();
  }

  /**
   * Sorts by a key: a header's first click its first way, the second the
   * other way, the third the saved order (`list`) again.
   */
  sort(k: SortKey): void {
    if (this.sortBy !== k) {
      this.sortBy = k;
      this.descending = firstDescending(k);
    } else if (k !== 'list' && this.descending === firstDescending(k)) {
      this.descending = !this.descending;
    } else {
      this.sortBy = 'list';
      this.descending = false;
    }
    this.sel = 0;
    this.selId = null;
    this.newPager(false);
  }

  // ---- the other tilts of a Tilted Square problem (decision 0056) ----

  /** Shows a tab of the Solutions card: the tray's own tilt (null), or another. */
  selectTilt(tilt: TiltSlope | null): void {
    if (sameTilt(tilt, this.tiltTab)) {
      return;
    }
    this.tiltTab = tilt === null ? null : { down: tilt.down, over: tilt.over };
    // a tilt's list has no disassemblies to sort by
    if (tilt !== null && (this.sortBy === 'level' || this.sortBy === 'moves')) {
      this.sortBy = 'list';
      this.descending = false;
    }
    this.newPager(true);
    this.render();
    this.offerSwaps();
  }

  /** Try other tilts: the problem's pieces at the tilts without a finished result (tray.tiltsStart, one undo step). */
  async tryTilts(): Promise<void> {
    const problem = this.current;
    if (problem === null || !this.tilted || this.busyNow()) {
      return;
    }
    if (this.edits.refuse(this.store.solving)) {
      return;
    }
    await this.edits.mutate(
      'Try other tilts',
      () =>
        this.store.engine
          .call('tray.tiltsStart', { problem, options: this.optionsNow() })
          .then((r) => {
            // under way from the reply on: its end is told (tray.tiltsEnded)
            this.solves.tiltsStarting(problem);
            return r;
          }),
      (r) => this.whenShown(r),
    );
  }

  /** Stops the try of the other tilts; the tilts finished are kept. */
  async stopTilts(): Promise<void> {
    const problem = this.current;
    if (problem === null || !this.tilting) {
      return;
    }
    try {
      await this.store.engine.call('tray.tiltsStop', { problem });
    } catch (e) {
      // ended meanwhile: nothing to stop
      if (!(e instanceof EngineError && e.errc === 'invalid_state')) {
        reportError(e, 'Stop');
      }
    }
  }

  // a try of the problem shown ended: what stopped it, when it was no stop asked for
  private tiltsChanged(problem: string): void {
    const t = this.solves.peek(problem)?.tilts;
    if (t === null || t === undefined || t.active || t.failure === null) {
      return;
    }
    flash(`The other tilts could not be tried: ${t.failure}`, 6000);
  }

  /**
   * Use this tilt: the tray set to the tilt of the assembly shown, the grid
   * at the board it lies on (tray.set, one undo step); a solve then lists
   * it among the problem's solutions.
   */
  async useTilt(): Promise<void> {
    const tilt = this.tiltTab;
    const b = this.player.tiltBoard;
    if (
      this.current === null ||
      tilt === null ||
      b === null ||
      this.player.tilt === null ||
      this.player.row?.id !== this.selId ||
      this.calling
    ) {
      return;
    }
    if (this.edits.refuse(this.running || this.analysing || this.store.solving)) {
      return;
    }
    const unfit = unfitIds(this.store.snapshot?.shapes ?? []);
    const done = await this.edits.mutate(
      'Use this tilt',
      () =>
        this.store.engine.call('tray.set', {
          tray: {
            over: b.over,
            down: b.down,
            placement: 'custom',
            shiftX: b.shiftX,
            shiftY: b.shiftY,
          },
        }),
      (r) => this.whenShown(r),
    );
    if (done === null) {
      return;
    }
    this.selectTilt(null);
    const note = unfitNote(unfit, this.store.snapshot?.shapes ?? []);
    flash(
      note ??
        `The tray is ${b.down === 0 ? 'straight' : `at ${tiltName(b.down, b.over)}`}, the grid where the assembly lies: Solve lists it`,
      6000,
    );
  }

  // ---- options (stored with the problem: problem.setSolverSettings) ----

  /** Options being stored now (the problem's are not read over them meanwhile). */
  private editingOptions = false;

  /** Whether the options can be changed now (not while the problem is solved or analysed). */
  get optionsFrozen(): boolean {
    return (
      this.running ||
      this.analysing ||
      isActive(this.current === null ? 'idle' : this.stateOf(this.current))
    );
  }

  /** A check box changed (normalized by the original's rules), or the solver or the sort. */
  async setOption(change: Partial<SearchOptions>, box: BoxName | null = null): Promise<void> {
    const problem = this.current;
    const d = this.detail;
    if (problem === null || d === null) {
      return;
    }
    if (this.edits.refuse(this.optionsFrozen)) {
      this.render();
      return;
    }
    const next = normalize(
      { ...this.options, ...change },
      box,
      this.family,
      this.canDisassemble,
    ).options;
    if (sameOptions(next, this.options)) {
      this.render();
      return;
    }
    this.options = next;
    this.render();
    this.editingOptions = true;
    try {
      await this.edits.mutate(
        'Solver options',
        () =>
          this.store.engine.call('problem.setSolverSettings', {
            problem,
            settings: writeOptions(next, d.solverSettings, this.family, this.tilted),
          }),
        (r) => this.whenShown(r),
      );
    } finally {
      this.editingOptions = false;
    }
    if (this.detail !== null) {
      this.options = readOptions(
        this.detail.solverSettings,
        undefined,
        this.family,
        this.canDisassemble,
      );
    }
    this.render();
  }

  /**
   * Stores a problem's Relaxed puzzle box (the type a switch as the relaxed
   * puzzle, or Choose Search Type, makes the problem's): through setOption
   * for the problem shown, else over its stored settings.
   */
  private async storeRelaxed(problem: string, on: boolean): Promise<void> {
    if (problem === this.current) {
      await this.setOption({ relaxed: on }, 'relaxed');
      return;
    }
    const d = await this.store.engine.call('problem.get', { problem }).catch(() => null);
    if (d === null || d.solverSettings.relaxed === on) {
      return;
    }
    const settings = { ...d.solverSettings, relaxed: on };
    delete settings.efficiency;
    await this.edits.mutate(
      'Solver options',
      () => this.store.engine.call('problem.setSolverSettings', { problem, settings }),
      (r) => this.whenShown(r),
    );
  }

  /**
   * Reads whether the shown problem's board has the relaxed puzzle
   * (sliding.gridAdvice), once a revision, not while a run of it is under
   * way (its board is frozen then); the card drawn again when it changes.
   */
  private readRelaxed(problem: string, revision: number): void {
    const r = this.relaxedRead;
    if (r !== null && r.problem === problem && (r.revision === revision || this.optionsFrozen)) {
      return;
    }
    void this.store.engine.call('sliding.gridAdvice', { problem }).then(
      (a) => {
        if (problem !== this.current) {
          return;
        }
        const was = this.boardRelaxed;
        this.relaxedRead = { problem, revision, relaxed: a.relaxed };
        if (was !== a.relaxed) {
          this.runCard.render();
        }
      },
      () => {
        // (not read: the box stays as it is, the engine refuses what does not apply)
      },
    );
  }

  /**
   * Reads the half-built move of a sliding problem's paused search (its
   * folders, solve.searchFolders, each asked sliding.halfBuilt: the first
   * that has one), for the paused note; not while a run of it is under way
   * or with no solve paused (none then). The card is drawn again when it
   * changed.
   */
  private readHalfBuilt(problem: string): void {
    const paused =
      this.store.snapshot?.problems.find((q) => q.id === problem)?.state === 'solving' &&
      !isActive(this.stateOf(problem));
    const show = (h: { move: number; bytes: number } | null): void => {
      if (problem !== this.current) {
        return;
      }
      const was = this.slideHalfBuilt;
      this.halfBuiltRead = h === null ? null : { problem, move: h.move, bytes: h.bytes };
      if (was?.move !== h?.move || was?.bytes !== h?.bytes) {
        this.render();
      }
    };
    if (!paused) {
      show(null);
      return;
    }
    const engine = this.store.engine;
    void (async () => {
      const { folders } = await engine.call('solve.searchFolders', { problem });
      for (const folder of folders) {
        const { halfBuilt } = await engine.call('sliding.halfBuilt', { folder });
        if (halfBuilt !== null) {
          return halfBuilt;
        }
      }
      return null;
    })().then(show, () => {
      // (not read: no note; Continue tells the engine's own word)
    });
  }

  /** Keep at most / keep every n-th (not stored, as the original's). */
  setLimits(change: Partial<Limits>): void {
    this.limitsSet = true;
    this.limits = {
      keepAtMost: Math.max(0, Math.round(change.keepAtMost ?? this.limits.keepAtMost)),
      keepEach: Math.max(1, Math.round(change.keepEach ?? this.limits.keepEach)),
    };
    this.render();
  }

  /**
   * The options a run of a problem was started with by this page; of a run
   * it did not start (the page was reloaded since), the problem shown's as
   * shown, with optimized paths when the problem keeps a grid: the run was
   * started with them (the question at Solve stores no option). A guess
   * that names another search than a paused solve's is refused by the
   * engine (solve.continue), not searched from the first move.
   */
  launchOptions(problem: string): ReturnType<typeof solveOptions> {
    const started = this.launched.get(problem);
    if (started !== undefined) {
      return started;
    }
    const now = this.optionsNow(problem === this.current ? this.options : defaultsOf(this.family));
    const kept = this.store.snapshot?.problems.find((q) => q.id === problem)?.slideGrid ?? 0;
    return this.sliding && kept > 0 ? withOptimizedPaths(now, true) : now;
  }

  /**
   * A tilted problem whose solve found no assembly: the Placements dialog,
   * counting the problem's assemblies on every board the grid can give at
   * once, with the options shown (Try every placement).
   */
  tryPlacements(): void {
    const problem = this.current;
    if (problem === null || !this.tilted || this.calling || this.running || this.analysing) {
      return;
    }
    void openPlacements(
      { store: this.store, mutate: (doing, call) => this.edits.mutate(doing, call) },
      { problem, options: this.optionsNow(), start: true },
    );
  }

  // ---- the run ----

  /**
   * Solve or Continue: the run is the record's once the call is answered.
   * Continue's Start Over (Saved Search Found) is a Solve with the options
   * shown; a Solve of a sliding problem that is not paused tells first the
   * saved searches of it that it would throw away (askDropSaved), unless
   * an Abort here left them.
   */
  async run(asked: 'start' | 'continue'): Promise<void> {
    let kind = asked;
    const problem = this.current;
    if (problem === null || this.calling || this.running || this.analysing) {
      return;
    }
    let options = this.optionsNow();
    if (this.sliding && kind === 'continue') {
      if (options.sliding?.optimizedPaths !== true) {
        // a run that used optimized paths goes on with them: as this session
        // started it, or (a file opened with the solve paused) by the grid
        // the problem keeps
        const kept = this.store.snapshot?.problems.find((q) => q.id === problem)?.slideGrid ?? 0;
        if (this.launched.get(problem)?.sliding?.optimizedPaths ?? kept > 0) {
          options = withOptimizedPaths(options, true);
        }
      }
      // the storage the paused search was saved in, and the questions of
      // its disk stop, of a type changed since and of options that name
      // another search (Saved Search Found)
      const carried = await this.questions.askContinue(problem, options);
      if (carried === null || problem !== this.current || this.busyNow()) {
        return;
      }
      if (carried === 'startOver') {
        // Solve with the options shown, the saved search thrown away
        kind = 'start';
        options = this.optionsNow();
      } else {
        options = carried;
      }
    } else if (this.sliding && !this.abortMode && !this.aborted.has(problem)) {
      // saved searches of a problem that is not paused: told before Solve
      // throws them away
      const folders = await this.questions.savedFolders(problem);
      if (!(await this.questions.askDropSaved(folders))) {
        return;
      }
      if (problem !== this.current || this.busyNow()) {
        return;
      }
    }
    if (this.sliding && kind === 'start' && options.sliding?.optimizedPaths !== true) {
      const type = await this.questions.askSearchType(problem, options);
      if (type === null || problem !== this.current || this.busyNow()) {
        return;
      }
      options = withSearchType(options, type);
      // the type on the grid is the problem's Relaxed puzzle box: its
      // Continue finds the search by it
      if (type !== 'full' && this.options.relaxed !== (type === 'relaxed')) {
        await this.storeRelaxed(problem, type === 'relaxed');
        if (problem !== this.current || this.busyNow()) {
          return;
        }
      }
    }
    if (kind !== 'continue') {
      // the run drops the solutions: nothing of them is read (or played) from now on
      this.sel = -1;
      this.selId = null;
      this.player.show(null, null);
      if (this.tiltTab !== null) {
        // its solutions are what it finds: the tray's own tab
        this.tiltTab = null;
        this.newPager(true);
      }
    }
    await this.launchRun(problem, kind, options);
  }

  /** Full Search after optimized paths found no solution: a new run of every stop. */
  private async searchFully(problem: string): Promise<void> {
    if (problem === this.current) {
      this.sel = -1;
      this.selId = null;
      this.player.show(null, null);
    }
    await this.launchRun(problem, 'start', withOptimizedPaths(this.launchOptions(problem), false));
  }

  /** The call of Solve or Continue for a problem, shown or not. */
  private async launchRun(
    problem: string,
    kind: 'start' | 'continue',
    options: ReturnType<typeof solveOptions>,
  ): Promise<void> {
    const method = kind === 'start' ? 'solve.start' : 'solve.continue';
    this.calling = true;
    this.runCard.render();
    try {
      await this.edits.track(
        this.store.engine.call(method, { problem, options }).then((r) => {
          // before the run's events (decision 0012: the reply first); a
          // deletion the run before told is not flashed again
          const was = this.solves.peek(problem)?.progress ?? null;
          this.carrySeen.set(problem, {
            carried: false,
            freed: (was?.slideFreed ?? null) !== null,
          });
          // the move the search keeps only its newest moves from: the first
          // (a Solve so), or the paused search's depth (Free Disk and
          // Continue); kept as it was by any other Continue
          if (kind === 'start') {
            if (options.sliding?.newestOnly === true) {
              this.switchedAt.set(problem, 0);
            } else {
              this.switchedAt.delete(problem);
            }
          } else if (options.sliding?.freeDisk === true) {
            this.switchedAt.set(problem, was?.searchDepth ?? 0);
          }
          this.solves.launch(problem);
          this.launched.set(problem, options);
          this.aborted.delete(problem);
          if (this.family !== 'brick') {
            void this.questions.tellNote(problem);
          }
          return r;
        }),
      );
    } catch (e) {
      if (kind === 'continue' && e instanceof EngineError && e.errc === 'invalid_argument') {
        // why the solve is not carried on (the options name another search
        // than the paused one, say): to be read, not flashed for a moment
        tell(`${e.detail.charAt(0).toUpperCase()}${e.detail.slice(1)}.`);
      } else {
        reportError(e, kind === 'start' ? 'Solve' : 'Continue');
      }
    } finally {
      this.calling = false;
      this.render();
    }
  }

  // read through a call: the checker keeps the flags narrowed across an await
  private busyNow(): boolean {
    return this.calling || this.running || this.analysing;
  }

  // the same for a run call of any problem
  private callingNow(): boolean {
    return this.calling;
  }

  // whether the long search's notice was closed as its run stopped, read so
  // across its await
  private closedAsRunStopped(): boolean {
    return this.longClosed;
  }

  /**
   * Pause (refused with no run under way: the button is off then). A
   * sliding move that would lose more than a minute and can wait for its
   * end asks first (move-end-text.ts): Pause Now, Pause at End of Move or
   * Cancel; with a pause waiting for the end of the move, Keep Waiting,
   * Pause Now or Keep Searching. Otherwise the run pauses at once.
   */
  async pause(): Promise<void> {
    const problem = this.current;
    const r = this.record;
    if (problem === null || r?.phase !== 'active' || this.calling) {
      return;
    }
    const s = this.moveEndSolveOf(problem);
    const step = pauseStep(s, this.pauseWaiting(problem), this.askAfterMs);
    const sw = this.switches.get(problem);
    if (sw !== undefined && (step !== 'pending' || s === null)) {
      // a switch that pauses at once (or cannot be asked about): Pause
      // keeps the run paused, the switch dropped
      this.switches.delete(problem);
      flash(switchDroppedFlash(sw.choice), 6000);
    }
    if (step === 'now' || s === null) {
      await this.pauseNow(problem, false);
      return;
    }
    const gen = this.store.generation;
    this.moveEndFor = problem;
    let choice: MoveEndChoice | null;
    // a switch of the long search's notice waits for the end of the move:
    // Pause Now (dropping it) or Keep Waiting, never a take-back
    const switching = step === 'pending' && sw !== undefined ? sw : null;
    try {
      choice =
        switching !== null
          ? await askQuestion(
              MOVE_END_WAIT_DIALOG,
              switchPendingQuestion(switching.choice, s),
              'keepWaiting',
            )
          : step === 'pending'
            ? await askPending('pause', s)
            : await askMoveEnd('pause', [s], this.askAfterMs);
    } finally {
      this.moveEndFor = null;
    }
    if (choice === 'now' && switching !== null && this.switches.get(problem) === switching) {
      // dropped even where the move has ended meanwhile: the run stays
      // paused there (nothing cut), as Pause asked
      this.switches.delete(problem);
      flash(switchDroppedFlash(switching.choice), 6000);
    }
    // the run ended meanwhile (the question closed so), is stopping already
    // (its pause at the end of the move taken: nothing is cut, and a
    // solve.pause now would only lose the word pausedAtLevelEnd), or
    // another call came first
    const now = this.solves.peek(problem);
    if (
      gen !== this.store.generation ||
      now?.phase !== 'active' ||
      now.progress?.stage === 'stopping' ||
      this.callingNow()
    ) {
      return;
    }
    switch (choice) {
      case null:
        // no question after all (cannot happen: askWhen said full)
        await this.pauseNow(problem, false);
        break;
      case 'now':
        await this.pauseNow(problem, true);
        break;
      case 'atEnd':
        await this.pauseAtMoveEnd(problem, true, s);
        break;
      case 'takeBack':
        await this.pauseAtMoveEnd(problem, false, s);
        break;
      case 'cancel':
      case 'keepWaiting':
        break;
    }
  }

  /**
   * Whether a pause waits for the end of the move under way of a problem's
   * run (solve.pauseAtLevelEnd): this page's last answer until a newer
   * progress tells the engine's word (slidePauseAtEnd); false with no run.
   */
  pauseWaiting(problem: string): boolean {
    const r = this.solves.peek(problem);
    return r?.phase === 'active' && pauseWaits(r.progress, this.pauseWishes.get(problem));
  }

  /**
   * A pause waits for the end of the move of a problem's run and is shown
   * so (the tag, Activity, the status line, the Pause button's tip, the
   * Performance Analysis): not once the run is stopping (the end of the
   * move taken, or a pause or an abort asked meanwhile) or being aborted.
   */
  pausePending(problem: string): boolean {
    const r = this.solves.peek(problem);
    return (
      this.pauseWaiting(problem) &&
      isActive(this.stateOf(problem)) &&
      r?.progress?.stage !== 'stopping' &&
      !this.isAborting(problem)
    );
  }

  /**
   * The problems whose run is under way: as the journal counts them
   * (launched, or an active state told), or active in the snapshot where
   * no event has told otherwise (a page that met the runs going).
   */
  private runningProblems(): string[] {
    const active = new Set(this.autosave.activeRuns());
    return (this.store.snapshot?.problems ?? [])
      .map((p) => p.id)
      .filter((id) => active.has(id) || isActive(this.stateOf(id)));
  }

  /**
   * The solves under way, as the close question reads them
   * (move-end-text.ts, `closeSolves`): one per run, from its last progress.
   */
  runningSolves(): MoveEndSolve[] {
    const problems = this.store.snapshot?.problems ?? [];
    const runs = this.runningProblems().map((id) => {
      const p = problems.find((x) => x.id === id);
      return {
        problem: id,
        name: problemSubject(p?.name ?? '', p?.label ?? ''),
        assembly: this.autosave.assemblyRun(id),
        progress: this.solves.peek(id)?.progress ?? null,
      };
    });
    return closeSolves(runs, this.family);
  }

  /**
   * Pauses every run under way at once and waits for each to end and the
   * snapshot to show it: a close's Save (shell/files.ts) then writes each
   * solve paused where it stopped, as the engine's end would have paused
   * it, rather than a copy behind the run (an assembly run's as at its
   * last save point: Audit S, finding 5). The journal is held off carrying
   * them on, and the switches of the long search's notice under way are
   * held (none carries its run on now). What it paused is kept, so that a
   * close given up carries it on again (`closeGivenUp`: Audit B's finding
   * 1). A refusal other than a run already ended is thrown.
   *
   * For a close (Close Now, a quit that closes at once, an OS shutdown, a
   * close's Save, New or Open; SLIDE-PAUSE-KEEP-WORK-PLAN D.7, D.8) the wait
   * for the runs' end shows the Saving dialog while their pauses write the
   * work of their moves (saving-wait.ts), and says how it ended: `ended`;
   * `dropped` (Drop This Move and Quit Now where the close may go at once,
   * `leaves`: the runs told to keep nothing of their moves, and not waited
   * for); `hung` (no run told work for 15 s, counted from before the pause
   * calls, so an engine that answers none of them does not hold the close:
   * Audit D's S2); `gone` (another document meanwhile: the engine died).
   * `shown` is called when the dialog shows. A second call while the first
   * waits (a shutdown's or the window's beside New's) joins its wait and
   * adds to what it holds (Audit D's M7).
   */
  async pauseAll(saving: SavingAsk): Promise<SavingEnd | 'gone'> {
    const gen = this.store.generation;
    const runs = this.runningProblems();
    // the solves are saved where they pause: no switch carries one on now
    // (each one held, its run carried on with it if the save fails; one
    // whose run this pauses is cut by the close, as closePauseNow marks it)
    const held = new Map(this.switches);
    for (const [p, sw] of held) {
      sw.cutByClose ||= runs.includes(p);
    }
    this.switches.clear();
    this.closeChangeIfGone();
    // the user's pause waiting is theirs, a switch's is not
    const { mine, cut } = pausedAtOnce(
      this.closeRuns().filter((r) => runs.includes(r.problem)),
      (p) => this.pauseWaiting(p) && !held.has(p),
    );
    const now: HeldPauses<SwitchUnderWay> = { generation: gen, mine, cut, switches: held };
    const was = this.savePauses;
    this.savePauses = this.pausingAll > 0 && was?.generation === gen ? joinPauses(was, now) : now;
    if (runs.length === 0) {
      return 'ended';
    }
    this.pausingAll++;
    this.calling = true;
    this.runCard.render();
    const paused = pauseEvery(runs, (problem) => {
      this.autosave.hold(problem);
      return this.edits.track(this.store.engine.call('solve.pause', { problem }));
    }).finally(() => {
      this.calling = false;
      this.render();
    });
    try {
      // the hang guard runs from now, before the calls are answered
      const end = await this.savingWaitOf(gen).join(saving, runs, paused);
      return gen === this.store.generation ? end : 'gone';
    } finally {
      this.pausingAll--;
    }
  }

  /**
   * The wait while the runs a close paused write the work of their moves,
   * with the Saving dialog (`pauseAll`); one at a time in a document: a
   * second close's joins the first.
   */
  private savingWaitOf(gen: number): SavingWait {
    const mine = (): boolean => gen === this.store.generation;
    return this.savingWaits.of(
      gen,
      (over) =>
        new SavingWait(
          {
            runs: (problems) => {
              if (!mine()) {
                return [];
              }
              const active = this.runningProblems();
              return problems
                .filter((problem) => active.includes(problem))
                .map((problem) => ({
                  problem,
                  progress: this.solves.peek(problem)?.progress ?? null,
                }));
            },
            ended: async (problems) => {
              let rev = -1;
              for (const problem of problems) {
                rev = Math.max(rev, await this.solves.whenEnded(problem));
              }
              if (mine()) {
                await this.store.whenRevision(rev);
              }
            },
            drop: (problems) => (mine() ? this.dropMoves(problems) : Promise.resolve()),
          },
          savingDialog(),
          over,
        ),
    );
  }

  /**
   * The Saving dialog's Drop This Move: each run told to keep nothing of
   * the move its pause writes (solve.pause dropMove), so that the engine
   * saves its search at its last whole move; one ended meanwhile is no
   * error.
   */
  private async dropMoves(runs: readonly string[]): Promise<void> {
    await Promise.all(
      runs.map(async (problem) => {
        try {
          await this.edits.track(
            this.store.engine.call('solve.pause', { problem, dropMove: true }),
          );
        } catch (e) {
          if (!(e instanceof EngineError && e.errc === 'invalid_state')) {
            reportError(e, 'Drop');
          }
        }
      }),
    );
  }

  /**
   * The wait of a close answered Close at End of Move (shell/files.ts;
   * close-wait.ts): `asked` the solves the question was asked about. Its
   * calls are made here, the journal held off carrying on what it pauses,
   * and the run card shows a pause at the end of the move as Pause's own.
   */
  closeWait(asked: readonly MoveEndSolve[]): CloseWait {
    // another document since (the engine started again): its problems,
    // whose ids repeat, are not the close's
    const gen = this.store.generation;
    const mine = (): boolean => gen === this.store.generation;
    const wait: CloseWait = new CloseWait(
      {
        runs: () => (mine() ? this.closeRuns() : []),
        pauseAtEnd: (p, on) => (mine() ? this.closePauseAtEnd(p, on) : Promise.resolve(false)),
        pauseNow: (p) => (mine() ? this.closePauseNow(p) : Promise.resolve()),
        whenEnded: (p) => this.solves.whenEnded(p),
        running: (p) => mine() && this.runningProblems().includes(p),
        pauseWaits: (p) => mine() && this.pauseWaiting(p),
        carryOn: (p, how) =>
          mine()
            ? this.carryOnAfterClose(p, how, () => this.closeSwitch(p, wait))
            : Promise.resolve(),
      },
      asked,
      this.askAfterMs,
    );
    // a switch of the long search's notice under way is held by the close:
    // its run stays paused for it, and is switched only if it is taken back
    // or given up
    this.closeLive = wait;
    for (const sw of this.switches.values()) {
      sw.close = wait;
    }
    this.closeChangeIfGone();
    for (const [p, c] of this.closeSwitches) {
      if (c.wait.over) {
        this.closeSwitches.delete(p);
      }
    }
    void wait.takenBack.then(() => {
      for (const [p, c] of this.closeSwitches) {
        if (c.wait === wait) {
          void this.carryOnAfterClose(p, null, () => this.closeSwitch(p, wait));
        }
      }
    });
    return wait;
  }

  /** The switch a close's wait holds for a problem's run, taken out (null: none, or another close's). */
  private closeSwitch(problem: string, wait: CloseWait): SwitchUnderWay | null {
    const held = this.closeSwitches.get(problem);
    if (held?.wait !== wait) {
      return null;
    }
    this.closeSwitches.delete(problem);
    return held.sw;
  }

  /**
   * A close given up after its pauses (shell/files.ts: its Save failed or
   * left something unsaved, or a pause was refused; Audit B's finding 1):
   * the runs its Save paused at once (`pauseAll`), and those its wait for
   * the end of the move paused (`wait`, Close at End of Move), carried on
   * again once they have paused, each switch of the long search's notice
   * held with its run; never a run the user had paused, or asked to pause
   * at the end of its move, before the close. How many solves go on, and
   * the moves the close's pauses cut, for the words.
   */
  closeGivenUp(wait: CloseWait | null): { goOn: number; cut: CutMove[] } {
    const goOn = new Set<string>();
    const cut: CutMove[] = [];
    if (wait !== null) {
      void wait.giveUp();
      for (const p of wait.carried) {
        goOn.add(p);
      }
      cut.push(...wait.cut);
    }
    const s = this.savePauses;
    this.savePauses = null;
    if (s !== null && s.generation === this.store.generation) {
      for (const p of new Set([...s.mine, ...s.switches.keys()])) {
        goOn.add(p);
        const sw = s.switches.get(p) ?? null;
        void this.carryOnAfterClose(p, 'now', () => sw);
      }
      cut.push(...s.cut);
    }
    return { goOn: goOn.size, cut };
  }

  /** The runs under way as a close's wait reads them: the close question's record, stopping or not, how old its progress is. */
  private closeRuns(): CloseWaitRun[] {
    const now = performance.now();
    return this.runningSolves().flatMap((solve) => {
      const problem = solve.problem;
      if (problem === undefined) {
        return [];
      }
      const r = this.solves.peek(problem);
      const p = r?.progress ?? null;
      let seen = this.progressAt.get(problem);
      if (p !== null && seen?.progress !== p) {
        seen = { progress: p, at: now };
        this.progressAt.set(problem, seen);
      }
      return [
        {
          problem,
          solve,
          // its end told and its document.changed not yet (phase ending),
          // or not under way yet: no pause can wait in it (pauseWaiting),
          // and none was taken back
          stopping: p?.stage === 'stopping' || r?.phase !== 'active',
          // a stop asked before the close (a pause, an abort, a save point)
          ending: p?.stage === 'stopping' || r?.phase === 'ending' || this.aborting === problem,
          ageMs: seen === undefined ? 0 : now - seen.at,
        },
      ];
    });
  }

  /**
   * A close's solve.pauseAtLevelEnd (the Pause question's own words follow
   * it: the tag, Activity, the Pause button): true when taken, false when
   * refused (the run cannot wait now, or has ended).
   */
  private async closePauseAtEnd(problem: string, on: boolean): Promise<boolean> {
    try {
      await this.edits.track(this.store.engine.call('solve.pauseAtLevelEnd', { problem, on }));
      this.pauseWishes.set(problem, { on, seen: this.solves.peek(problem)?.progress ?? null });
      return true;
    } catch (e) {
      if (!(e instanceof EngineError && (e.errc === 'unsupported' || e.errc === 'invalid_state'))) {
        reportError(e, 'Close');
      }
      return false;
    } finally {
      this.render();
      this.followPauseWait();
    }
  }

  /** A close's solve.pause, the journal held off carrying the run on; one ended meanwhile is no error. */
  private async closePauseNow(problem: string): Promise<void> {
    this.autosave.hold(problem);
    const sw = this.switches.get(problem);
    if (sw !== undefined) {
      sw.cutByClose = true;
    }
    try {
      await this.edits.track(this.store.engine.call('solve.pause', { problem }));
    } catch (e) {
      // ended meanwhile: nothing to pause (decision 0011: never retried)
      if (!(e instanceof EngineError && e.errc === 'invalid_state')) {
        reportError(e, 'Pause');
      }
    } finally {
      this.render();
    }
  }

  /**
   * A close taken back or given up (close-wait.ts' `giveUp`, `closeGivenUp`):
   * a run it paused is carried on once it has ended paused: one it paused at
   * once (`now`), one it asked to pause at the end of its move (`atEnd`)
   * only where it paused there, or (null) only where a switch of the long
   * search's notice was held for it (`held`, read once the run has ended: a
   * switch's run that pauses later is held then). With the switch's options
   * where one was held, else as it ran (solve.continue without options: the
   * engine keeps a paused solve's). One that ended otherwise, or that
   * another call carried on meanwhile, is left; a switch still under way
   * carries its run on itself (it sees the close taken back). One call at a
   * time for a problem.
   */
  private async carryOnAfterClose(
    problem: string,
    how: CarryOn | null,
    held: () => SwitchUnderWay | null,
  ): Promise<void> {
    if (this.afterClose.has(problem)) {
      return;
    }
    this.afterClose.add(problem);
    try {
      await this.carryOnAfterCloseNow(problem, how, held);
    } finally {
      this.afterClose.delete(problem);
    }
  }

  private async carryOnAfterCloseNow(
    problem: string,
    how: CarryOn | null,
    held: () => SwitchUnderWay | null,
  ): Promise<void> {
    const gen = this.store.generation;
    await this.solves.whenEnded(problem);
    if (this.switches.has(problem)) {
      return;
    }
    const sw = held();
    if (sw === null && how === null) {
      return;
    }
    const r = this.solves.peek(problem);
    if (gen !== this.store.generation || r?.state !== 'paused' || r.launched || this.calling) {
      return;
    }
    if (sw !== null) {
      this.switches.set(problem, sw);
      await this.carrySwitch(problem, sw);
      return;
    }
    if (how === 'atEnd' && r.progress?.pausedAtLevelEnd !== true) {
      // paused otherwise at that move's end (the disk): the user's to answer
      return;
    }
    try {
      await this.edits.track(this.store.engine.call('solve.continue', { problem }));
      this.solves.launch(problem);
      if (this.family !== 'brick') {
        void this.questions.tellNote(problem);
      }
    } catch (e) {
      if (!(e instanceof EngineError && e.errc === 'invalid_state')) {
        reportError(e, 'Continue');
      }
    } finally {
      this.render();
    }
  }

  /** A problem's run as the Pause question reads it, from its last progress (null before the first). */
  private moveEndSolveOf(problem: string): MoveEndSolve | null {
    const p = this.solves.peek(problem)?.progress ?? null;
    if (p === null) {
      return null;
    }
    const name = this.store.snapshot?.problems.find((x) => x.id === problem)?.name ?? '';
    return moveEndSolve(name, this.family, p);
  }

  /**
   * solve.pause: the run pauses now (a sliding move under way cut short).
   * `asked`: after a question, during which the run may have ended.
   */
  private async pauseNow(problem: string, asked: boolean): Promise<void> {
    this.calling = true;
    // a save waiting for an assembly run's save point must not carry it on
    this.autosave.hold(problem);
    this.runCard.render();
    try {
      await this.edits.track(this.store.engine.call('solve.pause', { problem }));
    } catch (e) {
      if (asked && e instanceof EngineError && e.errc === 'invalid_state') {
        // ended while the question was open: nothing to pause (decision 0011: never retried)
        flash('The solve has already stopped', 4000);
      } else {
        reportError(e, 'Pause');
      }
    } finally {
      this.calling = false;
      this.render();
    }
  }

  /**
   * solve.pauseAtLevelEnd: the run pauses at the end of the move under way
   * (`on`), saved, with nothing to search again, or that wait is taken back
   * (a true cancel: no save stops a sliding search, SLIDE-RESUME-PAUSE-PLAN
   * stage 4, so nothing else is waiting for the move's end). `asked` is the
   * run as the question showed it. True when the engine took it.
   */
  private async pauseAtMoveEnd(
    problem: string,
    on: boolean,
    asked: MoveEndSolve,
  ): Promise<boolean> {
    this.calling = true;
    this.runCard.render();
    try {
      await this.edits.track(this.store.engine.call('solve.pauseAtLevelEnd', { problem, on }));
      const p = this.solves.peek(problem)?.progress ?? null;
      this.pauseWishes.set(problem, { on, seen: p });
      const was = asked.move?.level;
      const now = p?.slideMove?.level;
      if (on && was !== undefined && now !== undefined && now > was) {
        // the move asked about ended while the question was open: the
        // search goes on to the end of the one under way
        flash(
          `Move ${was.toLocaleString('en-US')} ended while the question was open: the search pauses at the end of move ${now.toLocaleString('en-US')}`,
          6000,
        );
      }
      return true;
    } catch (e) {
      this.pauseAtMoveEndRefused(e);
      return false;
    } finally {
      this.calling = false;
      this.render();
      this.followPauseWait();
    }
  }

  /** solve.pauseAtLevelEnd refused: why, in a flash; nothing is retried (decision 0011). */
  private pauseAtMoveEndRefused(e: unknown): void {
    if (e instanceof EngineError && e.errc === 'unsupported') {
      // stopping already, or between two starts, preparing, picking its search up
      flash(
        'The search cannot wait for the end of the move now (it is stopping, or not on a move): press Pause again to pause it at once',
        6000,
      );
    } else if (e instanceof EngineError && e.errc === 'invalid_state') {
      flash('The solve has already stopped', 4000);
    } else {
      reportError(e, 'Pause');
    }
  }

  /**
   * A run's end: paused at the end of its move as asked (pausedAtLevelEnd),
   * it is flashed with the move it paused at the end of (its last
   * searchDepth, which may be later than the move the question named); the
   * wish this page kept goes with the run.
   */
  private endedAtMoveEnd(problem: string): void {
    this.pauseWishes.delete(problem);
    const r = this.solves.peek(problem);
    if (
      r?.state === 'paused' &&
      r.progress?.pausedAtLevelEnd === true &&
      !this.switchCarriesOn(problem)
    ) {
      flash(pausedFlash(r.progress.searchDepth), 6000);
    }
  }

  /**
   * Whether the run card's last button is Abort rather than Reset: the
   * solve shown is running or paused (in memory, left solving by a file,
   * or a stacking search saved), as the original's setAbortLabel judged it.
   */
  get abortMode(): boolean {
    if (this.current === null) {
      return false;
    }
    const r = this.record;
    const s = this.stateOf(this.current);
    return (
      (r !== null && r.phase !== 'none') ||
      isActive(s) ||
      s === 'paused' ||
      this.savedSearch !== null ||
      this.problem?.state === 'solving'
    );
  }

  /**
   * Whether the solve shown can be aborted: a run under way, paused in
   * memory, a problem a file left solving, or a stacking problem's search
   * saved on disk (abortable()).
   */
  get abortable(): boolean {
    const r = this.record;
    if (this.current === null || this.calling) {
      return false;
    }
    const s = this.stateOf(this.current);
    const noRun = (r === null || r.phase === 'none') && !isActive(s);
    if (noRun && (this.savedSearch !== null || this.problem?.state === 'solving')) {
      return true;
    }
    if (r === null) {
      return false;
    }
    return (r.phase === 'active' && isActive(s)) || (r.phase === 'none' && s === 'paused');
  }

  /** Whether the solve shown is over and has results to reset (resettable()). */
  get resettable(): boolean {
    const p = this.problem;
    if (p === null || this.calling || this.running || this.analysing || this.abortMode) {
      return false;
    }
    return p.state !== 'unsolved' || p.saved > 0;
  }

  /** Abort (the original's): the hard stop, asked first (it cannot be undone, as in the original). */
  abort(): void {
    const problem = this.current;
    if (problem === null || !this.abortable) {
      return;
    }
    const ask = (keeps: AbortKeeps): void => {
      askConfirm('Abort the solve?', abortText(keeps), 'Abort', () => {
        void this.doAbort(problem);
      });
    };
    const r = this.record;
    if (!this.sliding || r?.phase !== 'active' || !isActive(this.stateOf(problem))) {
      ask('thrown');
      return;
    }
    // a sliding run under way: whether its paused search would be kept is
    // the engine's word
    const mayKeep = this.abortKeepsPaused;
    void this.store.engine.call('solve.status', { problem }).then(
      (st) => {
        ask(abortKeeps(st.abortKeepsPaused, mayKeep));
      },
      () => {
        ask(abortKeeps(null, mayKeep));
      },
    );
  }

  private async doAbort(problem: string): Promise<void> {
    if (!this.abortable || problem !== this.current) {
      return;
    }
    await this.abortSolve(problem);
  }

  /** Reset (the original's, for a solve that is over): its results thrown away as a step, asked first. */
  reset(): void {
    const problem = this.current;
    if (problem === null || !this.resettable) {
      return;
    }
    askConfirm(
      'Reset the problem?',
      'Throw away the solve of this problem: its solutions and what its search went through, so it is unsolved again. Undo (Ctrl+Z) brings them back.',
      'Reset',
      () => {
        void this.doReset(problem);
      },
    );
  }

  private async doReset(problem: string): Promise<void> {
    if (!this.resettable || problem !== this.current) {
      return;
    }
    this.player.holdOpen();
    const r = await this.edits.mutate(
      'Reset',
      () => this.store.engine.call('solve.reset', { problem }),
      (rev) => this.whenShown(rev),
    );
    if (r !== null) {
      flash('Problem reset');
    }
  }

  /**
   * The cache window's Abort and Delete (shell/cache-files.ts, asked there):
   * a problem's run aborted without a question, as the Solver's Abort does
   * it, and its end waited for (an abort under way already is waited for).
   * The run's search goes with it; a run a switch carried on from a saved
   * search leaves that search, the solve paused on it, as Abort does, and
   * the cache window keeps it (main/cache-runs.ts). True once no run of it
   * is under way.
   */
  async abortForCache(problem: string): Promise<boolean> {
    const r = this.solves.peek(problem);
    const under = r !== undefined && (r.phase !== 'none' || r.launched);
    if (this.aborting !== problem && (under || isActive(this.stateOf(problem)))) {
      await this.abortSolve(problem);
    }
    await this.solves.whenEnded(problem);
    const after = this.solves.peek(problem);
    return after === undefined || (after.phase === 'none' && !after.launched);
  }

  /** solve.abort for a problem, shown or not. */
  private async abortSolve(problem: string): Promise<void> {
    this.calling = true;
    this.aborting = problem;
    // a save waiting for this run's save point must not carry it on, nor the journal keep it
    this.autosave.abort(problem);
    if (problem === this.current) {
      this.player.holdOpen();
    }
    this.render();
    try {
      const r = await this.edits.track(this.store.engine.call('solve.abort', { problem }));
      await this.whenShown(r.revision);
      // paused after it: the run carried a saved search on by a switch, and
      // only the search the switch made went
      const st = await this.store.engine.call('solve.status', { problem }).catch(() => null);
      if (st?.state !== 'paused') {
        // the solve gone: Solve after it asks nothing of the searches it left
        this.aborted.add(problem);
      }
      flash(st?.state === 'paused' ? ABORT_KEPT_FLASH : 'Solve aborted', 5000);
    } catch (e) {
      reportError(e, 'Abort');
    } finally {
      this.calling = false;
      this.aborting = null;
      this.render();
    }
  }

  // ---- removing (each asks; undoable) ----

  /** The Remove menu and Del: solution.delete after asking. */
  remove(which: RemoveWhich): void {
    const problem = this.current;
    const row = this.selected;
    const total = this.pager?.total ?? 0;
    // another tilt's assemblies are the try's, not the problem's to remove
    if (problem === null || total === 0 || this.tiltTab !== null) {
      return;
    }
    if (this.edits.refuse(this.running || this.analysing)) {
      return;
    }
    if (which === 'swaps2' || which === 'swaps3') {
      void this.removeSwaps(problem, which === 'swaps2' ? 2 : 3);
      return;
    }
    const needsRow = which === 'one' || which === 'before' || which === 'after';
    if (needsRow && row === null) {
      return;
    }
    const n =
      which === 'one'
        ? 1
        : which === 'before'
          ? (row?.index ?? 0)
          : which === 'after'
            ? total - (row?.index ?? 0) - 1
            : which === 'all'
              ? total
              : null;
    if (n === 0) {
      flash('Nothing to delete');
      return;
    }
    const text = {
      one: 'This removes the selected solution (and its disassembly).',
      before: 'This removes every solution saved before the selected one.',
      after: 'This removes every solution saved after the selected one.',
      withoutDisassembly: 'This removes every assembly that has no stored disassembly.',
      all: 'This removes every solution of this problem.',
    }[which];
    const title =
      n === null
        ? 'Delete the solutions without a disassembly?'
        : `Delete ${String(n)} solution${n === 1 ? '' : 's'}?`;
    askConfirm(title, `${text} Undo (Ctrl+Z) brings them back.`, 'Delete', () => {
      void this.doRemove(problem, which, row?.id ?? null);
    });
  }

  /**
   * Remove swaps of 2 (or 2 or 3) similar pieces: solution.swaps in the
   * list's order, then the question over its groups; a big list is
   * compared as a job (its progress and Cancel in the analysis box), the
   * question coming with solution.swapsEnded.
   */
  private async removeSwaps(problem: string, limit: SwapLimit): Promise<void> {
    if (this.swapsJob !== null) {
      flash('Swapped solutions are being found already');
      return;
    }
    // groups of an earlier job still to be asked about: this asks anew
    this.swapsDue = null;
    this.solCard.renderAnalysis();
    const order = this.swapsOrder();
    const generation = this.store.generation;
    try {
      const r = await this.edits.track(
        this.store.engine.call('solution.swaps', { problem, limit, ...order }),
      );
      if (r.job) {
        // (its swapsEnded comes after this reply: the job is known when it does)
        this.swapsJob = {
          problem,
          limit,
          ...order,
          progress: 0,
          generation,
          changed: false,
          canceled: false,
        };
        this.solCard.renderAnalysis();
      } else if (r.found !== null) {
        await this.askSwaps(problem, limit, order, r.found);
      }
    } catch (e) {
      reportError(e, 'Remove swaps');
    }
  }

  /** The list's sort as Remove swaps takes it: the pager's, which is what the rows show. */
  private swapsOrder(): SwapsOrder {
    return {
      sortBy: this.pager?.sortBy ?? this.sortBy,
      descending: this.pager?.descending ?? this.descending,
    };
  }

  /**
   * Asks about the groups a job brought (swapsDue) where the question is
   * still true and can be seen for what it is (swapsOffer): the document
   * and the list's sort are those the comparison was asked on, no dialog
   * is open (the question would take an open question's place), and the
   * Solver shows the problem's own list (its rows are marked). It waits for
   * the dialogs to close, the tab and the problem to be shown again; groups
   * of a document that changed, or of another order, are dropped and said.
   */
  private offerSwaps(): void {
    const due = this.swapsDue;
    if (due === null) {
      return;
    }
    const { job, found } = due;
    const now = this.swapsOrder();
    const offer = swapsOffer({
      sameDocument: job.generation === this.store.generation,
      canceled: job.canceled,
      dialogOpen: dialogOpen(),
      shown: tab === 'solver' && job.problem === this.current && this.tiltTab === null,
      changed: job.changed,
      sameSort: now.sortBy === job.sortBy && now.descending === job.descending,
    });
    if (offer === 'wait') {
      this.solCard.renderAnalysis();
      if (dialogOpen() && !this.swapsWaits) {
        this.swapsWaits = true;
        onDialogsClosed(() => {
          this.swapsWaits = false;
          this.offerSwaps();
        });
      }
      return;
    }
    this.swapsDue = null;
    this.solCard.renderAnalysis();
    if (offer === 'ask') {
      void this.askSwaps(
        job.problem,
        job.limit,
        { sortBy: job.sortBy, descending: job.descending },
        found,
      );
    } else if (offer !== 'drop') {
      flash(
        offer === 'canceled'
          ? swapsEndedFlash(true, null)
          : offer === 'changed'
            ? SWAPS_CHANGED
            : SWAPS_SORTED,
        5000,
      );
    }
  }

  /** The question over a list's groups (the rows that go marked), and the removal on Remove. */
  private async askSwaps(
    problem: string,
    limit: SwapLimit,
    order: SwapsOrder,
    found: SwapsFound,
  ): Promise<void> {
    if (found.remove === 0) {
      flash(NO_SWAPS);
      return;
    }
    const numbers = await this.solutionNumbers(problem, found.solutionsVersion);
    if (numbers === null) {
      // the list is another one now (a solve added to it): the groups are not its
      flash(SWAPS_CHANGED, 5000);
      return;
    }
    const q = swapsQuestion(found, limit, (id) => numbers.get(id) ?? '?');
    if (q === null || problem !== this.current) {
      return;
    }
    this.solCard.mark(new Set(found.removed.map((r) => r.solution)));
    const k = await askChoice(
      CONFIRM_ID,
      q.title,
      q.text,
      [
        { key: 'cancel', label: 'Cancel', tip: 'Close this question without doing anything' },
        { key: 'ok', label: SWAPS_OK, kind: 'danger' },
      ],
      { details: q.details },
    );
    if (k === 'ok') {
      await this.doRemove(problem, limit === 2 ? 'swaps2' : 'swaps3', null, order);
    }
    this.solCard.mark(null);
  }

  /** Stops the Remove swaps comparison run as a job; its swapsEnded follows. */
  async stopSwaps(): Promise<void> {
    const job = this.swapsJob;
    if (job === null) {
      return;
    }
    // (should it end before the engine takes the stop, its groups are not asked about)
    job.canceled = true;
    try {
      await this.store.engine.call('solution.swapsStop', { problem: job.problem });
    } catch (e) {
      // ended meanwhile: its swapsEnded told it
      if (!(e instanceof EngineError && e.errc === 'invalid_state')) {
        reportError(e, 'Cancel');
      }
    }
  }

  /**
   * Each saved solution's number as the list shows it (its assembly number
   * plus one), by id; null when the list is not the one of `version`
   * (solution.page's solutionsVersion).
   */
  private async solutionNumbers(
    problem: string,
    version: number,
  ): Promise<Map<string, string> | null> {
    const out = new Map<string, string>();
    for (let offset = 0; ; offset += LIMITS.solutions.page) {
      const page = await this.store.engine.call('solution.page', {
        problem,
        sortBy: 'list',
        offset,
        limit: LIMITS.solutions.page,
      });
      if (page.solutionsVersion !== version) {
        return null;
      }
      for (const r of page.rows) {
        out.set(r.id, String(r.assembly + 1));
      }
      if (offset + page.rows.length >= page.total || page.rows.length === 0) {
        return out;
      }
    }
  }

  private async doRemove(
    problem: string,
    which: RemoveWhich,
    solution: string | null,
    order: SwapsOrder | null = null,
  ): Promise<void> {
    const before = this.problem?.saved ?? 0;
    this.player.holdOpen();
    const r = await this.edits.mutate(
      'Delete',
      () =>
        this.store.engine.call('solution.delete', {
          problem,
          which,
          ...(solution !== null && (which === 'one' || which === 'before' || which === 'after')
            ? { solution }
            : {}),
          ...(order !== null && (which === 'swaps2' || which === 'swaps3') ? order : {}),
        }),
      (rev) => this.whenShown(rev),
    );
    if (r !== null) {
      const removed = before - (this.problem?.saved ?? 0);
      flash(removed > 0 ? `${String(removed)} removed` : 'Nothing was removed');
    }
  }

  /** Drops the moves of the selected solution (`one`) or of all, keeping their levels. */
  async deleteDisassembly(one: boolean): Promise<void> {
    const problem = this.current;
    const row = this.selected;
    if (problem === null || (one && row === null) || this.tiltTab !== null) {
      return;
    }
    if (this.edits.refuse(this.running || this.analysing)) {
      return;
    }
    const r = await this.edits.mutate(
      'Delete disassembly',
      () =>
        this.store.engine.call('solution.deleteDisassembly', {
          problem,
          ...(one && row !== null ? { solution: row.id } : {}),
        }),
      (rev) => this.whenShown(rev),
    );
    if (r !== null) {
      flash(
        one && row !== null
          ? `Disassembly of solution ${String(row.assembly + 1)} deleted (assembly kept)`
          : 'All disassemblies deleted (assemblies kept)',
      );
    }
  }

  // ---- analyse (solution.analyse; its results on analyseEnded and its document.changed) ----

  /** Takes saved assemblies apart: the selected one, all, or those without their moves. */
  async analyse(which: 'one' | 'all' | 'missing'): Promise<void> {
    const problem = this.current;
    const row = this.selected;
    if (
      problem === null ||
      (which === 'one' && row === null) ||
      this.analysing ||
      this.tiltTab !== null
    ) {
      return;
    }
    if (this.edits.refuse(this.running)) {
      return;
    }
    const run: AnalysisRun = {
      problem,
      targets: which === 'one' && row !== null ? [row.id] : null,
    };
    try {
      // the assemblies it takes apart, in the stored order (before it starts: the list is frozen then)
      run.targets ??= await this.collectTargets(problem, which === 'missing');
      if (run.targets.length === 0) {
        flash('Nothing to analyse');
        return;
      }
      const r = await this.edits.track(
        this.store.engine.call('solution.analyse', {
          problem,
          which,
          ...(which === 'one' && row !== null ? { solution: row.id } : {}),
          solver: this.options.solver,
          rotations: this.options.checkRotations,
        }),
      );
      this.analysisRun = run;
      this.solves.analysing(problem, r.total);
      flash(`Analysing ${String(r.total)} assembl${r.total === 1 ? 'y' : 'ies'}…`);
    } catch (e) {
      reportError(e, 'Analyse');
    }
  }

  /** Stops the analysis; what it finished is kept. */
  async stopAnalysis(): Promise<void> {
    const problem = this.current;
    // (not for the other tilts' try, which analysing counts too)
    if (
      problem === null ||
      !((this.problem?.analysing ?? false) || this.record?.analysis?.active === true)
    ) {
      return;
    }
    try {
      await this.store.engine.call('solution.analyseStop', { problem });
    } catch (e) {
      reportError(e, 'Stop');
    }
  }

  // the ids of the saved solutions in the stored order (without their moves: `missing`)
  private async collectTargets(problem: string, missing: boolean): Promise<string[]> {
    const out: string[] = [];
    for (let offset = 0; ; offset += LIMITS.solutions.page) {
      const page = await this.store.engine.call('solution.page', {
        problem,
        sortBy: 'list',
        offset,
        limit: LIMITS.solutions.page,
      });
      for (const r of page.rows) {
        if (!missing || r.disassembly !== 'tree') {
          out.push(r.id);
        }
      }
      if (offset + page.rows.length >= page.total || page.rows.length === 0) {
        return out;
      }
    }
  }

  // an analysis ended: the ones it took and that did not come apart cannot be
  private analysisChanged(problem: string): void {
    const a = this.solves.peek(problem)?.analysis;
    const run = this.analysisRun;
    if (a === null || a === undefined || a.active || run?.problem !== problem) {
      return;
    }
    this.analysisRun = null;
    const done = run.targets?.slice(0, a.done) ?? [];
    flash(
      a.failure !== null
        ? `The analysis failed: ${a.failure}`
        : `${a.stopped ? 'Analysis stopped' : 'Analysis done'}: ${String(a.separated)} of ${String(a.done)} taken apart`,
      5000,
    );
    if (done.length === 0) {
      return;
    }
    // its results are in once its document.changed came: read which have their moves now
    void new Promise<void>((done) => {
      this.changeWaiters.push({ problem, done });
    })
      .then(async () => {
        const have = new Set<string>();
        for (let offset = 0; ; offset += LIMITS.solutions.page) {
          const page = await this.store.engine.call('solution.page', {
            problem,
            sortBy: 'list',
            offset,
            limit: LIMITS.solutions.page,
          });
          for (const r of page.rows) {
            if (r.disassembly !== 'none') {
              have.add(r.id);
            }
          }
          if (offset + page.rows.length >= page.total || page.rows.length === 0) {
            break;
          }
        }
        const set = this.inseparables.get(problem) ?? new Set<string>();
        for (const id of done) {
          if (have.has(id)) {
            set.delete(id);
          } else {
            set.add(id);
          }
        }
        this.inseparables.set(problem, set);
        this.solCard.render();
        this.player.restyle();
      })
      .catch((e: unknown) => {
        if (!(e instanceof EngineError && e.errc === 'not_found')) {
          reportError(e, 'The solutions could not be read');
        }
      });
  }

  // ---- keys: the Solver rows of the one table (shell/keys.ts) ----

  /** Where the keyboard focus is: the list, the slider, the seek bar, a piece chip, or elsewhere. */
  private focusOf(target: EventTarget | null): 'list' | 'slider' | 'seek' | 'chip' | null {
    if (tab !== 'solver' || !(target instanceof HTMLElement)) {
      return null;
    }
    if (target.closest('#slvList') !== null) {
      return 'list';
    }
    if (target.id === 'slvSlider') {
      return 'slider';
    }
    if (target.id === 'slvMove') {
      return 'seek';
    }
    if (target.classList.contains('pvc')) {
      return 'chip';
    }
    return null;
  }

  private installKeys(): void {
    const on = (
      action: Parameters<typeof onKey>[0],
      f: (ctx: 'list' | 'slider' | 'seek' | 'chip', e: KeyboardEvent) => boolean,
    ): void => {
      onKey(
        action,
        (e) => {
          const ctx = this.focusOf(e.target);
          return ctx === null ? false : f(ctx, e);
        },
        true,
      );
    };
    // Space and Enter alike
    for (const action of ['play', 'activate'] as const) {
      on(action, (ctx, e) => {
        if (ctx === 'chip') {
          const p = Number((e.target as HTMLElement).dataset.p);
          this.player.cycle(p);
          this.solCard.focusChip(p);
          return true;
        }
        this.player.togglePlay();
        return true;
      });
    }
    on('move.back', (ctx, e) => {
      if (ctx === 'chip') {
        this.solCard.moveChipFocus(e.target as HTMLElement, -1);
        return true;
      }
      this.player.seek(-1);
      return true;
    });
    on('move.forward', (ctx, e) => {
      if (ctx === 'chip') {
        this.solCard.moveChipFocus(e.target as HTMLElement, 1);
        return true;
      }
      this.player.seek(1);
      return true;
    });
    on('move.start', (ctx) => {
      if (ctx === 'chip') {
        return false;
      }
      this.player.seek('start');
      return true;
    });
    on('move.end', (ctx) => {
      if (ctx === 'chip') {
        return false;
      }
      this.player.seek('end');
      return true;
    });
    const step =
      (d: number) =>
      (ctx: 'list' | 'slider' | 'seek' | 'chip'): boolean => {
        if (ctx === 'chip') {
          return false;
        }
        this.select(this.sel + d);
        return true;
      };
    on('prev', step(-1));
    on('next', step(1));
    on('page.up', step(-8));
    on('page.down', step(8));
    on('home', (ctx) => {
      if (ctx === 'chip') {
        return false;
      }
      if (ctx === 'seek') {
        this.player.seek('start');
      } else {
        this.select(0);
      }
      return true;
    });
    on('end', (ctx) => {
      if (ctx === 'chip') {
        return false;
      }
      if (ctx === 'seek') {
        this.player.seek('end');
      } else {
        this.select((this.pager?.total ?? 1) - 1);
      }
      return true;
    });
    on('delete', (ctx) => {
      if (ctx !== 'list') {
        return false;
      }
      this.remove('one');
      return true;
    });
    addEscapeStep(ESC_ORDER.playback, () => tab === 'solver' && this.player.pause());
  }
}
