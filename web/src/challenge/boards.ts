// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge's leaderboards on the site's pages (docs/CHALLENGE-PLAN.md,
// stage 7): /challenge/ shows the first ten rows of each board, and
// /challenge/leaderboard/?c=<id> a board's rows fifty a page. Those pages
// are Astro's (site/src/pages/challenge/); this script, built beside the
// play page as /challenge/play/boards.js (challenge.vite.config.ts), fills
// each element marked for it, so the API's origin is the build's, as the
// play page's is:
//
//   <div data-ch-board="heart8-b1" data-rows="10"></div>   ten rows and a link to the rest
//   <div data-ch-board="" data-rows="50" data-paged></div>  the board of ?c=, the page of ?page=
//
// (`data-rows` says what the board shows: the API serves those two pages
// only, the first ten rows and fifty from a multiple of fifty.) Each fills
// in with "Your best" (the player's best recorded solve, from the ids this
// browser kept: my-solves.ts), the rows (rank, name, moves, time, date, a
// link to the replay; the player's own marked), and "No solves recorded
// here yet" or "Leaderboard unavailable" when there are none or the API
// cannot be reached. Every name is drawn as text, never as HTML, in a
// <bdi>. The boards of ten rows are filled from one request, GET
// /v1/leaderboard/all with the player's best solve on each as `mine`, so
// a view of /challenge/ is one request (the Checkpoint's finding 3); a
// paged board asks for its page, and for its best's rank when that is not
// on the page. On a paged board, the elements marked `data-ch-title` and
// `data-ch-play` get the challenge's title and its play link.

import { apiOriginFor, challengeApi } from './api.ts';
import type { ChallengeApi } from './api.ts';
import { challengeById } from './challenges.ts';
import type { Challenge } from './challenges.ts';
import { keptSolves } from './my-solves.ts';
import type { KeptSolve } from './my-solves.ts';
import { clockText } from './progress.ts';
import {
  allStandingsOf,
  bestIds,
  bestOf,
  bestText,
  dateText,
  freshlySolved,
  myIds,
  nameText,
  pageAsked,
  pageCount,
  PAGE_ROWS,
  standingsOf,
  SUMMARY_ROWS,
} from './standings.ts';
import type { Row, Standings } from './standings.ts';

/** Where a board is played, and where its whole leaderboard is. */
export const playUrl = (id: string): string => `/challenge/play/?c=${encodeURIComponent(id)}`;
export const boardUrl = (id: string, page = 1): string =>
  `/challenge/leaderboard/?c=${encodeURIComponent(id)}${page > 1 ? `&page=${String(page)}` : ''}`;
export const replayUrl = (id: string, solve: string): string =>
  `${playUrl(id)}&replay=${encodeURIComponent(solve)}`;

// an element with its class and text
function el<K extends keyof HTMLElementTagNameMap>(
  tag: K,
  cls = '',
  text = '',
): HTMLElementTagNameMap[K] {
  const e = document.createElement(tag);
  if (cls !== '') {
    e.className = cls;
  }
  if (text !== '') {
    e.textContent = text;
  }
  return e;
}

// a link with its text
function link(href: string, text: string, cls = ''): HTMLAnchorElement {
  const a = el('a', cls, text);
  a.href = href;
  return a;
}

// the page's localStorage, or null where the browser refuses it
function storage(): Storage | null {
  try {
    return window.localStorage;
  } catch {
    return null;
  }
}

// the table of a page of rows, the player's own marked
function table(c: Challenge, rows: readonly Row[], mine: ReadonlySet<string>): HTMLTableElement {
  const t = el('table', 'ch-rows');
  const caption = el('caption', 'ch-sr', `${c.title}: the solves with the fewest moves first`);
  const head = el('thead');
  const hr = el('tr');
  for (const [text, cls] of [
    ['Rank', 'num'],
    ['Name', ''],
    ['Moves', 'num'],
    ['Time', 'num'],
    ['Date', 'date'],
    ['Replay', 'go'],
  ] as const) {
    const th = el('th', cls, text);
    th.scope = 'col';
    hr.append(th);
  }
  head.append(hr);
  const body = el('tbody');
  for (const r of rows) {
    const tr = el('tr', mine.has(r.id) ? 'mine' : '');
    tr.dataset.id = r.id;
    // the name in a <bdi>: a right-to-left name keeps " (you)" after it
    const name = el('td', 'name');
    name.append(el('bdi', '', nameText(r.name)));
    if (mine.has(r.id)) {
      name.append(el('span', 'you', ' (you)'));
    }
    const time = el('td', r.timed ? 'num' : 'num untimed', clockText(r.durationMs));
    if (!r.timed) {
      time.title = 'Untimed: the server could not time this solve';
      time.append(el('span', 'ch-sr', ' (untimed)'));
    }
    const go = el('td', 'go');
    go.append(link(replayUrl(c.id, r.id), 'Replay'));
    tr.append(
      el('td', 'num', String(r.rank)),
      name,
      el('td', 'num', String(r.moves)),
      time,
      el('td', 'date', dateText(r.created)),
      go,
    );
    body.append(tr);
  }
  t.append(caption, head, body);
  return t;
}

/** One board's element filled in. */
class Board {
  readonly challenge: Challenge;
  /** A board of fifty rows a page (data-paged), or of the first ten. */
  readonly paged: boolean;
  private readonly root: HTMLElement;
  private readonly api: ChallengeApi;
  private readonly rows: number;
  private readonly page: number;
  private readonly kept: readonly KeptSolve[];
  private readonly best: HTMLParagraphElement = el('p', 'ch-best');
  private readonly state: HTMLParagraphElement = el('p', 'ch-state');

  constructor(
    root: HTMLElement,
    challenge: Challenge,
    api: ChallengeApi,
    kept: readonly KeptSolve[],
  ) {
    this.root = root;
    this.challenge = challenge;
    this.api = api;
    this.kept = kept;
    this.paged = root.hasAttribute('data-paged');
    // the API's pages: ten rows, or fifty from a multiple of fifty
    this.rows = this.paged ? PAGE_ROWS : SUMMARY_ROWS;
    this.page = this.paged ? pageAsked(new URLSearchParams(location.search).get('page')) : 1;
    this.best.hidden = true;
    this.state.setAttribute('role', 'status');
    this.state.textContent = 'Loading the leaderboard…';
    root.replaceChildren(this.best, this.state);
    root.dataset.state = 'loading';
  }

  /** A paged board: its page asked for, then its best's rank when that is not on it. */
  async loadPage(): Promise<void> {
    const c = this.challenge;
    const fresh = freshlySolved(this.kept, c, Date.now());
    const reply = await this.api.leaderboard(c.id, this.rows, (this.page - 1) * this.rows, fresh);
    const standings = reply.kind === 'ok' ? standingsOf(reply.body, c) : null;
    this.fill(standings);
    if (standings === null) {
      return;
    }
    const best = bestOf(this.kept, c);
    if (best?.id === undefined || standings.rows.some((r) => r.id === best.id)) {
      return;
    }
    const ranked = await this.api.rank(best.id, fresh);
    const rank = ranked.kind === 'ok' ? ranked.body.rank : undefined;
    if (typeof rank === 'number' && Number.isSafeInteger(rank) && rank > 0) {
      this.best.textContent = bestText(best.moves, rank);
    }
  }

  /**
   * The board drawn from its rows (null: the leaderboard could not be
   * read), and "Your best" with its rank: from the rows shown, else from
   * `rank` (the combined reply's), else without one.
   */
  fill(standings: Standings | null, rank?: number): void {
    if (standings === null) {
      this.state.textContent = 'Leaderboard unavailable';
      this.root.dataset.state = 'unavailable';
    } else {
      this.show(standings);
    }
    const best = bestOf(this.kept, this.challenge);
    if (best?.id === undefined) {
      return;
    }
    this.best.hidden = false;
    const row = standings?.rows.find((r) => r.id === best.id);
    const known = row?.rank ?? (standings === null ? undefined : rank);
    this.best.textContent = bestText(row?.moves ?? best.moves, known);
  }

  private show(s: Standings): void {
    const c = this.challenge;
    this.root.dataset.state = s.total === 0 ? 'empty' : 'shown';
    if (s.total === 0) {
      this.state.textContent = 'No solves recorded here yet';
      return;
    }
    const n = `${String(s.total)} ${s.total === 1 ? 'solve' : 'solves'}`;
    this.state.textContent = this.paged ? `${n} recorded` : '';
    this.state.hidden = !this.paged;
    if (s.rows.length > 0) {
      this.root.append(table(c, s.rows, myIds(this.kept, c)));
    } else {
      this.state.textContent = `${n} recorded; this page has none.`;
    }
    if (this.paged) {
      const pages = pageCount(s.total, this.rows);
      const nav = el('nav', 'ch-pages');
      nav.setAttribute('aria-label', 'Leaderboard pages');
      if (this.page > 1) {
        nav.append(link(boardUrl(c.id, Math.min(this.page - 1, pages)), 'Previous', 'prev'));
      }
      nav.append(el('span', 'at', `Page ${String(this.page)} of ${String(pages)}`));
      if (this.page < pages) {
        nav.append(link(boardUrl(c.id, this.page + 1), 'Next', 'next'));
      }
      this.root.append(nav);
    } else {
      const all = el('p', 'ch-all');
      all.append(link(boardUrl(c.id), `See all ${n}`));
      this.root.append(all);
    }
  }
}

/**
 * The boards of ten rows filled from one request: every leaderboard's
 * first rows, and the ranks of the player's best solves on them.
 */
async function fillSummaries(
  api: ChallengeApi,
  boards: readonly Board[],
  kept: readonly KeptSolve[],
): Promise<void> {
  const challenges = [...new Set(boards.map((b) => b.challenge))];
  const now = Date.now();
  const fresh = challenges.some((c) => freshlySolved(kept, c, now));
  const reply = await api.leaderboards(bestIds(kept, challenges), fresh);
  const all = reply.kind === 'ok' ? allStandingsOf(reply.body, challenges) : null;
  for (const b of boards) {
    const best = bestOf(kept, b.challenge)?.id;
    b.fill(
      all?.boards.get(b.challenge.id) ?? null,
      best === undefined ? undefined : all?.ranks.get(best),
    );
  }
}

/** Every board of the page filled in. */
export function fillBoards(doc: Document = document): void {
  const api = challengeApi(
    apiOriginFor(location.hostname, __SL_CHALLENGE_API__, __SL_CHALLENGE_API_STAGING__),
  );
  const kept = keptSolves(storage());
  const asked = new URLSearchParams(location.search).get('c') ?? '';
  const summaries: Board[] = [];
  for (const root of doc.querySelectorAll<HTMLElement>('[data-ch-board]')) {
    const id = root.dataset.chBoard === '' ? asked : (root.dataset.chBoard ?? '');
    const challenge = challengeById(id, __SL_CHALLENGE_TEST__);
    if (challenge === undefined) {
      const state = el('p', 'ch-state', 'There is no such challenge here. ');
      state.append(link('/challenge/', 'See the challenges'));
      root.replaceChildren(state);
      root.dataset.state = 'unknown';
      continue;
    }
    if (root.hasAttribute('data-paged')) {
      for (const t of doc.querySelectorAll<HTMLElement>('[data-ch-title]')) {
        t.textContent = `${challenge.title} leaderboard`;
      }
      for (const a of doc.querySelectorAll<HTMLAnchorElement>('a[data-ch-play]')) {
        a.href = playUrl(challenge.id);
      }
      doc.title = `${challenge.title} leaderboard · ShapeLogic challenge`;
    }
    const board = new Board(root, challenge, api, kept);
    if (board.paged) {
      void board.loadPage();
    } else {
      summaries.push(board);
    }
  }
  if (summaries.length > 0) {
    void fillSummaries(api, summaries, kept);
  }
}

fillBoards();
