// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// The documents the change audit (test_change_audit.cpp) and the tests of
// the list of changes (test_unsaved_changes.cpp) work on: one of each kind
// of puzzle, each with all a command can touch.

#include "app_test_helpers.h"

#include "shapelogic/app/document.h"
#include "shapelogic/app/sliding_edits.h"
#include "shapelogic/grid/grid_type.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/solution.h"
#include "shapelogic/solve/solve_session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace sl::test {

enum class On : std::uint8_t { Cube, ManySolutions, Sliding, Stacking, Tilted };

// A list of at most `limit` entries, asked with no cache folders.
inline app::ChangeQuery upTo(unsigned int limit) {
  app::ChangeQuery query;
  query.limit = limit;
  return query;
}

inline app::Id piece(app::Document& d, unsigned int w, unsigned int h,
                    const std::vector<app::CellEdit>& cells) {
  const app::Id s = d.createShape(std::array<unsigned int, 3>{w, h, 1}).value();
  REQUIRE(d.editCells(s, app::CellTool::Fixed, 0, 0, cells).has_value());
  return s;
}

// The start of a PNG file of w by h pixels: as much as the document reads.
inline std::string pngHeader(unsigned int w, unsigned int h) {
  std::string b = "\x89PNG\r\n\x1a\n";
  b += std::string("\0\0\0\x0d", 4);
  b += "IHDR";
  for (const unsigned int v : {w, h}) {
    b += static_cast<char>((v >> 24) & 0xFF);
    b += static_cast<char>((v >> 16) & 0xFF);
    b += static_cast<char>((v >> 8) & 0xFF);
    b += static_cast<char>(v & 0xFF);
  }
  b += std::string("\x08\x02\0\0\0", 5);
  return b;
}

// A cube puzzle with all a command can touch: PelikanBurr (a result, a
// cage and six pieces; one problem with its solution taken apart), two
// colors, a ninth shape no problem uses with two cells of the first color,
// and a copy of the problem (no solutions) whose first piece is in group 1.
inline std::string cubeFixture() {
  app::Document d = openFixture("PelikanBurr.xmpuzzle");
  const app::Id c1 = d.addColor(Rgb{200, 0, 0}).value();
  (void)d.addColor(Rgb{0, 0, 200}).value();
  const app::Id extra = d.createShape(std::array<unsigned int, 3>{2, 2, 2}).value();
  REQUIRE(d.editCells(extra, app::CellTool::Fixed, c1, 0, {{0, 0, 0}, {1, 0, 0}}).has_value());
  const app::Id p2 = d.duplicateProblem(d.problemIds()[0]).value();
  const unsigned int first = d.puzzle().getProblem(0).getShapeIdOfPart(0);
  REQUIRE(d.setGroup(p2, d.shapeIds()[first], 1).has_value());
  REQUIRE(d.puzzle().getProblem(0).getNumberOfSavedSolutions() == 1);
  return d.saveBytes().value();
}

// A problem with three solutions: the first three of SolidSixPieceBurrs.
inline std::string manySolutionsFixture() {
  app::Document d = openFixture("SolidSixPieceBurrs.xmpuzzle");
  const app::Id third = d.puzzle().getProblem(0).getSavedSolution(2).getId();
  REQUIRE(d.deleteSolutions(d.problemIds()[0], app::SolutionsToDelete::After, third).has_value());
  REQUIRE(d.puzzle().getProblem(0).getNumberOfSavedSolutions() == 3);
  return d.saveBytes().value();
}

// A sliding puzzle built through the commands: a board of 3 by 2 with its
// problem, a unit piece that starts at (0,0) and ends at (2,0), a domino
// that starts at (1,1), a unit piece without a start, and a picture on the
// domino; solved (one solution).
inline std::string slidingFixture() {
  app::Document d(GridKind::Sliding);
  const app::Id tray = app::SlidingEdits(d).addStartGoal({3, 2, 1}).value();
  const app::Id p = d.createProblem().value();
  REQUIRE(d.setResult(p, tray).has_value());
  const app::Id unit = piece(d, 1, 1, {{0, 0, 0}});
  const app::Id domino = piece(d, 2, 1, {{0, 0, 0}, {1, 0, 0}});
  (void)piece(d, 1, 1, {{0, 0, 0}});
  REQUIRE(app::SlidingEdits(d).placeStamp(tray, unit, 0, 0, 0, false).value());
  REQUIRE(app::SlidingEdits(d).placeStamp(tray, domino, 1, 1, 0, false).value());
  REQUIRE(app::SlidingEdits(d).placeStamp(tray, unit, 2, 0, 0, true).value());
  app::Document::ImageChoice picture;
  picture.bytes = pngHeader(8, 4);
  picture.src = {0, 0, 8, 4};
  REQUIRE(d.setShapeImage(domino, picture).has_value());
  SolveOptions o;
  o.disassemble = true;
  o.threads = 1;
  REQUIRE(d.solveStart(p, o).has_value());
  REQUIRE(d.solveWait(p).has_value());
  (void)d.poll();
  REQUIRE(d.puzzle().getProblem(0).getNumberOfSavedSolutions() == 1);
  return d.saveBytes().value();
}

// Two stacking problems on two rod sets (a tower of three discs and a
// Panex swap of six).
inline std::string stackingFixture() {
  return openFixture("stacking/stack_two_boards.xmpuzzle").saveBytes().value();
}

// Triple Play: a tilted tray, its board, six pieces, two solved problems.
inline std::string tiltedFixture() {
  return openFixture("tilted/TriplePlay.xmpuzzle").saveBytes().value();
}

inline app::Document fixture(On on) {
  static const std::map<On, std::string> bytes = {{On::Cube, cubeFixture()},
                                                  {On::ManySolutions, manySolutionsFixture()},
                                                  {On::Sliding, slidingFixture()},
                                                  {On::Stacking, stackingFixture()},
                                                  {On::Tilted, tiltedFixture()}};
  Result<app::Document> d = app::Document::openBytes(bytes.at(on));
  REQUIRE(d.has_value());
  return std::move(*d);
}

// ---- a rescue copy reopened ------------------------------------------------------------

// The document a rescue copy of `d` reopens as: the copy's bytes opened, and
// the base the copy carries taken on (Document::adoptChangeBase).
inline app::Document rescueOf(const app::Document& d) {
  Result<app::Document> copy = app::Document::openBytes(d.saveBytes().value());
  REQUIRE(copy.has_value());
  REQUIRE(copy->adoptChangeBase(d.changeBaseText()));
  return std::move(*copy);
}

// The id of `to`'s part at the place `from`'s part `id` has (0 stays 0).
inline app::Id samePlace(app::Id id, const std::vector<app::Id>& from,
                         const std::vector<app::Id>& to) {
  if (id == 0) {
    return 0;
  }
  const auto it = std::ranges::find(from, id);
  REQUIRE(it != from.end());
  return to.at(static_cast<std::size_t>(it - from.begin()));
}

// `from`'s list as the document reopened from its rescue copy (`to`) should
// list it: each part by its id there, and what the saved state is (a file's
// is told as a rescue copy's; what no file holds stays so).
inline app::UnsavedChanges asRescued(app::UnsavedChanges list, const app::Document& from,
                                     const app::Document& to) {
  for (app::UnsavedChange& e : list.entries) {
    e.problem = samePlace(e.problem, from.problemIds(), to.problemIds());
    e.shape = samePlace(e.shape, from.shapeIds(), to.shapeIds());
    e.color = samePlace(e.color, from.colorIds(), to.colorIds());
  }
  if (list.origin == app::ChangeOrigin::Opened) {
    list.origin = app::ChangeOrigin::Rescued;
  }
  // (a copy reopened is unsaved until saved)
  list.dirty = true;
  list.sameAsSaved = list.origin != app::ChangeOrigin::Imported &&
                     list.origin != app::ChangeOrigin::Converted &&
                     list.origin != app::ChangeOrigin::ImportedPaused && list.entries.empty() &&
                     list.more == 0;
  return list;
}

}  // namespace sl::test
