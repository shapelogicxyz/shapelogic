// SPDX-License-Identifier: GPL-3.0-or-later
//
// The running searches in View ▸ Manage Cache and Autosave Files
// (docs/PLAN_FINISHED/SLIDE-PAUSE-KEEP-WORK-PLAN.md, F.2). Each window tells
// the runs of its sliding and stacking problems under way and the folders
// each uses (renderer/solver/cache-links.ts: at Solve, again while it runs,
// at its end), and the main process keeps them by window (`CacheRuns`),
// forgetting a window's as its page goes (the page that comes tells them
// again) and keeping a closed window's while its engine ends (that engine
// pauses them: `pausing`). Every listing also asks every window's engine
// which folders its running solves use (`askEngines`, after the folders
// were read: a folder a run made before then is named by its engine), so
// no folder a running solve uses is ever listed as idle or safe to delete,
// and nothing is said to be unused unless every engine answered. A
// listing merges the items a run writes into one item of the run
// (`withRuns`: state `solving`, named after the run's puzzle and problem,
// its numbers, the asking window's or another's, by the id
// `run:<window>/<problem>@<since>` from Solve on, with no files while its
// search has written none) and puts them first; the saved search a switch
// carried it on from (Kept, Deleted soon; during the switch the problem's
// saved searches beside its `.making` folder) stays an item of its own,
// held by the run (`heldBy`), after it. Abort and Delete
// (`abortAndDelete`) asks the window running that very run (its `since`)
// to abort it (its answer, or none within the engine's grace:
// `CacheRuns.ask`), then lists again and deletes what the abort left of
// the run's folders but the saved searches the abort kept, as the Solver's
// Abort keeps them, the engines asked once more just before the files go
// (cache-files.ts's deleteItem). A paused sliding search's half-built move
// (what a pause kept of the move it cut short) is asked of an engine
// (`HalfBuiltCache`: sliding.halfBuilt per folder, never read here), and
// Drop Half-Built Move (`dropHalfBuilt`) asks the engine to drop it, the
// search kept. Free of Electron, for the unit tests.

import { resolve } from 'node:path';

import type {
  CacheAbortOutcome,
  CacheDeleteResult,
  CacheDropResult,
  CacheHalfBuilt,
  CacheItem,
  CacheItemRun,
  CacheItemState,
  CacheRun,
} from '../engine/app-bridge.ts';
import { MAX_FILES, usesAny } from './cache-files.ts';
import type { InUse } from './cache-files.ts';
import { CLOSING, IN_USE, UNANSWERED } from './search-folders.ts';

/** A run as the main process keeps it: the window it runs in (its web contents' id). */
export interface WindowRun extends CacheRun {
  window: number;
}

/** The id of a run's item: its window, its problem and when its window first saw it (CacheRun.since). */
export const runId = (window: number, problem: string, since: number): string =>
  `run:${String(window)}/${problem}@${String(since)}`;

/** The window, problem and since a run's item id names, or null for another id. */
function runOfId(id: string): { window: number; problem: string; since: number } | null {
  const m = /^run:(\d+)\/(.+)@(\d+)$/.exec(id);
  return m?.[1] === undefined || m[2] === undefined || m[3] === undefined
    ? null
    : { window: Number(m[1]), problem: m[2], since: Number(m[3]) };
}

/**
 * What became of an abort asked of a window: its answer (CacheAbortOutcome),
 * none within the grace (`timeout`), or the window closed or its page went
 * before it answered (`lost`).
 */
export type AskOutcome = CacheAbortOutcome | 'timeout' | 'lost';

/** The runs a window told, as compared for a change: which runs, and their folders. */
const shapeOf = (runs: readonly CacheRun[]): string =>
  JSON.stringify(
    runs.map((r) => [r.problem, r.since, [...r.folders].sort()]).sort((a, b) => (a < b ? -1 : 1)),
  );

/** The runs each window told, the closed windows' runs still ending, and the abort requests waiting for a window's answer. */
export class CacheRuns {
  private readonly byWindow = new Map<number, readonly CacheRun[]>();
  private readonly closing = new Map<number, readonly CacheRun[]>();
  private next = 1;
  private readonly waiting = new Map<number, { window: number; done: (o: AskOutcome) => void }>();
  private readonly changed: () => void;

  /** `changed`: the runs told changed (a run began or ended, its folders): an open cache manager lists again. */
  constructor(changed: () => void = () => undefined) {
    this.changed = changed;
  }

  /** A window's runs under way, all of them (they replace what it told before). */
  tell(window: number, runs: readonly CacheRun[]): void {
    const before = shapeOf(this.byWindow.get(window) ?? []);
    if (runs.length === 0) {
      this.byWindow.delete(window);
    } else {
      this.byWindow.set(window, runs);
    }
    if (shapeOf(runs) !== before) {
      this.changed();
    }
  }

  /**
   * A window's page went (a reload, or a crash and its reload): its runs
   * are no longer told until the new page tells them, and an abort it was
   * asked is not answered.
   */
  forget(window: number): void {
    const had = this.byWindow.delete(window);
    for (const w of [...this.waiting.values()]) {
      if (w.window === window) {
        w.done('lost');
      }
    }
    if (had) {
      this.changed();
    }
  }

  /**
   * A window closed: its engine pauses its runs as it ends, so they are
   * kept as ending (`pausing`, their folders walked) until `ended`.
   */
  close(window: number): void {
    const runs = this.byWindow.get(window);
    this.forget(window);
    if (runs !== undefined) {
      this.closing.set(window, runs);
      this.changed();
    }
  }

  /** A closed window's engine has ended: its runs are over. */
  ended(window: number): void {
    if (this.closing.delete(window)) {
      this.changed();
    }
  }

  /** Every window's runs. */
  all(): WindowRun[] {
    return [...this.byWindow].flatMap(([window, runs]) => runs.map((r) => ({ ...r, window })));
  }

  /** The runs of closed windows whose engines are still ending. */
  ending(): WindowRun[] {
    return [...this.closing].flatMap(([window, runs]) => runs.map((r) => ({ ...r, window })));
  }

  /** The folders the runs use, those still ending too, resolved: what an update walks again. */
  folders(): Set<string> {
    return new Set(
      [...this.all(), ...this.ending()].flatMap((r) => r.folders.map((f) => resolve(f))),
    );
  }

  /** The run of a problem in a window, if it told one. */
  find(window: number, problem: string): WindowRun | undefined {
    const r = this.byWindow.get(window)?.find((x) => x.problem === problem);
    return r === undefined ? undefined : { ...r, window };
  }

  /**
   * Asks a window to abort a run (`post` sends the request with its token;
   * false when the window is gone): resolves with its answer, `timeout`
   * when none came within `graceMs`, `lost` when the window went first.
   */
  ask(window: number, post: (token: number) => boolean, graceMs: number): Promise<AskOutcome> {
    const token = this.next++;
    return new Promise((done) => {
      const timer = setTimeout(() => {
        this.waiting.delete(token);
        done('timeout');
      }, graceMs);
      this.waiting.set(token, {
        window,
        done: (outcome) => {
          clearTimeout(timer);
          this.waiting.delete(token);
          done(outcome);
        },
      });
      if (!post(token)) {
        this.waiting.get(token)?.done('lost');
      }
    });
  }

  /** A window's answer to an abort request (only the window asked is heard). */
  answer(window: number, token: number, outcome: CacheAbortOutcome): void {
    const w = this.waiting.get(token);
    if (w?.window === window) {
      w.done(outcome);
    }
  }
}

// ---- what the engines say their running solves use ----

/** A problem's run under way as its window's engine tells it (`askEngines`). */
export interface EngineRun {
  window: number;
  problem: string;
  /** The folders it uses (solve.searchFolders' searches in use) and their folders in offload folders: full paths. */
  folders: string[];
  /** The puzzle's file name as its engine has it; null for a puzzle never saved. */
  puzzle: string | null;
  problemName: string;
}

/**
 * What the engines said their running solves use as a listing or a delete
 * was made, or why that is not known: a closed window's engine still ends
 * (CLOSING), an engine did not answer (UNANSWERED).
 */
export type RunUse = { runs: readonly EngineRun[] } | { refused: string };

/** A RunUse as deleteItem's last check takes it: the folders in use, or the refusal. */
export function inUseOf(use: RunUse): InUse {
  return 'refused' in use ? use : { folders: use.runs.flatMap((r) => r.folders) };
}

/** What `askEngines` needs of a window's engine. */
export interface EngineAsk {
  /** The engine is up (another has no solve: a crashed one's process is gone, a restarted one has none). */
  running: boolean;
  /** document.get: whether a solve is active, the puzzle's file, the problems. */
  document(): Promise<{
    solving: boolean;
    path: string | null;
    problems: readonly { id: string; name: string; label: string }[];
  }>;
  /** solve.searchFolders' searches of a problem. */
  searchFolders(
    problem: string,
  ): Promise<readonly { folder: string; inUse: boolean; offloaded: readonly string[] }[]>;
}

const fileName = (path: string): string => path.split(/[\\/]/).pop() ?? path;

/**
 * Asks every window's engine which folders its running solves use (each
 * problem's searches in use and their offload folders, of every engine
 * with a solve active). It fails closed: while a closed window's engine
 * still ends (its solves pause and write folders no window tells), when a
 * window closes while it asks, and when an engine's answer fails, the
 * answer is a refusal, never "nothing in use".
 */
export async function askEngines(
  engines: () => ReadonlyMap<number, EngineAsk>,
  closing: () => number,
): Promise<RunUse> {
  if (closing() > 0) {
    return { refused: CLOSING };
  }
  const asked = [...engines()].filter(([, e]) => e.running);
  let found: EngineRun[][];
  try {
    found = await Promise.all(
      asked.map(async ([window, e]) => {
        const doc = await e.document();
        if (!doc.solving) {
          return [];
        }
        const each = await Promise.all(
          doc.problems.map(async (p): Promise<EngineRun[]> => {
            const searches = await e.searchFolders(p.id);
            const folders = searches
              .filter((x) => x.inUse)
              .flatMap((x) => [x.folder, ...x.offloaded]);
            return folders.length === 0
              ? []
              : [
                  {
                    window,
                    problem: p.id,
                    folders,
                    puzzle: doc.path === null ? null : fileName(doc.path),
                    problemName: p.name !== '' ? p.name : p.label,
                  },
                ];
          }),
        );
        return each.flat();
      }),
    );
  } catch {
    return { refused: UNANSWERED };
  }
  // read again after the answers: a window that closed meanwhile pauses its solves now
  const now = engines();
  if (closing() > 0 || asked.some(([window]) => !now.has(window))) {
    return { refused: CLOSING };
  }
  return { runs: found.flat() };
}

// ---- the items as a window sees them ----

/** The puzzle as a run's item names it: its file's name, or the name it is shown by. */
const puzzleOf = (r: CacheRun): string => (r.path !== null ? fileName(r.path) : r.name);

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

/** The items' files, bytes and times as one item's. */
function merged(
  used: readonly CacheItem[],
): Pick<CacheItem, 'bytes' | 'files' | 'moreFiles' | 'folders' | 'created' | 'modified'> {
  const files = used.flatMap((i) => i.files);
  return {
    bytes: used.reduce((n, i) => n + i.bytes, 0),
    files: files.slice(0, MAX_FILES),
    moreFiles: used.reduce((n, i) => n + i.moreFiles, 0) + Math.max(0, files.length - MAX_FILES),
    folders: used.flatMap((i) => i.folders),
    created: Math.min(...used.map((i) => i.created)),
    modified: Math.max(...used.map((i) => i.modified)),
  };
}

/**
 * A run's one item: the items whose folders it writes merged, named after
 * the run; its id the run's, so it stays the same from Solve on. With
 * none, it has no files yet (Starting).
 */
function runItem(r: WindowRun, asker: number, used: readonly CacheItem[]): CacheItem {
  const starting = used.length === 0;
  return {
    id: runId(r.window, r.problem, r.since),
    kind: r.kind,
    title: `${KIND_TITLE[r.kind]} of ${puzzleOf(r)}, ${r.problemName}`,
    about: runningAbout(r, asker, starting),
    puzzle: r.path,
    puzzleThere: used.some((i) => i.puzzleThere && i.puzzle === r.path),
    puzzleName: r.path === null ? r.name : null,
    problem: r.problemName,
    ...(starting
      ? { bytes: 0, files: [], moreFiles: 0, folders: [], created: r.since, modified: r.since }
      : merged(used)),
    state: 'solving',
    run: itemRun(r, asker, starting),
  };
}

/**
 * The item of a run an engine tells whose window has not told it (its
 * launch is under way, or its page is loading again): Solving now, but
 * without its buttons until its window tells it.
 */
function untoldItem(e: EngineRun, asker: number, used: readonly CacheItem[]): CacheItem {
  const kind = used[0]?.kind === 'stacking' ? 'stacking' : 'sliding';
  return {
    id: `inuse:${String(e.window)}/${e.problem}`,
    kind,
    title: `${KIND_TITLE[kind]} of ${e.puzzle ?? 'an unsaved puzzle'}, ${e.problemName}`,
    about: `A solve is running on this search${e.window === asker ? '' : ' in another window'}: its files are being written as it goes. Its window has not told this list about it yet (it is starting, or the window’s page is loading again), so it cannot be aborted from here for a moment; it can at the next update.`,
    puzzle: null,
    puzzleThere: false,
    puzzleName: null,
    problem: e.problemName,
    ...merged(used),
    state: 'solving',
    run: null,
  };
}

/** A run an engine tells, as the `heldBy` of what it holds (its window has not told it). */
const untoldRun = (e: EngineRun, asker: number): CacheItemRun => ({
  window: e.window,
  here: e.window === asker,
  problem: e.problem,
  puzzle: e.puzzle ?? 'an unsaved puzzle',
  problemName: e.problemName,
  starting: false,
  since: 0,
  usedMs: 0,
  moves: 0,
  doing: '',
});

/** A switch's `.making` folder (cache-files.ts's MAKING_NAME). */
const isMaking = (i: CacheItem): boolean =>
  i.state === 'cutShort' && i.folders.some((f) => /\.making[\\/]?$/.test(f));

/**
 * Of the items a run uses, those it holds without writing them: the saved
 * search a switch carried it on from (Kept, Deleted soon), told by their
 * state.bin signatures (cache-files.ts); while the switch is made (its
 * `.making` folder in use) the problem's saved searches, which keep every
 * level. Its Abort keeps them, the solve paused on them, as the Solver's
 * Abort does; a cut search (Being switched) the switch alone carries on is
 * the run's, which its Abort throws away.
 */
function held(item: CacheItem, used: readonly CacheItem[]): boolean {
  return (
    item.state === 'kept' ||
    item.state === 'goes' ||
    (item.state === 'paused' && used.some(isMaking))
  );
}

/** A held item: its run named, Kept while the switch is made, never deleted while that run goes on. */
function heldItem(item: CacheItem, run: CacheItemRun): CacheItem {
  const where = run.here ? 'in this window' : 'in another window';
  return {
    ...item,
    state: item.state === 'paused' ? 'kept' : item.state,
    about: `${item.about} The solve of ${run.puzzle}, ${run.problemName} running ${where} was carried on by a switch from the searches of its problem that keep every level: while it runs, its Abort goes back to them and its new search may delete them by itself, so this one is not deleted while it runs, nor by its Abort and Delete.`,
    heldBy: run,
  };
}

/** An item of a closed window's run, whose engine pauses it as it ends. */
const pausingItem = (item: CacheItem): CacheItem => ({
  ...item,
  state: 'pausing',
  about: `${item.about} Its window closed while its solve ran: that window’s engine is pausing the solve and saving its search now, so it cannot be deleted until that is done (moments, or a minute or so for a large search).`,
});

/** The states whose words say whether a running solve uses them (cache-files.ts says nothing of it). */
const UNUSED_SAID: ReadonlySet<CacheItemState> = new Set([
  'notSaved',
  'cutShort',
  'deleting',
  'leftover',
]);

/** An item no running solve uses, as far as the engines said: that said, or why it is not known. */
function withUse(item: CacheItem, use: RunUse): CacheItem {
  if (!UNUSED_SAID.has(item.state)) {
    return item;
  }
  const said =
    'refused' in use
      ? ' Whether a running solve uses it could not be asked as this list was made (a window that closed is still pausing its solves, or a window did not answer): Delete asks again first.'
      : ' No running solve uses it (every window’s engine was asked as this list was made): deleting it is safe.';
  return { ...item, about: item.about + said };
}

/**
 * The items as the window `asker` sees them: each run one item of the
 * items whose folders it writes (`solving`, named after the run, by the
 * run's id), the folders it uses being those its window told and those its
 * engine named (`use`); after it the items it holds (`heldBy`); the runs
 * first, the newest first, and those an engine tells whose window has not
 * yet after them; the items of a closed window's run `pausing`; then the
 * others in their order (the newest change first), those that may be
 * unused saying whether every engine said so.
 */
export function withRuns(
  items: readonly CacheItem[],
  runs: readonly WindowRun[],
  asker: number,
  use: RunUse = { runs: [] },
  ending: readonly WindowRun[] = [],
): CacheItem[] {
  const key = (window: number, problem: string): string => `${String(window)}/${problem}`;
  const named = new Map<string, EngineRun>(
    'refused' in use ? [] : use.runs.map((e) => [key(e.window, e.problem), e]),
  );
  const told = new Set(runs.map((r) => key(r.window, r.problem)));
  const foldersOf = new Map<WindowRun, string[]>(
    runs.map((r) => [r, [...r.folders, ...(named.get(key(r.window, r.problem))?.folders ?? [])]]),
  );
  const untold = [...named.values()].filter((e) => !told.has(key(e.window, e.problem)));
  const used = new Map<WindowRun, CacheItem[]>(runs.map((r) => [r, []]));
  const usedUntold = new Map<EngineRun, CacheItem[]>(untold.map((e) => [e, []]));
  const rest: CacheItem[] = [];
  for (const item of items) {
    if (item.kind === 'rescue') {
      rest.push(item);
      continue;
    }
    const r = runs.find((x) => usesAny(item.folders, foldersOf.get(x) ?? []));
    if (r !== undefined) {
      used.get(r)?.push(item);
      continue;
    }
    const e = untold.find((x) => usesAny(item.folders, x.folders));
    if (e !== undefined) {
      usedUntold.get(e)?.push(item);
      continue;
    }
    if (ending.some((x) => usesAny(item.folders, x.folders))) {
      rest.push(pausingItem(item));
      continue;
    }
    rest.push(withUse(item, use));
  }
  const running: { since: number; items: CacheItem[] }[] = [];
  for (const [r, its] of used) {
    const own = its.filter((i) => !held(i, its));
    const item = runItem(r, asker, own);
    const run = item.run ?? itemRun(r, asker, own.length === 0);
    running.push({
      since: r.since,
      items: [item, ...its.filter((i) => held(i, its)).map((i) => heldItem(i, run))],
    });
  }
  running.sort((a, b) => b.since - a.since);
  for (const [e, its] of usedUntold) {
    const own = its.filter((i) => !held(i, its));
    const kept = its.filter((i) => held(i, its)).map((i) => heldItem(i, untoldRun(e, asker)));
    running.push({
      since: 0,
      items: own.length === 0 ? kept : [untoldItem(e, asker, own), ...kept],
    });
  }
  return [...running.flatMap((x) => x.items), ...rest];
}

// ---- Abort and Delete ----

/** What Abort and Delete needs of the main process. */
export interface AbortDelete {
  /** The items now, marked with the runs (withRuns), for the window that asked. */
  list(): Promise<CacheItem[]>;
  /** Asks the run's window to abort that very run (its since): what became of it. */
  abort(run: CacheItemRun): Promise<AskOutcome>;
  /** Deletes an item by its id, the engines asked just before (cache-files.ts's deleteItem). */
  remove(id: string): Promise<CacheDeleteResult>;
  /** How long a run's end is waited for (ms): the engine's grace. */
  graceMs: number;
}

const GONE = 'It is not there any more: another window may have deleted it.';
const ENDED =
  'That solve is no longer running as it was listed (it ended, or a later solve of its problem began): nothing was aborted or deleted. What is there now is listed, and can be deleted from there.';

/** Why Abort and Delete deleted nothing, by what became of the abort it asked. */
function notAborted(run: CacheItemRun, outcome: AskOutcome, graceMs: number): string {
  const name = `${run.puzzle}, ${run.problemName}`;
  switch (outcome) {
    case 'gone':
      return `The solve of ${name} was no longer running as it was listed (it ended, or a later solve of its problem began): nothing was aborted or deleted. What is there now is listed, and can be deleted from there.`;
    case 'lost':
      return `The window running the solve of ${name} closed or reloaded before it answered, so nothing was deleted: what is there now is listed, and can be deleted from there.`;
    default:
      return `The solve of ${name} is being aborted in ${run.here ? 'this window' : 'its window'}, but had not ended within ${String(Math.round(graceMs / 1000))} seconds, so its files are kept for now. The abort deletes its search as it ends; whatever it leaves is listed here then, and can be deleted from there.`;
  }
}

/** The states of a saved search: what an abort that kept it (a switch's source, the solve paused on it) leaves. */
const SAVED: ReadonlySet<CacheItemState> = new Set(['paused', 'switching', 'kept', 'goes']);

/**
 * Abort and Delete: the item listed by this id (a run's id names that very
 * run: a later one of its problem is not it); its run aborted in its
 * window and its end waited for; then every item that holds one of its
 * folders now deleted (an aborted search's folders are grouped anew) but a
 * saved search the abort kept, as the Solver's Abort keeps it (the search
 * a switch carried the solve on from: the solve stays paused on it), and
 * never one a solve uses again. The items the run holds (`heldBy`) are not
 * its folders. A run that does not end within the grace leaves the files,
 * and the error says so. An item no run uses is deleted as Delete does.
 */
export async function abortAndDelete(id: string, h: AbortDelete): Promise<CacheDeleteResult> {
  const item = (await h.list()).find((i) => i.id === id);
  if (item === undefined) {
    return { ok: false, error: runOfId(id) === null ? GONE : ENDED };
  }
  const run = item.run;
  if (run === null) {
    return h.remove(id);
  }
  const outcome = await h.abort(run);
  if (outcome !== 'ended') {
    return { ok: false, error: notAborted(run, outcome, h.graceMs) };
  }
  let items = await h.list();
  const mine = (i: CacheItem): boolean => i.id === id || usesAny(i.folders, item.folders);
  if (items.some((i) => mine(i) && (i.state === 'solving' || i.state === 'pausing'))) {
    return { ok: false, error: IN_USE };
  }
  for (const left of items.filter((i) => mine(i) && !SAVED.has(i.state))) {
    const r = await h.remove(left.id);
    if (!r.ok) {
      return r;
    }
    items = r.items;
  }
  return { ok: true, items };
}

// ---- the half-built move of a paused search (SLIDE-PAUSE-KEEP-WORK-PLAN D.8) ----

/** Whether an item is a sliding search no running solve uses or holds: the one whose half-built move is asked for. */
export function halfBuiltAsked(i: CacheItem): boolean {
  return (
    i.kind === 'sliding' &&
    i.run === null &&
    i.heldBy === undefined &&
    i.state !== 'pausing' &&
    i.state !== 'deleting'
  );
}

/** A search's folder in the cache folder (slide-…): the folders sliding.halfBuilt takes. */
const isSearchFolder = (folder: string): boolean => fileName(folder).startsWith('slide-');

/**
 * The half-built moves of the paused sliding searches listed, asked of an
 * engine (sliding.halfBuilt, `ask`: the app never reads partial.bin), and
 * kept by folder while the item's size and last write are as they were,
 * so the update every few seconds asks again only what changed. A folder
 * the engine does not answer for (the ask fails: no engine running, a
 * window closing mid-call) shows none and is not kept: the next update
 * asks again (Audit D's M5).
 */
export class HalfBuiltCache {
  private kept = new Map<string, { stamp: string; h: CacheHalfBuilt | null }>();

  /** Forgets what was kept of these folders (a drop changed them). */
  forget(folders: readonly string[]): void {
    for (const f of folders) {
      this.kept.delete(resolve(f));
    }
  }

  /** The items with their half-built moves (`halfBuilt` set where there is one). */
  async with(
    items: readonly CacheItem[],
    ask: (folder: string) => Promise<CacheHalfBuilt | null>,
  ): Promise<CacheItem[]> {
    const next = new Map<string, { stamp: string; h: CacheHalfBuilt | null }>();
    const out = await Promise.all(
      items.map(async (i): Promise<CacheItem> => {
        if (!halfBuiltAsked(i)) {
          return i;
        }
        const stamp = `${String(i.modified)}/${String(i.bytes)}`;
        const found: CacheHalfBuilt[] = [];
        for (const folder of i.folders.filter(isSearchFolder)) {
          const key = resolve(folder);
          const was = this.kept.get(key);
          let h: CacheHalfBuilt | null | undefined;
          if (was?.stamp === stamp) {
            h = was.h;
          } else {
            // (undefined: not known, asked again next time)
            h = await ask(folder).catch(() => undefined);
          }
          if (h !== undefined) {
            next.set(key, { stamp, h });
          }
          if (h != null) {
            found.push(h);
          }
        }
        return found.length === 0 ? i : { ...i, halfBuilt: found };
      }),
    );
    this.kept = next;
    return out;
  }
}

/** What Drop Half-Built Move needs: the items listed, a folder's move dropped by an engine, the items listed again with those folders walked again. */
export interface DropHalfBuilt {
  list(): Promise<CacheItem[]>;
  /** sliding.dropHalfBuilt of a folder: what it freed (its errors thrown, an EngineError's errc kept). */
  drop(folder: string): Promise<number>;
  relist(folders: readonly string[]): Promise<CacheItem[]>;
}

/** Drop Half-Built Move refused while a solve runs: as the Solver says it (decision 0011). */
export const PAUSE_FIRST = 'Pause the solve first: its search is running.';

/**
 * Drop Half-Built Move of an item: each of its folders' half-built moves
 * dropped by an engine (sliding.dropHalfBuilt), the search kept, then the
 * items listed again, with what the engine freed (not the listed row's
 * bytes, which may be stale: Audit D's M10). Refused for an item a running
 * solve uses or holds, and where the engine refuses it (invalid_state: a
 * solve of that problem runs, in any window or engine): "Pause the solve
 * first".
 */
export async function dropHalfBuilt(id: string, h: DropHalfBuilt): Promise<CacheDropResult> {
  const item = (await h.list()).find((i) => i.id === id);
  if (item === undefined) {
    return { ok: false, error: GONE };
  }
  if (!halfBuiltAsked(item)) {
    return { ok: false, error: PAUSE_FIRST };
  }
  const folders = (item.halfBuilt ?? []).map((x) => x.folder);
  let freedBytes = 0;
  for (const folder of folders) {
    try {
      freedBytes += await h.drop(folder);
    } catch (e) {
      const errc = (e as { errc?: unknown }).errc;
      return {
        ok: false,
        error: errc === 'invalid_state' ? PAUSE_FIRST : e instanceof Error ? e.message : String(e),
      };
    }
  }
  return { ok: true, items: await h.relist(folders), freedBytes };
}
