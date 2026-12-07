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

| Method | Path                         | What                                                                                                                                                                                                                                        |
| ------ | ---------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| POST   | `/v1/start`                  | `{challenge, puzzle}` → `{token}`: the start token of a game begun now                                                                                                                                                                      |
| POST   | `/v1/solves`                 | a solve record (`shapelogic-challenge-solve` 1, with `token` when the page has one, and its `resendKey`) → 201 `{id, moves, durationMs, timed, rank, total, editToken}`                                                                     |
| PATCH  | `/v1/solves/:id`             | `{name, editToken}` → `{id, name}`                                                                                                                                                                                                          |
| GET    | `/v1/leaderboard/all`        | `{boards}`: every challenge's first ten rows and total in one reply, each as the next line gives it. With `?mine=<solve id>,…` also `mine`: where each of those solves stands, each as `/v1/solves/:id/rank` gives it                       |
| GET    | `/v1/leaderboard/:challenge` | `{challenge, puzzle, total, offset, limit, rows}`; a row is `{rank, id, name, moves, durationMs, timed, created}`. The first ten rows (no query, or `?limit=10`), or fifty from a multiple of fifty (`?limit=50&offset=100`): no other page |
| GET    | `/v1/solves/:id/rank`        | `{id, challenge, puzzle, rank, total}`                                                                                                                                                                                                      |
| GET    | `/v1/solves/:id`             | the stored record, with `id`, `moves`, `durationMs`, `timed`, `created` and `name`                                                                                                                                                          |
| GET    | `/v1/health`                 | `{ok: true, tokens}` (`tokens`: a `TOKEN_SECRET` is set)                                                                                                                                                                                    |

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
  with what the first was answered (the same `id` and `editToken`, the rank
  as it is now), when the server can tell it is the sender's own: it
  carries the start token the row was timed with, or the **resend key** it
  was first sent with. `resendKey` is an optional field of the record: 22
  to 64 characters of base64url (16 random bytes are 22), made by the page
  for each solve and kept with it until the server has answered. The
  server stores only its SHA-256, and no stored record carries it. A copy
  of a path with neither is a `duplicate`, and is told no edit token. A
  page built before the field sends none: its untimed solves sent twice
  are duplicates, as they were.
- **The leaderboards of `/challenge/` are one request**:
  `GET /v1/leaderboard/all?mine=<id>,<id>` gives `{boards: [...], mine:
[...]}`. `boards` holds a reply of `GET /v1/leaderboard/:challenge` for
  every challenge, in the registry's order (the test challenge last, where
  the Worker allows it). `mine` is there only when asked for: up to one
  solve id a challenge (the visitor's best on each), answered `{id,
challenge, puzzle, rank, total}` for each that is a solve, in the order
  asked; ids of no solve are left out.
- **Only the pages the site shows are served**: `limit=10` with no offset
  but 0, and `limit=50` with an offset that is a multiple of 50. A page
  past the end is `rows: []` with the total. Anything else is 422
  `bad_request` (`detail` says the rule). `mine` that is not solve ids,
  each once, a challenge each at most, is 422 `bad_request` too.
- **Other statuses**: 413 `too_large` (a body over 128 KB; a start or a name
  over 2 KB), 429 `rate_limited` (with `Retry-After`) and 429 `daily_cap`
  (500 accepted solves a day for a challenge), 403 `origin` (a write from a
  page of another origin), 403 `bad_edit_token`, `edit_token_expired`,
  `hidden`, `name_changes` (a solve's name was set five times already), 422
  `name` (with `refused` and the `message` to show), 422 `bad_request`, 404
  `not_found` and `unknown_challenge`, 405 `method`, 503 `not_configured`
  (no `TOKEN_SECRET`), 500 `internal`. A 429 with no JSON and no CORS header
  is Cloudflare's own (the zone's rate limiting rule, "Go live"): to a page
  it is a request that failed, to be tried again later.
- **The order** of a leaderboard is fewest moves, then the earlier solve
  (`created`), then the id. `durationMs` and `timed` are given with each
  row and rank nothing: `timed: false` is a time the server could not
  check, for the page to show as such.
- **A name** that is blank is to be shown as "Anonymous": a solve not named
  yet, and one whose name was hidden.
- **A read may be a minute behind**: the browser keeps it that long
  (`Cache-Control: public, max-age=60`), and so does each Cloudflare
  location what it knows of the leaderboards. A solve accepted and a name
  set are seen at once at the location that took them, so a page that
  wants to see its own solve asks with `fetch(url, { cache: 'reload' })`.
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

- **D1 `solves`** (`migrations/0001_solves.sql`, `0002_boards.sql`; its
  rank index, by moves, then `created`, then `id`, is
  `0003_rank_by_date.sql`'s): one
  row an accepted solve (`id`, `challenge`, `puzzle`, `moves`, `actions`,
  `duration_ms`, `timed`, `name`, `hidden`, `path_hash`, `nonce`, `app`,
  `format`, `created`, `resend`, `renames`). One row a counted path for a
  puzzle version (`path_hash`), one row a start token (`nonce`). `resend`
  is the SHA-256 of the record's resend key (NULL without one); `renames`
  how often the name was set.
- **D1 `boards`** and **`tally`** (`migrations/0002_boards.sql`), kept by
  triggers on `solves`, so they are right whoever writes a row (the
  Worker, `just challenge-seed`, `just challenge-hide`, a hand at the
  console; only `INSERT OR REPLACE` goes round them: delete, then insert).
  `boards` has one row a leaderboard: `total`, and a `version` that is one
  more after a solve added or deleted, a name set, a name hidden or shown.
  `tally` counts a leaderboard's solves by their moves, in spans of 1, 8,
  64 and 512 moves. "What a read costs" below says what they are for.
- **D1 `rejected`**: one row a refused record that was kept (below).
- **R2 `solves/<challenge>/<puzzle>/<id>.json`**: the record as it was sent
  (never its start token or its resend key) with `id`, `moves`,
  `durationMs`, `timed` and `created` added. JSON text.
- **R2 `rejected/<YYYY-MM-DD>/<id>.json`**: the refusal and the record
  (`{id, created, reason, at, detail, record}`) for a record refused as
  `bad_log`, `bad_times`, `too_fast`, `illegal_move` or `not_solved`: the
  page checks all of these before it sends, so one that arrives means the
  page and the Worker disagree (or someone wrote the record by hand). At
  most 50 a day; a lifecycle rule deletes them after 30 days (go-live,
  below). Never a record whose counted path is over the record limit,
  whatever else is wrong with it: `verify` says `over_limit` first.

Nothing else is stored. A client's address is the rate limiters' key and
goes nowhere else; the Worker logs only the words of an error it did not
expect, and Workers Logs are off (`observability` in `wrangler.jsonc`: its
request logs would carry addresses).

## What a read costs

D1's free plan stops answering, for everyone, after 5 million rows read in
a day, and a client chooses what it reads. So no read costs rows in
proportion to what a client can vary (`src/leaderboard.ts`):

- **Only the pages the site shows exist** (above). A leaderboard of N rows
  has N/50 pages and its first ten rows, not a page for every `limit` and
  `offset`; a query for anything else is refused before D1 is asked, and a
  page past the end is answered from the total.
- **Nothing is counted.** A leaderboard's total and version are its row of
  `boards`; all leaderboards' rows are read in one query (a handful of
  rows) and kept a minute at each location.
- **A page and a rank are kept under their leaderboard's version**, in the
  Cache API, for a day. They are read from D1 again only when the version
  has changed (a solve, a name, a name hidden), once, not once a minute. A
  location that meets a newer version in D1 than the one it went on reads
  the versions again at once.
- **A rank is summed, not counted**: the solves with fewer moves come from
  `tally` (at most seven rows a span width, and one more a 512 moves), the
  ties from two ranges of the rank index (the earlier solves, and those of
  the same instant with a lesser id). What ranks a solve never
  changes, so that row is kept too.
- **New versions are bounded**: a solve is one (500 a day a challenge at
  most, each a verified solve); a name is one, and a solve's name can be
  set five times.

Measured on a leaderboard of 2000 rows (2026-12-01; `test/meter.ts` counts
D1's own `rows_read` in the tests, and `sqlite3`'s `.scanstats` agrees on
the scans):

| Read                                                                     | Before                                | Now                                                                            |
| ------------------------------------------------------------------------ | ------------------------------------- | ------------------------------------------------------------------------------ |
| the first ten rows                                                       | 2010, every minute                    | 12 (the versions, the rows, the board's row), once a version                   |
| fifty rows from 1900                                                     | 3950, every minute                    | 1951, once a version                                                           |
| a page past the end, any `limit` and `offset`                            | 4000, each its own cache entry        | 0 (refused, or answered from the total)                                        |
| a solve's rank                                                           | 2005 to 4001, mean 2974, every minute | 8 to 28, mean 20, once a version                                               |
| `/v1/leaderboard/all`                                                    | (three reads: 2010 each)              | 11 a board that has solves (its ten rows, its row of `boards`), once a version |
| any read again within the minute, or a minute later with nothing changed | 0, then all of it again               | 0, then 1 (the versions)                                                       |
| an accepted solve                                                        | 6 rows written                        | 11 rows written (the counts)                                                   |

What is left grows with the square of a leaderboard: a page's cost is its
offset, so reading every page of N rows once is N²/100 rows (2,750 at 500
rows, 41,000 at 2000), once for each new version. If leaderboards get that
long, the next step is to seek a page's first row through the tally in
place of `OFFSET`.

The tests assert the costs (`test/leaderboard.test.ts`, "what a read costs
in rows of D1"), so a query that starts counting again fails them.

## Go live (the user, once)

In this folder, with its packages installed (`npm ci`: `npx wrangler` is
then the 4.165.0 this folder pins; while the challenge's branch is not
merged, this folder in its worktree), logged in to the site's Cloudflare
account (`npx wrangler login`). The D1 database and the R2 bucket exist
already (the plan's stage 0); the database's id is in `wrangler.jsonc`.

```bash
npm ci
npx wrangler deploy --dry-run --outdir "$(mktemp -d)"  # optional: builds and lists the bindings; no account call
npx wrangler d1 migrations apply shapelogic-challenge --remote   # 0001 to 0003; again after any new migration, before the deploy; asks to confirm
openssl rand -base64 32 | npx wrangler secret put TOKEN_SECRET  # no Worker yet: wrangler makes an empty one to hold it
npx wrangler deploy --env=""                           # the Worker on api.shapelogic.xyz (the top level, not staging); the secret stays
npx wrangler r2 bucket lifecycle add shapelogic-challenge rejected-30d rejected/ --expire-days 30   # asks to confirm
just challenge-smoke                                   # from the repository's root: the live API checked, nothing stored
```

These are the syntax of wrangler 4.165.0's own `--help` (checked on
2026-12-01); after a wrangler upgrade, check them again with `npx wrangler
<command> --help`. Before the first deploy there is no Worker to hold the
secret: `secret put`, given its value through a pipe, then creates an
empty Worker of that name, which `deploy` replaces; a deploy never
deletes secrets.

`just challenge-smoke` (`scripts/smoke.ts`) asks the live API what a page
asks and what an attacker would try: health (`tokens`: the secret is
set), each leaderboard and `/v1/leaderboard/all`, a page not served
(`?limit=7`), the test challenge (not there), CORS for
`https://shapelogic.xyz` and for no other origin, four records refused
before anything is stored (none of a kind kept under `rejected/`; one is
the longest log over the record limit, the worst refused record, whose
CPU the dashboard then shows), a body over 128 KB (413), and no
`Set-Cookie` on any reply. It starts no game and sets no name. Its 15
requests go 1.5 s apart (`--pace`), well under the zone's rule and the
Worker's own limits; `--api <origin>` points it at another API, such as a
local `wrangler dev --local` without the test challenge and local origins.

For Workers Builds (the dashboard ▸ Workers & Pages ▸
`shapelogic-challenge` ▸ Settings ▸ Builds): root directory
`site/challenge-api`, build command `npm ci`, deploy command `npx wrangler
deploy`, watch paths `site/challenge-api/*`, `web/src/challenge/*` and
`web/src/renderer/play/*` (the Worker bundles `game.ts` and `moves-file.ts`
from there), non-production branch builds off. The site's own project
watches `site/*`: leave `site/challenge-api/*` out of its watch paths, or a
change here also rebuilds the site.

**A rate limiting rule in front of the Worker** (the dashboard; the free
plan has one, and this is what it is for). The Worker's own rate limiters
run inside the Worker, so a request they refuse has already been counted
against the free plan's 100,000 requests a day: a loop on `/v1/health`
from one address would use the day up in minutes, and the API would be
down for everyone until 00:00 UTC. The zone's rule stops such a client
before the Worker runs. In the dashboard: the zone `shapelogic.xyz` ▸
Security ▸ Security rules ▸ Create rule ▸ Rate limiting rules:

| Field                         | Value                                                                                               |
| ----------------------------- | --------------------------------------------------------------------------------------------------- |
| Rule name                     | `challenge-api`                                                                                     |
| Field, Operator, Value        | URI Path, starts with, `/v1/` (the expression reads `(starts_with(http.request.uri.path, "/v1/"))`) |
| With the same characteristics | IP                                                                                                  |
| When rate exceeds             | 10 requests, period 10 seconds                                                                      |
| Then take action              | Block                                                                                               |
| Duration                      | 10 seconds                                                                                          |

Then Deploy. These are the free plan's only choices where there is one
(as its documentation read on 2026-12-01: one rule; the expression may use
the path, not the hostname; counted by IP; a period of 10 seconds and a
block of 10 seconds). The rule cannot name `api.shapelogic.xyz`, so it
matches the path: the site has no page under `/v1/`. Ten requests in ten
seconds is far more than a visitor makes (`/challenge/` is one request, a
solve three or four), and holds one address under 86,400 requests a day,
short of the 100,000. If people behind one address are ever blocked (a
classroom), 20 is the next value; one address could then use the day's
requests in 14 hours. A blocked request gets Cloudflare's own 429, with no
CORS header: to the page a request that failed. After a day of traffic,
check in the dashboard that blocked requests are not in the Worker's
request count (the documentation says only that "requests that hit a
Worker" count).

After the first deploy, look at the Worker's CPU time in the dashboard
(Metrics): the measurement above is local, and that is the number the limit
is enforced on. **No request may be ended for its CPU** ("Exceeded CPU
Limit", error 1102, in the Worker's Metrics and its errors): besides the
solve it loses, look there again after the first real solves. The rules
are safe against a request cut off mid-way (their scratch is marked with
stamps no later call uses), but whether an isolate lives on after such an
end is Cloudflare's to say, and a 1102 is the sign that `MAX_LOG` must come
down. Check also that the very first request after a deploy answers (no
error 1102): the warm-up runs when an isolate starts, which has a limit of
its own (1 s; it takes about 50 ms locally), and the limits page does not
say outright that a start is no part of the first request's 10 ms. If it
were, the fix is to take `import './warmup.ts'` out of `src/index.ts` and
lower `MAX_LOG`.

Changing `TOKEN_SECRET` later makes the start tokens of games in progress
and the edit tokens of the last day's solves invalid: those solves are
still recorded, untimed, when the page sends them again without the token.

## Staging

A second copy of the Worker, `shapelogic-challenge-staging` on
`https://api-staging.shapelogic.xyz` (`env.staging` in `wrangler.jsonc`),
with its own D1 (`shapelogic-challenge-staging`), R2 bucket of the same name
and rate-limit counters, so nothing tried there reaches the leaderboards.
It differs from production only in whom it lets call it: the site's
preview copies (`ALLOW_PREVIEW_ORIGIN`: `https://<version or
branch>-shapelogic.<account>.workers.dev`) and local pages
(`ALLOW_LOCAL_ORIGIN`). The page and the leaderboards choose it by their
own host (`apiOriginFor` in `web/src/challenge/api.ts`): on `*.workers.dev`
they call staging, everywhere else `api.shapelogic.xyz`; both origins are in
their CSP. So a branch pushed to GitHub gets a preview of the site from the
site's Workers Builds whose challenge records to staging.

Set it up once, in this folder after `npm ci` (the user). The D1 database
is made (2026-12-01; its `database_id` is in `env.staging`). Should it be
made again, answer `d1 create`'s questions no: adding the binding for you
puts it at the top level, under production (and reformats the file), and
the remote resource for local dev would point `wrangler dev` at it; put
the printed `database_id` in `env.staging` by hand.

```bash
npx wrangler r2 bucket create shapelogic-challenge-staging
npx wrangler d1 migrations apply shapelogic-challenge-staging --env staging --remote
openssl rand -base64 32 | npx wrangler secret put TOKEN_SECRET --env staging
npx wrangler deploy --env staging
npx wrangler r2 bucket lifecycle add shapelogic-challenge-staging rejected-30d rejected/ --expire-days 30
cd ../.. && just challenge-smoke --api https://api-staging.shapelogic.xyz
```

Right after a Worker's first deploy, a request or two can fail with
Cloudflare's own error page (1101, "Uncaught Exception" in Metrics): `secret
put` made an empty Worker to hold the secret, and until the deploy has
reached every location some still run it. Staging's first smoke test met
two (2026-12-01); a run a few minutes later passed, and later deploys
replace a real version, so this happens only once.

To try a change: `npx wrangler deploy --env staging` from its branch, and a
new migration `d1 migrations apply shapelogic-challenge-staging --env
staging --remote` first, before production's. Workers Builds deploys only
production. Staging's requests and rows read count against the same
free-plan allowances as production's (they are the account's), which
testing hardly touches.

## Research export

```bash
just challenge-export                    # every board: the live D1 and https://api.shapelogic.xyz
just challenge-export heart8-b2          # one board
just challenge-export --local            # `just challenge-api-dev`'s D1 and http://localhost:8787
just challenge-export test-nested --local --persist-to <state> --api <origin> --out <folder>
```

`scripts/export.ts` reads the index with `wrangler d1 execute --remote
--json` (as you are logged in to wrangler: it only reads), fetches each
record through the public `GET /v1/solves/:id` (no key), and writes
`export/<challenge>/<puzzle>/` (git-ignored; `--out` names another
folder; relative paths are from this folder): one folder a puzzle version,
since each version is a leaderboard of its own. A record never changes, so
one already in the folder is not fetched again: the first run of a long
leaderboard takes a while, the next only what is new. The live API is
behind the zone's rate limiting rule, so the records are fetched 1.5 s
apart (`--pace <ms>`) and a 429 is waited out. `--local` reads a local D1
(wrangler's `.wrangler/state`, or `--persist-to`) and `just
challenge-api-dev`'s API (or `--api`), without pausing, and is the only
way to export the test challenge; nothing then reaches the account. Each
record is read back strictly, its counted path derived again and checked
against the row (its length and `path_hash`): a solve that disagrees is
left out and named, and the script exits with 1. It is also the backup of
the leaderboards that a person can run (with `wrangler d1 export` for the
database as it is).

**`solves.jsonl`**, a JSON object a line, in the leaderboard's order:

| Field                 | What                                                                                                                                                                                                  |
| --------------------- | ----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `id`                  | the solve's id (in its replay's address: `/challenge/play/?c=<challenge>&replay=<id>`)                                                                                                                |
| `challenge`, `puzzle` | the board and the puzzle version (`web/src/challenge/challenges.ts`)                                                                                                                                  |
| `rank`                | its place on its version's leaderboard: fewest moves, then the earlier solve (a hidden row keeps its place)                                                                                           |
| `name`                | as shown; blank for a solve without a name and for a hidden one                                                                                                                                       |
| `moves`               | the counted moves: the length of `path`                                                                                                                                                               |
| `actions`             | the log's length: every move, Undo, Redo and Restart                                                                                                                                                  |
| `durationMs`          | from the first action to the solve, in milliseconds                                                                                                                                                   |
| `timed`               | whether the time was checked against a start token; `false`: a time the server could not check                                                                                                        |
| `created`, `date`     | when the solve was recorded: milliseconds since 1970, and the same in ISO 8601 (UTC)                                                                                                                  |
| `app`                 | the page's version                                                                                                                                                                                    |
| `format`, `version`   | `shapelogic-challenge-solve`, 1 (`web/src/challenge/solve-format.ts`)                                                                                                                                 |
| `path`                | the counted path, a move a list `[piece, …, dx, dy]`: the pieces by their place in the snapshot's list (`web/src/challenge/puzzles/<puzzle>.json`), the shift in cells, in the snapshot's coordinates |
| `pathT`               | for each move of `path`, when it was put in place (ms from the first action): the action that made it, the last one that merged into it, or the Redo that brought it back                             |
| `log`, `t`            | the record as the page sent it: every action (a move as in `path`, `"u"` Undo, `"r"` Redo, `"0"` Restart) and its time in ms from the first                                                           |

**`summary.csv`**, a line a solve in the same order, UTF-8, CRLF:
`rank`, `id`, `name`, `moves`, `actions`, `duration_ms`, `timed`, `date`,
`app`. A cell that begins with `=`, `+`, `-` or `@` (a name may begin with
`-`, and an `app` may be `+1+1`) is quoted and starts with `'`, so a
spreadsheet shows it as text and never takes it for a formula: strip that
`'` to read the value as it is.

**License.** The move lists and times (everything above but `name`) are
released under [CC0](https://creativecommons.org/publicdomain/zero/1.0/),
as `/challenge/#privacy` tells the players; the names are shown on the
leaderboards and are not part of that release. A name hidden by
moderation is blank here too.

## Backups

```bash
just challenge-backup                   # ../backups/production/database/shapelogic-challenge/<UTC time>/
just challenge-backup before-heart8-v2  # the same, the label after the time
```

Take one before any change to the production data: a migration, a name
hidden, a row deleted, records put back, or a deploy that gives a board a
new puzzle version, and say where it went. `scripts/backup.ts` only reads
(as you are logged in to wrangler) and writes, in the `backups/` folder
beside the repo (outside it, so it outlasts a checkout), `d1.sql` (the
whole database, `wrangler d1 export --remote`), `records/` (every solve's
record from R2 under its bucket key) and `manifest.json` (when, the
counts, D1's Time Travel bookmark at the start). Keep them all: R2 keeps
no deleted object, and Time Travel goes back 30 days at most.

A leaderboard is its challenge's puzzle version (Data): a board given a
new version starts empty and its old rows stay, unseen. Clearing a board
never needs a delete, and a board whose puzzle does not change keeps its
version, so its leaderboard stays.

To put a backup back: the database with `npx wrangler d1 time-travel
restore shapelogic-challenge --bookmark=<the manifest's>` within 30 days
(it undoes everything since; the reply names a bookmark that undoes the
restore), or else from `d1.sql` into an emptied database; each record with
`npx wrangler r2 object put shapelogic-challenge/<its path under records/>
--remote --file <it> --content-type application/json`.

## Moderation

```bash
just challenge-hide <solve id>          # the row shows Anonymous; its replay stays
just challenge-hide <solve id> --show   # back again
```

This runs one `UPDATE` against the live database (`wrangler d1 execute
--remote`). A trigger gives the leaderboard a new version, so its pages
follow within a minute. A solve's id is in the leaderboard's reply and in
the replay's address. A row may be deleted by hand too (its object in R2
stays until deleted there): the counts follow by trigger. Take a backup
first (Backups), and never delete without a `WHERE` that names the rows.
