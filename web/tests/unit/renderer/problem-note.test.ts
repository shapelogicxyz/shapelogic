// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Solver's problems list notes (renderer/solver/problem-note.ts): a
// solve under way or paused, what a finished one found, the counts short.

import { describe, expect, it } from 'vitest';
import {
  compactCount,
  noteIsTrouble,
  problemNote,
} from '../../../src/renderer/solver/problem-note.ts';

const solved = { state: 'solved' as const, assemblies: 12_200, solutions: 1 };

describe('the problems list notes', () => {
  it('shorten a count to its first group of digits and its letter', () => {
    expect(compactCount(0)).toBe('0');
    expect(compactCount(999)).toBe('999');
    expect(compactCount(1000)).toBe('1k');
    expect(compactCount(12_200)).toBe('12k');
    expect(compactCount(999_999)).toBe('999k');
    expect(compactCount(15_111_111)).toBe('15m');
    expect(compactCount(2_500_000_000)).toBe('2b');
    expect(compactCount(7_000_000_000_000)).toBe('7t');
    expect(compactCount(3e15)).toBe('3x');
  });

  it('say a solve under way or paused', () => {
    expect(problemNote('assembling', solved, 'brick', null).text).toBe('solving');
    // asked to stop: pausing, or aborting, until the run is through
    expect(problemNote('assembling', solved, 'sliding', null, false, 'pause').text).toBe('pausing');
    // a pause waiting for the end of the move
    expect(problemNote('assembling', solved, 'sliding', null, false, 'wait')).toEqual({
      kind: 'solving',
      text: 'solving, pausing at move end',
    });
    expect(problemNote('paused', solved, 'sliding', null, false, 'wait').text).toBe('paused');
    // the long search's switch waiting for the end of the move
    expect(problemNote('assembling', solved, 'sliding', null, false, 'switch')).toEqual({
      kind: 'solving',
      text: 'solving, switching at move end',
    });
    expect(problemNote('draining', solved, 'brick', null, false, 'abort').text).toBe('aborting');
    expect(problemNote('paused', solved, 'sliding', null, false, 'pause').text).toBe('paused');
    // paused by the crash recovery copy, to carry on: saving, not paused
    expect(problemNote('assembling', solved, 'sliding', null, false, 'save').text).toBe('saving');
    expect(problemNote('paused', solved, 'sliding', null, false, 'save').text).toBe('saving');
    expect(problemNote('paused', solved, 'sliding', null).text).toBe('paused');
    // aborted while paused for a save: aborting until the abort is shown
    expect(problemNote('paused', solved, 'brick', null, false, 'abort').text).toBe('aborting');
    expect(problemNote('preparing', solved, 'brick', null, false, 'abort').text).toBe('aborting');
    // a started solve kept in the file; a stacking one's is its saved search
    const started = { ...solved, state: 'solving' as const };
    expect(problemNote('idle', started, 'brick', null).text).toBe('paused');
    expect(problemNote('idle', started, 'stacking', null).kind).toBe('none');
    expect(problemNote('idle', started, 'stacking', null, true).text).toBe('paused');
    // its search progress deleted: paused no more
    expect(problemNote('idle', started, 'sliding', null, false, null, true)).toEqual({
      kind: 'none',
      text: '',
    });
    expect(problemNote('paused', solved, 'sliding', null, false, null, true).kind).toBe('none');
  });

  it('say what a finished solve found, by the mode', () => {
    const asm = { disassemble: false, moves: null };
    const dis = { disassemble: true, moves: null };
    expect(problemNote('finished', solved, 'brick', asm).text).toBe('12k assemblies');
    expect(problemNote('idle', solved, 'brick', dis).text).toBe('1 disassembly');
    expect(problemNote('idle', { ...solved, solutions: 0 }, 'brick', dis).text).toBe(
      '0 disassemblies',
    );
    expect(problemNote('idle', solved, 'sliding', { disassemble: true, moves: 31 }).text).toBe(
      '31 moves',
    );
    expect(problemNote('idle', solved, 'stacking', { disassemble: true, moves: 5359 }).text).toBe(
      '5k moves',
    );
    expect(problemNote('idle', solved, 'stacking', dis).text).toBe('no solution');
    // optimized paths: neither the fewest moves nor none is proven
    const grid = { ...solved, slideGrid: 6 };
    expect(problemNote('idle', grid, 'sliding', { disassemble: true, moves: 40 }).text).toBe(
      '40 moves (optimized)',
    );
    expect(problemNote('idle', grid, 'sliding', dis).text).toBe('no solution (optimized)');
    expect(
      problemNote('idle', { ...solved, slideGrid: 0 }, 'sliding', { disassemble: true, moves: 1 })
        .text,
    ).toBe('1 move');
    expect(problemNote('idle', solved, 'sliding', asm).text).toBe('12k assemblies');
    // nothing before the read, nor for a problem not solved
    expect(problemNote('idle', solved, 'brick', null).kind).toBe('none');
    expect(problemNote('idle', { ...solved, state: 'unsolved' }, 'brick', asm).kind).toBe('none');
  });
});

describe('the solver’s notes of a finished run', () => {
  it('tell of trouble (View Logs) for a limit or an error, not for an end or a pause', () => {
    for (const note of [
      '1 start layout was not searched completely. The search stopped at its disk space. There may be solutions the solver did not find.',
      'The search outgrew its memory after 1,234 stackings. It is saved.',
      'The search reached its memory limit of 9 stackings. There may be a solution the solver did not find.',
      'The search files could not be written: No space left on device.',
      'The paused search could not be switched. There is no saved search of this start to carry on with a window of levels. Nothing was searched. To carry it on as it was, keeping every level, Continue it without the switch; to keep only the newest moves from the first move, Abort, then Solve.',
      // the search that kept every level found to be another, kept
      'The search that kept every level is no longer needed, but its folder /c/slide-0123456789abcdef was not deleted: its state is of another problem. It is kept as it is.',
      // a deletion told after a run's note of trouble is judged by the run's
      '1 start layout was not searched completely. The search stopped at its disk space. There may be solutions the solver did not find. The search that kept every level (851 GB in /c/slide-0123456789abcdef) is no longer needed and was deleted.',
    ]) {
      expect(noteIsTrouble(note)).toBe(true);
    }
    for (const note of [
      'Paused 12 moves deep. The search is saved: press Continue to carry on, even after quitting ShapeLogic.',
      'Stopped before the search was complete.',
      'Every reachable stacking was searched: this puzzle has no solution.',
      'Every reachable arrangement was searched: this puzzle has no solution with the current settings.',
      'Every arrangement optimized paths reach was searched: with the pieces stopping only on a 2-cell grid, none reaches the goal.',
      'The search found the solution through the relaxed puzzle, where a small piece alone in a cell may be anywhere in it: the goal is 55 moves from the start there, and the solution, every step a move of the board, has 56, so it may be up to 1 move longer than the shortest.',
      // a paused search carried on by a switch to newest moves only
      // (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md): deleted, or being deleted, once
      // no longer needed; the switch refused for room or by its guard; the
      // search carried on aborted
      'The search that kept every level (851 GB in /c/slide-0123456789abcdef) is no longer needed and was deleted.',
      'The search that kept every level is no longer needed and is being deleted, but a file could not be deleted (12 GB of /c/slide-0123456789abcdef freed so far). What is left is deleted when the search is next carried on.',
      // the later relaxed switch's source, the board's own with a window
      'The search that kept only its newest 3 levels at each end (12 GB in /c/slide-0123456789abcdef) is no longer needed and was deleted.',
      "The paused search could not be switched. Its newest levels, 259 GB, have to be written again in the relaxed puzzle's keys, which takes up to 323 GB on the disk. Nothing was searched. To carry it on as it was, keeping every level, Continue it without the switch; to keep only the newest moves from the first move, Abort, then Solve.",
      "The paused search could not be switched. The search carried on as the relaxed puzzle's from a saved search that keeps every level found 3 arrangements of the first level it made at the start end in level 99 of that search and in no newer one: the oldest of the 6 levels the level was looked up in (104 down to 99), a guard that should hold none (a first level comes back to 5 levels). That level was searched and dropped.",
      'The search the switch made was aborted and deleted. The paused search it was made from is kept as it was, and the solve stays paused: Continue carries it on, and Abort now throws it away.',
    ]) {
      expect(noteIsTrouble(note)).toBe(false);
    }
  });
});
