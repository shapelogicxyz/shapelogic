// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words of the list of unsaved changes (shell/changes-text.ts): the
// groups and their titles (a search apart, whose line says which choice
// loses it), the lines as the engine words them, "… and N more", the
// changes undone, each origin's note (a rescue copy's changes not known in
// detail said once), the loading and failure lines, and Don't Save's
// tooltip with and without lost entries, with a game, never counting a
// search or a merge's line; the unsaved mark's tooltip (its first four lines, lost first,
// then how many more); what opening the file dropped or converted, among the changes.

import { describe, expect, it } from 'vitest';

import type {
  ChangeEntry,
  ChangeOrigin,
  UnsavedChanges,
} from '../../../src/engine/api.generated.ts';
import { CHANGE_ORIGIN_VALUES } from '../../../src/engine/api.generated.ts';
import {
  changeGroups,
  changesHtml,
  DROP_TIP,
  dropTip,
  LISTING,
  MARK_LIMIT,
  MARK_TIP,
  markTitle,
  moreLine,
  NOT_LISTED,
  originNote,
} from '../../../src/renderer/shell/changes-text.ts';

const answer = (entries: ChangeEntry[], more: Partial<UnsavedChanges> = {}): UnsavedChanges => ({
  revision: 7,
  dirty: true,
  sameAsSaved: false,
  origin: 'opened',
  entries,
  more: 0,
  moreLost: 0,
  ...more,
});

const SOLUTIONS: ChangeEntry = {
  kind: 'solutions',
  severity: 'lost',
  subject: 'Problem “Board 1”',
  text: '1 solution found (212 moves)',
  problem: 'p1',
};
const GAME: ChangeEntry = {
  kind: 'game',
  severity: 'lost',
  subject: 'Problem “Board 1”',
  text: 'game played by hand, 34 moves, not saved',
  problem: 'p1',
  moves: 34,
};
const SOLVE: ChangeEntry = {
  kind: 'solve',
  severity: 'lost',
  subject: 'Problem “Board 1”',
  text: 'solve finished',
  problem: 'p1',
};
// lost, but by Save: its line says so, and it must not stand under "Lost if you don’t save"
const LEFT: ChangeEntry = {
  kind: 'search',
  severity: 'lost',
  subject: 'Problem “Board 2”',
  text: 'search paused 6 moves deep (3 + 3), 1.5 KB in the cache folder; only the saved file’s paused solve finds it: after Save nothing carries it on',
  problem: 'p2',
  folders: ['/cache/slide/abc', '/offload/abc'],
  bytes: 1500,
};
const SHAPE: ChangeEntry = {
  kind: 'shape',
  severity: 'edit',
  subject: 'Shape “Heart”',
  text: 'cells and name changed (3 edits)',
  shape: 's1',
  edits: 3,
};
const REMOVED: ChangeEntry = {
  kind: 'solutionsRemoved',
  severity: 'removed',
  subject: 'Problem “Board 3”',
  text: '2 solutions removed (Save removes them from the file)',
  problem: 'p3',
};
const NOTES: ChangeEntry = { kind: 'notes', severity: 'edit', subject: 'Notes', text: 'changed' };
// a merge's line, and the solutions it brought under a problem's
const MERGE: ChangeEntry = {
  kind: 'merge',
  severity: 'lost',
  subject: 'Merged from “Bob.xmpuzzle”',
  text: '41 solutions in 2 problems',
};
const MERGED: ChangeEntry = {
  kind: 'solutions',
  severity: 'lost',
  subject: 'Problem “Board 2”',
  text: '40 solutions merged from Bob.xmpuzzle',
  problem: 'p2',
};
const UNKNOWN: ChangeEntry = {
  kind: 'other',
  severity: 'lost',
  subject: 'Puzzle',
  text: 'Changes kept from a rescue copy: not known in detail',
};

describe('the list of unsaved changes', () => {
  it('puts the lost first, the searches apart, then the changes, each with its count', () => {
    const c = answer([SOLUTIONS, GAME, LEFT, REMOVED, SHAPE, NOTES]);
    const groups = changeGroups(c);
    expect(groups.map((g) => g.title)).toEqual([
      'Lost if you don’t save (2)',
      'Searches (1)',
      'Changes (3)',
    ]);
    expect(groups[0]?.entries).toEqual([SOLUTIONS, GAME]);
    // a search lost by Save is not under the title that says Don't Save loses it
    expect(groups[1]?.entries).toEqual([LEFT]);
    expect(groups[2]?.entries).toEqual([REMOVED, SHAPE, NOTES]);
    // a search the saved file carries on (an edit) is a search too
    const carried: ChangeEntry = {
      ...LEFT,
      severity: 'edit',
      text: 'search paused 6 moves deep, 1.5 KB in the cache folder; the saved file carries it on from here',
    };
    expect(changeGroups(answer([carried, NOTES])).map((g) => g.id)).toEqual([
      'searches',
      'changes',
    ]);
    // empty groups left out
    expect(changeGroups(answer([NOTES])).map((g) => g.title)).toEqual(['Changes (1)']);
    expect(changeGroups(answer([]))).toEqual([]);
  });

  it('draws each line as the subject, then the engine’s words, escaped; a search’s folders in its tooltip', () => {
    const html = changesHtml({
      kind: 'answer',
      changes: answer([GAME, LEFT, { ...NOTES, subject: 'Shape “<b>”' }]),
    });
    expect(html).toContain(
      '<section class="chg-group chg-lost"><h4>Lost if you don’t save (1)</h4><ul><li><span class="chg-subj">Problem “Board 1”</span>: game played by hand, 34 moves, not saved</li></ul></section>',
    );
    expect(html).toContain('<li title="Saved in:\n/cache/slide/abc\n/offload/abc">');
    // where a search keeps its folders, the way to delete them
    expect(html).toContain('View ▸ Manage Cache and Autosave Files.');
    expect(html).toContain('<span class="chg-subj">Shape “&lt;b&gt;”</span>: changed');
    // the groups in order
    expect(html.indexOf('chg-lost')).toBeLessThan(html.indexOf('chg-searches'));
    expect(html.indexOf('chg-searches')).toBeLessThan(html.indexOf('chg-changes'));
    // no search, no hint
    expect(changesHtml({ kind: 'answer', changes: answer([NOTES]) })).not.toContain('Manage Cache');
  });

  it('says how many the limit left out, with thousands separators', () => {
    expect(moreLine(answer([NOTES]))).toBeNull();
    expect(moreLine(answer([NOTES], { more: 12 }))).toBe('… and 12 more');
    expect(moreLine(answer([NOTES], { more: 4200, moreLost: 1 }))).toBe(
      '… and 4,200 more (1 of them results, games or searches)',
    );
    expect(changesHtml({ kind: 'answer', changes: answer([NOTES], { more: 12 }) })).toContain(
      '<p class="chg-more">… and 12 more</p>',
    );
  });

  it('says the changes were undone in place of a list', () => {
    const undone = answer([], { sameAsSaved: true });
    expect(changesHtml({ kind: 'answer', changes: undone })).toBe(
      '<p class="chg-note">The changes were undone: the puzzle is as it was saved.</p>',
    );
    expect(changesHtml({ kind: 'answer', changes: { ...undone, origin: 'new' } })).toContain(
      'A new puzzle: no file holds any of it yet.</p><p class="chg-note">The changes were undone: the puzzle is as it was made.</p>',
    );
    expect(dropTip(undone)).toBe(DROP_TIP);
  });

  it('notes each origin but the file as opened; a rescue copy without its comparison once', () => {
    for (const o of CHANGE_ORIGIN_VALUES) {
      const note = originNote(o);
      expect(note === null).toBe(o === 'opened');
    }
    const say = (o: ChangeOrigin, entries: ChangeEntry[] = [NOTES]): string =>
      changesHtml({ kind: 'answer', changes: answer(entries, { origin: o }) });
    expect(say('opened')).not.toContain('chg-note');
    expect(say('imported')).toContain('Imported from another program’s file');
    expect(say('converted')).toContain('the file still holds the puzzle as it was');
    expect(say('importedPaused')).toContain('Opened from a paused solve file');
    expect(say('rescued')).toContain('the list compares it with the saved file');
    // the engine's one line of it is the note, not a line of its own; a game still listed
    const unknown = say('rescuedUnknown', [UNKNOWN, GAME]);
    expect(unknown).toContain('which parts of the puzzle changed is not known');
    expect(unknown).not.toContain('not known in detail');
    expect(unknown).toContain('Lost if you don’t save (1)');
    expect(changeGroups(answer([UNKNOWN], { origin: 'rescuedUnknown' }))).toEqual([]);
    expect(say('rescuedUnknown', [UNKNOWN])).not.toContain('No change to list');
    // nothing listed, nothing noted: said so
    expect(say('opened', [])).toBe('<p class="chg-note">No change to list.</p>');
    // an import unchanged: its note says why it is unsaved
    expect(say('imported', [])).not.toContain('No change to list');
  });

  it('says it is listing, or could not list, or nothing in the first moment', () => {
    expect(changesHtml({ kind: 'loading' })).toBe(`<p class="chg-wait">${LISTING}</p>`);
    expect(changesHtml({ kind: 'loading' }, false)).toBe('');
    expect(changesHtml({ kind: 'failed' })).toBe(`<p class="chg-wait">${NOT_LISTED}</p>`);
    expect(LISTING).toBe('Listing the changes…');
    expect(NOT_LISTED).toBe('The changes could not be listed.');
  });
});

describe('what opening the file dropped or converted (kind opened)', () => {
  // as the engine words them (decision 0057 amended 2026-12-10)
  const TRAY: ChangeEntry = {
    kind: 'opened',
    severity: 'removed',
    subject: 'File',
    text: 'Opened without its tray: a shape does not fit it (Save removes the tray from the file)',
  };
  const BURR: ChangeEntry = {
    kind: 'opened',
    severity: 'edit',
    subject: 'File',
    text: 'From BurrTools (or ShapeLogic before 2.1): Save rewrites the file in ShapeLogic’s format',
  };

  it('stands under Changes, never under what Don’t Save loses', () => {
    const groups = changeGroups(answer([SOLUTIONS, TRAY, BURR, NOTES]));
    expect(groups.map((g) => [g.id, g.entries])).toEqual([
      ['lost', [SOLUTIONS]],
      ['changes', [TRAY, BURR, NOTES]],
    ]);
    const html = changesHtml({ kind: 'answer', changes: answer([TRAY]) });
    expect(html).toContain('<h4>Changes (1)</h4>');
    expect(html).toContain(
      '<li><span class="chg-subj">File</span>: Opened without its tray: a shape does not fit it (Save removes the tray from the file)</li>',
    );
    expect(html).not.toContain('chg-lost');
    // nothing is lost by Don't Save: the file stays as it is
    expect(dropTip(answer([TRAY, BURR]))).toBe(DROP_TIP);
  });

  it('is what the unsaved mark says of a file only opened', () => {
    expect(markTitle(answer([BURR]))).toBe(
      'Unsaved changes:\nFile: From BurrTools (or ShapeLogic before 2.1): Save rewrites the file in ShapeLogic’s format',
    );
  });
});

describe('Don’t Save’s tooltip', () => {
  it('names what would be lost where that is short', () => {
    // nothing lost, or not known
    expect(dropTip(null)).toBe('Throw the unsaved changes away');
    expect(dropTip(answer([SHAPE, REMOVED]))).toBe('Throw the unsaved changes away');
    // solutions and a game, in the engine's words
    expect(dropTip(answer([SOLUTIONS, GAME, SHAPE]))).toBe(
      'Throw the unsaved changes away, with 1 solution found (212 moves) and a game of 34 moves',
    );
    expect(dropTip(answer([GAME]))).toBe('Throw the unsaved changes away, with a game of 34 moves');
    // singular; a game whose count is not known
    expect(dropTip(answer([{ ...GAME, moves: 1 }]))).toBe(
      'Throw the unsaved changes away, with a game of 1 move',
    );
    const unknownCount: ChangeEntry = { ...GAME };
    delete unknownCount.moves;
    expect(dropTip(answer([unknownCount]))).toBe(
      'Throw the unsaved changes away, with a game played by hand',
    );
  });

  it('points at the group where more is lost than it names', () => {
    expect(dropTip(answer([SOLUTIONS, SOLVE]))).toBe(
      'Throw the unsaved changes away, with 1 solution found (212 moves) and the rest listed under “Lost if you don’t save”',
    );
    expect(dropTip(answer([SOLVE]))).toBe(
      'Throw the unsaved changes away, with what is listed under “Lost if you don’t save”',
    );
    expect(dropTip(answer([SOLUTIONS, GAME, { ...SOLUTIONS, problem: 'p2' }]))).toBe(
      'Throw the unsaved changes away, with what is listed under “Lost if you don’t save”',
    );
    // lost ones the limit left out are not pointed at: those listed are
    expect(dropTip(answer([GAME], { more: 3, moreLost: 2 }))).toBe(
      'Throw the unsaved changes away, with a game of 34 moves',
    );
  });

  it('never counts a merge’s line, which heads the solutions it brought', () => {
    expect(dropTip(answer([MERGE, MERGED]))).toBe(
      'Throw the unsaved changes away, with 40 solutions merged from Bob.xmpuzzle',
    );
    expect(dropTip(answer([MERGE, MERGED, GAME]))).toBe(
      'Throw the unsaved changes away, with 40 solutions merged from Bob.xmpuzzle and a game of 34 moves',
    );
    // it stands first among the lost, as the engine puts it
    expect(changeGroups(answer([MERGE, MERGED, SHAPE]))[0]?.entries).toEqual([MERGE, MERGED]);
    expect(markTitle(answer([MERGE, MERGED]))).toBe(
      'Unsaved changes:\nMerged from “Bob.xmpuzzle”: 41 solutions in 2 problems\nProblem “Board 2”: 40 solutions merged from Bob.xmpuzzle',
    );
  });

  it('never counts a search, which its own line words', () => {
    expect(dropTip(answer([LEFT, SHAPE]))).toBe('Throw the unsaved changes away');
    expect(dropTip(answer([GAME, LEFT]))).toBe(
      'Throw the unsaved changes away, with a game of 34 moves',
    );
    // nor a rescue copy's line, which the plain words cover
    expect(dropTip(answer([UNKNOWN], { origin: 'rescuedUnknown' }))).toBe(DROP_TIP);
  });
});

describe('the unsaved mark’s tooltip', () => {
  it('names up to four lines in the engine’s order, lost first, then how many more', () => {
    expect(MARK_LIMIT).toBe(4);
    expect(markTitle(answer([GAME, SOLUTIONS, SHAPE, NOTES], { more: 1234 }))).toBe(
      [
        'Unsaved changes:',
        'Problem “Board 1”: game played by hand, 34 moves, not saved',
        'Problem “Board 1”: 1 solution found (212 moves)',
        'Shape “Heart”: cells and name changed (3 edits)',
        'Notes: changed',
        '… and 1,234 more (click for the list)',
      ].join('\n'),
    );
    // all of them told: no "more" line; one line alone
    expect(markTitle(answer([SHAPE]))).toBe(
      'Unsaved changes:\nShape “Heart”: cells and name changed (3 edits)',
    );
    // an answer of more than four keeps four and counts the rest with what was left out
    expect(markTitle(answer([GAME, SOLUTIONS, LEFT, SHAPE, REMOVED, NOTES], { more: 1 }))).toMatch(
      /\(3 edits\)\n… and 3 more \(click for the list\)$/,
    );
  });

  it('says the changes undone, a rescue copy not known in detail, or the plain words', () => {
    expect(markTitle(answer([], { sameAsSaved: true }))).toBe(
      'Unsaved changes:\nThe changes were undone: the puzzle is as it was saved.',
    );
    expect(markTitle(answer([], { sameAsSaved: true, origin: 'new' }))).toBe(
      'Unsaved changes:\nThe changes were undone: the puzzle is as it was made.',
    );
    expect(markTitle(answer([UNKNOWN], { origin: 'rescuedUnknown' }))).toMatch(
      /^Unsaved changes:\nReopened from a rescue copy: which parts of the puzzle changed is not known/,
    );
    // the rescue copy's own line is never listed, the others are
    expect(markTitle(answer([UNKNOWN, GAME], { origin: 'rescuedUnknown' }))).toBe(
      'Unsaved changes:\nProblem “Board 1”: game played by hand, 34 moves, not saved',
    );
    expect(markTitle(null)).toBe(MARK_TIP);
    expect(markTitle(answer([]))).toBe(MARK_TIP);
    expect(markTitle(answer([], { more: 2 }))).toBe(
      'Unsaved changes:\n… and 2 more (click for the list)',
    );
  });
});
