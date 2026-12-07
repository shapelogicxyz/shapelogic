// SPDX-License-Identifier: GPL-3.0-or-later
//
// A game as the puzzle's file keeps it (each problem's <play moves at>
// element, document.setPlayState's game): the game's moves file
// (moves-file.ts, stack-moves-file.ts), its count of moves and the move the
// board showed beside the text. A file of v2.3 has no counts: its text is
// the moves file with `at` inside, which the moves file's readers pass
// over, so the counts are read from the text. The text is read back as a
// moves file is imported: taken only by the same board and start, every
// move made again by the engine. Apart from the page so the unit tests run
// it without a DOM.

import type { PlayGame, PlayState } from '../../engine/api.generated.ts';
import { isInt, record } from './moves-file.ts';

// the text as an object, or null when it is none
function read(text: string): Record<string, unknown> | null {
  try {
    return record(JSON.parse(text) as unknown);
  } catch {
    return null;
  }
}

/** The move a v2.3 file's game showed, from its text (0 for a text that says none). */
export function savedGameAt(text: string): number {
  const at = read(text)?.at;
  return isInt(at) && at > 0 ? at : 0;
}

/** How many moves a kept game's text has (0 for a text that says none). */
export function savedGameMoves(text: string): number {
  const moves = read(text)?.moves;
  return Array.isArray(moves) ? moves.length : 0;
}

/** A game the engine holds (document.playStates), its counts read from the text where the file had none. */
export function playGameOf(state: PlayState): PlayGame {
  const moves = state.moves ?? savedGameMoves(state.text);
  const at = Math.min(state.at ?? savedGameAt(state.text), moves);
  return { text: state.text, moves, at };
}
