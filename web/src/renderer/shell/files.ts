// SPDX-License-Identifier: GPL-3.0-or-later
//
// The File menu's work (stage 6), from the original's mainwindow_file.cpp:
// New (the grid chosen once: cb_New's selector, its list and preview), Open, a recent file or a
// file dropped on the window (document.open by its path; a .slsolve file
// is imported), Save and Save As (document.save; the original's
// confirmDiscard before anything that replaces the puzzle: Save, Don't
// Save, Cancel, above the list of what changed, changes-list.ts; the same
// list in a dialog of its own from the top bar's unsaved mark), the
// window's close with the same question, and the
// paused solver state (solve.importPaused, solve.exportPaused). A save
// while solves run never pauses one (SLIDE-RESUME-PAUSE-PLAN stage 4): the
// engine writes each running problem from its save copy, an assembly run
// first stopped at a brief save point and carried on (the Solver's
// Autosave.saveFile), and the flash and the status bar's tooltip say what
// the file holds of each solve (solver/save-text.ts), the tooltip until the
// next save and of a solve only while it goes on (`dropEnded`). Each write
// of the file is backed up around it (Store.save, state/save-backup.ts:
// FILE-REPAIRS-AND-BACKUPS-PLAN's save backups); one not kept fails nothing,
// and the flash says so, at each save where it fails. The first save over a
// BurrTools or newer file is made only once the file as it is was backed up
// first (`keepOriginal`), else after "Save without a backup?" (Save Anyway,
// Cancel the default) says why. A save backup opened as a file opens as an
// untitled copy (never as its own file). A file opened by its
// path whose repairs are all cleanups (the engine's `saveOnOpen`) is saved
// at once, its original backed up first (`fixOnOpen`; not where another
// window owns it); a failed one keeps the repairs unsaved (the mark, the
// close question: Store.unsavedRepairs) and says why. A file a newer
// ShapeLogic wrote is told as it opens (a message box: what this version
// does not know may be dropped); its first save asks (Save Anyway, Save
// As…, Cancel), and a BurrTools file's first save says that it is written in
// ShapeLogic's format (Save, Save As…, Cancel): as the engine says (the
// snapshot's `firstSave`, kept by Convert grid and by a rescue copy), asked
// once per document, before any write or wait (`askFirstSave`), never by
// Save As.
// Closing the window, quitting, and New, Open, Open Recent, a dropped file
// or Import (`confirmDiscard`) with solves running ask first, before the
// unsaved-changes question (SLIDE-RESUME-PAUSE-PLAN stage 5,
// solver/move-end-question.ts `askClose`): Close Now or at the End of the
// Move where a sliding move would lose more than a minute, else a short
// form saying what closing does to each solve, Cancel its default. Close
// Now and the short form's Close pause the runs before the window closes
// (`pauseBeforeClosing`), a Save answered after that question before the
// file is written (`saveBeforeClosing`), so the file holds each solve
// where it stopped and not a copy behind the run (Audit S, finding 5); a
// sliding search's pause keeps the work of the move it cut short, and
// while that is written the Saving dialog shows (SLIDE-PAUSE-KEEP-WORK-PLAN
// D.7, solver/saving-dialog.ts: Continue to Wait, Drop This Move and Quit
// Now), the window telling the main process it waits (`closeWaits`: a
// quit goes on to the next window). An OS shutdown asks nothing
// (`closeForShutdown`): the runs pause at once, as Close Now pauses them,
// and the window closes once they have ended. The engine's replacing of
// the document (New, Open) pauses the runs left. At the End of the Move
// sends each sliding solve that can wait the wish to pause where its move
// ends as soon as it is answered (the
// Solver's CloseWait, `ask`), before the unsaved-changes question, so that
// the move named cannot end while that is answered (Audit B's finding 4);
// Cancel there, or of Save As's path, takes the wishes back. Then
// (`waitForMoveEnds`) the rest are paused at once and the banner shows over
// the stage (close-banner.ts), one counted line per solve, Close Now and
// Don't Close; the window tells the main process it waits (`closeWaits`),
// so its close stays taken. When every waited run has ended, the kept
// answer to the unsaved-changes question is carried out (Save writes the
// file then). Close Now and the short form's Close keep the order of
// before: their pauses come after the unsaved-changes question, which a
// Cancel would otherwise come too late for. A close's Save that fails (or
// leaves something unsaved) keeps the window open and gives the close up
// (`giveUp`): the solves it paused go on, and the error says so, and which
// move a pause cut (Audit B's finding 1). A second close
// while it waits asks the pending question (`closeWhileWaiting`); one
// while New or Open waits takes the wait over as the window's close. Only
// an analysis or a try of the tray's placements or tilts keeps a save
// out. A file opened or saved goes first in Open Recent. A
// file dropped that has no path (from another application) is opened by
// its bytes, without a file.
// Several windows (decision 0036): a file opened is claimed (the main
// process's path-owners.ts); one another window owns is held read-only
// here, so Save is Save As, under another name; Shift+Ctrl+N asks the main
// process for a new window.

import './files.css';
import { baseName, puzzleStem } from './paths.ts';
import type { SlApp } from '../../engine/app-bridge.ts';
import { newOrder } from './files-order.ts';
import { copyName, restoredText } from './save-files-text.ts';
import { newGridBody, newGridInfoHtml } from './new-grids.ts';
import type { NewKind } from './new-grids.ts';
import { NEW_TRAY, trayPicture } from '../state/tilted.ts';
import { sizeText } from '../state/stacking.ts';
import { EngineError } from '../../engine/errors.ts';
import type { Store } from '../state/store.ts';
import type { Repair, SavedSolve } from '../../engine/api.generated.ts';
import type { FileSaved } from '../solver/autosave.ts';
import type { SaveWhy } from '../state/save-backup.ts';
import { saveWhyOf } from '../state/save-backup.ts';
import { SAVED_FLASH_MS } from '../solver/autosave.ts';
import { problemSubject, savedLines } from '../solver/save-text.ts';
import type { CloseWait } from '../solver/close-wait.ts';
import {
  askClose,
  askClosePending,
  MOVE_END_CLOSE_WAIT_DIALOG,
} from '../solver/move-end-question.ts';
import {
  closeGivenUpText,
  closeTakenBackFlash,
  closeWaitButtons,
  closeWaitLine,
  closeWaitsFlash,
  windowInsteadFlash,
} from '../solver/move-end-text.ts';
import type { CloseVerb, CutMove, MoveEndSolve } from '../solver/move-end-text.ts';
import { CloseBanner } from './close-banner.ts';
import type { SaveTextContext } from '../solver/save-text.ts';
import { familyOf } from '../solver/settings.ts';
import { showChanges } from './changes-list.ts';
import {
  BURRTOOLS_SAVE_TEXT,
  fixedText,
  newerSaveText,
  newerText,
  noBackupSaveText,
  notFixedText,
} from './open-text.ts';
import { dropTip, LIST_WAIT_MS } from './changes-text.ts';
import {
  askChoice,
  closeDialog,
  dialogOpen,
  onDialogsClosed,
  openDialog,
  tell,
  topDialog,
} from './dialog.ts';
import type { DialogButton } from './dialog.ts';
import { byId, esc } from './dom.ts';
import { onKey } from './keyboard.ts';
import { errorText, flash, reportError, tellError } from './status.ts';
import { setTitle } from './tooltip.ts';
import { listKeys } from './widgets.ts';

/** What the files need of the Solver and the shell. */
export interface FilesSolver {
  /** The problem the Solver shows, or null. */
  readonly current: string | null;
  /** Shows a problem in the Solver. */
  showProblem(problem: string): void;
  /** Shows the Solver tab, at the problem it shows. */
  showSolver(): void;
  /** Whether a solve's run is under way in the document (not only an analysis). */
  runsUnderWay(): boolean;
  /**
   * Saves the puzzle to its file, or to `path`, pausing no run (an
   * assembly run stopped at a brief save point first, and carried on),
   * backed up (`why`: by default Save, or Save As with a path):
   * what was written, or null when another document took its place;
   * a refusal or a failure is thrown.
   */
  saveFile(path?: string, why?: SaveWhy): Promise<FileSaved | null>;
  /**
   * Whether a problem's solve goes on: its run under way, or stopped at a
   * save point a save asked for and carried on there (Autosave.goesOn).
   */
  goesOn(problem: string): boolean;
  /** The saved search of the stacking problem the Solver shows (null: none). */
  readonly savedSearch: { levelBytes: number } | null;
  /** The solves under way, as the close question reads them (move-end-text.ts). */
  runningSolves(): MoveEndSolve[];
  /** The work over which a sliding move is worth waiting for (the page's `pauseAskAfter`). */
  readonly askAfterMs: number;
  /**
   * Pauses every solve under way at once and waits for each run's end (a
   * close's Save writes them paused), keeping what it paused for
   * `closeGivenUp`; a refusal is thrown. With `saving` the Saving dialog
   * shows while the pauses write the work of their moves, and the end
   * says how the wait ended (Workspace.pauseAll).
   */
  pauseAll(saving?: {
    verb: CloseVerb;
    leaves: boolean;
    shown?: () => void;
  }): Promise<'ended' | 'dropped' | 'hung' | 'gone'>;
  /**
   * The wait of a close answered Close at End of Move (solver/close-wait.ts),
   * nothing asked yet: `asked` the solves the question was asked about.
   */
  closeWait(asked: readonly MoveEndSolve[]): CloseWait;
  /**
   * A close given up after its pauses (its Save failed): what `pauseAll`
   * and the close's wait (`wait`) paused carried on again, but a pause the
   * user had asked for; how many solves go on and the moves cut.
   */
  closeGivenUp(wait: CloseWait | null): { goOn: number; cut: CutMove[] };
  /** Shows the Shapes workspace (a new puzzle starts there). */
  showEntities(): void;
}

const isPaused = (path: string): boolean => /\.slsolve$/i.test(path);

/**
 * The close question's answer: the verb, the solves asked about, and after
 * Close at End of Move its wait, the pauses at the ends of the moves asked
 * already (null: Close Now, the short form's Close, or nothing asked).
 */
interface SolvesEnding {
  verb: CloseVerb;
  solves: MoveEndSolve[];
  wait: CloseWait | null;
}

/** How a save ended: written, or not, with why in words (null: nothing to say, another document having taken this one's place). */
type SaveEnd = { saved: true } | { saved: false; failure: string | null };

/** The flash of a window that holds its file read-only (another window owns it). */
const READ_ONLY_FLASH = 'Open in another window: read-only here; Save As keeps your changes';

/** Why a save is refused while an analysis or a try of the tray runs (a solve's run never keeps one out). */
const SAVE_WHILE_SOLVING =
  'Solutions are being taken apart or the tray tried: let it finish or stop it, then save';

/** A close waiting for the end of the move (`waitForMoveEnds`). */
interface Waiting {
  /** Its verb: a puzzle's close for New or Open (`replace`) becomes the window's when the window is closed meanwhile. */
  verb: CloseVerb;
  wait: CloseWait;
  banner: CloseBanner | null;
  /** The question asked again (a close of the window meanwhile) is open. */
  asking: boolean;
}

/** Where a close's Save writes: the puzzle's own file (undefined), or the Save As path chosen. */
type SaveTarget = string | undefined;

/** A folder's last name ("slide-<key>"): a search's folder by the problem's contents, wherever its folder is. */
const folderName = (path: string): string =>
  path
    .split(/[\\/]/)
    .filter((x) => x !== '')
    .pop() ?? '';

export class Files {
  private readonly store: Store;
  private readonly app: SlApp;
  private readonly solver: FilesSolver;
  /** What clears the rescue copy as the window closes (Rescue.discard: it keeps one that must stay). */
  private readonly discardRescue: () => Promise<void>;
  /** The window's close is under way (its question, its save). */
  private closing = false;
  /** A close came while a save of the one under way ran (not taken: see close()). */
  private closeWaiting = false;
  /** A close waiting for the end of the move (its banner shown), or null. */
  private waiting: Waiting | null = null;
  /**
   * The window was closed (or the app quit) while the puzzle's close for
   * New, Open or Import waited: the window closes in its place once the
   * wait is over, and what was asked of the puzzle is dropped.
   */
  private takeover = false;
  /** The document's file is open in another window, which owns it: Save is Save As. */
  private readOnly = false;
  /**
   * The cleanup save on open under way (`fixOnOpen`), or null: another
   * document waits for it before it is opened (`confirmDiscard`, `load`),
   * so the save never writes the document that replaces this one.
   */
  private fixing: Promise<void> | null = null;
  /**
   * The document (its generation) whose first save over a BurrTools or
   * newer file was answered Save Anyway to "Save without a backup?"
   * (`keepOriginal`: the file as it is could not be backed up first): its
   * write is made without that copy (SaveWhy's `withoutBackup`); null: none.
   */
  private withoutBackup: number | null = null;
  /**
   * The document (its generation) whose first save was answered (Save
   * Anyway, Save): asked once, even when that save then fails; a save that
   * writes clears the engine's question itself (`askFirstSave`); null:
   * none yet.
   */
  private firstSaveDone: number | null = null;
  /**
   * The last save made, while solves ran (`behind`: the file is behind
   * them at once, so the document stays unsaved), by document; with what
   * it wrote of the solves that go on still and its words' context, for
   * the status bar's tooltip (`dropEnded`).
   */
  private lastSave: {
    generation: number;
    behind: boolean;
    solving: SavedSolve[];
    context: SaveTextContext;
  } | null = null;

  constructor(store: Store, app: SlApp, solver: FilesSolver, discardRescue: () => Promise<void>) {
    this.store = store;
    this.app = app;
    this.solver = solver;
    this.discardRescue = discardRescue;
    app.onReadOnly((readOnly) => {
      const was = this.readOnly;
      this.readOnly = readOnly;
      if (readOnly && !was) {
        flash(READ_ONLY_FLASH, 6000);
      }
    });
    onKey('file.new', () => {
      void this.newPuzzle();
      return true;
    });
    onKey('file.newWindow', () => {
      app.newWindow();
      return true;
    });
    onKey('file.open', () => {
      void this.open();
      return true;
    });
    onKey('file.save', () => {
      void this.save();
      return true;
    });
    onKey('file.saveAs', () => {
      void this.saveAs();
      return true;
    });
    onKey('file.close', () => {
      void this.close();
      return true;
    });
    this.installDrop();
    // the status bar's word of a save is of its document's file, and of
    // the solves that go on (a run's end is a revision: a 'document' change
    // follows it)
    store.subscribe((c) => {
      if (c.kind !== 'document' || this.lastSave === null) {
        return;
      }
      if (this.lastSave.generation !== store.generation) {
        this.lastSave = null;
        this.sayBehind([]);
      } else {
        this.dropEnded(this.lastSave);
      }
    });
  }

  /** The name a document goes by: its file's, else the one shown. */
  get name(): string {
    return this.store.documentName;
  }

  // read through a call: the checker keeps a narrowing of the snapshot across awaits
  private clean(): boolean {
    return this.store.snapshot !== null && !this.store.unsaved;
  }

  /**
   * After a save that succeeded: whether nothing is left to save before
   * the puzzle goes. A solve that runs on is behind the file at once and
   * keeps the document unsaved (the engine's `dirty`), but the save wrote
   * what it could of it, and saving again would write no more: it is no
   * change to save again (the close question, SLIDE-RESUME-PAUSE-PLAN stage
   * 5, says what closing does to it). The Play tab's games still count.
   */
  private savedForGood(): boolean {
    if (this.clean()) {
      return true;
    }
    const s = this.lastSave;
    return (
      s !== null && s.behind && s.generation === this.store.generation && !this.store.playUnsaved
    );
  }

  private ready(): boolean {
    if (!this.store.running || this.store.snapshot === null) {
      flash('The engine is not running');
      return false;
    }
    return true;
  }

  /**
   * Before the puzzle is replaced: with solves running, the close question
   * first (`askSolves`; Close at End of Move asks the pauses at the ends of
   * the moves at once), then about unsaved changes (Save, Don't Save,
   * Cancel: the close given up, those pauses taken back), then, after Close
   * at End of Move, the wait for the moves' ends, and the answer acted on
   * after it; true when the puzzle may go. The runs left are paused before
   * it goes (`pauseBeforeClosing`, or the close's Save), the Saving dialog
   * showing while their pauses write the work of their moves
   * (SLIDE-PAUSE-KEEP-WORK-PLAN D.8). A window closed during
   * the wait closes in the puzzle's place (`takeover`): false then, whatever
   * was asked is dropped.
   */
  async confirmDiscard(action: string, opts: { saveAs?: boolean } = {}): Promise<boolean> {
    // a cleanup save on open ends first (it writes the engine's document of the moment)
    await this.fixing;
    const w = this.waiting;
    if (w !== null) {
      // a close already waits for the end of the move: answered first
      flash(closeWaitsFlash(w.verb), 5000);
      return false;
    }
    const ending = await this.askSolves('replace');
    if (ending === null) {
      return false;
    }
    let k: string | null = 'none';
    // the Play tab's last moves reach the engine first: its answer says
    // whether they are saved; one not answered in time may be unsaved
    if (!(await this.flushPlay()) || this.store.unsaved) {
      k = await this.askSave('discard', action, opts.saveAs === true);
      if (k !== 'save' && k !== 'saveAs' && k !== 'drop') {
        void ending.wait?.giveUp();
        return false;
      }
    }
    const target =
      k === 'saveAs'
        ? await this.saveAsTarget()
        : k === 'save'
          ? await this.closeSaveTarget()
          : undefined;
    if (k === 'saveAs') {
      k = 'save';
    }
    if (target === null) {
      void ending.wait?.giveUp();
      return false;
    }
    const go = await this.solvesEnd(ending);
    if (this.takeover) {
      // the window's close took the puzzle's place while it waited
      this.takeover = false;
      try {
        // (the window's words, if its Save fails)
        await this.closeAfter(go, k === 'save', target, { ...ending, verb: 'close' });
      } finally {
        this.closeEnded();
      }
      return false;
    }
    if (!go) {
      return false;
    }
    if (k === 'save') {
      return this.saveBeforeClosing(target, ending);
    }
    // the runs left paused here, the Saving dialog showing while their
    // pauses write the work of their moves, not by the engine's replacing
    // of the document, which would hold its main thread with nothing told
    await this.pauseBeforeClosing('replace');
    return true;
  }

  /**
   * The close question (Close Now or at the End of the Move, or the short
   * form), asked when solves run, whatever would be lost (decided 15): the
   * answer with the solves it was asked about (Close Now also with none
   * running, when nothing is asked), or null on Cancel. Not asked with the
   * engine not running: it has no runs left. Close at End of Move asks each
   * run worth waiting for to pause at the end of its move at once, before
   * any other question (Audit B's finding 4: the move named could end while
   * the unsaved-changes question was answered, and the close wait a whole
   * move more); the other runs are paused once that question is answered
   * (`waitForMoveEnds`), so that its Cancel costs nothing.
   */
  private async askSolves(verb: CloseVerb): Promise<SolvesEnding | null> {
    const solves = this.store.running ? this.solver.runningSolves() : [];
    const a = await askClose(verb, solves, this.solver.askAfterMs);
    if (a === 'cancel') {
      return null;
    }
    if (a !== 'atEnd') {
      return { verb, solves, wait: null };
    }
    const wait = this.solver.closeWait(solves);
    await wait.ask();
    return { verb, solves, wait };
  }

  /**
   * After the close question and the unsaved-changes question: Close Now
   * goes on at once (the runs are paused by the engine's end, or first by a
   * Save); Close at End of Move waits for the end of each long move first
   * (`waitForMoveEnds`). False when the close was taken back meanwhile.
   */
  private solvesEnd(ending: SolvesEnding): Promise<boolean> {
    return ending.wait === null ? Promise.resolve(true) : this.waitForMoveEnds(ending, ending.wait);
  }

  /**
   * Close at End of Move (Quit at End of Move; before New or Open, the
   * puzzle's), its pauses at the ends of the moves asked already
   * (`askSolves`) and the unsaved-changes question answered: every other
   * run paused at once (close-wait.ts); the banner says so over the stage,
   * counted on each second, with Close Now and Don't Close, until every run
   * waited for has ended. A window's close tells the main process that it
   * waits on its own (`closeWaits`: no native question comes, and a quit
   * goes on to the next window), and a close of the window meanwhile asks
   * again (`closeWhileWaiting`). True once the runs have ended (or on Close
   * Now), so the close goes on with the unsaved-changes answer kept from
   * before the wait; false when it is taken back (Don't Close, the Pause
   * button's Keep Searching), or the document went meanwhile (the engine
   * died).
   */
  private async waitForMoveEnds(ending: SolvesEnding, wait: CloseWait): Promise<boolean> {
    const gen = this.store.generation;
    const waited = await wait.pauseOthers();
    if (waited.length === 0) {
      // nothing could wait after all: each run paused at once, as Close Now
      return gen === this.store.generation;
    }
    const w: Waiting = { verb: ending.verb, wait, banner: null, asking: false };
    this.waiting = w;
    if (ending.verb !== 'replace') {
      this.app.closeWaits();
    }
    // (a box: the checker would keep a plain flag false across the await)
    const pauseTakenBack = { seen: false };
    w.banner = new CloseBanner({
      lines: () => {
        const runs = wait.waiting();
        return runs.map((r) =>
          closeWaitLine(w.verb, r.solve, r.ageMs, {
            ...(runs.length > 1 ? { of: r.solve.name } : {}),
            stopping: r.stopping,
          }),
        );
      },
      buttons: () => closeWaitButtons(w.verb),
      pressed: (key) => {
        void (key === 'now' ? wait.now() : wait.takeBack());
      },
      tick: () => {
        if (wait.check()) {
          pauseTakenBack.seen = true;
        }
      },
    });
    try {
      const end = await wait.done;
      if (end === 'takeBack' && pauseTakenBack.seen) {
        flash(closeTakenBackFlash(w.verb), 6000);
      }
      return end !== 'takeBack' && gen === this.store.generation;
    } finally {
      w.banner.remove();
      this.waiting = null;
      closeDialog(MOVE_END_CLOSE_WAIT_DIALOG);
    }
  }

  /**
   * A close of the window (its button, Ctrl+W, a quit's) while a close waits
   * for the end of the move. The puzzle's close for New or Open: the window
   * closes in its place when the wait is over, its banner saying so, and
   * the main process is told it waits (a quit goes on). A window's close:
   * the question asked again (Keep Waiting, the default; Close Now; Don't
   * Close), in a quit's words when a quit asks.
   */
  private async closeWhileWaiting(quit: boolean): Promise<void> {
    const w = this.waiting;
    if (w === null) {
      return;
    }
    if (w.verb === 'replace') {
      w.verb = quit ? 'quit' : 'close';
      this.takeover = true;
      this.closing = true;
      this.app.closeWaits();
      w.banner?.render();
      flash(windowInsteadFlash(w.verb), 6000);
      return;
    }
    if (quit && w.verb === 'close') {
      w.verb = 'quit';
      w.banner?.render();
    }
    const s = w.wait.biggest();
    if (w.asking || s === null) {
      return;
    }
    w.asking = true;
    let a: string;
    try {
      a = await askClosePending(w.verb, s.solve);
    } finally {
      w.asking = false;
    }
    if (this.waiting !== w) {
      return;
    }
    if (a === 'now') {
      await w.wait.now();
    } else if (a === 'takeBack') {
      await w.wait.takeBack();
    }
  }

  /**
   * Where a close's Save will write, asked before any wait so that a long
   * wait is not followed by a dialog nobody is there to answer: the
   * puzzle's file (undefined), or Save As's path where Save is Save As (no
   * file yet, or read-only here); null when it is canceled, which ends the
   * close with the solves left running.
   */
  private async closeSaveTarget(): Promise<SaveTarget | null> {
    const snap = this.store.snapshot;
    if (!this.ready() || snap === null) {
      return null;
    }
    if (snap.path !== null && !this.readOnly) {
      const a = await this.askFirstSave();
      if (a === null) {
        return null;
      }
      if (a === 'save') {
        return (await this.keepOriginal(undefined)) ? undefined : null;
      }
    }
    return this.saveAsTarget();
  }

  /** Save As's path for a save before something, chosen; null when it is canceled. */
  private async saveAsTarget(): Promise<SaveTarget | null> {
    const path = await this.chooseSavePath();
    return path !== null && (await this.keepOriginal(path)) ? path : null;
  }

  /**
   * Before the first save of a document over its own file, what the engine
   * says it asks (the snapshot's `firstSave`: set as the file opened, kept
   * by Convert grid and by a rescue copy, cleared by a save that wrote): a
   * file a newer ShapeLogic wrote asks (Save Anyway, Save As…, Cancel), and
   * a BurrTools file says that it is written in ShapeLogic's format (Save,
   * Save As…, Cancel). Asked once per document: Save Anyway or Save ends it
   * (`firstSaveDone`), as the save that writes does in the engine. 'save'
   * to write the file, 'saveAs' for Save As, null on Cancel.
   */
  private async askFirstSave(): Promise<'save' | 'saveAs' | null> {
    const snap = this.store.snapshot;
    const generation = this.store.generation;
    const question = snap?.firstSave ?? null;
    if (snap === null || question === null || this.firstSaveDone === generation) {
      return 'save';
    }
    const saveAs: DialogButton = {
      key: 'saveAs',
      label: 'Save As…',
      tip: 'Save the puzzle as another file; this one is left as it is',
    };
    let k: string | null;
    if (question === 'newer') {
      const thisVersion = this.store.info?.version ?? this.app.version;
      // (a rescue copy or a conversion of the file: its own report is not the file's)
      const own = snap.origin === 'newer';
      k = await askChoice(
        'newerSave',
        'Saving a file from a newer version',
        newerSaveText(
          this.name,
          own ? snap.fileVersion : null,
          thisVersion,
          own ? snap.repairs : [],
        ),
        [
          { key: 'cancel', label: 'Cancel' },
          { key: 'save', label: 'Save Anyway', kind: 'danger', tip: 'Save over the file' },
          { ...saveAs, kind: 'pri', default: true },
        ],
      );
    } else {
      k = await askChoice('burrSave', 'Saving a BurrTools file', BURRTOOLS_SAVE_TEXT, [
        { key: 'cancel', label: 'Cancel' },
        saveAs,
        {
          key: 'save',
          label: 'Save',
          kind: 'pri',
          default: true,
          tip: 'Save over the file in ShapeLogic’s format',
        },
      ]);
    }
    if (generation !== this.store.generation) {
      // another document took its place while it was asked
      return null;
    }
    if (k === 'save') {
      this.firstSaveDone = generation;
      return 'save';
    }
    return k === 'saveAs' ? 'saveAs' : null;
  }

  /**
   * Before the first save over a BurrTools or newer file (the snapshot's
   * `firstSave`, a save that writes the document's own file: `target`
   * undefined or its path), the file as it is kept first as a `before`
   * backup, as the cleanup save on open's is (Store.save refuses the write
   * without it); when it cannot be kept, "Save without a backup?" asks,
   * saying why (Save Anyway, Cancel the default), before any write or wait.
   * True to save (kept, nothing to keep, or Save Anyway: `withoutBackup`),
   * false on Cancel or when another document took this one's place.
   */
  private async keepOriginal(target: string | undefined): Promise<boolean> {
    const snap = this.store.snapshot;
    const generation = this.store.generation;
    const file = snap?.path ?? null;
    if (
      snap?.firstSave == null ||
      file === null ||
      this.readOnly ||
      (target !== undefined && target !== file)
    ) {
      return true;
    }
    let failure: string;
    try {
      const kept = await this.app.keepBeforeSave(file);
      if (kept?.ok === true) {
        this.withoutBackup = null;
        return generation === this.store.generation;
      }
      failure = kept === null ? 'no backups are kept here' : kept.error;
    } catch (e) {
      failure = e instanceof Error ? e.message : String(e);
    }
    const k = await askChoice(
      'noBackup',
      'Save without a backup?',
      noBackupSaveText(this.name, failure),
      [
        { key: 'cancel', label: 'Cancel', default: true },
        {
          key: 'save',
          label: 'Save Anyway',
          kind: 'danger',
          tip: 'Save over the file with no copy of it as it is now',
        },
      ],
    );
    if (k !== 'save' || generation !== this.store.generation) {
      return false;
    }
    this.withoutBackup = generation;
    return true;
  }

  /**
   * A close's Save (the window's, a quit's, before New or Open), to `target`
   * (closeSaveTarget's): with solves running they are paused first, then
   * the file saved, so it holds each solve where it stopped (Audit S,
   * finding 5: a save behind an assembly run with no brief save point held
   * it only as at its last save point, or not at all, and the engine's end
   * then dropped the run's position). After Close at End of Move the runs
   * waited for have paused already, a move further. True when nothing is
   * left to save; else the close is given up (`giveUp`), and false.
   */
  private async saveBeforeClosing(target: SaveTarget, ending: SolvesEnding): Promise<boolean> {
    if (!this.ready()) {
      return false;
    }
    if (this.solver.runsUnderWay()) {
      let end: 'ended' | 'dropped' | 'hung' | 'gone';
      try {
        end = await this.solver.pauseAll({
          verb: ending.verb,
          leaves: false,
          ...this.savingShown(ending.verb),
        });
      } catch (e) {
        this.giveUp(ending, errorText(e, 'Pause'));
        return false;
      }
      if (end === 'hung') {
        this.giveUp(ending, 'The solves did not stop: nothing was heard of them for 15 seconds');
        return false;
      }
      if (end === 'gone') {
        this.giveUp(ending, null);
        return false;
      }
    }
    const end = await this.write(target);
    if (end.saved && this.savedForGood()) {
      return true;
    }
    if (end.saved) {
      // written, but something came after it (the Play tab's last moves)
      this.giveUp(
        ending,
        this.store.playUnsaved
          ? 'Saved, but the Play tab’s last moves came after the save.'
          : 'Saved, but the puzzle changed after the save.',
      );
    } else {
      this.giveUp(ending, end.failure);
    }
    return false;
  }

  /**
   * A close given up after its pauses (its Save failed or left something
   * unsaved; Audit B's finding 1: the solves stayed paused, a waiting switch
   * dropped, and nothing said so): the solves the close paused go on (the
   * Solver's closeGivenUp: not one the user had paused), and `why` is said
   * with what became of them and of a move a pause cut, which stays cut
   * (null: nothing to say, the document gone).
   */
  private giveUp(ending: SolvesEnding, why: string | null): void {
    const { goOn, cut } = this.solver.closeGivenUp(ending.wait);
    if (why !== null) {
      const head = /[.!?]$/.test(why) ? why : `${why}.`;
      tellError(`${head} ${closeGivenUpText(ending.verb, goOn, cut)}`, 10_000);
    }
  }

  /**
   * The window's close once its questions are answered and any wait is
   * over (`go`; false: taken back): the Save answered made, the rescue copy
   * cleared, the window closed; or the close ended (closeCanceled), the
   * window kept (a failed save says why, and the solves go on).
   */
  private async closeAfter(
    go: boolean,
    save: boolean,
    target: SaveTarget,
    ending: SolvesEnding,
  ): Promise<void> {
    if (!go || (save && !(await this.saveBeforeClosing(target, ending)))) {
      this.app.closeCanceled();
      return;
    }
    if (!save) {
      await this.pauseBeforeClosing(ending.verb);
    }
    await this.discardRescue();
    this.app.closeWindow();
  }

  /**
   * Close Now (the short form's Close, Quit Now; SLIDE-PAUSE-KEEP-WORK-PLAN
   * D.7): every run under way paused before the window goes, so that a
   * sliding search's pause writes the work of the move it cut short while
   * the window waits, the Saving dialog showing where that takes more than
   * about 2 s (Drop This Move and Quit Now lets the window go at once). The
   * window goes whatever happens: a refused pause, a run that hangs, an
   * engine gone (its end pauses the runs, as it always did). Before New or
   * Open (`replace`, D.8) the same, the puzzle closing once the runs ended.
   */
  private async pauseBeforeClosing(verb: CloseVerb): Promise<void> {
    if (!this.store.running || !this.solver.runsUnderWay()) {
      return;
    }
    try {
      // (the puzzle's close for New or Open waits for the runs' end: the
      // engine would wait for it as the document is replaced)
      await this.solver.pauseAll({ verb, leaves: verb !== 'replace', ...this.savingShown(verb) });
    } catch (e) {
      console.error('files: a pause before the window closes was refused', e);
    }
  }

  /**
   * What the Saving dialog does as it shows: a window's close tells the
   * main process it waits (a quit goes on to the next window meanwhile,
   * and no native question comes); a puzzle's close for New or Open
   * nothing.
   */
  private savingShown(verb: CloseVerb): { shown?: () => void } {
    return verb === 'replace'
      ? {}
      : {
          shown: () => {
            this.app.closeWaits();
          },
        };
  }

  /**
   * An OS shutdown or logout (the main process's `shutdown`): nothing is
   * asked. A close waiting for the end of the move pauses its runs now
   * (Close Now: the work of their moves kept); every run is paused, the
   * Saving dialog showing while they write; then the window closes, the
   * rescue copy kept as the main process's shutdown always kept it (any
   * question that was open goes with the window).
   */
  private async closeForShutdown(): Promise<void> {
    this.app.closeTaken();
    const w = this.waiting;
    if (w !== null) {
      await w.wait.now();
    }
    if (this.store.running && this.solver.runsUnderWay()) {
      try {
        await this.solver.pauseAll({ verb: 'quit', leaves: true });
      } catch (e) {
        console.error('files: a pause at the shutdown was refused', e);
      }
    }
    this.app.closeWindow();
  }

  /**
   * The Play tab's games still waiting, sent (the engine not running:
   * nothing to send them to); false when the engine did not answer them
   * within the list's own wait (LIST_WAIT_MS): a stalled engine never holds
   * the question up, which then asks, as the games may be unsaved, and its
   * list says it could not be had.
   */
  private flushPlay(): Promise<boolean> {
    return this.store.flushPlay(LIST_WAIT_MS);
  }

  /**
   * The question about unsaved changes before something: Save, Don't Save
   * or Cancel (null). With `saveAs` (what comes next replaces the document
   * with another state of its own file: Restore), Save As… in Save's place,
   * so the changes are kept as a new file and the file is not written.
   * Under its text the list of what changed (changes-list.ts), which never
   * holds it up; the engine not running: the text alone.
   */
  private askSave(id: string, before: string, saveAs = false): Promise<string | null> {
    const text = saveAs
      ? `The puzzle “${this.name}” has unsaved changes.\nSave current changes as a new file before you ${before}?`
      : `The puzzle “${this.name}” has unsaved changes.\nSave before you ${before}?`;
    const buttons: DialogButton[] = [
      { key: 'cancel', label: 'Cancel' },
      { key: 'drop', label: 'Don’t Save', kind: 'danger', tip: dropTip(null) },
      saveAs
        ? {
            key: 'saveAs',
            label: 'Save As…',
            kind: 'pri',
            default: true,
            tip: 'Save the changes as another file first; this file is left as it is',
          }
        : { key: 'save', label: 'Save', kind: 'pri', default: true, tip: 'Save the puzzle first' },
    ];
    if (!this.store.running) {
      return askChoice(id, 'Unsaved changes', text, buttons);
    }
    const answer = openDialog({
      id,
      title: 'Unsaved changes',
      wide: true,
      body:
        `<p id="${id}Text">${esc(text).replace(/\n/g, '<br>')}</p>` +
        `<div class="chg" id="${id}List" role="region" aria-label="What changed" tabindex="0"></div>`,
      buttons,
    });
    // openDialog adds its element before it returns, on top
    const dlg = topDialog();
    const list = dlg?.querySelector<HTMLElement>('.chg') ?? null;
    if (dlg === null || list === null) {
      return answer;
    }
    dlg.querySelector('[role="dialog"]')?.setAttribute('aria-describedby', `${id}Text ${id}List`);
    const drop = dlg.querySelector<HTMLElement>('[data-x="drop"]');
    const stop = showChanges(list, this.store, (c) => {
      if (drop !== null) {
        // (the pointer may hold it: the tip on screen follows)
        setTitle(drop, dropTip(c));
      }
    });
    return answer.finally(stop);
  }

  /**
   * The list of unsaved changes in a dialog of its own, from the top bar's
   * mark (topbar.ts): Close (focused, so Enter only closes it), or Save.
   * The Play tab's games are sent first; the list is the question's
   * (changes-list.ts), kept current while it is shown.
   */
  async listChanges(): Promise<void> {
    // the engine not running: said, as File's other items do
    if (!this.ready()) {
      return;
    }
    await this.flushPlay();
    const answer = openDialog({
      id: 'unsavedList',
      title: 'Unsaved changes',
      wide: true,
      body: '<div class="chg" id="unsavedListBox" role="region" aria-label="What changed" tabindex="0"></div>',
      buttons: [
        { key: '', label: 'Close', default: true },
        { key: 'save', label: 'Save', kind: 'pri', tip: 'Save the puzzle' },
      ],
    });
    // openDialog adds its element before it returns, on top
    const list = topDialog()?.querySelector<HTMLElement>('.chg') ?? null;
    const stop = list === null ? () => undefined : showChanges(list, this.store);
    if ((await answer.finally(stop)) === 'save') {
      await this.save();
      // the mark the dialog gave the focus back to went with the changes:
      // the focus goes to the name it followed, not to the page
      if (document.activeElement === null || document.activeElement === document.body) {
        byId('fname').focus({ preventScroll: true });
      }
    }
  }

  // New's Tilted Square: the tray a new puzzle starts with, drawn as its example
  private drawNewTray(): void {
    const pic = byId('ngtPic');
    this.store.engine.call('tray.preview', { tray: { ...NEW_TRAY } }).then(
      (t) => {
        if (document.body.contains(pic)) {
          pic.innerHTML = trayPicture(t, { px: 220, view: 'cells', id: 'ngtClip' });
        }
      },
      () => {
        // an example only: nothing drawn when the engine cannot answer
      },
    );
  }

  /** File ▸ New: the grid chosen once, then an empty puzzle on it. */
  async newPuzzle(): Promise<void> {
    if (!this.ready() || !(await this.confirmDiscard('create a new puzzle'))) {
      return;
    }
    let info = this.store.info;
    if (info === null) {
      // the engine's info is read beside the first document: not here yet
      try {
        info = await this.store.engine.call('engine.info');
      } catch (e) {
        reportError(e, 'New puzzle');
        return;
      }
    }
    // the grids this version solves, in the original's grid selector's
    // order (gridtypegui.cpp: Brick, Sliding, Stacking, then the others),
    // with Tilted Square (a brick puzzle with a tray) after Stacking
    const supported = info.grids.filter((g) => g.supported).map((g) => g.grid);
    const grids: NewKind[] = [
      ...supported,
      ...(supported.includes('bricks') ? (['tilted'] as const) : []),
    ].sort((a, b) => newOrder(a) - newOrder(b));
    const first = grids[0];
    if (first === undefined) {
      return;
    }
    let chosen: NewKind = first;
    const answer = openDialog({
      id: 'newPuzzle',
      title: 'New puzzle',
      wide: true,
      body: newGridBody(grids),
      buttons: [
        { key: '', label: 'Cancel' },
        {
          key: 'ok',
          label: 'OK',
          kind: 'pri',
          default: true,
          tip: 'Start a new puzzle on the grid chosen',
        },
      ],
    });
    // openDialog adds its element before it returns
    const dlg = byId('newPuzzle');
    const show = (g: NewKind): void => {
      chosen = g;
      for (const b of dlg.querySelectorAll<HTMLElement>('[data-grid]')) {
        b.setAttribute('aria-selected', String(b.dataset.grid === g));
      }
      byId('newInfo').innerHTML = newGridInfoHtml(g);
      if (g === 'tilted') {
        this.drawNewTray();
      }
    };
    dlg.addEventListener('click', (e) => {
      const b = (e.target as Element).closest<HTMLElement>('[data-grid]');
      if (b !== null) {
        show(b.dataset.grid as NewKind);
      }
    });
    dlg.addEventListener('keydown', (e) => {
      if (e.key !== 'ArrowDown' && e.key !== 'ArrowUp') {
        return;
      }
      const i = grids.indexOf(chosen);
      const next = listKeys(e.key, i, grids.length) ?? i;
      const g = grids[next];
      if (next !== i && g !== undefined && (e.target as Element).closest('[data-grid]') !== null) {
        e.preventDefault();
        show(g);
        dlg.querySelector<HTMLElement>(`[data-grid="${g}"]`)?.focus();
      }
    });
    show(chosen);
    const k = await answer;
    if (k !== 'ok') {
      return;
    }
    try {
      if (chosen === 'tilted') {
        // the default tray; Tilt & tolerance changes it
        await this.store.newDocument('bricks', { ...NEW_TRAY, placement: 'best' });
        this.solver.showEntities();
        flash('A new Tilted Square puzzle: select the board to set its tilt and tolerance');
        return;
      }
      await this.store.newDocument(chosen);
      this.solver.showEntities();
      flash('A new, empty puzzle');
    } catch (e) {
      reportError(e, 'New puzzle');
    }
  }

  /** File ▸ Open: a puzzle file chosen. */
  async open(): Promise<void> {
    if (!this.ready() || !(await this.confirmDiscard('open another puzzle'))) {
      return;
    }
    const path = await this.app.chooseOpen('puzzle');
    if (path !== null) {
      await this.load(path, false);
    }
  }

  /** A file to open: Open Recent, the system, a drop (asks about unsaved changes first). */
  async openPath(path: string, recent = true): Promise<void> {
    if (!this.ready()) {
      return;
    }
    const action = isPaused(path) ? 'import a paused solve' : 'open another puzzle';
    if (await this.confirmDiscard(action)) {
      await this.load(path, recent);
    }
  }

  private async load(path: string, recent: boolean): Promise<void> {
    try {
      if (isPaused(path)) {
        const problem = await this.store.importPaused(path);
        this.solver.showProblem(problem);
        flash(`Imported the paused solve of ${baseName(path)}: Continue carries it on`, 5000);
        return;
      }
      // (two files opened at once: the second waits for the first's cleanup save)
      await this.fixing;
      // a save backup is never a document's own file (main/save-backups.ts):
      // it opens as an untitled copy, as Manage Save Files' Open as Copy
      const backup = await this.app.saveBackupAt(path).catch(() => null);
      if (backup !== null) {
        await this.copyOpened(path, backup.name, backup.time);
        return;
      }
      await this.store.openPath(path);
      const opened = this.store.snapshot;
      const generation = this.store.generation;
      // held by this window now: owned, or read-only when another owns it
      // (a claim not answered is not taken as read-only: main refuses a save it may not make)
      const readOnly = this.app.claimPath(path).catch(() => false);
      this.app.addRecent(path);
      if (opened?.saveOnOpen !== true) {
        flash(`Opened ${baseName(path)}`);
        if (opened?.origin === 'newer') {
          // (a message box, not a flash: it matters until the first save)
          tell(
            newerText(
              opened.fileVersion,
              this.store.info?.version ?? this.app.version,
              opened.repairs,
            ),
          );
        }
        return;
      }
      // (set before any wait: an open asked from now on waits for it)
      const fixing = this.fixOnOpen(path, opened.repairs, generation, readOnly);
      this.fixing = fixing;
      try {
        await fixing;
      } finally {
        if (this.fixing === fixing) {
          this.fixing = null;
        }
      }
    } catch (e) {
      reportError(e, `Could not open ${baseName(path)}`);
      if (recent && e instanceof EngineError && e.errc === 'io_error') {
        this.app.removeRecent(path);
      }
    }
  }

  /**
   * The cleanup save on open (FILE-REPAIRS-AND-BACKUPS-PLAN stage F): a file
   * opened by its path whose repairs are all cleanups (the engine's
   * `saveOnOpen`: never a loss, a conversion, a BurrTools or newer file, a
   * rescue copy, an import or a document opened from bytes) is saved at once
   * through the usual save (`write`: `fixOnOpen`, the repairs its backup's
   * record, made only once the file as it was is backed up), and the flash
   * says what was fixed. Not where the window holds the file read-only
   * (`readOnly`, the claim's answer: another window owns it and saves it;
   * here Save is Save As). A save that fails (a read-only file or folder,
   * a locked file, no backup kept first) keeps the repairs in the document,
   * unsaved (Store.keepRepairsUnsaved: the mark, the close and quit
   * questions, until a save writes them), and says why in the status line.
   */
  private async fixOnOpen(
    path: string,
    repairs: readonly Repair[],
    generation: number,
    readOnly: Promise<boolean>,
  ): Promise<void> {
    if (await readOnly) {
      flash(READ_ONLY_FLASH, 6000);
      return;
    }
    if (generation !== this.store.generation) {
      // another document took its place meanwhile
      return;
    }
    const end = await this.write(undefined, { reason: 'fixOnOpen', repairs });
    if (end.saved || end.failure === null) {
      return;
    }
    this.store.keepRepairsUnsaved(generation, repairs);
    tellError(notFixedText(baseName(path), end.failure), 10_000);
  }

  /** File ▸ Save; true when the puzzle was saved. */
  async save(): Promise<boolean> {
    const snap = this.store.snapshot;
    if (!this.ready() || snap === null) {
      return false;
    }
    if (snap.path === null || this.readOnly) {
      // read-only: the file is another window's; saved under another name
      return this.saveAs();
    }
    const a = await this.askFirstSave();
    if (a === 'saveAs') {
      return this.saveAs();
    }
    return a === 'save' && (await this.keepOriginal(undefined)) && this.saveTo(undefined);
  }

  /** File ▸ Save As; true when the puzzle was saved. */
  async saveAs(): Promise<boolean> {
    if (!this.ready()) {
      return false;
    }
    const path = await this.chooseSavePath();
    // (the file's own path chosen: written over as Save would)
    return path !== null && (await this.keepOriginal(path)) && this.saveTo(path);
  }

  /** Save As's file, chosen; null when canceled. */
  private chooseSavePath(): Promise<string | null> {
    const base = puzzleStem(this.name);
    // a read-only copy proposes another name: the file is another window's
    const name = `${base}${this.readOnly ? ' copy' : ''}.xmpuzzle`;
    return this.app.chooseSave('puzzle', name);
  }

  // Save and Save As: with solves running too, none paused (an assembly
  // run stopped at a brief save point first, autosave.ts); a refusal or a
  // failure said
  private async saveTo(path: string | undefined): Promise<boolean> {
    const end = await this.write(path);
    if (!end.saved && end.failure !== null) {
      tellError(end.failure);
    }
    return end.saved;
  }

  /**
   * The save itself (saveTo's; a close's Save says a failure with what
   * became of the solves): the file written and its flash, or why not. A
   * save is refused only while solutions are taken apart or the tray's
   * placements or other tilts are tried; a solve's run never keeps a save
   * out. The file is backed up around the write (Store.save; `why`: by
   * default Save, or Save As with a path; the cleanup save on open passes
   * `fixOnOpen` and the open report's repairs; Save Anyway to "Save
   * without a backup?" adds `withoutBackup`); a backup not kept fails
   * nothing (but the first save over a BurrTools or newer file, which
   * Store.save refuses without its `before` copy unless `withoutBackup`),
   * and the flash says so at each save where it fails.
   */
  private async write(path: string | undefined, why?: SaveWhy): Promise<SaveEnd> {
    if (this.store.solving && !this.solver.runsUnderWay()) {
      return { saved: false, failure: SAVE_WHILE_SOLVING };
    }
    // (Save Anyway answered for this document: its first save goes without the original kept)
    const given: SaveWhy | undefined =
      this.withoutBackup === this.store.generation && why?.reason !== 'fixOnOpen'
        ? { ...(why ?? saveWhyOf(path)), withoutBackup: true }
        : why;
    let saved: FileSaved | null;
    try {
      saved = await this.solver.saveFile(path, given);
    } catch (e) {
      if (e instanceof EngineError && e.errc === 'invalid_state') {
        // an analysis or a try began between the check and the call
        return { saved: false, failure: SAVE_WHILE_SOLVING };
      }
      return { saved: false, failure: errorText(e, 'Save') };
    }
    if (saved === null) {
      // another document took this one's place while a save point was awaited
      return { saved: false, failure: null };
    }
    this.app.addRecent(saved.path);
    const context: SaveTextContext = {
      family: familyOf(this.store.snapshot?.grid),
      subjectOf: (id) => {
        const p = this.store.snapshot?.problems.find((x) => x.id === id);
        return p === undefined ? 'A problem' : problemSubject(p.name, p.label);
      },
      assembly: saved.assembly,
      why: saved.why,
      boundMs: saved.boundMs,
    };
    this.lastSave = {
      generation: this.store.generation,
      behind: saved.solving.length > 0,
      solving: saved.solving,
      context,
    };
    const lines = savedLines(saved.solving, context);
    const said =
      why?.reason === 'fixOnOpen'
        ? fixedText(baseName(saved.path), why.repairs ?? [])
        : lines.length === 0
          ? `Saved ${baseName(saved.path)}`
          : lines.join(' ');
    // a backup not kept: said at each save where it fails (the main process logs each)
    if (saved.backup === null) {
      flash(said, SAVED_FLASH_MS);
    } else {
      flash(`${said.replace(/\.?$/, '.')} ${saved.backup}`, 2 * SAVED_FLASH_MS);
    }
    this.sayBehind(lines);
    // (a run that ended while the save was made)
    this.dropEnded(this.lastSave);
    return { saved: true };
  }

  /**
   * What the last save said of a solve is true while the solve goes on: a
   * run that ended since (finished, failed, paused or aborted by the user;
   * not one stopped at a save point and carried on there) loses its line
   * in the status bar's tooltip, which says the rest, or nothing once none
   * goes on (Audit S, finding 4).
   */
  private dropEnded(s: { solving: SavedSolve[]; context: SaveTextContext }): void {
    const going = s.solving.filter((x) => this.solver.goesOn(x.problem));
    if (going.length === s.solving.length) {
      return;
    }
    s.solving = going;
    this.sayBehind(savedLines(going, s.context));
  }

  /**
   * What the last save wrote of the solves that ran, in the status bar's
   * tooltip (one line each) until the next save or another document; none
   * when it wrote no running solve.
   */
  private sayBehind(lines: readonly string[]): void {
    setTitle(byId('stText'), lines.join('\n'));
  }

  /**
   * The window is closing (its button, File ▸ Close, Ctrl+W, quitting:
   * `quit`, as the main process says): with solves running the close
   * question first (Quit Now, Quit at End of Move when quitting), then
   * about unsaved changes (a Save's path where it is Save As), then after
   * Close at End of Move the wait for the moves' ends, the answer acted on
   * after it; then closes it, or keeps it on Cancel or Don't Close. While a
   * close waits, another close asks again (`closeWhileWaiting`). An OS
   * shutdown (`shutdown`) asks nothing (`closeForShutdown`).
   */
  async close(quit = false, shutdown = false): Promise<void> {
    if (shutdown) {
      await this.closeForShutdown();
      return;
    }
    if (this.waiting !== null) {
      this.app.closeTaken();
      void this.closeWhileWaiting(quit);
      return;
    }
    if (this.closing) {
      // another close while one is under way: a question on screen takes it;
      // a save under way does not, so a save that never ends (an engine that
      // does not answer) leaves the main process to ask natively after a few
      // seconds: the window can always be closed
      if (dialogOpen()) {
        this.app.closeTaken();
      } else {
        this.closeWaiting = true;
      }
      return;
    }
    this.app.closeTaken();
    this.closing = true;
    try {
      const ending = await this.askSolves(quit ? 'quit' : 'close');
      if (ending === null) {
        this.app.closeCanceled();
        return;
      }
      // the engine's changes, or the Play tab's games (their last moves
      // sent first; not answered in time, they may be unsaved)
      const unsaved = !(await this.flushPlay()) || this.store.unsaved;
      if (unsaved && !this.store.running) {
        // the engine is not running (it died, or could not be kept running):
        // nothing can be saved now, and the rescue copy keeps the last changes
        const k = await askChoice(
          'closeAsk',
          'Unsaved changes',
          `The puzzle “${this.name}” has unsaved changes and cannot be saved now: the engine is not running.\nIts last changes are kept in the rescue copy, offered when the app starts again. Close the window?`,
          [
            { key: 'cancel', label: 'Cancel', default: true },
            {
              key: 'drop',
              label: 'Close',
              kind: 'danger',
              tip: 'Close without saving; the rescue copy keeps the last changes',
            },
          ],
        );
        await this.closeAfter(k === 'drop', false, undefined, ending);
      } else if (unsaved) {
        // asked at once, after the close question; acted on once the solves
        // have ended as that answered (after Close at End of Move's wait)
        const k = await this.askSave('closeAsk', 'close the window');
        if (k !== 'save' && k !== 'drop') {
          // the pauses Close at End of Move asked taken back
          void ending.wait?.giveUp();
          this.app.closeCanceled();
          return;
        }
        const target = k === 'save' ? await this.closeSaveTarget() : undefined;
        if (target === null) {
          void ending.wait?.giveUp();
          this.app.closeCanceled();
          return;
        }
        await this.closeAfter(await this.solvesEnd(ending), k === 'save', target, ending);
      } else {
        await this.closeAfter(await this.solvesEnd(ending), false, undefined, ending);
      }
    } finally {
      this.closeEnded();
    }
  }

  /** The window's close is over (closed, or kept): a close that came during its save ends with it. */
  private closeEnded(): void {
    this.closing = false;
    if (this.closeWaiting) {
      this.closeWaiting = false;
      this.app.closeTaken();
    }
  }

  /** File ▸ Import ▸ Paused Solver State. */
  async importPaused(): Promise<void> {
    if (!this.ready() || !(await this.confirmDiscard('import a paused solve'))) {
      return;
    }
    const path = await this.app.chooseOpen('paused');
    if (path !== null) {
      await this.load(path, false);
    }
  }

  /** File ▸ Export ▸ Paused Solver State: the paused solve of the problem the Solver shows. */
  async exportPaused(): Promise<void> {
    const problem = this.solver.current;
    const p = this.store.snapshot?.problems.find((x) => x.id === problem);
    if (!this.ready() || problem === null || p === undefined) {
      return;
    }
    // a stacking problem is paused when its search is saved (problemPaused)
    const saved = this.store.snapshot?.grid === 'stacking' ? this.solver.savedSearch : null;
    const paused =
      this.store.snapshot?.grid === 'stacking' ? saved !== null : p.state === 'solving';
    if (!paused || this.solver.runsUnderWay()) {
      flash('Pause a solve first: the problem the Solver shows has no paused solve', 5000);
      return;
    }
    // the levels only when wanted, beyond 1 GB (cb_ExportPaused)
    let withLevels = true;
    if (saved !== null && saved.levelBytes > 1e9) {
      const k = await askChoice(
        'exportLevels',
        'Export the paused solve',
        `The saved search keeps ${sizeText(saved.levelBytes)} of levels for finding the path once the search is done.\n\nInclude them? Left out, the file is much smaller, but finding the path at the end takes longer.`,
        [
          { key: 'cancel', label: 'Cancel' },
          {
            key: 'include',
            label: 'Include',
            kind: 'pri',
            default: true,
            tip: 'Include the levels in the file',
          },
          { key: 'leave', label: 'Leave Out', tip: 'Leave the levels out: a much smaller file' },
        ],
      );
      if (k !== 'include' && k !== 'leave') {
        return;
      }
      withLevels = k === 'include';
    }
    const base = puzzleStem(this.name);
    const path = await this.app.chooseSave('paused', `${base}.slsolve`);
    if (path === null) {
      return;
    }
    try {
      await this.store.engine.call('solve.exportPaused', {
        problem,
        path,
        ...(withLevels ? {} : { withLevels }),
      });
      flash(`Exported the paused solve of ${p.label} to ${baseName(path)}`);
    } catch (e) {
      reportError(e, 'Export the paused solve');
    }
  }

  // a file dropped on the window: by its path, else by its bytes
  private installDrop(): void {
    const stage = byId('stage');
    stage.addEventListener('dragover', (e) => {
      if (e.dataTransfer?.types.includes('Files') === true) {
        e.preventDefault();
        stage.classList.add('drop');
      }
    });
    stage.addEventListener('dragleave', (e) => {
      if (e.target === stage || !stage.contains(e.relatedTarget as Node | null)) {
        stage.classList.remove('drop');
      }
    });
    stage.addEventListener('drop', (e) => {
      stage.classList.remove('drop');
      const f = e.dataTransfer?.files[0];
      if (f === undefined) {
        return;
      }
      e.preventDefault();
      const path = this.app.pathOf(f);
      // under an open dialog, once it closes: it would act on the new document's ids (cleanup item 6.2)
      onDialogsClosed(() => {
        if (path !== '') {
          void this.openPath(path, false);
        } else {
          void this.openDropped(f);
        }
      });
    });
  }

  /**
   * View ▸ Manage Cache and Autosave Files' Open: a paused search's puzzle
   * file opened in this window (its unsaved changes asked about first, as
   * Open Recent; not opened again when the window shows it already), then
   * the Solver shown at the problem whose search it is: the one the engine
   * names one of `folders` for (solve.searchFolders, by folder name, which
   * is the problem's contents). A file with no such problem (changed since
   * the pause, or another file chosen) opens at the Solver, and says so.
   * True when the file is open.
   */
  async openSearch(path: string, folders: readonly string[]): Promise<boolean> {
    if (!this.ready()) {
      return false;
    }
    if (this.store.snapshot?.path !== path) {
      if (!(await this.confirmDiscard('open another puzzle'))) {
        return false;
      }
      // (a failure is said by load, which leaves the window as it was)
      await this.load(path, true);
    }
    const snap = this.store.snapshot;
    if (snap?.path !== path) {
      return false;
    }
    const generation = this.store.generation;
    const names = new Set(folders.map(folderName));
    for (const p of snap.problems) {
      let found: string[];
      try {
        ({ folders: found } = await this.store.engine.call('solve.searchFolders', {
          problem: p.id,
        }));
      } catch {
        continue;
      }
      if (this.store.generation !== generation) {
        return true;
      }
      if (found.some((f) => names.has(folderName(f)))) {
        this.solver.showProblem(p.id);
        return true;
      }
    }
    this.solver.showSolver();
    flash(
      `No problem of ${baseName(path)} is the paused search's: the puzzle may have changed since it was paused`,
      8000,
    );
    return true;
  }

  /**
   * View ▸ Manage Save Files' Restore: a save backup (`file`, granted by
   * readSaveBackup) opened in this window as the file it is of (`path`),
   * with unsaved changes (document.open's `as` and `dirty`, as the rescue
   * copy's Reopen); the window's own document asked about first, as Open
   * asks, but when it is that same file with unsaved changes, with Save As…
   * in Save's place: a Save would write the changes over the file the
   * backup is to replace. Nothing is written until a save, which writes it
   * over the file and backs up what the file was. `when` names the backup
   * in the flash. True when it was opened.
   */
  async restoreBackup(file: string, path: string, when: string): Promise<boolean> {
    const saveAs = this.store.snapshot?.path === path;
    if (!this.ready() || !(await this.confirmDiscard('restore the backup', { saveAs }))) {
      return false;
    }
    const name = baseName(path);
    try {
      await this.store.openRescue(file, path, name);
    } catch (e) {
      reportError(e, `Could not restore the backup of ${name}`);
      return false;
    }
    // held by this window: read-only when another window owns the file
    this.app.claimPath(path).catch(() => false);
    this.app.addRecent(path);
    flash(restoredText(name, when), 6000);
    return true;
  }

  /**
   * An `openCopy` command (Open as Copy of View ▸ Manage Save Files, in the
   * window it opened): the backup's file as a new, untitled document named
   * after its file and time, with nothing unsaved; asked about first as
   * any open is.
   */
  async openCopy(file: string, name: string, time: number | null): Promise<void> {
    if (!this.ready() || !(await this.confirmDiscard('open another puzzle'))) {
      return;
    }
    await this.copyOpened(file, name, time);
  }

  /**
   * A save backup's file opened as a new, untitled document named after its
   * file and time (`copyName`), with nothing unsaved: an `openCopy` command,
   * and a backup opened as a file (`load`: File ▸ Open, a drop, Open Recent,
   * the system), which is never a document's own file.
   */
  private async copyOpened(file: string, name: string, time: number | null): Promise<void> {
    const shown = copyName(name, time);
    try {
      await this.store.openUntitledCopy(file, shown);
      flash(
        `Opened a copy of a save backup of ${name === '' ? 'a file' : name}: Save As keeps it`,
        6000,
      );
    } catch (e) {
      reportError(e, 'Could not open the copy of the backup');
    }
  }

  private async openDropped(f: File): Promise<void> {
    if (!this.ready() || !(await this.confirmDiscard('open another puzzle'))) {
      return;
    }
    try {
      await this.store.openBytes(f.name, new Uint8Array(await f.arrayBuffer()));
      flash(`Opened ${f.name}`);
    } catch (e) {
      reportError(e, `Could not open ${f.name}`);
    }
  }
}
