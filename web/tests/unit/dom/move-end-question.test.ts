// SPDX-License-Identifier: GPL-3.0-or-later
//
// The dialog runner of the Pause question (solver/move-end-question.ts):
// the question's words and buttons shown as move-end-text.ts makes them
// (the paragraphs escaped, the default and the danger kept), the button
// pressed answered as its choice, Esc as the choice that does nothing
// (Cancel; Keep Waiting while a pause waits), no question where Pause
// pauses at once, both questions closed when their run ends, and the
// question a close asks while a close waits, a dialog of its own. (In
// tests/unit/dom: it imports renderer code that names the DOM's types, so
// tsconfig.e2e.json checks it, not tsconfig.node.json.)

import { beforeEach, describe, expect, it, vi } from 'vitest';

import type { DialogOptions } from '../../../src/renderer/shell/dialog.ts';
import type { MoveEndSolve } from '../../../src/renderer/solver/move-end-text.ts';

const opened: DialogOptions[] = [];
const closed: string[] = [];
let answer: string | null = null;

vi.mock('../../../src/renderer/shell/dialog.ts', () => ({
  openDialog: (o: DialogOptions) => {
    opened.push(o);
    return Promise.resolve(answer);
  },
  closeDialog: (id: string) => {
    closed.push(id);
  },
}));

const {
  askClosePending,
  askMoveEnd,
  askPending,
  closeMoveEndQuestion,
  MOVE_END_CLOSE_WAIT_DIALOG,
  MOVE_END_DIALOG,
  MOVE_END_WAIT_DIALOG,
} = await import('../../../src/renderer/solver/move-end-question.ts');

const MIN = 60_000;

/** Board <1>, move 179, 1 h 32 min into its expansion, about 24 min left. */
const solve = (lostMs = 92 * MIN): MoveEndSolve => ({
  name: 'Board <1>',
  family: 'sliding',
  move: {
    level: 179,
    made: false,
    runningMs: lostMs,
    cut: true,
    lostMs,
    kept: null,
    leftMs: 24 * MIN,
    leftFrom: 'progress',
    done: 500,
    total: 1000,
    part: 1,
    parts: 1,
  },
  canWait: true,
  phase: null,
  depth: 178,
  solutions: 0,
});

beforeEach(() => {
  opened.length = 0;
  closed.length = 0;
  answer = null;
});

describe('the Pause question', () => {
  it('shows the question and answers the button pressed', async () => {
    answer = 'atEnd';
    expect(await askMoveEnd('pause', [solve()])).toBe('atEnd');
    const o = opened[0];
    expect(o?.id).toBe(MOVE_END_DIALOG);
    expect(o?.title).toBe('Pause Now or at the End of the Move?');
    expect(o?.body.startsWith('<p>The search is on move 179, which has run for 1 h 32 min.')).toBe(
      true,
    );
    expect(o?.buttons.map((b) => [b.key, b.label, b.kind, b.default])).toEqual([
      ['cancel', 'Cancel', undefined, undefined],
      ['now', 'Pause Now', 'danger', undefined],
      ['atEnd', 'Pause at End of Move', 'pri', true],
    ]);
    expect(o?.buttons.every((b) => (b.tip ?? '') !== '')).toBe(true);
    answer = 'now';
    expect(await askMoveEnd('pause', [solve()])).toBe('now');
  });

  it('answers Cancel to Esc, a click beside it or its closing', async () => {
    answer = null;
    expect(await askMoveEnd('pause', [solve()])).toBe('cancel');
    answer = 'somethingElse';
    expect(await askMoveEnd('pause', [solve()])).toBe('cancel');
  });

  it('asks nothing where Pause pauses at once', async () => {
    expect(await askMoveEnd('pause', [solve(30_000)])).toBeNull();
    expect(opened).toEqual([]);
    // the page parameter asks whatever would be lost
    answer = 'cancel';
    expect(await askMoveEnd('pause', [solve(30_000)], 0)).toBe('cancel');
  });

  it('escapes the words', async () => {
    await askMoveEnd('close', [solve()]);
    expect(opened[0]?.body).toContain('Board &lt;1&gt;');
    expect(opened[0]?.body).not.toContain('<1>');
  });
});

describe('while a pause waits', () => {
  it('asks Keep Waiting, Pause Now or Keep Searching; Esc keeps waiting', async () => {
    answer = 'takeBack';
    expect(await askPending('pause', solve())).toBe('takeBack');
    const o = opened[0];
    expect(o?.id).toBe(MOVE_END_WAIT_DIALOG);
    expect(o?.title).toBe('Pause Waiting for the End of Move 179');
    expect(o?.buttons.find((b) => b.default === true)?.key).toBe('keepWaiting');
    answer = null;
    expect(await askPending('pause', solve())).toBe('keepWaiting');
  });

  it('closes both questions when their run ends', () => {
    closeMoveEndQuestion();
    expect(closed).toEqual([MOVE_END_DIALOG, MOVE_END_WAIT_DIALOG]);
  });
});

describe('while a close waits', () => {
  it('asks Keep Waiting, Close Now or Don’t Close in a dialog of its own; Esc keeps waiting', async () => {
    answer = 'now';
    expect(await askClosePending('close', solve())).toBe('now');
    const o = opened[0];
    expect(o?.id).toBe(MOVE_END_CLOSE_WAIT_DIALOG);
    expect(o?.id).not.toBe(MOVE_END_WAIT_DIALOG);
    expect(o?.title).toBe('Close Waiting for the End of Move 179');
    expect(o?.buttons.map((b) => b.label)).toEqual(['Don’t Close', 'Close Now', 'Keep Waiting']);
    expect(o?.buttons.find((b) => b.default === true)?.key).toBe('keepWaiting');
    answer = null;
    expect(await askClosePending('quit', solve())).toBe('keepWaiting');
    expect(opened[1]?.buttons.map((b) => b.label)).toEqual([
      'Don’t Quit',
      'Quit Now',
      'Keep Waiting',
    ]);
  });
});
