// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words of About the Search Types (search-help.ts): what each choice
// a sliding search asks of the user means, for a user who does not know
// how the search works: Choose Search Type's three types (search-type.ts),
// the ways on at the disk stop (switch-offer.ts) and in the long search's
// notice (long-search.ts), the Search Options' boxes (option-text.ts) and
// Settings ▸ Solver's two sliding rows. Information only: it reads nothing
// of the board, so it is the same on every sliding puzzle. The names are
// the app's own (imported where a module holds them), so a renamed button
// fails the unit test. `**…**` marks a name in bold. DOM-free.

import type { HelpLink } from '../../engine/app-bridge.ts';
import { esc } from '../shell/html.ts';
import type { PuzzleKind } from './boxes.ts';
import { LONG_SEARCH_TITLE } from './long-search.ts';
import { LABEL } from './option-text.ts';
import { switchTitle } from './switch-offer.ts';

/** The dialog's title. */
export const SEARCH_HELP_TITLE = 'About the Search Types';

/** The Solver card's link that opens it, and its tooltip. */
export const SEARCH_HELP_LINK = {
  label: 'About the search types',
  tip: 'What Full Search, Optimized Paths, Relaxed and the choices for a long search mean',
} as const;

/** The guide's page for more (app-bridge.ts's HELP_URLS), and the foot's words for it. */
export const SEARCH_HELP_GUIDE: { link: HelpLink; label: string } = {
  link: 'searchTypes',
  label: 'More in the user guide: Which search to use',
};

/** One choice: its name as the app shows it, where it is met, and what it means. */
export interface SearchHelpEntry {
  /** The name, as on its button, box or row. */
  name: string;
  /** Where it is met, when the section does not say. */
  where?: string;
  /** The paragraphs. */
  text: readonly string[];
}

/** A group of choices met at the same place. */
export interface SearchHelpSection {
  title: string;
  /** Where these choices are met, before them. */
  intro?: string;
  entries: readonly SearchHelpEntry[];
}

/** The lines above the sections. */
export const SEARCH_HELP_INTRO =
  'A sliding puzzle can be searched in several ways. Here is what each choice means; reading it changes nothing.';

/** Which should I pick?: the short advice before the details. */
export const SEARCH_HELP_PICK: readonly string[] = [
  'Start with **Optimized Paths** when Solve offers it: it is usually far faster, often minutes instead of hours.',
  'Choose **Full Search** when you need to search every possible move and arrangement, even those that clearly aren’t part of the solution. This makes sure the solution found has the fewest moves, or that no solution exists.',
  'When the disk fills, **Free Disk and Continue** keeps the search going in far less disk by dropping what it knows about older moves. The search takes longer, but the solutions it finds are the same.',
  'When a search is still too slow or too big even for **Optimized Paths**, **Relaxed** simplifies it further, at the cost of checking the solutions it finds at the end and perhaps correcting their move count. For now it can’t promise the fewest moves: its solution has the fewest, or is within a few moves of the fewest.',
];

/** The sections, in order. */
export const SEARCH_HELP_SECTIONS: readonly SearchHelpSection[] = [
  {
    title: 'The search types',
    intro:
      '**Solve** asks for one of these (**Choose Search Type**) on a board of blocks that fill a grid of cells. Other boards always get a full search.',
    entries: [
      {
        name: 'Full Search',
        text: [
          'Pieces may stop anywhere they can slide to. It always finds the fewest moves, and proves it when there is no solution. It is the slowest search and needs the most disk.',
        ],
      },
      {
        name: 'Optimized Paths',
        text: [
          'Pieces stop only on the grid. The search is far smaller and faster, but a solution may have more moves than the fewest, and when it finds none, a full search may still find one.',
        ],
      },
      {
        name: 'Relaxed',
        text: [
          'Optimized Paths, further simplified: a small piece alone in a larger area counts as one arrangement, instead of one for every place in that area it could be. A solution may have a few more moves than Optimized Paths would find (the message at the end says how many at most). Only possible on boards with **Allow Nested Slides** on.',
        ],
      },
    ],
  },
  {
    title: 'When a search runs long or fills the disk',
    intro: `A search keeps every move it makes while it has room. When its disk space runs out, it pauses and asks how to go on (**${switchTitle({ at: 'note' })}**); after 5 hours, and again after 25, it suggests changes (**${LONG_SEARCH_TITLE}**).`,
    entries: [
      {
        name: 'Free Disk and Continue',
        text: [
          'From where it is, the search goes on keeping only its last few moves, in far less disk. It takes longer, but the solutions it finds are the same; if there is none, though, the search may never finish, and there is no going back. **Use Less Disk** does the same before the disk fills.',
        ],
      },
      {
        name: 'Free Disk and Continue as Relaxed',
        text: [
          'The same, going on as **Relaxed**: further still, perhaps a few moves longer. **Continue as Relaxed** does it before the disk fills.',
        ],
      },
      {
        name: 'Keep Going (Slower)',
        text: [
          'Moves the older part of the search to an offload folder on another drive. A little slower; the answer doesn’t change.',
        ],
      },
      {
        name: 'Start Over with Optimized Paths',
        text: [
          'Throws a long full search away and solves again with Optimized Paths: often hours become minutes, but the solution may have more moves than the fewest.',
        ],
      },
      {
        name: 'Pause',
        text: ['Leaves the search paused: free some disk space, then press **Continue**.'],
      },
    ],
  },
  {
    title: 'Options and settings',
    entries: [
      {
        name: LABEL.optimizedPaths,
        where: 'Search Options',
        text: [
          `On: **Solve** uses Optimized Paths (or Relaxed, with **${LABEL.relaxed}** on) without asking. Off, the default: Solve asks.`,
        ],
      },
      {
        name: LABEL.relaxed,
        where: 'Search Options',
        text: [
          'Makes Relaxed this problem’s search type. Ticked on a search paused as Optimized Paths, **Continue** offers to carry it on as Relaxed.',
        ],
      },
      {
        name: LABEL.newestOnly,
        where: 'Settings ▸ Solver',
        text: [
          'Every new search keeps only its last few moves from the start. Leave it off unless a search is known to be very long: changing over when the disk fills costs little.',
        ],
      },
      {
        name: 'When the disk fills',
        where: 'Settings ▸ Solver',
        text: [
          '**Ask**, the default, pauses and asks. **Switch by itself** makes Free Disk and Continue without asking, where there is room for it.',
        ],
      },
    ],
  },
];

/** The closing note: the sliding rules are not search types. */
export const SEARCH_HELP_RULES = `**${LABEL.nestedSlides}**, **${LABEL.partialNested}**, **${LABEL.verticalMoves}** and the orientation options are rules of how the pieces move, not ways of searching: they can change the answer, so set them to match the real puzzle. Relaxed and keeping only the last few moves need **${LABEL.nestedSlides}** on.`;

/** Whether the Solver card offers the dialog on a puzzle type: the sliding puzzles, whose searches these are. */
export function searchHelpShown(kind: PuzzleKind): boolean {
  return kind === 'sliding';
}

/** Words as HTML: escaped, `**…**` in bold. */
export function helpHtml(text: string): string {
  return esc(text).replace(/\*\*(.+?)\*\*/g, '<b>$1</b>');
}

/** The words without their marks, as a user reads them (for the tests). */
export function plainText(text: string): string {
  return text.replace(/\*\*(.+?)\*\*/g, '$1');
}

/** Every line of the dialog in order, without marks: the intro, the advice, each section and its entries, the rules. */
export function searchHelpLines(): string[] {
  return [
    SEARCH_HELP_INTRO,
    'Which should I pick?',
    ...SEARCH_HELP_PICK,
    ...SEARCH_HELP_SECTIONS.flatMap((s) => [
      s.title,
      ...(s.intro === undefined ? [] : [s.intro]),
      ...s.entries.flatMap((e) => [
        e.where === undefined ? e.name : `${e.name} (${e.where})`,
        ...e.text,
      ]),
    ]),
    'Rules of the puzzle, not search types',
    SEARCH_HELP_RULES,
    SEARCH_HELP_GUIDE.label,
  ].map(plainText);
}

/** The dialog's body: the intro, the advice as a list, each section's entries as a list of terms. */
export function searchHelpHtml(): string {
  const entry = (e: SearchHelpEntry): string =>
    `<dt>${esc(e.name)}${e.where === undefined ? '' : ` <span class="sh-where">${esc(e.where)}</span>`}</dt><dd>${e.text.map((p) => `<p>${helpHtml(p)}</p>`).join('')}</dd>`;
  const section = (s: SearchHelpSection): string =>
    `<h4>${esc(s.title)}</h4>${s.intro === undefined ? '' : `<p>${helpHtml(s.intro)}</p>`}<dl>${s.entries.map(entry).join('')}</dl>`;
  return (
    `<div class="search-help"><p>${helpHtml(SEARCH_HELP_INTRO)}</p>` +
    `<h4>Which should I pick?</h4><ul>${SEARCH_HELP_PICK.map((l) => `<li>${helpHtml(l)}</li>`).join('')}</ul>` +
    SEARCH_HELP_SECTIONS.map(section).join('') +
    `<h4>Rules of the puzzle, not search types</h4><p>${helpHtml(SEARCH_HELP_RULES)}</p></div>`
  );
}
