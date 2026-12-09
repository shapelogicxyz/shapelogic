// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Play tab's games sent to the engine (play/game-sender.ts) on a clock
// of the test's own: a burst of changes is one call, 250 ms after the
// last; a playback sends at least once a second; one call in flight, the
// newest game sent after it; a gesture's moves made at once are one send;
// flush() resolves after the engine's answer; refusals (another document,
// a problem removed) dropped, a game too long told once and not sent
// again; a new document drops what waits; a game the engine holds already
// is not sent, but one the page goes back to while another is in flight is;
// the games a merge set (or its undo or redo) read again are the engine's,
// the others keep what the page played since.

import { describe, expect, it } from 'vitest';

import type { PlayGame } from '../../../src/engine/api.generated.ts';
import { EngineError } from '../../../src/engine/errors.ts';
import {
  AFTER_MS,
  EVERY_MS,
  GameSender,
  sameGame,
} from '../../../src/renderer/play/game-sender.ts';
import type { SenderClock } from '../../../src/renderer/play/game-sender.ts';

class Clock implements SenderClock {
  t = 0;
  private timers: { at: number; f: () => void; id: number }[] = [];
  private ids = 0;
  now(): number {
    return this.t;
  }
  setTimeout(f: () => void, ms: number): unknown {
    const id = ++this.ids;
    this.timers.push({ at: this.t + ms, f, id });
    return id;
  }
  clearTimeout(t: unknown): void {
    this.timers = this.timers.filter((x) => x.id !== t);
  }
  /** Moves the clock on, running the timers due on the way. */
  advance(ms: number): void {
    const end = this.t + ms;
    for (;;) {
      this.timers.sort((a, b) => a.at - b.at);
      const next = this.timers[0];
      if (next === undefined || next.at > end) {
        break;
      }
      this.timers.shift();
      this.t = next.at;
      next.f();
    }
    this.t = end;
  }
}

interface Sent {
  problem: string;
  revision: number;
  game: PlayGame | null;
  resolve(): void;
  reject(e: unknown): void;
}

function setup(): {
  clock: Clock;
  sender: GameSender;
  sent: Sent[];
  told: string[];
  failed: unknown[];
  link: { revision: number | null };
} {
  const clock = new Clock();
  const sent: Sent[] = [];
  const told: string[] = [];
  const failed: unknown[] = [];
  const link = { revision: 7 as number | null };
  const sender = new GameSender(
    {
      send: (problem, revision, game) =>
        new Promise<void>((resolve, reject) => {
          sent.push({ problem, revision, game, resolve, reject });
        }),
      revision: () => link.revision,
      tooLong: (p) => told.push(p),
      failed: (e) => failed.push(e),
    },
    clock,
  );
  return { clock, sender, sent, told, failed, link };
}

const game = (moves: number, at = moves): PlayGame => ({
  text: `{"moves":${String(moves)}}`,
  moves,
  at,
});

// lets the promise chains run
const settle = async (): Promise<void> => {
  for (let i = 0; i < 10; i++) {
    await Promise.resolve();
  }
};

describe('the Play tab sending its games', () => {
  it('sends 50 changes made within 250 ms as one call, 250 ms after the last', async () => {
    const { clock, sender, sent } = setup();
    for (let i = 1; i <= 50; i++) {
      sender.change('p1', game(i));
      clock.advance(4);
    }
    expect(sent).toHaveLength(0);
    clock.advance(AFTER_MS - 5);
    expect(sent).toHaveLength(0);
    clock.advance(1);
    expect(sent).toHaveLength(1);
    expect(sent[0]).toMatchObject({ problem: 'p1', revision: 7, game: game(50) });
    sent[0]?.resolve();
    await settle();
    expect(sender.busy).toBe(false);
  });

  it('sends at least once a second while changes go on (a playback)', async () => {
    const { clock, sender, sent } = setup();
    const times: number[] = [];
    // a step every 160 ms for 4.8 s: never 250 ms quiet
    for (let i = 1; i <= 30; i++) {
      sender.change('p1', game(30, i));
      clock.advance(160);
      for (const s of sent.splice(0)) {
        times.push(clock.now());
        s.resolve();
        await settle();
      }
    }
    expect(times.length).toBeGreaterThanOrEqual(4);
    // the first a second after the first change at most, then a second apart at most
    expect(times[0]).toBeLessThanOrEqual(EVERY_MS + 160);
    for (let i = 1; i < times.length; i++) {
      expect((times[i] ?? 0) - (times[i - 1] ?? 0)).toBeLessThanOrEqual(EVERY_MS + 160);
    }
  });

  it('keeps one call in flight and sends the newest game after it', async () => {
    const { clock, sender, sent } = setup();
    sender.change('p1', game(1));
    clock.advance(AFTER_MS);
    expect(sent).toHaveLength(1);
    // more changes while the call is out
    sender.change('p1', game(2));
    sender.change('p1', game(3));
    clock.advance(AFTER_MS);
    await settle();
    expect(sent).toHaveLength(1);
    sent[0]?.resolve();
    await settle();
    expect(sent).toHaveLength(2);
    expect(sent[1]?.game).toEqual(game(3));
    sent[1]?.resolve();
    await settle();
    expect(sender.busy).toBe(false);
  });

  it('sends a gesture that adds k moves at once (a push of a row) as one game with all of them', () => {
    const { clock, sender, sent } = setup();
    sender.change('p1', game(2));
    // the push of a row: three moves made in one change of the game
    sender.change('p1', game(5));
    clock.advance(AFTER_MS);
    expect(sent).toHaveLength(1);
    expect(sent[0]?.game).toMatchObject({ moves: 5, at: 5 });
  });

  it('keeps each problem its own slot: a switch drops none', async () => {
    const { clock, sender, sent } = setup();
    sender.change('p1', game(3));
    sender.change('p2', game(4));
    clock.advance(AFTER_MS);
    expect(sent.map((s) => s.problem)).toEqual(['p1']);
    sent[0]?.resolve();
    await settle();
    expect(sent.map((s) => s.problem)).toEqual(['p1', 'p2']);
    sent[1]?.resolve();
  });

  it('resolves flush() only after the engine answered, sending what waits at once', async () => {
    const { sender, sent } = setup();
    sender.change('p1', game(2));
    let done = false;
    const f = sender.flush().then(() => {
      done = true;
    });
    await settle();
    expect(sent).toHaveLength(1);
    expect(done).toBe(false);
    sent[0]?.resolve();
    await f;
    expect(done).toBe(true);
    // nothing waits: at once
    await sender.flush();
    expect(sent).toHaveLength(1);
  });

  it('flush() waits for a call in flight and then sends the change that came during it', async () => {
    const { clock, sender, sent } = setup();
    sender.change('p1', game(1));
    clock.advance(AFTER_MS);
    sender.change('p1', game(2));
    const f = sender.flush();
    await settle();
    expect(sent).toHaveLength(1);
    sent[0]?.resolve();
    await settle();
    expect(sent[1]?.game).toEqual(game(2));
    sent[1]?.resolve();
    await f;
    expect(sender.busy).toBe(false);
  });

  it('drops a game refused for another document or a problem removed', async () => {
    const { sender, sent, failed } = setup();
    sender.change('p1', game(1));
    sender.change('p2', game(1));
    const f = sender.flush();
    await settle();
    sent[0]?.reject(new EngineError(-32001, 'invalid_state', 'another document'));
    await settle();
    sent[1]?.reject(new EngineError(-32002, 'not_found', 'no such problem'));
    await f;
    expect(failed).toEqual([]);
    expect(sender.busy).toBe(false);
    // not taken as held: the same game again is sent again
    sender.change('p1', game(1));
    void sender.flush();
    await settle();
    expect(sent).toHaveLength(3);
  });

  it('tells a game too long once, and sends that problem no more', async () => {
    const { clock, sender, sent, told } = setup();
    sender.change('p1', game(9));
    const f = sender.flush();
    await settle();
    sent[0]?.reject(new EngineError(-32602, 'invalid_argument', 'too long'));
    await f;
    expect(told).toEqual(['p1']);
    sender.change('p1', game(10));
    clock.advance(EVERY_MS);
    await sender.flush();
    expect(sent).toHaveLength(1);
    expect(told).toEqual(['p1']);
  });

  it('drops what waits when another document opens', async () => {
    const { clock, sender, sent } = setup();
    sender.change('p1', game(1));
    sender.reset();
    clock.advance(EVERY_MS);
    await sender.flush();
    expect(sent).toHaveLength(0);
    // and a round under way for the old document stops after its call
    sender.change('p1', game(1));
    sender.change('p2', game(1));
    clock.advance(AFTER_MS);
    expect(sent).toHaveLength(1);
    sender.reset();
    sent[0]?.resolve();
    await settle();
    expect(sent).toHaveLength(1);
  });

  it('sends nothing for a game the engine holds already, or no game where it holds none', async () => {
    const { clock, sender, sent } = setup();
    sender.reset(new Map([['p1', game(3, 1)]]));
    sender.change('p1', game(3, 1));
    sender.change('p2', null);
    clock.advance(EVERY_MS);
    await sender.flush();
    expect(sent).toHaveLength(0);
    // a change and back before it went: nothing
    sender.change('p1', game(3, 2));
    sender.change('p1', game(3, 1));
    clock.advance(EVERY_MS);
    expect(sent).toHaveLength(0);
    // read after the reset (document.playStates): known, unless the page changed it meanwhile
    sender.know('p3', game(2));
    sender.change('p3', game(2));
    clock.advance(EVERY_MS);
    expect(sent).toHaveLength(0);
    sender.change('p4', game(1));
    sender.know('p4', game(5));
    clock.advance(AFTER_MS);
    expect(sent.map((s) => s.game)).toEqual([game(1)]);
  });

  it('sends the game the engine held again when the page goes back to it while another is in flight', async () => {
    const { clock, sender, sent } = setup();
    // the engine holds G1; G2 goes out, and before its answer the page is back at G1
    sender.reset(new Map([['p1', game(34)]]));
    sender.change('p1', game(0));
    clock.advance(AFTER_MS);
    expect(sent.map((s) => s.game)).toEqual([game(0)]);
    sender.change('p1', game(34));
    expect(sender.busy).toBe(true);
    sent[0]?.resolve();
    await settle();
    clock.advance(AFTER_MS);
    const f = sender.flush();
    await settle();
    // G1 follows G2, so the engine ends with the page's game
    expect(sent.map((s) => s.game)).toEqual([game(0), game(34)]);
    sent[1]?.resolve();
    await f;
    expect(sender.busy).toBe(false);
    // the same for a game of the round not sent yet (behind another problem's)
    sender.change('p2', game(1));
    sender.change('p1', game(2));
    clock.advance(AFTER_MS);
    expect(sent.map((s) => s.problem)).toEqual(['p1', 'p1', 'p2']);
    // p1's game 2 waits in the round; the page goes back to the 34 the engine holds
    sender.change('p1', game(34));
    sent[2]?.resolve();
    await settle();
    clock.advance(AFTER_MS);
    await settle();
    // game 2 is never sent; 34 goes again (the engine ends with the page's game)
    expect(sent.slice(3).map((s) => s.game)).toEqual([game(34)]);
    sent[3]?.resolve();
    await sender.flush();
    expect(sender.busy).toBe(false);
  });

  it('takes the games a merge set, its undo or redo, and keeps the games played since of the others', async () => {
    const { clock, sender, sent } = setup();
    // the engine holds p1's 2 moves (the file's) and p2's 5 (the page sent them)
    sender.reset(new Map([['p1', game(2)]]));
    sender.change('p2', game(5));
    clock.advance(AFTER_MS);
    sent[0]?.resolve();
    await sender.flush();
    // played since on p2 and p3, waiting to be sent
    sender.change('p2', game(6));
    sender.change('p3', game(1));
    // a merge set p1's game and gave p4 one; p2's and p3's it left as they were
    const engine = new Map([
      ['p1', game(9)],
      ['p2', game(5)],
      ['p4', game(3)],
    ]);
    expect(sender.reread(engine, ['p1', 'p2', 'p3', 'p4'])).toEqual(['p1', 'p4']);
    // the merged games are the engine's: the page showing them sends nothing
    sender.change('p1', game(9));
    sender.change('p4', game(3));
    clock.advance(AFTER_MS);
    // the games played since go as they would have (the engine's of those
    // did not change), one call at a time
    expect(sent.slice(1).map((x) => [x.problem, x.game])).toEqual([['p2', game(6)]]);
    sent[1]?.resolve();
    await settle();
    expect(sent.slice(2).map((x) => [x.problem, x.game])).toEqual([['p3', game(1)]]);
    sent[2]?.resolve();
    await sender.flush();
    // the merge undone: p1's game back to the file's, p4's gone; a game
    // waiting for p1 then is dropped (the engine's game stands)
    sender.change('p1', game(10));
    const undone = new Map([
      ['p1', game(2)],
      ['p2', game(6)],
      ['p3', game(1)],
    ]);
    expect(sender.reread(undone, ['p1', 'p2', 'p3', 'p4'])).toEqual(['p1', 'p4']);
    expect(sender.busy).toBe(false);
    clock.advance(AFTER_MS);
    expect(sent).toHaveLength(3);
    // nothing changed: nothing taken
    expect(sender.reread(undone, ['p1', 'p2', 'p3', 'p4'])).toEqual([]);
    // what the page plays from there is sent against the engine's game
    sender.change('p4', game(1));
    clock.advance(AFTER_MS);
    expect(sent.slice(3).map((x) => [x.problem, x.game])).toEqual([['p4', game(1)]]);
  });

  it('sends none without a document', async () => {
    const { sender, sent, link } = setup();
    link.revision = null;
    sender.change('p1', game(1));
    await sender.flush();
    expect(sent).toHaveLength(0);
  });

  it('compares games by text, count and move shown', () => {
    expect(sameGame(null, null)).toBe(true);
    expect(sameGame(game(1), null)).toBe(false);
    expect(sameGame(game(2, 1), game(2, 1))).toBe(true);
    expect(sameGame(game(2, 1), game(2, 2))).toBe(false);
    expect(sameGame(game(2), { ...game(2), text: 'x' })).toBe(false);
  });
});
