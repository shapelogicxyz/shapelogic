# Plan: the 8 Heart challenge on the website

## Context

Written on 2026-11-30 at the user's request: a section of shapelogic.xyz
that challenges visitors to solve three nested sliding puzzles (decision
0033) in a page that only plays, records every solve with its full move
list, verifies it on a server and shows a leaderboard for each puzzle with
a replay of any solve. Hosting is Cloudflare's free tier. "Status" below
says which stages are in the code.

### The puzzles (fixed by the user)

The three problems of "Abe 1 to 8 Heart". The only copy in the repo base
is `tmp/Abe.1 to 8 Heart.xmpuzzle`, and `tmp/` is git-ignored; neither the
app's examples nor the demo ship it (the demo's nested example is
6 Heart, `site/public/examples/demo/sliding-nested.xmpuzzle`). Stage 1
copies it in, cleaned and versioned, as
`site/public/challenge/puzzles/heart8-v1.xmpuzzle` (served, so visitors
can also open it in the app).

The puzzle: a 24 x 18 tray as a 4 x 3 grid of 6 x 6 cells; nine cup blocks
(1 to 8 and Blank, one cell each, a 4 x 4 pocket), the Heart block (two
cells, two pockets), one empty cell, and ten 4 x 4 pieces (1 to 8 and two
copies of Hole) that sit in the pockets. Rules from the file: nested
slides on, partial nesting off, vertical moves off, one layer, no variable
cells. All three problems share the start (top row blocks 4 7 1 6, bottom
3 8 2 5, Blank and Heart in the middle row).

| Challenge | Problem in the file | Goal | What is known of its difficulty |
|---|---|---|---|
| Board 1 | `Board 1 - Start / Goal` (no uid in this copy) | top 5 6 7 8, bottom 1 2 3 4, each piece in its own block, both Holes in the Heart | No optimal solution found by computer with a breadth-first search; people have solved it by hand. |
| Board 2 | `Board 2 - Start / Goal` (uid e418d6f34b33bfea) | top 5 6 7 8 holding 4 3 2 1, bottom 1 2 3 4 holding 8 7 6 5, Holes in the Heart (the user's corrected file of 2026-12-01; before it, Board 2 was Board 1 cell for cell) | No optimal solution found by computer with a breadth-first search; people have solved it by hand. |
| Board 3 | `Board 3 - Start / Goal` (uid 64ff9e67b8082149) | top 7 5 3 1 holding 8 7 6 5, bottom 8 6 4 2 holding 4 3 2 1, Holes in the Heart | No optimal solution found by computer with a breadth-first search; people have solved it by hand. |

**Credit** (the user's text, 2026-12-01), on the play page, the
`/challenge/` page and the puzzle file's download:

> Minoru Abe (Puzzle Designer): A Japanese sliding block puzzle designer
> and craftsman known for creating complex, high-move puzzles such as
> Climb 15 and Angel & Satan. Browse his designs in the
> [Minoru Abe Gallery](https://puzzleworld.org/SlidingBlockPuzzles/gallery.htm).

The play page may shorten it to "Puzzle by Minoru Abe" with the gallery
link, keeping the full text on `/challenge/`.

So these are not easy, medium and hard: they are three hard boards whose
shortest solution is unknown. People have solved them by hand; no
computer has found an optimal solution with a breadth-first search. The
page says exactly that (the user's wording, 2026-12-01), and never that
no one has solved them. The hook is the shortest solve: each leaderboard
is a race for fewest moves.
The leaderboard may stay empty for a long time; the page must read well
that way ("No solves recorded here yet").

### What exists to build on

- **Play rules in the engine** (decision 0039): `sliding.playStart`,
  `playReach`, `playReplay` (`core/shapelogic/solve/sliding_play.h`, the
  search's own code). A move is `{movers, by}`; the count is the Solver's
  (one movement round corners is one move; the same pieces dragged again
  at once merge, `canMerge` in `web/src/renderer/play/game.ts`).
- **The renderer's board**: `play/board.ts` (`PlayBoard`, an SVG board
  driven through `BoardHost.reach()` and `moved()`), `follow.ts`,
  `game.ts` (pure, no imports), `moves-file.ts` (`.slmoves`, version 1).
  `play/sliding.ts` and `workspace.ts` pull in the shell, the solver's
  settings and the document store; the challenge page must not.
- **The demo** (`site/public/demo/`, `just site-demo`): the renderer over
  the engine compiled to WebAssembly (7.0 MB `.wasm`, 1.4 MB JS), built by
  `web/demo.vite.config.ts` and `web/tools/build-demo.ts`, staleness
  checked by `site/tests/demo.test.mjs` through `web/tools/inputs-hash.ts`.
- **The site** (`site/`, Astro Starlight) is already a Cloudflare Worker
  serving static assets (`site/wrangler.jsonc`), deployed by Workers Builds
  from `main` (site/README.md "Deploy"); `.github/workflows/site.yml` only
  builds and tests.

## Decisions

**A page that only plays, built as its own entry.** Not a URL flag on the
demo: the demo loads the whole app and a 7 MB engine. The challenge page is
`web/src/challenge/main.ts`, built by `web/challenge.vite.config.ts` into
`site/public/challenge/play/` (served at `/challenge/play/?c=<id>`). It
imports `play/board.ts`, `follow.ts`, `game.ts`, `moves-file.ts` and the
small shell helpers `board.ts` needs (`dom`, `picture-math`,
`piece-colors`, `theme`, `tray-border`), and nothing from `shell/app.ts`,
`solver/`, `puzzle/`, `entities/`, `explore/`, `view3d/`, `export/`,
`state/`, `src/engine/` or `src/demo/`. A unit test walks the import graph
from `main.ts` and fails on any of those; a size budget (JS under 150 KB
gzipped, to be confirmed in stage 4) keeps it honest.

**The rules in TypeScript, the same code on the page and on the server,
checked against the engine.** The page needs no engine: a TypeScript port
of the play rules, narrowed to what the challenge puzzles use (one layer,
floor cells only, whole nesting, no partial nesting, no vertical moves),
answers `reach` and checks moves and the goal. The Worker verifies with the
same module, so whatever the page lets a player do the server accepts.
The engine stays the truth: an engine test replays seeded random games on
every challenge board and on the nested fixtures and requires the port's
reach sets, refusals and goal verdicts to equal `sliding.playReach` and
`playReplay` at every step. This is an exception to AGENTS.md's "the UI
never computes what the engine can answer", scoped to fixed challenge
puzzles and guarded by that test: decision record A (stage 2).

Verification options compared:

| Option | Size in a Worker | CPU | Drift from the app's rules | Verdict |
|---|---|---|---|---|
| The engine as WebAssembly (the demo's build) | 7 MB: over the free plan's Worker size limit | instantiation per isolate, then fast | none | no |
| A minimal WASM from core (`playReplay` only, `-Oz`) | unknown until built; pulls in `sliding_search.cpp`, the XML reader, zlib | likely fine | none | fallback if the port cannot reach parity |
| The Node CLI | cannot run in a Worker | | | no |
| TypeScript port, shared with the page | tens of KB | a flood per move on a packed board: microseconds | guarded by the parity test | **chosen** |

**What the page keeps and drops.** Kept: the board (drag, touch), the move
counter (the Solver's count), a timer (from the first move to the solve,
wall clock), Undo, Redo, Restart (asks first), Show goal (the goal's
outlines on the board: it is part of the puzzle, not a solution; since
stage 11 the finished tray beside the board), a Carry toggle for touch
(Shift's job: choose the carrying group first; taken away in stage 11,
Shift alone), a short
how-to, the puzzle's credit, a link back to `/challenge/`. Dropped: the
sidebar, tabs, menus, the problem chooser, settings and themes (the page
follows the system's light or dark), the Solver and any solution or
playback of one, Save position as Start or Goal, import and open, and the
`solved` marks of `playReach`'s stops (they would point at the winning
drop). Export stays as **Download my moves (.slmoves)** after a solve, so a
player can open the game in the desktop app.

**One version of a puzzle, one leaderboard.** A challenge is
`{id, puzzle, problemUid, title}`, where `puzzle` is
`heart8-v1` plus the first 16 hex digits of the shipped file's SHA-256.
The registry is `web/src/challenge/challenges.ts`; the page and the Worker
both bundle the rules snapshot of each puzzle version
(`web/src/challenge/puzzles/heart8-v1.json`: board cells, pieces' cells and
start corners, goal corners with copies, rules, piece colors), generated
from the `.xmpuzzle` by `web/tools/challenge-snapshot.ts` through the
release engine (`sliding.playStart` and the problem's goals). A changed
file is a new version with a new, empty leaderboard; the old one stays
readable and its replays play. A shipped version is never edited.

**What a move is, and what is ranked.** The counted moves are the game's
moves as `game.ts` keeps them after the last action (Undo is free; moves
undone are not counted; merges as the app merges). Rank: fewest moves,
then the earlier solve (the user, 2026-12-01, question 7: a path found
later never passes one found before it; a solve's time and whether it was
timed are shown and rank nothing. Until then: a timed solve before an
untimed one, then the shorter time, then the earlier solve). Every
accepted solve is a row (names are not identities),
but the same counted path is accepted once per puzzle version (later
copies are refused as duplicates), so each row is a distinct legal path.

**Solves over 1000 moves are not recorded** (the user, 2026-12-01). A
solve whose counted path is longer than its challenge's `recordLimit`
(1000 for the three boards; a small number for the test challenge, so the
specs can cross it) still ends the game: the pieces on the goal are
solved, the timer stops, and the page congratulates the player. But
nothing goes to the server: no submit, no verification, no row, no name
asked. The counted path decides, as the move counter shows it at the
solve, so a player who undoes back to 1000 or under is recorded again.
While the counter is over the limit, a quiet line under it says "Over
1000 moves: this solve will not be recorded". The server refuses a record
over the limit (422 `over_limit`) after deriving the path and before
checking any move, so it never verifies more than 1000 moves. This also
keeps verification well inside the free plan's 10 ms of CPU.

**The solve record** (`shapelogic-challenge-solve`, version 1,
`web/src/challenge/solve-format.ts`):

```json
{
  "format": "shapelogic-challenge-solve", "version": 1,
  "challenge": "heart8-b1", "puzzle": "heart8-v1-3f9a…",
  "app": "2.2.0+<inputs hash prefix>",
  "log": [[3, 14, 6, 0], [12, -1, 0], "u", "r", "0", [7, 0, 6]],
  "t": [0, 812, 2140, 2900, 3050, 9000]
}
```

`log` is every action in order: a move is `[mover, …, dx, dy]` (at least
three numbers; the last two are the shift; movers by their place in the
snapshot's piece list), `"u"` Undo, `"r"` Redo, `"0"` Restart. `t[i]` is
milliseconds of wall clock since the first action. The counted path is
derived by feeding `log` through `game.ts` with the rules module, on the
page and on the server alike, so there is one definition. The server adds
`id`, `moves`, `durationMs`, `timed`, `name` and `created` when it stores
it. Conversion to `.slmoves` (`moves-file.ts`) is a function of the module.
Limits: 4000 log entries, 128 KB of body (20,000 and 512 KB until stage 5
measured the Worker's CPU in workerd: decision 0052); a later version may
add 3D shifts (a version bump, never a reinterpretation). A game whose log
passes the limit can no longer be recorded: the page says so, and Restart
then begins a new game with a new log. Besides the start token the record
may carry `resendKey` (the Checkpoint's fixes): 22 to 64 characters of
base64url the page makes for each solve, by which the server knows the
same record sent again after a lost reply; optional, read and never
stored (only its hash), so the format stays version 1.

**Every solve within the limit is recorded at once; the name comes after.**
At such a solve the page submits the record with no name; the reply carries the rank and an
edit token (an HMAC of the solve id, valid 24 hours). The congratulations
dialog then lets the player set a name (one `PATCH`). Skip leaves it as
"Anonymous". The page says before play that solves are recorded and
published.

**Names.** NFKC, trimmed, inner spaces collapsed; 1 to 24 characters of
letters, digits, spaces and `. _ - '`, none drawn blank (the Hangul
fillers and every default-ignorable code point: the Checkpoint's fixes);
Latin letters not mixed with Cyrillic or Greek ones; no `@`, no `://`, no
`www.`; a short built-in block list checked on a folded form (lower case,
common digit for letter swaps, the common Cyrillic, Greek and small
capital look-alikes as Latin letters, spaces and punctuation removed);
refused with "choose another name". Duplicates are allowed. Rows are drawn with `textContent`, never
HTML. Moderation is by hand: `just challenge-hide <id>` (a `wrangler d1
execute --remote` that sets `hidden`; the row then shows "Anonymous" and
its replay stays).

**Times you can trust a little.** The page asks `POST /v1/start` at the
first move and gets a signed token (HMAC over challenge, puzzle, issue
time, nonce; secret `TOKEN_SECRET`). At submit the server requires
`durationMs <= now - issued + 5 s` and every move at least 100 ms after the
action before it; a nonce is used once (UNIQUE in D1). A solve without a
token (the API was down at the first move) is accepted as untimed: its
time is shown grayed (it ranked after timed solves of the same length
until times stopped ranking: question 7).
A bot that waits in real time can still post a plausible time; there are
no prizes, and the move count, the main rank, is fully verified.

**Hosting.** A second Worker, `shapelogic-challenge`, in
`site/challenge-api/`, on the custom domain `api.shapelogic.xyz`, with D1
(the leaderboard index), R2 (the records), the rate-limiting binding and
CORS for `https://shapelogic.xyz` (and `http://localhost:4321` /
`:5173` only when `ALLOW_LOCAL_ORIGIN` is set). Not inside the site's
Worker: the site deploys on every `site/*` change and its preview builds
would write to the production database. Its Workers Builds project has
non-production branch builds off.

API (`/v1`):

| Method | Path | What |
|---|---|---|
| POST | `/v1/start` | `{challenge, puzzle}` → `{token}` |
| POST | `/v1/solves` | a record (and `token` when it has one) → 201 `{id, moves, durationMs, timed, rank, total, editToken}`; 422 `{reason, at}` (unknown challenge or puzzle version, a bad log, over the move limit, an illegal move at `at`, not solved, a duplicate, too fast); 413; 429 |
| PATCH | `/v1/solves/:id` | `{name, editToken}` → 200, or 422 for a refused name |
| GET | `/v1/leaderboard/all` | every challenge's first ten rows and `total` in one reply (`{boards}`), and with `?mine=<id>,…` where those solves stand (`mine`): the Checkpoint's fixes |
| GET | `/v1/leaderboard/:challenge` | the current puzzle version's rows and `total`: the first ten (`?limit=10`), or fifty from a multiple of fifty (`?limit=50&offset=…`), no other page (the Checkpoint's fixes); a minute behind at most |
| GET | `/v1/solves/:id/rank` | `{rank, total}` |
| GET | `/v1/solves/:id` | the stored record (name blank when hidden); immutable, cached |
| GET | `/v1/health` | `ok` |

D1 table `solves`: `id` (time-sortable), `challenge`, `puzzle`, `moves`,
`actions`, `duration_ms`, `timed`, `name`, `hidden`, `path_hash`, `nonce`
(UNIQUE), `app`, `format`, `created`; UNIQUE `(challenge, puzzle,
path_hash)`; index `(challenge, puzzle, moves, created, id)` (a hidden
row keeps its place, so `hidden` is no part of the order, and the id ends
every tie; `timed DESC, duration_ms` stood between `moves` and `created`
until question 7's answer, `migrations/0003_rank_by_date.sql`). R2:
`solves/<challenge>/<puzzle>/<id>.json` (JSON text, not gzipped: stage 5,
for the CPU it costs), and `rejected/<date>/<id>.json` for records refused
by the verification in a way the page checks before it sends (a bad log
or times, a move too fast, an illegal move, not solved: to catch a drift
between the port and the page; 50 a day at most, indexed by the D1 table
`rejected`, deleted after 30 days by a lifecycle rule; never a record over
the record limit). Since the Checkpoint's fixes also `solves.resend` (the
hash of a record's resend key) and `renames`, and two tables triggers keep
from `solves`: `boards` (a leaderboard's total and version) and `tally`
(its solves by their moves), so no read counts rows. The API as built,
with every refusal and what a read costs: `site/challenge-api/README.md`.

**Abuse.** The client is untrusted: the server re-derives the path from
the log and verifies every move with the rules module before anything is
stored. A path over `recordLimit` is refused before any move is checked. Bodies over 128 KB are refused before parsing (`Content-Length`,
then a counted read). Rate limits per IP with the Workers rate-limiting
binding: 10 submits and 20 starts a minute, 120 reads a minute; reads also
go through the Cache API. Those limits run inside the Worker, so a request
they refuse still counts against the Worker's 100,000 a day: a rate
limiting rule of the zone stands in front of it (stage 8; the Checkpoint's
fixes). A global cap of accepted solves a day per
challenge (500, a D1 count) stops a flood of trivially different long
paths. No Turnstile at first (a third-party script on the page); it is the
first thing to add if spam gets through.

**Privacy.** No cookies, no analytics, no fingerprinting. The Worker never
stores or logs IP addresses (the rate limiter keys on them in memory at
Cloudflare); Workers Logs, if on, carry no request bodies or IPs.
`localStorage` holds only conveniences: the game in progress (so a long
solve survives a reload), the player's last name, their solve ids and
edit tokens, a pending submission; where the browser refuses it, the page
keeps the start token and the solve's answer in memory while it is open
(the Checkpoint's fixes). The challenge page states, before play
and in `/challenge/#privacy`: what is published (the name typed, the
moves and their timings, the date, the app version; a solve over 1000
moves is neither sent nor published), that it is public
and may be used for research under the data license (question 6), that
a refused record is kept unpublished for up to 30 days to catch mistakes
in the checks, then deleted (the Checkpoint's fixes), that nothing else
is collected, that Cloudflare processes requests (link to its
policy), and how to ask for a name to be removed.

**When the API is down.** The game never waits for it. The start token is
fetched in the background (retried; untimed without it). A solve that
cannot be submitted stays in `localStorage` as pending; the dialog says
"Could not reach the leaderboard" with **Retry** and **Download my moves**,
and the page retries on the next visit. Leaderboards on `/challenge/` show
"Leaderboard unavailable" and the links still work.

**Local development without Cloudflare.** `wrangler dev --local` runs the
Worker with local D1 and R2 (no account needed), its schema applied by
`wrangler d1 migrations apply --local`. `just challenge-dev` runs it beside
the page's Vite dev server; the page's API base is a build-time define
(`__SL_CHALLENGE_API__`), `http://localhost:8787` in dev. A test challenge
(a small nested fixture with a short solution, chosen in stage 1) is in the
registry only when built with `--test`, and the Worker accepts it only when
`ALLOW_TEST_CHALLENGE=1` (in `.dev.vars`, never in production).

### Free tier (from knowledge as of 2026; verify each on Cloudflare's pricing pages before go-live)

| Service | Free allowance (verify) | Our use |
|---|---|---|
| Workers | 100,000 requests a day; 10 ms CPU a request; Worker about 3 MB compressed; 128 MB memory; static asset requests free. The limits page as read on 2026-12-01 (stage 5): 10 ms of CPU a request, with "some built-in flexibility" for a Worker that "infrequently" runs over; a start of 1 s; a Worker of 64 MiB uncompressed | an API call per start, solve, name, leaderboard view, replay; the API's Worker is 52 KB minified |
| D1 | about 5 million rows read and 100,000 rows written a day; 5 GB in all, a smaller limit per database | one row a solve; leaderboard reads through a 60 s cache |
| R2 | 10 GB-month stored, 1 million class A and 10 million class B operations a month, no egress fee. Turned on by the user (2026-12-01) | a record is 80 KB at most (a log of 4000 actions), stored as it is; about 13 KB if it were gzipped |
| Rate limiting binding | included on Workers plans; counts per Cloudflare location, approximate | per-IP limits above |
| Workers Builds | a monthly allowance of build minutes, one build at a time | one build per API change |

## How the orchestrator works

One subagent a stage, in order, the
orchestrator doing none of the stage's work. Spawn with `subagent_type:
"general-purpose"` and the stage's **Model** ("Opus 5.5 High" is `model:
"opus"`, `effort: "high"`; "Fable 5.2 High" is `model: "fable"`, `effort:
"high"`). Prompt: "You are doing stage N of `docs/PLAN_FINISHED/CHALLENGE-PLAN.md` in the
worktree `../feature_challenge` (from the repo base). Read the whole plan
first. Do the stage's Work, run its Tests, tick its box and add its Done
line. Do not commit. Report: files changed, tests run with results and
times, anything unrun and why, decisions made, anything that grew, and the
commit message." Check the box, the Done line and `git status --short`
when it returns, and run the stage's quick tests again. If a test fails,
send it back to the same agent to fix before committing. Then commit the
stage on `feature/challenge` with its message and go on to the next stage
(the user, 2026-12-01: do not stop unless the user's input is needed;
never push or merge). Stop only for a question the plan cannot answer or
for a stage marked **the user**: those are the user's hands on the
Cloudflare dashboard or `wrangler`, so the orchestrator prints the
commands and waits.

## Rules for every stage

1. **Where.** The worktree `../feature_challenge` (branch
   `feature/challenge`, made by stage 0). Other sessions work in the repo
   base; touch only this work's files. No stage changes `core/`, `engine/`
   or `api/`; if one must, it stops and tells the user (the demo would
   then need `just site-demo`).
2. **Confirm before changing.** Names here are as of 2026-11-30; read the
   code a stage names first and follow the code, saying so in the Done line.
3. **The front end's rules** (AGENTS.md): strict TypeScript, erasable
   syntax only, relative imports naming their `.ts`, SPDX line and a
   purpose comment, doc comments on public declarations; `just app-check`
   and `just app-test` pass. Saving under `web/src/renderer/` reloads a
   running dev window: check `pgrep -fl "electron-vite dev"` first. Only
   the e2e specs a stage names run, never `just app-e2e`.
4. **Platform-free shared code.** `web/src/challenge/rules/`,
   `solve-format.ts`, `names.ts`, `challenges.ts` and the snapshots import
   no DOM, Node or Cloudflare types: the page, Node's tests and the Worker
   all import them.
5. **Tests.** A new test is seen failing once without the change. Times go
   in `docs/TEST-SUITES.md` (a row per new suite, measured alone). Tell the
   user the expected time before a run of more than a few minutes.
6. **Spelling and names.** American English (`spelling.test.ts`); project
   files say "the user".
7. **Docs.** A map line in `docs/ARCHITECTURE.md` (the `web` section, and
   the directory layout for `site/challenge-api/`) for each file added.
8. **No commits by stage agents.** Leave the stage ready; its message is
   `Challenge N: <summary>`.
9. **Recording.** Tick the box and add under the stage: `Done (date): what
   changed; tests added; checks run and results; numbers measured;
   decisions; what differs from the stage.`
10. **No secrets in the repo.** `TOKEN_SECRET` lives only in Cloudflare
    (`wrangler secret put`) and in a git-ignored `.dev.vars` for local runs.

## Status

- [x] Stage 0: worktree; the user's Cloudflare account steps begin (Opus 5.5 High; **the user**). Account steps 1 to 4 done by the user on 2026-12-01 (see Stage 0)
- [x] Stage 1: the puzzle frozen: shipped copy, snapshot, registry (Opus 5.5 High)
- [x] Stage 2: the play rules in TypeScript, parity with the engine (Fable 5.2 High)
- [x] Stage 3: the solve record, names, the log to a path (Opus 5.5 High)
- [x] Stage 4: the challenge page, play only (Opus 5.5 High)
- [x] Stage 5: the API Worker (Fable 5.2 High)
- [x] Stage 6: submit, the congratulations dialog, retries (Opus 5.5 High)
- [x] Stage 7: the /challenge/ section, leaderboards, replays (Opus 5.5 High)
- [x] Checkpoint: security and parity review of stages 2, 3, 5, 6 (Fable 5.2 High), its fixes (Fable 5.2 High, then Opus 5.5 High)
- [x] Stage 8: go live (**the user**, with Opus 5.5 High; live on 2026-12-01, see its Done line)
- [x] Stage 9: research export, decision records, guide, release notes (Opus 5.5 High; done before stage 8, whose live steps are the user's)
- [x] Stage 10: staging, a second API for the site's preview copies (Opus 5.5 High; the code; its Cloudflare setup is the user's)
- [x] Stage 11: the puzzle's pictures and the goal beside the board (Opus 5.5 High)

| Stage | Complexity | Model | Why |
|---|---|---|---|
| 0 | Low | Opus 5.5 High | setup |
| 1 | Low to medium | Opus 5.5 High | a script and a fixture; mistakes fail a test |
| 2 | High | Fable 5.2 High | a wrong rule is hard to see: it silently rejects a real solve or accepts a false one |
| 3 | Medium | Opus 5.5 High | pure functions with exact tests |
| 4 | Medium | Opus 5.5 High | UI on the existing board; mistakes show on screen |
| 5 | High | Fable 5.2 High | the trust boundary: verification, limits, tokens |
| 6 | Medium | Opus 5.5 High | UI and wiring |
| 7 | Medium | Opus 5.5 High | UI and wiring |
| Checkpoint | High | Fable 5.2 High | a fresh reviewer of the trust boundary; its fixes go to a new agent of the reviewed stage's model (Fable 5.2 High for stages 2 and 5, Opus 5.5 High for 3 and 6) |
| 8 | Low | Opus 5.5 High | commands and a smoke test |
| 9 | Low | Opus 5.5 High | docs and a script |
| 10 | Low | Opus 5.5 High | configuration, a CORS rule and an origin chosen by host |
| 11 | Medium | Opus 5.5 High | a presentation layer and a layout on the shared board; the rules must not move |

---

## Stage 0: worktree; the user's Cloudflare account steps begin

**Model:** Opus 5.5 High; the account steps are **the user's** and can run
beside stages 1 to 7.

**Work.**
- `git worktree add -b feature/challenge ../feature_challenge main` from the
  repo base. Main has this plan only as committed in 83289fc; the later
  edits were uncommitted in the repo base's working tree, so they were
  carried over from there into the worktree, and the repo base's copy was
  restored to 83289fc's. Edit the plan in the worktree from now on. `just
  app-install` in the worktree.
- The user's steps 1 to 4 below are done; question 1 is answered.

**The user, by hand (any time before stage 8).**
1. A Cloudflare account (the site's account) and `npx wrangler login`.
2. R2 turned on in the dashboard (it may ask for a payment method; question 3).
3. `npx wrangler r2 bucket create shapelogic-challenge`.
4. `npx wrangler d1 create shapelogic-challenge`: give the printed
   `database_id` to the orchestrator (it goes into
   `site/challenge-api/wrangler.jsonc` in stage 5; it is not a secret).

Done (2026-12-01, the user): steps 1 to 4. R2 is on and the bucket
`shapelogic-challenge` exists. The D1 database `shapelogic-challenge` has
`database_id` `9813cf70-9b9c-458b-85ac-bdf46161e861`. The binding names in
wrangler's printed snippets (`shapelogic_challenge` for both) are only its
suggestion: binding names live in `wrangler.jsonc` and the code, and stage
5 picks its own (two bindings cannot share a name).

Done (2026-12-01): `git worktree add -b feature/challenge
../feature_challenge main` at 5028fa1 (main's head, after 83289fc). The
plan's uncommitted edits in the repo base (Board 2 corrected, the credit,
the 1000-move limit, the Cloudflare steps done, the answered questions,
the wording, the agents) were copied over the worktree's copy (`cmp`:
identical), then the repo base's copy was restored with `git checkout`, so
those edits live only on this branch. `just app-install` (`npm ci`): 4.8 s,
with Node 26.13.0 and npm 11.20.0 (newer than the Node 22 the plan names;
nothing failed). npm's allowScripts left the install scripts of esbuild,
fsevents and electron-winstaller unrun; esbuild runs without them (checked
with a transform). Electron's binary was not checked: no stage before 4
launches it. Tests: none, as planned. Differs from the stage: the plan
came from the repo base's working tree, not from the commit.

**Tests.** None.

**Try it.** `git -C ../feature_challenge log --oneline -1`.

**Commit message.** `Challenge 0: the plan on its own branch`

## Stage 1: the puzzle frozen

**Model:** Opus 5.5 High. The source is the user's corrected
`tmp/Abe.1 to 8 Heart.xmpuzzle` (2026-12-01, Board 2 with its own goal):
all three boards go into `heart8-v1`.

**Work.**
- `site/public/challenge/puzzles/heart8-v1.xmpuzzle`: the user's file with
  any saved solver data removed (each problem's `state`, counts, times,
  `slideLevelMs`, `<assembler>`, `<pending>`, `<result>`'s solutions), every
  problem given its uid (decision 0044; Board 1 has none in the tmp copy),
  opened and saved once through the release engine (`document.openBytes`,
  `saveBytes`) so the bytes are the engine's. The cleaning script is
  `web/tools/challenge-puzzle.ts`, run once and kept for the next version.
- `web/tools/challenge-snapshot.ts` (`npm run challenge-snapshot`): from a
  shipped file and a problem uid, through the release engine, writes
  `web/src/challenge/puzzles/<puzzle>.json` (the format in Decisions; its
  `sha256` of the source). It refuses a problem outside the port's subset
  (more than one layer, variable cells, partial nesting, vertical moves,
  nested slides off).
- `web/src/challenge/challenges.ts`: the three challenges (`heart8-b1`,
  `-b2`, `-b3`, titles "8 Heart: Board 1" and so on, `recordLimit` 1000),
  and a test challenge (its `recordLimit` a little over its known
  solution's length, so a spec can solve it both within and over the limit)
  from a small nested fixture (`tests/data/puzzles/sliding/slide_pocket_nested.xmpuzzle`
  or `slide_relaxed_heart.xmpuzzle`, whichever has a goal reachable in under
  ten moves with `--nested-slides`; say which and its length), marked
  `test: true`.
- A check that refuses two challenges with the same start and goal (it
  would have caught the old file's Board 2).

**Tests.** `web/tests/unit/challenge/registry.test.ts`: each snapshot's
`sha256` equals its shipped file's, ids unique, no two challenges alike.
`web/tests/engine/challenge-snapshot.test.ts`: each snapshot equals what
`sliding.playStart` and the goals give now (release engine). Expected:
under 5 s added to `just app-test`.

**Try it.** `cd web && npm run challenge-snapshot -- --check`.

Done (2026-12-01): `site/public/challenge/puzzles/heart8-v1.xmpuzzle`
(964 bytes, SHA-256 `0ee0214ab0b291e5…`) made by
`web/tools/challenge-puzzle.ts` from the user's file of 2026-12-01 (read
in the repo base, untouched): Board 1, which the file left paused, went
by `solve.abort` (the engine ran with search folders of its own, checked
with `settings.get` first, so the user's saved search of it is safe), the
document was saved and opened again so Board 1 got its uid
(`7b43ddfa3490bf8b`, decision 0044's derived one; Boards 2 and 3 kept
theirs), then `document.save` wrote it; the tool checks the result (no
state, counts, times, `slideLevelMs`, `<assembler>`, `<pending>`,
solutions) and never replaces a file; a second run gives the same bytes.
The shapes, starts and goals are the user's, compared mark for mark.
`web/tools/challenge-snapshot.ts` (`npm run challenge-snapshot`; `<file>
<puzzle> [uid...]`, or `--check`) writes `web/src/challenge/puzzles/
<puzzle>.json`: one file per puzzle version holding the problems asked
for (format in `web/src/challenge/snapshot.ts`: `source`, `sha256`, and
per problem uid, name, rules, size, floor, pieces with shape number,
name, color, cells and start, goals by shape with their copies and
corners); cells are `[x, y]` in the engine's board coordinates (y = 0 is
the row the plan calls the top). It refuses partial nesting, vertical
moves, nested slides off, more than one layer, variable cells, no goal,
a goal that is no whole piece (`sliding.tray`), a solved start, and two
problems of one file that are the same game; it rewrites a snapshot only
from the same bytes. Colors are the app's (`piece-colors.ts`, the Hole's
two copies apart). `web/src/challenge/challenges.ts`: `heart8-b1`, `-b2`,
`-b3` (`heart8-v1-0ee0214ab0b291e5`, `recordLimit` 1000) and
`test-nested` (`test: true`, `recordLimit` 5), `challengeById`,
`problemOf`, `snapshotOf`, `registryProblems` (the check for two
challenges alike, `sameGame` in `snapshot.ts`, which keys pieces by shape
so the parts' order does not matter). The test challenge is
`slide_relaxed_heart.xmpuzzle`: `slide_pocket_nested.xmpuzzle` solves in
1 move but has one movable group, so every drag merges into one move and
no game can pass a limit; the relaxed heart solves in 3 moves with nested
slides (`shapelogic_cli`), with other groups to wander with. Its file
saves no rules, so the test puzzle is a copy made by the same tool with
`--nested-slides` (`problem.setSolverSettings`):
`web/tests/challenge/test-nested-v1.xmpuzzle` (not served). Also:
`src/challenge/**` in `tsconfig.web.json`, an ESLint block keeping the
shared files (`challenges.ts`, `snapshot.ts`, and stage 2 and 3's
`rules/`, `solve-format.ts`, `names.ts`) free of Node and DOM globals,
the snapshots left to the tool by `.prettierignore`, ARCHITECTURE.md's
map (the web intro moved into the layout table to stay under the
500-line prose cap). Tests: `web/tests/unit/challenge/registry.test.ts`
(11), `web/tests/engine/challenge-snapshot.test.ts` (6: each snapshot
equals the engine's now, byte for byte; 8 Heart clean; refusals,
including the old file's Board 2 rebuilt from Board 1's goal), both seen
failing (a duplicate challenge, a changed goal corner); about 1 to 3.5 s
alone. `just build release` 1 min 20 s (new worktree); `just app-check`
passes (16 s); `just app-test` passes, 729 tests (30 s, as before);
`npm run challenge-snapshot -- --check` current. Differs: the snapshot
holds the puzzle's problems, not one; the test puzzle is a copy with its
rules set. Left for stage 4: `DEMO_INPUTS` still covers `web/src/challenge/`;
the demo was stale before this stage (its manifest hash does not match
main's tree), so `site/tests/demo.test.mjs` fails until `just site-demo`.

**Commit message.** `Challenge 1: 8 Heart frozen as the challenge puzzle, with its rules snapshot`

## Stage 2: the play rules in TypeScript

**Model:** Fable 5.2 High.

**Work.**
- `web/src/challenge/rules/` (platform-free): a position (a corner a
  piece), occupancy, `reach(snapshot, places, piece, carryFirst)` giving
  `ReachGroup[]` in `playReach`'s order (the piece alone, then with what
  is nested in its outline; then the groups of the pieces it is nested in,
  smallest first), `stops` nearest first, without `solved` marks;
  `checkMove(snapshot, places, move)` (movers equal a group in any order,
  `by` among its stops); `isGoal` (any copy on any of its goals); and
  `replay(snapshot, moves)` → `{ok, at, why}`. Port each from
  `core/shapelogic/solve/sliding_search.cpp` (`reachableShifts`, the nested
  mover sets, the play functions at its end), citing them at the top as
  ported files do; read the C++ for what "nested in its outline" is, do not
  guess it.
- Decision record A, `docs/decisions/00NN-challenge-rules-in-typescript.md`
  (the next free number on main and on the open branches; 0050 is the
  newest on main today), in the style of 0039: the page's and the
  server's rules are one TypeScript module, the subset, the parity test as
  the guard, the WASM fallback, AGENTS.md's rule and why this is outside it.

**Tests.** `web/tests/unit/challenge/rules.test.ts`: hand cases on a tiny
pocket board (a piece alone, a cup carrying its piece, a piece that cannot
leave a closed pocket, corners, a one-way move as decision 0033 describes,
the Hole copies on either goal). `web/tests/engine/challenge-parity.test.ts`
(release engine): seeded random games, about 10 games of 150 moves on each
of the three boards and the test challenge and on
`slide_pocket_nested.xmpuzzle`; at every step every piece's reach equals
`sliding.playReach`'s (groups as sets, stops as sets), a random stop is
made, and at the end `replay` equals `sliding.playReplay`'s verdict on the
game and on three mutations of it (a wrong shift, a group without a nested
piece, a move through a piece). `CHALLENGE_PARITY_GAMES=<n>` runs more on
request. Measure: the port's `replay` on a 20,000-move game of Board 1 in
Node (target under 5 ms per 5,000 moves; record the number). Expected
added time: under 20 s in `just app-test`.

**Try it.** `cd web && CHALLENGE_PARITY_GAMES=200 npx vitest run tests/engine/challenge-parity.test.ts`.

Done (2026-12-01): `web/src/challenge/rules/board.ts` (`boardOf`, a
snapshot's problem made ready once: each piece's cells, the holes of its
outline, the goals; a `Position` with what covers each cell, `positionOf`,
`startPosition`, `placesOf`, `movePieces`, `isGoalPosition`) and
`play.ts` (the stage's `reach(problem, places, piece, carryFirst)`,
`checkMove`, `isGoal`, `replay`, and the same of a `Position` kept between
moves: `reachAt`, `checkMoveAt`, `replayFrom`, `nestedGroup`); "snapshot"
in the stage's signatures is a `ProblemSnapshot`. Followed the code, not
the stage's file name: the play functions are in
`core/shapelogic/solve/sliding_play.cpp` and what they use in
`slide_board.{h,cpp}` (cleanup item 21.1 moved them out of
`sliding_search.cpp`), `layoutRefusal` in `model/sliding.cpp`; each file
cites them. "Nested in its outline", from `outlineOf` and `nestedGroup`:
a piece's outline is its cells and every empty cell with cells of it on
both sides in the same row or the same column, at any distance; a piece is
nested when all its cells lie in the outline of a piece of the group, and
the group is followed inward. Groups and stops come in the engine's order
(steps up, down, left, right; outer groups smallest first), refusals in
its order and word for word (`REFUSALS`; one of the port's own, a shift
that is not whole cells). `replay` gives `{ok, at, why, solved}`: `solved`
is whether the moves made end on the goal, for stage 3's "ends off the
goal". `reach` and `isGoal` throw a `RangeError` for places that are no
position (the engine's invalid_argument); `checkMove` gives the reason.
`carryFirst` gives the groups reversed, the order `board.ts` tries with
Shift. A move's `by` may be `[dx, dy]` or a game's `[dx, dy, 0]`, so
`game.ts`'s `Move` and places go in as they are. `boardOf` refuses a
snapshot whose rules are not the ones ported. Decision 0051
(`docs/decisions/0051-challenge-rules-in-typescript.md`; 0050 was the
newest on every branch committed). Tests:
`web/tests/unit/challenge/rules.test.ts` (31, on hand boards drawn as
pictures, `web/tests/helpers/pictures.ts`) and
`web/tests/engine/challenge-parity.test.ts` (24): 10 games of 150 moves
on each board and the test challenge, 5 on the others, two of every five
games from the goal (the copies either way round); reach compared in
order, not as sets, and every stop's verdict with the engine's `solved`
mark; the replay and its three mutations (with `checkMove` on the mutated
move), the refusals' words, places that are no position. Both seen
failing on 16 rules broken on purpose (among them the step order, partial
nesting, the group check skipped, counted goals, a copy held to its own
goal, the pieces that stay, outer groups and their order, holes by row
only, nesting not followed inward, the layer, movers named twice, the
edge of the board, a wording); the 17th, goals judged at their corners
instead of cell by cell, changes no verdict (decision 0051 says why). Measured (`npm run challenge-replay-time`, a new
small tool, plain Node, nothing else running): 20,000 random moves of
Board 1 replay in 12.0 ms, 3.0 ms per 5,000 (target under 5) and 0.6 ms
per 1,000; the test challenge's open board 4.2 ms per 5,000; under Vitest
about twice that, so no test asserts on time. The module is 6.3 KB
minified, 2.9 KB gzipped. Checks: `just app-check` passes (17 s); `just
app-test` passes, 784 tests, 48 s (30 s before: the parity test is 17.8 s
alone, the unit test 0.4 s; docs/TEST-SUITES.md); 200 games a board (the
Try it): 24 passed in 354 s, 405,000 steps. Differs from the stage:
`slide_pocket_nested.xmpuzzle` cannot be played by the engine at all
(its board is a tray with a goal shape, not a start/goal shape:
`sliding.playStart` answers "The problem has no board"), so there is no
`playReach` to compare with; in its place the test plays
`test_sliding_nested.xmpuzzle` (the original's nested test) and seven
more of the sliding fixtures a snapshot can hold (`slide_like_pieces`,
`slide_klotski`, `slide_wide_keys`, `slide_fuzz_05`, `_08`, `_09`, `_10`,
nested slides turned on through the engine; `slide_swapped_eight`,
`_fifteen` and `slide_whole_piece`, unit pieces like the keys', are left
out for the time they would add), Board 1 with the goal of one
Hole taken off (fewer goals than copies, which nothing else has), and ten
hand boards built in the engine through its API from the unit test's
pictures (a group held together only through a nested piece, cups in
cups, a ring, decision 0033's one-way move, copies and goals side by
side). Left for later stages: stage 4's host adds the `solved` flag
`board.ts`'s stops want and asks `isGoal` after a move; no route is ported
(`fewestTurns`), so stage 7's replay moves pieces straight or ports it
with a parity check of the routes; ARCHITECTURE.md's prose is at its cap
of 500 lines exactly; the demo's staleness test still counts
`web/src/challenge/` (stage 4 takes it out of `DEMO_INPUTS`).

**Commit message.** `Challenge 2: the sliding play rules in TypeScript, equal to the engine's`

## Stage 3: the solve record, names, the log to a path

**Model:** Opus 5.5 High.

**Work.**
- `web/src/challenge/solve-format.ts`: the record's types, `parseRecord`
  (strict: unknown fields, wrong types, limits), `pathOf(snapshot, log)`
  (applies `log` through `game.ts`'s `made`, `seek`, `restarted` with the
  rules, so Undo, Redo, Restart and merges are the app's), `verify(record,
  snapshot)` → `{moves, actions, durationMs, pathHash}` or `{reason, at}`
  (also the 100 ms floor between moves and `t` non-decreasing), `toSlmoves`.
  `verify` derives the counted path first and refuses it as `over_limit`
  when it is longer than the challenge's `recordLimit`, before any move is
  checked with the rules. If `game.ts` cannot build the path without the
  rules (read it first), say so in the Done line and keep the order as
  close to this as the code allows. `isRecordable(challenge, moves)` is the
  one test the page and `verify` share.
  `pathHash`: SHA-256 of the counted path's canonical text (Web Crypto,
  present in the browser, Node and Workers).
- `web/src/challenge/names.ts`: `cleanName` → the name or a refusal reason,
  with its block list.

**Tests.** `web/tests/unit/challenge/solve-format.test.ts` (round trips;
each limit; Undo then a new move drops the redo branch; a merged move of
no distance disappears; the count equals `game.ts`'s for the same actions;
a record that ends off the goal is refused; a path of `recordLimit` moves
is accepted and one of `recordLimit + 1` refused as `over_limit` without a
rules call (a spy on the rules module); Undo back to the limit makes a
long game recordable again; `toSlmoves` output is taken by
`moves-file.ts`'s `parse` and `matchStart`). `names.test.ts` (allowed and
refused names, folding, Unicode). Expected: under 2 s added.

**Try it.** `cd web && npx vitest run tests/unit/challenge`.

Done (2026-12-01): `web/src/challenge/solve-format.ts`: the record's
types and limits (`MAX_LOG` 20,000, `MAX_BODY_BYTES` for the Worker,
`MIN_MOVE_MS` 100, a move of 1 to 64 movers, numbers within 1000, times
within a year, an optional `token` of the start, which the server reads
and never stores); `parseRecord` (JSON text or a value; strict: unknown
fields, types, lengths and limits refused as `bad_record` with a
`detail`), `recordText`, `moveAction`/`actionMove`, `gameOf` and
`pathOf` (the log through game.ts's `made`, `seek`, `restarted`),
`pathText`/`pathHash` (one line a move, `movers;dx,dy`, the movers
sorted, so a group named in another order is the same path; SHA-256 by
Web Crypto), `isRecordable`, `verify(record, challenge, problem)` and
`toSlmoves(challenge, problem, path)`. Followed the code: game.ts builds
the path without the rules (its `solved` flag is only kept, so the path
is derived with it false), so the order is the stage's exactly: the
record is of this challenge (`unknown_challenge`) and its puzzle version
(`unknown_puzzle`); moves name pieces of the problem, each once
(`bad_log`, `at` in the log; checked before the path because game.ts's
`sameMovers` takes `[2, 2]` for `[1, 2]`), times start at 0 and never go
back (`bad_times`); the path within the limit (`over_limit`, before any
rules call); the 100 ms floor before a move (`too_fast`; Undo and Redo
may be quick); the rules' `replay` (`illegal_move`, `at` the move's place
in the counted path, `detail` the rules' words); the goal
(`not_solved`). `verify` takes the challenge and its problem
(`ProblemSnapshot`) instead of "snapshot": the limit is the challenge's;
the Worker finds them with `challengeById` and `problemOf` and answers
`unknown_challenge` when either is missing. It is async (Web Crypto).
Grew: game.ts's `made` copies a game's moves at every move, so a
20,000-action log took 450 ms in Node; `gameOf` keeps the moves in one
list and gives `made` a game of only the move before the place shown
(all it reads), so game.ts still decides every merge: now about 5 ms
(the worst refused record, 20,000 moves over the limit: parse 1.3 to 3
ms, verify 4 to 6 ms) and 2 to 6 ms for 1000 counted moves in a
20,000-action log, all checked by the rules (Node, warm to cold; stage 5
measures in workerd and lowers `MAX_LOG` if the 10 ms do not hold).
`web/src/challenge/names.ts`: `cleanName` → `{name}` or `{refused}`
(`empty`, `long`, `characters`, `other`) with `NAME_REFUSALS`, the
sentences the dialog shows ("Choose another name." for the block list and
links); letters of any script (at most two marks on one), digits, spaces
and `. _ - '`, with a letter or digit among them, counted in code points;
the block list in two parts, strings refused anywhere in the folded name
and words refused only whole (Matsushita, Scunthorpe and Dick stay
allowed), folded with accents off, lower case and digits as letters (1
read both as i and l), with `admin`, `mod`, `moderator` and `shapelogic`
reserved. Tests: `web/tests/unit/challenge/solve-format.test.ts` (46:
round trips, every limit and refusal of the form, Undo then a move drops
the redo branch, merges in any order, a merge of no distance gone,
Restart, the count equal to game.ts's on 2000 random actions on Board 1
compared at every step, one hash for the movers in any order, each
refusal of `verify` with its `at`, the 5-move solve of the test
challenge recorded and a legal 6-move one refused as `over_limit` with no
call to any of the rules module's functions (`vi.mock` spies), a 1001-move
log on Board 1 the same, Undo back within the limit recorded,
`toSlmoves` read by moves-file.ts's `parse`, `matchStart` and `remap`);
`names.test.ts` (64: kept, refused and blocked names, Unicode, disguises);
and one case in `web/tests/engine/challenge-snapshot.test.ts`: the moves
file of a solve with an Undo and a merge fits `sliding.playStart`'s own
board and pieces, and `sliding.playReplay` solves on its last move. Seen
failing on 12 rules broken on purpose (the rules asked before the limit,
undone moves counted, the limit off by one, movers unsorted in the hash,
no floor, Undo ignored, the goal unchecked, the windowed game wrong two
ways, names without digit folding, NFKC, or with words matched anywhere).
Checks: `just app-check` passes (17 s); `just app-test` passes, 895 tests,
49 s (48 s before; the two unit files 0.4 s alone). Differs from the
stage: `verify`'s signature; the extra engine case; the linear `gameOf`.

**Commit message.** `Challenge 3: the challenge solve record and name rules`

## Stage 4: the challenge page, play only

**Model:** Opus 5.5 High.

**Work.**
- `web/challenge.vite.config.ts` (base `/challenge/play/`, out
  `site/public/challenge/play/`, CSP with `connect-src` the API's origin and
  no `wasm-unsafe-eval`), `web/src/challenge/index.html`, `main.ts`,
  `page.ts` (the toolbar, counter, timer, Show goal, Carry, Restart's
  confirm, the how-to, the "solves are recorded" line), `host.ts` (a
  `BoardHost` over the rules: `reach` resolves at once), `challenge.css`.
  The page reads `?c=`; an unknown id shows a link to `/challenge/`.
- If `board.ts` needs anything from `sliding.ts` (building a `BoardModel`
  from the start), move that part into a small pure module both import,
  without changing the app's behavior.
- The game in progress and its `log` and `t` kept in `localStorage` per
  challenge and puzzle version (try/catch around every access), restored
  on load.
- Touch: `touch-action: none` on the board, the board fitted to the
  viewport (portrait fits at the board's smallest cell; landscape is
  suggested on narrow screens), the Carry toggle for Shift.
- On the solve: the board says Solved, the timer stops, `aria-live`
  announces it (the dialog itself is stage 6).
- Past `recordLimit`, the line under the counter "Over 1000 moves: this
  solve will not be recorded" (gone again when Undo brings the count back).
- `npm run challenge` (`web/tools/build-challenge.ts`: Vite, then
  `manifest.json` with the version and an inputs hash; `--test` adds the
  test challenge and writes to a scratch folder instead); `just
  challenge-build`. Take `web/src/challenge/` out of `DEMO_INPUTS` so a
  challenge change does not ask for an Emscripten rebuild of the demo; add
  `CHALLENGE_INPUTS`.
- `site/tests/challenge.test.mjs`: the page is built and current.

**Tests.** `web/tests/unit/challenge/imports.test.ts` (the import graph
from `main.ts` reaches none of the forbidden folders; bundle size under
the budget, read from the build). `web/tests/challenge/play.spec.ts` with
`web/playwright.challenge.config.ts` (Chrome, as `build-demo.ts --check`;
a static server over the `--test` build): open the test challenge, drag
its known solution (also with touch emulation, using Carry), see Solved,
the counter and the timer; Undo, Redo, Restart; reload keeps the game.
`just challenge-e2e`. `just site-build`. Expected: the spec about 15 s.

**Try it.** `just challenge-dev`, then `http://localhost:5173/challenge/play/?c=heart8-b1`.

Done (2026-12-01): `web/challenge.vite.config.ts` (root `src/challenge/`,
base `/challenge/play/`, out `site/public/challenge/play/`, the CSP's
`connect-src` written at build: `https://api.shapelogic.xyz`, or
`http://localhost:8787` for `--test` and the dev server, which also gets
`'self' ws:`; no `wasm-unsafe-eval`), `web/src/challenge/index.html`,
`main.ts`, `page.ts`, `host.ts`, `challenge.css`, `env.d.ts` (the defines
`__SL_CHALLENGE_TEST__`, `__SL_CHALLENGE_API__`, `__SL_CHALLENGE_APP__`,
the last the project's version and the inputs hash's first 12 digits,
for stage 6's record), and one file more than the stage names:
`progress.ts` (platform-free), the game as the record keeps it: `act`
logs each action with its time through game.ts's `made`, `seek`,
`restarted`, `restoreProgress` reads the kept text back through
solve-format.ts's `gameOf` and drops what the rules' `replay` refuses.
`host.ts` builds the `BoardModel` from the snapshot (goals' cells from
their shape, no pictures or border, the theme's tray color) and a
`BoardHost` whose `reach` is the rules' at once, so nothing moved out of
`sliding.ts`. The `solved` marks: dropped, as Decisions say: every stop
is unmarked and the page asks `isGoal` after each action. The one
renderer change: `board.ts` imported `isDarkTheme` from `theme.ts`, which
reaches `prefs.ts`, `solver/boxes.ts` and `src/engine/`; it now comes from
the new `shell/dark-theme.ts`, which `theme.ts` re-exports (no behavior
change). Decisions: Carry asks the rules for the groups the other way
round (`carryFirst`), the same as Shift; both at once cancel. A solve ends
the game: the board takes no drag, Undo and Redo are off, and Restart
(asked first) starts a new game with a new log and timer; a Restart before
the solve is the log's `"0"` and the timer runs on (from the first move,
as the record has it), which its dialog says. A move is logged at least
100 ms after the action before it (only a faster-than-human drag is
moved, so a real solve never meets `too_fast`); times never go back. Show
goal (on by default) hides the goals' tint and outlines; past the limit
the line reads "Over <recordLimit> moves: this solve will not be recorded"
(and "Over 20,000 actions" past `MAX_LOG`). The timer and counter are
plain text, the Solved banner beside a `role=status` live line ("Solved
in 3 moves, in 0:02."); Ctrl+Z, Ctrl+Y and Ctrl+Shift+Z undo and redo.
Kept as `sl-challenge:<id>:<puzzle>` in `localStorage`, every access in a
try/catch. Portrait phones get the board at its smallest cells (14 px:
24 cells fit 375 px) and the line "Turn your phone sideways"; a short
landscape screen packs the toolbar. `web/tools/build-challenge.ts` (`npm
run challenge`, `just challenge-build`, `--test` to
`web/out-challenge-test/`), `just challenge-dev`, `just challenge-e2e`.
`DEMO_INPUTS` excludes `web/src/challenge` (`:(exclude)` pathspec);
`CHALLENGE_INPUTS` plus `challengeInputs()`: the files `main.ts`'s
imports reach (`importGraph`, type-only imports left out), so a change
to the app the page does not use leaves it current. The manifest has no
build time, so a rebuild of the same sources gives the same bytes. Size:
16.8 KB of script gzipped (64 KB raw), 1.8 KB of CSS; the budget is set
at 50 KB gzipped, not 150. Tests: `web/tests/unit/challenge/imports.test.ts`
(4: the graph reaches no forbidden folder, `theme.ts`, `prefs.ts`,
`sliding.ts`, `workspace.ts`, nor any package; the built scripts within
the budget; the built CSP), `progress.test.ts` (10: times, the 100 ms
floor, the solve that ends the game and whose log `verify` accepts,
counts equal to `pathOf`, Undo/Redo/Restart only when they change
something, the limit and Undo back within it, kept and read back, ten
kinds of bad text dropped, the clock's text),
`web/tests/challenge/play.spec.ts` with `web/playwright.challenge.config.ts`
(5, Chrome, `vite preview` on port 4791 over a `--test` build: the
3-move solution of the test challenge dragged with the mouse, then with
CDP touch events and Carry (the cup carrying its piece), Solved, the
counter, the timer running then stopped, nothing moving after; Undo,
Redo, a merge, Restart's Cancel and Restart, reloads keeping the game
and the Restart; six moves past the limit of 5 and Undo back;
an unknown id), `site/tests/challenge.test.mjs` (3: built, current, the
puzzle file served). Seen failing: the import test with `board.ts`'s old
import (six forbidden files), the progress test without the floor, the
touch spec with Carry ignored, the site test with a challenge source
changed. Checks: `just app-check` passes (17 s); `just app-test` passes,
909 tests, 49 s; `just challenge-e2e` 5 passed, 6.4 s; `just
challenge-build` 0.4 s; `just site-build` builds (6.9 s) and every site
test passes but the demo's (stale before this branch: its manifest's own
input list still names all of `web/src`, so it stays stale until `just
site-demo`); the play board's e2e specs (`play.e2e.ts`, `piece-images`,
`keymap`, after `npm run build`) 13 passed (six failed to launch beside
the others at first, then passed alone); the dev server serves
`heart8-b1` and `test-nested` with no page error. Differs from the
stage: `progress.ts` and `env.d.ts` added; the budget 50 KB; Restart after
a solve is a new game.

**Commit message.** `Challenge 4: the challenge page, a board that only plays`

## Stage 5: the API Worker

**Model:** Fable 5.2 High. The `database_id` is in stage 0's Done line.

**Work.**
- `site/challenge-api/`: `package.json` (wrangler, vitest,
  `@cloudflare/vitest-pool-workers`, typescript; exact versions),
  `wrangler.jsonc` (name `shapelogic-challenge`, `main` `src/index.ts`, the
  D1 and R2 bindings, two rate-limit bindings, `routes` with
  `{"pattern": "api.shapelogic.xyz", "custom_domain": true}`, `vars`
  `ALLOWED_ORIGIN`), `migrations/0001_solves.sql`, `src/index.ts` (router,
  CORS with preflight, size limits, rate limits, errors as JSON),
  `src/solves.ts` (verify with stage 3's `verify` against the bundled
  snapshot, duplicates, the daily cap, D1 insert, R2 put), `src/tokens.ts`
  (HMAC start and edit tokens, Web Crypto), `src/leaderboard.ts` (ranked
  query, rank, Cache API), `README.md` (the setup commands, local runs, the
  data layout). `.dev.vars.example`; `.dev.vars` git-ignored.
- `.github/workflows/site.yml`: also `npm ci && npm test` in
  `site/challenge-api` (paths: `site/challenge-api/**`, `web/src/challenge/**`).
- `just challenge-api-test`, `just challenge-api-dev`.
- Decision record B, `docs/decisions/00NN-challenge-solves.md`: the
  record format, every solve within the 1000-move limit recorded then
  named (and why longer ones are not), ranking, the trust
  boundary and the checks, tokens and what they do not prove, storage
  layout, privacy, limits.

**Tests.** `site/challenge-api/test/*.test.ts` in workerd with local D1 and
R2: a valid test-challenge solve stored (row and object) with its rank; an
illegal move refused with `at` and kept under `rejected/`; a path over
`recordLimit` refused as `over_limit` with nothing stored; not solved; a
duplicate path; a log over the limit and a body over 512 KB (413 before
parsing); a wrong puzzle version; a token reused; a time shorter than the
token allows; too fast between moves; a refused name; `PATCH` with a bad
or expired edit token; the leaderboard's order with ties (moves, timed,
time, date) and hidden rows; CORS from an allowed and a refused origin; the
rate limiter answering 429 (stubbed); the daily cap. CPU, in workerd,
recorded against the 10 ms limit: the worst accepted record (1000
counted moves in a 20,000-entry log, with hashing and gzip) and the worst
refused one (20,000 entries over the limit).
Expected: about 10 s.

**Try it.** `just challenge-api-dev`, then `curl -s localhost:8787/v1/health`.

Done (2026-12-01): `site/challenge-api/`, a Worker of its own:
`wrangler.jsonc` (`shapelogic-challenge`, the custom domain
`api.shapelogic.xyz`, no workers.dev address, D1 `DB` with stage 0's
`database_id`, R2 `RECORDS`, three rate limiters, not two: `SUBMIT_LIMIT`
10, `START_LIMIT` 20 and `READ_LIMIT` 120 a minute, since the plan names
three rates; `ALLOWED_ORIGIN`, `DAILY_CAP` 500, `REJECTED_CAP` 50; Workers
Logs off; wrangler's usage reports off), `migrations/0001_solves.sql`
(`solves` as planned, the rank index without `hidden` and ending in the
id, an index for the day's cap; a second table `rejected`),
`src/index.ts` (the router, CORS with the preflight, 404 and 405 as JSON,
500 with the error's words only in the log), `http.ts` (JSON replies, the
body read with its bytes counted, the rate limiters' key: an IPv6 address
by its /64), `solves.ts` (`POST /v1/start`, `POST /v1/solves`, `PATCH
/v1/solves/:id`), `leaderboard.ts` (the three reads, each through the
Cache API for 60 s under keys of the Worker's own making, without CORS
headers; an accepted solve and a new name drop the first pages), `tokens.ts`
(HMAC-SHA-256 start and edit tokens signed over different first lines,
checked by `crypto.subtle.verify`, in one spelling only; the ids, 26
characters sorting by time), `env.ts`, `warmup.ts`, `README.md` (the API
and every refusal, local runs, the data, go-live, moderation),
`.dev.vars.example`, `.gitignore`, `scripts/cpu.ts` and `scripts/hide.ts`;
`just challenge-api-install`, `-test`, `-dev`, `-cpu` and `challenge-hide
<id> [--show]` (the one recipe that reaches the account; only its refusal
of a bad id was run); the Site workflow checks and tests the API (paths:
`site/**`, `web/src/challenge/**`, `game.ts`, `moves-file.ts`). Decision
0052 (`docs/decisions/0052-challenge-solves.md`; 0051 was the newest on
every branch). Followed the code, not the stage's names:
`@cloudflare/vitest-pool-workers` is deprecated and renamed
`@cloudflare/vitest-plugin`, so the tests use that (1.8.5, with wrangler
4.165.0, which shares its workerd, and Vitest 5.0.3 as `web/` has;
TypeScript, ESLint and Prettier at `web/`'s versions, with its rules).
`verify` is stage 3's as it is; the Worker adds, before it, the origin, the
rate limit, the size and the start token, and after it the index.
Decisions: a write from a page of another origin is refused (403), a read
only gets no CORS header; local origins (`http://localhost:<port>`,
`127.0.0.1`) only with `ALLOW_LOCAL_ORIGIN=1`, any port, since the page's
specs serve on 4791; a refused token refuses the record (`bad_token`,
`token_time`, `token_used`) and the page may send it again without, as
untimed; the same record sent again with the token of the row it made is
answered 200 as the first was (a lost reply), any other copy is
`duplicate` with the row's id; the day's cap answers 429 `daily_cap`; the
edit token expires a day after the solve, whenever it is given again; a
hidden row takes no new name (403); a blank name is "Anonymous" for the
pages to write, and nothing says which rows are hidden; refused records
are kept only for `bad_log`, `bad_times`, `too_fast`, `illegal_move` and
`not_solved` (what the page checks before it sends), 50 a day, with a row
in `rejected`: never for `over_limit`, another version, a record of no
form or a duplicate; the stored object is the record without its token
with `id`, `moves`, `durationMs`, `timed`, `created` added, and `GET
/v1/solves/:id` puts the name in as it reads it (cached 60 s, not for
good: a name can change for a day and be hidden at any time); health
answers `{ok, tokens}`. **CPU, in workerd** (`just challenge-api-cpu`:
the longest records the format allows sent to a measuring Worker that
`wrangler dev --local` bundles as it does the API, each in 5 new isolates,
the first pass cold, then 20 more; MacBook Air M4; no solve of 8 Heart
exists, so the worst accepted record is a legal random game of Board 1,
1000 counted moves, padded to a full log, verified up to the goal's
check, its hash and its write timed besides). With the stage's limits the
worst accepted record (1000 moves in 20,000 actions, hashed, gzipped) took
17 ms from cold and 8 ms warm, the worst refused one (20,000 moves over
the limit) 11 and 5: neither fits 10 ms even here. So, three changes:
**`MAX_LOG` is 4000 (was 20,000) and `MAX_BODY_BYTES` 128 KB (was 512)**;
**the record is stored as it is, not gzipped** (gzip costs 1.0 to 1.4 ms
of a 4000-action record, for 50 KB of a 10 GB bucket; a record is 80 KB
at most); and **the isolate is warmed up at its start** (`warmup.ts`: a
made-up legal game of each board verified six times before any request;
40 to 60 ms from cold, against a start's own limit of 1 s; without it the
same record takes 8.2 ms from cold instead of 2.2, and the compiled code
is 3 ms slower on a board it has not met, so every board has its game).
Now, cold then warm: the worst accepted record 2.0 to 2.2 ms and 1.7
(one isolate 3: the clock counts whole milliseconds), 2.2 to 2.6 and 1.7
through the Worker's own handler up to the goal's check; the worst
refused, 4000 moves over the limit, 1.8 and 1.2 through the handler; 128
KB that is no record 1.0 and 0.7; a full log that ends in an illegal
move and is kept 1.8 and 1.5. With the handler's own work the worst
accepted record is about 3 ms from cold here; a Cloudflare server's core
is taken as 2 to 3 times slower, so 6 to 9 ms there against 10 (a solve
of a few hundred moves about half). A log of 3000 costs the same as 4000,
one of 2000 about 0.6 ms less here: the next step down if the live
numbers ask for it (stage 8 reads them in the dashboard, and checks that
a start is indeed no part of the first request's 10 ms, which the limits
page does not say outright). The Worker is 52 KB minified, 13 KB gzipped.
Grew: with a log limit that play can reach, a game past it was stuck
unrecordable (Restart only added to the log), so on the page Restart then
begins a new game with a new log (`progress.ts`'s `logFull`, `page.ts`;
the line reads "Over 4,000 actions: this game will not be recorded.
Restart begins a new one"), the page was rebuilt (`just challenge-build`),
`site/tsconfig.json` leaves `challenge-api` out, and `spelling.test.ts`
skips the API's lock file. Tests: `site/challenge-api/test/*.test.ts`, 58
in 6 files inside workerd, the bindings emptied before each test and a
client address of its own for each (the local rate limiter is the real
one): `solves` (24: every case the stage lists, and the object's bytes,
the token never stored, the same solve sent twice, a token of another
board, a body in chunks cut off once over, the real limiter's ten a
minute by address and by /64, 503 without a secret), `leaderboard` (11:
the order through every tie, hidden rows, pages and their bounds, the
cache and what drops it, ranks, the stored record), `names` (5), `http`
(10: CORS, the preflight, look-alike origins, no CORS header from the
cache, 404 and 405, no cookie, a failing binding), `tokens` (6), `warmup`
(2: the made-up games are legal and off the goal on every board); seen
failing on 33 rules broken on purpose, one at a time (among them the
token's time, challenge and version unchecked, a nonce or a path taken
twice, the caps off, `over_limit` kept, the token stored, a hidden name
shown or renamed, origins matched by substring, writes from other
origins, the order and the rank without `timed`, `created` or the id, the
cache keyed by the client's own address, the counted read off, the
warm-up on one board only). Two more for the page: `progress.test.ts`'s
full log, and `play.spec.ts`'s game of 4001 actions begun again (seen
failing without the page's change). Checks: `just challenge-api-test`
passes, 5 s (the checks 3 s, the 58 tests 1 s; eight runs); `just
challenge-api-cpu` 52 s; `just app-check` passes (18 s); `just app-test`
passes, 910 tests, 49 s; `just challenge-e2e` 6 passed, 6 s; `just
site-build` builds, and its tests pass but the demo's (stale since before
this branch); `python3 tests/docs/test_architecture_map.py` at 500 prose
lines (a row for `site/challenge-api/` in the layout table, two lines
joined for it); the Worker run by `just challenge-api-dev` and driven with
curl through a start, a solve, a name, the leaderboard, the rank, the
record, the same solve again, a preflight, 413 by length and in chunks.
Nothing was run against the Cloudflare account. Differs from the stage:
the test package's name; three rate limiters; the limits, no gzip and
the warm-up; the `rejected` table; `http.ts`, `env.ts`, `warmup.ts` and
the two scripts beside the four files named; ESLint and Prettier in the
package; the page's Restart. Left for later: stage 6 reads the README's
"What a client should know" (the refusals, `fetch` with `cache:
'reload'` after its own solve, a `text/plain` body to skip the preflight)
and starts its own API as the README's "Run it locally" shows (a scratch
`--persist-to` folder and `--var`, no `.dev.vars`); stage 8's commands and
checks are in the README's "Go live"; `npm audit` in the package reports 8
moderate findings, all through ESLint's minimatch, as in `web/`.

**Commit message.** `Challenge 5: the challenge API on a Cloudflare Worker`

## Stage 6: submit, the congratulations dialog, retries

**Model:** Opus 5.5 High.

**Work.**
- `web/src/challenge/api.ts` (fetch with a timeout; the base from the
  define), the start token fetched at the first move (retried with backoff,
  kept with the game), the submit at the solve, the pending queue in
  `localStorage` and its retry on load.
- `web/src/challenge/dialog.ts`: a native `<dialog>` opened with
  `showModal()` (focus moves into it and stays; Esc is Skip), heading
  "Solved in N moves" with the time, the rank ("12th of 40 on Board 1") when
  the submit has answered, a labeled name field (prefilled from the last
  name, `maxlength` 24, the refusal shown in an `aria-describedby` line),
  **Save name**, **Skip**, **Download my moves**, **See the leaderboard**;
  the offline state with **Retry**. It works with a keyboard alone and at
  phone width.
- A solve over `recordLimit`: no start token is needed for it and nothing
  is submitted or queued. The same dialog says "Solved in N moves" with
  the time and "Solves over 1000 moves are not recorded on the
  leaderboard", with no name field and no rank; **Download my moves**
  (local only) and **Close**.

**Tests.** `web/tests/challenge/submit.spec.ts` against `wrangler dev
--local` with `ALLOW_TEST_CHALLENGE=1` and a scratch `--persist-to`
folder (started by the config's `webServer`): solve the test challenge,
the dialog opens with focus in the name field, a refused name says why, a
good name saves, the rank shows; with the API stopped the dialog offers
Retry, and a reload submits the pending solve once; a solve over the test
challenge's `recordLimit` shows the unrecorded dialog with no name field
and makes no request to `/v1/solves`. axe-core
(`@axe-core/playwright`) finds no violation in the open dialog. Expected:
about 30 s for the challenge specs.

**Try it.** `just challenge-dev`, solve the test challenge
(`?c=test-nested`).

Done (2026-12-01): `web/src/challenge/api.ts` (the API's calls, each
with a time limit (start 3 s, solve 15 s, name 10 s), never throwing: `ok`,
`refused` (a 4xx), or `unreachable` (no answer, a timeout, 429, a 5xx:
worth trying again); bodies as strings, so a POST is `text/plain` with no
preflight, `credentials: 'omit'`; `fetchStartToken`, `sendSolve`),
`dialog.ts` (`SolveDialog` over a `<dialog id="chDone">` in `index.html`,
opened with `showModal()`), `my-solves.ts` (platform-free, the store
passed in: the player's solves under `sl-challenge-solves`, the last name
under `sl-challenge-name`, the game's start token under
`sl-challenge-token:<id>:<puzzle>`), and the wiring in `page.ts`. The start
token is asked for at a game's first move and tried again (after 0.5, 1
and 2 s) only within 4 s of it: the server takes a solve's time only when
it is within the time since its token and 5 s, so a later token could not
cover the game (`START_WINDOW_MS`); it is kept with the game (by the wall
clock of its first move), so a reload keeps it, and a solve in the first
seconds waits for it before it is sent. At a solve within the limits the
record is kept as a pending entry (with its token) and sent at once; a
refused token (`bad_token`, `token_time`, `token_used`) sends it again at
once without, as untimed; the answer replaces the entry (recorded: id,
edit token, rank, total, timed; refused: the reason, and the listed id of
a duplicate; out of reach: still pending, without the token once that was
refused). Every pending entry, of any challenge, is sent once on each load,
this game's first, its dialog opened again; Retry sends this game's again;
the same record resent with its own token is answered 200 as the first, so
a retry after a lost reply makes no second row. At most 10 pending
entries (a record is up to 80 KB) and 200 in all are kept, the oldest
dropped; stage 7's "Your best" reads the recorded ones. A solve past
`recordLimit` (or a game past `MAX_LOG`) asks for nothing more, keeps and
sends nothing: the dialog says "Solves over N moves are not recorded on the
leaderboard" ("Games of over 4,000 actions" for a full log), with Download
my moves and Close only (a token was already asked for at the first move,
before the count was known). The dialog: "Solved in N moves", "Your time:
M:SS.", a `role=status` line (being recorded; "12th of 40 on 8 Heart:
Board 1." and, untimed, why; "Could not reach the leaderboard…" or "busy"
for 429, with Retry; a refusal in words: a duplicate, another version, the
reason otherwise), the labeled name field (the last name offered,
`maxlength` 24, `aria-describedby` its note, `aria-invalid` on a refusal;
Enter saves), Save name (only once recorded: the note says so before),
Download my moves (`toSlmoves`, `<id>-<moves>-moves.slmoves`), See the
leaderboard (`/challenge/leaderboard/?c=<id>`, stage 7's page), Skip (Close
once a name is saved, and for a refused or unrecorded solve); focus in the
name field, or on Close without one; Esc is Skip; at 420 px or less the
field and the buttons stack. A name is checked with `cleanName` before it
is sent (the refusal's sentence shown), then `PATCH`ed; the API's refusals
(`name` with its message, an expired or bad edit token, `hidden`) and no
answer are said in the note. A "Your solve" button beside the Solved banner
opens the dialog again. Decisions: the plan's default for question 4
(Anonymous) stands; the dark theme's primary button text is dark (white on
its accent failed axe's contrast) and keeps its colors on hover (the
confirm's Restart lost its text on hover before); `ordinal` lives in
`progress.ts` beside `clockText` (Node's tsconfig has no DOM, so a unit
test cannot import `dialog.ts`); `just challenge-dev` now runs `just
challenge-api-dev` beside the page, as Decisions say. The specs' API:
`web/tools/challenge-api-server.ts` (the scratch state `web/out-challenge-api/`
emptied, the schema applied, `wrangler dev --local` on port 4792 with
`ALLOW_TEST_CHALLENGE`, `ALLOW_LOCAL_ORIGIN` and a throwaway secret in an
env file there, `--env-file`, so a developer's `.dev.vars` is neither read
nor written: checked with one that turns both switches off), the second
`webServer` of
`playwright.challenge.config.ts`; the specs' build calls it through a new
`SL_CHALLENGE_API` (the API origin, and so the CSP's `connect-src`, of a
build: `challenge.vite.config.ts`), so `just challenge-api-dev`'s 8787 is
left alone. `@axe-core/playwright` 4.14.0 added to `web/` (exact; 4.14.1
was a week old). The drags moved from `play.spec.ts` into
`web/tests/challenge/drag.ts`. Tests: `web/tests/challenge/submit.spec.ts`
(3: the 3-move solve sent and ranked, focus in the name field, axe in light
and dark, "admin" refused with its sentence, "  Spec   Player " saved as
"Spec Player" and read back from `GET /v1/solves/:id` (timed), Esc, "Your
solve", the leaderboard link, the last name kept; a 4-move solve with the
API out of reach, Retry, the pending entry with its token, then a reload
that sends it once (counted) and records it timed, and a reload after that
sends nothing; a 6-move solve past the limit of 5: the unrecorded dialog,
no name field, Retry or link, focus on Close, axe, the moves downloaded and
read (6 moves), no `/v1/solves` request, nothing kept); each test plays a
path of its own, since the API takes a path once. `play.spec.ts` now fails
every API call (`context.route`) and closes the dialog with Esc after its
solves. `web/tests/unit/challenge/api.test.ts` (12: bodies, cookies, the
paths, each kind of answer, the time limit, the token's tries and its
window, the token refusals resent untimed, a duplicate, a lost or odd
answer kept), `my-solves.test.ts` (7), and `ordinal` in
`progress.test.ts`. Seen failing on rules broken on purpose: the token
fallback, 429 taken as a refusal, the token's window, the pending cap, a
record kept with its answer, the ordinal's teens, a solve past the limit
sent (the submit spec), a pending solve sent twice on a load (the submit
spec, 2 requests), the dark contrast (axe); and the "See the leaderboard"
link shown where it must be hidden (a CSS rule that outweighed `hidden`,
fixed). "With the API stopped" is the browser failing its calls
(`page.route`), not wrangler stopped: the API serves the other specs at the
same time, and the page cannot tell the two apart. Checks: `just app-check`
passes (18 s); `just app-test` passes, 930 tests, 49 s; `just
challenge-api-test` passes, 58 tests, 5 s; `just challenge-e2e` 9 passed in
10.6 s (11 s with the build and the API's start), four runs in a row;
`just challenge-build` (the page rebuilt and left in the tree: 22.5 KB of
script gzipped, 80.6 KB raw, 2.2 KB of CSS; the budget 50 KB); `just
site-build` builds, and every site test passes but the demo's (stale
before this branch); `python3 tests/docs/test_architecture_map.py` at 500
prose lines (map lines only); `just challenge-dev` started both servers,
served the page and gave a start token, and stopped both; screenshots of
the dialog at 375 px in light and dark. Nothing was run against the
Cloudflare account. Differs from the stage: `my-solves.ts` and the specs'
server and drag helper beside the files named; the API failed by the
browser instead of stopped; `ordinal` in `progress.ts`; `just
challenge-dev` runs the API too. Fixed after the orchestrator's
rerun: `just challenge-api-dev` (run by this stage's `just challenge-dev`)
copied `.dev.vars.example` to `.dev.vars` when there was none, and the API's
tests read a `.dev.vars` (the plugin does, as wrangler dev does), so its
`ALLOW_LOCAL_ORIGIN=1` failed the CORS test; now the recipe reads
`.dev.vars.example` with `--env-file` when there is no `.dev.vars` and
writes nothing, and `vitest.config.ts` sets `ALLOW_LOCAL_ORIGIN` to `0` (each
variable the tests rely on is set there; seen failing without it beside a
`.dev.vars`); the README and the example say so; the stray `.dev.vars` (the
example's bytes, written by this stage's run of `just challenge-dev`)
deleted. `just challenge-api-test` 58 passed with no `.dev.vars`, with the
example's and with one turning both switches off; `just challenge-e2e` 9
passed with and without one.

**Commit message.** `Challenge 6: solves submitted, the congratulations dialog, offline retries`

## Stage 7: the /challenge/ section, leaderboards, replays

**Model:** Opus 5.5 High.

**Work.**
- `site/src/pages/challenge/index.astro` (in the landing page's style, not
  a Starlight doc page): what the challenge is (three boards of 8 Heart,
  nested slides, "no computer has found an optimal solution with a
  breadth-first search", the shortest solves as research; never "no one
  has solved it"), how moves are counted (and that solves
  over 1000 moves are not recorded), the three cards
  (a static picture of each goal, "Play" to `/challenge/play/?c=…`, a
  download of the puzzle file), the leaderboards (top 10 each, fetched on
  the client; "Your best: #57, 412 moves" from the ids in `localStorage`;
  "No solves recorded here yet"; "Leaderboard unavailable"), the credit, and
  `#privacy`. `site/src/pages/challenge/leaderboard.astro` (`?c=`, 50 a
  page). A card or line on the landing page linking `/challenge/`.
- The replay mode of the play page: `?c=<id>&replay=<solveId>` fetches the
  record, shows name, moves, time and date, and plays the path with a
  transport (play, pause, step, a slider, speed) on the same board, read
  only; **Download moves (.slmoves)**. An unknown id or the API down says
  so.
- `starlightLinksValidator`: exclude `/challenge/play/` as it does `/demo/`.

**Tests.** `web/tests/challenge/leaderboard.spec.ts` against `wrangler dev`
seeded with three test-challenge solves (a fixture SQL and records): the
order, "your best" row, the replay plays to the goal, the API down state.
`just site-build` (link check). Expected: about 20 s.

**Try it.** `just challenge-dev` with the seed, then `http://localhost:4321/challenge/`.

Done (2026-12-01): `site/src/pages/challenge/index.astro` (`/challenge/`, the
research page's style over `landing.css` and a new `site/src/styles/challenge.css`):
what the challenge is, in the user's wording (people have solved these boards by
hand; no computer has found an optimal solution with a breadth-first search;
nothing else of the solver, never that no one has solved them), the shortest
solves as research, the three boards' cards (the goal drawn as inline SVG when
the site is built by `web/src/challenge/goal-picture.ts` from the snapshot, y up
as the play board draws it, so the goals are told in words, not as top and
bottom rows; Play; the puzzle file's download), how moves are counted (and that
solves over 1000 moves are not recorded), the three leaderboards, the full
credit with the gallery link, and `#privacy` (what is published, CC0 for moves
and times as question 6's default, no cookies, Cloudflare's policy, how to have
a name taken off). `leaderboard.astro` (`/challenge/leaderboard/?c=<id>`, 50 a
page, `&page=`), so stage 6's dialog link works. The landing page links
`/challenge/` from its row of links. The leaderboards are filled on the client
by `web/src/challenge/boards.ts`, built by the play page's Vite build as a
second entry under a fixed name, `/challenge/play/boards.js` (the Astro pages
name it; `is:inline`), so the API's origin is the build's, as the play page's
is; it fills each `data-ch-board` element: the rows as text (rank, name or
Anonymous, moves, time, an untimed one in italics and said, date, Replay), the
player's own marked "(you)", "Your best: #57, 412 moves" from
`sl-challenge-solves` (the best recorded solve of the current version; its rank
from the rows shown or `GET /v1/solves/:id/rank`), "No solves recorded here
yet", "Leaderboard unavailable", "See all N solves", the pages; a board asked for
within a minute of the player's own solve is read past the browser's cache.
Three calls on `/challenge/`, each cached a minute: no `/v1/leaderboard/all`
(Risks). Pure parts in `standings.ts` (the reply read field by field, the best,
words, pages) and `stored-solve.ts`; `api.ts` gained the reads (`leaderboard`,
`rank`, `solve`). The replay, `web/src/challenge/replay.ts` (`?c=<id>&replay=<solve
id>` on the play page, `main.ts`): the record fetched, read back strictly as it
was sent (`storedSolveOf`), its counted path derived by `pathOf` and checked by
the rules (`replayableOf`; a record of another version replays on its own
snapshot while the registry has it), who, moves, time and date, Start, Back,
Play/Pause, Step, End, a slider and the speed (0.5× to 4×; Home, End, the
arrows and Space too), read only (the host gives no reach), Download moves
(.slmoves), links to the leaderboard and to play; an id of no solve, the API out
of reach and a record that cannot be played each say so. **Routes: ported**:
`rules/play.ts`'s `routeAt`, `routesFrom` and `routes` are `fewestTurns` (the
same search in the engine's order), and the parity test now compares every
move's route with `sliding.playReplay`'s steps on every game and mutation (seen
failing with the search's parents changed), so a replay draws each move along the
corners the app's playback would. `PlayBoard.animate` takes an optional `pace`
(the speed; 1 by default, so the app is unchanged). `starlightLinksValidator`
excludes `/challenge/play/` and also `/challenge/` and `/challenge/leaderboard/`
(custom pages the validator cannot see, for stage 9's guide link). The Astro
pages carry a CSP in the build (`connect-src https://api.shapelogic.xyz`; none
in dev). `just challenge-dev` now runs the site too, with `SL_CHALLENGE_DEV=1`:
Astro's dev server passes `/challenge/play/` to the page's Vite dev server, and
the pages load `boards.ts` and that server's client from there (Vite gives a
module its defines through the client); without the variable `/challenge/play/`
is the built page, as `/demo/` is. `just challenge-seed` and
`web/tools/challenge-seed.ts`: three real 5-move solves of the test challenge
(found by the rules over its 208 positions, verified by `verify`, the rows and
objects as the API writes them; a hidden name timed in 3 s, Ada timed in 4 s,
Dan untimed in 2 s) put into a local state with `wrangler d1 execute --local`
and `wrangler r2 object put --local`; `challenge-api-server.ts` seeds the
specs' API (2 s more). Tests: `web/tests/challenge/leaderboard.spec.ts` (3: the
seeded rows' order among the submit spec's, the hidden name as Anonymous, the
untimed time, "(you)" and "Your best" with the row's rank, the summary's link, an
empty board; a replay from its row's link: who and when, read only, axe on the
transport, played at 4× to Solved with the board on the record's last places,
Back, the slider, Step, Start, End, the moves downloaded (5); an unknown and a
malformed solve id, the API out of reach on the replay and on every board with
"Your best" without its rank, an unknown board). The site's leaderboard page
is Astro's, so the spec fills a copy of its markup,
`web/tests/challenge/leaderboard.html`, which the specs' build serves beside the
page: served any other way (a routed reply) Chrome refuses the page's calls to
the API on localhost (Local Network Access). `site/tests/challenge.test.mjs`
(5 more: the built pages' boards and script as the copy has them, their CSP's
API the one `boards.js` calls, the wording, the credit, `#privacy`, the three
goal pictures, the landing page's link). `web/tests/unit/challenge/standings.test.ts`
(13: replies, the best, words, pages, a stored solve read back, replayed and
refused, the goal pictures), a route case in `rules.test.ts`, the reads in
`api.test.ts`, the second entry in `imports.test.ts`. Seen failing: the parity
test on the route search's parents, the unit tests on the best's timed rule, the
drawing order and a replay of no solve, the spec on the speed label's contrast
(axe; fixed). Checks: `just app-check` passes; `just app-test` passes, 945
tests, 51 s; `just challenge-api-test` passes, 58 tests, 5 s; `just
challenge-e2e` 12 passed in 14 s, four runs; `just challenge-build` (the page
and `boards.js` left in the tree: 28 KB of script gzipped, 15.2 and 11.0 KB and
`boards.js` 1.9; the budget 50 KB); `just site-build` builds with the link
check, and every site test passes but the demo's (stale before this branch; the
board's `pace` changes its inputs too); `python3
tests/docs/test_architecture_map.py` at 500 prose lines (map lines only);
`just challenge-dev` with the seed served `/challenge/`, the leaderboard and a
replay at 1200 and 390 px, light and dark, with no page error. Nothing was run
against the Cloudflare account. Differs from the stage: the leaderboards are
filled by a script of the play page's build, not by Astro's own; the spec's
leaderboard page is a copy of the Astro markup; the goal text in words; the
seed generated, not a fixture file; the link check's two more exclusions; the
board's `pace`. Astro 7's `astro dev` started from a script that is not a
terminal ran itself in the background here (`astro dev stop` ends it); in a
terminal `just challenge-dev` stays in front.

**Commit message.** `Challenge 7: the challenge section, its leaderboards and replays`

## Checkpoint: security and parity review

**Model:** Fable 5.2 High, a fresh agent that wrote none of it. Review
stages 2, 3, 5 and 6 (the diff from the branch point) for: a record the
server accepts that is not a legal solve; a record over `recordLimit` that
is stored or has its moves checked, or a page that submits one; a legal solve the page allows
that the server refuses; injection in names (D1 parameters, rendering);
limits bypassed (chunked bodies, huge numbers, deep arrays); token
forgery or reuse; CORS; what is logged; free-tier exhaustion by one
client. Findings only; fixes by a new agent of the reviewed stage's model:
Fable 5.2 High for findings in stages 2 and 5, Opus 5.5 High for stages 3
and 6.

**Fixes (Fable, 2026-12-01)**, of the review's findings 1, 2, 3 (the API's
side), 5 (the server's side) and 7; findings 4, 6, 8 and 9 and the pages'
side of 3 and 5 are the next agent's, 10 the user's to decide.

*Finding 1, the rules' shared scratch.* One board is made for a problem
and its scratch served every call, with flags a call set and cleared: a
call that never finished left a mover's flag set, and every later replay
on that board took the piece for no obstacle (the review's proof: a move
through the Blank block accepted). Now no flag is set and cleared: a mark
is the stamp of the call that made it (`stampsOf` in `rules/board.ts`:
`moving` and the new `counted` hold stamps as `seen` did), a call takes
its stamps before it writes one, and no later call is given them again
(when they run out the marks are wiped first, then the count starts
again). Nothing is cleared at the end of a call, so there is nothing a
cut-off call can leave undone, in any public entry: `nestedGroup`,
`reachableShifts`, `routeAt`, `reachAt`, `checkMoveAt`, `replayFrom`,
`routesFrom` and the five over them. Chosen over a reset at each entry,
which costs a fill a call (thousands a replay) and holds only where
someone remembered it. Tests: `rules.test.ts`, two more (34): each of
those entries cut off by an exception at every read of its arguments in
turn (a Proxy that throws at the n-th read, n from 1 until the call gets
through), the rules' answers about Board 1 compared after each cut; and
the scratch filled with what earlier calls wrote (a flag of 1, the last
stamp, in every list), and the stamps running out mid-game. Both seen
failing on the old flags (the Heart's group lost a Hole; "Those pieces do
not move as one" on a legal game). The parity test passes (24, 18 s); the
replay costs what it did (`npm run challenge-replay-time`: 12.2 ms for
20,000 moves, 12.0 before). Stage 8 now says to watch for error 1102.

*Finding 2, D1 rows read through the leaderboard.* Four changes
(`src/leaderboard.ts`, `migrations/0002_boards.sql`). Only the pages the
site shows are served: the first ten rows (`limit=10`, no offset but 0)
and fifty rows from a multiple of fifty; anything else is 422
`bad_request` before D1 is asked, and a page past the end is answered
from the total (stricter than "10 at multiples of 10": no page shows ten
rows from an offset, and each would be a cache entry more). Nothing is
counted: `boards` has a row a leaderboard (`total`, and a `version` that
is one more after a solve added or deleted, a name set, a name hidden or
shown) and `tally` the leaderboard's solves by their moves in spans of 1,
8, 64 and 512, both kept by triggers on `solves`, so they are right for
every writer (the Worker, the seed tool, `just challenge-hide`, a hand at
the console; `INSERT OR REPLACE` alone goes round a DELETE trigger, so
the seed tool now deletes, then inserts). A page and a rank are kept in
the Cache API under their leaderboard's version for a day, so they are
read from D1 once a version, not once a minute; what a location knows of
the versions (all leaderboards in one query) it keeps a minute, and drops
when it takes a write or meets a newer version in D1: a solve or a name
is seen at once where it was made and within the minute elsewhere, as
before. A rank is summed from the tally and ranges of the rank index
(four, one a tie-break; two since finding 10's order, below). And the versions are bounded: a solve's name can be set five times
(`MAX_RENAMES`; 403 `name_changes`; without it one edit token would be a
new version as often as it is taken). **Rows read, on a leaderboard of
2000 rows** (D1's own `rows_read`, counted by `test/meter.ts`; `sqlite3`'s
`.scanstats` on a database built from the migrations gives the same
scans: 2000 for the count, 1950 for `OFFSET 1900`, 2000 past the end, as
the review found):

| Read | Before | After |
|---|---|---|
| the first ten rows | 2010, again every minute | 12, once a version |
| fifty rows from 1900 | 3950, again every minute | 1951, once a version |
| a page past the end; any other `limit` and `offset` | 4000, each its own cache entry | 0 |
| a rank | 2005 to 4001, mean 2974, again every minute | 10 to 31, mean 21, once a version (8 to 28, mean 20, in finding 10's order) |
| any read again with nothing changed | all of it, every minute | 0 (1 a minute for the versions) |
| an accepted solve, rows written | 6 | 11 |

Left: a page costs its offset, so every page of N rows read once is N²/100
rows (2,750 at 500 rows, 41,041 measured at 2000), once a version; the
next step, if leaderboards get that long, is to seek a page's first row
through the tally (decision 0052).

*Finding 3, the Worker's requests (the API's side).* `GET
/v1/leaderboard/all`: `{boards: [...]}`, a reply of `GET
/v1/leaderboard/:challenge` for every challenge in the registry's order
(the test challenge only where it is allowed), built from the same kept
pages, so it reads nothing the second time. "Your best" is folded in:
`?mine=<id>,<id>` (solve ids, a challenge each at most) adds `mine`,
`{id, challenge, puzzle, rank, total}` for each id that is a solve, as
`GET /v1/solves/:id/rank` gives it; so `/challenge/` is one request where
it was three to six. Chosen over a second call for the ranks: they come
from the same kept entries, and a visitor with no solve sends no `mine`.
The page is not switched to it yet (the next agent's). Stage 8 has the
zone's rate limiting rule, with the free plan's settings as its
documentation read on 2026-12-01 (one rule; the expression may use the
path, not the hostname; counted by IP; 10 seconds, block 10 seconds), and
the README's "Go live" has the same.

*Finding 5, an untimed solve sent twice (the server's side).* The record
takes an optional `resendKey` (`solve-format.ts`: `RESEND_KEY`, 22 to 64
characters of base64url); the row keeps its SHA-256 (`solves.resend`),
the stored object never has it. The same path sent again with the same
key is answered 200 with the first reply's id and edit token, as a timed
resend is by its nonce; with another key or none it is a `duplicate`. The
format stays version 1: the field is optional, read and never stored, as
`token` is, and no record of version 1 was stored before it. A page built
before it sends none and is treated as before; a Worker without it would
refuse the field, so the Worker is deployed first (stage 8's order). The
page does not send it yet (the next agent's).

*Finding 7, a record over the limit kept.* `verify` now says `over_limit`
before it looks at the log's moves and times (the stage's own order: "the
counted path first"), so such a record is never `bad_log` or `bad_times`
and never kept; decision 0052's check 6 says so. Tests in
`solve-format.test.ts` and the API's `solves.test.ts` (six ways a
six-move record of the test challenge is wrong besides; nothing stored),
both seen failing first.

*Finding 10, a copy placed above its original (the user's decision,
2026-12-01, after the fixes above were committed in 8078f3a).* Among
solves of equal moves the earlier one ranks first, then the id; a solve's
time and whether it was timed rank nothing, so the best solve's path with
two moves swapped, replayed at the time floor, now lands behind it.
`migrations/0003_rank_by_date.sql` makes the rank index `(challenge,
puzzle, moves, created, id)` and gives every leaderboard a new version
(pages kept under the old one are in the old order); `boards` and `tally`
are by moves and stay as they are. `src/leaderboard.ts`: a page's `ORDER
BY moves, created, id`; a rank's ties are two ranges of the index (the
earlier solves, and those of the same instant with a lesser id), so a
rank reads 8 to 28 rows on the 2000-row leaderboard, mean 20. The
combined reply (`/v1/leaderboard/all`), the pages and the ranks follow,
being the same reads.
On the pages, only what the order needs: `standings.ts`'s `bestOf` (the
player's best is the fewest moves, then the earlier solve), `boards.ts`'s
tooltip of an untimed time (it no longer says where it ranks), the one
sentence on ranking in `index.astro` and in `leaderboard.astro`; the page
rebuilt (`just challenge-build`). The seed tool's rows are unchanged and
now rank by their dates: Ada, Dan, then the hidden name (the fastest timed
one, last), which is what the leaderboard spec expects. Tests: the API's
order test (ties through moves, the date, the id, with times and timed
set against the order: the first to solve in 3 moves is untimed and the
slowest, the fastest timed one the last of its length), a later faster
timed solve accepted behind an earlier slower untimed one (rank 2, and on
the board), a resent solve keeping its rank 1 with a faster one after it,
the ranks of each; `standings.test.ts`'s best. Seen failing first: seven
of the API's tests on the old order, the unit test on the old `bestOf`.
The test helper `accept` now sends each solve a millisecond or more after
the one before, since two solves of one millisecond rank by their random
ids. Decision 0052's "Ranking", the README's "The order" and question 7
say it. Checks: `just app-check` passes; `just app-test` passes, 952
tests, 50 s; `just challenge-api-test` passes, 73 tests, 5 s; `just
challenge-e2e` 12 passed, 14 s; the site's challenge test (8) passes.

Tests added: `web/tests/unit/challenge/rules.test.ts` (2),
`solve-format.test.ts` (1, and the resend key's forms), the API's
`leaderboard.test.ts` (21, was 11: the pages there are, the minute, what a
read costs in rows, the tally's spans, `/all` and `mine`), `solves.test.ts`
(4 more), `names.test.ts` (1 more), and `test/meter.ts`. The API's new
rules were each broken on purpose and seen caught, 24 of them (among them:
the key not matched, stored plain, kept in the object; no limit on names;
any limit or offset taken; a page past the end read; pages kept or looked
up under one version; the old count for a rank; a span of the tally left
out or summed too far; a tie not counted; nothing forgotten after a write;
a new version not learned; ranks and a solve's ranking not kept; the test
challenge listed everywhere; `mine` of any length or not read; a hidden
name without a new version; a deleted row left in the tally). Checks:
`just app-check` passes (18 s); `just app-test` passes, 952 tests, 50 s;
`just challenge-api-test` passes, 73 tests, 5 s (five runs); `just
challenge-e2e` 12 passed, 14 s (four runs); `just site-build` builds and
its tests pass but the demo's (stale since before this branch); `python3
tests/docs/test_architecture_map.py` at 500 prose lines (map lines only);
`just challenge-build` (the page rebuilt and left in the tree: the rules
and the record are its inputs). **CPU** (`just challenge-api-cpu`, twice,
and once on the committed code in a scratch copy, the clock counting whole
milliseconds): the worst accepted record's steps 2.0 to 2.4 ms from cold
and 1.6 to 1.7 warm (2.6 and 1.6 before), through the handler to the
goal's check 2.2 to 2.8 and 1.7 (2.2 to 2.6 and 1.7); a full log stored
through the handler 3.4 to 4.0 and 1.4 to 1.5 (3.6 to 3.8 and 1.6 to 1.7);
over the limit through the handler 1.8 to 2.0 and 1.2 (1.6 and 1.2); 128
KB of no record 1.4 to 1.6 and 0.7 (1.0 and 0.7): no change that the clock
can show. Nothing was run against the Cloudflare account. Decisions 0051
and 0052 amended; the README's API, "What a read costs", "Data" and "Go
live". For the next agent: `/challenge/` to call `/v1/leaderboard/all`
(with `mine`); the page to make and keep a `resendKey` and to keep it when
it sends a record again untimed (`api.ts`'s `untimed` drops it now); a
sentence for `name_changes` in the dialog (it says "The name was not
saved." until then); `/challenge/#privacy` does not say that refused
records are kept 30 days (finding 7's note).

**Fixes (Opus, 2026-12-01)**, of the page's side: findings 3 and 5 (the
page), 4, 6, 7's note, 8 and 9, the sentence for `name_changes`, and
stage 9's spreadsheet cells.

*Finding 3, `/challenge/` in one request.* `boards.ts` fills the boards
of ten rows from one `GET /v1/leaderboard/all`, its `mine` the player's
best recorded solve on each of those boards (`standings.ts`'s `bestIds`,
one a board), read by `allStandingsOf` (a board of another version or not
of the form left out, a rank that is none left out); "Your best" takes its
rank from the rows shown, else from `mine`. A paged board
(`/challenge/leaderboard/`) asks for its own page and, only when the best
is not on it, the best's rank; its rows are always the API's pages (ten,
or fifty from a multiple of fifty: `data-rows` is no longer read).
`api.ts` gained `leaderboards`. So a view of `/challenge/` is one request
(three to six before); the leaderboard spec counts them (the page and the
combined reply, nothing else) and checks a rank taken from `mine` (the
reply's rows cut by a routed reply).

*Finding 4, names.* `names.ts` refuses a name with a character drawn blank
(`\p{Default_Ignorable_Code_Point}` and the four Hangul fillers by name:
U+115F, U+1160, U+3164, U+FFA0; enclosing marks too) as `characters`, so
every name has a visible letter or digit; refuses a name mixing Latin
letters with Cyrillic or Greek ones as `mixed` (a new refusal, "Use
Latin, Cyrillic or Greek letters, not a mix of them.", which the Worker
answers with the rest); and folds look-alikes before the block list:
Latin small capitals, dotless i, ł, ø and the like, the common Cyrillic
and Greek look-alikes by case (Greek Η is H, η is n), and the modifier
letters that pass for an apostrophe (which part words, as `'` does). Both,
not one: the mixed rule catches a homograph of a Latin word ("аdmin",
"fuсk", "ShаpeLogic"), the folding a disguise in one script ("ᴀᴅᴍɪɴ",
"admın", "ЅЕХ", "ΝΑΖΙ"). Every example of the finding is refused (of the
review's `names.mts`, only ordinary names are kept now: "אב 12", "-2-3",
"buy-pills.com", and two with odd spaces made plain), and names in one
script are kept (Cyrillic, Greek, Arabic, Hebrew, Japanese, Korean, Vietnamese,
Turkish, accented Latin: tested).

*Finding 5, the resend key on the page.* `page.ts` makes a key at each
solve (`api.ts`'s `newResendKey`: 16 random bytes, base64url, 22
characters), keeps it in the pending record and sends it every time; the
untimed copy sent after a refused start token keeps it (`untimed`). The
submit spec loses the reply of an untimed solve (the request reaches the
API, the browser's answer is cut off), then Retry: 200 with the first
reply's id and edit token, and the solve is named. Without the key it
was "These exact moves are on the leaderboard already".

*Finding 6, no localStorage.* `my-solves.ts`'s `withMemory`: the page's
store writes through to localStorage and keeps in memory what it refused
(a key localStorage took is read from it again, so another tab's writes
are seen); the start token, the solve's answer and the name last as long
as the page. The submit spec makes `localStorage` throw: the solve is
timed, named, and "Your solve" shows its rank without a second POST.

*Finding 7's note.* `/challenge/#privacy` says that a solve the
leaderboard refuses is not published and its record is kept, unpublished,
for up to 30 days to catch mistakes in the checks, then deleted
(`site/tests/challenge.test.mjs` checks the sentence).

*Finding 8, right-to-left names.* The replay's header puts the name in a
`<bdi>` of its own, as do a leaderboard row's name cell (before " (you)")
and the dialog's notes ("Listed as …", "Saved: …"); the name field is
`dir="auto"`.

*Finding 9, a game over a year old.* `progress.ts`'s `gameFull(p, now)`
(was `logFull`): `log` past `MAX_LOG`, or `time` when the game's time at
`now` (its last action's once solved) is past `MAX_MS`; `recordable`
takes `now`. The page treats `time` as a full log: the line "Begun over a
year ago: this game will not be recorded. Restart begins a new one",
Restart's confirm says so and begins a new game, and a solve of it shows
"Games of over a year from the first move are not recorded on the
leaderboard." and is never sent.

*The rest.* `page.ts`'s `NAME_NOT_SAVED` has `name_changes` ("The name of
this solve has been changed too often to change again."). Stage 9's Work
says how `summary.csv` keeps a cell from being read as a formula. Decision
0052 amended (names, the resend key on the page, the page's request,
`gameFull`, memory, privacy).

Tests: `names.test.ts` (49 more: the blank letters, the mixed names, the
look-alikes, names of one script kept), `progress.test.ts` (the year),
`my-solves.test.ts` (3: `withMemory` refused, null, working, full),
`api.test.ts` (2: the key kept untimed, the key's form; the combined
read's path), `standings.test.ts` (3: the combined reply, what it leaves
out, `bestIds`), the API's `names.test.ts` (four names more through
PATCH, among them `mixed`), the specs (5 more: the leaderboard's one
request and a rank from `mine`; a game over a year old solved and begun
again, and unsolved; the lost reply; no localStorage), and the site's
sentence on refused records. Seen failing first: the names tests on the
old `names.ts` (27, and "adminʼ" in the review's script); the year's unit
test with `gameFull` blind to time; the untimed key's test on the old
`untimed`; the site test on the old page; and the specs, all at once, on
the old `boards.ts`, `replay.ts` and `dialog.ts` with the key, the memory
and the year taken out of `page.ts` and `progress.ts` (8 failed: both
leaderboard tests, the replay's `<bdi>`, the dialog's, both year specs,
the lost reply and no localStorage), and the lost reply again with only
the key left out of what is sent ("These exact moves are on the
leaderboard already"). Checks: `just app-check` passes (18 s); `just
app-test` passes, 1010 tests, 50 s; `just challenge-api-test` passes, 73
tests, 5 s; `just challenge-e2e` 17 passed, 18 s; `just challenge-build`
(the page and `boards.js` rebuilt and left in the tree: 29.8 KB of script
gzipped, the budget 50); `just site-build` builds, and every site test
passes but the demo's (stale since before this branch); `python3
tests/docs/test_architecture_map.py` at 500 prose lines (map lines only).
Nothing was run against the Cloudflare account.

Done (2026-12-01): the review (Fable 5.2 High; findings in the session's
scratch folder, not in the repo) found ten points: the rules' shared
scratch (1), D1's rows read through the leaderboard (2), the Worker's
requests unprotected (3), names bypassed by look-alike and blank letters
(4), an untimed solve whose reply was lost never named (5), no naming
without localStorage (6), a record over the limit kept as rejected (7),
right-to-left names in the replay's header (8), a game over a year old
refused unsaid (9), and a copy ranked above its original (10, the user's
to decide); and, for stage 9, formulas in `summary.csv`. All are fixed:
1, 2, 3's API, 5's server, 7 and 10 (the user's answer: the earlier solve
first among equal moves) by Fable 5.2 High in 8078f3a and b1a95ac; 3's
and 5's page sides, 4, 6, 7's note, 8 and 9, the `name_changes` sentence
and stage 9's note by Opus 5.5 High (above). Left for stage 8: the zone's
rate limiting rule, the CPU and 1102 checks on the live dashboard, the
Worker deployed before the pages. Differs from the Checkpoint: its fixes
went to two agents by the stages' models, as the table says; `data-rows`
is no longer read; `names.ts` has a fifth refusal, `mixed`.

## Stage 8: go live

**Model:** Opus 5.5 High prints and checks; **the user** runs the
account commands.

**The user, by hand**, in the worktree's API folder: the branch is not
merged yet, so the commands run from
`/Users/colin/git/shapelogic/feature_challenge/site/challenge-api`, with
its own packages installed first (`npm ci` there: wrangler 4.165.0, which
`npx wrangler` then runs):

```bash
cd /Users/colin/git/shapelogic/feature_challenge/site/challenge-api
npm ci                                                 # the folder's wrangler (4.165.0)
npx wrangler deploy --dry-run --outdir "$(mktemp -d)"  # optional: builds and lists the bindings; no account call
npx wrangler login                                     # if not done in stage 0
npx wrangler d1 migrations apply shapelogic-challenge --remote   # 0001_solves, 0002_boards, 0003_rank_by_date; asks to confirm
openssl rand -base64 32 | npx wrangler secret put TOKEN_SECRET  # no Worker yet: wrangler makes an empty one to hold it
npx wrangler deploy                                    # the Worker, on api.shapelogic.xyz (zone on Cloudflare); the secret stays
npx wrangler r2 bucket lifecycle add shapelogic-challenge rejected-30d rejected/ --expire-days 30   # asks to confirm
cd /Users/colin/git/shapelogic/feature_challenge && just challenge-smoke   # about 25 s; nothing stored
```

Each command was checked against the installed wrangler's own `--help`
(4.165.0, 2026-12-01): the syntax above is its syntax (`d1 migrations
apply <database> --remote`; `secret put <key>`, the value read from the
pipe when stdin is no terminal; `deploy`; `r2 bucket lifecycle add
<bucket> [name] [prefix] --expire-days`). Two things the help does not
say, from wrangler's code: `secret put` before the first deploy finds no
Worker and, with the value piped (no terminal to ask), creates an empty
Worker of that name to hold the secret, which `deploy` then replaces (a
deploy never deletes secrets); and `d1 migrations apply --remote` asks
before it applies and takes a backup. Then in the dashboard: Workers & Pages ▸
`shapelogic-challenge` ▸ Settings ▸ Builds, after the merge to main (main
has no `site/challenge-api` before it): connect the repository
(production branch `main`), build command `npm ci`, deploy command
`npx wrangler deploy --env=""` (the top level: with `env.staging` in the
file a bare deploy warns), "Enable Preview builds" unticked (a preview would
use the live D1 and R2), Advanced settings ▸ Path `site/challenge-api`,
API token left for Cloudflare to make, no build variables (`TOKEN_SECRET`
is a Worker secret, not a build variable); then, once connected, build
watch paths `site/challenge-api/*`, `web/src/challenge/*` and
`web/src/renderer/play/*` (the Worker bundles `game.ts` and
`moves-file.ts`); and leave `site/challenge-api/*` out of the site
project's watch paths. A clean copy of the branch builds from that path
alone (`npm ci` there, no `web/node_modules`; checked 2026-12-01).
Workers Logs stay off (`observability` in `wrangler.jsonc`: its request
logs would carry client addresses). After the first deploy, read the
Worker's CPU time in the dashboard (Metrics): stage 5's measurement is
local, and 6 to 9 ms is what it expects of the worst record there; if a
request runs over, `MAX_LOG` comes down to 2000 first (decision 0052).
And see that the first request after a deploy answers (no error 1102):
the Worker verifies a made-up game of each board when an isolate starts
(`src/warmup.ts`, about 50 ms locally, against a start's own limit of
1 s), which stage 5 took to be apart from a request's 10 ms; if it is
not, the warm-up's import comes out of `src/index.ts`.

**No request ended for its CPU** (the Checkpoint's finding 1). After the
smoke test, and again after the first real solves, the user confirms on
the live dashboard (Workers & Pages ▸ `shapelogic-challenge` ▸ Metrics:
the errors, "Exceeded CPU Limit") that no request was ended for its CPU
limit (error 1102). The rules are now safe against a call cut off mid-way,
but whether Cloudflare goes on using an isolate after such an end is not
documented, and a 1102 is a solve lost: if one shows, `MAX_LOG` comes down
(2000) before anything else.

**A rate limiting rule in front of the Worker** (the Checkpoint's finding
3; the user, in the dashboard). The Worker's own rate limiters run inside
it, so a request they refuse has already been counted against the free
plan's 100,000 requests a day: without this rule a loop on `/v1/health`
from one address takes the API down for everyone until 00:00 UTC. The
zone `shapelogic.xyz` ▸ Security ▸ Security rules ▸ Create rule ▸ Rate
limiting rules (the free plan has one such rule; its settings as the
documentation read on 2026-12-01, to be checked against what the form
offers):

| Field of the form | Value |
|---|---|
| Rule name | `challenge-api` |
| Field, Operator, Value | URI Path, starts with, `/v1/` (the expression: `(starts_with(http.request.uri.path, "/v1/"))`) |
| With the same characteristics | IP (the free plan's only one) |
| When rate exceeds | 10 requests, period 10 seconds (the only period) |
| Then take action | Block |
| Duration | 10 seconds (the only duration) |

Then Deploy. The free plan's expression can match the path but not the
hostname, so the rule is for `/v1/` on the whole zone; the site has no
page there. Ten requests in ten seconds is more than a visitor makes
(`/challenge/` is one request, a solve three or four) and holds one
address under 86,400 requests a day. If visitors behind one address get
blocked, 20 is the next value (one address could then spend the day's
requests in 14 hours). A day later, the user checks in the dashboard that
requests the rule blocked are not in the Worker's request count (the
documentation says only that requests that "hit a Worker" count).

**The order.** The Worker is deployed (and its migrations applied) before
the merge publishes the pages, now and at every later change of the
record: a page may send a field (`resendKey`) only a Worker that knows it
accepts.

**Work (agent).** `just challenge-smoke`
(`site/challenge-api/scripts/smoke.ts`): against the live API, health
(`tokens` true: the secret is set), each leaderboard and
`/v1/leaderboard/all`, a page there is not (`?limit=7`: 422), CORS from
`https://shapelogic.xyz`, a refused record (422, with no test challenge in
production; one of them the longest log that is over the record limit,
`test/cpu/cases.ts`'s `overLimit`, so the dashboard shows the CPU of a
worst refused record), a 413, and no `Set-Cookie` anywhere. Merge to `main` (the user's call) publishes the pages; do it
after the API answers.

**Tests.** `just challenge-smoke` (about 25 s: its requests are paced).

**Try it.** `https://shapelogic.xyz/challenge/` after the merge.

Prepared (2026-12-01, the agent's part only; the user's steps above are
not done, so the box stays open): `site/challenge-api/scripts/smoke.ts`
and `just challenge-smoke [--api <origin>] [--pace <ms>]`, against
`https://api.shapelogic.xyz` by default: health (`ok`, `tokens` true),
each of the three leaderboards (its challenge, the registry's puzzle
version, ten rows at most, the total) with CORS for
`https://shapelogic.xyz`, `/v1/leaderboard/all` (the three boards in
order, each as its own read gives it, no test challenge), `?limit=7`
(422 `bad_request`), the test challenge's leaderboard (404
`unknown_challenge`), a preflight from the site (204, its origin, GET,
POST and PATCH) and from `https://example.com` (403 `origin`, no CORS
header), a read from there (no CORS header), a record from there (403
`origin`), and four records sent as the page sends them, each refused
before anything is stored and none of a kind kept under `rejected/`: the
test challenge's 6-move solve (422 `unknown_challenge`; over its record
limit too, so a Worker that allowed the test challenge would still store
nothing), `test/cpu/cases.ts`'s `overLimit(MAX_LOG)` on Board 1 (422
`over_limit`: the worst refused record, for the dashboard's CPU), a
record of another puzzle version whose path is over the limit as well
(422 `unknown_puzzle`), and a body of 128 KB and one byte (413
`too_large`); no `Set-Cookie` on any of the 15 replies. No start token,
no name. One request at a time, 1.5 s apart (at most 7 in any 10 s
against the zone rule's 10; 4 of the Worker's 10 writes a minute, so two
runs a minute stay under it); a 201 is reported with the row's id, and a
429 without a reason is named as the zone rule's. Exits 1 on any failed
check. Run against a local `wrangler dev --local` on port 4795 with
production's settings (a scratch `--persist-to` with the three
migrations applied, an env file in the session's scratch folder with
only `TOKEN_SECRET`: no test challenge, no local origins; no `.dev.vars`
made): 15 requests, every check passed, 21 s; then the local D1 had 0
rows in `solves` and in `rejected`, and the local R2 had never been
written (no object table). Seen failing: with `withCors` setting a
cookie and `Access-Control-Allow-Origin: *` (18 checks failed: a cookie
on every reply, a CORS header for `https://example.com` on the preflight,
the read and the write; reverted, `git diff` of `src/` empty); with the
test challenge allowed and a secret too short to use (7 failed: `tokens`
false, the test challenge in `/all` and its leaderboard served, every
record answered 503 `not_configured`); with only the test challenge
allowed (3 failed; its record answered `over_limit`, and D1 and R2 still
empty after). The go-live commands checked with `npx wrangler <cmd>
--help` in this folder (wrangler 4.165.0): `d1 migrations apply`,
`secret put`, `deploy`, `r2 bucket lifecycle add` and `login` take the
syntax the block had, so no command changed; the block now says where to
run them (the worktree's folder, after `npm ci`), adds the dry run and
the smoke test, and says what `secret put` does before the first deploy
and that two commands ask to confirm (read in wrangler's code: no
Worker, a piped value, so it creates an empty one; `deploy` keeps
secrets); README.md's "Go live" the same, without the worktree's path
(it outlives the branch). `wrangler.jsonc` against stage 0's Done line:
D1 `database_name` `shapelogic-challenge`, `database_id`
`9813cf70-9b9c-458b-85ac-bdf46161e861`, binding `DB`; R2 `bucket_name`
`shapelogic-challenge`, binding `RECORDS` (wrangler's suggested
`shapelogic_challenge` was only a suggestion; the code reads `env.DB`
and `env.RECORDS`): all match. `npx wrangler deploy --dry-run --outdir
<scratch>` builds (100.4 KiB, 20.8 KiB gzipped; the bindings listed as
above) with no account call (wrangler's code skips its login for a dry
run, and it ran with no Cloudflare token in the environment and every
HTTP request sent to a proxy that does not exist). Checks: `just
challenge-api-test` passes, `just app-check` passes, `python3
tests/docs/test_architecture_map.py` at 500 prose lines (a map line
only); docs/TEST-SUITES.md has the smoke test's row. Nothing was run
against the Cloudflare account and no request went to
`api.shapelogic.xyz`.

Live (2026-12-01, the user): the three migrations applied, `TOKEN_SECRET`
put (wrangler made the empty Worker to hold it), `wrangler deploy` (the
bindings as in the dry run; custom domain `api.shapelogic.xyz`), the
`rejected-30d` lifecycle rule added, and `just challenge-smoke` against
`https://api.shapelogic.xyz`: 15 requests in 22.6 s, every check passed.
A Workers Builds API token (`shapelogic-challenge Workers Builds`) made.
Still open: the zone's rate limiting rule, the merge to main, connecting
Workers Builds after it, and the CPU and 1102 checks after the first
real solves.

Done (2026-12-05, recorded when the plans were sorted): the challenge is
live. The API went live on 2026-12-01 (above); the branch is merged to
main (`feature/challenge` has no commit main lacks, stage 11's 47d99fa
included); the pages shipped with v2.2 (tagged 2026-12-02): RELEASE_NOTES.md's
v2.2 "What's new" opens with "The 8 Heart challenge" linking
`https://shapelogic.xyz/challenge/`, the landing page
(`site/src/pages/index.astro`) has the challenge's card ("Take the
challenge") and the v2.2 news post, and `site/src/pages/challenge/` holds
the section and its leaderboard. Not shown by the repository, so left to
the user to confirm in the Cloudflare dashboard: the zone's rate limiting
rule, Workers Builds connected to main, and the CPU and 1102 checks after
the first real solves.

**Commit message.** `Challenge 8: live API settings and the smoke test`

## Stage 9: research export, records, guide, release notes

**Model:** Opus 5.5 High.

**Work.**
- `site/challenge-api/scripts/export.ts` (`just challenge-export
  [challenge]`): reads the index with `wrangler d1 execute --remote
  --json`, fetches each record through the public `GET /v1/solves/:id`
  (no keys needed), writes `export/<challenge>/<puzzle>/solves.jsonl`
  (each record with its counted path and per-move times) and `summary.csv`
  (id, moves, actions, duration, timed, date, app), hidden names blanked.
  A cell of `summary.csv` that begins with `=`, `+`, `-` or `@` (a name
  may begin with `-`, and `app` matches `[0-9A-Za-z.+-]{1,64}`, so `+1+1`
  or `-2-3` would read as a formula) is quoted and prefixed with `'`, so
  a spreadsheet never takes it for a formula (the Checkpoint's review).
  The README says what each field is and the license (question 6).
- `docs/ARCHITECTURE.md` map lines checked; `docs/TEST-SUITES.md` rows for
  `just challenge-build`, `challenge-e2e`, `challenge-api-test`,
  `challenge-smoke` and the added engine and unit time; `tests/gate.sh`
  a `challenge` group (not default, like `e2e` and `site`).
- `site/README.md`: the challenge page's build and the API's deploy.
  `site/src/content/docs/docs/demo-app.md` (or a new short guide page
  "Challenge") linking `/challenge/`.
- `RELEASE_NOTES.md` and the next `release/notes/vX.Y.md`: a "What's new"
  line ("**The 8 Heart challenge.** …"), and the landing page's news post,
  in the release-notes flow the user keeps; the challenge is website-only,
  so it rides with the next app release's notes.

**Tests.** `just site-build`, `just app-check`, `just app-test`, the
challenge specs once, `just challenge-api-test`.

Done (2026-12-01, before stage 8, so nothing ran against the live API or
D1): `site/challenge-api/scripts/export.ts` (`just challenge-export
[challenge…] [--local [--persist-to <state>]] [--api <origin>] [--out
<folder>] [--pace <ms>]`): the index by `wrangler d1 execute --remote
--json` (or `--local`, a local D1, the only way to export the test
challenge, and then `just challenge-api-dev`'s API on 8787 or `--api`),
each record through the public `GET /v1/solves/:id`, one at a time 1.5 s
apart on the live API (the zone's rule lets 10 through in 10 s) with a 429
waited out (`Retry-After`, else 10 s, six tries); written to
`export/<challenge>/<puzzle>/` in this folder (git-ignored, and left to
Prettier) whole or not at all. What it writes is `scripts/export-data.ts`
(no Node import, so tested inside workerd): `indexSql` (the leaderboard's
order, ids checked before they reach the SQL), `indexRowsOf` (wrangler's
JSON, field by field), `timedPathOf` (the counted path and, for each
move, the time of the last action that put it in place: made, merged
into, or redone; checked equal to `pathOf`'s path, so it cannot drift
from game.ts's counting), `exportLine` (a `solves.jsonl` line: id,
challenge, puzzle, rank, name blank when hidden, moves, actions,
durationMs, timed, created, date, app, format, version, `path`, `pathT`,
`log`, `t`; a record that disagrees with its row, its path's length and
`path_hash` included, is refused and named, and the script exits 1),
`csvCell` and `summaryCsv` (`rank,id,name,moves,actions,duration_ms,
timed,date,app`, CRLF, RFC 4180 quoting; a cell beginning with `=`, `+`,
`-`, `@`, and also a tab or a carriage return as OWASP lists them, quoted
and prefixed with `'`). Decisions: the name is in `summary.csv` (the rule
on names beginning with `-` implies it), as shown, and not under CC0;
a record already exported is not fetched again (records never change),
so a second run reads only new solves; `--persist-to` without `--local`
and the test challenge without it are refused before wrangler runs.
README.md's "Research export" says what each field is and the license
(CC0 for moves and times, question 6's default; names apart). Decision
0052 amended ("The published data"). `tests/gate.sh`: a `challenge` group
(`just challenge-api-test`, `just challenge-e2e`), off unless named.
`docs/TEST-SUITES.md`: stage 9's counts, the gate's group (26 s); the
rows for `challenge-build`, `challenge-e2e` and `challenge-api-test` were
there, and `challenge-smoke` gets its row with stage 8, which writes it.
`site/README.md`: the challenge page's build (committed, `just
challenge-build`) and the API's own Workers Builds project and its order
of deploys. A guide page, `site/src/content/docs/docs/challenge.md` ("8
Heart Challenge", in the sidebar after Demo App): the puzzle, the user's
wording, the credit, the play page's buttons, how moves count, the
leaderboards and replays, the desktop app, what is published; the link
check excludes `/challenge/#privacy` too. ARCHITECTURE.md: the layout
row of `site/challenge-api/` extended (no new prose line; 500). Tests:
`site/challenge-api/test/export.test.ts` (15: the query and its ids, the
rows, times of made, merged, zero-merged, undone, redone and restarted
moves, 50 random logs equal to `pathOf`'s with times never going back,
the line, the hidden name, eight disagreements, the CSV's formula cells
and quoting); `web/tests/challenge/export.spec.ts` (2: the script run
against the specs' own `wrangler dev --local`, its D1 read with
`--persist-to` while it serves: the seeded solves in their order with
paths, times, the hidden name blank, the CSV's lines, a second run
fetching nothing it has; the refusals); `site/tests/challenge.test.mjs`
(1: the guide page's links, wording and sidebar entry). Seen failing:
the unit tests on six rules broken one at a time (no formula prefix,
Redo's time, the hidden name kept, the order without `created`, a
merge's time, no hash check); the spec with the hidden name kept; the
site test without the page. Run against a local seeded API besides: a
scratch state migrated and seeded with `web/tools/challenge-seed.ts`,
`wrangler dev --local` on 4793, then a solve posted with a merge, Undo
and Redo, app `+1+1`, named `-2-3`: `just challenge-export test-nested
heart8-b1 heart8-b2 heart8-b3 --local --persist-to … --api … --out …`
wrote the four solves (0.7 s), `"'-2-3"` and `"'+1+1"` in the CSV,
`pathT` with the Redo's time, the three boards "no solves"; a second
run fetched only the new one. Checks: `just challenge-api-test` 88
passed, 5 s; `just challenge-e2e` 19 passed, 19 s (five runs); `just
app-check` passes (19 s); `just app-test` 1010 passed, 50 s; `just
site-build` builds with the link check and its tests pass but the
demo's (stale since before this branch; 7 s); `GATE_OUT=<scratch> just
gate challenge` 2 of 2 (26 s); `python3
tests/docs/test_architecture_map.py` at 500. Not run: the export against
the live API and D1 (stage 8 is not done; the first live run is the
user's, `just challenge-export`), and its 429 wait (the local limiter is
120 a minute). `RELEASE_NOTES.md` has no unreleased section (v2.1 is its
newest), so nothing was added there; for the next release's notes and
news post:

What's new line (`RELEASE_NOTES.md` and `release/notes/vX.Y.md`):

> - **The 8 Heart challenge.** The website has a new [challenge](https://shapelogic.xyz/challenge/): the three boards of Minoru Abe's 8 Heart, a nested sliding puzzle, to play in your browser with nothing to install. People have solved these boards by hand; no computer has found an optimal solution with a breadth-first search. Moves are counted as the Solver counts them, and each board has a leaderboard of the fewest moves: every solve of up to 1,000 moves is recorded, and any solve on a leaderboard can be replayed move by move or downloaded as a `.slmoves` file to watch in the Play tab. Read the [guide page](https://shapelogic.xyz/docs/challenge/).

The news post's paragraph (an item of the post's list, `site/src/pages/index.astro`):

> `<li><strong>The 8 Heart challenge.</strong> Three sliding block puzzles by Minoru Abe to play in your browser, each with a leaderboard of the fewest moves. People have solved these boards by hand; no computer has found an optimal solution with a breadth-first search. How few moves does each one take? <a href="/challenge/">Take the challenge</a>.</li>`

Differs from the stage: the export reads `--local` too (stage 8 is not
done); `export-data.ts` beside the script; the name column and `rank`
in `summary.csv`; a tab and a carriage return also treated as formula
starts; no new decision record (0052 amended); the release text here,
not in `release/notes/` (git-ignored, in the repo base).

**Commit message.** `Challenge 9: research export, docs and release notes`

## Stage 10: staging

**Model:** Opus 5.5 High. Asked for by the user on 2026-12-01, after
stage 8's deploy: a way to try changes on Cloudflare without touching the
production database.

**Work.**
- `env.staging` in `site/challenge-api/wrangler.jsonc`: Worker
  `shapelogic-challenge-staging` on `api-staging.shapelogic.xyz`, its own
  D1 (`shapelogic-challenge-staging`), R2 bucket of that name and
  rate-limit namespaces (2001-2003), the same caps; `ALLOW_PREVIEW_ORIGIN`
  and `ALLOW_LOCAL_ORIGIN` set. Deployed by hand (`--env staging`);
  Workers Builds deploys only production.
- `originAllowed` (`src/index.ts`): with `ALLOW_PREVIEW_ORIGIN=1`, the
  site's preview copies, `https://<version or
  branch>-shapelogic.<account>.workers.dev`, may call the API.
- The page, its replays and `boards.js` pick the API by their host
  (`apiOriginFor` in `web/src/challenge/api.ts`, called with the page's host):
  `*.workers.dev` → staging, else production. The play page is built in
  advance (committed under `site/public/challenge/play/`; the site's build
  is `astro build` only), so this is decided at run time, not by a build
  variable. A site build names both origins (`__SL_CHALLENGE_API_STAGING__`
  in `challenge.vite.config.ts`) and both are in the CSP of the play page
  and of `/challenge/` and `/challenge/leaderboard/`; a test build, or one
  given `SL_CHALLENGE_API`, has only its one API.
- README.md's "Staging": the setup commands and how to try a change.

**The user's part.** In `site/challenge-api`, after `npm ci`:

```bash
npx wrangler d1 create shapelogic-challenge-staging     # done 2026-12-01: database_id a44c4cd2-… in env.staging
npx wrangler r2 bucket create shapelogic-challenge-staging
npx wrangler d1 migrations apply shapelogic-challenge-staging --env staging --remote   # asks to confirm
openssl rand -base64 32 | npx wrangler secret put TOKEN_SECRET --env staging
npx wrangler deploy --env staging
npx wrangler r2 bucket lifecycle add shapelogic-challenge-staging rejected-30d rejected/ --expire-days 30
cd ../.. && just challenge-smoke --api https://api-staging.shapelogic.xyz
```

Done (2026-12-01, the code; the user's part above not yet run, so
`database_id` was `STAGING_D1_ID` until the user made the database the
same day: `a44c4cd2-cf2f-4b49-ad06-23fe98b1e0ff`, put in `env.staging` by
hand after wrangler's own edit, which added it at the top level and
reformatted the file, was undone): as listed. `npx wrangler deploy
--dry-run` builds both, the top level with production's bindings
unchanged and `--env staging` with staging's (D1 and R2
`shapelogic-challenge-staging`, `ALLOW_PREVIEW_ORIGIN` and
`ALLOW_LOCAL_ORIGIN` `1`). The play page rebuilt (`just challenge-build`):
its CSP and `boards.js`'s shared chunk name both origins (the site test
now reads the chunks `boards.js` imports). Tests: `originAllowed` with
preview origins, allowed only with the flag, and look-alikes refused (`http:`,
no prefix, another Worker's name, a longer host, a port, a path);
`apiOriginFor` (staging on `*.workers.dev`, production elsewhere, the one
API of a build without staging); the CSP test of the built page. `just
challenge-api-test` (89), `just app-check`, the challenge unit tests (269),
`just challenge-e2e` (19, 19.5 s), the site's `tests/challenge.test.mjs`
after `astro build` (9), the spelling test and the architecture map test
pass.

Live (2026-12-01, the user): the D1 database (wrangler's offer to add the
binding put it at the top level and reformatted the file: undone, the id
put in `env.staging`; README.md now says to answer no), the R2 bucket, the
three migrations, `TOKEN_SECRET`, `wrangler deploy --env staging`, the
lifecycle rule; `just challenge-smoke --api
https://api-staging.shapelogic.xyz` failed 2 checks on the first run (two
1101 pages right after the first deploy, read as the empty Worker `secret
put` made still answering in some locations; README.md's note) and passed
every check a few minutes later (15 requests, 22.4 s). The smoke test now
names a Cloudflare error page by its title and code. With `env.staging` in
the file a bare `wrangler deploy` warns, so production's deploy command is
`npx wrangler deploy --env=""` (README.md, stage 8's Builds settings).

**Commit message.** `Challenge 10: staging, a second API for the site's preview copies`

## Stage 11: the puzzle's pictures and the goal beside the board

**Model:** Opus 5.5 High. Asked for by the user on 2026-12-01: the user
put pictures on every piece of `tmp/Abe.1 to 8 Heart.xmpuzzle`, a floor
picture on its tray and a tray border two cells thick whose top rim
carries the puzzle's logo; the website's game is to wear them.

**Work.**
- The rules and the puzzle version stay as they are: the challenges'
  `heart8-v1-0ee0214ab0b291e5`, the rules snapshot, the shipped
  `heart8-v1.xmpuzzle` and everything the API Worker bundles, so the
  deployed Workers and their leaderboards need nothing. The pictures are a
  look, a presentation layer the rules never read.
- `web/tools/challenge-look.ts` (`just challenge-look <file> <name>`;
  `--check`): from the user's file, through the release engine as the app
  reads it (ShapeImage, TrayBorder, `shape.imageData`), the pictures as
  WebP sized for the web in `site/public/challenge/puzzles/<name>/`, and
  `web/src/challenge/looks/<name>.json` (the source's SHA-256, each
  file's, its fit, box and turn; the border's corners, material, color and
  thickness); a stack of pictures drawn into one as the app's
  `stackPicture` does. It refuses a file whose problems are not the
  version's games.
- The play page and its replays: the pieces, the floor and the border
  with their pictures (the board's own drawing, `play/board.ts`); no goal
  outlines or tint, no names, no lines between the floor's cells (the
  user's later request of the same day, also on the goal's board, the
  replays and the `/challenge/` goal pictures), no Carry button. Show goal: the finished
  tray as a second, still board beside the playable one, a third of the
  width with a gap; under it on a phone held upright.
- `/challenge/`: the three cards' goal pictures are that board, taken
  from the built page (`web/tools/challenge-goals.ts`, `just
  challenge-goals`).

**Tests.** `web/tests/unit/challenge/look.test.ts`; the play specs
without Carry and `web/tests/challenge/look.spec.ts`;
`site/tests/challenge.test.mjs`.

Done (2026-12-01): the source is the user's file as the orchestrator
last sent it (the pictures halved, then JPEG at quality 85: 2.0 MB,
SHA-256 `f706713f…`, recorded in the manifest; earlier copies of 43 and
9.3 MB were used and replaced as they came). **The games are unchanged**:
the file cleaned as `challenge-puzzle.ts` cleans (Board 1's paused solve
aborted) and opened again, then the rules snapshot built from it by
`challenge-snapshot.ts`'s `buildSnapshot`: its three problems equal the
shipped snapshot's field for field (uids, pieces in order, colors, floor,
goals), for each of the three copies of the file; the look tool makes the
same check before it writes. `git diff --stat` shows nothing under
`web/src/challenge/puzzles/`, `rules/`, `site/challenge-api/` (beyond
stage 10's notes already in the tree) nor in `challenges.ts`, and
`site/public/challenge/puzzles/heart8-v1.xmpuzzle` is unchanged.
`web/src/challenge/look.ts` (the format, `LOOKS`, `lookOf`, `lookFiles`;
platform-free) and `looks/heart8-v1.json`; `host.ts` turns it into the
board (`boardPicture`, `boardBorder`, `boardModel(problem, look)`, and
`goalBoard`, every piece on its goal, copies in order, as the old
`goal-picture.ts` placed them). Each picture is named by its URL (the
CSP's `img-src 'self'`; nothing else of the CSP changed), so a picture
still loading shows the piece's color, as the app's does. 21 pictures,
510,506 bytes (budget 700,000, `LOOK_BUDGET`): the blocks 512 x 512 (12 to
36 KB), the Heart 768 x 384 (13 KB), the pieces 384 x 384 (6 to 28 KB),
the floor 608 x 456 (3 KB), the border 1568 x 1232 (76 KB); at most 96 px a
cell (48 CSS px at 2x; 40 for the floor, 56 for the border), never more
than the source has: the blocks get their own 85 px a cell, the Heart 64,
the border's logo 55; on a 1400 x 900 window the board draws 26 to 31 CSS
px a cell, so the halved pictures are enough. With the scripts and the
sheet the play page loads about 0.62 MB (the test's budget 1.5 MB). The
tool's output is byte for byte the same on a second run. **Carry**:
the toggle only made `reach` give the groups the other way round
(`carryFirst`), which is what the board does itself while Shift is held;
both at once canceled. Without it the rules' groups and stops are the
same, so what is legal and how a move is logged (`moveAction`, the
record, `verify`, replays, the parity test) do not change; only a touch
screen loses the carry-first order (a block and its piece moved together
where the block could go alone: two moves there instead of one). Shift
still works; it had no key of its own. The PlayBoard gained
`PlayBoardOptions` (`cellMin`, so a tray with a thick border fits a phone
held upright at 10 px a cell, and the goal's board at 4; `ids`, a prefix
for its drawing's ids, so two boards share a page: the goal's is `chg-`);
`grid`, false to leave out the lines between the floor's cells, which the
page's boards, its goal's board and its replays all pass, so the
`/challenge/` pictures taken from it have none either; the floor's own
edge, the foot of its walls, stays); the defaults are the app's (14, '',
true), so the app draws as before. The
goal's board is a second PlayBoard whose host gives no reach, in
`#chGoalFrame` beside `#chFrame` in `.ch-boards` (flex 2 : 1, 24 px gap);
Show goal is `aria-expanded`, its label Show goal / Hide goal. Phone held
upright: the goal under the board, about half its width (40vw high);
held sideways, beside it as on a desktop. The Vite dev and preview servers
serve `site/public/challenge/puzzles/` at `/challenge/puzzles/`, as the
site does, so the specs and the goals tool see the pictures.
`/challenge/`: `<img class="ch-goal">` of
`/challenge/puzzles/heart8-v1/goals/heart8-b{1,2,3}.webp` (800 x 630, 43
KB each, transparent round the tray, the light theme's drawing; listed in
`web/src/challenge/goals.json` with the look's SHA-256 they were drawn
in); `web/src/challenge/goal-picture.ts` and its tests removed. The guide's
challenge page says Shift and the new Show goal. Tests:
`web/tests/unit/challenge/look.test.ts` (5: every manifest in `LOOKS`, a
registered version, every piece's shape named as the rules name it, the
files against the manifest and the budget, the page within 1.5 MB, the
goal pictures of the current look; seen failing with a picture changed by
a byte; what `host.ts` draws needs the DOM's types, so the spec checks
it); `look.spec.ts` (4: the 22 pictures loaded with no failed request, the
border's picture and the logo's two-cell rim, the floor's picture, no
names, goals, cell lines or Carry; Show goal at 0.28 to 0.38 of the width with a gap
of 16 px or more, no cell lines, its 22 pictures loaded, the board beside it still
playing, Hide goal back to the full width; a phone held upright, the goal
under the board; with the goal shown, the test challenge solved with a
Shift carry and recorded by the specs' API, its first move two movers);
`play.spec.ts`'s Carry spec now solves with touch and checks there is no
Carry button; the leaderboard spec's replay draws no cell lines;
`site/tests/challenge.test.mjs` (the goal pictures, the
look's files and budget, the CSP). Checks: listed in the report of the
stage (`just app-check`, the challenge unit tests and the spelling test,
`just challenge-api-test`, `just challenge-e2e` 23 in about 20 s, the
site's challenge test after `npm run build`, the map test, `just
app-test` 1015, and the app's play-board specs `play.e2e.ts`,
`piece-images.e2e.ts`, `keymap.e2e.ts`, `tray-border.e2e.ts`, 14).
Screenshots of the play page at 1400 x 900 and 390 x 844, light and dark,
the goal shown and hidden, and of `/challenge/`, looked at. Differs from
the stage as asked: the goal pictures are taken from the page, not drawn
by the site's build; the source file is not committed (`tmp/`).

Then, asked by the user the same day: Restart always begins a new game
(`page.ts`'s `restart`: a fresh progress, the pieces at the start, the
timer back at 0:00 until the first move), not only after a solve or once a
game can no longer be recorded; the page no longer sends the record's
in-game restart (`'0'`, which the format and `verify` still take). Restart
is enabled once the game has begun. The confirm text, the button's title,
/challenge/'s how-to and privacy lines and the guide say so (a record now
holds moves and undos). `play.spec.ts` checks the timer at 0:00 after
Restart, still 0:00 1.5 s later and after a reload, and running again
after the first move. Checks: `just app-check`, the challenge unit tests
(272), `just challenge-e2e` (23), the site's challenge test (10) pass.

Then, asked by the user the same day, the page's layout. **Header**: the
line "All challenges", the board's title and the credit centered on the
page as one line, twice its size (40 px title, 28 px link and credit;
wrapped, still centered, where it does not fit). The site's `/challenge/`
and `/challenge/leaderboard/` have a banner, breadcrumb and title of their
own, not this line, so they are unchanged there. **Buttons**: as in the
app's Play, a side panel at the board's top right inside the board's frame
(`room.ts` takes its width from the board's room; the two are centered
together, the board at the top of its room, level with the buttons):
Moves, Undo, Redo, Restart, Show goal, one column, each 132 px wide (the
counter a readout in the same width). Show goal on: the side takes a third
of the width, the buttons in columns of three filled top to bottom and
added to the right (`grid-auto-flow: column`, three rows: a sixth button
would go under Hide goal, a seventh start a third column; nothing is
wired to five), and the goal's board under them, sized to the room left
there; the board drawn again after the side changed width, since the
frame's size, which its ResizeObserver follows, stays the same. The line
past the record limit, Solved and Your solve sit under the buttons, never
widening the side (`contain: inline-size`); a replay's Solved goes over its
board as before (`replay.ts` moves the line there, hides the side, and
gives its board the room its transport leaves). **A phone**
(`web/src/challenge/layout.ts`, `PageLayout`, moving the parts, not
copying them, so the page's order is the order seen): the page is the
screen (`100dvh`, the safe areas' insets), no header, no notes on it.
Held upright, or any window held so no wider than 640 px: the move
counter left and a Menu button right above the board at the full width,
and "Goal" with the goal's board under it, always shown, in the room left
(the board's frame as high as the board at that width, from its drawing's
proportion measured into `--ch-aspect`, at most 66 % of the height): all of
it in the screen at 390 x 844 and at 375 x 667. Held sideways (a coarse
pointer, landscape, at most 640 px high: every phone, no tablet, no
desktop): the board as high as the screen, the counter and Menu as dark
translucent pills on the tray's top rim, as far in as the floor (above the
tray, or over its top, for a tray with no thick border; the counter lets a
drag through), and the goal's board with its label in the width left
beside the board (16 px gap) when that draws it at 8 px a cell or more
(the board's columns, 28 for 8 Heart, times 8: so at 844 x 390 and 852 x
393, 334 and 340 px), else in the menu (at 667 x 375 the width left is
176 px: the goal goes in the menu; a phone whose browser bars leave less
height has more width left, e.g. 667 x 320 leaves 246 px). The menu, a
modal `<dialog>` (Close, Escape or a tap on the backdrop close it; the
focus goes in and back to Menu): the board's title, Undo, Redo, Restart
(its confirm opens over the menu), the goal held sideways when it is not
beside the board, the link to all the challenges, How to play (closed) and
the line on what is recorded; held upright a sheet at the foot of the
screen with full-width buttons. The line past the limit, Solved and Your
solve go over the foot of a phone's screen. Turning the phone lays the
page out again and keeps the game. **No clock**: the game is timed as
before (the record's times, `durationMs`, the start token; nothing in the
record or the API changed) but the page shows no timer and its interval
is gone; Solved and the live region say "Solved in N moves"; the
congratulations dialog says "Solve time: 1:23" (`#chDoneTime`, a solve past
the limit too). Restart's confirm text and title, the how-to,
`/challenge/`'s how-to and the guide say so. **Leaderboards**: no time
column (rank, name, moves, date, replay; no untimed styling, the leaderboard
page's note on it gone) and no time in a replay's header; the API, the
database, the record and the research export keep the time. **`/challenge/`**:
the research paragraph under the three cards; no "The boards" heading or
its line; the cards titled "Board 1 Goal" and so on (the buttons stay
"Play Board 1": they name the board, not its goal); no download link on
the cards; a "Download the puzzle" section in the credit's box style
between "The puzzle" and "What is recorded and published", the link
(`heart8-v1.xmpuzzle`, unchanged, with `download`) then what it is. Tests:
`look.spec.ts` (the header centered on one line at 40 px; the five in one
column right of the board, level with its top; with the goal shown the
two columns, the side a third of the width, the goal's board under the
buttons in the side, two buttons added for the test landing under Hide
goal and at the top of a third column, the computed grid a column flow of
three rows; Hide goal back to one column); the new `phone.spec.ts` (6:
held upright, sideways, sideways on a small phone, a touch drag, Undo,
Redo and Restart from the menu held either way, turning the phone);
`play.spec.ts` (no clock, the game's begin time kept from its first move
and back to none after Restart, its first time 0 ms, the dialog's solve
time); `submit.spec.ts` (the solve time, a solve past the limit too);
`leaderboard.spec.ts` (the columns, no time in the replay's header);
`site/tests/challenge.test.mjs` (the download once, in its section; the
card titles; the research line under the cards). Checks: `just
app-check`; the challenge unit tests and the spelling test (274); `just
challenge-e2e` (29); `just challenge-look --check`; the site's build and
its challenge test (10); the map test. No shared renderer code changed.
Screenshots of the play page at 1400 x 900, 390 x 844, 375 x 667, 844 x
390, 852 x 393 and 667 x 375, light and dark, the goal or menu shown and
not; the solved, past-the-limit and replay states; and `/challenge/` at
1400 x 900 and 390 x 844, looked at.

**Commit message.** `Challenge 11: the puzzle's pictures, its tray border and the goal beside the board`

## Setup (the user's part, in one place)

| Step | Who | When |
|---|---|---|
| Account, `wrangler login`, R2 on, bucket, D1 database, `database_id` to the plan | the user | done 2026-12-01 |
| Domain choice (`api.shapelogic.xyz`), zone on Cloudflare | the user | done 2026-12-01 |
| Migrations, `TOKEN_SECRET`, first deploy, lifecycle rule, Workers Builds project, the zone's rate limiting rule, the CPU check (no 1102) | the user | stage 8 |
| Staging's D1 and R2, its `database_id` in `wrangler.jsonc`, migrations, `TOKEN_SECRET`, deploy, lifecycle rule, smoke test | the user | stage 10 |
| Name moderation (`just challenge-hide <id>`), research export | the user, as needed | after go-live |
| Code, schema, scripts, tests, local dev, the smoke test | the stages | 1 to 9 |

## Risks and limits

- **Free-tier ceilings.** 100,000 Worker requests a day is far above a
  niche puzzle's traffic, but each leaderboard view is a request, and one
  address in a loop is not traffic: `GET /v1/leaderboard/all` gives
  `/challenge/` all three leaderboards and the visitor's ranks in one
  call, and the zone's rate limiting rule (stage 8) holds one address
  under 86,400 a day (the Checkpoint's fixes). Many addresses are not
  held. D1 writes are eleven rows a solve (the row, its indexes and the
  counts); reads are a few rows a version of a leaderboard, not a count
  (decision 0052). Since 2026-09-01, D1 on the free plan refuses queries
  past the daily row limits instead of billing.
- **Verification CPU.** 10 ms a request on the free plan. The port's
  replay is a small flood per move on a packed board; stages 2 and 5
  measure it. Only solves of 1000 moves or fewer are checked move by move
  (stage 2's target, 5 ms per 5,000 moves, makes that about 1 ms). What
  is left is building the path from the log, hashing and storing. Stage 5
  measured it in workerd: a 20,000-entry log did not fit (17 ms from cold
  on the user's machine alone), so the log limit is 4000, the record is
  not gzipped and the isolate is warmed up at its start; the worst record
  then takes about 3 ms from cold here, 6 to 9 ms expected on Cloudflare's
  servers (decision 0052). The live number is checked at go-live; if it
  does not fit, lower the log limit again (2000), not the plan.
- **Drift between the port and the engine.** A rule change in core
  (sliding play) must be followed by the parity test; it runs in `just
  app-test`, so it fails the next front-end run. Refused records kept 30
  days show a drift in production.
- **Spam.** Each row is a distinct legal path, so the realistic attack
  is a flood of long variations of one known solve, each at most 1000
  moves: rate limits, the daily cap and moderation bound it; Turnstile is
  the next step.
- **Few solves here.** A long solve on a board where most moves only
  shuffle pieces between pockets may defeat most visitors. The page stands
  without a leaderboard; question 8 offers a warm-up.
- **Data loss.** D1 and R2 are durable; `just challenge-export` is the
  backup the user can run.

## Out of scope

Accounts and logins; prizes; multiplayer or live races; challenges of
other puzzles or puzzle types (the registry allows more later); submitting
from the desktop app; keyboard-only piece moves (the dialog and the page's
controls are keyboard accessible; the board stays pointer and touch, as in
the app); translations; a public automatic data dump (the export script
only).

## Questions for the user

1. ~~Board 2 is the same as Board 1.~~ Answered 2026-12-01: the user
   corrected the file; Board 2's goal is Board 1's blocks with the pieces
   reversed (see The puzzles).
2. ~~The API's address.~~ Answered 2026-12-01: `api.shapelogic.xyz`;
   shapelogic.xyz's DNS is on Cloudflare.
3. ~~R2 and a payment method.~~ Answered 2026-12-01: R2 is on and its
   bucket made; records go in R2 as planned.
4. **Anonymous rows.** Default: a solve without a name is listed as
   "Anonymous".
5. ~~Credit and permission.~~ Answered 2026-12-01: the user gave the
   credit (in The puzzles) and with it the go-ahead to publish the design
   as an online challenge.
6. **License of the published solves.** Default CC0 for move lists and
   times (names are shown but not part of the dataset's license).
7. ~~Ranking.~~ Answered 2026-12-01: earlier solve first among equal
   moves; the user, after the review's finding 10. So: fewest moves, then
   the earlier solve, then the id; timed or untimed and the time no longer
   rank (they are still stored and shown). The default had been fewest
   moves, then timed before untimed, then time, then date.
8. **A warm-up.** Default none (the user fixed the three). A fourth,
   unranked practice board (6 Heart, from the demo) would teach nested
   moves; say if wanted.
9. ~~Saying what the solver found.~~ Answered 2026-12-01: the pages say
   no computer has found an optimal solution with a breadth-first search.
   People have solved the boards by hand, so nothing says no one has
   solved them.
