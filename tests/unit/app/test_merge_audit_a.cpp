// SPDX-License-Identifier: GPL-3.0-or-later
// Audit A of the merge plan (docs/PLAN_FINISHED/MERGE-PUZZLE-FILES-PLAN.md,
// stages L to 4). First one case for each defect the audit found (F1 to
// F7): each failed until its fix was in, and says what the plan asks for
// and which stage's code was at issue. Then the rules as the fixes left
// them, and the audit's probes that found nothing and are worth keeping.
#include "../scratch_dir.h"
#include "app_test_helpers.h"
#include "change_fixtures.h"
#include "merge_test_helpers.h"

#include "shapelogic/app/document.h"
#include "shapelogic/app/merge.h"
#include "shapelogic/app/sliding_edits.h"
#include "shapelogic/app/stacking_edits.h"
#include "shapelogic/app/unsaved_changes.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/model/assembly.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/sliding.h"
#include "shapelogic/model/solution.h"
#include "shapelogic/model/stacking_types.h"
#include "shapelogic/solve/solve_session.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <regex>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace sl;
using namespace sl::app;
using namespace sl::test;

namespace {

// Merges `b` into `a` with the list's default choices: what a user who
// presses Merge without touching the list gets. The step is undone and
// made again, each time to the last byte.
MergeOutcome mergeByDefault(Document& a, const Document& b) {
  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));
  const std::string before = bytesOf(a);
  Result<MergeOutcome> done = a.applyMerge(b, plan, {});
  INFO((done ? std::string() : done.error().message));
  REQUIRE(done.has_value());
  if (done->changed) {
    const std::string merged = bytesOf(a);
    REQUIRE(a.undo().has_value());
    CHECK(bytesOf(a) == before);
    REQUIRE(a.redo().has_value());
    CHECK(bytesOf(a) == merged);
  }
  return std::move(*done);
}

// Solves `problem` to its end on one thread, its solutions taken apart.
void solve(Document& d, Id problem) {
  SolveOptions o;
  o.disassemble = true;
  o.threads = 1;
  REQUIRE(d.solveStart(problem, o).has_value());
  REQUIRE(d.solveWait(problem).has_value());
  (void)d.poll();
}

// A new problem without a name: `n` unit cubes into a bar of n cells (two
// new shapes without names).
Id barProblem(Document& d, unsigned int n) {
  std::vector<CellEdit> cells;
  for (unsigned int x = 0; x < n; x++) {
    cells.push_back({static_cast<int>(x), 0, 0});
  }
  const Id bar = piece(d, n, 1, cells);
  const Id unit = piece(d, 1, 1, {{0, 0, 0}});
  const Id p = d.createProblem().value();
  REQUIRE(d.setResult(p, bar).has_value());
  REQUIRE(d.setPieceCount(p, unit, n, n).has_value());
  return p;
}

// A file of a version before uids (no uid on a shape or a problem): a
// result, a piece, and a problem of two of the piece.
std::string oldFile(const std::string& result, const std::string& resultSize,
                    const std::string& piece, const std::string& pieceSize) {
  return "<?xml version=\"1.0\"?><puzzle version=\"2\"><gridType type=\"0\"/><colors/><shapes>"
         "<voxel " +
         resultSize + " type=\"0\">" + result + "</voxel><voxel " + pieceSize + " type=\"0\">" +
         piece +
         "</voxel></shapes><problems><problem state=\"0\"><shapes><shape id=\"1\" count=\"2\"/>"
         "</shapes><result id=\"0\"/><bitmap/></problem></problems><comment/></puzzle>";
}

// The many-solutions fixture with the saved solutions at `keep` (of its
// three) alone, saved and opened again.
Document burrs(const std::set<unsigned int>& keep) {
  Document d = fixture(On::ManySolutions);
  const Id p = d.problemIds()[0];
  std::vector<Id> ids;
  for (unsigned int s = 0; s < d.puzzle().getProblem(0).getNumberOfSavedSolutions(); s++) {
    ids.push_back(d.puzzle().getProblem(0).getSavedSolution(s).getId());
  }
  REQUIRE(ids.size() == 3);
  for (unsigned int s = 0; s < 3; s++) {
    if (!keep.contains(s)) {
      REQUIRE(d.deleteSolutions(p, SolutionsToDelete::One, ids[s]).has_value());
    }
  }
  return openBytes(bytesOf(d));
}

// A file's first problem with other results attributes (its state and
// counts), its solutions as they are.
std::string withResults(const std::string& bytes, const std::string& attributes) {
  const std::size_t at = bytes.find("<problem ");
  REQUIRE(at != std::string::npos);
  const std::size_t end = bytes.find('>', at);
  std::string tag = bytes.substr(at, end - at);
  static const std::regex results(" (state|assemblies|solutions|time|timeMs)=\"[^\"]*\"");
  tag = std::regex_replace(tag, results, "");
  tag.insert(std::string("<problem").size(), attributes);
  return bytes.substr(0, at) + tag + bytes.substr(end);
}

// A sliding puzzle: a board of 3 by 2 with its problem, a unit piece from
// (0,0) to (2,0).
std::string oneBoard() {
  Document d(GridKind::Sliding);
  const Id first = SlidingEdits(d).addStartGoal({3, 2, 1}).value();
  const Id p1 = d.createProblem().value();
  REQUIRE(d.setResult(p1, first).has_value());
  const Id unit = piece(d, 1, 1, {{0, 0, 0}});
  REQUIRE(SlidingEdits(d).placeStamp(first, unit, 0, 0, 0, false, p1).value());
  REQUIRE(SlidingEdits(d).placeStamp(first, unit, 2, 0, 0, true, p1).value());
  return bytesOf(d);
}

// One more board of w by h with a problem on it: the unit piece from (0,0)
// to its far corner.
Id moreBoard(Document& d, unsigned int w, unsigned int h) {
  const Id board = SlidingEdits(d).addStartGoal({w, h, 1}).value();
  const Id p = d.createProblem().value();
  REQUIRE(d.setResult(p, board).has_value());
  Id unit = 0;
  for (unsigned int i = 0; i < d.shapeIds().size(); i++) {
    if (!sliding::isStartGoalShape(&d.puzzle().getShape(i))) {
      unit = d.shapeIds()[i];
      break;
    }
  }
  REQUIRE(unit != 0);
  REQUIRE(SlidingEdits(d).placeStamp(board, unit, 0, 0, 0, false, p).value());
  REQUIRE(SlidingEdits(d)
              .placeStamp(board, unit, static_cast<int>(w) - 1, static_cast<int>(h) - 1, 0, true, p)
              .value());
  return p;
}

}  // namespace

// ---- F1: parts each copy added at the same place are taken for one part edited ------------
//
// Stage 1's code (Planner::matchShapes step 3, matchProblemsLeft's last
// loop, matchRodSets by place in app/merge.cpp): what is left unmatched is
// paired by "the same place and the same name", and two parts without a
// name have the same name. Two people who each add a shape (a problem, a
// board, a rod set) to their copy add it at the same place, the end of the
// list, and seldom name it. Both carry uids of their own (stage L: a new
// shape and a new problem get a random uid), which says they are two
// parts, yet the list calls them one part that differs, keeps this
// puzzle's by default and leaves the other's out: "Changes nothing; leaves
// 1 difference as it is". The plan's default for what only the other
// puzzle has is to add it.

TEST_CASE("merge audit A: a shape each copy added is kept beside the other's", "[app][merge]") {
  Document a = fixture(On::Cube);
  Document b = fixture(On::Cube);
  const Id mine = piece(a, 3, 1, {{0, 0, 0}, {1, 0, 0}, {2, 0, 0}});
  const Id theirs = piece(b, 2, 2, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}});
  const unsigned int last = static_cast<unsigned int>(a.shapeIds().size() - 1);
  // two shapes, by their uids
  REQUIRE(a.puzzle().getShape(last).getUid() != b.puzzle().getShape(last).getUid());
  const std::size_t before = a.shapeIds().size();
  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));
  CHECK(itemOfA(plan, MergeSection::Shapes, mine).status == MergeStatus::OnlyA);
  CHECK(itemOfB(plan, MergeSection::Shapes, theirs).status == MergeStatus::OnlyB);
  (void)mergeByDefault(a, b);
  CHECK(a.shapeIds().size() == before + 1);
  CHECK(count(planOf(a, b), MergeSection::Shapes, MergeStatus::Different) == 0);
}

TEST_CASE("merge audit A: a problem each copy added is kept beside the other's, with its solutions",
          "[app][merge]") {
  Document a = fixture(On::Cube);
  Document b = fixture(On::Cube);
  const Id mine = barProblem(a, 3);
  const Id theirs = barProblem(b, 2);
  solve(b, theirs);
  const unsigned int last = static_cast<unsigned int>(b.problemIds().size() - 1);
  REQUIRE(b.puzzle().getProblem(last).getNumberOfSavedSolutions() >= 1);
  REQUIRE(a.puzzle().getProblem(last).getUid() != b.puzzle().getProblem(last).getUid());
  const std::size_t before = a.problemIds().size();
  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));
  CHECK(itemOfA(plan, MergeSection::Problems, mine).status == MergeStatus::OnlyA);
  CHECK(itemOfB(plan, MergeSection::Problems, theirs).status == MergeStatus::OnlyB);
  (void)mergeByDefault(a, b);
  // the other puzzle's problem is here now, solved as it was there
  REQUIRE(a.problemIds().size() == before + 1);
  CHECK(a.puzzle().getProblem(last + 1).getNumberOfSavedSolutions() ==
        b.puzzle().getProblem(last).getNumberOfSavedSolutions());
  CHECK(a.puzzle().getProblem(last + 1).getSolveState() == ProblemState::Solved);
}

TEST_CASE("merge audit A: a board and its problem each copy of a sliding puzzle added are both kept",
          "[app][merge][sliding]") {
  const std::string base = oneBoard();
  Document a = openBytes(base);
  Document b0 = openBytes(base);
  (void)moreBoard(a, 2, 2);
  const Id theirs = moreBoard(b0, 4, 1);
  solve(b0, theirs);
  const Document b = openBytes(bytesOf(b0));
  REQUIRE(b.puzzle().getProblem(1).getNumberOfSavedSolutions() >= 1);
  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));
  CHECK(count(plan, MergeSection::Shapes, MergeStatus::Different) == 0);
  CHECK(count(plan, MergeSection::Problems, MergeStatus::Different) == 0);
  (void)mergeByDefault(a, b);
  // three boards and their three problems, the other puzzle's solved
  REQUIRE(a.problemIds().size() == 3);
  CHECK(a.puzzle().getProblem(2).getNumberOfSavedSolutions() ==
        b.puzzle().getProblem(1).getNumberOfSavedSolutions());
}

TEST_CASE("merge audit A: a rod set and its problem each copy of a stacking puzzle added are both "
          "kept",
          "[app][merge][stacking]") {
  Document a = fixture(On::Stacking);
  Document b = fixture(On::Stacking);
  for (Document* d : {&a, &b}) {
    const Id rods = StackingEdits(*d).addRodSet().value();
    stacking::RodSet rules =
        d->puzzle().getRodSet(static_cast<unsigned int>(d->rodSetIds().size() - 1));
    rules.rodCount = d == &a ? 4 : 5;
    REQUIRE(StackingEdits(*d).setRodSetRules(rods, rules).has_value());
    const Id tower = d->createProblem().value();
    REQUIRE(StackingEdits(*d).setProblemRodSet(tower, rods).has_value());
    REQUIRE(StackingEdits(*d).placeDisc(tower, d->shapeIds()[0], 0, false).has_value());
    REQUIRE(StackingEdits(*d).placeDisc(tower, d->shapeIds()[0], d == &a ? 3 : 4, true).has_value());
  }
  const std::size_t problems = a.problemIds().size();
  const std::size_t rodSets = a.rodSetIds().size();
  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));
  CHECK(count(plan, MergeSection::RodSets, MergeStatus::Different) == 0);
  CHECK(count(plan, MergeSection::Problems, MergeStatus::Different) == 0);
  (void)mergeByDefault(a, b);
  CHECK(a.rodSetIds().size() == rodSets + 1);
  CHECK(a.problemIds().size() == problems + 1);
}

// ---- F2: the fuller take-apart of a solution both have is not taken -------------------------
//
// Stage 1's status and stage 3's apply ("Solutions: the key" in the plan:
// "a solution both have: the merge keeps the one with more of its
// take-apart"). Planner::solutionsItem calls the lists equal when both
// hold the same keys and both problems are solved or both are not, so the
// item has no choice, and MergeApplier::mergeSolutions leaves an equal item
// alone: the take-apart found there never comes. (The stage 3 case of this
// rule has the problem edited since here, so its item is not equal.)

TEST_CASE("merge audit A: solved in both, taken apart only there: the take-apart is taken",
          "[app][merge]") {
  const Document b = fixture(On::Cube);
  REQUIRE(b.puzzle().getProblem(0).getSavedSolution(0).getDisassembly() != nullptr);
  // here the take-aparts were deleted (the problem stays solved)
  Document a0 = fixture(On::Cube);
  REQUIRE(a0.deleteDisassemblies(a0.problemIds()[0], std::nullopt).has_value());
  Document a = openBytes(bytesOf(a0));
  REQUIRE(a.puzzle().getProblem(0).getSolveState() == ProblemState::Solved);
  REQUIRE(a.puzzle().getProblem(0).getSavedSolution(0).getDisassembly() == nullptr);
  (void)mergeByDefault(a, b);
  CHECK(a.puzzle().getProblem(0).getSavedSolution(0).getDisassembly() != nullptr);
}

// ---- F3: two colors added apart are taken for one color changed -----------------------------
//
// Stage 1's code (Planner::matchColors: equal colors, then the same
// place). Each copy adds a color of its own; both land at the same place.
// The list calls it one color that differs, offers "keep" or "take" and no
// way to have both, and by default the other puzzle's new shape comes in
// painted in THIS puzzle's new color (stage 3's verification lets a
// recolored shape pass). The stage 3 property test avoids the case on
// purpose ("two colors added apart at one place read as one color
// changed, so only one side adds colors").

TEST_CASE("merge audit A: a color each copy added: both are kept, and a shape keeps its color",
          "[app][merge]") {
  Document a = fixture(On::Cube);
  Document b = fixture(On::Cube);
  const Id red = a.addColor(Rgb{250, 10, 10}).value();
  const Id sa = a.createShape(std::array<unsigned int, 3>{1, 1, 1}).value();
  REQUIRE(a.editCells(sa, CellTool::Fixed, red, 0, {{0, 0, 0}}).has_value());
  REQUIRE(a.renameShape(sa, "Red one").has_value());
  const Id blue = b.addColor(Rgb{10, 10, 250}).value();
  const Id sb = b.createShape(std::array<unsigned int, 3>{2, 1, 1}).value();
  REQUIRE(b.editCells(sb, CellTool::Fixed, blue, 0, {{0, 0, 0}, {1, 0, 0}}).has_value());
  REQUIRE(b.renameShape(sb, "Blue two").has_value());
  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));
  (void)mergeByDefault(a, b);
  const Puzzle& p = a.puzzle();
  // the shape that came from the other puzzle is of the color it has there
  bool found = false;
  for (unsigned int s = 0; s < p.getNumberOfShapes(); s++) {
    if (p.getShape(s).getName() != "Blue two") {
      continue;
    }
    found = true;
    const unsigned int color = p.getShape(s).getColor(0);
    REQUIRE(color != 0);
    CHECK(p.getColor(color - 1) == Rgb{10, 10, 250});
  }
  CHECK(found);
  // and this puzzle's shape is still red
  for (unsigned int s = 0; s < p.getNumberOfShapes(); s++) {
    if (p.getShape(s).getName() == "Red one") {
      CHECK(p.getColor(p.getShape(s).getColor(0) - 1) == Rgb{250, 10, 10});
    }
  }
}

// ---- F4: two unrelated files from before uids share a problem uid ----------------------------
//
// Stage L's uids as stage 1 uses them (Planner::matchProblemsByUid has no
// guard as matchShapes has with io::placeMadeShapeUid). A problem read
// without a uid gets one from its place and its definition's text
// (io::giveUids), and that text names shapes by their places, not their
// cells. So the first problems of any two files of the original that have
// the same build ("the result is shape 1, two of shape 2") get the SAME
// uid, and the list calls two unrelated problems one problem that differs:
// by default the other puzzle's problem and its solutions are left out,
// while its shapes come in.

TEST_CASE("merge audit A: the problems of two unrelated files from before uids are two problems",
          "[app][merge]") {
  Document a = openBytes(oldFile("##", "x=\"2\" y=\"1\" z=\"1\"", "#", "x=\"1\" y=\"1\" z=\"1\""));
  Document b = openBytes(oldFile("####", "x=\"2\" y=\"2\" z=\"1\"", "##", "x=\"2\" y=\"1\" z=\"1\""));
  solve(b, b.problemIds()[0]);
  REQUIRE(b.puzzle().getProblem(0).getNumberOfSavedSolutions() >= 1);
  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));
  // no shape of the one is a shape of the other: neither is a problem
  CHECK(count(plan, MergeSection::Problems, MergeStatus::Different) == 0);
  CHECK(count(plan, MergeSection::Problems, MergeStatus::OnlyB) == 1);
  (void)mergeByDefault(a, b);
  REQUIRE(a.problemIds().size() == 2);
  CHECK(a.puzzle().getProblem(1).getNumberOfSavedSolutions() ==
        b.puzzle().getProblem(0).getNumberOfSavedSolutions());
}

// ---- F5: "keep both" of a shape makes the merge fail its own check ---------------------------
//
// Stage 3's code (MergeApplier::shapeItem maps the other puzzle's shape to
// the copy it adds; the check after the merge, sameProblem, then reads the
// matched problem's pieces through that map and finds "another problem").
// The list offers "keep both" for a shape that differs only by its name,
// with the problem that uses it equal and its solutions united by default.
// The merge is refused with an internal error: "the merge was not applied,
// and nothing changed: Problem P1 is not the problem it is in
// Bob.xmpuzzle". Nothing is lost (the refusal changes nothing), but a
// choice the list offers cannot be made.

TEST_CASE("merge audit A: a renamed shape kept beside this one, its problem's solutions united",
          "[app][merge]") {
  Document a = burrs({0, 1});
  Document b = burrs({1, 2});
  const unsigned int part = b.puzzle().getProblem(0).getShapeIdOfPart(0);
  REQUIRE(b.renameShape(b.shapeIds()[part], "Renamed there").has_value());
  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));
  MergeChoices choices;
  for (const MergeItem& it : plan.items) {
    if (it.section == MergeSection::Shapes && it.status == MergeStatus::Different) {
      REQUIRE(std::ranges::find(it.choices, MergeChoice::KeepBoth) != it.choices.end());
      choices.byItem[it.key] = MergeChoice::KeepBoth;
    }
  }
  REQUIRE(choices.byItem.size() == 1);
  const std::string before = bytesOf(a);
  const Result<MergeOutcome> done = a.applyMerge(b, plan, choices);
  INFO((done ? std::string() : done.error().message));
  REQUIRE(done.has_value());
  // the copy beside this puzzle's shape, and all three solutions
  CHECK(a.shapeIds().size() == b.shapeIds().size() + 1);
  CHECK(a.puzzle().getProblem(0).getNumberOfSavedSolutions() == 3);
  REQUIRE(a.undo().has_value());
  CHECK(bytesOf(a) == before);
}

// ---- F6: a color rule of a color only the other puzzle has is dropped unsaid -----------------
//
// Stage 1's definition text (app::problemDefinitionText leaves out the
// rules of a color the other puzzle lacks, so the problem reads equal) with
// stage 3's apply (the color is added by default, the rule is not). The
// first list says the problem is the same in both; after the default merge
// the list made again says "color rules changed". A merge by the defaults
// must leave nothing for a second one.

TEST_CASE("merge audit A: a rule of a color added there comes with the color", "[app][merge]") {
  Document a = fixture(On::Cube);
  Document b = fixture(On::Cube);
  const Id fresh = b.addColor(Rgb{9, 99, 199}).value();
  REQUIRE(b.setColorRule(b.problemIds()[0], fresh, b.colorIds()[0], true).has_value());
  (void)mergeByDefault(a, b);
  const MergePlan again = planOf(a, b);
  INFO(planText(again));
  // (The fix of audit A changed this check: it was allEqual(again), which
  // cannot hold. The rule set there was an edit of the problem there, which
  // took its solution, so the solutions are only here; a merge keeps them.
  // What must hold: the problems are the same, and nothing is left that a
  // merge could take or that differs.)
  CHECK(count(again, MergeSection::Problems, MergeStatus::Equal) == 2);
  CHECK(count(again, MergeSection::Colors, MergeStatus::Equal) == 3);
  for (const MergeItem& it : again.items) {
    INFO(it.subject << " | " << it.detail);
    CHECK((it.status == MergeStatus::Equal || it.status == MergeStatus::OnlyA));
    CHECK(it.choices.empty());
  }
  // the rule itself is here now, and the solution found here is still here
  const std::uint32_t rule = (b.puzzle().colorNumber() - 1) << 16;  // the new color on color 1
  REQUIRE(b.puzzle().getProblem(0).getColorConstraints().contains(rule));
  CHECK(a.puzzle().getProblem(0).getColorConstraints() ==
        b.puzzle().getProblem(0).getColorConstraints());
  CHECK(a.puzzle().getProblem(0).getNumberOfSavedSolutions() == 1);
  CHECK(a.puzzle().getProblem(0).getSolveState() == ProblemState::Solved);
  // and a second merge has nothing to do
  CHECK_FALSE(mergeByDefault(a, b).changed);
}

// ---- F7: a paused solve the list promises to carry on, and no choice that takes it ------------
//
// Stage 1's status (Planner::solutionsItem: equal when the keys are the
// same and both problems are solved or both are not) against stage 3's
// rule ("a paused solve beside a problem edited since is the results
// source", and its case "edited since here, paused there: the paused
// solve's results"). Here the problem was edited since its solve
// (Unknown), there it is paused, and both hold the same saved solutions:
// the solutions item is equal and has no choice, the Paused solves item
// says "Its position is in the file: it is carried on here when its
// results are kept", and nothing the user can choose keeps them. With one
// solution more or less on either side the position does come.

TEST_CASE("merge audit A: edited since here, paused there, the same solutions: paused here",
          "[app][merge]") {
  Document a = openBytes(withResults(bytesOf(burrs({0, 1, 2})), " state=\"3\""));
  const Document b = openBytes(withResults(
      bytesOf(burrs({0, 1, 2})), " state=\"1\" assemblies=\"100\" solutions=\"20\" timeMs=\"3000\""));
  REQUIRE(a.puzzle().getProblem(0).getSolveState() == ProblemState::Unknown);
  REQUIRE(b.puzzle().getProblem(0).getSolveState() == ProblemState::Solving);
  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));
  const MergeItem& paused = itemOfA(plan, MergeSection::PausedSolves, a.problemIds()[0]);
  REQUIRE_FALSE(paused.warnings.empty());
  (void)mergeByDefault(a, b);
  CHECK(a.puzzle().getProblem(0).getSolveState() == ProblemState::Solving);
  CHECK(a.puzzle().getProblem(0).getNumAssemblies() == 100);
}

// ---- The rules as the fixes of audit A left them -----------------------------------------------

TEST_CASE("merge audit A: a new result each copy gave a problem both have: two shapes",
          "[app][merge]") {
  Document a = fixture(On::Cube);
  Document b = fixture(On::Cube);
  const Id mine = piece(a, 3, 1, {{0, 0, 0}, {1, 0, 0}, {2, 0, 0}});
  const Id theirs = piece(b, 2, 2, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}});
  REQUIRE(a.setResult(a.problemIds()[1], mine).has_value());
  REQUIRE(b.setResult(b.problemIds()[1], theirs).has_value());
  const std::size_t before = a.shapeIds().size();
  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));
  // the two stand in one role of one problem, and are two shapes by their uids
  CHECK(itemOfA(plan, MergeSection::Shapes, mine).status == MergeStatus::OnlyA);
  CHECK(itemOfB(plan, MergeSection::Shapes, theirs).status == MergeStatus::OnlyB);
  const MergeItem& problem = itemOfA(plan, MergeSection::Problems, a.problemIds()[1]);
  CHECK(problem.status == MergeStatus::Different);
  CHECK(problem.choice == MergeChoice::KeepA);
  (void)mergeByDefault(a, b);
  CHECK(a.shapeIds().size() == before + 1);
  CHECK(a.puzzle().getProblem(1).getResultId() == before - 1);
}

TEST_CASE("merge audit A: a color changed there is one color where a shape bears it out",
          "[app][merge]") {
  Document a = fixture(On::Cube);
  Document b = fixture(On::Cube);
  SECTION("the color of a shape both have: one color that differs, this puzzle's kept") {
    REQUIRE(b.editColor(b.colorIds()[0], Rgb{10, 200, 10}).has_value());
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    const MergeItem& color = itemOfA(plan, MergeSection::Colors, a.colorIds()[0]);
    CHECK(color.status == MergeStatus::Different);
    CHECK(color.choice == MergeChoice::KeepA);
    CHECK(count(plan, MergeSection::Colors, MergeStatus::OnlyB) == 0);
    CHECK_FALSE(mergeByDefault(a, b).changed);
    // taken, it is the other puzzle's color here
    MergeChoices choices;
    choices.byItem[color.key] = MergeChoice::TakeB;
    REQUIRE(a.applyMerge(b, plan, choices).has_value());
    CHECK(a.puzzle().getColor(0) == Rgb{10, 200, 10});
    CHECK(a.puzzle().colorNumber() == 2);
  }
  SECTION("a color no shape has: two colors, the other puzzle's added") {
    REQUIRE(b.editColor(b.colorIds()[1], Rgb{10, 200, 10}).has_value());
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    CHECK(itemOfA(plan, MergeSection::Colors, a.colorIds()[1]).status == MergeStatus::OnlyA);
    CHECK(itemOfB(plan, MergeSection::Colors, b.colorIds()[1]).status == MergeStatus::OnlyB);
    (void)mergeByDefault(a, b);
    REQUIRE(a.puzzle().colorNumber() == 3);
    CHECK(a.puzzle().getColor(1) == Rgb{0, 0, 200});
    CHECK(a.puzzle().getColor(2) == Rgb{10, 200, 10});
    const MergePlan again = planOf(a, b);
    CHECK(count(again, MergeSection::Colors, MergeStatus::Equal) == 2);
    CHECK(count(again, MergeSection::Colors, MergeStatus::OnlyA) == 1);
  }
}

TEST_CASE("merge audit A: a rod set is matched by its rules, then by the problem on it",
          "[app][merge][stacking]") {
  Document base = fixture(On::Stacking);
  REQUIRE(StackingEdits(base).addRodSet().has_value());
  Document a = openBytes(bytesOf(base));
  Document b = openBytes(bytesOf(base));
  StackingEdits edits(b);
  SECTION("renamed there: the same rod set under another name, its problem the same") {
    REQUIRE(edits.renameRodSet(b.rodSetIds()[0], "Tower").has_value());
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    CHECK(itemOfA(plan, MergeSection::RodSets, a.rodSetIds()[0]).status == MergeStatus::Different);
    CHECK(count(plan, MergeSection::Problems, MergeStatus::Equal) == 2);
    CHECK(count(plan, MergeSection::RodSets, MergeStatus::OnlyB) == 0);
  }
  SECTION("renamed and its rules changed there, under a problem both have: one rod set") {
    stacking::RodSet rules = b.puzzle().getRodSet(0);
    rules.rodCount = 4;
    REQUIRE(edits.setRodSetRules(b.rodSetIds()[0], rules).has_value());
    REQUIRE(edits.renameRodSet(b.rodSetIds()[0], "Tower").has_value());
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    const MergeItem& rods = itemOfA(plan, MergeSection::RodSets, a.rodSetIds()[0]);
    CHECK(rods.status == MergeStatus::Different);
    CHECK(rods.b == b.rodSetIds()[0]);
    CHECK(rods.choice == MergeChoice::KeepA);
    CHECK(count(plan, MergeSection::RodSets, MergeStatus::OnlyB) == 0);
  }
  SECTION("the rules of a rod set no problem is on changed there: two rod sets, both kept") {
    stacking::RodSet rules = b.puzzle().getRodSet(2);
    rules.rodCount = 5;
    REQUIRE(edits.setRodSetRules(b.rodSetIds()[2], rules).has_value());
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    CHECK(itemOfA(plan, MergeSection::RodSets, a.rodSetIds()[2]).status == MergeStatus::OnlyA);
    CHECK(itemOfB(plan, MergeSection::RodSets, b.rodSetIds()[2]).status == MergeStatus::OnlyB);
    (void)mergeByDefault(a, b);
    CHECK(a.rodSetIds().size() == 4);
    const MergePlan again = planOf(a, b);
    CHECK(count(again, MergeSection::RodSets, MergeStatus::Equal) == 3);
    CHECK(count(again, MergeSection::RodSets, MergeStatus::OnlyA) == 1);
  }
  SECTION("kept beside this puzzle's, the problem on it stays as it is here") {
    REQUIRE(edits.renameRodSet(b.rodSetIds()[0], "Tower").has_value());
    const MergePlan plan = planOf(a, b);
    const MergeItem& rods = itemOfA(plan, MergeSection::RodSets, a.rodSetIds()[0]);
    REQUIRE(std::ranges::find(rods.choices, MergeChoice::KeepBoth) != rods.choices.end());
    MergeChoices choices;
    choices.byItem[rods.key] = MergeChoice::KeepBoth;
    const Result<MergeOutcome> done = a.applyMerge(b, plan, choices);
    INFO((done ? std::string() : done.error().message));
    REQUIRE(done.has_value());
    CHECK(a.rodSetIds().size() == 4);
    CHECK(a.puzzle().getRodSet(3).name == "Tower");
  }
}

TEST_CASE("merge audit A: when a problem's uid counts", "[app][merge]") {
  SECTION("a uid made from place and content, a piece edited there: the same problem") {
    Document a = burrs({0, 1, 2});
    Document b0 = burrs({0, 1, 2});
    // (the first cell of a piece emptied; saved, its uid is no longer the
    // one its place and content give, while the problem's still is)
    const unsigned int part = b0.puzzle().getProblem(0).getShapeIdOfPart(0);
    const Voxel& v = b0.puzzle().getShape(part);
    unsigned int cell = 0;
    while (v.isEmpty(cell)) {
      cell++;
    }
    unsigned int x = 0;
    unsigned int y = 0;
    unsigned int z = 0;
    REQUIRE(v.indexToXYZ(cell, &x, &y, &z));
    REQUIRE(b0.editCells(b0.shapeIds()[part], CellTool::Erase, 0, 0,
                         {{static_cast<int>(x), static_cast<int>(y), static_cast<int>(z)}})
                .has_value());
    const Document b = openBytes(bytesOf(b0));
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    CHECK(count(plan, MergeSection::Problems, MergeStatus::OnlyB) == 0);
    CHECK(count(plan, MergeSection::Problems, MergeStatus::OnlyA) == 0);
    CHECK(count(plan, MergeSection::Shapes, MergeStatus::Different) == 1);
  }
  SECTION("two unrelated files from before uids, each solved and saved since: two problems") {
    Document a0 = openBytes(oldFile("##", "x=\"2\" y=\"1\" z=\"1\"", "#", "x=\"1\" y=\"1\" z=\"1\""));
    Document b0 =
        openBytes(oldFile("####", "x=\"2\" y=\"2\" z=\"1\"", "##", "x=\"2\" y=\"1\" z=\"1\""));
    solve(a0, a0.problemIds()[0]);
    solve(b0, b0.problemIds()[0]);
    Document a = openBytes(bytesOf(a0));
    const Document b = openBytes(bytesOf(b0));
    REQUIRE(a.puzzle().getProblem(0).getUid() == b.puzzle().getProblem(0).getUid());
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    CHECK(count(plan, MergeSection::Problems, MergeStatus::OnlyA) == 1);
    CHECK(count(plan, MergeSection::Problems, MergeStatus::OnlyB) == 1);
    (void)mergeByDefault(a, b);
    REQUIRE(a.problemIds().size() == 2);
    // the problem that came has a uid of its own here
    CHECK(a.puzzle().getProblem(0).getUid() != a.puzzle().getProblem(1).getUid());
    const MergePlan again = planOf(a, b);
    CHECK(count(again, MergeSection::Problems, MergeStatus::OnlyB) == 0);
    CHECK(count(again, MergeSection::Problems, MergeStatus::Different) == 0);
  }
  SECTION("a uid of its own, the problem built anew there from other shapes: two problems") {
    Document a = fixture(On::Cube);
    const Id pa = barProblem(a, 2);
    Document b = openBytes(bytesOf(a));
    const Id pb = b.problemIds().back();
    const Id bar = piece(b, 3, 1, {{0, 0, 0}, {1, 0, 0}, {2, 0, 0}});
    const Id corner = piece(b, 2, 2, {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}});
    REQUIRE(b.setResult(pb, bar).has_value());
    REQUIRE(b.setPieceCount(pb, b.shapeIds()[b.shapeIds().size() - 3], 0, 0).has_value());
    REQUIRE(b.setPieceCount(pb, corner, 1, 1).has_value());
    REQUIRE(a.puzzle().getProblem(2).getUid() == b.puzzle().getProblem(2).getUid());
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    CHECK(itemOfA(plan, MergeSection::Problems, pa).status == MergeStatus::OnlyA);
    CHECK(itemOfB(plan, MergeSection::Problems, pb).status == MergeStatus::OnlyB);
    (void)mergeByDefault(a, b);
    REQUIRE(a.problemIds().size() == 4);
    CHECK(a.puzzle().getProblem(2).getUid() != a.puzzle().getProblem(3).getUid());
  }
}

TEST_CASE("merge audit A: what the list says of a fuller take-apart and of a paused solve",
          "[app][merge]") {
  SECTION("the take-apart there: said, counted, and left alone when this puzzle's is kept") {
    const Document b = fixture(On::Cube);
    Document a0 = fixture(On::Cube);
    REQUIRE(a0.deleteDisassemblies(a0.problemIds()[0], std::nullopt).has_value());
    Document a = openBytes(bytesOf(a0));
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    const MergeItem& solutions = itemOfA(plan, MergeSection::Solutions, a.problemIds()[0]);
    CHECK(solutions.status == MergeStatus::Different);
    REQUIRE(solutions.solutions.has_value());
    CHECK(solutions.solutions->fullerB == 1);
    CHECK(solutions.detail == "here 1, there 1; 1 in common; 1 has more of its take-apart there");
    const MergePreview preview = previewOf(plan);
    INFO(preview.summary);
    CHECK(preview.added.takeAparts == 1);
    CHECK(preview.summary == "Adds the take-apart of 1 solution.");
    // the other way round there is nothing to take
    const MergePlan back = planOf(b, a);
    CHECK(itemOfA(back, MergeSection::Solutions, b.problemIds()[0]).solutions->fullerB == 0);
    CHECK(previewOf(back).added.takeAparts == 0);
    // this puzzle's kept: nothing changes
    MergeChoices choices;
    choices.byItem[solutions.key] = MergeChoice::KeepA;
    const Result<MergeOutcome> kept = a.applyMerge(b, plan, choices);
    REQUIRE(kept.has_value());
    CHECK_FALSE(kept->changed);
    const MergeOutcome done = mergeByDefault(a, b);
    CHECK(done.changed);
    CHECK(done.added.takeAparts == 1);
    CHECK(allEqual(planOf(a, b)));
  }
  SECTION("paused there and not here, the same solutions: said") {
    Document a = openBytes(withResults(bytesOf(burrs({0, 1, 2})), " state=\"3\""));
    const Document b = openBytes(
        withResults(bytesOf(burrs({0, 1, 2})),
                    " state=\"1\" assemblies=\"100\" solutions=\"20\" timeMs=\"3000\""));
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    const MergeItem& solutions = itemOfA(plan, MergeSection::Solutions, a.problemIds()[0]);
    CHECK(solutions.status == MergeStatus::Different);
    CHECK(solutions.detail == "here 3, there 3; 3 in common; paused there, not here");
    const MergePlan back = planOf(b, a);
    CHECK(itemOfA(back, MergeSection::Solutions, b.problemIds()[0]).detail ==
          "here 3, there 3; 3 in common; paused here, not there");
    Document mine = openBytes(bytesOf(b));
    CHECK_FALSE(mergeByDefault(mine, a).changed);
  }
}

TEST_CASE("merge audit A: the list says that a color comes with its rules", "[app][merge]") {
  const Document a = fixture(On::Cube);
  Document b = fixture(On::Cube);
  const Id fresh = b.addColor(Rgb{9, 99, 199}).value();
  REQUIRE(b.setColorRule(b.problemIds()[0], fresh, b.colorIds()[0], true).has_value());
  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));
  const MergeItem& color = itemOfB(plan, MergeSection::Colors, fresh);
  CHECK(color.status == MergeStatus::OnlyB);
  CHECK(color.detail.find("with its color rules in 1 problem both have") != std::string::npos);
  // the problem itself is the same in both: its definition but for that color
  CHECK(itemOfA(plan, MergeSection::Problems, a.problemIds()[0]).status == MergeStatus::Equal);
}

// ---- The audit's probes that found nothing, kept ------------------------------------------------

namespace {

// Solves `problem` to its end on one thread, every solution kept.
void solveAll(Document& d, Id problem, bool apart) {
  SolveOptions o;
  o.disassemble = apart;
  o.threads = 1;
  o.solutionLimit = 0;
  const Result<void> began = d.solveStart(problem, o);
  INFO((began ? std::string() : began.error().message));
  REQUIRE(began.has_value());
  REQUIRE(d.solveWait(problem).has_value());
  (void)d.poll();
}

// What is wrong with an assembly as a solution of its problem, or nothing:
// its pieces lie inside the result, on no cell twice, and cover each of
// its fixed cells.
std::string fillsResult(const Puzzle& p, const Problem& pr, const Assembly& a) {
  int ox = 0;
  int oy = 0;
  int oz = 0;
  const std::unique_ptr<Voxel> space = a.createSpace(p, pr, &ox, &oy, &oz);
  if (space == nullptr) {
    return "no space";
  }
  const Voxel& result = pr.resultShape(p);
  std::uint64_t filled = 0;
  for (unsigned int z = 0; z < space->getZ(); z++) {
    for (unsigned int y = 0; y < space->getY(); y++) {
      for (unsigned int x = 0; x < space->getX(); x++) {
        if (space->isEmpty(x, y, z)) {
          continue;
        }
        filled++;
        if (result.isEmpty2(static_cast<int>(x) + ox, static_cast<int>(y) + oy,
                            static_cast<int>(z) + oz)) {
          return "a piece outside the result";
        }
      }
    }
  }
  std::uint64_t cells = 0;
  unsigned int placed = 0;
  for (unsigned int part = 0; part < pr.getNumberOfParts(); part++) {
    const Voxel& shape = p.getShape(pr.getShapeIdOfPart(part));
    const std::uint64_t n = shape.countState(Voxel::kFilled) + shape.countState(Voxel::kVariable);
    for (unsigned int k = 0; k < pr.getPartMaximum(part); k++, placed++) {
      if (placed < a.placementCount() && a.isPlaced(placed)) {
        cells += n;
      }
    }
  }
  if (cells != filled) {
    return "pieces on one cell";
  }
  if (filled < result.countState(Voxel::kFilled)) {
    return "a fixed cell left empty";
  }
  return {};
}

// How many saved solutions of a problem do not fill its result.
unsigned int misfits(const Puzzle& p, const Problem& pr) {
  unsigned int bad = 0;
  for (unsigned int s = 0; s < pr.getNumberOfSavedSolutions(); s++) {
    bad += fillsResult(p, pr, pr.getSavedSolution(s).getAssembly()).empty() ? 0 : 1;
  }
  return bad;
}

// A copy of a fixture without the results of its problems, saved and opened
// again.
Document unsolved(const std::string& file) {
  Document d = openFixture(file);
  for (const Id id : d.problemIds()) {
    (void)d.solveReset(id);
  }
  return openBytes(bytesOf(d));
}

}  // namespace

TEST_CASE("merge audit A: a list made before a solve here ended is refused", "[app][merge]") {
  Document a = fixture(On::Cube);
  const Id pa = barProblem(a, 2);
  // the same problem there, under the same uid, with a solve's results
  Document b = openBytes(bytesOf(a));
  solve(b, b.problemIds()[2]);
  const MergePlan plan = planOf(a, b);
  // a solve here whose end nobody has polled yet
  SolveOptions o;
  o.disassemble = true;
  o.threads = 1;
  REQUIRE(a.solveStart(pa, o).has_value());
  REQUIRE(a.solveWait(pa).has_value());
  const std::string before = bytesOf(a);
  CHECK_FALSE(a.applyMerge(b, plan, {}).has_value());
  CHECK(bytesOf(a) == before);
}

TEST_CASE("merge audit A: solutions with rotations, through a merge and a file", "[app][merge]") {
  const Document b = openFixture("test_rotation_solvers_solved.xmpuzzle");
  SECTION("into the file as it is") {
    Document a = openFixture("test_rotation_solvers.xmpuzzle");
    (void)mergeByDefault(a, b);
    const Document reopened = openBytes(bytesOf(a));
    CHECK(allEqual(planOf(reopened, b)));
  }
  SECTION("into a copy never solved: the solutions as they are there") {
    Document a = unsolved("test_rotation_solvers.xmpuzzle");
    (void)mergeByDefault(a, b);
    CHECK(a.puzzle().getProblem(0).getSolutionsWithRotations() ==
          b.puzzle().getProblem(0).getSolutionsWithRotations());
    CHECK(io::problemText(a.puzzle(), a.puzzle().getProblem(0), io::kProblemSolutions) ==
          io::problemText(b.puzzle(), b.puzzle().getProblem(0), io::kProblemSolutions));
    const Document reopened = openBytes(bytesOf(a));
    CHECK(allEqual(planOf(reopened, b)));
  }
}

TEST_CASE("merge audit A: an assembly solve paused there is carried on here to the same end",
          "[app][merge]") {
  SolveOptions o;
  o.disassemble = true;
  o.threads = 1;
  Document straight = openFixture("DemoPieceGenerator.xmpuzzle");
  const Id sp = straight.problemIds()[0];
  REQUIRE(straight.solveStart(sp, o).has_value());
  REQUIRE(straight.solveWait(sp).has_value());
  (void)straight.poll();
  const std::uint64_t assemblies = straight.puzzle().getProblem(0).getNumAssemblies();
  const std::uint64_t solutions = straight.puzzle().getProblem(0).getNumSolutions();

  // the same solve paused on its way (tried again when it ended first, or
  // was paused before its first assembly)
  std::optional<Document> held;
  for (int attempt = 0; attempt < 200 && !held; attempt++) {
    Document trial = openFixture("DemoPieceGenerator.xmpuzzle");
    const Id tp = trial.problemIds()[0];
    REQUIRE(trial.solveStart(tp, o).has_value());
    while (trial.solveState(tp) == SolveState::Preparing) {
      std::this_thread::yield();
    }
    std::this_thread::sleep_for(std::chrono::microseconds(100 * (attempt % 20)));
    (void)trial.solvePause(tp);
    REQUIRE(trial.solveWait(tp).has_value());
    (void)trial.poll();
    if (trial.puzzle().getProblem(0).getSolveState() == ProblemState::Solving &&
        trial.puzzle().getProblem(0).getNumAssemblies() > 0) {
      held.emplace(std::move(trial));
    }
  }
  REQUIRE(held.has_value());
  const Document b = openBytes(bytesOf(*held));
  REQUIRE(b.puzzle().getProblem(0).getSolveState() == ProblemState::Solving);

  Document a = openFixture("DemoPieceGenerator.xmpuzzle");
  SECTION("into the file as it is") {}
  SECTION("into a copy whose shapes stand at other places") {
    const Id made = a.createShape().value();
    REQUIRE(a.moveShape(made, 0).has_value());
  }
  (void)mergeByDefault(a, b);
  const Id id = a.problemIds()[0];
  REQUIRE(a.puzzle().getProblem(0).getSolveState() == ProblemState::Solving);
  const Result<void> began = a.solveResume(id, o);
  INFO((began ? std::string() : began.error().message));
  REQUIRE(began.has_value());
  REQUIRE(a.solveWait(id).has_value());
  (void)a.poll();
  CHECK(a.puzzle().getProblem(0).getSolveState() == ProblemState::Solved);
  CHECK(a.puzzle().getProblem(0).getNumAssemblies() == assemblies);
  CHECK(a.puzzle().getProblem(0).getNumSolutions() == solutions);
}

TEST_CASE("merge audit A: sliding and stacking solutions, a piece at another place there",
          "[app][merge][sliding][stacking]") {
  const std::string file = GENERATE("test_sliding_solver.xmpuzzle", "test_stacking_hanoi.xmpuzzle",
                                    "sliding/slide_klotski.xmpuzzle");
  CAPTURE(file);
  const std::string bare = bytesOf(unsolved(file));
  Document a = openBytes(bare);
  solveAll(a, a.problemIds()[0], true);
  // there the last shape stands at the first place a piece has
  Document b0 = openBytes(bare);
  unsigned int firstPiece = 0;
  while (firstPiece < b0.shapeIds().size() &&
         sliding::isStartGoalShape(&b0.puzzle().getShape(firstPiece))) {
    firstPiece++;
  }
  REQUIRE(b0.moveShape(b0.shapeIds().back(), firstPiece).has_value());
  solveAll(b0, b0.problemIds()[0], true);
  const Document b = openBytes(bytesOf(b0));
  REQUIRE(b.puzzle().getProblem(0).getNumberOfSavedSolutions() >= 1);
  // a copy never solved takes the solutions; it then holds what a solve
  // here finds
  Document fresh = openBytes(bare);
  (void)mergeByDefault(fresh, b);
  CHECK(fresh.puzzle().getProblem(0).getNumberOfSavedSolutions() ==
        b.puzzle().getProblem(0).getNumberOfSavedSolutions());
  CHECK(allEqual(planOf(fresh, a)));
  const Document reopened = openBytes(bytesOf(fresh));
  CHECK(allEqual(planOf(reopened, a)));
}

TEST_CASE("merge audit A: the solutions of a solve here against the file's, on the other grids",
          "[app][merge]") {
  const std::string file =
      GENERATE("CubeInCage.xmpuzzle", "BallRoom_solved.xmpuzzle",
               "AugmentedSecondStellation.xmpuzzle", "FourPieceTetrahedron.xmpuzzle",
               "new-grids/HexSlab.xmpuzzle", "new-grids/CairoSlab.xmpuzzle");
  CAPTURE(file);
  Document mine = openFixture(file);
  for (const Id id : mine.problemIds()) {
    solveAll(mine, id, false);
  }
  for (unsigned int i = 0; i < mine.puzzle().getNumberOfProblems(); i++) {
    REQUIRE(misfits(mine.puzzle(), mine.puzzle().getProblem(i)) == 0);
  }
  // the file holds no solution the solve did not find
  const Document asFiled = openFixture(file);
  const MergePlan plan = planOf(mine, asFiled);
  for (const MergeItem& it : plan.items) {
    if (it.section == MergeSection::Solutions && it.solutions) {
      CHECK(it.solutions->onlyB == 0);
      CHECK(it.solutions->staleB == 0);
    }
  }
  // into the file without its results: the solve's solutions
  Document empty = unsolved(file);
  (void)mergeByDefault(empty, mine);
  for (unsigned int i = 0; i < empty.puzzle().getNumberOfProblems(); i++) {
    const Problem& pr = empty.puzzle().getProblem(i);
    CHECK(pr.getNumberOfSavedSolutions() ==
          mine.puzzle().getProblem(i).getNumberOfSavedSolutions());
    CHECK(misfits(empty.puzzle(), pr) == 0);
  }
  CHECK(allEqual(planOf(empty, mine)));
  const Document reopened = openBytes(bytesOf(empty));
  CHECK(allEqual(planOf(reopened, mine)));
  // and the file's own united with the solve's
  Document both = openFixture(file);
  (void)mergeByDefault(both, mine);
  for (unsigned int i = 0; i < both.puzzle().getNumberOfProblems(); i++) {
    const Problem& pr = both.puzzle().getProblem(i);
    CHECK(misfits(both.puzzle(), pr) == 0);
    CHECK(pr.getNumberOfSavedSolutions() ==
          mine.puzzle().getProblem(i).getNumberOfSavedSolutions());
  }
}

TEST_CASE("merge audit A: the unsaved list after a merge, an undo, a redo and a save",
          "[app][merge]") {
  const ScratchDir scratch("merge_audit_a_unsaved");
  const On which = GENERATE(On::Cube, On::Sliding, On::Stacking, On::Tilted);
  CAPTURE(static_cast<int>(which));
  Document a0 = fixture(which);
  REQUIRE(a0.save(scratch.path() / "a.xmpuzzle").has_value());
  Document a = Document::open(scratch.path() / "a.xmpuzzle").value();
  Document b = Document::open(scratch.path() / "a.xmpuzzle").value();
  REQUIRE(b.renameShape(b.shapeIds().back(), "Renamed there").has_value());
  REQUIRE(b.setNotes("notes there").has_value());
  (void)b.duplicateProblem(b.problemIds()[0]);
  CHECK(a.unsavedChanges().entries.empty());
  const std::string before = bytesOf(a);
  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));
  MergeChoices choices;
  for (const MergeItem& it : plan.items) {
    if (std::ranges::find(it.choices, MergeChoice::TakeB) != it.choices.end()) {
      choices.byItem[it.key] = MergeChoice::TakeB;
    }
  }
  const Result<MergeOutcome> done = a.applyMerge(b, plan, choices);
  INFO((done ? std::string() : done.error().message));
  REQUIRE(done.has_value());
  const std::string merged = bytesOf(a);
  const UnsavedChanges after = a.unsavedChanges();
  CHECK_FALSE(after.entries.empty());
  CHECK(after.dirty);
  REQUIRE(a.undo().has_value());
  CHECK(bytesOf(a) == before);
  CHECK(a.unsavedChanges().entries.empty());
  REQUIRE(a.redo().has_value());
  CHECK(bytesOf(a) == merged);
  CHECK(a.unsavedChanges() == after);
  // saved: nothing unsaved; undone past the save: as much again
  REQUIRE(a.save(scratch.path() / "a.xmpuzzle").has_value());
  CHECK(a.unsavedChanges().entries.empty());
  CHECK_FALSE(a.unsavedChanges().dirty);
  REQUIRE(a.undo().has_value());
  CHECK(a.unsavedChanges().entries.size() == after.entries.size());
}
