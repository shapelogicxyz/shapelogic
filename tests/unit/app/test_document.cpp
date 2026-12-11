// SPDX-License-Identifier: GPL-3.0-or-later
// The document: every command with its undo / redo round trip (byte for
// byte through writePuzzle, the ids too), what each does (the original
// GUI's callbacks), ids that stay through reordering, groups, the undo
// depth, the dirty flag and the revision. New (the original had no tests
// for its GUI); the solving guards are in test_document_solving.cpp.
#include "../grid/grid_test_helpers.h"
#include "../model/model_test_helpers.h"
#include "app_test_helpers.h"
#include "../scratch_dir.h"

#include "shapelogic/app/document.h"
#include "shapelogic/base/int_cast.h"
#include "shapelogic/base/solve_state.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/io/gzip_file.h"
#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/model/assembly.h"
#include "shapelogic/model/disassembly.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/solution.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <regex>
#include <set>
#include <string>
#include <vector>

using namespace sl;
using namespace sl::app;
using test::openFixture;
using test::refused;
using test::roundTrip;
using sl::test::ScratchDir;

namespace {

Id firstShape(const Document& d) { return d.shapeIds().front(); }
Id firstProblem(const Document& d) { return d.problemIds().front(); }

const Problem& problem0(const Document& d) { return d.puzzle().getProblem(0); }

// SolidSixPieceBurrs with its first three solutions (change_fixtures.h's):
// 25 pieces of 0 to 6 copies each, the result the 26th shape.
Document firstThreeSolutions() {
  Document d = openFixture("SolidSixPieceBurrs.xmpuzzle");
  const Id third = problem0(d).getSavedSolution(2).getId();
  REQUIRE(d.deleteSolutions(firstProblem(d), SolutionsToDelete::After, third).has_value());
  REQUIRE(problem0(d).getNumberOfSavedSolutions() == 3);
  return d;
}

// The copies of shape `shape` that solution `i` of the first problem places.
unsigned int copiesPlaced(const Document& d, unsigned int i, unsigned int shape) {
  const Problem& pr = problem0(d);
  const Assembly& a = pr.getSavedSolution(i).getAssembly();
  unsigned int slot = 0;
  for (unsigned int part = 0; part < pr.getNumberOfParts(); part++) {
    const unsigned int max = pr.getPartMaximum(part);
    if (pr.getShapeIdOfPart(part) == shape) {
      unsigned int n = 0;
      for (unsigned int j = slot; j < slot + max; j++) {
        n += a.isPlaced(j) ? 1 : 0;
      }
      return n;
    }
    slot += max;
  }
  return 0;
}

std::vector<Id> solutionIds(const Document& d) {
  std::vector<Id> v;
  for (unsigned int i = 0; i < problem0(d).getNumberOfSavedSolutions(); i++) {
    v.push_back(problem0(d).getSavedSolution(i).getId());
  }
  return v;
}

}  // namespace

TEST_CASE("document: new, open, save, and the ids of what it holds", "[app][document]") {
  Document fresh(GridKind::Bricks);
  CHECK(fresh.puzzle().getNumberOfShapes() == 0);
  CHECK_FALSE(fresh.dirty());
  CHECK(fresh.revision() == 0);

  Document d = openFixture("PelikanBurr.xmpuzzle", test::formatSettings());
  CHECK(d.shapeIds().size() == d.puzzle().getNumberOfShapes());
  CHECK(d.problemIds().size() == d.puzzle().getNumberOfProblems());
  // (a BurrTools file: unsaved until a save rewrites it in ShapeLogic's
  // format, test_open_report.cpp)
  CHECK(d.dirty());
  CHECK_FALSE(d.canUndo());
  // ids are unique
  std::vector<Id> all = d.shapeIds();
  all.insert(all.end(), d.colorIds().begin(), d.colorIds().end());
  all.insert(all.end(), d.problemIds().begin(), d.problemIds().end());
  std::sort(all.begin(), all.end());
  CHECK(std::adjacent_find(all.begin(), all.end()) == all.end());
  CHECK(std::find(all.begin(), all.end(), Id{0}) == all.end());

  CHECK(d.shapeIndex(d.shapeIds()[2]).value() == 2);
  CHECK(d.shapeIndex(12345).error().code == Errc::NotFound);
  CHECK(Document::shapeLabel(0) == "S1");
  CHECK(Document::problemLabel(1) == "P2");
  CHECK(Document::colorLabel(2) == "C3");

  // solutions: ids from the file, unique, found back
  const Problem& pr = problem0(d);
  REQUIRE(pr.getNumberOfSavedSolutions() > 0);
  const Id sol = pr.getSavedSolution(0).getId();
  CHECK(sol != 0);
  CHECK(d.solutionIndex(firstProblem(d), sol).value() == 0);

  // a save, and the bytes read back give the same file
  const ScratchDir scratch("document");
  const std::filesystem::path tmp = scratch.path() / "test.xmpuzzle";
  REQUIRE(d.renameShape(firstShape(d), "renamed").has_value());
  CHECK(d.dirty());
  REQUIRE(d.save(tmp).has_value());
  CHECK_FALSE(d.dirty());
  Result<Document> back = Document::open(tmp);
  REQUIRE(back.has_value());
  CHECK(io::writePuzzle(back->puzzle()) == io::writePuzzle(d.puzzle()));
  Result<std::string> bytes = d.saveBytes();
  REQUIRE(bytes.has_value());
  Result<Document> again = Document::openBytes(*bytes);
  REQUIRE(again.has_value());
  CHECK(io::writePuzzle(again->puzzle()) == *bytes);
  // a rescue copy reopened: dirty until saved, and no undo step
  CHECK_FALSE(again->dirty());
  again->markUnsaved();
  CHECK(again->dirty());
  CHECK(again->history().undo.empty());
  REQUIRE(again->save(tmp).has_value());
  CHECK_FALSE(again->dirty());
  std::filesystem::remove(tmp);
}

// The Play tab's games (decision 0039, amended): held beside the document,
// written into every file it writes, never an edit.
TEST_CASE("document: a game set is unsaved, and no edit", "[app][document][play]") {
  Document d = openFixture("PelikanBurr.xmpuzzle");
  const Id p = firstProblem(d);
  CHECK(d.playStates().empty());
  CHECK_FALSE(d.playUnsaved());
  // a redo step to keep: the game must leave the document's history alone
  roundTrip(d, [p](Document& x) { return x.renameProblem(p, "renamed"); });
  REQUIRE(d.undo().has_value());
  REQUIRE(d.canRedo());
  const std::uint64_t rev = d.revision();
  const bool undo = d.canUndo();
  const bool dirty = d.dirty();
  CHECK(d.setPlayState(p, PlayGame{"a game", 34, 34}).value());
  CHECK(d.playUnsaved());
  CHECK(d.revision() == rev);
  CHECK(d.canUndo() == undo);
  CHECK(d.canRedo());
  CHECK(d.dirty() == dirty);
  REQUIRE(d.playStates().size() == 1);
  CHECK(d.playStates()[0].problem == p);
  CHECK(d.playStates()[0].game == PlayGame{"a game", 34, 34});
  CHECK_FALSE(d.playStates()[0].saved);
  // the same again changes nothing; the move shown alone changes the game
  CHECK_FALSE(d.setPlayState(p, PlayGame{"a game", 34, 34}).value());
  CHECK(d.setPlayState(p, PlayGame{"a game", 34, 20}).value());
  CHECK(d.revision() == rev);
  // back to the file's game (none): saved again
  CHECK(d.setPlayState(p, std::nullopt).value());
  CHECK_FALSE(d.setPlayState(p, std::nullopt).value());
  CHECK_FALSE(d.playUnsaved());
  CHECK(d.revision() == rev);
  CHECK(d.canRedo());
}

TEST_CASE("document: a save writes the live games and takes them as the file's",
          "[app][document][play]") {
  const ScratchDir scratch("play_save");
  Document d = openFixture("PelikanBurr.xmpuzzle");
  const Id p = firstProblem(d);
  REQUIRE(d.setPlayState(p, PlayGame{"a game", 34, 20}).has_value());
  // the bytes hold the live game; the problem's own <play> waits for a save
  const std::string bytes = d.saveBytes().value();
  CHECK(bytes.find("<play moves=\"34\" at=\"20\">a game</play>") != std::string::npos);
  CHECK(problem0(d).getPlayState().text.empty());
  CHECK(io::writePuzzle(d.puzzle()).find("<play") == std::string::npos);
  CHECK(d.playUnsaved());
  // a failed save changes nothing
  CHECK_FALSE(d.save(scratch.path() / "no such folder" / "x.xmpuzzle").has_value());
  CHECK(d.playUnsaved());
  CHECK(problem0(d).getPlayState().text.empty());
  const std::filesystem::path file = scratch.path() / "played.xmpuzzle";
  REQUIRE(d.save(file).has_value());
  CHECK_FALSE(d.playUnsaved());
  CHECK(d.playStates().at(0).saved);
  CHECK(problem0(d).getPlayState() == PlayGame{"a game", 34, 20});
  // another move shown: still the file's game; another move: not
  REQUIRE(d.setPlayState(p, PlayGame{"a game", 34, 3}).has_value());
  CHECK_FALSE(d.playUnsaved());
  CHECK(d.playStates().at(0).saved);
  REQUIRE(d.setPlayState(p, PlayGame{"a game and one", 35, 35}).has_value());
  CHECK(d.playUnsaved());
  // the file read back: its game is the live one and the file's, counts and all
  Document back = Document::open(file).value();
  REQUIRE(back.playStates().size() == 1);
  CHECK(back.playStates()[0].game == PlayGame{"a game", 34, 20});
  CHECK(back.playStates()[0].saved);
  CHECK_FALSE(back.playUnsaved());
  // set aside (Start Over): the file has one, the document none
  REQUIRE(back.setPlayState(back.problemIds()[0], std::nullopt).has_value());
  CHECK(back.playUnsaved());
  CHECK(back.saveBytes().value().find("<play") == std::string::npos);
}

TEST_CASE("document: edits, undo and redo leave the games as they are",
          "[app][document][play]") {
  Document d = openFixture("PelikanBurr.xmpuzzle");
  const Id p = firstProblem(d);
  REQUIRE(d.setPlayState(p, PlayGame{"a game", 2, 1}).has_value());
  roundTrip(d, [p](Document& x) { return x.renameProblem(p, "renamed"); });
  REQUIRE(d.undo().has_value());
  REQUIRE(d.redo().has_value());
  REQUIRE(d.playStates().size() == 1);
  CHECK(d.playStates()[0].game == PlayGame{"a game", 2, 1});
  // a problem removed: its game out of the lists and the files, back with an undo
  const Id q = d.duplicateProblem(p).value();
  REQUIRE(d.setPlayState(q, PlayGame{"its game", 1, 1}).has_value());
  REQUIRE(d.deleteProblem(q).has_value());
  CHECK(d.playStates().size() == 1);
  CHECK(d.saveBytes().value().find("its game") == std::string::npos);
  CHECK(d.setPlayState(q, PlayGame{"x", 1, 1}).error().code == Errc::NotFound);
  REQUIRE(d.undo().has_value());
  REQUIRE(d.playStates().size() == 2);
  CHECK(d.playStates()[1].problem == q);
  CHECK(d.playStates()[1].game == PlayGame{"its game", 1, 1});
  CHECK(d.saveBytes().value().find("its game") != std::string::npos);
}

TEST_CASE("document: a rescue copy reopened has every live game unsaved",
          "[app][document][play]") {
  Document d = openFixture("PelikanBurr.xmpuzzle");
  REQUIRE(d.setPlayState(firstProblem(d), PlayGame{"a game", 5, 4}).has_value());
  Document copy = Document::openBytes(d.saveBytes().value()).value();
  CHECK_FALSE(copy.playUnsaved());
  copy.markUnsaved();
  CHECK(copy.dirty());
  CHECK(copy.playUnsaved());
  REQUIRE(copy.playStates().size() == 1);
  CHECK(copy.playStates()[0].game == PlayGame{"a game", 5, 4});
  CHECK_FALSE(copy.playStates()[0].saved);
  // no live game: nothing of the games is unsaved
  REQUIRE(copy.setPlayState(copy.problemIds()[0], std::nullopt).has_value());
  CHECK_FALSE(copy.playUnsaved());
}

TEST_CASE("document: a game that cannot be kept is refused, nothing set",
          "[app][document][play]") {
  Document d = openFixture("PelikanBurr.xmpuzzle");
  const Id p = firstProblem(d);
  REQUIRE(d.setPlayState(p, PlayGame{"a game", 2, 2}).has_value());
  const auto refusedWith = [&d, p](PlayGame g) {
    return d.setPlayState(p, std::move(g)).error().code;
  };
  CHECK(refusedWith(PlayGame{"", 0, 0}) == Errc::InvalidArgument);
  CHECK(refusedWith(PlayGame{std::string("a\x01"), 1, 1}) == Errc::InvalidArgument);
  CHECK(refusedWith(PlayGame{std::string(Problem::kMaxPlayStateBytes + 1, 'x'), 1, 1}) ==
        Errc::InvalidArgument);
  CHECK(refusedWith(PlayGame{"g", 3, 4}) == Errc::InvalidArgument);
  CHECK(refusedWith(PlayGame{"g", -1, 0}) == Errc::InvalidArgument);
  CHECK(refusedWith(PlayGame{"g", -2, -2}) == Errc::InvalidArgument);
  CHECK(refusedWith(PlayGame{"g", Problem::kMaxPlayMoves + 1, 0}) == Errc::InvalidArgument);
  CHECK(d.setPlayState(12345, PlayGame{"g", 1, 1}).error().code == Errc::NotFound);
  REQUIRE(d.playStates().size() == 1);
  CHECK(d.playStates()[0].game == PlayGame{"a game", 2, 2});
  // tabs and line breaks are text; unknown counts go together
  CHECK(d.setPlayState(p, PlayGame{"a\tb\r\nc", -1, -1}).value());
}

// A file of v2.3 keeps a game as its text alone, `at` inside it; the page
// reads the counts from the text (saved-game.ts, playGameOf) and, once the
// game is Restored, sends the file's text with them. That is the file's
// game: the counts the file does not know match any (the plan's stage D).
TEST_CASE("document: a v2.3 file's game restored is the file's", "[app][document][play]") {
  const ScratchDir scratch("play_v23");
  const std::string text = R"({"format":"shapelogic-moves","moves":[1,2,3],"at":2})";
  std::string bytes;
  {
    Document made = openFixture("PelikanBurr.xmpuzzle", test::formatSettings());
    REQUIRE(made.setPlayState(firstProblem(made), PlayGame{text, 3, 2}).has_value());
    bytes = made.saveBytes().value();
  }
  // as v2.3 wrote it: no counts
  const std::string counts = R"( moves="3" at="2")";
  const std::size_t c = bytes.find(counts);
  REQUIRE(c != std::string::npos);
  bytes.erase(c, counts.size());
  const std::filesystem::path file = scratch.path() / "v23.xmpuzzle";
  REQUIRE(io::writeGzipFile(file, bytes).has_value());

  Document d = Document::open(file).value();
  const Id p = firstProblem(d);
  REQUIRE(d.playStates().size() == 1);
  CHECK(d.playStates()[0].game == PlayGame{text, -1, -1});
  CHECK_FALSE(d.playUnsaved());
  CHECK_FALSE(d.dirty());
  // Restore: the file's text, the counts read from it
  CHECK(d.setPlayState(p, PlayGame{text, 3, 2}).value());
  CHECK_FALSE(d.playUnsaved());
  CHECK(d.playStates()[0].saved);
  CHECK(d.unsavedChanges().entries.empty());
  // another move shown: still the file's game (the move shown alone is no change)
  CHECK(d.setPlayState(p, PlayGame{text, 3, 0}).value());
  CHECK_FALSE(d.playUnsaved());
  // a move played, then taken back: the game holds it (Redo), not the file's
  const std::string more = R"({"format":"shapelogic-moves","moves":[1,2,3,4]})";
  CHECK(d.setPlayState(p, PlayGame{more, 4, 4}).value());
  CHECK(d.playUnsaved());
  CHECK(d.setPlayState(p, PlayGame{more, 4, 3}).value());
  CHECK(d.playUnsaved());
  CHECK(d.unsavedChanges().entries.size() == 1);
  // the same moves in another text (the page's own export): another game,
  // since the engine never reads the text
  CHECK(d.setPlayState(p, PlayGame{R"({"moves":[1,2,3]})", 3, 3}).value());
  CHECK(d.playUnsaved());
  // Start Over: the file's game set aside
  CHECK(d.setPlayState(p, std::nullopt).value());
  CHECK(d.playUnsaved());
  CHECK(d.unsavedChanges().entries.size() == 1);
  // back to the file's
  CHECK(d.setPlayState(p, PlayGame{text, 3, 2}).value());
  CHECK_FALSE(d.playUnsaved());
  // a file that knows its counts holds them to the count of moves
  REQUIRE(d.save(file).has_value());
  CHECK_FALSE(d.playUnsaved());
  Document back = Document::open(file).value();
  CHECK(back.playStates().at(0).game == PlayGame{text, 3, 2});
  CHECK(back.setPlayState(back.problemIds()[0], PlayGame{text, 4, 2}).value());
  CHECK(back.playUnsaved());
  CHECK(back.setPlayState(back.problemIds()[0], PlayGame{text, 3, 1}).value());
  CHECK_FALSE(back.playUnsaved());
}

// An XML reader gives CR LF and a lone CR back as LF: a game kept with CR
// would differ from itself read back from its file (a save, a rescue copy
// reopened), and stand as unsaved.
TEST_CASE("document: a game's line breaks are kept as a file gives them back",
          "[app][document][play]") {
  const ScratchDir scratch("play_cr");
  Document d = openFixture("PelikanBurr.xmpuzzle");
  const Id p = firstProblem(d);
  CHECK(d.setPlayState(p, PlayGame{"a\r\nb\rc\r", 3, 2}).value());
  REQUIRE(d.playStates().size() == 1);
  CHECK(d.playStates()[0].game == PlayGame{"a\nb\nc\n", 3, 2});
  // the same game with LF: no change
  CHECK_FALSE(d.setPlayState(p, PlayGame{"a\nb\nc\n", 3, 2}).value());
  const std::filesystem::path file = scratch.path() / "cr.xmpuzzle";
  REQUIRE(d.save(file).has_value());
  CHECK_FALSE(d.playUnsaved());
  // sent again as the page has it: still the file's
  CHECK_FALSE(d.setPlayState(p, PlayGame{"a\r\nb\rc\r", 3, 2}).value());
  CHECK_FALSE(d.playUnsaved());
  // the file read back: the same game, the file's
  Document back = Document::open(file).value();
  REQUIRE(back.playStates().size() == 1);
  CHECK(back.playStates()[0].game == PlayGame{"a\nb\nc\n", 3, 2});
  CHECK(back.playStates()[0].saved);
  CHECK_FALSE(back.setPlayState(back.problemIds()[0], PlayGame{"a\r\nb\rc\r", 3, 2}).value());
  CHECK_FALSE(back.playUnsaved());
  // a rescue copy written after the save and reopened with its base: the
  // game is the saved file's, not listed
  const std::string base = d.changeBaseText();
  REQUIRE_FALSE(base.empty());
  Document copy = Document::openBytes(d.saveBytes().value()).value();
  REQUIRE(copy.adoptChangeBase(base));
  CHECK_FALSE(copy.playUnsaved());
  REQUIRE(copy.playStates().size() == 1);
  CHECK(copy.playStates()[0].saved);
  // a text of line breaks alone is a text
  CHECK(d.setPlayState(p, PlayGame{"\r", -1, -1}).value());
  CHECK(d.playStates()[0].game.text == "\n");
}

TEST_CASE("document: a grid conversion carries the live games, which no file has",
          "[app][document][play]") {
  Document d = openFixture("PelikanBurr.xmpuzzle");
  REQUIRE(d.setPlayState(firstProblem(d), PlayGame{"a game", 2, 2}).has_value());
  Result<Document> converted = d.convertGrid(GridKind::Rhombic);
  REQUIRE(converted.has_value());
  REQUIRE(converted->playStates().size() == 1);
  CHECK(converted->playStates()[0].problem == converted->problemIds()[0]);
  CHECK(converted->playStates()[0].game == PlayGame{"a game", 2, 2});
  CHECK_FALSE(converted->playStates()[0].saved);
  CHECK(converted->playUnsaved());
}

// Setting a game is allowed while a solve runs (decision 0039: Play is allowed
// then): the games are the document's map, never the problem the run
// holds; a save beside the run writes the live game, and the problem's own
// copy of it waits for the run's end.
TEST_CASE("document: games set while a sliding solve runs leave the run alone",
          "[app][document][play][parallel]") {
  const ScratchDir scratch("play_while_solving");
  Document d = openFixture("test_sliding_solver.xmpuzzle");
  const Id p = firstProblem(d);
  SolveOptions o;
  o.disassemble = true;
  o.threads = 2;
  o.sliding.workDir = (scratch.path() / "sliding").string();
  REQUIRE(d.solveStart(p, o).has_value());
  std::int64_t n = 0;
  do {
    n++;
    REQUIRE(d.setPlayState(p, PlayGame{"game " + std::to_string(n), n, n / 2}).value());
    CHECK(d.playUnsaved());
    CHECK(d.playStates().size() == 1);
    // a save goes on beside the run (the problem as its save copy has it),
    // with the game just set (the first few times: each asks the search to
    // save its level soon, a synced write, which slows it)
    if (n <= 3) {
      const Result<std::string> written = d.saveBytes();
      REQUIRE(written.has_value());
      CHECK(written->find(">game " + std::to_string(n) + "</play>") != std::string::npos);
    }
  } while (isActive(d.solveState(p)) || n < 100);
  REQUIRE(d.solveWait(p).has_value());
  (void)d.poll();
  // the run's answer as without the games: one solution of 81 moves
  const Problem& solved = problem0(d);
  REQUIRE(solved.getNumberOfSavedSolutions() == 1);
  CHECK(solved.getSavedSolution(0).getDisassembly()->getMoves() == 81);
  CHECK(solved.getPlayState().text.empty());
  const std::string bytes = d.saveBytes().value();
  CHECK(bytes.find(">game " + std::to_string(n) + "</play>") != std::string::npos);
}

TEST_CASE("document: notes", "[app][document]") {
  Document d = openFixture("PelikanBurr.xmpuzzle");
  roundTrip(d, [](Document& x) { return x.setNotes("a note"); });
  CHECK(d.puzzle().getComment() == "a note");
  CHECK((d.lastChange().what & kChangeNotes) != 0);
  // the same text again changes nothing
  const std::uint64_t rev = d.revision();
  REQUIRE(d.setNotes("a note").has_value());
  CHECK(d.revision() == rev);
}

TEST_CASE("document: shapes are made, copied, deleted, moved, named, weighed and colored",
          "[app][document]") {
  Document d = openFixture("PelikanBurr.xmpuzzle");
  const unsigned int n = d.puzzle().getNumberOfShapes();

  SECTION("create, of the grid's default size or a given one") {
    const Id a = roundTrip(d, [](Document& x) { return x.createShape(); }).value();
    CHECK(d.puzzle().getNumberOfShapes() == n + 1);
    CHECK(d.shapeIndex(a).value() == n);
    CHECK(d.puzzle().getShape(n).getX() == 4);
    const Id b = roundTrip(d, [](Document& x) {
                   return x.createShape(std::array<unsigned int, 3>{2, 3, 5});
                 }).value();
    CHECK(d.puzzle().getShape(n + 1).getZ() == 5);
    CHECK(a != b);
    refused(d, Errc::InvalidArgument,
            [](Document& x) { return x.createShape(std::array<unsigned int, 3>{0, 1, 1}); });
  }
  SECTION("duplicate: a copy at the end, name and all") {
    const Id s = d.shapeIds()[3];
    const Id c = roundTrip(d, [s](Document& x) { return x.duplicateShape(s); }).value();
    CHECK(d.puzzle().getShape(d.shapeIndex(c).value()) == d.puzzle().getShape(3));
    refused(d, Errc::NotFound, [](Document& x) { return x.duplicateShape(999999); });
  }
  SECTION("delete: the problems drop it") {
    const Id s = d.shapeIds()[2];
    const Id next = d.shapeIds()[3];
    roundTrip(d, [s](Document& x) { return x.deleteShape(s); });
    CHECK(d.puzzle().getNumberOfShapes() == n - 1);
    CHECK(d.shapeIndex(s).error().code == Errc::NotFound);
    CHECK(d.shapeIndex(next).value() == 2);
  }
  SECTION("move: the ids follow, the labels renumber, the problems follow") {
    const std::vector<Id> ids = d.shapeIds();
    const unsigned int result = problem0(d).getResultId();
    roundTrip(d, [&ids](Document& x) { return x.moveShape(ids[0], 3); });
    CHECK(d.shapeIds()[3] == ids[0]);
    CHECK(d.shapeIds()[0] == ids[1]);
    CHECK(d.shapeIndex(ids[0]).value() == 3);
    // the result followed its shape
    CHECK(d.shapeIds()[problem0(d).getResultId()] == ids[result]);
    refused(d, Errc::InvalidArgument, [&ids](Document& x) { return x.moveShape(ids[1], 99); });
  }
  SECTION("rename, weight, color") {
    const Id s = firstShape(d);
    roundTrip(d, [s](Document& x) { return x.renameShape(s, "cage"); });
    CHECK(d.puzzle().getShape(0).getName() == "cage");
    roundTrip(d, [s](Document& x) { return x.setShapeWeight(s, 5); });
    CHECK(d.puzzle().getShape(0).getWeight() == 5);
    roundTrip(d, [s](Document& x) { return x.setShapeColor(s, 0x336699U); });
    CHECK(d.puzzle().getShape(0).getShapeColor() == 0x336699);
    roundTrip(d, [s](Document& x) { return x.setShapeColor(s, std::nullopt); });
    CHECK(d.puzzle().getShape(0).getShapeColor() == -1);
    refused(d, Errc::InvalidArgument, [s](Document& x) { return x.setShapeColor(s, 0x1000000U); });
  }
}

// A problem's solutions are placements in its result: the result's shape
// deleted takes them along, as Clear result does. (Kept, they made
// analyseStart fail an assertion.)
TEST_CASE("document: the result's shape deleted takes the solutions along", "[app][document]") {
  Document d = firstThreeSolutions();
  const Id p = firstProblem(d);
  const Id result = d.shapeIds()[problem0(d).getResultId()];
  roundTrip(d, [result](Document& x) { return x.deleteShape(result); });
  CHECK_FALSE(problem0(d).resultValid());
  CHECK(problem0(d).getNumberOfSavedSolutions() == 0);
  CHECK(problem0(d).getSolveState() == ProblemState::Unsolved);
  CHECK((d.lastChange().what & kChangeSolutions) != 0);
  const Result<unsigned int> a = d.analyseStart(p, AnalyseOptions{});
  REQUIRE_FALSE(a.has_value());
  CHECK(a.error().code == Errc::InvalidArgument);
  CHECK(a.error().message == "a result shape must be defined");
}

// Only a file can still hold solutions without a result (the loader keeps a
// problem whose result is missing or past the shapes): what reads them
// refuses, none fails an assertion.
TEST_CASE("document: a file's solutions without a result are refused, not read",
          "[app][document]") {
  const std::string file = std::regex_replace(io::writePuzzle(firstThreeSolutions().puzzle()),
                                              std::regex("<result id=\"[0-9]+\"/>"), "");
  Document d = Document::openBytes(file).value();
  const Id p = firstProblem(d);
  REQUIRE_FALSE(problem0(d).resultValid());
  REQUIRE(problem0(d).getNumberOfSavedSolutions() == 3);
  const Id sol = problem0(d).getSavedSolution(0).getId();

  AnalyseOptions all;
  all.which = AnalyseWhich::All;
  CHECK_NOTHROW([&] {
    const Result<unsigned int> a = d.analyseStart(p, all);
    REQUIRE_FALSE(a.has_value());
    CHECK(a.error().code == Errc::InvalidArgument);
    CHECK(a.error().message == "a result shape must be defined");
  }());
  CHECK_FALSE(d.analysing(p));
  CHECK(d.history().undo.empty());
  // what places pieces in the result refuses; what reads only the pieces
  // (their moves apart, their meshes where they are, a fit's counts, an
  // export, shapes made of them) answers; none throws (a failed assertion
  // is thrown)
  const auto refuses = [](auto&& call) {
    bool refused = false;
    CHECK_NOTHROW(refused = !call().has_value());
    return refused;
  };
  CHECK(refuses([&] { return d.playback(p, sol); }));
  CHECK(refuses([&] { return d.exploreAssembly(p, SolverType::Classic, {}); }));
  CHECK(refuses([&] { return d.solveStart(p, SolveOptions{}); }));
  CHECK_FALSE(refuses([&] { return d.exploreMovements(p, sol, false); }));
  CHECK_FALSE(refuses([&] { return d.stlPieces(p, sol); }));
  CHECK_FALSE(refuses([&] { return d.fit(p); }));
  CHECK_FALSE(refuses([&] { return d.exportPuzzlecad(p, "probe"); }));
  CHECK_FALSE(refuses([&] { return d.saveBytes(); }));
  CHECK_NOTHROW((void)d.unsavedChanges());
  AssemblyImport one;
  one.solution = sol;
  CHECK_FALSE(refuses([&] { return d.assembliesToShapes(p, one); }));
}

TEST_CASE("document: cells are edited with the tools, mirror and span", "[app][document]") {
  Document d(GridKind::Bricks);
  const Id s = d.createShape(std::array<unsigned int, 3>{4, 4, 4}).value();
  const Id c = d.addColor(Rgb{200, 10, 10}).value();
  const auto& shape = [&d]() -> const Voxel& { return d.puzzle().getShape(0); };

  CHECK(roundTrip(d, [s](Document& x) {
          return x.editCells(s, CellTool::Fixed, 0, 0, {{1, 1, 1}, {2, 1, 1}});
        }).value() == 2);
  CHECK(shape().isFilled(1, 1, 1));
  CHECK(roundTrip(d, [s](Document& x) {
          return x.editCells(s, CellTool::Variable, 0, 0, {{2, 1, 1}});
        }).value() == 1);
  CHECK(shape().isVariable(2, 1, 1));
  // paint: color only, on cells that are not empty
  CHECK(roundTrip(d, [s, c](Document& x) {
          return x.editCells(s, CellTool::Paint, c, 0, {{1, 1, 1}, {0, 0, 0}});
        }).value() == 1);
  CHECK(shape().getColor(1, 1, 1) == 1);
  CHECK(shape().isEmpty(0, 0, 0));
  // erase: the cell and its color go
  CHECK(roundTrip(d, [s](Document& x) {
          return x.editCells(s, CellTool::Erase, 0, 0, {{1, 1, 1}});
        }).value() == 1);
  CHECK(shape().isEmpty(1, 1, 1));
  CHECK(shape().getColor(1, 1, 1) == 0);
  // nothing changed: no step
  const std::size_t steps = d.history().undo.size();
  CHECK(d.editCells(s, CellTool::Erase, 0, 0, {{0, 0, 0}, {9, 9, 9}}).value() == 0);
  CHECK(d.history().undo.size() == steps);

  // mirror in x: the cell and its mirror
  CHECK(roundTrip(d, [s](Document& x) {
          return x.editCells(s, CellTool::Fixed, 0, kMirrorX, {{0, 3, 0}});
        }).value() == 2);
  CHECK(shape().isFilled(0, 3, 0));
  CHECK(shape().isFilled(3, 3, 0));
  // span in z and y: the rows through the cell
  CHECK(roundTrip(d, [s](Document& x) {
          return x.editCells(s, CellTool::Fixed, 0, kSpanZ | kSpanY, {{2, 2, 2}});
        }).value() == 7);
  for (unsigned int i = 0; i < 4; i++) {
    CHECK(shape().isFilled(2, 2, i));
    CHECK(shape().isFilled(2, i, 2));
  }
  // a box (the selection fill), clamped to the space
  CHECK(roundTrip(d, [s](Document& x) {
          return x.editBox(s, CellTool::Variable, 0, 0, CellBox{3, 3, 3, 9, 9, 9});
        }).value() == 1);
  CHECK(shape().isVariable(3, 3, 3));
  refused(d, Errc::NotFound,
          [s](Document& x) { return x.editCells(s, CellTool::Paint, 4242, 0, {{1, 1, 1}}); });
}

TEST_CASE("document: an edited shape takes the solutions of its problems with it",
          "[app][document]") {
  // the original's changeShape: every problem using the shape loses them
  Document d = openFixture("PelikanBurr.xmpuzzle");
  const unsigned int piece = problem0(d).getShapeIdOfPart(0);
  const Voxel& v = d.puzzle().getShape(piece);
  // a cell that is filled, made variable
  CellEdit cell;
  for (unsigned int i = 0; i < v.getXYZ(); i++) {
    if (v.isFilled(i)) {
      unsigned int x = 0;
      unsigned int y = 0;
      unsigned int z = 0;
      REQUIRE(v.indexToXYZ(i, &x, &y, &z));
      cell = {static_cast<int>(x), static_cast<int>(y), static_cast<int>(z)};
      break;
    }
  }
  const Id s = d.shapeIds()[piece];
  roundTrip(d, [s, cell](Document& x) { return x.editCells(s, CellTool::Variable, 0, 0, {cell}); });
  CHECK(problem0(d).getNumberOfSavedSolutions() == 0);
  CHECK(problem0(d).getSolveState() == ProblemState::Unsolved);
  CHECK((d.lastChange().what & kChangeSolutions) != 0);
  // and undo gave them back (checked byte for byte by the round trip)
  REQUIRE(d.undo().has_value());
  CHECK(problem0(d).getNumberOfSavedSolutions() > 0);

  // a shape no problem uses: the solutions stay
  Document e = openFixture("PelikanBurr.xmpuzzle");
  const Id extra = e.createShape().value();
  REQUIRE(e.editCells(extra, CellTool::Fixed, 0, 0, {{0, 0, 0}}).has_value());
  CHECK(e.puzzle().getProblem(0).getNumberOfSavedSolutions() > 0);
}

// What an edit of a shape threw away is told with the change
// (ChangeSet::dropped), once the step is whole: the page's notice of it
// (and its Undo) reads it there
TEST_CASE("document: an edit of a shape tells which problems lost their solutions",
          "[app][document]") {
  Document d = openFixture("PelikanBurr.xmpuzzle");
  const unsigned int piece = problem0(d).getShapeIdOfPart(0);
  const Id s = d.shapeIds()[piece];
  const Id p = d.problemIds()[0];
  const std::uint64_t had = problem0(d).getNumberOfSavedSolutions();
  REQUIRE(had > 0);
  const Voxel& v = d.puzzle().getShape(piece);
  std::vector<CellEdit> filled;
  for (unsigned int i = 0; i < v.getXYZ() && filled.size() < 2; i++) {
    if (v.isFilled(i)) {
      unsigned int x = 0;
      unsigned int y = 0;
      unsigned int z = 0;
      REQUIRE(v.indexToXYZ(i, &x, &y, &z));
      filled.push_back({static_cast<int>(x), static_cast<int>(y), static_cast<int>(z)});
    }
  }
  REQUIRE(filled.size() == 2);
  const auto toldOnce = [&](const ChangeSet& c) {
    REQUIRE(c.dropped.size() == 1);
    CHECK(c.dropped[0].problem == p);
    CHECK(c.dropped[0].solutions == had);
    CHECK_FALSE(c.dropped[0].paused);
  };

  // one command: told with its change; undo and redo tell nothing
  REQUIRE(d.editCells(s, CellTool::Variable, 0, 0, {filled[0]}).has_value());
  toldOnce(d.lastChange());
  REQUIRE(d.undo().has_value());
  CHECK(d.lastChange().dropped.empty());
  CHECK(problem0(d).getNumberOfSavedSolutions() == had);
  REQUIRE(d.redo().has_value());
  CHECK(d.lastChange().dropped.empty());
  REQUIRE(d.undo().has_value());

  // a group (a stroke): the commands inside tell nothing, the end tells it
  // once, the problem once though both edits touched it
  REQUIRE(d.beginGroup("Draw").has_value());
  REQUIRE(d.editCells(s, CellTool::Variable, 0, 0, {filled[0]}).has_value());
  CHECK(d.lastChange().dropped.empty());
  REQUIRE(d.editCells(s, CellTool::Variable, 0, 0, {filled[1]}).has_value());
  CHECK(d.lastChange().dropped.empty());
  REQUIRE(d.endGroup().has_value());
  toldOnce(d.lastChange());
  // a later edit finds nothing left to drop
  REQUIRE(d.editCells(s, CellTool::Erase, 0, 0, {filled[0]}).has_value());
  CHECK(d.lastChange().dropped.empty());
  REQUIRE(d.undo().has_value());
  REQUIRE(d.undo().has_value());
  CHECK(problem0(d).getNumberOfSavedSolutions() == had);

  // a group that drops nothing tells nothing
  REQUIRE(d.beginGroup("Nothing").has_value());
  REQUIRE(d.endGroup().has_value());
  CHECK(d.lastChange().dropped.empty());

  // the shape deleted: its solutions go, told the same way
  REQUIRE(d.deleteShape(s).has_value());
  toldOnce(d.lastChange());
  REQUIRE(d.undo().has_value());
  CHECK(problem0(d).getNumberOfSavedSolutions() == had);

  // a shape no problem uses: nothing dropped
  const Id extra = d.createShape().value();
  REQUIRE(d.editCells(extra, CellTool::Fixed, 0, 0, {{0, 0, 0}}).has_value());
  CHECK(d.lastChange().dropped.empty());
  REQUIRE(d.deleteShape(extra).has_value());
  CHECK(d.lastChange().dropped.empty());
}

TEST_CASE("document: resize, one shape or all", "[app][document]") {
  Document d(GridKind::Bricks);
  const Id a = d.createShape(std::array<unsigned int, 3>{2, 2, 2}).value();
  const Id b = d.createShape(std::array<unsigned int, 3>{5, 1, 1}).value();
  roundTrip(d, [a](Document& x) { return x.resizeShape(a, 3, 2, 1, false); });
  CHECK(d.puzzle().getShape(0).getX() == 3);
  CHECK(d.puzzle().getShape(0).getZ() == 1);
  CHECK(d.puzzle().getShape(1).getX() == 5);
  // to all: the others grow by as much (never shrink); this one is set
  roundTrip(d, [a](Document& x) { return x.resizeShape(a, 4, 2, 1, true); });
  CHECK(d.puzzle().getShape(0).getX() == 4);
  CHECK(d.puzzle().getShape(1).getX() == 6);
  CHECK(d.puzzle().getShape(1).getY() == 1);
  (void)b;
  refused(d, Errc::InvalidArgument, [a](Document& x) { return x.resizeShape(a, 0, 1, 1, false); });

  // the rhombic grid sizes in blocks of 5
  Document r(GridKind::Rhombic);
  const Id s = r.createShape().value();
  REQUIRE(r.resizeShape(s, 2, 1, 1, false).has_value());
  CHECK(r.puzzle().getShape(0).getX() == 10);
}

TEST_CASE("document: every tool-tab task of every grid round-trips", "[app][document]") {
  for (const GridKind grid : test::kGeometryGrids) {
    INFO(toString(grid));
    // a small shape of three cells in the middle of a grid with room
    Document d(grid);
    // room for the nudges either side (the cut grids move a block of 5 or 6,
    // the cairo grid four cells, though its spaces come in any size)
    const unsigned int n =
        grid == GridKind::Cairo ? 24 : sizeUnit(grid) == 1 ? 8 : 6 * sizeUnit(grid);
    const Id s = d.createShape(std::array<unsigned int, 3>{n, n, n}).value();
    const Voxel& v = d.puzzle().getShape(0);
    // the three valid cells nearest the middle
    std::vector<CellEdit> cells;
    const int m = asInt(n) / 2;
    for (const auto& [x, y, z] : test::validCoordinates(v, asInt(n))) {
      cells.push_back({x, y, z});
    }
    std::sort(cells.begin(), cells.end(), [m](const CellEdit& a, const CellEdit& b) {
      const auto d2 = [m](const CellEdit& c) {
        return (c.x - m) * (c.x - m) + (c.y - m) * (c.y - m) + (c.z - m) * (c.z - m);
      };
      return d2(a) < d2(b);
    });
    cells.resize(3);
    REQUIRE(d.editCells(s, CellTool::Fixed, 0, 0, cells).value() == 3);
    const std::string base = io::writePuzzle(d.puzzle());

    for (const ShapeTaskInfo& t : taskSet(grid)) {
      INFO(t.label);
      const Result<TaskOutcome> o = d.shapeTask(s, t.task, false);
      REQUIRE(o.has_value());
      if (!o->changed) {
        // e.g. fill holes without holes
        CHECK(io::writePuzzle(d.puzzle()) == base);
        continue;
      }
      const std::string after = io::writePuzzle(d.puzzle());
      CHECK(after != base);
      REQUIRE(d.undo().has_value());
      CHECK(io::writePuzzle(d.puzzle()) == base);
      REQUIRE(d.redo().has_value());
      CHECK(io::writePuzzle(d.puzzle()) == after);
      REQUIRE(d.undo().has_value());
    }
  }
}

TEST_CASE("document: a task's preview is the mesh the task makes, and changes nothing",
          "[app][document]") {
  Document d(GridKind::Bricks);
  const Id s = d.createShape(std::array<unsigned int, 3>{2, 3, 4}).value();
  REQUIRE(d.editCells(s, CellTool::Fixed, 0, 0, {{1, 0, 0}, {0, 1, 0}}).has_value());
  for (const ShapeTask t : {ShapeTask::Nudge0, ShapeTask::Rotate6, ShapeTask::Flip12}) {
    const std::string base = io::writePuzzle(d.puzzle());
    const Result<mesh::DrawMesh> got = d.shapeTaskPreview(s, t);
    if (!got) {
      // a nudge out of the grid: the task refuses the same
      CHECK(d.shapeTask(s, t, false).error().code == got.error().code);
      continue;
    }
    CHECK(io::writePuzzle(d.puzzle()) == base);
    REQUIRE(d.shapeTask(s, t, false).has_value());
    CHECK(got->positions == d.shapeMesh(s, mesh::MeshStyle::Drawing).value().positions);
    REQUIRE(d.undo().has_value());
  }
  CHECK(d.shapeTaskPreview(s, ShapeTask::Nudge27).error().code == Errc::Unsupported);
  CHECK(d.shapeTaskPreview(4242, ShapeTask::Nudge0).error().code == Errc::NotFound);
}

TEST_CASE("document: a nudge out of the grid is refused, a task the grid lacks too",
          "[app][document]") {
  Document d(GridKind::Bricks);
  const Id s = d.createShape(std::array<unsigned int, 3>{2, 2, 2}).value();
  REQUIRE(d.editCells(s, CellTool::Fixed, 0, 0, {{1, 0, 0}}).has_value());
  roundTrip(d, [s](Document& x) { return x.shapeTask(s, ShapeTask::Nudge1, false); });
  CHECK(d.puzzle().getShape(0).isFilled(0, 0, 0));
  refused(d, Errc::InvalidArgument,
          [s](Document& x) { return x.shapeTask(s, ShapeTask::Nudge1, false); });
  refused(d, Errc::Unsupported,
          [s](Document& x) { return x.shapeTask(s, ShapeTask::Nudge27, false); });

  // to all: the grid tasks only
  const Id t = d.createShape(std::array<unsigned int, 3>{3, 3, 3}).value();
  REQUIRE(d.editCells(t, CellTool::Fixed, 0, 0, {{2, 2, 2}}).has_value());
  roundTrip(d, [s](Document& x) { return x.shapeTask(s, ShapeTask::Prune, true); });
  CHECK(d.puzzle().getShape(1).getX() == 1);
  // a flip "to all" flips only the shape asked for
  REQUIRE(d.editCells(t, CellTool::Fixed, 0, 0, {{0, 0, 0}}).has_value());
  const std::unique_ptr<Voxel> before = d.puzzle().getShape(1).clone();
  REQUIRE(d.shapeTask(s, ShapeTask::Flip12, true).has_value());
  CHECK(d.puzzle().getShape(1) == *before);
}

TEST_CASE("document: minimize scales all shapes down together", "[app][document]") {
  Document d(GridKind::Bricks);
  const Id s = d.createShape(std::array<unsigned int, 3>{1, 1, 1}).value();
  REQUIRE(d.editCells(s, CellTool::Fixed, 0, 0, {{0, 0, 0}}).has_value());
  REQUIRE(d.shapeTask(s, ShapeTask::Triple, false).has_value());
  CHECK(d.puzzle().getShape(0).countState(Voxel::kFilled) == 27);
  const auto o = roundTrip(d, [s](Document& x) { return x.shapeTask(s, ShapeTask::Minimize, false); });
  CHECK(o->changed);
  CHECK(d.puzzle().getShape(0).countState(Voxel::kFilled) == 1);
}

TEST_CASE("document: colors", "[app][document]") {
  Document d = openFixture("PelikanBurr.xmpuzzle");
  const Id a = roundTrip(d, [](Document& x) { return x.addColor(Rgb{1, 2, 3}); }).value();
  // every problem allows the new color on itself
  CHECK(problem0(d).placementAllowed(d.puzzle(), 1, 1));
  const Id b = d.addColor(Rgb{4, 5, 6}).value();
  roundTrip(d, [b](Document& x) { return x.editColor(b, Rgb{7, 8, 9}); });
  CHECK(d.puzzle().getColor(1) == Rgb{7, 8, 9});

  // a shape colored with the first color
  const Id s = firstShape(d);
  REQUIRE(d.editCells(s, CellTool::Paint, a, kSpanX | kSpanY | kSpanZ, {{0, 0, 0}}).has_value());
  const Id other = d.createShape().value();
  REQUIRE(d.editCells(other, CellTool::Fixed, b, 0, {{0, 0, 0}}).has_value());
  roundTrip(d, [a](Document& x) { return x.deleteColor(a); });
  CHECK(d.puzzle().colorNumber() == 1);
  CHECK(d.colorIds() == std::vector<Id>{b});
  // the cells of the deleted color are neutral, the higher color moved down
  const Voxel& o = d.puzzle().getShape(d.shapeIndex(other).value());
  CHECK(o.getColor(0, 0, 0) == 1);

  Document full(GridKind::Bricks);
  for (unsigned int i = 0; i < Puzzle::kMaxColors; i++) {
    REQUIRE(full.addColor(Rgb{}).has_value());
  }
  refused(full, Errc::InvalidArgument, [](Document& x) { return x.addColor(Rgb{}); });
}

TEST_CASE("document: problems are made, copied, deleted, moved and named", "[app][document]") {
  Document d = openFixture("PelikanBurr.xmpuzzle");
  REQUIRE(d.addColor(Rgb{1, 1, 1}).has_value());
  const Id p0 = firstProblem(d);
  const Id p1 = roundTrip(d, [](Document& x) { return x.createProblem(); }).value();
  CHECK(d.puzzle().getNumberOfProblems() == 2);
  // a new problem allows each color on itself
  CHECK(d.puzzle().getProblem(1).placementAllowed(d.puzzle(), 1, 1));
  const Id p2 = roundTrip(d, [p0](Document& x) { return x.duplicateProblem(p0); }).value();
  const Problem& copy = d.puzzle().getProblem(2);
  CHECK(copy.getParts() == problem0(d).getParts());
  CHECK(copy.getNumberOfSavedSolutions() == 0);
  CHECK(copy.getName().empty());
  roundTrip(d, [p2](Document& x) { return x.moveProblem(p2, 0); });
  CHECK(d.problemIds() == std::vector<Id>{p2, p0, p1});
  roundTrip(d, [p1](Document& x) { return x.renameProblem(p1, "second"); });
  CHECK(d.puzzle().getProblem(2).getName() == "second");
  roundTrip(d, [p0](Document& x) { return x.deleteProblem(p0); });
  CHECK(d.problemIds() == std::vector<Id>{p2, p1});
}

// Decision 0044: each problem's uid is its own, and stays with it through
// moves, renames, deletes and their undo, whatever its place in the list.
TEST_CASE("document: a problem's uid stays with it", "[app][document][uid]") {
  Document d = openFixture("PelikanBurr.xmpuzzle");
  const Id p0 = firstProblem(d);
  const Id p1 = d.duplicateProblem(p0).value();
  const Id p2 = d.createProblem().value();
  const auto uid = [&d](Id p) { return d.puzzle().getProblem(d.problemIndex(p).value()).getUid(); };
  const std::uint64_t u0 = uid(p0);
  const std::uint64_t u1 = uid(p1);
  const std::uint64_t u2 = uid(p2);
  CHECK(std::set<std::uint64_t>{u0, u1, u2}.size() == 3);
  CHECK_FALSE(std::set<std::uint64_t>{u0, u1, u2}.contains(0));

  REQUIRE(d.moveProblem(p0, 2).has_value());
  REQUIRE(d.renameProblem(p0, "moved").has_value());
  CHECK(uid(p0) == u0);
  CHECK(uid(p1) == u1);
  REQUIRE(d.deleteProblem(p1).has_value());
  REQUIRE(d.undo().has_value());
  CHECK(uid(p1) == u1);
  REQUIRE(d.undo().has_value());
  REQUIRE(d.undo().has_value());
  CHECK(d.problemIds() == std::vector<Id>{p0, p1, p2});
  CHECK(uid(p0) == u0);
  CHECK(uid(p2) == u2);
}

TEST_CASE("document: the pieces of a problem", "[app][document]") {
  Document d = openFixture("PelikanBurr.xmpuzzle");
  const Id p = firstProblem(d);
  const Problem& pr = problem0(d);
  const unsigned int resultIdx = pr.getResultId();
  const unsigned int pieceIdx = pr.getShapeIdOfPart(0);
  const Id piece = d.shapeIds()[pieceIdx];
  const Id spare = d.createShape().value();
  const unsigned int spareIdx = d.shapeIndex(spare).value();

  SECTION("one more, one fewer, a count range") {
    roundTrip(d, [p, spare](Document& x) { return x.addPiece(p, spare); });
    CHECK(problem0(d).getShapeMinimum(spareIdx) == 1);
    CHECK(problem0(d).getShapeMaximum(spareIdx) == 1);
    roundTrip(d, [p, spare](Document& x) { return x.setPieceCount(p, spare, 0, 3); });
    CHECK(problem0(d).getShapeMaximum(spareIdx) == 3);
    roundTrip(d, [p, spare](Document& x) { return x.removePiece(p, spare); });
    CHECK(problem0(d).getShapeMaximum(spareIdx) == 2);
    refused(d, Errc::InvalidArgument, [p, spare](Document& x) { return x.setPieceCount(p, spare, 3, 1); });
    // the result cannot be a piece
    const Id result = d.shapeIds()[resultIdx];
    refused(d, Errc::InvalidArgument, [p, result](Document& x) { return x.setPieceCount(p, result, 1, 1); });
  }
  SECTION("a part holds at most 65535 pieces: one more is refused, never wrapped to 0") {
    roundTrip(d, [p, spare](Document& x) { return x.setPieceCount(p, spare, 0, kMaxPartCount); });
    CHECK(problem0(d).getShapeMaximum(spareIdx) == kMaxPartCount);
    refused(d, Errc::InvalidArgument, [p](Document& x) { return x.addOneOfEach(p); });
    CHECK(d.addOneOfEach(p).error().message == kPartFullText);
    refused(d, Errc::InvalidArgument, [p, spare](Document& x) { return x.addPiece(p, spare); });
    refused(d, Errc::InvalidArgument,
            [p, spare](Document& x) { return x.setPieceCount(p, spare, 0, kMaxPartCount + 1); });
    CHECK(problem0(d).getShapeMaximum(spareIdx) == kMaxPartCount);
  }
  SECTION("the result: a piece made the result stops being one") {
    roundTrip(d, [p, piece](Document& x) { return x.setResult(p, piece); });
    CHECK(problem0(d).getResultId() == pieceIdx);
    CHECK(problem0(d).getShapeMaximum(pieceIdx) == 0);
  }
  SECTION("the result cleared: none, its solutions gone; again changes nothing") {
    roundTrip(d, [p](Document& x) { return x.clearResult(p); });
    CHECK_FALSE(problem0(d).resultValid());
    CHECK(problem0(d).getNumberOfSavedSolutions() == 0);
    const auto before = d.revision();
    REQUIRE(d.clearResult(p).has_value());
    CHECK(d.revision() == before);
  }
  SECTION("bulk: one range for all, one of each, none") {
    roundTrip(d, [p](Document& x) { return x.setRangeAll(p, 2, 1); });
    for (unsigned int i = 0; i < problem0(d).getNumberOfParts(); i++) {
      CHECK(problem0(d).getPartMinimum(i) == 2);
      CHECK(problem0(d).getPartMaximum(i) == 2);
    }
    CHECK(problem0(d).getNumberOfSavedSolutions() == 0);
    roundTrip(d, [p](Document& x) { return x.addOneOfEach(p); });
    CHECK(problem0(d).getShapeMaximum(spareIdx) == 1);
    CHECK(problem0(d).getShapeMaximum(resultIdx) == 0);
    roundTrip(d, [p](Document& x) { return x.removeAllPieces(p); });
    CHECK(problem0(d).getNumberOfParts() == 0);
  }
  SECTION("the order of the parts") {
    const unsigned int second = problem0(d).getShapeIdOfPart(1);
    roundTrip(d, [p, piece](Document& x) { return x.movePart(p, piece, 1); });
    CHECK(problem0(d).getShapeIdOfPart(0) == second);
    CHECK(problem0(d).getShapeIdOfPart(1) == pieceIdx);
    refused(d, Errc::InvalidArgument, [p, piece](Document& x) { return x.movePart(p, piece, 2); });
  }
  SECTION("groups") {
    roundTrip(d, [p, piece](Document& x) { return x.setGroup(p, piece, 2); });
    const unsigned int part = problem0(d).getPartIdForShape(pieceIdx);
    REQUIRE(problem0(d).getNumberOfPartGroups(part) == 1);
    CHECK(problem0(d).getPartGroupId(part, 0) == 2);
    CHECK(problem0(d).getPartGroupCount(part, 0) == problem0(d).getPartMaximum(part));
    roundTrip(d, [p, piece](Document& x) { return x.setGroupCount(p, piece, 3, 1); });
    CHECK(problem0(d).getNumberOfPartGroups(part) == 2);
    roundTrip(d, [p](Document& x) { return x.deleteGroup(p, 2); });
    REQUIRE(problem0(d).getNumberOfPartGroups(part) == 1);
    CHECK(problem0(d).getPartGroupId(part, 0) == 3);
    roundTrip(d, [p, piece](Document& x) { return x.setGroup(p, piece, 0); });
    CHECK(problem0(d).getNumberOfPartGroups(part) == 0);
    refused(d, Errc::InvalidArgument, [p, spare](Document& x) { return x.setGroup(p, spare, 1); });
  }
}

// A solution places a part's first copies: one with two of six has its
// last slot free. A lower maximum drops each solution that places a copy
// past it and takes the free slots off the others; a higher minimum drops
// those with fewer. (The fuzz audit: shape 13 or 21 of the first three
// solutions, 0..6, set to 0..1 or 1..1 failed an assertion, since only the
// last slot was asked and the second copy was then taken off as free.)
TEST_CASE("document: a lower maximum drops the solutions that place more copies",
          "[app][document]") {
  const std::string bytes = firstThreeSolutions().saveBytes().value();
  bool someDropped = false;
  for (const unsigned int shape : {13U, 21U}) {
    for (const auto& [min, max] : {std::pair{0U, 1U}, std::pair{1U, 1U}}) {
      INFO("shape " << shape << " set to " << min << ".." << max);
      Document d = Document::openBytes(bytes).value();
      const Id p = firstProblem(d);
      REQUIRE(problem0(d).getShapeMaximum(shape) == 6);
      std::vector<Id> kept;
      std::vector<unsigned int> keptCopies;
      for (unsigned int i = 0; i < problem0(d).getNumberOfSavedSolutions(); i++) {
        const unsigned int n = copiesPlaced(d, i, shape);
        if (n >= min && n <= max) {
          kept.push_back(problem0(d).getSavedSolution(i).getId());
          keptCopies.push_back(n);
        }
      }
      someDropped = someDropped || kept.size() < problem0(d).getNumberOfSavedSolutions();
      const Id s = d.shapeIds()[shape];
      roundTrip(d, [p, s, min, max](Document& x) { return x.setPieceCount(p, s, min, max); });
      CHECK(problem0(d).getShapeMinimum(shape) == min);
      CHECK(problem0(d).getShapeMaximum(shape) == max);
      CHECK(solutionIds(d) == kept);
      for (unsigned int i = 0; i < problem0(d).getNumberOfSavedSolutions(); i++) {
        CHECK(problem0(d).getSavedSolution(i).getAssembly().placementCount() ==
              problem0(d).getNumberOfPieces());
        CHECK(copiesPlaced(d, i, shape) == keptCopies[i]);
      }
      CHECK((d.lastChange().what & kChangeSolutions) != 0);
    }
  }
  // the fixture has solutions with two copies of these shapes
  CHECK(someDropped);
}

TEST_CASE("document: color rules", "[app][document]") {
  Document d = openFixture("PelikanBurr.xmpuzzle");
  const Id p = firstProblem(d);
  const Id a = d.addColor(Rgb{1, 0, 0}).value();
  const Id b = d.addColor(Rgb{0, 1, 0}).value();
  roundTrip(d, [p, a, b](Document& x) { return x.setColorRule(p, a, b, true); });
  CHECK(problem0(d).placementAllowed(d.puzzle(), 1, 2));
  roundTrip(d, [p, a](Document& x) { return x.setColorRule(p, a, a, false); });
  CHECK_FALSE(problem0(d).placementAllowed(d.puzzle(), 1, 1));
  roundTrip(d, [p](Document& x) { return x.setColorRules(p, ColorPreset::AllowAll); });
  CHECK(problem0(d).placementAllowed(d.puzzle(), 2, 1));
  roundTrip(d, [p](Document& x) { return x.setColorRules(p, ColorPreset::EachOnItself); });
  CHECK(problem0(d).placementAllowed(d.puzzle(), 2, 2));
  CHECK_FALSE(problem0(d).placementAllowed(d.puzzle(), 2, 1));
  roundTrip(d, [p](Document& x) { return x.setColorRules(p, ColorPreset::Clear); });
  CHECK(problem0(d).getColorConstraints().empty());
}

TEST_CASE("document: the stored solver settings", "[app][document]") {
  Document d = openFixture("PelikanBurr.xmpuzzle");
  const Id p = firstProblem(d);
  const unsigned int saved = problem0(d).getNumberOfSavedSolutions();
  const std::map<std::string, std::string> o = {{"disassemble", "1"}, {"solverType", "crowell"}};
  roundTrip(d, [p, &o](Document& x) { return x.setSolverOptions(p, o); });
  CHECK(problem0(d).getSolverOptions() == o);
  // only stored: the solutions stay
  CHECK(problem0(d).getNumberOfSavedSolutions() == saved);
  REQUIRE(d.setSolverOptions(p, {{"justCount", "1"}}).has_value());
  CHECK(d.lastChange().problems == std::vector<Id>{p});
  REQUIRE(d.undo().has_value());
  // the same settings again change nothing
  const std::uint64_t rev = d.revision();
  REQUIRE(d.setSolverOptions(p, o).has_value());
  CHECK(d.revision() == rev);
  // they are saved with the file
  Document again = Document::openBytes(d.saveBytes().value()).value();
  CHECK(again.puzzle().getProblem(0).getSolverOptions() == o);
  CHECK(d.setSolverOptions(0, o).error().code == Errc::NotFound);
}

// Cleanup item 15.3: document.changed's `what` is what the front end
// refreshes its mirrors by. A command's own bits are added to what its
// helpers reported (they were assigned over them), a deleted shape tells of
// the solutions it took along, and a piece group, which leaves the
// solutions alone, no longer names them.
TEST_CASE("document: a change says what it changed, no less and no more", "[app][document]") {
  Document d = openFixture("PelikanBurr.xmpuzzle");
  const Id p = firstProblem(d);
  const unsigned int pieceIdx = problem0(d).getShapeIdOfPart(0);
  const Id piece = d.shapeIds()[pieceIdx];
  const unsigned int saved = problem0(d).getNumberOfSavedSolutions();
  REQUIRE(saved > 0);

  SECTION("a shape deleted out of a solved problem") {
    REQUIRE(d.deleteShape(piece).has_value());
    CHECK(problem0(d).getNumberOfSavedSolutions() == 0);
    CHECK((d.lastChange().what & kChangeSolutions) != 0);
    CHECK((d.lastChange().what & kChangeShapes) != 0);
    CHECK((d.lastChange().what & kChangeProblems) != 0);
    // the step tells the same when it is undone and redone
    REQUIRE(d.undo().has_value());
    CHECK(problem0(d).getNumberOfSavedSolutions() == saved);
    CHECK((d.lastChange().what & kChangeSolutions) != 0);
    REQUIRE(d.redo().has_value());
    CHECK((d.lastChange().what & kChangeSolutions) != 0);
  }
  SECTION("a shape no problem uses") {
    const Id spare = d.createShape().value();
    REQUIRE(d.deleteShape(spare).has_value());
    CHECK(problem0(d).getNumberOfSavedSolutions() == saved);
    CHECK(d.lastChange().what == (kChangeShapes | kChangeProblems));
  }
  SECTION("the piece groups") {
    REQUIRE(d.setGroupCount(p, piece, 1, 1).has_value());
    CHECK(d.lastChange().what == kChangeProblems);
    REQUIRE(d.setGroup(p, piece, 2).has_value());
    CHECK(d.lastChange().what == kChangeProblems);
    REQUIRE(d.deleteGroup(p, 2).has_value());
    CHECK(d.lastChange().what == kChangeProblems);
    CHECK(problem0(d).getNumberOfSavedSolutions() == saved);
    CHECK(problem0(d).getSolveState() == ProblemState::Solved);
    REQUIRE(d.undo().has_value());
    CHECK(d.lastChange().what == kChangeProblems);
  }
}

TEST_CASE("document: what undo and redo changed is not the last command's", "[app][document]") {
  Document d(GridKind::Bricks);
  const Id s = d.createShape().value();
  REQUIRE(d.renameShape(s, "x").has_value());
  CHECK(d.lastChange().shapes == std::vector<Id>{s});
  REQUIRE(d.undo().has_value());
  CHECK(d.lastChange().what == kChangeShapes);
  CHECK(d.lastChange().shapes.empty());
  REQUIRE(d.redo().has_value());
  CHECK(d.lastChange().shapes.empty());
}

TEST_CASE("document: solutions are removed and turned into shapes", "[app][document]") {
  Document d = openFixture("SolidSixPieceBurrs.xmpuzzle");
  const Id p = firstProblem(d);
  const auto ids = [&d] {
    std::vector<Id> v;
    for (unsigned int i = 0; i < problem0(d).getNumberOfSavedSolutions(); i++) {
      v.push_back(problem0(d).getSavedSolution(i).getId());
    }
    return v;
  };
  const std::vector<Id> all = ids();
  REQUIRE(all.size() > 10);

  roundTrip(d, [p, &all](Document& x) { return x.deleteSolutions(p, SolutionsToDelete::One, all[3]); });
  std::vector<Id> want = all;
  want.erase(want.begin() + 3);
  CHECK(ids() == want);
  roundTrip(d, [p, &all](Document& x) { return x.deleteSolutions(p, SolutionsToDelete::Before, all[2]); });
  CHECK(ids().front() == all[2]);
  want.erase(want.begin(), want.begin() + 2);
  CHECK(ids() == want);
  roundTrip(d, [p, &all](Document& x) { return x.deleteSolutions(p, SolutionsToDelete::After, all[5]); });
  CHECK(ids().back() == all[5]);
  CHECK(ids() == std::vector<Id>{all[2], all[4], all[5]});
  roundTrip(d, [p](Document& x) { return x.deleteSolutions(p, SolutionsToDelete::All); });
  CHECK(problem0(d).getNumberOfSavedSolutions() == 0);
  refused(d, Errc::NotFound, [p](Document& x) { return x.deleteSolutions(p, SolutionsToDelete::One, 77777); });

  // the ones without a disassembly, from among the others
  Puzzle mixed = test::loadFixture("SolidSixPieceBurrs.xmpuzzle");
  {
    Problem& pr = mixed.getProblem(0);
    pr.markSolving();
    for (unsigned int i = 0; i < 20; i++) {
      const Solution& twin = pr.getSavedSolution(i * 7);
      pr.addSolution(Assembly(twin.getAssembly()), twin.getAssemblyNumber());
    }
    pr.sortSolutions(0);
    pr.finishedSolving();
  }
  Result<Document> opened = Document::openBytes(io::writePuzzle(mixed));
  REQUIRE(opened.has_value());
  Document m = std::move(*opened);
  const Problem& mp = m.puzzle().getProblem(0);
  std::vector<Id> taken;
  unsigned int bare = 0;
  for (unsigned int i = 0; i < mp.getNumberOfSavedSolutions(); i++) {
    if (mp.getSavedSolution(i).getDisassemblyInfo() != nullptr) {
      taken.push_back(mp.getSavedSolution(i).getId());
    } else {
      bare++;
    }
  }
  REQUIRE(bare == 20);
  REQUIRE(mp.getSavedSolution(1).getDisassemblyInfo() == nullptr);
  roundTrip(m, [](Document& x) {
    return x.deleteSolutions(x.problemIds().front(), SolutionsToDelete::WithoutDisassembly);
  });
  std::vector<Id> left;
  for (unsigned int i = 0; i < mp.getNumberOfSavedSolutions(); i++) {
    left.push_back(mp.getSavedSolution(i).getId());
  }
  CHECK(left == taken);

  // the disassemblies (Pelikan Burr keeps them in full)
  Document f = openFixture("PelikanBurr.xmpuzzle");
  const Id fp = firstProblem(f);
  REQUIRE(problem0(f).getSavedSolution(0).getDisassembly() != nullptr);
  roundTrip(f, [fp](Document& x) { return x.deleteDisassemblies(fp, std::nullopt); });
  CHECK(problem0(f).getSavedSolution(0).getDisassembly() == nullptr);
  CHECK(problem0(f).getSavedSolution(0).getSeparationInfo() != nullptr);

  Document e = openFixture("SolidSixPieceBurrs.xmpuzzle");
  const unsigned int shapes = e.puzzle().getNumberOfShapes();
  const unsigned int problems = e.puzzle().getNumberOfProblems();
  AssemblyImport opt;
  opt.solution = e.puzzle().getProblem(0).getSavedSolution(0).getId();
  opt.addTo = AssemblyImport::AddTo::NewProblem;
  const std::vector<Id> added = roundTrip(e, [&opt](Document& x) {
                                  return x.assembliesToShapes(x.problemIds().front(), opt);
                                }).value();
  REQUIRE(added.size() == 1);
  CHECK(e.puzzle().getNumberOfShapes() == shapes + 1);
  CHECK(e.puzzle().getNumberOfProblems() == problems + 1);
  // the shape has the cells of the assembly's pieces
  CHECK(e.puzzle().getShape(shapes).countState(Voxel::kFilled) ==
        e.puzzle().getProblem(0).resultShape(e.puzzle()).countState(Voxel::kFilled));
  CHECK(e.puzzle().getProblem(problems).getShapeMaximum(shapes) == 1);

  // all of them, identical ones once
  AssemblyImport every;
  every.dropIdentical = true;
  const std::vector<Id> unique = e.assembliesToShapes(e.problemIds().front(), every).value();
  CHECK_FALSE(unique.empty());
  CHECK(unique.size() <= e.puzzle().getProblem(0).getNumberOfSavedSolutions());
}

// Cleanup 17.10: a step of a command that changes none of a problem's
// solutions kept a copy of them all (its name, each of the Solver's
// options, its groups), and the depth counted steps whatever they held.
TEST_CASE("document: a step that changes no solution holds none, and the steps have a byte budget",
          "[app][document]") {
  Document d = openFixture("SolidSixPieceBurrs.xmpuzzle");
  const Id p = firstProblem(d);
  const Id piece = d.shapeIds()[1];
  REQUIRE(problem0(d).getNumberOfSavedSolutions() > 300);
  const std::uint64_t all = problem0(d).solutionBytes();
  REQUIRE(all > 100000);
  const std::uint64_t version = problem0(d).solutionsVersion();

  // each undone and redone to the same file and ids (roundTrip), and none
  // of them a copy of the solutions
  roundTrip(d, [p](Document& x) { return x.renameProblem(p, "another name"); });
  roundTrip(d, [p](Document& x) {
    return x.setSolverOptions(p, {{"keepMirrors", "1"}, {"limit", "0"}});
  });
  roundTrip(d, [p, piece](Document& x) { return x.setGroupCount(p, piece, 1, 1); });
  roundTrip(d, [p, piece](Document& x) { return x.setGroup(p, piece, 2); });
  roundTrip(d, [p](Document& x) { return x.deleteGroup(p, 2); });
  CHECK(d.history().undo.size() == 5);
  CHECK(d.undoBytesHeld() < 1000);
  // the solutions were never swapped: the list is the one it was
  CHECK(problem0(d).solutionsVersion() == version);
  CHECK(problem0(d).getNumberOfSavedSolutions() > 300);

  // a step that removes solutions holds them
  const Id third = problem0(d).getSavedSolution(2).getId();
  roundTrip(d, [p, third](Document& x) {
    return x.deleteSolutions(p, SolutionsToDelete::One, third);
  });
  CHECK(d.undoBytesHeld() > all / 2);

  // In a group: the name first (the problem without its solutions), then
  // the solutions removed. The step must give both back.
  const std::string before = io::writePuzzle(d.puzzle());
  const std::size_t steps = d.history().undo.size();
  REQUIRE(d.beginGroup("Both").has_value());
  REQUIRE(d.renameProblem(p, "in a group").has_value());
  REQUIRE(d.deleteSolutions(p, SolutionsToDelete::All).has_value());
  REQUIRE(d.setSolverOptions(p, {{"limit", "7"}}).has_value());
  REQUIRE(d.endGroup().has_value());
  CHECK(d.history().undo.size() == steps + 1);
  const std::string after = io::writePuzzle(d.puzzle());
  CHECK(problem0(d).getNumberOfSavedSolutions() == 0);
  REQUIRE(d.undo().has_value());
  CHECK(io::writePuzzle(d.puzzle()) == before);
  REQUIRE(d.redo().has_value());
  CHECK(io::writePuzzle(d.puzzle()) == after);
  REQUIRE(d.undo().has_value());
  CHECK(io::writePuzzle(d.puzzle()) == before);

  // The other way round, and with a whole copy between (a shape added and
  // deleted again): the name's step after it saves nothing more.
  REQUIRE(d.beginGroup("Three").has_value());
  REQUIRE(d.renameProblem(p, "first").has_value());
  const Id extra = d.createShape().value();
  REQUIRE(d.deleteShape(extra).has_value());
  REQUIRE(d.deleteSolutions(p, SolutionsToDelete::Before, problem0(d).getSavedSolution(9).getId())
              .has_value());
  REQUIRE(d.renameProblem(p, "last").has_value());
  REQUIRE(d.endGroup().has_value());
  const std::string three = io::writePuzzle(d.puzzle());
  REQUIRE(d.undo().has_value());
  CHECK(io::writePuzzle(d.puzzle()) == before);
  REQUIRE(d.redo().has_value());
  CHECK(io::writePuzzle(d.puzzle()) == three);
  REQUIRE(d.undo().has_value());
  CHECK(io::writePuzzle(d.puzzle()) == before);

  // The budget: steps that each hold every solution, in room for three of
  // them. The oldest go, as past the depth; the newest stays even when it
  // alone is over.
  Document e = openFixture("SolidSixPieceBurrs.xmpuzzle");
  const Id q = firstProblem(e);
  DocumentSettings roomy;
  roomy.undoDepth = 100;
  roomy.undoBytes = 3 * all + all / 2;
  e.setSettings(roomy);
  std::vector<std::string> states{io::writePuzzle(e.puzzle())};
  for (int i = 0; i < 8; i++) {
    REQUIRE(e.deleteSolutions(q, SolutionsToDelete::One, problem0(e).getSavedSolution(0).getId())
                .has_value());
    states.push_back(io::writePuzzle(e.puzzle()));
  }
  const std::size_t kept = e.history().undo.size();
  CHECK(kept == 3);
  CHECK(e.undoBytesHeld() <= roomy.undoBytes);
  // steps without solutions do not push them out
  for (int i = 0; i < 20; i++) {
    REQUIRE(e.renameProblem(q, "n" + std::to_string(i)).has_value());
  }
  CHECK(e.history().undo.size() == kept + 20);
  const std::string renamed = io::writePuzzle(e.puzzle());
  for (int i = 0; i < 20; i++) {
    REQUIRE(e.undo().has_value());
  }
  // back through the steps kept, to the state the oldest of them began at
  for (std::size_t i = 0; i < kept; i++) {
    CHECK(io::writePuzzle(e.puzzle()) == states[8 - i]);
    REQUIRE(e.undo().has_value());
  }
  CHECK(io::writePuzzle(e.puzzle()) == states[8 - kept]);
  CHECK_FALSE(e.canUndo());
  // the state the document opened in is gone from the history: not clean
  CHECK(e.dirty());
  // redone, the steps hold the solutions again, and stay in the budget
  while (e.canRedo()) {
    REQUIRE(e.redo().has_value());
  }
  CHECK(io::writePuzzle(e.puzzle()) == renamed);
  CHECK(e.history().undo.size() == kept + 20);
  CHECK(e.undoBytesHeld() <= roomy.undoBytes);

  // room for nothing: the steps that hold solutions go, those that hold
  // none stay; and a step alone over the budget stays while it is the
  // newest
  DocumentSettings tight;
  tight.undoDepth = 100;
  tight.undoBytes = 1;
  e.setSettings(tight);
  CHECK(e.history().undo.size() == 20);
  CHECK(e.undoBytesHeld() == 0);
  REQUIRE(e.deleteSolutions(q, SolutionsToDelete::One, problem0(e).getSavedSolution(0).getId())
              .has_value());
  CHECK(e.history().undo.size() == 1);
  CHECK(e.undoBytesHeld() > all / 2);
  REQUIRE(e.undo().has_value());
  CHECK(io::writePuzzle(e.puzzle()) == renamed);
  // the next step pushes it out
  REQUIRE(e.redo().has_value());
  REQUIRE(e.renameProblem(q, "after").has_value());
  CHECK(e.history().undo.size() == 1);
  CHECK(e.history().undo.back() == "Rename problem");
}

TEST_CASE("document: groups of edits are one step; depth, dirty and history", "[app][document]") {
  Document d(GridKind::Bricks);
  const Id s = d.createShape().value();
  const std::string before = io::writePuzzle(d.puzzle());
  const std::size_t steps = d.history().undo.size();

  // a drag over cells: one step, and every batch a change of its own (a
  // new revision naming the shape), though the shape is saved only once
  REQUIRE(d.beginGroup("Draw").has_value());
  for (int i = 0; i < 4; i++) {
    const std::uint64_t rev = d.revision();
    REQUIRE(d.editCells(s, CellTool::Fixed, 0, 0, {{i, 0, 0}}).has_value());
    CHECK(d.revision() == rev + 1);
    CHECK(d.lastChange().shapes == std::vector<Id>{s});
  }
  // a batch that changes nothing is no change
  const std::uint64_t still = d.revision();
  REQUIRE(d.editCells(s, CellTool::Fixed, 0, 0, {{0, 0, 0}}).has_value());
  CHECK(d.revision() == still);
  REQUIRE(d.shapeTask(s, ShapeTask::Nudge2, false).has_value());
  CHECK(d.revision() == still + 1);
  CHECK(d.beginGroup("again").error().code == Errc::InvalidState);
  CHECK(d.undo().error().code == Errc::InvalidState);
  // the step reaches the undo stack at the end: that is a revision, or a
  // client would never read its label (and canUndo) again
  const std::uint64_t open = d.revision();
  REQUIRE(d.endGroup().has_value());
  CHECK(d.revision() == open + 1);
  CHECK(d.lastChange().what == 0);
  CHECK(d.history().undo.size() == steps + 1);
  CHECK(d.history().undo.back() == "Draw");
  const std::string after = io::writePuzzle(d.puzzle());
  REQUIRE(d.undo().has_value());
  CHECK(io::writePuzzle(d.puzzle()) == before);
  CHECK(d.history().redo.front() == "Draw");
  REQUIRE(d.redo().has_value());
  CHECK(io::writePuzzle(d.puzzle()) == after);
  CHECK(d.endGroup().error().code == Errc::InvalidState);

  // an empty group leaves no step
  REQUIRE(d.beginGroup("nothing").has_value());
  const std::uint64_t quiet = d.revision();
  REQUIRE(d.endGroup().has_value());
  CHECK(d.revision() == quiet);
  CHECK(d.history().undo.size() == steps + 1);

  // a new edit after an undo drops the redo
  REQUIRE(d.undo().has_value());
  REQUIRE(d.renameShape(s, "x").has_value());
  CHECK_FALSE(d.canRedo());

  // the depth: the oldest steps go
  d.setSettings(DocumentSettings{3});
  for (int i = 0; i < 5; i++) {
    REQUIRE(d.renameShape(s, "n" + std::to_string(i)).has_value());
  }
  CHECK(d.history().undo.size() == 3);
  CHECK(d.undo().has_value());
  CHECK(d.undo().has_value());
  CHECK(d.undo().has_value());
  CHECK(d.undo().error().code == Errc::InvalidState);

  // clean after a save; undoing back to there is clean again
  Document e(GridKind::Bricks);
  const ScratchDir scratch("document_dirty");
  const std::filesystem::path tmp = scratch.path() / "dirty.xmpuzzle";
  REQUIRE(e.createShape().has_value());
  REQUIRE(e.save(tmp).has_value());
  CHECK_FALSE(e.dirty());
  REQUIRE(e.createShape().has_value());
  CHECK(e.dirty());
  REQUIRE(e.undo().has_value());
  CHECK_FALSE(e.dirty());
  REQUIRE(e.undo().has_value());
  CHECK(e.dirty());
  std::filesystem::remove(tmp);

  // past the depth (cleanup item 4.4): the oldest step dropped is still
  // applied with every step left undone, so the document is not clean;
  // and the saved state, its step dropped, is clean when undone back to
  {
    Document f(GridKind::Bricks);
    f.setSettings(DocumentSettings{25});
    const Result<Id> made = f.createShape();
    REQUIRE(made.has_value());
    const Id shape = *made;
    for (int i = 1; i < 26; i++) {
      REQUIRE(f.renameShape(shape, "n" + std::to_string(i)).has_value());
    }
    REQUIRE(f.history().undo.size() == 25);
    while (f.canUndo()) {
      REQUIRE(f.undo().has_value());
    }
    CHECK(f.dirty());
    // and redone: changed
    REQUIRE(f.redo().has_value());
    CHECK(f.dirty());
  }
  {
    Document f(GridKind::Bricks);
    f.setSettings(DocumentSettings{25});
    const Result<Id> made = f.createShape();
    REQUIRE(made.has_value());
    const Id shape = *made;
    for (int i = 1; i < 8; i++) {
      REQUIRE(f.renameShape(shape, "n" + std::to_string(i)).has_value());
    }
    REQUIRE(f.save(tmp).has_value());
    CHECK_FALSE(f.dirty());
    for (int i = 0; i < 25; i++) {
      REQUIRE(f.renameShape(shape, "m" + std::to_string(i)).has_value());
    }
    CHECK(f.dirty());
    for (int i = 0; i < 25; i++) {
      REQUIRE(f.undo().has_value());
    }
    CHECK_FALSE(f.canUndo());
    CHECK_FALSE(f.dirty());
    REQUIRE(f.redo().has_value());
    CHECK(f.dirty());
    // a smaller depth set later drops steps the same way
    REQUIRE(f.undo().has_value());
    CHECK_FALSE(f.dirty());
    for (int i = 0; i < 3; i++) {
      REQUIRE(f.redo().has_value());
    }
    f.setSettings(DocumentSettings{1});
    REQUIRE(f.history().undo.size() == 1);
    REQUIRE(f.undo().has_value());
    CHECK(f.dirty());
    std::filesystem::remove(tmp);
  }
}

TEST_CASE("document: queries and meshes through the document", "[app][document]") {
  Document d = openFixture("PelikanBurr.xmpuzzle");
  const FitStats f = d.fit(firstProblem(d)).value();
  CHECK(f.verdict == FitVerdict::Fits);
  CHECK(f.statusLine.starts_with("Problem P1 result can contain"));
  CHECK(d.shapeTable().size() == d.puzzle().getNumberOfShapes());
  const mesh::DrawMesh m = d.shapeMesh(firstShape(d), mesh::MeshStyle::Drawing).value();
  CHECK(m.triangleCount() > 0);
  CHECK(d.shapeMesh(4242, mesh::MeshStyle::Flat).error().code == Errc::NotFound);
}

TEST_CASE("document: names and notes keep to text the file can hold", "[app][document]") {
  Document d(GridKind::Bricks);
  const Id s = d.createShape().value();
  const Id p = d.createProblem().value();
  // control characters are not well-formed XML 1.0; a name is an attribute,
  // where a line break would come back as a space
  test::refused(d, Errc::InvalidArgument, [s](Document& x) { return x.renameShape(s, "line\nbreak"); });
  test::refused(d, Errc::InvalidArgument, [s](Document& x) { return x.renameShape(s, "a\rb"); });
  test::refused(d, Errc::InvalidArgument,
                [s](Document& x) { return x.renameShape(s, std::string("a\0b", 3)); });
  test::refused(d, Errc::InvalidArgument, [s](Document& x) { return x.renameShape(s, "\x01ctrl"); });
  test::refused(d, Errc::InvalidArgument, [p](Document& x) { return x.renameProblem(p, "x\ny"); });
  test::refused(d, Errc::InvalidArgument,
                [](Document& x) { return x.setNotes(std::string("a\0b", 3)); });
  test::refused(d, Errc::InvalidArgument, [](Document& x) { return x.setNotes("\x1f"); });
  // tabs in names, and line breaks in the notes, are fine
  CHECK(d.renameShape(s, "tab\there").has_value());
  CHECK(d.renameProblem(p, "tab\there").has_value());
  CHECK(d.setNotes("two\nlines\r\n\twith a tab").has_value());
  CHECK(d.puzzle().getComment() == "two\nlines\r\n\twith a tab");
}

TEST_CASE("document: a shape's mesh in an orientation is the mesh of the turned shape",
          "[app][document]") {
  Document d = openFixture("PelikanBurr.xmpuzzle");
  const Id s = firstShape(d);
  const Voxel& v = d.puzzle().getShape(0);
  for (const unsigned int t : {0U, 5U, 23U, 47U}) {
    INFO("transformation " << t);
    const std::unique_ptr<Voxel> turned = v.clone();
    REQUIRE(turned->transform(t));
    for (const mesh::MeshStyle style : {mesh::MeshStyle::Drawing, mesh::MeshStyle::Flat}) {
      const mesh::DrawMesh expect = mesh::shapeDrawMesh(*turned, style);
      const mesh::DrawMesh got = d.shapeMesh(s, style, t).value();
      CHECK(got.positions == expect.positions);
      CHECK(got.normals == expect.normals);
      CHECK(got.indices == expect.indices);
      CHECK(got.edgeLines == expect.edgeLines);
    }
  }
  // 0 is the shape as it is; beyond the grid's table is refused
  CHECK(d.shapeMesh(s, mesh::MeshStyle::Drawing, 0).value().positions ==
        d.shapeMesh(s, mesh::MeshStyle::Drawing).value().positions);
  CHECK(d.shapeMesh(s, mesh::MeshStyle::Drawing, 48).error().code == Errc::InvalidArgument);
  CHECK(d.shapeMesh(4242, mesh::MeshStyle::Drawing, 1).error().code == Errc::NotFound);
}
