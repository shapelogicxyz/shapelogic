// SPDX-License-Identifier: GPL-3.0-or-later
//
// The renderer's store and mesh cache over a stand-in for the engine proxy:
// no call before the engine runs; everything loaded when it runs and again
// when it was restarted (a new document, ids not taken for the old ones);
// document.changed reloads the snapshot, and only the newest load counts;
// meshes coalesced by their key and dropped by what document.changed names;
// the rescue copy's bytes asked for gzip-compressed; the Play tab's games
// unsaved by the newest of the snapshot and a sent game's answer, and sent
// before a save.

import { describe, expect, it } from 'vitest';

import type { EngineStatus } from '../../../src/engine/client-types.ts';
import { EngineError } from '../../../src/engine/errors.ts';
import { MeshCache } from '../../../src/renderer/view3d/meshcache.ts';
import { toBase64 } from '../../../src/engine/base64.ts';
import { isMergeStep, Store } from '../../../src/renderer/state/store.ts';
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
    expect(f.calls.map((c) => [c.method, c.params])).toEqual([
      ['document.save', { path: '/p/x.xmpuzzle' }],
    ]);
    f.answer('document.save', { revision: 2, path: '/p/x.xmpuzzle', solving: [] });
    await tick();
    f.answer('document.get', snapshot(2, ['s1', 's2']));
    // the file, and how each running problem was written (none ran)
    expect(await saving).toEqual({ path: '/p/x.xmpuzzle', solving: [] });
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

  it('forgets a failed request', async () => {
    const f = new FakeEngine();
    const cache = new MeshCache(f.link);
    const p = cache.get('s1', 'drawing', 1);
    f.calls[0]?.reject(new EngineError(0, 'superseded', 'newer', 'shape.mesh'));
    await expect(p).rejects.toThrow();
    expect(cache.get('s1', 'drawing', 1)).not.toBe(p);
  });
});
