// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Pause question of a sliding solve
// (docs/PLAN_REVIEW/SLIDE-RESUME-PAUSE-PLAN.md, "The Pause question", "While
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
// Closing the window at the end of the move (step 5.2): the banner over the
// stage counts on, the kept Save writes the file once the move has ended
// and the window closes, the file holding the solve one move further; a
// second close asks Keep Waiting, Close Now or Don't Close, and Don't Close
// keeps the window, the search going on past the move's end.
//
// The long search's switch (step 5.4): Use Less Disk, chosen from the
// notice (the page's longSearchAfter brings it at a second of Time used)
// early in a long move, waits for the end of that move: the flash, the
// Activity line, the tag and the Pause button say so, Pause meanwhile asks
// Pause Now or Keep Waiting, and at the move's end the search is carried
// on keeping only the newest moves from the move after it, with nothing
// searched again and no solve.pause asked.
//
// The visited wait (a move expanded and waiting for its merge into the
// arrangements already seen) cannot be landed here: no fixture's merge
// outlasts its expansion by itself (the C++ case holds the merge to land
// it); its words are move-end-text.test.ts'.

import { rmSync } from 'node:fs';
import { join } from 'node:path';

import { expect, test } from '@playwright/test';
import type { Page } from '@playwright/test';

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
  openFixture,
  openInEngine,
  readCallLog,
  tmpLog,
  windowCount,
} from './app.ts';
import type { App } from './app.ts';
import { runButton, runEnded, shownProblem, solverSettled, toSolver } from './solver.ts';

test.skip(ENGINE === null || !BUILT, 'needs the release engine and `npm run build`');

/** The fifteen with two tiles swapped: one start, searched far longer than any test. */
const FIFTEEN = 'sliding/slide_swapped_fifteen.xmpuzzle';

/** The first move that takes seconds with two threads (about 5 s alone; longer beside other tests). */
const LONG_MOVE = 49;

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
 * `saveAs`, the puzzle is saved under that name in the run's folder before
 * the solve, so that a Save writes there and never over the fixture.
 */
async function solveFifteen(
  pauseAskAfter?: number,
  saveAs?: string,
  more: { longSearchAfter?: number; nestedSlides?: boolean } = {},
): Promise<Run> {
  const { dir, log } = tmpLog();
  const a = await launch({
    callLog: log,
    autosave: 3600,
    ...(pauseAskAfter === undefined ? {} : { pauseAskAfter }),
    ...(more.longSearchAfter === undefined ? {} : { longSearchAfter: more.longSearchAfter }),
  });
  const page = a.page;
  await openFixture(page, FIFTEEN);
  if (saveAs !== undefined) {
    await answerDialogs(page, { save: join(dir, saveAs) });
    await menu(page, 'saveAs');
    await expect(page.locator('#fname')).toHaveText(saveAs);
  }
  await toSolver(page);
  await engineCall(page, 'settings.set', { threads: 2, searchMemoryGB: 2 });
  await page.click('#slvMode [data-m="dis"]');
  await expect(page.locator('#slvMode .mcard[data-m="dis"]')).toHaveClass(/on/);
  if (more.nestedSlides === true) {
    const nested = page.locator('#slvOpts [data-o="nestedSlides"]');
    if (!(await nested.isVisible())) {
      await page.click('#slvOptHead');
    }
    await nested.click();
    await expect(nested).toHaveAttribute('aria-checked', 'true');
  }
  await solverSettled(page);
  await runButton(page, 'start');
  await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
  return { a, page, dir, log, problem: await shownProblem(page) };
}

/** The app closed, its folder removed, after no call of the page was refused. */
async function finish(r: Run): Promise<void> {
  try {
    expect(readCallLog(r.log).filter(counted)).toEqual([]);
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

/** Closes the window as its close button does (the main process's close, held for the page). */
async function closeWindow(page: Page): Promise<void> {
  await appOf(page).evaluate(({ BrowserWindow }) => {
    BrowserWindow.getAllWindows()[0]?.close();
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
 * The window closed on move `level`: the close question, answered Close at
 * End of Move, then the unsaved changes question (a solve makes the puzzle
 * unsaved) answered `unsaved` and kept for the move's end, and the banner
 * waiting for that move.
 */
async function closeAtEnd(page: Page, level: number, unsaved: 'save' | 'drop'): Promise<void> {
  await closeWindow(page);
  const q = page.locator(CLOSE_QUESTION);
  await expect(q).toBeVisible();
  await expect(q.locator('[data-x]')).toHaveText(['Cancel', 'Close Now', 'Close at End of Move']);
  await expect(q).toContainText(`is solving, on move ${String(level)}, which has run for`);
  await q.locator('[data-x="atEnd"]').click();
  await expect(q).toHaveCount(0);
  await page.locator(`#closeAsk [data-x="${unsaved}"]`).click();
  await expect(page.locator('#closeAsk')).toHaveCount(0);
  const banner = page.locator(BANNER);
  await expect(banner).toContainText(`Closing when move ${String(level)} ends`);
  await expect(banner.locator('[data-x]')).toHaveText(['Close Now', 'Don’t Close']);
  await expect(page.locator('#leftS')).toHaveAttribute('data-pause-waits', '1');
}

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
    const switching = `Switching to keeping only the newest moves at the end of move ${level}`;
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
