// SPDX-License-Identifier: GPL-3.0-or-later
//
// The settings dialog: searchable, four pages and the keyboard shortcuts,
// "Reset section", "Restore all defaults", changes applied at once. From
// docs/mockup/index.html: `SET`, `rowHtml`, `kbKeys`, `kbRow`,
// `renderSettings`, `openSettings`, `closeSettings` and the dialog's
// handlers. The mockup's "Use OpenGL display lists" is dropped (no OpenGL;
// docs/webui-spec.md section 1). Undo depth, worker threads, the search
// memory and the searches' disk space go to the engine (settings.set);
// the threads' and the memory's ranges are the machine's (engine.info's
// hardware threads and memory). The search memory replaced the Solver
// tab's Enable High Memory. The shortcuts page prints the one keyboard
// table (keys.ts). The Search Options page (not in the mockup) sets what
// the Solver's Search Options start at for a problem that stored none of
// its own: every option of that section, with its name and help from the
// Solver's card (solver/option-text.ts), and "(Only: …)" under the name of
// one that only some puzzle types have; first, the Live preview switch,
// the same setting as the switch at the top of that section. The General page's Cache folder
// (not in the mockup) is the main process's (main/cache-folder.ts): it
// shows the folder in use, and Choose Folder… and Use Default change it,
// asking whether to move the data found there or delete it. The Offload
// folder under it (main/offload-folder.ts, decision 0050) is a folder on
// another disk for the sliding searches' older moves: Choose Folder… and
// Turn Off; both rows say what the searches take there and what the disk
// has free. How much of each disk they may take is the Solver page's Disk
// space: by a size, a share of the disk or the free space left
// (prefs.ts's diskLimitChange).

import './settings.css';
import type {
  CacheAction,
  CacheFolderInfo,
  DiskUse,
  OffloadFolderInfo,
} from '../../engine/app-bridge.ts';
import type { Store } from '../state/store.ts';
import { byId, esc } from './dom.ts';
import { addEscapeStep, ESC_ORDER } from './escape.ts';
import { openColorPicker } from './color-picker.ts';
import { askChoice, closeDialog, openDialog, tell, trapTab } from './dialog.ts';
import { ic } from './icons.ts';
import { closePop } from './popover.ts';
import {
  CACHE_DISK,
  choicesOf,
  DEFAULTS,
  diskLimitChange,
  engineSettingsOf,
  FREE_SPACE_GB,
  OFFLOAD_DISK,
  LABEL_CHARS_MAX,
  LABEL_LINE_PER_VOXEL,
  NEW_SIZE_MAX,
  prefs,
  prefsOfEngine,
  rangeOf,
  setPrefs,
  SIDE_MAX,
  SIDE_MIN,
} from './prefs.ts';
import type { ChoiceKey, DiskLimit, Prefs } from './prefs.ts';
import { sizeText } from './cache-text.ts';
import { flash, reportError } from './status.ts';
import { keysHtml, stepperHtml, switchHtml, wireSteppers } from './widgets.ts';
import { KEEP_AT_MOST, KEEP_EACH, LABEL, LIVE_PREVIEW, TIP } from '../solver/option-text.ts';
import { optKey, SETTING_BOXES } from '../solver/boxes.ts';
import type { PuzzleKind } from '../solver/boxes.ts';

type Row = (
  | { k: keyof Prefs; t: string; d: string; type: 'sw' }
  | { k: ChoiceKey; t: string; d: string; type: 'seg' }
  | { k: keyof Prefs; t: string; d: string; type: 'select'; opts: readonly number[] }
  | { k: keyof Prefs; t: string; d: string; type: 'slider'; min: number }
  | {
      k: keyof Prefs;
      t: string;
      d: string;
      type: 'steps';
      /** The values the slider stops at, smallest first; 0 is automatic. */
      steps: () => readonly number[];
      label: (v: number) => string;
      /** Laid out stacked: the value over a taller slider, tick marks under it (automatic's bold). */
      ticks?: true;
      /** The warning under the slider at a value, empty for none. */
      warn?: (v: number) => string;
    }
  | { t: string; d: string; type: 'xyz'; sets: readonly XyzSet[] }
  | { k: keyof Prefs; t: string; d: string; type: 'color' }
  | { t: string; d: string; type: 'widths' }
  /** The cache folder: the main process's, not a setting of Prefs. */
  | { t: string; d: string; type: 'cache' }
  /** The offload folder: the main process's too (decision 0050). */
  | { t: string; d: string; type: 'offload' }
  | {
      k: NumKey;
      t: string;
      d: string;
      /** A whole number with steppers, in steps of `step` (its range the setting's). */
      type: 'num';
      step: number;
    }
) & {
  /** Shown only while this holds (a setting another one makes matter). */
  when?: () => boolean;
  /** The heading of the rows of a page it starts, until the next one. */
  group?: string;
  /** The puzzle types that have the setting, when not all do: "(Only: …)" under its name. */
  only?: string;
};

/** The settings a number row sets. */
type NumKey = 'optKeepEach' | 'optKeepAtMost';

/** The side card width settings, as the widths row shows them. */
const WIDTHS = [
  { k: 'sideL', name: 'Left' },
  { k: 'sideR', name: 'Right' },
] as const;

/** How far the width steppers move, in pixels. */
const WIDTH_STEP = 10;

/** The settings an X, Y and Z row sets. */
type XyzKey = 'newX' | 'newY' | 'newZ' | 'slideX' | 'slideY' | 'slideZ';

/** One labeled X, Y and Z of an xyz row. */
interface XyzSet {
  name: string;
  k: readonly [XyzKey, XyzKey, XyzKey];
}

/** The settings of a row. */
const keysOf = (r: Row): readonly (keyof Prefs)[] =>
  r.type === 'xyz'
    ? r.sets.flatMap((x) => x.k)
    : r.type === 'widths'
      ? WIDTHS.map((x) => x.k)
      : r.type === 'cache' || r.type === 'offload'
        ? []
        : [r.k];

/** Whether a row is shown now. */
const shown = (r: Row): boolean => r.when?.() ?? true;

/** The machine's memory in GB, from the engine; 0 until it says or when it cannot tell. */
const memoryGB = (): number => (store?.info?.memoryBytes ?? 0) / 1e9;

/** The automatic search memory in GB: half the machine's, at least 2 (the engine's). */
const autoMemoryGB = (): number => Math.max(2, memoryGB() / 2);

/** The search memory slider's stops: every 2 GB up to 4 GB less than the machine's, automatic (0) in its place among them. */
function memorySteps(): number[] {
  const top = memoryGB() > 0 ? memoryGB() - 4 : 64;
  const auto = autoMemoryGB();
  const fixed: number[] = [];
  for (let g = 2; g <= top; g += 2) {
    if (Math.abs(g - auto) >= 1) {
      fixed.push(g);
    }
  }
  return [...fixed.filter((g) => g < auto), 0, ...fixed.filter((g) => g > auto)];
}

/** The warning under the search memory slider: above three quarters of the machine's memory. */
const memoryWarn = (v: number): string =>
  v !== 0 && memoryGB() > 0 && v > memoryGB() * 0.75
    ? 'Very high memory allocation can make other applications and the operating system slow or unstable, and in the worst case can make ShapeLogic crash.'
    : '';

/** The most tick marks under a slider; past it only every few stops (and automatic) get one. */
const TICKS_MAX = 60;

/** The tick marks under a stacked slider, one per stop, automatic's bold. */
function ticksHtml(steps: readonly number[]): string {
  const every = Math.ceil(steps.length / TICKS_MAX);
  const last = steps.length - 1;
  return steps
    .map((x, i) =>
      x === 0 || i % every === 0 || i === last
        ? `<i class="${x === 0 ? 'auto' : ''}" style="left:${String(last > 0 ? (i / last) * 100 : 50)}%"></i>`
        : '',
    )
    .join('');
}

/** How far along a slider its value is, in percent: the filled part of a stacked slider's track. */
const rangePct = (t: HTMLInputElement): string =>
  `${String(Number(t.max) > 0 ? (Number(t.value) / Number(t.max)) * 100 : 0)}%`;

/** The disk space choices in GB, automatic (0) first: 10 GB, then every 25 GB to 1 TB, every 100 GB to 2 TB and every 500 GB to 5 TB. */
const DISK_GB: readonly number[] = [
  0,
  10,
  ...Array.from({ length: 40 }, (_, i) => 25 * (i + 1)),
  ...Array.from({ length: 10 }, (_, i) => 1000 + 100 * (i + 1)),
  ...Array.from({ length: 6 }, (_, i) => 2000 + 500 * (i + 1)),
];

/** The share of a disk choices in percent, automatic (0) first. */
const PERCENT_STEPS: readonly number[] = [0, ...Array.from({ length: 19 }, (_, i) => 5 * (i + 1))];

/** The free space to leave choices in GB, automatic (0) first. */
const FREE_GB: readonly number[] = [0, 5, 10, 20, 50, 100, 200, 300, 500, 1000, 2000];

/** A size in GB as the sliders show it. */
const gbText = (gb: number): string =>
  gb >= 1000 ? `${String(gb / 1000)} TB` : `${String(Math.round(gb))} GB`;

/** The stop of a slider a value is at, or nearest to (a value set elsewhere). */
function stepOf(steps: readonly number[], v: number, auto: number): number {
  const at = (x: number): number => (x === 0 ? auto : x);
  let best = 0;
  steps.forEach((x, i) => {
    if (Math.abs(at(x) - at(v)) < Math.abs(at(steps[best] ?? 0) - at(v))) {
      best = i;
    }
  });
  return v === 0 ? Math.max(0, steps.indexOf(0)) : best;
}

interface Page {
  id: string;
  name: string;
  /** What the page is for, under its heading. */
  note?: string;
  rows: readonly Row[];
}

/** The puzzle types of "(Only: …)": Normal Burrs is every type but Sliding and Stacking. */
const BURRS = 'Normal Burrs';
const SLIDING = 'Sliding';
const STACKING = 'Stacking';

/** The puzzle types of "(Only: …)" a box shows on: none when it shows on all. */
function onlyOf(shows: readonly PuzzleKind[]): string | undefined {
  const names = [
    ...new Set(shows.map((k) => (k === 'sliding' ? SLIDING : k === 'stacking' ? STACKING : BURRS))),
  ];
  return names.length === 3 ? undefined : names.join(', ');
}

/** The Search Options' boxes the page sets, in the Solver card's order (solver/boxes.ts). */
const SEARCH_BOX_ROWS: readonly Row[] = SETTING_BOXES.map((b) => {
  const only = onlyOf(b.shows);
  return {
    k: optKey(b.name),
    t: LABEL[b.name],
    d: TIP[b.name],
    type: 'sw' as const,
    ...(only === undefined ? {} : { only }),
  };
});

const SET: readonly Page[] = [
  {
    id: 'general',
    name: 'General',
    rows: [
      {
        k: 'density',
        t: 'Interface density',
        d: 'Standard is the default. Compact is Standard with shorter rows in the scrolling lists (shapes, problems, solutions), so about twice as many fit, and on the Shapes tab each control on one line (its icon beside its caption) with tighter spacing and the action buttons’ descriptions in their tooltips. Minimal shows icons without captions, moves helper text into tooltips, and hides the viewport toolbar until you point at the bottom of the 3D view. Every function stays available in all three, and the text keeps its size (Font size sets it).',
        type: 'seg',
      },
      {
        k: 'fontSize',
        t: 'Font size',
        d: 'The size of the text throughout the interface. Medium is the default; Small is about 2 points smaller and Large about 2 points larger. The text keeps its size in every interface density.',
        type: 'seg',
      },
      {
        k: 'sidebar',
        t: 'Sidebar width',
        d: `Variable (the default) widens the side cards as the window grows past 1600 pixels: each card and the 3D view take a third of the extra width, until a card is ${String(SIDE_MAX)} pixels wide; the right card is always 10% wider than the left. Static keeps the left and right side cards at the widths you choose.`,
        type: 'seg',
      },
      {
        t: 'Sidebar sizes',
        d: `The widths of the left and right side cards, in pixels, from ${String(SIDE_MIN)} to ${String(SIDE_MAX)}.`,
        type: 'widths',
        when: () => prefs.sidebar === 'Static',
      },
      {
        k: 'tabsAt',
        t: 'Main tab bar location',
        d: 'Where the Shapes, Puzzle, Solver and Play tabs are: Top centers them in the top bar, beside the puzzle’s name; Left keeps them in a rail down the left side of the window.',
        type: 'seg',
      },
      {
        k: 'theme',
        t: 'Theme',
        d: 'Light, Dark, or System. System follows the operating system’s light/dark choice when the OS provides one, otherwise Light.',
        type: 'seg',
      },
      {
        k: 'topBar',
        t: 'Top bar theme',
        d: 'Colorful puts the red, green and blue of the X, Y and Z axes behind the ShapeLogic name, fading into the bar, and gives each tab its own color: Shapes green, Puzzle blue, Solver red. Boring keeps the bar plain, with a small colored square beside the name.',
        type: 'seg',
      },
      {
        k: 'undo',
        t: 'Undo history depth',
        d: 'Number of undo steps kept in memory. Higher values use more RAM for large puzzles.',
        type: 'select',
        opts: [25, 50, 100, 200, 500],
      },
      {
        k: 'tips',
        t: 'Show tooltips',
        d: 'Show short help text when the mouse rests on buttons and other controls.',
        type: 'sw',
      },
      {
        k: 'updates',
        t: 'Check for updates at startup',
        d: 'Ask GitHub once each time ShapeLogic starts whether a newer version is out, and say so if it is. You can also check any time by selecting "Check for Updates…" in the main dropdown menu.',
        type: 'sw',
      },
      {
        k: 'debugLog',
        t: 'Debug logging',
        d: 'Adds detailed lines to the log file (View ▸ Log File Manager…) to help find the cause of a problem. For sliding solves, each level the search finishes: how deep both ends are, the arrangements visited, the disk used against its allowance and the space free; each save of the search and the files it names; and what a saved search holds when it is carried on. With it on, the log may grow to 100 MB before it is compressed (20 MB with it off). Turning it off keeps the newest 100 lines in the log and the 20 MB before them, compressed; the rest of the log is deleted.',
        type: 'sw',
      },
      {
        t: 'Cache folder',
        d: 'Where the solver keeps its cache data, which can take a lot of disk space: the files a sliding search writes once it outgrows its memory, and the saved searches of sliding and stacking puzzles that Continue carries on, in a sliding and a panex folder. By default it is ShapeLogic’s folder in your system’s application data folder. Choose Folder… makes a ShapeLogic folder in the folder you choose to hold it, and checks at once that it can write there. If the cache folder in use holds data, you are asked whether to move it to the new folder or delete it and start clean. It can’t be changed while a solve runs. Use Default goes back to the default folder; Reset section and Restore all defaults leave the cache folder as it is.',
        type: 'cache',
        when: () => cacheInfo !== null,
      },
      {
        t: 'Offload folder',
        d: 'A folder on another disk, a NAS or an external drive say, for the older moves of the sliding searches, so that the cache folder’s disk keeps its room for the moves a search is working on. A search that keeps every move moves the moves it keeps only to trace its solution back there once they are 4 moves old: copied, checked, then deleted from the cache folder. What a search compares against stays in the cache folder, so a slow network costs little: a 1 Gb network carries many times what a search writes. When the cache folder’s disk is short, the search waits for the moves to catch up. At the end the solution is traced back through the moves there, which takes a while over a network. A paused search remembers where each move is: Continue reads them there, and while the folder is not connected it waits, kept, until it is. A search that keeps only its newest moves has no older moves to move there while the cache folder’s disk has room (see Solver ▸ Use it when the cache disk is full). Choose Folder… makes a ShapeLogic folder in the folder you choose; Turn Off keeps what is there for the searches that moved it. How much it may take is under Solver ▸ Disk space. The Cache Manager lists and deletes what it holds with its search.',
        type: 'offload',
        when: () => offloadInfo !== null,
      },
    ],
  },
  {
    id: 'grid',
    name: 'Grid editor',
    rows: [
      {
        k: 'gridPlane',
        t: 'Grid plane',
        d: 'The plane the voxel editor’s grid starts in: the XY, XZ and YZ buttons above the grid. XY shows the shape in layers along Z, XZ in layers along Y, YZ in layers along X. The grid is set to it when a puzzle is opened or made, and when you change it here; the buttons still switch the plane at any time. Grids other than cubes have only XY.',
        type: 'seg',
      },
      {
        t: 'New shape size',
        d: `The size of a shape made with + New when no shape is selected, in X, Y and Z, as the size steppers count it (blocks on grids that size in blocks). Normal Burrs is the size on every grid but sliding; Sliding is the size on a sliding puzzle’s board. With a shape selected, + New copies that shape’s size. A disc of a stacking puzzle is always size 1. From 1 to ${String(NEW_SIZE_MAX)} in each direction.`,
        type: 'xyz',
        sets: [
          { name: 'Normal Burrs', k: ['newX', 'newY', 'newZ'] },
          { name: 'Sliding', k: ['slideX', 'slideY', 'slideZ'] },
        ],
      },
      {
        k: 'boardColorLight',
        t: 'Sliding board color, Light theme',
        d: 'The color of a sliding puzzle’s boards (its start and goal shapes) in the Light theme, in the shapes list, the 2D editor and the 3D view. A board that has not been given a color of its own follows the theme: it takes this color in the Light theme and the Dark theme’s color in the Dark theme. A board you color with the pencil in the voxel editor keeps its color.',
        type: 'color',
      },
      {
        k: 'boardColorDark',
        t: 'Sliding board color, Dark theme',
        d: 'The color of a sliding puzzle’s boards in the Dark theme. See the Light theme’s setting.',
        type: 'color',
      },
      {
        k: 'hintLayer',
        t: 'Hinted layer',
        d: 'The voxel editor shows faintly where the shape has cells in a layer next to the one you edit, so you can see what you build on: a pale fill in the shape’s color under the edited layer’s cells. Below hints the layer under it (the original’s), Above the layer over it. In the XZ and YZ planes the layers are along Y and X. The bottom layer has nothing below it, and the top nothing above.',
        type: 'seg',
        group: 'Voxel hint layer',
      },
    ],
  },
  {
    id: 'view',
    name: '3D view',
    rows: [
      {
        k: 'cube',
        t: 'Show view cube',
        d: 'Display the 3D orientation cube in the corner of the 3D preview. Click it to snap to a face, edge, or corner view.',
        type: 'sw',
      },
      {
        k: 'rev',
        t: 'Reverse scroll zoom direction',
        d: 'Reverse the direction of the preview zoom when the mouse wheel is used.',
        type: 'sw',
      },
      {
        k: 'rot',
        t: 'Rotation method',
        d: 'Free Spin has no limits: the shape turns whichever way you drag it, as far as you like, and can end up upside down (the original’s arc-ball). Top Up spins the shape around its vertical axis without limit, but tilts it only until you look straight down or straight up, so it never turns upside down. The vertical axis is the one Z axis direction stands up.',
        type: 'seg',
      },
      {
        k: 'zAxis',
        t: 'Z axis direction',
        d: 'Which way the axes point in the home view (the view cube’s house, or Home) and in the first view when the app starts. Z Toward: X across, Y up, Z coming toward you. Z Up: X across, Z up, Y going away from you. The home view looks from a little above and to one side. A stacking puzzle always stands its stack up.',
        type: 'seg',
      },
      {
        k: 'lights',
        t: 'Lighting',
        d: 'Light the 3D preview so pieces look solid and shaded. Turn off for a flatter, unlit appearance.',
        type: 'sw',
      },
      {
        k: 'fade',
        t: 'Fade out removed pieces',
        d: 'During a disassembly animation, pieces that have been removed fade away instead of vanishing at once.',
        type: 'sw',
      },
      {
        k: 'labelCharsPerVoxel',
        t: 'Piece label length',
        d: `How many characters of each shape’s label the Solver’s Show Piece Labels (Display ▸ Labels) draws for each voxel of a piece’s width; the rest is cut off. The label sits on the piece’s widest layer (the lowest, when several are as wide), in the middle. Unlimited draws the whole label, on a new line every ${String(LABEL_LINE_PER_VOXEL)} characters per voxel.`,
        type: 'steps',
        steps: () => [...Array.from({ length: LABEL_CHARS_MAX }, (_, i) => i + 1), 0],
        label: (v) =>
          v === 0 ? 'Unlimited' : `${String(v)} ${v === 1 ? 'character' : 'characters'} per voxel`,
      },
    ],
  },
  {
    id: 'perf',
    name: 'Solver',
    rows: [
      {
        k: 'threads',
        t: 'Worker threads',
        d: 'Threads used for assembling and disassembling. Both stages share this pool, so raising it speeds up both.',
        type: 'slider',
        min: 1,
      },
      {
        k: 'memGB',
        t: 'Search memory',
        d: 'The memory sliding and stacking searches may fill with the arrangements they have found. Searches running at the same time share it equally: each gets a smaller part when another starts, and a larger one again when one ends. Automatic (the bold tick) is half of this computer’s memory. More lets a large search go further; the choices go up in steps of 2 GB to 4 GB less than the memory, and above three quarters of it the computer may become slow or unstable while a search runs. The Sliding Puzzle Solver keeps older moves on disk, so a smaller part only slows it down; a stacking search that outgrows its part stops, and a Panex search can be carried on with Continue once the others have finished.',
        type: 'steps',
        steps: memorySteps,
        label: (v) => (v === 0 ? `${gbText(autoMemoryGB())} (automatic)` : gbText(v)),
        ticks: true,
        warn: memoryWarn,
        group: 'Memory',
      },
      {
        k: 'slideDiskBy',
        t: 'Sliding disk limit',
        d: 'How the disk the Sliding Puzzle Solver may fill in your cache folder is held: Size, an amount of GB; Share, a percentage of that disk’s size; Free space, as much as it likes while it leaves that much free on the disk. Either way the search stops, saved, before the disk is full, and Continue carries it on once there is room.',
        type: 'seg',
        group: 'Disk space',
      },
      {
        k: 'slideDiskGB',
        t: 'Sliding disk space',
        d: 'The disk the Sliding Puzzle Solver may fill with older moves while it runs, in your cache folder; the files go when the search ends. Automatic is half the free space, at most 200 GB. A larger choice is held to what the disk has free, less a little room for everything else, so the search stops before the disk is full.',
        type: 'steps',
        steps: () => DISK_GB,
        label: (v) =>
          v === 0 ? 'Automatic' : v === FREE_SPACE_GB ? 'As much as the disk has' : gbText(v),
        ticks: true,
        when: () => prefs.slideDiskBy === 'Size',
      },
      {
        k: 'slideDiskPercent',
        t: 'Sliding disk share',
        d: 'The most the Sliding Puzzle Solver may fill in your cache folder, as a percentage of that disk’s size. It is held to what the disk has free, less a little room for everything else. Automatic is half the free space, at most 200 GB.',
        type: 'steps',
        steps: () => PERCENT_STEPS,
        label: (v) => (v === 0 ? 'Automatic' : `${String(v)}% of the disk`),
        ticks: true,
        when: () => prefs.slideDiskBy === 'Share',
      },
      {
        k: 'slideMinFreeGB',
        t: 'Sliding free space to leave',
        d: 'The free space the Sliding Puzzle Solver leaves on your cache folder’s disk: it may fill the rest, and stops, saved, before less than this is free (and the room its next move needs). Automatic leaves 100 MB and the room it needs.',
        type: 'steps',
        steps: () => FREE_GB,
        label: (v) => (v === 0 ? 'Automatic' : `${gbText(v)} free`),
        ticks: true,
        when: () => prefs.slideDiskBy === 'Free space',
      },
      {
        k: 'offloadDiskBy',
        t: 'Offload disk limit',
        d: 'How the disk the older moves may fill in the offload folder (General ▸ Offload folder) is held: Size, an amount of GB; Share, a percentage of that disk’s size; Free space, the space they leave free there. When it is full, the older moves stay in the cache folder.',
        type: 'seg',
        when: () => offloadOn(),
      },
      {
        k: 'slideOffloadDiskGB',
        t: 'Offload disk space',
        d: 'The most the older moves may fill in the offload folder. Automatic lets them fill its disk but 2 GB or a twentieth of what it had free.',
        type: 'steps',
        steps: () => DISK_GB,
        label: (v) => (v === 0 ? 'Automatic' : gbText(v)),
        ticks: true,
        when: () => offloadOn() && prefs.offloadDiskBy === 'Size',
      },
      {
        k: 'slideOffloadDiskPercent',
        t: 'Offload disk share',
        d: 'The most the older moves may fill in the offload folder, as a percentage of that disk’s size. Automatic lets them fill its disk but 2 GB or a twentieth of what it had free.',
        type: 'steps',
        steps: () => PERCENT_STEPS,
        label: (v) => (v === 0 ? 'Automatic' : `${String(v)}% of the disk`),
        ticks: true,
        when: () => offloadOn() && prefs.offloadDiskBy === 'Share',
      },
      {
        k: 'slideOffloadMinFreeGB',
        t: 'Offload free space to leave',
        d: 'The free space the older moves leave on the offload folder’s disk. Automatic leaves 2 GB or a twentieth of what it had free.',
        type: 'steps',
        steps: () => FREE_GB,
        label: (v) => (v === 0 ? 'Automatic' : `${gbText(v)} free`),
        ticks: true,
        when: () => offloadOn() && prefs.offloadDiskBy === 'Free space',
      },
      {
        k: 'slideOffloadWhenFull',
        t: 'Use it when the cache disk is full',
        d: 'A sliding search that keeps only its newest moves reads all of them at every move, so none goes to the offload folder while the cache folder’s disk has room. On: when that disk has no room for the next move, the older of them go to the offload folder and are read there, and the search goes on, slower (about 1.5 to 2 times over a 1 Gb network share; little slower on a fast drive). Off: the search stops, saved, and the Solver offers this then.',
        type: 'sw',
        when: () => offloadOn(),
      },
      {
        k: 'panexDiskGB',
        t: 'Stacking disk space',
        d: 'The disk a stacking search (the Panex Solver) may take for the levels it saves, so Pause and Continue can carry it on. Automatic is half the free space, at most 200 GB. Less disk never stops the search, but keeps fewer levels, so finding the path at the end takes longer. A larger choice is held to what the disk has free.',
        type: 'steps',
        steps: () => DISK_GB,
        label: (v) => (v === 0 ? 'Automatic' : gbText(v)),
        ticks: true,
      },
      {
        k: 'slideWhenFull',
        t: 'When the disk fills',
        d: 'What a sliding search that keeps every move does when the cache folder’s disk has no room for its next move, even made in parts. Ask (the default): it stops, saved, and the Solver asks how to go on (Cache Disk Full): with the offload folder where it helps, by Free Disk and Continue, which goes on from there keeping only the newest moves and deletes the older ones (the solution has as many moves, but a start with no solution may never end), or as the relaxed puzzle where the board has one. Switch by itself: Free Disk and Continue is made without asking where it has the room; else the Solver asks.',
        type: 'seg',
        group: 'Sliding searches',
        only: SLIDING,
      },
      {
        k: 'slideNewestOnly',
        t: 'Keep only the newest moves from the first move',
        d: 'A new Solve of a sliding puzzle with Allow Nested Slides keeps only its newest moves from the first move: 3 at each end with optimized paths, 4 for a full search, in far less disk. The solution has as many moves as keeping every move would find, but a start with no solution may never end, and the path is found in two more small searches once the two ends meet. Off (the default), a search keeps every move while there is room, and its disk stop offers to go on keeping only the newest moves from there, which costs little: so turn this on only for a search known to be very long. A paused search goes on as it was saved, whatever this says.',
        type: 'sw',
        only: SLIDING,
      },
    ],
  },
  {
    id: 'search',
    name: 'Search Options',
    note: `These are the defaults for the <b>Search Options</b> shown in the Solver: what a problem starts with when it has saved none of its own. Changing an option on the Solver tab changes it for that problem only (it is saved with the puzzle), and leaves these defaults as they are. Where an option exists only for some puzzle types, they are named under it; ${BURRS} are every puzzle type but ${SLIDING} and ${STACKING}.`,
    rows: [
      {
        k: 'livePreview',
        t: LIVE_PREVIEW.label,
        d: `${LIVE_PREVIEW.tip}. One setting for every problem, not saved with the puzzle: the switch at the top of the Solver's Search Options is this one. Not on spheres, which have nothing to show.`,
        type: 'sw',
      },
      ...SEARCH_BOX_ROWS,
      {
        k: 'solverType',
        t: 'Solver type',
        d: 'The Solver type a problem starts with when it has none saved: Complete (ShapeLogic) or Fast (Crowell). A problem that saved its own keeps it. Sliding and stacking puzzles have solvers of their own.',
        type: 'seg',
        only: BURRS,
      },
      {
        k: 'optKeepEach',
        t: KEEP_EACH.label,
        d: `${KEEP_EACH.tip}. No problem saves this: the Solver starts with it each time ShapeLogic starts.`,
        type: 'num',
        step: 1,
      },
      {
        k: 'optKeepAtMost',
        t: KEEP_AT_MOST.label,
        d: `${KEEP_AT_MOST.tip}. No problem saves this: the Solver starts with it each time ShapeLogic starts.`,
        type: 'num',
        step: 10,
      },
    ],
  },
];

let page = 'general';
let query = '';
let store: Store | null = null;
/** The cache folder in use, from the main process; null until it says, or where there is none (the demo). */
let cacheInfo: CacheFolderInfo | null = null;
/** What the sliding searches take of the cache folder's disk; null until it says. */
let cacheUse: DiskUse | null = null;
/** The offload folder, from the main process; null until it says, or where there is none (the demo). */
let offloadInfo: OffloadFolderInfo | null = null;

/** Whether an offload folder is in use. */
const offloadOn = (): boolean => offloadInfo !== null && offloadInfo.folder !== null;

/** The machine's threads (the slider's end), from the engine. */
function maxThreads(): number {
  const info = store?.info;
  return Math.max(1, Math.min(info?.maxThreads ?? 32, info?.hardwareThreads ?? 32));
}

/** The threads shown: the engine's 0 is every hardware thread. */
function threadsShown(): number {
  return prefs.threads === 0 ? maxThreads() : prefs.threads;
}

/** A row's default, as the "Default:" line under its description says it. */
function defaultText(r: Row): string {
  const on = (k: keyof Prefs): string => String(DEFAULTS[k]);
  switch (r.type) {
    case 'sw':
      return DEFAULTS[r.k] === true ? 'On' : 'Off';
    case 'steps':
      return r.label(DEFAULTS[r.k] as number);
    case 'slider':
      return DEFAULTS[r.k] === 0 ? `${String(maxThreads())} (all)` : on(r.k);
    case 'xyz':
      return r.sets.map((x) => `${x.name} ${x.k.map(on).join(' × ')}`).join(', ');
    case 'widths':
      return WIDTHS.map(({ k, name }) => `${name} ${on(k)} px`).join(', ');
    case 'cache':
      return cacheInfo?.defaultFolder ?? 'ShapeLogic’s application data folder';
    case 'offload':
      return 'None';
    case 'color':
    case 'seg':
    case 'select':
    case 'num':
      return on(r.k);
  }
}

/** The description with the default under it. */
const descHtml = (r: Row): string =>
  `<span>${esc(r.d)}</span><span class="def">Default: ${esc(defaultText(r))}</span>`;

/** The row's name with, under it, the puzzle types that have the setting when not all do. */
const nameHtml = (r: Row): string =>
  `<b>${esc(r.t)}</b>${r.only === undefined ? '' : `<em class="only">(Only: ${esc(r.only)})</em>`}`;

/** A disk's use in words: "Sliding searches: 12 GB · 418 GB free of 2 TB". */
function useText(what: string, u: DiskUse): string {
  const room =
    u.free === null
      ? ''
      : ` · ${sizeText(u.free)} free${u.size === null ? '' : ` of ${sizeText(u.size)}`}`;
  return `${what}: ${sizeText(u.used)}${room}`;
}

/** The offload folder's row: the folder in use (or none), what it holds, its buttons. */
function offloadRowHtml(r: Row): string {
  const info = offloadInfo;
  const on = info !== null && info.folder !== null;
  const path = !on
    ? '<small>In use</small><code>None</code>'
    : `<small>In use</small><code>${esc(info.folder ?? '')}</code>`;
  const state = !on
    ? ''
    : info.use !== null
      ? `<small class="cacheuse">${esc(useText('Older moves there', info.use))}</small>`
      : `<small class="cacheuse warn">${esc(info.present ? 'Reading what it holds…' : 'Not connected: no moves go there until it is, and a paused search with moves there waits for it.')}</small>`;
  return `<div class="setrow under"><div class="t">${nameHtml(r)}${descHtml(r)}</div><div class="cachefolder"><div class="offpaths">${path}${state}</div><div class="cachebt"><button class="btn sm" data-offload="choose" title="Choose a folder on another disk for the older moves of the sliding searches">Choose Folder…</button><button class="btn sm" data-offload="off" title="${esc(on ? 'Move no more older moves to the offload folder (what is there stays for the searches that moved it)' : 'No offload folder is in use')}" ${on ? '' : 'disabled'}>Turn Off</button></div></div></div>`;
}

/** The cache folder's row: the folder in use, under it its buttons. */
function cacheRowHtml(r: Row): string {
  const info = cacheInfo;
  const path =
    info === null
      ? ''
      : `<small>In use</small><code>${esc(info.custom ?? info.defaultFolder)}</code>${cacheUse === null ? '' : `<small class="cacheuse">${esc(useText('Sliding searches', cacheUse))}</small>`}`;
  const isDefault = info?.custom === null;
  return `<div class="setrow under"><div class="t">${nameHtml(r)}${descHtml(r)}</div><div class="cachefolder"><div class="cachepaths">${path}</div><div class="cachebt"><button class="btn sm" data-cache="choose" title="Choose the folder to keep the cache data in">Choose Folder…</button><button class="btn sm" data-cache="default" title="${esc(isDefault ? 'The default cache folder is in use' : 'Go back to the default cache folder')}" ${isDefault ? 'disabled' : ''}>Use Default</button></div></div></div>`;
}

function rowHtml(r: Row): string {
  if (r.type === 'cache') {
    return cacheRowHtml(r);
  }
  if (r.type === 'offload') {
    return offloadRowHtml(r);
  }
  if (r.type === 'num') {
    const what = r.t.toLowerCase();
    return `<div class="setrow"><div class="t">${nameHtml(r)}${descHtml(r)}</div>${stepperHtml({
      key: r.k,
      value: prefs[r.k],
      ...rangeOf(r.k),
      step: r.step,
      less: `Decrease ${what} by ${String(r.step)}`,
      more: `Increase ${what} by ${String(r.step)}`,
      label: r.t,
      tip: r.d,
    })}</div>`;
  }
  if (r.type === 'widths') {
    const steps = WIDTHS.map(({ k, name }) =>
      stepperHtml({
        key: k,
        value: prefs[k],
        ...rangeOf(k),
        step: WIDTH_STEP,
        less: `Narrow the ${name.toLowerCase()} side card`,
        more: `Widen the ${name.toLowerCase()} side card`,
        label: `${name} sidebar width`,
        tip: `Type the ${name.toLowerCase()} side card’s width in pixels`,
      }),
    );
    const sets = WIDTHS.map(
      (x, i) => `<small>${esc(x.name)}</small><div class="size3">${steps[i] ?? ''}</div>`,
    ).join('');
    return `<div class="setrow"><div class="t"><b>${esc(r.t)}</b>${descHtml(r)}</div><div class="xyzsets">${sets}</div></div>`;
  }
  if (r.type === 'xyz') {
    const sets = r.sets
      .map((x) => {
        const steps = x.k
          .map((k, i) => {
            const a = 'XYZ'[i] ?? '';
            return stepperHtml({
              key: k,
              value: prefs[k],
              ...rangeOf(k),
              less: `Decrease ${a}`,
              more: `Increase ${a}`,
              label: `${r.t} ${x.name} ${a}`,
              tip: `Type the size in ${a}`,
              axis: a,
            });
          })
          .join('');
        return `<small>${esc(x.name)}</small><div class="size3">${steps}</div>`;
      })
      .join('');
    return `<div class="setrow"><div class="t"><b>${esc(r.t)}</b>${descHtml(r)}</div><div class="xyzsets">${sets}</div></div>`;
  }
  const v = prefs[r.k];
  let c = '';
  switch (r.type) {
    case 'color':
      c = `<button class="swatch" data-color="${r.k}" aria-label="${esc(r.t)}" title="Pick the color: ${esc(String(v))}" style="width:60px;height:28px;border-radius:6px;border:1px solid var(--line2);cursor:pointer;background:${esc(String(v))}"></button>`;
      break;
    case 'sw':
      c = switchHtml({ on: v === true, tip: r.d, label: r.t, data: { k: r.k } });
      break;
    case 'select': {
      const opts = r.opts.includes(v as number)
        ? r.opts
        : [...r.opts, v as number].sort((a, b) => a - b);
      c = `<select class="dd" data-k="${r.k}" aria-label="${esc(r.t)}" title="${esc(r.d)}">${opts.map((o) => `<option value="${o}" ${o === v ? 'selected' : ''}>${o}</option>`).join('')}</select>`;
      break;
    }
    case 'steps': {
      const steps = r.steps();
      const auto = r.k === 'memGB' ? autoMemoryGB() : 0;
      const n = v as number;
      if (r.ticks === true) {
        const warn = r.warn?.(n) ?? '';
        const at = stepOf(steps, n, auto);
        const pct = steps.length > 1 ? (at / (steps.length - 1)) * 100 : 0;
        // the value over the slider, the tick marks and the warning under it
        c = `<div class="rangebox"><b>${esc(r.label(n))}</b><input type="range" min="0" max="${String(steps.length - 1)}" step="1" value="${String(at)}" data-k="${r.k}" data-steps="${steps.join(',')}" aria-label="${esc(r.t)}" aria-valuetext="${esc(r.label(n))}" title="${esc(r.d)}" style="--pct:${String(pct)}%"><div class="ticks" aria-hidden="true">${ticksHtml(steps)}</div><div class="rangewarn" role="status" ${warn === '' ? 'hidden' : ''}>${esc(warn)}</div></div>`;
        break;
      }
      c = `<div style="display:flex;align-items:center;gap:10px;width:260px"><input type="range" min="0" max="${String(steps.length - 1)}" step="1" value="${String(stepOf(steps, n, auto))}" data-k="${r.k}" data-steps="${steps.join(',')}" aria-label="${esc(r.t)}" aria-valuetext="${esc(r.label(n))}" title="${esc(r.d)}" style="flex:1;accent-color:var(--accent)"><b style="width:118px;text-align:right;white-space:nowrap">${esc(r.label(n))}</b></div>`;
      break;
    }
    case 'slider': {
      const shown = threadsShown();
      c = `<div style="display:flex;align-items:center;gap:10px;width:230px"><input type="range" min="${r.min}" max="${maxThreads()}" value="${shown}" data-k="${r.k}" aria-label="${esc(r.t)}" title="${esc(r.d)}" style="flex:1;accent-color:var(--accent)"><b style="width:26px;text-align:right">${shown}</b></div>`;
      break;
    }
    case 'seg':
      c = `<div class="seg">${choicesOf(r.k)
        .map(
          (o) =>
            `<button class="${o === v ? 'on' : ''}" data-k="${r.k}" data-o="${esc(o)}" aria-pressed="${o === v}" title="${esc(`${r.t}: ${o}`)}">${esc(o)}</button>`,
        )
        .join('')}</div>`;
      break;
  }
  // more than three choices do not fit beside the text: they go under it
  const under = r.type === 'seg' && choicesOf(r.k).length > 3;
  return `<div class="setrow${under ? ' under' : ''}"><div class="t">${nameHtml(r)}${descHtml(r)}</div>${c}</div>`;
}

/** Rows with the headings of their groups before them. */
function rowsHtml(rows: readonly Row[]): string {
  return rows
    .map(
      (r) =>
        (r.group === undefined ? '' : `<div class="setgrp">${esc(r.group)}</div>`) + rowHtml(r),
    )
    .join('');
}

/** Draws the dialog's navigation and page. */
export function renderSettings(): void {
  byId('setNav').innerHTML =
    SET.map(
      (p) =>
        `<button class="${query === '' && p.id === page ? 'on' : ''}" data-p="${p.id}" title="${esc(`Show the ${p.name} settings`)}">${esc(p.name)}</button>`,
    ).join('') +
    `<button class="${query === '' && page === 'keys' ? 'on' : ''}" data-p="keys" title="Show every keyboard shortcut">Keyboard shortcuts</button>`;
  let h = '';
  if (query !== '') {
    const q = query.toLowerCase();
    for (const p of SET) {
      const rs = p.rows.filter(
        (r) => shown(r) && `${r.t} ${r.only ?? ''} ${r.d}`.toLowerCase().includes(q),
      );
      if (rs.length > 0) {
        h += `<h3>${esc(p.name)}</h3>` + rowsHtml(rs);
      }
    }
    const hk = keysHtml(q);
    if (hk !== '') {
      h += '<h3>Keyboard shortcuts</h3>' + hk;
    }
    if (h === '') {
      h = `<div class="mute" style="padding:60px 0;text-align:center">No settings or shortcuts match “${esc(query)}”</div>`;
    }
  } else if (page === 'keys') {
    h =
      '<div class="pgh"><h3>Keyboard shortcuts</h3></div><div class="kbnote">Grouped by workspace. In the application this list lives in <b>Help ▸ Keyboard shortcuts</b> (F1). Keys act when focus is not in a text field; menu shortcuts (File, Edit, …) are shown in the menus.</div>' +
      keysHtml();
  } else {
    const p = SET.find((x) => x.id === page) ?? SET[0];
    if (p !== undefined) {
      h =
        `<div class="pgh"><h3>${esc(p.name)}</h3><button class="btn sm" data-reset="${p.id}" title="Restore this section’s settings to their default values">Reset section</button></div>` +
        (p.note === undefined ? '' : `<div class="kbnote" id="setNote">${p.note}</div>`) +
        rowsHtml(p.rows.filter(shown));
    }
  }
  byId('setPg').innerHTML = h;
}

/** Whether the dialog is open. */
export function settingsOpen(): boolean {
  return byId('scrim').classList.contains('show');
}

let returnFocus: HTMLElement | null = null;

/** Opens the dialog, on a page if given (`perf`: Solver, with the disk's rows). */
export function openSettings(on?: 'keys' | 'perf'): void {
  if (on !== undefined) {
    page = on;
    query = '';
    byId<HTMLInputElement>('setSearch').value = '';
  }
  if (!settingsOpen()) {
    returnFocus = document.activeElement instanceof HTMLElement ? document.activeElement : null;
  }
  closePop();
  byId('scrim').classList.add('show');
  renderSettings();
  byId('setSearch').focus();
  // what the folders take of their disks now
  refreshStorage().catch((e: unknown) => {
    reportError(e, 'The offload folder could not be read');
  });
}

/** Closes the dialog; the focus goes back where it was. */
export function closeSettings(): void {
  byId('scrim').classList.remove('show');
  if (returnFocus !== null && returnFocus !== document.body && returnFocus.isConnected) {
    returnFocus.focus();
  } else {
    // nothing had the focus: it must not stay in the hidden dialog's
    // search field, where every key counts as typing
    const active = document.activeElement;
    if (active instanceof HTMLElement && byId('scrim').contains(active)) {
      active.blur();
    }
  }
  returnFocus = null;
}

/** Applies a change of settings, sending the engine's to the engine. */
function change(c: Partial<Prefs>): void {
  setPrefs(c);
  renderSettings();
  const engine = engineSettingsOf(c);
  if (store !== null && Object.keys(engine).length > 0) {
    store.setEngineSettings(engine).catch((e: unknown) => {
      reportError(e, 'The setting was not taken');
    });
  }
}

/** The cache folder in use, in words. */
const cacheName = (info: CacheFolderInfo | null): string =>
  info === null ? 'the cache folder in use' : (info.custom ?? info.defaultFolder);

/** Asks the main process for the cache folder in use again, and shows it. */
async function refreshCache(): Promise<void> {
  cacheInfo = await window.slApp.cacheFolder();
  if (settingsOpen()) {
    renderSettings();
  }
}

/** Asks the main process for the offload folder and what both folders take of their disks, and shows them. */
async function refreshStorage(): Promise<void> {
  const [info, use] = await Promise.all([window.slApp.offloadFolder(), window.slApp.cacheUse()]);
  offloadInfo = info;
  cacheUse = use;
  if (settingsOpen()) {
    renderSettings();
  }
}

/**
 * Chooses the offload folder in the folder dialog, or (`off`) turns it off.
 * True when a folder is in use now that was chosen.
 */
async function changeOffload(off: boolean): Promise<boolean> {
  const c = await window.slApp.chooseOffloadFolder(off);
  switch (c.status) {
    case 'canceled':
      return false;
    case 'invalid':
      tell(`The offload folder cannot be used: ${c.error} (${c.folder}).`);
      return false;
    case 'done':
      offloadInfo = c.info;
      if (settingsOpen()) {
        renderSettings();
      }
      flash(
        c.info.folder === null
          ? 'No offload folder: the older moves stay in the cache folder'
          : `The offload folder is now ${c.info.folder}`,
      );
      return c.info.folder !== null;
  }
}

/**
 * The offload folder chosen in the folder dialog (the Solver's offer when a
 * sliding search's next move does not fit the cache disk, decision 0054):
 * true when one is in use now.
 */
export function chooseOffloadFolder(): Promise<boolean> {
  return changeOffload(false);
}

/**
 * Turns on "Use it when the cache disk is full" (slideOffloadWhenFull,
 * decision 0054), resolved once the engine has it, so that a Continue after
 * it searches with it.
 */
export async function useOffloadWhenFull(): Promise<void> {
  setPrefs({ slideOffloadWhenFull: true });
  if (settingsOpen()) {
    renderSettings();
  }
  if (store !== null) {
    await store.setEngineSettings({ slideOffloadWhenFull: true });
  }
}

/**
 * Changes the cache folder: the folder dialog (or the defaults), the new
 * folder made and written at once, then, when the folders in use hold
 * data, whether to move it there or delete it and start clean. True when
 * the cache folder is another now.
 */
async function changeCache(useDefault: boolean): Promise<boolean> {
  const app = window.slApp;
  const c = await app.chooseCacheFolder(useDefault);
  switch (c.status) {
    case 'canceled':
    case 'same':
      return false;
    case 'busy':
      tell(c.reason);
      return false;
    case 'invalid':
      tell(
        `The new cache destination is invalid: ${c.error} (${c.folder}). ShapeLogic keeps using ${cacheName(cacheInfo)}.`,
      );
      return false;
    case 'ready':
      break;
  }
  let action: CacheAction = 'move';
  if (c.found !== '') {
    const k = await askChoice(
      'cacheData',
      'Cache Data Found',
      `${cacheName(cacheInfo).replace(/^the/, 'The')} holds ${c.found}.\n\nMove it to ${c.folder}, or delete it and start clean there?`,
      [
        { key: 'cancel', label: 'Cancel', tip: 'Keep the cache folder in use and its data' },
        {
          key: 'purge',
          label: 'Delete and Start Clean',
          kind: 'danger',
          tip: 'Delete the cache data, and use the new folder from empty',
        },
        {
          key: 'move',
          label: 'Move Data',
          kind: 'pri',
          default: true,
          tip: 'Move the cache data to the new folder, and use it',
        },
      ],
    );
    action = k === 'move' || k === 'purge' ? k : 'cancel';
  }
  if (action === 'move' && c.found !== '') {
    void openDialog({
      id: 'cacheMoving',
      title: 'Moving Cache Data',
      body: `<p>Moving ${esc(c.found)} to ${esc(c.folder)}. On another disk this can take a while.</p>`,
      buttons: [],
      modalOnly: true,
    });
  }
  const r = await app.finishCacheFolder(action).finally(() => {
    closeDialog('cacheMoving');
  });
  if (!r.ok) {
    tell(`The cache folder was not changed: ${r.error}.`);
    await refreshCache();
    return false;
  }
  cacheInfo = r.info;
  if (settingsOpen()) {
    renderSettings();
  }
  if (action !== 'cancel') {
    flash(`The cache folder is now ${cacheName(r.info)}`);
  }
  return action !== 'cancel';
}

/**
 * Settings ▸ General ▸ Cache folder's Choose Folder…, for the solver's
 * question about a cache folder its search could not write (decision
 * 0028). True when the cache folder is another now.
 */
export function chooseCacheFolder(): Promise<boolean> {
  return changeCache(false);
}

function defaultsOf(rows: readonly Row[]): Partial<Prefs> {
  return Object.fromEntries(rows.flatMap(keysOf).map((k) => [k, DEFAULTS[k]]));
}

/** Wires the dialog; the engine's settings come from the store. */
export function installSettings(s: Store): void {
  store = s;
  s.subscribe((c) => {
    if (c.kind === 'settings' && s.settings !== null) {
      setPrefs(prefsOfEngine(s.settings));
      if (settingsOpen()) {
        renderSettings();
      }
    }
  });
  refreshStorage().catch((e: unknown) => {
    reportError(e, 'The offload folder could not be read');
  });
  // the cache folder in use, and what the start found wrong with a folder chosen earlier
  refreshCache().then(
    () => {
      if (cacheInfo?.notice !== undefined) {
        tell(cacheInfo.notice);
      }
    },
    (e: unknown) => {
      reportError(e, 'The cache folder could not be read');
    },
  );
  byId('btnSettings').innerHTML = ic('gear');
  byId('setX').innerHTML = ic('close');
  byId('btnSettings').addEventListener('click', () => {
    openSettings();
  });
  byId('setX').addEventListener('click', closeSettings);
  byId('setDone').addEventListener('click', closeSettings);
  byId('scrim').addEventListener('mousedown', (e) => {
    if ((e.target as Element).id === 'scrim') {
      closeSettings();
    }
  });
  byId('setNav').addEventListener('click', (e) => {
    const b = (e.target as Element).closest<HTMLElement>('button');
    if (b === null) {
      return;
    }
    page = b.dataset.p ?? 'general';
    query = '';
    byId<HTMLInputElement>('setSearch').value = '';
    renderSettings();
  });
  byId('setSearch').addEventListener('input', () => {
    query = byId<HTMLInputElement>('setSearch').value.trim();
    renderSettings();
  });
  byId('setDefaults').addEventListener('click', () => {
    change(defaultsOf(SET.flatMap((p) => p.rows)));
  });
  const pg = byId('setPg');
  const toggle = (k: string): void => {
    const key = k as keyof Prefs;
    change({ [key]: prefs[key] !== true });
    pg.querySelector<HTMLElement>(`.switch[data-k="${k}"]`)?.focus();
  };
  pg.addEventListener('click', (e) => {
    const t = e.target as Element;
    const sw = t.closest<HTMLElement>('.switch');
    if (sw !== null) {
      toggle(sw.dataset.k ?? '');
      return;
    }
    const b = t.closest<HTMLElement>('button');
    if (b === null) {
      return;
    }
    if (b.dataset.offload !== undefined) {
      changeOffload(b.dataset.offload === 'off').catch((err: unknown) => {
        reportError(err, 'The offload folder was not changed');
      });
    } else if (b.dataset.cache !== undefined) {
      changeCache(b.dataset.cache === 'default').catch((err: unknown) => {
        closeDialog('cacheMoving');
        reportError(err, 'The cache folder was not changed');
      });
    } else if (b.dataset.color !== undefined) {
      const k = b.dataset.color as 'boardColorLight' | 'boardColorDark';
      openColorPicker(b, {
        rgb: prefs[k],
        onPick: (rgb) => {
          change({ [k]: rgb });
        },
        onDefault: () => {
          change({ [k]: DEFAULTS[k] });
        },
        isDefault: prefs[k] === DEFAULTS[k],
      });
    } else if (b.dataset.reset !== undefined) {
      const p = SET.find((x) => x.id === b.dataset.reset);
      if (p !== undefined) {
        change(defaultsOf(p.rows));
      }
    } else if (b.dataset.o !== undefined && b.dataset.k !== undefined) {
      const k = b.dataset.k;
      // a disk held another way: the others' limits off at the engine
      if (k === CACHE_DISK.by || k === OFFLOAD_DISK.by) {
        change(
          diskLimitChange(
            k === CACHE_DISK.by ? CACHE_DISK : OFFLOAD_DISK,
            b.dataset.o as DiskLimit,
          ),
        );
      } else {
        change({ [k]: b.dataset.o });
      }
    }
  });
  pg.addEventListener('change', (e) => {
    const t = e.target as HTMLInputElement | HTMLSelectElement;
    if (t.dataset.k !== undefined && t.dataset.steps !== undefined) {
      const steps = t.dataset.steps.split(',').map(Number);
      change({ [t.dataset.k]: steps[Number(t.value)] ?? 0 });
      return;
    }
    if (t.dataset.k !== undefined && (t.tagName === 'SELECT' || t.type === 'range')) {
      change({ [t.dataset.k]: Number(t.value) });
    }
  });
  pg.addEventListener('input', (e) => {
    const t = e.target as HTMLInputElement;
    if (t.type !== 'range' || t.nextElementSibling === null) {
      return;
    }
    const row = SET.flatMap((p) => p.rows).find((r) => r.type === 'steps' && r.k === t.dataset.k);
    if (row?.type === 'steps' && t.dataset.steps !== undefined) {
      // the size the stop stands for, before the change is applied
      const v = Number(t.dataset.steps.split(',')[Number(t.value)] ?? 0);
      const box = t.closest('.rangebox');
      (box?.querySelector('b') ?? t.nextElementSibling).textContent = row.label(v);
      t.setAttribute('aria-valuetext', row.label(v));
      if (box !== null) {
        t.style.setProperty('--pct', rangePct(t));
        const warn = box.querySelector<HTMLElement>('.rangewarn');
        if (warn !== null) {
          const text = row.warn?.(v) ?? '';
          warn.textContent = text;
          warn.hidden = text === '';
        }
      }
    } else {
      t.nextElementSibling.textContent = t.value;
    }
  });
  // the number rows, the widths and the new shape sizes: held to the settings' ranges
  wireSteppers(pg, {
    set: (k, v) => {
      change({ [k]: v });
    },
  });
  // the dialog keeps the keyboard: Tab cycles inside it
  byId('scrim').addEventListener('keydown', (e) => {
    if (e.key === 'Tab') {
      trapTab(byId('scrim'), e);
    }
  });
  addEscapeStep(ESC_ORDER.dialog, () => {
    if (!settingsOpen()) {
      return false;
    }
    closeSettings();
    return true;
  });
}
