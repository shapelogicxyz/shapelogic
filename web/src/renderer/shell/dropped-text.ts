// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words of the notice after an edit of shapes threw results away
// (dropped-notice.ts; not in the mockup or the original, which removed
// them without a word): which problems lost what, as the engine told it
// (document.changed's `dropped`), named by the snapshot's labels and
// names, in the problems' order; and the dialog that holds it beside the
// engine's words of the change. Platform-free, so the unit tests read it.

import type { DroppedResults, ProblemSummary } from '../../engine/api.generated.ts';
import { durationText } from '../solver/performance.ts';
import { esc } from './html.ts';

/** The checkbox that stops the notice for the puzzle open in this window. */
export const QUIET_LABEL = 'Don’t notify me again for this puzzle';
export const QUIET_TIP =
  'Remove solutions without this notice until another puzzle is opened or made in this window';

/** The tab of the engine's words of a change (document.changed's notice: starts and goals removed). */
export const CHANGE_NOTICE_TAB = 'Starts and goals';

/** The title of one dialog of several notices about an edit. */
export function noticesTitle(n: number): string {
  return `${String(n)} notices about this edit`;
}

/** The words below the list: what the buttons do. */
export const DROPPED_OUTRO =
  'Undo puts the edit back, and with it the solutions and paused solves. Continue keeps the edit.';

/** A problem as the notice names it: its label, and its name in quotes when it has one. */
export function problemName(p: Pick<ProblemSummary, 'label' | 'name'>): string {
  return p.name === '' ? p.label : `${p.label} “${p.name}”`;
}

/** What one problem lost: "12 solutions", "a paused solve (4 min 12 s, 54 moves deep)", or both. */
export function droppedWhat(d: DroppedResults): string {
  const parts: string[] = [];
  if (d.solutions > 0) {
    parts.push(
      `${d.solutions.toLocaleString('en-US')} ${d.solutions === 1 ? 'solution' : 'solutions'}`,
    );
  }
  if (d.paused) {
    const known: string[] = [];
    if (d.ms > 0) {
      known.push(durationText(d.ms));
    }
    if (d.depth > 0) {
      known.push(`${d.depth.toLocaleString('en-US')} ${d.depth === 1 ? 'move' : 'moves'} deep`);
    }
    parts.push(known.length === 0 ? 'a paused solve' : `a paused solve (${known.join(', ')})`);
  }
  return parts.join(' and ');
}

/** The list's lines, "P1 “Box”: 12 solutions", in the problems' order; a problem gone is left out. */
export function droppedLines(
  dropped: readonly DroppedResults[],
  problems: readonly ProblemSummary[],
): string[] {
  const lines: string[] = [];
  for (const p of problems) {
    const d = dropped.find((x) => x.problem === p.id);
    if (d !== undefined && (d.solutions > 0 || d.paused)) {
      lines.push(`${problemName(p)}: ${droppedWhat(d)}`);
    }
  }
  return lines;
}

/** The notice's title: solutions when any went, else the paused solves. */
export function droppedTitle(dropped: readonly DroppedResults[]): string {
  if (dropped.some((d) => d.solutions > 0)) {
    return 'Solutions removed';
  }
  return dropped.filter((d) => d.paused).length > 1
    ? 'Paused solves removed'
    : 'Paused solve removed';
}

/** The words above the list: why they went. */
export function droppedIntro(problems: number): string {
  return problems === 1
    ? 'A shape this problem uses was changed, so what was found for it no longer fits and was removed:'
    : 'A shape these problems use was changed, so what was found for them no longer fits and was removed:';
}

/** The notice's body: why, the list, what the buttons do, and the checkbox. */
export function droppedHtml(lines: readonly string[]): string {
  return (
    `<p>${esc(droppedIntro(lines.length))}</p>` +
    `<ul class="dn-list">${lines.map((l) => `<li>${esc(l)}</li>`).join('')}</ul>` +
    `<p>${esc(DROPPED_OUTRO)}</p>` +
    `<label class="dn-quiet" title="${esc(QUIET_TIP)}"><input type="checkbox" data-quiet> ${esc(QUIET_LABEL)}</label>`
  );
}
