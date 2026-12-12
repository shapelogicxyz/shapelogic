// SPDX-License-Identifier: GPL-3.0-or-later
//
// Stage 6's parts without a window: the main process's store (written
// whole by rename, read back keeping what is well formed, the recent
// files), the rescue copy (its record, a record that does not match the
// copy, a removal), the menus' template (the platforms' layouts, what is
// grayed, the keys shown and not registered, every item's command one the
// renderer takes), the bridge's checks, the stored settings read back, the
// convert dialog's fields, and the windows' closes and the quit (a close
// held while it waits for the end of a move, the quit's order, an OS
// shutdown: a window whose page took it closed once its engine has told no
// work for a while, none opening after it began).

import {
  chmodSync,
  existsSync,
  lstatSync,
  mkdirSync,
  mkdtempSync,
  readdirSync,
  readFileSync,
  rmSync,
  statSync,
  symlinkSync,
  writeFileSync,
} from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

import type { MenuItemConstructorOptions } from 'electron';
import { afterEach, describe, expect, it, vi } from 'vitest';

import { MESH_STYLE_VALUES } from '../../src/engine/api.generated.ts';
import {
  EXPORT_KINDS,
  isAppCommand,
  isExportKind,
  isFileKind,
  isMenuState,
  isCacheAbortOutcome,
  isCacheLink,
  isCacheRequest,
  isCacheRuns,
  isRescueInfo,
  rescueInfoOf,
  OPEN_KINDS,
  THEMES,
} from '../../src/engine/app-bridge.ts';
import type { AppCommand, MenuState } from '../../src/engine/app-bridge.ts';
import {
  ExportGrants,
  FolderGrants,
  isPieceFileName,
  writeFileSafely,
} from '../../src/main/export-file.ts';
import { commandItems, menuTemplate, NO_STATE, recentLabel } from '../../src/main/menu.ts';
import { PathOwners } from '../../src/main/path-owners.ts';
import { STOP_QUIET_MS } from '../../src/main/stop-progress.ts';
import { delayShutdown, WindowCloses } from '../../src/main/window-closes.ts';
import type { ClosableWindow } from '../../src/main/window-closes.ts';
import { isTempOf, replaceFile, replaceFileSync, tempName } from '../../src/main/replace-file.ts';
import { MAX_RESCUE_BASE, RescueSlots, RescueStore, rescueSlot } from '../../src/main/rescue.ts';
import { RECENT_MAX, StateStore } from '../../src/main/state-store.ts';
import { LIMITS } from '../../src/engine/api.generated.ts';
import {
  CACHE_DISK,
  clampPref,
  DEFAULTS,
  diskLimitChange,
  ENGINE_PREFS,
  engineSettingsOf,
  FREE_SPACE_GB,
  NEW_SIZE_MAX,
  OFFLOAD_DISK,
  PREFS,
  prefs,
  prefsOfEngine,
  setPrefs,
  SIDE_MAX,
  SIDE_MIN,
  validPref,
  validPrefs,
} from '../../src/renderer/shell/prefs.ts';
import type { PrefKey } from '../../src/renderer/shell/prefs.ts';
import { DEFAULT_OPTIONS } from '../../src/renderer/solver/settings.ts';
import { BOXES, optKey, SETTING_BOXES } from '../../src/renderer/solver/boxes.ts';
import { toShapesParams } from '../../src/renderer/solver/to-shapes-form.ts';

const dirs: string[] = [];
function dir(): string {
  const d = mkdtempSync(join(tmpdir(), 'sl-unit-app-'));
  dirs.push(d);
  return d;
}
afterEach(() => {
  vi.useRealTimers();
  for (const d of dirs.splice(0)) {
    rmSync(d, { recursive: true, force: true });
  }
});

describe('the store of settings, layouts and recent files', () => {
  it('writes a moment after a change, whole, and reads it back', () => {
    vi.useFakeTimers();
    const d = dir();
    const s = new StateStore(d, { delayMs: 100 });
    s.set('prefs', { theme: 'Dark', undo: 100 });
    s.set('layout', { tab: 'solver' });
    s.setBounds({ x: 1, y: 2, width: 900, height: 700 });
    s.addRecent('/a.xmpuzzle');
    s.setLastDir('/puzzles');
    s.setSkipVersion('v1.4');
    s.setCacheRoot('/big');
    expect(existsSync(join(d, 'state.json'))).toBe(false);
    vi.advanceTimersByTime(100);
    // no temporary file left beside it (replace-file.ts)
    expect(readdirSync(d)).toEqual(['state.json']);
    const back = new StateStore(d);
    expect(back.prefs).toEqual({ theme: 'Dark', undo: 100 });
    expect(back.layout).toEqual({ tab: 'solver' });
    expect(back.bounds).toEqual({ x: 1, y: 2, width: 900, height: 700 });
    expect(back.recent).toEqual(['/a.xmpuzzle']);
    expect(back.lastDir).toBe('/puzzles');
    expect(back.skipVersion).toBe('v1.4');
    expect(back.cacheRoot).toBe('/big');
    // back to the default cache folders: none stored
    back.setCacheRoot(undefined);
    back.flush();
    expect(new StateStore(d).cacheRoot).toBeUndefined();
  });

  it('keeps the recent files newest first, once each, at most ten', () => {
    const d = dir();
    const s = new StateStore(d);
    const told = vi.fn();
    s.onRecent(told);
    for (let i = 0; i < 12; i++) {
      s.addRecent(`/p${String(i)}.xmpuzzle`);
    }
    s.addRecent('/p5.xmpuzzle');
    expect(s.recent).toHaveLength(RECENT_MAX);
    expect(s.recent[0]).toBe('/p5.xmpuzzle');
    expect(s.recent.filter((p) => p === '/p5.xmpuzzle')).toHaveLength(1);
    expect(s.recent).not.toContain('/p0.xmpuzzle');
    s.removeRecent('/p5.xmpuzzle');
    expect(s.recent).not.toContain('/p5.xmpuzzle');
    s.clearRecent();
    expect(s.recent).toEqual([]);
    expect(told).toHaveBeenCalledTimes(15);
    s.flush();
    expect(new StateStore(d).recent).toEqual([]);
  });

  it('tells a write that failed to its onError (the app log), not only the console (cleanup item 7.2)', () => {
    const d = dir();
    // a file where its folder would be: the folder cannot be made
    const blocked = join(d, 'blocked');
    writeFileSync(blocked, '');
    const told: string[] = [];
    const s = new StateStore(blocked, { delayMs: 0, onError: (m) => told.push(m) });
    s.setLastDir('/puzzles');
    s.flush();
    expect(told).toHaveLength(1);
    expect(told[0]).toContain(`could not store the settings in ${join(blocked, 'state.json')}`);
  });

  it('reads a file that is not JSON, or not ours, as an empty store', () => {
    const d = dir();
    writeFileSync(join(d, 'state.json'), '{not json');
    expect(new StateStore(d).prefs).toBeUndefined();
    writeFileSync(
      join(d, 'state.json'),
      JSON.stringify({
        prefs: [1],
        recent: ['/ok', 3, ''],
        bounds: { x: 'a' },
        layout: {},
        lastDir: 7,
        updates: { skip: 3 },
      }),
    );
    const s = new StateStore(d);
    expect(s.prefs).toBeUndefined();
    expect(s.recent).toEqual(['/ok']);
    expect(s.bounds).toBeUndefined();
    expect(s.layout).toEqual({});
    expect(s.lastDir).toBeUndefined();
    expect(s.skipVersion).toBeUndefined();
  });
});

describe('the rescue copy', () => {
  const info = { path: '/puzzles/a.xmpuzzle', name: 'a.xmpuzzle', revision: 7, time: 1000 };
  const data = '<puzzle/>';
  // the window's engine (document.saveRescue): writes the file it is given,
  // answers the revision the copy holds and its base (empty: not known)
  const saved: string[] = [];
  const save =
    (text: string, revision = info.revision, base = '') =>
    (file: string): Promise<{ revision: number; base: string }> => {
      saved.push(file);
      writeFileSync(file, text);
      return Promise.resolve({ revision, base });
    };

  it('is written by the engine with its record, read back as its file, and removed', async () => {
    const d = dir();
    const r = new RescueStore(d);
    expect(await r.read()).toBeNull();
    await r.write(save(data), info);
    expect(saved.at(-1)).toBe(join(d, '__rescue.xmpuzzle'));
    expect(readFileSync(join(d, '__rescue.xmpuzzle'), 'utf8')).toBe('<puzzle/>');
    expect(await r.read()).toEqual({ file: join(d, '__rescue.xmpuzzle'), info });
    // the record holds the revision the engine wrote
    await r.write(save(data, 9), info);
    expect((await r.read())?.info.revision).toBe(9);
    // no temporary file left beside them (replace-file.ts)
    expect(readdirSync(d).sort()).toEqual(['__rescue.json', '__rescue.xmpuzzle']);
    await r.clear();
    expect(await r.read()).toBeNull();
    expect(existsSync(join(d, '__rescue.json'))).toBe(false);
  });

  it('keeps the engine’s base in its record and gives it back, never one past 1 MiB or the window’s own', async () => {
    const d = dir();
    const r = new RescueStore(d);
    // names in the base may be any text: the record is JSON
    const base = 'changes-base 1\n“Heart” é\u0001';
    await r.write(save(data, 8, base), info);
    expect(await r.read()).toEqual({
      file: join(d, '__rescue.xmpuzzle'),
      info: { ...info, revision: 8, base },
    });
    // the engine did not know the changes: no base
    await r.write(save(data, 9, ''), info);
    expect((await r.read())?.info).toEqual({ ...info, revision: 9 });
    // past the engine's bound (counted in UTF-8 bytes): dropped
    await r.write(save(data, 10, 'x'.repeat(MAX_RESCUE_BASE)), info);
    expect((await r.read())?.info.base).toHaveLength(MAX_RESCUE_BASE);
    await r.write(save(data, 11, 'é'.repeat(MAX_RESCUE_BASE / 2 + 1)), info);
    expect((await r.read())?.info).toEqual({ ...info, revision: 11 });
    // a base the window sent is not the engine's: never kept
    await r.write(save(data, 12, ''), { ...info, base: 'the window’s' });
    expect((await r.read())?.info).toEqual({ ...info, revision: 12 });
    expect(JSON.parse(readFileSync(join(d, '__rescue.json'), 'utf8'))).not.toHaveProperty('base');
  });

  it('keeps the first save’s question only when it keeps no base (a base carries it)', async () => {
    const d = dir();
    const r = new RescueStore(d);
    const answer =
      (revision: number, base: string, firstSave: 'burrTools' | 'newer' | null) =>
      (file: string) => {
        writeFileSync(file, data);
        return Promise.resolve({ revision, base, firstSave });
      };
    // the engine knew no changes: the record keeps the question
    await r.write(answer(8, '', 'burrTools'), info);
    expect((await r.read())?.info).toEqual({ ...info, revision: 8, firstSave: 'burrTools' });
    // a base past 1 MiB is dropped: the question stays
    await r.write(answer(9, 'x'.repeat(MAX_RESCUE_BASE + 1), 'newer'), info);
    expect((await r.read())?.info).toEqual({ ...info, revision: 9, firstSave: 'newer' });
    // a base kept: it carries the question, the record does not
    await r.write(answer(10, 'the base', 'burrTools'), info);
    expect((await r.read())?.info).toEqual({ ...info, revision: 10, base: 'the base' });
    expect(JSON.parse(readFileSync(join(d, '__rescue.json'), 'utf8'))).not.toHaveProperty(
      'firstSave',
    );
    // no question: none kept
    await r.write(answer(11, '', null), info);
    expect((await r.read())?.info).toEqual({ ...info, revision: 11 });
  });

  it('reads a record of an earlier version, without a base; a base not matching the copy is not given', async () => {
    const d = dir();
    const r = new RescueStore(d);
    await r.write(save(data, 7, 'the base'), info);
    const record = JSON.parse(readFileSync(join(d, '__rescue.json'), 'utf8')) as Record<
      string,
      unknown
    >;
    expect(record.base).toBe('the base');
    // as v2.3 wrote it: no base
    delete record.base;
    writeFileSync(join(d, '__rescue.json'), JSON.stringify(record));
    expect((await r.read())?.info).toEqual(info);
    // a base that is not text is dropped alone: the copy keeps its file and
    // name, its changes are not known
    writeFileSync(join(d, '__rescue.json'), JSON.stringify({ ...record, base: 42 }));
    expect((await r.read())?.info).toEqual(info);
    writeFileSync(join(d, '__rescue.json'), JSON.stringify({ ...record, base: null }));
    expect((await r.read())?.info).toEqual(info);
    // a record whose own fields are wrong: a copy of an unknown puzzle
    writeFileSync(join(d, '__rescue.json'), JSON.stringify({ ...record, name: 42 }));
    expect((await r.read())?.info).toEqual({
      path: null,
      name: 'Rescued puzzle',
      revision: 0,
      time: 0,
    });
    // an engine's answer without a base: the record has none
    await r.write((file) => {
      writeFileSync(file, data);
      return Promise.resolve({ revision: 8 });
    }, info);
    expect((await r.read())?.info).toEqual({ ...info, revision: 8 });
    // the copy of a later write without its record: the old record's base is not given
    await r.write(save(data, 7, 'the base'), info);
    writeFileSync(join(d, '__rescue.xmpuzzle'), '<puzzle version="2"/>');
    expect((await r.read())?.info.base).toBeUndefined();
  });

  it('makes its folder before the engine writes there, and fails as the engine’s write fails', async () => {
    const d = join(dir(), 'not', 'yet');
    const r = new RescueStore(d);
    await r.write(save(data), info);
    expect((await r.read())?.info).toEqual(info);
    const refused = new Error('io_error');
    await expect(r.write(() => Promise.reject(refused), info)).rejects.toBe(refused);
    // the copy before stays, with its record
    expect((await r.read())?.info).toEqual(info);
  });

  it('offers a copy whose record does not match it as a puzzle without a file', async () => {
    const d = dir();
    const r = new RescueStore(d);
    await r.write(save(data), info);
    // the app died between the copy of a later write and its record
    writeFileSync(join(d, '__rescue.xmpuzzle'), '<puzzle version="2"/>');
    const got = await r.read();
    expect(got?.info.path).toBeNull();
    expect(got?.file).toBe(join(d, '__rescue.xmpuzzle'));
    // no record at all
    rmSync(join(d, '__rescue.json'));
    expect((await r.read())?.info.path).toBeNull();
  });

  it('names its slots’ files, slot 0 as the earlier versions’ one copy', () => {
    expect(rescueSlot('__rescue.xmpuzzle')).toBe(0);
    expect(rescueSlot('__rescue.json.tmp')).toBe(0);
    // replace-file.ts's temporary files
    expect(rescueSlot('__rescue.xmpuzzle.4242.0123456789ab.tmp')).toBe(0);
    expect(rescueSlot('__rescue-3.json.17.abcdef012345.tmp')).toBe(3);
    expect(rescueSlot('__rescue.json.4242.0123456789ab')).toBeNull();
    expect(rescueSlot('__rescue-3.xmpuzzle')).toBe(3);
    expect(rescueSlot('__rescue-3.json')).toBe(3);
    expect(rescueSlot('__rescue-0.json')).toBeNull();
    expect(rescueSlot('__rescue-x.json')).toBeNull();
    expect(rescueSlot('state.json')).toBeNull();
    const d = dir();
    expect(new RescueStore(d, 2).file).toBe(join(d, '__rescue-2.xmpuzzle'));
  });

  it('gives each window a slot of its own, a copy left on disk to one window only', async () => {
    const d = dir();
    // a session that died left copies in slots 0 and 2
    await new RescueStore(d, 0).write(save(data), info);
    await new RescueStore(d, 2).write(save(data), { ...info, name: 'c.xmpuzzle' });
    const slots = new RescueSlots<string>(d);
    expect(slots.of('a').slot).toBe(0);
    expect(slots.of('a').slot).toBe(0);
    // the next window takes the other copy left, not an empty slot before it
    expect(slots.of('b').slot).toBe(2);
    expect((await slots.of('b').read())?.info.name).toBe('c.xmpuzzle');
    // no copy left: the lowest free slot
    expect(slots.of('c').slot).toBe(1);
    expect(slots.all().map((r) => r.slot)).toEqual([0, 1, 2]);
    // a window that closes frees its slot; a copy it left goes to the next window
    await slots.of('b').write(save(data), info);
    slots.release('b');
    expect(slots.of('d').slot).toBe(2);
    expect(await slots.of('d').read()).not.toBeNull();
    slots.release('c');
    expect(slots.all().map((r) => r.slot)).toEqual([0, 2]);
  });

  it('runs its writes and clears one after the other: a clear is never undone by a write before it', async () => {
    const d = dir();
    const r = new RescueStore(d);
    const big = 'x'.repeat(4_000_000);
    const writes = [r.write(save(big), info), r.write(save(data, 8), info)];
    const cleared = r.clear();
    await Promise.all([...writes, cleared]);
    expect(await r.read()).toBeNull();
    expect(readdirSync(d)).toEqual([]);
    await r.write(save(data, 9), info);
    expect((await r.read())?.info.revision).toBe(9);
  });
});

describe('the files the windows hold', () => {
  const key = (p: string): string => p.toLowerCase();
  const make = (): { owners: PathOwners<string>; told: [string, boolean][] } => {
    const told: [string, boolean][] = [];
    const owners = new PathOwners<string>((w, ro) => told.push([w, ro]), key);
    return { owners, told };
  };
  const save = (path?: string): [string, unknown] => [
    'document.save',
    path === undefined ? {} : { path },
  ];

  it('lets the first window own a file and holds it read-only in another', () => {
    const { owners, told } = make();
    owners.hold('a', '/p/A.xmpuzzle');
    owners.hold('b', '/p/a.xmpuzzle');
    expect(owners.readOnly('a')).toBe(false);
    expect(owners.readOnly('b')).toBe(true);
    expect(told).toEqual([['b', true]]);
    expect(owners.refusal('a', ...save())).toBeNull();
    expect(owners.refusal('b', ...save())).toMatch(/open in another window/);
    expect(owners.refusal('b', ...save('/p/a.xmpuzzle'))).toMatch(/open in another window/);
    // Save As elsewhere: allowed, and the window owns its new file
    expect(owners.refusal('b', ...save('/p/b.xmpuzzle'))).toBeNull();
    owners.hold('b', '/p/b.xmpuzzle');
    expect(owners.readOnly('b')).toBe(false);
    expect(told).toEqual([
      ['b', true],
      ['b', false],
    ]);
    // nor may a window save over a file another owns
    expect(owners.refusal('a', ...save('/p/b.xmpuzzle'))).toMatch(/open in another window/);
    // other calls are not looked at
    expect(owners.refusal('b', 'document.open', { path: '/p/a.xmpuzzle' })).toBeNull();
  });

  it('keeps a read-only window so when the owner goes, until it opens the file again', () => {
    const { owners } = make();
    owners.hold('a', '/p/a.xmpuzzle');
    owners.hold('b', '/p/a.xmpuzzle');
    owners.release('a');
    expect(owners.owner('/p/a.xmpuzzle')).toBeUndefined();
    // its next menu state names the same file: still read-only (its copy may be older)
    owners.hold('b', '/p/a.xmpuzzle');
    expect(owners.readOnly('b')).toBe(true);
    expect(owners.refusal('b', ...save())).not.toBeNull();
    // another window that opens it now owns it; b's copy may be saved over
    owners.hold('c', '/p/a.xmpuzzle');
    expect(owners.readOnly('c')).toBe(false);
    expect(owners.refusal('c', ...save())).toBeNull();
    owners.release('c');
    // b opens the file again: it owns it
    owners.claim('b', '/p/a.xmpuzzle');
    expect(owners.readOnly('b')).toBe(false);
    expect(owners.refusal('b', ...save())).toBeNull();
  });

  it('lets a file go when the document has another, or none', () => {
    const { owners, told } = make();
    owners.hold('a', '/p/a.xmpuzzle');
    owners.hold('b', '/p/a.xmpuzzle');
    // b's New: no file, not read-only
    owners.hold('b', null);
    expect(owners.readOnly('b')).toBe(false);
    expect(told.at(-1)).toEqual(['b', false]);
    // a opens another file: the first is free for b
    owners.hold('a', '/p/c.xmpuzzle');
    owners.claim('b', '/p/a.xmpuzzle');
    expect(owners.readOnly('b')).toBe(false);
    expect(owners.owner('/p/a.xmpuzzle')).toBe('b');
    expect(owners.owner('/p/c.xmpuzzle')).toBe('a');
  });
});

describe('the windows’ closes and the quit (window-closes.ts)', () => {
  const TAKEN_MS = 4000;

  /** A window as Electron's would behave: its close asks `closing`, and goes when let through. */
  class FakeWindow implements ClosableWindow {
    /** Each close command its page was sent: true when a quit asked, 'shutdown' at an OS shutdown. */
    readonly asked: (boolean | 'shutdown')[] = [];
    nativeAsks = 0;
    /** The native question's answer: close it anyway. */
    native = true;
    dead = false;
    gone = false;
    /** When its engine last told work (a Date.now() time), null before any did. */
    workAt: number | null = null;
    private readonly id: string;
    private readonly all: Fake;

    constructor(id: string, all: Fake) {
      this.id = id;
      this.all = all;
    }

    ask(quit: boolean, shutdown?: boolean): void {
      this.asked.push(shutdown === true ? 'shutdown' : quit);
    }

    crashed(): boolean {
      return this.dead;
    }

    askNatively(): Promise<boolean> {
      this.nativeAsks++;
      return Promise.resolve(this.native);
    }

    close(): void {
      if (this.gone || !this.all.closes.closing(this.id)) {
        return;
      }
      this.gone = true;
      this.all.log.push(`closed ${this.id}`);
      this.all.closes.closed(this.id);
    }

    destroyed(): boolean {
      return this.gone;
    }

    lastWorkAt(): number | null {
      return this.workAt;
    }
  }

  interface Fake {
    closes: WindowCloses<string>;
    wins: Map<string, FakeWindow>;
    /** The windows in a quit's order, the focused first. */
    order: string[];
    log: string[];
  }

  const make = (
    ...ids: string[]
  ): Fake & { win: (id: string) => FakeWindow; open: (id: string) => FakeWindow } => {
    vi.useFakeTimers();
    const f: Fake = {
      closes: undefined as unknown as WindowCloses<string>,
      wins: new Map(),
      order: [...ids],
      log: [],
    };
    f.closes = new WindowCloses<string>({
      order: () => f.order.filter((id) => f.wins.get(id)?.gone === false),
      quit: () => f.log.push('app.quit'),
      takenMs: TAKEN_MS,
    });
    // a window opened (after those given: last in a quit's order)
    const open = (id: string): FakeWindow => {
      const w = new FakeWindow(id, f);
      f.wins.set(id, w);
      if (!f.order.includes(id)) {
        f.order.push(id);
      }
      f.closes.add(id, w);
      return w;
    };
    for (const id of ids) {
      open(id);
    }
    const win = (id: string): FakeWindow => {
      const w = f.wins.get(id);
      if (w === undefined) {
        throw new Error(`no window ${id}`);
      }
      return w;
    };
    return { ...f, closes: f.closes, win, open };
  };

  it('holds a close until the page takes it, and asks natively when it does not', async () => {
    const { closes, win, log } = make('a');
    win('a').close();
    expect(win('a').asked).toEqual([false]);
    expect(closes.pending('a')).toBe(true);
    // closed again before the page took it: not told twice
    win('a').close();
    expect(win('a').asked).toEqual([false]);
    closes.taken('a');
    expect(closes.pending('a')).toBe(false);
    await vi.advanceTimersByTimeAsync(TAKEN_MS * 2);
    expect(win('a').nativeAsks).toBe(0);
    // the page gave it up; the next close is not taken: the native question
    closes.canceled('a');
    win('a').native = false;
    win('a').close();
    await vi.advanceTimersByTimeAsync(TAKEN_MS);
    expect(win('a').nativeAsks).toBe(1);
    expect(win('a').gone).toBe(false);
    // the page answered: the window closes
    win('a').close();
    closes.taken('a');
    closes.allow('a');
    expect(log).toEqual(['closed a']);
    expect(closes.pending('a')).toBe(true);
  });

  it('asks natively at once about a page that crashed', async () => {
    const { win, log } = make('a');
    win('a').dead = true;
    win('a').close();
    await vi.advanceTimersByTimeAsync(0);
    expect(win('a').asked).toEqual([]);
    expect(win('a').nativeAsks).toBe(1);
    expect(log).toEqual(['closed a']);
  });

  it('keeps a close taken while the page waits for the end of a move, and asks the page again at a second close', async () => {
    const { closes, win, log } = make('a');
    win('a').close();
    closes.taken('a');
    closes.waits('a');
    await vi.advanceTimersByTimeAsync(TAKEN_MS * 10);
    expect(win('a').nativeAsks).toBe(0);
    expect(closes.pending('a')).toBe(false);
    // a second close: the page asks the pending question
    win('a').close();
    expect(win('a').asked).toEqual([false, false]);
    closes.taken('a');
    await vi.advanceTimersByTimeAsync(TAKEN_MS * 2);
    expect(win('a').nativeAsks).toBe(0);
    // a page that died meanwhile: the native question, as ever
    win('a').close();
    await vi.advanceTimersByTimeAsync(TAKEN_MS);
    expect(win('a').nativeAsks).toBe(1);
    expect(log).toEqual(['closed a']);
  });

  it('closes a waiting window when its page closes it, and keeps it at Don’t Close', () => {
    const { closes, win, log } = make('a', 'b');
    win('a').close();
    closes.waits('a');
    closes.canceled('a');
    expect(log).toEqual([]);
    win('b').close();
    closes.waits('b');
    closes.allow('b');
    expect(log).toEqual(['closed b']);
  });

  it('asks the windows of a quit in turn, the focused first, going on past one that waits', () => {
    const { closes, win, log, order } = make('a', 'b', 'c');
    order.splice(0, 3, 'b', 'a', 'c');
    expect(closes.quit()).toBe(true);
    expect([win('a').asked, win('b').asked, win('c').asked]).toEqual([[], [true], []]);
    // asked again while b's question is open: nothing more
    expect(closes.quit()).toBe(true);
    expect(win('b').asked).toEqual([true]);
    closes.taken('b');
    closes.allow('b');
    expect(win('a').asked).toEqual([true]);
    // a waits for its move: the quit goes on to c
    closes.taken('a');
    closes.waits('a');
    expect(win('c').asked).toEqual([true]);
    closes.taken('c');
    closes.allow('c');
    // only a is left, waiting: no quit yet
    expect(log).toEqual(['closed b', 'closed c']);
    // its move ended: its page closes it, and the app quits
    closes.allow('a');
    expect(log).toEqual(['closed b', 'closed c', 'closed a', 'app.quit']);
    // the quit asked again with no window left goes through
    expect(closes.quit()).toBe(false);
  });

  it('asks a waiting window again when the app is quit again', () => {
    const { closes, win } = make('a', 'b');
    closes.quit();
    closes.taken('a');
    closes.waits('a');
    closes.taken('b');
    closes.waits('b');
    expect([win('a').asked, win('b').asked]).toEqual([[true], [true]]);
    // the second quit: the first waiting window's page asks the pending question
    expect(closes.quit()).toBe(true);
    expect([win('a').asked, win('b').asked]).toEqual([[true, true], [true]]);
    // Don't Quit there ends the quit; b still waits on its own
    closes.taken('a');
    closes.canceled('a');
    closes.allow('b');
    expect(win('a').gone).toBe(false);
  });

  it('ends the quit at a Cancel: the closed stay closed, the waiting close themselves, the rest stay', () => {
    const { closes, win, log } = make('a', 'b', 'c');
    closes.quit();
    closes.taken('a');
    closes.waits('a');
    expect(win('b').asked).toEqual([true]);
    closes.taken('b');
    closes.canceled('b');
    expect(win('c').asked).toEqual([]);
    // a's move ends: it closes, and the app does not quit
    closes.allow('a');
    expect(log).toEqual(['closed a']);
    expect([win('b').gone, win('c').gone]).toEqual([false, false]);
    // a new quit asks the windows left from the first
    closes.quit();
    expect(win('b').asked).toEqual([true, true]);
  });

  it('ends the quit at a reload of a waiting window’s page, and at a native No', async () => {
    const { closes, win, log } = make('a', 'b');
    closes.quit();
    closes.taken('a');
    closes.waits('a');
    closes.taken('b');
    closes.waits('b');
    closes.navigated('a');
    // a's close is over: b's end closes b, and the app goes on
    closes.allow('b');
    expect(log).toEqual(['closed b']);
    // a quit whose window does not answer and is kept natively: over too
    win('a').native = false;
    closes.quit();
    await vi.advanceTimersByTimeAsync(TAKEN_MS);
    expect(win('a').nativeAsks).toBe(1);
    expect(win('a').gone).toBe(false);
    closes.navigated('a');
    expect(closes.quit()).toBe(true);
    expect(win('a').asked).toEqual([true, true, true]);
  });

  it('tells every page at an OS shutdown, asking nothing; each closes its window, then the app quits', async () => {
    const { closes, win, log } = make('a', 'b', 'c');
    // a waits for its move; b was told to close and has not taken it
    win('a').close();
    closes.taken('a');
    closes.waits('a');
    win('b').close();
    closes.shutdown();
    // each page pauses its solves (SLIDE-PAUSE-KEEP-WORK-PLAN D.7), then closes its window
    expect(log).toEqual([]);
    expect([win('a').asked, win('b').asked, win('c').asked]).toEqual([
      [false, 'shutdown'],
      [false, 'shutdown'],
      ['shutdown'],
    ]);
    closes.taken('a');
    closes.taken('b');
    closes.taken('c');
    closes.allow('b');
    expect(log).toEqual(['closed b']);
    // its button meanwhile asks nothing again, and no timer closes a page
    // that took it while its engine is not quiet for long
    win('a').close();
    expect(win('a').asked).toEqual([false, 'shutdown']);
    await vi.advanceTimersByTimeAsync(TAKEN_MS * 2);
    expect(log).toEqual(['closed b']);
    // a quit meanwhile (macOS tells it after the shutdown) waits for them
    expect(closes.quit()).toBe(true);
    closes.allow('a');
    closes.allow('c');
    expect(log).toEqual(['closed b', 'closed a', 'closed c', 'app.quit']);
    expect([win('a').nativeAsks, win('b').nativeAsks, win('c').nativeAsks]).toEqual([0, 0, 0]);
    expect(closes.quit()).toBe(false);
  });

  it('closes at once at an OS shutdown a page that does not take it in time, a crashed one and one loaded again', async () => {
    const { closes, win, log } = make('a', 'b', 'c');
    win('b').dead = true;
    closes.shutdown();
    expect(log).toEqual(['closed b']);
    expect([win('a').asked, win('b').asked, win('c').asked]).toEqual([
      ['shutdown'],
      [],
      ['shutdown'],
    ]);
    // c's page loaded again knows nothing of the shutdown
    closes.taken('c');
    closes.navigated('c');
    expect(log).toEqual(['closed b', 'closed c']);
    await vi.advanceTimersByTimeAsync(TAKEN_MS - 1);
    expect(log).toEqual(['closed b', 'closed c']);
    await vi.advanceTimersByTimeAsync(1);
    expect(log).toEqual(['closed b', 'closed c', 'closed a', 'app.quit']);
    expect(win('a').nativeAsks).toBe(0);
  });

  it('closes at an OS shutdown a window whose page took it and then waits on an engine that tells nothing (Audit D’s S2), held while its engine tells work', async () => {
    const { closes, win, log } = make('a', 'b');
    const quiet = STOP_QUIET_MS + TAKEN_MS;
    closes.shutdown();
    // both pages take it at once (files.ts closeForShutdown), then await
    // their solve.pause calls: a's engine never answers nor tells work, b's
    // writes the work of its move, telling it every 5 s for 40 s
    closes.taken('a');
    closes.taken('b');
    // (b's Saving dialog tells the main process it waits: taken again)
    closes.waits('b');
    for (let t = 5_000; t <= 40_000; t += 5_000) {
      await vi.advanceTimersByTimeAsync(5_000);
      win('b').workAt = Date.now();
      if (t === quiet - (quiet % 5_000)) {
        // a's page has not closed it: still open, its native question never asked
        expect(log).toEqual([]);
      }
    }
    // a: closed once its engine had told nothing for the quiet time, without a question
    expect(log).toEqual(['closed a']);
    expect(win('a').nativeAsks).toBe(0);
    // b: held while its engine told work, closed the quiet time after the last
    await vi.advanceTimersByTimeAsync(quiet - 1);
    expect(log).toEqual(['closed a']);
    await vi.advanceTimersByTimeAsync(1);
    expect(log).toEqual(['closed a', 'closed b', 'app.quit']);
    expect(win('b').nativeAsks).toBe(0);
  });

  it('closes at an OS shutdown a window whose page told it waits before taking it, then hung', async () => {
    const { closes, win, log } = make('a');
    // a close begun before the shutdown: its Saving dialog shows after it
    // (closeWaits, stopping the taken timer), and the page hangs before it
    // takes the shutdown
    win('a').close();
    closes.taken('a');
    closes.shutdown();
    closes.waits('a');
    await vi.advanceTimersByTimeAsync(STOP_QUIET_MS + TAKEN_MS - 1);
    expect(log).toEqual([]);
    await vi.advanceTimersByTimeAsync(1);
    expect(log).toEqual(['closed a', 'app.quit']);
    expect(win('a').nativeAsks).toBe(0);
  });

  it('opens no window once an OS shutdown has begun, and one added anyway closes without its page (Audit D’s S3)', async () => {
    const { closes, win, log, open } = make('a');
    closes.shutdown();
    closes.taken('a');
    // (main/index.ts's createWindow reads it, and opens nothing)
    expect(closes.shuttingDown).toBe(true);
    // a window added meanwhile (a file opened from the Finder, a second
    // start): its page was told nothing of the shutdown
    const b = open('b');
    expect(b.asked).toEqual([]);
    closes.allow('a');
    expect(log).toEqual(['closed a']);
    // its close goes through at once, and the app quits after it
    b.close();
    expect(log).toEqual(['closed a', 'closed b', 'app.quit']);
    expect([b.asked, b.nativeAsks]).toEqual([[], 0]);
    await vi.advanceTimersByTimeAsync(10 * 60_000);
    expect(win('a').nativeAsks).toBe(0);
  });

  it('quits at once at an OS shutdown with no window open', () => {
    const { closes, log } = make();
    closes.shutdown();
    expect(log).toEqual(['app.quit']);
  });

  it('shuts down once: told again (each window on Windows, the quit after it on macOS), it does nothing more', async () => {
    const { closes, win, log } = make('a', 'b');
    expect(closes.shuttingDown).toBe(false);
    closes.shutdown();
    expect(closes.shuttingDown).toBe(true);
    closes.shutdown();
    expect([win('a').asked, win('b').asked]).toEqual([['shutdown'], ['shutdown']]);
    closes.taken('a');
    closes.taken('b');
    closes.allow('a');
    closes.allow('b');
    expect(log).toEqual(['closed a', 'closed b', 'app.quit']);
    // the quit asked again with no window left goes through
    expect(closes.quit()).toBe(false);
    await vi.advanceTimersByTimeAsync(TAKEN_MS * 2);
    expect(log).toEqual(['closed a', 'closed b', 'app.quit']);
  });

  it('tells a window whose page is asking when the system shuts down, and nothing it answers gives the shutdown up', async () => {
    const { closes, win, log } = make('a', 'b');
    // a quit under way: a asked, its question open; b not asked yet
    closes.quit();
    closes.taken('a');
    expect([win('a').asked, win('b').asked]).toEqual([[true], []]);
    closes.shutdown();
    expect([win('a').asked, win('b').asked]).toEqual([[true, 'shutdown'], ['shutdown']]);
    // a's late Cancel closes it all the same; b's close that waits keeps it taken
    closes.canceled('a');
    expect(log).toEqual(['closed a']);
    closes.taken('b');
    closes.waits('b');
    await vi.advanceTimersByTimeAsync(TAKEN_MS * 2);
    expect(log).toEqual(['closed a']);
    closes.allow('b');
    expect(log).toEqual(['closed a', 'closed b', 'app.quit']);
  });

  it('asks a window opened during a quit in its turn; one opened while the quit waits for the engines ends it', () => {
    const { closes, win, log, open } = make('a');
    closes.quit();
    closes.taken('a');
    // a window opened while a is asked: asked once a has closed
    const c = open('c');
    expect(c.asked).toEqual([]);
    closes.allow('a');
    expect(c.asked).toEqual([true]);
    expect(win('a').gone).toBe(true);
    // a window opened while the quit waits for the engines (main/index.ts:
    // engineStops.cancelQuit): the quit is over, its close ends nothing else
    closes.endQuit();
    closes.taken('c');
    closes.allow('c');
    expect(log).toEqual(['closed a', 'closed c']);
  });

  it('asks the system to wait for the app to end, when the event lets it', () => {
    const prevent = vi.fn();
    delayShutdown({ preventDefault: prevent });
    expect(prevent).toHaveBeenCalledOnce();
    // Electron versions whose event has none
    expect(() => {
      delayShutdown(undefined);
      delayShutdown({});
      delayShutdown({ preventDefault: 1 });
    }).not.toThrow();
  });
});

describe('the menus', () => {
  const state: MenuState = {
    ...NO_STATE,
    document: true,
    dirty: true,
    path: '/p/a.xmpuzzle',
    undo: 'Rename shape',
    redo: null,
    solutions: true,
    keys: {
      new: 'CmdOrCtrl+N',
      save: 'CmdOrCtrl+S',
      undo: 'CmdOrCtrl+Z',
      keys: 'F1',
      settings: 'CmdOrCtrl+,',
    },
  };
  const focused: number[] = [];
  const build = (
    s: MenuState,
    platform: string,
    recent: string[] = [],
  ): { template: MenuItemConstructorOptions[]; sent: AppCommand[] } => {
    const sent: AppCommand[] = [];
    const template = menuTemplate(s, {
      platform,
      name: 'ShapeLogic',
      recent,
      dev: false,
      send: (c) => sent.push(c),
      openHelp: () => undefined,
      clearRecent: () => undefined,
      windows: [
        { id: 1, title: 'a.xmpuzzle — ShapeLogic', focused: true },
        { id: 2, title: 'b.xmpuzzle — ShapeLogic', focused: false },
      ],
      focusWindow: (id) => {
        focused.push(id);
      },
      copyDiagnostics: () => {
        diagnostics.push(platform);
      },
    });
    return { template, sent };
  };
  const diagnostics: string[] = [];

  it('has Help ▸ Copy Diagnostics on every platform, with or without a document (cleanup item 2.4)', () => {
    for (const platform of ['darwin', 'win32', 'linux']) {
      const items = commandItems(build(NO_STATE, platform).template);
      const copy = items.get('copyDiagnostics');
      expect(copy?.label).toBe('Copy Diagnostics');
      expect(copy?.enabled).not.toBe(false);
      (copy?.click as () => void)();
    }
    // the main process makes the report: no command goes to a page that may not work
    expect(diagnostics).toEqual(['darwin', 'win32', 'linux']);
  });

  it('has the original’s menus on each platform: About and Settings in the app menu on macOS', () => {
    const mac = build(state, 'darwin').template.map((m) => m.id);
    expect(mac).toEqual(['app', 'file', 'edit', 'view', 'window', 'help']);
    const win = build(state, 'win32').template.map((m) => m.id);
    expect(win).toEqual(['file', 'edit', 'view', 'window', 'help']);
    const winItems = commandItems(build(state, 'win32').template);
    expect(winItems.has('about')).toBe(true);
    expect(winItems.has('settings')).toBe(true);
    // the command line tool's dialog: the app menu on macOS, Help elsewhere
    expect(winItems.get('cliTool')?.label).toBe('Command Line Tool…');
    const macItems = commandItems(build(state, 'darwin').template);
    expect(macItems.get('cliTool')?.label).toBe('Install Command Line Tool…');
    const sends = build(state, 'darwin');
    (commandItems(sends.template).get('cliTool')?.click as () => void)();
    expect(sends.sent).toContainEqual({ cmd: 'cliTool' });
    expect(isAppCommand({ cmd: 'cliTool' })).toBe(true);
    // Check for Updates…: after About in the app menu on macOS, in Help elsewhere
    expect(winItems.get('checkUpdates')?.label).toBe('Check for Updates…');
    expect(macItems.get('checkUpdates')?.label).toBe('Check for Updates…');
    (commandItems(sends.template).get('checkUpdates')?.click as () => void)();
    expect(sends.sent).toContainEqual({ cmd: 'checkUpdates' });
    expect(isAppCommand({ cmd: 'checkUpdates' })).toBe(true);
  });

  it('has File ▸ New Window and a Window menu listing the windows (macOS’s own there)', () => {
    const win = build(state, 'win32');
    const items = commandItems(win.template);
    (items.get('newWindow')?.click as () => void)();
    expect(win.sent).toContainEqual({ cmd: 'newWindow' });
    expect(isAppCommand({ cmd: 'newWindow' })).toBe(true);
    const listed = win.template.find((m) => m.id === 'window')
      ?.submenu as MenuItemConstructorOptions[];
    const named = listed.filter((i) => i.id?.startsWith('window.') === true);
    expect(named.map((i) => [i.label, i.checked])).toEqual([
      ['a.xmpuzzle — ShapeLogic', true],
      ['b.xmpuzzle — ShapeLogic', false],
    ]);
    (named[1]?.click as () => void)();
    expect(focused).toEqual([2]);
    expect(build(state, 'darwin').template.find((m) => m.id === 'window')?.role).toBe('windowMenu');
  });

  it('grays what this version cannot do, and what the state does not allow', () => {
    const none = (): ReturnType<typeof commandItems> =>
      commandItems(build(NO_STATE, 'darwin').template);
    const items = commandItems(build(state, 'darwin').template);
    for (const id of [
      'export.scad',
      'export.stl',
      'export.glb',
      'anaglyph',
      'anaglyph.swapped',
      'redo',
      'exportPaused',
    ]) {
      expect(items.get(id)?.enabled, id).toBe(false);
    }
    for (const id of [
      'new',
      'open',
      'save',
      'saveAs',
      'mergePuzzle',
      'undo',
      'notes',
      'toShapes',
      'close',
      'export.image',
      'export.vector',
      'style.stl',
      // deferred part 6
      'import.ps3d',
      'import.scad',
      'convertGrid',
    ]) {
      expect(items.get(id)?.enabled, id).toBe(true);
    }
    // the STL-like style is the fourth style (deferred part 5)
    const stl = commandItems(build({ ...state, style: 'stl' }, 'darwin').template);
    expect(stl.get('style.stl')?.checked).toBe(true);
    expect(stl.get('style.drawing')?.checked).toBe(false);
    // the STL needs a shape with cells, the animation a solution with its moves shown
    const exports = commandItems(
      build({ ...state, shapes: true, scad: true, animation: true }, 'darwin').template,
    );
    expect(exports.get('export.stl')?.enabled).toBe(true);
    expect(exports.get('export.scad')?.enabled).toBe(true);
    // Puzzlecad only on the brick and sliding grids
    const prisms = commandItems(build({ ...state, shapes: true }, 'darwin').template);
    expect(prisms.get('export.stl')?.enabled).toBe(true);
    expect(prisms.get('export.scad')?.enabled).toBe(false);
    expect(exports.get('export.glb')?.enabled).toBe(true);
    // the imports replace the document: offered with none open, as Open
    expect(none().get('import.ps3d')?.enabled).toBe(true);
    expect(none().get('import.scad')?.enabled).toBe(true);
    expect(none().get('convertGrid')?.enabled).toBe(false);
    // a merge goes into the open puzzle: none open, none to merge into
    expect(none().get('mergePuzzle')?.enabled).toBe(false);
    expect(none().get('export.image')?.enabled).toBe(false);
    expect(items.get('undo')?.label).toBe('Undo Rename shape');
    // nothing open: only New, Open and the like
    expect(none().get('save')?.enabled).toBe(false);
    expect(none().get('new')?.enabled).toBe(true);
    // solving: no conversion; a paused solve can be exported
    const solving = commandItems(
      build({ ...state, solving: true, paused: true }, 'darwin').template,
    );
    expect(solving.get('toShapes')?.enabled).toBe(false);
    expect(solving.get('convertGrid')?.enabled).toBe(false);
    expect(solving.get('mergePuzzle')?.enabled).toBe(false);
    expect(solving.get('exportPaused')?.enabled).toBe(false);
    const paused = commandItems(build({ ...state, paused: true }, 'darwin').template);
    expect(paused.get('exportPaused')?.enabled).toBe(true);
  });

  it('shows the table’s keys without registering them', () => {
    const items = commandItems(build(state, 'darwin').template);
    expect(items.get('new')).toMatchObject({
      accelerator: 'CmdOrCtrl+N',
      registerAccelerator: false,
    });
    expect(items.get('keys')).toMatchObject({ accelerator: 'F1', registerAccelerator: false });
    for (const item of items.values()) {
      if (item.accelerator !== undefined) {
        expect(item.registerAccelerator, item.id).toBe(false);
      }
    }
  });

  it('sends only commands the renderer takes', () => {
    const { template, sent } = build(state, 'win32', ['/x/b.xmpuzzle']);
    for (const item of commandItems(template).values()) {
      (item.click as (() => void) | undefined)?.();
    }
    expect(sent.length).toBeGreaterThan(15);
    for (const c of sent) {
      expect(isAppCommand(c), JSON.stringify(c)).toBe(true);
    }
    expect(sent).toContainEqual({ cmd: 'openPath', path: '/x/b.xmpuzzle' });
    expect(sent).toContainEqual({ cmd: 'style', style: 'flat' });
    expect(sent).toContainEqual({ cmd: 'colorView', on: true });
  });

  it('has Manage Cache and Autosave Files and Manage Save Files under Reload in development, at the foot of View in a release', () => {
    const viewOf = (dev: boolean): MenuItemConstructorOptions[] => {
      const template = menuTemplate(state, {
        platform: 'darwin',
        name: 'ShapeLogic',
        recent: [],
        dev,
        send: () => undefined,
        openHelp: () => undefined,
        clearRecent: () => undefined,
        windows: [],
        focusWindow: () => undefined,
        copyDiagnostics: () => undefined,
      });
      return template.find((m) => m.id === 'view')?.submenu as MenuItemConstructorOptions[];
    };
    const names = (items: MenuItemConstructorOptions[]): string[] =>
      items.slice(-5).map((i) => i.role ?? i.id ?? i.type ?? '');
    expect(names(viewOf(true))).toEqual([
      'reload',
      'cacheFiles',
      'saveFiles',
      'logFiles',
      'toggleDevTools',
    ]);
    expect(names(viewOf(false)).slice(-4)).toEqual([
      'separator',
      'cacheFiles',
      'saveFiles',
      'logFiles',
    ]);
    const { template, sent } = build(NO_STATE, 'win32');
    const item = commandItems(template).get('cacheFiles');
    expect(item?.label).toBe('Manage Cache and Autosave Files…');
    // without a document too: it is about the disk, not the puzzle
    expect(item?.enabled).toBe(true);
    (item?.click as () => void)();
    expect(sent).toEqual([{ cmd: 'cacheFiles' }]);
    expect(isAppCommand({ cmd: 'cacheFiles' })).toBe(true);
    // Manage Save Files under it, without a key, also without a document
    const saves = commandItems(template).get('saveFiles');
    expect(saves?.label).toBe('Manage Save Files…');
    expect(saves?.enabled).toBe(true);
    expect(saves?.accelerator).toBeUndefined();
    (saves?.click as () => void)();
    expect(isAppCommand({ cmd: 'saveFiles' })).toBe(true);
    // the Log File Manager below them, also without a document
    const log = commandItems(template).get('logFiles');
    expect(log?.label).toBe('Log File Manager…');
    expect(log?.enabled).toBe(true);
    (log?.click as () => void)();
    expect(sent).toEqual([{ cmd: 'cacheFiles' }, { cmd: 'saveFiles' }, { cmd: 'logFiles' }]);
    expect(isAppCommand({ cmd: 'logFiles' })).toBe(true);
    // a backup opened as a copy: its file, its name and its time (or none)
    expect(isAppCommand({ cmd: 'openCopy', path: '/b/1.xmpuzzle', name: 'A', time: 5 })).toBe(true);
    expect(isAppCommand({ cmd: 'openCopy', path: '/b/1.xmpuzzle', name: 'A', time: null })).toBe(
      true,
    );
    expect(isAppCommand({ cmd: 'openCopy', path: '', name: 'A', time: null })).toBe(false);
    expect(isAppCommand({ cmd: 'openCopy', path: '/b/1.xmpuzzle', time: 5 })).toBe(false);
  });

  it('lists the recent files by name and folder, or says there are none', () => {
    expect(recentLabel('/Users/me/puzzles/a.xmpuzzle')).toBe('a.xmpuzzle — /Users/me/puzzles');
    expect(recentLabel('C:\\p\\a.xmpuzzle')).toBe('a.xmpuzzle — C:\\p');
    const none = commandItems(build(state, 'darwin').template);
    expect(none.get('recent.none')?.enabled).toBe(false);
    expect(none.get('recent.clear')?.enabled).toBe(false);
  });
});

describe('the bridge’s checks', () => {
  it('check every field of a menu state, and take every style and theme (cleanup item 12.3)', () => {
    // NO_STATE is a MenuState (the compiler asks for every key): each of its
    // switches given a number is refused, so none goes unchecked
    const switches = Object.entries(NO_STATE).filter(([, v]) => typeof v === 'boolean');
    expect(switches.map(([k]) => k)).toContain('scad');
    for (const [k] of switches) {
      expect(isMenuState({ ...NO_STATE, [k]: 1 }), k).toBe(false);
    }
    for (const style of MESH_STYLE_VALUES) {
      expect(isMenuState({ ...NO_STATE, style }), style).toBe(true);
      expect(isAppCommand({ cmd: 'style', style }), style).toBe(true);
    }
    for (const theme of THEMES) {
      expect(isMenuState({ ...NO_STATE, theme }), theme).toBe(true);
    }
    for (const kind of [...OPEN_KINDS, ...EXPORT_KINDS]) {
      expect(isFileKind(kind), kind).toBe(true);
    }
  });

  it('takes the commands and states it knows, nothing else', () => {
    expect(isAppCommand({ cmd: 'save' })).toBe(true);
    expect(isAppCommand({ cmd: 'openPath', path: '' })).toBe(false);
    // a quit's close says so (the window's question says Quit)
    expect(isAppCommand({ cmd: 'close' })).toBe(true);
    expect(isAppCommand({ cmd: 'close', quit: true })).toBe(true);
    expect(isAppCommand({ cmd: 'close', quit: 'yes' })).toBe(false);
    expect(isAppCommand({ cmd: 'close', quit: true, shutdown: true })).toBe(true);
    expect(isAppCommand({ cmd: 'close', shutdown: 1 })).toBe(false);
    expect(isAppCommand({ cmd: 'style', style: 'stl' })).toBe(true);
    expect(isAppCommand({ cmd: 'style', style: 'anaglyph' })).toBe(false);
    expect(isMenuState({ ...NO_STATE, style: 'stl' })).toBe(true);
    expect(isMenuState({ ...NO_STATE, style: 'gouraud' })).toBe(false);
    expect(isAppCommand({ cmd: 'rm' })).toBe(false);
    expect(isAppCommand(null)).toBe(false);
    expect(isMenuState(NO_STATE)).toBe(true);
    expect(isMenuState({ ...NO_STATE, undo: 3 })).toBe(false);
    expect(isMenuState({ ...NO_STATE, keys: { new: 1 } })).toBe(false);
    expect(isMenuState({ ...NO_STATE, animation: 1 })).toBe(false);
    expect(isAppCommand({ cmd: 'exportGlb' })).toBe(true);
    expect(isFileKind('glb')).toBe(true);
    // the moves of a sliding puzzle played by hand are an export (decision 0039)
    expect(isFileKind('moves')).toBe(true);
    expect(isExportKind('moves')).toBe(true);
    expect(isFileKind('exe')).toBe(false);
    expect(isExportKind('puzzle')).toBe(false);
    expect(isRescueInfo({ path: null, name: 'x', revision: 1, time: 2 })).toBe(true);
    expect(isRescueInfo({ path: '', name: 'x', revision: 1, time: 2 })).toBe(false);
    // a record read back keeps a base only when it is text
    expect(rescueInfoOf({ path: null, name: 'x', revision: 1, time: 2, base: 'b' })).toEqual({
      path: null,
      name: 'x',
      revision: 1,
      time: 2,
      base: 'b',
    });
    expect(rescueInfoOf({ path: '/a', name: 'x', revision: 1, time: 2, base: 7 })).toEqual({
      path: '/a',
      name: 'x',
      revision: 1,
      time: 2,
    });
    // and a first save's question only when it is one
    expect(
      rescueInfoOf({ path: null, name: 'x', revision: 1, time: 2, firstSave: 'burrTools' }),
    ).toEqual({ path: null, name: 'x', revision: 1, time: 2, firstSave: 'burrTools' });
    expect(rescueInfoOf({ path: null, name: 'x', revision: 1, time: 2, firstSave: 'x' })).toEqual({
      path: null,
      name: 'x',
      revision: 1,
      time: 2,
    });
    expect(isRescueInfo({ path: null, name: 'x', revision: 1, time: 2, firstSave: 'x' })).toBe(
      false,
    );
    expect(rescueInfoOf({ path: '', name: 'x', revision: 1, time: 2 })).toBeNull();
    expect(rescueInfoOf('x')).toBeNull();
    expect(isCacheLink({ folders: ['/c/slide-1'], path: null, name: 'x', problem: 'P1' })).toBe(
      true,
    );
    expect(isCacheLink({ folders: [''], path: null, name: 'x', problem: 'P1' })).toBe(false);
    expect(isCacheLink({ folders: ['/a'], path: '', name: 'x', problem: 'P1' })).toBe(false);
    expect(isCacheLink({ folders: '/a', path: null, name: 'x', problem: 'P1' })).toBe(false);
  });

  it('checks the runs a window tells, and the cache manager’s requests to a window (F.2)', () => {
    const r = {
      problem: 'P1',
      kind: 'sliding',
      path: null,
      name: 'x',
      problemName: 'Main',
      folders: ['/c/slide-1'],
      since: 1,
      usedMs: 0,
      moves: 0,
      doing: '',
    };
    expect(isCacheRuns([])).toBe(true);
    expect(isCacheRuns([r, { ...r, kind: 'stacking', path: '/p/a.xmpuzzle' }])).toBe(true);
    expect(isCacheRuns(r)).toBe(false);
    expect(isCacheRuns([{ ...r, problem: '' }])).toBe(false);
    expect(isCacheRuns([{ ...r, kind: 'assembly' }])).toBe(false);
    expect(isCacheRuns([{ ...r, path: '' }])).toBe(false);
    expect(isCacheRuns([{ ...r, folders: [''] }])).toBe(false);
    expect(isCacheRuns([{ ...r, since: -1 }])).toBe(false);
    expect(isCacheRuns([{ ...r, usedMs: Number.NaN }])).toBe(false);
    expect(isCacheRuns([{ ...r, doing: 3 }])).toBe(false);
    expect(isCacheRuns(Array.from({ length: 101 }, () => r))).toBe(false);
    expect(isCacheRequest({ kind: 'abort', token: 3, problem: 'P1', since: 5 })).toBe(true);
    expect(isCacheRequest({ kind: 'show', problem: 'P1' })).toBe(true);
    expect(isCacheRequest({ kind: 'changed' })).toBe(true);
    expect(isCacheRequest({ kind: 'abort', problem: 'P1', since: 5 })).toBe(false);
    expect(isCacheRequest({ kind: 'abort', token: 3, problem: 'P1' })).toBe(false);
    expect(isCacheRequest({ kind: 'abort', token: 1.5, problem: 'P1', since: 5 })).toBe(false);
    expect(isCacheRequest({ kind: 'abort', token: 3, problem: 'P1', since: Infinity })).toBe(false);
    expect(isCacheAbortOutcome('ended')).toBe(true);
    expect(isCacheAbortOutcome('gone')).toBe(true);
    expect(isCacheAbortOutcome('running')).toBe(true);
    expect(isCacheAbortOutcome(true)).toBe(false);
    expect(isCacheRequest({ kind: 'show', problem: '' })).toBe(false);
    expect(isCacheRequest({ kind: 'delete', problem: 'P1' })).toBe(false);
    expect(isCacheRequest(null)).toBe(false);
  });
});

describe('the stored settings read back', () => {
  it('keeps what is well formed and drops the rest', () => {
    expect(
      validPrefs({
        theme: 'Dark',
        density: 'Huge',
        undo: 100,
        threads: -1,
        tips: false,
        updates: 'no',
        cube: 'yes',
        rot: 'Top Up',
        zAxis: 'Z Up',
        gridPlane: 'XW',
        gone: 1,
      }),
    ).toEqual({ theme: 'Dark', undo: 100, tips: false, rot: 'Top Up', zAxis: 'Z Up' });
    // the rotation methods' names before Free Spin and Top Up: back to the default
    expect(validPrefs({ rot: 'Arc-ball' })).toEqual({});
    // Z Up's name before, and the Z axis directions dropped since: back to the default
    expect(validPrefs({ zAxis: 'Z Up + Y Away' })).toEqual({ zAxis: 'Z Up' });
    expect(validPrefs({ zAxis: 'Z Away' })).toEqual({});
    expect(validPrefs({ zAxis: 'Z Up + Y Toward' })).toEqual({});
    // a new shape's size: whole, 1 to NEW_SIZE_MAX
    expect(validPrefs({ newX: 0, newY: 7, newZ: NEW_SIZE_MAX + 1 })).toEqual({ newY: 7 });
    expect(validPrefs({ slideX: 2.5, slideY: 8, slideZ: 0 })).toEqual({ slideY: 8 });
    // the label length per voxel: 1 to 14, or 0 for unlimited; the old
    // labelChars (a length for every piece) is not read
    expect(validPrefs({ labelCharsPerVoxel: 0 })).toEqual({ labelCharsPerVoxel: 0 });
    expect(validPrefs({ labelCharsPerVoxel: 14 })).toEqual({ labelCharsPerVoxel: 14 });
    expect(validPrefs({ labelCharsPerVoxel: 15 })).toEqual({});
    expect(validPrefs({ labelCharsPerVoxel: 3.5 })).toEqual({});
    expect(validPrefs({ labelChars: 8 })).toEqual({});
    // the side cards: Static or Variable, widths whole, SIDE_MIN to SIDE_MAX
    expect(validPrefs({ sidebar: 'Variable' })).toEqual({ sidebar: 'Variable' });
    expect(validPrefs({ sidebar: 'Wide' })).toEqual({});
    expect(validPrefs({ sideL: SIDE_MIN - 1, sideR: SIDE_MAX })).toEqual({ sideR: SIDE_MAX });
    expect(validPrefs({ sideL: 400.5, sideR: SIDE_MAX + 1 })).toEqual({});
    // the font size: Small, Medium or Large
    expect(validPrefs({ fontSize: 'Large' })).toEqual({ fontSize: 'Large' });
    expect(validPrefs({ fontSize: 'Huge' })).toEqual({});
    // a sliding board starts 6 by 6 by 1
    expect([DEFAULTS.slideX, DEFAULTS.slideY, DEFAULTS.slideZ]).toEqual([6, 6, 1]);
    expect(validPrefs({ ...DEFAULTS })).toEqual(DEFAULTS);
  });

  it('every default passes its own check, and the values past a range do not', () => {
    for (const k of Object.keys(PREFS) as PrefKey[]) {
      const p = PREFS[k];
      expect(validPref(k, DEFAULTS[k]), k).toBe(true);
      if (p.kind === 'int') {
        expect(p.min <= p.def && p.def <= p.max, k).toBe(true);
        expect(validPref(k, p.min - 1), k).toBe(false);
        expect(validPref(k, p.max + 1), k).toBe(false);
        expect(clampPref(k as Parameters<typeof clampPref>[0], p.max + 10), k).toBe(p.max);
      }
    }
  });

  it('maps the engine’s settings once, with the engine’s bounds', () => {
    expect(Object.fromEntries(ENGINE_PREFS)).toEqual({
      undo: 'undoDepth',
      threads: 'threads',
      memGB: 'searchMemoryGB',
      slideDiskGB: 'slideDiskGB',
      slideDiskPercent: 'slideDiskPercent',
      slideMinFreeGB: 'slideMinFreeGB',
      slideOffloadDiskGB: 'slideOffloadDiskGB',
      slideOffloadDiskPercent: 'slideOffloadDiskPercent',
      slideOffloadMinFreeGB: 'slideOffloadMinFreeGB',
      panexDiskGB: 'panexDiskGB',
    });
    for (const [k, e] of ENGINE_PREFS) {
      expect(PREFS[k].max, k).toBe(LIMITS.settings[e]);
    }
    expect(engineSettingsOf({ undo: 50, tips: false, memGB: 8 })).toEqual({
      undoDepth: 50,
      searchMemoryGB: 8,
    });
    expect(
      prefsOfEngine({
        undoDepth: 30,
        threads: 2,
        solver: 'classic',
        slideFolder: '',
        slideDiskGB: 10,
        slideDiskPercent: 0,
        slideMinFreeGB: 0,
        slideOffloadFolder: '',
        slideOffloadDiskGB: 0,
        slideOffloadDiskPercent: 0,
        slideOffloadMinFreeGB: 0,
        slideOffloadWhenFull: true,
        panexFolder: '',
        panexDiskGB: 20,
        searchMemoryGB: 4,
        log: 'off',
      }),
    ).toEqual({
      undo: 30,
      threads: 2,
      memGB: 4,
      slideDiskGB: 10,
      slideDiskPercent: 0,
      slideMinFreeGB: 0,
      slideOffloadDiskGB: 0,
      slideOffloadDiskPercent: 0,
      slideOffloadMinFreeGB: 0,
      slideDiskBy: 'Size',
      offloadDiskBy: 'Size',
      slideOffloadWhenFull: true,
      panexDiskGB: 20,
    });
    // the one engine setting that is on or off (decision 0054)
    expect(engineSettingsOf({ slideOffloadWhenFull: true })).toEqual({
      slideOffloadWhenFull: true,
    });
  });

  it('holds a disk one way at a time: the others off at the engine (decision 0050)', () => {
    const was = { ...prefs };
    try {
      setPrefs({ slideDiskGB: 300, slideDiskPercent: 0, slideMinFreeGB: 0 });
      // a share: half the disk to begin with, the size and the free space off
      expect(diskLimitChange(CACHE_DISK, 'Share')).toEqual({
        slideDiskBy: 'Share',
        slideDiskGB: 0,
        slideDiskPercent: 50,
        slideMinFreeGB: 0,
      });
      expect(engineSettingsOf(diskLimitChange(CACHE_DISK, 'Share'))).toEqual({
        slideDiskGB: 0,
        slideDiskPercent: 50,
        slideMinFreeGB: 0,
      });
      // the free space: as much as the disk has room for, 50 GB left
      setPrefs(diskLimitChange(CACHE_DISK, 'Free space'));
      expect(prefs.slideDiskGB).toBe(FREE_SPACE_GB);
      expect(prefs.slideMinFreeGB).toBe(50);
      // back to a size: automatic, not the free space's "all of it"
      expect(diskLimitChange(CACHE_DISK, 'Size')).toMatchObject({
        slideDiskGB: 0,
        slideMinFreeGB: 0,
      });
      // the offload folder's: its size stays automatic when held by the free space
      expect(diskLimitChange(OFFLOAD_DISK, 'Free space')).toEqual({
        offloadDiskBy: 'Free space',
        slideOffloadDiskGB: 0,
        slideOffloadDiskPercent: 0,
        slideOffloadMinFreeGB: 50,
      });
      // told by the engine's settings which way a disk is held
      const engine = {
        undoDepth: 25,
        threads: 0,
        solver: 'classic' as const,
        slideFolder: '',
        slideDiskGB: 0,
        slideDiskPercent: 40,
        slideMinFreeGB: 0,
        slideOffloadFolder: '/nas',
        slideOffloadDiskGB: 0,
        slideOffloadDiskPercent: 0,
        slideOffloadMinFreeGB: 100,
        slideOffloadWhenFull: false,
        panexFolder: '',
        panexDiskGB: 0,
        searchMemoryGB: 0,
        log: 'off' as const,
      };
      expect(prefsOfEngine(engine)).toMatchObject({
        slideDiskBy: 'Share',
        offloadDiskBy: 'Free space',
      });
    } finally {
      setPrefs(was);
    }
  });

  it('takes the Search Options’ defaults from the boxes’ table', () => {
    for (const b of SETTING_BOXES) {
      expect(DEFAULTS[optKey(b.name)], b.name).toBe(DEFAULT_OPTIONS[b.name]);
    }
    for (const b of BOXES) {
      expect(DEFAULT_OPTIONS[b.name], b.name).toBe(b.def);
    }
    expect(
      Object.keys(DEFAULTS)
        .filter((k) => /^opt[A-Z]/.test(k))
        .sort(),
    ).toEqual([...SETTING_BOXES.map((b) => optKey(b.name)), 'optKeepAtMost', 'optKeepEach'].sort());
  });
});

describe('Convert Assemblies to Pieces: the fields as the call', () => {
  const fields = {
    problem: 'p1',
    addTo: 'nothing' as const,
    target: 'p2',
    min: '0',
    max: '1',
    minCells: '0',
    maxCells: '1000000',
    drops: { dropDisconnected: true, dropNonMillable: true, dropIdentical: true },
  };

  it('asks for the original’s filters (millable and notchable on bricks only)', () => {
    expect(toShapesParams(fields, false)).toEqual({
      problem: 'p1',
      addTo: 'nothing',
      min: 0,
      max: 1,
      minCells: 0,
      maxCells: 1000000,
      dropDisconnected: true,
      dropMirror: false,
      dropSymmetric: false,
      dropIdentical: true,
    });
    expect(toShapesParams({ ...fields, addTo: 'problem' }, true)).toMatchObject({
      dropNonMillable: true,
      dropNonNotchable: false,
      target: 'p2',
    });
  });

  it('refuses a range that is not one', () => {
    expect(typeof toShapesParams({ ...fields, min: '3', max: '2' }, true)).toBe('string');
    expect(typeof toShapesParams({ ...fields, max: 'x' }, true)).toBe('string');
    expect(typeof toShapesParams({ ...fields, max: '70000' }, true)).toBe('string');
    expect(typeof toShapesParams({ ...fields, minCells: '-1' }, true)).toBe('string');
  });
});

describe('an export’s file, written as the core writes a puzzle', () => {
  let dir = '';
  afterEach(() => {
    if (dir !== '') {
      chmodSync(dir, 0o755);
      rmSync(dir, { recursive: true, force: true });
      dir = '';
    }
  });
  const fresh = (): string => {
    dir = mkdtempSync(join(tmpdir(), 'sl-export-'));
    return dir;
  };

  it('writes a new file and replaces an old one whole, leaving no temporary file', async () => {
    const d = fresh();
    const f = join(d, 'a.png');
    await writeFileSafely(f, new Uint8Array([1, 2, 3]));
    expect([...readFileSync(f)]).toEqual([1, 2, 3]);
    await writeFileSafely(f, new Uint8Array([4]));
    expect([...readFileSync(f)]).toEqual([4]);
    expect(readdirSync(d)).toEqual(['a.png']);
  });

  it('writes the file a link names and keeps the link', async () => {
    const d = fresh();
    mkdirSync(join(d, 'real'));
    const target = join(d, 'real', 'b.svg');
    writeFileSync(target, 'old');
    const link = join(d, 'b.svg');
    symlinkSync(join('real', 'b.svg'), link);
    await writeFileSafely(link, new TextEncoder().encode('new'));
    expect(lstatSync(link).isSymbolicLink()).toBe(true);
    expect(readFileSync(target, 'utf8')).toBe('new');
    expect(readdirSync(join(d, 'real'))).toEqual(['b.svg']);
  });

  it('refuses a read-only file and leaves it, and keeps a file’s permissions', async () => {
    const d = fresh();
    const locked = join(d, 'c.stl');
    writeFileSync(locked, 'old');
    chmodSync(locked, 0o444);
    await expect(writeFileSafely(locked, new Uint8Array([1]))).rejects.toThrow(
      'c.stl is read-only',
    );
    expect(readFileSync(locked, 'utf8')).toBe('old');
    const own = join(d, 'd.glb');
    writeFileSync(own, 'old');
    chmodSync(own, 0o600);
    await writeFileSafely(own, new Uint8Array([1]));
    expect(statSync(own).mode & 0o777).toBe(0o600);
  });

  it('fails without touching the old file when the temporary file cannot be made', async () => {
    const d = fresh();
    const f = join(d, 'e.png');
    writeFileSync(f, 'old');
    // the file may be written, its folder not: no temporary file beside it
    chmodSync(d, 0o555);
    await expect(writeFileSafely(f, new Uint8Array([1]))).rejects.toThrow(
      'could not write e.png (EACCES)',
    );
    chmodSync(d, 0o755);
    expect(readFileSync(f, 'utf8')).toBe('old');
    expect(readdirSync(d)).toEqual(['e.png']);
  });

  it('never writes through a link at the old temporary file’s name, and leaves it', async () => {
    const d = fresh();
    const victim = join(d, 'victim.txt');
    writeFileSync(victim, 'untouched');
    const f = join(d, 'f.png');
    symlinkSync('victim.txt', `${f}.tmp`);
    await writeFileSafely(f, new TextEncoder().encode('PNG'));
    expect(readFileSync(victim, 'utf8')).toBe('untouched');
    expect(lstatSync(f).isSymbolicLink()).toBe(false);
    expect(readFileSync(f, 'utf8')).toBe('PNG');
    expect(readdirSync(d).sort()).toEqual(['f.png', 'f.png.tmp', 'victim.txt']);
  });

  it('lets two exports to one file at once both finish, the file one of them whole (cleanup item 7.4)', async () => {
    const d = fresh();
    const f = join(d, 'g.stl');
    const a = new Uint8Array(8_000_000).fill(65);
    const b = new Uint8Array(6_000_000).fill(66);
    for (let round = 0; round < 5; round++) {
      await Promise.all([writeFileSafely(f, a), writeFileSafely(f, b)]);
      const got = readFileSync(f);
      expect([a.length, b.length]).toContain(got.length);
      expect(got.every((x) => x === (got.length === a.length ? 65 : 66))).toBe(true);
      expect(readdirSync(d)).toEqual(['g.stl']);
    }
  });

  it('lets a window write only a path its dialog gave for an export, once, with the kind’s extension', () => {
    const ext = {
      image: '.png',
      vector: '.svg',
      stl: '.stl',
      glb: '.glb',
      scad: '.scad',
      moves: '.slmoves',
    } as const;
    const grants = new ExportGrants<object>((k) => ext[k]);
    const a = {};
    const b = {};
    grants.grant(a, '/x/view.png', 'image');
    expect(grants.take(b, '/x/view.png')).toBeNull();
    expect(grants.take(a, '/x/other.png')).toBeNull();
    expect(grants.take(a, '/x/view.png')).toBe('image');
    expect(grants.take(a, '/x/view.png')).toBeNull();
    grants.grant(a, '/x/puzzle.xmpuzzle', 'glb');
    expect(grants.take(a, '/x/puzzle.xmpuzzle')).toBeNull();
  });

  it('lets a window write a solution’s pieces only into the folder its dialog gave last', () => {
    const folders = new FolderGrants<object>();
    const a = {};
    const b = {};
    expect(folders.has(a, '/x')).toBe(false);
    folders.grant(a, '/x');
    expect(folders.has(a, '/x')).toBe(true);
    expect(folders.has(b, '/x')).toBe(false);
    folders.grant(a, '/y');
    expect(folders.has(a, '/x')).toBe(false);
    expect(folders.has(a, '/y')).toBe(true);
  });

  it('takes only the names the engine gives a solution’s pieces', () => {
    for (const ok of ['Frame1.stl', 'S4.stl', 'Frame1-S4.stl', '__l.stl', 'a_b_c_d.stl']) {
      expect(isPieceFileName(ok), ok).toBe(true);
    }
    for (const bad of [
      '../x.stl',
      'a/b.stl',
      'a\\b.stl',
      '.stl',
      'x.STL',
      'x.xmpuzzle',
      'x.stl.png',
      'a b.stl',
      `${'x'.repeat(252)}.stl`,
    ]) {
      expect(isPieceFileName(bad), bad).toBe(false);
    }
  });
});

describe('a file replaced (replace-file.ts, cleanup item 7.4)', () => {
  it('lets two writes to one target at once both settle, the target one of them whole', async () => {
    const d = dir();
    const f = join(d, 'state.json');
    const a = 'a'.repeat(5_000_000);
    const b = 'b'.repeat(3_000_000);
    for (let round = 0; round < 5; round++) {
      const results = await Promise.allSettled([replaceFile(f, a), replaceFile(f, b)]);
      expect(results.map((r) => r.status)).toEqual(['fulfilled', 'fulfilled']);
      const got = readFileSync(f, 'utf8');
      expect([a, b]).toContain(got);
      expect(readdirSync(d)).toEqual(['state.json']);
    }
  });

  it('names each write’s temporary file its own, and knows them', () => {
    const one = tempName('/x/state.json');
    expect(one).not.toBe(tempName('/x/state.json'));
    expect(one).toMatch(/^\/x\/state\.json\.\d+\.[0-9a-f]{12}\.tmp$/);
    const name = one.slice('/x/'.length);
    expect(isTempOf(name, 'state.json')).toBe(true);
    expect(isTempOf(name, 'state')).toBe(false);
    expect(isTempOf('state.json.tmp', 'state.json')).toBe(false);
  });

  it('removes its temporary file and leaves the target when the rename fails', async () => {
    const d = dir();
    // a folder at the target's name: the rename cannot replace it
    const f = join(d, 'in-the-way');
    mkdirSync(join(f, 'inside'), { recursive: true });
    await expect(replaceFile(f, 'x')).rejects.toMatchObject({ syscall: 'rename' });
    expect(() => {
      replaceFileSync(f, 'x');
    }).toThrow();
    expect(readdirSync(d)).toEqual(['in-the-way']);
  });

  it('replaces synchronously too, leaving no temporary file', () => {
    const d = dir();
    const f = join(d, 'shapelogic.log');
    writeFileSync(f, 'old');
    replaceFileSync(f, new Uint8Array([110, 101, 119]));
    expect(readFileSync(f, 'utf8')).toBe('new');
    expect(readdirSync(d)).toEqual(['shapelogic.log']);
  });
});
