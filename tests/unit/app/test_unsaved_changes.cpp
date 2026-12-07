// SPDX-License-Identifier: GPL-3.0-or-later
// The list of what changed since the save (Document::unsavedChanges,
// app/unsaved_changes.h): each kind of entry and its words on the change
// audit's fixtures, the games, undo and redo, the edit counts, the origins,
// the rows made one, the limit and the caps, and what the list costs. That
// the list is empty exactly when the file is the same is the change
// audit's to prove (test_change_audit.cpp), over every command.
#include "../scratch_dir.h"
#include "app_test_helpers.h"
#include "change_fixtures.h"

#include "shapelogic/app/analysis.h"
#include "shapelogic/app/document.h"
#include "shapelogic/app/sliding_edits.h"
#include "shapelogic/app/stacking_edits.h"
#include "shapelogic/app/tray_edits.h"
#include "shapelogic/app/unsaved_changes.h"
#include "shapelogic/grid/grid_type.h"
#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/model/assembly.h"
#include "shapelogic/model/disassembly.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/solution.h"
#include "shapelogic/model/stacking_types.h"
#include "shapelogic/model/tilted_tray.h"
#include "shapelogic/model/xml_element.h"
#include "shapelogic/solve/solve_session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace sl;
using namespace sl::app;
using sl::test::fixture;
using sl::test::On;
using sl::test::openFixture;
using sl::test::ScratchDir;

namespace {

using Lines = std::vector<std::string>;

// The list as the front end shows it: "subject: text" a line.
Lines lines(const UnsavedChanges& list) {
  Lines out;
  for (const UnsavedChange& e : list.entries) {
    out.push_back(e.subject + ": " + e.text);
  }
  return out;
}
Lines lines(const Document& d) { return lines(d.unsavedChanges()); }

// The one entry of a list.
UnsavedChange only(const Document& d) {
  const UnsavedChanges list = d.unsavedChanges();
  REQUIRE(list.entries.size() == 1);
  return list.entries[0];
}

// The entry of a kind (the first).
UnsavedChange entryOf(const Document& d, ChangeKind kind) {
  const UnsavedChanges list = d.unsavedChanges();
  const auto it = std::ranges::find(list.entries, kind, &UnsavedChange::kind);
  REQUIRE(it != list.entries.end());
  return *it;
}

Id shapeAt(const Document& d, unsigned int i) { return d.shapeIds().at(i); }
Id problemAt(const Document& d, unsigned int i) { return d.problemIds().at(i); }
Id colorAt(const Document& d, unsigned int i) { return d.colorIds().at(i); }
Id rodSetAt(const Document& d, unsigned int i) { return d.rodSetIds().at(i); }
// the cube fixture's first piece (the cage) and its ninth shape
Id cage(const Document& d) { return shapeAt(d, d.puzzle().getProblem(0).getShapeIdOfPart(0)); }
Id spare(const Document& d) { return d.shapeIds().back(); }
Id solutionAt(const Document& d, unsigned int i) {
  return d.puzzle().getProblem(0).getSavedSolution(i).getId();
}

void saveAs(Document& d, const ScratchDir& scratch, const char* name = "saved.xmpuzzle") {
  REQUIRE(d.save(scratch.path() / name).has_value());
  REQUIRE_FALSE(d.dirty());
}

// Runs and ends a solve of a problem (the first).
void solve(Document& d, unsigned int problem = 0) {
  SolveOptions o;
  o.disassemble = true;
  o.threads = 1;
  REQUIRE(d.solveStart(problemAt(d, problem), o).has_value());
  REQUIRE(d.solveWait(problemAt(d, problem)).has_value());
  (void)d.poll();
}

// Adds solutions to a solved problem as a solve does, and leaves it solved.
template <class F>
void addSolutions(Problem& pr, F&& add) {
  pr.markSolving();
  std::forward<F>(add)();
  pr.finishedSolving();
}

// ---- the list of a puzzle by the functions alone (no Document) -------------------

struct Ids {
  std::vector<Id> shapes;
  std::vector<Id> colors;
  std::vector<Id> problems;
  std::vector<Id> rodSets;
  explicit Ids(const Document& d)
      : shapes(d.shapeIds()), colors(d.colorIds()), problems(d.problemIds()),
        rodSets(d.rodSetIds()) {}
  [[nodiscard]] ChangeIds ids() const { return ChangeIds{shapes, colors, problems, rodSets}; }
};

ChangeState stateOf(const Puzzle& p, const Ids& ids, const ChangeBase& base) {
  const ChangeIds spans = ids.ids();
  return changeStateOf(p, spans, &base, [&p, &spans](unsigned int index, std::uint64_t mark) {
    return problemNow(p, p.getProblem(index), index, spans, mark);
  });
}

UnsavedChanges listOf(const Puzzle& p, const Ids& ids, const ChangeBase& base,
                      unsigned int limit = kDefaultChangeLimit) {
  ChangeContext context;
  context.query.limit = limit;
  return compareChanges(base, stateOf(p, ids, base), context);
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

}  // namespace

// ---- each kind and its words ---------------------------------------------------------

TEST_CASE("unsaved changes: a document as opened lists nothing", "[app][changes]") {
  for (const On on : {On::Cube, On::ManySolutions, On::Sliding, On::Stacking, On::Tilted}) {
    const Document d = fixture(on);
    const UnsavedChanges list = d.unsavedChanges();
    CHECK(list == UnsavedChanges{});
    CHECK(list.origin == ChangeOrigin::Opened);
    CHECK_FALSE(list.dirty);
    CHECK_FALSE(list.sameAsSaved);
  }
}

TEST_CASE("unsaved changes: shapes, colors, notes and the lists' order", "[app][changes]") {
  Document d = fixture(On::Cube);
  // the notes
  REQUIRE(d.setNotes("another text").has_value());
  {
    const UnsavedChange e = only(d);
    CHECK(e.kind == ChangeKind::Notes);
    CHECK(e.severity == ChangeSeverity::Edit);
    CHECK(e.subject == "Notes");
    CHECK(e.text == "changed");
    CHECK(e.problem == 0);
    CHECK(e.shape == 0);
    CHECK(e.moves == -1);
    const UnsavedChanges list = d.unsavedChanges();
    CHECK(list.dirty);
    CHECK_FALSE(list.sameAsSaved);
  }
  REQUIRE(d.undo().has_value());

  // a shape no problem uses: its cells, then its name and weight
  const Id s9 = spare(d);
  REQUIRE(d.editCells(s9, CellTool::Fixed, 0, 0, {{1, 1, 1}}).has_value());
  {
    const UnsavedChange e = only(d);
    CHECK(e.kind == ChangeKind::Shape);
    CHECK(e.severity == ChangeSeverity::Edit);
    CHECK(e.subject == "Shape S9");
    CHECK(e.text == "cells changed (1 edit)");
    CHECK(e.shape == s9);
    CHECK(e.edits == 1);
  }
  REQUIRE(d.renameShape(s9, "Heart").has_value());
  REQUIRE(d.setShapeWeight(s9, 7).has_value());
  CHECK(lines(d) == Lines{"Shape “Heart”: cells, name and weight changed (3 edits)"});
  CHECK(only(d).edits == 3);
  REQUIRE(d.setShapeColor(s9, std::optional<std::uint32_t>{0x112233}).has_value());
  CHECK(lines(d) == Lines{"Shape “Heart”: cells, name, weight and color changed (4 edits)"});
  for (int i = 0; i < 4; i++) {
    REQUIRE(d.undo().has_value());
  }
  CHECK(lines(d).empty());

  // shapes added and removed
  const Id added = d.createShape().value();
  {
    const UnsavedChange e = only(d);
    CHECK(e.kind == ChangeKind::ShapeAdded);
    CHECK(e.severity == ChangeSeverity::Edit);
    CHECK(e.subject == "Shape S10");
    CHECK(e.text == "added");
    CHECK(e.shape == added);
    CHECK(e.edits == 0);
  }
  // (an edit of a shape the file does not have is no line of its own)
  REQUIRE(d.renameShape(added, "New").has_value());
  CHECK(lines(d) == Lines{"Shape “New”: added"});
  REQUIRE(d.undo().has_value());
  REQUIRE(d.undo().has_value());
  REQUIRE(d.deleteShape(s9).has_value());
  {
    const UnsavedChange e = only(d);
    CHECK(e.kind == ChangeKind::ShapeRemoved);
    CHECK(e.subject == "Shape S9");
    CHECK(e.text == "removed");
    CHECK(e.shape == 0);  // the document has it no more
  }
  REQUIRE(d.undo().has_value());

  // the order of a list: minor, and no shape or problem is told as changed
  REQUIRE(d.moveShape(s9, 0).has_value());
  {
    const UnsavedChange e = only(d);
    CHECK(e.kind == ChangeKind::Order);
    CHECK(e.severity == ChangeSeverity::Minor);
    CHECK(e.subject == "Shapes");
    CHECK(e.text == "reordered");
  }
  REQUIRE(d.undo().has_value());
  REQUIRE(d.moveProblem(problemAt(d, 0), 1).has_value());
  CHECK(lines(d) == Lines{"Problems: reordered"});
  REQUIRE(d.undo().has_value());

  // colors
  REQUIRE(d.editColor(colorAt(d, 0), Rgb{0, 0, 200}).has_value());
  {
    const UnsavedChange e = only(d);
    CHECK(e.kind == ChangeKind::Color);
    CHECK(e.subject == "Color C1");
    CHECK(e.text == "changed (#c80000 to #0000c8) (1 edit)");
    CHECK(e.color == colorAt(d, 0));
    CHECK(e.edits == 1);
  }
  REQUIRE(d.undo().has_value());
  const Id c3 = d.addColor(Rgb{1, 2, 3}).value();
  {
    const UnsavedChange e = entryOf(d, ChangeKind::ColorAdded);
    CHECK(e.subject == "Color C3");
    CHECK(e.text == "added");
    CHECK(e.color == c3);
  }
  REQUIRE(d.undo().has_value());
  REQUIRE(d.deleteColor(colorAt(d, 1)).has_value());
  {
    const UnsavedChange e = entryOf(d, ChangeKind::ColorRemoved);
    CHECK(e.subject == "Color C2");
    CHECK(e.text == "removed");
    CHECK(e.color == 0);
  }
  REQUIRE(d.undo().has_value());
  CHECK(d.unsavedChanges() == UnsavedChanges{});
}

TEST_CASE("unsaved changes: problems, their settings and their solutions", "[app][changes]") {
  Document d = fixture(On::Cube);
  const Id p1 = problemAt(d, 0);
  const Id p2 = problemAt(d, 1);

  // a problem's own parts; the edits are counted once, on its first line
  REQUIRE(d.renameProblem(p2, "Second").has_value());
  REQUIRE(d.setSolverOptions(p2, {{"reduce", "0"}}).has_value());
  {
    const UnsavedChanges list = d.unsavedChanges();
    CHECK(lines(list) == Lines{"Problem “Second”: name changed (2 edits)",
                               "Problem “Second”: Solver settings changed"});
    REQUIRE(list.entries.size() == 2);
    CHECK(list.entries[0].kind == ChangeKind::Problem);
    CHECK(list.entries[0].severity == ChangeSeverity::Edit);
    CHECK(list.entries[0].problem == p2);
    CHECK(list.entries[0].edits == 2);
    CHECK(list.entries[1].kind == ChangeKind::SolverSettings);
    CHECK(list.entries[1].edits == 0);
  }
  REQUIRE(d.undo().has_value());
  REQUIRE(d.undo().has_value());
  REQUIRE(d.setPieceCount(p2, cage(d), 0, 2).has_value());
  CHECK(lines(d) == Lines{"Problem P2: pieces changed (1 edit)"});
  REQUIRE(d.undo().has_value());
  REQUIRE(d.setResult(p2, spare(d)).has_value());
  CHECK(lines(d) == Lines{"Problem P2: result changed (1 edit)"});
  REQUIRE(d.undo().has_value());
  REQUIRE(d.setColorRule(p2, colorAt(d, 0), colorAt(d, 1), true).has_value());
  CHECK(lines(d) == Lines{"Problem P2: color rules changed (1 edit)"});
  REQUIRE(d.undo().has_value());
  REQUIRE(d.deleteGroup(p2, 1).has_value());
  CHECK(lines(d) == Lines{"Problem P2: groups changed (1 edit)"});
  REQUIRE(d.undo().has_value());

  // problems added and removed
  const Id p3 = d.createProblem().value();
  {
    const UnsavedChange e = only(d);
    CHECK(e.kind == ChangeKind::ProblemAdded);
    CHECK(e.severity == ChangeSeverity::Edit);
    CHECK(e.subject == "Problem P3");
    CHECK(e.text == "added");
    CHECK(e.problem == p3);
  }
  REQUIRE(d.undo().has_value());
  REQUIRE(d.deleteProblem(p2).has_value());
  {
    const UnsavedChange e = only(d);
    CHECK(e.kind == ChangeKind::ProblemRemoved);
    CHECK(e.severity == ChangeSeverity::Edit);
    CHECK(e.subject == "Problem P2");
    CHECK(e.text == "removed");
    CHECK(e.problem == 0);
  }
  REQUIRE(d.undo().has_value());
  // one with a solution: Save takes it out of the file
  REQUIRE(d.deleteProblem(p1).has_value());
  {
    const UnsavedChange e = only(d);
    CHECK(e.kind == ChangeKind::ProblemRemoved);
    CHECK(e.severity == ChangeSeverity::Removed);
    CHECK(e.subject == "Problem “Problem”");
    CHECK(e.text == "removed (the saved file has its 1 solution)");
  }
  REQUIRE(d.undo().has_value());

  // the take-apart of a solution removed, then the solution
  REQUIRE(d.deleteDisassemblies(p1, std::nullopt).has_value());
  {
    const UnsavedChange e = only(d);
    CHECK(e.kind == ChangeKind::Disassemblies);
    CHECK(e.severity == ChangeSeverity::Removed);
    CHECK(e.subject == "Problem “Problem”");
    CHECK(e.text == "take-aparts of 1 solution removed");
    CHECK(e.problem == p1);
  }
  REQUIRE(d.undo().has_value());
  REQUIRE(d.deleteSolutions(p1, SolutionsToDelete::All).has_value());
  {
    const UnsavedChange e = only(d);
    CHECK(e.kind == ChangeKind::SolutionsRemoved);
    CHECK(e.severity == ChangeSeverity::Removed);
    CHECK(e.text == "1 solution removed (Save removes it from the file)");
    CHECK(e.problem == p1);
  }
  REQUIRE(d.undo().has_value());
  // an edit of a piece takes the solutions with it: what Save removes
  // stands before the edit
  REQUIRE(d.editCells(cage(d), CellTool::Erase, 0, 0, {{0, 0, 0}}).has_value());
  {
    const UnsavedChanges list = d.unsavedChanges();
    REQUIRE(list.entries.size() >= 2);
    CHECK(list.entries[0].kind == ChangeKind::SolutionsRemoved);
    CHECK(list.entries[0].severity == ChangeSeverity::Removed);
    CHECK(list.entries[1].kind == ChangeKind::Shape);
    CHECK(list.entries[1].text == "cells changed (1 edit)");
  }
  REQUIRE(d.undo().has_value());
  CHECK(d.unsavedChanges() == UnsavedChanges{});
}

TEST_CASE("unsaved changes: several solutions removed, and their order", "[app][changes]") {
  Document d = fixture(On::ManySolutions);
  const Id p = problemAt(d, 0);
  REQUIRE(d.deleteSolutions(p, SolutionsToDelete::After, solutionAt(d, 0)).has_value());
  CHECK(lines(d) == Lines{"Problem P1: 2 solutions removed (Save removes them from the file)"});
  REQUIRE(d.undo().has_value());
  CHECK(lines(d).empty());
}

TEST_CASE("unsaved changes: a sliding puzzle's starts, goals, pictures and border",
          "[app][changes]") {
  Document d = fixture(On::Sliding);
  const Id board = shapeAt(d, 0);
  const Id p = problemAt(d, 0);
  // a goal: the layout alone (the solution goes with it). A sliding
  // command tells that everything changed and names no part: no count of
  // edits
  REQUIRE(SlidingEdits(d).placeStamp(board, shapeAt(d, 2), 0, 1, 0, true).has_value());
  {
    const UnsavedChanges list = d.unsavedChanges();
    CHECK(lines(list) == Lines{"Problem P1: 1 solution removed (Save removes it from the file)",
                               "Problem P1: goal changed"});
    REQUIRE(list.entries.size() == 2);
    CHECK(list.entries[1].kind == ChangeKind::Layout);
    CHECK(list.entries[1].severity == ChangeSeverity::Edit);
    CHECK(list.entries[1].problem == p);
  }
  REQUIRE(d.undo().has_value());
  REQUIRE(SlidingEdits(d).setSlideLayout(p, false, {{1, 0, 0}, {0, 1, 0}}).has_value());
  CHECK(entryOf(d, ChangeKind::Layout).text == "start position changed");
  REQUIRE(d.undo().has_value());
  REQUIRE(SlidingEdits(d).cloneStamps(board, true).has_value());
  CHECK(entryOf(d, ChangeKind::Layout).text == "goal changed");
  REQUIRE(d.undo().has_value());

  // pictures
  REQUIRE(d.clearShapeImage(shapeAt(d, 2)).has_value());
  {
    const UnsavedChange e = only(d);
    CHECK(e.kind == ChangeKind::Images);
    CHECK(e.severity == ChangeSeverity::Edit);
    CHECK(e.subject == "Shape S2");
    CHECK(e.text == "picture removed");
    CHECK(e.shape == shapeAt(d, 2));
  }
  REQUIRE(d.undo().has_value());
  Document::ImageChoice picture;
  picture.bytes = sl::test::pngHeader(16, 16);
  picture.src = {0, 0, 16, 16};
  REQUIRE(d.setShapeImage(shapeAt(d, 1), picture).has_value());
  CHECK(lines(d) == Lines{"Shape S1: picture added (29 bytes)"});
  REQUIRE(d.undo().has_value());
  REQUIRE(d.setShapeImage(shapeAt(d, 2), picture).has_value());
  CHECK(lines(d) == Lines{"Shape S2: picture changed"});
  REQUIRE(d.undo().has_value());

  // the board: its border, its name
  Document::BorderChange change;
  change.enabled = true;
  change.color = std::optional<std::uint32_t>{0x334455};
  REQUIRE(d.setTrayBorder(board, change).has_value());
  {
    const UnsavedChange e = only(d);
    CHECK(e.kind == ChangeKind::Border);
    CHECK(e.subject == "Board B1");
    CHECK(e.text == "border changed");
    CHECK(e.shape == board);
  }
  REQUIRE(d.undo().has_value());
  REQUIRE(d.renameShape(board, "Tray").has_value());
  CHECK(lines(d) == Lines{"Board “Tray”: name changed (1 edit)"});
  REQUIRE(d.undo().has_value());
  CHECK(d.unsavedChanges() == UnsavedChanges{});
}

TEST_CASE("unsaved changes: a stacking puzzle's rod sets and stacks", "[app][changes]") {
  Document d = fixture(On::Stacking);
  const Id p = problemAt(d, 0);
  const std::string name = "Problem “" + d.puzzle().getProblem(0).getName() + "”";
  REQUIRE(StackingEdits(d).setStacks(p, false, {{}, {}, {0, 1, 2}}).has_value());
  {
    const UnsavedChange e = only(d);
    CHECK(e.kind == ChangeKind::Layout);
    CHECK(e.subject == name);
    CHECK(e.text == "start position changed (1 edit)");
  }
  REQUIRE(d.undo().has_value());
  REQUIRE(StackingEdits(d).setProblemRodSet(p, rodSetAt(d, 1)).has_value());
  CHECK(entryOf(d, ChangeKind::Layout).text.starts_with("rod set"));
  REQUIRE(d.undo().has_value());

  // the rod sets
  stacking::RodSet rules = d.puzzle().getRodSet(1);
  rules.sizeMatters = !rules.sizeMatters;
  REQUIRE(StackingEdits(d).setRodSetRules(rodSetAt(d, 1), rules).has_value());
  {
    const UnsavedChange e = entryOf(d, ChangeKind::RodSets);
    CHECK(e.severity == ChangeSeverity::Edit);
    CHECK(e.subject.starts_with("Rod set "));
    CHECK(e.text == "changed");
  }
  REQUIRE(d.undo().has_value());
  REQUIRE(StackingEdits(d).addRodSet().has_value());
  CHECK(lines(d) == Lines{"Rod set R3: added"});
  REQUIRE(d.undo().has_value());
  // one moved: the order alone; the problem stands on the rod set it did
  REQUIRE(StackingEdits(d).moveRodSet(rodSetAt(d, 0), 1).has_value());
  CHECK(lines(d) == Lines{"Rod sets: reordered"});
  REQUIRE(d.undo().has_value());
  // a disc's size
  REQUIRE(StackingEdits(d).setDiscSize(shapeAt(d, 0), 5).has_value());
  CHECK(lines(d) == Lines{"Shape S1: cells and size changed (1 edit)"});
  REQUIRE(d.undo().has_value());
  CHECK(d.unsavedChanges() == UnsavedChanges{});
}

TEST_CASE("unsaved changes: a tilted tray", "[app][changes]") {
  Document d = fixture(On::Tilted);
  tilted::Tray tray = *d.puzzle().tray();
  tray.allowance = 0.1;
  REQUIRE(TrayEdits(d).setTray(tray).has_value());
  {
    const UnsavedChange e = entryOf(d, ChangeKind::Tray);
    CHECK(e.severity == ChangeSeverity::Edit);
    CHECK(e.subject == "Tray");
    CHECK(e.text == "changed (" + std::to_string(tray.width) + " by " +
                        std::to_string(tray.height) + ", tilt " + std::to_string(tray.down) +
                        "/" + std::to_string(tray.over) + ")");
  }
  REQUIRE(d.undo().has_value());
  CHECK(d.unsavedChanges() == UnsavedChanges{});
}

TEST_CASE("unsaved changes: what else the file holds", "[app][changes]") {
  // (no command changes it: the puzzle's own attributes and the elements
  // kept from a newer version)
  const Document d = fixture(On::Cube);
  const Ids ids(d);
  Puzzle p = d.puzzle();
  const ChangeBase base = changeBaseOf(p, ids.ids());
  CHECK(listOf(p, ids, base).entries.empty());
  XmlElement kept;
  kept.name = "later";
  p.preserved().children.push_back(PreservedXml::Child{0, kept});
  const UnsavedChanges list = listOf(p, ids, base);
  REQUIRE(list.entries.size() == 1);
  CHECK(list.entries[0].kind == ChangeKind::Other);
  CHECK(list.entries[0].severity == ChangeSeverity::Edit);
  CHECK(list.entries[0].subject == "Puzzle");
  CHECK(list.entries[0].text == "other parts of the file changed");
}

// ---- solutions and solves ------------------------------------------------------------

TEST_CASE("unsaved changes: solutions found, with their moves", "[app][changes][parallel]") {
  const ScratchDir scratch("changes_found");
  Document d = fixture(On::Sliding);
  const Id p = problemAt(d, 0);
  const std::uint64_t moves = d.puzzle().getProblem(0).getSavedSolution(0).getDisassemblyInfo()->sumMoves();
  REQUIRE(moves > 0);
  // the file without its solution
  REQUIRE(d.solveReset(p).has_value());
  REQUIRE(d.puzzle().getProblem(0).getNumberOfSavedSolutions() == 0);
  saveAs(d, scratch);
  CHECK(lines(d).empty());

  solve(d);
  REQUIRE(d.puzzle().getProblem(0).getNumberOfSavedSolutions() == 1);
  {
    const UnsavedChanges list = d.unsavedChanges();
    REQUIRE(list.entries.size() == 2);
    const UnsavedChange& found = list.entries[0];
    CHECK(found.kind == ChangeKind::Solutions);
    CHECK(found.severity == ChangeSeverity::Lost);
    CHECK(found.subject == "Problem P1");
    CHECK(found.text == "1 solution found (" + std::to_string(moves) +
                            (moves == 1 ? " move)" : " moves)"));
    CHECK(found.problem == p);
    const UnsavedChange& solved = list.entries[1];
    CHECK(solved.kind == ChangeKind::Solve);
    CHECK(solved.severity == ChangeSeverity::Lost);
    CHECK(solved.text.starts_with("solve finished"));
    CHECK(list.dirty);
    CHECK_FALSE(list.sameAsSaved);
  }
  // the run undone: the puzzle is as it was saved, and still dirty
  REQUIRE(d.undo().has_value());
  {
    const UnsavedChanges list = d.unsavedChanges();
    CHECK(list.entries.empty());
    CHECK(list.dirty);
    CHECK(list.sameAsSaved);
  }
  REQUIRE(d.redo().has_value());
  CHECK(entryOf(d, ChangeKind::Solutions).text.starts_with("1 solution found"));

  // saved with its solution, then undone past the save: the file has what
  // the document lacks
  saveAs(d, scratch);
  CHECK(d.unsavedChanges() == UnsavedChanges{});
  REQUIRE(d.undo().has_value());
  {
    const UnsavedChanges list = d.unsavedChanges();
    REQUIRE_FALSE(list.entries.empty());
    CHECK(list.entries[0].kind == ChangeKind::SolutionsRemoved);
    CHECK(list.entries[0].text == "1 solution removed (Save removes it from the file)");
    CHECK_FALSE(list.sameAsSaved);
  }
  REQUIRE(d.redo().has_value());
  CHECK(lines(d).empty());
}

TEST_CASE("unsaved changes: solutions an undo past the save brought back", "[app][changes]") {
  const ScratchDir scratch("changes_back");
  Document d = fixture(On::ManySolutions);
  const Id p = problemAt(d, 0);
  const std::string name = "Problem P1: ";
  REQUIRE(d.deleteSolutions(p, SolutionsToDelete::After, solutionAt(d, 0)).has_value());
  saveAs(d, scratch);
  CHECK(lines(d).empty());
  REQUIRE(d.undo().has_value());
  {
    const UnsavedChanges list = d.unsavedChanges();
    REQUIRE_FALSE(list.entries.empty());
    CHECK(list.entries[0].kind == ChangeKind::Solutions);
    CHECK(list.entries[0].severity == ChangeSeverity::Lost);
    CHECK(lines(list)[0] == name + "2 solutions the saved file does not have");
    // (no take-apart is told of them: they came back with theirs)
    CHECK(std::ranges::none_of(list.entries, [](const UnsavedChange& e) {
      return e.kind == ChangeKind::Disassemblies;
    }));
  }
  REQUIRE(d.redo().has_value());
  CHECK(lines(d).empty());
}

TEST_CASE("unsaved changes: a brick puzzle solved, and solved again", "[app][changes][parallel]") {
  const ScratchDir scratch("changes_solved");
  Document d = fixture(On::Cube);
  const Id p = problemAt(d, 0);
  REQUIRE(d.solveReset(p).has_value());
  {
    // the file's results set aside
    const UnsavedChanges list = d.unsavedChanges();
    REQUIRE(list.entries.size() == 1);
    CHECK(list.entries[0].kind == ChangeKind::SolutionsRemoved);
    CHECK(list.entries[0].severity == ChangeSeverity::Removed);
  }
  saveAs(d, scratch);
  solve(d);
  REQUIRE(d.puzzle().getProblem(0).getNumberOfSavedSolutions() == 1);
  {
    // a brick puzzle's solutions have no moves to tell
    const UnsavedChanges list = d.unsavedChanges();
    REQUIRE(list.entries.size() == 2);
    CHECK(lines(list)[0] == "Problem “Problem”: 1 solution found");
    CHECK(list.entries[1].kind == ChangeKind::Solve);
    CHECK(list.entries[1].text.starts_with("solve finished"));
    CHECK(list.entries[1].text.find("arrangement") == std::string::npos);
  }
  saveAs(d, scratch);
  // solved again
  solve(d);
  {
    const UnsavedChanges list = d.unsavedChanges();
    REQUIRE(list.entries.size() >= 2);
    CHECK(list.entries[0].kind == ChangeKind::Solutions);
    CHECK(list.entries[0].text == "1 solution found");
    CHECK(std::ranges::all_of(list.entries, [](const UnsavedChange& e) {
      return e.severity == ChangeSeverity::Lost || e.severity == ChangeSeverity::Removed;
    }));
    // The solutions are told by their ids, so the same answer found again
    // is listed: one found, the file's removed. The solve's own line stands
    // between them when its counts differ from the file's, and the time it
    // took is one of them ("solved again (under a second)").
    const Lines text = lines(list);
    REQUIRE(text.size() >= 2);
    REQUIRE(text.size() <= 3);
    CHECK(text.front() == "Problem “Problem”: 1 solution found");
    CHECK(text.back() == "Problem “Problem”: 1 solution removed (Save removes it from the file)");
    if (text.size() == 3) {
      CHECK(text[1].starts_with("Problem “Problem”: solved again ("));
    }
  }
  // a problem added and solved: its solutions are lost with it
  saveAs(d, scratch);
  const Id copy = d.duplicateProblem(p).value();
  CHECK(lines(d) == Lines{"Problem P3: added"});
  CHECK(only(d).severity == ChangeSeverity::Edit);
  solve(d, 2);
  {
    const UnsavedChange e = only(d);
    CHECK(e.kind == ChangeKind::ProblemAdded);
    CHECK(e.severity == ChangeSeverity::Lost);
    CHECK(e.subject == "Problem P3");
    CHECK(e.text == "added, with 1 solution found");
    CHECK(e.problem == copy);
  }
}

TEST_CASE("unsaved changes: solutions taken apart by an analysis", "[app][changes][parallel]") {
  const ScratchDir scratch("changes_apart");
  Document d = fixture(On::ManySolutions);
  const Id p = problemAt(d, 0);
  const std::string name = "Problem P1: ";
  // (the fixture's solutions are assemblies alone)
  REQUIRE(d.puzzle().getProblem(0).getSavedSolution(0).getDisassembly() == nullptr);
  const auto analyse = [&d, p] {
    AnalyseOptions o;
    o.which = AnalyseWhich::All;
    REQUIRE(d.analyseStart(p, o).has_value());
    for (int i = 0; i < 60000 && d.analysing(p); i++) {
      (void)d.poll();
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    (void)d.poll();
    REQUIRE_FALSE(d.analysing(p));
  };
  analyse();
  {
    const UnsavedChange e = only(d);
    CHECK(e.kind == ChangeKind::Disassemblies);
    CHECK(e.severity == ChangeSeverity::Lost);
    CHECK(e.subject + ": " + e.text == name + "3 solutions taken apart");
    CHECK(e.problem == p);
  }
  // saved, then taken apart again: the solutions keep their ids, and the
  // list tells it all the same
  saveAs(d, scratch);
  CHECK(lines(d).empty());
  analyse();
  CHECK(lines(d) == Lines{name + "solutions taken apart again"});
  // The two take-aparts are one undo step (a run after a run of its kind
  // adds none), which goes back to before the first: the file has the
  // take-aparts the document has no more.
  REQUIRE(d.undo().has_value());
  {
    const UnsavedChange e = only(d);
    CHECK(e.kind == ChangeKind::Disassemblies);
    CHECK(e.severity == ChangeSeverity::Removed);
    CHECK(e.text == "take-aparts of 3 solutions removed");
  }
  REQUIRE(d.redo().has_value());
  CHECK(lines(d) == Lines{name + "solutions taken apart again"});
}

TEST_CASE("unsaved changes: 4,200 solutions found are one line", "[app][changes]") {
  const Document d = fixture(On::Sliding);
  const Ids ids(d);
  Puzzle p = d.puzzle();
  Problem& pr = p.getProblem(0);
  const Solution first = pr.getSavedSolution(0);
  REQUIRE(first.getDisassembly() != nullptr);
  const std::uint64_t moves = first.getDisassemblyInfo()->sumMoves();
  const ChangeBase base = changeBaseOf(p, ids.ids());
  REQUIRE(base.problems.at(ids.problems[0]).results.mark == pr.lastSolutionId());

  const auto add = [&pr, &first](unsigned int count) {
    addSolutions(pr, [&] {
      for (unsigned int i = 0; i < count; i++) {
        pr.addSolution(Assembly(first.getAssembly()), Separation(*first.getDisassembly()));
      }
    });
  };
  add(1);
  CHECK(lines(listOf(p, ids, base)) ==
        Lines{"Problem P1: 1 solution found (" + std::to_string(moves) +
              (moves == 1 ? " move)" : " moves)")});
  add(1);
  CHECK(lines(listOf(p, ids, base)) ==
        Lines{"Problem P1: 2 solutions found (" + std::to_string(moves) + " and " +
              std::to_string(moves) + " moves)"});
  add(4198);
  {
    const UnsavedChanges list = listOf(p, ids, base);
    CHECK(lines(list) == Lines{"Problem P1: 4,200 solutions found (fewest " +
                               std::to_string(moves) + (moves == 1 ? " move)" : " moves)")});
    REQUIRE(list.entries.size() == 1);
    CHECK(list.entries[0].kind == ChangeKind::Solutions);
    CHECK(list.entries[0].severity == ChangeSeverity::Lost);
    CHECK(list.entries[0].problem == ids.problems[0]);
  }
  // more than the list reads the moves of: their count alone
  add(static_cast<unsigned int>(kMaxChangeMovesRead));
  CHECK(lines(listOf(p, ids, base)) == Lines{"Problem P1: 14,200 solutions found"});
  // the list in another order holds the same solutions
  const ChangeBase full = changeBaseOf(p, ids.ids());
  CHECK(listOf(p, ids, full).entries.empty());
  pr.removeSolution(0);
  CHECK(lines(listOf(p, ids, full)) ==
        Lines{"Problem P1: 1 solution removed (Save removes it from the file)"});
}

// ---- games ---------------------------------------------------------------------------

TEST_CASE("unsaved changes: a game played by hand", "[app][changes]") {
  const ScratchDir scratch("changes_game");
  Document d = fixture(On::Sliding);
  const Id p = problemAt(d, 0);
  const std::uint64_t revision = d.revision();
  REQUIRE(d.setPlayState(p, PlayGame{"a game", 34, 34}).value());
  {
    const UnsavedChanges list = d.unsavedChanges();
    REQUIRE(list.entries.size() == 1);
    const UnsavedChange& e = list.entries[0];
    CHECK(e.kind == ChangeKind::Game);
    CHECK(e.severity == ChangeSeverity::Lost);
    CHECK(e.subject == "Problem P1");
    CHECK(e.text == "game played by hand, 34 moves, not saved");
    CHECK(e.problem == p);
    CHECK(e.moves == 34);
    CHECK(e.edits == 0);
    // a send is no edit: the document is not dirty, the list is
    CHECK_FALSE(d.dirty());
    CHECK(list.dirty);
    CHECK_FALSE(list.sameAsSaved);
  }
  // shown before its last move
  REQUIRE(d.setPlayState(p, PlayGame{"a game", 34, 20}).value());
  CHECK(lines(d) == Lines{"Problem P1: game played by hand, 34 moves (shown at move 20), not saved"});
  // the file's game (none) set back: no entry
  REQUIRE(d.setPlayState(p, std::nullopt).value());
  CHECK(d.unsavedChanges() == UnsavedChanges{});
  CHECK(d.revision() == revision);

  // saved with a game; the move shown alone is no change
  REQUIRE(d.setPlayState(p, PlayGame{"a game", 34, 20}).value());
  saveAs(d, scratch);
  CHECK(d.unsavedChanges() == UnsavedChanges{});
  REQUIRE(d.setPlayState(p, PlayGame{"a game", 34, 3}).value());
  CHECK(d.unsavedChanges() == UnsavedChanges{});
  // a game where the file has another
  REQUIRE(d.setPlayState(p, PlayGame{"a game and more", 40, 40}).value());
  {
    const UnsavedChange e = only(d);
    CHECK(e.kind == ChangeKind::Game);
    CHECK(e.text == "game played by hand, 40 moves, not saved (the saved file has one of 34 moves)");
    CHECK(e.moves == 40);
  }
  // Start Over: the document has none where the file has one
  REQUIRE(d.setPlayState(p, std::nullopt).value());
  {
    const UnsavedChanges list = d.unsavedChanges();
    REQUIRE(list.entries.size() == 1);
    const UnsavedChange& e = list.entries[0];
    CHECK(e.kind == ChangeKind::GameRemoved);
    CHECK(e.severity == ChangeSeverity::Removed);
    CHECK(e.text == "saved game of 34 moves set aside (Save removes it from the file)");
    CHECK(e.problem == p);
    CHECK(e.moves == 34);
    CHECK(list.dirty);
  }
  // the file's game again
  REQUIRE(d.setPlayState(p, PlayGame{"a game", 34, 34}).value());
  CHECK(d.unsavedChanges() == UnsavedChanges{});

  // the document's undo never changes a game's line
  REQUIRE(d.setPlayState(p, PlayGame{"another", 2, 2}).value());
  REQUIRE(d.setNotes("with a game").has_value());
  REQUIRE(d.unsavedChanges().entries.size() == 2);
  CHECK(d.unsavedChanges().entries[0].kind == ChangeKind::Game);  // what is lost stands first
  REQUIRE(d.undo().has_value());
  CHECK(only(d).kind == ChangeKind::Game);

  // a problem added with a game, and one removed that the file has a game of
  const Id copy = d.duplicateProblem(p).value();
  REQUIRE(d.setPlayState(copy, PlayGame{"its game", 5, 5}).value());
  {
    const UnsavedChanges list = d.unsavedChanges();
    const Lines text = lines(list);
    CHECK(std::ranges::find(text, "Problem P2: game played by hand, 5 moves, not saved") !=
          text.end());
    CHECK(entryOf(d, ChangeKind::ProblemAdded).severity == ChangeSeverity::Lost);
  }
  REQUIRE(d.undo().has_value());
  REQUIRE(d.setPlayState(p, PlayGame{"a game", 34, 34}).value());
  REQUIRE(d.deleteProblem(p).has_value());
  {
    const UnsavedChange e = entryOf(d, ChangeKind::ProblemRemoved);
    CHECK(e.severity == ChangeSeverity::Removed);
    CHECK(e.text == "removed (the saved file has its 1 solution and its game of 34 moves)");
  }
}

TEST_CASE("unsaved changes: a game whose counts are not known", "[app][changes]") {
  // a v2.3 file's <play>: the text alone
  std::string bytes = fixture(On::Sliding).saveBytes().value();
  const std::size_t at = bytes.find("</problem>");
  REQUIRE(at != std::string::npos);
  bytes.insert(at, "<play>{&quot;at&quot;:2}</play>");
  Document d = Document::openBytes(bytes).value();
  const Id p = problemAt(d, 0);
  REQUIRE(d.playStates().size() == 1);
  REQUIRE(d.playStates()[0].game.moves == -1);
  CHECK(d.unsavedChanges() == UnsavedChanges{});
  // another game: the file's count cannot be told
  REQUIRE(d.setPlayState(p, PlayGame{"a game", 12, 12}).value());
  CHECK(lines(d) ==
        Lines{"Problem P1: game played by hand, 12 moves, not saved (the saved file has another)"});
  REQUIRE(d.setPlayState(p, std::nullopt).value());
  {
    const UnsavedChange e = only(d);
    CHECK(e.kind == ChangeKind::GameRemoved);
    CHECK(e.text == "saved game set aside (Save removes it from the file)");
    CHECK(e.moves == -1);
  }

  // a live game without counts where the file has none (a rescue copy of
  // such a file, stage 5): by the comparison alone
  const Document plain = fixture(On::Sliding);
  const Ids ids(plain);
  const ChangeBase base = changeBaseOf(plain.puzzle(), ids.ids());
  const std::map<Id, LiveGame> live = {{ids.problems[0], LiveGame{7, -1, -1}}};
  const std::map<Id, FileGame> file;
  ChangeContext context;
  context.live = &live;
  context.file = &file;
  const UnsavedChanges list = compareChanges(base, stateOf(plain.puzzle(), ids, base), context);
  REQUIRE(list.entries.size() == 1);
  CHECK(list.entries[0].kind == ChangeKind::Game);
  CHECK(list.entries[0].text == "game played by hand, not saved");
  CHECK(list.entries[0].moves == -1);
}

// ---- undo, redo, the edit counts, saves ----------------------------------------------

TEST_CASE("unsaved changes: undo, redo and the count of edits", "[app][changes]") {
  const ScratchDir scratch("changes_undo");
  Document d = fixture(On::Cube);
  const Id s9 = spare(d);
  REQUIRE(d.renameShape(s9, "one").has_value());
  REQUIRE(d.renameShape(s9, "two").has_value());
  REQUIRE(d.renameShape(s9, "three").has_value());
  CHECK(lines(d) == Lines{"Shape “three”: name changed (3 edits)"});
  REQUIRE(d.undo().has_value());
  CHECK(lines(d) == Lines{"Shape “two”: name changed (2 edits)"});
  REQUIRE(d.redo().has_value());
  CHECK(lines(d) == Lines{"Shape “three”: name changed (3 edits)"});
  // back to the saved state: nothing listed, nothing dirty
  for (int i = 0; i < 3; i++) {
    REQUIRE(d.undo().has_value());
  }
  CHECK(d.unsavedChanges() == UnsavedChanges{});

  // a group of commands is one step, and counts once
  REQUIRE(d.beginGroup("drag").has_value());
  REQUIRE(d.editCells(s9, CellTool::Fixed, 0, 0, {{1, 1, 0}}).has_value());
  REQUIRE(d.editCells(s9, CellTool::Fixed, 0, 0, {{1, 1, 1}}).has_value());
  REQUIRE(d.editCells(s9, CellTool::Fixed, 0, 0, {{0, 1, 1}}).has_value());
  REQUIRE(d.endGroup().has_value());
  CHECK(lines(d) == Lines{"Shape S9: cells changed (1 edit)"});
  CHECK(only(d).edits == 1);
  // edits that cancel out leave no line, whatever their count
  REQUIRE(d.renameShape(s9, "x").has_value());
  REQUIRE(d.renameShape(s9, "").has_value());
  CHECK(lines(d) == Lines{"Shape S9: cells changed (3 edits)"});

  // a save takes the base anew and clears the counts
  saveAs(d, scratch);
  CHECK(d.unsavedChanges() == UnsavedChanges{});
  REQUIRE(d.renameShape(s9, "after").has_value());
  CHECK(lines(d) == Lines{"Shape “after”: name changed (1 edit)"});
  // Save As: another file, the same
  saveAs(d, scratch, "another.xmpuzzle");
  CHECK(d.unsavedChanges() == UnsavedChanges{});

  // undone past the save: the difference is listed, without a count
  REQUIRE(d.undo().has_value());
  {
    const UnsavedChange e = only(d);
    CHECK(e.subject + ": " + e.text == "Shape S9: name changed");
    CHECK(e.edits == 0);
    const UnsavedChanges list = d.unsavedChanges();
    CHECK(list.dirty);
    CHECK_FALSE(list.sameAsSaved);
  }
  REQUIRE(d.redo().has_value());
  CHECK(d.unsavedChanges() == UnsavedChanges{});
  // a save that fails takes no base
  REQUIRE(d.renameShape(s9, "kept").has_value());
  REQUIRE_FALSE(d.save(scratch.path() / "no such folder" / "x.xmpuzzle").has_value());
  CHECK(lines(d) == Lines{"Shape “kept”: name changed (1 edit)"});
}

TEST_CASE("unsaved changes: the answer follows what it was worked out from", "[app][changes]") {
  // (the answer is kept by the revision, the sends and the limit)
  Document d = fixture(On::Cube);
  CHECK(d.unsavedChanges().entries.empty());
  REQUIRE(d.setNotes("x").has_value());
  CHECK(d.unsavedChanges().entries.size() == 1);
  CHECK(d.unsavedChanges() == d.unsavedChanges());
  REQUIRE(d.setPlayState(problemAt(d, 0), PlayGame{"g", 1, 1}).value());
  CHECK(d.unsavedChanges().entries.size() == 2);
  CHECK(d.unsavedChanges(ChangeQuery{1}).entries.size() == 1);
  CHECK(d.unsavedChanges(ChangeQuery{1}).more == 1);
  CHECK(d.unsavedChanges().entries.size() == 2);
  REQUIRE(d.setPlayState(problemAt(d, 0), std::nullopt).value());
  CHECK(d.unsavedChanges().entries.size() == 1);
  REQUIRE(d.undo().has_value());
  CHECK(d.unsavedChanges().entries.empty());
}

// ---- the origins ---------------------------------------------------------------------

TEST_CASE("unsaved changes: what the saved state is", "[app][changes]") {
  const ScratchDir scratch("changes_origin");
  SECTION("opened") {
    Document d = openFixture("PelikanBurr.xmpuzzle");
    CHECK(d.unsavedChanges().origin == ChangeOrigin::Opened);
    CHECK(d.unsavedChanges().entries.empty());
  }
  SECTION("new: the list is what was added") {
    Document d(GridKind::Bricks);
    {
      const UnsavedChanges list = d.unsavedChanges();
      CHECK(list.origin == ChangeOrigin::New);
      CHECK(list.entries.empty());
      CHECK_FALSE(list.dirty);
    }
    (void)d.createShape().value();
    (void)d.createProblem().value();
    CHECK(lines(d) == Lines{"Shape S1: added", "Problem P1: added"});
    CHECK(d.unsavedChanges().origin == ChangeOrigin::New);
    // saved: a file holds it from here
    saveAs(d, scratch);
    CHECK(d.unsavedChanges() == UnsavedChanges{});
  }
  SECTION("new, tilted") {
    tilted::Tray tray;
    tray.width = 6;
    tray.height = 6;
    tray.over = 2;
    tray.down = 1;
    Document d = Document::newTilted(tray).value();
    const UnsavedChanges list = d.unsavedChanges();
    CHECK(list.origin == ChangeOrigin::New);
    CHECK(list.entries.empty());
  }
  SECTION("imported") {
    Document d = Document::importBytes(ImportFormat::PuzzleSolver3D,
                                       "PIECE 2x1x2\nXX X\nRESULT 2x1x2\nXX XX\n")
                     .value();
    {
      const UnsavedChanges list = d.unsavedChanges();
      CHECK(list.origin == ChangeOrigin::Imported);
      CHECK(list.entries.empty());
      // no file holds it: it is not "as it was saved"
      CHECK(list.dirty == d.dirty());
      CHECK_FALSE(list.sameAsSaved);
    }
    REQUIRE(d.setNotes("imported").has_value());
    CHECK(lines(d) == Lines{"Notes: changed"});
    CHECK(d.unsavedChanges().origin == ChangeOrigin::Imported);
    saveAs(d, scratch);
    CHECK(d.unsavedChanges() == UnsavedChanges{});
  }
  SECTION("converted") {
    const Document bricks = openFixture("PelikanBurr.xmpuzzle");
    Document d = bricks.convertGrid(GridKind::Rhombic).value();
    const UnsavedChanges list = d.unsavedChanges();
    CHECK(list.origin == ChangeOrigin::Converted);
    CHECK(list.entries.empty());
    CHECK_FALSE(list.sameAsSaved);
    // (the puzzle it came from is as it was)
    CHECK(bricks.unsavedChanges() == UnsavedChanges{});
  }
  SECTION("opened from a paused solve file") {
    Document from(GridKind::Bricks);
    const Id box = from.createShape(std::array<unsigned int, 3>{2, 4, 4}).value();
    REQUIRE(from.editBox(box, CellTool::Fixed, 0, 0, CellBox{0, 0, 0, 1, 3, 3}).has_value());
    const Id domino = from.createShape(std::array<unsigned int, 3>{2, 1, 1}).value();
    REQUIRE(from.editBox(domino, CellTool::Fixed, 0, 0, CellBox{0, 0, 0, 1, 0, 0}).has_value());
    const Id p = from.createProblem().value();
    REQUIRE(from.setResult(p, box).has_value());
    REQUIRE(from.setPieceCount(p, domino, 16, 16).has_value());
    REQUIRE(from.solvePrepare(p, SolveOptions{}).has_value());
    REQUIRE(from.solveWait(p).has_value());
    const std::filesystem::path file = scratch.path() / "paused.slsolve";
    REQUIRE(from.exportPaused(p, file).has_value());
    auto opened = Document::importPaused(file);
    REQUIRE(opened.has_value());
    const UnsavedChanges list = opened->first.unsavedChanges();
    CHECK(list.origin == ChangeOrigin::ImportedPaused);
    CHECK(list.entries.empty());
    CHECK_FALSE(list.sameAsSaved);
  }
  SECTION("a rescue copy: the changes are not known in detail") {
    Document d = openFixture("PelikanBurr.xmpuzzle");
    d.markUnsaved();
    {
      const UnsavedChanges list = d.unsavedChanges();
      CHECK(list.origin == ChangeOrigin::RescuedUnknown);
      REQUIRE(list.entries.size() == 1);
      CHECK(list.entries[0].kind == ChangeKind::Other);
      CHECK(list.entries[0].severity == ChangeSeverity::Lost);
      CHECK(list.entries[0].subject == "Puzzle");
      CHECK(list.entries[0].text == "Changes kept from a rescue copy: not known in detail");
      CHECK(list.dirty);
      CHECK_FALSE(list.sameAsSaved);
    }
    // an edit and its undo change nothing of that
    REQUIRE(d.setNotes("x").has_value());
    CHECK(d.unsavedChanges().entries.size() == 1);
    REQUIRE(d.undo().has_value());
    CHECK(d.unsavedChanges().entries.size() == 1);
    // saved: known again
    saveAs(d, scratch);
    CHECK(d.unsavedChanges() == UnsavedChanges{});
  }
}

// ---- rows made one, the limit, the caps ----------------------------------------------

TEST_CASE("unsaved changes: many entries of a kind are one, the lost ones apart",
          "[app][changes]") {
  Document d = fixture(On::Cube);
  // five in a row stay apart
  for (int i = 0; i < 5; i++) {
    (void)d.createShape().value();
  }
  CHECK(lines(d) == Lines{"Shape S10: added", "Shape S11: added", "Shape S12: added",
                          "Shape S13: added", "Shape S14: added"});
  // a sixth makes them one, with no id
  (void)d.createShape().value();
  {
    const UnsavedChange e = only(d);
    CHECK(e.kind == ChangeKind::ShapeAdded);
    CHECK(e.severity == ChangeSeverity::Edit);
    CHECK(e.subject == "6 shapes");
    CHECK(e.text == "added");
    CHECK(e.shape == 0);
    CHECK(e.edits == 0);
  }
  for (int i = 0; i < 6; i++) {
    REQUIRE(d.undo().has_value());
  }
  // entries that do not say the same: the kind's word
  for (unsigned int i = 0; i < 6; i++) {
    REQUIRE(d.setShapeWeight(shapeAt(d, i), 5).has_value());
  }
  REQUIRE(d.renameShape(shapeAt(d, 0), "named").has_value());
  CHECK(lines(d) == Lines{"6 shapes: edited"});
  REQUIRE(d.undo().has_value());
  CHECK(lines(d) == Lines{"6 shapes: weight changed"});

  // problems added: an edit each, made one; those with a game are lost and
  // stay apart, before them
  Document s = fixture(On::Sliding);
  std::vector<Id> added;
  for (int i = 0; i < 8; i++) {
    added.push_back(s.createProblem().value());
  }
  CHECK(lines(s) == Lines{"8 problems: added"});
  for (const Id p : added) {
    REQUIRE(s.setPlayState(p, PlayGame{"g", 3, 3}).value());
  }
  {
    const UnsavedChanges list = s.unsavedChanges();
    REQUIRE(list.entries.size() == 16);
    CHECK(std::ranges::all_of(list.entries, [](const UnsavedChange& e) {
      return e.severity == ChangeSeverity::Lost && e.problem != 0;
    }));
    CHECK(list.entries[0].subject == "Problem P2");
    CHECK(list.entries[0].text == "added");
    CHECK(list.entries[1].subject == "Problem P2");
    CHECK(list.entries[1].text == "game played by hand, 3 moves, not saved");
  }
}

TEST_CASE("unsaved changes: the limit cuts the edits before what is lost", "[app][changes]") {
  Document d = fixture(On::Sliding);
  // an edit of the first parts of the file, then what is lost of the last
  REQUIRE(d.renameShape(shapeAt(d, 1), "a").has_value());
  REQUIRE(d.renameShape(shapeAt(d, 2), "b").has_value());
  REQUIRE(d.setNotes("x").has_value());
  REQUIRE(d.moveShape(shapeAt(d, 3), 1).has_value());
  std::vector<Id> added;
  for (int i = 0; i < 3; i++) {
    added.push_back(d.createProblem().value());
    REQUIRE(d.setPlayState(added.back(), PlayGame{"g", 3, 3}).value());
  }
  const UnsavedChanges all = d.unsavedChanges();
  REQUIRE(all.entries.size() == 10);
  CHECK(all.more == 0);
  CHECK(all.moreLost == 0);
  // lost, then removed, edits, the minor ones
  CHECK(std::ranges::is_sorted(all.entries, {}, &UnsavedChange::severity));
  CHECK(all.entries.front().severity == ChangeSeverity::Lost);
  CHECK(all.entries.back().severity == ChangeSeverity::Minor);
  const auto lost = static_cast<std::size_t>(
      std::ranges::count(all.entries, ChangeSeverity::Lost, &UnsavedChange::severity));
  REQUIRE(lost == 6);

  for (unsigned int limit = 0; limit <= 10; limit++) {
    INFO("limit " << limit);
    const UnsavedChanges cut = d.unsavedChanges(ChangeQuery{limit});
    REQUIRE(cut.entries.size() == limit);
    CHECK(cut.more == 10 - limit);
    // the entries are the first of the whole list: no edit before a lost one
    CHECK(std::equal(cut.entries.begin(), cut.entries.end(), all.entries.begin()));
    CHECK(cut.moreLost == (limit < lost ? lost - limit : 0));
    CHECK(cut.dirty);
    CHECK_FALSE(cut.sameAsSaved);  // entries left out are differences too
  }
  // no more than the most a list answers
  CHECK(d.unsavedChanges(ChangeQuery{4000000000U}) == all);
}

TEST_CASE("unsaved changes: the most entries a list answers", "[app][changes]") {
  // 600 problems added with a game each, two lost entries a problem: lost
  // entries stay apart, so the list is as long as the document is large,
  // and the limit bounds it
  Document d(GridKind::Sliding);
  for (int i = 0; i < 600; i++) {
    const Id p = d.createProblem().value();
    REQUIRE(d.setPlayState(p, PlayGame{"g", 1, 1}).value());
  }
  const UnsavedChanges usual = d.unsavedChanges();
  CHECK(usual.entries.size() == kDefaultChangeLimit);
  CHECK(usual.more == 1200 - kDefaultChangeLimit);
  CHECK(usual.moreLost == usual.more);
  const UnsavedChanges most = d.unsavedChanges(ChangeQuery{5000});
  CHECK(most.entries.size() == kMaxChangeLimit);
  CHECK(most.more == 200);
}

TEST_CASE("unsaved changes: a line is never longer than its cap", "[app][changes]") {
  Document d = fixture(On::Cube);
  // a long name, of characters of several bytes
  std::string name;
  for (int i = 0; i < 100; i++) {
    name += "é";
  }
  REQUIRE(d.renameShape(spare(d), name).has_value());
  REQUIRE(d.renameProblem(problemAt(d, 1), std::string(500, 'p')).has_value());
  const UnsavedChanges list = d.unsavedChanges();
  REQUIRE(list.entries.size() == 2);
  for (const UnsavedChange& e : list.entries) {
    CHECK(e.subject.size() <= kMaxChangeSubject);
    CHECK(e.text.size() <= kMaxChangeText);
    CHECK(e.subject.ends_with("…"));
    // cut between characters: the text is still UTF-8 ("é" is two bytes,
    // the first of them 0xC3)
    CHECK(e.subject.find("\xC3…") == std::string::npos);
    // the count of edits is never cut off
    CHECK(e.text.ends_with("name changed (1 edit)"));
  }
  CHECK(list.entries[0].subject.starts_with("Shape “éé"));
  CHECK(list.entries[1].subject.starts_with("Problem “ppp"));
}

// ---- what the list costs -------------------------------------------------------------
//
// The budgets of docs/PLAN_REVIEW/CHANGES-SINCE-SAVE-PLAN.md ("Cost and
// risks"): the base of the largest fixture under 5% of its load time, the
// list of a 2^24-cell shape and of a 100,000-solution problem under 20 ms
// each. Each time is the fastest of several runs, and the bounds here are
// the budgets of an optimized build, wider in one that is not (the cells'
// hash is a loop the optimizer turns into a few instructions a word).

namespace {

#ifdef NDEBUG
constexpr double kSlack = 1.0;
#else
constexpr double kSlack = 5.0;
#endif

}  // namespace

TEST_CASE("unsaved changes: the base costs little beside reading the file",
          "[app][changes][slow]") {
  const std::string path = "tests/data/puzzles/stacking/PanexLevel3to10.xmpuzzle";
  const Document d = Document::open(path).value();
  const Ids ids(d);
  const double load = fastestMs(5, [&path] { REQUIRE(Document::open(path).has_value()); });
  const double base = fastestMs(5, [&d, &ids] {
    const ChangeBase b = changeBaseOf(d.puzzle(), ids.ids());
    REQUIRE(b.problems.size() == ids.problems.size());
  });
  const double list = fastestMs(5, [&d] {
    // (another limit each time: the answer is not the one kept)
    static unsigned int limit = 100;
    REQUIRE(d.unsavedChanges(ChangeQuery{limit++}).entries.empty());
  });
  WARN("the largest fixture: load " << load << " ms, base " << base << " ms ("
                                    << 100.0 * base / load << "% of the load), list " << list
                                    << " ms");
  CHECK(base < 0.05 * load);
  CHECK(list < 20.0 * kSlack);
}

TEST_CASE("unsaved changes: the list of a shape of 2^24 cells", "[app][changes][slow]") {
  Document d(GridKind::Bricks);
  const Id s = d.createShape(std::array<unsigned int, 3>{256, 256, 256}).value();
  REQUIRE(d.editBox(s, CellTool::Fixed, 0, 0, CellBox{0, 0, 0, 255, 255, 127}).has_value());
  REQUIRE(d.puzzle().getShape(0).getXYZ() == (1U << 24U));
  const ScratchDir scratch("changes_cells");
  saveAs(d, scratch);
  unsigned int limit = 100;
  const double same = fastestMs(5, [&d, &limit] {
    REQUIRE(d.unsavedChanges(ChangeQuery{limit++}).entries.empty());
  });
  // one cell of the last word changed
  REQUIRE(d.editCells(s, CellTool::Fixed, 0, 0, {{255, 255, 255}}).has_value());
  const double changed = fastestMs(5, [&d, &limit] {
    REQUIRE(d.unsavedChanges(ChangeQuery{limit++}).entries.size() == 1);
  });
  CHECK(lines(d) == Lines{"Shape S1: cells changed (1 edit)"});
  WARN("a shape of 2^24 cells: the list " << same << " ms as saved, " << changed
                                          << " ms with a cell changed");
  CHECK(same < 20.0 * kSlack);
  CHECK(changed < 20.0 * kSlack);
}

TEST_CASE("unsaved changes: the list of a problem of 100,000 solutions",
          "[app][changes][slow]") {
  const Document d = fixture(On::ManySolutions);
  const Ids ids(d);
  Puzzle p = d.puzzle();
  Problem& pr = p.getProblem(0);
  const Solution first = pr.getSavedSolution(0);
  const auto fill = [&pr, &first](unsigned int upTo) {
    addSolutions(pr, [&] {
      while (pr.getNumberOfSavedSolutions() < upTo) {
        pr.addSolution(Assembly(first.getAssembly()), pr.getNumberOfSavedSolutions());
      }
    });
  };
  fill(50000);
  const ChangeBase base = changeBaseOf(p, ids.ids());
  fill(100000);
  UnsavedChanges list;
  const double took = fastestMs(5, [&] { list = listOf(p, ids, base); });
  REQUIRE(list.entries.size() == 1);
  CHECK(list.entries[0].text == "50,000 solutions found");
  // and of a sliding problem's, whose first new solutions' moves are read
  const Document sliding = fixture(On::Sliding);
  const Ids slidingIds(sliding);
  Puzzle q = sliding.puzzle();
  Problem& qr = q.getProblem(0);
  const Solution slide = qr.getSavedSolution(0);
  const ChangeBase slideBase = changeBaseOf(q, slidingIds.ids());
  addSolutions(qr, [&] {
    while (qr.getNumberOfSavedSolutions() < 100000) {
      qr.addSolution(Assembly(slide.getAssembly()), Separation(*slide.getDisassembly()));
    }
  });
  const double withMoves = fastestMs(5, [&] { list = listOf(q, slidingIds, slideBase); });
  REQUIRE(list.entries.size() == 1);
  CHECK(list.entries[0].text == "99,999 solutions found");
  WARN("a problem of 100,000 solutions: the list " << took << " ms; with moves read "
                                                   << withMoves << " ms");
  CHECK(took < 20.0 * kSlack);
  CHECK(withMoves < 20.0 * kSlack);
}
