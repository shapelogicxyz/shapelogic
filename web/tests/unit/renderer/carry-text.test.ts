// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words around a paused sliding search carried on by a switch
// (solver/carry-text.ts; docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md: the
// question before it is switch-offer.ts's, tested in switch-offer.test.ts):
// the flashes at the switch and at the deletion, Abort's question while
// such a run goes on, and the advice a refusal's note gets.

import { describe, expect, it } from 'vitest';

import {
  ABORT_KEPT_FLASH,
  abortKeeps,
  abortText,
  carriedFlash,
  carriedMove,
  freedFlash,
  keptBeside,
  noteWithAdvice,
} from '../../../src/renderer/solver/carry-text.ts';

describe('a search carried on by a switch', () => {
  it('flashes the switch and the deletion, and words Abort by what it keeps', () => {
    expect(carriedMove([104, 103])).toBe(207);
    expect(carriedFlash([104, 104])).toBe(
      'Carried on as the relaxed puzzle from move 208, keeping only the newest moves',
    );
    expect(freedFlash(851e9)).toBe(
      'The search that kept every level is no longer needed: deleted, 851 GB freed',
    );
    // the later relaxed switch's source kept a window of 3
    expect(freedFlash(12e9, 3)).toBe(
      'The search that kept only its newest 3 levels at each end is no longer needed: deleted, 12 GB freed',
    );
    expect(abortText('kept')).toContain('The paused search it was made from is kept as it was');
    expect(abortText('kept')).not.toContain('Efficiency');
    expect(abortText('thrown')).toContain('throw away all of it');
    // (audit D) not known: no promise that the paused search is kept
    const unknown = abortText('unknown');
    expect(unknown).toContain('is kept only if it has not been deleted yet');
    expect(unknown).toContain('the whole solve may be thrown away');
    expect(unknown).not.toContain('is kept as it was');
    expect(ABORT_KEPT_FLASH).toContain('the paused search it was made from is kept');
  });

  it('words Abort by the engine’s word, not by what the app saw (audit D)', () => {
    // after a restart the app sees the run carried on (slideCarriedFrom) and
    // no deletion (slideFreed is not told again): the engine says it was
    expect(abortKeeps(false, true)).toBe('thrown');
    expect(abortKeeps(true, true)).toBe('kept');
    // (the engine is the truth even where the app saw nothing to keep)
    expect(abortKeeps(true, false)).toBe('kept');
    // the engine not read: no promise where the app took it for one that keeps
    expect(abortKeeps(null, true)).toBe('unknown');
    expect(abortKeeps(null, false)).toBe('thrown');
  });

  it('adds to a refusal at the meeting how the kept search is carried on', () => {
    const note =
      '1 start layout was not searched completely. The saved search in /c/slide-1 could not be carried on: … It is kept as it is, and so is the saved search it was made from, in /c/slide-2.';
    expect(keptBeside(note)).toBe(true);
    expect(noteWithAdvice(note)).toBe(
      `${note}\n\nTo carry on the saved search that kept every level, turn Relaxed puzzle off, then Continue. Abort throws both searches away.`,
    );
    const other = 'Paused 12 moves deep.';
    expect(keptBeside(other)).toBe(false);
    expect(noteWithAdvice(other)).toBe(other);
  });
});
