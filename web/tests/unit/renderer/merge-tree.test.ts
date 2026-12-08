// SPDX-License-Identifier: GPL-3.0-or-later
//
// The list of File ▸ Merge 2 Puzzle Files… (shell/merge-tree.ts), on a
// list as merge.plan gives one: the sections in order, a problem's items
// under it, what is the same folded; each filter; Select all and Select
// none over the items shown; a section's tri-state and its toggle; a need
// only the other file has taken with its item, and an item left out with
// its need; a different need left to the engine; the choice a checkbox
// turned on again takes; the choices sent; the checkboxes of each file's
// unrecognized data (shown only for a file that has some, this puzzle's
// checked and the other's not, sent with the choices) and More info's words.

import { describe, expect, it } from 'vitest';

import type { MergeItem, MergePlan } from '../../../src/engine/api.generated.ts';
import {
  KEEP_DEFAULTS,
  keepBoxes,
  mergedText,
  mergeParams,
  MergeTree,
  unrecognizedWords,
} from '../../../src/renderer/shell/merge-tree.ts';

/** An item with the fields a test does not name left plain. */
function item(
  key: number,
  over: Partial<MergeItem> & Pick<MergeItem, 'section' | 'status'>,
): MergeItem {
  return {
    key,
    subject: `Item ${String(key)}`,
    detail: '',
    choices: [],
    choice: 'keepA',
    needs: [],
    warnings: [],
    ...over,
  };
}

/** The choices of an item only the other file has. */
const ADD: Pick<MergeItem, 'choices' | 'choice'> = { choices: ['add', 'skip'], choice: 'add' };

/** A list of every kind of row: shapes the same, one renamed, one only there; problems with their solutions and game; a color only there; the notes. */
function plan(): MergePlan {
  return {
    revision: 4,
    otherName: 'Bob.xmpuzzle',
    unrecognized: { a: { pieces: 0, text: '' }, b: { pieces: 0, text: '' } },
    items: [
      item(0, { section: 'colors', status: 'onlyB', subject: 'Color C3', ...ADD }),
      item(1, { section: 'shapes', status: 'equal', subject: 'Shape “Result”', a: 's1', b: 's1' }),
      item(2, {
        section: 'shapes',
        status: 'different',
        subject: 'Shape “Cage”',
        detail: 'renamed: “Cage” here, “Box” there',
        a: 's2',
        b: 's2',
        choices: ['keepA', 'takeB', 'keepBoth'],
      }),
      item(3, { section: 'shapes', status: 'equal', subject: 'Shape S3', a: 's3', b: 's3' }),
      item(4, {
        section: 'shapes',
        status: 'onlyB',
        subject: 'Shape “Rook”',
        b: 's9',
        needs: [0],
        ...ADD,
      }),
      item(5, { section: 'problems', status: 'equal', subject: 'Problem “P1”', a: 'p5', b: 'p5' }),
      item(6, { section: 'solutions', status: 'onlyA', parent: 5, subject: 'Problem “P1”' }),
      item(7, { section: 'problems', status: 'equal', subject: 'Problem “P2”', a: 'p6', b: 'p6' }),
      item(8, {
        section: 'solutions',
        status: 'different',
        parent: 7,
        subject: 'Problem “P2”',
        detail: 'here 3, there 5; 2 in common',
        choices: ['union', 'keepA', 'takeB'],
        choice: 'union',
        solutions: { onlyA: 1, onlyB: 3, common: 2, staleB: 0, fullerB: 0 },
      }),
      item(9, {
        section: 'games',
        status: 'different',
        parent: 7,
        subject: 'Problem “P2”',
        choices: ['keepA', 'takeB'],
      }),
      item(10, {
        section: 'problems',
        status: 'onlyB',
        subject: 'Problem “Board 4”',
        b: 'p12',
        needs: [4, 2],
        ...ADD,
      }),
      item(11, {
        section: 'notes',
        status: 'different',
        subject: 'Notes',
        detail: 'changed in both',
        choices: ['keepA', 'takeB', 'join'],
      }),
    ],
  };
}

/** The rows shown as "id level check", context rows marked. */
function shown(t: MergeTree): string[] {
  return t
    .rows()
    .map(
      (r) =>
        `${r.id} ${String(r.level)}${r.check === null ? '' : ` ${r.check}`}${r.context ? ' ctx' : ''}`,
    );
}

/** Every item's choice now. */
function chosen(t: MergeTree): Record<number, string> {
  return Object.fromEntries(t.choices().map((c) => [c.item, c.choice]));
}

describe('the merge list', () => {
  it('lists the sections in order, a problem’s items under it, what is the same folded', () => {
    const t = new MergeTree(plan());
    expect(shown(t)).toEqual([
      's:shapes 1 mixed',
      'i:2 2 off',
      'i:4 2 on',
      'f:shapes 2',
      's:problems 1 mixed',
      'i:5 2',
      'i:6 3',
      'i:7 2',
      'i:8 3 on',
      'i:9 3 off',
      'i:10 2 on',
      's:colors 1 on',
      'i:0 2 on',
      's:notes 1 off',
      'i:11 2 off',
    ]);
    const rows = t.rows();
    expect(rows.find((r) => r.id === 's:shapes')?.note).toBe(
      '1 only in Bob.xmpuzzle, 1 different, 2 the same',
    );
    // the problems the same, with what differs under them counted
    expect(rows.find((r) => r.id === 's:problems')?.note).toBe(
      '1 only in Bob.xmpuzzle, 2 the same; 3 items under them differ',
    );
    expect(rows.find((r) => r.id === 'f:shapes')).toMatchObject({
      note: '2 the same',
      expanded: false,
    });
    // the fold opened: the shapes the same, a level down
    t.setExpanded('f:shapes', true);
    expect(shown(t).slice(3, 6)).toEqual(['f:shapes 2', 'i:1 3', 'i:3 3']);
    // a problem closed hides its items
    t.setExpanded('i:7', false);
    expect(shown(t)).not.toContain('i:8 3 on');
  });

  it('closes a section that is the same throughout, without a fold', () => {
    const p = plan();
    p.items = [
      item(0, { section: 'colors', status: 'equal', subject: 'Color C1' }),
      item(1, { section: 'colors', status: 'equal', subject: 'Color C2' }),
    ];
    const t = new MergeTree(p);
    expect(t.rows()).toMatchObject([
      { id: 's:colors', expanded: false, check: null, note: 'all the same' },
    ]);
    t.setExpanded('s:colors', true);
    expect(shown(t)).toEqual(['s:colors 1', 'i:0 2', 'i:1 2']);
  });

  it('shows by filter: an item of the status, a problem as context for its items', () => {
    const t = new MergeTree(plan());
    t.filter = 'onlyB';
    expect(shown(t)).toEqual([
      's:shapes 1 on',
      'i:4 2 on',
      's:problems 1 on',
      'i:10 2 on',
      's:colors 1 on',
      'i:0 2 on',
    ]);
    t.filter = 'different';
    expect(shown(t)).toEqual([
      's:shapes 1 off',
      'i:2 2 off',
      's:problems 1 mixed',
      'i:7 2 ctx',
      'i:8 3 on',
      'i:9 3 off',
      's:notes 1 off',
      'i:11 2 off',
    ]);
    t.filter = 'onlyA';
    expect(shown(t)).toEqual(['s:problems 1', 'i:5 2 ctx', 'i:6 3']);
    t.filter = 'equal';
    expect(shown(t)).toEqual(['s:shapes 1', 'i:1 2', 'i:3 2', 's:problems 1', 'i:5 2', 'i:7 2']);
  });

  it('selects all and none over the items shown, the defaults to start with', () => {
    const t = new MergeTree(plan());
    expect(chosen(t)).toEqual({
      0: 'add',
      2: 'keepA',
      4: 'add',
      8: 'union',
      9: 'keepA',
      10: 'add',
      11: 'keepA',
    });
    t.selectAll(false);
    expect(chosen(t)).toEqual({
      0: 'skip',
      2: 'keepA',
      4: 'skip',
      8: 'keepA',
      9: 'keepA',
      10: 'skip',
      11: 'keepA',
    });
    // on, under All: only what replaces nothing of this puzzle (unite, add,
    // join); the shape and the game that differ keep this puzzle's
    t.selectAll(true);
    expect(chosen(t)).toEqual({
      0: 'add',
      2: 'keepA',
      4: 'add',
      8: 'union',
      9: 'keepA',
      10: 'add',
      11: 'join',
    });
    // a replacing choice picked in an item's menu stays
    t.setChoice(9, 'takeB');
    t.selectAll(true);
    expect(t.choiceOf(9)).toBe('takeB');
    // under a filter, only the items it shows, the other file's taken where
    // nothing else takes it (Different: what replaces this puzzle's too)
    t.selectAll(false);
    t.filter = 'different';
    t.selectAll(true);
    expect(chosen(t)).toEqual({
      0: 'skip',
      2: 'takeB',
      4: 'skip',
      8: 'union',
      9: 'takeB',
      10: 'skip',
      11: 'join',
    });
  });

  it('turns a section’s items over together: all on, then all off', () => {
    const t = new MergeTree(plan());
    t.selectAll(false);
    // on, under All: what replaces nothing (the shape only there), the
    // shape that differs keeps this puzzle's
    t.toggle('s:shapes');
    expect(chosen(t)).toMatchObject({ 2: 'keepA', 4: 'add' });
    expect(t.rows().find((r) => r.id === 's:shapes')?.check).toBe('mixed');
    // all that could be turned on is: off
    t.toggle('s:shapes');
    // off: Rook left out takes the problem that needs it along
    expect(chosen(t)).toMatchObject({ 2: 'keepA', 4: 'skip', 10: 'skip' });
    expect(t.rows().find((r) => r.id === 's:shapes')?.check).toBe('off');
    // under Different, the section on takes the other file's shape
    t.filter = 'different';
    t.toggle('s:shapes');
    expect(chosen(t)).toMatchObject({ 2: 'takeB', 4: 'skip' });
    t.filter = 'all';
    // an item's own toggle
    t.toggle('i:9');
    expect(t.choiceOf(9)).toBe('takeB');
    // rows with nothing to choose are not turned over
    t.toggle('i:1');
    t.toggle('f:shapes');
    expect(t.choiceOf(1)).toBe('keepA');
  });

  it('follows the needs: a need only there comes with its item, an item goes with its need', () => {
    const t = new MergeTree(plan());
    t.selectAll(false);
    // Board 4 needs Rook, which needs color C3: both come; the different
    // Cage is the engine's (kept both or replaced, as its own choice says)
    t.setOn(10, true);
    expect(chosen(t)).toMatchObject({ 0: 'add', 2: 'keepA', 4: 'add', 10: 'add' });
    // C3 left out: Rook, then Board 4 left out with it
    t.setOn(0, false);
    expect(chosen(t)).toMatchObject({ 0: 'skip', 4: 'skip', 10: 'skip' });
    // Cage kept as this puzzle has it leaves Board 4 in: the engine pulls a copy in
    t.setOn(10, true);
    t.setChoice(2, 'keepA');
    expect(t.choiceOf(10)).toBe('add');
  });

  it('turns a checkbox on again with the choice picked last; refuses a choice an item does not allow', () => {
    const t = new MergeTree(plan());
    t.setChoice(2, 'keepBoth');
    expect(t.isOn(2)).toBe(true);
    t.setOn(2, false);
    expect(t.choiceOf(2)).toBe('keepA');
    t.setOn(2, true);
    expect(t.choiceOf(2)).toBe('keepBoth');
    t.setChoice(2, 'union');
    expect(t.choiceOf(2)).toBe('keepBoth');
    // an item without choices sends none
    t.setChoice(1, 'takeB');
    expect(t.choices().some((c) => c.item === 1)).toBe(false);
    expect(t.choiceOf(1)).toBe('keepA');
  });

  it('words a merge made, and one that changed nothing', () => {
    const outcome = {
      revision: 9,
      changed: true,
      summary: 'Adds 1 problem, 1 solution; leaves 1 difference as it is.',
      added: {
        shapes: 0,
        colors: 0,
        pictures: 0,
        rodSets: 0,
        problems: 1,
        solutions: 1,
        takeAparts: 0,
        games: 0,
        notes: 0,
        settings: 0,
      },
      replaced: {
        shapes: 0,
        colors: 0,
        pictures: 0,
        rodSets: 0,
        problems: 0,
        solutions: 0,
        takeAparts: 0,
        games: 0,
        notes: 0,
        settings: 0,
      },
      shapes: [],
      problems: ['p12'],
      solutions: [],
      games: [],
      notMerged: 0,
      notes: [],
    };
    expect(mergedText('Bob.xmpuzzle', outcome)).toBe(
      'Merged “Bob.xmpuzzle”. Adds 1 problem, 1 solution; leaves 1 difference as it is. Save As to keep the combined file under a new name; Undo takes the merge back.',
    );
    expect(mergedText('Bob.xmpuzzle', { ...outcome, changed: false })).toBe(
      'Nothing merged from “Bob.xmpuzzle”: this puzzle has all of it as chosen.',
    );
  });
});

describe('the unrecognized data of each file', () => {
  const xml = '<puzzle>\n  <printer model="Mk4"/>\n</puzzle>\n';

  it('has a checkbox only for a file that holds some, this puzzle’s first', () => {
    expect(keepBoxes(plan(), 'Ann.xmpuzzle')).toEqual([]);
    const both: MergePlan = {
      ...plan(),
      unrecognized: { a: { pieces: 2, text: xml }, b: { pieces: 1, text: xml } },
    };
    expect(keepBoxes(both, 'Ann.xmpuzzle')).toEqual([
      {
        side: 'a',
        name: 'Ann.xmpuzzle',
        label: 'Keep unrecognized data from Ann.xmpuzzle',
        pieces: 2,
        text: xml,
      },
      {
        side: 'b',
        name: 'Bob.xmpuzzle',
        label: 'Keep unrecognized data from Bob.xmpuzzle',
        pieces: 1,
        text: xml,
      },
    ]);
    const onlyB: MergePlan = {
      ...plan(),
      unrecognized: { a: { pieces: 0, text: '' }, b: { pieces: 1, text: xml } },
    };
    expect(keepBoxes(onlyB, 'Ann.xmpuzzle').map((b) => b.side)).toEqual(['b']);
  });

  it('keeps this puzzle’s and leaves out the other file’s by default, and sends what the boxes say', () => {
    expect(KEEP_DEFAULTS).toEqual({ a: true, b: false });
    const tree = new MergeTree(plan());
    const keep = { ...KEEP_DEFAULTS };
    expect(mergeParams(tree, keep)).toEqual({
      choices: tree.choices(),
      keepUnrecognized: { a: true, b: false },
    });
    keep.a = false;
    keep.b = true;
    const sent = mergeParams(tree, keep);
    expect(sent.keepUnrecognized).toEqual({ a: false, b: true });
    // a copy: the boxes changed later do not change what was sent
    keep.b = false;
    expect(sent.keepUnrecognized.b).toBe(true);
  });

  it('says what the data is in More info', () => {
    expect(unrecognizedWords('Bob.xmpuzzle')).toEqual({
      title: 'Unrecognized data in Bob.xmpuzzle',
      body:
        'Bob.xmpuzzle holds data that this version of ShapeLogic can’t read or use. It was probably ' +
        'written by another program that uses the .xmpuzzle format, such as BurrTools, or by a newer ' +
        'version of ShapeLogic. Kept, it is saved back unchanged, so that program can still use it; ' +
        'ShapeLogic itself ignores it. Left out, it is not in the merged puzzle.',
      caption: 'The unrecognized parts, with the tags they sit in:',
    });
  });
});
