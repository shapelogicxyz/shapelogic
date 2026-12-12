// SPDX-License-Identifier: GPL-3.0-or-later
//
// The notice when a sliding search has run a long time
// (solver/long-search.ts): when Time used crosses 5 and 25 hours as this
// page sees it (never at the first sight), which ways of searching are
// offered for the search under way (none: no notice), Skip for Now the
// default, and the options each choice sends; the words of a switch that
// waits for the end of the move (SLIDE-RESUME-PAUSE-PLAN step 5.4): its
// flash, the Activity line, the tag and tip, the question Pause asks
// meanwhile, the flash when Pause Now drops it; the run card's Switch row
// and when it shows, and Change Choice: its words, its rows and default,
// and what each answer does to the switch.

import { describe, expect, it } from 'vitest';

import type { SolveOptions } from '../../../src/engine/api.generated.ts';
import {
  CHANGE_CHOICE,
  changeChoiceButtons,
  changeChoiceText,
  changeStep,
  changeSwitchTo,
  LONG_SEARCH_HOURS,
  LongSearchClock,
  longSearchButtons,
  longSearchHours,
  longSearchText,
  longSwitchOptions,
  pieceWithoutGoal,
  startOverOptions,
  stillPast,
  SWITCH_ROW,
  SWITCH_TAG,
  switchChangedFlash,
  switchDroppedFlash,
  switchFlash,
  switchPendingQuestion,
  switchRowText,
  switchShown,
  switchTakenBackFlash,
  switchTakes,
  switchTip,
  switchUnderClose,
  switchWaitLine,
} from '../../../src/renderer/solver/long-search.ts';
import type {
  LongSearchRun,
  LongSwitch,
  SwitchShown,
} from '../../../src/renderer/solver/long-search.ts';
import type { CloseWaitEnd } from '../../../src/renderer/solver/close-wait.ts';
import type { MoveEndSolve, SlideMove } from '../../../src/renderer/solver/move-end-text.ts';

const H = 3_600_000;
const MIN = 60_000;

/** A sliding run's options with nested slides, the rest as given. */
const opts = (sliding: NonNullable<SolveOptions['sliding']>): SolveOptions => ({
  disassemble: true,
  sliding: { nestedSlides: true, ...sliding },
});

const run = (sliding: NonNullable<SolveOptions['sliding']>, o: Partial<LongSearchRun> = {}) => ({
  options: opts(sliding),
  grid: 4,
  boardRelaxed: true,
  ...o,
});

const keys = (r: LongSearchRun): string[] => longSearchButtons(r).map((b) => b.key);

describe('the long search clock', () => {
  it('tells each mark once, when the run crosses it', () => {
    const c = new LongSearchClock();
    expect(c.seen('P1', 0)).toBeNull();
    expect(c.seen('P1', 4.9 * H)).toBeNull();
    expect(c.seen('P1', 5 * H)).toBe(5);
    expect(c.seen('P1', 5.1 * H)).toBeNull();
    expect(c.seen('P1', 24.99 * H)).toBeNull();
    expect(c.seen('P1', 25.01 * H)).toBe(25);
    expect(c.seen('P1', 30 * H)).toBeNull();
  });

  it('tells nothing at the first sight, so a solve opened past 5 hours is told only 25', () => {
    const c = new LongSearchClock();
    expect(c.seen('P1', 6 * H)).toBeNull();
    expect(c.seen('P1', 7 * H)).toBeNull();
    expect(c.seen('P1', 25 * H)).toBe(25);
  });

  it('keeps problems apart, tells the higher mark where two are crossed, and forgets on clear', () => {
    const c = new LongSearchClock();
    c.seen('P1', 4 * H);
    c.seen('P2', 4 * H);
    expect(c.seen('P1', 26 * H)).toBe(25);
    // a new solve of the problem begins again at 0, and crosses 5 again
    expect(c.seen('P1', 0)).toBeNull();
    expect(c.seen('P1', 5 * H)).toBe(5);
    expect(c.seen('P2', 4.5 * H)).toBeNull();
    c.clear();
    expect(c.seen('P2', 6 * H)).toBeNull();
  });

  it('takes its marks from the page parameter longSearchAfter in seconds, the second five times the first', () => {
    expect(longSearchHours('')).toBe(LONG_SEARCH_HOURS);
    expect(longSearchHours('?longSearchAfter=36')).toEqual([0.01, 0.05]);
    for (const bad of ['?longSearchAfter=', '?longSearchAfter=0', '?longSearchAfter=-1', '?x=3']) {
      expect(longSearchHours(bad), bad).toBe(LONG_SEARCH_HOURS);
    }
    const c = new LongSearchClock(longSearchHours('?longSearchAfter=2'));
    expect(c.seen('P1', 0)).toBeNull();
    expect(c.seen('P1', 2500)).toBeCloseTo(2 / 3600);
    expect(c.seen('P1', 10_500)).toBeCloseTo(10 / 3600);
    expect(longSearchText(2 / 3600)).toMatch(
      /^This search has been running for 2 s \(its Time used\)/,
    );
  });

  it('keeps a notice due only while Time used is past its mark (not once a new solve began)', () => {
    expect(stillPast(5 * H, 5)).toBe(true);
    expect(stillPast(6 * H, 5)).toBe(true);
    expect(stillPast(10_000, 5)).toBe(false);
  });
});

describe('the long search notice', () => {
  it('says how long it has run', () => {
    expect(longSearchText(5)).toMatch(/^This search has been running for 5 hours/);
  });

  it('offers Optimized Paths keeping every level the relaxed puzzle and less disk', () => {
    const r = run({ optimizedPaths: true });
    expect(keys(r)).toEqual(['relaxed', 'lessDisk', 'skip']);
    const b = longSearchButtons(r);
    expect(b.map((x) => x.label)).toEqual(['Continue as Relaxed', 'Use Less Disk', 'Skip for Now']);
    // Skip for Now the default: the notice comes unasked
    expect(b.filter((x) => x.default === true).map((x) => x.key)).toEqual(['skip']);
    for (const x of b) {
      expect(x.description.length, x.key).toBeGreaterThan(20);
    }
    // without the relaxed puzzle on the board, less disk alone
    expect(keys({ ...r, boardRelaxed: false })).toEqual(['lessDisk', 'skip']);
  });

  it('says the switches finish the move under way only where the run can wait for its end', () => {
    const r = run({ optimizedPaths: true });
    for (const b of longSearchButtons(r).filter((x) => x.key !== 'skip')) {
      expect(b.tip, b.key).toMatch(/^Finish the move under way, then go on /);
      expect(b.description, b.key).toMatch(
        /^Waits for the end of the move under way \(nothing is searched again\), then carries on /,
      );
      expect(b.details, b.key).toContain(
        'Pause meanwhile pauses at once instead, and drops the switch.',
      );
      // the Solver's word is move, never step
      expect(`${b.tip} ${b.description} ${b.details ?? ''}`, b.key).not.toMatch(/\bsteps?\b/);
    }
    for (const b of longSearchButtons({ ...r, canWait: false }).filter((x) => x.key !== 'skip')) {
      expect(b.tip, b.key).toMatch(
        /^Pause now \(the move under way is searched again\), then go on /,
      );
      expect(b.description, b.key).toMatch(
        /^Stops the move under way at once \(its work is searched again: this search cannot wait for the move’s end\)/,
      );
      expect(b.details, b.key).not.toContain('Pause meanwhile');
    }
    expect(longSearchButtons(r).find((b) => b.key === 'lessDisk')?.tip).toBe(
      'Finish the move under way, then go on keeping only the newest moves',
    );
  });

  it('offers a relaxed search keeping every level less disk alone', () => {
    expect(keys(run({ optimizedPaths: true, relaxed: true }))).toEqual(['lessDisk', 'skip']);
  });

  it('offers a full search on a grid Start Over and less disk', () => {
    const r = run({ optimizedPaths: false });
    expect(keys(r)).toEqual(['lessDisk', 'startOver', 'skip']);
    expect(longSearchButtons(r).find((b) => b.key === 'startOver')).toMatchObject({
      label: 'Start Over with Optimized Paths',
    });
    expect(longSearchButtons(r).find((b) => b.key === 'startOver')?.details).toContain(
      'this board fits a 4-cell grid',
    );
    // from the start alone (partly nested pieces): Start Over only
    expect(keys(run({ optimizedPaths: false, partialNested: true }))).toEqual([
      'startOver',
      'skip',
    ]);
    // a piece without a goal (from the start alone): Start Over only, and
    // no switch for optimized paths either
    expect(keys({ ...r, noGoal: true })).toEqual(['startOver', 'skip']);
    expect(longSearchButtons(run({ optimizedPaths: true }, { noGoal: true }))).toEqual([]);
    // without nested slides: no window, Start Over only
    expect(
      keys({
        ...r,
        options: { disassemble: true, sliding: { nestedSlides: false } },
      }),
    ).toEqual(['startOver', 'skip']);
    // no grid: less disk alone
    expect(keys({ ...r, grid: 0 })).toEqual(['lessDisk', 'skip']);
  });

  it('shows nothing where nothing applies', () => {
    // a search keeping only its newest moves (the later relaxed switch is
    // not offered: the board's empty cells are not known while it runs)
    expect(longSearchButtons(run({ optimizedPaths: true, newestOnly: true }))).toEqual([]);
    expect(
      longSearchButtons(run({ optimizedPaths: true, relaxed: true, newestOnly: true })),
    ).toEqual([]);
    // a full search without a grid, keeping only its newest moves
    expect(longSearchButtons(run({ newestOnly: true }, { grid: 0 }))).toEqual([]);
    // no sliding options at all
    expect(longSearchButtons({ options: {}, grid: 4, boardRelaxed: true })).toEqual([]);
  });

  it('sends the options of Free Disk and Continue for a switch', () => {
    const r = run({ optimizedPaths: true });
    expect(longSwitchOptions(r, 'relaxed')?.sliding).toMatchObject({
      optimizedPaths: true,
      relaxed: true,
      newestOnly: true,
      windowFromSaved: true,
      freeDisk: true,
    });
    const less = longSwitchOptions(r, 'lessDisk')?.sliding;
    expect(less).toMatchObject({ newestOnly: true, windowFromSaved: true, freeDisk: true });
    expect(less?.relaxed).toBeUndefined();
    expect(longSwitchOptions(r, 'startOver')).toBeNull();
    expect(longSwitchOptions(r, 'skip')).toBeNull();
  });

  it('starts over as Optimized Paths, as a new Solve keeps it', () => {
    const plain = startOverOptions(opts({ optimizedPaths: false, relaxed: true }));
    expect(plain.sliding).toMatchObject({
      optimizedPaths: true,
      relaxed: false,
      newestOnly: false,
    });
    // kept only its newest moves from the first move: so again
    expect(startOverOptions(opts({ newestOnly: true })).sliding?.newestOnly).toBe(true);
    // made by a switch: every level again
    const switched = startOverOptions(
      opts({ newestOnly: true, windowFromSaved: true, freeDisk: true }),
    ).sliding;
    expect(switched).toMatchObject({ newestOnly: false, optimizedPaths: true });
    expect(switched?.windowFromSaved).toBeUndefined();
    expect(switched?.freeDisk).toBeUndefined();
  });
});

describe('a piece without a goal', () => {
  it('is one with more copies at starts than at goals', () => {
    const at = (piece: string, goal: boolean) => ({ piece, goal });
    expect(
      pieceWithoutGoal([at('S1', false), at('S1', true), at('S2', false), at('S2', true)]),
    ).toBe(false);
    expect(pieceWithoutGoal([at('S1', false), at('S1', true), at('S2', false)])).toBe(true);
    expect(pieceWithoutGoal([at('S1', false), at('S1', false), at('S1', true)])).toBe(true);
    expect(pieceWithoutGoal([])).toBe(false);
  });
});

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

const solve = (m: Partial<SlideMove> | null = {}, s: Partial<MoveEndSolve> = {}): MoveEndSolve => ({
  name: 'Problem 1',
  family: 'sliding',
  move: m === null ? null : move(m),
  canWait: true,
  phase: null,
  depth: 178,
  solutions: 0,
  ...s,
});

describe('a switch waiting for the end of the move', () => {
  it('flashes the move and the time left, or that the move is searched again where it cannot wait', () => {
    expect(switchFlash('lessDisk', solve(), true)).toBe(
      'Finishing move 179 (about 24 min left), then going on keeping only the newest moves',
    );
    expect(switchFlash('relaxed', solve(), true)).toBe(
      'Finishing move 179 (about 24 min left), then going on keeping only the newest moves, as the relaxed puzzle',
    );
    expect(switchFlash('lessDisk', solve({ leftMs: null, leftFrom: null }), true)).toBe(
      'Finishing move 179 (how long it has left is not known yet), then going on keeping only the newest moves',
    );
    // its last merge, between two moves, no move told
    expect(switchFlash('lessDisk', solve({ cut: false, leftMs: 3 * MIN }), true)).toBe(
      'Finishing move 179’s last merge (about 3 min left), then going on keeping only the newest moves',
    );
    expect(switchFlash('lessDisk', solve({ made: true, part: 0, cut: false }), true)).toBe(
      'Move 179 is done: saving the search, then going on keeping only the newest moves',
    );
    expect(switchFlash('lessDisk', solve(null), true)).toBe(
      'Finishing the move under way, then going on keeping only the newest moves',
    );
    expect(switchFlash('lessDisk', null, false)).toBe(
      'Pausing the search, then going on keeping only the newest moves',
    );
    // it cannot wait: paused now, the move searched again (but in its last merge)
    expect(switchFlash('lessDisk', solve({}, { canWait: false }), false)).toBe(
      'Pausing now (this search cannot wait for the end of the move): the 1 h 32 min of work on move 179 is searched again; then going on keeping only the newest moves',
    );
    expect(switchFlash('lessDisk', solve({ cut: false }), false)).toBe(
      'Finishing move 179’s last merge, then going on keeping only the newest moves',
    );
  });

  it('says so in Activity, counted on between progress reports', () => {
    // the choice named as its button is
    expect(switchWaitLine('lessDisk', solve())).toBe(
      'Switching to Use Less Disk (keeping only the newest moves) at the end of move 179: about 24 min left (1 h 32 min into the move)',
    );
    expect(switchWaitLine('lessDisk', solve(), 2 * MIN)).toBe(
      'Switching to Use Less Disk (keeping only the newest moves) at the end of move 179: about 22 min left (1 h 34 min into the move)',
    );
    expect(switchWaitLine('relaxed', solve({ leftMs: null, leftFrom: null }))).toBe(
      'Switching to Continue as Relaxed (the relaxed puzzle, keeping only the newest moves) at the end of move 179 (1 h 32 min into the move); how long it has left is not known yet.',
    );
    expect(switchWaitLine('lessDisk', solve(null))).toBe(
      'Switching to Use Less Disk (keeping only the newest moves) at the end of move 179.',
    );
    expect(SWITCH_TAG).toBe('solving, switching at move end');
    expect(switchTip(1179)).toBe(
      'The search switches at the end of move 1,179; press to pause at once instead',
    );
  });

  it('asks Pause Now, which drops the switch, or Keep Waiting, the default', () => {
    const q = switchPendingQuestion('lessDisk', solve());
    expect(q.title).toBe('Switch Waiting for the End of Move 179');
    expect(q.paragraphs).toEqual([
      'About 24 min of move 179 is left. Then the search goes on keeping only the newest moves.',
      'Pause Now pauses at once instead: the 1 h 32 min of work on move 179 is thrown away and searched again at Continue, and the switch to keeping only the newest moves is dropped: Continue carries the search on as it was. Keep Waiting goes on waiting for the switch.',
    ]);
    expect(q.buttons.map((b) => [b.key, b.label])).toEqual([
      ['now', 'Pause Now'],
      ['keepWaiting', 'Keep Waiting'],
    ]);
    expect(q.buttons.find((b) => b.default === true)?.key).toBe('keepWaiting');
    expect(q.buttons.find((b) => b.key === 'now')?.kind).toBe('danger');
    // nothing to throw away in its last merge or between two moves
    const merge = switchPendingQuestion('relaxed', solve({ cut: false, leftMs: 3 * MIN }));
    expect(merge.paragraphs[0]).toBe(
      'Move 179 is in its last merge: about 3 min of it is left. Then the search goes on keeping only the newest moves, as the relaxed puzzle.',
    );
    expect(merge.paragraphs[1]).toMatch(
      /^Pause Now pauses as soon as that merge is done, with nothing thrown away, and the switch to the relaxed puzzle is dropped/,
    );
    expect(
      switchPendingQuestion('lessDisk', solve({ made: true, part: 0, cut: false })).paragraphs[1],
    ).toMatch(/^Pause Now pauses at once, with nothing thrown away/);
    // a pause that keeps the move's work (D.8): it says so, the switch dropped all the same
    expect(
      switchPendingQuestion(
        'lessDisk',
        solve({ lostMs: 2000, kept: { workMs: 92 * MIN, bytes: 23e9 } }),
      ).paragraphs[1],
    ).toBe(
      'Pause Now pauses at once instead, saving move 179’s work so far, 23.0 GB, for Continue, which goes on with it, and the switch to keeping only the newest moves is dropped: Continue carries the search on as it was. Keep Waiting goes on waiting for the switch.',
    );
    expect(switchDroppedFlash('relaxed')).toBe(
      'Pausing now: the switch to the relaxed puzzle is dropped',
    );
    expect(switchDroppedFlash('lessDisk')).toBe(
      'Pausing now: the switch to keeping only the newest moves is dropped',
    );
  });
});

describe('a switch at its run’s end', () => {
  it('goes on with no close or one taken back or given up, holds for a close still waiting or over and not done', () => {
    expect(switchUnderClose('none')).toBe('go');
    expect(switchUnderClose('takeBack')).toBe('go');
    expect(switchUnderClose(null)).toBe('hold');
    // the close's Save may fail yet and give the close up: held, not dropped
    expect(switchUnderClose('ended')).toBe('hold');
    expect(switchUnderClose('now')).toBe('hold');
  });

  it('takes a run paused for it: at the end of its move as asked, or at once where it could not wait or a close cut it', () => {
    const waited = { waits: true, cutByClose: false };
    expect(switchTakes({ state: 'paused', pausedAtLevelEnd: true }, waited)).toBe(true);
    // paused for something else at that move's end (a disk stop), or by a
    // pause that wins (Pause Now dropped the switch already)
    expect(switchTakes({ state: 'paused', pausedAtLevelEnd: false }, waited)).toBe(false);
    // a close's Close Now cut it, then the close was taken back
    expect(
      switchTakes({ state: 'paused', pausedAtLevelEnd: false }, { ...waited, cutByClose: true }),
    ).toBe(true);
    // paused at once where it could not wait
    expect(
      switchTakes(
        { state: 'paused', pausedAtLevelEnd: false },
        { waits: false, cutByClose: false },
      ),
    ).toBe(true);
    // finished, aborted, failed
    for (const state of ['solved', 'idle', 'error']) {
      expect(
        switchTakes({ state, pausedAtLevelEnd: false }, { waits: false, cutByClose: false }),
      ).toBe(false);
    }
  });
});

describe('the run card’s Switch row', () => {
  const sw = (o: Partial<SwitchShown> = {}): SwitchShown => ({
    choice: 'lessDisk',
    waits: true,
    close: null,
    ...o,
  });
  const closing = (ending: CloseWaitEnd | null): SwitchShown['close'] => ({ ending });

  it('shows while the switch waits for the end of the move, and not otherwise', () => {
    expect(switchShown(sw(), true)).toBe('lessDisk');
    expect(switchShown(sw({ choice: 'relaxed' }), true)).toBe('relaxed');
    // no switch; one that paused at once (it could not wait)
    expect(switchShown(undefined, true)).toBeNull();
    expect(switchShown(sw({ waits: false }), true)).toBeNull();
    // the run stopping (its move ended, a pause or an abort asked) or being aborted
    expect(switchShown(sw(), false)).toBeNull();
    // a close holds it: waiting, or over and not done; back once it is taken back
    expect(switchShown(sw({ close: closing(null) }), true)).toBeNull();
    expect(switchShown(sw({ close: closing('ended') }), true)).toBeNull();
    expect(switchShown(sw({ close: closing('now') }), true)).toBeNull();
    expect(switchShown(sw({ close: closing('takeBack') }), true)).toBe('lessDisk');
  });

  it('names the choice and the move, short beside Activity, with Change Choice', () => {
    expect(SWITCH_ROW).toBe('Switch');
    expect(switchRowText('lessDisk', 52)).toBe('Use Less Disk, when move 52 ends');
    expect(switchRowText('relaxed', 1052)).toBe('Continue as Relaxed, when move 1,052 ends');
    expect(CHANGE_CHOICE.label).toBe('Change Choice');
    // never Activity's line word for word
    expect(switchWaitLine('lessDisk', solve())).not.toContain(switchRowText('lessDisk', 179));
  });
});

describe('Change Choice', () => {
  // optimized paths keeping every level from both ends, on a board that
  // fits a grid with the relaxed puzzle: both switches
  const optimized = run({ optimizedPaths: true });
  // a full search on such a board: Use Less Disk and Start Over
  const full = run({});

  it('says what is chosen and when it happens', () => {
    expect(changeChoiceText('relaxed', solve({ leftMs: 40 * MIN }))).toBe(
      'The search switches to Continue as Relaxed (the relaxed puzzle, keeping only the newest moves) at the end of move 179 (about 40 min left). Choose again:',
    );
    expect(changeChoiceText('lessDisk', solve({ leftMs: 40 * MIN }), 2 * MIN)).toBe(
      'The search switches to Use Less Disk (keeping only the newest moves) at the end of move 179 (about 38 min left). Choose again:',
    );
    expect(changeChoiceText('lessDisk', solve({ leftMs: null, leftFrom: null }))).toBe(
      'The search switches to Use Less Disk (keeping only the newest moves) at the end of move 179 (how long it has left is not known yet). Choose again:',
    );
    expect(changeChoiceText('lessDisk', solve({ leftMs: 500 }))).toBe(
      'The search switches to Use Less Disk (keeping only the newest moves) at the end of move 179 (it is taking longer than estimated). Choose again:',
    );
    expect(changeChoiceText('lessDisk', solve({ made: true, part: 0, cut: false }))).toBe(
      'The search switches to Use Less Disk (keeping only the newest moves) at the end of move 179 (the move is done). Choose again:',
    );
    expect(changeChoiceText('lessDisk', solve(null))).toBe(
      'The search switches to Use Less Disk (keeping only the newest moves) at the end of move 179. Choose again:',
    );
  });

  it('offers the notice’s rows again, the chosen one marked and the default, Keep Searching as Before last', () => {
    const notice = longSearchButtons({ ...optimized, canWait: true });
    const rows = changeChoiceButtons(optimized, 'relaxed');
    expect(rows.map((b) => [b.key, b.label])).toEqual([
      ['relaxed', 'Continue as Relaxed (chosen)'],
      ['lessDisk', 'Use Less Disk'],
      ['keep', 'Keep Searching as Before'],
    ]);
    expect(rows.filter((b) => b.default === true).map((b) => b.key)).toEqual(['relaxed']);
    // the same descriptions and details as the notice's
    for (const b of rows.slice(0, 2)) {
      const same = notice.find((x) => x.key === b.key);
      expect(b.description).toBe(same?.description);
      expect(b.details).toBe(same?.details);
    }
    expect(rows[2]?.description).toBe(
      'Takes the switch to Continue as Relaxed back. The search keeps running as it is, on past the end of the move, with nothing paused.',
    );
    // the other way round
    const less = changeChoiceButtons(optimized, 'lessDisk');
    expect(less.map((b) => b.label)).toEqual([
      'Continue as Relaxed',
      'Use Less Disk (chosen)',
      'Keep Searching as Before',
    ]);
    expect(less.find((b) => b.default === true)?.key).toBe('lessDisk');
    // a full search: Start Over where the notice offers it, no Relaxed
    expect(changeChoiceButtons(full, 'lessDisk').map((b) => b.key)).toEqual([
      'lessDisk',
      'startOver',
      'keep',
    ]);
    // the rows say the switch waits for the move's end, as it does, even
    // where the notice was shown when the run could not wait
    expect(changeChoiceButtons({ ...optimized, canWait: false }, 'lessDisk')[1]?.tip).toBe(
      'Keep this choice: the search switches at the end of the move under way',
    );
    expect(changeChoiceButtons({ ...optimized, canWait: false }, 'lessDisk')[0]?.tip).toBe(
      'Finish the move under way, then go on as the relaxed puzzle, keeping only the newest moves',
    );
  });

  it('does nothing for the switch chosen or Esc, and says what the others do', () => {
    expect(changeStep('relaxed', null)).toBe('none');
    expect(changeStep('relaxed', 'relaxed')).toBe('none');
    expect(changeStep('lessDisk', 'lessDisk')).toBe('none');
    expect(changeStep('relaxed', 'lessDisk')).toBe('switch');
    expect(changeStep('lessDisk', 'relaxed')).toBe('switch');
    expect(changeStep('lessDisk', 'startOver')).toBe('startOver');
    expect(changeStep('relaxed', 'keep')).toBe('keep');
  });

  it('changes the switch in place, with the other switch’s options', () => {
    const sw: { choice: LongSwitch; options: SolveOptions; run: LongSearchRun } = {
      choice: 'relaxed',
      options: longSwitchOptions(optimized, 'relaxed') ?? optimized.options,
      run: optimized,
    };
    const same = sw;
    expect(changeSwitchTo(sw, 'lessDisk')).toBe(true);
    expect(sw).toBe(same);
    expect(sw.choice).toBe('lessDisk');
    expect(sw.options).toEqual(longSwitchOptions(optimized, 'lessDisk'));
    expect(sw.options.sliding?.relaxed).not.toBe(true);
    expect(changeSwitchTo(sw, 'relaxed')).toBe(true);
    expect(sw.choice).toBe('relaxed');
    expect(sw.options).toEqual(longSwitchOptions(optimized, 'relaxed'));
    expect(sw.options.sliding?.relaxed).toBe(true);
  });

  it('flashes the new choice, or the switch taken back', () => {
    expect(switchChangedFlash('lessDisk', 52)).toBe(
      'The search now switches to Use Less Disk (keeping only the newest moves) at the end of move 52',
    );
    expect(switchChangedFlash('relaxed', 1052)).toBe(
      'The search now switches to Continue as Relaxed (the relaxed puzzle, keeping only the newest moves) at the end of move 1,052',
    );
    expect(switchTakenBackFlash('lessDisk')).toBe(
      'The switch to Use Less Disk is taken back: the search goes on as before',
    );
  });
});
