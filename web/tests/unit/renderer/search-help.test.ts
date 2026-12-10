// SPDX-License-Identifier: GPL-3.0-or-later
//
// About the Search Types (src/renderer/solver/search-help-text.ts): every
// choice a sliding search asks of the user is there under the app's own
// name (Choose Search Type's types, the disk stop's and the long search
// notice's buttons, the Search Options' boxes, Settings ▸ Solver's rows),
// no word of how the search works inside, short enough to read in about
// two minutes; its HTML escaped with the names in bold; the guide's
// section it links to exists; and the Solver card offers it on sliding
// puzzles only.

import { readFileSync } from 'node:fs';
import { resolve } from 'node:path';

import { describe, expect, it } from 'vitest';

import { HELP_URLS, helpUrl } from '../../../src/engine/app-bridge.ts';
import { longSearchButtons } from '../../../src/renderer/solver/long-search.ts';
import { LABEL } from '../../../src/renderer/solver/option-text.ts';
import {
  helpHtml,
  SEARCH_HELP_GUIDE,
  SEARCH_HELP_PICK,
  SEARCH_HELP_SECTIONS,
  SEARCH_HELP_TITLE,
  searchHelpHtml,
  searchHelpLines,
  searchHelpShown,
} from '../../../src/renderer/solver/search-help-text.ts';
import { searchTypeText } from '../../../src/renderer/solver/search-type.ts';
import { switchButtons } from '../../../src/renderer/solver/switch-offer.ts';
import type { SwitchOffer } from '../../../src/renderer/solver/switch-offer.ts';

const ROOT = resolve(import.meta.dirname, '../../../..');
const text = searchHelpLines().join('\n');
const names = SEARCH_HELP_SECTIONS.flatMap((s) => s.entries.map((e) => e.name));

/** A disk stop that offers every way on: the offload folder, Free Disk and Continue, as Relaxed. */
const room = {
  helps: true,
  cuts: false,
  freesBytes: 1e9,
  needBytes: 1e9,
  roomBytes: 2e9,
  window: 3,
};
const fullOffer: SwitchOffer = {
  at: 'note',
  stop: {
    needBytes: 5e9,
    freeBytes: 1e9,
    byLimit: false,
    movableBytes: 4e9,
    offload: true,
    freeDisk: room,
    freeDiskRelaxed: room,
  },
  offload: { folder: '/Volumes/NAS', free: 5e12 },
  keep: room,
  relaxed: room,
  move: 40,
};

describe('About the Search Types', () => {
  it('names the three search types as Choose Search Type does', () => {
    const asked = searchTypeText({
      grid: 9,
      stops: 100,
      gridStops: 10,
      nested: true,
      relaxed: true,
      relaxedWhy: null,
    });
    for (const type of ['Full Search', 'Optimized Paths', 'Relaxed']) {
      expect(asked).toContain(`${type}:`);
      expect(names).toContain(type);
    }
  });

  it('explains every button of Cache Disk Full that changes how the search goes on', () => {
    const labels = switchButtons(fullOffer).map((b) => b.label);
    expect(labels).toEqual([
      'Keep Going (Slower)',
      'Free Disk and Continue',
      'Free Disk and Continue as Relaxed',
      'Pause',
    ]);
    for (const l of labels) {
      expect(names).toContain(l);
    }
    expect(text).toContain('Cache Disk Full');
  });

  it('explains every way of searching the long search notice offers', () => {
    const optimized = longSearchButtons({
      options: { disassemble: true, sliding: { nestedSlides: true, optimizedPaths: true } },
      grid: 4,
      boardRelaxed: true,
    });
    const full = longSearchButtons({
      options: { disassemble: true, sliding: { nestedSlides: true } },
      grid: 4,
      boardRelaxed: true,
    });
    const labels = new Set(
      [...optimized, ...full].filter((b) => b.key !== 'skip').map((b) => b.label),
    );
    expect([...labels].sort()).toEqual([
      'Continue as Relaxed',
      'Start Over with Optimized Paths',
      'Use Less Disk',
    ]);
    for (const l of labels) {
      expect(text).toContain(l);
    }
    expect(text).toContain('This Search Is Taking a Long Time');
  });

  it('explains the Search Options’ boxes and Settings ▸ Solver’s rows by their names', () => {
    expect(names).toEqual(
      expect.arrayContaining([LABEL.optimizedPaths, LABEL.relaxed, LABEL.newestOnly]),
    );
    // the settings dialog's rows, as it titles them, and the choices of When the disk fills
    const settings = readFileSync(resolve(ROOT, 'web/src/renderer/shell/settings.ts'), 'utf8');
    const prefs = readFileSync(resolve(ROOT, 'web/src/renderer/shell/prefs.ts'), 'utf8');
    expect(settings).toContain(`t: 'When the disk fills'`);
    expect(settings).toContain(`t: '${LABEL.newestOnly}'`);
    expect(names).toContain('When the disk fills');
    expect(prefs).toContain(`slideWhenFull: choice(['Ask', 'Switch by itself'], 'Ask')`);
    expect(text).toContain('Ask, the default');
    expect(text).toContain('Switch by itself');
    // the rules of the moves are named as not being search types
    for (const rule of [LABEL.nestedSlides, LABEL.partialNested, LABEL.verticalMoves]) {
      expect(text).toContain(rule);
    }
  });

  it('starts with which to pick, and each entry says what it is', () => {
    expect(SEARCH_HELP_TITLE).toBe('About the Search Types');
    expect(SEARCH_HELP_PICK.length).toBeGreaterThanOrEqual(3);
    expect(text.indexOf('Which should I pick?')).toBeLessThan(text.indexOf('The search types'));
    for (const s of SEARCH_HELP_SECTIONS) {
      for (const e of s.entries) {
        expect(e.text.length, e.name).toBeGreaterThan(0);
        expect(e.text.join(' ').length, e.name).toBeGreaterThan(40);
      }
    }
  });

  it('says nothing of how the search works inside, and stays short', () => {
    const inside =
      /\b(levels?|bitsets?|hash\w*|compress\w*|merg\w*|bfs|bidirectional|state space|window|keys|numbering|cache folder|files?)\b/i;
    for (const line of searchHelpLines()) {
      expect(line).not.toMatch(inside);
    }
    // about two minutes' reading
    expect(text.split(/\s+/).length).toBeLessThan(750);
  });

  it('escapes its words and sets the names marked in bold', () => {
    expect(helpHtml('**A & B** <c>')).toBe('<b>A &amp; B</b> &lt;c&gt;');
    const html = searchHelpHtml();
    expect(html).not.toContain('**');
    expect(html.match(/<dt>/g)).toHaveLength(names.length);
    expect(html).toContain('<dt>Full Search</dt>');
    expect(html).toContain(
      `<dt>${LABEL.newestOnly} <span class="sh-where">Settings ▸ Solver</span></dt>`,
    );
    expect(html).toContain('<b>Free Disk and Continue</b>');
  });

  it('links to the guide’s section on choosing a search, which exists', () => {
    expect(SEARCH_HELP_GUIDE.link).toBe('searchTypes');
    const url = new URL(helpUrl(SEARCH_HELP_GUIDE.link));
    expect(url.origin).toBe('https://shapelogic.xyz');
    expect(HELP_URLS.searchTypes).toBe('/docs/puzzle-types/sliding/#which-search-to-use');
    // the page's source, and the heading its anchor is made from
    const page = readFileSync(
      resolve(ROOT, `site/src/content/docs${url.pathname.replace(/\/$/, '')}.md`),
      'utf8',
    );
    const headings = [...page.matchAll(/^#+ (.+)$/gm)].map((m) =>
      (m[1] ?? '').toLowerCase().replace(/[^a-z0-9]+/g, '-'),
    );
    expect(headings).toContain(url.hash.slice(1));
  });

  it('is offered on the Solver card of sliding puzzles only', () => {
    expect(searchHelpShown('sliding')).toBe(true);
    for (const kind of ['brick', 'tilted', 'stacking'] as const) {
      expect(searchHelpShown(kind)).toBe(false);
    }
  });
});
