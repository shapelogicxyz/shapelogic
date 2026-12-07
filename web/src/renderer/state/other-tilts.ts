// SPDX-License-Identifier: GPL-3.0-or-later
//
// The other tilts of a Tilted Square puzzle's tray (decision 0056, stage I
// of docs/PLAN_FINISHED/TILTED-SQUARE-DEEP-CHECKS.md): what the Solver says
// of the try the engine makes after a finished solve, or by hand
// (tray.tiltsStart): the Solutions card's tabs, the tray's own tilt first
// and then straight, 1:1 … 1:6, each with its count; another tilt's empty
// card and its list's foot; the Run section's line while the try runs and
// its offer once a solved problem has tilts not tried. Two counts that are
// not one measure: the own tab's is the solve's (its assemblies, as the
// solver counts them on the tray's placement), another tab's is of
// arrangements over every placement of the grid at that tilt, each once.
// DOM-free, for the unit tests.

import type { OtherTilt, TiltSlope, TiltState } from '../../engine/api.generated.ts';
import { degreesText } from './tilted.ts';

/** A count with thousands separated: "12,345". */
function counted(n: number): string {
  return String(Math.trunc(n)).replace(/\B(?=(\d{3})+(?!\d))/g, ',');
}

/** A tilt as the tabs name it: "Straight", "1:3", "2:3". */
export function tiltLabel(down: number, over: number): string {
  return down === 0 ? 'Straight' : `${String(down)}:${String(over)}`;
}

/** A tilt in words: "1 down 3 over", "straight". */
export function tiltName(down: number, over: number): string {
  return down === 0 ? 'straight' : `${String(down)} down ${String(over)} over`;
}

/** Where a tilt puts something, in words: "at 1 down 3 over", "with the grid straight". */
export function atTilt(down: number, over: number): string {
  return down === 0 ? 'with the grid straight' : `at ${tiltName(down, over)}`;
}

/** The same tilt. */
export function sameTilt(a: TiltSlope | null, b: TiltSlope | null): boolean {
  return a === b || (a !== null && b !== null && a.down === b.down && a.over === b.over);
}

/** One tab over the Solutions card's list. */
export interface TiltTab {
  /** "own" for the tray's own tilt, else "down:over". */
  key: string;
  down: number;
  over: number;
  /** The tray's own tilt: the solve's own solutions. */
  own: boolean;
  /** "1:3", "Straight". */
  label: string;
  /** What follows the label: a count, "–" not tried, "≥ 12" stopped, "40%" under way. */
  count: string;
  title: string;
  /** The own tab's 'own', another's state. */
  state: 'own' | TiltState;
  /** It holds assemblies: the tab stands out. */
  has: boolean;
  /** How far a tilt under way is (0 to 1); null for the others. */
  progress: number | null;
}

/** How far a tilt under way is: its boards tried and the board under way's fraction. */
export function tiltProgress(t: OtherTilt, current: number): number {
  if (t.boards === 0) {
    return 0;
  }
  return Math.max(0, Math.min(1, (t.tried + Math.max(0, Math.min(1, current))) / t.boards));
}

/** "1 assembly", "12 assemblies", "≥ 12 assemblies" (at least). */
function assemblies(n: number, atLeast = false): string {
  return `${atLeast ? 'at least ' : ''}${counted(n)} ${n === 1 && !atLeast ? 'assembly' : 'assemblies'}`;
}

/** "6 boards tried", "2 of 6 boards tried". */
function boardsTried(t: Pick<OtherTilt, 'boards' | 'tried'>): string {
  const of = t.tried === t.boards ? '' : `${String(t.tried)} of `;
  return `${of}${String(t.boards)} ${t.boards === 1 ? 'board' : 'boards'} tried`;
}

/**
 * The tabs: the tray's own tilt first, with its solve's count (null: none
 * yet), then the other tilts in the engine's order. `current` is how far the
 * board under way is (the try's last progress), for the tilt under way.
 */
export function tiltTabs(
  own: { down: number; over: number; degrees: number; assemblies: number | null },
  tilts: readonly OtherTilt[],
  current = 0,
): TiltTab[] {
  const ownName = tiltName(own.down, own.over);
  const tabs: TiltTab[] = [
    {
      key: 'own',
      down: own.down,
      over: own.over,
      own: true,
      label: tiltLabel(own.down, own.over),
      count: own.assemblies === null ? '–' : counted(own.assemblies),
      title: `${ownName} (${degreesText(own.degrees)}), this tray’s placement: ${own.assemblies === null ? 'not solved yet' : `${assemblies(own.assemblies)} as the solve counts them`}`,
      state: 'own',
      has: (own.assemblies ?? 0) > 0,
      progress: null,
    },
  ];
  for (const t of tilts) {
    const name = `${tiltName(t.down, t.over)} (${degreesText(t.degrees)})`;
    const tab: TiltTab = {
      key: `${String(t.down)}:${String(t.over)}`,
      down: t.down,
      over: t.over,
      own: false,
      label: tiltLabel(t.down, t.over),
      count: '–',
      title: `${name}: not tried yet`,
      state: t.state,
      has: t.assemblies > 0,
      progress: null,
    };
    switch (t.state) {
      case 'waiting':
        break;
      case 'running': {
        const p = tiltProgress(t, current);
        tab.progress = p;
        tab.count = `${String(Math.floor(p * 100))}%`;
        tab.title =
          t.boards === 0
            ? `${name}: starting`
            : `${name}: trying board ${String(Math.min(t.tried + 1, t.boards))} of ${String(t.boards)}${t.assemblies > 0 ? `, ${assemblies(t.assemblies)} so far` : ''}`;
        break;
      }
      case 'finished':
        tab.count = `${t.atLeast ? '≥ ' : ''}${counted(t.assemblies)}`;
        tab.title = `${name}, every placement of the grid: ${assemblies(t.assemblies, t.atLeast)}, each arrangement of the pieces once; ${boardsTried(t)}`;
        break;
      case 'stopped':
        tab.count = `≥ ${counted(t.assemblies)}`;
        tab.title = `${name}: stopped, ${boardsTried(t)}; ${assemblies(t.assemblies, true)}`;
        break;
    }
    tabs.push(tab);
  }
  return tabs;
}

/** What another tilt's card says when its list is empty: a heading and a sentence. */
export function tiltEmptyText(t: OtherTilt): { head: string; body: string } {
  const at = atTilt(t.down, t.over);
  switch (t.state) {
    case 'waiting':
      return {
        head: `Not tried ${at} yet`,
        body: 'The other tilts are tried after a solve that finishes (Also try other tilts, in the Search Options), or by Try other tilts in the Run section.',
      };
    case 'running':
      return {
        head: `Trying ${t.down === 0 ? 'the grid straight' : tiltName(t.down, t.over)}…`,
        body:
          t.boards === 0
            ? 'Listing the boards the grid gives at this tilt.'
            : `Board ${String(Math.min(t.tried + 1, t.boards))} of ${String(t.boards)}: the assemblies appear here when the tilt is through.`,
      };
    case 'stopped':
      return {
        head: `Stopped ${at}`,
        body: `No assembly on the ${boardsTried(t)}. Try other tilts, in the Run section, tries this tilt again.`,
      };
    case 'finished':
      return t.assemblies > 0
        ? {
            head: `${assemblies(t.assemblies, t.atLeast)} ${at}`,
            body: 'None of them was kept to show.',
          }
        : {
            head: `No assemblies ${at}`,
            body: 'The pieces fit no placement of the grid at this tilt.',
          };
  }
}

/** The foot of another tilt's list: "2 assemblies · 6 boards tried", with the kept ones when fewer. */
export function tiltFoot(t: OtherTilt, kept: number): string {
  const parts = [assemblies(t.assemblies, t.atLeast || t.state === 'stopped')];
  if (kept < t.assemblies) {
    parts.push(`${counted(kept)} kept`);
  }
  parts.push(boardsTried(t));
  return parts.join(' · ');
}

/** The Run section's line while the other tilts are tried: "Other tilts: 1:4, board 3 of 6". */
export function tiltsRunText(tilts: readonly OtherTilt[]): string {
  const t = tilts.find((x) => x.state === 'running');
  if (t === undefined) {
    return 'Other tilts: starting…';
  }
  const at = tiltLabel(t.down, t.over);
  return t.boards === 0
    ? `Other tilts: ${at}`
    : `Other tilts: ${at}, board ${String(Math.min(t.tried + 1, t.boards))} of ${String(t.boards)}`;
}

/**
 * What the Run section says of the other tilts when no try runs, and
 * whether to offer Try other tilts: null when there is nothing to say (no
 * tilt, or every one tried to the end).
 */
export function tiltsIdleText(
  tilts: readonly OtherTilt[],
): { text: string; untried: number } | null {
  const untried = tilts.filter((t) => t.state !== 'finished').length;
  if (tilts.length === 0 || untried === 0) {
    return null;
  }
  const done = tilts.length - untried;
  const stopped = tilts.some((t) => t.state === 'stopped');
  const text =
    done === 0 && !stopped
      ? 'Other tilts not tried'
      : `Other tilts: ${String(done)} of ${String(tilts.length)} tried${stopped ? ', the try stopped' : ''}`;
  return { text, untried };
}
