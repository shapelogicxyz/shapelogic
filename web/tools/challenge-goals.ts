// SPDX-License-Identifier: GPL-3.0-or-later
//
// The goal pictures of the /challenge/ page's cards (docs/PLAN_FINISHED/CHALLENGE-PLAN.md,
// stage 11): each board's finished tray as the play page's Show goal draws
// it (its own PlayBoard, in the puzzle version's look), taken from the
// built page (site/public/challenge/play/, `just challenge-build` first)
// in Google Chrome (Playwright's `chrome` channel, as the specs) at twice
// the pixels, in the light theme, around the tray transparent, and written
// as WebP into the look's folder, goals/<challenge>.webp, and the board at
// its start before it, starts/<challenge>.webp (shown where a puzzle's
// boards share one goal and differ in their starts: Climb Pro); then
// web/src/challenge/goals.json, which the Astro page reads (each file's
// size and SHA-256, and the SHA-256 of the look's manifest it was drawn
// in, so site/tests/challenge.test.mjs can tell a picture older than its
// look). A puzzle version without a look (no pictures; none now) is drawn
// in its pieces' colors, its pictures in a folder of the version's name and
// `look` null. Nothing is served but files: the page is Vite's preview
// server over the built page, which serves the site's puzzle folder too
// (challenge.vite.config.ts).
//
//   node tools/challenge-goals.ts [challenge...]   (npm run challenge-goals; just challenge-goals)
//
// With challenges named, only their pictures are taken again; the others
// keep their entries in goals.json (which stays in the registry's order).

import { existsSync, mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { createRequire } from 'node:module';
import { join, relative, resolve } from 'node:path';

import { chromium } from '@playwright/test';
import { preview } from 'vite';

import { CHALLENGE_OUT, PUZZLES_PATH } from '../challenge.vite.config.ts';
import { CHALLENGES, snapshotOf } from '../src/challenge/challenges.ts';
import { lookOf } from '../src/challenge/look.ts';
import { LOOK_DIR, PUZZLE_DIR, webpSize } from './challenge-look.ts';
import { ROOT, sha256 } from './challenge-snapshot.ts';

const WEB = resolve(import.meta.dirname, '..');

/** The goals' manifest, read by site/src/pages/challenge/index.astro. */
export const GOALS_FILE = resolve(WEB, 'src/challenge/goals.json');

/** A port of its own: not the dev server's, wrangler's or the specs'. */
const PORT = 4794;

/** The pictures' width in pixels: a card is about 400 CSS px wide, at 2x. */
const WIDTH = 800;

/** One card's picture, as goals.json lists it. */
export interface GoalPicture {
  challenge: string;
  /** Its path on the site. */
  src: string;
  width: number;
  height: number;
  bytes: number;
  sha256: string;
  /** The SHA-256 of the look's manifest it was drawn in; null for a version without a look. */
  look: string | null;
}

/** What the tool uses of sharp (the site's package). */
type Sharp = (input: Buffer) => {
  resize(w: number): {
    webp(o: { quality: number; effort: number }): { toBuffer(): Promise<Buffer> };
  };
};

async function main(asked: readonly string[]): Promise<number> {
  const boards = CHALLENGES.filter((x) => x.test !== true);
  const unknown = asked.filter((id) => !boards.some((c) => c.id === id));
  if (unknown.length > 0) {
    throw new Error(`no challenge ${unknown.join(', ')}`);
  }
  const taken = asked.length === 0 ? boards : boards.filter((c) => asked.includes(c.id));
  const had: { goals: GoalPicture[]; starts?: GoalPicture[] } = existsSync(GOALS_FILE)
    ? (JSON.parse(readFileSync(GOALS_FILE, 'utf8')) as { goals: GoalPicture[] })
    : { goals: [] };
  const sharp = createRequire(resolve(ROOT, 'site/package.json'))('sharp') as Sharp;
  const server = await preview({
    configFile: resolve(WEB, 'challenge.vite.config.ts'),
    build: { outDir: CHALLENGE_OUT },
    preview: { port: PORT, strictPort: true },
    logLevel: 'warn',
  });
  const browser = await chromium.launch({ channel: 'chrome' });
  const goals: GoalPicture[] = [];
  const starts: GoalPicture[] = [];
  try {
    const context = await browser.newContext({
      viewport: { width: 1800, height: 1100 },
      deviceScaleFactor: 2,
      colorScheme: 'light',
    });
    const page = await context.newPage();
    const bad: string[] = [];
    page.on('pageerror', (e) => bad.push(e.message));
    page.on('response', (r) => {
      if (r.status() >= 400 && r.url().includes(PUZZLES_PATH)) {
        bad.push(`${String(r.status())} ${r.url()}`);
      }
    });
    // a board's picture: its drawing once every picture in it has loaded (the page's own
    // code, as text: this file has no DOM types), at WIDTH pixels, in the version's folder
    const picture = async (
      c: (typeof boards)[number],
      board: string,
      folder: string,
    ): Promise<GoalPicture> => {
      const look = lookOf(c.puzzle);
      const name = look?.name ?? snapshotOf(c.puzzle)?.puzzle;
      if (name === undefined) {
        throw new Error(`${c.id} has no snapshot`);
      }
      const svg = page.locator(`${board} svg`);
      await svg.waitFor();
      await page.waitForLoadState('networkidle');
      await page.waitForFunction(
        `[...document.querySelectorAll('${board} image')].every((im) => {
          const probe = new Image();
          probe.src = im.getAttribute('href') ?? '';
          return probe.complete && probe.naturalWidth > 0;
        })`,
      );
      const shot = await svg.screenshot({ omitBackground: true });
      const data = await sharp(shot).resize(WIDTH).webp({ quality: 84, effort: 6 }).toBuffer();
      const dir = join(PUZZLE_DIR, name, folder);
      mkdirSync(dir, { recursive: true });
      const file = join(dir, `${c.id}.webp`);
      writeFileSync(file, data);
      const [width, height] = webpSize(data) ?? [0, 0];
      console.log(
        `  ${relative(ROOT, file)}: ${String(width)} x ${String(height)}, ${String(data.length)} bytes`,
      );
      return {
        challenge: c.id,
        src: `/challenge/puzzles/${name}/${folder}/${c.id}.webp`,
        width,
        height,
        bytes: data.length,
        sha256: sha256(data),
        look: look === undefined ? null : sha256(readFileSync(join(LOOK_DIR, `${look.name}.json`))),
      };
    };
    for (const c of taken) {
      await page.goto(`http://localhost:${String(PORT)}/challenge/play/?c=${c.id}`);
      // the start first, then the goal beside it
      starts.push(await picture(c, '#chBoard', 'starts'));
      // the page shows the goal from the start (Hide goal); Show goal where it does not
      if ((await page.locator('#chGoal').getAttribute('aria-expanded')) !== 'true') {
        await page.locator('#chGoal').click();
      }
      goals.push(await picture(c, '#chGoalBoard', 'goals'));
    }
    if (bad.length > 0) {
      throw new Error(`the page failed: ${bad.join('; ')}`);
    }
  } finally {
    await browser.close();
    await new Promise<void>((done) => {
      server.httpServer.close(() => {
        done();
      });
    });
  }
  // the pictures taken now, the others' entries as they were, in the registry's order
  const merged = (now: GoalPicture[], before: readonly GoalPicture[] = []): GoalPicture[] =>
    boards.flatMap((c) => {
      const g = now.find((x) => x.challenge === c.id) ?? before.find((x) => x.challenge === c.id);
      return g === undefined ? [] : [g];
    });
  const out = {
    format: 'shapelogic-challenge-goals',
    version: 1,
    goals: merged(goals, had.goals),
    starts: merged(starts, had.starts),
  };
  writeFileSync(GOALS_FILE, `${JSON.stringify(out, null, 2)}\n`);
  console.log(`challenge-goals: wrote ${relative(ROOT, GOALS_FILE)}`);
  return 0;
}

process.exitCode = await main(process.argv.slice(2)).catch((e: unknown) => {
  console.error(`challenge-goals: ${e instanceof Error ? e.message : String(e)}`);
  return 1;
});
