// SPDX-License-Identifier: GPL-3.0-or-later
//
// The words of View ▸ Manage Cache and Autosave Files (shell/cache-text.ts;
// docs/PLAN_FINISHED/SLIDE-PAUSE-KEEP-WORK-PLAN.md, F.2): every state's badge
// in words, a running search's row and details apart from a paused one's
// (Solving now with its activity mark, its size growing, its last write
// "now" or "5 s ago", the move under way), its buttons Show Solve and
// Abort and Delete…, the question before it (the search a switch carried
// it on from kept), a search a running solve holds or uses unannounced
// with Delete… off, the row's parts an update changes in place, which
// item stays selected as the list is updated, and what is said when a run
// ends.

import { describe, expect, it } from 'vitest';

import type { SolveProgress } from '../../../src/engine/api.generated.ts';
import type { CacheItem, CacheItemRun, CacheItemState } from '../../../src/engine/app-bridge.ts';
import {
  STATE_WORDS,
  deleteQuestion,
  detailButtons,
  detailHtml,
  detailParts,
  dropHalfQuestion,
  droppedHalfFlash,
  endedNote,
  followSelection,
  halfBuiltText,
  heldOf,
  listHtml,
  rowHtml,
  rowMeta,
  rowParts,
  runDoing,
  runKey,
  writtenText,
} from '../../../src/renderer/shell/cache-text.ts';
import type { Growth, Shown } from '../../../src/renderer/shell/cache-text.ts';

const NOW = 1_700_000_000_000;

const item = (id: string, over: Partial<CacheItem> = {}): CacheItem => ({
  id,
  kind: 'sliding',
  title: 'Paused sliding solve of Fifteen.xmpuzzle, Main',
  about: 'A paused search.',
  bytes: 1_200_000_000,
  puzzle: '/p/Fifteen.xmpuzzle',
  puzzleThere: true,
  puzzleName: null,
  problem: 'Main',
  created: NOW - 3_600_000,
  modified: NOW - 60_000,
  files: ['/c/sliding/slide-a/f1.lvl'],
  moreFiles: 0,
  folders: ['/c/sliding/slide-a'],
  state: 'paused',
  run: null,
  ...over,
});

const runOf = (over: Partial<CacheItemRun> = {}): CacheItemRun => ({
  window: 1,
  here: true,
  problem: 'p1',
  puzzle: 'Fifteen.xmpuzzle',
  problemName: 'Main',
  starting: false,
  since: NOW - 7_200_000,
  usedMs: 7 * 3_600_000 + 12 * 60_000,
  moves: 179,
  doing: 'move 179, 42% expanded',
  ...over,
});

const running = (over: Partial<CacheItemRun> = {}, item_: Partial<CacheItem> = {}): CacheItem =>
  item('run:1/p1', {
    title: 'Sliding solve of Fifteen.xmpuzzle, Main',
    about: 'This search is running: its files are being written as it goes.',
    modified: NOW - 5000,
    state: 'solving',
    run: runOf(over),
    ...item_,
  });

const shown = (growth: [string, Growth][] = []): Shown => ({ now: NOW, growth: new Map(growth) });

describe('every item’s state', () => {
  it('has words and a tip for every state, the running one apart', () => {
    const states: CacheItemState[] = [
      'solving',
      'pausing',
      'paused',
      'switching',
      'kept',
      'goes',
      'notSaved',
      'cutShort',
      'deleting',
      'leftover',
      'recovery',
    ];
    expect(Object.keys(STATE_WORDS).sort()).toEqual([...states].sort());
    for (const s of states) {
      expect(STATE_WORDS[s].label).not.toBe('');
      expect(STATE_WORDS[s].tip).not.toBe('');
    }
    expect(new Set(states.map((s) => STATE_WORDS[s].label)).size).toBe(states.length);
    expect(STATE_WORDS.solving.label).toBe('Solving now');
    // every row carries its badge, the running one the activity mark too
    for (const s of states) {
      const html = rowHtml(item('x', { state: s }), false, shown());
      expect(html).toContain(`data-state="${s}"`);
      expect(html).toContain(`>${STATE_WORDS[s].label}</span>`);
      expect(html.includes('cf-spin')).toBe(s === 'solving');
    }
  });
});

describe('a running search’s row and details', () => {
  it('says Solving now, its size growing and its last write, apart from a paused one', () => {
    const r = running();
    const g = shown([[`1/p1@${String(NOW - 7_200_000)}`, 'growing']]);
    expect(runKey(r)).toBe(`1/p1@${String(NOW - 7_200_000)}`);
    expect(rowMeta(r, g)).toBe('Sliding solve · 1.2 GB, growing · written 5 s ago');
    expect(rowMeta({ ...r, run: runOf({ here: false }) }, g)).toBe(
      'in another window · Sliding solve · 1.2 GB, growing · written 5 s ago',
    );
    expect(rowMeta(item('a'), g)).toContain('Sliding solve · 1.2 GB · ');
    const row = rowHtml(r, true, g);
    expect(row).toContain('class="cf-row run"');
    expect(row).toContain('<span class="cf-st run"');
    expect(row).toContain('data-bytes="1200000000"');
    // before its search wrote a file: Starting, then no files yet
    const fresh = running({ starting: true, doing: '' }, { bytes: 0, files: [], folders: [] });
    expect(rowMeta(fresh, g)).toBe('Sliding solve · Starting');
    expect(rowMeta({ ...fresh, run: runOf({ starting: true }) }, g)).toBe(
      'Sliding solve · No files yet',
    );
  });

  it('titles its details Solving now and says the move under way', () => {
    const parts = detailParts(running(), shown([[runKey(running()) ?? '', 'growing']]));
    expect(parts.map((p) => p.key)).toEqual([
      'head',
      'about',
      'now',
      'used',
      'size',
      'puzzle',
      'problem',
      'created',
      'modified',
      'files',
    ]);
    const html = (key: string): string => parts.find((p) => p.key === key)?.html ?? '';
    expect(html('head')).toContain(
      '<h4 class="run"><i class="cf-spin" aria-hidden="true"></i>Solving now: Fifteen.xmpuzzle, Main</h4>',
    );
    expect(html('about')).toContain(
      'This search is running: its files are being written as it goes',
    );
    expect(html('now')).toContain('Move 179, 42% expanded');
    expect(html('used')).toContain('7 h 12 min');
    expect(html('size')).toContain('1.2 GB, growing');
    expect(html('modified')).toContain('5 s ago');
    // every part is an element of its own, for the update to replace
    for (const p of parts) {
      expect(p.html).toContain(`data-part="${p.key}"`);
    }
    // a starting run: no dates or files yet
    const fresh = detailParts(
      running({ starting: true, doing: '' }, { bytes: 0, files: [], folders: [] }),
      shown(),
    );
    expect(fresh.map((p) => p.key)).toEqual([
      'head',
      'about',
      'now',
      'used',
      'size',
      'puzzle',
      'problem',
    ]);
    // the details' rows sit in their list
    expect(detailHtml(running(), shown())).toContain(
      '<dl class="cf-dl"><div class="cf-r" data-part="now">',
    );
    expect(detailHtml(undefined, shown())).toContain('Select an item above');
  });

  it('names its buttons Show Solve and Abort and Delete…, a paused one’s Open and Delete…', () => {
    expect(detailButtons(running()).map((b) => b.label)).toEqual([
      'Show Solve',
      'Abort and Delete…',
    ]);
    expect(detailButtons(item('a')).map((b) => b.label)).toEqual(['Open', 'Delete…']);
    expect(
      detailButtons(item('r', { kind: 'rescue', state: 'recovery' })).map((b) => b.label),
    ).toEqual(['Delete…']);
    expect(detailButtons(item('a', { puzzle: null }))[0]?.disabled).toBe(true);
  });

  it('offers a search a running solve holds Show Solve of that solve, its Delete… off', () => {
    const kept = item('sliding:slide-k', { state: 'kept', heldBy: runOf({ here: false }) });
    expect(detailButtons(kept).map((b) => [b.label, b.disabled])).toEqual([
      ['Show Solve', false],
      ['Delete…', true],
    ]);
    expect(rowMeta(kept, shown())).toContain('· held by the solve running in another window');
    // a run its window has not told yet, a closed window's being paused: Delete… off alone
    for (const state of ['solving', 'pausing'] as const) {
      expect(detailButtons(item('x', { state })).map((b) => [b.label, b.disabled])).toEqual([
        ['Delete…', true],
      ]);
    }
    expect(heldOf(running(), [kept, item('a')])).toEqual([kept]);
    expect(heldOf(running({ since: 1 }), [kept])).toEqual([]);
  });

  it('gives a row as parts, for an update to change it in place', () => {
    const p = rowParts(running(), true, shown());
    expect(p).toMatchObject({
      id: 'run:1/p1',
      cls: 'cf-row run',
      attrs: { 'data-state': 'solving', 'data-bytes': '1200000000', 'aria-selected': 'true' },
      title: 'Sliding solve of Fifteen.xmpuzzle, Main',
      meta: 'Sliding solve · 1.2 GB · written 5 s ago',
    });
    expect(rowHtml(running(), true, shown())).toContain(
      `<span class="cf-b">${p.badge}</span> <span class="cf-mt">Sliding solve · 1.2 GB · written 5 s ago</span>`,
    );
  });

  it('asks before Abort and Delete what is lost, and in which window it runs', () => {
    const q = deleteQuestion(running());
    expect(q).toMatchObject({
      id: 'cacheFilesAbort',
      title: 'Abort the solve and delete its search?',
      confirm: 'Abort and Delete',
    });
    expect(q.text).toBe(
      'Deleting this search aborts the solve of Fifteen.xmpuzzle, Main running in this window. Its 179 moves so far, 7 h 12 min of work, are lost. Its files (1.2 GB) are deleted once the solve has stopped. This cannot be undone.',
    );
    expect(deleteQuestion(running({ here: false })).text).toContain('running in another window.');
    expect(deleteQuestion(running({ starting: true, moves: 0, usedMs: 0 })).text).toContain(
      'Its moves so far are lost. It has no files yet.',
    );
    // a run a switch carried on from a saved search: that search stays, paused
    const kept = item('sliding:slide-k', { state: 'kept', bytes: 900_000_000, heldBy: runOf() });
    expect(deleteQuestion(running(), [kept]).text).toBe(
      'Deleting this search aborts the solve of Fifteen.xmpuzzle, Main running in this window. The search its switch made so far is lost. Its files (1.2 GB) are deleted once the solve has stopped. The search it was carried on from (900 MB) stays, and the solve stays paused on it, as Abort in the Solver leaves it: Continue carries it on. This cannot be undone.',
    );
    expect(deleteQuestion(item('a'))).toMatchObject({
      id: 'cacheFilesDelete',
      title: 'Delete from the disk?',
      confirm: 'Delete',
    });
    expect(deleteQuestion(item('a')).text).toContain('Its file (1.2 GB) will be deleted');
  });

  it('words a run’s progress', () => {
    const g = (over: Partial<SolveProgress>): SolveProgress =>
      ({
        stage: 'search',
        stopKind: null,
        slidePickingUp: false,
        slideMove: null,
        slidePhase: null,
        searchDepth: 0,
        ...over,
      }) as SolveProgress;
    const move = (over: Record<string, unknown>): SolveProgress['slideMove'] =>
      ({
        level: 179,
        made: false,
        done: 42,
        total: 100,
        part: 1,
        parts: 1,
        ...over,
      }) as SolveProgress['slideMove'];
    expect(runDoing(null)).toBe('');
    expect(runDoing(g({ slideMove: move({}) }))).toBe('move 179, 42% expanded');
    expect(runDoing(g({ slideMove: move({ part: 2, parts: 3 }) }))).toBe(
      'move 179, 42% expanded (part 2 of 3)',
    );
    expect(
      runDoing(
        g({
          slideMove: move({ made: true }),
          slidePhase: { part: 'saving' },
        } as Partial<SolveProgress>),
      ),
    ).toBe('move 179 made, saving');
    expect(runDoing(g({ stage: 'stopping', stopKind: 'pause' }))).toBe(
      'pausing: saving its search',
    );
    expect(runDoing(g({ stage: 'stopping', stopKind: 'abort' }))).toBe('aborting');
    expect(runDoing(g({ slidePickingUp: true }))).toBe('taking up its saved search');
    expect(runDoing(g({ searchDepth: 12 }))).toBe('12 moves deep');
  });
});

describe('the list as it is updated', () => {
  it('says a running search’s last write as now, seconds or minutes ago', () => {
    expect(writtenText(NOW - 1000, NOW)).toBe('now');
    expect(writtenText(NOW - 5000, NOW)).toBe('5 s ago');
    expect(writtenText(NOW - 180_000, NOW)).toBe('3 min ago');
    expect(writtenText(NOW - 2 * 3_600_000, NOW)).toBe('2 h ago');
    expect(writtenText(NOW + 5000, NOW)).toBe('now');
  });

  it('keeps the selection on its item, followed when its folders are grouped anew', () => {
    const a = item('sliding:slide-a');
    const b = item('sliding:slide-b', { folders: ['/c/sliding/slide-b'] });
    const r = running({}, { folders: ['/c/sliding/slide-a', '/c/sliding/slide-c'] });
    expect(followSelection(b, [a, b])).toBe('sliding:slide-b');
    // the run ended: its search paused, listed by its folders
    expect(followSelection(r, [b, a])).toBe('sliding:slide-a');
    // a paused search a run took up: the run's item holds it
    expect(followSelection(a, [r, b])).toBe('run:1/p1');
    // gone: the first
    expect(followSelection(item('sliding:slide-q', { folders: ['/q'] }), [b, a])).toBe(
      'sliding:slide-b',
    );
    expect(followSelection(undefined, [b])).toBe('sliding:slide-b');
    expect(followSelection(a, [])).toBeNull();
    expect(listHtml([], null, shown())).toContain('Nothing here');
  });

  it('says how a run it showed ended', () => {
    const r = running({}, { folders: ['/c/sliding/slide-a'] });
    expect(endedNote(r, item('sliding:slide-a'))).toBe(
      'The solve of Fifteen.xmpuzzle, Main paused: its search is kept, and Continue carries it on.',
    );
    expect(endedNote(r, item('sliding:slide-a', { state: 'notSaved' }))).toBe(
      'The solve of Fifteen.xmpuzzle, Main stopped without saving its search.',
    );
    expect(endedNote(r, undefined)).toBe(
      'The solve of Fifteen.xmpuzzle, Main ended: no search of it is left on the disk.',
    );
  });
});

describe('a paused search’s half-built move (D.8)', () => {
  const half = { folder: '/c/sliding/slide-a', move: 179, bytes: 23e9 };

  it('says its share on a line under the size, with Drop Half-Built Move beside it', () => {
    const paused = item('a', { halfBuilt: [half] });
    const parts = detailParts(paused, shown());
    const keys = parts.map((p) => p.key);
    expect(keys.indexOf('half')).toBe(keys.indexOf('size') + 1);
    const line = parts.find((p) => p.key === 'half')?.html ?? '';
    expect(line).toContain('<dt>Half-built move</dt>');
    expect(line).toContain('Move 179’s work so far, kept by its pause: 23 GB of it');
    expect(line).toContain('data-act="dropHalf"');
    expect(line).toContain('>Drop Half-Built Move</button>');
    expect(halfBuiltText([half, { ...half, move: 1204, bytes: 1e9 }])).toBe(
      'Moves 179 and 1,204’s work so far, kept by its pause: 24 GB of it',
    );
    // none kept, or a running search's (its window's engine is not asked): no line
    expect(detailParts(item('b'), shown()).some((p) => p.key === 'half')).toBe(false);
    expect(
      detailParts(running({}, { halfBuilt: [half] }), shown()).some((p) => p.key === 'half'),
    ).toBe(false);
  });

  it('asks before the drop, saying the search is kept and the move made again', () => {
    expect(dropHalfQuestion(item('a', { halfBuilt: [half] }))).toEqual({
      title: 'Drop the Half-Built Move?',
      text: 'The pause kept the work of move 179 done so far, 23 GB, beside “Paused sliding solve of Fifteen.xmpuzzle, Main”. Dropping it deletes that work from the disk, which cannot be undone: the search is kept, and Continue makes move 179 again from its start.',
    });
  });

  it('says once dropped what the engine freed, or that nothing was left (Audit D’s M10)', () => {
    expect(droppedHalfFlash('Fifteen', 21.5e9)).toBe(
      'Half-built move dropped: Fifteen (22 GB freed)',
    );
    // a row gone stale meanwhile: the engine had nothing left to drop
    expect(droppedHalfFlash('Fifteen', 0)).toBe('No half-built move was left to drop: Fifteen');
  });
});
