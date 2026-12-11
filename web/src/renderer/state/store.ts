// SPDX-License-Identifier: GPL-3.0-or-later
//
// The renderer's mirror of the engine (decision 0013, "State"): the
// document's Snapshot, the engine's info and settings, its status, and the
// shape the view shows. The UI never edits the mirror: it calls the engine
// and reloads what `document.changed` names (the whole snapshot: it is
// small; the reloads are coalesced, so a drag's burst of changes asks for
// at most two), and waits for a call's revision (`whenRevision`) before it
// acts on what the call made. It waits for the engine to say `running`
// before its first call and loads everything again when `restarts` grows
// (a new engine has a new, empty document).

import { baseName } from '../shell/paths.ts';
import type {
  FirstSave,
  Grid,
  Methods,
  PlayGame,
  Repair,
  SavedSolve,
  Settings,
  ShapeSummary,
  Snapshot,
  TraySettings,
} from '../../engine/api.generated.ts';
import type { EngineApi, EngineStatus, EventParams } from '../../engine/client-types.ts';
import { toBase64 } from '../../engine/base64.ts';
import { EngineError } from '../../engine/errors.ts';
import { setBoardCount, isTray } from '../shell/piece-colors.ts';
import { RevisionWaits } from './revision-waits.ts';
import { backupFirst, beforeSave, noBackupFirstText, saveWhyOf } from './save-backup.ts';
import type { BackupApp, SaveWhy } from './save-backup.ts';

/** The engine as the store needs it: the proxy (engine-proxy.ts) or a test's stand-in. */
export interface EngineLink extends EngineApi {
  readonly status: EngineStatus | null;
  onStatus(handler: (status: EngineStatus) => void): () => void;
}

export type EngineInfo = Methods['engine.info']['result'];

/** The other programs' files document.import reads. */
export type ImportFormat = Methods['document.import']['params']['format'];

/** What changed in the store. */
export type StoreChange =
  | { kind: 'status' }
  /** The snapshot was replaced: another document, or a reload after a change. */
  | { kind: 'document'; restarted: boolean }
  /** The engine said the document changed (after the call that changed it). */
  | { kind: 'changed'; change: EventParams<'document.changed'> }
  | { kind: 'selection' }
  | { kind: 'settings' }
  /** The Play tab's games became unsaved or saved (a game sent: its answer; a snapshot tells it too). */
  | { kind: 'unsaved' }
  /** The engine answered a game the Play tab sent (`Store.playSent` grew): the rescue copy is due. */
  | { kind: 'play' };

/**
 * The Play tab's games as the engine's readers need them: the page sends
 * each problem's game to the engine as it is played (play/game-sender.ts,
 * document.setPlayState), and `flush` sends what still waits, resolving
 * once the engine answered: called before a save, the question about
 * unsaved changes and the rescue copy's write. The engine sets games
 * itself only by a merge (merge.apply) and the undo and redo of its step:
 * `reload` takes them after those.
 */
export interface PlaySource {
  flush(): Promise<void>;
  /**
   * Reads the engine's games again after a step that set some of them (a
   * merge, its undo or redo): each problem whose game the engine changed
   * takes the engine's, any other keeps the game played in the page.
   * Resolves once they are taken.
   */
  reload(): Promise<void>;
}

/** How the engine names a merge's step (Document::applyMerge: Merge “Bob.xmpuzzle”). */
const MERGE_STEP = 'Merge “';

/** How long the Play tab's games waiting may take to reach the engine before a merge's undo or redo (ms). */
const MERGE_FLUSH_MS = 2000;

/** Whether an undo or redo step is a merge's: it holds the games the merge set. */
export function isMergeStep(label: string | undefined): boolean {
  return label?.startsWith(MERGE_STEP) ?? false;
}

export class Store {
  readonly engine: EngineLink;
  /** The engine's status as the host last told it. */
  status: EngineStatus | null = null;
  info: EngineInfo | null = null;
  settings: Settings | null = null;
  snapshot: Snapshot | null = null;
  /** The shape the view shows, or null. */
  selected: string | null = null;
  /** The name of a document without a file that the top bar shows (opened from bytes, a rescue copy), or null. */
  displayName: string | null = null;

  /** The name the document goes by: its file's, else the one shown (Untitled for none). */
  get documentName(): string {
    const path = this.snapshot?.path ?? null;
    return path !== null ? baseName(path) : (this.displayName ?? 'Untitled');
  }
  /**
   * Counts the documents: grows when another is opened or the engine was
   * restarted, so ids (s1, s2...) of the old one are not taken for the new.
   */
  generation = 0;
  /** The engine settings each engine is given when it starts (the stored ones). */
  wantedSettings: () => Partial<Settings> = () => ({});
  /** The Play tab's games, flushed before the engine's readers of them, or null. */
  playSource: PlaySource | null = null;
  /** Where a save's backups are kept (window.slApp: save-backup.ts), or null: none kept. */
  backups: BackupApp | null = null;
  /**
   * A live game of the Play tab differs from the file's: the newest of the
   * snapshot's `playUnsaved` and a sent game's answer (the engine answers
   * in order, so the last answer received is the newest).
   */
  playUnsaved = false;
  /** Counts the games sent and answered (the rescue copy writes again when it grew during a write). */
  playSent = 0;
  /**
   * What opening the file repaired that the file does not hold yet: its
   * cleanup save on open failed (Files, `keepRepairsUnsaved`). The engine's
   * `dirty` stays false for cleanups alone, so these keep the document
   * unsaved here (`unsaved`: the mark, the close and quit questions, the
   * rescue copy) until a save writes them or another document comes;
   * empty: none.
   */
  unsavedRepairs: readonly Repair[] = [];
  /**
   * The revision the rescue copy the document was reopened from was written
   * at (its record's), or null when the document came another way.
   */
  rescuedAt: number | null = null;
  /**
   * The rescue copy this page last wrote: the document's generation, the
   * revision the copy holds (the engine wrote it at the snapshot's own
   * revision, which its record names) and the problems that snapshot had,
   * by position. After the engine's death the Play tab sends its games
   * again over that copy reopened (play/workspace.ts), even when the
   * document moved on since (a solve carried on after the journal's save).
   */
  rescueWritten: { generation: number; revision: number; problems: string[] } | null = null;
  /** Problems the store met (calls that failed), for the status bar. */
  private readonly errorHandlers = new Set<(e: unknown) => void>();
  /** What an opened file changed (the original's message boxes). */
  private readonly noticeHandlers = new Set<(text: string) => void>();
  private readonly listeners = new Set<(c: StoreChange) => void>();
  private restarts = -1;
  private infoLoads = 0;
  private snapshotLoads = 0;
  /** Calls waiting for the snapshot to reach a revision. */
  private readonly waits = new RevisionWaits();

  constructor(engine: EngineLink) {
    this.engine = engine;
    engine.onStatus((s) => {
      this.onStatus(s);
    });
    engine.on('document.changed', (p) => {
      // its notice is told with what the change removed (shell/dropped-notice.ts)
      this.emit({ kind: 'changed', change: p });
      this.reloadSnapshot();
    });
    if (engine.status !== null) {
      this.onStatus(engine.status);
    }
  }

  /** Listens to changes; returns the unsubscribe. */
  subscribe(listener: (c: StoreChange) => void): () => void {
    this.listeners.add(listener);
    return () => {
      this.listeners.delete(listener);
    };
  }

  /** Listens to failed calls the store made on its own. */
  onError(handler: (e: unknown) => void): () => void {
    this.errorHandlers.add(handler);
    return () => {
      this.errorHandlers.delete(handler);
    };
  }

  /**
   * Listens to notices: what opening a file changed (`Snapshot.notice`), to
   * tell the user. A change's (`document.changed.notice`) comes with its
   * `changed` event, told beside what the change removed
   * (shell/dropped-notice.ts). Returns the unsubscribe.
   */
  onNotice(handler: (text: string) => void): () => void {
    this.noticeHandlers.add(handler);
    return () => {
      this.noticeHandlers.delete(handler);
    };
  }

  /**
   * The document has changes no file holds: the engine's (`Snapshot.dirty`),
   * the Play tab's games (`playUnsaved`), or what opening the file repaired
   * that its failed cleanup save on open did not write (`unsavedRepairs`).
   */
  get unsaved(): boolean {
    const snap = this.snapshot;
    return snap !== null && (snap.dirty || this.playUnsaved || this.unsavedRepairs.length > 0);
  }

  /**
   * The cleanup save on open of the document of `generation` failed: its
   * repairs keep it unsaved (`unsavedRepairs`) until a save writes them.
   * Nothing for another document, which took its place meanwhile.
   */
  keepRepairsUnsaved(generation: number, repairs: readonly Repair[]): void {
    if (generation !== this.generation || repairs.length === 0) {
      return;
    }
    this.unsavedRepairs = [...repairs];
    this.emit({ kind: 'unsaved' });
  }

  /**
   * Sends a problem's game to the engine (document.setPlayState; null: none)
   * at `revision`, the snapshot's: no edit, so no revision and no
   * document.changed; the answer says whether the games are unsaved now.
   * Rejects with the engine's error (play/game-sender.ts handles them).
   */
  async sendGame(problem: string, revision: number, game: PlayGame | null): Promise<void> {
    const generation = this.generation;
    const r = await this.engine.call('document.setPlayState', { problem, revision, game });
    if (generation !== this.generation) {
      return;
    }
    this.playSent++;
    this.setPlayUnsaved(r.unsaved);
    this.emit({ kind: 'play' });
  }

  /**
   * Sends the Play tab's games still waiting (`playSource.flush`) and
   * waits for the engine's answer at most `ms`: true once it answered (or
   * nothing waited, or no engine runs to send them to), false when it did
   * not in time (a stalled engine), so a question asked after it is not
   * held up. False means games are still on their way: whether they are
   * unsaved is not known yet.
   */
  async flushPlay(ms: number): Promise<boolean> {
    const source = this.playSource;
    if (source === null || !this.running) {
      return true;
    }
    let timer: ReturnType<typeof setTimeout> | undefined;
    const late = new Promise<boolean>((resolve) => {
      timer = setTimeout(() => {
        resolve(false);
      }, ms);
    });
    try {
      return await Promise.race([source.flush().then(() => true), late]);
    } finally {
      clearTimeout(timer);
    }
  }

  private setPlayUnsaved(unsaved: boolean): void {
    if (unsaved !== this.playUnsaved) {
      this.playUnsaved = unsaved;
      this.emit({ kind: 'unsaved' });
    }
  }

  /**
   * Undoes or redoes one step (edit.undo, edit.redo) and waits for its
   * revision; resolves with the step's label (edit.history), if known. A
   * merge's step holds the Play tab's games it set (the merge plan's stage
   * 8): before it the games waiting are sent, so the step's own stand after
   * it, and after it the Play tab reads the engine's again
   * (`playSource.reload`). Rejects with the engine's error.
   */
  async undoRedo(redo: boolean): Promise<string | undefined> {
    const h = await this.engine.call('edit.history');
    const label = redo ? h.redo[0] : h.undo.at(-1);
    const merge = isMergeStep(label);
    if (merge) {
      await this.flushPlay(MERGE_FLUSH_MS);
    }
    const r = await this.engine.call(redo ? 'edit.redo' : 'edit.undo');
    await this.whenRevision(r.revision);
    if (merge) {
      await this.playSource?.reload();
    }
    return label;
  }

  /** Whether calls can be made now. */
  get running(): boolean {
    return this.status?.state === 'running';
  }

  /** The shape the view shows, as the snapshot has it. */
  get shape(): ShapeSummary | null {
    return this.snapshot?.shapes.find((s) => s.id === this.selected) ?? null;
  }

  /** A solve or an analysis is active: shapes and lists are frozen (decision 0011). */
  get solving(): boolean {
    return this.snapshot?.solving ?? false;
  }

  /**
   * Resolves when the snapshot shows a revision at least this one (a
   * mutating call's), or when another document took its place.
   */
  whenRevision(revision: number): Promise<void> {
    if (this.snapshot !== null && this.snapshot.revision >= revision) {
      return Promise.resolve();
    }
    return this.waits.wait(revision, this.generation);
  }

  /** The place of a shape in the list (its default color's number), or -1. */
  indexOf(shape: string): number {
    return this.snapshot?.shapes.findIndex((s) => s.id === shape) ?? -1;
  }

  /** Shows another shape. */
  select(shape: string | null): void {
    if (shape !== this.selected) {
      this.selected = shape;
      this.emit({ kind: 'selection' });
    }
  }

  /** Opens a puzzle from its file's bytes; `name` is what the top bar shows (the document has no path). */
  async openBytes(name: string, bytes: Uint8Array): Promise<void> {
    const snap = await this.engine.call('document.openBytes', { data: toBase64(bytes) });
    this.replaced(snap, name);
  }

  /** Opens a puzzle file. */
  async openPath(path: string): Promise<void> {
    const snap = await this.engine.call('document.open', { path });
    this.replaced(snap, null);
  }

  /**
   * Reopens a rescue copy (its file, which the engine wrote: document.saveRescue):
   * the document stands for its file (`path`, or none) and has unsaved changes.
   * `base`, the record's comparison with the saved file, gives the engine
   * back the changes the document had (none, or one that does not fit the
   * copy: they are not known); `firstSave`, the record's question for the
   * first save, the one a copy without a base carries (the snapshot's
   * `firstSave`).
   */
  async openRescue(
    file: string,
    path: string | null,
    name: string,
    revision: number | null = null,
    base?: string,
    firstSave?: FirstSave,
  ): Promise<void> {
    const snap = await this.engine.call('document.open', {
      path: file,
      as: path,
      dirty: true,
      ...(base === undefined || base === '' ? {} : { base }),
      ...(firstSave === undefined ? {} : { firstSave }),
    });
    this.replaced(snap, path === null ? name : null, revision);
  }

  /**
   * Opens a puzzle file as a new, untitled document shown as `name`, with no
   * unsaved changes (document.open's `as` null): a save backup opened as a
   * copy (View ▸ Manage Save Files), which Save As saves under a name.
   */
  async openUntitledCopy(file: string, name: string): Promise<void> {
    const snap = await this.engine.call('document.open', { path: file, as: null });
    this.replaced(snap, name);
  }

  /** Opens a paused solve (.slsolve) as a new, untitled document; its problem. */
  async importPaused(path: string): Promise<string> {
    const r = await this.engine.call('solve.importPaused', { path });
    this.replaced(r.document, null);
    return r.problem;
  }

  /**
   * Imports another program's file (deferred part 6) as a new document
   * without a file, shown as `name`.
   */
  async importFile(format: ImportFormat, path: string, name: string): Promise<void> {
    const snap = await this.engine.call('document.import', { format, path });
    this.replaced(snap, name);
  }

  /** The puzzle on another grid (deferred part 6): the document replaced, its file kept. */
  async convertGrid(grid: Grid): Promise<void> {
    const name = this.displayName;
    const snap = await this.engine.call('document.convertGrid', { grid });
    this.replaced(snap, snap.path === null ? name : null);
  }

  /**
   * A new empty puzzle on a grid (the grid never changes); with a tray, a
   * new Tilted Square puzzle on the brick grid (its board and a problem).
   */
  async newDocument(grid: Grid, tray?: TraySettings): Promise<void> {
    const snap = await this.engine.call(
      'document.new',
      tray === undefined ? { grid } : { grid, tray },
    );
    this.replaced(snap, null);
  }

  /**
   * Saves to a file (the document's own when none is given) and waits for
   * the snapshot that shows it saved: a save sends no document.changed.
   * With `backups`, the file is backed up around the write (save-backup.ts:
   * the changes list and the file as it was before it, the file written
   * after it, `why` saying why: by default Save, or Save As with a path).
   * Returns the file's path, how each problem whose solve ran was written
   * (`solving`: the document stays unsaved while such a run goes on), and
   * the words of a backup not kept (`backup`; null: kept or none needed),
   * which never fails the save; but a cleanup save on open (`fixOnOpen`),
   * and the first save over a BurrTools or newer file (the snapshot's
   * `firstSave`, a save that writes its own file) unless `why` says
   * `withoutBackup`, are not made, and reject, when the file as it was
   * could not be backed up first. A save writes the repairs a failed
   * cleanup save on open left (`unsavedRepairs`, its backup's record of
   * them) and clears them.
   * Rejects as `superseded`, writing nothing, when another document took
   * this one's place before the write (document.save writes the engine's
   * document of the moment: an open sent meanwhile would be written, over
   * its own file and without its backups). The engine holds that too: the
   * save names the revision of the document this store showed when it
   * began, and an open the engine took before the save is refused there
   * (not_found), which the store's own check cannot see when the open's
   * answer comes after the save was sent.
   */
  async save(
    path?: string,
    why: SaveWhy = saveWhyOf(path),
  ): Promise<{ path: string; solving: SavedSolve[]; backup: string | null }> {
    const generation = this.generation;
    const revision = this.snapshot?.revision;
    // the engine writes the games it holds: the Play tab's last changes are sent first
    await this.playSource?.flush();
    // (after the games: the changes list counts them)
    const target = path ?? this.snapshot?.path ?? null;
    // the first save over a BurrTools or newer file: over its own file only
    const own = path === undefined || path === this.snapshot?.path;
    const firstSave = own ? (this.snapshot?.firstSave ?? null) : null;
    // the repairs a failed cleanup save on open left are written by this one
    const record: SaveWhy =
      why.repairs === undefined && this.unsavedRepairs.length > 0
        ? { ...why, repairs: this.unsavedRepairs }
        : why;
    const backup =
      this.backups === null ? null : await beforeSave(this.engine, this.backups, target, record);
    // (an open sent before the list was asked has answered by now: the engine answers in order)
    if (generation !== this.generation) {
      throw new EngineError(0, 'superseded', 'another document took its place', 'document.save');
    }
    if (backupFirst(why, firstSave) && backup?.kept !== true) {
      throw new Error(noBackupFirstText(backup?.failure ?? null));
    }
    let r: Methods['document.save']['result'];
    try {
      r = await this.engine.call('document.save', {
        ...(path === undefined ? {} : { path }),
        ...(revision === undefined ? {} : { revision }),
      });
    } catch (e) {
      if (e instanceof EngineError && e.errc === 'not_found') {
        // an open the engine took first: that document is not written
        throw new EngineError(0, 'superseded', 'another document took its place', 'document.save');
      }
      throw e;
    }
    if (generation === this.generation && this.unsavedRepairs.length > 0) {
      this.unsavedRepairs = [];
      this.emit({ kind: 'unsaved' });
    }
    // the file the save named, which the window may save to (the engine's own words for it may differ)
    const kept = backup?.after(target ?? r.path) ?? Promise.resolve(null);
    // the save has a revision of its own; the snapshot read after it shows it
    this.reloadSnapshot();
    await this.whenRevision(r.revision);
    return { path: r.path, solving: r.solving, backup: await kept };
  }

  // another document took the place of the old one
  private replaced(snap: Snapshot, name: string | null, rescuedAt: number | null = null): void {
    this.snapshotLoads++; // a reload under way answers for the old document
    this.displayName = name;
    this.rescuedAt = rescuedAt;
    this.unsavedRepairs = [];
    this.generation++;
    this.selected = null;
    this.setSnapshot(snap, false);
    if (snap.notice !== undefined) {
      this.notice(snap.notice);
    }
  }

  private notice(text: string): void {
    for (const h of [...this.noticeHandlers]) {
      try {
        h(text);
      } catch (e) {
        console.error('store: a notice handler threw', e);
      }
    }
  }

  /** Changes engine settings (undo depth, threads, search memory, disk); the store mirrors the answer. */
  async setEngineSettings(change: Partial<Settings>): Promise<void> {
    this.settings = await this.engine.call('settings.set', change);
    this.emit({ kind: 'settings' });
  }

  private onStatus(s: EngineStatus): void {
    this.status = s;
    this.emit({ kind: 'status' });
    if (s.state === 'running' && s.restarts !== this.restarts) {
      const restarted = this.restarts >= 0;
      this.restarts = s.restarts;
      void this.loadAll(restarted);
    }
  }

  private async loadAll(restarted: boolean): Promise<void> {
    const n = ++this.infoLoads;
    if (restarted) {
      this.displayName = null;
      this.rescuedAt = null;
      this.unsavedRepairs = [];
      this.generation++;
      this.selected = null;
    }
    this.reloadSnapshot(restarted);
    try {
      // the settings kept from the last session (undo depth, threads, memory, disk) go to each new engine
      const wanted = this.wantedSettings();
      const [info, settings] = await Promise.all([
        this.engine.call('engine.info'),
        Object.keys(wanted).length > 0
          ? this.engine.call('settings.set', wanted)
          : this.engine.call('settings.get'),
      ]);
      if (n === this.infoLoads) {
        this.info = info;
        this.settings = settings;
        this.emit({ kind: 'settings' });
      }
    } catch (e) {
      this.fail(e);
    }
  }

  private reloadSnapshot(restarted = false): void {
    const n = ++this.snapshotLoads;
    this.engine.call('document.get', {}, { coalesce: 'document.get' }).then(
      (snap) => {
        // the newest load answers; after a restart the revision starts again
        if (n === this.snapshotLoads) {
          this.setSnapshot(snap, restarted);
        }
      },
      (e: unknown) => {
        this.fail(e);
      },
    );
  }

  private setSnapshot(snap: Snapshot, restarted: boolean): void {
    this.snapshot = snap;
    // told by the 'document' change below; the newest answer wins
    this.playUnsaved = snap.playUnsaved;
    // the boards take no piece color: a sliding puzzle's trays, a tilted puzzle's board
    setBoardCount(snap.tray != null ? 1 : snap.shapes.filter(isTray).length);
    if (this.selected === null || !snap.shapes.some((s) => s.id === this.selected)) {
      this.selected = snap.shapes[0]?.id ?? null;
    }
    this.emit({ kind: 'document', restarted });
    this.waits.release(snap.revision, this.generation);
  }

  private fail(e: unknown): void {
    // calls fail while the engine restarts; the status says so, and the
    // store loads again when it runs; a reload a newer one replaced is no news
    if (e instanceof EngineError && (e.errc === 'disconnected' || e.errc === 'superseded')) {
      return;
    }
    for (const h of [...this.errorHandlers]) {
      h(e);
    }
  }

  private emit(c: StoreChange): void {
    for (const l of [...this.listeners]) {
      try {
        l(c);
      } catch (e) {
        console.error('store: a listener threw', e);
      }
    }
  }
}
