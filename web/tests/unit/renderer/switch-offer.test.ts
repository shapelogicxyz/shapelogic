// SPDX-License-Identifier: GPL-3.0-or-later
//
// The choice at a sliding search's disk stop and at Continue with the type
// changed to Relaxed (solver/switch-offer.ts; docs/PLAN_FINISHED/
// SLIDE-SWITCH-PLAN.md, stage 6): its words and buttons by the stop's
// fields (freeDisk, freeDiskRelaxed, the offload folder; with room and
// without), each button's description and details, the default, what
// Switch by itself makes, and the relaxed switch's offer from
// sliding.resumeAdvice's carry.

import { describe, expect, it } from 'vitest';

import type { SlideFreeDisk } from '../../../src/engine/api.generated.ts';
import type { SlideDiskStop } from '../../../src/renderer/solver/offload-offer.ts';
import {
  nextFits,
  notCarriedOnFlash,
  relaxedOffer,
  switchButtons,
  switchByItself,
  switchDefault,
  switchedFlash,
  switchText,
  switchTitle,
} from '../../../src/renderer/solver/switch-offer.ts';
import type { HalfBuiltAdvice, SwitchOffer } from '../../../src/renderer/solver/switch-offer.ts';

/** Free Disk and Continue with room beside the saved search (nothing cut). */
const room = (o: Partial<SlideFreeDisk> = {}): SlideFreeDisk => ({
  helps: true,
  cuts: false,
  freesBytes: 650e9,
  needBytes: 330e9,
  roomBytes: 391e9,
  window: 3,
  ...o,
});

/** Board 1 stopped at move 140 for the disk. */
const stop = (o: Partial<SlideDiskStop> = {}): SlideDiskStop => ({
  needBytes: 51e9,
  freeBytes: 12e9,
  byLimit: false,
  movableBytes: 80e9,
  offload: false,
  freeDisk: room(),
  freeDiskRelaxed: room(),
  ...o,
});

const atNote = (s: SlideDiskStop, o: Partial<SwitchOffer> = {}): SwitchOffer => ({
  at: 'note',
  stop: s,
  keep: s.freeDisk,
  relaxed: s.freeDiskRelaxed,
  move: 140,
  ...o,
});

const keys = (o: SwitchOffer): string[] => switchButtons(o).map((b) => b.key);
const button = (o: SwitchOffer, key: string) => switchButtons(o).find((b) => b.key === key);

/** A button's details (the words behind More info…). */
const details = (o: SwitchOffer, key: string): string => button(o, key)?.details ?? '';

describe('Cache Disk Full', () => {
  it('offers both switches at the note, Free Disk and Continue the default, Pause last', () => {
    const o = atNote(stop());
    expect(switchTitle(o)).toBe('Cache Disk Full');
    expect(keys(o)).toEqual(['freeDisk', 'freeDiskRelaxed', 'stop']);
    expect(switchDefault(o)).toBe('freeDisk');
    expect(button(o, 'freeDisk')).toMatchObject({
      label: 'Free Disk and Continue',
      kind: 'pri',
      default: true,
    });
    expect(button(o, 'freeDiskRelaxed')).toMatchObject({
      label: 'Free Disk and Continue as Relaxed',
    });
    expect(button(o, 'freeDiskRelaxed')?.default).toBeUndefined();
    // the disk's line alone above the rows
    expect(switchText(o)).toBe(
      'Even made in parts, the next move needs about 51.0 GB on the cache folder’s disk, which has 12.0 GB free.',
    );
    // each button its short description, the long words its details
    expect(button(o, 'freeDisk')?.description).toBe(
      'Deletes most of what the search has saved and carries on keeping only its latest steps, in far less disk. The solution is just as short, but if the puzzle has none the search may never finish.',
    );
    expect(details(o, 'freeDisk')).toContain(
      'Free Disk and Continue goes on from move 140 keeping only the newest moves: 3 levels at each end',
    );
    expect(details(o, 'freeDisk')).toContain('until then Abort goes back to it');
    expect(button(o, 'freeDiskRelaxed')?.description).toMatch(
      /^The same, but also switches to a simplified search that gets much further on the same disk\. The solution may be a few moves longer than the shortest; the message at the end says how many at most\.$/,
    );
    expect(details(o, 'freeDiskRelaxed')).toContain(
      'Free Disk and Continue as Relaxed goes on from move 140 keeping only the newest moves, as the relaxed puzzle',
    );
    expect(button(o, 'stop')).toMatchObject({
      label: 'Pause',
      description:
        'Keeps the search paused so you can free some disk space. Press Continue later to pick up where it left off.',
    });
    expect(button(o, 'stop')?.details).toBeUndefined();
    expect(JSON.stringify(switchButtons(o))).not.toContain('Keep Going');
    expect(JSON.stringify(switchButtons(o))).not.toMatch(/Efficiency/);
  });

  it('describes the relaxed switch on its own where Free Disk and Continue is not offered', () => {
    const o = atNote(stop({ freeDisk: null }));
    expect(keys(o)).toEqual(['freeDiskRelaxed', 'stop']);
    expect(button(o, 'freeDiskRelaxed')?.description).toMatch(
      /^Deletes most of what the search has saved and carries on keeping only its latest steps, as a simplified search/,
    );
  });

  it('says a cut deletes the older moves first, with no way back', () => {
    const o = atNote(stop({ freeDisk: room({ cuts: true }), freeDiskRelaxed: null }));
    expect(keys(o)).toEqual(['freeDisk', 'stop']);
    expect(details(o, 'freeDisk')).toContain(
      'First the saved search’s older moves and the arrangements it has seen are deleted, about 650.0 GB',
    );
    expect(button(o, 'freeDisk')?.tip).toContain('the older moves deleted first');
  });

  it('grays Free Disk and Continue with the room it lacks, and falls to what helps', () => {
    const short = room({ helps: false, needBytes: 500e9, roomBytes: 391e9 });
    const o = atNote(stop({ freeDisk: short, freeDiskRelaxed: short }));
    expect(button(o, 'freeDisk')).toMatchObject({
      disabled: true,
      tip: 'Needs about 109.0 GB more disk',
    });
    // the description says it too
    expect(button(o, 'freeDisk')?.description).toMatch(
      /in far less disk\. .* Not possible now: it needs about 109\.0 GB more disk than the search may use\.$/,
    );
    expect(button(o, 'freeDiskRelaxed')).toMatchObject({ disabled: true });
    expect(button(o, 'freeDiskRelaxed')?.description).toContain(
      'Not possible now: it needs about 109.0 GB more disk',
    );
    expect(switchDefault(o)).toBe('stop');
    expect(button(o, 'stop')).toMatchObject({ kind: 'pri', default: true });
    expect(details(o, 'freeDisk')).toContain(
      'needs about 109.0 GB more disk than the search may use',
    );
    // the relaxed switch alone with room
    const relaxed = atNote(stop({ freeDisk: short }));
    expect(switchDefault(relaxed)).toBe('freeDiskRelaxed');
  });

  it('puts Keep Going (Slower) first where the offload folder helps', () => {
    const s = stop({ offload: true });
    const set = atNote(s, { offload: { folder: '/Volumes/NAS', free: 5e12 } });
    expect(keys(set)).toEqual(['offload', 'freeDisk', 'freeDiskRelaxed', 'stop']);
    expect(button(set, 'offload')).toMatchObject({
      label: 'Keep Going (Slower)',
      description:
        'Moves the older part of the search to your offload folder on another drive, so this disk has room again. The search runs a little slower; the answer doesn’t change.',
    });
    expect(details(set, 'offload')).toContain('Offload folder: /Volumes/NAS, 5.00 TB free.');
    // Free Disk and Continue stays the default where it helps
    expect(switchDefault(set)).toBe('freeDisk');
    const none = atNote(s, { offload: null, keep: room({ helps: false }), relaxed: null });
    expect(button(none, 'offload')).toMatchObject({
      label: 'Choose Offload Folder…',
      description:
        'Pick a folder on another drive (an external disk or a network drive) to hold the older part of the search, then keep going.',
    });
    expect(switchDefault(none)).toBe('offload');
  });

  it('asks at Continue with Continue and Cancel in place of Pause', () => {
    const o = atNote(stop(), { at: 'continue' });
    expect(keys(o)).toEqual(['freeDisk', 'freeDiskRelaxed', 'plain', 'cancel']);
    expect(button(o, 'plain')?.description).toBe(
      'Carries the search on as it is, once you have freed some disk space.',
    );
    expect(button(o, 'cancel')?.description).toBe('Leaves the solve paused.');
    const none = atNote(stop(), {
      at: 'continue',
      keep: room({ helps: false }),
      relaxed: room({ helps: false }),
    });
    expect(switchDefault(none)).toBe('plain');
  });

  it('says the disk free now at Continue, and Continue is the default where the move fits', () => {
    const short = atNote(stop(), { at: 'continue', freeNow: 20e9 });
    expect(nextFits(short)).toBe(false);
    expect(switchText(short)).toBe(
      'Even made in parts, the next move needs about 51.0 GB on the cache folder’s disk, which has 20.0 GB free now.',
    );
    expect(switchDefault(short)).toBe('freeDisk');
    const fits = atNote(stop(), { at: 'continue', freeNow: 60e9 });
    expect(nextFits(fits)).toBe(true);
    expect(switchText(fits)).toBe(
      'The next move needs about 51.0 GB on the cache folder’s disk, which now has 60.0 GB free: it fits.',
    );
    expect(switchDefault(fits)).toBe('plain');
    expect(button(fits, 'plain')?.description).toBe(
      'Carries the search on as it is: the next move fits on the disk now.',
    );
    // a switch grayed for room keeps the default where it was
    expect(
      switchDefault(
        atNote(stop(), { at: 'continue', freeNow: 60e9, relaxed: room({ helps: false }) }),
      ),
    ).toBe('freeDisk');
    // a stop held by the search's disk limit is not read again; nor at the note
    expect(nextFits(atNote(stop({ byLimit: true }), { at: 'continue', freeNow: 60e9 }))).toBe(
      false,
    );
    expect(nextFits(atNote(stop(), { freeNow: 60e9 }))).toBe(false);
  });

  it('gives every button a description', () => {
    const offers = [
      atNote(stop({ offload: true }), { offload: null }),
      atNote(stop(), { at: 'continue' }),
    ];
    for (const o of offers) {
      for (const b of switchButtons(o)) {
        expect(b.description.length, b.key).toBeGreaterThan(10);
      }
    }
  });

  it('switches by itself only at the note, and only to a switch with room', () => {
    expect(switchByItself(atNote(stop()))).toBe('freeDisk');
    expect(switchByItself(atNote(stop({ freeDisk: room({ helps: false }) })))).toBe(
      'freeDiskRelaxed',
    );
    expect(
      switchByItself(atNote(stop({ freeDisk: room({ helps: false }), freeDiskRelaxed: null }))),
    ).toBeNull();
    expect(switchByItself(atNote(stop(), { at: 'continue' }))).toBeNull();
    // the offload folder is asked, never taken by itself
    expect(
      switchByItself(
        atNote(stop({ offload: true, freeDisk: null, freeDiskRelaxed: null }), { offload: null }),
      ),
    ).toBeNull();
  });
});

describe('Continue as the Relaxed Puzzle?', () => {
  const carry = {
    room: 0,
    roomFree: 0,
    roomWhy: null,
    freeDisk: room(),
    window: 0,
  };

  it('makes the offer from resumeAdvice’s carry', () => {
    expect(relaxedOffer(null)).toBeNull();
    expect(relaxedOffer(carry)).toEqual(room());
    // the later relaxed switch: its own room, nothing freed first
    expect(
      relaxedOffer({ room: 20e9, roomFree: 100e9, roomWhy: null, freeDisk: null, window: 3 }),
    ).toEqual({
      helps: true,
      cuts: false,
      freesBytes: 0,
      needBytes: 20e9,
      roomBytes: 100e9,
      window: 3,
    });
    expect(
      relaxedOffer({ room: 20e9, roomFree: 5e9, roomWhy: 'no room', freeDisk: null, window: 3 }),
    ).toMatchObject({ helps: false, needBytes: 20e9, roomBytes: 5e9 });
  });

  it('asks from a search that keeps every move, without the disk lines', () => {
    const o: SwitchOffer = {
      at: 'type',
      stop: null,
      keep: null,
      relaxed: relaxedOffer(carry),
      move: 208,
      from: 'full',
      bytes: 259e9,
    };
    expect(switchTitle(o)).toBe('Continue as the Relaxed Puzzle?');
    expect(keys(o)).toEqual(['freeDiskRelaxed', 'asItWas', 'cancel']);
    expect(switchDefault(o)).toBe('freeDiskRelaxed');
    expect(switchText(o)).toBe(
      'This solve was paused 208 moves deep as Optimized Paths, keeping every move, and the Relaxed puzzle box is ticked now. How should it go on?',
    );
    expect(button(o, 'freeDiskRelaxed')?.description).toMatch(
      /^Deletes most of what the search has saved and carries on keeping only its latest steps, as a simplified search/,
    );
    expect(details(o, 'freeDiskRelaxed')).toContain(
      'goes on from move 208 keeping only the newest moves, as the relaxed puzzle',
    );
    expect(button(o, 'asItWas')?.description).toBe(
      'Carries the search on exactly as it was started, ignoring the Relaxed puzzle box (it is unticked again).',
    );
    expect(details(o, 'asItWas')).toContain('Continue as It Was carries it on as it was saved');
    expect(JSON.stringify(switchButtons(o))).not.toContain('cache folder’s disk');
  });

  it('offers the later relaxed switch from a search keeping its newest moves', () => {
    const o: SwitchOffer = {
      at: 'type',
      stop: null,
      keep: null,
      relaxed: relaxedOffer({
        room: 20e9,
        roomFree: 100e9,
        roomWhy: null,
        freeDisk: null,
        window: 3,
      }),
      move: 160,
      from: 'window',
      bytes: 12e9,
    };
    expect(button(o, 'freeDiskRelaxed')).toMatchObject({
      label: 'Continue as Relaxed',
      default: true,
    });
    expect(button(o, 'freeDiskRelaxed')?.description).toBe(
      'Switches to a simplified search that gets much further on the same disk. The solution may be a few moves longer than the shortest; the message at the end says how many at most.',
    );
    expect(details(o, 'freeDiskRelaxed')).toContain(
      'Continue as Relaxed carries it on from move 160 as the relaxed puzzle',
    );
    expect(details(o, 'freeDiskRelaxed')).toContain(
      'First its newest levels (12.0 GB) are written again',
    );
  });

  it('grays the switch with carryWhy where it is refused, Continue as It Was the default', () => {
    const why = 'the board has 3 empty cells, and the later switch takes 1 or 2';
    const o: SwitchOffer = {
      at: 'type',
      stop: null,
      keep: null,
      relaxed: null,
      move: 160,
      from: 'window',
      why,
    };
    expect(switchDefault(o)).toBe('asItWas');
    expect(button(o, 'freeDiskRelaxed')).toMatchObject({
      disabled: true,
      tip: `Can’t be carried on as the relaxed puzzle: ${why}`,
    });
    expect(button(o, 'asItWas')).toMatchObject({ kind: 'pri', default: true });
    expect(button(o, 'freeDiskRelaxed')?.description).toBe(
      'This search can’t be carried on as the relaxed puzzle. To search that way, Abort, then Solve.',
    );
    expect(details(o, 'freeDiskRelaxed')).toBe(
      `Its saved search can’t be carried on as the relaxed puzzle: ${why}. To search as the relaxed puzzle instead, Abort, then Solve.`,
    );
  });
});

describe('the half-built move at Continue (SLIDE-PAUSE-KEEP-WORK-PLAN D.8)', () => {
  /** Move 179's work a pause kept: 23 GB, 1 h 10 min; `room` where Continue stopped before it. */
  const half = (
    r: Partial<NonNullable<HalfBuiltAdvice['room']>> | null = null,
  ): HalfBuiltAdvice => ({
    folder: '/cache/slide-1',
    move: 179,
    end: 'start',
    bytes: 23e9,
    passes: 1,
    passesDone: 0,
    blockKeys: 5,
    levelKeys: 10,
    share: 0.5,
    workMs: 70 * 60_000,
    room:
      r === null
        ? null
        : {
            fits: false,
            byLimit: false,
            dropMakesRoom: true,
            needBytes: 40e9,
            freeBytes: 30e9,
            ...r,
          },
  });
  const atContinue = (h: HalfBuiltAdvice, o: Partial<SwitchOffer> = {}): SwitchOffer => ({
    ...atNote(stop(), { at: 'continue', halfBuilt: h }),
    ...o,
  });

  it('offers Drop the Half-Built Move and Continue where it does not fit, the default where dropping makes the room', () => {
    const o = atContinue(half({}));
    expect(keys(o)).toEqual(['freeDisk', 'freeDiskRelaxed', 'dropHalfBuilt', 'plain', 'cancel']);
    expect(switchDefault(o)).toBe('dropHalfBuilt');
    expect(button(o, 'dropHalfBuilt')).toMatchObject({
      label: 'Drop the Half-Built Move (23.0 GB) and Continue',
      kind: 'pri',
      default: true,
    });
    expect(details(o, 'dropHalfBuilt')).toContain('That move then fits.');
    expect(switchText(o)).toContain(
      'The pause kept move 179’s work so far (1 h 10 min, 23.0 GB), but the rest of that move has not the room beside it: about 40.0 GB needed, 30.0 GB there. Dropping it makes the room',
    );
    // at the note too
    expect(keys({ ...o, at: 'note' })).toContain('dropHalfBuilt');
    // dropping does not make the room: offered, not the default
    const no = atContinue(half({ dropMakesRoom: false, byLimit: true }));
    expect(keys(no)).toContain('dropHalfBuilt');
    expect(switchDefault(no)).toBe('freeDisk');
    expect(switchText(no)).toContain('Dropping it does not make the room either, as the moves');
    // offered with nothing else to offer
    const alone = atContinue(half({}), { keep: null, relaxed: null });
    expect(keys(alone)).toEqual(['dropHalfBuilt', 'plain', 'cancel']);
  });

  it('offers no drop where the move fits or no stop came before it, and says a switch drops it', () => {
    const fits = atContinue(half({ fits: true }));
    expect(keys(fits)).not.toContain('dropHalfBuilt');
    const none = atContinue(half(null));
    expect(keys(none)).not.toContain('dropHalfBuilt');
    expect(switchText(none)).toContain(
      'The pause kept move 179’s work so far (1 h 10 min, 23.0 GB): Continue goes on with it, while a switch drops it and makes that move again.',
    );
    // at Continue as the relaxed puzzle, the same words; never a drop button
    const type: SwitchOffer = {
      at: 'type',
      stop: null,
      keep: null,
      relaxed: room(),
      move: 140,
      from: 'full',
      halfBuilt: half({}),
    };
    expect(switchText(type)).toContain('while a switch drops it and makes that move again');
    expect(keys(type)).not.toContain('dropHalfBuilt');
    // the work's time not known (a file saved by an earlier version)
    expect(switchText(atContinue({ ...half(null), workMs: null }))).toContain(
      'The pause kept move 179’s work so far (23.0 GB)',
    );
  });

  it('says so when a switch made by itself drops it, and when an answer could not carry the solve on (Audit D’s M10)', () => {
    expect(switchedFlash(140, false, null)).toBe(
      'The cache disk is full: going on from move 140 keeping only the newest moves (Settings ▸ Solver ▸ When the disk fills)',
    );
    expect(switchedFlash(140, true, half(null))).toBe(
      'The cache disk is full: going on from move 140 keeping only the newest moves, as the relaxed puzzle; move 179’s work so far (1 h 10 min, 23.0 GB) is dropped, the move made again (Settings ▸ Solver ▸ When the disk fills)',
    );
    expect(notCarriedOnFlash('dropHalfBuilt')).toBe(
      'The half-built move is dropped, but the solve stays paused: another solve call was under way. Press Continue to go on.',
    );
    expect(notCarriedOnFlash('freeDisk')).toBe(
      'The solve stays paused, not switched: another solve call was under way. Press Continue to go on.',
    );
    expect(notCarriedOnFlash('offload')).toMatch(
      /^Keep Going \(Slower\) is set, but the solve stays paused: /,
    );
  });
});
