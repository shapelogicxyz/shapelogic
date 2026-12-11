// SPDX-License-Identifier: GPL-3.0-or-later
//
// The running searches in View ▸ Manage Cache and Autosave Files
// (docs/PLAN_REVIEW/SLIDE-PAUSE-KEEP-WORK-PLAN.md, F.2). Each window tells
// the runs of its sliding and stacking problems under way and the folders
// each uses (renderer/solver/cache-links.ts: at Solve, every few seconds
// while it runs, at its end), and the main process keeps them by window
// (`CacheRuns`), forgetting a window's as it closes. A listing merges the
// items a run uses into one item of the run (`withRuns`: state `solving`,
// named after the run's puzzle and problem, its numbers, the asking
// window's or another's, by the id `run:<window>/<problem>` from Solve on,
// with no files while its search has written none) and puts them first.
// Abort and Delete (`abortAndDelete`) asks the window running the solve to
// abort it (its answer, or none within the engine's grace:
// `CacheRuns.ask`), then lists again and deletes every item holding one of
// its folders, the engines asked once more just before the files go
// (cache-files.ts's deleteItem). Free of Electron, for the unit tests.

import { resolve } from 'node:path';

import type { CacheDeleteResult, CacheItem, CacheItemRun, CacheRun } from '../engine/app-bridge.ts';
import { MAX_FILES, usesAny } from './cache-files.ts';
import { IN_USE } from './search-folders.ts';

/** A run as the main process keeps it: the window it runs in (its web contents' id). */
export interface WindowRun extends CacheRun {
  window: number;
}

/** The id of a run's item while none of its folders is on the disk. */
export const runId = (window: number, problem: string): string =>
  `run:${String(window)}/${problem}`;

/** The window and problem a run's item id names, or null for another id. */
function runOfId(id: string): { window: number; problem: string } | null {
  const m = /^run:(\d+)\/(.+)$/.exec(id);
  return m?.[1] === undefined || m[2] === undefined
    ? null
    : { window: Number(m[1]), problem: m[2] };
}

/** The runs each window told, and the abort requests waiting for a window's answer. */
export class CacheRuns {
  private readonly byWindow = new Map<number, readonly CacheRun[]>();
  private next = 1;
  private readonly waiting = new Map<number, { window: number; done: (ended: boolean) => void }>();

  /** A window's runs under way, all of them (they replace what it told before). */
  tell(window: number, runs: readonly CacheRun[]): void {
    if (runs.length === 0) {
      this.byWindow.delete(window);
    } else {
      this.byWindow.set(window, runs);
    }
  }

  /** A window closed: its runs are no longer told, and an abort it was asked waits no longer. */
  forget(window: number): void {
    this.byWindow.delete(window);
    for (const w of [...this.waiting.values()]) {
      if (w.window === window) {
        w.done(false);
      }
    }
  }

  /** Every window's runs. */
  all(): WindowRun[] {
    return [...this.byWindow].flatMap(([window, runs]) => runs.map((r) => ({ ...r, window })));
  }

  /** The folders the runs use, resolved. */
  folders(): Set<string> {
    return new Set(this.all().flatMap((r) => r.folders.map((f) => resolve(f))));
  }

  /** The run of a problem in a window, if it told one. */
  find(window: number, problem: string): WindowRun | undefined {
    const r = this.byWindow.get(window)?.find((x) => x.problem === problem);
    return r === undefined ? undefined : { ...r, window };
  }

  /**
   * Asks a window to abort a run (`post` sends the request with its token;
   * false when the window is gone): resolves with its answer, whether the
   * run has ended, or false when none came within `graceMs`.
   */
  ask(window: number, post: (token: number) => boolean, graceMs: number): Promise<boolean> {
    const token = this.next++;
    return new Promise((done) => {
      const timer = setTimeout(() => {
        this.waiting.delete(token);
        done(false);
      }, graceMs);
      this.waiting.set(token, {
        window,
        done: (ended) => {
          clearTimeout(timer);
          this.waiting.delete(token);
          done(ended);
        },
      });
      if (!post(token)) {
        this.waiting.get(token)?.done(false);
      }
    });
  }

  /** A window's answer to an abort request (only the window asked is heard). */
  answer(window: number, token: number, ended: boolean): void {
    const w = this.waiting.get(token);
    if (w?.window === window) {
      w.done(ended);
    }
  }
}

/** The puzzle as a run's item names it: its file's name, or the name it is shown by. */
const puzzleOf = (r: CacheRun): string =>
  r.path !== null ? (r.path.split(/[\\/]/).pop() ?? r.path) : r.name;

const KIND_TITLE: Readonly<Record<CacheRun['kind'], string>> = {
  sliding: 'Sliding solve',
  stacking: 'Stacking solve',
};

/** What the cache manager says of a run (the item's `run`), for the window that asked. */
function itemRun(r: WindowRun, asker: number, starting: boolean): CacheItemRun {
  return {
    window: r.window,
    here: r.window === asker,
    problem: r.problem,
    puzzle: puzzleOf(r),
    problemName: r.problemName,
    starting,
    since: r.since,
    usedMs: r.usedMs,
    moves: r.moves,
    doing: r.doing,
  };
}

/** What a running item is, for the window that asked (its first line is the plan's). */
function runningAbout(r: WindowRun, asker: number, starting: boolean): string {
  const kind = r.kind === 'stacking' ? 'stacking' : 'sliding';
  if (starting) {
    return `This ${kind} solve is running${r.window === asker ? '' : ' in another window'}, and its search has no files on the disk yet: its folder is made when the search first writes, and listed here then. Abort and Delete aborts the solve.`;
  }
  return r.window === asker
    ? `This search is running: its files are being written as it goes. Pause in the Solver keeps it, to be carried on later; Abort and Delete aborts the solve, then deletes its files.`
    : `This search is running in another window: its files are being written as it goes. Show Solve brings that window forward at its Solver, where Pause keeps the search to be carried on later; Abort and Delete aborts that solve, then deletes its files.`;
}

/**
 * A run's one item: the items whose folders it uses merged (while it runs
 * it holds every folder of its problem, a saved search it has not come to
 * yet too: decision 0035), named after the run; its id the run's, so it
 * stays the same from Solve on. With none, it has no files yet (Starting).
 */
function runItem(r: WindowRun, asker: number, used: readonly CacheItem[]): CacheItem {
  const starting = used.length === 0;
  const files = used.flatMap((i) => i.files);
  return {
    id: runId(r.window, r.problem),
    kind: r.kind,
    title: `${KIND_TITLE[r.kind]} of ${puzzleOf(r)}, ${r.problemName}`,
    about: runningAbout(r, asker, starting),
    bytes: used.reduce((n, i) => n + i.bytes, 0),
    puzzle: r.path,
    puzzleThere: used.some((i) => i.puzzleThere && i.puzzle === r.path),
    puzzleName: r.path === null ? r.name : null,
    problem: r.problemName,
    created: starting ? r.since : Math.min(...used.map((i) => i.created)),
    modified: starting ? r.since : Math.max(...used.map((i) => i.modified)),
    files: files.slice(0, MAX_FILES),
    moreFiles: used.reduce((n, i) => n + i.moreFiles, 0) + Math.max(0, files.length - MAX_FILES),
    folders: used.flatMap((i) => i.folders),
    state: 'solving',
    run: itemRun(r, asker, starting),
  };
}

/**
 * The items as the window `asker` sees them: each run one item, of the
 * items whose folders it uses (`solving`, named after the run, by the
 * run's id), first, the newest run first; then the others in their order
 * (the newest change first).
 */
export function withRuns(
  items: readonly CacheItem[],
  runs: readonly WindowRun[],
  asker: number,
): CacheItem[] {
  const used = new Map<WindowRun, CacheItem[]>(runs.map((r) => [r, []]));
  const rest: CacheItem[] = [];
  for (const item of items) {
    const r =
      item.kind === 'rescue' ? undefined : runs.find((x) => usesAny(item.folders, x.folders));
    if (r === undefined) {
      rest.push(item);
    } else {
      used.get(r)?.push(item);
    }
  }
  const running = [...used].map(([r, its]) => runItem(r, asker, its));
  running.sort((a, b) => (b.run?.since ?? 0) - (a.run?.since ?? 0));
  return [...running, ...rest];
}

/** What Abort and Delete needs of the main process. */
export interface AbortDelete {
  /** The items now, marked with the runs (withRuns), for the window that asked. */
  list(): Promise<CacheItem[]>;
  /** Asks the run's window to abort it: whether it ended within the grace. */
  abort(run: CacheItemRun): Promise<boolean>;
  /** Deletes an item by its id, the engines asked just before (cache-files.ts's deleteItem). */
  remove(id: string): Promise<CacheDeleteResult>;
  /** How long a run's end is waited for (ms): the engine's grace. */
  graceMs: number;
}

const GONE = 'It is not there any more: another window may have deleted it.';
const ENDED =
  'The solve ended meanwhile: what it left is listed now, and can be deleted from there.';

/**
 * Abort and Delete: the item listed by this id; the run that uses it
 * aborted in its window and its end waited for; then every item that
 * holds one of its folders now deleted (an aborted search's folders are
 * grouped anew: a switch's source kept, say), unless a solve uses it
 * again. A run that does not end within the grace leaves the files, and
 * the error says so.
 */
export async function abortAndDelete(id: string, h: AbortDelete): Promise<CacheDeleteResult> {
  const item = (await h.list()).find((i) => i.id === id);
  if (item === undefined) {
    return { ok: false, error: runOfId(id) === null ? GONE : ENDED };
  }
  if (item.run !== null) {
    const run = item.run;
    if (!(await h.abort(run))) {
      return {
        ok: false,
        error: `The solve of ${run.puzzle}, ${run.problemName} did not end within ${String(Math.round(h.graceMs / 1000))} seconds, so its files were left on the disk. Abort it in its window's Solver, then delete them here.`,
      };
    }
  }
  let items = await h.list();
  const mine = (i: CacheItem): boolean => i.id === id || usesAny(i.folders, item.folders);
  if (items.some((i) => mine(i) && i.run !== null)) {
    return { ok: false, error: IN_USE };
  }
  for (const left of items.filter(mine)) {
    const r = await h.remove(left.id);
    if (!r.ok) {
      return r;
    }
    items = r.items;
  }
  return { ok: true, items };
}
