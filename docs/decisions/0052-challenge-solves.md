# 0052: The challenge's solves: the record, the checks, the leaderboard

**Status:** accepted; amended 2026-12-01 by the Checkpoint's review (what
a read costs, the resend key, the name limit, `over_limit` first, and on
the page the names' look-alikes and blank letters, the resend key sent,
the one request of `/challenge/`, a game over a year old: marked
"Checkpoint" below), and by the user's answer to its finding 10 (the
earlier solve first among equal moves), and by the plan's stage 9 (the
research export: "The published data"); `site/challenge-api/` (the Worker: `src/index.ts`,
`solves.ts`, `leaderboard.ts`, `tokens.ts`, `http.ts`, `env.ts`,
`warmup.ts`; `migrations/0001_solves.sql`, `0002_boards.sql`,
`0003_rank_by_date.sql`;
`wrangler.jsonc`; `test/`;
`scripts/cpu.ts`, `scripts/hide.ts`, `scripts/export.ts`,
`scripts/export-data.ts`), `web/src/challenge/solve-format.ts`
(`parseRecord`, `pathOf`, `verify`, `MAX_LOG`, `MAX_BODY_BYTES`),
`web/src/challenge/names.ts` (`cleanName`), `web/src/challenge/progress.ts`
(`gameFull`), `web/src/challenge/api.ts` (`newResendKey`, `untimed`),
`web/src/challenge/my-solves.ts` (`withMemory`); the plan is docs/PLAN_FINISHED/CHALLENGE-PLAN.md; the rules a solve is
checked with are decision 0051's

## Context
The website's challenge lets a visitor play a board of Minoru Abe's 8 Heart
and lists who solved it in the fewest moves. A leaderboard anyone can post
to is only worth reading if a row cannot be made up, so a solve has to be
something a server can check, and the server has to cost nothing to run:
Cloudflare's free plan, which gives a Worker 10 ms of CPU a request.

## Decision

**A solve is its log.** The page sends a record
(`shapelogic-challenge-solve`, version 1): the challenge, the puzzle
version, the page's version, `log` (every action in order: a move
`[mover, …, dx, dy]`, `"u"` Undo, `"r"` Redo, `"0"` Restart) and `t` (each
action's milliseconds since the first). It sends no move count and no
verdict. The counted path, what a solve is ranked by, is derived from the
log by the same code on the page and on the server (`pathOf`: the log
through the app's own `renderer/play/game.ts`, so Undo is free, undone
moves are not counted, and moves merge as the app merges them). A later
version of the format is a new version number, never a new reading of this
one. The record may also carry two things the server reads and never
stores: the start token (below), and `resendKey` (Checkpoint): a random
key the page makes for the solve, by which the server knows the same
record sent again. Both are optional, so a record without them is as valid
as it was, and `resendKey` joined version 1 before any record of it was
stored: no reader of version 1 exists that refuses it. A page built before
the field sends none and is treated as before.

**Every solve within the record limit is recorded at once; the name comes
after.** A challenge has a record limit (1000 counted moves for the three
boards). At a solve within it the page posts the record with no name; the
reply carries the rank and an edit token, and the page then offers to set
a name with it. Skipping leaves the row as "Anonymous". A solve over the
limit still ends the game on the page, but nothing is sent, and the server
refuses such a record (`over_limit`) after deriving the path and before
checking a single move: the limit is what bounds the work a request can
ask of the server, and a board whose shortest solution is unknown has no
use for a list of thousand-move wanderings.

**The client is trusted with nothing.** `POST /v1/solves` checks, in this
order, and writes nothing until all of it has passed:

1. the origin (a page of another origin may not write) and the rate
   limit, before the body is read;
2. the body's size: by its `Content-Length`, then counted as it is read
   (a body sent in chunks has no length to trust), 128 KB at most;
3. the record's form (`parseRecord`: no unknown field, every number a
   whole one within its limit, a log of 4000 actions at most);
4. the challenge (the test challenge only where `ALLOW_TEST_CHALLENGE` is
   set, never in production);
5. the start token, when one is sent (below);
6. `verify`: the puzzle version; the counted path is within the record
   limit, decided before anything else of the log is looked at
   (Checkpoint: it came after the next two, so a record over the limit
   with a bad time was `bad_times`, and kept); the moves name pieces of the
   problem, each once; the times start at 0 and never go back; no move
   came sooner than 100 ms after the action before it; every move of the
   path can be made by the rules (decision 0051's `replay`, the code the
   page plays by); the last one reaches the goal;
7. the index: the same counted path is not stored already for this puzzle
   version (`path_hash`, the SHA-256 of the path's canonical text, with a
   UNIQUE index, so two requests at once cannot both pass), the token's
   nonce is not used, and the challenge has not had its 500 solves today.

Then the record is put in R2, then the row in D1. If the row fails, the
object is deleted again.

**Refused records are kept only when they say something.** A record
refused as `bad_log`, `bad_times`, `too_fast`, `illegal_move` or
`not_solved` is one the page would not have sent, since it checks all of
these itself: either the page and the Worker have drifted apart or someone
wrote the record by hand. Those are kept (`rejected/<day>/<id>.json` and a
row of `rejected`), 50 a day at most, the objects for 30 days. A record
over the record limit, of another version, of no form, or a duplicate is
not kept: none of them is news, and a store anyone can fill is a cost.
Over the limit is never kept whatever else is wrong with the record:
`verify` says `over_limit` before it looks at the log's moves and times
(Checkpoint).

**Ranking.** Fewest moves; then the earlier solve; then the id, so no two
rows tie and a rank is one more than the rows that come first. One index
holds that order (`solves_rank`, `migrations/0003_rank_by_date.sql`).
Every accepted solve is a row (a name is not an identity), but one counted
path is one row. A solve's time and whether it was timed are stored and
shown (an untimed time grayed) and rank nothing. Until 2026-12-01 the
order among equal moves was a timed solve before an untimed one, then the
shorter time, then the earlier solve; the Checkpoint's finding 10 showed
what that allowed: the best solve's path with two independent moves
swapped is another path of the same length, and replayed at the 100 ms
floor it was placed above the solve it was copied from. The user decided
(the plan's question 7): the earlier solve first, so a path found later
never passes one found before it, whatever its time. The times stay worth
having as they are, a record of how the solve went; the race is for
moves.

**Tokens, and what they do not prove.** Both are an HMAC-SHA-256 under
`TOKEN_SECRET`, checked in constant time, signed over different first
lines so one never passes for the other.

- The *start token* (`POST /v1/start`, at a game's first move) names the
  challenge, the puzzle version, the time it was given and a nonce. A
  solve sent with it is *timed*: its time may not be longer than the time
  since the token was given (5 s of slack), and the nonce is one row's. So
  a claimed time of an hour needed an hour. It does not prove the time
  was spent playing, nor that a person played: a program that waits can
  post any time above the 100 ms floor a move. There are no prizes, and
  the move count, the first thing ranked, is fully verified. A solve
  without a token (the API was away at the first move) is accepted as
  untimed: its time is shown as one the server could not check (it ranked
  after the timed solves of its length while times ranked). A token that is
  not this Worker's, or of another challenge, or whose time or nonce does
  not fit, refuses the record (`bad_token`, `token_time`, `token_used`);
  the page may then send it again without the token.
- The same record sent again by its sender is that solve sent twice (the
  reply was lost): it is answered as the first was, with the same edit
  token. The sender is known by the start token of the row it made, or
  (Checkpoint) by the record's *resend key*: 22 to 64 characters of
  base64url the page makes for each solve (16 random bytes) and keeps with
  it until the server has answered; the row stores its SHA-256
  (`resend`), the object never has it. Before it, an untimed solve whose
  reply was lost came back as a `duplicate` of itself, with no edit
  token, and could never be named. Who shows the key is given the edit
  token again, no more: the token still expires a day after the solve. Any
  other copy of a path is a `duplicate`. The page keeps the key with the
  pending record and sends it every time, the untimed copy it sends after
  a refused start token too (`untimed` keeps it).
- The *edit token* is over the solve's id and expires a day after the
  solve. Who holds it may set the name. It proves only that its holder was
  given it.

**Names** are `cleanName`'s (stage 3), checked again here (Checkpoint: a
name with a character drawn blank, a default-ignorable code point such
as the Hangul fillers, is refused, so no name is invisible or passes for
another with a blank at its end; a name mixing Latin letters with
Cyrillic or Greek ones is refused, `mixed`; and the block list reads a
name with the common look-alikes as Latin letters, small capitals,
dotless i, Cyrillic а е о р с у х ѕ і and the like, Greek Α Β Ε Η Ι Κ Μ
Ν Ο Ρ Τ Χ and the like, so "ᴀᴅᴍɪɴ" and an all-Cyrillic "ЅЕХ" are caught,
while a name in one script, Cyrillic or Greek too, is kept); a hidden row
(`just challenge-hide <id>`) keeps its place and its replay, gives no
name, and takes no new one. Names are bound as values, never part of the
SQL. A solve's name can be set five times (`MAX_RENAMES`; then 403
`name_changes`. Checkpoint: every new name is a new version of its
leaderboard, below, and the versions must be bounded).

**Storage.** D1 `solves` is the index: `id` (26 characters that sort by
time: ten of the time, sixteen random), `challenge`, `puzzle`, `moves`,
`actions`, `duration_ms`, `timed`, `name`, `hidden`, `path_hash`, `nonce`
(UNIQUE; NULL when untimed), `app`, `format`, `created`, and (Checkpoint)
`resend`, `renames`; `boards` and `tally` are counts of it kept by
triggers (below). R2
`solves/<challenge>/<puzzle>/<id>.json` is the record as sent, without its
token and its resend key, with `id`, `moves`, `durationMs`, `timed` and `created` added; the
name is put in when it is read, so a name can change without the object
being written again. The record is the truth for a replay; the row is
what it was verified to be.

**Privacy.** No cookies, no analytics. A client's address is the key of
the rate limiters (an IPv6 address by its /64) and goes nowhere else: it
is not stored and not logged. Workers Logs are off, since their request
logs would carry addresses; the Worker itself logs only the words of an
error it did not expect. The start token is read and never stored.
`/challenge/#privacy` says what is published and (Checkpoint) that a
refused record kept to catch a drift is kept unpublished for up to 30
days, then deleted.

**The published data** (stage 9). The move lists and times of the
recorded solves are released under CC0 (the plan's question 6, its
default); the names are shown on the leaderboards and are no part of that
release. They are published two ways: each record through `GET
/v1/solves/:id` (a replay, a download of its moves), and, for research and
as the backup a person can run, `just challenge-export`
(`scripts/export.ts`), which reads the index from D1 and each record
through that same public read, so it needs no key of the bucket and sees
what a visitor sees, hidden names blank. It writes a folder a puzzle
version: `solves.jsonl` (each record with its counted path, derived again
and checked against the row's `moves` and `path_hash`, the time each of
its moves was put in place, and its rank) and `summary.csv` (a line a
solve; a cell that begins with `=`, `+`, `-` or `@` is quoted and starts
with `'`, so a spreadsheet never takes it for a formula: a name may begin
with `-`, an app version with `+`). A record never changes, so an export
fetches only what it does not have; the live API's rate limits set its
pace (one read every 1.5 s). There is no public dump made on its own: the
plan leaves it out of scope.

**A read may be a minute behind, and costs no rows a client can
multiply** (Checkpoint; it was: every reply cached a minute under the
page a client asked for, with a `COUNT(*)` beside it). D1's free plan
stops for everyone at 5 million rows read a day, and the review showed
one client spending them: any `limit` from 1 to 50 with any `offset` to
100,000 was a cache entry of its own, each uncached one counted the whole
leaderboard, and a rank counted every row ahead of its solve; a
leaderboard of 500 rows was 5 million rows in 42 minutes from one
address. Now:

- *Only the pages the site shows are served*: the first ten rows
  (`limit=10`, no offset but 0), and fifty rows from a multiple of fifty.
  Anything else is 422 before D1 is asked; a page past the end is
  answered from the total. Ten rows from an offset would be as many
  entries again for a page no one shows.
- *Nothing is counted.* `boards` has a row a leaderboard, its `total` and
  a `version` that is one more after anything a reader can see changes (a
  solve added or deleted, a name set, a name hidden or shown); `tally` has
  the leaderboard's solves by their moves in spans of 1, 8, 64 and 512.
  Both are kept by triggers on `solves`, so they are right for every
  writer (the Worker, the seed tool, `just challenge-hide`, a hand at the
  console), not only for the one that remembers.
- *A page and a rank are kept under their leaderboard's version* (the
  Cache API, a day), so they are read from D1 once a version, not once a
  minute. What a location knows of the versions (one query for all
  leaderboards, a handful of rows) it keeps a minute; a write it takes
  drops that, and so does meeting a newer version in D1. So a solve or a
  name is seen at once where it was made and within the minute elsewhere,
  as before.
- *A rank is summed from the tally* (some twenty rows of D1, measured 8
  to 28 on 2000 rows, where the count was 2005 to 4001), and what ranks a
  solve never changes, so it is kept too.
- *The versions are bounded*: a solve is one (the day's cap), a name is
  one (five a solve).
- *One request for the page of all leaderboards*: `GET /v1/leaderboard/all`
  gives every challenge's first ten rows and total, and with
  `?mine=<id>,…` where the visitor's solves stand, so `/challenge/` is one
  request of the Worker's 100,000 a day where it was three to six. The
  page sends its best solve on each board as `mine`; the leaderboard's
  own page is its page of fifty, and a rank only when the best is not on
  it.

The entries are under paths of the Worker's own making (`/_kept/…`, which
no route serves), without CORS headers, which are added for each caller.
The numbers, before and after, are in the README's "What a read costs";
the tests assert them through a D1 binding that counts `rows_read`
(`test/meter.ts`).

**The Worker's own rate limiters do not protect its request count**
(Checkpoint): they run inside it, so a refused request is already one of
the day's 100,000. The zone gets a rate limiting rule in front of the
Worker (the free plan's one rule: path `/v1/`, by IP, 10 requests in 10
seconds, block 10 seconds; the README's "Go live"), which holds one
address under 86,400 a day.

**The limits follow the CPU a request has, measured in workerd.**
`npm run cpu` in `site/challenge-api/` sends the longest records the
format allows to a measuring Worker that `wrangler dev --local` bundles
and runs as it does the API, each in new isolates, first from cold. No one
has a solve of 8 Heart to send, so the worst accepted record is a legal
random game of Board 1, 1000 counted moves long, padded to a full log,
verified to the goal's check, with the hash and the write timed besides.
On a MacBook Air M4 (2026-12-01), the worst case of each kind, in
milliseconds:

| Log, and what is done with it | Cold isolate | Warm isolate |
|---|---|---|
| 20,000 actions (the first limit), gzipped, no warm-up | 17 | 8 |
| 20,000 actions, gzipped, with the warm-up | 10.6 | 8.2 |
| 4000 actions, gzipped, with the warm-up | 3.6 | 2.4 |
| 4000 actions, stored as they are, no warm-up | 8.2 | 1.8 |
| **4000 actions, stored as they are, with the warm-up** | **2.2** | **1.7** |
| the same through the Worker's own handler, refused at the goal | 2.2 to 2.6 | 1.7 |
| refused: 4000 moves that all count (`over_limit`), handler | 1.8 | 1.2 |
| refused: 128 KB that is no record, handler | 1.0 | 0.7 |

The handler's own work (the body read, the token, the index, the reply)
adds 0.5 to 0.8 ms, so the worst accepted record is about 3 ms here from
cold. A Cloudflare server's core is taken to be 2 to 3 times slower than
this machine's: 6 to 9 ms there, against 10, and about half that for a
solve of a few hundred moves with a log to match. Three things got it
there:

- **The log limit is 4000 actions, not 20,000, and a body 128 KB, not
  512.** What a log costs grows with its length (parsing it, building the
  path), and the first limit took the whole 10 ms on this machine alone.
  4000 is four times the record limit: room for a solve of the limit made
  with two drags a move, Undo and Redo, and restarts. A log of 3000 costs
  the same as one of 4000; one of 2000 about 0.6 ms less here, which is
  the next step down if the live numbers ask for it. A game whose log
  passes the limit can no longer be recorded, so the page says so and
  lets Restart begin a new game with a new log (`gameFull`; Checkpoint:
  so does a game whose first move is further back than a record's times
  reach, `MAX_MS`, a year and a day, which the page would otherwise send
  to be refused as `bad_record`). The body limit
  follows, so that 512 KB of JSON that is no record cannot cost a parse of
  its own.
- **The isolate is warmed up when it starts** (`src/warmup.ts`): a made-up
  legal game of every board is verified a few times before any request,
  through the functions a real record takes. Code that has never run is
  several times slower than code V8 has compiled, and this Worker is
  called so rarely that most solves meet a new isolate. A Worker's start
  has a limit of its own (a second; the warm-up takes 40 to 60 ms here
  from cold). Cloudflare's limits page lists the start and a request's
  CPU apart, but does not say in so many words that a start is no part
  of the first request's 10 ms: go-live checks it (the first request
  after a deploy answers, with no error 1102), and taking the warm-up out
  is one import in `src/index.ts`.
  Every board has its own game because the compiled code is as slow on a
  problem object it has not met as on its first run (3 ms more, measured).
- **The record is stored as it is, not gzipped.** Compressing a full log
  costs 1.0 to 1.4 ms here, a third of the request, to save 50 KB of a
  bucket with 10 GB free. A full record is 80 KB at most.

The numbers are local. Cloudflare says an isolate has "some built-in
flexibility" for a Worker that "infrequently" runs over, which is a
second margin and not one to plan on. The Worker's real CPU time is in the
dashboard after go-live (the plan's stage 8).

## Consequences
- A change to the rules, to `solve-format.ts` or to `solves.ts`, and a
  wrangler upgrade, are followed by `npm run cpu`. If the worst record no
  longer fits, the log limit comes down first. The paid plan is not the
  answer to a slow record.
- The warm-up must keep verifying a game of every challenge: a challenge
  added to the registry is warmed with the rest (`CHALLENGES`), and
  `test/warmup.test.ts` fails when the made-up game stops being legal.
- A solve that took more than 4000 actions in one game is not recorded.
  The player starts a new game (the page offers it) and solves again.
- What a read costs is asserted by tests (rows of D1 for a page, a rank,
  the combined reply, and none the second time): a query that counts
  again fails them. What is left grows with the square of a leaderboard:
  a page costs its offset, so every page of N rows read once is N²/100
  rows (2,750 at 500 rows, 41,000 at 2000), once a version. The fix, when
  leaderboards are that long, is to seek a page's first row through the
  tally in place of `OFFSET`, not a larger plan.
- A row of `solves` written with `INSERT OR REPLACE` goes round the DELETE
  trigger and leaves the counts wrong: delete, then insert (the seed tool
  does).
- A new field of the record is refused by a Worker that does not know it
  (`parseRecord` is strict), so the Worker is deployed before a page that
  sends one; after go-live a field the old Worker must not refuse needs
  that order, or a new version.
- Changing `TOKEN_SECRET` makes the start tokens of games in progress
  invalid: their solves are still recorded, untimed, once sent without
  the token.
- What stays undefended: a program that plays a legal solve, with made-up
  times above the floor (which rank nothing now: a copy lands behind the
  solve it copies); many addresses sending different legal solves of one
  known solution, up to the day's cap (each also a new version of its
  leaderboard, with five names more); many addresses reading, each under
  the zone's rate limit, against the Worker's 100,000 requests a day.
  Rate limits, the cap and hiding a name by hand bound them; Turnstile is
  the next step if they are not enough.
- Rules for the page (stage 6): a refusal's `reason` is a fixed word, so
  the page maps it to its own sentence (`name_changes` too: Checkpoint);
  what localStorage refuses, the start token and the solve's answer, the
  page keeps in memory for as long as it is open (Checkpoint), so a
  browser without storage still times and names a solve; `fetch(url, {cache: 'reload'})`
  after its own solve; a body sent as `text/plain` needs no preflight.
