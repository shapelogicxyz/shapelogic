// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Solver workspace (FRONTEND-PLAN.md, stage 4's gate) in the built app
// with the release engine: Bermuda solved with take-apart on every thread,
// its counts those of `shapelogic_cli -q -n -d --json`, its solution played to the end,
// stepped back and forward and jumped, the poses at every whole step the
// engine's playback.poses samples; the list sorted every way as
// solution.page sorts it, paged to its end, its keys; every Remove variant
// with its confirmation; Analyse with the assemblies that do not come
// apart marked, and with progress and a stop that keeps what was done;
// pause, continue and abort on a box of dominoes, a save at a save point
// then carrying on (the autosave), a solve then Reset, the error run of
// the contract suite shown with its failure; two problems solved at once;
// a sliding puzzle solved as shapelogic_cli solves it and played along its routes, a
// stacking one too (stacking.e2e.ts plays it in transfers); the pieces'
// labels from the Display menu; the 3D focus's cards. Each test's call log holds no refusal the
// UI could have avoided (only the client's own superseded reads).

import { existsSync, rmSync, statSync } from 'node:fs';
import { join, resolve } from 'node:path';

import { expect, test } from '@playwright/test';

import {
  answerDialogs,
  attr,
  BUILT,
  counted,
  display,
  ENGINE,
  engineCall,
  FIXTURES,
  launch,
  menuItem,
  newDocument,
  openFixture,
  readCallLog,
  tmpLog,
} from './app.ts';
import { BOXES, showsOn } from '../../src/renderer/solver/boxes.ts';
import type { PuzzleKind } from '../../src/renderer/solver/boxes.ts';
import { pzSettled } from './puzzle.ts';
import {
  cliJson,
  confirm,
  dominoBox,
  enginePoses,
  expectPosesAt,
  listCurrent,
  listRows,
  manage,
  pageIds,
  runButton,
  runEnded,
  shownProblem,
  solverSettled,
  toSolver,
} from './solver.ts';

test.skip(ENGINE === null || !BUILT, 'needs the release engine and `npm run build`');

/** No call failed but those `counted` lets pass (the client's own superseded reads, ...). */
function expectNoRefusal(log: string): void {
  const bad = readCallLog(log).filter(counted);
  expect(bad).toEqual([]);
}

test('Bermuda: solved with take-apart as shapelogic_cli counts it, played, stepped, jumped, posed as the engine', async () => {
  test.setTimeout(120_000);
  const { dir, log } = tmpLog();
  const a = await launch({ callLog: log });
  const page = a.page;
  try {
    await openFixture(page, 'Bermuda.xmpuzzle');
    await toSolver(page);
    const p = await shownProblem(page);
    // what to check: assemblies and disassembly, stored with the problem
    await page.click('#slvMode [data-m="dis"]');
    await expect(page.locator('#slvMode .mcard[data-m="dis"]')).toHaveClass(/on/);
    await solverSettled(page);
    const stored = await engineCall<{ solverSettings: { disassemble?: boolean } }>(
      page,
      'problem.get',
      { problem: p },
    );
    expect(stored.solverSettings.disassemble).toBe(true);
    // every thread: the engine's setting (0)
    const settings = await engineCall<{ threads: number }>(page, 'settings.get');
    expect(settings.threads).toBe(0);

    await runButton(page, 'start');
    await runEnded(page, 'finished');
    const fromCli = cliJson(resolve(FIXTURES, 'Bermuda.xmpuzzle'));
    expect(Number(await attr(page, '#leftS', 'data-assemblies'))).toBe(fromCli.assemblies);
    expect(Number(await attr(page, '#leftS', 'data-solutions'))).toBe(fromCli.solutions);
    await expect(page.locator('#slvAsm')).toHaveText(String(fromCli.assemblies));
    await expect(page.locator('#slvSols')).toHaveText(String(fromCli.solutions));
    await expect(page.locator('#slvPct')).toHaveText('100.0%');
    await expect(page.locator('#slvActivity')).toHaveText('Search finished');
    await expect(page.locator('#slvDetails')).toHaveText(
      /^Scanned .+ search steps\. Tried to take apart \d+ assemblies\.$/,
    );
    // over: Reset, not Abort
    await expect(page.locator('#slvRun [data-r="reset"]')).toBeEnabled();
    const detail = await engineCall<{ assemblies: number; solutions: number; saved: number }>(
      page,
      'problem.get',
      { problem: p },
    );
    expect(detail).toMatchObject({ assemblies: fromCli.assemblies, solutions: fromCli.solutions });
    await expect(page.locator('#slvCount')).toHaveText(String(detail.saved));

    // the first solution, assembled, then its playback
    await expect(page.locator('#splayer')).toHaveAttribute('data-ready', '1');
    await expect(page.locator('#vp')).toHaveAttribute('data-solution-view', 'playback');
    const sol = await attr(page, '#splayer', 'data-solution');
    const engine = await enginePoses(page, p, sol);
    expect(Number(await attr(page, '#splayer', 'data-steps'))).toBe(engine.steps);
    expect(engine.steps).toBe(11);
    await expectPosesAt(page, engine, 0);

    // played to the end; the frames of play leave the poses' test attribute
    // alone, the end writes it (cleanup item 10.8: about nine seconds of
    // frames wrote it at each one)
    await page.evaluate(() => {
      const w = window as unknown as { posesWrites?: number; posesSeen?: MutationObserver };
      w.posesWrites = 0;
      w.posesSeen = new MutationObserver((records) => {
        w.posesWrites = (w.posesWrites ?? 0) + records.length;
      });
      const vp = document.getElementById('vp');
      if (vp !== null) {
        w.posesSeen.observe(vp, { attributes: true, attributeFilter: ['data-poses'] });
      }
    });
    await page.click('#splayer [data-t="play"]');
    await expect(page.locator('#splayer')).toHaveAttribute('data-playing', '1');
    await expect(page.locator('#splayer')).toHaveAttribute('data-playing', '0', {
      timeout: 30_000,
    });
    const writes = await page.evaluate(() => {
      const w = window as unknown as { posesWrites?: number; posesSeen?: MutationObserver };
      w.posesSeen?.disconnect();
      return w.posesWrites ?? -1;
    });
    expect(writes).toBeGreaterThanOrEqual(1);
    expect(writes).toBeLessThanOrEqual(2);
    await expectPosesAt(page, engine, engine.steps);

    // the keys on the list: one move back and forward, the jumps
    await page.click('#slvList .lrow[data-i="0"]');
    await page.keyboard.press('ArrowLeft');
    await expectPosesAt(page, engine, engine.steps - 1);
    await page.keyboard.press('ArrowRight');
    await expectPosesAt(page, engine, engine.steps);
    await page.keyboard.press('Shift+ArrowLeft');
    await expectPosesAt(page, engine, 0);
    // every whole step forward
    for (let s = 1; s <= engine.steps; s++) {
      await page.keyboard.press('ArrowRight');
      await expectPosesAt(page, engine, s);
    }
    await page.keyboard.press('Shift+ArrowLeft');
    await page.keyboard.press('Shift+ArrowRight');
    await expectPosesAt(page, engine, engine.steps);
    // Space plays from the start (it was at the end), Esc pauses, and the
    // pause writes the poses it stopped at
    const atEnd = await attr(page, '#vp', 'data-poses');
    await page.keyboard.press(' ');
    await expect(page.locator('#splayer')).toHaveAttribute('data-playing', '1');
    await page.keyboard.press('Escape');
    await expect(page.locator('#splayer')).toHaveAttribute('data-playing', '0');
    expect(Number(await attr(page, '#splayer', 'data-t'))).toBeLessThan(engine.steps);
    expect(await attr(page, '#vp', 'data-poses')).not.toBe(atEnd);
    // the seek bar: Home and End are its start and end
    await page.focus('#slvMove');
    await page.keyboard.press('Home');
    await expectPosesAt(page, engine, 0);
    await page.keyboard.press('End');
    await expectPosesAt(page, engine, engine.steps);
    // the buttons
    await page.click('#splayer [data-t="start"]');
    await expectPosesAt(page, engine, 0);
    await page.click('#splayer [data-t="fwd"]');
    await expectPosesAt(page, engine, 1);
    await page.click('#splayer [data-t="end"]');
    await expectPosesAt(page, engine, engine.steps);
    await page.click('#splayer [data-t="back"]');
    await expectPosesAt(page, engine, engine.steps - 1);

    // the piece chips: solid → wire frame → hidden, Show all
    const chip = page.locator('#slvPcs .pvc').first();
    const piece = await chip.getAttribute('data-p');
    await chip.click();
    await expect(page.locator(`#slvPcs .pvc[data-p="${piece ?? ''}"]`)).toHaveAttribute(
      'data-mode',
      'wire',
    );
    await expect(page.locator('#vp')).toHaveAttribute(
      'data-solution-pieces',
      new RegExp(`(^| )${piece ?? ''}:s\\d+:wire:`),
    );
    await page.locator(`#slvPcs .pvc[data-p="${piece ?? ''}"]`).click();
    await expect(page.locator('#vp')).toHaveAttribute(
      'data-solution-pieces',
      new RegExp(`(^| )${piece ?? ''}:s\\d+:hidden:off`),
    );
    await page.click('#slvShowAll');
    await expect(page.locator('#slvPcs .pvc[data-mode="solid"]')).toHaveCount(
      await page.locator('#slvPcs .pvc').count(),
    );
    expectNoRefusal(log);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('Display ▸ Labels: the pieces’ names (S2) and labels on the solution, settings kept out of Search Options', async () => {
  test.setTimeout(120_000);
  const a = await launch();
  const page = a.page;
  try {
    await openFixture(page, 'Bermuda.xmpuzzle');
    await toSolver(page);
    expect(await page.locator('#slvOpts').innerHTML()).not.toContain('piece labels');
    await runButton(page, 'start');
    await runEnded(page, 'finished');
    const vp = page.locator('#vp');
    await expect.poll(() => attr(page, '#vp', 'data-piece-labels')).toBe('');
    // on: a label on each piece shown; off again: none
    await display(page, 'solvedNames');
    await expect(vp).toHaveAttribute('data-piece-labels', /\S/);
    await page.click('#bDisp');
    await expect(page.locator('#pop [data-k="solvedNames"]')).toHaveAttribute(
      'aria-checked',
      'true',
    );
    await page.keyboard.press('Escape');
    // Bermuda's shapes have one-letter names: "S2 - A" with both on, "A" alone
    await expect(vp).toHaveAttribute('data-piece-labels', /^\d+:S\d+( \d+:S\d+)*$/);
    await display(page, 'solvedLabels');
    await expect(vp).toHaveAttribute('data-piece-labels', /^\d+:S\d+ - [A-Z]( \d+:S\d+ - [A-Z])*$/);
    await display(page, 'solvedNames');
    await expect(vp).toHaveAttribute('data-piece-labels', /^\d+:[A-Z]( \d+:[A-Z])*$/);
    await display(page, 'solvedLabels');
    await expect(vp).toHaveAttribute('data-piece-labels', '');
  } finally {
    await a.close();
  }
});

test('the 3D focus: on Puzzle both cards at 70% of their width; on Solver the Solutions card alone, at 70%', async () => {
  test.setTimeout(120_000);
  const a = await launch();
  const page = a.page;
  const width = async (sel: string): Promise<number> =>
    (await page.locator(sel).boundingBox())?.width ?? 0;
  // the cards' widths once the grid's transition is over
  const settledWidth = async (sel: string, near: number): Promise<void> => {
    await expect.poll(() => width(sel)).toBeGreaterThan(near - 2);
    await expect.poll(() => width(sel)).toBeLessThan(near + 2);
  };
  try {
    await openFixture(page, 'Bermuda.xmpuzzle');
    await page.keyboard.press('Control+2');
    await pzSettled(page);
    const left = await width('#leftP');
    const right = await width('#rightP');
    await page.click('#bF3D');
    await expect(page.locator('#stage')).toHaveClass(/\bf3d\b/);
    await expect(page.locator('#leftP')).toBeVisible();
    await expect(page.locator('#rightP')).toBeVisible();
    await settledWidth('#leftP', left * 0.7);
    await settledWidth('#rightP', right * 0.7);
    // the narrow left card: nothing cut off at its right edge, two tiles a row
    const edge = await page.locator('#leftP').boundingBox();
    for (const sel of ['#pzNew', '#pzAll', '#pzClear', '#pzLibTog']) {
      const b = await page.locator(sel).boundingBox();
      expect(b, sel).not.toBeNull();
      expect((b?.x ?? 0) + (b?.width ?? 0), sel).toBeLessThanOrEqual(
        (edge?.x ?? 0) + (edge?.width ?? 0),
      );
    }
    await expect(page.locator('#pzLibHint')).toBeHidden();
    const tops = await page.$$eval('#pzUsed .ut', (els) =>
      els.slice(0, 2).map((e) => Math.round(e.getBoundingClientRect().top)),
    );
    expect(tops[0]).toBe(tops[1]);
    await page.click('#bF3D');
    await settledWidth('#rightP', right);

    // the Solutions card is as wide as the Puzzle tab's right card
    await toSolver(page);
    await settledWidth('#rightS', right);
    await page.click('#bF3D');
    await expect(page.locator('#stage')).toHaveClass(/\bf3d\b/);
    await expect(page.locator('#leftS')).toBeHidden();
    await expect(page.locator('#rightS')).toBeVisible();
    await settledWidth('#rightS', right * 0.7);
    await page.click('#bF3D');
    await expect(page.locator('#leftS')).toBeVisible();
  } finally {
    await a.close();
  }
});

test('the list: sorted every way as solution.page, paged, its keys; every Remove variant asks', async () => {
  test.setTimeout(120_000);
  const { dir, log } = tmpLog();
  const a = await launch({ callLog: log });
  const page = a.page;
  try {
    await openFixture(page, 'SolidSixPieceBurrs.xmpuzzle');
    await toSolver(page);
    const p = await shownProblem(page);
    const total = (await pageIds(page, p)).length;
    expect(total).toBeGreaterThan(250);
    await expect(page.locator('#slvCount')).toHaveText(String(total));

    const checkSort = async (sortBy: string, descending: boolean): Promise<void> => {
      await expect(page.locator('#slvSel')).toHaveAttribute(
        'data-sort',
        `${sortBy}:${descending ? 'desc' : 'asc'}`,
      );
      await listCurrent(page);
      const want = await pageIds(page, p, sortBy, descending);
      const rows = await listRows(page);
      expect(rows.length).toBeGreaterThan(5);
      for (const r of rows) {
        expect(r.id, `${sortBy} row ${String(r.i)}`).toBe(want[r.i]);
      }
    };
    // the saved order, then each header: its first way, the other, the saved order again
    await checkSort('list', false);
    for (const [k, first] of [
      ['assembly', false],
      ['level', true],
      ['moves', true],
      ['pieces', true],
    ] as const) {
      await page.click(`#slvHead [data-sort="${k}"]`);
      await checkSort(k, first);
      await page.click(`#slvHead [data-sort="${k}"]`);
      await checkSort(k, !first);
      await page.click(`#slvHead [data-sort="${k}"]`);
      await checkSort('list', false);
    }

    // the keys on the list: End pages to the end, PgUp 8 back, Home the first
    await page.click('#slvList .lrow[data-i="0"]');
    await page.keyboard.press('End');
    await expect(page.locator(`#slvList .lrow.sel[data-i="${String(total - 1)}"]`)).toHaveCount(1);
    await listCurrent(page);
    const ids = await pageIds(page, p);
    for (const r of await listRows(page)) {
      expect(r.id).toBe(ids[r.i]);
    }
    await page.keyboard.press('PageUp');
    await expect(page.locator(`#slvList .lrow.sel[data-i="${String(total - 9)}"]`)).toHaveCount(1);
    await page.keyboard.press('ArrowUp');
    await expect(page.locator(`#slvList .lrow.sel[data-i="${String(total - 10)}"]`)).toHaveCount(1);
    await page.keyboard.press('Home');
    await expect(page.locator('#slvList .lrow.sel[data-i="0"]')).toHaveCount(1);
    // the slider view shows the same solution
    await page.click('#slvViewSeg [data-v="slider"]');
    await expect(page.locator('#slvNavT')).toHaveText(
      new RegExp(`assemblies —1 of ${String(total)}$`, 'i'),
    );
    await page.click('#slvSel .nb[data-n="1"]');
    await expect(page.locator('#slvNavT')).toHaveText(
      new RegExp(`assemblies —2 of ${String(total)}$`, 'i'),
    );
    await expect(page.locator('#splayer')).toHaveAttribute('data-solution', ids[1] ?? '');
    await page.click('#slvViewSeg [data-v="list"]');

    // Del on the list removes the selected solution, asking first; Cancel keeps it
    await page.click('#slvList .lrow[data-i="5"]');
    await page.keyboard.press('Delete');
    await confirm(page, /^Delete 1 solution\?$/, false);
    expect(await pageIds(page, p)).toHaveLength(total);
    await page.keyboard.press('Delete');
    await confirm(page, /^Delete 1 solution\?$/, true);
    await solverSettled(page);
    let now = await pageIds(page, p);
    expect(now).toHaveLength(total - 1);
    expect(now).not.toContain(ids[5]);
    await expect(page.locator('#slvCount')).toHaveText(String(total - 1));
    // undoable
    await page.keyboard.press('Control+z');
    await expect(page.locator('#slvCount')).toHaveText(String(total));
    await solverSettled(page);

    // this one only, all before, all after, all: each asks first
    await page.click('#slvList .lrow[data-i="3"]');
    await manage(page, 'at');
    await confirm(page, /^Delete 1 solution\?$/, true);
    await solverSettled(page);
    now = await pageIds(page, p);
    expect(now).toEqual(ids.filter((_, i) => i !== 3));
    await page.click('#slvList .lrow[data-i="3"]');
    await manage(page, 'before');
    // behind the question the keys do not act (cleanup item 6.4): Ctrl+Z
    // undoes nothing, Del asks nothing more, and Tab stays in it
    await expect(page.locator('#confirm h3')).toHaveText(/^Delete 3 solutions\?$/);
    const revision = await page.locator('#stage').getAttribute('data-revision');
    await page.keyboard.press('Control+z');
    await page.keyboard.press('Delete');
    for (let i = 0; i < 3; i++) {
      await page.keyboard.press('Tab');
    }
    expect(
      await page.evaluate(() =>
        document.getElementById('confirm')?.contains(document.activeElement),
      ),
    ).toBe(true);
    await solverSettled(page);
    await expect(page.locator('#stage')).toHaveAttribute('data-revision', revision ?? '');
    expect(await pageIds(page, p)).toEqual(ids.filter((_, i) => i !== 3));
    await confirm(page, /^Delete 3 solutions\?$/, true);
    await solverSettled(page);
    now = await pageIds(page, p);
    expect(now).toEqual(ids.slice(4));
    const left = now.length;
    await page.click('#slvList .lrow[data-i="0"]');
    await page.keyboard.press('PageDown');
    await page.keyboard.press('PageDown');
    await expect(page.locator('#slvList .lrow.sel[data-i="16"]')).toHaveCount(1);
    await manage(page, 'after');
    await confirm(page, new RegExp(`^Delete ${String(left - 17)} solutions\\?$`), true);
    await solverSettled(page);
    now = await pageIds(page, p);
    expect(now).toEqual(ids.slice(4, 21));
    await manage(page, 'all');
    await confirm(page, /^Delete 17 solutions\?$/, false);
    expect(await pageIds(page, p)).toHaveLength(17);
    await manage(page, 'all');
    await confirm(page, /^Delete 17 solutions\?$/, true);
    await solverSettled(page);
    expect(await pageIds(page, p)).toEqual([]);
    await expect(page.locator('#slvCount')).toHaveText('0');
    await expect(page.locator('#splayer')).toHaveAttribute('data-solution', '');
    expectNoRefusal(log);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('Analyse: what does not come apart is marked, the rest removed; a stop keeps what was done', async () => {
  test.setTimeout(180_000);
  const { dir, log } = tmpLog();
  const a = await launch({ callLog: log });
  const page = a.page;
  try {
    // PelikanBurr solved without take-apart: 12 assemblies, one comes apart
    await openFixture(page, 'PelikanBurr.xmpuzzle');
    await toSolver(page);
    const p = await shownProblem(page);
    await runButton(page, 'start');
    await runEnded(page, 'finished');
    const fromCli = cliJson(resolve(FIXTURES, 'PelikanBurr.xmpuzzle'), []);
    await expect(page.locator('#slvCount')).toHaveText('12');
    await expect(page.locator('#slvList .lrow .c5[title="Disassembly not checked"]')).toHaveCount(
      12,
    );
    // solved without Disassemble: no player until a disassembly is stored
    await expect(page.locator('#splayer')).toBeHidden();
    // a brick puzzle's Manage menu has the three analyses (cleanup item 6.5)
    await page.click('#slvAct [data-a="manage"]');
    await expect(page.locator('#pop [data-k^="ad"]')).toHaveCount(3);
    // and the two Remove swaps (solution-swaps.e2e.ts)
    await expect(page.locator('#pop [data-k^="sw"]')).toHaveCount(2);
    await page.keyboard.press('Escape');
    await manage(page, 'ada');
    await expect(page.locator('#slvList .lrow .c5.ok')).toHaveCount(fromCli.solutions, {
      timeout: 60_000,
    });
    await solverSettled(page);
    await expect(page.locator('#slvList .lrow .c5.bad')).toHaveCount(12 - fromCli.solutions);
    await expect(page.locator('#slvList .lrow .c5.bad').first()).toHaveAttribute(
      'title',
      'Cannot be disassembled',
    );
    const bad = page.locator('#slvList .lrow:has(.c5.bad)').first();
    await bad.click();
    await expect(page.locator('#splayer')).toBeHidden();
    await manage(page, 'nda');
    await confirm(page, /^Delete the solutions without a disassembly\?$/, true);
    await solverSettled(page);
    const rows = await engineCall<{ rows: { disassembly: string }[] }>(page, 'solution.page', {
      problem: p,
    });
    expect(rows.rows.map((r) => r.disassembly)).toEqual(['tree']);
    await expect(page.locator('#splayer')).toBeVisible();
    await expect(page.locator('#splayer')).toHaveAttribute('data-ready', '1');
    // its moves dropped, the level kept (no player again); analysed again, they come back
    await page.click('#slvList .lrow[data-i="0"]');
    await manage(page, 'ddc');
    await expect(page.locator('#slvList .lrow[data-i="0"]')).toHaveAttribute('data-da', 'summary');
    await expect(page.locator('#splayer')).toBeHidden();
    await solverSettled(page);
    await manage(page, 'adc');
    await expect(page.locator('#slvList .lrow[data-i="0"]')).toHaveAttribute('data-da', 'tree');
    await expect(page.locator('#splayer')).toHaveAttribute('data-ready', '1');
    await solverSettled(page);
    // Enter plays it from the list
    await page.click('#slvList .lrow[data-i="0"]');
    await page.keyboard.press('Enter');
    await expect(page.locator('#splayer')).toHaveAttribute('data-playing', '1');
    await page.keyboard.press('Enter');
    await expect(page.locator('#splayer')).toHaveAttribute('data-playing', '0');

    // a box of dominoes kept whole (Limit 0, 83442 assemblies) without take-apart, analysed and stopped
    await newDocument(page, 'bricks');
    await engineCall(page, 'settings.set', { threads: 1 });
    const box = await dominoBox(page, 2, 4, 5);
    await toSolver(page);
    expect(await shownProblem(page)).toBe(box.problem);
    await page.click('#slvOptHead');
    await page.fill('#slvOpts [data-step="keepAtMost"] input', '0');
    await page.locator('#slvOpts [data-step="keepAtMost"] input').press('Tab');
    await runButton(page, 'start');
    await runEnded(page, 'finished');
    const total = (
      await engineCall<{ saved: number }>(page, 'problem.get', { problem: box.problem })
    ).saved;
    expect(total).toBe(83442);
    await page.click('#slvList .lrow[data-i="0"]');
    await manage(page, 'ada');
    await expect(page.locator('#slvAna')).toHaveAttribute('data-active', '1');
    await expect
      .poll(async () => Number(((await page.textContent('#slvAnaN')) ?? '0').split(' ')[0]))
      .toBeGreaterThan(0);
    await page.click('#slvAna [data-a="stopAnalysis"]');
    await expect(page.locator('#slvAna')).toHaveAttribute('data-active', '0', { timeout: 30_000 });
    await solverSettled(page);
    const after = await engineCall<{ rows: { disassembly: string }[] }>(page, 'solution.page', {
      problem: box.problem,
      limit: 10000,
    });
    const done = after.rows.filter((r) => r.disassembly === 'tree').length;
    expect(done).toBeGreaterThan(0);
    expect(done).toBeLessThan(total);
    // what was taken apart comes first (the stored order) and is kept
    expect(after.rows.slice(0, done).every((r) => r.disassembly === 'tree')).toBe(true);
    await expect(page.locator('#slvList .lrow[data-i="0"] .c5')).toHaveClass(/ok/);
    await page.click('#slvList .lrow[data-i="0"]');
    await page.keyboard.press('End');
    await expect(page.locator(`#slvList .lrow[data-i="${String(total - 1)}"] .c5`)).toHaveAttribute(
      'title',
      'Disassembly not checked',
    );
    expectNoRefusal(log);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('a box of dominoes: pause, continue, a save at a save point, abort; a solve then Reset; an error shown', async () => {
  test.setTimeout(180_000);
  const { dir, log } = tmpLog();
  const a = await launch({ callLog: log, autosave: 2 });
  const page = a.page;
  const file = join(dir, 'box.xmpuzzle');
  try {
    await newDocument(page, 'bricks');
    await engineCall(page, 'settings.set', { threads: 1 });
    const box = await dominoBox(page, 2, 4, 5);
    // the puzzle gets a file (its save dialog's, then through the bridge: the
    // test of File ▸ Save is files.e2e.ts)
    await answerDialogs(page, { save: file });
    expect(await page.evaluate(() => window.slApp.chooseSave('puzzle', 'box'))).toBe(file);
    await engineCall(page, 'document.save', { path: file });
    const saved0 = statSync(file).mtimeMs;
    await toSolver(page);
    // with take-apart: a long solve on one thread; the store sees the path at this change
    await page.click('#slvMode [data-m="dis"]');
    await solverSettled(page);
    await expect(page.locator('#fname')).toHaveText(/box\.xmpuzzle/);

    await runButton(page, 'start');
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    await expect
      .poll(async () => Number(await attr(page, '#leftS', 'data-assemblies')))
      .toBeGreaterThan(0);
    // the live preview: the take-aparts' positions in the view while no
    // solution is chosen; switched off in the Search Options (which open
    // while the run freezes them), the view's message is back
    await expect(page.locator('#vp')).toHaveAttribute('data-solution-layer', 'preview');
    await expect(page.locator('#emptyMsg')).toHaveText('');
    await page.click('#slvOptHead');
    await page.click('#slvOpts .switch[data-live]');
    await expect(page.locator('#vp')).toHaveAttribute('data-solution-layer', 'player');
    await expect(page.locator('#emptyMsg')).not.toHaveText('');
    await page.click('#slvOpts .switch[data-live]');
    await expect(page.locator('#vp')).toHaveAttribute('data-solution-layer', 'preview');
    await expect(page.locator('#slvRun [data-r="abort"]')).toBeEnabled();
    await runButton(page, 'pause');
    await runEnded(page, 'paused');
    // a paused run has no preview
    await expect(page.locator('#vp')).toHaveAttribute('data-solution-layer', 'player');
    const pausedAt = Number(await attr(page, '#leftS', 'data-assemblies'));
    expect(pausedAt).toBeGreaterThan(0);
    await expect(page.locator('#slvActivity')).toHaveText('Search paused');
    await expect(page.locator('#slvDetails')).toContainText(/^Scanned .+ search steps\./);
    // Continue stands in Solve's place while the solve is under way (starting over is Abort, then Solve)
    await expect(page.locator('#slvRun [data-r="continue"]')).toBeEnabled();
    await expect(page.locator('#slvRun [data-r="continue"]')).toHaveText('Continue');
    await expect(page.locator('#slvRun [data-r="start"]')).toHaveCount(0);
    await expect(page.locator('#slvRun [data-r="abort"]')).toBeEnabled();
    await expect(page.locator('#slvRun [data-r="pause"]')).toBeDisabled();

    // carried on: the crash recovery journal pauses at a save point, writes
    // the rescue copy (which names the file) and carries on; the puzzle's
    // own file is not touched
    await runButton(page, 'continue');
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    await expect(page.locator('#leftS')).toHaveAttribute('data-autosaved', '1', {
      timeout: 30_000,
    });
    await expect(page.locator('#stage')).toHaveAttribute('data-rescued', /^\d+$/);
    expect((await page.evaluate(() => window.slApp.readRescue()))?.info.path).toBe(file);
    expect(statSync(file).mtimeMs).toBe(saved0);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling', {
      timeout: 15_000,
    });
    await expect
      .poll(async () => Number(await attr(page, '#leftS', 'data-assemblies')))
      .toBeGreaterThan(pausedAt);
    expect(existsSync(file)).toBe(true);

    // aborted: asked first, the results thrown away; once over the button is Reset, grayed with nothing kept
    await runButton(page, 'abort');
    await confirm(page, /^Abort the solve\?$/, false);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    await runButton(page, 'abort');
    await confirm(page, /^Abort the solve\?$/, true);
    await runEnded(page, 'idle');
    await expect(page.locator('#slvRun [data-r="abort"]')).toHaveCount(0);
    await expect(page.locator('#slvRun [data-r="reset"]')).toBeDisabled();
    await expect(page.locator('#slvRun [data-r="continue"]')).toHaveCount(0);
    await expect(page.locator('#slvRun [data-r="start"]')).toHaveText('Solve');
    await expect(page.locator('#slvCount')).toHaveText('0');
    const gone = await engineCall<{ saved: number; state: string }>(page, 'problem.get', {
      problem: box.problem,
    });
    expect(gone).toMatchObject({ saved: 0, state: 'unsolved' });

    // a solve to its end, on a smaller box
    const small = await dominoBox(page, 2, 4, 3);
    await page.click(`#slvProbs .row[data-id="${small.problem}"]`);
    await solverSettled(page);
    expect(await shownProblem(page)).toBe(small.problem);
    await runButton(page, 'start');
    await runEnded(page, 'finished');
    expect(Number(await attr(page, '#leftS', 'data-assemblies'))).toBeGreaterThan(0);
    await expect(page.locator('#slvRun [data-r="abort"]')).toHaveCount(0);
    // the problems list says what it found
    await expect(page.locator(`#slvProbs .row[data-id="${small.problem}"] .st`)).toHaveText(
      /^\d+k? assembl(y|ies)$/,
    );
    // Reset: the finished solve thrown away, asked first, a step Undo takes back
    const kept = Number(await attr(page, '#leftS', 'data-assemblies'));
    await runButton(page, 'reset');
    await confirm(page, /^Reset the problem\?$/, true);
    await expect(page.locator('#slvActivity')).toHaveText('Ready to Solve');
    await expect(page.locator('#slvRun [data-r="reset"]')).toBeDisabled();
    expect(
      await engineCall<{ saved: number; state: string }>(page, 'problem.get', {
        problem: small.problem,
      }),
    ).toMatchObject({ saved: 0, state: 'unsolved' });
    await engineCall(page, 'edit.undo');
    await expect(page.locator('#slvActivity')).toHaveText('Search finished');
    expect(Number(await attr(page, '#leftS', 'data-assemblies'))).toBe(kept);
    await expect(page.locator('#slvRun [data-r="reset"]')).toBeEnabled();
    // the run itself is a step (cleanup item 15.5): Edit ▸ Undo names it and
    // takes its results out, Redo brings them back
    const steps = await engineCall<{ undo: string[] }>(page, 'edit.history');
    expect(steps.undo.at(-1)).toMatch(/^Solve P\d+$/);
    await expect
      .poll(async () => (await menuItem(page, 'undo'))?.label)
      .toBe(`Undo ${steps.undo.at(-1) ?? ''}`);
    await engineCall(page, 'edit.undo');
    await expect(page.locator('#slvActivity')).toHaveText('Ready to Solve');
    await expect(page.locator('#slvRun [data-r="reset"]')).toBeDisabled();
    expect(
      await engineCall<{ saved: number; state: string }>(page, 'problem.get', {
        problem: small.problem,
      }),
    ).toMatchObject({ saved: 0, state: 'unsolved' });
    await expect
      .poll(async () => (await menuItem(page, 'redo'))?.label)
      .toBe(`Redo ${steps.undo.at(-1) ?? ''}`);
    await engineCall(page, 'edit.redo');
    await expect(page.locator('#slvActivity')).toHaveText('Search finished');
    expect(Number(await attr(page, '#leftS', 'data-assemblies'))).toBe(kept);
    await expect(page.locator('#slvRun [data-r="reset"]')).toBeEnabled();

    // the error run of the contract suite: three unit cubes cannot fill a 2x2x2 box
    const big = (await engineCall<{ shape: string }>(page, 'shape.create', { size: [2, 2, 2] }))
      .shape;
    await engineCall(page, 'shape.setBox', {
      shape: big,
      tool: 'fixed',
      from: [0, 0, 0],
      to: [1, 1, 1],
    });
    const unit = (await engineCall<{ shape: string }>(page, 'shape.create', { size: [1, 1, 1] }))
      .shape;
    await engineCall(page, 'shape.setCells', { shape: unit, tool: 'fixed', cells: [[0, 0, 0]] });
    const q = (await engineCall<{ problem: string }>(page, 'problem.create')).problem;
    await engineCall(page, 'problem.setResult', { problem: q, shape: big });
    await engineCall(page, 'problem.setPieceCount', { problem: q, shape: unit, min: 3, max: 3 });
    await page.click(`#slvProbs .row[data-id="${q}"]`);
    await solverSettled(page);
    await runButton(page, 'start');
    await runEnded(page, 'error');
    const status = await engineCall<{ failure: { message: string } }>(page, 'solve.status', {
      problem: q,
    });
    await expect(page.locator('#slvFail')).toContainText(status.failure.message);
    await expect(page.locator('#slvActivity')).toHaveText('Search failed');
    expectNoRefusal(log);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('two problems solved at once; sliding and stacking solved', async () => {
  test.setTimeout(180_000);
  const { dir, log } = tmpLog();
  const a = await launch({ callLog: log });
  const page = a.page;
  try {
    await newDocument(page, 'bricks');
    await engineCall(page, 'settings.set', { threads: 1 });
    const one = await dominoBox(page, 2, 4, 5);
    const two = await dominoBox(page, 2, 4, 5);
    await toSolver(page);
    expect(await shownProblem(page)).toBe(one.problem);
    // the first with take-apart
    await page.click('#slvMode [data-m="dis"]');
    await solverSettled(page);
    await runButton(page, 'start');
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');

    // the second meanwhile
    await expect(page.locator(`#slvProbs .row[data-id="${one.problem}"]`)).toContainText('solving');
    await page.click(`#slvProbs .row[data-id="${two.problem}"]`);
    await expect(page.locator('#leftS')).toHaveAttribute('data-problem', two.problem);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'idle');
    await page.click('#slvMode [data-m="dis"]');
    await expect(page.locator('#slvMode .mcard[data-m="dis"]')).toHaveClass(/on/);
    await expect(page.locator('#stage')).toHaveAttribute('data-busy', '0');
    await runButton(page, 'start');
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    const s1 = await engineCall<{ state: string }>(page, 'solve.status', { problem: one.problem });
    expect(s1.state).toBe('assembling');
    await runButton(page, 'pause');
    await runEnded(page, 'paused');
    await expect(page.locator(`#slvProbs .row[data-id="${two.problem}"] .st`)).toHaveText('paused');
    // the first still runs
    await page.click(`#slvProbs .row[data-id="${one.problem}"]`);
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    await runButton(page, 'pause');
    await runEnded(page, 'paused');

    // aborted, the lists can change again
    await toSolver(page);
    await runButton(page, 'abort');
    await confirm(page, /^Abort the solve\?$/, true);
    await runEnded(page, 'idle');
    await page.keyboard.press('Control+2');
    const before = (await engineCall<{ problems: unknown[] }>(page, 'document.get')).problems
      .length;
    await page.click('#pzNew');
    await expect
      .poll(
        async () =>
          (await engineCall<{ problems: unknown[] }>(page, 'document.get')).problems.length,
      )
      .toBe(before + 1);
    // the Puzzle shows the new problem (its reads done) before another document comes
    await pzSettled(page);
    await expect(page.locator('#leftP')).toHaveAttribute('data-problem', /^p\d+$/);

    // a sliding puzzle solves as shapelogic_cli solves it (the Sliding Puzzle Solver),
    // and its solution plays along its routes
    await openFixture(page, 'test_sliding_solver.xmpuzzle');
    await toSolver(page);
    const sp = await shownProblem(page);
    await page.click('#slvMode [data-m="dis"]');
    await expect(page.locator('#slvMode .mcard[data-m="dis"]')).toHaveClass(/on/);
    await solverSettled(page);
    await runButton(page, 'start');
    await runEnded(page, 'finished');
    const slid = cliJson(resolve(FIXTURES, 'test_sliding_solver.xmpuzzle'));
    expect(Number(await attr(page, '#leftS', 'data-assemblies'))).toBe(slid.assemblies);
    expect(Number(await attr(page, '#leftS', 'data-solutions'))).toBe(slid.solutions);
    await expect(page.locator('#slvSols')).toHaveText(String(slid.solutions));
    await expect(page.locator('#slvDetails')).toContainText(/^Scanned .+ arrangements\./);
    // its one solution's moves, under the Activity line
    const slideRow = await engineCall<{ rows: { moves: number | null }[] }>(page, 'solution.page', {
      problem: sp,
      limit: 1,
    });
    await expect(page.locator('#slvMoves')).toHaveText(String(slideRow.rows[0]?.moves));
    await expect(page.locator(`#slvProbs .row[data-id="${sp}"] .st`)).toHaveText(
      `${String(slideRow.rows[0]?.moves)} moves`,
    );
    await expect(page.locator('#splayer')).toHaveAttribute('data-ready', '1');
    await expect(page.locator('#vp')).toHaveAttribute('data-solution-view', 'playback');
    const slide = await enginePoses(page, sp, await attr(page, '#splayer', 'data-solution'));
    expect(slide.steps).toBe(81);
    expect(Number(await attr(page, '#splayer', 'data-steps'))).toBe(81);
    await expectPosesAt(page, slide, 0);
    await page.click('#splayer [data-t="end"]');
    await expectPosesAt(page, slide, 81);
    await expect(page.locator('#emptyMsg')).toHaveText('');
    // a stacking puzzle solves as shapelogic_cli solves it (the Stacking Solver, its board's)
    await openFixture(page, 'test_stacking_hanoi.xmpuzzle');
    await toSolver(page);
    await expect(page.locator('#emptyMsg')).toHaveText('Run the solver to see solutions here');
    await runButton(page, 'start');
    await runEnded(page, 'finished');
    const stacked = cliJson(resolve(FIXTURES, 'test_stacking_hanoi.xmpuzzle'), [
      '--solver',
      'stacking',
      '--panex-dir',
      '',
    ]);
    expect(Number(await attr(page, '#leftS', 'data-solutions'))).toBe(stacked.solutions);
    await expect(page.locator('#splayer')).toHaveAttribute('data-steps', '7');
    await expect(page.locator('#slvProbs .row .st')).toHaveText('7 moves');
    expectNoRefusal(log);
  } finally {
    await a.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test('the crash recovery journal keeps a puzzle without a file in the rescue copy too', async () => {
  test.setTimeout(120_000);
  const { log } = tmpLog();
  // saves no closer than two seconds (a minute in the app)
  const a = await launch({ callLog: log, autosave: 2 });
  const page = a.page;
  try {
    await newDocument(page, 'bricks');
    await engineCall(page, 'settings.set', { threads: 1 });
    await dominoBox(page, 2, 4, 5);
    await toSolver(page);
    await expect(page.locator('#fname')).toHaveText(/^Untitled/);
    // not an option: the Search Options have no box for it
    await page.click('#slvOptHead');
    await expect(page.locator('#slvOpts .switch[data-o="justCount"]')).toBeVisible();
    await expect(page.locator('#slvOpts .switch[data-o="autosave"]')).toHaveCount(0);
    // with take-apart: a long solve on one thread
    await page.click('#slvMode [data-m="dis"]');
    await solverSettled(page);
    await runButton(page, 'start');
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling');
    // a save point: the rescue copy is written, and the solve carries on
    await expect(page.locator('#leftS')).toHaveAttribute('data-autosaved', '1', {
      timeout: 30_000,
    });
    await expect(page.locator('#stage')).toHaveAttribute('data-rescued', /^\d+$/);
    await expect(page.locator('#fname')).toHaveText(/^Untitled/);
    const at = Number(await attr(page, '#leftS', 'data-assemblies'));
    await expect(page.locator('#leftS')).toHaveAttribute('data-state', 'assembling', {
      timeout: 15_000,
    });
    await expect
      .poll(async () => Number(await attr(page, '#leftS', 'data-assemblies')))
      .toBeGreaterThan(at);
    const found = await page.evaluate(() => window.slApp.readRescue());
    expect(found?.info.path).toBeNull();
    await runButton(page, 'abort');
    await confirm(page, /^Abort the solve\?$/, true);
    await runEnded(page, 'idle');
  } finally {
    await a.close();
  }
});

test('the card shows each box of the boxes’ table on the puzzle types it names, in its order', async () => {
  const a = await launch();
  const page = a.page;
  /** The switches the card shows in a section. */
  const switches = (section: string) =>
    page
      .locator(`#${section} .switch[data-o]`)
      .evaluateAll((els) => els.map((e) => (e as HTMLElement).dataset.o));
  const wanted = (kind: PuzzleKind, at: 'mode' | 'options') =>
    BOXES.filter((b) => b.at === at && showsOn(b, kind) && b.name !== 'disassemble').map(
      (b) => b.name,
    );
  try {
    const kinds: [PuzzleKind, () => Promise<unknown>][] = [
      ['brick', () => newDocument(page, 'bricks').then(() => dominoBox(page, 2, 2, 2))],
      ['tilted', () => openFixture(page, 'tilted/TriplePlay.xmpuzzle')],
      ['sliding', () => openFixture(page, 'test_sliding_solver.xmpuzzle')],
      ['stacking', () => openFixture(page, 'test_stacking_hanoi.xmpuzzle')],
    ];
    for (const [kind, open] of kinds) {
      await open();
      await toSolver(page);
      if (!(await page.locator('#slvOpts').isVisible())) {
        await page.click('#slvOptHead');
      }
      expect(await switches('slvOpts'), kind).toEqual(wanted(kind, 'options'));
      // the take-apart is the mode cards'; with it, what goes with it
      await expect(page.locator('#slvMode .mcard[data-m="dis"]')).toHaveCount(1);
      if (kind === 'brick') {
        await page.click('#slvMode [data-m="dis"]');
        await solverSettled(page);
      }
      if (
        await page
          .locator('#slvMode .mcard[data-m="dis"]')
          .evaluate((e) => e.classList.contains('on'))
      ) {
        expect(await switches('slvMode'), kind).toEqual(wanted(kind, 'mode'));
      }
    }
  } finally {
    await a.close();
  }
});

test('the settings’ Search Options are what a problem’s search options start at', async () => {
  const a = await launch();
  const page = a.page;
  try {
    await newDocument(page, 'bricks');
    await dominoBox(page, 2, 2, 2);
    await toSolver(page);
    await page.click('#slvOptHead');
    const mirrors = page.locator('#slvOpts .switch[data-o="keepMirrors"]');
    const limit = page.locator('#slvOpts [data-step="keepAtMost"] input');
    await expect(mirrors).toHaveAttribute('aria-checked', 'false');
    await expect(limit).toHaveValue('100');

    // the page: below Solver, its note, the options with the puzzle types that have them
    await page.keyboard.press('Control+,');
    await expect(page.locator('#setNav button')).toHaveText([
      'General',
      'Grid editor',
      '3D view',
      'Solver',
      'Search Options',
      'Keyboard shortcuts',
    ]);
    await page.click('#setNav [data-p="search"]');
    await expect(page.locator('#setNote')).toContainText(
      'These are the defaults for the Search Options shown in the Solver',
    );
    const row = (name: string) =>
      page.locator('#setPg .setrow', {
        has: page.locator('b', { hasText: new RegExp(`^${name}$`) }),
      });
    await expect(row('Just Count').locator('em.only')).toHaveCount(0);
    await expect(row('Just Levels').locator('em.only')).toHaveText(
      '(Only: Normal Burrs, Stacking)',
    );
    await expect(row('Allow Nested Slides').locator('em.only')).toHaveText('(Only: Sliding)');
    await expect(row('Keep Mirror Solutions').locator('em.only')).toHaveText(
      '(Only: Normal Burrs)',
    );
    await expect(page.locator('#setPg .setrow b')).toHaveText([
      'Live preview',
      'Always show Assemblies',
      'Just Count',
      'Just Levels',
      'Keep Mirror Solutions',
      'Keep Rotated Solutions',
      'Deep Symmetry Check',
      'Strict Color Restrictions',
      'Allow any orientation for unplaced pieces',
      'Include mirrored orientations',
      'Allow Nested Slides',
      'Allow Partially Nested',
      'Allow Vertical Moves',
      'Automatically use optimized paths',
      'Solver type',
      'Keep every n-th',
      'Limit',
    ]);

    // a default changed: the problem, which stored none, shows it at once;
    // Live preview is the switch at the top of the Solver's Search Options
    const live = page.locator('#slvOpts .row2').first().locator('.switch[data-live]');
    await expect(live).toHaveAttribute('aria-checked', 'true');
    await page.click('#setPg .switch[data-k="livePreview"]');
    await page.click('#setPg .switch[data-k="optKeepMirrors"]');
    await page.locator('#setPg [data-step="optKeepAtMost"] input').fill('250');
    await page.locator('#setPg [data-step="optKeepAtMost"] input').press('Enter');
    await expect(page.locator('#setPg [data-step="optKeepAtMost"] input')).toHaveValue('250');
    await page.click('#setPg [data-step="optKeepAtMost"] [data-sd="1"]');
    await expect(page.locator('#setPg [data-step="optKeepAtMost"] input')).toHaveValue('260');
    await page.keyboard.press('Escape');
    await expect(mirrors).toHaveAttribute('aria-checked', 'true');
    await expect(limit).toHaveValue('260');
    await expect(live).toHaveAttribute('aria-checked', 'false');
    await live.click();
    await expect(live).toHaveAttribute('aria-checked', 'true');

    // changed on the Solver tab: the problem's own from now on, the default as it was
    await mirrors.click();
    await solverSettled(page);
    await expect(mirrors).toHaveAttribute('aria-checked', 'false');
    await limit.fill('40');
    await limit.press('Tab');
    await expect(limit).toHaveValue('40');
    await page.keyboard.press('Control+,');
    await page.click('#setNav [data-p="search"]');
    await expect(page.locator('#setPg .switch[data-k="optKeepMirrors"]')).toHaveAttribute(
      'aria-checked',
      'true',
    );
    await expect(page.locator('#setPg .switch[data-k="livePreview"]')).toHaveAttribute(
      'aria-checked',
      'true',
    );
    await expect(page.locator('#setPg [data-step="optKeepAtMost"] input')).toHaveValue('260');
    // the default moved again: the problem keeps what it stored, the limit what was typed
    await page.click('#setPg .switch[data-k="optKeepRotations"]');
    await page.click('#setPg [data-step="optKeepAtMost"] [data-sd="-1"]');
    await page.keyboard.press('Escape');
    await expect(mirrors).toHaveAttribute('aria-checked', 'false');
    await expect(page.locator('#slvOpts .switch[data-o="keepRotations"]')).toHaveAttribute(
      'aria-checked',
      'false',
    );
    await expect(limit).toHaveValue('40');

    // Reset section: the shipped defaults
    await page.keyboard.press('Control+,');
    await page.click('#setNav [data-p="search"]');
    await page.click('#setPg [data-reset="search"]');
    await expect(page.locator('#setPg .switch[data-k="optKeepMirrors"]')).toHaveAttribute(
      'aria-checked',
      'false',
    );
    await expect(page.locator('#setPg [data-step="optKeepAtMost"] input')).toHaveValue('100');
    await page.keyboard.press('Escape');
  } finally {
    await a.close();
  }
});
