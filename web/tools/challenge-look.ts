// SPDX-License-Identifier: GPL-3.0-or-later
//
// A challenge puzzle's look (docs/PLAN_FINISHED/CHALLENGE-PLAN.md, stage 11;
// src/challenge/look.ts has its format): from the user's puzzle file with
// its pictures, through the release engine as the app reads them (the
// snapshot's ShapeImage and TrayBorder, shape.imageData), writes the
// pictures of the pieces' shapes, the tray's floor and its border as WebP
// files sized for the web into site/public/challenge/puzzles/<name>/, and
// the look's manifest, web/src/challenge/looks/<name>.json, with the
// source's SHA-256 and each file's. The rules never read it: before
// writing, the tool builds the rules snapshot from the file (as
// challenge-snapshot.ts does, after the same cleaning as
// challenge-puzzle.ts) and refuses a file whose problems are not the
// version's games, piece for piece.
//
//   node tools/challenge-look.ts <file> <name>   (npm run challenge-look; just challenge-look)
//   node tools/challenge-look.ts --check         (every look's files against its manifest)
//
// The source is not committed (the user's file is tens of MB of PNGs): to
// make a look again, put the file in the repository's git-ignored tmp/
// and run the first form, e.g. `just challenge-look "tmp/Abe.1 to 8
// Heart.xmpuzzle" heart8-v1`. A shape's stack of pictures, or one whose
// part shown reaches past it, is drawn into one first, as the app's
// stackPicture does (shell/piece-images.ts); the files are WebP (sharp,
// from the site's packages), at most CELL_PX pixels a cell (the largest
// the page draws a cell, about 48 CSS px on a desktop, at 2x), and never
// larger than the source's own pixels.

import {
  existsSync,
  mkdirSync,
  mkdtempSync,
  readdirSync,
  readFileSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs';
import { createRequire } from 'node:module';
import { tmpdir } from 'node:os';
import { join, relative, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

import type { ShapeImage, ShapeSummary } from '../src/engine/api.generated.ts';
import type { EngineClient } from '../src/engine/client.ts';
import { fromBase64 } from '../src/engine/base64.ts';
import { lookFiles } from '../src/challenge/look.ts';
import type {
  LookBorder,
  LookPicture,
  LookShape,
  LookTray,
  PuzzleLook,
} from '../src/challenge/look.ts';
import { puzzleVersion } from '../src/challenge/snapshot.ts';
import type { ProblemSnapshot, PuzzleSnapshot } from '../src/challenge/snapshot.ts';
import { shownBorder, trayBox } from '../src/renderer/shell/tray-border.ts';
import {
  buildSnapshot,
  readSnapshot,
  problemUids,
  ROOT,
  sha256,
  SNAPSHOT_DIR,
  SnapshotError,
  withEngine,
} from './challenge-snapshot.ts';

/** Where the looks' manifests are. */
export const LOOK_DIR = resolve(ROOT, 'web/src/challenge/looks');

/** Where the site serves the puzzles' files from (a look's pictures in a folder of its name). */
export const PUZZLE_DIR = resolve(ROOT, 'site/public/challenge/puzzles');

/** The most pixels a cell of a picture gets: 48 CSS px a cell at 2x. */
export const CELL_PX = 96;

/** The floor shows only between the pieces and in the empty cell: fewer pixels do. */
export const FLOOR_CELL_PX = 40;

/** The border shows on the rim, the logo on it: 28 CSS px a cell at 2x. */
export const BORDER_CELL_PX = 56;

/** The WebP quality the pictures are written with. */
const QUALITY = 82;

/**
 * The most bytes a look's pictures may take in all: what the play page
 * loads besides its scripts (tests/unit/challenge/look.test.ts holds it).
 */
export const LOOK_BUDGET = 700_000;

/** The width and height of a WebP file, read from its header (VP8, VP8L or VP8X). */
export function webpSize(bytes: Uint8Array): [number, number] | null {
  const text = (at: number, n: number): string =>
    String.fromCharCode(...bytes.subarray(at, at + n));
  if (bytes.length < 30 || text(0, 4) !== 'RIFF' || text(8, 4) !== 'WEBP') {
    return null;
  }
  const b = (i: number): number => bytes[i] ?? 0;
  const chunk = text(12, 4);
  if (chunk === 'VP8X') {
    return [1 + (b(24) | (b(25) << 8) | (b(26) << 16)), 1 + (b(27) | (b(28) << 8) | (b(29) << 16))];
  }
  if (chunk === 'VP8L') {
    const v = b(21) | (b(22) << 8) | (b(23) << 16) | (b(24) << 24);
    return [1 + (v & 0x3fff), 1 + ((v >>> 14) & 0x3fff)];
  }
  if (chunk === 'VP8 ') {
    return [(b(26) | (b(27) << 8)) & 0x3fff, (b(28) | (b(29) << 8)) & 0x3fff];
  }
  return null;
}

/** The manifests there are, by their paths. */
export function lookFilesOnDisk(): string[] {
  return existsSync(LOOK_DIR)
    ? readdirSync(LOOK_DIR)
        .filter((f) => f.endsWith('.json'))
        .sort()
        .map((f) => join(LOOK_DIR, f))
    : [];
}

/**
 * What is wrong with a look's files against its manifest: a file missing,
 * changed (its SHA-256, size or pixels), or in its folder unnamed; empty
 * when they agree.
 */
export function lookProblems(look: PuzzleLook): string[] {
  const out: string[] = [];
  const dir = join(PUZZLE_DIR, look.name);
  if (look.base !== `/challenge/puzzles/${look.name}/`) {
    out.push(`${look.name}: its base is ${look.base}`);
  }
  const named = new Set<string>();
  for (const p of lookFiles(look)) {
    named.add(p.file);
    const path = join(dir, p.file);
    if (!existsSync(path)) {
      out.push(`${look.name}/${p.file} is missing`);
      continue;
    }
    const bytes = readFileSync(path);
    if (sha256(bytes) !== p.sha256 || bytes.length !== p.bytes) {
      out.push(`${look.name}/${p.file} is not the file its manifest names`);
    }
    const size = webpSize(bytes);
    if (size?.[0] !== p.width || size[1] !== p.height) {
      out.push(`${look.name}/${p.file} is not ${String(p.width)} x ${String(p.height)}`);
    }
  }
  if (existsSync(dir)) {
    for (const f of readdirSync(dir)) {
      if (f.endsWith('.webp') && !named.has(f)) {
        out.push(`${look.name}/${f} is named by no manifest`);
      }
    }
  }
  return out;
}

/** A file's name from a shape's name: `Heart block` as heart-block.webp. */
function fileName(name: string, taken: Set<string>): string {
  const base =
    name
      .toLowerCase()
      .replace(/[^a-z0-9]+/g, '-')
      .replace(/^-|-$/g, '') || 'shape';
  let file = `${base}.webp`;
  for (let k = 2; taken.has(file); k++) {
    file = `${base}-${String(k)}.webp`;
  }
  taken.add(file);
  return file;
}

/** What the tool uses of a sharp pipeline (the package is the site's, so its types are not web's). */
interface SharpImage {
  resize(w: number, h: number, o: { fit: 'fill'; kernel: 'lanczos3' }): SharpImage;
  extract(r: { left: number; top: number; width: number; height: number }): SharpImage;
  composite(parts: { input: Buffer; left: number; top: number }[]): SharpImage;
  png(): SharpImage;
  webp(o: { quality: number; effort: number; alphaQuality?: number }): SharpImage;
  toBuffer(): Promise<Buffer>;
}

/** sharp's entry: an image from bytes, or a blank one. */
type Sharp = (
  input:
    | Buffer
    | {
        create: {
          width: number;
          height: number;
          channels: 4;
          background: { r: number; g: number; b: number; alpha: number };
        };
      },
) => SharpImage;

/** sharp, from the site's packages (site/node_modules). */
function loadSharp(): Sharp {
  const require = createRequire(resolve(ROOT, 'site/package.json'));
  return require('sharp') as Sharp;
}

/** A picture of the puzzle, decoded once. */
interface Source {
  image: ShapeImage;
  png: Buffer;
}

/**
 * A stack of pictures (the bottom one first) drawn into one of w x h
 * pixels as the app's stackPicture draws it (shell/piece-images.ts's
 * drawStack): each picture's part shown fills the whole, transparent where
 * none reaches; then written as WebP.
 */
async function drawStack(
  sharp: Sharp,
  layers: readonly Source[],
  w: number,
  h: number,
): Promise<Buffer> {
  const parts: { input: Buffer; left: number; top: number }[] = [];
  for (const { image, png } of layers) {
    const [sx, sy, sw, sh] = image.src;
    const fx = w / sw;
    const fy = h / sh;
    // the picture at the drawing's scale, its top left corner at (-sx fx, -sy fy)
    const pw = Math.max(1, Math.round(image.width * fx));
    const ph = Math.max(1, Math.round(image.height * fy));
    const x0 = Math.round(-sx * fx);
    const y0 = Math.round(-sy * fy);
    // the part of it inside the drawing
    const left = Math.max(0, x0);
    const top = Math.max(0, y0);
    const right = Math.min(w, x0 + pw);
    const bottom = Math.min(h, y0 + ph);
    if (right <= left || bottom <= top) {
      continue;
    }
    const input = await sharp(png)
      .resize(pw, ph, { fit: 'fill', kernel: 'lanczos3' })
      .extract({ left: left - x0, top: top - y0, width: right - left, height: bottom - top })
      .png()
      .toBuffer();
    parts.push({ input, left, top });
  }
  return sharp({
    create: { width: w, height: h, channels: 4, background: { r: 0, g: 0, b: 0, alpha: 0 } },
  })
    .composite(parts)
    .webp({ quality: QUALITY, effort: 6, alphaQuality: 90 })
    .toBuffer();
}

/** Whether a picture's part shown lies inside it (picture-keep.ts's inside). */
const inside = (im: ShapeImage): boolean => {
  const [sx, sy, sw, sh] = im.src;
  return sx >= 0 && sy >= 0 && sx + sw <= im.width && sy + sh <= im.height;
};

/**
 * A shape's stack of pictures as one WebP over `cells` (the rectangle it
 * is drawn over, in cells): at most `perCell` pixels a cell, and no more
 * than its sharpest picture has. The only picture inside its bounds is cut
 * to its part shown; anything else is drawn as the app draws a stack.
 */
async function onePicture(
  sharp: Sharp,
  layers: readonly Source[],
  cells: readonly [number, number],
  perCell: number,
): Promise<{ data: Buffer; width: number; height: number }> {
  const first = layers[0];
  if (first === undefined) {
    throw new SnapshotError('a stack of no pictures');
  }
  // the source's own pixels a cell: its box is the rectangle drawn over
  const [, , bw, bh] = first.image.box;
  let own = 1;
  for (const { image } of layers) {
    own = Math.max(own, image.src[2] / bw, image.src[3] / bh);
  }
  const k = Math.min(perCell, own);
  const width = Math.max(1, Math.round(cells[0] * k));
  const height = Math.max(1, Math.round(cells[1] * k));
  if (layers.length === 1 && inside(first.image)) {
    const [sx, sy, sw, sh] = first.image.src;
    const data = await sharp(first.png)
      .extract({ left: sx, top: sy, width: sw, height: sh })
      .resize(width, height, { fit: 'fill', kernel: 'lanczos3' })
      .webp({ quality: QUALITY, effort: 6 })
      .toBuffer();
    return { data, width, height };
  }
  return { data: await drawStack(sharp, layers, width, height), width, height };
}

/** The look of `name`'s puzzle version from a file, its pictures written into `dir`. */
async function makeLook(
  client: EngineClient,
  sharp: Sharp,
  file: string,
  rules: PuzzleSnapshot,
  dir: string,
): Promise<PuzzleLook> {
  const source = relative(ROOT, file);
  const work = mkdtempSync(join(tmpdir(), 'sl-challenge-look-'));
  let snap;
  try {
    // cleaned as challenge-puzzle.ts cleans (a paused solve aborted, saved
    // solves dropped) and opened again from its own save, so every problem has
    // its uid; by path: the file is too large to go as bytes in one line
    await client.call('document.open', { path: file });
    for (const p of (await client.call('problem.list')).problems) {
      if (p.state === 'solving') {
        await client.call('solve.abort', { problem: p.id });
      } else if (p.state !== 'unsolved' || p.saved > 0) {
        await client.call('solve.reset', { problem: p.id });
      }
    }
    const clean = join(work, 'clean.xmpuzzle');
    await client.call('document.save', { path: clean });
    await client.call('document.open', { path: clean });
    await client.call('document.save', { path: clean });
    // the rules the file gives, which must be the version's, problem for problem
    const now = await buildSnapshot(client, {
      source,
      puzzle: rules.puzzle,
      bytes: readFileSync(clean),
      uids: rules.problems.map((p) => p.uid),
    });
    rules.problems.forEach((p, i) => {
      if (JSON.stringify(now.problems[i]) !== JSON.stringify(p)) {
        throw new SnapshotError(
          `${source}: problem ${p.uid} (${p.name}) is not the game of ${rules.puzzle}: a changed game is a new puzzle version, not a new look`,
        );
      }
    });
    snap = await client.call('document.open', { path: clean });
  } finally {
    rmSync(work, { recursive: true, force: true });
  }
  const shapes: readonly ShapeSummary[] = snap.shapes;
  const first: ProblemSnapshot | undefined = rules.problems[0];
  if (first === undefined) {
    throw new SnapshotError(`${rules.puzzle} has no problems`);
  }
  const problemId = (await client.call('problem.list')).problems[0]?.id ?? '';
  const start = await client.call('sliding.playStart', { problem: problemId });
  if (start.board == null) {
    throw new SnapshotError(`${source}: the first problem has no board`);
  }
  const tray = shapes.find((s) => s.id === start.board?.shape);

  const decoded = new Map<number, Buffer>();
  const sources = async (images: readonly ShapeImage[]): Promise<Source[]> => {
    const out: Source[] = [];
    for (const image of images) {
      let png = decoded.get(image.image);
      if (png === undefined) {
        png = Buffer.from(
          fromBase64((await client.call('shape.imageData', { image: image.image })).data),
        );
        decoded.set(image.image, png);
      }
      out.push({ image, png });
    }
    return out;
  };
  const taken = new Set<string>();
  const written = (
    name: string,
    first: ShapeImage,
    made: { data: Buffer; width: number; height: number },
  ): LookPicture => {
    const f = fileName(name, taken);
    writeFileSync(join(dir, f), made.data);
    return {
      file: f,
      sha256: sha256(made.data),
      bytes: made.data.length,
      width: made.width,
      height: made.height,
      fit: first.fit,
      box: [...first.box],
      turn: first.turn,
    };
  };

  // each shape a piece of the version is a copy of, by its number
  const lookShapes: LookShape[] = [];
  const numbers = [...new Set(first.pieces.map((p) => p.shape))].sort((a, b) => a - b);
  for (const n of numbers) {
    const shape = shapes[n];
    const piece = first.pieces.find((p) => p.shape === n);
    const at = start.pieces[first.pieces.findIndex((p) => p.shape === n)];
    const images = shape?.images ?? [];
    const one = images[0];
    if (shape === undefined || piece === undefined || at === undefined || one === undefined) {
      continue;
    }
    if (shape.name !== piece.name) {
      throw new SnapshotError(
        `shape ${String(n)} is ${shape.name} in the file, ${piece.name} in the rules`,
      );
    }
    const made = await onePicture(sharp, await sources(images), [one.box[2], one.box[3]], CELL_PX);
    lookShapes.push({
      shape: n,
      name: shape.name,
      origin: [at.origin[0], at.origin[1]],
      picture: written(shape.name, one, made),
    });
  }

  // a tray's floor picture over its box, and its border: its pictures as one over the tray's
  // outer rectangle as the board lays it (tray-border.ts's borderImage: the file's box was
  // the board's when they were applied); `label` names the files
  const trayPictures = async (
    trayShape: ShapeSummary | undefined,
    size: readonly number[],
    label: string,
  ): Promise<{ floor: LookPicture | null; border: LookBorder | null }> => {
    let floor: LookPicture | null = null;
    const trayImages = trayShape?.images ?? [];
    const floorFirst = trayImages[0];
    if (floorFirst !== undefined) {
      const made = await onePicture(
        sharp,
        await sources(trayImages),
        [floorFirst.box[2], floorFirst.box[3]],
        FLOOR_CELL_PX,
      );
      floor = written(`${label} floor`, floorFirst, made);
    }
    let border: LookBorder | null = null;
    const b = shownBorder(trayShape);
    if (b !== null) {
      let picture: LookPicture | null = null;
      const bFirst = b.images[0];
      if (bFirst !== undefined) {
        const rim = b.thickness > 0 ? b.thickness : 0.28;
        const outer = trayBox(size, rim);
        const made = await onePicture(
          sharp,
          await sources(b.images),
          [outer[2], outer[3]],
          BORDER_CELL_PX,
        );
        picture = written(`${label} border`, bFirst, made);
      }
      border = {
        round: b.corners === 'round',
        material: b.material,
        color: b.color,
        thickness: b.thickness,
        picture,
      };
    }
    return { floor, border };
  };
  const { floor, border } = await trayPictures(tray, start.board.size, 'tray');

  // problems in trays of their own (Climb Pro's three sizes): each tray's floor and border,
  // the first problem's tray as the look's own
  const ids = (await client.call('problem.list')).problems.map((p) => p.id);
  const uids = await problemUids(client);
  const byTray = new Map<string, { uids: string[]; size: readonly number[] }>();
  for (const p of rules.problems) {
    const id = ids[uids.indexOf(p.uid)];
    const board =
      id === undefined ? null : (await client.call('sliding.playStart', { problem: id })).board;
    if (board == null) {
      throw new SnapshotError(`${source}: problem ${p.uid} has no board`);
    }
    const t = byTray.get(board.shape) ?? { uids: [], size: board.size };
    t.uids.push(p.uid);
    byTray.set(board.shape, t);
  }
  let trays: LookTray[] | undefined;
  if (byTray.size > 1) {
    trays = [];
    for (const [shapeId, t] of byTray) {
      const own = shapes.find((s) => s.id === shapeId);
      trays.push({
        problems: t.uids,
        ...(shapeId === start.board.shape
          ? { floor, border }
          : await trayPictures(own, t.size, `tray ${t.size.slice(0, 2).join('x')}`)),
      });
    }
  }

  return {
    format: 'shapelogic-challenge-look',
    version: 1,
    puzzle: puzzleVersion(rules),
    name: rules.puzzle,
    source,
    sourceSha256: sha256(readFileSync(file)),
    base: `/challenge/puzzles/${rules.puzzle}/`,
    shapes: lookShapes,
    floor,
    border,
    ...(trays === undefined ? {} : { trays }),
  };
}

/** A look's text as the manifest holds it. */
export function lookText(look: PuzzleLook): string {
  return `${JSON.stringify(look, null, 2)}\n`;
}

async function main(argv: readonly string[]): Promise<number> {
  if (argv.includes('--check')) {
    let bad = 0;
    for (const path of lookFilesOnDisk()) {
      const look = JSON.parse(readFileSync(path, 'utf8')) as PuzzleLook;
      const problems = lookProblems(look);
      for (const p of problems) {
        console.error(`challenge-look: ${p}`);
      }
      bad += problems.length;
      if (problems.length === 0) {
        console.log(`challenge-look: ${relative(ROOT, path)} and its pictures agree`);
      }
      // the source is not committed: when it is here, say whether the look is of it
      const src = resolve(ROOT, look.source);
      if (existsSync(src) && sha256(readFileSync(src)) !== look.sourceSha256) {
        console.warn(
          `challenge-look: ${look.source} has changed since ${look.name}'s look was made from it: run just challenge-look "${look.source}" ${look.name} if its pictures changed`,
        );
      }
    }
    return bad === 0 ? 0 : 1;
  }
  const [fileArg, name] = argv;
  if (fileArg === undefined || name === undefined || fileArg.startsWith('-')) {
    console.error('usage: challenge-look <file> <name>  |  challenge-look --check');
    return 2;
  }
  // a relative path is from the repository's root (just runs this in web/)
  const file = resolve(ROOT, fileArg);
  if (relative(ROOT, file).startsWith('..') || !existsSync(file)) {
    throw new SnapshotError(`${fileArg} is no file in the repository (put it in tmp/)`);
  }
  const rulesPath = join(SNAPSHOT_DIR, `${name}.json`);
  if (!existsSync(rulesPath)) {
    throw new SnapshotError(`no rules snapshot ${relative(ROOT, rulesPath)}`);
  }
  const rules = readSnapshot(rulesPath);
  const sharp = loadSharp();
  // written into a fresh folder, which replaces the old one only when the look is whole
  const dir = join(PUZZLE_DIR, name);
  const next = `${dir}.new`;
  rmSync(next, { recursive: true, force: true });
  mkdirSync(next, { recursive: true });
  let look: PuzzleLook;
  try {
    look = await withEngine((client) => makeLook(client, sharp, file, rules, next));
  } catch (e) {
    rmSync(next, { recursive: true, force: true });
    throw e;
  }
  rmSync(dir, { recursive: true, force: true });
  renameSync(next, dir);
  mkdirSync(LOOK_DIR, { recursive: true });
  const out = join(LOOK_DIR, `${name}.json`);
  writeFileSync(out, lookText(look));
  const total = lookFiles(look).reduce((n, p) => n + p.bytes, 0);
  for (const p of lookFiles(look)) {
    console.log(`  ${p.file}: ${String(p.width)} x ${String(p.height)}, ${String(p.bytes)} bytes`);
  }
  console.log(
    `challenge-look: wrote ${relative(ROOT, out)} and ${String(lookFiles(look).length)} pictures in ${relative(ROOT, dir)} (${String(total)} bytes; the budget ${String(LOOK_BUDGET)})`,
  );
  const problems = lookProblems(look);
  for (const p of problems) {
    console.error(`challenge-look: ${p}`);
  }
  return problems.length === 0 && total <= LOOK_BUDGET ? 0 : 1;
}

if (process.argv[1] !== undefined && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  process.exitCode = await main(process.argv.slice(2)).catch((e: unknown) => {
    console.error(`challenge-look: ${e instanceof Error ? e.message : String(e)}`);
    return 1;
  });
}
