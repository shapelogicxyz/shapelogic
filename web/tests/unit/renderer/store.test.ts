// SPDX-License-Identifier: GPL-3.0-or-later
//
// The renderer's store and mesh cache over a stand-in for the engine proxy:
// no call before the engine runs; everything loaded when it runs and again
// when it was restarted (a new document, ids not taken for the old ones);
// document.changed reloads the snapshot, and only the newest load counts;
// meshes coalesced by their key, dropped by what document.changed names and
// bounded by their frames' bytes;
// the rescue copy's bytes asked for gzip-compressed; the Play tab's games
// unsaved by the newest of the snapshot and a sent game's answer, and sent
// before a save; a save's backups around the write (FILE-REPAIRS-AND-BACKUPS-
// PLAN stage E): the changes list and the `before` copy first, the write
// only once both are done, then the file backed up with the list and the
// reason; a backup not kept, or a list not had, fails no save, but the
// cleanup save on open is not made without its `before` copy; the repairs
// a failed one left keep the document unsaved until a save writes them
// (stage F).

import { describe, expect, it } from 'vitest';

import type { EngineStatus } from '../../../src/engine/client-types.ts';
import { EngineError } from '../../../src/engine/errors.ts';
import { MeshCache } from '../../../src/renderer/view3d/meshcache.ts';
import { toBase64 } from '../../../src/engine/base64.ts';
import { isMergeStep, Store } from '../../../src/renderer/state/store.ts';
import { backupFailureText } from '../../../src/renderer/state/save-backup.ts';
import type { BackupChanges, BackupKept, SaveReason } from '../../../src/engine/app-bridge.ts';
import type { EngineLink } from '../../../src/renderer/state/store.ts';

interface Call {
  method: string;
  params: unknown;
  coalesce: string | undefined;
  resolve(v: unknown): void;
  reject(e: unknown): void;
}

class FakeEngine {
  status: EngineStatus | null = null;
  calls: Call[] = [];
  private statusHandlers: ((s: EngineStatus) => void)[] = [];
  private eventHandlers = new Map<string, ((p: unknown) => void)[]>();
  readonly link: EngineLink;

  constructor() {
    // eslint-disable-next-line @typescript-eslint/no-this-alias
    const self = this;
    this.link = {
      get status() {
        return self.status;
      },
      onStatus: (h) => {
        this.statusHandlers.push(h);
        return () => undefined;
      },
      on: (e, h) => {
        const list = this.eventHandlers.get(e) ?? [];
        list.push(h as (p: unknown) => void);
        this.eventHandlers.set(e, list);
        return () => undefined;
      },
      onEvent: () => () => undefined,
      call: (method: string, params?: unknown, options?: { coalesce?: string }) =>
        new Promise((resolve, reject) => {
          this.calls.push({ method, params, coalesce: options?.coalesce, resolve, reject });
        }),
    };
  }

  setStatus(s: EngineStatus): void {
    this.status = s;
    for (const h of this.statusHandlers) {
      h(s);
    }
  }

  emit(event: string, params: unknown): void {
    for (const h of this.eventHandlers.get(event) ?? []) {
      h(params);
    }
  }

  /** Answers the first waiting call of a method. */
  answer(method: string, value: unknown): void {
    const i = this.calls.findIndex((c) => c.method === method);
    if (i < 0) {
      throw new Error(`no ${method} waiting`);
    }
    const [c] = this.calls.splice(i, 1);
    c?.resolve(value);
  }

  /** Fails the first waiting call of a method. */
  fail(method: string, e: unknown): void {
    const i = this.calls.findIndex((c) => c.method === method);
    const [c] = i < 0 ? [] : this.calls.splice(i, 1);
    if (c === undefined) {
      throw new Error(`no ${method} waiting`);
    }
    c.reject(e);
  }
}

const tick = (): Promise<void> => new Promise((r) => setTimeout(r, 0));

const snapshot = (revision: number, shapes: string[], playUnsaved = false) => ({
  revision,
  dirty: false,
  playUnsaved,
  grid: 'bricks',
  path: null,
  notes: '',
  canUndo: false,
  canRedo: false,
  solving: false,
  shapes: shapes.map((id, i) => ({
    id,
    label: `S${i + 1}`,
    name: '',
    size: [1, 1, 1],
    fixed: 1,
    variable: 0,
    weight: 1,
    color: null,
  })),
  colors: [],
  problems: [],
});

async function running(f: FakeEngine, restarts = 0, shapes = ['s1', 's2']): Promise<void> {
  f.setStatus({ state: 'running', version: '1', restarts });
  f.answer('document.get', snapshot(restarts * 10 + 1, shapes));
  f.answer('engine.info', { grids: [] });
  f.answer('settings.get', { undoDepth: 25, threads: 0, solver: 'classic' });
  await tick();
}

describe('the store', () => {
  it('calls nothing before the engine runs, then loads everything', async () => {
    const f = new FakeEngine();
    const store = new Store(f.link);
    const kinds: string[] = [];
    store.subscribe((c) => kinds.push(c.kind));
    expect(f.calls).toEqual([]);
    f.setStatus({ state: 'exited', code: null, signal: 'SIGKILL', stderr: '' });
    expect(f.calls).toEqual([]);
    await running(f);
    expect(store.snapshot?.revision).toBe(1);
    expect(store.selected).toBe('s1');
    expect(store.settings?.undoDepth).toBe(25);
    expect(kinds).toEqual(['status', 'status', 'document', 'settings']);
    expect(store.generation).toBe(0);
  });

  it('loads again when the engine was restarted: a new document, the selection gone', async () => {
    const f = new FakeEngine();
    const store = new Store(f.link);
    await running(f);
    store.select('s2');
    let restarted = false;
    store.subscribe((c) => {
      if (c.kind === 'document') {
        restarted = c.restarted;
      }
    });
    f.setStatus({ state: 'exited', code: null, signal: 'SIGKILL', stderr: '' });
    await running(f, 1, ['s1']);
    expect(restarted).toBe(true);
    expect(store.generation).toBe(1);
    expect(store.selected).toBe('s1');
    // the same restart count told again (a status asked for) loads nothing
    f.setStatus({ state: 'running', version: '1', restarts: 1 });
    expect(f.calls).toEqual([]);
  });

  it('reloads the snapshot on document.changed; the newest load counts', async () => {
    const f = new FakeEngine();
    const store = new Store(f.link);
    await running(f);
    f.emit('document.changed', { revision: 2, what: ['shapes'], shapes: ['s1'], problems: [] });
    f.emit('document.changed', { revision: 3, what: ['shapes'], shapes: [], problems: [] });
    expect(f.calls.map((c) => c.method)).toEqual(['document.get', 'document.get']);
    const [older, newer] = f.calls.splice(0);
    newer?.resolve(snapshot(3, ['s1']));
    older?.resolve(snapshot(2, ['s1', 's2']));
    await tick();
    expect(store.snapshot?.revision).toBe(3);
    expect(store.snapshot?.shapes).toHaveLength(1);
  });

  it('opens bytes: a new document, its name shown', async () => {
    const f = new FakeEngine();
    const store = new Store(f.link);
    await running(f);
    store.select('s2');
    const opened = store.openBytes('x.xmpuzzle', new Uint8Array([104, 105]));
    expect(f.calls[0]?.params).toEqual({ data: 'aGk=' });
    f.answer('document.openBytes', snapshot(5, ['s1', 's2']));
    await opened;
    expect(store.displayName).toBe('x.xmpuzzle');
    expect(store.generation).toBe(1);
    expect(store.selected).toBe('s1');
  });

  it('reopens a rescue copy by its file, as the file it stands for, with unsaved changes', async () => {
    const f = new FakeEngine();
    const store = new Store(f.link);
    await running(f);
    const reopened = store.openRescue('/data/__rescue.xmpuzzle', '/p/x.xmpuzzle', 'x.xmpuzzle');
    expect(f.calls.map((c) => [c.method, c.params])).toEqual([
      ['document.open', { path: '/data/__rescue.xmpuzzle', as: '/p/x.xmpuzzle', dirty: true }],
    ]);
    f.answer('document.open', snapshot(5, ['s1']));
    await reopened;
    expect(store.displayName).toBeNull();
    const untitled = store.openRescue('/data/__rescue.xmpuzzle', null, 'Untitled');
    expect(f.calls[0]?.params).toEqual({ path: '/data/__rescue.xmpuzzle', as: null, dirty: true });
    f.answer('document.open', snapshot(6, ['s1']));
    await untitled;
    expect(store.displayName).toBe('Untitled');
  });

  it('gives the engine back a rescue copy’s base, and none when the record has none', async () => {
    const f = new FakeEngine();
    const store = new Store(f.link);
    await running(f);
    const reopened = store.openRescue('/data/__rescue.xmpuzzle', '/p/x.xmpuzzle', 'x', 12, 'b1');
    expect(f.calls.map((c) => [c.method, c.params])).toEqual([
      [
        'document.open',
        { path: '/data/__rescue.xmpuzzle', as: '/p/x.xmpuzzle', dirty: true, base: 'b1' },
      ],
    ]);
    f.answer('document.open', snapshot(5, ['s1']));
    await reopened;
    // an empty one is no base (the engine would list the changes as not known either way)
    const empty = store.openRescue('/data/__rescue.xmpuzzle', null, 'Untitled', 13, '');
    expect(f.calls[0]?.params).toEqual({ path: '/data/__rescue.xmpuzzle', as: null, dirty: true });
    f.answer('document.open', snapshot(6, ['s1']));
    await empty;
  });

  it('keeps the revision a rescue copy was written at for the document it reopened', async () => {
    const f = new FakeEngine();
    const store = new Store(f.link);
    await running(f);
    const reopened = store.openRescue('/data/__rescue.xmpuzzle', null, 'Untitled', 12);
    f.answer('document.open', snapshot(5, ['s1']));
    await reopened;
    expect(store.rescuedAt).toBe(12);
    const opened = store.openPath('/p/y.xmpuzzle');
    f.answer('document.open', snapshot(6, ['s1']));
    await opened;
    expect(store.rescuedAt).toBeNull();
  });

  it('counts the Play tab’s games unsaved by the newest of the snapshot and a sent game', async () => {
    const f = new FakeEngine();
    const store = new Store(f.link);
    await running(f);
    const kinds: string[] = [];
    store.subscribe((c) => kinds.push(c.kind));
    expect(store.unsaved).toBe(false);
    // a game sent: no revision, the answer says unsaved
    const sent = store.sendGame('p1', 1, { text: '{}', moves: 3, at: 2 });
    expect(f.calls.map((c) => [c.method, c.params])).toEqual([
      [
        'document.setPlayState',
        { problem: 'p1', revision: 1, game: { text: '{}', moves: 3, at: 2 } },
      ],
    ]);
    f.answer('document.setPlayState', { unsaved: true });
    await sent;
    expect(store.unsaved).toBe(true);
    expect(store.playSent).toBe(1);
    expect(kinds).toEqual(['unsaved', 'play']);
    // the same again: counted, no change of unsaved told
    const again = store.sendGame('p1', 1, { text: '{}', moves: 3, at: 1 });
    f.answer('document.setPlayState', { unsaved: true });
    await again;
    expect(store.playSent).toBe(2);
    expect(kinds).toEqual(['unsaved', 'play', 'play']);
    // a snapshot read after it (a save's) says saved: the newest answer wins
    f.emit('document.changed', { revision: 2, what: ['notes'], shapes: [], problems: [] });
    f.answer('document.get', { ...snapshot(2, ['s1', 's2']), playUnsaved: false });
    await tick();
    expect(store.unsaved).toBe(false);
    // and a game sent after that, unsaved again
    const third = store.sendGame('p1', 2, null);
    f.answer('document.setPlayState', { unsaved: true });
    await third;
    expect(store.unsaved).toBe(true);
    // an answer taken after another document replaced the old one counts nothing
    const opened = store.openPath('/p/z.xmpuzzle');
    const late = store.sendGame('p1', 2, null);
    f.answer('document.open', snapshot(9, ['s1'], true));
    await opened;
    f.answer('document.setPlayState', { unsaved: false });
    await late;
    expect(store.playSent).toBe(3);
    expect(store.unsaved).toBe(true);
  });

  it('sends the Play tab’s games waiting before a save, and saves only once they are answered', async () => {
    const f = new FakeEngine();
    const store = new Store(f.link);
    await running(f);
    let flushed: () => void = () => undefined;
    let flushes = 0;
    store.playSource = {
      flush: () =>
        new Promise<void>((resolve) => {
          flushes++;
          flushed = resolve;
        }),
      reload: () => Promise.resolve(),
    };
    const saving = store.save('/p/x.xmpuzzle');
    await tick();
    expect(flushes).toBe(1);
    expect(f.calls).toEqual([]);
    flushed();
    await tick();
    // (with the revision of the document it means: an open the engine took first is not written)
    expect(f.calls.map((c) => [c.method, c.params])).toEqual([
      ['document.save', { path: '/p/x.xmpuzzle', revision: 1 }],
    ]);
    f.answer('document.save', { revision: 2, path: '/p/x.xmpuzzle', solving: [] });
    await tick();
    f.answer('document.get', snapshot(2, ['s1', 's2']));
    // the file, and how each running problem was written (none ran)
    // (no backups asked for: none kept)
    expect(await saving).toEqual({ path: '/p/x.xmpuzzle', solving: [], backup: null });
  });

  it('sends the Play tab’s games before a merge’s undo or redo, and reloads them after', async () => {
    const f = new FakeEngine();
    const store = new Store(f.link);
    await running(f);
    const did: string[] = [];
    store.playSource = {
      flush: () => {
        did.push('flush');
        return Promise.resolve();
      },
      reload: () => {
        did.push('reload');
        return Promise.resolve();
      },
    };
    // a merge's step: the games go first, the engine's are read again after its revision
    const undone = store.undoRedo(false);
    await tick();
    f.answer('edit.history', { undo: ['Add shape', 'Merge “Bob.xmpuzzle”'], redo: [] });
    await tick();
    expect(did).toEqual(['flush']);
    f.answer('edit.undo', { revision: 2 });
    await tick();
    expect(did).toEqual(['flush']);
    f.emit('document.changed', { revision: 2, what: [], shapes: [], problems: [] });
    f.answer('document.get', snapshot(2, ['s1', 's2']));
    expect(await undone).toBe('Merge “Bob.xmpuzzle”');
    expect(did).toEqual(['flush', 'reload']);
    // any other step: neither
    did.length = 0;
    const redone = store.undoRedo(true);
    await tick();
    f.answer('edit.history', { undo: ['Add shape'], redo: ['Rename shape'] });
    await tick();
    f.answer('edit.redo', { revision: 3 });
    await tick();
    f.emit('document.changed', { revision: 3, what: [], shapes: [], problems: [] });
    f.answer('document.get', snapshot(3, ['s1', 's2']));
    expect(await redone).toBe('Rename shape');
    expect(did).toEqual([]);
    expect(isMergeStep('Merge “Carol.xmpuzzle”')).toBe(true);
    expect(isMergeStep('Merge')).toBe(false);
    expect(isMergeStep(undefined)).toBe(false);
  });

  it('waits for the Play tab’s games a bounded time before a question (flushPlay)', async () => {
    const reload = (): Promise<void> => Promise.resolve();
    const f = new FakeEngine();
    const store = new Store(f.link);
    // no engine running, or no Play tab: nothing to wait for
    store.playSource = { flush: () => new Promise<void>(() => undefined), reload };
    expect(await store.flushPlay(10)).toBe(true);
    await running(f);
    store.playSource = null;
    expect(await store.flushPlay(10)).toBe(true);
    // answered: true
    store.playSource = { flush: () => Promise.resolve(), reload };
    expect(await store.flushPlay(10_000)).toBe(true);
    // a stalled engine never answers: false after the wait, not held up for ever
    store.playSource = { flush: () => new Promise<void>(() => undefined), reload };
    const t0 = Date.now();
    expect(await store.flushPlay(30)).toBe(false);
    expect(Date.now() - t0).toBeLessThan(2000);
  });

  it('reports failed calls, except while the engine restarts', async () => {
    const f = new FakeEngine();
    const store = new Store(f.link);
    const errors: unknown[] = [];
    store.onError((e) => errors.push(e));
    await running(f);
    f.emit('document.changed', { revision: 2, what: ['shapes'], shapes: [], problems: [] });
    f.calls.splice(0)[0]?.reject(new EngineError(0, 'disconnected', 'gone', 'document.get'));
    await tick();
    expect(errors).toEqual([]);
    f.emit('document.changed', { revision: 2, what: ['shapes'], shapes: [], problems: [] });
    f.calls.splice(0)[0]?.reject(new EngineError(-32603, 'internal', 'broken', 'document.get'));
    await tick();
    expect(errors).toHaveLength(1);
  });

  it('writes base64 of any length', () => {
    expect(toBase64(new Uint8Array([]))).toBe('');
    const big = new Uint8Array(100_000).map((_, i) => i % 251);
    expect(atob(toBase64(big)).length).toBe(100_000);
    expect(atob(toBase64(big)).charCodeAt(99_999)).toBe(99_999 % 251);
  });
});

describe('the mesh cache', () => {
  it('coalesces by shape, style and transformation, and keeps what was asked at this revision', () => {
    const f = new FakeEngine();
    const cache = new MeshCache(f.link);
    const p1 = cache.get('s1', 'drawing', 4);
    expect(cache.get('s1', 'drawing', 4)).toBe(p1);
    expect(cache.get('s1', 'drawing', 3)).toBe(p1);
    expect(f.calls).toHaveLength(1);
    expect(f.calls[0]?.coalesce).toBe('mesh:s1:drawing:0');
    expect(f.calls[0]?.params).toEqual({ shape: 's1', style: 'drawing' });
    // a later revision asks again
    expect(cache.get('s1', 'drawing', 5)).not.toBe(p1);
    void cache.get('s1', 'flat', 5, 7);
    expect(f.calls[2]?.coalesce).toBe('mesh:s1:flat:7');
    expect(f.calls[2]?.params).toEqual({ shape: 's1', style: 'flat', transformation: 7 });
  });

  it('drops what document.changed names: its shapes, or every shape', () => {
    const f = new FakeEngine();
    const cache = new MeshCache(f.link);
    const a = cache.get('s1', 'drawing', 1);
    const b = cache.get('s2', 'drawing', 1);
    f.emit('document.changed', { revision: 2, what: ['shapes'], shapes: ['s1'], problems: [] });
    expect(cache.get('s1', 'drawing', 1)).not.toBe(a);
    expect(cache.get('s2', 'drawing', 1)).toBe(b);
    f.emit('document.changed', { revision: 3, what: ['problems'], shapes: [], problems: ['p1'] });
    expect(cache.get('s2', 'drawing', 1)).toBe(b);
    f.emit('document.changed', { revision: 4, what: ['colors'], shapes: [], problems: [] });
    expect(cache.get('s2', 'drawing', 1)).not.toBe(b);
  });

  it('is bounded by the bytes of its frames, the least recently used out first', async () => {
    const f = new FakeEngine();
    const cache = new MeshCache(f.link, 100);
    const answer = async (i: number, bytes: number): Promise<void> => {
      f.calls[i]?.resolve({ frame: { bytes } });
      await tick();
    };
    const a = cache.get('a', 'drawing', 1);
    const b = cache.get('b', 'drawing', 1);
    const c = cache.get('c', 'drawing', 1);
    await answer(0, 40);
    await answer(1, 40);
    expect(cache.keptBytes).toBe(80);
    expect(cache.kept('a', 'drawing')).toEqual({ frame: { bytes: 40 } });
    // a used again: b is now the oldest
    expect(cache.get('a', 'drawing', 1)).toBe(a);
    await answer(2, 40);
    expect(cache.keptBytes).toBe(80);
    expect(cache.kept('b', 'drawing')).toBeNull();
    expect(cache.get('a', 'drawing', 1)).toBe(a);
    expect(cache.get('c', 'drawing', 1)).toBe(c);
    expect(cache.get('b', 'drawing', 1)).not.toBe(b);
    expect(f.calls).toHaveLength(4);
    // a mesh bigger than the bound is handed out, not kept
    const big = cache.get('big', 'drawing', 1);
    await answer(4, 101);
    await expect(big).resolves.toEqual({ frame: { bytes: 101 } });
    expect(cache.kept('big', 'drawing')).toBeNull();
    // what document.changed drops leaves the count
    f.emit('document.changed', { revision: 2, what: ['shapes'], shapes: ['a'], problems: [] });
    expect(cache.keptBytes).toBe(40);
    f.emit('document.changed', { revision: 3, what: ['colors'], shapes: [], problems: [] });
    expect(cache.keptBytes).toBe(0);
  });

  it('forgets a failed request', async () => {
    const f = new FakeEngine();
    const cache = new MeshCache(f.link);
    const p = cache.get('s1', 'drawing', 1);
    f.calls[0]?.reject(new EngineError(0, 'superseded', 'newer', 'shape.mesh'));
    await expect(p).rejects.toThrow();
    expect(cache.get('s1', 'drawing', 1)).not.toBe(p);
  });
});

/** The main process's side of a save's backups, each call kept and answered by hand. */
class FakeBackups {
  readonly calls: (
    | { kind: 'before'; path: string; answer: (k: BackupKept | Error) => void }
    | {
        kind: 'keep';
        path: string;
        reason: SaveReason;
        changes: BackupChanges;
        answer: (k: BackupKept | Error) => void;
      }
  )[] = [];

  private settle(resolve: (k: BackupKept) => void, reject: (e: Error) => void) {
    return (k: BackupKept | Error): void => {
      if (k instanceof Error) {
        reject(k);
      } else {
        resolve(k);
      }
    };
  }

  keepBeforeSave = (path: string): Promise<BackupKept> =>
    new Promise((resolve, reject) => {
      this.calls.push({ kind: 'before', path, answer: this.settle(resolve, reject) });
    });

  backUpSave = (path: string, reason: SaveReason, changes: BackupChanges): Promise<BackupKept> =>
    new Promise((resolve, reject) => {
      this.calls.push({
        kind: 'keep',
        path,
        reason,
        changes,
        answer: this.settle(resolve, reject),
      });
    });
}

const NOTES = { kind: 'notes', severity: 'edit', subject: 'Notes', text: 'changed' } as const;

/** A store over a running engine with a document of this file, its backups kept by `b`. */
async function storeWithFile(f: FakeEngine, b: FakeBackups, path: string): Promise<Store> {
  const store = new Store(f.link);
  store.backups = b;
  await running(f);
  const opened = store.openPath(path);
  f.answer('document.open', { ...snapshot(5, ['s1']), path });
  await opened;
  return store;
}

describe('a save’s backups', () => {
  it('ask the list and the `before` copy first, write once both are done, then back up the file written', async () => {
    const f = new FakeEngine();
    const b = new FakeBackups();
    const store = await storeWithFile(f, b, '/p/z.xmpuzzle');
    const saving = store.save();
    await tick();
    // steps 1 and 2 side by side; no write before both are done
    expect(f.calls.map((c) => c.method)).toEqual(['document.changes']);
    expect(b.calls.map((c) => [c.kind, c.path])).toEqual([['before', '/p/z.xmpuzzle']]);
    f.answer('document.changes', {
      revision: 5,
      dirty: true,
      sameAsSaved: false,
      origin: 'opened',
      entries: [NOTES],
      more: 2,
      moreLost: 0,
    });
    await tick();
    expect(f.calls).toEqual([]);
    b.calls[0]?.answer({ ok: true, kept: 'abc/20261210T153012Z-1' });
    await tick();
    // step 3
    expect(f.calls.map((c) => [c.method, c.params])).toEqual([['document.save', { revision: 5 }]]);
    expect(b.calls).toHaveLength(1);
    f.answer('document.save', { revision: 6, path: '/p/z.xmpuzzle', solving: [] });
    await tick();
    // step 4: the file written, with the list and the reason
    expect(b.calls[1]).toMatchObject({
      kind: 'keep',
      path: '/p/z.xmpuzzle',
      reason: 'save',
      changes: { entries: [NOTES], more: 2, origin: 'opened', repairs: [] },
    });
    f.answer('document.get', snapshot(6, ['s1']));
    await tick();
    // the save waits for its backup
    let done = false;
    void saving.then(() => {
      done = true;
    });
    await tick();
    expect(done).toBe(false);
    b.calls[1]?.answer({ ok: true, kept: 'abc/20261210T153013Z-1' });
    expect(await saving).toEqual({ path: '/p/z.xmpuzzle', solving: [], backup: null });
  });

  it('fail no save when a backup is not kept or the list cannot be had', async () => {
    const f = new FakeEngine();
    const b = new FakeBackups();
    const store = await storeWithFile(f, b, '/p/z.xmpuzzle');
    // Save As: the path chosen is the one backed up, as Save As
    const saving = store.save('/q/copy.xmpuzzle');
    await tick();
    f.fail('document.changes', new EngineError(0, 'disconnected', 'gone', 'document.changes'));
    b.calls[0]?.answer(new Error('disk full'));
    await tick();
    expect(b.calls[0]?.path).toBe('/q/copy.xmpuzzle');
    f.answer('document.save', { revision: 6, path: '/q/copy.xmpuzzle', solving: [] });
    await tick();
    expect(b.calls[1]).toMatchObject({
      kind: 'keep',
      path: '/q/copy.xmpuzzle',
      reason: 'saveAs',
      changes: { entries: null, more: 0, origin: null, repairs: [] },
    });
    b.calls[1]?.answer({ ok: false, error: 'ENOSPC: no space left on device.' });
    f.answer('document.get', { ...snapshot(6, ['s1']), path: '/q/copy.xmpuzzle' });
    expect(await saving).toEqual({
      path: '/q/copy.xmpuzzle',
      solving: [],
      backup:
        'No backup was kept of this save: ENOSPC: no space left on device. No backup was kept of the file as it was before: disk full.',
    });
    // a keep that rejects (the main process gone) fails no save either
    const again = store.save();
    await tick();
    f.answer('document.changes', {
      revision: 6,
      dirty: false,
      sameAsSaved: false,
      origin: 'opened',
      entries: [],
      more: 0,
      moreLost: 0,
    });
    b.calls[2]?.answer({ ok: true, kept: null });
    await tick();
    f.answer('document.save', { revision: 7, path: '/q/copy.xmpuzzle', solving: [] });
    await tick();
    b.calls[3]?.answer(new Error('not a ShapeLogic window'));
    f.answer('document.get', { ...snapshot(7, ['s1']), path: '/q/copy.xmpuzzle' });
    expect((await again).backup).toBe('No backup was kept of this save: not a ShapeLogic window.');
  });

  it('record a cleanup save on open by its repairs, and back up nothing after a write that failed', async () => {
    const f = new FakeEngine();
    const b = new FakeBackups();
    const store = await storeWithFile(f, b, '/p/old.xmpuzzle');
    const repairs = [
      { kind: 'shapeUids', cls: 'cleanup', count: 2, text: '2 shapes given a uid' },
    ] as const;
    const saving = store.save(undefined, { reason: 'fixOnOpen', repairs: [...repairs] });
    await tick();
    f.answer('document.changes', {
      revision: 5,
      dirty: false,
      sameAsSaved: false,
      origin: 'opened',
      entries: [],
      more: 0,
      moreLost: 0,
    });
    b.calls[0]?.answer({ ok: true, kept: 'abc/1' });
    await tick();
    f.answer('document.save', { revision: 6, path: '/p/old.xmpuzzle', solving: [] });
    await tick();
    expect(b.calls[1]).toMatchObject({
      reason: 'fixOnOpen',
      changes: { entries: [], repairs },
    });
    b.calls[1]?.answer({ ok: true, kept: 'abc/2' });
    f.answer('document.get', { ...snapshot(6, ['s1']), path: '/p/old.xmpuzzle' });
    expect((await saving).backup).toBeNull();

    // a write that failed: the `before` copy only, no backup after it
    const failing = store.save();
    await tick();
    f.answer('document.changes', {
      revision: 6,
      dirty: true,
      sameAsSaved: false,
      origin: 'opened',
      entries: [NOTES],
      more: 0,
      moreLost: 0,
    });
    b.calls[2]?.answer({ ok: true, kept: null });
    await tick();
    f.fail('document.save', new EngineError(0, 'io_error', 'read-only', 'document.save'));
    await expect(failing).rejects.toThrow('read-only');
    expect(b.calls.map((c) => c.kind)).toEqual(['before', 'keep', 'before']);
  });

  it('make no cleanup save on open without a backup of the file as it was', async () => {
    const f = new FakeEngine();
    const b = new FakeBackups();
    const store = await storeWithFile(f, b, '/p/old.xmpuzzle');
    const why = { reason: 'fixOnOpen', repairs: [] } as const;
    const refused = store.save(undefined, why);
    await tick();
    f.answer('document.changes', {
      revision: 5,
      dirty: false,
      sameAsSaved: false,
      origin: 'opened',
      entries: [],
      more: 0,
      moreLost: 0,
    });
    b.calls[0]?.answer({ ok: false, error: 'EACCES: permission denied.' });
    await expect(refused).rejects.toThrow(
      'Not saved: no backup of the file could be kept first (EACCES: permission denied)',
    );
    // the main process gone: the same
    const gone = store.save(undefined, why);
    await tick();
    f.answer('document.changes', {
      revision: 5,
      dirty: false,
      sameAsSaved: false,
      origin: 'opened',
      entries: [],
      more: 0,
      moreLost: 0,
    });
    b.calls[1]?.answer(new Error('not a ShapeLogic window'));
    await expect(gone).rejects.toThrow('(not a ShapeLogic window)');
    // no backups kept at all (none asked for): no cleanup save either
    store.backups = null;
    await expect(store.save(undefined, why)).rejects.toThrow(
      'Not saved: no backup of the file could be kept first',
    );
    expect(f.calls.map((c) => c.method)).toEqual([]);
    expect(b.calls.map((c) => c.kind)).toEqual(['before', 'before']);
  });

  it('make no first save over a BurrTools or newer file without its original kept, unless Save Anyway was answered', async () => {
    const f = new FakeEngine();
    const b = new FakeBackups();
    const store = new Store(f.link);
    store.backups = b;
    await running(f);
    const opened = store.openPath('/p/burr.xmpuzzle');
    f.answer('document.open', {
      ...snapshot(5, ['s1']),
      path: '/p/burr.xmpuzzle',
      dirty: true,
      firstSave: 'burrTools',
    });
    await opened;
    const changes = {
      revision: 5,
      dirty: true,
      sameAsSaved: false,
      origin: 'opened',
      entries: [],
      more: 0,
      moreLost: 0,
    } as const;
    // Save, and Save As onto the file itself: refused, nothing written
    for (const path of [undefined, '/p/burr.xmpuzzle']) {
      const refused = store.save(path);
      await tick();
      f.answer('document.changes', changes);
      b.calls.at(-1)?.answer({ ok: false, error: 'ENOTDIR: not a directory.' });
      await expect(refused).rejects.toThrow(
        'Not saved: no backup of the file could be kept first (ENOTDIR: not a directory)',
      );
    }
    expect(f.calls.map((c) => c.method)).toEqual([]);
    // Save As to another file writes over no original of this one
    const elsewhere = store.save('/q/copy.xmpuzzle');
    await tick();
    f.answer('document.changes', changes);
    b.calls.at(-1)?.answer({ ok: false, error: 'ENOTDIR: not a directory.' });
    await tick();
    expect(f.calls.map((c) => c.method)).toEqual(['document.save']);
    f.fail('document.save', new EngineError(0, 'io_error', 'read-only', 'document.save'));
    await expect(elsewhere).rejects.toThrow('read-only');
    // Save Anyway: written, the backups not kept said
    const anyway = store.save(undefined, { reason: 'save', withoutBackup: true });
    await tick();
    f.answer('document.changes', changes);
    b.calls.at(-1)?.answer({ ok: false, error: 'ENOTDIR: not a directory.' });
    await tick();
    f.answer('document.save', { revision: 6, path: '/p/burr.xmpuzzle', solving: [] });
    await tick();
    b.calls.at(-1)?.answer({ ok: false, error: 'ENOTDIR: not a directory.' });
    f.answer('document.get', { ...snapshot(6, ['s1']), path: '/p/burr.xmpuzzle', firstSave: null });
    expect((await anyway).backup).toBe(
      'No backup was kept of this save: ENOTDIR: not a directory. No backup was kept of the file as it was before: ENOTDIR: not a directory.',
    );
    // the original kept: written without a word
    const opened2 = store.openPath('/p/new.xmpuzzle');
    f.answer('document.open', {
      ...snapshot(7, ['s1']),
      path: '/p/new.xmpuzzle',
      firstSave: 'newer',
    });
    await opened2;
    const kept = store.save();
    await tick();
    f.answer('document.changes', { ...changes, revision: 7 });
    b.calls.at(-1)?.answer({ ok: true, kept: 'abc/1' });
    await tick();
    f.answer('document.save', { revision: 8, path: '/p/new.xmpuzzle', solving: [] });
    await tick();
    b.calls.at(-1)?.answer({ ok: true, kept: 'abc/2' });
    f.answer('document.get', { ...snapshot(8, ['s1']), path: '/p/new.xmpuzzle', firstSave: null });
    expect((await kept).backup).toBeNull();
  });

  it('keep the repairs of a failed cleanup save on open unsaved until a save writes them, its backup recording them', async () => {
    const f = new FakeEngine();
    const b = new FakeBackups();
    const store = await storeWithFile(f, b, '/p/old.xmpuzzle');
    const kinds: string[] = [];
    store.subscribe((c) => kinds.push(c.kind));
    const repairs = [
      { kind: 'shapeUids', cls: 'cleanup', count: 2, text: '2 shapes given a uid' },
    ] as const;
    // another document's: nothing
    store.keepRepairsUnsaved(store.generation - 1, [...repairs]);
    expect(store.unsaved).toBe(false);
    // the engine's `dirty` is false for cleanups alone: the store's own say it is unsaved
    store.keepRepairsUnsaved(store.generation, [...repairs]);
    expect(store.snapshot?.dirty).toBe(false);
    expect(store.unsaved).toBe(true);
    expect(store.unsavedRepairs).toEqual(repairs);
    expect(kinds).toEqual(['unsaved']);
    // a save that fails keeps them
    const failing = store.save();
    await tick();
    f.answer('document.changes', {
      revision: 5,
      dirty: false,
      sameAsSaved: false,
      origin: 'opened',
      entries: [],
      more: 0,
      moreLost: 0,
    });
    b.calls[0]?.answer({ ok: true, kept: 'abc/1' });
    await tick();
    f.fail('document.save', new EngineError(0, 'io_error', 'read-only', 'document.save'));
    await expect(failing).rejects.toThrow('read-only');
    expect(store.unsaved).toBe(true);
    // Save writes them: its backup records them, and they are gone
    const saving = store.save();
    await tick();
    f.answer('document.changes', {
      revision: 5,
      dirty: false,
      sameAsSaved: false,
      origin: 'opened',
      entries: [],
      more: 0,
      moreLost: 0,
    });
    b.calls[1]?.answer({ ok: true, kept: null });
    await tick();
    f.answer('document.save', { revision: 6, path: '/p/old.xmpuzzle', solving: [] });
    await tick();
    expect(store.unsaved).toBe(false);
    expect(store.unsavedRepairs).toEqual([]);
    expect(kinds).toEqual(['unsaved', 'unsaved']);
    expect(b.calls[2]).toMatchObject({ kind: 'keep', reason: 'save', changes: { repairs } });
    b.calls[2]?.answer({ ok: true, kept: 'abc/2' });
    f.answer('document.get', { ...snapshot(6, ['s1']), path: '/p/old.xmpuzzle' });
    await saving;
    // and the next save records none
    const again = store.save();
    await tick();
    f.answer('document.changes', {
      revision: 6,
      dirty: false,
      sameAsSaved: false,
      origin: 'opened',
      entries: [],
      more: 0,
      moreLost: 0,
    });
    b.calls[3]?.answer({ ok: true, kept: null });
    await tick();
    f.answer('document.save', { revision: 7, path: '/p/old.xmpuzzle', solving: [] });
    await tick();
    expect(b.calls[4]).toMatchObject({ kind: 'keep', changes: { repairs: [] } });
    b.calls[4]?.answer({ ok: true, kept: null });
    f.answer('document.get', { ...snapshot(7, ['s1']), path: '/p/old.xmpuzzle' });
    await again;

    // another document, or the engine started again, has none
    store.keepRepairsUnsaved(store.generation, [...repairs]);
    const other = store.openPath('/p/other.xmpuzzle');
    f.answer('document.open', { ...snapshot(8, ['s1']), path: '/p/other.xmpuzzle' });
    await other;
    expect(store.unsaved).toBe(false);
    store.keepRepairsUnsaved(store.generation, [...repairs]);
    f.setStatus({ state: 'exited', code: null, signal: 'SIGKILL', stderr: '' });
    await running(f, 1, ['s1']);
    expect(store.unsavedRepairs).toEqual([]);
  });

  it('write nothing when another document took the place of the one saved before the write', async () => {
    const f = new FakeEngine();
    const b = new FakeBackups();
    const store = await storeWithFile(f, b, '/p/old.xmpuzzle');
    const saving = store.save(undefined, { reason: 'fixOnOpen', repairs: [] });
    await tick();
    // another file opened while the backups are made (sent before document.save would be)
    const other = store.openPath('/p/burr.xmpuzzle');
    f.answer('document.open', { ...snapshot(9, ['s1']), path: '/p/burr.xmpuzzle', dirty: true });
    await other;
    f.answer('document.changes', {
      revision: 9,
      dirty: true,
      sameAsSaved: false,
      origin: 'opened',
      entries: [],
      more: 0,
      moreLost: 0,
    });
    b.calls[0]?.answer({ ok: true, kept: 'abc/1' });
    await expect(saving).rejects.toMatchObject({ errc: 'superseded' });
    // document.save would have written the new document over its own file
    expect(f.calls.map((c) => c.method)).toEqual([]);
    expect(b.calls.map((c) => c.kind)).toEqual(['before']);
  });

  it('write nothing when the engine took an open before the save (its answer not had yet)', async () => {
    // the audit's finding 3: an open sent while the backups were made, its
    // answer still to come when document.save is sent behind it
    const f = new FakeEngine();
    const b = new FakeBackups();
    const store = await storeWithFile(f, b, '/p/old.xmpuzzle');
    const generation = store.generation;
    const saving = store.save();
    await tick();
    const other = store.openPath('/p/burr.xmpuzzle');
    f.answer('document.changes', {
      revision: 5,
      dirty: false,
      sameAsSaved: true,
      origin: 'opened',
      entries: [],
      more: 0,
      moreLost: 0,
    });
    b.calls[0]?.answer({ ok: true, kept: 'abc/1' });
    await tick();
    // the store still shows the old document: the save goes, naming its revision
    expect(store.generation).toBe(generation);
    expect(f.calls.map((c) => [c.method, c.params])).toEqual([
      ['document.open', { path: '/p/burr.xmpuzzle' }],
      ['document.save', { revision: 5 }],
    ]);
    // the engine opened the other file first, so refuses the save of the old one
    f.answer('document.open', { ...snapshot(9, ['s1']), path: '/p/burr.xmpuzzle', dirty: true });
    await other;
    f.fail(
      'document.save',
      new EngineError(
        -32002,
        'not_found',
        'the document is not the one of that revision',
        'document.save',
      ),
    );
    await expect(saving).rejects.toMatchObject({ errc: 'superseded' });
    // nothing written: no backup of a file written
    expect(b.calls.map((c) => c.kind)).toEqual(['before']);
  });

  it('word what was not kept', () => {
    expect(backupFailureText(null, null)).toBeNull();
    expect(backupFailureText(null, 'gone.')).toBe('No backup was kept of this save: gone.');
    expect(backupFailureText('locked', null)).toBe(
      'No backup was kept of the file as it was before: locked.',
    );
  });
});
