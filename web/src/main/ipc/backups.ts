// SPDX-License-Identifier: GPL-3.0-or-later
//
// window.slApp's save backups (a group of ../app-ipc.ts; save-backups.ts):
// kept around each write of the puzzle file, listed, read and deleted for
// View ▸ Manage Save Files. A window names the file it writes, but the
// main process copies a file only when the window may save to it: one its
// dialogs, a drop, Open Recent, the system or a record handed it
// (path-grants.ts), that it owns or that no window holds, and not one it
// holds read-only (path-owners.ts's `mayWrite`, the rule its engine's
// document.save is held to). The bytes are read from the disk here, never
// taken from the renderer; what changed is checked and kept as the
// engine's words. A backup that is not kept is told to the window (its
// save goes on) and logged. Reading a backup grants its file, and the file
// it is of, to the window's engine: Restore opens the one to stand for the
// other (document.open's `path` and `as`); reading its record for the
// details grants nothing. Open as Copy opens a new window that is handed
// the backup's file alone (the main process names it, from the id, as Open
// Recent hands a file). Backups and files are deleted by the ids their
// list gave. A file in the backups' folder that the window was handed as a
// file to open (File ▸ Open, a drop) is told as a backup (`sl:backup-at`):
// it opens as an untitled copy, never as its own file.

import type { WebContents } from 'electron';

import { backupChangesOf, isSaveReason } from '../../engine/app-bridge.ts';
import type { BackupKept } from '../../engine/app-bridge.ts';
import type { AppLog } from '../app-log.ts';
import type { PathGrants } from '../path-grants.ts';
import type { PathOwners } from '../path-owners.ts';
import type { SaveBackups } from '../save-backups.ts';
import type { Registrar } from './register.ts';

/** What the save backups need of the main process. */
export interface BackupsIpc {
  /** The backups in the app's data folder. */
  backups: Pick<
    SaveBackups,
    'keepBefore' | 'keep' | 'list' | 'read' | 'remove' | 'removeFile' | 'copyOf'
  >;
  /** The files each window was handed (a backup is made only of those), and the grant of a backup read. */
  paths: Pick<PathGrants<WebContents>, 'allows' | 'grant'>;
  /** Which window owns each file it holds, by the web contents' id. */
  owners: Pick<PathOwners<number>, 'mayWrite'>;
  /** The app's log: a backup not kept. */
  log: Pick<AppLog, 'warn'>;
  /**
   * Opens a new window whose first command opens `file` (a backup's) as an
   * untitled copy (`openCopy`), the window granted that file.
   */
  openCopyWindow(file: string, name: string, time: number | null): void;
}

/** Why a deleted backup or file was not found. */
const GONE = 'It is not there any more: another window may have deleted it.';

const messageOf = (e: unknown): string => (e instanceof Error ? e.message : String(e));

/** Registers the save backups' channels. */
export function installBackupsIpc(r: Registrar, h: BackupsIpc): void {
  /** The path, when the window may save to it; else null. */
  const writable = (sender: WebContents, path: unknown): string | null =>
    typeof path === 'string' &&
    path !== '' &&
    h.paths.allows(sender, path) &&
    h.owners.mayWrite(sender.id, path)
      ? path
      : null;

  /** A backup made, or none needed; else why not, logged. */
  const kept = async (
    sender: WebContents,
    path: unknown,
    keep: (path: string) => Promise<string | null>,
  ): Promise<BackupKept> => {
    const p = writable(sender, path);
    if (p === null) {
      // (the renderer's words: one line, bounded)
      const named =
        typeof path === 'string' ? path.slice(0, 500).replace(/[\r\n]+/g, ' ') : '(not a path)';
      h.log.warn(
        `window ${String(sender.id)}`,
        'Backup Refused',
        `${named}: not a file this window may save`,
      );
      return { ok: false, error: 'not a file this window may save' };
    }
    try {
      return { ok: true, kept: await keep(p) };
    } catch (e) {
      const message = messageOf(e);
      h.log.warn(`window ${String(sender.id)}`, 'Backup Not Kept', `${p}: ${message}`);
      return { ok: false, error: message };
    }
  };

  r.handle('sl:backup-before', null, (e, _win, path) =>
    kept(e.sender, path, (p) => h.backups.keepBefore(p)),
  );

  r.handle('sl:backup-keep', null, (e, _win, path, reason, changes) => {
    if (!isSaveReason(reason)) {
      return { ok: false, error: 'not a reason for a save' };
    }
    // what changed is kept as far as it is well formed: the bytes matter more
    const c = backupChangesOf(changes);
    return kept(e.sender, path, (p) => h.backups.keep(p, reason, c));
  });

  r.handle('sl:backup-list', null, () => h.backups.list());

  r.handle('sl:backup-read', null, async (e, _win, id) => {
    if (typeof id !== 'string') {
      return null;
    }
    const copy = await h.backups.read(id);
    if (copy !== null) {
      // the window's engine opens the backup, as the file it is of
      h.paths.grant(e.sender, copy.file);
      if (copy.path !== null) {
        h.paths.grant(e.sender, copy.path);
      }
    }
    return copy;
  });

  r.handle('sl:backup-record', null, async (_e, _win, id) =>
    typeof id === 'string' ? ((await h.backups.read(id))?.record ?? null) : null,
  );

  r.handle('sl:backup-open-copy', false, async (_e, _win, id) => {
    const copy = typeof id === 'string' ? await h.backups.read(id) : null;
    if (copy === null) {
      return false;
    }
    h.openCopyWindow(copy.file, copy.name, copy.record?.time ?? null);
    return true;
  });

  // a file handed to the window that is a save backup: its untitled copy's name and time
  r.handle('sl:backup-at', null, (e, _win, path) =>
    typeof path === 'string' && h.paths.allows(e.sender, path) ? h.backups.copyOf(path) : null,
  );

  r.handle('sl:backup-delete', null, async (_e, _win, id) => {
    if (typeof id !== 'string' || !(await h.backups.remove(id))) {
      return { ok: false, error: GONE };
    }
    return { ok: true, files: await h.backups.list() };
  });

  r.handle('sl:backup-delete-file', null, async (_e, _win, file) => {
    if (typeof file !== 'string' || !(await h.backups.removeFile(file))) {
      return { ok: false, error: GONE };
    }
    return { ok: true, files: await h.backups.list() };
  });
}
