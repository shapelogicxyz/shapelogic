// SPDX-License-Identifier: GPL-3.0-or-later
// The saved solutions that differ by a swap of similar pieces
// (app/solution_swaps.h): the groups of the bevel fixture (the user's file,
// 43 solutions: 11 groups with two pieces, 8 with three), which solution of
// a group stays, small made-up puzzles for each part of the rule, and the
// whole of it beside a comparison that uses no hash: every piece's cells
// from Assembly::createSpace, every turn from Assembly::transform, every
// pair of solutions compared. Then the pieces' forms the comparison rests
// on (SolutionKeyer::pieceForms), hash values made to collide, the stop and
// the progress. Audit A's: a made-up list of 20 slabs in a box (the cube
// grid with mirrors and many pieces) beside the same comparison, a flat
// layout with its thin axis along each axis, and the times of long lists
// (hidden: "[.bench][swaps-speed]").
#include "../model/model_test_helpers.h"
#include "../solve/solve_test_helpers.h"

#include "shapelogic/app/merge_keys.h"
#include "shapelogic/app/solution_swaps.h"
#include "shapelogic/base/stop.h"
#include "shapelogic/grid/grid_type.h"
#include "shapelogic/grid/symmetries.h"
#include "shapelogic/grid/types.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/model/assembly.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/solution.h"
#include "shapelogic/solve/assembler.h"
#include "shapelogic/solve/matrix_build.h"
#include "shapelogic/solve/solver_type.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

using namespace sl;
using namespace sl::app;
using namespace sl::test;

namespace {

const char* const kBevel = "swaps/SquareDissection-bevel1.xmpuzzle";

using Groups = std::vector<std::vector<unsigned int>>;

// The groups with the solutions numbered from 1, as the list shows them.
Groups numbered(Groups groups) {
  for (std::vector<unsigned int>& group : groups) {
    for (unsigned int& s : group) {
      s++;
    }
  }
  return groups;
}

// The solutions that stay, numbered from 1.
std::vector<unsigned int> kept(const SwapGroups& swaps) {
  std::vector<unsigned int> out;
  for (const std::vector<unsigned int>& group : swaps.groups) {
    out.push_back(group.front() + 1);
  }
  return out;
}

// The link of solution `number` (from 1), which must be one that goes.
const SwapLink& linkOf(const SwapGroups& swaps, unsigned int number) {
  const auto it = std::ranges::find_if(
      swaps.removed, [number](const SwapLink& l) { return l.solution + 1 == number; });
  REQUIRE(it != swaps.removed.end());
  return *it;
}

// What holds of every answer: the groups are the list, each in its order
// and the groups by their first; one link for each solution but a group's
// first, in the list's order, to a solution of its group, of no more
// pieces than the limit, and the links lead to the group's first.
void checkShape(const SwapGroups& swaps, unsigned int n, unsigned int limit) {
  std::vector<unsigned int> groupOf(n, n);
  std::size_t listed = 0;
  for (std::size_t g = 0; g < swaps.groups.size(); g++) {
    const std::vector<unsigned int>& group = swaps.groups[g];
    REQUIRE_FALSE(group.empty());
    CHECK(std::ranges::is_sorted(group));
    CHECK(std::ranges::adjacent_find(group) == group.end());
    if (g > 0) {
      CHECK(swaps.groups[g - 1].front() < group.front());
    }
    for (const unsigned int s : group) {
      REQUIRE(s < n);
      CHECK(groupOf[s] == n);
      groupOf[s] = static_cast<unsigned int>(g);
    }
    listed += group.size();
  }
  CHECK(listed == n);
  REQUIRE(swaps.removed.size() == n - swaps.groups.size());
  std::vector<unsigned int> likeOf(n, n);
  for (std::size_t k = 0; k < swaps.removed.size(); k++) {
    const SwapLink& link = swaps.removed[k];
    CAPTURE(link.solution, link.like);
    REQUIRE(link.solution < n);
    REQUIRE(link.like < n);
    if (k > 0) {
      CHECK(swaps.removed[k - 1].solution < link.solution);
    }
    CHECK(link.solution != link.like);
    CHECK(groupOf[link.solution] == groupOf[link.like]);
    CHECK(swaps.groups[groupOf[link.solution]].front() != link.solution);
    CHECK(link.pieces.size() <= limit);
    CHECK(std::ranges::is_sorted(link.pieces));
    CHECK(std::ranges::adjacent_find(link.pieces) == link.pieces.end());
    if (link.turn == 0) {
      CHECK_FALSE(link.mirrored);
      CHECK_FALSE(link.pieces.empty());
    }
    likeOf[link.solution] = link.like;
  }
  for (const SwapLink& link : swaps.removed) {
    unsigned int at = link.solution;
    for (unsigned int steps = 0; steps < n && likeOf[at] != n; steps++) {
      at = likeOf[at];
    }
    CHECK(at == swaps.groups[groupOf[link.solution]].front());
  }
}

SwapGroups swapsOf(const Puzzle& p, const Problem& pr, unsigned int limit) {
  Result<SwapGroups> r = findSwaps(p, pr, limit);
  REQUIRE(r.has_value());
  checkShape(*r, pr.getNumberOfSavedSolutions(), limit);
  return std::move(*r);
}

Groups groupsOf(const Puzzle& p, const Problem& pr, unsigned int limit) {
  return numbered(swapsOf(p, pr, limit).groups);
}

std::vector<Assembly> savedAssemblies(const Problem& pr) {
  std::vector<Assembly> out;
  for (unsigned int s = 0; s < pr.getNumberOfSavedSolutions(); s++) {
    out.push_back(pr.getSavedSolution(s).getAssembly());
  }
  return out;
}

// The problem's saved solutions made `list`, as a solve leaves them:
// solution k with assembly number numbers[k] (k without `numbers`).
void saveAll(Problem& pr, const std::vector<Assembly>& list,
             const std::vector<unsigned int>& numbers = {}) {
  pr.removeAllSolutions();
  pr.markSolving();
  for (std::size_t k = 0; k < list.size(); k++) {
    pr.addSolution(Assembly(list[k]), std::uint64_t{numbers.empty() ? k : numbers[k]});
  }
  pr.finishedSolving();
}

// The names of the shapes of pieces (their numbers in the problem's piece
// order).
std::vector<std::string> pieceNames(const Puzzle& p, const Problem& pr,
                                    const std::vector<unsigned int>& pieces) {
  std::vector<unsigned int> shapeOf;
  for (unsigned int i = 0; i < pr.getNumberOfParts(); i++) {
    shapeOf.insert(shapeOf.end(), pr.getPartMaximum(i), pr.getShapeIdOfPart(i));
  }
  std::vector<std::string> out;
  for (const unsigned int piece : pieces) {
    out.push_back(p.getShape(shapeOf.at(piece)).getName());
  }
  return out;
}

// ---- the comparison without a hash ---------------------------------------------------

bool hasRanges(const Problem& pr) {
  for (unsigned int i = 0; i < pr.getNumberOfParts(); i++) {
    if (pr.getPartMinimum(i) != pr.getPartMaximum(i)) {
      return true;
    }
  }
  return false;
}

// The assembly turned by `t` as the solver turns one; none where the turn
// gives no solution of the problem (Assembly::smallerUnder leaves it out: a
// mirror image with a mirrored piece in it, or with the wrong number of
// pieces of a shape).
std::optional<Assembly> turnedBy(const Assembly& a, unsigned char t, const Puzzle& p,
                                 const Problem& pr, const MirrorInfo* twins) {
  const unsigned int plain = p.getGridType().getSymmetries().getNumTransformations();
  Assembly copy = a;
  if (!copy.transform(t, p, pr, t >= plain ? twins : nullptr)) {
    return std::nullopt;
  }
  if (t >= plain) {
    for (unsigned int i = 0; i < copy.placementCount(); i++) {
      if (copy.isPlaced(i) && copy.getTransformation(i) >= plain) {
        return std::nullopt;
      }
    }
    if (!copy.validSolution(pr)) {
      return std::nullopt;
    }
  }
  return copy;
}

// One placed piece: its part, its cells (a number for each set of cells
// met) and its place in the assembly.
struct CellPiece {
  unsigned int part = 0;
  unsigned int cells = 0;
  unsigned int piece = 0;
};

// An assembly by its pieces' cells: the placed ones sorted by part and
// cells, and how many of each part are not placed.
struct Layout {
  std::vector<CellPiece> placed;
  std::vector<unsigned int> unplaced;
};

// The layouts of a problem's assemblies. A piece's cells are those of
// Assembly::createSpace, the piece alone in it, in the result's
// coordinates, each cell with its color: no hash, and nothing of the
// keyer's.
class CellLayouts {
 public:
  CellLayouts(const Puzzle& p, const Problem& pr) : p_(p), pr_(pr) {
    for (unsigned int i = 0; i < pr.getNumberOfParts(); i++) {
      partFirst_.push_back(static_cast<unsigned int>(partOf_.size()));
      partOf_.insert(partOf_.end(), pr.getPartMaximum(i), i);
    }
  }

  [[nodiscard]] Layout of(const Assembly& a) {
    REQUIRE(a.placementCount() == partOf_.size());
    Layout out;
    out.unplaced.assign(partFirst_.size(), 0);
    for (unsigned int i = 0; i < a.placementCount(); i++) {
      if (!a.isPlaced(i)) {
        out.unplaced[partOf_[i]]++;
        continue;
      }
      out.placed.push_back(CellPiece{partOf_[i], cellsOf(partOf_[i], a.getPlacements()[i]), i});
    }
    std::ranges::sort(out.placed, [](const CellPiece& x, const CellPiece& y) {
      return std::pair(x.part, x.cells) < std::pair(y.part, y.cells);
    });
    return out;
  }

 private:
  using PlacedAt = std::tuple<unsigned int, unsigned int, int, int, int>;

  [[nodiscard]] unsigned int cellsOf(unsigned int part, const Placement& at) {
    const PlacedAt key{part, at.transformation, at.xpos, at.ypos, at.zpos};
    const auto known = byPlacement_.find(key);
    if (known != byPlacement_.end()) {
      return known->second;
    }
    const unsigned int slot = partFirst_[part];
    const auto pieces = static_cast<unsigned int>(partOf_.size());
    Assembly alone(p_.getGridType());
    alone.addNonPlacedPieces(0, slot);
    alone.addRawPlacement(at);
    alone.addNonPlacedPieces(slot + 1, pieces - slot - 1);
    int ox = 0;
    int oy = 0;
    int oz = 0;
    const std::unique_ptr<Voxel> space = alone.createSpace(p_, pr_, &ox, &oy, &oz);
    REQUIRE(space != nullptr);
    std::string cells;
    for (unsigned int z = 0; z < space->getZ(); z++) {
      for (unsigned int y = 0; y < space->getY(); y++) {
        for (unsigned int x = 0; x < space->getX(); x++) {
          if (!space->isEmpty(x, y, z)) {
            cells += std::to_string(static_cast<int>(x) + ox) + "," +
                     std::to_string(static_cast<int>(y) + oy) + "," +
                     std::to_string(static_cast<int>(z) + oz) + ":" +
                     std::to_string(space->getColor(x, y, z)) + " ";
          }
        }
      }
    }
    const unsigned int id =
        ids_.try_emplace(std::move(cells), static_cast<unsigned int>(ids_.size())).first->second;
    byPlacement_.emplace(key, id);
    return id;
  }

  const Puzzle& p_;
  const Problem& pr_;
  std::vector<unsigned int> partOf_;
  std::vector<unsigned int> partFirst_;
  std::map<std::string, unsigned int> ids_;
  std::map<PlacedAt, unsigned int> byPlacement_;
};

// The pieces of `a` (their places in it, ascending) that no piece of `b`
// of the same part shares its cells with; none when the two leave out
// other pieces.
std::optional<std::vector<unsigned int>> differing(const Layout& a, const Layout& b) {
  if (a.unplaced != b.unplaced) {
    return std::nullopt;
  }
  std::multiset<std::pair<unsigned int, unsigned int>> others;
  for (const CellPiece& piece : b.placed) {
    others.emplace(piece.part, piece.cells);
  }
  std::vector<unsigned int> out;
  for (const CellPiece& piece : a.placed) {
    const auto it = others.find({piece.part, piece.cells});
    if (it == others.end()) {
      out.push_back(piece.piece);
    } else {
      others.erase(it);
    }
  }
  REQUIRE(out.size() == others.size());
  std::ranges::sort(out);
  return out;
}

// The turns a problem's solve drops copies by, from solutionSymmetry and
// the result's own symmetries: the grid's transformations (none first),
// and the pieces' mirror twins where mirrors are among them.
struct Turns {
  std::vector<unsigned char> list;
  std::unique_ptr<MirrorInfo> twins;
};

Turns turnsOf(const Puzzle& p, const Problem& pr) {
  Turns turns;
  turns.list.push_back(0);
  const SolutionSymmetry symmetry = solutionSymmetry(p, pr);
  if (!symmetry.rotations) {
    return turns;
  }
  const Symmetries& sym = p.getGridType().getSymmetries();
  const Symmetry own = pr.resultShape(p).selfSymmetries();
  if (symmetry.mirrors) {
    turns.twins = mirrorPairs(p, pr, hasRanges(pr));
    REQUIRE(turns.twins != nullptr);
  }
  const unsigned int count =
      symmetry.mirrors ? sym.getNumTransformationsMirror() : sym.getNumTransformations();
  for (unsigned int t = 1; t < count; t++) {
    if (sym.symmetrieContainsTransformation(own, t)) {
      turns.list.push_back(static_cast<unsigned char>(t));
    }
  }
  return turns;
}

// Every saved solution's layout as it is and under each turn.
struct SavedLayouts {
  Turns turns;
  std::vector<Layout> own;
  // [solution][turn]; none where the turn gives no solution
  std::vector<std::vector<std::optional<Layout>>> turned;
};

SavedLayouts savedLayouts(const Puzzle& p, const Problem& pr) {
  SavedLayouts out;
  out.turns = turnsOf(p, pr);
  CellLayouts cells(p, pr);
  for (const Assembly& a : savedAssemblies(pr)) {
    out.own.push_back(cells.of(a));
    out.turned.emplace_back();
    for (const unsigned char t : out.turns.list) {
      const std::optional<Assembly> image = turnedBy(a, t, p, pr, out.turns.twins.get());
      out.turned.back().push_back(image ? std::optional<Layout>(cells.of(*image))
                                        : std::nullopt);
    }
  }
  return out;
}

// The groups by the rule as it is written, every pair of solutions
// compared both ways under every turn.
Groups bruteGroups(const SavedLayouts& saved, const Puzzle& p, const Problem& pr,
                   unsigned int limit) {
  const auto n = static_cast<unsigned int>(saved.own.size());
  SolutionKeyer keyer(p, pr, SolutionSymmetry{});
  std::vector<bool> fits;
  for (unsigned int s = 0; s < n; s++) {
    fits.push_back(keyer.fits(pr.getSavedSolution(s)));
  }
  std::vector<unsigned int> first(n);
  std::iota(first.begin(), first.end(), 0U);
  const auto firstOf = [&first](unsigned int s) {
    while (first[s] != s) {
      s = first[s];
    }
    return s;
  };
  for (unsigned int i = 0; i < n; i++) {
    for (unsigned int j = 0; j < n; j++) {
      if (i == j || !fits[i] || !fits[j]) {
        continue;
      }
      for (const std::optional<Layout>& image : saved.turned[j]) {
        if (!image) {
          continue;
        }
        const std::optional<std::vector<unsigned int>> pieces = differing(saved.own[i], *image);
        if (pieces && pieces->size() <= limit) {
          const unsigned int a = firstOf(i);
          const unsigned int b = firstOf(j);
          first[std::max(a, b)] = std::min(a, b);
          break;
        }
      }
    }
  }
  Groups groups;
  std::vector<unsigned int> groupOf(n, 0);
  for (unsigned int s = 0; s < n; s++) {
    const unsigned int f = firstOf(s);
    if (f == s) {
      groupOf[s] = static_cast<unsigned int>(groups.size());
      groups.emplace_back();
    }
    groups[groupOf[f]].push_back(s);
  }
  return groups;
}

// Whether a turn shows a solution as in a mirror (SwapLink::mirrored), from
// the result's cells: a mirror of the grid does; on the cube grid a result
// whose cells all lie in one layer along one axis, and only one, is flat,
// and seen in its plane a turn that takes that axis to its reverse is a
// mirror image when it is no mirror of the grid, and the other way round.
bool seenMirrored(const Puzzle& p, const Problem& pr, unsigned char turn) {
  const bool mirror = turn >= p.getGridType().getSymmetries().getNumTransformations();
  if (p.getGridType().getType() != GridKind::Bricks || turn == kTransformUndefined) {
    return mirror;
  }
  const Voxel& result = p.getShape(pr.getResultId());
  std::array<std::set<unsigned int>, 3> layers;
  for (unsigned int z = 0; z < result.getZ(); z++) {
    for (unsigned int y = 0; y < result.getY(); y++) {
      for (unsigned int x = 0; x < result.getX(); x++) {
        if (!result.isEmpty(x, y, z)) {
          layers[0].insert(x);
          layers[1].insert(y);
          layers[2].insert(z);
        }
      }
    }
  }
  const auto thin = std::ranges::count_if(layers, [](const auto& l) { return l.size() == 1; });
  if (thin != 1) {
    return mirror;
  }
  const auto axis = static_cast<std::size_t>(
      std::ranges::find_if(layers, [](const auto& l) { return l.size() == 1; }) - layers.begin());
  std::array<int, 3> v{};
  v[axis] = 1;
  result.transformPoint(&v[0], &v[1], &v[2], turn);
  REQUIRE(v[axis] != 0);
  return mirror != (v[axis] < 0);
}

// findSwaps beside the comparison without a hash, for each of `limits`:
// the same groups, and each link true by the cells (the pieces it names
// are the ones of the solution whose cells differ from the other solution
// turned so).
void checkAgainstCells(const Puzzle& p, const Problem& pr,
                       const std::vector<unsigned int>& limits = {2, 3}) {
  const SavedLayouts saved = savedLayouts(p, pr);
  for (const unsigned int limit : limits) {
    CAPTURE(limit);
    const SwapGroups swaps = swapsOf(p, pr, limit);
    CHECK(swaps.groups == bruteGroups(saved, p, pr, limit));
    for (const SwapLink& link : swaps.removed) {
      CAPTURE(link.solution, link.like, link.turn);
      const auto t = std::ranges::find(saved.turns.list, link.turn);
      REQUIRE(t != saved.turns.list.end());
      const auto at = static_cast<std::size_t>(t - saved.turns.list.begin());
      REQUIRE(saved.turned[link.like][at].has_value());
      CHECK(differing(saved.own[link.solution], *saved.turned[link.like][at]) == link.pieces);
      CHECK(link.mirrored == seenMirrored(p, pr, link.turn));
    }
  }
}

// ---- made-up puzzles -----------------------------------------------------------------

// One part of a strip puzzle: bars of `length` cells, `most` of them, at
// least `fewest` placed.
struct Bars {
  unsigned int length = 1;
  unsigned int most = 1;
  unsigned int fewest = 1;
};

// A strip of `cells` cells along x, the last `variable` of them free to
// stay empty, to be filled with bars along it. Shape 0 is the strip, the
// parts follow in their order; every hotspot is at the low end.
Puzzle stripPuzzle(unsigned int cells, const std::vector<Bars>& parts, unsigned int variable = 0) {
  Puzzle p{GridType{GridKind::Bricks}};
  const unsigned int strip = p.addShape(cells, 1, 1);
  for (unsigned int x = 0; x < cells; x++) {
    p.getShape(strip).setState(x, 0, 0, x + variable < cells ? Voxel::kFilled : Voxel::kVariable);
  }
  Problem& pr = p.getProblem(p.addProblem());
  pr.setResultId(p, strip);
  for (const Bars& bars : parts) {
    const unsigned int id = p.addShape(bars.length, 1, 1);
    p.getShape(id).setAll(Voxel::kFilled);
    pr.setShapeMaximum(p, id, bars.most);
    pr.setShapeMinimum(p, id, bars.fewest);
  }
  return p;
}

// An assembly of a strip puzzle: each piece's low end at its x; -1 for a
// piece that is not placed.
Assembly along(const Puzzle& p, const std::vector<int>& xs) {
  Assembly a(p.getGridType());
  for (const int x : xs) {
    if (x < 0) {
      a.addNonPlacement();
    } else {
      a.addPlacement(0, x, 0, 0);
    }
  }
  return a;
}

// The strip puzzle's saved solutions made these, and whether each fits its
// pieces.
std::vector<bool> saveAlong(Puzzle& p, const std::vector<std::vector<int>>& solutions) {
  std::vector<Assembly> list;
  for (const std::vector<int>& xs : solutions) {
    list.push_back(along(p, xs));
  }
  Problem& pr = p.getProblem(0);
  saveAll(pr, list);
  SolutionKeyer keyer(p, pr, SolutionSymmetry{});
  std::vector<bool> fits;
  for (unsigned int s = 0; s < pr.getNumberOfSavedSolutions(); s++) {
    fits.push_back(keyer.fits(pr.getSavedSolution(s)));
  }
  return fits;
}

const std::map<std::string, std::string> kKeepRotations{{"keepRotations", "1"}};
const std::map<std::string, std::string> kKeepMirrors{{"keepMirrors", "1"}};

}  // namespace

// ---- the bevel fixture ---------------------------------------------------------------

TEST_CASE("swaps: the bevel fixture's 43 solutions are 11 groups by two pieces, 8 by three",
          "[app][swaps]") {
  Puzzle p = loadFixture(kBevel);
  Problem& pr = p.getProblem(0);
  REQUIRE(pr.getNumberOfSavedSolutions() == 43);
  // nothing stored: the solve dropped the rotated and the mirrored copies
  REQUIRE(pr.getSolverOptions().empty());
  REQUIRE(solutionSymmetry(p, pr) == SolutionSymmetry{true, true});

  const Groups two{{1, 12, 34, 37},      {2, 3, 13, 14},   {4, 15, 35, 38},  {5, 16, 36, 39},
                   {6, 7, 8, 9, 10, 11}, {17, 18, 32, 33}, {19, 20, 30, 31}, {21, 22, 24, 25},
                   {23},                 {26, 27, 28, 29}, {40, 41, 42, 43}};
  const Groups three{{1, 5, 12, 16, 34, 36, 37, 39},
                     {2, 3, 6, 7, 8, 9, 10, 11, 13, 14},
                     {4, 15, 35, 38},
                     {17, 18, 32, 33},
                     {19, 20, 30, 31},
                     {21, 22, 24, 25, 26, 27, 28, 29},
                     {23},
                     {40, 41, 42, 43}};
  // no turn: only what lies alike as the solutions are saved
  const Groups twoAsSaved{{1, 12},          {2, 3, 13, 14},       {4, 15},  {5, 16},
                          {6, 7, 8, 9, 10, 11}, {17, 18},         {19, 20}, {21, 22, 24, 25},
                          {23},             {26, 27, 28, 29},     {30, 31}, {32, 33},
                          {34, 37},         {35, 38},             {36, 39}, {40, 41, 42, 43}};
  const Groups threeAsSaved{{1, 5, 12, 16},   {2, 3, 13, 14},   {4, 15},  {6, 7, 8, 9, 10, 11},
                            {17, 18},         {19, 20},         {21, 22, 24, 25}, {23},
                            {26, 27, 28, 29}, {30, 31},         {32, 33}, {34, 36, 37, 39},
                            {35, 38},         {40, 41, 42, 43}};

  SECTION("as stored: the result's rotations and mirrors") {
    const SwapGroups by2 = swapsOf(p, pr, 2);
    CHECK(numbered(by2.groups) == two);
    CHECK(kept(by2) == std::vector<unsigned int>{1, 2, 4, 5, 6, 17, 19, 21, 23, 26, 40});
    CHECK(by2.removed.size() == 32);

    const SwapGroups by3 = swapsOf(p, pr, 3);
    CHECK(numbered(by3.groups) == three);
    CHECK(kept(by3) == std::vector<unsigned int>{1, 2, 4, 17, 19, 21, 23, 40});
    CHECK(by3.removed.size() == 35);

    // #3 is #2 with two pieces of width 25 swapped, as they lie
    for (const SwapGroups* swaps : {&by2, &by3}) {
      const SwapLink& third = linkOf(*swaps, 3);
      CHECK(third.like + 1 == 2);
      CHECK(third.turn == 0);
      CHECK_FALSE(third.mirrored);
      CHECK(pieceNames(p, pr, third.pieces) == std::vector<std::string>{"24 x 25", "20 x 25"});
    }

    // #34 is #1 seen in a mirror, with two pieces swapped. The tray is one
    // layer of cells, so that mirror image is the tray turned over: a
    // rotation of the grid, found before any of its mirrors, and mirrored
    // as the user sees it.
    const unsigned int plain = p.getGridType().getSymmetries().getNumTransformations();
    const SwapLink& mirrored = linkOf(by2, 34);
    CHECK(mirrored.like + 1 == 1);
    CHECK(mirrored.turn != 0);
    CHECK(mirrored.turn < plain);
    CHECK(mirrored.mirrored);
    CHECK(pieceNames(p, pr, mirrored.pieces) == std::vector<std::string>{"17 x 20", "20 x 25"});
    // and #37 is #12 so, itself #1 with two pieces swapped as they lie
    CHECK(linkOf(by2, 37).like + 1 == 12);
    CHECK(linkOf(by2, 37).turn == mirrored.turn);
    CHECK(linkOf(by2, 37).mirrored);
    CHECK(linkOf(by2, 12).like + 1 == 1);
    CHECK(linkOf(by2, 12).turn == 0);

    // #1 and #5: three pieces rearranged, so one group only by three
    const auto groupWith = [](const SwapGroups& swaps, unsigned int number) {
      for (const std::vector<unsigned int>& group : swaps.groups) {
        if (std::ranges::find(group, number - 1) != group.end()) {
          return group.front() + 1;
        }
      }
      return 0U;
    };
    CHECK(groupWith(by2, 1) != groupWith(by2, 5));
    CHECK(groupWith(by3, 1) == groupWith(by3, 5));
    const SwapLink& fifth = linkOf(by3, 5);
    CHECK(fifth.like + 1 == 1);
    CHECK(fifth.turn == 0);
    CHECK(pieceNames(p, pr, fifth.pieces) ==
          std::vector<std::string>{"22 x 24", "24 x 25", "22 x 25"});
    // #6 is #2 seen in the diagonal mirror, with three pieces rearranged
    CHECK(linkOf(by3, 6).like + 1 == 2);
    CHECK(linkOf(by3, 6).turn != 0);
    CHECK(linkOf(by3, 6).turn != mirrored.turn);
    CHECK(linkOf(by3, 6).turn < plain);
    CHECK(linkOf(by3, 6).mirrored);
    CHECK(pieceNames(p, pr, linkOf(by3, 6).pieces) ==
          std::vector<std::string>{"18 x 20", "17 x 20", "18 x 23"});
  }

  SECTION("the three-piece links, by the pieces' cells") {
    // the pairs of solutions that are a group only by three pieces: the
    // fewest pieces of the first that lie otherwise than in the second
    // under any turn, and whether that needs a turn
    const SavedLayouts saved = savedLayouts(p, pr);
    const auto fewest = [&](unsigned int a, unsigned int b) {
      std::optional<std::vector<unsigned int>> best;
      bool turned = false;
      for (std::size_t t = 0; t < saved.turns.list.size(); t++) {
        REQUIRE(saved.turned[b - 1][t].has_value());
        std::optional<std::vector<unsigned int>> pieces =
            differing(saved.own[a - 1], *saved.turned[b - 1][t]);
        REQUIRE(pieces.has_value());
        if (!best || pieces->size() < best->size()) {
          best = std::move(pieces);
          turned = t != 0;
        }
      }
      return std::pair(pieceNames(p, pr, *best), turned);
    };
    using Names = std::vector<std::string>;
    for (const auto& [a, b] : {std::pair(5U, 1U), std::pair(16U, 12U), std::pair(36U, 34U),
                               std::pair(39U, 37U)}) {
      CHECK(fewest(a, b) == std::pair(Names{"22 x 24", "24 x 25", "22 x 25"}, false));
    }
    for (const auto& [a, b] : {std::pair(8U, 6U), std::pair(11U, 9U)}) {
      CHECK(fewest(a, b) == std::pair(Names{"18 x 25", "22 x 25", "18 x 23"}, false));
    }
    for (const auto& [a, b] : {std::pair(6U, 2U), std::pair(9U, 3U), std::pair(26U, 21U),
                               std::pair(28U, 22U), std::pair(27U, 24U), std::pair(29U, 25U)}) {
      CHECK(fewest(a, b) == std::pair(Names{"18 x 20", "17 x 20", "18 x 23"}, true));
    }
    // and #3 and #2, #34 and #1 as the links above say
    CHECK(fewest(3, 2) == std::pair(Names{"24 x 25", "20 x 25"}, false));
    CHECK(fewest(34, 1) == std::pair(Names{"17 x 20", "20 x 25"}, true));
  }

  SECTION("keepRotations stored: no turn") {
    pr.setSolverOptions(kKeepRotations);
    REQUIRE(solutionSymmetry(p, pr) == SolutionSymmetry{});
    const SwapGroups by2 = swapsOf(p, pr, 2);
    const SwapGroups by3 = swapsOf(p, pr, 3);
    CHECK(numbered(by2.groups) == twoAsSaved);
    CHECK(numbered(by3.groups) == threeAsSaved);
    for (const SwapGroups* swaps : {&by2, &by3}) {
      for (const SwapLink& link : swaps->removed) {
        CHECK(link.turn == 0);
        CHECK_FALSE(link.mirrored);
      }
    }
  }

  SECTION("keepMirrors stored: the rotations, which turn the flat tray over") {
    // A solve with mirror images kept still drops the copies that are a
    // rotation of the result, and a tray one layer thick turned over is
    // its mirror image: so the groups are those of the stored settings
    // (not the 16 and 14 of the solutions as saved, which only
    // keepRotations gives), and no link is a mirror of the grid, though
    // those that turn the tray over show it mirrored.
    pr.setSolverOptions(kKeepMirrors);
    REQUIRE(solutionSymmetry(p, pr) == SolutionSymmetry{true, false});
    const SwapGroups by2 = swapsOf(p, pr, 2);
    const SwapGroups by3 = swapsOf(p, pr, 3);
    CHECK(numbered(by2.groups) == two);
    CHECK(numbered(by3.groups) == three);
    const unsigned int plain = p.getGridType().getSymmetries().getNumTransformations();
    for (const SwapGroups* swaps : {&by2, &by3}) {
      for (const SwapLink& link : swaps->removed) {
        CHECK(link.turn < plain);
        CHECK(link.mirrored == seenMirrored(p, pr, link.turn));
      }
    }
    CHECK(linkOf(by2, 34).turn != 0);
    CHECK(linkOf(by2, 34).mirrored);
    CHECK(linkOf(by2, 37).mirrored);
  }
}

TEST_CASE("swaps: the first of each group in the list's order stays", "[app][swaps]") {
  Puzzle p = loadFixture(kBevel);
  Problem& pr = p.getProblem(0);
  // the same list, numbered backward by the solve
  const std::vector<Assembly> list = savedAssemblies(pr);
  std::vector<unsigned int> numbers(list.size());
  for (std::size_t k = 0; k < list.size(); k++) {
    numbers[k] = static_cast<unsigned int>(list.size() - 1 - k);
  }
  saveAll(pr, list, numbers);
  CHECK(kept(swapsOf(p, pr, 2)) ==
        std::vector<unsigned int>{1, 2, 4, 5, 6, 17, 19, 21, 23, 26, 40});

  // sorted by assembly number: the list backward, so the last of each
  // group as it was is now its first, and stays
  pr.sortSolutions(0);
  REQUIRE(pr.getSavedSolution(0).getAssemblyNumber() == 0);
  REQUIRE(pr.getSavedSolution(0).getAssembly() == list.back());
  const auto was = [n = static_cast<unsigned int>(list.size())](std::vector<unsigned int> now) {
    for (unsigned int& s : now) {
      s = n + 1 - s;
    }
    std::ranges::sort(now);
    return now;
  };
  CHECK(was(kept(swapsOf(p, pr, 2))) ==
        std::vector<unsigned int>{11, 14, 23, 25, 29, 31, 33, 37, 38, 39, 43});
  CHECK(was(kept(swapsOf(p, pr, 3))) ==
        std::vector<unsigned int>{14, 23, 29, 31, 33, 38, 39, 43});
}

TEST_CASE("swaps: the list taken in another order keeps the first of each group in it",
          "[app][swaps]") {
  Puzzle p = loadFixture(kBevel);
  Problem& pr = p.getProblem(0);
  const std::vector<Assembly> list = savedAssemblies(pr);
  const auto n = static_cast<unsigned int>(list.size());
  // backward: the same as the list sorted backward, by the list's places
  std::vector<unsigned int> backward(n);
  for (unsigned int s = 0; s < n; s++) {
    backward[s] = n - 1 - s;
  }
  std::vector<unsigned int> shuffled(n);
  std::iota(shuffled.begin(), shuffled.end(), 0U);
  std::mt19937 rng(20261213);
  std::shuffle(shuffled.begin(), shuffled.end(), rng);
  for (const std::vector<unsigned int>* order : {&backward, &shuffled}) {
    Puzzle copy = p;
    Problem& other = copy.getProblem(0);
    std::vector<Assembly> reordered;
    for (const unsigned int s : *order) {
      reordered.push_back(list[s]);
    }
    saveAll(other, reordered);
    for (const unsigned int limit : {2U, 3U}) {
      CAPTURE(limit);
      const Result<SwapGroups> inOrder = findSwapsInOrder(p, pr, limit, *order);
      REQUIRE(inOrder.has_value());
      SwapGroups expected = swapsOf(copy, other, limit);
      for (std::vector<unsigned int>& group : expected.groups) {
        for (unsigned int& s : group) {
          s = (*order)[s];
        }
      }
      for (SwapLink& link : expected.removed) {
        link.solution = (*order)[link.solution];
        link.like = (*order)[link.like];
      }
      CHECK(inOrder->groups == expected.groups);
      CHECK(inOrder->removed == expected.removed);
    }
  }
  // the list's own order, given or not
  std::vector<unsigned int> own(n);
  std::iota(own.begin(), own.end(), 0U);
  CHECK(findSwapsInOrder(p, pr, 2, own).value().groups == swapsOf(p, pr, 2).groups);
  CHECK(findSwapsInOrder(p, pr, 2, {}).value().groups == swapsOf(p, pr, 2).groups);
  // an order that is not the list's places each once
  std::vector<unsigned int> twice = own;
  twice[1] = 0;
  std::vector<unsigned int> past = own;
  past[0] = n;
  std::vector<unsigned int> fewer(own.begin(), own.end() - 1);
  for (const std::vector<unsigned int>* bad : {&twice, &past, &fewer}) {
    CHECK(findSwapsInOrder(p, pr, 2, *bad).error().code == Errc::InvalidArgument);
  }
}

TEST_CASE("swaps: a flat layout turned over is seen mirrored, turned in its plane it is not",
          "[app][swaps]") {
  // #1 of the bevel fixture added again, once turned in the tray's plane
  // and once turned over: each a copy of #1 by a turn alone (no piece
  // named), the first turned and the second mirrored as the user sees it
  Puzzle p = loadFixture(kBevel);
  Problem& pr = p.getProblem(0);
  const unsigned int plain = p.getGridType().getSymmetries().getNumTransformations();
  const Turns turns = turnsOf(p, pr);
  const Voxel& result = p.getShape(pr.getResultId());
  REQUIRE(result.boundZ1() == result.boundZ2());
  std::optional<unsigned char> inPlane;
  std::optional<unsigned char> over;
  for (const unsigned char t : turns.list) {
    int x = 0;
    int y = 0;
    int z = 1;
    result.transformPoint(&x, &y, &z, t);
    if (t == 0 || t >= plain || z == 0) {
      continue;
    }
    // a quarter turn in the plane, and a half turn about an axis in it
    if (!inPlane && z > 0) {
      inPlane = t;
    }
    if (!over && z < 0) {
      over = t;
    }
  }
  REQUIRE(inPlane.has_value());
  REQUIRE(over.has_value());
  std::vector<Assembly> list = savedAssemblies(pr);
  const Assembly first = list.front();
  for (const unsigned char t : {*inPlane, *over}) {
    const std::optional<Assembly> turned = turnedBy(first, t, p, pr, nullptr);
    REQUIRE(turned.has_value());
    REQUIRE_FALSE(*turned == first);
    list.push_back(*turned);
  }
  saveAll(pr, list);
  for (const unsigned int limit : {2U, 3U}) {
    CAPTURE(limit);
    const SwapGroups swaps = swapsOf(p, pr, limit);
    const SwapLink& turned = linkOf(swaps, 44);
    CHECK(turned.like == 0);
    CHECK(turned.turn != 0);
    CHECK(turned.pieces.empty());
    CHECK_FALSE(turned.mirrored);
    const SwapLink& turnedOver = linkOf(swaps, 45);
    CHECK(turnedOver.like == 0);
    CHECK(turnedOver.turn < plain);
    CHECK(turnedOver.pieces.empty());
    CHECK(turnedOver.mirrored);
    checkAgainstCells(p, pr, {limit});
  }
}

TEST_CASE("swaps: the comparison on a thread of its own", "[app][swaps]") {
  Puzzle p = loadFixture(kBevel);
  const Problem& pr = p.getProblem(0);
  const std::vector<unsigned int> backward = [&pr] {
    std::vector<unsigned int> order(pr.getNumberOfSavedSolutions());
    for (unsigned int s = 0; s < order.size(); s++) {
      order[s] = static_cast<unsigned int>(order.size()) - 1 - s;
    }
    return order;
  }();
  SECTION("to the end, on its own copy") {
    SwapSearch search(p, pr, 3, backward);
    // the copy is its own: the list may change meanwhile
    p.getProblem(0).removeAllSolutions();
    search.wait();
    REQUIRE_FALSE(search.active());
    CHECK(search.progress() == 1.0);
    const Result<SwapGroups> found = search.take();
    REQUIRE(found.has_value());
    CHECK(found->groups.size() == 8);
    CHECK(search.puzzle().getProblem(0).getNumberOfSavedSolutions() == 43);
    const Puzzle fresh = loadFixture(kBevel);
    CHECK(found->groups ==
          findSwapsInOrder(fresh, fresh.getProblem(0), 3, backward).value().groups);
  }
  SECTION("stopped: no groups, or every one if it ended first") {
    SwapSearch search(p, pr, 2, {});
    search.stop();
    search.wait();
    const Result<SwapGroups> found = search.take();
    if (found) {
      CHECK(found->groups == swapsOf(p, pr, 2).groups);
    } else {
      CHECK(found.error().code == Errc::InvalidState);
    }
  }
}

// ---- made-up puzzles: each part of the rule ------------------------------------------

TEST_CASE("swaps: two pieces of one part are interchangeable", "[app][swaps]") {
  // two bars of 2 (one part) and a bar of 1 on a strip of 5
  Puzzle p = stripPuzzle(5, {{2, 2, 2}, {1, 1, 1}});
  Problem& pr = p.getProblem(0);
  pr.setSolverOptions(kKeepRotations);

  // [22][1][22], then [1][22][22] with the two bars of 2 named the other
  // way round: by their numbers all three pieces lie elsewhere, but one
  // bar of 2 lies on the same cells in both
  REQUIRE(saveAlong(p, {{0, 3, 2}, {3, 1, 0}}) == std::vector<bool>{true, true});
  for (const unsigned int limit : {2U, 3U}) {
    const SwapGroups swaps = swapsOf(p, pr, limit);
    CHECK(numbered(swaps.groups) == Groups{{1, 2}});
    CHECK(linkOf(swaps, 2) == SwapLink{1, 0, 0, false, {1, 2}});
    checkAgainstCells(p, pr, {limit});
  }

  // [22][22][1] and [1][22][22]: no piece lies alike, three differ
  REQUIRE(saveAlong(p, {{0, 2, 4}, {1, 3, 0}}) == std::vector<bool>{true, true});
  CHECK(groupsOf(p, pr, 2) == Groups{{1}, {2}});
  CHECK(groupsOf(p, pr, 3) == Groups{{1, 2}});
  // with the one between them they are one group by two pieces as well:
  // each is like it, though not like the other
  REQUIRE(saveAlong(p, {{0, 2, 4}, {1, 3, 0}, {0, 3, 2}}) == std::vector<bool>{true, true, true});
  const SwapGroups chain = swapsOf(p, pr, 2);
  CHECK(numbered(chain.groups) == Groups{{1, 2, 3}});
  CHECK(linkOf(chain, 3) == SwapLink{2, 0, 0, false, {1, 2}});
  CHECK(linkOf(chain, 2) == SwapLink{1, 2, 0, false, {0, 2}});
  checkAgainstCells(p, pr, {2});
}

TEST_CASE("swaps: a copy of a solution by a turn alone is in its group, with no piece named",
          "[app][swaps]") {
  Puzzle p = stripPuzzle(5, {{2, 2, 2}, {1, 1, 1}});
  Problem& pr = p.getProblem(0);
  // [22][22][1] and [1][22][22]: the strip turned end for end
  REQUIRE(saveAlong(p, {{0, 2, 4}, {1, 3, 0}}) == std::vector<bool>{true, true});
  REQUIRE(solutionSymmetry(p, pr).rotations);
  for (const unsigned int limit : {2U, 3U}) {
    const SwapGroups swaps = swapsOf(p, pr, limit);
    CHECK(numbered(swaps.groups) == Groups{{1, 2}});
    const SwapLink& link = linkOf(swaps, 2);
    CHECK(link.like == 0);
    CHECK(link.turn != 0);
    CHECK_FALSE(link.mirrored);
    CHECK(link.pieces.empty());
    checkAgainstCells(p, pr, {limit});
  }
  // kept apart by a solve that keeps the rotated copies: two solutions
  pr.setSolverOptions(kKeepRotations);
  CHECK(groupsOf(p, pr, 2) == Groups{{1}, {2}});
}

TEST_CASE("swaps: one piece moved where the result leaves room", "[app][swaps]") {
  // a strip of 4 whose last two cells may stay empty: a bar of 2, a bar of 1
  Puzzle p = stripPuzzle(4, {{2, 1, 1}, {1, 1, 1}}, 2);
  Problem& pr = p.getProblem(0);
  REQUIRE(saveAlong(p, {{0, 2}, {0, 3}}) == std::vector<bool>{true, true});
  for (const unsigned int limit : {2U, 3U}) {
    const SwapGroups swaps = swapsOf(p, pr, limit);
    CHECK(numbered(swaps.groups) == Groups{{1, 2}});
    CHECK(linkOf(swaps, 2) == SwapLink{1, 0, 0, false, {1}});
    checkAgainstCells(p, pr, {limit});
  }
}

TEST_CASE("swaps: three pieces rearranged are a group by three, not by two", "[app][swaps]") {
  // bars of 1, 2, 3 and 4 on a strip of 10
  Puzzle p = stripPuzzle(10, {{1, 1, 1}, {2, 1, 1}, {3, 1, 1}, {4, 1, 1}});
  Problem& pr = p.getProblem(0);
  pr.setSolverOptions(kKeepRotations);
  // [1][22][333][4444], [22][333][1][4444] (the first three in a ring),
  // [4444][1][22][333] (every piece elsewhere)
  REQUIRE(saveAlong(p, {{0, 1, 3, 6}, {5, 0, 2, 6}, {4, 5, 7, 0}}) ==
          std::vector<bool>{true, true, true});
  CHECK(groupsOf(p, pr, 2) == Groups{{1}, {2}, {3}});
  const SwapGroups by3 = swapsOf(p, pr, 3);
  CHECK(numbered(by3.groups) == Groups{{1, 2}, {3}});
  CHECK(linkOf(by3, 2) == SwapLink{1, 0, 0, false, {0, 1, 2}});
  checkAgainstCells(p, pr);

  // two of them swapped: by two already
  REQUIRE(saveAlong(p, {{0, 1, 3, 6}, {2, 0, 3, 6}}) == std::vector<bool>{true, true});
  CHECK(groupsOf(p, pr, 2) == Groups{{1, 2}});
  CHECK(linkOf(swapsOf(p, pr, 3), 2) == SwapLink{1, 0, 0, false, {0, 1}});
}

TEST_CASE("swaps: a piece placed in one solution and left out of the other never links them",
          "[app][swaps]") {
  // a strip of 3: a bar of 2 from either of two parts (each 0 or 1 of
  // them), and a bar of 1
  Puzzle p = stripPuzzle(3, {{2, 1, 0}, {2, 1, 0}, {1, 1, 1}});
  Problem& pr = p.getProblem(0);
  pr.setSolverOptions(kKeepRotations);
  // [AA][1], [BB][1] (the same cells filled, by the other part's bar) and
  // [1][AA] (the first with its two pieces swapped)
  REQUIRE(saveAlong(p, {{0, -1, 2}, {-1, 0, 2}, {1, -1, 0}}) ==
          std::vector<bool>{true, true, true});
  for (const unsigned int limit : {2U, 3U}) {
    CHECK(groupsOf(p, pr, limit) == Groups{{1, 3}, {2}});
    checkAgainstCells(p, pr, {limit});
  }
  // and under the turns: [BB][1] is like no turn of the others either
  pr.setSolverOptions({});
  REQUIRE(solutionSymmetry(p, pr).rotations);
  for (const unsigned int limit : {2U, 3U}) {
    CHECK(groupsOf(p, pr, limit) == Groups{{1, 3}, {2}});
  }
}

TEST_CASE("swaps: a solution that no longer fits its pieces stays alone", "[app][swaps]") {
  Puzzle p = stripPuzzle(5, {{2, 2, 2}, {1, 1, 1}});
  Problem& pr = p.getProblem(0);
  pr.setSolverOptions(kKeepRotations);
  // [22][22][1]; the same with one bar of 2 a cell lower, onto the other
  // (one piece moved, were it a solution); [22][1][22]
  REQUIRE(saveAlong(p, {{0, 2, 4}, {0, 1, 4}, {0, 3, 2}}) == std::vector<bool>{true, false, true});
  for (const unsigned int limit : {2U, 3U}) {
    const SwapGroups swaps = swapsOf(p, pr, limit);
    CHECK(numbered(swaps.groups) == Groups{{1, 3}, {2}});
    CHECK(linkOf(swaps, 3).like == 0);
  }
  // a list of nothing else
  REQUIRE(saveAlong(p, {{0, 1, 4}, {0, 1, 3}}) == std::vector<bool>{false, false});
  CHECK(groupsOf(p, pr, 3) == Groups{{1}, {2}});
}

TEST_CASE("swaps: an empty list, one solution, and the limits that are refused", "[app][swaps]") {
  Puzzle p = stripPuzzle(5, {{2, 2, 2}, {1, 1, 1}});
  Problem& pr = p.getProblem(0);
  for (const unsigned int limit : {2U, 3U}) {
    const SwapGroups none = swapsOf(p, pr, limit);
    CHECK(none.groups.empty());
    CHECK(none.removed.empty());
  }
  REQUIRE(saveAlong(p, {{0, 2, 4}}) == std::vector<bool>{true});
  for (const unsigned int limit : {2U, 3U}) {
    const SwapGroups one = swapsOf(p, pr, limit);
    CHECK(numbered(one.groups) == Groups{{1}});
    CHECK(one.removed.empty());
  }
  for (const unsigned int limit : {0U, 1U, 4U, 9U}) {
    const Result<SwapGroups> r = findSwaps(p, pr, limit);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().code == Errc::InvalidArgument);
  }
  // a problem without a result: nothing says where its pieces lie
  Puzzle bare{GridType{GridKind::Bricks}};
  const Problem& empty = bare.getProblem(bare.addProblem());
  REQUIRE_FALSE(empty.resultValid());
  CHECK(swapsOf(bare, empty, 2).groups.empty());
  CHECK(swapComparisons(bare, empty, 2) == 0);
}

TEST_CASE("swaps: a sliding puzzle's solutions are each alone", "[app][swaps]") {
  // its solutions are told by their moves, not by a layout: the same start
  // saved three times is three groups
  Puzzle p = loadFixture("test_sliding_solver.xmpuzzle");
  Problem& pr = p.getProblem(0);
  REQUIRE(pr.getNumberOfSavedSolutions() == 1);
  const Assembly start = pr.getSavedSolution(0).getAssembly();
  saveAll(pr, {start, start, start});
  REQUIRE(pr.getNumberOfSavedSolutions() == 3);
  for (const unsigned int limit : {2U, 3U}) {
    const SwapGroups swaps = swapsOf(p, pr, limit);
    CHECK(numbered(swaps.groups) == Groups{{1}, {2}, {3}});
    CHECK(swaps.removed.empty());
  }
  CHECK(swapComparisons(p, pr, 3) == 0);
  // (the forms of such a solution: its start layout, under no turn)
  SolutionKeyer keyer(p, pr, solutionSymmetry(p, pr));
  REQUIRE(keyer.turns() == std::vector<SolutionTurn>{SolutionTurn{0, false}});
  const PieceForms forms = keyer.pieceForms(pr.getSavedSolution(0));
  REQUIRE(forms.size() == 1);
  REQUIRE(forms.front().has_value());
  std::size_t placed = 0;
  for (unsigned int i = 0; i < start.placementCount(); i++) {
    placed += start.isPlaced(i) ? 1U : 0U;
  }
  CHECK(placed > 0);
  CHECK(forms.front()->placed.size() == placed);
}

TEST_CASE("swaps: a flat puzzle turned over is its mirror image, with mirrors kept too",
          "[app][swaps][solve]") {
  // A board of 4 x 2 cells, one layer, and two L pieces of four cells. It
  // has one layout and that layout's mirror image (the pieces turned over
  // into J's); the board turned over takes one to the other, and that is a
  // rotation of the grid. So a solve keeps one of the two even with mirror
  // images kept, and the swaps follow it: with keepMirrors stored the
  // turns are still the ones that mirror a flat layout.
  Puzzle p{GridType{GridKind::Bricks}};
  const unsigned int board = p.addShape(4, 2, 1);
  p.getShape(board).setAll(Voxel::kFilled);
  const unsigned int ell = p.addShape(3, 2, 1);
  for (const unsigned int x : {0U, 1U, 2U}) {
    p.getShape(ell).setState(x, 0, 0, Voxel::kFilled);
  }
  p.getShape(ell).setState(0, 1, 0, Voxel::kFilled);
  Problem& pr = p.getProblem(p.addProblem());
  pr.setResultId(p, board);
  pr.setShapeMaximum(p, ell, 2);
  pr.setShapeMinimum(p, ell, 2);

  const auto solve = [&](bool keepMirrors, bool keepRotations) {
    MatrixOptions o;
    o.keepMirrors = keepMirrors;
    o.keepRotations = keepRotations;
    std::unique_ptr<Assembler> a = makeAssembler(p, pr, SolverType::Classic);
    REQUIRE(a->createMatrix(o, StopToken()) == AssemblerError::None);
    (void)a->reduce(StopToken{});
    std::vector<Assembly> out;
    (void)a->assemble(
        [&out](Assembly found) {
          out.push_back(std::move(found));
          return true;
        },
        searchOptions(1, nullptr), StopToken{});
    return out;
  };
  CHECK(solve(false, false).size() == 1);
  CHECK(solve(true, false).size() == 1);
  // every copy: the two layouts, each named in several ways by its turns
  const std::vector<Assembly> copies = solve(false, true);
  REQUIRE(copies.size() >= 2);
  saveAll(pr, copies);
  CellLayouts cells(p, pr);
  std::set<std::vector<std::pair<unsigned int, unsigned int>>> layouts;
  for (const Assembly& a : copies) {
    std::vector<std::pair<unsigned int, unsigned int>> layout;
    for (const CellPiece& piece : cells.of(a).placed) {
      layout.emplace_back(piece.part, piece.cells);
    }
    layouts.insert(layout);
  }
  CHECK(layouts.size() == 2);

  for (const auto& stored : {std::map<std::string, std::string>{}, kKeepMirrors}) {
    pr.setSolverOptions(stored);
    REQUIRE(solutionSymmetry(p, pr).rotations);
    const SwapGroups swaps = swapsOf(p, pr, 2);
    CHECK(swaps.groups.size() == 1);
    for (const SwapLink& link : swaps.removed) {
      CHECK(link.like == 0);
      CHECK(link.pieces.empty());
    }
    checkAgainstCells(p, pr, {2});
  }
}

// ---- beside the comparison without a hash --------------------------------------------

TEST_CASE("swaps: the bevel fixture's groups and links by the pieces' cells, in any order",
          "[app][swaps]") {
  Puzzle p = loadFixture(kBevel);
  Problem& pr = p.getProblem(0);
  SECTION("keepMirrors stored") {
    pr.setSolverOptions(kKeepMirrors);
    checkAgainstCells(p, pr);
  }
  SECTION("keepRotations stored") {
    pr.setSolverOptions(kKeepRotations);
    checkAgainstCells(p, pr);
  }
  SECTION("as stored, and the list shuffled") {
    checkAgainstCells(p, pr);
    const std::vector<Assembly> list = savedAssemblies(pr);
    std::vector<unsigned int> order(list.size());
    std::iota(order.begin(), order.end(), 0U);
    std::mt19937 rng(20261212);
    std::shuffle(order.begin(), order.end(), rng);
    REQUIRE_FALSE(std::ranges::is_sorted(order));
    std::vector<Assembly> shuffled;
    for (const unsigned int s : order) {
      shuffled.push_back(list[s]);
    }
    std::vector<Groups> before;
    for (const unsigned int limit : {2U, 3U}) {
      before.push_back(swapsOf(p, pr, limit).groups);
      std::ranges::sort(before.back());
    }
    saveAll(pr, shuffled);
    checkAgainstCells(p, pr);
    // the same groups of the same solutions (each by its place in the
    // list as it was)
    for (const unsigned int limit : {2U, 3U}) {
      Groups after = swapsOf(p, pr, limit).groups;
      for (std::vector<unsigned int>& group : after) {
        for (unsigned int& s : group) {
          s = order[s];
        }
        std::ranges::sort(group);
      }
      std::ranges::sort(after);
      CHECK(after == before[limit - 2]);
    }
  }
}

TEST_CASE("swaps: other grids' saved solutions by the pieces' cells", "[app][swaps]") {
  // lists with mirror twins among the pieces, on the grids of the fixtures
  // that have several solutions saved
  struct Case {
    const char* file;
    unsigned int problem;
    unsigned int solutions;
  };
  for (const Case& c : {Case{"PiecesOfEight.xmpuzzle", 2, 43}, Case{"HexSticks.xmpuzzle", 0, 33},
                        Case{"PiecesOfEight.xmpuzzle", 4, 20}, Case{"BallRoom_solved.xmpuzzle", 2, 3},
                        Case{"new-grids/HexSlab.xmpuzzle", 0, 2},
                        Case{"new-grids/CairoSlab.xmpuzzle", 0, 4}}) {
    CAPTURE(c.file, c.problem);
    const Puzzle p = loadFixture(c.file);
    const Problem& pr = p.getProblem(c.problem);
    REQUIRE(pr.getNumberOfSavedSolutions() == c.solutions);
    checkAgainstCells(p, pr);
  }
}

// ---- the pieces' forms ---------------------------------------------------------------

TEST_CASE("swaps: the pieces' forms differ exactly where their cells do, turn by turn",
          "[app][swaps][merge]") {
  // SolutionKeyer::pieceForms beside the cells: for every two solutions
  // and every turn, the pieces of the one whose form no piece of the other
  // turned has are the pieces whose cells none has; and turns() names the
  // transformation that turns the whole assembly so.
  struct Case {
    const char* file;
    unsigned int problem;
  };
  for (const Case& c : {Case{kBevel, 0}, Case{"PiecesOfEight.xmpuzzle", 4},
                        Case{"HexSticks.xmpuzzle", 0}, Case{"new-grids/CairoSlab.xmpuzzle", 0}}) {
    CAPTURE(c.file, c.problem);
    const Puzzle p = loadFixture(c.file);
    const Problem& pr = p.getProblem(c.problem);
    const SolutionSymmetry symmetry = solutionSymmetry(p, pr);
    SolutionKeyer keyer(p, pr, symmetry);
    REQUIRE(keyer.symmetry() == symmetry);
    const SavedLayouts saved = savedLayouts(p, pr);
    const std::vector<SolutionTurn> turns = keyer.turns();
    // the same turns, the keyer's in its own order
    REQUIRE(turns.size() == saved.turns.list.size());
    REQUIRE(turns.front() == SolutionTurn{0, false});
    const unsigned int plain = p.getGridType().getSymmetries().getNumTransformations();
    std::vector<std::size_t> cellsTurn;
    for (const SolutionTurn& turn : turns) {
      CHECK(turn.mirror == (turn.transformation >= plain));
      const auto at = std::ranges::find(saved.turns.list, turn.transformation);
      REQUIRE(at != saved.turns.list.end());
      cellsTurn.push_back(static_cast<std::size_t>(at - saved.turns.list.begin()));
    }
    CHECK(std::set<std::size_t>(cellsTurn.begin(), cellsTurn.end()).size() == turns.size());

    const unsigned int n = pr.getNumberOfSavedSolutions();
    std::vector<PieceForms> forms;
    for (unsigned int s = 0; s < n; s++) {
      forms.push_back(keyer.pieceForms(pr.getSavedSolution(s)));
      REQUIRE(forms.back().size() == turns.size());
      REQUIRE(forms.back().front().has_value());
      for (std::size_t t = 0; t < turns.size(); t++) {
        CHECK(forms.back()[t].has_value() == saved.turned[s][cellsTurn[t]].has_value());
      }
    }
    // the pieces of `a` whose (part, form) no piece of `b` has
    const auto byForm = [](const TurnedPieces& a, const TurnedPieces& b) {
      std::multiset<std::pair<unsigned int, MergeKey>> others;
      for (const PieceForm& f : b.placed) {
        others.emplace(f.part, f.form);
      }
      std::vector<unsigned int> out;
      for (const PieceForm& f : a.placed) {
        const auto it = others.find({f.part, f.form});
        if (it == others.end()) {
          out.push_back(f.piece);
        } else {
          others.erase(it);
        }
      }
      std::ranges::sort(out);
      return out;
    };
    std::size_t compared = 0;
    for (unsigned int i = 0; i < n; i++) {
      for (unsigned int j = 0; j < n; j++) {
        for (std::size_t t = 0; t < turns.size(); t++) {
          if (!forms[j][t] || !saved.turned[j][cellsTurn[t]]) {
            continue;
          }
          const std::optional<std::vector<unsigned int>> byCells =
              differing(saved.own[i], *saved.turned[j][cellsTurn[t]]);
          // (none: the two leave out other pieces)
          const bool samePieces = forms[i].front()->unplaced == forms[j][t]->unplaced;
          if (samePieces != byCells.has_value() ||
              (byCells && byForm(*forms[i].front(), *forms[j][t]) != *byCells)) {
            FAIL_CHECK("solutions " << i << " and " << j << " under turn " << t);
          }
          compared++;
        }
      }
    }
    CHECK(compared >= std::size_t{n} * n);
  }
}

TEST_CASE("swaps: pieces that are not the problem's have no forms", "[app][swaps][merge]") {
  Puzzle p = stripPuzzle(5, {{2, 2, 2}, {1, 1, 1}});
  const Problem& pr = p.getProblem(0);
  SolutionKeyer keyer(p, pr, solutionSymmetry(p, pr));
  const std::size_t turns = keyer.turns().size();
  REQUIRE(turns > 1);
  const auto formsOf = [&](const Assembly& a) { return keyer.pieceForms(Solution(Assembly(a), 0)); };
  // a solution: every turn of the strip gives one, the pieces in their order
  const PieceForms whole = formsOf(along(p, {0, 2, 4}));
  REQUIRE(whole.size() == turns);
  for (const std::optional<TurnedPieces>& turned : whole) {
    REQUIRE(turned.has_value());
    REQUIRE(turned->placed.size() == 3);
    CHECK(turned->unplaced == std::vector<unsigned int>{0, 0});
    for (unsigned int i = 0; i < 3; i++) {
      CHECK(turned->placed[i].piece == i);
      CHECK(turned->placed[i].part == (i < 2 ? 0U : 1U));
    }
  }
  // a piece left out is counted with its part
  const PieceForms partly = formsOf(along(p, {0, -1, 4}));
  REQUIRE(partly.front().has_value());
  CHECK(partly.front()->placed.size() == 2);
  CHECK(partly.front()->unplaced == std::vector<unsigned int>{1, 0});
  // another number of placements, or an orientation the grid has not
  Assembly odd(p.getGridType());
  odd.addRawPlacement(Placement{200, 0, 0, 0});
  odd.addPlacement(0, 2, 0, 0);
  odd.addPlacement(0, 4, 0, 0);
  for (const Assembly& a : {along(p, {0, 2}), odd}) {
    const PieceForms none = formsOf(a);
    REQUIRE(none.size() == turns);
    for (const std::optional<TurnedPieces>& turned : none) {
      CHECK_FALSE(turned.has_value());
    }
  }
}

// ---- the hash, the stop, the progress ------------------------------------------------

TEST_CASE("swaps: hash values that collide change nothing", "[app][swaps]") {
  // every pair the hash brings together is compared piece by piece: with
  // the values cut to a few bits, or to none, the answer is the same
  Puzzle p = loadFixture(kBevel);
  Problem& pr = p.getProblem(0);
  for (const unsigned int limit : {2U, 3U}) {
    const SwapGroups whole = swapsOf(p, pr, limit);
    const Result<SwapGroups> cut = app::detail::findSwapsHashed(p, pr, limit, 0x1F, {}, {});
    REQUIRE(cut.has_value());
    CHECK(cut->groups == whole.groups);
    CHECK(cut->removed == whole.removed);
  }
  // no bit at all: every solution of the list shares every key
  const std::vector<Assembly> list = savedAssemblies(pr);
  saveAll(pr, std::vector<Assembly>(list.begin(), list.begin() + 16));
  const SwapGroups few = swapsOf(p, pr, 2);
  CHECK(few.groups.size() > 1);
  const Result<SwapGroups> blind = app::detail::findSwapsHashed(p, pr, 2, 0, {}, {});
  REQUIRE(blind.has_value());
  CHECK(blind->groups == few.groups);
  CHECK(blind->removed == few.removed);

  // a piece left out, with every hash value the same: still never a link
  Puzzle strip = stripPuzzle(3, {{2, 1, 0}, {2, 1, 0}, {1, 1, 1}});
  REQUIRE(saveAlong(strip, {{0, -1, 2}, {-1, 0, 2}, {1, -1, 0}}) ==
          std::vector<bool>{true, true, true});
  for (const unsigned int limit : {2U, 3U}) {
    const Result<SwapGroups> r =
        app::detail::findSwapsHashed(strip, strip.getProblem(0), limit, 0, {}, {});
    REQUIRE(r.has_value());
    CHECK(numbered(r->groups) == Groups{{1, 3}, {2}});
  }
}

TEST_CASE("swaps: a stopped comparison gives an error and no groups", "[app][swaps]") {
  const Puzzle p = loadFixture(kBevel);
  const Problem& pr = p.getProblem(0);
  // stopped before it starts
  StopSource before;
  before.request(StopKind::Abort);
  for (const unsigned int limit : {2U, 3U}) {
    const Result<SwapGroups> r = findSwaps(p, pr, limit, before.token());
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().code == Errc::InvalidState);
  }
  // stopped on the way, at each place it tells how far it is
  for (int stopAt = 1; stopAt <= 43; stopAt += 6) {
    StopSource during;
    int told = 0;
    const Result<SwapGroups> r = findSwaps(p, pr, 3, during.token(), [&](double) {
      if (++told == stopAt) {
        during.request(StopKind::Pause);
      }
    });
    CAPTURE(stopAt);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().code == Errc::InvalidState);
    // (it stops at the next solution: told no further)
    CHECK(told == stopAt);
  }
  // a limit that is refused is refused first
  CHECK(findSwaps(p, pr, 5, before.token()).error().code == Errc::InvalidArgument);
}

TEST_CASE("swaps: the progress rises to 1, and the work is counted", "[app][swaps]") {
  Puzzle p = loadFixture(kBevel);
  Problem& pr = p.getProblem(0);
  std::vector<double> told;
  const Result<SwapGroups> r =
      findSwaps(p, pr, 2, {}, [&told](double done) { told.push_back(done); });
  REQUIRE(r.has_value());
  REQUIRE(told.size() >= 10);
  CHECK(told.front() > 0);
  CHECK(std::ranges::is_sorted(told));
  CHECK(told.back() == 1.0);
  CHECK(r->groups == swapsOf(p, pr, 2).groups);

  // 43 solutions, 9 pieces (9 + 36 sets of one or two, 84 more of three),
  // the result's 8 rotations and as many mirrors
  REQUIRE(SolutionKeyer(p, pr, solutionSymmetry(p, pr)).turns().size() == 16);
  CHECK(swapComparisons(p, pr, 2) == 43.0 * 16 * 45);
  CHECK(swapComparisons(p, pr, 3) == 43.0 * 16 * 129);
  pr.setSolverOptions(kKeepMirrors);
  CHECK(swapComparisons(p, pr, 2) == 43.0 * 8 * 45);
  pr.setSolverOptions(kKeepRotations);
  CHECK(swapComparisons(p, pr, 3) == 43.0 * 129);
}

// ---- a long made-up list (Audit A) ---------------------------------------------------

namespace {

// A box to be filled with slabs laid across it: the result is 2 x 2 cells
// across and as long (along x) as the slabs are thick together; each slab
// is a part of its own, so every order of the slabs along the box is a
// solution, and two slabs trading places move the ones between them unless
// they are as thick as each other. The box has 8 rotations and as many
// mirrors, and every slab is its own mirror image: 16 turns. Shape 0 is
// the box, the slabs follow; every hotspot is at the low corner.
Puzzle slabPuzzle(const std::vector<unsigned int>& thick) {
  Puzzle p{GridType{GridKind::Bricks}};
  const unsigned int length = std::accumulate(thick.begin(), thick.end(), 0U);
  const unsigned int box = p.addShape(length, 2, 2);
  p.getShape(box).setAll(Voxel::kFilled);
  Problem& pr = p.getProblem(p.addProblem());
  pr.setResultId(p, box);
  for (const unsigned int t : thick) {
    const unsigned int id = p.addShape(t, 2, 2);
    p.getShape(id).setAll(Voxel::kFilled);
    pr.setShapeMaximum(p, id, 1);
    pr.setShapeMinimum(p, id, 1);
  }
  return p;
}

// The slabs laid in `order` from the box's low end (order[k]: the slab at
// place k).
Assembly slabsInOrder(const Puzzle& p, const std::vector<unsigned int>& thick,
                      const std::vector<unsigned int>& order) {
  std::vector<int> at(thick.size(), 0);
  int x = 0;
  for (const unsigned int slab : order) {
    at[slab] = x;
    x += static_cast<int>(thick[slab]);
  }
  Assembly a(p.getGridType());
  for (const int low : at) {
    a.addPlacement(0, low, 0, 0);
  }
  return a;
}

// `count` orders of `slabs` slabs, no two the same: `bases` orders at
// random, and from each a walk of small changes (two neighbors swapped,
// three neighbors in a ring, any two slabs swapped), so that the list has
// groups, chains and lone solutions. The same list wherever it is made (no
// distribution of the library's).
std::vector<std::vector<unsigned int>> slabOrders(unsigned int slabs, std::size_t count,
                                                  std::size_t bases, std::mt19937& rng) {
  const auto below = [&rng](unsigned int n) { return static_cast<unsigned int>(rng() % n); };
  std::set<std::vector<unsigned int>> seen;
  std::vector<std::vector<unsigned int>> out;
  std::vector<unsigned int> order(slabs);
  while (out.size() < count) {
    if (out.size() % ((count + bases - 1) / bases) == 0) {
      std::iota(order.begin(), order.end(), 0U);
      for (unsigned int k = slabs - 1; k > 0; k--) {
        std::swap(order[k], order[below(k + 1)]);
      }
    } else {
      const unsigned int kind = below(10);
      if (kind < 6) {
        const unsigned int k = below(slabs - 1);
        std::swap(order[k], order[k + 1]);
      } else if (kind < 9) {
        const unsigned int k = below(slabs - 2);
        std::rotate(order.begin() + k, order.begin() + k + 1, order.begin() + k + 3);
      } else {
        const unsigned int a = below(slabs);
        const unsigned int b = below(slabs);
        std::swap(order[a], order[b]);
      }
    }
    if (seen.insert(order).second) {
      out.push_back(order);
    }
  }
  return out;
}

// Slabs 1 to 4 cells thick, `slabs` of them.
std::vector<unsigned int> slabThicknesses(unsigned int slabs) {
  std::vector<unsigned int> thick;
  for (unsigned int k = 0; k < slabs; k++) {
    thick.push_back(k % 4 + 1);
  }
  return thick;
}

// The slab puzzle with `count` made-up solutions saved (slabOrders).
Puzzle slabList(unsigned int slabs, std::size_t count, std::size_t bases, unsigned int seed) {
  const std::vector<unsigned int> thick = slabThicknesses(slabs);
  Puzzle p = slabPuzzle(thick);
  std::mt19937 rng(seed);
  std::vector<Assembly> list;
  for (const std::vector<unsigned int>& order : slabOrders(slabs, count, bases, rng)) {
    list.push_back(slabsInOrder(p, thick, order));
  }
  saveAll(p.getProblem(0), list);
  return p;
}

}  // namespace

TEST_CASE("swaps: a made-up list of 20 slabs in a box, by the pieces' cells", "[app][swaps]") {
  // the cube grid with mirrors and many pieces, which no fixture's saved
  // list has: 20 parts, 16 turns, and among the solutions some that are
  // another one turned end for end with two slabs swapped
  const std::vector<unsigned int> thick = slabThicknesses(20);
  Puzzle p = slabPuzzle(thick);
  Problem& pr = p.getProblem(0);
  REQUIRE(solutionSymmetry(p, pr) == SolutionSymmetry{true, true});
  REQUIRE(SolutionKeyer(p, pr, solutionSymmetry(p, pr)).turns().size() == 16);
  std::mt19937 rng(65);
  std::vector<std::vector<unsigned int>> orders = slabOrders(20, 50, 5, rng);
  for (const std::size_t from : {std::size_t{3}, std::size_t{20}, std::size_t{41}}) {
    std::vector<unsigned int> turned(orders[from].rbegin(), orders[from].rend());
    std::swap(turned[5], turned[6]);
    orders.push_back(std::move(turned));
  }
  std::vector<Assembly> list;
  for (const std::vector<unsigned int>& order : orders) {
    list.push_back(slabsInOrder(p, thick, order));
  }
  saveAll(pr, list);
  SolutionKeyer keyer(p, pr, SolutionSymmetry{});
  for (unsigned int s = 0; s < pr.getNumberOfSavedSolutions(); s++) {
    REQUIRE(keyer.fits(pr.getSavedSolution(s)));
  }
  checkAgainstCells(p, pr);
  // groups, chains and lone solutions, and the turned ones in their groups
  const SwapGroups by2 = swapsOf(p, pr, 2);
  const SwapGroups by3 = swapsOf(p, pr, 3);
  CHECK(by2.groups.size() > by3.groups.size());
  CHECK(by3.groups.size() >= 5);
  CHECK(by2.groups.size() < 53);
  for (const unsigned int number : {51U, 52U, 53U}) {
    const SwapLink& link = linkOf(by2, number);
    CHECK(link.turn != 0);
    // (none where the list holds the solution it is a turned copy of)
    CHECK(link.pieces.size() <= 2);
  }
  // and with the hash values cut to three bits: the sets of pieces of many
  // solutions that are not alike share a key
  const Result<SwapGroups> cut = app::detail::findSwapsHashed(p, pr, 2, 0x7, {}, {});
  REQUIRE(cut.has_value());
  CHECK(cut->groups == by2.groups);
  CHECK(cut->removed == by2.removed);
}

TEST_CASE("swaps: a flat layout standing on an edge is seen mirrored by its own thin axis",
          "[app][swaps][solve]") {
  // A board of 3 x 2 cells, one layer, for an L of four cells and a domino,
  // with its thin axis along x, then y, then z. Its one layout has four
  // copies: as it is, turned half round in its plane, and the mirror images
  // of the two, which the board's four rotations make of it. Saved together
  // they are one group, each link a turn alone, and seen mirrored exactly where the turn
  // takes the layout to its mirror image in its own plane (from the
  // result's cells, seenMirrored), whichever axis that plane lacks.
  for (const unsigned int thin : {0U, 1U, 2U}) {
    CAPTURE(thin);
    // a cell (u, v) of the plane, as a cell of the grid
    const auto at = [thin](unsigned int u, unsigned int v) {
      return thin == 0   ? std::array<unsigned int, 3>{0, u, v}
             : thin == 1 ? std::array<unsigned int, 3>{u, 0, v}
                         : std::array<unsigned int, 3>{u, v, 0};
    };
    const auto shapeOf = [&at](Puzzle& p, unsigned int us, unsigned int vs) {
      const std::array<unsigned int, 3> last = at(us - 1, vs - 1);
      return p.addShape(last[0] + 1, last[1] + 1, last[2] + 1);
    };
    Puzzle p{GridType{GridKind::Bricks}};
    const unsigned int board = shapeOf(p, 3, 2);
    p.getShape(board).setAll(Voxel::kFilled);
    const unsigned int ell = shapeOf(p, 3, 2);
    for (const auto& [u, v] : {std::pair{0U, 0U}, std::pair{1U, 0U}, std::pair{2U, 0U},
                               std::pair{0U, 1U}}) {
      const std::array<unsigned int, 3> c = at(u, v);
      p.getShape(ell).setState(c[0], c[1], c[2], Voxel::kFilled);
    }
    const unsigned int domino = shapeOf(p, 2, 1);
    p.getShape(domino).setAll(Voxel::kFilled);
    Problem& pr = p.getProblem(p.addProblem());
    pr.setResultId(p, board);
    for (const unsigned int piece : {ell, domino}) {
      pr.setShapeMaximum(p, piece, 1);
      pr.setShapeMinimum(p, piece, 1);
    }

    std::unique_ptr<Assembler> a = makeAssembler(p, pr, SolverType::Classic);
    REQUIRE(a->createMatrix(MatrixOptions{}, StopToken()) == AssemblerError::None);
    (void)a->reduce(StopToken{});
    std::vector<Assembly> copies;
    (void)a->assemble(
        [&copies](Assembly found) {
          copies.push_back(std::move(found));
          return true;
        },
        searchOptions(1, nullptr), StopToken{});
    REQUIRE(copies.size() == 1);
    const unsigned int plain = p.getGridType().getSymmetries().getNumTransformations();
    for (const unsigned char t : turnsOf(p, pr).list) {
      if (t == 0 || t >= plain) {
        continue;
      }
      const std::optional<Assembly> turned = turnedBy(copies.front(), t, p, pr, nullptr);
      REQUIRE(turned.has_value());
      if (std::ranges::find(copies, *turned) == copies.end()) {
        copies.push_back(*turned);
      }
    }
    REQUIRE(copies.size() == 4);
    saveAll(pr, copies);

    const SwapGroups swaps = swapsOf(p, pr, 2);
    REQUIRE(swaps.groups.size() == 1);
    // two of the three others are mirror images of the first, one is it
    // turned in its plane
    unsigned int mirrored = 0;
    for (const SwapLink& link : swaps.removed) {
      CHECK(link.like == 0);
      CHECK(link.pieces.empty());
      mirrored += link.mirrored ? 1U : 0U;
    }
    CHECK(mirrored == 2);
    checkAgainstCells(p, pr, {2});
    // with mirror images kept the solve still drops them (the board turned
    // over is a rotation): the same group
    pr.setSolverOptions(kKeepMirrors);
    CHECK(swapsOf(p, pr, 2).groups.size() == 1);
    checkAgainstCells(p, pr, {2});
  }
}

namespace {

// findSwaps on the problem's list at `limit`, the best of `runs`: printed
// with its work (swapComparisons) and the groups found.
void timeSwaps(const char* what, const Puzzle& p, const Problem& pr, unsigned int limit,
               int runs) {
  const double comparisons = swapComparisons(p, pr, limit);
  double best = 0;
  std::size_t groups = 0;
  for (int run = 0; run < runs; run++) {
    const auto start = std::chrono::steady_clock::now();
    const Result<SwapGroups> r = findSwaps(p, pr, limit);
    const double s =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    REQUIRE(r.has_value());
    groups = r->groups.size();
    best = run == 0 ? s : std::min(best, s);
  }
  std::printf("swaps: %s, limit %u: %u solutions, %.0f comparisons, %zu groups, %.3f s (%.1f ns "
              "a comparison)\n",
              what, limit, pr.getNumberOfSavedSolutions(), comparisons, groups, best,
              best / comparisons * 1e9);
}

}  // namespace

// The time of a long list at both limits, to be run on the release build
// alone (docs/TEST-SUITES.md has the times):
//   build/release/tests/sl_tests "[.bench][swaps-speed]"
// With SHAPELOGIC_SWAPS_BENCH_OUT set, the list is written there as a
// puzzle file (for the engine's job and the command line).
TEST_CASE("swaps: benchmark, 5,000 solutions of 20 pieces", "[.bench][swaps-speed]") {
  const Puzzle p = slabList(20, 5000, 250, 2026);
  const Problem& pr = p.getProblem(0);
  REQUIRE(pr.getNumberOfSavedSolutions() == 5000);
  REQUIRE(SolutionKeyer(p, pr, solutionSymmetry(p, pr)).turns().size() == 16);
  if (const char* out = std::getenv("SHAPELOGIC_SWAPS_BENCH_OUT"); out != nullptr) {
    std::ofstream f(out, std::ios::binary);
    f << io::writePuzzle(p);
    REQUIRE(f.good());
  }
  for (const unsigned int limit : {2U, 3U}) {
    // above the bound: the engine compares such a list as a job
    CHECK(swapComparisons(p, pr, limit) > kSwapComparisonsInPlace);
    timeSwaps("20 slabs in a box, 16 turns", p, pr, limit, 3);
  }
}

// The same for a list a solve made, whose groups are few and long: a box
// of 2 x 4 x 5 cells filled with 20 dominoes (one part, 8 turns), all its
// 83,442 assemblies, and the first 5,952 of them, the longest list of it
// the engine compares in its reply by two pieces (10 million comparisons).
TEST_CASE("swaps: benchmark, a box of dominoes", "[.bench][swaps-speed]") {
  Puzzle p{GridType{GridKind::Bricks}};
  const unsigned int box = p.addShape(2, 4, 5);
  p.getShape(box).setAll(Voxel::kFilled);
  const unsigned int domino = p.addShape(2, 1, 1);
  p.getShape(domino).setAll(Voxel::kFilled);
  Problem& pr = p.getProblem(p.addProblem());
  pr.setResultId(p, box);
  pr.setShapeMaximum(p, domino, 20);
  pr.setShapeMinimum(p, domino, 20);
  std::vector<Assembly> all;
  {
    std::unique_ptr<Assembler> a = makeAssembler(p, pr, SolverType::Classic);
    REQUIRE(a->createMatrix(MatrixOptions{}, StopToken()) == AssemblerError::None);
    (void)a->reduce(StopToken{});
    (void)a->assemble(
        [&all](Assembly found) {
          all.push_back(std::move(found));
          return true;
        },
        searchOptions(1, nullptr), StopToken{});
  }
  REQUIRE(all.size() == 83442);
  saveAll(pr, std::vector<Assembly>(all.begin(), all.begin() + 5952));
  REQUIRE(swapComparisons(p, pr, 2) <= kSwapComparisonsInPlace);
  timeSwaps("dominoes, in the reply", p, pr, 2, 3);
  saveAll(pr, all);
  for (const unsigned int limit : {2U, 3U}) {
    timeSwaps("dominoes, every assembly", p, pr, limit, 1);
  }
}
