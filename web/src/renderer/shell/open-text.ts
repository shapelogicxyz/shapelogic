// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words of what opening a file did (FILE-REPAIRS-AND-BACKUPS-PLAN,
// "The open report"; files.ts): the flash of the cleanup save on open,
// "Fixed and saved …" with what was fixed (the engine's words of each
// repair, the first few); the status line's words when that save failed
// (a read-only file or folder, a locked file, no backup kept first), the
// repairs then kept in memory with the document unsaved; and the lines the
// list of unsaved changes and the unsaved mark's tooltip get for those
// repairs, which the engine's list does not name (a file with cleanups
// alone is not `dirty` to the engine). Stage G's: the notice when a newer
// file opens, the question at its first save, and the note at the first
// save of a BurrTools file; and the question when that first save cannot
// keep the original first ("Save without a backup?"). DOM-free, for the
// unit tests.

import type { ChangeEntry, Repair, UnsavedChanges } from '../../engine/api.generated.ts';

/** How many repairs the flash names; the rest are counted. */
export const FLASH_REPAIRS = 3;

/**
 * The flash of the cleanup save on open: "Fixed and saved Bob.xmpuzzle: 2
 * problems given a uid, 7 shapes given a uid", the first FLASH_REPAIRS
 * repairs named and the rest counted ("a, b, c and 2 more").
 */
export function fixedText(name: string, repairs: readonly Repair[]): string {
  if (repairs.length === 0) {
    return `Fixed and saved ${name}`;
  }
  const named = repairs.slice(0, FLASH_REPAIRS).map((r) => r.text);
  const rest = repairs.length - named.length;
  return `Fixed and saved ${name}: ${named.join(', ')}${rest > 0 ? ` and ${String(rest)} more` : ''}`;
}

/**
 * The status line's words when the cleanup save on open failed (`failure`,
 * the save's words: "Save: …"): what opening fixed stays in the puzzle,
 * unsaved, until a save writes it.
 */
export function notFixedText(name: string, failure: string): string {
  const why = failure
    .replace(/^Save: /, '')
    .replace(/^Not saved: /, '')
    .replace(/\.$/, '');
  return `Opened ${name}, but what opening it fixed could not be saved: ${why}. It is kept until you save.`;
}

/** A repair not saved, as a line of the list of unsaved changes (subject File, as the engine's lines of what opening did). */
export function repairEntry(r: Repair): ChangeEntry {
  return {
    kind: 'opened',
    severity: 'edit',
    subject: 'File',
    text: `${r.text} as it opened, not saved yet`,
  };
}

/**
 * The engine's list of unsaved changes with the repairs a failed cleanup
 * save on open left (Store.unsavedRepairs) among the edits, after what
 * would be lost or removed (the engine's order); none: the list as it is.
 */
export function withRepairs(c: UnsavedChanges, repairs: readonly Repair[]): UnsavedChanges {
  if (repairs.length === 0) {
    return c;
  }
  const at = c.entries.findIndex((e) => e.severity === 'edit' || e.severity === 'minor');
  const cut = at < 0 ? c.entries.length : at;
  return {
    ...c,
    dirty: true,
    sameAsSaved: false,
    entries: [...c.entries.slice(0, cut), ...repairs.map(repairEntry), ...c.entries.slice(cut)],
  };
}

/** How many pieces of data a newer file holds that this version does not know (the report's `unknownDropped`; 0: none counted). */
export function unknownCount(repairs: readonly Repair[]): number {
  return repairs.find((r) => r.kind === 'unknownDropped')?.count ?? 0;
}

// "may be dropped when you save it", and the count where the report has one
function droppedTail(repairs: readonly Repair[]): string {
  const n = unknownCount(repairs);
  return n === 0 ? '.' : `: ${String(n)} ${n === 1 ? 'piece' : 'pieces'} of data.`;
}

/**
 * The notice when a file a newer ShapeLogic wrote opens (`origin` newer):
 * "Made with ShapeLogic 9.0.0, newer than this version (2.4.0). What this
 * version does not know may be dropped when you save it." With the count
 * of what the open dropped where it has one (": 3 pieces of data.").
 */
export function newerText(
  fileVersion: string | null,
  thisVersion: string,
  repairs: readonly Repair[],
): string {
  return `Made with ShapeLogic ${fileVersion ?? 'of a newer version'}, newer than this version (${thisVersion}). What this version does not know may be dropped when you save it${droppedTail(repairs)}`;
}

/** The question at the first save of a newer file (Save Anyway, Save As…, Cancel). */
export function newerSaveText(
  name: string,
  fileVersion: string | null,
  thisVersion: string,
  repairs: readonly Repair[],
): string {
  return `“${name}” was made with ShapeLogic ${fileVersion ?? 'of a newer version'}, newer than this version (${thisVersion}). What this version does not know may be dropped when you save it${droppedTail(repairs)}\nSave it over the file anyway, or as another file?`;
}

/** The note at the first save of a BurrTools file (Save, Save As…, Cancel). */
export const BURRTOOLS_SAVE_TEXT =
  'This file is from BurrTools (or an early ShapeLogic). Saving writes it in ShapeLogic’s format; BurrTools may not open it again. The original is kept for 90 days in View ▸ Manage Save Files.';

/**
 * The question when the first save over a BurrTools or newer file cannot
 * keep the file as it is first (Save Anyway, Cancel the default): why the
 * backup failed (`failure`, the main process's words), and what Save
 * Anyway does.
 */
export function noBackupSaveText(name: string, failure: string): string {
  const why = failure.replace(/\.$/, '');
  return `“${name}” could not be backed up before it is saved over: ${why}.\nSave Anyway writes over it with no copy of the original kept; Cancel leaves the file as it is.`;
}
