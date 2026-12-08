// SPDX-License-Identifier: GPL-3.0-or-later
// What names a part and the user never sees (the uids and the histories,
// decision 0044 amended; decision 0058's amendment of 2026-12-08): two
// parts the same in all the user sees are the same, whatever their uids,
// missing or derived from place and content or simply other; a pair the
// uids made gives way to a part the same in all the user sees; the merged
// document ends with one uid for each part both had, in the merge's step,
// and saved it is what this version writes: re-read and saved again, the
// same bytes.
#include "../scratch_dir.h"
#include "app_test_helpers.h"
#include "../model/model_test_helpers.h"
#include "change_fixtures.h"
#include "merge_test_helpers.h"

#include "shapelogic/app/document.h"
#include "shapelogic/app/merge.h"
#include "shapelogic/app/unsaved_changes.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <initializer_list>
#include <regex>
#include <set>
#include <string>
#include <vector>

using namespace sl;
using namespace sl::app;
using namespace sl::test;

namespace {

// A saved file with every uid replaced by one of its own (not made from
// place and content), `salt` telling two such sets apart: a copy saved by
// this version on another computer, its parts made there.
std::string freshUids(const std::string& xml, unsigned int salt) {
  static const std::regex uid(" uid=\"[0-9a-f]{16}\"");
  std::string out;
  unsigned int n = 0;
  auto at = xml.cbegin();
  for (std::sregex_iterator it(xml.begin(), xml.end(), uid), end; it != end; ++it) {
    out.append(at, xml.cbegin() + it->position());
    char hex[17];
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): sixteen hex digits
    std::snprintf(hex, sizeof hex, "%08x%08x", 0x5eed0000U + salt, ++n);
    out += " uid=\"" + std::string(hex) + "\"";
    at = xml.cbegin() + it->position() + it->length();
  }
  out.append(at, xml.cend());
  return out;
}

// The first <voxel> of a file with this history (`was`).
std::string withShapeHistory(const std::string& xml, const std::string& was) {
  std::string out = xml;
  const std::size_t voxel = out.find("<voxel ");
  REQUIRE(voxel != std::string::npos);
  out.insert(voxel + 7, "was=\"" + was + "\" ");
  return out;
}

std::vector<std::uint64_t> shapeUids(const Document& d) {
  std::vector<std::uint64_t> out;
  for (unsigned int i = 0; i < d.puzzle().getNumberOfShapes(); i++) {
    out.push_back(d.puzzle().getShape(i).getUid());
  }
  return out;
}

std::vector<std::uint64_t> problemUids(const Document& d) {
  std::vector<std::uint64_t> out;
  for (unsigned int p = 0; p < d.puzzle().getNumberOfProblems(); p++) {
    out.push_back(d.puzzle().getProblem(p).getUid());
  }
  return out;
}

// Each uid not 0 and once only.
bool allTheirOwn(const std::vector<std::uint64_t>& uids) {
  const std::set<std::uint64_t> once(uids.begin(), uids.end());
  return once.size() == uids.size() && !once.contains(0);
}

// The default merge of `b` into `a` (with `alone`: the command line's,
// which reconciles the uids also where nothing else changes), and what
// holds of every merge: one step, which undo takes back to the last byte
// and redo gives again, or none and nothing changed.
MergeOutcome merged(Document& a, const Document& b, bool alone = false) {
  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));
  MergeChoices choices;
  choices.reconcileAlone = alone;
  const std::string before = bytesOf(a);
  const std::uint64_t revision = a.revision();
  const std::size_t steps = a.history().undo.size();
  Result<MergeOutcome> done = a.applyMerge(b, plan, choices);
  INFO((done ? std::string() : done.error().message));
  REQUIRE(done.has_value());
  const std::string after = bytesOf(a);
  if (a.history().undo.size() == steps) {
    // no step: nothing changed, not even a uid
    CHECK_FALSE(done->changed);
    CHECK(a.revision() == revision);
    CHECK(after == before);
    return *done;
  }
  REQUIRE(a.history().undo.size() == steps + 1);
  CHECK(a.revision() > revision);
  REQUIRE(a.undo().has_value());
  CHECK(bytesOf(a) == before);
  REQUIRE(a.redo().has_value());
  CHECK(bytesOf(a) == after);
  return *done;
}

// A file without uids (a version before them): each shape and problem is
// given one made from its place and content as it is read.
std::string beforeUids() { return withoutUids(bytesOf(fixture(On::Cube))); }

}  // namespace

TEST_CASE("merge identity: copies without uids and one with uids are the same in every part",
          "[app][merge]") {
  const std::string plain = beforeUids();
  // the same file saved by this version elsewhere: uids of their own
  const std::string owned = freshUids(bytesOf(openBytes(plain)), 1);
  Document a = openBytes(plain);
  const Document other = openBytes(plain);
  const Document b = openBytes(owned);
  REQUIRE(shapeUids(a) == shapeUids(other));
  REQUIRE(shapeUids(a) != shapeUids(b));
  REQUIRE(problemUids(a) != problemUids(b));
  for (const MergePlan& plan : {planOf(a, b), planOf(b, a), planOf(a, other)}) {
    INFO(planText(plan));
    CHECK(allEqual(plan));
    CHECK(previewOf(plan).summary ==
          "Nothing to merge: Bob.xmpuzzle holds nothing this puzzle lacks.");
    for (const MergeItem& item : plan.items) {
      CHECK(item.detail.find("uid") == std::string::npos);
      CHECK(item.choices.empty());
    }
  }

  SECTION("in the app: nothing to see, so no step and not a byte changed") {
    const MergeOutcome m = merged(a, b);
    CHECK_FALSE(m.changed);
    CHECK(a.history().undo.empty());
    CHECK_FALSE(a.dirty());
  }
  SECTION("written to a new file (--out): the uids of the copy that has them") {
    const MergeOutcome m = merged(a, b, true);
    CHECK_FALSE(m.changed);
    CHECK(shapeUids(a) == shapeUids(b));
    CHECK(problemUids(a) == problemUids(b));
    // saved, read again: what this version writes, and the same as B by uid
    const std::string saved = bytesOf(a);
    const Document reread = openBytes(saved);
    CHECK(bytesOf(reread) == saved);
    CHECK(shapeUids(reread) == shapeUids(b));
    CHECK(problemUids(reread) == problemUids(b));
    CHECK(allEqual(planOf(reread, b)));
    CHECK(allEqual(planOf(reread, other)));
    // and merged again: nothing to do, not even a uid
    Document again = openBytes(saved);
    CHECK_FALSE(merged(again, b, true).changed);
    CHECK(again.history().undo.empty());
  }
  SECTION("with something to merge: the uids come in its step") {
    Document edited = openBytes(owned);
    const Id added = edited.createProblem().value();
    REQUIRE(edited.addPiece(added, edited.shapeIds().back()).has_value());
    const Document bob = openBytes(bytesOf(edited));
    const MergeOutcome m = merged(a, bob);
    CHECK(m.changed);
    CHECK(m.summary == "Adds 1 problem.");
    // what the user sees: the problem added, nothing else listed as changed
    const UnsavedChanges list = a.unsavedChanges();
    for (const UnsavedChange& e : list.entries) {
      UNSCOPED_INFO(e.subject + ": " + e.text);
    }
    REQUIRE(list.entries.size() == 1);
    CHECK(list.entries[0].kind == ChangeKind::ProblemAdded);
    CHECK(shapeUids(a) == shapeUids(bob));
    CHECK(problemUids(a) == problemUids(bob));
    CHECK(allTheirOwn(shapeUids(a)));
    CHECK(allTheirOwn(problemUids(a)));
    const std::string saved = bytesOf(a);
    CHECK(bytesOf(openBytes(saved)) == saved);
    CHECK(allEqual(planOf(openBytes(saved), bob)));
    // idempotent: the same file again makes no step and no revision
    const MergeOutcome again = merged(a, bob);
    CHECK_FALSE(again.changed);
    CHECK(a.history().undo.size() == 1);
  }
}

TEST_CASE("merge identity: two copies with uids of their own, other ones, are the same",
          "[app][merge]") {
  const std::string base = bytesOf(fixture(On::Cube));
  Document a = openBytes(withShapeHistory(freshUids(base, 1), "00000000000000a1 00000000000000a2"));
  Document edited = openBytes(withShapeHistory(freshUids(base, 2), "00000000000000b1 00000000000000a2"));
  const Id added = edited.createProblem().value();
  REQUIRE(edited.addPiece(added, edited.shapeIds().back()).has_value());
  const Document b = openBytes(bytesOf(edited));
  const std::vector<std::uint64_t> mine = shapeUids(a);
  const std::vector<std::uint64_t> minesProblems = problemUids(a);

  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));
  for (const MergeItem& item : plan.items) {
    if (item.section == MergeSection::Problems && item.status == MergeStatus::OnlyB) {
      continue;
    }
    CHECK(item.status == MergeStatus::Equal);
    CHECK(item.choices.empty());
  }
  CHECK(previewOf(plan).summary == "Adds 1 problem.");

  const MergeOutcome m = merged(a, b);
  CHECK(m.changed);
  // each part keeps the uid that names it here: one uid for each
  std::vector<std::uint64_t> shapes = shapeUids(a);
  CHECK(shapes == mine);
  std::vector<std::uint64_t> problems = problemUids(a);
  problems.pop_back();
  CHECK(problems == minesProblems);
  CHECK(allTheirOwn(problemUids(a)));
  // the two lines of saved states united, this puzzle's first
  CHECK(a.puzzle().getShape(0).getHistory() ==
        std::vector<std::uint64_t>{0xa1, 0xa2, 0xb1});

  // merged again: nothing to do, no step, no revision
  const std::uint64_t revision = a.revision();
  CHECK_FALSE(merged(a, b).changed);
  CHECK(a.revision() == revision);
  CHECK(allEqual(planOf(a, b)));
}

TEST_CASE("merge identity: a problem whose uids differ, its definition the same, unites its "
          "solutions",
          "[app][merge]") {
  // the six-piece burrs with three solutions: one copy keeps the first, the
  // other (with uids of its own) the other two
  const auto keeping = [](std::initializer_list<unsigned int> keep, bool own) {
    Document d = fixture(On::ManySolutions);
    const Id p = d.problemIds()[0];
    std::vector<Id> ids;
    for (unsigned int s = 0; s < d.puzzle().getProblem(0).getNumberOfSavedSolutions(); s++) {
      ids.push_back(d.puzzle().getProblem(0).getSavedSolution(s).getId());
    }
    REQUIRE(ids.size() == 3);
    for (unsigned int s = 0; s < 3; s++) {
      if (std::find(keep.begin(), keep.end(), s) == keep.end()) {
        REQUIRE(d.deleteSolutions(p, SolutionsToDelete::One, ids[s]).has_value());
      }
    }
    const std::string bytes = withoutUids(bytesOf(d));
    return openBytes(own ? freshUids(bytesOf(openBytes(bytes)), 3) : bytes);
  };
  Document a = keeping({0}, false);
  const Document b = keeping({1, 2}, true);
  REQUIRE(a.puzzle().getProblem(0).getUid() != b.puzzle().getProblem(0).getUid());

  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));
  const MergeItem& problem = itemOfA(plan, MergeSection::Problems, a.problemIds()[0]);
  CHECK(problem.status == MergeStatus::Equal);
  CHECK(problem.detail.empty());
  CHECK(problem.choices.empty());
  const MergeItem& solutions = itemOfA(plan, MergeSection::Solutions, a.problemIds()[0]);
  CHECK(solutions.choice == MergeChoice::Union);

  const MergeOutcome m = merged(a, b);
  CHECK(m.added.solutions == 2);
  CHECK(a.puzzle().getProblem(0).getNumberOfSavedSolutions() == 3);
  // the uid of the copy that has one of its own: the next merge pairs them by it
  CHECK(a.puzzle().getProblem(0).getUid() == b.puzzle().getProblem(0).getUid());
  CHECK(shapeUids(a) == shapeUids(b));
  CHECK(allEqual(planOf(a, keeping({0, 1, 2}, true))));
}

TEST_CASE("merge identity: a part the same in all the user sees wins over a pair of uids",
          "[app][merge]") {
  // B duplicated a shape and a problem, then edited the originals: the
  // copies are what A has, the originals B's own (each copy has a uid of
  // its own, the originals keep A's)
  Document a = openBytes(freshUids(bytesOf(fixture(On::Cube)), 5));
  Document b = openBytes(bytesOf(a));
  const Id spare = b.shapeIds()[8];
  const Id copy = b.duplicateShape(spare).value();
  fillEmpty(b, spare, 2);
  const Id second = b.problemIds()[1];
  const Id problemCopy = b.duplicateProblem(second).value();
  const unsigned int part = b.puzzle().getProblem(1).getShapeIdOfPart(2);
  REQUIRE(b.setPieceCount(second, b.shapeIds()[part], 2, 2).has_value());
  REQUIRE(b.puzzle().getShape(8).getUid() == a.puzzle().getShape(8).getUid());
  REQUIRE(b.puzzle().getProblem(1).getUid() == a.puzzle().getProblem(1).getUid());

  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));
  const MergeItem& shape = itemOfA(plan, MergeSection::Shapes, a.shapeIds()[8]);
  CHECK(shape.status == MergeStatus::Equal);
  CHECK(shape.b == copy);
  CHECK(itemOfB(plan, MergeSection::Shapes, spare).status == MergeStatus::OnlyB);
  const MergeItem& problem = itemOfA(plan, MergeSection::Problems, a.problemIds()[1]);
  CHECK(problem.status == MergeStatus::Equal);
  CHECK(problem.b == problemCopy);
  CHECK(itemOfB(plan, MergeSection::Problems, second).status == MergeStatus::OnlyB);
  CHECK(previewOf(plan).summary == "Adds 1 shape, 1 problem.");

  // merged: both versions here, and the copies of each puzzle the same
  (void)merged(a, b);
  CHECK(a.puzzle().getNumberOfShapes() == 10);
  CHECK(a.puzzle().getNumberOfProblems() == 3);
  CHECK(allTheirOwn(shapeUids(a)));
  CHECK(allTheirOwn(problemUids(a)));
  CHECK(allEqual(planOf(a, b)));
}

TEST_CASE("merge identity: the united lines of saved states survive a save before the merge",
          "[app][merge]") {
  const ScratchDir dir("merge_identity_history");
  const std::string base = bytesOf(fixture(On::Cube));
  const std::filesystem::path file = dir.path() / "Abe.xmpuzzle";
  Document a = openBytes(base);
  REQUIRE(a.save(file).has_value());
  Document edited = openBytes(withShapeHistory(base, "00000000000000b1"));
  const Id added = edited.createProblem().value();
  REQUIRE(edited.addPiece(added, edited.shapeIds().back()).has_value());
  const Document b = openBytes(bytesOf(edited));
  CHECK(merged(a, b).changed);
  CHECK(a.puzzle().getShape(0).getHistory() == std::vector<std::uint64_t>{0xb1});
  REQUIRE(a.save(file).has_value());
  const Document reread = std::move(Document::open(file).value());
  CHECK(reread.puzzle().getShape(0).getHistory() == std::vector<std::uint64_t>{0xb1});
  // and the step undone: the line the last save wrote
  REQUIRE(a.undo().has_value());
  CHECK(a.puzzle().getShape(0).getHistory() == std::vector<std::uint64_t>{0xb1});
}

TEST_CASE("merge identity: a file of the original merged with one of this version is saved in "
          "this version's form",
          "[app][merge]") {
  // the original's file (no uids, its own form) and a copy saved by this
  // version elsewhere with a problem added
  const std::string original = "tests/data/puzzles/PelikanBurr.xmpuzzle";
  Document a = std::move(Document::open(original).value());
  Document current = openBytes(freshUids(bytesOf(std::move(Document::open(original).value())), 4));
  const Id added = current.createProblem().value();
  REQUIRE(current.addPiece(added, current.shapeIds().back()).has_value());
  const Document b = openBytes(bytesOf(current));
  const MergeOutcome m = merged(a, b);
  CHECK(m.summary == "Adds 1 problem.");
  const std::string saved = bytesOf(a);
  // a uid on every shape and every problem, none twice
  static const std::regex voxel("<voxel [^>]*>");
  static const std::regex problem("<problem [^>]*>");
  static const std::regex uid(" uid=\"([0-9a-f]{16})\"");
  for (const std::regex* element : {&voxel, &problem}) {
    std::set<std::string> seen;
    std::size_t count = 0;
    for (std::sregex_iterator it(saved.begin(), saved.end(), *element), end; it != end; ++it) {
      const std::string tag = it->str();
      std::smatch u;
      INFO(tag);
      REQUIRE(std::regex_search(tag, u, uid));
      CHECK(seen.insert(u[1].str()).second);
      count++;
    }
    CHECK(count > 0);
  }
  CHECK(shapeUids(a) == shapeUids(b));
  CHECK(problemUids(a) == problemUids(b));
  // read again and saved again: the same bytes
  CHECK(bytesOf(openBytes(saved)) == saved);
}
