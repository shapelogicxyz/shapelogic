// SPDX-License-Identifier: GPL-3.0-or-later
//
// View ▸ Manage Save Files… (FILE-REPAIRS-AND-BACKUPS-PLAN, "Save backups";
// not in the mockup or the original), built as Manage Cache and Autosave
// Files (cache-files.ts): the save backups the main process keeps at each
// write of a puzzle file (main/save-backups.ts), listed by file, the file
// saved last first, each file's backups below it, the newest first (when,
// why, the version, the size, the first line of what changed; the newest
// ends "(Current Version)" when its bytes are the file on the disk now); a
// file's arrow folds its backups away to their count and size, below its
// name (the folds kept while the dialog is open); a file's path is its
// name's tip, and a file that is gone keeps its backups, its name in gray. Below the list the selected
// backup's details: why it was kept, its file's path, the full list of what
// changed (its record, read for the details alone: nothing is granted), and
// its actions. Restore opens it in this window as its file, with unsaved
// changes (Files.restoreBackup: the window's document asked about first);
// Open as Copy has the main process open a new window with it, untitled;
// Delete and Delete All Backups of This File ask first. Refresh lists them
// again; the header says the total. The demo keeps no backups: no menu
// item, and the dialog says so if asked.

import './save-files.css';
import type { BackupEntry, BackupFile, BackupRecord, SlApp } from '../../engine/app-bridge.ts';
import { sizeText, when } from './cache-text.ts';
import { askChoice, closeDialog, openDialog } from './dialog.ts';
import { esc } from './dom.ts';
import { ic } from './icons.ts';
import {
  backupMeta,
  changesListHtml,
  fileMeta,
  fileTitle,
  reasonAbout,
  reasonText,
  totalText,
} from './save-files-text.ts';
import { flash, reportError } from './status.ts';
import { listKeys } from './widgets.ts';

const ID = 'saveFiles';

/** What the dialog needs of the window's files: Restore (files.ts). */
export interface SaveFilesHost {
  restoreBackup(file: string, path: string, when: string): Promise<boolean>;
}

/** A backup's element id (its own has a slash). */
const rowId = (id: string): string => `sf-${id.replace('/', '-')}`;

/** A backup with the file it is of. */
interface Found {
  file: BackupFile;
  backup: BackupEntry;
}

function rowHtml(b: BackupEntry, selected: boolean, current: boolean): string {
  return (
    `<div class="sf-row" role="option" id="${esc(rowId(b.id))}" data-id="${esc(b.id)}" aria-selected="${String(selected)}">` +
    `<span class="sf-t">${esc(when(b.time))} · ${esc(reasonText(b.reason))}${current ? ' (Current Version)' : ''}</span>` +
    `<span class="sf-m">${esc(backupMeta(b))}</span></div>`
  );
}

/** A file's heading (its arrow, its name, the path its tip) and its backups, or their count when folded. */
function fileHtml(f: BackupFile, selected: string | null, folded: boolean): string {
  const tip =
    f.path === null
      ? 'Its path is not known'
      : f.present
        ? f.path
        : `${f.path} (not there any more)`;
  const title = fileTitle(f);
  return (
    `<div class="sf-file${folded ? ' folded' : ''}" role="group" aria-labelledby="sf-f-${esc(f.id)}" data-file="${esc(f.id)}">` +
    `<div class="sf-fhead" data-fold="${esc(f.id)}" title="${esc(tip)}">` +
    `<button class="sf-fold" type="button" aria-expanded="${String(!folded)}" aria-label="${folded ? 'Show' : 'Hide'} the backups of ${esc(title)}">${ic('chevD', 14)}</button>` +
    `<span class="sf-ft${f.present ? '' : ' gone'}" id="sf-f-${esc(f.id)}">${esc(title)}</span>` +
    (folded ? '' : `<span class="sf-fm">${esc(fileMeta(f))}</span>`) +
    `</div>` +
    (folded
      ? `<div class="sf-fsum">${esc(fileMeta(f))}</div>`
      : f.backups.map((b, i) => rowHtml(b, b.id === selected, f.current && i === 0)).join('')) +
    `</div>`
  );
}

function listHtml(
  files: readonly BackupFile[],
  selected: string | null,
  folded: ReadonlySet<string>,
): string {
  if (files.length === 0) {
    return `<div class="sf-empty">No backups yet: one is kept each time a puzzle file is saved.</div>`;
  }
  return files.map((f) => fileHtml(f, selected, folded.has(f.id))).join('');
}

function detailHtml(found: Found | undefined): string {
  if (found === undefined) {
    return `<div class="sf-none">Select a backup above to see its details.</div>`;
  }
  const { file: f, backup: b } = found;
  const restorable = f.path !== null && f.present;
  const restoreTip = restorable
    ? 'Open this backup in this window as the file, with unsaved changes: Save writes it over the file'
    : 'Its file is not there any more: open it as a copy and save it under a name';
  const path =
    f.path === null
      ? '<span class="mute">Not known</span>'
      : `<code class="${f.present ? '' : 'gone'}">${esc(f.path)}</code>${f.present ? '' : ' <span class="mute">(not there any more)</span>'}`;
  return (
    `<div class="sf-head"><h4>${esc(fileTitle(f))}, ${esc(when(b.time))}</h4></div>` +
    `<div class="sf-acts">` +
    `<button class="btn pri sm" data-act="restore" title="${esc(restoreTip)}"${restorable ? '' : ' disabled'}>Restore</button>` +
    `<button class="btn sm" data-act="copy" title="Open this backup in a new window as an untitled puzzle">Open as Copy</button>` +
    `<button class="btn danger sm" data-act="delete" title="Delete this backup from the disk">Delete…</button>` +
    `<button class="btn danger sm" data-act="deleteAll" title="Delete every backup of this file from the disk (the file itself is not touched)">Delete All Backups of This File…</button>` +
    `</div>` +
    `<dl class="sf-dl">` +
    `<dt>Why</dt><dd><b>${esc(reasonText(b.reason))}</b>: ${esc(reasonAbout(b.reason))}</dd>` +
    `<dt>Version</dt><dd>${b.version === null ? '<span class="mute">Not known</span>' : esc(b.version)}</dd>` +
    `<dt>Size</dt><dd>${esc(sizeText(b.size))}</dd>` +
    `<dt>File</dt><dd>${path}</dd>` +
    `<dt>What changed</dt><dd><div class="sf-changes" data-for="${esc(b.id)}">${b.reason === 'before' || b.reason === null ? changesListHtml(b.reason, null) : '<p class="sf-note">Reading…</p>'}</div></dd>` +
    `</dl>`
  );
}

/** The dialog's state and its parts. */
class SaveFilesView {
  private readonly app: SlApp;
  private readonly host: SaveFilesHost;
  private readonly el: HTMLElement;
  private files: BackupFile[] = [];
  private selected: string | null = null;
  /** The files whose backups are folded away, by id (kept while the dialog is open). */
  private readonly folded = new Set<string>();
  /** The records read for the details, by backup id (null: not readable). */
  private readonly records = new Map<string, BackupRecord | null>();
  private busy = false;

  constructor(app: SlApp, host: SaveFilesHost, el: HTMLElement) {
    this.app = app;
    this.host = host;
    this.el = el;
    const list = this.part('.sf-list');
    list.addEventListener('click', (e) => {
      const target = e.target as Element;
      const head = target.closest<HTMLElement>('.sf-fhead');
      if (head?.dataset.fold !== undefined) {
        this.fold(head.dataset.fold);
        return;
      }
      const row = target.closest<HTMLElement>('.sf-row');
      if (row?.dataset.id !== undefined) {
        this.select(row.dataset.id);
      }
    });
    list.addEventListener('keydown', (e) => {
      const all = this.backups();
      const at = all.findIndex((b) => b.id === this.selected);
      const next = listKeys(e.key, at, all.length);
      if (next === null) {
        return;
      }
      e.preventDefault();
      const b = all[next];
      if (b !== undefined) {
        this.select(b.id);
      }
    });
    this.part('.sf-detail').addEventListener('click', (e) => {
      const act = (e.target as Element).closest<HTMLElement>('[data-act]')?.dataset.act;
      if (act === 'restore') {
        void this.restore();
      } else if (act === 'copy') {
        void this.openCopy();
      } else if (act === 'delete') {
        void this.remove();
      } else if (act === 'deleteAll') {
        void this.removeAll();
      }
    });
  }

  private part(sel: string): HTMLElement {
    const p = this.el.querySelector<HTMLElement>(sel);
    if (p === null) {
      throw new Error(`the save files dialog has no ${sel}`);
    }
    return p;
  }

  private error(text: string | null): void {
    const e = this.part('.sf-err');
    e.textContent = text ?? '';
    e.hidden = text === null;
  }

  /** Every backup the list shows (none of a folded file's), in its order. */
  private backups(): BackupEntry[] {
    return this.files.flatMap((f) => (this.folded.has(f.id) ? [] : f.backups));
  }

  /** Folds a file's backups away, or shows them again; the selection stays. */
  private fold(file: string): void {
    if (!this.folded.delete(file)) {
      this.folded.add(file);
    }
    this.drawList();
    this.part(`.sf-fhead[data-fold="${file}"] .sf-fold`).focus();
  }

  private find(id: string | null): Found | undefined {
    for (const file of this.files) {
      const backup = file.backups.find((b) => b.id === id);
      if (backup !== undefined) {
        return { file, backup };
      }
    }
    return undefined;
  }

  /** Lists the backups again, keeping the selection while its backup is there. */
  async refresh(): Promise<void> {
    this.error(null);
    try {
      this.show((await this.app.saveBackups()) ?? []);
    } catch (e) {
      this.error(e instanceof Error ? e.message : String(e));
    }
  }

  /** Shows these files. */
  show(files: BackupFile[]): void {
    this.files = files;
    if (this.find(this.selected) === undefined) {
      this.selected = files[0]?.backups[0]?.id ?? null;
    }
    this.drawList();
    this.part('.sf-total').textContent = totalText(files);
    this.showDetail();
  }

  /** Draws the list, where it was scrolled to. */
  private drawList(): void {
    const list = this.part('.sf-list');
    const top = list.scrollTop;
    list.innerHTML = listHtml(this.files, this.selected, this.folded);
    list.scrollTop = top;
    // (a folded file's backup stays selected, its row not drawn)
    if (this.selected === null || this.el.querySelector(`#${rowId(this.selected)}`) === null) {
      list.removeAttribute('aria-activedescendant');
    } else {
      list.setAttribute('aria-activedescendant', rowId(this.selected));
    }
  }

  private select(id: string): void {
    if (id === this.selected) {
      return;
    }
    this.selected = id;
    this.error(null);
    for (const row of this.el.querySelectorAll<HTMLElement>('.sf-row')) {
      row.setAttribute('aria-selected', String(row.dataset.id === id));
      if (row.dataset.id === id) {
        row.scrollIntoView({ block: 'nearest' });
      }
    }
    this.part('.sf-list').setAttribute('aria-activedescendant', rowId(id));
    this.showDetail();
  }

  /** The selected backup's details, its record read once and drawn when it comes. */
  private showDetail(): void {
    const found = this.find(this.selected);
    this.part('.sf-detail').innerHTML = detailHtml(found);
    if (found === undefined || found.backup.reason === 'before' || found.backup.reason === null) {
      return;
    }
    const { id, reason } = found.backup;
    const draw = (record: BackupRecord | null): void => {
      const box = this.el.querySelector<HTMLElement>('.sf-changes');
      // (another backup may be shown by now)
      if (box?.dataset.for === id) {
        box.innerHTML = changesListHtml(reason, record);
      }
    };
    if (this.records.has(id)) {
      draw(this.records.get(id) ?? null);
      return;
    }
    this.app.saveBackupRecord(id).then(
      (record) => {
        this.records.set(id, record);
        draw(record);
      },
      () => {
        draw(null);
      },
    );
  }

  /** Runs an action with the buttons off; its error said in the dialog. */
  private async act(what: string, fn: () => Promise<void>): Promise<void> {
    if (this.busy) {
      return;
    }
    this.busy = true;
    const buttons = this.el.querySelectorAll<HTMLButtonElement>('button');
    const off = [...buttons].filter((b) => !b.disabled);
    off.forEach((b) => {
      b.disabled = true;
    });
    try {
      await fn();
    } catch (e) {
      reportError(e, what);
    } finally {
      this.busy = false;
      // (the buttons drawn again meanwhile are new ones)
      off.forEach((b) => {
        b.disabled = false;
      });
    }
  }

  private restore(): Promise<void> {
    const found = this.find(this.selected);
    if (found === undefined) {
      return Promise.resolve();
    }
    return this.act('Restore the backup', async () => {
      const copy = await this.app.readSaveBackup(found.backup.id);
      if (copy?.path == null) {
        this.error(
          copy === null
            ? 'The backup is not there any more: another window may have deleted it.'
            : 'The file this is a backup of is not known: open it as a copy instead.',
        );
        await this.refresh();
        return;
      }
      if (await this.host.restoreBackup(copy.file, copy.path, when(found.backup.time))) {
        closeDialog(ID);
      }
    });
  }

  private openCopy(): Promise<void> {
    const found = this.find(this.selected);
    if (found === undefined) {
      return Promise.resolve();
    }
    return this.act('Open the backup as a copy', async () => {
      if (await this.app.openBackupCopy(found.backup.id)) {
        flash(`Opening a copy of the backup of ${fileTitle(found.file)} in a new window…`, 4000);
        return;
      }
      this.error('The backup is not there any more: another window may have deleted it.');
      await this.refresh();
    });
  }

  private async remove(): Promise<void> {
    const found = this.find(this.selected);
    if (found === undefined || this.busy) {
      return;
    }
    const { file: f, backup: b } = found;
    const answer = await askChoice(
      'saveFilesDelete',
      'Delete the backup?',
      `${fileTitle(f)}, ${when(b.time)} (${reasonText(b.reason)})\n\nThis backup (${sizeText(b.size)}) will be deleted from the disk. The file itself is not touched. This cannot be undone.`,
      [
        { key: 'cancel', label: 'Cancel', default: true },
        { key: 'delete', label: 'Delete', kind: 'danger' },
      ],
    );
    if (answer !== 'delete') {
      return;
    }
    await this.act('Delete the backup', async () => {
      const r = await this.app.deleteSaveBackup(b.id);
      if (r.ok) {
        this.records.delete(b.id);
        this.show(r.files);
        flash(
          `Deleted the backup of ${fileTitle(f)} from ${when(b.time)} (${sizeText(b.size)} freed)`,
          5000,
        );
      } else {
        this.error(r.error);
        await this.refresh();
      }
    });
  }

  private async removeAll(): Promise<void> {
    const found = this.find(this.selected);
    if (found === undefined || this.busy) {
      return;
    }
    const f = found.file;
    const k = f.backups.length;
    const answer = await askChoice(
      'saveFilesDeleteAll',
      'Delete all backups of this file?',
      `${fileTitle(f)}${f.path === null ? '' : `\n${f.path}`}\n\n${k === 1 ? 'Its backup' : `All ${k.toLocaleString()} of its backups`} (${sizeText(f.bytes)}) will be deleted from the disk. The file itself is not touched. This cannot be undone.`,
      [
        { key: 'cancel', label: 'Cancel', default: true },
        { key: 'delete', label: 'Delete All', kind: 'danger' },
      ],
    );
    if (answer !== 'delete') {
      return;
    }
    await this.act('Delete the backups', async () => {
      const r = await this.app.deleteFileBackups(f.id);
      if (r.ok) {
        for (const b of f.backups) {
          this.records.delete(b.id);
        }
        this.show(r.files);
        flash(`Deleted the backups of ${fileTitle(f)} (${sizeText(f.bytes)} freed)`, 5000);
      } else {
        this.error(r.error);
        await this.refresh();
      }
    });
  }
}

/** View ▸ Manage Save Files…: the backups by file, a backup's details, Restore, Open as Copy and Delete. */
export async function openSaveFiles(app: SlApp, host: SaveFilesHost): Promise<void> {
  let files: BackupFile[] | null;
  try {
    files = await app.saveBackups();
  } catch (e) {
    reportError(e, 'Manage save files');
    return;
  }
  if (files === null) {
    flash('No save backups are kept here: there are no files to back up.', 5000);
    return;
  }
  let view: SaveFilesView | null = null;
  const shown = openDialog({
    id: ID,
    title: 'Save files',
    wide: true,
    body:
      `<p>A backup of a puzzle file is kept each time ShapeLogic writes it, and of the file as it was before ShapeLogic first saved over it. Backups are deleted 90 days after they were made. Select one to see what changed, to go back to it, or to open it as a copy.</p>` +
      `<div class="sf-total mute"></div>` +
      `<div class="sf-list" role="listbox" tabindex="0" aria-label="Save backups" data-focus></div>` +
      `<p class="sf-err" role="alert" hidden></p>` +
      `<div class="sf-detail" aria-live="polite"></div>`,
    buttons: [
      { key: 'refresh', label: 'Refresh', tip: 'List the backups again' },
      { key: 'close', label: 'Close', kind: 'pri', default: true },
    ],
    onAnswer: (key) => {
      if (key === 'refresh') {
        void view?.refresh();
        return false;
      }
      return true;
    },
  });
  const el = document.getElementById(ID);
  if (el !== null) {
    view = new SaveFilesView(app, host, el);
    // the list as it was asked for; Refresh asks again
    view.show(files);
  }
  await shown;
}
