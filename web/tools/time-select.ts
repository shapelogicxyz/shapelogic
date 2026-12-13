// SPDX-License-Identifier: GPL-3.0-or-later
//
// What choosing a solution costs the engine
// (docs/PLAN_FINISHED/SOLUTION-SELECT-SPEED-PLAN.md, stage 1): the puzzle
// opened, and for every saved solution of its first problem the calls the
// Solver makes when a row of the Solutions card is chosen
// (src/renderer/solver/player.ts: loadAssembled, openPlayback,
// showPlayback), timed as it asks them: `solution.get`, `shape.mesh` of
// each placed piece (its shape and transformation found as piecesOf finds
// them), `playback.open`, then `playback.mesh` of each piece, the meshes of
// a step asked all at once. Then the drawing mesh of the biggest piece
// alone, one call at a time over 50 turns, and the size of each piece's
// mesh and of the tray's. With --passes N the solutions are gone through N
// times: from the second pass on, every mesh is one the engine has made
// before (its mesh cache, stage 4).
//
//   node tools/time-select.ts <engine> <puzzle> [--json FILE] [--turns N] [--passes N]
//
// e.g. `node web/tools/time-select.ts build/release/engine/shapelogic_engine
// tests/data/puzzles/perf/square-dissection-plates.xmpuzzle` from the repo.
// Paths are taken from the current folder. The engine's search folders go
// to a scratch folder (AGENTS.md), removed at the end. One run at a time,
// on a quiet machine: it measures, it asserts nothing.

import { mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';

import type { ProblemDetail } from '../src/engine/api.generated.ts';
import { EngineClient } from '../src/engine/client.ts';
import { EngineError } from '../src/engine/errors.ts';
import { NodeTransport } from '../src/engine/node-transport.ts';

/** One placed piece as the Solver draws it (player.ts's PlayerPiece, the parts that matter). */
interface Piece {
  piece: number;
  shape: string;
  transformation: number;
}

/** The times of one choice (a row of the saved list, from 1), in milliseconds, and the mesh bytes it moved. */
interface Choice {
  /** The pass through the solutions, from 1. */
  pass: number;
  row: number;
  pieces: number;
  solutionGet: number;
  shapeMesh: number;
  playbackOpen: number;
  playbackMesh: number;
  total: number;
  shapeMeshBytes: number;
  playbackMeshBytes: number;
}

/** A mesh's size. */
interface MeshSize {
  name: string;
  triangles: number;
  vertices: number;
  bytes: number;
  ms: number;
}

const COLUMNS = ['solutionGet', 'shapeMesh', 'playbackOpen', 'playbackMesh', 'total'] as const;

function usage(): never {
  console.error(
    'usage: node tools/time-select.ts <engine> <puzzle> [--json FILE] [--turns N] [--passes N]',
  );
  process.exit(2);
}

function parseArgs(argv: string[]): {
  engine: string;
  puzzle: string;
  json: string | null;
  turns: number;
  passes: number;
} {
  const rest: string[] = [];
  let json: string | null = null;
  let turns = 50;
  let passes = 1;
  for (let i = 0; i < argv.length; i++) {
    const a = argv[i];
    if (a === '--json') {
      json = argv[++i] ?? usage();
    } else if (a === '--turns') {
      turns = Number(argv[++i] ?? usage());
      if (!Number.isInteger(turns) || turns < 1) {
        usage();
      }
    } else if (a === '--passes') {
      passes = Number(argv[++i] ?? usage());
      if (!Number.isInteger(passes) || passes < 1) {
        usage();
      }
    } else if (a !== undefined) {
      rest.push(a);
    }
  }
  const [engine, puzzle] = rest;
  if (engine === undefined || puzzle === undefined || rest.length > 2) {
    usage();
  }
  return { engine: resolve(engine), puzzle: resolve(puzzle), json, turns, passes };
}

/** The median of a list of numbers (the mean of the middle two for an even count). */
function median(xs: readonly number[]): number {
  const s = [...xs].sort((a, b) => a - b);
  const m = Math.floor(s.length / 2);
  return s.length % 2 === 1 ? (s[m] ?? 0) : ((s[m - 1] ?? 0) + (s[m] ?? 0)) / 2;
}

function worst(xs: readonly number[]): number {
  return xs.reduce((a, b) => Math.max(a, b), 0);
}

async function timed<T>(f: () => Promise<T>): Promise<[T, number]> {
  const a = performance.now();
  const r = await f();
  return [r, performance.now() - a];
}

/** The problem's pieces, numbered as player.ts's problemPieces numbers them. */
function problemShapes(detail: ProblemDetail): string[] {
  const out: string[] = [];
  for (const part of detail.parts) {
    for (let q = 0; q < part.max; q++) {
      out.push(part.shape);
    }
  }
  return out;
}

const ms = (x: number): string => x.toFixed(1).padStart(8);
const mb = (x: number): string => `${(x / 1e6).toFixed(2)} MB`;

async function main(): Promise<void> {
  const args = parseArgs(process.argv.slice(2));
  const scratch = mkdtempSync(join(tmpdir(), 'sl-time-select-'));
  process.env.SHAPELOGIC_SLIDE_DIR = join(scratch, 'slide');
  process.env.SHAPELOGIC_PANEX_DIR = join(scratch, 'panex');
  const transport = await NodeTransport.start(args.engine, { cwd: process.cwd() });
  const c = new EngineClient(transport);
  try {
    await c.hello();
    const [snap, openMs] = await timed(() => c.call('document.open', { path: args.puzzle }));
    const problem = snap.problems[0]?.id;
    if (problem === undefined) {
      throw new Error(`${args.puzzle} has no problem`);
    }
    const detail = await c.call('problem.get', { problem });
    const shapes = problemShapes(detail);
    const name = (id: string): string => {
      const s = snap.shapes.find((x) => x.id === id);
      return s === undefined ? id : s.name === '' ? s.label : `${s.label} ${s.name}`;
    };
    const page = await c.call('solution.page', { problem, limit: 10000 });

    // every saved solution, as the Solver asks for it
    const choices: Choice[] = [];
    // the (shape, turn) pairs the choices draw: what a mesh cache by content would hold
    const distinct = new Set<string>();
    for (let pass = 1; pass <= args.passes; pass++) {
      for (const row of page.rows) {
        const [got, solutionGet] = await timed(() =>
          c.call('solution.get', { problem, solution: row.id }),
        );
        const pieces: Piece[] = [];
        shapes.forEach((shape, i) => {
          const pl = got.placements[i];
          if (pl?.placed === true) {
            pieces.push({ piece: pl.piece, shape, transformation: pl.transformation });
            distinct.add(`${shape}:${String(pl.transformation)}`);
          }
        });
        const [meshes, shapeMesh] = await timed(() =>
          Promise.all(
            pieces.map((p) =>
              c.call('shape.mesh', {
                shape: p.shape,
                style: 'drawing',
                transformation: p.transformation,
              }),
            ),
          ),
        );
        const [pb, playbackOpen] = await timed(() =>
          c.call('playback.open', { problem, solution: row.id }),
        );
        const [played, playbackMesh] = await timed(() =>
          Promise.all(
            pb.pieces.map((_, i) =>
              c.call('playback.mesh', { handle: pb.handle, piece: i, style: 'drawing' }),
            ),
          ),
        );
        await c.call('playback.close', { handle: pb.handle });
        const bytes = (list: readonly { frame: { bytes: number } }[]): number =>
          list.reduce((a, m) => a + m.frame.bytes, 0);
        choices.push({
          pass,
          row: row.index + 1,
          pieces: pieces.length,
          solutionGet,
          shapeMesh,
          playbackOpen,
          playbackMesh,
          total: solutionGet + shapeMesh + playbackOpen + playbackMesh,
          shapeMeshBytes: bytes(meshes),
          playbackMeshBytes: bytes(played),
        });
      }
    }

    // each piece's mesh and the tray's, as they are
    const sizes = new Map<string, MeshSize>();
    const sizeOf = async (id: string): Promise<MeshSize> => {
      const [m, t] = await timed(() => c.call('shape.mesh', { shape: id, style: 'drawing' }));
      return {
        name: name(id),
        triangles: m.triangles,
        vertices: m.vertices,
        bytes: m.frame.bytes,
        ms: t,
      };
    };
    for (const id of new Set(shapes)) {
      sizes.set(id, await sizeOf(id));
    }
    const tray = detail.result === null ? null : await sizeOf(detail.result);

    // the biggest piece alone, one turn at a time; a grid's table ends where
    // the engine says invalid_argument, and the turns go round it
    let biggest: { name: string; shape: string; perMesh: number[] } | null = null;
    const big = [...sizes.entries()].sort((a, b) => b[1].triangles - a[1].triangles)[0]?.[0];
    if (big !== undefined) {
      const perMesh: number[] = [];
      let table = Infinity;
      for (let i = 0; perMesh.length < args.turns; i++) {
        const transformation = i % table;
        try {
          const [, t] = await timed(() =>
            c.call('shape.mesh', { shape: big, style: 'drawing', transformation }),
          );
          perMesh.push(t);
        } catch (e) {
          if (e instanceof EngineError && e.errc === 'invalid_argument' && transformation > 0) {
            table = transformation;
            continue;
          }
          throw e;
        }
      }
      biggest = { name: name(big), shape: big, perMesh };
    }

    // the report
    const engineName = args.engine;
    console.log(`engine  ${engineName}`);
    console.log(`puzzle  ${args.puzzle}`);
    console.log(
      `document.open ${openMs.toFixed(1)} ms; ${String(page.rows.length)} solutions of ${detail.label}`,
    );
    console.log('');
    for (let pass = 1; pass <= args.passes; pass++) {
      const ofPass = choices.filter((ch) => ch.pass === pass);
      if (args.passes > 1) {
        console.log(pass === 1 ? 'pass 1' : `pass ${String(pass)}: every mesh made before`);
      }
      console.log(
        '     row  pieces  solution.get  shape.mesh  playback.open  playback.mesh    choice   mesh bytes',
      );
      for (const ch of ofPass) {
        console.log(
          `${String(ch.row).padStart(8)}  ${String(ch.pieces).padStart(6)}  ${ms(ch.solutionGet).padStart(12)}  ${ms(ch.shapeMesh).padStart(10)}  ${ms(ch.playbackOpen).padStart(13)}  ${ms(ch.playbackMesh).padStart(13)}  ${ms(ch.total)}   ${mb(ch.shapeMeshBytes + ch.playbackMeshBytes)}`,
        );
      }
      const stat = (f: (xs: number[]) => number, label: string): void => {
        const v = COLUMNS.map((k) => f(ofPass.map((ch) => ch[k])));
        console.log(
          `${label.padStart(8)}  ${''.padStart(6)}  ${ms(v[0] ?? 0).padStart(12)}  ${ms(v[1] ?? 0).padStart(10)}  ${ms(v[2] ?? 0).padStart(13)}  ${ms(v[3] ?? 0).padStart(13)}  ${ms(v[4] ?? 0)}`,
        );
      };
      if (ofPass.length > 0) {
        stat(median, 'median');
        stat(worst, 'worst');
      }
    }
    console.log('(ms; a choice is the four columns added up)');
    console.log(
      `${String(choices.reduce((a, ch) => a + (ch.pass === 1 ? ch.pieces : 0), 0))} placed pieces, ${String(distinct.size)} different (shape, turn) meshes`,
    );
    console.log('');
    console.log('drawing meshes, untransformed:');
    for (const s of [
      ...sizes.values(),
      ...(tray === null ? [] : [{ ...tray, name: `tray ${tray.name}` }]),
    ]) {
      console.log(
        `  ${s.name.padEnd(16)} ${String(s.triangles).padStart(8)} triangles ${String(s.vertices).padStart(8)} vertices ${mb(s.bytes).padStart(10)} ${ms(s.ms)} ms`,
      );
    }
    if (biggest !== null) {
      console.log('');
      console.log(
        `biggest piece ${biggest.name}, ${String(biggest.perMesh.length)} turns one at a time: median ${median(biggest.perMesh).toFixed(1)} ms, worst ${worst(biggest.perMesh).toFixed(1)} ms per mesh`,
      );
    }

    if (args.json !== null) {
      const summaryOf = (pass: number): Record<string, { median: number; worst: number }> =>
        Object.fromEntries(
          COLUMNS.map((k) => {
            const xs = choices.filter((ch) => ch.pass === pass).map((ch) => ch[k]);
            return [k, { median: median(xs), worst: worst(xs) }];
          }),
        );
      const summary = summaryOf(1);
      const passes = Array.from({ length: args.passes }, (_, i) => summaryOf(i + 1));
      writeFileSync(
        args.json,
        `${JSON.stringify(
          {
            engine: engineName,
            puzzle: args.puzzle,
            problem: detail.label,
            documentOpenMs: openMs,
            choices,
            distinctMeshes: distinct.size,
            summary,
            passes,
            meshes: [...sizes.values()],
            tray,
            biggest:
              biggest === null
                ? null
                : {
                    name: biggest.name,
                    turns: biggest.perMesh.length,
                    median: median(biggest.perMesh),
                    worst: worst(biggest.perMesh),
                    perMesh: biggest.perMesh,
                  },
          },
          null,
          1,
        )}\n`,
      );
    }
  } finally {
    await new Promise<void>((done) => {
      c.onExit(() => {
        done();
      });
      c.close();
    });
    rmSync(scratch, { recursive: true, force: true });
  }
}

await main();
