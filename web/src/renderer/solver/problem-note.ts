// SPDX-License-Identifier: GPL-3.0-or-later
//
// The note beside each problem in the Solver's problems list: its solve
// under way (or being paused, aborted, or saved to carry on) or paused, else what a finished solve found (a sliding or
// stacking puzzle's fewest moves, or no solution, said to be optimized when
// a sliding solve held its stops to a grid; the other puzzles' assemblies,
// or disassemblies when the problem takes them apart), its
// count as short as it goes (12k, 15m). And whether the solver's note of
// a finished run (its message box) tells of trouble. Platform-free (no
// DOM), so the unit tests drive it.

import type { ProblemSummary, SolveState } from '../../engine/api.generated.ts';
import { isActive } from '../state/solves.ts';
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
 * crash recovery copy).
 */
export function problemNote(
  state: SolveState,
  p: Pick<ProblemSummary, 'state' | 'assemblies' | 'solutions'> &
    Partial<Pick<ProblemSummary, 'slideGrid'>>,
  family: Family,
  found: FinishedSolve | null,
  pausedSearch = false,
  stop: 'pause' | 'abort' | 'save' | null = null,
): ProblemNote {
  if ((stop === 'save' || stop === 'abort') && (isActive(state) || state === 'paused')) {
    return { kind: 'solving', text: stop === 'save' ? 'saving' : 'aborting' };
  }
  if (isActive(state)) {
    const text = stop === 'pause' ? 'pausing' : stop === 'abort' ? 'aborting' : 'solving';
    return { kind: 'solving', text };
  }
  // paused in memory, or a started solve kept in the file
  if (
    state === 'paused' ||
    (state === 'idle' && (pausedSearch || (family !== 'stacking' && p.state === 'solving')))
  ) {
    return { kind: 'paused', text: 'paused' };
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
 * end (`Every reachable …`, or how far a solution of Efficiency mode may be
 * from the fewest moves: `Efficiency mode found …`), a pause (`Paused …`,
 * `Stopped before …`), and a paused search that keeps every level carried
 * on in Efficiency mode (docs/SLIDE-RELAXED-SWITCH-PLAN.md): the saved
 * search deleted by the new search once it no longer needs it, or being
 * deleted (`The search that kept every level (…` and `… is no longer needed
 * and is being deleted, but …`); the search carried on aborted, the paused
 * search kept (`The search carried on in Efficiency mode was aborted`).
 */
const INFORMATION = new RegExp(
  '^(?:' +
    [
      'Paused ',
      'Stopped before the search was complete',
      'Every ',
      'Efficiency mode found ',
      'The search that kept every level \\(',
      'The search that kept every level is no longer needed and is being deleted, but ',
      'The search carried on in Efficiency mode was aborted',
    ].join('|') +
    ')',
);

/**
 * The switch to Efficiency mode refused before the search carried on was
 * kept, the paused search kept as it was and the note saying how to carry
 * it on: for room for the levels it writes again (`… have to be written
 * again in …`), or because the first level made found arrangements in its
 * guard (`… a guard that should hold none …`). Not one refused for want of
 * a search it can take up, which is trouble.
 */
const SWITCH_REFUSED =
  /^The paused search could not be carried on in Efficiency mode\. .*(?:have to be written again in |a guard that should hold none)/s;

/**
 * Whether a solver's note tells of a search cut short or gone wrong (a
 * memory or disk limit, an error): its message box has View Logs. The
 * others (INFORMATION, SWITCH_REFUSED) tell of its end, a pause, or a
 * search carried on in Efficiency mode. A note that is the run's note
 * followed by the saved search's deletion is judged by the run's.
 */
export function noteIsTrouble(note: string): boolean {
  return !INFORMATION.test(note) && !SWITCH_REFUSED.test(note);
}
