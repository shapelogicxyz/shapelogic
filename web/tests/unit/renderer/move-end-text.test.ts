// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words of the question Pause, close and quit ask while a solve runs
// (solver/move-end-text.ts; docs/PLAN_FINISHED/SLIDE-RESUME-PAUSE-PLAN.md,
// "The Pause question" and "The close and quit question"): when it is
// asked, its default, its words per verb, basis and phase, the short form,
// the question while a pause waits, the waiting line, the flash, the
// stopping lines, the banner while a close waits for the end of the
// move, and what a close given up after its Save failed says.

import { describe, expect, it } from 'vitest';

import type { SolveProgress } from '../../../src/engine/api.generated.ts';
import type { MoveEndSolve, SlideMove } from '../../../src/renderer/solver/move-end-text.ts';
import {
  ASK_AFTER_MS,
  askAfterParam,
  askWhen,
  closeGivenUpText,
  closeSolves,
  closeTakenBackFlash,
  closeWaitButtons,
  closeWaitLine,
  closeWaitsFlash,
  closingDoes,
  cutMove,
  defaultChoice,
  fullQuestion,
  leftSentence,
  moveEndQuestion,
  moveEndSolve,
  movePhase,
  pausedFlash,
  pauseStep,
  pauseWaits,
  pendingQuestion,
  pendingTip,
  shortQuestion,
  slideStopLine,
  stopLine,
  timeText,
  waitingLine,
  windowInsteadFlash,
} from '../../../src/renderer/solver/move-end-text.ts';

const MIN = 60_000;
const HOUR = 60 * MIN;

/** Move 179, 1 h 32 min into its expansion, about 24 min left from its progress. */
const move = (m: Partial<SlideMove> = {}): SlideMove => ({
  level: 179,
  made: false,
  runningMs: 92 * MIN,
  cut: true,
  lostMs: 92 * MIN,
  kept: null,
  leftMs: 24 * MIN,
  leftFrom: 'progress',
  done: 500,
  total: 1000,
  part: 1,
  parts: 1,
  ...m,
});

const sliding = (
  m: Partial<SlideMove> | null = {},
  s: Partial<MoveEndSolve> = {},
): MoveEndSolve => ({
  name: 'Problem 1',
  family: 'sliding',
  move: m === null ? null : move(m),
  canWait: true,
  phase: null,
  depth: 178,
  solutions: 0,
  ...s,
});

const assembly = (name = 'Problem 2', solutions = 1204): MoveEndSolve => ({
  name,
  family: 'brick',
  move: null,
  canWait: false,
  phase: null,
  depth: 0,
  solutions,
});

const stacking = (name = 'Problem 3'): MoveEndSolve => ({
  name,
  family: 'stacking',
  move: null,
  canWait: false,
  phase: null,
  depth: 0,
  solutions: 0,
});

/** A short sliding move: 40 s of work on move 12. */
const shortMove = (name = 'Problem 4'): MoveEndSolve =>
  sliding({ level: 12, runningMs: 40_000, lostMs: 40_000, leftMs: 30_000 }, { name, depth: 11 });

const text = (q: { paragraphs: string[] }): string => q.paragraphs.join('\n');

describe('times', () => {
  it('rounds as counterText does, never under a second, whole minutes above ten', () => {
    expect(timeText(0)).toBe('1 s');
    expect(timeText(40_000)).toBe('40 s');
    expect(timeText(4 * MIN + 12_000)).toBe('4 min 12 s');
    expect(timeText(10 * MIN + 29_000)).toBe('10 min');
    expect(timeText(24 * MIN + 31_000)).toBe('25 min');
    expect(timeText(92 * MIN + 20_000)).toBe('1 h 32 min');
  });
});

describe('when to ask', () => {
  it('asks Pause only for a sliding move losing more than a minute that can wait', () => {
    expect(askWhen('pause', [sliding()])).toBe('full');
    // at, under and over 60 s
    expect(askWhen('pause', [sliding({ lostMs: 60_000 })])).toBe('none');
    expect(askWhen('pause', [sliding({ lostMs: 59_000 })])).toBe('none');
    expect(askWhen('pause', [sliding({ lostMs: 60_001 })])).toBe('full');
    // nothing lost: the last merge, between two moves
    expect(askWhen('pause', [sliding({ cut: false, lostMs: 0 })])).toBe('none');
    expect(askWhen('pause', [sliding({ cut: false, lostMs: 0, made: true, part: 0 })])).toBe(
      'none',
    );
    // no move under way, cannot wait, not sliding
    expect(askWhen('pause', [sliding(null)])).toBe('none');
    expect(askWhen('pause', [sliding({}, { canWait: false })])).toBe('none');
    expect(askWhen('pause', [assembly()])).toBe('none');
    expect(askWhen('pause', [stacking()])).toBe('none');
    expect(moveEndQuestion('pause', [shortMove()])).toBeNull();
    // the page parameter replaces the minute
    expect(askWhen('pause', [shortMove()], 0)).toBe('full');
    expect(askWhen('pause', [sliding({ lostMs: 59_000 })], 30_000)).toBe('full');
  });

  it('never skips close and quit while any solve runs: full or short for every mix', () => {
    const kinds = [
      assembly(),
      stacking(),
      shortMove(),
      sliding({}, { name: 'Problem 5' }),
      sliding({ cut: false, lostMs: 0 }, { name: 'Problem 6' }),
      sliding({}, { name: 'Problem 7', canWait: false }),
      sliding(null, { name: 'Problem 8' }),
    ];
    // every non-empty subset
    for (let mask = 1; mask < 1 << kinds.length; mask++) {
      const mix = kinds.filter((_, i) => (mask & (1 << i)) !== 0);
      const longOne = mix.some((s) => s.name === 'Problem 5');
      for (const verb of ['close', 'quit', 'replace'] as const) {
        expect(askWhen(verb, mix)).toBe(longOne ? 'full' : 'short');
        const q = moveEndQuestion(verb, mix);
        expect(q).not.toBeNull();
        for (const s of mix) {
          expect(text(q ?? { paragraphs: [] })).toContain(s.name);
        }
      }
    }
    expect(askWhen('close', [])).toBe('none');
    expect(moveEndQuestion('replace', [])).toBeNull();
  });
});

describe('the default', () => {
  it('flips to Now at 4 times from progress and phase, at 8 from growth', () => {
    const at = (leftMs: number, leftFrom: SlideMove['leftFrom']): 'now' | 'atEnd' =>
      defaultChoice([sliding({ lostMs: 2 * MIN, runningMs: 2 * MIN, leftMs, leftFrom })]);
    for (const basis of ['progress', 'phase'] as const) {
      expect(at(8 * MIN - 1, basis)).toBe('atEnd');
      expect(at(8 * MIN, basis)).toBe('now');
    }
    expect(at(8 * MIN, 'growth')).toBe('atEnd');
    expect(at(16 * MIN - 1, 'growth')).toBe('atEnd');
    expect(at(16 * MIN, 'growth')).toBe('now');
    // left unknown
    expect(defaultChoice([sliding({ leftMs: null, leftFrom: null })])).toBe('atEnd');
  });

  it('is judged on the move that would lose the most', () => {
    const big = sliding({ lostMs: 2 * HOUR, runningMs: 2 * HOUR, leftMs: 10 * MIN }, { name: 'A' });
    const small = sliding({ lostMs: 2 * MIN, runningMs: 2 * MIN, leftMs: 3 * HOUR }, { name: 'B' });
    expect(defaultChoice([small, big])).toBe('atEnd');
    expect(defaultChoice([small])).toBe('now');
    // a move that cannot wait is not judged
    expect(defaultChoice([small, { ...big, canWait: false }])).toBe('now');
  });

  it('marks the buttons and adds the line where Now is the default', () => {
    const q = fullQuestion('pause', [sliding()]);
    expect(q.buttons.map((b) => b.label)).toEqual(['Cancel', 'Pause Now', 'Pause at End of Move']);
    expect(q.buttons.find((b) => b.default === true)?.key).toBe('atEnd');
    expect(q.buttons[1]?.kind).toBe('danger');
    expect(q.buttons[2]?.kind).toBe('pri');
    expect(text(q)).not.toContain('far longer');
    const flip = fullQuestion('pause', [
      sliding({ lostMs: 2 * MIN, runningMs: 2 * MIN, leftMs: HOUR }),
    ]);
    expect(flip.buttons.find((b) => b.default === true)?.key).toBe('now');
    expect(flip.buttons[1]?.kind).toBe('danger');
    expect(text(flip)).toContain('Waiting would take far longer than the work it saves.');
  });
});

describe('the Pause question', () => {
  it('says the move, its time, its time left, and what each choice does', () => {
    const q = moveEndQuestion('pause', [sliding()]);
    expect(q?.title).toBe('Pause Now or at the End of the Move?');
    expect(q?.paragraphs).toEqual([
      'The search is on move 179, which has run for 1 h 32 min. About 24 min of it is left, from how far it has got through the move.',
      'Pause at End of Move waits until move 179 is done, then pauses and saves it: Continue goes on from move 180, with nothing searched again. The search goes on meanwhile; press Pause again to pause at once or to keep searching.',
      'Pause Now pauses at once. The 1 h 32 min of work on move 179 is thrown away and searched again at Continue; the 178 moves before it are kept.',
    ]);
  });

  it('words the time left by its basis and the move’s phase', () => {
    const m = move();
    expect(leftSentence(m, 'expansion')).toBe(
      'About 24 min of it is left, from how far it has got through the move.',
    );
    expect(leftSentence(move({ leftFrom: 'growth' }), 'expansion')).toBe(
      'About 24 min of it is left, judged from how the moves’ times grow.',
    );
    expect(leftSentence(move({ leftFrom: 'phase', leftMs: 6 * MIN }), 'visited')).toBe(
      'About 6 min of it is left: its merge into the arrangements already seen, then its last merge.',
    );
    expect(
      leftSentence(move({ leftFrom: 'phase', leftMs: 3 * MIN, cut: false }), 'lastMerge'),
    ).toBe('About 3 min of it is left: its last merge, from how far that has got.');
    expect(leftSentence(move({ leftFrom: 'phase', leftMs: 3 * MIN }), 'expansion')).toBe(
      'About 3 min of it is left, from how far the part under way has got.',
    );
    expect(leftSentence(move({ leftMs: null, leftFrom: null }), 'expansion')).toBe(
      'How long it has left is not known yet.',
    );
  });

  it('asks the same in the visited wait, with that phase’s numbers', () => {
    const s = sliding({ leftFrom: 'phase', leftMs: 6 * MIN }, { phase: 'visited' });
    expect(movePhase(move(), 'visited')).toBe('visited');
    expect(askWhen('pause', [s])).toBe('full');
    const t = text(fullQuestion('pause', [s]));
    expect(t).toContain('its merge into the arrangements already seen, then its last merge.');
    expect(t).toContain('The 1 h 32 min of work on move 179 is thrown away');
  });

  it('reads the phase from cut and part, never slidePhase alone', () => {
    // a later part's expansion is told as merging, and cuts
    expect(movePhase(move({ part: 2, parts: 3 }), 'merging')).toBe('expansion');
    expect(movePhase(move({ cut: false, lostMs: 0 }), 'merging')).toBe('lastMerge');
    expect(movePhase(move({ made: true, part: 0, parts: 0, cut: false }), 'saving')).toBe(
      'between',
    );
    expect(text(fullQuestion('pause', [sliding({ part: 2, parts: 3 })]))).toContain(
      'move 179 (part 2 of 3, the disk being short)',
    );
  });

  it('builds its record from the progress', () => {
    const s = moveEndSolve('Problem 1', 'sliding', {
      slideMove: move(),
      slideCanWait: true,
      slidePhase: { part: 'visited', done: 1, total: 2, ms: 3 },
      searchDepth: 178,
      solutions: 0,
    });
    expect(s).toEqual(sliding({}, { phase: 'visited' }));
  });

  it('says nothing of moves before on the first two moves', () => {
    expect(text(fullQuestion('pause', [sliding({ level: 1 })]))).toContain(
      'searched again at Continue.',
    );
    expect(text(fullQuestion('pause', [sliding({ level: 2 })]))).toContain(
      'the move before it is kept.',
    );
  });
});

describe('the close and quit question', () => {
  it('words the full question for close and quit', () => {
    const c = fullQuestion('close', [sliding()]);
    expect(c.title).toBe('Close Now or at the End of the Move?');
    expect(c.paragraphs[0]).toBe(
      'Problem 1 is solving, on move 179, which has run for 1 h 32 min. About 24 min of it is left, from how far it has got through the move.',
    );
    expect(c.paragraphs[1]).toBe(
      'Close at End of Move waits until move 179 is done, then pauses the solve, saves it and closes the window by itself.',
    );
    expect(c.paragraphs[2]).toBe(
      'Close Now closes at once. The 1 h 32 min of work on move 179 is thrown away and searched again at Continue; the 178 moves before it are kept.',
    );
    expect(c.buttons.map((b) => b.label)).toEqual(['Cancel', 'Close Now', 'Close at End of Move']);
    const q = fullQuestion('quit', [sliding()]);
    expect(q.title).toBe('Quit Now or at the End of the Move?');
    expect(q.buttons.map((b) => b.label)).toEqual(['Cancel', 'Quit Now', 'Quit at End of Move']);
    expect(text(q)).toContain('to finish the quit');
  });

  it('lists several solves, the others in the short form’s words', () => {
    const q = fullQuestion('close', [
      sliding(),
      assembly(),
      sliding({}, { name: 'Problem 7', canWait: false }),
    ]);
    const t = text(q);
    expect(t).toContain('Problem 1 is solving, on move 179');
    expect(t).toContain(
      'Problem 2 is solving (1,204 solutions so far). Closing pauses it where it stands',
    );
    expect(t).toContain(
      'Problem 7 is solving, on move 179. Closing pauses it on move 179 (this search cannot wait',
    );
    expect(t).toContain(
      'Close at End of Move pauses the other solves at once, waits until move 179 of Problem 1 is done, then pauses that solve too, saves them and closes the window by itself.',
    );
    expect(t).toContain('The 1 h 32 min of work on move 179 of Problem 1 is thrown away');
    // two long moves
    const two = fullQuestion('quit', [
      sliding(),
      sliding({ level: 40, lostMs: 5 * MIN, runningMs: 5 * MIN }, { name: 'Problem 3' }),
    ]);
    const t2 = text(two);
    expect(t2).toContain(
      '(move 179 of Problem 1 and move 40 of Problem 3), then pauses each solve',
    );
    expect(t2).toContain('(1 h 32 min on move 179 of Problem 1 and 5 min on move 40 of Problem 3)');
  });

  it('words the short form per kind of solve', () => {
    const a = shortQuestion('close', [assembly('Problem 1')]);
    expect(a.title).toBe('A Solve Is Running');
    // the position lives in the document alone: only a save (which pauses
    // the run first) keeps it, and no promise of "losing no work" without one
    expect(a.paragraphs).toEqual([
      'Problem 1 is solving (1,204 solutions so far). Closing pauses it where it stands. Save the puzzle (asked next) to keep it: it is paused first and saved where it stops, and Continue carries it on when the file is opened again. Without saving, what it has done since the last save is lost.',
    ]);
    expect(a.buttons.map((b) => [b.label, b.default === true])).toEqual([
      ['Close', false],
      ['Cancel', true],
    ]);
    expect(text(shortQuestion('close', [stacking()]))).toContain(
      'its search is kept in the cache folder, and Continue carries it on from there',
    );
    expect(text(shortQuestion('quit', [shortMove()]))).toBe(
      'Problem 4 is solving, on move 12. Quitting pauses it on move 12; the 40 s of work on that move is searched again at Continue; the 11 moves before it are kept in the cache folder. Save the puzzle (asked next) so that the file carries the search on.',
    );
    expect(shortQuestion('quit', [shortMove()]).buttons[0]?.label).toBe('Quit');
    // on move 1 nothing is kept, so the cache folder goes unsaid
    expect(closingDoes(sliding({ level: 1, lostMs: 40_000 }))).toBe(
      'Closing pauses it on move 1; the 40 s of work on that move is searched again at Continue.',
    );
    expect(closingDoes(sliding({ level: 2, lostMs: 40_000 }))).toBe(
      'Closing pauses it on move 2; the 40 s of work on that move is searched again at Continue; the move before it is kept in the cache folder.',
    );
    expect(closingDoes(sliding({ cut: false, lostMs: 0 }))).toContain(
      'once move 179’s last merge is done, losing no work',
    );
    expect(closingDoes(sliding({ made: true, part: 0, cut: false, lostMs: 0 }))).toContain(
      'at the end of move 179, losing no work',
    );
    const several = shortQuestion('close', [assembly(), shortMove()]);
    expect(several.title).toBe('Solves Are Running');
    expect(several.paragraphs).toHaveLength(3);
    // the assembly solve named where it is not alone in what a save keeps
    expect(several.paragraphs[2]).toBe(
      'Save the puzzle (asked next) to keep them: they are paused first and saved where they stop, and Continue carries them on when the file is opened again. Without saving, what Problem 2 has done since the last save is lost.',
    );
    expect(text(shortQuestion('close', [assembly('Problem 1'), assembly()]))).toContain(
      'Without saving, what they have done since the last save is lost.',
    );
    // two searches, and a stacking search, which needs no save
    expect(text(shortQuestion('close', [shortMove(), shortMove('Problem 5')]))).toContain(
      'Save the puzzle (asked next) so that the file carries the searches on.',
    );
    expect(shortQuestion('close', [stacking()]).paragraphs).toHaveLength(1);
    expect(text(shortQuestion('close', [stacking()]))).not.toContain('Save the puzzle');
    const mixed = shortQuestion('quit', [stacking(), assembly()]);
    expect(mixed.paragraphs[2]).toContain('to keep it: it is paused first');
    expect(mixed.paragraphs[2]).toContain('what Problem 2 has done since the last save is lost');
  });

  it('says what a save keeps of the assembly solves beside a long move', () => {
    const q = fullQuestion('close', [sliding(), assembly()]);
    expect(q.paragraphs[1]).toBe(
      'Save the puzzle (asked next) to keep them: they are paused first and saved where they stop, and Continue carries them on when the file is opened again. Without saving, what Problem 2 has done since the last save is lost.',
    );
    // none of it without an assembly solve
    expect(text(fullQuestion('close', [sliding(), stacking()]))).not.toContain('Save the puzzle');
  });

  it('words closing the puzzle for another (New, Open, Import)', () => {
    const f = fullQuestion('replace', [sliding()]);
    expect(f.title).toBe('Close the Puzzle Now or at the End of the Move?');
    expect(f.paragraphs[0]).toBe(
      'Problem 1 is solving, on move 179, which has run for 1 h 32 min. About 24 min of it is left, from how far it has got through the move.',
    );
    expect(f.paragraphs[1]).toBe(
      'Close at End of Move waits until move 179 is done, then pauses the solve, saves it and then closes this puzzle.',
    );
    expect(f.paragraphs[2]).toBe(
      'Close Now closes the puzzle at once. The 1 h 32 min of work on move 179 is thrown away and searched again at Continue; the 178 moves before it are kept.',
    );
    expect(f.buttons.map((b) => b.label)).toEqual(['Cancel', 'Close Now', 'Close at End of Move']);
    expect(f.buttons[0]?.tip).toBe('Keep this puzzle open; the solve goes on');
    expect(text(f)).not.toContain('window');
    const s = shortQuestion('replace', [assembly('Problem 1')]);
    expect(s.paragraphs[0]).toContain('Closing the puzzle pauses it where it stands.');
    expect(s.buttons.map((b) => [b.label, b.default === true])).toEqual([
      ['Close', false],
      ['Cancel', true],
    ]);
    expect(s.buttons[0]?.tip).toBe('Pause the solves and close this puzzle');
    expect(text(shortQuestion('replace', [shortMove()]))).toContain(
      'Closing the puzzle pauses it on move 12;',
    );
    const p = pendingQuestion('replace', sliding());
    expect(p.buttons.map((b) => b.label)).toEqual(['Don’t Close', 'Close Now', 'Keep Waiting']);
    expect(text(p)).toContain('and closes the puzzle.');
    expect(text(p)).toContain('Don’t Close takes the close back: the puzzle stays open');
    expect(waitingLine('replace', sliding())).toMatch(/^Closing the puzzle when move 179 ends: /);
  });

  it('lists each run under way, an assembly run of a sliding puzzle as an assembly solve', () => {
    const p = {
      slideMove: move(),
      slideCanWait: true,
      slidePhase: null,
      searchDepth: 178,
      solutions: 3,
    };
    const [search, assemble, fresh] = closeSolves(
      [
        { name: 'Problem 1', assembly: false, progress: p },
        { name: 'Problem 2', assembly: true, progress: { ...p, slideMove: null } },
        { name: 'Problem 3', assembly: false, progress: null },
      ],
      'sliding',
    );
    expect(search).toEqual(sliding({}, { solutions: 3 }));
    expect(assemble?.family).toBe('brick');
    expect(closingDoes(assemble ?? assembly())).toBe('Closing pauses it where it stands.');
    // launched, no progress yet: nothing of a move
    expect(fresh).toEqual({
      name: 'Problem 3',
      family: 'sliding',
      move: null,
      canWait: false,
      phase: null,
      depth: 0,
      solutions: 0,
    });
    // a brick puzzle's and a stacking puzzle's keep their family
    expect(closeSolves([{ name: 'P', assembly: true, progress: null }], 'brick')[0]?.family).toBe(
      'brick',
    );
    expect(
      closeSolves([{ name: 'P', assembly: false, progress: null }], 'stacking')[0]?.family,
    ).toBe('stacking');
  });
});

describe('what Pause does', () => {
  it('pauses at once, asks, or asks the question of a pause waiting', () => {
    expect(pauseStep(sliding(), false)).toBe('ask');
    expect(pauseStep(sliding(), true)).toBe('pending');
    // nothing worth asking: at once, as before
    expect(pauseStep(shortMove(), false)).toBe('now');
    expect(pauseStep(sliding({}, { canWait: false }), false)).toBe('now');
    expect(pauseStep(sliding({ cut: false, lostMs: 0 }), false)).toBe('now');
    expect(pauseStep(sliding(null), false)).toBe('now');
    expect(pauseStep(assembly(), false)).toBe('now');
    // no progress yet
    expect(pauseStep(null, false)).toBe('now');
    // a pause waiting is asked about whatever the move would lose now
    expect(pauseStep(shortMove(), true)).toBe('pending');
    expect(pauseStep(sliding(null), true)).toBe('pending');
    // the page parameter
    expect(pauseStep(shortMove(), false, 0)).toBe('ask');
  });

  it('reads whether a pause waits from this page’s answer until a newer progress', () => {
    const told = (on: boolean): SolveProgress => ({ slidePauseAtEnd: on }) as SolveProgress;
    const before = told(false);
    expect(pauseWaits(null)).toBe(false);
    expect(pauseWaits(before)).toBe(false);
    expect(pauseWaits(told(true))).toBe(true);
    // asked: true until the next progress, which then says
    expect(pauseWaits(before, { on: true, seen: before })).toBe(true);
    expect(pauseWaits(told(true), { on: true, seen: before })).toBe(true);
    expect(pauseWaits(told(false), { on: true, seen: before })).toBe(false);
    // taken back: false until the next progress
    const waiting = told(true);
    expect(pauseWaits(waiting, { on: false, seen: waiting })).toBe(false);
    expect(pauseWaits(told(false), { on: false, seen: waiting })).toBe(false);
    // answered before any progress came
    expect(pauseWaits(null, { on: true, seen: null })).toBe(true);
  });

  it('reads the page parameter pauseAskAfter in seconds', () => {
    expect(askAfterParam('')).toBe(ASK_AFTER_MS);
    expect(ASK_AFTER_MS).toBe(60_000);
    expect(askAfterParam('?pauseAskAfter=0')).toBe(0);
    expect(askAfterParam('?autosave=3&pauseAskAfter=5')).toBe(5000);
    expect(askAfterParam('?pauseAskAfter=1.5')).toBe(1500);
    for (const bad of ['?pauseAskAfter=', '?pauseAskAfter=-1', '?pauseAskAfter=x', '?autosave=3']) {
      expect(askAfterParam(bad), bad).toBe(ASK_AFTER_MS);
    }
  });
});

describe('while a pause waits', () => {
  it('asks Keep Waiting, Pause Now or Keep Searching', () => {
    const q = pendingQuestion(
      'pause',
      sliding({ leftMs: 20 * MIN, runningMs: 96 * MIN, lostMs: 96 * MIN }),
    );
    expect(q.title).toBe('Pause Waiting for the End of Move 179');
    expect(q.paragraphs[0]).toBe(
      'About 20 min of move 179 is left. Pause Now pauses at once and throws away the 1 h 36 min of work on it. Keep Searching takes the pause back: the search goes on past the move’s end.',
    );
    expect(q.buttons.map((b) => [b.key, b.label])).toEqual([
      ['takeBack', 'Keep Searching'],
      ['now', 'Pause Now'],
      ['keepWaiting', 'Keep Waiting'],
    ]);
    expect(q.buttons.find((b) => b.default === true)?.key).toBe('keepWaiting');
    expect(text(pendingQuestion('pause', sliding({ leftMs: null, leftFrom: null })))).toContain(
      'How long move 179 has left is not known yet.',
    );
    expect(
      text(
        pendingQuestion(
          'pause',
          sliding({ cut: false, lostMs: 0, leftMs: 3 * MIN, leftFrom: 'phase' }),
        ),
      ),
    ).toContain(
      'Move 179 is in its last merge: about 3 min of it is left. Pause Now pauses as soon as that merge is done; nothing is thrown away.',
    );
    const c = pendingQuestion('close', sliding());
    expect(c.title).toBe('Close Waiting for the End of Move 179');
    expect(c.buttons.map((b) => b.label)).toEqual(['Don’t Close', 'Close Now', 'Keep Waiting']);
    expect(pendingQuestion('quit', sliding()).buttons[0]?.label).toBe('Don’t Quit');
  });

  it('counts the waiting line on between reports', () => {
    const s = sliding({ runningMs: 94 * MIN, leftMs: 24 * MIN });
    expect(waitingLine('pause', s)).toBe(
      'Pausing at the end of move 179: about 24 min left (1 h 34 min into the move)',
    );
    expect(waitingLine('pause', s, 2 * MIN)).toBe(
      'Pausing at the end of move 179: about 22 min left (1 h 36 min into the move)',
    );
    expect(waitingLine('pause', s, 25 * MIN)).toBe(
      'Pausing at the end of move 179 (1 h 59 min into the move); it is taking longer than estimated.',
    );
    expect(
      waitingLine('pause', sliding({ runningMs: 94 * MIN, leftMs: null, leftFrom: null })),
    ).toBe(
      'Pausing at the end of move 179 (1 h 34 min into the move); how long it has left is not known yet.',
    );
    expect(waitingLine('close', s)).toBe(
      'Closing when move 179 ends: about 24 min left (1 h 34 min into the move)',
    );
    expect(
      waitingLine('pause', sliding({ made: true, part: 0, runningMs: 0, cut: false })),
    ).toContain('move 179: the move is done');
    expect(pendingTip(179)).toBe('A pause waits for the end of move 179; press for the choices');
  });

  it('flashes the move the run paused at the end of', () => {
    // the run's last depth, not the move shown when asked
    expect(pausedFlash(180)).toBe('Paused at the end of move 180: nothing will be searched again');
  });
});

describe('the stopping lines', () => {
  it('say by phase whether the move is cut short', () => {
    expect(stopLine('pause', 'expansion', 179)).toBe(
      'Pausing: move 179 is cut short (searched again at Continue); then the search is saved to disk for Continue.',
    );
    expect(stopLine('pause', 'visited', 179)).toContain('move 179 is cut short');
    expect(stopLine('pause', 'lastMerge', 179)).toBe(
      'Pausing: finishing move 179’s last merge, which can’t be cut short; then the search is saved to disk for Continue.',
    );
    expect(stopLine('pause', 'between', 179)).toContain('at the end of move 179');
    expect(stopLine('pause', null, 179)).not.toContain('179');
    expect(stopLine('abort', 'expansion', 179)).toBe(
      'Aborting: move 179 is cut short; nothing is saved.',
    );
    expect(stopLine('abort', 'lastMerge', 179)).toContain('finishing move 179’s last merge');
  });

  it('say the same of a save’s pause, which carries the search on', () => {
    expect(stopLine('carryOn', 'expansion', 179)).toBe(
      'Move 179 is cut short (searched again as the search carries on); then the search is saved to disk and carries on.',
    );
    expect(stopLine('carryOn', 'visited', 179)).toContain('Move 179 is cut short');
    expect(stopLine('carryOn', 'lastMerge', 179)).toBe(
      'Finishing move 179’s last merge, which can’t be cut short; then the search is saved to disk and carries on.',
    );
    expect(stopLine('carryOn', 'between', 179)).toBe(
      'At the end of move 179; then the search is saved to disk and carries on.',
    );
    expect(stopLine('carryOn', null, 179)).not.toContain('179');
  });

  it('read the phase from the move last told', () => {
    expect(slideStopLine('pause', { slideMove: move(), slidePhase: null })).toBe(
      stopLine('pause', 'expansion', 179),
    );
    expect(
      slideStopLine('pause', {
        slideMove: move(),
        slidePhase: { part: 'visited', done: 1, total: 2, ms: 1000 },
      }),
    ).toBe(stopLine('pause', 'visited', 179));
    expect(slideStopLine('abort', { slideMove: move({ cut: false }), slidePhase: null })).toBe(
      stopLine('abort', 'lastMerge', 179),
    );
    expect(slideStopLine('pause', null)).toBe(stopLine('pause', null, 0));
  });
});

describe('the banner while a close waits for the end of the move', () => {
  it('counts each solve’s line on, naming the solve where it waits for several', () => {
    const s = sliding({ runningMs: 94 * MIN, leftMs: 24 * MIN });
    expect(closeWaitLine('close', s, 0, { stopping: false })).toBe(
      'Closing when move 179 ends: about 24 min left (1 h 34 min into the move)',
    );
    expect(closeWaitLine('quit', s, 2 * MIN, { of: 'Problem 1', stopping: false })).toBe(
      'Quitting when move 179 of Problem 1 ends: about 22 min left (1 h 36 min into the move)',
    );
    expect(closeWaitLine('replace', s, 0, { stopping: false })).toMatch(
      /^Closing the puzzle when move 179 ends: /,
    );
    expect(waitingLine('pause', s, 0, 'Problem 2')).toMatch(
      /^Pausing at the end of move 179 of Problem 2: /,
    );
  });

  it('says once the move is done that the search is being saved', () => {
    // stopping: its depth is the move it stopped at the end of
    const s = sliding(null, { depth: 179 });
    expect(closeWaitLine('close', s, 0, { stopping: true })).toBe(
      'Closing: move 179 is done, and the search is being saved.',
    );
    expect(closeWaitLine('quit', s, 0, { of: 'Problem 1', stopping: true })).toBe(
      'Quitting: move 179 of Problem 1 is done, and the search is being saved.',
    );
  });

  it('has Now and the close taken back as its buttons', () => {
    expect(closeWaitButtons('close').map((b) => [b.key, b.label, b.kind])).toEqual([
      ['now', 'Close Now', 'danger'],
      ['takeBack', 'Don’t Close', undefined],
    ]);
    expect(closeWaitButtons('quit').map((b) => b.label)).toEqual(['Quit Now', 'Don’t Quit']);
    const replace = closeWaitButtons('replace');
    expect(replace.map((b) => b.label)).toEqual(['Close Now', 'Don’t Close']);
    expect(replace[1]?.tip).toContain('Keep the puzzle open');
    expect(closeWaitButtons('close')[1]?.tip).toContain('Keep the window open');
  });

  it('flashes what became of the close', () => {
    expect(closeTakenBackFlash('close')).toBe(
      'The close is taken back: the search goes on past the move’s end',
    );
    expect(closeTakenBackFlash('quit')).toMatch(/^The quit is taken back/);
    expect(closeTakenBackFlash('replace')).toMatch(/^The puzzle’s close is taken back/);
    expect(windowInsteadFlash('close')).toBe(
      'The window closes when the move ends, in place of the puzzle alone',
    );
    expect(windowInsteadFlash('quit')).toMatch(/^Quitting when the move ends/);
    expect(closeWaitsFlash('close')).toBe(
      'Closing at the end of the move: press Close Now or Don’t Close first',
    );
    expect(closeWaitsFlash('quit')).toBe(
      'Quitting at the end of the move: press Quit Now or Don’t Quit first',
    );
  });
});

describe('a close given up after its Save failed', () => {
  it('names the move a pause would cut: in the expansion or the visited wait, with work to lose', () => {
    expect(cutMove(sliding())).toEqual({ name: 'Problem 1', level: 179 });
    expect(cutMove(sliding({}, { phase: 'visited' }))).toEqual({ name: 'Problem 1', level: 179 });
    // its last merge, between two moves, nothing done yet, no move told, not sliding
    expect(cutMove(sliding({ cut: false, lostMs: 0 }))).toBeNull();
    expect(cutMove(sliding({ made: true }))).toBeNull();
    expect(cutMove(sliding({ lostMs: 0 }))).toBeNull();
    expect(cutMove(sliding(null))).toBeNull();
    expect(cutMove(assembly())).toBeNull();
    expect(cutMove(stacking())).toBeNull();
  });

  it('says the window stays open, the solves it paused go on, and a move cut is searched again', () => {
    expect(closeGivenUpText('close', 1, [])).toBe('The window stays open, and the solve goes on.');
    expect(closeGivenUpText('quit', 2, [])).toBe('The window stays open, and the solves go on.');
    expect(closeGivenUpText('replace', 1, [])).toBe(
      'The puzzle stays open, and the solve goes on.',
    );
    // none it paused goes on (the user had paused them)
    expect(closeGivenUpText('close', 0, [])).toBe('The window stays open.');
    // one solve: its move unnamed by solve
    expect(closeGivenUpText('close', 1, [{ name: 'Problem 1', level: 179 }])).toBe(
      'The window stays open, and the solve goes on; move 179 was cut short and is searched again.',
    );
    // several: each move with its solve
    expect(
      closeGivenUpText('close', 3, [
        { name: 'Problem 1', level: 1204 },
        { name: 'Problem 2', level: 12 },
      ]),
    ).toBe(
      'The window stays open, and the solves go on; move 1,204 of Problem 1 and move 12 of Problem 2 were cut short and are searched again.',
    );
    expect(closeGivenUpText('close', 0, [{ name: 'Problem 1', level: 12 }])).toBe(
      'The window stays open; move 12 was cut short and is searched again.',
    );
  });
});

describe('a pause that keeps the move’s work (SLIDE-PAUSE-KEEP-WORK-PLAN D.8)', () => {
  /** Move 179, 1 h 32 min into its expansion, its work kept: 23 GB, a 2 s flush lost. */
  const keeps = (m: Partial<SlideMove> = {}, s: Partial<MoveEndSolve> = {}): MoveEndSolve =>
    sliding({ lostMs: 2000, kept: { workMs: 92 * MIN, bytes: 23e9 }, ...m }, s);
  /** The visited wait: the expansion kept, the merge of 3 min done again. */
  const visited = (): MoveEndSolve =>
    keeps({ lostMs: 3 * MIN, leftFrom: 'phase', leftMs: 4 * MIN }, { phase: 'visited' });

  it('asks nothing at Pause where only the flush is lost, whatever the move ran', () => {
    expect(askWhen('pause', [keeps()])).toBe('none');
    expect(pauseStep(keeps(), false)).toBe('now');
    expect(moveEndQuestion('pause', [keeps()])).toBeNull();
    // the closes ask their short form, which says the work is kept
    expect(askWhen('close', [keeps()])).toBe('short');
  });

  it('says the work is kept in the short form, not searched again', () => {
    const t = closingDoes(keeps());
    expect(t).toBe(
      'Closing pauses it on move 179, keeping that move’s work so far, 23.0 GB, for Continue; the 178 moves before it are kept in the cache folder.',
    );
    expect(t).not.toContain('searched again');
    expect(text(shortQuestion('quit', [keeps()]))).toContain(
      'Quitting pauses it on move 179, keeping',
    );
    // the visited wait: the merge done again, the expansion kept
    expect(closingDoes(visited())).toBe(
      'Closing pauses it on move 179, keeping that move’s expansion; its merge into the arrangements already seen (about 3 min) is done again at Continue; the 178 moves before it are kept in the cache folder.',
    );
  });

  it('says Pause Now keeps the expansion where the visited wait is worth the question', () => {
    const q = fullQuestion('pause', [visited()]);
    const now = q.paragraphs.find((p) => p.startsWith('Pause Now')) ?? '';
    expect(now).toBe(
      'Pause Now pauses at once, keeping move 179’s expansion for Continue; its merge into the arrangements already seen (about 3 min) is done again then; the 178 moves before it are kept.',
    );
    expect(q.buttons.find((b) => b.key === 'now')?.tip).toContain('keeping the expansion');
    // a flush worth the question (askAfter 0): the work so far saved
    const flush = fullQuestion('pause', [keeps()], 0);
    expect(flush.paragraphs.find((p) => p.startsWith('Pause Now'))).toBe(
      'Pause Now pauses at once, saving move 179’s work so far, 23.0 GB, for Continue, which goes on with it; the 178 moves before it are kept.',
    );
  });

  it('says what Now does to each of several moves by what its pause keeps and where it is, and its tip the same (Audit D’s M10)', () => {
    // askAfter 0: every move worth the question, a flush too
    const q = fullQuestion(
      'quit',
      [
        keeps({}, { name: 'Problem 1' }),
        { ...visited(), name: 'Problem 2' },
        sliding({ level: 40, lostMs: 5 * MIN, runningMs: 5 * MIN }, { name: 'Problem 3' }),
      ],
      0,
    );
    expect(q.paragraphs.find((p) => p.startsWith('Quit Now'))).toBe(
      'Quit Now quits at once. The work on that move (5 min on move 40 of Problem 3) is thrown away and done again at Continue; the expansion of that move is kept, its merge into the arrangements already seen done again at Continue (about 3 min on move 179 of Problem 2); the work so far of move 179 of Problem 1 (23.0 GB) is saved for Continue, which goes on with it; the moves before them are kept.',
    );
    expect(q.buttons.find((b) => b.key === 'now')?.tip).toBe(
      'Quit at once, throwing away the work on the move under way',
    );
    // every move kept in its expansion: its work saved, nothing thrown away
    const saved = fullQuestion(
      'close',
      [keeps({}, { name: 'Problem 1' }), keeps({ level: 12 }, { name: 'Problem 2' })],
      0,
    );
    expect(saved.paragraphs.find((p) => p.startsWith('Close Now'))).toBe(
      'Close Now closes at once. The work so far of move 179 of Problem 1 (23.0 GB) and move 12 of Problem 2 (23.0 GB) is saved for Continue, which goes on with it; the moves before them are kept.',
    );
    expect(saved.buttons.find((b) => b.key === 'now')?.tip).toBe(
      'Close at once, saving the work so far of the moves under way for Continue',
    );
    // one kept in its expansion: its tip says its work is saved, not its expansion kept
    expect(fullQuestion('pause', [keeps()], 0).buttons.find((b) => b.key === 'now')?.tip).toBe(
      'Pause at once, saving the work so far of the move under way for Continue',
    );
    // both kinds kept
    const mixed = fullQuestion(
      'pause',
      [keeps({}, { name: 'Problem 1' }), { ...visited(), name: 'Problem 2' }],
      0,
    );
    expect(mixed.buttons.find((b) => b.key === 'now')?.tip).toBe(
      'Pause at once, saving the work so far of the moves under way for Continue; a merge into the arrangements already seen is done again',
    );
  });

  it('says what Pause Now keeps while a pause waits', () => {
    expect(text(pendingQuestion('pause', keeps()))).toContain(
      'Pause Now pauses at once, saving move 179’s work so far, 23.0 GB, for Continue, which goes on with it.',
    );
    expect(text(pendingQuestion('close', keeps()))).toContain(
      'Close Now pauses at once and closes the window, saving move 179’s work so far, 23.0 GB, for Continue, which goes on with it.',
    );
  });

  it('cuts no move a close given up would search again', () => {
    expect(cutMove(keeps())).toBeNull();
    expect(cutMove(visited())).toBeNull();
  });

  it('says the stop saves the move’s work, until the stop lets it go', () => {
    expect(stopLine('pause', 'expansion', 179, 23e9)).toBe(
      'Pausing: saving move 179’s work so far, 23.0 GB, for Continue.',
    );
    expect(stopLine('carryOn', 'visited', 179, 23e9)).toBe(
      'Saving move 179’s work so far, 23.0 GB; then the search is saved to disk and carries on with it.',
    );
    // an abort keeps nothing, a last merge is whole
    expect(stopLine('abort', 'expansion', 179, 23e9)).toBe(
      'Aborting: move 179 is cut short; nothing is saved.',
    );
    expect(stopLine('pause', 'lastMerge', 179, 23e9)).toContain('last merge');
    const last = { slideMove: keeps().move, slidePhase: null };
    const stop = (s: Partial<NonNullable<SolveProgress['slideStop']>>) => ({
      saving: false,
      doneBytes: 0,
      totalBytes: 0,
      flushing: true,
      flushDoneBytes: 0,
      flushTotalBytes: 0,
      move: 179,
      dropped: false,
      ...s,
    });
    expect(slideStopLine('pause', last)).toBe(
      'Pausing: saving move 179’s work so far, 23.0 GB, for Continue.',
    );
    expect(slideStopLine('pause', last, stop({}))).toBe(
      'Pausing: saving move 179’s work so far, 23.0 GB, for Continue.',
    );
    // dropped (Drop This Move), or written without it (the disk): searched again
    for (const s of [
      stop({ dropped: true, move: null }),
      stop({ flushing: false, saving: true, move: null }),
    ]) {
      expect(slideStopLine('pause', last, s)).toBe(
        'Pausing: move 179 is cut short (searched again at Continue); then the search is saved to disk for Continue.',
      );
    }
    // winding down, nothing written yet: still kept
    expect(slideStopLine('pause', last, stop({ flushing: false, move: null }))).toContain(
      'saving move 179’s work so far',
    );
  });
});
