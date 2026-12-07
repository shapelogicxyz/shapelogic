// SPDX-License-Identifier: GPL-3.0-or-later
// A sliding puzzle played by hand (sliding_play.h, and the layouts of
// model/sliding.h it stands on): where a game starts, where one move can
// take a piece, a list of moves made and its routes, the goal as the search
// judges it, and a position made the problem's starts or goals. The rules
// are the search's, so its own paths are replayed as the check.
#include "../model/model_test_helpers.h"

#include "shapelogic/grid/grid_type.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/model/assembly.h"
#include "shapelogic/model/disassembly.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/slide_marks.h"
#include "shapelogic/model/sliding.h"
#include "shapelogic/solve/sliding_play.h"
#include "shapelogic/solve/sliding_search.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace sl;
using namespace sl::sliding;

namespace {

constexpr int kFilled = Voxel::kFilled;
constexpr int kVariable = Voxel::kVariable;
constexpr int kEmpty = Voxel::kEmpty;

// A piece of a board built from rectangles: w by h, a shape of its own,
// its lowest corner at (x, y); (goalX, goalY) is where it must end, or
// negative when it may end anywhere.
struct Block {
  unsigned int w;
  unsigned int h;
  int x;
  int y;
  int goalX;
  int goalY;
};

struct Game {
  Puzzle puz{GridType(GridKind::Sliding)};
  [[nodiscard]] const Problem& pr() const { return puz.getProblem(0); }
  [[nodiscard]] Problem& pr() { return puz.getProblem(0); }
  [[nodiscard]] Voxel& board() { return puz.getShape(0); }
};

// A board of w by h cells, all floor, with the blocks at their starts.
Game game(unsigned int w, unsigned int h, const std::vector<Block>& blocks) {
  Game g;
  const unsigned int trayId = addStartGoalShape(g.puz, w, h);
  for (const Block& b : blocks) {
    const unsigned int id = g.puz.addShape(b.w, b.h, 1);
    for (unsigned int y = 0; y < b.h; y++) {
      for (unsigned int x = 0; x < b.w; x++) {
        g.puz.getShape(id).setState(x, y, 0, kFilled);
        Voxel& tray = g.puz.getShape(trayId);
        tray.setStartPiece(static_cast<unsigned int>(b.x) + x, static_cast<unsigned int>(b.y) + y,
                           0, id + 1);
        if (b.goalX >= 0) {
          tray.setGoalPiece(tray.getIndex(static_cast<unsigned int>(b.goalX) + x,
                                          static_cast<unsigned int>(b.goalY) + y, 0),
                            id + 1);
        }
      }
    }
  }
  syncSlidingProblems(g.puz);
  return g;
}

// A unit piece with `copies` copies in problem 0, its starts and goals at
// the cells given (y = 0).
unsigned int unitCopies(Game& g, unsigned int copies, const std::vector<int>& starts,
                        const std::vector<int>& goals) {
  const unsigned int id = g.puz.addShape(1, 1, 1);
  g.puz.getShape(id).setState(0, 0, 0, kFilled);
  g.pr().setShapeMaximum(g.puz, id, copies);
  for (const bool goal : {false, true}) {
    for (const int x : goal ? goals : starts) {
      REQUIRE(stampPiece(&g.board(), &g.pr().editSlideMarks(), &g.puz.getShape(id), id, x, 0, 0,
                         goal, copies)
                  .empty());
    }
  }
  return id;
}

// The start layout, which the problem must have.
std::vector<TrayCell> startOf(const Game& g) {
  std::string why;
  const std::optional<std::vector<TrayCell>> at = startLayout(g.puz, g.pr(), &why);
  INFO(why);
  REQUIRE(at.has_value());
  return *at;
}

// The layout as an assembly, for the search: each hotspot's cell.
Assembly assemblyOf(const Puzzle& puz, const Problem& pr, const std::vector<TrayCell>& at) {
  Assembly a(puz.getGridType());
  const std::vector<LayoutPiece> pieces = layoutPieces(pr);
  for (std::size_t i = 0; i < pieces.size(); i++) {
    const Voxel& v = puz.getShape(pieces[i].shapeId);
    // the lowest corner of the piece in its own grid
    const TrayCell low = layoutCells(v, {0, 0, 0}).empty() ? TrayCell{0, 0, 0} : [&v] {
      TrayCell m{static_cast<int>(v.getX()), static_cast<int>(v.getY()),
                 static_cast<int>(v.getZ())};
      for (unsigned int z = 0; z < v.getZ(); z++) {
        for (unsigned int y = 0; y < v.getY(); y++) {
          for (unsigned int x = 0; x < v.getX(); x++) {
            if (v.getState(x, y, z) != kEmpty) {
              m = {std::min(m[0], static_cast<int>(x)), std::min(m[1], static_cast<int>(y)),
                   std::min(m[2], static_cast<int>(z))};
            }
          }
        }
      }
      return m;
    }();
    a.addPlacement(0, at[i][0] - low[0] + v.getHx(), at[i][1] - low[1] + v.getHy(),
                   at[i][2] - low[2] + v.getHz());
  }
  return a;
}

// A search's path as the moves of a game: each step's movers and shift.
std::vector<PlayMove> movesOf(const Separation& path) {
  std::vector<PlayMove> moves;
  for (unsigned int step = 0; step < path.getMoves(); step++) {
    const State& a = path.getState(step);
    const State& b = path.getState(step + 1);
    PlayMove m;
    for (unsigned int i = 0; i < path.getPieceNumber(); i++) {
      const SlideShift d{b.getX(i) - a.getX(i), b.getY(i) - a.getY(i), b.getZ(i) - a.getZ(i)};
      if (d != SlideShift{0, 0, 0}) {
        m.movers.push_back(i);
        m.by = d;
      }
    }
    moves.push_back(std::move(m));
  }
  return moves;
}

// The shifts a group can reach, as a set.
std::set<SlideShift> shifts(const PlayGroup& g) {
  std::set<SlideShift> out;
  for (const PlayStop& s : g.stops) {
    out.insert(s.by);
  }
  return out;
}

// The stops of a group that give the goal.
std::set<SlideShift> solvedStops(const PlayGroup& g) {
  std::set<SlideShift> out;
  for (const PlayStop& s : g.stops) {
    if (s.solved) {
      out.insert(s.by);
    }
  }
  return out;
}

// Klotski, as test_sliding.cpp has it: the 2x2 block to the bottom center.
const std::vector<Block> kKlotski = {
    {2, 2, 1, 0, 1, 3},   {1, 2, 0, 0, -1, -1}, {1, 2, 3, 0, -1, -1}, {1, 2, 0, 2, -1, -1},
    {1, 2, 3, 2, -1, -1}, {2, 1, 1, 2, -1, -1}, {1, 1, 1, 3, -1, -1}, {1, 1, 2, 3, -1, -1},
    {1, 1, 0, 4, -1, -1}, {1, 1, 3, 4, -1, -1},
};

}  // namespace

TEST_CASE("sliding play: a game starts where the starts put the pieces", "[sliding][play]") {
  // the 81-move puzzle's file: ten pieces, the 2x2 block's goal
  const Puzzle puz = test::loadFixture("test_sliding_solver.xmpuzzle");
  const Problem& pr = puz.getProblem(0);
  const PlayStart start = playStart(puz, pr);
  INFO(start.error);
  REQUIRE(start.error.empty());
  REQUIRE(start.pieces.size() == 10);
  CHECK(start.hasGoal);
  CHECK_FALSE(start.solved);

  // each piece covers its own start marks, and together all of them
  const Voxel& tray = pr.resultShape(puz);
  const SlideMarks& marks = pr.slideMarks();
  const std::vector<LayoutPiece> list = layoutPieces(pr);
  REQUIRE(list.size() == start.pieces.size());
  std::size_t covered = 0;
  for (std::size_t i = 0; i < start.pieces.size(); i++) {
    const PlayPiece& p = start.pieces[i];
    CHECK(p.shapeId == list[i].shapeId);
    REQUIRE_FALSE(p.cells.empty());
    for (const TrayCell& c : p.cells) {
      // from the lowest corner: no cell before it
      CHECK((c[0] >= 0 && c[1] >= 0 && c[2] >= 0));
      const unsigned int at =
          tray.getIndex(static_cast<unsigned int>(p.at[0] + c[0]),
                        static_cast<unsigned int>(p.at[1] + c[1]),
                        static_cast<unsigned int>(p.at[2] + c[2]));
      CHECK(marks.start(at) == p.shapeId + 1);
      covered++;
    }
    CHECK(layoutCells(puz.getShape(p.shapeId), p.at).size() == p.cells.size());
    // the corner in the shape's own grid: its cells there are the piece's
    const Voxel& shape = puz.getShape(p.shapeId);
    for (const TrayCell& c : p.cells) {
      CHECK(shape.getState(static_cast<unsigned int>(p.origin[0] + c[0]),
                           static_cast<unsigned int>(p.origin[1] + c[1]),
                           static_cast<unsigned int>(p.origin[2] + c[2])) != kEmpty);
    }
  }
  std::size_t marked = 0;
  for (unsigned int i = 0; i < tray.getXYZ(); i++) {
    marked += marks.start(i) != 0 ? 1 : 0;
  }
  CHECK(covered == marked);
}

TEST_CASE("sliding play: a turn is one move, and its route has the corner", "[sliding][play]") {
  // a unit in the corner of a 2x2 board, its goal the opposite corner
  const Game g = game(2, 2, {{1, 1, 0, 0, 1, 1}});
  const std::vector<TrayCell> at = startOf(g);
  CHECK(at == std::vector<TrayCell>{{0, 0, 0}});

  const auto reach = playReach(g.puz, g.pr(), at, 0, {});
  REQUIRE(reach.has_value());
  REQUIRE(reach->size() == 1);
  const PlayGroup& alone = reach->front();
  CHECK(alone.movers == std::vector<unsigned int>{0});
  CHECK(shifts(alone) == std::set<SlideShift>{{1, 0, 0}, {0, 1, 0}, {1, 1, 0}});
  CHECK(solvedStops(alone) == std::set<SlideShift>{{1, 1, 0}});
  // nearest first: the corner's far side is last
  CHECK(alone.stops.back().by == SlideShift{1, 1, 0});

  const std::vector<PlayMove> moves{{{0}, {1, 1, 0}}};
  const auto replay = playReplay(g.puz, g.pr(), at, moves, {});
  REQUIRE(replay.has_value());
  CHECK(replay->error.empty());
  CHECK_FALSE(replay->solved);
  REQUIRE(replay->steps.size() == 1);
  const std::vector<SlideShift>& route = replay->steps[0].route;
  REQUIRE(route.size() == 3);
  CHECK(route.front() == SlideShift{0, 0, 0});
  CHECK(route.back() == SlideShift{1, 1, 0});
  CHECK(replay->steps[0].solved);

  // no moves: only whether the position is the goal
  const auto none = playReplay(g.puz, g.pr(), std::vector<TrayCell>{{1, 1, 0}}, {}, {});
  REQUIRE(none.has_value());
  CHECK(none->solved);
  CHECK(none->steps.empty());
  CHECK(none->error.empty());
}

TEST_CASE("sliding play: a piece cannot pass another", "[sliding][play]") {
  // two units side by side at the left of a row of three
  const Game g = game(3, 1, {{1, 1, 0, 0, 2, 0}, {1, 1, 1, 0, -1, -1}});
  const std::vector<TrayCell> at = startOf(g);

  const auto left = playReach(g.puz, g.pr(), at, 0, {});
  REQUIRE(left.has_value());
  REQUIRE(left->size() == 1);
  CHECK(left->front().stops.empty());
  const auto right = playReach(g.puz, g.pr(), at, 1, {});
  REQUIRE(right.has_value());
  CHECK(shifts(right->front()) == std::set<SlideShift>{{1, 0, 0}});

  // the second move cannot be made: the first is kept
  const std::vector<PlayMove> moves{{{1}, {1, 0, 0}}, {{0}, {2, 0, 0}}, {{0}, {1, 0, 0}}};
  const auto replay = playReplay(g.puz, g.pr(), at, moves, {});
  REQUIRE(replay.has_value());
  CHECK(replay->steps.size() == 1);
  CHECK(replay->error.find("cannot get there") != std::string::npos);

  // moves that are none
  for (const PlayMove& bad : std::vector<PlayMove>{
           {{0}, {0, 0, 0}}, {{}, {1, 0, 0}}, {{7}, {1, 0, 0}}, {{1, 1}, {1, 0, 0}},
           {{0, 1}, {1, 0, 0}}, {{1}, {0, 0, 1}}}) {
    const std::vector<PlayMove> one{bad};
    const auto r = playReplay(g.puz, g.pr(), at, one, {});
    REQUIRE(r.has_value());
    CHECK(r->steps.empty());
    CHECK_FALSE(r->error.empty());
  }
}

TEST_CASE("sliding play: the search's Klotski path is 81 moves of a game", "[sliding][play]") {
  Game g = game(4, 5, kKlotski);
  const std::vector<TrayCell> at = startOf(g);
  REQUIRE(at.size() == kKlotski.size());
  for (std::size_t i = 0; i < at.size(); i++) {
    CHECK(at[i] == TrayCell{kKlotski[i].x, kKlotski[i].y, 0});
  }
  const Assembly start = assemblyOf(g.puz, g.pr(), at);
  const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), start);
  REQUIRE(path.has_value());
  REQUIRE(path->getMoves() == 81);

  const std::vector<PlayMove> moves = movesOf(*path);
  const auto replay = playReplay(g.puz, g.pr(), at, moves, {});
  REQUIRE(replay.has_value());
  INFO(replay->error);
  REQUIRE(replay->steps.size() == 81);
  CHECK(replay->error.empty());
  for (unsigned int k = 0; k < 81; k++) {
    INFO("move " << k);
    // only the last position is the goal, and the routes are a solution's
    CHECK(replay->steps[k].solved == (k == 80));
    CHECK(replay->steps[k].route == slideRoute(g.puz, g.pr(), *path, k, nullptr));
    CHECK(moves[k].movers.size() == 1);
  }

  // every move is one a piece's reach offers, with the same verdict
  std::vector<TrayCell> now = at;
  for (unsigned int k = 0; k < 81; k++) {
    const unsigned int piece = moves[k].movers.front();
    const auto reach = playReach(g.puz, g.pr(), now, piece, {});
    REQUIRE(reach.has_value());
    INFO("move " << k);
    CHECK(shifts(reach->front()).contains(moves[k].by));
    CHECK(solvedStops(reach->front()).contains(moves[k].by) == (k == 80));
    for (std::size_t a = 0; a < 3; a++) {
      now[piece][a] += moves[k].by[a];
    }
  }

  // a place is the piece's corner on the board: where the piece is drawn
  // in its grid, and its hotspot, play no part
  const auto before = playReach(g.puz, g.pr(), at, 0, {});
  REQUIRE(before.has_value());
  g.puz.getShape(1).setHotspot(1, 1, 0);
  CHECK(startOf(g) == at);
  const auto after = playReach(g.puz, g.pr(), at, 0, {});
  REQUIRE(after.has_value());
  CHECK(shifts(after->front()) == shifts(before->front()));
  const auto again = playReplay(g.puz, g.pr(), at, moves, {});
  REQUIRE(again.has_value());
  CHECK(again->steps.size() == 81);
}

TEST_CASE("sliding play: any copy of a piece fills any of its goals", "[sliding][play]") {
  // two copies of a unit at the left of a row of three, their goals at its right
  Game g = game(3, 1, {});
  unitCopies(g, 2, {0, 1}, {1, 2});
  const std::vector<TrayCell> at = startOf(g);
  CHECK(at == std::vector<TrayCell>{{0, 0, 0}, {1, 0, 0}});
  const PlayStart start = playStart(g.puz, g.pr());
  REQUIRE(start.error.empty());
  CHECK(start.pieces.size() == 2);
  CHECK_FALSE(start.solved);

  // the second copy takes the far goal, the first the one the second started on
  const std::vector<PlayMove> moves{{{1}, {1, 0, 0}}, {{0}, {1, 0, 0}}};
  const auto replay = playReplay(g.puz, g.pr(), at, moves, {});
  REQUIRE(replay.has_value());
  REQUIRE(replay->steps.size() == 2);
  CHECK_FALSE(replay->steps[0].solved);
  CHECK(replay->steps[1].solved);

  // one goal for two copies: one fills it, the other ends anywhere
  Game one = game(3, 1, {});
  unitCopies(one, 2, {0, 1}, {2});
  const std::vector<PlayMove> single{{{1}, {1, 0, 0}}};
  const auto partial = playReplay(one.puz, one.pr(), startOf(one), single, {});
  REQUIRE(partial.has_value());
  REQUIRE(partial->steps.size() == 1);
  CHECK(partial->steps[0].solved);
}

TEST_CASE("sliding play: a piece may rest on a corridor, where nothing is solved",
          "[sliding][play]") {
  // a row of four, its second cell a corridor: A on its goal at the right
  // end, B with no goal at the left
  Game g = game(4, 1, {{1, 1, 3, 0, 3, 0}, {1, 1, 0, 0, -1, -1}});
  g.board().setState(1, 0, 0, kVariable);
  const std::vector<TrayCell> at = startOf(g);
  const PlayStart start = playStart(g.puz, g.pr());
  REQUIRE(start.error.empty());
  CHECK(start.solved);

  const auto reach = playReach(g.puz, g.pr(), at, 1, {});
  REQUIRE(reach.has_value());
  // B crosses the corridor and may stop on it, but that is no goal
  CHECK(shifts(reach->front()) == std::set<SlideShift>{{1, 0, 0}, {2, 0, 0}});
  CHECK(solvedStops(reach->front()) == std::set<SlideShift>{{2, 0, 0}});

  const std::vector<PlayMove> moves{{{1}, {1, 0, 0}}, {{1}, {1, 0, 0}}};
  const auto replay = playReplay(g.puz, g.pr(), at, moves, {});
  REQUIRE(replay.has_value());
  CHECK(replay->solved);
  REQUIRE(replay->steps.size() == 2);
  CHECK_FALSE(replay->steps[0].solved);
  CHECK(replay->steps[1].solved);
}

TEST_CASE("sliding play: without goals nothing is solved", "[sliding][play]") {
  const Game g = game(3, 1, {{1, 1, 0, 0, -1, -1}});
  const PlayStart start = playStart(g.puz, g.pr());
  REQUIRE(start.error.empty());
  CHECK_FALSE(start.hasGoal);
  CHECK_FALSE(start.solved);
  const auto reach = playReach(g.puz, g.pr(), startOf(g), 0, {});
  REQUIRE(reach.has_value());
  CHECK(reach->front().stops.size() == 2);
  CHECK(solvedStops(reach->front()).empty());
}

TEST_CASE("sliding play: a piece carries what is nested in it, and moves what it is nested "
          "in, only with nested slides",
          "[sliding][play]") {
  // the Cave and the Smile in its pocket (test_sliding.cpp's nested puzzle)
  const Puzzle puz = test::loadFixture("sliding/test_sliding_nested.xmpuzzle");
  const Problem& pr = puz.getProblem(0);
  const PlayStart start = playStart(puz, pr);
  INFO(start.error);
  REQUIRE(start.error.empty());
  REQUIRE(start.pieces.size() == 6);
  std::vector<TrayCell> at;
  for (const PlayPiece& p : start.pieces) {
    at.push_back(p.at);
  }

  PlayRules nested;
  nested.nested = true;
  unsigned int pairs = 0;
  for (unsigned int piece = 0; piece < 6; piece++) {
    const auto alone = playReach(puz, pr, at, piece, {});
    REQUIRE(alone.has_value());
    CHECK(alone->size() == 1);
    const auto with = playReach(puz, pr, at, piece, nested);
    REQUIRE(with.has_value());
    CHECK(with->front().movers == std::vector<unsigned int>{piece});
    if (with->size() > 1) {
      pairs++;
      // the Cave carrying the Smile, also when the Smile is dragged: pushed
      // into the Cave's walls it takes the Cave along, the Cave's move
      CHECK(with->size() == 2);
      std::vector<unsigned int> group = (*with)[1].movers;
      CHECK(group.front() == 4);
      std::ranges::sort(group);
      CHECK(group == std::vector<unsigned int>{4, 5});
      const auto cave = playReach(puz, pr, at, 4, nested);
      REQUIRE(cave.has_value());
      REQUIRE(cave->size() == 2);
      CHECK((*with)[1].movers == (*cave)[1].movers);
      CHECK(shifts((*with)[1]) == shifts((*cave)[1]));
    }
  }
  CHECK(pairs == 2);

  // the search's path with nested slides is a game with them, and none without
  SlideSearch search;
  search.nested = true;
  const std::optional<Separation> path =
      findSlidePath(puz, pr, assemblyOf(puz, pr, at), search);
  REQUIRE(path.has_value());
  const std::vector<PlayMove> moves = movesOf(*path);
  const auto replay = playReplay(puz, pr, at, moves, nested);
  REQUIRE(replay.has_value());
  INFO(replay->error);
  REQUIRE(replay->steps.size() == moves.size());
  CHECK(replay->steps.back().solved);
  for (unsigned int k = 0; k < moves.size(); k++) {
    INFO("move " << k);
    CHECK(replay->steps[k].route == slideRoute(puz, pr, *path, k, nullptr));
  }
  const auto plain = playReplay(puz, pr, at, moves, {});
  REQUIRE(plain.has_value());
  CHECK(plain->steps.size() < moves.size());
  CHECK(plain->error.find("do not move as one") != std::string::npos);
  CHECK(moves[plain->steps.size()].movers.size() == 2);
}

TEST_CASE("sliding play: a piece stays in its layer unless vertical moves are allowed",
          "[sliding][play]") {
  // two units in a row of three, two layers deep: the left one's goal is
  // past the other
  Game g = game(3, 1, {{1, 1, 0, 0, 2, 0}, {1, 1, 1, 0, 1, 0}});
  g.board().resize(3, 1, 2, kFilled);
  const std::vector<TrayCell> at = startOf(g);
  CHECK(at == std::vector<TrayCell>{{0, 0, 0}, {1, 0, 0}});

  const auto flat = playReach(g.puz, g.pr(), at, 0, {});
  REQUIRE(flat.has_value());
  CHECK(flat->front().stops.empty());
  const std::vector<PlayMove> over{{{0}, {2, 0, 0}}};
  const auto refused = playReplay(g.puz, g.pr(), at, over, {});
  REQUIRE(refused.has_value());
  CHECK(refused->steps.empty());

  PlayRules vertical;
  vertical.verticalMoves = true;
  const auto lifted = playReach(g.puz, g.pr(), at, 0, vertical);
  REQUIRE(lifted.has_value());
  CHECK(shifts(lifted->front()) ==
        std::set<SlideShift>{{0, 0, 1}, {1, 0, 1}, {2, 0, 1}, {2, 0, 0}});
  CHECK(solvedStops(lifted->front()) == std::set<SlideShift>{{2, 0, 0}});
  const auto replay = playReplay(g.puz, g.pr(), at, over, vertical);
  REQUIRE(replay.has_value());
  REQUIRE(replay->steps.size() == 1);
  // up, across, down
  CHECK(replay->steps[0].route ==
        std::vector<SlideShift>{{0, 0, 0}, {0, 0, 1}, {2, 0, 1}, {2, 0, 0}});
  CHECK(replay->steps[0].solved);
}

TEST_CASE("sliding play: a problem whose starts place no layout is not played",
          "[sliding][play]") {
  // the older model, a tray painted in piece colors: no board
  const Puzzle old = test::loadFixture("sliding/slide_turn.xmpuzzle");
  const PlayStart painted = playStart(old, old.getProblem(0));
  CHECK(painted.error.find("no board") != std::string::npos);
  CHECK(painted.pieces.empty());
  CHECK_FALSE(painted.solved);
  // a file of the original's, its starts kept in the board's colors, is
  // converted as it loads and is played
  const Puzzle converted = test::loadFixture("sliding/slide_klotski.xmpuzzle");
  const PlayStart klotski = playStart(converted, converted.getProblem(0));
  CHECK(klotski.error.empty());
  CHECK(klotski.pieces.size() == 10);

  // no pieces
  const Game bare = game(3, 1, {});
  CHECK(playStart(bare.puz, bare.pr()).error.find("no pieces") != std::string::npos);

  // a copy without a start
  Game two = game(3, 1, {});
  const unsigned int unit = unitCopies(two, 2, {0}, {2});
  std::string why;
  CHECK_FALSE(startLayout(two.puz, two.pr(), &why).has_value());
  CHECK(why.find("1 start for its 2 copies") != std::string::npos);
  CHECK(playStart(two.puz, two.pr()).error == why);

  // no start at all
  REQUIRE(clearStamp(&two.pr().editSlideMarks(), unit, false));
  CHECK_FALSE(startLayout(two.puz, two.pr(), &why).has_value());
  CHECK(why.find("has no start") != std::string::npos);

  // a start that is not the whole piece
  Game part = game(3, 1, {{2, 1, 0, 0, -1, -1}});
  part.pr().editSlideMarks().set(1, false, 0);
  CHECK_FALSE(startLayout(part.puz, part.pr(), &why).has_value());
  CHECK(why.find("not the whole piece") != std::string::npos);
}

TEST_CASE("sliding play: places that are no position are refused", "[sliding][play]") {
  const Game g = game(3, 2, {{2, 1, 0, 0, -1, -1}, {1, 1, 0, 1, -1, -1}});
  const std::vector<TrayCell> at = startOf(g);
  REQUIRE(playReach(g.puz, g.pr(), at, 1, {}).has_value());

  const auto refusedWith = [&g](const std::vector<TrayCell>& places, const std::string& what) {
    const auto reach = playReach(g.puz, g.pr(), places, 0, {});
    REQUIRE_FALSE(reach.has_value());
    CHECK(reach.error().code == Errc::InvalidArgument);
    INFO(reach.error().message);
    CHECK(reach.error().message.find(what) != std::string::npos);
    const auto replay = playReplay(g.puz, g.pr(), places, {}, {});
    REQUIRE_FALSE(replay.has_value());
    CHECK(replay.error().code == Errc::InvalidArgument);
    CHECK_FALSE(layoutRefusal(g.puz, g.pr(), false, places).empty());
  };
  refusedWith({{0, 0, 0}}, "places 1 piece");
  refusedWith({{2, 0, 0}, {0, 1, 0}}, "off the floor");
  refusedWith({{0, 0, 0}, {0, 0, 1}}, "off the floor");
  refusedWith({{0, 0, 0}, {1, 0, 0}}, "cover another piece");
  refusedWith({{-1, 0, 0}, {0, 1, 0}}, "off the floor");

  // a wall is no floor
  Game walled = game(3, 2, {{2, 1, 0, 0, -1, -1}, {1, 1, 0, 1, -1, -1}});
  walled.board().setState(2, 1, 0, kEmpty);
  CHECK_FALSE(layoutRefusal(walled.puz, walled.pr(), false,
                            std::vector<TrayCell>{{0, 0, 0}, {2, 1, 0}})
                  .empty());

  // no such piece
  const auto none = playReach(g.puz, g.pr(), at, 2, {});
  REQUIRE_FALSE(none.has_value());
  CHECK(none.error().code == Errc::InvalidArgument);
}

TEST_CASE("sliding play: a position becomes the problem's starts or goals", "[sliding][play]") {
  Game g = game(4, 5, kKlotski);
  const std::vector<TrayCell> at = startOf(g);
  const SlideMarks before = g.pr().slideMarks();

  // the start as the goal: every piece's goal where it starts
  REQUIRE(setLayout(g.puz, g.pr(), true, at).empty());
  const SlideMarks& marks = g.pr().slideMarks();
  for (unsigned int i = 0; i < g.board().getXYZ(); i++) {
    CHECK(marks.goal(i) == marks.start(i));
  }
  CHECK(playStart(g.puz, g.pr()).solved);

  // another position as the start: read back as it was given
  std::vector<TrayCell> moved = at;
  moved[8] = {1, 4, 0};
  moved[9] = {2, 4, 0};
  CHECK(layoutMarks(g.puz, g.pr(), false, at) == g.pr().slideMarks());
  REQUIRE(setLayout(g.puz, g.pr(), false, moved).empty());
  CHECK(startOf(g) == moved);
  CHECK_FALSE(playStart(g.puz, g.pr()).solved);
  // the goals stayed
  for (unsigned int i = 0; i < g.board().getXYZ(); i++) {
    CHECK(g.pr().slideMarks().goal(i) == marks.goal(i));
  }

  // refused, and nothing changes
  const SlideMarks kept = g.pr().slideMarks();
  std::vector<TrayCell> bad = moved;
  bad[9] = {1, 4, 0};
  CHECK(setLayout(g.puz, g.pr(), false, bad).find("cover another piece") != std::string::npos);
  bad[9] = {4, 4, 0};
  CHECK(setLayout(g.puz, g.pr(), false, bad).find("off the floor") != std::string::npos);
  bad.pop_back();
  CHECK(setLayout(g.puz, g.pr(), true, bad).find("places 9 pieces") != std::string::npos);
  CHECK(g.pr().slideMarks() == kept);
  CHECK_FALSE(before == kept);

  // a goal cannot be on a corridor; a start can
  Game c = game(3, 1, {{1, 1, 0, 0, 2, 0}});
  c.board().setState(1, 0, 0, kVariable);
  const std::vector<TrayCell> onCorridor{{1, 0, 0}};
  CHECK(setLayout(c.puz, c.pr(), true, onCorridor).find("variable cell") != std::string::npos);
  CHECK(setLayout(c.puz, c.pr(), false, onCorridor).empty());
  CHECK(startOf(c) == onCorridor);

  // like copies side by side are read back as the pieces they were: two
  // flat dominoes one above the other, not two upright ones
  Game d = game(2, 2, {});
  const unsigned int domino = d.puz.addShape(2, 1, 1);
  d.puz.getShape(domino).setState(0, 0, 0, kFilled);
  d.puz.getShape(domino).setState(1, 0, 0, kFilled);
  d.pr().setShapeMaximum(d.puz, domino, 2);
  const std::vector<TrayCell> stacked{{0, 0, 0}, {0, 1, 0}};
  REQUIRE(setLayout(d.puz, d.pr(), false, stacked).empty());
  std::vector<TrayCell> read = startOf(d);
  std::ranges::sort(read);
  CHECK(read == stacked);
}

// Pushes (playPush): a drag past the end of a group's straight run moves
// the pieces in its way ahead of it, one move per unit.

namespace {

// A board drawn as rows of text, the first row at y = 0: '.' floor, '#' a
// wall, a letter a cell of that piece. The pieces are numbered in the
// letters' order (A before B), each a shape of its own; `goals` puts a
// piece's goal with its lowest corner at a cell.
struct Drawn {
  Game g;
  std::string letters;
  std::vector<TrayCell> at;
};

Drawn drawn(const std::vector<std::string>& rows,
            const std::vector<std::pair<char, TrayCell>>& goals = {}) {
  Drawn d;
  const auto h = static_cast<unsigned int>(rows.size());
  const auto w = static_cast<unsigned int>(rows.front().size());
  const unsigned int trayId = addStartGoalShape(d.g.puz, w, h);
  for (const std::string& row : rows) {
    for (const char c : row) {
      if (c >= 'A' && c <= 'Z' && d.letters.find(c) == std::string::npos) {
        d.letters.push_back(c);
      }
    }
  }
  std::ranges::sort(d.letters);
  for (const char letter : d.letters) {
    std::vector<TrayCell> cells;
    for (unsigned int y = 0; y < h; y++) {
      for (unsigned int x = 0; x < w; x++) {
        if (rows[y][x] == letter) {
          cells.push_back({static_cast<int>(x), static_cast<int>(y), 0});
        }
      }
    }
    TrayCell low = cells.front();
    TrayCell high = cells.front();
    for (const TrayCell& c : cells) {
      for (std::size_t a = 0; a < 2; a++) {
        low[a] = std::min(low[a], c[a]);
        high[a] = std::max(high[a], c[a]);
      }
    }
    const unsigned int id = d.g.puz.addShape(static_cast<unsigned int>(high[0] - low[0] + 1),
                                             static_cast<unsigned int>(high[1] - low[1] + 1), 1);
    Voxel& tray = d.g.puz.getShape(trayId);
    const auto goal = std::ranges::find(goals, letter, &std::pair<char, TrayCell>::first);
    for (const TrayCell& c : cells) {
      d.g.puz.getShape(id).setState(static_cast<unsigned int>(c[0] - low[0]),
                                    static_cast<unsigned int>(c[1] - low[1]), 0, kFilled);
      tray.setStartPiece(static_cast<unsigned int>(c[0]), static_cast<unsigned int>(c[1]), 0,
                         id + 1);
      if (goal != goals.end()) {
        tray.setGoalPiece(static_cast<unsigned int>(goal->second[0] + c[0] - low[0]),
                          static_cast<unsigned int>(goal->second[1] + c[1] - low[1]), 0, id + 1);
      }
    }
  }
  for (unsigned int y = 0; y < h; y++) {
    for (unsigned int x = 0; x < w; x++) {
      if (rows[y][x] == '#') {
        d.g.board().setState(x, y, 0, kEmpty);
      }
    }
  }
  syncSlidingProblems(d.g.puz);
  d.at = startOf(d.g);
  return d;
}

// The pieces named by their letters.
std::vector<unsigned int> piecesOf(const Drawn& d, const std::string& names) {
  std::vector<unsigned int> out;
  for (const char c : names) {
    out.push_back(static_cast<unsigned int>(d.letters.find(c)));
  }
  return out;
}

constexpr SlideShift kRight{1, 0, 0};
constexpr SlideShift kDown{0, 1, 0};

PlayRules nestedRules() {
  PlayRules r;
  r.nested = true;
  return r;
}

PlayRules partialRules() {
  PlayRules r;
  r.nested = true;
  r.partialNested = true;
  return r;
}

// The push of the pieces named, which must be answered.
PlayPush pushOf(const Drawn& d, const std::string& movers, const SlideShift& dir,
                const PlayRules& rules = {}) {
  const auto push = playPush(d.g.puz, d.g.pr(), d.at, piecesOf(d, movers), dir, rules);
  INFO((push.has_value() ? std::string() : push.error().message));
  REQUIRE(push.has_value());
  return *push;
}

// Each length's moves as text: the movers' letters and how far, "C2 B3 A3".
std::vector<std::string> movesText(const Drawn& d, const PlayPush& push) {
  std::vector<std::string> out;
  for (const PlayPushLength& length : push.lengths) {
    std::string text;
    for (const PlayMove& m : length.moves) {
      if (!text.empty()) {
        text += ' ';
      }
      for (const unsigned int p : m.movers) {
        text += d.letters[p];
      }
      text += std::to_string(std::abs(m.by[0]) + std::abs(m.by[1]));
    }
    out.push_back(text);
  }
  return out;
}

// The lengths of a push.
std::vector<int> lengthsOf(const PlayPush& push) {
  std::vector<int> out;
  for (const PlayPushLength& length : push.lengths) {
    out.push_back(length.by);
  }
  return out;
}

const std::string kWall = "A piece would be pushed into a wall.";
const std::string kInterlocked = "The pieces are interlocked: they cannot be pushed one move each.";

}  // namespace

TEST_CASE("sliding push: a row of touching pieces moves all alike", "[sliding][play][push]") {
  const Drawn d = drawn({"ABC.."});
  const PlayPush push = pushOf(d, "A", kRight);
  CHECK(lengthsOf(push) == std::vector<int>{1, 2});
  CHECK(movesText(d, push) == std::vector<std::string>{"C1 B1 A1", "C2 B2 A2"});
  CHECK(push.refused == kWall);
  // the moves as made: the front piece first, the dragged one last
  REQUIRE(push.lengths[0].moves.size() == 3);
  CHECK(push.lengths[0].moves[0].movers == std::vector<unsigned int>{2});
  CHECK(push.lengths[0].moves[0].by == SlideShift{1, 0, 0});
  CHECK(push.lengths[0].moves[2].movers == std::vector<unsigned int>{0});
  CHECK(push.lengths[1].moves[2].by == SlideShift{2, 0, 0});
  // the other way: the same from the right end, and the left wall at once
  const PlayPush back = pushOf(drawn({"..ABC"}), "C", {-1, 0, 0});
  CHECK(lengthsOf(back) == std::vector<int>{1, 2});
  CHECK(pushOf(d, "C", {-1, 0, 0}).lengths.empty());
  CHECK(pushOf(d, "C", {-1, 0, 0}).refused == kWall);
}

TEST_CASE("sliding push: the farther pieces take up the gaps", "[sliding][play][push]") {
  // the plan's worked example: B one cell short of C, C two short of the wall
  const Drawn d = drawn({"AB.C.."});
  const PlayPush push = pushOf(d, "A", kRight);
  CHECK(lengthsOf(push) == std::vector<int>{1, 2, 3});
  // the distances 1/1, 2/2/1, 3/3/2: C stays at length 1
  CHECK(movesText(d, push) == std::vector<std::string>{"B1 A1", "C1 B2 A2", "C2 B3 A3"});
  CHECK(push.refused == kWall);
  // a group with room of its own is pushed only past it
  const Drawn room = drawn({"A.B.C.."});
  const PlayPush past = pushOf(room, "A", kRight);
  CHECK(lengthsOf(past) == std::vector<int>{2, 3, 4});
  CHECK(movesText(room, past) == std::vector<std::string>{"B1 A2", "C1 B2 A3", "C2 B3 A4"});
}

TEST_CASE("sliding push: a tall piece pushes the pieces beside its way", "[sliding][play][push]") {
  const Drawn d = drawn({
      "AB..",
      "AC..",
  });
  const PlayPush push = pushOf(d, "A", kRight);
  CHECK(movesText(d, push) == std::vector<std::string>{"B1 C1 A1", "B2 C2 A2"});
  CHECK(push.refused == kWall);
  // one of them against a wall: nothing can be pushed
  const Drawn walled = drawn({
      "AB..",
      "AC#.",
  });
  const PlayPush none = pushOf(walled, "A", kRight);
  CHECK(none.lengths.empty());
  CHECK(none.refused == kWall);
}

TEST_CASE("sliding push: pieces of different widths", "[sliding][play][push]") {
  const Drawn d = drawn({"ABB.CC.."});
  const PlayPush push = pushOf(d, "A", kRight);
  CHECK(movesText(d, push) == std::vector<std::string>{"B1 A1", "C1 B2 A2", "C2 B3 A3"});
  CHECK(push.refused == kWall);
  // a wide piece pushing narrow ones down
  const Drawn down = drawn({
      "AAA",
      "B.C",
      "...",
  });
  CHECK(movesText(down, pushOf(down, "A", kDown)) == std::vector<std::string>{"B1 C1 A1"});
}

TEST_CASE("sliding push: interlocked pieces are refused", "[sliding][play][push]") {
  // a bar with a tooth hooked into a hook-shaped piece, neither nested in
  // the other: by one B goes first, by two each needs the other to move first
  const Drawn d = drawn({
      "AAAB..",
      "B.AB..",
      "BBBB..",
  });
  for (const PlayRules& rules : {PlayRules{}, nestedRules()}) {
    const PlayPush push = pushOf(d, "A", kRight, rules);
    CHECK(movesText(d, push) == std::vector<std::string>{"B1 A1"});
    CHECK(push.refused == kInterlocked);
  }
  // with partial nesting A's tooth in B's outline makes them a group the
  // search moves as one: a move at every length
  const PlayPush partial = pushOf(d, "A", kRight, partialRules());
  CHECK(movesText(d, partial) == std::vector<std::string>{"BA1", "BA2"});
  CHECK(partial.refused == kWall);
}

TEST_CASE("sliding push: with nested slides a piece pushed into its cup's wall moves the cup "
          "and it as one",
          "[sliding][play][push]") {
  // P in the cup's mouth: the cup needs P to move first, and P the cup
  const Drawn d = drawn({
      "KPK..",
      "KKK..",
  });
  const PlayPush push = pushOf(d, "P", kRight, nestedRules());
  CHECK(movesText(d, push) == std::vector<std::string>{"KP1", "KP2"});
  CHECK(push.refused == kWall);
  // without nested slides, no order of one move each makes it
  const PlayPush plain = pushOf(d, "P", kRight);
  CHECK(plain.lengths.empty());
  CHECK(plain.refused == kInterlocked);
}

TEST_CASE("sliding push: with nested slides a cup and its contents moving alike are carried as "
          "one move",
          "[sliding][play][push]") {
  // A pushes P down into the cup's floor, which pushes the cup: the cup
  // carries P, as the search would move them
  const Drawn d = drawn({
      ".A.",
      "KPK",
      "KKK",
      "...",
      "...",
  });
  const PlayPush push = pushOf(d, "A", kDown, nestedRules());
  CHECK(movesText(d, push) == std::vector<std::string>{"KP1 A1", "KP2 A2"});
  CHECK(push.refused == kWall);
  // without nested slides each piece is a move
  CHECK(movesText(d, pushOf(d, "A", kDown)) == std::vector<std::string>{"K1 P1 A1", "K2 P2 A2"});
}

TEST_CASE("sliding push: cups in cups", "[sliding][play][push]") {
  // I nested in O, P in I's mouth, A above P
  const Drawn d = drawn({
      "..A....",
      "OIPIO..",
      "OIIIO..",
      "OOOOO..",
      ".......",
      ".......",
  });
  // pushed down from above, all three carried as one move
  const PlayPush down = pushOf(d, "A", kDown, nestedRules());
  CHECK(movesText(d, down) == std::vector<std::string>{"OIP1 A1", "OIP2 A2"});
  // P pushed sideways into I, I into O, O back into I and I into P: one cycle,
  // the outer cup's group
  const PlayPush side = pushOf(d, "P", kRight, nestedRules());
  CHECK(movesText(d, side) == std::vector<std::string>{"OIP1", "OIP2"});
  CHECK(side.refused == kWall);
  CHECK(movesText(d, pushOf(d, "A", kDown)) ==
        std::vector<std::string>{"O1 I1 P1 A1", "O2 I2 P2 A2"});
}

TEST_CASE("sliding push: a group moves before a piece can enter its outline",
          "[sliding][play][push]") {
  // K holds R, which K's walls push both ways: K and R are one group. B,
  // pushed into the mouth of K's pocket, would be nested in K if it went
  // first, and K and R would no longer be a group the search moves
  const Drawn d = drawn({
      "ACKKK..",
      "A.KRK..",
      "AB..K..",
      "A.KKK..",
  });
  const PlayPush push = pushOf(d, "A", kRight, nestedRules());
  // C holds nothing and lies in no hole: it goes as soon as its way is free
  CHECK(movesText(d, push) == std::vector<std::string>{"KR1 C1 B1 A1", "KR2 C2 B2 A2"});
  CHECK(push.refused == kWall);
  const PlayPush plain = pushOf(d, "A", kRight);
  CHECK(plain.lengths.empty());
  CHECK(plain.refused == kInterlocked);
}

TEST_CASE("sliding push: a piece moved first must not break a group that moves later",
          "[sliding][play][push]") {
  // D holds E, which D's walls push both ways: D and E go as one. B, pushed
  // into the mouth of D's pocket, must wait for them; C and F are in the way
  // of D's top and must go first, and C's way is free only once D has gone
  const Drawn d = drawn({
      "ACDDDF.",
      "A.DED..",
      "AB..D..",
      "A.DDD..",
  });
  for (const PlayRules& rules : {nestedRules(), partialRules()}) {
    const PlayPush push = pushOf(d, "A", kRight, rules);
    CHECK(movesText(d, push) == std::vector<std::string>{"F1 DE1 C1 B1 A1"});
    CHECK(push.refused == kWall);
  }
}

TEST_CASE("sliding push: a group that forms during the push is carried as one move",
          "[sliding][play][push]") {
  // A's walls push B two cells and C one: once C has gone out of A's
  // outline, A and B are a group the search moves as one
  const Drawn d = drawn({
      "AAAA.",
      "A.BA.",
      "AC.A.",
      ".....",
      ".....",
  });
  const PlayPush push = pushOf(d, "A", kDown, nestedRules());
  CHECK(movesText(d, push) == std::vector<std::string>{"B1 A1", "C1 AB2"});
  CHECK(push.refused == kWall);
}

TEST_CASE("sliding push: of two groups that overlap, the one that gives fewer moves",
          "[sliding][play][push]") {
  // B holds C and D's top; D's tail hangs out of B. D carries C (C lies in
  // D's outline), so pushing B down moves D and C as one, then B
  const Drawn d = drawn({
      "BBBBAA..",
      "BDDBAA..",
      "BCDB....",
      "..D.....",
      ".DD.....",
      "........",
  });
  const PlayPush push = pushOf(d, "B", kDown, nestedRules());
  CHECK(movesText(d, push) == std::vector<std::string>{"DC1 B1"});
}

TEST_CASE("sliding push: the fewest moves among orders of one move per unit",
          "[sliding][play][push]") {
  // B pushes D, D pushes A's far wall: three moves. The game can do it in
  // two (the whole cup right by one, then C back by one), with a move that
  // is no step of a push; a push counts one move per unit
  const Drawn d = drawn({
      ".AAA..",
      ".CDA..",
      ".BDA..",
      ".AAA..",
  });
  const PlayPush push = pushOf(d, "B", kRight, nestedRules());
  CHECK(movesText(d, push) == std::vector<std::string>{"A1 D1 B1", "A2 D2 B2"});
}

TEST_CASE("sliding push: pieces move only as far as they are pushed when an order allows it",
          "[sliding][play][push]") {
  // A's walls push E both ways, so A and E go as one; C sits in the gap of
  // A's wall. By one C is not pushed, and A and E are a group only with C,
  // so all three go as one. By two C is pushed one: once it has gone, A
  // and E are a group without it, and C goes no farther than it is pushed
  const Drawn d = drawn({
      ".AAA.B.",
      ".AEA...",
      ".A.C...",
      ".AAA...",
  });
  const PlayPush push = pushOf(d, "A", kRight, nestedRules());
  CHECK(movesText(d, push) == std::vector<std::string>{"ACE1", "B1 C1 AE2"});
  CHECK(push.refused == kWall);
  // P in the cup's mouth: the cup needs P to move first and P the cup, so
  // they go as one move, the cup as far as P though P's way gives it one
  // cell less
  const Drawn mouth = drawn({
      "KP.K...",
      "KKKK...",
  });
  const PlayPush rigid = pushOf(mouth, "P", kRight, nestedRules());
  CHECK(movesText(mouth, rigid) == std::vector<std::string>{"KP2", "KP3"});
}

TEST_CASE("sliding push: the moves of parts that cannot change each other's go in the pieces' "
          "order",
          "[sliding][play][push]") {
  // B and E, and C, are parts of their own: C goes first, as its way is
  // free and it comes before E
  const Drawn d = drawn({
      "ABE..",
      "AC...",
  });
  for (const PlayRules& rules : {PlayRules{}, nestedRules()}) {
    CHECK(movesText(d, pushOf(d, "A", kRight, rules)) ==
          std::vector<std::string>{"C1 E1 B1 A1", "C2 E2 B2 A2"});
  }
}

TEST_CASE("sliding push: with partial nesting the wider group", "[sliding][play][push]") {
  // Q is only partly in the cup: nested slides alone cannot push it
  const Drawn d = drawn({
      ".Q...",
      "KQK..",
      "KKK..",
  });
  const PlayPush whole = pushOf(d, "Q", kRight, nestedRules());
  CHECK(whole.lengths.empty());
  CHECK(whole.refused == kInterlocked);
  const PlayPush partial = pushOf(d, "Q", kRight, partialRules());
  CHECK(movesText(d, partial) == std::vector<std::string>{"KQ1", "KQ2"});
  CHECK(partial.refused == kWall);
}

TEST_CASE("sliding push: each move says whether it gives the goal", "[sliding][play][push]") {
  // the goal at the push's last step: A on its goal only once it moves
  const Drawn last = drawn({"ABC.."}, {{'A', {1, 0, 0}}, {'C', {3, 0, 0}}});
  const PlayPush at = pushOf(last, "A", kRight);
  REQUIRE(at.lengths.size() == 2);
  CHECK(at.lengths[0].solved == std::vector<bool>{false, false, true});
  CHECK(at.lengths[1].solved == std::vector<bool>{false, false, false});
  // the goal passed in the middle: C reaches its goal while A is still on
  // its own, which A's own move then leaves
  const Drawn middle = drawn({"ABC.."}, {{'A', {0, 0, 0}}, {'C', {3, 0, 0}}});
  const PlayPush passed = pushOf(middle, "A", kRight);
  REQUIRE_FALSE(passed.lengths.empty());
  CHECK(passed.lengths[0].solved == std::vector<bool>{true, true, false});
  // the flags are playReplay's
  const auto replay =
      playReplay(middle.g.puz, middle.g.pr(), middle.at, passed.lengths[0].moves, {});
  REQUIRE(replay.has_value());
  REQUIRE(replay->steps.size() == 3);
  for (std::size_t k = 0; k < 3; k++) {
    CHECK(replay->steps[k].solved == passed.lengths[0].solved[k]);
  }
}

TEST_CASE("sliding push: what is no push is refused", "[sliding][play][push]") {
  const Drawn d = drawn({
      "KPKA.",
      "KKK..",
  });
  const auto refused = [&d](const std::vector<TrayCell>& places,
                            const std::vector<unsigned int>& movers, const SlideShift& dir,
                            const PlayRules& rules, const std::string& what) {
    const auto push = playPush(d.g.puz, d.g.pr(), places, movers, dir, rules);
    REQUIRE_FALSE(push.has_value());
    CHECK(push.error().code == Errc::InvalidArgument);
    INFO(push.error().message);
    CHECK(push.error().message.find(what) != std::string::npos);
  };
  // places that are no position
  refused({{0, 0, 0}}, {0}, kRight, {}, "places 1 piece");
  std::vector<TrayCell> over = d.at;
  over[2] = over[0];
  refused(over, {0}, kRight, {}, "cover another piece");
  // movers that are no group
  refused(d.at, {}, kRight, {}, "does not have");
  refused(d.at, {3}, kRight, {}, "does not have");
  refused(d.at, {0, 0}, kRight, {}, "does not have");
  refused(d.at, piecesOf(d, "KP"), kRight, {}, "do not move as one");
  refused(d.at, piecesOf(d, "KA"), kRight, nestedRules(), "do not move as one");
  // the cup with what is nested in it is a group, in any order
  CHECK(playPush(d.g.puz, d.g.pr(), d.at, piecesOf(d, "PK"), kRight, nestedRules()).has_value());
  // a direction that is no step in the layer
  for (const SlideShift& dir : std::vector<SlideShift>{
           {0, 0, 1}, {0, 0, -1}, {1, 1, 0}, {2, 0, 0}, {0, 0, 0}, {1, 0, 1}}) {
    PlayRules vertical;
    vertical.verticalMoves = true;
    refused(d.at, piecesOf(d, "A"), dir, vertical, "one step in the layer");
  }
}

namespace {

// The shapes of the random boards: those of tmp/slide-push/push_check.py
// (bars, squares, L, S and Z, U and C cups and a large C) and one more, as
// (x, y) cells.
const std::vector<std::vector<std::array<int, 2>>> kPushShapes = {
    {{0, 0}},
    {{0, 0}, {1, 0}},
    {{0, 0}, {0, 1}},
    {{0, 0}, {1, 0}, {2, 0}},
    {{0, 0}, {0, 1}, {0, 2}},
    {{0, 0}, {1, 0}, {0, 1}, {1, 1}},
    {{0, 0}, {1, 0}, {0, 1}},
    {{0, 0}, {1, 0}, {1, 1}},
    {{0, 0}, {0, 1}, {1, 1}},
    {{1, 0}, {0, 1}, {1, 1}},
    {{0, 0}, {2, 0}, {0, 1}, {1, 1}, {2, 1}},          // U open up
    {{0, 0}, {1, 0}, {2, 0}, {0, 1}, {2, 1}},          // U open down
    {{0, 0}, {1, 0}, {0, 1}, {0, 2}, {1, 2}},          // C open right
    {{0, 0}, {1, 0}, {1, 1}, {0, 2}, {1, 2}},          // C open left
    {{0, 0}, {1, 0}, {1, 1}, {2, 1}},                  // S/Z
    {{1, 0}, {2, 0}, {0, 1}, {1, 1}},                  //
    {{0, 0}, {1, 0}, {2, 0}, {2, 1}, {2, 2}, {1, 2}, {0, 2}},  // large C open left
    // and a pocket open to one side under a wall that pushes what it holds
    // ("a group moves before a piece can enter its outline")
    {{0, 0}, {1, 0}, {2, 0}, {0, 1}, {2, 1}, {2, 2}, {0, 3}, {1, 3}, {2, 3}},
};

// A random board drawn as push_check.py makes them: 3 to 7 by 2 to 6
// cells, a few walls, up to `most` pieces where they fit.
std::vector<std::string> randomBoard(std::mt19937& rng, unsigned int most) {
  const auto pick = [&rng](unsigned int lo, unsigned int hi) {
    return lo + static_cast<unsigned int>(rng() % (hi - lo + 1));
  };
  const unsigned int w = pick(3, 7);
  const unsigned int h = pick(2, 6);
  std::vector<std::string> rows(h, std::string(w, '.'));
  for (std::string& row : rows) {
    for (char& c : row) {
      if (rng() % 100 < 8) {
        c = '#';
      }
    }
  }
  const unsigned int pieces = pick(2, most);
  char letter = 'A';
  for (unsigned int i = 0; i < pieces; i++) {
    const auto& shape = kPushShapes[rng() % kPushShapes.size()];
    for (int attempt = 0; attempt < 30; attempt++) {
      const auto x = static_cast<int>(pick(0, w - 1));
      const auto y = static_cast<int>(pick(0, h - 1));
      const bool fits = std::ranges::all_of(shape, [&](const std::array<int, 2>& c) {
        return c[0] + x < static_cast<int>(w) && c[1] + y < static_cast<int>(h) &&
               rows[static_cast<std::size_t>(c[1] + y)][static_cast<std::size_t>(c[0] + x)] == '.';
      });
      if (fits) {
        for (const std::array<int, 2>& c : shape) {
          rows[static_cast<std::size_t>(c[1] + y)][static_cast<std::size_t>(c[0] + x)] = letter;
        }
        letter++;
        break;
      }
    }
  }
  return rows;
}

// The position after the moves.
std::vector<TrayCell> after(std::vector<TrayCell> at, const std::vector<PlayMove>& moves) {
  for (const PlayMove& m : moves) {
    for (const unsigned int p : m.movers) {
      for (std::size_t a = 0; a < 3; a++) {
        at[p][a] += m.by[a];
      }
    }
  }
  return at;
}

// Random cells joined side to side, from (0, 0) up.
std::vector<std::array<int, 2>> randomCells(std::mt19937& rng, unsigned int count) {
  std::vector<std::array<int, 2>> cells{{0, 0}};
  while (cells.size() < count) {
    const std::array<int, 2> from = cells[rng() % cells.size()];
    const int d = static_cast<int>(rng() % 4);
    const std::array<int, 2> to{from[0] + (d == 0 ? 1 : 0) - (d == 1 ? 1 : 0),
                                from[1] + (d == 2 ? 1 : 0) - (d == 3 ? 1 : 0)};
    if (std::ranges::find(cells, to) == cells.end()) {
      cells.push_back(to);
    }
  }
  const int lx = std::ranges::min(cells, {}, [](const auto& c) { return c[0]; })[0];
  const int ly = std::ranges::min(cells, {}, [](const auto& c) { return c[1]; })[1];
  for (std::array<int, 2>& c : cells) {
    c = {c[0] - lx, c[1] - ly};
  }
  return cells;
}

// The holes of a piece's outline, placed: empty cells with its cells on
// both sides in their row or their column (outlineOf).
std::vector<std::array<int, 2>> holesOf(const std::vector<std::array<int, 2>>& placed) {
  std::vector<std::array<int, 2>> out;
  const auto has = [&placed](int x, int y) {
    return std::ranges::find(placed, std::array<int, 2>{x, y}) != placed.end();
  };
  for (int y = 0; y < 8; y++) {
    for (int x = 0; x < 10; x++) {
      if (has(x, y)) {
        continue;
      }
      bool left = false;
      bool right = false;
      bool up = false;
      bool down = false;
      for (const std::array<int, 2>& c : placed) {
        left = left || (c[1] == y && c[0] < x);
        right = right || (c[1] == y && c[0] > x);
        up = up || (c[0] == x && c[1] < y);
        down = down || (c[0] == x && c[1] > y);
      }
      if ((left && right) || (up && down)) {
        out.push_back({x, y});
      }
    }
  }
  return out;
}

// Shapes that hold others, beside kPushShapes': deep and wide cups, rings,
// a hook and its bar with a tooth, an E and an H.
const std::vector<std::vector<std::array<int, 2>>> kHolderShapes = {
    {{0, 0}, {2, 0}, {0, 1}, {2, 1}, {0, 2}, {1, 2}, {2, 2}},
    {{0, 0}, {3, 0}, {0, 1}, {3, 1}, {0, 2}, {1, 2}, {2, 2}, {3, 2}},
    {{0, 0}, {3, 0}, {0, 1}, {1, 1}, {2, 1}, {3, 1}},
    {{0, 0}, {1, 0}, {2, 0}, {0, 1}, {2, 1}, {0, 2}, {1, 2}, {2, 2}},
    {{0, 0}, {1, 0}, {2, 0}, {3, 0}, {0, 1}, {3, 1}, {0, 2}, {1, 2}, {2, 2}, {3, 2}},
    {{3, 0}, {0, 1}, {3, 1}, {0, 2}, {1, 2}, {2, 2}, {3, 2}},
    {{0, 0}, {1, 0}, {2, 0}, {2, 1}},
    {{0, 0}, {1, 0}, {0, 1}, {0, 2}, {1, 2}, {0, 3}, {0, 4}, {1, 4}},
    {{0, 0}, {2, 0}, {0, 1}, {1, 1}, {2, 1}, {0, 2}, {2, 2}},
};

// A random board with pieces nested in each other: the holders and
// kPushShapes turned any way, and small pieces put into the holes of those
// placed before them (Audit A's boards).
std::vector<std::string> nestingBoard(std::mt19937& rng) {
  const auto pick = [&rng](unsigned int lo, unsigned int hi) {
    return lo + static_cast<unsigned int>(rng() % (hi - lo + 1));
  };
  const unsigned int w = pick(4, 8);
  const unsigned int h = pick(3, 6);
  std::vector<std::string> rows(h, std::string(w, '.'));
  if (rng() % 2 == 0) {
    for (std::string& row : rows) {
      for (char& c : row) {
        if (rng() % 100 < 5) {
          c = '#';
        }
      }
    }
  }
  const unsigned int pieces = pick(2, 5);
  std::vector<std::array<int, 2>> holes;
  char letter = 'A';
  for (unsigned int i = 0; i < pieces; i++) {
    const bool intoHole = !holes.empty() && rng() % 100 < 60;
    std::vector<std::array<int, 2>> shape =
        intoHole       ? randomCells(rng, pick(1, 3))
        : rng() % 2 == 0 ? kHolderShapes[rng() % kHolderShapes.size()]
                         : kPushShapes[rng() % kPushShapes.size()];
    // turned and mirrored any way
    const unsigned int how = static_cast<unsigned int>(rng() % 8);
    for (std::array<int, 2>& c : shape) {
      if ((how & 4U) != 0) {
        c = {-c[0], c[1]};
      }
      for (unsigned int r = 0; r < (how & 3U); r++) {
        c = {-c[1], c[0]};
      }
    }
    const int lx = std::ranges::min(shape, {}, [](const auto& c) { return c[0]; })[0];
    const int ly = std::ranges::min(shape, {}, [](const auto& c) { return c[1]; })[1];
    for (std::array<int, 2>& c : shape) {
      c = {c[0] - lx, c[1] - ly};
    }
    for (int attempt = 0; attempt < 30; attempt++) {
      int x = static_cast<int>(pick(0, w - 1));
      int y = static_cast<int>(pick(0, h - 1));
      if (intoHole) {
        const std::array<int, 2> hole = holes[rng() % holes.size()];
        const std::array<int, 2> cell = shape[rng() % shape.size()];
        x = hole[0] - cell[0];
        y = hole[1] - cell[1];
      }
      const bool fits = std::ranges::all_of(shape, [&](const std::array<int, 2>& c) {
        return c[0] + x >= 0 && c[1] + y >= 0 && c[0] + x < static_cast<int>(w) &&
               c[1] + y < static_cast<int>(h) &&
               rows[static_cast<std::size_t>(c[1] + y)][static_cast<std::size_t>(c[0] + x)] == '.';
      });
      if (!fits) {
        continue;
      }
      std::vector<std::array<int, 2>> placed;
      for (const std::array<int, 2>& c : shape) {
        rows[static_cast<std::size_t>(c[1] + y)][static_cast<std::size_t>(c[0] + x)] = letter;
        placed.push_back({c[0] + x, c[1] + y});
      }
      for (const std::array<int, 2>& c : holesOf(placed)) {
        if (c[0] < static_cast<int>(w) && c[1] < static_cast<int>(h)) {
          holes.push_back(c);
        }
      }
      letter++;
      break;
    }
  }
  return rows;
}

// The game's moves from positions of one board, each group once (playReach
// for every piece), kept as they are found.
struct GameMoves {
  const Drawn& d;
  PlayRules rules;
  std::map<std::vector<TrayCell>, std::vector<PlayGroup>> seen;

  const std::vector<PlayGroup>& at(const std::vector<TrayCell>& places) {
    if (const auto it = seen.find(places); it != seen.end()) {
      return it->second;
    }
    std::vector<PlayGroup> groups;
    std::set<std::vector<unsigned int>> named;
    for (unsigned int p = 0; p < places.size(); p++) {
      const auto reach = playReach(d.g.puz, d.g.pr(), places, p, rules);
      REQUIRE(reach.has_value());
      for (const PlayGroup& g : *reach) {
        std::vector<unsigned int> sorted = g.movers;
        std::ranges::sort(sorted);
        if (named.insert(sorted).second) {
          groups.push_back({sorted, g.stops});
        }
      }
    }
    return seen.emplace(places, std::move(groups)).first->second;
  }
};

constexpr int kNoOrder = 1000;

// The fewest moves of an order that moves each piece p by `by[p]` cells in
// `dir`, one move per unit: each move a group of the game at that moment
// going straight, every piece in it by one distance, the dragged pieces in
// one move together; kNoOrder when there is none. A search over the sets
// of pieces moved.
int fewestOrder(GameMoves& game, const std::vector<int>& by,
                const std::vector<unsigned int>& drag, const SlideShift& dir) {
  std::uint64_t all = 0;
  for (std::size_t p = 0; p < by.size(); p++) {
    all |= by[p] > 0 ? std::uint64_t{1} << p : 0;
  }
  std::map<std::uint64_t, int> fewest;
  const auto go = [&](const auto& self, std::uint64_t moved,
                      const std::vector<TrayCell>& at) -> int {
    if (moved == all) {
      return 0;
    }
    if (const auto it = fewest.find(moved); it != fewest.end()) {
      return it->second;
    }
    int least = kNoOrder;
    for (const PlayGroup& g : game.at(at)) {
      const int a = by[g.movers.front()];
      const std::size_t dragged = static_cast<std::size_t>(std::ranges::count_if(
          g.movers, [&drag](unsigned int m) { return std::ranges::binary_search(drag, m); }));
      const bool one = a > 0 && std::ranges::all_of(g.movers, [&](unsigned int m) {
        return by[m] == a && (moved & (std::uint64_t{1} << m)) == 0;
      });
      if (!one || (dragged != 0 && dragged != drag.size())) {
        continue;
      }
      const std::set<SlideShift> stops = shifts(g);
      bool straight = true;
      for (int k = 1; k <= a && straight; k++) {
        straight = stops.contains({dir[0] * k, dir[1] * k, 0});
      }
      if (!straight) {
        continue;
      }
      std::uint64_t next = moved;
      for (const unsigned int m : g.movers) {
        next |= std::uint64_t{1} << m;
      }
      least = std::min(least, 1 + self(self, next,
                                       after(at, {{g.movers, {dir[0] * a, dir[1] * a, 0}}})));
    }
    fewest[moved] = least;
    return least;
  };
  return go(go, 0, game.d.at);
}

// The least distances a push of length s gives each piece: the dragged
// pieces s, every other piece as far as a piece whose way reaches it
// pushes it, the gap between taken off; none when a piece's way meets a
// wall (the plan's distance rule, on the cells as drawn).
std::optional<std::vector<int>> leastDistances(const Drawn& d,
                                               const std::vector<std::string>& rows,
                                               const std::vector<unsigned int>& drag,
                                               const SlideShift& dir, int s) {
  const auto h = static_cast<int>(rows.size());
  const auto w = static_cast<int>(rows.front().size());
  const std::size_t n = d.at.size();
  std::vector<std::vector<std::array<int, 2>>> cells(n);
  std::vector<int> piece(static_cast<std::size_t>(w * h), -1);
  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w; x++) {
      const char c = rows[static_cast<std::size_t>(y)][static_cast<std::size_t>(x)];
      if (c >= 'A' && c <= 'Z') {
        const auto p = static_cast<int>(d.letters.find(c));
        cells[static_cast<std::size_t>(p)].push_back({x, y});
        piece[static_cast<std::size_t>((y * w) + x)] = p;
      }
    }
  }
  std::vector<int> by(n, 0);
  for (const unsigned int p : drag) {
    by[p] = s;
  }
  for (bool changed = true; changed;) {
    changed = false;
    for (std::size_t p = 0; p < n; p++) {
      for (int k = 1; k <= by[p]; k++) {
        for (const std::array<int, 2>& c : cells[p]) {
          const int x = c[0] + (k * dir[0]);
          const int y = c[1] + (k * dir[1]);
          if (x < 0 || y < 0 || x >= w || y >= h ||
              rows[static_cast<std::size_t>(y)][static_cast<std::size_t>(x)] == '#') {
            return std::nullopt;
          }
          const int q = piece[static_cast<std::size_t>((y * w) + x)];
          const bool bothDragged = std::ranges::binary_search(drag, static_cast<unsigned int>(p)) &&
                                   std::ranges::binary_search(drag, static_cast<unsigned int>(q));
          if (q < 0 || static_cast<std::size_t>(q) == p || bothDragged) {
            continue;
          }
          if (by[p] - k + 1 > by[static_cast<std::size_t>(q)]) {
            by[static_cast<std::size_t>(q)] = by[p] - k + 1;
            changed = true;
          }
        }
      }
    }
  }
  return by;
}

// The board as text, for a failure's report.
std::string boardText(const std::vector<std::string>& rows) {
  std::string all;
  for (const std::string& r : rows) {
    all += r + "\n";
  }
  return all;
}

}  // namespace

TEST_CASE("sliding push: on random boards every push is the fewest moves of one move per unit",
          "[sliding][play][push][slow]") {
  // the claim checked against searches of the game's own moves: a push's
  // moves are legal, give the least distances when an order of one move per
  // unit gives them, and are the fewest of such orders to the push's end;
  // a length is refused only when no such order gives its least distances
  std::mt19937 rng(20261207);
  const SlideShift dirs[] = {{0, -1, 0}, {0, 1, 0}, {-1, 0, 0}, {1, 0, 0}};
  std::size_t pushes = 0;
  std::size_t refusals = 0;
  std::size_t interlocked = 0;
  std::size_t grouped = 0;
  std::size_t varied = 0;
  std::size_t farther = 0;
  for (int board = 0; board < 3000; board++) {
    // the shapes of push_check.py, then boards of nested pieces
    const std::vector<std::string> rows = board < 1500 ? randomBoard(rng, 6) : nestingBoard(rng);
    // at least two pieces placed
    if (std::ranges::none_of(rows, [](const std::string& r) { return r.find('B') != r.npos; })) {
      continue;
    }
    const Drawn d = drawn(rows);
    for (const PlayRules& rules : {PlayRules{}, nestedRules(), partialRules()}) {
      GameMoves game{d, rules, {}};
      // a copy: the cache may grow while a group is used
      const std::vector<PlayGroup> groups = game.at(d.at);
      for (const PlayGroup& group : groups) {
        const std::vector<unsigned int>& sorted = group.movers;
        const std::set<SlideShift> stops = shifts(group);
        for (const SlideShift& dir : dirs) {
          INFO("board:\n" << boardText(rows) << "group " << sorted.front() << " of "
                          << sorted.size() << ", direction " << dir[0] << "," << dir[1]
                          << ", nested " << rules.nested << ", partial " << rules.partialNested);
          const auto push = playPush(d.g.puz, d.g.pr(), d.at, group.movers, dir, rules);
          REQUIRE(push.has_value());
          // the lengths start past the straight free run, one after another
          int free = 0;
          while (stops.contains({dir[0] * (free + 1), dir[1] * (free + 1), 0})) {
            free++;
          }
          for (std::size_t i = 0; i < push->lengths.size(); i++) {
            const PlayPushLength& length = push->lengths[i];
            INFO("length " << length.by);
            CHECK(length.by == free + 1 + static_cast<int>(i));
            pushes++;
            // the game's moves, made one after another
            const auto replay = playReplay(d.g.puz, d.g.pr(), d.at, length.moves, rules);
            REQUIRE(replay.has_value());
            CHECK(replay->error.empty());
            REQUIRE(replay->steps.size() == length.moves.size());
            REQUIRE(length.solved.size() == length.moves.size());
            // each straight on, each piece in one move at most, the dragged group by the length
            std::vector<int> by(d.at.size(), 0);
            std::set<int> distances;
            for (std::size_t k = 0; k < length.moves.size(); k++) {
              CHECK(replay->steps[k].solved == length.solved[k]);
              const PlayMove& m = length.moves[k];
              const int a = (m.by[0] * dir[0]) + (m.by[1] * dir[1]);
              CHECK(a > 0);
              CHECK(m.by == SlideShift{dir[0] * a, dir[1] * a, 0});
              for (const unsigned int p : m.movers) {
                CHECK(by[p] == 0);
                by[p] = a;
              }
              distances.insert(a);
              std::vector<unsigned int> movers = m.movers;
              std::ranges::sort(movers);
              grouped += movers.size() > 1 && movers != sorted ? 1 : 0;
            }
            varied += distances.size() > 1 ? 1 : 0;
            for (const unsigned int p : sorted) {
              CHECK(by[p] == length.by);
            }
            // the fewest moves of the orders of one move per unit to its end
            CHECK(static_cast<int>(length.moves.size()) == fewestOrder(game, by, sorted, dir));
            // the least distances, when an order gives them; never less
            const std::optional<std::vector<int>> least =
                leastDistances(d, rows, sorted, dir, length.by);
            REQUIRE(least.has_value());
            for (std::size_t p = 0; p < by.size(); p++) {
              CHECK(by[p] >= (*least)[p]);
            }
            if (by != *least) {
              farther++;
              CHECK(fewestOrder(game, *least, sorted, dir) == kNoOrder);
            }
          }
          // the length refused: a wall in the least distances' way, or no
          // order of one move per unit gives them
          CHECK_FALSE(push->refused.empty());
          const int s = free + 1 + static_cast<int>(push->lengths.size());
          INFO("refused length " << s << ": " << push->refused);
          const std::optional<std::vector<int>> least = leastDistances(d, rows, sorted, dir, s);
          if (!least) {
            CHECK(push->refused == kWall);
            continue;
          }
          refusals++;
          interlocked += push->refused == kInterlocked ? 1 : 0;
          CHECK(fewestOrder(game, *least, sorted, dir) == kNoOrder);
        }
      }
    }
  }
  // the boards reach every rule's way
  CHECK(pushes > 10000);
  CHECK(refusals > 1500);
  CHECK(interlocked > 1500);
  CHECK(grouped > 3000);
  CHECK(varied > 1000);
  CHECK(farther > 50);
}
