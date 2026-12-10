// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words of File ▸ Save and Save As made while solves run
// (docs/PLAN_FINISHED/SLIDE-RESUME-PAUSE-PLAN.md, "Save during a solve"): a
// save never pauses a run, and each running problem is written from its
// save copy (document.save's `solving`, one SavedSolve each), so the flash
// after it and the status bar's tooltip say what the file holds of each
// solve: a sliding search as of its last finished move, an assembly solve
// as it stands (a brief save point) or as at its last save point (and why
// there was no brief one), a stacking search kept in the cache folder, or
// the problem as before Solve. Also whether Save asks an assembly run for
// a brief save point at all (`noBriefWhy`: the run's estimate,
// SolveProgress.savePointMs, known and under 3 minutes), the page's
// `briefSavePoint` parameter that lowers that bound for the e2e tests, and
// the run card's line while a save waits for a save point. DOM-free, for
// the unit tests; autosave.ts and shell/files.ts use it.

import type { SavedSolve, SolveProgress } from '../../engine/api.generated.ts';
import { counterText, durationText } from './performance.ts';
import type { Family } from './settings.ts';

/**
 * How long a save point may be expected to take for Save to ask an
 * assembly run for one, and how long Save waits for it once asked
 * (decided 10: about 3 minutes; the plan's kBriefSavePointMs). The
 * engine's SavedSolve.why judges by the same 3 minutes.
 */
export const BRIEF_SAVE_POINT_MS = 180_000;

/**
 * That bound from the page's address: its `briefSavePoint` parameter in
 * seconds (SHAPELOGIC_BRIEF_SAVE_POINT_SECONDS, which the main process
 * passes in for the e2e tests; 0 asks no save point), else
 * BRIEF_SAVE_POINT_MS. Lowered, the app judges "long" itself: the engine's
 * `why` keeps its own 3 minutes.
 */
export function briefSavePointParam(search: string): number {
  const v = new URLSearchParams(search).get('briefSavePoint');
  const s = v === null || v.trim() === '' ? Number.NaN : Number(v);
  return Number.isFinite(s) && s >= 0 ? s * 1000 : BRIEF_SAVE_POINT_MS;
}

/** Why the file holds no save point taken for the save (SavedSolve.why, never null). */
export type NoBriefWhy = NonNullable<SavedSolve['why']>;

/**
 * Why Save asks an assembly run for no brief save point, from its last
 * progress; null when it asks (the estimate known and under `boundMs`).
 */
export function noBriefWhy(
  p: Pick<SolveProgress, 'stage' | 'savePointMs'> | null,
  boundMs = BRIEF_SAVE_POINT_MS,
): NoBriefWhy | null {
  if (p !== null && (p.stage === 'prepare' || p.stage === 'reduce')) {
    return 'preparing';
  }
  const ms = p?.savePointMs ?? null;
  if (ms === null) {
    return 'unknown';
  }
  return ms < boundMs ? null : 'long';
}

/** A problem as the lists name it (the engine's subjectOf): Problem “Board 1”, or Problem P1. */
export function problemSubject(name: string, label: string): string {
  return name === '' ? `Problem ${label}` : `Problem “${name}”`;
}

/** What the words of a save need besides document.save's answer. */
export interface SaveTextContext {
  /** The document's puzzle type. */
  family: Family;
  /**
   * The problems whose run was an assembly run, whatever the puzzle type
   * (autosave.ts's FileSaved.assembly: a sliding puzzle's Assemble Only
   * run is one): their copy is as of a save point, and a copy without the
   * solve is saved again in a minute or so. A brick puzzle's runs are
   * assembly runs whether named or not.
   */
  assembly?: ReadonlySet<string>;
  /** A problem's subject (`problemSubject`), by its id. */
  subjectOf(problem: string): string;
  /**
   * The app's own reason an assembly run's copy is of no brief save point,
   * where it has one: it judged the run (`noBriefWhy`) and asked none, or
   * waited past the bound (overran). It wins over the engine's `why`,
   * which judges by its own 3 minutes and as the copy was taken.
   */
  why?: ReadonlyMap<string, NoBriefWhy>;
  /** The bound the app judged by (`briefSavePointParam`). */
  boundMs?: number;
}

/** "1,204". */
const n = (x: number): string => x.toLocaleString('en-US');

const solutionsText = (x: number): string => `${n(x)} ${x === 1 ? 'solution' : 'solutions'}`;

/** How long ago what the file holds of a solve stood: "a moment", "42 s", "3 min", in whole minutes above ten. */
function agoText(ms: number): string {
  if (ms < 1000) {
    return 'a moment ago';
  }
  if (ms >= 10 * 60_000) {
    return `${durationText(Math.round(ms / 60_000) * 60_000)} ago`;
  }
  return `${counterText(ms)} ago`;
}

/** A bound as the reasons say it: "3 minutes", "20 seconds". */
function boundText(ms: number): string {
  if (ms >= 60_000 && ms % 60_000 === 0) {
    const m = ms / 60_000;
    return `${n(m)} ${m === 1 ? 'minute' : 'minutes'}`;
  }
  const s = Math.round(ms / 1000);
  return `${n(s)} ${s === 1 ? 'second' : 'seconds'}`;
}

/** Why there was no brief save point, as the parenthesis after an assembly run's line says it. */
export function whyText(why: NoBriefWhy, boundMs = BRIEF_SAVE_POINT_MS): string {
  const bound = boundText(boundMs);
  switch (why) {
    case 'long':
      return `a save point now would take longer than ${bound}: a take-apart is still running`;
    case 'overran':
      return `it took longer than ${bound} to reach`;
    case 'unknown':
      return 'how long a save point would take is not known yet';
    case 'preparing':
      return 'it is still preparing its search';
  }
}

/** Whether a problem's run was an assembly run (SaveTextContext.assembly). */
function assemblyRun(problem: string, c: SaveTextContext): boolean {
  return c.family === 'brick' || c.assembly?.has(problem) === true;
}

/** The reason of a copy, in parentheses with a space before it; '' where there is none. */
function reasonOf(s: SavedSolve, c: SaveTextContext): string {
  if (!assemblyRun(s.problem, c) || (s.kind !== 'savePoint' && s.kind !== 'left')) {
    return '';
  }
  const why = c.why?.get(s.problem) ?? s.why;
  return why === null ? '' : ` (${whyText(why, c.boundMs)})`;
}

/** What the file holds of a sliding search under way, from "the file holds it". */
function moveHolds(s: SavedSolve): string {
  const so = `with ${solutionsText(s.solutions)} so far`;
  if (s.move === null) {
    return `as it stood when this run carried it on, ${so} (the run is still taking its saved search up)`;
  }
  if (s.move === 0) {
    return `as it stands, ${so}, its search not through its first move yet`;
  }
  return `as of move ${n(s.move)}, its last finished move, ${so}`;
}

const CARRIED = 'Opening the file later carries the saved search on from wherever it has got to.';

/**
 * What a save that left solves out (`left`) says to do: save again, when.
 * A sliding search is in a save once its search has begun; an assembly
 * run (a sliding puzzle's Assemble Only run too) once it has a save point,
 * which a save asks for.
 */
function againText(left: readonly SavedSolve[], c: SaveTextContext): string {
  const searches = left.filter((s) => c.family === 'sliding' && !assemblyRun(s.problem, c));
  if (searches.length === 0) {
    return 'Save again in a minute or so to include it.';
  }
  return searches.length === left.length
    ? 'Save again once its search has begun to include it.'
    : 'Save again in a minute or so, and once each search has begun, to include them.';
}

/** The words of one running problem saved, alone in the save. */
function oneLine(s: SavedSolve, c: SaveTextContext): string {
  const goes = 'Saved. The solve goes on:';
  switch (s.kind) {
    case 'move':
      return `${goes} the file holds it ${moveHolds(s)}. ${CARRIED}`;
    case 'now':
      return `${goes} the file holds it as it stands now (${solutionsText(s.solutions)}).`;
    case 'savePoint':
      return `${goes} the file holds it as it stood ${agoText(s.ageMs)} (${solutionsText(s.solutions)}); what it has found since goes into the next save${reasonOf(s, c)}.`;
    case 'beforeRun':
      return `${goes} its search is kept in the cache folder, and the file carries it on from there.`;
    case 'left':
      return `Saved, without the solve of ${c.subjectOf(s.problem)}: it goes on, and the file holds the problem as it was before Solve${reasonOf(s, c)}. ${againText([s], c)}`;
  }
}

/** The line of one running problem among several: its subject, then what the file holds. */
function listLine(s: SavedSolve, c: SaveTextContext): string {
  const who = c.subjectOf(s.problem);
  switch (s.kind) {
    case 'move':
      return `${who}: the file holds it ${moveHolds(s)}.`;
    case 'now':
      return `${who}: the file holds it as it stands now (${solutionsText(s.solutions)}).`;
    case 'savePoint':
      return `${who}: the file holds it as it stood ${agoText(s.ageMs)} (${solutionsText(s.solutions)})${reasonOf(s, c)}.`;
    case 'beforeRun':
      return `${who}: its search is kept in the cache folder, and the file carries it on from there.`;
    case 'left':
      return `${who}: not in the file, which holds the problem as it was before Solve${reasonOf(s, c)}.`;
  }
}

/** The most problems a save's words name one by one; the rest are "and N more". */
export const LINES_SHOWN = 3;

/**
 * What a save made while solves ran says, one line each (the flash joins
 * them, the status bar's tooltip shows them as lines): for one problem its
 * sentence, for several a heading and a line each, at most LINES_SHOWN,
 * then "and N more". Empty when no solve ran (the plain "Saved" then).
 */
export function savedLines(solving: readonly SavedSolve[], c: SaveTextContext): string[] {
  const [first] = solving;
  if (first === undefined) {
    return [];
  }
  if (solving.length === 1) {
    return [oneLine(first, c)];
  }
  const shown = solving.slice(0, LINES_SHOWN).map((s) => listLine(s, c));
  const more = solving.length - shown.length;
  const out = ['Saved. The solves go on, and the file holds each as follows.', ...shown];
  if (more > 0) {
    out.push(`and ${n(more)} more.`);
  }
  const left = solving.filter((s) => s.kind === 'left');
  if (left.length > 0) {
    out.push(againText(left, c));
  }
  return out;
}

/**
 * A wait as the run card's line says it, an estimate: "a few seconds at
 * most", else "at most about" it rounded up in steps of 5 s, whole
 * minutes from one, steps of 5 minutes from ten.
 */
export function atMostText(ms: number): string {
  if (ms <= 5000) {
    return 'a few seconds at most';
  }
  return `at most about ${aboutText(ms)}`;
}

// a wait over 5 s rounded up, for atMostText
function aboutText(ms: number): string {
  if (ms < 60_000) {
    return `${String(Math.min(60, Math.ceil(ms / 5000) * 5))} s`;
  }
  if (ms < 10 * 60_000) {
    return `${String(Math.ceil(ms / 60_000))} min`;
  }
  return durationText(Math.ceil(ms / 300_000) * 300_000);
}

/**
 * The run card's line while an assembly run goes to the save point a save
 * asked for (never "paused": the run is carried on there at once): the
 * take-aparts handed over finishing, as long as its progress estimates
 * (savePointMs; null: not known). `saving`: a save waits for it; false
 * once every save that asked has written its file without it (it took
 * longer than the bound), the run still carried on at the save point.
 */
export function savePointLine(savePointMs: number | null, saving: boolean): string {
  const left =
    savePointMs === null
      ? ' (take-aparts finishing)'
      : savePointMs <= 0
        ? ''
        : ` (take-aparts finishing, ${atMostText(savePointMs)})`;
  return saving
    ? `Saving: stopping the solve at a save point${left}…`
    : `Stopping the solve at a save point${left}, then carrying it on…`;
}
