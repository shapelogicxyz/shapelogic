// SPDX-License-Identifier: GPL-3.0-or-later
// The list of what changed since the save (Document::unsavedChanges,
// app/unsaved_changes.h): each kind of entry and its words on the change
// audit's fixtures, the games, undo and redo, the edit counts, the origins,
// the rows made one, the limit and the caps, a solve that runs and a paused
// search with what carries it on, and what the list costs. That
// the list is empty exactly when the file is the same is the change
// audit's to prove (test_change_audit.cpp), over every command.
#include "../scratch_dir.h"
#include "app_test_helpers.h"
#include "../model/model_test_helpers.h"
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
#include "shapelogic/solve/panex_search.h"
#include "shapelogic/solve/sliding_search.h"
#include "shapelogic/solve/solve_session.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>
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
// Whether a list has a line.
bool hasLine(const UnsavedChanges& list, const std::string& line) {
  const Lines all = lines(list);
  return std::ranges::find(all, line) != all.end();
}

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

// The problems of a puzzle no solve writes, as the digests read them.
ProblemReader readerOf(const Puzzle& p) {
  return [&p](unsigned int index, const std::function<void(const Problem&)>& visit) {
    visit(p.getProblem(index));
  };
}

ChangeState stateOf(const Puzzle& p, const Ids& ids, const ChangeBase& base) {
  return changeStateOf(p, ids.ids(), &base, readerOf(p));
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
  const std::string saved = d.saveBytes().value();
  const std::uint64_t firstId = d.puzzle().getProblem(0).getSavedSolution(0).getId();
  // Solved again: the same answer, under another id. The file would write
  // the solution as it has it, so none is told as found or removed (audit
  // A, F4); only the solve's own line, when its counts differ from the
  // file's, and the time it took is one of them ("solved again (under a
  // second)").
  solve(d);
  REQUIRE(d.puzzle().getProblem(0).getNumberOfSavedSolutions() == 1);
  REQUIRE(d.puzzle().getProblem(0).getSavedSolution(0).getId() != firstId);
  {
    const UnsavedChanges list = d.unsavedChanges();
    const Lines text = lines(list);
    REQUIRE(text.size() <= 1);
    if (text.size() == 1) {
      CHECK(text[0].starts_with("Problem “Problem”: solved again ("));
      CHECK(list.entries[0].kind == ChangeKind::Solve);
      CHECK(list.entries[0].severity == ChangeSeverity::Lost);
    }
    // nothing listed exactly when the file would be the same
    CHECK(text.empty() == (d.saveBytes().value() == saved));
    CHECK(list.dirty);
    CHECK(list.sameAsSaved == text.empty());
    // and the document reopened from a rescue copy lists the same
    const Document r = sl::test::rescueOf(d);
    CHECK(lines(r) == text);
  }
  // one solution of the two removed since: by their ids again, as found and
  // removed (which of the file's it is, the ids alone cannot say)
  {
    Document two = fixture(On::ManySolutions);
    const Id q = problemAt(two, 0);
    REQUIRE(two.puzzle().getProblem(0).getNumberOfSavedSolutions() == 3);
    solve(two);
    const std::uint64_t found = two.puzzle().getProblem(0).getNumberOfSavedSolutions();
    if (found == 3) {
      // (the fixture's solutions are assemblies alone, the solve's are
      // taken apart: not the file's text)
      CHECK_FALSE(lines(two).empty());
    }
    REQUIRE(two.deleteSolutions(q, SolutionsToDelete::After, solutionAt(two, 0)).has_value());
    CHECK(std::ranges::any_of(two.unsavedChanges().entries, [](const UnsavedChange& e) {
      return e.kind == ChangeKind::SolutionsRemoved;
    }));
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
  // Saved, then taken apart again: the solutions keep their ids and get
  // new stamps, and the take-aparts found are the ones the file has. The
  // file would be the same, and nothing is listed (audit A, F4).
  saveAs(d, scratch);
  CHECK(lines(d).empty());
  const std::string saved = d.saveBytes().value();
  analyse();
  CHECK(d.saveBytes().value() == saved);
  CHECK(lines(d).empty());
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
  CHECK(lines(d).empty());
  // Where the solutions are too many for their text to be compared (here: a
  // base without it), a take-apart run again is told, the trees being the
  // same or not: by the stamps alone.
  {
    const Ids ids(d);
    ChangeBase base = changeBaseOf(d.puzzle(), ids.ids());
    REQUIRE(base.problems.at(p).results.content != 0);
    base.problems.at(p).results.content = 0;
    Puzzle again = d.puzzle();
    Problem& pr = again.getProblem(0);
    for (unsigned int i = 0; i < pr.getNumberOfSavedSolutions(); i++) {
      REQUIRE(pr.getSavedSolution(i).getDisassembly() != nullptr);
      Separation tree(*pr.getSavedSolution(i).getDisassembly());
      pr.setSolutionDisassembly(i, std::move(tree));
    }
    CHECK(lines(listOf(again, ids, base)) == Lines{name + "solutions taken apart again"});
    // with the text: the same
    CHECK(lines(listOf(again, ids, changeBaseOf(d.puzzle(), ids.ids()))).empty());
  }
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
  // its text with the counts the page reads from it (Restore): the file's game
  REQUIRE(d.setPlayState(p, PlayGame{R"({"at":2})", 5, 2}).value());
  CHECK(d.unsavedChanges() == UnsavedChanges{});
  CHECK_FALSE(d.playUnsaved());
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
  CHECK(d.unsavedChanges(sl::test::upTo(1)).entries.size() == 1);
  CHECK(d.unsavedChanges(sl::test::upTo(1)).more == 1);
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
    // (a file this version wrote: a BurrTools one lists that a save
    // rewrites it, test_open_report.cpp)
    const Document d =
        Document::openBytes(openFixture("PelikanBurr.xmpuzzle").saveBytes().value()).value();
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
    const Document bricks =
        Document::openBytes(openFixture("PelikanBurr.xmpuzzle").saveBytes().value()).value();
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
    Document d =
        Document::openBytes(openFixture("PelikanBurr.xmpuzzle").saveBytes().value()).value();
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
    const UnsavedChanges cut = d.unsavedChanges(sl::test::upTo(limit));
    REQUIRE(cut.entries.size() == limit);
    CHECK(cut.more == 10 - limit);
    // the entries are the first of the whole list: no edit before a lost one
    CHECK(std::equal(cut.entries.begin(), cut.entries.end(), all.entries.begin()));
    CHECK(cut.moreLost == (limit < lost ? lost - limit : 0));
    CHECK(cut.dirty);
    CHECK_FALSE(cut.sameAsSaved);  // entries left out are differences too
  }
  // no more than the most a list answers
  CHECK(d.unsavedChanges(sl::test::upTo(4000000000U)) == all);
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
  const UnsavedChanges most = d.unsavedChanges(sl::test::upTo(5000));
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

// ---- solves and saved searches -------------------------------------------------------
//
// What the list says of a problem's search: a solve that runs; a paused
// search with what it has saved in the cache folders and whether the saved
// file carries it on; a paused search with nothing saved; a finished one.
// "The saved file carries it on" is the one line that can tell the user a
// search of days is safe, so each case that says it opens the file again
// and finds the search. The searches are saved in the test's ScratchDir.

namespace {

// The list as the engine asks for it: with the folders the sliding and the
// stacking searches are saved in.
ChangeQuery foldersIn(const std::filesystem::path& work) {
  ChangeQuery query;
  query.slideFolder = (work / "sliding").string();
  query.panexFolder = (work / "panex").string();
  return query;
}

Lines lines(const Document& d, const ChangeQuery& query) { return lines(d.unsavedChanges(query)); }

// The entry of a problem's search in a list; null when it has none.
const UnsavedChange* searchIn(const UnsavedChanges& list, Id problem) {
  const auto it = std::ranges::find_if(list.entries, [problem](const UnsavedChange& e) {
    return e.kind == ChangeKind::Search && e.problem == problem;
  });
  return it == list.entries.end() ? nullptr : &*it;
}

// Every entry of a problem's searches in a list, in its order.
std::vector<UnsavedChange> searchesIn(const UnsavedChanges& list, Id problem) {
  std::vector<UnsavedChange> out;
  for (const UnsavedChange& e : list.entries) {
    if (e.kind == ChangeKind::Search && e.problem == problem) {
      out.push_back(e);
    }
  }
  return out;
}

bool tellsSearch(const UnsavedChanges& list) {
  return std::ranges::any_of(list.entries,
                             [](const UnsavedChange& e) { return e.kind == ChangeKind::Search; });
}

// The entry of a problem's search (there is one).
UnsavedChange searchOf(const Document& d, const ChangeQuery& query, Id problem) {
  const UnsavedChanges list = d.unsavedChanges(query);
  const UnsavedChange* e = searchIn(list, problem);
  REQUIRE(e != nullptr);
  return *e;
}

// The bytes of the files below folders, by a walk of the test's own.
std::uint64_t bytesBelow(const std::vector<std::string>& folders) {
  std::uint64_t bytes = 0;
  for (const std::string& folder : folders) {
    for (const auto& e : std::filesystem::recursive_directory_iterator(folder)) {
      if (e.is_regular_file()) {
        bytes += e.file_size();
      }
    }
  }
  return bytes;
}

// "1.5 KB": the size a search's line tells, between its depth and its folder.
std::string sizeIn(const std::string& text) {
  const std::size_t to = text.find(" in the cache");
  REQUIRE(to != std::string::npos);
  const std::size_t from = text.rfind(", ", to);
  REQUIRE(from != std::string::npos);
  return text.substr(from + 2, to - from - 2);
}

std::string nothingCarries(const std::string& why) {
  return why + ", so after Don’t Save nothing carries it on";
}
std::string mayNotCarry(const std::string& why) {
  return why + ", so after Don’t Save it may not be carried on";
}

// A sliding solve that stops `depth` moves deep, as a save point stops it,
// and saves its search in the query's folder (0: it goes on until paused).
// With nested slides the search goes from both ends from its first level.
SolveOptions slideTo(const ChangeQuery& query, unsigned int depth) {
  SolveOptions o;
  o.disassemble = true;
  o.threads = 2;
  o.sliding.nested = true;
  o.sliding.workDir = query.slideFolder;
  o.sliding.maxDepth = depth;
  return o;
}

// Starts a problem's solve, or carries it on, and waits until it stopped.
void runToItsStop(Document& d, Id problem, const SolveOptions& o, bool carryOn) {
  const Result<void> began = carryOn ? d.solveResume(problem, o) : d.solveStart(problem, o);
  INFO((began ? std::string() : began.error().message));
  REQUIRE(began.has_value());
  REQUIRE(d.solveWait(problem).has_value());
  (void)d.poll();
}

// Waits until a problem's running search is `depth` moves deep.
void untilDeep(const Document& d, Id problem, std::uint64_t depth) {
  for (int i = 0; i < 60000 && isActive(d.solveState(problem)) &&
                  d.solveProgress(problem).value().searchDepth < depth;
       i++) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
}

// The list of a puzzle by the functions alone, with what the test says of
// the solves and of the cache folders.
UnsavedChanges listWith(const Puzzle& p, const Ids& ids, const ChangeBase& base,
                        const ChangeContext& context) {
  return compareChanges(base, stateOf(p, ids, base), context);
}

}  // namespace

// The plan's rows "paused, search in the cache" (carried on, and not) and
// "paused in memory, nothing saved on disk", on a search that never ends
// (fifteen pieces, two of them swapped).
TEST_CASE("unsaved changes: a paused sliding search, and whether the saved file carries it on",
          "[app][changes][sliding][parallel]") {
  const ScratchDir scratch("changes_slide_search");
  const ChangeQuery query = foldersIn(scratch.path());
  Document d = openFixture("sliding/slide_swapped_fifteen.xmpuzzle");
  saveAs(d, scratch);
  const Id p = problemAt(d, 0);
  const std::string name = "Problem “START/GOAL 1”";
  const auto saved = [&query](const Document& of, unsigned int at) {
    return sliding::savedFolders(of.puzzle(), of.puzzle().getProblem(at), query.slideFolder);
  };

  // Paused with its search in the cache, and the file has the problem
  // unsolved: nothing would carry the search on.
  runToItsStop(d, p, slideTo(query, 6), false);
  REQUIRE(d.solveState(p) == SolveState::Paused);
  {
    const UnsavedChange e = searchOf(d, query, p);
    CHECK(e.severity == ChangeSeverity::Lost);
    CHECK(e.subject == name);
    CHECK(e.text == "search paused 6 moves deep (3 + 3), " + sizeIn(e.text) +
                        " in the cache folder; " +
                        nothingCarries("the saved file has no paused solve"));
    REQUIRE(e.folders.size() == 1);
    CHECK(e.folders == saved(d, 0));
    CHECK(e.bytes > 0);
    CHECK(e.bytes == bytesBelow(e.folders));
    CHECK(sizeIn(e.text).ends_with(" KB"));
    // asked without the folders, nothing is said of the disk: the solve as
    // the file would hold it
    const UnsavedChanges plain = d.unsavedChanges();
    CHECK_FALSE(tellsSearch(plain));
    CHECK(entryOf(d, ChangeKind::Solve).text ==
          "solve started: searched 6 moves deep, not finished");
    CHECK(entryOf(d, ChangeKind::Solve).severity == ChangeSeverity::Lost);
  }

  // Saved, the solve paused: the file has the paused solve, and nothing is listed.
  saveAs(d, scratch);
  CHECK(lines(d, query).empty());

  // Carried on two moves and paused again. The file's paused solve names
  // the same search, which knows where it is: only the counts since the
  // save go with Don't Save.
  runToItsStop(d, p, slideTo(query, 8), true);
  REQUIRE(d.solveState(p) == SolveState::Paused);
  {
    const UnsavedChanges list = d.unsavedChanges(query);
    REQUIRE(list.entries.size() == 1);
    const UnsavedChange& e = list.entries[0];
    CHECK(e.kind == ChangeKind::Search);
    CHECK(e.severity == ChangeSeverity::Edit);
    CHECK(e.problem == p);
    CHECK(e.text == "search paused 8 moves deep (4 + 4), " + sizeIn(e.text) +
                        " in the cache folder; the saved file carries it on from here");
    REQUIRE(e.folders.size() == 1);
    CHECK(e.folders == saved(d, 0));
    CHECK(e.bytes == bytesBelow(e.folders));
    CHECK(list.dirty);
    CHECK_FALSE(list.sameAsSaved);
    // And so it does: the file opened again finds the search, and Continue
    // takes it up eight moves deep.
    Result<Document> again = Document::open(scratch.path() / "saved.xmpuzzle");
    REQUIRE(again.has_value());
    const Id q = problemAt(*again, 0);
    CHECK(saved(*again, 0) == e.folders);
    runToItsStop(*again, q, slideTo(query, 8), true);
    const std::vector<LogLine> log = again->takeSolveLog(q);
    const std::string carried = "Carried on the saved search in " + e.folders[0] +
                                ": the start end 4 moves deep, the goal end 4,";
    CHECK(std::ranges::any_of(log,
                              [&carried](const LogLine& l) { return l.text.starts_with(carried); }));
  }

  // Its Solver settings stored anew since the save: the search is named by
  // them too, so whether the file's solve finds it is in doubt, and doubt
  // is told as lost.
  REQUIRE(d.setSolverOptions(p, {{"slideEfficiency", "1"}}).has_value());
  {
    const UnsavedChange e = searchOf(d, query, p);
    CHECK(e.severity == ChangeSeverity::Lost);
    CHECK(e.text == "search paused 8 moves deep (4 + 4), " + sizeIn(e.text) +
                        " in the cache folder; " +
                        mayNotCarry("the saved file has other Solver settings"));
  }
  REQUIRE(d.undo().has_value());
  CHECK(searchOf(d, query, p).severity == ChangeSeverity::Edit);

  // The search's folder deleted (View ▸ Manage Cache): nothing is saved any
  // more. Told at once, with no revision between: such an answer is not kept.
  const std::uint64_t revision = d.revision();
  std::filesystem::remove_all(query.slideFolder);
  CHECK(d.revision() == revision);
  {
    const UnsavedChanges list = d.unsavedChanges(query);
    CHECK(lines(list) ==
          Lines{name + ": search paused 8 moves deep: not saved on disk, so Continue begins it "
                       "again"});
    REQUIRE(list.entries.size() == 1);
    CHECK(list.entries[0].kind == ChangeKind::Search);
    CHECK(list.entries[0].severity == ChangeSeverity::Lost);
    CHECK(list.entries[0].folders.empty());
    CHECK(list.entries[0].bytes == 0);
  }

  // Another definition: aborted, a goal taken off the board, solved anew
  // and paused. The file's paused solve is of the board as it was, and its
  // search has another name.
  REQUIRE(d.solveAbort(p).has_value());
  const Id board = shapeAt(d, d.puzzle().getProblem(0).getResultId());
  REQUIRE(SlidingEdits(d).clearStampAt(board, 0, 0, 0, true).value());
  runToItsStop(d, p, slideTo(query, 4), false);
  REQUIRE(d.solveState(p) == SolveState::Paused);
  {
    const UnsavedChange e = searchOf(d, query, p);
    CHECK(e.severity == ChangeSeverity::Lost);
    CHECK(e.text == "search paused 4 moves deep, " + sizeIn(e.text) + " in the cache folder; " +
                        nothingCarries("the saved file has the problem as it was"));
    CHECK(e.folders == saved(d, 0));
    // (the file's solve finds no search under its own name)
    Result<Document> again = Document::open(scratch.path() / "saved.xmpuzzle");
    REQUIRE(again.has_value());
    CHECK(saved(*again, 0).empty());
  }

  // A problem no file has: a copy, solved and paused.
  const Id copy = d.duplicateProblem(p).value();
  runToItsStop(d, copy, slideTo(query, 4), false);
  REQUIRE(d.solveState(copy) == SolveState::Paused);
  {
    const UnsavedChanges list = d.unsavedChanges(query);
    const UnsavedChange* e = searchIn(list, copy);
    REQUIRE(e != nullptr);
    CHECK(e->severity == ChangeSeverity::Lost);
    CHECK(e->subject == "Problem P2");
    CHECK(e->text == "search paused 4 moves deep, " + sizeIn(e->text) + " in the cache folder; " +
                         nothingCarries("no saved file has this problem"));
    CHECK(e->folders == saved(d, 1));
    CHECK(e->folders != saved(d, 0));
    const auto added = std::ranges::find(list.entries, ChangeKind::ProblemAdded,
                                         &UnsavedChange::kind);
    REQUIRE(added != list.entries.end());
    CHECK(added->text == "added, with a solve under way");
    CHECK(added->severity == ChangeSeverity::Lost);
    // the first problem's line beside it
    CHECK(searchIn(list, p) != nullptr);
  }

  // The file's paused problem taken out of the document (its solve aborted
  // first, as the commands ask): Save would take the paused solve out of
  // the file.
  REQUIRE(d.solveAbort(p).has_value());
  REQUIRE(d.deleteProblem(p).has_value());
  {
    const UnsavedChanges list = d.unsavedChanges(query);
    const auto removed = std::ranges::find(list.entries, ChangeKind::ProblemRemoved,
                                           &UnsavedChange::kind);
    REQUIRE(removed != list.entries.end());
    CHECK(removed->text == "removed (the saved file has its paused solve)");
    CHECK(removed->severity == ChangeSeverity::Removed);
    CHECK(searchIn(list, p) == nullptr);
  }
}

// The plan's row "running": whatever the file has.
TEST_CASE("unsaved changes: a solve that runs is told as running",
          "[app][changes][sliding][parallel]") {
  const ScratchDir scratch("changes_slide_running");
  const ChangeQuery query = foldersIn(scratch.path());
  Document d = openFixture("sliding/slide_swapped_fifteen.xmpuzzle");
  saveAs(d, scratch);
  const Id p = problemAt(d, 0);
  REQUIRE(d.solveStart(p, slideTo(query, 0)).has_value());
  untilDeep(d, p, 2);
  REQUIRE(isActive(d.solveState(p)));
  {
    const UnsavedChanges list = d.unsavedChanges(query);
    const UnsavedChange* e = searchIn(list, p);
    REQUIRE(e != nullptr);
    INFO(e->text);
    CHECK(e->severity == ChangeSeverity::Lost);
    CHECK(e->subject == "Problem “START/GOAL 1”");
    CHECK(e->text.starts_with("solve running, "));
    // (begun afresh since the file was saved)
    CHECK(e->text.ends_with(" deep. Not saved: the file holds it as before Solve."));
    CHECK(e->folders.empty());
    CHECK(e->bytes == 0);
    CHECK(list.dirty);
    CHECK_FALSE(list.sameAsSaved);
    // in place of the state the file would hold, not beside it
    CHECK(std::ranges::none_of(
        list.entries, [](const UnsavedChange& c) { return c.kind == ChangeKind::Solve; }));
    // and with no folders asked, running all the same
    const UnsavedChanges plain = d.unsavedChanges();
    REQUIRE(searchIn(plain, p) != nullptr);
    CHECK(searchIn(plain, p)->text.starts_with("solve running"));
  }
  // saved beside the run: as of the move its search had finished
  {
    const Result<SaveReport> saved = d.save(scratch.path() / "saved.xmpuzzle");
    REQUIRE(saved.has_value());
    if (!saved->solving.empty()) {
      REQUIRE(saved->solving[0].copy.kind == SaveCopy::Kind::Move);
      const std::uint64_t move = saved->solving[0].copy.move.value_or(0);
      const UnsavedChanges list = d.unsavedChanges(query);
      const UnsavedChange* e = searchIn(list, p);
      REQUIRE(e != nullptr);
      INFO(e->text);
      CHECK(e->severity == ChangeSeverity::Lost);
      CHECK(e->text.ends_with(". Saved as of move " + std::to_string(move) +
                              "; what it finds after that is not in the file."));
      CHECK(list.dirty);
    }
  }
  REQUIRE(d.solvePause(p).has_value());
  REQUIRE(d.solveWait(p).has_value());
  (void)d.poll();
  // no longer running: the line of a running solve is gone at once (an
  // answer worked out beside a run is not kept)
  {
    const UnsavedChanges list = d.unsavedChanges(query);
    const UnsavedChange* e = searchIn(list, p);
    CHECK((e == nullptr || !e->text.starts_with("solve running")));
  }
  REQUIRE(d.solveAbort(p).has_value());
  CHECK_FALSE(tellsSearch(d.unsavedChanges(query)));
}

// A stacking problem's paused solve is its saved search, found by the name
// of its folder (the rules, the stacks and the problem's uid), whatever
// state the file has the problem in: with the uid in the file, the file
// carries it on.
TEST_CASE("unsaved changes: a paused stacking search is carried on by the file's uid",
          "[app][changes][stacking][parallel]") {
  const ScratchDir scratch("changes_stack_search");
  const ChangeQuery query = foldersIn(scratch.path());
  Document d = openFixture("stacking/stack_panex_swap_5.xmpuzzle");
  saveAs(d, scratch);
  const Id p = problemAt(d, 0);
  REQUIRE(d.puzzle().getProblem(0).getUid() != 0);
  SolveOptions o;
  o.disassemble = true;
  o.threads = 1;
  o.stacking.workDir = query.panexFolder;
  o.stacking.solver = stacking::StackingSolver::Panex;
  const auto folderOf = [&query](const Document& of, unsigned int at) {
    return panex::searchFolder(of.puzzle(), of.puzzle().getProblem(at), query.panexFolder);
  };
  const auto deep = [&d](unsigned int at) {
    return std::to_string(d.puzzle().getProblem(at).getSearchDepth()) + " moves deep";
  };
  // a few moves on, then paused
  const auto runOn = [&](Id problem, unsigned int at, bool carryOn) {
    const std::uint64_t from = d.puzzle().getProblem(at).getSearchDepth();
    REQUIRE((carryOn ? d.solveResume(problem, o) : d.solveStart(problem, o)).has_value());
    untilDeep(d, problem, from + 4);
    REQUIRE(d.solvePause(problem).has_value());
    REQUIRE(d.solveWait(problem).has_value());
    (void)d.poll();
    REQUIRE(d.solveState(problem) == SolveState::Paused);
  };

  // running
  REQUIRE(d.solveStart(p, o).has_value());
  untilDeep(d, p, 4);
  REQUIRE(isActive(d.solveState(p)));
  {
    const UnsavedChange e = searchOf(d, query, p);
    INFO(e.text);
    CHECK(e.severity == ChangeSeverity::Lost);
    CHECK(e.text.starts_with("solve running, "));
    // (its search saves itself in the folder the file's uid names)
    CHECK(e.text.ends_with(" deep. Its search is kept in the cache folder, and the saved file "
                           "carries it on from there."));
  }
  REQUIRE(d.solvePause(p).has_value());
  REQUIRE(d.solveWait(p).has_value());
  (void)d.poll();
  REQUIRE(d.solveState(p) == SolveState::Paused);

  // paused, its search saved: the file has the problem unsolved, and its uid
  {
    const UnsavedChanges list = d.unsavedChanges(query);
    REQUIRE(list.entries.size() == 1);
    const UnsavedChange& e = list.entries[0];
    CHECK(e.kind == ChangeKind::Search);
    CHECK(e.severity == ChangeSeverity::Edit);
    CHECK(e.subject == "Problem P1");
    CHECK(e.text == "search paused " + deep(0) + ", " + sizeIn(e.text) +
                        " in the cache folder; the saved file carries it on from here");
    CHECK(e.folders == std::vector<std::string>{folderOf(d, 0)});
    CHECK(e.bytes > 0);
    CHECK(e.bytes == bytesBelow(e.folders));
    // And so it does: the file opened again names the same folder, and is
    // told of the search there.
    Result<Document> again = Document::open(scratch.path() / "saved.xmpuzzle");
    REQUIRE(again.has_value());
    CHECK(folderOf(*again, 0) == e.folders[0]);
    CHECK(again->savedSearch(problemAt(*again, 0), query.panexFolder).value().has_value());
  }
  // asked without the folders: paused in memory, and no more is known
  {
    const UnsavedChange e = only(d);
    CHECK(e.kind == ChangeKind::Search);
    CHECK(e.severity == ChangeSeverity::Lost);
    CHECK(e.text == "search paused " + deep(0) + ", not finished");
  }
  // A puzzle no file holds: the paused solve exported, and imported with
  // its search into another cache folder. As imported nothing is listed
  // (the origin says what it is); carried on, its search is in no saved
  // file.
  {
    const std::filesystem::path file = scratch.path() / "swap.slsolve";
    ChangeQuery there = query;
    there.panexFolder = (scratch.path() / "panex-there").string();
    REQUIRE(d.exportPaused(p, file, {query.panexFolder, true}).has_value());
    auto imported = Document::importPaused(file, {}, there.panexFolder);
    REQUIRE(imported.has_value());
    Document& e = imported->first;
    const Id q = imported->second;
    CHECK(e.unsavedChanges(there).origin == ChangeOrigin::ImportedPaused);
    CHECK(lines(e, there).empty());
    SolveOptions t = o;
    t.stacking.workDir = there.panexFolder;
    const std::uint64_t from = e.puzzle().getProblem(0).getSearchDepth();
    REQUIRE(e.solveResume(q, t).has_value());
    untilDeep(e, q, from + 4);
    REQUIRE(e.solvePause(q).has_value());
    REQUIRE(e.solveWait(q).has_value());
    (void)e.poll();
    REQUIRE(e.solveState(q) == SolveState::Paused);
    const UnsavedChange c = searchOf(e, there, q);
    CHECK(c.severity == ChangeSeverity::Lost);
    CHECK(c.text == "search paused " +
                        std::to_string(e.puzzle().getProblem(0).getSearchDepth()) +
                        " moves deep, " + sizeIn(c.text) + " in the cache folder; " +
                        nothingCarries("the puzzle is in no saved file"));
    CHECK(c.bytes == bytesBelow(c.folders));
  }
  // saved, and carried on: the same
  saveAs(d, scratch);
  CHECK(lines(d, query).empty());
  runOn(p, 0, true);
  CHECK(searchOf(d, query, p).severity == ChangeSeverity::Edit);
  CHECK(searchOf(d, query, p).text.ends_with("; the saved file carries it on from here"));

  // a problem no file has: a copy, with a uid of its own and so a search of its own
  const Id copy = d.duplicateProblem(p).value();
  runOn(copy, 1, false);
  {
    const UnsavedChanges list = d.unsavedChanges(query);
    const UnsavedChange* e = searchIn(list, copy);
    REQUIRE(e != nullptr);
    CHECK(e->severity == ChangeSeverity::Lost);
    CHECK(e->text == "search paused " + deep(1) + ", " + sizeIn(e->text) +
                         " in the cache folder; " +
                         nothingCarries("no saved file has this problem"));
    CHECK(e->folders == std::vector<std::string>{folderOf(d, 1)});
    CHECK(folderOf(d, 1) != folderOf(d, 0));
    const auto added = std::ranges::find(list.entries, ChangeKind::ProblemAdded,
                                         &UnsavedChange::kind);
    REQUIRE(added != list.entries.end());
    CHECK(added->text == "added, with a solve under way");
    CHECK(added->severity == ChangeSeverity::Lost);
    REQUIRE(searchIn(list, p) != nullptr);
    CHECK(searchIn(list, p)->severity == ChangeSeverity::Edit);
  }

  // the folders deleted: nothing is saved of either
  std::filesystem::remove_all(query.panexFolder);
  {
    const UnsavedChanges list = d.unsavedChanges(query);
    for (const auto& [problem, at] : {std::pair<Id, unsigned int>{p, 0}, {copy, 1}}) {
      const UnsavedChange* e = searchIn(list, problem);
      REQUIRE(e != nullptr);
      CHECK(e->severity == ChangeSeverity::Lost);
      CHECK(e->text ==
            "search paused " + deep(at) + ": not saved on disk, so Continue begins it again");
      CHECK(e->folders.empty());
    }
  }

  // The stacks changed since the save: the search saved now has another
  // name than the file's problem gives its own.
  REQUIRE(d.solveAbort(p, query.panexFolder).has_value());
  REQUIRE(StackingEdits(d).moveDisc(p, false, 0, 0, 1).has_value());
  runOn(p, 0, false);
  {
    const UnsavedChange e = searchOf(d, query, p);
    CHECK(e.severity == ChangeSeverity::Lost);
    CHECK(e.text == "search paused " + deep(0) + ", " + sizeIn(e.text) +
                        " in the cache folder; " +
                        nothingCarries("the saved file has the problem as it was"));
    Result<Document> again = Document::open(scratch.path() / "saved.xmpuzzle");
    REQUIRE(again.has_value());
    CHECK(folderOf(*again, 0) != e.folders.at(0));
    CHECK_FALSE(again->savedSearch(problemAt(*again, 0), query.panexFolder).value().has_value());
  }
}

// The plan's row "finished": the solve it left, in the words of a solve,
// and no search.
TEST_CASE("unsaved changes: a search that finished is told as the solve it left",
          "[app][changes][sliding][stacking][parallel]") {
  const ScratchDir scratch("changes_search_finished");
  const ChangeQuery query = foldersIn(scratch.path());
  SECTION("sliding: paused in the cache, then carried on to its end") {
    Document d = openFixture("sliding/slide_klotski.xmpuzzle");
    const Id p = problemAt(d, 0);
    saveAs(d, scratch);
    SolveOptions o = slideTo(query, 10);
    o.sliding.nested = false;
    runToItsStop(d, p, o, false);
    REQUIRE(d.solveState(p) == SolveState::Paused);
    CHECK(searchOf(d, query, p).severity == ChangeSeverity::Lost);
    o.sliding.maxDepth = 0;
    runToItsStop(d, p, o, true);
    REQUIRE(d.solveState(p) == SolveState::Finished);
    const UnsavedChanges list = d.unsavedChanges(query);
    CHECK_FALSE(tellsSearch(list));
    // (and the holes the first solve of an older file sets up)
    REQUIRE(list.entries.size() >= 2);
    CHECK(list.entries[0].kind == ChangeKind::Solutions);
    CHECK(list.entries[0].text.starts_with("1 solution found ("));
    CHECK(list.entries[1].kind == ChangeKind::Solve);
    CHECK(list.entries[1].severity == ChangeSeverity::Lost);
    CHECK(list.entries[1].text.starts_with("solve finished"));
    // a finished search keeps nothing in the cache
    CHECK(sliding::savedFolders(d.puzzle(), d.puzzle().getProblem(0), query.slideFolder).empty());
  }
  SECTION("stacking") {
    Document d = fixture(On::Stacking);
    const Id p = problemAt(d, 1);
    SolveOptions o;
    o.disassemble = true;
    o.threads = 1;
    o.stacking.workDir = query.panexFolder;
    runToItsStop(d, p, o, false);
    REQUIRE(d.solveState(p) == SolveState::Finished);
    const UnsavedChanges list = d.unsavedChanges(query);
    CHECK_FALSE(tellsSearch(list));
    REQUIRE(list.entries.size() == 2);
    CHECK(list.entries[0].text == "1 solution found (42 moves)");
    CHECK(list.entries[1].kind == ChangeKind::Solve);
    CHECK(list.entries[1].severity == ChangeSeverity::Lost);
    CHECK(list.entries[1].text.starts_with("solve finished"));
  }
}

// A tilted problem tried at the tray's other tilts (decision 0056): the
// results are what a solve left, lost without a save, and removed from the
// file by an edit that clears them with the solutions.
TEST_CASE("unsaved changes: the results at the other tilts", "[app][changes][tilted]") {
  const ScratchDir scratch("changes_other_tilts");
  Document d = fixture(On::Tilted);
  const Id p = problemAt(d, 0);
  saveAs(d, scratch);
  REQUIRE(TrayEdits(d).tiltsStart(p, SolveOptions{}).has_value());
  // (a job stays the document's until a poll() has put its results in)
  for (int tries = 0; tries < 6000; tries++) {
    const bool active = d.solving();
    bool took = false;
    while (d.poll()) {
      took = true;
    }
    if (!took && !active) {
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  REQUIRE_FALSE(d.solving());
  REQUIRE_FALSE(d.puzzle().getProblem(0).otherTilts().empty());
  const UnsavedChanges tried = d.unsavedChanges();
  REQUIRE(tried.entries.size() == 1);
  CHECK(tried.entries[0].kind == ChangeKind::Solve);
  CHECK(tried.entries[0].severity == ChangeSeverity::Lost);
  CHECK(tried.entries[0].problem == p);
  CHECK(tried.entries[0].text.starts_with("tried at "));
  CHECK(tried.entries[0].text.find(" other tilts: ") != std::string::npos);
  // a rescue copy carries the base that tells it
  const Document rescued = sl::test::rescueOf(d);
  CHECK(rescued.unsavedChanges() == sl::test::asRescued(tried, d, rescued));

  saveAs(d, scratch);
  CHECK(d.unsavedChanges().entries.empty());
  REQUIRE(d.solveReset(p, "").has_value());
  REQUIRE(d.puzzle().getProblem(0).otherTilts().empty());
  const UnsavedChanges reset = d.unsavedChanges();
  CHECK(std::ranges::any_of(reset.entries, [p](const UnsavedChange& e) {
    return e.problem == p && e.severity == ChangeSeverity::Removed &&
           e.text == "results at the other tilts removed (Save removes them from the file)";
  }));
  REQUIRE(d.undo().has_value());
  CHECK(d.unsavedChanges().entries.empty());

  // A file edited by hand to have no tray keeps its <otherTilts> on disk,
  // but a puzzle without a tray has none, so they are cleared on open and
  // the next save drops them: the base is the file's, so the list says it,
  // and the document is unsaved from the open on (the file repairs plan,
  // stage C: test_open_report.cpp).
  Puzzle hand = d.puzzle();
  REQUIRE_FALSE(hand.getProblem(0).otherTilts().empty());
  hand.setTray(std::nullopt);
  const Document opened = Document::openBytes(io::writePuzzle(hand)).value();
  REQUIRE(opened.puzzle().getProblem(0).otherTilts().empty());
  CHECK(opened.dirty());
  const UnsavedChanges dropped = opened.unsavedChanges();
  CHECK(std::ranges::any_of(dropped.entries, [&opened](const UnsavedChange& e) {
    return e.problem == problemAt(opened, 0) && e.severity == ChangeSeverity::Removed &&
           e.text == "results at the other tilts removed (Save removes them from the file)";
  }));
  CHECK(std::ranges::any_of(dropped.entries, [](const UnsavedChange& e) {
    return e.kind == ChangeKind::Opened && e.severity == ChangeSeverity::Removed;
  }));
}

// Every word of a search's line by the functions alone: the solves and the
// cache folders are what the test says they are.
TEST_CASE("unsaved changes: the words of a search, by what is known of it", "[app][changes]") {
  const Document d = fixture(On::Sliding);
  const Ids ids(d);
  const Id id = problemAt(d, 0);
  // The fixture's problem as a pause leaves it: no solution yet, its start
  // waiting, twelve moves deep. So the file has it; since then the search
  // went on to 210 moves.
  Puzzle p = d.puzzle();
  const Assembly start = p.getProblem(0).getSavedSolution(0).getAssembly();
  const auto waiting = [&start] { return PendingAssembly{Assembly(start), false, 0, 0}; };
  {
    Problem& pr = p.getProblem(0);
    pr.removeAllSolutions();
    pr.markSolving();
    pr.addPending(waiting());
    pr.setSearchStats(1000, 12, 0);
  }
  const ChangeBase base = changeBaseOf(p, ids.ids());
  p.getProblem(0).setSearchStats(900000, 210, 0);

  SearchOnDisk disk;
  disk.found = true;
  disk.folders = {"/cache/sliding/slide-1"};
  disk.bytes = 412'000'000'000ULL;
  disk.ends = {106, 104};
  disk.bothEnds = true;
  std::map<Id, RunNow> runs;
  ChangeContext context;
  context.runs = &runs;
  // (a search that runs is asked of without its sizes)
  bool sized = true;
  context.onDisk = [&disk, &sized](Id, bool sizes) -> std::optional<SearchOnDisk> {
    sized = sizes;
    return disk;
  };
  // the search's entry of the puzzle `now` against the file
  const auto toldOf = [&](const Puzzle& now, const ChangeBase& file) {
    const UnsavedChanges list = listWith(now, ids, file, context);
    const UnsavedChange* e = searchIn(list, id);
    REQUIRE(e != nullptr);
    CHECK(e->text.size() <= kMaxChangeText);
    return *e;
  };
  const auto told = [&] { return toldOf(p, base); };
  const std::string carried = "the saved file carries it on from here";

  SECTION("paused, its search in the cache, and the file carries it on") {
    UnsavedChange e = told();
    CHECK(e.subject == "Problem P1");
    CHECK(e.text == "search paused 210 moves deep (106 + 104), 412 GB in the cache folder; " +
                        carried);
    CHECK(e.severity == ChangeSeverity::Edit);
    CHECK(e.folders == disk.folders);
    CHECK(e.bytes == disk.bytes);
    CHECK(sized);
    // levels in an offload folder
    disk.offloaded = true;
    disk.folders.emplace_back("/nas/slide-1");
    e = told();
    CHECK(e.text ==
          "search paused 210 moves deep (106 + 104), 412 GB in the cache and offload folders; " +
              carried);
    CHECK(e.folders.size() == 2);
    disk.offloaded = false;
    // from the start alone
    disk.ends = {210, 0};
    disk.bothEnds = false;
    CHECK(told().text == "search paused 210 moves deep, 412 GB in the cache folder; " + carried);
    // a saved search that tells no depth: the problem's own
    disk.ends = {0, 0};
    CHECK(told().text == "search paused 210 moves deep, 412 GB in the cache folder; " + carried);
    // the saved search's depth, where the problem's count is behind it
    disk.ends = {120, 100};
    disk.bothEnds = true;
    CHECK(told().text ==
          "search paused 220 moves deep (120 + 100), 412 GB in the cache folder; " + carried);
  }

  SECTION("the size, in the cache manager's units") {
    const std::vector<std::pair<std::uint64_t, std::string>> sizes = {
        {0, "0 bytes"},
        {1, "1 byte"},
        {999, "999 bytes"},
        {1000, "1.0 KB"},
        {1754, "1.8 KB"},
        {9940, "9.9 KB"},
        {9960, "10 KB"},
        {999'499, "999 KB"},
        {999'500, "1.0 MB"},
        {1'500'000, "1.5 MB"},
        {34'000'000'000ULL, "34 GB"},
        {1'200'000'000'000ULL, "1.2 TB"},
        {2'000'000'000'000'000ULL, "2000 TB"},
    };
    for (const auto& [bytes, text] : sizes) {
      disk.bytes = bytes;
      CHECK(sizeIn(told().text) == text);
    }
  }

  SECTION("what the file does not carry on") {
    // no file holds the puzzle (new, imported, converted, a paused solve file)
    context.fileHeld = false;
    UnsavedChange e = told();
    CHECK(e.severity == ChangeSeverity::Lost);
    CHECK(e.text == "search paused 210 moves deep (106 + 104), 412 GB in the cache folder; " +
                        nothingCarries("the puzzle is in no saved file"));
    CHECK(e.folders == disk.folders);
    context.fileHeld = true;
    // the file has the problem solved, not paused
    e = toldOf(p, changeBaseOf(d.puzzle(), ids.ids()));
    CHECK(e.severity == ChangeSeverity::Lost);
    CHECK(e.text == "search paused 210 moves deep (106 + 104), 412 GB in the cache folder; " +
                        nothingCarries("the saved file has no paused solve"));
    // the problem has another uid than the file's: its searches another name
    Puzzle renamed = p;
    renamed.getProblem(0).renewUid();
    e = toldOf(renamed, base);
    CHECK(e.severity == ChangeSeverity::Lost);
    CHECK(e.text == "search paused 210 moves deep (106 + 104), 412 GB in the cache folder; " +
                        nothingCarries("the saved file has the problem as it was"));
  }

  SECTION("in doubt is lost") {
    // another start waits than the one the file's solve carries on
    Puzzle other = p;
    other.getProblem(0).addPending(waiting());
    UnsavedChange e = toldOf(other, base);
    CHECK(e.severity == ChangeSeverity::Lost);
    CHECK(e.text == "search paused 210 moves deep (106 + 104), 412 GB in the cache folder; " +
                        mayNotCarry("the saved file is paused at another start"));
    // other Solver settings stored, or another grid of the optimized
    // paths: a search is named by them too
    Puzzle set = p;
    set.getProblem(0).setSolverOptions({{"slideEfficiency", "1"}});
    e = toldOf(set, base);
    CHECK(e.severity == ChangeSeverity::Lost);
    CHECK(e.text == "search paused 210 moves deep (106 + 104), 412 GB in the cache folder; " +
                        mayNotCarry("the saved file has other Solver settings"));
    Puzzle grid = p;
    grid.getProblem(0).setSlideGrid(3);
    e = toldOf(grid, base);
    CHECK(e.severity == ChangeSeverity::Lost);
    CHECK(e.text.ends_with(mayNotCarry("the saved file has other Solver settings")));
  }

  SECTION("running") {
    // (the run carries on the file's paused solve, twelve moves deep)
    const std::string after = "; what it finds after that is not in the file.";
    const std::string asFile = "Saved as of move 12" + after;
    runs[id] = RunNow{true, false, false, 210};
    UnsavedChange e = told();
    CHECK(e.severity == ChangeSeverity::Lost);
    CHECK(e.text == "solve running, 210 moves deep (106 + 104). " + asFile);
    CHECK(e.folders.empty());
    CHECK(e.bytes == 0);
    // (no walk of a folder the run writes, nor of an offload folder)
    CHECK_FALSE(sized);
    // its last save is of an earlier level: the total alone
    disk.ends = {100, 104};
    CHECK(told().text == "solve running, 210 moves deep. " + asFile);
    // nothing known of the cache folders
    context.onDisk = nullptr;
    CHECK(told().text == "solve running, 210 moves deep. " + asFile);
    // before its first move
    runs[id].depth = 0;
    CHECK(told().text == "solve running. " + asFile);
    // told even when the run has changed nothing yet
    runs[id].depth = 12;
    Puzzle asSaved = p;
    asSaved.getProblem(0).setSearchStats(1000, 12, 0);
    CHECK(toldOf(asSaved, base).text == "solve running, 12 moves deep. " + asFile);
    // What a save made while it ran wrote of it (Document::save): as of a
    // move, before its first, as it stood (paused at a save point), as at an
    // earlier pause or save point, or the problem as before Solve (also a
    // Solve begun since the save).
    runs[id].depth = 210;
    runs[id].file = RunInFile::Move;
    runs[id].fileMove = 179;
    CHECK(told().text == "solve running, 210 moves deep. Saved as of move 179" + after);
    runs[id].fileMove = 0;
    CHECK(told().text == "solve running, 210 moves deep. Saved before its first move" + after);
    runs[id].file = RunInFile::AtSave;
    CHECK(told().text == "solve running, 210 moves deep. Saved as it stood at the save" + after);
    // Carried on since as another search (the switch): the file holds the
    // search it was carried on from, kept until the search made from it
    // deletes it (Audit S, finding 3); as of a move, or as the file's
    // paused solve.
    const std::string kept =
        " of the search it was carried on from, which the file takes up only while that is kept.";
    const std::string gone =
        "solve running, 210 moves deep. Not saved: the file holds the search it was carried on "
        "from, which is deleted, so Continue begins it again.";
    runs[id].file = RunInFile::Move;
    runs[id].fileMove = 0;
    runs[id].fileSearch = FileSearch::CarriedFrom;
    CHECK(told().text == "solve running, 210 moves deep. Saved before the first move" + kept);
    runs[id].fileMove = 179;
    CHECK(told().text == "solve running, 210 moves deep. Saved as of move 179" + kept);
    runs[id].fileSearch = FileSearch::Gone;
    CHECK(told().text == gone);
    runs[id].file = RunInFile::AsFile;
    CHECK(told().text == gone);
    runs[id].fileSearch = FileSearch::CarriedFrom;
    CHECK(told().text == "solve running, 210 moves deep. Saved as of move 12" + kept);
    // (a file that holds the run otherwise than as of a move: as before)
    runs[id].file = RunInFile::AtSave;
    CHECK(told().text == "solve running, 210 moves deep. Saved as it stood at the save" + after);
    runs[id].fileSearch = FileSearch::Same;
    runs[id].file = RunInFile::Earlier;
    CHECK(told().text ==
          "solve running, 210 moves deep. Saved as at an earlier pause or save point" + after);
    runs[id].file = RunInFile::BeforeSolve;
    CHECK(told().text ==
          "solve running, 210 moves deep. Not saved: the file holds it as before Solve.");
    // the file has the problem as no paused solve: the run began afresh
    runs[id].file = RunInFile::AsFile;
    CHECK(toldOf(p, changeBaseOf(d.puzzle(), ids.ids())).text ==
          "solve running, 210 moves deep. Not saved: the file holds it as before Solve.");
    // a brick puzzle's solve has no depth to tell
    const Document cube = fixture(On::Cube);
    const Ids cubeIds(cube);
    std::map<Id, RunNow> cubeRuns{{problemAt(cube, 0), RunNow{true, false, false, 7}}};
    ChangeContext cubeContext;
    cubeContext.runs = &cubeRuns;
    const UnsavedChanges list = listWith(cube.puzzle(), cubeIds,
                                         changeBaseOf(cube.puzzle(), cubeIds.ids()), cubeContext);
    REQUIRE(list.entries.size() == 1);
    CHECK(list.entries[0].kind == ChangeKind::Search);
    CHECK(list.entries[0].severity == ChangeSeverity::Lost);
    CHECK(list.entries[0].text == "solve running. Not saved: the file holds it as before Solve.");
  }

  SECTION("paused with nothing saved on disk") {
    disk = SearchOnDisk{};
    UnsavedChange e = told();
    CHECK(e.severity == ChangeSeverity::Lost);
    CHECK(e.text == "search paused 210 moves deep: not saved on disk, so Continue begins it again");
    CHECK(e.folders.empty());
    const auto plain = [&](const Puzzle& now) {
      const UnsavedChanges list = listWith(now, ids, base, context);
      CHECK_FALSE(tellsSearch(list));
      return std::ranges::any_of(list.entries, [](const UnsavedChange& c) {
        return c.kind == ChangeKind::Solve && c.severity == ChangeSeverity::Lost;
      });
    };
    // Not said of a saved search that is there and was not read (it is
    // kept, and Continue tries it again), nor of a solve with no start
    // waiting, nor when nothing is known of the cache folders: the solve
    // is then told as the file would hold it.
    runs[id] = RunNow{false, true, true, 0};
    CHECK(plain(p));
    runs.clear();
    Puzzle none = p;
    (void)none.getProblem(0).takePending();
    CHECK(plain(none));
    context.onDisk = nullptr;
    CHECK(plain(p));
  }

  SECTION("numbers too long for the line never cut what becomes of the search") {
    Puzzle other = p;
    other.getProblem(0).addPending(waiting());
    const std::string fate = mayNotCarry("the saved file is paused at another start");
    // the ends go first
    disk.ends = {5000, 4999};
    disk.bytes = 1'200'000'000'000ULL;
    CHECK(toldOf(other, base).text ==
          "search paused 9,999 moves deep, 1.2 TB in the cache folder; " + fate);
    // then the folders
    disk.offloaded = true;
    CHECK(toldOf(other, base).text == "search paused 9,999 moves deep, 1.2 TB saved; " + fate);
    disk.ends = {4000000000U, 4000000000U};
    CHECK(toldOf(other, base).text == "search paused 8,000,000,000 moves deep, 1.2 TB saved; " +
                                          fate);
    disk.bytes = 0xFFFFFFFFFFFFFFFFULL;
    const UnsavedChange e = toldOf(other, base);
    CHECK(e.text.starts_with("search paused"));
    CHECK(e.text.ends_with(fate));
    CHECK(e.bytes == disk.bytes);
  }
}

// ---- a search saved under a name the problem had (audit A, F1 and F3) ---------------
//
// A sliding problem's saved searches go by a key of its board, its starts
// and goals and its pieces (sliding::savedSearchesKey), and the marks name
// shapes by their places: a shape moved in the list or a board added gives
// the problem another key while its solve stays as it is. An undo or an
// abort takes the solve away and leaves its search in the cache. The list
// tells each search the document as it is no longer finds.

namespace {

const std::string kFileAlone =
    "only the saved file’s paused solve finds it: after Save nothing carries it on";

// What is saved of the first problem's searches as a document's problem
// names them now.
std::vector<std::string> foundBy(const Document& of, const ChangeQuery& query) {
  return sliding::savedFolders(of.puzzle(), of.puzzle().getProblem(0), query.slideFolder);
}

// The fifteen puzzle's file with its solve paused six moves deep, its
// search in the query's folder.
std::filesystem::path pausedSlideFile(const ScratchDir& scratch, const ChangeQuery& query) {
  Document d = openFixture("sliding/slide_swapped_fifteen.xmpuzzle");
  saveAs(d, scratch);
  runToItsStop(d, problemAt(d, 0), slideTo(query, 6), false);
  REQUIRE(d.solveState(problemAt(d, 0)) == SolveState::Paused);
  saveAs(d, scratch);
  return scratch.path() / "saved.xmpuzzle";
}

}  // namespace

// Audit A, F1: the file has the solve paused, its search in the cache. An
// edit that leaves the solve as it is and gives the problem another name
// for its searches listed only itself ("Shapes: reordered"), and Save then
// wrote a paused solve that begins again at the first move.
TEST_CASE("unsaved changes: a paused sliding search that Save would leave behind is told",
          "[app][changes][sliding][parallel]") {
  const ScratchDir scratch("changes_slide_left_by_save");
  const ChangeQuery query = foldersIn(scratch.path());
  const std::filesystem::path file = pausedSlideFile(scratch, query);
  const std::string name = "Problem “START/GOAL 1”";
  struct Edit {
    const char* what;
    std::function<void(Document&)> make;
    std::string line;
  };
  const std::vector<Edit> edits = {
      {"a piece moved in the list",
       [](Document& d) { REQUIRE(d.moveShape(shapeAt(d, 1), 2).has_value()); },
       "Shapes: reordered"},
      {"a board added",
       [](Document& d) { REQUIRE(SlidingEdits(d).addStartGoal({2, 2, 1}).has_value()); },
       "Board B2: added"},
      {"a shape made and moved up among the pieces",
       [](Document& d) {
         const Id made = d.createShape().value();
         REQUIRE(d.moveShape(made, 1).has_value());
       },
       "Shape S1: added"},
  };
  for (const Edit& edit : edits) {
    INFO(edit.what);
    Result<Document> opened = Document::open(file);
    REQUIRE(opened.has_value());
    Document& d = *opened;
    const Id p = problemAt(d, 0);
    const std::vector<std::string> saved = foundBy(d, query);
    REQUIRE(saved.size() == 1);
    CHECK(lines(d, query).empty());
    edit.make(d);
    // the solve is as the file has it, and no longer finds its search
    REQUIRE(d.puzzle().getProblem(0).getSolveState() == ProblemState::Solving);
    REQUIRE(foundBy(d, query).empty());
    const UnsavedChanges list = d.unsavedChanges(query);
    const std::vector<UnsavedChange> told = searchesIn(list, p);
    REQUIRE(told.size() == 1);
    const UnsavedChange& e = told[0];
    CHECK(e.severity == ChangeSeverity::Lost);
    CHECK(e.subject == name);
    CHECK(e.text == "search paused 6 moves deep (3 + 3), " + sizeIn(e.text) +
                        " in the cache folder; " + kFileAlone);
    CHECK(e.text.size() <= kMaxChangeText);
    CHECK(e.folders == saved);
    CHECK(e.bytes == bytesBelow(saved));
    // first in the list, the edit after it
    REQUIRE(list.entries.size() >= 2);
    CHECK(list.entries[0] == e);
    CHECK(hasLine(list, edit.line));
    CHECK_FALSE(list.sameAsSaved);
    // asked without the folders, nothing is said of the disk
    CHECK_FALSE(tellsSearch(d.unsavedChanges()));
    // And so it is. Don't Save: the file as it is finds the search.
    {
      Result<Document> again = Document::open(file);
      REQUIRE(again.has_value());
      CHECK(foundBy(*again, query) == saved);
      CHECK_FALSE(again->continueStartsOver(problemAt(*again, 0), query.slideFolder).value());
    }
    // Save: the file written finds none, and Continue begins at the first move.
    {
      Result<Document> written = Document::openBytes(d.saveBytes().value());
      REQUIRE(written.has_value());
      REQUIRE(written->puzzle().getProblem(0).getSolveState() == ProblemState::Solving);
      CHECK(foundBy(*written, query).empty());
      CHECK(written->continueStartsOver(problemAt(*written, 0), query.slideFolder).value());
    }
    // the document reopened from a rescue copy says the same
    {
      const Document r = sl::test::rescueOf(d);
      const std::vector<UnsavedChange> again = searchesIn(r.unsavedChanges(query), problemAt(r, 0));
      REQUIRE(again.size() == 1);
      CHECK(again[0].text == e.text);
      CHECK(again[0].severity == ChangeSeverity::Lost);
    }
    // undone: the problem finds its search again, and nothing is listed
    while (d.canUndo()) {
      REQUIRE(d.undo().has_value());
    }
    CHECK(foundBy(d, query) == saved);
    CHECK(lines(d, query).empty());
  }

  // Carried on in this document, then the piece moved: the file's paused
  // solve still finds the search (two moves further than the file says),
  // and the document's no longer does.
  {
    Result<Document> opened = Document::open(file);
    REQUIRE(opened.has_value());
    Document& d = *opened;
    const Id p = problemAt(d, 0);
    runToItsStop(d, p, slideTo(query, 8), true);
    REQUIRE(d.solveState(p) == SolveState::Paused);
    CHECK(searchOf(d, query, p).severity == ChangeSeverity::Edit);
    const std::vector<std::string> saved = foundBy(d, query);
    REQUIRE(d.moveShape(shapeAt(d, 1), 2).has_value());
    const std::vector<UnsavedChange> told = searchesIn(d.unsavedChanges(query), p);
    REQUIRE(told.size() == 1);
    CHECK(told[0].severity == ChangeSeverity::Lost);
    CHECK(told[0].text == "search paused 8 moves deep (4 + 4), " + sizeIn(told[0].text) +
                              " in the cache folder; " + kFileAlone);
    CHECK(told[0].folders == saved);
    // Continue all the same (it begins again, under the problem's new
    // name): two searches, the document's own and the one the file finds.
    CHECK(d.continueStartsOver(p, query.slideFolder).value());
    runToItsStop(d, p, slideTo(query, 4), true);
    REQUIRE(d.solveState(p) == SolveState::Paused);
    const std::vector<UnsavedChange> both = searchesIn(d.unsavedChanges(query), p);
    REQUIRE(both.size() == 2);
    CHECK(both[0].severity == ChangeSeverity::Lost);
    CHECK(both[0].text == "search paused 4 moves deep (2 + 2), " + sizeIn(both[0].text) +
                              " in the cache folder; " +
                              nothingCarries("the saved file has the problem as it was"));
    CHECK(both[0].folders == foundBy(d, query));
    CHECK(both[1].severity == ChangeSeverity::Lost);
    CHECK(both[1].text == "saved search 8 moves deep (4 + 4), " + sizeIn(both[1].text) +
                              " in the cache folder; " + kFileAlone);
    CHECK(both[1].folders == saved);
  }
}

// Audit A, F1, the solve paused in this document: the file has the problem
// unsolved, the search is in the cache, and then a piece is moved in the
// list. The line said "not saved on disk, so Continue begins it again"
// though the search is on the disk, under the name the problem had.
TEST_CASE("unsaved changes: a paused search saved under the name the problem had before an edit",
          "[app][changes][sliding][parallel]") {
  const ScratchDir scratch("changes_slide_left_by_edit");
  const ChangeQuery query = foldersIn(scratch.path());
  Document d = openFixture("sliding/slide_swapped_fifteen.xmpuzzle");
  saveAs(d, scratch);
  const Id p = problemAt(d, 0);
  runToItsStop(d, p, slideTo(query, 6), false);
  REQUIRE(d.solveState(p) == SolveState::Paused);
  const std::vector<std::string> saved = foundBy(d, query);
  REQUIRE(saved.size() == 1);
  const std::string own = searchOf(d, query, p).text;
  CHECK(own.ends_with(nothingCarries("the saved file has no paused solve")));

  REQUIRE(d.moveShape(shapeAt(d, 1), 2).has_value());
  REQUIRE(d.puzzle().getProblem(0).getSolveState() == ProblemState::Solving);
  REQUIRE(foundBy(d, query).empty());
  {
    const std::vector<UnsavedChange> told = searchesIn(d.unsavedChanges(query), p);
    REQUIRE(told.size() == 1);
    CHECK(told[0].severity == ChangeSeverity::Lost);
    CHECK(told[0].text == "search paused 6 moves deep (3 + 3), " + sizeIn(told[0].text) +
                              " in the cache folder; the puzzle has changed since, so Continue "
                              "begins it again unless Undo brings it back");
    CHECK(told[0].text.size() <= kMaxChangeText);
    CHECK(told[0].folders == saved);
    CHECK(told[0].bytes == bytesBelow(saved));
    // Continue would begin again, as the line says
    CHECK(d.continueStartsOver(p, query.slideFolder).value());
  }
  // The document reopened from a rescue copy has no step to undo, and knows
  // the search by the saved file's name for the problem's searches: never
  // "not saved on disk".
  {
    const Document r = sl::test::rescueOf(d);
    const std::vector<UnsavedChange> told = searchesIn(r.unsavedChanges(query), problemAt(r, 0));
    REQUIRE(told.size() == 1);
    CHECK(told[0].severity == ChangeSeverity::Lost);
    CHECK(told[0].text == "search paused 6 moves deep (3 + 3), " + sizeIn(told[0].text) +
                              " in the cache folder; the puzzle has changed since, so Continue "
                              "begins it again");
    CHECK(told[0].folders == saved);
  }
  // Saved so: the file's paused solve begins again too. The search is
  // still told, as one no paused solve finds (it is on the disk, and Undo
  // still gives the problem the name it is saved under).
  REQUIRE(d.save(scratch.path() / "moved.xmpuzzle").has_value());
  {
    const UnsavedChanges list = d.unsavedChanges(query);
    REQUIRE(list.entries.size() == 1);
    const UnsavedChange& e = list.entries[0];
    CHECK(e.kind == ChangeKind::Search);
    CHECK(e.severity == ChangeSeverity::Lost);
    CHECK(e.text == "saved search 6 moves deep (3 + 3), " + sizeIn(e.text) +
                        " in the cache folder; no paused solve finds it, so nothing carries it "
                        "on unless Undo brings its solve back");
    CHECK(e.folders == saved);
    CHECK_FALSE(list.dirty);
    CHECK_FALSE(list.sameAsSaved);
  }
  // and so it does: the move undone, the search is the problem's again
  REQUIRE(d.undo().has_value());
  CHECK(foundBy(d, query) == saved);
  {
    const std::vector<UnsavedChange> told = searchesIn(d.unsavedChanges(query), p);
    REQUIRE(told.size() == 1);
    CHECK(told[0].text.starts_with("search paused 6 moves deep (3 + 3), "));
    CHECK(told[0].text.ends_with(nothingCarries("the saved file has the problem as it was")));
    CHECK(told[0].folders == saved);
  }
  // the search deleted (View ▸ Manage Cache): nothing is saved, under any name
  REQUIRE(d.redo().has_value());
  std::filesystem::remove_all(query.slideFolder);
  CHECK(lines(d, query).empty());
}

// Audit A, F3: the file has the problem unsolved; a solve paused with its
// search in the cache, then undone. The list was empty and said "as it was
// saved" while the search stayed in the cache, found again only by Redo.
TEST_CASE("unsaved changes: the search a solve since undone left in the cache",
          "[app][changes][sliding][parallel]") {
  const ScratchDir scratch("changes_slide_left_by_undo");
  const ChangeQuery query = foldersIn(scratch.path());
  Document d = openFixture("sliding/slide_swapped_fifteen.xmpuzzle");
  saveAs(d, scratch);
  const Id p = problemAt(d, 0);
  runToItsStop(d, p, slideTo(query, 6), false);
  REQUIRE(d.solveState(p) == SolveState::Paused);
  const std::vector<std::string> saved = foundBy(d, query);
  REQUIRE(saved.size() == 1);
  const std::string left = "saved search 6 moves deep (3 + 3), ";
  const std::string nothing =
      " in the cache folder; no paused solve finds it, so nothing carries it on";

  // the run undone: the puzzle is as the file has it, the search is not gone
  REQUIRE(d.undo().has_value());
  REQUIRE(d.puzzle().getProblem(0).getSolveState() == ProblemState::Unsolved);
  REQUIRE(foundBy(d, query) == saved);
  {
    const UnsavedChanges list = d.unsavedChanges(query);
    REQUIRE(list.entries.size() == 1);
    const UnsavedChange& e = list.entries[0];
    CHECK(e.kind == ChangeKind::Search);
    CHECK(e.severity == ChangeSeverity::Lost);
    CHECK(e.problem == p);
    CHECK(e.text == left + sizeIn(e.text) + nothing + " unless Redo brings its solve back");
    CHECK(e.text.size() <= kMaxChangeText);
    CHECK(e.folders == saved);
    CHECK(e.bytes == bytesBelow(saved));
    CHECK(list.dirty);
    CHECK_FALSE(list.sameAsSaved);
    // asked without the folders nothing is known of the disk: as it was saved
    const UnsavedChanges plain = d.unsavedChanges();
    CHECK(plain.entries.empty());
    CHECK(plain.sameAsSaved);
  }
  // and Redo does: the paused solve is back, with its search
  REQUIRE(d.redo().has_value());
  {
    const std::vector<UnsavedChange> told = searchesIn(d.unsavedChanges(query), p);
    REQUIRE(told.size() == 1);
    CHECK(told[0].text.starts_with("search paused 6 moves deep (3 + 3), "));
    CHECK(told[0].text.ends_with(nothingCarries("the saved file has no paused solve")));
  }
  // Undone again, then another edit: no step brings the solve back any
  // more. The search is still told, as what it is: not a loss of this
  // question's making.
  REQUIRE(d.undo().has_value());
  REQUIRE(d.setNotes("after the undo").has_value());
  {
    const UnsavedChanges list = d.unsavedChanges(query);
    const std::vector<UnsavedChange> told = searchesIn(list, p);
    REQUIRE(told.size() == 1);
    CHECK(told[0].severity == ChangeSeverity::Edit);
    CHECK(told[0].text == left + sizeIn(told[0].text) + nothing);
    CHECK(told[0].folders == saved);
    CHECK(lines(list).back() == "Notes: changed");
  }
  REQUIRE(d.undo().has_value());
  {
    const UnsavedChanges list = d.unsavedChanges(query);
    REQUIRE(list.entries.size() == 1);
    CHECK(list.entries[0].kind == ChangeKind::Search);
    CHECK_FALSE(list.sameAsSaved);
  }
  // the search deleted: as it was saved
  std::filesystem::remove_all(query.slideFolder);
  {
    const UnsavedChanges list = d.unsavedChanges(query);
    CHECK(list.entries.empty());
    CHECK(list.dirty);
    CHECK(list.sameAsSaved);
  }
}

// Audit A, F3: the file has the solve paused; the solve aborted, or reset
// by an edit of a piece. "results of the solve removed (Save removes them
// from the file)" said nothing of the search, which stays in the cache and
// which Save leaves with nothing to carry it on.
TEST_CASE("unsaved changes: the file's paused search after its solve was aborted or reset",
          "[app][changes][sliding][parallel]") {
  const ScratchDir scratch("changes_slide_left_by_abort");
  const ChangeQuery query = foldersIn(scratch.path());
  const std::filesystem::path file = pausedSlideFile(scratch, query);
  const std::string name = "Problem “START/GOAL 1”";
  struct Edit {
    const char* what;
    std::function<void(Document&)> make;
    std::string solve;
  };
  const std::vector<Edit> edits = {
      {"the solve aborted",
       [](Document& d) { REQUIRE(d.solveAbort(problemAt(d, 0)).has_value()); },
       "results of the solve removed (Save removes them from the file)"},
      {"a cell of a piece edited",
       [](Document& d) {
         REQUIRE(d.editCells(shapeAt(d, 1), CellTool::Variable, 0, 0, {{0, 0, 0}}).has_value());
       },
       "results of the solve removed (Save removes them from the file)"},
      {"a piece deleted",
       [](Document& d) { REQUIRE(d.deleteShape(d.shapeIds().back()).has_value()); },
       "no longer solved: the problem changed"},
  };
  for (const Edit& edit : edits) {
    INFO(edit.what);
    Result<Document> opened = Document::open(file);
    REQUIRE(opened.has_value());
    Document& d = *opened;
    const Id p = problemAt(d, 0);
    const std::vector<std::string> saved = foundBy(d, query);
    REQUIRE(saved.size() == 1);
    edit.make(d);
    REQUIRE(d.puzzle().getProblem(0).getSolveState() != ProblemState::Solving);
    const UnsavedChanges list = d.unsavedChanges(query);
    const std::vector<UnsavedChange> told = searchesIn(list, p);
    REQUIRE(told.size() == 1);
    CHECK(told[0].severity == ChangeSeverity::Lost);
    CHECK(told[0].text == "saved search 6 moves deep (3 + 3), " + sizeIn(told[0].text) +
                              " in the cache folder; " + kFileAlone);
    CHECK(told[0].folders == saved);
    CHECK(told[0].bytes == bytesBelow(saved));
    // beside the solve's own line, not in place of it
    const auto solve = std::ranges::find(list.entries, ChangeKind::Solve, &UnsavedChange::kind);
    REQUIRE(solve != list.entries.end());
    CHECK(solve->severity == ChangeSeverity::Removed);
    CHECK(solve->subject + ": " + solve->text == name + ": " + edit.solve);
    // And so it is: the search is still on the disk, the file as it is
    // finds it, and the file Save writes has no paused solve for it.
    CHECK(bytesBelow(saved) > 0);
    {
      Result<Document> again = Document::open(file);
      REQUIRE(again.has_value());
      CHECK(foundBy(*again, query) == saved);
    }
    {
      Result<Document> written = Document::openBytes(d.saveBytes().value());
      REQUIRE(written.has_value());
      CHECK(written->puzzle().getProblem(0).getSolveState() != ProblemState::Solving);
    }
    // undone (an abort is no step), the list is empty again
    if (d.canUndo()) {
      REQUIRE(d.undo().has_value());
      CHECK(lines(d, query).empty());
    }
  }

  // The problem deleted: its line names the file's paused solve, and the
  // search has a line of its own after it (of no problem the document has).
  {
    Result<Document> opened = Document::open(file);
    REQUIRE(opened.has_value());
    Document& d = *opened;
    const std::vector<std::string> saved = foundBy(d, query);
    REQUIRE(saved.size() == 1);
    REQUIRE(d.deleteProblem(problemAt(d, 0)).has_value());
    const UnsavedChanges list = d.unsavedChanges(query);
    CHECK(hasLine(list, name + ": removed (the saved file has its paused solve)"));
    const auto search = std::ranges::find(list.entries, ChangeKind::Search, &UnsavedChange::kind);
    REQUIRE(search != list.entries.end());
    CHECK(search->severity == ChangeSeverity::Lost);
    CHECK(search->subject == name);
    CHECK(search->problem == 0);
    CHECK(search->text == "saved search 6 moves deep (3 + 3), " + sizeIn(search->text) +
                              " in the cache folder; " + kFileAlone);
    CHECK(search->folders == saved);
    CHECK(search->bytes == bytesBelow(saved));
    CHECK(std::ranges::count(list.entries, ChangeKind::Search, &UnsavedChange::kind) == 1);
    // asked without the folders: the problem's line alone
    CHECK_FALSE(tellsSearch(d.unsavedChanges()));
    REQUIRE(d.undo().has_value());
    CHECK(lines(d, query).empty());
  }
}

// The same of a stacking problem: its saved search goes by the rules, the
// stacks and the uid, so a disc moved at the start gives it another name
// while the file's problem still finds the search.
TEST_CASE("unsaved changes: a stacking search the saved file finds and the document does not",
          "[app][changes][stacking][parallel]") {
  const ScratchDir scratch("changes_stack_left");
  const ChangeQuery query = foldersIn(scratch.path());
  const std::filesystem::path file = scratch.path() / "saved.xmpuzzle";
  SolveOptions o;
  o.disassemble = true;
  o.threads = 1;
  o.stacking.workDir = query.panexFolder;
  o.stacking.solver = stacking::StackingSolver::Panex;
  std::string folder;
  std::uint64_t depth = 0;
  {
    Document d = openFixture("stacking/stack_panex_swap_5.xmpuzzle");
    saveAs(d, scratch);
    const Id p = problemAt(d, 0);
    REQUIRE(d.solveStart(p, o).has_value());
    untilDeep(d, p, 4);
    REQUIRE(d.solvePause(p).has_value());
    REQUIRE(d.solveWait(p).has_value());
    (void)d.poll();
    REQUIRE(d.solveState(p) == SolveState::Paused);
    saveAs(d, scratch);
    folder = panex::searchFolder(d.puzzle(), d.puzzle().getProblem(0), query.panexFolder);
    depth = d.puzzle().getProblem(0).getSearchDepth();
  }
  Result<Document> opened = Document::open(file);
  REQUIRE(opened.has_value());
  Document& d = *opened;
  const Id p = problemAt(d, 0);
  REQUIRE(d.savedSearch(p, query.panexFolder).value().has_value());
  CHECK(lines(d, query).empty());
  REQUIRE(StackingEdits(d).moveDisc(p, false, 0, 0, 1).has_value());
  REQUIRE_FALSE(d.savedSearch(p, query.panexFolder).value().has_value());
  {
    const UnsavedChanges list = d.unsavedChanges(query);
    const std::vector<UnsavedChange> told = searchesIn(list, p);
    REQUIRE(told.size() == 1);
    CHECK(told[0].severity == ChangeSeverity::Lost);
    CHECK(told[0].text == "saved search " + std::to_string(depth) + " moves deep, " +
                              sizeIn(told[0].text) + " in the cache folder; " + kFileAlone);
    CHECK(told[0].folders == std::vector<std::string>{folder});
    CHECK(told[0].bytes == bytesBelow(told[0].folders));
    CHECK(hasLine(list, "Problem P1: start position changed (1 edit)"));
    // the file as it is finds the search; the file Save writes does not
    Result<Document> again = Document::open(file);
    REQUIRE(again.has_value());
    CHECK(again->savedSearch(problemAt(*again, 0), query.panexFolder).value().has_value());
    Result<Document> written = Document::openBytes(d.saveBytes().value());
    REQUIRE(written.has_value());
    CHECK_FALSE(
        written->savedSearch(problemAt(*written, 0), query.panexFolder).value().has_value());
  }
  REQUIRE(d.undo().has_value());
  CHECK(lines(d, query).empty());
}

// The words of a search left behind by the functions alone: the solves, the
// steps and the cache folders are what the test says they are.
TEST_CASE("unsaved changes: the words of a search saved under a name the problem had",
          "[app][changes]") {
  const Document d = fixture(On::Sliding);
  const Ids ids(d);
  const Id id = problemAt(d, 0);
  // the fixture's problem as a pause leaves it, twelve moves deep: so the
  // file has it
  Puzzle paused = d.puzzle();
  const Assembly start = paused.getProblem(0).getSavedSolution(0).getAssembly();
  {
    Problem& pr = paused.getProblem(0);
    pr.removeAllSolutions();
    pr.markSolving();
    pr.addPending(PendingAssembly{Assembly(start), false, 0, 0});
    pr.setSearchStats(1000, 12, 0);
  }
  const ChangeBase file = changeBaseOf(paused, ids.ids());
  const std::uint64_t fileName = file.problems.at(id).search.name;
  REQUIRE(fileName != 0);
  // the same under another name for its searches (as a shape moved in the
  // list gives it: here another uid)
  Puzzle renamed = paused;
  renamed.getProblem(0).renewUid();
  const std::uint64_t newName = searchNameOf(renamed, renamed.getProblem(0));
  REQUIRE(newName != fileName);

  // what is saved, by name
  SearchOnDisk search;
  search.found = true;
  search.folders = {"/cache/sliding/slide-1"};
  search.bytes = 412'000'000'000ULL;
  search.ends = {106, 104};
  search.bothEnds = true;
  std::map<std::uint64_t, SearchOnDisk> saved{{fileName, search}};
  std::map<Id, SearchesMade> made;
  ChangeContext context;
  context.searches = &made;
  context.onDisk = [&](Id, bool) -> std::optional<SearchOnDisk> {
    // (the test's puzzles are `paused` or `renamed`: asked by the latter)
    return SearchOnDisk{};
  };
  std::vector<std::uint64_t> asked;
  context.onDiskNamed = [&](std::uint64_t name) -> std::optional<SearchOnDisk> {
    asked.push_back(name);
    const auto it = saved.find(name);
    return it == saved.end() ? SearchOnDisk{} : it->second;
  };
  const auto toldOf = [&](const Puzzle& now, const ChangeBase& base) {
    const UnsavedChanges list = listWith(now, ids, base, context);
    std::vector<UnsavedChange> out = searchesIn(list, id);
    for (const UnsavedChange& e : out) {
      CHECK(e.text.size() <= kMaxChangeText);
    }
    return out;
  };
  const std::string lead = "search paused 210 moves deep (106 + 104), 412 GB in the cache folder; ";
  const std::string leftLead =
      "saved search 210 moves deep (106 + 104), 412 GB in the cache folder; ";

  SECTION("the saved file finds it, the document does not") {
    std::vector<UnsavedChange> told = toldOf(renamed, file);
    REQUIRE(told.size() == 1);
    CHECK(told[0].severity == ChangeSeverity::Lost);
    CHECK(told[0].text == lead + kFileAlone);
    CHECK(told[0].folders == search.folders);
    CHECK(told[0].bytes == search.bytes);
    CHECK(asked == std::vector<std::uint64_t>{fileName});
    // nothing under that name either: the solve is as the file has it, and
    // nothing is told (as before the change)
    saved.clear();
    CHECK(toldOf(renamed, file).empty());
    saved[fileName] = search;
    // the names the same: nothing is looked for
    asked.clear();
    CHECK(toldOf(paused, file).empty());
    CHECK(asked.empty());
    // no file holds the puzzle: none finds the search, which may be this
    // document's own all the same
    context.fileHeld = false;
    told = toldOf(renamed, file);
    REQUIRE(told.size() == 1);
    CHECK(told[0].text == lead + "the puzzle has changed since, so Continue begins it again");
    context.fileHeld = true;
    // nothing known of the cache folders: nothing said
    context.onDiskNamed = nullptr;
    CHECK(toldOf(renamed, file).empty());
  }

  SECTION("the solve gone from the document, the file's still paused") {
    // (the fixture as it is: solved)
    std::vector<UnsavedChange> told = toldOf(d.puzzle(), file);
    REQUIRE(told.size() == 1);
    CHECK(told[0].severity == ChangeSeverity::Lost);
    CHECK(told[0].text == leftLead + kFileAlone);
    // a saved state that tells no depth: the file's count
    saved[fileName].ends = {0, 0};
    told = toldOf(d.puzzle(), file);
    REQUIRE(told.size() == 1);
    CHECK(told[0].text == "saved search 12 moves deep, 412 GB in the cache folder; " + kFileAlone);
  }

  SECTION("the document's own, saved before a change") {
    // the file has the problem solved; the document paused it, then changed
    const ChangeBase solved = changeBaseOf(d.puzzle(), ids.ids());
    const std::uint64_t was = solved.problems.at(id).search.name;
    REQUIRE(was == fileName);
    const std::string fate = "the puzzle has changed since, so Continue begins it again";
    std::vector<UnsavedChange> told = toldOf(renamed, solved);
    REQUIRE(told.size() == 1);
    CHECK(told[0].severity == ChangeSeverity::Lost);
    CHECK(told[0].text == lead + fate);
    // what an undo or a redo of its solve would do
    made[id].undo = true;
    CHECK(toldOf(renamed, solved).at(0).text == lead + fate + " unless Undo brings it back");
    made[id].redo = true;
    // (too long with the ends: they go first)
    CHECK(toldOf(renamed, solved).at(0).text ==
          "search paused 210 moves deep, 412 GB in the cache folder; " + fate +
              " unless Undo or Redo brings it back");
    made[id].undo = false;
    CHECK(toldOf(renamed, solved).at(0).text == lead + fate + " unless Redo brings it back");
    // under a name of its own solves that the file never had
    made[id] = SearchesMade{{4711}, true, false};
    saved.clear();
    saved[4711] = search;
    told = toldOf(renamed, solved);
    REQUIRE(told.size() == 1);
    CHECK(told[0].text == lead + fate + " unless Undo brings it back");
    // nothing under any name: not saved
    saved.clear();
    told = toldOf(renamed, solved);
    REQUIRE(told.size() == 1);
    CHECK(told[0].text == "search paused 12 moves deep: not saved on disk, so Continue begins it "
                          "again");
    CHECK(told[0].folders.empty());
  }

  SECTION("left by a solve no longer in the document") {
    // the file has the problem solved, and so has the document again: the
    // search of a solve since undone, under the name the problem has
    const ChangeBase solved = changeBaseOf(d.puzzle(), ids.ids());
    const std::string fate = "no paused solve finds it, so nothing carries it on";
    made[id] = SearchesMade{{fileName}, false, true};
    UnsavedChanges list = listWith(d.puzzle(), ids, solved, context);
    REQUIRE(list.entries.size() == 1);
    CHECK(list.entries[0].kind == ChangeKind::Search);
    CHECK(list.entries[0].severity == ChangeSeverity::Lost);
    CHECK(list.entries[0].text == leftLead + fate + " unless Redo brings its solve back");
    made[id] = SearchesMade{{fileName}, true, false};
    CHECK(toldOf(d.puzzle(), solved).at(0).text ==
          leftLead + fate + " unless Undo brings its solve back");
    made[id] = SearchesMade{{fileName}, true, true};
    CHECK(toldOf(d.puzzle(), solved).at(0).text ==
          "saved search 210 moves deep, 412 GB in the cache folder; " + fate +
              " unless Undo or Redo brings its solve back");
    // no step brings it back: told, and no loss of the question's
    made[id] = SearchesMade{{fileName}, false, false};
    list = listWith(d.puzzle(), ids, solved, context);
    REQUIRE(list.entries.size() == 1);
    CHECK(list.entries[0].severity == ChangeSeverity::Edit);
    CHECK(list.entries[0].text == leftLead + fate);
    // The document's paused solve finds its own search: the one it names
    // is not looked for under that name, and another the document's solves
    // saved is told beside it.
    context.onDisk = [&](Id, bool) -> std::optional<SearchOnDisk> { return search; };
    made[id] = SearchesMade{{4711, fileName}, true, false};
    saved[4711] = search;
    saved[4711].folders = {"/cache/sliding/slide-2"};
    saved[4711].ends = {3, 2};
    saved[4711].bytes = 1500;
    asked.clear();
    Puzzle on = paused;
    on.getProblem(0).setSearchStats(900000, 210, 0);
    const std::vector<UnsavedChange> told = toldOf(on, file);
    // (what is lost stands first)
    REQUIRE(told.size() == 2);
    CHECK(told[0].text == "saved search 5 moves deep (3 + 2), 1.5 KB in the cache folder; " + fate +
                              " unless Undo brings its solve back");
    CHECK(told[0].severity == ChangeSeverity::Lost);
    CHECK(told[0].folders == saved[4711].folders);
    CHECK(told[1].text == lead + "the saved file carries it on from here");
    CHECK(told[1].severity == ChangeSeverity::Edit);
    CHECK(told[1].folders == search.folders);
    CHECK(asked == std::vector<std::uint64_t>{4711});
  }

  SECTION("numbers too long for the line never cut what becomes of the search") {
    saved[fileName].ends = {5000, 4999};
    saved[fileName].bytes = 1'200'000'000'000ULL;
    saved[fileName].offloaded = true;
    CHECK(toldOf(renamed, file).at(0).text ==
          "search paused 9,999 moves deep, 1.2 TB in the cache and offload folders; " + kFileAlone);
    saved[fileName].ends = {4000000000U, 4000000000U};
    saved[fileName].bytes = 0xFFFFFFFFFFFFFFFFULL;
    made[id] = SearchesMade{{fileName}, true, true};
    const ChangeBase solved = changeBaseOf(d.puzzle(), ids.ids());
    for (const std::vector<UnsavedChange>& told :
         {toldOf(renamed, file), toldOf(renamed, solved), toldOf(d.puzzle(), solved)}) {
      REQUIRE(told.size() == 1);
      INFO(told[0].text);
      CHECK((told[0].text.starts_with("search paused") ||
             told[0].text.starts_with("saved search")));
      CHECK((told[0].text.ends_with(kFileAlone) ||
             told[0].text.ends_with(" unless Undo or Redo brings it back") ||
             told[0].text.ends_with(" unless Undo or Redo brings its solve back")));
      CHECK(told[0].bytes == 0xFFFFFFFFFFFFFFFFULL);
    }
  }
}

// ---- the same again is no change (audit A, F4) ---------------------------------------

// Solutions are told by their ids, which a solve run again gives anew: where
// the file would write the same solutions, none is found or removed.
TEST_CASE("unsaved changes: the same solutions under other ids are the file's",
          "[app][changes]") {
  const Document d = fixture(On::ManySolutions);
  const Ids ids(d);
  const Id id = problemAt(d, 0);
  const ChangeBase base = changeBaseOf(d.puzzle(), ids.ids());
  REQUIRE(base.problems.at(id).results.content != 0);
  // a solution added as it is in the fixture: another id
  const auto copyOf = [](Problem& pr, const Solution& s) {
    if (s.getDisassembly() != nullptr) {
      pr.addSolution(Assembly(s.getAssembly()), Separation(*s.getDisassembly()),
                     s.getAssemblyNumber(), s.getSolutionNumber());
    } else if (s.getSeparationInfo() != nullptr) {
      pr.addSolution(Assembly(s.getAssembly()), SeparationInfo(*s.getSeparationInfo()),
                     s.getAssemblyNumber(), s.getSolutionNumber());
    } else {
      pr.addSolution(Assembly(s.getAssembly()), s.getAssemblyNumber());
    }
  };
  const auto takeAll = [](Problem& pr) {
    while (pr.getNumberOfSavedSolutions() > 0) {
      pr.removeSolution(0);
    }
  };
  // every solution taken out and put in again as it was (but one left out)
  const auto again = [&](Puzzle& p, unsigned int leaveOut) {
    Problem& pr = p.getProblem(0);
    const Problem& was = d.puzzle().getProblem(0);
    takeAll(pr);
    addSolutions(pr, [&] {
      for (unsigned int i = 0; i < was.getNumberOfSavedSolutions(); i++) {
        if (i != leaveOut) {
          copyOf(pr, was.getSavedSolution(i));
        }
      }
    });
  };
  Puzzle same = d.puzzle();
  again(same, 99);
  REQUIRE(same.getProblem(0).getNumberOfSavedSolutions() == 3);
  REQUIRE(same.getProblem(0).getSavedSolution(0).getId() !=
          d.puzzle().getProblem(0).getSavedSolution(0).getId());
  {
    const UnsavedChanges list = listOf(same, ids, base);
    INFO([&list] {
      std::string text;
      for (const std::string& l : lines(list)) {
        text += l + "\n";
      }
      return text;
    }());
    // exactly when the file would write the problem the same
    const bool sameText = io::problemText(same, same.getProblem(0), io::kProblemAll) ==
                          io::problemText(d.puzzle(), d.puzzle().getProblem(0), io::kProblemAll);
    CHECK(sameText);
    CHECK(list.entries.empty() == sameText);
  }
  // one of them left out: not the file's solutions, and told by the ids
  Puzzle fewer = d.puzzle();
  again(fewer, 1);
  {
    const UnsavedChanges list = listOf(fewer, ids, base);
    CHECK(hasLine(list, "Problem P1: 2 solutions found"));
    CHECK(hasLine(list, "Problem P1: 3 solutions removed (Save removes them from the file)"));
  }
  // the same in another order: told (the file would write another order)
  Puzzle turned = d.puzzle();
  {
    Problem& pr = turned.getProblem(0);
    const Problem& was = d.puzzle().getProblem(0);
    takeAll(pr);
    addSolutions(pr, [&] {
      for (unsigned int i = was.getNumberOfSavedSolutions(); i-- > 0;) {
        copyOf(pr, was.getSavedSolution(i));
      }
    });
  }
  CHECK_FALSE(listOf(turned, ids, base).entries.empty());
  // Without the text (a base of more solutions than are compared so): by
  // the ids, the same solutions read as found and removed.
  ChangeBase byIds = base;
  byIds.problems.at(id).results.content = 0;
  {
    const UnsavedChanges list = listOf(same, ids, byIds);
    CHECK(hasLine(list, "Problem P1: 3 solutions found"));
    CHECK(hasLine(list, "Problem P1: 3 solutions removed (Save removes them from the file)"));
  }
  // more solutions than the text is taken of: none in the base
  {
    Puzzle many = d.puzzle();
    Problem& pr = many.getProblem(0);
    const Assembly one = pr.getSavedSolution(0).getAssembly();
    addSolutions(pr, [&] {
      for (std::uint64_t i = 0; i < kMaxChangeContentSolutions; i++) {
        pr.addSolution(Assembly(one));
      }
    });
    CHECK(changeBaseOf(many, ids.ids()).problems.at(id).results.content == 0);
  }
}

// A shape, a color or a rod set removed and made again the same, at the
// same place: the file would be the same, and nothing is listed.
TEST_CASE("unsaved changes: a part removed and made again the same is no change",
          "[app][changes]") {
  const ScratchDir scratch("changes_same_again");
  SECTION("a shape") {
    Document d = fixture(On::Cube);
    // a spare shape of two cells at the end of the list, saved so
    const Id made = sl::test::piece(d, 2, 1, {{0, 0, 0}, {1, 0, 0}});
    saveAs(d, scratch);
    const std::string saved = d.saveBytes().value();
    REQUIRE(d.deleteShape(made).has_value());
    CHECK(lines(d) == Lines{"Shape S10: removed"});
    const Id again = sl::test::piece(d, 2, 1, {{0, 0, 0}, {1, 0, 0}});
    REQUIRE(again != made);
    // (its uid is another: what names it, not what it is)
    REQUIRE(sl::test::withoutUids(d.saveBytes().value()) == sl::test::withoutUids(saved));
    {
      const UnsavedChanges list = d.unsavedChanges();
      CHECK(list.entries.empty());
      CHECK(list.dirty);
      CHECK(list.sameAsSaved);
      // the document reopened from a rescue copy says the same
      CHECK(lines(sl::test::rescueOf(d)).empty());
    }
    // not the same: another cell, another name, another place
    REQUIRE(d.editCells(again, CellTool::Erase, 0, 0, {{1, 0, 0}}).has_value());
    CHECK(lines(d) == Lines{"Shape S10: added", "Shape S10: removed"});
    REQUIRE(d.undo().has_value());
    CHECK(lines(d).empty());
    REQUIRE(d.renameShape(again, "Spare").has_value());
    CHECK(lines(d) == Lines{"Shape “Spare”: added", "Shape S10: removed"});
    REQUIRE(d.undo().has_value());
    REQUIRE(d.moveShape(again, 8).has_value());
    CHECK_FALSE(lines(d).empty());
    CHECK(d.saveBytes().value() != saved);
    REQUIRE(d.undo().has_value());
    CHECK(lines(d).empty());
    // a piece of a problem: named by the problem as the file's shape was
    const Id p2 = problemAt(d, 1);
    REQUIRE(d.addPiece(p2, again).has_value());
    saveAs(d, scratch);
    const std::string withPiece = d.saveBytes().value();
    REQUIRE(d.deleteShape(again).has_value());
    CHECK_FALSE(lines(d).empty());
    const Id third = sl::test::piece(d, 2, 1, {{0, 0, 0}, {1, 0, 0}});
    REQUIRE(d.addPiece(p2, third).has_value());
    const std::string now = sl::test::withoutUids(d.saveBytes().value());
    CHECK(lines(d).empty() == (now == sl::test::withoutUids(withPiece)));
    CHECK(now == sl::test::withoutUids(withPiece));
  }
  SECTION("a color") {
    Document d = fixture(On::Cube);
    const Id made = d.addColor(Rgb{10, 20, 30}).value();
    saveAs(d, scratch);
    const std::string saved = d.saveBytes().value();
    REQUIRE(d.deleteColor(made).has_value());
    CHECK_FALSE(lines(d).empty());
    REQUIRE(d.addColor(Rgb{10, 20, 30}).has_value());
    REQUIRE(d.saveBytes().value() == saved);
    CHECK(lines(d).empty());
    CHECK(lines(sl::test::rescueOf(d)).empty());
    REQUIRE(d.undo().has_value());
    REQUIRE(d.addColor(Rgb{10, 20, 31}).has_value());
    const UnsavedChanges other = d.unsavedChanges();
    CHECK(hasLine(other, "Color C3: added"));
    CHECK(hasLine(other, "Color C3: removed"));
  }
  SECTION("a rod set") {
    Document d = fixture(On::Stacking);
    const Id made = StackingEdits(d).addRodSet().value();
    saveAs(d, scratch);
    const std::string saved = d.saveBytes().value();
    REQUIRE(StackingEdits(d).deleteRodSet(made).has_value());
    CHECK_FALSE(lines(d).empty());
    REQUIRE(StackingEdits(d).addRodSet().has_value());
    CHECK(lines(d).empty() == (d.saveBytes().value() == saved));
    CHECK(d.saveBytes().value() == saved);
  }
}

// ---- what the list costs -------------------------------------------------------------
//
// The budgets of docs/PLAN_FINISHED/CHANGES-SINCE-SAVE-PLAN.md ("Cost and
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
  Document d = Document::open(path).value();
  // (as a copy that stands for no file: the list of the file's own
  // document says that a save rewrites it, test_open_report.cpp)
  d.openedUntitled();
  const Ids ids(d);
  const double load = fastestMs(5, [&path] { REQUIRE(Document::open(path).has_value()); });
  const double base = fastestMs(5, [&d, &ids] {
    const ChangeBase b = changeBaseOf(d.puzzle(), ids.ids());
    REQUIRE(b.problems.size() == ids.problems.size());
  });
  const double list = fastestMs(5, [&d] {
    // (another limit each time: the answer is not the one kept)
    static unsigned int limit = 100;
    REQUIRE(d.unsavedChanges(sl::test::upTo(limit++)).entries.empty());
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
    REQUIRE(d.unsavedChanges(sl::test::upTo(limit++)).entries.empty());
  });
  // one cell of the last word changed
  REQUIRE(d.editCells(s, CellTool::Fixed, 0, 0, {{255, 255, 255}}).has_value());
  const double changed = fastestMs(5, [&d, &limit] {
    REQUIRE(d.unsavedChanges(sl::test::upTo(limit++)).entries.size() == 1);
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

// ---- the base a rescue copy carries --------------------------------------------------
//
// A rescue copy carries the base (Document::changeBaseText), so that the
// document reopened from it after a crash lists what the one that wrote it
// listed (Document::adoptChangeBase). The change audit makes the round trip
// after every command of its table (test_change_audit.cpp); these cases
// take the parts it does not reach: solutions found and sorted, games, a
// paused search, the origins, and the refusals.

namespace {

using sl::test::asRescued;
using sl::test::rescueOf;

// The document reopened from a rescue copy of `d` lists what `d` lists.
void listsAsRescued(const Document& d, const ChangeQuery& query = sl::test::upTo(kMaxChangeLimit)) {
  const Document r = rescueOf(d);
  const UnsavedChanges was = d.unsavedChanges(query);
  INFO("listed before the crash:\n  " << [&was] {
    std::string text;
    for (const std::string& l : lines(was)) {
      text += l + "\n  ";
    }
    return text;
  }());
  CHECK(r.unsavedChanges(query) == asRescued(was, d, r));
}

// The one entry of a document whose changes are not known.
void notKnown(const Document& d) {
  const UnsavedChanges list = d.unsavedChanges();
  CHECK(list.origin == ChangeOrigin::RescuedUnknown);
  REQUIRE(list.entries.size() == 1);
  CHECK(list.entries[0] == unknownChanges());
  CHECK(list.dirty);
  CHECK(d.changeBaseText().empty());
}

}  // namespace

TEST_CASE("unsaved changes: a rescue copy's base lists what the document listed",
          "[app][changes][parallel]") {
  const ScratchDir scratch("changes_rescue");
  Document d = fixture(On::Cube);
  saveAs(d, scratch);
  // edits, counted; a shape added, one removed; a color changed, notes
  REQUIRE(d.deleteShape(spare(d)).has_value());
  const Id added = d.createShape(std::array<unsigned int, 3>{2, 1, 1}).value();
  REQUIRE(d.editCells(added, CellTool::Fixed, 0, 0, {{0, 0, 0}}).has_value());
  REQUIRE(d.setShapeWeight(cage(d), 3).has_value());
  REQUIRE(d.renameShape(cage(d), "Frame").has_value());
  REQUIRE(d.editColor(colorAt(d, 1), Rgb{0, 200, 0}).has_value());
  REQUIRE(d.setNotes("before the crash").has_value());
  // a solve's solutions, on the problem the file has without any
  solve(d, 1);
  const UnsavedChanges was = d.unsavedChanges();
  {
    const Lines text = lines(was);
    INFO(text.size());
    CHECK(std::ranges::find(text, "Shape “Frame”: name and weight changed (2 edits)") !=
          text.end());
    CHECK(std::ranges::any_of(text, [](const std::string& l) {
      return l.starts_with("Problem P2: ") && l.find(" found") != std::string::npos;
    }));
    CHECK(std::ranges::find(text, "Shape S9: removed") != text.end());
  }
  const Document r = rescueOf(d);
  CHECK(r.unsavedChanges() == asRescued(was, d, r));
  CHECK(r.unsavedChanges().origin == ChangeOrigin::Rescued);
  // a copy of the copy, before and after more changes there
  listsAsRescued(r);
  Document again = rescueOf(r);
  REQUIRE(again.setNotes("after the crash").has_value());
  REQUIRE(again.renameShape(cage(again), "Frame!").has_value());
  {
    // (the name's edit counted on top of those carried)
    const UnsavedChange e = entryOf(again, ChangeKind::Shape);
    CHECK(e.subject == "Shape “Frame!”");
    CHECK(e.text == "name and weight changed (3 edits)");
  }
  listsAsRescued(again);
  // what was undone there lists as before
  REQUIRE(again.undo().has_value());
  CHECK(entryOf(again, ChangeKind::Shape).text == "name and weight changed (2 edits)");
  // saved: a file holds it
  saveAs(again, scratch);
  CHECK(again.unsavedChanges() == UnsavedChanges{});
}

TEST_CASE("unsaved changes: a rescue copy's base keeps the file's games", "[app][changes]") {
  const ScratchDir scratch("changes_rescue_games");
  Document d = fixture(On::Sliding);
  const Id p1 = problemAt(d, 0);
  const Id p2 = d.duplicateProblem(p1).value();
  REQUIRE(d.setPlayState(p1, PlayGame{"a game", 34, 34}).value());
  saveAs(d, scratch);
  // a game where the file has another, and one where it has none
  REQUIRE(d.setPlayState(p1, PlayGame{"a game and more", 40, 40}).value());
  REQUIRE(d.setPlayState(p2, PlayGame{"its game", 5, 3}).value());
  const Lines expected = {
      "Problem P1: game played by hand, 40 moves, not saved (the saved file has one of 34 moves)",
      "Problem P2: game played by hand, 5 moves (shown at move 3), not saved"};
  CHECK(lines(d) == expected);
  Document r = rescueOf(d);
  CHECK(lines(r) == expected);
  CHECK(r.unsavedChanges() == asRescued(d.unsavedChanges(), d, r));
  CHECK(entryOf(r, ChangeKind::Game).moves == 40);
  // the file's games are known again: the file's game back is saved
  REQUIRE(r.playStates().size() == 2);
  CHECK_FALSE(r.playStates()[0].saved);
  REQUIRE(r.setPlayState(r.problemIds()[0], PlayGame{"a game", 34, 30}).value());
  CHECK(r.playStates()[0].saved);
  CHECK(lines(r) == Lines{expected[1]});
  REQUIRE(r.setPlayState(r.problemIds()[1], std::nullopt).value());
  CHECK(r.unsavedChanges().entries.empty());
  CHECK_FALSE(r.playUnsaved());
  // the file's game set aside (Start Over)
  REQUIRE(d.setPlayState(p1, std::nullopt).value());
  REQUIRE(d.setPlayState(p2, std::nullopt).value());
  CHECK(lines(d) ==
        Lines{"Problem P1: saved game of 34 moves set aside (Save removes it from the file)"});
  listsAsRescued(d);
  // a problem removed that the file has a game of
  REQUIRE(d.setPlayState(p1, PlayGame{"a game", 34, 34}).value());
  REQUIRE(d.deleteProblem(p1).has_value());
  CHECK(entryOf(d, ChangeKind::ProblemRemoved).text ==
        "removed (the saved file has its 1 solution and its game of 34 moves)");
  listsAsRescued(d);
}

TEST_CASE("unsaved changes: a rescue copy's base keeps what carries a paused search on",
          "[app][changes][sliding][parallel]") {
  const ScratchDir scratch("changes_rescue_search");
  const ChangeQuery query = foldersIn(scratch.path());
  Document d = openFixture("sliding/slide_swapped_fifteen.xmpuzzle");
  saveAs(d, scratch);
  const Id p = problemAt(d, 0);
  // paused, its search in the cache, the file without a paused solve
  runToItsStop(d, p, slideTo(query, 6), false);
  REQUIRE(d.solveState(p) == SolveState::Paused);
  CHECK(searchOf(d, query, p).severity == ChangeSeverity::Lost);
  listsAsRescued(d, query);
  // saved paused, carried on and paused again: the file carries it on
  saveAs(d, scratch);
  runToItsStop(d, p, slideTo(query, 8), true);
  REQUIRE(d.solveState(p) == SolveState::Paused);
  {
    const UnsavedChange e = searchOf(d, query, p);
    CHECK(e.severity == ChangeSeverity::Edit);
    CHECK(e.text.ends_with("the saved file carries it on from here"));
  }
  listsAsRescued(d, query);
  const Document r = rescueOf(d);
  const UnsavedChange e = searchOf(r, query, problemAt(r, 0));
  CHECK(e.severity == ChangeSeverity::Edit);
  CHECK(e.folders == searchOf(d, query, p).folders);
}

TEST_CASE("unsaved changes: what the saved state of a rescue copy is", "[app][changes]") {
  SECTION("a new puzzle stays one no file holds") {
    Document d(GridKind::Bricks);
    (void)d.createShape().value();
    (void)d.createProblem().value();
    const Document r = rescueOf(d);
    CHECK(r.unsavedChanges().origin == ChangeOrigin::New);
    CHECK(lines(r) == Lines{"Shape S1: added", "Problem P1: added"});
    listsAsRescued(d);
  }
  SECTION("an import stays one") {
    Document d = Document::importBytes(ImportFormat::PuzzleSolver3D,
                                       "PIECE 2x1x2\nXX X\nRESULT 2x1x2\nXX XX\n")
                     .value();
    REQUIRE(d.setNotes("imported").has_value());
    const Document r = rescueOf(d);
    CHECK(r.unsavedChanges().origin == ChangeOrigin::Imported);
    CHECK(lines(r) == Lines{"Notes: changed"});
    listsAsRescued(d);
  }
  SECTION("a file's, undone back to it: as it was saved") {
    Document d = fixture(On::Tilted);
    REQUIRE(d.setNotes("x").has_value());
    REQUIRE(d.undo().has_value());
    const Document r = rescueOf(d);
    const UnsavedChanges list = r.unsavedChanges();
    CHECK(list.origin == ChangeOrigin::Rescued);
    CHECK(list.entries.empty());
    CHECK(list.dirty);
    CHECK(list.sameAsSaved);
  }
  SECTION("a copy whose changes are not known carries none") {
    Document d = fixture(On::Cube);
    d.markUnsaved();
    CHECK(d.changeBaseText().empty());
    Document r = Document::openBytes(d.saveBytes().value()).value();
    CHECK_FALSE(r.adoptChangeBase(d.changeBaseText()));
    notKnown(r);
  }
}

TEST_CASE("unsaved changes: a base that does not fit its copy is not taken", "[app][changes]") {
  Document d = fixture(On::Cube);
  REQUIRE(d.setNotes("changed").has_value());
  const std::string text = d.changeBaseText();
  REQUIRE_FALSE(text.empty());
  const std::string bytes = d.saveBytes().value();
  const auto refused = [&bytes](std::string_view base) {
    Document r = Document::openBytes(bytes).value();
    CHECK_FALSE(r.adoptChangeBase(base));
    notKnown(r);
  };
  // (the base itself is taken)
  {
    Document r = Document::openBytes(bytes).value();
    CHECK(r.adoptChangeBase(text));
    CHECK(lines(r) == Lines{"Notes: changed"});
  }
  SECTION("none") { refused(""); }
  SECTION("of a later version") {
    std::string later = text;
    const std::string head = "shapelogic-change-base " + std::to_string(kChangeBaseVersion) + " ";
    REQUIRE(later.starts_with(head));
    later.replace(0, head.size(),
                  "shapelogic-change-base " + std::to_string(kChangeBaseVersion + 1) + " ");
    refused(later);
  }
  SECTION("of a version before the oldest read") {
    std::string earlier = text;
    const std::string head = "shapelogic-change-base " + std::to_string(kChangeBaseVersion) + " ";
    REQUIRE(earlier.starts_with(head));
    earlier.replace(0, head.size(),
                    "shapelogic-change-base " +
                        std::to_string(kOldestChangeBaseVersion - 1) + " ");
    refused(earlier);
  }
  SECTION("cut short") {
    refused(text.substr(0, text.size() / 2));
    refused(text.substr(0, text.size() - 1));
    refused(text.substr(0, text.size() - 4));
  }
  SECTION("with more after its end") { refused(text + "0 "); }
  SECTION("not a base") { refused("a few words "); }
  SECTION("of another document") {
    Document other = fixture(On::ManySolutions);
    REQUIRE(other.setNotes("changed").has_value());
    refused(other.changeBaseText());
  }
  SECTION("of the same puzzle with a shape more") {
    Document more = Document::openBytes(bytes).value();
    (void)more.createShape().value();
    Document r = Document::openBytes(more.saveBytes().value()).value();
    CHECK_FALSE(r.adoptChangeBase(text));
    notKnown(r);
  }
  SECTION("of the same puzzle with other cells or other solutions") {
    Document cells = Document::openBytes(bytes).value();
    REQUIRE(cells.editCells(spare(cells), CellTool::Fixed, 0, 0, {{1, 1, 1}}).has_value());
    Document r = Document::openBytes(cells.saveBytes().value()).value();
    CHECK_FALSE(r.adoptChangeBase(text));
    Document solutions = Document::openBytes(bytes).value();
    REQUIRE(solutions.deleteSolutions(problemAt(solutions, 0), SolutionsToDelete::All).has_value());
    Document s = Document::openBytes(solutions.saveBytes().value()).value();
    CHECK_FALSE(s.adoptChangeBase(text));
    notKnown(s);
  }
}

TEST_CASE("unsaved changes: a rescue copy's new solutions wherever the list has them",
          "[app][changes]") {
  const Document d = fixture(On::Sliding);
  const Ids ids(d);
  Puzzle p = d.puzzle();
  Problem& pr = p.getProblem(0);
  const Solution first = pr.getSavedSolution(0);
  const std::uint64_t moves = first.getDisassemblyInfo()->sumMoves();
  const std::string fewest = std::to_string(moves) + (moves == 1 ? " move" : " moves");
  const auto addAt = [&pr, &first](unsigned int at) {
    pr.addSolution(Assembly(first.getAssembly()), Separation(*first.getDisassembly()), at);
  };
  // The copy of `p` reopened, and the base it carries: the list there.
  const auto rescued = [&p, &ids](const ChangeBase& base) {
    const std::string text = changeBaseText(base, ChangeCarried{}, p, ids.ids(), readerOf(p));
    REQUIRE_FALSE(text.empty());
    const Document copy = Document::openBytes(io::writePuzzle(p)).value();
    const Ids copyIds(copy);
    Id next = 1000000;
    const auto taken =
        changeBaseFromText(text, copy.puzzle(), copyIds.ids(), [&next] { return next++; });
    REQUIRE(taken.has_value());
    return std::pair(listOf(copy.puzzle(), copyIds, taken->first),
                     taken->first.problems.at(copyIds.problems[0]).results);
  };

  // the file has three; two found, first and between them
  addSolutions(pr, [&] {
    addAt(1);
    addAt(2);
  });
  const ChangeBase base = changeBaseOf(p, ids.ids());
  addSolutions(pr, [&] {
    addAt(0);
    addAt(2);
  });
  const Lines found = {"Problem P1: 2 solutions found (" + std::to_string(moves) + " and " +
                       std::to_string(moves) + " moves)"};
  CHECK(lines(listOf(p, ids, base)) == found);
  {
    const auto [list, results] = rescued(base);
    CHECK(lines(list) == found);
    CHECK(results.added.size() == 2);
    CHECK(results.unplaced == 0);
  }
  // one of the file's removed as well
  pr.removeSolution(1);
  const Lines removed = {found[0],
                         "Problem P1: 1 solution removed (Save removes it from the file)"};
  CHECK(lines(listOf(p, ids, base)) == removed);
  CHECK(lines(rescued(base).first) == removed);

  // More runs than a base writes: their count alone, without their moves.
  addSolutions(pr, [&] {
    while (pr.getNumberOfSavedSolutions() < kMaxChangeRanges + 1) {
      addAt(pr.getNumberOfSavedSolutions());
    }
  });
  const ChangeBase many = changeBaseOf(p, ids.ids());
  addSolutions(pr, [&] {
    for (unsigned int i = 0; i < kMaxChangeRanges + 1; i++) {
      addAt((2 * i) + 1);
    }
  });
  CHECK(lines(listOf(p, ids, many)) ==
        Lines{"Problem P1: 1,001 solutions found (fewest " + fewest + ")"});
  {
    const auto [list, results] = rescued(many);
    CHECK(lines(list) == Lines{"Problem P1: 1,001 solutions found"});
    CHECK(results.added.empty());
    CHECK(results.unplaced == kMaxChangeRanges + 1);
  }
}

TEST_CASE("unsaved changes: a base too long for a rescue copy is none", "[app][changes]") {
  const Document d = fixture(On::Cube);
  const Ids ids(d);
  ChangeBase base = changeBaseOf(d.puzzle(), ids.ids());
  CHECK_FALSE(changeBaseText(base, ChangeCarried{}, d.puzzle(), ids.ids(), readerOf(d.puzzle()))
                  .empty());
  base.shapes.begin()->second.name = std::string(kMaxChangeBaseBytes, 'x');
  CHECK(changeBaseText(base, ChangeCarried{}, d.puzzle(), ids.ids(), readerOf(d.puzzle()))
            .empty());
}

// ---- shape uids and the digests of the saved states (decision 0044, amended) ----------

namespace {

// The base of the document as it is now, by places, as a save takes it.
ChangeBase baseNow(const Document& d) {
  return changeBaseOf(d.puzzle(),
                      ChangeIds{d.shapeIds(), d.colorIds(), d.problemIds(), d.rodSetIds()});
}
std::uint64_t shapeDigest(const Document& d, unsigned int i) {
  return historyDigest(baseNow(d).shapes.at(shapeAt(d, i)));
}
std::uint64_t problemDigest(const Document& d, unsigned int i) {
  return historyDigest(baseNow(d).problems.at(problemAt(d, i)));
}
std::uint64_t uidOf(const Document& d, Id shape) {
  const auto at = std::ranges::find(d.shapeIds(), shape);
  REQUIRE(at != d.shapeIds().end());
  return d.puzzle().getShape(static_cast<unsigned int>(at - d.shapeIds().begin())).getUid();
}
using History = std::vector<std::uint64_t>;
// a digest as the file writes it
std::string hex16(std::uint64_t v) {
  std::string text(16, '0');
  for (std::size_t i = 16; i-- > 0; v >>= 4) {
    text[i] = "0123456789abcdef"[v & 15];
  }
  return text;
}

}  // namespace

TEST_CASE("saved states: a shape keeps its uid; a new shape and a copy get their own",
          "[app][changes][uid][merge]") {
  const ScratchDir scratch("history_uids");
  Document d = fixture(On::Cube);
  const Id first = shapeAt(d, 0);
  const std::uint64_t uid = uidOf(d, first);
  CHECK(uid != 0);
  // kept by edits, a move, their undo and a save
  REQUIRE(d.renameShape(first, "Renamed").has_value());
  REQUIRE(d.setShapeWeight(first, 4).has_value());
  REQUIRE(d.moveShape(first, 3).has_value());
  CHECK(uidOf(d, first) == uid);
  REQUIRE(d.undo().has_value());
  REQUIRE(d.undo().has_value());
  CHECK(uidOf(d, first) == uid);
  saveAs(d, scratch);
  CHECK(d.puzzle().getShape(0).getHistory().size() == 1);
  // a copy is a shape of its own: another uid, no saved states
  const Id copy = d.duplicateShape(first).value();
  CHECK(uidOf(d, copy) != uid);
  CHECK(uidOf(d, copy) != 0);
  CHECK(d.puzzle().getShape(d.puzzle().getNumberOfShapes() - 1).getHistory().empty());
  const Id made = d.createShape().value();
  std::set<std::uint64_t> uids;
  for (const Id id : d.shapeIds()) {
    uids.insert(uidOf(d, id));
  }
  CHECK(uids.size() == d.shapeIds().size());
  CHECK_FALSE(uids.contains(0));
  // the file keeps them all
  saveAs(d, scratch);
  Result<Document> again = Document::open(scratch.path() / "saved.xmpuzzle");
  REQUIRE(again.has_value());
  for (unsigned int i = 0; i < d.puzzle().getNumberOfShapes(); i++) {
    CHECK(again->puzzle().getShape(i).getUid() == d.puzzle().getShape(i).getUid());
    CHECK(again->puzzle().getShape(i).getHistory() == d.puzzle().getShape(i).getHistory());
  }
  CHECK(uidOf(d, made) != 0);
}

TEST_CASE("saved states: a save keeps the digest of each changed part's state before it",
          "[app][changes][merge]") {
  const ScratchDir scratch("history_saves");
  Document d = fixture(On::Cube);
  const Id shape = shapeAt(d, 0);
  const Id problem = problemAt(d, 0);
  const auto shapeHistory = [&d] { return d.puzzle().getShape(0).getHistory(); };
  const auto problemHistory = [&d] { return d.puzzle().getProblem(0).getHistory(); };

  // nothing changed: nothing kept
  saveAs(d, scratch);
  CHECK(shapeHistory().empty());
  CHECK(problemHistory().empty());

  // a shape renamed: its state as saved is kept, and nothing else's
  const std::uint64_t opened = shapeDigest(d, 0);
  REQUIRE(d.renameShape(shape, "Cage 2").has_value());
  saveAs(d, scratch);
  CHECK(shapeHistory() == History{opened});
  CHECK(problemHistory().empty());
  for (unsigned int i = 1; i < d.puzzle().getNumberOfShapes(); i++) {
    CHECK(d.puzzle().getShape(i).getHistory().empty());
  }
  // saved again unchanged: the same
  saveAs(d, scratch);
  CHECK(shapeHistory() == History{opened});

  // a problem renamed
  const std::uint64_t problemOpened = problemDigest(d, 0);
  REQUIRE(d.renameProblem(problem, "Renamed").has_value());
  saveAs(d, scratch);
  CHECK(problemHistory() == History{problemOpened});
  CHECK(shapeHistory() == History{opened});

  // a solve alone is no change of the definition (its results are not in
  // the digest)
  const std::uint64_t solvedBefore = problemDigest(d, 0);
  solve(d);
  saveAs(d, scratch);
  CHECK(problemDigest(d, 0) == solvedBefore);
  CHECK(problemHistory() == History{problemOpened});

  // ten more changed saves: the eight newest states, newest first
  History states{opened};
  for (int i = 0; i < 10; i++) {
    states.insert(states.begin(), shapeDigest(d, 0));
    REQUIRE(d.renameShape(shape, "Cage " + std::to_string(i + 3)).has_value());
    saveAs(d, scratch);
  }
  CHECK(shapeHistory() == History(states.begin(), states.begin() + io::kMaxHistory));

  // the file holds them; opened again and saved unchanged, the same
  Result<Document> again = Document::open(scratch.path() / "saved.xmpuzzle");
  REQUIRE(again.has_value());
  CHECK(again->puzzle().getShape(0).getHistory() == shapeHistory());
  CHECK(again->puzzle().getProblem(0).getHistory() == problemHistory());
  REQUIRE(again->save(scratch.path() / "again.xmpuzzle").has_value());
  CHECK(again->puzzle().getShape(0).getHistory() == shapeHistory());
}

TEST_CASE("saved states: an undo past a save keeps what the save wrote",
          "[app][changes][merge]") {
  const ScratchDir scratch("history_undo");
  Document d = fixture(On::Cube);
  const Id shape = shapeAt(d, 0);
  const std::uint64_t x = shapeDigest(d, 0);
  REQUIRE(d.renameShape(shape, "Y").has_value());
  saveAs(d, scratch);
  const std::uint64_t y = shapeDigest(d, 0);
  CHECK(d.puzzle().getShape(0).getHistory() == History{x});
  // the undo puts back the shape from before the save: its history is
  // still the one the save wrote, and a rescue copy writes that
  REQUIRE(d.undo().has_value());
  CHECK(d.puzzle().getShape(0).getHistory() == History{x});
  CHECK_THAT(d.saveBytes().value(), Catch::Matchers::ContainsSubstring(
                                        "was=\"" + hex16(x) + "\""));
  // back at the first state, saved: the state left is kept first
  saveAs(d, scratch);
  CHECK(shapeDigest(d, 0) == x);
  CHECK(d.puzzle().getShape(0).getHistory() == History{y, x});
  // and a redo past that save keeps it too
  REQUIRE(d.redo().has_value());
  CHECK(d.puzzle().getShape(0).getHistory() == History{y, x});
  saveAs(d, scratch);
  // (x, the state left, moves to the front: each state once)
  CHECK(d.puzzle().getShape(0).getHistory() == History{x, y});
}

TEST_CASE("saved states: a save that fails keeps nothing", "[app][changes][merge]") {
  const ScratchDir scratch("history_failed");
  Document d = fixture(On::Cube);
  REQUIRE(d.renameShape(shapeAt(d, 0), "Y").has_value());
  CHECK_FALSE(d.save(scratch.path() / "no such folder" / "saved.xmpuzzle").has_value());
  CHECK(d.puzzle().getShape(0).getHistory().empty());
  CHECK(d.dirty());
  // and the next save keeps the state as opened once
  const std::uint64_t y = shapeDigest(d, 0);
  saveAs(d, scratch);
  CHECK(d.puzzle().getShape(0).getHistory().size() == 1);
  CHECK(d.puzzle().getShape(0).getHistory().front() != y);
}
