// SPDX-License-Identifier: GPL-3.0-or-later
//
// A paused sliding search that keeps every level carried on in Efficiency
// mode (solver/carry-text.ts; docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 7):
// Continue's question and its buttons by sliding.resumeAdvice's carryOn and
// carry (relaxed, ranked, linked, none; with room and without, and what the
// app offers then), the flashes at the switch and at the deletion, Abort's
// question while such a run goes on, and the advice a refusal's note gets.

import { describe, expect, it } from 'vitest';

import {
  ABORT_KEPT_FLASH,
  abortKeeps,
  abortText,
  backToKept,
  carriedFlash,
  carriedMove,
  carryButtons,
  carryQuestion,
  carryRemedy,
  freedFlash,
  roomLimit,
  keptBeside,
  noteWithAdvice,
} from '../../../src/renderer/solver/carry-text.ts';
import type {
  CacheDisk,
  CarryPlan,
  ResumeAdvice,
} from '../../../src/renderer/solver/carry-text.ts';

/** Board 1 as the plan has it: 104 + 104 moves, ten levels of 259 GB, 323 GB needed. */
const plan = (o: Partial<CarryPlan> = {}): CarryPlan => ({
  from: [104, 104],
  levels: 10,
  wallLevels: 4,
  bytes: 259e9,
  room: 323e9,
  roomFree: 391e9,
  roomWhy: null,
  ...o,
});

const advice = (
  carryOn: ResumeAdvice['carryOn'],
  carry: CarryPlan | null = plan(),
): ResumeAdvice => ({
  fromStartAlone: false,
  savedAs: 'full',
  fullSaved: true,
  carryOn,
  carry: carryOn === 'none' ? null : carry,
});

const DISK: CacheDisk = { by: 'Size', free: 412e9 };

/** The engine's reason when the automatic share holds it (carryRoomWhy's words). */
const AUTOMATIC_WHY =
  "its newest levels, 259 GB, have to be written again in the relaxed puzzle's keys, which takes up to 323 GB on the disk, 117 GB more than the 206 GB the search may use in /cache/sliding (half the 412.0 GB free there)";

const keys = (q: ReturnType<typeof carryQuestion>): string[] => carryButtons(q).map((b) => b.key);

describe('Carry On in Efficiency Mode?', () => {
  it('says what the relaxed switch does, with room', () => {
    const q = carryQuestion(advice('relaxed'), DISK);
    expect(q.title).toBe('Carry On in Efficiency Mode?');
    expect(q.fits).toBe(true);
    expect(q.remedy).toBeNull();
    expect(q.room).toBe(323e9);
    expect(q.text).toBe(
      'This solve was paused with Efficiency mode off, 208 moves deep. Efficiency mode carries it on from move 208 as the relaxed puzzle, where a small piece alone in a cell may be anywhere in it: fewer arrangements a move, only the newest moves kept on disk, and the path found in two halves. The solution may be a few moves longer than the fewest; the note will say how many at most.\n\n' +
        'First its 10 newest levels (259 GB) are written again. That takes up to 323 GB of disk (the search may use 391 GB), and hours on a big search.\n\n' +
        // kept until the first moves, then deleted by itself; Abort goes
        // back to it until then, not after
        'The saved search is deleted by itself once the new search has made its first move at each end (or found its path, where its ends meet first), freeing its disk. Until then Abort during the new search throws only that away and goes back to the saved search; after it, Abort throws the solve away.\n\n' +
        'Carry On as It Was continues it with Efficiency mode off.',
    );
    const buttons = carryButtons(q);
    expect(buttons.map((b) => b.key)).toEqual(['cancel', 'asItWas', 'efficiency']);
    expect(buttons.at(-1)).toMatchObject({
      label: 'Efficiency Mode',
      kind: 'pri',
      default: true,
      disabled: false,
    });
  });

  it('grays the mode with the room it lacks, and offers the free space where the disk has room', () => {
    const roomless = plan({ roomFree: 206e9, roomWhy: AUTOMATIC_WHY });
    expect(roomLimit(AUTOMATIC_WHY)).toBe('half the 412.0 GB free there');
    expect(roomLimit('no limit named')).toBeNull();
    const q = carryQuestion(advice('relaxed', roomless), DISK);
    expect(q.fits).toBe(false);
    expect(q.remedy).toBe('freeSpace');
    expect(q.text).toContain(
      'That takes up to 323 GB of disk, more than the 206 GB the search may use (half the 412.0 GB free there), so it can’t be carried on in Efficiency mode now. The disk has the room: Use Free Space lets the search fill it but for the free space to leave (Settings ▸ Solver), and asks again.',
    );
    expect(keys(q)).toEqual(['cancel', 'asItWas', 'freeSpace', 'efficiency']);
    const [, , free, mode] = carryButtons(q);
    expect(free).toMatchObject({ label: 'Use Free Space', kind: 'pri', default: true });
    expect(mode).toMatchObject({ disabled: true, default: false, kind: undefined });
    expect(mode?.tip).toBe('No room on the disk: it needs 323 GB');
    // held by the free space already: the settings, to leave less free
    const held = carryQuestion(advice('relaxed', roomless), { by: 'Free space', free: 412e9 });
    expect(held.remedy).toBe('settings');
    expect(held.text).toContain(
      'The disk has the room: Disk Settings… opens the free space to leave.',
    );
    expect(keys(held)).toEqual(['cancel', 'asItWas', 'settings', 'efficiency']);
    expect(carryButtons(held)[2]).toMatchObject({ label: 'Disk Settings…', default: true });
  });

  it('says the disk itself lacks the room, with nothing to set', () => {
    const roomless = plan({ roomFree: 191e9, roomWhy: AUTOMATIC_WHY });
    for (const free of [300e9, 323e9, null]) {
      const q = carryQuestion(advice('relaxed', roomless), { by: 'Size', free });
      expect(q.remedy).toBeNull();
      expect(q.fits).toBe(false);
      expect(q.text).toContain('free some disk space, or choose a cache folder on a larger disk.');
      expect(keys(q)).toEqual(['cancel', 'asItWas', 'efficiency']);
      expect(carryButtons(q).at(-1)).toMatchObject({ disabled: true, kind: 'pri' });
    }
    expect(carryQuestion(advice('relaxed', roomless), { by: 'Size', free: 300e9 }).text).toContain(
      'The disk has 300 GB free: free some disk space',
    );
    expect(carryRemedy(plan(), DISK)).toBeNull();
  });

  it('says the ranked and linked switches keep the moves the saved search would find', () => {
    const ranked = carryQuestion(advice('ranked', plan({ wallLevels: 0, levels: 6 })), DISK);
    expect(ranked.fits).toBe(true);
    expect(ranked.text).toContain(
      'This board has no relaxed puzzle, so the solution has as many moves as the saved search would find.',
    );
    expect(ranked.text).toContain(
      'First its 6 newest levels (259 GB) are written again in compact keys.',
    );
    expect(ranked.text).toContain('deleted by itself');
    expect(ranked.text).not.toContain('as the relaxed puzzle');
    const linked = carryQuestion(
      advice('linked', plan({ wallLevels: 0, levels: 6, room: 0, roomFree: 0 })),
      DISK,
    );
    expect(linked.fits).toBe(true);
    expect(linked.text).toContain('Its 6 newest levels are linked, not written again');
    expect(linked.text).not.toContain('That takes up to');
    expect(keys(linked)).toEqual(['cancel', 'asItWas', 'efficiency']);
  });

  it('offers only to carry it on as it was when the mode cannot take it up', () => {
    const q = carryQuestion(advice('none'), DISK);
    expect(q.fits).toBe(false);
    expect(q.text).toContain('can’t be carried on in Efficiency mode');
    expect(q.text).toContain('To search in Efficiency mode instead, Abort, then Solve.');
    const mode = carryButtons(q).at(-1);
    expect(mode).toMatchObject({ key: 'efficiency', disabled: true });
    expect(mode?.tip).toBe('The saved search can’t be carried on in Efficiency mode');
  });

  it('flashes the switch and the deletion, and words Abort by what it keeps', () => {
    expect(carriedMove([104, 103])).toBe(207);
    expect(carriedFlash([104, 104])).toBe('Carried on in Efficiency mode from move 208');
    expect(freedFlash(851e9)).toBe(
      'The search that kept every level is no longer needed: deleted, 851 GB freed',
    );
    expect(abortText('kept')).toContain(
      'The paused search it was carried on from is kept as it was',
    );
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
      `${note}\n\nTo carry on the saved search that kept every level, turn Efficiency mode off, then Continue. Abort throws both searches away.`,
    );
    const other = 'Paused 12 moves deep.';
    expect(keptBeside(other)).toBe(false);
    expect(noteWithAdvice(other)).toBe(other);
  });

  it('goes back to the kept search only while the engine says it is saved (audit D)', () => {
    const note =
      'The saved search in /c/slide-1 could not be carried on: … It is kept as it is, and so is the saved search it was made from, in /c/slide-2.';
    const saved = { fullSaved: true };
    const gone = { fullSaved: false };
    expect(backToKept('efficiency', false, note, saved)).toBe(true);
    // the note outlives the search it names (deleted from the cache, say)
    expect(backToKept('efficiency', false, note, gone)).toBe(false);
    expect(backToKept('efficiency', true, note, saved)).toBe(false);
    expect(backToKept('efficiency', false, 'Paused 12 moves deep.', saved)).toBe(false);
    expect(backToKept('efficiency', false, null, saved)).toBe(false);
    expect(backToKept('window', false, note, saved)).toBe(false);
  });
});
