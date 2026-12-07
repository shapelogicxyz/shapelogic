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
// Now; no notice where none applies. What a choice does (the pause, then
// Continue with the switch's options; Abort, then Solve) is the
// workspace's. DOM-free, for the unit tests.

import type { SlidingOptions, SolveOptions } from '../../engine/api.generated.ts';
import { withSearchType } from './search-type.ts';
import { freeDiskOptions, withStorage } from './settings.ts';

/** The hours of Time used at which the notice comes. */
export const LONG_SEARCH_HOURS: readonly number[] = [5, 25];

const HOUR_MS = 3_600_000;

/**
 * Each problem's Time used as this page last saw it, to tell when a run
 * crosses one of LONG_SEARCH_HOURS. The first sight of a problem crosses
 * nothing: a solve opened (or a page reloaded) past a mark is not told it.
 */
export class LongSearchClock {
  private readonly last = new Map<string, number>();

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
    for (const h of LONG_SEARCH_HOURS) {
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

/** A button of the notice (shell/dialog.ts's DialogButton, kept apart from the DOM). */
export interface LongButton {
  key: LongChoice;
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
  return `This search has been running for ${String(hours)} hours (its Time used). These other ways of searching can be faster, or use less disk so the search can go on for longer.`;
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
  if (s.type === 'optimized' && s.every && s.bothEnds && run.boardRelaxed) {
    buttons.push({
      key: 'relaxed',
      label: 'Continue as Relaxed',
      tip: 'Finish the move under way, then go on as the relaxed puzzle, keeping only the newest moves',
      description:
        'Finishes the step under way, then carries on as a simplified search with fewer arrangements to try at each move, keeping only its latest steps: faster, and in far less disk. The solution may be a few moves longer than the shortest (the message at the end says how many at most), and if the puzzle has none the search may never finish.',
      details:
        'The relaxed puzzle lets a small piece that is alone in a cell of the grid be anywhere in that cell, so many arrangements count as one. The newest levels of the search are written again for it first, which can take a while on a big search. What the search saved before is deleted by itself once the new search has made its first move at each end; until then Abort goes back to it. The Relaxed puzzle box is ticked, as the problem’s search is the relaxed puzzle’s from then on.',
    });
  }
  if (s.every && s.bothEnds) {
    buttons.push({
      key: 'lessDisk',
      label: 'Use Less Disk',
      tip: 'Finish the move under way, then go on keeping only the newest moves',
      description:
        'Finishes the step under way, then carries on keeping only its latest steps, in far less disk, so it can go on much longer. The solution is just as short, but if the puzzle has none the search may never finish.',
      details:
        'This is what Free Disk and Continue does when the disk fills, done now. From the move it has reached the search keeps only its newest few levels at each end instead of every level it made. What it no longer needs is deleted by itself once the new search has made its first move at each end; until then Abort goes back to it. It saves disk rather than time, and the search can no longer prove that a puzzle has no solution.',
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
