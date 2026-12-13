// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words of Manage solutions ▸ Remove swaps of 2 similar pieces and
// Remove swaps of 2 or 3 similar pieces (docs/PLAN_REVIEW/
// SWAP-DEDUPLICATION-PLAN.md, stage 4): the question over solution.swaps'
// groups ("Remove 32 solutions?", how many groups the list forms, that the
// first of each in the list stays) and, behind its Details fold, a line
// for each solution that goes: the one it is like, turned or seen in a
// mirror, and the pieces that lie otherwise ("#3: #2 with 24 x 25 and
// 20 x 25 swapped"). Solutions are named by their numbers as the list
// shows them. Then what becomes of the groups a comparison run as a job
// brings once the user may have moved on (swapsOffer). DOM-free, for the
// unit tests.

import type { SwapPiece, SwapRemoved, SwapsFound } from '../../engine/api.generated.ts';

/** How many pieces may differ: Remove swaps of 2 similar pieces, or of 2 or 3. */
export type SwapLimit = 2 | 3;

/** The flash when no solution would go. */
export const NO_SWAPS = 'No swapped solutions';

/** The question's action. */
export const SWAPS_OK = 'Remove';

/** Details lists at most this many solutions, then how many more go. */
export const SWAPS_DETAIL_LINES = 500;

/** "1,234". */
const n = (x: number): string => x.toLocaleString('en-US');

/** "1 solution", "32 solutions". */
const solutions = (k: number): string => `${n(k)} solution${k === 1 ? '' : 's'}`;

/** "2 similar pieces", "2 or 3 similar pieces". */
function piecesText(limit: SwapLimit): string {
  return limit === 2 ? '2 similar pieces' : '2 or 3 similar pieces';
}

/** A piece as the Details names it: its name, or its label where it has none. */
function pieceName(p: SwapPiece): string {
  return p.name === '' ? p.label : p.name;
}

/** "A", "A and B", "A, B and C". */
function andList(names: readonly string[]): string {
  return names.length <= 1
    ? (names[0] ?? '')
    : `${names.slice(0, -1).join(', ')} and ${names.at(-1) ?? ''}`;
}

/** The question: its title and its text. */
export interface SwapsQuestion {
  title: string;
  text: string;
  /** The words behind its Details fold: a line for each solution that goes. */
  details: string;
}

/**
 * One line of the Details: "#k: #j with A and B swapped", "#k: #j
 * mirrored, with A and B swapped", "#k: #j turned, with A moved", "#k: #j
 * with A, B and C rearranged"; a copy by a turn alone "#k: #j turned" (or
 * mirrored). `numberOf` gives a solution's number as the list shows it.
 */
export function swapLine(r: SwapRemoved, numberOf: (id: string) => string): string {
  const seen = r.mirrored ? 'mirrored' : r.turned ? 'turned' : '';
  const head = `#${numberOf(r.solution)}: #${numberOf(r.like)}`;
  const names = r.pieces.map(pieceName);
  if (names.length === 0) {
    // (a copy as it is cannot be saved twice; said plainly if it ever is)
    return seen === '' ? `${head}, the same` : `${head} ${seen}`;
  }
  const how = names.length === 1 ? 'moved' : names.length === 2 ? 'swapped' : 'rearranged';
  return `${head}${seen === '' ? '' : ` ${seen},`} with ${andList(names)} ${how}`;
}

/** The Details: a line for each solution that goes, at most SWAPS_DETAIL_LINES, then how many more. */
export function swapsDetails(found: SwapsFound, numberOf: (id: string) => string): string {
  const lines = found.removed.slice(0, SWAPS_DETAIL_LINES).map((r) => swapLine(r, numberOf));
  const more = found.removed.length - lines.length;
  if (more > 0) {
    lines.push(`… and ${solutions(more)} more`);
  }
  return lines.join('\n');
}

/**
 * The question before the removal: "Remove 32 solutions?", then "43
 * solutions form 11 groups of solutions that differ only by a swap of 2
 * similar pieces. The first solution of each group in the list stays.
 * Undo (Ctrl+Z) brings them back." (null when none would go: NO_SWAPS).
 */
export function swapsQuestion(
  found: SwapsFound,
  limit: SwapLimit,
  numberOf: (id: string) => string,
): SwapsQuestion | null {
  if (found.remove === 0) {
    return null;
  }
  const groups = found.groups.length;
  return {
    title: `Remove ${solutions(found.remove)}?`,
    text: `${solutions(found.total)} form ${n(groups)} group${groups === 1 ? '' : 's'} of solutions that differ only by a swap of ${piecesText(limit)}. The first solution of each group in the list stays. Undo (Ctrl+Z) brings them back.`,
    details: swapsDetails(found, numberOf),
  };
}

/** The flash where a job's groups are of a list the document no longer has: it changed since the comparison was asked. */
export const SWAPS_CHANGED =
  'The puzzle changed since its solutions were compared: nothing removed';

/** The flash where the list is shown in another order than the one compared (the first of each group in it would stay). */
export const SWAPS_SORTED =
  'The list was sorted again since its solutions were compared: nothing removed';

/** What is known when a comparison run as a job has brought its groups. */
export interface SwapsOfferState {
  /** The document is the one the comparison was asked of. */
  sameDocument: boolean;
  /** Cancel was pressed (the job ended before the engine took the stop). */
  canceled: boolean;
  /** A dialog is open. */
  dialogOpen: boolean;
  /** The Solver tab shows the problem's own list. */
  shown: boolean;
  /** The document changed since the comparison was asked (any document.changed, or another list version). */
  changed: boolean;
  /** The list is sorted as it was when the comparison was asked. */
  sameSort: boolean;
}

/**
 * What becomes of the groups a job brought: `ask` the question now;
 * `wait` (a dialog is open, or the Solver shows something else: the
 * question would cover another question or come over a list it is not
 * about; tried again when that changes); `canceled`, `changed` or `sorted`:
 * the groups are dropped and the flash says why; `drop`: another document,
 * nothing said.
 */
export function swapsOffer(
  s: SwapsOfferState,
): 'ask' | 'wait' | 'canceled' | 'changed' | 'sorted' | 'drop' {
  if (!s.sameDocument) {
    return 'drop';
  }
  if (s.canceled) {
    return 'canceled';
  }
  if (s.dialogOpen || !s.shown) {
    return 'wait';
  }
  return s.changed ? 'changed' : s.sameSort ? 'ask' : 'sorted';
}

/** The progress box's words while the engine compares the solutions as a job: "Finding swaps of 2 similar pieces", "40%". */
export function swapsProgressText(limit: SwapLimit, progress: number): [string, string] {
  const pct = Math.max(0, Math.min(100, Math.floor(progress * 100)));
  return [`Finding swaps of ${piecesText(limit)}`, `${String(pct)}%`];
}

/** The flash of a comparison run as a job that ended without groups: stopped, or why it failed. */
export function swapsEndedFlash(stopped: boolean, failure: string | null): string {
  return stopped || failure === null
    ? 'Finding swapped solutions canceled'
    : `Swapped solutions could not be found: ${failure}`;
}
