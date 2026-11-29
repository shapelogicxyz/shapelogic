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

// The pieces of the cell boards, on a grid of 3: blocks of one cell, whole
// or with a pocket open to the left or to the right in the middle row; a
// "heart" of two cells side by side with a pocket open to each side; and
// dominoes lying in the middle row of a cell, which fit those pockets and
// of which any two in one cell lie on one another.
const BoardCells kOpenLeft = blockWithout({{0, 1}, {1, 1}});
const BoardCells kOpenRight = blockWithout({{1, 1}, {2, 1}});
const BoardCells kDomino = {{0, 0}, {1, 0}};

BoardCells heartCells() {
  BoardCells cells;
  for (int y = 0; y < 3; y++) {
    for (int x = 0; x < 6; x++) {
      if (y != 1 || (x >= 2 && x <= 3)) {
        cells.emplace_back(x, y);
      }
    }
  }
  return cells;
}

// A board made from `seed` that has a cell model: two or three cells
// across, one or two down; up to two hearts, blocks of one cell in all but
// one or two of the cells left, one to three dominoes where they fit. The
// goals come from a second layout made the same way: with `goals` every
// piece has one (so the goal is one arrangement and the search can run
// from it), else half of them (so that some pieces are copies of one
// another and some not).
GridBoard cellBoard(std::uint64_t seed, bool goals) {
  std::uint64_t x = seed * 0x9e3779b97f4a7c15ULL + 88172645463325252ULL;
  auto rnd = [&x](int n) {
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    return static_cast<int>((x >> 11) % static_cast<std::uint64_t>(n));
  };
  const int cw = 2 + rnd(2);
  const int ch = 1 + rnd(2);
  const int W = 3 * cw;
  const int H = 3 * ch;
  const int hearts = std::min(rnd(3), ch * (cw / 2));
  const int blocks = std::max(0, cw * ch - 2 * hearts - 1 - rnd(2));
  const int dominoes = 1 + rnd(3);
  const std::vector<BoardCells> kinds = {blockWithout({}), kOpenLeft, kOpenRight};
  std::vector<BoardCells> shapes(static_cast<std::size_t>(hearts), heartCells());
  for (int b = 0; b < blocks; b++) {
    shapes.push_back(kinds[static_cast<std::size_t>(rnd(3))]);
  }
  shapes.insert(shapes.end(), static_cast<std::size_t>(dominoes), kDomino);

  // a layout: the hearts in two cells side by side, the blocks in a cell
  // each, the dominoes where they fit (negative: nowhere)
  const auto layout = [&](std::vector<std::pair<int, int>>& at) {
    std::vector<int> cellUsed(static_cast<std::size_t>(cw * ch), 0);
    std::vector<int> occ(static_cast<std::size_t>(W * H), 0);
    at.assign(shapes.size(), {-1, -1});
    for (std::size_t i = 0; i < shapes.size(); i++) {
      const bool heart = i < static_cast<std::size_t>(hearts);
      const bool block = i < static_cast<std::size_t>(hearts + blocks);
      for (int tries = 0; tries < 50 && at[i].first < 0; tries++) {
        const int cx = rnd(heart ? cw - 1 : cw);
        const int cy = rnd(ch);
        const auto cell = static_cast<std::size_t>(cy * cw + cx);
        if (block && (cellUsed[cell] != 0 || (heart && cellUsed[cell + 1] != 0))) {
          continue;
        }
        const int px = 3 * cx + (block ? 0 : rnd(2));
        const int py = 3 * cy + (block ? 0 : 1);
        bool fits = true;
        for (const std::pair<int, int> c : shapes[i]) {
          fits = fits && px + c.first < W && py + c.second < H &&
                 occ[static_cast<std::size_t>((py + c.second) * W + px + c.first)] == 0;
        }
        if (!fits) {
          continue;
        }
        for (const std::pair<int, int> c : shapes[i]) {
          occ[static_cast<std::size_t>((py + c.second) * W + px + c.first)] = 1;
        }
        if (block) {
          cellUsed[cell] = 1;
          cellUsed[heart ? cell + 1 : cell] = 1;
        }
        at[i] = {px, py};
      }
    }
  };
  std::vector<std::pair<int, int>> from;
  std::vector<std::pair<int, int>> to;
  layout(from);
  layout(to);
  std::vector<BoardCells> placed;
  std::vector<GridBoard::Place> places;
  for (std::size_t i = 0; i < shapes.size(); i++) {
    if (from[i].first < 0 || (goals && to[i].first < 0)) {
      continue;
    }
    const bool goal = to[i].first >= 0 && (goals || rnd(2) == 0);
    placed.push_back(shapes[i]);
    places.push_back({from[i].first, from[i].second, goal ? to[i].first : -1,
                      goal ? to[i].second : -1, i < static_cast<std::size_t>(hearts + blocks)});
  }
  return gridBoardOf(W, H, placed, places);
}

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
