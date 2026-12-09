// SPDX-License-Identifier: GPL-3.0-or-later
//
// File ▸ Merge 2 Puzzle Files… (stage 7 of
// docs/PLAN_FINISHED/MERGE-PUZZLE-FILES-PLAN.md, "The app"): another puzzle
// file chosen and read into the engine's side document (merge.open), the
// list of what differs (merge.plan) shown as a tree with a checkbox per
// section and item and a menu of choices per item, the filters, Select all
// and Select none (merge-tree.ts holds that state), a detail pane for the
// row chosen (the engine's words; a shape of both files drawn side by
// side, A's by shape.mesh and the other's by merge.shapeMesh, in the STL
// dialog's small view), the summary line of merge.preview asked again
// after each change of a choice, and Merge: merge.apply with the choices
// the preview resolved, one undo step, then merge.close. Below the list, a
// checkbox for each file that holds data this version cannot read ("Keep
// unrecognized data from <name>": this puzzle's checked, the other file's
// not), each with More info: a dialog over this one with that data as
// text, in the tags it sits in (the engine's; never HTML). The Play tab's
// games are the engine's (decision 0057): they are flushed before the list
// is made and before the merge. Two puzzles that cannot be merged (other
// grids, other trays) are told so in a box; a list the puzzle changed
// under (merge.apply refuses it) is made again and shown, saying so. The
// other file is read from its disk as last saved, never written.

import './merge.css';
import type {
  MergeChoice,
  MergeItem,
  MergeOutcome,
  MergePlan,
  MergePreview,
} from '../../engine/api.generated.ts';
import type { SlApp } from '../../engine/app-bridge.ts';
import { isEngineError, isSuperseded } from '../../engine/errors.ts';
import { meshArrays } from '../../engine/frames.ts';
import { StlPreview } from '../export/stl-preview.ts';
import type { Store } from '../state/store.ts';
import { askChoice, closeDialog, openDialog, tell } from './dialog.ts';
import { css, esc } from './dom.ts';
import { actionOf } from './keys.ts';
import {
  choiceLabel,
  filterLabel,
  KEEP_DEFAULTS,
  keepBoxes,
  MERGE_FILTERS,
  mergeParams,
  MergeTree,
  mergedText,
  SECTION_TITLES,
  statusText,
  unrecognizedWords,
} from './merge-tree.ts';
import type { KeepBox, KeepUnrecognized, MergeFilter, MergeRow } from './merge-tree.ts';
import { pieceColor, viewColor } from './piece-colors.ts';
import type { Rgb3 } from './piece-colors.ts';
import { flash, reportError } from './status.ts';

/** The dialog's element id. */
const ID = 'mergeFiles';

/** More info's element id: a file's unrecognized data, over the merge dialog. */
const INFO_ID = 'mergeUnrecognized';

/** How long the Play tab's games may take to reach the engine before the list is made or the merge done. */
const FLUSH_MS = 2000;

/** What the merge needs besides the store and the bridge. */
export interface MergeHost {
  /** The open puzzle's name as the top bar shows it. */
  readonly name: string;
  /**
   * The merge was made (`outcome.changed`), its revision reached. The Play
   * tab reads the engine's games again here when the merge set some
   * (`outcome.games`).
   */
  merged(outcome: MergeOutcome): void;
}

/** A problem's state in the detail pane's words. */
const STATE_WORDS = {
  unsolved: 'not solved',
  solving: 'paused',
  solved: 'solved',
  unknown: 'edited since it was solved',
} as const;

/** File ▸ Merge 2 Puzzle Files…: the flow, from the file chosen to the merge made or given up. */
export class Merger {
  private readonly store: Store;
  private readonly app: SlApp;
  private readonly host: MergeHost;
  private busy = false;

  constructor(store: Store, app: SlApp, host: MergeHost) {
    this.store = store;
    this.app = app;
    this.host = host;
  }

  /** The menu's command. */
  async run(): Promise<void> {
    if (this.busy) {
      return;
    }
    if (!this.store.running || this.store.snapshot === null) {
      flash('The engine is not running');
      return;
    }
    if (this.store.solving) {
      flash('Pause the solve first', 4000);
      return;
    }
    this.busy = true;
    try {
      await this.choose();
    } finally {
      this.busy = false;
    }
  }

  private async choose(): Promise<void> {
    const path = await this.app.chooseOpen('puzzle');
    if (path === null) {
      return;
    }
    const gen = this.store.generation;
    const engine = this.store.engine;
    try {
      await engine.call('merge.open', { path });
    } catch (e) {
      if (isEngineError(e) && e.errc !== 'superseded' && e.errc !== 'disconnected') {
        await askChoice(
          'mergeFailed',
          'Merge 2 Puzzle Files',
          `Could not read the file.\n${e.detail}`,
          [{ key: 'ok', label: 'OK', kind: 'pri', default: true }],
        );
      } else {
        reportError(e, 'Merge');
      }
      return;
    }
    try {
      // a list refused at Merge (the puzzle changed since it was made) is
      // made again, and the dialog says why; at most as often as the user
      // presses Merge
      let refused: string | null = null;
      for (;;) {
        await this.store.flushPlay(FLUSH_MS);
        const plan = await engine.call('merge.plan', {});
        if (this.store.generation !== gen) {
          return;
        }
        if (plan.refusal !== undefined) {
          await askChoice('mergeRefused', 'Merge 2 Puzzle Files', plan.refusal, [
            { key: 'ok', label: 'OK', kind: 'pri', default: true },
          ]);
          return;
        }
        refused = await new MergeDialog(this.store, this.host, plan, gen, refused).show();
        if (refused === null) {
          return;
        }
      }
    } catch (e) {
      reportError(e, 'Merge');
    } finally {
      // the side document goes with the dialog, whatever became of it
      engine.call('merge.close', {}).catch(() => undefined);
    }
  }
}

/** The dialog over one list: the tree, the detail, the summary, Merge. */
class MergeDialog {
  private readonly store: Store;
  private readonly host: MergeHost;
  private readonly plan: MergePlan;
  private readonly tree: MergeTree;
  private readonly gen: number;
  private el: HTMLElement | null = null;
  /** The row the keyboard and the detail are on. */
  private cursor: string | null = null;
  private preview: MergePreview | null = null;
  /** Counts the previews asked: only the newest one's answer is shown. */
  private asked = 0;
  private merging = false;
  /** Why the list before this one was refused at Merge, said above the list; null for the first. */
  private readonly refusedBefore: string | null;
  /** Why merge.apply refused this list (the puzzle changed since it was made): the list is made again. */
  private refused: string | null = null;
  private pictures: { a: StlPreview; b: StlPreview } | null = null;
  /** Counts the detail's pictures asked: an older answer is not drawn. */
  private drawn = 0;
  /** The checkboxes below the list, and whose unrecognized data the merge keeps. */
  private readonly boxes: KeepBox[];
  private readonly keep: KeepUnrecognized = { ...KEEP_DEFAULTS };

  constructor(
    store: Store,
    host: MergeHost,
    plan: MergePlan,
    gen: number,
    refusedBefore: string | null = null,
  ) {
    this.store = store;
    this.host = host;
    this.plan = plan;
    this.tree = new MergeTree(plan);
    this.boxes = keepBoxes(plan, host.name);
    this.gen = gen;
    this.refusedBefore = refusedBefore;
  }

  /** Shows the dialog until it closes; resolves with why merge.apply refused the list when it must be made again, else null. */
  async show(): Promise<string | null> {
    const other = this.plan.otherName;
    const shown = openDialog({
      id: ID,
      title: `Merge “${other}” into “${this.host.name}”`,
      wide: true,
      body:
        (this.refusedBefore === null
          ? ''
          : `<p class="mg-again" data-f="again">${esc(`The merge was not made: ${this.refusedBefore}. This is the list made again from the puzzle as it is now: check the choices and merge again.`)}</p>`) +
        `<div class="mg-bar"><span class="mute">Show:</span><div class="seg mg-filters" role="group" aria-label="Show">${MERGE_FILTERS.map(
          (f) =>
            `<button data-filter="${f}" title="${esc(filterTip(f, other))}">${esc(filterLabel(f, other))}</button>`,
        ).join('')}</div><span class="mg-sp"></span>` +
        `<button class="btn" data-sel="all" title="Take every item shown that has a choice from ${esc(other)}: under All, only what replaces nothing here (what only ${esc(other)} has, solutions united, notes joined); under another filter, ${esc(other)}’s part in place of this puzzle’s too">Select all</button>` +
        `<button class="btn" data-sel="none" title="Keep this puzzle’s part of every item shown, and leave out what only ${esc(other)} has">Select none</button></div>` +
        `<div class="mg-tree" role="tree" tabindex="0" aria-label="What differs" data-focus></div>` +
        `<div class="mg-detail" aria-live="polite"></div>` +
        this.keepHtml() +
        `<p class="mg-sum" data-f="summary">…</p><ul class="mg-more" data-f="more"></ul>`,
      buttons: [
        { key: 'cancel', label: 'Cancel', tip: 'Close this dialog: nothing is merged' },
        { key: 'go', label: 'Merge', kind: 'pri', default: true, tip: 'Merge as chosen' },
      ],
      onAnswer: (key) => {
        if (key === 'go') {
          void this.merge();
          return false;
        }
        // nothing to cancel once the merge is under way: its answer closes the dialog
        return !this.merging;
      },
    });
    const el = document.getElementById(ID);
    if (el === null) {
      return null;
    }
    this.el = el;
    el.querySelector('h3')?.setAttribute(
      'title',
      `${other} as last saved on its disk: what a window holds unsaved of it is not in the list`,
    );
    this.wire(el);
    this.cursor = this.tree.rows()[0]?.id ?? null;
    this.render();
    void this.askPreview();
    await shown;
    this.el = null;
    this.pictures?.a.dispose();
    this.pictures?.b.dispose();
    this.pictures = null;
    return this.refused;
  }

  /** The checkboxes of the unrecognized data, one a file that holds some; none: nothing. */
  private keepHtml(): string {
    if (this.boxes.length === 0) {
      return '';
    }
    const rows = this.boxes.map(
      (b) =>
        `<div class="mg-keeprow"><label title="${esc(`Kept, it is saved back unchanged; left out, it is not in the merged puzzle (${String(b.pieces)} ${b.pieces === 1 ? 'piece' : 'pieces'})`)}"><input type="checkbox" data-keep="${b.side}"${this.keep[b.side] ? ' checked' : ''}> ${esc(b.label)}</label> ` +
        `<button type="button" class="dlg-more" data-info="${b.side}" title="${esc(`What ${b.name} holds that this version of ShapeLogic can’t read or use`)}">More info…</button></div>`,
    );
    return `<div class="mg-keep" data-f="keep">${rows.join('')}</div>`;
  }

  /** More info: a file's unrecognized data, in a dialog over this one (Esc or Close goes back). */
  private moreInfo(side: 'a' | 'b'): void {
    const box = this.boxes.find((b) => b.side === side);
    if (box === undefined) {
      return;
    }
    const words = unrecognizedWords(box.name);
    void openDialog({
      id: INFO_ID,
      title: words.title,
      wide: true,
      body:
        `<p>${esc(words.body)}</p><p class="mute">${esc(words.caption)}</p>` +
        `<pre class="mg-xml" tabindex="0" data-focus aria-label="${esc(words.caption)}"></pre>`,
      buttons: [
        { key: 'close', label: 'Close', kind: 'pri', default: true, tip: 'Back to the merge' },
      ],
    });
    // (the engine's text as text: never parsed as HTML)
    const pre = document.getElementById(INFO_ID)?.querySelector('.mg-xml');
    if (pre !== null && pre !== undefined) {
      pre.textContent = box.text;
    }
  }

  /** Whether the dialog is still shown (it closes while calls are awaited). */
  private isOpen(): boolean {
    return this.el !== null;
  }

  private part(sel: string): HTMLElement {
    const p = this.el?.querySelector<HTMLElement>(sel);
    if (p === null || p === undefined) {
      throw new Error(`the merge dialog has no ${sel}`);
    }
    return p;
  }

  private wire(el: HTMLElement): void {
    const keep = el.querySelector('.mg-keep');
    keep?.addEventListener('change', (e) => {
      const box = e.target as HTMLInputElement;
      const side = box.dataset.keep;
      if (side === 'a' || side === 'b') {
        this.keep[side] = box.checked;
        void this.askPreview();
      }
    });
    keep?.addEventListener('click', (e) => {
      const side = (e.target as Element).closest<HTMLElement>('[data-info]')?.dataset.info;
      if (side === 'a' || side === 'b') {
        this.moreInfo(side);
      }
    });
    el.querySelector('.mg-filters')?.addEventListener('click', (e) => {
      const b = (e.target as Element).closest<HTMLElement>('[data-filter]');
      const f = MERGE_FILTERS.find((x) => x === b?.dataset.filter);
      if (f !== undefined) {
        this.tree.filter = f;
        this.render();
      }
    });
    el.querySelector('.mg-bar')?.addEventListener('click', (e) => {
      const b = (e.target as Element).closest<HTMLElement>('[data-sel]');
      if (b !== null) {
        this.tree.selectAll(b.dataset.sel === 'all');
        this.changed();
      }
    });
    const tree = this.part('.mg-tree');
    // the checkboxes take no focus: the tree keeps it, for the arrow keys
    tree.addEventListener('mousedown', (e) => {
      if ((e.target as Element).closest('.mg-check, .mg-twisty') !== null) {
        e.preventDefault();
      }
    });
    tree.addEventListener('click', (e) => {
      const t = e.target as Element;
      const row = t.closest<HTMLElement>('[data-row]');
      const id = row?.dataset.row;
      if (id === undefined || t.closest('select') !== null) {
        return;
      }
      this.cursor = id;
      if (t.closest('.mg-check') !== null) {
        e.preventDefault();
        this.tree.toggle(id);
        this.changed();
        return;
      }
      const r = this.rowOf(id);
      if (r?.parent === true && (t.closest('.mg-twisty') !== null || r.kind !== 'item')) {
        this.tree.setExpanded(id, !r.expanded);
      }
      this.render();
      tree.focus({ preventScroll: true });
    });
    tree.addEventListener('change', (e) => {
      const s = e.target as HTMLSelectElement;
      const key = Number(s.closest<HTMLElement>('[data-row]')?.dataset.row?.slice(2));
      const item = this.tree.item(key);
      const choice = item?.choices.find((c) => c === s.value);
      if (item !== undefined && choice !== undefined) {
        this.cursor = `i:${String(key)}`;
        this.tree.setChoice(key, choice);
        this.changed();
      }
    });
    tree.addEventListener('keydown', (e) => {
      if (e.target === tree) {
        this.key(e);
      }
    });
  }

  /** The tree's keys, from the one table: the arrows walk it, Space turns a checkbox over, Enter merges. */
  private key(e: KeyboardEvent): void {
    const rows = this.tree.rows();
    const at = rows.findIndex((r) => r.id === this.cursor);
    const row = rows[at];
    const go = (i: number): void => {
      const r = rows[Math.max(0, Math.min(rows.length - 1, i))];
      if (r !== undefined) {
        this.cursor = r.id;
      }
    };
    switch (actionOf(e)) {
      case 'prev':
        go(at - 1);
        break;
      case 'next':
        go(at + 1);
        break;
      case 'home':
        go(0);
        break;
      case 'end':
        go(rows.length - 1);
        break;
      case 'move.back':
        // closes an open row, else goes to the row it is under
        if (row?.parent === true && row.expanded) {
          this.tree.setExpanded(row.id, false);
        } else if (row !== undefined) {
          const up = rows.slice(0, at).findLast((r) => r.level < row.level);
          if (up !== undefined) {
            this.cursor = up.id;
          }
        }
        break;
      case 'move.forward':
        if (row?.parent === true && !row.expanded) {
          this.tree.setExpanded(row.id, true);
        } else if (row?.parent === true) {
          go(at + 1);
        }
        break;
      case 'play':
        if (row?.check !== null && row !== undefined) {
          this.tree.toggle(row.id);
          e.preventDefault();
          this.changed();
          return;
        }
        break;
      case 'activate':
        e.preventDefault();
        void this.merge();
        return;
      default:
        return;
    }
    e.preventDefault();
    this.render();
  }

  private rowOf(id: string): MergeRow | undefined {
    return this.tree.rows().find((r) => r.id === id);
  }

  /** A choice changed: the list drawn again and the preview asked again. */
  private changed(): void {
    this.render();
    void this.askPreview();
  }

  private render(): void {
    const el = this.el;
    if (el === null) {
      return;
    }
    for (const b of el.querySelectorAll<HTMLElement>('[data-filter]')) {
      const on = b.dataset.filter === this.tree.filter;
      b.classList.toggle('on', on);
      b.setAttribute('aria-pressed', String(on));
    }
    const tree = this.part('.mg-tree');
    const hadFocus = el.contains(document.activeElement) && document.activeElement !== tree;
    const rows = this.tree.rows();
    if (!rows.some((r) => r.id === this.cursor)) {
      this.cursor = rows[0]?.id ?? null;
    }
    tree.innerHTML =
      rows.length === 0
        ? `<p class="mg-none">Nothing to show here: choose another filter.</p>`
        : rows.map((r) => this.rowHtml(r)).join('');
    for (const r of rows) {
      if (r.check === 'mixed') {
        const box = tree.querySelector<HTMLInputElement>(
          `[data-row="${CSS.escape(r.id)}"] .mg-check`,
        );
        if (box !== null) {
          box.indeterminate = true;
        }
      }
    }
    const cur = tree.querySelector<HTMLElement>(`[data-row="${CSS.escape(this.cursor ?? '')}"]`);
    if (cur !== null) {
      tree.setAttribute('aria-activedescendant', cur.id);
      cur.scrollIntoView({ block: 'nearest' });
    } else {
      tree.removeAttribute('aria-activedescendant');
    }
    // the focus was on a control drawn again (a menu of choices): back to the tree
    if (hadFocus && !el.contains(document.activeElement)) {
      tree.focus({ preventScroll: true });
    }
    this.detail();
  }

  private rowHtml(r: MergeRow): string {
    const other = this.plan.otherName;
    const item = r.item;
    const cur = r.id === this.cursor;
    const pulled = item !== null && (this.preview?.pulledIn.includes(item.key) ?? false);
    const twisty = r.parent
      ? `<span class="mg-twisty" aria-hidden="true">${r.expanded ? '▾' : '▸'}</span>`
      : '<span class="mg-twisty" aria-hidden="true"></span>';
    const check =
      r.check === null
        ? '<span class="mg-nocheck"></span>'
        : `<input type="checkbox" class="mg-check" tabindex="-1" ${r.check === 'on' ? 'checked' : ''} aria-label="${esc(checkLabel(r, other))}">`;
    let title: string;
    let note: string;
    if (item === null) {
      // a section with its counts; the fold: "7 the same in both"
      title = r.kind === 'section' ? SECTION_TITLES[r.section] : `${r.note} in both`;
      note = r.kind === 'section' && r.note !== '' ? `(${r.note})` : '';
    } else {
      title = item.parent === undefined ? item.subject : SECTION_TITLES[item.section];
      note = item.detail === '' ? statusText(item.status, other) : item.detail;
    }
    const name = item === null ? undefined : this.preview?.names.find((n) => n.item === item.key);
    const extra =
      (name === undefined ? '' : ` · added as “${esc(name.name)}”`) +
      (pulled ? ' · <span class="mg-pulled">needed: taken with what needs it</span>' : '') +
      (item !== null && item.warnings.length > 0
        ? ' <span class="mg-warn" title="See the detail below">ⓘ</span>'
        : '');
    const select =
      item !== null && showsMenu(item)
        ? `<select class="mg-choice" tabindex="${cur ? '0' : '-1'}" aria-label="${esc(`${item.subject}: what to merge`)}">${item.choices
            .map(
              (c) =>
                `<option value="${c}" ${c === this.tree.choiceOf(item.key) ? 'selected' : ''}>${esc(choiceLabel(c, other))}</option>`,
            )
            .join('')}</select>`
        : '';
    const aria = [
      `role="treeitem"`,
      `aria-level="${String(r.level)}"`,
      `aria-selected="${String(cur)}"`,
      r.parent ? `aria-expanded="${String(r.expanded)}"` : '',
      r.check === null
        ? ''
        : `aria-checked="${r.check === 'mixed' ? 'mixed' : String(r.check === 'on')}"`,
    ].join(' ');
    return `<div class="mg-row${cur ? ' cur' : ''}${r.context ? ' ctx' : ''}" id="mg-${esc(r.id.replace(':', '-'))}" data-row="${esc(r.id)}" data-kind="${r.kind}" data-level="${String(r.level)}"${item === null ? '' : ` data-status="${item.status}"`} ${aria}>${twisty}${check}<span class="mg-t">${esc(title)}</span><span class="mg-d">${esc(note)}${extra}</span>${select}</div>`;
  }

  /** The detail pane: the row's words, a shape's two pictures, a problem's counts here. */
  private detail(): void {
    const pane = this.el?.querySelector<HTMLElement>('.mg-detail');
    if (pane === null || pane === undefined) {
      return;
    }
    const row = this.cursor === null ? undefined : this.rowOf(this.cursor);
    const other = this.plan.otherName;
    const item = row?.item ?? null;
    if (row === undefined || item === null) {
      const title =
        row === undefined
          ? ''
          : row.kind === 'section'
            ? SECTION_TITLES[row.section]
            : `${SECTION_TITLES[row.section]}: ${row.note} in both`;
      const words =
        row?.kind === 'same'
          ? 'Nothing to merge: open the row to see them.'
          : row === undefined || row.note === ''
            ? ''
            : `${capital(row.note)}.`;
      pane.innerHTML = row === undefined ? '' : `<h4>${esc(title)}</h4><p>${esc(words)}</p>`;
      this.hidePictures();
      return;
    }
    const lines: string[] = [];
    const head =
      item.parent === undefined
        ? item.subject
        : `${item.subject}: ${SECTION_TITLES[item.section].toLowerCase()}`;
    lines.push(`<h4>${esc(head)}</h4>`);
    lines.push(
      `<p>${esc(capital(item.detail === '' ? statusText(item.status, other) : item.detail))}</p>`,
    );
    const s = item.solutions;
    if (s !== undefined) {
      lines.push(
        `<p class="mute">Solutions: ${String(s.onlyA)} only here, ${String(s.onlyB)} only in ${esc(other)}, ${String(s.common)} in both` +
          (s.fullerB > 0 ? `; ${String(s.fullerB)} with more of the take-apart there` : '') +
          (s.staleB > 0
            ? `; ${String(s.staleB)} of ${esc(other)}’s no longer fit their pieces`
            : '') +
          '.</p>',
      );
    }
    const name = this.preview?.names.find((n) => n.item === item.key);
    if (name !== undefined) {
      lines.push(
        `<p>Added under the name “${esc(name.name)}”: this puzzle uses its name for another part.</p>`,
      );
    }
    if (this.preview?.pulledIn.includes(item.key) === true) {
      const by = this.plan.items
        .filter((i) => i.needs.includes(item.key) && this.tree.isOn(i.key))
        .map((i) => i.subject);
      lines.push(
        `<p>Taken though not chosen: ${esc(by.length === 0 ? 'an item chosen needs it' : `${by.join(', ')} ${by.length === 1 ? 'needs' : 'need'} it`)}.</p>`,
      );
    }
    if (item.needs.length > 0) {
      const needs = item.needs
        .map((k) => this.tree.item(k)?.subject)
        .filter((x) => x !== undefined);
      lines.push(`<p class="mute">Needs ${esc(needs.join(', '))}.</p>`);
    }
    for (const w of item.warnings) {
      lines.push(`<p class="mg-warning">${esc(w)}</p>`);
    }
    const problem =
      item.a === undefined ? undefined : this.store.snapshot?.problems.find((p) => p.id === item.a);
    if (item.section === 'problems' && problem !== undefined) {
      lines.push(
        `<p class="mute">Here: ${String(problem.pieces)} ${problem.pieces === 1 ? 'piece' : 'pieces'}, ${String(problem.saved)} ${problem.saved === 1 ? 'solution' : 'solutions'} saved, ${STATE_WORDS[problem.state]}.</p>`,
      );
    }
    const shape = item.section === 'shapes' && (item.a !== undefined || item.b !== undefined);
    if (shape) {
      lines.push(
        `<div class="mg-pics"><figure${item.a === undefined ? ' hidden' : ''}><canvas class="mg-pic" data-pic="a"></canvas><figcaption>This puzzle</figcaption></figure>` +
          `<figure${item.b === undefined ? ' hidden' : ''}><canvas class="mg-pic" data-pic="b"></canvas><figcaption>${esc(other)}</figcaption></figure></div>`,
      );
    }
    // the canvases stay while the row does: drawn again only for another row
    const key = String(item.key);
    if (pane.dataset.item === key && shape) {
      const pics = pane.querySelector('.mg-pics');
      pane.innerHTML = lines.filter((l) => !l.startsWith('<div class="mg-pics">')).join('');
      if (pics !== null) {
        pane.appendChild(pics);
      }
      return;
    }
    pane.dataset.item = key;
    pane.innerHTML = lines.join('');
    if (shape) {
      void this.drawPictures(pane, item);
    } else {
      this.hidePictures();
    }
  }

  /** The pictures gone with their row: their views let go (a WebGL context each). */
  private hidePictures(): void {
    this.drawn++;
    this.pictures?.a.dispose();
    this.pictures?.b.dispose();
    this.pictures = null;
    const pane = this.el?.querySelector<HTMLElement>('.mg-detail');
    if (pane !== null && pane !== undefined) {
      delete pane.dataset.item;
    }
  }

  /** A shape's two pictures, as the STL dialog draws its preview: this puzzle's and the other file's. */
  private async drawPictures(pane: HTMLElement, item: MergeItem): Promise<void> {
    const turn = ++this.drawn;
    const ca = pane.querySelector<HTMLCanvasElement>('[data-pic="a"]');
    const cb = pane.querySelector<HTMLCanvasElement>('[data-pic="b"]');
    if (ca === null || cb === null) {
      return;
    }
    // one view a canvas: the old ones go with their canvases
    this.pictures?.a.dispose();
    this.pictures?.b.dispose();
    const bg = css('--canvas') || '#e4e8ef';
    const pictures = { a: new StlPreview(ca, bg), b: new StlPreview(cb, bg) };
    this.pictures = pictures;
    const color = this.colorOf(item);
    const engine = this.store.engine;
    const draw = async (side: 'a' | 'b'): Promise<void> => {
      const id = item[side];
      if (id?.startsWith('s') !== true) {
        return;
      }
      try {
        const r =
          side === 'a'
            ? await engine.call(
                'shape.mesh',
                { shape: id, style: 'drawing' },
                { coalesce: 'merge:meshA' },
              )
            : await engine.call(
                'merge.shapeMesh',
                { shape: id, style: 'drawing' },
                { coalesce: 'merge:meshB' },
              );
        if (turn === this.drawn && this.store.generation === this.gen) {
          pictures[side].setMesh(meshArrays(r), color);
        }
      } catch (e) {
        if (!isSuperseded(e) && turn === this.drawn) {
          pictures[side].setMesh(null, color);
        }
      }
    };
    await Promise.all([draw('a'), draw('b')]);
  }

  /** A shape's color in both pictures: this puzzle's, or the one it would have when added at the end of the list. */
  private colorOf(item: MergeItem): Rgb3 {
    const shapes = this.store.snapshot?.shapes ?? [];
    const i = shapes.findIndex((s) => s.id === item.a);
    if (i >= 0) {
      return viewColor(shapes[i], i);
    }
    const added = this.plan.items.filter((x) => x.section === 'shapes' && x.status === 'onlyB');
    return pieceColor(
      shapes.length +
        Math.max(
          0,
          added.findIndex((x) => x.key === item.key),
        ),
    );
  }

  /** Asks merge.preview for the choices now (coalesced); the newest answer is shown. */
  private async askPreview(): Promise<MergePreview | null> {
    const turn = ++this.asked;
    try {
      const p = await this.store.engine.call('merge.preview', mergeParams(this.tree, this.keep), {
        coalesce: 'merge.preview',
      });
      if (turn === this.asked && this.el !== null) {
        this.preview = p;
        this.showPreview(p);
      }
      return p;
    } catch (e) {
      if (!isSuperseded(e) && turn === this.asked && this.el !== null) {
        this.el
          .querySelector<HTMLElement>('[data-f="summary"]')
          ?.replaceChildren(isEngineError(e) ? e.detail : String(e));
      }
      return null;
    }
  }

  private showPreview(p: MergePreview): void {
    const el = this.el;
    if (el === null) {
      return;
    }
    this.part('[data-f="summary"]').textContent = p.summary;
    this.part('[data-f="more"]').innerHTML = [...p.replaces, ...p.renames]
      .map((t) => `<li>${esc(t)}</li>`)
      .join('');
    const go = el.querySelector<HTMLElement>('[data-x="go"]');
    if (go !== null) {
      go.title = [p.summary, ...p.replaces].join('\n');
    }
    // the rows' marks of what was pulled in and the names given
    this.render();
  }

  /** Merge: the choices as the preview resolves them, merge.apply, its revision, the dialog closed. */
  private async merge(): Promise<void> {
    if (this.merging || this.el === null) {
      return;
    }
    if (this.store.solving) {
      flash('Pause the solve first', 4000);
      return;
    }
    this.merging = true;
    const el = this.el;
    const buttons = [...el.querySelectorAll<HTMLButtonElement>('button, select, .mg-keep input')];
    for (const b of buttons) {
      b.disabled = true;
    }
    this.part('[data-f="summary"]').textContent = 'Merging…';
    const engine = this.store.engine;
    try {
      await this.store.flushPlay(FLUSH_MS);
      // the choices the needs resolve to, as the preview shows them
      const params = mergeParams(this.tree, this.keep);
      const p = await engine.call('merge.preview', params);
      const outcome = await engine.call('merge.apply', {
        choices: p.choices,
        keepUnrecognized: params.keepUnrecognized,
      });
      if (outcome.changed) {
        await this.store.whenRevision(outcome.revision);
      }
      this.merging = false;
      closeDialog(ID);
      if (this.store.generation !== this.gen) {
        return;
      }
      if (outcome.changed) {
        this.host.merged(outcome);
      }
      flash(mergedText(this.plan.otherName, outcome), 10000);
      if (outcome.notes.length > 0) {
        tell(outcome.notes.join('\n'));
      }
    } catch (e) {
      this.merging = false;
      for (const b of buttons) {
        b.disabled = false;
      }
      if (!this.isOpen()) {
        return;
      }
      if (isEngineError(e, 'invalid_state') && this.store.generation !== this.gen) {
        // another document: nothing to merge into
        closeDialog(ID);
        return;
      }
      if (isEngineError(e, 'invalid_state')) {
        // a list of another state of the puzzle (no solve starts while
        // the dialog is open, and one running was refused above): made
        // again (Merger.choose), the refusal said above it
        this.refused = e.detail;
        closeDialog(ID);
        return;
      }
      void this.askPreview();
      reportError(e, 'Merge');
    }
  }
}

/** Whether an item shows its menu of choices: more than one way to take it (add or leave out is the checkbox). */
function showsMenu(item: MergeItem): boolean {
  const plain: readonly MergeChoice[] = ['add', 'skip'];
  return item.choices.length > 1 && !item.choices.every((c) => plain.includes(c));
}

/** A checkbox's name for a screen reader. */
function checkLabel(r: MergeRow, other: string): string {
  if (r.item === null) {
    return `Take every item of ${SECTION_TITLES[r.section]} from ${other}`;
  }
  return `Take ${r.item.subject} from ${other}`;
}

/** A filter's tooltip. */
function filterTip(f: MergeFilter, other: string): string {
  switch (f) {
    case 'all':
      return 'Every part of both puzzles';
    case 'different':
      return 'The parts both puzzles have, but not alike';
    case 'onlyB':
      return `The parts only ${other} has`;
    case 'onlyA':
      return 'The parts only this puzzle has (a merge never removes them)';
    case 'equal':
      return 'The parts alike in both puzzles';
  }
}

/** A sentence's first letter in capitals. */
function capital(s: string): string {
  return s === '' ? s : (s[0]?.toUpperCase() ?? '') + s.slice(1);
}
