// SPDX-License-Identifier: GPL-3.0-or-later
//
// The state of File ▸ Merge 2 Puzzle Files…'s list (stage 7 of
// docs/PLAN_FINISHED/MERGE-PUZZLE-FILES-PLAN.md, "The app"), free of the DOM:
// the engine's items (merge.plan) as a tree of sections, items and the
// items of a problem (its solutions, game, Solver settings and paused
// solve); each item's choice, a checkbox over it (on: something of the
// other file is taken; off: this puzzle's stays, or the item is left out)
// and the tri-state of a section; the filters, Select all and Select none
// over the items shown (on the All filter, Select all replaces nothing of
// this puzzle); the needs followed as the list gives them (an item
// taken takes what it needs and that only the other file has; such a need
// left out leaves out the items that need it); and the choices sent to
// merge.preview and merge.apply, with whose unrecognized data is kept
// (the checkboxes below the list, and More info's words). The engine words every subject and
// detail and resolves the needs again (a different shape a problem needs
// is the engine's to pull in): this module works nothing out of the
// puzzles. Also the words of a merge made (the flash).

import type {
  MergeChoice,
  MergeItem,
  MergeOutcome,
  MergePlan,
  MergeSection,
} from '../../engine/api.generated.ts';

/** What the list shows: every item, or those of one status. */
export type MergeFilter = 'all' | 'different' | 'onlyB' | 'onlyA' | 'equal';

/** The filters in the order the bar shows them. */
export const MERGE_FILTERS: readonly MergeFilter[] = [
  'all',
  'different',
  'onlyB',
  'onlyA',
  'equal',
];

/** The sections a row of the first level stands for: the items without a parent. */
export type TopSection = Exclude<MergeSection, 'solutions' | 'games' | 'settings' | 'pausedSolves'>;

/** The sections in the order the list shows them. */
export const TOP_SECTIONS: readonly TopSection[] = [
  'shapes',
  'problems',
  'rodSets',
  'colors',
  'pictures',
  'notes',
  'other',
];

/** A section's title. */
export const SECTION_TITLES: Readonly<Record<MergeSection, string>> = {
  shapes: 'Shapes',
  problems: 'Problems',
  rodSets: 'Rod sets',
  colors: 'Colors',
  pictures: 'Pictures',
  notes: 'Notes',
  other: 'Other',
  solutions: 'Solutions',
  games: 'Game',
  settings: 'Solver settings',
  pausedSolves: 'Paused solve',
};

/** A choice's words in the item's menu; `other` is the other file's name. */
export function choiceLabel(choice: MergeChoice, other: string): string {
  switch (choice) {
    case 'keepA':
      return 'Keep this puzzle’s';
    case 'takeB':
      return `Take ${other}’s`;
    case 'keepBoth':
      return 'Keep both';
    case 'union':
      return 'Unite';
    case 'join':
      return 'Join both';
    case 'add':
      return 'Add';
    case 'skip':
      return 'Leave out';
  }
}

/** A status in words, where the engine's detail is empty. */
export function statusText(status: MergeItem['status'], other: string): string {
  switch (status) {
    case 'equal':
      return 'the same';
    case 'onlyA':
      return 'only here';
    case 'onlyB':
      return `only in ${other}`;
    case 'different':
      return 'different';
  }
}

/** A filter's words on its button. */
export function filterLabel(filter: MergeFilter, other: string): string {
  switch (filter) {
    case 'all':
      return 'All';
    case 'different':
      return 'Different';
    case 'onlyB':
      return `Only in ${other}`;
    case 'onlyA':
      return 'Only here';
    case 'equal':
      return 'Same';
  }
}

/** The words of a merge that was made: the flash. */
export function mergedText(other: string, outcome: MergeOutcome): string {
  if (!outcome.changed) {
    return `Nothing merged from “${other}”: this puzzle has all of it as chosen.`;
  }
  return `Merged “${other}”. ${outcome.summary} Save As to keep the combined file under a new name; Undo takes the merge back.`;
}

/** Whose unrecognized data a merge keeps: merge.preview's and merge.apply's `keepUnrecognized`. */
export interface KeepUnrecognized {
  a: boolean;
  b: boolean;
}

/** The defaults: this puzzle's kept, the other file's left out. */
export const KEEP_DEFAULTS: Readonly<KeepUnrecognized> = { a: true, b: false };

/** A checkbox below the list, "Keep unrecognized data from <name>", with its More info. */
export interface KeepBox {
  side: 'a' | 'b';
  /** The file's name: this puzzle's as the top bar shows it, or the other file's. */
  name: string;
  label: string;
  pieces: number;
  /** The data as XML in the tags it sits in (the engine's; shown as text, never as HTML). */
  text: string;
}

/** The checkboxes the dialog shows: one for each file that holds unrecognized data, this puzzle's first. */
export function keepBoxes(plan: MergePlan, nameA: string): KeepBox[] {
  const boxes: KeepBox[] = [];
  const add = (side: 'a' | 'b', name: string): void => {
    const u = plan.unrecognized[side];
    if (u.pieces > 0) {
      boxes.push({
        side,
        name,
        label: `Keep unrecognized data from ${name}`,
        pieces: u.pieces,
        text: u.text,
      });
    }
  };
  add('a', nameA);
  add('b', plan.otherName);
  return boxes;
}

/** The words of More info about a file's unrecognized data. */
export function unrecognizedWords(name: string): { title: string; body: string; caption: string } {
  return {
    title: `Unrecognized data in ${name}`,
    body:
      `${name} holds data that this version of ShapeLogic can’t read or use. It was probably ` +
      'written by another program that uses the .xmpuzzle format, such as BurrTools, or by a ' +
      'newer version of ShapeLogic. Kept, it is saved back unchanged, so that program can ' +
      'still use it; ShapeLogic itself ignores it. Left out, it is not in the merged puzzle.',
    caption: 'The unrecognized parts, with the tags they sit in:',
  };
}

/** What merge.preview and merge.apply are sent: the items' choices and whose unrecognized data is kept. */
export function mergeParams(
  tree: MergeTree,
  keep: Readonly<KeepUnrecognized>,
): { choices: { item: number; choice: MergeChoice }[]; keepUnrecognized: KeepUnrecognized } {
  return { choices: tree.choices(), keepUnrecognized: { a: keep.a, b: keep.b } };
}

/** The choices that leave the other file's part out: the checkbox off. */
const OFF: ReadonlySet<MergeChoice> = new Set<MergeChoice>(['keepA', 'skip']);

/**
 * The choice a checkbox turned on takes when the item's default is off and
 * no other was picked for it: the first of these it allows, those that
 * keep this puzzle's part (unite, add, join) before those that replace it.
 */
const ON_ORDER: readonly MergeChoice[] = ['union', 'add', 'join', 'takeB', 'keepBoth'];

/**
 * The choices that replace nothing of this puzzle: all that Select all and
 * a section's checkbox turn on under the All filter (nothing is lost by
 * default, and a click meant as "everything back" must not replace this
 * puzzle's shapes, games or settings). Replacing is an item's menu, or
 * Select all under another filter (Different).
 */
const KEEPING: readonly MergeChoice[] = ['union', 'add', 'join'];

/** A row of the list as shown: a section, an item, or the fold of a section's items that are the same. */
export interface MergeRow {
  kind: 'section' | 'item' | 'same';
  /** Names the row: `s:<section>`, `i:<key>`, `f:<section>`. */
  id: string;
  /** 1 a section, 2 its items and its fold, 3 a problem's items and those in the fold. */
  level: number;
  section: TopSection;
  /** The item of an item row. */
  item: MergeItem | null;
  /** Whether it has rows under it, and whether they are shown. */
  parent: boolean;
  expanded: boolean;
  /** The checkbox: null where there is nothing to choose. */
  check: 'on' | 'off' | 'mixed' | null;
  /** Shown only for an item under it that the filter shows (drawn dimmed). */
  context: boolean;
  /** A section's counts, or the fold's: "2 only in Bob.xmpuzzle, 1 different, 12 the same". */
  note: string;
}

/** The tree of a merge's list, its choices and what it shows. */
export class MergeTree {
  readonly plan: MergePlan;
  /** The other file's name, as the words give it. */
  readonly other: string;
  filter: MergeFilter = 'all';
  private readonly byKey = new Map<number, MergeItem>();
  private readonly children = new Map<number, MergeItem[]>();
  /** The items of each section without a parent, in the list's order. */
  private readonly tops = new Map<TopSection, MergeItem[]>();
  /** Who needs each item (its key to theirs). */
  private readonly neededBy = new Map<number, number[]>();
  private readonly choice = new Map<number, MergeChoice>();
  /** The choice that took the other file's part last picked for an item (the checkbox turned on again takes it). */
  private readonly lastOn = new Map<number, MergeChoice>();
  /** The rows opened (sections, problems, folds) and those closed that start open. */
  private readonly open = new Set<string>();
  private readonly closed = new Set<string>();

  constructor(plan: MergePlan) {
    this.plan = plan;
    this.other = plan.otherName;
    for (const item of plan.items) {
      this.byKey.set(item.key, item);
      if (item.choices.length > 0) {
        this.choice.set(item.key, item.choice);
      }
    }
    for (const item of plan.items) {
      if (item.parent !== undefined && this.byKey.has(item.parent)) {
        const list = this.children.get(item.parent) ?? [];
        list.push(item);
        this.children.set(item.parent, list);
      } else {
        const section = topOf(item.section);
        const list = this.tops.get(section) ?? [];
        list.push(item);
        this.tops.set(section, list);
      }
      for (const need of item.needs) {
        const list = this.neededBy.get(need) ?? [];
        list.push(item.key);
        this.neededBy.set(need, list);
      }
    }
  }

  /** An item by its key. */
  item(key: number): MergeItem | undefined {
    return this.byKey.get(key);
  }

  /** An item's choice now; its default where it has none to make. */
  choiceOf(key: number): MergeChoice {
    return this.choice.get(key) ?? this.byKey.get(key)?.choice ?? 'keepA';
  }

  /** Whether an item takes something of the other file (its checkbox on); false where there is no choice. */
  isOn(key: number): boolean {
    const c = this.choice.get(key);
    return c !== undefined && !OFF.has(c);
  }

  /** The choices to send: every item with choices and its choice now. */
  choices(): { item: number; choice: MergeChoice }[] {
    return [...this.choice].map(([item, choice]) => ({ item, choice }));
  }

  /**
   * Gives an item a choice it allows (its menu), then follows the needs:
   * on, what it needs that only the other file has is added; off with
   * nothing of it taken (left out), what needs it is left out too.
   */
  setChoice(key: number, choice: MergeChoice): void {
    const item = this.byKey.get(key);
    if (item?.choices.includes(choice) !== true) {
      return;
    }
    this.choice.set(key, choice);
    if (OFF.has(choice)) {
      this.leaveOut(item);
    } else {
      this.lastOn.set(key, choice);
      this.takeNeeds(item, new Set());
    }
  }

  /** Turns an item's checkbox on or off (its choice that takes the other file's part, or the one that keeps this puzzle's). */
  setOn(key: number, on: boolean): void {
    const item = this.byKey.get(key);
    if (item === undefined || item.choices.length === 0 || this.isOn(key) === on) {
      return;
    }
    const c = on ? this.onChoice(item) : offChoice(item);
    if (c !== null) {
      this.setChoice(key, c);
    }
  }

  /**
   * Turns many items on or off at once (Select all, a section's checkbox):
   * as setOn, but under the All filter an item is turned on only with a
   * choice that replaces nothing of this puzzle (KEEPING); one with none is
   * left as it is.
   */
  private setManyOn(items: readonly MergeItem[], on: boolean): void {
    for (const i of items) {
      if (!on || this.filter !== 'all') {
        this.setOn(i.key, on);
        continue;
      }
      const c = this.keepingChoice(i);
      if (c !== null && !this.isOn(i.key)) {
        this.setChoice(i.key, c);
      }
    }
  }

  /** The choice replacing nothing that an item turned on with others takes, or null: the last picked, the default, or the first of KEEPING it allows. */
  private keepingChoice(item: MergeItem): MergeChoice | null {
    const last = this.lastOn.get(item.key);
    if (last !== undefined && KEEPING.includes(last)) {
      return last;
    }
    if (KEEPING.includes(item.choice) && item.choices.includes(item.choice)) {
      return item.choice;
    }
    return KEEPING.find((c) => item.choices.includes(c)) ?? null;
  }

  /**
   * A row's checkbox clicked (Space on it): an item turned over; a section's
   * items shown all on, or all off when they were. Under the All filter
   * "all on" is every item on that can be turned on replacing nothing
   * (setManyOn), so a second click turns them off.
   */
  toggle(rowId: string): void {
    const row = this.parse(rowId);
    if (row === null) {
      return;
    }
    if (row.kind === 'item') {
      this.setOn(row.key, !this.isOn(row.key));
      return;
    }
    const items = this.shownChoiceItems(row.section);
    const can =
      this.filter === 'all'
        ? items.filter((i) => this.isOn(i.key) || this.keepingChoice(i) !== null)
        : items;
    this.setManyOn(items, !can.every((i) => this.isOn(i.key)));
  }

  /**
   * Select all (on) or Select none (off): every item the filter shows that
   * has a choice; under the All filter Select all replaces nothing of this
   * puzzle (setManyOn).
   */
  selectAll(on: boolean): void {
    for (const s of TOP_SECTIONS) {
      this.setManyOn(this.shownChoiceItems(s), on);
    }
  }

  /** Opens or closes a row with rows under it. */
  setExpanded(rowId: string, expanded: boolean): void {
    if (expanded) {
      this.open.add(rowId);
      this.closed.delete(rowId);
    } else {
      this.closed.add(rowId);
      this.open.delete(rowId);
    }
  }

  /** The rows shown, in order, under the filter and the rows opened. */
  rows(): MergeRow[] {
    const out: MergeRow[] = [];
    for (const section of TOP_SECTIONS) {
      const items = this.tops.get(section) ?? [];
      const shown = items.filter((i) => this.matchesTree(i));
      if (shown.length === 0) {
        continue;
      }
      const sid = `s:${section}`;
      // a section opens by itself when it has something to choose or to see apart from what is the same
      const open = this.isOpen(sid, shown.some((i) => !this.allEqual(i)) || this.filter !== 'all');
      const choiceItems = this.shownChoiceItems(section);
      out.push({
        kind: 'section',
        id: sid,
        level: 1,
        section,
        item: null,
        parent: true,
        expanded: open,
        check: this.checkOf(choiceItems),
        context: false,
        note: this.counts(items),
      });
      if (!open) {
        continue;
      }
      // under All, what is the same through and through goes into one fold
      // (unless that is the whole section, which is closed by itself then)
      const same = this.filter === 'all' ? shown.filter((i) => this.allEqual(i)) : [];
      const fold = same.length < shown.length ? same : [];
      for (const item of shown) {
        if (!fold.includes(item)) {
          this.pushItem(out, item, 2, section);
        }
      }
      if (fold.length > 0) {
        const fid = `f:${section}`;
        const fopen = this.isOpen(fid, false);
        out.push({
          kind: 'same',
          id: fid,
          level: 2,
          section,
          item: null,
          parent: true,
          expanded: fopen,
          check: null,
          context: false,
          note: `${String(fold.length)} the same`,
        });
        if (fopen) {
          for (const item of fold) {
            this.pushItem(out, item, 3, section);
          }
        }
      }
    }
    return out;
  }

  /**
   * The section's counts by status, over its items without a parent, and
   * the items under the same ones that differ: "1 only in Bob.xmpuzzle, 2
   * the same; 1 item under them differs"; "all the same".
   */
  counts(items: readonly MergeItem[]): string {
    const n = { onlyB: 0, different: 0, onlyA: 0, equal: 0 };
    let under = 0;
    for (const i of items) {
      n[i.status]++;
      if (i.status === 'equal') {
        under += (this.children.get(i.key) ?? []).filter((k) => !this.allEqual(k)).length;
      }
    }
    const inside =
      under === 0
        ? ''
        : `; ${String(under)} ${under === 1 ? 'item under them differs' : 'items under them differ'}`;
    if (n.equal === items.length) {
      return (items.length === 1 ? 'the same' : 'all the same') + inside;
    }
    return (
      [
        n.onlyB > 0 ? `${String(n.onlyB)} only in ${this.other}` : '',
        n.different > 0 ? `${String(n.different)} different` : '',
        n.onlyA > 0 ? `${String(n.onlyA)} only here` : '',
        n.equal > 0 ? `${String(n.equal)} the same` : '',
      ]
        .filter((x) => x !== '')
        .join(', ') + inside
    );
  }

  private pushItem(out: MergeRow[], item: MergeItem, level: number, section: TopSection): void {
    const kids = (this.children.get(item.key) ?? []).filter((k) => this.matchesTree(k));
    const id = `i:${String(item.key)}`;
    const expanded = kids.length > 0 && this.isOpen(id, true);
    out.push({
      kind: 'item',
      id,
      level,
      section,
      item,
      parent: kids.length > 0,
      expanded,
      check: item.choices.length === 0 ? null : this.isOn(item.key) ? 'on' : 'off',
      context: !this.matches(item),
      note: '',
    });
    if (expanded) {
      for (const k of kids) {
        this.pushItem(out, k, level + 1, section);
      }
    }
  }

  private isOpen(id: string, byDefault: boolean): boolean {
    return this.open.has(id) || (byDefault && !this.closed.has(id));
  }

  /** The item's status is the filter's. */
  private matches(item: MergeItem): boolean {
    return this.filter === 'all' || item.status === this.filter;
  }

  /** The item or one under it is shown. */
  private matchesTree(item: MergeItem): boolean {
    return (
      this.matches(item) || (this.children.get(item.key) ?? []).some((k) => this.matchesTree(k))
    );
  }

  /** The item and every one under it are the same in both files. */
  private allEqual(item: MergeItem): boolean {
    return (
      item.status === 'equal' &&
      item.choices.length === 0 &&
      (this.children.get(item.key) ?? []).every((k) => this.allEqual(k))
    );
  }

  /** The items of a section with a choice that the filter shows (themselves, not as context). */
  private shownChoiceItems(section: TopSection): MergeItem[] {
    const out: MergeItem[] = [];
    const walk = (items: readonly MergeItem[]): void => {
      for (const i of items) {
        if (i.choices.length > 0 && this.matches(i)) {
          out.push(i);
        }
        walk(this.children.get(i.key) ?? []);
      }
    };
    walk(this.tops.get(section) ?? []);
    return out;
  }

  private checkOf(items: readonly MergeItem[]): MergeRow['check'] {
    if (items.length === 0) {
      return null;
    }
    const on = items.filter((i) => this.isOn(i.key)).length;
    return on === 0 ? 'off' : on === items.length ? 'on' : 'mixed';
  }

  /** The choice the checkbox turned on takes: the last picked, the default, or the first of ON_ORDER. */
  private onChoice(item: MergeItem): MergeChoice | null {
    const last = this.lastOn.get(item.key);
    if (last !== undefined) {
      return last;
    }
    if (!OFF.has(item.choice) && item.choices.includes(item.choice)) {
      return item.choice;
    }
    return ON_ORDER.find((c) => item.choices.includes(c)) ?? null;
  }

  /** An item taken: what it needs that only the other file has comes too (and what that needs). */
  private takeNeeds(item: MergeItem, seen: Set<number>): void {
    for (const key of item.needs) {
      const need = this.byKey.get(key);
      if (need === undefined || seen.has(key)) {
        continue;
      }
      seen.add(key);
      if (!this.isOn(key) && need.choices.includes('skip')) {
        const c = this.onChoice(need);
        if (c !== null) {
          this.choice.set(key, c);
        }
      }
      this.takeNeeds(need, seen);
    }
  }

  /** An item left out (`skip`): what needs it is left out too, and what needs that. */
  private leaveOut(item: MergeItem): void {
    if (this.choice.get(item.key) !== 'skip') {
      // this puzzle's part stays: what needs the other file's comes with
      // it as the engine resolves (a copy pulled in, or the part replaced)
      return;
    }
    for (const key of this.neededBy.get(item.key) ?? []) {
      const by = this.byKey.get(key);
      if (by === undefined || !this.isOn(key)) {
        continue;
      }
      const c = offChoice(by);
      if (c !== null) {
        this.choice.set(key, c);
        this.leaveOut(by);
      }
    }
  }

  private parse(
    rowId: string,
  ): { kind: 'item'; key: number } | { kind: 'section'; section: TopSection } | null {
    if (rowId.startsWith('i:')) {
      const key = Number(rowId.slice(2));
      return this.byKey.has(key) ? { kind: 'item', key } : null;
    }
    if (rowId.startsWith('s:')) {
      const section = TOP_SECTIONS.find((s) => `s:${s}` === rowId);
      return section === undefined ? null : { kind: 'section', section };
    }
    return null;
  }
}

/** The section an item without a parent is listed in. */
function topOf(section: MergeSection): TopSection {
  switch (section) {
    case 'solutions':
    case 'games':
    case 'settings':
    case 'pausedSolves':
      return 'problems';
    default:
      return section;
  }
}

/** The choice that takes nothing of the other file: left out, or this puzzle's kept. */
function offChoice(item: MergeItem): MergeChoice | null {
  return item.choices.includes('skip') ? 'skip' : item.choices.includes('keepA') ? 'keepA' : null;
}
