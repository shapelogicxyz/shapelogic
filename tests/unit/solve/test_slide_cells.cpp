// SPDX-License-Identifier: GPL-3.0-or-later
// The cell model of a slide search's board and its 64-bit rank
// (shapelogic/solve/slide_cells.h; docs/SLIDE-EFFICIENCY-PLAN.md, stage 5):
// which boards have one, and on those every arrangement has a rank of its
// own that gives it back.
#include "sliding_test_helpers.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using namespace sl;
using namespace sl::test;

namespace {

SlideSearch cellSearch(SlidePacking packing = SlidePacking::Auto) {
  SlideSearch s;
  s.nested = true;
  s.grid = 3;
  s.packing = packing;
  return s;
}

// Every arrangement asked for has a rank of its own that gives it back.
void checkRanks(const SlideRankCheck& c) {
  INFO(c.why);
  REQUIRE(c.modeled);
  CHECK(c.complete);
  CHECK(c.arrangements >= 1);
  CHECK(c.refused == 0);
  CHECK(c.wrong == 0);
  CHECK(c.shared == 0);
  CHECK(c.bits <= 64);
  CHECK(c.relaxedBits <= c.bits);
  CHECK(c.startRank.has_value());
}

}  // namespace

TEST_CASE("sliding: every arrangement of a cell board has a rank of its own",
          "[sliding][cells]") {
  std::uint64_t every = 0;
  std::uint64_t reached = 0;
  for (std::uint64_t seed = 1; seed <= 40; seed++) {
    const GridBoard g = cellBoard(seed, false);
    INFO("seed " << seed);
    // every arrangement of the pieces at their stops, the stops apart (as
    // from both ends) and with loose stops (as from the start alone)
    SlideRankSet all;
    all.every = true;
    for (const bool loose : {false, true}) {
      INFO("loose " << loose);
      all.looseStops = loose;
      const SlideRankCheck c = checkCellRanks(g.puz, g.pr(), *g.start, cellSearch(), all);
      checkRanks(c);
      every += c.arrangements;
    }
    // what the moves reach from the start, in a key of a code a piece and
    // with the copies packed
    for (const SlidePacking packing : {SlidePacking::Never, SlidePacking::Always}) {
      const SlideRankCheck c =
          checkCellRanks(g.puz, g.pr(), *g.start, cellSearch(packing), SlideRankSet{});
      checkRanks(c);
      reached += c.arrangements;
    }
  }
  CHECK(every > 50000);
  CHECK(reached > 10000);
}

TEST_CASE("sliding: the arrangements a search reaches from either end of a cell board have ranks",
          "[sliding][cells]") {
  for (std::uint64_t seed = 1; seed <= 6; seed++) {
    const GridBoard g = cellBoard(seed, true);
    INFO("seed " << seed);
    SlideRankSet ends;
    ends.fromGoal = SlideRankSet::kAllMoves;
    const SlideRankCheck all = checkCellRanks(g.puz, g.pr(), *g.start, cellSearch(), ends);
    checkRanks(all);
    CHECK(all.fromGoal);
    // to a depth from each end, as a search from both ends goes
    ends.fromStart = 3;
    ends.fromGoal = 2;
    const SlideRankCheck some = checkCellRanks(g.puz, g.pr(), *g.start, cellSearch(), ends);
    checkRanks(some);
    CHECK(some.fromGoal);
    CHECK(some.arrangements <= all.arrangements);
  }
}

// The numbering is what a ranked key will be saved as, so it is pinned:
// blocks of several cells most significant, the permutation of the others,
// each small piece's cell, each empty cell's stop.
TEST_CASE("sliding: a cell board's rank numbers its arrangements in a fixed order",
          "[sliding][cells]") {
  SECTION("a block of one cell and a domino in two cells") {
    // the block's pocket opens to the left; the domino stops at (0, 1) and
    // (1, 1) of a cell
    const GridBoard a = gridBoardOf(6, 3, {kOpenLeft, kDomino},
                                    {{0, 0, -1, -1, true}, {4, 1, -1, -1, false}});
    const SlideRankCheck c = checkCellRanks(a.puz, a.pr(), *a.start, cellSearch(), {});
    checkRanks(c);
    // 2 orders of the block and the empty cell, 2 cells for the domino, 3
    // values for the empty cell (no domino, at either stop)
    CHECK(c.count == 12);
    CHECK(c.bits == 4);
    CHECK(c.relaxedBits == 2);
    // the block first, the domino in cell 1 at its second stop there
    CHECK(c.startRank == std::optional<std::uint64_t>{((0 * 2 + 0) * 2 + 1) * 3 + 2});
    // the block in cell 1, the domino in cell 0 at its second stop there
    const GridBoard b = gridBoardOf(6, 3, {kOpenLeft, kDomino},
                                    {{3, 0, -1, -1, true}, {1, 1, -1, -1, false}});
    const SlideRankCheck d = checkCellRanks(b.puz, b.pr(), *b.start, cellSearch(), {});
    checkRanks(d);
    CHECK(d.startRank == std::optional<std::uint64_t>{((0 * 2 + 1) * 2 + 0) * 3 + 2});
  }
  SECTION("a heart of two cells and a domino in three cells") {
    const GridBoard g =
        gridBoardOf(9, 3, {heartCells(), kDomino}, {{3, 0, -1, -1, true}, {1, 1, -1, -1, false}});
    const SlideRankCheck c = checkCellRanks(g.puz, g.pr(), *g.start, cellSearch(), {});
    checkRanks(c);
    // 2 places of the heart, 1 order of the cell left, 3 cells for the
    // domino, 3 values for the empty cell
    CHECK(c.count == 18);
    CHECK(c.bits == 5);
    // the heart at its second place, the domino in cell 0 at its second stop
    CHECK(c.startRank == std::optional<std::uint64_t>{((1 * 1 + 0) * 3 + 0) * 3 + 2});
  }
}

TEST_CASE("sliding: boards that are not made of cells have no cell model", "[sliding][cells]") {
  const auto why = [](const Puzzle& puz, const Problem& pr, const Assembly& start, int grid) {
    SlideSearch s = cellSearch();
    s.grid = grid;
    const SlideRankCheck c = checkCellRanks(puz, pr, start, s, {});
    CHECK_FALSE(c.modeled);
    return c.why;
  };
  SECTION("Klotski") {
    const SlideFixture f = slideFixture(4, 5, kKlotski);
    CHECK(why(f.puz, f.pr(), *f.start, 0).find("no grid") != std::string::npos);
    // on a grid of 2 the upright pieces lie across the cells
    CHECK(why(f.puz, f.pr(), *f.start, 2).find("lies across cells") != std::string::npos);
  }
  SECTION("the boards of decision 0033's tests") {
    // their unit pieces stop at both ends of a cell's middle row
    for (const std::uint64_t seed : kHeartSeeds) {
      const GridBoard g = heartBoard(seed);
      CHECK(why(g.puz, g.pr(), *g.start, 3).find("small pieces, fit one cell together") !=
            std::string::npos);
    }
  }
  SECTION("a piece across two cells") {
    const GridBoard g = gridBoardOf(6, 3, {kDomino}, {{2, 1, -1, -1, false}});
    CHECK(why(g.puz, g.pr(), *g.start, 3) == "piece 1 lies across cells of the grid");
  }
  SECTION("two blocks that fit one cell together") {
    // opposite corners of a cell each: both fill the whole cell's box
    const GridBoard g = gridBoardOf(6, 3, {{{0, 0}, {2, 2}}, {{2, 0}, {0, 2}}},
                                    {{0, 0, -1, -1, true}, {3, 0, -1, -1, true}});
    CHECK(why(g.puz, g.pr(), *g.start, 3) == "piece 1 and piece 2, blocks, fit one cell together");
  }
  SECTION("two small pieces that fit one cell together") {
    // the units of cupsAndUnits stop at (1, 0) and (0, 1) of a cell
    const GridBoard g = cupsAndUnits(true);
    CHECK(why(g.puz, g.pr(), *g.start, 3).find("small pieces, fit one cell together") !=
          std::string::npos);
  }
  SECTION("a small piece with two stops in a block's pocket") {
    // a cup open at the top, two deep, and a unit that stops in both
    const GridBoard g = gridBoardOf(6, 3, {blockWithout({{1, 0}, {1, 1}}), {{0, 0}}},
                                    {{0, 0, -1, -1, true}, {1, 0, 4, 1, false}});
    CHECK(why(g.puz, g.pr(), *g.start, 3) == "piece 2 has two stops in a cell of piece 1");
  }
  SECTION("more cells than 64") {
    const GridBoard g = gridBoardOf(30, 24, {kDomino}, {{0, 1, -1, -1, false}});
    CHECK(why(g.puz, g.pr(), *g.start, 3) == "the board has more than 64 cells");
  }
  SECTION("too many arrangements for 64 bits") {
    // thirty dominoes in 64 cells: 64^30 ways to put them
    std::vector<BoardCells> shapes;
    std::vector<GridBoard::Place> places;
    for (int c = 0; c < 30; c++) {
      shapes.push_back(kDomino);
      places.push_back({3 * (c % 8), 3 * (c / 8) + 1, -1, -1, false});
    }
    const GridBoard g = gridBoardOf(24, 24, shapes, places);
    CHECK(why(g.puz, g.pr(), *g.start, 3) == "the arrangements number more than 2^64");
  }
}

namespace {

// What the cell boards searched with and without ranked keys came to.
struct RankedTally {
  int compared = 0;
  int ranked = 0;
  int found = 0;
  int fromGoal = 0;
  int halves = 0;
  unsigned int longest = 0;
};

// A start searched in the keys it has and in ranked keys (SlideSettings::
// ranked), on `threads` threads: the same levels, level for level, the same
// arrangements visited and the same outcome; a path of as many moves, each
// step a slide. Whether the ranked search had ranked keys is told; one
// without them says why.
void compareRanked(const GridBoard& g, const SlideSearch& base, unsigned int threads,
                   RankedTally& t) {
  INFO("threads " << threads << ", window " << base.window);
  SlideSearch plain = base;
  plain.threads = threads;
  LevelSizes plainLevels;
  plainLevels.watch(plain);
  const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, plain);
  // (a start at its goal is no search)
  if (plain.outcome == SlideOutcome::Memory || plain.keyWidth == 0) {
    return;
  }
  SlideSearch ranked = base;
  ranked.threads = threads;
  ranked.ranked = true;
  LevelSizes rankedLevels;
  rankedLevels.watch(ranked);
  const std::optional<Separation> made = findSlidePath(g.puz, g.pr(), *g.start, ranked);
  t.compared++;
  CHECK_FALSE(plain.rankedKeys);
  CHECK(plain.unrankedWhy.empty());
  // (a search with loose stops goes from the start alone: never ranked)
  CHECK_FALSE((ranked.rankedKeys && ranked.looseStops));
  if (ranked.looseStops) {
    CHECK(ranked.unrankedWhy.find("loose stops") != std::string::npos);
  }
  if (ranked.rankedKeys) {
    t.ranked++;
    CHECK(ranked.keyWidth == 64);
    CHECK(ranked.keyBits <= 64);
    CHECK_FALSE(ranked.packedKeys);
    CHECK(ranked.unrankedWhy.empty());
  } else {
    CHECK_FALSE(ranked.unrankedWhy.empty());
    CHECK(ranked.keyWidth == plain.keyWidth);
  }
  CHECK(rankedLevels.lines == plainLevels.lines);
  CHECK(ranked.visited == plain.visited);
  CHECK(ranked.oneWayRepeats == plain.oneWayRepeats);
  CHECK(ranked.outcome == plain.outcome);
  REQUIRE(made.has_value() == path.has_value());
  t.fromGoal += plainLevels.fromGoal() ? 1 : 0;
  t.halves += ranked.meeting.has_value() ? 1 : 0;
  if (path) {
    CHECK(made->getMoves() == path->getMoves());
    checkGridPath(g, *made);
    t.found++;
    t.longest = std::max(t.longest, made->getMoves());
  }
}

}  // namespace

// Ranked keys in the level search (docs/SLIDE-EFFICIENCY-PLAN.md, stage 6):
// the same search in another key, so the same levels, level for level, from
// either end, with every level kept or a window of them (whose path is made
// of two halves, each ranked too).
TEST_CASE("sliding: ranked keys search a cell board level for level as its own keys do",
          "[sliding][cells][parallel]") {
  RankedTally t;
  const auto bothWays = [&t](const GridBoard& g) {
    for (const unsigned int window : {0U, 3U}) {
      SlideSearch base = nestedSearch(3);
      base.window = window;
      for (const unsigned int threads : {1U, 3U}) {
        compareRanked(g, base, threads, t);
      }
    }
  };
  for (std::uint64_t seed = 1; seed <= 30; seed++) {
    INFO("seed " << seed);
    // a goal for every piece, which the board may not reach
    bothWays(cellBoard(seed, true));
    // and every piece's goal where a path from the start leaves it
    const GridBoard some = cellBoard(seed, false);
    SlideSearch one = nestedSearch(3);
    one.oneEnd = true;
    one.gridStopsApart = true;
    const std::optional<Separation> path = findSlidePath(some.puz, some.pr(), *some.start, one);
    if (path && path->getMoves() >= 2) {
      INFO("with every piece's goal where its path ends");
      bothWays(endAsGoal(some, *path));
    }
  }
  WARN("ranked, both ends: " << t.compared << " compared, " << t.ranked << " ranked, " << t.found
                             << " paths, " << t.fromGoal << " from the goal too, " << t.halves
                             << " made of halves, longest " << t.longest);
  CHECK(t.ranked == t.compared);
  CHECK(t.fromGoal > t.compared / 2);
  CHECK(t.found >= 20);
  CHECK(t.halves >= 8);
  CHECK(t.longest >= 12);

  // goals for some pieces only: the stops apart from the start alone
  // (ranked, the goal no single arrangement, so told from the positions),
  // and loose stops (never ranked: the search goes on in its own keys)
  RankedTally apart;
  RankedTally loose;
  for (std::uint64_t seed = 1; seed <= 30; seed++) {
    INFO("seed " << seed << ", goals for some pieces");
    const GridBoard g = cellBoard(seed, false);
    SlideSearch stopsApart = nestedSearch(3);
    stopsApart.gridStopsApart = true;
    compareRanked(g, stopsApart, 2, apart);
    compareRanked(g, nestedSearch(3), 2, loose);
  }
  WARN("ranked, from the start alone: " << apart.compared << " compared, " << apart.found
                                        << " paths; loose stops: " << loose.compared
                                        << " compared, " << loose.ranked << " ranked");
  CHECK(apart.ranked == apart.compared);
  CHECK(apart.found >= 3);
  // (a board whose every piece has a goal goes from both ends, ranked)
  CHECK(loose.ranked < loose.compared / 2);

  // a board without a cell model: its own keys, and why
  const SlideFixture k = slideFixture(4, 5, kKlotski);
  SlideSearch klotski;
  klotski.ranked = true;
  const std::optional<Separation> path = findSlidePath(k.puz, k.pr(), *k.start, klotski);
  REQUIRE(path.has_value());
  CHECK(path->getMoves() == 81);
  CHECK_FALSE(klotski.rankedKeys);
  CHECK(klotski.unrankedWhy == "the board has no grid of cells (optimized paths)");
}
