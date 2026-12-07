// SPDX-License-Identifier: GPL-3.0-or-later
// The cell model of a slide search's board and its 64-bit rank
// (shapelogic/solve/slide_cells.h; docs/PLAN_FINISHED/SLIDE-EFFICIENCY-PLAN.md, stage 5):
// which boards have one, and on those every arrangement has a rank of its
// own that gives it back; the searches in ranked keys (stage 6), of the
// relaxed puzzle (stage 7), and its path replayed on the board (stage 8);
// a full search carried on as the relaxed puzzle's, its claims checked on
// small boards (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 1).
#include "sliding_test_helpers.h"

#include "shapelogic/io/puzzle_file.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <optional>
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
  // in ranked keys by default (SlideSettings::rankedDefault)
  int byDefault = 0;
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
  // Ranked keys where they fit, not asked for by name (SlideSettings::
  // rankedDefault; docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 11): the ranked
  // search, under its name, where the search goes from both ends; else the
  // search in the keys it has, under the name it has. The same levels
  // either way.
  {
    SlideSearch byDefault = base;
    byDefault.threads = threads;
    byDefault.rankedDefault = true;
    LevelSizes defaultLevels;
    defaultLevels.watch(byDefault);
    const std::optional<Separation> third = findSlidePath(g.puz, g.pr(), *g.start, byDefault);
    CHECK(defaultLevels.lines == plainLevels.lines);
    CHECK(byDefault.visited == plain.visited);
    CHECK(byDefault.outcome == plain.outcome);
    REQUIRE(third.has_value() == path.has_value());
    if (third) {
      CHECK(third->getMoves() == path->getMoves());
    }
    SlideSearch defaultNamed = base;
    defaultNamed.rankedDefault = true;
    SlideSearch rankedNamed = base;
    rankedNamed.ranked = true;
    const std::string name = searchName(g.puz, g.pr(), *g.start, defaultNamed).folder;
    if (byDefault.rankedKeys) {
      // (a search from both ends, though its goal end may never have had
      // its turn: the start end ran out, or met the goal itself)
      CHECK(ranked.rankedKeys);
      CHECK(name == searchName(g.puz, g.pr(), *g.start, rankedNamed).folder);
      t.byDefault++;
    } else {
      CHECK(name == searchName(g.puz, g.pr(), *g.start, base).folder);
      // (never left out where the ranked search went from the goal too)
      CHECK_FALSE((ranked.rankedKeys && rankedLevels.fromGoal()));
    }
  }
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

// Ranked keys in the level search (docs/PLAN_FINISHED/SLIDE-EFFICIENCY-PLAN.md, stage 6):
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
  // by default: every one of them, a goal for every piece (from both ends)
  CHECK(t.byDefault == t.compared);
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
  // by default: only those, where asked for by name the search from the
  // start alone with the stops apart is ranked too
  CHECK(apart.byDefault >= apart.fromGoal);
  CHECK(apart.byDefault < apart.ranked);
  CHECK(loose.byDefault == loose.ranked);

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

namespace {

// The relaxed moves are exactly the relaxed puzzle's, both ways.
void checkRelaxedMoves(const SlideRelaxedCheck& c) {
  INFO(c.why);
  REQUIRE(c.checked);
  CHECK(c.relaxed >= 1);
  CHECK(c.relaxed <= c.arrangements);
  CHECK(c.notOfTheBoard == 0);
  CHECK(c.missingOfTheBoard == 0);
  CHECK(c.backMissing == 0);
  CHECK(c.backExtra == 0);
  CHECK(c.wronglyTwoWay == 0);
  CHECK(c.needlesslyOneWay == 0);
  CHECK(c.toldTwice == 0);
  CHECK(c.looseCompared == c.relaxed);
  CHECK(c.looseDiffer == 0);
}

// What the exhaustive checks of the relaxed moves came to.
struct RelaxedMoves {
  int boards = 0;
  std::uint64_t arrangements = 0;
  std::uint64_t relaxed = 0;
  std::uint64_t moves = 0;
  std::uint64_t oneWay = 0;
  std::uint64_t oneWayBack = 0;

  void add(const GridBoard& g, int grid) {
    const SlideRelaxedCheck c =
        checkSlideRelaxed(g.puz, g.pr(), *g.start, nestedSearch(grid), 400000);
    checkRelaxedMoves(c);
    boards++;
    arrangements += c.arrangements;
    relaxed += c.relaxed;
    moves += c.moves;
    oneWay += c.oneWay;
    oneWayBack += c.oneWayBack;
  }
};

}  // namespace

// The relaxed puzzle (docs/PLAN_FINISHED/SLIDE-EFFICIENCY-PLAN.md, stage 7): over every
// relaxed arrangement of small cell boards, the relaxed moves are the moves
// of the arrangements each stands for (the board's own, every stop told
// apart), the moves made backwards are those moves the other way, none
// missing and none extra, and a move is told one-way exactly when no move
// undoes it. The search with loose stops, relaxed, is a third opinion.
TEST_CASE("sliding: the relaxed moves of a cell board are its own, made both ways",
          "[sliding][cells][relaxed]") {
  RelaxedMoves t;
  for (std::uint64_t seed = 1; seed <= 16; seed++) {
    INFO("seed " << seed);
    t.add(cellBoard(seed, true), 3);
  }
  // a small "1 to 8 Heart": cups, a heart of two cells, small pieces with
  // three stops in a cell; and with the cups copies of one piece and the
  // small pieces of another (the two smallest of its four kinds of board)
  t.add(miniHeartBoard(3, 0), 6);
  t.add(miniHeartBoard(6, 0, true), 6);
  // a small piece whose two stops in a cell share no cell of the board: a
  // block comes over it, or not, by where it is
  t.add(twoStopUnitBoard(false), 3);
  // a block with a piece in its pocket beside a small piece whose stops
  // share no cell: slid over that piece's cell, the group stands where no
  // arrangement has it (checkpoint B, finding 2: the mover asserted there)
  t.add(groupOverLooseBoard(), 3);
  WARN("relaxed moves: " << t.boards << " boards, " << t.arrangements << " arrangements, "
                         << t.relaxed << " relaxed, " << t.moves << " moves, " << t.oneWay
                         << " one-way, " << t.oneWayBack << " one-way backwards");
  CHECK(t.boards == 20);
  CHECK(t.relaxed < t.arrangements);
  CHECK(t.oneWay > 100);
  CHECK(t.oneWayBack > 100);
}

TEST_CASE("sliding: the relaxed moves of more cell boards are their own, made both ways",
          "[sliding][cells][relaxed][slow]") {
  RelaxedMoves t;
  for (std::uint64_t seed = 17; seed <= 60; seed++) {
    INFO("seed " << seed);
    t.add(cellBoard(seed, true), 3);
  }
  // the small hearts of each of the four kinds (two or three cups, two or
  // three small pieces), with and without copies
  for (const std::uint64_t seed : {1U, 3U, 4U, 6U}) {
    INFO("mini heart, seed " << seed);
    t.add(miniHeartBoard(seed, 0), 6);
    t.add(miniHeartBoard(seed, 0, true), 6);
  }
  WARN("relaxed moves: " << t.boards << " boards, " << t.arrangements << " arrangements, "
                         << t.relaxed << " relaxed, " << t.moves << " moves, " << t.oneWay
                         << " one-way, " << t.oneWayBack << " one-way backwards");
  CHECK(t.boards == 52);
  CHECK(t.arrangements > 150000);
  CHECK(t.oneWay > 1200);
  CHECK(t.oneWayBack > 1200);
}

namespace {

// The relaxed moves of the pocket boards of these seeds (pocketBoard),
// checked exhaustively where the board has a relaxed search and no more
// than `limit` arrangements; how many were, and how many were refused for a
// block that goes round a small piece's cell.
void sweepPocketBoards(std::uint64_t from, std::uint64_t to, std::uint64_t limit, RelaxedMoves& t,
                       int& round) {
  for (std::uint64_t seed = from; seed <= to; seed++) {
    INFO("pocket board, seed " << seed);
    bool made = false;
    const GridBoard g = pocketBoard(seed, made);
    if (!made) {
      continue;
    }
    const SlideRelaxedCheck c = checkSlideRelaxed(g.puz, g.pr(), *g.start, nestedSearch(3), limit);
    if (!c.checked) {
      round += c.why.find("fits inside the outline of") != std::string::npos ? 1 : 0;
      continue;
    }
    checkRelaxedMoves(c);
    t.boards++;
    t.arrangements += c.arrangements;
    t.relaxed += c.relaxed;
    t.moves += c.moves;
    t.oneWay += c.oneWay;
    t.oneWayBack += c.oneWayBack;
  }
}

void tellPocketBoards(const RelaxedMoves& t, int round) {
  WARN("pocket boards: " << t.boards << " with a relaxed search, " << round
                         << " refused for a block round a small piece's cell, " << t.arrangements
                         << " arrangements, " << t.relaxed << " relaxed, " << t.moves
                         << " moves, " << t.oneWay << " one-way, " << t.oneWayBack
                         << " one-way backwards");
}

}  // namespace

// Checkpoint B's boards: blocks of any footprint, pockets of several kinds
// and small pieces of several shapes (pocketBoard). Where the relaxed model
// takes the board, the relaxed moves are the board's own, both ways: so a
// block that goes round a cell it does not fill is refused (finding 1: its
// moves with the piece in that cell were lost), and a group that floods
// over a loose piece's cell where no arrangement has it tells no move there
// (finding 2: the mover asserted).
TEST_CASE("sliding: the relaxed moves of boards with blocks of any shape are their own",
          "[sliding][cells][relaxed]") {
  RelaxedMoves t;
  int round = 0;
  sweepPocketBoards(1, 400, 1000, t, round);
  // four of the slow case's that show the findings: with the refusal left
  // out the first two lose moves, and without the flood's care the mover
  // asserts on the last two
  for (const std::uint64_t seed : {529U, 2514U, 2370U, 2503U}) {
    sweepPocketBoards(seed, seed, 3000, t, round);
  }
  tellPocketBoards(t, round);
  CHECK(t.boards >= 150);
  CHECK(round >= 10);
  CHECK(t.oneWay >= 10);
}

TEST_CASE("sliding: the relaxed moves of more boards with blocks of any shape are their own",
          "[sliding][cells][relaxed][slow]") {
  RelaxedMoves t;
  int round = 0;
  sweepPocketBoards(401, 3000, 3000, t, round);
  tellPocketBoards(t, round);
  CHECK(t.boards >= 1000);
  CHECK(round >= 60);
  CHECK(t.oneWay >= 150);
}

namespace {

// What the relaxed searches of the cell boards came to.
struct RelaxedTally {
  int searched = 0;
  int found = 0;
  int shorter = 0;
  int halves = 0;
  int levels = 0;
  int still = 0;
  // replayed paths that added moves, those whose length is still the
  // board's fewest, and the moves added in all
  int added = 0;
  int addedShortest = 0;
  unsigned int addedMoves = 0;
  unsigned int longest = 0;
  std::uint64_t visited = 0;
  std::uint64_t visitedApart = 0;
};

// A board searched as the relaxed puzzle (SlideSettings::relaxed), on
// `threads` threads: its levels at each end are the relaxed puzzle's as the
// board's own moves give them (checkSlideRelaxed), the ends meet after its
// fewest moves D, which are no more than the board's, and its path replayed
// on the board (the plan's stage 8) is one of the board's, every step a
// move, from the start to the goal, of D + r moves (r the moves the replay
// added): with r 0 the board's fewest, else no fewer than them.
void searchRelaxed(const GridBoard& g, int grid, const SlideRelaxedCheck& truth,
                   unsigned int window, unsigned int threads, RelaxedTally& t) {
  INFO("threads " << threads << ", window " << window);
  SlideSearch apart = nestedSearch(grid);
  apart.threads = threads;
  const std::optional<Separation> real = findSlidePath(g.puz, g.pr(), *g.start, apart);
  if (apart.keyWidth == 0) {
    // (a start at its goal is no search)
    return;
  }
  CHECK_FALSE(apart.relaxedSearch);
  CHECK(apart.unrelaxedWhy.empty());
  SlideSearch s = nestedSearch(grid);
  s.threads = threads;
  s.window = window;
  s.relaxed = true;
  std::vector<std::string> lines;
  s.onLevel = [&lines](const std::string& line) {
    lines.push_back(line.substr(0, line.find(", one-way")));
  };
  const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, s);
  INFO(s.unrelaxedWhy);
  REQUIRE(s.relaxedSearch);
  CHECK(s.unrelaxedWhy.empty());
  CHECK(s.rankedKeys);
  CHECK_FALSE(s.looseStops);
  CHECK(s.keyWidth == 64);
  t.searched++;
  t.visited += s.visited;
  t.visitedApart += apart.visited;
  // each level of the search itself (not of a half) is the relaxed puzzle's
  for (const std::string& line : lines) {
    const bool start = line.starts_with("start level ");
    if (!start && !line.starts_with("goal level ")) {
      continue;
    }
    const std::size_t at = start ? 12 : 11;
    const auto level = static_cast<std::size_t>(std::stoul(line.substr(at)));
    const std::uint64_t size = std::stoull(line.substr(line.find(": ") + 2));
    const std::vector<std::uint64_t>& sizes = start ? truth.startLevels : truth.goalLevels;
    INFO(line);
    CHECK((level < sizes.size() ? sizes[level] : 0) == size);
    t.levels++;
  }
  REQUIRE(path.has_value() == truth.fewest.has_value());
  CHECK(path.has_value() == (s.outcome == SlideOutcome::Found));
  if (!path) {
    CHECK(s.outcome == SlideOutcome::NoPath);
    // a board with no relaxed path has none
    CHECK_FALSE(real.has_value());
    return;
  }
  t.found++;
  t.halves += s.meeting.has_value() ? 1 : 0;
  const unsigned int relaxedMoves = s.relaxedMoves;
  CHECK(relaxedMoves == *truth.fewest);
  CHECK(path->getMoves() == relaxedMoves + s.addedMoves);
  t.longest = std::max(t.longest, relaxedMoves);
  // the replayed path is the board's: the board has one, no shorter than the
  // relaxed puzzle's and no longer than this
  REQUIRE(real.has_value());
  CHECK(relaxedMoves <= real->getMoves());
  CHECK(real->getMoves() <= path->getMoves());
  if (s.addedMoves == 0) {
    CHECK(path->getMoves() == real->getMoves());
  } else {
    t.added++;
    t.addedMoves += s.addedMoves;
    t.addedShortest += path->getMoves() == real->getMoves() ? 1 : 0;
  }
  t.shorter += relaxedMoves < real->getMoves() ? 1 : 0;
  // from the start as it is to the goal, every step a move of the board,
  // move by move (a relaxed puzzle whose start is its goal has no relaxed
  // moves, and its path is the moves that take the small pieces to their
  // goal's stops)
  checkGridPath(g, *path);
  t.still += relaxedMoves == 0 ? 1 : 0;
}

// searchRelaxed with every level kept and with a window of them, on one
// thread and three.
void searchRelaxedEachWay(const GridBoard& g, int grid, RelaxedTally& t) {
  const SlideRelaxedCheck truth =
      checkSlideRelaxed(g.puz, g.pr(), *g.start, nestedSearch(grid), 400000);
  INFO(truth.why);
  REQUIRE(truth.checked);
  for (const unsigned int window : {0U, 3U}) {
    for (const unsigned int threads : {1U, 3U}) {
      searchRelaxed(g, grid, truth, window, threads, t);
    }
  }
}

void tellRelaxed(const RelaxedTally& t) {
  WARN("relaxed searches: " << t.searched << ", " << t.found << " paths (" << t.shorter
                            << " shorter than the board's, " << t.halves << " made of halves, "
                            << t.still << " with no relaxed move), longest " << t.longest << ", "
                            << t.levels << " levels compared; replayed with moves added "
                            << t.added << " (" << t.addedMoves << " moves, " << t.addedShortest
                            << " still the board's fewest); arrangements visited " << t.visited
                            << " against " << t.visitedApart << " with every stop told apart");
}

}  // namespace

// The relaxed puzzle searched (SlideSettings::relaxed), from both ends, with
// every level kept and with a window of levels (its path made of two halves,
// each relaxed too): level for level the relaxed puzzle as the board's own
// moves give it, and its fewest moves, never more than the board's.
TEST_CASE("sliding: the relaxed search of a cell board finds the relaxed puzzle's levels and moves",
          "[sliding][cells][relaxed][parallel]") {
  RelaxedTally t;
  // cell boards with a goal for every piece, which the board may not reach,
  // and with every piece's goal where a path from the start leaves it
  const auto cellBoards = [&t](std::uint64_t from, std::uint64_t to) {
    for (std::uint64_t seed = from; seed <= to; seed++) {
      INFO("seed " << seed);
      searchRelaxedEachWay(cellBoard(seed, true), 3, t);
      const GridBoard some = cellBoard(seed, false);
      SlideSearch one = nestedSearch(3);
      one.oneEnd = true;
      one.gridStopsApart = true;
      const std::optional<Separation> path =
          findSlidePath(some.puz, some.pr(), *some.start, one);
      if (path && path->getMoves() >= 2) {
        INFO("with every piece's goal where its path ends");
        searchRelaxedEachWay(endAsGoal(some, *path), 3, t);
      }
    }
  };
  cellBoards(1, 10);
  // a small heart of the smallest kind, its cups and its small pieces copies
  // of one another
  searchRelaxedEachWay(miniHeartBoard(10, 4, true), 6, t);
  // a small piece with two stops apart in a cell
  searchRelaxedEachWay(twoStopUnitBoard(false), 3, t);
  searchRelaxedEachWay(twoStopUnitBoard(true), 3, t);
  // a group that floods over a loose piece's cell where no arrangement has
  // it (checkpoint B, finding 2), and pocket boards that have a relaxed
  // search
  searchRelaxedEachWay(groupOverLooseBoard(), 3, t);
  int pocketBoards = 0;
  for (std::uint64_t seed = 1; seed <= 40; seed++) {
    INFO("pocket board, seed " << seed);
    bool made = false;
    const GridBoard g = pocketBoard(seed, made);
    if (made && checkSlideRelaxed(g.puz, g.pr(), *g.start, nestedSearch(3), 300).checked) {
      searchRelaxedEachWay(g, 3, t);
      pocketBoards++;
    }
  }
  CHECK(pocketBoards >= 10);
  tellRelaxed(t);
  CHECK(t.searched >= 50);
  CHECK(t.found >= 12);
  CHECK(t.shorter >= 2);
  CHECK(t.halves >= 6);
  CHECK(t.longest >= 10);
  CHECK(t.visited < t.visitedApart);
  // a relaxed path shorter than the board's fewest has moves added
  CHECK(t.added >= t.shorter);
}

TEST_CASE("sliding: the relaxed search of more cell boards finds the relaxed puzzle's levels and moves",
          "[sliding][cells][relaxed][parallel][slow]") {
  RelaxedTally t;
  for (std::uint64_t seed = 11; seed <= 40; seed++) {
    INFO("seed " << seed);
    searchRelaxedEachWay(cellBoard(seed, true), 3, t);
    const GridBoard some = cellBoard(seed, false);
    SlideSearch one = nestedSearch(3);
    one.oneEnd = true;
    one.gridStopsApart = true;
    const std::optional<Separation> path = findSlidePath(some.puz, some.pr(), *some.start, one);
    if (path && path->getMoves() >= 2) {
      INFO("with every piece's goal where its path ends");
      searchRelaxedEachWay(endAsGoal(some, *path), 3, t);
    }
  }
  // small hearts of every kind, the cups and the small pieces copies of one
  // another in every other
  for (std::uint64_t seed = 1; seed <= 24; seed++) {
    INFO("mini heart, seed " << seed);
    searchRelaxedEachWay(miniHeartBoard(seed, 4, seed % 2 == 0), 6, t);
  }
  // boards with blocks of any footprint and pockets of several kinds
  // (checkpoint B), where they have a relaxed search
  int pocketBoards = 0;
  for (std::uint64_t seed = 41; seed <= 400; seed++) {
    INFO("pocket board, seed " << seed);
    bool made = false;
    const GridBoard g = pocketBoard(seed, made);
    if (made && checkSlideRelaxed(g.puz, g.pr(), *g.start, nestedSearch(3), 2000).checked) {
      searchRelaxedEachWay(g, 3, t);
      pocketBoards++;
    }
  }
  CHECK(pocketBoards >= 100);
  tellRelaxed(t);
  CHECK(t.searched >= 180);
  CHECK(t.found >= 80);
  CHECK(t.shorter >= 16);
  CHECK(t.halves >= 36);
  CHECK(t.longest >= 14);
  CHECK(t.visited < t.visitedApart);
  CHECK(t.added >= t.shorter);
}

// The relaxed puzzle's path replayed on the board (the plan's stage 8), on a
// board made by hand (relaxedHeartBoard): a cup slides away from a small
// piece and leaves it at the top of its cell, and the heart, coming over the
// cell, holds it only at the left. The relaxed puzzle takes 2 moves; its
// path replayed adds the move that takes the piece there, and comes to the
// board's 3, every step a move. The same with a window of levels (the two
// halves searched on the board come to 3 moves through the meeting, the
// relaxed puzzle's halves of a move each replayed to 3 too: the first kept),
// on one thread and three.
TEST_CASE("sliding: a relaxed path is replayed as the board's, with the move it adds",
          "[sliding][cells][relaxed][parallel]") {
  const GridBoard g = relaxedHeartBoard();
  SlideSearch apart = nestedSearch(6);
  const std::optional<Separation> real = findSlidePath(g.puz, g.pr(), *g.start, apart);
  REQUIRE(real.has_value());
  CHECK_FALSE(apart.relaxedSearch);
  CHECK(apart.relaxedMoves == 0);
  CHECK(apart.addedMoves == 0);
  CHECK(real->getMoves() == 3);
  const SlideRelaxedCheck truth =
      checkSlideRelaxed(g.puz, g.pr(), *g.start, nestedSearch(6), 400000);
  INFO(truth.why);
  REQUIRE(truth.checked);
  CHECK(truth.notOfTheBoard == 0);
  CHECK(truth.missingOfTheBoard == 0);
  REQUIRE(truth.fewest.has_value());
  CHECK(*truth.fewest == 2);
  for (const unsigned int window : {0U, 3U}) {
    for (const unsigned int threads : {1U, 3U}) {
      INFO("window " << window << ", threads " << threads);
      SlideSearch s = nestedSearch(6);
      s.window = window;
      s.threads = threads;
      s.relaxed = true;
      std::vector<std::string> said;
      s.onLog = [&said](LogLevel, const std::string& line) { said.push_back(line); };
      const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, s);
      REQUIRE(path.has_value());
      REQUIRE(s.relaxedSearch);
      CHECK(s.outcome == SlideOutcome::Found);
      CHECK(s.meeting.has_value() == (window != 0));
      CHECK(s.relaxedMoves == 2);
      CHECK(s.addedMoves == 1);
      REQUIRE(path->getMoves() == 3);
      checkGridPath(g, *path);
      // the cup down, leaving the piece at the top of the cell; the piece to
      // the left of it, the move added; the heart over it, holding it
      const State& left = path->getState(1);
      CHECK(left.getX(1) == 0);
      CHECK(left.getY(1) == 6);
      CHECK(left.getX(2) == 1);
      CHECK(left.getY(2) == 0);
      const State& moved = path->getState(2);
      CHECK(moved.getX(0) == 6);
      CHECK(moved.getX(2) == 0);
      CHECK(moved.getY(2) == 1);
      // (with a window, the halves searched on the board come to 3 moves
      // too, more than the relaxed puzzle's: its halves are searched as well,
      // and replayed)
      CHECK(std::ranges::any_of(said, [window](const std::string& line) {
        return line.starts_with(
            window == 0 ? "The relaxed puzzle's path of 2 moves is replayed on the board: 1 move "
                          "added"
                        : "The relaxed puzzle's path of 2 moves is replayed on the board: 3 "
                          "moves, against 3 searched on the board");
      }));
    }
  }
}

namespace {

// What the halves of relaxed searches with a window of levels came to.
struct HalvesTally {
  int boards = 0;
  // the path searched on the board had the relaxed puzzle's moves
  int proven = 0;
  // the relaxed puzzle's halves searched too, and of those, the replayed
  // path shorter, the board's shorter, as long
  int both = 0;
  int replayShorter = 0;
  int boardShorter = 0;
  int same = 0;
  // the path given has the board's fewest moves
  int fewest = 0;
};

// A board searched as the relaxed puzzle with ranked keys and a window of 3
// levels: the two halves where the ends met are searched on the board itself
// (the board's own puzzle, no ranked keys, no window: onHalf), and only
// then, where their path has more moves than the relaxed puzzle's, the
// relaxed puzzle's halves (relaxed, with the whole's ranked keys). The path
// given is the shorter of the two, every step a move of the board, never
// longer than the relaxed puzzle's path replayed, no shorter than the
// board's fewest moves, and those when it has the relaxed puzzle's moves.
void relaxedHalves(const GridBoard& g, int grid, unsigned int threads, HalvesTally& t) {
  SlideSearch apart = nestedSearch(grid);
  apart.threads = threads;
  const std::optional<Separation> real = findSlidePath(g.puz, g.pr(), *g.start, apart);
  SlideSearch s = nestedSearch(grid);
  s.threads = threads;
  s.window = 3;
  s.ranked = true;
  s.relaxed = true;
  s.parts = 0;
  struct Half {
    bool relaxed;
    bool ranked;
    unsigned int window;
    unsigned int parts;
    bool windowed;
  };
  std::vector<Half> halves;
  s.onHalf = [&halves](SlideSearch& half, bool windowed) {
    halves.push_back({half.relaxed, half.ranked, half.window, half.parts, windowed});
  };
  // "The relaxed puzzle's path of D moves is replayed on the board: R moves,
  // against B searched on the board ..."
  std::optional<unsigned int> replayed;
  std::optional<unsigned int> onBoard;
  s.onLog = [&](LogLevel, const std::string& line) {
    unsigned int d = 0;
    unsigned int r = 0;
    unsigned int b = 0;
    if (std::sscanf(line.c_str(),
                    "The relaxed puzzle's path of %u moves is replayed on the board: %u moves, "
                    "against %u searched",
                    &d, &r, &b) == 3) {
      replayed = r;
      onBoard = b;
    }
  };
  const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, s);
  if (!s.meeting || !s.relaxedSearch) {
    // (no meeting: the goal one move away, or no path)
    return;
  }
  REQUIRE(path.has_value());
  REQUIRE(real.has_value());
  t.boards++;
  CHECK(s.outcome == SlideOutcome::Found);
  CHECK(s.meeting->relaxed);
  const unsigned int d = s.meeting->fromStart + s.meeting->fromGoal;
  CHECK(s.relaxedMoves == d);
  CHECK(path->getMoves() == d + s.addedMoves);
  CHECK(d <= real->getMoves());
  CHECK(real->getMoves() <= path->getMoves());
  checkGridPath(g, *path);
  // the halves searched on the board first: its own puzzle, every level kept
  // (a half that has nothing to search is not searched)
  REQUIRE_FALSE(halves.empty());
  std::size_t onTheBoard = 0;
  while (onTheBoard < halves.size() && !halves[onTheBoard].relaxed) {
    const Half& h = halves[onTheBoard];
    CHECK_FALSE(h.ranked);
    CHECK(h.window == 0);
    // (the whole's parts: as the disk needs)
    CHECK(h.parts == 0);
    CHECK_FALSE(h.windowed);
    onTheBoard++;
  }
  CHECK(onTheBoard >= 1);
  CHECK(onTheBoard <= 2);
  // then the relaxed puzzle's, only where the board's path had more moves
  for (std::size_t i = onTheBoard; i < halves.size(); i++) {
    CHECK(halves[i].relaxed);
    CHECK(halves[i].ranked);
    CHECK(halves[i].window == 0);
    CHECK_FALSE(halves[i].windowed);
  }
  CHECK(halves.size() - onTheBoard <= 2);
  if (path->getMoves() == real->getMoves()) {
    t.fewest++;
  }
  if (!replayed) {
    // the path searched on the board had the relaxed puzzle's moves: the
    // fewest, and the relaxed puzzle's halves were not searched
    CHECK(s.addedMoves == 0);
    CHECK(path->getMoves() == real->getMoves());
    CHECK(halves.size() == onTheBoard);
    t.proven++;
    return;
  }
  REQUIRE(onBoard.has_value());
  t.both++;
  CHECK(*onBoard > d);
  CHECK(*replayed >= d);
  CHECK(path->getMoves() == std::min(*replayed, *onBoard));
  t.replayShorter += *replayed < *onBoard ? 1 : 0;
  t.boardShorter += *onBoard < *replayed ? 1 : 0;
  t.same += *onBoard == *replayed ? 1 : 0;
}

}  // namespace

// Where the ends of the relaxed puzzle's search with a window of levels
// met, the two halves of the path are searched on the board itself, as a
// search without Efficiency mode's settings would: not the relaxed puzzle,
// no ranked keys, every level kept, each level made at once. Their path is
// the board's fewest moves through the arrangement the ends met at, which
// need not lie on a shortest path of the board: where it has more moves than
// the relaxed puzzle's, the relaxed puzzle's own halves are searched too,
// their path replayed on the board, and the shorter path kept. Either way the
// path is never longer than the relaxed path replayed (the path stage 8 gave),
// and with the relaxed puzzle's moves it has the fewest.
TEST_CASE("sliding: the halves of a relaxed search with a window of levels are searched on the board",
          "[sliding][cells][relaxed][window][parallel]") {
  HalvesTally t;
  for (const unsigned int threads : {1U, 3U}) {
    INFO("threads " << threads);
    relaxedHalves(relaxedHeartBoard(), 6, threads, t);
    relaxedHalves(miniHeartBoard(20, 4), 6, threads, t);
    relaxedHalves(miniHeartBoard(10, 4, true), 6, threads, t);
  }
  for (std::uint64_t seed = 1; seed <= 24; seed++) {
    INFO("mini heart, seed " << seed);
    relaxedHalves(miniHeartBoard(seed, 4, seed % 2 == 0), 6, 2, t);
  }
  for (std::uint64_t seed = 1; seed <= 40; seed++) {
    INFO("seed " << seed);
    relaxedHalves(cellBoard(seed, true), 3, 2, t);
    const GridBoard some = cellBoard(seed, false);
    SlideSearch one = nestedSearch(3);
    one.oneEnd = true;
    one.gridStopsApart = true;
    const std::optional<Separation> path = findSlidePath(some.puz, some.pr(), *some.start, one);
    if (path && path->getMoves() >= 2) {
      relaxedHalves(endAsGoal(some, *path), 3, 2, t);
    }
  }
  WARN("relaxed searches met: " << t.boards << ", " << t.proven
                                << " with the relaxed puzzle's moves on the board, " << t.both
                                << " with the relaxed halves too (replay shorter "
                                << t.replayShorter << ", board shorter " << t.boardShorter
                                << ", as long " << t.same << "); the board's fewest " << t.fewest);
  CHECK(t.boards >= 25);
  CHECK(t.proven >= 15);
  CHECK(t.both >= 8);
  // (the relaxed puzzle's path replayed is the shorter at times: the
  // meeting need not lie on a shortest path of the board)
  CHECK(t.replayShorter >= 1);
  CHECK(t.fewest >= t.boards - t.both);
}

// The same on more boards: small hearts of every kind, cell boards, and
// boards with blocks of any footprint where they have a relaxed search.
TEST_CASE("sliding: the halves of more relaxed searches with a window of levels are searched on the board",
          "[sliding][cells][relaxed][window][parallel][slow]") {
  HalvesTally t;
  for (std::uint64_t seed = 25; seed <= 160; seed++) {
    INFO("mini heart, seed " << seed);
    relaxedHalves(miniHeartBoard(seed, 4, seed % 2 == 0), 6, 2, t);
  }
  for (std::uint64_t seed = 41; seed <= 200; seed++) {
    INFO("seed " << seed);
    relaxedHalves(cellBoard(seed, true), 3, 2, t);
    const GridBoard some = cellBoard(seed, false);
    SlideSearch one = nestedSearch(3);
    one.oneEnd = true;
    one.gridStopsApart = true;
    const std::optional<Separation> path = findSlidePath(some.puz, some.pr(), *some.start, one);
    if (path && path->getMoves() >= 2) {
      relaxedHalves(endAsGoal(some, *path), 3, 2, t);
    }
  }
  for (std::uint64_t seed = 1; seed <= 400; seed++) {
    INFO("pocket board, seed " << seed);
    bool made = false;
    const GridBoard g = pocketBoard(seed, made);
    if (made && checkSlideRelaxed(g.puz, g.pr(), *g.start, nestedSearch(3), 2000).checked) {
      relaxedHalves(g, 3, 2, t);
    }
  }
  WARN("relaxed searches met: " << t.boards << ", " << t.proven
                                << " with the relaxed puzzle's moves on the board, " << t.both
                                << " with the relaxed halves too (replay shorter "
                                << t.replayShorter << ", board shorter " << t.boardShorter
                                << ", as long " << t.same << "); the board's fewest " << t.fewest);
  CHECK(t.boards >= 100);
  CHECK(t.both >= 20);
  CHECK(t.replayShorter >= 10);
  CHECK(t.fewest >= t.boards - t.both);
}

// A half searched on the board that outgrows its room (here every such half
// that keeps its levels gets next to no memory: onHalf) is searched again
// with the whole's window and ranked keys, still the board's own puzzle (not
// the relaxed one), and split again: the path has as many moves as where it
// fits, every step a move.
TEST_CASE("sliding: a half of a relaxed search's meeting that outgrows its room is split on the board",
          "[sliding][cells][relaxed][window][parallel]") {
  int boards = 0;
  for (int board = 0; board < 3; board++) {
    INFO("board " << board);
    const GridBoard g = board == 0   ? miniHeartBoard(20, 4)
                        : board == 1 ? miniHeartBoard(10, 4, true)
                                     : cellBoard(7, true);
    const int grid = board < 2 ? 6 : 3;
    const auto search = [&grid] {
      SlideSearch s = nestedSearch(grid);
      s.threads = 2;
      s.window = 3;
      s.ranked = true;
      s.relaxed = true;
      return s;
    };
    SlideSearch roomy = search();
    const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, roomy);
    if (!path || !roomy.meeting || roomy.meeting->fromStart < 2 || roomy.meeting->fromGoal < 2) {
      continue;
    }
    boards++;
    SlideSearch s = search();
    int windowed = 0;
    s.onHalf = [&windowed](SlideSearch& half, bool split) {
      if (split) {
        // the board's own puzzle, with the whole's window and ranked keys
        CHECK_FALSE(half.relaxed);
        CHECK(half.ranked);
        CHECK(half.window == 3);
        windowed++;
      } else if (!half.relaxed) {
        half.maxMemoryStates = 3;
      }
    };
    const std::optional<Separation> made = findSlidePath(g.puz, g.pr(), *g.start, s);
    REQUIRE(made.has_value());
    CHECK(s.outcome == SlideOutcome::Found);
    CHECK(windowed >= 2);
    CHECK(made->getMoves() == path->getMoves());
    CHECK(s.relaxedMoves == roomy.relaxedMoves);
    CHECK(s.addedMoves == roomy.addedMoves);
    checkGridPath(g, *made);
  }
  CHECK(boards >= 2);
}

// Where the relaxed puzzle is not searched, the search runs as without it
// and says why.
TEST_CASE("sliding: a search that cannot be the relaxed puzzle's runs as it is and says why",
          "[sliding][cells][relaxed]") {
  // the same answer as without the option, not relaxed, with this reason
  const auto unrelaxed = [](const Puzzle& puz, const Problem& pr, const Assembly& start,
                            const SlideSearch& base, const std::string& why) {
    SlideSearch plain = base;
    LevelSizes plainLevels;
    plainLevels.watch(plain);
    const std::optional<Separation> path = findSlidePath(puz, pr, start, plain);
    SlideSearch s = base;
    s.relaxed = true;
    LevelSizes levels;
    levels.watch(s);
    const std::optional<Separation> made = findSlidePath(puz, pr, start, s);
    CHECK_FALSE(s.relaxedSearch);
    // (a start at its goal is no search, and has nothing to say)
    CHECK(s.unrelaxedWhy == (plain.keyWidth == 0 ? std::string() : why));
    CHECK(s.rankedKeys == plain.rankedKeys);
    CHECK(s.keyWidth == plain.keyWidth);
    CHECK(s.outcome == plain.outcome);
    CHECK(levels.lines == plainLevels.lines);
    REQUIRE(made.has_value() == path.has_value());
    if (path) {
      CHECK(made->getMoves() == path->getMoves());
    }
    return made.has_value();
  };
  SECTION("Klotski: no grid of cells") {
    const SlideFixture k = slideFixture(4, 5, kKlotski);
    SlideSearch nested;
    nested.nested = true;
    CHECK(unrelaxed(k.puz, k.pr(), *k.start, nested,
                    "the board has no grid of cells (optimized paths)"));
    CHECK(unrelaxed(k.puz, k.pr(), *k.start, SlideSearch{}, "the search has no nested slides"));
  }
  SECTION("a goal of more than one arrangement") {
    int found = 0;
    for (std::uint64_t seed = 1; seed <= 6; seed++) {
      const GridBoard g = cellBoard(seed, false);
      SlideSearch apart = nestedSearch(3);
      apart.gridStopsApart = true;
      found += unrelaxed(g.puz, g.pr(), *g.start, apart, "the goal is not one arrangement") ? 1 : 0;
    }
    CHECK(found >= 2);
  }
  SECTION("from the start alone") {
    const GridBoard g = miniHeartBoard(3, 4);
    SlideSearch one = nestedSearch(6);
    one.oneEnd = true;
    CHECK(unrelaxed(g.puz, g.pr(), *g.start, one, "the search goes from the start alone"));
  }
  SECTION("partially nested slides") {
    const GridBoard g = miniHeartBoard(3, 4);
    SlideSearch partial = nestedSearch(6);
    partial.partialNested = true;
    partial.gridStopsApart = true;
    CHECK(unrelaxed(g.puz, g.pr(), *g.start, partial,
                    "its moves cannot be made backwards (partially nested slides, or a piece "
                    "that could hold too many others)"));
  }
  SECTION("a block that goes round a cell it does not fill") {
    // Checkpoint B, finding 1: a U, a ring, an H and a C round a cell with
    // a domino in it. The block carries the domino from every stop (it lies
    // in the block's outline), in a cell the model takes for an empty one,
    // where the relaxed moves take a small piece for a piece alone: the
    // board's one move to the goal was lost. No relaxed search, then; the
    // cell model itself and its ranked keys tell every stop and stay.
    struct Round {
      const char* name;
      std::vector<std::pair<int, int>> filled;
      std::pair<int, int> inner;
    };
    const std::vector<Round> rounds = {
        {"U", {{0, 0}, {2, 0}, {0, 1}, {1, 1}, {2, 1}}, {1, 0}},
        {"ring", {{0, 0}, {1, 0}, {2, 0}, {0, 1}, {2, 1}, {0, 2}, {1, 2}, {2, 2}}, {1, 1}},
        {"H", {{0, 0}, {2, 0}, {0, 1}, {1, 1}, {2, 1}, {0, 2}, {2, 2}}, {1, 0}},
        {"C", {{0, 0}, {1, 0}, {0, 1}, {0, 2}, {1, 2}}, {1, 1}},
    };
    const std::string why =
        "piece 2 fits inside the outline of piece 1 in a cell that block does not fill";
    for (const Round& r : rounds) {
      INFO(r.name);
      const GridBoard g = roundBlockBoard(r.filled, r.inner);
      const SlideRelaxedCheck c =
          checkSlideRelaxed(g.puz, g.pr(), *g.start, nestedSearch(3), 400000);
      CHECK_FALSE(c.checked);
      CHECK(c.why == why);
      for (const unsigned int window : {0U, 3U}) {
        SlideSearch base = nestedSearch(3);
        base.window = window;
        CHECK(unrelaxed(g.puz, g.pr(), *g.start, base, why));
        SlideSearch s = base;
        s.relaxed = true;
        const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, s);
        REQUIRE(path.has_value());
        CHECK(path->getMoves() == 1);
        checkGridPath(g, *path);
        CHECK(s.relaxedMoves == 0);
        CHECK(s.addedMoves == 0);
      }
      // every stop told apart, the board has its model and its ranked keys
      SlideRankSet all;
      all.every = true;
      checkRanks(checkCellRanks(g.puz, g.pr(), *g.start, cellSearch(), all));
      SlideSearch ranked = nestedSearch(3);
      ranked.ranked = true;
      const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, ranked);
      REQUIRE(path.has_value());
      CHECK(ranked.rankedKeys);
      CHECK(path->getMoves() == 1);
    }
  }
  SECTION("small pieces whose stops in a cell are not searched as one") {
    // rings: a piece with a hole of its own has no loose stops (decision 0031)
    BoardCells cup;
    BoardCells ring;
    for (int y = 0; y < 6; y++) {
      for (int x = 0; x < 6; x++) {
        if (!(x >= 1 && x <= 4 && y <= 3)) {
          cup.emplace_back(x, y);
        }
        if (x < 4 && y < 4 && (x == 0 || x == 3 || y == 0 || y == 3)) {
          ring.emplace_back(x, y);
        }
      }
    }
    const GridBoard g = gridBoardOf(12, 12, {cup, cup, ring, ring},
                                    {{0, 0, 6, 6, true},
                                     {6, 0, 0, 6, true},
                                     {1, 0, 7, 6, false},
                                     {0, 7, 7, 0, false}});
    unrelaxed(g.puz, g.pr(), *g.start, nestedSearch(6),
              "piece 3 has stops in one cell that are not searched as one");
  }
}

namespace {

// What the checks of carried-on searches came to (checkSlideCarriedOn).
struct CarriedTally {
  int boards = 0;
  int unchecked = 0;
  // boards with one empty cell, with more, and without a path
  int oneEmpty = 0;
  int moreEmpty = 0;
  int noPath = 0;
  std::uint64_t runs = 0;
  std::uint64_t refused = 0;
  // runs whose ends held an arrangement in common at once (C5), whose H
  // was under the board's fewest moves, and over the relaxed puzzle's
  std::uint64_t common = 0;
  std::uint64_t underBoard = 0;
  std::uint64_t overRelaxed = 0;
  // the first level's repeats in K: all of them, those only one-way moves
  // reached, those older than the level before the edge, and the oldest
  // (levels below the cut)
  std::uint64_t repeats = 0;
  std::uint64_t oneWay = 0;
  std::uint64_t older = 0;
  unsigned int oldest = 0;
  // the most levels between two stops of a relaxed arrangement (R2)
  unsigned int spread = 0;
  // arrangements a window of three levels would have taken for new (C3)
  std::uint64_t outsideWindow = 0;
  // arrangements of K the first level took for new through the wall, and
  // those it reached that have a stop in the wall's last level, the guard
  std::uint64_t leaked = 0;
  std::uint64_t guard = 0;
};

// The oldest of a level's repeats in K, in levels below the cut; -1: none.
int oldestRepeat(const SlideCarriedLevel& level) {
  int oldest = -1;
  for (std::size_t age = 0; age < level.repeats.size(); age++) {
    if (level.repeats[age].twoWay + level.repeats[age].oneWay != 0) {
      oldest = static_cast<int>(age);
    }
  }
  return oldest;
}

// One end of a run: C1, C2 and R2, and C3. `undoneInTwo` is R3, which C2's
// depth and C3's one-way moves rest on: on a board where a move takes more
// to undo, what follows from it is counted and not checked.
void checkCarriedEnd(const SlideCarriedCheck& c, const SlideCarriedEnd& end, bool undoneInTwo,
                     CarriedTally& t) {
  const unsigned int e = c.emptyCells;
  // C1: the edge is enough
  CHECK(end.missedByEdge == 0);
  // R2: the stops of a relaxed arrangement are a move apart, a piece each
  CHECK(end.stopSpread <= e);
  t.spread = std::max(t.spread, end.stopSpread);
  t.leaked += end.leaked;
  for (std::size_t made = 0; made < end.made.size(); made++) {
    const SlideCarriedLevel& level = end.made[made];
    INFO("level " << made + 1 << " past the cut");
    t.outsideWindow += level.outsideWindow;
    if (undoneInTwo) {
      CHECK(level.outsideWindow == 0);
    }
    for (std::size_t age = 0; age < level.repeats.size(); age++) {
      const SlideCarriedRepeats& found = level.repeats[age];
      INFO("repeats " << age << " levels below the cut");
      // (a count of the guard level alone, as a search tells it: C2 does
      // not forbid a stop there of an arrangement that a newer level holds
      // too, but none was ever found)
      if (made == 0 && age + 1 == c.wallLevels) {
        t.guard += found.inLevel;
      }
      CHECK(found.inLevel >= (age + 1 < level.repeats.size() ? 0 : 1));
      if (found.twoWay + found.oneWay == 0) {
        continue;
      }
      CHECK(found.inLevel >= found.twoWay + found.oneWay);
      if (made == 0) {
        // C2: the first level's repeats are no older than d - e - 2, those
        // of two-way moves no older than d - e - 1
        t.repeats += found.twoWay + found.oneWay;
        t.oneWay += found.oneWay;
        t.older += age >= 2 ? found.twoWay + found.oneWay : 0;
        t.oldest = std::max(t.oldest, static_cast<unsigned int>(age));
        if (undoneInTwo) {
          CHECK(age <= e + 2);
        }
        CHECK((found.twoWay == 0 || age <= e + 1));
        continue;
      }
      // C3: the second level's two-way moves come back to K only on E, its
      // one-way moves at d - 1 or newer; the third's one-way moves only on
      // E; no later level's at all
      CHECK((found.twoWay == 0 || (made == 1 && age == 0)));
      if (undoneInTwo) {
        CHECK(age + made <= 2);
      }
    }
  }
}

// One run: every claim, over the cuts it was made at.
void checkCarriedRun(const SlideCarriedCheck& c, const SlideCarriedRun& r, bool undoneInTwo,
                     CarriedTally& t) {
  INFO("cuts " << r.cuts.start << ":" << r.cuts.goal);
  const unsigned int e = c.emptyCells;
  // cuts at which the board's own search has met are refused
  if (c.fewestBoard && r.cuts.start + r.cuts.goal >= *c.fewestBoard) {
    CHECK(r.refused == "the ends have met on the board");
    CHECK_FALSE(r.met.has_value());
    t.refused++;
    return;
  }
  if (r.cuts.start >= c.boardStart.size() || r.cuts.goal >= c.boardGoal.size()) {
    CHECK(r.refused == "a cut is deeper than its end's levels");
    t.refused++;
    return;
  }
  REQUIRE(r.refused.empty());
  t.runs++;
  checkCarriedEnd(c, r.start, undoneInTwo, t);
  checkCarriedEnd(c, r.goal, undoneInTwo, t);
  // C5: the ends hold an arrangement in common only in levels within e - 1
  // of the cuts, and it is a meeting at the cuts
  if (r.commonBefore != 0) {
    t.common++;
    CHECK(r.commonSlack + 1 <= e);
    CHECK(r.commonStartLevel <= r.cuts.start);
    CHECK(r.commonGoalLevel <= r.cuts.goal);
    CHECK(r.met == r.cuts.start + r.cuts.goal);
    CHECK(r.start.levels == 0);
    CHECK(r.goal.levels == 0);
  }
  // C4: DR <= H <= DB; without a path an end runs out
  if (c.fewestBoard) {
    REQUIRE(c.fewestRelaxed.has_value());
    REQUIRE(r.met.has_value());
    CHECK_FALSE(r.noPath);
    CHECK(*r.met >= *c.fewestRelaxed);
    CHECK(*r.met <= *c.fewestBoard);
    CHECK(*r.met == r.cuts.start + r.start.levels + r.cuts.goal + r.goal.levels);
    t.underBoard += *r.met < *c.fewestBoard ? 1 : 0;
    t.overRelaxed += *r.met > *c.fewestRelaxed ? 1 : 0;
  } else {
    CHECK_FALSE(c.fewestRelaxed.has_value());
    CHECK_FALSE(r.met.has_value());
    CHECK(r.noPath);
  }
  // C6: the ends meet at the same number of moves whichever is expanded
  CHECK(r.metWider == r.met);
  CHECK(r.metStartAlone == r.met);
  CHECK(r.metGoalAlone == r.met);
  // an end not searched at all is the relaxed puzzle's own
  if (r.cuts.start == 0 && r.cuts.goal == 0) {
    CHECK(r.met == c.fewestRelaxed);
  }
}

// An end cut at 0 makes the relaxed puzzle's own levels: checkSlideRelaxed's,
// which come from every arrangement of the board and its own moves.
void checkOwnLevels(const SlideCarriedEnd& end, const std::vector<std::uint64_t>& levels) {
  REQUIRE(end.cut == 0);
  CHECK(end.edge == 1);
  CHECK(end.region == 1);
  for (std::size_t made = 0; made < end.made.size(); made++) {
    INFO("level " << made + 1);
    CHECK(end.made[made].size == (made + 1 < levels.size() ? levels[made + 1] : 0));
  }
}

// Every claim on a board, over every pair of cuts from 0 to where its ends
// meet (and the pairs at the meeting, which are refused); on a board
// without a path, over the first levels of each end. False when the board
// was not checked (no relaxed puzzle, not from both ends, too large).
bool carriedOn(const GridBoard& g, int grid, CarriedTally& t, bool undoneInTwo = true,
               std::uint64_t limit = 300000) {
  const SlideSearch search = nestedSearch(grid);
  SlideCarriedAsk ask;
  ask.limit = limit;
  ask.orders = true;
  SlideCarriedCheck c = checkSlideCarriedOn(g.puz, g.pr(), *g.start, search, ask);
  if (!c.checked) {
    t.unchecked++;
    return false;
  }
  const unsigned int most = c.fewestBoard.value_or(6);
  for (unsigned int s = 0; s <= most; s++) {
    for (unsigned int back = 0; back <= (c.fewestBoard ? most - s : most); back++) {
      ask.cuts.push_back({s, back});
    }
  }
  c = checkSlideCarriedOn(g.puz, g.pr(), *g.start, search, ask);
  if (!c.checked) {
    t.unchecked++;
    return false;
  }
  t.boards++;
  (c.emptyCells == 1 ? t.oneEmpty : t.moreEmpty)++;
  t.noPath += c.fewestBoard ? 0 : 1;
  CHECK(c.wallAsked == c.emptyCells + 3);
  CHECK(c.wallLevels == c.emptyCells + 4);
  // C4's lower bound rests on it
  CHECK(c.endsAgree);
  REQUIRE(c.runs.size() == ask.cuts.size());
  for (const SlideCarriedRun& r : c.runs) {
    checkCarriedRun(c, r, undoneInTwo, t);
  }
  // the fewest moves are the level search's own
  SlideSearch own = search;
  const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, own);
  if (own.outcome != SlideOutcome::Memory) {
    REQUIRE(path.has_value() == c.fewestBoard.has_value());
    if (path) {
      CHECK(path->getMoves() == *c.fewestBoard);
    }
  }
  return true;
}

// carriedOn, and against every arrangement of the board (checkSlideRelaxed):
// the relaxed puzzle's fewest moves, and its levels where an end is cut at 0.
void carriedOnWithTruth(const GridBoard& g, int grid, CarriedTally& t) {
  const SlideSearch search = nestedSearch(grid);
  const SlideRelaxedCheck truth = checkSlideRelaxed(g.puz, g.pr(), *g.start, search, 400000);
  REQUIRE(truth.checked);
  REQUIRE(carriedOn(g, grid, t));
  SlideCarriedAsk ask;
  ask.limit = 300000;
  ask.cuts.push_back({0, 0});
  const SlideCarriedCheck c = checkSlideCarriedOn(g.puz, g.pr(), *g.start, search, ask);
  REQUIRE(c.checked);
  REQUIRE(c.runs.size() == 1);
  CHECK(c.fewestRelaxed == truth.fewest);
  if (!c.fewestBoard) {
    return;
  }
  // (a start that is the goal is no search)
  if (*c.fewestBoard == 0) {
    CHECK_FALSE(c.runs[0].refused.empty());
    return;
  }
  CHECK(c.runs[0].met == truth.fewest);
  checkOwnLevels(c.runs[0].start, truth.startLevels);
  checkOwnLevels(c.runs[0].goal, truth.goalLevels);
}

void tellCarried(const CarriedTally& t) {
  WARN("carried on: " << t.boards << " boards (" << t.oneEmpty << " with one empty cell, "
                      << t.moreEmpty << " with more, " << t.noPath << " without a path, "
                      << t.unchecked << " not checked), " << t.runs << " runs, " << t.refused
                      << " refused, " << t.common << " with an arrangement in common at once, "
                      << t.underBoard << " under the board's fewest, " << t.overRelaxed
                      << " over the relaxed puzzle's; the first level's repeats: " << t.repeats
                      << ", " << t.oneWay << " by one-way moves alone, " << t.older
                      << " older than the level before the edge, the oldest " << t.oldest
                      << " levels below it; stops at most " << t.spread
                      << " levels apart; outside a window of three: " << t.outsideWindow
                      << "; in the guard level: " << t.guard);
}

}  // namespace

// A full search carried on as the relaxed puzzle's
// (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 1, "Why it is right"): the
// board's own search cut at every pair of depths short of its meeting, its
// levels told relaxed, and the relaxed puzzle searched outward from them.
// C1: no move leaves the searched region but from its edge. C2: the first
// level made comes back only to the levels d to d - e - 2, by two-way moves
// to d - e - 1 at the oldest. C3: from the second level on a window of
// three levels holds every repeat. C4: the moves at the meeting are no
// fewer than the relaxed puzzle's fewest and no more than the board's. C5:
// the ends hold an arrangement in common before a level is made only
// within e - 1 levels of the cuts. C6: the ends meet at the same number of
// moves whichever end is expanded.
TEST_CASE("sliding: a full search carried on as the relaxed puzzle's keeps its claims",
          "[sliding][cells][carry]") {
  CarriedTally t;
  // cell boards with the goals of a second layout, which few of them reach
  // (an end runs out), and with goals they come to (walkedCellBoard: one
  // empty cell and 11 moves, two and 5, the relaxed puzzle's a move fewer)
  for (std::uint64_t seed = 1; seed <= 4; seed++) {
    INFO("cell board " << seed);
    carriedOnWithTruth(cellBoard(seed, true), 3, t);
  }
  for (const std::uint64_t seed : {4U, 125U}) {
    INFO("walked cell board " << seed);
    carriedOnWithTruth(walkedCellBoard(seed, 8), 3, t);
  }
  // a small "1 to 8 Heart"; a small piece whose two stops in a cell share
  // no cell of the board; the relaxed puzzle's path a move short of the
  // board's
  {
    INFO("mini heart 3");
    carriedOnWithTruth(miniHeartBoard(3, 4), 6, t);
  }
  {
    INFO("two-stop unit");
    carriedOnWithTruth(twoStopUnitBoard(false), 3, t);
  }
  {
    INFO("relaxed heart");
    carriedOnWithTruth(relaxedHeartBoard(), 6, t);
  }
  tellCarried(t);
  CHECK(t.boards == 9);
  CHECK(t.unchecked == 0);
  CHECK(t.oneEmpty >= 3);
  CHECK(t.moreEmpty >= 3);
  CHECK(t.noPath >= 1);
  CHECK(t.runs >= 200);
  CHECK(t.refused >= 40);
  CHECK(t.common >= 2);
  CHECK(t.underBoard >= 10);
  CHECK(t.overRelaxed >= 10);
  CHECK(t.repeats >= 5000);
  CHECK(t.older >= 100);
  CHECK(t.oldest == 2);
  CHECK(t.outsideWindow == 0);
  CHECK(t.leaked == 0);
  CHECK(t.guard == 0);
}

TEST_CASE("sliding: more full searches carried on as the relaxed puzzle's keep their claims",
          "[sliding][cells][carry][slow]") {
  CarriedTally t;
  SECTION("against every arrangement of the board") {
    for (std::uint64_t seed = 5; seed <= 16; seed++) {
      INFO("cell board " << seed);
      carriedOnWithTruth(cellBoard(seed, true), 3, t);
    }
    // goals 5 to 15 moves off
    for (const std::uint64_t seed : {5U, 14U, 44U, 60U, 126U, 151U, 174U, 197U}) {
      INFO("walked cell board " << seed);
      carriedOnWithTruth(walkedCellBoard(seed, 8), 3, t);
    }
    {
      INFO("mini heart 20, copies");
      carriedOnWithTruth(miniHeartBoard(20, 4, true), 6, t);
    }
    {
      INFO("two-stop unit, far");
      carriedOnWithTruth(twoStopUnitBoard(true), 3, t);
    }
    tellCarried(t);
    CHECK(t.boards == 22);
    CHECK(t.runs >= 700);
    CHECK(t.oneWay >= 5);
  }
  SECTION("cell boards") {
    for (std::uint64_t seed = 17; seed <= 400; seed++) {
      INFO("seed " << seed);
      carriedOn(cellBoard(seed, true), 3, t);
    }
    tellCarried(t);
    CHECK(t.boards >= 350);
    CHECK(t.oneEmpty >= 50);
    CHECK(t.moreEmpty >= 50);
    CHECK(t.common >= 10);
    CHECK(t.underBoard >= 10);
  }
  SECTION("cell boards with goals they come to") {
    for (std::uint64_t seed = 1; seed <= 400; seed++) {
      INFO("seed " << seed);
      carriedOn(walkedCellBoard(seed, 8), 3, t);
    }
    tellCarried(t);
    CHECK(t.boards >= 350);
    CHECK(t.noPath == 0);
    CHECK(t.runs >= 1000);
    CHECK(t.underBoard >= 10);
  }
  SECTION("small hearts") {
    // each of the four kinds (two or three cups, two or three small
    // pieces), goals 2, 4 and 6 legs off, with and without copies
    for (std::uint64_t seed = 1; seed <= 40; seed++) {
      for (const int legs : {2, 4, 6}) {
        for (const bool copies : {false, true}) {
          INFO("mini heart " << seed << ", " << legs << " legs, copies " << copies);
          carriedOn(miniHeartBoard(seed, legs, copies), 6, t);
        }
      }
    }
    tellCarried(t);
    CHECK(t.boards >= 200);
    CHECK(t.oneEmpty >= 50);
    CHECK(t.moreEmpty >= 50);
    CHECK(t.oneWay >= 1);
  }
  SECTION("boards with blocks of any shape") {
    for (std::uint64_t seed = 1; seed <= 1500; seed++) {
      INFO("pocket board " << seed);
      bool made = false;
      const GridBoard g = pocketBoard(seed, made);
      if (made) {
        carriedOn(g, 3, t, true, 100000);
      }
    }
    tellCarried(t);
    CHECK(t.boards >= 400);
    CHECK(t.moreEmpty >= 300);
  }
  CHECK(t.outsideWindow == 0);
  CHECK(t.leaked == 0);
  CHECK(t.guard == 0);
}

// The control: a wall of fewer levels than C2 asks is seen. With the edge
// and the level before it alone (as an ordinary level is looked up: its
// two-way moves in the newest two levels), the first level made takes
// arrangements of the searched region for new on these boards; with the
// levels C2 asks for, none.
TEST_CASE("sliding: a carried-on search's first level leaks through a wall of two levels",
          "[sliding][cells][carry]") {
  const auto control = [](const char* name, const GridBoard& g, int grid) {
    INFO(name);
    const SlideSearch search = nestedSearch(grid);
    SlideCarriedAsk ask;
    ask.limit = 300000;
    SlideCarriedCheck c = checkSlideCarriedOn(g.puz, g.pr(), *g.start, search, ask);
    REQUIRE(c.checked);
    REQUIRE(c.fewestBoard.has_value());
    for (unsigned int s = 0; s < *c.fewestBoard; s++) {
      for (unsigned int back = 0; s + back < *c.fewestBoard; back++) {
        ask.cuts.push_back({s, back});
      }
    }
    // what leaks through a wall of so many levels, and how much of it
    // two-way moves reached two levels or more below the cut
    const auto leaked = [&](unsigned int wallLevels, std::uint64_t& twoWay) {
      ask.wallLevels = wallLevels;
      c = checkSlideCarriedOn(g.puz, g.pr(), *g.start, search, ask);
      REQUIRE(c.checked);
      std::uint64_t sum = 0;
      twoWay = 0;
      for (const SlideCarriedRun& r : c.runs) {
        REQUIRE(r.refused.empty());
        for (const SlideCarriedEnd* end : {&r.start, &r.goal}) {
          sum += end->leaked;
          const std::vector<SlideCarriedRepeats>& first = end->made.at(0).repeats;
          for (std::size_t age = 2; age < first.size(); age++) {
            twoWay += first[age].twoWay;
          }
        }
      }
      return sum;
    };
    std::uint64_t twoWay = 0;
    const std::uint64_t thin = leaked(2, twoWay);
    WARN(name << ": " << thin << " arrangements leak through a wall of two levels, " << twoWay
              << " of them reached by two-way moves");
    CHECK(c.wallLevels == 2);
    CHECK(thin > 0);
    // (what an ordinary level's lookup misses whatever its window: a
    // two-way move's repeat is looked up in the newest two levels only)
    CHECK(twoWay > 0);
    const unsigned int asked = c.wallAsked;
    CHECK(leaked(asked, twoWay) == 0);
    CHECK(leaked(0, twoWay) == 0);
    CHECK(c.wallLevels == asked + 1);
  };
  control("two-stop unit", twoStopUnitBoard(true), 3);
  control("relaxed heart", relaxedHeartBoard(), 6);
  control("mini heart 3", miniHeartBoard(3, 4), 6);
  control("walked cell board 4", walkedCellBoard(4, 8), 3);
}

// R3 (a move is undone in two moves at most) is measured, not proven, and
// false where a block that holds a piece turns a corner and closes round
// another (turningHeartBoard: three empty cells): the move back takes
// three. C3 rests on it, and so does the window of three levels of every
// search that has one: here a repeat lies three levels back. What does not
// rest on it holds: C1, C2's two-way moves, C4, C5, C6.
TEST_CASE("sliding: a board where a move takes three to undo breaks the window, not the meeting",
          "[sliding][cells][carry]") {
  const GridBoard g = turningHeartBoard();
  CarriedTally t;
  REQUIRE(carriedOn(g, 3, t, false));
  tellCarried(t);
  CHECK(t.moreEmpty == 1);
  CHECK(t.runs == 105);
  CHECK(t.outsideWindow > 0);
  CHECK(t.leaked == 0);
  // the relaxed puzzle's own search (cuts of 0): the start end's fourth
  // level comes back to the start by a one-way move, three levels back
  SlideCarriedAsk ask;
  ask.limit = 300000;
  ask.cuts.push_back({0, 0});
  ask.steps = 5;
  const SlideSearch search = nestedSearch(3);
  const SlideCarriedCheck c = checkSlideCarriedOn(g.puz, g.pr(), *g.start, search, ask);
  REQUIRE(c.checked);
  CHECK(c.emptyCells == 3);
  CHECK(c.fewestBoard == 14U);
  CHECK(c.fewestRelaxed == 14U);
  const SlideCarriedEnd& end = c.runs.at(0).start;
  REQUIRE(end.made.size() >= 4);
  for (std::size_t made = 0; made < 3; made++) {
    CHECK(end.made[made].outsideWindow == 0);
  }
  CHECK(end.made[3].outsideWindow == 1);
  REQUIRE(oldestRepeat(end.made[3]) == 0);
  CHECK(end.made[3].repeats[0].oneWay == 1);
  CHECK(end.made[3].repeats[0].twoWay == 0);
  // the level search itself: a window of four levels finds that repeat in
  // its oldest level, the guard of decision 0049, which a window of three
  // has not got
  SlideSearch four = search;
  four.relaxed = true;
  four.window = 4;
  four.meetingOnly = true;
  CHECK_FALSE(findSlidePath(g.puz, g.pr(), *g.start, four).has_value());
  CHECK(four.outcome == SlideOutcome::Met);
  CHECK(four.relaxedSearch);
  CHECK(four.windowEdgeRepeats >= 1);
}

namespace {

// One line of a carried-on end's level, as tmp/slide-relax-convert's logs
// have it: the repeats in the board's levels by (cut - newest level), in
// moves.
std::string repeatsText(const SlideCarriedLevel& level) {
  std::string text;
  for (std::size_t age = 0; age < level.repeats.size(); age++) {
    if (level.repeats[age].moves + level.repeats[age].inLevel != 0) {
      text += " " + std::to_string(age) + ":" + std::to_string(level.repeats[age].moves) + " (" +
              std::to_string(level.repeats[age].twoWay) + " two-way, " +
              std::to_string(level.repeats[age].oneWay) + " one-way, " +
              std::to_string(level.repeats[age].inLevel) + " with a stop in the level)";
    }
  }
  return text.empty() ? " none" : text;
}

// The user's puzzle file in tmp/ (git-ignored), a problem of it checked at
// these cuts; what came out is printed and its claims checked.
SlideCarriedCheck measureCarried(const std::string& file, unsigned int problem,
                                 SlideCarriedAsk ask) {
  Result<Puzzle> loaded = io::loadPuzzle(std::filesystem::path("tmp") / file);
  REQUIRE(loaded.has_value());
  const Puzzle& puzzle = *loaded;
  const Problem& pr = puzzle.getProblem(problem);
  const Assembly& start = !pr.getPending().empty() ? pr.getPending().at(0).assembly
                                                   : pr.getSavedSolution(0).getAssembly();
  SlidingOptions options;
  options.optimizedPaths = true;
  options.nested = true;
  const SlideSearch search = slideSearchFor(options, searchGrid(puzzle, pr, options));
  ask.limit = 200000000;
  const SlideCarriedCheck c = checkSlideCarriedOn(puzzle, pr, start, search, ask);
  INFO(c.why);
  REQUIRE(c.checked);
  CHECK(c.endsAgree);
  std::printf("%s, problem %u: %u empty cells, DB %d, DR %d\n", file.c_str(), problem + 1,
              c.emptyCells, c.fewestBoard ? static_cast<int>(*c.fewestBoard) : -1,
              c.fewestRelaxed ? static_cast<int>(*c.fewestRelaxed) : -1);
  CarriedTally t;
  for (const SlideCarriedRun& r : c.runs) {
    REQUIRE(r.refused.empty());
    std::printf("  cuts %u:%u: H %d (the start end %u levels past its cut, the goal end %u)\n",
                r.cuts.start, r.cuts.goal, r.met ? static_cast<int>(*r.met) : -1, r.start.levels,
                r.goal.levels);
    for (const SlideCarriedEnd* end : {&r.start, &r.goal}) {
      const auto own = end == &r.start ? c.relaxedStart : c.relaxedGoal;
      std::printf("    %s end: the board's level %llu, E %llu, the relaxed puzzle's own level "
                  "%llu, K %llu; stops at most %u levels apart; missed by the edge %llu\n",
                  end == &r.start ? "start" : "goal",
                  static_cast<unsigned long long>(end->boardEdge),
                  static_cast<unsigned long long>(end->edge),
                  static_cast<unsigned long long>(end->cut < own.size() ? own[end->cut] : 0),
                  static_cast<unsigned long long>(end->region), end->stopSpread,
                  static_cast<unsigned long long>(end->missedByEdge));
      for (std::size_t made = 0; made < end->made.size() && made < 4; made++) {
        std::printf("      level %zu: %llu new; repeats in the board's levels:%s; outside a "
                    "window of three %llu\n",
                    made + 1, static_cast<unsigned long long>(end->made[made].size),
                    repeatsText(end->made[made]).c_str(),
                    static_cast<unsigned long long>(end->made[made].outsideWindow));
      }
      checkCarriedEnd(c, *end, true, t);
      for (const SlideCarriedLevel& level : end->made) {
        CHECK(level.outsideWindow == 0);
      }
    }
    if (c.fewestBoard) {
      REQUIRE(r.met.has_value());
      CHECK(*r.met >= c.fewestRelaxed.value_or(0));
      CHECK(*r.met <= *c.fewestBoard);
    }
    std::fflush(stdout);
  }
  CHECK(t.leaked == 0);
  return c;
}

}  // namespace

namespace {

// What the identity's check went over.
struct RelaxedOfTally {
  int boards = 0;
  int unchecked = 0;
  int every = 0;
  int oneEmpty = 0;
  int moreEmpty = 0;
  int threeEmpty = 0;
  std::uint64_t arrangements = 0;
  std::uint64_t relaxed = 0;
  // boards on which some relaxed rank stands for several arrangements
  int folded = 0;
};

// The identity on one board (checkRelaxedOf): over every rank of the board
// where they are few, else over what the moves reach from both ends. False
// when the board has no ranked search from both ends or no relaxed puzzle.
bool relaxedOfHolds(const GridBoard& g, int grid, RelaxedOfTally& t,
                    std::uint64_t everyLimit = 3000000) {
  const SlideSearch search = nestedSearch(grid);
  SlideRankSet set;
  set.every = true;
  set.limit = everyLimit;
  SlideRelaxedOfCheck c = checkRelaxedOf(g.puz, g.pr(), *g.start, search, set);
  bool every = c.checked;
  if (!c.checked && c.count > everyLimit) {
    set = SlideRankSet{};
    set.fromGoal = SlideRankSet::kAllMoves;
    set.limit = 400000;
    c = checkRelaxedOf(g.puz, g.pr(), *g.start, search, set);
    every = false;
  }
  if (!c.checked) {
    t.unchecked++;
    return false;
  }
  INFO(c.count << " ranks, divided by " << c.divisor << ", " << c.arrangements
               << " arrangements, " << c.relaxed << " relaxed");
  t.boards++;
  t.every += every ? 1 : 0;
  (c.emptyCells == 1 ? t.oneEmpty : t.moreEmpty)++;
  t.threeEmpty += c.emptyCells >= 3 ? 1 : 0;
  t.arrangements += c.arrangements;
  t.relaxed += c.relaxed;
  t.folded += c.relaxed < c.arrangements ? 1 : 0;
  CHECK(c.arrangements >= 1);
  CHECK(c.refused == 0);
  CHECK(c.differ == 0);
  CHECK(c.outOfOrder == 0);
  CHECK(c.relaxed <= c.arrangements);
  // the count is the relaxed puzzle's count times the divisor: the stops
  // in the empty cells are the rank's last digits and nothing else
  CHECK(c.divisor >= 1);
  CHECK(c.count / c.divisor == c.relaxedCount);
  CHECK(c.count % c.divisor == 0);
  return true;
}

}  // namespace

// The identity the switch of a ranked search in one pass rests on
// (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 11; CellModel::relaxedOf): for
// every arrangement the board's cell model tells, its rank divided by the
// values of the stops in the empty cells is the rank the relaxed puzzle's
// search gives it, and dividing keeps the order. The two ranks come from
// two models over two sets of tables (the relaxed puzzle's have the loose
// stops), each made as its search makes it. Boards with one empty cell and
// with several, a block of several cells, copies of a small piece and of a
// block, blocks of any shape; every rank of the board where they are few.
TEST_CASE("sliding: a rank without its stops is the relaxed puzzle's rank",
          "[sliding][cells][relaxed][carry]") {
  RelaxedOfTally t;
  for (std::uint64_t seed = 1; seed <= 40; seed++) {
    INFO("cell board " << seed);
    (void)relaxedOfHolds(cellBoard(seed, true), 3, t);
  }
  for (const std::uint64_t seed : {4U, 125U}) {
    INFO("walked cell board " << seed);
    CHECK(relaxedOfHolds(walkedCellBoard(seed, 8), 3, t));
  }
  // a small "1 to 8 Heart" (a block of two cells), with copies and without
  for (std::uint64_t seed = 1; seed <= 12; seed++) {
    INFO("mini heart " << seed);
    (void)relaxedOfHolds(miniHeartBoard(seed, 4, seed % 2 == 0), 6, t);
  }
  {
    INFO("two-stop units");
    CHECK(relaxedOfHolds(twoStopUnitBoard(false), 3, t));
    CHECK(relaxedOfHolds(twoStopUnitBoard(true), 3, t));
  }
  {
    INFO("relaxed heart");
    CHECK(relaxedOfHolds(relaxedHeartBoard(), 6, t));
  }
  {
    INFO("turning heart (three empty cells)");
    CHECK(relaxedOfHolds(turningHeartBoard(), 3, t));
  }
  // blocks of any shape, three empty cells and more among them
  for (std::uint64_t seed = 1; seed <= 150; seed++) {
    bool made = false;
    const GridBoard g = pocketBoard(seed, made);
    INFO("pocket board " << seed);
    if (made) {
      (void)relaxedOfHolds(g, 3, t);
    }
  }
  std::printf("the identity: %d boards (%d over every rank, %d with one empty cell, %d with "
              "more, %d with three or more, %d not ranked from both ends or not relaxed), %llu "
              "arrangements as %llu relaxed, fewer on %d boards\n",
              t.boards, t.every, t.oneEmpty, t.moreEmpty, t.threeEmpty, t.unchecked,
              static_cast<unsigned long long>(t.arrangements),
              static_cast<unsigned long long>(t.relaxed), t.folded);
  CHECK(t.boards >= 60);
  CHECK(t.every >= 30);
  CHECK(t.oneEmpty >= 10);
  CHECK(t.moreEmpty >= 10);
  CHECK(t.threeEmpty >= 3);
  CHECK(t.folded >= 30);
  CHECK(t.arrangements > 100000);
}

TEST_CASE("sliding: a rank without its stops is the relaxed puzzle's rank on more boards",
          "[sliding][cells][relaxed][carry][slow]") {
  RelaxedOfTally t;
  for (std::uint64_t seed = 41; seed <= 400; seed++) {
    INFO("cell board " << seed);
    (void)relaxedOfHolds(cellBoard(seed, true), 3, t);
  }
  for (std::uint64_t seed = 1; seed <= 60; seed++) {
    for (const int legs : {2, 6}) {
      INFO("walked cell board " << seed << ", " << legs << " legs");
      (void)relaxedOfHolds(walkedCellBoard(seed, legs), 3, t);
    }
  }
  for (std::uint64_t seed = 13; seed <= 60; seed++) {
    for (const bool copies : {false, true}) {
      INFO("mini heart " << seed << (copies ? " with copies" : ""));
      (void)relaxedOfHolds(miniHeartBoard(seed, 4, copies), 6, t);
    }
  }
  for (std::uint64_t seed = 151; seed <= 1500; seed++) {
    bool made = false;
    const GridBoard g = pocketBoard(seed, made);
    INFO("pocket board " << seed);
    if (made) {
      (void)relaxedOfHolds(g, 3, t);
    }
  }
  std::printf("the identity: %d boards (%d over every rank, %d with one empty cell, %d with "
              "more, %d with three or more, %d not ranked from both ends or not relaxed), %llu "
              "arrangements as %llu relaxed, fewer on %d boards\n",
              t.boards, t.every, t.oneEmpty, t.moreEmpty, t.threeEmpty, t.unchecked,
              static_cast<unsigned long long>(t.arrangements),
              static_cast<unsigned long long>(t.relaxed), t.folded);
  CHECK(t.boards >= 600);
  CHECK(t.threeEmpty >= 50);
  CHECK(t.arrangements > 2000000);
}

// The identity on the user's boards, sampled (tmp/, git-ignored; run by
// hand from the repository's folder with the release build): what the moves
// reach from each end to a depth.
TEST_CASE("sliding: a rank without its stops is the relaxed puzzle's rank on 6 Heart and Board 1",
          "[.][carry-measured]") {
  const auto sampled = [](const std::string& file, unsigned int problem, unsigned int depth) {
    Result<Puzzle> loaded = io::loadPuzzle(std::filesystem::path("tmp") / file);
    REQUIRE(loaded.has_value());
    const Puzzle& puzzle = *loaded;
    const Problem& pr = puzzle.getProblem(problem);
    const Assembly& start = !pr.getPending().empty() ? pr.getPending().at(0).assembly
                                                     : pr.getSavedSolution(0).getAssembly();
    SlidingOptions options;
    options.optimizedPaths = true;
    options.nested = true;
    const SlideSearch search = slideSearchFor(options, searchGrid(puzzle, pr, options));
    SlideRankSet set;
    set.fromStart = depth;
    set.fromGoal = depth;
    set.limit = 200000000;
    const SlideRelaxedOfCheck c = checkRelaxedOf(puzzle, pr, start, search, set);
    INFO(c.why);
    REQUIRE(c.checked);
    std::printf("%s, problem %u, %u moves from each end: %llu ranks, divided by %llu (%zu empty "
                "cells), %llu arrangements as %llu relaxed; %llu refused, %llu differ, %llu out "
                "of order\n",
                file.c_str(), problem + 1, depth, static_cast<unsigned long long>(c.count),
                static_cast<unsigned long long>(c.divisor), c.emptyCells,
                static_cast<unsigned long long>(c.arrangements),
                static_cast<unsigned long long>(c.relaxed),
                static_cast<unsigned long long>(c.refused),
                static_cast<unsigned long long>(c.differ),
                static_cast<unsigned long long>(c.outOfOrder));
    CHECK(c.complete);
    CHECK(c.refused == 0);
    CHECK(c.differ == 0);
    CHECK(c.outOfOrder == 0);
    CHECK(c.count / c.divisor == c.relaxedCount);
    CHECK(c.count % c.divisor == 0);
    CHECK(c.relaxed < c.arrangements);
    return c;
  };
  SECTION("6 Heart") {
    for (unsigned int problem = 0; problem < 3; problem++) {
      CHECK(sampled("Abe.1 to 6 Heart.xmpuzzle", problem, 16).emptyCells == 2);
    }
  }
  SECTION("8 Heart, Board 1") {
    const SlideRelaxedOfCheck c = sampled("Abe.1 to 8 Heart.xmpuzzle", 0, 36);
    CHECK(c.emptyCells == 1);
    CHECK(c.arrangements > 1000000);
  }
}


// The measurements of docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md ("What was
// measured"), from the scratch copies of the user's files in tmp/, which
// are no fixtures: run by hand from the repository's folder, by no suite.
// About 18 minutes in the release build, a section at a time (Board 1 two,
// 6 Heart's problems five, nine and three), and 12 GB at its most (6
// Heart's problem 2).
TEST_CASE("sliding: the carried-on check gives the plan's measurements on 6 Heart and Board 1",
          "[.][carry-measured]") {
  const std::string six = "Abe.1 to 6 Heart.xmpuzzle";
  const auto h = [](const SlideCarriedCheck& c, std::size_t run) { return c.runs.at(run).met; };
  SECTION("6 Heart, problem 1") {
    SlideCarriedAsk ask;
    ask.cuts = {{8, 8}, {14, 14}, {20, 20}, {24, 24}, {12, 22}};
    const SlideCarriedCheck c = measureCarried(six, 0, ask);
    CHECK(c.emptyCells == 2);
    CHECK(c.fewestBoard == 50U);
    CHECK(c.fewestRelaxed == 50U);
    for (std::size_t run = 0; run < c.runs.size(); run++) {
      CHECK(h(c, run) == 50U);
    }
  }
  SECTION("6 Heart, problem 2") {
    SlideCarriedAsk ask;
    ask.cuts = {{10, 10}, {18, 18}, {24, 24}, {27, 27}, {14, 25}};
    const SlideCarriedCheck c = measureCarried(six, 1, ask);
    CHECK(c.fewestBoard == 56U);
    CHECK(c.fewestRelaxed == 55U);
    CHECK(h(c, 0) == 55U);
    for (std::size_t run = 1; run < c.runs.size(); run++) {
      CHECK(h(c, run) == 56U);
    }
  }
  SECTION("6 Heart, problem 3") {
    SlideCarriedAsk ask;
    ask.cuts = {{10, 10}, {16, 16}, {22, 22}, {9, 20}};
    const SlideCarriedCheck c = measureCarried(six, 2, ask);
    CHECK(c.fewestBoard == 47U);
    CHECK(c.fewestRelaxed == 47U);
    for (std::size_t run = 0; run < c.runs.size(); run++) {
      CHECK(h(c, run) == 47U);
    }
  }
  SECTION("8 Heart, Board 1, to 38 moves an end") {
    SlideCarriedAsk ask;
    ask.cuts = {{10, 10}, {14, 14}, {18, 18}, {21, 21}, {26, 26},
                {32, 32}, {36, 36}, {38, 38}, {30, 38}};
    ask.steps = 5;
    ask.fewest = false;
    const SlideCarriedCheck c = measureCarried("Abe.1 to 8 Heart.xmpuzzle", 0, ask);
    CHECK(c.emptyCells == 1);
    // the plan's numbers at 38 moves an end: E 0.70 of the board's level
    // and 1.06 of the relaxed puzzle's own, the first level 1.15 of E
    const SlideCarriedRun& deep = c.runs.at(7);
    CHECK_FALSE(deep.met.has_value());
    CHECK(deep.start.boardEdge == 661008);
    CHECK(deep.start.edge == 465567);
    CHECK(deep.goal.edge == 477108);
    CHECK(c.relaxedStart.at(38) == 440166);
    CHECK(deep.start.region == 1894594);
    REQUIRE(deep.start.made.size() == 5);
    CHECK(deep.start.made[0].size == 533223);
    CHECK(deep.start.made[4].size == 1259722);
    CHECK(deep.goal.made[4].size == 1267871);
    // the first level's repeats, in moves: levels d, d - 1 and d - 2 only
    REQUIRE(oldestRepeat(deep.start.made[0]) == 2);
    CHECK(deep.start.made[0].repeats[0].moves == 246328);
    CHECK(deep.start.made[0].repeats[1].moves == 499178);
    CHECK(deep.start.made[0].repeats[2].moves == 57741);
    REQUIRE(oldestRepeat(deep.goal.made[0]) == 2);
    CHECK(deep.goal.made[0].repeats[2].moves == 46677);
    CHECK(deep.start.stopSpread == 1);
  }
}
