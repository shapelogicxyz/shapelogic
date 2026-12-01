// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words of the Solver's offer to keep a sliding search going with the
// offload folder when its next move does not fit the cache disk (decision
// 0051; run-questions.ts asks it): what the move needs, what the disk has,
// what keeping going costs, and the folder.

import type { Methods } from '../../engine/api.generated.ts';

/** Why a sliding solve paused for the disk (solve.status's slideDiskStop). */
export type SlideDiskStop = NonNullable<Methods['solve.status']['result']['slideDiskStop']>;

/** Bytes in words, as a disk's room is told ("5.1 GB", "320 MB"). */
export function bytesText(bytes: number): string {
  if (bytes >= 1e12) {
    return `${(bytes / 1e12).toFixed(2)} TB`;
  }
  if (bytes >= 1e9) {
    return `${(bytes / 1e9).toFixed(1)} GB`;
  }
  return `${String(Math.max(1, Math.round(bytes / 1e6)))} MB`;
}

/** The offload folder, as the offer tells it: where, and its room; null for none. */
export interface OffloadPlace {
  folder: string;
  /** Free there, in bytes; null when not known (not connected). */
  free: number | null;
}

/**
 * The offer's words (decision 0051): what the next move needs and what the
 * cache disk has, what keeping going with the offload folder does and
 * costs, and the folder (or that one is to be chosen).
 */
export function offloadOfferText(stop: SlideDiskStop, place: OffloadPlace | null): string {
  const room = stop.byLimit
    ? `The next move needs about ${bytesText(stop.needBytes)} more than the disk space the search may use in the cache folder.`
    : `The next move needs about ${bytesText(stop.needBytes)} on the cache folder’s disk, which has ${bytesText(stop.freeBytes)} free.`;
  const where =
    place === null
      ? 'No offload folder is set: choose a folder on another disk (a network share or an external drive).'
      : `Offload folder: ${place.folder}${place.free === null ? ' (not connected now)' : `, ${bytesText(place.free)} free`}.`;
  return `${room}\n\nThe search can keep going with up to ${bytesText(stop.movableBytes)} of its older moves in the offload folder, on another disk. They are read there as the search goes on, so it runs slower: about 1.5 to 2 times over a 1 Gb network share, little slower on a fast drive. Settings ▸ General ▸ Use it when the cache disk is full is turned on, for this and later searches.\n\n${where}`;
}
