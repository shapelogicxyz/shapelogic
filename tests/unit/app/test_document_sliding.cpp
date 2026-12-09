// SPDX-License-Identifier: GPL-3.0-or-later
// Sliding puzzles through the document: start/goal shapes and stamps as
// the original GUI made them (its New Start/Goal, the start/goal editor's
// clicks), the problems the user makes on them, the shape commands that keep
// the marks in step, the buttons it grayed out, the checks of its Solve, shapes
// of more than one layer, and a sliding solve played back. Every command is
// checked to undo and redo byte for byte.
#include "app_test_helpers.h"
#include "../scratch_dir.h"

#include "shapelogic/app/document.h"
#include "shapelogic/app/shape_tools.h"
#include "shapelogic/app/sliding_edits.h"
#include "shapelogic/base/solve_state.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/model/sliding.h"
#include "shapelogic/model/solution.h"
#include "shapelogic/solve/sliding_search.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

using namespace sl;
using namespace sl::app;
using sl::test::refused;
using sl::test::roundTrip;
using sl::test::ScratchDir;

namespace {

// A new shape of w by h cells (one layer) with the cells given filled.
Id piece(Document& d, unsigned int w, unsigned int h, const std::vector<CellEdit>& cells) {
  const Result<Id> s = d.createShape(std::array<unsigned int, 3>{w, h, 1});
  REQUIRE(s.has_value());
  REQUIRE(d.editCells(*s, CellTool::Fixed, 0, 0, cells).has_value());
  return *s;
}

unsigned int index(const Document& d, Id shape) { return d.shapeIndex(shape).value(); }

// A new board with a new problem on it, as the user makes them: + New
// Board, then a new problem with the board chosen as its result.
Id board(Document& d, std::array<unsigned int, 3> size) {
  const Id tray = SlidingEdits(d).addStartGoal(size).value();
  const Id p = d.createProblem().value();
  REQUIRE(d.setResult(p, tray).has_value());
  return tray;
}

// The starts and goals a board has: its first problem's (they are the
// problem's, decision 0027); none on a board no problem uses.
const SlideMarks& marksOn(const Document& d, const Voxel& tray) {
  static const SlideMarks none;
  for (unsigned int s = 0; s < d.puzzle().getNumberOfShapes(); s++) {
    if (&d.puzzle().getShape(s) == &tray) {
      const Problem* pr = sliding::trayProblem(d.puzzle(), s);
      return pr != nullptr ? pr->slideMarks() : none;
    }
  }
  return none;
}

// The piece whose start or goal covers a cell of a board (stampAt).
unsigned int stampOn(const Document& d, const Voxel& tray, int x, int y, int z, bool goal) {
  return sliding::stampAt(&tray, &marksOn(d, tray), x, y, z, goal);
}

// The start or goal mark of a cell of a board.
unsigned int markOn(const Document& d, const Voxel& tray, unsigned int x, unsigned int y,
                    unsigned int z, bool goal) {
  return marksOn(d, tray).get(tray.getIndex(x, y, z), goal);
}

// The marks of a start/goal shape as text: per cell "start/goal".
std::string marks(const Document& d, Id tray) {
  const Voxel& v = d.puzzle().getShape(index(d, tray));
  const SlideMarks& m = marksOn(d, v);
  std::string out;
  for (unsigned int i = 0; i < v.getXYZ(); i++) {
    out += std::to_string(m.start(i)) + "/" + std::to_string(m.goal(i)) + " ";
  }
  return out;
}

}  // namespace

TEST_CASE("sliding document: the 81-move test puzzle built through the commands solves",
          "[app][sliding]") {
  // tests/data/puzzles/test_sliding_solver.xmpuzzle rebuilt as the GUI
  // would: a 4x5 start/goal shape, ten pieces stamped in the order the
  // file's problem lists them, the 2x2 block's goal at the bottom center
  Document d(GridKind::Sliding);
  const Id tray =
      roundTrip(d, [](Document& x) { return SlidingEdits(x).addStartGoal({4, 5, 1}); }).value();
  // no problem comes with the board: the user makes one and chooses it
  CHECK(d.problemIds().empty());
  CHECK(d.puzzle().getShape(index(d, tray)).getName() == "sg:1:");
  const Id problem = roundTrip(d, [](Document& x) { return x.createProblem(); }).value();
  roundTrip(d, [=](Document& x) { return x.setResult(problem, tray); });
  CHECK(d.puzzle().getProblem(0).getName().empty());

  const Id block = piece(d, 2, 2, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}});
  std::vector<Id> upright;
  for (int k = 0; k < 4; k++) {
    upright.push_back(piece(d, 1, 2, {{0, 0, 0}, {0, 1, 0}}));
  }
  const Id flat = piece(d, 2, 1, {{0, 0, 0}, {1, 0, 0}});
  std::vector<Id> unit;
  for (int k = 0; k < 4; k++) {
    unit.push_back(piece(d, 1, 1, {{0, 0, 0}}));
  }
  // the file's order: S2, S3, S4, S7, S8, S9, S10, S11, S5, S6
  const std::vector<std::pair<Id, std::array<int, 2>>> starts = {
      {block, {1, 4}},     {upright[0], {0, 4}}, {upright[1], {0, 2}}, {flat, {1, 2}},
      {unit[0], {1, 1}},   {unit[1], {0, 0}},    {unit[2], {3, 0}},    {unit[3], {2, 1}},
      {upright[2], {3, 4}}, {upright[3], {3, 2}},
  };
  for (const auto& [shape, at] : starts) {
    const Id s = shape;
    const int x = at[0];
    const int y = at[1];
    CHECK(roundTrip(d, [=](Document& z) {
            return SlidingEdits(z).placeStamp(tray, s, x, y, 0, false);
          }).value());
  }
  // a goal without which the shape is not valid yet
  CHECK_FALSE(sliding::startGoalError(d.puzzle(), index(d, tray)).empty());
  CHECK(roundTrip(d, [=](Document& z) {
          return SlidingEdits(z).placeStamp(tray, block, 1, 1, 0, true);
        }).value());
  CHECK(sliding::startGoalError(d.puzzle(), index(d, tray)).empty());

  // the problem and the marks are the file's
  const Puzzle fixture = test::openFixture("test_sliding_solver.xmpuzzle").puzzle();
  const Problem& want = fixture.getProblem(0);
  const Problem& got = d.puzzle().getProblem(0);
  REQUIRE(got.getNumberOfParts() == want.getNumberOfParts());
  for (unsigned int p = 0; p < got.getNumberOfParts(); p++) {
    CHECK(got.getShapeIdOfPart(p) == want.getShapeIdOfPart(p));
    CHECK(got.getPartMinimum(p) == 1);
    CHECK(got.getPartMaximum(p) == 1);
  }
  const Voxel& wantTray = fixture.getShape(0);
  CHECK(got.slideMarks().any(false));
  CHECK(got.slideMarks().any(true));
  for (unsigned int i = 0; i < wantTray.getXYZ(); i++) {
    CHECK(got.slideMarks().start(i) == want.slideMarks().start(i));
    CHECK(got.slideMarks().goal(i) == want.slideMarks().goal(i));
  }
  // and the pieces carry no colors: the marks hold them to their starts
  for (unsigned int s = 1; s < d.puzzle().getNumberOfShapes(); s++) {
    CHECK(sliding::pieceColor(d.puzzle(), s) == 0);
  }
  CHECK(d.colorIds().empty());

  // solved through the document: one solution of 81 moves, which plays
  SolveOptions o;
  o.disassemble = true;
  REQUIRE(d.solveStart(d.problemIds()[0], o).has_value());
  REQUIRE(d.solveWait(d.problemIds()[0]).has_value());
  (void)d.poll();
  const Problem& solved = d.puzzle().getProblem(0);
  REQUIRE(solved.getNumberOfSavedSolutions() == 1);
  CHECK(solved.getSavedSolution(0).getDisassembly()->getMoves() == 81);
  const Result<PlaybackSampler> pb =
      d.playback(d.problemIds()[0], solved.getSavedSolution(0).getId());
  REQUIRE(pb.has_value());
  CHECK(pb->stepCount() == 81);
}

TEST_CASE("sliding document: stamps are placed, moved, taken off and checked", "[app][sliding]") {
  Document d(GridKind::Sliding);
  const Id tray = board(d, {5, 3, 1});
  const Id L = piece(d, 2, 2, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}});
  const Id U = piece(d, 1, 1, {{0, 0, 0}});

  // placed, then placed again at the same place: taken off
  CHECK(roundTrip(d, [=](Document& x) {
          return SlidingEdits(x).placeStamp(tray, L, 1, 1, 0, false);
        }).value());
  CHECK_FALSE(roundTrip(d, [=](Document& x) {
                return SlidingEdits(x).placeStamp(tray, L, 1, 1, 0, false);
              }).value());
  CHECK(SlidingEdits(d).placeStamp(tray, L, 1, 1, 0, false).value());
  // elsewhere: moved
  CHECK(roundTrip(d, [=](Document& x) {
          return SlidingEdits(x).placeStamp(tray, L, 0, 2, 0, false);
        }).value());
  CHECK(stampOn(d, d.puzzle().getShape(index(d, tray)), 0, 2, 0, false) == index(d, L));

  // what does not fit is refused with the reason, nothing changed
  refused(d, Errc::InvalidArgument,
          [=](Document& x) { return SlidingEdits(x).placeStamp(tray, L, 4, 0, 0, false); });
  refused(d, Errc::InvalidArgument,
          [=](Document& x) { return SlidingEdits(x).placeStamp(tray, U, 0, 1, 0, false); });
  // a start/goal shape is no piece, and a piece is no start/goal shape
  refused(d, Errc::InvalidArgument,
          [=](Document& x) { return SlidingEdits(x).placeStamp(tray, tray, 0, 0, 0, true); });
  refused(d, Errc::InvalidArgument,
          [=](Document& x) { return SlidingEdits(x).placeStamp(U, L, 0, 0, 0, true); });

  // the right click: what is under the cell comes off; nothing there:
  // false (the L at (0,2) covers (0,2), (0,1) and (1,1))
  CHECK(roundTrip(d, [=](Document& x) {
          return SlidingEdits(x).clearStampAt(tray, 1, 1, 0, false);
        }).value());
  CHECK_FALSE(SlidingEdits(d).clearStampAt(tray, 1, 1, 0, false).value());
  CHECK_FALSE(SlidingEdits(d).clearStampAt(tray, 1, 2, 0, false).value());

  // not on other grids
  Document bricks(GridKind::Bricks);
  refused(bricks, Errc::Unsupported,
          [](Document& x) { return SlidingEdits(x).addStartGoal({3, 3, 1}); });
}

TEST_CASE("sliding document: the starts are cloned to the goals, and back", "[app][sliding]") {
  Document d(GridKind::Sliding);
  const Id tray = board(d, {4, 2, 1});
  const Id a = piece(d, 2, 1, {{0, 0, 0}, {1, 0, 0}});
  const Id b = piece(d, 1, 1, {{0, 0, 0}});
  REQUIRE(SlidingEdits(d).placeStamp(tray, a, 0, 1, 0, false).value());
  REQUIRE(SlidingEdits(d).placeStamp(tray, b, 3, 0, 0, true).value());
  const unsigned int ma = index(d, a) + 1;
  const unsigned int mb = index(d, b) + 1;

  // start to goal: the goals become the starts, b's goal replaced
  roundTrip(d, [=](Document& x) { return SlidingEdits(x).cloneStamps(tray, true); });
  const Voxel& v = d.puzzle().getShape(index(d, tray));
  CHECK(markOn(d, v, 0, 1, 0, true) == ma);
  CHECK(markOn(d, v, 1, 1, 0, true) == ma);
  CHECK(markOn(d, v, 3, 0, 0, true) == 0);
  CHECK(sliding::startGoalError(d.puzzle(), index(d, tray)).empty());

  // goal to start, after the goal moved
  REQUIRE(SlidingEdits(d).placeStamp(tray, b, 3, 0, 0, true).value());
  roundTrip(d, [=](Document& x) { return SlidingEdits(x).cloneStamps(tray, false); });
  CHECK(markOn(d, d.puzzle().getShape(index(d, tray)), 3, 0, 0, false) == mb);

  // a start on a corridor cannot be a goal: refused, nothing changed
  REQUIRE(d.editCells(tray, CellTool::Variable, 0, 0, {{0, 0, 0}}).has_value());
  REQUIRE(SlidingEdits(d).placeStamp(tray, b, 0, 0, 0, false).value());
  refused(d, Errc::InvalidArgument,
          [=](Document& x) { return SlidingEdits(x).cloneStamps(tray, true); });
  refused(d, Errc::InvalidArgument,
          [=](Document& x) { return SlidingEdits(x).cloneStamps(a, true); });
  roundTrip(d, [=](Document& x) { return SlidingEdits(x).cloneStamps(tray, false); });
}

TEST_CASE("sliding document: a position becomes the problem's starts or goals",
          "[app][sliding]") {
  // a unit to bring from the left of a row of three to its right
  Document d(GridKind::Sliding);
  const Id tray = board(d, {3, 1, 1});
  const Id a = piece(d, 1, 1, {{0, 0, 0}});
  REQUIRE(SlidingEdits(d).placeStamp(tray, a, 0, 0, 0, false).value());
  REQUIRE(SlidingEdits(d).placeStamp(tray, a, 2, 0, 0, true).value());
  const Id p = d.problemIds()[0];
  const unsigned int ma = index(d, a) + 1;
  SolveOptions o;
  o.disassemble = true;
  REQUIRE(d.solveStart(p, o).has_value());
  REQUIRE(d.solveWait(p).has_value());
  (void)d.poll();
  REQUIRE(d.puzzle().getProblem(0).getNumberOfSavedSolutions() == 1);
  CHECK(sliding::startLayout(d.puzzle(), d.puzzle().getProblem(0)).value() ==
        std::vector<sliding::TrayCell>{{0, 0, 0}});

  // the position it has already: nothing changes, the solution stays
  const std::uint64_t rev = d.revision();
  const std::size_t steps = d.history().undo.size();
  CHECK_FALSE(SlidingEdits(d).setSlideLayout(p, false, {{0, 0, 0}}).value());
  CHECK_FALSE(SlidingEdits(d).setSlideLayout(p, true, {{2, 0, 0}}).value());
  CHECK(d.revision() == rev);
  CHECK(d.history().undo.size() == steps);
  CHECK(d.puzzle().getProblem(0).getNumberOfSavedSolutions() == 1);

  // another start: one step, and what the problem had found is gone
  CHECK(roundTrip(d, [=](Document& x) {
          return SlidingEdits(x).setSlideLayout(p, false, {{1, 0, 0}});
        }).value());
  CHECK(d.history().undo.back() == "Set start position");
  const Voxel& v = d.puzzle().getShape(index(d, tray));
  CHECK(markOn(d, v, 0, 0, 0, false) == 0);
  CHECK(markOn(d, v, 1, 0, 0, false) == ma);
  CHECK(markOn(d, v, 2, 0, 0, true) == ma);
  CHECK(d.puzzle().getProblem(0).getNumberOfSavedSolutions() == 0);

  // another goal: the start stays
  CHECK(roundTrip(d, [=](Document& x) {
          return SlidingEdits(x).setSlideLayout(p, true, {{0, 0, 0}});
        }).value());
  CHECK(d.history().undo.back() == "Set goal position");
  CHECK(markOn(d, d.puzzle().getShape(index(d, tray)), 0, 0, 0, true) == ma);
  CHECK(markOn(d, d.puzzle().getShape(index(d, tray)), 2, 0, 0, true) == 0);
  CHECK(markOn(d, d.puzzle().getShape(index(d, tray)), 1, 0, 0, false) == ma);

  // no position of the pieces: refused, nothing changed
  refused(d, Errc::InvalidArgument,
          [=](Document& x) { return SlidingEdits(x).setSlideLayout(p, false, {{3, 0, 0}}); });
  refused(d, Errc::InvalidArgument,
          [=](Document& x) { return SlidingEdits(x).setSlideLayout(p, false, {}); });
  refused(d, Errc::InvalidArgument, [=](Document& x) {
    return SlidingEdits(x).setSlideLayout(p, true, {{0, 0, 0}, {1, 0, 0}});
  });
  refused(d, Errc::NotFound,
          [=](Document& x) { return SlidingEdits(x).setSlideLayout(p + 999, false, {}); });
  // a goal cannot be on a corridor; a start can
  REQUIRE(d.editCells(tray, CellTool::Variable, 0, 0, {{2, 0, 0}}).has_value());
  refused(d, Errc::InvalidArgument,
          [=](Document& x) { return SlidingEdits(x).setSlideLayout(p, true, {{2, 0, 0}}); });
  CHECK(roundTrip(d, [=](Document& x) {
          return SlidingEdits(x).setSlideLayout(p, false, {{2, 0, 0}});
        }).value());

  // a problem with no board, and another grid
  const Id q = d.createProblem().value();
  refused(d, Errc::InvalidArgument,
          [=](Document& x) { return SlidingEdits(x).setSlideLayout(q, false, {}); });
  Document bricks(GridKind::Bricks);
  const Id bp = bricks.createProblem().value();
  refused(bricks, Errc::Unsupported,
          [=](Document& x) { return SlidingEdits(x).setSlideLayout(bp, false, {}); });
}

TEST_CASE("sliding document: a position is not saved while the problem is solving",
          "[app][sliding]") {
  // a long search: the fifteen puzzle with two tiles swapped
  Document d = test::openFixture("sliding/slide_swapped_fifteen.xmpuzzle");
  const Id p = d.problemIds().front();
  const std::vector<sliding::TrayCell> at =
      sliding::startLayout(d.puzzle(), d.puzzle().getProblem(0)).value();
  std::vector<sliding::TrayCell> moved = at;
  std::swap(moved.front(), moved.back());
  SolveOptions o;
  o.disassemble = true;
  REQUIRE(d.solveStart(p, o).has_value());
  // checked while holding the problem's lock, so the run cannot end
  d.readProblem(0, [&](const Problem&) {
    REQUIRE(isActive(d.solveState(p)));
    const std::uint64_t rev = d.revision();
    for (const bool goal : {false, true}) {
      const Result<bool> r = SlidingEdits(d).setSlideLayout(p, goal, moved);
      REQUIRE_FALSE(r.has_value());
      CHECK(r.error().code == Errc::InvalidState);
    }
    CHECK(d.revision() == rev);
  });
  REQUIRE(d.solveAbort(p).has_value());
  CHECK(SlidingEdits(d).setSlideLayout(p, false, moved).value());
}

TEST_CASE("sliding document: one side's board is cleared", "[app][sliding]") {
  Document d(GridKind::Sliding);
  const Id tray = board(d, {4, 2, 1});
  const Id a = piece(d, 2, 1, {{0, 0, 0}, {1, 0, 0}});
  const Id b = piece(d, 1, 1, {{0, 0, 0}});
  REQUIRE(SlidingEdits(d).placeStamp(tray, a, 0, 1, 0, false).value());
  REQUIRE(SlidingEdits(d).placeStamp(tray, b, 3, 0, 0, false).value());
  REQUIRE(SlidingEdits(d).placeStamp(tray, b, 3, 1, 0, true).value());
  const unsigned int mb = index(d, b) + 1;

  // the starts off, the goal kept
  CHECK(
      roundTrip(d, [=](Document& x) { return SlidingEdits(x).clearStamps(tray, false); }).value());
  CHECK_FALSE(d.puzzle().getProblem(0).slideMarks().any(false));
  CHECK(markOn(d, d.puzzle().getShape(index(d, tray)), 3, 1, 0, true) == mb);
  // nothing there: false, no step
  CHECK_FALSE(SlidingEdits(d).clearStamps(tray, false).value());
  CHECK(roundTrip(d, [=](Document& x) { return SlidingEdits(x).clearStamps(tray, true); }).value());
  CHECK(d.puzzle().getProblem(0).slideMarks().empty());
  refused(d, Errc::InvalidArgument,
          [=](Document& x) { return SlidingEdits(x).clearStamps(a, true); });
}

TEST_CASE("sliding document: the shape commands keep the marks in step", "[app][sliding]") {
  Document d(GridKind::Sliding);
  const Id tray = board(d, {4, 3, 1});
  const Id a = piece(d, 1, 1, {{0, 0, 0}});
  const Id b = piece(d, 2, 1, {{0, 0, 0}, {1, 0, 0}});
  REQUIRE(SlidingEdits(d).placeStamp(tray, a, 0, 0, 0, false).value());
  REQUIRE(SlidingEdits(d).placeStamp(tray, b, 2, 2, 0, false).value());
  REQUIRE(SlidingEdits(d).placeStamp(tray, b, 0, 2, 0, true).value());
  const unsigned int ia = index(d, a);
  const unsigned int ib = index(d, b);

  SECTION("delete: the marks of the shapes above move down, the shape's own go") {
    roundTrip(d, [=](Document& x) { return x.deleteShape(a); });
    const Voxel& t = d.puzzle().getShape(index(d, tray));
    CHECK(stampOn(d, t, 0, 0, 0, false) == static_cast<unsigned int>(-1));
    // b is a shape lower now, and so is its mark
    CHECK(index(d, b) == ib - 1);
    CHECK(stampOn(d, t, 2, 2, 0, false) == index(d, b));
    CHECK(stampOn(d, t, 0, 2, 0, true) == index(d, b));
    // and the problem keeps b alone
    REQUIRE(d.puzzle().getProblem(0).getNumberOfParts() == 1);
    CHECK(d.puzzle().getProblem(0).getShapeIdOfPart(0) == index(d, b));
  }
  SECTION("move: the marks follow") {
    roundTrip(d, [=](Document& x) { return x.moveShape(b, ia); });
    const Voxel& t = d.puzzle().getShape(index(d, tray));
    CHECK(stampOn(d, t, 2, 2, 0, false) == index(d, b));
    CHECK(stampOn(d, t, 0, 0, 0, false) == index(d, a));
    CHECK(stampOn(d, t, 0, 2, 0, true) == index(d, b));
  }
  SECTION("duplicate a start/goal shape: the next number, no problem") {
    const Id copy = roundTrip(d, [=](Document& x) { return x.duplicateShape(tray); }).value();
    CHECK(d.puzzle().getShape(index(d, copy)).getName() == "sg:2:");
    CHECK(d.problemIds().size() == 1);
    // the starts and goals are the problem's: the copy, no problem's yet, has none
    CHECK(sliding::trayProblem(d.puzzle(), index(d, copy)) == nullptr);
    CHECK(d.puzzle().getProblem(0).slideMarks().any(false));
    // a copy of a piece is a plain copy
    const Id pc = roundTrip(d, [=](Document& x) { return x.duplicateShape(a); }).value();
    CHECK(d.puzzle().getShape(index(d, pc)).getName().empty());
    CHECK(d.problemIds().size() == 1);
  }
  SECTION("rename a start/goal shape: the user's part") {
    roundTrip(d, [=](Document& x) { return x.renameShape(tray, "Klotski"); });
    CHECK(d.puzzle().getShape(index(d, tray)).getName() == "sg:1:Klotski");
    CHECK(sliding::displayName(&d.puzzle().getShape(index(d, tray))) == "Klotski");
    // the problem on it keeps its own name
    CHECK(d.puzzle().getProblem(0).getName().empty());
  }
  SECTION("edit a piece: moved in its grid it keeps its marks, changed it loses them") {
    const std::string before = marks(d, tray);
    // b moved one row up in its own 2x1 grid: grow it first, then move
    REQUIRE(d.resizeShape(b, 2, 2, 1, false).has_value());
    CHECK(marks(d, tray) == before);
    CHECK(d.lastChange().notice.empty());
    const test::DocState was = test::state(d);
    // in a group (a stroke) the notice is told by its end, once, beside
    // what the edits threw away (ChangeSet::dropped)
    REQUIRE(d.beginGroup("Draw").has_value());
    REQUIRE(d.editCells(b, CellTool::Fixed, 0, 0, {{0, 1, 0}}).has_value());
    CHECK(d.lastChange().notice.empty());
    REQUIRE(d.endGroup().has_value());
    CHECK(d.lastChange().notice == "S2 changed shape: its start and goal were removed from B1.");
    REQUIRE(d.undo().has_value());
    REQUIRE(d.editCells(b, CellTool::Fixed, 0, 0, {{0, 1, 0}}).has_value());
    CHECK(d.lastChange().notice ==
          "S2 changed shape: its start and goal were removed from B1.");
    const Voxel& t = d.puzzle().getShape(index(d, tray));
    CHECK(stampOn(d, t, 2, 2, 0, false) == static_cast<unsigned int>(-1));
    CHECK(stampOn(d, t, 0, 2, 0, true) == static_cast<unsigned int>(-1));
    CHECK(stampOn(d, t, 0, 0, 0, false) == ia);
    // b keeps its part (the original's sync only adds parts)
    CHECK(d.puzzle().getProblem(0).getShapeMaximum(ib) == 1);
    // one step: undone, everything is back
    const test::DocState now = test::state(d);
    REQUIRE(d.undo().has_value());
    CHECK(test::state(d) == was);
    REQUIRE(d.redo().has_value());
    CHECK(test::state(d) == now);
  }
  SECTION("walls on a start/goal shape: the problem follows") {
    // a's start cell made a wall: its mark goes (the part stays, as the
    // original's sync only adds parts)
    roundTrip(d, [=](Document& x) {
      return x.editCells(tray, CellTool::Erase, 0, 0, {{0, 0, 0}});
    });
    CHECK(stampOn(d, d.puzzle().getShape(index(d, tray)), 0, 0, 0, false) ==
          static_cast<unsigned int>(-1));
    CHECK(d.puzzle().getProblem(0).getNumberOfParts() == 2);
  }
}

TEST_CASE("sliding document: what the original grayed out is refused", "[app][sliding]") {
  Document d(GridKind::Sliding);
  const Id tray = board(d, {4, 3, 1});
  const Id a = piece(d, 1, 1, {{0, 0, 0}});
  const Id free = piece(d, 1, 1, {{0, 0, 0}});
  REQUIRE(SlidingEdits(d).placeStamp(tray, a, 0, 0, 0, false).value());
  const Id p = d.problemIds()[0];

  // the result is a board, never a piece; a stamped piece keeps a copy
  // for each of its stamps while it stays, and may have more
  refused(d, Errc::InvalidArgument, [=](Document& x) { return x.setResult(p, free); });
  refused(d, Errc::InvalidArgument, [=](Document& x) { return x.setPieceCount(p, a, 0, 3); });
  roundTrip(d, [=](Document& x) { return x.addPiece(p, a); });
  CHECK(d.puzzle().getProblem(0).getShapeMaximum(index(d, a)) == 2);
  roundTrip(d, [=](Document& x) { return x.removePiece(p, a); });
  CHECK(d.puzzle().getProblem(0).getShapeMaximum(index(d, a)) == 1);
  // no groups
  refused(d, Errc::InvalidArgument, [=](Document& x) { return x.setGroup(p, a, 1); });
  refused(d, Errc::InvalidArgument, [=](Document& x) { return x.setGroupCount(p, a, 1, 1); });
  refused(d, Errc::InvalidArgument, [=](Document& x) { return x.deleteGroup(p, 1); });

  // the bulk buttons leave a stamped piece alone
  roundTrip(d, [=](Document& x) { return x.addOneOfEach(p); });
  CHECK(d.puzzle().getProblem(0).getShapeMaximum(index(d, a)) == 1);
  CHECK(d.puzzle().getProblem(0).getShapeMaximum(index(d, free)) == 1);
  roundTrip(d, [=](Document& x) { return x.setRangeAll(p, 0, 3); });
  CHECK(d.puzzle().getProblem(0).getShapeMaximum(index(d, a)) == 1);
  CHECK(d.puzzle().getProblem(0).getShapeMaximum(index(d, free)) == 3);
  roundTrip(d, [=](Document& x) { return x.removeAllPieces(p); });
  CHECK(d.puzzle().getProblem(0).getShapeMaximum(index(d, a)) == 1);
  CHECK(d.puzzle().getProblem(0).getShapeMaximum(index(d, free)) == 0);
  // an unstamped piece's count can be set
  roundTrip(d, [=](Document& x) { return x.setPieceCount(p, free, 1, 2); });

  // the colors are the user's, as on every grid (the original kept the
  // start marks in them and hid the color group): added, painted on a
  // tray cell and deleted, the marks stay as they were
  CHECK(d.colorIds().empty());
  const std::string before = marks(d, tray);
  const Id red = roundTrip(d, [](Document& x) { return x.addColor(Rgb{255, 0, 0}); }).value();
  roundTrip(d, [=](Document& x) { return x.editCells(tray, CellTool::Paint, red, 0, {{0, 0, 0}}); });
  CHECK(d.puzzle().getShape(index(d, tray)).getColor(0, 0, 0) == 1);
  CHECK(marks(d, tray) == before);
  roundTrip(d, [=](Document& x) { return x.deleteColor(red); });
  CHECK(d.puzzle().getShape(index(d, tray)).getColor(0, 0, 0) == 0);
  CHECK(marks(d, tray) == before);
  CHECK(sliding::startGoalError(d.puzzle(), index(d, tray)).empty() ==
        sliding::startGoalError(d.puzzle(), index(d, tray)).empty());
}

TEST_CASE("sliding document: the user makes the problems and chooses their boards",
          "[app][sliding]") {
  Document d(GridKind::Sliding);
  const Id b1 = SlidingEdits(d).addStartGoal({4, 2, 1}).value();
  const Id b2 = SlidingEdits(d).addStartGoal({4, 2, 1}).value();
  const Id a = piece(d, 1, 1, {{0, 0, 0}});
  const Id c = piece(d, 1, 1, {{0, 0, 0}});
  REQUIRE(d.problemIds().empty());

  // a new problem has no result, and the color rules every grid starts
  // with (none without colors); a piece is no result, a board is
  const Id p = roundTrip(d, [](Document& x) { return x.createProblem(); }).value();
  CHECK_FALSE(d.puzzle().getProblem(0).resultValid());
  CHECK(d.puzzle().getProblem(0).getColorConstraints().empty());
  refused(d, Errc::InvalidArgument, [=](Document& x) { return x.setResult(p, a); });
  // a board no problem uses takes no starts or goals: they are a problem's
  refused(d, Errc::InvalidArgument,
          [=](Document& x) { return SlidingEdits(x).placeStamp(b1, a, 0, 0, 0, false); });
  // chosen: the pieces then stamped on it come in, and the board is valid for it
  roundTrip(d, [=](Document& x) { return x.setResult(p, b1); });
  REQUIRE(SlidingEdits(d).placeStamp(b1, a, 0, 0, 0, false).value());
  REQUIRE(SlidingEdits(d).placeStamp(b1, a, 3, 1, 0, true).value());
  CHECK(d.puzzle().getProblem(0).getResultId() == index(d, b1));
  CHECK(d.puzzle().getProblem(0).getShapeMinimum(index(d, a)) == 1);
  CHECK(d.puzzle().getProblem(0).getShapeMaximum(index(d, b2)) == 0);
  CHECK(sliding::startGoalError(d.puzzle(), index(d, b1), &d.puzzle().getProblem(0)).empty());
  // its name is its own: renaming it leaves the board, and the board's name the problem
  roundTrip(d, [=](Document& x) { return x.renameProblem(p, "Easy"); });
  CHECK(d.puzzle().getShape(index(d, b1)).getName() == "sg:1:");
  roundTrip(d, [=](Document& x) { return x.renameShape(b1, "Klotski"); });
  CHECK(d.puzzle().getProblem(0).getName() == "Easy");
  // another board of the same size: the starts and goals go along, and
  // back with what was added there
  CHECK(d.puzzle().getProblem(0).getShapeMaximum(index(d, c)) == 0);
  roundTrip(d, [=](Document& x) { return x.setResult(p, b2); });
  CHECK(d.lastChange().notice.empty());
  CHECK(stampOn(d, d.puzzle().getShape(index(d, b2)), 0, 0, 0, false) == index(d, a));
  CHECK(stampOn(d, d.puzzle().getShape(index(d, b2)), 3, 1, 0, true) == index(d, a));
  REQUIRE(SlidingEdits(d).placeStamp(b2, c, 2, 0, 0, false).value());
  CHECK(d.puzzle().getProblem(0).getShapeMaximum(index(d, c)) == 1);
  roundTrip(d, [=](Document& x) { return x.setResult(p, b1); });
  CHECK(stampOn(d, d.puzzle().getShape(index(d, b1)), 2, 0, 0, false) == index(d, c));

  // two problems may share a board; the copies a stamp may have are the
  // problem's named
  const Id q = roundTrip(d, [](Document& x) { return x.createProblem(); }).value();
  roundTrip(d, [=](Document& x) { return x.setResult(q, b1); });
  CHECK(d.puzzle().getProblem(1).getResultId() == index(d, b1));
  roundTrip(d, [=](Document& x) { return x.setPieceCount(q, a, 2, 2); });
  // q starts with no starts or goals; its two copies of a are placed one
  // by one (in p, with one copy, the start would move)
  CHECK(d.puzzle().getProblem(1).slideMarks().empty());
  const SlideMarks first = d.puzzle().getProblem(0).slideMarks();
  for (const int x : {0, 1}) {
    CHECK(roundTrip(d, [=](Document& z) {
            return SlidingEdits(z).placeStamp(b1, a, x, 1, 0, false, q);
          }).value());
  }
  const Voxel& shared = d.puzzle().getShape(index(d, b1));
  const SlideMarks& second = d.puzzle().getProblem(1).slideMarks();
  CHECK(sliding::stampAt(&shared, &second, 0, 1, 0, false) == index(d, a));
  CHECK(sliding::stampAt(&shared, &second, 1, 1, 0, false) == index(d, a));
  // p, sharing the board, keeps its own layout and its one copy
  CHECK(d.puzzle().getProblem(0).slideMarks() == first);
  CHECK(d.puzzle().getProblem(0).getShapeMinimum(index(d, a)) == 1);
  // the validity is the problem's: p has a at a start and a goal, q no goal
  CHECK(sliding::startGoalError(d.puzzle(), index(d, b1), &d.puzzle().getProblem(0)).empty());
  CHECK_FALSE(
      sliding::startGoalError(d.puzzle(), index(d, b1), &d.puzzle().getProblem(1)).empty());
  // a problem not on the board is refused
  refused(d, Errc::InvalidArgument,
          [=](Document& x) { return SlidingEdits(x).placeStamp(b2, c, 2, 0, 0, false, q); });

  // cleared: no result, the parts stay
  roundTrip(d, [=](Document& x) { return x.clearResult(q); });
  CHECK_FALSE(d.puzzle().getProblem(1).resultValid());
  CHECK(d.puzzle().getProblem(1).getShapeMaximum(index(d, a)) == 2);
  // a board deleted: the problems on it stay, without a result
  roundTrip(d, [=](Document& x) { return x.deleteShape(b1); });
  REQUIRE(d.problemIds().size() == 2);
  CHECK_FALSE(d.puzzle().getProblem(0).resultValid());
  // and problems are deleted as on other grids
  roundTrip(d, [=](Document& x) { return x.deleteProblem(q); });
  CHECK(d.problemIds().size() == 1);
}

TEST_CASE("sliding document: problems share a board, each with starts and goals of its own",
          "[app][sliding]") {
  Document d(GridKind::Sliding);
  const Id b1 = SlidingEdits(d).addStartGoal({4, 2, 1}).value();
  const Id a = piece(d, 1, 1, {{0, 0, 0}});
  // a board no problem uses has no starts or goals: they are a problem's
  refused(d, Errc::InvalidArgument,
          [=](Document& x) { return SlidingEdits(x).placeStamp(b1, a, 0, 0, 0, false); });
  const Id p = roundTrip(d, [](Document& x) { return x.createProblem(); }).value();
  roundTrip(d, [=](Document& x) { return x.setResult(p, b1); });
  REQUIRE(SlidingEdits(d).placeStamp(b1, a, 0, 0, 0, false, p).value());
  REQUIRE(SlidingEdits(d).placeStamp(b1, a, 3, 1, 0, true, p).value());

  // the copy is on the same board, with a copy of the starts and goals
  const Id q = roundTrip(d, [=](Document& x) { return x.duplicateProblem(p); }).value();
  REQUIRE(d.shapeIds().size() == 2);
  const unsigned int tray = index(d, b1);
  CHECK(d.puzzle().getProblem(0).getResultId() == tray);
  CHECK(d.puzzle().getProblem(1).getResultId() == tray);
  CHECK(d.puzzle().getProblem(1).slideMarks() == d.puzzle().getProblem(0).slideMarks());
  CHECK(d.puzzle().getProblem(1).getShapeMinimum(index(d, a)) == 1);
  CHECK(sliding::startGoalError(d.puzzle(), tray, &d.puzzle().getProblem(1)).empty());

  // a start moved in the copy leaves the original's where it was
  const SlideMarks original = d.puzzle().getProblem(0).slideMarks();
  REQUIRE(roundTrip(d, [=](Document& x) {
            return SlidingEdits(x).placeStamp(b1, a, 1, 0, 0, false, q);
          }).value());
  const Voxel& v = d.puzzle().getShape(tray);
  CHECK(d.puzzle().getProblem(0).slideMarks() == original);
  CHECK(sliding::stampAt(&v, &d.puzzle().getProblem(0).slideMarks(), 0, 0, 0, false) ==
        index(d, a));
  CHECK(sliding::stampAt(&v, &d.puzzle().getProblem(1).slideMarks(), 1, 0, 0, false) ==
        index(d, a));
  CHECK(sliding::stampAt(&v, &d.puzzle().getProblem(1).slideMarks(), 0, 0, 0, false) ==
        static_cast<unsigned int>(-1));

  // so do the right click and the clone buttons
  CHECK(roundTrip(d, [=](Document& x) {
          return SlidingEdits(x).clearStampAt(b1, 3, 1, 0, true, q);
        }).value());
  CHECK(d.puzzle().getProblem(0).slideMarks() == original);
  CHECK_FALSE(d.puzzle().getProblem(1).slideMarks().any(true));
  roundTrip(d, [=](Document& x) { return SlidingEdits(x).cloneStamps(b1, true, q); });
  CHECK(d.puzzle().getProblem(0).slideMarks() == original);
  CHECK(sliding::stampAt(&v, &d.puzzle().getProblem(1).slideMarks(), 1, 0, 0, true) ==
        index(d, a));
  // without a problem named: the board's first
  CHECK(roundTrip(d, [=](Document& x) {
          return SlidingEdits(x).clearStampAt(b1, 0, 0, 0, false);
        }).value());
  CHECK_FALSE(d.puzzle().getProblem(0).slideMarks().any(false));
  CHECK(d.puzzle().getProblem(1).slideMarks().any(false));

  // the file keeps each problem's
  const Result<Puzzle> again = io::parsePuzzle(io::writePuzzle(d.puzzle()));
  REQUIRE(again.has_value());
  CHECK(again->getProblem(0).slideMarks() == d.puzzle().getProblem(0).slideMarks());
  CHECK(again->getProblem(1).slideMarks() == d.puzzle().getProblem(1).slideMarks());

  // a problem without a board copies as before
  const Id r = roundTrip(d, [](Document& x) { return x.createProblem(); }).value();
  roundTrip(d, [=](Document& x) { return x.duplicateProblem(r); });
  CHECK(d.shapeIds().size() == 2);
  CHECK_FALSE(d.puzzle().getProblem(3).resultValid());
}

TEST_CASE("sliding document: an edited board takes its problems' starts and goals along",
          "[app][sliding]") {
  Document d(GridKind::Sliding);
  const Id b1 = SlidingEdits(d).addStartGoal({4, 2, 1}).value();
  const Id a = piece(d, 1, 1, {{0, 0, 0}});
  const Id c = piece(d, 1, 1, {{0, 0, 0}});
  const Id bar = piece(d, 2, 1, {{0, 0, 0}, {1, 0, 0}});
  const Id p = d.createProblem().value();
  REQUIRE(d.setResult(p, b1).has_value());
  REQUIRE(SlidingEdits(d).placeStamp(b1, a, 0, 0, 0, false, p).value());
  REQUIRE(SlidingEdits(d).placeStamp(b1, a, 3, 1, 0, true, p).value());
  REQUIRE(SlidingEdits(d).placeStamp(b1, c, 1, 1, 0, false, p).value());
  REQUIRE(SlidingEdits(d).placeStamp(b1, bar, 1, 0, 0, false, p).value());
  // a second problem on the board, with a layout of its own
  const Id q = d.duplicateProblem(p).value();
  REQUIRE(SlidingEdits(d).placeStamp(b1, a, 3, 0, 0, false, q).value());
  const unsigned int ia = index(d, a);
  const unsigned int ic = index(d, c);
  const unsigned int ibar = index(d, bar);
  const unsigned int none = static_cast<unsigned int>(-1);
  const auto at = [&d, b1](unsigned int problem, int x, int y, bool goal) {
    return sliding::stampAt(&d.puzzle().getShape(index(d, b1)),
                            &d.puzzle().getProblem(problem).slideMarks(), x, y, 0, goal);
  };
  REQUIRE(at(0, 1, 0, false) == ibar);
  REQUIRE(at(0, 2, 0, false) == ibar);
  REQUIRE(at(1, 3, 0, false) == ia);

  SECTION("a board that grows keeps every start and goal where it was") {
    roundTrip(d, [=](Document& x) { return x.resizeShape(b1, 6, 3, 1, false); });
    CHECK(d.lastChange().notice.empty());
    CHECK(at(0, 0, 0, false) == ia);
    CHECK(at(0, 3, 1, true) == ia);
    CHECK(at(0, 1, 1, false) == ic);
    CHECK(at(0, 1, 0, false) == ibar);
    CHECK(at(0, 2, 0, false) == ibar);
    CHECK(at(1, 3, 0, false) == ia);
    CHECK(at(1, 0, 0, false) == none);
    CHECK(d.puzzle().getProblem(0).getShapeMinimum(ibar) == 1);
  }

  SECTION("a board that shrinks loses the starts and goals of the cells that went") {
    std::string notice;
    roundTrip(d, [&notice, b1](Document& x) {
      Result<void> r = x.resizeShape(b1, 3, 2, 1, false);
      notice = x.lastChange().notice;
      return r;
    });
    // the last column went: a's goal in one problem, its start in the other
    CHECK(notice.find(sliding::shapeLabel(d.puzzle(), ia)) != std::string::npos);
    CHECK(notice.find(sliding::shapeLabel(d.puzzle(), ibar)) == std::string::npos);
    CHECK(at(0, 0, 0, false) == ia);
    CHECK_FALSE(d.puzzle().getProblem(0).slideMarks().any(true));
    CHECK(at(0, 1, 1, false) == ic);
    CHECK(at(0, 1, 0, false) == ibar);
    CHECK(at(0, 2, 0, false) == ibar);
    CHECK(at(1, 0, 0, false) == none);
    CHECK(at(1, 1, 1, false) == ic);
    CHECK_FALSE(d.puzzle().getProblem(1).slideMarks().any(true));
    CHECK_FALSE(sliding::hasStart(d.puzzle(), d.puzzle().getProblem(1), ia));
  }

  SECTION("a start with a cell made a wall goes whole; the others stay") {
    std::string notice;
    roundTrip(d, [&notice, b1](Document& x) {
      Result<unsigned int> r = x.editCells(b1, CellTool::Erase, 0, 0, {{2, 0, 0}});
      notice = x.lastChange().notice;
      return r;
    });
    CHECK(notice.find(sliding::shapeLabel(d.puzzle(), ibar)) != std::string::npos);
    for (const unsigned int problem : {0U, 1U}) {
      CHECK(at(problem, 1, 0, false) == none);
      CHECK(at(problem, 2, 0, false) == none);
      CHECK(at(problem, 1, 1, false) == ic);
      CHECK(at(problem, 3, 1, true) == ia);
    }
    CHECK(at(0, 0, 0, false) == ia);
    CHECK(at(1, 3, 0, false) == ia);
  }

  SECTION("a goal whose cell becomes a corridor goes, a start there stays") {
    roundTrip(d, [=](Document& x) {
      return x.editCells(b1, CellTool::Variable, 0, 0, {{3, 1, 0}, {1, 1, 0}});
    });
    CHECK(at(0, 3, 1, true) == none);
    CHECK(at(1, 3, 1, true) == none);
    CHECK(at(0, 1, 1, false) == ic);
    CHECK(at(0, 1, 0, false) == ibar);
  }

  SECTION("an edit beside the starts and goals removes none") {
    // a wall where nothing is, then floor again
    REQUIRE(SlidingEdits(d).clearStampAt(b1, 1, 1, 0, false, p).value());
    const SlideMarks first = d.puzzle().getProblem(0).slideMarks();
    const SlideMarks second = d.puzzle().getProblem(1).slideMarks();
    roundTrip(d, [=](Document& x) { return x.editCells(b1, CellTool::Erase, 0, 0, {{2, 1, 0}}); });
    CHECK(d.lastChange().notice.empty());
    CHECK(d.puzzle().getProblem(0).slideMarks() == first);
    CHECK(d.puzzle().getProblem(1).slideMarks() == second);
  }
}

TEST_CASE("sliding document: a problem given another board keeps what fits it",
          "[app][sliding]") {
  Document d(GridKind::Sliding);
  const Id b1 = SlidingEdits(d).addStartGoal({4, 2, 1}).value();
  const Id b2 = SlidingEdits(d).addStartGoal({3, 2, 1}).value();
  const Id a = piece(d, 1, 1, {{0, 0, 0}});
  const Id c = piece(d, 1, 1, {{0, 0, 0}});
  const Id p = d.createProblem().value();
  REQUIRE(d.setResult(p, b1).has_value());
  REQUIRE(SlidingEdits(d).placeStamp(b1, a, 0, 0, 0, false, p).value());
  REQUIRE(SlidingEdits(d).placeStamp(b1, a, 3, 1, 0, true, p).value());
  REQUIRE(SlidingEdits(d).placeStamp(b1, c, 1, 1, 0, false, p).value());
  // another problem already on the second board keeps its own
  const Id q = d.createProblem().value();
  REQUIRE(d.setResult(q, b2).has_value());
  REQUIRE(SlidingEdits(d).placeStamp(b2, c, 2, 0, 0, false, q).value());
  const SlideMarks other = d.puzzle().getProblem(1).slideMarks();

  std::string notice;
  roundTrip(d, [&notice, p, b2](Document& x) {
    Result<void> r = x.setResult(p, b2);
    notice = x.lastChange().notice;
    return r;
  });
  const Voxel& v = d.puzzle().getShape(index(d, b2));
  const SlideMarks& m = d.puzzle().getProblem(0).slideMarks();
  CHECK(sliding::stampAt(&v, &m, 0, 0, 0, false) == index(d, a));
  CHECK(sliding::stampAt(&v, &m, 1, 1, 0, false) == index(d, c));
  // the goal was on the column the new board does not have
  CHECK_FALSE(m.any(true));
  CHECK(notice.find(sliding::shapeLabel(d.puzzle(), index(d, a))) != std::string::npos);
  CHECK(d.puzzle().getProblem(1).slideMarks() == other);
}

TEST_CASE("sliding document: shapes may have layers, pieces keep plain names",
          "[app][sliding]") {
  Document d(GridKind::Sliding);
  const Id tray = SlidingEdits(d).addStartGoal({4, 3, 1}).value();
  const Id a = piece(d, 2, 1, {{0, 0, 0}, {1, 0, 0}});

  // the original locked Z (ToolTab_0::lockZ); here sliding shapes may have
  // layers, so the tool tab is the bricks'
  const std::vector<ShapeTaskInfo> set = taskSet(GridKind::Sliding);
  CHECK(set.size() == taskSet(GridKind::Bricks).size());
  CHECK(taskSet(GridKind::Bricks).size() == taskSet(GridKind::Stacking).size());

  // Z grows as X and Y do, alone or for all shapes
  CHECK(roundTrip(d, [=](Document& x) { return x.resizeShape(a, 2, 1, 2, false); }).has_value());
  CHECK(d.puzzle().getShape(index(d, a)).getZ() == 2);
  CHECK(roundTrip(d, [=](Document& x) { return x.resizeShape(tray, 5, 4, 3, true); }).has_value());
  CHECK(d.puzzle().getShape(index(d, tray)).getZ() == 3);
  CHECK(d.puzzle().getShape(index(d, a)).getZ() == 4);

  // a piece named "sg:…" would turn into a start/goal shape at the next sync
  refused(d, Errc::InvalidArgument, [=](Document& x) { return x.renameShape(a, "sg:2:x"); });
  refused(d, Errc::InvalidArgument, [=](Document& x) { return x.renameShape(a, "__sggoal:1"); });
  CHECK(roundTrip(d, [=](Document& x) { return x.renameShape(a, "a sg: piece"); }).has_value());
  // a start/goal shape's name is the user's part: anything goes there
  CHECK(roundTrip(d, [=](Document& x) { return x.renameShape(tray, "sg:odd"); }).has_value());
  CHECK(sliding::startGoalNumber(&d.puzzle().getShape(index(d, tray))) == 1);
  CHECK(sliding::startGoalUserName(&d.puzzle().getShape(index(d, tray))) == "sg:odd");

  // other grids are as they were
  Document b(GridKind::Bricks);
  const Id s = b.createShape(std::array<unsigned int, 3>{2, 2, 2}).value();
  CHECK(b.resizeShape(s, 2, 2, 3, false).has_value());
  CHECK(b.renameShape(s, "sg:1:").has_value());
}

TEST_CASE("sliding document: a piece moved past the 255th place loses its marks, not the puzzle",
          "[app][sliding]") {
  // a mark is a byte (the original's was a cell's color, six bits, and its
  // noteShapeSwap overran them when a stamped piece crossed into the 64th
  // place); here the marks come off at the 256th, with a notice, and the
  // puzzle stays whole
  Document d(GridKind::Sliding);
  const Id tray = board(d, {4, 3, 1});
  std::vector<Id> pieces;
  for (int k = 0; k < 256; k++) {
    pieces.push_back(piece(d, 1, 1, {{0, 0, 0}}));
  }
  // the 255th shape (mark 255) is the last that can be stamped
  const Id last = pieces[253];
  REQUIRE(index(d, last) == 254);
  REQUIRE(SlidingEdits(d).placeStamp(tray, last, 0, 0, 0, false).value());
  REQUIRE(SlidingEdits(d).placeStamp(tray, last, 2, 0, 0, true).value());
  refused(d, Errc::InvalidArgument, [=](Document& x) {
    return SlidingEdits(x).placeStamp(tray, pieces[254], 1, 0, 0, false);
  });
  const unsigned int it = index(d, tray);
  const auto cleared = [&] {
    const Voxel& t = d.puzzle().getShape(it);
    return stampOn(d, t, 0, 0, 0, false) == static_cast<unsigned int>(-1) &&
           stampOn(d, t, 2, 0, 0, true) == static_cast<unsigned int>(-1);
  };

  // moved up past the place: its start and goal go, the problem follows
  std::string notice;
  roundTrip(d, [&](Document& x) {
    const Result<void> r = x.moveShape(last, 255);
    notice = x.lastChange().notice;
    return r;
  });
  CHECK(index(d, last) == 255);
  CHECK(cleared());
  CHECK(notice ==
        "Only the first 255 shapes can have a start or goal: S255 moved past the 255th place and "
        "its start and goal were removed from B1.");
  CHECK_FALSE(sliding::shapeIsRequired(d.puzzle(), d.puzzle().getProblem(0), 255));

  // back in the 255th place and stamped again, another shape moved down
  // across it takes it past the place too
  REQUIRE(d.moveShape(last, 254).has_value());
  REQUIRE(SlidingEdits(d).placeStamp(tray, last, 0, 0, 0, false).value());
  roundTrip(d, [&](Document& x) {
    const Result<void> r = x.moveShape(pieces[255], 1);
    notice = x.lastChange().notice;
    return r;
  });
  CHECK(index(d, last) == 255);
  CHECK(cleared());
  CHECK(notice.starts_with("Only the first 255 shapes can have a start or goal: S255 moved"));
  // a move that crosses no stamped piece says nothing
  REQUIRE(d.moveShape(pieces[0], 5).has_value());
  CHECK(d.lastChange().notice.empty());
}

TEST_CASE("sliding document: Solve checks the start/goal shape and sets up the locks",
          "[app][sliding]") {
  Document d(GridKind::Sliding);
  const Id tray = board(d, {3, 1, 1});
  const Id a = piece(d, 1, 1, {{0, 0, 0}});
  REQUIRE(SlidingEdits(d).placeStamp(tray, a, 0, 0, 0, false).value());
  const Id p = d.problemIds()[0];
  SolveOptions o;
  o.disassemble = true;

  // a start without a goal: the original's message
  refused(d, Errc::InvalidArgument, [=](Document& x) { return x.solveStart(p, o); });
  REQUIRE(SlidingEdits(d).placeStamp(tray, a, 2, 0, 0, true).value());

  // the holes not set (an older file): set up by the solve, with the change
  // told; the pieces need no colors
  Puzzle q = d.puzzle();
  q.getProblem(0).setMaxHoles(9);
  Result<Document> e = Document::openBytes(io::writePuzzle(q));
  REQUIRE(e.has_value());
  const Id ep = e->problemIds()[0];
  const std::uint64_t rev = e->revision();
  REQUIRE(e->solveStart(ep, o).has_value());
  CHECK(e->revision() > rev);
  CHECK((e->lastChange().what & kChangeProblems) != 0);
  REQUIRE(e->solveWait(ep).has_value());
  (void)e->poll();
  CHECK(sliding::pieceColor(e->puzzle(), 1) == 0);
  REQUIRE(e->puzzle().getProblem(0).getNumberOfSavedSolutions() == 1);
  CHECK(e->puzzle().getProblem(0).getSavedSolution(0).getDisassembly()->getMoves() == 1);

  // a sliding puzzle has no take-apart to analyse (the original's message)
  const Result<unsigned int> an = d.analyseStart(p, AnalyseOptions{});
  REQUIRE_FALSE(an.has_value());
  CHECK(an.error().code == Errc::Unsupported);

  // its placements can be explored, as the solve makes them
  Result<AssemblyExplorer> ex = d.exploreAssembly(p, SolverType::Classic, MatrixOptions{});
  REQUIRE(ex.has_value());
  REQUIRE(ex->build(true, StopToken()).has_value());
  REQUIRE(ex->placementsSupported());
  CHECK(ex->placements(0).size() == 1);
}

// Cleanup item 15.4: what a sliding solve sets up as it starts is its own
// problem's maximum of holes, so a second problem's solve starts while the
// first runs (it was refused: "changes shapes another solve reads"), each
// in search folders of its own (decision 0035).
TEST_CASE("sliding document: two problems are solved at once", "[app][sliding][parallel]") {
  const ScratchDir scratch("two_sliding_solves");
  // a search with no solution, far too large to end while this runs
  Document d = test::openFixture("sliding/slide_swapped_fifteen.xmpuzzle");
  const Id p = d.problemIds()[0];
  const Id q = d.duplicateProblem(p).value();
  REQUIRE(d.puzzle().getProblem(0).getUid() != d.puzzle().getProblem(1).getUid());
  // the holes not set, as in a file of the original: both solves set theirs up
  SolveOptions o;
  o.disassemble = true;
  o.threads = 2;
  o.sliding.workDir = (scratch.path() / "sliding").string();
  REQUIRE(d.solveStart(p, o).has_value());
  const std::uint64_t rev = d.revision();
  const Result<void> second = d.solveStart(q, o);
  INFO((second ? std::string() : second.error().message));
  REQUIRE(second.has_value());
  // told as the second problem's change alone
  CHECK(d.revision() == rev + 1);
  CHECK(d.lastChange().what == (kChangeSolutions | kChangeProblems));
  CHECK(d.lastChange().problems == std::vector<Id>{q});
  CHECK(isActive(d.solveState(p)));
  CHECK(isActive(d.solveState(q)));
  // both search for a while, side by side, then stop where they are
  for (int i = 0; i < 60000 && (d.solveProgress(p).value().searched == 0 ||
                                d.solveProgress(q).value().searched == 0);
       i++) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  CHECK(d.solveProgress(p).value().searched > 0);
  CHECK(d.solveProgress(q).value().searched > 0);
  CHECK(isActive(d.solveState(p)));
  CHECK(isActive(d.solveState(q)));
  REQUIRE(d.solvePause(p).has_value());
  REQUIRE(d.solvePause(q).has_value());
  REQUIRE(d.solveWait(p).has_value());
  REQUIRE(d.solveWait(q).has_value());
  CHECK(d.solveState(p) == SolveState::Paused);
  CHECK(d.solveState(q) == SolveState::Paused);
  // each works in search folders of its own, under a lock of its own
  // (what a pause saved, when it saved anything, is not the other's)
  CHECK(sliding::solveLockPath(d.puzzle(), d.puzzle().getProblem(0), o.sliding.workDir) !=
        sliding::solveLockPath(d.puzzle(), d.puzzle().getProblem(1), o.sliding.workDir));
  const std::vector<std::string> mine = d.searchFolders(p, o.sliding.workDir, "").value();
  const std::vector<std::string> theirs = d.searchFolders(q, o.sliding.workDir, "").value();
  for (const std::string& f : mine) {
    CHECK(std::find(theirs.begin(), theirs.end(), f) == theirs.end());
  }
  REQUIRE(d.solveAbort(p).has_value());
  REQUIRE(d.solveAbort(q).has_value());
}

TEST_CASE("sliding document: opening a file keeps deeper shapes", "[app][sliding]") {
  // the original made them flat on load; here they keep their layers
  Puzzle p = test::openFixture("test_sliding_solver.xmpuzzle").puzzle();
  p.getShape(1).resize(2, 2, 3, 0);
  p.getShape(1).setState(0, 0, 2, Voxel::kFilled);
  Result<Document> d = Document::openBytes(io::writePuzzle(p));
  REQUIRE(d.has_value());
  CHECK(d->puzzle().getShape(1).getZ() == 3);
  CHECK(d->openNotice().empty());
  CHECK_FALSE(d->dirty());
}

TEST_CASE("sliding document: the boards stay on top, numbered by place",
          "[app][sliding]") {
  Document d(GridKind::Sliding);
  const Id b1 = SlidingEdits(d).addStartGoal({4, 3, 1}).value();
  const Id p1 = piece(d, 1, 1, {{0, 0, 0}});
  const Id b2 = SlidingEdits(d).addStartGoal({4, 3, 1}).value();
  const Id p2 = piece(d, 1, 1, {{0, 0, 0}});
  const Id b3 = roundTrip(d, [=](Document& x) { return x.duplicateShape(b1); }).value();
  // a new board goes below the boards, above the pieces
  CHECK(index(d, b1) == 0);
  CHECK(index(d, b2) == 1);
  CHECK(index(d, b3) == 2);
  CHECK(index(d, p1) == 3);
  CHECK(index(d, p2) == 4);
  // the labels: B and S by place among their kind
  CHECK(d.shapeLabelOf(index(d, b3)) == "B3");
  CHECK(d.shapeLabelOf(index(d, p1)) == "S1");
  CHECK(d.shapeLabelOf(index(d, p2)) == "S2");
  CHECK(Document(GridKind::Bricks).shapeLabelOf(0) == "S1");

  // a board deleted: the ones after it are numbered one lower; no problem comes or goes
  roundTrip(d, [=](Document& x) { return x.deleteShape(b1); });
  CHECK(sliding::startGoalNumber(&d.puzzle().getShape(index(d, b2))) == 1);
  CHECK(sliding::startGoalNumber(&d.puzzle().getShape(index(d, b3))) == 2);
  CHECK(d.puzzle().getNumberOfProblems() == 0);

  // a board moves among the boards only, a piece among the pieces
  refused(d, Errc::InvalidArgument, [=](Document& x) { return x.moveShape(b2, 2); });
  refused(d, Errc::InvalidArgument, [=](Document& x) { return x.moveShape(p1, 1); });
  roundTrip(d, [=](Document& x) { return x.moveShape(b3, 0); });
  CHECK(sliding::startGoalNumber(&d.puzzle().getShape(index(d, b3))) == 1);
  CHECK(sliding::startGoalNumber(&d.puzzle().getShape(index(d, b2))) == 2);

  // the name shown without one keeps none
  roundTrip(d, [=](Document& x) { return x.renameShape(b2, "Level two"); });
  CHECK(d.puzzle().getShape(index(d, b2)).getName() == "sg:2:Level two");
  roundTrip(d, [=](Document& x) { return x.renameShape(b2, "Board 2"); });
  CHECK(d.puzzle().getShape(index(d, b2)).getName() == "sg:2:");

  // a board is no piece of a problem, on a board or not yet
  const Id pb2 = d.createProblem().value();
  refused(d, Errc::InvalidArgument, [=](Document& x) { return x.addPiece(pb2, b3); });
  roundTrip(d, [=](Document& x) { return x.addOneOfEach(pb2); });
  CHECK(d.puzzle().getProblem(0).getShapeMaximum(index(d, b3)) == 0);
  CHECK(d.puzzle().getProblem(0).getShapeMaximum(index(d, p1)) == 1);
  roundTrip(d, [=](Document& x) { return x.setResult(pb2, b2); });
  CHECK(d.puzzle().getProblem(0).getShapeMaximum(index(d, b3)) == 0);
  CHECK(d.puzzle().getProblem(0).getShapeMaximum(index(d, b2)) == 0);
}

TEST_CASE("sliding document: copies of a piece have a start and a goal each", "[app][sliding]") {
  Document d(GridKind::Sliding);
  const Id tray = board(d, {4, 2, 1});
  const Id a = piece(d, 1, 1, {{0, 0, 0}});
  const Id p = d.problemIds()[0];
  REQUIRE(SlidingEdits(d).placeStamp(tray, a, 0, 0, 0, false).value());
  // one copy moves
  REQUIRE(SlidingEdits(d).placeStamp(tray, a, 1, 0, 0, false).value());
  CHECK(stampOn(d, d.puzzle().getShape(index(d, tray)), 0, 0, 0, false) ==
        static_cast<unsigned int>(-1));
  // with three, each click is one more copy's, until all three are placed
  roundTrip(d, [=](Document& x) { return x.setPieceCount(p, a, 3, 3); });
  REQUIRE(SlidingEdits(d).placeStamp(tray, a, 0, 0, 0, false).value());
  REQUIRE(SlidingEdits(d).placeStamp(tray, a, 2, 0, 0, false).value());
  refused(d, Errc::InvalidArgument,
          [=](Document& x) { return SlidingEdits(x).placeStamp(tray, a, 3, 0, 0, false); });
  // fewer copies than are placed is refused, more are fine
  refused(d, Errc::InvalidArgument, [=](Document& x) { return x.setPieceCount(p, a, 2, 2); });
  roundTrip(d, [=](Document& x) { return x.setPieceCount(p, a, 4, 4); });
  // a click on a copy takes it off, the right click the copy under it
  CHECK_FALSE(SlidingEdits(d).placeStamp(tray, a, 1, 0, 0, false).value());
  CHECK(SlidingEdits(d).clearStampAt(tray, 2, 0, 0, false).value());
  const Voxel& t = d.puzzle().getShape(index(d, tray));
  CHECK(stampOn(d, t, 0, 0, 0, false) == index(d, a));
  CHECK(stampOn(d, t, 1, 0, 0, false) == static_cast<unsigned int>(-1));
  CHECK(stampOn(d, t, 2, 0, 0, false) == static_cast<unsigned int>(-1));
  roundTrip(d, [=](Document& x) { return x.setPieceCount(p, a, 1, 1); });
}

TEST_CASE("sliding document: a piece taken out of the puzzle takes its starts and goals along",
          "[app][sliding]") {
  Document d(GridKind::Sliding);
  const Id tray = board(d, {4, 2, 1});
  const Id a = piece(d, 1, 1, {{0, 0, 0}});
  const Id b = piece(d, 1, 1, {{0, 0, 0}});
  const Id p = d.problemIds()[0];
  REQUIRE(SlidingEdits(d).placeStamp(tray, a, 0, 0, 0, false).value());
  REQUIRE(SlidingEdits(d).placeStamp(tray, a, 3, 1, 0, true).value());
  REQUIRE(SlidingEdits(d).placeStamp(tray, b, 1, 0, 0, false).value());
  // the board as it is now (a whole-puzzle step replaces the shapes)
  const auto at = [&](int x, int y, bool goal) {
    return stampOn(d, d.puzzle().getShape(index(d, tray)), x, y, 0, goal);
  };
  // one fewer of its only copy (the tile's −) and a count of 0 (Remove
  // from puzzle): the piece and its start and goal go, in one step; the
  // other pieces keep theirs
  roundTrip(d, [=](Document& x) { return x.removePiece(p, a); });
  CHECK(d.puzzle().getProblem(0).getShapeMaximum(index(d, a)) == 0);
  CHECK(at(0, 0, false) == static_cast<unsigned int>(-1));
  CHECK(at(3, 1, true) == static_cast<unsigned int>(-1));
  CHECK(at(1, 0, false) == index(d, b));
  roundTrip(d, [=](Document& x) { return x.setPieceCount(p, b, 0, 0); });
  // (the round trip ends with a redo, which tells what the step told: the
  // parts followed the marks, so everything is news, the shapes too:
  // cleanup item 15.3, the command's own bits went over them)
  CHECK((d.lastChange().what & kChangeShapes) != 0);
  CHECK((d.lastChange().what & kChangeSolutions) != 0);
  CHECK(d.puzzle().getProblem(0).getShapeMaximum(index(d, b)) == 0);
  CHECK(marks(d, tray) == "0/0 0/0 0/0 0/0 0/0 0/0 0/0 0/0 ");
  // undone: the piece is back with its start
  REQUIRE(d.undo().has_value());
  CHECK(d.puzzle().getProblem(0).getShapeMaximum(index(d, b)) == 1);
  CHECK(at(1, 0, false) == index(d, b));
}

TEST_CASE("sliding document: Puzzlecad export writes the board as a packing box, then the pieces",
          "[app][sliding]") {
  Document d(GridKind::Sliding);
  const Id tray = board(d, {3, 2, 1});
  // a wall in the tray's corner
  REQUIRE(d.editCells(tray, CellTool::Erase, 0, 0, {{2, 1, 0}}).has_value());
  const Id a = piece(d, 2, 1, {{0, 0, 0}, {1, 0, 0}});
  const Id p = d.problemIds().front();
  REQUIRE(d.setPieceCount(p, a, 2, 2).has_value());
  // the file after its settings
  const auto body = [&d](std::optional<Id> problem, const io::PuzzlecadOptions& o) {
    const Result<std::string> text = d.exportPuzzlecad(problem, "slide.xmpuzzle", o);
    REQUIRE(text.has_value());
    const std::string_view settings = "$thatch_thickness = 4;\n\n";
    return text->substr(text->find(settings) + settings.size());
  };
  const std::string plateEnd =
      "], $burr_scale = [16, 16, 5.6], $unit_beveled = false, $burr_bevel = 1.0);\n"
      "// unit_beveled = false to remove the groove lines on each voxel\n"
      "// burr_bevel = 1 to increase how rounded the edges of the pieces are\n";
  const std::string boxEnd =
      "], $burr_scale = [16, 16, 5.6], $box_wall_thickness = [8, 8, 4]\n"
      ");\n"
      "// burr_scale = [16, 16, 5.6] will give 16mm wide pieces with 5.6mm thickness\n"
      "// box_wall_thickness = [8, 8, 4] will give 8mm thick walls and 4mm thick base and top\n"
      "// Try adding {label_text=Testing Label,label_orient=z+x+,label_scale=0.5,"
      "label_hoffset=-0.5,label_voffset=-0.5} after an 'x' to put the label at that spot\n"
      "\n";

  // the sliding settings: units beveled, no inset
  const std::string text = d.exportPuzzlecad(p, "slide.xmpuzzle").value();
  CHECK(text.contains("$unit_beveled = true;\n"));
  CHECK(text.contains("\n//$burr_inset = 0.05;\n"));
  CHECK(text.contains("// Use burr_scale = 15.7 to match live cubes\n"));

  // the start/goal shape is never a piece; without a tray, the pieces alone, shown
  for (const std::optional<Id> problem : {std::optional<Id>(p), std::optional<Id>()}) {
    CHECK(body(problem, {}) == "burr_plate([\n    [ \"xx\" ],\n" + plateEnd);
  }
  // the problem's copies
  CHECK(body(p, {.copies = true}) ==
        "burr_plate([\n    [ \"xx\" ],\n    [ \"xx\" ],\n" + plateEnd);
  // with a lip: the tray grown by a cell each side, a floor and a wall
  // layer of the ring and the tray's wall, in the packing box; the pieces
  // after it, not shown
  const std::string lipped = "packing_box([\n"
                             "    \"xxxxx|xxxxx|xxxxx|xxxxx\",\n"
                             "    \"xxxxx|x...x|x..xx|xxxxx\",\n" +
                             boxEnd + "*burr_plate([\n    [ \"xx\" ],\n" + plateEnd;
  for (const std::optional<Id> problem : {std::optional<Id>(p), std::optional<Id>()}) {
    CHECK(body(problem, {.tray = true, .lip = 1}) == lipped);
  }
  // a higher lip, and the tray's walls as high
  CHECK(body(p, {.tray = true, .lip = 2}) ==
        "packing_box([\n"
        "    \"xxxxx|xxxxx|xxxxx|xxxxx\",\n"
        "    \"xxxxx|x...x|x..xx|xxxxx\",\n"
        "    \"xxxxx|x...x|x..xx|xxxxx\",\n" +
            boxEnd + "*burr_plate([\n    [ \"xx\" ],\n" + plateEnd);
  // no lip: the tray's box, its wall one cell high
  CHECK(body(p, {.tray = true}) == "packing_box([\n"
                                   "    \"xxx|xxx\",\n"
                                   "    \"...|..x\",\n" +
                                       boxEnd + "*burr_plate([\n    [ \"xx\" ],\n" + plateEnd);
  // a second board: its box not shown, as the boxes would overlap
  board(d, {2, 2, 1});
  const std::string two = body(std::nullopt, {.tray = true, .lip = 1});
  CHECK(two.starts_with("packing_box([\n"));
  CHECK(two.contains(boxEnd + "*packing_box([\n"));
  CHECK(two.ends_with("*burr_plate([\n    [ \"xx\" ],\n" + plateEnd));
}

TEST_CASE("sliding document: Puzzlecad copies are limited", "[app][sliding]") {
  Document d(GridKind::Sliding);
  board(d, {3, 2, 1});
  const Id a = piece(d, 1, 1, {{0, 0, 0}});
  const Id p = d.problemIds().front();
  REQUIRE(d.setPieceCount(p, a, 1, 5000).has_value());
  const Result<std::string> r = d.exportPuzzlecad(p, "", {.copies = true});
  REQUIRE_FALSE(r.has_value());
  CHECK(r.error().code == Errc::InvalidArgument);
  CHECK(d.exportPuzzlecad(p, "").has_value());
}
