// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Solver's notice when a sliding search has run a long time: once its
// Time used (solve.progress's usedMs, across pauses and earlier runs)
// crosses 5 hours, and again 25 hours, while it runs in this page. It
// offers the other ways of searching that suit the search under way, each
// with a plain description beside it (the rows of shell/dialog.ts):
// Continue as Relaxed (Optimized Paths keeping every level, on a board that
// has the relaxed puzzle: the switch Free Disk and Continue as Relaxed
// makes at the disk stop), Use Less Disk (a search keeping every level from
// both ends: Free Disk and Continue keeping the type), Start Over with
// Optimized Paths (a full search on a board that fits a grid), and Skip for
// Now; no notice where none applies. A switch waits for the end of the
// move under way where the search can (solve.pauseAtLevelEnd, then
// Continue with the switch's options: nothing is searched again), and
// pauses at once where it cannot (the move under way searched again);
// these are its words (docs/PLAN_FINISHED/SLIDE-RESUME-PAUSE-PLAN.md step
// 5.4): the flash, the Activity line while it waits, the question Pause
// asks meanwhile (Pause Now, which drops the switch, or Keep Waiting), and
// the run card's Switch row with its Change Choice button, which opens the
// notice's choices again (the switch under way marked as chosen, Keep
// Searching as Before in Skip for Now's place). What a choice does (the
// calls; Abort, then Solve) is the workspace's. DOM-free, for the unit
// tests.

import type { SlidingOptions, SolveOptions } from '../../engine/api.generated.ts';
import type { CloseWaitEnd } from './close-wait.ts';
import { keptNow, movePhase, pendingLeft, timeText, waitingTail } from './move-end-text.ts';
import type { MoveEndQuestion, MoveEndSolve } from './move-end-text.ts';
import { durationText } from './performance.ts';
import { withSearchType } from './search-type.ts';
import { freeDiskOptions, withStorage } from './settings.ts';

/** The hours of Time used at which the notice comes. */
export const LONG_SEARCH_HOURS: readonly number[] = [5, 25];

const HOUR_MS = 3_600_000;

/**
 * The hours of Time used at which the notice comes, from the page's
 * address: its `longSearchAfter` parameter in seconds
 * (SHAPELOGIC_LONG_SEARCH_SECONDS, which the main process passes in, for
 * the e2e tests) for the first, five times that for the second, as 5 and
 * 25 hours are; else LONG_SEARCH_HOURS.
 */
export function longSearchHours(search: string): readonly number[] {
  const v = new URLSearchParams(search).get('longSearchAfter');
  const s = v === null || v.trim() === '' ? Number.NaN : Number(v);
  return Number.isFinite(s) && s > 0 ? [s / 3600, (5 * s) / 3600] : LONG_SEARCH_HOURS;
}

/**
 * Each problem's Time used as this page last saw it, to tell when a run
 * crosses one of LONG_SEARCH_HOURS. The first sight of a problem crosses
 * nothing: a solve opened (or a page reloaded) past a mark is not told it.
 */
export class LongSearchClock {
  private readonly last = new Map<string, number>();
  private readonly hours: readonly number[];

  /** `hours`: the marks (longSearchHours). */
  constructor(hours: readonly number[] = LONG_SEARCH_HOURS) {
    this.hours = hours;
  }

  /**
   * A problem's Time used now: the mark it crossed since it was last seen
   * (the higher where it crossed two), else null.
   */
  seen(problem: string, usedMs: number): number | null {
    const was = this.last.get(problem);
    this.last.set(problem, usedMs);
    if (was === undefined) {
      return null;
    }
    let crossed: number | null = null;
    for (const h of this.hours) {
      if (was < h * HOUR_MS && usedMs >= h * HOUR_MS) {
        crossed = h;
      }
    }
    return crossed;
  }

  /** Forgets every problem (a new document: its ids may be the old ones'). */
  clear(): void {
    this.last.clear();
  }
}

/** Whether Time used is still past a mark it crossed (not a new solve begun since). */
export function stillPast(usedMs: number, hours: number): boolean {
  return usedMs >= hours * HOUR_MS;
}

/** What the notice knows of the search under way. */
export interface LongSearchRun {
  /** The options the run was launched with (its storage among them). */
  options: SolveOptions;
  /** The grid the board fits (sliding.gridAdvice's grid; 0: none). */
  grid: number;
  /** Whether the board has the relaxed puzzle (sliding.gridAdvice's relaxed). */
  boardRelaxed: boolean;
  /**
   * Whether a piece may end anywhere (pieceWithoutGoal): the search goes
   * from the start alone, and no switch to newest moves only takes it.
   */
  noGoal?: boolean;
  /**
   * Whether the run can wait for the end of the move under way
   * (SolveProgress.slideCanWait as the notice is shown; true when not
   * given): a switch then finishes the move first, else pauses at once.
   */
  canWait?: boolean;
}

/**
 * Whether a board's starts and goals leave a piece without a goal (the
 * user guide's "a piece that may end anywhere", which the search makes
 * from the start alone): a piece with more copies placed at starts than at
 * goals, as sliding.tray's placed lists them.
 */
export function pieceWithoutGoal(placed: readonly { piece: string; goal: boolean }[]): boolean {
  const count = new Map<string, number>();
  for (const p of placed) {
    count.set(p.piece, (count.get(p.piece) ?? 0) + (p.goal ? -1 : 1));
  }
  return [...count.values()].some((n) => n > 0);
}

/** What a button of the notice answers. */
export type LongChoice = 'relaxed' | 'lessDisk' | 'startOver' | 'skip';

/**
 * What a button of Change Choice answers: a choice of the notice, or Keep
 * Searching as Before (the switch taken back) in Skip for Now's place.
 */
export type ChangeChoice = Exclude<LongChoice, 'skip'> | 'keep';

/** A button of the notice (shell/dialog.ts's DialogButton, kept apart from the DOM). */
export interface LongButton<K extends string = LongChoice> {
  key: K;
  label: string;
  default?: boolean;
  tip: string;
  description: string;
  details?: string;
}

/** The dialog's title. */
export const LONG_SEARCH_TITLE = 'This Search Is Taking a Long Time';

/** The words above the buttons. */
export function longSearchText(hours: number): string {
  const time = Number.isInteger(hours)
    ? `${String(hours)} hours`
    : durationText(Math.round(hours * HOUR_MS));
  return `This search has been running for ${time} (its Time used). These other ways of searching can be faster, or use less disk so the search can go on for longer.`;
}

/**
 * What the search under way is: its type (full, optimized paths, or the
 * relaxed puzzle on a board that has it), whether it keeps every level
 * (not only its newest moves), and whether it goes from both ends: nested
 * slides, not partly nested, and no piece without a goal.
 */
function searchOf(run: LongSearchRun): {
  type: 'full' | 'optimized' | 'relaxed';
  every: boolean;
  bothEnds: boolean;
} {
  const s: SlidingOptions = run.options.sliding ?? {};
  const optimized = s.optimizedPaths === true;
  return {
    type: !optimized ? 'full' : s.relaxed === true && run.boardRelaxed ? 'relaxed' : 'optimized',
    every: s.newestOnly !== true && s.efficiency !== true,
    bothEnds: s.nestedSlides === true && s.partialNested !== true && run.noGoal !== true,
  };
}

/**
 * The notice's buttons for the search under way, Skip for Now last (the
 * default: the notice comes unasked, so Enter changes nothing); none where
 * nothing applies (then no notice is shown): Continue as Relaxed for
 * Optimized Paths keeping every level on a board that has the relaxed
 * puzzle; Use Less Disk for any search keeping every level from both ends;
 * Start Over with Optimized Paths for a full search on a board that fits a
 * grid.
 */
export function longSearchButtons(run: LongSearchRun): LongButton[] {
  if (run.options.sliding === undefined) {
    return [];
  }
  const s = searchOf(run);
  const buttons: LongButton[] = [];
  const waits = run.canWait !== false;
  // what a switch does with the move under way, by whether it can wait for its end
  const first = waits
    ? 'Finish the move under way, then go on'
    : 'Pause now (the move under way is searched again), then go on';
  const does = waits
    ? 'Waits for the end of the move under way (nothing is searched again), then carries on'
    : 'Stops the move under way at once (its work is searched again: this search cannot wait for the move’s end), then carries on';
  const meanwhile = waits
    ? ' The search goes on until the move under way ends, the status line saying how long that is; Pause meanwhile pauses at once instead, and drops the switch.'
    : '';
  if (s.type === 'optimized' && s.every && s.bothEnds && run.boardRelaxed) {
    buttons.push({
      key: 'relaxed',
      label: SWITCH_LABEL.relaxed,
      tip: `${first} as the relaxed puzzle, keeping only the newest moves`,
      description: `${does} as a simplified search with fewer arrangements to try at each move, keeping only its newest moves: faster, and in far less disk. The solution may be a few moves longer than the shortest (the message at the end says how many at most), and if the puzzle has none the search may never finish.`,
      details: `The relaxed puzzle lets a small piece that is alone in a cell of the grid be anywhere in that cell, so many arrangements count as one.${meanwhile} The newest levels of the search are written again for it first, which can take a while on a big search. What the search saved before is deleted by itself once the new search has made its first move at each end; until then Abort goes back to it. The Relaxed puzzle box is ticked, as the problem’s search is the relaxed puzzle’s from then on.`,
    });
  }
  if (s.every && s.bothEnds) {
    buttons.push({
      key: 'lessDisk',
      label: SWITCH_LABEL.lessDisk,
      tip: `${first} keeping only the newest moves`,
      description: `${does} keeping only its newest moves, in far less disk, so it can go on much longer. The solution is just as short, but if the puzzle has none the search may never finish.`,
      details: `This is what Free Disk and Continue does when the disk fills, done now.${meanwhile} From the move it has reached the search keeps only its newest few levels at each end instead of every level it made. What it no longer needs is deleted by itself once the new search has made its first move at each end; until then Abort goes back to it. It saves disk rather than time, and the search can no longer prove that a puzzle has no solution.`,
    });
  }
  if (s.type === 'full' && run.grid > 0) {
    buttons.push({
      key: 'startOver',
      label: 'Start Over with Optimized Paths',
      tip: 'Throw this search away and solve again with optimized paths',
      description:
        'Throws this search away and solves again from the first move, with pieces stopping only on the board’s grid. That search is far smaller: often hours become minutes. The solution may have a few more moves than the fewest, and if it finds none, that proves nothing.',
      details: `Optimized Paths: this board fits a ${String(run.grid)}-cell grid, and every piece stops only on it: blocks on its lines, smaller pieces where they fit in a block’s hole or where they start or end. The search under way, a full search, tries every place a piece can slide to. The time it has used is lost. If optimized paths find no solution, Solve again and choose Full Search.`,
    });
  }
  if (buttons.length === 0) {
    return [];
  }
  buttons.push({
    key: 'skip',
    label: 'Skip for Now',
    default: true,
    tip: 'Close this message; the search keeps running',
    description: 'Closes this message. The search keeps running as it is.',
  });
  return buttons;
}

/** The id of the Change Choice box (the e2e tests find it by it; closed by itself as its switch ends). */
export const CHANGE_CHOICE_DIALOG = 'longSearchChange';

/**
 * The buttons of Change Choice, the notice's again while its switch `chosen`
 * waits for the end of the move: the same rows and words (the run can wait,
 * or the switch would not be waiting), the chosen one marked "(chosen)" and
 * the default (so Enter, like Esc, changes nothing), and Keep Searching as
 * Before last, in Skip for Now's place: the switch taken back, the search
 * going on as it was with nothing paused.
 */
export function changeChoiceButtons(
  run: LongSearchRun,
  chosen: LongSwitch,
): LongButton<ChangeChoice>[] {
  const rows: LongButton<ChangeChoice>[] = [];
  for (const b of longSearchButtons({ ...run, canWait: true })) {
    if (b.key === 'skip') {
      continue;
    }
    // (only Skip for Now is the notice's default)
    rows.push(
      b.key === chosen
        ? {
            ...b,
            key: b.key,
            label: `${b.label} (chosen)`,
            default: true,
            tip: 'Keep this choice: the search switches at the end of the move under way',
          }
        : { ...b, key: b.key },
    );
  }
  rows.push({
    key: 'keep',
    label: 'Keep Searching as Before',
    tip: 'Take the switch back: the search goes on as it was, nothing paused',
    description: `Takes the switch to ${SWITCH_LABEL[chosen]} back. The search keeps running as it is, on past the end of the move, with nothing paused.`,
  });
  return rows;
}

/**
 * The words of Change Choice above its rows: what is chosen and when it
 * happens ("The search switches to Use Less Disk (keeping only the newest
 * moves) at the end of move 52 (about 40 min left). Choose again:"), the
 * time left counted down `elapsedMs` after the progress was read.
 */
export function changeChoiceText(k: LongSwitch, s: MoveEndSolve, elapsedMs = 0): string {
  const m = s.move;
  const level = m?.level ?? s.depth + 1;
  let left = '';
  if (m !== null) {
    if (m.made || m.part === 0) {
      left = ' (the move is done)';
    } else if (m.leftMs === null) {
      left = ' (how long it has left is not known yet)';
    } else {
      const ms = m.leftMs - elapsedMs;
      left = ms < 1000 ? ' (it is taking longer than estimated)' : ` (about ${timeText(ms)} left)`;
    }
  }
  return `The search switches to ${switchNamed(k)} at the end of move ${n(level)}${left}. Choose again:`;
}

/**
 * The options a switch of the notice continues the paused search with:
 * Continue as Relaxed and Use Less Disk, those of Free Disk and Continue
 * (as the relaxed puzzle, or keeping the type); null for the others.
 */
export function longSwitchOptions(run: LongSearchRun, choice: LongChoice): SolveOptions | null {
  if (choice === 'relaxed' || choice === 'lessDisk') {
    return freeDiskOptions(run.options, choice === 'relaxed');
  }
  return null;
}

/**
 * The options Start Over solves with: the run's as Optimized Paths (not the
 * relaxed puzzle), kept as a new Solve keeps them: only the newest moves
 * where the run kept them from the first move, else every level (a run
 * made by a switch begins again keeping every level).
 */
export function startOverOptions(o: SolveOptions): SolveOptions {
  const s: SlidingOptions = o.sliding ?? {};
  const fromFirst =
    s.newestOnly === true && s.windowFromSaved !== true && s.relaxedFromWindow !== true;
  return withSearchType(withStorage(o, fromFirst ? 'newest' : 'full'), 'optimized');
}

/** A switch of the notice: Continue as Relaxed or Use Less Disk. */
export type LongSwitch = 'relaxed' | 'lessDisk';

/** A switch's button, as the notice labels it. */
export const SWITCH_LABEL: Readonly<Record<LongSwitch, string>> = {
  relaxed: 'Continue as Relaxed',
  lessDisk: 'Use Less Disk',
};

/**
 * A switch named as its button is, with what it does: "Use Less Disk
 * (keeping only the newest moves)", "Continue as Relaxed (the relaxed
 * puzzle, keeping only the newest moves)".
 */
export function switchNamed(k: LongSwitch): string {
  return k === 'relaxed'
    ? `${SWITCH_LABEL.relaxed} (the relaxed puzzle, keeping only the newest moves)`
    : `${SWITCH_LABEL.lessDisk} (keeping only the newest moves)`;
}

/** "1,234". */
const n = (x: number): string => x.toLocaleString('en-US');

/** How the search goes on after a switch: "keeping only the newest moves", "…, as the relaxed puzzle". */
export function switchGoesOn(k: LongSwitch): string {
  return k === 'relaxed'
    ? 'keeping only the newest moves, as the relaxed puzzle'
    : 'keeping only the newest moves';
}

/** What a switch switches to, as a noun: "keeping only the newest moves", "the relaxed puzzle". */
function switchTo(k: LongSwitch): string {
  return k === 'relaxed' ? 'the relaxed puzzle' : 'keeping only the newest moves';
}

/**
 * The flash as a switch is asked: with the run waiting for the end of the
 * move under way (`waits`), the move and the time left ("Finishing move
 * 179 (about 24 min left), then going on keeping only the newest moves");
 * where it cannot wait, that the search pauses now and the move under way
 * is searched again (unless only its last merge is left, or no move is
 * under way). `s` is the run's record from its last progress (null before
 * the first).
 */
export function switchFlash(k: LongSwitch, s: MoveEndSolve | null, waits: boolean): string {
  const then = `then going on ${switchGoesOn(k)}`;
  const m = s?.move ?? null;
  if (m === null) {
    return waits ? `Finishing the move under way, ${then}` : `Pausing the search, ${then}`;
  }
  const level = n(m.level);
  const phase = movePhase(m, s?.phase ?? null);
  if (phase === 'between') {
    return `Move ${level} is done: saving the search, ${then}`;
  }
  if (phase === 'lastMerge') {
    const left = waits && m.leftMs !== null ? ` (about ${timeText(m.leftMs)} left)` : '';
    return `Finishing move ${level}’s last merge${left}, ${then}`;
  }
  if (!waits) {
    return `Pausing now (this search cannot wait for the end of the move): the ${timeText(m.lostMs)} of work on move ${level} is searched again; ${then}`;
  }
  const left =
    m.leftMs === null
      ? 'how long it has left is not known yet'
      : `about ${timeText(m.leftMs)} left`;
  return `Finishing move ${level} (${left}), ${then}`;
}

/**
 * The Activity line (and the status line's) while a switch waits for the
 * end of the move: the move, the time left counted down and the time into
 * the move counted on `elapsedMs` after the progress was read.
 */
export function switchWaitLine(k: LongSwitch, s: MoveEndSolve, elapsedMs = 0): string {
  const level = s.move?.level ?? s.depth + 1;
  return waitingTail(`Switching to ${switchNamed(k)} at the end of move ${n(level)}`, s, elapsedMs);
}

/**
 * What decides whether a switch under way is shown as waiting for the end
 * of the move (the workspace's SwitchUnderWay).
 */
export interface SwitchShown {
  choice: LongSwitch;
  /** It waits for the end of the move (solve.pauseAtLevelEnd), not paused at once. */
  waits: boolean;
  /** A close that waited for the end of the move asked meanwhile, and how it ended (null: not yet). */
  close: { readonly ending: CloseWaitEnd | null } | null;
}

/**
 * The switch shown as waiting for the end of the move (the tag, Activity,
 * the Pause button, the run card's Switch row and its Change Choice): one
 * that waits, while the run's pause waits and is shown so (`pausePending`:
 * not once the run is stopping or being aborted), and not while a close
 * holds it (the close's banner and Pause's own words show then) unless
 * that close was taken back; else null.
 */
export function switchShown(sw: SwitchShown | undefined, pausePending: boolean): LongSwitch | null {
  if (sw === undefined || !sw.waits || !pausePending) {
    return null;
  }
  return sw.close === null || sw.close.ending === 'takeBack' ? sw.choice : null;
}

/**
 * What a Change Choice answer does to the switch `chosen`: nothing (the
 * same switch, or Esc), the other switch made in place (`switch`), Start
 * Over, or the switch taken back (`keep`).
 */
export function changeStep(
  chosen: LongSwitch,
  c: ChangeChoice | null,
): 'none' | 'switch' | 'startOver' | 'keep' {
  if (c === null || c === chosen) {
    return 'none';
  }
  return c === 'relaxed' || c === 'lessDisk' ? 'switch' : c;
}

/**
 * The switch under way changed to `k` in place (the same object: the
 * workspace knows a switch by its identity), with the options `k` continues
 * the search with; false, nothing changed, where `k` has none.
 */
export function changeSwitchTo(
  sw: { choice: LongSwitch; options: SolveOptions; readonly run: LongSearchRun },
  k: LongSwitch,
): boolean {
  const options = longSwitchOptions(sw.run, k);
  if (options === null) {
    return false;
  }
  sw.choice = k;
  sw.options = options;
  return true;
}

/** The run card's row while a switch waits for the end of the move: its key. */
export const SWITCH_ROW = 'Switch';

/**
 * The row's words beside its Change Choice button, short beside Activity's
 * line: "Use Less Disk, when move 52 ends".
 */
export function switchRowText(k: LongSwitch, level: number): string {
  return `${SWITCH_LABEL[k]}, when move ${n(level)} ends`;
}

/** The row's button, which opens the notice's choices again (`changeChoiceButtons`). */
export const CHANGE_CHOICE = {
  label: 'Change Choice',
  tip: 'Choose again how the search goes on: the other ways of searching, or on as before',
} as const;

/** The flash when Change Choice picks the other switch: the new choice and when. */
export function switchChangedFlash(k: LongSwitch, level: number): string {
  return `The search now switches to ${switchNamed(k)} at the end of move ${n(level)}`;
}

/** The flash when Change Choice's Keep Searching as Before takes the switch back. */
export function switchTakenBackFlash(k: LongSwitch): string {
  return `The switch to ${SWITCH_LABEL[k]} is taken back: the search goes on as before`;
}

/** The run card's tag while a switch waits for the end of the move. */
export const SWITCH_TAG = 'solving, switching at move end';

/** The Pause button's tip while a switch waits for the end of move `level`. */
export function switchTip(level: number): string {
  return `The search switches at the end of move ${n(level)}; press to pause at once instead`;
}

/**
 * The question Pause asks while a switch waits for the end of the move:
 * Pause Now (danger), which pauses at once and drops the switch, or Keep
 * Waiting (the default; Esc). No take-back: the switch was asked for.
 */
export function switchPendingQuestion(k: LongSwitch, s: MoveEndSolve): MoveEndQuestion {
  const m = s.move;
  const level = m?.level ?? s.depth + 1;
  const phase = m === null ? 'expansion' : movePhase(m, s.phase);
  const now =
    m?.cut === true
      ? m.kept !== null
        ? `Pause Now pauses at once instead${keptNow(m, phase)}`
        : `Pause Now pauses at once instead: the ${timeText(m.lostMs)} of work on move ${n(level)} is thrown away and searched again at Continue`
      : phase === 'lastMerge'
        ? 'Pause Now pauses as soon as that merge is done, with nothing thrown away'
        : 'Pause Now pauses at once, with nothing thrown away';
  return {
    title: `Switch Waiting for the End of Move ${n(level)}`,
    paragraphs: [
      `${pendingLeft(s)} Then the search goes on ${switchGoesOn(k)}.`,
      `${now}, and the switch to ${switchTo(k)} is dropped: Continue carries the search on as it was. Keep Waiting goes on waiting for the switch.`,
    ],
    buttons: [
      {
        key: 'now',
        label: 'Pause Now',
        kind: 'danger',
        tip: 'Pause at once, dropping the switch',
      },
      {
        key: 'keepWaiting',
        label: 'Keep Waiting',
        kind: 'pri',
        default: true,
        tip: `Go on waiting for the end of move ${n(level)}, then switch`,
      },
    ],
  };
}

/** The flash when Pause Now drops a switch that waited for the end of the move. */
export function switchDroppedFlash(k: LongSwitch): string {
  return `Pausing now: the switch to ${switchTo(k)} is dropped`;
}

/**
 * What a close that waited for the end of the move (close-wait.ts), asked
 * while a switch waited, does to the switch once its run has ended: with
 * no close (`none`) or one taken back or given up (Don't Close; its Save
 * failed), the switch goes on (`go`); with the close still waiting for
 * other runs, or over (every run ended, or Close Now) and not done yet, the
 * run stays paused for the close's Save, the switch held (`hold`): switched
 * yet if the close is taken back or given up (Audit B's finding 1: it used
 * to be dropped once the wait was over, and a Save that failed lost it).
 */
export function switchUnderClose(close: 'none' | CloseWaitEnd | null): 'go' | 'hold' {
  return close === 'none' || close === 'takeBack' ? 'go' : 'hold';
}

/**
 * Whether a switch's run, ended, paused for the switch and is continued
 * with its options: paused at the end of its move as asked
 * (pausedAtLevelEnd), or at once where it could not wait or a close cut it
 * (then taken back); not one that finished, failed, was aborted, or paused
 * for something else (a disk stop at that move's end, which the disk
 * stop's own question answers).
 */
export function switchTakes(
  ended: { state: string; pausedAtLevelEnd: boolean },
  sw: { waits: boolean; cutByClose: boolean },
): boolean {
  return ended.state === 'paused' && (!sw.waits || sw.cutByClose || ended.pausedAtLevelEnd);
}
