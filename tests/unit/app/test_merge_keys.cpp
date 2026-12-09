// SPDX-License-Identifier: GPL-3.0-or-later
// The solution key of a merge (app/merge_keys.h). On every grid the keys
// tell a solver's solutions apart as the solver does: what a solve keeps
// has keys of its own, what it drops as a rotated or mirrored copy has the
// key of the one it keeps, and the key is the smallest form over the
// solution turned by Assembly::transform, worked out here beside it. Then
// the pieces of a part changing places, the stored Solver settings and what
// a saved list bears out, a piece's look, hotspots moved and solutions
// rebased, sliding and stacking paths, solutions that no longer fit, and
// the budget.
#include "app_test_helpers.h"
#include "../model/model_test_helpers.h"
#include "../scratch_dir.h"
#include "../solve/solve_test_helpers.h"
#include "change_fixtures.h"

#include "shapelogic/app/document.h"
#include "shapelogic/app/merge.h"
#include "shapelogic/app/merge_keys.h"
#include "shapelogic/app/solve_setup.h"
#include "shapelogic/base/clone_ptr.h"
#include "shapelogic/grid/grid_type.h"
#include "shapelogic/grid/symmetries.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/model/assembly.h"
#include "shapelogic/model/disassembly.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/solution.h"
#include "shapelogic/solve/assembler.h"
#include "shapelogic/solve/disassembler.h"
#include "shapelogic/solve/matrix_build.h"
#include "shapelogic/solve/solve_session.h"
#include "shapelogic/solve/solver_type.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace sl;
using namespace sl::app;
using namespace sl::test;

namespace {

using Keys = std::vector<MergeKey>;

constexpr SolutionSymmetry kAsIs{};
constexpr SolutionSymmetry kRotations{true, false};
constexpr SolutionSymmetry kMirrors{true, true};

MatrixOptions keeping(bool mirrors, bool rotations) {
  MatrixOptions o;
  o.keepMirrors = mirrors;
  o.keepRotations = rotations;
  return o;
}

// Every assembly a solve of the problem gives with these settings, on the
// model alone: the shapes' hotspots stay where they are.
std::vector<Assembly> assembliesOf(const Puzzle& p, const Problem& pr,
                                   const MatrixOptions& o = {}) {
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
}

Solution solutionOf(const Assembly& a) { return Solution(Assembly(a), 0); }

Keys keysOf(SolutionKeyer& keyer, const std::vector<Assembly>& list) {
  Keys keys;
  keys.reserve(list.size());
  for (const Assembly& a : list) {
    keys.push_back(keyer.key(solutionOf(a)));
  }
  return keys;
}

std::set<MergeKey> setOf(const Keys& keys) { return {keys.begin(), keys.end()}; }

std::size_t distinct(const Keys& keys) { return setOf(keys).size(); }

bool hasRanges(const Problem& pr) {
  for (unsigned int i = 0; i < pr.getNumberOfParts(); i++) {
    if (pr.getPartMinimum(i) != pr.getPartMaximum(i)) {
      return true;
    }
  }
  return false;
}

// The result's own symmetries: its rotations (the identity first) and its
// mirrors.
struct Turns {
  std::vector<unsigned char> rotations;
  std::vector<unsigned char> mirrors;
};

Turns resultTurns(const Puzzle& p, const Problem& pr) {
  const Symmetries& sym = p.getGridType().getSymmetries();
  const Symmetry own = pr.resultShape(p).selfSymmetries();
  Turns turns;
  for (unsigned int t = 0; t < sym.getNumTransformationsMirror(); t++) {
    if (sym.symmetrieContainsTransformation(own, t)) {
      (t < sym.getNumTransformations() ? turns.rotations : turns.mirrors)
          .push_back(static_cast<unsigned char>(t));
    }
  }
  return turns;
}

// The assembly turned by `t` as the solver turns one; none where the turn
// gives no solution of the problem, which the solver's check leaves out
// (Assembly::smallerUnder: a mirror image with a mirrored piece in it, or
// with the wrong number of pieces of a shape).
std::optional<Assembly> turnedBy(const Assembly& a, unsigned char t, const Puzzle& p,
                                 const Problem& pr, const MirrorInfo* twins) {
  const unsigned int plain = p.getGridType().getSymmetries().getNumTransformations();
  Assembly copy = a;
  if (!copy.transform(t, p, pr, twins)) {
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

// The cells each piece of an assembly lies on, in the result's coordinates,
// as Assembly::createSpace puts them (the piece alone in a space): what a
// solution is, whatever numbers say it.
std::vector<std::string> pieceCells(const Puzzle& p, const Problem& pr, const Assembly& a) {
  std::vector<std::string> out;
  for (unsigned int i = 0; i < a.placementCount(); i++) {
    if (!a.isPlaced(i)) {
      out.emplace_back("-");
      continue;
    }
    Assembly alone(p.getGridType());
    alone.addNonPlacedPieces(0, i);
    alone.addPlacement(a.getTransformation(i), a.getX(i), a.getY(i), a.getZ(i));
    alone.addNonPlacedPieces(i + 1, a.placementCount() - i - 1);
    int ox = 0;
    int oy = 0;
    int oz = 0;
    const std::unique_ptr<Voxel> space = alone.createSpace(p, pr, &ox, &oy, &oz);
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
    out.push_back(std::move(cells));
  }
  return out;
}

// A take-apart tree or a path as text: every node's pieces and every
// state's places, orientations and turn.
std::string treeText(const Separation& t) {
  std::string out = "[";
  for (const unsigned int piece : t.getPieces()) {
    out += std::to_string(piece) + " ";
  }
  for (unsigned int k = 0; k < t.getNumStates(); k++) {
    const State& st = t.getState(k);
    out += "|";
    for (unsigned int i = 0; i < t.getPieceNumber(); i++) {
      out += std::to_string(st.getX(i)) + "," + std::to_string(st.getY(i)) + "," +
             std::to_string(st.getZ(i));
      if (st.hasOrientations()) {
        out += "/" + std::to_string(st.getOrient(i));
      }
      out += ";";
    }
    if (st.isRotationArrival()) {
      out += "r" + std::to_string(st.getRotPiece()) + "@" + std::to_string(st.getRotPivotX()) +
             "," + std::to_string(st.getRotPivotY()) + "," + std::to_string(st.getRotPivotZ()) +
             "a" + std::to_string(st.getRotAxis()) + "s" + std::to_string(st.getRotSense());
    }
  }
  out += " removed " + (t.getRemoved() != nullptr ? treeText(*t.getRemoved()) : "-");
  out += " left " + (t.getLeft() != nullptr ? treeText(*t.getLeft()) : "-");
  return out + "]";
}

// Every shape's hotspot elsewhere, each by another step; on the sphere grid,
// where a hotspot is the place of one of the shape's spheres, at the last
// of them.
void moveHotspots(Puzzle& p) {
  const bool spheres = p.getGridType().getType() == GridKind::Spheres;
  for (unsigned int s = 0; s < p.getNumberOfShapes(); s++) {
    Voxel& v = p.getShape(s);
    if (spheres) {
      for (unsigned int i = v.getXYZ(); i-- > 0;) {
        if (!v.isEmpty(i)) {
          unsigned int x = 0;
          unsigned int y = 0;
          unsigned int z = 0;
          REQUIRE(v.indexToXYZ(i, &x, &y, &z));
          v.setHotspot(static_cast<int>(x), static_cast<int>(y), static_cast<int>(z));
          break;
        }
      }
      continue;
    }
    const int k = static_cast<int>(s);
    v.setHotspot(v.getHx() + 1 + k % 2, v.getHy() - 2, v.getHz() + k % 3);
  }
}

// A sorted copy's placements as text: the pieces of a part in one order,
// whichever of them a solve placed first.
std::string sortedFingerprint(const Problem& pr, const Assembly& a) {
  Assembly copy = a;
  copy.sort(pr);
  return fingerprint(copy);
}

// The problem's saved solutions made the first `upTo` of `list`, as a solve
// leaves them.
void saveAll(Problem& pr, const std::vector<Assembly>& list, std::size_t upTo) {
  pr.removeAllSolutions();
  pr.markSolving();
  for (std::size_t k = 0; k < list.size() && k < upTo; k++) {
    pr.addSolution(Assembly(list[k]), std::uint64_t{k});
  }
  pr.finishedSolving();
}

// The fastest of `runs` runs of f, in milliseconds: a budget is a property
// of the code, and the other tests run beside this one.
template <class F>
double fastestMs(int runs, F&& f) {
  double best = 1e300;
  for (int i = 0; i < runs; i++) {
    const auto from = std::chrono::steady_clock::now();
    f();
    const std::chrono::duration<double, std::milli> took = std::chrono::steady_clock::now() - from;
    best = std::min(best, took.count());
  }
  return best;
}

// The budget is the release build's; a build without the optimizer keys
// some 20 times slower.
#ifdef NDEBUG
constexpr double kSlack = 1.0;
#else
constexpr double kSlack = 20.0;
#endif

// One problem of a fixture, all the ways the solver and the key must agree
// on it.
void checkAgainstSolver(const Puzzle& p, unsigned int index, bool everyRotation) {
  const Problem& pr = p.getProblem(index);
  const SolutionSymmetry symmetry = solutionSymmetry(p, pr);
  REQUIRE(symmetry.rotations);
  SolutionKeyer keyer(p, pr, symmetry);
  SolutionKeyer asIs(p, pr, kAsIs);
  SolutionKeyer turnsOnly(p, pr, kRotations);
  CHECK(keyer.symmetry().mirrors == symmetry.mirrors);
  CHECK(asIs.symmetry() == kAsIs);

  // what the solver keeps apart, the keys keep apart
  const std::vector<Assembly> kept = assembliesOf(p, pr);
  REQUIRE_FALSE(kept.empty());
  const Keys keys = keysOf(keyer, kept);
  const std::set<MergeKey> classes = setOf(keys);
  CHECK(classes.size() == kept.size());
  for (const Assembly& a : kept) {
    CHECK(keyer.fits(solutionOf(a)));
  }

  // what it drops as a mirror image has the key of the one it keeps; the
  // images a solve with mirrors kept gives are apart under the rotations
  // alone, as that solve has them
  const std::vector<Assembly> withMirrors = assembliesOf(p, pr, keeping(true, false));
  CHECK(withMirrors.size() >= kept.size());
  CHECK(distinct(keysOf(turnsOnly, withMirrors)) == withMirrors.size());
  CHECK(setOf(keysOf(keyer, withMirrors)) == classes);
  if (!symmetry.mirrors) {
    // (no mirror image is dropped where the key takes none for the same)
    CHECK(withMirrors.size() == kept.size());
  }
  // Which copy of a solution a solve keeps is the problem's alone to say,
  // whatever the solve drops: the one kept with mirror images dropped is,
  // as it is, one the solve that keeps them holds. (Two lists are read
  // together, commonSymmetry: two solves that kept another copy each of
  // one solution would be taken to hold two solutions.)
  const std::set<MergeKey> keptAsIs = setOf(keysOf(asIs, kept));
  const std::set<MergeKey> mirrorsAsIs = setOf(keysOf(asIs, withMirrors));
  CHECK(keptAsIs.size() == kept.size());
  CHECK(std::ranges::includes(mirrorsAsIs, keptAsIs));
  // and what it drops as a rotated copy
  if (everyRotation) {
    const std::vector<Assembly> all = assembliesOf(p, pr, keeping(false, true));
    CHECK(all.size() >= withMirrors.size());
    CHECK(distinct(keysOf(asIs, all)) == all.size());
    CHECK(setOf(keysOf(keyer, all)) == classes);
    CHECK(std::ranges::includes(setOf(keysOf(asIs, all)), mirrorsAsIs));
  }

  // Each solution turned by each symmetry of its result keeps its key, and
  // the key is the smallest form among those turns: the definition, with
  // the whole assembly turned by Assembly::transform each time.
  const Turns turns = resultTurns(p, pr);
  const std::unique_ptr<MirrorInfo> twins =
      symmetry.mirrors ? mirrorPairs(p, pr, hasRanges(pr)) : nullptr;
  REQUIRE((twins != nullptr) == symmetry.mirrors);
  for (std::size_t k = 0; k < kept.size(); k++) {
    const Assembly& a = kept[k];
    const std::array<MergeKey, 3> levels = keyer.keys(solutionOf(a));
    CHECK(levels[0] == asIs.key(solutionOf(a)));
    CHECK(levels[2] == keys[k]);
    MergeKey smallest = levels[0];
    for (const unsigned char t : turns.rotations) {
      const std::optional<Assembly> turned = turnedBy(a, t, p, pr, nullptr);
      if (!turned) {
        continue;
      }
      CHECK(keyer.key(solutionOf(*turned)) == keys[k]);
      smallest = std::min(smallest, asIs.key(solutionOf(*turned)));
    }
    CHECK(levels[1] == smallest);
    CHECK(turnsOnly.key(solutionOf(a)) == smallest);
    if (twins != nullptr) {
      for (const unsigned char t : turns.mirrors) {
        const std::optional<Assembly> turned = turnedBy(a, t, p, pr, twins.get());
        if (!turned) {
          continue;
        }
        CHECK(keyer.key(solutionOf(*turned)) == keys[k]);
        smallest = std::min(smallest, asIs.key(solutionOf(*turned)));
      }
    }
    CHECK(levels[2] == smallest);

    // two pieces of one part changing places: the same solution (placed or
    // not, a part's pieces are interchangeable)
    unsigned int first = 0;
    for (unsigned int i = 0; i < pr.getNumberOfParts(); i++) {
      const unsigned int n = pr.getPartMaximum(i);
      if (n > 1) {
        Assembly swapped = a;
        swapped.exchangeShape(first, first + n - 1);
        CHECK(keyer.keys(solutionOf(swapped)) == levels);
      }
      first += n;
    }
  }
}

struct Sweep {
  const char* file;
  // Whether the solve that keeps every rotated copy is run too.
  bool everyRotation;
};

Document openBytes(const std::string& bytes) {
  Result<Document> d = Document::openBytes(bytes);
  REQUIRE(d.has_value());
  return std::move(*d);
}

const MergeItem& solutionsItem(const MergePlan& plan) {
  const auto it = std::ranges::find_if(plan.items, [](const MergeItem& item) {
    return item.section == MergeSection::Solutions;
  });
  REQUIRE(it != plan.items.end());
  return *it;
}

// The index of the first cell of `v` that is empty (or, with `filled`, that
// is not).
unsigned int firstCell(const Voxel& v, bool filled) {
  for (unsigned int i = 0; i < v.getXYZ(); i++) {
    if (v.isEmpty(i) != filled) {
      return i;
    }
  }
  FAIL("no such cell");
  return 0;
}

}  // namespace

// ---- the solver's own equivalence, grid by grid -------------------------------------

TEST_CASE("merge keys: the solutions of a solve, on every grid", "[app][merge]") {
  // The assembly grids of web/tests/helpers/fixtures.ts's SWEEP, every
  // problem of each file, and the mirror demo for a problem with piece
  // ranges and mirror twins. (The sweep's last file, the six-piece burrs
  // with 588 solutions of 150 pieces, is the slow case below.)
  static constexpr std::array<Sweep, 9> kSweep{{
      {"CubeInCage.xmpuzzle", true},                 // bricks, a piece without a mirror twin
      {"Bermuda.xmpuzzle", false},                   // triangular prisms (a slow matrix)
      {"BallRoom_solved.xmpuzzle", true},            // spheres
      {"AugmentedSecondStellation.xmpuzzle", true},  // rhombic
      {"FourPieceTetrahedron.xmpuzzle", true},       // tetra-octa
      {"new-grids/HexSlab.xmpuzzle", true},          // hexagonal prisms
      {"new-grids/CairoSlab.xmpuzzle", true},        // cairo prisms
      {"DraculasDentalDesaster.xmpuzzle", true},     // bricks, assembler 0
      {"DemoMirrorParadox.xmpuzzle", true},          // bricks, piece ranges and mirror twins
  }};
  for (const Sweep& sweep : kSweep) {
    const Puzzle p = loadFixture(sweep.file);
    for (unsigned int i = 0; i < p.getNumberOfProblems(); i++) {
      DYNAMIC_SECTION(sweep.file << " problem " << i) {
        checkAgainstSolver(p, i, sweep.everyRotation);
      }
    }
  }
}

TEST_CASE("merge keys: mirror twins and piece ranges, against the solver", "[app][merge]") {
  // A cube of two by two by two, unit cubes (up to eight) and a screw of
  // four cells, which is no mirror image of itself; then its mirror image
  // too, as another shape.
  const auto puzzle = [](bool withTwin, unsigned int twinMinimum) {
    Puzzle p{GridType{GridKind::Bricks}};
    const unsigned int cube = p.addShape(2, 2, 2);
    const unsigned int unit = p.addShape(1, 1, 1);
    const unsigned int screw = p.addShape(2, 2, 2);
    const unsigned int twin = p.addShape(2, 2, 2);
    for (unsigned int i = 0; i < 8; i++) {
      p.getShape(cube).setState(i, Voxel::kFilled);
    }
    p.getShape(unit).setState(0, Voxel::kFilled);
    for (const std::array<unsigned int, 3>& c :
         {std::array<unsigned int, 3>{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {1, 1, 1}}) {
      p.getShape(screw).setState(c[0], c[1], c[2], Voxel::kFilled);
      p.getShape(twin).setState(1 - c[0], c[1], c[2], Voxel::kFilled);
    }
    Problem& pr = p.getProblem(p.addProblem());
    pr.setResultId(p, cube);
    pr.setShapeMaximum(p, unit, 8);
    pr.setShapeMinimum(p, unit, 0);
    pr.setShapeMaximum(p, screw, 1);
    pr.setShapeMinimum(p, screw, 0);
    if (withTwin) {
      pr.setShapeMaximum(p, twin, 1);
      pr.setShapeMinimum(p, twin, twinMinimum);
    }
    return p;
  };

  SECTION("a piece without a twin that an assembly may leave out") {
    // the twins found do all the same (mirrorPairs, even without a
    // partner): the cube of units alone is its own mirror image, the one
    // with the screw has none
    const Puzzle p = puzzle(false, 0);
    const Problem& pr = p.getProblem(0);
    CHECK(mirrorPairs(p, pr, false) == nullptr);
    CHECK(solutionSymmetry(p, pr) == kMirrors);
    CHECK(assembliesOf(p, pr).size() == 2);
    CHECK(assembliesOf(p, pr, keeping(true, false)).size() == 2);
    CHECK(assembliesOf(p, pr, keeping(false, true)).size() == 13);
    checkAgainstSolver(p, 0, true);
  }
  SECTION("the twin among the pieces: the two change places in a mirror image") {
    const Puzzle p = puzzle(true, 0);
    const Problem& pr = p.getProblem(0);
    // the units alone; the screw with four units, which the twin with
    // four units is the mirror image of
    CHECK(solutionSymmetry(p, pr) == kMirrors);
    CHECK(assembliesOf(p, pr).size() == 2);
    CHECK(assembliesOf(p, pr, keeping(true, false)).size() == 3);
    CHECK(assembliesOf(p, pr, keeping(false, true)).size() == 25);
    checkAgainstSolver(p, 0, true);
  }
  SECTION("the twin needed: a mirror image without it is no solution") {
    const Puzzle p = puzzle(true, 1);
    const Problem& pr = p.getProblem(0);
    // the twin with four units: its mirror image has the screw in the
    // twin's place and no twin, so the solve keeps it and drops nothing
    CHECK(solutionSymmetry(p, pr) == kMirrors);
    CHECK(assembliesOf(p, pr).size() == 1);
    CHECK(assembliesOf(p, pr, keeping(true, false)).size() == 1);
    CHECK(assembliesOf(p, pr, keeping(false, true)).size() == 12);
    checkAgainstSolver(p, 0, true);
  }
}

TEST_CASE("merge keys: the solutions of the six-piece burrs' solve", "[app][merge][slow]") {
  // the sweep's check on its largest file: 588 solutions, each turned 24
  // ways, and the 12,597 assemblies of the solve that keeps every copy
  checkAgainstSolver(loadFixture("SolidSixPieceBurrs.xmpuzzle"), 0, true);
}

TEST_CASE("merge keys: the complete check keeps copies the usual solve keeps",
          "[app][merge][slow]") {
  // The piece generator's demo: 928 assemblies, 528 with every rotation of
  // the grid and every shift compared (deepSymmetry), 1,760 with mirror
  // images kept. Whatever a solve drops, what it keeps is as it is among
  // what the solve that drops less keeps (checkAgainstSolver has the same
  // of mirror images and rotated copies on every grid).
  const Puzzle p = loadFixture("DemoPieceGenerator.xmpuzzle");
  const Problem& pr = p.getProblem(0);
  SolutionKeyer asIs(p, pr, kAsIs);
  MatrixOptions complete;
  complete.completeRotations = true;
  const std::set<MergeKey> fewest = setOf(keysOf(asIs, assembliesOf(p, pr, complete)));
  const std::set<MergeKey> usual = setOf(keysOf(asIs, assembliesOf(p, pr)));
  const std::set<MergeKey> mirrors =
      setOf(keysOf(asIs, assembliesOf(p, pr, keeping(true, false))));
  CHECK(fewest.size() == 528);
  CHECK(usual.size() == 928);
  CHECK(mirrors.size() == 1760);
  CHECK(std::ranges::includes(usual, fewest));
  CHECK(std::ranges::includes(mirrors, usual));
}

TEST_CASE("merge keys: pieces of two parts changing places make another solution",
          "[app][merge]") {
  const Puzzle p = loadFixture("CubeInCage.xmpuzzle");
  const Problem& pr = p.getProblem(0);
  const std::vector<Assembly> kept = assembliesOf(p, pr);
  SolutionKeyer keyer(p, pr, solutionSymmetry(p, pr));
  // five parts, one of them of two pieces
  REQUIRE(pr.getNumberOfParts() == 5);
  unsigned int first = 0;
  unsigned int pair = 0;
  for (unsigned int i = 0; i < pr.getNumberOfParts(); i++) {
    if (pr.getPartMaximum(i) == 2) {
      pair = first;
    }
    first += pr.getPartMaximum(i);
  }
  REQUIRE(first == 6);
  const unsigned int other = pair == 0 ? 2 : 0;
  for (const Assembly& a : kept) {
    const MergeKey key = keyer.key(solutionOf(a));
    Assembly within = a;
    within.exchangeShape(pair, pair + 1);
    CHECK(keyer.key(solutionOf(within)) == key);
    Assembly across = a;
    across.exchangeShape(pair, other);
    CHECK(keyer.key(solutionOf(across)) != key);
  }
}

TEST_CASE("merge keys: the saved solutions of every fixture", "[app][merge][slow]") {
  // No file's solutions are taken for stale or for copies of each other:
  // each list has as many keys as solutions, under what the list bears out.
  unsigned int files = 0;
  unsigned int solutions = 0;
  for (const auto& entry : std::filesystem::recursive_directory_iterator("tests/data/puzzles")) {
    if (entry.path().extension() != ".xmpuzzle") {
      continue;
    }
    const Result<Puzzle> loaded = io::loadPuzzle(entry.path());
    if (!loaded) {
      continue;
    }
    files++;
    for (unsigned int i = 0; i < loaded->getNumberOfProblems(); i++) {
      const Problem& pr = loaded->getProblem(i);
      if (pr.getNumberOfSavedSolutions() == 0) {
        continue;
      }
      CAPTURE(entry.path().string(), i);
      const SavedSolutionKeys saved = savedSolutionKeys(*loaded, pr);
      solutions += pr.getNumberOfSavedSolutions();
      CHECK(distinct(saved.under(saved.symmetry)) == pr.getNumberOfSavedSolutions());
      // (one file keeps a solution its pieces do not make: the stale case's)
      const bool keepsStale = entry.path().filename() == "no_assemblies.xmpuzzle";
      CHECK(saved.stale == (keepsStale ? 1U : 0U));
      // and only the original's burrs were saved with more kept than their
      // settings say
      const bool burrs = entry.path().filename() == "SolidSixPieceBurrs.xmpuzzle";
      CHECK((saved.symmetry == solutionSymmetry(*loaded, pr)) == !burrs);
    }
  }
  CHECK(files > 100);
  CHECK(solutions > 4000);
}

// ---- the stored Solver settings, and what a saved list bears out ---------------------

TEST_CASE("merge keys: rotated copies kept are solutions of their own", "[app][merge]") {
  Puzzle p = loadFixture("DemoMirrorParadox.xmpuzzle");
  Problem& pr = p.getProblem(1);
  const std::vector<Assembly> kept = assembliesOf(p, pr);
  const std::vector<Assembly> all = assembliesOf(p, pr, keeping(false, true));
  REQUIRE(kept.size() == 1);
  REQUIRE(all.size() == 48);
  saveAll(pr, all, all.size());

  // as a solve with the usual settings tells them: one solution, 48 times
  CHECK(solutionSymmetry(p, pr) == kMirrors);
  CHECK(distinct(solutionKeys(p, pr, kMirrors)) == 1);
  CHECK(solutionKeys(p, pr, kMirrors).front() ==
        SolutionKeyer(p, pr, kMirrors).key(solutionOf(kept.front())));
  // the list alone says they were kept: no two are taken for one
  CHECK(savedSolutionKeys(p, pr).symmetry == kAsIs);
  CHECK(distinct(solutionKeys(p, pr)) == 48);

  // the setting stored, as the page stores it with the solve
  pr.setSolverOptions({{"keepRotations", "1"}});
  CHECK(solutionSymmetry(p, pr) == kAsIs);
  CHECK(distinct(solutionKeys(p, pr, solutionSymmetry(p, pr))) == 48);
  // stored off: the usual
  pr.setSolverOptions({{"keepRotations", "0"}, {"keepMirrors", "0"}});
  CHECK(solutionSymmetry(p, pr) == kMirrors);

  // one of the copies alone bears nothing out
  saveAll(pr, all, 1);
  CHECK(savedSolutionKeys(p, pr).symmetry == kMirrors);
}

TEST_CASE("merge keys: mirror images, as the solver drops them", "[app][merge]") {
  Puzzle p = loadFixture("DemoMirrorParadox.xmpuzzle");
  Problem& pr = p.getProblem(0);
  const std::vector<Assembly> kept = assembliesOf(p, pr);
  const std::vector<Assembly> both = assembliesOf(p, pr, keeping(true, false));
  REQUIRE(kept.size() == 1);
  REQUIRE(both.size() == 2);

  SECTION("a solution and its mirror image are one, unless mirrors are kept") {
    CHECK(solutionSymmetry(p, pr) == kMirrors);
    SolutionKeyer keyer(p, pr, kMirrors);
    SolutionKeyer turnsOnly(p, pr, kRotations);
    CHECK(keyer.key(solutionOf(both[0])) == keyer.key(solutionOf(both[1])));
    CHECK(turnsOnly.key(solutionOf(both[0])) != turnsOnly.key(solutionOf(both[1])));
    // the one is the other's image: turned by a mirror of the result, the
    // twins changing places
    const Turns turns = resultTurns(p, pr);
    REQUIRE_FALSE(turns.mirrors.empty());
    const std::unique_ptr<MirrorInfo> twins = mirrorPairs(p, pr, hasRanges(pr));
    REQUIRE(twins != nullptr);
    const std::optional<Assembly> image =
        turnedBy(both[0], turns.mirrors.front(), p, pr, twins.get());
    REQUIRE(image.has_value());
    CHECK(turnsOnly.key(solutionOf(*image)) == turnsOnly.key(solutionOf(both[1])));

    pr.setSolverOptions({{"keepMirrors", "1"}});
    CHECK(solutionSymmetry(p, pr) == kRotations);
    saveAll(pr, both, both.size());
    CHECK(distinct(solutionKeys(p, pr, solutionSymmetry(p, pr))) == 2);
  }
  SECTION("a list with both was made with mirrors kept, whatever is stored") {
    saveAll(pr, both, both.size());
    REQUIRE(pr.getSolverOptions().empty());
    const SavedSolutionKeys saved = savedSolutionKeys(p, pr);
    CHECK(saved.symmetry == kRotations);
    CHECK(distinct(saved.under(saved.symmetry)) == 2);
    CHECK(distinct(saved.under(kMirrors)) == 1);
    CHECK(saved.stale == 0);
    // a list with one of them says nothing of it
    saveAll(pr, both, 1);
    CHECK(savedSolutionKeys(p, pr).symmetry == kMirrors);
  }
  SECTION("the original's file of the burrs: saved with mirror images kept") {
    // 314 solutions; a solve with the usual settings finds 179
    const Puzzle burrs = loadFixture("SolidSixPieceBurrs.xmpuzzle");
    const Problem& saved = burrs.getProblem(0);
    REQUIRE(saved.getNumberOfSavedSolutions() == 314);
    REQUIRE(saved.getSolverOptions().empty());
    CHECK(solutionSymmetry(burrs, saved) == kMirrors);
    const SavedSolutionKeys keys = savedSolutionKeys(burrs, saved);
    CHECK(keys.symmetry == kRotations);
    CHECK(distinct(keys.under(kAsIs)) == 314);
    CHECK(distinct(keys.under(kRotations)) == 314);
    CHECK(distinct(keys.under(kMirrors)) == 179);
    CHECK(keys.stale == 0);
  }
}

// ---- two lists read together ------------------------------------------------------------

namespace {

// The keys of the problem's saved solutions made the assemblies of `list`
// at `at`.
SavedSolutionKeys keysOfList(const Puzzle& p, Problem& pr, const std::vector<Assembly>& list,
                             std::initializer_list<std::size_t> at) {
  std::vector<Assembly> chosen;
  for (const std::size_t k : at) {
    chosen.push_back(list.at(k));
  }
  saveAll(pr, chosen, chosen.size());
  return savedSolutionKeys(p, pr);
}

// The copies of the one solution of the mirror demo's second problem, as
// the solve that keeps every copy gives them (48), and which of them are
// the first rotated copy of copy 0 and the first mirror image of it that
// is no rotated copy.
struct Copies {
  std::vector<Assembly> all;
  std::size_t rotated = 0;
  std::size_t mirrored = 0;
};

Copies copiesOf(const Puzzle& p, const Problem& pr) {
  Copies c;
  c.all = assembliesOf(p, pr, keeping(false, true));
  REQUIRE(c.all.size() == 48);
  SolutionKeyer turnsOnly(p, pr, kRotations);
  const MergeKey first = turnsOnly.key(solutionOf(c.all[0]));
  for (std::size_t k = c.all.size() - 1; k > 0; k--) {
    (turnsOnly.key(solutionOf(c.all[k])) == first ? c.rotated : c.mirrored) = k;
  }
  REQUIRE(c.rotated != 0);
  REQUIRE(c.mirrored != 0);
  return c;
}

}  // namespace

TEST_CASE("merge keys: two lists are read together", "[app][merge]") {
  Puzzle p = loadFixture("DemoMirrorParadox.xmpuzzle");

  SECTION("a solution in one list and its mirror image in the other are two") {
    Problem& pr = p.getProblem(0);
    const std::vector<Assembly> kept = assembliesOf(p, pr);
    const std::vector<Assembly> both = assembliesOf(p, pr, keeping(true, false));
    REQUIRE(kept.size() == 1);
    REQUIRE(both.size() == 2);
    REQUIRE(pr.getSolverOptions().empty());
    const SavedSolutionKeys one = keysOfList(p, pr, both, {0});
    const SavedSolutionKeys other = keysOfList(p, pr, both, {1});
    // neither list alone says that mirror images were kept
    CHECK(one.stored == kMirrors);
    CHECK(one.symmetry == kMirrors);
    CHECK(other.symmetry == kMirrors);
    CHECK(one.under(kMirrors) == other.under(kMirrors));
    // together they hold a solution and its mirror image: kept apart
    CHECK(commonSymmetry(one, other) == kRotations);
    CHECK(commonSymmetry(other, one) == kRotations);
    CHECK(one.under(kRotations) != other.under(kRotations));
    // the same solution in both bears nothing out, nor does an empty list
    CHECK(commonSymmetry(one, one) == kMirrors);
    CHECK(commonSymmetry(one, keysOfList(p, pr, both, {})) == kMirrors);
    // a list alone is read as before
    const SavedSolutionKeys pair = keysOfList(p, pr, both, {0, 1});
    CHECK(pair.symmetry == kRotations);
    CHECK(commonSymmetry(pair, pair) == pair.symmetry);
    CHECK(commonSymmetry(pair, one) == kRotations);

    // The solve that drops mirror images keeps one of the two as it is: it
    // is that solution in the one list, and its mirror image in the other.
    const SavedSolutionKeys usual = keysOfList(p, pr, kept, {0});
    const bool first = usual.under(kAsIs) == one.under(kAsIs);
    CHECK((first || usual.under(kAsIs) == other.under(kAsIs)));
    CHECK(commonSymmetry(usual, first ? one : other) == kMirrors);
    CHECK(commonSymmetry(usual, first ? other : one) == kRotations);
    CHECK(commonSymmetry(usual, pair) == kRotations);

    // never more than both problems' settings say
    pr.setSolverOptions({{"keepMirrors", "1"}});
    const SavedSolutionKeys mirrorsStored = keysOfList(p, pr, both, {0});
    CHECK(mirrorsStored.stored == kRotations);
    CHECK(commonSymmetry(mirrorsStored, one) == kRotations);
    CHECK(commonSymmetry(one, mirrorsStored) == kRotations);
    pr.setSolverOptions({{"keepRotations", "1"}});
    const SavedSolutionKeys rotationsStored = keysOfList(p, pr, both, {0});
    CHECK(rotationsStored.stored == kAsIs);
    CHECK(commonSymmetry(rotationsStored, one) == kAsIs);
  }

  SECTION("a solution in one list and a rotated copy in the other are two") {
    Problem& pr = p.getProblem(1);
    REQUIRE(pr.getSolverOptions().empty());
    const Copies copies = copiesOf(p, pr);
    const SavedSolutionKeys one = keysOfList(p, pr, copies.all, {0});
    const SavedSolutionKeys rotated = keysOfList(p, pr, copies.all, {copies.rotated});
    const SavedSolutionKeys mirrored = keysOfList(p, pr, copies.all, {copies.mirrored});
    for (const SavedSolutionKeys* list : {&one, &rotated, &mirrored}) {
      CHECK(list->symmetry == kMirrors);
    }
    CHECK(one.under(kRotations) == rotated.under(kRotations));
    CHECK(one.under(kMirrors) == mirrored.under(kMirrors));
    // a rotated copy: both solves kept rotated copies
    CHECK(commonSymmetry(one, rotated) == kAsIs);
    CHECK(commonSymmetry(rotated, one) == kAsIs);
    // a mirror image that is no rotated copy: mirror images kept, at least
    CHECK(commonSymmetry(one, mirrored) == kRotations);
    CHECK(commonSymmetry(rotated, mirrored) == kRotations);
  }
}

TEST_CASE("merge keys: a solution here and a copy of it there: the merge keeps both, once",
          "[app][merge]") {
  // The mirror demo's second problem, each file with one copy of its one
  // solution: found with every copy kept and no setting stored (as the
  // command line solves), then the lists thinned. Neither list says so
  // alone; a merge that took the two for one would drop a solution that
  // both solves count.
  Puzzle p = loadFixture("DemoMirrorParadox.xmpuzzle");
  Problem& pr = p.getProblem(1);
  const Copies copies = copiesOf(p, pr);
  const auto fileOf = [&](std::size_t copy) {
    (void)keysOfList(p, pr, copies.all, {copy});
    return io::writePuzzle(p);
  };
  // the solutions item of the second problem
  const auto solutionsOf = [](const MergePlan& plan) -> const MergeItem& {
    const auto it = std::ranges::find_if(plan.items, [&](const MergeItem& item) {
      return item.section == MergeSection::Solutions && plan.data[item.key].placeA == 1;
    });
    REQUIRE(it != plan.items.end());
    return *it;
  };
  const auto planOf = [](const Document& a, const Document& b) {
    Result<MergePlan> plan = mergePlan(a, b, "Bob.xmpuzzle");
    REQUIRE(plan.has_value());
    return std::move(*plan);
  };
  const auto savedIn = [](const Document& d) {
    return d.puzzle().getProblem(1).getNumberOfSavedSolutions();
  };
  const bool mirror = GENERATE(false, true);
  CAPTURE(mirror);
  const std::string here = fileOf(0);
  const std::string there = fileOf(mirror ? copies.mirrored : copies.rotated);

  Document a = openBytes(here);
  const Document b = openBytes(there);
  const MergePlan plan = planOf(a, b);
  const MergeItem& item = solutionsOf(plan);
  CHECK(item.status == MergeStatus::Different);
  CHECK(item.choice == MergeChoice::Union);
  CHECK(item.solutions == MergeSolutionCounts{1, 1, 0, 0});
  CHECK(item.detail.starts_with("here 1, there 1; 0 in common"));
  const Result<MergeOutcome> done = a.applyMerge(b, plan, {});
  REQUIRE(done.has_value());
  CHECK(done->changed);
  CHECK(savedIn(a) == 2);
  // this puzzle's list now bears it out alone
  CHECK(savedSolutionKeys(a.puzzle(), a.puzzle().getProblem(1)).symmetry ==
        (mirror ? kRotations : kAsIs));

  // merged again: all of the other file is here, and nothing changes
  const MergePlan again = planOf(a, b);
  CHECK(solutionsOf(again).solutions == MergeSolutionCounts{1, 0, 1, 0});
  const std::uint64_t revision = a.revision();
  const Result<MergeOutcome> second = a.applyMerge(b, again, {});
  REQUIRE(second.has_value());
  CHECK_FALSE(second->changed);
  CHECK(a.revision() == revision);
  CHECK(savedIn(a) == 2);

  // the other way round: the same two solutions
  Document back = openBytes(there);
  const Document a0 = openBytes(here);
  REQUIRE(back.applyMerge(a0, planOf(back, a0), {}).has_value());
  CHECK(savedIn(back) == 2);
  CHECK(solutionsOf(planOf(a, back)).status == MergeStatus::Equal);
  CHECK(solutionsOf(planOf(a, back)).detail == "the same 2 solutions");
  // and through a file
  const Document reread = openBytes(a.saveBytes().value());
  CHECK(solutionsOf(planOf(a, reread)).status == MergeStatus::Equal);
}

TEST_CASE("merge keys: which solutions are one, by the problem", "[app][merge]") {
  // a piece without a mirror twin: no mirror image can be built
  const Puzzle cage = loadFixture("CubeInCage.xmpuzzle");
  CHECK(solutionSymmetry(cage, cage.getProblem(0)) == kRotations);
  // a result that is no mirror image of itself
  const Puzzle slab = loadFixture("new-grids/HexSlab.xmpuzzle");
  CHECK(solutionSymmetry(slab, slab.getProblem(0)) == kRotations);
  CHECK(solutionSymmetry(slab, slab.getProblem(1)) == kMirrors);
  // a tilted tray: its pieces turned over or not (the stored flipPieces)
  const Puzzle tray = loadFixture("tilted/TriplePlay.xmpuzzle");
  REQUIRE(tray.getProblem(0).getSolverOptions().at("flipPieces") == "1");
  REQUIRE(tray.getProblem(1).getSolverOptions().at("flipPieces") == "0");
  CHECK(solutionSymmetry(tray, tray.getProblem(0)) == kMirrors);
  CHECK(solutionSymmetry(tray, tray.getProblem(1)) == kAsIs);
  // sliding and stacking: the board and its marks are fixed
  const Puzzle sliding = loadFixture("test_sliding_solver.xmpuzzle");
  CHECK(solutionSymmetry(sliding, sliding.getProblem(0)) == kAsIs);
  const Puzzle stacking = loadFixture("test_stacking_hanoi.xmpuzzle");
  CHECK(solutionSymmetry(stacking, stacking.getProblem(0)) == kAsIs);
  // a problem without a result
  Puzzle none = cage;
  const unsigned int empty = none.addProblem();
  CHECK(solutionSymmetry(none, none.getProblem(empty)) == kAsIs);

  CHECK(commonSymmetry(kMirrors, kMirrors) == kMirrors);
  CHECK(commonSymmetry(kMirrors, kRotations) == kRotations);
  CHECK(commonSymmetry(kRotations, kMirrors) == kRotations);
  CHECK(commonSymmetry(kMirrors, kAsIs) == kAsIs);
  CHECK(commonSymmetry(kAsIs, kRotations) == kAsIs);
}

// ---- a piece's cells and its look ------------------------------------------------------

TEST_CASE("merge keys: a piece is told by its cells and its look", "[app][merge]") {
  // a rod of two cells that fills a result of two cells
  const auto rodPuzzle = [](bool twoColors) {
    Puzzle p{GridType{GridKind::Bricks}};
    (void)p.addColor(200, 0, 0);
    (void)p.addColor(0, 0, 200);
    const unsigned int result = p.addShape(2, 1, 1);
    const unsigned int rod = p.addShape(2, 1, 1);
    for (const unsigned int s : {result, rod}) {
      p.getShape(s).setState(0, 0, 0, Voxel::kFilled);
      p.getShape(s).setState(1, 0, 0, Voxel::kFilled);
    }
    if (twoColors) {
      p.getShape(rod).setColor(0, 0, 0, 1);
      p.getShape(rod).setColor(1, 0, 0, 2);
    }
    Problem& pr = p.getProblem(p.addProblem());
    pr.setResultId(p, result);
    pr.setShapeMaximum(p, rod, 1);
    pr.setShapeMinimum(p, rod, 1);
    return p;
  };
  // every placement that puts the rod on the result's two cells, by key
  const auto ways = [](const Puzzle& p, SolutionSymmetry symmetry) {
    const Problem& pr = p.getProblem(0);
    SolutionKeyer keyer(p, pr, symmetry);
    std::map<MergeKey, unsigned int> found;
    for (unsigned char t = 0; t < 24; t++) {
      for (int x = -2; x <= 2; x++) {
        for (int y = -2; y <= 2; y++) {
          for (int z = -2; z <= 2; z++) {
            Assembly a(p.getGridType());
            a.addPlacement(t, x, y, z);
            const Solution s = solutionOf(a);
            if (keyer.fits(s)) {
              found[keyer.key(s)]++;
            }
          }
        }
      }
    }
    return found;
  };

  // a plain rod lies on its cells in eight orientations: one solution
  const Puzzle plain = rodPuzzle(false);
  const std::map<MergeKey, unsigned int> one = ways(plain, kAsIs);
  REQUIRE(one.size() == 1);
  CHECK(one.begin()->second == 8);

  // a rod of two colors lies there two ways round, four orientations each:
  // two solutions, as the solver places it both ways
  const Puzzle colored = rodPuzzle(true);
  const std::map<MergeKey, unsigned int> two = ways(colored, kAsIs);
  REQUIRE(two.size() == 2);
  CHECK(two.begin()->second == 4);
  CHECK(std::next(two.begin())->second == 4);
  // and the result turned end for end makes the one the other
  CHECK(ways(colored, kRotations).size() == 1);

  // a placement off the result, a piece left out and no pieces fit nothing
  SolutionKeyer keyer(plain, plain.getProblem(0), kAsIs);
  Assembly off(plain.getGridType());
  off.addPlacement(0, 1, 0, 0);
  CHECK_FALSE(keyer.fits(solutionOf(off)));
  Assembly unplaced(plain.getGridType());
  unplaced.addNonPlacement();
  CHECK_FALSE(keyer.fits(solutionOf(unplaced)));
  const Assembly noPieces(plain.getGridType());
  CHECK_FALSE(keyer.fits(solutionOf(noPieces)));
}

// ---- hotspots --------------------------------------------------------------------------

TEST_CASE("merge keys: the same solutions under other hotspots", "[app][merge]") {
  // Two copies of a file: one with its shapes' hotspots where the file has
  // them, one that a solve has prepared (initHotspot). Each is solved by
  // itself, every copy of every solution kept, so that both solves give
  // the same solutions in the same pieces.
  const std::string file = GENERATE("CubeInCage.xmpuzzle", "PelikanBurr.xmpuzzle",
                                    "BallRoom_solved.xmpuzzle");
  CAPTURE(file);
  Puzzle there = loadFixture(file);
  moveHotspots(there);
  Puzzle here = there;
  prepareShapesForSolving(here);
  const Problem& prThere = there.getProblem(0);
  const Problem& prHere = here.getProblem(0);
  unsigned int movedShapes = 0;
  for (unsigned int i = 0; i < prThere.getNumberOfParts(); i++) {
    movedShapes += there.getShape(prThere.getShapeIdOfPart(i)).hasInitialHotspot() ? 0 : 1;
    REQUIRE(here.getShape(prHere.getShapeIdOfPart(i)).hasInitialHotspot());
  }
  REQUIRE(movedShapes > 1);

  const std::vector<Assembly> foundThere = assembliesOf(there, prThere, keeping(false, true));
  const std::vector<Assembly> foundHere = assembliesOf(here, prHere, keeping(false, true));
  REQUIRE_FALSE(foundHere.empty());
  REQUIRE(foundThere.size() == foundHere.size());

  // other numbers for the same solutions, and the same keys
  std::multiset<std::string> numbersThere;
  std::multiset<std::string> numbersHere;
  for (const Assembly& a : foundThere) {
    numbersThere.insert(sortedFingerprint(prThere, a));
  }
  for (const Assembly& a : foundHere) {
    numbersHere.insert(sortedFingerprint(prHere, a));
  }
  CHECK(numbersThere != numbersHere);
  for (const SolutionSymmetry symmetry : {kAsIs, solutionSymmetry(here, prHere)}) {
    SolutionKeyer keyThere(there, prThere, symmetry);
    SolutionKeyer keyHere(here, prHere, symmetry);
    CHECK(setOf(keysOf(keyThere, foundThere)) == setOf(keysOf(keyHere, foundHere)));
  }
  CHECK(solutionSymmetry(there, prThere) == solutionSymmetry(here, prHere));

  // rebased, a solution of there is one of here: on the same cells, with
  // the placements the solve here gave it, and back again as it was
  SolutionRebaser rebaser(there, prThere, here, prHere);
  SolutionRebaser back(here, prHere, there, prThere);
  CHECK(rebaser.needed());
  CHECK(back.needed());
  SolutionKeyer keyThere(there, prThere, kAsIs);
  SolutionKeyer keyHere(here, prHere, kAsIs);
  std::multiset<std::string> rebasedNumbers;
  for (const Assembly& a : foundThere) {
    const Solution was = solutionOf(a);
    const std::optional<Solution> moved = rebaser.rebased(was);
    REQUIRE(moved.has_value());
    CHECK(keyHere.fits(*moved));
    CHECK(keyHere.key(*moved) == keyThere.key(was));
    CHECK(pieceCells(here, prHere, moved->getAssembly()) == pieceCells(there, prThere, a));
    rebasedNumbers.insert(sortedFingerprint(prHere, moved->getAssembly()));
    const std::optional<Solution> again = back.rebased(*moved);
    REQUIRE(again.has_value());
    CHECK(again->getAssembly() == a);
  }
  CHECK(rebasedNumbers == numbersHere);

  // nothing to do between two copies with the same hotspots
  SolutionRebaser same(here, prHere, here, prHere);
  CHECK_FALSE(same.needed());
  const std::optional<Solution> kept = same.rebased(solutionOf(foundHere.front()));
  REQUIRE(kept.has_value());
  CHECK(kept->getAssembly() == foundHere.front());
}

TEST_CASE("merge keys: a take-apart under other hotspots", "[app][merge]") {
  Puzzle there = loadFixture("PelikanBurr.xmpuzzle");
  moveHotspots(there);
  Puzzle here = there;
  prepareShapesForSolving(here);
  const Problem& prThere = there.getProblem(0);
  const Problem& prHere = here.getProblem(0);
  SolutionRebaser rebaser(there, prThere, here, prHere);
  SolutionRebaser back(here, prHere, there, prThere);
  Disassembler apartThere(there, prThere, {});
  Disassembler apartHere(here, prHere, {});
  SolutionKeyer keyThere(there, prThere, kAsIs);
  SolutionKeyer keyHere(here, prHere, kAsIs);

  unsigned int apart = 0;
  for (const Assembly& a : assembliesOf(there, prThere)) {
    TakeApartResult r = apartThere.disassemble(a);
    if (!r.separation) {
      continue;
    }
    apart++;
    const Solution was(Assembly(a), 0, std::move(*r.separation), 0);
    const std::optional<Solution> moved = rebaser.rebased(was);
    REQUIRE(moved.has_value());
    REQUIRE(moved->getDisassembly() != nullptr);
    // the states' places moved with the placements: the take-apart found
    // here for the same assembly, state for state
    const TakeApartResult own = apartHere.disassemble(moved->getAssembly());
    REQUIRE(own.separation.has_value());
    CHECK(treeText(*moved->getDisassembly()) == treeText(*own.separation));
    CHECK(treeText(*moved->getDisassembly()) != treeText(*was.getDisassembly()));
    // the take-apart plays no part in the key
    CHECK(keyHere.key(*moved) == keyThere.key(was));
    CHECK(keyThere.key(was) == keyThere.key(solutionOf(a)));
    const std::optional<Solution> again = back.rebased(*moved);
    REQUIRE(again.has_value());
    CHECK(again->getAssembly() == a);
    CHECK(treeText(*again->getDisassembly()) == treeText(*was.getDisassembly()));
  }
  CHECK(apart > 0);

  // the file's own solution, taken apart by the original (states without
  // orientations): rebased and back
  const Puzzle file = loadFixture("PelikanBurr.xmpuzzle");
  Puzzle elsewhere = file;
  moveHotspots(elsewhere);
  const Solution& saved = file.getProblem(0).getSavedSolution(0);
  REQUIRE(saved.getDisassembly() != nullptr);
  REQUIRE_FALSE(saved.getDisassembly()->getState(0).hasOrientations());
  SolutionRebaser out(file, file.getProblem(0), elsewhere, elsewhere.getProblem(0));
  SolutionRebaser in(elsewhere, elsewhere.getProblem(0), file, file.getProblem(0));
  const std::optional<Solution> moved = out.rebased(saved);
  REQUIRE(moved.has_value());
  CHECK(moved->getId() == saved.getId());
  CHECK(moved->getAssemblyNumber() == saved.getAssemblyNumber());
  CHECK(pieceCells(elsewhere, elsewhere.getProblem(0), moved->getAssembly()) ==
        pieceCells(file, file.getProblem(0), saved.getAssembly()));
  CHECK(treeText(*moved->getDisassembly()) != treeText(*saved.getDisassembly()));
  const std::optional<Solution> again = in.rebased(*moved);
  REQUIRE(again.has_value());
  CHECK(again->getAssembly() == saved.getAssembly());
  CHECK(treeText(*again->getDisassembly()) == treeText(*saved.getDisassembly()));
}

TEST_CASE("merge keys: a solution that is none of the other puzzle's is not rebased",
          "[app][merge]") {
  const Puzzle here = loadFixture("CubeInCage.xmpuzzle");
  const Problem& pr = here.getProblem(0);
  const std::vector<Assembly> found = assembliesOf(here, pr);
  REQUIRE_FALSE(found.empty());
  const Solution solution = solutionOf(found.front());

  // a piece of other cells there
  Puzzle changed = here;
  moveHotspots(changed);
  Voxel& piece = changed.getShape(pr.getShapeIdOfPart(0));
  piece.setState(firstCell(piece, true), Voxel::kEmpty);
  SolutionRebaser toChanged(here, pr, changed, changed.getProblem(0));
  CHECK(toChanged.needed());
  CHECK_FALSE(toChanged.rebased(solution).has_value());

  // another number of pieces
  Puzzle fewer = here;
  Problem& less = fewer.getProblem(0);
  for (unsigned int i = 0; i < less.getNumberOfParts(); i++) {
    if (less.getPartMaximum(i) == 2) {
      less.setShapeMinimum(fewer, less.getShapeIdOfPart(i), 1);
      less.setShapeMaximum(fewer, less.getShapeIdOfPart(i), 1);
      break;
    }
  }
  REQUIRE(less.getNumberOfPieces() == pr.getNumberOfPieces() - 1);
  SolutionRebaser toFewer(here, pr, fewer, less);
  CHECK(toFewer.needed());
  CHECK_FALSE(toFewer.rebased(solution).has_value());

  // a solution with a placement too few
  Assembly shortOne(here.getGridType());
  shortOne.addPlacement(0, 0, 0, 0);
  Puzzle moved = here;
  moveHotspots(moved);
  SolutionRebaser toMoved(here, pr, moved, moved.getProblem(0));
  CHECK_FALSE(toMoved.rebased(solutionOf(shortOne)).has_value());
  CHECK(toMoved.rebased(solution).has_value());
}

// ---- sliding and stacking: the start and the path ---------------------------------------

TEST_CASE("merge keys: a sliding solution is its start and its path", "[app][merge]") {
  const Puzzle p = loadFixture("test_sliding_solver.xmpuzzle");
  const Problem& pr = p.getProblem(0);
  REQUIRE(pr.getNumberOfSavedSolutions() == 1);
  const Solution& saved = pr.getSavedSolution(0);
  const Separation& path = *saved.getDisassembly();
  REQUIRE(path.getMoves() == 81);
  SolutionKeyer keyer(p, pr, solutionSymmetry(p, pr));
  CHECK(keyer.symmetry() == kAsIs);
  CHECK(keyer.fits(saved));
  const MergeKey key = keyer.key(saved);
  CHECK(solutionKeys(p, pr) == Keys{key});

  // the path again, state for state
  const auto walk = [&path](unsigned int states) {
    Separation out(ClonePtr<Separation>(), ClonePtr<Separation>(), path.getPieces());
    for (unsigned int k = 0; k < states; k++) {
      out.appendState(path.getState(k));
    }
    return out;
  };
  const auto with = [&saved](Separation moves) {
    return Solution(Assembly(saved.getAssembly()), 0, std::move(moves), 0);
  };
  CHECK(keyer.key(with(walk(path.getNumStates()))) == key);

  // the same start with another path: another solution
  CHECK(keyer.key(with(walk(path.getNumStates() - 1))) != key);
  {
    Separation other = walk(path.getNumStates() - 1);
    State last = path.getState(path.getNumStates() - 1);
    last.set(0, last.getX(0) + 1, last.getY(0), last.getZ(0));
    other.appendState(std::move(last));
    const MergeKey endsElsewhere = keyer.key(with(std::move(other)));
    CHECK(endsElsewhere != key);
  }
  // the moves dropped, or none: other solutions again
  const Solution counted(Assembly(saved.getAssembly()), 0, SeparationInfo(path), 0);
  const Solution bare = solutionOf(saved.getAssembly());
  CHECK(keyer.key(counted) != key);
  CHECK(keyer.key(bare) != key);
  CHECK(keyer.key(counted) != keyer.key(bare));
  // and another start with the same path
  {
    Assembly start = saved.getAssembly();
    start.exchangeShape(0, 1);
    const Solution fromThere(std::move(start), 0, walk(path.getNumStates()), 0);
    CHECK(keyer.key(fromThere) != key);
  }

  // under other hotspots: the path's places are rebased with the start's
  Puzzle elsewhere = p;
  moveHotspots(elsewhere);
  const Problem& prElsewhere = elsewhere.getProblem(0);
  SolutionRebaser out(p, pr, elsewhere, prElsewhere);
  SolutionRebaser in(elsewhere, prElsewhere, p, pr);
  const std::optional<Solution> moved = out.rebased(saved);
  REQUIRE(moved.has_value());
  CHECK(treeText(*moved->getDisassembly()) != treeText(path));
  SolutionKeyer keyElsewhere(elsewhere, prElsewhere, kAsIs);
  CHECK(keyElsewhere.key(*moved) == key);
  CHECK(keyElsewhere.fits(*moved));
  CHECK(keyElsewhere.key(saved) != key);
  const std::optional<Solution> again = in.rebased(*moved);
  REQUIRE(again.has_value());
  CHECK(again->getAssembly() == saved.getAssembly());
  CHECK(treeText(*again->getDisassembly()) == treeText(path));
}

TEST_CASE("merge keys: a path of 200 moves", "[app][merge]") {
  const ScratchDir scratch("merge_keys_sliding");
  Document d = openFixture("sliding/slide_klotski.xmpuzzle");
  const Id id = d.problemIds()[0];
  SolveOptions o;
  o.disassemble = true;
  o.threads = 1;
  o.sliding.workDir = (scratch.path() / "sliding").string();
  REQUIRE(d.solveStart(id, o).has_value());
  REQUIRE(d.solveWait(id).has_value());
  (void)d.poll();
  const Puzzle& p = d.puzzle();
  const Problem& pr = p.getProblem(0);
  REQUIRE(pr.getNumberOfSavedSolutions() == 1);
  const Solution& found = pr.getSavedSolution(0);
  const Separation& path = *found.getDisassembly();
  const unsigned int moves = path.getMoves();
  REQUIRE(moves > 1);
  REQUIRE(moves < 200);

  // the solution's path walked there and back until it has `count` moves
  const auto walk = [&path, moves](unsigned int count) {
    Separation out(ClonePtr<Separation>(), ClonePtr<Separation>(), path.getPieces());
    for (unsigned int k = 0; k <= count; k++) {
      const unsigned int at = k % (2 * moves);
      out.appendState(path.getState(at <= moves ? at : 2 * moves - at));
    }
    return out;
  };
  const auto with = [&found](Separation steps) {
    return Solution(Assembly(found.getAssembly()), 0, std::move(steps), 0);
  };
  SolutionKeyer keyer(p, pr, solutionSymmetry(p, pr));
  const Solution longOne = with(walk(200));
  REQUIRE(longOne.getDisassembly()->getMoves() == 200);
  const MergeKey key = keyer.key(longOne);
  CHECK(key != keyer.key(found));
  CHECK(key == keyer.key(with(walk(200))));
  // a move more, a move fewer, and one state of the 201 elsewhere
  CHECK(key != keyer.key(with(walk(201))));
  CHECK(key != keyer.key(with(walk(199))));
  const Separation whole = walk(200);
  for (const unsigned int at : {0U, 100U, 200U}) {
    Separation other(ClonePtr<Separation>(), ClonePtr<Separation>(), path.getPieces());
    for (unsigned int k = 0; k <= 200; k++) {
      State st = whole.getState(k);
      if (k == at) {
        const unsigned int last = st.getPiecenumber() - 1;
        st.set(last, st.getX(last), st.getY(last) + 1, st.getZ(last));
      }
      other.appendState(std::move(st));
    }
    const MergeKey changed = keyer.key(with(std::move(other)));
    CHECK(key != changed);
  }

  // through a file: the same key
  Puzzle copy = p;
  Problem& filled = copy.getProblem(0);
  filled.markSolving();
  filled.addSolution(Assembly(found.getAssembly()), walk(200));
  filled.finishedSolving();
  REQUIRE(filled.getNumberOfSavedSolutions() == 2);
  const Result<Puzzle> reread = io::parsePuzzle(io::writePuzzle(copy));
  REQUIRE(reread.has_value());
  const Keys keys = solutionKeys(*reread, reread->getProblem(0));
  REQUIRE(keys.size() == 2);
  CHECK(std::ranges::count(keys, key) == 1);
  CHECK(std::ranges::count(keys, keyer.key(found)) == 1);
}

TEST_CASE("merge keys: two pieces of one part changing names in a path", "[app][merge]") {
  // a row of three cells and two unit pieces of one shape; the left one
  // steps to the middle
  Puzzle p{GridType{GridKind::Sliding}};
  const unsigned int board = p.addShape(3, 1, 1);
  const unsigned int unit = p.addShape(1, 1, 1);
  for (unsigned int x = 0; x < 3; x++) {
    p.getShape(board).setState(x, 0, 0, Voxel::kVariable);
  }
  p.getShape(unit).setState(0, 0, 0, Voxel::kFilled);
  Problem& pr = p.getProblem(p.addProblem());
  pr.setResultId(p, board);
  pr.setShapeMaximum(p, unit, 2);
  pr.setShapeMinimum(p, unit, 2);
  REQUIRE(pr.getNumberOfPieces() == 2);

  // the pieces at x = from[0] and from[1], then at to[0] and to[1]
  const auto solution = [&p](std::array<int, 2> from, std::array<int, 2> to) {
    Assembly start(p.getGridType());
    Separation path(ClonePtr<Separation>(), ClonePtr<Separation>(), {0, 1});
    State first(2);
    State second(2);
    for (unsigned int i = 0; i < 2; i++) {
      start.addPlacement(0, from[i], 0, 0);
      first.set(i, from[i], 0, 0, 0);
      second.set(i, to[i], 0, 0, 0);
    }
    path.appendState(std::move(first));
    path.appendState(std::move(second));
    return Solution(std::move(start), 0, std::move(path), 0);
  };
  SolutionKeyer keyer(p, pr, solutionSymmetry(p, pr));
  const Solution leftSteps = solution({0, 2}, {1, 2});
  CHECK(keyer.fits(leftSteps));
  // the same with the two pieces' names changed
  CHECK(keyer.key(solution({2, 0}, {2, 1})) == keyer.key(leftSteps));
  // the right one steps instead: another solution, under either naming
  const Solution rightSteps = solution({0, 2}, {0, 1});
  CHECK(keyer.key(rightSteps) != keyer.key(leftSteps));
  CHECK(keyer.key(solution({2, 0}, {1, 0})) == keyer.key(rightSteps));
  // the model's own renaming (Assembly and Separation exchangeShape)
  Solution renamed = leftSteps;
  renamed.getAssembly().exchangeShape(0, 1);
  Separation path = *renamed.getDisassembly();
  path.exchangeShape(0, 1);
  renamed.setDisassembly(std::move(path));
  CHECK(fingerprint(renamed.getAssembly()) != fingerprint(leftSteps.getAssembly()));
  CHECK(keyer.key(renamed) == keyer.key(leftSteps));
}

TEST_CASE("merge keys: states without orientations leave a piece as it starts", "[app][merge]") {
  // A rod of two cells standing along y on a board of two by three, which
  // steps to the right; its path as a solve writes it, and as a file
  // without <dt> gives it.
  Puzzle p{GridType{GridKind::Sliding}};
  const unsigned int board = p.addShape(2, 3, 1);
  const unsigned int rod = p.addShape(2, 1, 1);
  for (unsigned int i = 0; i < 6; i++) {
    p.getShape(board).setState(i, Voxel::kVariable);
  }
  p.getShape(rod).setState(0, 0, 0, Voxel::kFilled);
  p.getShape(rod).setState(1, 0, 0, Voxel::kFilled);
  Problem& pr = p.getProblem(p.addProblem());
  pr.setResultId(p, board);
  pr.setShapeMaximum(p, rod, 1);
  pr.setShapeMinimum(p, rod, 1);
  SolutionKeyer keyer(p, pr, solutionSymmetry(p, pr));

  // the first orientation that stands the rod along y, at the first place
  // that has it on the board's left column
  unsigned char upright = 0;
  for (unsigned char t = 1; t < 24 && upright == 0; t++) {
    const std::unique_ptr<Voxel> turned = p.getShape(rod).clone();
    if (turned->transform(t) && turned->getX() == 1 && turned->getY() == 2) {
      upright = t;
    }
  }
  REQUIRE(upright != 0);
  std::optional<std::array<int, 2>> at;
  for (int x = -2; x <= 2 && !at; x++) {
    for (int y = -2; y <= 2 && !at; y++) {
      Assembly a(p.getGridType());
      a.addPlacement(upright, x, y, 0);
      Assembly right(p.getGridType());
      right.addPlacement(upright, x + 1, y, 0);
      if (keyer.fits(solutionOf(a)) && keyer.fits(solutionOf(right))) {
        at = {x, y};
      }
    }
  }
  REQUIRE(at.has_value());

  enum class Written : std::uint8_t { None, Upright, Lying };
  const auto solution = [&](Written orientations) {
    Assembly start(p.getGridType());
    start.addPlacement(upright, (*at)[0], (*at)[1], 0);
    Separation path(ClonePtr<Separation>(), ClonePtr<Separation>(), {0});
    for (const int step : {0, 1}) {
      State st = orientations == Written::None ? State::withoutOrientations(1) : State(1);
      if (orientations == Written::None) {
        st.set(0, (*at)[0] + step, (*at)[1], 0);
      } else {
        st.set(0, (*at)[0] + step, (*at)[1], 0, orientations == Written::Upright ? upright : 0U);
      }
      path.appendState(std::move(st));
    }
    return Solution(std::move(start), 0, std::move(path), 0);
  };
  const Solution bare = solution(Written::None);
  const Solution spelled = solution(Written::Upright);
  REQUIRE_FALSE(bare.getDisassembly()->getState(0).hasOrientations());
  REQUIRE(spelled.getDisassembly()->getState(0).hasOrientations());
  CHECK(keyer.key(bare) == keyer.key(spelled));
  CHECK(keyer.key(bare) != keyer.key(solution(Written::Lying)));

  // and rebased to another hotspot, the same places for both
  Puzzle elsewhere = p;
  elsewhere.getShape(rod).setHotspot(1, 0, 0);
  SolutionRebaser rebaser(p, pr, elsewhere, elsewhere.getProblem(0));
  const std::optional<Solution> movedBare = rebaser.rebased(bare);
  const std::optional<Solution> movedSpelled = rebaser.rebased(spelled);
  REQUIRE(movedBare.has_value());
  REQUIRE(movedSpelled.has_value());
  CHECK(movedBare->getAssembly() == movedSpelled->getAssembly());
  CHECK_FALSE(movedBare->getAssembly() == bare.getAssembly());
  for (const unsigned int k : {0U, 1U}) {
    const State& one = movedBare->getDisassembly()->getState(k);
    const State& other = movedSpelled->getDisassembly()->getState(k);
    CHECK_FALSE(one.hasOrientations());
    CHECK(other.getOrient(0) == upright);
    CHECK(std::array{one.getX(0), one.getY(0), one.getZ(0)} ==
          std::array{other.getX(0), other.getY(0), other.getZ(0)});
    // on the cells it was on
    CHECK(std::array{one.getX(0), one.getY(0), one.getZ(0)} ==
          std::array{movedBare->getAssembly().getX(0) + static_cast<int>(k),
                     movedBare->getAssembly().getY(0), movedBare->getAssembly().getZ(0)});
  }
  SolutionKeyer keyElsewhere(elsewhere, elsewhere.getProblem(0), kAsIs);
  CHECK(keyElsewhere.key(*movedBare) == keyer.key(bare));
  CHECK(keyElsewhere.key(*movedSpelled) == keyer.key(bare));
}

TEST_CASE("merge keys: a stacking solution", "[app][merge]") {
  const ScratchDir scratch("merge_keys_stacking");
  const auto solved = [&scratch](const char* folder) {
    Document d = openFixture("test_stacking_hanoi.xmpuzzle");
    const Id id = d.problemIds()[0];
    SolveOptions o;
    o.disassemble = true;
    o.threads = 1;
    o.stacking.workDir = (scratch.path() / folder).string();
    REQUIRE(d.solveStart(id, o).has_value());
    REQUIRE(d.solveWait(id).has_value());
    (void)d.poll();
    REQUIRE(d.puzzle().getProblem(0).getNumberOfSavedSolutions() == 1);
    return d;
  };
  const Document d = solved("a");
  const Puzzle& p = d.puzzle();
  const Problem& pr = p.getProblem(0);
  const Solution& found = pr.getSavedSolution(0);
  REQUIRE(found.getDisassembly() != nullptr);
  SolutionKeyer keyer(p, pr, solutionSymmetry(p, pr));
  CHECK(keyer.symmetry() == kAsIs);
  CHECK(keyer.fits(found));
  const MergeKey key = keyer.key(found);

  // found again, and read from a file: the same solution
  const Document second = solved("b");
  CHECK(solutionKeys(second.puzzle(), second.puzzle().getProblem(0)) == Keys{key});
  const Document reread = openBytes(d.saveBytes().value());
  CHECK(solutionKeys(reread.puzzle(), reread.puzzle().getProblem(0)) == Keys{key});

  // fewer moves: another solution
  const Separation& path = *found.getDisassembly();
  Separation shorter(ClonePtr<Separation>(), ClonePtr<Separation>(), path.getPieces());
  for (unsigned int k = 0; k + 1 < path.getNumStates(); k++) {
    shorter.appendState(path.getState(k));
  }
  const Solution cut(Assembly(found.getAssembly()), 0, std::move(shorter), 0);
  CHECK(keyer.key(cut) != key);

  // A disc stands on its rod by its center, wherever its shape's hotspot
  // is: a copy whose discs' hotspots were never put there has the same
  // solution in the same numbers.
  Puzzle unprepared = p;
  for (unsigned int s = 0; s < unprepared.getNumberOfShapes(); s++) {
    unprepared.getShape(s).setHotspot(0, 0, 0);
  }
  const Problem& prUnprepared = unprepared.getProblem(0);
  SolutionKeyer other(unprepared, prUnprepared, kAsIs);
  CHECK(other.key(found) == key);
  SolutionRebaser rebaser(p, pr, unprepared, prUnprepared);
  CHECK_FALSE(rebaser.needed());
  const std::optional<Solution> moved = rebaser.rebased(found);
  REQUIRE(moved.has_value());
  CHECK(moved->getAssembly() == found.getAssembly());
  CHECK(treeText(*moved->getDisassembly()) == treeText(path));
}

// ---- solutions that no longer fit ---------------------------------------------------------

TEST_CASE("merge keys: a solution that no longer fits its pieces", "[app][merge]") {
  const Puzzle p = loadFixture("PelikanBurr.xmpuzzle");
  const Problem& pr = p.getProblem(0);
  const std::vector<Assembly> found = assembliesOf(p, pr);
  REQUIRE(found.size() == 12);
  const auto unfit = [&found](const Puzzle& q) {
    SolutionKeyer keyer(q, q.getProblem(0), solutionSymmetry(q, q.getProblem(0)));
    unsigned int n = 0;
    for (const Assembly& a : found) {
      n += keyer.fits(solutionOf(a)) ? 0 : 1;
    }
    return n;
  };
  CHECK(unfit(p) == 0);

  // a piece with a cell less: a cell of the result stays empty
  const unsigned int shape = pr.getShapeIdOfPart(1);
  Puzzle less = p;
  Voxel& cut = less.getShape(shape);
  cut.setState(firstCell(cut, true), Voxel::kEmpty);
  CHECK(unfit(less) == 12);

  // a piece grown to fill its box: on other pieces' cells, or off the result
  Puzzle more = p;
  Voxel& grown = more.getShape(shape);
  REQUIRE(grown.countState(Voxel::kEmpty) > 1);
  for (unsigned int i = 0; i < grown.getXYZ(); i++) {
    grown.setState(i, Voxel::kFilled);
  }
  CHECK(unfit(more) == 12);

  // a piece left out, and a placement too few
  SolutionKeyer keyer(p, pr, solutionSymmetry(p, pr));
  Assembly without(p.getGridType());
  Assembly shortOne(p.getGridType());
  for (unsigned int i = 0; i < found.front().placementCount(); i++) {
    const Placement at{found.front().getTransformation(i), found.front().getX(i),
                       found.front().getY(i), found.front().getZ(i)};
    if (i == 0) {
      without.addNonPlacement();
    } else {
      without.addRawPlacement(at);
      shortOne.addRawPlacement(at);
    }
  }
  CHECK_FALSE(keyer.fits(solutionOf(without)));
  CHECK_FALSE(keyer.fits(solutionOf(shortOne)));
  // and neither is taken for the solution it came from
  CHECK(keyer.key(solutionOf(without)) != keyer.key(solutionOf(found.front())));
  CHECK(keyer.key(solutionOf(shortOne)) != keyer.key(solutionOf(found.front())));

  // a file that keeps a solution its pieces do not make
  const Puzzle kept = loadFixture("regression/no_assemblies.xmpuzzle");
  REQUIRE(kept.getProblem(0).getNumberOfSavedSolutions() == 1);
  CHECK(assembliesOf(kept, kept.getProblem(0)).empty());
  CHECK(savedSolutionKeys(kept, kept.getProblem(0)).stale == 1);
  CHECK(savedSolutionKeys(p, pr).stale == 0);
}

TEST_CASE("merge keys: the list says how many solutions there no longer fit",
          "[app][merge]") {
  // The three solutions of the burrs in a file whose result has since got
  // a cell more to fill (a file another program wrote: a command here
  // drops the solutions of a problem whose shapes it changes).
  Puzzle edited = fixture(On::ManySolutions).puzzle();
  Voxel& result = edited.getShape(edited.getProblem(0).getResultId());
  result.setState(firstCell(result, false), Voxel::kFilled);
  const std::string bytes = io::writePuzzle(edited);

  const Document b = openBytes(bytes);
  REQUIRE(b.puzzle().getProblem(0).getNumberOfSavedSolutions() == 3);
  Document a = openBytes(bytes);
  SECTION("three, none of them here") {
    REQUIRE(a.solveReset(a.problemIds()[0]).has_value());
    const Result<MergePlan> plan = mergePlan(a, b, "Bob.xmpuzzle");
    REQUIRE(plan.has_value());
    const MergeItem& solutions = solutionsItem(*plan);
    CHECK(solutions.status == MergeStatus::OnlyB);
    CHECK(solutions.solutions == MergeSolutionCounts{0, 3, 0, 3});
    CHECK(solutions.detail ==
          "here none, there 3; solved there, not here; 3 there no longer fit their pieces");
  }
  SECTION("some of them here too") {
    const Id last = a.puzzle().getProblem(0).getSavedSolution(2).getId();
    REQUIRE(a.deleteSolutions(a.problemIds()[0], SolutionsToDelete::One, last).has_value());
    Document one = openBytes(bytes);
    const Id first = one.puzzle().getProblem(0).getSavedSolution(0).getId();
    REQUIRE(one.deleteSolutions(one.problemIds()[0], SolutionsToDelete::After, first)
                .has_value());
    REQUIRE(one.puzzle().getProblem(0).getNumberOfSavedSolutions() == 1);
    const Result<MergePlan> plan = mergePlan(one, a, "Bob.xmpuzzle");
    REQUIRE(plan.has_value());
    const MergeItem& solutions = solutionsItem(*plan);
    CHECK(solutions.status == MergeStatus::Different);
    CHECK(solutions.solutions == MergeSolutionCounts{0, 1, 1, 2});
    CHECK(solutions.detail == "here 1, there 2; 1 in common; 2 there no longer fit their pieces");
    // and one stale solution there
    const Result<MergePlan> back = mergePlan(a, one, "Bob.xmpuzzle");
    REQUIRE(back.has_value());
    CHECK(solutionsItem(*back).detail ==
          "here 2, there 1; 1 in common; 1 there no longer fits its pieces");
  }
  SECTION("the same on both sides: counted, with nothing to say") {
    const Result<MergePlan> plan = mergePlan(a, b, "Bob.xmpuzzle");
    REQUIRE(plan.has_value());
    const MergeItem& solutions = solutionsItem(*plan);
    CHECK(solutions.status == MergeStatus::Equal);
    CHECK(solutions.solutions == MergeSolutionCounts{0, 0, 3, 3});
    CHECK(solutions.detail == "the same 3 solutions");
  }
}

// ---- the list of two files ------------------------------------------------------------------

TEST_CASE("merge keys: the list of a copy solved here and the original's file",
          "[app][merge]") {
  // The solve here keeps, of each solution's copies, the one the original
  // kept: the same solution by its key, and as it is (else the two lists
  // together would be taken to hold rotated copies, and the two for two).
  Document solved = openFixture("PelikanBurr.xmpuzzle");
  const Id id = solved.problemIds()[0];
  SolveOptions o;
  o.disassemble = true;
  o.threads = 1;
  o.solutionLimit = 0;
  REQUIRE(solved.solveStart(id, o).has_value());
  REQUIRE(solved.solveWait(id).has_value());
  (void)solved.poll();
  const Document file = openFixture("PelikanBurr.xmpuzzle");
  REQUIRE(file.puzzle().getProblem(0).getNumberOfSavedSolutions() == 1);
  REQUIRE(solved.puzzle().getProblem(0).getNumberOfSavedSolutions() == 1);

  const Result<MergePlan> plan = mergePlan(solved, file, "Bob.xmpuzzle");
  REQUIRE(plan.has_value());
  const MergeItem& solutions = solutionsItem(*plan);
  CHECK(solutions.status == MergeStatus::Equal);
  CHECK(solutions.detail == "the same 1 solution");
  REQUIRE(plan->solutionKeys.size() == 1);
  CHECK(plan->solutionKeys.front().symmetry == kRotations);

  // through a file and back: the same keys
  const Document reread = openBytes(solved.saveBytes().value());
  CHECK(solutionKeys(reread.puzzle(), reread.puzzle().getProblem(0)) ==
        solutionKeys(solved.puzzle(), solved.puzzle().getProblem(0)));
}

// ---- the budget ------------------------------------------------------------------------------

TEST_CASE("merge keys: 10,000 solutions keyed", "[app][merge][slow]") {
  // The six-piece burrs with every rotated and mirrored copy kept: 12,597
  // assemblies of 150 pieces, six of them placed, in a result of 12
  // rotations and as many mirrors.
  Puzzle p = loadFixture("SolidSixPieceBurrs.xmpuzzle");
  Problem& pr = p.getProblem(0);
  const std::vector<Assembly> all = assembliesOf(p, pr, keeping(false, true));
  REQUIRE(all.size() == 12597);

  // a problem filled by a loop of Problem::addSolution; every key of every
  // solution (as it is, under the rotations, under the mirrors) and
  // whether it fits, with nothing kept from one run to the next
  saveAll(pr, all, 10000);
  REQUIRE(pr.getNumberOfSavedSolutions() == 10000);
  SavedSolutionKeys saved;
  const double keyed = fastestMs(3, [&] { saved = savedSolutionKeys(p, pr); });
  CHECK(saved.stale == 0);
  CHECK(saved.symmetry == kAsIs);
  CHECK(distinct(saved.under(kAsIs)) == 10000);
  CHECK(distinct(saved.under(kMirrors)) <= 588);

  // and the list of two such copies
  const std::string bytes = io::writePuzzle(p);
  const Document a = openBytes(bytes);
  const Document b = openBytes(bytes);
  std::optional<MergePlan> plan;
  const double listed = fastestMs(2, [&] {
    Result<MergePlan> made = mergePlan(a, b, "Bob.xmpuzzle");
    REQUIRE(made.has_value());
    plan = std::move(*made);
  });
  REQUIRE(plan.has_value());
  CHECK(solutionsItem(*plan).detail == "the same 10,000 solutions");

  WARN("10,000 solutions of the six-piece burrs: keyed in "
       << keyed << " ms; the list of two such copies in " << listed << " ms");
  CHECK(keyed < 1000.0 * kSlack);
  CHECK(listed < 1000.0 * kSlack);
}
