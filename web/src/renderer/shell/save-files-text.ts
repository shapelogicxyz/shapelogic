// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words of View ▸ Manage Save Files… (save-files.ts;
// FILE-REPAIRS-AND-BACKUPS-PLAN, "Save backups"): why a backup was kept,
// a backup's row (the version, the size, the first line of what changed),
// a file's row, the full list of what changed at a backup's save (the
// repairs of a cleanup save on open, then the changes list's entries as
// the engine gave them), and the name an untitled copy of a backup goes
// by. DOM-free (its own escape, as cache-text.ts), for the unit tests.

import type { ChangeOrigin } from '../../engine/api.generated.ts';
import type {
  BackupEntry,
  BackupFile,
  BackupReason,
  BackupRecord,
} from '../../engine/app-bridge.ts';
import { sizeText } from './cache-text.ts';
import { puzzleStem } from './paths.ts';

/** Text as HTML: dom.ts's `esc`, which needs the DOM's types. */
const esc = (text: string): string =>
  text.replace(/[&<>"']/g, (c) => `&#${String(c.charCodeAt(0))};`);

/** "1,234". */
const n = (x: number): string => x.toLocaleString('en-US');

/** Why a backup was kept, as its row and details say it. */
const REASON: Readonly<Record<BackupReason, string>> = {
  save: 'User saved',
  saveAs: 'Saved As',
  fixOnOpen: 'Clean/Fix file structure on open',
  before: 'Original file before edits',
};

/** What each reason means, for the details. */
const REASON_ABOUT: Readonly<Record<BackupReason, string>> = {
  save: 'What File ▸ Save wrote.',
  saveAs: 'What File ▸ Save As wrote.',
  fixOnOpen:
    'What ShapeLogic wrote as the file opened: only cleanups (missing uids, an older layout).',
  before:
    'The file as it was before ShapeLogic saved over it: a BurrTools file, one changed outside ShapeLogic, or one it had not backed up before.',
};

/** Why a backup was kept ("User saved"); a broken record says so. */
export function reasonText(reason: BackupReason | null): string {
  return reason === null ? 'Record not readable' : REASON[reason];
}

/** What a reason means, a sentence; a broken record says what is known. */
export function reasonAbout(reason: BackupReason | null): string {
  return reason === null
    ? 'Its record could not be read: when, why and what changed are not known. The file itself can still be opened.'
    : REASON_ABOUT[reason];
}

/** The first line of what changed, as a backup's row says it. */
export function firstLine(b: BackupEntry): string {
  if (b.reason === 'before') {
    return 'The file as it was on the disk';
  }
  if (b.first === null) {
    return b.reason === null ? 'What changed is not known' : 'No change listed';
  }
  return b.lines > 1 ? `${b.first}, and ${n(b.lines - 1)} more` : b.first;
}

/** A backup's row below its time and why: "Version 2.4.0 · 12 KB · Notes: changed". */
export function backupMeta(b: BackupEntry): string {
  return [b.version === null ? null : `Version ${b.version}`, sizeText(b.size), firstLine(b)]
    .filter((s): s is string => s !== null)
    .join(' · ');
}

/** A file's row: "3 backups · 41 KB", and "not there any more" when it is gone. */
export function fileMeta(f: BackupFile): string {
  const count = f.backups.length === 1 ? '1 backup' : `${n(f.backups.length)} backups`;
  return `${count} · ${sizeText(f.bytes)}${f.present ? '' : ' · the file is not there any more'}`;
}

/** The name a file goes by in the list. */
export function fileTitle(f: Pick<BackupFile, 'name' | 'path'>): string {
  return f.name !== '' ? f.name : (f.path ?? 'A file not known');
}

/** The total on the list's header: "2 files, 5 backups, 120 KB in all"; '' for none. */
export function totalText(files: readonly BackupFile[]): string {
  if (files.length === 0) {
    return '';
  }
  const backups = files.reduce((k, f) => k + f.backups.length, 0);
  const bytes = files.reduce((k, f) => k + f.bytes, 0);
  return `${files.length === 1 ? '1 file' : `${n(files.length)} files`}, ${backups === 1 ? '1 backup' : `${n(backups)} backups`}, ${sizeText(bytes)} in all`;
}

/** What the list compared with, where that is not the file as opened or saved. */
function originText(origin: ChangeOrigin | null): string | null {
  switch (origin) {
    case 'new':
      return 'A new puzzle: no file held it before.';
    case 'imported':
      return 'Imported from another program’s file.';
    case 'converted':
      return 'Converted to another grid.';
    case 'importedPaused':
      return 'Opened from a paused solve file.';
    case 'rescued':
      return 'Reopened from a rescue copy: compared with the saved file.';
    case 'rescuedUnknown':
      return 'Restored from a backup or reopened from a rescue copy: which parts changed is not known in detail.';
    case 'opened':
    case null:
      return null;
  }
}

/**
 * The full list of what changed at a backup's save (escaped HTML): a note
 * on what it was compared with, the repairs, the entries, "… and N more";
 * a `before` backup and a broken record say why there is none.
 */
export function changesListHtml(reason: BackupReason | null, record: BackupRecord | null): string {
  if (reason === 'before') {
    return '<p class="sf-note">None: this is the file as it was before the save that followed it.</p>';
  }
  if (record === null) {
    return '<p class="sf-note">Not known: the backup’s record could not be read.</p>';
  }
  const parts: string[] = [];
  const note = originText(record.origin);
  if (note !== null) {
    parts.push(`<p class="sf-note">${esc(note)}</p>`);
  }
  const items = [
    ...record.repairs.map((r) => `<li>${esc(r.text)}</li>`),
    ...(record.entries ?? []).map(
      (e) => `<li><span class="sf-subj">${esc(e.subject)}</span>: ${esc(e.text)}</li>`,
    ),
  ];
  if (items.length > 0) {
    parts.push(`<ul>${items.join('')}</ul>`);
  }
  if (record.more > 0) {
    parts.push(`<p class="sf-note">… and ${n(record.more)} more</p>`);
  }
  if (items.length === 0 && record.more === 0) {
    parts.push(
      `<p class="sf-note">${record.entries === null ? 'No list of the changes was kept.' : 'No change was listed: the file was written as it was.'}</p>`,
    );
  }
  return parts.join('');
}

/** Two digits. */
const two = (v: number): string => String(v).padStart(2, '0');

/**
 * The name an untitled copy of a backup goes by (Open as Copy), which Save
 * As proposes: "Bob (backup 2026-12-10 14.05).xmpuzzle", the time in the
 * system's zone; without its time, "Bob (backup).xmpuzzle".
 */
export function copyName(name: string, time: number | null): string {
  const stem = puzzleStem(name === '' ? 'Untitled' : name);
  if (time === null) {
    return `${stem} (backup).xmpuzzle`;
  }
  const d = new Date(time);
  const day = `${String(d.getFullYear())}-${two(d.getMonth() + 1)}-${two(d.getDate())}`;
  return `${stem} (backup ${day} ${two(d.getHours())}.${two(d.getMinutes())}).xmpuzzle`;
}

/** The flash after Restore: the backup is the document now, the file unchanged until a save. */
export function restoredText(name: string, when: string): string {
  return `Restored ${name} from its backup of ${when}: Save writes it over the file, and backs up what the file is now first`;
}
