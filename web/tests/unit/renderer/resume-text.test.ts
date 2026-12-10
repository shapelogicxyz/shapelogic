// SPDX-License-Identifier: GPL-3.0-or-later
//
// "Saved Search Found" (solver/resume-text.ts): the options Continue as
// <Type> sends, the boxes it sets, the words and buttons of the question at
// Continue and of the warning at Solve, the Details fold's words, the flash,
// and the disk a search's folders take from the cache listing.

import { describe, expect, it } from 'vitest';

import type { SolveOptions } from '../../../src/engine/api.generated.ts';
import {
  changeText,
  dropSavedButtons,
  dropSavedText,
  folderBytes,
  foundDetails,
  foundText,
  matchedFlash,
  resumeButtons,
  resumeOptions,
  resumeQuestion,
  tabChange,
} from '../../../src/renderer/solver/resume-text.ts';
import type { FoundSearch } from '../../../src/renderer/solver/resume-text.ts';
import { DEFAULT_SLIDING } from '../../../src/renderer/solver/settings.ts';
import type { SearchOptions } from '../../../src/renderer/solver/settings.ts';

const tab = (o: Partial<SearchOptions> = {}): SearchOptions => ({ ...DEFAULT_SLIDING, ...o });

const found = (o: Partial<FoundSearch> = {}): FoundSearch => ({
  options: {
    nestedSlides: true,
    partialNested: false,
    verticalMoves: true,
    anyOrientation: false,
    mirroredOrientations: false,
    optimizedPaths: true,
    relaxed: true,
  },
  type: 'relaxed',
  storage: 'efficiency',
  depth: 186,
  bytes: 41.2e9,
  folders: ['/cache/sliding/slide-0123456789abcdef'],
  differ: ['vertical moves', 'the relaxed puzzle'],
  ...o,
});

describe('Continue as <Type>', () => {
  it('sends the boxes the search was made with, in the storage it is kept in', () => {
    const shown: SolveOptions = {
      disassemble: true,
      sliding: { nestedSlides: true, verticalMoves: false, relaxed: false, optimizedPaths: true },
    };
    expect(resumeOptions(shown, found()).sliding).toEqual({
      ...found().options,
      newestOnly: true,
    });
    expect(resumeOptions(shown, found({ storage: 'full' })).sliding?.newestOnly).toBe(false);
    expect(resumeOptions(shown, found({ storage: 'cut' })).sliding).toMatchObject({
      newestOnly: true,
      windowFromSaved: true,
      freeDisk: true,
    });
    expect(resumeOptions(shown, found({ storage: 'window' })).sliding).toMatchObject({
      newestOnly: true,
      windowFromSaved: true,
    });
    expect(resumeOptions(shown, found()).disassemble).toBe(true);
    // not a sliding solve: as it is
    expect(resumeOptions({ disassemble: true }, found())).toEqual({ disassemble: true });
  });
});

describe('the Solver tab’s boxes to match', () => {
  it('sets the boxes it was made with and the Relaxed puzzle box its type needs, only where they differ', () => {
    const now = tab({ nestedSlides: true, optimizedPaths: true, relaxed: false });
    expect(tabChange(now, found())).toEqual({ verticalMoves: true, relaxed: true });
    // Optimized Paths: the Relaxed puzzle box off again
    expect(
      tabChange(
        tab({ nestedSlides: true, verticalMoves: true, relaxed: true }),
        found({ type: 'optimized', options: { ...found().options, relaxed: false } }),
      ),
    ).toEqual({ relaxed: false });
    // a Full Search: optimized paths off (with them off, Continue takes the grid from the run)
    expect(
      tabChange(
        tab({ nestedSlides: true, verticalMoves: true, optimizedPaths: true, relaxed: true }),
        found({ type: 'full', options: { ...found().options, optimizedPaths: false } }),
      ),
    ).toEqual({ optimizedPaths: false });
    // optimized paths left off for a search on the grid
    expect(
      tabChange(tab({ nestedSlides: true, verticalMoves: true, relaxed: true }), found()),
    ).toEqual({});
    // partially nested, mirrored and Relaxed puzzle only where they play a part
    expect(
      tabChange(
        tab({ partialNested: true, mirroredOrientations: true, relaxed: true }),
        found({ type: 'optimized', options: { optimizedPaths: true } }),
      ),
    ).toEqual({});
    expect(
      tabChange(tab(), found({ options: { anyOrientation: true, mirroredOrientations: true } })),
    ).toEqual({ anyOrientation: true, mirroredOrientations: true });
  });

  it('names the boxes in the Solver tab’s order', () => {
    expect(changeText({ relaxed: true, nestedSlides: true, optimizedPaths: false })).toBe(
      'Allow Nested Slides on, Automatically use optimized paths off, Relaxed puzzle on',
    );
  });

  it('flashes what it set, or that it goes on as it was made', () => {
    expect(matchedFlash({ verticalMoves: true, relaxed: true }, 'relaxed')).toBe(
      'Solver tab’s options set to match the saved search: Allow Vertical Moves on, Relaxed puzzle on',
    );
    expect(matchedFlash({}, 'optimized')).toBe('Carrying on the saved search as Optimized Paths');
  });
});

describe('Saved Search Found at Continue', () => {
  it('tells the type, the depth and the options that differ, the rest under Details', () => {
    const now = tab({ nestedSlides: true, optimizedPaths: true });
    const q = resumeQuestion(found(), { verticalMoves: true, relaxed: true }, now);
    expect(q.title).toBe('Saved Search Found');
    expect(q.text).toBe(
      'This problem’s paused search was found: Relaxed, 186 moves deep. The Solver tab’s options are set for another search (Allow Vertical Moves off, Relaxed puzzle off), so Continue can’t carry it on as they are.\n\n' +
        'Continue as Relaxed carries it on from where it is and sets the options to match it.\n\n' +
        'Start Over throws it away and searches again from the first move with the options as they are now. This can’t be undone.',
    );
    expect(q.details).toBe(
      'It keeps only its newest moves.\n\nIt takes 41 GB of disk.\nIts folder:\n/cache/sliding/slide-0123456789abcdef',
    );
    // no box to set: the engine's labels of what differs
    expect(resumeQuestion(found(), {}, now).text).toContain('(vertical moves, the relaxed puzzle)');
  });

  it('words each type and storage, one move deep or none, several folders, no disk', () => {
    expect(foundText({ type: 'full', depth: 1 })).toBe(
      'This problem’s paused search was found: Full Search, 1 move deep.',
    );
    expect(foundText({ type: 'optimized', depth: 0 })).toBe(
      'This problem’s paused search was found: Optimized Paths.',
    );
    expect(foundText({ type: 'relaxed', depth: 1234 })).toContain('Relaxed, 1,234 moves deep');
    expect(
      foundDetails({ storage: 'full', bytes: 0, folders: ['/c/slide-01', '/off/slide-01'] }),
    ).toBe('It keeps every move.\n\nIts folders:\n/c/slide-01\n/off/slide-01');
    expect(foundDetails({ storage: 'cut', bytes: 2e9, folders: [] })).toBe(
      'It is being switched by Free Disk and Continue to keep only its newest moves.\n\nIt takes 2.0 GB of disk.',
    );
    expect(foundDetails({ storage: 'window', bytes: 0, folders: [] })).toBe(
      'It keeps only its newest moves.',
    );
  });

  it('offers Cancel, Start Over as danger, and Continue as <Type>, the default', () => {
    const buttons = resumeButtons('relaxed');
    expect(buttons.map((b) => b.key)).toEqual(['cancel', 'startOver', 'continue']);
    expect(buttons[1]).toMatchObject({ label: 'Start Over', kind: 'danger' });
    expect(buttons[1]?.default).toBeUndefined();
    expect(buttons[0]?.default).toBeUndefined();
    expect(buttons[2]).toMatchObject({ label: 'Continue as Relaxed', kind: 'pri', default: true });
    expect(resumeButtons('full')[2]?.label).toBe('Continue as Full Search');
    expect(resumeButtons('optimized')[2]?.label).toBe('Continue as Optimized Paths');
  });
});

describe('Saved Search Found at Solve', () => {
  it('warns that Solve throws away the saved search of a problem that is not paused', () => {
    const q = dropSavedText(2e9, ['/cache/sliding/slide-01']);
    expect(q.title).toBe('Saved Search Found');
    expect(q.text).toContain('this copy of the puzzle holds no paused solve');
    expect(q.text).toContain('Start Over throws it away');
    expect(q.details).toBe('It takes 2.0 GB of disk.\nIts folder:\n/cache/sliding/slide-01');
    expect(dropSavedText(null, []).details).toBe('');
    const buttons = dropSavedButtons();
    expect(buttons.map((b) => b.key)).toEqual(['cancel', 'startOver']);
    expect(buttons[0]).toMatchObject({ kind: 'pri', default: true });
    expect(buttons[1]).toMatchObject({ kind: 'danger' });
    expect(buttons[1]?.default).toBeUndefined();
  });

  it('counts the disk of the cache items that hold its folders', () => {
    const items = [
      { files: ['/cache/sliding/slide-01/state.bin', '/cache/sliding/slide-01/l1'], bytes: 100 },
      { files: ['C:\\cache\\sliding\\slide-02\\state.bin'], bytes: 20 },
      { files: ['/cache/sliding/slide-010/state.bin'], bytes: 7 },
    ];
    expect(folderBytes(items, ['/cache/sliding/slide-01'])).toBe(100);
    expect(folderBytes(items, ['/cache/sliding/slide-01', 'C:\\cache\\sliding\\slide-02'])).toBe(
      120,
    );
    expect(folderBytes(items, ['/elsewhere'])).toBeNull();
  });
});
