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
// alone is not `dirty` to the engine). DOM-free, for the unit tests.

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
