// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words of the list of unsaved changes (document.changes; docs/
// PLAN_FINISHED/CHANGES-SINCE-SAVE-PLAN.md, "The app"): the Unsaved changes
// question shows it under its text (files.ts, through changes-list.ts).
// The engine words each line ("Problem “Board 1”: 1 solution found (212
// moves)"); here they are put in groups whose titles say what Don't Save
// does, so that every line under a title is true of it:
// - "Lost if you don’t save": what took computing or playing (solutions,
//   a solve, take-aparts, a game played by hand; a file merged in heads
//   the solutions it brought, "merged from" that file);
// - "Searches": a solve running or a search saved in the cache folders,
//   whose line says itself which choice leaves it with nothing to carry it
//   on (Don't Save, Save or either), so the title claims nothing;
// - "Changes": the edits, what Save takes out of the file, the orders.
// Also the loading and failure lines, the origin's note, the changes
// undone, "… and N more", Don't Save's tooltip, and the tooltip of the
// unsaved mark after the puzzle's name (topbar.ts: its first lines, lost
// first as the engine orders them). DOM-free, for the unit tests.

import type { ChangeEntry, ChangeOrigin, UnsavedChanges } from '../../engine/api.generated.ts';
import { esc } from './html.ts';

/** The list while the engine has not answered yet. */
export const LISTING = 'Listing the changes…';

/** The list when the engine refused, failed or did not answer in time. */
export const NOT_LISTED = 'The changes could not be listed.';

/** How long the question waits for the list before it says it could not be listed (ms). */
export const LIST_WAIT_MS = 2000;

/** How many entries the question asks for. */
export const LIST_LIMIT = 100;

/** How many entries the unsaved mark's tooltip asks for. */
export const MARK_LIMIT = 4;

/** The unsaved mark's name for a screen reader (its tooltip says what changed). */
export const MARK_LABEL = 'Unsaved changes: show the list';

/** The unsaved mark's tooltip before the engine answers, or when it cannot. */
export const MARK_TIP = 'Unsaved changes (click for the list)';

/** Where Don't Save's words go when nothing would be lost. */
export const DROP_TIP = 'Throw the unsaved changes away';

/** The title of the group of what Don't Save throws away for good. */
export const LOST_TITLE = 'Lost if you don’t save';

/** What the cache manager is called, for the searches' hint. */
const CACHE_HINT =
  'A saved search stays in the cache folder until it is deleted: View ▸ Manage Cache and Autosave Files.';

/** "1,234". */
const n = (x: number): string => x.toLocaleString('en-US');

/** A group of the list. */
export interface ChangeGroup {
  /** `lost`, `searches` or `changes` (the class the sheet draws it by). */
  id: 'lost' | 'searches' | 'changes';
  /** Its title, with its count: "Lost if you don’t save (3)". */
  title: string;
  entries: ChangeEntry[];
}

/** The class each group is drawn by (written whole: the sheet's checks look for it). */
const GROUP_CLASS: Readonly<Record<ChangeGroup['id'], string>> = {
  lost: 'chg-lost',
  searches: 'chg-searches',
  changes: 'chg-changes',
};

/** The note above the list: what it compares with, where that is not the file as opened or saved. */
export function originNote(origin: ChangeOrigin): string | null {
  switch (origin) {
    case 'new':
      return 'A new puzzle: no file holds any of it yet.';
    case 'imported':
      return 'Imported from another program’s file: no ShapeLogic file holds it yet.';
    case 'converted':
      return 'Converted to another grid: the file still holds the puzzle as it was.';
    case 'importedPaused':
      return 'Opened from a paused solve file: no puzzle file holds it yet.';
    case 'rescued':
      return 'Reopened from a rescue copy: the list compares it with the saved file.';
    case 'rescuedUnknown':
      return 'Reopened from a rescue copy: which parts of the puzzle changed is not known, so all of the changes are lost if you don’t save.';
    case 'opened':
      return null;
  }
}

/** What the list says when the changes were made and undone (UnsavedChanges.sameAsSaved). */
export function sameAsSavedText(origin: ChangeOrigin): string {
  return origin === 'new'
    ? 'The changes were undone: the puzzle is as it was made.'
    : 'The changes were undone: the puzzle is as it was saved.';
}

/**
 * The one entry of a rescue copy reopened without what it was compared
 * with: the origin's note says it, so it is not listed again.
 */
function unknownEntry(c: UnsavedChanges, e: ChangeEntry): boolean {
  return c.origin === 'rescuedUnknown' && e.kind === 'other' && e.severity === 'lost';
}

/** The entries in their groups, in the engine's order within each; empty groups left out. */
export function changeGroups(c: UnsavedChanges): ChangeGroup[] {
  const lost: ChangeEntry[] = [];
  const searches: ChangeEntry[] = [];
  const changes: ChangeEntry[] = [];
  for (const e of c.entries) {
    if (unknownEntry(c, e)) {
      continue;
    }
    if (e.kind === 'search') {
      searches.push(e);
    } else if (e.severity === 'lost') {
      lost.push(e);
    } else {
      changes.push(e);
    }
  }
  const group = (id: ChangeGroup['id'], title: string, entries: ChangeEntry[]): ChangeGroup[] =>
    entries.length === 0 ? [] : [{ id, title: `${title} (${n(entries.length)})`, entries }];
  return [
    ...group('lost', LOST_TITLE, lost),
    ...group('searches', 'Searches', searches),
    ...group('changes', 'Changes', changes),
  ];
}

/** "… and 12 more", where the limit left entries out; null when none was. */
export function moreLine(c: UnsavedChanges): string | null {
  if (c.more <= 0) {
    return null;
  }
  // (the lost ones are never cut before the others, so these are rare: a
  // hundred lines of results or games before them)
  return c.moreLost > 0
    ? `… and ${n(c.more)} more (${n(c.moreLost)} of them results, games or searches)`
    : `… and ${n(c.more)} more`;
}

/** A game in Don't Save's words: "a game of 34 moves". */
function gameWords(e: ChangeEntry): string {
  return e.moves === undefined
    ? 'a game played by hand'
    : `a game of ${n(e.moves)} ${e.moves === 1 ? 'move' : 'moves'}`;
}

/**
 * Don't Save's tooltip: what it throws away, naming what would be lost
 * where that is short ("…, with 1 solution found and a game of 34
 * moves"), else pointing at the group. The searches are left out: some
 * lines say Save, not Don't Save, leaves them with nothing to carry them
 * on; so is a merge's line, which heads the solutions it brought (their
 * own lines name them). `c` null: the list is not known (loading, failed).
 */
export function dropTip(c: UnsavedChanges | null): string {
  if (c === null) {
    return DROP_TIP;
  }
  const lost = c.entries.filter(
    (e) =>
      e.kind !== 'search' && e.kind !== 'merge' && e.severity === 'lost' && !unknownEntry(c, e),
  );
  // what can be named as it is: a game, and the solutions found (the engine's own words)
  const named = lost
    .filter((e) => e.kind === 'game' || e.kind === 'solutions')
    .map((e) => (e.kind === 'game' ? gameWords(e) : e.text));
  // (what the limit left out is not named: those listed are what it points at)
  const rest = lost.length - named.length;
  if (lost.length === 0) {
    return DROP_TIP;
  }
  const where = `listed under “${LOST_TITLE}”`;
  if (named.length === 0 || named.length > 2) {
    return `${DROP_TIP}, with what is ${where}`;
  }
  const said = named.join(' and ');
  return rest === 0
    ? `${DROP_TIP}, with ${said}`
    : `${DROP_TIP}, with ${said} and the rest ${where}`;
}

/**
 * The unsaved mark's tooltip: "Unsaved changes:", then the first lines of
 * the answer asked with MARK_LIMIT (the engine puts the lost first), then
 * "… and N more (click for the list)" where the limit left some out; the
 * changes undone, or a rescue copy's changes not known in detail, said in
 * place of the lines. `c` null: the list is not known (not asked yet, or
 * the engine did not answer).
 */
export function markTitle(c: UnsavedChanges | null): string {
  if (c === null) {
    return MARK_TIP;
  }
  if (c.sameAsSaved) {
    return `Unsaved changes:\n${sameAsSavedText(c.origin)}`;
  }
  const listed = c.entries.filter((e) => !unknownEntry(c, e));
  const lines = listed.slice(0, MARK_LIMIT).map((e) => `${e.subject}: ${e.text}`);
  // the lines the limit left out, and those of an answer asked with more
  const more = c.more + Math.max(0, listed.length - MARK_LIMIT);
  const note = originNote(c.origin);
  if (lines.length === 0 && c.origin === 'rescuedUnknown' && note !== null) {
    lines.push(note);
  }
  if (lines.length === 0 && more === 0) {
    return MARK_TIP;
  }
  if (more > 0) {
    lines.push(`… and ${n(more)} more (click for the list)`);
  }
  return `Unsaved changes:\n${lines.join('\n')}`;
}

/** An entry's line: its subject, then what changed; a search's folders in its tooltip. */
function entryHtml(e: ChangeEntry): string {
  const title =
    e.folders === undefined || e.folders.length === 0
      ? ''
      : ` title="${esc(`Saved in:\n${e.folders.join('\n')}`)}"`;
  return `<li${title}><span class="chg-subj">${esc(e.subject)}</span>: ${esc(e.text)}</li>`;
}

/** What the list shows: the engine's answer, or that it is coming, or that it could not be had. */
export type ListState =
  { kind: 'loading' } | { kind: 'failed' } | { kind: 'answer'; changes: UnsavedChanges };

/**
 * The list's inner HTML (escaped): the origin's note, the groups with
 * their titles, "… and N more"; or the changes undone; or the loading or
 * failure line. `loading` false draws nothing while loading (the first
 * moment: an answer that comes at once does not flash the line).
 */
export function changesHtml(state: ListState, loading = true): string {
  if (state.kind === 'loading') {
    return loading ? `<p class="chg-wait">${esc(LISTING)}</p>` : '';
  }
  if (state.kind === 'failed') {
    return `<p class="chg-wait">${esc(NOT_LISTED)}</p>`;
  }
  const c = state.changes;
  const note = originNote(c.origin);
  const parts: string[] = [];
  if (note !== null) {
    parts.push(`<p class="chg-note">${esc(note)}</p>`);
  }
  if (c.sameAsSaved) {
    parts.push(`<p class="chg-note">${esc(sameAsSavedText(c.origin))}</p>`);
    return parts.join('');
  }
  const groups = changeGroups(c);
  for (const g of groups) {
    const hint =
      g.id === 'searches' && g.entries.some((e) => e.folders !== undefined)
        ? `<p class="chg-hint">${esc(CACHE_HINT)}</p>`
        : '';
    parts.push(
      `<section class="chg-group ${GROUP_CLASS[g.id]}"><h4>${esc(g.title)}</h4><ul>${g.entries.map(entryHtml).join('')}</ul>${hint}</section>`,
    );
  }
  const more = moreLine(c);
  if (more !== null) {
    parts.push(`<p class="chg-more">${esc(more)}</p>`);
  }
  if (groups.length === 0 && more === null && note === null) {
    parts.push(`<p class="chg-note">No change to list.</p>`);
  }
  return parts.join('');
}
