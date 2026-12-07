// SPDX-License-Identifier: GPL-3.0-or-later
//
// The rules snapshot of a challenge puzzle (docs/PLAN_FINISHED/CHALLENGE-PLAN.md, stage
// 1): from a puzzle file and its problems' uids, through the release
// engine (sliding.playStart, sliding.tray, the problem's stored rules),
// writes web/src/challenge/puzzles/<puzzle>.json (src/challenge/snapshot.ts
// has its format). It refuses a problem outside what the challenge's
// TypeScript rules cover: more than one layer, variable cells, partial
// nesting, vertical moves, no goal, a goal that is no whole piece, a start
// that is the goal; and two problems of one file that are the same game.
// Nested slides may be on or off: the snapshot keeps the problem's own
// setting, and the rules play by it (decision 0051's amendment of
// 2026-12-06).
//
//   node tools/challenge-snapshot.ts <file> <puzzle> [uid...]   (every problem without uids)
//   node tools/challenge-snapshot.ts --check                     (every snapshot against the engine)
//
// (npm run challenge-snapshot). A snapshot is rewritten only from the file
// it was made from (the same SHA-256): a changed file is a new puzzle
// version with a new name. The engine is SHAPELOGIC_ENGINE or the release
// build's, given search folders of the run's own, so nothing it does can
// reach the user's saved searches.

import { createHash } from 'node:crypto';
import { existsSync, mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, relative, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

import type { Cell, ShapeSummary } from '../src/engine/api.generated.ts';
import { EngineClient } from '../src/engine/client.ts';
import { fromBase64, toBase64 } from '../src/engine/base64.ts';
import { NodeTransport } from '../src/engine/node-transport.ts';
import {
  copyColor,
  hex,
  isTray,
  setBoardCount,
  shapeColor,
} from '../src/renderer/shell/piece-colors.ts';
import { sameGame } from '../src/challenge/snapshot.ts';
import type {
  ProblemSnapshot,
  PuzzleSnapshot,
  SnapshotGoal,
  SnapshotPiece,
  Xy,
} from '../src/challenge/snapshot.ts';
import { engineFromEnv, RELEASE_ENGINE } from '../tests/helpers/engine-path.ts';

/** The repository's root. */
export const ROOT = resolve(import.meta.dirname, '../..');

/** Where the snapshots are. */
export const SNAPSHOT_DIR = resolve(ROOT, 'web/src/challenge/puzzles');

/** A puzzle version's name: lower case letters, digits and dashes, ending in -v<n>. */
const PUZZLE_NAME = /^[a-z0-9]+(?:-[a-z0-9]+)*-v[0-9]+$/;

/** A problem the challenge rules cannot play, or a snapshot that cannot be made. */
export class SnapshotError extends Error {}

/**
 * Runs `fn` with a client of a fresh engine whose search folders are a
 * temp folder of this run's own (checked with settings.get before `fn`
 * runs), and ends the engine after.
 */
export async function withEngine<T>(fn: (client: EngineClient) => Promise<T>): Promise<T> {
  const engine = engineFromEnv() ?? RELEASE_ENGINE;
  if (!existsSync(engine)) {
    throw new SnapshotError(
      `no engine at ${engine}: run \`just build release\` or set SHAPELOGIC_ENGINE`,
    );
  }
  const folders = mkdtempSync(join(tmpdir(), 'sl-challenge-'));
  const saved = {
    slide: process.env.SHAPELOGIC_SLIDE_DIR,
    panex: process.env.SHAPELOGIC_PANEX_DIR,
  };
  process.env.SHAPELOGIC_SLIDE_DIR = join(folders, 'sliding');
  process.env.SHAPELOGIC_PANEX_DIR = join(folders, 'panex');
  let client: EngineClient | null = null;
  try {
    const transport = await NodeTransport.start(engine, { cwd: ROOT });
    client = new EngineClient(transport);
    await client.hello();
    const settings = await client.call('settings.get');
    if (
      relative(folders, settings.slideFolder).startsWith('..') ||
      settings.slideOffloadFolder !== ''
    ) {
      throw new SnapshotError(
        `the engine's search folders are not the run's own (${settings.slideFolder}, offload '${settings.slideOffloadFolder}')`,
      );
    }
    return await fn(client);
  } finally {
    if (client !== null && !client.closed) {
      const c = client;
      await new Promise<void>((done) => {
        c.onExit(() => {
          done();
        });
        c.close();
      });
    }
    process.env.SHAPELOGIC_SLIDE_DIR = saved.slide;
    process.env.SHAPELOGIC_PANEX_DIR = saved.panex;
    if (saved.slide === undefined) {
      delete process.env.SHAPELOGIC_SLIDE_DIR;
    }
    if (saved.panex === undefined) {
      delete process.env.SHAPELOGIC_PANEX_DIR;
    }
    rmSync(folders, { recursive: true, force: true });
  }
}

/** The SHA-256 of bytes, hex. */
export function sha256(bytes: Uint8Array): string {
  return createHash('sha256').update(bytes).digest('hex');
}

/**
 * The uids of the open document's problems in list order, read from the
 * engine's own save (the API does not show them; decision 0044): a
 * problem the file has none for gets the one the engine made on loading.
 */
export async function problemUids(client: EngineClient): Promise<string[]> {
  const xml = new TextDecoder().decode(fromBase64((await client.call('document.saveBytes')).data));
  const uids: string[] = [];
  for (const tag of xml.match(/<problem(?=[\s>/])[^>]*>/g) ?? []) {
    const uid = /\suid="([0-9a-f]{16})"/.exec(tag)?.[1];
    if (uid === undefined) {
      throw new SnapshotError(`a problem has no uid in the engine's save: ${tag.slice(0, 80)}`);
    }
    uids.push(uid);
  }
  return uids;
}

const xy = (c: Cell, what: string): Xy => {
  if (c[2] !== 0) {
    throw new SnapshotError(`${what} is not on the board's first layer`);
  }
  return [c[0], c[1]];
};

const corner = (cells: readonly Xy[]): Xy => [
  Math.min(...cells.map((c) => c[0])),
  Math.min(...cells.map((c) => c[1])),
];

const byXy = (a: Xy, b: Xy): number => a[1] - b[1] || a[0] - b[0];

const sameCells = (a: readonly Xy[], b: readonly Xy[]): boolean => {
  const key = (cs: readonly Xy[]): string =>
    [...cs]
      .sort(byXy)
      .map((c) => `${String(c[0])},${String(c[1])}`)
      .join(' ');
  return key(a) === key(b);
};

/** The snapshot of one problem of the open document, or why it cannot be a challenge. */
async function problemSnapshot(
  client: EngineClient,
  problem: string,
  uid: string,
  shapes: readonly ShapeSummary[],
  palette: readonly { id: string; rgb: string }[],
): Promise<ProblemSnapshot> {
  const detail = await client.call('problem.get', { problem });
  const name = detail.name;
  const refuse = (why: string): never => {
    throw new SnapshotError(`problem ${uid} (${name}): ${why}`);
  };
  const s = detail.solverSettings;
  if (s.partialNested === true) {
    refuse('partial nesting is on');
  }
  if (s.verticalMoves === true) {
    refuse('vertical moves are on');
  }
  const start = await client.call('sliding.playStart', { problem });
  if (start.error !== null) {
    refuse(start.error);
  }
  const board = start.board ?? refuse('it has no board');
  if (board.size[2] !== 1) {
    refuse(`the board has ${String(board.size[2])} layers`);
  }
  if (board.cells.some((c) => c.state !== 'fixed')) {
    refuse('the board has variable cells');
  }
  if (!start.hasGoal) {
    refuse('it has no goal');
  }
  if (start.solved) {
    refuse('its start is the goal');
  }
  // every goal stamped is a whole piece (playStart leaves the others out)
  const tray = await client.call('sliding.tray', { tray: board.shape, problem });
  if (tray.error !== null) {
    refuse(tray.error);
  }
  if (tray.placed.filter((p) => p.goal).length !== start.goals.length) {
    refuse('a goal is not a whole piece');
  }

  const indexOf = (id: string): number => shapes.findIndex((sh) => sh.id === id);
  const copies = new Map<string, number>();
  const pieces = start.pieces.map((p, i): SnapshotPiece => {
    const shape = indexOf(p.piece);
    const sub = copies.get(p.piece) ?? 0;
    copies.set(p.piece, sub + 1);
    return {
      shape,
      name: shapes[shape]?.name ?? '',
      color: hex(copyColor(shapes[shape], Math.max(0, shape), sub, palette)),
      cells: p.cells.map((c) => xy(c, `piece ${String(i)}`)),
      at: xy(p.at, `piece ${String(i)}`),
    };
  });

  const goals: SnapshotGoal[] = [];
  for (const g of start.goals) {
    const shape = indexOf(g.piece);
    const cells = g.cells.map((c) => xy(c, `a goal of shape ${String(shape)}`));
    const at = corner(cells);
    let group = goals.find((x) => x.shape === shape);
    if (group === undefined) {
      group = {
        shape,
        color: hex(shapeColor(shapes[shape]?.color ?? null, Math.max(0, shape))),
        pieces: pieces.flatMap((p, i) => (p.shape === shape ? [i] : [])),
        at: [],
      };
      goals.push(group);
    }
    const own =
      pieces[group.pieces[0] ?? -1] ?? refuse(`a goal of shape ${String(shape)} has no piece`);
    const shifted = own.cells.map((c): Xy => [c[0] + at[0], c[1] + at[1]]);
    if (!sameCells(shifted, cells)) {
      refuse(`a goal of shape ${String(shape)} is not its piece's cells`);
    }
    group.at.push(at);
  }
  for (const g of goals) {
    g.at.sort(byXy);
    if (g.at.length > g.pieces.length) {
      refuse(`shape ${String(g.shape)} has more goals than copies`);
    }
  }

  return {
    uid,
    name,
    rules: { nestedSlides: s.nestedSlides === true, partialNested: false, verticalMoves: false },
    size: [board.size[0], board.size[1]],
    floor: board.cells.map((c) => xy(c.at, 'a floor cell')),
    pieces,
    goals,
  };
}

/** What a snapshot is made of: the file's bytes, where they are, the version's name, and the problems. */
export interface SnapshotSource {
  /** The file, from the repository's root. */
  source: string;
  puzzle: string;
  bytes: Uint8Array;
  /** The problems by uid, in this order; every problem of the file when left out. */
  uids?: readonly string[];
}

/** A puzzle version's snapshot, through the engine the client speaks to. */
export async function buildSnapshot(
  client: EngineClient,
  src: SnapshotSource,
): Promise<PuzzleSnapshot> {
  if (!PUZZLE_NAME.test(src.puzzle)) {
    throw new SnapshotError(`${src.puzzle}: a puzzle version is named like heart8-v1`);
  }
  const snap = await client.call('document.openBytes', { data: toBase64(src.bytes) });
  // the boards lead the shapes and take no default color (the store's rule)
  setBoardCount(snap.tray !== null ? 1 : snap.shapes.filter(isTray).length);
  const ids = (await client.call('problem.list')).problems.map((p) => p.id);
  const uids = await problemUids(client);
  if (uids.length !== ids.length) {
    throw new SnapshotError(
      `the engine lists ${String(ids.length)} problems and its save ${String(uids.length)}`,
    );
  }
  const wanted = src.uids ?? uids;
  const problems: ProblemSnapshot[] = [];
  for (const uid of wanted) {
    const id = ids[uids.indexOf(uid)];
    if (id === undefined) {
      throw new SnapshotError(`${src.source} has no problem ${uid}`);
    }
    problems.push(await problemSnapshot(client, id, uid, snap.shapes, snap.colors));
  }
  if (problems.length === 0) {
    throw new SnapshotError(`${src.source}: no problems`);
  }
  problems.forEach((a, i) => {
    const b = problems.slice(0, i).find((x) => sameGame(x, a));
    if (b !== undefined) {
      throw new SnapshotError(
        `problems ${b.uid} (${b.name}) and ${a.uid} (${a.name}) are the same game: the same start and goal`,
      );
    }
  });
  return {
    format: 'shapelogic-challenge-snapshot',
    version: 1,
    puzzle: src.puzzle,
    source: src.source,
    sha256: sha256(src.bytes),
    problems,
  };
}

// arrays of numbers and of pairs stay on one line; objects and other arrays one entry a line
function format(v: unknown, indent: string): string {
  const inner = `${indent}  `;
  if (Array.isArray(v)) {
    const flat = v.every(
      (e) => typeof e === 'number' || (Array.isArray(e) && e.every((n) => typeof n === 'number')),
    );
    return flat || v.length === 0
      ? JSON.stringify(v)
      : `[\n${v.map((e) => inner + format(e, inner)).join(',\n')}\n${indent}]`;
  }
  if (typeof v === 'object' && v !== null) {
    const entries = Object.entries(v as Record<string, unknown>);
    if (entries.every(([, e]) => typeof e !== 'object' || e === null)) {
      return JSON.stringify(v).replaceAll('":', '": ').replaceAll(',"', ', "');
    }
    return `{\n${entries
      .map(([k, e]) => `${inner}${JSON.stringify(k)}: ${format(e, inner)}`)
      .join(',\n')}\n${indent}}`;
  }
  return JSON.stringify(v);
}

/** A snapshot's text as the file holds it. */
export function snapshotText(s: PuzzleSnapshot): string {
  return `${format(s, '')}\n`;
}

/** The snapshot files there are, by their paths. */
export function snapshotFiles(): string[] {
  return readdirSync(SNAPSHOT_DIR)
    .filter((f) => f.endsWith('.json'))
    .sort()
    .map((f) => join(SNAPSHOT_DIR, f));
}

/** A snapshot file's content. */
export function readSnapshot(path: string): PuzzleSnapshot {
  return JSON.parse(readFileSync(path, 'utf8')) as PuzzleSnapshot;
}

/** What a snapshot file was made from, read back from it. */
export function sourceOf(s: PuzzleSnapshot): SnapshotSource {
  return {
    source: s.source,
    puzzle: s.puzzle,
    bytes: readFileSync(resolve(ROOT, s.source)),
    uids: s.problems.map((p) => p.uid),
  };
}

async function main(argv: readonly string[]): Promise<number> {
  if (argv.includes('--check')) {
    let stale = 0;
    await withEngine(async (client) => {
      for (const path of snapshotFiles()) {
        const had = readFileSync(path, 'utf8');
        const now = snapshotText(await buildSnapshot(client, sourceOf(readSnapshot(path))));
        const name = relative(ROOT, path);
        if (now === had) {
          console.log(`challenge-snapshot: ${name} is current`);
        } else {
          stale++;
          console.error(`challenge-snapshot: ${name} differs from what the engine gives now`);
        }
      }
    });
    return stale === 0 ? 0 : 1;
  }
  const [file, puzzle, ...uids] = argv;
  if (file === undefined || puzzle === undefined || file.startsWith('-')) {
    console.error(
      'usage: challenge-snapshot <file> <puzzle> [uid...]  |  challenge-snapshot --check',
    );
    return 2;
  }
  const source = relative(ROOT, resolve(file));
  if (source.startsWith('..')) {
    throw new SnapshotError(`${file} is not in the repository`);
  }
  const bytes = readFileSync(resolve(ROOT, source));
  const out = join(SNAPSHOT_DIR, `${puzzle}.json`);
  if (existsSync(out) && readSnapshot(out).sha256 !== sha256(bytes)) {
    throw new SnapshotError(
      `${relative(ROOT, out)} was made from other bytes: a changed file is a new puzzle version`,
    );
  }
  const snap = await withEngine((client) =>
    buildSnapshot(client, { source, puzzle, bytes, ...(uids.length > 0 ? { uids } : {}) }),
  );
  writeFileSync(out, snapshotText(snap));
  console.log(
    `challenge-snapshot: wrote ${relative(ROOT, out)} (${String(snap.problems.length)} problems)`,
  );
  return 0;
}

if (process.argv[1] !== undefined && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  main(process.argv.slice(2)).then(
    (code) => {
      process.exitCode = code;
    },
    (e: unknown) => {
      console.error(`challenge-snapshot: ${e instanceof Error ? e.message : String(e)}`);
      process.exitCode = 1;
    },
  );
}
