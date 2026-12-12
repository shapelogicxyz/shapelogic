// SPDX-License-Identifier: GPL-3.0-or-later
//
// View ▸ Manage Cache and Autosave Files… (not in the mockup or the
// original): what solves, pauses, the crash recovery journal and crashes
// left in the cache folder and the app's data folder, one item for each
// thing a person would name (main/cache-files.ts names them and lists their
// files), and the searches running solves write now, in any window
// (main/cache-runs.ts; docs/PLAN_REVIEW/SLIDE-PAUSE-KEEP-WORK-PLAN.md, F.2).
// The list is on top, the running searches first, then the newest first;
// below it the selected item's details: what it is, the disk space it
// takes, the puzzle file and problem it belongs to, when it was made and
// last written, every file by its full path, and Delete beside its title,
// which asks first. Every item says its state in words (cache-text.ts): a
// running search's Solving now badge, in the accent color with an activity
// mark, its size growing and its last write "now" or "5 s ago", stands
// apart from the paused and unsaved ones. While the window is open the
// list is updated every few seconds, and at once when the runs the windows
// told change (a solve began or ended, its search named its folders: the
// main process's word, cache-events.ts), only what running solves write
// walked again; the rows are changed in place (keyed by their item's id,
// so a click is never lost to an update), and the selection, the list's
// scroll, the focus and the details shown kept: only the parts of the
// details that changed are drawn again. A run that ends is said in the
// window's status line. The saved search a running switch was made from
// (Kept) is its own row, held by that run: its Delete… is off while the
// run goes on, and the run's Abort and Delete keeps it, the solve paused
// on it, as the Solver's Abort does.
//
// A paused search's Open, left of Delete, opens its puzzle file in this
// window at the Solver tab, its problem shown (Files.openSearch); a file no
// longer there says where it was and offers Update File Location (the file
// chosen where it is now, opened so: the window links the search to it
// again) or Delete Search. A running search's buttons are Show Solve (the
// window running it brought forward at its Solver) and Abort and Delete…,
// which asks first and then has the main process abort that solve in its
// window and delete the files once it has ended. Refresh lists it again.
// A paused search whose pause kept the move it cut short says that work's
// size on a line under its own, with Drop Half-Built Move (asked first),
// which has an engine drop it: the search is kept, and Continue makes the
// move again (docs/PLAN_REVIEW/SLIDE-PAUSE-KEEP-WORK-PLAN.md, D.8).
// The renderer deletes an item by its id; the main process finds its files.

import './cache-files.css';
import type { SlApp, CacheItem } from '../../engine/app-bridge.ts';
import { CACHE_RUNS_CHANGED, cacheDeleted } from './cache-events.ts';
import {
  deleteQuestion,
  detailHtml,
  detailParts,
  detailTitle,
  dropHalfQuestion,
  endedNote,
  followSelection,
  heldOf,
  listHtml,
  rowHtml,
  rowParts,
  runKey,
  sizeText,
  totalHtml,
} from './cache-text.ts';
import type { Growth, RowParts, Shown } from './cache-text.ts';
import { askChoice, closeDialog, openDialog } from './dialog.ts';
import { flash, reportError } from './status.ts';
import { listKeys } from './widgets.ts';

const ID = 'cacheFiles';

/** How often the list is updated while the window is open (ms). */
export const UPDATE_MS = 5000;

/**
 * A row changed in place to these parts: its class and attributes, its
 * title and second line as text, its badge only when its state changed.
 */
function patchRow(el: HTMLElement, p: RowParts): void {
  const restate = el.getAttribute('data-state') !== p.attrs['data-state'];
  if (el.className !== p.cls) {
    el.className = p.cls;
  }
  for (const [k, v] of Object.entries(p.attrs)) {
    if (el.getAttribute(k) !== v) {
      el.setAttribute(k, v);
    }
  }
  const title = el.querySelector('.cf-t');
  if (title !== null && title.textContent !== p.title) {
    title.textContent = p.title;
  }
  const badge = el.querySelector('.cf-b');
  if (badge !== null && restate) {
    badge.innerHTML = p.badge;
  }
  const meta = el.querySelector('.cf-mt');
  if (meta !== null && meta.textContent !== p.meta) {
    meta.textContent = p.meta;
  }
}

/** What the dialog needs of the window: Open (files.ts) and Show Solve (the Solver). */
export interface CacheFilesHost {
  openSearch(path: string, folders: readonly string[]): Promise<boolean>;
  /** Show Solve of a solve in this window: the Solver tab at its problem. */
  showSolve(problem: string): void;
}

/** The dialog's state and its parts. */
class CacheFilesView {
  private readonly app: SlApp;
  private readonly host: CacheFilesHost;
  private readonly el: HTMLElement;
  private items: CacheItem[] = [];
  private selected: string | null = null;
  private busy = false;
  private updating = false;
  /** An update was asked for while one ran: another follows it. */
  private again = false;
  private timer: number | null = null;
  private readonly changed = (): void => {
    void this.update();
  };
  /** Each run's bytes at the last listing, and how they changed then, by its key (runKey). */
  private bytes = new Map<string, number>();
  private growth = new Map<string, Growth>();
  /** The runs this window aborted with Abort and Delete: their end is said by the deletion. */
  private readonly aborted = new Set<string>();
  /** The details' parts shown, by key, in order. */
  private parts: { key: string; html: string }[] = [];

  constructor(app: SlApp, host: CacheFilesHost, el: HTMLElement) {
    this.app = app;
    this.host = host;
    this.el = el;
    const list = this.part('.cf-list');
    list.addEventListener('click', (e) => {
      const row = (e.target as Element).closest<HTMLElement>('.cf-row');
      if (row?.dataset.id !== undefined) {
        this.select(row.dataset.id);
      }
    });
    list.addEventListener('keydown', (e) => {
      const at = this.items.findIndex((i) => i.id === this.selected);
      const next = listKeys(e.key, at, this.items.length);
      if (next === null) {
        return;
      }
      e.preventDefault();
      const item = this.items[next];
      if (item !== undefined) {
        this.select(item.id);
      }
    });
    this.part('.cf-detail').addEventListener('click', (e) => {
      const act = (e.target as Element).closest<HTMLElement>('[data-act]')?.dataset.act;
      if (act === 'delete') {
        void this.remove();
      } else if (act === 'open') {
        void this.open();
      } else if (act === 'show') {
        this.showSolve();
      } else if (act === 'dropHalf') {
        void this.dropHalf();
      }
    });
  }

  private part(sel: string): HTMLElement {
    const p = this.el.querySelector<HTMLElement>(sel);
    if (p === null) {
      throw new Error(`the cache dialog has no ${sel}`);
    }
    return p;
  }

  private error(text: string | null): void {
    const e = this.part('.cf-err');
    e.textContent = text ?? '';
    e.hidden = text === null;
  }

  /** The window's status line: a run that ended, an abort under way. */
  private note(text: string): void {
    this.part('.cf-note').textContent = text;
  }

  /** No delete or Open under way (a method: read anew after an await). */
  private idle(): boolean {
    return !this.busy;
  }

  private shown(): Shown {
    return { now: Date.now(), growth: this.growth };
  }

  /** The updates every few seconds and when the runs change, from now until the dialog closes (`stop`). */
  start(): void {
    if (this.timer !== null) {
      return;
    }
    this.timer = window.setInterval(() => {
      void this.update();
    }, UPDATE_MS);
    window.addEventListener(CACHE_RUNS_CHANGED, this.changed);
  }

  stop(): void {
    if (this.timer !== null) {
      window.clearInterval(this.timer);
      this.timer = null;
      window.removeEventListener(CACHE_RUNS_CHANGED, this.changed);
    }
  }

  /** Lists the items again, every folder walked again (Refresh), keeping the selection while its item is there. */
  async refresh(): Promise<void> {
    this.error(null);
    try {
      this.show((await this.app.cacheItems()) ?? []);
    } catch (e) {
      this.error(e instanceof Error ? e.message : String(e));
    }
  }

  /**
   * The update: listed again, only what running solves write walked again;
   * none while a delete is under way, and one more after it when asked for
   * while one runs (the runs changed meanwhile).
   */
  async update(): Promise<void> {
    if (this.busy) {
      return;
    }
    if (this.updating) {
      this.again = true;
      return;
    }
    this.updating = true;
    try {
      const items = await this.app.cacheItemsUpdate();
      // a delete begun meanwhile shows its own list; a closed dialog none
      if (items !== null && this.idle() && this.timer !== null) {
        this.show(items);
      }
    } catch {
      // the next update tries again; Refresh says why
    } finally {
      this.updating = false;
    }
    if (this.again) {
      this.again = false;
      void this.update();
    }
  }

  /** How each run's size changed since the listing before. */
  private measure(items: readonly CacheItem[]): void {
    const now = new Map<string, number>();
    for (const i of items) {
      const k = runKey(i);
      if (k !== null && i.run?.starting !== true) {
        now.set(k, (now.get(k) ?? 0) + i.bytes);
      }
    }
    const growth = new Map<string, Growth>();
    for (const [k, b] of now) {
      const before = this.bytes.get(k);
      growth.set(
        k,
        before === undefined || before === b ? null : b > before ? 'growing' : 'shrinking',
      );
    }
    this.bytes = now;
    this.growth = growth;
  }

  /** The runs shown before that are no longer: said in the status line (not those this window aborted). */
  private noteEnded(before: readonly CacheItem[], items: readonly CacheItem[]): void {
    const going = new Map<string, CacheItem>();
    for (const was of before) {
      const k = runKey(was);
      if (k !== null && !going.has(k) && !items.some((i) => runKey(i) === k)) {
        going.set(k, was);
      }
    }
    const said: string[] = [];
    for (const [k, was] of going) {
      if (this.aborted.delete(k)) {
        continue;
      }
      const now = items.find((i) => i.folders.some((f) => was.folders.includes(f)));
      said.push(endedNote(was, now));
    }
    if (said.length > 0) {
      this.note(said.join(' '));
    }
  }

  /**
   * Shows these items: the selection kept on its item (followed to the
   * item holding its folders, a running search's grouped anew as it
   * saves), the list's scroll where it was, and only the parts of the
   * details that changed drawn again.
   */
  show(items: CacheItem[]): void {
    const before = this.items;
    const prev = before.find((i) => i.id === this.selected);
    this.measure(items);
    this.noteEnded(before, items);
    this.items = items;
    this.selected = followSelection(prev, items);
    const shown = this.shown();
    const list = this.part('.cf-list');
    const top = list.scrollTop;
    this.drawList(list, items, shown);
    list.scrollTop = top;
    if (this.selected === null) {
      list.removeAttribute('aria-activedescendant');
    } else {
      list.setAttribute('aria-activedescendant', `cf-${this.selected}`);
    }
    this.part('.cf-total').innerHTML = totalHtml(items);
    this.detail(false);
  }

  /**
   * The list's rows as these items: each item's row changed in place (by
   * its id), new ones made, gone ones removed, the order the items'; the
   * empty list's words when there are none.
   */
  private drawList(list: HTMLElement, items: readonly CacheItem[], shown: Shown): void {
    if (items.length === 0) {
      list.innerHTML = listHtml(items, this.selected, shown);
      return;
    }
    list.querySelector('.cf-empty')?.remove();
    const rows = new Map<string, HTMLElement>();
    for (const el of list.querySelectorAll<HTMLElement>('.cf-row')) {
      if (el.dataset.id !== undefined) {
        rows.set(el.dataset.id, el);
      }
    }
    let next: Element | null = list.firstElementChild;
    for (const item of items) {
      const selected = item.id === this.selected;
      let el = rows.get(item.id);
      if (el === undefined) {
        const tpl = document.createElement('template');
        tpl.innerHTML = rowHtml(item, selected, shown);
        const made = tpl.content.firstElementChild;
        if (!(made instanceof HTMLElement)) {
          continue;
        }
        el = made;
      } else {
        rows.delete(item.id);
        patchRow(el, rowParts(item, selected, shown));
      }
      if (el === next) {
        next = el.nextElementSibling;
      } else {
        list.insertBefore(el, next);
      }
    }
    for (const el of rows.values()) {
      el.remove();
    }
  }

  /**
   * The selected item's details: drawn whole (`whole`, or when its parts
   * are not those shown), else only the parts that changed, the focus on
   * a button and the file list's scroll kept.
   */
  private detail(whole: boolean): void {
    const el = this.part('.cf-detail');
    const shown = this.shown();
    const item = this.items.find((i) => i.id === this.selected);
    const parts = detailParts(item, shown);
    const keys = (ps: readonly { key: string }[]): string => ps.map((p) => p.key).join(' ');
    if (whole || keys(parts) !== keys(this.parts)) {
      el.innerHTML = detailHtml(item, shown);
      this.parts = parts;
      return;
    }
    parts.forEach((p, i) => {
      if (this.parts[i]?.html === p.html) {
        return;
      }
      const node = el.querySelector<HTMLElement>(`[data-part="${p.key}"]`);
      if (node === null) {
        return;
      }
      const active = document.activeElement;
      const act =
        active instanceof HTMLElement && node.contains(active) ? active.dataset.act : undefined;
      const top = node.querySelector('.cf-files')?.scrollTop;
      const tpl = document.createElement('template');
      tpl.innerHTML = p.html;
      const fresh = tpl.content.firstElementChild;
      if (fresh === null) {
        return;
      }
      node.replaceWith(fresh);
      const files = fresh.querySelector('.cf-files');
      if (files !== null && top !== undefined) {
        files.scrollTop = top;
      }
      if (act !== undefined) {
        fresh.querySelector<HTMLElement>(`[data-act="${act}"]`)?.focus();
      }
    });
    this.parts = parts;
  }

  private select(id: string): void {
    if (id === this.selected) {
      return;
    }
    this.selected = id;
    this.error(null);
    for (const row of this.el.querySelectorAll<HTMLElement>('.cf-row')) {
      row.setAttribute('aria-selected', String(row.dataset.id === id));
      if (row.dataset.id === id) {
        row.scrollIntoView({ block: 'nearest' });
      }
    }
    this.part('.cf-list').setAttribute('aria-activedescendant', `cf-${id}`);
    this.detail(true);
  }

  /** Show Solve: the solve's window brought forward at its Solver (this one: the dialog closes first); of a held search, the solve that holds it. */
  private showSolve(): void {
    const item = this.items.find((i) => i.id === this.selected);
    const run = item?.run ?? item?.heldBy ?? null;
    if (run === null) {
      return;
    }
    if (run.here) {
      closeDialog(ID);
      this.host.showSolve(run.problem);
    } else {
      this.app.showCacheSolve(run.window, run.problem);
    }
  }

  /**
   * Open: the item's puzzle file as it is now (listed again first); one no
   * longer there asks Cancel, Update File Location (the file chosen where
   * it is now) or Delete Search. The dialog closes once the file is open.
   */
  private async open(): Promise<void> {
    if (this.busy) {
      return;
    }
    this.busy = true;
    try {
      await this.refresh();
      const item = this.items.find((i) => i.id === this.selected);
      if (item?.puzzle == null || item.run !== null) {
        return;
      }
      let path: string | null = item.puzzle;
      if (!item.puzzleThere) {
        const answer = await askChoice(
          'cacheFilesMissing',
          'Puzzle file not found',
          `The puzzle file of “${item.title}” is no longer found. It was here:\n${item.puzzle}\n\nIt may have been moved, renamed or deleted. Update File Location opens it from where it is now. Delete Search deletes the search’s files (${sizeText(item.bytes)}) from the disk, which cannot be undone.`,
          [
            { key: 'cancel', label: 'Cancel', default: true },
            {
              key: 'locate',
              label: 'Update File Location…',
              tip: 'Choose the puzzle file where it is now, and open it',
            },
            {
              key: 'delete',
              label: 'Delete Search',
              kind: 'danger',
              tip: 'Delete the search’s files from the disk',
            },
          ],
        );
        if (answer === 'delete') {
          this.busy = false;
          await this.deleteItem(item);
          return;
        }
        path = answer === 'locate' ? await this.app.chooseOpen('puzzle') : null;
      }
      if (path !== null && (await this.host.openSearch(path, item.folders))) {
        closeDialog(ID);
      }
    } catch (e) {
      reportError(e, 'Open the puzzle file');
    } finally {
      this.busy = false;
    }
  }

  /** Delete…: asked first; a running search's Abort and Delete aborts its solve first. */
  private async remove(): Promise<void> {
    const item = this.items.find((i) => i.id === this.selected);
    if (item === undefined || this.busy) {
      return;
    }
    const q = deleteQuestion(item, this.items);
    const answer = await askChoice(q.id, q.title, q.text, [
      { key: 'cancel', label: 'Cancel', default: true },
      { key: 'delete', label: q.confirm, kind: 'danger' },
    ]);
    if (answer === 'delete') {
      await this.deleteItem(item);
    }
  }

  /**
   * Drop Half-Built Move, asked first: the paused search's half-built move
   * dropped by an engine (the main process finds its folders by the item's
   * id), the search kept; refused while a solve of it runs ("pause first").
   */
  private async dropHalf(): Promise<void> {
    const item = this.items.find((i) => i.id === this.selected);
    if (item === undefined || this.busy || (item.halfBuilt ?? []).length === 0) {
      return;
    }
    const q = dropHalfQuestion(item);
    const answer = await askChoice('cacheDropHalf', q.title, q.text, [
      { key: 'cancel', label: 'Cancel', default: true },
      { key: 'drop', label: 'Drop Half-Built Move', kind: 'danger' },
    ]);
    if (answer !== 'drop' || !this.idle()) {
      return;
    }
    this.busy = true;
    this.error(null);
    this.el.querySelectorAll<HTMLButtonElement>('button').forEach((b) => {
      b.disabled = true;
    });
    try {
      const r = await this.app.dropHalfBuiltCacheItem(item.id);
      // the Solver reads again what the cache holds of its paused solve
      cacheDeleted();
      if (r.ok) {
        this.show(r.items);
        const bytes = (item.halfBuilt ?? []).reduce((a, h) => a + h.bytes, 0);
        flash(`Half-built move dropped: ${item.title} (${sizeText(bytes)} freed)`, 5000);
      } else {
        this.error(r.error);
      }
    } catch (e) {
      reportError(e, 'Drop the half-built move');
    } finally {
      this.busy = false;
      this.el.querySelectorAll<HTMLButtonElement>('button').forEach((b) => {
        b.disabled = false;
      });
      this.detail(true);
    }
  }

  /**
   * Deletes an item's files (the main process finds them by its id), the
   * buttons off meanwhile; a running search's solve is aborted in its
   * window first, its end waited for.
   */
  private async deleteItem(item: CacheItem): Promise<void> {
    if (this.busy) {
      return;
    }
    this.busy = true;
    this.error(null);
    const buttons = this.el.querySelectorAll<HTMLButtonElement>('button');
    buttons.forEach((b) => {
      b.disabled = true;
    });
    const run = item.run;
    const key = runKey(item);
    const kept = heldOf(item, this.items);
    try {
      if (run !== null) {
        this.note(`Aborting the solve of ${run.puzzle}, ${run.problemName}…`);
      }
      const r =
        run === null
          ? await this.app.deleteCacheItem(item.id)
          : await this.app.abortAndDeleteCacheItem(item.id);
      cacheDeleted();
      if (r.ok) {
        if (key !== null) {
          this.aborted.add(key);
        }
        this.show(r.items);
        const freed = run?.starting === true ? '' : ` (${sizeText(item.bytes)} freed)`;
        if (run === null) {
          flash(`Deleted: ${item.title}${freed}`, 5000);
        } else if (kept.length > 0) {
          this.note(
            `The solve of ${run.puzzle}, ${run.problemName} was aborted and the search its switch made deleted${freed}. The search it was carried on from is kept, and the solve is paused on it: Continue carries it on.`,
          );
          flash(`Aborted and deleted: ${detailTitle(item)}${freed}`, 5000);
        } else {
          this.note(
            `The solve of ${run.puzzle}, ${run.problemName} was aborted and its search deleted${freed}.`,
          );
          flash(`Aborted and deleted: ${detailTitle(item)}${freed}`, 5000);
        }
      } else {
        this.note('');
        this.error(r.error);
      }
    } catch (e) {
      reportError(e, 'Manage cache files');
    } finally {
      this.busy = false;
      this.el.querySelectorAll<HTMLButtonElement>('button').forEach((b) => {
        b.disabled = false;
      });
      // the details' own buttons as the item has them (Open off without a puzzle file)
      this.detail(true);
    }
    // what is there now: a refusal's item shown as the run using it, a run that did not end
    void this.update();
  }
}

/** View ▸ Manage Cache and Autosave Files…: the items, their details, Open and Delete. */
export async function openCacheFiles(app: SlApp, host: CacheFilesHost): Promise<void> {
  let items: CacheItem[] | null;
  try {
    items = await app.cacheItems();
  } catch (e) {
    reportError(e, 'Manage cache files');
    return;
  }
  if (items === null) {
    flash('There is no cache folder here: the searches keep everything in memory.', 5000);
    return;
  }
  let view: CacheFilesView | null = null;
  const shown = openDialog({
    id: ID,
    title: 'Cache and autosave files',
    wide: true,
    body:
      `<p>What paused sliding and stacking solves, the crash recovery journal and crashes left on the disk, and the searches running solves write now. Select one to see its files, or to delete it and free the space.</p>` +
      `<div class="cf-list" role="listbox" tabindex="0" aria-label="Cache and autosave files" data-focus></div>` +
      `<div class="cf-total mute"></div>` +
      `<p class="cf-note" role="status" aria-live="polite"></p>` +
      `<p class="cf-err" role="alert" hidden></p>` +
      `<div class="cf-detail" aria-live="polite"></div>`,
    buttons: [
      { key: 'refresh', label: 'Refresh', tip: 'List the files again' },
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
    view = new CacheFilesView(app, host, el);
    // the list as it was asked for; updated while the window is open, Refresh asks again
    view.show(items);
    view.start();
  }
  try {
    await shown;
  } finally {
    view?.stop();
  }
}
