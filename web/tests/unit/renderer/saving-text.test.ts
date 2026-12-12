// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Saving dialog's words and timer (solver/saving-text.ts;
// SLIDE-PAUSE-KEEP-WORK-PLAN D.7): the title by the moves written, the
// time left counted down and its words, the buttons by verb and by whether
// the window may go, the estimate from the engine's slideStop (the first
// rates, then each run's own), when the dialog shows, and the hang guard.

import { describe, expect, it } from 'vitest';

import type { SolveProgress } from '../../../src/engine/api.generated.ts';
import {
  clockText,
  FLUSH_BYTES_PER_S,
  SAVE_BYTES_PER_S,
  SAVING_HANG_MS,
  SAVING_SHOW_MS,
  savingButtons,
  savingLine,
  savingTitle,
  SavingWatch,
  stopLeftMs,
} from '../../../src/renderer/solver/saving-text.ts';

type Stop = NonNullable<SolveProgress['slideStop']>;

/** A stop's progress: the fields given, the rest as a stop that writes nothing yet. */
function stop(o: Partial<Stop> = {}): Stop {
  return {
    saving: false,
    doneBytes: 0,
    totalBytes: 0,
    flushing: false,
    flushDoneBytes: 0,
    flushTotalBytes: 0,
    move: null,
    dropped: false,
    ...o,
  };
}

/** A run's progress as it stops: its stop, and `searched` for work that is no writing. */
function progress(s: Stop | null, searched = 1000): SolveProgress {
  return {
    stage: 'stopping',
    elapsedMs: 0,
    searched,
    slideStop: s,
  } as SolveProgress;
}

describe('the Saving dialog’s words', () => {
  it('name the moves whose work is written, or the searches', () => {
    expect(savingTitle([179], 1)).toBe('Saving move 179’s work to disk');
    expect(savingTitle([1234], 2)).toBe('Saving move 1,234’s work to disk');
    expect(savingTitle([12, 179], 2)).toBe('Saving the work of moves 12 and 179 to disk');
    expect(savingTitle([3, 12, 179], 3)).toBe('Saving the work of moves 3, 12 and 179 to disk');
    expect(savingTitle([], 1)).toBe('Saving the search to disk');
    expect(savingTitle([], 2)).toBe('Saving the searches to disk');
  });

  it('count the time left down in minutes and seconds, rounded up', () => {
    expect(clockText(25_000)).toBe('0:25');
    expect(clockText(24_001)).toBe('0:25');
    expect(clockText(65_000)).toBe('1:05');
    expect(clockText(600_000)).toBe('10:00');
    expect(clockText(3_600_000)).toBe('1:00:00');
    expect(clockText(3_725_000)).toBe('1:02:05');
    expect(clockText(-5)).toBe('0:00');
    expect(savingLine(25_000)).toBe('About 0:25 left.');
    expect(savingLine(null)).toBe('Its time left is not known yet.');
    expect(savingLine(0)).toBe('Taking longer than estimated.');
  });

  it('offer Continue to Wait first, then the drop in the verb’s words', () => {
    const quit = savingButtons('quit', 1, true);
    expect(quit.map((b) => b.label)).toEqual(['Continue to Wait', 'Drop This Move and Quit Now']);
    expect(quit[0]?.default).toBe(true);
    expect(quit[1]?.kind).toBe('danger');
    expect(quit.map((b) => b.key)).toEqual(['wait', 'drop']);
    expect(savingButtons('close', 1, true).map((b) => b.label)).toEqual([
      'Continue to Wait',
      'Drop This Move and Close Now',
    ]);
    expect(savingButtons('quit', 2, true)[1]?.label).toBe('Drop These Moves and Quit Now');
    // no move to drop: the window may go at once, the engine finishing alone
    expect(savingButtons('quit', 0, true).map((b) => b.label)).toEqual([
      'Continue to Wait',
      'Quit Now',
    ]);
    // a Save after the pauses: the window waits for it whatever is dropped
    expect(savingButtons('close', 1, false).map((b) => b.label)).toEqual([
      'Continue to Wait',
      'Drop This Move',
    ]);
    expect(savingButtons('replace', 0, false).map((b) => b.label)).toEqual(['Continue to Wait']);
    for (const b of [...savingButtons('quit', 1, true), ...savingButtons('replace', 2, false)]) {
      expect(b.tip.length).toBeGreaterThan(0);
    }
  });
});

describe('the Saving dialog’s timer', () => {
  it('reckons a stop’s time left from its bytes left at the flush’s and the save’s rates', () => {
    expect(stopLeftMs(null)).toBe(null);
    // winding down: nothing written, no save known
    expect(stopLeftMs(stop())).toBe(null);
    // flushing 3 GB of 4, then a save of 750 MB
    expect(
      stopLeftMs(
        stop({ flushing: true, flushDoneBytes: 1e9, flushTotalBytes: 4e9, totalBytes: 750e6 }),
      ),
    ).toBeCloseTo((3e9 / FLUSH_BYTES_PER_S + 750e6 / SAVE_BYTES_PER_S) * 1000);
    // saving, at a rate of its own
    expect(stopLeftMs(stop({ saving: true, doneBytes: 1e8, totalBytes: 3e8 }), 1e9, 1e8)).toBe(
      2000,
    );
    // between the flush and the save
    expect(stopLeftMs(stop({ totalBytes: 75e6 }))).toBeCloseTo(1000);
  });

  it('shows the dialog when the writing will take more than 2 s, or has taken that long', () => {
    // a short save: not shown, until 2 s have gone by all the same
    const quick = new SavingWatch(0);
    quick.update([{ problem: 'p1', progress: progress(stop({ totalBytes: 75e6 })) }], 0);
    expect(quick.shows(0)).toBe(false);
    expect(quick.leftMs(0)).toBeCloseTo(1000);
    expect(quick.shows(SAVING_SHOW_MS - 1)).toBe(false);
    expect(quick.shows(SAVING_SHOW_MS)).toBe(true);
    // a long flush: shown at once
    const long = new SavingWatch(0);
    long.update(
      [
        {
          problem: 'p1',
          progress: progress(
            stop({ flushing: true, flushTotalBytes: 20e9, totalBytes: 1e9, move: 179 }),
          ),
        },
      ],
      100,
    );
    expect(long.shows(100)).toBe(true);
    expect(long.moves).toEqual([179]);
    expect(long.runCount).toBe(1);
  });

  it('counts down between two progresses, and measures each run’s own rates', () => {
    const w = new SavingWatch(0);
    const flushing = (done: number): SolveProgress =>
      progress(
        stop({
          flushing: true,
          flushDoneBytes: done,
          flushTotalBytes: 10e9,
          totalBytes: 0,
          move: 179,
        }),
      );
    w.update([{ problem: 'p1', progress: flushing(0) }], 0);
    // the first estimate: 10 GB at 1 GB a second
    expect(w.leftMs(0)).toBeCloseTo(10_000);
    expect(w.leftMs(4_000)).toBeCloseTo(6_000);
    // its own rate, 2 GB a second: 8 GB left take 4 s
    w.update([{ problem: 'p1', progress: flushing(2e9) }], 1_000);
    expect(w.leftMs(1_000)).toBeCloseTo(4_000);
    expect(w.leftMs(3_000)).toBeCloseTo(2_000);
    // run out: "Taking longer than estimated."
    expect(w.leftMs(9_000)).toBe(0);
    expect(savingLine(w.leftMs(9_000))).toBe('Taking longer than estimated.');
    // two runs: the longest, the moves of both
    w.update(
      [
        { problem: 'p1', progress: flushing(4e9) },
        {
          problem: 'p2',
          progress: progress(stop({ saving: true, doneBytes: 0, totalBytes: 30e9, move: 12 })),
        },
      ],
      2_000,
    );
    expect(w.leftMs(2_000)).toBeCloseTo((30e9 / SAVE_BYTES_PER_S) * 1000);
    expect(w.moves).toEqual([12, 179]);
    // no stop told (a stacking run): not known
    w.update([{ problem: 'p3', progress: progress(null) }], 3_000);
    expect(w.leftMs(3_000)).toBe(null);
    expect(w.moves).toEqual([]);
  });

  it('counts down while the dialog reads the same progress on every tick, and reckons again only on work told (Audit D’s M6)', () => {
    const w = new SavingWatch(0);
    // a save of 750 MB at the first estimate, 75 MB a second: 10 s
    const p = progress(stop({ saving: true, totalBytes: 750e6, move: 12 }));
    for (let t = 0; t <= 4000; t += 250) {
      // (saving-wait.ts reads every run's last progress on each tick)
      w.update([{ problem: 'p1', progress: { ...p, elapsedMs: t } }], t);
    }
    expect(w.leftMs(4000)).toBeCloseTo(6000);
    expect(savingLine(w.leftMs(4000))).toBe('About 0:06 left.');
    // run out with nothing told since: "Taking longer than estimated."
    w.update([{ problem: 'p1', progress: p }], 10_500);
    expect(savingLine(w.leftMs(10_500))).toBe('Taking longer than estimated.');
    // bytes told: reckoned again from them, at the run's own rate
    // (100 MB in 11 s), and counted down from then
    w.update(
      [
        {
          problem: 'p1',
          progress: progress(stop({ saving: true, doneBytes: 1e8, totalBytes: 750e6, move: 12 })),
        },
      ],
      11_000,
    );
    const left = (650e6 / (1e8 / 11)) * 1000;
    expect(w.leftMs(11_000)).toBeCloseTo(left);
    expect(w.leftMs(12_000)).toBeCloseTo(left - 1000);
    // the totals told later (the save's, once the flush has begun) reckon it again too
    const flush = progress(stop({ flushing: true, flushTotalBytes: 0, move: 12 }), 5);
    const v = new SavingWatch(0);
    v.update([{ problem: 'p1', progress: flush }], 0);
    expect(v.leftMs(0)).toBe(0);
    v.update(
      [
        {
          problem: 'p1',
          progress: progress(
            stop({ flushing: true, flushTotalBytes: 3e9, totalBytes: 75e6, move: 12 }),
            5,
          ),
        },
      ],
      500,
    );
    expect(v.leftMs(500)).toBeCloseTo(4000);
  });

  it('gives the wait up as hung once no run has told work for 15 s, its clock alone going on', () => {
    const w = new SavingWatch(0);
    const at = (done: number): SolveProgress =>
      progress(stop({ saving: true, doneBytes: done, totalBytes: 1e12, move: 179 }));
    w.update([{ problem: 'p1', progress: at(0) }], 0);
    expect(w.hung(SAVING_HANG_MS - 1)).toBe(false);
    w.update([{ problem: 'p1', progress: at(1e6) }], 10_000);
    expect(w.hung(SAVING_HANG_MS)).toBe(false);
    // the same bytes from then on
    for (let t = 11_000; t < 25_000; t += 1000) {
      w.update([{ problem: 'p1', progress: { ...at(1e6), elapsedMs: t } }], t);
    }
    expect(w.hung(10_000 + SAVING_HANG_MS - 1)).toBe(false);
    expect(w.hung(10_000 + SAVING_HANG_MS)).toBe(true);
    // a run that tells nothing at all is hung too
    const silent = new SavingWatch(0);
    silent.update([{ problem: 'p1', progress: null }], 5_000);
    expect(silent.hung(SAVING_HANG_MS)).toBe(true);
  });
});
