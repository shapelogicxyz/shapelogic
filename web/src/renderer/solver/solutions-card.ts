// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Solver's right card: the solutions as a list (the engine's sorts by
// a header's click, again to reverse, a third time back to the saved
// order; the rows paged as the list scrolls: only the rows in sight are in
// the page) or a slider (one at a time), the disassembly player's
// controls, an analysis under way, the sort of the slider view, the
// actions (the Manage menu: remove, delete disassemblies, analyse; rows
// that would go are struck through while an item is pointed at) and the
// piece chips (solid → wire frame → hidden). The disassembly status of a
// row is SolutionRow.disassembly, and "cannot be disassembled" what an
// analysis of this session found (the client remembers it: the engine
// keeps no mark of a failed take-apart). From docs/mockup/index.html:
// `renderSvSel`, `svMetaHTML`, `svDaCell`, `renderSvSortAct`, `renderPcs`,
// `renderSolverPlayer`, `svPreview`, `SVMENU`, `SVSORT`, `TG`,
// `svKeepFocus` and their handlers in `svWire`. A Tilted Square problem
// (decision 0056): a row of tabs over the list, the tray's own tilt first,
// then its other tilts with their counts (state/other-tilts.ts says them);
// another tilt's tab lists its kept assemblies (# and Pcs, no DA column and
// no Manage menu: a tilted problem is assembled only), each drawn on its own
// board, with Use this tilt in Manage's place.

import './solutions-card.css';
import type { SolutionRow } from '../../engine/api.generated.ts';
import { byId, esc, forgetHtml, setHtml } from '../shell/dom.ts';
import { ic, TRANSPORT } from '../shell/icons.ts';
import { openPop } from '../shell/popover.ts';
import { hex } from '../shell/piece-colors.ts';
import { onPrefs, prefs, setPrefs } from '../shell/prefs.ts';
import { isActive } from '../state/solves.ts';
import { atTilt, tiltEmptyText, tiltFoot, tiltName, tiltTabs } from '../state/other-tilts.ts';
import type { SortKey } from './pager.ts';
import type { Family } from './settings.ts';
import type { SlideForecast } from '../../engine/api.generated.ts';
import {
  liveCells,
  performanceHtml,
  PICKING_UP_NOTE,
  pickingUpText,
  REWRITE_NOTE,
} from './performance.ts';
import type { RemoveWhich, SolverWorkspace } from './workspace.ts';
import { swapsProgressText } from './swaps-text.ts';
import { animationOf, exportsAllowed } from '../export/exports.ts';
import type { FileExport } from '../export/exports.ts';

/** The sort buttons (the mockup's SVSORT; `assembly` is its search order). */
const SORTS: readonly [SortKey, string, string, string][] = [
  ['assembly', '#', 'Number', 'Original search order (assembly number)'],
  [
    'level',
    'Level',
    'Level',
    'Disassembly level X.y.z — moves to remove the first piece, then the second, …',
  ],
  ['moves', 'Moves', 'Moves', 'Total moves to disassemble'],
  ['pieces', 'Pcs', 'Pieces', 'Number of pieces used by the assembly'],
];

/** An item of the Manage menu: its key, label, tooltip and key text; a heading; a rule. */
type MenuEntry =
  | { k: string; label: string; title: string; kb: string; needsTakeApart?: true; brickOnly?: true }
  | { head: string }
  | 'hr';

/** The Manage menu (the mockup's SVMENU), as a table (cleanup item 6.5). */
const MENU: readonly MenuEntry[] = [
  { head: 'Remove assemblies' },
  { k: 'at', label: 'This solution only', title: 'Remove the chosen solution', kb: 'At' },
  {
    k: 'before',
    label: 'All before this one',
    title: 'Remove every solution listed before the chosen one',
    kb: 'Before',
  },
  {
    k: 'after',
    label: 'All after this one',
    title: 'Remove every solution listed after the chosen one',
    kb: 'After',
  },
  {
    k: 'nda',
    label: 'All without a disassembly',
    title: 'Remove every solution that has no stored disassembly',
    kb: 'w/o DA',
  },
  {
    k: 'sw2',
    label: 'Remove swaps of 2 similar pieces',
    title:
      'Remove the solutions that are another solution with one piece moved or two similar pieces swapped; the first of each stays',
    kb: 'Swaps 2',
    brickOnly: true,
  },
  {
    k: 'sw3',
    label: 'Remove swaps of 2 or 3 similar pieces',
    title: 'The same, also counting three similar pieces rearranged',
    kb: 'Swaps 3',
    brickOnly: true,
  },
  {
    k: 'all',
    label: 'All solutions',
    title: 'Remove all the solutions of this problem',
    kb: 'All',
  },
  'hr',
  { head: 'Disassemblies' },
  {
    k: 'ddc',
    label: 'Delete the disassembly of this solution',
    title: 'Throw away the stored moves of the chosen solution, keeping the solution',
    kb: 'D DA',
  },
  {
    k: 'dda',
    label: 'Delete all disassemblies',
    title: 'Throw away the stored moves of every solution, keeping the solutions',
    kb: 'D A DA',
  },
  {
    k: 'adc',
    label: 'Analyse this assembly’s disassembly',
    title: 'Work out how the chosen assembly comes apart, and keep its disassembly',
    kb: 'A DA',
    needsTakeApart: true,
  },
  {
    k: 'ada',
    label: 'Analyse the disassembly of every assembly',
    title: 'Work out the disassembly of every assembly again',
    kb: 'A A DA',
    needsTakeApart: true,
  },
  {
    k: 'adm',
    label: 'Analyse only the missing disassemblies',
    title: 'Work out the disassembly of the assemblies that have none stored',
    kb: 'A M DA',
    needsTakeApart: true,
  },
];

/**
 * Whether the puzzle's assemblies can be taken apart, so analysed: a
 * brick puzzle on a grid with a take-apart, not a tilted tray (whose
 * pieces lie flat). A sliding or stacking puzzle's paths are its search's.
 * The Manage menu and the player both ask it.
 */
export function canTakeApart(ws: { family: Family; canDisassemble: boolean }): boolean {
  return ws.family === 'brick' && ws.canDisassemble;
}

/**
 * The Manage menu's HTML; without the analyses where nothing can be taken
 * apart, and without the swaps off a brick puzzle (`brick`: a sliding or
 * stacking puzzle's solutions are move sequences, not layouts).
 */
export function manageMenu(takeApart: boolean, brick: boolean): string {
  return MENU.filter(
    (e) =>
      typeof e !== 'object' ||
      'head' in e ||
      ((takeApart || e.needsTakeApart !== true) && (brick || e.brickOnly !== true)),
  )
    .map((e) =>
      e === 'hr'
        ? '<hr>'
        : 'head' in e
          ? `<div class="ph">${esc(e.head)}</div>`
          : `<button data-k="${e.k}" title="${esc(e.title)}">${esc(e.label)}<span class="kb">${esc(e.kb)}</span></button>`,
    )
    .join('');
}

/** The disassembly status of a row: class, mark, text (the mockup's svDaCell). */
export function daCell(row: SolutionRow, inseparable: boolean): [string, string, string] {
  if (row.disassembly === 'tree') {
    return ['ok', ic('check', 14), 'Disassembly stored'];
  }
  if (row.disassembly === 'summary') {
    return ['', '◐', 'Level only — moves not stored'];
  }
  return inseparable
    ? ['bad', ic('close', 12), 'Cannot be disassembled']
    : ['', '·', 'Disassembly not checked'];
}

/** The moves of a row as shown: moves, and the turns when there are any. */
function movesOf(row: SolutionRow): string {
  if (row.moves === null) {
    return '—';
  }
  return (row.rotations ?? 0) > 0
    ? `${String(row.moves)}+${String(row.rotations)}R`
    : String(row.moves);
}

/** What the solutions are, by the mode picked: assemblies, solutions (disassemblies) or both (Always show Assemblies). */
type Kind = 'assemblies' | 'solutions' | 'both';

export class SolutionsCard {
  private readonly ws: SolverWorkspace;
  /** The largest step count of the rows read (the Moves column's bars). */
  private maxSteps = 1;
  private menuOpen = false;
  private rowHeight = 28;
  /**
   * The running solve's forecast last drawn and when it came: the move
   * under way's Time and Remaining count on from it each second.
   */
  private perfLive: { f: SlideForecast; at: number } | null = null;
  private perfTimer: number | null = null;
  /** The rows a Remove swaps question marks as going (its `will-del` preview), while it is asked. */
  private marked: ReadonlySet<string> | null = null;

  constructor(ws: SolverWorkspace) {
    this.ws = ws;
    this.wire();
  }

  /**
   * Marks the rows that would go (solution ids), as the Manage menu's
   * preview does, kept on rows drawn as the list scrolls; null clears them.
   */
  mark(ids: ReadonlySet<string> | null): void {
    this.marked = ids;
    this.renderRows();
  }

  /** Draws the card. */
  render(): void {
    this.renderTabs();
    this.renderSel();
    this.renderPlayer();
    this.renderAnalysis();
    this.renderSort();
    this.renderActions();
    this.renderChips();
  }

  // ---- the other tilts' tabs (a Tilted Square problem) ----

  /** The tabs over the list: the tray's own tilt, then the other tilts; none off a tilted puzzle. */
  private renderTabs(): void {
    const ws = this.ws;
    const el = byId('slvTiltTabs');
    const tray = ws.store.snapshot?.tray ?? null;
    const p = ws.problem;
    if (tray === null || p === null || !ws.tilted) {
      el.classList.remove('show');
      el.dataset.trying = '0';
      setHtml(el, '');
      return;
    }
    const own = ws.tiltTab === null;
    const tabs = tiltTabs(
      { down: tray.down, over: tray.over, degrees: tray.degrees, assemblies: p.assemblies },
      ws.otherTilts,
      ws.tiltCurrent,
    );
    const shown = own ? 'own' : `${String(ws.tiltTab?.down)}:${String(ws.tiltTab?.over)}`;
    el.classList.add('show');
    el.dataset.trying = ws.tilting ? '1' : '0';
    setHtml(
      el,
      tabs
        .map((t) => {
          const on = t.key === shown;
          const cls = [
            'ttab',
            on ? 'on' : '',
            t.has ? 'has' : '',
            t.state === 'finished' && !t.has ? 'zero' : '',
            t.state,
          ]
            .filter((c) => c !== '')
            .join(' ');
          const bar =
            t.progress === null
              ? ''
              : `<i class="tbar" style="width:${(t.progress * 100).toFixed(1)}%"></i>`;
          return `<button class="${cls}" role="tab" aria-selected="${String(on)}" data-tilt="${t.key}" data-state="${t.state}" title="${esc(t.title)}"><b>${esc(t.label)}</b><span class="tsep">·</span><span class="tn">${esc(t.count)}</span>${bar}</button>`;
        })
        .join(''),
    );
  }

  // ---- the list or the slider ----

  private kind(): Kind {
    const ws = this.ws;
    const o = ws.options;
    if (!o.disassemble) {
      return 'assemblies';
    }
    return o.keepAssemblies && !ws.sliding && !ws.stacking ? 'both' : 'solutions';
  }

  /** The name of the solutions: a sliding or stacking puzzle's are paths, a brick puzzle's disassemblies. */
  private solutionsName(): string {
    return this.ws.sliding || this.ws.stacking ? 'Solutions' : 'Disassemblies';
  }

  /** The rows with a disassembly, the assemblies after them (Always show Assemblies). */
  private split(n: number): [number, number] {
    const d = Math.min(n, this.ws.pager?.disassembled ?? 0);
    return [d, n - d];
  }

  /** Whether the list shows the disassemblies and the assemblies under headings of their own (the saved order only). */
  private grouped(): boolean {
    return (
      this.ws.tiltTab === null &&
      this.kind() === 'both' &&
      this.ws.sortBy === 'list' &&
      !this.ws.descending
    );
  }

  /** The sort buttons of the list shown: another tilt's assemblies have no disassembly to sort by. */
  private sorts(): typeof SORTS {
    return this.ws.tiltTab === null
      ? SORTS
      : SORTS.filter(([k]) => k === 'assembly' || k === 'pieces');
  }

  /** Where row i of the list sits: below the headings before it. */
  private rowTop(i: number, d: number): number {
    const h = this.rowHeight;
    return 4 + i * h + (this.grouped() ? h + (i >= d ? h : 0) : 0);
  }

  private renderSel(): void {
    const ws = this.ws;
    const pager = ws.pager;
    const n = pager?.total ?? 0;
    byId('slvCount').textContent = String(n);
    const tilt = ws.tiltTab === null ? null : ws.shownTilt;
    for (const b of byId('slvViewSeg').querySelectorAll<HTMLElement>('button')) {
      b.classList.toggle('on', b.dataset.v === ws.view);
    }
    const box = byId('slvSel');
    box.dataset.total = String(n);
    box.dataset.sort = `${ws.sortBy}:${ws.descending ? 'desc' : 'asc'}`;
    box.dataset.version = String(pager?.version ?? '');
    box.dataset.tilt = tilt === null ? '' : `${String(tilt.down)}:${String(tilt.over)}`;
    if (n === 0 && tilt !== null) {
      // another tilt with no assembly kept: why, plainly
      const why = pager?.total === null ? null : tiltEmptyText(tilt);
      setHtml(
        box,
        `<div class="slv-nav"><div class="slv-empty slv-tiltempty" style="margin:0" data-state="${tilt.state}">${why === null ? '<b>Reading the assemblies…</b>' : `<b>${esc(why.head)}</b>${esc(why.body)}`}</div></div>`,
      );
      return;
    }
    if (n === 0) {
      // the Performance Analysis drawn in a box of its own: as the run's
      // progress comes, the card (what scrolls) stays, and so does its scroll
      setHtml(
        box,
        `<div class="slv-nav">${this.navLines(-1, 0)}<div class="slv-empty" style="margin:0">${this.whyEmpty()}</div><div id="slvPerfBox"></div></div>`,
      );
      setHtml(byId('slvPerfBox'), this.performancePanel());
      return;
    }
    if (ws.view === 'list') {
      this.renderList(n);
    } else {
      this.renderSlider(n);
    }
  }

  /**
   * The heading of the slider and the empty card: "Disassemblies — 3 of
   * 10" or "Assemblies — …" by the mode picked; with Always show
   * Assemblies, both, the disassemblies on top, the one the choice (i) is
   * in counting it.
   */
  private navLines(i: number, n: number): string {
    const line = (label: string, at: string, of: string): string =>
      `<div class="big"><b>${label} —</b><span>${at === '' ? of : `${at} of ${of}`}</span></div>`;
    const kind = this.kind();
    if (kind !== 'both') {
      const label = kind === 'assemblies' ? 'Assemblies' : this.solutionsName();
      return line(label, i < 0 ? '' : String(i + 1), String(n));
    }
    const [d, a] = this.split(n);
    // the selected row's place in its own group (the saved order)
    const inD = i >= 0 && i < d && this.grouped();
    const inA = i >= d && this.grouped();
    return (
      line('Disassemblies', inD ? String(i + 1) : '', String(d)) +
      line('Assemblies', inA ? String(i - d + 1) : '', String(a))
    );
  }

  /** A run's progress came: the Performance Analysis follows it while no solution shows. */
  renderProgress(): void {
    if ((this.ws.pager?.total ?? 0) === 0) {
      this.renderSel();
    }
  }

  /**
   * A sliding solve under way or paused (in memory, or kept in the file):
   * the Performance Analysis (performance.ts) under the empty card, from
   * the run's progress while it runs, else from the problem's detail.
   */
  private performancePanel(): string {
    const ws = this.ws;
    const id = ws.current;
    if (!ws.sliding || id === null) {
      return '';
    }
    const s = ws.stateOf(id);
    const active = isActive(s);
    const open = active || s === 'paused' || ws.problem?.state === 'solving';
    const live = active ? (ws.solves.peek(id)?.progress?.slideForecast ?? null) : null;
    const f = live ?? (open ? (ws.detail?.slideForecast ?? null) : null);
    if (f === null) {
      return '';
    }
    let elapsed = 0;
    // the saved search taken up: no move runs yet, nothing to count on
    const picking = ws.pickingUpMs;
    if (live !== null && picking === null) {
      // a new progress report: counted from now; drawn again: from when it came
      if (this.perfLive?.f !== live) {
        this.perfLive = { f: live, at: performance.now() };
      }
      elapsed = performance.now() - this.perfLive.at;
      this.perfTimer ??= window.setInterval(() => {
        this.tickPerformance();
      }, 1000);
    }
    const phase = live !== null ? ws.slidePhase : null;
    const half = live !== null ? ws.slideHalf : null;
    const g = ws.solves.peek(id)?.progress ?? null;
    const rewrite = active ? (g?.slideRewrite ?? null) : null;
    // a pause (or the long search's switch) waiting for the end of the
    // move under way: its row says so
    const pending =
      live === null || !ws.pausePending(id)
        ? false
        : ws.switchPending(id) === null
          ? 'pause'
          : 'switch';
    return `<div class="slv-empty slv-perf" id="slvPerf">${performanceHtml(f, !active, elapsed, picking, phase, half, rewrite, ws.slideStorage, pending)}</div>`;
  }

  /**
   * Each second while a sliding solve runs: the move under way's Time and
   * Remaining counted on; stopped once the panel shows no running solve.
   */
  private tickPerformance(): void {
    const live = this.perfLive;
    const row = document.querySelector<HTMLElement>(
      '#slvPerf tr.slv-perf-now:not(.picking):not(.half)',
    );
    const ws = this.ws;
    const id = ws.current;
    const running =
      id !== null &&
      isActive(ws.stateOf(id)) &&
      ws.solves.peek(id)?.progress?.slideForecast === live?.f;
    if (live === null || row === null || !running) {
      if (this.perfTimer !== null) {
        window.clearInterval(this.perfTimer);
      }
      this.perfTimer = null;
      this.perfLive = null;
      return;
    }
    const [time, left] = liveCells(live.f, performance.now() - live.at);
    const cells = row.querySelectorAll('td');
    const tc = cells[1];
    const lc = cells[2];
    if (tc !== undefined) {
      tc.textContent = time;
    }
    if (lc !== undefined) {
      lc.textContent = left;
    }
    row.classList.toggle('over', left.startsWith('−'));
  }

  private whyEmpty(): string {
    const ws = this.ws;
    const s = ws.current === null ? 'idle' : ws.stateOf(ws.current);
    const p = ws.problem;
    if (ws.pager?.total === null) {
      return '<b>Reading the solutions…</b>';
    }
    if (s === 'preparing' || s === 'assembling' || s === 'draining') {
      const picking = ws.pickingUpMs;
      if (picking !== null) {
        const rewrite =
          ws.current === null ? null : (ws.solves.peek(ws.current)?.progress?.slideRewrite ?? null);
        return rewrite !== null
          ? `<b>${pickingUpText(picking, rewrite)}</b>${REWRITE_NOTE}`
          : `<b>${pickingUpText(picking)}</b>The search reads the moves it saved back in, then goes on with the next move. ${PICKING_UP_NOTE}`;
      }
      return '<b>Searching…</b>Solutions appear here as they are found.';
    }
    // a sliding solve paused, in memory or kept in the file: Continue goes on,
    // unless its saved search is gone
    if (ws.sliding && (s === 'paused' || (s === 'idle' && p?.state === 'solving'))) {
      if (ws.continueStartsOver) {
        return '<b>Search aborted</b>Its previous search progress was deleted, or is not in this computer’s cache folder. Press <b style="display:inline">Solve</b> to search again from the beginning; solutions appear here as they are found.';
      }
      return '<b>Search paused</b>Press <b style="display:inline">Continue</b> to carry the search on; solutions appear here as they are found.';
    }
    if (p?.state === 'solved' && (p.assemblies ?? 0) === 0) {
      if (ws.tilted) {
        // the grid can lie elsewhere in the tray: another board may take the pieces
        return '<b>No assemblies found</b>The pieces do not fit the board where the grid lies now. Another placement of the grid in the tray may take them.<button class="btn sm pri slv-try" data-tryplaces title="Solve the problem on every board the grid can give in the tray, and list which of them take the pieces">Try every placement</button>';
      }
      return '<b>No assemblies found</b>The pieces cannot fill the result with the current ranges and color rules. Review the Puzzle tab.';
    }
    if (p !== null && (p.assemblies ?? 0) > 0 && ws.options.disassemble) {
      return `<b>No solutions to show</b>${String(p.assemblies)} assembl${p.assemblies === 1 ? 'y was' : 'ies were'} found, but none can be disassembled.`;
    }
    return '<b>No results yet</b>Press <b style="display:inline">Solve</b> to search for assemblies.';
  }

  private renderList(n: number): void {
    const ws = this.ws;
    const box = byId('slvSel');
    let list = document.getElementById('slvList');
    if (list === null || !box.contains(list)) {
      // drawn here, not by setHtml: the slider or the empty card must draw again after it
      forgetHtml(box);
      box.innerHTML = `<div class="lhead" id="slvHead"></div><div class="lbody" id="slvList" tabindex="0" role="listbox" aria-label="Solutions" title="Select one solution"><div class="lspace" id="slvSpace"></div></div><div class="lfoot"><span id="slvFoot"></span><span>↑↓ solution · ←→ move · Space play</span></div>`;
      list = byId('slvList');
      list.addEventListener('scroll', () => {
        this.renderRows();
      });
    }
    const arrow = (k: SortKey): string => (ws.sortBy === k ? ` ${ws.descending ? '▼' : '▲'}` : '');
    const tilt = ws.tiltTab === null ? null : ws.shownTilt;
    const head = byId('slvHead');
    head.classList.toggle('tilt', tilt !== null);
    setHtml(
      head,
      this.sorts()
        .map(
          ([k, t, , tip]) =>
            `<button data-sort="${k}" class="${ws.sortBy === k ? 'on' : ''}" title="${esc(tip)}${ws.sortBy === k ? ' — click again to reverse, a third time for the saved order' : ''}">${t}${arrow(k)}</button>`,
        )
        .join('') + (tilt === null ? '<span title="Disassembly status">DA</span>' : ''),
    );
    if (tilt !== null) {
      byId('slvFoot').textContent = tiltFoot(tilt, n);
      const d = density();
      const fh =
        parseFloat(getComputedStyle(document.documentElement).getPropertyValue('--fh')) || 0;
      this.rowHeight = (d === 'minimal' ? 26 : d === 'compact' ? 16 : 28) + fh;
      byId('slvSpace').style.height = `${String(this.rowTop(n, 0) + 6)}px`;
      this.renderRows();
      return;
    }
    const [dis, asm] = this.split(n);
    const count = (k: number, one: string, many: string): string =>
      `${String(k)} ${k === 1 ? one : many}`;
    const kind = this.kind();
    byId('slvFoot').textContent =
      kind === 'both'
        ? `${count(dis, 'disassembly', 'disassemblies')} · ${count(asm, 'assembly', 'assemblies')}`
        : kind === 'assemblies'
          ? count(n, 'assembly', 'assemblies')
          : this.ws.sliding || this.ws.stacking
            ? count(n, 'solution', 'solutions')
            : count(n, 'disassembly', 'disassemblies');
    const d = density();
    // the font size's line growth (the stylesheet's --fh) on top of the density's
    const fh = parseFloat(getComputedStyle(document.documentElement).getPropertyValue('--fh')) || 0;
    this.rowHeight = (d === 'minimal' ? 26 : d === 'compact' ? 16 : 28) + fh;
    byId('slvSpace').style.height = `${String(this.rowTop(n, dis) + 6)}px`;
    this.renderRows();
  }

  /** The rows in sight (and a few around), asking the pager for them. */
  private renderRows(): void {
    const ws = this.ws;
    const pager = ws.pager;
    const list = document.getElementById('slvList');
    const space = document.getElementById('slvSpace');
    if (pager === null || list === null || space === null) {
      return;
    }
    const n = pager.total ?? 0;
    const h = this.rowHeight;
    const [d, a] = this.split(n);
    const grouped = this.grouped();
    // the headings take a row each: a few more rows either side cover them
    const first = Math.max(0, Math.floor(list.scrollTop / h) - 6);
    const last = Math.min(n, Math.ceil((list.scrollTop + list.clientHeight) / h) + 4);
    pager.want(first - 20, last + 20);
    let html = '';
    if (grouped) {
      const head = (top: number, label: string, k: number): string =>
        `<div class="lgrp" style="top:${String(top)}px;height:${String(h)}px">${label} — <span>${String(k)}</span></div>`;
      html += head(4, 'Disassemblies', d) + head(this.rowTop(d, d) - h, 'Assemblies', a);
    }
    for (let i = first; i < last; i++) {
      const r = pager.row(i);
      const top = String(this.rowTop(i, d));
      if (r === undefined) {
        html += `<div class="lrow ph" style="top:${top}px" data-i="${String(i)}"><span class="c1 mut">…</span></div>`;
        continue;
      }
      if (ws.tiltTab !== null) {
        // another tilt's assembly: its number and its pieces
        html += `<div class="lrow tilt ${i === ws.sel ? 'sel' : ''}" role="option" aria-selected="${String(i === ws.sel)}" style="top:${top}px" data-i="${String(i)}" data-id="${r.id}" data-index="${String(r.index)}"><span class="c1">${String(r.assembly + 1)}</span><span class="c4">${String(r.pieces)}</span></div>`;
        continue;
      }
      this.maxSteps = Math.max(this.maxSteps, r.steps ?? 0);
      const has = r.disassembly !== 'none';
      const da = daCell(r, ws.inseparable(r.id));
      const goes = this.marked?.has(r.id) === true ? ' will-del' : '';
      html += `<div class="lrow${goes} ${i === ws.sel ? 'sel' : ''}" role="option" aria-selected="${String(i === ws.sel)}" style="top:${top}px" data-i="${String(i)}" data-id="${r.id}" data-index="${String(r.index)}" data-da="${r.disassembly}"><span class="c1">${String(r.assembly + 1)}</span><span class="c2 ${has ? '' : 'mut'}" title="${esc(r.movesText ?? '')}">${has ? esc(r.movesText ?? '') : '—'}</span><span class="c3 ${has ? '' : 'mut'}">${has ? `<i style="width:${String(Math.round(((r.steps ?? 0) / this.maxSteps) * 100))}%"></i><b>${movesOf(r)}</b>` : '—'}</span><span class="c4">${String(r.pieces)}</span><span class="c5 ${da[0]}" title="${da[2]}">${da[1]}</span></div>`;
    }
    setHtml(space, html);
    // the rows shown, readable from outside (the e2e tests compare them with solution.page)
    space.dataset.first = String(first);
    space.dataset.current = String(pager.current(first, Math.max(first + 1, last)));
    // the rows a Remove swaps question marks, drawn or not (for the e2e tests)
    space.dataset.marked = String(this.marked?.size ?? 0);
  }

  private renderSlider(n: number): void {
    const ws = this.ws;
    const i = Math.max(0, ws.sel);
    const row = ws.selected;
    const box = byId('slvSel');
    const tilt = ws.tiltTab;
    const meta =
      row === null
        ? ''
        : tilt !== null
          ? `<div><small>Assembly</small><b>#${String(row.assembly + 1)}</b></div><div><small>Pieces</small><b>${String(row.pieces)}</b></div><div><small>Position</small><b>${String(i + 1)} / ${String(n)}</b></div><div style="grid-column:1 / -1"><small>Tilt</small><b>${esc(tiltName(tilt.down, tilt.over))}</b></div>`
          : (() => {
              const da = daCell(row, ws.inseparable(row.id));
              const has = row.disassembly !== 'none';
              return `<div><small>Assembly</small><b>#${String(row.assembly + 1)}</b></div><div><small>Level</small><b title="${esc(row.movesText ?? '')}">${has ? esc(row.movesText ?? '') : '—'}</b></div><div><small>Moves</small><b>${has ? movesOf(row) : '—'}</b></div><div><small>Pieces</small><b>${String(row.pieces)}</b></div><div><small>Disassembly</small><b title="${da[2]}">${row.disassembly === 'tree' ? 'stored' : row.disassembly === 'summary' ? 'level only' : ws.inseparable(row.id) ? 'none exists' : 'not checked'}</b></div><div><small>Position</small><b>${String(i + 1)} / ${String(n)}</b></div>`;
            })();
    const slider = document.getElementById('slvSlider') as HTMLInputElement | null;
    if (slider !== null && box.contains(slider)) {
      // updated in place: a slider drawn again drops the drag under way
      forgetHtml(box);
      setHtml(byId('slvNavT'), this.navLines(i, n));
      slider.max = String(n);
      slider.value = String(i + 1);
      slider.disabled = n < 2;
      for (const b of box.querySelectorAll<HTMLButtonElement>('button[data-n]')) {
        b.disabled = b.dataset.n === '-1' ? i <= 0 : i >= n - 1;
      }
      setHtml(byId('slvMeta'), meta);
      return;
    }
    setHtml(
      box,
      `<div class="slv-nav"><div id="slvNavT">${this.navLines(i, n)}</div><div class="ctl"><button class="nb" data-n="-1" title="Previous solution" ${i <= 0 ? 'disabled' : ''}><span style="display:grid;transform:rotate(90deg)">${ic('chevD', 14)}</span></button><input type="range" id="slvSlider" min="1" max="${String(n)}" value="${String(i + 1)}" ${n < 2 ? 'disabled' : ''}><button class="nb" data-n="1" title="Next solution" ${i >= n - 1 ? 'disabled' : ''}><span style="display:grid;transform:rotate(-90deg)">${ic('chevD', 14)}</span></button></div></div><div class="slv-meta" id="slvMeta">${meta}</div>`,
    );
  }

  /** The selection moved: the rows' marks and the slider, without a rebuild (the mockup's svSelect). */
  selectionChanged(): void {
    const ws = this.ws;
    if (ws.view === 'list') {
      const list = document.getElementById('slvList');
      if (list !== null) {
        const h = this.rowHeight;
        const top = this.rowTop(ws.sel, this.split(ws.pager?.total ?? 0)[0]);
        if (top < list.scrollTop) {
          list.scrollTop = top - 4;
        } else if (top + h > list.scrollTop + list.clientHeight) {
          list.scrollTop = top + h - list.clientHeight + 4;
        }
      }
      this.renderRows();
    } else {
      const focused = document.activeElement?.id;
      this.renderSlider(ws.pager?.total ?? 0);
      if (focused === 'slvSlider') {
        document.getElementById('slvSlider')?.focus({ preventScroll: true });
      }
    }
    this.renderPlayer();
    this.renderChips();
    // Export to STL follows the choice
    this.renderActions();
  }

  private renderSort(): void {
    const ws = this.ws;
    const n = ws.pager?.total ?? 0;
    setHtml(
      byId('slvSort'),
      n > 0 && ws.view === 'slider'
        ? `<div class="slv-lab">Sort by</div><div class="seg">${this.sorts()
            .map(
              ([k, , t, tip]) =>
                `<button data-sort="${k}" class="${ws.sortBy === k ? 'on' : ''}" title="${esc(tip)}${ws.sortBy === k ? ' — click again to reverse' : ''}" ${n < 2 ? 'disabled' : ''}><span>${t}</span>${ws.sortBy === k ? `<i class="arr">${ws.descending ? '▼' : '▲'}</i>` : ''}</button>`,
            )
            .join('')}</div>`
        : '',
    );
  }

  /**
   * The actions: Manage solutions, and Export: the original's "Export
   * Solution Pieces to STL" (each piece the chosen solution places, a file
   * each, deferred part 5) and File ▸ Export's items but the paused solver
   * state, enabled as the menu enables them.
   */
  renderActions(): void {
    const ws = this.ws;
    const n = ws.pager?.total ?? 0;
    const busy = ws.running || ws.analysing || ws.calling;
    const tilt = ws.tiltTab;
    // another tilt's assembly: the tray set there, in Manage's place
    const first =
      tilt === null
        ? `<button class="btn" data-a="manage" ${n === 0 || busy ? 'disabled' : ''} title="Delete solutions, or analyse or delete their disassemblies">Manage solutions ▾</button>`
        : `<button class="btn" data-a="useTilt" ${ws.selected === null || busy ? 'disabled' : ''} title="${esc(`Set the tray ${tilt.down === 0 ? 'straight' : `to ${tiltName(tilt.down, tilt.over)}`}, the grid at the board the chosen assembly lies on; a solve then lists it (Undo puts the tray back)`)}">Use this tilt</button>`;
    setHtml(
      byId('slvAct'),
      `${first}<button class="btn" data-a="export" title="Export the chosen solution’s pieces, an image of the view, the shapes or the solution’s animation">Export ▾</button>`,
    );
    this.renderAnalysis();
  }

  /** The Export menu: the solution's pieces, then File ▸ Export's items (main/menu.ts) but the paused solver state. */
  private exportMenu(): string {
    const ws = this.ws;
    // File ▸ Export's rules (exports.ts)
    const on = exportsAllowed(ws.store.snapshot, animationOf(ws.player) !== null);
    const item = (k: string, label: string, tip: string, on: boolean): string =>
      `<button data-k="${k}" title="${tip}" ${on ? '' : 'disabled'}>${label}</button>`;
    return (
      '<div class="ph">This solution</div>' +
      item(
        'pieces',
        'Solution Pieces (STL)…',
        'Export each piece type used in the chosen solution as its own STL file, for 3D printing the pieces of this solution',
        // (not another tilt's assembly: it is no solution of the problem's)
        ws.selected !== null && ws.tiltTab === null,
      ) +
      '<hr><div class="ph">File ▸ Export</div>' +
      item(
        'scad',
        'Puzzlecad (OpenSCAD)…',
        'Export the shapes as a Puzzlecad file for OpenSCAD (brick and sliding puzzles)',
        on.scad,
      ) +
      item('image', 'Image…', 'Save the 3D view as a PNG image', on.image) +
      item('vector', 'Vector Image…', 'Save the 3D view as an SVG vector image', on.vector) +
      item('stl', 'STL…', 'Export shapes as STL files for 3D printing', on.stl) +
      item(
        'glb',
        'Solution Animation (GLB)…',
        'Save the shown solution’s disassembly as an animated GLB model',
        on.glb,
      )
    );
  }

  /** An analysis under way: its progress and Stop; else a Remove swaps comparison run as a job: its progress and Cancel. */
  renderAnalysis(): void {
    const ws = this.ws;
    const a = ws.record?.analysis ?? null;
    const el = byId('slvAna');
    const on = a?.active === true;
    // the problem's solutions compared as a job for Remove swaps: its progress and Cancel
    const sw = ws.swapsJob?.problem === ws.current ? ws.swapsJob : null;
    el.classList.toggle('show', on || sw !== null);
    el.dataset.active = on ? '1' : '0';
    el.dataset.swaps = sw === null ? '0' : '1';
    // a finished comparison's groups wait for their question (for the e2e tests)
    el.dataset.swapsDue = ws.swapsWaiting ? '1' : '0';
    if (!on && sw !== null) {
      const [what, pct] = swapsProgressText(sw.limit, sw.progress);
      setHtml(
        el,
        `<div class="t"><b>${esc(what)}</b><span id="slvAnaN">${pct}</span></div><div class="slv-prog"><div class="bar"><i style="width:${(sw.progress * 100).toFixed(1)}%"></i></div><button class="btn sm" data-a="stopSwaps" title="Stop comparing the solutions; nothing is removed">Cancel</button></div>`,
      );
      return;
    }
    if (!on) {
      setHtml(el, '');
      return;
    }
    const pct = a.total > 0 ? (a.done / a.total) * 100 : 0;
    setHtml(
      el,
      `<div class="t"><b>Analysing disassemblies</b><span id="slvAnaN">${String(a.done)} of ${String(a.total)} · ${String(a.separated)} taken apart</span></div><div class="slv-prog"><div class="bar"><i style="width:${pct.toFixed(1)}%"></i></div><button class="btn sm" data-a="stopAnalysis">Stop</button></div>`,
    );
  }

  // ---- the player (the mockup's renderSolverPlayer) ----

  /** The player's controls for the solution shown; none after a solve without Disassemble. */
  renderPlayer(): void {
    const ws = this.ws;
    const pl = ws.player;
    const el = byId('splayer');
    const head = (r = ''): string =>
      `<div class="ttlrow"><span class="ttl">Disassembly player</span>${r}</div>`;
    const row = pl.row;
    // a solve without Disassemble (Find Solutions) has nothing to play: no
    // player, unless an analysis kept the shown solution's disassembly
    const none = !ws.options.disassemble && row?.disassembly !== 'tree';
    el.hidden = none;
    if (none) {
      setHtml(el, '');
      return;
    }
    if (row === null) {
      const msg =
        (ws.pager?.total ?? 0) > 0
          ? 'Choose a solution in the list to play its disassembly.'
          : 'Nothing to play yet — run the solver to find assemblies.';
      setHtml(el, head() + `<div class="msg"><span>${msg}</span></div>`);
      return;
    }
    if (pl.tilt !== null) {
      setHtml(
        el,
        head() +
          `<div class="msg"><span>${esc(`An assembly ${atTilt(pl.tilt.down, pl.tilt.over)}, drawn on the board it was found on. Use this tilt sets the tray there.`)}</span></div>`,
      );
      return;
    }
    if (row.disassembly !== 'tree') {
      const insep = ws.inseparable(row.id);
      // Disassemble is on here (the player is hidden otherwise), so the
      // grid has a take-apart: Spheres and tilted trays never get this far
      const apart = canTakeApart(ws);
      const txt =
        ws.family !== 'brick'
          ? 'No path to the goal is stored for this start.'
          : insep
            ? 'This assembly cannot be taken apart.'
            : row.disassembly === 'summary'
              ? 'Only the level was kept for this solution — the moves were not stored.'
              : 'No disassembly stored.';
      setHtml(
        el,
        head() +
          `<div class="msg"><span>${txt}</span>${insep || !apart ? '' : `<button class="btn sm" data-a="analyse" ${ws.analysing || ws.running ? 'disabled' : ''} title="Work out how this assembly comes apart, and keep its disassembly">Analyse disassembly</button>`}</div>`,
      );
      return;
    }
    const steps = pl.ready ? pl.steps : (row.steps ?? 0);
    const t = Math.max(0, Math.min(pl.t, steps));
    const off = pl.ready ? '' : 'disabled';
    const html =
      head(`<span class="lbl">Move ${t.toFixed(1)} / ${String(steps)}</span>`) +
      `<div class="tr1"><button class="tb" data-t="start" title="Back to the assembled position" ${off}>${TRANSPORT.start}</button><button class="tb" data-t="back" title="One move back" ${off}>${TRANSPORT.back}</button><button class="tb pri" data-t="play" title="${pl.playing ? 'Pause' : 'Play the disassembly'}" ${off}>${pl.playing ? TRANSPORT.pause : TRANSPORT.play}</button><button class="tb" data-t="fwd" title="One move forward" ${off}>${TRANSPORT.fwd}</button><button class="tb" data-t="end" title="Fully disassembled" ${off}>${TRANSPORT.end}</button><span class="sp"></span><select id="slvSpeed" title="Playback speed">${(
        [
          [0.5, '0.5×'],
          [1, '1×'],
          [2, '2×'],
          [4, '4×'],
          [8, '8×'],
        ] as const
      )
        .map(
          ([v, s]) =>
            `<option value="${String(v)}" ${pl.speed === v ? 'selected' : ''}>${s}</option>`,
        )
        .join(
          '',
        )}</select></div><div class="tr2"><input type="range" id="slvMove" title="Drag to any point of the disassembly" min="0" max="${String(steps)}" step="0.05" value="${String(t)}" ${off}></div>`;
    // keep the seek bar being dragged and the focus (the mockup's svKeepFocus)
    const focused = document.activeElement?.id;
    setHtml(el, html);
    const bar = document.getElementById('slvMove') as HTMLInputElement | null;
    if (bar !== null && Math.abs(Number(bar.value) - t) > 1e-6) {
      bar.value = String(t);
    }
    if (focused !== undefined && focused !== '' && document.activeElement?.id !== focused) {
      document.getElementById(focused)?.focus({ preventScroll: true });
    }
  }

  // ---- the piece chips (the mockup's renderPcs) ----

  /** The chips of the solution's pieces. */
  renderChips(): void {
    const pl = this.ws.player;
    const focused = (document.activeElement as HTMLElement | null)?.dataset.p;
    // Full: "S2 - name" for a piece with a name; Compact: the label alone
    const compact = prefs.pieceCompact;
    const cb = byId('slvCompact');
    cb.textContent = compact ? 'Full' : 'Compact';
    cb.title = compact
      ? 'Show each piece’s name after its label, as “S2 - name”'
      : 'Show only each piece’s label, as “S2”';
    setHtml(
      byId('slvPcs'),
      pl.pieces
        .map((p) => {
          const m = pl.modes.get(p.piece) ?? 'solid';
          const full = p.name === '' ? p.label : `${p.label} - ${p.name}`;
          return `<div class="pvc ${m === 'wire' ? 'wire' : m === 'hidden' ? 'hid' : ''}" data-p="${String(p.piece)}" data-mode="${m}" style="--c:${hex(p.color)}" tabindex="0" role="button" title="${esc(full)} — ${m === 'wire' ? 'wireframe' : m}. Click, Space or Enter to cycle: solid → wireframe → hidden"><i class="sq"></i>${esc(compact ? p.label : full)}</div>`;
        })
        .join(''),
    );
    if (focused !== undefined) {
      this.focusChip(Number(focused));
    }
  }

  /** Puts the focus on a piece's chip. */
  focusChip(piece: number): void {
    document
      .querySelector<HTMLElement>(`#slvPcs .pvc[data-p="${String(piece)}"]`)
      ?.focus({ preventScroll: true });
  }

  /** ← and → on a chip: the focus to the one before or after. */
  moveChipFocus(from: HTMLElement, d: -1 | 1): void {
    const chips = [...byId('slvPcs').querySelectorAll<HTMLElement>('.pvc')];
    const i = chips.indexOf(from);
    chips[Math.max(0, Math.min(chips.length - 1, i + d))]?.focus();
  }

  // ---- the Manage menu's preview (the mockup's svPreview) ----

  private preview(k: string | null): void {
    const ws = this.ws;
    const sel = ws.selected;
    for (const r of document.querySelectorAll<HTMLElement>('#slvList .lrow[data-id]')) {
      const index = Number(r.dataset.index);
      const goes =
        k === 'at'
          ? r.dataset.id === sel?.id
          : k === 'before'
            ? sel !== null && index < sel.index
            : k === 'after'
              ? sel !== null && index > sel.index
              : k === 'nda'
                ? r.dataset.da === 'none'
                : k === 'all';
      r.classList.toggle('will-del', goes || this.marked?.has(r.dataset.id ?? '') === true);
    }
  }

  private manage(k: string): void {
    const ws = this.ws;
    const remove: Record<string, RemoveWhich> = {
      at: 'one',
      before: 'before',
      after: 'after',
      nda: 'withoutDisassembly',
      sw2: 'swaps2',
      sw3: 'swaps3',
      all: 'all',
    };
    const which = remove[k];
    if (which !== undefined) {
      ws.remove(which);
    } else if (k === 'ddc' || k === 'dda') {
      void ws.deleteDisassembly(k === 'ddc');
    } else if (k === 'adc') {
      void ws.analyse('one');
    } else if (k === 'ada') {
      void ws.analyse('all');
    } else if (k === 'adm') {
      void ws.analyse('missing');
    }
  }

  // ---- events (the mockup's svWire) ----

  private wire(): void {
    const ws = this.ws;
    byId('slvViewSeg').addEventListener('click', (e) => {
      const b = (e.target as Element).closest<HTMLElement>('button[data-v]');
      if (b !== null) {
        ws.view = b.dataset.v === 'slider' ? 'slider' : 'list';
        this.render();
      }
    });
    const sortClick = (e: Event): boolean => {
      const b = (e.target as Element).closest<HTMLButtonElement>('button[data-sort]');
      if (b === null || b.disabled) {
        return false;
      }
      ws.sort(b.dataset.sort as SortKey);
      return true;
    };
    byId('slvSort').addEventListener('click', sortClick);
    byId('slvTiltTabs').addEventListener('click', (e) => {
      const b = (e.target as Element).closest<HTMLElement>('[data-tilt]');
      const m = /^(\d+):(\d+)$/.exec(b?.dataset.tilt ?? '');
      if (b === null) {
        return;
      }
      ws.selectTilt(m === null ? null : { down: Number(m[1]), over: Number(m[2]) });
    });
    const sel = byId('slvSel');
    sel.addEventListener('click', (e) => {
      if (sortClick(e)) {
        return;
      }
      const t = e.target as Element;
      if (t.closest('[data-tryplaces]') !== null) {
        ws.tryPlacements();
        return;
      }
      const nb = t.closest<HTMLButtonElement>('.nb');
      if (nb !== null && !nb.disabled) {
        ws.select(ws.sel + Number(nb.dataset.n));
        return;
      }
      const row = t.closest<HTMLElement>('.lrow');
      if (row !== null) {
        ws.select(Number(row.dataset.i));
        document.getElementById('slvList')?.focus({ preventScroll: true });
      }
    });
    sel.addEventListener('dblclick', (e) => {
      const row = (e.target as Element).closest<HTMLElement>('.lrow');
      if (row !== null) {
        ws.select(Number(row.dataset.i));
        ws.player.playWhenReady();
      }
    });
    // scrubbing the slider: no rebuild of the slider
    sel.addEventListener('input', (e) => {
      const t = e.target as HTMLInputElement;
      if (t.id === 'slvSlider') {
        ws.select(Number(t.value) - 1);
      }
    });
    byId('slvAct').addEventListener('click', (e) => {
      const b = (e.target as Element).closest<HTMLButtonElement>('button[data-a]');
      if (b === null || b.disabled) {
        return;
      }
      if (b.dataset.a === 'export') {
        openPop(
          b,
          this.exportMenu(),
          (k) => {
            const row = ws.selected;
            if (k === 'pieces') {
              if (ws.current !== null && row !== null) {
                ws.exportStl?.(ws.current, row);
              }
              return;
            }
            ws.fileExport?.(k as FileExport);
          },
          true,
        );
        return;
      }
      if (b.dataset.a === 'useTilt') {
        void ws.useTilt();
        return;
      }
      if (b.dataset.a !== 'manage') {
        return;
      }
      this.menuOpen = true;
      openPop(
        b,
        manageMenu(canTakeApart(ws), ws.family === 'brick'),
        (k) => {
          this.menuOpen = false;
          this.preview(null);
          this.manage(k);
        },
        true,
      );
    });
    const pop = byId('pop');
    pop.addEventListener('mouseover', (e) => {
      if (this.menuOpen) {
        this.preview((e.target as Element).closest<HTMLElement>('[data-k]')?.dataset.k ?? null);
      }
    });
    pop.addEventListener('mouseleave', () => {
      if (this.menuOpen) {
        this.preview(null);
      }
    });
    document.addEventListener('mousedown', (e) => {
      const t = e.target as Element;
      if (this.menuOpen && t.closest('#pop') === null && t.closest('#slvAct') === null) {
        this.menuOpen = false;
        this.preview(null);
      }
    });
    byId('slvAna').addEventListener('click', (e) => {
      if ((e.target as Element).closest('[data-a="stopAnalysis"]') !== null) {
        void ws.stopAnalysis();
      } else if ((e.target as Element).closest('[data-a="stopSwaps"]') !== null) {
        void ws.stopSwaps();
      }
    });
    byId('slvPcs').addEventListener('click', (e) => {
      const c = (e.target as Element).closest<HTMLElement>('.pvc');
      if (c !== null) {
        ws.player.cycle(Number(c.dataset.p));
      }
    });
    byId('slvShowAll').addEventListener('click', () => {
      ws.player.showAll();
    });
    byId('slvCompact').addEventListener('click', () => {
      setPrefs({ pieceCompact: !prefs.pieceCompact });
    });
    onPrefs((changed) => {
      if (changed.includes('pieceCompact')) {
        this.renderChips();
      }
      // the list's rows take the density's and the font size's height
      if (changed.includes('density') || changed.includes('fontSize')) {
        this.render();
      }
    });
    const player = byId('splayer');
    // the buttons do not take the focus from the list or the slider (svWire's mousedown)
    player.addEventListener('mousedown', (e) => {
      const a = document.activeElement;
      if (
        (e.target as Element).closest('button[data-t]') !== null &&
        a?.closest('#slvList,#slvSlider') != null
      ) {
        e.preventDefault();
      }
    });
    player.addEventListener('click', (e) => {
      const t = e.target as Element;
      if (t.closest('[data-a="analyse"]') !== null) {
        void ws.analyse('one');
        return;
      }
      const b = t.closest<HTMLButtonElement>('button[data-t]');
      if (b === null || b.disabled) {
        return;
      }
      switch (b.dataset.t) {
        case 'play':
          ws.player.togglePlay();
          break;
        case 'start':
          ws.player.seek('start');
          break;
        case 'end':
          ws.player.seek('end');
          break;
        case 'back':
          ws.player.seek(-1);
          break;
        case 'fwd':
          ws.player.seek(1);
          break;
      }
    });
    player.addEventListener('input', (e) => {
      const t = e.target as HTMLInputElement;
      if (t.id === 'slvMove') {
        ws.player.scrub(Number(t.value));
      }
    });
    player.addEventListener('change', (e) => {
      const t = e.target as HTMLSelectElement;
      if (t.id === 'slvSpeed') {
        ws.player.speed = Number(t.value);
      }
    });
    // sticky focus: orbiting or clicking in the 3D view leaves the focus in the Solutions card
    byId('vp').addEventListener(
      'mousedown',
      (e) => {
        if (
          ws.store.snapshot === null ||
          document.querySelector('#stage[data-tab=solver]') === null
        ) {
          return;
        }
        const a = document.activeElement;
        if (
          a?.closest('#rightS') != null &&
          (e.target as Element).closest('input,select,textarea') === null
        ) {
          e.preventDefault();
        }
      },
      true,
    );
  }
}

function density(): string {
  return prefs.density.toLowerCase();
}
