// SPDX-License-Identifier: GPL-3.0-or-later
//
// A challenge puzzle's look (docs/CHALLENGE-PLAN.md, stage 11): the
// pictures the user put on its pieces, its tray's floor and its tray's
// border, made small enough for the web by tools/challenge-look.ts from
// the user's full puzzle file and served beside the shipped puzzle file
// (site/public/challenge/puzzles/<name>/). A presentation layer only: the
// rules (rules/, the snapshots, challenges.ts) never read it, so the
// puzzle version and its leaderboard stay as they are when a look changes.
// The board draws each picture as the app does (renderer/play/board.ts,
// decisions 0038, 0046, 0047): a shape's stack of pictures, or one that
// reaches past its picture, comes here already drawn into one, as the app
// draws it (shell/piece-images.ts's stackPicture). A picture is named by
// its URL, so until it has loaded the board shows the shape's color.
// Platform-free (no DOM): the page, the tool and Node's tests import it;
// host.ts turns it into what the board draws.

import type { BorderMaterial, ImageFit } from '../engine/api.generated.ts';
import climbProV1 from './looks/climb-pro-v1.json' with { type: 'json' };
import heart8V1 from './looks/heart8-v1.json' with { type: 'json' };
import heart8V2 from './looks/heart8-v2.json' with { type: 'json' };
import kurokoDairuV1 from './looks/kuroko-dairu-v1.json' with { type: 'json' };
import puzzleAbcV1 from './looks/puzzle-abc-v1.json' with { type: 'json' };
import runawayV1 from './looks/runaway-v1.json' with { type: 'json' };
import type { Xy } from './snapshot.ts';

/** One picture of a look: a file of the look's folder, laid as a ShapeImage lays it, its whole file shown. */
export interface LookPicture {
  /** The file's name in the look's folder. */
  file: string;
  /** Its SHA-256, hex (the consistency test checks the file against it). */
  sha256: string;
  /** Its size in bytes. */
  bytes: number;
  /** Its pixels. */
  width: number;
  height: number;
  /** How the user fitted it in the app (kept for the record; the board does not read it). */
  fit: ImageFit;
  /** The cells it lies over, in the shape's own grid (ShapeImage.box). */
  box: [number, number, number, number];
  /** ShapeImage.turn. */
  turn: number;
}

/** A shape's picture, by the shape's number in the file (SnapshotPiece.shape). */
export interface LookShape {
  shape: number;
  /** The shape's name, as the rules snapshot has it (the test holds them equal). */
  name: string;
  /** The corner of the piece's cells in the shape's own grid (sliding.playStart's origin). */
  origin: Xy;
  picture: LookPicture;
}

/** The tray's border (decision 0046), as the board's Tray border section set it. */
export interface LookBorder {
  round: boolean;
  material: BorderMaterial;
  /** Its own color, `#rrggbb`; null for the board's. */
  color: string | null;
  /** 0 for a thin rim, else its width in cells. */
  thickness: number;
  /** Its pictures as one, over the tray's outer rectangle; null for none. */
  picture: LookPicture | null;
}

/** A puzzle version's look: web/src/challenge/looks/<name>.json. */
export interface PuzzleLook {
  format: 'shapelogic-challenge-look';
  version: 1;
  /** The puzzle version it dresses (Challenge.puzzle). */
  puzzle: string;
  /** The version's name, `heart8-v2`: its folder of pictures. */
  name: string;
  /** The file the pictures were taken from, from the repository's root (not committed). */
  source: string;
  /** That file's SHA-256, hex. */
  sourceSha256: string;
  /** Where the pictures are served, a path of the site's ending in `/`. */
  base: string;
  /** The pictures of the pieces' shapes. */
  shapes: LookShape[];
  /** The tray's floor picture (the first problem's tray, when `trays` lists several); null for none. */
  floor: LookPicture | null;
  /** The tray's border (the first problem's tray, when `trays` lists several); null for none. */
  border: LookBorder | null;
  /**
   * Each tray's floor and border, for a version whose problems lie in trays
   * of their own (Climb Pro's three sizes, each with the picture cropped to
   * it); absent when every problem has the same tray.
   */
  trays?: LookTray[];
}

/** One tray's floor and border, and the problems that lie in it. */
export interface LookTray {
  /** The problems' uids. */
  problems: string[];
  floor: LookPicture | null;
  border: LookBorder | null;
}

/** Every look there is. */
export const LOOKS: readonly PuzzleLook[] = [
  // Board 1 and the replays recorded before 2026-12-07; the same pictures as v2's
  heart8V1 as PuzzleLook,
  heart8V2 as PuzzleLook,
  kurokoDairuV1 as PuzzleLook,
  runawayV1 as PuzzleLook,
  // no piece pictures and its own trays: too unlike the type for a direct cast
  climbProV1 as unknown as PuzzleLook,
  puzzleAbcV1 as PuzzleLook,
];

/** The look of a puzzle version; undefined for one without (it is drawn in its pieces' colors). */
export function lookOf(puzzle: string): PuzzleLook | undefined {
  return LOOKS.find((l) => l.puzzle === puzzle);
}

/** The floor and border of a problem's tray: its entry of `trays`, else the look's own. */
export function trayLook(
  look: PuzzleLook,
  problemUid: string,
): { floor: LookPicture | null; border: LookBorder | null } {
  const t = look.trays?.find((x) => x.problems.includes(problemUid));
  return t ?? { floor: look.floor, border: look.border };
}

/** Every picture file a look names, each once. */
export function lookFiles(look: PuzzleLook): LookPicture[] {
  const all = [
    ...look.shapes.map((s) => s.picture),
    ...[look, ...(look.trays ?? [])].flatMap((t) => [
      ...(t.floor === null ? [] : [t.floor]),
      ...(t.border?.picture == null ? [] : [t.border.picture]),
    ]),
  ];
  return all.filter((p, i) => all.findIndex((q) => q.file === p.file) === i);
}
