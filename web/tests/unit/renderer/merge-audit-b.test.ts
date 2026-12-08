// SPDX-License-Identifier: GPL-3.0-or-later
//
// Audit B of docs/PLAN_FINISHED/MERGE-PUZZLE-FILES-PLAN.md (stages 5 to 9):
// the defects found in the page's code, each a case that fails until it is
// fixed. B4 (stage 8): the games a merge's undo or redo set, read again
// while a round of sends is still under way (the flush before the step
// timed out), are overwritten by the rest of that round. B5 (stage 7, the
// audit's judgment): Select all on the All filter replaces this puzzle's
// version of every part that differs.

import { describe, expect, it } from 'vitest';

import type { MergeItem, MergePlan, PlayGame } from '../../../src/engine/api.generated.ts';
import { AFTER_MS, GameSender } from '../../../src/renderer/play/game-sender.ts';
import type { SenderClock } from '../../../src/renderer/play/game-sender.ts';
import { MergeTree } from '../../../src/renderer/shell/merge-tree.ts';

// ---- B4: GameSender.reread with a round in flight --------------------------------------------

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

const game = (moves: number): PlayGame => ({
  text: `{"moves":${String(moves)}}`,
  moves,
  at: moves,
});

const settle = async (): Promise<void> => {
  for (let i = 0; i < 10; i++) {
    await Promise.resolve();
  }
};

describe('audit B: the games a merge’s step set, read again while sends are under way', () => {
  it('B4: the rest of the round does not send the page’s old game over the engine’s', async () => {
    const clock = new Clock();
    const sent: { problem: string; game: PlayGame | null; resolve(): void }[] = [];
    const sender = new GameSender(
      {
        send: (problem, _revision, g) =>
          new Promise<void>((resolve) => {
            sent.push({ problem, game: g, resolve });
          }),
        revision: () => 7,
        tooLong: () => undefined,
        failed: () => undefined,
      },
      clock,
    );
    sender.reset(
      new Map([
        ['p1', game(1)],
        ['p2', game(1)],
      ]),
    );
    // played on two problems: one round, one send at a time
    sender.change('p1', game(2));
    sender.change('p2', game(2));
    clock.advance(AFTER_MS);
    expect(sent.map((s) => s.problem)).toEqual(['p1']);
    // Store.undoRedo's flush gave up (FLUSH_MS) with p2's send still to
    // come; the merge's step was undone, setting p2's game to 7 moves, and
    // the Play tab read the engine's games again: p2 takes the engine's
    expect(
      sender.reread(
        new Map([
          ['p1', game(2)],
          ['p2', game(7)],
        ]),
        ['p1', 'p2'],
      ),
    ).toEqual(['p2']);
    // p1's answer comes: the round must not go on to send p2's old game,
    // which the engine would take (its revision is still in range) over
    // the one the step set, while the page shows the step's
    sent[0]?.resolve();
    await settle();
    const sends = sent.map((s) => [s.problem, s.game]);
    // (any send that went answered, so the round ends)
    for (const s of sent.slice(1)) {
      s.resolve();
    }
    await sender.flush();
    expect(sends).toEqual([['p1', game(2)]]);
  });
});

// ---- B5: Select all on the All filter --------------------------------------------------------

function item(
  key: number,
  over: Partial<MergeItem> & Pick<MergeItem, 'section' | 'status'>,
): MergeItem {
  return {
    key,
    subject: `Item ${String(key)}`,
    detail: '',
    choices: [],
    choice: 'keepA',
    needs: [],
    warnings: [],
    ...over,
  };
}

const ADD: Pick<MergeItem, 'choices' | 'choice'> = { choices: ['add', 'skip'], choice: 'add' };

/** A shape only there, a shape renamed there, a problem's solutions and game that differ, the notes. */
function plan(): MergePlan {
  return {
    revision: 4,
    otherName: 'Bob.xmpuzzle',
    unrecognized: { a: { pieces: 0, text: '' }, b: { pieces: 0, text: '' } },
    items: [
      item(0, { section: 'shapes', status: 'onlyB', subject: 'Shape “Rook”', b: 's9', ...ADD }),
      item(1, {
        section: 'shapes',
        status: 'different',
        subject: 'Shape “Cage”',
        a: 's2',
        b: 's2',
        choices: ['keepA', 'takeB', 'keepBoth'],
      }),
      item(2, { section: 'problems', status: 'equal', subject: 'Problem “P2”', a: 'p6', b: 'p6' }),
      item(3, {
        section: 'solutions',
        status: 'different',
        parent: 2,
        subject: 'Problem “P2”',
        choices: ['union', 'keepA', 'takeB'],
        choice: 'union',
      }),
      item(4, {
        section: 'games',
        status: 'different',
        parent: 2,
        subject: 'Problem “P2”',
        choices: ['keepA', 'takeB'],
      }),
      item(5, {
        section: 'notes',
        status: 'different',
        subject: 'Notes',
        choices: ['keepA', 'takeB', 'join'],
      }),
    ],
  };
}

function chosen(t: MergeTree): Record<number, string> {
  return Object.fromEntries(t.choices().map((c) => [c.item, c.choice]));
}

describe('audit B: Select all', () => {
  // The plan, "Safety": nothing is lost by default; a takeB is the user's
  // pick for a part, listed under Replaces. Select all is what a user
  // presses to get back "everything" after Select none, or to make sure
  // nothing of the other file is left out; on the All filter it turns every
  // different item to "Take Bob.xmpuzzle’s": this puzzle's shapes replaced
  // (and the counts of its problems on them dropped), its game replaced,
  // its Solver settings and paused position replaced. Taking all that only
  // the other file has, uniting and joining replaces nothing; replacing is
  // left to the item's menu (or to Select all under the Different filter).
  it('B5: on the All filter replaces nothing of this puzzle', () => {
    const t = new MergeTree(plan());
    t.selectAll(false);
    t.selectAll(true);
    const c = chosen(t);
    expect(Object.entries(c).filter(([, v]) => v === 'takeB')).toEqual([]);
    expect(c).toMatchObject({ 0: 'add', 3: 'union' });
  });
});
