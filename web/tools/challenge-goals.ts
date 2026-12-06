// SPDX-License-Identifier: GPL-3.0-or-later
//
// The goal pictures of the /challenge/ page's cards (docs/PLAN_FINISHED/CHALLENGE-PLAN.md,
// stage 11): each board's finished tray as the play page's Show goal draws
// it (its own PlayBoard, in the puzzle version's look), taken from the
// built page (site/public/challenge/play/, `just challenge-build` first)
// in Google Chrome (Playwright's `chrome` channel, as the specs) at twice
// the pixels, in the light theme, around the tray transparent, and written
// as WebP into the look's folder, goals/<challenge>.webp; then
// web/src/challenge/goals.json, which the Astro page reads (each file's
// size and SHA-256, and the SHA-256 of the look's manifest it was drawn
// in, so site/tests/challenge.test.mjs can tell a picture older than its
// look). Nothing is served but files: the page is Vite's preview server
// over the built page, which serves the site's puzzle folder too
// (challenge.vite.config.ts).
//
//   node tools/challenge-goals.ts     (npm run challenge-goals; just challenge-goals)

import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { createRequire } from 'node:module';
import { join, relative, resolve } from 'node:path';

import { chromium } from '@playwright/test';
import { preview } from 'vite';

import { CHALLENGE_OUT, PUZZLES_PATH } from '../challenge.vite.config.ts';
import { CHALLENGES } from '../src/challenge/challenges.ts';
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
  /** The SHA-256 of the look's manifest it was drawn in. */
  look: string;
}

/** What the tool uses of sharp (the site's package). */
type Sharp = (input: Buffer) => {
  resize(w: number): {
    webp(o: { quality: number; effort: number }): { toBuffer(): Promise<Buffer> };
  };
};

async function main(): Promise<number> {
  const sharp = createRequire(resolve(ROOT, 'site/package.json'))('sharp') as Sharp;
  const server = await preview({
    configFile: resolve(WEB, 'challenge.vite.config.ts'),
    build: { outDir: CHALLENGE_OUT },
    preview: { port: PORT, strictPort: true },
    logLevel: 'warn',
  });
  const browser = await chromium.launch({ channel: 'chrome' });
  const goals: GoalPicture[] = [];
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
    for (const c of CHALLENGES.filter((x) => x.test !== true)) {
      const look = lookOf(c.puzzle);
      if (look === undefined) {
        throw new Error(`${c.id} has no look (tools/challenge-look.ts)`);
      }
      await page.goto(`http://localhost:${String(PORT)}/challenge/play/?c=${c.id}`);
      await page.locator('#chGoal').click();
      const svg = page.locator('#chGoalBoard svg');
      await svg.waitFor();
      await page.waitForLoadState('networkidle');
      // every picture drawn (the page's own code, as text: this file has no DOM types)
      await page.waitForFunction(
        `[...document.querySelectorAll('#chGoalBoard image')].every((im) => {
          const probe = new Image();
          probe.src = im.getAttribute('href') ?? '';
          return probe.complete && probe.naturalWidth > 0;
        })`,
      );
      const shot = await svg.screenshot({ omitBackground: true });
      const data = await sharp(shot).resize(WIDTH).webp({ quality: 84, effort: 6 }).toBuffer();
      const dir = join(PUZZLE_DIR, look.name, 'goals');
      mkdirSync(dir, { recursive: true });
      const file = join(dir, `${c.id}.webp`);
      writeFileSync(file, data);
      const [width, height] = webpSize(data) ?? [0, 0];
      goals.push({
        challenge: c.id,
        src: `${look.base}goals/${c.id}.webp`,
        width,
        height,
        bytes: data.length,
        sha256: sha256(data),
        look: sha256(readFileSync(join(LOOK_DIR, `${look.name}.json`))),
      });
      console.log(
        `  ${relative(ROOT, file)}: ${String(width)} x ${String(height)}, ${String(data.length)} bytes`,
      );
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
  writeFileSync(
    GOALS_FILE,
    `${JSON.stringify({ format: 'shapelogic-challenge-goals', version: 1, goals }, null, 2)}\n`,
  );
  console.log(`challenge-goals: wrote ${relative(ROOT, GOALS_FILE)}`);
  return 0;
}

process.exitCode = await main().catch((e: unknown) => {
  console.error(`challenge-goals: ${e instanceof Error ? e.message : String(e)}`);
  return 1;
});
