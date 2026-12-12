# Plan: updating the npm packages, with a test baseline before and after

**Not built (2026-12-12).** Nothing of this plan is built, and no worktree
or branch exists yet: stage 0 makes them.

## Context

Written on 2026-12-12, on `feature/slide-pause-keep-work` at 2eb2d16b;
that branch is now merged into main, and this plan was committed there
(2e2596d7). The user
asked whether the software we take from npm and pip can be updated: a
stray `npx` had fetched Playwright 1.66.0 while the project pins 1.64.0.

What we have (`npm outdated`, 2026-12-12):

- **Python:** nothing to do. `python/pyproject.toml` asks only
  `scikit-build-core>=0.10`, a floor, so every build already takes the
  newest.
- **npm, small steps** (minor or patch versions): in `web/`,
  `@playwright/test` 1.64.0 to 1.66.0, `@axe-core/playwright` 4.14.0 to
  4.14.1, eslint 10.12.0 to 10.17.0, typescript-eslint 8.71.1 to 8.75.0,
  prettier 3.9.9 to 3.10.2, vitest 5.0.3 to 5.1.2, electron-builder
  26.15.3 to 26.18.0, three and `@types/three` 0.186 to 0.187; in
  `site/`, astro 7.4.0 to 7.5.1, `@astrojs/starlight` 0.42.6 to 0.43.3,
  sharp 0.35.5 to 0.35.6, starlight-links-validator 0.27.0 to 0.27.2.
  `site/challenge-api/` (wrangler, vitest, the Cloudflare vitest plugin)
  was not installed in the worktree when this was written: stage 2 checks
  it.
- **npm, big steps** (major versions), each able to break something:
  Electron 44.7.0 to 45.7.0; Vite 7.3.7 to 8.4.2 with electron-vite 5.0.0
  to 6.0.0; TypeScript 6.0.3 to 7.0.2; `@types/node` 24 to 26;
  `@electron/asar` 3 to 4 and `@electron/fuses` 1 to 2.

The plan: one test set, under an hour, run as a baseline before anything
changes, again after the small steps, and after each big step, so every
difference is seen against the baseline, not guessed at.

## Who runs each step

Every step names its agent: Opus 5.5 or Fable 5.2, with its reasoning
effort. Where Fable is not available its steps run on Opus 5.5 at xhigh,
and the Status says so.

| Step | What | Agent | Why |
|---|---|---|---|
| 0 | Worktree, branch, installs, builds | Opus 5.5, low | Git and `just` recipes; nothing to decide. |
| 1 | The baseline: the test set run three times, results recorded | Opus 5.5, medium | Long runs, a careful record; telling a flaky test from a broken one. |
| 2 | The small steps, and the test set again | Opus 5.5, medium | Lockfile updates; Prettier may reformat; compare with the baseline. |
| 3 | `@types/node` to the Node that Electron and CI use | Opus 5.5, medium | Types only, but they must match the runtime, not the newest. |
| 4 | Electron 45 (with `@electron/asar` 4 and `@electron/fuses` 2 if electron-builder needs them) | Opus 5.5, xhigh | The app's runtime: breaking changes, packaging, signing, the shutdown events of decision 0064. |
| 5 | Vite 8 with electron-vite 6 | Opus 5.5, high | The build tools; vitest's and the challenge page's builds ride on Vite. |
| 6 | TypeScript 7 | Fable 5.2, high | The new compiler; typescript-eslint must support it; may be put off. |
| 7 | Audit | Opus 5.5, a fresh agent, high | Looks for a test that stopped running, a check that was loosened, a version left inconsistent. |
| 8 | Docs and the plan finished | Opus 5.5, low | TEST-SUITES.md times, the plan moved to PLAN_FINISHED. |

## Rules for every stage

1. Work only in the worktree stage 0 makes,
   `/Users/colin/git/shapelogic/feature_dependency-updates` (branch
   `feature/dependency-updates`), made from `main`; never in the main
   checkout (the user's app runs from it, and other sessions' work sits
   uncommitted there). Never
   read or write outside `/Users/colin/git/shapelogic/` and the agent's
   scratchpad. Run `npx` only from inside `web/`, `site/` or
   `site/challenge-api/` (from the repo base it fetches a package into
   `~/.npm/_npx` instead of using the project's).
2. Change only what the stage names: `package.json` and
   `package-lock.json` through `npm install <pkg>@<version>` (never a
   hand-edited lockfile), and the code or configuration the update forces.
   No test is skipped, deleted, loosened or given a longer timeout to make
   an update pass: a test that an update breaks is fixed in the code, or
   the update is put off and the Status says why.
3. The test set (below) runs at the end of every stage from 2 on, and its
   results are compared with the baseline's, test by test. Expected times
   are told before each run (docs/TEST-SUITES.md); a drastic difference is
   looked into.
4. No test writes in the user's cache folder: the e2e helpers and the
   engine tests already set `SHAPELOGIC_SLIDE_DIR` and
   `SHAPELOGIC_PANEX_DIR`; anything new does the same.
5. The challenge's production API is never deployed or written to from
   this plan (AGENTS.md, "Production data"): `just challenge-api-test` and
   `just challenge-e2e` run locally, `just challenge-smoke` and any deploy
   are not run.
6. Stages commit as they go: each finished stage is committed by the
   coordinator on the plan's branch, with the message the stage's agent
   reports (one commit per stage; stage 4 may make two: Electron, then
   asar and fuses); agents never commit, stage or `git stash`. Nothing is
   pushed or merged into main until the user says. Pushing the branch to
   run the release workflow on Windows and Linux (stage 4) is the user's
   decision, asked first.
7. A stage that turns out much bigger than written stops and says so; a
   big step that cannot be made to pass is reverted (`git checkout --
   web/package.json web/package-lock.json` and the files it changed) and
   put off, with the reason in the Status.

## The test set

What the npm packages can change is the web app, its build and packaging,
the site and the challenge page; the C++ engine is untouched, so its
suites (`just test`, the sanitizers, the regression suite) are not in the
set. One run takes about 10 minutes (times from docs/TEST-SUITES.md on
2026-12-12; stage 1 measures the real ones):

| Part | Command | Expected |
|---|---|---|
| Static checks | `just app-check` | 16 to 24 s |
| Unit and engine tests | `just app-test` (needs `build/release`) | 93 s |
| End to end, every spec | `just app-e2e` (with the timed test) | 2.5 to 5 min |
| Site and guide | `just site-build` | 8 s |
| Packaged app | `just app-dist --dir`, then `just app-smoke` | 15 s |
| Challenge API and page | `just challenge-api-test`, `just challenge-e2e` | 27 s |

`just gate app e2e site dist challenge` runs all of these but the timed
e2e test and writes its table to `build/gate/summary.txt`; run it, then
`just app-e2e-timed`, and keep the table. For the e2e suite also keep
Playwright's per-test results (its JSON reporter, `--reporter=json`, or
the `test-results/` folder), so a run can be compared test by test.

The baseline runs the set three times (about 30 minutes) to know which
tests are flaky before anything changes; the later stages run it once, and
again only where a test fails that passed in all three baseline runs. Each
run's results go in `tmp/dep-updates/<stage>-<n>/` in the worktree (the
gate's table, the Playwright JSON, the failures' traces), git-ignored, and
a one-line summary per run goes in the stage's Done paragraph.

Known before the baseline (they should show in it, not be fixed by it):
- The site demo was rebuilt on main (6fdca519), so `just site-build`'s
  "the demo is the current app" should pass. If it fails in the baseline,
  record it as a baseline failure; rebuilding the demo (`just site-demo`,
  Emscripten) is not part of this plan.
- E2E specs that click `#slvAdv` have been broken since 678c328 (the
  fold starts closed), and the 81-move hover test is a known flake.
- Two C++ tests are load-flaky (`test_save_copy.cpp` "save point estimate:
  a Continue keeps…", `test_sliding_saved.cpp` "…on a full disk moves its
  window's levels and never its wall"); they are not in the set.

## Status

Not built.

- [ ] Stage 0: worktree, branch, installs, builds — Opus 5.5, low
- [ ] Stage 1: the baseline — Opus 5.5, medium
- [ ] Stage 2: the small steps — Opus 5.5, medium
- [ ] Stage 3: `@types/node` — Opus 5.5, medium
- [ ] Stage 4: Electron 45 — Opus 5.5, xhigh
- [ ] Stage 5: Vite 8 and electron-vite 6 — Opus 5.5, high
- [ ] Stage 6: TypeScript 7 — Fable 5.2, high
- [ ] Stage 7: audit — Opus 5.5, a fresh agent, high
- [ ] Stage 8: docs, plan finished — Opus 5.5, low

## Order

```
0 ──> 1 ──> 2 ──> 3 ──> 4 ──> 5 ──> 6 ──> 7 ──> 8
```

- The baseline first, on the branch as it is, so every later difference
  is the updates'.
- The small steps before the big ones: each big step is then measured
  against a set that already passes on current tools.
- `@types/node` before Electron (types only, quick); Electron before Vite
  (the build tools then build the new runtime once, not twice);
  TypeScript last (it depends on typescript-eslint's support, and is the
  one most likely put off).
- One worktree, so the stages run one after another.

## Stage 0: the worktree (Opus 5.5, low)

1. Check that `main` is at 2e2596d7 or later (`git log -1 main`; this
   plan is committed there). Do not look at, stash or touch the main
   checkout's uncommitted files: they belong to other sessions.
2. `git worktree add -b feature/dependency-updates
   /Users/colin/git/shapelogic/feature_dependency-updates main`, and
   write the commit it starts from (`git rev-parse HEAD` in the new
   worktree) in stage 0's Done line: stage 7 diffs from it.
3. The plan is already in the new worktree's `docs/PLAN_REVIEW/`, from
   main; nothing to copy.
4. `just build release` (the engine the app tests and the packaged app
   need), `just app-install`, then `node
   web/node_modules/electron/install.js` (a new worktree's install skips
   Electron's download), `cd site && npm ci`, `just challenge-api-install`.
5. Note the versions of Node (`node -v`), npm, and the Node bundled with
   Electron 44 (`electron/package.json` or Electron's release notes in
   `web/node_modules/electron/`), and CI's `NODE_VERSION`
   (`.github/workflows/release.yml`: `'24'` on 2026-12-12), for stage 3.

**Commit message.** None: the plan is on main already. Stage 0's Status
and Done lines go into stage 1's commit.

## Stage 1: the baseline (Opus 5.5, medium)

1. Run the test set three times, one after another, nothing else of this
   plan running, on a machine as quiet as it gets (the 1-minute load under
   about 4 before each run; other sessions share the machine).
2. Record each run in `tmp/dep-updates/baseline-<n>/` as the test set
   says.
3. Write the baseline in the Done paragraph: for each part, passed or
   failed, the time; the e2e tests that failed in all three runs (broken),
   in one or two (flaky), with their names; the known failures above
   confirmed or not.
4. Change no source file. If the set cannot run at all (a recipe broken
   in a new worktree), fix only that, and say so.

**Commit message.** `Dependency updates: the test baseline` (the plan's
Done paragraph only).

## Stage 2: the small steps (Opus 5.5, medium)

1. In `web/`: `npm install` each package of the small-steps list at its
   newest version in its current major (`npm outdated`'s Wanted column is
   the pinned range; take Latest where it is the same major). Keep the
   lockfile's exact pins as the project does.
2. In `site/`: the same for astro, starlight, sharp and the links
   validator.
3. In `site/challenge-api/`: `npm outdated`; the same for its minor and
   patch steps. A major step there (wrangler, the Cloudflare plugin) is
   listed in the Status for a later plan, not made here.
4. Run `npx prettier --write` only if the new Prettier changes the format
   (`just app-check` says), and commit that reformat as part of this stage
   with the files it touched named in the message.
5. Playwright 1.66: run `npx playwright install` (from `web/`) if it asks
   for new browsers; its browsers go to `~/Library/Caches/ms-playwright`.
6. Run the test set once; compare with the baseline. A test that passed in
   all three baseline runs and fails now is the update's: find which
   package (update them one at a time if needed) and fix or put it off.
7. Read each package's changelog between the two versions for anything
   the tests would not catch (a deprecation, a changed default), and note
   it.

**Commit message.** `Dependency updates: npm packages to their newest
minor versions`

## Stage 3: `@types/node` (Opus 5.5, medium)

`@types/node` describes the Node the code runs on, so it follows the
runtime, not npm's newest: the main process runs on Electron's bundled
Node, the tools (`web/tools/*.ts`) on the developer's Node (`engines`:
`>=22.12`), CI on `NODE_VERSION` 24. Take the major of the oldest of
those the code must run on (likely 24 until Electron 45 says otherwise:
recheck after stage 4). If that is the current one, change nothing and
say so. Run `just app-check` and `just app-test`; the whole set only if
something changed.

**Commit message.** `Dependency updates: @types/node follows the Node the
app runs on` (or nothing to commit, said in the Status).

## Stage 4: Electron 45 (Opus 5.5, xhigh)

1. Read Electron 45's breaking changes (its release notes and
   `web/node_modules/electron/` docs after the install; no web search
   needed if they ship there) against what the app uses: `web/src/main/`
   (windows, IPC, the `sl-app://` scheme, `powerMonitor`'s `shutdown`,
   `query-session-end` and `session-end`, `delayShutdown`, dialogs, the
   preload), `web/src/main/engine-host.ts` (child processes), packaging
   (`web/tools/dist.ts`, electron-builder's config, fuses, asar).
2. `npm install electron@45` (the newest 45.x). If electron-builder's
   current version supports Electron 45 with `@electron/asar` 3 and
   `@electron/fuses` 1, leave those; if not, update them in a second
   commit of this stage.
3. Bump `@types/node` again if Electron 45 bundles a newer Node and stage
   3 said to follow it.
4. Run the test set; compare with the baseline. Then `just app-dist`
   (the full, signed build where the machine's certificate allows: see
   the release skill and `docs/` for signing; do not notarize) and start
   the packaged app once by hand through `just app-smoke`.
5. Decision 0064's shutdown paths: check Electron 45's docs for
   `powerMonitor` `shutdown`, `query-session-end` and anything about a
   reason string, and that `close-saving.e2e.ts` still passes (it is in
   the set).
6. Windows and Linux cannot be run here. List what the release workflow
   (`.github/workflows/release.yml`) would show on them, and ask the
   coordinator to ask the user whether to push the branch and run it (the
   user's decision, rule 6). Do not push.
7. The user tries the app: tell the coordinator that `just app-release`
   in the new worktree runs it, for the user to check by hand before
   stage 5 starts.

**Commit message.** `Dependency updates: Electron 45` (and `Dependency
updates: @electron/asar 4 and @electron/fuses 2`, if needed).

## Stage 5: Vite 8 and electron-vite 6 (Opus 5.5, high)

1. Read both migration guides. electron-vite 6 must support Vite 8 and
   Electron 45; vitest 5.1 must support Vite 8 (its peer range): if it
   does not, the newest vitest that does, or the stage is put off.
2. Update both; fix `web/electron.vite.config.*`, the challenge page's
   build (`web/tools/build-challenge.ts`), the demo's build
   (`web/tools/build-demo.ts`: build it with `npm run demo` only if
   Emscripten's output is not needed; otherwise say it was not checked),
   and anything else the guides name.
3. Run the test set; compare with the baseline. Also `just
   challenge-build` and check the built page's size against before (a
   large change is said).

**Commit message.** `Dependency updates: Vite 8 and electron-vite 6`

## Stage 6: TypeScript 7 (Fable 5.2, high)

1. TypeScript 7 is the compiler rewritten in Go. Check first: does the
   pinned typescript-eslint (and `eslint`'s parser setup) support it? Do
   Node's type stripping (the tools run as `node tools/*.ts`), Vite and
   electron-vite care? If typescript-eslint does not support it yet, put
   the stage off and say which version would.
2. `npm install typescript@7`; run `npm run typecheck` (`just
   app-check`); fix what the stricter or changed checks find, never by
   loosening `tsconfig*.json` options (rule 2) unless an option was
   removed, and then say which and why.
3. Run the test set; compare with the baseline. Note the typecheck's time
   before and after.

**Commit message.** `Dependency updates: TypeScript 7`

## Stage 7: audit (Opus 5.5, a fresh agent, high)

Given the branch's diff from the commit stage 0 started from (its Done
line) and this plan, not the stages'
reports. It looks for: a test that no longer runs (counts of tests per
part against the baseline), a check loosened (eslint rules, tsconfig
options, timeouts, skips), a version left inconsistent between
`package.json`, the lockfile and CI, a package updated that the plan did
not name, and a changed default the tests do not cover. Go, no-go or go
with fixes; fixes go to a new agent of the model and reasoning of the
stage at issue, committed on their own.

## Stage 8: docs, plan finished (Opus 5.5, low)

docs/TEST-SUITES.md's times for the suites whose time changed (the
typecheck, the e2e suite, the site build); `web/README.md` or
`docs/ARCHITECTURE.md` where a version or a tool's name is written; the
Status and Done lines; the plan moved to `docs/PLAN_FINISHED/` with `git
mv`.

**Commit message.** `Docs: the npm updates`

## Open points

1. **Windows and Linux.** Only the release workflow runs them. Pushing
   the branch to run it is the user's call (stage 4); without it, Electron
   45 is merged tested on macOS only.
2. **The site demo.** Rebuilt on main (6fdca519). No update here changes
   the engine, so it should stay current; a renderer change from Vite or
   TypeScript that makes its check fail is noted, and `just site-demo`
   (Emscripten) is run at the merge, not by this plan.
3. **Merging.** This branch is made from `main`; if main moves on while
   it is built, it is rebased onto main (the user's call) before it
   merges.
