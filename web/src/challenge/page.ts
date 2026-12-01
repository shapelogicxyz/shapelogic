// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge page (docs/CHALLENGE-PLAN.md, stage 4): one challenge's
// board (renderer/play/board.ts over host.ts) and what is around it: the
// move counter (the Solver's count: the record's counted path), the timer
// (from the first move to the solve, wall clock), Undo, Redo, Restart
// (asked first), Show goal (the goal's tint and outlines), Carry (Shift's
// job, for touch), the line that says a solve past the record limit will
// not be recorded, the line that says solves are recorded and published,
// and the solve: the board says Solved, the timer stops, and a live region
// announces it. The game is kept in localStorage after every action
// (progress.ts), each access in a try/catch: a browser that refuses it
// only loses the game on a reload. The page follows the system's light or
// dark theme.

import { PlayBoard } from '../renderer/play/board.ts';
import { movesText, placesAt } from '../renderer/play/game.ts';
import type { Move } from '../renderer/play/game.ts';
import { byId } from '../renderer/shell/dom.ts';
import { setBoardColor } from '../renderer/shell/piece-colors.ts';
import { isDarkTheme } from '../renderer/shell/dark-theme.ts';
import type { Challenge } from './challenges.ts';
import { boardModel, challengeHost } from './host.ts';
import {
  act,
  canAct,
  clockText,
  countedMoves,
  elapsed,
  freshProgress,
  logFull,
  progressText,
  recordable,
  restoreProgress,
  storageKey,
} from './progress.ts';
import type { Progress } from './progress.ts';
import { MAX_LOG, moveAction } from './solve-format.ts';
import type { Action } from './solve-format.ts';
import type { ProblemSnapshot } from './snapshot.ts';

/** The app's Sliding board colors for the Light and Dark themes (renderer/shell/prefs.ts's defaults). */
const BOARD_LIGHT = '#383838';
const BOARD_DARK = '#c8c8c8';

/** The page's localStorage, or null where the browser refuses it. */
function storage(): Storage | null {
  try {
    return window.localStorage;
  } catch {
    return null;
  }
}

/** One challenge played on the page. */
export class ChallengePage {
  private readonly challenge: Challenge;
  private readonly problem: ProblemSnapshot;
  private readonly board: PlayBoard;
  private progress: Progress;
  private carry = false;
  private timer = 0;

  constructor(challenge: Challenge, problem: ProblemSnapshot) {
    this.challenge = challenge;
    this.problem = problem;
    this.progress = this.load();
    byId('chMain').hidden = false;
    byId('chTitle').textContent = challenge.title;
    document.title = `${challenge.title} · ShapeLogic challenge`;
    byId('chCredit').hidden = challenge.test === true;
    const limit = String(challenge.recordLimit);
    byId('chRecorded').innerHTML =
      `Solves of up to ${limit} moves are recorded and published on the leaderboard: the moves, their timings, the date, the page's version and the name you give. Nothing else is collected. <a href="/challenge/#privacy">Privacy</a>`;
    this.board = new PlayBoard(
      byId('chBoard'),
      byId('chFrame'),
      challengeHost(problem, {
        places: () => (this.progress.solved ? null : placesAt(this.progress.game)),
        carry: () => this.carry,
        moved: (move: Move) => {
          this.act(moveAction(move));
        },
      }),
    );
    this.wire();
    this.theme();
    matchMedia('(prefers-color-scheme: dark)').addEventListener('change', () => {
      this.theme();
    });
    this.render();
  }

  // the game kept for this challenge and version, or a new one
  private load(): Progress {
    try {
      const text = storage()?.getItem(storageKey(this.challenge)) ?? null;
      const kept = text === null ? null : restoreProgress(this.problem, text);
      if (kept !== null) {
        return kept;
      }
    } catch {
      // storage refused: a new game
    }
    return freshProgress(this.problem);
  }

  private save(): void {
    try {
      storage()?.setItem(storageKey(this.challenge), progressText(this.progress));
    } catch {
      // storage refused or full: the game goes on, unkept
    }
  }

  // the board drawn again in the theme's colors
  private theme(): void {
    setBoardColor(isDarkTheme() ? BOARD_DARK : BOARD_LIGHT);
    this.board.show(boardModel(this.problem), placesAt(this.progress.game), 0);
  }

  private wire(): void {
    byId('chUndo').addEventListener('click', () => {
      this.act('u');
    });
    byId('chRedo').addEventListener('click', () => {
      this.act('r');
    });
    byId('chRestart').addEventListener('click', () => {
      this.askRestart();
    });
    byId('chGoal').addEventListener('click', (e) => {
      const b = e.currentTarget as HTMLElement;
      const on = b.getAttribute('aria-pressed') !== 'true';
      b.setAttribute('aria-pressed', String(on));
      byId('chBoard').classList.toggle('noshades', !on);
      byId('chBoard').classList.toggle('nolines', !on);
    });
    byId('chCarry').addEventListener('click', (e) => {
      this.carry = !this.carry;
      (e.currentTarget as HTMLElement).setAttribute('aria-pressed', String(this.carry));
    });
    const dialog = byId<HTMLDialogElement>('chConfirm');
    byId('chConfirmNo').addEventListener('click', () => {
      dialog.close('no');
    });
    byId('chConfirmYes').addEventListener('click', () => {
      dialog.close('yes');
    });
    dialog.addEventListener('close', () => {
      if (dialog.returnValue === 'yes') {
        this.restart();
      }
      dialog.returnValue = '';
    });
    document.addEventListener('keydown', (e) => {
      if (!(e.ctrlKey || e.metaKey) || e.altKey || dialog.open) {
        return;
      }
      const k = e.key.toLowerCase();
      const action: Action | null =
        k === 'z' ? (e.shiftKey ? 'r' : 'u') : k === 'y' && !e.shiftKey ? 'r' : null;
      if (action !== null) {
        e.preventDefault();
        this.act(action);
      }
    });
  }

  // whether Restart begins a new game (a new log and timer) instead of going on with this
  // one: after a solve, and once the log is too long for any solve of it to be recorded
  private restartIsNewGame(): boolean {
    return this.progress.solved || logFull(this.progress);
  }

  // Restart, once the player says so
  private askRestart(): void {
    const p = this.progress;
    if (!this.restartIsNewGame() && !canAct(p, '0')) {
      return;
    }
    byId('chConfirmText').textContent = p.solved
      ? 'A new game: the pieces go back to the start, and the timer starts again at the first move.'
      : logFull(p)
        ? 'A new game: the pieces go back to the start, and the timer starts again at the first move. This game has too many actions to be recorded; the new one can be.'
        : 'The pieces go back to the start. The timer keeps running, and the moves so far stay in this game’s record.';
    byId<HTMLDialogElement>('chConfirm').showModal();
  }

  private restart(): void {
    if (this.restartIsNewGame()) {
      // the solved game is over, and one with a full log can never be recorded: a new one
      this.progress = freshProgress(this.problem);
      this.save();
      this.board.place(placesAt(this.progress.game));
      this.render();
      return;
    }
    this.act('0');
  }

  // an action of the player's, logged and kept
  private act(action: Action): void {
    if (!canAct(this.progress, action) || this.board.busy) {
      return;
    }
    this.progress = act(this.problem, this.progress, action, Date.now());
    this.save();
    this.board.place(placesAt(this.progress.game));
    this.render();
    if (this.progress.solved) {
      byId('chLive').textContent =
        `Solved in ${movesText(countedMoves(this.progress))}, in ${clockText(elapsed(this.progress, Date.now()))}.`;
    }
  }

  private render(): void {
    const p = this.progress;
    const moves = countedMoves(p);
    byId('chMoves').innerHTML = `<b>${String(moves)}</b> ${moves === 1 ? 'move' : 'moves'}`;
    byId<HTMLButtonElement>('chUndo').disabled = !canAct(p, 'u');
    byId<HTMLButtonElement>('chRedo').disabled = !canAct(p, 'r');
    byId<HTMLButtonElement>('chRestart').disabled = !this.restartIsNewGame() && !canAct(p, '0');
    const over = byId('chOver');
    over.hidden = recordable(this.challenge, p);
    over.textContent = logFull(p)
      ? `Over ${MAX_LOG.toLocaleString('en-US')} actions: this game will not be recorded. Restart begins a new one`
      : `Over ${String(this.challenge.recordLimit)} moves: this solve will not be recorded`;
    const solved = byId('chSolved');
    solved.hidden = !p.solved;
    solved.textContent = p.solved
      ? `Solved in ${movesText(moves)}, in ${clockText(elapsed(p, Date.now()))}`
      : '';
    const board = byId('chBoard');
    board.classList.toggle('solved', p.solved);
    board.dataset.solved = p.solved ? '1' : '0';
    this.tick();
    window.clearInterval(this.timer);
    this.timer = 0;
    if (p.t0 !== null && !p.solved) {
      this.timer = window.setInterval(() => {
        this.tick();
      }, 250);
    }
  }

  // the timer's text, now
  private tick(): void {
    byId('chTime').textContent = clockText(elapsed(this.progress, Date.now()));
  }
}
