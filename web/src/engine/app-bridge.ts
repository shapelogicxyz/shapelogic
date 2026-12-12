// SPDX-License-Identifier: GPL-3.0-or-later
//
// What crosses between Electron's main process and the renderer besides
// the engine (stage 6; the engine's half is bridge.ts): the menus'
// commands one way and their state the other, the file dialogs, the
// stored settings and layouts, the recent files, the rescue copy, the
// help links, the window's close, the windows (New Window, a file held
// read-only, the settings another window changed), from stage 7 the exports' files,
// the cache manager's items (View ▸ Manage Cache and Autosave Files),
// the Play tab's goal picture in a window of its own, and the save
// backups (main/save-backups.ts: kept at each write of the puzzle file,
// listed, read and deleted by id).
// The preload exposes it as `window.slApp`; the renderer never sees a path
// it did not get from a dialog, a drop, the recent files or the rescue
// copy's record, and the main process writes an export only to a path its
// own save dialog gave for that kind. Plain types and checks, free of
// Electron and Node.

import {
  CHANGE_ENTRY_KIND_VALUES,
  CHANGE_ORIGIN_VALUES,
  CHANGE_SEVERITY_VALUES,
  FIRST_SAVE_VALUES,
  MESH_STYLE_VALUES,
  REPAIR_CLASS_VALUES,
  REPAIR_KIND_VALUES,
} from './api.generated.ts';
import type { ChangeEntry, ChangeOrigin, FirstSave, MeshStyle, Repair } from './api.generated.ts';
import { toBase64 } from './base64.ts';
import type { BridgeMessage, BridgeRequest } from './bridge.ts';

/** A command of the menus (or the window: close), sent to the renderer. */
export type AppCommand =
  | { cmd: 'new' }
  /** File ▸ New Window (decision 0036): the main process opens one; the key asks it (SlApp.newWindow). */
  | { cmd: 'newWindow' }
  | { cmd: 'open' }
  /** A file to open: Open Recent, a file the system opened with the app. */
  | { cmd: 'openPath'; path: string }
  /**
   * A save backup opened as a new, untitled document (View ▸ Manage Save
   * Files: Open as Copy, sent to the new window it opens): its file, granted
   * by the main process, and the file's name and the backup's time, for the
   * name the copy goes by (time null: not known).
   */
  | { cmd: 'openCopy'; path: string; name: string; time: number | null }
  | { cmd: 'save' }
  | { cmd: 'saveAs' }
  /** File ▸ Merge 2 Puzzle Files…: another puzzle file merged into this one (shell/merge.ts). */
  | { cmd: 'mergePuzzle' }
  | { cmd: 'importPaused' }
  | { cmd: 'exportPaused' }
  /** File ▸ Import ▸ PuzzleSolver3D, Puzzlecad; File ▸ Export ▸ Puzzlecad (deferred part 6). */
  | { cmd: 'importPs3d' }
  | { cmd: 'importScad' }
  | { cmd: 'exportScad' }
  /** File ▸ Export ▸ Image, Vector Image, STL, Solution Animation (stage 7). */
  | { cmd: 'exportImage' }
  | { cmd: 'exportVector' }
  | { cmd: 'exportStl' }
  | { cmd: 'exportGlb' }
  /**
   * The window is closing (its button, Ctrl+W, quit: `quit`, so the
   * question says Quit): ask about running solves and unsaved changes,
   * then `closeWindow`. At an OS shutdown or logout (`shutdown`, with
   * `quit`) nothing is asked: the solves pause at once, as Close Now
   * pauses them, the Saving dialog showing while they write the work of
   * their moves, and the window closes once they have ended
   * (SLIDE-PAUSE-KEEP-WORK-PLAN D.7).
   */
  | { cmd: 'close'; quit?: boolean; shutdown?: boolean }
  | { cmd: 'undo' }
  | { cmd: 'redo' }
  | { cmd: 'toShapes' }
  /** Edit ▸ Convert Brick Grid Type to Other (deferred part 6). */
  | { cmd: 'convertGrid' }
  | { cmd: 'notes' }
  | { cmd: 'settings' }
  | { cmd: 'statusWindow' }
  /** View ▸ Manage Cache and Autosave Files…: the dialog listing what solves, pauses, the journal and crashes left. */
  | { cmd: 'cacheFiles' }
  /** View ▸ Manage Save Files…: the save backups of each puzzle file, Restore, Open as Copy, Delete. */
  | { cmd: 'saveFiles' }
  /** View ▸ Log File Manager…: the app's log, newest first, with its filters, Export and Clear. */
  | { cmd: 'logFiles' }
  | { cmd: 'colorView'; on: boolean }
  | { cmd: 'style'; style: MeshStyle }
  | { cmd: 'focus3d' }
  /** View ▸ Color Theme: the Theme setting. */
  | { cmd: 'theme'; theme: Theme }
  | { cmd: 'keys' }
  /** ShapeLogic ▸ Command Line Tool… (Help on Windows and Linux): the dialog that explains and installs shapelogic_cli. */
  | { cmd: 'cliTool' }
  /** Help ▸ Check for Updates… (the application menu on macOS): ask GitHub now. */
  | { cmd: 'checkUpdates' }
  | { cmd: 'about' };

/** The names of the commands. */
export type AppCommandName = AppCommand['cmd'];

/** The Theme setting's choices. */
export const THEMES = ['Light', 'Dark', 'System'] as const;

/** One of the Theme setting's choices. */
export type Theme = (typeof THEMES)[number];

/** What the menus show; the renderer sends it when it changes. */
export interface MenuState {
  /** A document is open (the engine runs). */
  document: boolean;
  dirty: boolean;
  /** The document's file, or null. */
  path: string | null;
  /** The labels of the next undo and redo steps; null when there is none (or while solving). */
  undo: string | null;
  redo: string | null;
  /** A solve or an analysis is active (the lists are frozen). */
  solving: boolean;
  /** The problem the Solver shows has a paused solve (Export ▸ Paused solver state). */
  paused: boolean;
  /** The problem the Solver shows has saved solutions (Convert assemblies to pieces). */
  solutions: boolean;
  /** The puzzle has a shape with cells (Export ▸ STL). */
  shapes: boolean;
  /** That, on the brick or sliding grid, the only ones Export ▸ Puzzlecad writes. */
  scad: boolean;
  /** The Solver shows a solution with its moves stored (Export ▸ Solution Animation). */
  animation: boolean;
  colorView: boolean;
  style: MeshStyle;
  focus3d: boolean;
  theme: Theme;
  /** The menus' keys as the one keyboard table has them, by command (shown, not registered). */
  keys: Partial<Record<AppCommandName, string>>;
}

/**
 * Where the command line tool (`shapelogic_cli`) is and whether it is
 * linked into the shell's path. The main process knows the paths; the
 * renderer only shows them.
 */
export interface CliToolInfo {
  /** The executable inside this install, or null when this build has none. */
  path: string | null;
  /** Where Install links it (`/usr/local/bin/shapelogic_cli`), or null when this platform has no Install yet. */
  link: string | null;
  /**
   * `none`: nothing at the link; `linked`: the link is this install's tool;
   * `stale`: a link to another copy of the tool (the app moved, or an older
   * one); `other`: a file or another link, which Install never replaces.
   */
  state: 'none' | 'linked' | 'stale' | 'other';
}

/** The answer to installing or removing the tool: the new state, or why not. */
export type CliToolResult =
  { ok: true; info: CliToolInfo } | { ok: false; error: string; canceled?: boolean };

/**
 * The cache folder in use (main/cache-folder.ts): the engine's folders for
 * sliding and stacking searches, in a folder the user chose or in the
 * system's application data folder for ShapeLogic, the default.
 */
export interface CacheFolderInfo {
  /** The `ShapeLogic` folder in the folder the user chose, or null for the default. */
  custom: string | null;
  /** The default: the system's application data folder for ShapeLogic. */
  defaultFolder: string;
  /** Where sliding searches keep their files ('' when there is nowhere: they stay in memory). */
  slide: string;
  /** Where stacking searches save themselves. */
  panex: string;
  /** What the start could not do (a folder chosen earlier that could not be written: the default is back), told once. */
  notice?: string;
}

/**
 * What choosing a cache folder found: the dialog canceled; a solve running
 * (or another window changing it); the folders in use; a folder that
 * cannot be written (the folders in use stay); or one made and written,
 * with what the folders in use hold ('' nothing), for `finishCacheFolder`.
 */
export type CacheChoice =
  | { status: 'canceled' }
  | { status: 'busy'; reason: string }
  | { status: 'same' }
  | { status: 'invalid'; folder: string; error: string }
  | { status: 'ready'; folder: string; found: string };

/** What `finishCacheFolder` does with the data in the folders in use. */
export type CacheAction = 'move' | 'purge' | 'cancel';

const CACHE_ACTIONS = { move: true, purge: true, cancel: true } as const satisfies Record<
  CacheAction,
  true
>;

/** Whether a value is a cache action. */
export function isCacheAction(v: unknown): v is CacheAction {
  return typeof v === 'string' && Object.hasOwn(CACHE_ACTIONS, v);
}

/** The answer of `finishCacheFolder`: the folders now in use, or why nothing changed. */
export type CacheResult = { ok: true; info: CacheFolderInfo } | { ok: false; error: string };

/** What a folder's searches take of its disk, for Settings: their bytes, and the disk's free space and size (null when unknown). */
export interface DiskUse {
  used: number;
  free: number | null;
  size: number | null;
}

/**
 * The offload folder (main/offload-folder.ts; decision 0050): a folder on
 * another disk (a NAS, say) that sliding searches move their old levels to,
 * in a `ShapeLogic` folder made in the folder the user chose.
 */
export interface OffloadFolderInfo {
  /** The `ShapeLogic` folder in the folder the user chose; null when there is none. */
  folder: string | null;
  /** The engine's slideOffloadFolder: the `sliding` folder in it ('' when there is none). */
  slide: string;
  /** Whether it is there now (false: a drive or network share that is not connected). */
  present: boolean;
  /** What the searches' files there take, and that disk's room; null when there is none or it is not there. */
  use: DiskUse | null;
}

/** What choosing or turning off the offload folder came to: the dialog canceled, a folder that cannot be written (nothing changed), or the folder now in use. */
export type OffloadChoice =
  | { status: 'canceled' }
  | { status: 'invalid'; folder: string; error: string }
  | { status: 'done'; info: OffloadFolderInfo };

/**
 * What an item of the cache manager is: a sliding or stacking search's
 * folder (saved by a pause, or left unfinished by a crash), the rescue
 * copy (the unsaved changes and the crash recovery journal), or other
 * files in the search folders.
 */
export type CacheItemKind = 'sliding' | 'stacking' | 'rescue' | 'other';

/**
 * What state an item is in, which the cache manager says of every item in
 * words (renderer/shell/cache-text.ts), so that no line stands for "idle"
 * by having no label: a running solve uses it (`solving`), a paused search
 * (`paused`), one cut by Free Disk and Continue (`switching`), the search a
 * switch was made from (`kept`, or `goes` while the new search names it as
 * to be deleted by itself), a search never saved (`notSaved`), an import or
 * a switch cut short (`cutShort`), a deletion cut short (`deleting`), what
 * nothing uses (`leftover`), the rescue copy (`recovery`), and a search
 * whose window closed while its solve ran, that solve being paused by its
 * engine as it ends (`pausing`).
 */
export type CacheItemState =
  | 'solving'
  | 'pausing'
  | 'paused'
  | 'switching'
  | 'kept'
  | 'goes'
  | 'notSaved'
  | 'cutShort'
  | 'deleting'
  | 'leftover'
  | 'recovery';

/**
 * A run of a sliding or stacking problem under way in a window, as the
 * window tells it (renderer/solver/cache-links.ts, `sl:cache-runs`): the
 * main process names the items it uses after it, marks them running, and
 * asks that window to abort it before they are deleted.
 */
export interface CacheRun {
  /** The problem's id in the window's engine: what an abort or Show Solve names. */
  problem: string;
  kind: 'sliding' | 'stacking';
  /** The puzzle's file, or null for a puzzle without one (the main process keeps only a file the window was handed). */
  path: string | null;
  /** The name the window's top bar shows the puzzle by. */
  name: string;
  /** The problem's name (its label when it has none). */
  problemName: string;
  /**
   * The folders it uses (solve.searchFolders' searches in use, with their
   * folders in offload folders), full paths; none while it starts (a
   * search names its folder as it begins).
   */
  folders: string[];
  /**
   * When the window first saw it running (ms since 1970), never the same
   * for two runs of one window: with the window and problem it names the
   * run (an abort asks for that run only).
   */
  since: number;
  /** The problem's time used, its earlier runs' included (ms). */
  usedMs: number;
  /** How many moves deep its search is (0 when not known). */
  moves: number;
  /** What it does now, in words ("move 179, 42% expanded"); '' when not told. */
  doing: string;
}

/** The most runs a window tells, and the most folders a run names. */
const MAX_RUNS = 100;
const MAX_RUN_FOLDERS = 1000;

/** Whether a value is a window's runs (the main process checks what the renderer sends). */
export function isCacheRuns(v: unknown): v is CacheRun[] {
  if (!Array.isArray(v) || v.length > MAX_RUNS) {
    return false;
  }
  const text = (x: unknown, max = 1000): boolean => typeof x === 'string' && x.length <= max;
  const count = (x: unknown): boolean => typeof x === 'number' && Number.isFinite(x) && x >= 0;
  return v.every((r: unknown) => {
    if (typeof r !== 'object' || r === null) {
      return false;
    }
    const x = r as Record<string, unknown>;
    return (
      text(x.problem) &&
      x.problem !== '' &&
      (x.kind === 'sliding' || x.kind === 'stacking') &&
      (x.path === null || (text(x.path, 4096) && x.path !== '')) &&
      text(x.name) &&
      text(x.problemName) &&
      Array.isArray(x.folders) &&
      x.folders.length <= MAX_RUN_FOLDERS &&
      x.folders.every((f) => text(f, 4096) && f !== '') &&
      count(x.since) &&
      count(x.usedMs) &&
      count(x.moves) &&
      text(x.doing)
    );
  });
}

/**
 * The run an item is used by, as the main process tells the window that
 * asked for the list (main/cache-runs.ts): the run's window, the problem
 * there, and what the cache manager says of it.
 */
export interface CacheItemRun {
  /** The main process's id of the window it runs in. */
  window: number;
  /** It runs in the window that asked for the list. */
  here: boolean;
  /** The problem's id in that window's engine. */
  problem: string;
  /** The puzzle as the item's title names it (its file's name, or the name it is shown by), and the problem's name. */
  puzzle: string;
  problemName: string;
  /** Its search has no file on the disk yet (starting, or held in memory so far): the item is the run alone. */
  starting: boolean;
  /** When its window first saw it running (CacheRun.since): with the window and problem, which run it is. */
  since: number;
  usedMs: number;
  moves: number;
  doing: string;
}

/** What the main process asks of a window for the cache manager (`sl:cache-request`). */
export type CacheRequest =
  /**
   * Abort and Delete: abort this problem's run without asking, answer
   * `cacheAborted` once it has ended; only the run the window told with
   * this `since` (a later run of the problem, or of another document's
   * problem by the same id, is not this one: answered `gone`).
   */
  | { kind: 'abort'; token: number; problem: string; since: number }
  /** Show Solve: show this problem in the Solver tab. */
  | { kind: 'show'; problem: string }
  /** The runs a window told changed (a run began or ended, its folders): an open cache manager lists again. */
  | { kind: 'changed' };

/** Whether a message from the main process is a cache request. */
export function isCacheRequest(v: unknown): v is CacheRequest {
  if (typeof v !== 'object' || v === null) {
    return false;
  }
  const r = v as Record<string, unknown>;
  if (r.kind === 'changed') {
    return true;
  }
  if (typeof r.problem !== 'string' || r.problem === '') {
    return false;
  }
  return (
    r.kind === 'show' ||
    (r.kind === 'abort' &&
      Number.isInteger(r.token) &&
      typeof r.since === 'number' &&
      Number.isFinite(r.since))
  );
}

/**
 * A window's answer to an abort request: the run asked for has ended
 * (`ended`), the window runs no such run (`gone`: it ended before, or the
 * problem's run is a later one), or it is still under way (`running`).
 */
export type CacheAbortOutcome = 'ended' | 'gone' | 'running';

/** Whether a value is an answer to an abort request (the main process checks what the renderer sends). */
export function isCacheAbortOutcome(v: unknown): v is CacheAbortOutcome {
  return v === 'ended' || v === 'gone' || v === 'running';
}

/**
 * One item of View ▸ Manage Cache and Autosave Files (main/cache-files.ts):
 * one thing the user would name, which may be several files or folders
 * (the saved searches of a problem's starts, the rescue copy and its
 * record). The main process names it and lists its files; the renderer
 * deletes it by its id, never by a path.
 */
export interface CacheItem {
  /** Stable while the item's files are: what `deleteCacheItem` takes. */
  id: string;
  kind: CacheItemKind;
  /** Its name for people: "Paused sliding solve of Block 15.xmpuzzle". */
  title: string;
  /** What it is, what made it and what deleting it does, in a sentence or three. */
  about: string;
  /** The bytes of all its files. */
  bytes: number;
  /** The puzzle file it belongs to; null when it has none or it is not known. */
  puzzle: string | null;
  /** Whether that file is there now (false when it is not known): Open opens it, or asks where it went. */
  puzzleThere: boolean;
  /** The puzzle's name when it has no file (a puzzle never saved); null when not known. */
  puzzleName: string | null;
  /** The problem it was solving; null when not known or not a solve's. */
  problem: string | null;
  /** When it was made and last written (ms since 1970). */
  created: number;
  modified: number;
  /** Every file it is, by its full path (at most a thousand). */
  files: string[];
  /** The files beyond those listed. */
  moreFiles: number;
  /** Its folders, full paths (a search's as solve.searchFolders names them): which problem it is. */
  folders: string[];
  /** What state it is in (`solving` while a running solve uses it). */
  state: CacheItemState;
  /** The running solve that uses it; null when none does. */
  run: CacheItemRun | null;
  /**
   * The running solve that holds it without writing it: the saved search a
   * switch carries the solve on from (Kept), which that solve's Abort goes
   * back to and its new search may delete. It is not deleted while that
   * solve runs, nor by its Abort and Delete.
   */
  heldBy?: CacheItemRun;
  /**
   * The half-built moves of a paused sliding search, one per folder that
   * has one (what a pause kept of the move it cut short: sliding.halfBuilt,
   * asked of an engine); absent or empty with none, and never while a
   * running solve uses or holds the item.
   */
  halfBuilt?: CacheHalfBuilt[];
}

/** A half-built move of a cache item's folder (sliding.halfBuilt's folder, move and bytes). */
export interface CacheHalfBuilt {
  folder: string;
  /** The move (both ends' depths, and one). */
  move: number;
  /** What it takes on the disk, which dropping it frees. */
  bytes: number;
}

/** What a window tells of the search folders its problem saved (solve.searchFolders). */
export interface CacheLink {
  /** Full paths, as solve.searchFolders gave them. */
  folders: string[];
  /** The document's file, or null for a puzzle without one. */
  path: string | null;
  /** The name the top bar shows. */
  name: string;
  /** The problem's name (its label when it has none). */
  problem: string;
}

/** Whether a value is a cache link (the main process checks what the renderer sends). */
export function isCacheLink(v: unknown): v is CacheLink {
  if (typeof v !== 'object' || v === null) {
    return false;
  }
  const l = v as Record<string, unknown>;
  return (
    Array.isArray(l.folders) &&
    l.folders.every((f) => typeof f === 'string' && f !== '') &&
    (l.path === null || (typeof l.path === 'string' && l.path !== '')) &&
    typeof l.name === 'string' &&
    typeof l.problem === 'string'
  );
}

/** The answer to deleting a cache item: the items now there, or why not. */
export type CacheDeleteResult = { ok: true; items: CacheItem[] } | { ok: false; error: string };

/** The answer to Drop Half-Built Move: the items now there and what the engine freed (sliding.dropHalfBuilt's freedBytes), or why not. */
export type CacheDropResult =
  { ok: true; items: CacheItem[]; freedBytes: number } | { ok: false; error: string };

/**
 * Why a save backup was kept (main/save-backups.ts): File ▸ Save, Save As,
 * the cleanup save on open, or the file as it was before a save wrote over
 * it (it differed from the newest backup of its path: a BurrTools file, one
 * changed outside the app, one never backed up).
 */
export type BackupReason = 'save' | 'saveAs' | 'fixOnOpen' | 'before';

/** The reasons a window gives for a write of the puzzle file (`before` is the main process's own). */
export type SaveReason = Exclude<BackupReason, 'before'>;

const SAVE_REASONS = ['save', 'saveAs', 'fixOnOpen'] as const satisfies readonly SaveReason[];
const BACKUP_REASONS = [...SAVE_REASONS, 'before'] as const satisfies readonly BackupReason[];

/** Whether a value is a reason a window gives for a write of the puzzle file. */
export function isSaveReason(v: unknown): v is SaveReason {
  return oneOf(SAVE_REASONS, v);
}

/**
 * What a save backup records of what changed at that save: the changes
 * list (document.changes) as the engine gave it just before the save, and
 * for the cleanup save on open the open report's repairs. The words are
 * the engine's, as the unsaved mark's list showed them.
 */
export interface BackupChanges {
  /** document.changes's entries; null when there is no list (a `before`, or it could not be asked). */
  entries: ChangeEntry[] | null;
  /** How many entries the list left out (its `more`). */
  more: number;
  /** What the list compared with (the file as opened or saved, a rescue copy's file…); null with no list. */
  origin: ChangeOrigin | null;
  /**
   * A cleanup save on open (`fixOnOpen`), or a later save that writes what a
   * failed one could not: what opening the file repaired (Snapshot.repairs);
   * else empty.
   */
  repairs: Repair[];
}

/** A save backup's record (`<time>-<n>.json` beside its bytes): when, why, by which version, what changed. */
export interface BackupRecord extends BackupChanges {
  /** When it was kept (ms since 1970). */
  time: number;
  reason: BackupReason;
  /** The app's version that kept it. */
  version: string;
  /** The bytes kept, and their SHA-256 (hex). */
  size: number;
  sha256: string;
}

/** One backup in the list of a file's (View ▸ Manage Save Files). */
export interface BackupEntry {
  /** `<file id>/<time>-<n>`: what readSaveBackup and deleteSaveBackup take. */
  id: string;
  /** When it was kept (ms since 1970): its record's, or its file's when the record cannot be read. */
  time: number;
  /** Null when its record cannot be read (it lists, opens and is swept by its file's time). */
  reason: BackupReason | null;
  version: string | null;
  /** The bytes of its file. */
  size: number;
  /** The first line of what changed ("Notes: changed", or a repair's words); null for none. */
  first: string | null;
  /** How many lines say what changed (the entries and those the list left out, or the repairs). */
  lines: number;
}

/** A puzzle file's backups (one folder each, by a hash of its path). */
export interface BackupFile {
  /** Its folder's name, 16 hex digits: what deleteFileBackups takes. */
  id: string;
  /** The file's full path as it was last backed up; null when its record cannot be read. */
  path: string | null;
  /** Its name ('' when not known). */
  name: string;
  /** Whether a file is at that path now (a gone file's backups list, and open as a copy). */
  present: boolean;
  /** Whether that file's bytes are its newest backup's: the newest is the current version. */
  current: boolean;
  /** The bytes of all its backups. */
  bytes: number;
  /** Its backups, the newest first. */
  backups: BackupEntry[];
}

/** One backup to open: its file (granted to the window: document.open's `path`), the file it is of, its record. */
export interface BackupCopy {
  /** The backup's bytes on disk (a .xmpuzzle file in the backups' folder). */
  file: string;
  /** The puzzle file it is a backup of (document.open's `as` for Restore); null when not known. */
  path: string | null;
  name: string;
  /** Null when its record cannot be read. */
  record: BackupRecord | null;
}

/**
 * A save backup opened as a file (File ▸ Open, the system, a drop, Open
 * Recent): it is never a document's own file, so it opens as an untitled
 * copy named after the file it is a backup of ('' when not known) and the
 * backup's time (null when not known), as Open as Copy's.
 */
export interface BackupAt {
  name: string;
  time: number | null;
}

/** How a save backup's keep ended: the backup's id, null when none was needed (the same bytes, or no file), or why not. */
export type BackupKept = { ok: true; kept: string | null } | { ok: false; error: string };

/** The answer to deleting a backup or a file's: the files now listed, or why not. */
export type BackupDeleteResult = { ok: true; files: BackupFile[] } | { ok: false; error: string };

/** The most entries or repairs a backup's record keeps (the engine's list gives 100 by default). */
export const MAX_BACKUP_LINES = 1000;
/** The longest text a record's entry keeps (the engine's subjects are at most 80 bytes, its texts 160). */
const MAX_BACKUP_TEXT = 1000;

const shortText = (v: unknown, max = MAX_BACKUP_TEXT): v is string =>
  typeof v === 'string' && v.length <= max;
const count = (v: unknown): v is number => Number.isSafeInteger(v) && (v as number) >= 0;

/** A changes list's entry as it may be kept, its known fields alone; null when it is not one. */
function changeEntryOf(v: unknown): ChangeEntry | null {
  if (typeof v !== 'object' || v === null) {
    return null;
  }
  const e = v as Record<string, unknown>;
  if (
    !oneOf(CHANGE_ENTRY_KIND_VALUES, e.kind) ||
    !oneOf(CHANGE_SEVERITY_VALUES, e.severity) ||
    !shortText(e.subject) ||
    !shortText(e.text)
  ) {
    return null;
  }
  const out: ChangeEntry = { kind: e.kind, severity: e.severity, subject: e.subject, text: e.text };
  for (const k of ['problem', 'shape', 'color'] as const) {
    const id = e[k];
    if (shortText(id, 100)) {
      out[k] = id;
    }
  }
  for (const k of ['edits', 'moves', 'bytes'] as const) {
    const n = e[k];
    if (count(n)) {
      out[k] = n;
    }
  }
  if (
    Array.isArray(e.folders) &&
    e.folders.length <= 100 &&
    e.folders.every((f) => shortText(f, 4096))
  ) {
    out.folders = [...e.folders];
  }
  return out;
}

/** A repair as it may be kept; null when it is not one. */
function repairOf(v: unknown): Repair | null {
  if (typeof v !== 'object' || v === null) {
    return null;
  }
  const r = v as Record<string, unknown>;
  return oneOf(REPAIR_KIND_VALUES, r.kind) &&
    oneOf(REPAIR_CLASS_VALUES, r.cls) &&
    count(r.count) &&
    shortText(r.text)
    ? { kind: r.kind, cls: r.cls, count: r.count, text: r.text }
    : null;
}

/** Those of a list that are well formed, at most MAX_BACKUP_LINES of them. */
function wellFormed<T>(v: unknown, of: (x: unknown) => T | null): T[] {
  if (!Array.isArray(v)) {
    return [];
  }
  const out: T[] = [];
  for (const x of v.slice(0, MAX_BACKUP_LINES)) {
    const t = of(x);
    if (t !== null) {
      out.push(t);
    }
  }
  return out;
}

/**
 * What changed at a save as a backup keeps it, from what a window sent (or
 * a record read back): the well-formed entries and repairs alone, the rest
 * dropped. Never refused whole: the bytes matter more than the record, so a
 * list that is not one is kept as none.
 */
export function backupChangesOf(v: unknown): BackupChanges {
  const c = typeof v === 'object' && v !== null ? (v as Record<string, unknown>) : {};
  const entries = Array.isArray(c.entries) ? wellFormed(c.entries, changeEntryOf) : null;
  return {
    entries,
    more: entries !== null && count(c.more) ? c.more : 0,
    origin: entries !== null && oneOf(CHANGE_ORIGIN_VALUES, c.origin) ? c.origin : null,
    repairs: wellFormed(c.repairs, repairOf),
  };
}

/** A backup's record read back from disk, or null when its own fields are not well formed. */
export function backupRecordOf(v: unknown): BackupRecord | null {
  if (typeof v !== 'object' || v === null) {
    return null;
  }
  const r = v as Record<string, unknown>;
  if (
    !count(r.time) ||
    !oneOf(BACKUP_REASONS, r.reason) ||
    !shortText(r.version, 100) ||
    !count(r.size) ||
    typeof r.sha256 !== 'string' ||
    !/^[0-9a-f]{64}$/.test(r.sha256)
  ) {
    return null;
  }
  return {
    ...backupChangesOf(r),
    time: r.time,
    reason: r.reason,
    version: r.version,
    size: r.size,
    sha256: r.sha256,
  };
}

/** How much a line of the app's log matters (main/app-log.ts); DEBUG only while Debug logging is on. */
export type LogLevel = 'DEBUG' | 'INFO' | 'WARN' | 'ERROR';

/** One line of the app's log, as the file has it (its time, level and source in it). */
export interface LogEntry {
  line: string;
  level: LogLevel;
}

/** What the Log File Manager asks for: a page of the lines that match, newest first. */
export interface LogQuery {
  /** The matches skipped (the lines already shown). */
  offset: number;
  /** The lines wanted (default 100, at most 1000). */
  limit?: number;
  /** Only the errors and warnings. */
  errorsOnly: boolean;
  /** Only the lines with this text in them, any case ('' every line). */
  search: string;
}

/** Whether a value is a log query (the main process checks what the renderer sends). */
export function isLogQuery(v: unknown): v is LogQuery {
  if (typeof v !== 'object' || v === null) {
    return false;
  }
  const q = v as Record<string, unknown>;
  return (
    typeof q.offset === 'number' &&
    Number.isInteger(q.offset) &&
    q.offset >= 0 &&
    (q.limit === undefined || (typeof q.limit === 'number' && Number.isInteger(q.limit))) &&
    typeof q.errorsOnly === 'boolean' &&
    typeof q.search === 'string' &&
    q.search.length <= 1000
  );
}

/** A page of the app's log (the current file), newest first. */
export interface LogPage {
  entries: LogEntry[];
  /** The matches skipped before the first entry. */
  offset: number;
  /** The lines that match, in all. */
  matches: number;
  /** The lines of the current file, in all. */
  lines: number;
  /** More matches after these (Load more messages…). */
  more: boolean;
  /** The current file's size in bytes. */
  bytes: number;
  /** There is an older, compressed file too (Export includes it). */
  archived: boolean;
  /** The current file's full path. */
  file: string;
  /** Debug logging is on (Settings ▸ General): the file grows to a larger size. */
  debug: boolean;
  /** The size in bytes past which the file is compressed and a new one begun. */
  limit: number;
  /** Why the log could not be written or read lately; null when all is well. */
  error: string | null;
}

/** What Export… offers: all of the log (the compressed file's lines too), or its newest lines. */
export interface LogExportSizes {
  /** The lines of all of the log. */
  lines: number;
  /** Its bytes, as plain text. */
  bytes: number;
  /** The newest lines offered on their own (at most 100: fewer in a shorter log). */
  tailLines: number;
  /** Their bytes. */
  tailBytes: number;
}

/** The answer to Copy Diagnostics: the report's size on the clipboard, or why not. */
export type DiagnosticsResult = { ok: true; bytes: number } | { ok: false; error: string };

/** The answer to exporting the log: where it went, or why not. */
export type LogExportResult =
  { ok: true; path: string } | { ok: false; canceled: true } | { ok: false; error: string };

/** The website: the app's help links are its pages (the demo's are its own site's). */
export const SITE_ORIGIN = 'https://shapelogic.xyz';

/**
 * The links of the Help menu, the research page on tilted trays (the Tilt
 * & tolerance section's link), the guide's page on an engine that does
 * not start (the engine's dialog) and its section on the sliding search
 * types (About the Search Types): a page of the site by its path, or an
 * address elsewhere. The renderer names a link, never a URL; the main
 * process opens only these (shell.openExternal), and the demo opens its
 * own site's (cleanup item 12.3: the table was written in four places).
 * The site's pages must exist (site/tests/help-urls.test.mjs).
 */
export const HELP_URLS = {
  guide: '/docs/',
  tutorial: '/docs/getting-started/',
  // the About page's link to the author's GitHub page
  author: 'https://github.com/hypnoz/',
  // the Log File Manager's link for reporting a problem
  issues: 'https://github.com/shapelogicxyz/shapelogic/issues',
  // the Tilt & tolerance section's link: the research page on tilted trays
  tilted: '/research/tilted-square-geometry.html',
  // the engine's dialog when it cannot start (cleanup item 2.9)
  troubleshooting: '/docs/windows-troubleshooting/',
  // About the Search Types' link: the sliding page's choice of a search
  searchTypes: '/docs/puzzle-types/sliding/#which-search-to-use',
} as const satisfies Record<string, string>;

/** A help link's name. */
export type HelpLink = keyof typeof HELP_URLS;

/** Whether a value names a help link. */
export function isHelpLink(v: unknown): v is HelpLink {
  return typeof v === 'string' && Object.hasOwn(HELP_URLS, v);
}

/** A help link's address: a page of the site at `origin` (the website's by default), or its own. */
export function helpUrl(link: HelpLink, origin: string = SITE_ORIGIN): string {
  return new URL(HELP_URLS[link], origin).toString();
}

/**
 * What the update check found (main/updates.ts): the latest release
 * (`v1.4`) newer than this version, with its notes (Markdown, '' when it
 * has none), the same or older, or no answer.
 */
export type UpdateResult =
  | { status: 'newer'; current: string; latest: string; notes: string }
  | { status: 'current'; current: string; latest: string }
  | { status: 'error'; current: string; error: string };

/** The kinds of file the open dialog asks for (a Puzzlecad file is imported and exported). */
export const OPEN_KINDS = ['puzzle', 'paused', 'ps3d', 'scad'] as const;

/** The kinds of file an export writes (through `writeExport`). */
export const EXPORT_KINDS = ['image', 'vector', 'stl', 'glb', 'scad', 'moves'] as const;

/** A kind of file the open dialog asks for. */
export type OpenKind = (typeof OPEN_KINDS)[number];

/** A kind of file an export writes. */
export type ExportKind = (typeof EXPORT_KINDS)[number];

/** The kinds of file the dialogs ask for. */
export type FileKind = OpenKind | ExportKind;

/** Whether a value is in a list of strings. */
function oneOf<T extends string>(list: readonly T[], v: unknown): v is T {
  return typeof v === 'string' && (list as readonly string[]).includes(v);
}

/** Whether a value is a kind of file. */
export function isFileKind(v: unknown): v is FileKind {
  return oneOf(OPEN_KINDS, v) || oneOf(EXPORT_KINDS, v);
}

/** Whether a kind of file is an export's. */
export function isExportKind(v: unknown): v is ExportKind {
  return oneOf(EXPORT_KINDS, v);
}

/** Whether a kind of file is one the open dialog asks for. */
export function isOpenKind(v: unknown): v is OpenKind {
  return oneOf(OPEN_KINDS, v);
}

/** A record of the rescue copy: what it stands for. */
export interface RescueInfo {
  /** The document's file, or null for a puzzle without one. */
  path: string | null;
  /** The name the top bar showed. */
  name: string;
  /** The engine's revision it was taken at. */
  revision: number;
  /** When it was written (ms since 1970). */
  time: number;
  /**
   * The comparison with the saved file, as the engine gave it with the copy
   * (document.saveRescue's `base`, opaque, at most 1 MiB): document.open
   * takes it back, so the reopened document lists the changes it had.
   * Absent when the engine did not know them, in a record of an earlier
   * version, or when the record does not match the copy; written by the
   * main process alone (a window's own is not kept).
   */
  base?: string;
  /**
   * The question the document's first save still asked (document.saveRescue's
   * `firstSave`), kept when the record has no `base` (none known, or past
   * 1 MiB), which carries it otherwise: document.open takes it back, so the
   * reopened document's first save asks it too. Written by the main process
   * alone.
   */
  firstSave?: FirstSave;
}

/** A rescue copy on disk: its file (document.open's `path`) and its record. */
export interface RescueCopy {
  file: string;
  info: RescueInfo;
}

/**
 * How a rescue copy's write ended: written, or why not (the engine's errc:
 * invalid_state while a solve runs or once another document is open,
 * disconnected while it restarts; io_error when a file could not be written).
 */
export type RescueWritten = { ok: true } | { ok: false; errc: string; message: string };

/** What the renderer stores in the main process's store, by key. */
export interface StoredState {
  prefs?: Record<string, unknown>;
  layout?: Record<string, unknown>;
}

/**
 * The Play tab's goal picture, for its window of its own: an SVG drawing
 * with its styles written into it (no stylesheet, no script, nothing
 * fetched), its size, the window's title and its background color.
 */
export interface GoalPicture {
  title: string;
  svg: string;
  /** The drawing's size in pixels: the window's first size keeps its shape. */
  width: number;
  height: number;
  /** A CSS color: `#rrggbb` or `rgb(…)`. */
  background: string;
  /** The dark theme is in use: the GOAL caption above the drawing is white, else black. */
  dark: boolean;
}

/** The largest goal drawing taken, in characters (pieces' pictures are in it). */
export const GOAL_SVG_MAX = 32 * 1024 * 1024;

/** True for a goal picture the goal window takes (it comes from the page: checked). */
export function isGoalPicture(v: unknown): v is GoalPicture {
  if (typeof v !== 'object' || v === null) {
    return false;
  }
  const p = v as Record<string, unknown>;
  const size = (n: unknown): boolean => typeof n === 'number' && n >= 1 && n <= 100_000;
  return (
    typeof p.title === 'string' &&
    p.title.length <= 300 &&
    typeof p.svg === 'string' &&
    p.svg.startsWith('<svg') &&
    p.svg.length <= GOAL_SVG_MAX &&
    size(p.width) &&
    size(p.height) &&
    typeof p.background === 'string' &&
    /^(#[0-9a-f]{6}|rgba?\([0-9., ]+\))$/i.test(p.background) &&
    typeof p.dark === 'boolean'
  );
}

/** The height of the goal window's GOAL caption above the drawing, in pixels. */
const GOAL_CAPTION = 30;

/**
 * The goal window's page: GOAL in bold above the drawing, which is an
 * image (so nothing in it can run or fetch) that fills the rest of the
 * window, kept in shape, under a policy that allows only that image and
 * the page's own style.
 */
export function goalPage(p: GoalPicture): string {
  const esc = (t: string): string =>
    t.replace(
      /[&<>"]/g,
      (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' })[c] ?? c,
    );
  const ink = p.dark ? '#ffffff' : '#000000';
  return (
    '<!doctype html><html><head><meta charset="utf-8">' +
    `<meta http-equiv="Content-Security-Policy" content="default-src 'none'; img-src data:; style-src 'unsafe-inline'">` +
    `<title>${esc(p.title)}</title>` +
    `<style>html,body{margin:0;height:100%;overflow:hidden;background:${p.background}}` +
    `body{display:flex;flex-direction:column}` +
    `h1{flex:none;box-sizing:border-box;height:${String(GOAL_CAPTION)}px;margin:0;padding:12px 12px 0;font:bold 18px/18px system-ui,-apple-system,"Segoe UI",sans-serif;letter-spacing:.08em;text-align:center;color:${ink};user-select:none}` +
    `img{display:block;flex:1 1 auto;min-height:0;box-sizing:border-box;width:100%;padding:12px;object-fit:contain;user-select:none;-webkit-user-drag:none}</style>` +
    `</head><body><h1>GOAL</h1><img alt="${esc(p.title)}" src="data:image/svg+xml;base64,${toBase64(new TextEncoder().encode(p.svg))}"></body></html>`
  );
}

/** The goal window's first content size: the drawing's shape under its caption, at most `max` pixels across or down. */
export function goalWindowSize(p: GoalPicture, max = 640): { width: number; height: number } {
  const pad = 24;
  const k = Math.min(1, (max - pad) / p.width, (max - pad - GOAL_CAPTION) / p.height);
  return {
    width: Math.max(220, Math.round(p.width * k + pad)),
    height: Math.max(160, Math.round(p.height * k + pad + GOAL_CAPTION)),
  };
}

/** How an export's file was written: or why not (`writeExport`, `writeFolderExport`). */
export type WriteResult = { ok: true } | { ok: false; error: string };

/** The platform and the version the preload reads at once (`sl:app-info`); null for a page not the app's. */
export type AppInfo = { platform: string; version: string } | null;

/**
 * Every IPC channel between the renderer and the main process, by name
 * (cleanup item 12.2): its kind, its arguments and its result.
 * - `send`: renderer to main (ipcRenderer.send, ipcMain.on), no answer;
 * - `sync`: renderer to main, answered at once (sendSync);
 * - `invoke`: renderer to main, answered (ipcRenderer.invoke,
 *   ipcMain.handle); `result` is what main answers, a window that is not
 *   the app's too (main/ipc/register.ts's `handle` gives each channel's refusal);
 * - `event`: main to renderer (webContents.send, ipcRenderer.on).
 * The preload sends only through these types and main registers through
 * them; `APP_CHANNELS` is the same table as data, which the unit tests
 * hold to what main registers and the preload uses. Main checks every
 * argument it is sent: the renderer is not trusted.
 */
export interface AppChannels {
  // the engine's bridge (bridge.ts)
  'sl:call': { kind: 'send'; args: [request: BridgeRequest] };
  'sl:message': { kind: 'event'; args: [message: BridgeMessage] };
  // the menus, the window, its file and the settings
  'sl:app-info': { kind: 'sync'; args: []; result: AppInfo };
  'sl:command': { kind: 'event'; args: [command: AppCommand] };
  'sl:menu-state': { kind: 'send'; args: [state: MenuState] };
  'sl:read-only': { kind: 'event'; args: [readOnly: boolean] };
  'sl:prefs': { kind: 'event'; args: [prefs: Record<string, unknown>] };
  'sl:load-state': { kind: 'invoke'; args: []; result: StoredState | null };
  'sl:save-state': {
    kind: 'send';
    args: [key: keyof StoredState, value: Record<string, unknown>];
  };
  'sl:recent-add': { kind: 'send'; args: [path: string] };
  'sl:recent-remove': { kind: 'send'; args: [path: string] };
  'sl:new-window': { kind: 'send'; args: [] };
  'sl:claim-path': { kind: 'invoke'; args: [path: string]; result: boolean };
  'sl:dropped': { kind: 'send'; args: [path: string] };
  'sl:help': { kind: 'send'; args: [link: HelpLink] };
  'sl:goal-window': { kind: 'send'; args: [picture: GoalPicture, raise: boolean] };
  'sl:close-window': { kind: 'send'; args: [] };
  'sl:close-taken': { kind: 'send'; args: [] };
  'sl:close-canceled': { kind: 'send'; args: [] };
  'sl:close-waits': { kind: 'send'; args: [] };
  'sl:engine-ready': { kind: 'send'; args: [] };
  'sl:engine-retry': { kind: 'send'; args: [] };
  'sl:command-held': { kind: 'send'; args: [command: AppCommandName, dropped: boolean] };
  // the dialogs and the exports
  'sl:choose-open': { kind: 'invoke'; args: [kind: OpenKind]; result: string | null };
  'sl:choose-save': { kind: 'invoke'; args: [kind: FileKind, name: string]; result: string | null };
  'sl:write-export': {
    kind: 'invoke';
    args: [path: string, data: Uint8Array];
    result: WriteResult;
  };
  'sl:choose-folder': { kind: 'invoke'; args: [save: boolean]; result: string | null };
  'sl:existing-exports': {
    kind: 'invoke';
    args: [folder: string, names: readonly string[]];
    result: number;
  };
  'sl:write-folder-export': {
    kind: 'invoke';
    args: [folder: string, name: string, data: Uint8Array];
    result: WriteResult;
  };
  // the rescue copy
  'sl:rescue-write': { kind: 'invoke'; args: [info: RescueInfo]; result: RescueWritten | null };
  'sl:rescue-read': { kind: 'invoke'; args: []; result: RescueCopy | null };
  'sl:rescue-clear': { kind: 'invoke'; args: []; result: null };
  // the update check
  'sl:check-updates': { kind: 'invoke'; args: [auto: boolean]; result: UpdateResult | null };
  'sl:skip-update': { kind: 'send'; args: [version: string] };
  'sl:open-releases': { kind: 'send'; args: [] };
  // the command line tool
  'sl:cli-info': { kind: 'invoke'; args: []; result: CliToolResult };
  'sl:cli-install': { kind: 'invoke'; args: []; result: CliToolResult };
  'sl:cli-uninstall': { kind: 'invoke'; args: []; result: CliToolResult };
  // the cache folder and the cache manager
  'sl:cache-folder': { kind: 'invoke'; args: []; result: CacheFolderInfo | null };
  'sl:cache-choose': { kind: 'invoke'; args: [useDefault: boolean]; result: CacheChoice | null };
  'sl:cache-finish': { kind: 'invoke'; args: [action: CacheAction]; result: CacheResult | null };
  'sl:cache-items': { kind: 'invoke'; args: []; result: CacheItem[] | null };
  'sl:cache-items-start': { kind: 'invoke'; args: []; result: CacheItem[] | null };
  'sl:cache-delete': { kind: 'invoke'; args: [id: string]; result: CacheDeleteResult | null };
  'sl:cache-link': { kind: 'send'; args: [link: CacheLink] };
  // the running searches (docs/PLAN_FINISHED/SLIDE-PAUSE-KEEP-WORK-PLAN.md, F.2)
  'sl:cache-items-update': { kind: 'invoke'; args: []; result: CacheItem[] | null };
  'sl:cache-runs': { kind: 'send'; args: [runs: CacheRun[]] };
  'sl:cache-abort-delete': {
    kind: 'invoke';
    args: [id: string];
    result: CacheDeleteResult | null;
  };
  'sl:cache-drop-half-built': {
    kind: 'invoke';
    args: [id: string];
    result: CacheDropResult | null;
  };
  'sl:cache-show': { kind: 'send'; args: [window: number, problem: string] };
  'sl:cache-request': { kind: 'event'; args: [request: CacheRequest] };
  'sl:cache-aborted': { kind: 'send'; args: [token: number, outcome: CacheAbortOutcome] };
  // the offload folder (decision 0050), and what the cache folder takes of its disk
  'sl:offload-folder': { kind: 'invoke'; args: []; result: OffloadFolderInfo | null };
  'sl:offload-choose': { kind: 'invoke'; args: [off: boolean]; result: OffloadChoice | null };
  'sl:cache-use': { kind: 'invoke'; args: []; result: DiskUse | null };
  // the save backups (main/save-backups.ts): kept around a save, listed, read and deleted by id
  'sl:backup-before': { kind: 'invoke'; args: [path: string]; result: BackupKept | null };
  'sl:backup-keep': {
    kind: 'invoke';
    args: [path: string, reason: SaveReason, changes: BackupChanges];
    result: BackupKept | null;
  };
  'sl:backup-list': { kind: 'invoke'; args: []; result: BackupFile[] | null };
  'sl:backup-read': { kind: 'invoke'; args: [id: string]; result: BackupCopy | null };
  'sl:backup-delete': { kind: 'invoke'; args: [id: string]; result: BackupDeleteResult | null };
  'sl:backup-delete-file': {
    kind: 'invoke';
    args: [file: string];
    result: BackupDeleteResult | null;
  };
  'sl:backup-record': { kind: 'invoke'; args: [id: string]; result: BackupRecord | null };
  'sl:backup-open-copy': { kind: 'invoke'; args: [id: string]; result: boolean };
  'sl:backup-at': { kind: 'invoke'; args: [path: string]; result: BackupAt | null };
  // the log manager and the diagnostics
  'sl:log-page': { kind: 'invoke'; args: [query: LogQuery]; result: LogPage | null };
  'sl:log-clear': { kind: 'invoke'; args: []; result: null };
  'sl:log-closed': { kind: 'invoke'; args: []; result: null };
  'sl:log-sizes': { kind: 'invoke'; args: []; result: LogExportSizes | null };
  'sl:log-export': { kind: 'invoke'; args: [lines?: number]; result: LogExportResult | null };
  'sl:diagnostics-copy': { kind: 'invoke'; args: []; result: DiagnosticsResult | null };
  'sl:diagnostics-save': { kind: 'invoke'; args: []; result: LogExportResult | null };
}

/** A channel's name. */
export type AppChannel = keyof AppChannels;

/** The channels of a kind. */
export type ChannelOf<K extends AppChannels[AppChannel]['kind']> = {
  [C in AppChannel]: AppChannels[C]['kind'] extends K ? C : never;
}[AppChannel];

/** What a channel carries. */
export type ChannelArgs<C extends AppChannel> = AppChannels[C]['args'];

/** What a `sync` or `invoke` channel answers. */
export type ChannelResult<C extends ChannelOf<'sync' | 'invoke'>> = AppChannels[C] extends {
  result: infer R;
}
  ? R
  : never;

/** The table as data: each channel's kind (the compiler holds it to AppChannels, both ways). */
export const APP_CHANNELS = {
  'sl:call': 'send',
  'sl:message': 'event',
  'sl:app-info': 'sync',
  'sl:command': 'event',
  'sl:menu-state': 'send',
  'sl:read-only': 'event',
  'sl:prefs': 'event',
  'sl:load-state': 'invoke',
  'sl:save-state': 'send',
  'sl:recent-add': 'send',
  'sl:recent-remove': 'send',
  'sl:new-window': 'send',
  'sl:claim-path': 'invoke',
  'sl:dropped': 'send',
  'sl:help': 'send',
  'sl:goal-window': 'send',
  'sl:close-window': 'send',
  'sl:close-taken': 'send',
  'sl:close-canceled': 'send',
  'sl:close-waits': 'send',
  'sl:engine-ready': 'send',
  'sl:engine-retry': 'send',
  'sl:command-held': 'send',
  'sl:choose-open': 'invoke',
  'sl:choose-save': 'invoke',
  'sl:write-export': 'invoke',
  'sl:choose-folder': 'invoke',
  'sl:existing-exports': 'invoke',
  'sl:write-folder-export': 'invoke',
  'sl:rescue-write': 'invoke',
  'sl:rescue-read': 'invoke',
  'sl:rescue-clear': 'invoke',
  'sl:check-updates': 'invoke',
  'sl:skip-update': 'send',
  'sl:open-releases': 'send',
  'sl:cli-info': 'invoke',
  'sl:cli-install': 'invoke',
  'sl:cli-uninstall': 'invoke',
  'sl:cache-folder': 'invoke',
  'sl:cache-choose': 'invoke',
  'sl:cache-finish': 'invoke',
  'sl:cache-items': 'invoke',
  'sl:cache-items-start': 'invoke',
  'sl:cache-delete': 'invoke',
  'sl:cache-link': 'send',
  'sl:cache-items-update': 'invoke',
  'sl:cache-runs': 'send',
  'sl:cache-abort-delete': 'invoke',
  'sl:cache-drop-half-built': 'invoke',
  'sl:cache-show': 'send',
  'sl:cache-request': 'event',
  'sl:cache-aborted': 'send',
  'sl:offload-folder': 'invoke',
  'sl:offload-choose': 'invoke',
  'sl:cache-use': 'invoke',
  'sl:backup-before': 'invoke',
  'sl:backup-keep': 'invoke',
  'sl:backup-list': 'invoke',
  'sl:backup-read': 'invoke',
  'sl:backup-delete': 'invoke',
  'sl:backup-delete-file': 'invoke',
  'sl:backup-record': 'invoke',
  'sl:backup-open-copy': 'invoke',
  'sl:backup-at': 'invoke',
  'sl:log-page': 'invoke',
  'sl:log-clear': 'invoke',
  'sl:log-closed': 'invoke',
  'sl:log-sizes': 'invoke',
  'sl:log-export': 'invoke',
  'sl:diagnostics-copy': 'invoke',
  'sl:diagnostics-save': 'invoke',
} as const satisfies { [C in AppChannel]: AppChannels[C]['kind'] };

/** What the preload exposes as `window.slApp`. */
export interface SlApp {
  /** The platform (`process.platform`): the menus' keys differ on macOS. */
  readonly platform: string;
  /** The app's version. */
  readonly version: string;
  /** The app keeps a log (View ▸ Log File Manager…; not the demo): the warnings' View Logs opens it. */
  readonly keepsLog: boolean;
  /** Listens to the menus' commands; returns the unsubscribe. */
  onCommand(handler: (command: AppCommand) => void): () => void;
  /** The menus show this. */
  setMenuState(state: MenuState): void;
  /** The open dialog; null when canceled. */
  chooseOpen(kind: OpenKind): Promise<string | null>;
  /** The save dialog with a name proposed; null when canceled. */
  chooseSave(kind: FileKind, name: string): Promise<string | null>;
  /**
   * Writes an export's bytes to a path the save dialog gave for an export
   * kind (once); rejects with the reason when it could not (a read-only
   * file, a full disk, a path no dialog gave).
   */
  writeExport(path: string, data: Uint8Array): Promise<void>;
  /**
   * The folder dialog (a solution's STL files, several shapes'); null when
   * canceled. `save`: the files are written as soon as it is chosen, and
   * its button says Save rather than Open.
   */
  chooseFolder(save?: boolean): Promise<string | null>;
  /** How many of these files the folder the folder dialog gave has already. */
  existingExports(folder: string, names: readonly string[]): Promise<number>;
  /**
   * Writes a solution piece's STL file into the folder the folder dialog
   * gave last, by a name as the engine's export.solutionPieces names it;
   * rejects with the reason when it could not.
   */
  writeFolderExport(folder: string, name: string, data: Uint8Array): Promise<void>;
  /** The path of a file dropped on the window (Electron's webUtils), or '' when it has none. */
  pathOf(file: File): string;
  /** The stored settings and layouts, as the last session left them. */
  loadState(): Promise<StoredState>;
  /** Stores one key (written to disk soon after). */
  saveState(key: keyof StoredState, value: Record<string, unknown>): void;
  /** A file was opened or saved: first in Open Recent. */
  addRecent(path: string): void;
  /** A recent file that could not be opened: out of the list. */
  removeRecent(path: string): void;
  /**
   * Writes the rescue copy with its record: the window's engine writes the
   * document it holds (document.saveRescue at `info.revision`, cleanup item
   * 10.11), so the document never crosses IPC.
   */
  writeRescue(info: RescueInfo): Promise<RescueWritten>;
  /** The rescue copy (its file, which the window may then open), or null when there is none. */
  readRescue(): Promise<RescueCopy | null>;
  /** Removes the rescue copy (saved, or its changes given up). */
  clearRescue(): Promise<void>;
  /** File ▸ New Window: the main process opens another window (decision 0036). */
  newWindow(): void;
  /**
   * The window opened this file (Open, Open Recent, a drop, the rescue
   * copy's Reopen): it holds it, read-only when another window owns it.
   * Resolves with whether it holds it read-only (false for a file it was
   * not handed: not held); the window has heard `onReadOnly` by then.
   */
  claimPath(path: string): Promise<boolean>;
  /**
   * Listens to whether the window holds its file read-only (another
   * window owns it: Save is Save As); called at once with the state now.
   * Returns the unsubscribe.
   */
  onReadOnly(handler: (readOnly: boolean) => void): () => void;
  /** Listens to the settings another window changed; returns the unsubscribe. */
  onPrefs(handler: (prefs: Record<string, unknown>) => void): () => void;
  /** Opens a help page in the system's browser. */
  openHelp(link: HelpLink): void;
  /**
   * The Play tab's goal picture in a window of its own, which the user
   * moves and sizes, above this window and closed with it. `raise`: open
   * it (or bring it forward); else only a window open already shows it.
   */
  goalWindow(picture: GoalPicture, raise: boolean): void;
  /**
   * Asks GitHub for the latest release. `auto` (the check at startup)
   * resolves null unless there is a newer release to show: not when the app
   * is not packaged, already checked this run, or that version was skipped.
   */
  checkForUpdates(auto: boolean): Promise<UpdateResult | null>;
  /** Skip This Version: the check at startup no longer shows this one. */
  skipUpdate(version: string): void;
  /** Opens the latest release's page (its downloads) in the system's browser. */
  openReleases(): void;
  /** Where the command line tool is, and whether it is linked into the path. */
  cliToolInfo(): Promise<CliToolInfo>;
  /** Links the tool into the path (the system asks for the administrator's password where it must). */
  installCliTool(): Promise<CliToolResult>;
  /** Removes the link Install made. */
  uninstallCliTool(): Promise<CliToolResult>;
  /** The cache folder in use; null where there is none to choose (the demo). */
  cacheFolder(): Promise<CacheFolderInfo | null>;
  /**
   * The folder dialog for a new cache folder (`useDefault`: no dialog, the
   * default folder): its `ShapeLogic` folder is made and written at once.
   * A `ready` choice waits for `finishCacheFolder`.
   */
  chooseCacheFolder(useDefault: boolean): Promise<CacheChoice>;
  /**
   * Takes the ready choice: moves the data of the folders in use into it or
   * deletes it, then uses it; or, canceled, keeps the folders in use.
   */
  finishCacheFolder(action: CacheAction): Promise<CacheResult>;
  /** What the cache folder's sliding searches take of its disk; null where there is none (the demo). */
  cacheUse(): Promise<DiskUse | null>;
  /** The offload folder; null where there is none to choose (the demo). */
  offloadFolder(): Promise<OffloadFolderInfo | null>;
  /**
   * The folder dialog for the offload folder, its `ShapeLogic` folder made
   * and written at once (`off`: no dialog, no offload folder from now on).
   * What it held stays: the saved searches name their levels there.
   */
  chooseOffloadFolder(off: boolean): Promise<OffloadChoice>;
  /** What the cache folder and the rescue copy hold, newest first; null where there is none (the demo). */
  cacheItems(): Promise<CacheItem[] | null>;
  /**
   * The same, for the notice at the start: the first window of a run to ask
   * gets them, every other ask an empty list (null where there is none).
   */
  cacheItemsAtStart(): Promise<CacheItem[] | null>;
  /**
   * The same, listed again for the cache manager's update while it is open:
   * only the folders running solves use (and used at the last listing) are
   * walked again, the others' files and sizes as they were.
   */
  cacheItemsUpdate(): Promise<CacheItem[] | null>;
  /** Deletes a cache item's files (refused while a running solve uses them: abortAndDeleteCacheItem). */
  deleteCacheItem(id: string): Promise<CacheDeleteResult>;
  /**
   * Abort and Delete: the window running the solve that uses the item is
   * asked to abort it, its end waited for (within the engine's grace),
   * then the item's files deleted; a solve that does not end leaves them.
   */
  abortAndDeleteCacheItem(id: string): Promise<CacheDeleteResult>;
  /**
   * Drop Half-Built Move: the paused search's half-built moves dropped
   * (sliding.dropHalfBuilt, asked of this window's engine), the search
   * kept, then the items listed again with what the engine freed; refused
   * while a solve of it runs ("Pause the solve first").
   */
  dropHalfBuiltCacheItem(id: string): Promise<CacheDropResult>;
  /** These search folders belong to this puzzle and problem: the cache manager names them so. */
  linkCacheFolders(link: CacheLink): void;
  /** The window's runs of sliding and stacking problems under way, all of them (none: an empty list). */
  tellCacheRuns(runs: CacheRun[]): void;
  /** Show Solve: the window running this problem brought forward at its Solver tab. */
  showCacheSolve(window: number, problem: string): void;
  /** Listens to what the main process asks of the window for the cache manager; returns the unsubscribe. */
  onCacheRequest(handler: (request: CacheRequest) => void): () => void;
  /** The answer to an abort request: the run asked for has ended, was not there, or goes on. */
  cacheAborted(token: number, outcome: CacheAbortOutcome): void;
  /**
   * Before a write of the puzzle file at `path` (the window's own, or a
   * Save As's): the file as it is now kept as a `before` backup when it
   * differs from the newest backup of that path. Null where no backups are
   * kept (the demo). A path the window may not save to is refused.
   */
  keepBeforeSave(path: string): Promise<BackupKept | null>;
  /**
   * After the write: the file at `path` backed up as written, with why and
   * what changed (none when its bytes are the newest backup's). Null where
   * no backups are kept (the demo).
   */
  backUpSave(path: string, reason: SaveReason, changes: BackupChanges): Promise<BackupKept | null>;
  /** Every file's backups, the newest saved first (View ▸ Manage Save Files); null where there are none (the demo). */
  saveBackups(): Promise<BackupFile[] | null>;
  /**
   * One backup by its id: its file and the file it is of, which the window
   * may then open (document.open's `path` and `as`); null when it is not there.
   */
  readSaveBackup(id: string): Promise<BackupCopy | null>;
  /** Deletes one backup. */
  deleteSaveBackup(id: string): Promise<BackupDeleteResult>;
  /** Deletes every backup of a file (its id: BackupFile.id). */
  deleteFileBackups(file: string): Promise<BackupDeleteResult>;
  /**
   * One backup's record (what changed at its save), for the details: grants
   * nothing (readSaveBackup does, for Restore); null when it is not there or
   * cannot be read.
   */
  saveBackupRecord(id: string): Promise<BackupRecord | null>;
  /**
   * Open as Copy: the main process opens a new window with the backup as an
   * untitled document (the window is granted its file). False when it is
   * not there, or where there are no backups (the demo).
   */
  openBackupCopy(id: string): Promise<boolean>;
  /**
   * Whether a file the window was handed is a save backup, which opens only
   * as an untitled copy (never as its own file: the main process refuses
   * that): the copy's name and time; null when it is not one, or where
   * there are no backups (the demo).
   */
  saveBackupAt(path: string): Promise<BackupAt | null>;
  /** A page of the app's log, newest first; null where there is none (the demo). */
  logPage(query: LogQuery): Promise<LogPage | null>;
  /** Deletes the app's log (the current file and the compressed one). */
  clearLog(): Promise<void>;
  /** The Log File Manager closed: the main process drops the lines it read for it. */
  logClosed(): Promise<void>;
  /** What Export… offers: the lines and bytes of all of the log and of its newest lines; null where there is none (the demo). */
  logExportSizes(): Promise<LogExportSizes | null>;
  /**
   * The save dialog for the log, then the log written there as plain text:
   * all of it, or only its newest `lines` lines.
   */
  exportLog(lines?: number): Promise<LogExportResult>;
  /**
   * The page showed its first document (the log's Startup line, cleanup
   * item 2.7); a reload says it again, which the main process ignores.
   */
  ready(): void;
  /** The engine could not start: Try Again (the host forgets its quick deaths and starts one). */
  retryEngine(): void;
  /**
   * The log hears of a document command that came before the first
   * document: held until it comes, or dropped because the engine could not
   * start (the window says so instead).
   */
  commandHeld(command: AppCommandName, dropped: boolean): void;
  /**
   * Help ▸ Copy Diagnostics: the main process builds the report (the
   * health report, the engine's last failure, the log's newest lines, the
   * crash dumps; on Windows the security checks, run now) and puts it on
   * the clipboard.
   */
  copyDiagnostics(): Promise<DiagnosticsResult>;
  /** The same report saved to a text file the save dialog gives. */
  saveDiagnostics(): Promise<LogExportResult>;
  /** Closes the window: the renderer answered a `close` command (nothing to save, or saved or given up). */
  closeWindow(): void;
  /** The `close` command was taken: the renderer asks (a close not taken soon is asked natively). */
  closeTaken(): void;
  /** The question about unsaved changes was answered Cancel: a quit waiting on the window is given up. */
  closeCanceled(): void;
  /**
   * The window's close waits for the end of a sliding move (Close at End of
   * Move): its close stays taken (no native question), and a quit goes on to
   * the next window; closeWindow or closeCanceled ends it.
   */
  closeWaits(): void;
}

/**
 * Every command's name (cleanup item 12.3): the compiler holds the table to
 * AppCommand, so a command added there is refused until it is here too.
 */
const COMMANDS = {
  new: true,
  newWindow: true,
  open: true,
  openPath: true,
  openCopy: true,
  save: true,
  saveAs: true,
  mergePuzzle: true,
  importPaused: true,
  exportPaused: true,
  importPs3d: true,
  importScad: true,
  exportScad: true,
  exportImage: true,
  exportVector: true,
  exportStl: true,
  exportGlb: true,
  close: true,
  undo: true,
  redo: true,
  toShapes: true,
  convertGrid: true,
  notes: true,
  settings: true,
  statusWindow: true,
  cacheFiles: true,
  saveFiles: true,
  logFiles: true,
  colorView: true,
  style: true,
  focus3d: true,
  theme: true,
  keys: true,
  cliTool: true,
  checkUpdates: true,
  about: true,
} as const satisfies Record<AppCommandName, true>;

/** Whether a value is the name of a menu command. */
export function isAppCommandName(v: unknown): v is AppCommandName {
  return typeof v === 'string' && Object.hasOwn(COMMANDS, v);
}

/** Whether a value is one of the Theme setting's choices. */
function isTheme(v: unknown): v is Theme {
  return oneOf(THEMES, v);
}

/** Whether a value is one of the 3D view's styles (the schema's: api.generated.ts). */
function isMeshStyle(v: unknown): v is MeshStyle {
  return oneOf(MESH_STYLE_VALUES, v);
}

/** Whether a message from the main process is a command the renderer knows. */
export function isAppCommand(v: unknown): v is AppCommand {
  if (typeof v !== 'object' || v === null) {
    return false;
  }
  const c = v as Record<string, unknown>;
  if (!isAppCommandName(c.cmd)) {
    return false;
  }
  switch (c.cmd) {
    case 'openPath':
      return typeof c.path === 'string' && c.path !== '';
    case 'openCopy':
      return (
        typeof c.path === 'string' &&
        c.path !== '' &&
        typeof c.name === 'string' &&
        (c.time === null || Number.isFinite(c.time))
      );
    case 'colorView':
      return typeof c.on === 'boolean';
    case 'close':
      return (
        (c.quit === undefined || typeof c.quit === 'boolean') &&
        (c.shutdown === undefined || typeof c.shutdown === 'boolean')
      );
    case 'style':
      return isMeshStyle(c.style);
    case 'theme':
      return isTheme(c.theme);
    default:
      return true;
  }
}

/** Whether a rescue record is well formed (it is read back from disk). */
export function isRescueInfo(v: unknown): v is RescueInfo {
  if (typeof v !== 'object' || v === null) {
    return false;
  }
  const r = v as Record<string, unknown>;
  return (
    (r.path === null || (typeof r.path === 'string' && r.path !== '')) &&
    typeof r.name === 'string' &&
    typeof r.revision === 'number' &&
    typeof r.time === 'number' &&
    (r.base === undefined || typeof r.base === 'string') &&
    (r.firstSave === undefined || isFirstSave(r.firstSave))
  );
}

/** Whether `v` is one of the first save's questions (FirstSave). */
function isFirstSave(v: unknown): v is FirstSave {
  return (FIRST_SAVE_VALUES as readonly unknown[]).includes(v);
}

/**
 * A rescue record read back from disk, or null when its own fields are not
 * well formed. A `base` that is not text (or empty) is dropped alone: the
 * copy keeps its file and name, and the reopened document's changes are
 * not known; so is a `firstSave` that is none of the questions.
 */
export function rescueInfoOf(v: unknown): RescueInfo | null {
  if (typeof v !== 'object' || v === null) {
    return null;
  }
  const { base, firstSave, ...rest } = v as Record<string, unknown>;
  if (!isRescueInfo(rest)) {
    return null;
  }
  const info: RescueInfo = {
    path: rest.path,
    name: rest.name,
    revision: rest.revision,
    time: rest.time,
  };
  if (typeof base === 'string' && base !== '') {
    info.base = base;
  }
  if (isFirstSave(firstSave)) {
    info.firstSave = firstSave;
  }
  return info;
}

/** The keys of a type whose values are booleans. */
type BooleanKeys<T> = { [K in keyof T]: T[K] extends boolean ? K : never }[keyof T];

/**
 * MenuState's switches (cleanup item 12.3): the compiler holds the table to
 * the type, so a switch added there is checked here too (`scad`, added
 * later, was left unchecked).
 */
const MENU_SWITCHES = {
  document: true,
  dirty: true,
  solving: true,
  paused: true,
  solutions: true,
  shapes: true,
  scad: true,
  animation: true,
  colorView: true,
  focus3d: true,
} as const satisfies Record<BooleanKeys<MenuState>, true>;

/** Whether a menu state is well formed (the main process checks what the renderer sends). */
export function isMenuState(v: unknown): v is MenuState {
  if (typeof v !== 'object' || v === null) {
    return false;
  }
  const s = v as Record<string, unknown>;
  const label = (x: unknown): boolean => x === null || typeof x === 'string';
  return (
    Object.keys(MENU_SWITCHES).every((k) => typeof s[k] === 'boolean') &&
    (s.path === null || typeof s.path === 'string') &&
    label(s.undo) &&
    label(s.redo) &&
    isMeshStyle(s.style) &&
    isTheme(s.theme) &&
    typeof s.keys === 'object' &&
    s.keys !== null &&
    Object.values(s.keys).every((k) => typeof k === 'string')
  );
}
