// SPDX-License-Identifier: GPL-3.0-or-later
// A puzzle merged into the open one (Document::applyMerge, app/merge.h):
// each choice of each section, what a taken item pulls in, the results of a
// matched problem by the state of each side, solutions moved to other
// hotspots, the refusals and the verification that change nothing, undo
// and redo of the step byte for byte, what holds for any two puzzles
// (merging twice, either way round, through a file), and what the list of
// what changed since the save says of the solutions a merge brought.
#include "../scratch_dir.h"
#include "app_test_helpers.h"
#include "../model/model_test_helpers.h"
#include "change_fixtures.h"
#include "merge_test_helpers.h"

#include "shapelogic/app/document.h"
#include "shapelogic/app/merge.h"
#include "shapelogic/app/merge_keys.h"
#include "shapelogic/app/sliding_edits.h"
#include "shapelogic/app/stacking_edits.h"
#include "shapelogic/grid/grid_type.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/puzzle_image.h"
#include "shapelogic/model/slide_marks.h"
#include "shapelogic/model/sliding.h"
#include "shapelogic/model/solution.h"
#include "shapelogic/model/stacking_types.h"
#include "shapelogic/model/tilted_tray.h"
#include "shapelogic/solve/solve_session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <regex>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace sl;
using namespace sl::app;
using namespace sl::test;

namespace {

const std::string kStep = "Merge \xE2\x80\x9C" + std::string(kOther) + "\xE2\x80\x9D";

// ---- what a document holds ---------------------------------------------------------------

// The live games, a line each.
std::string gamesOf(const Document& d) {
  std::string out;
  for (const Document::PlayState& g : d.playStates()) {
    out += std::to_string(g.problem) + ": " + g.game.text + " (" + std::to_string(g.game.moves) +
           ", at " + std::to_string(g.game.at) + ")\n";
  }
  return out;
}

// All a merge may change: the file, the ids, the games.
struct Whole {
  std::string bytes;
  std::vector<Id> shapes;
  std::vector<Id> colors;
  std::vector<Id> problems;
  std::vector<Id> rodSets;
  std::string games;
  bool operator==(const Whole&) const = default;
};

Whole wholeOf(const Document& d) {
  return Whole{bytesOf(d), d.shapeIds(), d.colorIds(), d.problemIds(), d.rodSetIds(), gamesOf(d)};
}

const Problem& problemOf(const Document& d, Id id) {
  return d.puzzle().getProblem(d.problemIndex(id).value());
}

const Voxel& shapeOf(const Document& d, Id id) {
  return d.puzzle().getShape(d.shapeIndex(id).value());
}

std::vector<Id> solutionIds(const Problem& problem) {
  std::vector<Id> ids;
  for (unsigned int s = 0; s < problem.getNumberOfSavedSolutions(); s++) {
    ids.push_back(problem.getSavedSolution(s).getId());
  }
  return ids;
}

// The keys of a problem's saved solutions as they stand (no symmetry).
std::set<MergeKey> keysOf(const Document& d, unsigned int problem = 0) {
  const std::vector<MergeKey> keys =
      solutionKeys(d.puzzle(), d.puzzle().getProblem(problem), SolutionSymmetry{});
  return {keys.begin(), keys.end()};
}

std::uint32_t rgbOf(const Puzzle& p, unsigned int color) {
  const Rgb c = p.getColor(color);
  return static_cast<std::uint32_t>(c.r) << 16 | static_cast<std::uint32_t>(c.g) << 8 | c.b;
}

// A shape's cells with their colors by RGB (no color: -1), whatever the
// colors' numbers.
std::vector<std::pair<int, std::int64_t>> cellsOf(const Puzzle& p, const Voxel& v) {
  std::vector<std::pair<int, std::int64_t>> cells;
  for (unsigned int i = 0; i < v.getXYZ(); i++) {
    const unsigned int color = v.isEmpty(i) ? 0 : v.getColor(i);
    cells.emplace_back(v.getState(i), color == 0 ? -1 : std::int64_t{rgbOf(p, color - 1)});
  }
  return cells;
}

// A problem's color rules by RGB.
std::set<std::pair<std::uint32_t, std::uint32_t>> rulesOf(const Puzzle& p, const Problem& problem) {
  std::set<std::pair<std::uint32_t, std::uint32_t>> rules;
  for (const std::uint32_t rule : problem.getColorConstraints()) {
    rules.emplace(rgbOf(p, rule >> 16), rgbOf(p, rule & 0xFFFFU));
  }
  return rules;
}

// ---- files made by hand --------------------------------------------------------------------

// A file with the solve's results of its problem at `index` written as
// `attributes` (" state=\"1\" assemblies=\"100\" solutions=\"20\""): what a
// solve stopped there would have left.
std::string withResults(const std::string& bytes, unsigned int index,
                        const std::string& attributes) {
  std::size_t at = bytes.find("<problem ");
  for (unsigned int i = 0; i < index; i++) {
    at = bytes.find("<problem ", at + 1);
  }
  REQUIRE(at != std::string::npos);
  const std::size_t end = bytes.find('>', at);
  std::string tag = bytes.substr(at, end - at);
  static const std::regex results(" (state|assemblies|solutions|time|timeMs)=\"[^\"]*\"");
  tag = std::regex_replace(tag, results, "");
  tag.insert(std::string("<problem").size(), attributes);
  return bytes.substr(0, at) + tag + bytes.substr(end);
}

constexpr const char* kPaused = " state=\"1\" assemblies=\"100\" solutions=\"20\" timeMs=\"3000\"";
constexpr const char* kPausedFurther =
    " state=\"1\" assemblies=\"200\" solutions=\"40\" timeMs=\"7000\"";
constexpr const char* kUnknown = " state=\"3\"";
constexpr const char* kSolvedMore =
    " state=\"2\" assemblies=\"2000\" solutions=\"500\" timeMs=\"9000\"";

// The many-solutions fixture with the saved solutions at `keep` (of its
// three) alone.
Document burrs(const std::set<unsigned int>& keep, const char* results = nullptr) {
  Document d = fixture(On::ManySolutions);
  const Id p = d.problemIds()[0];
  const std::vector<Id> ids = solutionIds(d.puzzle().getProblem(0));
  REQUIRE(ids.size() == 3);
  for (unsigned int s = 0; s < 3; s++) {
    if (!keep.contains(s)) {
      REQUIRE(d.deleteSolutions(p, SolutionsToDelete::One, ids[s]).has_value());
    }
  }
  return results == nullptr ? openBytes(bytesOf(d)) : openBytes(withResults(bytesOf(d), 0, results));
}

// The file with every shape's hotspot elsewhere and the saved solutions
// moved with them (they fill the cells they filled): what a copy that was
// never solved here may look like beside one that was.
std::string hotspotsMoved(const std::string& bytes) {
  const Puzzle here = std::move(io::parsePuzzle(bytes).value());
  Puzzle there = here;
  for (unsigned int s = 0; s < there.getNumberOfShapes(); s++) {
    Voxel& v = there.getShape(s);
    const int k = static_cast<int>(s);
    v.setHotspot(v.getHx() + 1 + k % 2, v.getHy() - 2, v.getHz() + k % 3);
  }
  for (unsigned int p = 0; p < there.getNumberOfProblems(); p++) {
    const Problem& from = here.getProblem(p);
    Problem& to = there.getProblem(p);
    SolutionRebaser rebaser(here, from, there, to);
    REQUIRE(rebaser.needed());
    (void)to.removeSolutionsIf([](std::size_t, const Solution&) { return true; });
    for (unsigned int s = 0; s < from.getNumberOfSavedSolutions(); s++) {
      std::optional<Solution> moved = rebaser.rebased(from.getSavedSolution(s));
      REQUIRE(moved.has_value());
      (void)to.adoptSolution(std::move(*moved));
    }
  }
  return io::writePuzzle(there);
}

// ---- a merge --------------------------------------------------------------------------------

struct Merged {
  MergePlan plan;
  MergePreview preview;
  MergeOutcome outcome;
  // what the command told of its change (Document::lastChange)
  ChangeSet told;
};

using Pick = std::function<void(const MergePlan&, MergeChoices&)>;

// Every item that allows `choice` gets it.
Pick every(MergeChoice choice) {
  return [choice](const MergePlan& plan, MergeChoices& choices) {
    for (const MergeItem& it : plan.items) {
      if (std::ranges::find(it.choices, choice) != it.choices.end()) {
        choices.byItem[it.key] = choice;
      }
    }
  };
}

// The items of one section that allow `choice` get it.
Pick everyOf(MergeSection section, MergeChoice choice) {
  return [section, choice](const MergePlan& plan, MergeChoices& choices) {
    for (const MergeItem& it : plan.items) {
      if (it.section == section && std::ranges::find(it.choices, choice) != it.choices.end()) {
        choices.byItem[it.key] = choice;
      }
    }
  };
}

// Merges `b` into `a` with the choices `pick` makes over the list (none:
// the defaults), and checks what holds of every merge: it does what the
// dry run said, as one step that undo takes back to the last byte and redo
// gives again.
Merged merge(Document& a, const Document& b, const Pick& pick = {}) {
  Merged m;
  m.plan = planOf(a, b);
  INFO(planText(m.plan));
  MergeChoices choices;
  if (pick) {
    pick(m.plan, choices);
  }
  m.preview = previewOf(m.plan, choices);
  const Whole before = wholeOf(a);
  const Whole other = wholeOf(b);
  const std::uint64_t revision = a.revision();
  const std::size_t steps = a.history().undo.size();
  Result<MergeOutcome> done = a.applyMerge(b, m.plan, choices);
  INFO((done ? std::string() : done.error().message));
  REQUIRE(done.has_value());
  m.outcome = std::move(*done);
  const Whole after = wholeOf(a);

  // the other puzzle is only read
  CHECK(wholeOf(b) == other);
  // what the dry run said
  CHECK(m.outcome.summary == m.preview.summary);
  if (m.outcome.notMerged == 0) {
    CHECK(m.outcome.added == m.preview.added);
  }
  CHECK(m.outcome.replaced == m.preview.replaced);
  // the ids follow the lists
  CHECK(a.shapeIds().size() == a.puzzle().getNumberOfShapes());
  CHECK(a.colorIds().size() == a.puzzle().colorNumber());
  CHECK(a.problemIds().size() == a.puzzle().getNumberOfProblems());
  CHECK(a.rodSetIds().size() == a.puzzle().rodSetCount());

  CHECK(m.outcome.changed == !(after == before));
  if (!m.outcome.changed) {
    // nothing to do: no step, no revision
    CHECK(a.revision() == revision);
    CHECK(a.history().undo.size() == steps);
    return m;
  }
  CHECK(a.revision() > revision);
  CHECK(a.dirty());
  REQUIRE(a.history().undo.size() == steps + 1);
  CHECK(a.history().undo.back() == kStep);
  m.told = a.lastChange();
  CHECK(m.told.what != 0);
  REQUIRE(a.undo().has_value());
  CHECK(wholeOf(a) == before);
  CHECK(a.lastChange().what == m.told.what);
  REQUIRE(a.redo().has_value());
  CHECK(wholeOf(a) == after);
  return m;
}

// A merge that must be refused with `code` and change nothing; its message.
std::string refusedMerge(Document& a, const Document& b, const MergePlan& plan,
                         const MergeChoices& choices, Errc code) {
  const Whole before = wholeOf(a);
  const std::uint64_t revision = a.revision();
  const std::size_t steps = a.history().undo.size();
  const Result<MergeOutcome> done = a.applyMerge(b, plan, choices);
  REQUIRE_FALSE(done.has_value());
  CHECK(done.error().code == code);
  CHECK(wholeOf(a) == before);
  CHECK(a.revision() == revision);
  CHECK(a.history().undo.size() == steps);
  return done.error().message;
}

Id firstPiece(const Document& d) {
  return d.shapeIds()[d.puzzle().getProblem(0).getShapeIdOfPart(1)];
}

}  // namespace

// ---- nothing to do ---------------------------------------------------------------------------

TEST_CASE("merge apply: two copies of one file: nothing changes, and no step is made",
          "[app][merge]") {
  for (const On on : {On::Cube, On::ManySolutions, On::Sliding, On::Stacking, On::Tilted}) {
    Document a = fixture(on);
    const Document b = fixture(on);
    const Merged m = merge(a, b);
    CHECK_FALSE(m.outcome.changed);
    CHECK(m.outcome.summary == "Nothing to merge: Bob.xmpuzzle holds nothing this puzzle lacks.");
    CHECK(m.outcome.added == MergePreview::Counts{});
    CHECK(m.outcome.shapes.empty());
    CHECK(m.outcome.problems.empty());
    CHECK(m.outcome.solutions.empty());
    CHECK_FALSE(a.dirty());
    CHECK_FALSE(a.canUndo());
  }
}

TEST_CASE("merge apply: every difference kept as it is here: nothing changes", "[app][merge]") {
  Document a = fixture(On::Cube);
  Document b = fixture(On::Cube);
  fillEmpty(b, b.shapeIds().back(), 1);
  REQUIRE(b.renameProblem(b.problemIds()[1], "Second").has_value());
  REQUIRE(b.setNotes("Bob's notes").has_value());
  REQUIRE(b.editColor(b.colorIds()[0], Rgb{9, 9, 9}).has_value());
  // (the defaults keep this puzzle's version of what both have)
  const Merged m = merge(a, b);
  CHECK_FALSE(m.outcome.changed);
  CHECK(m.preview.differencesLeft >= 4);
  CHECK(m.outcome.summary.starts_with("Changes nothing; leaves "));
}

// ---- the defaults ----------------------------------------------------------------------------

TEST_CASE("merge apply: the defaults add what only the other puzzle has and unite the solutions",
          "[app][merge]") {
  // of three solutions this puzzle has the first two, the other the last two
  Document a = burrs({0, 1});
  Document b = burrs({1, 2});
  const Id color = b.addColor(Rgb{10, 20, 30}).value();
  const Id shape = b.createShape(std::array<unsigned int, 3>{2, 1, 1}).value();
  REQUIRE(b.editCells(shape, CellTool::Fixed, color, 0, {{0, 0, 0}, {1, 0, 0}}).has_value());
  REQUIRE(b.renameShape(shape, "Domino").has_value());
  const Id problem = b.createProblem().value();
  REQUIRE(b.renameProblem(problem, "Dominoes").has_value());
  REQUIRE(b.addPiece(problem, shape).has_value());
  const Id p = a.problemIds()[0];
  const std::vector<Id> mine = solutionIds(a.puzzle().getProblem(0));
  const std::set<MergeKey> all = keysOf(fixture(On::ManySolutions));
  REQUIRE(all.size() == 3);
  const std::size_t shapes = a.shapeIds().size();
  const std::size_t problems = a.problemIds().size();
  const unsigned int colors = a.puzzle().colorNumber();

  const Merged m = merge(a, b);
  CHECK(m.outcome.changed);
  CHECK(m.outcome.summary == "Adds 1 shape, 1 color, 1 problem, 1 solution.");
  CHECK(m.outcome.notMerged == 0);

  // the solutions: this puzzle's two as they were, the third after them
  // under the next id
  const Problem& first = a.puzzle().getProblem(0);
  REQUIRE(first.getNumberOfSavedSolutions() == 3);
  CHECK(solutionIds(first) == std::vector<Id>{mine[0], mine[1], mine[1] + 1});
  CHECK(keysOf(a) == all);
  CHECK(first.getSavedSolution(2).getAssembly() ==
        b.puzzle().getProblem(0).getSavedSolution(1).getAssembly());
  CHECK(first.getSavedSolution(2).getAssemblyNumber() ==
        b.puzzle().getProblem(0).getSavedSolution(1).getAssemblyNumber());
  CHECK(first.getSolveState() == ProblemState::Solved);
  CHECK(m.outcome.solutions == std::map<Id, std::vector<Id>>{{p, {mine[1] + 1}}});

  // the color, the shape of that color, the problem of that shape
  REQUIRE(a.puzzle().colorNumber() == colors + 1);
  CHECK(a.puzzle().getColor(colors) == Rgb{10, 20, 30});
  REQUIRE(a.shapeIds().size() == shapes + 1);
  CHECK(m.outcome.shapes == std::vector<Id>{a.shapeIds().back()});
  const Voxel& domino = a.puzzle().getShape(static_cast<unsigned int>(shapes));
  CHECK(domino.getName() == "Domino");
  CHECK(domino.getUid() == shapeOf(b, shape).getUid());
  CHECK(cellsOf(a.puzzle(), domino) == cellsOf(b.puzzle(), shapeOf(b, shape)));
  REQUIRE(a.problemIds().size() == problems + 1);
  CHECK(m.outcome.problems == std::vector<Id>{a.problemIds().back()});
  const Problem& added = a.puzzle().getProblem(static_cast<unsigned int>(problems));
  CHECK(added.getName() == "Dominoes");
  CHECK(added.getUid() == problemOf(b, problem).getUid());
  REQUIRE(added.getNumberOfParts() == 1);
  CHECK(added.getShapeIdOfPart(0) == shapes);
  // pieces of the new color may go on cells of it, in every problem
  CHECK(first.placementAllowed(a.puzzle(), colors + 1, colors + 1));
  CHECK(rulesOf(a.puzzle(), added) == rulesOf(b.puzzle(), problemOf(b, problem)));

  // what the command told
  const ChangeSet& told = m.told;
  CHECK((told.what & kChangeShapes) != 0);
  CHECK((told.what & kChangeColors) != 0);
  CHECK((told.what & kChangeProblems) != 0);
  CHECK((told.what & kChangeSolutions) != 0);
  CHECK(std::ranges::find(told.shapes, a.shapeIds().back()) != told.shapes.end());
  CHECK(std::ranges::find(told.problems, p) != told.problems.end());
  CHECK(std::ranges::find(told.problems, a.problemIds().back()) != told.problems.end());

  // merged again there is nothing left to do: the other puzzle lacks one
  // solution of this one, and that is all the list says
  const MergePlan again = planOf(a, b);
  INFO(planText(again));
  for (const MergeItem& it : again.items) {
    if (it.section == MergeSection::Solutions) {
      CHECK(it.solutions == MergeSolutionCounts{1, 0, 2, 0});
    } else {
      CHECK(it.status == MergeStatus::Equal);
    }
  }
  CHECK_FALSE(merge(a, b).outcome.changed);
}

// ---- each section's choices ------------------------------------------------------------------

TEST_CASE("merge apply: colors: one only there added or left out, a recolored one taken or kept",
          "[app][merge]") {
  Document a = fixture(On::Cube);
  Document b = fixture(On::Cube);
  REQUIRE(b.editColor(b.colorIds()[0], Rgb{9, 9, 9}).has_value());
  const Id fresh = b.addColor(Rgb{1, 2, 3}).value();
  const std::vector<Id> colors = a.colorIds();

  SECTION("by default the new one is added and the recolored one stays as it is here") {
    const Merged m = merge(a, b);
    REQUIRE(a.puzzle().colorNumber() == 3);
    CHECK(a.puzzle().getColor(0) == Rgb{200, 0, 0});
    CHECK(a.puzzle().getColor(2) == Rgb{1, 2, 3});
    CHECK(m.outcome.added.colors == 1);
    CHECK(m.outcome.replaced.colors == 0);
    // a new id after the others; the problems all told (each got its rule)
    REQUIRE(a.colorIds().size() == 3);
    CHECK(std::vector<Id>(a.colorIds().begin(), a.colorIds().begin() + 2) == colors);
    for (unsigned int p = 0; p < a.puzzle().getNumberOfProblems(); p++) {
      CHECK(a.puzzle().getProblem(p).placementAllowed(a.puzzle(), 3, 3));
      CHECK_FALSE(a.puzzle().getProblem(p).placementAllowed(a.puzzle(), 3, 1));
    }
    CHECK(m.told.problems == a.problemIds());
    // the same color now: both problems are what they are there
    const MergePlan again = planOf(a, b);
    CHECK(itemOfB(again, MergeSection::Colors, fresh).status == MergeStatus::Equal);
    CHECK(count(again, MergeSection::Problems, MergeStatus::Equal) == 2);
  }
  SECTION("left out") {
    const Merged m = merge(a, b, [&](const MergePlan& plan, MergeChoices& choices) {
      choices.byItem[itemOfB(plan, MergeSection::Colors, fresh).key] = MergeChoice::Skip;
    });
    CHECK_FALSE(m.outcome.changed);
    CHECK(a.puzzle().colorNumber() == 2);
  }
  SECTION("the recolored one taken: in place") {
    const Merged m = merge(a, b, [&](const MergePlan& plan, MergeChoices& choices) {
      choices.byItem[itemOfA(plan, MergeSection::Colors, colors[0]).key] = MergeChoice::TakeB;
      choices.byItem[itemOfB(plan, MergeSection::Colors, fresh).key] = MergeChoice::Skip;
    });
    CHECK(a.puzzle().colorNumber() == 2);
    CHECK(a.puzzle().getColor(0) == Rgb{9, 9, 9});
    CHECK(a.colorIds() == colors);
    CHECK(m.outcome.replaced.colors == 1);
    CHECK(m.told.what == kChangeColors);
    CHECK(m.preview.replaces.size() == 1);
  }
}

TEST_CASE("merge apply: shapes: kept, taken in place, added beside, left out", "[app][merge]") {
  Document a = fixture(On::Cube);
  Document b = fixture(On::Cube);
  const Id piece = firstPiece(a);
  const Id spare = a.shapeIds().back();
  // there: a piece renamed, the shape no problem uses edited, one more shape
  REQUIRE(b.renameShape(firstPiece(b), "Key").has_value());
  fillEmpty(b, b.shapeIds().back(), 1);
  const Id fresh = b.createShape(std::array<unsigned int, 3>{1, 1, 1}).value();
  REQUIRE(b.editCells(fresh, CellTool::Fixed, 0, 0, {{0, 0, 0}}).has_value());
  REQUIRE(b.renameShape(fresh, "New").has_value());
  const std::vector<Id> shapes = a.shapeIds();
  const std::uint64_t pieceUid = shapeOf(a, piece).getUid();
  const std::uint64_t spareUid = shapeOf(a, spare).getUid();
  const std::string pieceName = shapeOf(a, piece).getName();
  const auto spareCells = cellsOf(a.puzzle(), shapeOf(a, spare));
  const auto theirCells = cellsOf(b.puzzle(), b.puzzle().getShape(8));
  REQUIRE(spareCells != theirCells);

  SECTION("by default this puzzle's stay, and the new one is added") {
    const Merged m = merge(a, b);
    REQUIRE(a.shapeIds().size() == shapes.size() + 1);
    CHECK(m.outcome.shapes == std::vector<Id>{a.shapeIds().back()});
    CHECK(a.puzzle().getShape(9).getName() == "New");
    CHECK(a.puzzle().getShape(9).getUid() == shapeOf(b, fresh).getUid());
    CHECK(shapeOf(a, piece).getName() == pieceName);
    CHECK(cellsOf(a.puzzle(), shapeOf(a, spare)) == spareCells);
    CHECK(m.preview.differencesLeft == 2);
    CHECK(m.told.shapes == std::vector<Id>{a.shapeIds().back()});
    CHECK(m.told.what == kChangeShapes);
  }
  SECTION("taken: in place, under this puzzle's ids and uids") {
    const Merged m = merge(a, b, everyOf(MergeSection::Shapes, MergeChoice::TakeB));
    CHECK(std::vector<Id>(a.shapeIds().begin(), a.shapeIds().begin() + 9) == shapes);
    CHECK(shapeOf(a, piece).getName() == "Key");
    CHECK(shapeOf(a, piece).getUid() == pieceUid);
    CHECK(cellsOf(a.puzzle(), shapeOf(a, spare)) == theirCells);
    CHECK(shapeOf(a, spare).getUid() == spareUid);
    CHECK(m.outcome.replaced.shapes == 2);
    CHECK(m.outcome.added.shapes == 1);
    CHECK(m.preview.replaces.size() == 2);
    // a piece renamed is the same piece: the solved problem stays solved
    CHECK(a.puzzle().getProblem(0).getSolveState() == ProblemState::Solved);
    CHECK(a.puzzle().getProblem(0).getNumberOfSavedSolutions() == 1);
    for (const Id id : {piece, spare, a.shapeIds().back()}) {
      CHECK(std::ranges::find(m.told.shapes, id) != m.told.shapes.end());
    }
    CHECK(allEqual(planOf(a, b)));
  }
  SECTION("both kept: the other puzzle's added as shapes of their own") {
    const Merged m = merge(a, b, everyOf(MergeSection::Shapes, MergeChoice::KeepBoth));
    REQUIRE(a.shapeIds().size() == shapes.size() + 3);
    CHECK(m.outcome.added.shapes == 3);
    CHECK(m.outcome.shapes.size() == 3);
    // this puzzle's as they were
    CHECK(shapeOf(a, piece).getName() == pieceName);
    CHECK(shapeOf(a, piece).getUid() == pieceUid);
    CHECK(cellsOf(a.puzzle(), shapeOf(a, spare)) == spareCells);
    // the copies, in this puzzle's order, then the shape only there
    const Voxel& key = a.puzzle().getShape(9);
    const Voxel& edited = a.puzzle().getShape(10);
    CHECK(key.getName() == "Key");
    CHECK(shapeContentKey(key) == shapeContentKey(shapeOf(a, piece)));
    CHECK(cellsOf(a.puzzle(), edited) == theirCells);
    CHECK(a.puzzle().getShape(11).getName() == "New");
    // a copy is a shape of its own: a new uid, no saved states
    std::set<std::uint64_t> uids;
    for (unsigned int i = 0; i < a.puzzle().getNumberOfShapes(); i++) {
      CHECK(uids.insert(a.puzzle().getShape(i).getUid()).second);
    }
    CHECK(key.getUid() != pieceUid);
    CHECK(edited.getUid() != spareUid);
    CHECK(key.getHistory().empty());
    CHECK(a.puzzle().getShape(11).getUid() == shapeOf(b, fresh).getUid());
  }
  SECTION("left out") {
    const Merged m = merge(a, b, everyOf(MergeSection::Shapes, MergeChoice::Skip));
    CHECK_FALSE(m.outcome.changed);
    CHECK(a.shapeIds() == shapes);
  }
}

TEST_CASE("merge apply: a shape replaced under a solved problem: its solutions stay, its counts go",
          "[app][merge]") {
  Document a = fixture(On::Cube);
  Document b = fixture(On::Cube);
  const Id piece = firstPiece(a);
  fillEmpty(b, firstPiece(b), 1);
  const Id solved = a.problemIds()[0];
  REQUIRE(a.puzzle().getProblem(0).getSolveState() == ProblemState::Solved);

  const Merged m = merge(a, b, [&](const MergePlan& plan, MergeChoices& choices) {
    const MergeItem& shape = itemOfA(plan, MergeSection::Shapes, piece);
    REQUIRE(plan.data[shape.key].contentDiffers);
    choices.byItem[shape.key] = MergeChoice::TakeB;
  });
  // the dry run said so
  CAPTURE(m.preview.replaces);
  CHECK(std::ranges::any_of(m.preview.replaces, [](const std::string& line) {
    return line.starts_with("Problem \xE2\x80\x9CProblem\xE2\x80\x9D uses Shape ") &&
           line.ends_with(": its 1 solution stays, its counts go (as after any edit of the shape)");
  }));
  CHECK(cellsOf(a.puzzle(), shapeOf(a, piece)) ==
        cellsOf(b.puzzle(), shapeOf(b, firstPiece(b))));
  const Problem& first = a.puzzle().getProblem(0);
  CHECK(first.getSolveState() == ProblemState::Unknown);
  CHECK(first.getNumberOfSavedSolutions() == 1);
  CHECK(m.outcome.replaced.shapes == 1);
  CHECK(m.outcome.solutions.empty());
  const ChangeSet& told = m.told;
  CHECK((told.what & kChangeShapes) != 0);
  CHECK((told.what & kChangeSolutions) != 0);
  CHECK(std::ranges::find(told.problems, solved) != told.problems.end());
  // the problems follow the shape: now what they are there
  const MergePlan again = planOf(a, b);
  INFO(planText(again));
  CHECK(itemOfA(again, MergeSection::Shapes, piece).status == MergeStatus::Equal);
  CHECK(count(again, MergeSection::Problems, MergeStatus::Equal) == 2);
}

TEST_CASE("merge apply: problems: kept, taken in place, added beside, left out", "[app][merge]") {
  Document a = fixture(On::Cube);
  Document b = fixture(On::Cube);
  const Id second = a.problemIds()[1];
  const std::vector<Id> problems = a.problemIds();
  const std::uint64_t uid = problemOf(a, second).getUid();
  const Id extra = b.createProblem().value();
  REQUIRE(b.renameProblem(extra, "Extra").has_value());
  REQUIRE(b.addPiece(extra, b.shapeIds().back()).has_value());

  SECTION("another name there") {
    REQUIRE(b.renameProblem(b.problemIds()[1], "Second").has_value());
    SECTION("kept by default; the new problem is added") {
      const Merged m = merge(a, b);
      REQUIRE(a.problemIds().size() == 3);
      CHECK(problemOf(a, second).getName().empty());
      CHECK(a.puzzle().getProblem(2).getName() == "Extra");
      CHECK(a.puzzle().getProblem(2).getUid() == problemOf(b, extra).getUid());
      CHECK(a.puzzle().getProblem(2).getShapeIdOfPart(0) == 8);
      CHECK(m.outcome.problems == std::vector<Id>{a.problemIds()[2]});
      CHECK(m.told.problems == std::vector<Id>{a.problemIds()[2]});
    }
    SECTION("taken: the name, in place") {
      const Merged m = merge(a, b, [&](const MergePlan& plan, MergeChoices& choices) {
        choices.byItem[itemOfA(plan, MergeSection::Problems, second).key] = MergeChoice::TakeB;
        choices.byItem[itemOfB(plan, MergeSection::Problems, extra).key] = MergeChoice::Skip;
      });
      CHECK(a.problemIds() == problems);
      CHECK(problemOf(a, second).getName() == "Second");
      CHECK(problemOf(a, second).getUid() == uid);
      CHECK(m.outcome.replaced.problems == 1);
      CHECK(m.told.what == kChangeProblems);
      CHECK(m.told.problems == std::vector<Id>{second});
    }
    SECTION("both kept: a copy of its own, with a new uid") {
      const Merged m = merge(a, b, everyOf(MergeSection::Problems, MergeChoice::KeepBoth));
      REQUIRE(a.problemIds().size() == 4);
      CHECK(problemOf(a, second).getName().empty());
      const Problem& copy = a.puzzle().getProblem(2);
      CHECK(copy.getName() == "Second");
      CHECK(copy.getUid() != uid);
      CHECK(copy.getUid() != 0);
      CHECK(copy.getHistory().empty());
      CHECK(io::problemDefinitionText(a.puzzle(), copy, {}) ==
            io::problemDefinitionText(a.puzzle(), problemOf(a, second), {}));
      CHECK(a.puzzle().getProblem(3).getName() == "Extra");
      CHECK(m.outcome.added.problems == 2);
      CHECK(m.outcome.problems == std::vector<Id>{a.problemIds()[2], a.problemIds()[3]});
    }
    SECTION("left out") {
      const Merged m = merge(a, b, everyOf(MergeSection::Problems, MergeChoice::Skip));
      CHECK_FALSE(m.outcome.changed);
    }
  }
  SECTION("another definition there, under the name this puzzle uses") {
    REQUIRE(b.setPieceCount(b.problemIds()[1], firstPiece(b), 1, 3).has_value());
    REQUIRE(a.renameProblem(second, "Copy").has_value());
    REQUIRE(b.renameProblem(b.problemIds()[1], "Copy").has_value());
    const Problem& theirs = b.puzzle().getProblem(1);
    SECTION("taken: the definition, in place") {
      const Merged m = merge(a, b, [&](const MergePlan& plan, MergeChoices& choices) {
        const MergeItem& item = itemOfA(plan, MergeSection::Problems, second);
        REQUIRE(plan.data[item.key].contentDiffers);
        choices.byItem[item.key] = MergeChoice::TakeB;
      });
      CHECK(std::vector<Id>(a.problemIds().begin(), a.problemIds().begin() + 2) == problems);
      const Problem& mine = problemOf(a, second);
      CHECK(mine.getUid() == uid);
      CHECK(mine.getShapeMaximum(a.shapeIndex(firstPiece(a)).value()) == 3);
      CHECK(io::problemDefinitionText(a.puzzle(), mine, {}) ==
            io::problemDefinitionText(b.puzzle(), theirs, {}));
      CHECK(m.outcome.replaced.problems == 1);
      CHECK(allEqual(planOf(a, b)));
    }
    SECTION("both kept: the copy gets a name of its own") {
      const Merged m = merge(a, b, [&](const MergePlan& plan, MergeChoices& choices) {
        choices.byItem[itemOfA(plan, MergeSection::Problems, second).key] = MergeChoice::KeepBoth;
      });
      REQUIRE(a.problemIds().size() == 4);
      CHECK(problemOf(a, second).getShapeMaximum(a.shapeIndex(firstPiece(a)).value()) == 1);
      const Problem& copy = a.puzzle().getProblem(2);
      CHECK(copy.getName() == "Copy (Bob)");
      CHECK(copy.getUid() != uid);
      CHECK(copy.getShapeMaximum(a.shapeIndex(firstPiece(a)).value()) == 3);
      CHECK(m.preview.renames.size() == 1);
    }
  }
}

TEST_CASE("merge apply: a solved problem replaced by the other puzzle's comes with its solutions",
          "[app][merge]") {
  Document a = fixture(On::Cube);
  Document b = fixture(On::Cube);
  const Id solved = a.problemIds()[0];
  // there the first piece may be used twice: the solution stays, the
  // counts are gone
  REQUIRE(b.setPieceCount(b.problemIds()[0], firstPiece(b), 1, 2).has_value());
  const Problem& theirs = b.puzzle().getProblem(0);
  REQUIRE(theirs.getSolveState() == ProblemState::Unknown);
  REQUIRE(theirs.getNumberOfSavedSolutions() == 1);
  const Id last = a.puzzle().getProblem(0).lastSolutionId();

  SECTION("kept as it is here: each side's solutions stay with their problem") {
    const Merged m = merge(a, b);
    CHECK_FALSE(m.outcome.changed);
  }
  SECTION("taken") {
    const Merged m = merge(a, b, [&](const MergePlan& plan, MergeChoices& choices) {
      choices.byItem[itemOfA(plan, MergeSection::Problems, solved).key] = MergeChoice::TakeB;
    });
    const Problem& mine = a.puzzle().getProblem(0);
    CHECK(a.problemIds()[0] == solved);
    CHECK(mine.getSolveState() == ProblemState::Unknown);
    CHECK(mine.getShapeMaximum(a.shapeIndex(firstPiece(a)).value()) == 2);
    REQUIRE(mine.getNumberOfSavedSolutions() == 1);
    // the solution is the other puzzle's, under an id this problem never used
    CHECK(mine.getSavedSolution(0).getAssembly() == theirs.getSavedSolution(0).getAssembly());
    CHECK(mine.getSavedSolution(0).getId() == last + 1);
    CHECK(m.outcome.solutions == std::map<Id, std::vector<Id>>{{solved, {last + 1}}});
    CHECK(m.outcome.replaced.problems == 1);
    CHECK(m.outcome.replaced.solutions == 1);
    CHECK(m.outcome.added.solutions == 1);
    CHECK((m.told.what & kChangeSolutions) != 0);
    CHECK(allEqual(planOf(a, b)));
  }
  SECTION("added beside: a copy with its solution") {
    const Merged m = merge(a, b, [&](const MergePlan& plan, MergeChoices& choices) {
      choices.byItem[itemOfA(plan, MergeSection::Problems, solved).key] = MergeChoice::KeepBoth;
    });
    REQUIRE(a.problemIds().size() == 3);
    CHECK(a.puzzle().getProblem(0).getSolveState() == ProblemState::Solved);
    const Problem& copy = a.puzzle().getProblem(2);
    CHECK(copy.getSolveState() == ProblemState::Unknown);
    REQUIRE(copy.getNumberOfSavedSolutions() == 1);
    CHECK(copy.getSavedSolution(0).getAssembly() == theirs.getSavedSolution(0).getAssembly());
    CHECK(m.outcome.solutions ==
          std::map<Id, std::vector<Id>>{{a.problemIds()[2], solutionIds(copy)}});
    CHECK(m.outcome.added.solutions == 1);
  }
}

TEST_CASE("merge apply: a problem pulls in its shapes and colors, every number of it remapped",
          "[app][merge]") {
  // here the first color is gone (the second stands first); there the last
  // shape stands first, so no place of the other puzzle is a place here
  Document a = fixture(On::Cube);
  REQUIRE(a.deleteColor(a.colorIds()[0]).has_value());
  Document b = fixture(On::Cube);
  const Id spare = b.shapeIds().back();
  REQUIRE(b.moveShape(spare, 0).has_value());
  const Id red = b.colorIds()[0];
  const Id green = b.addColor(Rgb{0, 128, 0}).value();
  REQUIRE(b.editCells(spare, CellTool::Fixed, green, 0, {{0, 1, 0}}).has_value());
  const Id tile = b.createShape(std::array<unsigned int, 3>{2, 1, 1}).value();
  REQUIRE(b.editCells(tile, CellTool::Fixed, red, 0, {{0, 0, 0}}).has_value());
  REQUIRE(b.editCells(tile, CellTool::Variable, green, 0, {{1, 0, 0}}).has_value());
  REQUIRE(b.renameShape(tile, "Tile").has_value());
  const Id extra = b.createProblem().value();
  REQUIRE(b.renameProblem(extra, "Extra").has_value());
  REQUIRE(b.setResult(extra, tile).has_value());
  REQUIRE(b.addPiece(extra, spare).has_value());
  REQUIRE(b.setPieceCount(extra, firstPiece(b), 1, 2).has_value());
  REQUIRE(b.setColorRule(extra, green, red, true).has_value());
  const Id mySpare = a.shapeIds().back();
  const auto mySpareCells = cellsOf(a.puzzle(), shapeOf(a, mySpare));
  const std::uint64_t mySpareUid = shapeOf(a, mySpare).getUid();

  const Merged m = merge(a, b);
  // the edited shape is kept as it is here by default: the problem that
  // needs the other puzzle's gets it added beside
  const MergeItem& needed = itemOfB(m.plan, MergeSection::Shapes, spare);
  CHECK(m.preview.pulledIn == std::vector<std::uint32_t>{needed.key});
  CHECK(m.preview.resolved.at(needed.key) == MergeChoice::KeepBoth);
  CAPTURE(m.preview.renames);
  CHECK(m.preview.renames.size() == 1);
  CHECK(m.outcome.added.shapes == 2);
  CHECK(m.outcome.added.colors == 2);
  CHECK(m.outcome.added.problems == 1);

  // the colors: this puzzle's, then the two it lacked
  REQUIRE(a.puzzle().colorNumber() == 3);
  CHECK(a.puzzle().getColor(0) == Rgb{0, 0, 200});
  CHECK(a.puzzle().getColor(1) == Rgb{200, 0, 0});
  CHECK(a.puzzle().getColor(2) == Rgb{0, 128, 0});
  // the shapes: the copy, then the one only there, cells and colors theirs
  REQUIRE(a.shapeIds().size() == 11);
  const Voxel& copy = a.puzzle().getShape(9);
  const Voxel& added = a.puzzle().getShape(10);
  CHECK(cellsOf(a.puzzle(), copy) == cellsOf(b.puzzle(), shapeOf(b, spare)));
  CHECK(cellsOf(a.puzzle(), added) == cellsOf(b.puzzle(), shapeOf(b, tile)));
  CHECK(added.getName() == "Tile");
  CHECK(added.getUid() == shapeOf(b, tile).getUid());
  CHECK(copy.getUid() != mySpareUid);
  CHECK(cellsOf(a.puzzle(), shapeOf(a, mySpare)) == mySpareCells);
  // the problem: its result, its pieces and its rules by this puzzle's numbers
  REQUIRE(a.problemIds().size() == 3);
  const Problem& problem = a.puzzle().getProblem(2);
  const Problem& theirs = problemOf(b, extra);
  CHECK(problem.getName() == "Extra");
  CHECK(problem.getResultId() == 10);
  REQUIRE(problem.getNumberOfParts() == 2);
  CHECK(problem.getShapeIdOfPart(0) == 9);
  CHECK(problem.getPartMaximum(0) == 1);
  CHECK(problem.getShapeIdOfPart(1) == a.shapeIndex(firstPiece(a)).value());
  CHECK(problem.getPartMinimum(1) == 1);
  CHECK(problem.getPartMaximum(1) == 2);
  CHECK(shapeContentKey(a.puzzle().getShape(problem.getShapeIdOfPart(1))) ==
        shapeContentKey(b.puzzle().getShape(theirs.getShapeIdOfPart(1))));
  CHECK(rulesOf(a.puzzle(), problem) == rulesOf(b.puzzle(), theirs));
  CHECK(problem.placementAllowed(a.puzzle(), 3, 2));  // green on red
  CHECK_FALSE(problem.placementAllowed(a.puzzle(), 2, 3));
  // this puzzle's problems allow each new color on itself, as after Add color
  for (unsigned int p = 0; p < 2; p++) {
    CHECK(a.puzzle().getProblem(p).placementAllowed(a.puzzle(), 2, 2));
    CHECK(a.puzzle().getProblem(p).placementAllowed(a.puzzle(), 3, 3));
    CHECK_FALSE(a.puzzle().getProblem(p).placementAllowed(a.puzzle(), 3, 2));
  }
}

TEST_CASE("merge apply: a picture comes with the shape that shows it, under an id of this puzzle",
          "[app][merge][sliding]") {
  const std::string first = pngHeader(8, 4);
  const std::string other = pngHeader(6, 6);
  // (the sliding pair of the list's own picture case)
  const auto make = [&](bool otherFirst) {
    Document d(GridKind::Sliding);
    const Id tray = SlidingEdits(d).addStartGoal({3, 2, 1}).value();
    const Id p = d.createProblem().value();
    REQUIRE(d.setResult(p, tray).has_value());
    const Id unit = piece(d, 1, 1, {{0, 0, 0}});
    const Id domino = piece(d, 2, 1, {{0, 0, 0}, {1, 0, 0}});
    REQUIRE(SlidingEdits(d).placeStamp(tray, unit, 0, 0, 0, false).value());
    REQUIRE(SlidingEdits(d).placeStamp(tray, domino, 1, 1, 0, false).value());
    Document::ImageChoice choice;
    if (otherFirst) {
      choice.bytes = other;
      choice.src = {0, 0, 6, 6};
      REQUIRE(d.setShapeImage(unit, choice).has_value());
    }
    choice.bytes = first;
    choice.src = {0, 0, 8, 4};
    REQUIRE(d.setShapeImage(domino, choice).has_value());
    return bytesOf(d);
  };
  Document a = openBytes(make(false));
  const Document b = openBytes(withoutUids(make(true)));
  const Id unit = a.shapeIds()[1];
  const int shown = a.puzzle().getShape(2).getImage().id;
  REQUIRE(a.puzzle().getShape(1).getImage().id == -1);
  // the picture both have has another id there
  REQUIRE(b.puzzle().getShape(2).getImage().id != shown);

  SECTION("the shape kept as it is here: the picture stays out") {
    CHECK_FALSE(merge(a, b).outcome.changed);
  }
  SECTION("the shape taken: its picture is added, the one both have stays one") {
    const Merged m = merge(a, b, [&](const MergePlan& plan, MergeChoices& choices) {
      choices.byItem[itemOfA(plan, MergeSection::Shapes, unit).key] = MergeChoice::TakeB;
    });
    CHECK(m.outcome.added.pictures == 1);
    CHECK(m.outcome.replaced.shapes == 1);
    const int id = a.puzzle().getShape(1).getImage().id;
    REQUIRE(id >= 0);
    CHECK(id != shown);
    const PuzzleImage* image = a.puzzle().findImage(id);
    REQUIRE(image != nullptr);
    CHECK(*image->bytes == other);
    CHECK(image->width == 6);
    CHECK(a.puzzle().getShape(1).getImage().src == b.puzzle().getShape(1).getImage().src);
    CHECK(a.puzzle().getShape(2).getImage().id == shown);
    CHECK(*a.puzzle().findImage(shown)->bytes == first);
    CHECK(allEqual(planOf(a, b)));
  }
}

TEST_CASE("merge apply: the Solver settings, the games and the notes", "[app][merge]") {
  Document a = fixture(On::Cube);
  Document b = fixture(On::Cube);
  const Id p1 = a.problemIds()[0];
  const Id p2 = a.problemIds()[1];

  SECTION("settings") {
    const std::map<std::string, std::string> mine = {{"keepMirrors", "0"}, {"threads", "4"}};
    const std::map<std::string, std::string> theirs = {{"keepMirrors", "1"}, {"threads", "4"}};
    REQUIRE(a.setSolverOptions(p1, mine).has_value());
    REQUIRE(b.setSolverOptions(b.problemIds()[0], theirs).has_value());
    SECTION("kept by default") {
      CHECK_FALSE(merge(a, b).outcome.changed);
      CHECK(problemOf(a, p1).getSolverOptions() == mine);
    }
    SECTION("taken") {
      const Merged m = merge(a, b, everyOf(MergeSection::Settings, MergeChoice::TakeB));
      CHECK(problemOf(a, p1).getSolverOptions() == theirs);
      CHECK(m.outcome.replaced.settings == 1);
      CHECK(m.told.problems == std::vector<Id>{p1});
      // the solved problem's results are untouched
      CHECK(problemOf(a, p1).getSolveState() == ProblemState::Solved);
      CHECK(problemOf(a, p1).getNumberOfSavedSolutions() == 1);
      CHECK(allEqual(planOf(a, b)));
    }
  }
  SECTION("games") {
    REQUIRE(a.setPlayState(p1, game("mine", 3)).has_value());
    REQUIRE(b.setPlayState(b.problemIds()[0], game("theirs", 5)).has_value());
    REQUIRE(b.setPlayState(b.problemIds()[1], game("second", 2)).has_value());
    const Id extra = b.createProblem().value();
    REQUIRE(b.addPiece(extra, b.shapeIds().back()).has_value());
    REQUIRE(b.setPlayState(extra, game("extra", 7)).has_value());
    SECTION("by default: the one only there is added, the one both have stays") {
      const Merged m = merge(a, b);
      const Id added = a.problemIds().back();
      CHECK(gamesOf(a) == std::to_string(p1) + ": mine (3, at 3)\n" + std::to_string(p2) +
                              ": second (2, at 2)\n" + std::to_string(added) +
                              ": extra (7, at 7)\n");
      // a problem added comes with its game
      CHECK(m.outcome.games == std::vector<Id>{p2, added});
      CHECK(m.outcome.added.games == 2);
      // undone, the games are this puzzle's again (merge() checked the
      // bytes; here the game of the problem that is gone)
      REQUIRE(a.undo().has_value());
      CHECK(gamesOf(a) == std::to_string(p1) + ": mine (3, at 3)\n");
      REQUIRE(a.redo().has_value());
      CHECK(a.playStates().size() == 3);
    }
    SECTION("taken") {
      const Merged m = merge(a, b, [&](const MergePlan& plan, MergeChoices& choices) {
        every(MergeChoice::Skip)(plan, choices);
        choices.byItem[itemOfA(plan, MergeSection::Games, p1).key] = MergeChoice::TakeB;
      });
      CHECK(gamesOf(a) == std::to_string(p1) + ": theirs (5, at 5)\n");
      CHECK(m.outcome.games == std::vector<Id>{p1});
      CHECK(m.outcome.replaced.games == 1);
      CHECK(m.outcome.added.games == 0);
    }
    SECTION("left out") {
      const Merged m = merge(a, b, every(MergeChoice::Skip));
      CHECK_FALSE(m.outcome.changed);
      CHECK(m.outcome.games.empty());
    }
  }
  SECTION("notes") {
    REQUIRE(b.setNotes("Theirs").has_value());
    SECTION("both have some") {
      REQUIRE(a.setNotes("Mine").has_value());
      SECTION("kept by default") {
        CHECK_FALSE(merge(a, b).outcome.changed);
      }
      SECTION("taken") {
        const Merged m = merge(a, b, everyOf(MergeSection::Notes, MergeChoice::TakeB));
        CHECK(a.puzzle().getComment() == "Theirs");
        CHECK(m.outcome.replaced.notes == 1);
        CHECK(m.told.what == kChangeNotes);
      }
      SECTION("joined") {
        const Merged m = merge(a, b, everyOf(MergeSection::Notes, MergeChoice::Join));
        CHECK(a.puzzle().getComment() == "Mine\n\nFrom Bob.xmpuzzle:\nTheirs");
        CHECK(m.outcome.added.notes == 1);
      }
    }
    SECTION("none here") {
      REQUIRE(a.setNotes("").has_value());
      SECTION("added by default") {
        const Merged m = merge(a, b);
        CHECK(a.puzzle().getComment() == "Theirs");
        CHECK(m.outcome.added.notes == 1);
      }
      SECTION("left out") {
        CHECK_FALSE(merge(a, b, every(MergeChoice::Skip)).outcome.changed);
      }
    }
  }
}

// ---- solutions and results -------------------------------------------------------------------

TEST_CASE("merge apply: the solutions of a matched problem: united, kept, taken", "[app][merge]") {
  Document a = burrs({0, 1});
  const Document b = burrs({1, 2}, kSolvedMore);
  const Id p = a.problemIds()[0];
  const std::vector<Id> mine = solutionIds(a.puzzle().getProblem(0));
  const std::set<MergeKey> all = keysOf(fixture(On::ManySolutions));
  const std::uint64_t assemblies = a.puzzle().getProblem(0).getNumAssemblies();

  SECTION("united by default: the results stay this puzzle's") {
    const Merged m = merge(a, b);
    CHECK(keysOf(a) == all);
    CHECK(a.puzzle().getProblem(0).getNumAssemblies() == assemblies);
    CHECK(m.outcome.added.solutions == 1);
    CHECK(m.outcome.replaced.solutions == 0);
    CHECK(m.told.what == kChangeSolutions);
    CHECK(m.told.problems == std::vector<Id>{p});
  }
  SECTION("kept") {
    const Merged m = merge(a, b, everyOf(MergeSection::Solutions, MergeChoice::KeepA));
    CHECK_FALSE(m.outcome.changed);
  }
  SECTION("taken: the other puzzle's list and results in place of these") {
    const Merged m = merge(a, b, everyOf(MergeSection::Solutions, MergeChoice::TakeB));
    const Problem& first = a.puzzle().getProblem(0);
    CHECK(keysOf(a) == keysOf(b));
    // the one both have stays the one here; the other's comes after it
    CHECK(solutionIds(first) == std::vector<Id>{mine[1], mine[1] + 1});
    CHECK(first.getNumAssemblies() == 2000);
    CHECK(first.getNumSolutions() == 500);
    CHECK(first.getUsedMs() == 9000);
    CHECK(m.outcome.added.solutions == 1);
    CHECK(m.outcome.replaced.solutions == 1);
    CHECK(m.outcome.solutions == std::map<Id, std::vector<Id>>{{p, {mine[1] + 1}}});
    CHECK(allEqual(planOf(a, b)));
  }
}

TEST_CASE("merge apply: the results of a matched problem, by what each side holds",
          "[app][merge]") {
  const std::set<MergeKey> all = keysOf(fixture(On::ManySolutions));
  const auto none = [] {
    Document d = fixture(On::ManySolutions);
    REQUIRE(d.solveReset(d.problemIds()[0]).has_value());
    return d;
  };
  // what the merged problem must hold: the state, the assemblies counted
  // (0: not asked), the solutions
  const auto holds = [](const Document& d, ProblemState state, std::uint64_t assemblies,
                        const std::set<MergeKey>& keys) {
    const Problem& problem = d.puzzle().getProblem(0);
    CHECK(problem.getSolveState() == state);
    if (assemblies != 0) {
      CHECK(problem.getNumAssemblies() == assemblies);
    }
    CHECK(keysOf(d) == keys);
  };

  SECTION("nothing on either side") {
    Document a = none();
    CHECK_FALSE(merge(a, none()).outcome.changed);
  }
  SECTION("results here, nothing there: this puzzle's") {
    Document a = burrs({0, 1});
    CHECK_FALSE(merge(a, none()).outcome.changed);
  }
  SECTION("nothing here, results there: the other puzzle's, the paused position too") {
    Document a = none();
    const Document b = burrs({1, 2}, kPausedFurther);
    const Merged m = merge(a, b);
    holds(a, ProblemState::Solving, 200, keysOf(b));
    CHECK(a.puzzle().getProblem(0).getNumSolutions() == 40);
    CHECK(a.puzzle().getProblem(0).getUsedMs() == 7000);
    CHECK(m.outcome.added.solutions == 2);
    // ids this problem never used
    CHECK(solutionIds(a.puzzle().getProblem(0)) == std::vector<Id>{4, 5});
    CHECK(allEqual(planOf(a, b)));
  }
  SECTION("solved in both: this puzzle's results, the solutions united") {
    Document a = burrs({0, 1});
    merge(a, burrs({1, 2}, kSolvedMore));
    holds(a, ProblemState::Solved, 1063, all);
    CHECK(a.puzzle().getProblem(0).getNumSolutions() == 314);
  }
  SECTION("solved here, paused there: this puzzle's results, the solutions united") {
    Document a = burrs({0, 1});
    merge(a, burrs({1, 2}, kPaused));
    holds(a, ProblemState::Solved, 1063, all);
  }
  SECTION("solved here, edited since there: this puzzle's results, the solutions united") {
    Document a = burrs({0, 1});
    merge(a, burrs({1, 2}, kUnknown));
    holds(a, ProblemState::Solved, 1063, all);
  }
  SECTION("paused here, solved there: the other puzzle's results, the solutions united") {
    Document a = burrs({0, 1}, kPaused);
    merge(a, burrs({1, 2}, kSolvedMore));
    holds(a, ProblemState::Solved, 2000, all);
    CHECK(a.puzzle().getProblem(0).getNumSolutions() == 500);
    CHECK(a.puzzle().getProblem(0).getUsedMs() == 9000);
  }
  SECTION("edited since here, solved there: the other puzzle's results, the solutions united") {
    Document a = burrs({0, 1}, kUnknown);
    merge(a, burrs({1, 2}, kSolvedMore));
    holds(a, ProblemState::Solved, 2000, all);
  }
  SECTION("edited since in both: no counts, the solutions united") {
    Document a = burrs({0, 1}, kUnknown);
    merge(a, burrs({1, 2}, kUnknown));
    holds(a, ProblemState::Unknown, 0, all);
  }
  SECTION("edited since here, paused there: the paused solve's results, the solutions united") {
    Document a = burrs({0, 1}, kUnknown);
    merge(a, burrs({1, 2}, kPaused));
    holds(a, ProblemState::Solving, 100, all);
  }
  SECTION("paused here, edited since there: this puzzle's results, the solutions united") {
    Document a = burrs({0, 1}, kPaused);
    merge(a, burrs({1, 2}, kUnknown));
    holds(a, ProblemState::Solving, 100, all);
  }
  SECTION("paused in both: one position is kept, with its solutions alone") {
    Document a = burrs({0, 1}, kPaused);
    const Document b = burrs({1, 2}, kPausedFurther);
    const std::set<MergeKey> mine = keysOf(a);
    const Id p = a.problemIds()[0];
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    // nothing to choose for the solutions: they follow the position
    CHECK(itemOfA(plan, MergeSection::Solutions, p).choices.empty());
    const MergeItem& paused = itemOfA(plan, MergeSection::PausedSolves, p);
    CHECK(paused.choices == std::vector<MergeChoice>{MergeChoice::KeepA, MergeChoice::TakeB});

    SECTION("this puzzle's by default") {
      CHECK_FALSE(merge(a, b).outcome.changed);
      holds(a, ProblemState::Solving, 100, mine);
    }
    SECTION("the other puzzle's when chosen") {
      const Merged m = merge(a, b, everyOf(MergeSection::PausedSolves, MergeChoice::TakeB));
      holds(a, ProblemState::Solving, 200, keysOf(b));
      CHECK(a.puzzle().getProblem(0).getNumSolutions() == 40);
      CHECK(m.outcome.added.solutions == 1);
      CHECK(m.outcome.replaced.solutions == 1);
      CHECK(allEqual(planOf(a, b)));
    }
  }
}

TEST_CASE("merge apply: the counts are raised to the list the merge keeps", "[app][merge]") {
  // a solve here that counted fewer than the united list holds
  Document a = burrs({0, 1}, " state=\"2\" assemblies=\"2\" solutions=\"1\"");
  const Document b = burrs({1, 2});
  const Merged m = merge(a, b);
  const Problem& first = a.puzzle().getProblem(0);
  REQUIRE(first.getNumberOfSavedSolutions() == 3);
  std::uint64_t apart = 0;
  for (unsigned int s = 0; s < 3; s++) {
    apart += first.getSavedSolution(s).getDisassemblyInfo() != nullptr ? 1 : 0;
  }
  REQUIRE(apart >= 2);
  CHECK(first.getSolveState() == ProblemState::Solved);
  CHECK(first.getNumAssemblies() == 3);
  CHECK(first.getNumSolutions() == apart);
  CHECK(m.outcome.notes ==
        std::vector<std::string>{"Problem P1: the solve counted 1 solution; the merge keeps " +
                                 std::to_string(apart)});
  // counts that hold the list already stay as they are
  Document c = burrs({0, 1});
  CHECK(merge(c, b).outcome.notes.empty());
  CHECK(c.puzzle().getProblem(0).getNumAssemblies() == 1063);
}

TEST_CASE("merge apply: a solution both have: the one with more of its take-apart is kept",
          "[app][merge]") {
  // here the solution lost its take-apart and the problem was edited since;
  // there it is solved, the solution taken apart
  const auto summaryOnly = [](const std::string& bytes) {
    Document d = openBytes(bytes);
    REQUIRE(d.deleteDisassemblies(d.problemIds()[0], std::nullopt).has_value());
    return withResults(bytesOf(d), 0, kUnknown);
  };
  const std::string file = bytesOf(fixture(On::Cube));
  const Document b = openBytes(file);
  const Solution& theirs = b.puzzle().getProblem(0).getSavedSolution(0);
  REQUIRE(theirs.getDisassembly() != nullptr);

  SECTION("in its place, under a new id") {
    Document a = openBytes(summaryOnly(file));
    const Id p = a.problemIds()[0];
    REQUIRE(a.puzzle().getProblem(0).getSavedSolution(0).getDisassembly() == nullptr);
    const Merged m = merge(a, b);
    const Problem& first = a.puzzle().getProblem(0);
    REQUIRE(first.getNumberOfSavedSolutions() == 1);
    CHECK(first.getSavedSolution(0).getDisassembly() != nullptr);
    CHECK(first.getSavedSolution(0).getAssembly() == theirs.getAssembly());
    CHECK(first.getSavedSolution(0).getId() == 2);
    CHECK(m.outcome.solutions == std::map<Id, std::vector<Id>>{{p, {2}}});
    // nothing was added: the list is as long as it was
    CHECK(m.outcome.added.solutions == 0);
    // solved there, not here: the other puzzle's results
    CHECK(first.getSolveState() == ProblemState::Solved);
    CHECK(first.getNumAssemblies() == 12);
    CHECK(allEqual(planOf(a, b)));
  }
  SECTION("moved to this puzzle's hotspots, its take-apart with it") {
    const std::string moved = hotspotsMoved(file);
    Document a = openBytes(summaryOnly(moved));
    const Merged m = merge(a, b);
    const Problem& first = a.puzzle().getProblem(0);
    REQUIRE(first.getNumberOfSavedSolutions() == 1);
    // as the file with these hotspots has it, states and all
    const Document whole = openBytes(moved);
    const Solution& there = whole.puzzle().getProblem(0).getSavedSolution(0);
    CHECK(first.getSavedSolution(0).getAssembly() == there.getAssembly());
    CHECK_FALSE(first.getSavedSolution(0).getAssembly() == theirs.getAssembly());
    REQUIRE(first.getSavedSolution(0).getDisassembly() != nullptr);
    CHECK(io::problemText(a.puzzle(), first, io::kProblemSolutions) ==
          io::problemText(whole.puzzle(), whole.puzzle().getProblem(0), io::kProblemSolutions));
    CHECK(m.outcome.notMerged == 0);
  }
}

TEST_CASE("merge apply: a solution that no longer fits its pieces is kept as it is",
          "[app][merge]") {
  // the three solutions in a file whose result has since got a cell more
  // to fill (a file another program wrote)
  Puzzle edited = fixture(On::ManySolutions).puzzle();
  Voxel& result = edited.getShape(edited.getProblem(0).getResultId());
  for (unsigned int i = 0; i < result.getXYZ(); i++) {
    if (result.isEmpty(i)) {
      result.setState(i, Voxel::kFilled);
      break;
    }
  }
  const std::string bytes = io::writePuzzle(edited);
  Document a = openBytes(bytes);
  const Id first = a.puzzle().getProblem(0).getSavedSolution(0).getId();
  REQUIRE(a.deleteSolutions(a.problemIds()[0], SolutionsToDelete::After, first).has_value());
  const Document b = openBytes(bytes);

  const Merged m = merge(a, b);
  // the list counted them
  const MergeItem& solutions = itemOfA(m.plan, MergeSection::Solutions, a.problemIds()[0]);
  CHECK(solutions.solutions == MergeSolutionCounts{0, 2, 1, 3});
  CHECK(solutions.detail.ends_with("3 there no longer fit their pieces"));
  // and the merge took the two it lacked, placement for placement
  const Problem& mine = a.puzzle().getProblem(0);
  const Problem& theirs = b.puzzle().getProblem(0);
  REQUIRE(mine.getNumberOfSavedSolutions() == 3);
  for (unsigned int s = 0; s < 3; s++) {
    CHECK(mine.getSavedSolution(s).getAssembly() == theirs.getSavedSolution(s).getAssembly());
  }
  CHECK(m.outcome.added.solutions == 2);
  CHECK(m.outcome.notMerged == 0);
}

TEST_CASE("merge apply: solutions found under other hotspots are moved to this puzzle's",
          "[app][merge]") {
  const std::string file = bytesOf(fixture(On::ManySolutions));
  const std::string moved = hotspotsMoved(file);
  const std::set<MergeKey> all = keysOf(openBytes(file));
  REQUIRE(keysOf(openBytes(moved)) == all);
  const auto hotspots = [](const Document& d) {
    std::vector<std::array<int, 3>> out;
    for (unsigned int s = 0; s < d.puzzle().getNumberOfShapes(); s++) {
      const Voxel& v = d.puzzle().getShape(s);
      out.push_back({v.getHx(), v.getHy(), v.getHz()});
    }
    return out;
  };
  const auto keepOnly = [](Document& d, const std::set<unsigned int>& keep) {
    const std::vector<Id> ids = solutionIds(d.puzzle().getProblem(0));
    for (unsigned int s = 0; s < ids.size(); s++) {
      if (!keep.contains(s)) {
        REQUIRE(d.deleteSolutions(d.problemIds()[0], SolutionsToDelete::One, ids[s]).has_value());
      }
    }
  };

  SECTION("this puzzle's pieces hold solutions: its hotspots stay, the other's are moved") {
    Document a = openBytes(moved);
    keepOnly(a, {0, 1});
    Document b = openBytes(file);
    keepOnly(b, {1, 2});
    const auto mine = hotspots(a);
    REQUIRE(mine != hotspots(b));
    const Merged m = merge(a, b);
    CHECK(hotspots(a) == mine);
    CHECK(keysOf(a) == all);
    CHECK(m.outcome.added.solutions == 1);
    CHECK(m.outcome.notMerged == 0);
    // placed where the same solution stands in the file with these hotspots
    const Document whole = openBytes(moved);
    CHECK(a.puzzle().getProblem(0).getSavedSolution(2).getAssembly() ==
          whole.puzzle().getProblem(0).getSavedSolution(2).getAssembly());
  }
  SECTION("the other way round") {
    Document a = openBytes(file);
    keepOnly(a, {0, 1});
    Document b = openBytes(moved);
    keepOnly(b, {1, 2});
    const Merged m = merge(a, b);
    CHECK(keysOf(a) == all);
    const Document whole = openBytes(file);
    CHECK(a.puzzle().getProblem(0).getSavedSolution(2).getAssembly() ==
          whole.puzzle().getProblem(0).getSavedSolution(2).getAssembly());
    CHECK(m.outcome.notMerged == 0);
  }
  SECTION("nothing is placed on this puzzle's pieces: their hotspots go where a solve puts them") {
    Document a = openBytes(moved);
    REQUIRE(a.solveReset(a.problemIds()[0]).has_value());
    const Document b = openBytes(file);
    const Merged m = merge(a, b);
    CHECK(keysOf(a) == all);
    const Problem& first = a.puzzle().getProblem(0);
    for (unsigned int i = 0; i < first.getNumberOfParts(); i++) {
      CHECK(a.puzzle().getShape(first.getShapeIdOfPart(i)).hasInitialHotspot());
    }
    // the solutions stand as the other puzzle has them
    for (unsigned int s = 0; s < 3; s++) {
      CHECK(first.getSavedSolution(s).getAssembly() ==
            b.puzzle().getProblem(0).getSavedSolution(s).getAssembly());
    }
    CHECK((m.told.what & kChangeShapes) != 0);
    CHECK(m.outcome.added.solutions == 3);
  }
}

// ---- refusals and the verification ------------------------------------------------------------

TEST_CASE("merge apply: refused before anything changes", "[app][merge]") {
  Document a = fixture(On::Cube);
  Document b = fixture(On::Cube);
  const Id spare = b.shapeIds().back();
  fillEmpty(b, spare, 1);
  const Id extra = b.createProblem().value();
  REQUIRE(b.renameProblem(extra, "Extra").has_value());
  REQUIRE(b.addPiece(extra, spare).has_value());
  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));

  SECTION("a list of an earlier state of this puzzle") {
    REQUIRE(a.setNotes("edited since").has_value());
    CHECK(refusedMerge(a, b, plan, {}, Errc::InvalidState) ==
          "The puzzle changed since the list was made: make it again");
  }
  SECTION("a list of an earlier state of the other puzzle") {
    REQUIRE(b.setNotes("edited since").has_value());
    CHECK(refusedMerge(a, b, plan, {}, Errc::InvalidState) ==
          "The puzzle changed since the list was made: make it again");
  }
  SECTION("a list of two other puzzles") {
    Document c = fixture(On::ManySolutions);
    const Document d = fixture(On::ManySolutions);
    MergePlan other = planOf(c, d);
    other.revisionA = a.revision();
    other.revisionB = b.revision();
    CHECK(refusedMerge(a, b, other, {}, Errc::InvalidArgument) ==
          "the list was not made for these two puzzles: make it again");
  }
  SECTION("a choice the list does not offer") {
    MergeChoices choices;
    choices.byItem[itemOfB(plan, MergeSection::Problems, extra).key] = MergeChoice::Union;
    (void)refusedMerge(a, b, plan, choices, Errc::InvalidArgument);
    choices.byItem.clear();
    choices.byItem[static_cast<std::uint32_t>(plan.items.size())] = MergeChoice::KeepA;
    (void)refusedMerge(a, b, plan, choices, Errc::InvalidArgument);
  }
  SECTION("a choice against what a taken item needs") {
    // the problem is added and needs the other puzzle's shape, which this
    // choice would leave out
    const MergeItem& shape = itemOfB(plan, MergeSection::Shapes, spare);
    MergeChoices choices;
    choices.byItem[shape.key] = MergeChoice::KeepA;
    CHECK(refusedMerge(a, b, plan, choices, Errc::InvalidArgument) ==
          shape.subject + " (item " + std::to_string(shape.key) +
              ") cannot be keepA: Problem \xE2\x80\x9C" "Extra\xE2\x80\x9D is taken from "
              "Bob.xmpuzzle and needs it");
    // the resolved choice said outright is the same merge as the default
    choices.byItem[shape.key] = MergeChoice::KeepBoth;
    const Result<MergeOutcome> done = a.applyMerge(b, plan, choices);
    REQUIRE(done.has_value());
    CHECK(done->added.shapes == 1);
    CHECK(done->added.problems == 1);
  }
  SECTION("a group of edits is open") {
    REQUIRE(a.beginGroup("drag").has_value());
    const MergePlan now = planOf(a, b);
    const Result<MergeOutcome> done = a.applyMerge(b, now, {});
    REQUIRE_FALSE(done.has_value());
    CHECK(done.error().code == Errc::InvalidState);
    REQUIRE(a.endGroup().has_value());
    CHECK_FALSE(a.canUndo());
  }
  SECTION("puzzles on two grids") {
    const Document slide = fixture(On::Sliding);
    const Result<MergePlan> refusal = mergePlan(a, slide, kOther);
    REQUIRE(refusal.has_value());
    REQUIRE(refusal->refusal.has_value());
    CHECK(refusedMerge(a, slide, *refusal, {}, Errc::InvalidState) == *refusal->refusal);
  }
}

TEST_CASE("merge apply: refused while either puzzle is being solved", "[app][merge]") {
  Document a = openFixture("SolidSixPieceBurrs.xmpuzzle");
  Document b = openFixture("SolidSixPieceBurrs.xmpuzzle");
  REQUIRE(b.setNotes("more").has_value());
  REQUIRE(a.solveReset(a.problemIds()[0]).has_value());
  const MergePlan into = planOf(a, b);
  const MergePlan from = planOf(b, a);
  SolveOptions options;
  options.disassemble = true;
  options.threads = 1;
  REQUIRE(a.solveStart(a.problemIds()[0], options).has_value());
  // (checked under the problem's lock: the run cannot end meanwhile)
  a.readProblem(0, [&](const Problem&) {
    REQUIRE(a.solving());
    const Result<MergeOutcome> here = a.applyMerge(b, into, {});
    REQUIRE_FALSE(here.has_value());
    CHECK(here.error().code == Errc::InvalidState);
    const std::string notes = b.puzzle().getComment();
    const Result<MergeOutcome> there = b.applyMerge(a, from, {});
    REQUIRE_FALSE(there.has_value());
    CHECK(there.error().code == Errc::InvalidState);
    CHECK(there.error().message == "a problem of Bob.xmpuzzle is being solved: pause it first");
    CHECK(b.puzzle().getComment() == notes);
    CHECK(b.history().undo.size() == 1);
  });
  REQUIRE(a.solveAbort(a.problemIds()[0]).has_value());
}

TEST_CASE("merge apply: more colors than a puzzle holds are not taken", "[app][merge]") {
  Document a = fixture(On::Cube);
  for (unsigned int c = a.puzzle().colorNumber(); c < Puzzle::kMaxColors; c++) {
    REQUIRE(a.addColor(Rgb{static_cast<std::uint8_t>(c), 1, 1}).has_value());
  }
  // there: one of these colors gone and a new one, which would be the 64th
  Document b = openBytes(bytesOf(a));
  REQUIRE(b.deleteColor(b.colorIds()[2]).has_value());
  const Id color = b.addColor(Rgb{0, 128, 0}).value();
  const Id rook = b.createShape(std::array<unsigned int, 3>{1, 1, 1}).value();
  REQUIRE(b.editCells(rook, CellTool::Fixed, color, 0, {{0, 0, 0}}).has_value());
  const Id problem = b.createProblem().value();
  REQUIRE(b.addPiece(problem, rook).has_value());
  const MergePlan plan = planOf(a, b);

  // nothing of it by default, and nothing can be made to
  CHECK_FALSE(merge(a, b).outcome.changed);
  CHECK(a.puzzle().colorNumber() == Puzzle::kMaxColors);
  for (const Id id : {color, rook, problem}) {
    const MergeSection section = id == color  ? MergeSection::Colors
                                 : id == rook ? MergeSection::Shapes
                                              : MergeSection::Problems;
    MergeChoices choices;
    choices.byItem[itemOfB(plan, section, id).key] = MergeChoice::Add;
    (void)refusedMerge(a, b, plan, choices, Errc::InvalidArgument);
  }
  // a list made to say otherwise is refused all the same
  MergePlan forced = plan;
  MergeItem& item = forced.items[itemOfB(plan, MergeSection::Colors, color).key];
  item.choices = {MergeChoice::Add, MergeChoice::Skip};
  item.choice = MergeChoice::Add;
  CHECK(refusedMerge(a, b, forced, {}, Errc::InvalidArgument) ==
        "a puzzle has at most 63 colors");
}

TEST_CASE("merge apply: a merge whose result is not the other puzzle's parts changes nothing",
          "[app][merge]") {
  // The merge keys again what it took and compares it with the other
  // puzzle's before its step is kept. Here the list is made to send two
  // parts to each other's places (its maps, and the items' places with
  // them, so that it still reads as a list of these two puzzles): what is
  // taken through them is not what the other puzzle holds.
  Document a = fixture(On::Cube);
  Document b = fixture(On::Cube);
  const auto swapped = [](MergePlan plan, MergeSection section, PlaceMap MergeMaps::*map,
                          unsigned int first, unsigned int second) {
    std::swap((plan.maps.*map)[first], (plan.maps.*map)[second]);
    for (const MergeItem& it : plan.items) {
      if (it.section == section && plan.data[it.key].placeB == first) {
        plan.data[it.key].placeA = second;
      } else if (it.section == section && plan.data[it.key].placeB == second) {
        plan.data[it.key].placeA = first;
      }
    }
    return plan;
  };

  SECTION("a problem's pieces sent to each other's shapes") {
    const unsigned int one = b.puzzle().getProblem(0).getShapeIdOfPart(1);
    const unsigned int two = b.puzzle().getProblem(0).getShapeIdOfPart(2);
    REQUIRE(shapeContentKey(b.puzzle().getShape(one)) != shapeContentKey(b.puzzle().getShape(two)));
    const Id extra = b.createProblem().value();
    REQUIRE(b.renameProblem(extra, "Extra").has_value());
    REQUIRE(b.addPiece(extra, b.shapeIds()[one]).has_value());
    REQUIRE(b.setPieceCount(extra, b.shapeIds()[two], 1, 3).has_value());
    const MergePlan plan = planOf(a, b);
    const std::string why = refusedMerge(
        a, b, swapped(plan, MergeSection::Shapes, &MergeMaps::shapes, one, two), {},
        Errc::Internal);
    CHECK(why.starts_with("the merge was not applied, and nothing changed: "));
    CHECK_FALSE(a.dirty());
    // the list as it was made merges
    const Result<MergeOutcome> done = a.applyMerge(b, plan, {});
    REQUIRE(done.has_value());
    CHECK(done->added.problems == 1);
  }
  SECTION("a shape's colors sent to each other's") {
    const Id tile = b.createShape(std::array<unsigned int, 3>{1, 1, 1}).value();
    REQUIRE(b.editCells(tile, CellTool::Fixed, b.colorIds()[0], 0, {{0, 0, 0}}).has_value());
    const MergePlan plan = planOf(a, b);
    const std::string why = refusedMerge(
        a, b, swapped(plan, MergeSection::Colors, &MergeMaps::colors, 0, 1), {}, Errc::Internal);
    CHECK(why ==
          "the merge was not applied, and nothing changed: a shape does not have the colors it "
          "has in Bob.xmpuzzle");
    const Result<MergeOutcome> done = a.applyMerge(b, plan, {});
    REQUIRE(done.has_value());
    CHECK(a.puzzle().getShape(9).getColor(0) == 1);
  }
  SECTION("a problem's solutions sent to another problem's pieces") {
    // the solved problem's solution taken for pieces in another order
    Document reset = fixture(On::Cube);
    REQUIRE(reset.solveReset(reset.problemIds()[0]).has_value());
    Document none = openBytes(bytesOf(reset));
    const Problem& solved = b.puzzle().getProblem(0);
    const unsigned int one = solved.getShapeIdOfPart(1);
    const unsigned int two = solved.getShapeIdOfPart(2);
    const MergePlan plan = planOf(none, b);
    INFO(planText(plan));
    const std::string why = refusedMerge(
        none, b, swapped(plan, MergeSection::Shapes, &MergeMaps::shapes, one, two), {},
        Errc::Internal);
    CHECK(why.starts_with("the merge was not applied, and nothing changed: "));
    const Result<MergeOutcome> done = none.applyMerge(b, plan, {});
    REQUIRE(done.has_value());
    CHECK(done->added.solutions == 1);
  }
}

// ---- the other kinds of puzzle: what goes through the general code ------------------------------

TEST_CASE("merge apply: a stacking puzzle: a rod set and a problem on it added", "[app][merge]") {
  Document a = fixture(On::Stacking);
  Document b = fixture(On::Stacking);
  // there the first disc stands last, so its stacks name other places
  const Id disc = b.shapeIds()[0];
  REQUIRE(b.moveShape(disc, static_cast<unsigned int>(b.shapeIds().size() - 1)).has_value());
  const Id rods = StackingEdits(b).addRodSet().value();
  REQUIRE(StackingEdits(b).renameRodSet(rods, "More rods").has_value());
  const Id tower = b.createProblem().value();
  REQUIRE(b.renameProblem(tower, "Tower").has_value());
  REQUIRE(StackingEdits(b).setProblemRodSet(tower, rods).has_value());
  REQUIRE(StackingEdits(b).placeDisc(tower, disc, 0, false).has_value());
  REQUIRE(StackingEdits(b).placeDisc(tower, disc, 1, true).has_value());
  const std::size_t rodSets = a.rodSetIds().size();
  const std::size_t problems = a.problemIds().size();

  const Merged m = merge(a, b);
  CAPTURE(planText(m.plan));
  REQUIRE(a.rodSetIds().size() == rodSets + 1);
  CHECK(a.puzzle().getRodSet(static_cast<unsigned int>(rodSets)).name == "More rods");
  CHECK(m.outcome.added.rodSets == 1);
  REQUIRE(a.problemIds().size() == problems + 1);
  const Problem& added = a.puzzle().getProblem(static_cast<unsigned int>(problems));
  const Problem& theirs = problemOf(b, tower);
  CHECK(added.getName() == "Tower");
  CHECK(added.getRodSetId() == rodSets);
  // the disc is this puzzle's first shape
  REQUIRE_FALSE(added.startStacks().rods.empty());
  REQUIRE(added.startStacks().rods[0].size() == 1);
  CHECK(added.startStacks().rods[0][0].shapeId == 0);
  CHECK(added.startStacks().rods[0][0].instance == theirs.startStacks().rods[0][0].instance);
  REQUIRE(added.goalStacks().rods.size() > 1);
  REQUIRE(added.goalStacks().rods[1].size() == 1);
  CHECK(added.goalStacks().rods[1][0].shapeId == 0);
  CHECK(added.usesShape(0));
  CHECK((m.told.what & kChangeRodSets) != 0);
  // this puzzle's problems still stand on their own rod sets
  CHECK(a.puzzle().getProblem(0).getRodSetId() == 0);
  CHECK(a.puzzle().getProblem(1).getRodSetId() == 1);
  CHECK(allEqual(planOf(a, b)));
}

TEST_CASE("merge apply: a paused stacking problem added beside this puzzle's has no search to "
          "carry on",
          "[app][merge]") {
  Document a = fixture(On::Stacking);
  Document renamed = fixture(On::Stacking);
  REQUIRE(renamed.renameProblem(renamed.problemIds()[0], "Tower there").has_value());
  const Document b = openBytes(
      withResults(bytesOf(renamed), 0, " state=\"1\" assemblies=\"1\" solutions=\"0\""));
  REQUIRE(b.puzzle().getProblem(0).getSolveState() == ProblemState::Solving);
  const std::size_t problems = a.problemIds().size();

  merge(a, b, [&](const MergePlan& plan, MergeChoices& choices) {
    choices.byItem[itemOfA(plan, MergeSection::Problems, a.problemIds()[0]).key] =
        MergeChoice::KeepBoth;
    // (this puzzle's own problem stays as it is)
    everyOf(MergeSection::Solutions, MergeChoice::Skip)(plan, choices);
  });
  REQUIRE(a.problemIds().size() == problems + 1);
  const Problem& copy = a.puzzle().getProblem(static_cast<unsigned int>(problems));
  CHECK(copy.getName() == "Tower there");
  CHECK(copy.getUid() != b.puzzle().getProblem(0).getUid());
  // its search is named by the uid it no longer has
  CHECK(copy.getSolveState() == ProblemState::Unknown);
  CHECK(a.puzzle().getProblem(0).getSolveState() == ProblemState::Unsolved);
}

TEST_CASE("merge apply: the solutions of a sliding, a stacking and a tilted problem come in",
          "[app][merge][sliding]") {
  for (const On on : {On::Sliding, On::Stacking, On::Tilted}) {
    CAPTURE(static_cast<int>(on));
    // there the first problem is solved; here it never was
    Document solved = fixture(on);
    if (on == On::Stacking) {
      SolveOptions o;
      o.disassemble = true;
      o.threads = 1;
      REQUIRE(solved.solveStart(solved.problemIds()[0], o).has_value());
      REQUIRE(solved.solveWait(solved.problemIds()[0]).has_value());
      (void)solved.poll();
    }
    const Document b = openBytes(bytesOf(solved));
    const Problem& theirs = b.puzzle().getProblem(0);
    REQUIRE(theirs.getSolveState() == ProblemState::Solved);
    REQUIRE(theirs.getNumberOfSavedSolutions() > 0);
    Document reset = openBytes(bytesOf(solved));
    REQUIRE(reset.solveReset(reset.problemIds()[0]).has_value());
    Document a = openBytes(bytesOf(reset));
    REQUIRE(a.puzzle().getProblem(0).getSolveState() == ProblemState::Unsolved);
    const Id p = a.problemIds()[0];

    const Merged m = merge(a, b);
    INFO(planText(m.plan));
    const Problem& mine = a.puzzle().getProblem(0);
    // the solutions, the counts and what else the solve left, as the file
    // there holds them
    const unsigned int results = io::kProblemSolutions | io::kProblemCounts |
                                 io::kProblemPending | io::kProblemOtherTilts;
    CHECK(io::problemText(a.puzzle(), mine, results) ==
          io::problemText(b.puzzle(), theirs, results));
    CHECK(m.outcome.added.solutions == theirs.getNumberOfSavedSolutions());
    CHECK(m.outcome.solutions == std::map<Id, std::vector<Id>>{{p, solutionIds(mine)}});
    CHECK(m.outcome.notes.empty());
    CHECK(m.told.what == kChangeSolutions);
    CHECK(allEqual(planOf(a, b)));
  }
}

TEST_CASE("merge apply: a piece and a problem added to a tilted puzzle", "[app][merge]") {
  Document a = fixture(On::Tilted);
  Document b = fixture(On::Tilted);
  const Id fresh = b.createShape().value();
  REQUIRE(b.renameShape(fresh, "More").has_value());
  const Id problem = b.duplicateProblem(b.problemIds()[0]).value();
  REQUIRE(b.renameProblem(problem, "Again").has_value());
  const std::size_t shapes = a.shapeIds().size();
  const std::size_t problems = a.problemIds().size();

  const Merged m = merge(a, b);
  INFO(planText(m.plan));
  REQUIRE(a.shapeIds().size() == shapes + 1);
  CHECK(a.puzzle().getShape(static_cast<unsigned int>(shapes)).getName() == "More");
  REQUIRE(a.problemIds().size() == problems + 1);
  const Problem& added = a.puzzle().getProblem(static_cast<unsigned int>(problems));
  CHECK(added.getName() == "Again");
  CHECK(io::problemDefinitionText(a.puzzle(), added, {}) ==
        io::problemDefinitionText(b.puzzle(), problemOf(b, problem), {}));
  CHECK(allEqual(planOf(a, b)));
}

// ---- sliding: boards, starts and goals, paused searches (the plan's stage 4) ---------------------

namespace {

// A sliding puzzle with two boards and a problem on each, both solvable and
// neither solved: Board 1 of 3 by 2 with a unit piece from (0,0) to (2,0)
// and a domino that starts at (1,1); Board 2 of 2 by 2 with the unit piece
// from (0,0) to (1,1).
std::string twoBoards() {
  Document d(GridKind::Sliding);
  const Id first = SlidingEdits(d).addStartGoal({3, 2, 1}).value();
  const Id second = SlidingEdits(d).addStartGoal({2, 2, 1}).value();
  const Id p1 = d.createProblem().value();
  REQUIRE(d.setResult(p1, first).has_value());
  const Id p2 = d.createProblem().value();
  REQUIRE(d.setResult(p2, second).has_value());
  const Id unit = piece(d, 1, 1, {{0, 0, 0}});
  const Id domino = piece(d, 2, 1, {{0, 0, 0}, {1, 0, 0}});
  REQUIRE(SlidingEdits(d).placeStamp(first, unit, 0, 0, 0, false, p1).value());
  REQUIRE(SlidingEdits(d).placeStamp(first, domino, 1, 1, 0, false, p1).value());
  REQUIRE(SlidingEdits(d).placeStamp(first, unit, 2, 0, 0, true, p1).value());
  REQUIRE(SlidingEdits(d).placeStamp(second, unit, 0, 0, 0, false, p2).value());
  REQUIRE(SlidingEdits(d).placeStamp(second, unit, 1, 1, 0, true, p2).value());
  return bytesOf(d);
}

void solve(Document& d, Id problem) {
  SolveOptions o;
  o.disassemble = true;
  o.threads = 1;
  REQUIRE(d.solveStart(problem, o).has_value());
  REQUIRE(d.solveWait(problem).has_value());
  (void)d.poll();
  REQUIRE(problemOf(d, problem).getSolveState() == ProblemState::Solved);
  REQUIRE(problemOf(d, problem).getNumberOfSavedSolutions() > 0);
}

// What a solve left in a problem, as the file holds it.
std::string resultsOf(const Document& d, const Problem& problem) {
  return io::problemText(d.puzzle(), problem,
                         io::kProblemSolutions | io::kProblemCounts | io::kProblemPending |
                             io::kProblemOtherTilts);
}

std::vector<std::string> warningsOf(const MergePlan& plan, MergeSection section, Id a) {
  return itemOfA(plan, section, a).warnings;
}

const std::string kSearchWhereSliding =
    "The saved search of the solve paused there is in the cache folder of the computer that ran "
    "it, under a name made of the problem\xE2\x80\x99s uid and its definition (its board with the "
    "starts and goals, its pieces and their places in the list), not in the file.";
const std::string kSearchWhereStacking =
    "The saved search of the solve paused there is in the cache folder of the computer that ran "
    "it, under a name made of the problem\xE2\x80\x99s uid and its definition (its rod "
    "set\xE2\x80\x99s rules, its discs and its stacks), not in the file.";
const std::string kSameName =
    " The problem goes by the same name here, so Continue carries the search on where this "
    "computer holds it, and starts over where it does not (it says so first). To carry it on "
    "here from another computer, export it there (File \xE2\x96\xB8 Export \xE2\x96\xB8 Paused "
    "Solver State) and import it here.";
const std::string kAsNamedHere =
    " Continue carries the search on where this computer holds it under the name the problem has "
    "here, and starts over where it does not (it says so first).";
const std::string kCopy =
    "Added beside this puzzle\xE2\x80\x99s (keep both), the problem is a copy with a uid of its "
    "own, which no saved search is named for: it is added with its solutions, as not solved.";
const std::string kTaken = "With its solutions taken, the problem is paused here as it is there.";
const char* const kSlidePaused = " state=\"1\" searchDepth=\"98\"";
const char* const kSlidePausedLess = " state=\"1\" searchDepth=\"61\"";

}  // namespace

TEST_CASE("merge apply: two copies of a sliding puzzle, each solved on another board, with a "
          "game each",
          "[app][merge][sliding]") {
  const std::string base = twoBoards();
  Document a = openBytes(base);
  Document there = openBytes(base);
  const Id first = a.problemIds()[0];
  const Id second = a.problemIds()[1];
  solve(a, first);
  REQUIRE(a.setPlayState(first, game("mine", 3)).has_value());
  solve(there, there.problemIds()[1]);
  REQUIRE(there.setPlayState(there.problemIds()[1], game("theirs", 5)).has_value());
  const Document b = openBytes(bytesOf(there));
  const std::string mine = resultsOf(a, problemOf(a, first));
  const std::vector<Id> shapes = a.shapeIds();

  const Merged m = merge(a, b);
  INFO(planText(m.plan));
  // both boards solved: this puzzle's as it was, the other as the file there has it
  CHECK(problemOf(a, first).getSolveState() == ProblemState::Solved);
  CHECK(resultsOf(a, problemOf(a, first)) == mine);
  CHECK(problemOf(a, second).getSolveState() == ProblemState::Solved);
  CHECK(resultsOf(a, problemOf(a, second)) == resultsOf(b, b.puzzle().getProblem(1)));
  CHECK(m.outcome.added.solutions == b.puzzle().getProblem(1).getNumberOfSavedSolutions());
  CHECK(m.outcome.solutions ==
        std::map<Id, std::vector<Id>>{{second, solutionIds(problemOf(a, second))}});
  // both games
  CHECK(gamesOf(a) == std::to_string(first) + ": mine (3, at 3)\n" + std::to_string(second) +
                          ": theirs (5, at 5)\n");
  CHECK(m.outcome.added.games == 1);
  CHECK(m.outcome.games == std::vector<Id>{second});
  // no shape came or moved: the problem alone is told
  CHECK(a.shapeIds() == shapes);
  CHECK(m.told.problems == std::vector<Id>{second});
  CHECK(m.outcome.notes.empty());
  // merged again, and through a file: nothing more to take
  CHECK_FALSE(merge(a, b).outcome.changed);
  const Document again = openBytes(bytesOf(a));
  for (const MergeItem& it : planOf(again, b).items) {
    INFO(it.subject << ": " << it.detail);
    CHECK((it.status == MergeStatus::Equal || it.status == MergeStatus::OnlyA));
  }
}

TEST_CASE("merge apply: a board added there goes above this puzzle's pieces, the starts and "
          "goals following",
          "[app][merge][sliding]") {
  Document a = fixture(On::Sliding);
  Document b = fixture(On::Sliding);
  // both call their board "Tray"
  REQUIRE(a.renameShape(a.shapeIds()[0], "Tray").has_value());
  REQUIRE(b.renameShape(b.shapeIds()[0], "Tray").has_value());
  // there: a second board of that name with a problem on it, and a new
  // piece that shows a picture
  const Id board = SlidingEdits(b).addStartGoal({2, 2, 1}).value();
  REQUIRE(b.renameShape(board, "Tray").has_value());
  const Id corner = b.createProblem().value();
  REQUIRE(b.renameProblem(corner, "Corner").has_value());
  REQUIRE(b.setResult(corner, board).has_value());
  REQUIRE(b.puzzle().getNumberOfShapes() == 5);
  const Id unit = b.shapeIds()[2];
  REQUIRE(SlidingEdits(b).placeStamp(board, unit, 0, 0, 0, false, corner).value());
  REQUIRE(SlidingEdits(b).placeStamp(board, unit, 1, 1, 0, true, corner).value());
  const Id ell = piece(b, 2, 2, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}});
  REQUIRE(b.renameShape(ell, "Ell").has_value());
  Document::ImageChoice picture;
  picture.bytes = pngHeader(16, 8);
  picture.src = {0, 0, 16, 8};
  REQUIRE(b.setShapeImage(ell, picture).has_value());
  const std::vector<Id> before = a.shapeIds();
  REQUIRE(before.size() == 4);
  const Id p = a.problemIds()[0];
  const std::string results = resultsOf(a, problemOf(a, p));

  const Merged m = merge(a, b);
  INFO(planText(m.plan));
  // the board under a name of its own, said beforehand
  CHECK(m.preview.renames ==
        std::vector<std::string>{"Board \xE2\x80\x9CTray\xE2\x80\x9D of Bob.xmpuzzle is added as "
                                 "\xE2\x80\x9CTray (Bob)\xE2\x80\x9D"});
  // the boards above the pieces, numbered by place; the ids with the shapes
  REQUIRE(m.outcome.shapes.size() == 2);
  CHECK(a.shapeIds() == std::vector<Id>{before[0], m.outcome.shapes[0], before[1], before[2],
                                        before[3], m.outcome.shapes[1]});
  CHECK(a.puzzle().getShape(0).getName() == "sg:1:Tray");
  CHECK(a.puzzle().getShape(1).getName() == "sg:2:Tray (Bob)");
  CHECK(a.puzzle().getShape(5).getName() == "Ell");
  // the shapes now stand as they do there, so the starts and goals name
  // the same places: this puzzle's problem followed its pieces down
  const Problem& mine = problemOf(a, p);
  CHECK(mine.getResultId() == 0);
  CHECK(mine.slideMarks() == b.puzzle().getProblem(0).slideMarks());
  CHECK(mine.getParts() == b.puzzle().getProblem(0).getParts());
  CHECK(sliding::startGoalError(a.puzzle(), 0, &mine).empty());
  CHECK(resultsOf(a, mine) == results);
  // the problem added stands on the board added
  REQUIRE(a.problemIds().size() == 2);
  const Problem& added = a.puzzle().getProblem(1);
  const Problem& theirs = problemOf(b, corner);
  CHECK(added.getName() == "Corner");
  CHECK(added.getResultId() == 1);
  CHECK(added.slideMarks() == theirs.slideMarks());
  CHECK(added.getParts() == theirs.getParts());
  CHECK(sliding::startGoalError(a.puzzle(), 1, &added).empty());
  // the picture came with the piece, under an id of this puzzle
  CHECK(m.outcome.added.pictures == 1);
  const ShapeImages& shown = a.puzzle().getShape(5).getImages();
  REQUIRE(shown.size() == 1);
  const PuzzleImage* image = a.puzzle().findImage(shown[0].id);
  REQUIRE(image != nullptr);
  CHECK(*image->bytes == pngHeader(16, 8));
  // shapes moved in the list: the lists name none, every kind is told
  CHECK(m.told.shapes.empty());
  CHECK(m.told.problems.empty());
  CHECK((m.told.what & (kChangeShapes | kChangeProblems)) == (kChangeShapes | kChangeProblems));
  // all of the other puzzle is here: only the board's name differs
  const MergePlan after = planOf(a, b);
  INFO(planText(after));
  for (const MergeItem& it : after.items) {
    INFO(it.subject << ": " << it.detail);
    CHECK((it.status == MergeStatus::Equal || it.section == MergeSection::Shapes));
  }
  CHECK(itemOfB(after, MergeSection::Shapes, board).detail ==
        "renamed: \xE2\x80\x9CTray (Bob)\xE2\x80\x9D here, \xE2\x80\x9CTray\xE2\x80\x9D there");
  CHECK(count(after, MergeSection::Shapes, MergeStatus::Different) == 1);
  CHECK(count(after, MergeSection::Shapes, MergeStatus::OnlyB) == 0);
  // through a file, and the problem added is solved here
  Document again = openBytes(bytesOf(a));
  CHECK(bytesOf(again) == bytesOf(a));
  solve(again, again.problemIds()[1]);
}

TEST_CASE("merge apply: a shape added to a sliding puzzle, a piece and a board taken in place",
          "[app][merge][sliding]") {
  Document a = fixture(On::Sliding);
  Document b = fixture(On::Sliding);
  const Id p = a.problemIds()[0];
  const std::string results = resultsOf(a, problemOf(a, p));
  const std::string mine = io::problemDefinitionText(a.puzzle(), problemOf(a, p), {});

  SECTION("a piece added stands last, and the solved problem stays as it is") {
    const Id fresh = piece(b, 1, 2, {{0, 0, 0}, {0, 1, 0}});
    REQUIRE(b.renameShape(fresh, "Bar").has_value());
    const std::vector<Id> before = a.shapeIds();
    const Merged m = merge(a, b);
    INFO(planText(m.plan));
    REQUIRE(m.outcome.shapes.size() == 1);
    std::vector<Id> now = before;
    now.push_back(m.outcome.shapes[0]);
    CHECK(a.shapeIds() == now);
    CHECK(a.puzzle().getShape(4).getName() == "Bar");
    CHECK(resultsOf(a, problemOf(a, p)) == results);
    CHECK(io::problemDefinitionText(a.puzzle(), problemOf(a, p), {}) == mine);
    CHECK(allEqual(planOf(a, b)));
  }
  SECTION("a board's name taken: its number stays its place's") {
    REQUIRE(b.renameShape(b.shapeIds()[0], "Tray").has_value());
    const Merged m = merge(a, b, everyOf(MergeSection::Shapes, MergeChoice::TakeB));
    INFO(planText(m.plan));
    CHECK(a.puzzle().getShape(0).getName() == "sg:1:Tray");
    CHECK(m.outcome.replaced.shapes == 1);
    // the same cells: the problem on it is as it was
    CHECK(resultsOf(a, problemOf(a, p)) == results);
    CHECK(io::problemDefinitionText(a.puzzle(), problemOf(a, p), {}) == mine);
    CHECK(allEqual(planOf(a, b)));
  }
  SECTION("a piece of other cells: this puzzle's starts of it go, as the dry run said") {
    // there the domino lost a cell (and with it its start)
    REQUIRE(b.editCells(b.shapeIds()[2], CellTool::Erase, 0, 0, {{1, 0, 0}}).has_value());
    const Id domino = a.shapeIds()[2];
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    const MergeItem& shape = itemOfA(plan, MergeSection::Shapes, domino);
    REQUIRE(shape.status == MergeStatus::Different);
    CHECK(plan.data[shape.key].unmarks ==
          std::vector<std::uint32_t>{itemOfA(plan, MergeSection::Problems, p).key});
    const Merged m = merge(a, b, [&](const MergePlan& now, MergeChoices& choices) {
      choices.byItem[itemOfA(now, MergeSection::Shapes, domino).key] = MergeChoice::TakeB;
    });
    CHECK(m.preview.replaces ==
          std::vector<std::string>{
              "Shape S2 is replaced by Bob.xmpuzzle\xE2\x80\x99s",
              "Problem P1 uses Shape S2: its 1 solution stays, its counts go (as after any edit "
              "of the shape)",
              "Problem P1: its starts and goals of Shape S2 go (they are not the piece as "
              "Bob.xmpuzzle has it)"});
    CHECK(m.outcome.notes ==
          std::vector<std::string>{"Problem P1: its starts and goals of Shape S2 were removed "
                                   "(they are not the piece as Bob.xmpuzzle has it)"});
    const Problem& now = problemOf(a, p);
    // the unit piece's start and goal stay, the domino's start is gone: as there
    CHECK(now.slideMarks() == b.puzzle().getProblem(0).slideMarks());
    CHECK_FALSE(now.slideMarks().empty());
    CHECK(now.getSolveState() == ProblemState::Unknown);
    CHECK(now.getNumberOfSavedSolutions() == 1);
    const MergePlan after = planOf(a, b);
    INFO(planText(after));
    CHECK(count(after, MergeSection::Shapes, MergeStatus::Different) == 0);
    CHECK(itemOfA(after, MergeSection::Problems, p).status == MergeStatus::Equal);
  }
  SECTION("a board of other cells: the starts and goals that still fit stay") {
    // there a cell under the domino's start is a wall now (and the start gone)
    const Voxel& tray = b.puzzle().getShape(0);
    const SlideMarks& marks = b.puzzle().getProblem(0).slideMarks();
    std::optional<CellEdit> wall;
    for (unsigned int i = 0; i < tray.getXYZ(); i++) {
      unsigned int x = 0;
      unsigned int y = 0;
      unsigned int z = 0;
      if (marks.start(i) == 3 && tray.indexToXYZ(i, &x, &y, &z)) {
        wall = CellEdit{static_cast<int>(x), static_cast<int>(y), static_cast<int>(z)};
      }
    }
    REQUIRE(wall.has_value());
    REQUIRE(b.editCells(b.shapeIds()[0], CellTool::Erase, 0, 0, {*wall}).has_value());
    REQUIRE_FALSE(b.puzzle().getProblem(0).slideMarks() == a.puzzle().getProblem(0).slideMarks());
    const Id board = a.shapeIds()[0];
    const Merged m = merge(a, b, [&](const MergePlan& now, MergeChoices& choices) {
      choices.byItem[itemOfA(now, MergeSection::Shapes, board).key] = MergeChoice::TakeB;
    });
    INFO(planText(m.plan));
    CHECK(m.preview.replaces ==
          std::vector<std::string>{
              "Board B1 is replaced by Bob.xmpuzzle\xE2\x80\x99s",
              "Problem P1 uses Board B1: its 1 solution stays, its counts go (as after any edit "
              "of the shape); its starts and goals stay where they still fit the board, and go "
              "where they do not"});
    CHECK(m.outcome.notes ==
          std::vector<std::string>{"Board B1: the starts and goals of S2 did not fit the board "
                                   "as replaced and were removed"});
    const Problem& now = problemOf(a, p);
    CHECK(cellsOf(a.puzzle(), a.puzzle().getShape(0)) == cellsOf(b.puzzle(), b.puzzle().getShape(0)));
    CHECK(now.slideMarks() == b.puzzle().getProblem(0).slideMarks());
    CHECK_FALSE(now.slideMarks().empty());
    CHECK(now.getSolveState() == ProblemState::Unknown);
    CHECK(now.getNumberOfSavedSolutions() == 1);
    const MergePlan after = planOf(a, b);
    INFO(planText(after));
    CHECK(count(after, MergeSection::Shapes, MergeStatus::Different) == 0);
    CHECK(itemOfA(after, MergeSection::Problems, p).status == MergeStatus::Equal);
  }
  SECTION("a problem of other starts taken in place, with the piece it needs") {
    // there the third piece has a start too, and the problem was solved again
    const Id tray = b.shapeIds()[0];
    REQUIRE(SlidingEdits(b).placeStamp(tray, b.shapeIds()[3], 0, 1, 0, false).value());
    solve(b, b.problemIds()[0]);
    const Document theirs = openBytes(bytesOf(b));
    const Merged m = merge(a, theirs, everyOf(MergeSection::Problems, MergeChoice::TakeB));
    INFO(planText(m.plan));
    const Problem& now = problemOf(a, p);
    CHECK(now.slideMarks() == theirs.puzzle().getProblem(0).slideMarks());
    CHECK(resultsOf(a, now) == resultsOf(theirs, theirs.puzzle().getProblem(0)));
    CHECK(m.outcome.replaced.problems == 1);
    CHECK(allEqual(planOf(a, theirs)));
  }
}

TEST_CASE("merge apply: a start or a goal that would pass the 255th shape is refused, in the "
          "list and at the merge",
          "[app][merge][sliding]") {
  // a board, a problem on it and 253 unit pieces (254 shapes)
  Document made(GridKind::Sliding);
  const Id tray = SlidingEdits(made).addStartGoal({3, 2, 1}).value();
  REQUIRE(made.setResult(made.createProblem().value(), tray).has_value());
  for (int k = 0; k < 253; k++) {
    (void)piece(made, 1, 1, {{0, 0, 0}});
  }
  const std::string base = bytesOf(made);
  const std::string past = "would stand past the 255th place in the list";

  SECTION("a board added would move this puzzle's last piece with a start past it") {
    // here the 255th shape has a start
    Document a = openBytes(base);
    const Id last = piece(a, 1, 1, {{0, 0, 0}});
    REQUIRE(SlidingEdits(a).placeStamp(a.shapeIds()[0], last, 0, 0, 0, false).value());
    REQUIRE(a.puzzle().getProblem(0).slideMarks().start(
                a.puzzle().getShape(0).getIndex(0, 1, 0)) +
                a.puzzle().getProblem(0).slideMarks().start(
                    a.puzzle().getShape(0).getIndex(0, 0, 0)) ==
            SlideMarks::kMaxMark);
    // there: a second board, and a problem on it
    Document b = openBytes(base);
    const Id board = SlidingEdits(b).addStartGoal({2, 2, 1}).value();
    const Id second = b.createProblem().value();
    REQUIRE(b.setResult(second, board).has_value());
    MergePlan plan = planOf(a, b);
    const MergeItem& shape = itemOfB(plan, MergeSection::Shapes, board);
    CHECK(shape.choices.empty());
    CHECK(shape.choice == MergeChoice::Skip);
    CHECK(shape.warnings ==
          std::vector<std::string>{
              "cannot be added: a board goes above the pieces, and Shape S254, which has a start "
              "or a goal here, would move past the 255th place in the list, where a shape can "
              "have none"});
    const MergeItem& problem = itemOfB(plan, MergeSection::Problems, second);
    CHECK(problem.choices.empty());
    CHECK(problem.warnings ==
          std::vector<std::string>{"needs Board B2 of Bob.xmpuzzle, which cannot be added"});
    // nothing of it is taken
    const std::string marks = io::problemDefinitionText(a.puzzle(), a.puzzle().getProblem(0), {});
    CHECK_FALSE(merge(a, b).outcome.changed);
    // a list that offered it all the same: refused before anything changes
    plan.items[shape.key].choices = {MergeChoice::Add, MergeChoice::Skip};
    MergeChoices choices;
    choices.byItem[shape.key] = MergeChoice::Add;
    const std::string why = refusedMerge(a, b, plan, choices, Errc::InvalidArgument);
    CHECK(why == "Shape S254 has a start or a goal and " + past +
                     ", where a shape can have none");
    CHECK(io::problemDefinitionText(a.puzzle(), a.puzzle().getProblem(0), {}) == marks);
  }
  SECTION("a piece of the other puzzle with a start would stand past it here") {
    // here two more pieces; there another one, the 255th there, with a start
    Document a = openBytes(base);
    (void)piece(a, 1, 1, {{0, 0, 0}});
    (void)piece(a, 2, 1, {{0, 0, 0}, {1, 0, 0}});
    Document b = openBytes(base);
    const Id bar = piece(b, 3, 1, {{0, 0, 0}, {1, 0, 0}, {2, 0, 0}});
    REQUIRE(b.renameShape(bar, "Bar").has_value());
    REQUIRE(SlidingEdits(b).placeStamp(b.shapeIds()[0], bar, 0, 0, 0, false).value());
    MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    const Id p = a.problemIds()[0];
    const MergeItem& problem = itemOfA(plan, MergeSection::Problems, p);
    CHECK(problem.status == MergeStatus::Different);
    CHECK(problem.choices.empty());
    CHECK(problem.warnings ==
          std::vector<std::string>{
              "has a start or a goal of Shape \xE2\x80\x9C" "Bar\xE2\x80\x9D, which " + past +
              " here: only the first 255 shapes can have one"});
    // the piece itself comes, without the start
    const std::size_t shapes = a.shapeIds().size();
    const Merged m = merge(a, b);
    CHECK(a.shapeIds().size() == shapes + 1);
    CHECK(a.puzzle().getShape(static_cast<unsigned int>(shapes)).getName() == "Bar");
    CHECK(a.puzzle().getProblem(0).slideMarks().empty());
    // a list that offered the problem all the same: refused before anything changes
    MergePlan again = planOf(a, b);
    const MergeItem& still = itemOfA(again, MergeSection::Problems, p);
    REQUIRE(still.choices.empty());
    again.items[still.key].choices = {MergeChoice::KeepA, MergeChoice::TakeB};
    MergeChoices choices;
    choices.byItem[still.key] = MergeChoice::TakeB;
    const std::string why = refusedMerge(a, b, again, choices, Errc::InvalidArgument);
    CHECK(why.find(past) != std::string::npos);
  }
}

TEST_CASE("merge apply: the words of a paused sliding solve, case by case",
          "[app][merge][sliding]") {
  const std::string base = twoBoards();
  const Document unsolved = openBytes(base);
  const Id p = unsolved.problemIds()[0];
  const Document paused = openBytes(withResults(base, 0, kSlidePaused));
  REQUIRE(paused.puzzle().getProblem(0).getSolveState() == ProblemState::Solving);
  Document solving = openBytes(base);
  solve(solving, solving.problemIds()[0]);
  const Document solved = openBytes(bytesOf(solving));

  SECTION("paused there, not solved here: paused here with its solutions") {
    const MergePlan plan = planOf(unsolved, paused);
    const MergeItem& item = itemOfA(plan, MergeSection::PausedSolves, p);
    CHECK(item.status == MergeStatus::OnlyB);
    CHECK(item.detail == "there: paused 98 moves deep");
    CHECK(item.choices.empty());
    CHECK(item.warnings == std::vector<std::string>{kTaken, kSearchWhereSliding + kSameName});
  }
  SECTION("paused there, solved here: this puzzle's results stay") {
    const MergePlan plan = planOf(solved, paused);
    CHECK(warningsOf(plan, MergeSection::PausedSolves, solved.problemIds()[0]) ==
          std::vector<std::string>{
              "This puzzle\xE2\x80\x99s solve of the problem is finished: its results are kept, "
              "and the position paused there is not taken."});
  }
  SECTION("paused here, solved there: solved here once the solutions are united") {
    const MergePlan plan = planOf(paused, solved);
    const MergeItem& item = itemOfA(plan, MergeSection::PausedSolves, paused.problemIds()[0]);
    CHECK(item.status == MergeStatus::OnlyA);
    CHECK(item.detail == "here: paused 98 moves deep");
    CHECK(item.warnings ==
          std::vector<std::string>{
              "Bob.xmpuzzle\xE2\x80\x99s solve of the problem is finished: with the solutions "
              "united the problem is solved here, and the position paused here is dropped from "
              "the file (its saved search stays in the cache folder: nothing is deleted)."});
  }
  SECTION("paused here, not solved there: nothing to say") {
    const MergePlan plan = planOf(paused, unsolved);
    CHECK(warningsOf(plan, MergeSection::PausedSolves, paused.problemIds()[0]).empty());
  }
  SECTION("paused in both, at other depths: one position is kept") {
    const Document less = openBytes(withResults(base, 0, kSlidePausedLess));
    const MergePlan plan = planOf(paused, less);
    const MergeItem& item = itemOfA(plan, MergeSection::PausedSolves, paused.problemIds()[0]);
    CHECK(item.detail ==
          "here: paused 98 moves deep; there: paused 61 moves deep; one position is kept");
    CHECK(item.choices == std::vector<MergeChoice>{MergeChoice::KeepA, MergeChoice::TakeB});
    CHECK(item.warnings ==
          std::vector<std::string>{
              "Two paused searches cannot be merged: one position is kept, with its counts and "
              "its solutions, and the other is dropped from the merged file. No saved search is "
              "moved or deleted.",
              kSearchWhereSliding + kSameName});
  }
  SECTION("paused there under another name: Continue starts over here") {
    // here a piece was made and moved up among the pieces
    Document a = openBytes(base);
    const Id made = a.createShape().value();
    REQUIRE(a.moveShape(made, 2).has_value());
    const MergePlan plan = planOf(a, paused);
    INFO(planText(plan));
    CHECK(warningsOf(plan, MergeSection::PausedSolves, a.problemIds()[0]) ==
          std::vector<std::string>{
              kTaken, kSearchWhereSliding +
                          " The problem goes by another name here (its pieces stand at other "
                          "places in the list), so Continue starts over here (it says so first); "
                          "the search itself is carried on from Bob.xmpuzzle."});
  }
  SECTION("paused there, the problem renamed there: a copy beside this one has no search") {
    Document renamed = openBytes(base);
    REQUIRE(renamed.renameProblem(renamed.problemIds()[0], "Other name").has_value());
    const Document b = openBytes(withResults(bytesOf(renamed), 0, kSlidePaused));
    const MergePlan plan = planOf(unsolved, b);
    CHECK(warningsOf(plan, MergeSection::PausedSolves, p) ==
          std::vector<std::string>{kTaken, kSearchWhereSliding + kSameName, kCopy});
  }
  SECTION("paused there, the problems differ: the position stays with its problem") {
    Document edited = openBytes(base);
    REQUIRE(SlidingEdits(edited)
                .clearStamps(edited.shapeIds()[0], true, edited.problemIds()[0])
                .value());
    const Document b = openBytes(withResults(bytesOf(edited), 0, kSlidePaused));
    const MergePlan plan = planOf(unsolved, b);
    INFO(planText(plan));
    const MergeItem& item = itemOfA(plan, MergeSection::PausedSolves, p);
    CHECK(item.detail == "there: paused 98 moves deep");
    CHECK(item.warnings ==
          std::vector<std::string>{
              "The problems differ, so a position stays with its own problem: "
              "Bob.xmpuzzle\xE2\x80\x99s is paused here where its problem is taken in place of "
              "this one.",
              kSearchWhereSliding + kAsNamedHere, kCopy});
  }
  SECTION("a paused problem only the other puzzle has") {
    Document more = openBytes(base);
    const Id third = more.duplicateProblem(more.problemIds()[0]).value();
    REQUIRE(more.renameProblem(third, "Third").has_value());
    const Document b = openBytes(withResults(bytesOf(more), 2, kSlidePaused));
    REQUIRE(b.puzzle().getProblem(2).getSolveState() == ProblemState::Solving);
    const MergePlan plan = planOf(unsolved, b);
    const MergeItem& item = itemOfB(plan, MergeSection::Problems, b.problemIds()[2]);
    CHECK(item.detail == "2 pieces, no solutions, paused");
    CHECK(item.warnings ==
          std::vector<std::string>{"Its solve is paused there: added, it is paused here too. " +
                                   kSearchWhereSliding + kAsNamedHere});
    // added, it is paused here
    Document a = openBytes(base);
    merge(a, b);
    REQUIRE(a.problemIds().size() == 3);
    CHECK(a.puzzle().getProblem(2).getSolveState() == ProblemState::Solving);
    CHECK(a.puzzle().getProblem(2).getUid() == b.puzzle().getProblem(2).getUid());
  }
}

TEST_CASE("merge apply: a sliding solve paused there is paused here, and carried on where its "
          "search is",
          "[app][merge][sliding][parallel]") {
  const ScratchDir ran("merge_slide_ran");      // the cache folder of the computer that ran it
  const ScratchDir other("merge_slide_other");  // another computer's
  const std::string there = (ran.path() / "sliding").string();
  const std::string elsewhere = (other.path() / "sliding").string();
  SolveOptions o;
  o.disassemble = true;
  o.threads = 2;
  o.sliding.nested = true;
  o.sliding.workDir = there;
  o.sliding.maxDepth = 6;
  const auto run = [](Document& d, Id problem, const SolveOptions& options, bool carryOn) {
    const Result<void> began =
        carryOn ? d.solveResume(problem, options) : d.solveStart(problem, options);
    INFO((began ? std::string() : began.error().message));
    REQUIRE(began.has_value());
    REQUIRE(d.solveWait(problem).has_value());
    (void)d.poll();
  };
  // there: the fifteen puzzle paused six moves deep
  Document solving = openFixture("sliding/slide_swapped_fifteen.xmpuzzle");
  run(solving, solving.problemIds()[0], o, false);
  REQUIRE(solving.solveState(solving.problemIds()[0]) == SolveState::Paused);
  const Document b = openBytes(bytesOf(solving));
  const Problem& theirs = b.puzzle().getProblem(0);
  REQUIRE(theirs.getSolveState() == ProblemState::Solving);
  REQUIRE(theirs.getSearchDepth() == 6);

  SECTION("into a copy never solved") {
    Document a = openFixture("sliding/slide_swapped_fifteen.xmpuzzle");
    const Id p = a.problemIds()[0];
    const Merged m = merge(a, b);
    INFO(planText(m.plan));
    CHECK(warningsOf(m.plan, MergeSection::PausedSolves, p) ==
          std::vector<std::string>{kTaken, kSearchWhereSliding + kSameName});
    // paused here with the counts there
    CHECK(problemOf(a, p).getSolveState() == ProblemState::Solving);
    CHECK(resultsOf(a, problemOf(a, p)) == resultsOf(b, theirs));
    CHECK(m.outcome.notes.empty());
    // on another computer Continue starts over; on the one that ran it, it
    // carries the search on
    CHECK(a.continueStartsOver(p, elsewhere).value());
    CHECK_FALSE(a.continueStartsOver(p, there).value());
    SolveOptions further = o;
    further.sliding.maxDepth = 8;
    run(a, p, further, true);
    REQUIRE(a.solveState(p) == SolveState::Paused);
    CHECK(problemOf(a, p).getSearchDepth() == 8);
  }
  SECTION("into a copy whose pieces stand elsewhere: another name, said in the notes") {
    Document a = openFixture("sliding/slide_swapped_fifteen.xmpuzzle");
    const Id made = a.createShape().value();
    REQUIRE(a.moveShape(made, 1).has_value());
    const Id p = a.problemIds()[0];
    const Merged m = merge(a, b);
    INFO(planText(m.plan));
    CHECK(problemOf(a, p).getSolveState() == ProblemState::Solving);
    CHECK(m.outcome.notes ==
          std::vector<std::string>{
              "Problem \xE2\x80\x9CSTART/GOAL 1\xE2\x80\x9D: the search paused in Bob.xmpuzzle is "
              "saved under another name than the problem has here: Continue starts over"});
    CHECK(a.continueStartsOver(p, there).value());
  }
  SECTION("a board added to the paused puzzle is left out unless chosen") {
    // this puzzle is the paused one; there a second board was added
    Document a = openBytes(bytesOf(solving));
    const Id p = a.problemIds()[0];
    REQUIRE_FALSE(a.continueStartsOver(p, there).value());
    Document more = openFixture("sliding/slide_swapped_fifteen.xmpuzzle");
    const Id board = SlidingEdits(more).addStartGoal({2, 2, 1}).value();
    const Id second = more.createProblem().value();
    REQUIRE(more.setResult(second, board).has_value());
    const MergePlan plan = planOf(a, more);
    INFO(planText(plan));
    const MergeItem& shape = itemOfB(plan, MergeSection::Shapes, board);
    CHECK(shape.choices == std::vector<MergeChoice>{MergeChoice::Add, MergeChoice::Skip});
    CHECK(shape.choice == MergeChoice::Skip);
    CHECK(shape.warnings ==
          std::vector<std::string>{
              "Added, it goes above the pieces, and every piece moves one place down the list. "
              "A paused sliding search is saved under a name made of its pieces\xE2\x80\x99 "
              "places: Problem \xE2\x80\x9CSTART/GOAL 1\xE2\x80\x9D would no longer find its "
              "saved search, and Continue would start over. Left out unless chosen."});
    const MergeItem& problem = itemOfB(plan, MergeSection::Problems, second);
    CHECK(problem.choice == MergeChoice::Skip);
    CHECK(problem.warnings ==
          std::vector<std::string>{"needs Board B2, which is left out unless chosen (see "
                                   "there): left out with it."});
    // by default nothing is lost: the paused solve stays as it is
    {
      const Merged m = merge(a, more);
      CHECK_FALSE(m.outcome.changed);
      CHECK_FALSE(a.continueStartsOver(p, there).value());
    }
    // chosen: the board comes, and the notes say what it cost
    const Merged m = merge(a, more, [&](const MergePlan& now, MergeChoices& choices) {
      choices.byItem[itemOfB(now, MergeSection::Problems, second).key] = MergeChoice::Add;
    });
    CHECK(m.preview.pulledIn == std::vector<std::uint32_t>{shape.key});
    CHECK(a.puzzle().getNumberOfShapes() == more.puzzle().getNumberOfShapes());
    CHECK(problemOf(a, p).getSolveState() == ProblemState::Solving);
    CHECK(m.outcome.notes ==
          std::vector<std::string>{
              "Problem \xE2\x80\x9CSTART/GOAL 1\xE2\x80\x9D: its paused search is saved under the "
              "name the problem had before the merge (its pieces moved in the list): Continue "
              "starts over; undo the merge to carry the search on"});
    CHECK(a.continueStartsOver(p, there).value());
    REQUIRE(a.undo().has_value());
    CHECK_FALSE(a.continueStartsOver(p, there).value());
  }
}

// ---- stacking: rod sets, paused searches -------------------------------------------------------

TEST_CASE("merge apply: a rod set replaced: its name, or its rules under this puzzle's problems",
          "[app][merge][stacking]") {
  Document a = fixture(On::Stacking);
  Document b = fixture(On::Stacking);
  const Id hanoi = a.problemIds()[0];
  solve(a, hanoi);
  const unsigned int saved = problemOf(a, hanoi).getNumberOfSavedSolutions();
  const std::string results = resultsOf(a, problemOf(a, hanoi));

  SECTION("its name alone") {
    REQUIRE(StackingEdits(b).renameRodSet(b.rodSetIds()[0], "Other name").has_value());
    const Merged m = merge(a, b, everyOf(MergeSection::RodSets, MergeChoice::TakeB));
    INFO(planText(m.plan));
    CHECK(a.puzzle().getRodSet(0).name == "Other name");
    CHECK(m.outcome.replaced.rodSets == 1);
    CHECK(m.preview.replaces ==
          std::vector<std::string>{"Rod set \xE2\x80\x9CHanoi\xE2\x80\x9D is replaced by "
                                   "Bob.xmpuzzle\xE2\x80\x99s"});
    CHECK((m.told.what & kChangeRodSets) != 0);
    // the rules are the same: the solved problem on it stays solved
    CHECK(resultsOf(a, problemOf(a, hanoi)) == results);
    const MergePlan after = planOf(a, b);
    CHECK(count(after, MergeSection::RodSets, MergeStatus::Different) == 0);
    CHECK(itemOfA(after, MergeSection::Problems, hanoi).status == MergeStatus::Equal);
  }
  SECTION("its rules: the problems on it keep their solutions and lose their counts") {
    stacking::RodSet rules = b.puzzle().getRodSet(0);
    rules.rodCount = 4;
    REQUIRE(StackingEdits(b).setRodSetRules(b.rodSetIds()[0], rules).has_value());
    const Merged m = merge(a, b, everyOf(MergeSection::RodSets, MergeChoice::TakeB));
    INFO(planText(m.plan));
    CHECK(a.puzzle().getRodSet(0) == b.puzzle().getRodSet(0));
    CHECK(m.preview.replaces ==
          std::vector<std::string>{
              "Rod set \xE2\x80\x9CHanoi\xE2\x80\x9D is replaced by Bob.xmpuzzle\xE2\x80\x99s",
              "Problem \xE2\x80\x9CHanoi\xE2\x80\x9D stands on Rod set \xE2\x80\x9CHanoi\xE2\x80\x9D: "
              "its " + std::to_string(saved) + (saved == 1 ? " solution stays" : " solutions stay") +
                  ", its counts go (as after any change of the rules)"});
    const Problem& now = problemOf(a, hanoi);
    CHECK(now.getSolveState() == ProblemState::Unknown);
    CHECK(now.getNumberOfSavedSolutions() == saved);
    // its stacks have the rods of the new rules, as the problem there has
    CHECK(now.startStacks().rods.size() == 4);
    CHECK(now.startStacks() == b.puzzle().getProblem(0).startStacks());
    CHECK(now.goalStacks() == b.puzzle().getProblem(0).goalStacks());
    // the other rod set and the problem on it are untouched
    CHECK(a.puzzle().getProblem(1).getRodSetId() == 1);
    const MergePlan after = planOf(a, b);
    INFO(planText(after));
    CHECK(count(after, MergeSection::RodSets, MergeStatus::Different) == 0);
    CHECK(itemOfA(after, MergeSection::Problems, hanoi).status == MergeStatus::Equal);
  }
  SECTION("a problem taken with the rod set it stands on") {
    stacking::RodSet rules = b.puzzle().getRodSet(0);
    rules.rodCount = 4;
    REQUIRE(StackingEdits(b).setRodSetRules(b.rodSetIds()[0], rules).has_value());
    solve(b, b.problemIds()[0]);
    const Document theirs = openBytes(bytesOf(b));
    const Merged m = merge(a, theirs, every(MergeChoice::TakeB));
    INFO(planText(m.plan));
    CHECK(a.puzzle().getRodSet(0) == theirs.puzzle().getRodSet(0));
    CHECK(resultsOf(a, problemOf(a, hanoi)) == resultsOf(theirs, theirs.puzzle().getProblem(0)));
    CHECK(allEqual(planOf(a, theirs)));
  }
}

TEST_CASE("merge apply: a stacking solve paused there is paused here; its search stays where "
          "it ran",
          "[app][merge][stacking]") {
  Document a = fixture(On::Stacking);
  const Id p = a.problemIds()[0];
  const Document b = openBytes(
      withResults(bytesOf(fixture(On::Stacking)), 0, " state=\"1\" assemblies=\"1\" solutions=\"0\""));
  REQUIRE(b.puzzle().getProblem(0).getSolveState() == ProblemState::Solving);

  const Merged m = merge(a, b);
  INFO(planText(m.plan));
  const MergeItem& item = itemOfA(m.plan, MergeSection::PausedSolves, p);
  CHECK(item.status == MergeStatus::OnlyB);
  CHECK(item.detail == "there: paused");
  CHECK(item.warnings == std::vector<std::string>{kTaken, kSearchWhereStacking + kSameName});
  CHECK(problemOf(a, p).getSolveState() == ProblemState::Solving);
  // the problem goes by the name it has there: nothing to say
  CHECK(m.outcome.notes.empty());
  CHECK(allEqual(planOf(a, b)));
}

// ---- tilted: one tray, one board ---------------------------------------------------------------

TEST_CASE("merge apply: tilted puzzles: the trays the same or nothing merged, the board matched "
          "with the board",
          "[app][merge][tilted]") {
  Document a = fixture(On::Tilted);
  SECTION("different trays: refused, and nothing changes") {
    // the same tray one square wider
    const tilted::Tray mine = *a.puzzle().tray();
    const Document b = std::move(
        Document::newTilted(tilted::withSize(mine, mine.width + 1, mine.height)).value());
    Result<MergePlan> plan = app::mergePlan(a, b, kOther);
    REQUIRE(plan.has_value());
    REQUIRE(plan->refusal.has_value());
    CHECK(*plan->refusal ==
          "The two puzzles have different trays: a Tilted Square puzzle has one");
    CHECK(plan->items.empty());
    const std::string why = refusedMerge(a, b, *plan, {}, Errc::InvalidState);
    CHECK(why == *plan->refusal);
  }
  SECTION("the same tray: the board is this puzzle's board, whatever else differs") {
    Document b = fixture(On::Tilted);
    // there a piece stands first among the pieces, and the board has a border
    const Id moved = b.shapeIds().back();
    REQUIRE(b.moveShape(moved, 1).has_value());
    REQUIRE(b.puzzle().getShape(0).getUid() == a.puzzle().getShape(0).getUid());
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    CHECK(plan.maps.shapes[0] == 0);
    const MergeItem& board = itemOfA(plan, MergeSection::Shapes, a.shapeIds()[0]);
    CHECK(board.b == b.shapeIds()[0]);
    CHECK(board.subject.starts_with("Board"));
    CHECK(plan.data[board.key].board);
    // the pieces are matched whatever their places: nothing to merge
    CHECK(allEqual(plan));
    CHECK_FALSE(merge(a, b).outcome.changed);
  }
  SECTION("the same tray, two files without shape uids: board 0 with board 0") {
    // (uids made of the place say nothing: the board is still paired first)
    Document b = fixture(On::Tilted);
    const Id fresh = b.createShape().value();
    REQUIRE(b.renameShape(fresh, "More").has_value());
    const MergePlan plan = planOf(a, b);
    CHECK(plan.maps.shapes[0] == 0);
    CHECK(count(plan, MergeSection::Shapes, MergeStatus::OnlyB) == 1);
    const Merged m = merge(a, b);
    CHECK(a.puzzle().getShape(0).getUid() == b.puzzle().getShape(0).getUid());
    CHECK(a.puzzle().tray().has_value());
    CHECK(io::trayText(a.puzzle()) == io::trayText(b.puzzle()));
    CHECK(allEqual(planOf(a, b)));
  }
}

// ---- what holds of any two puzzles --------------------------------------------------------------

namespace {

// A few edits of a copy of the many-solutions fixture, by `seed`: solutions
// deleted, shapes and problems added under names of this side (`side`), and
// with `colors` colors added and painted with. Each side only adds parts
// (its shapes `wide` by `high`, so that no shape of one side is a shape of
// the other), so that a merge has nothing to choose between.
Document edited(unsigned int seed, const std::string& side, int wide, int high, bool colors) {
  std::mt19937 rng(seed);
  const auto upTo = [&rng](unsigned int n) { return static_cast<unsigned int>(rng() % n); };
  Document d = fixture(On::ManySolutions);
  const Id first = d.problemIds()[0];
  std::vector<Id> shapes;
  std::vector<Id> palette;
  unsigned int names = 0;
  for (unsigned int edit = 0; edit < 6; edit++) {
    switch (upTo(colors ? 5 : 4)) {
      case 0: {
        // one saved solution less, while there are two
        const std::vector<Id> ids = solutionIds(d.puzzle().getProblem(0));
        if (ids.size() > 1) {
          const Id gone = ids[upTo(static_cast<unsigned int>(ids.size()))];
          REQUIRE(d.deleteSolutions(first, SolutionsToDelete::One, gone).has_value());
        }
        break;
      }
      case 1:
      case 2: {
        // a shape of a few cells
        const Id shape = d.createShape(std::array<unsigned int, 3>{static_cast<unsigned int>(wide),
                                                                    static_cast<unsigned int>(high),
                                                                    1})
                             .value();
        std::vector<CellEdit> cells = {{0, 0, 0}};
        for (int x = 0; x < wide; x++) {
          for (int y = 0; y < high; y++) {
            if ((x != 0 || y != 0) && upTo(2) == 0) {
              cells.push_back({x, y, 0});
            }
          }
        }
        const Id color =
            palette.empty() ? 0 : palette[upTo(static_cast<unsigned int>(palette.size()))];
        REQUIRE(d.editCells(shape, CellTool::Fixed, color, 0, cells).has_value());
        REQUIRE(d.renameShape(shape, side + " shape " + std::to_string(++names)).has_value());
        shapes.push_back(shape);
        break;
      }
      case 3: {
        // a problem of the shapes added so far (with none it would be the
        // other side's problem without pieces: the same problem)
        if (shapes.empty()) {
          break;
        }
        const Id problem = d.createProblem().value();
        REQUIRE(d.renameProblem(problem, side + " problem " + std::to_string(++names))
                    .has_value());
        for (const Id shape : shapes) {
          REQUIRE(d.setPieceCount(problem, shape, 1, 1 + upTo(2)).has_value());
        }
        break;
      }
      default: {
        const auto channel = [&] { return static_cast<std::uint8_t>(1 + upTo(250)); };
        palette.push_back(d.addColor(Rgb{channel(), channel(), channel()}).value());
        break;
      }
    }
  }
  return openBytes(bytesOf(d));
}

// After a merge by the defaults: each united list holds this puzzle's
// solutions and the other's, by the keys the list was made with.
void holdsBoth(const Document& merged, const MergePlan& plan) {
  for (const MergeSolutionKeys& keys : plan.solutionKeys) {
    const Problem& problem = merged.puzzle().getProblem(plan.data[keys.item].placeA);
    std::vector<MergeKey> now = solutionKeys(merged.puzzle(), problem, keys.symmetry);
    std::sort(now.begin(), now.end());
    INFO(plan.items[keys.item].subject << " | " << plan.items[keys.item].detail);
    CHECK(std::ranges::includes(now, keys.a));
    CHECK(std::ranges::includes(now, keys.b));
  }
}

}  // namespace

TEST_CASE("merge apply: merged twice, either way round, and through a file", "[app][merge]") {
  for (unsigned int seed = 1; seed <= 8; seed++) {
    CAPTURE(seed);
    // (each side only has more: its own shapes, problems and colors, two
    // colors added apart at one place among them)
    const Document a0 = edited(seed, "Here", 3, 2, true);
    const Document b0 = edited(seed + 100, "There", 2, 3, true);

    Document a = openBytes(bytesOf(a0));
    const Merged first = merge(a, b0);
    INFO(planText(first.plan));
    // the solutions: all of both
    holdsBoth(a, first.plan);
    // each as it is: no solution of either puzzle is taken for a copy of
    // one of the other's (the fixture's second and third solutions are
    // mirror images; where each side kept one of them, the merge has both)
    const std::set<MergeKey> either = [&] {
      std::set<MergeKey> keys = keysOf(a0);
      keys.merge(keysOf(b0));
      return keys;
    }();
    CHECK(keysOf(a) == either);
    // everything of the other puzzle is here now
    const MergePlan after = planOf(a, b0);
    for (const MergeItem& it : after.items) {
      INFO(it.subject << " | " << it.detail);
      CHECK(it.status != MergeStatus::OnlyB);
      if (it.section == MergeSection::Solutions && it.solutions) {
        CHECK(it.solutions->onlyB == 0);
      } else {
        CHECK((it.status == MergeStatus::Equal || it.status == MergeStatus::OnlyA));
      }
    }
    // merged again: nothing to do, no step, no revision
    const std::uint64_t revision = a.revision();
    const std::size_t steps = a.history().undo.size();
    CHECK_FALSE(merge(a, b0).outcome.changed);
    CHECK(a.revision() == revision);
    CHECK(a.history().undo.size() == steps);

    // the other way round: the same puzzle, but for the order of its parts
    Document b = openBytes(bytesOf(b0));
    const Merged back = merge(b, a0);
    holdsBoth(b, back.plan);
    CHECK(keysOf(b) == either);
    const MergePlan across = planOf(a, b);
    INFO(planText(across));
    CHECK(allEqual(across));
    CHECK(a.shapeIds().size() == b.shapeIds().size());
    CHECK(a.problemIds().size() == b.problemIds().size());
    CHECK(a.puzzle().colorNumber() == b.puzzle().colorNumber());

    // saved and opened again: the same in every part
    const Document reopened = openBytes(bytesOf(a));
    CHECK(allEqual(planOf(a, reopened)));
    CHECK(bytesOf(reopened) == bytesOf(a));
  }
}

// ---- the list of what changed since the save ------------------------------------------------

namespace {

// The entries of the list of what changed since the save, a line each:
// "subject: text".
std::vector<std::string> changesOf(const Document& d) {
  std::vector<std::string> lines;
  for (const app::UnsavedChange& e : d.unsavedChanges().entries) {
    lines.push_back(e.subject + ": " + e.text);
  }
  return lines;
}

}  // namespace

TEST_CASE("merge apply: the list of what changed since the save tells the solutions merged, by file",
          "[app][merge][changes]") {
  const std::string head = "Merged from \xE2\x80\x9C" + std::string(kOther) + "\xE2\x80\x9D";

  SECTION("a problem both have: the solutions only the other file had") {
    Document a = burrs({0, 1});
    const Document b = burrs({1, 2});
    const Id p = a.problemIds()[0];
    const Merged m = merge(a, b);
    REQUIRE(m.outcome.solutions.at(p).size() == 1);
    const app::UnsavedChanges list = a.unsavedChanges();
    INFO(Catch::rangeToString(changesOf(a)));
    REQUIRE(list.entries.size() >= 2);
    // the file's line first, then its solutions under the problem's
    CHECK(list.entries[0].kind == app::ChangeKind::Merge);
    CHECK(list.entries[0].severity == app::ChangeSeverity::Lost);
    CHECK(list.entries[0].subject == head);
    CHECK(list.entries[0].text == "1 solution");
    CHECK(list.entries[0].problem == 0);
    CHECK(list.entries[1].kind == app::ChangeKind::Solutions);
    CHECK(list.entries[1].severity == app::ChangeSeverity::Lost);
    CHECK(list.entries[1].problem == p);
    CHECK(list.entries[1].text == "1 solution merged from " + std::string(kOther));
    for (const std::string& line : changesOf(a)) {
      CHECK(line.find("found") == std::string::npos);
    }

    // undone: nothing merged is told; done again: told again
    REQUIRE(a.undo().has_value());
    for (const std::string& line : changesOf(a)) {
      CHECK(line.find("erged") == std::string::npos);
    }
    REQUIRE(a.redo().has_value());
    CHECK(changesOf(a).front() == head + ": 1 solution");

    // a rescue copy of it tells the same (its base carries what came from where)
    {
      const Document rescued = sl::test::rescueOf(a);
      CHECK(changesOf(rescued).front() == head + ": 1 solution");
      CHECK(rescued.unsavedChanges() == sl::test::asRescued(a.unsavedChanges(), a, rescued));
    }

    // the merged solution removed: no longer told, nor its file
    REQUIRE(a.deleteSolutions(p, app::SolutionsToDelete::One, m.outcome.solutions.at(p)[0])
                .has_value());
    for (const std::string& line : changesOf(a)) {
      CHECK(line.find("erged") == std::string::npos);
    }
    REQUIRE(a.undo().has_value());
    CHECK(changesOf(a).front() == head + ": 1 solution");

    // saved: the file has them, and nothing is told
    const Document saved = openBytes(bytesOf(a));
    CHECK(saved.unsavedChanges().entries.empty());
  }

  SECTION("the merge's step dropped from the undo steps: still told as merged") {
    // (audit B, B1: the merged ids are the document's, as its edit counts
    // are, not read from the steps kept)
    Document a = burrs({0, 1});
    const Document b = burrs({1, 2});
    const Id p = a.problemIds()[0];
    const Merged m = merge(a, b);
    REQUIRE(m.outcome.solutions.at(p).size() == 1);
    REQUIRE(a.setNotes("after the merge").has_value());
    a.setSettings(app::DocumentSettings{1});
    REQUIRE(a.history().undo.size() == 1);
    const std::vector<std::string> lines = changesOf(a);
    INFO(Catch::rangeToString(lines));
    CHECK(lines.front() == head + ": 1 solution");
    for (const std::string& line : lines) {
      CHECK(line.find("found") == std::string::npos);
    }
    // a rescue copy tells the same
    const Document rescued = sl::test::rescueOf(a);
    CHECK(rescued.unsavedChanges() == sl::test::asRescued(a.unsavedChanges(), a, rescued));
    // the notes undone: the merge stays done, and told
    REQUIRE(a.undo().has_value());
    CHECK(changesOf(a).front() == head + ": 1 solution");
  }

  SECTION("a problem only the other file has, added with its solutions") {
    Document a0 = burrs({0, 1});
    REQUIRE(a0.deleteProblem(a0.problemIds()[0]).has_value());
    Document a = openBytes(bytesOf(a0));
    const Document b = burrs({1, 2});
    const Merged m = merge(a, b);
    REQUIRE(m.outcome.problems.size() == 1);
    const Id added = m.outcome.problems[0];
    const std::vector<std::string> lines = changesOf(a);
    INFO(Catch::rangeToString(lines));
    REQUIRE(lines.size() >= 2);
    CHECK(lines[0] == head + ": 2 solutions");
    const app::UnsavedChanges list = a.unsavedChanges();
    const auto it = std::ranges::find(list.entries, app::ChangeKind::ProblemAdded,
                                      &app::UnsavedChange::kind);
    REQUIRE(it != list.entries.end());
    CHECK(it->problem == added);
    CHECK(it->text == "added, with 2 solutions merged from " + std::string(kOther));
  }

  SECTION("two files merged in, one after the other: a line for each") {
    // the first adds the problem with two of its three solutions, the
    // second the third
    Document a0 = burrs({0});
    REQUIRE(a0.deleteProblem(a0.problemIds()[0]).has_value());
    Document a = openBytes(bytesOf(a0));
    const Document b = burrs({1, 2});
    const Document c = burrs({0, 1, 2});
    const Merged m = merge(a, b);
    REQUIRE(m.outcome.problems.size() == 1);
    const Id p = m.outcome.problems[0];
    Result<MergePlan> plan = app::mergePlan(a, c, "Carol.xmpuzzle");
    REQUIRE(plan.has_value());
    INFO(planText(*plan));
    const Result<MergeOutcome> second = a.applyMerge(c, *plan, {});
    REQUIRE(second.has_value());
    REQUIRE(second->solutions.at(p).size() == 1);
    const std::vector<std::string> lines = changesOf(a);
    INFO(Catch::rangeToString(lines));
    REQUIRE(lines.size() >= 3);
    CHECK(lines[0] == head + ": 2 solutions");
    CHECK(lines[1] == "Merged from \xE2\x80\x9C" "Carol.xmpuzzle\xE2\x80\x9D: 1 solution");
    const app::UnsavedChanges list = a.unsavedChanges();
    const auto it = std::ranges::find(list.entries, app::ChangeKind::ProblemAdded,
                                      &app::UnsavedChange::kind);
    REQUIRE(it != list.entries.end());
    CHECK(it->text == "added, with 2 solutions merged from " + std::string(kOther) +
                          " and 1 solution merged from Carol.xmpuzzle");
    {
      const Document rescued = sl::test::rescueOf(a);
      CHECK(rescued.unsavedChanges() == sl::test::asRescued(a.unsavedChanges(), a, rescued));
    }
    // the second undone: the first alone is told
    REQUIRE(a.undo().has_value());
    CHECK(changesOf(a).front() == head + ": 2 solutions");
    CHECK(changesOf(a).at(1).find("Carol") == std::string::npos);
  }
}
