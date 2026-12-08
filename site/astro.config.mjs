// SPDX-License-Identifier: GPL-3.0-or-later
import { defineConfig } from 'astro/config';
import starlight from '@astrojs/starlight';
import starlightLinksValidator from 'starlight-links-validator';

// The site is served from the root of shapelogic.xyz. The app opens
// /docs/ and /docs/getting-started/ (web/src/engine/app-bridge.ts HELP_URLS):
// renaming those pages breaks the Help menu, and site/tests/help-urls.test.mjs
// fails the build check if they go missing.
// public/demo/ is the app's demo (web/tools/record-demo.ts), a static page
// of its own: the built site serves /demo/ from its index.html, the dev
// server serves public files only by their full name, so it is told. The
// query is kept: the demo's address names its example (/demo/?type=sliding-nested).
// public/challenge/play/ (the challenge's play page, `just challenge-build`)
// is one too, but with `just challenge-dev` (below).
const challengeDev = process.env.SL_CHALLENGE_DEV === '1';
const STATIC_PAGES = challengeDev ? ['/demo'] : ['/demo', '/challenge/play'];
const demoIndex = {
  name: 'demo-index',
  configureServer(server) {
    server.middlewares.use((req, _res, next) => {
      const [path, query] = (req.url ?? '').split('?', 2);
      const page = STATIC_PAGES.find((p) => path === p || path === `${p}/`);
      if (page !== undefined) {
        req.url = `${page}/index.html${query === undefined ? '' : `?${query}`}`;
      }
      next();
    });
  },
};

// `just challenge-dev` (SL_CHALLENGE_DEV=1) runs the challenge's play page
// on its own dev server (web/challenge.vite.config.ts, port 5180, with the
// local API): /challenge/play/ is passed to it, so the play page, its
// replays and the leaderboards' script of /challenge/ are the sources live.

export default defineConfig({
  site: 'https://shapelogic.xyz',
  vite: {
    plugins: [demoIndex],
    server: challengeDev
      ? { proxy: { '/challenge/play': { target: 'http://localhost:5180', ws: true } } }
      : {},
  },
  // the landing page's inline links need the spaces around them kept
  compressHTML: false,
  integrations: [
    starlight({
      title: 'ShapeLogic',
      description: 'An open source puzzle solver: design and solve interlocking and packing puzzles.',
      logo: {
        light: './src/assets/logo_light.png',
        dark: './src/assets/logo_dark.png',
        alt: 'ShapeLogic',
        replacesTitle: true,
      },
      favicon: '/favicon.jpg',
      customCss: ['./src/styles/docs.css'],
      // the "On this page" list marks and scrolls to the middle of the window
      components: { TableOfContents: './src/components/TableOfContents.astro' },
      social: [
        { icon: 'github', label: 'GitHub', href: 'https://github.com/shapelogicxyz/shapelogic' },
      ],
      editLink: {
        baseUrl: 'https://github.com/shapelogicxyz/shapelogic/edit/main/site/',
      },
      // /demo/ and /challenge/play/ are static pages of public/ (the app's demo, the
      // challenge's play page), and /challenge/ and its leaderboard pages of
      // src/pages/: none is one of Starlight's, which the validator knows (the
      // guide's challenge page links /challenge/#privacy too; site/tests checks it is there)
      plugins: [
        starlightLinksValidator({
          exclude: [
            '/demo/',
            '/challenge/',
            '/challenge/#privacy',
            '/challenge/play/',
            '/challenge/leaderboard/',
          ],
        }),
      ],
      sidebar: [
        { label: 'User Guide', link: '/docs/' },
        {
          label: 'Download',
          link: 'https://github.com/shapelogicxyz/shapelogic/releases/latest',
          attrs: { target: '_blank' },
        },
        { label: 'Demo App', slug: 'docs/demo-app' },
        { label: 'Sliding Challenges', slug: 'docs/challenge' },
        {
          label: 'Start here',
          items: [
            {
              label: 'Install',
              items: [
                { label: 'Overview', slug: 'docs/install' },
                { label: 'Windows', slug: 'docs/windows' },
                { label: 'When it does not start', slug: 'docs/windows-troubleshooting' },
                { label: 'macOS', slug: 'docs/macos' },
                { label: 'Linux', slug: 'docs/linux' },
              ],
            },
            { label: 'Getting started', slug: 'docs/getting-started' },
          ],
        },
        {
          label: 'Using ShapeLogic',
          items: [
            { label: '3D Model Viewer', slug: 'docs/viewer' },
            { label: 'Shapes Tab', slug: 'docs/shapes-tab' },
            { label: 'Puzzle Tab', slug: 'docs/puzzle-tab' },
            { label: 'Solver Tab', slug: 'docs/solver-tab' },
            { label: 'Play Tab', slug: 'docs/play-tab' },
            { label: 'Keyboard Shortcuts', slug: 'docs/keyboard-shortcuts' },
            { label: 'Imports', slug: 'docs/imports' },
            { label: 'Exports', slug: 'docs/exports' },
            { label: 'Merging Puzzle Files', slug: 'docs/merging-files' },
          ],
        },
        {
          label: 'Puzzle Types',
          items: [
            { label: 'Overview', slug: 'docs/puzzle-types' },
            { label: 'Brick', slug: 'docs/puzzle-types/brick' },
            { label: 'Sliding', slug: 'docs/puzzle-types/sliding' },
            { label: 'Stacking', slug: 'docs/puzzle-types/stacking' },
            { label: 'Tilted Square', slug: 'docs/puzzle-types/tilted-square' },
            { label: 'Triangular Prism', slug: 'docs/puzzle-types/triangular-prism' },
            { label: 'Spheres', slug: 'docs/puzzle-types/spheres' },
            { label: 'Rhombic', slug: 'docs/puzzle-types/rhombic' },
            { label: 'Tetrahedra-Octahedra', slug: 'docs/puzzle-types/tetra-octa' },
            { label: 'Hexagonal Prism', slug: 'docs/puzzle-types/hexagonal' },
            { label: 'Cairo Prism', slug: 'docs/puzzle-types/cairo' },
          ],
        },
        {
          label: 'Advanced Topics',
          items: [
            { label: 'Color Restrictions', slug: 'docs/color-restrictions' },
            { label: 'Piece Weights', slug: 'docs/piece-weights' },
            { label: 'Piece Rotations (TIC)', slug: 'docs/piece-rotations' },
            { label: 'Solve Notation', slug: 'docs/solve-notation' },
            { label: 'Data Storage Options', slug: 'docs/data-storage' },
            { label: 'Command Line Tool', slug: 'docs/command-line' },
          ],
        },
        {
          label: 'Code Base',
          items: [
            { label: 'Overview', slug: 'docs/code-base' },
            { label: 'Languages and Tools', slug: 'docs/code-base/stack' },
            { label: 'Repository Layout', slug: 'docs/code-base/file-structure' },
            { label: 'Tool Commands and Environment Variables', slug: 'docs/code-base/commands' },
            { label: 'Code Testing Suites', slug: 'docs/code-base/testing' },
            { label: 'Where the Code Lives', slug: 'docs/code-base/core-functions' },
            { label: 'Engine Protocol', slug: 'docs/code-base/engine-protocol' },
            { label: 'Example Solve Flow', slug: 'docs/code-base/example-solve-flow' },
            { label: 'Conventions and Further Reading', slug: 'docs/code-base/conventions' },
            { label: 'Creating a New Release', slug: 'docs/code-base/releasing' },
          ],
        },
      ],
    }),
  ],
});
