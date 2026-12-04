// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words of a paused sliding search that keeps every level carried on in
// Efficiency mode (docs/SLIDE-RELAXED-SWITCH-PLAN.md, stage 7): Continue's
// question "Carry On in Efficiency Mode?" from sliding.resumeAdvice's
// carryOn and carry (the relaxed puzzle from move N, the levels written
// again, the room it needs against the room it may use, the saved search
// deleted by the new search once it no longer needs it), its buttons (the
// mode's grayed when there is no room, with what the app can do about it),
// the flashes at the switch and at the deletion (SolveProgress.
// slideCarriedFrom, slideFreed), Abort's question while such a run goes
// on, and what a note refusing such a search's path adds. DOM-free, for
// the unit tests.

import type { Methods } from '../../engine/api.generated.ts';
import { sizeText } from '../shell/cache-text.ts';
import type { DiskLimit } from '../shell/prefs.ts';
import { LABEL } from './option-text.ts';

/** What sliding.resumeAdvice says of a paused solve's saved search. */
export type ResumeAdvice = Methods['sliding.resumeAdvice']['result'];

/** What the switch takes of the saved search (resumeAdvice's carry). */
export type CarryPlan = NonNullable<ResumeAdvice['carry']>;

/** How the cache folder's disk is held now, and what it has free (null: not known). */
export interface CacheDisk {
  by: DiskLimit;
  free: number | null;
}

/**
 * What the app can do when the switch has no room: hold the disk by the
 * free space left (`freeSpace`), open the disk's settings (`settings`), or
 * nothing, the disk itself being too small (null).
 */
export type CarryRemedy = 'freeSpace' | 'settings' | null;

/**
 * A button of the question, as shell/dialog.ts's DialogButton has it (not
 * imported: that module is the DOM's).
 */
export interface CarryButton {
  key: string;
  label: string;
  kind?: 'pri' | 'danger';
  default?: boolean;
  tip?: string;
  disabled?: boolean;
}

/** Continue's question on a search saved with Efficiency mode off, and the box ticked. */
export interface CarryQuestion {
  title: string;
  text: string;
  /** Whether Efficiency mode can carry it on now (the switch has room, and is one). */
  fits: boolean;
  /** With no room: what the app offers for it. */
  remedy: CarryRemedy;
  /** The disk the switch takes at its most (resumeAdvice's carry.room; 0 with none). */
  room: number;
}

const QUESTION_TITLE = 'Carry On in Efficiency Mode?';

/** "1,234". */
const n = (x: number): string => x.toLocaleString('en-US');

/** A sentence's first letter in capitals. */
const capital = (s: string): string => `${s.charAt(0).toUpperCase()}${s.slice(1)}`;

/** The move a saved search of these depths is carried on from: both ends' moves together. */
export function carriedMove(from: readonly [number, number]): number {
  return from[0] + from[1];
}

/**
 * What the app offers when the switch has no room: the free space way when
 * the disk itself has room for it and the disk is held another way, the
 * settings when it is held by the free space already, nothing when the disk
 * has not that much free (or it is not known).
 */
export function carryRemedy(c: CarryPlan, disk: CacheDisk): CarryRemedy {
  if (c.roomWhy === null || disk.free === null || c.room >= disk.free) {
    return null;
  }
  return disk.by === 'Free space' ? 'settings' : 'freeSpace';
}

/** What the saved search becomes once the new search no longer needs it, and Abort meanwhile. */
const KEPT =
  'The saved search is deleted by itself once the new search has made its first move at each end (or found its path, where its ends meet first), freeing its disk. Until then Abort during the new search throws only that away and goes back to the saved search; after it, Abort throws the solve away.';

/**
 * The limit the engine names at the end of its reason for no room (its
 * words in parentheses: "half the 412.0 GB free there"), or null.
 */
export function roomLimit(roomWhy: string): string | null {
  return /\(([^()]*)\)$/.exec(roomWhy)?.[1] ?? null;
}

/** The sentences of the room: what the levels written again take, against what the search may use. */
function roomText(c: CarryPlan, disk: CacheDisk, remedy: CarryRemedy): string {
  const need = `That takes up to ${sizeText(c.room)} of disk`;
  if (c.roomWhy === null) {
    return `${need} (the search may use ${sizeText(c.roomFree)}), and hours on a big search.`;
  }
  const limit = roomLimit(c.roomWhy);
  const lacks = `${need}, more than the ${sizeText(c.roomFree)} the search may use${limit === null ? '' : ` (${limit})`}, so it can’t be carried on in ${LABEL.efficiency} now.`;
  switch (remedy) {
    case 'freeSpace':
      return `${lacks} The disk has the room: Use Free Space lets the search fill it but for the free space to leave (Settings ▸ Solver), and asks again.`;
    case 'settings':
      return `${lacks} The disk has the room: Disk Settings… opens the free space to leave.`;
    case null:
      return `${lacks} ${disk.free === null ? '' : `The disk has ${sizeText(disk.free)} free: `}free some disk space, or choose a cache folder on a larger disk.`;
  }
}

/**
 * The question, from resumeAdvice of a search saved with Efficiency mode
 * off (savedAs full): what Continue in the mode makes of it (carryOn), the
 * levels it takes and the room (carry), against the cache disk.
 */
export function carryQuestion(advice: ResumeAdvice, disk: CacheDisk): CarryQuestion {
  const c = advice.carry;
  const asItWas = `Carry On as It Was continues it with ${LABEL.efficiency} off.`;
  if (advice.carryOn === 'none' || c === null) {
    return {
      title: QUESTION_TITLE,
      text: `This solve was paused with ${LABEL.efficiency} off, and its saved search can’t be carried on in ${LABEL.efficiency}: the mode takes up only a search from both ends with every level it made, and this one is not (or a level of it is missing).\n\n${asItWas} To search in ${LABEL.efficiency} instead, Abort, then Solve.`,
      fits: false,
      remedy: null,
      room: 0,
    };
  }
  const move = n(carriedMove(c.from));
  const paused = `This solve was paused with ${LABEL.efficiency} off, ${move} moves deep.`;
  const window = 'only the newest moves kept on disk, and the path found in two halves';
  const remedy = carryRemedy(c, disk);
  const levels = `${n(c.levels)} newest level${c.levels === 1 ? '' : 's'}`;
  let what: string;
  switch (advice.carryOn) {
    case 'relaxed':
      what = `${paused} ${capital(LABEL.efficiency)} carries it on from move ${move} as the relaxed puzzle, where a small piece alone in a cell may be anywhere in it: fewer arrangements a move, ${window}. The solution may be a few moves longer than the fewest; the note will say how many at most.\n\nFirst its ${levels} (${sizeText(c.bytes)}) are written again. ${roomText(c, disk, remedy)}`;
      break;
    case 'ranked':
      what = `${paused} ${capital(LABEL.efficiency)} carries it on from move ${move}: ${window}. This board has no relaxed puzzle, so the solution has as many moves as the saved search would find.\n\nFirst its ${levels} (${sizeText(c.bytes)}) are written again in compact keys. ${roomText(c, disk, remedy)}`;
      break;
    case 'linked':
      what = `${paused} ${capital(LABEL.efficiency)} carries it on from move ${move}: ${window}. Its ${levels} are linked, not written again, and the solution has as many moves as the saved search would find.`;
      break;
  }
  return {
    title: QUESTION_TITLE,
    text: `${what}\n\n${KEPT}\n\n${asItWas}`,
    fits: c.roomWhy === null,
    remedy,
    room: c.room,
  };
}

/** The question's buttons: Cancel, Carry On as It Was, what the app offers for room, and the mode (grayed without room). */
export function carryButtons(q: CarryQuestion): CarryButton[] {
  const buttons: CarryButton[] = [
    { key: 'cancel', label: 'Cancel', tip: 'Leave the solve paused' },
    {
      key: 'asItWas',
      label: 'Carry On as It Was',
      tip: `Continue the saved search with ${LABEL.efficiency} off`,
    },
  ];
  if (q.remedy === 'freeSpace') {
    buttons.push({
      key: 'freeSpace',
      label: 'Use Free Space',
      kind: 'pri',
      default: true,
      tip: 'Let the sliding searches fill the cache folder’s disk while they leave free space on it, then ask again',
    });
  } else if (q.remedy === 'settings') {
    buttons.push({
      key: 'settings',
      label: 'Disk Settings…',
      kind: 'pri',
      default: true,
      tip: 'Open Settings ▸ Solver at the disk the sliding searches may fill',
    });
  }
  buttons.push({
    key: 'efficiency',
    label: 'Efficiency Mode',
    kind: q.remedy === null || q.fits ? 'pri' : undefined,
    default: q.fits,
    disabled: !q.fits,
    tip: q.fits
      ? `Carry the saved search on in ${LABEL.efficiency}; it is deleted once the new search no longer needs it`
      : q.room > 0
        ? `No room on the disk: it needs ${sizeText(q.room)}`
        : `The saved search can’t be carried on in ${LABEL.efficiency}`,
  });
  return buttons;
}

/** The flash once a run has carried the saved search on (slideCarriedFrom told). */
export function carriedFlash(from: readonly [number, number]): string {
  return `Carried on in ${LABEL.efficiency} from move ${n(carriedMove(from))}`;
}

/** The flash once the new search has deleted the saved search it was made from (slideFreed told). */
export function freedFlash(bytes: number): string {
  return `The search that kept every level is no longer needed: deleted, ${sizeText(bytes)} freed`;
}

/**
 * What an Abort would do to the paused search a run under way carries on in
 * Efficiency mode: keep it (only the new search goes, stage 6's Abort),
 * throw the whole solve away, or not known (the engine could not be asked,
 * while the app took the run for one that may keep it).
 */
export type AbortKeeps = 'kept' | 'thrown' | 'unknown';

/**
 * Abort's answer from the engine's word (solve.status's abortKeepsPaused:
 * the saved search still there, which the app cannot tell itself, as the
 * deletion it saw is not told again after a restart; null: not read) and,
 * failing that, the app's own guess (`mayKeep`: a run it launched or saw
 * carried on so, no deletion seen).
 */
export function abortKeeps(engineSays: boolean | null, mayKeep: boolean): AbortKeeps {
  if (engineSays !== null) {
    return engineSays ? 'kept' : 'thrown';
  }
  return mayKeep ? 'unknown' : 'thrown';
}

/** Abort's question, by what it would do (abortKeeps). */
export function abortText(keeps: AbortKeeps): string {
  switch (keeps) {
    case 'kept':
      return `Stop the search carried on in ${LABEL.efficiency} and throw it away. The paused search it was carried on from is kept as it was, and the solve stays paused: Continue carries it on again, and Abort then throws the whole solve away.`;
    case 'unknown':
      return `Stop the search carried on in ${LABEL.efficiency} and throw it away. The paused search it was carried on from is kept only if it has not been deleted yet (the new search deletes it once it no longer needs it), and the solve then stays paused; if it has been, the whole solve may be thrown away. This cannot be undone.`;
    case 'thrown':
      return 'Stop the solve of this problem if it is running and throw away all of it: its solutions, the paused state and any saved search. This cannot be undone. Solve then starts it again from the beginning.';
  }
}

/**
 * What the engine's note says when a search of Efficiency mode was refused
 * at its meeting (its path breaks the bound its moves are held to) with the
 * search that kept every level it was made from still there: "… It is kept
 * as it is, and so is the saved search it was made from, in <folder>."
 */
const KEPT_BESIDE = 'and so is the saved search it was made from';

/** Whether a solve's note says the search that kept every level is kept beside a refused one. */
export function keptBeside(note: string): boolean {
  return note.includes(KEPT_BESIDE);
}

/**
 * Whether Continue goes back to the saved search that kept every level with
 * Efficiency mode off: the paused solve's search is the mode's (`mode`
 * efficiency, continueMode), the box is off, its note says that search was
 * kept beside the refused one, and the engine says it is still saved
 * (resumeAdvice's fullSaved: the note is not changed when it is deleted
 * from the cache, say).
 */
export function backToKept(
  mode: 'efficiency' | 'window' | 'off' | 'ask' | 'asIs',
  boxOn: boolean,
  note: string | null,
  advice: Pick<ResumeAdvice, 'fullSaved'>,
): boolean {
  return mode === 'efficiency' && !boxOn && note !== null && keptBeside(note) && advice.fullSaved;
}

/**
 * A solve's note as its message box says it: after such a refusal, how the
 * saved search that kept every level is gone back to (solve.continue with
 * Efficiency mode off carries it on, while it is there), and what Abort does.
 */
export function noteWithAdvice(note: string): string {
  return keptBeside(note)
    ? `${note}\n\nTo carry on the saved search that kept every level, turn ${LABEL.efficiency} off, then Continue. Abort throws both searches away.`
    : note;
}

/** The flash after an Abort that kept the paused search (the solve is paused after it). */
export const ABORT_KEPT_FLASH = `The search carried on in ${LABEL.efficiency} was aborted; the paused search it was made from is kept`;
