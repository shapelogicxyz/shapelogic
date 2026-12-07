# site/: shapelogic.xyz

The landing page and the user guide, built with [Astro Starlight](https://starlight.astro.build).
Pages are Markdown in `src/content/docs/` (`docs/` there is the `/docs/` URL
path); the landing page is `src/content/docs/index.mdx`.

```bash
cd site && npm ci
npm run dev       # http://localhost:4321, live reload
npm run build     # to dist/; fails on a broken internal link
npm test          # the app's Help URLs are pages of dist/ (build first)
```

## Rules

- The app's Help menu opens `/docs/` and `/docs/getting-started/`
  (`HELP_URLS` in `web/src/engine/app-bridge.ts`). Do not rename those pages;
  `npm test` fails if they go missing.
- Screenshots are made by the app itself, not by hand: `just docs-screenshots`
  (needs `just build release`) drives the built app and writes
  `src/assets/screens/*.png`. Run it when the UI changes and commit the PNGs.
  They are not regenerated in CI: font rendering differs between systems.
- `public/demo/` is the app running in the browser (served at `/demo/`):
  its engine compiled to WebAssembly under its own interface, opening the
  solved `public/examples/PelikanBurr.xmpuzzle`. It is generated and
  committed: `just site-demo` (needs Emscripten, `brew install emscripten`)
  rebuilds it, and `npm test` fails when the app's sources changed since
  it was built (`tests/demo.test.mjs` checks `manifest.json`), so rebuild
  and commit it with a change to the app. Its Solve plays a run of a few
  seconds and brings the file's solution back (a real search would hold
  the page's one thread; the other searches are refused), and nothing is
  kept.
- Installers are not stored here. Download links point at the GitHub
  Release (`/releases/latest`).
- `/challenge/` is the 8 Heart challenge (docs/PLAN_FINISHED/CHALLENGE-PLAN.md): the
  Astro pages `src/pages/challenge/index.astro` and `leaderboard.astro`,
  and the play page in `public/challenge/play/` (served at
  `/challenge/play/?c=<board>`, with `boards.js`, the leaderboards' script
  both pages load). The play page is built from `web/src/challenge/` and
  committed, as the demo is: `just challenge-build` rebuilds it (in a
  second, no Emscripten), and `npm test` fails when what it imports changed
  since (`tests/challenge.test.mjs` checks `manifest.json`), so rebuild and
  commit it with a change there. The puzzle files it plays are in
  `public/challenge/puzzles/` (8 Heart's is `heart8-v2.xmpuzzle`); a
  changed file is a new version (`heart8-v3`), never an edit. The pages call the challenge's API,
  `https://api.shapelogic.xyz` (`challenge-api/`, below). `just
  challenge-dev` runs the site, the play page and a local API together;
  `just challenge-e2e` runs the play page's specs.

## Deploy

Cloudflare (Workers Builds) builds and deploys from this repository's `main`;
nothing in GitHub Actions deploys. Settings: root directory `site`, build
command `npm ci && npm run build`, deploy command `npx wrangler deploy`
(reads `wrangler.jsonc`: serves `dist/`, Starlight's 404 page for unknown
paths), Node 24 (`.node-version`), build watch paths `site/*`. The Worker's
name in the dashboard must match `name` in `wrangler.jsonc`. Non-production
branches and pull requests get preview URLs.

The challenge's API is a Worker of its own, `shapelogic-challenge` in
`challenge-api/`, with its own Workers Builds project (root directory
`site/challenge-api`, build command `npm ci`, deploy command `npx wrangler
deploy`, watch paths `site/challenge-api/*`, `web/src/challenge/*` and
`web/src/renderer/play/*`, non-production branch builds off), so the
site's previews never write to its database. Leave `site/challenge-api/*`
out of the site project's watch paths. Its first deploy, its secret, its
migrations and the zone's rate limiting rule are in
`challenge-api/README.md` ("Go live"). Deploy the API, and apply its
migrations, before a merge publishes pages that need them: a page may send
a field only a Worker that knows it accepts.
