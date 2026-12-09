// SPDX-License-Identifier: GPL-3.0-or-later
// The merge fixtures of tests/data/merge/ (README.md there): pairs of copies
// of one puzzle, each solved and edited apart, as two people would. Made by
// the engine and kept: this hidden case writes them again, and no suite runs
// it (`sl_tests "[.merge-fixtures]"`, from the repository's root). The
// command line's tests (tests/cli/test_cli.py) and the app's merge spec read
// them.
#include "app_test_helpers.h"
#include "change_fixtures.h"
#include "shapelogic/app/document.h"
#include "shapelogic/app/merge.h"
#include "shapelogic/app/sliding_edits.h"
#include "shapelogic/app/stacking_edits.h"
#include "shapelogic/grid/grid_type.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/solve/sliding_play.h"
#include "shapelogic/solve/solve_session.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <fstream>
#include <regex>
#include <span>
#include <string>
#include <utility>
#include <vector>

using namespace sl;
using namespace sl::app;
using namespace sl::test;

namespace {

const std::filesystem::path kFolder = "tests/data/merge";

Document reopen(const Document& d) {
  Result<Document> again = Document::openBytes(d.saveBytes().value());
  REQUIRE(again.has_value());
  return std::move(*again);
}

const Problem& problemOf(const Document& d, Id id) {
  return d.puzzle().getProblem(d.problemIndex(id).value());
}

void solve(Document& d, Id problem) {
  SolveOptions o;
  o.disassemble = true;
  o.threads = 1;
  const Result<void> started = d.solveStart(problem, o);
  INFO((started ? std::string() : started.error().message));
  REQUIRE(started.has_value());
  REQUIRE(d.solveWait(problem).has_value());
  (void)d.poll();
  REQUIRE(problemOf(d, problem).getSolveState() == ProblemState::Solved);
  REQUIRE(problemOf(d, problem).getNumberOfSavedSolutions() > 0);
}

void write(Document& d, const std::string& name) {
  std::filesystem::create_directories(kFolder);
  const Result<void> saved = d.save(kFolder / name);
  INFO((saved ? std::string() : saved.error().message));
  REQUIRE(saved.has_value());
}

// `text` with `with` in place of the first match of `what`, which it must
// have.
std::string replaced(const std::string& text, const std::string& what, const std::string& with) {
  const std::regex re(what);
  REQUIRE(std::regex_search(text, re));
  return std::regex_replace(text, re, with, std::regex_constants::format_first_only);
}

// A cube file as XML (plain, so the data in it this version does not read
// stays readable), with that data put in by `edit`.
void writeWithUnknown(const std::string& from, const std::string& name,
                      const std::function<std::string(std::string)>& edit) {
  Result<Document> d = Document::open(kFolder / from);
  REQUIRE(d.has_value());
  const std::string text = edit(io::writePuzzle(d->puzzle()));
  // (read as this version reads it: nothing of it lost or refused)
  Result<Document> again = Document::openBytes(text);
  INFO((again ? std::string() : again.error().message));
  REQUIRE(again.has_value());
  std::ofstream out(kFolder / name, std::ios::binary);
  out << text;
  REQUIRE(out.good());
}

std::string cellText(const std::array<int, 3>& c) {
  return "[" + std::to_string(c[0]) + "," + std::to_string(c[1]) + "," + std::to_string(c[2]) + "]";
}

// A game of `count` moves played on a sliding problem, as the Play tab
// keeps it (web/src/renderer/play/moves-file.ts): each move the first stop
// the first piece that can move reaches, checked by the engine's replay.
PlayGame slidingGame(const Document& d, Id problem, unsigned int count) {
  const Puzzle& puzzle = d.puzzle();
  const Problem& pr = problemOf(d, problem);
  const sliding::PlayStart start = sliding::playStart(puzzle, pr);
  REQUIRE(start.error.empty());
  std::vector<sliding::TrayCell> places;
  for (const sliding::PlayPiece& p : start.pieces) {
    places.push_back(p.at);
  }
  const sliding::PlayRules rules;
  std::vector<sliding::PlayMove> moves;
  while (moves.size() < count) {
    bool moved = false;
    for (unsigned int i = 0; i < places.size() && !moved; i++) {
      const Result<std::vector<sliding::PlayGroup>> reach =
          sliding::playReach(puzzle, pr, places, i, rules);
      REQUIRE(reach.has_value());
      if (reach->empty() || reach->front().stops.empty()) {
        continue;
      }
      const sliding::PlayGroup& group = reach->front();
      const sliding::SlideShift by = group.stops.front().by;
      moves.push_back({group.movers, by});
      for (const unsigned int m : group.movers) {
        for (unsigned int k = 0; k < 3; k++) {
          places[m][k] += by[k];
        }
      }
      moved = true;
    }
    REQUIRE(moved);
  }
  std::vector<sliding::TrayCell> from;
  for (const sliding::PlayPiece& p : start.pieces) {
    from.push_back(p.at);
  }
  const Result<sliding::PlayReplay> replay = sliding::playReplay(puzzle, pr, from, moves, rules);
  REQUIRE(replay.has_value());
  REQUIRE(replay->error.empty());

  // the board as the moves file keeps it: a character a cell
  const Voxel& board = pr.resultShape(puzzle);
  std::string cells;
  for (unsigned int z = 0; z < board.getZ(); z++) {
    for (unsigned int y = 0; y < board.getY(); y++) {
      for (unsigned int x = 0; x < board.getX(); x++) {
        const int state = board.getState(x, y, z);
        cells += state == Voxel::kEmpty ? '0' : state == Voxel::kVariable ? '2' : '1';
      }
    }
  }
  std::string text = "{\"format\":\"shapelogic-moves\",\"version\":1,\"puzzle\":\"slide\",\"problem\":\"" +
                     pr.getName() + "\",\"board\":{\"size\":" +
                     cellText({static_cast<int>(board.getX()), static_cast<int>(board.getY()),
                               static_cast<int>(board.getZ())}) +
                     ",\"cells\":\"" + cells +
                     "\"},\"rules\":{\"nestedSlides\":false,\"partialNested\":false,"
                     "\"verticalMoves\":false},\"pieces\":[";
  for (std::size_t i = 0; i < start.pieces.size(); i++) {
    const sliding::PlayPiece& p = start.pieces[i];
    text += std::string(i == 0 ? "" : ",") + "{\"cells\":[";
    for (std::size_t c = 0; c < p.cells.size(); c++) {
      text += std::string(c == 0 ? "" : ",") + cellText(p.cells[c]);
    }
    text += "],\"at\":" + cellText(p.at) + "}";
  }
  text += "],\"moves\":[";
  for (std::size_t i = 0; i < moves.size(); i++) {
    text += std::string(i == 0 ? "" : ",") + "{\"movers\":[";
    for (std::size_t m = 0; m < moves[i].movers.size(); m++) {
      text += std::string(m == 0 ? "" : ",") + std::to_string(moves[i].movers[m]);
    }
    text += "],\"by\":" + cellText(moves[i].by) + "}";
  }
  text += "]}\n";
  return PlayGame{text, count, count};
}

}  // namespace

TEST_CASE("merge fixtures: the pairs of tests/data/merge, written again", "[.merge-fixtures]") {
  // ---- cube: PelikanBurr with a second problem; here problem 1 solved,
  // there problem 2 solved, the cage renamed and a problem added
  {
    Document base = openFixture("PelikanBurr.xmpuzzle");
    // two copies of the problem without its results, under names of their own
    const Id original = base.problemIds()[0];
    const Id first = base.duplicateProblem(original).value();
    const Id second = base.duplicateProblem(original).value();
    REQUIRE(base.deleteProblem(original).has_value());
    REQUIRE(base.renameProblem(first, "Pelikan 1").has_value());
    REQUIRE(base.renameProblem(second, "Pelikan 2").has_value());
    REQUIRE(problemOf(base, first).getSolveState() == ProblemState::Unsolved);

    Document a = reopen(base);
    solve(a, a.problemIds()[0]);
    write(a, "cube_a.xmpuzzle");

    Document b = reopen(base);
    solve(b, b.problemIds()[1]);
    const Id cage = b.shapeIds()[1];
    REQUIRE(b.puzzle().getShape(1).getName() == "Cage");
    REQUIRE(b.renameShape(cage, "Box").has_value());
    const Id added = b.duplicateProblem(b.problemIds()[0]).value();
    REQUIRE(b.renameProblem(added, "Pelikan grouped").has_value());
    const unsigned int firstPart = b.puzzle().getProblem(0).getShapeIdOfPart(0);
    REQUIRE(b.setGroup(added, b.shapeIds()[firstPart], 1).has_value());
    write(b, "cube_b.xmpuzzle");
  }

  // ---- sliding: two boards, each copy solved on one of them, with a game
  // played on it
  {
    Document base(GridKind::Sliding);
    const Id first = SlidingEdits(base).addStartGoal({3, 2, 1}).value();
    const Id second = SlidingEdits(base).addStartGoal({2, 2, 1}).value();
    const Id p1 = base.createProblem().value();
    REQUIRE(base.setResult(p1, first).has_value());
    REQUIRE(base.renameProblem(p1, "Board 1").has_value());
    const Id p2 = base.createProblem().value();
    REQUIRE(base.setResult(p2, second).has_value());
    REQUIRE(base.renameProblem(p2, "Board 2").has_value());
    const Id unit = piece(base, 1, 1, {{0, 0, 0}});
    const Id domino = piece(base, 2, 1, {{0, 0, 0}, {1, 0, 0}});
    REQUIRE(base.renameShape(unit, "Unit").has_value());
    REQUIRE(base.renameShape(domino, "Domino").has_value());
    REQUIRE(SlidingEdits(base).placeStamp(first, unit, 0, 0, 0, false, p1).value());
    REQUIRE(SlidingEdits(base).placeStamp(first, domino, 1, 1, 0, false, p1).value());
    REQUIRE(SlidingEdits(base).placeStamp(first, unit, 2, 0, 0, true, p1).value());
    REQUIRE(SlidingEdits(base).placeStamp(second, unit, 0, 0, 0, false, p2).value());
    REQUIRE(SlidingEdits(base).placeStamp(second, unit, 1, 1, 0, true, p2).value());

    Document a = reopen(base);
    const Id a1 = a.problemIds()[0];
    solve(a, a1);
    REQUIRE(a.setPlayState(a1, slidingGame(a, a1, 2)).has_value());
    write(a, "slide_a.xmpuzzle");

    Document b = reopen(base);
    const Id b2 = b.problemIds()[1];
    solve(b, b2);
    REQUIRE(b.setPlayState(b2, slidingGame(b, b2, 3)).has_value());
    write(b, "slide_b.xmpuzzle");
  }

  // ---- stacking: the tower of three and the Panex swap; here the tower
  // solved, there a rod set and a problem on it added
  {
    const Document base = fixture(On::Stacking);
    Document a = reopen(base);
    solve(a, a.problemIds()[0]);
    write(a, "stack_a.xmpuzzle");

    Document b = reopen(base);
    const Id disc = b.shapeIds()[2];
    const Id rods = StackingEdits(b).addRodSet().value();
    REQUIRE(StackingEdits(b).renameRodSet(rods, "Two rods").has_value());
    const Id tower = b.createProblem().value();
    REQUIRE(b.renameProblem(tower, "One disc").has_value());
    REQUIRE(StackingEdits(b).setProblemRodSet(tower, rods).has_value());
    REQUIRE(StackingEdits(b).placeDisc(tower, disc, 0, false).has_value());
    REQUIRE(StackingEdits(b).placeDisc(tower, disc, 1, true).has_value());
    write(b, "stack_b.xmpuzzle");
  }

  // each pair as the list shows it
  for (const char* kind : {"cube", "slide", "stack"}) {
    Result<Document> a = Document::open(kFolder / (std::string(kind) + "_a.xmpuzzle"));
    Result<Document> b = Document::open(kFolder / (std::string(kind) + "_b.xmpuzzle"));
    REQUIRE(a.has_value());
    REQUIRE(b.has_value());
    const Result<MergePlan> plan = mergePlan(*a, *b, std::string(kind) + "_b.xmpuzzle");
    REQUIRE(plan.has_value());
    REQUIRE_FALSE(plan->refusal.has_value());
  }
}

TEST_CASE("merge fixtures: the pair with unrecognized data made from the cube pair",
          "[.merge-fixtures]") {
  // the cube pair with data this version does not read, as another program
  // or a newer version writes it; each file has some of its own, and both
  // the same element (after the case above, which writes the cube pair;
  // alone, from the cube pair as it is)
  {
    const std::string later =
        "<laterTool version=\"3\">\n <setting name=\"glow\">on</setting>\n</laterTool>\n";
    writeWithUnknown("cube_a.xmpuzzle", "unknown_a.xmpuzzle", [&](std::string text) {
      text = replaced(text, "<puzzle ", "<puzzle madeWith=\"Tool 3\" ");
      text = replaced(text, "<voxel ", "<voxel shine=\"matte\" ");
      text = replaced(text, "(<problem name=\"Pelikan 1\"[^>]*)>", "$1 rating=\"4\">");
      return replaced(text, "</puzzle>", later + "</puzzle>");
    });
    writeWithUnknown("cube_b.xmpuzzle", "unknown_b.xmpuzzle", [&](std::string text) {
      text = replaced(text, "(<voxel [^>]*name=\"Box\")", "$1 finish=\"gloss\"");
      text = replaced(text, "(<problem name=\"Pelikan 1\"[^>]*)>",
                      "$1 rating=\"5\">\n<hint text=\"corner first\"/>");
      text = replaced(text, "(<problem name=\"Pelikan grouped\"[^>]*)>",
                      "$1>\n<hint text=\"group 1 first\"/>");
      return replaced(text, "</puzzle>", later + "<printer model=\"Mk4\"/>\n</puzzle>");
    });
  }
  Result<Document> a = Document::open(kFolder / "unknown_a.xmpuzzle");
  Result<Document> b = Document::open(kFolder / "unknown_b.xmpuzzle");
  REQUIRE(a.has_value());
  REQUIRE(b.has_value());
  const Result<MergePlan> plan = mergePlan(*a, *b, "unknown_b.xmpuzzle");
  REQUIRE(plan.has_value());
  CHECK(plan->unrecognizedA.pieces == 4);
  CHECK(plan->unrecognizedB.pieces == 6);
}
