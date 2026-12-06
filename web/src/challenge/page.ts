// SPDX-License-Identifier: GPL-3.0-or-later
//
// The challenge page (docs/CHALLENGE-PLAN.md, stage 4): one challenge's
// board (renderer/play/board.ts over host.ts) and what is around it: the
// move counter (the Solver's count: the record's counted path), Undo, Redo,
// Restart (asked first; always a new game, timed from its first move), Show goal
// (the finished tray, a board of its own beside this one, about a third of
// the width), stacked at the board's top right as in the app's Play (one
// column; columns of three with the goal shown, the goal under them); on a
// phone the counter and a Menu above the board (held upright, the goal
// always under it) or over its tray's corners (held sideways), the rest in
// the menu (layout.ts),
// the line that says a solve past the record limit will
// not be recorded, the line that says solves are recorded and published,
// and the solve: the board says Solved and a live region announces it. The
// game is timed (from the first move to the solve, wall clock, kept in the
// record) but no clock is shown: the congratulations dialog says the solve
// time. The game is kept in localStorage after every action
// (progress.ts), each access in a try/catch: a browser that refuses it
// only loses the game on a reload. A game that can no longer be recorded
// (its log past MAX_LOG, or begun over a year ago: progress.ts's gameFull)
// says so under the counter, and Restart then begins a new one. The page
// follows the system's light or dark theme. The boards wear the puzzle
// version's look when it has one (look.ts, stage 11: the pieces' pictures,
// the tray's floor and border), with no goal outlines and no names; a drag
// carries first while Shift is held, as in the app (there is no Carry
// button since stage 11).
//
// Stage 6, the solves recorded: at a game's first move a start token is
// asked for in the background (api.ts; kept with the game, my-solves.ts),
// and at a solve within the record limit the record is kept as pending and
// sent at once, the congratulations dialog (dialog.ts) saying how it went
// and offering a name once it is recorded. A solve that could not be sent
// stays pending and is sent again by Retry and on the next visit (every
// pending solve, of any challenge, once a load); the dialog opens again for
// this game's. A solve past the limit is neither sent nor kept: the dialog
// says it is not recorded. "Your solve" opens the dialog again. Each solve
// gets a resend key (api.ts), kept and sent with its record every time, so
// a record sent again after a lost reply is answered with its id and edit
// token, timed or not. What localStorage refuses is kept in memory
// (my-solves.ts's withMemory): the start token and the solve's answer last
// as long as the page.

import { PlayBoard } from '../renderer/play/board.ts';
import { movesText, placesAt } from '../renderer/play/game.ts';
import type { Move } from '../renderer/play/game.ts';
import { byId } from '../renderer/shell/dom.ts';
import { setBoardColor } from '../renderer/shell/piece-colors.ts';
import { isDarkTheme } from '../renderer/shell/dark-theme.ts';
import { apiOriginFor, challengeApi, fetchStartToken, newResendKey, sendSolve } from './api.ts';
import type { Challenge } from './challenges.ts';
import { SolveDialog } from './dialog.ts';
import type { DialogView } from './dialog.ts';
import { boardModel, challengeHost, GOAL_CELL_MIN, goalBoard, PLAY_CELL_MIN } from './host.ts';
import { PageLayout } from './layout.ts';
import { lookOf } from './look.ts';
import type { PuzzleLook } from './look.ts';
import {
  keepName,
  keepSolve,
  keepToken,
  keptSolve,
  keptSolves,
  keptToken,
  lastName,
  withMemory,
} from './my-solves.ts';
import type { KeptSolve } from './my-solves.ts';
import { cleanName, NAME_REFUSALS } from './names.ts';
import {
  act,
  canAct,
  countedMoves,
  elapsed,
  freshProgress,
  gameFull,
  progressText,
  recordable,
  restoreProgress,
  storageKey,
} from './progress.ts';
import type { Progress } from './progress.ts';
import { MAX_LOG, moveAction, SOLVE_FORMAT, SOLVE_VERSION, toSlmoves } from './solve-format.ts';
import type { Action, SolveRecord } from './solve-format.ts';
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

/** A kept solve's game, as a key of the solves being sent. */
const gameKey = (s: KeptSolve): string => `${s.challenge}:${s.puzzle}:${String(s.game)}`;

/** What the dialog says when a name was not saved, by the API's reason. */
const NAME_NOT_SAVED: Readonly<Record<string, string>> = {
  edit_token_expired: 'A name can be set only within a day of the solve.',
  bad_edit_token: 'This device cannot name that solve any more.',
  hidden: 'The name of this solve was taken down: it stays Anonymous.',
  name_changes: 'The name of this solve has been changed too often to change again.',
};

/** One challenge played on the page. */
export class ChallengePage {
  private readonly challenge: Challenge;
  private readonly problem: ProblemSnapshot;
  private readonly board: PlayBoard;
  /** The goal beside it (Show goal), drawn only while shown. */
  private readonly goal: PlayBoard;
  private readonly look: PuzzleLook | undefined;
  private goalShown = false;
  /** Where the buttons, the goal and the notes go on this screen. */
  private readonly layout: PageLayout;
  private readonly dialog: SolveDialog;
  /** The player's solves, name and start token: localStorage, and memory for what it refuses. */
  private readonly store = withMemory(storage());
  private readonly api = challengeApi(
    apiOriginFor(location.hostname, __SL_CHALLENGE_API__, __SL_CHALLENGE_API_STAGING__),
  );
  private progress: Progress;
  /** The start token being asked for, for the game in progress. */
  private tokenWork: Promise<void> = Promise.resolve();
  /** The solves being sent now (gameKey), and what the last try of each came to (status). */
  private readonly sending = new Set<string>();
  private readonly lastStatus = new Map<string, number>();

  constructor(challenge: Challenge, problem: ProblemSnapshot) {
    this.challenge = challenge;
    this.problem = problem;
    this.look = lookOf(challenge.puzzle);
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
        moved: (move: Move) => {
          this.act(moveAction(move));
        },
        // a push of a row: its moves logged one by one, k actions
        pushed: (moves: Move[]) => {
          this.actAll(moves.map(moveAction));
        },
      }),
      { cellMin: PLAY_CELL_MIN, grid: false },
    );
    // nothing on the goal's board moves; its drawing's ids are its own
    this.goal = new PlayBoard(
      byId('chGoalBoard'),
      byId('chGoalFrame'),
      {
        reach: () => Promise.resolve(null),
        moved: () => undefined,
      },
      { cellMin: GOAL_CELL_MIN, ids: 'chg-', grid: false },
    );
    this.dialog = new SolveDialog(challenge, {
      saveName: (name) => this.saveName(name),
      retry: () => {
        void this.retry();
      },
      download: () => {
        this.download();
      },
    });
    this.wire();
    byId('chMenuTitle').textContent = challenge.title;
    this.layout = new PageLayout(() => {
      this.showBoards();
    });
    this.layout.apply();
    this.theme();
    matchMedia('(prefers-color-scheme: dark)').addEventListener('change', () => {
      this.theme();
    });
    this.render();
    void this.resume();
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

  // the boards drawn again in the theme's colors
  private theme(): void {
    setBoardColor(isDarkTheme() ? BOARD_DARK : BOARD_LIGHT);
    this.showBoards();
  }

  // the board, and the goal's board while Show goal is on (on a phone
  // always: under the board held upright, in the menu held sideways); the board drawn after the goal's side changed
  // width, which leaves the frame's size as it was (its ResizeObserver would
  // not see it)
  private showBoards(): void {
    const phone = this.layout.mode !== 'wide';
    const shown = this.goalShown || phone;
    byId('chGoalFrame').hidden = !shown;
    byId('chSideGoal').hidden = !this.goalShown || phone;
    byId('chMain').classList.toggle('goal', this.goalShown && !phone);
    this.board.show(boardModel(this.problem, this.look), placesAt(this.progress.game), 0);
    if (shown) {
      const { model, places } = goalBoard(this.problem, this.look);
      this.goal.show(model, places, 0);
    } else {
      this.goal.show(null, [], 0);
    }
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
      this.goalShown = !this.goalShown;
      b.setAttribute('aria-expanded', String(this.goalShown));
      b.textContent = this.goalShown ? 'Hide goal' : 'Show goal';
      this.showBoards();
    });
    byId('chYours').addEventListener('click', () => {
      this.openDialog();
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
      if (!(e.ctrlKey || e.metaKey) || e.altKey || dialog.open || this.dialog.isOpen) {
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

  // Restart always begins a new game: the pieces at the start, a new log, and the time
  // measured again from its first move (the record format's in-game restart, '0', is
  // no longer sent). It has something to do once the game has begun.
  private canRestart(): boolean {
    return this.progress.t0 !== null || this.progress.solved;
  }

  // Restart, once the player says so
  private askRestart(): void {
    const p = this.progress;
    if (!this.canRestart()) {
      return;
    }
    const newGame =
      'A new game: the pieces go back to the start, and the time starts again at the first move.';
    const full = p.solved ? null : gameFull(p, Date.now());
    byId('chConfirmText').textContent =
      full === 'log'
        ? `${newGame} This game has too many actions to be recorded; the new one can be.`
        : full === 'time'
          ? `${newGame} This game began over a year ago, too long ago to be recorded; the new one can be.`
          : newGame;
    byId<HTMLDialogElement>('chConfirm').showModal();
  }

  private restart(): void {
    this.progress = freshProgress(this.problem);
    this.save();
    this.board.place(placesAt(this.progress.game));
    this.render();
  }

  // an action of the player's, logged and kept
  private act(action: Action): void {
    this.actAll([action]);
  }

  // actions of the player's made at once (a push of a row: its moves), each
  // logged as act logs it, so each move at least MIN_MOVE_MS after the one
  // before; kept and drawn once. A move that gives the goal ends the game:
  // the actions after it are not made
  private actAll(actions: readonly Action[]): void {
    const [action] = actions;
    if (action === undefined || !canAct(this.progress, action) || this.board.busy) {
      return;
    }
    const first = this.progress.t0 === null;
    const now = Date.now();
    for (const a of actions) {
      if (!canAct(this.progress, a)) {
        break;
      }
      this.progress = act(this.problem, this.progress, a, now);
    }
    this.save();
    this.board.place(placesAt(this.progress.game));
    this.render();
    const game = this.progress.t0;
    if (first && game !== null) {
      this.askToken(game);
    }
    if (this.progress.solved) {
      byId('chLive').textContent = `Solved in ${movesText(countedMoves(this.progress))}.`;
      void this.solvedNow();
    }
  }

  // the start token of the game begun at `game`, asked for in the background and kept
  private askToken(game: number): void {
    this.tokenWork = fetchStartToken(this.api, this.challenge, game).then((token) => {
      if (token !== null) {
        keepToken(this.store, this.challenge, game, token);
      }
    });
  }

  // the dialog's view of the game on the board, whose solve is `kept` (undefined: none kept)
  private viewOf(kept: KeptSolve | undefined): DialogView {
    const p = this.progress;
    const now = Date.now();
    const base = { moves: countedMoves(p), ms: elapsed(p, now) };
    if (!recordable(this.challenge, p, now)) {
      return { ...base, state: { kind: 'unrecorded', why: gameFull(p, now) ?? 'moves' } };
    }
    if (kept === undefined) {
      return { ...base, state: { kind: 'sending' } };
    }
    switch (kept.state) {
      case 'pending':
        return {
          ...base,
          state: this.sending.has(gameKey(kept))
            ? { kind: 'sending' }
            : { kind: 'unreachable', status: this.lastStatus.get(gameKey(kept)) ?? 0 },
        };
      case 'recorded': {
        const state = {
          kind: 'recorded' as const,
          rank: kept.rank ?? 0,
          total: kept.total ?? 0,
          timed: kept.timed ?? false,
        };
        return { ...base, state: kept.name === undefined ? state : { ...state, name: kept.name } };
      }
      case 'refused':
        return { ...base, state: { kind: 'refused', reason: kept.reason ?? 'unknown' } };
    }
  }

  // the kept solve of the game on the board, if it is solved and one is kept
  private current(): KeptSolve | undefined {
    const game = this.progress.t0;
    return this.progress.solved && game !== null
      ? keptSolve(this.store, this.challenge, game)
      : undefined;
  }

  // a solve just made: the dialog, and the record kept and sent when it is within the limits
  private async solvedNow(): Promise<void> {
    const p = this.progress;
    const game = p.t0;
    if (game === null) {
      return;
    }
    this.dialog.open(this.viewOf(undefined), lastName(this.store));
    if (!recordable(this.challenge, p, Date.now())) {
      return;
    }
    // a solve in the first seconds waits for the start token asked for at the first move
    await this.tokenWork;
    const record: SolveRecord = {
      format: SOLVE_FORMAT,
      version: SOLVE_VERSION,
      challenge: this.challenge.id,
      puzzle: this.challenge.puzzle,
      app: __SL_CHALLENGE_APP__,
      log: [...p.log],
      t: [...p.t],
      // kept with the pending record and sent every time, untimed too (api.ts)
      resendKey: newResendKey(),
    };
    const token = keptToken(this.store, this.challenge, game);
    if (token !== undefined) {
      record.token = token;
    }
    const kept: KeptSolve = {
      challenge: this.challenge.id,
      puzzle: this.challenge.puzzle,
      game,
      moves: countedMoves(p),
      durationMs: p.t.at(-1) ?? 0,
      solvedAt: Date.now(),
      state: 'pending',
      record,
    };
    keepSolve(this.store, kept);
    await this.send(kept);
  }

  // sends a pending solve once, keeps what came of it, and shows it when it is this game's
  private async send(kept: KeptSolve): Promise<void> {
    const key = gameKey(kept);
    if (kept.state !== 'pending' || kept.record === undefined || this.sending.has(key)) {
      return;
    }
    this.sending.add(key);
    this.showIfCurrent(kept);
    let next: KeptSolve;
    try {
      const sent = await sendSolve(this.api, kept.record);
      if (sent.kind === 'recorded') {
        const { id, editToken, rank, total, timed, moves, durationMs } = sent.solve;
        next = {
          ...kept,
          state: 'recorded',
          id,
          editToken,
          rank,
          total,
          timed,
          moves,
          durationMs,
        };
      } else if (sent.kind === 'refused') {
        next = { ...kept, state: 'refused', reason: sent.reason };
        if (sent.id !== undefined) {
          next.id = sent.id;
        }
      } else {
        next = { ...kept, record: sent.record };
        this.lastStatus.set(key, sent.status);
      }
    } finally {
      this.sending.delete(key);
    }
    keepSolve(this.store, next);
    this.showIfCurrent(next);
  }

  // the dialog drawn again when `kept` is the solve of the game on the board
  private showIfCurrent(kept: KeptSolve): void {
    const c = this.challenge;
    if (
      this.progress.solved &&
      kept.challenge === c.id &&
      kept.puzzle === c.puzzle &&
      kept.game === this.progress.t0
    ) {
      this.dialog.render(this.viewOf(kept));
    }
  }

  // on load: every pending solve sent once, this game's first, its dialog open
  private async resume(): Promise<void> {
    const mine = this.current();
    if (mine?.state === 'pending') {
      // the view of a solve not kept yet: being sent
      this.dialog.open(this.viewOf(undefined), lastName(this.store));
    }
    const first = mine === undefined ? '' : gameKey(mine);
    const pending = keptSolves(this.store).filter((s) => s.state === 'pending');
    pending.sort((a, b) => Number(gameKey(b) === first) - Number(gameKey(a) === first));
    for (const s of pending) {
      await this.send(s);
    }
  }

  // Retry: this game's solve sent again
  private async retry(): Promise<void> {
    const mine = this.current();
    if (mine !== undefined) {
      await this.send(mine);
    }
  }

  // "Your solve": the dialog again, for the solved game on the board
  private openDialog(): void {
    if (!this.progress.solved) {
      return;
    }
    const mine = this.current();
    if (mine === undefined && recordable(this.challenge, this.progress, Date.now())) {
      // solved here but never kept: sent now
      void this.solvedNow();
      return;
    }
    this.dialog.open(this.viewOf(mine), lastName(this.store));
  }

  // Save name: checked as the API checks it, then sent
  private async saveName(raw: string): Promise<{ saved: string } | { why: string }> {
    const cleaned = cleanName(raw);
    if ('refused' in cleaned) {
      return { why: NAME_REFUSALS[cleaned.refused] };
    }
    const mine = this.current();
    if (mine?.state !== 'recorded' || mine.id === undefined || mine.editToken === undefined) {
      return { why: 'The solve is not recorded yet.' };
    }
    const reply = await this.api.rename(mine.id, cleaned.name, mine.editToken);
    if (reply.kind === 'ok') {
      const name = typeof reply.body.name === 'string' ? reply.body.name : cleaned.name;
      keepSolve(this.store, { ...mine, name });
      keepName(this.store, name);
      return { saved: name };
    }
    if (reply.kind === 'unreachable') {
      return { why: 'Could not reach the leaderboard: try again.' };
    }
    const message = reply.body.message;
    if (reply.reason === 'name' && typeof message === 'string') {
      return { why: message };
    }
    return { why: NAME_NOT_SAVED[reply.reason] ?? 'The name was not saved.' };
  }

  // Download my moves: the counted path as a moves file the desktop app opens
  private download(): void {
    const g = this.progress.game;
    const text = toSlmoves(this.challenge, this.problem, g.moves.slice(0, g.at));
    const url = URL.createObjectURL(new Blob([text], { type: 'application/json' }));
    const a = document.createElement('a');
    a.href = url;
    a.download = `${this.challenge.id}-${String(g.at)}-moves.slmoves`;
    a.hidden = true;
    byId('chDone').append(a);
    a.click();
    a.remove();
    setTimeout(() => {
      URL.revokeObjectURL(url);
    }, 10_000);
  }

  private render(): void {
    const p = this.progress;
    const moves = countedMoves(p);
    const full = gameFull(p, Date.now());
    const count = `<b>${String(moves)}</b> ${moves === 1 ? 'move' : 'moves'}`;
    byId('chMoves').innerHTML = count;
    byId('chMovesTag').innerHTML = count;
    byId<HTMLButtonElement>('chUndo').disabled = !canAct(p, 'u');
    byId<HTMLButtonElement>('chRedo').disabled = !canAct(p, 'r');
    byId<HTMLButtonElement>('chRestart').disabled = !this.canRestart();
    const over = byId('chOver');
    over.hidden = recordable(this.challenge, p, Date.now());
    over.textContent =
      full === 'log'
        ? `Over ${MAX_LOG.toLocaleString('en-US')} actions: this game will not be recorded. Restart begins a new one`
        : full === 'time'
          ? 'Begun over a year ago: this game will not be recorded. Restart begins a new one'
          : `Over ${String(this.challenge.recordLimit)} moves: this solve will not be recorded`;
    byId('chYours').hidden = !p.solved;
    const solved = byId('chSolved');
    solved.hidden = !p.solved;
    solved.textContent = p.solved ? `Solved in ${movesText(moves)}` : '';
    const board = byId('chBoard');
    board.classList.toggle('solved', p.solved);
    board.dataset.solved = p.solved ? '1' : '0';
  }
}
