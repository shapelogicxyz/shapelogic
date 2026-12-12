// SPDX-License-Identifier: GPL-3.0-or-later
//
// The windows' closes and the app's quit (main/index.ts gives each window's
// calls). Free of Electron, so the unit tests run it.
//
// A window's close (its button, File ▸ Close, a quit's) is held and its
// page told (`closing`: the `close` command, `quit` when a quit asks): the
// page takes it at once (`taken`), asks about running solves and unsaved
// changes, and answers by closing the window (`allow`) or giving the close
// up (`canceled`). A page that does not take it within CLOSE_TAKEN_MS
// (hung, or crashed) is asked about natively, so a window can always be
// closed. A page whose close waits for the end of a sliding move (Close at
// End of Move, docs/PLAN_FINISHED/SLIDE-RESUME-PAUSE-PLAN.md step 5.2) says so
// (`waits`): its close stays taken, no native question comes, and the page
// closes the window itself once the move has ended, or gives the close up
// (Don't Close). A reload of its page ends that close (`navigated`; the
// engine keeps the pauses it asked, and the new page shows them). Closing
// a waiting window again asks its page again, with the timer, as any close:
// a page that died or hangs meanwhile is asked about natively as ever.
//
// A quit (`quit`, before-quit with windows open) asks the windows one after
// the other, the focused first; each closes once its question is answered,
// and the next is asked. One that waits for its move goes on waiting on its
// own, and the quit goes on to the next window; the app quits once the last
// window has closed (`closed`); quitting again while only waiting windows
// are left asks the first of them again. A Cancel or Don't Close in any
// window ends the quit there: the windows closed stay closed, those waiting close
// themselves when their moves end, the rest stay open. An OS shutdown or
// logout (`shutdown`) tells every page at once (`ask` with `shutdown`): it
// asks nothing, pauses its solves at once as Close Now does, keeping the
// work of a sliding move under way (SLIDE-PAUSE-KEEP-WORK-PLAN D.7; its
// Saving dialog shows while that work is written), and closes its window
// once its runs have ended (or are dropped, or hang). A page that does not
// take it within CLOSE_TAKEN_MS, a crashed one and one loaded again
// meanwhile are closed at once (their engines pause their solves as they
// end, held while they tell work: engine-host.ts, engine-stops.ts). One
// that took it is waited for while its engine tells work, and its window
// closed here all the same once that engine has told none for
// STOP_QUIET_MS and the taken time (the page's own guard, the same 15 s of
// silence, comes first: Audit D's S2, a call its engine never answers). A
// window cannot open once a shutdown has begun (main/index.ts refuses it;
// one added anyway closes without its page). The app quits once the last
// window has closed; nothing gives a shutdown up.

import { CLOSE_TAKEN_MS } from './renderer-watch.ts';
import { HeldDeadline, STOP_QUIET_MS } from './stop-progress.ts';

/** What the closes need of a window. */
export interface ClosableWindow {
  /**
   * Tells its page to close (the `close` command; `quit` when a quit asks,
   * `shutdown` at an OS shutdown or logout: no question).
   */
  ask(quit: boolean, shutdown?: boolean): void;
  /** Whether its page's process has crashed (then it is asked about natively at once). */
  crashed(): boolean;
  /** Asks natively whether to close it anyway (its page does not answer): true to close it. */
  askNatively(): Promise<boolean>;
  /** Closes it: its `close` event comes (`closing`), and is let through when allowed. */
  close(): void;
  /** Whether it is gone. */
  destroyed(): boolean;
  /** When its engine's runs last told work (EngineHost.lastWorkAt; a Date.now() time), null before any did. */
  lastWorkAt?(): number | null;
}

/** A window's close as it stands. */
interface Entry {
  w: ClosableWindow;
  /** Its page answered the close (or it closes without its page): the next close goes through. */
  allowed: boolean;
  /** A close was told and not taken yet: when it fires, the window is asked about natively. */
  timer: ReturnType<typeof setTimeout> | null;
  /** Its page's close waits for the end of a move. */
  waits: boolean;
  /** Its page took a shutdown: the window is closed here once its engine has told no work for a while. */
  held: HeldDeadline | null;
}

/** What the closes need of the app. */
export interface WindowClosesApp<K> {
  /** The windows in the order a quit asks them: the focused first. */
  order(): K[];
  /** Asks for the quit again (app.quit), once no window is left. */
  quit(): void;
  /** How long a page may take to take a close (CLOSE_TAKEN_MS; the tests shorten it). */
  takenMs?: number;
}

/** The windows' closes and the quit, by the window's key (its web contents' id). */
export class WindowCloses<K> {
  private readonly entries = new Map<K, Entry>();
  private readonly app: WindowClosesApp<K>;
  private readonly takenMs: number;
  private quitting = false;
  /** The window a quit asked last, while its question is open (no other is asked meanwhile). */
  private asking: K | null = null;
  /** The system shuts down or the session ends: `shutdown` has closed every window once. */
  private down = false;

  constructor(app: WindowClosesApp<K>) {
    this.app = app;
    this.takenMs = app.takenMs ?? CLOSE_TAKEN_MS;
  }

  /**
   * A window opened. Once a shutdown has begun none should (main/index.ts
   * refuses it): one added anyway closes without its page, which nothing
   * told of the shutdown.
   */
  add(id: K, w: ClosableWindow): void {
    this.entries.set(id, { w, allowed: this.down, timer: null, waits: false, held: null });
  }

  /**
   * The window's close (Electron's `close` event): true when it may close
   * now; false when it is held (the caller prevents it) and its page told,
   * or, its page crashed, asked about natively.
   */
  closing(id: K): boolean {
    const e = this.entries.get(id);
    if (e === undefined || e.allowed) {
      return true;
    }
    if (this.down || e.timer !== null) {
      // (a shutdown's page closes its window itself, or its timer does)
      // told already and not taken yet: its timer asks natively
      return false;
    }
    if (e.w.crashed()) {
      void this.askNatively(e);
      return false;
    }
    e.w.ask(this.quitting);
    e.timer = setTimeout(() => {
      e.timer = null;
      void this.askNatively(e);
    }, this.takenMs);
    return false;
  }

  /** Its page took the close: it asks (no native question comes). */
  taken(id: K): void {
    const e = this.entries.get(id);
    if (e !== undefined) {
      this.stopTimer(e);
      this.holdDown(e);
    }
  }

  /**
   * Its page's close waits for the end of a move: taken, and kept so until
   * the page closes the window or gives the close up; a quit goes on to the
   * next window.
   */
  waits(id: K): void {
    const e = this.entries.get(id);
    if (e === undefined) {
      return;
    }
    this.stopTimer(e);
    this.holdDown(e);
    e.waits = true;
    if (this.quitting) {
      this.next();
    }
  }

  /** Its page answered the close: the window closes. */
  allow(id: K): void {
    const e = this.entries.get(id);
    if (e !== undefined) {
      this.let(e);
    }
  }

  /** Its page gave the close up (Cancel, Don't Close): the window stays, and a quit is over. */
  canceled(id: K): void {
    const e = this.entries.get(id);
    if (e === undefined) {
      return;
    }
    if (this.down) {
      // (nothing gives a shutdown up)
      this.let(e);
      return;
    }
    e.waits = false;
    this.endQuit();
  }

  /**
   * Its page was loaded again (a reload, a crash's): a close it waited on
   * is over, and with it a quit (the page knows nothing of either).
   */
  navigated(id: K): void {
    const e = this.entries.get(id);
    if (e !== undefined && this.down) {
      // (the new page knows nothing of the shutdown)
      this.let(e);
      return;
    }
    if (e?.waits === true) {
      e.waits = false;
      this.endQuit();
    }
  }

  /** The window closed: a quit goes on with the next, or quits once none is left. */
  closed(id: K): void {
    const e = this.entries.get(id);
    if (e !== undefined) {
      this.stopTimer(e);
      e.held?.cancel();
      this.entries.delete(id);
    }
    if (this.quitting) {
      this.next();
    }
  }

  /**
   * Whether the window's close is told and not taken yet, or let through:
   * the renderer watch then leaves a page that crashed (the window goes).
   */
  pending(id: K): boolean {
    const e = this.entries.get(id);
    return e === undefined || e.allowed || e.timer !== null;
  }

  /**
   * before-quit: true while windows are open (the caller prevents the quit,
   * and they are asked one after the other); false once none is left, when
   * the quit may go through. Asked again while only windows waiting for
   * their moves are left, the first of them is asked again (its page asks
   * the pending question: Keep Waiting, Quit Now, Don't Quit).
   */
  quit(): boolean {
    if (![...this.entries.values()].some((e) => !e.w.destroyed())) {
      return false;
    }
    if (this.down) {
      // (a shutdown's pages close their windows themselves)
      return true;
    }
    if (!this.quitting) {
      this.quitting = true;
      this.asking = null;
      this.next();
    } else if (this.asking === null) {
      const waiting = this.app
        .order()
        .find((id) => this.entries.get(id)?.waits === true && !this.closesNow(id));
      if (waiting !== undefined) {
        this.closing(waiting);
      }
    }
    return true;
  }

  /**
   * The quit is over without quitting: a window gave it up, or was opened
   * while the quit waited for the engines.
   */
  endQuit(): void {
    this.quitting = false;
    this.asking = null;
  }

  /**
   * Whether the system shuts down or the session ends (`shutdown` was
   * called): Windows tells each window, and macOS may tell both the
   * shutdown and the quit; only the first does anything.
   */
  get shuttingDown(): boolean {
    return this.down;
  }

  /**
   * An OS shutdown or logout: no question; every page told at once
   * (`ask` with `shutdown`), each closing its window once its solves have
   * paused (those waiting for their moves too: Close Now); one that does
   * not take it within the taken time closes at once, as does a crashed
   * one, and one that took it once its engine has told no work for
   * STOP_QUIET_MS and the taken time (`holdDown`); then the app quits.
   * Once only: a second call does nothing.
   */
  shutdown(): void {
    if (this.down) {
      return;
    }
    this.down = true;
    this.quitting = true;
    this.asking = null;
    const all = [...this.entries.values()].filter((e) => !e.w.destroyed());
    if (all.length === 0) {
      this.app.quit();
      return;
    }
    for (const e of all) {
      this.stopTimer(e);
      e.waits = false;
    }
    for (const e of all) {
      if (e.allowed || e.w.destroyed()) {
        continue;
      }
      if (e.w.crashed()) {
        this.let(e);
        continue;
      }
      e.w.ask(true, true);
      e.timer = setTimeout(() => {
        e.timer = null;
        this.let(e);
      }, this.takenMs);
    }
  }

  // The quit's next step (at a shutdown, the quit once no window is left):
  // none while the window it asked is still asking
  // (open, not waiting); else the next window neither waiting nor closing
  // asked to close; with only those left, nothing (each closes itself and
  // the quit goes on); with none, the quit.
  private next(): void {
    if (this.down) {
      // (a shutdown's windows close by themselves: the quit once none is left)
      if (![...this.entries.values()].some((e) => !e.w.destroyed())) {
        this.app.quit();
      }
      return;
    }
    if (this.asking !== null) {
      const a = this.entries.get(this.asking);
      if (a !== undefined && !a.w.destroyed() && !a.waits && !a.allowed) {
        return;
      }
      this.asking = null;
    }
    let left = false;
    for (const id of this.app.order()) {
      const e = this.entries.get(id);
      if (e === undefined || e.w.destroyed()) {
        continue;
      }
      if (e.waits || e.allowed) {
        left = true;
        continue;
      }
      this.asking = id;
      e.w.close();
      return;
    }
    if (!left) {
      this.app.quit();
    }
  }

  // Whether the window is gone or closing (let through).
  private closesNow(id: K): boolean {
    const e = this.entries.get(id);
    return e === undefined || e.allowed || e.w.destroyed();
  }

  // A page that took a shutdown: its window waited for while its engine
  // tells work, then closed without it (the page's own guard gives up
  // after the same silence, so this comes only when the page cannot: a
  // call it awaits that its engine never answers). Armed once.
  private holdDown(e: Entry): void {
    if (!this.down || e.allowed || e.held !== null) {
      return;
    }
    const quiet = STOP_QUIET_MS + this.takenMs;
    e.held = new HeldDeadline(
      quiet,
      () => e.w.lastWorkAt?.() ?? null,
      () => {
        e.held = null;
        this.let(e);
      },
      quiet,
    );
  }

  // A close let through: the window closes without its page.
  private let(e: Entry): void {
    this.stopTimer(e);
    e.held?.cancel();
    e.held = null;
    e.allowed = true;
    e.waits = false;
    if (!e.w.destroyed()) {
      e.w.close();
    }
  }

  private async askNatively(e: Entry): Promise<void> {
    if (e.w.destroyed()) {
      return;
    }
    if (await e.w.askNatively()) {
      this.let(e);
    } else {
      this.endQuit();
    }
  }

  private stopTimer(e: Entry): void {
    if (e.timer !== null) {
      clearTimeout(e.timer);
      e.timer = null;
    }
  }
}

/**
 * Asks the system to wait for the app to end (Electron's powerMonitor
 * `shutdown` event's preventDefault, which its types leave out): the app
 * then quits by itself (app.quit) once its windows have closed and their
 * engines have paused and saved their solves.
 */
export function delayShutdown(event: unknown): void {
  if (typeof event === 'object' && event !== null && 'preventDefault' in event) {
    const prevent: unknown = event.preventDefault;
    if (typeof prevent === 'function') {
      (prevent as () => void).call(event);
    }
  }
}
