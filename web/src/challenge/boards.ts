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
// Each fills in with "Your best" (the player's best recorded solve, from
// the ids this browser kept: my-solves.ts), the rows (rank, name, moves,
// time, date, a link to the replay; the player's own marked), and "No
// solves recorded here yet" or "Leaderboard unavailable" when there are
// none or the API cannot be reached. Every name is drawn as text, never
// as HTML. On a paged board, the elements marked `data-ch-title` and
// `data-ch-play` get the challenge's title and its play link.

import { challengeApi } from './api.ts';
import type { ChallengeApi } from './api.ts';
import { challengeById } from './challenges.ts';
import type { Challenge } from './challenges.ts';
import { keptSolves } from './my-solves.ts';
import type { KeptSolve } from './my-solves.ts';
import { clockText } from './progress.ts';
import {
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
    const name = el('td', 'name', nameText(r.name));
    if (mine.has(r.id)) {
      name.append(el('span', 'you', ' (you)'));
    }
    const time = el('td', r.timed ? 'num' : 'num untimed', clockText(r.durationMs));
    if (!r.timed) {
      time.title =
        'Untimed: the server could not time this solve, so it ranks after the timed solves of its length';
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
  private readonly root: HTMLElement;
  private readonly challenge: Challenge;
  private readonly api: ChallengeApi;
  private readonly rows: number;
  private readonly paged: boolean;
  private readonly page: number;
  private readonly kept: KeptSolve[];
  private readonly best: HTMLParagraphElement = el('p', 'ch-best');
  private readonly state: HTMLParagraphElement = el('p', 'ch-state');

  constructor(root: HTMLElement, challenge: Challenge, api: ChallengeApi) {
    this.root = root;
    this.challenge = challenge;
    this.api = api;
    this.paged = root.hasAttribute('data-paged');
    const asked = Number(root.dataset.rows);
    this.rows =
      Number.isInteger(asked) && asked > 0 ? asked : this.paged ? PAGE_ROWS : SUMMARY_ROWS;
    this.page = this.paged ? pageAsked(new URLSearchParams(location.search).get('page')) : 1;
    this.kept = keptSolves(storage());
    this.best.hidden = true;
    this.state.setAttribute('role', 'status');
    this.state.textContent = 'Loading the leaderboard…';
    root.replaceChildren(this.best, this.state);
    root.dataset.state = 'loading';
  }

  async load(): Promise<void> {
    const c = this.challenge;
    const fresh = freshlySolved(this.kept, c, Date.now());
    const reply = await this.api.leaderboard(c.id, this.rows, (this.page - 1) * this.rows, fresh);
    const standings = reply.kind === 'ok' ? standingsOf(reply.body, c) : null;
    if (standings === null) {
      this.state.textContent = 'Leaderboard unavailable';
      this.root.dataset.state = 'unavailable';
      await this.showBest(undefined);
      return;
    }
    this.show(standings);
    await this.showBest(standings);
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

  // "Your best", with its rank: from the rows shown, else asked for
  private async showBest(s: Standings | undefined): Promise<void> {
    const best = bestOf(this.kept, this.challenge);
    if (best?.id === undefined) {
      return;
    }
    this.best.hidden = false;
    this.best.textContent = bestText(best.moves);
    const row = s?.rows.find((r) => r.id === best.id);
    if (row !== undefined) {
      this.best.textContent = bestText(row.moves, row.rank);
      return;
    }
    if (s === undefined) {
      return;
    }
    const fresh = freshlySolved(this.kept, this.challenge, Date.now());
    const reply = await this.api.rank(best.id, fresh);
    const rank = reply.kind === 'ok' ? reply.body.rank : undefined;
    if (typeof rank === 'number' && Number.isSafeInteger(rank) && rank > 0) {
      this.best.textContent = bestText(best.moves, rank);
    }
  }
}

/** Every board of the page filled in. */
export function fillBoards(doc: Document = document): void {
  const api = challengeApi(__SL_CHALLENGE_API__);
  const asked = new URLSearchParams(location.search).get('c') ?? '';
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
    void new Board(root, challenge, api).load();
  }
}

fillBoards();
