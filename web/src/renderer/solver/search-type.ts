// SPDX-License-Identifier: GPL-3.0-or-later
//
// The search types Solve offers on a sliding board that fits a grid
// (run-questions.ts askSearchType): the full search, optimized paths
// (decision 0029) and, with nested slides where the board has the relaxed
// puzzle, Relaxed (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, "The model": the
// type is what is searched, the only thing that can change the answer; how
// it is stored is not a type: Settings ▸ Solver, and the switch at a disk
// stop); the dialog's words, and the options each sends. Kept apart from
// the dialog so that both are tested without one.

import type { SolveOptions } from '../../engine/api.generated.ts';
import { LABEL } from './option-text.ts';
import { withOptimizedPaths, withRelaxed } from './settings.ts';

/** Which search a sliding solve makes on a board that fits a grid. */
export type SearchType = 'full' | 'optimized' | 'relaxed';

/** What the dialog knows of the board (sliding.gridAdvice) and the options. */
export interface SearchTypeBoard {
  grid: number;
  stops: number;
  gridStops: number;
  /** With nested slides (the relaxed puzzle needs them). */
  nested: boolean;
  /** The board has the relaxed puzzle (gridAdvice's relaxed). */
  relaxed: boolean;
  /** Why it has none (gridAdvice's relaxedWhy), or null. */
  relaxedWhy: string | null;
}

/** Whether the dialog offers Relaxed: with nested slides on a board that has the relaxed puzzle. */
export function offersRelaxed(b: Pick<SearchTypeBoard, 'nested' | 'relaxed'>): boolean {
  return b.nested && b.relaxed;
}

/**
 * The words of Choose Search Type: the board's grid, the stops with it and
 * without, and each type the dialog offers (Relaxed only with nested slides
 * on a board that has the relaxed puzzle, else why it is missing).
 */
export function searchTypeText(b: SearchTypeBoard): string {
  const n = (x: number): string => x.toLocaleString('en-US');
  const three = offersRelaxed(b);
  const ways = three ? 'three ways' : 'two ways';
  const full = `Full Search: every piece may stop anywhere it can slide to (${n(b.stops)} places). It finds the fewest moves, or proves there is no solution, but it is the largest and slowest search.`;
  const optimized = `Optimized Paths: every piece stops only on the grid: blocks on its lines, smaller pieces where they fit in a block’s hole or where they start or end (${n(b.gridStops)} places). The search is far smaller and faster, but a solution it finds may have more moves than the fewest, and if it finds none a full search may still find one.`;
  const relaxed = three
    ? 'Relaxed: optimized paths where a small piece alone in a cell of the grid may be anywhere in it, so there are fewer arrangements to search (about a third fewer) and the search can go deeper. A solution may have a few more moves than optimized paths would find (the note says how many at most). A search begun with Optimized Paths can be carried on as the relaxed puzzle later from where it is (Continue with Relaxed puzzle ticked), or at its disk stop.'
    : b.nested
      ? `Relaxed is not offered: this board has no relaxed puzzle${b.relaxedWhy === null ? '' : ` (${b.relaxedWhy})`}.`
      : `Relaxed, which lets a small piece alone in a cell be anywhere in it, needs ${LABEL.nestedSlides}.`;
  const storage =
    'However it is searched, the search keeps every move on disk while there is room, and asks at its disk stop whether to go on keeping only the newest moves (Settings ▸ Solver says what it does then, and whether to keep only the newest moves from the first move).';
  const skip = three
    ? `To skip this question, turn on ${LABEL.optimizedPaths} in the Search Options: ${LABEL.relaxed} there then says whether the relaxed puzzle is used.`
    : `To use optimized paths without being asked, turn on ${LABEL.optimizedPaths} in the Search Options.`;
  return `This board fits a ${String(b.grid)}-cell grid, so it can be searched ${ways}.\n\n${full}\n\n${optimized}\n\n${relaxed}\n\n${storage}\n\n${skip}`;
}

/** A sliding solve's options for the search type chosen, for that solve. */
export function withSearchType(o: SolveOptions, type: SearchType): SolveOptions {
  switch (type) {
    case 'full':
      return withOptimizedPaths(o, false);
    case 'optimized':
      return withRelaxed(withOptimizedPaths(o, true), false);
    case 'relaxed':
      return withRelaxed(withOptimizedPaths(o, true), true);
  }
}
