// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Solver's player over the scripted transport (solver/player.ts,
// SOLUTION-SELECT-SPEED-PLAN.md stage 5): a choice's playback draws the
// assembled view's meshes, so it asks no playback.mesh while the mesh cache
// holds what they were built from; it asks one for a style the assembled
// view did not draw (a chip's wire frame) and for a mesh an edit dropped; a
// single choice is asked for at once, and of a run of choices made while
// one is at the engine only the last is asked for; going back to a choice
// asks no mesh again; a mesh the view draws is disposed only once nothing
// draws it. The engine is played by hand: it answers in order and holds a
// method when told. (In tests/unit/dom: it imports renderer code that
// names the DOM's types.)

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';

import type { MeshStyle, SolutionRow } from '../../../src/engine/api.generated.ts';
import { EngineClient } from '../../../src/engine/client.ts';
import { Player } from '../../../src/renderer/solver/player.ts';
import type { PlayerHost } from '../../../src/renderer/solver/player.ts';
import type { Store } from '../../../src/renderer/state/store.ts';
import type { BuiltMesh } from '../../../src/renderer/view3d/mesh.ts';
import { MeshCache } from '../../../src/renderer/view3d/meshcache.ts';
import type { SolutionModel } from '../../../src/renderer/view3d/solution.ts';
import type { View3D } from '../../../src/renderer/view3d/view.ts';
import { settle, ScriptedTransport } from '../../helpers/scripted-transport.ts';

const errors: unknown[] = [];
vi.mock('../../../src/renderer/shell/status.ts', () => ({
  flash: () => undefined,
  reportError: (e: unknown) => errors.push(e),
}));

/** A frame's arrays laid out at multiples of four, and its description. */
function frameOf(arrays: Record<string, Float32Array | Uint32Array | Int32Array | Uint8Array>): {
  bytes: Uint8Array;
  desc: (n: number) => Record<string, unknown>;
} {
  const kinds = new Map<unknown, string>([
    [Float32Array, 'f32'],
    [Uint32Array, 'u32'],
    [Int32Array, 'i32'],
    [Uint8Array, 'u8'],
  ]);
  const layout: Record<string, unknown> = {};
  let at = 0;
  for (const [name, a] of Object.entries(arrays)) {
    layout[name] = { type: kinds.get(a.constructor), offset: at, length: a.length };
    at += (a.byteLength + 3) & ~3;
  }
  const bytes = new Uint8Array(at);
  for (const [name, a] of Object.entries(arrays)) {
    const offset = (layout[name] as { offset: number }).offset;
    bytes.set(new Uint8Array(a.buffer, a.byteOffset, a.byteLength), offset);
  }
  return { bytes, desc: (n) => ({ frame: n, bytes: at, arrays: layout }) };
}

/** One triangle: what any mesh of these tests looks like. */
function meshFrame(): ReturnType<typeof frameOf> {
  return frameOf({
    positions: new Float32Array([0, 0, 0, 1, 0, 0, 0, 1, 0]),
    normals: new Float32Array([0, 0, 1, 0, 0, 1, 0, 0, 1]),
    indices: new Uint32Array([0, 1, 2]),
    voxel: new Uint32Array([0]),
    voxelFace: new Int32Array([0]),
    flags: new Uint32Array([8]),
    color: new Uint8Array([0]),
    polygon: new Uint32Array([0]),
    edgeLines: new Float32Array(0),
  });
}

interface Sent {
  id: number;
  method: string;
  params: Record<string, unknown>;
}

/** The engine side: answers the requests in order, but none from a held method on. */
class Engine {
  readonly t = new ScriptedTransport();
  readonly client = new EngineClient(this.t);
  readonly hold = new Set<string>();
  /** The placements of each solution: [shape's piece, transformation] per piece. */
  readonly solutions = new Map<string, number[]>();
  private next = 1;
  private frames = 0;

  get sent(): Sent[] {
    return this.t.sent.slice(1).map((m) => ({
      id: m.id as number,
      method: m.method as string,
      params: (m.params ?? {}) as Record<string, unknown>,
    }));
  }

  /** The methods asked for, in order. */
  asked(method?: string): Sent[] {
    return this.sent.filter((s) => method === undefined || s.method === method);
  }

  async start(): Promise<void> {
    const hello = this.client.hello();
    this.t.greet();
    await hello;
  }

  /** Answers what came, until a held method; settles between. */
  async run(rounds = 8): Promise<void> {
    for (let i = 0; i < rounds; i++) {
      await settle();
      while (this.next < this.t.sent.length) {
        const m = this.t.sent[this.next];
        const method = m?.method as string;
        if (m === undefined || this.hold.has(method)) {
          break;
        }
        this.next++;
        this.answer(m.id as number, method, (m.params ?? {}) as Record<string, unknown>);
      }
    }
    await settle();
  }

  private answer(id: number, method: string, params: Record<string, unknown>): void {
    if (method === 'solution.get') {
      const sol = String(params.solution);
      const turns = this.solutions.get(sol) ?? [];
      this.t.reply(id, {
        row: row(sol),
        placements: turns.map((transformation, piece) => ({
          piece,
          placed: true,
          transformation,
          at: [piece, 0, 0],
        })),
      });
    } else if (method === 'shape.mesh' || method === 'playback.mesh') {
      const f = meshFrame();
      const n = ++this.frames;
      this.t.frame(n, f.bytes);
      this.t.reply(id, {
        frame: f.desc(n),
        triangles: 1,
        vertices: 3,
        lo: [0, 0, 0],
        hi: [1, 1, 0],
        hotspot: [0, 0, 0],
      });
    } else if (method === 'playback.open') {
      const turns = this.solutions.get(String(params.solution)) ?? [];
      this.t.reply(id, {
        handle: `pb${String(id)}`,
        steps: 0,
        movesText: null,
        pieces: turns.map((orientation, piece) => ({
          piece,
          part: piece,
          shape: SHAPES[piece] ?? '',
          name: SHAPES[piece] ?? '',
          orientation,
        })),
      });
    } else if (method === 'playback.poses') {
      const pieces = PIECES;
      const samples = 1;
      const f = frameOf({
        step: new Float32Array(samples),
        translation: new Float32Array(3 * pieces),
        rotation: new Float32Array(4 * pieces).map((_, i) => (i % 4 === 3 ? 1 : 0)),
        visible: new Uint8Array(pieces).fill(1),
      });
      const n = ++this.frames;
      this.t.frame(n, f.bytes);
      this.t.reply(id, { samples, pieces, frame: f.desc(n) });
    } else {
      this.t.reply(id, {});
    }
  }
}

const PIECES = 2;
const SHAPES = ['s1', 's2'];

function row(id: string): SolutionRow {
  return {
    id,
    index: 0,
    assembly: 0,
    solution: 0,
    pieces: PIECES,
    disassembly: 'none',
    moves: null,
  } as SolutionRow;
}

/** The player over a stand-in store and view; the view keeps the models it was given. */
function playerOf(engine: Engine): {
  player: Player;
  models: (SolutionModel | null)[];
  cache: MeshCache;
} {
  const models: (SolutionModel | null)[] = [];
  const cache = new MeshCache(engine.client);
  const store = {
    engine: engine.client,
    generation: 1,
    snapshot: {
      grid: 'bricks',
      revision: 1,
      colors: [],
      shapes: SHAPES.map((id) => ({ id, label: id.toUpperCase(), name: '', size: [1, 1, 1] })),
    },
    indexOf: (id: string) => SHAPES.indexOf(id),
  } as unknown as Store;
  const view = {
    display: { style: 'drawing' as MeshStyle },
    meshCache: cache,
    setTiltBoard: () => undefined,
    setSolution: (m: SolutionModel | null) => models.push(m),
    poseSolution: () => undefined,
  } as unknown as View3D;
  const host: PlayerHost = {
    store,
    view,
    detail: () =>
      ({
        result: null,
        parts: SHAPES.map((shape) => ({ shape, min: 1, max: 1 })),
      }) as unknown as ReturnType<PlayerHost['detail']>,
    changed: () => undefined,
    inseparable: () => false,
    current: () => true,
    board: () => null,
  };
  return { player: new Player(host), models, cache };
}

/** The built meshes of a model, by piece. */
function meshes(m: SolutionModel | null | undefined): (BuiltMesh | null)[] {
  return (m?.pieces ?? []).map((p) => p.built);
}

function lastOf(models: (SolutionModel | null)[], kind: 'assembled' | 'playback'): SolutionModel {
  const m = models.filter((x) => x?.key.includes(`:${kind}:`) === true).at(-1);
  if (m == null) {
    throw new Error(`no ${kind} model`);
  }
  return m;
}

/** Counts the disposals of the meshes built from here on. */
function disposals(m: BuiltMesh | null | undefined): () => number {
  if (m == null) {
    throw new Error('no mesh');
  }
  let n = 0;
  m.faces.addEventListener('dispose', () => n++);
  return () => n;
}

beforeEach(() => {
  errors.length = 0;
  vi.useFakeTimers({ toFake: ['setTimeout', 'clearTimeout'] });
  const element = (): { dataset: Record<string, string> } => ({ dataset: {} });
  const els = new Map<string, { dataset: Record<string, string> }>();
  vi.stubGlobal('window', globalThis);
  vi.stubGlobal('document', {
    getElementById: (id: string) => {
      const e = els.get(id) ?? element();
      els.set(id, e);
      return e;
    },
    querySelector: () => null,
  });
  vi.stubGlobal('requestAnimationFrame', () => 0);
  vi.stubGlobal('cancelAnimationFrame', () => undefined);
});

afterEach(() => {
  vi.useRealTimers();
  vi.unstubAllGlobals();
});

/** The engine started, with solutions A to E: each piece's transformation. */
async function started(): Promise<Engine> {
  const e = new Engine();
  e.solutions.set('A', [0, 3]);
  e.solutions.set('B', [1, 3]);
  e.solutions.set('C', [2, 3]);
  e.solutions.set('D', [4, 5]);
  e.solutions.set('E', [0, 6]);
  await e.start();
  return e;
}

/** Shows a solution and lets its playback open (the choice rests OPEN_AFTER_MS). */
async function chooseAndRest(e: Engine, player: Player, id: string): Promise<void> {
  player.show('p1', row(id));
  await e.run();
  vi.advanceTimersByTime(200);
  await e.run();
}

describe("the Solver's player (player.ts)", () => {
  it("draws the playback with the assembled view's meshes: no playback.mesh asked", async () => {
    const e = await started();
    const { player, models } = playerOf(e);
    player.show('p1', row('A'));
    await e.run();
    expect(e.asked('shape.mesh').map((s) => s.params)).toEqual([
      { shape: 's1', style: 'drawing' },
      { shape: 's2', style: 'drawing', transformation: 3 },
    ]);
    const assembled = meshes(lastOf(models, 'assembled'));
    expect(assembled.every((b) => b !== null)).toBe(true);
    const gone = assembled.map((b) => disposals(b));
    vi.advanceTimersByTime(200);
    await e.run();
    expect(e.asked('playback.open')).toHaveLength(1);
    expect(e.asked('playback.poses')).toHaveLength(1);
    expect(e.asked('playback.mesh')).toEqual([]);
    expect(player.ready).toBe(true);
    // the same meshes, kept: the playback draws them
    expect(meshes(lastOf(models, 'playback'))).toEqual(assembled);
    expect(meshes(lastOf(models, 'playback'))[0]).toBe(assembled[0]);
    expect(gone.map((n) => n())).toEqual([0, 0]);
    expect(errors).toEqual([]);
  });

  it("asks playback.mesh for a chip's wire frame, only that piece's, and Show all draws the first again", async () => {
    const e = await started();
    const { player, models } = playerOf(e);
    await chooseAndRest(e, player, 'A');
    const solid = meshes(lastOf(models, 'playback'));
    player.cycle(1);
    await e.run();
    const handle = `pb${String(e.asked('playback.open')[0]?.id)}`;
    expect(e.asked('playback.mesh').map((s) => s.params)).toEqual([
      { handle, piece: 1, style: 'wireframe' },
    ]);
    const wire = meshes(lastOf(models, 'playback'));
    expect(wire[0]).toBe(solid[0]);
    expect(wire[1]).not.toBe(solid[1]);
    expect(wire[1]?.style).toBe('wireframe');
    expect(lastOf(models, 'playback').pieces[1]?.mode).toBe('wire');
    // hidden, then solid again: nothing more asked, the first meshes drawn
    player.cycle(1);
    await e.run();
    expect(lastOf(models, 'playback').pieces[1]?.built).toBeNull();
    player.showAll();
    await e.run();
    expect(e.asked('playback.mesh')).toHaveLength(1);
    expect(meshes(lastOf(models, 'playback'))).toEqual(solid);
    expect(errors).toEqual([]);
  });

  it('asks playback.mesh for a mesh an edit dropped from the cache', async () => {
    const e = await started();
    const { player } = playerOf(e);
    player.show('p1', row('A'));
    await e.run();
    // s2 edited: its mesh is no longer the one drawn
    e.t.event('document.changed', { revision: 2, what: ['shapes'], shapes: ['s2'], problems: [] });
    vi.advanceTimersByTime(200);
    await e.run();
    expect(e.asked('playback.mesh').map((s) => s.params.piece)).toEqual([1]);
    expect(player.ready).toBe(true);
    expect(errors).toEqual([]);
  });

  it('asks for a single choice at once', async () => {
    const e = await started();
    const { player } = playerOf(e);
    player.show('p1', row('A'));
    await settle();
    expect(e.asked().map((s) => s.method)).toEqual(['solution.get']);
  });

  it('asks only for the last of a run of choices made while one is at the engine', async () => {
    const e = await started();
    const { player, models } = playerOf(e);
    e.hold.add('solution.get');
    player.show('p1', row('A'));
    await e.run();
    player.show('p1', row('B'));
    player.show('p1', row('C'));
    player.show('p1', row('D'));
    await e.run();
    // B, C and D wait for A's answer
    expect(e.asked().map((s) => s.params.solution)).toEqual(['A']);
    e.hold.clear();
    await e.run();
    expect(e.asked('solution.get').map((s) => s.params.solution)).toEqual(['A', 'D']);
    // A, passed over, asked for no mesh; D for its two
    expect(e.asked('shape.mesh').map((s) => s.params)).toEqual([
      { shape: 's1', style: 'drawing', transformation: 4 },
      { shape: 's2', style: 'drawing', transformation: 5 },
    ]);
    expect(lastOf(models, 'assembled').key).toContain(':D:');
    // the meshes of a choice passed over while they were asked for are not drawn
    e.hold.add('shape.mesh');
    player.show('p1', row('E'));
    await e.run();
    player.show('p1', row('A'));
    e.hold.clear();
    await e.run();
    expect(e.asked('solution.get').map((s) => s.params.solution)).toEqual(['A', 'D', 'E', 'A']);
    expect(lastOf(models, 'assembled').key).toContain(':A:');
    expect(models.some((m) => m?.key.includes(':E:') === true)).toBe(false);
    expect(errors).toEqual([]);
  });

  it('asks no mesh again going back to a choice, and disposes a mesh once nothing draws it', async () => {
    const e = await started();
    const { player, models } = playerOf(e);
    await chooseAndRest(e, player, 'A');
    const a = meshes(lastOf(models, 'playback'));
    const goneA = a.map((b) => disposals(b));
    const asked = e.asked('shape.mesh').length;
    // B shares A's second piece (s2 turned 3): drawn again, not disposed
    player.show('p1', row('B'));
    await e.run();
    expect(e.asked('shape.mesh')).toHaveLength(asked + 1);
    const b = meshes(lastOf(models, 'assembled'));
    expect(b[1]).toBe(a[1]);
    const goneB = disposals(b[0]);
    expect(goneA.map((n) => n())).toEqual([1, 0]);
    // A again: its meshes from the cache, none asked
    player.show('p1', row('A'));
    await e.run();
    expect(e.asked('shape.mesh')).toHaveLength(asked + 1);
    expect(meshes(lastOf(models, 'assembled'))[1]).toBe(a[1]);
    expect(goneB()).toBe(1);
    const again = disposals(meshes(lastOf(models, 'assembled'))[0]);
    // none: every mesh disposed, each once
    player.show(null, null);
    expect(models.at(-1)).toBeNull();
    expect(goneA.map((n) => n())).toEqual([1, 1]);
    expect([goneB(), again()]).toEqual([1, 1]);
    expect(errors).toEqual([]);
  });
});
