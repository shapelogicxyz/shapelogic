-- What the reads cost (docs/CHALLENGE-PLAN.md, the Checkpoint's finding 2;
-- decision 0052): D1's free plan stops at 5 million rows read a day, and a
-- count over a leaderboard reads every row of it. So the numbers a read
-- wants are kept as rows are written, by triggers, whoever writes the row
-- (the Worker, `just challenge-seed`, a hand at the console):
--
--   boards  one row a leaderboard: how many solves it has, and a version
--           that changes whenever anything a reader can see does (a solve
--           more or less, a name, a name hidden). A cached page is kept
--           under its version, so it is read again only after a change.
--   tally   how many solves a leaderboard has in each span of move counts,
--           spans of 1, 8, 64 and 512 moves: the solves with fewer moves
--           than a given one are summed from at most seven rows a width
--           (and one more a 512 moves), not counted row by row.
--
-- Also here: the hash of a record's resend key (finding 5), and how often a
-- solve's name was set.

-- SHA-256 of the resend key the record came with, hex; NULL when it had none
ALTER TABLE solves ADD COLUMN resend TEXT;

-- how many times the name was set: a name may be set a few times (src/env.ts)
ALTER TABLE solves ADD COLUMN renames INTEGER NOT NULL DEFAULT 0;

CREATE TABLE boards (
  challenge TEXT NOT NULL,
  puzzle TEXT NOT NULL,
  total INTEGER NOT NULL,              -- its rows in solves
  version INTEGER NOT NULL,            -- one more at every change a reader can see
  PRIMARY KEY (challenge, puzzle)
) STRICT, WITHOUT ROWID;

CREATE TABLE tally (
  challenge TEXT NOT NULL,
  puzzle TEXT NOT NULL,
  level INTEGER NOT NULL,              -- 0 to 3: spans of 1, 8, 64, 512 moves
  bucket INTEGER NOT NULL,             -- moves / the span's width, rounded down
  n INTEGER NOT NULL,                  -- the leaderboard's solves in the span
  PRIMARY KEY (challenge, puzzle, level, bucket)
) STRICT, WITHOUT ROWID;

-- the rows there are already
INSERT INTO boards (challenge, puzzle, total, version)
  SELECT challenge, puzzle, COUNT(*), COUNT(*) FROM solves GROUP BY challenge, puzzle;
INSERT INTO tally (challenge, puzzle, level, bucket, n)
  SELECT challenge, puzzle, 0, moves, COUNT(*) FROM solves GROUP BY challenge, puzzle, moves;
INSERT INTO tally (challenge, puzzle, level, bucket, n)
  SELECT challenge, puzzle, 1, moves / 8, COUNT(*) FROM solves GROUP BY challenge, puzzle, moves / 8;
INSERT INTO tally (challenge, puzzle, level, bucket, n)
  SELECT challenge, puzzle, 2, moves / 64, COUNT(*) FROM solves GROUP BY challenge, puzzle, moves / 64;
INSERT INTO tally (challenge, puzzle, level, bucket, n)
  SELECT challenge, puzzle, 3, moves / 512, COUNT(*) FROM solves GROUP BY challenge, puzzle, moves / 512;

CREATE TRIGGER solves_added AFTER INSERT ON solves
BEGIN
  INSERT INTO boards (challenge, puzzle, total, version)
    VALUES (NEW.challenge, NEW.puzzle, 1, 1)
    ON CONFLICT (challenge, puzzle) DO UPDATE SET total = total + 1, version = version + 1;
  INSERT INTO tally (challenge, puzzle, level, bucket, n)
    VALUES (NEW.challenge, NEW.puzzle, 0, NEW.moves, 1),
           (NEW.challenge, NEW.puzzle, 1, NEW.moves / 8, 1),
           (NEW.challenge, NEW.puzzle, 2, NEW.moves / 64, 1),
           (NEW.challenge, NEW.puzzle, 3, NEW.moves / 512, 1)
    ON CONFLICT (challenge, puzzle, level, bucket) DO UPDATE SET n = n + 1;
END;

-- no part of the API deletes a solve; a hand at the console may
CREATE TRIGGER solves_removed AFTER DELETE ON solves
BEGIN
  UPDATE boards SET total = total - 1, version = version + 1
    WHERE challenge = OLD.challenge AND puzzle = OLD.puzzle;
  UPDATE tally SET n = n - 1
    WHERE challenge = OLD.challenge AND puzzle = OLD.puzzle AND (
      (level = 0 AND bucket = OLD.moves) OR (level = 1 AND bucket = OLD.moves / 8) OR
      (level = 2 AND bucket = OLD.moves / 64) OR (level = 3 AND bucket = OLD.moves / 512));
END;

-- a name set, a name hidden or shown again (just challenge-hide)
CREATE TRIGGER solves_shown AFTER UPDATE OF name, hidden ON solves
WHEN NEW.name IS NOT OLD.name OR NEW.hidden IS NOT OLD.hidden
BEGIN
  UPDATE boards SET version = version + 1
    WHERE challenge = NEW.challenge AND puzzle = NEW.puzzle;
END;
