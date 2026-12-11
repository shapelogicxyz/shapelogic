// SPDX-License-Identifier: GPL-3.0-or-later
//
// The note beside each problem in the Solver's problems list: its solve
// under way (or being paused, aborted, or saved to carry on, or waiting to
// pause at the end of its move) or paused, else what a finished solve found (a sliding or
// stacking puzzle's fewest moves, or no solution, said to be optimized when
// a sliding solve held its stops to a grid; the other puzzles' assemblies,
// or disassemblies when the problem takes them apart), its
// count as short as it goes (12k, 15m). And whether the solver's note of
// a finished run (its message box) tells of trouble. Platform-free (no
// DOM), so the unit tests drive it.

import type { ProblemSummary, SolveState } from '../../engine/api.generated.ts';
import { isActive } from '../state/solves.ts';
import { SWITCH_TAG } from './long-search.ts';
import { PENDING_TAG } from './move-end-text.ts';
import type { Family } from './settings.ts';

/**
 * A count at its shortest: as it is below a thousand, else its first group
 * of digits and the group's letter: 12,200 is 12k, 15,111,111 is 15m, then
 * b and t, and x past the trillions.
 */
export function compactCount(n: number): string {
  let lead = Math.max(0, Math.trunc(n));
  let groups = 0;
  while (lead >= 1000) {
    lead = Math.floor(lead / 1000);
    groups++;
  }
  return groups === 0 ? String(lead) : `${String(lead)}${['k', 'm', 'b', 't'][groups - 1] ?? 'x'}`;
}

/** What a finished solve's reads found: its mode, and a sliding or stacking one's moves. */
export interface FinishedSolve {
  /** Whether the problem takes its assemblies apart (Find Solutions on sliding and stacking). */
  disassemble: boolean;
  /** The moves of a sliding or stacking problem's solution; null when it has none. */
  moves: number | null;
}

/** A note of the problems list; its kind is its style. */
export interface ProblemNote {
  kind: 'solving' | 'paused' | 'found' | 'none';
  text: string;
}

/**
 * The note beside a problem. `found` is null until its finished solve has
 * been read; `pausedSearch` is a stacking problem's saved search (its
 * started solve, which the snapshot's state does not show); `stop` is what
 * a run under way was asked to stop for (its progress's stopKind, or
 * `abort` from the user's Abort until it is shown, the run paused for a
 * save meanwhile too), or `save`: paused by a save that carries it on (the
 * crash recovery copy), or `wait`: a pause waits for the end of the sliding
 * move under way (solve.pauseAtLevelEnd), or `switch`: the long search's
 * switch waits for it (long-search.ts). `startsOver`: the paused solve's
 * search progress is gone (solve.status's continueStartsOver), so it is
 * paused no more.
 */
export function problemNote(
  state: SolveState,
  p: Pick<ProblemSummary, 'state' | 'assemblies' | 'solutions'> &
    Partial<Pick<ProblemSummary, 'slideGrid'>>,
  family: Family,
  found: FinishedSolve | null,
  pausedSearch = false,
  stop: 'pause' | 'abort' | 'save' | 'wait' | 'switch' | null = null,
  startsOver = false,
): ProblemNote {
  if ((stop === 'save' || stop === 'abort') && (isActive(state) || state === 'paused')) {
    return { kind: 'solving', text: stop === 'save' ? 'saving' : 'aborting' };
  }
  if (isActive(state)) {
    const text =
      stop === 'pause'
        ? 'pausing'
        : stop === 'abort'
          ? 'aborting'
          : stop === 'wait'
            ? PENDING_TAG
            : stop === 'switch'
              ? SWITCH_TAG
              : 'solving';
    return { kind: 'solving', text };
  }
  // paused in memory, or a started solve kept in the file, unless its
  // search progress is gone (deleted from the cache): no longer paused, Solve
  // starts over
  if (
    state === 'paused' ||
    (state === 'idle' && (pausedSearch || (family !== 'stacking' && p.state === 'solving')))
  ) {
    return startsOver ? { kind: 'none', text: '' } : { kind: 'paused', text: 'paused' };
  }
  if (p.state !== 'solved' || found === null || state === 'error') {
    return { kind: 'none', text: '' };
  }
  const count = (n: number, one: string, many: string): ProblemNote => ({
    kind: 'found',
    text: `${compactCount(n)} ${n === 1 ? one : many}`,
  });
  if (family !== 'brick' && found.disassemble) {
    // optimized paths (decision 0029): not proven the fewest, nor none
    const grid = (p.slideGrid ?? 0) > 0 ? ' (optimized)' : '';
    if (found.moves === null) {
      return { kind: 'found', text: `no solution${grid}` };
    }
    const n = count(found.moves, 'move', 'moves');
    return { kind: n.kind, text: n.text + grid };
  }
  const n = found.disassemble ? p.solutions : p.assemblies;
  if (n === null) {
    return { kind: 'none', text: '' };
  }
  return found.disassemble
    ? count(n, 'disassembly', 'disassemblies')
    : count(n, 'assembly', 'assemblies');
}

/**
 * The beginnings of the notes that are information, not trouble: a search's
 * end (`Every reachable …`, or how far a solution through the relaxed puzzle
 * may be from the fewest moves: `The search found …`), a pause (`Paused …`,
 * `Stopped before …`), and a paused search carried on by a switch (to newest
 * moves only, or as the relaxed puzzle: docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md):
 * the saved search deleted by the new search once it no longer needs it, or
 * being deleted (`The search that kept every level (…`, `The search that
 * kept only its newest 3 levels at each end (…` and `… is no longer needed
 * and is being deleted, but …`); the search the switch made aborted, the
 * paused search kept (`The search the switch made was aborted`).
 */
const INFORMATION = new RegExp(
  '^(?:' +
    [
      'Paused ',
      'Stopped before the search was complete',
      'Every ',
      'The search found ',
      'The search that kept (?:every level|only its newest \\d+ levels at each end) \\(',
      'The search that kept (?:every level|only its newest \\d+ levels at each end) is no longer needed and is being deleted, but ',
      'The search the switch made was aborted',
    ].join('|') +
    ')',
);

/**
 * A switch refused before the search it made was kept, the paused search
 * kept as it was and the note saying how to carry it on: for room for the
 * levels it writes again (`… have to be written again in …`), or because
 * the first level made found arrangements in its guard (`… a guard that
 * should hold none …`). Not one refused for want of a search it can take
 * up, which is trouble.
 */
const SWITCH_REFUSED =
  /^The paused search could not be switched\. .*(?:have to be written again in |a guard that should hold none)/s;

/**
 * Whether a solver's note tells of a search cut short or gone wrong (a
 * memory or disk limit, an error): its message box has View Logs. The
 * others (INFORMATION, SWITCH_REFUSED) tell of its end, a pause, or a
 * search carried on by a switch. A note that is the run's note
 * followed by the saved search's deletion is judged by the run's.
 */
export function noteIsTrouble(note: string): boolean {
  return !INFORMATION.test(note) && !SWITCH_REFUSED.test(note);
}
