// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words and the buttons of the Solver's choice for a paused sliding
// search that keeps every move (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, "What
// is built" items 2, 4 and 5; run-questions.ts asks it): at its stop for the
// cache disk ("Cache Disk Full": the stop's note, or Continue of a solve
// paused there), Keep Going (Slower) with the offload folder where it helps
// (offload-offer.ts), Free Disk and Continue (the switch to newest moves
// only, keeping the search type: solve.status's slideDiskStop.freeDisk),
// Free Disk and Continue as Relaxed where the board has the relaxed puzzle
// (freeDiskRelaxed), and Pause (leaving the solve paused); and at Continue
// with the type changed to Relaxed, the same question without the disk's
// lines (sliding.resumeAdvice's carry: from a search that keeps every level,
// or the later relaxed switch from one keeping its newest moves, refused
// with carryWhy where it does not apply). The dialog says the disk's line
// (or how the search was paused) and lists the buttons as rows, each with a
// short, plain description and its longer words behind More info…. Each
// switch's buttons go by its fields: the default where it helps, grayed
// with the room it lacks where it does not. A search whose pause kept the
// move it cut short (sliding.resumeAdvice's halfBuilt,
// SLIDE-PAUSE-KEEP-WORK-PLAN D.6's "Dropping the half-built move"): the
// words say a switch drops that work, and where Continue stopped before
// the move for want of room, Drop the Half-Built Move and Continue makes
// the move again from its start, the default where that makes the room.
// DOM-free, for the unit tests.

import type { Methods, SlideFreeDisk } from '../../engine/api.generated.ts';
import { timeText } from './move-end-text.ts';
import { bytesText, diskRoomText, offloadKeepText } from './offload-offer.ts';
import type { OffloadPlace, SlideDiskStop } from './offload-offer.ts';
import { LABEL } from './option-text.ts';

/**
 * What a button of the choice answers (`stop` is Pause: the solve left
 * paused at its disk stop; `dropHalfBuilt`, the half-built move dropped,
 * then Continue).
 */
export type SwitchChoice =
  | 'freeDisk'
  | 'freeDiskRelaxed'
  | 'offload'
  | 'stop'
  | 'cancel'
  | 'plain'
  | 'asItWas'
  | 'dropHalfBuilt';

/** What a pause kept of the move it cut short (sliding.resumeAdvice's halfBuilt). */
export type HalfBuiltAdvice = NonNullable<Methods['sliding.resumeAdvice']['result']['halfBuilt']>;

/**
 * Where the choice is asked: at the disk stop's note (`note`), at Continue
 * of a solve paused at its disk stop (`continue`), or at Continue with the
 * search type changed to Relaxed (`type`: no disk lines, no stop).
 */
export type SwitchAt = 'note' | 'continue' | 'type';

/** What the choice is made of. */
export interface SwitchOffer {
  at: SwitchAt;
  /** The stop for the disk, for its lines and the offload folder's offer; null at `type`. */
  stop: SlideDiskStop | null;
  /**
   * The offload folder where the stop says it would let the search go on:
   * set (its place) or to be chosen (null); undefined where it is not
   * offered.
   */
  offload?: OffloadPlace | null;
  /** Free Disk and Continue keeping the search type (slideDiskStop.freeDisk); null where not offered. */
  keep: SlideFreeDisk | null;
  /**
   * Free Disk and Continue as Relaxed (slideDiskStop.freeDiskRelaxed; at
   * `type`, the switch resumeAdvice tells, as relaxedOffer makes it); null
   * where not offered.
   */
  relaxed: SlideFreeDisk | null;
  /** The move the switch goes on from: how deep the paused search is (both ends together). */
  move: number;
  /**
   * At `type`: how the paused search is kept (every level, or only its
   * newest moves: the later relaxed switch), what its levels written again
   * take (resumeAdvice's carry.bytes), and why the switch is refused
   * (carryWhy), where it is.
   */
  from?: 'full' | 'window';
  bytes?: number;
  why?: string | null;
  /**
   * At `continue` of a stop held by the free space (not byLimit): what the
   * cache folder's disk has free now, read again (the stop's freeBytes is
   * of the stop); undefined where not read.
   */
  freeNow?: number;
  /**
   * The half-built move of the paused search (sliding.resumeAdvice's
   * halfBuilt), which a switch drops; its room set where Continue stopped
   * before it for the disk. Undefined or null with none.
   */
  halfBuilt?: HalfBuiltAdvice | null;
}

/**
 * The flash of a switch made by itself at the stop's note (Settings ▸
 * Solver's "When the disk fills: Switch by itself"): from which move it
 * goes on, as the relaxed puzzle or not, and the half-built move it drops
 * (Audit D's M10: the question says a switch drops it, so does the flash).
 */
export function switchedFlash(
  move: number,
  relaxed: boolean,
  halfBuilt: HalfBuiltAdvice | null,
): string {
  const dropped =
    halfBuilt === null ? '' : `; ${halfBuiltName(halfBuilt)} is dropped, the move made again`;
  return `The cache disk is full: going on from move ${n(move)} keeping only the newest moves${relaxed ? ', as the relaxed puzzle' : ''}${dropped} (Settings ▸ Solver ▸ When the disk fills)`;
}

/**
 * A Cache Disk Full answer at the stop's note that could not carry the
 * solve on, a solve call being under way meanwhile (a close's pauses):
 * what was done all the same, and that Continue goes on (Audit D's M10).
 */
export function notCarriedOnFlash(k: 'freeDisk' | 'dropHalfBuilt' | 'offload'): string {
  const done =
    k === 'dropHalfBuilt'
      ? 'The half-built move is dropped, but the solve stays paused'
      : k === 'offload'
        ? 'Keep Going (Slower) is set, but the solve stays paused'
        : 'The solve stays paused, not switched';
  return `${done}: another solve call was under way. Press Continue to go on.`;
}

/** The half-built move's room, where Continue stopped before it and it does not fit: the drop is offered then. */
function dropOffered(o: SwitchOffer): HalfBuiltAdvice | null {
  const h = o.halfBuilt ?? null;
  return o.at !== 'type' && h?.room != null && !h.room.fits ? h : null;
}

/** "move 179’s work so far (1 h 10 min, 23 GB)": the half-built move as the words name it. */
function halfBuiltName(h: HalfBuiltAdvice): string {
  const work = h.workMs === null ? '' : `${timeText(h.workMs)}, `;
  return `move ${n(h.move)}’s work so far (${work}${bytesText(h.bytes)})`;
}

/**
 * Whether the next move fits now, as Continue reads the disk again: the
 * stop was held by the free space, and the disk has the room the move
 * needs (the stop's needBytes, which counts the reserve and what the sets
 * take) free now. Not known for a stop held by the disk space the search
 * may use (false).
 */
export function nextFits(o: SwitchOffer): boolean {
  return (
    o.at === 'continue' &&
    o.stop !== null &&
    !o.stop.byLimit &&
    o.freeNow !== undefined &&
    o.freeNow >= o.stop.needBytes
  );
}

/**
 * A button of the choice (shell/dialog.ts's DialogButton, kept apart from
 * the DOM for the unit tests): the dialog lists it as a row, its short
 * description beside it and its details behind More info….
 */
export interface SwitchButton {
  key: SwitchChoice;
  label: string;
  kind?: 'pri' | 'danger';
  default?: boolean;
  tip?: string;
  disabled?: boolean;
  /** What it does, in a sentence or two a user who does not know the search types follows. */
  description: string;
  /** The longer words: what it does to the saved search, its moves and its disk. */
  details?: string;
}

/** What sliding.resumeAdvice says of the switch (its carry). */
interface CarryLike {
  room: number;
  roomFree: number;
  roomWhy: string | null;
  freeDisk: SlideFreeDisk | null;
  window: number;
}

/**
 * The switch as the relaxed puzzle, as Continue with the type changed to
 * Relaxed makes it (resumeAdvice's carry): its Free Disk offer where it
 * has one (from a search that keeps every level), else, for the later
 * relaxed switch, which frees nothing first, its room (room against
 * roomFree, roomWhy) in the offer's shape; null where nothing is made.
 */
export function relaxedOffer(carry: CarryLike | null): SlideFreeDisk | null {
  if (carry === null) {
    return null;
  }
  if (carry.freeDisk !== null) {
    return carry.freeDisk;
  }
  return {
    helps: carry.roomWhy === null,
    cuts: false,
    freesBytes: 0,
    needBytes: carry.room,
    roomBytes: carry.roomWhy === null ? Math.max(carry.room, carry.roomFree) : carry.roomFree,
    window: Math.max(3, carry.window),
  };
}

/** "1,234". */
const n = (x: number): string => x.toLocaleString('en-US');

/** The room a switch lacks, in words. */
const lacks = (f: SlideFreeDisk): string => bytesText(Math.max(0, f.needBytes - f.roomBytes));

/** The label of the switch as the relaxed puzzle: Free Disk at the disk stop and from every level. */
function relaxedLabel(o: SwitchOffer): string {
  return o.at === 'type' && o.from === 'window'
    ? 'Continue as Relaxed'
    : 'Free Disk and Continue as Relaxed';
}

/** The dialog's title. */
export function switchTitle(o: Pick<SwitchOffer, 'at'>): string {
  return o.at === 'type' ? 'Continue as the Relaxed Puzzle?' : 'Cache Disk Full';
}

/** What happens to the saved search: deleted first (cut), or once the new search no longer needs it. */
function deletionText(f: SlideFreeDisk): string {
  return f.cuts
    ? `First the saved search’s older moves and the arrangements it has seen are deleted, about ${bytesText(f.freesBytes)}, as the disk has no room for the switch beside them: from then on there is no way back to keeping every move.`
    : 'The saved search is deleted by itself once the new search has made its first move at each end (or found its path, where its two ends meet first); until then Abort goes back to it.';
}

/** Where more room comes from. */
const MORE_ROOM =
  'free some disk space, or let the search use more under Settings ▸ Solver ▸ Disk space';

/** The words of Free Disk and Continue keeping the type. */
function keepText(f: SlideFreeDisk, move: string): string {
  if (!f.helps) {
    return `Free Disk and Continue, which goes on from move ${move} keeping only the newest moves, needs about ${lacks(f)} more disk than the search may use${f.cuts ? ', even with the older moves deleted' : ''}: ${MORE_ROOM}.`;
  }
  const edge =
    f.window >= 4
      ? ' A repeat that reaches the oldest of those levels is told as the search goes and in the note.'
      : '';
  return `Free Disk and Continue goes on from move ${move} keeping only the newest moves: ${String(f.window)} levels at each end, in far less disk. The solution has as many moves as this search would find, but a start with no solution may never end, and the path is found in two more small searches once the two ends meet.${edge} ${deletionText(f)}`;
}

/** What the relaxed puzzle is, and what it costs. */
const RELAXED_WORDS =
  'the relaxed puzzle, where a small piece alone in a cell may be anywhere in it: fewer arrangements a move, and the solution may have a few moves more than the fewest (the note says how many at most)';

/** The words of the switch as the relaxed puzzle. */
function relaxedText(o: SwitchOffer, f: SlideFreeDisk, move: string): string {
  const label = relaxedLabel(o);
  if (o.at === 'type' && o.from === 'window') {
    if (!f.helps) {
      return `${label} needs about ${bytesText(f.needBytes)} of disk to write the newest levels again, ${lacks(f)} more than the search may use: ${MORE_ROOM}.`;
    }
    return `${label} carries it on from move ${move} as ${RELAXED_WORDS}. First its newest levels${o.bytes === undefined ? '' : ` (${bytesText(o.bytes)})`} are written again in the relaxed puzzle’s keys. The search they were made from is deleted by itself once the new search has made a move at each end; until then Abort goes back to it.`;
  }
  if (!f.helps) {
    return `${label}, which goes on from move ${move} as the relaxed puzzle keeping only the newest moves, needs about ${lacks(f)} more disk than the search may use${f.cuts ? ', even with the older moves deleted' : ''}: ${MORE_ROOM}.`;
  }
  return `${label} goes on from move ${move} keeping only the newest moves, as ${RELAXED_WORDS}. Its newest levels are written again first, which can take hours on a big search. ${deletionText(f)}`;
}

/**
 * The choice's words above its rows: at the disk stop the disk's line (what
 * the next move needs, what the disk has); at `type` how the search was
 * paused and that the box is ticked now.
 */
export function switchText(o: SwitchOffer): string {
  const base = diskText(o);
  const h = o.halfBuilt ?? null;
  if (h === null) {
    return base;
  }
  const drop = dropOffered(o);
  const said =
    drop?.room == null
      ? `The pause kept ${halfBuiltName(h)}: Continue goes on with it, while a switch drops it and makes that move again.`
      : drop.room.dropMakesRoom
        ? `The pause kept ${halfBuiltName(h)}, but the rest of that move has not the room beside it: about ${bytesText(drop.room.needBytes)} needed, ${bytesText(drop.room.freeBytes)} there. Dropping it makes the room, the move made again from its start; a switch drops it too.`
        : `The pause kept ${halfBuiltName(h)}, but the rest of that move has not the room beside it: about ${bytesText(drop.room.needBytes)} needed, ${bytesText(drop.room.freeBytes)} there. Dropping it does not make the room either${drop.room.byLimit ? ', as the moves before it take more than the search may use' : ''}; a switch drops it too.`;
  return base === '' ? said : `${base} ${said}`;
}

/** The disk's line, or at `type` how the search was paused (switchText's first words). */
function diskText(o: SwitchOffer): string {
  if (o.at === 'type') {
    const kept = o.from === 'window' ? 'keeping only its newest moves' : 'keeping every move';
    return `This solve was paused ${n(o.move)} moves deep as Optimized Paths, ${kept}, and the ${LABEL.relaxed} box is ticked now. How should it go on?`;
  }
  if (o.stop === null) {
    return '';
  }
  if (o.at === 'continue' && !o.stop.byLimit && o.freeNow !== undefined) {
    // the disk read again: what it has free now
    return nextFits(o)
      ? `The next move needs about ${bytesText(o.stop.needBytes)} on the cache folder’s disk, which now has ${bytesText(o.freeNow)} free: it fits.`
      : `Even made in parts, the next move needs about ${bytesText(o.stop.needBytes)} on the cache folder’s disk, which has ${bytesText(o.freeNow)} free now.`;
  }
  return diskRoomText(o.stop);
}

/** The descriptions beside the buttons. */
const DESCRIPTION = {
  offload:
    'Moves the older part of the search to your offload folder on another drive, so this disk has room again. The search runs a little slower; the answer doesn’t change.',
  chooseOffload:
    'Pick a folder on another drive (an external disk or a network drive) to hold the older part of the search, then keep going.',
  freeDisk:
    'Deletes most of what the search has saved and carries on keeping only its latest steps, in far less disk. The solution is just as short, but if the puzzle has none the search may never finish.',
  relaxedSame:
    'The same, but also switches to a simplified search that gets much further on the same disk. The solution may be a few moves longer than the shortest; the message at the end says how many at most.',
  relaxedFree:
    'Deletes most of what the search has saved and carries on keeping only its latest steps, as a simplified search that gets much further on the same disk. The solution may be a few moves longer than the shortest (the message at the end says how many at most), and if the puzzle has none the search may never finish.',
  relaxedLater:
    'Switches to a simplified search that gets much further on the same disk. The solution may be a few moves longer than the shortest; the message at the end says how many at most.',
  refused:
    'This search can’t be carried on as the relaxed puzzle. To search that way, Abort, then Solve.',
  pause:
    'Keeps the search paused so you can free some disk space. Press Continue later to pick up where it left off.',
  plain: 'Carries the search on as it is, once you have freed some disk space.',
  plainFits: 'Carries the search on as it is: the next move fits on the disk now.',
  cancel: 'Leaves the solve paused.',
  asItWas:
    'Carries the search on exactly as it was started, ignoring the Relaxed puzzle box (it is unticked again).',
  dropHalfBuilt:
    'Deletes the work the pause kept of the move it stopped in, then carries the search on, making that move again from its start. The moves before it are kept.',
} as const;

/** A switch's description, and where it has no room, how much more disk it needs. */
function described(text: string, f: SlideFreeDisk): string {
  return f.helps
    ? text
    : `${text} Not possible now: it needs about ${lacks(f)} more disk than the search may use.`;
}

/** The description of the switch as the relaxed puzzle: beside Free Disk and Continue, alone, or the later switch. */
function relaxedDescription(o: SwitchOffer): string {
  if (o.at === 'type') {
    return o.from === 'window' ? DESCRIPTION.relaxedLater : DESCRIPTION.relaxedFree;
  }
  return o.keep === null ? DESCRIPTION.relaxedFree : DESCRIPTION.relaxedSame;
}

/**
 * The button the choice falls to by default: at Continue, the plain way on
 * where the next move fits now and no switch is grayed for room; else Free
 * Disk and Continue where it helps, else the offload folder where offered,
 * else the switch as the relaxed puzzle where that helps, else the plain
 * way on; at `type` the switch as the relaxed puzzle where it helps, else
 * Continue as It Was.
 */
export function switchDefault(o: SwitchOffer): SwitchChoice {
  if (o.at === 'type') {
    return o.relaxed?.helps === true ? 'freeDiskRelaxed' : 'asItWas';
  }
  if (dropOffered(o)?.room?.dropMakesRoom === true) {
    return 'dropHalfBuilt';
  }
  if (nextFits(o) && o.keep?.helps !== false && o.relaxed?.helps !== false) {
    return 'plain';
  }
  if (o.keep?.helps === true) {
    return 'freeDisk';
  }
  if (o.offload !== undefined && o.stop !== null) {
    return 'offload';
  }
  if (o.relaxed?.helps === true) {
    return 'freeDiskRelaxed';
  }
  return o.at === 'note' ? 'stop' : 'plain';
}

/**
 * The switch Settings ▸ Solver's "When the disk fills: Switch by itself"
 * makes at the stop without asking: the default button where it is a
 * switch (it has room), else null (the choice is asked).
 */
export function switchByItself(o: SwitchOffer): 'freeDisk' | 'freeDiskRelaxed' | null {
  if (o.at !== 'note') {
    return null;
  }
  const d = switchDefault(o);
  return d === 'freeDisk' || d === 'freeDiskRelaxed' ? d : null;
}

/**
 * The choice's buttons, each with its description and details: the ways
 * on first, Keep Going (Slower) (Choose Offload Folder… with none set)
 * where the offload folder is offered, Free Disk and Continue where the
 * stop offers it, and the switch as the relaxed puzzle where offered (at
 * `type` always, grayed with why where refused); then the plain ways: at
 * the stop's note Pause, at Continue Continue (Continue as It Was at
 * `type`) and Cancel. A switch without room is grayed with the room it
 * lacks, in its tooltip and its description. The default as switchDefault
 * says.
 */
export function switchButtons(o: SwitchOffer): SwitchButton[] {
  const buttons: SwitchButton[] = [];
  const move = n(o.move);
  if (o.at !== 'type' && o.stop !== null && o.offload !== undefined) {
    const none = o.offload === null;
    buttons.push({
      key: 'offload',
      label: none ? 'Choose Offload Folder…' : 'Keep Going (Slower)',
      tip: none
        ? 'Choose a folder on another disk, then keep going with the older moves there'
        : 'Keep going with the older moves in the offload folder',
      description: none ? DESCRIPTION.chooseOffload : DESCRIPTION.offload,
      details: offloadKeepText(o.stop, o.offload),
    });
  }
  if (o.at !== 'type' && o.keep !== null) {
    const f = o.keep;
    buttons.push({
      key: 'freeDisk',
      label: 'Free Disk and Continue',
      tip: f.helps
        ? `Go on from move ${move} keeping only the newest moves${f.cuts ? ', the older moves deleted first' : ''}`
        : `Needs about ${lacks(f)} more disk`,
      ...(f.helps ? {} : { disabled: true }),
      description: described(DESCRIPTION.freeDisk, f),
      details: keepText(f, move),
    });
  }
  if (o.relaxed !== null) {
    const f = o.relaxed;
    buttons.push({
      key: 'freeDiskRelaxed',
      label: relaxedLabel(o),
      tip: f.helps
        ? `Go on from move ${move} as the relaxed puzzle, keeping only the newest moves${f.cuts ? ', the older moves deleted first' : ''}`
        : `Needs about ${lacks(f)} more disk`,
      ...(f.helps ? {} : { disabled: true }),
      description: described(relaxedDescription(o), f),
      details: relaxedText(o, f, move),
    });
  } else if (o.at === 'type') {
    // refused: there, grayed, with why
    const why = o.why ?? null;
    buttons.push({
      key: 'freeDiskRelaxed',
      label: relaxedLabel(o),
      tip: `Can’t be carried on as the relaxed puzzle${why === null ? '' : `: ${why}`}`,
      disabled: true,
      description: DESCRIPTION.refused,
      details: `Its saved search can’t be carried on as the relaxed puzzle${why === null ? ': it is not a search from both ends with every level it made, or a level of it is missing' : `: ${why}`}. To search as the relaxed puzzle instead, Abort, then Solve.`,
    });
  }
  const drop = dropOffered(o);
  if (drop !== null) {
    buttons.push({
      key: 'dropHalfBuilt',
      label: `Drop the Half-Built Move (${bytesText(drop.bytes)}) and Continue`,
      tip: `Delete ${halfBuiltName(drop)}, then go on, making move ${n(drop.move)} again`,
      description: DESCRIPTION.dropHalfBuilt,
      details: `The pause kept ${halfBuiltName(drop)} beside the saved search. Dropping it frees ${bytesText(drop.bytes)} and makes move ${n(drop.move)} again from its start, in as many parts as the disk needs; the moves before it are kept.${drop.room?.dropMakesRoom === true ? ' That move then fits.' : ' Even so, that move does not fit now.'}`,
    });
  }
  if (o.at === 'note') {
    buttons.push({
      key: 'stop',
      label: 'Pause',
      tip: 'Leave the solve paused: free some disk space, then Continue',
      description: DESCRIPTION.pause,
    });
  } else if (o.at === 'type') {
    const kept = o.from === 'window' ? 'keeping only its newest moves' : 'keeping every move';
    buttons.push(
      {
        key: 'asItWas',
        label: 'Continue as It Was',
        tip: 'Carry the saved search on as it was saved, as Optimized Paths',
        description: DESCRIPTION.asItWas,
        details: `Continue as It Was carries it on as it was saved: Optimized Paths, ${kept}, whatever the box says.`,
      },
      {
        key: 'cancel',
        label: 'Cancel',
        tip: 'Leave the solve paused',
        description: DESCRIPTION.cancel,
      },
    );
  } else {
    buttons.push(
      {
        key: 'plain',
        label: 'Continue',
        tip: 'Carry the search on as it is, once some disk space is free',
        description: nextFits(o) ? DESCRIPTION.plainFits : DESCRIPTION.plain,
      },
      {
        key: 'cancel',
        label: 'Cancel',
        tip: 'Leave the solve paused',
        description: DESCRIPTION.cancel,
      },
    );
  }
  const def = switchDefault(o);
  for (const b of buttons) {
    if (b.key === def) {
      b.kind = 'pri';
      b.default = true;
    }
  }
  return buttons;
}
