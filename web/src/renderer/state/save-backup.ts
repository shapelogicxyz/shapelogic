// SPDX-License-Identifier: GPL-3.0-or-later
//
// A save's backups (FILE-REPAIRS-AND-BACKUPS-PLAN, "Save backups": the
// main process's main/save-backups.ts keeps them). Every write of the
// puzzle file goes through Store.save (File ▸ Save and Save As, a save
// beside a running solve, a close's Save, the cleanup save on open), which
// around document.save takes the plan's four steps: (1) the changes list
// against the last save (document.changes), (2) the file as it is now kept
// by the main process as a `before` backup when it is not the newest
// backup of its path already, both before the write; (3) the write; (4) the
// file written backed up, with the list of step 1 (or, for the cleanup save
// on open, the open report's repairs) and the reason. A backup that is not
// kept never stops or fails File ▸ Save or Save As: its words come back
// with the save (the status line says so; the main process has logged
// why), and a list that could not be asked leaves the record without one.
// Two writes wait for their backup, the file written only once its
// `before` copy is kept (`backupFirst`), else not at all: the cleanup save
// on open (the user did not ask for it), and the first save over a
// BurrTools or newer file (the snapshot's `firstSave`: the original is
// what the user may want back), unless "Save without a backup?" was
// answered Save Anyway (`withoutBackup`; shell/files.ts asks it before any
// write or wait). DOM-free.

import type { FirstSave, Repair, UnsavedChanges } from '../../engine/api.generated.ts';
import type { BackupChanges, BackupKept, SaveReason, SlApp } from '../../engine/app-bridge.ts';
import type { EngineApi } from '../../engine/client-types.ts';

/** Why the puzzle file is written, as its backup records it: the reason, and for a cleanup save on open what opening it repaired. */
export interface SaveWhy {
  reason: SaveReason;
  /**
   * `fixOnOpen` (and a later save that writes what a failed one could not:
   * Store.unsavedRepairs): the open report's repairs (Snapshot.repairs),
   * the backup's record of what changed.
   */
  repairs?: readonly Repair[];
  /**
   * Save Anyway to "Save without a backup?": the first save over a
   * BurrTools or newer file is made though the file as it is could not be
   * backed up first (backupFirst then does not hold it back).
   */
  withoutBackup?: boolean;
}

/** What a save's backups need of the main process (window.slApp's). */
export type BackupApp = Pick<SlApp, 'keepBeforeSave' | 'backUpSave'>;

/** What steps 1 and 2 leave for the write. */
export interface BeforeSave {
  /**
   * The words of a `before` copy not kept (null: kept, none needed as the
   * file is its newest backup already or is not there, or no backups here).
   */
  failure: string | null;
  /** A backup of the file as it is now is in the main process's keeping (kept now, or its newest already). */
  kept: boolean;
  /**
   * Step 4, once the file is written (its path): the words of a backup not
   * kept, this one's or the `before` one's (null: kept, or none needed).
   * Never rejects.
   */
  after: (written: string) => Promise<string | null>;
}

/**
 * Whether a write may be made only once the file as it is was backed up:
 * the cleanup save on open, and the first save over a BurrTools or newer
 * file (`firstSave`: the snapshot's, for a save that writes the document's
 * own file; null for any other) unless Save Anyway was answered to "Save
 * without a backup?".
 */
export function backupFirst(why: SaveWhy, firstSave: FirstSave | null): boolean {
  return why.reason === 'fixOnOpen' || (firstSave !== null && why.withoutBackup !== true);
}

/** Why a cleanup save on open was not made: no backup of the file as it was could be kept first. */
export function noBackupFirstText(failure: string | null): string {
  return `Not saved: no backup of the file could be kept first${failure === null ? '' : ` (${failure.replace(/\.$/, '')})`}`;
}

/** A save's `why` when none is given: Save writes the document's own file, Save As the path chosen. */
export function saveWhyOf(path: string | undefined): SaveWhy {
  return { reason: path === undefined ? 'save' : 'saveAs' };
}

const messageOf = (e: unknown): string => (e instanceof Error ? e.message : String(e));

/** Why a keep failed, or null (kept, none needed, or no backups here: the demo). */
const failureOf = (k: BackupKept | null): string | null => (k === null || k.ok ? null : k.error);

/** The words of the backups a save did not keep (null: none). */
export function backupFailureText(before: string | null, after: string | null): string | null {
  const said: string[] = [];
  const why = (s: string): string => s.replace(/\.$/, '');
  if (after !== null) {
    said.push(`No backup was kept of this save: ${why(after)}.`);
  }
  if (before !== null) {
    said.push(`No backup was kept of the file as it was before: ${why(before)}.`);
  }
  return said.length === 0 ? null : said.join(' ');
}

/**
 * Steps 1 and 2, before document.save writes `target` (the file the save
 * writes: the document's own, or Save As's; null when not known, then no
 * `before` is kept): the changes list asked and the file as it is kept,
 * side by side. Resolves once both are done (the write must not begin
 * before the `before` copy is made), with step 4. Never rejects.
 */
export async function beforeSave(
  engine: Pick<EngineApi, 'call'>,
  app: BackupApp,
  target: string | null,
  why: SaveWhy,
): Promise<BeforeSave> {
  const [listed, kept] = await Promise.all([
    engine.call('document.changes').then(
      (c: UnsavedChanges) => c,
      () => null,
    ),
    target === null
      ? Promise.resolve(null)
      : app
          .keepBeforeSave(target)
          .catch((e: unknown): BackupKept => ({ ok: false, error: messageOf(e) })),
  ]);
  const before = failureOf(kept);
  const changes: BackupChanges = {
    entries: listed?.entries ?? null,
    more: listed?.more ?? 0,
    origin: listed?.origin ?? null,
    repairs: [...(why.repairs ?? [])],
  };
  return {
    failure: before,
    kept: kept?.ok === true,
    after: async (written) => {
      let after: string | null;
      try {
        after = failureOf(await app.backUpSave(written, why.reason, changes));
      } catch (e) {
        after = messageOf(e);
      }
      return backupFailureText(before, after);
    },
  };
}
