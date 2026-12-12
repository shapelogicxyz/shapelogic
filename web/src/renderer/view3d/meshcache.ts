// SPDX-License-Identifier: GPL-3.0-or-later
//
// Meshes from the engine, cached by shape, style and transformation, with
// the document revision they were asked at (decision 0013, "State").
// Requests are coalesced by the key mesh:<shape>:<style>:<transformation>,
// so a burst of edits never queues more than two meshes of a shape at the
// engine (client.ts). `document.changed` drops what it names (no ids: all).
// Bounded by the frames' bytes, least recently used out first.

import type { MeshStyle } from '../../engine/api.generated.ts';
import type { EngineApi, Reply } from '../../engine/client-types.ts';

/** A shape.mesh reply: the frame with its typed-array views. */
export type MeshReply = Reply<'shape.mesh'>;

interface Entry {
  revision: number;
  promise: Promise<MeshReply>;
  /** The reply once it came (null: asked, not come yet). */
  reply: MeshReply | null;
  /** Its frame's bytes once it came (0 until then). */
  bytes: number;
}

/**
 * The most bytes of frames kept: 64 MiB. A choice of the plates fixture
 * (tests/data/puzzles/perf/square-dissection-plates.xmpuzzle) is 12.5 MB
 * of drawing meshes, all 11 of its solutions 15 meshes and 21.8 MB, and
 * every one of its shapes in the three styles a view draws (drawing,
 * flat, wire frame) 39 MB, its 65 x 65 tray 12.6 MB of that (SOLUTION-
 * SELECT-SPEED-PLAN.md, stages 1 and 4). So going back to an earlier
 * assembly finds its meshes, where the old bound of 48 meshes (99 keys
 * for that puzzle's choices) missed; and it is half the engine's own
 * cache (engine/mesh_cache.h), whose meshes these are copies of.
 */
export const MESH_CACHE_BYTES = 64 * 1024 * 1024;

export class MeshCache {
  private readonly engine: EngineApi;
  private readonly maxBytes: number;
  /** In the order last used, the most recent last. */
  private readonly entries = new Map<string, Entry>();
  /** The bytes of the replies kept. */
  private bytes = 0;

  /** `maxBytes`: the bound (tests make it small). */
  constructor(engine: EngineApi, maxBytes = MESH_CACHE_BYTES) {
    this.engine = engine;
    this.maxBytes = maxBytes;
    engine.on('document.changed', (p) => {
      if (p.what.includes('shapes') || p.what.includes('colors')) {
        this.drop(p.shapes.length === 0 || p.what.includes('colors') ? null : p.shapes);
      }
    });
  }

  /** The coalescing key of a mesh request. */
  static key(shape: string, style: MeshStyle, transformation = 0): string {
    return `mesh:${shape}:${style}:${transformation}`;
  }

  /**
   * The mesh of a shape; `revision` is the document's now (a cached mesh
   * asked at an older one is asked again). Fails as `superseded` when a
   * newer request of the same key took its place before it was sent.
   */
  get(shape: string, style: MeshStyle, revision: number, transformation = 0): Promise<MeshReply> {
    const key = MeshCache.key(shape, style, transformation);
    const hit = this.entries.get(key);
    if (hit !== undefined && hit.revision >= revision) {
      // most recently used last
      this.entries.delete(key);
      this.entries.set(key, hit);
      return hit.promise;
    }
    const promise = this.engine.call(
      'shape.mesh',
      { shape, style, ...(transformation === 0 ? {} : { transformation }) },
      { coalesce: key },
    );
    const entry: Entry = { revision, promise, reply: null, bytes: 0 };
    this.remove(key);
    this.entries.set(key, entry);
    promise.then(
      (reply) => {
        if (this.entries.get(key) !== entry) {
          return;
        }
        entry.reply = reply;
        entry.bytes = reply.frame.bytes;
        this.bytes += entry.bytes;
        if (entry.bytes > this.maxBytes) {
          // bigger than the bound: handed out, not kept
          this.remove(key);
        }
        this.trim();
      },
      () => {
        // a failed request is not kept
        if (this.entries.get(key) === entry) {
          this.remove(key);
        }
      },
    );
    return promise;
  }

  /**
   * The reply kept now for a mesh, if it came (null: none, or not yet);
   * it is not counted as a use. The Solver's player reuses a mesh it drew
   * only while this is still the reply it was drawn from (no edit dropped
   * it since, and the bound did not).
   */
  kept(shape: string, style: MeshStyle, transformation = 0): MeshReply | null {
    return this.entries.get(MeshCache.key(shape, style, transformation))?.reply ?? null;
  }

  /** The bytes of the frames kept (the tests read it). */
  get keptBytes(): number {
    return this.bytes;
  }

  /** Forgets the meshes of these shapes (null: of every shape). */
  drop(shapes: readonly string[] | null): void {
    if (shapes === null) {
      this.entries.clear();
      this.bytes = 0;
      return;
    }
    for (const key of [...this.entries.keys()]) {
      if (shapes.some((s) => key.startsWith(`mesh:${s}:`))) {
        this.remove(key);
      }
    }
  }

  private remove(key: string): void {
    const e = this.entries.get(key);
    if (e !== undefined) {
      this.bytes -= e.bytes;
      this.entries.delete(key);
    }
  }

  // the least recently used out until the bytes fit (a request not come yet weighs nothing)
  private trim(): void {
    for (const [key, e] of this.entries) {
      if (this.bytes <= this.maxBytes) {
        return;
      }
      if (e.reply !== null) {
        this.remove(key);
      }
    }
  }
}
