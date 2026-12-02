// SPDX-License-Identifier: GPL-3.0-or-later
//
// The play page's replay (docs/CHALLENGE-PLAN.md, stage 7), at
// /challenge/play/?c=<id>&replay=<solve id>: a recorded solve fetched from
// the API (GET /v1/solves/:id), its name, moves and date (not its time, as
// the leaderboards show none: stage 11), and its
// counted path played on the same board, read only (no piece can be
// dragged), with a transport: Start, Back, Play or Pause, Step, End, a
// slider over the moves and the speed. Each move is drawn along its route
// (stored-solve.ts: the engine's fewestTurns, ported to the rules), as the
// app's playback draws a solution. Download moves gives the path as a
// .slmoves file for the desktop app. A solve that is not there, an API
// that cannot be reached, and a record this page cannot play each say so.

import { PlayBoard } from '../renderer/play/board.ts';
import { movesText } from '../renderer/play/game.ts';
import { byId } from '../renderer/shell/dom.ts';
import { isDarkTheme } from '../renderer/shell/dark-theme.ts';
import { setBoardColor } from '../renderer/shell/piece-colors.ts';
import { apiOriginFor, challengeApi } from './api.ts';
import type { Challenge } from './challenges.ts';
import { boardModel, PLAY_CELL_MIN } from './host.ts';
import { lookOf } from './look.ts';
import { toSlmoves } from './solve-format.ts';
import { dateText, nameText } from './standings.ts';
import { replayableOf, storedSolveOf } from './stored-solve.ts';
import type { Replayable, StoredSolve } from './stored-solve.ts';

/** The app's Sliding board colors for the Light and Dark themes, as page.ts has them. */
const BOARD_LIGHT = '#383838';
const BOARD_DARK = '#c8c8c8';

/** The pause between two moves of the playback at 1×, in milliseconds. */
const GAP_MS = 220;

/** A solve id as the API makes them (site/challenge-api/src/tokens.ts's ID_PATTERN). */
const SOLVE_ID = /^[0-9a-hjkmnp-tv-z]{26}$/;

const wait = (ms: number): Promise<void> =>
  new Promise((resolve) => {
    setTimeout(resolve, ms);
  });

/** One recorded solve played back. */
export class ReplayPage {
  private readonly challenge: Challenge;
  private readonly solveId: string;
  private board: PlayBoard | null = null;
  private solve: StoredSolve | null = null;
  private play: Replayable | null = null;
  /** How many moves the board shows made. */
  private at = 0;
  private playing = false;
  /** Counts what the player asks: a step or a playback whose count is not the newest stops. */
  private run = 0;

  constructor(challenge: Challenge, solveId: string) {
    this.challenge = challenge;
    this.solveId = solveId;
    byId('chMain').hidden = false;
    byId('chPlayBar').hidden = true;
    // the game's buttons and goal beside the board are the game's: the board has the frame,
    // and the Solved line goes over it
    byId('chSide').hidden = true;
    byId('chMain').classList.add('ch-replaying');
    byId('chBoards').before(byId('chLines'));
    byId('chNotes').hidden = true;
    byId('chBoards').hidden = true;
    byId('chReplay').hidden = false;
    byId('chTitle').textContent = `${challenge.title} replay`;
    document.title = `${challenge.title} replay · ShapeLogic challenge`;
    byId('chCredit').hidden = challenge.test === true;
    const board = `/challenge/leaderboard/?c=${encodeURIComponent(challenge.id)}`;
    byId<HTMLAnchorElement>('chRpBoard').href = board;
    byId<HTMLAnchorElement>('chRpPlayIt').href =
      `/challenge/play/?c=${encodeURIComponent(challenge.id)}`;
    void this.load();
  }

  // the solve fetched, read and made ready, or what went wrong said
  private async load(): Promise<void> {
    const state = byId('chReplayState');
    if (!SOLVE_ID.test(this.solveId)) {
      state.textContent = 'There is no such solve here.';
      return;
    }
    const reply = await challengeApi(
      apiOriginFor(location.hostname, __SL_CHALLENGE_API__, __SL_CHALLENGE_API_STAGING__),
    ).solve(this.solveId);
    if (reply.kind === 'unreachable') {
      state.textContent = 'Could not reach the leaderboard: try again later.';
      return;
    }
    if (reply.kind === 'refused') {
      state.textContent = 'There is no such solve here.';
      return;
    }
    const solve = storedSolveOf(reply.body);
    const ready = solve === null ? 'broken' : replayableOf(this.challenge, solve.record);
    if (solve === null || typeof ready === 'string') {
      state.textContent =
        ready === 'version'
          ? 'This solve is of another board or another version of the puzzle, which this page cannot show.'
          : 'This solve cannot be played here.';
      return;
    }
    this.solve = solve;
    this.play = ready;
    state.textContent = '';
    this.show();
  }

  private show(): void {
    const { solve, play } = this;
    if (solve === null || play === null) {
      return;
    }
    // the name in a <bdi> of its own: a right-to-left name would reorder the line around it
    const who = document.createElement('bdi');
    who.textContent = nameText(solve.name);
    byId('chReplayWho').replaceChildren(
      who,
      ` · ${movesText(play.path.length)} · ${dateText(solve.created)}`,
    );
    byId('chBoards').hidden = false;
    byId('chReplayBar').hidden = false;
    byId('chReplayLinks').hidden = false;
    const slider = byId<HTMLInputElement>('chRpSlider');
    slider.max = String(play.path.length);
    this.board = new PlayBoard(
      byId('chBoard'),
      byId('chFrame'),
      {
        // read only: no piece can be picked up
        reach: () => Promise.resolve(null),
        moved: () => undefined,
      },
      { cellMin: PLAY_CELL_MIN, grid: false },
    );
    byId('chBoard').setAttribute('aria-label', 'Board: the solve played back');
    this.theme();
    matchMedia('(prefers-color-scheme: dark)').addEventListener('change', () => {
      this.theme();
    });
    this.wire();
    this.render();
  }

  // the board drawn again in the theme's colors
  private theme(): void {
    if (this.board === null || this.play === null) {
      return;
    }
    setBoardColor(isDarkTheme() ? BOARD_DARK : BOARD_LIGHT);
    // in the look of the solve's own puzzle version (stage 11), if it has one
    const look = this.solve === null ? undefined : lookOf(this.solve.record.puzzle);
    this.board.show(boardModel(this.play.problem, look), this.play.places[this.at] ?? [], 0);
  }

  private wire(): void {
    byId('chRpStart').addEventListener('click', () => {
      this.seek(0);
    });
    byId('chRpEnd').addEventListener('click', () => {
      this.seek(this.play?.path.length ?? 0);
    });
    byId('chRpBack').addEventListener('click', () => {
      void this.step(-1);
    });
    byId('chRpStep').addEventListener('click', () => {
      void this.step(1);
    });
    byId('chRpPlay').addEventListener('click', () => {
      this.toggle();
    });
    byId<HTMLInputElement>('chRpSlider').addEventListener('input', (e) => {
      this.seek(Number((e.currentTarget as HTMLInputElement).value));
    });
    byId('chRpDownload').addEventListener('click', () => {
      this.download();
    });
    document.addEventListener('keydown', (e) => {
      const target = e.target as HTMLElement | null;
      // a control's own keys stay its own
      if (
        e.ctrlKey ||
        e.metaKey ||
        e.altKey ||
        (target !== null && target.closest('input, select, button, a') !== null)
      ) {
        return;
      }
      const n = this.play?.path.length ?? 0;
      const keys: Record<string, () => void> = {
        ArrowLeft: () => void this.step(-1),
        ArrowRight: () => void this.step(1),
        Home: () => {
          this.seek(0);
        },
        End: () => {
          this.seek(n);
        },
        ' ': () => {
          this.toggle();
        },
      };
      const act = keys[e.key];
      if (act !== undefined) {
        e.preventDefault();
        act();
      }
    });
  }

  // the speed asked for
  private pace(): number {
    const v = Number(byId<HTMLSelectElement>('chRpSpeed').value);
    return Number.isFinite(v) && v > 0 ? v : 1;
  }

  /** Shows the position after `at` moves at once, the playback stopped. */
  private seek(at: number): void {
    const { board, play } = this;
    if (board === null || play === null) {
      return;
    }
    this.run++;
    this.playing = false;
    board.stop();
    this.at = Math.max(0, Math.min(play.path.length, Math.round(at)));
    board.place(play.places[this.at] ?? []);
    this.render();
  }

  // one move drawn along its route, forward or back; false when it was cut short
  private async drawMove(dir: 1 | -1, run: number): Promise<boolean> {
    const { board, play } = this;
    if (board === null || play === null) {
      return false;
    }
    const i = dir === 1 ? this.at : this.at - 1;
    const move = play.path[i];
    const route = play.routes[i];
    if (move === undefined || route === undefined) {
      return false;
    }
    const whole = await board.animate(move.movers, route, dir === -1, this.pace());
    if (run !== this.run) {
      return false;
    }
    this.at = dir === 1 ? i + 1 : i;
    board.place(play.places[this.at] ?? []);
    this.render();
    return whole;
  }

  /** One move on or back, the playback stopped. */
  private async step(dir: 1 | -1): Promise<void> {
    const run = ++this.run;
    this.playing = false;
    this.render();
    await this.drawMove(dir, run);
  }

  private toggle(): void {
    if (this.playing) {
      this.run++;
      this.playing = false;
      this.board?.stop();
      // the move cut short stays where it was: the board shows its position again
      this.board?.place(this.play?.places[this.at] ?? []);
      this.render();
      return;
    }
    void this.playOn();
  }

  // the moves played one after another to the solve (from the start when at it)
  private async playOn(): Promise<void> {
    const n = this.play?.path.length ?? 0;
    if (this.at >= n) {
      this.seek(0);
    }
    const run = ++this.run;
    this.playing = true;
    this.render();
    while (run === this.run && this.at < n) {
      const whole = await this.drawMove(1, run);
      if (!whole || run !== this.run) {
        return;
      }
      await wait(GAP_MS / this.pace());
    }
    if (run === this.run) {
      this.playing = false;
      this.render();
    }
  }

  // Download moves: the counted path as a moves file the desktop app opens
  private download(): void {
    const { play } = this;
    if (play === null) {
      return;
    }
    const text = toSlmoves(this.challenge, play.problem, play.path);
    const url = URL.createObjectURL(new Blob([text], { type: 'application/json' }));
    const a = document.createElement('a');
    a.href = url;
    a.download = `${this.challenge.id}-${this.solveId}-${String(play.path.length)}-moves.slmoves`;
    a.hidden = true;
    byId('chReplay').append(a);
    a.click();
    a.remove();
    setTimeout(() => {
      URL.revokeObjectURL(url);
    }, 10_000);
  }

  private render(): void {
    const n = this.play?.path.length ?? 0;
    const at = this.at;
    byId('chRpAt').textContent = `Move ${String(at)} of ${String(n)}`;
    byId<HTMLInputElement>('chRpSlider').value = String(at);
    byId<HTMLInputElement>('chRpSlider').setAttribute(
      'aria-valuetext',
      `Move ${String(at)} of ${String(n)}`,
    );
    byId<HTMLButtonElement>('chRpStart').disabled = at === 0;
    byId<HTMLButtonElement>('chRpBack').disabled = at === 0;
    byId<HTMLButtonElement>('chRpStep').disabled = at >= n;
    byId<HTMLButtonElement>('chRpEnd').disabled = at >= n;
    const play = byId('chRpPlay');
    play.textContent = this.playing ? 'Pause' : 'Play';
    const solved = at === n && n > 0;
    const banner = byId('chSolved');
    banner.hidden = !solved;
    banner.textContent = solved ? `Solved in ${movesText(n)}` : '';
    const board = byId('chBoard');
    board.classList.toggle('solved', solved);
    board.dataset.solved = solved ? '1' : '0';
    board.dataset.at = String(at);
    byId('chLive').textContent = this.playing ? '' : solved ? `Solved in ${movesText(n)}.` : '';
  }
}
