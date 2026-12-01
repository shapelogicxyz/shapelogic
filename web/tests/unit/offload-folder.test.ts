// SPDX-License-Identifier: GPL-3.0-or-later
//
// The offload folder (src/main/offload-folder.ts, decision 0050): a folder
// chosen is made and written at once and given to the engines, one inside
// the cache folder or that cannot be written is refused with nothing
// changed, turning it off or choosing another keeps the one before for the
// cache manager, and what a folder takes of its disk; in a temporary
// directory.

import { chmodSync, existsSync, mkdirSync, mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

import { afterEach, beforeEach, describe, expect, it } from 'vitest';

import { diskUse, OffloadFolderManager, offloadSlideOf } from '../../src/main/offload-folder.ts';
import type { OffloadHost } from '../../src/main/offload-folder.ts';

let dir: string;

beforeEach(() => {
  dir = mkdtempSync(join(tmpdir(), 'sl-offload-'));
});

afterEach(() => {
  rmSync(dir, { recursive: true, force: true });
});

/** A host whose store and engines are records. */
function host(): OffloadHost & {
  root: string | undefined;
  earlierOnes: string[];
  applied: string[];
} {
  const h = {
    root: undefined as string | undefined,
    earlierOnes: [] as string[],
    applied: [] as string[],
    stored: () => h.root,
    earlier: () => h.earlierOnes,
    store: (root: string | undefined, earlier: readonly string[]) => {
      h.root = root;
      h.earlierOnes = [...earlier];
    },
    cacheFolders: () => ({
      slide: join(dir, 'cache', 'sliding'),
      panex: join(dir, 'cache', 'panex'),
    }),
    apply: (slide: string) => {
      h.applied.push(slide);
      return Promise.resolve();
    },
  };
  return h;
}

describe('the offload folder', () => {
  it('is none at first, and a folder chosen is made, written and given to the engines', async () => {
    const h = host();
    const m = new OffloadFolderManager(h);
    expect(m.slide).toBe('');
    expect(m.folders).toEqual([]);
    expect(await m.info()).toEqual({ folder: null, slide: '', present: false, use: null });

    const nas = join(dir, 'nas');
    mkdirSync(nas);
    const r = await m.choose(nas);
    const slide = join(nas, 'ShapeLogic', 'sliding');
    expect(r).toMatchObject({
      status: 'done',
      info: { folder: join(nas, 'ShapeLogic'), slide, present: true },
    });
    expect(existsSync(slide)).toBe(true);
    expect(h.root).toBe(nas);
    expect(h.applied).toEqual([slide]);
    expect(m.folders).toEqual([slide]);
    expect(offloadSlideOf(nas)).toBe(slide);

    // what its searches take there
    mkdirSync(join(slide, 'slide-0123456789abcdef'));
    writeFileSync(join(slide, 'slide-0123456789abcdef', '000001.keys'), 'x'.repeat(1234));
    const info = await m.info();
    expect(info.use?.used).toBe(1234);
    expect(info.use?.free).toBeGreaterThan(0);
    expect(info.use?.size).toBeGreaterThanOrEqual(info.use?.free ?? 0);

    // turned off: the engines get none, the folder is kept as one used before
    const off = await m.choose(undefined);
    expect(off).toMatchObject({ status: 'done', info: { folder: null, slide: '' } });
    expect(h.applied).toEqual([slide, '']);
    expect(h.earlierOnes).toEqual([slide]);
    expect(m.folders).toEqual([slide]);
    expect(existsSync(join(slide, 'slide-0123456789abcdef', '000001.keys'))).toBe(true);

    // chosen again: no longer one before; another one after it is
    await m.choose(nas);
    expect(h.earlierOnes).toEqual([]);
    const other = join(dir, 'other');
    mkdirSync(other);
    await m.choose(other);
    expect(m.folders).toEqual([offloadSlideOf(other), slide]);
  });

  it('refuses a folder inside the cache folder or holding it, and one that cannot be written', async () => {
    const h = host();
    const m = new OffloadFolderManager(h);
    mkdirSync(join(dir, 'cache', 'sliding'), { recursive: true });
    const inside = await m.choose(join(dir, 'cache', 'sliding'));
    expect(inside).toMatchObject({ status: 'invalid' });
    expect(inside.status === 'invalid' && inside.error).toContain('inside the cache folder');
    expect(h.applied).toEqual([]);
    if (process.platform !== 'win32' && process.getuid?.() !== 0) {
      const locked = join(dir, 'locked');
      mkdirSync(locked);
      chmodSync(locked, 0o500);
      const r = await m.choose(locked);
      chmodSync(locked, 0o700);
      expect(r).toMatchObject({ status: 'invalid' });
      expect(r.status === 'invalid' && r.error).toContain('permission');
      expect(existsSync(join(locked, 'ShapeLogic'))).toBe(false);
    }
    expect(m.slide).toBe('');
  });

  it('tells a folder that is not there (a share not connected) as not present', async () => {
    const h = host();
    h.root = join(dir, 'unplugged');
    const m = new OffloadFolderManager(h);
    expect(await m.info()).toMatchObject({
      present: false,
      use: null,
      slide: offloadSlideOf(h.root),
    });
    expect(await diskUse(join(dir, 'unplugged'))).toBeNull();
    expect(await diskUse('')).toBeNull();
  });
});
