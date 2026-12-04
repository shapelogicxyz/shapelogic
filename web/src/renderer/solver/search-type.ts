// SPDX-License-Identifier: GPL-3.0-or-later
//
// The search types Solve offers on a sliding board that fits a grid
// (run-questions.ts askSearchType): the full search, optimized paths
// (decision 0029) and, with nested slides, Efficiency mode (decision 0049),
// told as they fit together (docs/SLIDE-RELAXED-SWITCH-PLAN.md, "How the
// search types fit together": Efficiency mode is optimized paths stored in
// less disk, with the relaxed puzzle, and a search begun with optimized
// paths can be carried on in it later); the dialog's words, and the
// options each sends. Kept apart from the
// dialog so that both are tested without one.

import type { SolveOptions } from '../../engine/api.generated.ts';
import { LABEL } from './option-text.ts';
import { withEfficiency, withOptimizedPaths } from './settings.ts';

/** Which search a sliding solve makes on a board that fits a grid. */
export type SearchType = 'full' | 'optimized' | 'efficiency';

/**
 * The words of Choose Search Type: the board's grid, the stops with it and
 * without, and each type the dialog offers (Efficiency mode only with
 * nested slides, else why it is missing).
 */
export function searchTypeText(
  grid: number,
  stops: number,
  gridStops: number,
  nested: boolean,
): string {
  const n = (x: number): string => x.toLocaleString('en-US');
  const ways = nested ? 'three ways' : 'two ways';
  const full = `Full Search: every piece may stop anywhere it can slide to (${n(stops)} places). It finds the fewest moves, or proves there is no solution, but it is the largest and slowest search, and it keeps every move it makes on disk.`;
  const optimized = `Optimized Paths: every piece stops only on the grid: blocks on its lines, smaller pieces where they fit in a block’s hole or where they start or end (${n(gridStops)} places). The search is far smaller and faster, but a solution it finds may have more moves than the fewest, and if it finds none a full search may still find one.`;
  const efficiency = nested
    ? `Efficiency Mode: optimized paths stored in far less disk, for a puzzle whose every piece has a goal, with the relaxed puzzle for a little more depth. It keeps only its newest moves on disk (about a sixth of the disk on a long search) and stores each arrangement in fewer bytes, and it lets a small piece alone in a cell be anywhere in it, so it has fewer arrangements to search and can go many moves deeper. A solution may have a few more moves than optimized paths would find (the note says how many at most). A search begun with Optimized Paths can be carried on in Efficiency mode later from where it is (Continue with Efficiency mode ticked), at little cost: so Efficiency mode is the one to start in only for a search expected to be very long. Once in it, a search cannot go back.`
    : `${LABEL.efficiency}, for long searches that would fill the disk, needs Allow Nested Slides.`;
  const skip = nested
    ? `To skip this question, turn on ${LABEL.optimizedPaths} in the Search Options: ${LABEL.efficiency} there then says whether Efficiency mode is used.`
    : `To use optimized paths without being asked, turn on ${LABEL.optimizedPaths} in the Search Options.`;
  return `This board fits a ${String(grid)}-cell grid, so it can be searched ${ways}.\n\n${full}\n\n${optimized}\n\n${efficiency}\n\n${skip}`;
}

/** A sliding solve's options for the search type chosen, for that solve only. */
export function withSearchType(o: SolveOptions, type: SearchType): SolveOptions {
  switch (type) {
    case 'full':
      return withOptimizedPaths(o, false);
    case 'optimized':
      return withEfficiency(withOptimizedPaths(o, true), false);
    case 'efficiency':
      return withEfficiency(withOptimizedPaths(o, true), true);
  }
}
