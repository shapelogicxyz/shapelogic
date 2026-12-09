// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Play tab's games sent to the engine (decision 0039, amended
// 2026-12-07; docs/PLAN_FINISHED/CHANGES-SINCE-SAVE-PLAN.md "When the page
// sends"): the engine keeps the latest copy of each problem's game
// (document.setPlayState) to write it into every file it writes, the rescue
// copy among them, and to say whether the games are saved. A send is the
// whole game, never a delta, so a retry or a lost answer never leaves the
// engine with half a game. ("Send", not "push": a push is the Play tab's
// gesture that moves a row of pieces.)
//
// Coalesced: a change marks its problem's game waiting (a newer game takes
// a waiting one's place; each problem has its own slot, so a problem switch
// drops none), sent AFTER_MS after the last change and at least every
// EVERY_MS while changes go on (a playback, the seek bar dragged), one call
// in flight at a time. `flush()` sends what waits and resolves once the
// engine answered: before every reader of the games (a save, the question
// about unsaved changes, the rescue copy's write). A refused send is
// dropped: another document is open (invalid_state), the problem was
// removed (not_found), the engine gone (disconnected: the page keeps its
// games for the rescue copy reopened, workspace.ts); a game too long to
// keep is told once and that problem's game is not sent again. DOM-free, so
// the unit tests drive it with their own clock.

import type { PlayGame } from '../../engine/api.generated.ts';
import { isEngineError } from '../../engine/errors.ts';

/** The quiet after the last change before its game is sent (ms). */
export const AFTER_MS = 250;
/** The longest a change waits while changes go on (ms). */
export const EVERY_MS = 1000;

/** What the sender needs of the store and the page. */
export interface GameSenderLink {
  /** Sends a game (document.setPlayState) at `revision`, the snapshot's; rejects with the engine's error. */
  send(problem: string, revision: number, game: PlayGame | null): Promise<void>;
  /** The revision of the document the page shows, or null for none. */
  revision(): number | null;
  /** The engine refused a game as too long (invalid_argument): told once per problem. */
  tooLong(problem: string): void;
  /** A send failed for another reason. */
  failed(e: unknown): void;
}

/** The clock the sender's timing runs on (the unit tests give their own). */
export interface SenderClock {
  now(): number;
  setTimeout(f: () => void, ms: number): unknown;
  clearTimeout(t: unknown): void;
}

const realClock: SenderClock = {
  now: () => Date.now(),
  setTimeout: (f, ms) => setTimeout(f, ms),
  clearTimeout: (t) => {
    clearTimeout(t as ReturnType<typeof setTimeout>);
  },
};

/** Whether two games are the same (none equal to none). */
export function sameGame(a: PlayGame | null, b: PlayGame | null): boolean {
  return (
    a === b ||
    (a !== null && b !== null && a.text === b.text && a.moves === b.moves && a.at === b.at)
  );
}

export class GameSender {
  private readonly link: GameSenderLink;
  private readonly clock: SenderClock;
  /** The games waiting to be sent, by problem. */
  private readonly waiting = new Map<string, PlayGame | null>();
  /** What the engine holds, as far as this page knows: the last game sent and answered, or read, by problem. */
  private readonly known = new Map<string, PlayGame | null>();
  /**
   * The games of the round under way not answered yet, by problem: what the
   * engine will hold once they land, which a change is compared with
   * (`known` is older until then).
   */
  private sending = new Map<string, PlayGame | null>();
  /** The problems whose game the engine refused as too long: not sent again. */
  private readonly refused = new Set<string>();
  private timer: unknown = null;
  /** When the oldest change still waiting was made (the once-a-second bound counts from it). */
  private oldest = 0;
  /** The round of sends under way, or null. */
  private inFlight: Promise<void> | null = null;
  /** Counts the documents: a round of an older one stops. */
  private epoch = 0;

  constructor(link: GameSenderLink, clock: SenderClock = realClock) {
    this.link = link;
    this.clock = clock;
  }

  /**
   * Another document (or the same one read again by a new page): what waits
   * is dropped, and `known` are the games the engine holds now
   * (document.playStates), the problems missing from it holding none.
   */
  reset(known: ReadonlyMap<string, PlayGame> = new Map()): void {
    this.epoch++;
    this.cancel();
    this.waiting.clear();
    this.refused.clear();
    this.known.clear();
    this.sending = new Map();
    for (const [p, g] of known) {
      this.known.set(p, g);
    }
  }

  /** The engine holds this game (read with document.playStates after the reset). */
  know(problem: string, game: PlayGame | null): void {
    if (!this.waiting.has(problem)) {
      this.known.set(problem, game);
    }
  }

  /**
   * The engine's games read again (document.playStates) after a step that
   * set some of them (a merge, its undo or redo: the merge plan's stage 8):
   * the problems of `problems` whose game is not the one the page knows the
   * engine holds or will hold, now known as the engine's, any game of theirs
   * waiting dropped (the engine's game stands), and taken out of the round
   * under way: a flush that gave up before the step leaves the rest of its
   * round to go after it, which must not send the page's old game over the
   * one the step set (the engine takes it: its revision is still in range).
   * The others keep what waits.
   */
  reread(games: ReadonlyMap<string, PlayGame>, problems: readonly string[]): string[] {
    const changed: string[] = [];
    for (const problem of problems) {
      const game = games.get(problem) ?? null;
      const held = this.sending.has(problem)
        ? (this.sending.get(problem) ?? null)
        : (this.known.get(problem) ?? null);
      if (sameGame(held, game)) {
        continue;
      }
      changed.push(problem);
      this.known.set(problem, game);
      this.waiting.delete(problem);
      // (one in flight now was sent before the step, which the engine sets
      // after it; its answer must not make it the known game)
      this.sending.delete(problem);
    }
    if (this.waiting.size === 0) {
      this.cancel();
    }
    return changed;
  }

  /** Games are waiting or being sent. */
  get busy(): boolean {
    return this.waiting.size > 0 || this.inFlight !== null;
  }

  /** A problem's game changed (null: it has none now): sent soon, unless the engine holds it already. */
  change(problem: string, game: PlayGame | null): void {
    if (this.refused.has(problem)) {
      return;
    }
    // what the engine holds once the sends under way land: a game the page
    // went back to while another is in flight is sent after it
    const held = this.sending.has(problem)
      ? (this.sending.get(problem) ?? null)
      : (this.known.get(problem) ?? null);
    if (sameGame(held, game)) {
      // back to what the engine holds (or will): nothing to send
      this.waiting.delete(problem);
      if (this.waiting.size === 0) {
        this.cancel();
      }
      return;
    }
    const now = this.clock.now();
    if (this.waiting.size === 0) {
      this.oldest = now;
    }
    this.waiting.set(problem, game);
    this.cancel();
    const at = Math.min(now + AFTER_MS, this.oldest + EVERY_MS);
    this.timer = this.clock.setTimeout(
      () => {
        this.timer = null;
        void this.round();
      },
      Math.max(0, at - now),
    );
  }

  /** Sends what waits now and resolves once the engine answered (never rejects). */
  async flush(): Promise<void> {
    this.cancel();
    // a round in flight, then the games that came meanwhile; bounded by the
    // problems (each round empties `waiting` of what it took)
    for (let i = 0; i < 100 && this.busy; i++) {
      await this.round();
    }
  }

  private cancel(): void {
    if (this.timer !== null) {
      this.clock.clearTimeout(this.timer);
      this.timer = null;
    }
  }

  // one call in flight: a round started while one runs waits for it, then sends what waits
  private round(): Promise<void> {
    const before = this.inFlight;
    if (before !== null) {
      return before.then(() => this.inFlight ?? this.round());
    }
    if (this.waiting.size === 0) {
      return Promise.resolve();
    }
    const epoch = this.epoch;
    const run = (async () => {
      // the games waiting when the round began; later changes wait for their own time
      const batch = [...this.waiting];
      this.waiting.clear();
      // this round's own map: a reset gives the next round another
      const sending = new Map(batch);
      this.sending = sending;
      for (const [problem, game] of batch) {
        if (epoch !== this.epoch) {
          return;
        }
        if (!sending.has(problem)) {
          // read again from the engine since the round began (reread): the engine's stands
          continue;
        }
        if (this.waiting.has(problem)) {
          // a newer game of this problem came while the round ran: it goes instead
          sending.delete(problem);
          continue;
        }
        const revision = this.link.revision();
        if (revision === null) {
          sending.delete(problem);
          continue;
        }
        try {
          await this.link.send(problem, revision, game);
          if (epoch === this.epoch && sending.has(problem)) {
            this.known.set(problem, game);
          }
        } catch (e) {
          if (epoch !== this.epoch) {
            return;
          }
          this.refusedWith(problem, e);
        } finally {
          sending.delete(problem);
        }
      }
    })();
    this.inFlight = run.finally(() => {
      this.inFlight = null;
    });
    return this.inFlight;
  }

  private refusedWith(problem: string, e: unknown): void {
    if (isEngineError(e, 'invalid_state') || isEngineError(e, 'not_found')) {
      // another document, or the problem removed meanwhile: dropped
      return;
    }
    if (isEngineError(e, 'invalid_argument')) {
      this.refused.add(problem);
      this.waiting.delete(problem);
      this.link.tooLong(problem);
      return;
    }
    if (isEngineError(e, 'disconnected')) {
      // the engine went with its document: nothing to send it to; the page
      // keeps its games for the rescue copy reopened (workspace.ts)
      return;
    }
    this.link.failed(e);
  }
}
