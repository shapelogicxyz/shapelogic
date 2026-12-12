// SPDX-License-Identifier: GPL-3.0-or-later
// The slide search's forecast (the Solver's Performance Analysis): the
// growth of the moves' times and the estimates every five moves, eleven
// rows from the first multiple of five past the search's depth. And the
// estimate for the move under way (the Solver's Pause question,
// docs/PLAN_FINISHED/SLIDE-RESUME-PAUSE-PLAN.md step 1.3): what a pause now
// would lose and how long the move has left, from made-up counts for each
// basis.
#include "shapelogic/solve/slide_forecast.h"

#include "shapelogic/model/problem.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

using namespace sl::sliding;

TEST_CASE("slide forecast: times doubling each move are told every five moves", "[sliding]") {
  // moves 1 to 6 took 100, 200, ..., 3200 ms
  const std::vector<std::uint64_t> times{100, 200, 400, 800, 1600, 3200};
  const SlideForecast f = slideForecast(times, 0);
  CHECK(f.depth == 6);
  CHECK(f.growth == Catch::Approx(2.0));
  // from move 10 by fives, ten rows more: to 60
  REQUIRE(f.estimates.size() == 11);
  CHECK(f.estimates.front().depth == 10);
  CHECK(f.estimates.back().depth == 60);
  // move 10 takes 3200 * 2^4; until then moves 7 to 10: 6400 + ... + 51200
  CHECK(f.estimates.front().levelMs == 51200);
  CHECK(f.estimates.front().fromNowMs == 6400 + 12800 + 25600 + 51200);
  // very far off: held to a thousand years
  CHECK(f.estimates.back().levelMs == kForecastMaxMs);
  CHECK(f.estimates.back().fromNowMs == kForecastMaxMs);
}

TEST_CASE("slide forecast: the next depth is the first multiple of five past the search's",
          "[sliding]") {
  std::vector<std::uint64_t> times(36, 1000);
  SlideForecast f = slideForecast(times, 0);
  CHECK(f.growth == Catch::Approx(1.0));
  REQUIRE(!f.estimates.empty());
  CHECK(f.estimates.front().depth == 40);
  // four moves of a second each to move 40, fifty-four to move 90
  REQUIRE(f.estimates.size() == 11);
  CHECK(f.estimates.front().fromNowMs == 4000);
  CHECK(f.estimates.back().depth == 90);
  CHECK(f.estimates.back().fromNowMs == 54000);
  times.resize(35, 1000);
  CHECK(slideForecast(times, 0).estimates.front().depth == 40);
  // the rows move with the search: 58 deep, 60 to 110; past 100 they go on
  const SlideForecast at58 = slideForecast(std::vector<std::uint64_t>(58, 1000), 0);
  REQUIRE(at58.estimates.size() == 11);
  CHECK(at58.estimates.front().depth == 60);
  CHECK(at58.estimates.back().depth == 110);
  const SlideForecast at100 = slideForecast(std::vector<std::uint64_t>(100, 1000), 0);
  REQUIRE(at100.estimates.size() == 11);
  CHECK(at100.estimates.front().depth == 105);
  CHECK(at100.estimates.back().depth == 155);
}

TEST_CASE("slide forecast: the newest moves set the growth, short ones play no part",
          "[sliding]") {
  // the first moves too short to time; then a growth of 3 that slows to 1.5
  const std::vector<std::uint64_t> times{0,    1,    2,    50,    150,   450,
                                         1350, 4050, 6075, 9112, 13668, 20502};
  const SlideForecast f = slideForecast(times, 0);
  // the last five ratios: 3, 1.5, 1.5, 1.5, 1.5
  CHECK(f.growth == Catch::Approx(std::pow(3.0 * 1.5 * 1.5 * 1.5 * 1.5, 0.2)).epsilon(1e-3));
  // too few measurable moves: no growth, no estimates
  const SlideForecast early = slideForecast({0, 1, 3, 30}, 0);
  CHECK(early.growth == 0);
  CHECK(early.estimates.empty());
  CHECK(slideForecast({}, 0).estimates.empty());
}

TEST_CASE("slide forecast: the move under way takes at least as long as it has run",
          "[sliding]") {
  const std::vector<std::uint64_t> times{1000, 1000, 1000, 1000};
  // move 5 has run 10 s where a second was expected: it is taken to need
  // those 10 s, so it ends now
  const SlideForecast f = slideForecast(times, 10000);
  REQUIRE(f.estimates.front().depth == 5);
  CHECK(f.estimates.front().levelMs == 10000);
  CHECK(f.estimates.front().fromNowMs == 0);
  // the moves after it go on from it
  CHECK(f.estimates[1].depth == 10);
  CHECK(f.estimates[1].levelMs == 10000);
  CHECK(f.estimates[1].fromNowMs == 50000);
  CHECK(f.runningMs == 10000);
}

TEST_CASE("slide forecast: moves searched before the times were kept play no part",
          "[sliding]") {
  // a search paused 36 moves deep by a version that kept no times
  std::vector<std::uint64_t> times(36, sl::kUntimedMs);
  SlideForecast f = slideForecast(times, 5000);
  CHECK(f.depth == 36);
  CHECK(f.growth == 0);
  CHECK(f.estimates.empty());
  // one move timed since it was carried on: still too little
  times.push_back(60000);
  CHECK(slideForecast(times, 0).estimates.empty());
  // two: the estimates go on from move 38
  times.push_back(90000);
  f = slideForecast(times, 0);
  CHECK(f.growth == Catch::Approx(1.5));
  REQUIRE(f.estimates.size() == 11);
  CHECK(f.estimates.front().depth == 40);
  CHECK(f.estimates.front().levelMs == 202500);
  CHECK(f.estimates.front().fromNowMs == 135000 + 202500);
}

// ---------------------------------------------------------------------------
// The move under way (slideMoveEstimate).

namespace {

// A move made at once, 25% expanded after a minute, three minutes told as
// the move's time; the same end's last level took 100 s to expand and 50 s
// to merge.
SlideMoveNow expandingAtOnce() {
  SlideMoveNow now;
  now.stage = SlideMoveStage::Expanding;
  now.cut = true;
  now.runningMs = 180000;
  now.done = 250;
  now.total = 1000;
  now.expandMs = 60000;
  now.same = SlideLevelSplit{.expandMs = 100000, .mergeMs = 50000, .passes = 1};
  return now;
}

}  // namespace

TEST_CASE("slide move estimate: nothing known tells no time left", "[solve][sliding][pause]") {
  // between two moves: nothing to lose, and no forecast to go by
  SlideMoveEstimate est = slideMoveEstimate(SlideMoveNow{});
  CHECK_FALSE(est.cut);
  CHECK(est.lostMs == 0);
  CHECK_FALSE(est.leftMs.has_value());
  CHECK(est.leftFrom == SlideLeftFrom::None);

  // the first move of a run, its counts saying too little yet: the move's
  // time is what a pause loses, and how long it has left is not known
  SlideMoveNow now;
  now.stage = SlideMoveStage::Expanding;
  now.cut = true;
  now.runningMs = 3000;
  now.done = 10;
  now.total = 1000;
  now.expandMs = 3000;
  est = slideMoveEstimate(now);
  CHECK(est.cut);
  CHECK(est.lostMs == 3000);
  CHECK_FALSE(est.leftMs.has_value());
  CHECK(est.leftFrom == SlideLeftFrom::None);

  // far enough to tell the expansion, but no level of the run is whole yet
  // (a move after a Continue): its merges are not known, nor is a forecast
  now.done = 500;
  now.expandMs = 60000;
  now.runningMs = 60000;
  est = slideMoveEstimate(now);
  CHECK(est.lostMs == 60000);
  CHECK_FALSE(est.leftMs.has_value());
}

TEST_CASE("slide move estimate: what a pause loses is the move's time, or nothing",
          "[solve][sliding][pause]") {
  SlideMoveNow now = expandingAtOnce();
  CHECK(slideMoveEstimate(now).cut);
  CHECK(slideMoveEstimate(now).lostMs == 180000);
  // only the last merge left: a pause finishes the move
  now.stage = SlideMoveStage::Merging;
  now.cut = false;
  CHECK_FALSE(slideMoveEstimate(now).cut);
  CHECK(slideMoveEstimate(now).lostMs == 0);
  // a later part's expansion, told as merging by the phase: it cuts
  now.stage = SlideMoveStage::Expanding;
  now.pass = 2;
  now.passes = 3;
  now.cut = true;
  CHECK(slideMoveEstimate(now).lostMs == 180000);
  // the pass for the goal cuts too
  now.stage = SlideMoveStage::Goal;
  CHECK(slideMoveEstimate(now).cut);
  CHECK(slideMoveEstimate(now).lostMs == 180000);
  // between two moves nothing is cut, whatever is told
  now.stage = SlideMoveStage::None;
  CHECK_FALSE(slideMoveEstimate(now).cut);
  CHECK(slideMoveEstimate(now).lostMs == 0);
}

// A pause that keeps the move's work so far (SLIDE-PAUSE-KEEP-WORK-PLAN,
// D.8): lost is what the pause costs besides, and kept is that work.
TEST_CASE("slide move estimate: a pause that keeps the move's work loses only its flush",
          "[solve][sliding][pause][keepwork]") {
  SlideMoveNow now = expandingAtOnce();
  now.keeps = true;
  now.keptBytes = 4'000'000'000;
  now.heldBytes = 2'500'000'000;
  now.earlierMs = 600000;
  // in the expansion: the flush of the keys held, about a gigabyte a second
  SlideMoveEstimate est = slideMoveEstimate(now);
  CHECK(est.cut);
  REQUIRE(est.kept.has_value());
  CHECK(est.kept->workMs == 780000);
  CHECK(est.kept->bytes == 6'500'000'000);
  CHECK(est.lostMs == 2500);
  // (never more than the move's time so far)
  now.heldBytes = 900'000'000'000;
  CHECK(slideMoveEstimate(now).lostMs == now.runningMs);
  now.heldBytes = 1;
  CHECK(slideMoveEstimate(now).lostMs == 1);
  // in the visited wait: the expansion kept, the merge beside it lost
  now.stage = SlideMoveStage::Visited;
  now.visitedMs = 170000;
  est = slideMoveEstimate(now);
  CHECK(est.kept.has_value());
  CHECK(est.lostMs == 170000);
  // in an earlier pass's merges: nothing lost (the next pass halts before
  // its first block, keeping the passes done)
  now.stage = SlideMoveStage::Merging;
  now.pass = 1;
  now.passes = 3;
  est = slideMoveEstimate(now);
  CHECK(est.kept.has_value());
  CHECK(est.lostMs == 0);
  // the time left is told as ever
  CHECK(est.leftMs == slideMoveEstimate([&] {
          SlideMoveNow plain = now;
          plain.keeps = false;
          return plain;
        }()).leftMs);
  // not cut (its last merge): nothing kept, nothing lost
  now.passes = 1;
  now.cut = false;
  est = slideMoveEstimate(now);
  CHECK_FALSE(est.kept.has_value());
  CHECK(est.lostMs == 0);
  // between two moves: none
  now.stage = SlideMoveStage::None;
  CHECK_FALSE(slideMoveEstimate(now).kept.has_value());
  // a pause that keeps nothing loses the move's time, as ever
  now = expandingAtOnce();
  now.keptBytes = 4'000'000'000;
  est = slideMoveEstimate(now);
  CHECK_FALSE(est.kept.has_value());
  CHECK(est.lostMs == 180000);
}

TEST_CASE("slide move estimate: from how far the expansion has got", "[solve][sliding][pause]") {
  // 25% after 60 s: the expansion takes 240 s, 180 s of it left; the merges
  // half as long as the expansion, as the end's last level had them: 120 s
  SlideMoveNow now = expandingAtOnce();
  SlideMoveEstimate est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 300000);
  CHECK(est.leftFrom == SlideLeftFrom::Progress);

  // the merge into the visited sets beside it, a tenth through: 600 s in
  // all, so the move waits for it past its expansion: 540 s, then 120 s
  now.visitedDone = 100;
  now.visitedTotal = 1000;
  now.visitedMs = 60000;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 660000);
  CHECK(est.leftFrom == SlideLeftFrom::Progress);
  // nine tenths through, it ends before the expansion: no wait
  now.visitedDone = 900;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 300000);
  // not begun to count: the wait is not known, and nothing else tells
  now.visitedDone = 0;
  CHECK_FALSE(slideMoveEstimate(now).leftMs.has_value());

  // the rate is trusted from 2% and 5 s on
  now = expandingAtOnce();
  now.done = 19;
  CHECK_FALSE(slideMoveEstimate(now).leftMs.has_value());
  now.done = 20;
  CHECK(slideMoveEstimate(now).leftFrom == SlideLeftFrom::Progress);
  now.expandMs = 4999;
  CHECK_FALSE(slideMoveEstimate(now).leftMs.has_value());
  now.expandMs = 5000;
  REQUIRE(slideMoveEstimate(now).leftMs.has_value());
  // 2% after 5 s: 250 s, 245 s left, and 125 s of merges
  CHECK(*slideMoveEstimate(now).leftMs == 370000);
}

TEST_CASE("slide move estimate: a move that went on from what a pause kept",
          "[solve][sliding][pause][keepwork]") {
  // Half the level was expanded before the pause, and kept; this run has
  // expanded a quarter of the rest in 60 s, so the rest takes 240 s, 180 s
  // of it left. The whole level's expansion is twice the rest's, 480 s, and
  // the merges are to it as the end's last level had them, half: 240 s.
  SlideMoveNow now = expandingAtOnce();
  now.takenUp = 500;
  now.done = 625;
  SlideMoveEstimate est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 420000);
  CHECK(est.leftFrom == SlideLeftFrom::Progress);
  // (told as if the run had expanded them all itself: far too little left)
  now.takenUp = 0;
  REQUIRE(slideMoveEstimate(now).leftMs.has_value());
  CHECK(*slideMoveEstimate(now).leftMs == 84000);

  // nothing expanded by this run yet: no rate to go by
  now.takenUp = 500;
  now.done = 500;
  CHECK_FALSE(slideMoveEstimate(now).leftMs.has_value());
  // the rate is trusted from 2% of the rest on
  now.done = 509;
  CHECK_FALSE(slideMoveEstimate(now).leftMs.has_value());
  now.done = 510;
  CHECK(slideMoveEstimate(now).leftMs.has_value());

  // a level made in parts, its second pass taken up half expanded, the
  // first pass done by the run before (no pass of this run to go by): the
  // rest of the pass takes 240 s, 180 s left; a whole pass's expansion is
  // 480 s, and its merges as the last level's against one expansion, a
  // pass's share: 240 s over two passes, 120 s
  now.done = 625;
  now.pass = 2;
  now.passes = 2;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 300000);
}

TEST_CASE("slide move estimate: a level made in parts", "[solve][sliding][pause]") {
  // the first of three passes, half through after 50 s; the last level, made
  // at once, expanded for 100 s and merged for 60 s: each pass expands for
  // 100 s and merges a third of the level, 20 s
  SlideMoveNow now;
  now.stage = SlideMoveStage::Expanding;
  now.cut = true;
  now.runningMs = 50000;
  now.pass = 1;
  now.passes = 3;
  now.done = 500;
  now.total = 1000;
  now.expandMs = 50000;
  now.same = SlideLevelSplit{.expandMs = 100000, .mergeMs = 60000, .passes = 1};
  SlideMoveEstimate est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 50000 + 20000 + 2 * (100000 + 20000));
  CHECK(est.leftFrom == SlideLeftFrom::Progress);

  // the last level made in three passes, this one at once: one expansion of
  // it took 100 s, and its merges are all this move's
  now.passes = 1;
  now.same = SlideLevelSplit{.expandMs = 300000, .mergeMs = 60000, .passes = 3};
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 50000 + 60000);

  // the second of three, half through after 55 s; the first took 100 s to
  // expand and 20 s to merge: what the move itself measured goes first
  now.pass = 2;
  now.passes = 3;
  now.expandMs = 55000;
  now.passesDone = 1;
  now.doneExpandMs = 100000;
  now.doneMergeMs = 20000;
  now.same = SlideLevelSplit{.expandMs = 100000, .mergeMs = 500000, .passes = 1};
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 55000 + 20000 + (110000 + 20000));
  CHECK(est.leftFrom == SlideLeftFrom::Progress);
  // too early in it to tell its rate: as long as the pass before it
  now.done = 10;
  now.expandMs = 2000;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 98000 + 20000 + (100000 + 20000));
  CHECK(est.leftFrom == SlideLeftFrom::Progress);

  // in the second pass's merges, a quarter through after 10 s: the first
  // pass's took 20 s, but these counts give 30 s more, and no less is told;
  // then the last pass, expanded as long as this one and merged as the
  // first was
  now.stage = SlideMoveStage::Merging;
  now.expandMs = 110000;
  now.phaseDone = 250;
  now.phaseTotal = 1000;
  now.phaseMs = 10000;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 30000 + (110000 + 20000));
  CHECK(est.leftFrom == SlideLeftFrom::Phase);
  // four fifths through after 10 s: the counts give 2.5 s more (the stages
  // of a merge not begun yet are not in them), the first pass's merges 10 s
  now.phaseDone = 800;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 10000 + (110000 + 20000));
  now.phaseDone = 250;
  // the last pass's merges, too early to tell: as long as the passes
  // before had them, less what has run
  now.pass = 3;
  now.passesDone = 2;
  now.doneMergeMs = 40000;
  now.cut = false;
  now.phaseDone = 5;
  now.phaseMs = 4000;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 16000);
  CHECK(est.leftFrom == SlideLeftFrom::Phase);
  CHECK(est.lostMs == 0);
}

TEST_CASE("slide move estimate: what follows a level's last pass", "[solve][sliding][pause]") {
  // the same end's last level, made at once: 100 s expanding, 50 s merging,
  // and 10 s more to its end (the tail). This move's one expansion takes
  // 240 s, 2.4 times that: 120 s of merges and a tail of 24 s
  SlideMoveNow now = expandingAtOnce();
  now.same.tailMs = 10000;
  SlideMoveEstimate est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 180000 + 120000 + 24000);
  CHECK(est.leftFrom == SlideLeftFrom::Progress);

  // made in three parts, each expanding for 100 s: the tail comes once,
  // after the last, as long as that level's
  now.runningMs = 50000;
  now.passes = 3;
  now.done = 500;
  now.expandMs = 50000;
  now.same = SlideLevelSplit{.expandMs = 100000, .mergeMs = 60000, .passes = 1, .tailMs = 9000};
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 50000 + 20000 + 2 * (100000 + 20000) + 9000);
  // that level made in three parts, this one at once: one expansion of it
  // took 100 s too
  now.passes = 1;
  now.same = SlideLevelSplit{.expandMs = 300000, .mergeMs = 60000, .passes = 3, .tailMs = 9000};
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 50000 + 60000 + 9000);

  // the wait for the merge into the visited sets, whole: the merges and
  // the tail
  now.stage = SlideMoveStage::Visited;
  now.done = 1000;
  now.expandMs = 100000;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 60000 + 9000);
  CHECK(est.leftFrom == SlideLeftFrom::Phase);

  // the last pass's merges of three, 4 s run; the two before took 20 s
  // each: 16 s of them, then the tail, which the passes done do not tell
  now.stage = SlideMoveStage::Merging;
  now.cut = false;
  now.pass = 3;
  now.passes = 3;
  now.passesDone = 2;
  now.doneExpandMs = 200000;
  now.doneMergeMs = 40000;
  now.phaseMs = 4000;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 16000 + 9000);
  CHECK(est.leftFrom == SlideLeftFrom::Phase);
  // merges past the time they were given: the tail is still to come
  now.phaseMs = 30000;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 9000);
  // no level of this end whole yet: the other end's tail
  now.other = now.same;
  now.same = SlideLevelSplit{};
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 9000);
  // neither: the merges are past their time and nothing says what follows
  // them: not known, never "nothing left"
  now.other = SlideLevelSplit{};
  est = slideMoveEstimate(now);
  CHECK_FALSE(est.leftMs.has_value());
  CHECK(est.leftFrom == SlideLeftFrom::None);
}

TEST_CASE("slide move estimate: the ends take turns", "[solve][sliding][pause]") {
  // the split of the end the move expands goes first: its merges took half
  // its expansion's time, the other end's twice
  SlideMoveNow now = expandingAtOnce();
  now.other = SlideLevelSplit{.expandMs = 100000, .mergeMs = 200000, .passes = 1};
  REQUIRE(slideMoveEstimate(now).leftMs.has_value());
  CHECK(*slideMoveEstimate(now).leftMs == 180000 + 120000);
  // no level of this end whole yet in the run: the other end's
  now.same = SlideLevelSplit{};
  SlideMoveEstimate est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 180000 + 480000);
  CHECK(est.leftFrom == SlideLeftFrom::Progress);
  // neither: the forecast, 400 s for the move, 180 s of them run; but never
  // less than the expansion left
  now.other = SlideLevelSplit{};
  now.forecastMs = 400000;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 220000);
  CHECK(est.leftFrom == SlideLeftFrom::Growth);
  now.forecastMs = 200000;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 180000);
  CHECK(est.leftFrom == SlideLeftFrom::Growth);
}

TEST_CASE("slide move estimate: from how far the part after the expansion has got",
          "[solve][sliding][pause]") {
  // the visited wait: the move expanded in 60 s, the merge into the visited
  // sets 40% through 100 s after it began: 150 s more, then the merges, half
  // the expansion's time
  SlideMoveNow now = expandingAtOnce();
  now.stage = SlideMoveStage::Visited;
  now.done = 1000;
  now.expandMs = 60000;
  now.visitedDone = 400;
  now.visitedTotal = 1000;
  now.visitedMs = 100000;
  SlideMoveEstimate est = slideMoveEstimate(now);
  CHECK(est.cut);
  CHECK(est.lostMs == 180000);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 150000 + 30000);
  CHECK(est.leftFrom == SlideLeftFrom::Phase);
  // that merge whole, the last blocks being flushed: the merges alone
  now.visitedDone = 0;
  now.visitedTotal = 0;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 30000);
  CHECK(est.leftFrom == SlideLeftFrom::Phase);
  // no split known and no forecast: the wait alone is no estimate
  now.visitedDone = 400;
  now.visitedTotal = 1000;
  now.same = SlideLevelSplit{};
  CHECK_FALSE(slideMoveEstimate(now).leftMs.has_value());
  // with a forecast that gives less than the wait: the wait
  now.forecastMs = 200000;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 150000);
  CHECK(est.leftFrom == SlideLeftFrom::Growth);

  // the last merge of a move made at once, a quarter through after 20 s:
  // the last level's merges were half its expansion's time, 30 s here, but
  // the counts give 60 s more, and no less is told
  now = expandingAtOnce();
  now.stage = SlideMoveStage::Merging;
  now.cut = false;
  now.phaseDone = 250;
  now.phaseTotal = 1000;
  now.phaseMs = 20000;
  est = slideMoveEstimate(now);
  CHECK_FALSE(est.cut);
  CHECK(est.lostMs == 0);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 60000);
  CHECK(est.leftFrom == SlideLeftFrom::Phase);
  // nine tenths through after 20 s: the counts alone would give 2 s (a
  // merge in stages counts a stage only once it begins), the last level's
  // split 10 s
  now.phaseDone = 900;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 10000);
  CHECK(est.leftFrom == SlideLeftFrom::Phase);
  // too early in it: as the last level's merges were, half its expansion's
  // 60 s, less the 3 s run
  now.phaseDone = 10;
  now.phaseMs = 3000;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 27000);
  CHECK(est.leftFrom == SlideLeftFrom::Phase);
  // a merge past what it was given, its counts too few to tell: not known
  // (not a time below 0, and not "nothing left" of a move under way)
  now.phaseMs = 4000;
  now.expandMs = 6000;
  est = slideMoveEstimate(now);
  CHECK_FALSE(est.leftMs.has_value());
  CHECK(est.leftFrom == SlideLeftFrom::None);
  // the first pass's merges of a move made in two, a quarter through after
  // 20 s: 60 s more by their counts; the second pass expands as long as the
  // first did and merges half the level, as the last level's merges were
  // against its expansion: 25 s
  now = expandingAtOnce();
  now.stage = SlideMoveStage::Merging;
  now.passes = 2;
  now.expandMs = 100000;
  now.phaseDone = 250;
  now.phaseTotal = 1000;
  now.phaseMs = 20000;
  est = slideMoveEstimate(now);
  CHECK(est.lostMs == 180000);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 60000 + 100000 + 25000);
  CHECK(est.leftFrom == SlideLeftFrom::Phase);
  // no level whole yet in this run: the merges' counts alone are no
  // estimate, but the forecast may not go below what they and the second
  // pass's expansion give
  now.same = SlideLevelSplit{};
  CHECK_FALSE(slideMoveEstimate(now).leftMs.has_value());
  now.forecastMs = 200000;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 60000 + 100000);
  CHECK(est.leftFrom == SlideLeftFrom::Growth);
  now.forecastMs = 500000;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 320000);
  CHECK(est.leftFrom == SlideLeftFrom::Growth);

  // the pass for the goal, half through after 10 s: the search ends with it
  now = expandingAtOnce();
  now.stage = SlideMoveStage::Goal;
  now.phaseDone = 500;
  now.phaseTotal = 1000;
  now.phaseMs = 10000;
  est = slideMoveEstimate(now);
  CHECK(est.cut);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 10000);
  CHECK(est.leftFrom == SlideLeftFrom::Phase);
  // too early in it, nothing is told: the forecast is of a level's making
  now.phaseDone = 5;
  now.forecastMs = 900000;
  CHECK_FALSE(slideMoveEstimate(now).leftMs.has_value());
}

TEST_CASE("slide move estimate: from the moves' growth, and a move past its forecast",
          "[solve][sliding][pause]") {
  // too early to tell the move's own rate: the forecast gives it 100 s, of
  // which 30 s have run
  SlideMoveNow now;
  now.stage = SlideMoveStage::Expanding;
  now.cut = true;
  now.runningMs = 30000;
  now.done = 10;
  now.total = 1000;
  now.expandMs = 3000;
  now.same = SlideLevelSplit{.expandMs = 100000, .mergeMs = 50000, .passes = 1};
  now.forecastMs = 100000;
  SlideMoveEstimate est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 70000);
  CHECK(est.leftFrom == SlideLeftFrom::Growth);
  CHECK(est.lostMs == 30000);
  // between two moves (the search saves itself, waits for its offload
  // folder): no move is under way, and no time to a move's end is told
  now.stage = SlideMoveStage::None;
  est = slideMoveEstimate(now);
  CHECK_FALSE(est.leftMs.has_value());
  CHECK(est.leftFrom == SlideLeftFrom::None);
  CHECK_FALSE(est.cut);
  CHECK(est.lostMs == 0);
  // a move already past its forecast before its counts say enough: not known
  now.stage = SlideMoveStage::Expanding;
  now.runningMs = 100000;
  CHECK_FALSE(slideMoveEstimate(now).leftMs.has_value());
  now.runningMs = 250000;
  est = slideMoveEstimate(now);
  CHECK_FALSE(est.leftMs.has_value());
  CHECK(est.leftFrom == SlideLeftFrom::None);
  CHECK(est.lostMs == 250000);
  // once they do, the move's own counts tell, whatever the forecast was
  now.done = 500;
  now.expandMs = 200000;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 200000 + 200000);
  CHECK(est.leftFrom == SlideLeftFrom::Progress);
  // times are held to a thousand years
  now.done = 20000000000ULL;
  now.total = 1000000000000ULL;
  now.expandMs = kForecastMaxMs;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == kForecastMaxMs);
}

// The threads' writing of their runs (as their share of the memory fills,
// and once the level is expanded) is time of the pass that expands nothing:
// it is told apart, so that the rate is the expansion's own, and what is
// left of the writing is told from what the level before wrote.
TEST_CASE("slide move estimate: the writing of what a pass reached", "[solve][sliding][pause]") {
  // 25% expanded in 60 s of expanding: 240 s, 180 s left. The end's last
  // level wrote for 20 s against 100 s of expanding: 48 s here, none of it
  // written yet. The merges, half the expansion's time: 120 s
  SlideMoveNow now = expandingAtOnce();
  now.same.writeMs = 20000;
  SlideMoveEstimate est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 180000 + 48000 + 120000);
  CHECK(est.leftFrom == SlideLeftFrom::Progress);
  // 30 s of it written already (the threads stood still meanwhile: the
  // expansion's rate is as before)
  now.writeMs = 30000;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 180000 + 18000 + 120000);
  // more written than the last level gives it: none left, never less
  now.writeMs = 60000;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 180000 + 120000);

  // every block expanded, in 240 s; the threads write what they hold, 30 s
  // of the 48 s so far: the time left goes on falling until the merges begin
  now.done = 1000;
  now.expandMs = 240000;
  now.writeMs = 30000;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 18000 + 120000);
  CHECK(est.leftFrom == SlideLeftFrom::Progress);
  now.writeMs = 47000;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 1000 + 120000);
  // (a level expanded in under 5 s is known as well: it is whole)
  now.expandMs = 2400;
  now.writeMs = 0;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 480 + 1200);

  // the second pass of two, half through after 50 s; the first expanded for
  // 100 s, wrote for 10 s and merged for 20 s: what the move itself
  // measured goes before the last level
  now = expandingAtOnce();
  now.same.writeMs = 90000;
  now.pass = 2;
  now.passes = 2;
  now.done = 500;
  now.expandMs = 50000;
  now.writeMs = 2000;
  now.passesDone = 1;
  now.doneExpandMs = 100000;
  now.doneWriteMs = 10000;
  now.doneMergeMs = 20000;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 50000 + 8000 + 20000);

  // a pass to come writes as long as this one: the first pass's merges of a
  // move made in two, a quarter through after 20 s (60 s more by their
  // counts); the pass expanded for 100 s and wrote for 10 s, and the second
  // merges 25 s
  now = expandingAtOnce();
  now.stage = SlideMoveStage::Merging;
  now.passes = 2;
  now.expandMs = 100000;
  now.writeMs = 10000;
  now.phaseDone = 250;
  now.phaseTotal = 1000;
  now.phaseMs = 20000;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 60000 + (100000 + 10000) + 25000);
  CHECK(est.leftFrom == SlideLeftFrom::Phase);

  // beside the wait for the merge into the visited sets: the move expanded
  // in 60 s, 2 s of 12 s written; the merge beside it 150 s from its end,
  // then 30 s of merges
  now = expandingAtOnce();
  now.same.writeMs = 20000;
  now.stage = SlideMoveStage::Visited;
  now.done = 1000;
  now.expandMs = 60000;
  now.writeMs = 2000;
  now.visitedDone = 400;
  now.visitedTotal = 1000;
  now.visitedMs = 100000;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 150000 + 30000);
  CHECK(est.leftFrom == SlideLeftFrom::Phase);
  // that merge whole: the writing is what the move waits for
  now.visitedDone = 0;
  now.visitedTotal = 0;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 10000 + 30000);

  // no level whole yet in the session: the writing as this pass has had it
  // so far (6 s in a quarter of the level: 24 s), which with the expansion
  // left is the least any other basis may tell
  now = expandingAtOnce();
  now.same = SlideLevelSplit{};
  now.writeMs = 6000;
  now.runningMs = 66000;
  CHECK_FALSE(slideMoveEstimate(now).leftMs.has_value());
  now.forecastMs = 200000;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 180000 + 18000);
  CHECK(est.leftFrom == SlideLeftFrom::Growth);
  now.forecastMs = 1000000;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 934000);
}

// In a move's first seconds, before its own counts say enough: what the
// last whole level of the same end took, by the sizes of the two levels.
TEST_CASE("slide move estimate: from the last level's time and the levels' sizes",
          "[solve][sliding][pause]") {
  // 3 s into a move of 1,000 arrangements; the end's last level, of 500,
  // took 100 s to expand, 20 s to write, 50 s to merge and 10 s more: 180 s,
  // so 360 s for this one. The forecast (from how the moves' times grow,
  // which takes in what the search does between two moves) is not asked
  SlideMoveNow now;
  now.stage = SlideMoveStage::Expanding;
  now.cut = true;
  now.runningMs = 3000;
  now.done = 10;
  now.total = 1000;
  now.expandMs = 3000;
  now.same = SlideLevelSplit{.expandMs = 100000, .mergeMs = 50000, .passes = 1, .tailMs = 10000,
                             .writeMs = 20000, .level = 500};
  now.forecastMs = 100000;
  SlideMoveEstimate est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 357000);
  CHECK(est.leftFrom == SlideLeftFrom::Growth);
  CHECK(est.lostMs == 3000);
  // made in two passes: the level is expanded and written twice
  now.passes = 2;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 2 * (240000 + 60000) - 3000);
  now.passes = 1;
  // no level of this end whole yet: the other end's
  now.other = SlideLevelSplit{.expandMs = 100000, .mergeMs = 50000, .passes = 1, .tailMs = 10000,
                              .writeMs = 20000, .level = 250};
  now.same = SlideLevelSplit{};
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 717000);
  CHECK(est.leftFrom == SlideLeftFrom::Growth);
  // a move past what that gives it before its counts say enough: not known,
  // whatever the forecast says
  now.runningMs = 720000;
  now.forecastMs = 900000;
  est = slideMoveEstimate(now);
  CHECK_FALSE(est.leftMs.has_value());
  CHECK(est.lostMs == 720000);
  // once its counts tell, they do: 2% after 5 s of expanding, 250 s; 50 s of
  // writing; 125 s of merges and a tail of 25 s
  now.runningMs = 5000;
  now.done = 20;
  now.expandMs = 5000;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 245000 + 50000 + 125000 + 25000);
  CHECK(est.leftFrom == SlideLeftFrom::Progress);
}

// A move still under way is never told as having nothing left (Audit A of
// the plan, finding 2e: "0 ms left, from the phase" for the last seconds of
// a move whose merges had outrun the last level's).
TEST_CASE("slide move estimate: a move under way never has nothing left",
          "[solve][sliding][pause]") {
  // the last merge of a move made at once: the same end's last level took
  // 100 s to expand and 50 s to merge, this one expanded in 100 s, and its
  // merges have run 80 s, their counts not told
  SlideMoveNow now;
  now.stage = SlideMoveStage::Merging;
  now.cut = false;
  now.runningMs = 200000;
  now.done = 1000;
  now.total = 1000;
  now.expandMs = 100000;
  now.same = SlideLevelSplit{.expandMs = 100000, .mergeMs = 50000, .passes = 1};
  now.phaseMs = 80000;
  SlideMoveEstimate est = slideMoveEstimate(now);
  CHECK_FALSE(est.leftMs.has_value());
  CHECK(est.leftFrom == SlideLeftFrom::None);
  // nor by the levels' sizes, which the move is past too
  now.same.level = 1000;
  CHECK_FALSE(slideMoveEstimate(now).leftMs.has_value());
  // a larger level than the last: that still gives it time
  now.same.level = 500;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 100000);
  CHECK(est.leftFrom == SlideLeftFrom::Growth);
  // the merges' counts whole between two of their stages: nothing they say
  now.same.level = 0;
  now.phaseDone = 1000;
  now.phaseTotal = 1000;
  CHECK_FALSE(slideMoveEstimate(now).leftMs.has_value());
  // a forecast above the move's time is what is left to go by
  now.forecastMs = 230000;
  est = slideMoveEstimate(now);
  REQUIRE(est.leftMs.has_value());
  CHECK(*est.leftMs == 30000);
  CHECK(est.leftFrom == SlideLeftFrom::Growth);
  // under a millisecond is nothing
  now.forecastMs = 200000;
  CHECK_FALSE(slideMoveEstimate(now).leftMs.has_value());

  // the expansion and its writing done, no merges and no tail known of the
  // last level (it merged in no time): not "0 ms from the progress"
  now = SlideMoveNow{};
  now.stage = SlideMoveStage::Expanding;
  now.cut = false;
  now.runningMs = 100000;
  now.done = 1000;
  now.total = 1000;
  now.expandMs = 100000;
  now.same = SlideLevelSplit{.expandMs = 100000, .mergeMs = 0, .passes = 1};
  CHECK_FALSE(slideMoveEstimate(now).leftMs.has_value());

  // the pass for the goal through its counts, the arrangement not found yet
  now = SlideMoveNow{};
  now.stage = SlideMoveStage::Goal;
  now.cut = true;
  now.runningMs = 100000;
  now.phaseDone = 1000;
  now.phaseTotal = 1000;
  now.phaseMs = 10000;
  now.forecastMs = 900000;
  est = slideMoveEstimate(now);
  CHECK_FALSE(est.leftMs.has_value());
  CHECK(est.lostMs == 100000);
}

TEST_CASE("slide forecast: the time the forecast gives the next move", "[solve][sliding][pause]") {
  // doubling: the move after 3200 ms takes 6400
  CHECK(slideNextLevelMs({100, 200, 400, 800, 1600, 3200}) == 6400);
  // as the forecast's own first row has it, a move on
  const std::vector<std::uint64_t> times{100, 200, 400, 800};
  const SlideForecast f = slideForecast(times, 0);
  REQUIRE(!f.estimates.empty());
  CHECK(f.estimates.front().depth == 5);
  CHECK(f.estimates.front().levelMs == slideNextLevelMs(times));
  // not raised to the time the move has run, as the forecast's rows are
  CHECK(slideForecast(times, 5000).estimates.front().levelMs == 5000);
  // untimed moves since the newest timed one: the growth once for each
  CHECK(slideNextLevelMs({1000, 2000, sl::kUntimedMs, sl::kUntimedMs}) == 16000);
  // no growth, no forecast: no moves, one, none long enough to time, untimed
  CHECK(slideNextLevelMs({}) == 0);
  CHECK(slideNextLevelMs({500}) == 0);
  CHECK(slideNextLevelMs({3, 5, 9}) == 0);
  CHECK(slideNextLevelMs({sl::kUntimedMs, sl::kUntimedMs, sl::kUntimedMs}) == 0);
}
