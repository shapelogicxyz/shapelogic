// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words of the cache files (View ▸ Manage Cache and Autosave Files…,
// cache-files.ts, and the notice at the start, cache-notice.ts): a size,
// an item's kind, size and last change, and the notice's list and tip; the
// window's rows and details, every item's state in words (a running
// search's apart at a glance: docs/PLAN_FINISHED/SLIDE-PAUSE-KEEP-WORK-PLAN.md,
// F.2), its buttons and the question before a delete, a paused search's
// half-built move (D.8: its line under the size, Drop Half-Built Move and
// its question), which item stays
// selected as the list is updated, what is said when a run ends, and what
// a run does now (its window tells it, solver/cache-links.ts). Free of the
// DOM (its own escape, as log-rows.ts), so the unit tests drive it.

import type { SolveProgress } from '../../engine/api.generated.ts';
import type { CacheHalfBuilt, CacheItem, CacheItemState } from '../../engine/app-bridge.ts';
import { durationText } from '../solver/performance.ts';

/** Text as HTML: dom.ts's `esc`, which needs the DOM's types. */
const esc = (text: string): string =>
  text.replace(/[&<>"']/g, (c) => `&#${String(c.charCodeAt(0))};`);

/** A size in words: "1.2 GB". */
export function sizeText(bytes: number): string {
  const units = ['bytes', 'KB', 'MB', 'GB', 'TB'];
  let v = bytes;
  let u = 0;
  while (v >= 1000 && u < units.length - 1) {
    v /= 1000;
    u++;
  }
  if (u === 0) {
    return bytes === 1 ? '1 byte' : `${String(v)} bytes`;
  }
  return `${v < 10 ? v.toFixed(1) : String(Math.round(v))} ${units[u] ?? ''}`;
}

/** A time as the cache manager says it: the date and the minute, in the system's way. */
export const when = (ms: number): string =>
  new Date(ms).toLocaleString(undefined, { dateStyle: 'medium', timeStyle: 'short' });

/** What kind of thing an item is, as its row says it. */
const KIND: Readonly<Record<CacheItem['kind'], string>> = {
  sliding: 'Sliding solve',
  stacking: 'Stacking solve',
  rescue: 'Autosave',
  other: 'Leftover files',
};

/** An item's kind, size and last change, as its row says them: "Sliding solve · 1.2 GB · 20 Nov 2026, 14:39". */
export function itemMeta(item: CacheItem): string {
  return `${KIND[item.kind]} · ${sizeText(item.bytes)} · ${when(item.modified)}`;
}

/** The items the notice at the start names: all but the rescue copies (their offer is about them). */
export function noticeItems(items: readonly CacheItem[]): CacheItem[] {
  return items.filter((i) => i.kind !== 'rescue');
}

/** The items' bytes, in words. */
export function totalText(items: readonly CacheItem[]): string {
  return sizeText(items.reduce((n, i) => n + i.bytes, 0));
}

/** The notice's body: the items, their size in all, and where they are managed. */
export function noticeHtml(items: readonly CacheItem[]): string {
  const n = items.length;
  const rows = items
    .map(
      (i) =>
        `<li><span class="cn-t">${esc(i.title)}</span><span class="cn-m">${esc(itemMeta(i))}</span></li>`,
    )
    .join('');
  return (
    `<p>${n === 1 ? 'This item was' : `These ${String(n)} items were`} left in the cache folder by earlier sessions (${esc(totalText(items))} in all):</p>` +
    `<ul class="cn-list" aria-label="Cache and autosave files">${rows}</ul>` +
    `<p class="cn-err" role="alert" hidden></p>` +
    `<p class="cn-tip">Tip: These files can be managed using View ▸ Manage Cache and Autosave Files.</p>`
  );
}

// ---- the window: every item's state, the running searches ----

/**
 * Each state's badge and its tooltip: every item says what it is in, so a
 * line with no label never stands for "idle" (the compiler holds the table
 * to CacheItemState). Solving now is the accent badge with the activity
 * mark; the others are plain gray.
 */
export const STATE_WORDS: Readonly<Record<CacheItemState, { label: string; tip: string }>> = {
  solving: {
    label: 'Solving now',
    tip: 'A solve is running on this search now: its files are being written as it goes',
  },
  pausing: {
    label: 'Being paused',
    tip: 'Its window closed while its solve ran: the solve is being paused and its search saved',
  },
  paused: { label: 'Paused', tip: 'Continue in the Solver carries this search on where it was' },
  switching: {
    label: 'Being switched',
    tip: 'Free Disk and Continue cut this search: Continue carries the switch to keeping only the newest moves on',
  },
  kept: {
    label: 'Kept',
    tip: 'The search a switch was made from, kept as it was beside the search it made',
  },
  goes: {
    label: 'Deleted soon',
    tip: 'Deleted by itself once the search made from it has made its first moves',
  },
  notSaved: {
    label: 'Not saved',
    tip: 'Left by a solve that stopped without saving (a crash): it cannot be carried on',
  },
  cutShort: {
    label: 'Cut short',
    tip: 'An import or a switch that stopped part way: nothing uses it',
  },
  deleting: {
    label: 'Being deleted',
    tip: 'Its deletion stopped part way: nothing can carry it on',
  },
  leftover: { label: 'Leftover', tip: 'Nothing uses these files' },
  recovery: {
    label: 'Crash recovery',
    tip: 'Unsaved changes kept in case of a crash: offered when ShapeLogic starts again',
  },
};

/**
 * The key a running item keeps across updates (its folders may be grouped
 * anew): its window, problem and since (a later run of the problem, or of
 * another document's problem by the same id, is another).
 */
export const runKey = (item: CacheItem): string | null =>
  item.run === null
    ? null
    : `${String(item.run.window)}/${item.run.problem}@${String(item.run.since)}`;

/** The key of the run that holds an item (`heldBy`), as runKey says it; null for none. */
const heldKey = (item: CacheItem): string | null =>
  item.heldBy === undefined
    ? null
    : `${String(item.heldBy.window)}/${item.heldBy.problem}@${String(item.heldBy.since)}`;

/** The items a running item's run holds (a switch's source: Kept), of these. */
export function heldOf(item: CacheItem, items: readonly CacheItem[]): CacheItem[] {
  const key = runKey(item);
  return key === null ? [] : items.filter((i) => heldKey(i) === key);
}

/** How a running search's size changed since the update before. */
export type Growth = 'growing' | 'shrinking' | null;

/** What the window shows beside the items: the time now, and each running item's growth by its run key. */
export interface Shown {
  now: number;
  growth: ReadonlyMap<string, Growth>;
}

/** A running item's growth as shown. */
const growthOf = (item: CacheItem, shown: Shown): Growth =>
  shown.growth.get(runKey(item) ?? '') ?? null;

/**
 * How long ago a running search last wrote: "now" within 3 seconds, then
 * "5 s ago", "3 min ago", "2 h ago"; a day or more, the date.
 */
export function writtenText(ms: number, now: number): string {
  const ago = Math.max(0, now - ms);
  if (ago < 3000) {
    return 'now';
  }
  if (ago < 60_000) {
    return `${String(Math.floor(ago / 1000))} s ago`;
  }
  if (ago < 3_600_000) {
    return `${String(Math.floor(ago / 60_000))} min ago`;
  }
  if (ago < 86_400_000) {
    return `${String(Math.floor(ago / 3_600_000))} h ago`;
  }
  return when(ms);
}

/**
 * A running item's size in words: "1.2 GB, growing"; before its search
 * wrote a file, "Starting" until its window tells what it does, then "No
 * files yet" (a search held in memory so far).
 */
export function runSizeText(item: CacheItem, shown: Shown): string {
  if (item.run?.starting === true) {
    return item.run.doing === '' ? 'Starting' : 'No files yet';
  }
  const g = growthOf(item, shown);
  return `${sizeText(item.bytes)}${g === null ? '' : `, ${g}`}`;
}

/** The state's badge: Solving now with the activity mark (still under reduced motion), else plain. */
export function badgeHtml(item: CacheItem): string {
  const w = STATE_WORDS[item.state];
  if (item.state === 'solving') {
    return `<span class="cf-st run" title="${esc(w.tip)}"><i class="cf-spin" aria-hidden="true"></i>${esc(w.label)}</span>`;
  }
  return `<span class="cf-st" title="${esc(w.tip)}">${esc(w.label)}</span>`;
}

/**
 * A row's second line after its badge: a running search's window, size and
 * last write ("in another window · Sliding solve · 1.2 GB, growing ·
 * written 5 s ago"), else its kind, size and last change, and for a search
 * a running solve holds, that solve's.
 */
export function rowMeta(item: CacheItem, shown: Shown): string {
  const run = item.run;
  if (run === null) {
    const by = item.heldBy;
    return by === undefined
      ? itemMeta(item)
      : `${itemMeta(item)} · held by the solve running ${by.here ? 'in this window' : 'in another window'}`;
  }
  const where = run.here ? '' : 'in another window · ';
  if (run.starting) {
    return `${where}${KIND[item.kind]} · ${runSizeText(item, shown)}`;
  }
  return `${where}${KIND[item.kind]} · ${runSizeText(item, shown)} · written ${writtenText(item.modified, shown.now)}`;
}

/**
 * A row as its parts, so that an update changes a row in place (the
 * window's list keeps its elements: a click is never lost to a redraw):
 * its class, the attributes it carries (`data-bytes`: its size, for the
 * tests), its title, its state's badge and the rest of its second line.
 */
export interface RowParts {
  id: string;
  cls: string;
  attrs: Readonly<Record<string, string>>;
  title: string;
  badge: string;
  meta: string;
}

/** A row's parts. */
export function rowParts(item: CacheItem, selected: boolean, shown: Shown): RowParts {
  return {
    id: item.id,
    cls: `cf-row${item.state === 'solving' ? ' run' : ''}`,
    attrs: {
      'data-state': item.state,
      'data-bytes': String(item.bytes),
      'aria-selected': String(selected),
    },
    title: item.title,
    badge: badgeHtml(item),
    meta: rowMeta(item, shown),
  };
}

/** A row of the list: its title, then its state's badge and the rest. */
export function rowHtml(item: CacheItem, selected: boolean, shown: Shown): string {
  const p = rowParts(item, selected, shown);
  const attrs = Object.entries(p.attrs)
    .map(([k, v]) => ` ${k}="${esc(v)}"`)
    .join('');
  return `<div class="${p.cls}" role="option" id="cf-${esc(p.id)}" data-id="${esc(p.id)}"${attrs}><span class="cf-t">${esc(p.title)}</span><span class="cf-m"><span class="cf-b">${p.badge}</span> <span class="cf-mt">${esc(p.meta)}</span></span></div>`;
}

/** The list, or what it says when there is nothing. */
export function listHtml(
  items: readonly CacheItem[],
  selected: string | null,
  shown: Shown,
): string {
  if (items.length === 0) {
    return `<div class="cf-empty">Nothing here: no paused sliding or stacking solves, unfinished searches or crash recovery copies.</div>`;
  }
  return items.map((i) => rowHtml(i, i.id === selected, shown)).join('');
}

/** The line under the list: the items and their size in all. */
export function totalHtml(items: readonly CacheItem[]): string {
  if (items.length === 0) {
    return '';
  }
  const bytes = items.reduce((n, i) => n + i.bytes, 0);
  return `${items.length === 1 ? '1 item' : `${String(items.length)} items`}, ${esc(sizeText(bytes))} in all`;
}

/** A button of the details: what it does, its name and tip, and whether it is off. */
export interface DetailButton {
  act: 'open' | 'show' | 'delete' | 'dropHalf';
  label: string;
  tip: string;
  disabled: boolean;
}

/**
 * The details' buttons: a running search's Show Solve and Abort and
 * Delete…, so neither reads as a paused search's; a search a running solve
 * holds (a switch's source), Show Solve of that solve and Delete… off; a
 * search in use whose run is not told yet, or whose closed window's engine
 * pauses it, Delete… off; a search's Open (its puzzle file opened at the
 * Solver) and Delete…; Delete… alone otherwise.
 */
export function detailButtons(item: CacheItem): DetailButton[] {
  const by = item.heldBy;
  if (by !== undefined) {
    return [
      {
        act: 'show',
        label: 'Show Solve',
        tip: by.here
          ? 'Show the solve that holds this search in the Solver'
          : 'Bring the window running the solve that holds this search forward, at its Solver',
        disabled: false,
      },
      {
        act: 'delete',
        label: 'Delete…',
        tip: 'Its solve is running: pause or abort it first',
        disabled: true,
      },
    ];
  }
  if (item.run === null && (item.state === 'solving' || item.state === 'pausing')) {
    return [
      {
        act: 'delete',
        label: 'Delete…',
        tip:
          item.state === 'solving'
            ? 'A running solve writes these files: it can be aborted from here at the next update'
            : 'Its solve is being paused: it can be deleted once that is done',
        disabled: true,
      },
    ];
  }
  if (item.run !== null) {
    return [
      {
        act: 'show',
        label: 'Show Solve',
        tip: item.run.here
          ? 'Show this solve in the Solver'
          : 'Bring the window running this solve forward, at its Solver',
        disabled: false,
      },
      {
        act: 'delete',
        label: 'Abort and Delete…',
        tip: 'Abort the solve, then delete its files from the disk',
        disabled: false,
      },
    ];
  }
  const del: DetailButton = {
    act: 'delete',
    label: 'Delete…',
    tip: 'Delete these files from the disk',
    disabled: false,
  };
  if (item.kind !== 'sliding' && item.kind !== 'stacking') {
    return [del];
  }
  return [
    {
      act: 'open',
      label: 'Open',
      tip:
        item.puzzle !== null
          ? `Open ${item.puzzle} and show this search’s problem in the Solver`
          : item.puzzleName !== null
            ? 'Its puzzle was never saved to a file'
            : 'Its puzzle file is not known',
      disabled: item.puzzle === null,
    },
    del,
  ];
}

function buttonHtml(b: DetailButton): string {
  return `<button class="btn ${b.act === 'delete' || b.act === 'dropHalf' ? 'danger ' : ''}sm" data-act="${b.act}" title="${esc(b.tip)}"${b.disabled ? ' disabled' : ''}>${esc(b.label)}</button>`;
}

function puzzleHtml(item: CacheItem): string {
  if (item.puzzle !== null) {
    return `<code>${esc(item.puzzle)}</code>`;
  }
  if (item.puzzleName !== null) {
    return `${esc(item.puzzleName)} <span class="mute">(not saved to a file)</span>`;
  }
  return item.kind === 'other'
    ? '<span class="mute">None</span>'
    : '<span class="mute">Not known: made by a version of ShapeLogic before this one recorded it</span>';
}

/** The details' title: a running search's "Solving now: puzzle, problem", else the item's. */
export function detailTitle(item: CacheItem): string {
  return item.run === null
    ? item.title
    : `${STATE_WORDS.solving.label}: ${item.run.puzzle}, ${item.run.problemName}`;
}

/**
 * A paused search's half-built moves as the details' line under its size
 * says them: "Move 179’s work so far, kept by its pause: 23 GB of it".
 */
export function halfBuiltText(half: readonly CacheHalfBuilt[]): string {
  const bytes = half.reduce((a, h) => a + h.bytes, 0);
  const moves = half.map((h) => h.move.toLocaleString('en-US'));
  const which =
    moves.length === 1
      ? `Move ${moves[0] ?? ''}’s`
      : `Moves ${moves.slice(0, -1).join(', ')} and ${moves.at(-1) ?? ''}’s`;
  return `${which} work so far, kept by its pause: ${sizeText(bytes)} of it`;
}

/** Drop Half-Built Move: the paused search kept, the move made again at Continue. */
const DROP_HALF: DetailButton = {
  act: 'dropHalf',
  label: 'Drop Half-Built Move',
  tip: 'Delete the work the pause kept of the move it stopped in; the search is kept, and Continue makes that move again',
  disabled: false,
};

/** Drop Half-Built Move's question: what goes and what stays. */
export function dropHalfQuestion(item: CacheItem): { title: string; text: string } {
  const half = item.halfBuilt ?? [];
  const bytes = half.reduce((a, h) => a + h.bytes, 0);
  const moves = half.map((h) => `move ${h.move.toLocaleString('en-US')}`);
  const named = moves.length === 1 ? (moves[0] ?? '') : moves.join(' and ');
  return {
    title: 'Drop the Half-Built Move?',
    text: `The pause kept the work of ${named} done so far, ${sizeText(bytes)}, beside “${item.title}”. Dropping it deletes that work from the disk, which cannot be undone: the search is kept, and Continue makes ${named} again from its start.`,
  };
}

/**
 * Drop Half-Built Move's flash once it is done: what the engine freed
 * (sliding.dropHalfBuilt's freedBytes, not the listed row's bytes, which
 * may be stale), or that nothing was left to drop.
 */
export function droppedHalfFlash(title: string, freedBytes: number): string {
  return freedBytes > 0
    ? `Half-built move dropped: ${title} (${sizeText(freedBytes)} freed)`
    : `No half-built move was left to drop: ${title}`;
}

/** One row of the details' list, as a part. */
const row = (key: string, name: string, value: string): { key: string; html: string } => ({
  key,
  html: `<div class="cf-r" data-part="${key}"><dt>${name}</dt><dd>${value}</dd></div>`,
});

/**
 * The details of an item as parts (each an element with its `data-part`),
 * so that an update replaces only those that changed: the head (its title,
 * the state's badge, its buttons), what it is, then the rows (a running
 * search's move under way and time used first, its size growing and its
 * last write as "now" or "5 s ago").
 */
export function detailParts(
  item: CacheItem | undefined,
  shown: Shown,
): { key: string; html: string }[] {
  if (item === undefined) {
    return [
      {
        key: 'none',
        html: `<div class="cf-none" data-part="none">Select an item above to see its details.</div>`,
      },
    ];
  }
  const run = item.run;
  // a running search's title says Solving now beside the activity mark;
  // any other's state is its badge
  const title =
    run === null
      ? `<h4>${esc(detailTitle(item))}</h4>${badgeHtml(item)}`
      : `<h4 class="run"><i class="cf-spin" aria-hidden="true"></i>${esc(detailTitle(item))}</h4>`;
  const parts = [
    {
      key: 'head',
      html: `<div class="cf-head" data-part="head">${title}${detailButtons(item).map(buttonHtml).join('')}</div>`,
    },
    { key: 'about', html: `<p class="cf-about" data-part="about">${esc(item.about)}</p>` },
  ];
  const rows: { key: string; html: string }[] = [];
  if (run !== null) {
    rows.push(
      row(
        'now',
        'Now',
        esc(run.doing !== '' ? capitalized(run.doing) : run.starting ? 'Starting' : 'Searching'),
      ),
    );
    if (run.usedMs > 0) {
      rows.push(row('used', 'Time used', esc(durationText(run.usedMs))));
    }
  }
  const bytes =
    item.bytes >= 1000 ? ` <span class="mute">(${item.bytes.toLocaleString()} bytes)</span>` : '';
  rows.push(
    row(
      'size',
      'Disk space',
      run?.starting === true
        ? '<span class="mute">None yet: its search’s folder is made when it first writes</span>'
        : `${esc(run === null ? sizeText(item.bytes) : runSizeText(item, shown))}${bytes}`,
    ),
  );
  const half = item.halfBuilt ?? [];
  if (run === null && half.length > 0) {
    rows.push(
      row('half', 'Half-built move', `${esc(halfBuiltText(half))} ${buttonHtml(DROP_HALF)}`),
    );
  }
  rows.push(row('puzzle', 'Puzzle file', puzzleHtml(item)));
  if (item.kind === 'sliding' || item.kind === 'stacking') {
    rows.push(
      row(
        'problem',
        'Problem',
        item.problem === null ? '<span class="mute">Not known</span>' : esc(item.problem),
      ),
    );
  }
  if (run?.starting !== true) {
    rows.push(row('created', 'Created', esc(when(item.created))));
    rows.push(
      row(
        'modified',
        'Last modified',
        esc(run === null ? when(item.modified) : writtenText(item.modified, shown.now)),
      ),
    );
    const n = item.files.length + item.moreFiles;
    const files =
      item.files.map((f) => `<div>${esc(f)}</div>`).join('') +
      (item.moreFiles > 0
        ? `<div class="mute">and ${String(item.moreFiles)} more in the same folders</div>`
        : '');
    rows.push(
      row(
        'files',
        n === 1 ? 'File' : `Files (${n.toLocaleString()})`,
        `<div class="cf-files">${files}</div>`,
      ),
    );
  }
  return [...parts, ...rows];
}

/** The details as one piece of HTML (the list's rows in their `dl`). */
export function detailHtml(item: CacheItem | undefined, shown: Shown): string {
  const parts = detailParts(item, shown);
  const top = parts.filter((p) => p.key === 'head' || p.key === 'about' || p.key === 'none');
  const rows = parts.filter((p) => !top.includes(p));
  return (
    top.map((p) => p.html).join('') +
    (rows.length === 0 ? '' : `<dl class="cf-dl">${rows.map((p) => p.html).join('')}</dl>`)
  );
}

const capitalized = (s: string): string => s.charAt(0).toUpperCase() + s.slice(1);

/** The question before a delete: its dialog's id, title, words and the button that deletes. */
export interface DeleteQuestion {
  id: string;
  title: string;
  text: string;
  confirm: string;
}

/**
 * The question Delete… asks: of a running search, that deleting it aborts
 * that solve (in this window or another) and what is lost (Abort and
 * Delete, Cancel the default), and of the searches it holds (`held`: a
 * switch's source), that they stay, the solve paused on them, as the
 * Solver's Abort leaves it; else what is deleted.
 */
export function deleteQuestion(item: CacheItem, held: readonly CacheItem[] = []): DeleteQuestion {
  const run = item.run;
  if (run === null) {
    const n = item.files.length + item.moreFiles;
    return {
      id: 'cacheFilesDelete',
      title: 'Delete from the disk?',
      text: `${item.title}\n\n${n === 1 ? 'Its file' : `Its ${n.toLocaleString()} files`} (${sizeText(item.bytes)}) will be deleted. This cannot be undone.`,
      confirm: 'Delete',
    };
  }
  const where = run.here ? 'in this window' : 'in another window';
  const kept = heldOf(item, held);
  const work = run.usedMs > 0 ? `, ${durationText(run.usedMs)} of work,` : '';
  const lost =
    kept.length > 0
      ? 'The search its switch made so far is lost.'
      : item.kind === 'stacking'
        ? `Its search so far${work} is lost.`
        : run.moves > 0
          ? `Its ${String(run.moves)} moves so far${work} are lost.`
          : `Its moves so far${work} are lost.`;
  const files = run.starting
    ? 'It has no files yet.'
    : `Its files (${sizeText(item.bytes)}) are deleted once the solve has stopped.`;
  const keeps =
    kept.length === 0
      ? ''
      : ` The search it was carried on from (${sizeText(kept.reduce((n, i) => n + i.bytes, 0))}) stays, and the solve stays paused on it, as Abort in the Solver leaves it: Continue carries it on.`;
  return {
    id: 'cacheFilesAbort',
    title: 'Abort the solve and delete its search?',
    text: `Deleting this search aborts the solve of ${run.puzzle}, ${run.problemName} running ${where}. ${lost} ${files}${keeps} This cannot be undone.`,
    confirm: 'Abort and Delete',
  };
}

/** The folders two items share (a running search's folders are grouped anew as it saves itself). */
const shared = (a: CacheItem, b: CacheItem): number =>
  a.folders.filter((f) => b.folders.includes(f)).length;

/**
 * Which item stays selected when the list is updated: the same id; else
 * the one holding most of its folders; else the one of the same run; else
 * the first. Null when the list is empty.
 */
export function followSelection(
  prev: CacheItem | undefined,
  items: readonly CacheItem[],
): string | null {
  if (prev !== undefined) {
    if (items.some((i) => i.id === prev.id)) {
      return prev.id;
    }
    let best: CacheItem | undefined;
    let most = 0;
    for (const i of items) {
      const n = shared(prev, i);
      if (n > most) {
        most = n;
        best = i;
      }
    }
    const key = runKey(prev);
    best ??= key === null ? undefined : items.find((i) => runKey(i) === key);
    if (best !== undefined) {
      return best.id;
    }
  }
  return items[0]?.id ?? null;
}

/**
 * What the window's status line says when a run it showed has ended: its
 * search paused (kept for Continue), left unsaved, or gone (the solve
 * finished, or was aborted). `now`: the item that holds its folders now.
 */
export function endedNote(was: CacheItem, now: CacheItem | undefined): string {
  const run = was.run;
  const name =
    run === null
      ? was.title
      : `${run.puzzle}${run.problemName === '' ? '' : `, ${run.problemName}`}`;
  if (now === undefined || run?.starting === true) {
    return `The solve of ${name} ended: no search of it is left on the disk.`;
  }
  switch (now.state) {
    case 'paused':
    case 'switching':
    case 'kept':
      return `The solve of ${name} paused: its search is kept, and Continue carries it on.`;
    case 'notSaved':
      return `The solve of ${name} stopped without saving its search.`;
    default:
      return `The solve of ${name} ended.`;
  }
}

/**
 * What a run does now, in words, from its last progress (its window sends
 * it with the run): "move 179, 42% expanded", "move 179 made, saving",
 * "taking up its saved search", "pausing"; '' when nothing is told yet.
 */
export function runDoing(g: SolveProgress | null): string {
  if (g === null) {
    return '';
  }
  if (g.stage === 'stopping') {
    return g.stopKind === 'abort' ? 'aborting' : 'pausing: saving its search';
  }
  if (g.slidePickingUp) {
    return 'taking up its saved search';
  }
  const m = g.slideMove;
  const phase = g.slidePhase?.part ?? null;
  if (m !== null) {
    if (m.made) {
      const doing =
        phase === 'saving'
          ? ', saving'
          : phase === 'writing'
            ? ', writing to the disk'
            : phase === 'offloading'
              ? ', moving older moves to the offload folder'
              : '';
      return `move ${String(m.level)} made${doing}`;
    }
    const part = m.parts > 1 ? ` (part ${String(m.part)} of ${String(m.parts)})` : '';
    if (phase === 'visited') {
      return `move ${String(m.level)}, expanded, waiting for its merge${part}`;
    }
    if (phase === 'goal') {
      return `move ${String(m.level)}, reaching the goal`;
    }
    if (m.total > 0 && phase !== 'merging') {
      const pct = Math.floor((m.done / m.total) * 100);
      return `move ${String(m.level)}, ${String(pct)}% expanded${part}`;
    }
    return phase === 'merging'
      ? `move ${String(m.level)}, merging${part}`
      : `move ${String(m.level)}`;
  }
  if (g.searchDepth > 0) {
    return `${String(g.searchDepth)} moves deep`;
  }
  return g.stage === 'prepare' || g.stage === 'reduce' ? 'preparing' : '';
}
