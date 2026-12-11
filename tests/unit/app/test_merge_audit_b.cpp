// SPDX-License-Identifier: GPL-3.0-or-later
// Audit B of the merge plan (docs/PLAN_FINISHED/MERGE-PUZZLE-FILES-PLAN.md,
// stages 5 to 9). One case for each defect the audit found in the core:
// each failed until its fix was in, and says what the plan asks for and
// whose code was at issue (B3 is followed by the rule as its fix left it);
// then what the audit checked and found right.
#include "app_test_helpers.h"
#include "change_fixtures.h"
#include "merge_test_helpers.h"

#include "shapelogic/app/document.h"
#include "shapelogic/app/merge.h"
#include "shapelogic/app/unsaved_changes.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/solution.h"

#include <catch2/catch_test_macros.hpp>

#include <numeric>
#include <set>
#include <string>
#include <vector>

using namespace sl;
using namespace sl::app;
using namespace sl::test;

namespace {

// SolidSixPieceBurrs with its first three solutions (change_fixtures.h's
// many-solutions fixture), the saved solutions at `keep` alone. Its file
// was solved with mirror images kept: solutions 1 and 2 are mirror twins.
Document burrs(const std::set<unsigned int>& keep, DocumentSettings settings = {}) {
  Document d = fixture(On::ManySolutions);
  const Id p = d.problemIds()[0];
  std::vector<Id> ids;
  const Problem& problem = d.puzzle().getProblem(0);
  for (unsigned int s = 0; s < problem.getNumberOfSavedSolutions(); s++) {
    ids.push_back(problem.getSavedSolution(s).getId());
  }
  REQUIRE(ids.size() == 3);
  for (unsigned int s = 0; s < 3; s++) {
    if (!keep.contains(s)) {
      REQUIRE(d.deleteSolutions(p, SolutionsToDelete::One, ids[s]).has_value());
    }
  }
  Result<Document> reopened = Document::openBytes(bytesOf(d), settings);
  REQUIRE(reopened.has_value());
  return std::move(*reopened);
}

// The list of what changed since the save, a line each: "subject: text".
std::vector<std::string> changesOf(const Document& d) {
  std::vector<std::string> lines;
  for (const UnsavedChange& e : d.unsavedChanges().entries) {
    lines.push_back(e.subject + ": " + e.text);
  }
  return lines;
}

bool anyHas(const std::vector<std::string>& lines, const std::string& part) {
  for (const std::string& line : lines) {
    if (line.find(part) != std::string::npos) {
      return true;
    }
  }
  return false;
}

}  // namespace

// ---- B1 (stage 8, core): the merged solutions forgotten with the merge's undo step ----------

// The plan ("The unsaved-changes list"): solutions a merge brought read "N
// solutions merged from Bob.xmpuzzle", under "Merged from “Bob.xmpuzzle”",
// never "found". Document::mergedIds reads them from the undo steps still
// kept, and the oldest steps go past the undo depth (25 by default) or the
// undo budget, so after enough edits the same unsaved solutions read
// "found" and the file's line goes (Don't Save's tooltip with them). A
// rescue copy keeps them (mergedCarried_), so the two disagree too.
TEST_CASE("audit B: solutions a merge brought stay merged once its undo step is dropped",
          "[app][merge][changes][audit]") {
  Document a = burrs({0}, DocumentSettings{3});
  const Document b = burrs({1, 2});
  const MergePlan plan = planOf(a, b);
  const Result<MergeOutcome> done = a.applyMerge(b, plan, {});
  REQUIRE(done.has_value());
  REQUIRE(done->changed);
  const std::string head = "Merged from \xE2\x80\x9C" + std::string(kOther) + "\xE2\x80\x9D";
  {
    const std::vector<std::string> lines = changesOf(a);
    INFO(Catch::rangeToString(lines));
    REQUIRE(anyHas(lines, head));
  }
  // edits enough that the merge's step is no longer kept (undo depth 3)
  for (int i = 0; i < 4; i++) {
    REQUIRE(a.setNotes("note " + std::to_string(i)).has_value());
  }
  REQUIRE(a.history().undo.size() == 3);
  const std::vector<std::string> lines = changesOf(a);
  INFO(Catch::rangeToString(lines));
  CHECK(anyHas(lines, head));
  CHECK(anyHas(lines, "merged from " + std::string(kOther)));
  CHECK_FALSE(anyHas(lines, "found"));
}

// ---- B2 (stage 8, core): a rescue copy's base of version 2 refused -----------------------

// Stage 8 raised kChangeBaseVersion from 2 to 3 to carry the solutions
// merges brought; version 3 is version 2 with one more section (the merged
// ids) before "end". A rescue copy written by a build of main (which writes
// version 2; no release writes either) and reopened by this one loses its
// list of changes: "not known in detail". A text of version 2 is version 3
// with no merge in it, and can be read as such.
TEST_CASE("audit B: a rescue copy's base of version 2 is still read",
          "[app][merge][changes][audit]") {
  Document d = burrs({0, 1});
  REQUIRE(d.setNotes("a change no file has").has_value());
  const std::string v6 = d.changeBaseText();
  REQUIRE_FALSE(v6.empty());
  // version 2 as main writes it: the same text without the merged section,
  // the flag of version 4, the count of version 5 and the question of
  // version 6 ("0 0 0 0 " before "end": no merge here, nothing dropped as
  // the file opened, nothing for the first save to ask), its problems'
  // definitions hashed with their uids (version 4 leaves them out: decision
  // 0058's amendment of 2026-12-08)
  const std::size_t version = v6.find(' ') + 1;
  REQUIRE(v6.substr(version, 2) == std::to_string(kChangeBaseVersion) + " ");
  REQUIRE(v6.ends_with(" 0 0 0 0 end "));
  std::string v2 = v6.substr(0, version) + "2 " + v6.substr(version + 2);
  v2 = v2.substr(0, v2.size() - std::string("0 0 0 0 end ").size()) + "end ";
  std::vector<Id> shapes(d.shapeIds().size());
  std::vector<Id> colors(d.colorIds().size());
  std::vector<Id> rodSets(d.rodSetIds().size());
  std::iota(shapes.begin(), shapes.end(), Id{0});
  std::iota(colors.begin(), colors.end(), Id{0});
  std::iota(rodSets.begin(), rodSets.end(), Id{0});
  const ChangeIds names{shapes, colors, {}, rodSets};
  for (unsigned int p = 0; p < d.puzzle().getNumberOfProblems(); p++) {
    const Problem& problem = d.puzzle().getProblem(p);
    const std::string now = " " + std::to_string(problemNow(d.puzzle(), problem, p, names, nullptr,
                                                            true)
                                                     .digest.definition) +
                            " ";
    const std::string old = " " + std::to_string(problemNow(d.puzzle(), problem, p, names, nullptr,
                                                            true, true)
                                                     .digest.definition) +
                            " ";
    REQUIRE(now != old);
    const std::size_t at = v2.find(now);
    REQUIRE(at != std::string::npos);
    v2.replace(at, now.size(), old);
  }
  Result<Document> copy = Document::openBytes(d.saveBytes().value());
  REQUIRE(copy.has_value());
  CHECK(copy->adoptChangeBase(v2));
  CHECK(copy->unsavedChanges() == asRescued(d.unsavedChanges(), d, *copy));
}

// ---- B3 (stage 2, core; judged by audit B): mirror twins split between the files -----------

// SolidSixPieceBurrs was solved with mirror images kept; its solutions 1 and
// 2 are mirror twins. Neither list alone bears that out when the twins are
// split between the two files (savedSolutionKeys: one of the pair in each),
// so commonSymmetry of what each list bore out joined them and the default
// merge (union) kept one: a solution of B was lost, and the Solutions item
// said "the same 1 solution" of two files that hold different solutions.
// Together the two lists do bear it out (they hold a pair of twins), and
// keeping both is the side "nothing is lost by default" asks for.
TEST_CASE("audit B: mirror twins split between the two files are both kept",
          "[app][merge][audit]") {
  SECTION("A has solutions 0 and 1, B has 2") {
    Document a = burrs({0, 1});
    const Document b = burrs({2});
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    REQUIRE(a.applyMerge(b, plan, {}).has_value());
    CHECK(a.puzzle().getProblem(0).getNumberOfSavedSolutions() == 3);
  }
  SECTION("A has solution 1, B has 2") {
    Document a = burrs({1});
    const Document b = burrs({2});
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    CHECK(count(plan, MergeSection::Solutions, MergeStatus::Different) == 1);
    REQUIRE(a.applyMerge(b, plan, {}).has_value());
    CHECK(a.puzzle().getProblem(0).getNumberOfSavedSolutions() == 2);
  }
}

// The rule as the fix left it: the two lists are read together
// (commonSymmetry of the two lists' keys), so a solution here and its mirror
// image there are two solutions, as they are in one list. Merged again there
// is nothing left to do, though this puzzle's list now bears out alone what
// the two bore out together; the other way round gives the same list.
TEST_CASE("audit B: mirror twins split between the two files: merged again, and the other way "
          "round",
          "[app][merge][audit]") {
  for (const std::set<unsigned int>& here :
       {std::set<unsigned int>{1}, std::set<unsigned int>{0, 1}, std::set<unsigned int>{2}}) {
    const std::set<unsigned int> there = here.contains(2) ? std::set<unsigned int>{0, 1}
                                                          : std::set<unsigned int>{2};
    CAPTURE(here, there);
    const std::size_t both = here.size() + there.size();
    const auto saved = [](const Document& d) {
      return d.puzzle().getProblem(0).getNumberOfSavedSolutions();
    };
    Document a = burrs(here);
    const Document b = burrs(there);
    {
      const MergePlan plan = planOf(a, b);
      INFO(planText(plan));
      // nothing in common: the twins are two solutions
      for (const MergeItem& it : plan.items) {
        if (it.section == MergeSection::Solutions) {
          REQUIRE(it.solutions.has_value());
          CHECK(it.solutions->common == 0);
          CHECK(it.solutions->onlyA == here.size());
          CHECK(it.solutions->onlyB == there.size());
        }
      }
      REQUIRE(a.applyMerge(b, plan, {}).has_value());
    }
    CHECK(saved(a) == both);

    // merged again: every solution of the other file is here, nothing changes
    const MergePlan again = planOf(a, b);
    INFO(planText(again));
    for (const MergeItem& it : again.items) {
      if (it.section == MergeSection::Solutions) {
        REQUIRE(it.solutions.has_value());
        CHECK(it.solutions->onlyB == 0);
        CHECK(it.solutions->fullerB == 0);
        CHECK(it.solutions->common == there.size());
      } else {
        CHECK(it.status == MergeStatus::Equal);
      }
    }
    const std::uint64_t revision = a.revision();
    const std::size_t steps = a.history().undo.size();
    const Result<MergeOutcome> second = a.applyMerge(b, again, {});
    REQUIRE(second.has_value());
    CHECK_FALSE(second->changed);
    CHECK(a.revision() == revision);
    CHECK(a.history().undo.size() == steps);
    CHECK(saved(a) == both);

    // the other way round: the same list, but for its order
    Document back = burrs(there);
    const Document a0 = burrs(here);
    REQUIRE(back.applyMerge(a0, planOf(back, a0), {}).has_value());
    CHECK(saved(back) == both);
    const MergePlan across = planOf(a, back);
    INFO(planText(across));
    CHECK(allEqual(across));
    // and through a file
    const Document reopened = openBytes(bytesOf(a));
    CHECK(allEqual(planOf(a, reopened)));
  }
}

// ---- what the audit checked and found right ----------------------------------------------

// The question put to the audit: B's solutions 1 and 2 share a key under
// the symmetry a solve that drops mirror images uses. B's own list holds
// both, so it bears out mirror images kept, and the merge adds both.
TEST_CASE("audit B: two solutions of B that share a key without mirrors are both added",
          "[app][merge][audit]") {
  SECTION("A has solution 0") {
    Document a = burrs({0});
    const Document b = burrs({1, 2});
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    const Result<MergeOutcome> done = a.applyMerge(b, plan, {});
    REQUIRE(done.has_value());
    CHECK(a.puzzle().getProblem(0).getNumberOfSavedSolutions() == 3);
    CHECK(done->solutions.at(a.problemIds()[0]).size() == 2);
    const std::vector<std::string> lines = changesOf(a);
    INFO(Catch::rangeToString(lines));
    CHECK(anyHas(lines, "2 solutions merged from " + std::string(kOther)));
  }
  SECTION("A has none") {
    Document a = burrs({});
    const Document b = burrs({1, 2});
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    REQUIRE(a.applyMerge(b, plan, {}).has_value());
    CHECK(a.puzzle().getProblem(0).getNumberOfSavedSolutions() == 2);
  }
}
