// SPDX-License-Identifier: GPL-3.0-or-later
//
// The disassembly player of the Solver workspace (FRONTEND-PLAN.md, stage
// 4). A solution chosen in the list is shown assembled at once: its
// placements (solution.get), each piece drawn as its shape's mesh in the
// placement's transformation (shape.mesh {transformation}, the view's mesh
// cache) at its cell minus that mesh's hotspot, in mesh units
// (extent.ts's cellToMesh), centerd on the result as the poses are. One
// choice's asks are at the engine at a time: a choice made while they are
// waits for their answers, and of those made meanwhile only the newest is
// asked for (holding an arrow key passes over the rest). Once the choice
// rests a moment, its playback is opened (playback.open: a solution
// without its moves is the single pose, steps 0, one path for all): each
// piece's mesh in its assembly orientation and the chosen style is the
// assembled view's mesh of that shape, turn and style while the mesh cache
// still holds what it was built from, else playback.mesh; the poses of the
// steps shown in chunks (playback.poses,
// SAMPLES a step; poses.ts interpolates, slerp for the turns). Play and
// pause, one move back and forward, the jumps to assembled and apart, the
// seek bar and its speed move a time `t` in steps; the pieces are solid,
// wire frames or hidden (the chips) and fade when taken away (the
// setting). From docs/mockup/index.html: `svSelect`, `svSeek`,
// `svTogglePlay`, `svPlayLoop`, `svPlayerSync` and the player's handlers
// in `svWire`. A stacking solution (docs/webui-spec.md, section 9.3) steps
// in transfers (the engine's steps), its discs placed by their centers
// (the original's ensureHotspot) around the board's middle, as the poses
// are, with the board's pegs drawn around them (view3d/board.ts). An
// assembly of one of a Tilted Square tray's other tilts (decision 0056) is
// read with its tilt (solution.get's board): drawn on that board, the
// view's turn and tray its (View3D.setTiltBoard), framed on its box; it has
// no playback (a tilted tray's pieces are not taken apart).

import type {
  BoardLayout,
  MeshStyle,
  Placement,
  ProblemDetail,
  Size,
  SolutionRow,
  TiltSlope,
  Tray,
} from '../../engine/api.generated.ts';
import { isQuietError } from '../../engine/errors.ts';
import { meshArrays, poseArrays } from '../../engine/frames.ts';
import type { Store } from '../state/store.ts';
import { byId } from '../shell/dom.ts';
import { copyColor, shownName } from '../shell/piece-colors.ts';
import type { Rgb3 } from '../shell/piece-colors.ts';
import { prefs } from '../shell/prefs.ts';
import { flash, reportError } from '../shell/status.ts';
import { boardExtent } from '../view3d/board.ts';
import { gridExtent, placedAt } from '../view3d/extent.ts';
import { buildMesh, disposeBuilt } from '../view3d/mesh.ts';
import type { BuiltMesh } from '../view3d/mesh.ts';
import type { MeshReply } from '../view3d/meshcache.ts';
import type { PieceMode, ScenePose, SolutionModel } from '../view3d/solution.ts';
import type { View3D } from '../view3d/view.ts';
import { ChunkLoads, PlaySteps, PoseTrack, SAMPLES } from './poses.ts';
import type { Pose } from './poses.ts';

/** A placed piece of the solution shown. */
export interface PlayerPiece {
  /** The problem's piece number. */
  piece: number;
  shape: string;
  /** S1, or S1.2 for the second copy of a part of several. */
  label: string;
  /** The shape's name as it shows (empty for none). */
  name: string;
  color: Rgb3;
  transformation: number;
  at: [number, number, number];
}

/** What the player tells its workspace. */
export interface PlayerHost {
  readonly store: Store;
  readonly view: View3D;
  /** The problem shown (its parts number the pieces). */
  detail(): ProblemDetail | null;
  /** The player's state changed (the controls, the chips). */
  changed(): void;
  /** Whether an analysis of this session found the solution not to come apart. */
  inseparable(solution: string): boolean;
  /** Whether the solution is still the one chosen, in a row of the list's newest version. */
  current(solution: string): boolean;
  /** A stacking problem's board and the middle its poses are placed around (null: none). */
  board(): { layout: BoardLayout; center: [number, number, number] } | null;
}

/** A mesh the player built: of a shape in a style and turn, from the cached reply (null: a playback.mesh). */
interface Built {
  mesh: BuiltMesh;
  /** `shape:style:transformation`. */
  key: string;
  reply: MeshReply | null;
}

/** The key of a shape's mesh in a style and turn. */
function meshKey(shape: string, style: MeshStyle, transformation: number): string {
  return `${shape}:${style}:${String(transformation)}`;
}

/** How long a choice rests before its playback is opened (arrow keys run through quickly). */
const OPEN_AFTER_MS = 120;
/** The mockup's pace: 1.2 moves a second at 1×. */
const MOVES_PER_SECOND = 1.2;

export class Player {
  /** The solution shown: its problem, row and placements. */
  problem: string | null = null;
  row: SolutionRow | null = null;
  /** The other tilt the solution is of (its row's id is that tilt's), or null. */
  tilt: TiltSlope | null = null;
  /** The board an other tilt's solution lies on, once read (solution.get's). */
  tiltBoard: Tray | null = null;
  pieces: PlayerPiece[] = [];
  /** The open playback, its steps (0: the single pose) and level text. */
  handle: string | null = null;
  steps = 0;
  movesText: string | null = null;
  /** The time shown, in steps. */
  t = 0;
  playing = false;
  speed = 1;
  /** How each piece is shown, by piece number (the chips). */
  readonly modes = new Map<number, PieceMode>();
  private readonly host: PlayerHost;
  private track: PoseTrack | null = null;
  /** The playback's pieces in its order: piece numbers, shapes and their meshes' turns. */
  private playPieces: { piece: number; shape: string; orientation: number }[] = [];
  /** The playback's meshes by piece number and style (an assembled view's mesh among them). */
  private readonly playMeshes = new Map<string, Built>();
  /** The assembled view's meshes, one per shape, style and turn. */
  private assembled: Built[] = [];
  /** The meshes of a solution left, still drawn until the view's model is replaced. */
  private retired: Built[] = [];
  /** Every mesh built and not disposed yet. */
  private readonly owned = new Set<BuiltMesh>();
  /** An assembled view's asks are at the engine; `waiting`: another is to be asked once they are answered. */
  private loading = false;
  private waiting = false;
  private token = 0;
  private generation = -1;
  private openTimer = 0;
  /** The playback's opening: waiting for the choice to rest, or asked for. */
  private opening: 'none' | 'timer' | 'asked' = 'none';
  private raf = 0;
  private readonly loads = new ChunkLoads();
  /** The model shown: 'assembled', or 'playback' once the playback is in. */
  private shown: 'none' | 'assembled' | 'playback' = 'none';
  /** A solution to play once its playback is open. */
  private pendingPlay: string | null = null;

  constructor(host: PlayerHost) {
    this.host = host;
  }

  /** Whether the playback is open and its poses can be shown. */
  get ready(): boolean {
    return this.shown === 'playback';
  }

  /** The solution shown, if any. */
  get solution(): string | null {
    return this.row?.id ?? null;
  }

  /**
   * Shows a solution (null: none): assembled at once, its playback after a
   * moment; with a tilt, an assembly of that other tilt, drawn on its board.
   */
  show(problem: string | null, row: SolutionRow | null, tilt: TiltSlope | null = null): void {
    const store = this.host.store;
    const sameTilt =
      tilt === this.tilt ||
      (tilt !== null &&
        this.tilt !== null &&
        tilt.down === this.tilt.down &&
        tilt.over === this.tilt.over);
    if (tilt === null) {
      // the tray's own tilt in the view again
      this.host.view.setTiltBoard(null);
    }
    if (
      row !== null &&
      problem === this.problem &&
      row.id === this.row?.id &&
      sameTilt &&
      store.generation === this.generation
    ) {
      // the same solution (a re-read list): its row may say more now
      const disassemblyChanged = row.disassembly !== this.row.disassembly;
      this.row = row;
      if (disassemblyChanged) {
        // its moves came or went (an analysis, a delete): open it again
        this.reopen();
      } else if (problem !== null && this.shown !== 'playback' && this.opening === 'none') {
        // its opening was held (the list was changing): open it now
        this.token++;
        this.load();
      }
      return;
    }
    this.close();
    this.problem = problem;
    this.row = row;
    this.tilt = row === null ? null : tilt;
    this.generation = store.generation;
    this.t = 0;
    this.stop();
    if (problem === null || row === null) {
      this.host.view.setSolution(null);
      this.sweep();
      this.mark();
      this.host.changed();
      return;
    }
    this.token++;
    this.load();
    this.host.changed();
  }

  /** Opens the playback again (the moves of the solution changed), keeping the time. */
  reopen(): void {
    const problem = this.problem;
    const row = this.row;
    if (problem === null || row === null) {
      return;
    }
    const t = this.t;
    const tilt = this.tilt;
    this.close();
    this.problem = problem;
    this.row = row;
    this.tilt = tilt;
    this.t = t;
    this.token++;
    this.load();
  }

  /** Forgets the solution and closes its playback (another document drops it engine-side). */
  close(): void {
    this.token++;
    this.waiting = false;
    window.clearTimeout(this.openTimer);
    this.opening = 'none';
    this.stop();
    const h = this.handle;
    if (h !== null && this.generation === this.host.store.generation) {
      this.host.store.engine.call('playback.close', { handle: h }).catch(() => {
        // gone already (another document)
      });
    }
    this.handle = null;
    this.track = null;
    this.steps = 0;
    this.movesText = null;
    this.playPieces = [];
    this.retire();
    this.shown = 'none';
    this.problem = null;
    this.row = null;
    this.tilt = null;
    this.tiltBoard = null;
    this.pieces = [];
    this.loads.clear();
    this.mark();
  }

  // ---- what is drawn ----

  /** The view's style or a piece's chip changed: the meshes again. */
  restyle(): void {
    const problem = this.problem;
    const row = this.row;
    if (problem === null || row === null) {
      return;
    }
    const n = ++this.token;
    if (this.shown === 'playback') {
      void this.showPlayback(n);
    } else {
      this.load();
    }
  }

  /** Cycles a piece's chip: solid → wire frame → hidden. */
  cycle(piece: number): void {
    const m = this.modes.get(piece) ?? 'solid';
    this.modes.set(piece, m === 'solid' ? 'wire' : m === 'wire' ? 'hidden' : 'solid');
    this.restyle();
    this.host.changed();
  }

  /** Every piece solid again (Show all). */
  showAll(): void {
    this.modes.clear();
    this.restyle();
    this.host.changed();
  }

  private mode(piece: number): PieceMode {
    return this.modes.get(piece) ?? 'solid';
  }

  private styleOf(piece: number): MeshStyle {
    return this.mode(piece) === 'wire' ? 'wireframe' : this.host.view.display.style;
  }

  /**
   * Asks for the assembled view of the solution shown: at once, or, while
   * another's asks are at the engine, once they are answered. Then only the
   * newest choice is asked for: those passed over meanwhile ask for nothing
   * (the engine answers in order, so a click waits no longer than it would).
   */
  private load(): void {
    if (this.loading) {
      this.waiting = true;
      return;
    }
    const problem = this.problem;
    const row = this.row;
    if (problem === null || row === null) {
      return;
    }
    this.loading = true;
    void this.loadAssembled(this.token, problem, row).finally(() => {
      this.loading = false;
      if (this.waiting) {
        this.waiting = false;
        this.load();
      }
    });
  }

  private async loadAssembled(n: number, problem: string, row: SolutionRow): Promise<void> {
    const store = this.host.store;
    const snap = store.snapshot;
    const tilt = this.tilt;
    try {
      const got = await store.engine.call('solution.get', {
        problem,
        solution: row.id,
        ...(tilt === null ? {} : { tilt }),
      });
      if (n !== this.token || snap === null) {
        return;
      }
      this.row = got.row;
      if (tilt !== null) {
        // the board it lies on stands for the tray in the view
        this.tiltBoard = got.board ?? null;
        this.host.view.setTiltBoard(this.tiltBoard);
      }
      this.pieces = piecesOf(got.placements, this.host.detail(), store);
      this.host.changed();
      const { extent, centring } = this.frame();
      // a disc is placed by its center (ensureHotspot), as the engine's poses place it
      const discs = snap.grid === 'stacking';
      const cache = this.host.view.meshCache;
      const replies = await Promise.all(
        this.pieces.map((p) =>
          this.mode(p.piece) === 'hidden'
            ? Promise.resolve(null)
            : cache.get(p.shape, this.styleOf(p.piece), snap.revision, p.transformation),
        ),
      );
      if (n !== this.token) {
        return;
      }
      // a mesh built already from the same reply is drawn again (the
      // solution left, copies of a part, a chip's restyle of another piece)
      const before = [...this.assembled, ...this.retired, ...this.playMeshes.values()];
      const fresh: Built[] = [];
      const built: (BuiltMesh | null)[] = replies.map((r, i) => {
        const p = this.pieces[i];
        if (r === null || p === undefined) {
          return null;
        }
        const style = this.styleOf(p.piece);
        const key = meshKey(p.shape, style, p.transformation);
        const same = (b: Built): boolean => b.key === key && b.reply === r;
        let b = fresh.find(same);
        if (b === undefined) {
          b = before.find(same) ?? {
            mesh: this.own(
              buildMesh(meshArrays(r), sizeOf(snap.shapes, p.shape), style, {
                kind: 'shape',
                shape: p.shape,
                revision: snap.revision,
                transformation: p.transformation,
              }),
            ),
            key,
            reply: r,
          };
          fresh.push(b);
        }
        return b.mesh;
      });
      const poses: ScenePose[] = this.pieces.map((p, i) => {
        const size = snap.shapes.find((s) => s.id === p.shape)?.disc ?? 1;
        const hotspot: [number, number, number] = discs
          ? [size, size, 0]
          : [...(replies[i]?.hotspot ?? [0, 0, 0])];
        return {
          t: placedAt(p.at, hotspot, snap.grid, centring),
          q: [0, 0, 0, 1],
          visible: true,
          opacity: 1,
        };
      });
      this.setModel(n, extent, built, 'assembled');
      this.assembled = fresh;
      this.sweep();
      this.host.view.poseSolution(poses);
      if (this.shown !== 'playback') {
        this.shown = 'assembled';
      }
      this.mark();
      if (tilt !== null) {
        // another tilt's assembly has no playback: it is shown as found
        this.host.changed();
        return;
      }
      // the playback once the choice rests
      window.clearTimeout(this.openTimer);
      this.opening = 'timer';
      this.openTimer = window.setTimeout(() => {
        if (n !== this.token) {
          return;
        }
        // not if the list changed meanwhile (the solution may be gone): the
        // list's next reading shows it again
        if (!this.host.current(row.id)) {
          this.opening = 'none';
          return;
        }
        this.opening = 'asked';
        void this.openPlayback(n, problem, row.id);
      }, OPEN_AFTER_MS);
    } catch (e) {
      if (n === this.token && !isQuietError(e)) {
        reportError(e, 'The solution could not be shown');
      }
    }
  }

  private async openPlayback(n: number, problem: string, solution: string): Promise<void> {
    const store = this.host.store;
    try {
      const pb = await store.engine.call('playback.open', { problem, solution });
      if (n !== this.token) {
        store.engine.call('playback.close', { handle: pb.handle }).catch(() => undefined);
        return;
      }
      this.handle = pb.handle;
      this.steps = pb.steps;
      this.movesText = pb.movesText;
      this.playPieces = pb.pieces.map((p) => ({
        piece: p.piece,
        shape: p.shape,
        orientation: p.orientation,
      }));
      this.track = new PoseTrack(pb.pieces.length, pb.steps);
      this.t = Math.min(this.t, pb.steps);
      await this.showPlayback(n);
    } catch (e) {
      if (n === this.token && !isQuietError(e)) {
        reportError(e, 'The disassembly could not be opened');
      }
    } finally {
      if (n === this.token) {
        this.opening = 'none';
      }
    }
  }

  /**
   * Holds a playback not asked for yet (a removal or an abort is about to
   * change the list): the solution may be gone by the time it would be
   * asked for; the list's next reading opens it again if it is still there.
   */
  holdOpen(): void {
    if (this.opening === 'timer') {
      window.clearTimeout(this.openTimer);
      this.opening = 'none';
    }
  }

  // the playback's meshes in their styles and the poses at t
  private async showPlayback(n: number): Promise<void> {
    const store = this.host.store;
    const h = this.handle;
    const track = this.track;
    const snap = store.snapshot;
    if (h === null || track === null || snap === null) {
      return;
    }
    const cache = this.host.view.meshCache;
    const built = await Promise.all(
      this.playPieces.map(async ({ piece, shape, orientation }, i): Promise<BuiltMesh | null> => {
        if (this.mode(piece) === 'hidden') {
          return null;
        }
        const style = this.styleOf(piece);
        const key = `${String(piece)}:${style}`;
        const have = this.playMeshes.get(key);
        if (have !== undefined) {
          return have.mesh;
        }
        // the assembled view's mesh of this shape, turn and style: the same
        // mesh (the engine's playback.mesh is orientedMesh of the piece's
        // shape in its assembly orientation, as shape.mesh {transformation}
        // is; a stacking disc's hotspot, which differs, is not in the
        // geometry), while the cache holds the reply it was built from (no
        // edit dropped it)
        const mk = meshKey(shape, style, orientation);
        const assembled = this.assembled.find(
          (b) =>
            b.key === mk && b.reply !== null && cache.kept(shape, style, orientation) === b.reply,
        );
        if (assembled !== undefined) {
          this.playMeshes.set(key, assembled);
          return assembled.mesh;
        }
        const r = await store.engine.call('playback.mesh', { handle: h, piece: i, style });
        const b = buildMesh(meshArrays(r), sizeOf(snap.shapes, shape), style, {
          kind: 'playback',
          handle: h,
          piece: i,
        });
        if (n !== this.token || this.handle !== h) {
          disposeBuilt(b);
          return null;
        }
        this.playMeshes.set(key, { mesh: this.own(b), key: mk, reply: null });
        return b;
      }),
    ).catch((e: unknown) => {
      if (n === this.token && !isQuietError(e)) {
        reportError(e, 'The pieces could not be drawn');
      }
      return null;
    });
    if (built === null || n !== this.token) {
      return;
    }
    await this.ensureChunks(n, this.t);
    if (n !== this.token) {
      return;
    }
    this.setModel(n, this.frame().extent, built, 'playback');
    this.shown = 'playback';
    // the assembled view's meshes the playback does not draw
    this.assembled = [];
    this.sweep();
    this.pose();
    this.mark();
    this.host.changed();
    if (this.pendingPlay === this.row?.id) {
      this.pendingPlay = null;
      if (this.steps > 0 && !this.playing) {
        this.t = 0;
        this.togglePlay();
      }
    }
  }

  /** What the view frames and what the pieces are centerd on (solutionFrame). */
  private frame(): { extent: [number, number, number]; centring: [number, number, number] } {
    const b = this.tilt === null ? null : this.tiltBoard;
    if (b !== null) {
      // another tilt's board: its box, as the result's is the tray's own
      const extent = gridExtent(this.host.store.snapshot?.grid ?? 'bricks', [
        b.box[0],
        b.box[1],
        1,
      ]);
      return { extent, centring: extent };
    }
    return solutionFrame(this.host.store, this.host.detail(), this.host.board());
  }

  // the model of the view: the pieces in the playback's order or the assembled view's
  private setModel(
    n: number,
    extent: [number, number, number],
    built: (BuiltMesh | null)[],
    kind: 'assembled' | 'playback',
  ): void {
    const byPiece = new Map(this.pieces.map((p) => [p.piece, p]));
    const numbers =
      kind === 'playback' ? this.playPieces.map((p) => p.piece) : this.pieces.map((p) => p.piece);
    const model: SolutionModel = {
      key: `${String(this.generation)}:${this.problem ?? ''}:${this.row?.id ?? ''}:${kind}:${String(n)}`,
      extent,
      result: this.host.detail()?.result ?? null,
      board: this.host.store.snapshot?.grid === 'stacking' ? this.host.board() : null,
      pieces: numbers.map((piece, i) => {
        const p = byPiece.get(piece);
        return {
          piece,
          shape: p?.shape ?? '',
          color: p?.color ?? [1, 1, 1],
          mode: this.mode(piece),
          built: built[i] ?? null,
          ...(p === undefined ? {} : { label: p.label, name: p.name }),
        };
      }),
    };
    this.host.view.setSolution(model);
  }

  // ---- the poses ----

  /** Loads the chunks the pose at `t` needs (and the next one, ahead of play); ChunkLoads.ensure's answer. */
  private async ensureChunks(n: number, t: number): Promise<boolean> {
    const track = this.track;
    const h = this.handle;
    if (track === null || h === null) {
      return false;
    }
    return this.loads.ensure(track, t, (c) => this.loadChunk(n, h, c));
  }

  private async loadChunk(n: number, h: string, c: number): Promise<void> {
    const track = this.track;
    if (track === null) {
      return;
    }
    try {
      const { from, to } = track.range(c);
      const r = await this.host.store.engine.call('playback.poses', {
        handle: h,
        from,
        to,
        samplesPerStep: SAMPLES,
      });
      if (n === this.token && this.track === track) {
        track.add(c, poseArrays(r, 'step'));
      }
    } catch (e) {
      if (n === this.token && !isQuietError(e)) {
        reportError(e, 'The moves could not be read');
      }
    }
  }

  /** Shows the poses at t (loading what they need first). */
  private pose(): void {
    const track = this.track;
    if (track === null || this.shown !== 'playback') {
      return;
    }
    const poses = track.at(this.t, prefs.fade);
    if (poses === null) {
      const n = this.token;
      // tried again only once what it waited for came (see ChunkLoads)
      void this.ensureChunks(n, this.t).then((came) => {
        if (came && n === this.token) {
          this.pose();
        }
      });
      return;
    }
    this.placePoses(poses, true);
    this.mark();
  }

  // the poses in the view; `marks`: also its test attributes (#vp[data-poses]),
  // which are written on a pause, a seek and the end, not every frame of play
  private placePoses(poses: readonly Pose[], marks: boolean): void {
    this.host.view.poseSolution(poses, 'player', marks);
  }

  // ---- playing and seeking (the mockup's svTogglePlay, svSeek, svPlayLoop) ----

  /** Plays from the start once the playback is open (a double-click on a row). */
  playWhenReady(): void {
    const id = this.row?.id;
    if (id === undefined || this.row?.disassembly !== 'tree') {
      return;
    }
    if (this.ready) {
      this.t = 0;
      this.togglePlay();
      return;
    }
    this.pendingPlay = id;
  }

  /** Play or pause; a solution without moves says why it cannot play. */
  togglePlay(): void {
    const row = this.row;
    if (row === null) {
      return;
    }
    if (!this.ready || this.steps === 0) {
      if (this.ready || row.disassembly !== 'tree') {
        flash(noMovesFlash(row, this.host.inseparable(row.id)));
      }
      return;
    }
    this.playing = !this.playing;
    if (this.playing && this.t >= this.steps) {
      this.t = 0;
    }
    this.loop();
    this.mark();
    this.host.changed();
  }

  /** Seeks: 'start', 'end', or one move back (-1) or forward (+1). */
  seek(to: 'start' | 'end' | -1 | 1): void {
    if (this.row === null) {
      return;
    }
    if (!this.ready || this.steps === 0) {
      flash('No disassembly to step through');
      return;
    }
    this.playing = false;
    const s = this.steps;
    this.t =
      to === 'start'
        ? 0
        : to === 'end'
          ? s
          : to < 0
            ? Math.max(0, Math.ceil(this.t - 1e-9) - 1)
            : Math.min(s, Math.floor(this.t + 1e-9) + 1);
    this.pose();
    this.mark();
    this.host.changed();
  }

  /** The seek bar was dragged to a time. */
  scrub(t: number): void {
    if (!this.ready) {
      return;
    }
    this.playing = false;
    this.t = Math.max(0, Math.min(this.steps, t));
    this.pose();
    this.syncBar();
  }

  /** Pauses playback (Esc); true when it was playing. */
  pause(): boolean {
    if (!this.playing) {
      return false;
    }
    this.stop();
    // the frames wrote no test attributes: the pose paused at, with them
    this.pose();
    this.mark();
    this.host.changed();
    return true;
  }

  private stop(): void {
    this.playing = false;
    cancelAnimationFrame(this.raf);
    this.raf = 0;
  }

  private loop(): void {
    cancelAnimationFrame(this.raf);
    if (!this.playing) {
      return;
    }
    let last = performance.now();
    const steps = new PlaySteps();
    const step = (now: number): void => {
      if (!this.playing) {
        return;
      }
      const dt = Math.min(0.1, (now - last) / 1000);
      last = now;
      const track = this.track;
      if (track === null || this.shown !== 'playback') {
        this.raf = requestAnimationFrame(step);
        return;
      }
      const next = Math.min(this.steps, this.t + dt * MOVES_PER_SECOND * this.speed);
      // a chunk not come yet holds the time where it is
      const f = steps.frame(track, this.t, next, prefs.fade);
      if (f.ensure !== null) {
        void this.ensureChunks(this.token, f.ensure);
      }
      if (f.poses === null) {
        this.raf = requestAnimationFrame(step);
        return;
      }
      this.t = f.t;
      const end = this.t >= this.steps;
      if (end) {
        this.playing = false;
      }
      this.placePoses(f.poses, end);
      this.syncBar();
      if (end) {
        this.host.changed();
      } else {
        this.raf = requestAnimationFrame(step);
      }
    };
    this.raf = requestAnimationFrame(step);
  }

  // the seek bar and its label while playing or scrubbing (no re-render)
  private syncBar(): void {
    const bar = document.getElementById('slvMove') as HTMLInputElement | null;
    if (bar !== null) {
      bar.value = String(this.t);
    }
    const lbl = document.querySelector('#splayer .lbl');
    if (lbl !== null) {
      lbl.textContent = `Move ${this.t.toFixed(1)} / ${String(this.steps)}`;
    }
    this.mark();
  }

  /** The player's state, readable from outside (the e2e tests). */
  private mark(): void {
    const el = document.getElementById('splayer');
    if (el === null) {
      return;
    }
    el.dataset.solution = this.row?.id ?? '';
    el.dataset.tilt =
      this.tilt === null ? '' : `${String(this.tilt.down)}:${String(this.tilt.over)}`;
    el.dataset.ready = this.ready ? '1' : '0';
    el.dataset.steps = String(this.steps);
    el.dataset.t = this.t.toFixed(3);
    el.dataset.playing = this.playing ? '1' : '0';
    el.dataset.handle = this.handle ?? '';
    byId('vp').dataset.solutionView = this.shown;
  }

  // a mesh built, owned until a sweep finds it unused
  private own(b: BuiltMesh): BuiltMesh {
    this.owned.add(b);
    return b;
  }

  // the solution's meshes let go: still drawn until the view's model is
  // replaced (a choice shows the solution before it until its own is in),
  // then disposed by the sweep, or drawn again by the next solution
  private retire(): void {
    this.retired.push(...this.assembled, ...this.playMeshes.values());
    this.assembled = [];
    this.playMeshes.clear();
  }

  // the view's model was replaced: disposes the meshes it and the player no longer hold
  private sweep(): void {
    this.retired = [];
    const held = new Set<BuiltMesh>();
    for (const b of [...this.assembled, ...this.playMeshes.values()]) {
      held.add(b.mesh);
    }
    for (const m of this.owned) {
      if (!held.has(m)) {
        disposeBuilt(m);
        this.owned.delete(m);
      }
    }
  }
}

// a shape's size from the snapshot (a cell index is x + X*(y + Y*z))
function sizeOf(shapes: readonly { id: string; size: Size }[], shape: string): Size {
  return shapes.find((s) => s.id === shape)?.size ?? [1, 1, 1];
}

/** The flash of a solution that cannot play (the mockup's svTogglePlay). */
export function noMovesFlash(row: SolutionRow, inseparable: boolean): string {
  if (inseparable) {
    return 'This assembly cannot be taken apart';
  }
  return row.disassembly === 'summary'
    ? 'Only the level was kept — the moves were not stored'
    : 'No disassembly stored — use Analyse disassembly';
}

/** A piece of a problem as the Solver's view draws it. */
export type ProblemPiece = Omit<PlayerPiece, 'transformation' | 'at'>;

/**
 * Every piece of a problem, by number: its shape (pieces are numbered part
 * by part), label and color (the original's per copy).
 */
export function problemPieces(detail: ProblemDetail | null, store: Store): ProblemPiece[] {
  const parts = detail?.parts ?? [];
  const snap = store.snapshot;
  const out: ProblemPiece[] = [];
  for (const part of parts) {
    const i = store.indexOf(part.shape);
    const s = snap?.shapes[i];
    for (let q = 0; q < part.max; q++) {
      out.push({
        piece: out.length,
        shape: part.shape,
        label: (s?.label ?? part.shape) + (part.max > 1 ? `.${String(q + 1)}` : ''),
        name: s === undefined ? '' : shownName(s),
        color: copyColor(s, i, q, snap?.colors ?? []),
      });
    }
  }
  return out;
}

/**
 * What the Solver's view frames (the result's extent, a stacking board's)
 * and what the pieces are centerd on, as an extent (placedAt takes its
 * half): the result's, or twice a stacking board's middle.
 */
export function solutionFrame(
  store: Store,
  detail: ProblemDetail | null,
  board: { layout: BoardLayout; center: [number, number, number] } | null,
): { extent: [number, number, number]; centring: [number, number, number] } {
  const snap = store.snapshot;
  if (snap?.grid === 'stacking' && board !== null) {
    const c = board.center;
    return { extent: boardExtent(board.layout), centring: [2 * c[0], 2 * c[1], 2 * c[2]] };
  }
  const resultId = detail?.result ?? null;
  const result = snap?.shapes.find((s) => s.id === resultId);
  const extent = gridExtent(snap?.grid ?? 'bricks', result?.size ?? [1, 1, 1]);
  return { extent, centring: extent };
}

// the placed pieces of a solution, with where its placements put them
function piecesOf(
  placements: readonly Placement[],
  detail: ProblemDetail | null,
  store: Store,
): PlayerPiece[] {
  const out: PlayerPiece[] = [];
  for (const p of problemPieces(detail, store)) {
    const pl = placements[p.piece];
    if (pl?.placed === true) {
      out.push({
        ...p,
        piece: pl.piece,
        transformation: pl.transformation,
        at: [pl.at[0], pl.at[1], pl.at[2]],
      });
    }
  }
  return out;
}
