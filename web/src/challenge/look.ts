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
import heart8V1 from './looks/heart8-v1.json' with { type: 'json' };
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
  /** The version's name, `heart8-v1`: its folder of pictures. */
  name: string;
  /** The file the pictures were taken from, from the repository's root (not committed). */
  source: string;
  /** That file's SHA-256, hex. */
  sourceSha256: string;
  /** Where the pictures are served, a path of the site's ending in `/`. */
  base: string;
  /** The pictures of the pieces' shapes. */
  shapes: LookShape[];
  /** The tray's floor picture; null for none. */
  floor: LookPicture | null;
  /** The tray's border; null for none. */
  border: LookBorder | null;
}

/** Every look there is. */
export const LOOKS: readonly PuzzleLook[] = [heart8V1 as PuzzleLook];

/** The look of a puzzle version; undefined for one without (it is drawn in its pieces' colors). */
export function lookOf(puzzle: string): PuzzleLook | undefined {
  return LOOKS.find((l) => l.puzzle === puzzle);
}

/** Every picture file a look names. */
export function lookFiles(look: PuzzleLook): LookPicture[] {
  return [
    ...look.shapes.map((s) => s.picture),
    ...(look.floor === null ? [] : [look.floor]),
    ...(look.border?.picture == null ? [] : [look.border.picture]),
  ];
}
