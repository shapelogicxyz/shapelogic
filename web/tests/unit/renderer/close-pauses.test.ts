// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pauses a close makes before the window or the puzzle goes
// (shell/close-pauses.ts; SLIDE-PAUSE-KEEP-WORK-PLAN D.7, D.8 and Audit
// D's fixes), with a fake window: Close Now and New or Open pausing every
// run through pauseAll in their verb's words, a window's close telling the
// main process it waits once the Saving dialog shows; a close's Save
// written only once the runs have ended, given up on a refusal, on 15 s
// with no work told and with the document gone; and an OS shutdown making
// a close that waits for the end of the move Close Now, pausing every run
// and closing the window whatever comes of it, never waiting on a call
// the engine does not answer.

import { afterEach, describe, expect, it, vi } from 'vitest';

import {
  closeForShutdown,
  pauseBeforeClosing,
  pauseBeforeSave,
  savingShown,
  SOLVES_HUNG,
} from '../../../src/renderer/shell/close-pauses.ts';
import type { ClosePausesHost } from '../../../src/renderer/shell/close-pauses.ts';
import type { SavingAsk, SavingEnd } from '../../../src/renderer/solver/saving-wait.ts';

/** The window as a close's pauses see it: what it was asked, in order. */
function host(
  end: SavingEnd | 'gone' | Error | Promise<SavingEnd | 'gone'> = 'ended',
  o: { running?: boolean; runs?: boolean; waiting?: { now(): Promise<void> } | null } = {},
): { h: ClosePausesHost; log: string[]; asks: SavingAsk[] } {
  const log: string[] = [];
  const asks: SavingAsk[] = [];
  const h: ClosePausesHost = {
    running: o.running ?? true,
    runsUnderWay: () => o.runs ?? true,
    pauseAll: (saving) => {
      asks.push(saving);
      log.push('pauseAll');
      return end instanceof Error ? Promise.reject(end) : Promise.resolve(end);
    },
    waiting: () => o.waiting ?? null,
    closeTaken: () => log.push('closeTaken'),
    closeWaits: () => log.push('closeWaits'),
    closeWindow: () => log.push('closeWindow'),
    errorText: (e) => (e instanceof Error ? `Pause: ${e.message}` : null),
  };
  return { h, log, asks };
}

afterEach(() => {
  vi.restoreAllMocks();
});

describe('Close Now and New or Open (pauseBeforeClosing)', () => {
  it('pauses every run in the verb’s words, a window’s close telling the main process it waits once the dialog shows', async () => {
    for (const verb of ['close', 'quit'] as const) {
      const { h, log, asks } = host();
      await pauseBeforeClosing(h, verb);
      expect(asks).toHaveLength(1);
      expect(asks[0]).toMatchObject({ verb, leaves: true });
      // the dialog shows: a quit goes on to the next window, no native question
      expect(log).toEqual(['pauseAll']);
      asks[0]?.shown?.();
      expect(log).toEqual(['pauseAll', 'closeWaits']);
    }
    // the puzzle's close waits for the runs' end, and tells the main process nothing
    const { h, asks } = host();
    await pauseBeforeClosing(h, 'replace');
    expect(asks).toEqual([{ verb: 'replace', leaves: false }]);
    expect(savingShown(h, 'replace')).toEqual({});
  });

  it('pauses nothing with no run under way or no engine, and lets the window go after a refusal', async () => {
    const idle = host('ended', { runs: false });
    await pauseBeforeClosing(idle.h, 'close');
    const dead = host('ended', { running: false });
    await pauseBeforeClosing(dead.h, 'close');
    expect([idle.asks, dead.asks]).toEqual([[], []]);
    const error = vi.spyOn(console, 'error').mockImplementation(() => undefined);
    const refused = host(new Error('disk on fire'));
    await expect(pauseBeforeClosing(refused.h, 'quit')).resolves.toBeUndefined();
    expect(error).toHaveBeenCalledOnce();
  });
});

describe('a close’s Save (pauseBeforeSave)', () => {
  it('writes once the runs have ended, waiting for them (no Now), the dialog telling a window’s close waits', async () => {
    const { h, log, asks } = host('ended');
    expect(await pauseBeforeSave(h, 'close')).toEqual({ write: true });
    expect(asks[0]).toMatchObject({ verb: 'close', leaves: false });
    asks[0]?.shown?.();
    expect(log).toEqual(['pauseAll', 'closeWaits']);
    // nothing under way: written at once
    const idle = host('ended', { runs: false });
    expect(await pauseBeforeSave(idle.h, 'quit')).toEqual({ write: true });
    expect(idle.asks).toEqual([]);
  });

  it('gives the close up after 15 s with no work told, on a refusal, and with the document gone', async () => {
    // (Audit D's M8: the rule is to wait as long as a run tells work, and
    // give up after 15 s of silence; the solves are carried on, nothing lost)
    expect(await pauseBeforeSave(host('hung').h, 'close')).toEqual({
      write: false,
      why: SOLVES_HUNG,
    });
    expect(await pauseBeforeSave(host(new Error('disk on fire')).h, 'quit')).toEqual({
      write: false,
      why: 'Pause: disk on fire',
    });
    expect(await pauseBeforeSave(host('gone').h, 'replace')).toEqual({ write: false, why: null });
  });
});

describe('an OS shutdown (closeForShutdown)', () => {
  it('takes it, makes a close that waits for the end of the move Close Now, pauses every run in a quit’s words, then closes the window', async () => {
    const now = vi.fn(() => Promise.resolve());
    const { h, log, asks } = host('ended', { waiting: { now } });
    await closeForShutdown(h);
    expect(now).toHaveBeenCalledOnce();
    expect(asks).toEqual([{ verb: 'quit', leaves: true }]);
    expect(log).toEqual(['closeTaken', 'pauseAll', 'closeWindow']);
  });

  it('closes the window whatever the pauses come to: hung, refused, nothing to pause', async () => {
    for (const end of ['hung', 'dropped', 'gone'] as const) {
      const { h, log } = host(end);
      await closeForShutdown(h);
      expect(log).toEqual(['closeTaken', 'pauseAll', 'closeWindow']);
    }
    const error = vi.spyOn(console, 'error').mockImplementation(() => undefined);
    const refused = host(new Error('disk on fire'));
    await closeForShutdown(refused.h);
    expect(refused.log).toEqual(['closeTaken', 'pauseAll', 'closeWindow']);
    expect(error).toHaveBeenCalledOnce();
    const idle = host('ended', { runs: false });
    await closeForShutdown(idle.h);
    expect(idle.log).toEqual(['closeTaken', 'closeWindow']);
  });

  it('does not wait on the waiting close’s own pauses, which an engine that hangs never answers (Audit D’s S2)', async () => {
    const error = vi.spyOn(console, 'error').mockImplementation(() => undefined);
    // Close Now's calls of the close that waits: never answered
    const now = vi.fn(() => new Promise<void>(() => undefined));
    const { h, log } = host('hung', { waiting: { now } });
    await closeForShutdown(h);
    expect(now).toHaveBeenCalledOnce();
    expect(log).toEqual(['closeTaken', 'pauseAll', 'closeWindow']);
    // and one that is refused is only logged
    const refusing = host('ended', {
      waiting: { now: () => Promise.reject(new Error('gone')) },
    });
    await closeForShutdown(refusing.h);
    await Promise.resolve();
    expect(refusing.log).toEqual(['closeTaken', 'pauseAll', 'closeWindow']);
    expect(error).toHaveBeenCalledOnce();
  });
});
