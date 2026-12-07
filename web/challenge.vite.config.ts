// SPDX-License-Identifier: GPL-3.0-or-later
//
// The website's challenge page (docs/CHALLENGE-PLAN.md, stage 4): a page
// that only plays, src/challenge/index.html with src/challenge/main.ts as
// its entry, built into site/public/challenge/play/ (served at
// /challenge/play/?c=<id>); and beside it boards.js (stage 7), the script
// that fills the leaderboards of the site's Astro pages /challenge/ and
// /challenge/leaderboard/, under a name that does not change, since those
// pages name it. Its CSP connects to the challenge API's origin
// only and runs no WebAssembly. tools/build-challenge.ts runs it (`npm run
// challenge`, `just challenge-build`); with SL_CHALLENGE_TEST=1 (--test) the
// test challenge is in the registry, the API is the local Worker's and the
// page goes to out-challenge-test/ instead. The dev server (`just
// challenge-dev`) is a test build's. SL_CHALLENGE_APP is the version the
// build gives the page (its version and inputs hash); SL_CHALLENGE_API, when
// set, is the API's origin instead (the specs' own API on a port of its
// own, playwright.challenge.config.ts). A site build also names the
// staging API (stage 10): the page calls it when served from the site's
// preview copies (*.workers.dev; api.ts's apiOriginFor), so both origins
// are in its CSP; a test build, or one given SL_CHALLENGE_API, has none.
// The dev and preview servers also serve the site's puzzle folder, where
// the looks' pictures are (stage 11).

import { existsSync, readFileSync, statSync } from 'node:fs';
import type { IncomingMessage, ServerResponse } from 'node:http';
import { extname, relative, resolve } from 'node:path';

import { defineConfig } from 'vite';

/** Where the page is served on the site. */
export const CHALLENGE_BASE = '/challenge/play/';

/** Where it is built: the site's static files. */
export const CHALLENGE_OUT = resolve(import.meta.dirname, '../site/public/challenge/play');

/** Where a --test build goes (git-ignored: out-*). */
export const CHALLENGE_TEST_OUT = resolve(import.meta.dirname, 'out-challenge-test');

/** The leaderboards' script, as the site's pages name it under CHALLENGE_BASE. */
export const BOARDS_SCRIPT = 'boards.js';

/** The site's puzzle files and their looks' pictures (stage 11), served at PUZZLES_PATH. */
export const PUZZLES_DIR = resolve(import.meta.dirname, '../site/public/challenge/puzzles');

/** Where the site serves PUZZLES_DIR. */
export const PUZZLES_PATH = '/challenge/puzzles/';

const TYPES: Readonly<Record<string, string>> = {
  '.webp': 'image/webp',
  '.png': 'image/png',
  '.xmpuzzle': 'application/octet-stream',
};

/**
 * Serves PUZZLES_DIR at PUZZLES_PATH, as the site does, to the dev server
 * and the preview server (the specs' and tools/challenge-goals.ts's), which
 * otherwise serve only the page under its base: the pictures a look names
 * are the site's files, not the page's.
 */
function servePuzzles(req: IncomingMessage, res: ServerResponse, next: () => void): void {
  const path = decodeURIComponent((req.url ?? '').split('?')[0] ?? '');
  if (!path.startsWith(PUZZLES_PATH)) {
    next();
    return;
  }
  const file = resolve(PUZZLES_DIR, path.slice(PUZZLES_PATH.length));
  const type = TYPES[extname(file)];
  if (
    relative(PUZZLES_DIR, file).startsWith('..') ||
    type === undefined ||
    !existsSync(file) ||
    !statSync(file).isFile()
  ) {
    next();
    return;
  }
  res.setHeader('Content-Type', type);
  res.end(readFileSync(file));
}

/** The challenge API's origin on the site (stage 5's Worker). */
export const CHALLENGE_API = 'https://api.shapelogic.xyz';

/** The staging API's origin (stage 10), for the site's preview copies. */
export const CHALLENGE_API_STAGING = 'https://api-staging.shapelogic.xyz';

/** The API's origin in local runs (wrangler dev). */
export const CHALLENGE_API_LOCAL = 'http://localhost:8787';

export default defineConfig(({ command }) => {
  const serve = command === 'serve';
  const test = serve || process.env.SL_CHALLENGE_TEST === '1';
  const api = process.env.SL_CHALLENGE_API ?? (test ? CHALLENGE_API_LOCAL : CHALLENGE_API);
  const staging = test || process.env.SL_CHALLENGE_API !== undefined ? '' : CHALLENGE_API_STAGING;
  const apis = staging === '' ? api : `${api} ${staging}`;
  // the dev server's own updates come over a web socket
  const connect = serve ? `'self' ws: ${apis}` : apis;
  return {
    root: resolve(import.meta.dirname, 'src/challenge'),
    base: CHALLENGE_BASE,
    publicDir: false,
    define: {
      __SL_CHALLENGE_TEST__: JSON.stringify(test),
      __SL_CHALLENGE_API__: JSON.stringify(api),
      __SL_CHALLENGE_API_STAGING__: JSON.stringify(staging),
      __SL_CHALLENGE_APP__: JSON.stringify(process.env.SL_CHALLENGE_APP ?? '0.0.0+dev'),
    },
    plugins: [
      {
        name: 'sl-challenge-puzzles',
        configureServer(server: { middlewares: { use(f: typeof servePuzzles): void } }): void {
          server.middlewares.use(servePuzzles);
        },
        configurePreviewServer(server: {
          middlewares: { use(f: typeof servePuzzles): void };
        }): void {
          server.middlewares.use(servePuzzles);
        },
      },
      {
        name: 'sl-challenge-page',
        transformIndexHtml: {
          order: 'pre',
          handler(html: string): string {
            const page = html.replace("connect-src 'none'", `connect-src ${connect}`);
            if (!page.includes(`connect-src ${connect};`)) {
              throw new Error(
                "src/challenge/index.html's CSP changed: update challenge.vite.config.ts",
              );
            }
            return page;
          },
        },
      },
    ],
    // its own port, held: the app's electron-vite dev takes 5173, and the site's
    // `just challenge-dev` passes /challenge/play/ to this one (site/astro.config.mjs)
    server: { port: 5180, strictPort: true },
    build: {
      outDir: test ? CHALLENGE_TEST_OUT : CHALLENGE_OUT,
      emptyOutDir: true,
      rollupOptions: {
        input: {
          index: resolve(import.meta.dirname, 'src/challenge/index.html'),
          boards: resolve(import.meta.dirname, 'src/challenge/boards.ts'),
        },
        output: {
          entryFileNames: (chunk: { name: string }): string =>
            chunk.name === 'boards' ? BOARDS_SCRIPT : 'assets/[name]-[hash].js',
        },
      },
    },
  };
});
