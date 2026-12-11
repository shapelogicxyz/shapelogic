// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// What the slide search's tests share (test_sliding.cpp,
/// test_sliding_saved.cpp, model/test_slide_marks.cpp; cleanup item 21.2):
/// the cell states, puzzles built from rectangles (SlideFixture), Klotski
/// and the eight puzzle, the grid boards of optimized paths and their
/// checks, the searches from both ends.

#include "shapelogic/grid/grid_type.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/model/assembly.h"
#include "shapelogic/model/disassembly.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/sliding.h"
#include "shapelogic/solve/sliding_search.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace sl::test {

// The helpers are written in the slide search's names, as the cases are.
using namespace sl::sliding;

inline constexpr int kFilled = Voxel::kFilled;

inline constexpr int kVariable = Voxel::kVariable;

inline constexpr int kEmpty = Voxel::kEmpty;

// A sliding puzzle built from rectangles: each piece is its own shape, w x h,
// with its top-left cell at (x, y); goal says where it must end, or is
// negative when it may end anywhere.
struct SlideBlock {
  unsigned int w;
  unsigned int h;
  int x;
  int y;
  int goalX;
  int goalY;
};

struct SlideFixture {
  Puzzle puz{GridType(GridKind::Sliding)};
  std::unique_ptr<Assembly> start;
  [[nodiscard]] const Problem& pr() const { return puz.getProblem(0); }
};

inline SlideFixture slideFixture(unsigned int trayW, unsigned int trayH,
                          const std::vector<SlideBlock>& blocks) {
  SlideFixture f;
  const unsigned int trayId = addStartGoalShape(f.puz, trayW, trayH);
  f.start = std::make_unique<Assembly>(f.puz.getGridType());
  for (const SlideBlock& b : blocks) {
    const unsigned int id = f.puz.addShape(b.w, b.h, 1);
    for (unsigned int y = 0; y < b.h; y++) {
      for (unsigned int x = 0; x < b.w; x++) {
        f.puz.getShape(id).setState(x, y, 0, kFilled);
        Voxel& tray = f.puz.getShape(trayId);
        tray.setStartPiece(static_cast<unsigned int>(b.x) + x, static_cast<unsigned int>(b.y) + y, 0,
                      id + 1);
        if (b.goalX >= 0) {
          tray.setGoalPiece(tray.getIndex(static_cast<unsigned int>(b.goalX) + x,
                                          static_cast<unsigned int>(b.goalY) + y, 0),
                            id + 1);
        }
      }
    }
    f.start->addPlacement(0, b.x, b.y, 0);
  }
  syncSlidingProblems(f.puz);
  return f;
}

// Every step of a slide path moves exactly one piece.
inline bool oneMoverPerStep(const Separation& path) {
  for (unsigned int step = 0; step < path.getMoves(); step++) {
    unsigned int moved = 0;
    for (unsigned int i = 0; i < path.getPieceNumber(); i++) {
      if (path.getState(step).getX(i) != path.getState(step + 1).getX(i) ||
          path.getState(step).getY(i) != path.getState(step + 1).getY(i)) {
        moved++;
      }
    }
    if (moved != 1) {
      return false;
    }
  }
  return true;
}

// Klotski, the classic "Heng Dao Li Ma" start: a 4x5 tray, the 2x2 block to
// bring to the bottom center past four upright 1x2, one flat 2x1 and four
// unit pieces.
inline const std::vector<SlideBlock> kKlotski = {
    {2, 2, 1, 0, 1, 3},   {1, 2, 0, 0, -1, -1}, {1, 2, 3, 0, -1, -1}, {1, 2, 0, 2, -1, -1},
    {1, 2, 3, 2, -1, -1}, {2, 1, 1, 2, -1, -1}, {1, 1, 1, 3, -1, -1}, {1, 1, 2, 3, -1, -1},
    {1, 1, 0, 4, -1, -1}, {1, 1, 3, 4, -1, -1},
};

// ---- the streamed level search: saved searches, both ends, thinned levels

// The 8-puzzle: a 3x3 tray of eight unit pieces, each with its own goal,
// so the goal is one arrangement. The start is the goal with the pieces
// slid round the hole eight times.
inline SlideFixture eightPuzzle() {
  const int gx[8] = {0, 1, 2, 0, 1, 2, 0, 1};
  const int gy[8] = {0, 0, 0, 1, 1, 1, 2, 2};
  const int sx[8] = {0, 0, 1, 1, 1, 2, 0, 2};
  const int sy[8] = {1, 0, 0, 1, 2, 0, 2, 1};
  std::vector<SlideBlock> blocks;
  for (int i = 0; i < 8; i++) {
    blocks.push_back({1, 1, sx[i], sy[i], gx[i], gy[i]});
  }
  return slideFixture(3, 3, blocks);
}

// The places of every piece along a path, for comparing paths.
inline std::vector<int> placesAlong(const Separation& path) {
  std::vector<int> places;
  for (unsigned int s = 0; s <= path.getMoves(); s++) {
    for (unsigned int i = 0; i < path.getPieceNumber(); i++) {
      places.push_back(path.getState(s).getX(i));
      places.push_back(path.getState(s).getY(i));
    }
  }
  return places;
}

// Loose stops (decision 0031): a board of 3x3 blocks on a grid of 3, some
// of them cups, with small pieces in their pockets and in the empty cells.
// Every piece has a start; `places` says where the pieces with a goal must
// end.
struct GridBoard {
  Puzzle puz{GridType(GridKind::Sliding)};
  std::unique_ptr<Assembly> start;
  struct Place {
    int x;
    int y;
    int goalX;  // negative: it may end anywhere
    int goalY;
    bool block;
  };
  std::vector<Place> places;
  // What it was made of (gridBoardOf), for a board like it with other goals.
  int W = 0;
  int H = 0;
  std::vector<std::vector<std::pair<int, int>>> shapes;
  // For each piece the first of the copies it is one of: itself, but for
  // the copies of a piece.
  std::vector<std::size_t> copyOf;
  [[nodiscard]] const Problem& pr() const { return puz.getProblem(0); }
};

using BoardCells = std::vector<std::pair<int, int>>;

// A 3x3 block without the cells of `hole`.
inline BoardCells blockWithout(const BoardCells& hole) {
  BoardCells cells;
  for (int cy = 0; cy < 3; cy++) {
    for (int cx = 0; cx < 3; cx++) {
      if (std::find(hole.begin(), hole.end(), std::pair<int, int>{cx, cy}) == hole.end()) {
        cells.emplace_back(cx, cy);
      }
    }
  }
  return cells;
}

// The board W x H of pieces of these cells, each at its place. With
// `copies` the whole blocks are the copies of one piece and the unit pieces
// of another (and so the cups and the small pieces of miniHeartBoard), each
// kind after the first of it: its starts and its goals are any copy's.
inline GridBoard gridBoardOf(int W, int H, const std::vector<BoardCells>& shapes,
                      const std::vector<GridBoard::Place>& places, bool copies = false) {
  GridBoard g;
  const unsigned int trayId =
      addStartGoalShape(g.puz, static_cast<unsigned int>(W), static_cast<unsigned int>(H));
  g.start = std::make_unique<Assembly>(g.puz.getGridType());
  g.W = W;
  g.H = H;
  std::vector<char> taken(shapes.size(), 0);
  for (std::size_t i = 0; i < shapes.size(); i++) {
    if (taken[i] != 0) {
      continue;
    }
    int w = 3;
    int h = 3;
    for (const std::pair<int, int> c : shapes[i]) {
      w = std::max(w, c.first + 1);
      h = std::max(h, c.second + 1);
    }
    const unsigned int id =
        g.puz.addShape(static_cast<unsigned int>(w), static_cast<unsigned int>(h), 1);
    for (const std::pair<int, int> c : shapes[i]) {
      g.puz.getShape(id).setState(static_cast<unsigned int>(c.first),
                                  static_cast<unsigned int>(c.second), 0, kFilled);
    }
    // (16 and 20 cells: the small pieces and the cups of miniHeartBoard)
    const bool alike = copies && (shapes[i].size() == 1 || shapes[i].size() == 9 ||
                                  shapes[i].size() == 16 || shapes[i].size() == 20);
    const std::size_t first = g.places.size();
    for (std::size_t j = i; j < shapes.size(); j++) {
      if (taken[j] != 0 || (j != i && !(alike && shapes[j] == shapes[i]))) {
        continue;
      }
      taken[j] = 1;
      const GridBoard::Place& at = places[j];
      for (const std::pair<int, int> c : shapes[j]) {
        Voxel& tray = g.puz.getShape(trayId);
        tray.setStartPiece(static_cast<unsigned int>(at.x + c.first),
                           static_cast<unsigned int>(at.y + c.second), 0, id + 1);
        if (at.goalX >= 0) {
          tray.setGoalPiece(tray.getIndex(static_cast<unsigned int>(at.goalX + c.first),
                                          static_cast<unsigned int>(at.goalY + c.second), 0),
                            id + 1);
        }
      }
      g.start->addPlacement(0, at.x, at.y, 0);
      g.places.push_back(at);
      g.shapes.push_back(shapes[j]);
      g.copyOf.push_back(first);
    }
  }
  syncSlidingProblems(g.puz);
  return g;
}

// A 9x6 board, three cells by two. U is a cup open at the top and L one
// open to the left; p, q and r are unit pieces, which stop at three places
// in a cell of the grid (where a pocket of U or L would hold them):
//   .p. .q. .r.
//   ... ... ...
//   ... ... ...
//   U.U ... LLL
//   U.U ... ..L
//   UUU ... LLL
// U must end top right with p in its pocket and L bottom left with q in
// its own; r may end anywhere. With `reachable` off U's goal takes in a
// cell where no piece may stop, so the search goes through everything
// (a smaller everything without r, `units` 2).
inline GridBoard cupsAndUnits(bool reachable, int units = 3) {
  const BoardCells unit = {{0, 0}};
  std::vector<BoardCells> shapes = {blockWithout({{1, 0}, {1, 1}}), blockWithout({{0, 1}, {1, 1}}),
                                    unit, unit};
  std::vector<GridBoard::Place> places = {
      {0, 3, 6, 0, true}, {6, 3, 0, 3, true}, {1, 0, 7, 1, false}, {4, 0, 1, 4, false}};
  if (units > 2) {
    shapes.push_back(unit);
    places.push_back({7, 0, -1, -1, false});
  }
  GridBoard g = gridBoardOf(9, 6, shapes, places);
  if (!reachable) {
    g.puz.getShape(0).setState(8, 2, 0, kVariable);
    syncSlidingProblems(g.puz);
  }
  return g;
}

// A board made from `seed`: blocks of several kinds in cells of the grid,
// one to three small pieces anywhere they fit, and goals for some of the
// pieces from a second layout made the same way.
inline GridBoard gridBoard(std::uint64_t seed) {
  std::uint64_t x = seed * 0x9e3779b97f4a7c15ULL + 88172645463325252ULL;
  auto rnd = [&x](int n) {
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    return static_cast<int>((x >> 11) % static_cast<std::uint64_t>(n));
  };
  // the cells a block leaves empty: none, the cups open to each side, a
  // ring, a corner cut out, a notch
  const std::vector<BoardCells> holes = {
      {},
      {{1, 0}, {1, 1}},
      {{0, 1}, {1, 1}},
      {{1, 1}, {2, 1}},
      {{1, 1}, {1, 2}},
      {{1, 1}},
      {{0, 0}, {1, 0}, {0, 1}, {1, 1}},
      {{1, 0}},
  };
  const std::vector<BoardCells> smalls = {{{0, 0}}, {{0, 0}, {1, 0}}, {{0, 0}, {0, 1}}};

  const int cw = 2 + rnd(2);
  const int ch = cw == 3 ? 2 + rnd(2) : 2;
  const int W = 3 * cw;
  const int H = 3 * ch;
  const int blocks = cw * ch - 1 - rnd(cw * ch > 4 ? 3 : 2);
  const int small = 1 + rnd(3);

  std::vector<BoardCells> shapes;
  for (int b = 0; b < blocks; b++) {
    shapes.push_back(blockWithout(holes[static_cast<std::size_t>(rnd(2) == 0 ? rnd(5) : rnd(8))]));
  }
  for (int s = 0; s < small; s++) {
    shapes.push_back(smalls[static_cast<std::size_t>(rnd(2) == 0 ? 0 : rnd(3))]);
  }

  // a layout: the blocks in cells of the grid, then the small pieces where
  // they fit (negative: nowhere)
  auto layout = [&](std::vector<std::pair<int, int>>& at) {
    std::vector<int> cell(static_cast<std::size_t>(cw * ch));
    for (std::size_t i = 0; i < cell.size(); i++) {
      cell[i] = static_cast<int>(i);
    }
    for (std::size_t i = cell.size(); i > 1; i--) {
      std::swap(cell[i - 1], cell[static_cast<std::size_t>(rnd(static_cast<int>(i)))]);
    }
    std::vector<int> occ(static_cast<std::size_t>(W * H), 0);
    at.assign(shapes.size(), {-1, -1});
    for (std::size_t i = 0; i < shapes.size(); i++) {
      for (int tries = 0; tries < 50 && at[i].first < 0; tries++) {
        const bool block = i < static_cast<std::size_t>(blocks);
        const int px = block ? 3 * (cell[i] % cw) : rnd(W);
        const int py = block ? 3 * (cell[i] / cw) : rnd(H);
        bool fits = true;
        for (const std::pair<int, int> c : shapes[i]) {
          if (px + c.first >= W || py + c.second >= H ||
              occ[static_cast<std::size_t>((py + c.second) * W + px + c.first)] != 0) {
            fits = false;
          }
        }
        if (!fits) {
          continue;
        }
        for (const std::pair<int, int> c : shapes[i]) {
          occ[static_cast<std::size_t>((py + c.second) * W + px + c.first)] = 1;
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
    if (from[i].first < 0) {
      continue;
    }
    // the first piece always has a goal, the others half the time
    const bool goal = to[i].first >= 0 && (places.empty() || rnd(2) == 0);
    placed.push_back(shapes[i]);
    places.push_back({from[i].first, from[i].second, goal ? to[i].first : -1,
                      goal ? to[i].second : -1, i < static_cast<std::size_t>(blocks)});
  }
  return gridBoardOf(W, H, placed, places);
}

// A path of the board: from its start to its goals, every step a slide,
// the blocks stopping only on the grid's lines (not when the board was
// searched without the grid).
inline void checkGridPath(const GridBoard& g, const Separation& path, bool onGrid = true) {
  REQUIRE(path.getPieceNumber() == g.places.size());
  const State& first = path.getState(0);
  const State& last = path.getState(path.getMoves());
  // the copies of a piece take its starts and its goals in any order
  for (unsigned int i = 0; i < g.places.size(); i++) {
    if (g.copyOf[i] != i) {
      continue;
    }
    std::vector<std::pair<int, int>> starts;
    std::vector<std::pair<int, int>> began;
    std::vector<std::pair<int, int>> goals;
    std::vector<std::pair<int, int>> ended;
    for (unsigned int j = i; j < g.places.size() && g.copyOf[j] == i; j++) {
      const GridBoard::Place& p = g.places[j];
      starts.emplace_back(p.x, p.y);
      began.emplace_back(first.getX(j), first.getY(j));
      ended.emplace_back(last.getX(j), last.getY(j));
      if (p.goalX >= 0) {
        goals.emplace_back(p.goalX, p.goalY);
      }
    }
    std::sort(starts.begin(), starts.end());
    std::sort(began.begin(), began.end());
    std::sort(goals.begin(), goals.end());
    std::sort(ended.begin(), ended.end());
    CHECK(began == starts);
    if (!goals.empty()) {
      CHECK(ended == goals);
    }
  }
  for (unsigned int step = 0; step < path.getMoves(); step++) {
    INFO("step " << step);
    std::vector<unsigned int> movers;
    CHECK(slideRoute(g.puz, g.pr(), path, step, &movers).size() >= 2);
    for (unsigned int i = 0; i < g.places.size(); i++) {
      if (onGrid && g.places[i].block) {
        CHECK(path.getState(step + 1).getX(i) % 3 == 0);
        CHECK(path.getState(step + 1).getY(i) % 3 == 0);
      }
    }
  }
}

// What a search's levels came to: "start level 3: 120 arrangements" each.
struct LevelSizes {
  std::vector<std::string> lines;
  void watch(SlideSearch& s) {
    s.onLevel = [this](const std::string& line) {
      lines.push_back(line.substr(0, line.find(", one-way")));
    };
  }
  // Whether the search went from the goal as well.
  [[nodiscard]] bool fromGoal() const {
    return std::any_of(lines.begin(), lines.end(),
                       [](const std::string& line) { return line.starts_with("goal"); });
  }
};

// The board with every piece's goal where a path left it: a goal that is
// one arrangement, and one the board comes to.
inline GridBoard endAsGoal(const GridBoard& g, const Separation& path) {
  std::vector<GridBoard::Place> places = g.places;
  const State& last = path.getState(path.getMoves());
  for (unsigned int i = 0; i < places.size(); i++) {
    places[i].goalX = last.getX(i);
    places[i].goalY = last.getY(i);
  }
  return gridBoardOf(g.W, g.H, g.shapes, places);
}

// The board of `seed` with its goal made one arrangement: where the fewest
// moves from the start alone leave every piece.
inline GridBoard settledBoard(std::uint64_t seed) {
  const GridBoard g = gridBoard(seed);
  SlideSearch one;
  one.nested = true;
  one.grid = 3;
  one.oneEnd = true;
  one.maxMemoryStates = 30000;
  const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, one);
  REQUIRE(path.has_value());
  return endAsGoal(g, *path);
}

// A board made from `seed` whose blocks have two pockets, open to the left
// and to the right (as the heart of "1 to 8 Heart" has), among cups and
// whole blocks, with two to four unit pieces in the pockets' row of a
// cell. A block with a unit in one pocket closes round a second with the
// other, a move that cannot be made backwards: searched from both ends,
// these boards come back to arrangements by one-way moves, which the
// boards of gridBoard hardly ever do. The blocks have goals from a second
// layout, the units none.
inline GridBoard heartBoard(std::uint64_t seed) {
  std::uint64_t x = seed * 0x9e3779b97f4a7c15ULL + 88172645463325252ULL;
  auto rnd = [&x](int n) {
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    return static_cast<int>((x >> 11) % static_cast<std::uint64_t>(n));
  };
  // whole, a cup open at the top, two pockets (twice as likely)
  const std::vector<BoardCells> holes = {{}, {{1, 0}, {1, 1}}, {{0, 1}, {2, 1}}, {{0, 1}, {2, 1}}};
  const int cw = 3;
  const int ch = 2 + rnd(2);
  const int W = 3 * cw;
  const int H = 3 * ch;
  const int blocks = cw * ch - 1 - rnd(2);
  const int small = 2 + rnd(3);
  std::vector<BoardCells> shapes;
  for (int b = 0; b < blocks; b++) {
    // the first always has the two pockets
    shapes.push_back(blockWithout(holes[static_cast<std::size_t>(b == 0 ? 2 : rnd(4))]));
  }
  for (int k = 0; k < small; k++) {
    shapes.push_back({{0, 0}});
  }
  // a layout: the blocks in cells of the grid, then the units where they
  // fit in the middle row of a cell (negative: nowhere)
  auto layout = [&](std::vector<std::pair<int, int>>& at) {
    std::vector<int> cell(static_cast<std::size_t>(cw * ch));
    for (std::size_t i = 0; i < cell.size(); i++) {
      cell[i] = static_cast<int>(i);
    }
    for (std::size_t i = cell.size(); i > 1; i--) {
      std::swap(cell[i - 1], cell[static_cast<std::size_t>(rnd(static_cast<int>(i)))]);
    }
    std::vector<int> occ(static_cast<std::size_t>(W * H), 0);
    at.assign(shapes.size(), {-1, -1});
    for (std::size_t i = 0; i < shapes.size(); i++) {
      for (int tries = 0; tries < 50 && at[i].first < 0; tries++) {
        const bool block = i < static_cast<std::size_t>(blocks);
        const int px = block ? 3 * (cell[i] % cw) : rnd(W);
        const int py = block ? 3 * (cell[i] / cw) : 3 * rnd(ch) + 1;
        bool fits = true;
        for (const std::pair<int, int> c : shapes[i]) {
          if (px + c.first >= W || py + c.second >= H ||
              occ[static_cast<std::size_t>((py + c.second) * W + px + c.first)] != 0) {
            fits = false;
          }
        }
        if (!fits) {
          continue;
        }
        for (const std::pair<int, int> c : shapes[i]) {
          occ[static_cast<std::size_t>((py + c.second) * W + px + c.first)] = 1;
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
    if (from[i].first < 0) {
      continue;
    }
    const bool block = i < static_cast<std::size_t>(blocks);
    const bool goal = block && to[i].first >= 0;
    placed.push_back(shapes[i]);
    places.push_back({from[i].first, from[i].second, goal ? to[i].first : -1,
                      goal ? to[i].second : -1, block});
  }
  return gridBoardOf(W, H, placed, places);
}

// Seeds of heartBoard whose settled board, searched from both ends, comes
// back to arrangements by one-way moves (6 to 30 of them, 10 to 18 moves).
inline constexpr std::array<std::uint64_t, 6> kHeartSeeds = {1, 70, 140, 173, 200, 284};

// heartBoard(seed) with its goal made one arrangement: where the fewest
// moves from the start alone leave every piece (as settledBoard).
inline GridBoard settledHeartBoard(std::uint64_t seed) {
  const GridBoard g = heartBoard(seed);
  SlideSearch one;
  one.nested = true;
  one.grid = 3;
  one.oneEnd = true;
  one.maxMemoryStates = 200000;
  const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, one);
  REQUIRE(path.has_value());
  return endAsGoal(g, *path);
}

// Three blocks in the four cells of a 6x6 board, the first a cup with a
// unit piece in its pocket. The goal has the cup and the block beside it
// swapped: no sliding does that.
inline GridBoard swappedBlocks() {
  return gridBoardOf(
      6, 6, {blockWithout({{1, 0}, {1, 1}}), blockWithout({}), blockWithout({}), {{0, 0}}},
      {{0, 0, 3, 0, true}, {3, 0, 0, 0, true}, {0, 3, 0, 3, true}, {1, 1, 4, 1, false}});
}

// The cell boards of the cell model (slide_cells.h; test_slide_cells.cpp),
// on a grid of 3: blocks of one cell, whole
// or with a pocket open to the left or to the right in the middle row; a
// "heart" of two cells side by side with a pocket open to each side; and
// dominoes lying in the middle row of a cell, which fit those pockets and
// of which any two in one cell lie on one another.
inline const BoardCells kOpenLeft = blockWithout({{0, 1}, {1, 1}});
inline const BoardCells kOpenRight = blockWithout({{1, 1}, {2, 1}});
inline const BoardCells kDomino = {{0, 0}, {1, 0}};

inline BoardCells heartCells() {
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
inline GridBoard cellBoard(std::uint64_t seed, bool goals) {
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

// cellBoard(seed, true) with a goal the board comes to (few of cellBoard's
// own goals are reached): where `legs` searches one after another leave the
// pieces, each from where the one before ended to a cell drawn for one
// block (a leg with no path is left out), as miniHeartBoard's are.
inline GridBoard walkedCellBoard(std::uint64_t seed, int legs) {
  const GridBoard from = cellBoard(seed, true);
  std::uint64_t x = seed * 0xd1342543de82ef95ULL + 0x2545f4914f6cdd1dULL;
  auto rnd = [&x](int n) {
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    return static_cast<int>((x >> 11) % static_cast<std::uint64_t>(n));
  };
  const std::size_t n = from.places.size();
  std::vector<std::size_t> blocks;
  for (std::size_t i = 0; i < n; i++) {
    if (from.places[i].block) {
      blocks.push_back(i);
    }
  }
  std::vector<GridBoard::Place> at = from.places;
  for (int leg = 0; leg < legs && !blocks.empty(); leg++) {
    for (GridBoard::Place& p : at) {
      p.goalX = -1;
      p.goalY = -1;
    }
    const std::size_t mover = blocks[static_cast<std::size_t>(rnd(static_cast<int>(blocks.size())))];
    int across = 1;
    for (const std::pair<int, int> c : from.shapes[mover]) {
      across = std::max(across, c.first / 3 + 1);
    }
    at[mover].goalX = 3 * rnd(from.W / 3 - across + 1);
    at[mover].goalY = 3 * rnd(from.H / 3);
    const GridBoard g = gridBoardOf(from.W, from.H, from.shapes, at);
    SlideSearch one;
    one.nested = true;
    one.grid = 3;
    one.oneEnd = true;
    one.gridStopsApart = true;
    const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, one);
    if (!path) {
      continue;
    }
    const State& last = path->getState(path->getMoves());
    for (unsigned int i = 0; i < n; i++) {
      at[i].x = last.getX(i);
      at[i].y = last.getY(i);
    }
  }
  std::vector<GridBoard::Place> places = from.places;
  for (std::size_t i = 0; i < n; i++) {
    places[i].goalX = at[i].x;
    places[i].goalY = at[i].y;
  }
  return gridBoardOf(from.W, from.H, from.shapes, places);
}

// A small "1 to 8 Heart" on a grid of 6 (the relaxed puzzle's tests,
// test_slide_cells.cpp): three cells by two of 6 x 6. Cups of one cell with
// a 4 x 4 pocket open at the top; a heart of two cells side by side with a
// 4 x 4 pocket open to each side; and 4 x 4 small pieces, which stop at
// three places in a cell (in a cup's pocket, in the heart's left and right
// ones), any two of them in one cell on one another. Made from `seed`: the
// heart, two or three cups and two or three small pieces, the small pieces
// in the pockets or in the empty cells. The goal is one arrangement the
// board comes to: where `legs` searches one after another leave the pieces,
// each from where the one before ended to a place drawn for one block (a
// leg with no path is left out). With `copies` the cups are the copies of
// one piece and the small pieces of another.
inline GridBoard miniHeartBoard(std::uint64_t seed, int legs, bool copies = false) {
  std::uint64_t x = seed * 0x9e3779b97f4a7c15ULL + 88172645463325252ULL;
  auto rnd = [&x](int n) {
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    return static_cast<int>((x >> 11) % static_cast<std::uint64_t>(n));
  };
  const auto without = [](int w, const std::vector<std::array<int, 2>>& pockets) {
    BoardCells cells;
    for (int cy = 0; cy < 6; cy++) {
      for (int cx = 0; cx < w; cx++) {
        const bool hole = std::any_of(pockets.begin(), pockets.end(), [&](std::array<int, 2> p) {
          return cx >= p[0] && cx < p[0] + 4 && cy >= p[1] && cy < p[1] + 4;
        });
        if (!hole) {
          cells.emplace_back(cx, cy);
        }
      }
    }
    return cells;
  };
  const BoardCells cup = without(6, {{1, 0}});
  const BoardCells heart = without(12, {{0, 1}, {8, 1}});
  BoardCells small;
  for (int cy = 0; cy < 4; cy++) {
    for (int cx = 0; cx < 4; cx++) {
      small.emplace_back(cx, cy);
    }
  }
  const int cw = 3;
  const int ch = 2;
  const int cups = 2 + rnd(2);
  const int smalls = 2 + rnd(2);
  const auto blocks = static_cast<std::size_t>(1 + cups);

  // the start: the heart in two cells side by side, each cup in a cell,
  // each small piece in a cell of its own at the stop the cell's block has
  // a pocket for, or at any of the three in an empty cell
  std::vector<BoardCells> shapes{heart};
  std::vector<GridBoard::Place> places;
  // 0: empty, 1: a cup, 2 and 3: the heart's left and right cell
  std::vector<int> kind(static_cast<std::size_t>(cw * ch), 0);
  std::vector<char> taken(kind.size(), 0);
  const int hx = rnd(cw - 1);
  const int hy = rnd(ch);
  kind[static_cast<std::size_t>(hy * cw + hx)] = 2;
  kind[static_cast<std::size_t>(hy * cw + hx + 1)] = 3;
  places.push_back({6 * hx, 6 * hy, -1, -1, true});
  for (int i = 0; i < cups + smalls; i++) {
    const bool block = i < cups;
    for (int tries = 0; tries < 50; tries++) {
      const int cx = rnd(cw);
      const int cy = rnd(ch);
      const auto cell = static_cast<std::size_t>(cy * cw + cx);
      if (block ? kind[cell] != 0 : taken[cell] != 0) {
        continue;
      }
      if (block) {
        kind[cell] = 1;
        shapes.push_back(cup);
        places.push_back({6 * cx, 6 * cy, -1, -1, true});
      } else {
        taken[cell] = 1;
        const std::array<std::pair<int, int>, 3> stop = {{{1, 0}, {0, 1}, {2, 1}}};
        const std::pair<int, int> in = kind[cell] == 0
                                           ? stop[static_cast<std::size_t>(rnd(3))]
                                           : stop[static_cast<std::size_t>(kind[cell] - 1)];
        shapes.push_back(small);
        places.push_back({6 * cx + in.first, 6 * cy + in.second, -1, -1, false});
      }
      break;
    }
  }
  const std::size_t n = shapes.size();

  // the legs: each a search from where the last ended
  std::vector<std::pair<int, int>> at(n);
  for (std::size_t i = 0; i < n; i++) {
    at[i] = {places[i].x, places[i].y};
  }
  for (int leg = 0; leg < legs; leg++) {
    std::vector<GridBoard::Place> from(n);
    for (std::size_t i = 0; i < n; i++) {
      from[i] = {at[i].first, at[i].second, -1, -1, i < blocks};
    }
    const auto mover = static_cast<std::size_t>(rnd(static_cast<int>(std::min(blocks, n))));
    from[mover].goalX = 6 * rnd(mover == 0 ? cw - 1 : cw);
    from[mover].goalY = 6 * rnd(ch);
    const GridBoard g = gridBoardOf(6 * cw, 6 * ch, shapes, from);
    SlideSearch one;
    one.nested = true;
    one.grid = 6;
    one.oneEnd = true;
    one.gridStopsApart = true;
    const std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, one);
    if (!path) {
      continue;
    }
    const State& last = path->getState(path->getMoves());
    for (unsigned int i = 0; i < n; i++) {
      at[i] = {last.getX(i), last.getY(i)};
    }
  }
  for (std::size_t i = 0; i < n; i++) {
    places[i].goalX = at[i].first;
    places[i].goalY = at[i].second;
  }
  return gridBoardOf(6 * cw, 6 * ch, shapes, places, copies);
}

// A cell board on a grid of 3 whose one small piece, a unit, has two stops
// in a cell with no cell of the board between them that both cover: at the
// left of the middle row, where the pocket of the block open to the left
// holds it, and at the right, for the block open to the right. Alone in a
// cell it gets in the way of a block only where it is: the whole blocks
// beside it cannot come over it at either stop, and each block with a
// pocket only at one. Three cells by two, two of them empty; `far` puts the
// goal further off.
inline GridBoard twoStopUnitBoard(bool far) {
  const BoardCells openLeft = blockWithout({{0, 1}});
  const BoardCells openRight = blockWithout({{2, 1}});
  const BoardCells whole = blockWithout({});
  return gridBoardOf(9, 6, {openLeft, openRight, whole, whole, {{0, 0}}},
                     {{0, 0, far ? 6 : 3, far ? 3 : 0, true},
                      {6, 0, far ? 0 : 6, 0, true},
                      {3, 3, far ? 3 : 0, far ? 0 : 3, true},
                      {0, 3, far ? 0 : 3, 3, true},
                      {3, 1, far ? 2 : 8, 1, false}});
}

// The relaxed puzzle's path one move short of the board's (the plan's stage
// 8), by hand, on the pieces of miniHeartBoard: three cells by two of 6 x 6.
//   C H H      C: a cup open at the top, s, a small piece, in its pocket;
//   . W W      H: the heart, open to the left and to the right; W: blocks.
// The goal: the heart one cell to the left with s in its left pocket, the cup
// below it. The cup slides down and leaves s at the top of the empty cell;
// the heart, coming over it, holds it only at the left of the cell. The
// relaxed puzzle takes 2 moves (s is anywhere in its cell), the board 3 (s
// moved to the left of the cell first, or into the heart's pocket).
inline GridBoard relaxedHeartBoard() {
  const auto without = [](int w, const std::vector<std::array<int, 2>>& pockets) {
    BoardCells cells;
    for (int cy = 0; cy < 6; cy++) {
      for (int cx = 0; cx < w; cx++) {
        const bool hole = std::any_of(pockets.begin(), pockets.end(), [&](std::array<int, 2> p) {
          return cx >= p[0] && cx < p[0] + 4 && cy >= p[1] && cy < p[1] + 4;
        });
        if (!hole) {
          cells.emplace_back(cx, cy);
        }
      }
    }
    return cells;
  };
  BoardCells small;
  for (int cy = 0; cy < 4; cy++) {
    for (int cx = 0; cx < 4; cx++) {
      small.emplace_back(cx, cy);
    }
  }
  return gridBoardOf(18, 12,
                     {without(12, {{0, 1}, {8, 1}}), without(6, {{1, 0}}), small, without(6, {}),
                      without(6, {})},
                     {{6, 0, 0, 0, true},
                      {0, 0, 0, 6, true},
                      {1, 0, 0, 1, false},
                      {6, 6, 6, 6, true},
                      {12, 6, 12, 6, true}});
}

// A block that goes round a cell of the grid it does not fill, a domino in
// that cell, on a grid of 3 (the plan's checkpoint B, finding 1): the block
// is the cells of `filled` (cell coordinates) whole, and `inner` the cell
// its outline takes in. The goal: the block one cell to the right with the
// domino in the same cell of it, one move of the board, which the block
// makes with the domino as it holds it at every stop. Such a board has a
// cell model (the domino's cell is an empty one) and no relaxed one.
inline GridBoard roundBlockBoard(const std::vector<std::pair<int, int>>& filled,
                                 std::pair<int, int> inner) {
  BoardCells block;
  int across = 0;
  int down = 0;
  for (const std::pair<int, int> cell : filled) {
    across = std::max(across, cell.first + 1);
    down = std::max(down, cell.second + 1);
    for (int y = 0; y < 3; y++) {
      for (int x = 0; x < 3; x++) {
        block.emplace_back(3 * cell.first + x, 3 * cell.second + y);
      }
    }
  }
  return gridBoardOf(3 * (across + 1), 3 * down, {block, {{0, 0}, {1, 0}}},
                     {{0, 0, 3, 0, true},
                      {3 * inner.first, 3 * inner.second + 1, 3 * inner.first + 3,
                       3 * inner.second + 1, false}});
}

// A group that comes over a loose piece's cell where every stop of the piece
// lies on it (the plan's checkpoint B, finding 2), on a grid of 3, four
// cells in a row: a block of two cells, the left one with a pocket in its
// middle row that holds a bar, the right one whole; and an upright domino
// alone in the third cell, whose two stops there (the left and the right
// column) share no cell of the board. The block, slid right with its bar,
// fits against what all the domino's stops cover, which is nothing, where
// no arrangement has it: on the domino's cell, with no pocket for it. The
// goal: the domino in the last cell, one move.
inline GridBoard groupOverLooseBoard() {
  BoardCells block = {{0, 0}, {1, 0}, {2, 0}, {0, 2}, {1, 2}, {2, 2}};
  for (int y = 0; y < 3; y++) {
    for (int x = 3; x < 6; x++) {
      block.emplace_back(x, y);
    }
  }
  return gridBoardOf(12, 3, {block, {{0, 0}, {1, 0}, {2, 0}}, {{0, 0}, {0, 1}}},
                     {{0, 0, 0, 0, true}, {0, 1, 0, 1, false}, {6, 0, 11, 0, false}});
}

// A cell board on a grid of 3 where a move takes three moves to undo
// (docs/PLAN_FINISHED/SLIDE-RELAXED-SWITCH-PLAN.md, stage 1: R3 is false on it), three
// cells by two with three of them empty:
//   . . W      W: a whole block; H: the heart, a domino in each pocket.
//   . H H
// From the arrangement with the heart at the top left, a domino in its left
// pocket, and the other domino alone at the right of the bottom right cell,
// the heart goes down and then right with the one domino and closes round
// the other: one move, and the start. Back there takes three: the heart
// with both dominoes to the left (straight up from where it is the whole
// block is in the second domino's way out), that domino out to the right,
// the heart up. So a one-way move leads from the start end's level 3 to
// its level 0, which a window of three levels does not hold. A wide block
// turns a corner only with three empty cells: "1 to 6 Heart" has two and
// "1 to 8 Heart" one. The goal is 14 moves off: the heart at the top left
// with the dominoes in each other's pockets, the whole block one cell down.
inline GridBoard turningHeartBoard() {
  return gridBoardOf(9, 6, {heartCells(), blockWithout({}), kDomino, kDomino},
                     {{3, 3, 0, 0, true},
                      {6, 0, 6, 3, true},
                      {3, 4, 4, 1, false},
                      {7, 4, 0, 1, false}});
}

// A cell board made from `seed`, on a grid of 3, for the relaxed puzzle's
// checks (the plan's checkpoint B): two to four cells across, one or two
// down; one to three blocks whose footprint is any part of a box of up to
// three cells by two (so some go round a cell they do not fill), each of
// their cells whole or with a pocket; and one to three small pieces. A
// third of the boards have pockets in the middle row (open to the left, to
// the right, through, or a single cell at the left, the right or the
// middle) and dominoes in the middle rows; a third the same pockets and
// dominoes, units and bars of three; a third pockets at the top, the
// bottom and the corners as well, and upright dominoes too, anywhere in a
// cell. The goals are a second layout made the same way. Many have no cell
// model (two small pieces fit a cell, a piece has two stops in a pocket)
// or no relaxed one; `made` is false where no piece could be placed.
inline GridBoard pocketBoard(std::uint64_t seed, bool& made) {
  std::uint64_t x = seed * 0x9e3779b97f4a7c15ULL + 88172645463325252ULL;
  auto rnd = [&x](int n) {
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    return static_cast<int>((x >> 11) % static_cast<std::uint64_t>(n));
  };
  // 0: pockets and small pieces of any kind, anywhere in a cell; 1: the
  // middle row's, dominoes alone; 2: the middle row's, any that lie in a row
  const int kind = rnd(3);
  const int cw = 2 + rnd(3);
  const int ch = 1 + rnd(2);
  const int W = 3 * cw;
  const int H = 3 * ch;
  // the first eight are whole or open in the middle row
  const std::vector<BoardCells> pockets = {
      {},       {},       {{0, 1}, {1, 1}}, {{1, 1}, {2, 1}}, {{0, 1}, {1, 1}, {2, 1}},
      {{0, 1}}, {{2, 1}}, {{1, 1}},         {{1, 0}, {1, 1}}, {{1, 1}, {1, 2}},
      {{1, 0}}, {{0, 0}}, {{0, 0}, {1, 0}}};
  // the first four lie in a row
  const std::vector<BoardCells> smalls = {
      kDomino, kDomino, {{0, 0}}, {{0, 0}, {1, 0}, {2, 0}}, {{0, 0}, {0, 1}}};
  std::vector<BoardCells> shapes;
  const int blocks = 1 + rnd(3);
  for (int b = 0; b < blocks; b++) {
    const int bw = 1 + rnd(std::min(3, cw));
    const int bh = 1 + rnd(ch);
    std::vector<char> in(static_cast<std::size_t>(bw * bh), 0);
    bool any = false;
    for (char& cell : in) {
      cell = rnd(4) != 0 ? 1 : 0;
      any = any || cell != 0;
    }
    if (!any) {
      in[0] = 1;
    }
    BoardCells cells;
    int left = W;
    int top = H;
    for (int cy = 0; cy < bh; cy++) {
      for (int cx = 0; cx < bw; cx++) {
        if (in[static_cast<std::size_t>(cy * bw + cx)] == 0) {
          continue;
        }
        const BoardCells& pocket = pockets[static_cast<std::size_t>(rnd(kind == 0 ? 13 : 8))];
        left = std::min(left, 3 * cx);
        top = std::min(top, 3 * cy);
        for (int y = 0; y < 3; y++) {
          for (int px = 0; px < 3; px++) {
            if (std::find(pocket.begin(), pocket.end(), std::pair<int, int>{px, y}) ==
                pocket.end()) {
              cells.emplace_back(3 * cx + px, 3 * cy + y);
            }
          }
        }
      }
    }
    // its box begins at its first cells
    for (std::pair<int, int>& c : cells) {
      c.first -= left;
      c.second -= top;
    }
    shapes.push_back(std::move(cells));
  }
  const auto blockCount = static_cast<std::size_t>(blocks);
  const int pieces = 1 + rnd(3);
  for (int k = 0; k < pieces; k++) {
    shapes.push_back(smalls[static_cast<std::size_t>(kind == 1 ? 0 : rnd(kind == 0 ? 5 : 4))]);
  }

  // a layout: the blocks on the cells, the small pieces inside one cell
  // each, in its middle row unless they go anywhere (negative: nowhere)
  const auto layout = [&](std::vector<std::pair<int, int>>& at) {
    std::vector<char> occ(static_cast<std::size_t>(W * H), 0);
    at.assign(shapes.size(), {-1, -1});
    for (std::size_t i = 0; i < shapes.size(); i++) {
      const bool block = i < blockCount;
      for (int tries = 0; tries < 60 && at[i].first < 0; tries++) {
        const int px = block ? 3 * rnd(cw) : rnd(W);
        const int py = block ? 3 * rnd(ch) : kind == 0 ? rnd(H) : 3 * rnd(ch) + 1;
        bool fits = true;
        for (const std::pair<int, int> c : shapes[i]) {
          const int ax = px + c.first;
          const int ay = py + c.second;
          fits = fits && ax < W && ay < H && occ[static_cast<std::size_t>(ay * W + ax)] == 0 &&
                 (block || (ax / 3 == px / 3 && ay / 3 == py / 3));
        }
        if (!fits) {
          continue;
        }
        for (const std::pair<int, int> c : shapes[i]) {
          occ[static_cast<std::size_t>((py + c.second) * W + px + c.first)] = 1;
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
    if (from[i].first >= 0 && to[i].first >= 0) {
      placed.push_back(shapes[i]);
      places.push_back({from[i].first, from[i].second, to[i].first, to[i].second, i < blockCount});
    }
  }
  made = !placed.empty();
  return made ? gridBoardOf(W, H, placed, places) : GridBoard{};
}

// The pieces of "1 to 8 Heart" (miniHeartBoard's) on four cells by three of
// 6 x 6: the heart, eight cups and `smalls` small pieces (1 to 4), two
// cells empty. Start and goal:
//   H H C C     C C C C
//   C C . C     C . C C
//   C . C C     C . H H
// The small pieces in a cup's pocket, the heart's left one and the empty
// cells. With `copies` the cups are the copies of one piece and the small
// pieces of another: a few thousand arrangements a level at 8 to 10 moves
// an end (19 moves in all with three small pieces); without, the levels
// grow by about 2.5 a move (two small pieces: 129,148 at the start end's
// level 9, 205,657 at the goal end's level 10, the ends not met).
inline GridBoard wideHeartBoard(bool copies, int smalls) {
  const auto without = [](int w, const std::vector<std::array<int, 2>>& pockets) {
    BoardCells cells;
    for (int cy = 0; cy < 6; cy++) {
      for (int cx = 0; cx < w; cx++) {
        const bool hole = std::ranges::any_of(pockets, [&](std::array<int, 2> p) {
          return cx >= p[0] && cx < p[0] + 4 && cy >= p[1] && cy < p[1] + 4;
        });
        if (!hole) {
          cells.emplace_back(cx, cy);
        }
      }
    }
    return cells;
  };
  const BoardCells cup = without(6, {{1, 0}});
  const BoardCells heart = without(12, {{0, 1}, {8, 1}});
  BoardCells small;
  for (int cy = 0; cy < 4; cy++) {
    for (int cx = 0; cx < 4; cx++) {
      small.emplace_back(cx, cy);
    }
  }
  std::vector<BoardCells> shapes{heart};
  std::vector<GridBoard::Place> places{{0, 0, 12, 12, true}};
  const std::array<std::array<int, 2>, 8> from = {
      {{2, 0}, {3, 0}, {0, 1}, {1, 1}, {3, 1}, {0, 2}, {2, 2}, {3, 2}}};
  const std::array<std::array<int, 2>, 8> to = {
      {{0, 2}, {3, 1}, {2, 1}, {0, 1}, {3, 0}, {2, 0}, {1, 0}, {0, 0}}};
  for (std::size_t i = 0; i < from.size(); i++) {
    shapes.push_back(cup);
    places.push_back({6 * from[i][0], 6 * from[i][1], 6 * to[i][0], 6 * to[i][1], true});
  }
  const std::array<GridBoard::Place, 4> smallPlaces = {{{13, 0, 19, 0, false},
                                                        {0, 1, 12, 13, false},
                                                        {13, 6, 7, 6, false},
                                                        {7, 12, 7, 12, false}}};
  for (int i = 0; i < smalls; i++) {
    shapes.push_back(small);
    places.push_back(smallPlaces.at(static_cast<std::size_t>(i)));
  }
  return gridBoardOf(24, 18, shapes, places, copies);
}

// The board searched, and whether the search went from the goal as well.
inline std::optional<Separation> searched(const GridBoard& g, SlideSearch& s, bool& fromGoal) {
  LevelSizes levels;
  levels.watch(s);
  std::optional<Separation> path = findSlidePath(g.puz, g.pr(), *g.start, s);
  s.onLevel = nullptr;
  fromGoal = levels.fromGoal();
  return path;
}

// A search with nested slides (grid 0: every position a stop).
inline SlideSearch nestedSearch(int grid) {
  SlideSearch s;
  s.nested = true;
  s.grid = grid;
  return s;
}

}  // namespace sl::test
