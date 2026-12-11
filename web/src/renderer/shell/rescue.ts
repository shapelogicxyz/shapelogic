// SPDX-License-Identifier: GPL-3.0-or-later
//
// The rescue copy (stage 6), as the original's `__rescue.xmpuzzle`: while
// the document has unsaved changes (the engine's, or the Play tab's games:
// `Store.unsaved`), the main process has the window's engine write it
// (document.saveRescue, gzip; cleanup item 10.11: only the record crosses
// IPC) to the app's data directory a moment after each change, at most
// every two seconds; once the document is clean (saved, or another one
// opened after the question about the old one), the copy is removed. The
// engine writes the games it holds: the Play tab's last changes are sent
// first (`Store.playSource.flush`), each game the engine answered is a
// change, and one answered while the copy was written writes it again. When the engine dies, the host starts another with an empty
// document; the copy is then offered (Reopen: the engine opens the copy's
// file as the document it was, with its file and its unsaved changes:
// document.open {as, dirty}, and the record's `base`, so the changes listed
// are the ones before the death). A copy left by a session that ended without closing (the app
// died) is offered when the app starts. Nothing is written or removed while
// an offer waits for its answer (a newer offer, after another death, takes
// an older one's place: the copy stays for it), and a copy not answered yet
// survives the window's close, as does one the close could not save because
// the engine was not running: both are offered at the next start. Nothing
// is written while a solve or
// an analysis is active or a call that may start one is under way (the
// engine refuses saveRescue then, as it does once another document is
// open than the revision the write names). While a solve runs the crash recovery
// journal writes the copy instead (solver/autosave.ts, `saveNow`): the
// engine writes each running problem from its save copy (an assembly run
// stopped at a save point for it first), so the copy holds the solve's
// results and its position, and reopened, the solve is continued. Writes
// and removals run one at a time, in order, so a removal is never
// overtaken by a write that started before it.

import { baseName } from './paths.ts';
import type { SlApp, RescueInfo } from '../../engine/app-bridge.ts';
import type { Store } from '../state/store.ts';
import { askChoice, VIEW_LOGS } from './dialog.ts';
import { byId } from './dom.ts';
import { flash, reportError } from './status.ts';

/** The quickest a change is written after the one before (ms). */
const EVERY_MS = 2000;
/** The wait after a change before it is written (ms): a burst of changes is one write. */
const AFTER_MS = 300;

function ago(time: number): string {
  const s = Math.max(0, Math.round((Date.now() - time) / 1000));
  return s < 90
    ? `${s} seconds ago`
    : s < 5400
      ? `${Math.round(s / 60)} minutes ago`
      : new Date(time).toLocaleString();
}

export class Rescue {
  private readonly store: Store;
  private readonly app: SlApp;
  private readonly quiet: () => boolean;
  private timer: number | null = null;
  private lastWrite = 0;
  /** The writes and removals, one after the other. */
  private chain: Promise<void> = Promise.resolve();
  /** Whether a copy may exist (written this session, or left by the last). */
  private copy = true;
  /** The copy a last session left was looked at (offered, or there was none). */
  private looked = false;
  /** Offers waiting for their answer (after a second death, two: the newer shown). */
  private asking = 0;
  /** The window is closing: nothing more is written. */
  private closed = false;
  private lookedDone: () => void = noop;
  /**
   * Resolves once the copy a last session left was looked at: offered and
   * answered, or there was none (the notice of the cache files waits for it).
   */
  readonly startLooked = new Promise<void>((done) => {
    this.lookedDone = done;
  });

  /**
   * `quiet`: nothing is under way that the engine would refuse
   * saveRescue beside (an edit or a run's call waiting for its answer, a
   * run, an analysis); checked in the same task as the call is made.
   */
  constructor(store: Store, app: SlApp, quiet: () => boolean = () => true) {
    this.store = store;
    this.app = app;
    this.quiet = quiet;
    let started = false;
    store.subscribe((c) => {
      if (c.kind === 'unsaved' || c.kind === 'play') {
        // the Play tab's games: unsaved or saved, or one the engine answered
        // (their count readable from outside, for the tests: `#stage[data-play-sent]`)
        byId('stage').dataset.playSent = String(store.playSent);
        if (started) {
          this.changed();
        }
        return;
      }
      if (c.kind !== 'document') {
        return;
      }
      if (!started && store.snapshot !== null) {
        started = true;
        if (store.unsaved) {
          // a reload of the page: the engine's document is newer than any copy
          this.looked = true;
          this.lookedDone();
          this.changed();
        } else {
          // the first document: a copy the last session left?
          void this.offer(false);
        }
      } else if (c.restarted) {
        // the engine died: its document is gone, the copy holds its last changes
        void this.offer(true);
      } else {
        this.changed();
      }
    });
  }

  /**
   * Nothing is written or removed: before the copy a last session left was
   * looked at, and while an offer waits for its answer.
   */
  private held(): boolean {
    return !this.looked || this.asking > 0;
  }

  // read through a call: the checker keeps a narrowing of the store across awaits
  private unsaved(): boolean {
    return this.store.unsaved;
  }

  // read through a call: the flags change across the awaits of write()
  private stopped(): boolean {
    return this.closed || this.held();
  }

  /**
   * The revision the copy was last written at, and the count of the Play
   * tab's games answered when it was (for the tests: `#stage[data-rescued]`,
   * `[data-rescued-play]`).
   */
  private written(revision: number | null, played = 0): void {
    const stage = byId('stage');
    stage.dataset.rescued = revision === null ? '' : String(revision);
    stage.dataset.rescuedPlay = revision === null ? '' : String(played);
  }

  // the document changed: write the copy soon, or remove it
  private changed(): void {
    if (this.held() || this.closed) {
      return;
    }
    const snap = this.store.snapshot;
    if (snap === null) {
      return;
    }
    if (!this.store.unsaved) {
      this.cancel();
      if (this.copy) {
        this.copy = false;
        this.enqueue(() => this.app.clearRescue()).then(() => {
          this.written(null);
        }, noop);
      }
      return;
    }
    if (snap.solving || this.timer !== null) {
      return;
    }
    const wait = Math.max(AFTER_MS, this.lastWrite + EVERY_MS - Date.now());
    this.timer = window.setTimeout(() => {
      this.timer = null;
      this.lastWrite = Date.now();
      void this.enqueue(async () => {
        await this.write();
      });
    }, wait);
  }

  private cancel(): void {
    if (this.timer !== null) {
      clearTimeout(this.timer);
      this.timer = null;
    }
  }

  private enqueue(op: () => Promise<void>): Promise<void> {
    const p = this.chain.then(op);
    this.chain = p.catch(noop);
    return p;
  }

  /**
   * Writes the copy now: the crash recovery journal's (solver/autosave.ts),
   * with solves running or stopped at its save point. True when the copy
   * was written.
   */
  async saveNow(): Promise<boolean> {
    if (this.stopped()) {
      return false;
    }
    this.cancel();
    let ok = false;
    await this.enqueue(async () => {
      ok = await this.write(true);
    }).catch(noop);
    return ok;
  }

  // `atSavePoint`: the journal's write, made while solves run or stand at
  // its save point: what is "under way" is its own save, and the snapshot
  // may say solving
  private async write(atSavePoint = false): Promise<boolean> {
    if (this.stopped()) {
      return false;
    }
    // the Play tab's last changes first: the engine writes the games it holds
    await this.store.playSource?.flush();
    const snap = this.store.snapshot;
    if (this.stopped() || snap === null || !this.store.unsaved || (snap.solving && !atSavePoint)) {
      return false;
    }
    if (!atSavePoint && !this.quiet()) {
      // something under way: a moment later
      this.timer ??= window.setTimeout(() => {
        this.timer = null;
        this.changed();
      }, AFTER_MS);
      return false;
    }
    const info: RescueInfo = {
      path: snap.path,
      name: this.store.documentName,
      revision: snap.revision,
      time: Date.now(),
    };
    // the games the engine answered before the call: those the copy holds
    const played = this.store.playSent;
    const generation = this.store.generation;
    let ok = false;
    try {
      const r = await this.app.writeRescue(info);
      if (r.ok) {
        this.copy = true;
        this.written(snap.revision, played);
        if (generation === this.store.generation) {
          // the copy's problems by position, for the games sent again after
          // a death; its record holds the engine's revision, so a copy the
          // engine wrote of a newer one matches no Reopen (no games sent)
          this.store.rescueWritten = {
            generation,
            revision: snap.revision,
            problems: snap.problems.map((p) => p.id),
          };
        }
        ok = true;
      } else if (r.errc !== 'invalid_state' && r.errc !== 'disconnected') {
        reportError(new Error(r.message), 'The rescue copy could not be written');
      }
      // invalid_state, disconnected: a run started, another document is
      // open, or the engine went; the next change writes again
    } catch (e) {
      reportError(e, 'The rescue copy could not be written');
    }
    // changes that came while it was written (a save among them: the copy
    // goes), and games the engine answered meanwhile
    const now = this.store.snapshot;
    if (
      now !== null &&
      (now.revision !== snap.revision || !this.unsaved() || this.store.playSent !== played)
    ) {
      this.changed();
    }
    return ok;
  }

  /** Offers the copy, if there is one: after the engine died, or one a last session left. */
  private async offer(restarted: boolean): Promise<void> {
    this.asking++;
    this.cancel();
    try {
      await this.chain;
      const found = await this.app.readRescue();
      if (found === null) {
        this.copy = false;
        return;
      }
      const { info } = found;
      const what = info.path === null ? `“${info.name}”` : `“${baseName(info.path)}”`;
      const k = await askChoice(
        'rescueAsk',
        restarted ? 'The engine stopped' : 'A rescue copy was kept',
        restarted
          ? `The engine stopped and was started again with an empty puzzle. The unsaved changes of ${what} were kept in a rescue copy (${ago(info.time)}).\nReopen it?`
          : `ShapeLogic did not close properly. The unsaved changes of ${what} were kept in a rescue copy (${ago(info.time)}).\nReopen it?`,
        [
          VIEW_LOGS,
          { key: 'drop', label: 'Discard', kind: 'danger', tip: 'Throw the rescue copy away' },
          {
            key: 'open',
            label: 'Reopen',
            kind: 'pri',
            default: true,
            tip: 'Open the rescue copy with its last changes',
          },
        ],
        true,
      );
      if (k === 'open') {
        try {
          // with the record's base, the changes listed are those before the death
          await this.store.openRescue(
            found.file,
            info.path,
            info.name,
            info.revision,
            info.base,
            info.firstSave,
          );
          if (info.path !== null) {
            // held by this window: read-only when another window owns the file
            this.app.claimPath(info.path).catch(noop);
          }
          flash(`Reopened the rescue copy of ${what}: save it to keep it`, 5000);
          return;
        } catch (e) {
          // kept on disk: offered again at the next start
          reportError(e, 'The rescue copy could not be reopened');
          return;
        }
      }
      if (k === 'drop') {
        await this.app.clearRescue();
        this.copy = false;
        this.written(null);
      }
      // no answer (a newer offer took the question's place after another
      // death, or the page went): the copy stays, for that offer or the next start
    } catch (e) {
      reportError(e, 'The rescue copy');
    } finally {
      this.asking--;
      this.looked = true;
      if (!restarted) {
        this.lookedDone();
      }
      this.changed();
    }
  }

  /**
   * The window closes (the document saved, or its changes given up): no
   * more writes, and the copy removed. A copy not answered yet (its offer
   * waits, or the one a last session left was not looked at) stays, and so
   * does one the close could not save because the engine is not running:
   * each is offered at the next start.
   */
  async discard(): Promise<void> {
    this.closed = true;
    this.cancel();
    if (this.held() || !this.store.running) {
      return;
    }
    await this.enqueue(() => this.app.clearRescue()).catch(noop);
    this.copy = false;
  }
}

const noop = (): void => undefined;
