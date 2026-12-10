// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words of "Saved Search Found" (decision 0055's Switch era; the
// user's wording, docs/PLAN_FINISHED/SLIDE-RESUME-PAUSE-PLAN.md, Decided 16):
// at Continue on a paused sliding solve whose saved search the Solver
// tab's options do not name (sliding.resumeAdvice's found:
// run-questions.ts askContinue), what was found (its type, how deep, the
// options that differ, and under a Details fold how it is kept, its disk
// and its folders), Continue as <Type> (the saved search carried on as it
// was made, the boxes set to match it with a flash), Start Over (thrown
// away, a new search with the boxes as they are) and Cancel; and at Solve,
// the warning when the cache holds saved searches of a problem that is not
// paused, which Solve throws away (Cancel the default). The engine's
// refusal of such a Continue (solve.continue's invalid_argument) stays for
// what found does not name. DOM-free, for the unit tests.

import type { SolveOptions } from '../../engine/api.generated.ts';
import { sizeText } from '../shell/cache-text.ts';
import type { ResumeAdvice } from './carry-text.ts';
import { LABEL } from './option-text.ts';
import type { SearchOptions, Storage } from './settings.ts';
import { withStorage } from './settings.ts';

/** A paused solve's saved search the options do not name (sliding.resumeAdvice's found). */
export type FoundSearch = NonNullable<ResumeAdvice['found']>;

/** What a saved search searches: every stop, the grid's stops, the relaxed puzzle on them. */
export type SearchKind = FoundSearch['type'];

/** Each type's name, as Choose Search Type and the guide call it. */
export const TYPE_NAME: Readonly<Record<SearchKind, string>> = {
  full: 'Full Search',
  optimized: 'Optimized Paths',
  relaxed: 'Relaxed',
};

/** How a saved search is kept, after "It " (the Solver's words for its storage). */
const STORAGE_TEXT: Readonly<Record<FoundSearch['storage'], string>> = {
  full: 'keeps every move',
  efficiency: 'keeps only its newest moves',
  window: 'keeps only its newest moves',
  cut: 'is being switched by Free Disk and Continue to keep only its newest moves',
};

/** The run's storage that carries a found search on as it is kept (settings.ts withStorage). */
const STORAGE_RUN: Readonly<Record<FoundSearch['storage'], Storage>> = {
  full: 'full',
  efficiency: 'newest',
  window: 'fromWindow',
  cut: 'switch',
};

/** The boxes that name a saved search, in the Solver tab's order. */
const NAMING = [
  'nestedSlides',
  'partialNested',
  'verticalMoves',
  'anyOrientation',
  'mirroredOrientations',
  'optimizedPaths',
  'relaxed',
] as const;

/**
 * The options Continue as <Type> sends: the Solver's, with the naming
 * boxes as the saved search was made with them and its storage.
 */
export function resumeOptions(
  options: SolveOptions,
  found: Pick<FoundSearch, 'options' | 'storage'>,
): SolveOptions {
  if (options.sliding === undefined) {
    return options;
  }
  return withStorage(
    { ...options, sliding: { ...options.sliding, ...found.options } },
    STORAGE_RUN[found.storage],
  );
}

/**
 * The Solver tab's boxes as they must be for Continue to name the saved
 * search: the boxes it was made with (partially nested only with nested
 * slides, mirrored only with any orientation, where they play a part); the
 * Relaxed puzzle box as its type says, on the grid with nested slides,
 * where it plays a part; and Automatically use optimized paths off for a
 * Full Search (with it off, Continue of a search on the grid takes the
 * grid from the run, so it is not ticked for one). Only what differs from
 * `now`; how it is kept is no box.
 */
export function tabChange(
  now: SearchOptions,
  found: Pick<FoundSearch, 'options' | 'type'>,
): Partial<SearchOptions> {
  const s = found.options;
  const nested = s.nestedSlides === true;
  const want: Partial<SearchOptions> = {
    nestedSlides: nested,
    verticalMoves: s.verticalMoves === true,
    anyOrientation: s.anyOrientation === true,
  };
  if (nested) {
    want.partialNested = s.partialNested === true;
  }
  if (s.anyOrientation === true) {
    want.mirroredOrientations = s.mirroredOrientations === true;
  }
  if (found.type === 'full') {
    want.optimizedPaths = false;
  } else if (nested) {
    want.relaxed = found.type === 'relaxed';
  }
  const out: Partial<SearchOptions> = {};
  for (const k of NAMING) {
    const v = want[k];
    if (v !== undefined && now[k] !== v) {
      out[k] = v;
    }
  }
  return out;
}

/** "Allow Vertical Moves on, Relaxed puzzle off": boxes and their state, in the Solver tab's order. */
export function changeText(boxes: Partial<SearchOptions>): string {
  return NAMING.filter((k) => boxes[k] !== undefined)
    .map((k) => `${LABEL[k]} ${boxes[k] === true ? 'on' : 'off'}`)
    .join(', ');
}

/** The boxes of a change as they are now (what the Solver tab shows instead). */
function shownOf(change: Partial<SearchOptions>, now: SearchOptions): Partial<SearchOptions> {
  const out: Partial<SearchOptions> = {};
  for (const k of NAMING) {
    if (change[k] !== undefined) {
      out[k] = now[k];
    }
  }
  return out;
}

/** The disk a search's folders take, from the cache listing's items; null when none of them is listed. */
export function folderBytes(
  items: readonly { files: readonly string[]; bytes: number }[],
  folders: readonly string[],
): number | null {
  const inside = (f: string): boolean =>
    folders.some((d) => f === d || f.startsWith(`${d}/`) || f.startsWith(`${d}\\`));
  const listed = items.filter((i) => i.files.some(inside));
  return listed.length === 0 ? null : listed.reduce((sum, i) => sum + i.bytes, 0);
}

/** "1,234". */
const n = (x: number): string => x.toLocaleString('en-US');

/** "Relaxed, 186 moves deep": the type and the depth (none told at 0). */
function typeDepth(found: Pick<FoundSearch, 'type' | 'depth'>): string {
  const name = TYPE_NAME[found.type];
  return found.depth > 0
    ? `${name}, ${n(found.depth)} move${found.depth === 1 ? '' : 's'} deep`
    : name;
}

/** The disk and the folders, for a Details fold: "It takes 41.2 GB of disk, in:" and the folders a line each. */
function diskText(bytes: number | null, folders: readonly string[]): string {
  const disk = bytes === null || bytes === 0 ? '' : ` takes ${sizeText(bytes)} of disk`;
  if (folders.length === 0) {
    return disk === '' ? '' : `It${disk}.`;
  }
  const where = folders.length === 1 ? 'Its folder:' : 'Its folders:';
  return `${disk === '' ? '' : `It${disk}.\n`}${where}\n${folders.join('\n')}`;
}

/** The first sentence of the question: what was found. */
export function foundText(found: Pick<FoundSearch, 'type' | 'depth'>): string {
  return `This problem’s paused search was found: ${typeDepth(found)}.`;
}

/** The Details fold's words: how the saved search is kept, its disk and its folders. */
export function foundDetails(found: Pick<FoundSearch, 'storage' | 'bytes' | 'folders'>): string {
  const disk = diskText(found.bytes, found.folders);
  return `It ${STORAGE_TEXT[found.storage]}.${disk === '' ? '' : `\n\n${disk}`}`;
}

/** A question's title, its text, and the words behind its Details fold ('' for no fold). */
export interface ResumeQuestion {
  title: string;
  text: string;
  details: string;
}

/** The title of the question at Continue, and of the warning at Solve. */
export const RESUME_TITLE = 'Saved Search Found';

/**
 * Continue's question when the Solver tab's options name another search
 * than the paused one (`change`: the boxes to set, tabChange's; none where
 * the boxes are as they must be yet the search is not named, when the
 * engine's own labels of the options that differ are said): what was
 * found, that the options shown cannot carry it on, Continue as <Type>
 * and Start Over.
 */
export function resumeQuestion(
  found: FoundSearch,
  change: Partial<SearchOptions>,
  now: SearchOptions,
): ResumeQuestion {
  const differ =
    Object.keys(change).length > 0 ? changeText(shownOf(change, now)) : found.differ.join(', ');
  return {
    title: RESUME_TITLE,
    text: `${foundText(found)} The Solver tab’s options are set for another search (${differ}), so Continue can’t carry it on as they are.\n\nContinue as ${TYPE_NAME[found.type]} carries it on from where it is and sets the options to match it.\n\nStart Over throws it away and searches again from the first move with the options as they are now. This can’t be undone.`,
    details: foundDetails(found),
  };
}

/** A button of the questions (shell/dialog.ts's DialogButton, kept apart from the DOM for the unit tests). */
export interface ResumeButton {
  key: 'cancel' | 'startOver' | 'continue';
  label: string;
  kind?: 'pri' | 'danger';
  default?: boolean;
  tip?: string;
}

/** Start Over: the saved search thrown away (never the default). */
function startOverButton(tip: string): ResumeButton {
  return { key: 'startOver', label: 'Start Over', kind: 'danger', tip };
}

/** The question's buttons: Cancel, Start Over (never the default), and Continue as <Type>, the default. */
export function resumeButtons(type: SearchKind): ResumeButton[] {
  return [
    { key: 'cancel', label: 'Cancel', tip: 'Leave the solve paused' },
    startOverButton(
      'Throw the saved search away and search from the first move with the options as they are; this can’t be undone',
    ),
    {
      key: 'continue',
      label: `Continue as ${TYPE_NAME[type]}`,
      kind: 'pri',
      default: true,
      tip: 'Carry the saved search on from where it is, with the Solver tab’s options set to match it',
    },
  ];
}

/**
 * The flash once the saved search is carried on: the boxes set to match
 * it, or, with none to set, that it goes on as it was made.
 */
export function matchedFlash(change: Partial<SearchOptions>, type: SearchKind): string {
  return Object.keys(change).length > 0
    ? `Solver tab’s options set to match the saved search: ${changeText(change)}`
    : `Carrying on the saved search as ${TYPE_NAME[type]}`;
}

/**
 * Solve's warning on a sliding problem that is not paused while the cache
 * holds saved searches of it (solve.searchFolders: a copy of the puzzle
 * saved before the solve was paused, a solve undone): Solve throws them
 * away; the copy saved with the solve paused carries them on. Its title,
 * text, and the disk and folders behind the Details fold.
 */
export function dropSavedText(bytes: number | null, folders: readonly string[]): ResumeQuestion {
  const disk = diskText(bytes, folders);
  return {
    title: RESUME_TITLE,
    text: 'A saved search of this problem was found in the cache folder, but this copy of the puzzle holds no paused solve to carry it on: Solve would throw it away.\n\nTo keep it, press Cancel and open the copy saved with the solve paused (or its crash recovery copy), then Continue there.\n\nStart Over throws it away and searches from the first move. This can’t be undone.',
    details: disk,
  };
}

/** The warning's buttons: Cancel, the default, and Start Over. */
export function dropSavedButtons(): ResumeButton[] {
  return [
    {
      key: 'cancel',
      label: 'Cancel',
      kind: 'pri',
      default: true,
      tip: 'Solve nothing: the saved search stays in the cache folder',
    },
    startOverButton(
      'Throw the saved search away and search from the first move; this can’t be undone',
    ),
  ];
}
