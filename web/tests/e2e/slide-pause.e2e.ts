// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Pause question of a sliding solve
// (docs/PLAN_FINISHED/SLIDE-RESUME-PAUSE-PLAN.md, "The Pause question", "While
// a pause waits"): Pause on a move that would lose work asks Pause Now or
// at the End of the Move; Cancel goes on; at the End of the Move waits (the
// tag, Activity, the status line, the Pause button's tip, the Performance
// Analysis), ends paused one move further and Continue searches nothing
// again; Pause pressed while it waits asks again (Keep Waiting, Keep
// Searching, Pause Now); Abort while it waits; a move under the threshold,
// or in its last merge, pauses at once; the question's default on each side
// of its ratio. The apps run with SHAPELOGIC_PAUSE_ASK_SECONDS 0 (any work
// lost asks) unless a test needs the minute, on the fifteen with two tiles
// swapped, whose moves take seconds from about move 49 with two threads.
// Every wait is on the page's state: the move under way as the page heard
// it (#leftS[data-slide-move]), #leftS[data-pause-waits], the dialogs, the
// depth; the moves are seconds long, so a test presses Pause early in a
// move's expansion and has the rest of it to answer in.
//
// Closing the window during the search (steps 5.2 and 5.5): Cancel goes
// on; Close Now with Save closes at once, the file holding the solve one
// move short; at the End of the Move the banner over the stage counts on,
// the kept Save writes the file once the move has ended and the window
// closes, the file holding the solve one move further; a second close asks
// Keep Waiting, Close Now or Don't Close, and Don't Close keeps the window,
// the search going on past the move's end. A move losing a minute or less
// asks the short form (Cancel its default), and the file saved after Close
// carries the search on in another window. A quit with three windows: the
// first waits for its move, the second closes now, a Cancel in the third
// ends the quit, and the first closes itself when its move ends. Close at
// End of Move asks the pause at the end of the move before the
// unsaved-changes question, and Cancel there takes it back (Audit B's
// finding 4). A close's Save into a folder made read-only fails: after
// Close Now the window stays open, the error says so and names the move
// cut, and the search goes on, that move searched again; after Close at
// End of Move it goes on from the next move (Audit B's finding 1).
//
// The long search's switch (step 5.4): Use Less Disk, chosen from the
// notice (the page's longSearchAfter brings it at a second of Time used)
// early in a long move, waits for the end of that move: the flash, the
// Activity line, the tag and the Pause button say so, Pause meanwhile asks
// Pause Now or Keep Waiting, and at the move's end the search is carried
// on keeping only the newest moves from the move after it, with nothing
// searched again and no solve.pause asked. Meanwhile the Performance
// Analysis says the search switches at the move's end; Pause Now pauses at
// once and drops the switch; a close that waits for the same move holds
// the switch, and Don't Close lets it carry the search on. The run card's
// Switch row and its Change Choice, shown only while the switch waits: on
// the "1 to 8 Heart" of the website's challenge (the one board here with
// the relaxed puzzle whose moves take seconds) Continue as Relaxed changed
// to Use Less Disk, which then carries the search on, the box asked again
// closing by itself as the move ends; Keep Searching as Before takes the
// switch back, the search running on past the move; and Start Over, from a
// full search, begins a new search.
//
// The visited wait (a move expanded and waiting for its merge into the
// arrangements already seen) cannot be landed here: no fixture's merge
// outlasts its expansion by itself (the C++ case holds the merge to land
// it); its words are move-end-text.test.ts'.
//
// A pause keeps the work of the move it cuts short
// (SLIDE-PAUSE-KEEP-WORK-PLAN group D), losing only its flush's moment, so
// the questions above, which are about work a pause throws away, run with
// the engine's test switch SHAPELOGIC_TEST_SLIDE_KEEP_NOTHING (a pause
// keeps nothing, as before group D). Without it (D.8): Pause mid-move asks
// nothing whatever the move has run, the paused Details and the Cache and
// Autosave Files window say what is kept, Continue goes on with the move's
// count where it was, and Drop Half-Built Move there makes the move again;
// a Continue whose half-built move has not the room (the disk the search
// may take lowered) asks Cache Disk Full with Drop the Half-Built Move and
// Continue, which drops it and carries the search on.

import { chmodSync, copyFileSync, mkdirSync, rmSync } from 'node:fs';
import { basename, dirname, join, resolve } from 'node:path';

import { expect, test } from '@playwright/test';
import type { Locator, Page } from '@playwright/test';

import type { SolveProgress } from '../../src/engine/api.generated.ts';
import {
  answerDialogs,
  appOf,
  attr,
  BUILT,
  counted,
  ENGINE,
  engineCall,
  launch,
  menu,
  nextWindow,
  openFixture,
  openInEngine,
  readCallLog,
  ROOT,
  tmpLog,
  windowCount,
} from './app.ts';
import type { App, LoggedCall } from './app.ts';
import { dominoBox, runButton, runEnded, shownProblem, solverSettled, toSolver } from './solver.ts';

test.skip(ENGINE === null || !BUILT, 'needs the release engine and `npm run build`');

/** The fifteen with two tiles swapped: one start, searched far longer than any test. */
const FIFTEEN = 'sliding/slide_swapped_fifteen.xmpuzzle';

/** The first move that takes seconds with two threads (about 5 s alone; longer beside other tests). */
const LONG_MOVE = 49;

/**
 * "1 to 8 Heart" (the website's challenge puzzle): a board on a 6-cell grid
 * with the relaxed puzzle, nested slides stored with its problems; with
 * optimized paths its moves take seconds from about move 90 with two
 * threads, a full search's from about move 58. Opened as a copy in the
 * run's folder (solveFifteen's `fixture`).
 */
const HEART = resolve(ROOT, 'site/public/challenge/puzzles/heart8-v1.xmpuzzle');

/** The first move of the heart's that takes seconds with two threads, optimized paths (3 s alone). */
const HEART_LONG_MOVE = 90;

/** The same of a full search of the heart (3 s alone). */
const HEART_FULL_LONG_MOVE = 58;

type Move = NonNullable<SolveProgress['slideMove']>;

interface Run {
  a: App;
  page: Page;
  dir: string;
  log: string;
  problem: string;
}

/**
 * The fifteen solved in an app of its own: two threads and 2 GB of search
 * memory, so that several tests side by side neither starve one another
 * nor fill the machine's memory, and the crash recovery journal an hour
 * away, so that its save points do not stop the runs (stage 4's). With
 * `saveAs`, the puzzle is saved under that name in the run's folder (its
 * own folders made) before the solve, so that a Save writes there and never
 * over the fixture.
 */
async function solveFifteen(
  pauseAskAfter?: number,
  saveAs?: string,
  more: {
    longSearchAfter?: number;
    nestedSlides?: boolean;
    /**
     * Another puzzle than the fifteen: its full path, opened as a copy in
     * the run's folder (a file opened by its path whose repairs are all
     * cleanups is saved as it opens, and the website's file must not be).
     */
    fixture?: string;
    /** The answer to Choose Search Type, on a board that fits a grid. */
    searchType?: 'full' | 'optimized';
    /** A pause keeps the work of the move it cuts short (without: the engine's KEEP_NOTHING switch). */
    keepWork?: boolean;
  } = {},
): Promise<Run> {
  const { dir, log } = tmpLog();
  const a = await launch({
    callLog: log,
    autosave: 3600,
    ...(more.keepWork === true ? {} : { env: { SHAPELOGIC_TEST_SLIDE_KEEP_NOTHING: '1' } }),
    ...(pauseAskAfter === undefined ? {} : { pauseAskAfter }),
    ...(more.longSearchAfter === undefined ? {} : { longSearchAfter: more.longSearchAfter }),
  });
  const page = a.page;
  let fixture = FIFTEEN;
  if (more.fixture !== undefined) {
    fixture = join(dir, basename(more.fixture));
    copyFileSync(more.fixture, fixture);
  }
  await openFixture(page, fixture);
  if (saveAs !== undefined) {
    mkdirSync(dirname(join(dir, saveAs)), { recursive: true });
    await answerDialogs(page, { save: join(dir, saveAs) });
    await menu(page, 'saveAs');
    await expect(page.locator('#fname')).toHaveText(basename(saveAs));
  }
  await startFifteen(page, more.nestedSlides === true, more.searchType);
  return { a, page, dir, log, problem: await shownProblem(page) };
}

/**
 * The fifteen (or the puzzle) open in a window started: two threads and 2
 * GB of search memory for its engine, Assemble and Disassemble, nested
 * slides where asked (left on where the problem has them), Choose Search
 * Type answered where it asks; the run under way.
 */
async function startFifteen(
  page: Page,
  nestedSlides = false,
  searchType?: 'full' | 'optimized',
): Promise<void> {
  await toSolver(page);
  await engineCall(page, 'settings.set', { threads: 2, searchMemoryGB: 2 });
  await page.click('#slvMode [data-m="dis"]');
  await expect(page.locator('#slvMode .mcard[data-m="dis"]')).toHaveClass(/on/);
  if (nestedSlides) {
    const nested = page.locator('#slvOpts [data-o="nestedSlides"]');
    if (!(await nested.isVisible())) {
      await page.click('#slvOptHead');
    }
    if ((await nested.getAttribute('aria-checked')) !== 'true') {
      await nested.click();
    }
    await expect(nested).toHaveAttribute('aria-checked', 'true');
  }
  await solverSettled(page);
  await runButton(page, 'start');
  if (searchType !== undefined) {
    await page.click(`#searchType [data-x="${searchType}"]`);
  }
  await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
}

/**
 * The app closed, its folder removed, after no call of the page was
 * refused (but those `allowed`, a refusal the test brought about).
 */
async function finish(r: Run, allowed: (c: LoggedCall) => boolean = () => false): Promise<void> {
  try {
    expect(readCallLog(r.log).filter((c) => counted(c) && !allowed(c))).toEqual([]);
  } finally {
    await r.a.close();
    rmSync(r.dir, { recursive: true, force: true });
  }
}

/** The move under way as the page last heard of it (the run's slideMove), or null. */
async function shownMove(page: Page): Promise<Move | null> {
  const v = await attr(page, '#leftS', 'data-slide-move');
  return v === '' ? null : (JSON.parse(v) as Move | null);
}

/** Waits until the page's move under way is one `ok` takes, and gives it. */
async function moveWhere(page: Page, what: string, ok: (m: Move) => boolean): Promise<Move> {
  const box: { m: Move | null } = { m: null };
  await expect
    .poll(
      async () => {
        const m = await shownMove(page);
        box.m = m !== null && ok(m) ? m : null;
        return box.m !== null;
      },
      { message: what, timeout: 200_000, intervals: [100] },
    )
    .toBe(true);
  if (box.m === null) {
    throw new Error(what);
  }
  return box.m;
}

/** A move from `from` on whose expansion is under way, at most `share` of it done: Pause would cut it. */
function cutting(from: number, share: number): (m: Move) => boolean {
  return (m) =>
    !m.made &&
    m.part >= 1 &&
    m.cut &&
    m.lostMs > 0 &&
    m.level >= from &&
    m.total > 0 &&
    m.done / m.total <= share;
}

/** The run's depth and arrangements scanned, as the engine has them. */
async function searched(r: Run): Promise<{ depth: number; searched: number; stage: string }> {
  const st = await engineCall<{ progress: SolveProgress }>(r.page, 'solve.status', {
    problem: r.problem,
  });
  return {
    depth: st.progress.searchDepth,
    searched: st.progress.searched,
    stage: st.progress.stage,
  };
}

/** The run paused, `depth` moves deep, as the engine and the Details line say. */
async function pausedAt(r: Run, depth: number): Promise<void> {
  await runEnded(r.page, 'paused');
  await expect(r.page.locator('#slvActivity')).toHaveText('Search paused');
  await expect(r.page.locator('#leftS')).toHaveAttribute('data-pause-waits', '0');
  expect((await searched(r)).depth).toBe(depth);
  await expect(r.page.locator('#slvDetails')).toContainText(
    new RegExp(`^${String(depth)} moves deep[.,]`),
  );
}

const QUESTION = '#moveEnd';
const PENDING = '#moveEndWait';

/** Pause pressed on a move that loses work: the question, asked about move `level`. */
async function askPause(page: Page, level: number): Promise<void> {
  await runButton(page, 'pause');
  const q = page.locator(QUESTION);
  await expect(q).toBeVisible();
  await expect(q.locator('h3')).toHaveText('Pause Now or at the End of the Move?');
  await expect(q).toContainText(`The search is on move ${String(level)}, which has run for`);
}

/** Pause at End of Move answered on move `level`: the pause waits, and every place says so. */
async function pauseAtEnd(page: Page, level: number): Promise<void> {
  await askPause(page, level);
  await page.click(`${QUESTION} [data-x="atEnd"]`);
  await expect(page.locator(QUESTION)).toHaveCount(0);
  await expect(page.locator('#leftS')).toHaveAttribute('data-pause-waits', '1');
}

/** Pause pressed while a pause waits for the end of move `level`: the question asked then. */
async function askPending(page: Page, level: number): Promise<void> {
  await runButton(page, 'pause');
  const q = page.locator(PENDING);
  await expect(q).toBeVisible();
  await expect(q.locator('h3')).toHaveText(`Pause Waiting for the End of Move ${String(level)}`);
  await expect(q).toContainText(
    'Keep Searching takes the pause back: the search goes on past the move’s end.',
  );
  // Keep Searching, Pause Now, Keep Waiting (the default)
  await expect(q.locator('[data-x]')).toHaveText(['Keep Searching', 'Pause Now', 'Keep Waiting']);
  await expect(q.locator('[data-x="keepWaiting"]')).toBeFocused();
}

test('Pause asks; Cancel goes on; Pause at End of Move waits, ends paused a move further, and Continue searches nothing again; then Pause Now cuts', async () => {
  test.setTimeout(400_000);
  const r = await solveFifteen(0);
  const page = r.page;
  try {
    // asked, the buttons left to right, the move's numbers in the words
    const first = await moveWhere(page, 'a long move expanding', cutting(LONG_MOVE, 0.5));
    await askPause(page, first.level);
    const q = page.locator(QUESTION);
    await expect(q.locator('[data-x]')).toHaveText(['Cancel', 'Pause Now', 'Pause at End of Move']);
    await expect(q).toContainText(
      `Pause at End of Move waits until move ${String(first.level)} is done, then pauses and saves it: Continue goes on from move ${String(first.level + 1)}, with nothing searched again.`,
    );
    await expect(q).toContainText(
      `is thrown away and searched again at Continue; the ${String(first.level - 1)} moves before it are kept.`,
    );

    // Cancel: nothing asked of the engine, the search goes on past the move
    await page.click(`${QUESTION} [data-x="cancel"]`);
    await expect(q).toHaveCount(0);
    await expect(page.locator('#leftS')).toHaveAttribute('data-pause-waits', '0');
    await moveWhere(page, 'the move after the canceled pause', (m) => m.level > first.level);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    expect(readCallLog(r.log).map((c) => c.method)).not.toContain('solve.pauseAtLevelEnd');

    // Pause at End of Move: the waiting shown on the card, Activity, the
    // status line, the problems list, the Pause button and the Performance Analysis
    const wait = await moveWhere(
      page,
      'a later long move expanding',
      cutting(first.level + 1, 0.5),
    );
    const level = String(wait.level);
    await pauseAtEnd(page, wait.level);
    const pausing = `Pausing at the end of move ${level}`;
    await expect(page.locator('#slvActivity')).toContainText(pausing);
    await expect(page.locator('#stText')).toContainText(`Activity: ${pausing}`);
    await expect(page.locator(`#slvProbs .row[data-id="${r.problem}"] .st`)).toHaveText(
      'solving, pausing at move end',
    );
    await expect(page.locator('#leftS [data-r="pause"]')).toHaveAttribute(
      'title',
      `A pause waits for the end of move ${level}; press for the choices`,
    );
    await expect(page.locator('#slvPerf tr.slv-perf-now.pending')).toHaveAttribute(
      'data-depth',
      level,
    );

    // paused at the move's end: flashed, as deep as that move, saved
    await expect(page.locator('#stText')).toHaveText(
      `Paused at the end of move ${level}: nothing will be searched again`,
      { timeout: 120_000 },
    );
    await pausedAt(r, wait.level);
    const kept = await searched(r);

    // Continue: the move after it is the first searched, the arrangements
    // already scanned kept
    await runButton(page, 'continue');
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    const next = await moveWhere(page, 'the first move after Continue', () => true);
    expect(next.level).toBe(wait.level + 1);
    const goes = await searched(r);
    expect(goes.depth).toBeGreaterThanOrEqual(wait.level);
    expect(goes.searched).toBeGreaterThanOrEqual(kept.searched);

    // Pause Now on a later move: cut, the depth as before it
    const cut = await moveWhere(
      page,
      'a move expanding after Continue',
      cutting(wait.level + 1, 0.5),
    );
    await askPause(page, cut.level);
    await page.click(`${QUESTION} [data-x="now"]`);
    await expect(page.locator(QUESTION)).toHaveCount(0);
    await pausedAt(r, cut.level - 1);
  } finally {
    await finish(r);
  }
});

test('Pause while a pause waits: Keep Waiting goes on waiting, Keep Searching goes on past the move’s end, Pause Now cuts', async () => {
  test.setTimeout(400_000);
  const r = await solveFifteen(0);
  const page = r.page;
  try {
    const wait = await moveWhere(page, 'a long move expanding', cutting(LONG_MOVE + 1, 0.3));
    await pauseAtEnd(page, wait.level);

    // Keep Waiting (Escape): still waiting
    await askPending(page, wait.level);
    await page.keyboard.press('Escape');
    await expect(page.locator(PENDING)).toHaveCount(0);
    await expect(page.locator('#leftS')).toHaveAttribute('data-pause-waits', '1');

    // Keep Searching: the pause taken back, the search goes on past the move's end
    await askPending(page, wait.level);
    await page.click(`${PENDING} [data-x="takeBack"]`);
    await expect(page.locator(PENDING)).toHaveCount(0);
    await expect(page.locator('#leftS')).toHaveAttribute('data-pause-waits', '0');
    await expect(page.locator('#slvActivity')).toHaveText(/^Search active/);
    await expect(page.locator(`#slvProbs .row[data-id="${r.problem}"] .st`)).toHaveText('solving');
    await moveWhere(page, 'the move after the one waited for', (m) => m.level > wait.level);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');

    // Pause at End of Move, then Pause Now: cut, the depth as before the move
    const cut = await moveWhere(page, 'a later long move expanding', cutting(wait.level + 1, 0.3));
    await pauseAtEnd(page, cut.level);
    await askPending(page, cut.level);
    await expect(page.locator(PENDING)).toContainText(
      'Pause Now pauses at once and throws away the',
    );
    await page.click(`${PENDING} [data-x="now"]`);
    await expect(page.locator(PENDING)).toHaveCount(0);
    await pausedAt(r, cut.level - 1);
  } finally {
    await finish(r);
  }
});

test('Abort while a pause waits for the end of the move: aborted, the waiting gone with the run', async () => {
  test.setTimeout(300_000);
  const r = await solveFifteen(0);
  const page = r.page;
  try {
    const wait = await moveWhere(page, 'a long move expanding', cutting(LONG_MOVE + 1, 0.3));
    await pauseAtEnd(page, wait.level);
    await runButton(page, 'abort');
    await page.locator('#confirm [data-x="ok"]').click();
    await runEnded(page, 'idle');
    await expect(page.locator('#leftS')).toHaveAttribute('data-pause-waits', '0');
    await expect(page.locator('#slvActivity')).not.toContainText('Pausing');
    await expect(page.locator(`#slvProbs .row[data-id="${r.problem}"]`)).not.toContainText(
      'pausing',
    );
    expect(
      await engineCall<{ state: string }>(page, 'solve.status', { problem: r.problem }),
    ).toMatchObject({ state: 'idle' });
  } finally {
    await finish(r);
  }
});

test('a move losing a minute or less pauses at once, without the question', async () => {
  test.setTimeout(300_000);
  // the app's own threshold (a minute): no move of the test comes near it
  const r = await solveFifteen();
  const page = r.page;
  try {
    const cut = await moveWhere(page, 'a long move expanding', cutting(LONG_MOVE, 0.5));
    await runButton(page, 'pause');
    // paused with no answer given: no question held it
    await pausedAt(r, cut.level - 1);
    await expect(page.locator(QUESTION)).toHaveCount(0);
  } finally {
    await finish(r);
  }
});

test('a move in its last merge loses nothing: Pause pauses without the question, once the merge is done', async () => {
  test.setTimeout(300_000);
  const r = await solveFifteen(0);
  const page = r.page;
  try {
    // expanded, only its last merge left (cut false, nothing lost), with
    // time enough before the next move begins
    const merging = await moveWhere(
      page,
      'a long move in its last merge',
      (m) =>
        !m.made &&
        m.part >= 1 &&
        !m.cut &&
        m.lostMs === 0 &&
        m.level >= LONG_MOVE &&
        m.leftMs !== null &&
        m.leftMs >= 1500,
    );
    await runButton(page, 'pause');
    await pausedAt(r, merging.level);
    await expect(page.locator(QUESTION)).toHaveCount(0);
  } finally {
    await finish(r);
  }
});

test('the question’s default: Pause Now when waiting would take far longer than the work it saves, else Pause at End of Move', async () => {
  test.setTimeout(400_000);
  const r = await solveFifteen(0);
  const page = r.page;
  const q = page.locator(QUESTION);
  try {
    // early in a move: its time left judged from the moves' growth, at least
    // twelve times the work so far (the ratio is eight). The question is
    // read from the page's last progress as Pause is pressed; a progress
    // that came between the read and the press may have moved the move
    // past the ratio, so the side is checked only where the move shown is
    // the same before and after the question opened, and tried again on a
    // later move otherwise.
    let from = LONG_MOVE;
    let early = false;
    for (let tries = 0; tries < 6 && !early; tries++) {
      const m = await moveWhere(
        page,
        'a long move just begun',
        (x) =>
          cutting(from, 0.4)(x) &&
          x.leftFrom === 'growth' &&
          x.leftMs !== null &&
          x.leftMs >= 12 * x.lostMs,
      );
      const before = await attr(page, '#leftS', 'data-slide-move');
      await askPause(page, m.level);
      const after = await attr(page, '#leftS', 'data-slide-move');
      if (before === after) {
        await expect(q).toContainText('Waiting would take far longer than the work it saves.');
        await expect(q.locator('[data-x="now"]')).toBeFocused();
        await expect(q.locator('[data-x="now"]')).toHaveClass(/\bdanger\b/);
        await expect(q.locator('[data-x="atEnd"]')).not.toHaveClass(/\bpri\b/);
        early = true;
      }
      await page.click(`${QUESTION} [data-x="cancel"]`);
      await expect(q).toHaveCount(0);
      from = m.level + 1;
    }
    expect(early, 'the early side landed on one of six moves').toBe(true);

    // later in a move: the time left at most three times the work so far
    // (under both ratios, and it only falls as the move goes on), with its
    // expansion far from done, so that the move still cuts as Pause is pressed
    const late = await moveWhere(
      page,
      'a long move well under way',
      (x) => cutting(from, 0.7)(x) && x.leftMs !== null && x.leftMs <= 3 * x.lostMs,
    );
    await askPause(page, late.level);
    await expect(q).not.toContainText('Waiting would take far longer');
    await expect(q.locator('[data-x="atEnd"]')).toBeFocused();
    await expect(q.locator('[data-x="atEnd"]')).toHaveClass(/\bpri\b/);
    await page.click(`${QUESTION} [data-x="cancel"]`);
    await expect(q).toHaveCount(0);
    await expect(page.locator('#leftS')).toHaveAttribute('data-pause-waits', '0');
  } finally {
    await finish(r);
  }
});

// ---- closing the window at the end of the move -------------------------------------

const CLOSE_QUESTION = '#moveEndClose';
const CLOSE_PENDING = '#moveEndCloseWait';
const BANNER = '#closeWait';

/** Closes this page's window as its close button does (the main process's close, held for the page). */
async function closeWindow(page: Page): Promise<void> {
  const win = await appOf(page).browserWindow(page);
  await win.evaluate((w: Electron.BrowserWindow) => {
    w.close();
  });
}

/**
 * The native question about a page that does not take its close, counted
 * and answered Cancel: it must never come while the page's close waits.
 */
async function countNativeAsks(page: Page): Promise<() => Promise<number>> {
  await appOf(page).evaluate(({ dialog }) => {
    const g = globalThis as unknown as { boxes: number };
    g.boxes = 0;
    dialog.showMessageBox = () => {
      g.boxes++;
      return Promise.resolve({ response: 0, checkboxChecked: false });
    };
  });
  return () => appOf(page).evaluate(() => (globalThis as unknown as { boxes: number }).boxes);
}

/**
 * The full close question, asked about move `level` as the window is
 * closed (`quit`: as a quit asks it, which the caller begins).
 */
async function closeQuestion(page: Page, level: number, quit = false): Promise<Locator> {
  const v = quit ? 'Quit' : 'Close';
  const q = page.locator(CLOSE_QUESTION);
  await expect(q).toBeVisible();
  await expect(q.locator('h3')).toHaveText(`${v} Now or at the End of the Move?`);
  await expect(q.locator('[data-x]')).toHaveText(['Cancel', `${v} Now`, `${v} at End of Move`]);
  await expect(q).toContainText(`is solving, on move ${String(level)}, which has run for`);
  return q;
}

/**
 * The window closed on move `level`: the close question, answered Close at
 * End of Move, then the unsaved changes question (a solve makes the puzzle
 * unsaved) answered `unsaved` and kept for the move's end, and the banner
 * waiting for that move.
 */
async function closeAtEnd(page: Page, level: number, unsaved: 'save' | 'drop'): Promise<void> {
  await closeWindow(page);
  const q = await closeQuestion(page, level);
  await q.locator('[data-x="atEnd"]').click();
  await expect(q).toHaveCount(0);
  await page.locator(`#closeAsk [data-x="${unsaved}"]`).click();
  await expect(page.locator('#closeAsk')).toHaveCount(0);
  const banner = page.locator(BANNER);
  await expect(banner).toContainText(`Closing when move ${String(level)} ends`);
  await expect(banner.locator('[data-x]')).toHaveText(['Close Now', 'Don’t Close']);
  await expect(page.locator('#leftS')).toHaveAttribute('data-pause-waits', '1');
}

test('closing the window during a sliding search asks first: Cancel goes on; Close Now, then Save, closes at once, the file holding the solve one move short', async () => {
  test.setTimeout(400_000);
  const r = await solveFifteen(0, 'fifteen.xmpuzzle');
  const page = r.page;
  const file = join(r.dir, 'fifteen.xmpuzzle');
  const stops = (): string[] =>
    readCallLog(r.log)
      .map((c) => c.method)
      .filter((m) => ['solve.pause', 'solve.pauseAtLevelEnd', 'document.save'].includes(m));
  try {
    // Cancel: no other question, nothing asked of the engine, the search
    // past the move, the window open
    const first = await moveWhere(page, 'a long move expanding', cutting(LONG_MOVE, 0.5));
    await closeWindow(page);
    const q = await closeQuestion(page, first.level);
    await expect(q).toContainText(
      `Close at End of Move waits until move ${String(first.level)} is done, then pauses the solve, saves it and closes the window by itself.`,
    );
    await q.locator('[data-x="cancel"]').click();
    await expect(q).toHaveCount(0);
    await expect(page.locator('#closeAsk')).toHaveCount(0);
    await moveWhere(page, 'the move after the canceled close', (m) => m.level > first.level);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    expect(await windowCount(appOf(page))).toBe(1);
    // (the Save As before the solve)
    expect(stops()).toEqual(['document.save']);

    // Close Now, then Save: the run paused at once, its move cut, then the
    // file written and the window closed
    const cut = await moveWhere(page, 'a later long move expanding', cutting(first.level + 1, 0.5));
    await closeWindow(page);
    await (await closeQuestion(page, cut.level)).locator('[data-x="now"]').click();
    await page.locator('#closeAsk [data-x="save"]').click();
    await expect.poll(() => windowCount(appOf(page)), { timeout: 60_000 }).toBe(0);
    expect(stops()).toEqual(['document.save', 'solve.pause', 'document.save']);
    // the file opened again: the solve paused one move short of the move cut
    const held = openInEngine(file).problems.find((p) => p.state === 'solving');
    expect(held?.searchDepth).toBe(cut.level - 1);
  } finally {
    await finish(r);
  }
});

test('a sliding move losing a minute or less: closing asks the short form, Cancel its default; Close, then Save; the file opened again in another window carries the search on', async () => {
  test.setTimeout(400_000);
  // the app's own threshold (a minute): no move of the test comes near it
  const r = await solveFifteen(undefined, 'fifteen.xmpuzzle');
  const page = r.page;
  const file = join(r.dir, 'fifteen.xmpuzzle');
  try {
    // a second window, where the file is opened again once the first has closed
    const b = await nextWindow(r.a.app, () => menu(page, 'newWindow'));
    await moveWhere(page, 'a long move expanding', cutting(LONG_MOVE, 0.5));
    await closeWindow(page);
    const q = page.locator(CLOSE_QUESTION);
    await expect(q.locator('h3')).toHaveText('A Solve Is Running');
    await expect(q.locator('[data-x]')).toHaveText(['Close', 'Cancel']);
    await expect(q.locator('[data-x="cancel"]')).toBeFocused();
    await expect(q).toContainText(/is solving, on move \d+\. Closing pauses it /);
    await expect(q).toContainText(
      'Save the puzzle (asked next) so that the file carries the search on.',
    );
    // Cancel (Esc): the window and the search go on, nothing asked of the engine
    await page.keyboard.press('Escape');
    await expect(q).toHaveCount(0);
    await expect(page.locator('#closeAsk')).toHaveCount(0);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    expect(await windowCount(appOf(page))).toBe(2);

    // Close, then Save: paused, saved, the window closed
    await closeWindow(page);
    await q.locator('[data-x="now"]').click();
    await page.locator('#closeAsk [data-x="save"]').click();
    await expect.poll(() => windowCount(appOf(b)), { timeout: 60_000 }).toBe(1);
    const methods = readCallLog(r.log).map((c) => c.method);
    expect(methods).not.toContain('solve.pauseAtLevelEnd');
    expect(methods.lastIndexOf('document.save')).toBeGreaterThan(methods.indexOf('solve.pause'));
    const held = openInEngine(file).problems.find((p) => p.state === 'solving');
    const depth = held?.searchDepth ?? 0;
    expect(depth).toBeGreaterThanOrEqual(LONG_MOVE - 1);

    // the file opened in the second window: Continue takes the saved search
    // up, its first move the one after the move the file holds
    await answerDialogs(b, { open: file });
    await b.keyboard.press('Control+o');
    await expect(b.locator('#stage')).toHaveAttribute('data-path', file);
    await toSolver(b);
    await expect(b.locator('#slvActivity')).toHaveText('Search paused');
    await engineCall(b, 'settings.set', { threads: 2, searchMemoryGB: 2 });
    await runButton(b, 'continue');
    await expect(b.locator('#leftS')).toHaveAttribute('data-state', 'assembling', {
      timeout: 30_000,
    });
    const next = await moveWhere(b, 'the first move after Continue', () => true);
    expect(next.level).toBe(depth + 1);
  } finally {
    await finish(r);
  }
});

test('Close at End of Move: the banner waits; the move ends, the kept Save writes the file, and the window closes, the solve one move further', async () => {
  test.setTimeout(400_000);
  const r = await solveFifteen(0, 'fifteen.xmpuzzle');
  const page = r.page;
  const file = join(r.dir, 'fifteen.xmpuzzle');
  try {
    const boxes = await countNativeAsks(page);
    // the saves so far: the Save As before the solve
    const saves = (): number =>
      readCallLog(r.log).filter((c) => c.method === 'document.save').length;
    expect(saves()).toBe(1);
    const wait = await moveWhere(page, 'a long move expanding', cutting(LONG_MOVE + 1, 0.3));
    await closeAtEnd(page, wait.level, 'save');
    // the window waits, the search goes on through the move, nothing saved yet
    expect(await windowCount(appOf(page))).toBe(1);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    expect(saves()).toBe(1);

    // the move ends: paused at its end, saved, and the window gone
    await expect.poll(() => windowCount(appOf(page)), { timeout: 200_000 }).toBe(0);
    const methods = readCallLog(r.log).map((c) => c.method);
    expect(methods).toContain('solve.pauseAtLevelEnd');
    expect(methods).not.toContain('solve.pause');
    expect(saves()).toBe(2);
    expect(methods.lastIndexOf('document.save')).toBeGreaterThan(
      methods.indexOf('solve.pauseAtLevelEnd'),
    );
    // the file holds the solve paused at the end of the move waited for
    const held = openInEngine(file).problems.find((p) => p.state === 'solving');
    expect(held?.searchDepth).toBe(wait.level);
    expect(await boxes()).toBe(0);
  } finally {
    await finish(r);
  }
});

test('Close at End of Move, then a second close asks Keep Waiting, Close Now or Don’t Close; Don’t Close keeps the window, the search going on past the move', async () => {
  test.setTimeout(400_000);
  const r = await solveFifteen(0);
  const page = r.page;
  try {
    const boxes = await countNativeAsks(page);
    // a later move, early in its expansion: time for the second close and
    // its question before the move ends
    const wait = await moveWhere(page, 'a long move expanding', cutting(LONG_MOVE + 3, 0.2));
    const level = String(wait.level);
    await closeAtEnd(page, wait.level, 'drop');

    // a second close: the question of the close waiting, Keep Waiting its
    // default; Escape keeps waiting
    await closeWindow(page);
    const q = page.locator(CLOSE_PENDING);
    await expect(q).toBeVisible();
    await expect(q.locator('h3')).toHaveText(`Close Waiting for the End of Move ${level}`);
    await expect(q.locator('[data-x]')).toHaveText(['Don’t Close', 'Close Now', 'Keep Waiting']);
    await expect(q.locator('[data-x="keepWaiting"]')).toBeFocused();
    await page.keyboard.press('Escape');
    await expect(q).toHaveCount(0);
    await expect(page.locator(BANNER)).toContainText(`Closing when move ${level} ends`);
    await expect(page.locator('#leftS')).toHaveAttribute('data-pause-waits', '1');

    // Don't Close on the banner: the banner gone, the pause taken back, the
    // search past the move's end, the window open
    await page.locator(`${BANNER} [data-x="takeBack"]`).click();
    await expect(page.locator(BANNER)).toHaveCount(0);
    await expect(page.locator('#leftS')).toHaveAttribute('data-pause-waits', '0');
    await moveWhere(page, 'the move after the one waited for', (m) => m.level > wait.level);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    expect(await windowCount(appOf(page))).toBe(1);
    // asked and taken back at the engine: the run no longer pauses at a move's end
    const methods = readCallLog(r.log).map((c) => c.method);
    expect(methods.filter((m) => m === 'solve.pauseAtLevelEnd')).toHaveLength(2);
    expect(methods).not.toContain('solve.pause');
    const st = await engineCall<{ progress: SolveProgress }>(page, 'solve.status', {
      problem: r.problem,
    });
    expect(st.progress.slidePauseAtEnd).toBe(false);
    expect(await boxes()).toBe(0);
  } finally {
    await finish(r);
  }
});

test('Close at End of Move asks the pause at the end of the move before the unsaved-changes question; Cancel there takes it back, the search going on past the move', async () => {
  test.setTimeout(400_000);
  const r = await solveFifteen(0);
  const page = r.page;
  const stops = (): string[] =>
    readCallLog(r.log)
      .map((c) => c.method)
      .filter((m) => ['solve.pause', 'solve.pauseAtLevelEnd'].includes(m));
  try {
    const wait = await moveWhere(page, 'a long move expanding', cutting(LONG_MOVE + 1, 0.3));
    await closeWindow(page);
    await (await closeQuestion(page, wait.level)).locator('[data-x="atEnd"]').click();
    // the pause at the end of the move asked while the unsaved-changes
    // question is open (Audit B's finding 4: the move cannot end unasked
    // while it is answered), nothing paused at once yet
    const ask = page.locator('#closeAsk');
    await expect(ask).toBeVisible();
    await expect.poll(stops, { timeout: 30_000 }).toEqual(['solve.pauseAtLevelEnd']);
    await expect(page.locator('#leftS')).toHaveAttribute('data-pause-waits', '1');
    await expect(ask).toBeVisible();
    await expect(page.locator(BANNER)).toHaveCount(0);

    // Cancel: the pause taken back, the close ended, the search past the
    // move's end, the window open
    await ask.locator('[data-x="cancel"]').click();
    await expect(ask).toHaveCount(0);
    await expect(page.locator('#leftS')).toHaveAttribute('data-pause-waits', '0');
    await moveWhere(page, 'the move after the one waited for', (m) => m.level > wait.level);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    await expect(page.locator(BANNER)).toHaveCount(0);
    expect(await windowCount(appOf(page))).toBe(1);
    expect(stops()).toEqual(['solve.pauseAtLevelEnd', 'solve.pauseAtLevelEnd']);
    const st = await engineCall<{ progress: SolveProgress }>(page, 'solve.status', {
      problem: r.problem,
    });
    expect(st.progress.slidePauseAtEnd).toBe(false);
  } finally {
    await finish(r);
  }
});

/**
 * The folder of a run's file made read-only (`locked`), so that a close's
 * Save fails ("could not open … for writing: Permission denied"), and the
 * folder made writable again once the test is done, to be removed.
 */
function lock(r: Run): () => void {
  const locked = join(r.dir, 'locked');
  chmodSync(locked, 0o555);
  return () => {
    chmodSync(locked, 0o755);
  };
}

/** The close's failed save, the one refusal the read-only folder brings about. */
const failedSave = (c: LoggedCall): boolean => c.method === 'document.save';

test('Close Now, then a Save that fails: the window stays open, the error says so, and the search goes on, the move the pause cut searched again', async () => {
  test.setTimeout(400_000);
  const r = await solveFifteen(0, 'locked/fifteen.xmpuzzle');
  const page = r.page;
  const unlock = lock(r);
  const methods = (): string[] => readCallLog(r.log).map((c) => c.method);
  try {
    const cut = await moveWhere(page, 'a long move expanding', cutting(LONG_MOVE, 0.5));
    await closeWindow(page);
    await (await closeQuestion(page, cut.level)).locator('[data-x="now"]').click();
    await page.locator('#closeAsk [data-x="save"]').click();
    await expect(page.locator('#closeAsk')).toHaveCount(0);
    // the error, then what became of the solve and of the move the pause cut
    await expect(page.locator('#stText')).toHaveText(
      new RegExp(
        `^Save: could not open .* for writing: Permission denied.*\\. The window stays open, and the solve goes on; move ${String(cut.level)} was cut short and is searched again\\.$`,
      ),
    );
    // carried on: the move cut searched again, then the next
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling', {
      timeout: 30_000,
    });
    await moveWhere(page, 'the move after the one cut', (m) => m.level > cut.level);
    expect(await windowCount(appOf(page))).toBe(1);
    const m = methods();
    // (the Save As before the solve, then the close's pause, its failed
    // save and the solve carried on)
    expect(m.filter((x) => ['solve.pause', 'document.save', 'solve.continue'].includes(x))).toEqual(
      ['document.save', 'solve.pause', 'document.save', 'solve.continue'],
    );
    expect(
      readCallLog(r.log)
        .filter(counted)
        .map((c) => c.method),
    ).toEqual(['document.save']);
  } finally {
    unlock();
    await finish(r, failedSave);
  }
});

test('Close at End of Move, then a Save that fails: the window stays open, the error says so, and the search goes on from the next move, nothing searched again', async () => {
  test.setTimeout(400_000);
  const r = await solveFifteen(0, 'locked/fifteen.xmpuzzle');
  const page = r.page;
  const unlock = lock(r);
  try {
    const wait = await moveWhere(page, 'a long move expanding', cutting(LONG_MOVE + 1, 0.3));
    await closeAtEnd(page, wait.level, 'save');
    // the move ends: paused at its end, the save refused, the close given up
    await expect(page.locator('#stText')).toHaveText(
      /^Save: could not open .* for writing: Permission denied.*\. The window stays open, and the solve goes on\.$/,
      { timeout: 200_000 },
    );
    await expect(page.locator(BANNER)).toHaveCount(0);
    // carried on from the move after the one waited for
    const next = await moveWhere(
      page,
      'the move after the one waited for',
      (m) => m.level > wait.level,
    );
    expect(next.level).toBe(wait.level + 1);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    await expect(page.locator('#leftS')).toHaveAttribute('data-pause-waits', '0');
    expect(await windowCount(appOf(page))).toBe(1);
    const methods = readCallLog(r.log).map((c) => c.method);
    expect(methods).not.toContain('solve.pause');
    expect(methods.lastIndexOf('solve.continue')).toBeGreaterThan(
      methods.lastIndexOf('document.save'),
    );
    expect(methods.lastIndexOf('document.save')).toBeGreaterThan(
      methods.indexOf('solve.pauseAtLevelEnd'),
    );
  } finally {
    unlock();
    await finish(r, failedSave);
  }
});

test('a quit with three windows: the first waits for the end of its move, the second closes now, a Cancel in the third ends the quit; the first closes itself when its move ends', async () => {
  test.setTimeout(400_000);
  const r = await solveFifteen(0, 'first.xmpuzzle');
  const { a, page } = r;
  const app = { exited: false };
  a.app.process().once('exit', () => {
    app.exited = true;
  });
  try {
    // the second window solving a box of dominoes on one thread (an
    // assembly solve: two searches of one sliding puzzle would share its
    // search folder, which decision 0035 refuses), the third with unsaved
    // notes; a quit asks them in the order they opened (no window of the
    // tests' has the focus)
    const b = await nextWindow(a.app, () => menu(page, 'newWindow'));
    await engineCall(b, 'settings.set', { threads: 1 });
    const { problem } = await dominoBox(b, 2, 4, 6);
    await toSolver(b);
    await expect(b.locator('#leftS')).toHaveAttribute('data-problem', problem);
    // its assemblies taken apart too: minutes on one thread
    await b.click('#slvMode [data-m="dis"]');
    await expect(b.locator('#slvMode .mcard[data-m="dis"]')).toHaveClass(/on/);
    await solverSettled(b);
    await runButton(b, 'start');
    await expect(b.locator('#leftS')).toHaveAttribute('data-state', 'assembling', {
      timeout: 30_000,
    });
    const c = await nextWindow(a.app, () => menu(page, 'newWindow'));
    await engineCall(c, 'document.setNotes', { text: 'kept open' });
    await expect(c.locator('#stage')).toHaveAttribute('data-dirty', '1');

    // the quit, early in a long move of the first window's search: the
    // first asked first, answered Quit at End of Move and Don't Save, and
    // it waits on its own
    const wait = await moveWhere(page, 'a long move expanding', cutting(LONG_MOVE + 3, 0.2));
    await a.app.evaluate(({ app: electron }) => {
      electron.quit();
    });
    const q = await closeQuestion(page, wait.level, true);
    await q.locator('[data-x="atEnd"]').click();
    await page.locator('#closeAsk [data-x="drop"]').click();
    await expect(page.locator(BANNER)).toContainText(
      `Quitting when move ${String(wait.level)} ends`,
    );
    // the second asked next: the short form, Quit, then Don't Save, and it closes
    const qb = b.locator(CLOSE_QUESTION);
    await expect(qb.locator('h3')).toHaveText('A Solve Is Running');
    await expect(qb).toContainText('Quitting pauses it where it stands.');
    await expect(qb.locator('[data-x]')).toHaveText(['Quit', 'Cancel']);
    await qb.locator('[data-x="now"]').click();
    await b.locator('#closeAsk [data-x="drop"]').click();
    await expect.poll(() => windowCount(a.app)).toBe(2);
    // the third: Cancel ends the quit there
    const qc = c.locator('#closeAsk');
    await expect(qc).toBeVisible();
    await expect(c.locator(CLOSE_QUESTION)).toHaveCount(0);
    await qc.locator('[data-x="cancel"]').click();
    await expect(qc).toHaveCount(0);
    // the first goes on waiting; its move ends and it closes itself, and
    // the app goes on with the third, asking nothing more
    await expect(page.locator(BANNER)).toBeVisible();
    await expect.poll(() => windowCount(a.app), { timeout: 200_000 }).toBe(1);
    await c.waitForTimeout(1000);
    expect(app.exited).toBe(false);
    expect(await windowCount(a.app)).toBe(1);
    await expect(c.locator('#closeAsk')).toHaveCount(0);
    await expect(c.locator('#stage')).toHaveAttribute('data-dirty', '1');
    // the first window's run paused at its move's end, never at once; the
    // only pause at once the second's, before its window went (Quit Now
    // pauses the runs first: SLIDE-PAUSE-KEEP-WORK-PLAN D.7)
    const methods = readCallLog(r.log).map((x) => x.method);
    expect(methods).toContain('solve.pauseAtLevelEnd');
    expect(methods.filter((m) => m === 'solve.pause')).toHaveLength(1);
  } finally {
    await finish(r);
  }
});

test('the long search’s Use Less Disk waits for the end of the move, then carries the search on keeping only the newest moves, nothing searched again', async () => {
  test.setTimeout(400_000);
  // nested slides: the search from both ends that a switch to the newest moves takes
  const r = await solveFifteen(0, undefined, { longSearchAfter: 1, nestedSlides: true });
  const page = r.page;
  try {
    // the notice, a second or a few into the run; its switch's words true
    const notice = page.locator('#longSearch');
    await expect(notice.locator('h3')).toHaveText('This Search Is Taking a Long Time', {
      timeout: 60_000,
    });
    const less = notice.locator('[data-x="lessDisk"]');
    await expect(less).toHaveAttribute(
      'title',
      'Finish the move under way, then go on keeping only the newest moves',
    );
    await expect(notice).toContainText(
      'Waits for the end of the move under way (nothing is searched again), then carries on keeping only its newest moves',
    );

    // chosen early in a long move's expansion: the pause waits for its end
    const wait = await moveWhere(page, 'a long move expanding', cutting(LONG_MOVE, 0.3));
    const level = String(wait.level);
    await less.click();
    await expect(notice).toHaveCount(0);
    await expect(page.locator('#leftS')).toHaveAttribute('data-pause-waits', '1');
    await expect(page.locator('#stText')).toContainText(
      new RegExp(`^Finishing move ${level} \\(.*\\), then going on keeping only the newest moves$`),
    );
    const switching = `Switching to Use Less Disk (keeping only the newest moves) at the end of move ${level}`;
    await expect(page.locator('#slvActivity')).toContainText(switching);
    await expect(page.locator(`#slvProbs .row[data-id="${r.problem}"] .st`)).toHaveText(
      'solving, switching at move end',
    );
    await expect(page.locator('#leftS [data-r="pause"]')).toHaveAttribute(
      'title',
      `The search switches at the end of move ${level}; press to pause at once instead`,
    );

    // Pause meanwhile: Pause Now (dropping the switch) or Keep Waiting, the
    // default; Escape keeps waiting
    await runButton(page, 'pause');
    const q = page.locator(PENDING);
    await expect(q.locator('h3')).toHaveText(`Switch Waiting for the End of Move ${level}`);
    await expect(q).toContainText('and the switch to keeping only the newest moves is dropped');
    await expect(q.locator('[data-x]')).toHaveText(['Pause Now', 'Keep Waiting']);
    await expect(q.locator('[data-x="keepWaiting"]')).toBeFocused();
    await page.keyboard.press('Escape');
    await expect(q).toHaveCount(0);
    await expect(page.locator('#leftS')).toHaveAttribute('data-pause-waits', '1');

    // the move ends: carried on keeping only the newest moves, from the
    // move after it, nothing searched again, never cut by a solve.pause
    const next = await moveWhere(page, 'the move after the switch', (m) => m.level > wait.level);
    expect(next.level).toBe(wait.level + 1);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    await expect(page.locator('#leftS')).toHaveAttribute('data-pause-waits', '0');
    await expect(page.locator('#stText')).toContainText('newest moves only');
    const methods = readCallLog(r.log).map((c) => c.method);
    expect(methods.filter((m) => m === 'solve.pauseAtLevelEnd')).toHaveLength(1);
    expect(methods).not.toContain('solve.pause');
    expect(methods.lastIndexOf('solve.continue')).toBeGreaterThan(
      methods.indexOf('solve.pauseAtLevelEnd'),
    );
    expect((await searched(r)).depth).toBeGreaterThanOrEqual(wait.level);
  } finally {
    await finish(r);
  }
});

test('while the long search’s switch waits, the Performance Analysis says the search switches at the move’s end; Pause Now pauses at once and drops the switch', async () => {
  test.setTimeout(400_000);
  const r = await solveFifteen(0, undefined, { longSearchAfter: 1, nestedSlides: true });
  const page = r.page;
  try {
    const notice = page.locator('#longSearch');
    await expect(notice.locator('h3')).toHaveText('This Search Is Taking a Long Time', {
      timeout: 60_000,
    });
    const wait = await moveWhere(page, 'a long move expanding', cutting(LONG_MOVE, 0.3));
    await notice.locator('[data-x="lessDisk"]').click();
    await expect(notice).toHaveCount(0);
    await expect(page.locator('#leftS')).toHaveAttribute('data-pause-waits', '1');
    // the Performance Analysis: the search switches at the end of the move
    // under way (not a pause)
    await expect(page.locator('#slvPerf tr.slv-perf-now.pending')).toHaveAttribute(
      'data-depth',
      String(wait.level),
    );
    await expect(page.locator('#slvPerf tr.slv-perf-pending')).toHaveText(
      'The search switches at its end',
    );

    // Pause, then Pause Now: paused at once, the move cut, and the switch
    // dropped: the run stays paused, never carried on with its options
    await runButton(page, 'pause');
    const q = page.locator(PENDING);
    await expect(q.locator('h3')).toHaveText(
      `Switch Waiting for the End of Move ${String(wait.level)}`,
    );
    await q.locator('[data-x="now"]').click();
    await expect(q).toHaveCount(0);
    await pausedAt(r, wait.level - 1);
    await page.waitForTimeout(1500);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'paused');
    const methods = readCallLog(r.log).map((c) => c.method);
    expect(methods).toContain('solve.pause');
    expect(methods).not.toContain('solve.continue');
  } finally {
    await finish(r);
  }
});

test('a close while the long search’s switch waits holds the switch: Don’t Close, and the switch carries the search on from the next move', async () => {
  test.setTimeout(400_000);
  const r = await solveFifteen(0, undefined, { longSearchAfter: 1, nestedSlides: true });
  const page = r.page;
  try {
    const notice = page.locator('#longSearch');
    await expect(notice.locator('h3')).toHaveText('This Search Is Taking a Long Time', {
      timeout: 60_000,
    });
    // a long move, early: time for the switch, the close's questions and
    // Don't Close before it ends
    const wait = await moveWhere(page, 'a long move expanding', cutting(LONG_MOVE + 2, 0.2));
    const level = String(wait.level);
    await notice.locator('[data-x="lessDisk"]').click();
    await expect(notice).toHaveCount(0);
    await expect(page.locator('#leftS')).toHaveAttribute('data-pause-waits', '1');

    // the close waits for the same move, the switch held; Don't Close: the
    // banner gone, the switch's wait kept
    await closeAtEnd(page, wait.level, 'drop');
    await page.locator(`${BANNER} [data-x="takeBack"]`).click();
    await expect(page.locator(BANNER)).toHaveCount(0);
    await expect(page.locator('#leftS')).toHaveAttribute('data-pause-waits', '1');
    await expect(page.locator('#slvActivity')).toContainText(
      `Switching to Use Less Disk (keeping only the newest moves) at the end of move ${level}`,
    );

    // the move ends: carried on keeping only the newest moves, from the
    // move after it, never cut by a solve.pause; the window open
    const next = await moveWhere(page, 'the move after the switch', (m) => m.level > wait.level);
    expect(next.level).toBe(wait.level + 1);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    await expect(page.locator('#stText')).toContainText('newest moves only');
    expect(await windowCount(appOf(page))).toBe(1);
    const methods = readCallLog(r.log).map((c) => c.method);
    expect(methods).not.toContain('solve.pause');
    expect(methods.lastIndexOf('solve.continue')).toBeGreaterThan(
      methods.lastIndexOf('solve.pauseAtLevelEnd'),
    );
  } finally {
    await finish(r);
  }
});

const CHANGE = '#longSearchChange';

/**
 * The long search's notice answered with a switch early in a long move's
 * expansion (from move `from`): the switch waits for its end, the Switch
 * row shown with Change Choice. The move waited for.
 */
async function switchWaiting(
  page: Page,
  k: 'relaxed' | 'lessDisk',
  from: number,
  share = 0.3,
): Promise<Move> {
  const notice = page.locator('#longSearch');
  await expect(notice.locator('h3')).toHaveText('This Search Is Taking a Long Time', {
    timeout: 120_000,
  });
  const wait = await moveWhere(page, 'a long move expanding', cutting(from, share));
  await notice.locator(`[data-x="${k}"]`).click();
  await expect(notice).toHaveCount(0);
  await expect(page.locator('#leftS')).toHaveAttribute('data-pause-waits', '1');
  return wait;
}

/** The Switch row as it is shown while the switch waits for the end of move `level`. */
async function switchRow(page: Page, label: string, level: number): Promise<void> {
  const row = page.locator('#slvSwitch');
  await expect(row).toBeVisible();
  await expect(page.locator('#slvSwitchText')).toHaveText(
    `${label}, when move ${String(level)} ends`,
  );
  await expect(row.locator('button#slvChangeChoice')).toHaveText('Change Choice');
  // directly below Activity
  await expect(
    page.locator('#slvStat > :nth-child(3)'),
    'the row’s key after Activity’s',
  ).toHaveText('Switch');
}

test('Change Choice while the long search’s switch waits: Continue as Relaxed changed to Use Less Disk, which carries the search on; the box asked again closes by itself as the move ends', async () => {
  test.setTimeout(400_000);
  const r = await solveFifteen(0, undefined, {
    longSearchAfter: 1,
    fixture: HEART,
    searchType: 'optimized',
  });
  const page = r.page;
  try {
    await expect(page.locator('#slvSwitch')).toHaveCount(0);
    const wait = await switchWaiting(page, 'relaxed', HEART_LONG_MOVE, 0.2);
    const level = String(wait.level);
    await switchRow(page, 'Continue as Relaxed', wait.level);
    await expect(page.locator('#slvActivity')).toContainText(
      `Switching to Continue as Relaxed (the relaxed puzzle, keeping only the newest moves) at the end of move ${level}`,
    );

    // Change Choice: the notice's rows again, Continue as Relaxed chosen and
    // the default, Keep Searching as Before in Skip for Now's place
    await page.click('#slvChangeChoice');
    const box = page.locator(CHANGE);
    await expect(box.locator('h3')).toHaveText('This Search Is Taking a Long Time');
    await expect(box).toContainText(
      `The search switches to Continue as Relaxed (the relaxed puzzle, keeping only the newest moves) at the end of move ${level}`,
    );
    await expect(box.locator('[data-x]')).toHaveText([
      'Continue as Relaxed (chosen)',
      'Use Less Disk',
      'Keep Searching as Before',
    ]);
    await expect(box.locator('[data-x="relaxed"]')).toBeFocused();
    // Escape changes nothing
    await page.keyboard.press('Escape');
    await expect(box).toHaveCount(0);
    await switchRow(page, 'Continue as Relaxed', wait.level);

    // Use Less Disk: changed in place, the engine's wait kept, nothing paused
    await page.click('#slvChangeChoice');
    await box.locator('[data-x="lessDisk"]').click();
    await expect(box).toHaveCount(0);
    await expect(page.locator('#stText')).toHaveText(
      `The search now switches to Use Less Disk (keeping only the newest moves) at the end of move ${level}`,
    );
    await switchRow(page, 'Use Less Disk', wait.level);
    await expect(page.locator('#slvActivity')).toContainText(
      `Switching to Use Less Disk (keeping only the newest moves) at the end of move ${level}`,
    );
    await expect(page.locator('#leftS')).toHaveAttribute('data-pause-waits', '1');

    // asked again and left open: it closes by itself as the move ends
    await page.click('#slvChangeChoice');
    await expect(box.locator('[data-x="lessDisk"]')).toHaveText('Use Less Disk (chosen)');
    const next = await moveWhere(page, 'the move after the switch', (m) => m.level > wait.level);
    await expect(box).toHaveCount(0);
    expect(next.level).toBe(wait.level + 1);

    // carried on keeping only the newest moves, not as the relaxed puzzle:
    // the Relaxed puzzle box left as it was, nothing searched again, no
    // solve.pause asked
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    await expect(page.locator('#leftS')).toHaveAttribute('data-pause-waits', '0');
    await expect(page.locator('#slvSwitch')).toHaveCount(0);
    await expect(page.locator('#stText')).toContainText('newest moves only');
    const st = await engineCall<{ progress: SolveProgress }>(page, 'solve.status', {
      problem: r.problem,
    });
    expect(st.progress.slideCarriedFrom ?? null).toBeNull();
    const stored = await engineCall<{ solverSettings: { relaxed?: boolean } }>(
      page,
      'problem.get',
      { problem: r.problem },
    );
    expect(stored.solverSettings.relaxed ?? false).toBe(false);
    const methods = readCallLog(r.log).map((c) => c.method);
    expect(methods.filter((m) => m === 'solve.pauseAtLevelEnd')).toHaveLength(1);
    expect(methods).not.toContain('solve.pause');
    expect(methods.lastIndexOf('solve.continue')).toBeGreaterThan(
      methods.indexOf('solve.pauseAtLevelEnd'),
    );
  } finally {
    await finish(r);
  }
});

test('Change Choice, then Keep Searching as Before: the switch taken back, the search running on past the move with no pause waiting', async () => {
  test.setTimeout(400_000);
  const r = await solveFifteen(0, undefined, { longSearchAfter: 1, nestedSlides: true });
  const page = r.page;
  try {
    const wait = await switchWaiting(page, 'lessDisk', LONG_MOVE);
    await switchRow(page, 'Use Less Disk', wait.level);
    await page.click('#slvChangeChoice');
    const box = page.locator(CHANGE);
    await expect(box.locator('[data-x]')).toHaveText([
      'Use Less Disk (chosen)',
      'Keep Searching as Before',
    ]);
    await box.locator('[data-x="keep"]').click();
    await expect(box).toHaveCount(0);
    await expect(page.locator('#stText')).toHaveText(
      'The switch to Use Less Disk is taken back: the search goes on as before',
    );
    // no pause waiting: Activity the plain search's line, the row gone
    await expect(page.locator('#leftS')).toHaveAttribute('data-pause-waits', '0');
    await expect(page.locator('#slvSwitch')).toHaveCount(0);
    await expect(page.locator('#slvActivity')).toHaveText(/^Search active with /);
    await expect(page.locator(`#slvProbs .row[data-id="${r.problem}"] .st`)).not.toHaveText(
      /switching|pausing/,
    );

    // the move ends and the search goes on past it, never paused or carried on
    await moveWhere(page, 'the move after the one waited for', (m) => m.level > wait.level);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    await expect(page.locator('#leftS')).toHaveAttribute('data-phase', 'active');
    const methods = readCallLog(r.log).map((c) => c.method);
    expect(methods.filter((m) => m === 'solve.pauseAtLevelEnd')).toHaveLength(2);
    expect(methods).not.toContain('solve.pause');
    expect(methods).not.toContain('solve.continue');
    expect((await searched(r)).stage).not.toBe('stopping');
  } finally {
    await finish(r);
  }
});

test('Change Choice, then Start Over with Optimized Paths: the switch dropped, the full search aborted and a new search begun', async () => {
  test.setTimeout(400_000);
  const r = await solveFifteen(0, undefined, {
    longSearchAfter: 1,
    fixture: HEART,
    searchType: 'full',
  });
  const page = r.page;
  try {
    const wait = await switchWaiting(page, 'lessDisk', HEART_FULL_LONG_MOVE);
    await switchRow(page, 'Use Less Disk', wait.level);
    await page.click('#slvChangeChoice');
    const box = page.locator(CHANGE);
    await expect(box.locator('[data-x]')).toHaveText([
      'Use Less Disk (chosen)',
      'Start Over with Optimized Paths',
      'Keep Searching as Before',
    ]);
    await box.locator('[data-x="startOver"]').click();
    await expect(box).toHaveCount(0);

    // aborted, then solved again from the first move: never switched
    const startedAfterAbort = (): boolean => {
      const m = readCallLog(r.log).map((c) => c.method);
      return m.includes('solve.abort') && m.lastIndexOf('solve.start') > m.indexOf('solve.abort');
    };
    await expect.poll(startedAfterAbort, { timeout: 60_000 }).toBe(true);
    const methods = readCallLog(r.log).map((c) => c.method);
    expect(methods).not.toContain('solve.continue');
    expect(methods).not.toContain('solve.pause');
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    await expect(page.locator('#leftS')).toHaveAttribute('data-pause-waits', '0');
    await expect(page.locator('#slvSwitch')).toHaveCount(0);
  } finally {
    await finish(r);
  }
});

/** The half-built move of the run's search (sliding.halfBuilt of its folder), and the folder. */
async function halfBuiltOf(
  r: Run,
): Promise<{ folder: string; half: { move: number; blockKeys: number; bytes: number } | null }> {
  const { folders } = await engineCall<{ folders: string[] }>(r.page, 'solve.searchFolders', {
    problem: r.problem,
  });
  const folder = folders[0] ?? '';
  const { halfBuilt } = await engineCall<{
    halfBuilt: { move: number; blockKeys: number; bytes: number } | null;
  }>(r.page, 'sliding.halfBuilt', { folder });
  return { folder, half: halfBuilt };
}

/**
 * Pause pressed early in a long move whose work it keeps, the move having
 * run longer than the question's threshold (2 s): no question, the run
 * paused with the move half-built; that move and what was kept.
 */
async function pauseKeeping(r: Run): Promise<{ move: number; blockKeys: number }> {
  const page = r.page;
  const m = await moveWhere(
    page,
    'a long move a pause keeps the work of, past the question’s threshold',
    (x) => cutting(LONG_MOVE, 0.5)(x) && x.kept !== null && x.runningMs > 2500 && x.lostMs < 2000,
  );
  await runButton(page, 'pause');
  await runEnded(page, 'paused');
  await expect(page.locator(QUESTION)).toHaveCount(0);
  const { half } = await halfBuiltOf(r);
  expect(half).not.toBeNull();
  const move = half?.move ?? 0;
  expect(move).toBeGreaterThanOrEqual(m.level);
  expect((await searched(r)).depth).toBe(move - 1);
  expect(half?.blockKeys).toBeGreaterThan(0);
  return { move, blockKeys: half?.blockKeys ?? 0 };
}

test('a pause mid-move keeps its work: Pause asks nothing, the paused Details and the cache window say so, Continue goes on with the move’s count; Drop Half-Built Move makes the move again', async () => {
  test.setTimeout(400_000);
  const r = await solveFifteen(2, undefined, { keepWork: true });
  const page = r.page;
  try {
    const first = await pauseKeeping(r);
    await expect(page.locator('#slvDetails')).toContainText(
      `Move ${String(first.move)}’s work so far is kept: `,
    );
    // the Cache and Autosave Files window: its share on a line under the size
    await menu(page, 'cacheFiles');
    const files = page.locator('#cacheFiles');
    await files.locator('.cf-row', { hasText: 'sliding' }).click();
    const line = files.locator('[data-part="half"]');
    await expect(line).toContainText(
      `Move ${String(first.move)}’s work so far, kept by its pause:`,
    );
    await expect(line.locator('[data-act="dropHalf"]')).toHaveText('Drop Half-Built Move');
    await files.locator('[data-x="close"]').click();
    await expect(files).toHaveCount(0);

    // Continue goes on with the move's count where the pause left it
    await runButton(page, 'continue');
    const on = await moveWhere(
      page,
      `move ${String(first.move)} carried on`,
      (x) => x.level >= first.move,
    );
    expect(on.level).toBe(first.move);
    expect(on.done).toBeGreaterThanOrEqual(first.blockKeys);

    // paused again, then Drop Half-Built Move (asked first): the search
    // kept, the line and the note gone, the move made again at Continue
    const second = await pauseKeeping(r);
    await menu(page, 'cacheFiles');
    await files.locator('.cf-row', { hasText: 'sliding' }).click();
    await files.locator('[data-act="dropHalf"]').click();
    const ask = page.locator('#cacheDropHalf');
    await expect(ask.locator('h3')).toHaveText('Drop the Half-Built Move?');
    await expect(ask.locator('[data-x="cancel"]')).toBeFocused();
    await ask.locator('[data-x="drop"]').click();
    await expect(files.locator('[data-part="half"]')).toHaveCount(0);
    await expect(files.locator('.cf-row', { hasText: 'sliding' })).toHaveCount(1);
    expect((await halfBuiltOf(r)).half).toBeNull();
    await files.locator('[data-x="close"]').click();
    await expect(page.locator('#slvDetails')).not.toContainText('work so far is kept');
    expect((await searched(r)).depth).toBe(second.move - 1);
    await runButton(page, 'continue');
    await moveWhere(page, `move ${String(second.move)} made again`, (x) => x.level >= second.move);
  } finally {
    await finish(r);
  }
});

test('a Continue whose half-built move has not the room: Cache Disk Full offers Drop the Half-Built Move and Continue, which drops it and carries the search on', async () => {
  test.setTimeout(400_000);
  const r = await solveFifteen(2, undefined, { keepWork: true });
  const page = r.page;
  try {
    const { move } = await pauseKeeping(r);
    // the disk the search may take lowered below what its moves take: the
    // Continue stops for the disk before the move, the work kept
    await engineCall(page, 'settings.set', { slideDiskGB: 1e-6 });
    await runButton(page, 'continue');
    const full = page.locator('#diskFull');
    await expect(full.locator('h3')).toHaveText('Cache Disk Full', { timeout: 120_000 });
    await expect(full).toContainText(`The pause kept move ${String(move)}’s work so far (`);
    const drop = full.locator('[data-x="dropHalfBuilt"]');
    await expect(drop).toHaveText(/^Drop the Half-Built Move \(.+\) and Continue$/);
    await expect(drop).toBeEnabled();
    expect((await halfBuiltOf(r)).half?.move).toBe(move);
    // the room back, then the drop: the move made again from its start
    await engineCall(page, 'settings.set', { slideDiskGB: 0 });
    await drop.click();
    await expect(full).toHaveCount(0);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    expect((await halfBuiltOf(r)).half).toBeNull();
    await moveWhere(page, `move ${String(move)} made again`, (x) => x.level >= move);
    const dropped = readCallLog(r.log).filter((c) => c.method === 'sliding.dropHalfBuilt');
    expect(dropped).toHaveLength(1);
  } finally {
    await finish(r);
  }
});
