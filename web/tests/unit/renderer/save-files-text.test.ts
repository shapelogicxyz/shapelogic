// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words of View ▸ Manage Save Files… (shell/save-files-text.ts): why a
// backup was kept, a backup's and a file's rows, the total, the full list
// of what changed at a save (repairs, entries, "… and N more", a `before`
// backup and a broken record), and the name an untitled copy goes by.

import { describe, expect, it } from 'vitest';

import type { ChangeEntry } from '../../../src/engine/api.generated.ts';
import type { BackupEntry, BackupFile, BackupRecord } from '../../../src/engine/app-bridge.ts';
import {
  backupMeta,
  changesListHtml,
  copyName,
  fileMeta,
  fileTitle,
  firstLine,
  reasonText,
  restoredText,
  totalText,
} from '../../../src/renderer/shell/save-files-text.ts';

const entry = (subject: string, text: string): ChangeEntry => ({
  kind: 'notes',
  severity: 'edit',
  subject,
  text,
});

const backup = (over: Partial<BackupEntry> = {}): BackupEntry => ({
  id: '0123456789abcdef/20261210T120000Z-1',
  time: 0,
  reason: 'save',
  version: '2.4.0',
  size: 12_345,
  first: 'Notes: changed',
  lines: 1,
  ...over,
});

const record = (over: Partial<BackupRecord> = {}): BackupRecord => ({
  time: 0,
  reason: 'save',
  version: '2.4.0',
  size: 10,
  sha256: '',
  entries: [entry('Notes', 'changed')],
  more: 0,
  origin: 'opened',
  repairs: [],
  ...over,
});

describe('the save files’ words', () => {
  it('say why a backup was kept, and a broken record', () => {
    expect(reasonText('save')).toBe('User saved');
    expect(reasonText('saveAs')).toBe('Saved As');
    expect(reasonText('fixOnOpen')).toBe('Clean/Fix file structure on open');
    expect(reasonText('before')).toBe('Original file before edits');
    expect(reasonText(null)).toBe('Record not readable');
  });

  it('give a backup’s row: version, size, the first line of what changed and how many more', () => {
    expect(backupMeta(backup())).toBe('Version 2.4.0 · 12 KB · Notes: changed');
    expect(firstLine(backup({ lines: 3 }))).toBe('Notes: changed, and 2 more');
    expect(firstLine(backup({ reason: 'before', first: null, lines: 0 }))).toBe(
      'The file as it was on the disk',
    );
    expect(firstLine(backup({ first: null, lines: 0 }))).toBe('No change listed');
    expect(backupMeta(backup({ reason: null, version: null, first: null, lines: 0 }))).toBe(
      '12 KB · What changed is not known',
    );
  });

  it('give a file’s row and the total, a file gone said so', () => {
    const f: BackupFile = {
      id: '0123456789abcdef',
      path: '/p/Bob.xmpuzzle',
      name: 'Bob.xmpuzzle',
      present: true,
      current: true,
      bytes: 41_000,
      backups: [backup(), backup()],
    };
    expect(fileMeta(f)).toBe('2 backups · 41 KB');
    expect(fileMeta({ ...f, present: false, backups: [backup()] })).toBe(
      '1 backup · 41 KB · the file is not there any more',
    );
    expect(fileTitle(f)).toBe('Bob.xmpuzzle');
    expect(fileTitle({ name: '', path: '/p/x.xmpuzzle' })).toBe('/p/x.xmpuzzle');
    expect(fileTitle({ name: '', path: null })).toBe('A file not known');
    expect(totalText([])).toBe('');
    expect(totalText([f])).toBe('1 file, 2 backups, 41 KB in all');
    expect(totalText([f, { ...f, backups: [backup()], bytes: 1000 }])).toBe(
      '2 files, 3 backups, 42 KB in all',
    );
  });

  it('list what changed: the repairs, the entries escaped, the rest counted', () => {
    const html = changesListHtml(
      'fixOnOpen',
      record({
        reason: 'fixOnOpen',
        repairs: [{ kind: 'shapeUids', cls: 'cleanup', count: 6, text: '6 shapes given a uid' }],
        entries: [entry('Shape <S1>', 'cells & name changed')],
        more: 4,
      }),
    );
    expect(html).toContain('<li>6 shapes given a uid</li>');
    expect(html).toContain('Shape &#60;S1&#62;');
    expect(html).toContain('cells &#38; name changed');
    expect(html).toContain('… and 4 more');
    expect(changesListHtml('before', null)).toContain('as it was before the save');
    expect(changesListHtml(null, null)).toContain('could not be read');
    expect(changesListHtml('save', record({ entries: [] }))).toContain('No change was listed');
    expect(changesListHtml('save', record({ entries: null, origin: null }))).toContain(
      'No list of the changes was kept',
    );
    expect(changesListHtml('save', record({ origin: 'rescuedUnknown' }))).toContain(
      'not known in detail',
    );
  });

  it('name an untitled copy after its file and time, a name a file may have', () => {
    const t = new Date(2026, 11, 10, 14, 5).getTime();
    expect(copyName('Bob.xmpuzzle', t)).toBe('Bob (backup 2026-12-10 14.05).xmpuzzle');
    expect(copyName('Bob.xmpuzzle', null)).toBe('Bob (backup).xmpuzzle');
    expect(copyName('', null)).toBe('Untitled (backup).xmpuzzle');
    expect(copyName('Bob.xmpuzzle', t)).not.toMatch(/[:/\\]/);
    expect(restoredText('Bob.xmpuzzle', '10 Dec 2026, 14:05')).toBe(
      'Restored Bob.xmpuzzle from its backup of 10 Dec 2026, 14:05: Save writes it over the file, and backs up what the file is now first',
    );
  });
});
