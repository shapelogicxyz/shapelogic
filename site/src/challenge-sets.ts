// SPDX-License-Identifier: GPL-3.0-or-later
//
// The cards of /challenge/ and the puzzle pages they lead to
// (/challenge/<slug>/, src/pages/challenge/[set].astro): Minoru Abe's
// puzzles, each with its boards (challenges of web/src/challenge/challenges.ts,
// by id), what each board's goal asks in words, which picture each board's
// card shows (its goal, or its start where the puzzle's boards share one
// goal: Climb Pro) and the puzzle file to download. The pictures are those
// web/tools/challenge-goals.ts took (web/src/challenge/goals.json). A
// board's leaderboard and its play page are the challenge's own; this file
// only groups and words them.

import { CHALLENGES, problemOf } from '../../web/src/challenge/challenges.ts';
import goalPictures from '../../web/src/challenge/goals.json';

/** One board of a puzzle's page: a challenge, with its goal in words. */
export interface SetBoard {
  /** The challenge's id (`?c=` of the play page and the leaderboard). */
  id: string;
  /** What the board's goal asks, beside its picture. */
  goal: string;
}

/** A card of /challenge/ and the page it leads to. */
export interface ChallengeSet {
  /** The page's address: /challenge/<slug>/. */
  slug: string;
  title: string;
  /** The card's text and the page's lead. */
  blurb: string;
  /** What every board's goal asks, shown once above them with its picture: for a set whose cards show starts. */
  sharedGoal?: string;
  /** Which picture a board's card shows: the finished tray, or the start (then `sharedGoal` says the goal). */
  picture: 'goal' | 'start';
  boards: SetBoard[];
  /** The puzzle file under /challenge/puzzles/, and the words of its link. */
  file: string;
  fileText: string;
}

/** The cards of /challenge/, in their order there. */
export const CHALLENGE_SETS: readonly ChallengeSet[] = [
  {
    slug: 'kuroko-dairu',
    title: 'Kuroko & Dairu',
    blurb:
      'Two crocodiles of four pieces each, the orange one along the top and the green one along the bottom, trade places round two big blocks.',
    picture: 'goal',
    boards: [
      {
        id: 'kuroko-dairu',
        goal: 'The crocodiles change places: the green one along the top and the orange one along the bottom, each in order, with the two big blocks back where they started.',
      },
    ],
    file: 'kuroko-dairu-v1.xmpuzzle',
    fileText: 'Download the Kuroko & Dairu puzzle file (kuroko-dairu-v1.xmpuzzle)',
  },
  {
    slug: 'heart8',
    title: 'Puzzle 1 to 8 Heart',
    blurb:
      'Three boards of a nested sliding puzzle: each number piece sits in the pocket of a block, and a block slides with whatever it holds.',
    picture: 'goal',
    boards: [
      {
        id: 'heart8-b1',
        goal: 'Every number piece in the block of its own number, and both Holes in the Heart.',
      },
      {
        id: 'heart8-b2',
        goal: 'Every block holds the piece that adds up to 9 with its number (8 in block 1, 1 in block 8), and both Holes in the Heart.',
      },
      {
        id: 'heart8-b3',
        goal: 'The blocks in a new order, the odd ones apart from the even ones, each holding another number, and both Holes in the Heart.',
      },
    ],
    file: 'heart8-v1.xmpuzzle',
    fileText: 'Download the 8 Heart puzzle file (heart8-v1.xmpuzzle)',
  },
  {
    slug: 'runaway',
    title: 'Runaway',
    blurb:
      'The Runner rides in the Car: take it from the top of the tray down to the bottom, past the four number pieces.',
    picture: 'goal',
    boards: [
      {
        id: 'runaway',
        goal: 'The Car with the Runner in it at the bottom, and the number pieces 1, 2, 3 and 4 in order along the top.',
      },
    ],
    file: 'runaway-v1.xmpuzzle',
    fileText: 'Download the Runaway puzzle file (runaway-v1.xmpuzzle)',
  },
  {
    slug: 'climb-pro-12',
    title: 'Climb Pro 12',
    blurb: 'Four boards in a small tray: bring the red T piece up to the top.',
    sharedGoal:
      'Every board has the same goal: the red T piece up in the notch at the top. The other pieces may end anywhere.',
    picture: 'start',
    boards: [1, 2, 3, 4].map((n) => ({
      id: `climb12-b${String(n)}`,
      goal: 'The red T piece up in the notch at the top; the other pieces end anywhere.',
    })),
    file: 'climb-pro-v1.xmpuzzle',
    fileText: 'Download the Climb Pro puzzle file (climb-pro-v1.xmpuzzle)',
  },
  {
    slug: 'climb-pro-15',
    title: 'Climb Pro 15',
    blurb: 'Four boards in a taller tray: bring the red T piece up to the top.',
    sharedGoal:
      'Every board has the same goal: the red T piece up in the notch at the top. The other pieces may end anywhere.',
    picture: 'start',
    boards: [1, 2, 3, 4].map((n) => ({
      id: `climb15-b${String(n)}`,
      goal: 'The red T piece up in the notch at the top; the other pieces end anywhere.',
    })),
    file: 'climb-pro-v1.xmpuzzle',
    fileText: 'Download the Climb Pro puzzle file (climb-pro-v1.xmpuzzle)',
  },
  {
    slug: 'climb-pro-24',
    title: 'Climb Pro 24',
    blurb:
      'One board in the largest tray, packed with pieces: bring the red T piece from the bottom up to the top.',
    sharedGoal: 'The red T piece up in the notch at the top. The other pieces may end anywhere.',
    picture: 'start',
    boards: [
      {
        id: 'climb24',
        goal: 'The red T piece up in the notch at the top; the other pieces end anywhere.',
      },
    ],
    file: 'climb-pro-v1.xmpuzzle',
    fileText: 'Download the Climb Pro puzzle file (climb-pro-v1.xmpuzzle)',
  },
  {
    slug: 'puzzle-abc',
    title: 'Puzzle-ABC',
    blurb:
      'Twelve pieces carry the 26 letters of the alphabet, mixed up: arrange them so the letters are in the correct order of the alphabet.',
    picture: 'goal',
    boards: [
      {
        id: 'puzzle-abc',
        goal: 'The letters A to Z in the order of the alphabet, read row by row from left to right, top to bottom, with the empty cells at the bottom right.',
      },
    ],
    file: 'puzzle-abc-v1.xmpuzzle',
    fileText: 'Download the Puzzle-ABC puzzle file (puzzle-abc-v1.xmpuzzle)',
  },
];

/** The gallery the last card links: more of Minoru Abe's designs. */
export const GALLERY = 'https://puzzleworld.org/SlidingBlockPuzzles/gallery.htm';

/** A picture of a board as goals.json lists it. */
export interface BoardPicture {
  src: string;
  width: number;
  height: number;
}

/** A board of a set as its page shows it: the challenge, its picture and its play link. */
export interface ShownBoard extends SetBoard {
  title: string;
  /** The title within its puzzle's page: "Board 1", or the puzzle's title for its only board. */
  short: string;
  limit: number;
  picture: BoardPicture;
  alt: string;
  play: string;
}

/** The boards of a set with what its page needs; an error for a board the registry or goals.json lacks. */
export function shownBoards(set: ChallengeSet): ShownBoard[] {
  return set.boards.map((b) => {
    const c = CHALLENGES.find((x) => x.id === b.id && x.test !== true);
    const problem = c === undefined ? undefined : problemOf(c);
    const pictures: readonly (BoardPicture & { challenge: string })[] =
      set.picture === 'goal' ? goalPictures.goals : (goalPictures.starts ?? []);
    const picture = pictures.find((g) => g.challenge === b.id);
    if (c === undefined || problem === undefined || picture === undefined) {
      throw new Error(
        `no challenge, snapshot or ${set.picture} picture for ${b.id} (just challenge-goals)`,
      );
    }
    const short = c.title.startsWith(`${set.title}: `)
      ? c.title.slice(set.title.length + 2)
      : c.title.replace(/^8 Heart: /, '');
    return {
      ...b,
      title: c.title,
      short,
      limit: c.recordLimit,
      picture: {
        src: picture.src,
        width: picture.width,
        height: picture.height,
      },
      alt:
        set.picture === 'goal'
          ? `The goal of ${c.title}: the tray with every piece where it must end`
          : `The start of ${c.title}: the tray with every piece where it begins`,
      play: `/challenge/play/?c=${c.id}`,
    };
  });
}
