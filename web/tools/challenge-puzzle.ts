// SPDX-License-Identifier: GPL-3.0-or-later
//
// A challenge's puzzle file (docs/PLAN_FINISHED/CHALLENGE-PLAN.md, stage 1): a copy of a
// puzzle with everything a solve saved in it thrown away, through the
// release engine, so the bytes are the engine's own save. Each problem's
// solve goes (solve.abort for one a file left paused, solve.reset for one
// with results: the state, counts, times, the levels' times, the
// assembler's position, the pending work, the solutions), the document is
// saved and opened again, so a problem without a uid gets the one the
// engine gives it (decision 0044), and is saved with document.save
// (gzip, as the app saves). With --nested-slides, every problem's stored
// rules turn nested slides on (for a fixture saved without them). With
// --drop <uid> (as often as needed), that problem is left out of the copy
// (problem.delete), e.g. the user's problems that only hold a solution of
// another. With --jpeg, before the engine opens the source, every PNG
// picture is written again as a JPEG of quality 90 (as the app's image
// dialog encodes one), its type changed to image/jpeg (jpegPictures): a
// transparent pixel is flattened onto the picture's own background color
// (an opaque corner pixel's), since the board never draws a piece's
// picture outside its cells (Puzzle-ABC's two L pieces leave a
// transparent corner there). The result is checked before it is
// written, and an existing file is never replaced: a shipped puzzle
// version is never edited.
//
//   node tools/challenge-puzzle.ts <source> <out> [--nested-slides] [--jpeg] [--drop <uid>]...
//
// Run once for heart8-v1 (from the user's tmp/Abe.1 to 8 Heart.xmpuzzle of
// 2026-12-01) and for the test challenge (slide_relaxed_heart.xmpuzzle with
// --nested-slides), then for kuroko-dairu-v1 (the user's
// tmp/Abe-KurokoDairu.xmpuzzle of 2026-11-24), runaway-v1 and climb-pro-v1
// (tmp/Abe-Runaway.xmpuzzle and "tmp/Abe-ClimbPro Series.xmpuzzle" of
// 2026-12-06, with the user's pictures; Climb Pro with its four solution
// problems of Climb Pro 24 dropped) and puzzle-abc-v1 ("tmp/Abe-ABC
// Puzzle.xmpuzzle" of 2026-12-06), these three with --jpeg, and heart8-v2
// ("tmp/Abe.1 to 8 Heart Finished.xmpuzzle" of 2026-12-07, Boards 2 and 3
// corrected, its pictures already JPEG) with --jpeg. The engine runs with search
// folders of the run's own (withEngine): aborting a paused problem may
// delete its saved search, and must never reach the user's.

import { existsSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { createRequire } from 'node:module';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { gunzipSync, gzipSync } from 'node:zlib';

import { fromBase64, toBase64 } from '../src/engine/base64.ts';
import type { EngineClient } from '../src/engine/client.ts';
import { problemUids, ROOT, SnapshotError, withEngine } from './challenge-snapshot.ts';

/** What a cleaned file must not hold any more: a solve's traces. */
const TRACES = [
  /<problem(?=[\s>/])[^>]*\s(?:assemblies|solutions|time|timeMs|searched|searchDepth|triedApart|slideGrid|slideLevelMs)="/,
  /<problem(?=[\s>/])[^>]*\sstate="[^0]/,
  /<assembler[\s>]/,
  /<pending[\s>]/,
  /<solutions(?:WithRotations)?[\s>]/,
];

/** Why a cleaned file's XML is not clean, or null. */
export function notClean(xml: string): string | null {
  for (const t of TRACES) {
    const m = t.exec(xml);
    if (m !== null) {
      return `it still holds ${m[0].slice(0, 60)}`;
    }
  }
  return null;
}

/** The JPEG quality of --jpeg: the app's image dialog's (0.9). */
export const JPEG_QUALITY = 90;

/** What jpegPictures uses of sharp (the site's package, as challenge-look.ts loads it). */
export type JpegSharp = (input: Buffer) => {
  ensureAlpha(): {
    raw(): {
      toBuffer(o: {
        resolveWithObject: true;
      }): Promise<{ data: Buffer; info: { width: number; height: number } }>;
    };
  };
  flatten(o: { background: { r: number; g: number; b: number } }): {
    jpeg(o: { quality: number; mozjpeg: boolean }): { toBuffer(): Promise<Buffer> };
  };
};

/** sharp, from the site's packages. */
export function loadSharp(): JpegSharp {
  return createRequire(resolve(ROOT, 'site/package.json'))('sharp') as JpegSharp;
}

/** One picture jpegPictures wrote again: its id, its bytes before and after, and whether it had transparent pixels. */
export interface Recoded {
  id: string;
  from: number;
  to: number;
  transparent: boolean;
}

/**
 * A picture's background color: its first opaque corner pixel's (top left,
 * top right, bottom left, bottom right), else its first opaque pixel's,
 * else white; and whether any pixel is not opaque.
 */
async function background(
  sharp: JpegSharp,
  png: Buffer,
): Promise<{ color: { r: number; g: number; b: number }; transparent: boolean }> {
  const { data, info } = await sharp(png).ensureAlpha().raw().toBuffer({ resolveWithObject: true });
  const at = (x: number, y: number): number => 4 * (y * info.width + x);
  const w = info.width - 1;
  const h = info.height - 1;
  const opaque = (i: number): boolean => data[i + 3] === 255;
  const corners = [at(0, 0), at(w, 0), at(0, h), at(w, h)];
  let transparent = false;
  for (let i = 0; i < data.length; i += 4) {
    if (!opaque(i)) {
      transparent = true;
      break;
    }
  }
  let i = corners.find(opaque);
  for (let k = 0; i === undefined && k < data.length; k += 4) {
    i = opaque(k) ? k : undefined;
  }
  const color =
    i === undefined
      ? { r: 255, g: 255, b: 255 }
      : { r: data[i] ?? 255, g: data[i + 1] ?? 255, b: data[i + 2] ?? 255 };
  return { color, transparent };
}

/**
 * A puzzle's XML with every PNG picture written again as a JPEG of
 * JPEG_QUALITY, its type image/jpeg (the engine reads a picture whose type
 * is its bytes' own), a transparent pixel flattened onto the picture's
 * background color; its width and height stay, as the pixels do. Other
 * pictures stay as they were.
 */
export async function jpegPictures(
  xml: string,
  sharp: JpegSharp,
): Promise<{ xml: string; recoded: Recoded[] }> {
  const recoded: Recoded[] = [];
  const parts: string[] = [];
  let last = 0;
  for (const m of xml.matchAll(/<image(\s[^>]*)>([^<]*)<\/image>/g)) {
    const attrs = m[1] ?? '';
    if (!/\stype="image\/png"/.test(attrs)) {
      continue;
    }
    const png = Buffer.from((m[2] ?? '').replace(/\s+/g, ''), 'base64');
    const { color, transparent } = await background(sharp, png);
    const jpeg = await sharp(png)
      .flatten({ background: color })
      .jpeg({ quality: JPEG_QUALITY, mozjpeg: true })
      .toBuffer();
    recoded.push({
      id: /\sid="([^"]*)"/.exec(attrs)?.[1] ?? '',
      from: png.length,
      to: jpeg.length,
      transparent,
    });
    parts.push(
      xml.slice(last, m.index),
      `<image${attrs.replace(/\stype="image\/png"/, ' type="image/jpeg"')}>${jpeg.toString('base64')}</image>`,
    );
    last = m.index + m[0].length;
  }
  parts.push(xml.slice(last));
  return { xml: parts.join(''), recoded };
}

/** The open document's problems with their solves thrown away and, when asked, nested slides on. */
async function clean(client: EngineClient, nestedSlides: boolean): Promise<void> {
  for (const p of (await client.call('problem.list')).problems) {
    if (p.state === 'solving') {
      await client.call('solve.abort', { problem: p.id });
    } else if (p.state !== 'unsolved' || p.saved > 0) {
      await client.call('solve.reset', { problem: p.id });
    }
    if (nestedSlides) {
      const { solverSettings } = await client.call('problem.get', { problem: p.id });
      await client.call('problem.setSolverSettings', {
        problem: p.id,
        settings: { ...solverSettings, nestedSlides: true },
      });
    }
  }
}

/** The open document without the problems of these uids; an error for a uid it has not. */
async function drop(client: EngineClient, uids: readonly string[]): Promise<void> {
  for (const uid of uids) {
    const ids = (await client.call('problem.list')).problems.map((p) => p.id);
    const id = ids[(await problemUids(client)).indexOf(uid)];
    if (id === undefined) {
      throw new SnapshotError(`the puzzle has no problem ${uid} to drop`);
    }
    await client.call('problem.delete', { problem: id });
  }
}

/** The cleaned file's bytes (gzip, as document.save writes them), less the problems `dropped`. */
export async function cleanPuzzle(
  bytes: Uint8Array,
  nestedSlides: boolean,
  dropped: readonly string[] = [],
): Promise<Uint8Array> {
  return withEngine(async (client) => {
    await client.call('document.openBytes', { data: toBase64(bytes) });
    await drop(client, dropped);
    await clean(client, nestedSlides);
    // opened again from its own save: a problem read without a uid gets one
    const once = (await client.call('document.saveBytes')).data;
    await client.call('document.openBytes', { data: once });
    const uids = await problemUids(client);
    if (new Set(uids).size !== uids.length) {
      throw new SnapshotError('two problems have one uid');
    }
    const dir = mkdtempSync(join(tmpdir(), 'sl-challenge-puzzle-'));
    try {
      const path = join(dir, 'puzzle.xmpuzzle');
      await client.call('document.save', { path });
      const out = readFileSync(path);
      const xml = new TextDecoder().decode(gunzipSync(out));
      const why = notClean(xml);
      if (why !== null) {
        throw new SnapshotError(`the cleaned file is not clean: ${why}`);
      }
      if (
        xml !== new TextDecoder().decode(fromBase64((await client.call('document.saveBytes')).data))
      ) {
        throw new SnapshotError('the saved file is not the document');
      }
      return new Uint8Array(out);
    } finally {
      rmSync(dir, { recursive: true, force: true });
    }
  });
}

async function main(argv: readonly string[]): Promise<number> {
  const nested = argv.includes('--nested-slides');
  const dropped: string[] = [];
  const paths: string[] = [];
  for (let i = 0; i < argv.length; i++) {
    const a = argv[i] ?? '';
    if (a === '--drop') {
      dropped.push(argv[++i] ?? '');
    } else if (!a.startsWith('--')) {
      paths.push(a);
    }
  }
  const [source, out] = paths;
  if (source === undefined || out === undefined || dropped.some((u) => !/^[0-9a-f]{16}$/.test(u))) {
    console.error(
      'usage: challenge-puzzle <source> <out> [--nested-slides] [--jpeg] [--drop <uid>]...',
    );
    return 2;
  }
  if (existsSync(resolve(out))) {
    console.error(`challenge-puzzle: ${out} exists: a shipped puzzle version is never edited`);
    return 1;
  }
  let input: Uint8Array = readFileSync(resolve(source));
  if (argv.includes('--jpeg')) {
    const raw = Buffer.from(input);
    const xml = (raw[0] === 0x1f && raw[1] === 0x8b ? gunzipSync(raw) : raw).toString('utf8');
    const { xml: out, recoded } = await jpegPictures(xml, loadSharp());
    for (const r of recoded) {
      console.log(
        `  image ${r.id}: PNG ${String(r.from)} bytes, JPEG ${String(r.to)}${r.transparent ? ' (transparent pixels flattened)' : ''}`,
      );
    }
    input = gzipSync(out);
  }
  const bytes = await cleanPuzzle(input, nested, dropped);
  writeFileSync(resolve(out), bytes);
  console.log(`challenge-puzzle: wrote ${out} (${String(bytes.length)} bytes)`);
  return 0;
}

if (process.argv[1] !== undefined && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  main(process.argv.slice(2)).then(
    (code) => {
      process.exitCode = code;
    },
    (e: unknown) => {
      console.error(`challenge-puzzle: ${e instanceof Error ? e.message : String(e)}`);
      process.exitCode = 1;
    },
  );
}
