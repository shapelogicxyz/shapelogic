// SPDX-License-Identifier: GPL-3.0-or-later
//
// View ▸ Manage Cache and Autosave Files: what the cache folder
// (cache-folder.ts) and the rescue copy (rescue.ts) hold, as items a
// person would name rather than files. A sliding search's folders are
// `slide-<key>` and a stacking search's `<key>`, keyed by the problem's
// contents, so nothing in them says which puzzle they came from: each
// window tells it (`CacheLinks.record`) when a run of a sliding or
// stacking problem ends or a document opens, from the engine's
// solve.searchFolders, and the links are kept in the app's data folder
// (`cache-links.json`, by folder name, so a move of the cache folder
// keeps them). The folders of one problem's starts are one item; a folder
// without its `state.bin` is a search that never saved (a crash, or one
// running). What else ShapeLogic leaves there is named too: a sliding
// search of version 1.5 or earlier (`search-<key>`, never saved), and a
// paused solve's import that stopped part way (`<folder>.import`), and a
// switch to newest moves only from a search that kept every level that
// stopped part way (`<folder>.making`). The search a switch was made from,
// kept beside the search it made (keeping only the newest moves, or as the
// relaxed puzzle), is an item of its own, so that it can be deleted alone
// (told by the signatures of their `state.bin`), said to be deleted by
// itself once the new search has made its first moves while the new
// search's state names it so (stage 6b of docs/SLIDE-RELAXED-SWITCH-PLAN.md);
// a folder whose deletion so was cut short (its `state.deleting`) is named
// as such. A search cut by Free Disk and Continue (BTSLSV10: docs/
// PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, item 2) is the problem's search, "being
// switched": only the switch carries it on. The
// solves' lock files are not listed (decision 0035: a solve removes those
// nobody holds; only the system knows which are held), nor the files the
// system's file browser writes, nor macOS's AppleDouble files (`._<name>`,
// what a FAT or network drive kept of a file's attributes, copied along
// when a search came back from one): each goes with the item of its file,
// and one whose file is gone is deleted at a start. Anything else in the
// two folders is one other item. Each
// rescue copy (one per window, rescue.ts) and its record are one item,
// named from the record. A sliding search's folder in an offload folder
// (offload-folder.ts, decision 0050: the levels it moved there, named as
// its folder in the cache folder) is part of that search's item, its files
// listed and deleted with it, an unfinished copy there (`.partial`) said;
// one whose search is gone is an item of its own.
//
// Every item says what state it is in (`state`, in words in the
// renderer's cache-text.ts), so that none stands for "idle" by having no
// label; cache-runs.ts marks those a running solve uses (`solving`).
//
// An item is deleted by its id, which the renderer has from the list:
// the folders are listed again and the item found by it, so a path the
// renderer names is never deleted. An item a running solve uses is refused
// (its search writes the folders, or may read or delete them), asked of
// the engines just before its files go (`InUse`); the others are deleted
// while solves run. A search's folders are renamed first, each to a name
// no search takes up (search-folders.ts's `deletingName`), then deleted:
// a solve started meanwhile never reads a half-deleted search, and a
// deletion cut short leaves folders so named, listed as being deleted and
// finished by the next start's sweep. The words of an item never say that
// nothing uses it: cache-runs.ts adds that once every engine was asked. At
// each start the files that are no search ShapeLogic can carry on, not
// changed in a week, are deleted, unasked (`sweepOther`); the lock files
// are left. The walks of the folders are kept between listings
// (`WalkCache`), so the update the cache manager asks for while it is open
// walks again only what running solves write and what changed lately.
// Free of Electron (the folders are given), so the unit tests run it in a
// temporary directory.

import { randomBytes } from 'node:crypto';
import { lstat, readdir, readFile, rename, rm } from 'node:fs/promises';
import { basename, dirname, join, resolve } from 'node:path';

import { rescueInfoOf } from '../engine/app-bridge.ts';
import type { CacheItem, CacheItemKind, CacheItemState, CacheLink } from '../engine/app-bridge.ts';
import type { CacheFolders } from './cache-folder.ts';
import { isTempOf, replaceFile } from './replace-file.ts';
import {
  deletingName,
  deletingOf,
  errorCode,
  IN_USE,
  isAppleDouble,
  isAppleDoubleName,
  isLockFile,
  joinWalks,
  KEPT_IN_USE,
  SEARCH_NAME,
  walk,
} from './search-folders.ts';
import type { Walked } from './search-folders.ts';

/** The most files an item lists. */
export const MAX_FILES = 1000;

/** A sliding search's folder of version 1.5 and earlier, which never saved its search. */
const OLDER_SLIDE_NAME = /^search-[0-9a-f]{16}$/;

/** The folder a paused solve's import unpacks into first (io/paused_solve.cpp), by kind. */
const IMPORT_NAME: Readonly<Record<'sliding' | 'stacking', RegExp>> = {
  sliding: /^(slide-[0-9a-f]{16})\.import$/,
  stacking: /^([0-9a-f]{16})\.import$/,
};

/**
 * The folder a paused sliding search that kept every level is switched into
 * to keep only its newest moves (core/shapelogic/solve/slide_saved.cpp,
 * convertToWindow), under the new search's name, until all its levels are in.
 */
const MAKING_NAME = /^(slide-[0-9a-f]{16})\.making$/;

/**
 * The signatures of a sliding search's state.bin (slide_saved.cpp) that
 * keep only the newest moves: a window of levels (BTSLSV07 with some of its levels in
 * the offload folder, decision 0054; BTSLSV08 carried on as the relaxed
 * puzzle's from a search that kept every level, or any window that still
 * has that search to delete: docs/SLIDE-RELAXED-SWITCH-PLAN.md), and the
 * meeting of its two ends (BTSLSV06; BTSLSV04 as builds before its halves
 * were searched on the board wrote it; BTSLSV09 of such a search).
 */
const MEETING_STATES = new Set(['BTSLSV04', 'BTSLSV06', 'BTSLSV09']);
const WINDOW_STATES = new Set(['BTSLSV03', 'BTSLSV07', 'BTSLSV08', ...MEETING_STATES]);

/** The states that can name a saved search still to be deleted (slide_saved.cpp's putSource). */
const SOURCE_STATES = new Set(['BTSLSV08', 'BTSLSV09']);

/** A search that kept every level cut by Free Disk and Continue (kStateMagicCut): only the switch carries it on. */
const CUT_STATE = 'BTSLSV10';

/**
 * The saved search a BTSLSV08 or BTSLSV09 state names as still to be
 * deleted, by its folder's name; null for none. The record is the last
 * thing in the state: a byte of 1, the search's key (its folder is
 * `slide-` and the key in sixteen hex digits), its ends' depths (two
 * 32-bit) and what it had visited (64-bit); once its deletion is begun a
 * byte of 2, and after those the bytes the deletion frees (64-bit); for a
 * saved search with a window (the later relaxed switch's) a byte of 3, or
 * of 4 once begun, with its window (32-bit) after what it had visited. All in
 * the machine's order: little endian on every platform ShapeLogic builds
 * for. Read from its end, it is taken for one only when its key is that
 * of a folder beside it (`folders`), so a state without one is never read
 * as naming one.
 */
export function sourceNamed(state: Uint8Array, folders: readonly string[]): string | null {
  for (const [flag, size] of [
    [1, 25],
    [2, 33],
    [3, 29],
    [4, 37],
  ] as const) {
    if (state.length < 8 + size) {
      continue;
    }
    const at = state.length - size;
    if (state[at] !== flag) {
      continue;
    }
    const view = new DataView(state.buffer, state.byteOffset + at + 1, 8);
    const key = view.getBigUint64(0, true).toString(16).padStart(16, '0');
    const name = `slide-${key}`;
    if (folders.includes(name)) {
      return name;
    }
  }
  return null;
}

/** The files a system's file browser leaves in a folder it showed. */
const SYSTEM_NAME = /^(\.DS_Store|Thumbs\.db|desktop\.ini)$/i;

/**
 * Whether a name in a search folder is left out of the list and the sweep:
 * every lock file (isLockFile; a lock another solve holds must stay), and
 * what a file browser leaves.
 */
const unlisted = (name: string): boolean => isLockFile(name) || SYSTEM_NAME.test(name);

/** What a window told of a search folder. */
export interface LinkRecord {
  /** The puzzle's file, or null for a puzzle without one. */
  path: string | null;
  name: string;
  problem: string;
  /** When it was told (ms since 1970). */
  time: number;
}

const isLinkRecord = (v: unknown): v is LinkRecord => {
  if (typeof v !== 'object' || v === null) {
    return false;
  }
  const r = v as Record<string, unknown>;
  return (
    (r.path === null || typeof r.path === 'string') &&
    typeof r.name === 'string' &&
    typeof r.problem === 'string' &&
    typeof r.time === 'number'
  );
};

/** The links of search folders to their puzzles, by `<kind>/<folder name>`. */
export class CacheLinks {
  private readonly file: string;
  private links: Map<string, LinkRecord> | null = null;
  /** The writes, one after the other. */
  private chain: Promise<void> = Promise.resolve();

  constructor(dir: string) {
    this.file = join(dir, 'cache-links.json');
  }

  private async load(): Promise<Map<string, LinkRecord>> {
    if (this.links !== null) {
      return this.links;
    }
    const links = new Map<string, LinkRecord>();
    try {
      const v: unknown = JSON.parse(await readFile(this.file, 'utf8'));
      const all = (v as { links?: unknown } | null)?.links;
      if (typeof all === 'object' && all !== null) {
        for (const [k, r] of Object.entries(all)) {
          if (isLinkRecord(r)) {
            links.set(k, r);
          }
        }
      }
    } catch {
      // none yet, or not ours: no links
    }
    this.links ??= links;
    return this.links;
  }

  private save(): Promise<void> {
    const links = this.links;
    if (links === null) {
      return this.chain;
    }
    this.chain = this.chain.then(async () => {
      try {
        await replaceFile(
          this.file,
          JSON.stringify({ version: 1, links: Object.fromEntries(links) }),
        );
      } catch {
        // the links only name the items: without them they are "not known"
      }
    });
    return this.chain;
  }

  /** The link of one folder, or undefined. */
  async get(kind: CacheItemKind, name: string): Promise<LinkRecord | undefined> {
    return (await this.load()).get(`${kind}/${name}`);
  }

  /**
   * A window's link (its folders full paths, as solve.searchFolders gave
   * them): only folders directly in the folders in use, by the engine's
   * names, are kept. `path` was checked by the caller (a file the window
   * was handed, else null).
   */
  async record(link: CacheLink, f: CacheFolders, now = Date.now()): Promise<void> {
    const links = await this.load();
    let changed = false;
    for (const folder of link.folders) {
      const kind = kindOf(folder, f);
      if (kind === null) {
        continue;
      }
      links.set(`${kind}/${basename(folder)}`, {
        path: link.path,
        name: link.name,
        problem: link.problem,
        time: now,
      });
      changed = true;
    }
    if (changed) {
      await this.save();
    }
  }

  /** Keeps only the links of these folders (`<kind>/<name>`): the others' folders are gone. */
  async keep(present: ReadonlySet<string>): Promise<void> {
    const links = await this.load();
    let changed = false;
    for (const k of [...links.keys()]) {
      if (!present.has(k)) {
        links.delete(k);
        changed = true;
      }
    }
    if (changed) {
      await this.save();
    }
  }
}

/** Whether a folder is a search's in the folders in use: its kind, or null. */
export function kindOf(folder: string, f: CacheFolders): 'sliding' | 'stacking' | null {
  const parent = resolve(dirname(folder));
  const name = basename(folder);
  if (f.slide !== '' && parent === resolve(f.slide) && SEARCH_NAME.sliding.test(name)) {
    return 'sliding';
  }
  if (f.panex !== '' && parent === resolve(f.panex) && SEARCH_NAME.stacking.test(name)) {
    return 'stacking';
  }
  return null;
}

const exists = (p: string): Promise<boolean> =>
  lstat(p).then(
    () => true,
    () => false,
  );

/** What an item is made of before it is named: the paths it deletes. */
interface Group {
  kind: CacheItemKind;
  roots: string[];
  /** Saved (a search with its state.bin; always for the rescue copy). */
  saved: boolean;
  link: LinkRecord | null;
  /**
   * A search's leftover ShapeLogic knows: an older version's search, an
   * import cut short, a switch to newest moves only cut short, moved levels
   * whose search is gone, a deletion by the search carried on from it cut
   * short (`deleting`), and a deletion here cut short (`removing`: folders
   * renamed by `deletingName`).
   */
  leftover?: 'older' | 'import' | 'making' | 'offloaded' | 'deleting' | 'removing';
  /** Its folders in offload folders (decision 0050): deleted with it, listed by name in its id. */
  offloaded?: string[];
  /**
   * A sliding problem's saved searches, told apart once a switch carried it
   * on: the search it made (`newest`, keeping only the newest moves), and
   * the search it was made from (`kept`), each an item of its own.
   */
  mode?: 'newest' | 'kept';
  /**
   * The kept search, named by the new one as still to be deleted: it goes
   * by itself once the new search no longer needs it (stage 6b of
   * docs/SLIDE-RELAXED-SWITCH-PLAN.md).
   */
  toDelete?: boolean;
  /** A search cut by Free Disk and Continue among its folders (CUT_STATE): being switched. */
  cut?: boolean;
  /**
   * macOS's AppleDouble files of its folders and files (`._<name>` beside
   * them: isAppleDouble), never listed, deleted with it.
   */
  appleDoubles?: string[];
}

const baseName = (path: string): string => path.split(/[\\/]/).pop() ?? path;

/** The puzzle a link names, as a title says it: its file's name, or the name it was shown by. */
function puzzleTitle(link: LinkRecord | null): string | null {
  if (link === null) {
    return null;
  }
  return link.path !== null ? baseName(link.path) : link.name;
}

const SEARCH_WORDS: Readonly<Record<'sliding' | 'stacking', string>> = {
  sliding: 'sliding',
  stacking: 'stacking (Panex)',
};

/** An item's title and its words. */
function named(g: Group): { title: string; about: string } {
  const puzzle = puzzleTitle(g.link);
  const of = puzzle === null ? ' (puzzle not known)' : ` of ${puzzle}`;
  const problem = g.link !== null && g.link.problem !== '' ? `, ${g.link.problem}` : '';
  if (g.leftover === 'older') {
    return {
      title: 'Unfinished sliding search from version 1.5 or earlier',
      about:
        'The files a sliding search of ShapeLogic 1.5 or earlier wrote while it ran, left when the app or the computer stopped during the solve. Those versions never saved a sliding search, so it cannot be carried on. ShapeLogic deletes it by itself at a start once nothing has changed it for a week.',
    };
  }
  if (g.leftover === 'offloaded') {
    return {
      title: `Moved levels of a sliding search${of}${problem} that is no longer saved`,
      about:
        'Older moves a sliding search moved to the offload folder (Settings ▸ General ▸ Offload folder) to keep room on the cache folder’s disk, whose search is no longer in the cache folder (deleted there, or the cache folder was changed with Delete and Start Clean).',
    };
  }
  if (g.leftover === 'deleting') {
    return {
      title: `Sliding search${of}${problem} being deleted`,
      about:
        'A paused sliding search that the search a switch carried on from it was deleting by itself, no longer needing it, when that stopped part way (the app or the computer stopped). It is no saved search any more: nothing can carry it on. ShapeLogic finishes deleting it when that search is next carried on, or when the solve ends.',
    };
  }
  if (g.leftover === 'removing') {
    const kind = g.kind === 'stacking' ? 'stacking' : 'sliding';
    return {
      title: `${kind === 'stacking' ? 'Stacking' : 'Sliding'} search${of}${problem} being deleted`,
      about: `What is left of a ${kind} search whose deletion here (Manage Cache and Autosave Files) stopped part way: the app or the computer stopped. Its folders were renamed before anything was deleted, so no search takes them up and nothing can carry it on. ShapeLogic finishes deleting it by itself at its next start.`,
    };
  }
  if (g.leftover === 'making') {
    return {
      title: `Unfinished switch to newest moves only of a paused sliding solve${of}${problem}`,
      about:
        'A paused sliding search that kept every level was being switched to keeping only its newest moves (Continue): its newest moves are put here first, and the folder takes the new search’s name once they are all in; this one was left when that stopped part way (the app or the computer stopped). The saved search it was made from is as it was. ShapeLogic deletes it by itself at a start once nothing has changed it for a week.',
    };
  }
  if (g.leftover === 'import') {
    const kind = g.kind === 'stacking' ? 'stacking' : 'sliding';
    return {
      title: `Unfinished import of a paused ${kind} solve${of}${problem}`,
      about: `A paused solve being imported (File ▸ Import ▸ Paused Solver State) is unpacked here first and put in place once the whole file is read; this one was left when the import stopped part way (the app or the computer stopped). The saved search it was to replace, if any, is as it was. ShapeLogic deletes it by itself at a start once nothing has changed it for a week.`,
    };
  }
  switch (g.kind) {
    case 'rescue':
      return {
        title: `Crash recovery copy${of}`,
        about:
          'Unsaved changes, written a moment after each change while the puzzle has changes not saved, and while a solve runs, the solve and its position (the crash recovery journal). After a crash, ShapeLogic offers it when it starts again. Deleting it loses those unsaved changes; a puzzle still open with changes not saved writes it again at its next change.',
      };
    case 'other': {
      const where = g.roots[0] === undefined ? '' : baseName(dirname(g.roots[0]));
      return {
        title: `Other files in the ${where === 'panex' ? 'stacking' : 'sliding'} search folder`,
        about:
          'Files that are not a search ShapeLogic can carry on, and that no version of ShapeLogic writes there: put there by hand or by another program. ShapeLogic deletes them by itself at a start once nothing has changed them for a week.',
      };
    }
    default: {
      const kind = SEARCH_WORDS[g.kind];
      const starts =
        g.kind === 'sliding' && g.roots.length > 1
          ? ` It holds the searches of ${String(g.roots.length)} starts.`
          : '';
      if (g.saved && g.cut === true) {
        return {
          title: `Paused sliding solve${of}${problem}, being switched`,
          about: `A sliding search that kept every level, cut by Free Disk and Continue to the levels its switch to keeping only the newest moves takes (the rest were deleted to free the disk), with the search the switch makes once that has begun. Continue carries the switch on; it can no longer go on keeping every level, and Abort throws it away.${starts} Deleting it frees the space; the solve then starts again from the beginning.`,
        };
      }
      if (g.saved && g.mode === 'kept' && g.toDelete === true) {
        return {
          title: `Paused sliding solve${of}${problem}, the search a switch was made from, deleted by itself once the new search has made its first moves`,
          about: `The paused sliding search a switch carried the solve on from (to keeping only the newest moves, or as the relaxed puzzle); the search it made is an item of its own. It is deleted by itself once the new search has made its first moves (its first move at each end, or, where its two ends meet first, once the path through them is found), which frees its space. Until then Abort while the new search runs goes back to it, and Continue with the Relaxed puzzle box off carries it on if the new search was refused.${starts} Deleting it now frees the space at once and leaves the new search as it is, but Abort can then no longer go back to it.`,
        };
      }
      if (g.saved && g.mode === 'kept') {
        return {
          title: `Paused sliding solve${of}${problem}, kept with every level`,
          about: `A sliding search that kept every level, which the solve was then carried on from keeping only its newest moves (that search is an item of its own). It is kept as it was: Continue with the Relaxed puzzle box off carries it on.${starts} Deleting it frees the space and leaves the other search as it is.`,
        };
      }
      if (g.saved && g.mode === 'newest') {
        return {
          title: `Paused sliding solve${of}${problem}, keeping only the newest moves`,
          about: `A sliding search that keeps only its newest moves, saved when its solve was paused or stopped (Pause, a save, the crash recovery journal), so Continue carries it on where it was; the search that kept every level it was made from is an item of its own.${starts} Deleting it frees the space; the solve then starts that search again from the beginning.`,
        };
      }
      if (g.saved) {
        return {
          title: `Paused ${g.kind} solve${of}${problem}`,
          about: `A ${kind} search saved when its solve was paused or stopped (Pause, a save, the crash recovery journal), so Continue carries it on where it was.${starts} Deleting it frees the space; the solve then starts that search again from the beginning.`,
        };
      }
      return {
        title: `Unfinished ${g.kind} search${of}${problem}`,
        about: `The files a ${kind} search wrote while it ran, never saved: its solve stopped without saving (the app or the computer crashed). It cannot be carried on.`,
      };
    }
  }
}

/** What state a group is in, before any run is known (cache-runs.ts marks those in use). */
function groupState(g: Group): CacheItemState {
  switch (g.leftover) {
    case 'deleting':
    case 'removing':
      return 'deleting';
    case 'import':
    case 'making':
      return 'cutShort';
    case 'older':
    case 'offloaded':
      return 'leftover';
    case undefined:
      break;
  }
  if (g.kind === 'rescue') {
    return 'recovery';
  }
  if (g.kind === 'other') {
    return 'leftover';
  }
  if (!g.saved) {
    return 'notSaved';
  }
  if (g.cut === true) {
    return 'switching';
  }
  if (g.mode === 'kept') {
    return g.toDelete === true ? 'goes' : 'kept';
  }
  return 'paused';
}

/** Whether a path in a search folder is a search's folder, by the engine's names. */
async function isSearch(p: string, kind: 'sliding' | 'stacking'): Promise<boolean> {
  const s = await lstat(p).catch(() => null);
  return s?.isDirectory() === true && SEARCH_NAME[kind].test(basename(p));
}

/**
 * The search's name a folder renamed by a deletion here had (its own, or
 * that of the search its `.making` or `.import` folder became), or null.
 */
function searchOfRemoved(name: string, kind: 'sliding' | 'stacking'): string | null {
  if (SEARCH_NAME[kind].test(name)) {
    return name;
  }
  return (
    (kind === 'sliding' ? MAKING_NAME.exec(name)?.[1] : undefined) ??
    IMPORT_NAME[kind].exec(name)?.[1] ??
    null
  );
}

/**
 * A folder renamed by a deletion here that was cut short (`deletingName`):
 * with the others of the same deletion (its token), named after the search
 * it was, whose link is kept.
 */
async function removedGroup(
  p: string,
  del: { name: string; token: string },
  kind: 'sliding' | 'stacking',
  links: CacheLinks,
  present: Set<string>,
  groups: Group[],
  offloaded: boolean,
): Promise<void> {
  const was = searchOfRemoved(del.name, kind);
  if (was !== null) {
    present.add(`${kind}/${was}`);
  }
  const link = was === null ? null : ((await links.get(kind, was)) ?? null);
  const same = groups.find(
    (g) =>
      g.leftover === 'removing' &&
      [...g.roots, ...(g.offloaded ?? [])].some(
        (r) => deletingOf(baseName(r))?.token === del.token,
      ),
  );
  if (same !== undefined) {
    if (offloaded) {
      (same.offloaded ??= []).push(p);
    } else {
      same.roots.push(p);
    }
    same.link ??= link;
    return;
  }
  groups.push({
    kind,
    roots: offloaded ? [] : [p],
    saved: false,
    link,
    leftover: 'removing',
    ...(offloaded ? { offloaded: [p] } : {}),
  });
}

/** The groups of one search folder: the saved searches by their link, the rest one each. */
async function searchGroups(
  dir: string,
  kind: 'sliding' | 'stacking',
  links: CacheLinks,
  present: Set<string>,
): Promise<Group[]> {
  if (dir === '') {
    return [];
  }
  const names = (await readdir(dir).catch(() => [])).sort();
  const groups: Group[] = [];
  const byLink = new Map<string, Group>();
  const other: string[] = [];
  const doubles: string[] = [];
  for (const name of names) {
    const p = join(dir, name);
    if (unlisted(name)) {
      continue;
    }
    if (await isAppleDouble(p)) {
      doubles.push(p);
      continue;
    }
    const del = deletingOf(name);
    if (del !== null) {
      await removedGroup(p, del, kind, links, present, groups, false);
      continue;
    }
    if (!(await isSearch(p, kind))) {
      const isDir = (await lstat(p).catch(() => null))?.isDirectory() === true;
      const imported = isDir ? IMPORT_NAME[kind].exec(name) : null;
      const making = isDir && kind === 'sliding' ? MAKING_NAME.exec(name) : null;
      if (imported?.[1] !== undefined) {
        // the search it was to replace keeps its link, there or not
        present.add(`${kind}/${imported[1]}`);
        const link = (await links.get(kind, imported[1])) ?? null;
        groups.push({ kind, roots: [p], saved: false, link, leftover: 'import' });
      } else if (making?.[1] !== undefined) {
        // named after the search it becomes, whose link it may have
        const link = (await links.get(kind, making[1])) ?? null;
        groups.push({ kind, roots: [p], saved: false, link, leftover: 'making' });
      } else if (isDir && kind === 'sliding' && OLDER_SLIDE_NAME.test(name)) {
        groups.push({ kind, roots: [p], saved: false, link: null, leftover: 'older' });
      } else {
        other.push(p);
      }
      continue;
    }
    present.add(`${kind}/${name}`);
    const link = (await links.get(kind, name)) ?? null;
    const saved = await exists(join(p, 'state.bin'));
    // a deletion by the search carried on from it, cut short (removeSearchFolder
    // renames state.bin first and deletes it last)
    if (!saved && kind === 'sliding' && (await exists(join(p, 'state.deleting')))) {
      groups.push({ kind, roots: [p], saved: false, link, leftover: 'deleting' });
      continue;
    }
    // the saved searches of one problem's starts are one item
    if (saved && link !== null) {
      const key = JSON.stringify([link.path, link.name, link.problem]);
      const g = byLink.get(key);
      if (g !== undefined) {
        g.roots.push(p);
        continue;
      }
      const ng: Group = { kind, roots: [p], saved, link };
      byLink.set(key, ng);
      groups.push(ng);
      continue;
    }
    groups.push({ kind, roots: [p], saved, link });
  }
  if (other.length > 0) {
    groups.push({ kind: 'other', roots: other, saved: false, link: null });
  }
  if (kind === 'sliding') {
    // a saved search with no link is an item of its own
    const linked = new Set(byLink.values());
    for (const g of groups) {
      if (g.saved && g.kind === 'sliding' && !linked.has(g) && g.roots[0] !== undefined) {
        g.cut = (await stateOf(g.roots[0]))?.sig === CUT_STATE;
      }
    }
    for (const g of [...byLink.values()]) {
      const { kept, toDelete, cut } = await keptBesideNewest(g.roots);
      g.cut = cut;
      if (kept.length > 0) {
        g.roots = g.roots.filter((r) => !kept.includes(r));
        g.mode = 'newest';
        // the searches the mode's names as still to be deleted, and the others
        const going = kept.filter((r) => toDelete.includes(r));
        const staying = kept.filter((r) => !toDelete.includes(r));
        let at = groups.indexOf(g) + 1;
        for (const [roots, deleting] of [
          [going, true],
          [staying, false],
        ] as const) {
          if (roots.length > 0) {
            groups.splice(at++, 0, {
              ...g,
              roots: [...roots],
              mode: 'kept',
              toDelete: deleting,
              cut: false,
            });
          }
        }
      }
    }
  }
  joinAppleDoubles(doubles, groups);
  return groups;
}

/**
 * Puts each AppleDouble file with the item of the file or folder it
 * belongs to, deleted with it; one whose file is no item's (gone, or a
 * lock) is in none, and the start's sweep deletes it once its file is gone.
 */
function joinAppleDoubles(doubles: readonly string[], groups: readonly Group[]): void {
  for (const p of doubles) {
    const of = join(dirname(p), baseName(p).slice(2));
    const g = groups.find((x) => x.roots.includes(of) || (x.offloaded ?? []).includes(of));
    if (g !== undefined) {
      (g.appleDoubles ??= []).push(p);
    }
  }
}

/** A saved sliding search's state: its signature, when it was written and its bytes; null when unread. */
async function stateOf(
  folder: string,
): Promise<{ sig: string; time: number; bytes: Buffer } | null> {
  const file = join(folder, 'state.bin');
  try {
    const [bytes, st] = await Promise.all([readFile(file), lstat(file)]);
    return { sig: bytes.subarray(0, 8).toString('latin1'), time: st.mtimeMs, bytes };
  } catch {
    return null;
  }
}

/**
 * Of one problem's saved sliding searches, those that kept every level
 * beside its searches that keep only the newest moves (a window of levels,
 * or the meeting of its ends): none when it has no such search. A search
 * that keeps every level is otherwise the search of a half of a path such a
 * search makes once its two ends met, which begins after the meeting is
 * written and is part of it; a search cut by Free Disk and Continue is the
 * problem's search, being switched (`cut`), never kept beside. A search
 * with a window that another names as still to be deleted (the later
 * relaxed switch's source) is kept beside it too. `toDelete`: those kept
 * that a search keeping the newest moves names as still to be deleted
 * (sourceNamed), which go by themselves.
 */
async function keptBesideNewest(
  roots: readonly string[],
): Promise<{ kept: string[]; toDelete: string[]; cut: boolean }> {
  const states = await Promise.all(roots.map((r) => stateOf(r)));
  const cut = states.some((st) => st?.sig === CUT_STATE);
  if (!states.some((st) => st !== null && WINDOW_STATES.has(st.sig))) {
    return { kept: [], toDelete: [], cut };
  }
  const meetings = states
    .filter((st) => st !== null && MEETING_STATES.has(st.sig))
    .map((st) => st?.time ?? 0);
  // the searches a state names as still to be deleted (never itself)
  const names = roots.map((r) => basename(r));
  const named = states.flatMap((st, i) =>
    st !== null && SOURCE_STATES.has(st.sig)
      ? [
          sourceNamed(
            st.bytes,
            names.filter((_, j) => j !== i),
          ),
        ]
      : [],
  );
  const kept = roots.filter((r, i) => {
    const st = states[i];
    if (st === null || st === undefined || st.sig === CUT_STATE) {
      return false;
    }
    if (WINDOW_STATES.has(st.sig)) {
      return named.includes(basename(r));
    }
    return !meetings.some((met) => met <= st.time);
  });
  return { kept, toDelete: kept.filter((r) => named.includes(basename(r))), cut };
}

/** The rescue copy's files (the copy, its record, their temporary files). */
export interface RescueFiles {
  file: string;
  record: string;
}

/** The rescue copies: one, or every window's (rescue.ts's RescueSlots.all). */
export type RescueCopies = RescueFiles | readonly RescueFiles[];

const copies = (r: RescueCopies): readonly RescueFiles[] => ('file' in r ? [r] : r);

async function rescueGroup(r: RescueFiles): Promise<Group | null> {
  const roots: string[] = [];
  for (const p of [r.file, r.record, `${r.file}.tmp`, `${r.record}.tmp`]) {
    if (await exists(p)) {
      roots.push(p);
    }
  }
  // the temporary files replace-file.ts names for each write, left by a crash
  const dir = dirname(r.file);
  const bases = [basename(r.file), basename(r.record)];
  for (const name of (await readdir(dir).catch(() => [])).sort()) {
    if (bases.some((b) => isTempOf(name, b))) {
      roots.push(join(dir, name));
    }
  }
  if (roots.length === 0) {
    return null;
  }
  let link: LinkRecord | null = null;
  try {
    const v: unknown = JSON.parse(await readFile(r.record, 'utf8'));
    const info = rescueInfoOf(v);
    if (info !== null) {
      link = { path: info.path, name: info.name, problem: '', time: info.time };
    }
  } catch {
    // no record: a copy of a puzzle not known
  }
  return { kind: 'rescue', roots, saved: true, link };
}

/** An item's id: its kind and what it deletes (its folders in offload folders after a `+`). */
const idOf = (g: Group): string =>
  `${g.kind}:${g.roots.map((p) => baseName(p)).join('|')}${(g.offloaded ?? []).map((p) => `+${baseName(p)}`).join('')}`;

/** The words an item's about gets for its moved levels: where, and copies cut short. */
function offloadedWords(g: Group, files: readonly string[]): string {
  const off = g.offloaded ?? [];
  if (off.length === 0 || g.leftover === 'offloaded') {
    return '';
  }
  const partial = files.filter((f) => f.endsWith('.partial')).length;
  return ` Its older moves are in the offload folder (${off.map((p) => dirname(p)).join(', ')}), deleted with it.${
    partial === 0
      ? ''
      : ` ${partial === 1 ? 'One copy there was' : `${String(partial)} copies there were`} cut short (.partial): Continue deletes ${partial === 1 ? 'it' : 'them'}.`
  }`;
}

/**
 * The sliding searches' folders in the offload folders: each with the item
 * of the cache folder's search of its name, or one of its own when that is
 * gone.
 */
async function offloadGroups(
  offload: readonly string[],
  groups: Group[],
  links: CacheLinks,
  present: Set<string>,
): Promise<void> {
  const doubles: string[] = [];
  for (const dir of offload) {
    for (const name of (await readdir(dir).catch(() => [])).sort()) {
      const p = join(dir, name);
      if (await isAppleDouble(p)) {
        doubles.push(p);
        continue;
      }
      const del = deletingOf(name);
      if (del !== null) {
        await removedGroup(p, del, 'sliding', links, present, groups, true);
        continue;
      }
      if (!(await isSearch(p, 'sliding'))) {
        continue;
      }
      const owner = groups.find(
        (g) => g.kind === 'sliding' && g.roots.some((r) => baseName(r) === name),
      );
      if (owner !== undefined) {
        (owner.offloaded ??= []).push(p);
        continue;
      }
      present.add(`sliding/${name}`);
      const link = (await links.get('sliding', name)) ?? null;
      groups.push({
        kind: 'sliding',
        roots: [],
        saved: false,
        link,
        leftover: 'offloaded',
        offloaded: [p],
      });
    }
  }
  joinAppleDoubles(doubles, groups);
}

/** Whether a plain file is at the path now. */
async function isFile(path: string): Promise<boolean> {
  try {
    return (await lstat(path)).isFile();
  } catch {
    return false;
  }
}

/** How a listing walks each of its items' folders: afresh, or from a `WalkCache`. */
export interface Walks {
  walk(root: string): Promise<Walked>;
}

/** Every folder walked afresh. */
const FRESH: Walks = { walk: (root) => walk([root]) };

/** How lately a folder must have changed, when it was last walked, to be walked again at an update (ms). */
export const RECENT_MS = 60_000;

/**
 * The walks of the items' folders, kept from one listing to the next. The
 * cache manager's update (every few seconds while it is open) walks again
 * only the folders running solves use, those they used at the update
 * before (a run that ended meanwhile: its last writes), those that had
 * changed within `recentMs` when last walked (what a closed window's
 * engine writes as it pauses its solves, or a solve of the command line)
 * and those not walked yet; the others' files and sizes are as they were.
 * A full listing (the manager opened, Refresh) walks everything again.
 */
export class WalkCache {
  private walked = new Map<string, { w: Walked; at: number }>();
  /** The folders in use at the last listing. */
  private hot = new Set<string>();
  private readonly recentMs: number;
  private readonly now: () => number;

  constructor(recentMs = RECENT_MS, now: () => number = Date.now) {
    this.recentMs = recentMs;
    this.now = now;
  }

  /**
   * A listing's walks: every folder afresh (`fresh`), or only those
   * `inUse` (full paths, resolved) and the others above; `done` once it is
   * listed forgets the folders it did not meet.
   */
  walks(fresh: boolean, inUse: ReadonlySet<string>): Walks & { done(): void } {
    const seen = new Set<string>();
    const hot = new Set<string>();
    return {
      walk: async (root) => {
        const key = resolve(root);
        seen.add(key);
        const used = inUse.has(key);
        if (used) {
          hot.add(key);
        }
        const kept = this.walked.get(key);
        const recent = kept !== undefined && kept.at - kept.w.modified < this.recentMs;
        if (!fresh && !used && !this.hot.has(key) && kept !== undefined && !recent) {
          return kept.w;
        }
        const at = this.now();
        const w = await walk([root]);
        this.walked.set(key, { w, at });
        return w;
      },
      done: () => {
        for (const k of [...this.walked.keys()]) {
          if (!seen.has(k)) {
            this.walked.delete(k);
          }
        }
        this.hot = hot;
      },
    };
  }
}

/**
 * A group, named and walked: the paths it deletes (`roots`) and the
 * AppleDouble files that go with them (`appleDoubles`). The AppleDouble
 * files in a search's folders are counted, not listed: macOS's, of no use to a
 * search (one carried on deletes them as files its state does not name).
 */
async function itemOf(
  g: Group,
  walks: Walks,
): Promise<{ item: CacheItem; roots: string[]; appleDoubles: string[] }> {
  const all = [...g.roots, ...(g.offloaded ?? [])];
  const walked = joinWalks(await Promise.all(all.map((r) => walks.walk(r))));
  // (the engine gives no file in a search's folders such a name)
  const search = g.kind === 'sliding' || g.kind === 'stacking';
  const w = search
    ? { ...walked, files: walked.files.filter((p) => !isAppleDoubleName(baseName(p))) }
    : walked;
  const { title, about } = named(g);
  return {
    item: {
      id: idOf(g),
      kind: g.kind,
      title,
      about: about + offloadedWords(g, w.files),
      bytes: w.bytes,
      puzzle: g.link?.path ?? null,
      puzzleThere: g.link?.path != null && (await isFile(g.link.path)),
      puzzleName: g.link !== null && g.link.path === null ? g.link.name : null,
      problem: g.link !== null && g.link.problem !== '' ? g.link.problem : null,
      created: w.created,
      modified: w.modified,
      files: w.files.slice(0, MAX_FILES),
      moreFiles: Math.max(0, w.files.length - MAX_FILES),
      folders: all,
      state: groupState(g),
      run: null,
    },
    roots: all,
    appleDoubles: g.appleDoubles ?? [],
  };
}

/** The items with what each deletes, the newest first; links of folders gone are dropped. */
async function listWithRoots(
  f: CacheFolders,
  rescue: RescueCopies,
  links: CacheLinks,
  offload: readonly string[],
  walks: Walks = FRESH,
): Promise<{ item: CacheItem; roots: string[]; appleDoubles: string[] }[]> {
  const present = new Set<string>();
  const groups = [
    ...(await searchGroups(f.slide, 'sliding', links, present)),
    ...(await searchGroups(f.panex, 'stacking', links, present)),
  ];
  await offloadGroups(offload, groups, links, present);
  for (const c of copies(rescue)) {
    const r = await rescueGroup(c);
    if (r !== null) {
      groups.push(r);
    }
  }
  await links.keep(present);
  const items = [];
  for (const g of groups) {
    items.push(await itemOf(g, walks));
  }
  return items.sort((a, b) => b.item.modified - a.item.modified);
}

/**
 * What the cache folder, the offload folders (`offload`: the slide folders
 * of the one in use and of those used before) and the rescue copy hold,
 * the newest first; `walks` gives each folder's walk (afresh by default).
 */
export async function listItems(
  f: CacheFolders,
  rescue: RescueCopies,
  links: CacheLinks,
  offload: readonly string[] = [],
  walks: Walks = FRESH,
): Promise<CacheItem[]> {
  return (await listWithRoots(f, rescue, links, offload, walks)).map((x) => x.item);
}

/**
 * What running solves use as a delete is about to happen, asked of the
 * engines themselves (solve.searchFolders' searches in use, with their
 * offload folders: full paths), or why nothing of a search may be deleted
 * now (a closed window's engine still pausing its solves).
 */
export type InUse = { folders: readonly string[] } | { refused: string };

/** Whether any of `paths` is one of `folders` (full paths, compared resolved). */
export function usesAny(paths: readonly string[], folders: readonly string[]): boolean {
  const used = new Set(folders.map((p) => resolve(p)));
  return paths.some((p) => used.has(resolve(p)));
}

/**
 * A search's folders renamed to names no search takes up (`deletingName`,
 * one token for them all), the first ones first (the cache folder's, then
 * those in offload folders): the paths to delete. A folder already gone is
 * skipped, one already so named is deleted as it is. When the first that is
 * there cannot be renamed (on Windows, a file in it held open) nothing has
 * changed and the error says why; a later one is deleted where it is (its
 * search, renamed, no longer names it).
 */
async function renameAway(
  roots: readonly string[],
): Promise<{ ok: true; paths: string[] } | { ok: false; error: string }> {
  const token = randomBytes(4).toString('hex');
  const paths: string[] = [];
  for (const p of roots) {
    const name = basename(p);
    if (deletingOf(name) !== null) {
      paths.push(p);
      continue;
    }
    const to = join(dirname(p), deletingName(name, token));
    try {
      await rename(p, to);
      paths.push(to);
    } catch (e) {
      if (errorCode(e) === 'ENOENT') {
        continue;
      }
      if (paths.length === 0) {
        return {
          ok: false,
          error: `It could not be deleted: ${e instanceof Error ? e.message : String(e)}`,
        };
      }
      paths.push(p);
    }
  }
  return { ok: true, paths };
}

/**
 * Deletes the item of this id, found by listing again: the items left, or
 * why not. `inUse` is asked just before the files go: an item a running
 * solve uses is refused (Abort and Delete aborts that solve first:
 * cache-runs.ts; the saved search a running switch was made from is never
 * deleted under it, KEPT_IN_USE), and so is every one but the rescue copy
 * while it refuses. A search's folders are renamed first (`renameAway`),
 * so that a solve started meanwhile never reads part of it.
 */
export async function deleteItem(
  id: string,
  f: CacheFolders,
  rescue: RescueCopies,
  links: CacheLinks,
  inUse: () => Promise<InUse>,
  offload: readonly string[] = [],
): Promise<{ ok: true; items: CacheItem[] } | { ok: false; error: string }> {
  const found = (await listWithRoots(f, rescue, links, offload)).find((x) => x.item.id === id);
  if (found === undefined) {
    return { ok: false, error: 'It is not there any more: another window may have deleted it.' };
  }
  if (found.item.kind !== 'rescue') {
    const used = await inUse();
    if ('refused' in used) {
      return { ok: false, error: used.refused };
    }
    if (usesAny(found.roots, used.folders)) {
      const kept = found.item.state === 'kept' || found.item.state === 'goes';
      return { ok: false, error: kept ? KEPT_IN_USE : IN_USE };
    }
  }
  let paths = found.roots;
  if (found.item.kind === 'sliding' || found.item.kind === 'stacking') {
    const moved = await renameAway(found.roots);
    if (!moved.ok) {
      return moved;
    }
    paths = moved.paths;
  }
  try {
    for (const p of [...paths, ...found.appleDoubles]) {
      await rm(p, { recursive: true, force: true });
    }
  } catch (e) {
    return {
      ok: false,
      error: `It could not all be deleted: ${e instanceof Error ? e.message : String(e)}`,
    };
  }
  return { ok: true, items: await listItems(f, rescue, links, offload) };
}

/** How long the other files stay before a start deletes them: a week. */
export const OTHER_MAX_AGE = 7 * 24 * 60 * 60 * 1000;

/**
 * Deletes what the search folders hold that is no search ShapeLogic can
 * carry on (an older version's search, an import cut short, other files)
 * and that nothing changed for `maxAge`: each file or folder by the newest
 * change under it; and at once what a deletion here cut short left, there
 * and in the offload folders (`offload`: folders renamed by `deletingName`,
 * which no search takes up), and macOS's AppleDouble files whose file is
 * gone (isAppleDouble). The lock files are left: a solve of the
 * command line may hold one, and only the system knows (a solve removes
 * those nobody holds). Run at the start, before any solve; nothing is
 * told, and what cannot be deleted is left for the next start.
 */
export async function sweepOther(
  f: CacheFolders,
  now = Date.now(),
  maxAge = OTHER_MAX_AGE,
  offload: readonly string[] = [],
): Promise<void> {
  for (const dir of offload) {
    for (const name of await readdir(dir).catch(() => [])) {
      if (deletingOf(name) !== null) {
        await rm(join(dir, name), { recursive: true, force: true }).catch(() => undefined);
      }
    }
    await sweepAppleDoubles(dir);
  }
  for (const [dir, kind] of [
    [f.slide, 'sliding'],
    [f.panex, 'stacking'],
  ] as const) {
    if (dir === '') {
      continue;
    }
    for (const name of await readdir(dir).catch(() => [])) {
      const p = join(dir, name);
      if (unlisted(name) || (await isSearch(p, kind)) || (await isAppleDouble(p))) {
        continue;
      }
      if (deletingOf(name) !== null) {
        await rm(p, { recursive: true, force: true }).catch(() => undefined);
        continue;
      }
      const w = await walk([p]);
      if (now - w.modified > maxAge) {
        await rm(p, { recursive: true, force: true }).catch(() => undefined);
      }
    }
    await sweepAppleDoubles(dir);
  }
}

/**
 * Deletes the AppleDouble files in a folder whose file is gone, however
 * new: macOS's attributes of nothing (one whose file is there goes with it).
 */
async function sweepAppleDoubles(dir: string): Promise<void> {
  for (const name of await readdir(dir).catch(() => [])) {
    const p = join(dir, name);
    if (
      isAppleDoubleName(name) &&
      !(await exists(join(dir, name.slice(2)))) &&
      (await isAppleDouble(p))
    ) {
      await rm(p, { force: true }).catch(() => undefined);
    }
  }
}
