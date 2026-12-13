// SPDX-License-Identifier: GPL-3.0-or-later
//
// Generated from api/*.json by web/tools/gen-api.ts: do not edit. `just app-gen`
// writes it; a unit test fails when it is stale.
//
// Every $defs entry is a named type: types.json's under their own names, an area
// file's too unless another file defines the same name (then the area's name goes
// in front: shape.json's Made is ShapeMade). Methods and Events map each name to
// its params, result and errors. Constraints the types cannot say (patterns,
// ranges) are in the doc comments.

// ---- engine.json: Engine and settings ----

/**
 * A 3x3 matrix by rows: row i times a vector [x, y, z] gives the result's axis i.
 * @minItems 3
 * @maxItems 3
 */
export type Matrix3 = [[number, number, number], [number, number, number], [number, number, number]];

/** How much of the application's log the engine writes (Settings.log). */
export type LogSetting = 'off' | 'info' | 'debug';
/** LogSetting's values, in the schema's order. */
export const LOG_SETTING_VALUES = ['off', 'info', 'debug'] as const satisfies readonly LogSetting[];

export interface Settings {
  /**
   * Undo steps kept (default 25).
   * @minimum 1
   * @maximum 10000
   */
  undoDepth: number;
  /**
   * The threads of a solve when its options do not say; 0 every hardware thread (default).
   * @minimum 0
   * @maximum 256
   */
  threads: number;
  /** The solver when a solve's or analysis's options do not say (default classic). */
  solver: Solver;
  /**
   * Where a sliding search keeps its levels once they outgrow the search memory, in a folder of
   * its own that goes when the search ends, unless the search was paused or stopped on disk (its
   * budget filled, or the disk down to 100 MB and the room to save itself): then it stays, and the
   * next search of the same start carries it on (solve.continue) (the original's
   * SHAPELOGIC_SLIDE_DIR); empty keeps everything in memory and makes the search memory the limit.
   * Default: the user's cache folder's sliding folder.
   */
  slideFolder: string;
  /**
   * The disk those levels may take, in GB (SHAPELOGIC_SLIDE_DISK_GB); 0, the default: half the
   * free space, at most 200 GB. More than the disk has room for is held to its free space but a
   * reserve (2 GB or a twentieth of it). On macOS the free space counts what the system frees on
   * demand, as Finder does.
   * @minimum 0
   * @maximum 1000000
   */
  slideDiskGB: number;
  /**
   * The most those levels may take in percent of the size of slideFolder's disk; 0, the default:
   * no such limit. With slideDiskGB as well, the smaller counts; held to the free space as
   * slideDiskGB is (decision 0050).
   * @minimum 0
   * @maximum 100
   */
  slideDiskPercent: number;
  /**
   * The free space a sliding search leaves on slideFolder's disk, in GB: it stops, saved, before
   * the free space would fall below it (and the room it needs for its next level); 0, the default:
   * only its own reserve of 100 MB (decision 0050).
   * @minimum 0
   * @maximum 1000000
   */
  slideMinFreeGB: number;
  /**
   * A folder on another disk (a network share, say) that a sliding search which keeps every level
   * moves its old levels to (decision 0050): those it keeps only to trace its path back, once 4
   * levels old, copied there as it runs (synced, the size and the end checked, then the first copy
   * deleted once no saved state names it), in a folder named as its folder in slideFolder. What
   * the search compares against stays in slideFolder; a search with a window of levels
   * (SlidingOptions.efficiency) moves nothing unless slideOffloadWhenFull. Between two levels the
   * search waits for the copies when slideFolder's disk is short of room (solve.progress
   * slidePhase offloading). A paused search's state names each level where it is, so
   * solve.continue reads them there whatever this setting is then; with that folder not there the
   * saved search is kept and nothing is searched. The path is traced back reading the levels
   * there. The engine never makes this folder: one that is not there, or that is on slideFolder's
   * disk (as a network share's mount point is once the share is gone), moves nothing. Empty, the
   * default: nothing is moved.
   */
  slideOffloadFolder: string;
  /**
   * The most the levels a sliding search moved to slideOffloadFolder may take there, in GB; 0, the
   * default: no such limit. Once full, the older levels stay in slideFolder.
   * @minimum 0
   * @maximum 1000000
   */
  slideOffloadDiskGB: number;
  /**
   * The most they may take there in percent of the size of slideOffloadFolder's disk; 0, the
   * default: no such limit.
   * @minimum 0
   * @maximum 100
   */
  slideOffloadDiskPercent: number;
  /**
   * The free space the levels moved leave on slideOffloadFolder's disk, in GB; 0, the default: 2
   * GB or a twentieth of what was free when the search began.
   * @minimum 0
   * @maximum 1000000
   */
  slideOffloadMinFreeGB: number;
  /**
   * Whether a sliding search with a window of levels (SlidingOptions.efficiency) whose disk in
   * slideFolder has no room for its next level moves its window's older levels to
   * slideOffloadFolder instead of stopping (decision 0054): each end's levels before its newest,
   * only as many as the room lacks (waited for: solve.progress slidePhase offloading; those the
   * level after will lack moved while it is made), never an end's newest level, read there in
   * order from then on, so that each level takes longer by what reading them over the network
   * takes (about 1.5 to 2 times over a 1 Gb network share). A paused search's state (BTSLSV07)
   * names each where it is: solve.continue reads them there whatever this setting is then. False,
   * the default: such a search stops, saved, and solve.status's slideDiskStop says whether this
   * would let it go on. A search that keeps every level moves its old levels whether or not.
   */
  slideOffloadWhenFull: boolean;
  /**
   * Where a stacking solve's Panex search saves itself, in a folder per puzzle (the original's
   * SHAPELOGIC_PANEX_DIR): a paused stacking solve is its saved search there, which solve.continue
   * carries on (also after the engine or the document ended), solve.start and solve.abort throw
   * away, solve.status describes, and the paused solve's export and import carry. Empty saves
   * nothing (a search that outgrows its memory then finds its path by solving halves again).
   * Default: the user's cache folder's panex folder.
   */
  panexFolder: string;
  /**
   * The disk a saved search's levels may take, in GB (SHAPELOGIC_PANEX_DISK_GB); 0, the default:
   * half the free space, at most 200 GB. The fuller it gets, the fewer levels are kept and the
   * longer finding the path at the end takes. More than the disk has room for is held to its free
   * space but a reserve, as slideDiskGB is.
   * @minimum 0
   * @maximum 1000000
   */
  panexDiskGB: number;
  /**
   * The memory the sliding and stacking searches running at once share, in GB; 0, the default:
   * half the machine's memory (engine.info's memoryBytes), at least 2 GB. Each search running gets
   * an equal part, which shrinks when another starts and grows when one ends; a sliding search
   * moves older levels to its files to keep to it, a stacking search stops at it (decision 0028).
   * A change reaches the searches already running. It decides every solve's memory: a solve's
   * highMemory plays no part, and a note of a search that ran out of memory or disk names Settings
   * ▸ Solver.
   * @minimum 0
   * @maximum 1000000
   */
  searchMemoryGB: number;
  /**
   * Write a line on the engine's log stream (stderr) for each thing that helps to understand
   * afterwards what happened, for the app's log file: a file opened or saved, or not and why; a
   * solve started (the problem by its label and name, `P5 "Board 1"`; its options; the solver it
   * runs; the threads it runs with and, for a sliding or stacking solve, the search memory and
   * disk, automatic ones as the amounts they come to), paused, continued, aborted, and how its
   * runs ended; the settings changed; what the sliding searches told (the key each start layout's
   * search runs in and what that means for its speed, a saved search carried on and how deep, one
   * that could not be and why, a stop at the disk budget); every call that failed. Each line is
   * `shapelogic_engine: LEVEL: Event: text`, LEVEL one of DEBUG, INFO, WARN, ERROR, and Event what
   * happened in a few capitalised words (`File Opened`, `Solve Paused`). `off` (the default)
   * writes only what went wrong in a notification or an analysis; `info` every line but DEBUG;
   * `debug` also the sliding searches' step by step lines (each level done: its width, the
   * arrangements visited, the disk used against its budget and the space free; each save of the
   * search's state and what it names; a saved search read back, file by file; the levels thinned
   * out to make room).
   */
  log: LogSetting;
}

// ---- explore.json: Explorers ----

export interface NodeParam {
  handle: MovementExplorerHandle;
  /** @minimum 0 */
  node: number;
}

// ---- export.json: Exports ----

/**
 * One parameter of a grid's STL mesher (stlExporter_c's getParameterName, getParameterType,
 * getParameter of a new exporter, getParameterTooltip).
 */
export interface StlParameter {
  /**
   * The original's label: Unit Size, Unit Size Y, Unit Size Z, Bevel, Offset, Interior chamfers,
   * then this core's Uniform bevels and Unit Beveled (the uniform mesher, both off by default); on
   * the sphere grid Sphere radius, Connection radius, Curvature radius, Offset, Recursions, Inner
   * radius, Hole diameter, Square Hole.
   */
  name: string;
  /**
   * The field: any number, a number of 0 or more, a whole number of 0 or more, or a check box (1
   * on, 0 off).
   */
  type: 'number' | 'positiveNumber' | 'positiveInteger' | 'switch';
  default: number;
  tooltip: string;
}

/**
 * One value per parameter of the document's grid, in export.stlParameters' order (another count:
 * invalid_argument). Default: the defaults.
 * @maxItems 16
 */
export type StlValues = number[];

// ---- merge.json: Merging puzzle files ----

/**
 * What an item is about. solutions (a matched problem's saved solutions and what its solve left),
 * games (its game played by hand), settings (its stored Solver settings) and pausedSolves (its
 * solve paused in either puzzle) belong to a problem's item (`parent`); other is no longer given
 * (what a file holds that this version does not read is the list's `unrecognized`, which no item
 * is about).
 */
export type MergeSection =
  | 'shapes'
  | 'colors'
  | 'pictures'
  | 'problems'
  | 'solutions'
  | 'games'
  | 'notes'
  | 'settings'
  | 'pausedSolves'
  | 'rodSets'
  | 'other';
/** MergeSection's values, in the schema's order. */
export const MERGE_SECTION_VALUES = ['shapes', 'colors', 'pictures', 'problems', 'solutions', 'games', 'notes', 'settings', 'pausedSolves', 'rodSets', 'other'] as const satisfies readonly MergeSection[];

/**
 * How the two puzzles stand on an item: only the open one (A) has it, only B, both alike, both but
 * differently.
 */
export type MergeStatus = 'onlyA' | 'onlyB' | 'equal' | 'different';
/** MergeStatus's values, in the schema's order. */
export const MERGE_STATUS_VALUES = ['onlyA', 'onlyB', 'equal', 'different'] as const satisfies readonly MergeStatus[];

/**
 * What a merge does with an item: keepA (the open puzzle's stays), takeB (B's replaces it, in
 * place), keepBoth (B's is added beside it), union (solutions: these and those of B that this
 * puzzle lacks), join (notes: these, then B's), add and skip (an item only B has: added or left
 * out).
 */
export type MergeChoice = 'keepA' | 'takeB' | 'keepBoth' | 'union' | 'join' | 'add' | 'skip';
/** MergeChoice's values, in the schema's order. */
export const MERGE_CHOICE_VALUES = ['keepA', 'takeB', 'keepBoth', 'union', 'join', 'add', 'skip'] as const satisfies readonly MergeChoice[];

/**
 * The choices made, each item at most once; an item left out keeps its default (MergeItem.choice).
 * Only items with choices, and only those choices: else invalid_argument.
 */
export type MergeChoiceList = ({
  /**
   * The item's key.
   * @minimum 0
   */
  item: number;
  choice: MergeChoice;
})[];

/**
 * The data a file holds that this version of ShapeLogic does not read or use (written by another
 * program that uses the .xmpuzzle format, such as BurrTools, or by a newer ShapeLogic), which it
 * keeps and saves back unchanged.
 */
export interface MergeUnrecognized {
  /**
   * Each unknown attribute and each unknown element is one; 0: the file has none.
   * @minimum 0
   */
  pieces: number;
  /**
   * The pieces as XML in the elements they stand in (of those only the start and end tags, with a
   * shape's or a problem's name and a comment with its label; each level indented two spaces):
   * what a page shows as text. Empty with no pieces.
   */
  text: string;
}

/**
 * Whose unrecognized data (MergePlan.unrecognized) the merged puzzle keeps: `a` the open puzzle's
 * (default true; false removes it, in the merge's step), `b` B's (default false; true brings it in
 * where it stood: into the puzzle, the shapes and problems both have, and with the parts and
 * solutions of B added, none twice).
 */
export interface MergeKeepUnrecognized {
  a?: boolean;
  b?: boolean;
}

/**
 * The saved solutions of a matched problem with the same definition in both puzzles, by what the
 * solver tells apart: only here, only there, in both; staleB those of B that no longer fit their
 * pieces (found before the pieces were changed; a merge takes them as they are); fullerB those in
 * both whose copy in B holds more of its take-apart (a merge keeps the fuller copy).
 */
export interface MergeSolutionCounts {
  /** @minimum 0 */
  onlyA: number;
  /** @minimum 0 */
  onlyB: number;
  /** @minimum 0 */
  common: number;
  /** @minimum 0 */
  staleB: number;
  /** @minimum 0 */
  fullerB: number;
}

/** One line of the list: a part both puzzles have, or one only one has. */
export interface MergeItem {
  /**
   * Names the item in its list (its place in `items`).
   * @minimum 0
   */
  key: number;
  section: MergeSection;
  status: MergeStatus;
  /**
   * The part in the open puzzle: a shape's, a color's, a rod set's or a problem's id (a problem's
   * also on its solutions, game, settings and paused solve items); absent where it has none, and
   * for pictures and the notes.
   */
  a?: ShapeId | ColorId | RodSetId | ProblemId;
  /** The part in B, by the side document's ids (merge.shapeMesh draws a shape of it), as `a`. */
  b?: ShapeId | ColorId | RodSetId | ProblemId;
  /**
   * The problem item a solutions, game, settings or paused solve item belongs to.
   * @minimum 0
   */
  parent?: number;
  /** "Shape “Heart”", "Problem “Board 2”", "Color C3". */
  subject: string;
  /** "3 cells differ", "here 3, there 5; 2 in common"; may be empty. */
  detail: string;
  /**
   * The choices the item allows; empty when there is nothing to choose (an item only A has, an
   * equal one, one that cannot be taken: its detail says why).
   */
  choices: MergeChoice[];
  /** The default choice; keepA where there is none to make. */
  choice: MergeChoice;
  /**
   * The items (keys) this one cannot be taken from B without: the shapes a problem names, the
   * colors a shape's cells and a problem's rules use, the pictures a shape shows, a problem's rod
   * set; only those this puzzle does not have the same.
   */
  needs: number[];
  /** A solutions item of two problems with the same definition. */
  solutions?: MergeSolutionCounts;
  warnings: string[];
}

/**
 * The list of what differs. Items come in the order Colors, Pictures, Shapes, Rod sets, Problems
 * (each followed by its settings, solutions, game and paused solve), Notes, so that an item comes
 * after those it needs; within a section this puzzle's parts in its order, then those only B has
 * in B's.
 */
export interface MergePlan {
  /** The document's revision the list is of. */
  revision: Revision;
  /** B's file name, as the words name it. */
  otherName: string;
  /** Why nothing can be merged (the grids or the trays differ); `items` is then empty. */
  refusal?: string;
  items: MergeItem[];
  /**
   * What each file holds that this version does not read (`a` the open puzzle's, `b` B's): no item
   * is about it; merge.preview and merge.apply keep the open puzzle's and leave out B's unless
   * `keepUnrecognized` says otherwise.
   */
  unrecognized: {
    a: MergeUnrecognized;
    b: MergeUnrecognized;
  };
}

/**
 * What a merge adds, or replaces, by kind; takeAparts: the solutions both have that come in B's
 * copy, which holds more of its take-apart (counted under added only).
 */
export interface MergeCounts {
  /** @minimum 0 */
  shapes: number;
  /** @minimum 0 */
  colors: number;
  /** @minimum 0 */
  pictures: number;
  /** @minimum 0 */
  rodSets: number;
  /** @minimum 0 */
  problems: number;
  /** @minimum 0 */
  solutions: number;
  /** @minimum 0 */
  takeAparts: number;
  /** @minimum 0 */
  games: number;
  /** @minimum 0 */
  notes: number;
  /** @minimum 0 */
  settings: number;
}

/** What a merge with the choices would do. */
export interface MergePreview {
  /**
   * "Adds 3 shapes, 2 problems, 41 solutions; replaces 1 shape; leaves 2 differences as they are."
   */
  summary: string;
  /**
   * Every item with choices and its choice once the needs are resolved: the choices sent, the
   * defaults of those not sent, and what a chosen item pulled in.
   */
  choices: MergeChoiceList;
  /** The items taken though not chosen, because a chosen one needs them. */
  pulledIn: number[];
  /** The name each part of B added under a name this puzzle uses gets. */
  names: ({
    /** @minimum 0 */
    item: number;
    name: string;
  })[];
  /** "Problem “Board 1” of Bob.xmpuzzle is added as “Board 1 (Bob)”". */
  renames: string[];
  /** What of this puzzle a takeB replaces, and what follows from it. */
  replaces: string[];
  /**
   * The different items left as this puzzle has them.
   * @minimum 0
   */
  differencesLeft: number;
  added: MergeCounts;
  replaced: MergeCounts;
}

/** What merge.apply did. */
export interface MergeOutcome {
  revision: Revision;
  /** False when the merge changed nothing: no undo step, the revision as it was. */
  changed: boolean;
  /** The preview's summary of the choices as resolved. */
  summary: string;
  /** As it was done (the preview's, but for the solutions in `notMerged`). */
  added: MergeCounts;
  replaced: MergeCounts;
  /** The shapes added, in the order added. */
  shapes: ShapeId[];
  /** The problems added, in the order added. */
  problems: ProblemId[];
  /**
   * The solutions the merge brought, by problem (a problem added whole has all of its solutions
   * here), in the list's order.
   */
  solutions: ({
    problem: ProblemId;
    solutions: SolutionId[];
  })[];
  /**
   * The problems whose game played by hand the merge set (a problem added with its game among
   * them): a page that holds the games reads them again (document.playStates). Undo of the merge
   * gives back the games it replaced.
   */
  games: ProblemId[];
  /**
   * Solutions of B left out because they could not be told to fill the same cells over this
   * puzzle's shapes.
   * @minimum 0
   */
  notMerged: number;
  /**
   * What the merge did that the list did not say: "Problem “Board 1”: the solve counted 5
   * solutions; the merge keeps 7".
   */
  notes: string[];
}

// ---- playback.json: Playback ----

export interface Poses {
  /** @minimum 0 */
  samples: number;
  /** @minimum 0 */
  pieces: number;
  frame: Frame;
}

// ---- problem.json: Problems ----

export interface ProblemProblemParam {
  problem: ProblemId;
}

export interface ProblemShape {
  problem: ProblemId;
  shape: ShapeId;
}

export interface ProblemMade {
  problem: ProblemId;
  revision: Revision;
}

// ---- shape.json: Shapes and cells ----

export interface ShapeParam {
  shape: ShapeId;
}

export interface ShapeMade {
  shape: ShapeId;
  revision: Revision;
}

export interface CellsChanged {
  revision: Revision;
  /**
   * Cells changed; 0 leaves no undo step.
   * @minimum 0
   */
  changed: number;
}

// ---- sliding.json: Sliding puzzles ----

export interface FolderParam {
  /**
   * A saved search's folder right in the engine's slideFolder (slide-…), its full path, as
   * solve.searchFolders gives it; another is refused (invalid_argument).
   * @minLength 1
   */
  folder: string;
}

/**
 * What a pause kept of the move it cut short (SLIDE-PAUSE-KEEP-WORK-PLAN, group D): the passes
 * done of a move made in parts and the blocks done of the pass it halted, beside the saved state.
 */
export interface HalfBuilt {
  /** The saved search's folder, as given. */
  folder: string;
  /**
   * The move: the saved search's two ends' depths, and one (as SolveProgress.slideMove numbers
   * it).
   * @minimum 1
   */
  move: number;
  /** The end whose newest level the move expands. */
  end: 'start' | 'goal';
  /**
   * What it takes on the disk and dropping it frees: partial.bin and the files it names that no
   * other name holds.
   * @minimum 0
   */
  bytes: number;
  /**
   * The passes the move is made in (SlidingOptions.parts; 1: at once).
   * @minimum 1
   */
  passes: number;
  /**
   * The finished passes kept.
   * @minimum 0
   */
  passesDone: number;
  /**
   * Of the pass the pause halted, the arrangements of the level it had expanded (0: only finished
   * passes kept).
   * @minimum 0
   */
  blockKeys: number;
  /**
   * The arrangements of the level the move expands; each pass expands them all.
   * @minimum 0
   */
  levelKeys: number;
  /**
   * The share of the move's expansion kept: (passesDone × levelKeys + blockKeys) / (passes ×
   * levelKeys).
   * @minimum 0
   * @maximum 1
   */
  share: number;
}

/**
 * A position of a problem's pieces: for each piece of sliding.playStart's list, the lowest corner
 * of its cells on the board.
 * @maxItems 65536
 */
export type PlayPlaces = Cell[];

/**
 * A shift [dx, dy, dz] in cells.
 * @minItems 3
 * @maxItems 3
 */
export type SlideShift = [number, number, number];

/** One move of a game played by hand. */
export interface PlayMove {
  /**
   * The pieces that move as one, by their places in sliding.playStart's list.
   * @minItems 1
   */
  movers: number[];
  by: SlideShift;
}

/**
 * The rules of a game that the problem does not fix, each off when left out: SlidingOptions' of
 * the same names. The engine does not read the problem's stored solver settings for them.
 */
export interface PlayRules {
  /** A piece may carry what is nested in its outline. */
  nestedSlides?: boolean;
  /** And what is partly nested in it; implies nestedSlides. */
  partialNested?: boolean;
  /** On a board more than one layer deep, a piece may also move up and down. */
  verticalMoves?: boolean;
}

/**
 * A cell [x, y, z] of a start/goal shape, y up; [x, y] is on its first layer (z = 0).
 * @minItems 2
 * @maxItems 3
 */
export type TrayCell = number[];

/**
 * A size [x, y, z] in cells; [x, y] is one layer.
 * @minItems 2
 * @maxItems 3
 */
export type TraySize = number[];

// ---- solution.json: Solutions ----

export interface SolutionParam {
  problem: ProblemId;
  solution: SolutionId;
  tilt?: TiltSlope;
}

export interface AnalyseProgress {
  active: boolean;
  /** @minimum 0 */
  total: number;
  /** @minimum 0 */
  done: number;
  /**
   * Taken apart so far (the others do not come apart).
   * @minimum 0
   */
  separated: number;
  /** Ended before it was through (stopped, or by an internal error). */
  stopped: boolean;
  /** What an internal error on the analysis's thread said; what was done before it stays. */
  failure: string | null;
  current: TakeApartProgress | null;
}

/** The groups of similar saved solutions (solution.swaps). */
export interface SwapsFound {
  /** The list they are of. */
  solutionsVersion: SolutionsVersion;
  /**
   * The saved solutions compared.
   * @minimum 0
   */
  total: number;
  /**
   * The solutions that would go: total less the groups.
   * @minimum 0
   */
  remove: number;
  /**
   * Every saved solution, group by group, each group in the order asked and the groups by their
   * first; a group's first stays.
   */
  groups: SolutionId[][];
  /** One for each solution that would go, in the order asked. */
  removed: SwapRemoved[];
}

/**
 * Why a solution is in its group: it is like another solution of the group (the first, or one that
 * leads there link by link), seen as it is or turned, but for one to limit pieces. No piece: the
 * same solution turned, which a list saved with more copies kept than the stored Solver settings
 * say can hold.
 */
export interface SwapRemoved {
  solution: SolutionId;
  like: SolutionId;
  /**
   * like is seen as in a mirror: turned by a mirror, or, a flat result (one cell thick on the cube
   * grid), turned over.
   */
  mirrored: boolean;
  /** like is turned, not mirrored. */
  turned: boolean;
  /**
   * The pieces of solution that lie otherwise, in the problem's piece order: one moved, two
   * swapped, three rearranged.
   */
  pieces: SwapPiece[];
}

export interface SwapPiece {
  /** The shape's label (S1...). */
  label: string;
  /** The shape's name; may be empty. */
  name: string;
}

export interface AnalyseEvent {
  problem: ProblemId;
  /** @minimum 0 */
  total: number;
  /** @minimum 0 */
  done: number;
  /** @minimum 0 */
  separated: number;
  /** Ended before it was through (stopped, or by an internal error). */
  stopped: boolean;
  /** What an internal error on the analysis's thread said; null otherwise. */
  failure: string | null;
}

// ---- solve.json: Solving ----

export interface SolveProblemParam {
  problem: ProblemId;
}

export interface Launch {
  problem: ProblemId;
  options?: SolveOptions;
}

// ---- stacking.json: Stacking puzzles ----

/** A rod set's rules to change (RodSet's fields; absent ones stay). */
export interface Rules {
  /**
   * @minimum 1
   * @maximum 16
   */
  rodCount?: number;
  growHeight?: boolean;
  /**
   * @minimum 1
   * @maximum 64
   */
  definedHeight?: number;
  sizeMatters?: boolean;
  distanceMatters?: boolean;
  panexColumns?: boolean;
  pocketColumn?: boolean;
  /**
   * @minimum 1
   * @maximum 64
   */
  pocketHeight?: number;
  outsideChannel?: boolean;
}

export interface Rod {
  /** 'rod 2' or 'the pocket column', as the original's messages name it. */
  name: string;
  pocket: boolean;
  /** Where it stands along the board: rod r at r, the pocket at -1. */
  position: number;
  /**
   * The discs it holds: a Panex column one more than its height.
   * @minimum 0
   */
  capacity: number;
}

/**
 * A position of a game: each rod of the board (the pocket column last), its discs bottom to top by
 * their numbers (stacking.playStart's discs).
 * @maxItems 64
 */
export type PlayStacks = number[][];

/**
 * A stacking with where its discs rest: each rod's discs bottom to top, each with its number and
 * the height it rests at (on a plain rod its place from the bottom; in a Panex column where its
 * size lets it fall to, the bridge being the column's height).
 */
export type PlayResting = (({
  /** @minimum 0 */
  disc: number;
  z: number;
})[])[];

/** One transfer: the top disc of rod 'from' onto rod 'to'. */
export interface PlayTransfer {
  /** @minimum 0 */
  from: number;
  /** @minimum 0 */
  to: number;
}

// ---- tray.json: Tilted trays ----

/** A board the tray gives and a shift that gives it (tray.set with placement custom). */
export interface PlacedBoard {
  shiftX: number;
  shiftY: number;
  /**
   * Its whole cells.
   * @minimum 0
   */
  whole: number;
}

/** A board of a fit and what was found on it. */
export interface FitBoard {
  shiftX: number;
  shiftY: number;
  /** @minimum 0 */
  whole: number;
  /** The board was tried to the end: assemblies is its count. */
  counted: boolean;
  /**
   * The assemblies of the pieces on it; of the board under way, or the one a fit was stopped on,
   * those found so far.
   * @minimum 0
   */
  assemblies: number;
}

export interface FitProgress {
  active: boolean;
  /** False when the boards are not every one there is (tray.placements). */
  complete: boolean;
  /** @minimum 0 */
  total: number;
  /**
   * Boards tried to the end.
   * @minimum 0
   */
  done: number;
  /**
   * How far the solve of the board under way is.
   * @minimum 0
   * @maximum 1
   */
  current: number;
  /** Ended before every board was tried (stopped, or by an error). */
  stopped: boolean;
  /**
   * What ended it early, when it was no stop: a solve that could not start, or an internal error.
   */
  failure: string | null;
  /** The boards in tray.placements' order. */
  boards: FitBoard[];
}

export interface FitEvent {
  problem: ProblemId;
  /** False when the boards are not every one there is (tray.placements). */
  complete: boolean;
  /** @minimum 0 */
  total: number;
  /**
   * Boards tried to the end.
   * @minimum 0
   */
  done: number;
  /**
   * How far the solve of the board under way is.
   * @minimum 0
   * @maximum 1
   */
  current: number;
  /** Ended before every board was tried (stopped, or by an error). */
  stopped: boolean;
  /**
   * What ended it early, when it was no stop: a solve that could not start, or an internal error.
   */
  failure: string | null;
  /** The boards in tray.placements' order. */
  boards: FitBoard[];
}

export interface TiltsProgress {
  active: boolean;
  /**
   * The other tilts there are: tilts' length.
   * @minimum 0
   */
  total: number;
  /**
   * The tilts finished, those kept from an earlier try with them.
   * @minimum 0
   */
  done: number;
  /**
   * How far the solve of the board under way is.
   * @minimum 0
   * @maximum 1
   */
  current: number;
  /** Ended before every tilt was finished (stopped, or by an error). */
  stopped: boolean;
  /**
   * What ended it early, when it was no stop: a solve that could not start, or an internal error.
   */
  failure: string | null;
  /**
   * Every other tilt of the tray, as ProblemSummary.otherTilts has them: the one under way running
   * (the board under way is its tried plus one, of its boards).
   */
  tilts: OtherTilt[];
}

export interface TiltsEvent {
  problem: ProblemId;
  /**
   * The other tilts there are: tilts' length.
   * @minimum 0
   */
  total: number;
  /**
   * The tilts finished, those kept from an earlier try with them.
   * @minimum 0
   */
  done: number;
  /**
   * How far the solve of the board under way is.
   * @minimum 0
   * @maximum 1
   */
  current: number;
  /** Ended before every tilt was finished (stopped, or by an error). */
  stopped: boolean;
  /**
   * What ended it early, when it was no stop: a solve that could not start, or an internal error.
   */
  failure: string | null;
  /**
   * Every other tilt of the tray, as ProblemSummary.otherTilts has them: the one under way running
   * (the board under way is its tried plus one, of its boards).
   */
  tilts: OtherTilt[];
}

// ---- types.json: Shared definitions ----

/**
 * A shape, stable while the document is open.
 * @pattern ^s[1-9][0-9]*$
 */
export type ShapeId = string;

/**
 * A constraint color.
 * @pattern ^c[1-9][0-9]*$
 */
export type ColorId = string;

/**
 * A problem; also names its solve and its analysis.
 * @pattern ^p[1-9][0-9]*$
 */
export type ProblemId = string;

/**
 * A stacking puzzle's rod set (a board), stable while the document is open.
 * @pattern ^r[1-9][0-9]*$
 */
export type RodSetId = string;

/**
 * A saved solution, unique within its problem.
 * @pattern ^sol[1-9][0-9]*$
 */
export type SolutionId = string;

/**
 * A playback opened by playback.open.
 * @pattern ^pb[1-9][0-9]*$
 */
export type PlaybackHandle = string;

/**
 * An assembly explorer opened by explore.openAssembly.
 * @pattern ^ax[1-9][0-9]*$
 */
export type AssemblyExplorerHandle = string;

/**
 * A movement explorer opened by explore.openMovements.
 * @pattern ^mx[1-9][0-9]*$
 */
export type MovementExplorerHandle = string;

/**
 * The document's revision; every change increments it.
 * @minimum 0
 */
export type Revision = number;

/**
 * A problem's game played by hand (the Play tab's), as the page sends it (document.setPlayState)
 * and the file keeps it (the problem's <play moves at>): the front end's text, which the engine
 * only keeps and writes, at most 16 MiB with no control characters other than tab and line breaks,
 * its CR LF and lone CR kept as LF (as a file read back gives them); its count of moves (those
 * taken back with Undo among them) and the move the board shows, at most `moves`.
 */
export interface PlayGame {
  /** @minLength 1 */
  text: string;
  /**
   * @minimum 0
   * @maximum 16777216
   */
  moves: number;
  /**
   * @minimum 0
   * @maximum 16777216
   */
  at: number;
}

/**
 * A problem's live game (document.playStates): PlayGame's fields, `moves` and `at` absent when not
 * known (a game a file of v2.3 kept: its text alone), and `saved` when it is the game the file has
 * (by text and count of moves; the move shown aside).
 */
export interface PlayState {
  problem: ProblemId;
  /** @minLength 1 */
  text: string;
  /**
   * @minimum 0
   * @maximum 16777216
   */
  moves?: number;
  /**
   * @minimum 0
   * @maximum 16777216
   */
  at?: number;
  saved: boolean;
}

/**
 * How document.save wrote a problem whose solve was running, or stood paused at the save point
 * asked for: from the solve's save copy, taken while the run went on, never by pausing or stopping
 * it. For the words of whoever saved. The document stays unsaved while such a run goes on (the
 * file is behind it at once; document.changes says what the file holds of the solve), but for kind
 * now.
 */
export interface SavedSolve {
  problem: ProblemId;
  /**
   * What the file holds of the solve. move: a sliding run that searches its starts, the solve as
   * it stands with its search as of the last move it finished (move): the assembler's position,
   * the starts still to search (the one under search first), the solutions, counts and moves'
   * times so far; the search goes on, and saves itself in its folder at the end of the move under
   * way, so that the folder holds it at least as far as the file says; the file opened later
   * carries the search on from wherever its folder has got to. now: no run was active, the solve
   * having paused at the save point asked for (solve.savePoint) and for nothing else: written as
   * it stands, nothing behind (solve.continue then carries it on). savePoint: the solve as at its
   * last pause or save point, where this run began: what the run has found since is not in the
   * file. beforeRun: a stacking run, the problem as before the run; its search is the one in its
   * folder (panexFolder), which a solve.continue of the file carries on while the folder is there.
   * left: without the solve, the problem as it was before this Solve (with the results of an
   * earlier solve where Solve had not dropped them yet), the run having no save point behind it
   * yet, or being aborted; never a state solving without its position.
   */
  kind: 'move' | 'now' | 'savePoint' | 'beforeRun' | 'left';
  /**
   * Kind move: the last move the search under way had finished (0: none yet). Null while that
   * search takes its saved search up (the file then holds the solve as the searches before it left
   * it), and for the other kinds.
   * @minimum 0
   */
  move: number | null;
  /**
   * How long the run had been going, in milliseconds: for savePoint, beforeRun and left, how old
   * what the file holds of the solve is; for move, the run's time, which the file's time used
   * counts; 0 for now.
   * @minimum 0
   */
  ageMs: number;
  /**
   * The assemblies the problem written counts (0 where it does not know).
   * @minimum 0
   */
  assemblies: number;
  /**
   * The solutions it counts (0 where it does not know).
   * @minimum 0
   */
  solutions: number;
  /**
   * The solutions in its list.
   * @minimum 0
   */
  saved: number;
  /**
   * Kind savePoint or left of an assembly run (classic, Crowell; on a sliding puzzle a run that
   * does not search its starts, Assemble Only or a count): why the file holds no save point taken
   * for the save, from the estimate the run's progress tells (savePointMs) as the copy was taken.
   * long: a save point would have taken 3 minutes or more; unknown: how long one would take is not
   * known yet (fewer than 5 take-aparts finished in the solve's runs since Solve, and some under
   * way or waiting); overran: one was asked for (solve.savePoint) and is not reached yet;
   * preparing: the run has not begun to search. Null for the other kinds, for a sliding run that
   * searches its starts and a stacking run, for a run that is stopping, and where a save point
   * would have taken under 3 minutes and none was asked for.
   */
  why: 'long' | 'unknown' | 'overran' | 'preparing' | null;
}

/**
 * The result of a mutating call: the revision after it (unchanged when the call changed nothing).
 */
export interface Changed {
  revision: Revision;
}

/** No result. */
export type Empty = Record<string, never>;

/**
 * A color, #rrggbb (the engine writes lower case).
 * @pattern ^#[0-9a-fA-F]{6}$
 */
export type Rgb = string;

/**
 * A cell [x, y, z] in the grid's own coordinates.
 * @minItems 3
 * @maxItems 3
 */
export type Cell = [number, number, number];

/**
 * A size [x, y, z].
 * @minItems 3
 * @maxItems 3
 */
export type Size = [number, number, number];

/**
 * A point [x, y] of a layer drawing, y up.
 * @minItems 2
 * @maxItems 2
 */
export type Point2 = [number, number];

/**
 * The grid of a puzzle, fixed for its life. hexagonal (hexagonal prisms in rows) and cairo (prisms
 * on the Cairo pentagonal tiling) are this program's own (file type numbers 7 and 8): assembled
 * and taken apart, with movement checks derived from their cells (decision 0025).
 */
export type Grid =
  | 'bricks'
  | 'prisms'
  | 'spheres'
  | 'rhombic'
  | 'tetraOcta'
  | 'sliding'
  | 'stacking'
  | 'hexagonal'
  | 'cairo';
/** Grid's values, in the schema's order. */
export const GRID_VALUES = ['bricks', 'prisms', 'spheres', 'rhombic', 'tetraOcta', 'sliding', 'stacking', 'hexagonal', 'cairo'] as const satisfies readonly Grid[];

/** Complete (ShapeLogic), or Fast (Crowell): Andrew Crowell's take-apart. */
export type Solver = 'classic' | 'crowell';
/** Solver's values, in the schema's order. */
export const SOLVER_VALUES = ['classic', 'crowell'] as const satisfies readonly Solver[];

/**
 * The one solver of sliding puzzles, the Sliding Puzzle Solver: no limit on the arrangements it
 * visits (it keeps its older levels on disk and spreads each over threads), so it finds the fewest
 * moves or proves there is no solution. The original's Fast and Deep solvers, which stopped at
 * 250,000 and 1,000,000 arrangements, are not offered.
 */
export type SlidingSolver = 'sliding';
/** SlidingSolver's values, in the schema's order. */
export const SLIDING_SOLVER_VALUES = ['sliding'] as const satisfies readonly SlidingSolver[];

/**
 * The Stacking Solver (the fewest rod transfers: the Panex search whenever the puzzle fits it,
 * which pauses, carries on and saves itself, else a search of its own) or the Panex Solver (the
 * Panex search alone, for rod sets with Panex columns; a puzzle it cannot take is refused with its
 * reason).
 */
export type StackingSolver = 'stacking' | 'panex';
/** StackingSolver's values, in the schema's order. */
export const STACKING_SOLVER_VALUES = ['stacking', 'panex'] as const satisfies readonly StackingSolver[];

/** decision 0004; 'stopping' is an active state with a stop requested (SolveProgress.stage). */
export type SolveState =
  | 'idle'
  | 'preparing'
  | 'assembling'
  | 'draining'
  | 'paused'
  | 'finished'
  | 'error';
/** SolveState's values, in the schema's order. */
export const SOLVE_STATE_VALUES = ['idle', 'preparing', 'assembling', 'draining', 'paused', 'finished', 'error'] as const satisfies readonly SolveState[];

/**
 * What a solve is doing; search is a sliding puzzle's search from a start to the goal, or a
 * stacking puzzle's from its start stacking (SolveProgress.searched, searchDepth, searchTraced,
 * panexSearch).
 */
export type SolveStage =
  | 'idle'
  | 'prepare'
  | 'reduce'
  | 'assemble'
  | 'disassemble'
  | 'stopping'
  | 'paused'
  | 'done'
  | 'error'
  | 'search';
/** SolveStage's values, in the schema's order. */
export const SOLVE_STAGE_VALUES = ['idle', 'prepare', 'reduce', 'assemble', 'disassemble', 'stopping', 'paused', 'done', 'error', 'search'] as const satisfies readonly SolveStage[];

/**
 * What the problem holds of solving: nothing, a started solve (maybe paused), a finished one, or
 * counts lost by an edit.
 */
export type ProblemState = 'unsolved' | 'solving' | 'solved' | 'unknown';
/** ProblemState's values, in the schema's order. */
export const PROBLEM_STATE_VALUES = ['unsolved', 'solving', 'solved', 'unknown'] as const satisfies readonly ProblemState[];

export type CellState = 'fixed' | 'variable';
/** CellState's values, in the schema's order. */
export const CELL_STATE_VALUES = ['fixed', 'variable'] as const satisfies readonly CellState[];

/** The grid editor's tools; paint changes only the color of non-empty cells. */
export type CellTool = 'fixed' | 'variable' | 'erase' | 'paint';
/** CellTool's values, in the schema's order. */
export const CELL_TOOL_VALUES = ['fixed', 'variable', 'erase', 'paint'] as const satisfies readonly CellTool[];

/**
 * Mirror or span axes.
 * @maxItems 3
 */
export type Axes = ('x' | 'y' | 'z')[];

/**
 * A button of the tool tabs; what the numbered ones do depends on the grid (shape.taskSet gives
 * each one's group and label).
 */
export type ShapeTask =
  | 'nudge0'
  | 'nudge1'
  | 'nudge2'
  | 'nudge3'
  | 'nudge4'
  | 'nudge5'
  | 'rotate6'
  | 'rotate7'
  | 'rotate8'
  | 'rotate9'
  | 'rotate10'
  | 'rotate11'
  | 'flip12'
  | 'flip13'
  | 'flip14'
  | 'prune'
  | 'insideFixed'
  | 'outsideFixed'
  | 'insideVariable'
  | 'outsideVariable'
  | 'insideDecolor'
  | 'outsideDecolor'
  | 'double'
  | 'triple'
  | 'toOrigin'
  | 'center'
  | 'minimize'
  | 'nudge27'
  | 'nudge28'
  | 'nudge29'
  | 'nudge30'
  | 'nudge31'
  | 'nudge32'
  | 'fillHoles'
  | 'gridScale';
/** ShapeTask's values, in the schema's order. */
export const SHAPE_TASK_VALUES = ['nudge0', 'nudge1', 'nudge2', 'nudge3', 'nudge4', 'nudge5', 'rotate6', 'rotate7', 'rotate8', 'rotate9', 'rotate10', 'rotate11', 'flip12', 'flip13', 'flip14', 'prune', 'insideFixed', 'outsideFixed', 'insideVariable', 'outsideVariable', 'insideDecolor', 'outsideDecolor', 'double', 'triple', 'toOrigin', 'center', 'minimize', 'nudge27', 'nudge28', 'nudge29', 'nudge30', 'nudge31', 'nudge32', 'fillHoles', 'gridScale'] as const satisfies readonly ShapeTask[];

/**
 * The 3D view's bevelled cells, the same closed with the wire-frame faces flagged, flat faces with
 * edge lines, the STL export's mesh at the view's own parameters, or the uniform mesher's solid
 * (every edge of the piece chamfered to one width whatever its angle, concave edges too;
 * neighboring cells joined by flat strips, so the checker alone shows the cells; closed; on the
 * sphere grid the drawing mesh). The STL style is (the original's "Draw pieces like STL export":
 * gap 0.02 and bevel 0.05 of a cell with the interior chamfers, the sphere grid's balls at two
 * recursions; closed; the flat mesh where the mesher fails). The STL style's cell faces carry the
 * checker flag, as the others', and bevels are flagged 16; the original drew it in one color. It
 * is made with the Manifold library on the prism, rhombic and tetra-octa grids and takes a while
 * for large shapes (seconds in a release build).
 */
export type MeshStyle = 'drawing' | 'wireframe' | 'flat' | 'stl' | 'uniform';
/** MeshStyle's values, in the schema's order. */
export const MESH_STYLE_VALUES = ['drawing', 'wireframe', 'flat', 'stl', 'uniform'] as const satisfies readonly MeshStyle[];

export type ChangeKind =
  | 'shapes'
  | 'colors'
  | 'problems'
  | 'solutions'
  | 'notes'
  | 'rodSets'
  | 'tray';
/** ChangeKind's values, in the schema's order. */
export const CHANGE_KIND_VALUES = ['shapes', 'colors', 'problems', 'solutions', 'notes', 'rodSets', 'tray'] as const satisfies readonly ChangeKind[];

/** What an edit of shapes threw away of one problem's results (document.changed's dropped). */
export interface DroppedResults {
  problem: ProblemId;
  /**
   * Saved solutions removed.
   * @minimum 0
   */
  solutions: number;
  /**
   * A solve started and not finished (paused, or saved so in the file) was reset: the next Solve
   * starts anew.
   */
  paused: boolean;
  /**
   * That solve's time spent, in milliseconds (0 when not paused).
   * @minimum 0
   */
  ms: number;
  /**
   * That sliding or stacking search's depth in moves; 0 when unknown or not paused.
   * @minimum 0
   */
  depth: number;
}

/**
 * What an entry of document.changes is about: a file merged in (merge.apply), heading the lines of
 * the solutions it brought that the saved file does not have; solutions the saved file does not
 * have; what a solve found beside them; a solve that runs, a paused search and what carries it on,
 * or a saved search that nothing in the document finds any more (one the saved file's paused solve
 * alone finds, which Save would leave behind; one of a solve since undone); a game played by hand
 * the file does not have, or the file's game set aside; solutions taken apart or their take-aparts
 * removed; the file's solutions removed; a problem added, removed, or its definition (name,
 * pieces, result, groups, color rules), its starts, goals or stacks, its stored Solver settings
 * changed; a shape added, removed, or changed (cells, name, weight, color), its pictures, a
 * board's border; a color added, removed or changed; the notes; the tray; the rod sets; a list in
 * another order; whatever else the file holds; what opening the file dropped or converted (opened,
 * of the subject "File": each loss of the open report, severity removed, its text the Repair's;
 * each conversion and a BurrTools file, severity edit), listed until a save writes it.
 */
export type ChangeEntryKind =
  | 'merge'
  | 'solutions'
  | 'solve'
  | 'search'
  | 'game'
  | 'gameRemoved'
  | 'disassemblies'
  | 'solutionsRemoved'
  | 'problemAdded'
  | 'problemRemoved'
  | 'problem'
  | 'layout'
  | 'solverSettings'
  | 'shapeAdded'
  | 'shapeRemoved'
  | 'shape'
  | 'images'
  | 'border'
  | 'colorAdded'
  | 'colorRemoved'
  | 'color'
  | 'notes'
  | 'tray'
  | 'rodSets'
  | 'order'
  | 'other'
  | 'opened';
/** ChangeEntryKind's values, in the schema's order. */
export const CHANGE_ENTRY_KIND_VALUES = ['merge', 'solutions', 'solve', 'search', 'game', 'gameRemoved', 'disassemblies', 'solutionsRemoved', 'problemAdded', 'problemRemoved', 'problem', 'layout', 'solverSettings', 'shapeAdded', 'shapeRemoved', 'shape', 'images', 'border', 'colorAdded', 'colorRemoved', 'color', 'notes', 'tray', 'rodSets', 'order', 'other', 'opened'] as const satisfies readonly ChangeEntryKind[];

/**
 * What becomes of an entry of document.changes: lost, Don't Save throws away what took computing
 * or playing (of a search entry: the saved search is left with nothing to carry it on, by Don't
 * Save, by Save or by either: its text says which); removed, Save takes it out of the file; edit,
 * an edit; minor, only an order or a number.
 */
export type ChangeSeverity = 'lost' | 'removed' | 'edit' | 'minor';
/** ChangeSeverity's values, in the schema's order. */
export const CHANGE_SEVERITY_VALUES = ['lost', 'removed', 'edit', 'minor'] as const satisfies readonly ChangeSeverity[];

/**
 * What document.changes compares with: opened, the file as opened or last saved; new, a new, empty
 * puzzle (the list is what was added); imported, another program's file (no ShapeLogic file holds
 * it yet); converted, a puzzle converted to another grid (the file holds the puzzle it was);
 * importedPaused, a paused solve file opened; rescued, the file a rescue copy was of, by the base
 * the copy carried; rescuedUnknown, a rescue copy reopened without it: the changes are not known
 * in detail (one entry says so).
 */
export type ChangeOrigin =
  | 'opened'
  | 'new'
  | 'imported'
  | 'converted'
  | 'importedPaused'
  | 'rescued'
  | 'rescuedUnknown';
/** ChangeOrigin's values, in the schema's order. */
export const CHANGE_ORIGIN_VALUES = ['opened', 'new', 'imported', 'converted', 'importedPaused', 'rescued', 'rescuedUnknown'] as const satisfies readonly ChangeOrigin[];

/**
 * Who wrote the file a document was opened from, by the version in it and what it holds (decision
 * 0062): current, a release no newer than this one (its version is X.Y.Z), or a document no file
 * was read for; newer, a later release (what this one does not know may be in it);
 * olderShapeLogic, a ShapeLogic before 2.4 (version 1 or 2, with what only ShapeLogic writes);
 * burrTools, BurrTools or a ShapeLogic before 2.1 that wrote what BurrTools writes.
 */
export type FileOrigin = 'current' | 'newer' | 'olderShapeLogic' | 'burrTools';
/** FileOrigin's values, in the schema's order. */
export const FILE_ORIGIN_VALUES = ['current', 'newer', 'olderShapeLogic', 'burrTools'] as const satisfies readonly FileOrigin[];

/**
 * The question the first save over a file asks before it writes (the front end's): burrTools, a
 * BurrTools file (or an early ShapeLogic's), which the save writes in ShapeLogic's format; newer,
 * a newer version's file, which may lose what this version does not know.
 */
export type FirstSave = 'burrTools' | 'newer';
/** FirstSave's values, in the schema's order. */
export const FIRST_SAVE_VALUES = ['burrTools', 'newer'] as const satisfies readonly FirstSave[];

/**
 * What opening the file repaired (Repair): problems or shapes given the uid the file lacked; a
 * sliding puzzle's starts held as cell colors (BurrTools' layout) made start marks; starts and
 * goals on the shapes moved to their problems (an older layout); starts and goals on shapes no
 * problem uses dropped; pictures missing from the file taken off their shapes; pictures the file
 * holds taken off their shapes, broken (refused, a part shown that misses them, an attribute that
 * cannot be read, past the most a stack holds); a tilted tray on a grid other than Brick dropped;
 * a stacking puzzle's missing board added; a solve time given in seconds alone kept in
 * milliseconds; a paused sliding search's moves listed without times; a paused solve's waiting
 * entries without an assembly dropped, those that hold something else and those that hold nothing;
 * a game played by hand longer than any game dropped; results at other tilts unreadable or given
 * twice dropped; a problem's result or goal naming no shape cleared; data this version does not
 * know dropped (a newer version's, counted by element or attribute); shapes fitted to the tray; a
 * tray no shape fits dropped; sliding boards moved above the pieces; starts and goals of pieces
 * moved past the 255th shape dropped; results at other tilts of a puzzle without a tray dropped.
 */
export type RepairKind =
  | 'problemUids'
  | 'shapeUids'
  | 'slideColorStarts'
  | 'shapeStarts'
  | 'shapeMarksDropped'
  | 'picturesDropped'
  | 'picturesLost'
  | 'trayOffGrid'
  | 'stackingBoard'
  | 'secondsOnly'
  | 'slideTimesPadded'
  | 'pendingDropped'
  | 'emptyPendingDropped'
  | 'gameDropped'
  | 'otherTiltsDropped'
  | 'shapeRefsCleared'
  | 'unknownDropped'
  | 'trayRefit'
  | 'trayDropped'
  | 'boardsMoved'
  | 'slideMarksLost'
  | 'otherTiltsCleared';
/** RepairKind's values, in the schema's order. */
export const REPAIR_KIND_VALUES = ['problemUids', 'shapeUids', 'slideColorStarts', 'shapeStarts', 'shapeMarksDropped', 'picturesDropped', 'picturesLost', 'trayOffGrid', 'stackingBoard', 'secondsOnly', 'slideTimesPadded', 'pendingDropped', 'emptyPendingDropped', 'gameDropped', 'otherTiltsDropped', 'shapeRefsCleared', 'unknownDropped', 'trayRefit', 'trayDropped', 'boardsMoved', 'slideMarksLost', 'otherTiltsCleared'] as const satisfies readonly RepairKind[];

/**
 * What a repair is: cleanup, the data was missing or broken and is now what the file should have
 * held (nothing the file holds is lost: what is dropped is a reference to what the file does not
 * have, or an entry that holds nothing); loss, something the file holds is dropped, which a save
 * removes from the file; conversion, BurrTools' layout written in ShapeLogic's.
 */
export type RepairClass = 'cleanup' | 'loss' | 'conversion';
/** RepairClass's values, in the schema's order. */
export const REPAIR_CLASS_VALUES = ['cleanup', 'loss', 'conversion'] as const satisfies readonly RepairClass[];

/**
 * One repair opening the file made (Document::openReport): the front end shows `text` and works
 * nothing out.
 */
export interface Repair {
  kind: RepairKind;
  cls: RepairClass;
  /**
   * How many things it repaired (problems, shapes, boards, pieces of data); 1 for a repair that
   * has no count.
   * @minimum 1
   */
  count: number;
  /**
   * What was repaired, a line without a final period ("2 problems given a uid"); a loss ends
   * saying a save removes it from the file.
   */
  text: string;
}

/**
 * One line of document.changes: the front end shows `subject`: `text` and works nothing out. The
 * ids are of the parts it is about that the document still has.
 */
export interface ChangeEntry {
  kind: ChangeEntryKind;
  severity: ChangeSeverity;
  /**
   * What it is about, as the lists name it ("Problem “Board 1”", "Shape S3", "Notes"); of several
   * entries made one, "12 shapes". At most 80 bytes.
   */
  subject: string;
  /**
   * What changed ("1 solution found (212 moves)", "cells and name changed"). At most 160 bytes.
   */
  text: string;
  problem?: ProblemId;
  shape?: ShapeId;
  color?: ColorId;
  /**
   * How many edits of the part can be undone back to the saved state; absent when none or not
   * known.
   * @minimum 1
   */
  edits?: number;
  /**
   * A game's count of moves, when known.
   * @minimum 0
   */
  moves?: number;
  /**
   * Of a search saved in the cache folders (a paused solve's, or one nothing in the document finds
   * any more): its folders' full paths (those in the cache folder, then those in an offload
   * folder).
   */
  folders?: string[];
  /**
   * With `folders`: the bytes of their files.
   * @minimum 0
   */
  bytes?: number;
}

/** document.changes's answer: how the document differs from its saved state. */
export interface UnsavedChanges {
  /** The document's revision the answer is of. */
  revision: Revision;
  /** The document has unsaved changes: the snapshot's `dirty` or `playUnsaved`. */
  dirty: boolean;
  /**
   * Dirty, and nothing is listed: changes made and undone (an edit and its reverse; a solve
   * undone, unless its saved search is still in the cache folders, which is a search entry). Never
   * of a state no file holds (imported, converted, importedPaused).
   */
  sameAsSaved: boolean;
  origin: ChangeOrigin;
  /**
   * At most the limit asked: the lost ones first (by problem), then the removed ones, the edits
   * and the minor ones, each in the lists' order.
   */
  entries: ChangeEntry[];
  /**
   * How many entries the limit left out.
   * @minimum 0
   */
  more: number;
  /**
   * Of those, how many are lost.
   * @minimum 0
   */
  moreLost: number;
}

/**
 * A counter the problem moves on every change of its saved list (a solution added, removed,
 * re-sorted or edited), kept while the document is open: solution.page and solve.solutionsAdded
 * carry it, so pages read at one value belong together and a client knows when to page again.
 * @minimum 0
 */
export type SolutionsVersion = number;

/** Where a new solution goes in the saved list while solving: the original's sort-by choice. */
export type SortBy = 'unsorted' | 'moves' | 'level' | 'rotations';
/** SortBy's values, in the schema's order. */
export const SORT_BY_VALUES = ['unsorted', 'moves', 'level', 'rotations'] as const satisfies readonly SortBy[];

/** A typed array inside a binary frame, little-endian, its offset a multiple of 4. */
export interface ArrayRef {
  type: 'f32' | 'u32' | 'i32' | 'u8';
  /** @minimum 0 */
  offset: number;
  /**
   * Elements, not bytes.
   * @minimum 0
   */
  length: number;
}

/**
 * A binary frame sent before the reply (decision 0012): its number, its size, and the arrays in
 * it.
 */
export interface Frame {
  /** @minimum 1 */
  frame: number;
  /** @minimum 0 */
  bytes: number;
  arrays: {
    [key: string]: ArrayRef;
  };
}

/**
 * A drawing mesh: arrays positions and normals (f32, xyz per vertex), indices (u32, three per
 * triangle), and per triangle voxel (u32, the cell index x + X*(y + Y*z)), voxelFace (i32, its
 * side, -1 for bevels and gaps), flags (u32, FaceFlag bits: 1 light checker color, 2 variable
 * mark, 4 the variable marker face, 8 wire frame, 16 bevel, 32 gap, 128 inside), color (u8, color
 * number, 0 none; padded), polygon (u32); edgeLines (f32, two points per line, flat style only);
 * and imageUv (f32, two per vertex: where a vertex on a face looking up lies in the shape's
 * picture, as fractions (s, t) across its part shown, s right and t down; -1, -1 elsewhere; empty
 * for a shape without a picture, decision 0038).
 */
export interface MeshFrame {
  frame: Frame;
  /** @minimum 0 */
  triangles: number;
  /** @minimum 0 */
  vertices: number;
  /**
   * @minItems 3
   * @maxItems 3
   */
  lo: [number, number, number];
  /**
   * @minItems 3
   * @maxItems 3
   */
  hi: [number, number, number];
  /**
   * The hotspot of the shape in the mesh's orientation, in grid coordinates: an assembly puts it
   * on a Placement's cell, so the mesh is drawn moved by the cell minus the hotspot (in mesh
   * units: the grid's cell spacing).
   */
  hotspot: Cell;
}

/**
 * A stacking puzzle's board: a row of rods and the rules of a move (the original's rod set; its
 * fields as the Rods panel showed them).
 */
export interface RodSet {
  id: RodSetId;
  /** R1, R2, ... by place (shown as 'R1 - name' with a name). */
  label: string;
  name: string;
  /**
   * How many rods (the pocket column not counted).
   * @minimum 1
   */
  rodCount: number;
  /**
   * The rods of a stack map: rodCount, and one more with the pocket column (the last; it stands
   * left of rod 1).
   * @minimum 1
   */
  rods: number;
  /** Grow to the height of all pieces: a rod holds every disc of the problem. */
  growHeight: boolean;
  /**
   * Defined height: the discs a rod holds when it does not grow.
   * @minimum 1
   */
  definedHeight: number;
  /** Disc size matters - no large on small (equal sizes stack); Panex columns ignore it. */
  sizeMatters: boolean;
  /** Disc can only move over 1 rod: to a neighboring rod only. */
  distanceMatters: boolean;
  /**
   * Panex Style Columns: a disc of size s sits at most s places below the top, in any order; one
   * disc more may wait raised into the bridge, blocking moves that pass over it.
   */
  panexColumns: boolean;
  /** Add pocket column (with Panex columns): an extra rod beside rod 1 that holds any disc. */
  pocketColumn: boolean;
  /**
   * The discs the pocket column holds.
   * @minimum 1
   */
  pocketHeight: number;
  /**
   * Extra outside channel (with Panex columns and three rods or more): the first and last rods are
   * joined outside the bridge.
   */
  outsideChannel: boolean;
}

/** One copy of a disc on a rod: the shape, and which of its copies (from 0). */
export interface DiscRef {
  /**
   * Null for a shape the file names that the puzzle does not have (only an edited file; setupError
   * says so).
   */
  shape: ShapeId | null;
  /** @minimum 0 */
  instance: number;
}

/**
 * Each rod of a stack map, its discs bottom to top; rods past the board's count are kept while
 * they hold discs.
 */
export type Stacks = DiscRef[][];

/**
 * Where the rods and the discs of a stacking stand (the original's layoutBoard), in cells: what
 * the 3D view draws around the discs' meshes.
 */
export interface BoardLayout {
  /** The distance between neighboring rods. */
  spacing: number;
  /**
   * The rods drawn, the pocket column included.
   * @minimum 0
   */
  rodCount: number;
  /**
   * The rods' drawn height.
   * @minimum 1
   */
  rodHeight: number;
  /** x of each rod, in the stack map's order (the pocket last, standing left of rod 1). */
  rodX: number[];
  /** The drawn height of each rod; the pocket column is shorter. */
  rodHeights: number[];
  /** Panex columns: drawn with a V that narrows to the bottom. */
  panex: boolean;
  /** The last rod is the pocket column, drawn as a plain peg. */
  pocket: boolean;
  /**
   * The largest disc size, so the V stays inside the rod spacing.
   * @minimum 1
   */
  maxSize: number;
  /**
   * Each disc of the problem (its pieces: parts, then copies) and the cell its hotspot (its
   * center) stands on; null for a disc on no rod. Empty for a rod set drawn alone.
   */
  discs: ({
    shape: ShapeId;
    /** @minimum 0 */
    instance: number;
    /** @minimum 1 */
    size: number;
    at: Cell | null;
  })[];
}

export interface ShapeSummary {
  id: ShapeId;
  /**
   * S1, S2, ... by place; on a sliding puzzle B1, B2, ... for the start/goal shapes (boards) and
   * S1, S2, ... for the pieces, each by place among its kind.
   */
  label: string;
  /**
   * A start/goal shape's is the user's part: the board shows it, or 'Board n' while it is empty.
   */
  name: string;
  size: Size;
  /** @minimum 0 */
  fixed: number;
  /** @minimum 0 */
  variable: number;
  weight: number;
  /** The shape's own color, or null for the default one. */
  color: Rgb | null;
  /**
   * A sliding puzzle's start/goal shape: its number n (sliding.json); null for any other shape.
   * @minimum 0
   */
  startGoal: number | null;
  /**
   * A stacking puzzle's disc: its size, the radius, which the size rule compares
   * (stacking.setDiscSize); null for any other shape.
   * @minimum 1
   */
  disc: number | null;
  /**
   * A stacking puzzle's disc: the palette color of its first colored cell, which the 3D view draws
   * the disc in (the original's diskTint); null for a disc without one, or for any other shape.
   */
  discColor: ColorId | null;
  /**
   * The pictures on the shape's top faces (sliding puzzles, shape.setImage and shape.setImages),
   * the bottom one first, the later ones on top (decision 0047); all lie over the same box with
   * the same turn. Empty for none.
   */
  images: ShapeImage[];
  /**
   * A sliding puzzle's board: the border of its tray (shape.setBorder, decision 0046); null for
   * any other shape.
   */
  border: TrayBorder | null;
  /**
   * A Tilted Square puzzle's board (its first shape, label B): made from the tray, never edited.
   * False for any other shape.
   */
  board: boolean;
  /**
   * A Tilted Square puzzle's piece: every cell of it lies on a whole cell of the board (a tray
   * change can leave a piece that has no such place). True for the board and off such a puzzle.
   */
  fits: boolean;
}

/** The outer corners of a tray's border: rounded, or square. */
export type BorderCorners = 'round' | 'sharp';
/** BorderCorners's values, in the schema's order. */
export const BORDER_CORNERS_VALUES = ['round', 'sharp'] as const satisfies readonly BorderCorners[];

/**
 * The surface of a tray's border: plain, a fine grain, or wood grain (light brown unless the
 * border has a color or a picture of its own).
 */
export type BorderMaterial = 'smooth' | 'textured' | 'wood';
/** BorderMaterial's values, in the schema's order. */
export const BORDER_MATERIAL_VALUES = ['smooth', 'textured', 'wood'] as const satisfies readonly BorderMaterial[];

/**
 * Where a tray's title is written on its border: nowhere, along the rim's top edge (the board's
 * far side) or along its bottom edge.
 */
export type BorderTitlePlace = 'none' | 'top' | 'bottom';
/** BorderTitlePlace's values, in the schema's order. */
export const BORDER_TITLE_PLACE_VALUES = ['none', 'top', 'bottom'] as const satisfies readonly BorderTitlePlace[];

/**
 * The border of a sliding puzzle's tray (decision 0046): the tray's body around its floor, a rim
 * round the board's rectangle and the cells that are no floor. The views draw it when 'enabled';
 * the look is kept while it is off.
 */
export interface TrayBorder {
  enabled: boolean;
  corners: BorderCorners;
  material: BorderMaterial;
  /** The border's own color; null for the board's (the wood's with the wood material). */
  color: Rgb | null;
  /**
   * The rim round the board's rectangle: 0 for thin (0.28 of a cell), else its width in voxels.
   * @minimum 0
   * @maximum 10
   */
  thickness: number;
  titlePlace: BorderTitlePlace;
  /**
   * The tray's title, written on the rim where 'titlePlace' says (kept while it is 'none'); empty
   * for none.
   */
  title: string;
  /**
   * Pictures over the whole tray, the rim included, shown on the border only (shape.setImage or
   * shape.setImages with 'border'), the bottom one first; empty for none. Their 'src' and 'turn'
   * count: the views lay them over the tray's outer rectangle as it is now, and 'box' is the
   * board's rectangle when they were applied.
   */
  images: ShapeImage[];
}

/**
 * How a picture was fitted to the shape when it was applied: cut to the rectangle's proportions,
 * squashed to it, or sized and placed by hand (src is then whatever part the user chose).
 */
export type ImageFit = 'crop' | 'stretch' | 'manual';
/** ImageFit's values, in the schema's order. */
export const IMAGE_FIT_VALUES = ['crop', 'stretch', 'manual'] as const satisfies readonly ImageFit[];

/**
 * [x, y, width, height] in a picture's pixels, x to the right and y down from its top left corner.
 * The sizes are at least 1; it may reach past the picture's edges (x or y below 0, or past its
 * width or height: a picture smaller than its box, decision 0047) but always overlaps it.
 * @minItems 4
 * @maxItems 4
 */
export type PixelRect = [number, number, number, number];

/**
 * One picture of a stack for shape.setImages (decision 0047): new image bytes or one the puzzle
 * has, its fit and the part shown.
 */
export interface ImageLayer {
  /** The image file, base64. Give this or 'image'. */
  data?: string;
  /**
   * A picture the puzzle has (ShapeImage.image). Give this or 'data'.
   * @minimum 0
   */
  image?: number;
  fit: ImageFit;
  /** The part of the picture shown, in its pixels. */
  src: PixelRect;
}

/**
 * A shape's picture (decision 0038). Seen from above, the part 'src' is laid over the cell
 * rectangle 'box', turned by 'turn': q = M(turn) (u - 1/2, 1/2 - v), point = box corner + (q +
 * 1/2) box size, for (u, v) in [0, 1] across src (u right, v down the picture). M(turn) is (turn
 * mod 4) quarter turns counter-clockwise after a mirror in x when turn >= 4; turn 0 has the
 * picture's top at the high-y side.
 */
export interface ShapeImage {
  /**
   * The puzzle's picture (shape.imageData).
   * @minimum 0
   */
  image: number;
  /** Of the picture's file: the same hash, the same picture. */
  hash: string;
  /** @minimum 1 */
  width: number;
  /** @minimum 1 */
  height: number;
  fit: ImageFit;
  src: PixelRect;
  /**
   * [x, y, width, height] in cells of the shape's own grid; it may reach outside the grid after a
   * nudge.
   * @minItems 4
   * @maxItems 4
   */
  box: [number, number, number, number];
  /**
   * @minimum 0
   * @maximum 7
   */
  turn: number;
}

export interface Color {
  id: ColorId;
  /** C1, C2, ... by place. */
  label: string;
  rgb: Rgb;
}

export interface ProblemSummary {
  id: ProblemId;
  /** P1, P2, ... by place. */
  label: string;
  name: string;
  result: ShapeId | null;
  /**
   * A stacking problem's board (stacking.setProblemRodSet, the original's Set Start/Goal Rods);
   * null for none and on other grids.
   */
  rodSet: RodSetId | null;
  /**
   * The number of pieces (the parts' maxima summed).
   * @minimum 0
   */
  pieces: number;
  state: ProblemState;
  solve: SolveState;
  analysing: boolean;
  /** Assemblies found, when known. */
  assemblies: number | null;
  /** Solutions found, when known. */
  solutions: number | null;
  /**
   * Saved solutions.
   * @minimum 0
   */
  saved: number;
  /** Time spent solving, when known. */
  timeMs: number | null;
  /**
   * How much the solves of the problem went through, kept with it in the file (the original's
   * recordSearchStats): the assembler's search steps, a sliding solve's arrangements (every run of
   * the solve: what SolveProgress.searched showed when its last run stopped; solve.start begins it
   * at 0), a stacking search's stackings (found, for the Panex search); 0 when unknown.
   * @minimum 0
   */
  searched: number;
  /**
   * How many moves deep a sliding solve's searches went (the deepest), or a Panex search; 0 when
   * unknown or for the other searches.
   * @minimum 0
   */
  searchDepth: number;
  /**
   * The assemblies the solves tried to take apart; 0 when unknown.
   * @minimum 0
   */
  triedApart: number;
  /**
   * The grid a sliding solve held its stops to (optimized paths: cells a side;
   * SlidingOptions.optimizedPaths), kept with the problem in the file and dropped with its
   * results: its solutions were found on that grid, so a shorter one may exist, and its 'no
   * solution' proves nothing. 0 when every stop was searched.
   * @minimum 0
   */
  slideGrid: number;
  /**
   * A Tilted Square puzzle's problem (decision 0056): the other tilts of the tray, straight and 1
   * down 1 over to 1 down 6 over without the tray's own, each with what trying the problem's
   * pieces there found. Tried after a solve that ends finished (SolverSettings.otherTilts) or by
   * tray.tiltsStart; dropped with the problem's solutions. Empty on a puzzle without a tray.
   */
  otherTilts: OtherTilt[];
}

/** Everything a front end shows of the document's lists. */
export interface Snapshot {
  revision: Revision;
  /**
   * The document has changes its file does not hold: edits not undone, a solve's results, a save
   * made while a solve ran on, a rescue copy reopened, an import or a conversion; and, from the
   * open on, a file opened with something dropped (a loss among `repairs`) or converted, or a
   * BurrTools file (`origin` burrTools), whose save rewrites the file: no undo clears that, a save
   * does, and document.changes lists each (kind opened). Not for a document that stands for no
   * file (document.open's `as` null, document.openBytes without a path).
   */
  dirty: boolean;
  /**
   * A live game of the Play tab differs from the file's (document.setPlayState): an unsaved change
   * beside `dirty`, which the games never move. Every live game counts after a rescue copy is
   * reopened (document.open's `dirty`).
   */
  playUnsaved: boolean;
  grid: Grid;
  /** The file it was opened from or last saved to. */
  path: string | null;
  notes: string;
  canUndo: boolean;
  canRedo: boolean;
  /** A solve or an analysis is active: shapes and lists are frozen (decision 0011). */
  solving: boolean;
  shapes: ShapeSummary[];
  colors: Color[];
  problems: ProblemSummary[];
  /** A stacking puzzle's boards (at least one); empty on other grids. */
  rodSets: RodSet[];
  /**
   * A Tilted Square puzzle's tray (tray.json); null on any other puzzle. A puzzle with a tray is
   * on the bricks grid.
   */
  tray: Tray | null;
  /**
   * What opening the file changed, to tell the user (the original's load message). Only in the
   * result of document.open, document.openBytes and solve.importPaused, and only when there is
   * something to tell.
   */
  notice?: string;
  /**
   * Who wrote the file the document was opened from; current for a document no file was read for
   * (new, imported, converted).
   */
  origin: FileOrigin;
  /**
   * The file's version as written (cut to 32 bytes): the release that wrote it ("2.4.0"), or the
   * format's mark alone ("1" or "2", as BurrTools and ShapeLogic before 2.4 wrote it); null for a
   * document no file was read for.
   */
  fileVersion: string | null;
  /**
   * What opening the file repaired, in the order of RepairKind, one entry a kind; empty when
   * nothing needed it. It stays the same until another file is opened: a save does not clear it.
   */
  repairs: Repair[];
  /**
   * The front end saves the document at once, through its usual save: a ShapeLogic file of this
   * version or an older one whose repairs are all cleanups. False with no repairs, a loss or a
   * conversion, a newer or BurrTools file, a document that is not the file's own (document.open's
   * `as`, `dirty` or `base`; document.openBytes without a path; an import) and after a save.
   */
  saveOnOpen: boolean;
  /**
   * What the first save over the document's file asks first (FirstSave): set as a BurrTools or a
   * newer version's file opens, kept by document.convertGrid (Save writes over the file it was
   * read from) and by a rescue copy reopened (its `base`, or document.open's `firstSave`); null
   * once a save wrote, for a document that stands for no file (document.open's `as` null,
   * openBytes without a path) and for any other.
   */
  firstSave: FirstSave | null;
}

/**
 * How the grid is placed in a tilted tray: where the most cells are whole, or where the user put
 * it.
 */
export type TrayPlacement = 'best' | 'custom';
/** TrayPlacement's values, in the schema's order. */
export const TRAY_PLACEMENT_VALUES = ['best', 'custom'] as const satisfies readonly TrayPlacement[];

/**
 * One of the other tilts tried (decision 0056): straight (0 down 1 over) or 1 down 1 over to 1
 * down 6 over.
 */
export interface TiltSlope {
  /**
   * @minimum 0
   * @maximum 1
   */
  down: number;
  /**
   * @minimum 1
   * @maximum 6
   */
  over: number;
}

/**
 * Where a tilt of the other tilts stands: not tried; under way (or ended, its result not yet taken
 * into the document); tried to the end, its assemblies the problem's (solution.page with tilt);
 * begun and not finished (the try was stopped or failed on it), with what it found.
 */
export type TiltState = 'waiting' | 'running' | 'finished' | 'stopped';
/** TiltState's values, in the schema's order. */
export const TILT_STATE_VALUES = ['waiting', 'running', 'finished', 'stopped'] as const satisfies readonly TiltState[];

/**
 * One of the other tilts of a tilted tray and what trying a problem's pieces there found (decision
 * 0056): every board the tray gives at that slope (as tray.placements lists the tray's own), the
 * problem solved on each, and the boards' assemblies as one list. An arrangement of the pieces
 * that fits on several boards is one assembly: two are the same when one is the other moved by
 * whole cells or turned by quarter turns in the tray's plane, and mirrored when the pieces may be
 * turned over.
 */
export interface OtherTilt {
  /**
   * @minimum 0
   * @maximum 1
   */
  down: number;
  /**
   * @minimum 1
   * @maximum 6
   */
  over: number;
  /** The turn of the grid at this tilt, atan2(down, over). */
  degrees: number;
  state: TiltState;
  /**
   * The assemblies found so far; of a finished tilt with atLeast false, all there are: 0 says the
   * pieces fit no placement of the grid at this tilt.
   * @minimum 0
   */
  assemblies: number;
  /**
   * The count may be short though the tilt is finished: more assemblies than are compared with one
   * another were found (100,000), or the boards are not every one there is. A tilt that is not
   * finished has found at least its count too.
   */
  atLeast: boolean;
  /**
   * The boards the tray gives at this tilt; 0 until the tilt is begun.
   * @minimum 0
   */
  boards: number;
  /**
   * The boards tried to the end.
   * @minimum 0
   */
  tried: number;
}

/**
 * The settings of a tilted tray a client may give (tray.set, tray.preview, document.new): each
 * over what the tray has, or for a new tray over the defaults (8 by 8, straight, strict, best
 * placement). The tray is width by height squares: size sets both sides, and width or height given
 * with it goes over it. The slope is down/over and is put in lowest terms (down 0 is a straight
 * tray).
 */
export interface TraySettings {
  /**
   * Both of the tray's sides in cells: a square tray.
   * @minimum 1
   * @maximum 64
   */
  size?: number;
  /**
   * The tray's side along x in cells. A smaller side keeps the walls still inside the tray.
   * @minimum 1
   * @maximum 64
   */
  width?: number;
  /**
   * The tray's side along y in cells; as width.
   * @minimum 1
   * @maximum 64
   */
  height?: number;
  /**
   * @minimum 1
   * @maximum 64
   */
  over?: number;
  /**
   * At most over.
   * @minimum 0
   * @maximum 64
   */
  down?: number;
  /**
   * How far a cell may reach past the tray's edge or into a wall, in cell widths; 0 is strict.
   * @minimum 0
   * @maximum 0.25
   */
  allowance?: number;
  placement?: TrayPlacement;
  /**
   * With the custom placement: where grid point (0, 0) lies in the tray. With the best placement
   * it is worked out and what is given is ignored.
   * @minimum -1024
   * @maximum 1024
   */
  shiftX?: number;
  /**
   * @minimum -1024
   * @maximum 1024
   */
  shiftY?: number;
}

/**
 * A Tilted Square puzzle's tray (decision 0045): width by height straight unit squares (a square
 * or any rectangle), some of them walls, with the cube grid turned inside it by atan2(down, over).
 * The board (the puzzle's first shape) is the box of every cell that reaches into the tray; its
 * whole cells are those within the allowance of an open square everywhere.
 */
export interface Tray {
  /**
   * The tray's side along x, in squares.
   * @minimum 1
   */
  width: number;
  /**
   * The tray's side along y, in squares.
   * @minimum 1
   */
  height: number;
  /** @minimum 1 */
  over: number;
  /** @minimum 0 */
  down: number;
  /** @minimum 0 */
  allowance: number;
  placement: TrayPlacement;
  /** The shift in use, whichever the placement, in its canonical form. */
  shiftX: number;
  shiftY: number;
  /** The tray's wall squares, [x, y] each, row by row. */
  walls: ([number, number])[];
  /** The turn of the grid in the tray. */
  degrees: number;
  /**
   * The board's whole cells.
   * @minimum 0
   */
  whole: number;
  /**
   * The cells the tray's edge or a wall cuts.
   * @minimum 0
   */
  cut: number;
  /**
   * The board's size [x, y] in cells: every shape's.
   * @minItems 2
   * @maxItems 2
   */
  box: [number, number];
  /**
   * The board's cells row by row from y = 0, x * y characters: w whole, c cut, o outside the tray.
   * @pattern ^[wco]*$
   */
  cells: string;
  /**
   * The tray's corners (0, 0), (width, 0), (width, height), (0, height) in the board's grid (cell
   * (x, y) is the unit square at (x, y), y up).
   * @minItems 4
   * @maxItems 4
   */
  corners: [Point2, Point2, Point2, Point2];
  /** Each wall square's corners in the board's grid, in the order of walls. */
  wallPolygons: ([Point2, Point2, Point2, Point2])[];
}

/** A row of the status window. */
export interface ShapeInfo {
  shape: ShapeId;
  /** @minimum 0 */
  fixed: number;
  /** @minimum 0 */
  variable: number;
  /** An earlier shape it is identical to, mirrors allowed. */
  identicalMirror: ShapeId | null;
  /** ... in any orientation, not mirrored. */
  identicalShape: ShapeId | null;
  /** ... colors included. */
  identicalComplete: ShapeId | null;
  connectedFace: boolean;
  connectedEdge: boolean;
  connectedCorner: boolean;
  holes2D: boolean;
  holes3D: boolean;
  /** Cube grid only. */
  notchable: boolean | null;
  /** Cube grid only. */
  millable: boolean | null;
  /** The symmetry group number, when the grid's tables know it. */
  symmetry: number | null;
  /** The original's status line for the shape. */
  statusLine: string;
}

export interface Part {
  shape: ShapeId;
  /** @minimum 0 */
  min: number;
  /** @minimum 1 */
  max: number;
  groups: ({
    /** @minimum 1 */
    group: number;
    /** @minimum 1 */
    count: number;
  })[];
  /**
   * A sliding piece with a start or goal on the problem's start/goal shape: it stays in the
   * problem (the range and all-pieces commands leave it).
   */
  required: boolean;
  /**
   * A sliding piece's copies placed on the problem's start/goal shape, the more of its starts and
   * its goals (0 on other grids): problem.setPieceCount refuses a minimum below it.
   * @minimum 0
   */
  placed: number;
}

/**
 * The Solver tab's settings stored with a problem (saved in the file, the original's names; the
 * front end decides what they mean). Settings of other versions are kept as strings. These names
 * are the file's and stay: SolveOptions uses the API's (deepSymmetry is completeRotations,
 * strictColors is strictColors, justLevels is justLevels; nestedSlides, partialNested,
 * verticalMoves, anyOrientation, mirroredOrientations, optimizedPaths, efficiency, relaxed,
 * newestOnly and highMemory are sliding's nestedSlides, partialNested, verticalMoves,
 * anyOrientation, mirroredOrientations, optimizedPaths, efficiency, relaxed, newestOnly and
 * highMemory, a sliding puzzle's solverType, the original's fast, deep or full, is kept as stored
 * and plays no part: there is one sliding solver). highMemory belongs to the stacking solvers too.
 */
export interface SolverSettings {
  disassemble?: boolean;
  checkRotations?: boolean;
  justCount?: boolean;
  justLevels?: boolean;
  deepSymmetry?: boolean;
  keepMirrors?: boolean;
  keepRotations?: boolean;
  strictColors?: boolean;
  nestedSlides?: boolean;
  partialNested?: boolean;
  verticalMoves?: boolean;
  anyOrientation?: boolean;
  mirroredOrientations?: boolean;
  /** Automatically use optimized paths (not in the original). */
  optimizedPaths?: boolean;
  /**
   * A sliding puzzle's Efficiency mode (SlidingOptions.efficiency; not in the original): read as
   * relaxed and newestOnly (see there).
   */
  efficiency?: boolean;
  /** A sliding puzzle's search type Relaxed (SlidingOptions.relaxed; not in the original). */
  relaxed?: boolean;
  /**
   * A sliding puzzle's search keeping only the newest moves from the first move
   * (SlidingOptions.newestOnly; not in the original).
   */
  newestOnly?: boolean;
  highMemory?: boolean;
  autosave?: boolean;
  /** Always show Assemblies (not in the original). */
  keepAssemblies?: boolean;
  /** A Tilted Square puzzle: Pieces may be turned over (not in the original). */
  flipPieces?: boolean;
  /**
   * A Tilted Square puzzle: Also try other tilts (not in the original; decision 0056). The engine
   * reads this one itself: when a solve of the problem ends finished, the pieces are tried at the
   * other tilts of the tray (ProblemSummary.otherTilts) unless it is stored false.
   */
  otherTilts?: boolean;
  /**
   * classic, crowell (sliding: the original's fast, deep or full, kept as stored and not written).
   */
  solverType?: string;
  /** unsorted, moves, level, rotations. */
  sortBy?: string;
  [key: string]: string | boolean | undefined;
}

export interface ProblemDetail {
  id: ProblemId;
  label: string;
  name: string;
  result: ShapeId | null;
  /**
   * A stacking problem's board (stacking.setProblemRodSet, the original's Set Start/Goal Rods);
   * null for none and on other grids.
   */
  rodSet: RodSetId | null;
  /** @minimum 0 */
  pieces: number;
  state: ProblemState;
  solve: SolveState;
  analysing: boolean;
  assemblies: number | null;
  solutions: number | null;
  /** @minimum 0 */
  saved: number;
  timeMs: number | null;
  /** @minimum 0 */
  searched: number;
  /** @minimum 0 */
  searchDepth: number;
  /** @minimum 0 */
  triedApart: number;
  /** @minimum 0 */
  slideGrid: number;
  otherTilts: OtherTilt[];
  parts: Part[];
  /**
   * The allowed pairs: a piece cell of color 'piece' may sit on a result cell of color 'result'.
   */
  colorRules: ({
    piece: ColorId;
    result: ColorId;
  })[];
  maxHoles: number | null;
  /** A paused search position is stored (solve.continue carries on from it). */
  savedPosition: boolean;
  solverSettings: SolverSettings;
  /** Null on other grids. */
  stacks: {
    start: Stacks;
    goal: Stacks;
  } | null;
  /**
   * A sliding solve that is open (under way or paused, kept in the file): the forecast from the
   * times of the moves its search has searched (runningMs 0; while it runs, solve.progress has the
   * live one). Null when there are none, and once the solve is through.
   */
  slideForecast: SlideForecast | null;
}

/** Whether the pieces can fill the result (the fit summary). */
export interface FitStats {
  verdict: 'noResult' | 'fits' | 'tooLarge' | 'tooSmall';
  /**
   * The result's fixed cells.
   * @minimum 0
   */
  resultMin: number;
  /**
   * Fixed plus variable.
   * @minimum 0
   */
  resultMax: number;
  /** @minimum 0 */
  piecesMin: number;
  /** @minimum 0 */
  piecesMax: number;
  /** @minimum 0 */
  cellsMin: number;
  /** @minimum 0 */
  cellsMax: number;
  /** @minimum 0 */
  holesMin: number;
  /** @minimum 0 */
  holesMax: number;
  maxHoles: number | null;
  statusLine: string;
}

/**
 * What a solve does (the solve thread's flags); a missing field takes the engine's setting or the
 * default.
 */
export interface SolveOptions {
  solver?: Solver;
  /**
   * Take each assembly apart; only those that come apart are solutions. A solve with it is refused
   * (unsupported) on a grid without a take-apart and on a puzzle with a tilted tray, whose pieces
   * lie flat.
   */
  disassemble?: boolean;
  /** Try 90 degree turns while taking apart. */
  checkRotations?: boolean;
  /** Count, keep no solutions. */
  justCount?: boolean;
  /**
   * With disassemble: also keep the assemblies that do not come apart, without a disassembly,
   * after every solution.
   */
  keepAssemblies?: boolean;
  /**
   * A Tilted Square puzzle (a puzzle with a tray): the pieces may be turned over (default true).
   * Off, each piece is placed only in the four quarter turns in the tray's plane, and the search
   * runs without its symmetry breaker: assemblies that are one another turned are found each and
   * left to the rotation filter. No part on other puzzles.
   */
  flipPieces?: boolean;
  /** Keep the level summary of each take-apart, not its moves. */
  justLevels?: boolean;
  keepMirrors?: boolean;
  keepRotations?: boolean;
  /** The thorough rotation check (the original's deep symmetry check). */
  completeRotations?: boolean;
  strictColors?: boolean;
  /** Drop placements that can never be part of an assembly first (default true). */
  reduce?: boolean;
  sortBy?: SortBy;
  /**
   * Keep at most this many solutions; 0 all (default 10).
   * @minimum 0
   */
  keepAtMost?: number;
  /**
   * Unsorted, keep every n-th (0 and 1: each).
   * @minimum 0
   */
  keepEach?: number;
  /**
   * Assembly and take-apart together; 0 every hardware thread.
   * @minimum 0
   * @maximum 256
   */
  threads?: number;
  /**
   * 0 chooses.
   * @minimum 0
   * @maximum 64
   */
  takeApartWorkers?: number;
  sliding?: SlidingOptions;
  stacking?: StackingOptions;
}

/**
 * A sliding puzzle's search (the solve thread's sliding flags). A sliding solve always keeps
 * mirrored and rotated starts and holds each piece to its start marks (the start locks), whatever
 * the brick fields say; the color rules apply as on every grid; disassemble (the GUI's Find
 * Solutions) searches each start to the goal; solver, checkRotations, justLevels and sortBy play
 * no part (a path found goes at the end of the list). There is one sliding solver (engine.info's
 * slidingSolvers), so there is none to choose. Where the search keeps its levels is the engine's
 * setting (slideFolder, slideDiskGB).
 */
export interface SlidingOptions {
  /** A piece may carry what is nested in its outline (Allow Nested Slides). */
  nestedSlides?: boolean;
  /** And what is partly nested in it (Allow Partially Nested); implies nestedSlides. */
  partialNested?: boolean;
  /**
   * On a tray more than one layer deep, a piece may also move up and down (Allow Vertical Moves);
   * off (the default), every piece stays in its layer.
   */
  verticalMoves?: boolean;
  /**
   * A piece with neither a start nor a goal on the board may be placed in any quarter turn in its
   * layers (Allow any orientation for unplaced pieces); off (the default), every piece is placed
   * as drawn. Either way a piece keeps its orientation as it slides, and a piece with a start or a
   * goal keeps the one drawn.
   */
  anyOrientation?: boolean;
  /**
   * With anyOrientation, those pieces may also be placed as the mirror images of those turns:
   * turned over, on a tray one layer deep (Include mirrored orientations).
   */
  mirroredOrientations?: boolean;
  /**
   * Automatically use optimized paths: when the board fits a grid (sliding.gridAdvice), every
   * piece stops only on it, blocks on its lines and smaller pieces at the offsets where pieces of
   * their cells start or fill a goal or fit in a block's hole; pieces still pass through the cells
   * between. The grid is worked out as each run begins and kept with the problem
   * (ProblemSummary.slideGrid). A far smaller search that limits the search space: a path it finds
   * is real but may have more than the fewest moves, and 'no solution' proves nothing (the note
   * says so). Off (the default), every stop is searched; with no grid found, too.
   */
  optimizedPaths?: boolean;
  /**
   * Efficiency mode, kept for older clients and problems saved with it
   * (docs/SLIDE-EFFICIENCY-PLAN.md): the same as relaxed and newestOnly together where it applies,
   * with nestedSlides and a grid (optimizedPaths): a window of 3 levels at each end, the relaxed
   * puzzle in its ranked keys where the board has one. So it names the same saved searches as they
   * do there, and those are found and carried on as they were. Without nested slides or a grid it
   * plays no part, nor for a search that cannot go from both ends (where relaxed and newestOnly
   * differ: newestOnly keeps a window of 4 for a full search). A problem saved with it on reads as
   * relaxed and newestOnly where its search ran with nestedSlides on a grid
   * (ProblemSummary.slideGrid, or sliding.gridAdvice's grid, above 1), relaxed kept even where the
   * board has no relaxed puzzle (it names the search so), and as neither elsewhere. Off (the
   * default), every search is as the other options say.
   */
  efficiency?: boolean;
  /**
   * With newestOnly (or efficiency), at solve.continue: the switch to newest moves only
   * (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md). A start whose search was saved keeping every level,
   * from both ends (with these options but newestOnly off; with relaxed, also the board's own
   * search, relaxed off), is carried on with a window of levels from the depth it reached, the
   * search these options make of it: with relaxed the relaxed puzzle's where the board has one,
   * else the board's own with a window of 3 (optimizedPaths) or 4 (a full search,
   * SolveProgress.slideWindowEdge watching its edge) (sliding.resumeAdvice's carryOn tells which,
   * with the levels it takes and the room it needs): where the board has the relaxed puzzle, the
   * relaxed puzzle's search, each end's newest levels (the window's and, below them, the wall its
   * first level is looked up in) written again in the relaxed puzzle's keys, the moves counted on
   * from that depth (SolveProgress.slideCarriedFrom; docs/SLIDE-RELAXED-SWITCH-PLAN.md), so that
   * the solution's note says the board's fewest moves are at least the moves where its ends met;
   * else the window's levels written again in ranked keys, or hard links to the saved search's
   * files. Refused before anything is written where the disk has no room for the levels written
   * again. The saved search is left as it is through the switch, and deleted by the search made
   * from it, with its files in the offload folder, once that search no longer needs it: at its
   * first save after each of its ends has made a level since the switch (for the relaxed puzzle's
   * search its first level, looked up in the levels taken along), the save whole on the disk
   * first; or, where its two ends meet before that, once the path through their meeting is joined
   * (a path that breaks the bound of the relaxed puzzle's search is refused with the saved search
   * still there: solve.continue with Efficiency mode off then carries that one on), or earlier for
   * a half of the path that stops for the disk (SolveProgress.slideFreed tells it, and the run's
   * note; a folder that no longer holds that saved search as it was is kept, and the note says
   * why). Until then solve.abort while such a run is under way cancels only the search made from
   * it: the solve stays paused with that saved search (solve.status's abortKeepsPaused tells which
   * an abort would do). Once it is deleted solve.abort throws the solve away as ever, and
   * solve.continue with Efficiency mode off is refused (the search it would carry on is gone). A
   * start whose Efficiency mode search was made so is carried on with this too, and so is one made
   * before such a search was carried on as the relaxed puzzle's (sliding.resumeAdvice's savedAs
   * window). A start with neither is refused before anything is searched: the run pauses, the
   * solve's note says why, and the saved search is kept. Ignored without newestOnly or efficiency.
   */
  windowFromSaved?: boolean;
  /**
   * With windowFromSaved, at solve.continue: Free Disk and Continue
   * (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md), the switch at the disk stop of a search that keeps
   * every level. Where the disk of slideFolder has room for the switch beside the saved search, it
   * is the switch as without this. Where it has not, but has once what the switch never reads of
   * the saved search is gone, the saved search is cut first: its state written again naming only
   * the levels the switch takes (written and synced before anything is deleted), then its visited
   * sets and its older levels deleted, with their copies in the offload folder; then the switch is
   * made. There is no way back to the saved search as it was: sliding.resumeAdvice's savedAs is
   * cut from then on, solve.continue carries it on only with windowFromSaved and the options of a
   * switch from it (with this or not), and solve.abort throws it away. Where even that leaves too
   * little room, the run is refused with nothing deleted, and the note says why. solve.status's
   * slideDiskStop (freeDisk, freeDiskRelaxed) and sliding.resumeAdvice's carry (freeDisk) tell
   * beforehand which it would be. Where the relaxed puzzle's switch from a cut search cannot go on
   * (its guard finds an arrangement, or the cut kept too few levels for its wall), the search is
   * carried on as the board's own with the window instead, and the note says so. Ignored without
   * windowFromSaved.
   */
  freeDisk?: boolean;
  /**
   * The search type Relaxed (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, "The model"): with
   * nestedSlides and a grid (optimizedPaths), the relaxed puzzle: a small piece alone in a cell of
   * the grid counts as anywhere in it (about a third fewer arrangements); its path is replayed on
   * the board, adding a move wherever a small piece must go to another stop, so a solution may
   * have up to that many more moves than the fewest (the note says how many at most). Its keys are
   * ranked. Part of which saved search a solve finds whenever it applies, whether or not the board
   * has the relaxed puzzle: where it has none (no cell model, stops in a cell not one move apart,
   * a goal of more than one arrangement and the like) the search is optimizedPaths' own, but named
   * apart, as Efficiency mode named it, so a front end keeps this as it was on such a board.
   * Without nested slides or a grid it plays no part, in the search or its name. Off (the
   * default): the board's own puzzle.
   */
  relaxed?: boolean;
  /**
   * Keep only the newest moves from the first move (the storage,
   * docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, "The model"): with nestedSlides, a search from both
   * ends keeps only its newest levels at each end, 3 on a grid (optimizedPaths), 4 for a full
   * search (whose oldest level is the window's edge: SolveProgress.slideWindowEdge), and makes its
   * path of two halves that join where the ends met: far less disk and the same moves, but a start
   * with no solution may never end, and the path is two more small searches once the ends meet. A
   * search that cannot go from both ends keeps every level whatever this says. With these options
   * it names the search Free Disk and Continue makes at a disk stop (solve.status's slideDiskStop:
   * freeDisk with relaxed as the search had it, freeDiskRelaxed with relaxed), so that search is
   * carried on with it from then on. Off (the default): every level kept while the disk has room.
   */
  newestOnly?: boolean;
  /**
   * With relaxed (or efficiency), newestOnly and windowFromSaved, at solve.continue: the later
   * relaxed switch (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, answer 2). A start whose search was
   * saved with the window of these options but of the board's own puzzle (relaxed off:
   * sliding.resumeAdvice's savedAs window) is carried on as the relaxed puzzle's from the depth it
   * reached: each end's window levels written again in the relaxed puzzle's keys (one pass from
   * ranked keys), the first level made at each end looked up in them, the moves counted on from
   * that depth (SolveProgress.slideCarriedFrom), so that the note says the board's fewest moves
   * are at least the moves where its ends met. Only on a board of 1 or 2 empty cells: on one of
   * more it is refused before anything is written, the run pauses and the note says why
   * (sliding.resumeAdvice's carryWhy says it beforehand); Abort, then Solve with relaxed, is the
   * way there. The search it was made from is kept until each end of the search made has made a
   * level, then deleted (SolveProgress.slideFreed, with its window); solve.abort until then
   * cancels only the search made and keeps the solve paused (solve.status's abortKeepsPaused).
   * Without it such a search is carried on as it is. Ignored without windowFromSaved and relaxed
   * or efficiency.
   */
  relaxedFromWindow?: boolean;
  /**
   * Hold up to half the machine's memory in arrangements, not about 2 GB (the original's Enable
   * High Memory). The engine's searchMemoryGB setting decides the memory instead, so this plays no
   * part.
   */
  highMemory?: boolean;
}

/**
 * What Free Disk and Continue (SlidingOptions.freeDisk) would do with a paused sliding search that
 * keeps every level, worked out by the switch's own room check, nothing written: told at its disk
 * stop (solve.status's slideDiskStop) and for Continue (sliding.resumeAdvice's carry).
 */
export interface SlideFreeDisk {
  /**
   * True when the switch has room, beside the saved search or once its cut has freed what the
   * switch never reads: the run goes on. False: it is refused with nothing deleted.
   */
  helps: boolean;
  /**
   * True when the saved search is cut first, its files the switch never reads deleted (the disk
   * has no room for the switch beside it), or was cut by an earlier run: there is no way back to
   * it as it was. False: nothing of it is deleted before the switch (it is deleted by the search
   * made from it once that no longer needs it, as after any switch).
   */
  cuts: boolean;
  /**
   * What the cut deletes on the disk of slideFolder: the saved search's visited sets and its
   * levels below those the switch takes (their copies in the offload folder not counted).
   * @minimum 0
   */
  freesBytes: number;
  /**
   * What the switch needs on that disk: what it writes (nothing where it links the levels) and the
   * first level the search made then makes.
   * @minimum 0
   */
  needBytes: number;
  /**
   * The room it has for that: beside the saved search, or with cuts once the cut has freed
   * freesBytes (the disk the search may use: slideDiskGB, slideDiskPercent, slideMinFreeGB). helps
   * is needBytes at most roomBytes; the room it lacks otherwise is the difference.
   * @minimum 0
   */
  roomBytes: number;
  /**
   * The window of levels the search made by the switch keeps: 3 for a search with optimized paths
   * (Efficiency mode's), 4 for a full search, whose oldest level is the window's edge
   * (SolveProgress.slideWindowEdge).
   * @minimum 3
   */
  window: number;
}

/**
 * A stacking puzzle's search (the solve thread's stacking flags). A stacking solve has no
 * assembler and no take-apart: one search from the start stacking to the goal, whose path is the
 * one solution (its assembly the start stacking). disassemble (the GUI's Find Solutions) or
 * justCount must be on; threads count; the brick fields play no part. solve.prepare is refused
 * (unsupported), and so is solve.savePoint: the search saves itself. Where it is saved is the
 * engine's setting (panexFolder, panexDiskGB).
 */
export interface StackingOptions {
  /**
   * Default: the Panex Solver for a problem on Panex columns, else the Stacking Solver (the
   * original's menu offered only that one).
   */
  solver?: StackingSolver;
  /**
   * Hold up to half the machine's memory in stackings (the original's Enable High Memory). The
   * engine's searchMemoryGB setting decides the memory instead, so this plays no part.
   */
  highMemory?: boolean;
  /**
   * The Panex search saves itself as it runs (default true): a minute in, then as often as saving
   * costs it no more than about 2% of its time; off, only when it stops (the app leaves it on).
   */
  autosave?: boolean;
}

/** One take-apart under way. */
export interface TakeApartProgress {
  /** @minimum 0 */
  elapsedMs: number;
  /** @minimum 0 */
  pieces: number;
  /** @minimum 0 */
  searchPieces: number;
  /** @minimum 0 */
  separations: number;
  /** @minimum 0 */
  depth: number;
  /** @minimum 0 */
  level: number;
  /** @minimum 0 */
  levelDone: number;
  /** @minimum 0 */
  levelSize: number;
  /** @minimum 0 */
  nextLevelSize: number;
  /** @minimum 0 */
  nodes: number;
  /** @minimum 0 */
  threads: number;
}

/**
 * How far the building of an assembler's matrix, or its reduce, is (solve.progress's prepare,
 * explore.preparing). pass: the reduce's step, 0 while the matrix is built and while the reduce
 * sweeps the columns, then the placement check's pass from 1. done of total: what this pass has
 * checked (columns in pass 0, placements after); total can shrink as placements go. placements:
 * the placements found so far (the build) or still left (the reduce); removed: what the reduce has
 * removed so far. passMs: how long the pass under way has run.
 */
export interface PrepareProgress {
  /** @minimum 0 */
  pass: number;
  /** @minimum 0 */
  done: number;
  /** @minimum 0 */
  total: number;
  /** @minimum 0 */
  placements: number;
  /** @minimum 0 */
  removed: number;
  /** @minimum 0 */
  passMs: number;
  /**
   * The seconds the pass under way has still to go, from its pace so far; null in its first
   * seconds. Rough: some columns and placements cost more than others, and the passes after it are
   * not counted.
   */
  passSecondsLeft: number | null;
}

export interface SolveProgress {
  stage: SolveStage;
  /** @minimum 0 */
  elapsedMs: number;
  /**
   * The problem's time used: this run's and the earlier runs' of a continued solve or a saved
   * search.
   * @minimum 0
   */
  usedMs: number;
  /** @minimum 0 */
  piece: number;
  /** @minimum 0 */
  pieces: number;
  /**
   * Stages prepare and reduce: how far they are, finer than piece of pieces (the reduce's piece
   * can take minutes on a large board). pass: the reduce's step, 0 while it sweeps the columns (a
   * cell every placement of a column fills belongs to no other column), then the placement check's
   * pass from 1, which goes round again as long as its last pass removed a placement, so how many
   * passes there will be is not known. done of total: what this pass has checked (columns in pass
   * 0, placements after); total can shrink as placements go. placements: the placements found so
   * far (prepare) or still left (reduce); removed: what the reduce has removed so far. passMs: how
   * long the pass under way has run, passSecondsLeft how long it may still take. Null in the other
   * stages.
   */
  prepare: PrepareProgress | null;
  assemblyFraction: number;
  /** @minimum 0 */
  iterations: number;
  /** @minimum 0 */
  assemblerThreads: number;
  /** @minimum 0 */
  assemblies: number;
  /** @minimum 0 */
  solutions: number;
  disassembly: boolean;
  /** @minimum 0 */
  disasmCompleted: number;
  /** @minimum 0 */
  disasmPending: number;
  /** @minimum 0 */
  disasmWorkers: number;
  /**
   * An assembly run (classic, Crowell; on a sliding puzzle a run that does not search its starts,
   * Assemble Only or a count) assembling or taking apart: about how long a save point asked now
   * (solve.savePoint) would take to be reached, in milliseconds. The assembly search stops at once
   * and what it handed over is taken apart, the take-aparts under way and those waiting, on the
   * run's take-apart workers: each waiting at the mean time of the take-aparts finished in the
   * solve's runs since Solve (a Continue keeps it), each under way at that mean less the time it
   * has run but at least as long again as it has run (one that has outrun the mean is likely to
   * run on). 0 with none under way or waiting, however few have finished, and for a run that takes
   * nothing apart. Null while fewer than 5 take-aparts have finished in the solve's runs and some
   * are under way or waiting, while it prepares or is stopping, on a sliding run that searches its
   * starts and a stacking run, and with no run active. An estimate, not a bound: a take-apart can
   * run far past it. A save writes an assembly solve as it stands only through a brief save point,
   * under 3 minutes (document.save's SavedSolve.why says long otherwise).
   * @minimum 0
   */
  savePointMs: number | null;
  /**
   * The whole solve, 0 to 1; never goes back during a run. A sliding puzzle's counts its starts
   * searched through: a start still searched, or left for solve.continue by a pause, is not done.
   */
  overall: number;
  overallKnown: boolean;
  levelFraction: number;
  secondsLeft: number | null;
  /**
   * The original's status text (empty in the search stage, which the original GUI told as 'Sliding
   * search, N moves deep. Scanned N arrangements.', 'Panex search, N moves deep. Found N
   * stackings.', 'Panex search, tracing the path. Traced N of M moves.' or 'Stacking search.
   * Scanned N stackings.').
   */
  activity: string;
  /**
   * A sliding solve: the arrangements its searches have visited, its runs before this one included
   * (ProblemSummary.searched, which a run's end sets to it; a search carried on from its folder
   * adds only what it visits now); the stacking search: the stackings it has searched (found, for
   * the Panex search).
   * @minimum 0
   */
  searched: number;
  /**
   * How many moves deep a sliding solve's searches have gone, the deepest (0 before the first
   * one's first level, and for the other searches); how many moves deep both ends of the Panex
   * search are together.
   * @minimum 0
   */
  searchDepth: number;
  /**
   * Once the ends of the Panex search have met: how many moves of the path are traced back (of
   * searchDepth); 0 before.
   * @minimum 0
   */
  searchTraced: number;
  /**
   * The run is on the Panex search: the Panex Solver's, or the Stacking Solver's on a puzzle that
   * search can hold. It saves itself as it pauses, and traces its path back once its ends meet
   * (searchTraced).
   */
  panexSearch: boolean;
  /**
   * Stage stopping: what the stop was asked for, a pause (solve.pause, or solve.pauseAtLevelEnd
   * once the level has ended: the solve is kept, to be continued) or an abort (solve.abort); null
   * in every other stage.
   */
  stopKind: 'pause' | 'abort' | null;
  slideStop: {
    /** The search writes its levels still in memory (the save); flushing is over. */
    saving: boolean;
    /**
     * Bytes of the save written; 0 until saving.
     * @minimum 0
     */
    doneBytes: number;
    /**
     * Bytes the save writes: the sets held in memory, each once. Told from the flush on (what the
     * save will write once it is over), exact once saving; 0 before either.
     * @minimum 0
     */
    totalBytes: number;
    /**
     * The search's threads write what the expanded blocks of the level a pause halted reached, as
     * runs in its folder, before the save. False while it winds down, once saving, and where
     * nothing of the level is kept (an abort, no slideFolder, a later part of a level made in
     * parts, dropMove).
     */
    flushing: boolean;
    /**
     * While flushing: bytes of keys written, of flushTotalBytes (the files come to about a third
     * of them, compressed; about a gigabyte of keys a second on ten threads); 0 otherwise.
     * @minimum 0
     */
    flushDoneBytes: number;
    /**
     * While flushing: bytes of keys the threads hold, known before the first is written; 0
     * otherwise.
     * @minimum 0
     */
    flushTotalBytes: number;
    /**
     * The level (the Solver's move: the levels the search has made, both ends together, and one)
     * whose work so far the stop writes, from its flush on (or from the save on where nothing was
     * left to flush); null while it writes none: winding down, a stop between two levels or in a
     * level's last merge (the level is then whole), an abort, no slideFolder, dropMove, and a save
     * that had to leave that work out (the disk).
     * @minimum 1
     */
    move: number | null;
    /**
     * solve.pause with dropMove was asked of this run: the stop keeps nothing of the level under
     * way (move goes null once it has let that go: before the flush, during it, which it ends, or
     * during the save, which then leaves the work unnamed and deleted; asked once the save has
     * named that work beside the state, the work stays).
     */
    dropped: boolean;
  } | null;
  /**
   * Stage paused: the run paused at the save point asked for (solve.savePoint) and for no other
   * reason, so the one who asked saves and carries it on (solve.continue). False when it paused
   * for anything else meanwhile (solve.pause; a pause at the end of a level asked for,
   * solve.pauseAtLevelEnd, taken there or still kept as the save point stopped the run:
   * pausedAtLevelEnd; a slide search that ran out of disk), which is the user's to see, and in
   * every other stage.
   */
  atSavePoint: boolean;
  /**
   * Stage paused: the sliding run paused at the end of the level its search was making, as
   * solve.pauseAtLevelEnd asked, and for no other reason: solve.continue searches nothing again.
   * atSavePoint is false then, so that whoever asked for a save point meanwhile (the autosave)
   * does not carry on a solve the user paused. True as well of a run that a save point
   * (solve.savePoint) stopped while the pause was still asked for (slidePauseAtEnd): asked as the
   * search already stopped at a level's end for the save point, or waiting for the next start's
   * search, which the save point did not let begin (the run paused between two starts); nothing is
   * cut there either. False when it paused for anything else (solve.pause or solve.abort asked as
   * well, even where the pause cut nothing; a slide search out of disk), where the search could
   * not save itself as it stopped at the level's end (it is searched again from the first move, or
   * from the last save made while it ran; atSavePoint is false too, the pause being the user's),
   * and in every other stage.
   */
  pausedAtLevelEnd: boolean;
  /**
   * A sliding run: whether solve.pauseAtLevelEnd {on: true} would be taken now. True while its
   * slide search makes levels with a save point at each one's end (a slideFolder set; not the
   * search over text keys, nor a run that only counts its starts), from the moment the search
   * tells its depth until the search of its start ends, the halves of a path (slideHalf) included,
   * where slideMove is null, and a search that stops at a level's end for a save point
   * (solve.savePoint) until it has saved itself (a pause asked then is that stop's). False while
   * the run prepares, finds its next start, takes a saved search up or switches one, once it is
   * stopping (a pause or an abort asked, or its pause at the level end taken), with no run active,
   * and on other grids.
   */
  slideCanWait: boolean;
  /**
   * A sliding run: a pause at the end of the level under way is asked for (solve.pauseAtLevelEnd):
   * the search goes on, and pauses as the level ends, saved, with nothing to search again. It
   * stays true while the run then stops there (stage stopping, stopKind pause); false once taken
   * back, with no run active, and on other grids. Asked while the search already stops at a
   * level's end for a save point (solve.savePoint) and saves itself, the pause is that stop's: the
   * stage stays as it is told (searching) until the search is saved, then 'paused' follows with
   * pausedAtLevelEnd.
   */
  slidePauseAtEnd: boolean;
  /**
   * A sliding run whose slide search is making levels and timing them: the move under way (the
   * API's level), what solve.pause now would lose and keep of it, and how long it has left (the
   * Solver's Pause question); between two moves (part 0: the search saves itself, writes sets to
   * the disk, waits for its offload folder) the move just made, then the one to come, with nothing
   * to lose and no time left told. Null with no run active, on other grids, while the run prepares
   * or finds its next start, while it takes a saved search up (slidePickingUp), in the halves of a
   * path (slideHalf), whose moves are not timed, and once the search has stopped making levels
   * (stage stopping while it saves itself: searchDepth is the move it stopped at the end of).
   * Whether a pause could wait for the move's end, and is asked to, are slideCanWait and
   * slidePauseAtEnd, told with or without a move; a pause at the level end (solve.pauseAtLevelEnd)
   * asked or waiting now is taken at the end of move 'level', whatever the move's state. cut and
   * part, not slidePhase, say where the move stands: slidePhase tells a later part's expansion as
   * merging.
   */
  slideMove: {
    /**
     * The move: the one under way (the moves the search has made and one). Between two moves (part
     * 0) it is the move just made (made true) until the search has gone past that move's end,
     * where a pause at the level end is taken; from there on, and before the first move of a run,
     * the move to come (made false), not begun yet. So 'the pause waits for the end of move level'
     * is true whenever it is read.
     * @minimum 1
     */
    level: number;
    /**
     * Between two moves: move 'level' is made and whole, and the search is at its end, not past
     * it: it saves itself, writes sets to the disk or waits for its offload folder (slidePhase
     * says which), and then stops there if a pause at the level end or a save point is asked.
     * False while a move is under way, once the search has gone on (the next move to come), and
     * before the first move of a run.
     */
    made: boolean;
    /**
     * How long the move has run: since it began, its own work alone. 0 between two moves: what the
     * search does there (its saves, the sets written to the disk, the wait for the offload folder)
     * is no part of any move's time here. slideForecast.runningMs is another count: since the move
     * before ended, as the moves' times in slideForecast.levelMs are counted, so it includes that.
     * @minimum 0
     */
    runningMs: number;
    /**
     * Whether solve.pause now cuts the move short: solve.continue goes on with it from what the
     * pause kept (kept), or searches it again from its start (kept null): true while a part of it
     * expands, while it waits for the merge into the visited sets, in an earlier part's merges,
     * and in the goal's pass of a search from the start alone; false once every block of its last
     * part is taken and the merge into the visited sets beside it is whole (only its last merge is
     * left, which a pause lets finish), and between two moves. It may say true for a moment after
     * a pause would no longer cut, never the reverse.
     */
    cut: boolean;
    /**
     * The work solve.pause now throws away, at most runningMs. Where it cuts and keeps the move's
     * work (kept): about how long the flush of what the threads hold takes (a second or so per
     * gigabyte of keys held; the time the pause takes besides its save), while a part expands; the
     * merge into the visited sets so far, in the visited wait (made again at solve.continue, the
     * expansion kept); 0 in an earlier part's merges. Where it cuts and keeps nothing (no
     * slideFolder, the goal's pass of a search from the start alone, a later part of an end's
     * first level after a carry): runningMs. 0 where it does not cut. The move's own work: no
     * save, write or offload wait before the move is counted as lost.
     * @minimum 0
     */
    lostMs: number;
    /**
     * Null where solve.pause now keeps nothing of the move: it does not cut it (cut false), or it
     * cuts it and the move is searched again (lostMs is then runningMs).
     */
    kept: {
      /**
       * The move's work so far: runningMs, and the time runs before this one spent on it where
       * this run went on from what their pauses kept (the time held in that kept work: a run's
       * work that its pause did not keep, or that was dropped since, is not counted).
       * @minimum 0
       */
      workMs: number;
      /**
       * About what that work takes on the disk once saved: the move's finished parts and the runs
       * written or taken up as they stand (files, or memory), and the keys the threads hold,
       * counted before a file compresses them (so rather more than the files come to).
       * @minimum 0
       */
      bytes: number;
    } | null;
    /**
     * The engine's estimate of the time to the move's end, the save after it not counted: an
     * estimate, not a bound. Never 0. Null when it cannot tell: between two moves, the first moves
     * the engine times of a search (after the document is opened, or the solve started anew; a run
     * after a pause or a save point keeps what the runs before learned), a move past what the
     * moves before give it before its counts say enough, and merges that have outrun the time they
     * were given.
     * @minimum 1
     */
    leftMs: number | null;
    /**
     * What leftMs was worked out from: progress (how far the part under way has expanded the
     * level, with the writing of what it reached and the merges after it as the moves before had
     * them), phase (how far the wait for the merge into the visited sets, a part's merges or the
     * goal's pass have got), growth (what the moves before give the move, less runningMs: the time
     * of the last move of the same end of the search by the sizes of the two moves' levels, where
     * the engine has timed one; else the forecast's time for the move, from how the moves' times
     * grow. The roughest; told in a move's first seconds). Null with leftMs null.
     */
    leftFrom: 'progress' | 'phase' | 'growth' | null;
    /**
     * The arrangements of the level being expanded that the part under way has expanded (each part
     * goes through the whole level).
     * @minimum 0
     */
    done: number;
    /**
     * The arrangements of that level. done and total are 0 between two moves.
     * @minimum 0
     */
    total: number;
    /**
     * The part under way, from 1.
     * @minimum 0
     */
    part: number;
    /**
     * The parts the move is made in: 1 made at once, more where the disk is short (slideParts).
     * part and parts are 0 between two moves.
     * @minimum 0
     */
    parts: number;
  } | null;
  /**
   * A sliding solve: the forecast from the times of the moves the slide search under way (or
   * paused) has searched, and how long the move it is on has run. Null before a move is timed, and
   * on other grids.
   */
  slideForecast: SlideForecast | null;
  /**
   * A sliding solve's run is taking up the search it saved (after solve.continue: its level files
   * opened, the arrangements visited read back) and searches no move yet, so the forecast's move
   * has not begun to run and no solve.preview comes. A few seconds: the level that waited to go
   * among the arrangements visited is put there beside the first move, as that move's work
   * (slideMove, slidePhase). Longer only for a search an earlier version saved without them, and
   * for one switched to another search (slideRewrite). False otherwise.
   */
  slidePickingUp: boolean;
  /**
   * With slidePickingUp: how long the run has been taking its saved search up, in milliseconds. 0
   * otherwise.
   * @minimum 0
   */
  slidePickingUpMs: number;
  /**
   * A sliding solve: the part of the move under way that visits no arrangement, while one runs, so
   * that searched stands still and no solve.preview comes meanwhile (deep in a big search, for
   * many minutes at a move's end). part: visited (the move's arrangements all expanded, it waits
   * for the older moves to go into the arrangements already seen, a merge on one thread, with
   * nested slides), merging (what the move reached merged into the next move's level, less the
   * levels before it, and written; in a move made in parts, a later part is told as merging from
   * its start, its expansion included: slideMove.part and slideMove.cut say where the move
   * stands), writing (levels in memory written to the disk to leave room for the next), saving
   * (the search saved, so that a crash loses no more than this: autosave) goal (a move of the
   * level reaches the goal, in a search from the start alone: the level is gone through again for
   * its first arrangement that does, from which the path is read, so that every run gives the same
   * path) or offloading (between two moves the disk of the engine's slideFolder is short of room,
   * and the search waits for its old levels to be moved to slideOffloadFolder, which gives that
   * room back; decision 0050; with slideOffloadWhenFull, an Efficiency mode search's window
   * levels, decision 0054). done of total: arrangements for visited, merging and goal, bytes for
   * writing, saving and offloading (total: what was to be moved as the part began; done: what has
   * been moved since); total is known as the part begins and may shrink as a merge's stages come
   * out smaller than they went in (goal ends before its total where the arrangement is found
   * early). ms: how long the part has run. Null while the search expands a move, and on other
   * grids.
   */
  slidePhase: {
    part: 'visited' | 'merging' | 'writing' | 'saving' | 'goal' | 'offloading';
    /** @minimum 0 */
    done: number;
    /** @minimum 0 */
    total: number;
    /** @minimum 0 */
    ms: number;
  } | null;
  /**
   * A sliding solve whose search keeps a window of levels (SlidingOptions.efficiency), once its
   * two ends have met: which half of the path it is making (first: from the start to the
   * arrangement the ends met at; second: from it to the goal), each a search of its own of so many
   * moves (0 where they are not known until it is searched: a half searched on the board where the
   * relaxed puzzle's search met, which takes that many or more, or where a search carried on as
   * the relaxed puzzle's met (slideCarriedFrom) fewer as well; and at such a meeting a half
   * searched in the relaxed puzzle, which takes no more than its end's depth, maybe fewer), how
   * deep that search has gone (both of its ends) and for how long it has run. searchDepth stays
   * where the ends met meanwhile, and slidePhase and searched tell of the half's search. Null
   * otherwise, and on other grids.
   */
  slideHalf: {
    half: 'first' | 'second';
    /** @minimum 0 */
    moves: number;
    /** @minimum 0 */
    depth: number;
    /** @minimum 0 */
    ms: number;
  } | null;
  /**
   * A sliding solve whose search was carried on as the relaxed puzzle's from a saved search that
   * keeps every level (SlidingOptions.efficiency with windowFromSaved, where
   * sliding.resumeAdvice's carryOn is relaxed; docs/SLIDE-RELAXED-SWITCH-PLAN.md): how many moves
   * deep the start end and the goal end of that saved search were, the move it was carried on from
   * being their sum. Told once this run (or, while paused, the last run) has taken such a search
   * up; null before, for any other search, after an abort or a refusal, and on other grids.
   */
  slideCarriedFrom: [number, number] | null;
  /**
   * While a sliding solve's run carries a saved search that keeps every level on in Efficiency
   * mode and writes its newest levels again in the keys of the search it makes (carryOn relaxed or
   * ranked; slidePickingUp is true meanwhile, and slidePhase merging tells the level's
   * arrangements): the level under way, level of the start or goal end of the saved search, with
   * written of levels written before it. Null otherwise.
   */
  slideRewrite: {
    end: 'start' | 'goal';
    /** @minimum 0 */
    level: number;
    /** @minimum 0 */
    written: number;
    /** @minimum 1 */
    levels: number;
  } | null;
  /**
   * While a sliding solve's search makes the level under way in parts because the disk is short
   * (every search's levels are made as the disk needs: at once while it has room, else in the
   * fewest passes, at most 8, whose need fits the free space;
   * docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, stage 1): which level of the start or goal end it is
   * (its depth there), in how many parts, the space the disk had free as it began and what making
   * it at once would need there (with what the search holds in memory, which a save writes). Each
   * part works out the level's moves again, so the level takes about that many times as long; the
   * levels, the solution and the saved search are those of a level made at once. Null otherwise,
   * and on other grids.
   */
  slideParts: {
    end: 'start' | 'goal';
    /** @minimum 1 */
    level: number;
    /** @minimum 2 */
    parts: number;
    /** @minimum 0 */
    freeBytes: number;
    /** @minimum 0 */
    needBytes: number;
  } | null;
  /**
   * A sliding solve whose search keeps a window of 4 levels or more (the switch of a full search
   * by Free Disk and Continue keeps 4; docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, answer 4): the
   * window, and the one-way repeats found in its oldest level over the whole search (a search
   * carried on counts on from its saved count), told as the search is taken up and after every
   * level. 0 says no repeat reached the window's edge; above 0, older repeats may go unseen, so a
   * start with no solution might not end (the moves found are right), and the solve's note says so
   * at its end. Told while the run is under way and once it stopped; null for any other search,
   * before such a search has begun in this run, and on other grids.
   */
  slideWindowEdge: {
    /** @minimum 4 */
    window: number;
    /** @minimum 0 */
    repeats: number;
  } | null;
  /**
   * A sliding solve whose search was made by a switch to newest moves only from a saved search
   * that keeps every level, or by the later relaxed switch from a search with a window
   * (SlidingOptions.windowFromSaved, relaxedFromWindow), and has deleted that saved search, no
   * longer needing it: the folder it was in and the bytes that freed on the disk (a file the
   * search made holds a link to frees nothing). Told from the run that deleted it while the solve
   * is carried on; null until then, for any other solve, where what was in the folder was kept
   * (the run's note says why), after solve.abort and a new solve, and on other grids.
   */
  slideFreed: {
    folder: string;
    /** @minimum 0 */
    bytes: number;
    /**
     * The window of levels that saved search kept: 0 where it kept every level; where it was the
     * board's own search with a window carried on as the relaxed puzzle's
     * (SlidingOptions.relaxedFromWindow), that window (3).
     * @minimum 0
     */
    window: number;
  } | null;
}

/**
 * How long a slide search will take to go deeper (the Solver's Performance Analysis): the time
 * each move deep took, the rate the times grow at (the geometric mean of the newest five ratios of
 * moves that took 20 ms or more), and from it every fifth move past the search's depth, eleven of
 * them (the first multiple of 5 past it and the ten after: 58 deep, 60 to 110): the next move
 * takes the last one's time times the growth, or as long as it has run when that is longer, each
 * move after it the one before times the growth. Times are held to a thousand years.
 */
export interface SlideForecast {
  /**
   * The moves searched to (the times known).
   * @minimum 0
   */
  depth: number;
  /**
   * How long each move took: entry k is move k + 1; null for a move not timed (searched before the
   * times were kept: a paused solve opened from a file without them has its moves so, and the
   * times go on from them). The growth and the estimates start once two moves in a row have been
   * timed.
   */
  levelMs: (number | null)[];
  /**
   * How long the move under way has run; 0 when none is.
   * @minimum 0
   */
  runningMs: number;
  /**
   * Each move's time over the one before; null when fewer than two measurable moves follow one
   * another (then there are no estimates).
   */
  growth: number | null;
  estimates: ({
    /**
     * Moves deep: a multiple of 5.
     * @minimum 1
     */
    depth: number;
    /**
     * How long that move will take.
     * @minimum 0
     */
    levelMs: number;
    /**
     * How long until the search has searched that deep, from now.
     * @minimum 0
     */
    fromNowMs: number;
  })[];
}

/** The debug statistics panel. */
export interface SolveStats {
  state: SolveState;
  solver: Solver;
  disassemblyEnabled: boolean;
  rotationsEnabled: boolean;
  /** @minimum 0 */
  hardwareThreads: number;
  /** @minimum 0 */
  assemblerThreads: number;
  /** @minimum 0 */
  disasmWorkers: number;
  /** @minimum 0 */
  assembliesFound: number;
  /** @minimum 0 */
  solutionsFound: number;
  /** @minimum 0 */
  inseparable: number;
  /** @minimum 0 */
  iterations: number;
  assemblyProgress: number;
  /** @minimum 0 */
  pending: number;
  /** @minimum 0 */
  peakPending: number;
  /** @minimum 0 */
  disasmCompleted: number;
  /** @minimum 0 */
  elapsedMs: number;
  /** @minimum 0 */
  prepareMs: number;
  /** @minimum 0 */
  reduceMs: number;
  /** @minimum 0 */
  assemblyMs: number;
  /** @minimum 0 */
  disasmWorkMs: number;
  /** @minimum 0 */
  linearSearchMs: number;
  /** @minimum 0 */
  rotationSearchMs: number;
  /** @minimum 0 */
  drainMs: number;
  avgDisasmSeconds: number;
  running: TakeApartProgress[];
}

/** Why a run ended in error. */
export interface SolveFailure {
  /** The preparation's or the saved position's error; null for an internal error. */
  assembler:
    | 'tooManyUnits'
    | 'tooFewUnits'
    | 'cannotPlace'
    | 'cannotRestoreVersion'
    | 'cannotRestoreSyntax'
    | 'cannotRestoreInterrupted'
    | 'puzzleUnhandable'
    | null;
  /** The piece or number the error names. */
  param: number;
  message: string;
  file: string;
  line: number;
}

/** Where a piece is in an assembly. */
export interface Placement {
  /**
   * The problem's piece number (pieces are numbered part by part).
   * @minimum 0
   */
  piece: number;
  placed: boolean;
  /** @minimum 0 */
  transformation: number;
  at: Cell;
}

export interface SolutionRow {
  id: SolutionId;
  /**
   * Its place in the saved list.
   * @minimum 0
   */
  index: number;
  /**
   * The assembly number (the original shows it plus one).
   * @minimum 0
   */
  assembly: number;
  /**
   * The solution number (0 without a disassembly).
   * @minimum 0
   */
  solution: number;
  /**
   * Pieces placed.
   * @minimum 0
   */
  pieces: number;
  /**
   * The moves are stored; only the level summary; not taken apart (or found not to come apart).
   */
  disassembly: 'tree' | 'summary' | 'none';
  /**
   * A stacking solution's: its rod transfers (each three frames of its path), as the original
   * counted them; steps and movesText the same.
   */
  moves: number | null;
  rotations: number | null;
  /** Moves plus rotations. */
  steps: number | null;
  /** The level text, e.g. 3.1.1. */
  movesText: string | null;
}

/** A position of a movement explorer's tree. */
export interface MovementNode {
  /** @minimum 0 */
  node: number;
  /**
   * The root is its own parent.
   * @minimum 0
   */
  parent: number;
  /** The direction and the pieces moved, e.g. 'x: S1, S2.2'; empty for the root. */
  label: string;
  pieces: ({
    /** @minimum 0 */
    piece: number;
    at: Cell;
  })[];
  children: number[];
}

// ---- methods and events ----

/** Every method: its params, its result and the errcs it may answer. */
export interface Methods {
  /**
   * The colors in list order.
   * (color.json)
   */
  'color.list': {
    params: Record<string, never>;
    result: {
      colors: Color[];
    };
    errors: never;
  };
  /**
   * Adds a color (at most 63); every problem allows it on itself.
   * (color.json)
   */
  'color.add': {
    params: {
      rgb: Rgb;
    };
    result: {
      color: ColorId;
      revision: Revision;
    };
    errors: 'invalid_argument' | 'invalid_state';
  };
  /**
   * Changes how a color looks. Allowed while solving.
   * (color.json)
   */
  'color.edit': {
    params: {
      color: ColorId;
      rgb: Rgb;
    };
    result: Changed;
    errors: 'not_found';
  };
  /**
   * Removes a color: its cells revert to the shape's own color, the colors after it move up, the
   * problems with shapes using it lose their solutions.
   * (color.json)
   */
  'color.delete': {
    params: {
      color: ColorId;
    };
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * A new empty puzzle on a grid, or with tray a new Tilted Square puzzle (invalid_argument for a
   * tray on another grid than bricks, or a slope with down above over); the grid never changes.
   * The open document goes (as with document.open, document.openBytes and solve.importPaused): its
   * solves pause and are waited for, its analyses stop, its handles are dropped, and after the
   * reply its problems whose work the events were reporting get a last solve.state idle and
   * solution.analyseEnded (stopped); the revision counts on.
   * (document.json)
   */
  'document.new': {
    params: {
      grid: Grid;
      /**
       * A new Tilted Square puzzle (decision 0045), on the bricks grid only: the puzzle has this
       * tray, its board as the first shape and one problem whose result is the board.
       */
      tray?: TraySettings;
    };
    result: Snapshot;
    errors: 'invalid_argument';
  };
  /**
   * Opens a .xmpuzzle file (gzip or plain XML; one that inflates to more than 256 MiB is refused
   * as parse_error); what this version does not model is kept. The document's path is the file
   * read, unless `as` says otherwise (a rescue copy, document.saveRescue, reopened with `dirty`
   * and its `base`). The open document goes as with document.new. Its snapshot says who wrote the
   * file (`origin`, `fileVersion`), what opening it repaired (`repairs`) and whether the front end
   * saves it at once (`saveOnOpen`: never with `as`, `dirty` or `base`) and what its first save
   * asks (`firstSave`). A file opened with a loss among its repairs or a conversion, or a
   * BurrTools file, is `dirty` at once and document.changes lists why (kind opened), unless the
   * document stands for no file (`as` null).
   * (document.json)
   */
  'document.open': {
    params: {
      /** @minLength 1 */
      path: string;
      /**
       * The file the document stands for instead of `path`: the document's path, where
       * document.save writes (a rescue copy of a puzzle that has a file); null for none (a rescue
       * copy of an untitled puzzle).
       * @minLength 1
       */
      as?: string | null;
      /** The document starts with unsaved changes (a rescue copy): dirty until saved. */
      dirty?: boolean;
      /**
       * Only with `dirty` (else invalid_params): the base the rescue copy carried
       * (document.saveRescue's `base`, as it was given), so that document.changes lists what it
       * listed before the copy was written. One that is empty, of another version, cut short or
       * not of this copy is no error: the changes are then not known in detail (document.changes's
       * origin rescuedUnknown), as without it.
       */
      base?: string;
      /**
       * Only with `dirty` (else invalid_params): the first save's question the rescue copy's
       * record kept (document.saveRescue's `firstSave`), for a copy whose `base` is empty: the
       * reopened document's first save asks it (Snapshot's firstSave). A `base` carries it too.
       */
      firstSave?: FirstSave;
    };
    result: Snapshot;
    errors: 'io_error' | 'parse_error';
  };
  /**
   * Opens a puzzle from its file's bytes (gzip or plain XML; gzip that inflates to more than 256
   * MiB is refused as parse_error), base64; the document has no path unless one is given. The open
   * document goes as with document.new, with the open report as document.open's (`saveOnOpen` only
   * with a path, and so `dirty` for what opening dropped or converted).
   * (document.json)
   */
  'document.openBytes': {
    params: {
      data: string;
      /**
       * The file these bytes stand for: the document's path, where document.save writes (a rescue
       * copy of a puzzle that has a file).
       * @minLength 1
       */
      path?: string;
      /** The document starts with unsaved changes (a rescue copy): dirty until saved. */
      dirty?: boolean;
      /**
       * Only with `dirty` (else invalid_params): the base the rescue copy carried
       * (document.saveRescue's `base`, as it was given), so that document.changes lists what it
       * listed before the copy was written. One that is empty, of another version, cut short or
       * not of this copy is no error: the changes are then not known in detail (document.changes's
       * origin rescuedUnknown), as without it.
       */
      base?: string;
      /**
       * Only with `dirty` (else invalid_params): the first save's question the rescue copy's
       * record kept (document.saveRescue's `firstSave`), for a copy whose `base` is empty: the
       * reopened document's first save asks it (Snapshot's firstSave). A `base` carries it too.
       */
      firstSave?: FirstSave;
    };
    result: Snapshot;
    errors: 'invalid_argument' | 'parse_error';
  };
  /**
   * Imports another program's puzzle file (File ▸ Import ▸ PuzzleSolver3D or Puzzlecad (OpenSCAD))
   * as a new, untitled document with unsaved changes: a cube-grid puzzle with one problem, its
   * pieces one of each; Save then asks where to write the ShapeLogic file, never over the source.
   * The file is read by its path or from its bytes, exactly one of the two, as it is (never
   * decompressed), at most 256 MiB; one whose shapes would hold more than 2^27 cells together is
   * refused (parse_error), as is one the format's reader cannot take (the original's "Could not
   * load puzzle, sorry!"). The open document goes as with document.new.
   * (document.json)
   */
  'document.import': {
    params: {
      /**
       * puzzleSolver3D: a PuzzleSolver3D file (.puz): PIECE and RESULT size lines, each followed
       * by the shape's rows, its layers side by side. puzzlecad: a puzzlecad OpenSCAD file
       * (.scad): the pieces of its burr_plate and burr_piece calls, its first packing_box as the
       * result (else a cube of variable cells).
       */
      format: 'puzzleSolver3D' | 'puzzlecad';
      /** @minLength 1 */
      path?: string;
      /** The file's bytes, base64. */
      data?: string;
    };
    result: Snapshot;
    errors: 'invalid_argument' | 'io_error' | 'parse_error';
  };
  /**
   * The puzzlecad OpenSCAD file of a problem's pieces (File ▸ Export ▸ Puzzlecad (OpenSCAD)): the
   * distinct shapes of its parts but the result, or with `copies` each part as many times as the
   * problem has it (its maximum count; at most 4096 pieces); when that leaves none, every shape
   * but the result; every shape when no problem is given (or the `shapes` listed). Each is the
   * layers of its bounding box in one burr_plate, in the layout of puzzlecad's MagellanTIC.scad. A
   * sliding puzzle's start/goal shapes are never pieces; with `tray` (sliding puzzles only, else
   * invalid_argument) its trays are written too: the problem's board, else every board. A tray is
   * a floor layer under its bounding box with wall layers on it, the cells it leaves empty: `lip`
   * of them (at least one; none when it has no empty cell), and a lip grows the floor by a cell on
   * each side and walls the ring around it. On the cube grid the file is the original's, its
   * "burr_scal" comment typo fixed and without its disabled packing_box placeholder; on the
   * sliding grid each tray is a packing_box (all but the first disabled with *), then the pieces'
   * burr_plate (disabled while a box is written), scaled to [16, 16, 5.6] mm with beveled units
   * and no inset. The header comment names the document's file, or `name` when it has none
   * ("unknown" without either). Only for cube-grid and sliding puzzles with shapes (the original's
   * "Puzzlecad export is only available for cube-grid puzzles.", "Nothing to export."), and some
   * shape must have a cell ("Could not export puzzlecad file."): invalid_argument. Allowed while
   * solving.
   * (document.json)
   */
  'document.exportPuzzlecad': {
    params: {
      problem?: ProblemId;
      /**
       * The file being written, for the header when the document has no file. At most 255 bytes,
       * no control characters.
       */
      name?: string;
      /**
       * With a problem, each part as many times as the problem has it, not each distinct shape
       * once. Default false.
       */
      copies?: boolean;
      /**
       * A sliding puzzle's trays (its boards) as packing boxes; only on the sliding grid. Default
       * false.
       */
      tray?: boolean;
      /**
       * The height in cells of the wall around a tray (the tray grown by a cell on each side); 0,
       * the default, for none.
       * @minimum 0
       * @maximum 16
       */
      lip?: number;
      /**
       * Without a problem (giving both: invalid_params): the shapes to write as pieces, in this
       * order, rather than every shape; a start/goal shape is left out.
       * @minItems 1
       * @maxItems 65536
       */
      shapes?: ShapeId[];
    };
    result: {
      text: string;
    };
    errors: 'invalid_argument' | 'not_found';
  };
  /**
   * The puzzle on another grid (Edit ▸ Convert brick grid type to other): each cube of a cube-grid
   * puzzle becomes the cells that fill it (5x5x5 on the rhombic grid, 3x3x3 on the tetra-octa
   * grid), the shapes keep their names, the colors and the notes stay, and each problem's
   * definition is copied with its name, without its solutions. As the original, the document is
   * replaced: it has unsaved changes, nothing to undo, and keeps its path, so document.save writes
   * the converted puzzle over the file it came from. The grids a puzzle converts to are
   * engine.info's grids[].convertsTo; another is unsupported. Refused while solving
   * (invalid_state), and when the converted shapes would hold more than 2^27 cells together
   * (invalid_argument). The open document goes as with document.new.
   * (document.json)
   */
  'document.convertGrid': {
    params: {
      grid: Grid;
    };
    result: Snapshot;
    errors: 'unsupported' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * Saves (gzip, as the original) to the path given, or to the document's path; the document is
   * clean afterwards, but while a solve the file is behind runs. Never pauses, stops or waits for
   * a solve: each problem whose solve runs is written from its save copy, taken as the run goes
   * on, and `solving` says how (SavedSolve: a sliding search as of its last finished move, which
   * then saves itself in its folder at the end of the move under way; an assembly solve as at its
   * last pause or save point; a stacking problem as before its run; or the problem as before
   * Solve). An assembly solve is saved as it stands by a brief save point first: solve.savePoint
   * while progress.savePointMs is under 3 minutes, document.save once the run says atSavePoint
   * (kind now), then solve.continue. Refused (invalid_state) while solutions are taken apart
   * afterwards (solution.analyse), the tray's placements are tried or its other tilts. The
   * problems' games are the live ones (document.setPlayState), which are the file's from then on
   * (playUnsaved false). `revision` is the revision the caller last saw: when it is not of the
   * open document (another was opened since: an open sent while the caller made ready to save),
   * the save would write another puzzle, over that document's own file, and is refused (not_found:
   * the document of that revision is gone); nothing is written. A save clears the first save's
   * question (Snapshot's firstSave).
   * (document.json)
   */
  'document.save': {
    params: {
      /** @minLength 1 */
      path?: string;
      /**
       * The revision of the document the caller means to save (the app always gives it); none:
       * whatever document is open.
       */
      revision?: Revision;
    };
    result: {
      revision: Revision;
      path: string;
      /**
       * Each problem written from its solve's save copy, in list order: those whose solve was
       * running, and those paused at the save point asked for (kind now). Empty when no solve ran.
       */
      solving: SavedSolve[];
    };
    errors: 'invalid_state' | 'io_error' | 'invalid_argument' | 'not_found';
  };
  /**
   * The file's bytes as plain XML, base64, without marking the document clean, with the problems'
   * live games (document.setPlayState): what document.save would write now, a problem whose solve
   * runs as its save copy has it (never by pausing the run; a sliding search so written saves
   * itself at the end of its move, as after document.save), refused (invalid_state) as
   * document.save is. document.openBytes takes them (or gzip-compressed bytes, as a .xmpuzzle file
   * is).
   * (document.json)
   */
  'document.saveBytes': {
    params: Record<string, never>;
    result: {
      data: string;
    };
    errors: 'invalid_state';
  };
  /**
   * Writes the rescue copy (the app's crash copy of a document with unsaved changes, as the
   * original's __rescue.xmpuzzle) to the path given: the file's bytes, with the problems' live
   * games (document.setPlayState), gzip-compressed at the fastest level (not a save's level 9, so
   * the bytes differ from a saved file's), replacing the file only once the new one is whole (a
   * temporary file beside it, synced and renamed over it); the document is not marked clean.
   * document.open with `as` and `dirty` reopens it. `revision` is the revision the caller last
   * saw: when it is not of the open document (another was opened since, or a new engine runs after
   * a crash), the copy would hold another puzzle and is refused (invalid_state). Written while
   * solves run, as saveBytes is: each problem whose solve runs as its save copy has it, never by
   * pausing the run (a sliding search so written saves itself at the end of the move under way, so
   * that its folder holds it at least as far as the copy says); refused (invalid_state) as
   * document.save is. `base` goes with the copy: document.open with it lists the changes as they
   * were.
   * (document.json)
   */
  'document.saveRescue': {
    params: {
      /**
       * The copy's file (the app's, in its data folder).
       * @minLength 1
       */
      path: string;
      revision: Revision;
    };
    result: {
      /** The revision the copy holds. */
      revision: Revision;
      /**
       * What document.changes compares the document with (the file as opened or last saved), as
       * this copy needs it: text for document.open's or openBytes's `base` when the copy is
       * reopened, to keep as it is beside the copy and read nothing of. At most 1 MiB; empty when
       * the changes are not known in detail (a copy reopened without its base) or it would be
       * longer.
       */
      base: string;
      /**
       * The question the document's first save still asks (Snapshot's firstSave), for the copy's
       * record: document.open's `firstSave` gives it back when the copy is reopened without a
       * `base` (none known, or past its longest), which carries it otherwise.
       */
      firstSave: FirstSave | null;
    };
    errors: 'invalid_state' | 'io_error';
  };
  /**
   * The document's lists and state.
   * (document.json)
   */
  'document.get': {
    params: Record<string, never>;
    result: Snapshot;
    errors: never;
  };
  /**
   * How the document differs from its saved state (the file as opened or last saved, or what it
   * began as: `origin`), worked out when asked by comparing the two, never from a log of the
   * edits: an edit undone lists nothing. Each entry is one part and kind ("Problem “Board 1”": "1
   * solution found (212 moves)"; the solutions a merge still done brought "merged from
   * Bob.xmpuzzle", under one line for that file, "Merged from “Bob.xmpuzzle”": "41 solutions in 2
   * problems"), the lost ones first (what Don't Save throws away: solutions found, a solve's
   * results, a search no saved file carries on, a game played by hand), then the removed ones
   * (what Save takes out of the file), the edits and the minor ones; at most `limit` (default
   * 100), `more` telling how many were left out and `moreLost` how many of those are lost. A
   * paused sliding or stacking search is told with what it has saved in the settings' folders
   * (slideFolder, panexFolder), which are read, never written. A query: no revision, no
   * document.changed. Allowed while solving: a run's solutions are counted as they come, without a
   * revision, and its problem told as running. `revision` is the document's when the answer was
   * worked out: an answer is of that revision and of the games sent before it
   * (document.setPlayState).
   * (document.json)
   */
  'document.changes': {
    params: {
      /**
       * The most entries to answer (default 100); 0 for the counts alone.
       * @minimum 0
       * @maximum 1000
       */
      limit?: number;
    };
    result: UnsavedChanges;
    errors: never;
  };
  /**
   * The problems' live games (the Play tab's, as the file had them or the page last sent them:
   * document.setPlayState), in the problems' order; problems without one are left out. `saved`:
   * the game is the one the file has. Allowed while solving.
   * (document.json)
   */
  'document.playStates': {
    params: Record<string, never>;
    result: {
      play: PlayState[];
    };
    errors: never;
  };
  /**
   * Sets a problem's live game, the Play tab's game as it is played (decision 0039), or none
   * (null): the page sends the whole game after its changes, and the engine keeps the latest copy
   * beside the document, as text it never reads, to write into every file it writes
   * (document.save, saveBytes, saveRescue). No edit: no undo step, no revision, no
   * document.changed, `dirty` unchanged; `unsaved` is the snapshot's `playUnsaved` after it.
   * Allowed while solving (the files are written only when no run is active). `revision` is the
   * revision the caller last saw: when it is not of the open document (another was opened since,
   * or a new engine runs after a crash), the game is of another puzzle and is refused
   * (invalid_state). The text's CR LF and lone CR are kept as LF, as the file gives them back, so
   * the game saved and read again is the same. A text with control characters other than tab and
   * line breaks, one over 16 MiB, or `at` above `moves` is refused (invalid_argument).
   * (document.json)
   */
  'document.setPlayState': {
    params: {
      problem: ProblemId;
      revision: Revision;
      game: PlayGame | null;
    };
    result: {
      /** A live game differs from the file's (Snapshot.playUnsaved) after the call. */
      unsaved: boolean;
    };
    errors: 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * The puzzle's comment. Allowed while solving. Control characters other than tab, newline and
   * carriage return are refused (the file is XML 1.0); a name (shape.rename, problem.rename)
   * refuses line breaks as well, since an attribute would give them back as spaces.
   * (document.json)
   */
  'document.setNotes': {
    params: {
      text: string;
    };
    result: Changed;
    errors: 'invalid_argument';
  };
  /**
   * Undoes the last step. Refused while solving or inside edit.begin / edit.end.
   * (document.json)
   */
  'edit.undo': {
    params: Record<string, never>;
    result: Changed;
    errors: 'invalid_state';
  };
  /**
   * Redoes the last undone step.
   * (document.json)
   */
  'edit.redo': {
    params: Record<string, never>;
    result: Changed;
    errors: 'invalid_state';
  };
  /**
   * The labels of the undo and redo steps.
   * (document.json)
   */
  'edit.history': {
    params: Record<string, never>;
    result: {
      /** Oldest first; the last is undone next. */
      undo: string[];
      /** The first is redone next. */
      redo: string[];
    };
    errors: never;
  };
  /**
   * Groups the following calls into one undo step (a drag across cells); groups do not nest.
   * (document.json)
   */
  'edit.begin': {
    params: {
      label?: string;
    };
    result: Empty;
    errors: 'invalid_state';
  };
  /**
   * Ends the group; an empty group leaves no step.
   * (document.json)
   */
  'edit.end': {
    params: Record<string, never>;
    result: Changed;
    errors: 'invalid_state';
  };
  /**
   * Tells the engine which protocol the client speaks; a client calls it first. The engine answers
   * with the protocol it will speak (this version: 1) or refuses one it does not know
   * (unsupported), so that when the protocol changes, old and new clients can be told apart.
   * (engine.json)
   */
  'engine.hello': {
    params: {
      /**
       * The protocol the client speaks.
       * @minimum 1
       */
      protocol: number;
    };
    result: {
      /** @minimum 1 */
      protocol: number;
      name: 'shapelogic_engine';
      version: string;
    };
    errors: 'unsupported';
  };
  /**
   * The engine's version, the grids and solvers it knows, the machine's threads, and its methods.
   * (engine.json)
   */
  'engine.info': {
    params: Record<string, never>;
    result: {
      name: 'shapelogic_engine';
      version: string;
      /**
       * Raised when a change breaks clients.
       * @minimum 1
       */
      protocol: number;
      grids: ({
        grid: Grid;
        label: string;
        /** It has an assembler. */
        assemble: boolean;
        /** It has a take-apart. */
        disassemble: boolean;
        /**
         * This version solves its puzzles: every grid (stacking since the deferred plan's part
         * 3b).
         */
        supported: boolean;
        /**
         * The size of a new shape in each direction, in cells.
         * @minimum 1
         */
        defaultSize: number;
        /**
         * shape.resize counts in blocks of this many cells.
         * @minimum 1
         */
        sizeUnit: number;
        /**
         * The grids document.convertGrid converts its puzzles to (the original's Convert brick
         * grid type to other): rhombic and tetraOcta for bricks, none for the others.
         */
        convertsTo: Grid[];
        /**
         * Its cells are the cube grid's, one mesh unit each (bricks, sliding, stacking): a layer
         * of the editor's plane is one unit thick, and a mesh's cells are its unit cubes.
         */
        cubeLike: boolean;
        /**
         * Where a cell lies in mesh units (the original's recalcSpaceCoordinates): this matrix
         * times the cell's coordinates. Linear, so a cell minus a hotspot maps as one: where a
         * placed piece's mesh goes.
         */
        cellToMesh: Matrix3;
        /**
         * The size in mesh units of a space of size s (the original's calculateSize: the box the
         * meshes lie in, from 0): offset + matrix · u, where u is s in whole blocks of `unit`
         * cells per axis, rounded up.
         */
        extent: {
          /**
           * Cells per block: 5 on the rhombic grid, 3 on the tetra-octa grid, else 1.
           * @minimum 1
           */
          unit: number;
          matrix: Matrix3;
          /**
           * @minItems 3
           * @maxItems 3
           */
          offset: [number, number, number];
        };
      })[];
      solvers: ({
        solver: Solver;
        label: string;
      })[];
      /**
       * The solver of sliding puzzles, one: the Sliding Puzzle Solver (the Solver Type a sliding
       * puzzle shows; there is none to choose).
       */
      slidingSolvers: ({
        solver: SlidingSolver;
        label: string;
      })[];
      /**
       * The solvers of stacking puzzles (SolveOptions.stacking.solver), with the original's menu
       * labels. The original offered one, by the problem's rod set: the Panex Solver for Panex
       * columns, else the Stacking Solver, which a solve without a solver named uses too.
       */
      stackingSolvers: ({
        solver: StackingSolver;
        label: string;
      })[];
      /** @minimum 1 */
      hardwareThreads: number;
      /** @minimum 1 */
      maxThreads: number;
      /**
       * The machine's physical memory in bytes; 0 when it cannot be read. The automatic
       * searchMemoryGB is half of it.
       * @minimum 0
       */
      memoryBytes: number;
      methods: string[];
    };
    errors: never;
  };
  /**
   * Replies, then ends the engine: its solves pause and are waited for (end of input does the
   * same).
   * (engine.json)
   */
  'engine.shutdown': {
    params: Record<string, never>;
    result: Empty;
    errors: never;
  };
  /**
   * The engine's settings.
   * (engine.json)
   */
  'settings.get': {
    params: Record<string, never>;
    result: Settings;
    errors: never;
  };
  /**
   * Changes some settings; the others stay. A smaller undo depth drops the oldest steps.
   * (engine.json)
   */
  'settings.set': {
    params: {
      /**
       * @minimum 1
       * @maximum 10000
       */
      undoDepth?: number;
      /**
       * @minimum 0
       * @maximum 256
       */
      threads?: number;
      solver?: Solver;
      slideFolder?: string;
      /**
       * @minimum 0
       * @maximum 1000000
       */
      slideDiskGB?: number;
      /**
       * @minimum 0
       * @maximum 100
       */
      slideDiskPercent?: number;
      /**
       * @minimum 0
       * @maximum 1000000
       */
      slideMinFreeGB?: number;
      slideOffloadFolder?: string;
      /**
       * @minimum 0
       * @maximum 1000000
       */
      slideOffloadDiskGB?: number;
      /**
       * @minimum 0
       * @maximum 100
       */
      slideOffloadDiskPercent?: number;
      /**
       * @minimum 0
       * @maximum 1000000
       */
      slideOffloadMinFreeGB?: number;
      slideOffloadWhenFull?: boolean;
      panexFolder?: string;
      /**
       * @minimum 0
       * @maximum 1000000
       */
      panexDiskGB?: number;
      /**
       * @minimum 0
       * @maximum 1000000
       */
      searchMemoryGB?: number;
      log?: LogSetting;
    };
    result: Settings;
    errors: never;
  };
  /**
   * Starts preparing an assembly search of a problem to explore (Prepare in the original): the
   * reply gives the handle at once, and the matrix is built on a thread of the explorer's own,
   * from a copy of the puzzle. explore.ready tells when the handle can be used, or why it cannot;
   * explore.preparing tells how far the build is meanwhile; explore.close ends a build under way.
   * Until explore.ready the handle's other methods answer invalid_state.
   * (explore.json)
   */
  'explore.openAssembly': {
    params: {
      problem: ProblemId;
      solver?: Solver;
      keepMirrors?: boolean;
      keepRotations?: boolean;
      completeRotations?: boolean;
      strictColors?: boolean;
      /** Default true. */
      reduce?: boolean;
    };
    result: {
      handle: AssemblyExplorerHandle;
      /** @minimum 0 */
      pieces: number;
    };
    errors: 'not_found' | 'invalid_argument' | 'unsupported';
  };
  /**
   * Every placement of a piece in the result, in the assembler's order.
   * (explore.json)
   */
  'explore.placements': {
    params: {
      handle: AssemblyExplorerHandle;
      /** @minimum 0 */
      piece: number;
    };
    result: {
      placements: ({
        /** @minimum 0 */
        transformation: number;
        at: Cell;
      })[];
    };
    errors: 'not_found' | 'invalid_argument' | 'unsupported' | 'invalid_state';
  };
  /**
   * Advances the search 'steps' steps (default 1) and returns the pieces placed now.
   * (explore.json)
   */
  'explore.step': {
    params: {
      handle: AssemblyExplorerHandle;
      /**
       * @minimum 1
       * @maximum 1000000
       */
      steps?: number;
    };
    result: {
      /** How far the search is, 0 to 1. */
      finished: number;
      placements: Placement[];
    };
    errors: 'not_found' | 'invalid_state';
  };
  /**
   * Opens the movement browser on a saved solution's assembly: the root position.
   * (explore.json)
   */
  'explore.openMovements': {
    params: {
      problem: ProblemId;
      solution: SolutionId;
      /** The analysis also tries 90 degree turns. */
      rotations?: boolean;
    };
    result: {
      handle: MovementExplorerHandle;
      root: MovementNode;
      /**
       * The grid's movement directions as labeled ('x', '-x', ...): direction d forward is label
       * 2d, reversed 2d + 1.
       */
      directions: string[];
      /**
       * Direction d's step in grid coordinates (reversed: negated), one per direction: what
       * explore.findMatching's delta is one of (a label does not say how far a step goes: a
       * prism's x step is 2).
       */
      vectors: Cell[];
    };
    errors: 'not_found' | 'unsupported';
  };
  /**
   * A position of the tree.
   * (explore.json)
   */
  'explore.node': {
    params: NodeParam;
    result: MovementNode;
    errors: 'not_found';
  };
  /**
   * Adds every position one move away from a node (Analyze); returns the new ones.
   * (explore.json)
   */
  'explore.analyse': {
    params: NodeParam;
    result: {
      nodes: MovementNode[];
    };
    errors: 'not_found';
  };
  /**
   * Adds the position where the given pieces moved one step in a direction (Add Movement), valid
   * or not; returns it (or the child already there).
   * (explore.json)
   */
  'explore.addMove': {
    params: {
      handle: MovementExplorerHandle;
      /** @minimum 0 */
      node: number;
      /** @minItems 1 */
      pieces: number[];
      /** @minimum 0 */
      direction: number;
      reverse?: boolean;
    };
    result: MovementNode;
    errors: 'not_found' | 'invalid_argument';
  };
  /**
   * The first valid move that moves a piece by a vector, taking as few others as needed; its
   * position.
   * (explore.json)
   */
  'explore.findMatching': {
    params: {
      handle: MovementExplorerHandle;
      /** @minimum 0 */
      node: number;
      /** @minimum 0 */
      piece: number;
      delta: Cell;
    };
    result: MovementNode;
    errors: 'not_found' | 'invalid_argument';
  };
  /**
   * Keeps only the path from the root to a node (Prune Tree).
   * (explore.json)
   */
  'explore.prune': {
    params: NodeParam;
    result: Empty;
    errors: 'not_found';
  };
  /**
   * Closes an explorer of either kind. An assembly explorer still being prepared is stopped: no
   * explore.ready follows.
   * (explore.json)
   */
  'explore.close': {
    params: {
      handle: AssemblyExplorerHandle | MovementExplorerHandle;
    };
    result: Empty;
    errors: 'not_found';
  };
  /**
   * The STL parameters of a grid, in order, as the original's export dialog showed them: name,
   * kind of value, default, tooltip. The values of export.stlMesh and export.stl follow this
   * order.
   * (export.json)
   */
  'export.stlParameters': {
    params: {
      /** Default: the document's. */
      grid?: Grid;
    };
    result: {
      parameters: StlParameter[];
    };
    errors: never;
  };
  /**
   * A shape's STL mesh for the parameter values, as a binary frame with the arrays of a MeshFrame
   * (the export dialog's preview: the mesh before its coplanar faces are merged for the file),
   * with the volume it encloses (the dialog's 'Volume: x cubic-units'). Refused with the
   * original's words for a shape with variable cells, a value out of range, more than 6 recursions
   * on the sphere grid (not a limit of the original: its mesh failed from 6 on), or a mesh that
   * comes out faulty ('The generated mesh is faulty in some way, try to tweak the parameter').
   * (export.json)
   */
  'export.stlMesh': {
    params: {
      shape: ShapeId;
      parameters?: StlValues;
    };
    result: {
      frame: Frame;
      /** @minimum 0 */
      triangles: number;
      /** @minimum 0 */
      vertices: number;
      /**
       * @minItems 3
       * @maxItems 3
       */
      lo: [number, number, number];
      /**
       * @minItems 3
       * @maxItems 3
       */
      hi: [number, number, number];
      hotspot: Cell;
      /** In cubic units of the unit size (the mesh's own units). */
      volume: number;
    };
    errors: 'not_found' | 'invalid_argument';
  };
  /**
   * A shape's STL file, as a binary frame with one array, file (u8): the mesh for the parameter
   * values with its coplanar faces merged and triangulated again, each face a fan of triangles,
   * binary or text as the original wrote it. Refused as export.stlMesh.
   * (export.json)
   */
  'export.stl': {
    params: {
      shape: ShapeId;
      parameters?: StlValues;
      /** Binary STL (the dialog's 'Binary STL'); default true. Otherwise text. */
      binary?: boolean;
      /**
       * What the file says its solid is: the binary header (its first 80 bytes) or the text's
       * 'solid' line; the original wrote the file's name there. Default empty. No control
       * characters, at most 255 bytes.
       */
      name?: string;
    };
    result: {
      frame: Frame;
    };
    errors: 'not_found' | 'invalid_argument';
  };
  /**
   * What the original's Export Solution Pieces to STL writes for a saved solution: the distinct
   * shapes its assembly places (not the problem's counts), in shape order, with how many copies
   * and their file's name: the shape's name, or S<n> without one, every byte but ASCII letters,
   * digits, '-' and '_' made '_', '-S<n>' added when an earlier piece's file has that name, then
   * '.stl'. Allowed while solving.
   * (export.json)
   */
  'export.solutionPieces': {
    params: {
      problem: ProblemId;
      solution: SolutionId;
    };
    result: {
      pieces: ({
        shape: ShapeId;
        /** @minimum 1 */
        count: number;
        /** @minLength 5 */
        fileName: string;
      })[];
    };
    errors: 'not_found';
  };
  /**
   * The file names of shapes' STL files when several are exported together (File ▸ Export ▸ STL
   * with several shapes, a file each in one folder), in the order given, named as
   * export.solutionPieces names them: the shape's name, or S<n> without one, every byte but ASCII
   * letters, digits, '-' and '_' made '_', '-S<n>' added when an earlier shape's file has that
   * name, then '.stl'. Allowed while solving.
   * (export.json)
   */
  'export.stlFileNames': {
    params: {
      /**
       * @minItems 1
       * @maxItems 65536
       */
      shapes: ShapeId[];
    };
    result: {
      fileNames: string[];
    };
    errors: 'not_found';
  };
  /**
   * Reads B, the other file, into the side document, in place of an earlier one (and its list):
   * from its `path` (as document.open reads it; its last part, the name its words give it, held to
   * `name`'s rules), or from its file's bytes in base64 (`data`) with the `name` its words give
   * it. B is only read; it may be on another grid (merge.plan then answers with a refusal).
   * Allowed while solving.
   * (merge.json)
   */
  'merge.open': {
    params: {
      /** @minLength 1 */
      path?: string;
      /** B's file's bytes, base64, with `name`; instead of `path`. */
      data?: string;
      /**
       * Only with `data`: B's file name as the words name it ("Bob.xmpuzzle"); at most 255 bytes,
       * no control characters.
       * @minLength 1
       */
      name?: string;
    };
    result: {
      /** B's file name, as the list's words give it: `path`'s last part, or `name`. */
      name: string;
      grid: Grid;
      /** @minimum 0 */
      shapes: number;
      /** @minimum 0 */
      problems: number;
      /**
       * The saved solutions of all of B's problems.
       * @minimum 0
       */
      solutions: number;
    };
    errors: 'io_error' | 'parse_error' | 'invalid_argument';
  };
  /**
   * Makes the list of what differs between the open puzzle and B (merge.open), in place of an
   * earlier one: one item for each part both have and for each part only one has, with its status,
   * the choices it allows, the default one and what it needs. The list is of this revision of the
   * document only: merge.apply refuses it once the document changed. Two puzzles on different
   * grids, or with different trays, give a list with a `refusal` and no items. Refused while
   * solving (a solve writes its problem): pause first; the list made before stays.
   * (merge.json)
   */
  'merge.plan': {
    params: Record<string, never>;
    result: MergePlan;
    errors: 'invalid_state';
  };
  /**
   * What merge.apply would do with these choices, changing nothing (the dry run): the choices with
   * what a chosen item needs pulled in, the names B's parts get where this puzzle uses theirs,
   * what of this puzzle would be replaced, and the summary line (which says whether the
   * unrecognized data of either file is kept or left out, as `keepUnrecognized` has it). Allowed
   * while solving.
   * (merge.json)
   */
  'merge.preview': {
    params: {
      choices: MergeChoiceList;
      keepUnrecognized?: MergeKeepUnrecognized;
    };
    result: MergePreview;
    errors: 'invalid_state' | 'invalid_argument';
  };
  /**
   * Merges B into the open puzzle as merge.preview of the same choices shows it: what a chosen
   * item needs comes with it, as the preview pulled it in, so the choices (and `keepUnrecognized`)
   * sent to merge.preview are the ones to send here. One undo step, verified before it is kept (a
   * mismatch puts everything back and is internal); then document.changed. A merge that changes
   * nothing (B holds nothing this puzzle lacks, or every choice keeps this puzzle's) makes no step
   * and keeps the revision. Refused while solving, and for a list made before the document last
   * changed (make it again).
   * (merge.json)
   */
  'merge.apply': {
    params: {
      choices: MergeChoiceList;
      keepUnrecognized?: MergeKeepUnrecognized;
    };
    result: MergeOutcome;
    errors: 'invalid_state' | 'invalid_argument' | 'internal';
  };
  /**
   * Drops the side document and its list (none open: nothing to do).
   * (merge.json)
   */
  'merge.close': {
    params: Record<string, never>;
    result: Empty;
    errors: never;
  };
  /**
   * A shape of B as shape.mesh draws one of the open puzzle's: for the list's detail, beside A's
   * (an item's `b`).
   * (merge.json)
   */
  'merge.shapeMesh': {
    params: {
      /** B's shape, by the side document's id (an item's `b`). */
      shape: ShapeId;
      /** Default drawing. */
      style?: MeshStyle;
      /**
       * As shape.mesh's.
       * @minimum 0
       */
      transformation?: number;
    };
    result: MeshFrame;
    errors: 'invalid_state' | 'not_found' | 'invalid_argument';
  };
  /**
   * Opens the playback of a saved solution. With its moves stored the poses follow the steps;
   * without them (not taken apart, found not to come apart, or only the level summary kept) steps
   * is 0 and every pose is the assembled one, so every solution is shown through one path.
   * (playback.json)
   */
  'playback.open': {
    params: {
      problem: ProblemId;
      solution: SolutionId;
    };
    result: {
      handle: PlaybackHandle;
      /**
       * Moves and turns: step 0 is assembled, 'steps' apart; 0 without a disassembly.
       * @minimum 0
       */
      steps: number;
      /** The level text; null without a disassembly. */
      movesText: string | null;
      pieces: ({
        /**
         * The problem's piece number.
         * @minimum 0
         */
        piece: number;
        /** @minimum 0 */
        part: number;
        shape: ShapeId;
        /** S1, or the shape's name, with ' #2' for the second piece of a part. */
        name: string;
        /**
         * The orientation of the piece's mesh (playback.mesh).
         * @minimum 0
         */
        orientation: number;
      })[];
    };
    errors: 'not_found' | 'invalid_argument' | 'unsupported';
  };
  /**
   * The mesh of piece i (of playback.open's pieces) in its assembly orientation, centerd as the
   * poses expect; in any style (wireframe pieces, showing through solid ones).
   * (playback.json)
   */
  'playback.mesh': {
    params: {
      handle: PlaybackHandle;
      /**
       * An index into pieces.
       * @minimum 0
       */
      piece: number;
      /** Default drawing. */
      style?: MeshStyle;
    };
    result: MeshFrame;
    errors: 'not_found' | 'invalid_argument';
  };
  /**
   * Every piece's pose at steps from 'from' to 'to' (default the whole disassembly),
   * samplesPerStep samples a step (default 8), as a frame: step (f32 per sample), translation
   * (f32, xyz per sample and piece), rotation (f32, quaternion xyzw), visible (u8, padded).
   * (playback.json)
   */
  'playback.poses': {
    params: {
      handle: PlaybackHandle;
      /** @minimum 0 */
      from?: number;
      /** @minimum 0 */
      to?: number;
      /**
       * @minimum 1
       * @maximum 256
       */
      samplesPerStep?: number;
    };
    result: Poses;
    errors: 'not_found' | 'invalid_argument' | 'internal';
  };
  /**
   * The keyframes of an animation (the glTF export's sampler): time (f32 seconds per keyframe),
   * translation, rotation, visible as playback.poses; forward, holds, and back again with
   * reassemble.
   * (playback.json)
   */
  'playback.track': {
    params: {
      handle: PlaybackHandle;
      /**
       * @minimum 1
       * @maximum 256
       */
      samplesPerStep?: number;
      /** @minimum 0.001 */
      secondsPerStep?: number;
      reassemble?: boolean;
    };
    result: Poses;
    errors: 'not_found' | 'internal';
  };
  /**
   * Closes a playback.
   * (playback.json)
   */
  'playback.close': {
    params: {
      handle: PlaybackHandle;
    };
    result: Empty;
    errors: 'not_found';
  };
  /**
   * The problems in list order.
   * (problem.json)
   */
  'problem.list': {
    params: Record<string, never>;
    result: {
      problems: ProblemSummary[];
    };
    errors: never;
  };
  /**
   * A problem in full (read under the solve's lock while it runs).
   * (problem.json)
   */
  'problem.get': {
    params: ProblemProblemParam;
    result: ProblemDetail;
    errors: 'not_found';
  };
  /**
   * Adds a problem; it allows each color on itself. Allowed while solving: the solves go on.
   * (problem.json)
   */
  'problem.create': {
    params: Record<string, never>;
    result: ProblemMade;
    errors: 'invalid_argument';
  };
  /**
   * Adds a copy of a problem's definition (no name, no solutions), of one being solved too.
   * Allowed while solving: the solves go on.
   * (problem.json)
   */
  'problem.duplicate': {
    params: ProblemProblemParam;
    result: ProblemMade;
    errors: 'not_found' | 'invalid_argument';
  };
  /**
   * Removes a problem.
   * (problem.json)
   */
  'problem.delete': {
    params: ProblemProblemParam;
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * Moves a problem to a place in the list.
   * (problem.json)
   */
  'problem.move': {
    params: {
      problem: ProblemId;
      /** @minimum 0 */
      toIndex: number;
    };
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * The problem's name.
   * (problem.json)
   */
  'problem.rename': {
    params: {
      problem: ProblemId;
      name: string;
    };
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * Makes a shape the result (it stops being a piece); a different result removes the solutions.
   * On a sliding puzzle the result is a start/goal shape (a board; another shape is refused,
   * invalid_argument), and the pieces stamped on it become parts. Refused (invalid_argument) on a
   * stacking puzzle, whose problems stand on a rod set instead (stacking.setProblemRodSet).
   * (problem.json)
   */
  'problem.setResult': {
    params: ProblemShape;
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * Leaves the problem without a result (not in the original); the solutions go. Nothing changes
   * when it has none. Refused (invalid_argument) on a stacking puzzle, as problem.setResult.
   * (problem.json)
   */
  'problem.clearResult': {
    params: ProblemProblemParam;
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * The count range of a shape as pieces; max 0 removes it. The solutions stay, the counts become
   * unknown. Refused (invalid_argument) on a stacking puzzle, whose pieces follow its stacks
   * (stacking.json), and for a sliding puzzle's board, which is no piece.
   * (problem.json)
   */
  'problem.setPieceCount': {
    params: {
      problem: ProblemId;
      shape: ShapeId;
      /** @minimum 0 */
      min: number;
      /** @minimum 0 */
      max: number;
    };
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * One more of a shape (minimum and maximum). Refused (invalid_argument) on a stacking puzzle,
   * whose pieces follow its stacks (stacking.json).
   * (problem.json)
   */
  'problem.addPiece': {
    params: ProblemShape;
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * One fewer of a shape. Refused (invalid_argument) on a stacking puzzle, whose pieces follow its
   * stacks (stacking.json).
   * (problem.json)
   */
  'problem.removePiece': {
    params: ProblemShape;
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * One count range for every piece (the bulk range; a maximum below the minimum is raised to it).
   * Removes the solutions. Refused (invalid_argument) on a stacking puzzle, whose pieces follow
   * its stacks (stacking.json).
   * (problem.json)
   */
  'problem.setRangeAll': {
    params: {
      problem: ProblemId;
      /** @minimum 0 */
      min: number;
      /** @minimum 0 */
      max: number;
    };
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * One more of every shape but the result. Refused (invalid_argument) on a stacking puzzle, whose
   * pieces follow its stacks (stacking.json).
   * (problem.json)
   */
  'problem.addOneOfEach': {
    params: ProblemProblemParam;
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * Removes every piece and the solutions. Refused (invalid_argument) on a stacking puzzle, whose
   * pieces follow its stacks (stacking.json).
   * (problem.json)
   */
  'problem.removeAllPieces': {
    params: ProblemProblemParam;
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * Moves a shape's part one place earlier (-1) or later (+1): the pieces renumber. Refused
   * (invalid_argument) on a stacking puzzle, whose pieces follow its stacks (stacking.json).
   * (problem.json)
   */
  'problem.movePart': {
    params: {
      problem: ProblemId;
      shape: ShapeId;
      delta: -1 | 1;
    };
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * Puts all pieces of a shape in one exclusive group, or none (0). Refused (invalid_argument) on
   * sliding and stacking puzzles, which have no groups.
   * (problem.json)
   */
  'problem.setGroup': {
    params: {
      problem: ProblemId;
      shape: ShapeId;
      /** @minimum 0 */
      group: number;
    };
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * Puts 'count' pieces of a shape in group 'group' (0 takes them out): the groups editor. Refused
   * (invalid_argument) on sliding and stacking puzzles, which have no groups.
   * (problem.json)
   */
  'problem.setGroupCount': {
    params: {
      problem: ProblemId;
      shape: ShapeId;
      /** @minimum 1 */
      group: number;
      /** @minimum 0 */
      count: number;
    };
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * Removes a group from every shape. Refused (invalid_argument) on sliding and stacking puzzles,
   * which have no groups.
   * (problem.json)
   */
  'problem.deleteGroup': {
    params: {
      problem: ProblemId;
      /** @minimum 1 */
      group: number;
    };
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * Allows or forbids piece color on result color; removes the solutions.
   * (problem.json)
   */
  'problem.setColorRule': {
    params: {
      problem: ProblemId;
      pieceColor: ColorId;
      resultColor: ColorId;
      allowed: boolean;
    };
    result: Changed;
    errors: 'not_found' | 'invalid_state';
  };
  /**
   * Sets every color rule at once: each color on itself, all on all, or none.
   * (problem.json)
   */
  'problem.setColorRules': {
    params: {
      problem: ProblemId;
      preset: 'eachOnItself' | 'allowAll' | 'clear';
    };
    result: Changed;
    errors: 'not_found' | 'invalid_state';
  };
  /**
   * Whether the pieces can fill the result, and the original's status line.
   * (problem.json)
   */
  'problem.fit': {
    params: ProblemProblemParam;
    result: FitStats;
    errors: 'not_found';
  };
  /**
   * Brick, sliding or stacking; this version solves all three (supported is always true, kept for
   * clients that read it).
   * (problem.json)
   */
  'problem.kind': {
    params: ProblemProblemParam;
    result: {
      kind: 'brick' | 'sliding' | 'stacking';
      supported: boolean;
    };
    errors: 'not_found';
  };
  /**
   * Stores the Solver tab's settings with the problem (saved in the file; the original's
   * cb_SolverOptions). Replaces them all. Not while the problem is being solved.
   * (problem.json)
   */
  'problem.setSolverSettings': {
    params: {
      problem: ProblemId;
      settings: SolverSettings;
    };
    result: Changed;
    errors: 'not_found' | 'invalid_state';
  };
  /**
   * The shapes in list order.
   * (shape.json)
   */
  'shape.list': {
    params: Record<string, never>;
    result: {
      shapes: ShapeSummary[];
    };
    errors: never;
  };
  /**
   * A shape with its non-empty cells (of one layer, when asked).
   * (shape.json)
   */
  'shape.get': {
    params: {
      shape: ShapeId;
      /**
       * Only the cells with this z (the grid editor's XY plane; the cube editor's XZ and YZ planes
       * are the client's: filter the cells by y or x).
       * @minimum 0
       */
      layer?: number;
    };
    result: {
      shape: ShapeSummary;
      cells: ({
        at: Cell;
        state: CellState;
        /** Absent: the shape's own color. */
        color?: ColorId;
      })[];
    };
    errors: 'not_found';
  };
  /**
   * Adds an empty shape at the end: of a size in cells, or of the grid's default size. On a
   * stacking puzzle a disc of size 1 (the original's New), and no size may be given
   * (invalid_argument).
   * (shape.json)
   */
  'shape.create': {
    params: {
      size?: Size;
    };
    result: ShapeMade;
    errors: 'invalid_argument' | 'invalid_state';
  };
  /**
   * Adds a copy of a shape at the end.
   * (shape.json)
   */
  'shape.duplicate': {
    params: ShapeParam;
    result: ShapeMade;
    errors: 'not_found' | 'invalid_state' | 'invalid_argument';
  };
  /**
   * Removes a shape; the problems drop it.
   * (shape.json)
   */
  'shape.delete': {
    params: ShapeParam;
    result: Changed;
    errors: 'not_found' | 'invalid_state' | 'invalid_argument';
  };
  /**
   * Moves a shape to a place in the list; labels renumber. On a sliding puzzle the boards stay
   * above the pieces (a move across them is refused, invalid_argument), the boards are numbered by
   * place again, and the starts and goals follow; a stamped piece moved past the 255th place (a
   * mark is a byte) loses them, told in document.changed.notice.
   * (shape.json)
   */
  'shape.move': {
    params: {
      shape: ShapeId;
      /** @minimum 0 */
      toIndex: number;
    };
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * The shape's name (empty for none). On a sliding puzzle a start/goal shape's name is the user's
   * part (its board number stays; the name 'Board n' it shows without one, or its problem's 'Board
   * n - Start / Goal', leaves it empty), its problem is named after it, and a piece's name may not
   * begin with "sg:" or "__sggoal:" (invalid_argument).
   * (shape.json)
   */
  'shape.rename': {
    params: {
      shape: ShapeId;
      name: string;
    };
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * The weight: heavier shapes stay in place when taken apart.
   * (shape.json)
   */
  'shape.setWeight': {
    params: {
      shape: ShapeId;
      weight: number;
    };
    result: Changed;
    errors: 'not_found' | 'invalid_state';
  };
  /**
   * The shape's own color, or null for the default one.
   * (shape.json)
   */
  'shape.setColor': {
    params: {
      shape: ShapeId;
      rgb: Rgb | null;
    };
    result: Changed;
    errors: 'not_found' | 'invalid_state';
  };
  /**
   * Lays a picture over the shape's bounding box, upright, on a sliding puzzle (decision 0038): on
   * a piece, or on a board (a start/goal shape), whose floor shows it under the pieces; new image
   * bytes (a PNG or JPEG, at most 8192 pixels a side) or one the puzzle has, by its number. The
   * picture then turns, flips and moves with the cells; it takes the place of the ones the shape
   * had. Refused (invalid_argument) on other grids, for a shape without cells, bytes that are not
   * such a picture, or a part that misses it.
   * (shape.json)
   */
  'shape.setImage': {
    params: {
      shape: ShapeId;
      /** The image file, base64. Give this or 'image'. */
      data?: string;
      /**
       * A picture the puzzle has (ShapeImage.image). Give this or 'data'.
       * @minimum 0
       */
      image?: number;
      fit: ImageFit;
      /** The part of the picture shown, in its pixels. */
      src: PixelRect;
      /**
       * The picture of the tray's border (decision 0046) instead of the shape's own: laid over the
       * whole tray and shown on its border. A board only (invalid_argument otherwise). Default
       * false.
       */
      border?: boolean;
    };
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * Lays a stack of pictures over the shape's bounding box (decision 0047), the bottom one first,
   * in place of the ones it has: one undo step, none when nothing differs; an empty list takes
   * them off. Each is as for shape.setImage; all share the box, and turn, flip and move with the
   * cells together. Refused (invalid_argument) as shape.setImage is, and for more than 16
   * pictures.
   * (shape.json)
   */
  'shape.setImages': {
    params: {
      shape: ShapeId;
      /**
       * The pictures, the bottom one first.
       * @maxItems 16
       */
      layers: ImageLayer[];
      /**
       * The pictures of the tray's border (decision 0046) instead of the shape's own. A board
       * only. Default false.
       */
      border?: boolean;
    };
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * Takes the shape's pictures off, or with 'border' the pictures of its tray's border (nothing
   * changes when it has none).
   * (shape.json)
   */
  'shape.clearImage': {
    params: {
      shape: ShapeId;
      /** The border's picture instead of the shape's own. Default false. */
      border?: boolean;
    };
    result: Changed;
    errors: 'not_found' | 'invalid_state';
  };
  /**
   * Changes the border of a sliding puzzle's board (decision 0046): whether its tray shows one,
   * its corners, its material, its thickness, its color and its title. Only the fields given
   * change; one undo step. Refused (invalid_argument) for a shape that is no sliding puzzle's
   * board.
   * (shape.json)
   */
  'shape.setBorder': {
    params: {
      shape: ShapeId;
      enabled?: boolean;
      corners?: BorderCorners;
      material?: BorderMaterial;
      /**
       * 0 for a thin rim, else the rim's width in voxels.
       * @minimum 0
       * @maximum 10
       */
      thickness?: number;
      /** The border's own color, or null for none. */
      color?: Rgb | null;
      titlePlace?: BorderTitlePlace;
      /**
       * The tray's title, written on the rim where 'titlePlace' says; one line (a control
       * character becomes a space). Refused (invalid_argument) over 200 bytes of UTF-8.
       */
      title?: string;
    };
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * A picture of the puzzle: its file, which the client decodes and keeps by its hash (the
   * snapshot carries only the number and hash).
   * (shape.json)
   */
  'shape.imageData': {
    params: {
      /** @minimum 0 */
      image: number;
    };
    result: {
      type: 'image/png' | 'image/jpeg';
      /** @minimum 1 */
      width: number;
      /** @minimum 1 */
      height: number;
      hash: string;
      /** The file, base64. */
      data: string;
    };
    errors: 'not_found';
  };
  /**
   * Applies a tool to cells, each with the mirror and span options (the grid editor); cells
   * outside the space or not cells of the grid are left out. Several calls inside edit.begin /
   * edit.end are one undo step. Refused (invalid_argument) on a stacking puzzle, whose shapes are
   * discs (stacking.setDiscSize).
   * (shape.json)
   */
  'shape.setCells': {
    params: {
      shape: ShapeId;
      tool: CellTool;
      /** The color put on the cells; absent: none (the shape's own). */
      color?: ColorId;
      mirror?: Axes;
      span?: Axes;
      cells: Cell[];
    };
    result: CellsChanged;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * The same for every cell of a box, corners included, clamped to the space (the box selection's
   * fill and clear). Refused (invalid_argument) on a stacking puzzle, whose shapes are discs
   * (stacking.setDiscSize).
   * (shape.json)
   */
  'shape.setBox': {
    params: {
      shape: ShapeId;
      tool: CellTool;
      color?: ColorId;
      mirror?: Axes;
      span?: Axes;
      from: Cell;
      to: Cell;
    };
    result: CellsChanged;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * Sets the size in the editor's units (engine.info's sizeUnit); shrinking drops cells outside.
   * With toAll the other shapes grow by as much (they never shrink). Refused (invalid_argument) on
   * a stacking puzzle, whose shapes are discs (stacking.setDiscSize).
   * (shape.json)
   */
  'shape.resize': {
    params: {
      shape: ShapeId;
      size: Size;
      toAll?: boolean;
    };
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * The tool tabs' operations the document's grid offers, in the original's button order. The
   * sliding grid leaves out what would give a shape more layers (the nudges along Z, the turns
   * about X and Y, double, triple, the grid scale), as the original grayed them out.
   * (shape.json)
   */
  'shape.taskSet': {
    params: Record<string, never>;
    result: {
      tasks: ({
        task: ShapeTask;
        group: 'Flip' | 'Nudge' | 'Rotate' | 'Grid' | 'Shape' | 'Constrain' | 'Tools';
        /** The original's tooltip. */
        label: string;
        /** It can be applied to every shape at once. */
        toAll: boolean;
      })[];
    };
    errors: never;
  };
  /**
   * A tool tab operation on a shape (and, with toAll and a task that allows it, on every shape):
   * flip, rotate, nudge (refused when cells would leave the grid), prune, center, to origin,
   * minimize, double, triple, fill holes, the surface. Refused (invalid_argument) on a stacking
   * puzzle, whose shapes are discs (stacking.setDiscSize).
   * (shape.json)
   */
  'shape.task': {
    params: {
      shape: ShapeId;
      task: ShapeTask;
      toAll?: boolean;
    };
    result: {
      revision: Revision;
      /** The shape changed at all (cells, size or hotspot). */
      changed: boolean;
      /**
       * Cells whose state or color changed (fill holes: the holes filled).
       * @minimum 0
       */
      cellsChanged: number;
    };
    errors: 'not_found' | 'unsupported' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * The mesh (as shape.mesh, the drawing style) the shape would have after shape.task, worked out
   * on a copy: nothing changes. The client draws it as a ghost over the shape while the pointer is
   * on a tool tab button. The same refusals as shape.task (a nudge out of the grid is
   * invalid_argument), but allowed while solving.
   * (shape.json)
   */
  'shape.taskPreview': {
    params: {
      shape: ShapeId;
      task: ShapeTask;
    };
    result: MeshFrame;
    errors: 'not_found' | 'unsupported' | 'invalid_argument';
  };
  /**
   * The status window's row for one shape, with its status line.
   * (shape.json)
   */
  'shape.info': {
    params: ShapeParam;
    result: ShapeInfo;
    errors: 'not_found';
  };
  /**
   * The status window: a row per shape, in list order.
   * (shape.json)
   */
  'shape.table': {
    params: Record<string, never>;
    result: {
      rows: ShapeInfo[];
    };
    errors: never;
  };
  /**
   * The shape's mesh as the original's 3D view drew it, as a binary frame: in its own orientation,
   * or turned by a transformation of the grid (a Placement's), which is how an assembled solution,
   * a placement of the assembly explorer or a position of the movement explorer is drawn: the mesh
   * of the piece's transformation, at its cell minus the turned shape's hotspot
   * (MeshFrame.hotspot). Allowed while solving.
   * (shape.json)
   */
  'shape.mesh': {
    params: {
      shape: ShapeId;
      /** Default drawing. */
      style?: MeshStyle;
      /**
       * A number of the grid's symmetry table, mirrors included (bricks 0 to 47); absent or 0 is
       * the shape as it is. Beyond the table: invalid_argument.
       * @minimum 0
       */
      transformation?: number;
    };
    result: MeshFrame;
    errors: 'not_found' | 'invalid_argument';
  };
  /**
   * The grid editor's drawing of one layer of a space of the document's grid (at most 65536 cells
   * a layer): each cell's outline (a circle on the sphere grid) and the cell across each edge.
   * Units: a cube 1 by 1, prism triangles of side 1, spheres 1 apart, rhombic 5 by 5 cells and
   * tetrahedra-octahedra 3 by 3 cells to 1 by 1.
   * (shape.json)
   */
  'grid.geometry': {
    params: {
      size: Size;
      /** @minimum 0 */
      layer: number;
    };
    result: {
      width: number;
      height: number;
      cells: ({
        at: Cell;
        /** Counter-clockwise, y up. */
        polygon?: Point2[];
        /** Per edge (corner i to i + 1): the index in cells of the cell across it, -1 for none. */
        neighbors?: number[];
        circle?: {
          center: Point2;
          radius: number;
        };
      })[];
    };
    errors: 'invalid_argument';
  };
  /**
   * The cell across a side of a cell, in a space of the document's grid (the 3D view's tools that
   * add a cell at a face): the sides are numbered as a MeshFrame's voxelFace (Voxel::getNeighbor,
   * faces). Null when the cell across is outside the space. A cell outside the space or not a cell
   * of the grid, or a side the cell does not have: invalid_argument.
   * (shape.json)
   */
  'grid.neighbor': {
    params: {
      size: Size;
      cell: Cell;
      /**
       * The side, a MeshFrame's voxelFace.
       * @minimum 0
       */
      face: number;
    };
    result: {
      /** The cell across the side, or null when it is outside the space. */
      cell: Cell | null;
    };
    errors: 'invalid_argument';
  };
  /**
   * Adds a start/goal shape (the original's New Start/Goal) of 'size' cells (default 6 by 6 by 1,
   * the original took the selected shape's; a size [x, y] is one layer), all floor, numbered after
   * the others. No problem is made for it: a problem chooses it as its result (problem.setResult).
   * (sliding.json)
   */
  'sliding.addStartGoal': {
    params: {
      size?: TraySize;
    };
    result: {
      shape: ShapeId;
      revision: Revision;
    };
    errors: 'unsupported' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * The start/goal editor's click: the whole of a piece as its start (goal false) or its goal,
   * placed from a click on cell 'at' (y rises upwards, as in the grid editor): the piece's slice
   * on that layer with its top-left cell there, at the lowest height that puts a layer of the
   * piece on that layer and fits (on a tray of one layer, the piece's top-left cell there). A
   * piece the problem has one copy of moves there if it was elsewhere; one of several copies is
   * one more copy's start or goal, beside the others, refused once every copy has one; a copy that
   * is exactly there already is taken off. Refused (invalid_argument) with the reason when it does
   * not fit: off the floor, on another piece's or another copy's start or goal, a goal on a
   * corridor, every copy placed. The problem loses what it had found. One undo step.
   * (sliding.json)
   */
  'sliding.place': {
    params: {
      tray: ShapeId;
      piece: ShapeId;
      at: TrayCell;
      goal: boolean;
      /**
       * The problem shown, whose result must be this board (refused otherwise, invalid_argument):
       * the starts and goals are its own, its counts the copies. Without it, the board's first
       * problem.
       */
      problem?: ProblemId;
    };
    result: {
      /** The piece is there now (false: it was there and was taken off). */
      placed: boolean;
      revision: Revision;
    };
    errors: 'not_found' | 'unsupported' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * Takes off a problem's start or goal of the copy that covers a cell (the editor's right click),
   * not the piece's other copies. One undo step; nothing when none covers it.
   * (sliding.json)
   */
  'sliding.clearAt': {
    params: {
      tray: ShapeId;
      at: TrayCell;
      goal: boolean;
      /**
       * The problem whose starts and goals these are, whose result must be this board (refused
       * otherwise, invalid_argument). Without it, the board's first problem.
       */
      problem?: ProblemId;
    };
    result: {
      cleared: boolean;
      revision: Revision;
    };
    errors: 'not_found' | 'unsupported' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * Copies every start a problem has on its start/goal shape onto its goals (toGoal true), or
   * every goal onto its starts, replacing what that side had (the Puzzle workspace's Clone start
   * to goal and Clone goal to start). Refused (invalid_argument) with the reason when a start is
   * on a variable cell (a goal cannot be on one). The problem loses what it had found. One undo
   * step.
   * (sliding.json)
   */
  'sliding.clone': {
    params: {
      tray: ShapeId;
      toGoal: boolean;
      /**
       * The problem whose starts and goals these are, whose result must be this board (refused
       * otherwise, invalid_argument). Without it, the board's first problem.
       */
      problem?: ProblemId;
    };
    result: {
      revision: Revision;
    };
    errors: 'not_found' | 'unsupported' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * Takes every start (goal false) or every goal a problem has off its start/goal shape (the
   * Puzzle workspace's Clear Start position board and Clear Goal position board); cleared is
   * false, and nothing changes, when that side had none. The problem loses what it had found. One
   * undo step.
   * (sliding.json)
   */
  'sliding.clear': {
    params: {
      tray: ShapeId;
      goal: boolean;
      /**
       * The problem whose starts and goals these are, whose result must be this board (refused
       * otherwise, invalid_argument). Without it, the board's first problem.
       */
      problem?: ProblemId;
    };
    result: {
      cleared: boolean;
      revision: Revision;
    };
    errors: 'not_found' | 'unsupported' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * What a start/goal shape holds for a problem: its number and name, each cell's start and goal
   * (the piece stamped there, cells indexed x + X*(y + Y*z)), each copy placed with its cells,
   * whether it can be solved (the validity bar: null, or why not: starts or goals that are not
   * whole pieces, more of them than the problem has copies, or no piece with every copy at a start
   * and at a goal), the stamps larger than their pieces' copies (null, or the message), and its
   * floor cells.
   * (sliding.json)
   */
  'sliding.tray': {
    params: {
      tray: ShapeId;
      /**
       * The problem shown, whose result must be this board (refused otherwise, invalid_argument):
       * the starts and goals are its own, its counts the copies. Without it, the board's first
       * problem.
       */
      problem?: ProblemId;
    };
    result: {
      /** @minimum 0 */
      number: number;
      /** The user's part of its name; the board shows it, or 'Board n' while it is empty. */
      name: string;
      size: Size;
      starts: (ShapeId | null)[];
      goals: (ShapeId | null)[];
      error: string | null;
      overflow: string | null;
      /** @minimum 0 */
      floor: number;
      /**
       * Each copy of a piece placed, at a start (goal false) or a goal, its cells sorted lowest
       * layer first, top row first, left to right; marks that are not whole pieces come as one
       * entry.
       */
      placed: ({
        piece: ShapeId;
        goal: boolean;
        cells: Cell[];
      })[];
    };
    errors: 'not_found' | 'unsupported' | 'invalid_argument';
  };
  /**
   * Where sliding.place would put a piece: the cells, every layer (when no height fits, the lowest
   * that puts a layer of the piece on the layer of 'at'; none when no layer of the piece can be
   * there), whether it fits (and the original's reason when not), and whether a copy is exactly
   * there already (then the click takes it off). Changes nothing.
   * (sliding.json)
   */
  'sliding.preview': {
    params: {
      tray: ShapeId;
      piece: ShapeId;
      at: TrayCell;
      goal: boolean;
      /**
       * The problem shown, whose result must be this board (refused otherwise, invalid_argument):
       * the starts and goals are its own, its counts the copies. Without it, the board's first
       * problem.
       */
      problem?: ProblemId;
    };
    result: {
      cells: Cell[];
      fits: boolean;
      why: string | null;
      there: boolean;
    };
    errors: 'not_found' | 'unsupported' | 'invalid_argument';
  };
  /**
   * Whether optimized paths would narrow a sliding problem's search (decision 0029), from its
   * board and the starts and goals stamped: the largest grid that divides the board's floor, whose
   * cells some piece (a block) measures a multiple of and on whose lines every such piece starts
   * and fills its goals, and that leaves fewer stops; with it, every piece stops only where pieces
   * of its cells start or fill a goal, or where it fits in a block's hole. The Solver asks before
   * a solve whether to use it (SlidingOptions.optimizedPaths), and whether the board has the
   * relaxed puzzle (relaxed). Changes nothing.
   * (sliding.json)
   */
  'sliding.gridAdvice': {
    params: {
      problem: ProblemId;
    };
    result: {
      /**
       * Cells a side; 0 when the board fits no such grid (or the problem has no board or no
       * starts), and optimized paths would search every stop.
       * @minimum 0
       */
      grid: number;
      /**
       * The places the problem's pieces can stop on the empty board, summed over the pieces (each
       * copy counted); 0 without a grid.
       * @minimum 0
       */
      stops: number;
      /**
       * Those the grid leaves (fewer than stops); 0 without a grid.
       * @minimum 0
       */
      gridStops: number;
      /**
       * True when the board has the relaxed puzzle (SlidingOptions.relaxed: the search type
       * Relaxed) for a search with nestedSlides alone (not partialNested, the other options at
       * their defaults) on that grid, worked out from the layout the problem's starts give,
       * nothing searched; the Solver offers the type and its box only then. False without a grid,
       * and where relaxedWhy says why not.
       */
      relaxed: boolean;
      /**
       * With a grid and relaxed false, why the board has no relaxed puzzle, in the engine's words
       * (no whole start layout, no cell model, stops in a cell that are not one move apart, a goal
       * of more than one arrangement and the like); null otherwise.
       */
      relaxedWhy: string | null;
    };
    errors: 'not_found' | 'unsupported';
  };
  /**
   * Whether solve.continue with these options would carry a paused sliding solve's saved search on
   * from the start alone where solve.start would search from the start and from the goal until the
   * two meet (decision 0033), which is far faster: a search with nested slides and optimized paths
   * that a version before the two ends saved. Such a search is carried on as it was begun, so the
   * Solver asks before Continue whether to solve again from the start instead. And which mode the
   * saved search was made in (savedAs), so that Continue carries it on in that mode, or offers to
   * carry one of Efficiency mode off on in it; and what that would make of it (carryOn: the
   * relaxed puzzle's search where the board has one), with the levels it takes and the room it
   * needs (carry), so that the Solver can say so before it asks. And where these options name none
   * of the paused search, the one found under other options (found: its type, storage, depth, disk
   * and folders, and the options that differ), so that the Solver can offer to carry it on as it
   * was made rather than show solve.continue's refusal. Changes nothing: the saved searches'
   * states are read and their files looked at.
   * (sliding.json)
   */
  'sliding.resumeAdvice': {
    params: {
      problem: ProblemId;
      options?: SolveOptions;
    };
    result: {
      /**
       * True when a start the paused solve keeps for its next run has a search saved in
       * slideFolder that goes on from the start alone, and a new search of it would go from both
       * ends. False otherwise: nothing paused or saved, a search saved from both ends, a problem
       * that is searched from the start alone anyway (a piece that may end anywhere, partly nested
       * pieces), other options (no nested slides, no grid), with SlidingOptions.efficiency and
       * windowFromSaved (such a search is refused, not carried on), and while the problem's run is
       * active.
       */
      fromStartAlone: boolean;
      /**
       * How the saved searches of the paused solve's starts are kept, the options' storage tried
       * each way: with a window of levels as these options keep it (SlidingOptions.newestOnly;
       * where they keep every level, as Efficiency mode, efficiency, kept it), then keeping every
       * level (newestOnly and efficiency off; with relaxed, of the relaxed puzzle, then of the
       * board's own). efficiency, a search with the window these options name, begun so or made by
       * a switch (Continue carries it on with them); window, one with that window named without
       * the relaxed puzzle: carried on in Efficiency mode from a saved search with it off before
       * such a search was carried on as the relaxed puzzle's (Continue carries it on with
       * efficiency and windowFromSaved), or the board's own search with newest moves only where
       * these options ask for relaxed (Continue carries it on as it is with windowFromSaved, or as
       * the relaxed puzzle's with relaxedFromWindow); full, one with Efficiency mode off (Continue
       * carries it on so, or with efficiency and windowFromSaved in Efficiency mode); cut, one
       * with Efficiency mode off cut by Free Disk and Continue (SlidingOptions.freeDisk), told so
       * where any start's search is: it names only the levels the switch takes, so Continue
       * carries it on only with efficiency and windowFromSaved (the switch made from it, freeDisk
       * or not), and with Efficiency mode off is refused; none, nothing saved under these names,
       * nothing paused, and while the problem's run is active. Where no window applies (no nested
       * slides; efficiency without a grid) full, cut or none.
       */
      savedAs: 'none' | 'full' | 'efficiency' | 'window' | 'cut';
      /**
       * True when a start the paused solve keeps for its next run has a search saved that keeps
       * every level, under the name these options give it keeping every level
       * (SlidingOptions.newestOnly, efficiency, windowFromSaved and relaxedFromWindow off,
       * whatever they say; with relaxed, as it is or off): what solve.continue with those options
       * carries on, beside whatever else is saved (savedAs full, or efficiency where a search of
       * the mode was refused at its meeting with that saved search kept beside it: the solve's
       * note says so). False otherwise: nothing paused or saved so, the saved search deleted (by
       * the search made from it in Efficiency mode, or from the cache), and while the problem's
       * run is active.
       */
      fullSaved: boolean;
      /**
       * What solve.continue with the switch to newest moves only these options ask for
       * (SlidingOptions.newestOnly, with relaxed or not, and windowFromSaved on whatever it says;
       * where they keep every level, Efficiency mode's switch: efficiency on) would make of the
       * paused solve's saved search that keeps every level (savedAs full), or with
       * relaxedFromWindow of its search with a window as the relaxed puzzle's (savedAs window),
       * worked out with the switch's own plan and room check, nothing written: relaxed, the
       * relaxed puzzle's search carried on from it (each end's newest levels written again in the
       * relaxed puzzle's keys, the moves counted on from its depth:
       * SolveProgress.slideCarriedFrom; docs/SLIDE-RELAXED-SWITCH-PLAN.md); ranked, the board's
       * own search with a window in ranked keys (the window's levels written again in them: a
       * board with ranked keys and no relaxed puzzle, its search saved in other keys by an earlier
       * version); linked, the board's own search with a window whose levels are hard links to the
       * saved search's files (no disk taken; copies where the volume has no links: such a board's
       * search saved in ranked keys, as a solve with nested slides on a grid saves it there);
       * none, nothing that would be made: nothing paused or saved, a search with the window saved
       * already (carried on as it is), no window applying (no nested slides), a saved search the
       * switch would refuse (not from both ends, a level missing, for relaxedFromWindow a board of
       * 3 or more empty cells: carryWhy), and while the problem's run is active.
       */
      carryOn: 'none' | 'relaxed' | 'ranked' | 'linked';
      /**
       * With carryOn other than none: the saved search's depths and what the switch takes of it.
       * from: how many moves deep its start end and goal end are (the move carried on from is
       * their sum); levels: the level files it takes (each end's newest; for relaxed the window's
       * and, below them, the wall's: wallLevels of them, looked up by the first level made at each
       * end and then deleted); bytes: what they take as they are, read and written again (for
       * linked, linked); room: the disk the switch takes at its most while it writes them again
       * (the files written, and the runs of the one under way; of a saved search in ranked keys,
       * which is written in one pass with no runs, bytes itself), roomFree: the disk the search
       * may use in the engine's slideFolder (slideDiskGB and slideDiskPercent, the smaller
       * counting, or the automatic share; held to leave slideMinFreeGB free there), both 0 for
       * linked; roomWhy: why the switch would be refused for room, in its own words, which name
       * the limit that holds it (null when it has room: the switch then writes room bytes at most
       * and nothing of the saved search). What an earlier switch that was cut short left behind
       * counts as free: the switch removes it first. The saved search is kept through the switch
       * and deleted by the search made from it once each end of that search has made its first
       * level, or, where its ends meet before that, once the path through their meeting is joined
       * (SolveProgress.slideFreed; SlidingOptions.windowFromSaved says when exactly): the disk it
       * takes is free for the search from then on. freeDisk: what Free Disk and Continue
       * (SlidingOptions.freeDisk) would do before this switch, by the switch's own room check,
       * whatever the options say of freeDisk: where the disk has no room for the switch beside the
       * saved search, whether it has once the cut has freed what the switch never reads (null for
       * the later relaxed switch, which cuts nothing: its room is room and roomWhy). window: the
       * window of levels the saved search keeps, 0 for one that keeps every level, its window (3)
       * for the later relaxed switch (relaxedFromWindow). Null with carryOn none.
       */
      carry: {
        /**
         * @minItems 2
         * @maxItems 2
         */
        from: [number, number];
        /** @minimum 1 */
        levels: number;
        /** @minimum 0 */
        wallLevels: number;
        /** @minimum 0 */
        bytes: number;
        /** @minimum 0 */
        room: number;
        /** @minimum 0 */
        roomFree: number;
        roomWhy: string | null;
        freeDisk: SlideFreeDisk | null;
        /** @minimum 0 */
        window: number;
      } | null;
      /**
       * With carryOn none, why the switch would be refused, in its own words, where a start has a
       * saved search it refuses: above all with relaxedFromWindow, a search with a window on a
       * board of 3 or more empty cells (it is kept as it is: carried on as it is, or Abort, then
       * Solve with relaxed), or a saved search the switch cannot read. Null otherwise: a switch
       * that would be made, nothing to switch.
       */
      carryWhy: string | null;
      /**
       * With savedAs none, the paused solve's saved search that these options do not name, found
       * under the options the Solver's boxes set that name a search (nestedSlides, partialNested,
       * verticalMoves, anyOrientation, mirroredOrientations, optimizedPaths, relaxed): of a solve
       * paused in memory, its last run's first; then, and for a solve a file left solving, the
       * sets of those the boxes can make nearest these options (one box changed first, then two
       * and so on, the earlier box first in that order), each counting only where what is saved
       * under it is of the type it names. options: those boxes as the saved search was made with
       * them (the rest of the options given, its storage, is what Continue sends with them;
       * resumeAdvice with these options set says savedAs storage); type: what it searches (full,
       * every stop; optimized, the grid's stops of the board's own puzzle; relaxed, the relaxed
       * puzzle on them); storage: savedAs of those options (never none); depth: how many moves
       * deep the saved search found is (the deepest of its starts' searches), its two ends
       * together; bytes and folders: what that search alone takes and where, not the problem's
       * other saved searches (such as the one a relaxed switch keeps until the search made from it
       * has made its first move at each end): its starts' own folders in slideFolder, then those
       * in offload folders their states name, a level two of them share counted once (the saved
       * summary the list of changes tells for all of the problem's, document.changes, of these
       * folders alone); differ: the labels of the boxes that differ between these options and the
       * found ones, in that order, as solve.continue's refusal names them (nested slides,
       * partially nested slides, vertical moves, any orientation for unplaced pieces, mirrored
       * orientations, optimized paths, the relaxed puzzle). solve.continue with these options is
       * refused (invalid_argument) where this is set, for a solve paused in memory and, since this
       * was added, for one a file left solving (no run of it paused in memory), which before
       * searched from the first move beside the saved search and threw it away once through. Null
       * with savedAs other than none, with nothing paused or saved, where no set of the boxes
       * names what is saved (a search named by an A/B switch of the command line: solve.continue's
       * refusal of a solve paused in memory still names it), and while the problem's run is
       * active.
       */
      found: {
        options: SlidingOptions;
        type: 'full' | 'optimized' | 'relaxed';
        storage: 'full' | 'efficiency' | 'window' | 'cut';
        /** @minimum 0 */
        depth: number;
        /** @minimum 0 */
        bytes: number;
        folders: string[];
        /** @minItems 1 */
        differ: string[];
      } | null;
      /**
       * The half-built move of the saved search that solve.continue with these options carries on
       * (savedAs other than none: the first of its starts' folders that has one): what a pause
       * kept of the move it cut short, which Continue goes on from rather than making the move
       * again (sliding.halfBuilt's fields, its folder among them). A switch at Continue (carryOn,
       * Free Disk and Continue) drops it and makes the move again, as sliding.dropHalfBuilt does.
       * workMs: the time held in what is kept: the problem's runs' work on that move that this
       * work holds, the pause's save left out (a run's work that its pause did not keep, or that
       * was dropped since, is not in it; the move's whole time is added to it once it is made);
       * null where the problem does not keep it, as a file saved by an earlier version. room:
       * where the problem's last run stopped for the disk as it took the search up, before that
       * move went on from what was kept (solve.status's slideDiskStop then: the folder and every
       * file left as they were found), the move's room as the disk and the disk settings are now:
       * fits, it goes on from what was kept; byLimit, held by the disk the search may take
       * (slideDiskGB, slideDiskPercent: its levels take more than that without what is kept, so
       * dropping it does not help); dropMakesRoom, it has not the room, but made again from its
       * start, what is kept dropped, in the most passes it may be made in (SlidingOptions.parts,
       * else up to 8 where parts are left to the disk), it has (never with parts asked for that
       * are those it was cut in, nor byLimit); needBytes and freeBytes: what the rest of the move
       * needs (with the free space, the reserve and what memory holds besides) and the room there
       * is, as slideDiskStop has them. Null where no such stop came: nothing reckoned yet, and
       * solve.continue reckons it before the move goes on, stopping for the disk where it does not
       * fit. Null with nothing kept, savedAs none, and while the problem's run is active.
       */
      halfBuilt: {
        folder: string;
        /** @minimum 1 */
        move: number;
        end: 'start' | 'goal';
        /** @minimum 0 */
        bytes: number;
        /** @minimum 1 */
        passes: number;
        /** @minimum 0 */
        passesDone: number;
        /** @minimum 0 */
        blockKeys: number;
        /** @minimum 0 */
        levelKeys: number;
        /**
         * @minimum 0
         * @maximum 1
         */
        share: number;
        /** @minimum 0 */
        workMs: number | null;
        room: {
          fits: boolean;
          byLimit: boolean;
          dropMakesRoom: boolean;
          /** @minimum 0 */
          needBytes: number;
          /** @minimum 0 */
          freeBytes: number;
        } | null;
      } | null;
    };
    errors: 'not_found' | 'unsupported' | 'invalid_argument';
  };
  /**
   * The half-built move of the saved search in a folder of slideFolder (a folder
   * solve.searchFolders names, or any search's folder there, as View ▸ Manage Cache and Autosave
   * Files lists them): what a pause kept of the move it cut short beside the saved state
   * (partial.bin and the runs and parts it names), which solve.continue goes on from rather than
   * making the move again, as a run would take it up (of the state beside it, every file it names
   * there; what a run would drop is not told). The engine reads the folder for the app, which
   * never reads partial.bin itself. Changes nothing.
   * (sliding.json)
   */
  'sliding.halfBuilt': {
    params: FolderParam;
    result: {
      /** Null where nothing is kept there. */
      halfBuilt: HalfBuilt | null;
    };
    errors: 'invalid_argument';
  };
  /**
   * Drops the half-built move of the saved search in a folder of slideFolder (sliding.halfBuilt):
   * partial.bin, then the runs and parts it names that the state does not. The saved search stays
   * as it is, and solve.continue makes the move again from its start. For a paused solve of the
   * open document and for a search only in the cache folder alike. Refused (invalid_state, pause
   * first) while a solve of the search's problem runs: in this engine, whether or not that solve
   * holds the problem's lock; in another, by that lock (decision 0035), which the call takes while
   * it drops. Where the lock cannot be taken (a file system without locks, a lock file that cannot
   * be made), refused with io_error, nothing changed: a solve elsewhere may be running there.
   * Nothing kept there: dropped false, nothing changed. Once dropped, sliding.resumeAdvice's
   * halfBuilt is null and the next run's slideMove.kept counts none of the dropped work's time
   * (the move's whole time is still added to it once it is made).
   * (sliding.json)
   */
  'sliding.dropHalfBuilt': {
    params: FolderParam;
    result: {
      /** A half-built move was there and is gone. */
      dropped: boolean;
      /**
       * What it freed on the disk (its bytes, as sliding.halfBuilt told them); 0 when nothing was
       * dropped.
       * @minimum 0
       */
      freedBytes: number;
    };
    errors: 'invalid_argument' | 'invalid_state' | 'io_error';
  };
  /**
   * How a game of a problem played by hand starts (decision 0039): its board, its pieces where its
   * starts put them, and its goals. The pieces are in the order a solve numbers them (the
   * problem's parts in order, copy by copy; the copies of a piece in the order sliding.tray lists
   * their starts), and the play calls name a piece by its place in this list. A piece is placed by
   * the lowest corner of its cells on the board (the least x, y and z of a cell it fills), which
   * does not change when the piece is redrawn in its grid or a solve moves its hotspot; a position
   * is such a cell for each piece. A problem that cannot be played is no error of the call:
   * 'error' says why (its result is no board, it has no pieces, a start is not a whole piece, a
   * piece has starts for fewer or more than its copies) and there are no pieces. Changes nothing.
   * (sliding.json)
   */
  'sliding.playStart': {
    params: {
      problem: ProblemId;
    };
    result: {
      /** Why the problem cannot be played; null when it can. */
      error: string | null;
      /** The problem's board (its result, a start/goal shape); null when its result is none. */
      board: {
        shape: ShapeId;
        size: Size;
        /**
         * The floor: every cell that is no wall; a variable cell is a corridor, which a piece may
         * cross and rest on, but no position with a piece on one is solved.
         */
        cells: ({
          at: Cell;
          state: CellState;
        })[];
      } | null;
      pieces: ({
        piece: ShapeId;
        /** Where it starts: the lowest corner of its cells. */
        at: Cell;
        /** The cells it fills, from that corner (none negative). */
        cells: Cell[];
        /**
         * That corner in the shape's own grid: a cell [x, y, z] of 'cells' is the shape's cell
         * origin + [x, y, z]. It places the shape's picture (ShapeImage.box, in the grid's cells)
         * on the piece.
         */
        origin: Cell;
      })[];
      /**
       * Each goal stamped, a whole piece, with its board cells (goals that are not whole pieces
       * are left out).
       */
      goals: ({
        piece: ShapeId;
        cells: Cell[];
      })[];
      /** The problem has goals; without any, no position is solved. */
      hasGoal: boolean;
      /** The start is the goal already. */
      solved: boolean;
    };
    errors: 'not_found' | 'unsupported';
  };
  /**
   * Where one move can take a piece of a position, by the slide search's rules: one move is the
   * piece going anywhere it can reach while the others stay put, round corners included, in its
   * layer unless 'rules' allows vertical moves. The groups are those the search moves: the piece
   * alone; with nested slides also the piece with what is nested in its outline (when anything
   * is); with partial nesting also the wider group (when it is wider); with either, then the
   * groups of the pieces it is nested in, smallest first (pushed into the walls it sits in, a
   * piece takes them along: the outer piece's move, the same as dragging it). Each stop says
   * whether the position it gives is the goal, as the search judges it (any copy of a piece on any
   * of its goals, a piece without a goal anywhere, no piece resting on a variable cell; never when
   * the problem has no goals). The stops of a group are joined by single steps to the place it is
   * at: a drag follows them. Refused (invalid_argument) with the reason when 'places' is no
   * position of the problem's pieces on its board (another number of places, a piece off the
   * floor, two on one cell) or there is no such piece. Changes nothing.
   * (sliding.json)
   */
  'sliding.playReach': {
    params: {
      problem: ProblemId;
      places: PlayPlaces;
      /**
       * The piece, by its place in sliding.playStart's list.
       * @minimum 0
       */
      piece: number;
      rules?: PlayRules;
    };
    result: {
      /** @minItems 1 */
      groups: ({
        /**
         * The piece that carries the others first (the piece asked about, unless it is nested in
         * it), then what it carries.
         * @minItems 1
         */
        movers: number[];
        /**
         * Every shift the group can reach in one move, nearest first; none when it cannot move.
         */
        stops: ({
          by: SlideShift;
          solved: boolean;
        })[];
      })[];
    };
    errors: 'not_found' | 'unsupported' | 'invalid_argument';
  };
  /**
   * Makes a list of moves one after another from a position, and tells each one's route: what
   * checks moves read from a file, plays moves back, and checks them again after the problem
   * changed. A move is the pieces that move as one (a group sliding.playReach gives for one of
   * them, in any order) and their shift, which must be one they can reach. Each step has the
   * corner points of the move's route as shifts from where the pieces were, start and end
   * included, with the fewest straight runs (as a solution's moves are drawn), and whether the
   * position after it is the goal. It stops at the first move that cannot be made: 'illegal' is
   * its place in the list and 'why' the reason, and 'steps' has the moves before it. With no moves
   * it tells whether the position is the goal. Refused (invalid_argument) with the reason when
   * 'places' is no position of the problem's pieces. Changes nothing.
   * (sliding.json)
   */
  'sliding.playReplay': {
    params: {
      problem: ProblemId;
      places: PlayPlaces;
      /** @maxItems 100000 */
      moves: PlayMove[];
      rules?: PlayRules;
    };
    result: {
      /** The position the moves start from is the goal. */
      solved: boolean;
      steps: ({
        /** @minItems 2 */
        route: SlideShift[];
        solved: boolean;
      })[];
      /** The first move that cannot be made (from 0); null when all were. */
      illegal: number | null;
      why: string | null;
    };
    errors: 'not_found' | 'unsupported' | 'invalid_argument';
  };
  /**
   * What a drag of a group past the last cell it can reach in a straight line does: it pushes the
   * pieces in its way ahead of it, in that direction only, as one move per unit pushed (the slide
   * search's moves, made one after another, each piece in one of them at most). Each piece moves
   * by the push's length less the gaps behind it, so the farther pieces take up the gaps; pieces
   * each of which needs the other to move first go in one move, by the larger distance. A move is
   * any group sliding.playReach gives at that moment whose pieces all move by one distance (with
   * nested slides also a group that forms during the push), and of the orders that give those
   * distances the push takes one of the fewest moves: the fewest among orders of one move per
   * unit, which with nested slides can be more than the fewest moves of the game between the two
   * positions. When no such order gives them, pieces that wait for each other become the smallest
   * group sliding.playReach gives where the push starts that holds them. 'lengths' has each length
   * past the group's straight free run, nearest first: 'by' is how far the group moves and 'moves'
   * the moves that make it, front unit first and the group's last, each with whether the position
   * after it is the goal. They end at the first length that cannot be pushed, and 'refused' says
   * why: a piece would be pushed into a wall, or the pieces are interlocked so that no order of
   * one move per unit makes the push. In the layer only, whatever 'rules' says of vertical moves.
   * Refused (invalid_argument) with the reason when 'places' is no position of the problem's
   * pieces, 'movers' is no group that moves as one there, or 'direction' is not one step in the
   * layer. Changes nothing.
   * (sliding.json)
   */
  'sliding.playPush': {
    params: {
      problem: ProblemId;
      places: PlayPlaces;
      /**
       * The group dragged: a group sliding.playReach gives, its pieces in any order.
       * @minItems 1
       */
      movers: number[];
      /** One step in the layer: [1, 0, 0], [-1, 0, 0], [0, 1, 0] or [0, -1, 0]. */
      direction: SlideShift;
      rules?: PlayRules;
    };
    result: {
      lengths: ({
        /**
         * How far the dragged group moves, in cells.
         * @minimum 1
         */
        by: number;
        /** @minItems 1 */
        moves: ({
          /**
           * The pieces that move as one: the dragged group as given, else the carrying piece
           * first.
           * @minItems 1
           */
          movers: number[];
          by: SlideShift;
          /** The position after the move is the goal. */
          solved: boolean;
        })[];
      })[];
      /** Why the length after the last one cannot be pushed. */
      refused: string;
    };
    errors: 'not_found' | 'unsupported' | 'invalid_argument';
  };
  /**
   * Makes a position a problem's starts (goal false) or its goals, replacing what that side had:
   * every piece marked where the position puts it (the Play workspace's Save position as Start and
   * as Goal). Refused (invalid_argument) with the reason when 'places' is no position of the
   * problem's pieces on its board, or a goal would be on a variable cell. 'changed' is false, and
   * nothing changes, when that side is the position already; otherwise the problem loses what it
   * had found. One undo step.
   * (sliding.json)
   */
  'sliding.setLayout': {
    params: {
      problem: ProblemId;
      goal: boolean;
      places: PlayPlaces;
    };
    result: {
      changed: boolean;
      revision: Revision;
    };
    errors: 'not_found' | 'unsupported' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * A slice of the saved solutions, sorted: list (the stored order), assembly (found order),
   * level, moves or pieces (the original's sort buttons); descending sorts by the swapped
   * comparison, so ties keep their order. With tilt, a slice of the assemblies kept of one of a
   * tilted problem's other tilts (ProblemSummary.otherTilts) instead: rows without a disassembly,
   * each id its place in that tilt's list (only solution.get with the same tilt takes it), in the
   * order found (list, assembly) or by pieces; none for a tilt that holds no result.
   * invalid_argument for level or moves with tilt, and for a tilt on a puzzle without a tray.
   * (solution.json)
   */
  'solution.page': {
    params: {
      problem: ProblemId;
      tilt?: TiltSlope;
      sortBy?: 'list' | 'assembly' | 'level' | 'moves' | 'pieces';
      descending?: boolean;
      /** @minimum 0 */
      offset?: number;
      /**
       * Default 100.
       * @minimum 1
       * @maximum 10000
       */
      limit?: number;
    };
    result: {
      /** @minimum 0 */
      total: number;
      /**
       * The saved solutions with a disassembly (its moves or its level summary); the rest are
       * assemblies only.
       * @minimum 0
       */
      disassembled: number;
      /** @minimum 0 */
      offset: number;
      solutionsVersion: SolutionsVersion;
      rows: SolutionRow[];
    };
    errors: 'not_found' | 'invalid_argument';
  };
  /**
   * A solution: its row and the placement of every piece. With tilt, an assembly kept of one of a
   * tilted problem's other tilts (its id from solution.page with the same tilt): the placements
   * are of the pieces' shapes as they are now, in the grid of the board it was found on, and board
   * is that board, the tray at the tilt with a custom placement at the assembly's shift, to draw
   * it in and to give tray.set to use it.
   * (solution.json)
   */
  'solution.get': {
    params: SolutionParam;
    result: {
      row: SolutionRow;
      placements: Placement[];
      /** Only with tilt: the board the assembly lies on. */
      board?: Tray;
    };
    errors: 'not_found' | 'invalid_argument';
  };
  /**
   * Removes saved solutions: one, all before or after one (in the stored order), all without a
   * disassembly, or all; or, with swaps2 and swaps3, all but the first of each group of solutions
   * that are one another with one piece moved or two similar pieces swapped (swaps3: or three
   * rearranged), as solution.swaps finds them, in the order sortBy and descending give (the first
   * of each group in it stays). Those are worked out again on the list as it is (or taken from the
   * last solution.swaps of the problem with the same limit and order, while the document's
   * revision and the list's version are the ones it was found on), never taken from the caller, so
   * a list that changed in between loses no solution it should keep. A list the engine holds no
   * such groups for is compared in this call, however long it is, with no progress and no stop
   * (the 83,442 assemblies of a box of 20 dominoes: 4 s by two pieces, 26 s by three): a client
   * calls solution.swaps first and deletes when its groups have come. One undo step ("Remove
   * assemblies"; "Remove swaps of 2 similar pieces", "Remove swaps of 2 or 3 similar pieces");
   * none when nothing goes. The problem's counts of assemblies and solutions stay.
   * (solution.json)
   */
  'solution.delete': {
    params: {
      problem: ProblemId;
      which: 'one' | 'before' | 'after' | 'withoutDisassembly' | 'all' | 'swaps2' | 'swaps3';
      /** Needed for one, before and after. */
      solution?: SolutionId;
      /**
       * Only with swaps2 and swaps3 (invalid_argument with another which): the order the list is
       * taken in, solution.page's; default list.
       */
      sortBy?: 'list' | 'assembly' | 'level' | 'moves' | 'pieces';
      /** Only with swaps2 and swaps3, as sortBy. */
      descending?: boolean;
    };
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state' | 'unsupported';
  };
  /**
   * Drops the moves of one solution (or of all), keeping their level summary.
   * (solution.json)
   */
  'solution.deleteDisassembly': {
    params: {
      problem: ProblemId;
      /** Absent: every solution. */
      solution?: SolutionId;
    };
    result: Changed;
    errors: 'not_found' | 'invalid_state';
  };
  /**
   * Turns assemblies into new shapes (Convert assemblies to pieces), filtered, optionally added as
   * pieces to a new or an existing problem.
   * (solution.json)
   */
  'solution.toShapes': {
    params: {
      problem: ProblemId;
      /** Absent: every saved solution. */
      solution?: SolutionId;
      dropDisconnected?: boolean;
      /** Shapes whose symmetry contains a mirror. */
      dropMirror?: boolean;
      dropSymmetric?: boolean;
      dropNonMillable?: boolean;
      dropNonNotchable?: boolean;
      dropIdentical?: boolean;
      /** @minimum 0 */
      minCells?: number;
      /** @minimum 0 */
      maxCells?: number;
      addTo?: 'nothing' | 'newProblem' | 'problem';
      /** For addTo problem. */
      target?: ProblemId;
      /** @minimum 0 */
      min?: number;
      /** @minimum 0 */
      max?: number;
    };
    result: {
      shapes: ShapeId[];
      revision: Revision;
    };
    errors: 'not_found' | 'invalid_argument' | 'invalid_state' | 'unsupported';
  };
  /**
   * Takes saved assemblies apart afterwards (Add disassembly): all, the ones without the moves
   * stored, or one. A job: returns at once, reports through events, stops with
   * solution.analyseStop; the results go in when it ends (kept when stopped). Refused while the
   * problem is being solved; while it runs, the document is frozen as while solving. When there is
   * anything to take apart, it records an undo step named after the problem (edit.history: 'Take
   * apart P1'), as a solve's run does (solve.start): edit.undo takes out the disassemblies it
   * found; a document.changed that names nothing follows the reply for the step, another the
   * results.
   * (solution.json)
   */
  'solution.analyse': {
    params: {
      problem: ProblemId;
      which: 'all' | 'missing' | 'one';
      /** For one. */
      solution?: SolutionId;
      solver?: Solver;
      /** Try 90 degree turns. */
      rotations?: boolean;
      /**
       * @minimum 0
       * @maximum 256
       */
      threads?: number;
    };
    result: {
      /**
       * Assemblies to take apart.
       * @minimum 0
       */
      total: number;
    };
    errors: 'not_found' | 'invalid_argument' | 'invalid_state' | 'unsupported';
  };
  /**
   * Stops an analysis; what it finished is kept. Does not wait: solution.analyseEnded follows.
   * (solution.json)
   */
  'solution.analyseStop': {
    params: {
      problem: ProblemId;
    };
    result: Empty;
    errors: 'not_found' | 'invalid_state';
  };
  /**
   * The groups of saved solutions that are one another with one piece moved or two similar pieces
   * swapped (limit 2), or with three rearranged too (limit 3), changing nothing: what
   * solution.delete's swaps2 and swaps3 would remove. Two solutions are similar when one, turned
   * by a symmetry the problem's solve drops copies by (the result's rotations; its mirrors where
   * mirror images are dropped, by the stored Solver settings), has every piece but at most limit
   * on the same cells, looking the same, as in the other; the pieces of one part are
   * interchangeable, a piece placed in one and left out of the other never links them, a solution
   * that no longer fits its pieces is alone, and similar solutions are joined through each other.
   * The list is taken in the order sortBy and descending give (solution.page's); the first of each
   * group in it stays. Every solution of a sliding or stacking puzzle, or of a problem without a
   * result, is alone. A list whose work (comparisons: solutions x turns x sets of 1 to limit
   * pieces) is above 10 million (0.1 to 0.2 s), or any with background, is compared as a job: the
   * reply comes at once with job true and found null, solution.swapsProgress tells how far it is
   * and solution.swapsEnded brings the groups; solution.swapsStop stops it. Else found holds them.
   * Allowed while the problem's solve runs (the list as it is then). invalid_state while a job of
   * the problem runs; unsupported for a list too long to compare (over 4 thousand million sets of
   * pieces).
   * (solution.json)
   */
  'solution.swaps': {
    params: {
      problem: ProblemId;
      /** How many pieces may differ. */
      limit: 2 | 3;
      /** The order the list is taken in, solution.page's; default list. */
      sortBy?: 'list' | 'assembly' | 'level' | 'moves' | 'pieces';
      descending?: boolean;
      /** A job whatever the work; default false. */
      background?: boolean;
    };
    result: {
      /** Compared as a job: solution.swapsEnded brings the groups. */
      job: boolean;
      /**
       * The work: the saved solutions times the turns times the sets of 1 to limit pieces.
       * @minimum 0
       */
      comparisons: number;
      /** The groups; null for a job. */
      found: SwapsFound | null;
    };
    errors: 'not_found' | 'invalid_state' | 'unsupported';
  };
  /**
   * Stops the comparison of a problem's solutions that solution.swaps started as a job:
   * solution.swapsEnded follows the reply at once, stopped, with no groups. Does not wait for the
   * job's thread. invalid_state when no job of the problem runs (one that has ended was told by
   * its solution.swapsEnded).
   * (solution.json)
   */
  'solution.swapsStop': {
    params: {
      problem: ProblemId;
    };
    result: Empty;
    errors: 'not_found' | 'invalid_state';
  };
  /**
   * Where an analysis stands.
   * (solution.json)
   */
  'solution.analyseStatus': {
    params: {
      problem: ProblemId;
    };
    result: AnalyseProgress;
    errors: 'not_found';
  };
  /**
   * Solves from the start, dropping what the problem holds of earlier solving (a stacking
   * problem's saved search too: the original's Solve asked first, solve.status.savedSearch tells
   * it). Refused (invalid_argument) with the original's message when the problem cannot be solved
   * as it stands (no result, no pieces; a stacking problem without a rod set, with neither
   * disassemble nor justCount, or whose stacks break its rules), and (unsupported) when its grid
   * or solver cannot take it. Refused (io_error) before anything is dropped while another solve of
   * the same problem works in its search folders: a sliding solve that searches or a stacking
   * solve the Panex search takes, of a copy of the problem in this document or of the problem in
   * another engine or shapelogic_cli with the same slideFolder or panexFolder. One solve of a
   * problem at a time holds its folders, from the call till its run ends (paused, finished,
   * aborted); so do solve.prepare and solve.continue (decision 0035). Solves of different problems
   * run side by side, sliding ones too. A run that starts (this one, solve.prepare's,
   * solve.continue's) records an undo step named after the problem (edit.history: 'Solve P1') that
   * holds the problem as it was, so edit.undo takes a run's results out before the edits made
   * before it and edit.redo brings them back (decision 0011); while that step is the last one, the
   * problem's further runs record no other, and a run that starts leaves nothing to redo.
   * (solve.json)
   */
  'solve.start': {
    params: Launch;
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state' | 'unsupported' | 'io_error';
  };
  /**
   * Drops what the problem holds, builds the search (placements, reduce) and pauses. A stacking
   * search has nothing to build (unsupported). Refused (io_error) while another solve of the same
   * problem holds its search folders, as solve.start is.
   * (solve.json)
   */
  'solve.prepare': {
    params: Launch;
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state' | 'unsupported' | 'io_error';
  };
  /**
   * Carries on a paused solve, one saved in the file, a stacking problem's saved search, or an
   * unsolved problem from the start. Without options, a solve paused in memory (solve.pause, a
   * save point) goes on with the options of its last run, so the one who carries it on need not
   * have kept them (the autosave; a page that was reloaded), but in the folders and with the disk
   * and the search memory of the settings as they are now (settings.set), as a solve with options
   * has them: a run that paused because its folder could not be written goes on once another
   * folder is set; any other solve gets the defaults, as solve.start does. Refused
   * (invalid_argument) when the options name another search than the one a sliding solve paused in
   * memory has saved (the nested slides, the vertical moves, the orientations, the optimized
   * paths), which would search from the first move with the saved search left behind: carry it on
   * with its own options, or solve.abort and solve.start. Refused (io_error) while another solve
   * of the same problem holds its search folders, as solve.start is.
   * (solve.json)
   */
  'solve.continue': {
    params: Launch;
    result: Changed;
    errors: 'not_found' | 'invalid_argument' | 'invalid_state' | 'unsupported' | 'io_error';
  };
  /**
   * Asks the run to pause where it can be continued. The assembly search and the take-aparts under
   * way stop and lose nothing. A sliding search cuts the level it is making short and keeps its
   * work so far: the search is saved at its last whole level in its folder, and beside it what the
   * level's expansion has reached (its passes done and the blocks of the part under way, written
   * out first), which solve.continue goes on from (sliding.halfBuilt, sliding.dropHalfBuilt);
   * where it cannot keep that work (no slideFolder, where it saves nothing and its start is
   * searched again from the first move; the goal's pass of a search from the start alone; a later
   * part of an end's first level after a carry; a disk too full for the save beside it; dropMove)
   * the level is searched again from its start at solve.continue. Only that level's last merge
   * left (every block of its last part taken and the merge into the visited sets beside it whole),
   * the pause lets it finish and cuts nothing. progress.slideMove tells which (cut), what a pause
   * now keeps (kept) and the work it throws away (lostMs). solve.pauseAtLevelEnd waits for the
   * level's end instead and loses nothing. Wins over a pause at the level end or a save point
   * asked before it. With dropMove the pause keeps nothing of a sliding search's level under way;
   * asked again so while the run is stopping (stage stopping, a pause under way), it tells that
   * pause the same: the flush of what the level's blocks reached ends, and the search is saved at
   * its last whole level with no work of that level beside it (once that work is written, nothing
   * changes); progress.slideStop tells the stop's flush and save, the level whose work it writes,
   * and the drop heard (the app's Saving dialog at a close, Drop This Move and Quit Now). Does not
   * wait: solve.state 'paused' follows. Refused when no run is under way.
   * (solve.json)
   */
  'solve.pause': {
    params: {
      problem: ProblemId;
      /**
       * A sliding run: the pause keeps nothing of the level its search is making, also a pause
       * already under way (default false). No other solve keeps such work: it changes nothing
       * there.
       */
      dropMove?: boolean;
    };
    result: Empty;
    errors: 'not_found' | 'invalid_state';
  };
  /**
   * Asks the assembly search alone to pause where the solve can be saved; what it has handed over
   * is taken apart (the take-aparts under way and those waiting), then 'paused'. How long that
   * would take an assembly run now: progress.savePointMs. A sliding solve's search stops at the
   * end of the level it is on, saved in its folder (the engine's slideFolder): no level is cut
   * short, and each run that stops here is at least a level further, so saving a long search again
   * and again cannot hold it in place (solve.pause cuts the level under way short, to be searched
   * again, unless only its last merge is left). That can take as long as a level does. The
   * autosave, and a save that writes an assembly solve as it stands (document.save): when the
   * run's last progress has atSavePoint, save, then solve.continue. The user's own wait for the
   * level's end is solve.pauseAtLevelEnd beside it, which stops the search at the same point but
   * can be taken back and ends with pausedAtLevelEnd, never atSavePoint: a run paused there with a
   * save point asked as well is not the autosave's to carry on. Refused (unsupported) on a
   * stacking solve, which the original never autosaved: its search saves itself as it runs
   * (StackingOptions.autosave: a minute in, then each save at least 50 times the last one's time
   * after it) and when it stops.
   * (solve.json)
   */
  'solve.savePoint': {
    params: SolveProblemParam;
    result: Empty;
    errors: 'not_found' | 'invalid_state' | 'unsupported';
  };
  /**
   * A sliding run's pause at the end of the level its search is making (on: true), or that wish
   * taken back (on: false): the search goes on, and as the level ends it stops there, saved in its
   * folder as at a save point (solve.savePoint), with nothing to search again; 'paused' follows,
   * with progress.pausedAtLevelEnd (never atSavePoint, so the autosave does not carry it on).
   * Until the level ends the wish is only kept (progress.slidePauseAtEnd) and on: false leaves the
   * run as if it had never been asked; once the level has ended the run is pausing (stage
   * stopping) and on: false changes nothing. It lasts for the run: where the search of a start
   * ends by itself first (the goal found, a start with no solution) it waits for the end of the
   * next start's first level, and it goes with the run when that ends for another reason
   * (finished, out of disk at that level's end, failed). A run that a save point (solve.savePoint)
   * stops while the wish is kept has paused as wished, with nothing cut, and is the user's, not
   * the autosave's: 'paused' follows with pausedAtLevelEnd, never atSavePoint. That is a wish
   * asked while the search already stops at a level's end for the save point and saves itself
   * (progress tells the run as searching, slideCanWait true, until the search is saved; on: false
   * before then gives the stop back to the save point), and a wish that waits for the next start's
   * search when the save point stops the run between two starts. Where the search could not save
   * itself as it stopped at the level's end (the log says so; it is searched again from the first
   * move, or from the last save made while it ran), 'paused' follows with neither pausedAtLevelEnd
   * nor atSavePoint. solve.pause and solve.abort meanwhile win, as ever (the pause cuts the level
   * short). The wait can be as long as a level: progress.slideMove.leftMs estimates it. Refused
   * (unsupported) on other grids, and for on: true where the run cannot wait now
   * (progress.slideCanWait false: no slideFolder, the search over text keys, a run that only
   * counts its starts, a run that prepares, finds its next start or takes a saved search up, a run
   * already stopping), a wish already kept being left as it is; (invalid_state) when no run is
   * under way. on: false is taken whenever a run is under way. Does not wait.
   * (solve.json)
   */
  'solve.pauseAtLevelEnd': {
    params: {
      problem: ProblemId;
      /** true: pause at the end of the level under way; false: take that back. */
      on: boolean;
    };
    result: Empty;
    errors: 'not_found' | 'invalid_state' | 'unsupported';
  };
  /**
   * The hard stop of a solve under way (a run active, or paused in memory): throws it away
   * (results, paused state, saved position) and waits for the run to end. Refused (invalid_state)
   * when the problem has no such solve, so a finished run's solutions are never lost by a late
   * click: remove them with solution.delete {which: all}, which can be undone. Two
   * document.changed follow: the abort's own, then the run's end from the poll. A paused solve
   * with no run in memory is a solve under way too, as the original's Abort judged it: a problem a
   * file left solving (its saved assembler position), and a stacking problem whose search is saved
   * (solve.status.savedSearch); its results, the position and the search go, and one
   * document.changed follows.
   * (solve.json)
   */
  'solve.abort': {
    params: SolveProblemParam;
    result: Changed;
    errors: 'not_found' | 'invalid_state';
  };
  /**
   * Throws away the results of a problem whose solve is over (finished, stopped at a limit,
   * failed, or with results from a file): its solutions, counts and solve state, so it is unsolved
   * again, as one undo step (the original's Reset). Nothing changes when it has none. Refused
   * (invalid_state) while a solve is under way, paused included, which is solve.abort's, so a
   * Reset that a run's pause overtook throws nothing away; and while its solutions are being taken
   * apart.
   * (solve.json)
   */
  'solve.reset': {
    params: SolveProblemParam;
    result: Changed;
    errors: 'not_found' | 'invalid_state';
  };
  /**
   * Where the solve stands, its statistics, and why it failed.
   * (solve.json)
   */
  'solve.status': {
    params: SolveProblemParam;
    result: {
      state: SolveState;
      progress: SolveProgress;
      stats: SolveStats;
      failure: SolveFailure | null;
      /**
       * What a sliding or stacking solve's last run said when it was through, or a stacking search
       * when it paused: whether a missing solution is proven, the search gave up at a limit, or
       * where it was saved (the original's solver note, shown in a message box); and of a sliding
       * run, however it ended (paused too), that its search deleted the saved search it was made
       * from, no longer needing it (SolveProgress.slideFreed: 'The search that kept every level
       * (…) is no longer needed and was deleted.'), or kept what it found in that folder and why
       * ('The search that kept every level is no longer needed, but its folder … was not deleted:
       * …'), or could not delete some of its files yet ('The search that kept every level is no
       * longer needed and is being deleted, but …': slideFreed stays null until they are gone),
       * after the rest where there is one; null otherwise.
       */
      note: string | null;
      folderFailure: {
        folder: string;
        /** What was wrong with it, e.g. 'files cannot be written there'. */
        reason: string;
      } | null;
      /** Null while the problem's run is active, when there is none, and on other grids. */
      savedSearch: {
        /** e.g. 'a saved search 200 moves deep, 3.4M stackings'. */
        description: string;
        /**
         * The solving time it holds.
         * @minimum 0
         */
        ms: number;
        /**
         * The bytes its levels take (solve.exportPaused withLevels; the original asked about them
         * beyond 1 GB).
         * @minimum 0
         */
        levelBytes: number;
      } | null;
      /** Null otherwise: no such stop, another kind of puzzle, and once another run begins. */
      slideDiskStop: {
        /**
         * The room the next level needs there: what making it takes (in the parts it would be made
         * in) and, held by the free space, the reserve and what memory holds.
         * @minimum 0
         */
        needBytes: number;
        /**
         * The room there was for it: the free space there, or with byLimit what the disk the
         * search may take (slideDiskGB, slideDiskPercent) left of it.
         * @minimum 0
         */
        freeBytes: number;
        /** Held by the disk the search may take, not by the free space. */
        byLimit: boolean;
        /**
         * What the offload folder could take off that disk now: the window's levels before each
         * end's newest (Efficiency mode), or the levels a search that keeps every level keeps for
         * tracing its path back, 4 levels old and not moved yet.
         * @minimum 0
         */
        movableBytes: number;
        /**
         * True when the offload folder would let the search go on: moving those gives the next
         * level its room, and the search did not use one (none set, or Efficiency mode without
         * slideOffloadWhenFull) nor found the one set unusable.
         */
        offload: boolean;
        /**
         * Of a search that keeps every level, from both ends with nestedSlides: what Free Disk and
         * Continue that keeps the search's puzzle would do: the switch to the board's own search
         * with a window of levels (window: 3 on a grid, optimizedPaths; 4 for a full search, whose
         * oldest level is the window's edge, SolveProgress.slideWindowEdge), in the saved search's
         * keys (its levels linked to the saved search's files), with SlidingOptions.freeDisk:
         * solve.continue makes it with newestOnly, windowFromSaved and freeDisk on, relaxed as the
         * search had it (the CLI's --slide-window N --slide-window-from-saved --slide-free-disk),
         * and the search made is carried on with newestOnly from then on. Null where it cannot be
         * made: a search with a window already (Efficiency mode), no nested slides, a search from
         * the start alone, a saved search the switch would refuse.
         */
        freeDisk: SlideFreeDisk | null;
        /**
         * The same of Free Disk and Continue as the relaxed puzzle (solve.continue with
         * SlidingOptions.relaxed, newestOnly, windowFromSaved and freeDisk, or efficiency for
         * newestOnly and relaxed: sliding.resumeAdvice's carryOn relaxed; the search made is
         * carried on with relaxed and newestOnly from then on), which may cost a few moves (the
         * note says how many at most). Null where the board has no relaxed puzzle, for a full
         * search (no grid), and where freeDisk is null.
         */
        freeDiskRelaxed: SlideFreeDisk | null;
      } | null;
      /**
       * True when solve.continue would search a sliding problem all over again, as solve.start
       * would: its solve is paused (in memory, or left solving by a file) with its starts waiting,
       * none of them searched to its end, and no search of them saved in slideFolder (deleted from
       * the cache, say, or saved in another folder); the Solver then offers Solve. False
       * otherwise: while the problem's run is active, after a run that found a start's saved
       * search unreadable (solve.continue tries it again), and on other grids.
       */
      continueStartsOver: boolean;
      /**
       * True when solve.abort now would cancel only the search a sliding run made by a switch from
       * a saved search that keeps every level (or, with SlidingOptions.relaxedFromWindow, from a
       * search with a window), and leave the solve paused with that saved search
       * (SlidingOptions.windowFromSaved): the run is active, its search carries such a saved
       * search on, and that search is still saved as one, not yet deleted by the search made from
       * it (SolveProgress.slideFreed, which a restart of the engine does not keep). What the run's
       * end judges at the abort itself, read now: the saved search may be deleted between the two.
       * False otherwise: solve.abort throws the solve away.
       */
      abortKeepsPaused: boolean;
    };
    errors: 'not_found';
  };
  /**
   * Turns the live preview of a problem's solve on or off: while it is on and a run is active,
   * each solve.progress is followed by a solve.preview with where the pieces stand in an
   * arrangement the search is looking at, when it has one (a sliding or stacking search, or a
   * take-apart under way; the assembly search gives none). Off by default; it stays as set across
   * runs, and a document that is replaced turns it off. Taking the pictures costs the search next
   * to nothing.
   * (solve.json)
   */
  'solve.preview': {
    params: {
      problem: ProblemId;
      on: boolean;
    };
    result: Empty;
    errors: 'not_found';
  };
  /**
   * The folders of the cache folder that hold this problem's searches: on the sliding grid one in
   * slideFolder for each start whose search was saved there (paused, or saved as it ran), on the
   * stacking grid its search's folder in panexFolder when it is there; none on the other grids.
   * While a run that holds the problem's search folders is active (its own, or that of another
   * problem whose searches go by the same name: a copy of it; decision 0035), also the folders
   * that run uses, saved or not and made yet or not: a sliding run's search of each start from the
   * moment that search begins (a Solve names none until its first start is found, moments on a
   * sliding board), the folder a switch to newest moves only or to the relaxed puzzle is made in
   * (`<search>.making`) while it is made, and the saved search a switch or the search made by one
   * carries on from and may delete; a stacking run's one folder from the start. The answer changes
   * as the run goes on (a start's search begins, a switch, a narrower key given up): ask again
   * while it runs. The app names these folders after the puzzle in its cache manager (View ▸
   * Manage Cache and Autosave Files), and does not delete those in use without aborting the run.
   * (solve.json)
   */
  'solve.searchFolders': {
    params: SolveProblemParam;
    result: {
      /**
       * Full paths, sorted: the folder of each of `searches` (kept for the callers of before, to
       * whom it named the saved searches alone: so it still does while no run holds the problem's
       * folders).
       */
      folders: string[];
      /** Each of `folders`, in the same order, with what the run under way does with it. */
      searches: ({
        /** Its full path. */
        folder: string;
        /**
         * The run under way holds it and may read, write or delete it before it ends; it may not
         * be made yet (a search held in memory so far, a switch's folder before its first file).
         * Every folder named is in use while such a run is active, a saved search of the problem
         * the run has not come to yet too (one solve of a problem at a time in its folders:
         * decision 0035); none once it has ended.
         */
        inUse: boolean;
        /**
         * The search's folders in offload folders (decision 0050), full paths, sorted, each named
         * as the search's own folder: those its state names and, while in use, those the run under
         * way moves its levels to; deleted with it.
         */
        offloaded: string[];
      })[];
    };
    errors: 'not_found';
  };
  /**
   * Writes a paused solve as a .slsolve file (the original's BTSOLVE2: the puzzle and the
   * problem's number) to carry it on elsewhere. A stacking problem is paused when its search is
   * saved (solve.status.savedSearch): the file carries the search, packed.
   * (solve.json)
   */
  'solve.exportPaused': {
    params: {
      problem: ProblemId;
      /** @minLength 1 */
      path: string;
      /**
       * A stacking search's saved levels go into the file too (default true): left out, the file
       * is far smaller, but finding the path at the end takes longer.
       */
      withLevels?: boolean;
    };
    result: Empty;
    errors: 'not_found' | 'invalid_state' | 'io_error';
  };
  /**
   * Opens a .slsolve file as a new, untitled document (the open one goes as with document.new);
   * solve.continue on the problem carries the solve on. A stacking search it carries goes into its
   * folder in the engine's panexFolder, replacing what was there; without a panexFolder such a
   * file is refused (parse_error), and so is any import (invalid_state) while the open document is
   * a stacking puzzle being solved, whose search would write the same folder as it stops.
   * (solve.json)
   */
  'solve.importPaused': {
    params: {
      /** @minLength 1 */
      path: string;
    };
    result: {
      problem: ProblemId;
      document: Snapshot;
    };
    errors: 'io_error' | 'parse_error' | 'invalid_state';
  };
  /**
   * Adds a rod set with the default rules (the original's New: three rods that grow, size
   * matters), unnamed, at the end. One undo step.
   * (stacking.json)
   */
  'stacking.addRodSet': {
    params: Record<string, never>;
    result: {
      rodSet: RodSetId;
      revision: Revision;
    };
    errors: 'unsupported' | 'invalid_state';
  };
  /**
   * Adds a copy of a rod set, its name and rules, at the end (the original's Copy).
   * (stacking.json)
   */
  'stacking.duplicateRodSet': {
    params: {
      rodSet: RodSetId;
    };
    result: {
      rodSet: RodSetId;
      revision: Revision;
    };
    errors: 'unsupported' | 'not_found' | 'invalid_state';
  };
  /**
   * Removes a rod set (the original's Delete); the problems on it stand on none afterwards, their
   * stacks kept. The last one is kept (invalid_argument: 'Keep at least one rod set').
   * (stacking.json)
   */
  'stacking.deleteRodSet': {
    params: {
      rodSet: RodSetId;
    };
    result: Changed;
    errors: 'unsupported' | 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * Names a rod set (the original's Label); names cannot hold line breaks or control characters.
   * (stacking.json)
   */
  'stacking.renameRodSet': {
    params: {
      rodSet: RodSetId;
      name: string;
    };
    result: Changed;
    errors: 'unsupported' | 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * Moves a rod set to a place in the list, one place at a time as the original's arrows did;
   * labels renumber, the problems keep their board.
   * (stacking.json)
   */
  'stacking.moveRodSet': {
    params: {
      rodSet: RodSetId;
      /** @minimum 0 */
      toIndex: number;
    };
    result: Changed;
    errors: 'unsupported' | 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * Sets a rod set's rules (the Rods panel's fields): the fields given, over the rod set's as
   * shown (RodSet). The pocket column needs Panex columns, the outside channel Panex columns and
   * three rods or more: without them they are off. The problems on the rod set get its rods in
   * their stacks (discs on rods past the count are kept, setupError tells) and lose their
   * solutions. Refused while anything is solved. One undo step.
   * (stacking.json)
   */
  'stacking.setRules': {
    params: {
      rodSet: RodSetId;
      rules: Rules;
    };
    result: Changed;
    errors: 'unsupported' | 'not_found' | 'invalid_state';
  };
  /**
   * A disc's size (the disc list's size field, 1 to 100): the disc is made anew, a square of 2
   * size + 1 cells one cell thick with its center empty, its color kept. The problems with the
   * disc lose their solutions and paused solves, as with any shape edit (the original kept them).
   * One undo step.
   * (stacking.json)
   */
  'stacking.setDiscSize': {
    params: {
      shape: ShapeId;
      /**
       * @minimum 1
       * @maximum 100
       */
      size: number;
    };
    result: Changed;
    errors: 'unsupported' | 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * The board a problem stands on (the original's Set Start/Goal Rods); its stacks get the board's
   * rods. The problem loses its solutions (the original kept them).
   * (stacking.json)
   */
  'stacking.setProblemRodSet': {
    params: {
      problem: ProblemId;
      rodSet: RodSetId;
    };
    result: Changed;
    errors: 'unsupported' | 'not_found' | 'invalid_state';
  };
  /**
   * Puts a copy of a disc on top of a rod of the start or the goal (the Problems tab's Add): the
   * next copy not on that stacking, or one copy more when every copy is (the count of the disc
   * follows). The rules are not checked here, so a stacking can be built step by step:
   * stacking.board's error tells what breaks them. The problem loses its solutions. Refused
   * (invalid_argument) for a problem without a rod set ('Choose a rod set with Set Start/Goal
   * Rods') and a rod not on the board.
   * (stacking.json)
   */
  'stacking.placeDisc': {
    params: {
      problem: ProblemId;
      shape: ShapeId;
      /**
       * A rod of the problem's stack map (the pocket column is the last).
       * @minimum 0
       */
      rod: number;
      /** The goal's stacking; false the start's. */
      goal: boolean;
    };
    result: Changed;
    errors: 'unsupported' | 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * Puts a copy of every disc on a rod, largest first so a size rule can still stack them (the
   * Problems tab's Add all); what went before a refusal stays. The problem loses its solutions
   * when any disc went.
   * (stacking.json)
   */
  'stacking.placeAll': {
    params: {
      problem: ProblemId;
      /**
       * A rod of the problem's stack map (the pocket column is the last).
       * @minimum 0
       */
      rod: number;
      /** The goal's stacking; false the start's. */
      goal: boolean;
    };
    result: {
      /** @minimum 0 */
      placed: number;
      /** Why the next disc did not go; null when all went. */
      error: string | null;
      revision: Revision;
    };
    errors: 'unsupported' | 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * Takes a disc off (the Problems tab's Remove): that copy goes from the start and the goal, the
   * later copies renumbered, one copy fewer; the problem loses its solutions. Refused
   * (invalid_argument) on an empty rod ('That rod is empty').
   * (stacking.json)
   */
  'stacking.removeDisc': {
    params: {
      problem: ProblemId;
      /** The goal's stacking; false the start's. */
      goal: boolean;
      /**
       * A rod of the problem's stack map (the pocket column is the last).
       * @minimum 0
       */
      rod: number;
      /**
       * The disc's place on the rod, from the bottom (0).
       * @minimum 0
       */
      index: number;
    };
    result: Changed;
    errors: 'unsupported' | 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * Empties the start's or the goal's rods (the Problems tab's Remove all); the counts stay,
   * shared by both. The problem loses its solutions. Nothing to do on an empty stacking.
   * (stacking.json)
   */
  'stacking.clear': {
    params: {
      problem: ProblemId;
      /** The goal's stacking; false the start's. */
      goal: boolean;
    };
    result: Changed;
    errors: 'unsupported' | 'not_found' | 'invalid_state';
  };
  /**
   * Swaps a disc with the one above (delta 1) or below (-1) it on its rod (the Problems tab's
   * arrows). The problem loses its solutions (the original kept them).
   * (stacking.json)
   */
  'stacking.moveDisc': {
    params: {
      problem: ProblemId;
      /** The goal's stacking; false the start's. */
      goal: boolean;
      /**
       * A rod of the problem's stack map (the pocket column is the last).
       * @minimum 0
       */
      rod: number;
      /**
       * The disc's place on the rod, from the bottom (0).
       * @minimum 0
       */
      index: number;
      /**
       * @minimum -1
       * @maximum 1
       */
      delta: number;
    };
    result: {
      /**
       * The disc's place now.
       * @minimum 0
       */
      index: number;
      revision: Revision;
    };
    errors: 'unsupported' | 'not_found' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * A problem's board as the Problems tab showed it: its rods (names, the pocket, capacities), the
   * start's or the goal's stacks, where the rods and discs stand, the validity bar's sentence, and
   * the center a playback's poses are placed around (playback.json: a stacking solution is centerd
   * on its board).
   * (stacking.json)
   */
  'stacking.board': {
    params: {
      problem: ProblemId;
      /** The goal's stacking; false the start's. */
      goal: boolean;
    };
    result: {
      rodSet: RodSetId | null;
      /** The board's rods in the stack map's order; empty without a rod set. */
      rods: Rod[];
      stacks: Stacks;
      /** Null without a rod set. */
      layout: BoardLayout | null;
      /**
       * Why the problem cannot be solved as it stands (the original's setupError: a rule broken, a
       * disc missing from the start or the goal, no rod set); null when it is ready.
       */
      error: string | null;
      /** The middle of the board, half the rods' height up, in cells; null without a rod set. */
      center: [number, number, number] | null;
    };
    errors: 'unsupported' | 'not_found';
  };
  /**
   * A rod set drawn alone, without discs (the Entities tab's view of it): rods that grow drawn
   * five high, spaced for the puzzle's largest disc.
   * (stacking.json)
   */
  'stacking.rodSetLayout': {
    params: {
      rodSet: RodSetId;
    };
    result: BoardLayout;
    errors: 'not_found';
  };
  /**
   * How a problem's game starts when it is played by hand (the Play workspace): its rods, its
   * discs numbered as a solve numbers them (the problem's pieces: parts, then copies), the start's
   * stacking with where each disc rests, and the goal's. A problem is played once its start is a
   * position of all its discs under the board's rules: otherwise 'error' says why ('S2 is not on
   * the start.', a rule broken, no rod set) and 'stacks' is empty. The goal is played to only when
   * the problem is ready to solve (stacking.board's error is null); otherwise 'goal' is null and
   * the game counts moves without an end, 'goalError' saying why when the goal's rods hold discs.
   * Changes nothing.
   * (stacking.json)
   */
  'stacking.playStart': {
    params: {
      problem: ProblemId;
    };
    result: {
      /** Why the problem cannot be played; null when it can. */
      error: string | null;
      /** The board's rods in the stack map's order; empty without a rod set. */
      rods: Rod[];
      /**
       * The rods are Panex columns (the pocket is a plain rod): a disc may rest above the ones
       * below it, and one disc more than a column's height may wait raised into the bridge.
       */
      panex: boolean;
      /** The problem's discs; a disc's number is its place here. */
      discs: ({
        shape: ShapeId;
        /**
         * Which copy of the shape (from 0).
         * @minimum 0
         */
        instance: number;
        /** @minimum 1 */
        size: number;
      })[];
      /** The start's stacking. */
      stacks: PlayResting;
      /** The goal's stacking; null when there is no goal to play to. */
      goal: PlayResting | null;
      /**
       * Why the goal the problem has is not played to (stacking.board's error); null with a goal,
       * and when the goal's rods are empty.
       */
      goalError: string | null;
      /** The start is the goal already. */
      solved: boolean;
    };
    errors: 'not_found' | 'unsupported';
  };
  /**
   * Every transfer a position allows: the top disc of one rod onto another, under the board's
   * rules (the Stacking Solver's move rule: the rods' heights, the size rule, the distance rule, a
   * Panex column's depths and the discs raised into its bridge, the outside channel), rod by rod
   * as the solver tries them. Each has where the disc comes to rest and whether the position it
   * gives is the goal (never without a goal). Refused (invalid_argument) with the reason when
   * 'stacks' is no position of the problem's discs. Changes nothing.
   * (stacking.json)
   */
  'stacking.playMoves': {
    params: {
      problem: ProblemId;
      stacks: PlayStacks;
    };
    result: {
      moves: ({
        /** @minimum 0 */
        from: number;
        /** @minimum 0 */
        to: number;
        /** The height the disc comes to rest at on 'to'. */
        z: number;
        solved: boolean;
      })[];
    };
    errors: 'not_found' | 'unsupported' | 'invalid_argument';
  };
  /**
   * Makes a list of transfers one after another from a position: what checks moves read from a
   * file, and checks a game again after the problem changed. Each step has the disc that moved,
   * where it came to rest and whether the position after it is the goal. It stops at the first
   * transfer the rules refuse: 'illegal' is its place in the list and 'why' the reason ('Rod 2 is
   * empty.', 'A larger disc cannot sit on a smaller one.'), and 'steps' has the transfers before
   * it. With no moves it tells whether the position is the goal. Refused (invalid_argument) with
   * the reason when 'stacks' is no position of the problem's discs. Changes nothing.
   * (stacking.json)
   */
  'stacking.playReplay': {
    params: {
      problem: ProblemId;
      stacks: PlayStacks;
      /** @maxItems 100000 */
      moves: PlayTransfer[];
    };
    result: {
      /** The position the moves start from is the goal. */
      solved: boolean;
      steps: ({
        /**
         * The disc that moved, by its number.
         * @minimum 0
         */
        disc: number;
        /** The height it came to rest at. */
        z: number;
        solved: boolean;
      })[];
      /** The first transfer that cannot be made (from 0); null when all were. */
      illegal: number | null;
      why: string | null;
    };
    errors: 'not_found' | 'unsupported' | 'invalid_argument';
  };
  /**
   * Makes a position a problem's start (goal false) or its goal, replacing what that side had (the
   * Play workspace's Save position as Start and as Goal). Refused (invalid_argument) with the
   * reason when 'stacks' is no position of all the problem's discs under the board's rules.
   * 'changed' is false, and nothing changes, when that side is the position already; otherwise the
   * problem loses its solutions. Refused while the problem is solved. One undo step.
   * (stacking.json)
   */
  'stacking.setStacks': {
    params: {
      problem: ProblemId;
      goal: boolean;
      stacks: PlayStacks;
    };
    result: {
      changed: boolean;
      revision: Revision;
    };
    errors: 'not_found' | 'unsupported' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * Sets the tray's settings (Tilt & tolerance): the fields given, over the tray's. The board is
   * made again; every piece gets its size and is moved by whole cells to the place nearest its old
   * one where all its cells are whole cells (one with no such place stays near its old place, and
   * its fits is false); the problems lose their solutions. A new width or height keeps the walls
   * still inside the tray. invalid_argument when a piece is larger than the new board (the message
   * names it) or down is above over. unsupported on a puzzle without a tray. Refused while
   * anything is solved. One undo step; nothing changes, no step.
   * (tray.json)
   */
  'tray.set': {
    params: {
      tray: TraySettings;
    };
    result: Changed;
    errors: 'unsupported' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * Makes squares of the tray walls, or open again: each [x, y] inside the tray. A wall belongs to
   * the tray and stays where it is at every tilt. The board and the pieces follow as with tray.set
   * (with the best placement the grid is placed again). Returns how many squares changed. One undo
   * step; none changed, no step.
   * (tray.json)
   */
  'tray.setWalls': {
    params: {
      /** @maxItems 4096 */
      squares: ([number, number])[];
      wall: boolean;
    };
    result: {
      /** @minimum 0 */
      changed: number;
      revision: Revision;
    };
    errors: 'unsupported' | 'invalid_argument' | 'invalid_state';
  };
  /**
   * What a tray with these settings would be, changing nothing: the fields given over the open
   * puzzle's tray (walls included), or over the defaults when it has none; with the best placement
   * the shift worked out (the New puzzle dialog's picture and count, and the Tilt & tolerance
   * section's).
   * (tray.json)
   */
  'tray.preview': {
    params: {
      tray: TraySettings;
    };
    result: Tray;
    errors: 'invalid_argument';
  };
  /**
   * Every board the tray can give that is worth trying, changing nothing: the grid slid over every
   * place it can lie, each board once (boards that are one another moved by whole cells or turned
   * by quarter turns are one), and no board that is part of another (the pieces need only fit, so
   * it holds nothing the larger one cannot). The most whole cells first, the best placement's
   * board before the others with as many. A board is used with tray.set (placement custom, its
   * shiftX and shiftY) and drawn with tray.preview. unsupported on a puzzle without a tray.
   * (tray.json)
   */
  'tray.placements': {
    params: Record<string, never>;
    result: {
      boards: PlacedBoard[];
      /**
       * False when the looking was cut short (a large tray at a steep slope with many walls):
       * boards may be missing.
       */
      complete: boolean;
      /**
       * The place in boards of the board the tray lies at (as it is, or turned); null when that
       * board is none of them (a part of one).
       * @minimum 0
       */
      inUse: number | null;
    };
    errors: 'unsupported';
  };
  /**
   * Counts the assemblies of a problem's pieces on every board of tray.placements, one board after
   * the other, by the ordinary solve on a copy: the document is not changed. A job: returns at
   * once, reports through tray.fitProgress and tray.fitEnded, stops with tray.fitPlacementsStop.
   * options are the solve's (flipPieces, threads, solver); the count alone is taken. Refused
   * (invalid_state) while the problem is being solved, analyzed or tried already; invalid_argument
   * when the problem has no pieces; unsupported on a puzzle without a tray. While it runs the
   * document is frozen as while solving.
   * (tray.json)
   */
  'tray.fitPlacements': {
    params: {
      problem: ProblemId;
      options?: SolveOptions;
    };
    result: {
      /**
       * Boards to try.
       * @minimum 0
       */
      total: number;
    };
    errors: 'not_found' | 'invalid_argument' | 'invalid_state' | 'unsupported';
  };
  /**
   * Stops a fit; what it counted is kept. Does not wait: tray.fitEnded follows.
   * (tray.json)
   */
  'tray.fitPlacementsStop': {
    params: {
      problem: ProblemId;
    };
    result: Empty;
    errors: 'not_found' | 'invalid_state';
  };
  /**
   * Where a fit stands: running, or how the problem's last one ended (kept until the next one
   * starts or the tray, a shape of the problem or the problem changes); inactive with no boards
   * when there is none.
   * (tray.json)
   */
  'tray.fitPlacementsStatus': {
    params: {
      problem: ProblemId;
    };
    result: FitProgress;
    errors: 'not_found';
  };
  /**
   * Tries a problem's pieces at the other tilts of the tray (decision 0056): for each tilt in
   * turn, every board the tray gives at that slope, the problem solved on each by the ordinary
   * solve on a copy, and the boards' assemblies made one list (OtherTilt). What the engine starts
   * by itself when a tilted problem's solve ends finished (SolverSettings.otherTilts), started by
   * hand: for a problem solved with that off, or a try that was stopped. The tilts with a finished
   * result are kept and the others tried (every one when all are finished). A job: returns at
   * once, reports through tray.tiltsProgress and tray.tiltsEnded, stops with tray.tiltsStop; each
   * tilt's result goes into the problem as the tilt ends (a document.changed each:
   * ProblemSummary.otherTilts, solution.page with tilt). options are the solve's (flipPieces,
   * threads, solver; keepAtMost and keepEach for the assemblies kept to show). Refused
   * (invalid_state) while the problem is being solved, analyzed or tried already; invalid_argument
   * when the problem has no pieces; unsupported on a puzzle without a tray. While it runs the
   * document is frozen as while solving. One undo step ("Try other tilts P1", as a take-apart's):
   * undo takes its results out and gives back those they replaced; the try the engine starts
   * itself has none, its results go with its solve's step.
   * (tray.json)
   */
  'tray.tiltsStart': {
    params: {
      problem: ProblemId;
      options?: SolveOptions;
    };
    result: {
      /**
       * Tilts to try.
       * @minimum 0
       */
      total: number;
      revision: Revision;
    };
    errors: 'not_found' | 'invalid_argument' | 'invalid_state' | 'unsupported';
  };
  /**
   * Stops a try of the other tilts; the tilts finished are kept, the one under way keeps what it
   * found (state stopped). Does not wait: tray.tiltsEnded follows.
   * (tray.json)
   */
  'tray.tiltsStop': {
    params: {
      problem: ProblemId;
    };
    result: Empty;
    errors: 'not_found' | 'invalid_state';
  };
  /**
   * Where the other tilts of a problem stand: a try running, or every tilt as the problem holds it
   * and how the last try ended (kept until the next one starts). No tilts on a puzzle without a
   * tray.
   * (tray.json)
   */
  'tray.tiltsStatus': {
    params: {
      problem: ProblemId;
    };
    result: TiltsProgress;
    errors: 'not_found';
  };
}

/** Every event (notification) the engine sends. */
export interface Events {
  /**
   * The document changed: after a call that changed it, and when a solve run ended or an analysis
   * was applied. Empty id lists mean the lists themselves changed (or anything of that kind).
   * (document.json)
   */
  'document.changed': {
    params: {
      revision: Revision;
      what: ChangeKind[];
      shapes: ShapeId[];
      problems: ProblemId[];
      /**
       * What the change did beyond what was asked, to tell the user: a sliding piece whose new
       * shape lost its starts and goals. For a group (edit.begin, edit.end) told with edit.end's
       * change, beside its dropped, never with the changes of the commands inside it (several, a
       * line each). Only when there is something to tell.
       */
      notice?: string;
      /**
       * The results an edit of shapes threw away (an edit of a shape's cells, size or turn, a
       * disc's size, a shape or a color deleted, the tray changed): each problem that lost saved
       * solutions or an unfinished solve, once. Told when the undo step is whole: with the change
       * of a command outside a group, and for a group (edit.begin, edit.end) summed with
       * edit.end's change, never with the changes of the commands inside it; never with an undo or
       * a redo. Undo gives them back. Only when there is something to tell.
       */
      dropped?: DroppedResults[];
    };
  };
  /**
   * Announces a binary frame: exactly 'bytes' raw bytes follow this line at once; the reply that
   * refers to it comes after.
   * (engine.json)
   */
  'frame': {
    params: {
      /** @minimum 1 */
      frame: number;
      /** @minimum 0 */
      bytes: number;
    };
  };
  /**
   * An assembly explorer's matrix is being built (explore.openAssembly): how far it is; at most
   * four times a second, and not at all for a build that ends sooner.
   * (explore.json)
   */
  'explore.preparing': {
    params: {
      handle: AssemblyExplorerHandle;
      /** The matrix is built and being reduced. */
      reducing: boolean;
      progress: PrepareProgress;
    };
  };
  /**
   * An assembly explorer's preparation ended (explore.openAssembly). ready: the handle can be
   * used. Not ready: the matrix could not be made (message says why: the pieces' units, a piece
   * that fits nowhere) and the handle is closed. None for an explorer that was closed, or whose
   * document was replaced, while it was prepared.
   * (explore.json)
   */
  'explore.ready': {
    params: {
      handle: AssemblyExplorerHandle;
      ready: boolean;
      /** The assembler has a placement browser (false when not ready). */
      placementsSupported: boolean;
      /** How far the search is, 0 to 1 (0 when not ready). */
      finished: number;
      /** Why the explorer could not be prepared; null when ready. */
      message: string | null;
    };
  };
  /**
   * An analysis's progress; at most four times a second.
   * (solution.json)
   */
  'solution.analyseProgress': {
    params: AnalyseEvent;
  };
  /**
   * An analysis ended (through, stopped, or ended by an internal error: failure says what); its
   * results are in the problem (document.changed follows). The problems of a document that is
   * replaced get one with stopped true after the replacing call's reply.
   * (solution.json)
   */
  'solution.analyseEnded': {
    params: AnalyseEvent;
  };
  /**
   * How far a comparison of a problem's solutions run as a job (solution.swaps) is; at most four
   * times a second, and not at all for one that ends sooner.
   * (solution.json)
   */
  'solution.swapsProgress': {
    params: {
      problem: ProblemId;
      /** 2 or 3, as asked. */
      limit: number;
      /** 0 to 1. */
      progress: number;
    };
  };
  /**
   * A comparison of a problem's solutions run as a job ended: found holds the groups, of the list
   * as it was when solution.swaps was called (found.solutionsVersion), or it was stopped
   * (solution.swapsStop, after whose reply it comes; the problem removed; the document replaced,
   * after the replacing call's reply), or failed (failure says why).
   * (solution.json)
   */
  'solution.swapsEnded': {
    params: {
      problem: ProblemId;
      /** 2 or 3, as asked. */
      limit: number;
      stopped: boolean;
      /**
       * Why there are no groups when it was not stopped (a list too long to compare, an internal
       * error); null otherwise.
       */
      failure: string | null;
      found: SwapsFound | null;
    };
  };
  /**
   * A solve's state changed, as the engine's poll saw it: states a run passes through within one
   * poll (50 ms) are skipped, the last state of a run (finished, paused, error, or idle after an
   * abort) is always sent, and it comes before the document.changed that gives the run's end its
   * revision. A client waits for that revision, not the state, before reloading the lists. The
   * problems of a document that is replaced get a last 'idle' after the replacing call's reply.
   * (solve.json)
   */
  'solve.state': {
    params: {
      problem: ProblemId;
      state: SolveState;
    };
  };
  /**
   * Where a running solve stands; at most four times a second, and once when a run ends (after its
   * last solve.state). The live counters of the Solver card (assemblies, solutions, time) come
   * from here.
   * (solve.json)
   */
  'solve.progress': {
    params: {
      problem: ProblemId;
      state: SolveState;
      progress: SolveProgress;
    };
  };
  /**
   * The saved solutions changed while solving (new ones, or the list thinned or re-sorted): page
   * them again. At most four times a second, and once when the run ends; the last one of a run
   * carries the final count. The counts are those at the time; the live counters are
   * solve.progress's.
   * (solve.json)
   */
  'solve.solutionsAdded': {
    params: {
      problem: ProblemId;
      /** @minimum 0 */
      saved: number;
      solutionsVersion: SolutionsVersion;
      /** @minimum 0 */
      assemblies: number;
      /** @minimum 0 */
      solutions: number;
    };
  };
  /**
   * Where the pieces stand in an arrangement a running solve's search is looking at, for a live
   * preview (solve.preview turns it on): after a solve.progress, at most four times a second.
   * source 'search' is a sliding or stacking search's arrangement, 'takeApart' a position of a
   * take-apart (only the pieces of the part it is taking apart are placed). The placements are a
   * saved solution's assembly's (Placement.at where solution.get would put the piece); like pieces
   * may swap places from one picture to the next.
   * (solve.json)
   */
  'solve.preview': {
    params: {
      problem: ProblemId;
      source: 'search' | 'takeApart';
      placements: Placement[];
    };
  };
  /**
   * A run ended in error.
   * (solve.json)
   */
  'solve.error': {
    params: {
      problem: ProblemId;
      failure: SolveFailure;
    };
  };
  /**
   * A fit's progress; at most four times a second.
   * (tray.json)
   */
  'tray.fitProgress': {
    params: FitEvent;
  };
  /**
   * A fit ended (through, stopped, or ended early by an error: failure says what).
   * document.changed follows (nothing changed but solving). The problems of a document that is
   * replaced get one with stopped true after the replacing call's reply.
   * (tray.json)
   */
  'tray.fitEnded': {
    params: FitEvent;
  };
  /**
   * A try of the other tilts as it goes (the one tray.tiltsStart started, or the one a finished
   * solve started); at most four times a second.
   * (tray.json)
   */
  'tray.tiltsProgress': {
    params: TiltsEvent;
  };
  /**
   * A try of the other tilts ended (through, stopped, or ended early by an error: failure says
   * what). document.changed follows (the last tilt's result, and solving is over). The problems of
   * a document that is replaced get one with stopped true after the replacing call's reply.
   * (tray.json)
   */
  'tray.tiltsEnded': {
    params: TiltsEvent;
  };
}

/** The methods of the schema (engine.info's methods must be these). */
export const METHOD_NAMES = [
  'color.add',
  'color.delete',
  'color.edit',
  'color.list',
  'document.changes',
  'document.convertGrid',
  'document.exportPuzzlecad',
  'document.get',
  'document.import',
  'document.new',
  'document.open',
  'document.openBytes',
  'document.playStates',
  'document.save',
  'document.saveBytes',
  'document.saveRescue',
  'document.setNotes',
  'document.setPlayState',
  'edit.begin',
  'edit.end',
  'edit.history',
  'edit.redo',
  'edit.undo',
  'engine.hello',
  'engine.info',
  'engine.shutdown',
  'explore.addMove',
  'explore.analyse',
  'explore.close',
  'explore.findMatching',
  'explore.node',
  'explore.openAssembly',
  'explore.openMovements',
  'explore.placements',
  'explore.prune',
  'explore.step',
  'export.solutionPieces',
  'export.stl',
  'export.stlFileNames',
  'export.stlMesh',
  'export.stlParameters',
  'grid.geometry',
  'grid.neighbor',
  'merge.apply',
  'merge.close',
  'merge.open',
  'merge.plan',
  'merge.preview',
  'merge.shapeMesh',
  'playback.close',
  'playback.mesh',
  'playback.open',
  'playback.poses',
  'playback.track',
  'problem.addOneOfEach',
  'problem.addPiece',
  'problem.clearResult',
  'problem.create',
  'problem.delete',
  'problem.deleteGroup',
  'problem.duplicate',
  'problem.fit',
  'problem.get',
  'problem.kind',
  'problem.list',
  'problem.move',
  'problem.movePart',
  'problem.removeAllPieces',
  'problem.removePiece',
  'problem.rename',
  'problem.setColorRule',
  'problem.setColorRules',
  'problem.setGroup',
  'problem.setGroupCount',
  'problem.setPieceCount',
  'problem.setRangeAll',
  'problem.setResult',
  'problem.setSolverSettings',
  'settings.get',
  'settings.set',
  'shape.clearImage',
  'shape.create',
  'shape.delete',
  'shape.duplicate',
  'shape.get',
  'shape.imageData',
  'shape.info',
  'shape.list',
  'shape.mesh',
  'shape.move',
  'shape.rename',
  'shape.resize',
  'shape.setBorder',
  'shape.setBox',
  'shape.setCells',
  'shape.setColor',
  'shape.setImage',
  'shape.setImages',
  'shape.setWeight',
  'shape.table',
  'shape.task',
  'shape.taskPreview',
  'shape.taskSet',
  'sliding.addStartGoal',
  'sliding.clear',
  'sliding.clearAt',
  'sliding.clone',
  'sliding.dropHalfBuilt',
  'sliding.gridAdvice',
  'sliding.halfBuilt',
  'sliding.place',
  'sliding.playPush',
  'sliding.playReach',
  'sliding.playReplay',
  'sliding.playStart',
  'sliding.preview',
  'sliding.resumeAdvice',
  'sliding.setLayout',
  'sliding.tray',
  'solution.analyse',
  'solution.analyseStatus',
  'solution.analyseStop',
  'solution.delete',
  'solution.deleteDisassembly',
  'solution.get',
  'solution.page',
  'solution.swaps',
  'solution.swapsStop',
  'solution.toShapes',
  'solve.abort',
  'solve.continue',
  'solve.exportPaused',
  'solve.importPaused',
  'solve.pause',
  'solve.pauseAtLevelEnd',
  'solve.prepare',
  'solve.preview',
  'solve.reset',
  'solve.savePoint',
  'solve.searchFolders',
  'solve.start',
  'solve.status',
  'stacking.addRodSet',
  'stacking.board',
  'stacking.clear',
  'stacking.deleteRodSet',
  'stacking.duplicateRodSet',
  'stacking.moveDisc',
  'stacking.moveRodSet',
  'stacking.placeAll',
  'stacking.placeDisc',
  'stacking.playMoves',
  'stacking.playReplay',
  'stacking.playStart',
  'stacking.removeDisc',
  'stacking.renameRodSet',
  'stacking.rodSetLayout',
  'stacking.setDiscSize',
  'stacking.setProblemRodSet',
  'stacking.setRules',
  'stacking.setStacks',
  'tray.fitPlacements',
  'tray.fitPlacementsStatus',
  'tray.fitPlacementsStop',
  'tray.placements',
  'tray.preview',
  'tray.set',
  'tray.setWalls',
  'tray.tiltsStart',
  'tray.tiltsStatus',
  'tray.tiltsStop',
] as const satisfies readonly (keyof Methods)[];

/** The events of the schema. */
export const EVENT_NAMES = [
  'document.changed',
  'explore.preparing',
  'explore.ready',
  'frame',
  'solution.analyseEnded',
  'solution.analyseProgress',
  'solution.swapsEnded',
  'solution.swapsProgress',
  'solve.error',
  'solve.preview',
  'solve.progress',
  'solve.solutionsAdded',
  'solve.state',
  'tray.fitEnded',
  'tray.fitProgress',
  'tray.tiltsEnded',
  'tray.tiltsProgress',
] as const satisfies readonly (keyof Events)[];

/**
 * The error codes of decision 0012 by errc (data.errc of every error reply).
 * parse_error has two: -32700 for a line that is not JSON, -32003 for a file or
 * bytes that are no puzzle.
 */
export const ERROR_CODES = {
  parse_error: [-32700, -32003],
  invalid_request: [-32600],
  method_not_found: [-32601],
  invalid_params: [-32602],
  invalid_argument: [-32001],
  not_found: [-32002],
  io_error: [-32004],
  unsupported: [-32005],
  invalid_state: [-32006],
  internal: [-32603],
} as const;

/** The errcs the engine answers with. */
export type Errc = keyof typeof ERROR_CODES;

/**
 * The engine's limits of the fields a client's inputs are held to (the schema's
 * maxima, which are the core's constants: tools/gen-api.ts's LIMIT_FIELDS).
 */
export const LIMITS = {
  stacking: {
    rods: 16,
    height: 64,
    discSize: 100,
  },
  tray: {
    side: 64,
    slope: 64,
    allowance: 0.25,
    shift: 1024,
  },
  solutions: {
    page: 10000,
  },
  settings: {
    undoDepth: 10000,
    threads: 256,
    searchMemoryGB: 1000000,
    slideDiskGB: 1000000,
    slideDiskPercent: 100,
    slideMinFreeGB: 1000000,
    slideOffloadDiskGB: 1000000,
    slideOffloadDiskPercent: 100,
    slideOffloadMinFreeGB: 1000000,
    panexDiskGB: 1000000,
  },
} as const;

/** The methods whose result carries a binary frame, and the property that holds it. */
export const FRAME_PATHS = {
  'export.stl': 'frame',
  'export.stlMesh': 'frame',
  'merge.shapeMesh': 'frame',
  'playback.mesh': 'frame',
  'playback.poses': 'frame',
  'playback.track': 'frame',
  'shape.mesh': 'frame',
  'shape.taskPreview': 'frame',
} as const satisfies Partial<Record<keyof Methods, string>>;

/** A method whose result carries a binary frame. */
export type FrameMethod = keyof typeof FRAME_PATHS;
