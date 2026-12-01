-- The challenge's leaderboard index (docs/CHALLENGE-PLAN.md, decision 0052).
-- A row is one accepted solve; its record (every action and its time) is
-- the R2 object solves/<challenge>/<puzzle>/<id>.json.

CREATE TABLE solves (
  id TEXT PRIMARY KEY,                 -- 26 characters, sorting by the time made
  challenge TEXT NOT NULL,             -- the challenge's id (web/src/challenge/challenges.ts)
  puzzle TEXT NOT NULL,                -- the puzzle version: one leaderboard a version
  moves INTEGER NOT NULL,              -- the counted path's length: the rank
  actions INTEGER NOT NULL,            -- the log's length
  duration_ms INTEGER NOT NULL,        -- the first action to the solve
  timed INTEGER NOT NULL,              -- 1 when sent with a start token that fits
  name TEXT NOT NULL DEFAULT '',       -- '' is shown as Anonymous
  hidden INTEGER NOT NULL DEFAULT 0,   -- 1: the name is not shown (just challenge-hide)
  path_hash TEXT NOT NULL,             -- SHA-256 of the counted path: one row a path
  nonce TEXT UNIQUE,                   -- the start token's, used once; NULL when untimed
  app TEXT NOT NULL,                   -- the page's version
  format INTEGER NOT NULL,             -- the record's version
  created INTEGER NOT NULL             -- milliseconds since 1970
) STRICT;

-- the same counted path is accepted once for a puzzle version
CREATE UNIQUE INDEX solves_path ON solves (challenge, puzzle, path_hash);

-- the leaderboard's order: fewest moves, timed before untimed, shorter time,
-- the earlier solve (the id last, so no two rows tie)
CREATE INDEX solves_rank ON solves (challenge, puzzle, moves, timed DESC, duration_ms, created, id);

-- the cap of accepted solves a day for a challenge
CREATE INDEX solves_day ON solves (challenge, created);

-- Refused records kept to look at (a drift between the page and this
-- Worker): the R2 object rejected/<day>/<id>.json, which a lifecycle rule
-- deletes after 30 days. The rows stay: what was refused, and the day's cap.
CREATE TABLE rejected (
  id TEXT PRIMARY KEY,
  day TEXT NOT NULL,                   -- YYYY-MM-DD (UTC)
  challenge TEXT NOT NULL,
  puzzle TEXT NOT NULL,
  reason TEXT NOT NULL,                -- verify's refusal
  at INTEGER,                          -- where, when the refusal says
  detail TEXT,
  app TEXT NOT NULL,
  actions INTEGER NOT NULL,
  created INTEGER NOT NULL
) STRICT;

CREATE INDEX rejected_day ON rejected (day);
