-- The rank among solves of equal moves (docs/CHALLENGE-PLAN.md, question 7,
-- answered 2026-12-01 after the Checkpoint's finding 10; decision 0052):
-- the earlier solve first, then the id. Not a timed solve before an
-- untimed one, nor the shorter time, as 0001 had it: a copy of the best
-- solve's path, replayed at the time floor, was placed above the solve it
-- was copied from. A solve's time and whether it was timed are still
-- stored and shown; they rank nothing.
--
-- The counts of 0002 (boards, tally) are by moves alone and stay as they
-- are. Every leaderboard gets a new version: a page kept under the old
-- one is in the old order.

DROP INDEX solves_rank;

-- the leaderboard's order: fewest moves, then the earlier solve (the id
-- last, so no two rows tie)
CREATE INDEX solves_rank ON solves (challenge, puzzle, moves, created, id);

UPDATE boards SET version = version + 1;
