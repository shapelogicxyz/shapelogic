// SPDX-License-Identifier: GPL-3.0-or-later
// What a file holds that this version does not read (decision 0008's kept
// XML) in a merge (decision 0058's amendment of 2026-12-08): no item of the
// list is about it; the user keeps A's or leaves it out, and keeps B's or
// leaves it out (MergeChoices::keepUnrecognizedA, keepUnrecognizedB: A's
// kept and B's left out by default); kept, B's goes where it stood, never
// twice; More info shows each file's (io::unrecognizedData). The fixture
// pair is tests/data/merge/unknown_{a,b}.xmpuzzle (README.md there).
#include "../scratch_dir.h"
#include "app_test_helpers.h"
#include "merge_test_helpers.h"

#include "shapelogic/app/document.h"
#include "shapelogic/app/merge.h"
#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <string>
#include <string_view>

using namespace sl;
using namespace sl::app;
using namespace sl::test;

namespace {

constexpr std::string_view kTextA =
    "<puzzle madeWith=\"Tool 3\">\n"
    "  <shapes>\n"
    "    <voxel name=\"Result\" shine=\"matte\"/> <!-- S1 -->\n"
    "  </shapes>\n"
    "  <problems>\n"
    "    <problem name=\"Pelikan 1\" rating=\"4\"/> <!-- P1 -->\n"
    "  </problems>\n"
    "  <laterTool version=\"3\">\n"
    "    <setting name=\"glow\">on</setting>\n"
    "  </laterTool>\n"
    "</puzzle>\n";

constexpr std::string_view kTextB =
    "<puzzle>\n"
    "  <shapes>\n"
    "    <voxel name=\"Box\" finish=\"gloss\"/> <!-- S2 -->\n"
    "  </shapes>\n"
    "  <problems>\n"
    "    <problem name=\"Pelikan 1\" rating=\"5\"> <!-- P1 -->\n"
    "      <hint text=\"corner first\"/>\n"
    "    </problem>\n"
    "    <problem name=\"Pelikan grouped\"> <!-- P3 -->\n"
    "      <hint text=\"group 1 first\"/>\n"
    "    </problem>\n"
    "  </problems>\n"
    "  <laterTool version=\"3\">\n"
    "    <setting name=\"glow\">on</setting>\n"
    "  </laterTool>\n"
    "  <printer model=\"Mk4\"/>\n"
    "</puzzle>\n";

Document openPair(const char* name) {
  Result<Document> d = Document::open(std::string("tests/data/merge/") + name);
  REQUIRE(d.has_value());
  return std::move(*d);
}

std::string textOf(const Document& d) { return io::writePuzzle(d.puzzle()); }

std::size_t occurrences(const std::string& text, std::string_view what) {
  std::size_t n = 0;
  for (std::size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + 1)) {
    n++;
  }
  return n;
}

// The merge with these boxes, checked as one undo step (undo gives back the
// bytes, redo the merged ones) or as no step at all.
MergeOutcome mergedWith(Document& a, const Document& b, bool keepA, bool keepB,
                        const MergeChoices& base = {}) {
  const MergePlan plan = planOf(a, b);
  MergeChoices choices = base;
  choices.keepUnrecognizedA = keepA;
  choices.keepUnrecognizedB = keepB;
  const std::string before = bytesOf(a);
  const std::size_t steps = a.history().undo.size();
  Result<MergeOutcome> done = a.applyMerge(b, plan, choices);
  INFO((done ? std::string() : done.error().message));
  REQUIRE(done.has_value());
  const std::string after = bytesOf(a);
  if (a.history().undo.size() == steps) {
    CHECK_FALSE(done->changed);
    CHECK(after == before);
    return *done;
  }
  REQUIRE(a.history().undo.size() == steps + 1);
  REQUIRE(a.undo().has_value());
  CHECK(bytesOf(a) == before);
  REQUIRE(a.redo().has_value());
  CHECK(bytesOf(a) == after);
  return *done;
}

std::string summaryWith(const Document& a, const Document& b, bool keepA, bool keepB) {
  MergeChoices choices;
  choices.keepUnrecognizedA = keepA;
  choices.keepUnrecognizedB = keepB;
  return previewOf(planOf(a, b), choices).summary;
}

}  // namespace

TEST_CASE("merge unrecognized: each file's data as More info shows it", "[merge]") {
  const Document a = openPair("unknown_a.xmpuzzle");
  const Document b = openPair("unknown_b.xmpuzzle");
  const MergePlan plan = planOf(a, b);
  CHECK(plan.unrecognizedA.pieces == 4);
  CHECK(plan.unrecognizedA.text == kTextA);
  CHECK(plan.unrecognizedB.pieces == 6);
  CHECK(plan.unrecognizedB.text == kTextB);
  // A lacks the shape's, the problem's element, the added problem's and
  // the printer: the problem's rating it has (its own value wins), and the
  // same laterTool
  CHECK(plan.unrecognizedB.fresh.size() == 4);
  // no item is about it
  for (const MergeItem& item : plan.items) {
    CHECK(item.section != MergeSection::Other);
  }

  // a file without any: no pieces, no text
  const Document plain = openPair("cube_a.xmpuzzle");
  const MergePlan none = planOf(plain, plain);
  CHECK(none.unrecognizedA.pieces == 0);
  CHECK(none.unrecognizedA.text.empty());
  CHECK(none.unrecognizedB.fresh.empty());
}

TEST_CASE("merge unrecognized: the boxes keep and leave out each file's", "[merge]") {
  Document a = openPair("unknown_a.xmpuzzle");
  const Document b = openPair("unknown_b.xmpuzzle");
  CHECK(summaryWith(a, b, true, false) == "Adds 1 problem, 1 solution; leaves 1 difference as it is.");

  SECTION("by default A's stays and B's is left out") {
    (void)mergedWith(a, b, true, false);
    const io::Unrecognized now = io::unrecognizedData(a.puzzle(), {}, {});
    CHECK(now.pieces == 4);
    const std::string text = textOf(a);
    CHECK(occurrences(text, "madeWith=\"Tool 3\"") == 1);
    CHECK(occurrences(text, "shine=\"matte\"") == 1);
    CHECK(occurrences(text, "rating=\"4\"") == 1);
    CHECK(occurrences(text, "<laterTool") == 1);
    CHECK(occurrences(text, "finish=") == 0);
    CHECK(occurrences(text, "<hint") == 0);
    CHECK(occurrences(text, "<printer") == 0);
  }

  SECTION("B's kept comes where it stood, none of it twice") {
    CHECK(summaryWith(a, b, true, true) ==
          "Adds 1 problem, 1 solution; keeps the unrecognized data of Bob.xmpuzzle; leaves 1 "
          "difference as it is.");
    (void)mergedWith(a, b, true, true);
    const std::string text = textOf(a);
    CHECK(occurrences(text, "madeWith=\"Tool 3\"") == 1);
    CHECK(occurrences(text, "<laterTool") == 1);
    CHECK(occurrences(text, "<printer model=\"Mk4\"/>") == 1);
    // the matched shape (the cage B renamed) and problem take in B's; A's
    // value of an attribute both have stays
    CHECK(occurrences(text, "finish=\"gloss\"") == 1);
    CHECK(occurrences(text, "rating=\"4\"") == 1);
    CHECK(occurrences(text, "rating=\"5\"") == 0);
    CHECK(occurrences(text, "<hint text=\"corner first\"/>") == 1);
    // and the problem added brings its own
    CHECK(occurrences(text, "<hint text=\"group 1 first\"/>") == 1);
    CHECK(io::unrecognizedData(a.puzzle(), {}, {}).pieces == 8);

    // again: nothing to bring, nothing to merge (the cage's name is still
    // A's)
    const MergePlan again = planOf(a, b);
    CHECK(again.unrecognizedB.fresh.empty());
    CHECK(summaryWith(a, b, true, true) == "Changes nothing; leaves 1 difference as it is.");
    CHECK_FALSE(mergedWith(a, b, true, true).changed);
  }

  SECTION("a part of B left out leaves out what it holds") {
    const MergePlan plan = planOf(a, b);
    const MergeItem& grouped = item(plan, MergeSection::Problems, "Problem \xE2\x80\x9CPelikan grouped\xE2\x80\x9D");
    MergeChoices skip;
    skip.byItem[grouped.key] = MergeChoice::Skip;
    (void)mergedWith(a, b, true, true, skip);
    const std::string text = textOf(a);
    CHECK(occurrences(text, "<hint text=\"group 1 first\"/>") == 0);
    CHECK(occurrences(text, "<hint text=\"corner first\"/>") == 1);
  }

  SECTION("A's left out goes, in the merge's step") {
    CHECK(summaryWith(a, b, false, false) ==
          "Adds 1 problem, 1 solution; leaves out the unrecognized data of this puzzle; leaves 1 "
          "difference as it is.");
    (void)mergedWith(a, b, false, false);
    CHECK(io::unrecognizedData(a.puzzle(), {}, {}).pieces == 0);
  }

  SECTION("A's left out and B's kept: B's alone") {
    (void)mergedWith(a, b, false, true);
    const std::string text = textOf(a);
    CHECK(occurrences(text, "madeWith=") == 0);
    CHECK(occurrences(text, "shine=") == 0);
    CHECK(occurrences(text, "rating=\"5\"") == 1);
    CHECK(occurrences(text, "<laterTool") == 1);
    CHECK(io::unrecognizedData(a.puzzle(), {}, {}).pieces == 6);
  }
}

TEST_CASE("merge unrecognized: saved and opened again, what was chosen and no more", "[merge]") {
  const ScratchDir dir("sl-merge-unrecognized");
  Document a = openPair("unknown_a.xmpuzzle");
  const Document b = openPair("unknown_b.xmpuzzle");
  (void)mergedWith(a, b, false, true);
  const std::string merged = io::unrecognizedData(a.puzzle(), {}, {}).text;
  REQUIRE(a.save(dir.path() / "merged.xmpuzzle").has_value());
  Result<Document> again = Document::open(dir.path() / "merged.xmpuzzle");
  REQUIRE(again.has_value());
  CHECK(io::unrecognizedData(again->puzzle(), {}, {}).text == merged);
  CHECK(bytesOf(*again) == bytesOf(a));
}

TEST_CASE("merge unrecognized: a merge that only brings B's makes its step", "[merge]") {
  // B: A as it is, but with a piece of its own; A: without any
  Document a = openPair("cube_a.xmpuzzle");
  std::string text = textOf(a);
  text.insert(text.find("</puzzle>"), "<printer model=\"Mk4\"/>\n");
  const Document b = openBytes(text);
  CHECK(summaryWith(a, b, true, false) ==
        "Nothing to merge: Bob.xmpuzzle holds nothing this puzzle lacks.");
  CHECK(summaryWith(a, b, true, true) == "Keeps the unrecognized data of Bob.xmpuzzle.");
  const MergeOutcome done = mergedWith(a, b, true, true);
  CHECK(done.changed);
  CHECK(occurrences(textOf(a), "<printer model=\"Mk4\"/>") == 1);
  // and leaving out A's, which has none, is nothing
  Document c = openPair("cube_a.xmpuzzle");
  CHECK(summaryWith(c, c, false, false) ==
        "Nothing to merge: Bob.xmpuzzle holds nothing this puzzle lacks.");
  CHECK_FALSE(mergedWith(c, c, false, false).changed);
}
