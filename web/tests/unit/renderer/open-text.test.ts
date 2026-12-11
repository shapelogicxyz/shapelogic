// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words of what opening a file did (shell/open-text.ts): the cleanup
// save on open's flash, its failure's line, and the repairs it left unsaved
// among the edits of the list of unsaved changes; a newer file's notice and
// first-save question, the BurrTools file's note, and the question when
// that first save cannot keep the original first.

import { describe, expect, it } from 'vitest';

import type { Repair, UnsavedChanges } from '../../../src/engine/api.generated.ts';
import {
  BURRTOOLS_SAVE_TEXT,
  fixedText,
  newerSaveText,
  newerText,
  noBackupSaveText,
  notFixedText,
  repairEntry,
  unknownCount,
  withRepairs,
} from '../../../src/renderer/shell/open-text.ts';

const repair = (text: string, kind: Repair['kind'] = 'shapeUids'): Repair => ({
  kind,
  cls: 'cleanup',
  count: 1,
  text,
});

const list = (entries: UnsavedChanges['entries'], sameAsSaved = false): UnsavedChanges => ({
  revision: 3,
  dirty: entries.length > 0 || sameAsSaved,
  sameAsSaved,
  origin: 'opened',
  entries,
  more: 0,
  moreLost: 0,
});

describe('the words of what opening a file did', () => {
  it('flash what the cleanup save on open fixed, the first three named', () => {
    expect(fixedText('Old.xmpuzzle', [repair('7 shapes given a uid')])).toBe(
      'Fixed and saved Old.xmpuzzle: 7 shapes given a uid',
    );
    expect(fixedText('Old.xmpuzzle', [])).toBe('Fixed and saved Old.xmpuzzle');
    const five = ['a', 'b', 'c', 'd', 'e'].map((t) => repair(t));
    expect(fixedText('Old.xmpuzzle', five)).toBe(
      'Fixed and saved Old.xmpuzzle: a, b, c and 2 more',
    );
    expect(fixedText('Old.xmpuzzle', five.slice(0, 3))).toBe(
      'Fixed and saved Old.xmpuzzle: a, b, c',
    );
  });

  it('say why the cleanup save on open failed, in the save’s words without their head', () => {
    expect(notFixedText('Old.xmpuzzle', 'Save: /p/Old.xmpuzzle is read-only')).toBe(
      'Opened Old.xmpuzzle, but what opening it fixed could not be saved: /p/Old.xmpuzzle is read-only. It is kept until you save.',
    );
    expect(
      notFixedText(
        'Old.xmpuzzle',
        'Save: Not saved: no backup of the file could be kept first (EACCES: permission denied)',
      ),
    ).toBe(
      'Opened Old.xmpuzzle, but what opening it fixed could not be saved: no backup of the file could be kept first (EACCES: permission denied). It is kept until you save.',
    );
  });

  it('list the repairs left unsaved among the edits, after what would be lost or removed', () => {
    const r = repair('2 shapes given a uid');
    expect(repairEntry(r)).toEqual({
      kind: 'opened',
      severity: 'edit',
      subject: 'File',
      text: '2 shapes given a uid as it opened, not saved yet',
    });
    // none: the list as it is
    const notes = { kind: 'notes', severity: 'edit', subject: 'Notes', text: 'changed' } as const;
    const c = list([notes]);
    expect(withRepairs(c, [])).toBe(c);
    // nothing else changed: unsaved by them alone
    expect(withRepairs(list([]), [r])).toEqual({ ...list([repairEntry(r)]), dirty: true });
    // changes undone are not the saved state any more
    expect(withRepairs(list([], true), [r]).sameAsSaved).toBe(false);
    const lost = {
      kind: 'solutions',
      severity: 'lost',
      subject: 'Problem “P1”',
      text: '1 solution found',
    } as const;
    const minor = { kind: 'order', severity: 'minor', subject: 'Shapes', text: 'order' } as const;
    expect(withRepairs(list([lost, notes, minor]), [r]).entries).toEqual([
      lost,
      repairEntry(r),
      notes,
      minor,
    ]);
    expect(withRepairs(list([lost]), [r]).entries).toEqual([lost, repairEntry(r)]);
  });

  it('tell a newer file’s versions, with the count of what it dropped where there is one', () => {
    const unknown: Repair = { ...repair('3 pieces …', 'unknownDropped'), cls: 'loss', count: 3 };
    expect(unknownCount([repair('a')])).toBe(0);
    expect(unknownCount([repair('a'), unknown])).toBe(3);
    expect(newerText('9.0.0', '2.4.0', [repair('2 shapes given a uid')])).toBe(
      'Made with ShapeLogic 9.0.0, newer than this version (2.4.0). What this version does not know may be dropped when you save it.',
    );
    expect(newerText('9.0.0', '2.4.0', [unknown])).toBe(
      'Made with ShapeLogic 9.0.0, newer than this version (2.4.0). What this version does not know may be dropped when you save it: 3 pieces of data.',
    );
    expect(newerText('9.0.0', '2.4.0', [{ ...unknown, count: 1 }])).toMatch(/: 1 piece of data\.$/);
    expect(newerSaveText('New.xmpuzzle', '9.0.0', '2.4.0', [])).toBe(
      '“New.xmpuzzle” was made with ShapeLogic 9.0.0, newer than this version (2.4.0). What this version does not know may be dropped when you save it.\nSave it over the file anyway, or as another file?',
    );
    expect(newerSaveText('New.xmpuzzle', '9.0.0', '2.4.0', [unknown])).toContain(
      'save it: 3 pieces of data.\n',
    );
  });

  it('say a BurrTools file is rewritten, its original kept for 90 days', () => {
    // (whether a save asks is the engine's: the snapshot's firstSave)
    expect(BURRTOOLS_SAVE_TEXT).toBe(
      'This file is from BurrTools (or an early ShapeLogic). Saving writes it in ShapeLogic’s format; BurrTools may not open it again. The original is kept for 90 days in View ▸ Manage Save Files.',
    );
  });

  it('ask before a first save that cannot keep the original, saying why', () => {
    expect(noBackupSaveText('Old.xmpuzzle', 'ENOTDIR: not a directory, mkdir ‘x’.')).toBe(
      '“Old.xmpuzzle” could not be backed up before it is saved over: ENOTDIR: not a directory, mkdir ‘x’.\nSave Anyway writes over it with no copy of the original kept; Cancel leaves the file as it is.',
    );
  });

  it('ask about a copy of a newer file without its version', () => {
    // a rescue copy or a conversion of a newer file: its own report is not the file's
    expect(newerSaveText('New.xmpuzzle', null, '2.4.0', [])).toBe(
      '“New.xmpuzzle” was made with ShapeLogic of a newer version, newer than this version (2.4.0). What this version does not know may be dropped when you save it.\nSave it over the file anyway, or as another file?',
    );
  });
});
