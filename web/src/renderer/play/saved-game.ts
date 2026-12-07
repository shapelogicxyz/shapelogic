// SPDX-License-Identifier: GPL-3.0-or-later
//
// A game as the puzzle's file keeps it (each problem's <play> element,
// document.setPlayState's game): the game's moves file (moves-file.ts,
// stack-moves-file.ts) with `at`, the move the board showed. The moves
// file's readers pass over `at`, so the text is read back as a moves file
// is imported: taken only by the same board and start, every move made
// again by the engine. Apart from the page so the unit tests run it
// without a DOM.

import { isInt, record } from './moves-file.ts';

/** The text the file keeps for a game: its moves file's text and the move shown. */
export function savedGameText(movesText: string, at: number): string {
  const file = record(JSON.parse(movesText) as unknown) ?? {};
  return JSON.stringify({ ...file, at });
}

// the text as an object, or null when it is none
function read(text: string): Record<string, unknown> | null {
  try {
    return record(JSON.parse(text) as unknown);
  } catch {
    return null;
  }
}

/** The move a kept game showed (0 for a text that says none). */
export function savedGameAt(text: string): number {
  const at = read(text)?.at;
  return isInt(at) && at > 0 ? at : 0;
}

/** How many moves a kept game has, for the question that offers it (0 for a text that says none). */
export function savedGameMoves(text: string): number {
  const moves = read(text)?.moves;
  return Array.isArray(moves) ? moves.length : 0;
}
