// SPDX-License-Identifier: GPL-3.0-or-later
// The other tilts of a tilted tray (decision 0056, stage H of
// docs/PLAN_FINISHED/TILTED-SQUARE-DEEP-CHECKS.md): the form that makes the
// boards' assemblies one list, the job, and what the document does with it.

#include "shapelogic/app/document.h"
#include "shapelogic/app/tilt_fit.h"
#include "shapelogic/app/tray_edits.h"
#include "shapelogic/base/solve_state.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/model/assembly.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/tilt_result.h"
#include "shapelogic/model/tilted_tray.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace sl;
using namespace sl::app;

namespace {

const char* const kTriplePlayFile = "tests/data/puzzles/tilted/TriplePlay.xmpuzzle";

tilted::Tray trayOf(unsigned int size, unsigned int over, unsigned int down,
                    double allowance = 0.0) {
  tilted::Tray t;
  t.width = size;
  t.height = size;
  t.over = over;
  t.down = down;
  t.allowance = allowance;
  return t;
}

/// A new piece with the cells of a 4 by 4 picture (rows from y = 0), drawn
/// at the first place of the board where they are all whole cells.
Id drawPiece(Document& d, const std::string& art) {
  std::vector<std::array<int, 2>> cells;
  for (int k = 0; k < 16; k++) {
    if (art[static_cast<std::size_t>(k)] == '#') {
      cells.push_back({k % 4, k / 4});
    }
  }
  const tilted::Layout lay = tilted::layout(*d.puzzle().tray());
  const Id id = d.createShape().value();
  for (int oy = -3; oy < static_cast<int>(lay.sizeY); oy++) {
    for (int ox = -3; ox < static_cast<int>(lay.sizeX); ox++) {
      bool ok = true;
      std::vector<CellEdit> edit;
      for (const std::array<int, 2>& c : cells) {
        const int x = ox + c[0];
        const int y = oy + c[1];
        ok = ok && x >= 0 && y >= 0 && x < static_cast<int>(lay.sizeX) &&
             y < static_cast<int>(lay.sizeY) &&
             lay.at(static_cast<unsigned int>(x), static_cast<unsigned int>(y)) ==
                 tilted::Cell::Whole;
        edit.push_back({x, y, 0});
      }
      if (ok) {
        REQUIRE(d.editCells(id, CellTool::Fixed, 0, 0, edit).value() == cells.size());
        return id;
      }
    }
  }
  FAIL("the piece fits nowhere on the board");
  return id;
}

/// A document on `tray` whose problem has `counts[k]` of each of `pieces`.
Document withPieces(const tilted::Tray& tray, const std::vector<std::string>& pieces,
                    const std::vector<unsigned int>& counts = {}) {
  Document d = Document::newTilted(tray).value();
  const Id problem = d.problemIds()[0];
  for (std::size_t k = 0; k < pieces.size(); k++) {
    const unsigned int n = k < counts.size() ? counts[k] : 1;
    REQUIRE(d.setPieceCount(problem, drawPiece(d, pieces[k]), n, n).has_value());
  }
  return d;
}

/// Stores the problem's Also try other tilts, as the Solver does.
void storeOtherTilts(Document& d, Id problem, bool on) {
  REQUIRE(d.setSolverOptions(problem, {{"otherTilts", on ? "1" : "0"}}).has_value());
}

/// Solves a problem to its end; its state then.
SolveState solveToEnd(Document& d, Id problem, const SolveOptions& o) {
  REQUIRE(d.solveStart(problem, o).has_value());
  REQUIRE(d.solveWait(problem).has_value());
  return d.solveState(problem);
}

/// Waits until the try of the problem's other tilts is over and taken in;
/// how it ended.
TiltFitProgress tiltsEnd(Document& d, Id problem) {
  while (TrayEdits(d).tryingTilts(problem)) {
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    d.poll();
  }
  return TrayEdits(d).tiltsProgress(problem).value();
}

// ---- the arrangement of an assembly, written apart from AssemblyForms ----------------

/// A piece where an assembly puts it: its part and its cells (x, y, the
/// cell's value), in order.
using PieceCells = std::pair<unsigned int, std::vector<std::array<int, 3>>>;
/// An assembly's pieces, in order.
using Arrangement = std::vector<PieceCells>;

Arrangement arrangementOf(const Puzzle& puzzle, const Problem& problem, const Assembly& a) {
  Arrangement out;
  for (unsigned int i = 0; i < a.placementCount(); i++) {
    if (!a.isPlaced(i)) {
      continue;
    }
    const unsigned int part = problem.getPartIdToPieceId(i);
    const std::unique_ptr<Voxel> v = problem.partShape(puzzle, part).clone();
    REQUIRE(v->transform(a.getTransformation(i)));
    PieceCells piece{part, {}};
    for (unsigned int z = 0; z < v->getZ(); z++) {
      for (unsigned int y = 0; y < v->getY(); y++) {
        for (unsigned int x = 0; x < v->getX(); x++) {
          if (!v->isEmpty(x, y, z)) {
            piece.second.push_back({static_cast<int>(x) + a.getX(i) - v->getHx(),
                                    static_cast<int>(y) + a.getY(i) - v->getHy(),
                                    static_cast<int>(v->get(x, y, z))});
          }
        }
      }
    }
    out.push_back(std::move(piece));
  }
  return out;
}

/// The eight ways a square lies on itself, as matrices (a b; c d): the four
/// quarter turns, then the four mirror images.
constexpr int kWays[8][4] = {{1, 0, 0, 1},  {0, -1, 1, 0}, {-1, 0, 0, -1}, {0, 1, -1, 0},
                             {-1, 0, 0, 1}, {0, 1, 1, 0},  {1, 0, 0, -1},  {0, -1, -1, 0}};

/// `a` laid way `way`, its least x and y moved to 0, its cells and pieces in order.
Arrangement laid(const Arrangement& a, unsigned int way) {
  Arrangement out = a;
  int minX = std::numeric_limits<int>::max();
  int minY = std::numeric_limits<int>::max();
  for (PieceCells& piece : out) {
    for (std::array<int, 3>& c : piece.second) {
      const int x = (kWays[way][0] * c[0]) + (kWays[way][1] * c[1]);
      const int y = (kWays[way][2] * c[0]) + (kWays[way][3] * c[1]);
      c[0] = x;
      c[1] = y;
      minX = std::min(minX, x);
      minY = std::min(minY, y);
    }
  }
  for (PieceCells& piece : out) {
    for (std::array<int, 3>& c : piece.second) {
      c[0] -= minX;
      c[1] -= minY;
    }
    std::sort(piece.second.begin(), piece.second.end());
  }
  std::sort(out.begin(), out.end());
  return out;
}

/// True when `a` is `b` moved by whole cells and turned by quarter turns,
/// or with `mirrored` also mirrored.
bool sameArrangement(const Arrangement& a, const Arrangement& b, bool mirrored) {
  const Arrangement there = laid(b, 0);
  for (unsigned int way = 0; way < (mirrored ? 8U : 4U); way++) {
    if (laid(a, way) == there) {
      return true;
    }
  }
  return false;
}

/// The arrangements of a list, each once: the first of those that are the
/// same.
std::vector<Arrangement> eachOnce(const std::vector<Arrangement>& all, bool mirrored) {
  std::vector<Arrangement> out;
  std::vector<Arrangement> flat;  // laid(out[k], 0)
  for (const Arrangement& a : all) {
    std::vector<Arrangement> ways;
    for (unsigned int way = 0; way < (mirrored ? 8U : 4U); way++) {
      ways.push_back(laid(a, way));
    }
    const bool known = std::any_of(flat.begin(), flat.end(), [&](const Arrangement& b) {
      return std::find(ways.begin(), ways.end(), b) != ways.end();
    });
    if (!known) {
      out.push_back(a);
      flat.push_back(ways[0]);
    }
  }
  return out;
}

/// The cells an arrangement covers lie on whole cells of `lay`, no two on one.
bool liesOnBoard(const Arrangement& a, const tilted::Layout& lay) {
  std::vector<std::uint8_t> taken(lay.cells.size(), 0);
  for (const PieceCells& piece : a) {
    for (const std::array<int, 3>& c : piece.second) {
      if (c[0] < 0 || c[1] < 0 || c[0] >= static_cast<int>(lay.sizeX) ||
          c[1] >= static_cast<int>(lay.sizeY)) {
        return false;
      }
      const std::size_t at = (static_cast<std::size_t>(c[1]) * lay.sizeX) +
                             static_cast<std::size_t>(c[0]);
      if (lay.cells[at] != tilted::Cell::Whole || taken[at] != 0) {
        return false;
      }
      taken[at] = 1;
    }
  }
  return true;
}

/// Every assembly of problem `k` of the puzzle saved as `bytes` at tilt
/// `slope` of `tray`, over every board the tray gives there, each solved by
/// a document of its own set to that board: the arrangements, not yet each
/// once. `boardsTaking` counts the boards with an assembly.
std::vector<Arrangement> solvedOverEveryBoard(const std::string& bytes, const tilted::Tray& tray,
                                              TiltSlope slope, unsigned int k, bool flip,
                                              unsigned int& boardsTaking) {
  tilted::Tray at = tray;
  at.down = slope.down;
  at.over = slope.over;
  std::vector<Arrangement> out;
  for (const tilted::Placed& board : tilted::placements(at).boards) {
    Document r = Document::openBytes(bytes).value();
    tilted::Tray here = at;
    here.placement = tilted::Tray::Placement::Custom;
    here.shiftX = board.shiftX;
    here.shiftY = board.shiftY;
    REQUIRE(TrayEdits(r).setTray(here).has_value());
    const Id problem = r.problemIds()[k];
    SolveOptions o;
    o.flipPieces = flip;
    o.solutionLimit = 0;
    // a board a piece fits nowhere on ends in an error: no assembly
    if (solveToEnd(r, problem, o) != SolveState::Finished) {
      continue;
    }
    const Problem& pr = r.puzzle().getProblem(k);
    REQUIRE(pr.getNumberOfSavedSolutions() == pr.getNumAssemblies());
    for (unsigned int i = 0; i < pr.getNumberOfSavedSolutions(); i++) {
      out.push_back(arrangementOf(r.puzzle(), pr, pr.getSavedSolution(i).getAssembly()));
    }
    boardsTaking += pr.getNumberOfSavedSolutions() > 0 ? 1 : 0;
  }
  return out;
}

/// What the boards of a tilt held, solved one by one.
struct OwnSolves {
  unsigned int boardsTaking = 0;  ///< the boards with an assembly
  std::size_t all = 0;            ///< their assemblies together
  std::size_t once = 0;           ///< the arrangements among them
};

/// Checks tilt result `r` of `d`'s problem `k`, found with every assembly
/// kept, against the problem solved on every board of that tilt (the puzzle
/// saved as `bytes`, its tray `tray` but for the slope): the count is the
/// arrangements among the boards' assemblies, each of them is kept once,
/// and each kept assembly lies on the board at its shift.
OwnSolves checkAgainstOwnSolves(const Document& d, unsigned int k, const std::string& bytes,
                                const tilted::Tray& tray, bool flip, const TiltResult& r) {
  OwnSolves own;
  const std::vector<Arrangement> all =
      solvedOverEveryBoard(bytes, tray, r.slope, k, flip, own.boardsTaking);
  const std::vector<Arrangement> once = eachOnce(all, flip);
  own.all = all.size();
  own.once = once.size();
  CHECK(r.assemblies == once.size());
  CHECK(r.kept.size() == r.assemblies);
  const Problem& pr = d.puzzle().getProblem(k);
  std::vector<unsigned int> hits(once.size(), 0);
  for (std::size_t n = 0; n < r.kept.size(); n++) {
    const TiltAssembly& kept = r.kept[n];
    CHECK(kept.number == n);
    const Arrangement a = arrangementOf(d.puzzle(), pr, kept.assembly);
    for (std::size_t c = 0; c < once.size(); c++) {
      hits[c] += sameArrangement(a, once[c], flip) ? 1 : 0;
    }
    tilted::Tray board = tray;
    board.down = r.slope.down;
    board.over = r.slope.over;
    board.placement = tilted::Tray::Placement::Custom;
    board.shiftX = kept.shiftX;
    board.shiftY = kept.shiftY;
    CHECK(liesOnBoard(a, tilted::layout(board)));
  }
  CHECK(std::all_of(hits.begin(), hits.end(), [](unsigned int h) { return h == 1; }));
  return own;
}

}  // namespace

// ---- the form ---------------------------------------------------------------------------

TEST_CASE("other tilts: the tilts tried are the seven without the tray's own",
          "[app][tilted][tilts]") {
  CHECK(kOtherTilts.size() == 7);
  for (const TiltSlope slope : kOtherTilts) {
    CHECK(isOtherTilt(slope));
  }
  CHECK_FALSE(isOtherTilt(TiltSlope{0, 2}));
  CHECK_FALSE(isOtherTilt(TiltSlope{1, 7}));
  CHECK_FALSE(isOtherTilt(TiltSlope{2, 3}));
  CHECK_FALSE(isOtherTilt(TiltSlope{1, 0}));

  const std::vector<TiltSlope> of13 = otherTiltsOf(trayOf(6, 3, 1));
  CHECK(of13 == std::vector<TiltSlope>{{0, 1}, {1, 1}, {1, 2}, {1, 4}, {1, 5}, {1, 6}});
  const std::vector<TiltSlope> ofStraight = otherTiltsOf(trayOf(6, 1, 0));
  CHECK(ofStraight == std::vector<TiltSlope>{{1, 1}, {1, 2}, {1, 3}, {1, 4}, {1, 5}, {1, 6}});
  // a tray at a tilt outside the seven has all seven tried
  CHECK(otherTiltsOf(trayOf(6, 3, 2)).size() == 7);
}

TEST_CASE("other tilts: the form of an assembly against one written apart",
          "[app][tilted][tilts]") {
  // An L of four cells (no symmetry) and two dominoes of one part on a
  // straight tray of 5 by 3 with one square walled, so that the board has
  // no symmetry and the solve leaves every turned and mirrored assembly
  // in: among them the same arrangement moved, turned and mirrored.
  tilted::Tray tray = trayOf(5, 1, 0);
  tray.height = 3;
  Document d = withPieces(tray, {"#___###_________", "##______________"}, {1, 2});
  REQUIRE(TrayEdits(d).setTrayWalls({{1, 0}}, true).value() == 1);
  const Id problem = d.problemIds()[0];
  SolveOptions o;
  o.flipPieces = true;
  o.solutionLimit = 0;
  REQUIRE(solveToEnd(d, problem, o) == SolveState::Finished);
  const Problem& pr = d.puzzle().getProblem(0);
  const unsigned int count = pr.getNumberOfSavedSolutions();
  REQUIRE(count == pr.getNumAssemblies());
  REQUIRE(count >= 100);

  // each assembly's arrangement laid the eight ways
  std::vector<std::array<Arrangement, 8>> apart;
  for (unsigned int i = 0; i < count; i++) {
    const Arrangement a = arrangementOf(d.puzzle(), pr, pr.getSavedSolution(i).getAssembly());
    std::array<Arrangement, 8> ways;
    for (unsigned int way = 0; way < 8; way++) {
      ways[way] = laid(a, way);
    }
    // the function the other cases use says the same of itself
    CHECK(sameArrangement(a, a, false));
    apart.push_back(std::move(ways));
  }
  std::array<std::size_t, 2> classes{};
  for (const bool mirrored : {false, true}) {
    INFO("mirrored " << mirrored);
    AssemblyForms forms(d.puzzle(), pr, mirrored);
    std::vector<std::string> form;
    for (unsigned int i = 0; i < count; i++) {
      const Assembly& a = pr.getSavedSolution(i).getAssembly();
      form.push_back(forms.form(a));
      // the same assembly gives the same form again
      CHECK(forms.form(a) == form.back());
    }
    std::size_t same = 0;
    std::size_t wrong = 0;
    for (std::size_t i = 0; i < count; i++) {
      for (std::size_t j = i + 1; j < count; j++) {
        bool alike = false;
        for (unsigned int way = 0; way < (mirrored ? 8U : 4U); way++) {
          alike = alike || apart[i][way] == apart[j][0];
        }
        same += alike ? 1 : 0;
        wrong += alike != (form[i] == form[j]) ? 1 : 0;
      }
    }
    CHECK(wrong == 0);
    // both answers were asked for: many pairs that are one arrangement,
    // and far more that are not
    CHECK(same >= 50);
    CHECK(same < count * (count - 1) / 8);
    std::sort(form.begin(), form.end());
    classes[mirrored ? 1 : 0] =
        static_cast<std::size_t>(std::unique(form.begin(), form.end()) - form.begin());
  }
  // more are alike when the pieces may be turned over
  CHECK(classes[1] < classes[0]);
  CHECK(classes[0] < count);

  // an assembly moved by whole cells has the form it had; its dominoes
  // (pieces 1 and 2) changed places too
  AssemblyForms plain(d.puzzle(), pr, false);
  AssemblyForms turnedOver(d.puzzle(), pr, true);
  const Assembly& first = pr.getSavedSolution(0).getAssembly();
  REQUIRE(first.placementCount() == 3);
  Assembly moved(first.getGridType());
  for (unsigned int i = 0; i < first.placementCount(); i++) {
    const unsigned int from = i == 1 ? 2 : i == 2 ? 1 : i;
    moved.addPlacement(first.getTransformation(from), first.getX(from) + 7, first.getY(from) - 3,
                       first.getZ(from));
  }
  CHECK(moved != first);
  CHECK(plain.form(moved) == plain.form(first));
  CHECK(turnedOver.form(moved) == turnedOver.form(first));
  // one piece moved alone is another arrangement
  Assembly apartBy(first.getGridType());
  for (unsigned int i = 0; i < first.placementCount(); i++) {
    apartBy.addPlacement(first.getTransformation(i), first.getX(i) + (i == 0 ? 9 : 0),
                         first.getY(i), first.getZ(i));
  }
  CHECK(plain.form(apartBy) != plain.form(first));
  CHECK(turnedOver.form(apartBy) != turnedOver.form(first));
}

// ---- Triple Play ------------------------------------------------------------------------

TEST_CASE("other tilts: Triple Play fits at 1 down 3 over only",
          "[app][document][tilted][tilts][parallel]") {
  // its solve ends finished, and the document tries the other tilts by
  // itself: every one finished with no assembly, every board tried
  Document d = Document::open(kTriplePlayFile).value();
  const Id problem = d.problemIds()[0];
  SolveOptions o;
  o.threads = 2;
  REQUIRE(solveToEnd(d, problem, o) == SolveState::Finished);
  CHECK_FALSE(TrayEdits(d).tryingTilts(problem));
  CHECK_FALSE(d.solving());
  const std::uint64_t revision = d.revision();
  REQUIRE(d.poll());  // the solve is taken in, and the other tilts begin
  CHECK(d.revision() == revision + 1);
  CHECK(TrayEdits(d).tryingTilts(problem));
  // while it lasts the document is frozen, and the problem is taken
  CHECK(d.solving());
  CHECK(TrayEdits(d).setTray(trayOf(6, 3, 1)).error().code == Errc::InvalidState);
  CHECK(d.solveStart(problem, o).error().code == Errc::InvalidState);
  CHECK(TrayEdits(d).tiltsStart(problem, o).error().code == Errc::InvalidState);
  CHECK(TrayEdits(d).fitPlacementsStart(problem, o).error().code == Errc::InvalidState);
  CHECK(d.undo().error().code == Errc::InvalidState);

  const TiltFitProgress end = tiltsEnd(d, problem);
  CHECK_FALSE(end.active);
  CHECK_FALSE(end.stopped);
  CHECK_FALSE(end.failure.has_value());
  CHECK_FALSE(d.solving());
  CHECK(d.revision() > revision + 1);
  CHECK((d.lastChange().what & kChangeSolutions) != 0);
  CHECK(d.lastChange().problems == std::vector<Id>{problem});
  CHECK(d.dirty());

  const Problem& pr = d.puzzle().getProblem(0);
  CHECK(pr.getNumAssemblies() == 1);
  const std::vector<TiltSlope> tried = otherTiltsOf(*d.puzzle().tray());
  REQUIRE(tried.size() == 6);
  REQUIRE(pr.otherTilts().size() == 6);
  REQUIRE(end.tilts.size() == 6);
  CHECK(end.done == 6);
  for (std::size_t k = 0; k < 6; k++) {
    INFO("tilt " << tried[k].down << " down " << tried[k].over << " over");
    const TiltResult& r = pr.otherTilts()[k];
    CHECK(r.slope == tried[k]);
    CHECK(r.finished);
    CHECK_FALSE(r.atLeast);
    CHECK(r.assemblies == 0);
    CHECK(r.kept.empty());
    // every board there is at that tilt
    tilted::Tray at = *d.puzzle().tray();
    at.down = tried[k].down;
    at.over = tried[k].over;
    CHECK(r.boards == tilted::placements(at).boards.size());
    CHECK(r.boards >= 1);
    CHECK(r.tried == r.boards);
    CHECK(end.tilts[k] == TiltProgress{tried[k], TiltState::Finished, r.boards, r.tried, 0, false});
  }
  // the other tilts go with the run in the history: undone, the problem is
  // as it was before the solve; redone, it has them again
  REQUIRE(d.undo().has_value());
  CHECK(d.puzzle().getProblem(0).otherTilts().empty());
  REQUIRE(d.redo().has_value());
  CHECK(d.puzzle().getProblem(0).otherTilts().size() == 6);
  CHECK(d.puzzle().getProblem(0).getNumAssemblies() == 1);
}

TEST_CASE("other tilts: Triple Play set to 1 down 2 over finds its assemblies at 1 down 3 over",
          "[app][document][tilted][tilts][parallel]") {
  const std::string bytes = Document::open(kTriplePlayFile).value().saveBytes().value();
  // problem 0 lets the pieces be turned over; problem 1 ("One face up")
  // does not, and has the one mix of drawn and mirrored pieces that goes
  for (const unsigned int k : {0U, 1U}) {
    const bool flip = k == 0;
    INFO("problem " << k << ", flip " << flip);
    Document d = Document::openBytes(bytes).value();
    tilted::Tray tray = *d.puzzle().tray();
    REQUIRE(tray.over == 3);
    tray.over = 2;
    tray.placement = tilted::Tray::Placement::Best;
    REQUIRE(TrayEdits(d).setTray(tray).has_value());
    tray = *d.puzzle().tray();
    const Id problem = d.problemIds()[k];
    SolveOptions o;
    o.flipPieces = flip;
    o.solutionLimit = 0;  // every assembly kept, of the other tilts too
    // no assembly at 1 down 2 over
    REQUIRE(solveToEnd(d, problem, o) == SolveState::Finished);
    CHECK(d.puzzle().getProblem(k).getNumAssemblies() == 0);
    REQUIRE(d.poll());
    REQUIRE(TrayEdits(d).tryingTilts(problem));
    const TiltFitProgress end = tiltsEnd(d, problem);
    REQUIRE_FALSE(end.failure.has_value());
    CHECK_FALSE(end.stopped);

    const Problem& pr = d.puzzle().getProblem(k);
    REQUIRE(pr.otherTilts().size() == 6);
    for (const TiltResult& r : pr.otherTilts()) {
      INFO("tilt " << r.slope.down << " down " << r.slope.over << " over");
      CHECK(r.finished);
      CHECK_FALSE(r.atLeast);
      CHECK(r.tried == r.boards);
      // its own solve over every placement, the same arrangement once
      const OwnSolves own = checkAgainstOwnSolves(d, k, bytes, tray, flip, r);
      if (r.slope == TiltSlope{1, 3}) {
        // The pieces fit there, on one board of the six, in one
        // arrangement. With one face up the board's own solve lists it
        // twice, the second the first turned half around: the tilt has it
        // once.
        CHECK(r.boards == 6);
        CHECK(r.assemblies == 1);
        CHECK(own.boardsTaking == 1);
        CHECK(own.all == (flip ? 1U : 2U));
      } else {
        CHECK(r.assemblies == 0);
        CHECK(own.all == 0);
      }
    }
  }
}

// ---- one list a tilt --------------------------------------------------------------------

TEST_CASE("other tilts: an arrangement that fits on several boards is counted once",
          "[app][document][tilted][tilts][parallel]") {
  // One piece: wherever it lies and however it is turned, it is one
  // arrangement. Every tilt that takes it has one assembly, though its
  // boards together hold many.
  Document d = withPieces(trayOf(6, 2, 1), {"#___###_________"});
  const Id problem = d.problemIds()[0];
  storeOtherTilts(d, problem, false);
  SolveOptions o;
  o.solutionLimit = 0;
  REQUIRE(TrayEdits(d).tiltsStart(problem, o).value() == 6);
  const TiltFitProgress end = tiltsEnd(d, problem);
  REQUIRE_FALSE(end.failure.has_value());
  const Problem& pr = d.puzzle().getProblem(0);
  REQUIRE(pr.otherTilts().size() == 6);
  unsigned int several = 0;
  for (const TiltResult& r : pr.otherTilts()) {
    INFO("tilt " << r.slope.down << " down " << r.slope.over << " over");
    CHECK(r.finished);
    CHECK(r.tried == r.boards);
    CHECK(r.assemblies == 1);
    REQUIRE(r.kept.size() == 1);
    CHECK(r.kept[0].number == 0);
    several += r.boards >= 2 ? 1 : 0;
    // the first board is the best placement's, and the piece lies on it
    tilted::Tray at = *d.puzzle().tray();
    at.down = r.slope.down;
    at.over = r.slope.over;
    const tilted::Placed best = tilted::placements(at).boards.front();
    CHECK(r.kept[0].shiftX == best.shiftX);
    CHECK(r.kept[0].shiftY == best.shiftY);
    at.placement = tilted::Tray::Placement::Custom;
    at.shiftX = best.shiftX;
    at.shiftY = best.shiftY;
    CHECK(liesOnBoard(arrangementOf(d.puzzle(), pr, r.kept[0].assembly), tilted::layout(at)));
  }
  CHECK(several >= 3);
}

TEST_CASE("other tilts: a tilt's list is the arrangements of its boards, each once",
          "[app][document][tilted][tilts][parallel][slow]") {
  // Two pieces, an L and a domino, lie against one another in many ways,
  // and most of those fit on several boards of a tilt: each tilt's list
  // against the boards solved one by one, the pieces turned over or not.
  SolveOptions o;
  o.solutionLimit = 0;
  Document two = withPieces(trayOf(5, 2, 1), {"#___###_________", "##______________"});
  const Id twoProblem = two.problemIds()[0];
  storeOtherTilts(two, twoProblem, false);
  const std::string bytes = two.saveBytes().value();
  const tilted::Tray tray = *two.puzzle().tray();
  for (const bool flip : {true, false}) {
    INFO("flip " << flip);
    o.flipPieces = flip;
    REQUIRE(TrayEdits(two).tiltsStart(twoProblem, o).value() == 6);
    REQUIRE_FALSE(tiltsEnd(two, twoProblem).failure.has_value());
    REQUIRE(two.puzzle().getProblem(0).otherTilts().size() == 6);
    unsigned int shorter = 0;
    for (const TiltResult& r : two.puzzle().getProblem(0).otherTilts()) {
      INFO("tilt " << r.slope.down << " down " << r.slope.over << " over");
      CHECK(r.finished);
      CHECK_FALSE(r.atLeast);
      CHECK(r.tried == r.boards);
      const OwnSolves own = checkAgainstOwnSolves(two, 0, bytes, tray, flip, r);
      CHECK(own.once >= 10);
      if (r.slope == TiltSlope{0, 1}) {
        // the straight tray has one board, and the solve on it finds each
        // arrangement in every way it lies there: 84 are left
        CHECK(r.boards == 1);
        CHECK(own.all > 4 * own.once);
        CHECK(r.assemblies == 84);
      }
      shorter += own.boardsTaking >= 2 && own.once < own.all ? 1 : 0;
    }
    // the boards of most tilts hold the same arrangements over and over
    CHECK(shorter >= 4);
  }
}

TEST_CASE("other tilts: the limit on the assemblies compared, and those kept to show",
          "[app][document][tilted][tilts][parallel][slow]") {
  // an L and a domino lie against one another, and apart, in many ways
  Document d = withPieces(trayOf(6, 2, 1), {"#___###_________", "##______________"});
  const Id problem = d.problemIds()[0];
  storeOtherTilts(d, problem, false);
  SolveOptions o;
  o.solutionLimit = 0;

  // no limit to speak of: every arrangement counted
  REQUIRE(TrayEdits(d).tiltsStart(problem, o).value() == 6);
  REQUIRE_FALSE(tiltsEnd(d, problem).failure.has_value());
  std::vector<std::uint64_t> all;
  for (const TiltResult& r : d.puzzle().getProblem(0).otherTilts()) {
    CHECK(r.finished);
    CHECK_FALSE(r.atLeast);
    CHECK(r.tried == r.boards);
    CHECK(r.kept.size() == r.assemblies);
    all.push_back(r.assemblies);
  }
  REQUIRE(all.size() == 6);
  CHECK(*std::min_element(all.begin(), all.end()) > 40);

  // every tilt is finished: started again, every one is tried again. With
  // a limit of 25 each ends there, its count "at least"
  TiltLimits limits;
  limits.maxCompared = 25;
  REQUIRE(TrayEdits(d).tiltsStart(problem, o, limits).value() == 6);
  const TiltFitProgress cut = tiltsEnd(d, problem);
  REQUIRE_FALSE(cut.failure.has_value());
  CHECK_FALSE(cut.stopped);
  for (std::size_t k = 0; k < 6; k++) {
    const TiltResult& r = d.puzzle().getProblem(0).otherTilts()[k];
    INFO("tilt " << r.slope.down << " down " << r.slope.over << " over");
    CHECK(r.finished);
    CHECK(r.atLeast);
    CHECK(r.assemblies >= 1);
    CHECK(r.assemblies <= 25);
    CHECK(r.assemblies < all[k]);
    CHECK(r.tried < r.boards);
    CHECK(r.kept.size() == r.assemblies);
    CHECK(cut.tilts[k].state == TiltState::Finished);
    CHECK(cut.tilts[k].atLeast);
  }

  // kept to show as a solve keeps its assemblies: at most 7, spread over
  // those found, in the order found; every 3rd with a drop of 3
  o.solutionLimit = 7;
  REQUIRE(TrayEdits(d).tiltsStart(problem, o).value() == 6);
  REQUIRE_FALSE(tiltsEnd(d, problem).failure.has_value());
  for (std::size_t k = 0; k < 6; k++) {
    const TiltResult& r = d.puzzle().getProblem(0).otherTilts()[k];
    CHECK(r.assemblies == all[k]);
    CHECK(r.kept.size() == 7);
    CHECK(r.kept[0].number == 0);
    for (std::size_t n = 1; n < r.kept.size(); n++) {
      CHECK(r.kept[n].number > r.kept[n - 1].number);
      CHECK(r.kept[n].number < r.assemblies);
    }
    // spread: the last kept is in the later half of those found
    CHECK(r.kept.back().number >= r.assemblies / 2);
  }
  o.solutionLimit = 0;
  o.solutionDrop = 3;
  REQUIRE(TrayEdits(d).tiltsStart(problem, o).value() == 6);
  REQUIRE_FALSE(tiltsEnd(d, problem).failure.has_value());
  for (std::size_t k = 0; k < 6; k++) {
    const TiltResult& r = d.puzzle().getProblem(0).otherTilts()[k];
    CHECK(r.assemblies == all[k]);
    REQUIRE(r.kept.size() == (r.assemblies + 2) / 3);
    for (std::size_t n = 0; n < r.kept.size(); n++) {
      CHECK(r.kept[n].number == 3 * n);
    }
  }
}

// ---- the document -----------------------------------------------------------------------

TEST_CASE("other tilts: started by hand, refused, stopped and carried on",
          "[app][document][tilted][tilts][parallel]") {
  // not a tilted puzzle, no such problem, no pieces, none to stop
  Document plain(GridKind::Bricks);
  const Id plainProblem = plain.createProblem().value();
  CHECK(TrayEdits(plain).tiltsStart(plainProblem, SolveOptions{}).error().code ==
        Errc::Unsupported);
  CHECK(TrayEdits(plain).tiltsProgress(plainProblem).value().tilts.empty());
  Document d = Document::newTilted(trayOf(8, 2, 1)).value();
  const Id problem = d.problemIds()[0];
  CHECK(TrayEdits(d).tiltsStart(problem + 100, SolveOptions{}).error().code == Errc::NotFound);
  CHECK(TrayEdits(d).tiltsStart(problem, SolveOptions{}).error().code == Errc::InvalidArgument);
  CHECK(TrayEdits(d).tiltsStop(problem).error().code == Errc::InvalidState);
  CHECK(TrayEdits(d).tiltsStop(problem + 100).error().code == Errc::NotFound);
  CHECK(TrayEdits(d).tiltsProgress(problem + 100).error().code == Errc::NotFound);
  // nothing tried yet: every tilt waits
  const TiltFitProgress idle = TrayEdits(d).tiltsProgress(problem).value();
  CHECK_FALSE(idle.active);
  CHECK_FALSE(idle.stopped);
  CHECK(idle.done == 0);
  REQUIRE(idle.tilts.size() == 6);
  for (const TiltProgress& t : idle.tilts) {
    CHECK(t.state == TiltState::Waiting);
    CHECK(t.boards == 0);
  }

  // twenty dominoes on a straight tray of 64 cells: far too many ways to
  // compare in a test, with no limit
  const Id domino = drawPiece(d, "##______________");
  REQUIRE(d.setPieceCount(problem, domino, 20, 20).has_value());
  TiltLimits endless;
  endless.maxCompared = std::numeric_limits<std::size_t>::max();
  // one thread: what the solve finds before the stop stays small
  SolveOptions one;
  one.threads = 1;
  const std::uint64_t revision = d.revision();
  REQUIRE(TrayEdits(d).tiltsStart(problem, one, endless).value() == 6);
  // news of its own, of the problem
  CHECK(d.revision() == revision + 1);
  CHECK(d.lastChange().problems == std::vector<Id>{problem});
  CHECK(d.solving());
  CHECK(TrayEdits(d).tryingTilts(problem));
  CHECK(TrayEdits(d).tiltsStart(problem, one).error().code == Errc::InvalidState);
  CHECK(d.setPieceCount(problem, domino, 2, 2).error().code == Errc::InvalidState);

  // Stopped while the first tilt, the straight tray, is under way on its
  // one board. A stop that came before the solve found anything is tried
  // again with more time: the try carries on with the tilts not finished.
  TiltFitProgress end;
  TiltResult stopped;
  for (int attempt = 0; attempt < 6; attempt++) {
    if (attempt > 0) {
      REQUIRE(TrayEdits(d).tiltsStart(problem, one, endless).value() == 6);
    }
    for (int tries = 0; tries < 5000; tries++) {
      const TiltFitProgress now = TrayEdits(d).tiltsProgress(problem).value();
      if (now.tilts[0].state == TiltState::Running && now.tilts[0].boards == 1) {
        break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    const TiltFitProgress running = TrayEdits(d).tiltsProgress(problem).value();
    CHECK(running.active);
    CHECK(running.done == 0);
    REQUIRE(running.tilts.size() == 6);
    CHECK(running.tilts[0].slope == TiltSlope{0, 1});
    CHECK(running.tilts[0].state == TiltState::Running);
    CHECK(running.tilts[0].tried == 0);
    CHECK(running.tilts[1].state == TiltState::Waiting);
    d.poll();
    CHECK(d.puzzle().getProblem(0).otherTilts().empty());
    std::this_thread::sleep_for(std::chrono::milliseconds(20 << attempt));

    REQUIRE(TrayEdits(d).tiltsStop(problem).has_value());
    end = tiltsEnd(d, problem);
    CHECK_FALSE(end.active);
    CHECK(end.stopped);
    CHECK_FALSE(end.failure.has_value());
    CHECK(end.done == 0);
    CHECK_FALSE(d.solving());
    // the tilt under way keeps what it found, not finished; the others
    // were not begun
    REQUIRE(d.puzzle().getProblem(0).otherTilts().size() == 1);
    stopped = d.puzzle().getProblem(0).otherTilts()[0];
    if (stopped.assemblies > 0) {
      break;
    }
  }
  CHECK(stopped.slope == TiltSlope{0, 1});
  CHECK_FALSE(stopped.finished);
  CHECK_FALSE(stopped.atLeast);
  CHECK(stopped.boards == 1);
  CHECK(stopped.tried == 0);
  CHECK(stopped.assemblies > 0);
  // the solve's default limit
  CHECK(stopped.kept.size() == std::min<std::uint64_t>(10, stopped.assemblies));
  CHECK(end.tilts[0] ==
        TiltProgress{{0, 1}, TiltState::Stopped, 1, 0, stopped.assemblies, false});
  CHECK(end.tilts[1] == TiltProgress{{1, 1}, TiltState::Waiting, 0, 0, 0, false});

  // carried on by hand: none is finished, so all six are tried; with a
  // limit each ends soon
  TiltLimits few;
  few.maxCompared = 30;
  REQUIRE(TrayEdits(d).tiltsStart(problem, SolveOptions{}, few).value() == 6);
  const TiltFitProgress again = tiltsEnd(d, problem);
  CHECK_FALSE(again.stopped);
  CHECK(again.done == 6);
  REQUIRE(d.puzzle().getProblem(0).otherTilts().size() == 6);
  for (const TiltResult& r : d.puzzle().getProblem(0).otherTilts()) {
    CHECK(r.finished);
    CHECK(r.atLeast);
    CHECK(r.assemblies >= 1);
  }

  // a document closed with its try running stops it
  {
    Document closing = Document::newTilted(trayOf(8, 2, 1)).value();
    const Id pr = closing.problemIds()[0];
    REQUIRE(closing.setPieceCount(pr, drawPiece(closing, "##______________"), 20, 20).has_value());
    REQUIRE(TrayEdits(closing).tiltsStart(pr, SolveOptions{}, endless).has_value());
  }
}

TEST_CASE("other tilts: a try started by hand keeps the tilts finished",
          "[app][document][tilted][tilts][parallel]") {
  // a file whose problem holds two of the six: one finished (a count no
  // try would find, to tell it by), one stopped
  Document made = withPieces(trayOf(6, 2, 1), {"#___###_________"});
  const std::string bytes = made.saveBytes().value();
  const std::size_t at = bytes.find("</problem>");
  REQUIRE(at != std::string::npos);
  const std::string tilts =
      "<otherTilts>"
      "<tilt down=\"0\" over=\"1\" boards=\"1\" tried=\"1\" assemblies=\"77\" atLeast=\"0\" "
      "finished=\"1\"/>"
      "<tilt down=\"1\" over=\"3\" boards=\"9\" tried=\"2\" assemblies=\"5\" atLeast=\"0\" "
      "finished=\"0\"/>"
      "</otherTilts>";
  Document d = Document::openBytes(bytes.substr(0, at) + tilts + bytes.substr(at)).value();
  const Id problem = d.problemIds()[0];
  REQUIRE(d.puzzle().getProblem(0).otherTilts().size() == 2);
  const TiltFitProgress before = TrayEdits(d).tiltsProgress(problem).value();
  REQUIRE(before.tilts.size() == 6);
  CHECK(before.done == 1);
  CHECK(before.tilts[0] == TiltProgress{{0, 1}, TiltState::Finished, 1, 1, 77, false});
  CHECK(before.tilts[1].state == TiltState::Waiting);
  CHECK(before.tilts[2] == TiltProgress{{1, 3}, TiltState::Stopped, 9, 2, 5, false});

  // five tilts to try: the finished one stays as it is
  REQUIRE(TrayEdits(d).tiltsStart(problem, SolveOptions{}).value() == 5);
  // the stopped tilt's result went as its tilt is tried again
  CHECK(d.puzzle().getProblem(0).otherTilt(TiltSlope{1, 3}) == nullptr);
  const TiltFitProgress end = tiltsEnd(d, problem);
  CHECK_FALSE(end.stopped);
  CHECK(end.done == 6);
  const Problem& pr = d.puzzle().getProblem(0);
  REQUIRE(pr.otherTilts().size() == 6);
  CHECK(pr.otherTilts()[0].assemblies == 77);
  for (std::size_t k = 1; k < 6; k++) {
    CHECK(pr.otherTilts()[k].finished);
    CHECK(pr.otherTilts()[k].assemblies == 1);
  }
  // a try by hand is one undo step, as a take-apart's: undone, the problem
  // holds what the file gave it; redone, the six
  REQUIRE(d.history().undo.size() == 1);
  CHECK(d.history().undo.back() == "Try other tilts P1");
  REQUIRE(d.undo().has_value());
  REQUIRE(d.puzzle().getProblem(0).otherTilts().size() == 2);
  CHECK(d.puzzle().getProblem(0).otherTilts()[0].assemblies == 77);
  CHECK(d.puzzle().getProblem(0).otherTilts()[1].assemblies == 5);
  CHECK_FALSE(d.canUndo());
  REQUIRE(d.redo().has_value());
  REQUIRE(d.puzzle().getProblem(0).otherTilts().size() == 6);
  // all six finished: by hand again, every one is tried; the step on top
  // is this problem's try already, so no second one
  const std::size_t steps = d.history().undo.size();
  REQUIRE(TrayEdits(d).tiltsStart(problem, SolveOptions{}).value() == 6);
  (void)tiltsEnd(d, problem);
  CHECK(d.puzzle().getProblem(0).otherTilts()[0].assemblies == 1);
  CHECK(d.history().undo.size() == steps);
  REQUIRE(d.undo().has_value());
  CHECK(d.puzzle().getProblem(0).otherTilts().size() == 2);
}

TEST_CASE("other tilts: only a solve that ends finished starts them, and the setting turns it off",
          "[app][document][tilted][tilts][parallel]") {
  Document d = withPieces(trayOf(6, 2, 1), {"#___###_________"});
  const Id problem = d.problemIds()[0];
  // stored off: a finished solve starts nothing
  storeOtherTilts(d, problem, false);
  REQUIRE(solveToEnd(d, problem, SolveOptions{}) == SolveState::Finished);
  REQUIRE(d.poll());
  CHECK_FALSE(TrayEdits(d).tryingTilts(problem));
  CHECK_FALSE(d.solving());
  CHECK(d.puzzle().getProblem(0).otherTilts().empty());
  // stored on (as when nothing is stored): it does
  storeOtherTilts(d, problem, true);
  REQUIRE(solveToEnd(d, problem, SolveOptions{}) == SolveState::Finished);
  REQUIRE(d.poll());
  CHECK(TrayEdits(d).tryingTilts(problem));
  (void)tiltsEnd(d, problem);
  CHECK(d.puzzle().getProblem(0).otherTilts().size() == 6);

  // a solve that is paused starts none: twenty dominoes, paused at once
  Document longer = Document::newTilted(trayOf(8, 2, 1)).value();
  const Id pr = longer.problemIds()[0];
  REQUIRE(longer.setPieceCount(pr, drawPiece(longer, "##______________"), 20, 20).has_value());
  REQUIRE(longer.solveStart(pr, SolveOptions{}).has_value());
  REQUIRE(longer.solvePause(pr).has_value());
  REQUIRE(longer.solveWait(pr).has_value());
  REQUIRE(longer.solveState(pr) == SolveState::Paused);
  REQUIRE(longer.poll());
  CHECK_FALSE(TrayEdits(longer).tryingTilts(pr));

  // a puzzle without a tray has no other tilts
  Document brick(GridKind::Bricks);
  const Id box = brick.createShape(std::array<unsigned int, 3>{2, 1, 1}).value();
  REQUIRE(brick.editBox(box, CellTool::Fixed, 0, 0, CellBox{0, 0, 0, 1, 0, 0}).has_value());
  const Id piece = brick.duplicateShape(box).value();
  const Id bp = brick.createProblem().value();
  REQUIRE(brick.setResult(bp, box).has_value());
  REQUIRE(brick.setPieceCount(bp, piece, 1, 1).has_value());
  REQUIRE(solveToEnd(brick, bp, SolveOptions{}) == SolveState::Finished);
  REQUIRE(brick.poll());
  CHECK_FALSE(brick.solving());
  CHECK(brick.readProblem(0, [&](const Problem& p) { return brick.otherTilts(bp, p); }).empty());
}

TEST_CASE("other tilts: the results go with the solutions, the pieces and the tray",
          "[app][document][tilted][tilts][parallel]") {
  Document d = withPieces(trayOf(6, 2, 1), {"#___###_________"});
  const Id problem = d.problemIds()[0];
  const auto tilts = [&d] { return d.puzzle().getProblem(0).otherTilts().size(); };
  const auto tryThem = [&] {
    REQUIRE(TrayEdits(d).tiltsStart(problem, SolveOptions{}).value() == 6);
    (void)tiltsEnd(d, problem);
    REQUIRE(tilts() == 6);
  };
  storeOtherTilts(d, problem, false);

  // a new solve drops them (and with the setting off brings none back)
  tryThem();
  REQUIRE(solveToEnd(d, problem, SolveOptions{}) == SolveState::Finished);
  d.poll();
  CHECK(tilts() == 0);

  // Reset drops them with the solutions, as one step that undo takes back
  tryThem();
  REQUIRE(d.solveReset(problem).has_value());
  CHECK(tilts() == 0);
  REQUIRE(d.undo().has_value());
  CHECK(tilts() == 6);
  // on a problem that was never solved too
  Document unsolved = withPieces(trayOf(6, 2, 1), {"#___###_________"});
  const Id up = unsolved.problemIds()[0];
  REQUIRE(TrayEdits(unsolved).tiltsStart(up, SolveOptions{}).value() == 6);
  (void)tiltsEnd(unsolved, up);
  REQUIRE(unsolved.puzzle().getProblem(0).otherTilts().size() == 6);
  REQUIRE(unsolved.solveReset(up).has_value());
  CHECK(unsolved.puzzle().getProblem(0).otherTilts().empty());

  // a wall changed: the boards are others
  REQUIRE(TrayEdits(d).setTrayWalls({{5, 5}}, true).value() == 1);
  CHECK(tilts() == 0);
  REQUIRE(d.undo().has_value());
  CHECK(tilts() == 6);
  // the width, the allowance and the tilt itself
  tilted::Tray wider = *d.puzzle().tray();
  wider.width = 7;
  REQUIRE(TrayEdits(d).setTray(wider).has_value());
  CHECK(tilts() == 0);
  REQUIRE(d.undo().has_value());
  tilted::Tray loose = *d.puzzle().tray();
  loose.allowance = 0.05;
  REQUIRE(TrayEdits(d).setTray(loose).has_value());
  CHECK(tilts() == 0);
  REQUIRE(d.undo().has_value());
  tilted::Tray other = *d.puzzle().tray();
  other.over = 3;
  REQUIRE(TrayEdits(d).setTray(other).has_value());
  CHECK(tilts() == 0);
  REQUIRE(d.undo().has_value());
  CHECK(tilts() == 6);

  // a piece edited, a piece more
  const Id piece = d.shapeIds()[1];
  REQUIRE(d.shapeTask(piece, ShapeTask::Flip12).has_value());
  CHECK(tilts() == 0);
  REQUIRE(d.undo().has_value());
  CHECK(tilts() == 6);
  REQUIRE(d.setPieceCount(problem, piece, 2, 2).has_value());
  CHECK(tilts() == 0);
  REQUIRE(d.undo().has_value());
  CHECK(tilts() == 6);

  // what leaves the pieces alone leaves the results: the problem's name
  // and its stored settings, one step back and forth
  REQUIRE(d.renameProblem(problem, "Kept").has_value());
  CHECK(tilts() == 6);
  REQUIRE(d.undo().has_value());
  CHECK(tilts() == 6);
  REQUIRE(d.redo().has_value());
  CHECK(tilts() == 6);
  storeOtherTilts(d, problem, true);
  CHECK(tilts() == 6);
}

TEST_CASE("other tilts: saved with the problem and opened again",
          "[app][document][tilted][tilts][parallel]") {
  // an L and a domino: assemblies at every tilt, on boards at shifts whose
  // digits do not end
  Document d = withPieces(trayOf(6, 2, 1), {"#___###_________", "##______________"});
  const Id problem = d.problemIds()[0];
  // without results the file has no such element
  const std::string without = d.saveBytes().value();
  CHECK(without.find("otherTilts") == std::string::npos);

  SolveOptions o;
  o.solutionLimit = 5;
  REQUIRE(TrayEdits(d).tiltsStart(problem, o).value() == 6);
  (void)tiltsEnd(d, problem);
  const std::vector<TiltResult> held = d.puzzle().getProblem(0).otherTilts();
  REQUIRE(held.size() == 6);
  REQUIRE(held[0].kept.size() == 5);

  const std::string bytes = d.saveBytes().value();
  // after the problem's own results, one element a tilt
  CHECK(bytes.find("<otherTilts>") != std::string::npos);
  CHECK(bytes.find("<tilt down=\"0\" over=\"1\" boards=\"1\" tried=\"1\"") != std::string::npos);
  CHECK(bytes.find("<otherTilts>") > bytes.find("<bitmap"));
  Document again = Document::openBytes(bytes).value();
  CHECK(again.openNotice().empty());
  CHECK(again.puzzle().getProblem(0).otherTilts() == held);
  CHECK(again.saveBytes().value() == bytes);
  // and as the problem's summary has them
  const Id reopened = again.problemIds()[0];
  const TiltFitProgress shown = TrayEdits(again).tiltsProgress(reopened).value();
  REQUIRE(shown.tilts.size() == 6);
  CHECK(shown.done == 6);
  for (std::size_t k = 0; k < 6; k++) {
    CHECK(shown.tilts[k].state == TiltState::Finished);
    CHECK(shown.tilts[k].assemblies == held[k].assemblies);
  }

  // dropped, the file is the one from before
  REQUIRE(d.solveReset(problem).has_value());
  CHECK(d.saveBytes().value() == without);
}
