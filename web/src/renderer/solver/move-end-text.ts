// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words of the question Pause, closing a window, quitting and closing
// the puzzle for another (New, Open, Import) ask while a solve runs
// (docs/PLAN_FINISHED/SLIDE-RESUME-PAUSE-PLAN.md, "The Pause question" and
// "The close and quit question"): whether to ask at all (`askWhen`: Pause
// skips a move losing a minute or less, the closes always ask), the default (`defaultChoice`: at the end of the move, unless
// waiting would take far longer than the work it saves), the full
// question's title, text and buttons per verb, the short form close and
// quit ask when nothing or almost nothing would be lost, the question
// asked while a pause waits, the waiting line, the flash once the run has
// paused at the move's end, and the stopping line by the move's phase.
// Everything is read from SolveProgress (slideMove, slideCanWait,
// slidePhase), never worked out here; the engine says "level", these
// words say "move". DOM-free, for the unit tests; move-end-question.ts
// asks it. A pause that keeps the move's work (slideMove.kept,
// SLIDE-PAUSE-KEEP-WORK-PLAN group D) loses only its flush's seconds, so
// Pause asks nothing then, and the words say the work is kept.

import type { SolveProgress } from '../../engine/api.generated.ts';
import { bytesText } from './offload-offer.ts';
import { counterText, durationText } from './performance.ts';
import type { Family } from './settings.ts';

/**
 * What asks: the Pause button, a window's close, the app's quit, or the
 * puzzle closed for another in its window (`replace`: New, Open, Open
 * Recent, a file dropped, Import).
 */
export type MoveEndVerb = 'pause' | 'close' | 'quit' | 'replace';

/** The verbs that close: always asked while a solve runs (decided 15). */
export type CloseVerb = Exclude<MoveEndVerb, 'pause'>;

/** A sliding run's move under way (SolveProgress.slideMove). */
export type SlideMove = NonNullable<SolveProgress['slideMove']>;

/**
 * One running solve, as the question reads it: built by `moveEndSolve`
 * from the run's last progress, so that close can list several.
 */
export interface MoveEndSolve {
  /** The problem's id (the closes' solves, closeSolves; none in Pause's record). */
  problem?: string;
  /** The problem's name as the Solver lists it. */
  name: string;
  family: Family;
  /** slideMove: null on other grids, preparing, picking up, in a path's halves, between some phases. */
  move: SlideMove | null;
  /** slideCanWait: solve.pauseAtLevelEnd would be taken now. */
  canWait: boolean;
  /** slidePhase's part, which tells the visited wait (slideMove.cut says the rest). */
  phase: NonNullable<SolveProgress['slidePhase']>['part'] | null;
  /** searchDepth: the moves the search has made. */
  depth: number;
  solutions: number;
}

/** The fields of SolveProgress the question reads. */
export type MoveEndProgress = Pick<
  SolveProgress,
  'slideMove' | 'slideCanWait' | 'slidePhase' | 'searchDepth' | 'solutions'
>;

/**
 * One running solve's record from its last progress; with none told yet (a
 * run just launched) nothing of a move, no solutions.
 */
export function moveEndSolve(
  name: string,
  family: Family,
  p: MoveEndProgress | null,
): MoveEndSolve {
  return {
    name,
    family,
    move: p?.slideMove ?? null,
    canWait: p?.slideCanWait ?? false,
    phase: p?.slidePhase?.part ?? null,
    depth: p?.searchDepth ?? 0,
    solutions: p?.solutions ?? 0,
  };
}

/** A run under way as the close question lists it (`closeSolves`). */
export interface RunningSolve {
  /** The problem's id, kept in its record (a close that waits for the end of the move pauses it by it). */
  problem?: string;
  /** The problem's name as the Solver lists it. */
  name: string;
  /** An assembly run (a brick puzzle's, or a sliding puzzle's Assemble Only or Just Count run). */
  assembly: boolean;
  /** Its last progress (null before the first). */
  progress: MoveEndProgress | null;
}

/**
 * The solves the closes ask about, one per run under way: a sliding
 * puzzle's run that searches no starts is worded as the assembly solve it
 * is (a brick puzzle's), not as a search of moves.
 */
export function closeSolves(runs: readonly RunningSolve[], family: Family): MoveEndSolve[] {
  return runs.map((r) => ({
    ...moveEndSolve(r.name, r.assembly && family === 'sliding' ? 'brick' : family, r.progress),
    ...(r.problem === undefined ? {} : { problem: r.problem }),
  }));
}

/**
 * Where the move stands: its expansion (each part's, an earlier part's
 * merges and the goal's pass included: a pause there cuts it), the visited
 * wait (expanded, waiting for the merge into the arrangements already
 * seen: it cuts too, decided 13), its last merge (a pause lets it finish),
 * or between two moves (nothing to lose).
 */
export type MovePhase = 'expansion' | 'visited' | 'lastMerge' | 'between';

/** The phase from slideMove (cut and part are the truth, never slidePhase alone). */
export function movePhase(m: SlideMove, phase: MoveEndSolve['phase']): MovePhase {
  if (m.made || m.part === 0) {
    return 'between';
  }
  if (!m.cut) {
    return 'lastMerge';
  }
  return phase === 'visited' ? 'visited' : 'expansion';
}

/** The work Pause skips the question for: a minute or less (decided 2); the page parameter pauseAskAfter replaces it. */
export const ASK_AFTER_MS = 60_000;

/**
 * The work Pause skips the question for, from the page's address: its
 * `pauseAskAfter` parameter in seconds (SHAPELOGIC_PAUSE_ASK_SECONDS, which
 * the main process passes in, for the e2e tests; 0 asks whatever would be
 * lost), else ASK_AFTER_MS.
 */
export function askAfterParam(search: string): number {
  const v = new URLSearchParams(search).get('pauseAskAfter');
  const s = v === null || v.trim() === '' ? Number.NaN : Number(v);
  return Number.isFinite(s) && s >= 0 ? s * 1000 : ASK_AFTER_MS;
}

/**
 * The pause at the end of the move this page last asked for or took back
 * (solve.pauseAtLevelEnd's `on`), with the progress the run had told when
 * the reply came: until a newer progress comes, which tells the engine's
 * own word (slidePauseAtEnd), the answer is the truth.
 */
export interface PauseWish {
  on: boolean;
  seen: SolveProgress | null;
}

/** Whether a pause waits for the end of the move: this page's last wish until a newer progress, then the progress's word. */
export function pauseWaits(progress: SolveProgress | null, wish?: PauseWish): boolean {
  if (wish?.seen === progress) {
    return wish.on;
  }
  return progress?.slidePauseAtEnd === true;
}

/**
 * What the Pause button does: pause at once (`now`: no question, as before
 * this plan), ask the Pause question (`ask`: askWhen says `full`), or, with
 * a pause waiting for the end of the move, ask the question for that
 * (`pending`). `s` is the run's record from its last progress (null before
 * the first).
 */
export function pauseStep(
  s: MoveEndSolve | null,
  waiting: boolean,
  askAfterMs = ASK_AFTER_MS,
): 'now' | 'ask' | 'pending' {
  if (s === null) {
    return 'now';
  }
  if (waiting) {
    return 'pending';
  }
  return askWhen('pause', [s], askAfterMs) === 'full' ? 'ask' : 'now';
}

/**
 * The default flips to Now when the time left is at least so many times
 * the work it saves (decided 1): 4 from the move's progress or a phase's,
 * 8 from the moves' growth, the roughest. Kept from step 1.3's check, the
 * estimate then 0.79 to 1.01 of the true time left at a move's midpoint
 * (`progress`), 0.90 to 0.98 (`growth`).
 */
export const FLIP_RATIO: Readonly<Record<'progress' | 'phase' | 'growth', number>> = {
  progress: 4,
  phase: 4,
  growth: 8,
};

/** A sliding move that loses more than `askAfterMs` and can wait for its end: the one worth the full question. */
export function worthWaiting(s: MoveEndSolve, askAfterMs = ASK_AFTER_MS): boolean {
  return (
    s.family === 'sliding' &&
    s.canWait &&
    s.move !== null &&
    s.move.cut &&
    s.move.lostMs > askAfterMs
  );
}

/**
 * Which question to ask: `full` (Now, at the End of the Move, Cancel),
 * `short` (close and quit only: Close or Quit, and Cancel) or `none`.
 * Pause asks only for a sliding move losing more than a minute that can
 * wait (decided 2); close and quit always ask while any solve runs
 * (decided 15): the full question when some move is so, else the short
 * form. `none` for close and quit only with no solve running.
 */
export function askWhen(
  verb: MoveEndVerb,
  solves: readonly MoveEndSolve[],
  askAfterMs = ASK_AFTER_MS,
): 'full' | 'short' | 'none' {
  if (solves.some((s) => worthWaiting(s, askAfterMs))) {
    return 'full';
  }
  return verb === 'pause' || solves.length === 0 ? 'none' : 'short';
}

/** What a button answers. */
export type MoveEndChoice = 'now' | 'atEnd' | 'cancel' | 'keepWaiting' | 'takeBack';

/**
 * The full question's default: at the end of the move, unless the time
 * left is far longer than the work it saves (FLIP_RATIO), judged on the
 * move that would lose the most; unknown left keeps it at the end.
 */
export function defaultChoice(
  solves: readonly MoveEndSolve[],
  askAfterMs = ASK_AFTER_MS,
): 'now' | 'atEnd' {
  const m = biggest(solves, askAfterMs)?.move;
  if (m?.leftMs == null || m.leftFrom === null) {
    return 'atEnd';
  }
  return m.leftMs >= FLIP_RATIO[m.leftFrom] * m.lostMs ? 'now' : 'atEnd';
}

/** The move worth waiting for that would lose the most. */
function biggest(solves: readonly MoveEndSolve[], askAfterMs: number): MoveEndSolve | undefined {
  let best: MoveEndSolve | undefined;
  for (const s of solves) {
    if (worthWaiting(s, askAfterMs) && (best?.move?.lostMs ?? -1) < (s.move?.lostMs ?? 0)) {
      best = s;
    }
  }
  return best;
}

/**
 * A time as the question says it: as counterText rounds it, never under a
 * second, and in whole minutes above ten (step 1.3: "about", never a range
 * or seconds the estimate cannot promise).
 */
export function timeText(ms: number): string {
  if (ms >= 10 * 60_000) {
    return durationText(Math.round(ms / 60_000) * 60_000);
  }
  return counterText(Math.max(ms, 1000));
}

/** "1,234". */
const n = (x: number): string => x.toLocaleString('en-US');

/**
 * How long the move has left, as a sentence after "The search is on move
 * N…": by what the estimate was worked out from and the move's phase.
 */
export function leftSentence(m: SlideMove, phase: MovePhase): string {
  if (m.leftMs === null || m.leftFrom === null) {
    return 'How long it has left is not known yet.';
  }
  const left = `About ${timeText(m.leftMs)} of it is left`;
  switch (m.leftFrom) {
    case 'progress':
      return `${left}, from how far it has got through the move.`;
    case 'growth':
      return `${left}, judged from how the moves’ times grow.`;
    case 'phase':
      if (phase === 'visited') {
        return `${left}: its merge into the arrangements already seen, then its last merge.`;
      }
      return phase === 'lastMerge'
        ? `${left}: its last merge, from how far that has got.`
        : `${left}, from how far the part under way has got.`;
  }
}

/** "move 179", with the part under way of a move made in parts. */
function moveName(m: SlideMove): string {
  return m.parts > 1
    ? `move ${n(m.level)} (part ${n(m.part)} of ${n(m.parts)}, the disk being short)`
    : `move ${n(m.level)}`;
}

/** "the 178 moves before it are kept", or nothing on the first move. */
function keptBefore(level: number, before = 'it'): string {
  if (level <= 1) {
    return '';
  }
  return level === 2
    ? `; the move before ${before} is kept`
    : `; the ${n(level - 1)} moves before ${before} are kept`;
}

/**
 * What a pause now does to a move it cuts and keeps the work of
 * (slideMove.kept), after "Pause Now pauses at once": in the visited wait
 * its expansion is kept and the merge into the arrangements already seen
 * done again; else its work so far is saved for Continue.
 */
export function keptNow(m: SlideMove, phase: MovePhase, of = ''): string {
  return phase === 'visited'
    ? `, keeping move ${n(m.level)}’s expansion${of} for Continue; its merge into the arrangements already seen (about ${timeText(m.lostMs)}) is done again then`
    : `, saving move ${n(m.level)}’s work so far${of}${keptSize(m)} for Continue, which goes on with it`;
}

/** ", 23 GB,": what a kept move's work takes on the disk, or nothing where none is kept. */
function keptSize(m: SlideMove): string {
  return m.kept === null ? '' : `, ${bytesText(m.kept.bytes)},`;
}

/** A button of the question (dialog.ts's DialogButton, with the answer as its key). */
export interface MoveEndButton {
  key: MoveEndChoice;
  label: string;
  kind?: 'pri' | 'danger';
  default?: boolean;
  tip: string;
}

/** A question: its title, its paragraphs (plain text) and its buttons, left to right. */
export interface MoveEndQuestion {
  title: string;
  paragraphs: string[];
  buttons: MoveEndButton[];
}

const VERB: Record<
  MoveEndVerb,
  { now: string; atEnd: string; plain: string; does: string; title: string; ing: string }
> = {
  pause: {
    now: 'Pause Now',
    atEnd: 'Pause at End of Move',
    plain: 'Pause',
    does: 'pauses',
    title: 'Pause',
    ing: 'Pausing',
  },
  close: {
    now: 'Close Now',
    atEnd: 'Close at End of Move',
    plain: 'Close',
    does: 'closes',
    title: 'Close',
    ing: 'Closing',
  },
  quit: {
    now: 'Quit Now',
    atEnd: 'Quit at End of Move',
    plain: 'Quit',
    does: 'quits',
    title: 'Quit',
    ing: 'Quitting',
  },
  replace: {
    now: 'Close Now',
    atEnd: 'Close at End of Move',
    plain: 'Close',
    does: 'closes the puzzle',
    title: 'Close the Puzzle',
    ing: 'Closing the puzzle',
  },
};

/** What the verb does once the moves have ended: "pauses it and saves it" and, for close and quit, closes the window. */
function afterEnd(verb: MoveEndVerb, it: string, saved: string): string {
  const pauses = `pauses ${it}, saves ${saved}`;
  switch (verb) {
    case 'pause':
      return `pauses and saves ${saved}`;
    case 'close':
      return `${pauses} and closes the window by itself`;
    case 'quit':
      return `${pauses} and closes the window by itself, to finish the quit`;
    case 'replace':
      return `${pauses} and then closes this puzzle`;
  }
}

/** The line of a sliding move worth waiting for: on which move, how long it ran, how long it has left. */
function moveLine(s: MoveEndSolve, m: SlideMove, verb: MoveEndVerb, alone: boolean): string {
  const who = verb === 'pause' && alone ? 'The search is on' : `${s.name} is solving, on`;
  return `${who} ${moveName(m)}, which has run for ${timeText(m.runningMs)}. ${leftSentence(m, movePhase(m, s.phase))}`;
}

/**
 * The full question: Now or at the End of the Move, for Pause (one solve)
 * or close and quit (one line per solve; the others in the short form's
 * words). Asked where askWhen says `full`.
 */
export function fullQuestion(
  verb: MoveEndVerb,
  solves: readonly MoveEndSolve[],
  askAfterMs = ASK_AFTER_MS,
): MoveEndQuestion {
  const v = VERB[verb];
  const long = solves.filter((s) => worthWaiting(s, askAfterMs));
  const several = long.length > 1;
  const alone = solves.length === 1;
  const lines = solves.map((s) =>
    s.move !== null && worthWaiting(s, askAfterMs)
      ? moveLine(s, s.move, verb, alone)
      : `${solveLine(s)} ${closingDoes(s, verb)}`,
  );
  const def = defaultChoice(solves, askAfterMs);
  const paragraphs = alone ? lines : [lines.join(' ')];
  if (verb !== 'pause' && solves.some((s) => s.family === 'brick')) {
    paragraphs.push(saveAdvice(solves));
  }
  if (def === 'now') {
    paragraphs.push('Waiting would take far longer than the work it saves.');
  }
  const first = long[0];
  const others = long.length < solves.length ? 'pauses the other solves at once, ' : '';
  if (first?.move != null && !several) {
    const m = first.move;
    const of = alone ? '' : ` of ${first.name}`;
    const after = alone
      ? afterEnd(verb, verb === 'pause' ? 'it' : 'the solve', 'it')
      : afterEnd(verb, 'that solve too', 'them');
    const goesOn =
      verb === 'pause'
        ? `: Continue goes on from move ${n(m.level + 1)}, with nothing searched again. The search goes on meanwhile; press Pause again to pause at once or to keep searching.`
        : '.';
    paragraphs.push(
      `${v.atEnd} ${others}waits until move ${n(m.level)}${of} is done, then ${after}${goesOn}`,
    );
    paragraphs.push(
      m.kept === null
        ? `${v.now} ${v.does} at once. The ${timeText(m.lostMs)} of work on move ${n(m.level)}${of} is thrown away and searched again at Continue${keptBefore(m.level)}.`
        : `${v.now} ${v.does} at once${keptNow(m, movePhase(m, first.phase), of)}${keptBefore(m.level)}.`,
    );
  } else {
    const named = long.map((s) => `move ${n(s.move?.level ?? 0)} of ${s.name}`);
    const after = afterEnd(verb, others === '' ? 'each solve' : 'those solves too', 'them');
    paragraphs.push(
      `${v.atEnd} ${others}waits until each of these moves is done (${listText(named)}), then ${after}.`,
    );
    paragraphs.push(`${v.now} ${v.does} at once. ${severalNow(long)}`);
  }
  return {
    title: `${v.title} Now or at the End of the Move?`,
    paragraphs,
    buttons: [
      { key: 'cancel', label: 'Cancel', tip: cancelTip(verb) },
      {
        key: 'now',
        label: v.now,
        kind: 'danger',
        default: def === 'now',
        tip: nowTip(v.plain, long),
      },
      {
        key: 'atEnd',
        label: v.atEnd,
        ...(def === 'atEnd' ? { kind: 'pri' as const, default: true } : {}),
        tip: `Wait until the move is done, then ${verb === 'pause' ? 'pause' : 'pause and close'}, with nothing searched again`,
      },
    ],
  };
}

/**
 * What Now does to the moves of several solves worth waiting for, by what
 * each pause keeps and where its move is (Audit D's M10): the work thrown
 * away, the merges into the arrangements already seen done again (their
 * expansions kept), and the work so far saved for Continue.
 */
function severalNow(long: readonly MoveEndSolve[]): string {
  const name = (s: MoveEndSolve): string => `move ${n(s.move?.level ?? 0)} of ${s.name}`;
  const lost: string[] = [];
  const merges: string[] = [];
  const saved: string[] = [];
  for (const s of long) {
    const m = s.move;
    if (m === null) {
      continue;
    }
    if (m.kept === null) {
      lost.push(`${timeText(m.lostMs)} on ${name(s)}`);
    } else if (movePhase(m, s.phase) === 'visited') {
      merges.push(`about ${timeText(m.lostMs)} on ${name(s)}`);
    } else {
      saved.push(`${name(s)} (${bytesText(m.kept.bytes)})`);
    }
  }
  const said: string[] = [];
  if (lost.length > 0) {
    said.push(
      `The work on ${lost.length === 1 ? 'that move' : 'those moves'} (${listText(lost)}) is thrown away and done again at Continue`,
    );
  }
  if (merges.length > 0) {
    said.push(
      `${said.length === 0 ? 'The' : 'the'} expansion${merges.length === 1 ? ' of that move is' : 's of those moves are'} kept, ${merges.length === 1 ? 'its' : 'their'} merge into the arrangements already seen done again at Continue (${listText(merges)})`,
    );
  }
  if (saved.length > 0) {
    said.push(
      `${said.length === 0 ? 'The' : 'the'} work so far of ${listText(saved)} is saved for Continue, which goes on with it`,
    );
  }
  return `${said.join('; ')}; the moves before them are kept.`;
}

/** Now's tip: what it does to the moves under way of the solves worth waiting for. */
function nowTip(plain: string, long: readonly MoveEndSolve[]): string {
  const kept = long.filter((s) => s.move?.kept != null);
  if (long.length === 0 || kept.length < long.length) {
    return `${plain} at once, throwing away the work on the move under way`;
  }
  const visited = kept.filter((s) => s.move !== null && movePhase(s.move, s.phase) === 'visited');
  if (visited.length === kept.length) {
    return `${plain} at once, keeping the expansion of the move under way; its merge into the arrangements already seen is done again`;
  }
  return visited.length === 0
    ? `${plain} at once, saving the work so far of the move${kept.length === 1 ? '' : 's'} under way for Continue`
    : `${plain} at once, saving the work so far of the moves under way for Continue; a merge into the arrangements already seen is done again`;
}

/** "a, b and c". */
function listText(items: readonly string[]): string {
  return items.length <= 1
    ? (items[0] ?? '')
    : `${items.slice(0, -1).join(', ')} and ${items.at(-1) ?? ''}`;
}

function cancelTip(verb: MoveEndVerb): string {
  switch (verb) {
    case 'pause':
      return 'Keep searching, with no pause';
    case 'replace':
      return 'Keep this puzzle open; the solve goes on';
    default:
      return 'Keep the window open; the solve goes on';
  }
}

/** "Problem 1 is solving (1,204 solutions so far).", "Problem 3 is solving, on move 12." */
function solveLine(s: MoveEndSolve): string {
  if (s.family === 'brick') {
    return `${s.name} is solving (${n(s.solutions)} ${s.solutions === 1 ? 'solution' : 'solutions'} so far).`;
  }
  if (s.family === 'sliding' && s.move !== null) {
    return `${s.name} is solving, on move ${n(s.move.level)}.`;
  }
  return `${s.name} is solving.`;
}

/**
 * What closing (quitting, closing the puzzle) does to a solve, by its kind,
 * in the short form's words: the engine's end (or the document's, when
 * another replaces it) pauses each run. An assembly run's position is then
 * the document's alone, kept only by a save (`saveAdvice`); a sliding
 * search keeps its finished moves in the cache folder, the move under way
 * cut; a stacking search saves itself there.
 */
export function closingDoes(s: MoveEndSolve, verb: MoveEndVerb = 'close'): string {
  const ing = VERB[verb].ing;
  if (s.family === 'brick') {
    return `${ing} pauses it where it stands.`;
  }
  if (s.family === 'stacking') {
    return `${ing} pauses it; its search is kept in the cache folder, and Continue carries it on from there when the file is opened again, while the folder is there.`;
  }
  const m = s.move;
  if (m === null) {
    return `${ing} pauses it; the moves it has made are kept in the cache folder.`;
  }
  const level = n(m.level);
  switch (movePhase(m, s.phase)) {
    case 'between':
      return `${ing} pauses it at the end of move ${level}, losing no work; the moves are kept in the cache folder.`;
    case 'lastMerge':
      return `${ing} pauses it once move ${level}’s last merge is done, losing no work; the moves are kept in the cache folder.`;
    default: {
      const wait = s.canWait ? '' : ' (this search cannot wait for the move’s end)';
      // (on move 1 nothing is kept, so the cache folder goes unsaid)
      const kept = m.level <= 1 ? '' : `${keptBefore(m.level)} in the cache folder`;
      if (m.kept !== null) {
        return movePhase(m, s.phase) === 'visited'
          ? `${ing} pauses it on move ${level}${wait}, keeping that move’s expansion; its merge into the arrangements already seen (about ${timeText(m.lostMs)}) is done again at Continue${kept}.`
          : `${ing} pauses it on move ${level}, keeping that move’s work so far${keptSize(m)} for Continue${kept}.`;
      }
      return `${ing} pauses it on move ${level}${wait}; the ${timeText(m.lostMs)} of work on that move is searched again at Continue${kept}.`;
    }
  }
}

/**
 * What saving (asked next) does for the solves listed: a Save after a close
 * pauses them first, so the file holds each where it stopped (an assembly
 * run's position is in no folder, and a save behind it would hold it only
 * as at its last save point: Audit S, finding 5); without it an assembly
 * run's work since the last save is lost. A stacking search needs no save:
 * its folder carries it on.
 */
function saveAdvice(listed: readonly MoveEndSolve[]): string {
  const bricks = listed.filter((s) => s.family === 'brick');
  const slides = listed.filter((s) => s.family === 'sliding');
  if (bricks.length === 0) {
    return slides.length === 0
      ? ''
      : `Save the puzzle (asked next) so that the file carries the ${slides.length > 1 ? 'searches' : 'search'} on.`;
  }
  const one = bricks.length + slides.length === 1;
  const it = one ? 'it' : 'them';
  const lost =
    bricks.length === listed.length
      ? one
        ? 'it has'
        : 'they have'
      : `${listText(bricks.map((s) => s.name))} ${bricks.length === 1 ? 'has' : 'have'}`;
  return `Save the puzzle (asked next) to keep ${it}: ${one ? 'it is' : 'they are'} paused first and saved where ${one ? 'it stops' : 'they stop'}, and Continue carries ${it} on when the file is opened again. Without saving, what ${lost} done since the last save is lost.`;
}

/**
 * The short form, for close and quit where askWhen says `short`: that a
 * solve is running and what closing does to it, Close (Quit) and Cancel,
 * the default.
 */
export function shortQuestion(verb: CloseVerb, solves: readonly MoveEndSolve[]): MoveEndQuestion {
  const v = VERB[verb];
  const several = solves.length > 1;
  const paragraphs = solves.map((s) => `${solveLine(s)} ${closingDoes(s, verb)}`);
  const advice = saveAdvice(solves);
  if (several && advice !== '') {
    paragraphs.push(advice);
  } else if (advice !== '') {
    paragraphs[0] = `${paragraphs[0] ?? ''} ${advice}`;
  }
  return {
    title: several ? 'Solves Are Running' : 'A Solve Is Running',
    paragraphs,
    buttons: [
      {
        key: 'now',
        label: v.plain,
        tip:
          verb === 'quit'
            ? 'Pause the solves and quit'
            : verb === 'replace'
              ? 'Pause the solves and close this puzzle'
              : 'Pause the solves and close this window',
      },
      { key: 'cancel', label: 'Cancel', kind: 'pri', default: true, tip: cancelTip(verb) },
    ],
  };
}

/** The question askWhen says to ask, or null (Pause: pause at once; the closes: no solve runs). */
export function moveEndQuestion(
  verb: MoveEndVerb,
  solves: readonly MoveEndSolve[],
  askAfterMs = ASK_AFTER_MS,
): MoveEndQuestion | null {
  const when = askWhen(verb, solves, askAfterMs);
  if (when === 'full') {
    return fullQuestion(verb, solves, askAfterMs);
  }
  return when === 'short' && verb !== 'pause' ? shortQuestion(verb, solves) : null;
}

/**
 * The first sentence of the question asked while something waits for the
 * end of the move (a pause, a close, the long search's switch): where the
 * move stands and how long it has left.
 */
export function pendingLeft(s: MoveEndSolve): string {
  const m = s.move;
  const level = m?.level ?? s.depth + 1;
  if (m === null) {
    return `The search is on move ${n(level)}.`;
  }
  const phase = movePhase(m, s.phase);
  if (phase === 'between') {
    return `Move ${n(level)} is done; the search stops at its end.`;
  }
  if (m.leftMs === null) {
    return `How long move ${n(level)} has left is not known yet.`;
  }
  return phase === 'lastMerge'
    ? `Move ${n(level)} is in its last merge: about ${timeText(m.leftMs)} of it is left.`
    : `About ${timeText(m.leftMs)} of move ${n(level)} is left.`;
}

/**
 * The question asked while a pause (or a close) waits for the end of the
 * move and the verb is asked again: Keep Waiting (the default), Now, or
 * take the wait back (Keep Searching; Don't Close, Don't Quit).
 */
export function pendingQuestion(verb: MoveEndVerb, s: MoveEndSolve): MoveEndQuestion {
  const v = VERB[verb];
  const m = s.move;
  const level = m?.level ?? s.depth + 1;
  const phase = m === null ? 'expansion' : movePhase(m, s.phase);
  const left = pendingLeft(s);
  const window =
    verb === 'pause'
      ? ''
      : verb === 'replace'
        ? ' and closes the puzzle'
        : ' and closes the window';
  const now = m?.cut
    ? m.kept !== null
      ? `${v.now} pauses at once${window}${keptNow(m, phase)}.`
      : `${v.now} pauses at once and throws away the ${timeText(m.lostMs)} of work on it${window}.`
    : phase === 'lastMerge'
      ? `${v.now} pauses as soon as that merge is done${window}; nothing is thrown away.`
      : `${v.now} pauses at once${window}; nothing is thrown away.`;
  const takeBack =
    verb === 'pause' ? 'Keep Searching' : verb === 'quit' ? 'Don’t Quit' : 'Don’t Close';
  const back =
    verb === 'pause'
      ? 'Keep Searching takes the pause back: the search goes on past the move’s end.'
      : `${takeBack} takes the ${verb === 'quit' ? 'quit' : 'close'} back: ${verb === 'replace' ? 'the puzzle stays open' : 'the window stays'} and the search goes on past the move’s end.`;
  return {
    title: `${v.plain} Waiting for the End of Move ${n(level)}`,
    paragraphs: [`${left} ${now} ${back}`],
    buttons: [
      {
        key: 'takeBack',
        label: takeBack,
        tip: 'Take the wait back: the search goes on past the move’s end',
      },
      { key: 'now', label: v.now, kind: 'danger', tip: `${v.plain} at once` },
      {
        key: 'keepWaiting',
        label: 'Keep Waiting',
        kind: 'pri',
        default: true,
        tip: `Go on waiting for the end of move ${n(level)}`,
      },
    ],
  };
}

/** The run card's tag while a pause waits. */
export const PENDING_TAG = 'solving, pausing at move end';

/** The Pause button's tip while a pause waits for the end of move `level`. */
export function pendingTip(level: number): string {
  return `A pause waits for the end of move ${n(level)}; press for the choices`;
}

/**
 * The waiting line (Activity, the status line; for close and quit the
 * window's banner): the move, the time left counted down and the time
 * into the move counted on `elapsedMs` after the progress was read. `of`
 * names the solve where a close waits for several ("when move 179 of
 * Problem 1 ends").
 */
export function waitingLine(
  verb: MoveEndVerb,
  s: MoveEndSolve,
  elapsedMs = 0,
  of?: string,
): string {
  const level = s.move?.level ?? s.depth + 1;
  const whose = of === undefined ? '' : ` of ${of}`;
  const head =
    verb === 'pause'
      ? `Pausing at the end of move ${n(level)}${whose}`
      : `${VERB[verb].ing} when move ${n(level)}${whose} ends`;
  return waitingTail(head, s, elapsedMs);
}

/**
 * A waiting line from its head ("Pausing at the end of move 179"): the
 * time left counted down and the time into the move counted on
 * `elapsedMs` after the progress was read (waitingLine; the long search's
 * switch, long-search.ts).
 */
export function waitingTail(head: string, s: MoveEndSolve, elapsedMs = 0): string {
  const m = s.move;
  if (m === null) {
    return `${head}.`;
  }
  if (m.made || m.part === 0) {
    return `${head}: the move is done, and the search stops at its end.`;
  }
  const into = `${timeText(m.runningMs + elapsedMs)} into the move`;
  if (m.leftMs === null) {
    return `${head} (${into}); how long it has left is not known yet.`;
  }
  const left = m.leftMs - elapsedMs;
  return left < 1000
    ? `${head} (${into}); it is taking longer than estimated.`
    : `${head}: about ${timeText(left)} left (${into})`;
}

/**
 * A line of the banner while a close (a quit, the puzzle's close) waits for
 * the end of the move (SLIDE-RESUME-PAUSE-PLAN step 5.2), one per solve it
 * waits for: the waiting line, or, once the move has ended and the search
 * saves itself before the run pauses (`stopping`; its depth is then the
 * move it stopped at the end of), that it is being saved.
 */
export function closeWaitLine(
  verb: CloseVerb,
  s: MoveEndSolve,
  elapsedMs: number,
  opts: { of?: string; stopping: boolean },
): string {
  if (!opts.stopping) {
    return waitingLine(verb, s, elapsedMs, opts.of);
  }
  const whose = opts.of === undefined ? '' : ` of ${opts.of}`;
  return `${VERB[verb].ing}: move ${n(s.depth)}${whose} is done, and the search is being saved.`;
}

/**
 * The banner's buttons while a close waits: Now (Close Now, Quit Now; danger)
 * and the close taken back (Don’t Close, Don’t Quit), as the question asked
 * again (pendingQuestion) has them.
 */
export function closeWaitButtons(verb: CloseVerb): MoveEndButton[] {
  const v = VERB[verb];
  const what = verb === 'replace' ? 'the puzzle' : 'the window';
  return [
    {
      key: 'now',
      label: v.now,
      kind: 'danger',
      tip: `${v.plain} at once, without waiting for the end of the move under way`,
    },
    {
      key: 'takeBack',
      label: verb === 'quit' ? 'Don’t Quit' : 'Don’t Close',
      tip: `Keep ${what} open: the search goes on past the move’s end`,
    },
  ];
}

/**
 * The flash when a close waiting for the end of the move is taken back by
 * the Pause button's Keep Searching (the search goes on past the move's
 * end, so the close would wait for ever).
 */
export function closeTakenBackFlash(verb: CloseVerb): string {
  const what =
    verb === 'quit' ? 'The quit is' : verb === 'replace' ? 'The puzzle’s close is' : 'The close is';
  return `${what} taken back: the search goes on past the move’s end`;
}

/**
 * The flash when the window is closed (or the app quit) while the puzzle's
 * close for New, Open or Import waits for the end of the move: the window
 * closes then in its place, and what was asked of the puzzle is dropped.
 */
export function windowInsteadFlash(verb: 'close' | 'quit'): string {
  return verb === 'quit'
    ? 'Quitting when the move ends, in place of closing the puzzle alone'
    : 'The window closes when the move ends, in place of the puzzle alone';
}

/** A sliding move a close's pause cut short (the words of a close given up name it). */
export interface CutMove {
  /** The solve's name, as the question named it. */
  name: string;
  /** The move cut. */
  level: number;
}

/**
 * The move a pause now would cut of a solve, from its last progress (in its
 * expansion or the visited wait, with work to lose), or null: not sliding,
 * between two moves, in its last merge, a pause that keeps the move's work
 * (slideMove.kept: Continue goes on with it), or no move told.
 */
export function cutMove(s: MoveEndSolve): CutMove | null {
  const m = s.move;
  if (s.family !== 'sliding' || m === null || m.lostMs <= 0 || m.kept !== null) {
    return null;
  }
  const phase = movePhase(m, s.phase);
  return phase === 'expansion' || phase === 'visited' ? { name: s.name, level: m.level } : null;
}

/**
 * What a close (a quit, the puzzle's close) given up after its pauses says
 * after why (its Save failed, or left something unsaved; Audit B's finding
 * 1): the window (the puzzle) stays open, the `goOn` solves it paused go on,
 * and a move its pauses cut stays cut, searched again. The solve is named
 * where several went on or were cut.
 */
export function closeGivenUpText(verb: CloseVerb, goOn: number, cut: readonly CutMove[]): string {
  const stays = verb === 'replace' ? 'The puzzle stays open' : 'The window stays open';
  const going = goOn === 0 ? '' : `, and the ${goOn === 1 ? 'solve goes' : 'solves go'} on`;
  if (cut.length === 0) {
    return `${stays}${going}.`;
  }
  const named = goOn > 1 || cut.length > 1;
  const moves = listText(cut.map((c) => `move ${n(c.level)}${named ? ` of ${c.name}` : ''}`));
  const was = cut.length === 1 ? 'was' : 'were';
  return `${stays}${going}; ${moves} ${was} cut short and ${cut.length === 1 ? 'is' : 'are'} searched again.`;
}

/** The flash of New, Open or Import asked while a close waits for the end of the move. */
export function closeWaitsFlash(verb: CloseVerb): string {
  const v = VERB[verb];
  return `${v.ing} at the end of the move: press ${v.now} or ${verb === 'quit' ? 'Don’t Quit' : 'Don’t Close'} first`;
}

/**
 * The flash once the run has paused at the end of the move: `depth` is the
 * run's last searchDepth (the move it paused at the end of), not the move
 * shown when the pause was asked.
 */
export function pausedFlash(depth: number): string {
  return `Paused at the end of move ${n(depth)}: nothing will be searched again`;
}

/**
 * The stopping line, by the phase of the move under way as the stop was
 * asked (its last slideMove; null where none was told: then the move is
 * not named): Pause cuts the move in its expansion and the visited wait,
 * saving its work so far for Continue where the pause keeps it (`kept`:
 * slideMove.kept's bytes, null where nothing of it is kept), else
 * searching it again; it lets its last merge finish; a save's pause
 * (`carryOn`: the crash recovery copy, File ▸ Save) does the same and
 * carries the search on; Abort keeps nothing.
 */
export function stopLine(
  kind: 'pause' | 'carryOn' | 'abort',
  phase: MovePhase | null,
  level: number,
  kept: number | null = null,
): string {
  const move = `move ${n(level)}`;
  if (kept !== null && kind !== 'abort' && (phase === 'expansion' || phase === 'visited')) {
    return kind === 'pause'
      ? `Pausing: saving ${move}’s work so far, ${bytesText(kept)}, for Continue.`
      : `Saving ${move}’s work so far, ${bytesText(kept)}; then the search is saved to disk and carries on with it.`;
  }
  if (kind === 'abort') {
    switch (phase) {
      case 'expansion':
      case 'visited':
        return `Aborting: ${move} is cut short; nothing is saved.`;
      case 'lastMerge':
        return `Aborting: finishing ${move}’s last merge; nothing is saved.`;
      default:
        return 'Aborting: waiting for the search to stop; nothing is saved.';
    }
  }
  if (kind === 'carryOn') {
    const on = 'then the search is saved to disk and carries on.';
    switch (phase) {
      case 'expansion':
      case 'visited':
        return `Move ${n(level)} is cut short (searched again as the search carries on); ${on}`;
      case 'lastMerge':
        return `Finishing ${move}’s last merge, which can’t be cut short; ${on}`;
      case 'between':
        return `At the end of ${move}; ${on}`;
      default:
        return `Waiting for the search to stop; ${on}`;
    }
  }
  const then = 'then the search is saved to disk for Continue.';
  switch (phase) {
    case 'expansion':
    case 'visited':
      return `Pausing: ${move} is cut short (searched again at Continue); ${then}`;
    case 'lastMerge':
      return `Pausing: finishing ${move}’s last merge, which can’t be cut short; ${then}`;
    case 'between':
      return `Pausing at the end of ${move}; ${then}`;
    default:
      return `Pausing: waiting for the search to stop; ${then}`;
  }
}

/**
 * The stopping line of a sliding run, from the progress that last told its
 * move (the run's newest when it tells one, else the solve record's
 * lastMove: slideMove is null while the search saves); null where neither
 * did. The move's work is said to be saved where that progress told it
 * kept (slideMove.kept) and the stop has not let it go (`stop`, the run's
 * slideStop: dropped, or writing with no move named, as when the disk
 * leaves it out).
 */
export function slideStopLine(
  kind: 'pause' | 'carryOn' | 'abort',
  last: Pick<SolveProgress, 'slideMove' | 'slidePhase'> | null,
  stop: SolveProgress['slideStop'] = null,
): string {
  const m = last?.slideMove ?? null;
  const letGo =
    stop !== null && (stop.dropped || ((stop.flushing || stop.saving) && stop.move === null));
  return stopLine(
    kind,
    m === null ? null : movePhase(m, last?.slidePhase?.part ?? null),
    m?.level ?? 0,
    letGo ? null : (m?.kept?.bytes ?? null),
  );
}
