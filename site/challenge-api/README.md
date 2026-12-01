# The challenge's API

`api.shapelogic.xyz`: a Cloudflare Worker that takes the solves of the
website's challenge (`/challenge/`), verifies each one move by move, and
serves the leaderboards and the stored records. The plan is
[docs/CHALLENGE-PLAN.md](../../docs/CHALLENGE-PLAN.md); what was decided and
why is decision
[0052](../../docs/decisions/0052-challenge-solves.md). It is a Worker of its
own, apart from the site's (`site/wrangler.jsonc`), with a D1 database (the
leaderboard index) and an R2 bucket (the records).

The rules it verifies with are not here: `src/` imports the page's own
modules from `web/src/challenge/` (`solve-format.ts`, `rules/`, `names.ts`,
`challenges.ts` and the rules snapshots), so the page and the server cannot
disagree about a move.

## The API

Every reply is JSON; a refusal is `{"reason": …}` with a 4xx status. No
cookies. CORS for `https://shapelogic.xyz` only (`ALLOWED_ORIGIN`).

| Method | Path                                           | What                                                                                                                                               |
| ------ | ---------------------------------------------- | -------------------------------------------------------------------------------------------------------------------------------------------------- |
| POST   | `/v1/start`                                    | `{challenge, puzzle}` → `{token}`: the start token of a game begun now                                                                             |
| POST   | `/v1/solves`                                   | a solve record (`shapelogic-challenge-solve` 1, with `token` when the page has one) → 201 `{id, moves, durationMs, timed, rank, total, editToken}` |
| PATCH  | `/v1/solves/:id`                               | `{name, editToken}` → `{id, name}`                                                                                                                 |
| GET    | `/v1/leaderboard/:challenge?limit=10&offset=0` | `{challenge, puzzle, total, offset, limit, rows}`; a row is `{rank, id, name, moves, durationMs, timed, created}`                                  |
| GET    | `/v1/solves/:id/rank`                          | `{id, challenge, puzzle, rank, total}`                                                                                                             |
| GET    | `/v1/solves/:id`                               | the stored record, with `id`, `moves`, `durationMs`, `timed`, `created` and `name`                                                                 |
| GET    | `/v1/health`                                   | `{ok: true, tokens}` (`tokens`: a `TOKEN_SECRET` is set)                                                                                           |

What a client should know:

- **A solve's refusals** (422): `bad_record` (not a record, or past a limit;
  `detail` says what), `unknown_challenge`, `unknown_puzzle` (another version
  of the puzzle), `bad_log`, `bad_times`, `too_fast` (with `at`, the action's
  place in the log), `over_limit` (the counted path is longer than the
  challenge's record limit), `illegal_move` (with `at`, the move's place in
  the counted path, and `detail`, the rules' words), `not_solved`,
  `duplicate` (the same counted path is on the leaderboard already; `id` is
  that solve), `bad_token`, `token_time` (the solve's time is longer than
  the time since the token was given), `token_used`. On any of the three
  token refusals the page may send the record again without its token: it is
  then recorded as untimed.
- **The same solve sent twice** (a reply that never arrived) is answered 200
  with what the first was answered, when it carries the same start token.
  Without a token a second copy is a `duplicate`.
- **Other statuses**: 413 `too_large` (a body over 128 KB; a start or a name
  over 2 KB), 429 `rate_limited` (with `Retry-After`) and 429 `daily_cap`
  (500 accepted solves a day for a challenge), 403 `origin` (a write from a
  page of another origin), 403 `bad_edit_token`, `edit_token_expired`,
  `hidden`, 422 `name` (with `refused` and the `message` to show), 422
  `bad_request`, 404 `not_found` and `unknown_challenge`, 405 `method`, 503
  `not_configured` (no `TOKEN_SECRET`), 500 `internal`.
- **A name** that is blank is to be shown as "Anonymous": a solve not named
  yet, and one whose name was hidden.
- **Reads are cached for a minute**: by the Cache API, and by the browser
  (`Cache-Control: public, max-age=60`). An accepted solve and a new name
  drop the cached first pages (of 10 and of 50) and the solve's own replies
  at this location, so a page that wants to see its own solve at once asks
  with `fetch(url, { cache: 'reload' })`.
- **A body needs no `Content-Type`**: sent as `text/plain` a POST makes no
  preflight request.
- **Rate limits**, for each client address (an IPv6 address by its /64),
  counted per Cloudflare location: 10 solves and names a minute, 20 starts,
  120 reads.

## Run it locally

Nothing below reaches a Cloudflare account: `wrangler dev --local` runs the
Worker in workerd with a D1 database and an R2 bucket of its own under
`.wrangler/` (git-ignored).

```bash
just challenge-api-install      # npm ci (wrangler, workerd, Vitest)
just challenge-api-dev          # http://localhost:8787; your .dev.vars, or .dev.vars.example without one
curl -s localhost:8787/v1/health
```

`.dev.vars.example` holds the local `TOKEN_SECRET` and the two switches
production never sets: `ALLOW_TEST_CHALLENGE=1` (the specs' test challenge
`test-nested` is accepted) and `ALLOW_LOCAL_ORIGIN=1` (pages on
`http://localhost:<port>` may call the API). `just challenge-api-dev` reads
it (`--env-file`) unless you keep a `.dev.vars` of your own (git-ignored,
never committed, never written by a recipe or a test), which wrangler then
reads instead. The tests set every variable they rely on in
`vitest.config.ts`, so a `.dev.vars` changes none of their results. Delete
`.wrangler/` to start with an empty leaderboard; `just challenge-seed` puts
three solves of the test challenge on it (`web/tools/challenge-seed.ts`),
and `just challenge-dev` shows them on the site's pages
(`http://localhost:4321/challenge/leaderboard/?c=test-nested`) with their
replays.

A test that wants an API of its own (the page's specs) starts one with its
state in a scratch folder and its variables on the command line, with no
`.dev.vars`:

```bash
npx wrangler d1 migrations apply shapelogic-challenge --local --persist-to <folder>
npx wrangler dev --local --persist-to <folder> --port <port> \
  --var ALLOW_TEST_CHALLENGE:1 --var ALLOW_LOCAL_ORIGIN:1 --var TOKEN_SECRET:<16 characters or more>
```

## Tests

```bash
just challenge-api-test         # type checks, ESLint, Prettier, then the tests: about 5 s
just challenge-api-cpu          # the CPU measurement below: about 1 min
```

The tests (`test/*.test.ts`) run inside workerd (`@cloudflare/vitest-plugin`)
with the bindings of `wrangler.jsonc`, all local, emptied before each test
(`test/setup.ts`). GitHub Actions runs them in the Site workflow.

## CPU

Cloudflare's free plan gives a request 10 ms of CPU, and verifying a solve
is real work, so the limits of a record are set by what fits
(`web/src/challenge/solve-format.ts`: a log of 4000 actions, a body of 128
KB) and `npm run cpu` (`scripts/cpu.ts`) measures it again: the longest
records the format allows, sent to a measuring Worker (`test/cpu/worker.ts`)
that `wrangler dev --local` bundles and runs as it does this one. Each record
is timed in new isolates, first from cold. The numbers are this machine's:
a Cloudflare server's core is 2 to 3 times slower than a recent laptop's,
so read them against a third of the 10 ms.

Two things keep the work inside the limit, and both show in the numbers
when they are taken away:

- `src/warmup.ts` verifies a made-up game of every board when an isolate
  starts (a Worker's start has a CPU budget of its own). Without it the
  first solve an isolate meets costs about four times as much, and this
  Worker is called rarely enough that most solves are the first.
- The records are stored as they are, not gzipped (`--gzip` times what
  compressing would add).

Run it after a change to the rules, to `solve-format.ts` or to
`src/solves.ts`, and after a wrangler upgrade.

## Data

- **D1 `solves`** (`migrations/0001_solves.sql`): one row an accepted solve
  (`id`, `challenge`, `puzzle`, `moves`, `actions`, `duration_ms`, `timed`,
  `name`, `hidden`, `path_hash`, `nonce`, `app`, `format`, `created`). One
  row a counted path for a puzzle version (`path_hash`), one row a start
  token (`nonce`).
- **D1 `rejected`**: one row a refused record that was kept (below).
- **R2 `solves/<challenge>/<puzzle>/<id>.json`**: the record as it was sent
  (never its start token) with `id`, `moves`, `durationMs`, `timed` and
  `created` added. JSON text.
- **R2 `rejected/<YYYY-MM-DD>/<id>.json`**: the refusal and the record
  (`{id, created, reason, at, detail, record}`) for a record refused as
  `bad_log`, `bad_times`, `too_fast`, `illegal_move` or `not_solved`: the
  page checks all of these before it sends, so one that arrives means the
  page and the Worker disagree (or someone wrote the record by hand). At
  most 50 a day; a lifecycle rule deletes them after 30 days (go-live,
  below).

Nothing else is stored. A client's address is the rate limiters' key and
goes nowhere else; the Worker logs only the words of an error it did not
expect, and Workers Logs are off (`observability` in `wrangler.jsonc`: its
request logs would carry addresses).

## Go live (the user, once)

In this folder, logged in to the site's Cloudflare account (`npx wrangler
login`). The D1 database and the R2 bucket exist already (the plan's stage
0); the database's id is in `wrangler.jsonc`.

```bash
npx wrangler d1 migrations apply shapelogic-challenge --remote
openssl rand -base64 32 | npx wrangler secret put TOKEN_SECRET
npx wrangler deploy                                    # creates api.shapelogic.xyz
npx wrangler r2 bucket lifecycle add shapelogic-challenge rejected-30d rejected/ --expire-days 30
```

Check each command with `npx wrangler <command> --help` first: this folder
pins wrangler 4.165.0. For Workers Builds (the dashboard ▸ Workers & Pages ▸
`shapelogic-challenge` ▸ Settings ▸ Builds): root directory
`site/challenge-api`, build command `npm ci`, deploy command `npx wrangler
deploy`, watch paths `site/challenge-api/*`, `web/src/challenge/*` and
`web/src/renderer/play/*` (the Worker bundles `game.ts` and `moves-file.ts`
from there), non-production branch builds off. The site's own project
watches `site/*`: leave `site/challenge-api/*` out of its watch paths, or a
change here also rebuilds the site.

After the first deploy, look at the Worker's CPU time in the dashboard
(Metrics): the measurement above is local, and that is the number the limit
is enforced on. Check also that the very first request after a deploy
answers (no error 1102): the warm-up runs when an isolate starts, which
has a limit of its own (1 s; it takes about 50 ms locally), and the limits
page does not say outright that a start is no part of the first request's
10 ms. If it were, the fix is to take `import './warmup.ts'` out of
`src/index.ts` and lower `MAX_LOG`.

Changing `TOKEN_SECRET` later makes the start tokens of games in progress
and the edit tokens of the last day's solves invalid: those solves are
still recorded, untimed, when the page sends them again without the token.

## Moderation

```bash
just challenge-hide <solve id>          # the row shows Anonymous; its replay stays
just challenge-hide <solve id> --show   # back again
```

This runs one `UPDATE` against the live database (`wrangler d1 execute
--remote`). The leaderboards follow within a minute. A solve's id is in the
leaderboard's reply and in the replay's address.
