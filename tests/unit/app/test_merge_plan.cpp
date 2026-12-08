// SPDX-License-Identifier: GPL-3.0-or-later
// The list of what differs between two puzzles (app/merge.h): the matching
// of each kind of part (pictures, colors, shapes by uid, content, role and
// place, rod sets, problems by uid, definition and place), every status of
// every section, the words of the details, and the dry run (needs pulled
// in, renames, replaces, the summary), on the change audit's fixtures
// edited in the test.
#include "app_test_helpers.h"
#include "../model/model_test_helpers.h"
#include "change_fixtures.h"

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
#include "shapelogic/solve/solve_session.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <regex>
#include <string>
#include <string_view>
#include <vector>

using namespace sl;
using namespace sl::app;
using namespace sl::test;

namespace {

constexpr const char* kOther = "Bob.xmpuzzle";

Document openBytes(const std::string& bytes) {
  Result<Document> d = Document::openBytes(bytes);
  REQUIRE(d.has_value());
  return std::move(*d);
}

std::string bytesOf(const Document& d) { return d.saveBytes().value(); }

// A saved file without its shapes' uids, its problems' kept: what a version
// before shape uids wrote.
std::string withoutShapeUids(const std::string& xml) {
  static const std::regex uid("(<voxel[^>]*?) uid=\"[0-9a-f]{16}\"");
  return std::regex_replace(xml, uid, "$1");
}

MergePlan planOf(const Document& a, const Document& b) {
  Result<MergePlan> plan = mergePlan(a, b, kOther);
  REQUIRE(plan.has_value());
  REQUIRE_FALSE(plan->refusal.has_value());
  REQUIRE(plan->data.size() == plan->items.size());
  for (std::size_t k = 0; k < plan->items.size(); k++) {
    REQUIRE(plan->items[k].key == k);
  }
  return std::move(*plan);
}

MergePreview previewOf(const MergePlan& plan, const MergeChoices& choices = {}) {
  Result<MergePreview> preview = mergePreview(plan, choices);
  REQUIRE(preview.has_value());
  return std::move(*preview);
}

// The plan as text, an item a line: its key, section and status, its
// subject, its detail, its choices (the default starred), its needs, its
// parent and its warnings.
std::string planText(const MergePlan& plan) {
  if (plan.refusal) {
    return "refused: " + *plan.refusal + "\n";
  }
  std::string out;
  for (const MergeItem& item : plan.items) {
    out += std::to_string(item.key) + " " + std::string(toString(item.section)) + " " +
           std::string(toString(item.status)) + " | " + item.subject + " | " + item.detail;
    if (!item.choices.empty()) {
      out += " |";
      for (const MergeChoice c : item.choices) {
        out += " " + std::string(toString(c)) + (c == item.choice ? "*" : "");
      }
    }
    if (!item.needs.empty()) {
      out += " | needs";
      for (const std::uint32_t n : item.needs) {
        out += " " + std::to_string(n);
      }
    }
    if (item.parent) {
      out += " | of " + std::to_string(*item.parent);
    }
    for (const std::string& w : item.warnings) {
      out += " | ! " + w;
    }
    out += "\n";
  }
  return out;
}

// The item of a section with this subject (the first), or of a part by its
// ids.
const MergeItem& item(const MergePlan& plan, MergeSection section, std::string_view subject) {
  for (const MergeItem& it : plan.items) {
    if (it.section == section && it.subject == subject) {
      return it;
    }
  }
  FAIL("no " << toString(section) << " item " << subject << " in\n" << planText(plan));
  return plan.items.front();
}

const MergeItem& itemOfA(const MergePlan& plan, MergeSection section, Id a) {
  for (const MergeItem& it : plan.items) {
    if (it.section == section && it.a == a) {
      return it;
    }
  }
  FAIL("no " << toString(section) << " item of A's " << a << " in\n" << planText(plan));
  return plan.items.front();
}

const MergeItem& itemOfB(const MergePlan& plan, MergeSection section, Id b) {
  for (const MergeItem& it : plan.items) {
    if (it.section == section && it.b == b) {
      return it;
    }
  }
  FAIL("no " << toString(section) << " item of B's " << b << " in\n" << planText(plan));
  return plan.items.front();
}

std::size_t count(const MergePlan& plan, MergeSection section, MergeStatus status) {
  return static_cast<std::size_t>(
      std::count_if(plan.items.begin(), plan.items.end(), [&](const MergeItem& it) {
        return it.section == section && it.status == status;
      }));
}

bool allEqual(const MergePlan& plan) {
  return std::all_of(plan.items.begin(), plan.items.end(), [](const MergeItem& it) {
    return it.status == MergeStatus::Equal && it.choices.empty() && it.needs.empty();
  });
}

// Fills the first `n` empty cells of a shape.
void fillEmpty(Document& d, Id shape, unsigned int n) {
  const Voxel& v = d.puzzle().getShape(d.shapeIndex(shape).value());
  std::vector<CellEdit> cells;
  for (unsigned int i = 0; i < v.getXYZ() && cells.size() < n; i++) {
    if (v.isEmpty(i)) {
      unsigned int x = 0;
      unsigned int y = 0;
      unsigned int z = 0;
      REQUIRE(v.indexToXYZ(i, &x, &y, &z));
      cells.push_back({static_cast<int>(x), static_cast<int>(y), static_cast<int>(z)});
    }
  }
  REQUIRE(cells.size() == n);
  REQUIRE(d.editCells(shape, CellTool::Fixed, 0, 0, cells).value() == n);
}

// The cube fixture with its ninth shape (which no problem uses) first, so
// that deleting it moves every other shape.
std::string extraFirst() {
  Document d = fixture(On::Cube);
  REQUIRE(d.moveShape(d.shapeIds()[8], 0).has_value());
  return bytesOf(d);
}

PlayGame game(const std::string& text, std::int64_t moves) { return PlayGame{text, moves, moves}; }

}  // namespace

TEST_CASE("merge plan: two copies of one file are the same in every part", "[app][merge]") {
  for (const On on : {On::Cube, On::ManySolutions, On::Sliding, On::Stacking, On::Tilted}) {
    const Document a = fixture(on);
    const Document b = fixture(on);
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    CHECK(allEqual(plan));
    CHECK(plan.revisionA == a.revision());
    CHECK(plan.otherName == kOther);
    // every part is there: nothing was missed
    CHECK(count(plan, MergeSection::Shapes, MergeStatus::Equal) == a.shapeIds().size());
    CHECK(count(plan, MergeSection::Colors, MergeStatus::Equal) == a.colorIds().size());
    CHECK(count(plan, MergeSection::Problems, MergeStatus::Equal) == a.problemIds().size());
    CHECK(count(plan, MergeSection::RodSets, MergeStatus::Equal) == a.rodSetIds().size());
    for (unsigned int j = 0; j < plan.maps.shapes.size(); j++) {
      CHECK(plan.maps.shapes[j] == j);
    }
    const MergePreview preview = previewOf(plan);
    CHECK(preview.summary == "Nothing to merge: Bob.xmpuzzle holds nothing this puzzle lacks.");
    CHECK(preview.pulledIn.empty());
    CHECK(preview.renames.empty());
    CHECK(preview.replaces.empty());
    CHECK(preview.differencesLeft == 0);
    CHECK(preview.added == MergePreview::Counts{});
    CHECK(preview.replaced == MergePreview::Counts{});
  }
}

TEST_CASE("merge plan: a shape deleted in one copy moves every place after it, and all still match",
          "[app][merge]") {
  const std::string base = extraFirst();
  // with the files' uids, and without (a file of a version before them:
  // matched by content alone)
  for (const bool uids : {true, false}) {
    Document a = openBytes(base);
    REQUIRE(a.deleteShape(a.shapeIds()[0]).has_value());
    const Document b = openBytes(uids ? base : withoutUids(base));
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));

    CHECK(count(plan, MergeSection::Shapes, MergeStatus::Equal) == 8);
    CHECK(count(plan, MergeSection::Shapes, MergeStatus::OnlyB) == 1);
    CHECK(plan.maps.shapes ==
          std::vector<unsigned int>{kNoPlace, 0, 1, 2, 3, 4, 5, 6, 7});
    const MergeItem& extra = itemOfB(plan, MergeSection::Shapes, b.shapeIds()[0]);
    CHECK(extra.status == MergeStatus::OnlyB);
    CHECK(extra.subject == "Shape S1");
    CHECK(extra.detail == "2\xC3\x97" "2\xC3\x97" "2, 2 cells");
    CHECK(extra.choices == std::vector<MergeChoice>{MergeChoice::Add, MergeChoice::Skip});
    CHECK(extra.choice == MergeChoice::Add);
    CHECK_FALSE(extra.a.has_value());
    // its cells' color is one both have: nothing it needs
    CHECK(extra.needs.empty());

    // the problems name their shapes by place: the same problems all the same
    CHECK(count(plan, MergeSection::Problems, MergeStatus::Equal) == 2);
    CHECK(count(plan, MergeSection::Solutions, MergeStatus::Equal) == 1);
    CHECK(previewOf(plan).summary == "Adds 1 shape.");
  }
}

TEST_CASE("merge plan: a shape edited in one copy is matched by its role in a problem",
          "[app][merge]") {
  const std::string base = extraFirst();
  const Document a = openBytes(base);
  // B, as a version before shape uids left it: the first shape gone (every
  // place moves), three cells of a piece filled
  Document edited = openBytes(base);
  REQUIRE(edited.deleteShape(edited.shapeIds()[0]).has_value());
  const unsigned int part = edited.puzzle().getProblem(0).getShapeIdOfPart(1);
  fillEmpty(edited, edited.shapeIds()[part], 3);
  const Document b = openBytes(withoutShapeUids(bytesOf(edited)));
  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));

  // neither content, place nor name pairs it: only that both are the second
  // piece of the problems the uid matched
  const MergeItem& shape = itemOfB(plan, MergeSection::Shapes, b.shapeIds()[part]);
  CHECK(shape.status == MergeStatus::Different);
  CHECK(shape.a == a.shapeIds()[part + 1]);
  CHECK(shape.detail == "3 cells differ");
  CHECK(shape.choices == std::vector<MergeChoice>{MergeChoice::KeepA, MergeChoice::TakeB,
                                                  MergeChoice::KeepBoth});
  CHECK(shape.choice == MergeChoice::KeepA);
  CHECK(plan.data[shape.key].contentDiffers);
  CHECK(count(plan, MergeSection::Shapes, MergeStatus::Equal) == 7);
  CHECK(count(plan, MergeSection::Shapes, MergeStatus::OnlyA) == 1);
  CHECK(count(plan, MergeSection::Shapes, MergeStatus::OnlyB) == 0);

  // the problems that use it differ through it, and their solutions stay
  // with the problem they were found for
  const MergeItem& problem = itemOfA(plan, MergeSection::Problems, a.problemIds()[0]);
  CHECK(problem.status == MergeStatus::Different);
  CHECK(problem.detail == "uses " + shape.subject + ", which differs");
  CHECK(problem.needs == std::vector<std::uint32_t>{shape.key});
  CHECK(plan.data[problem.key].contentDiffers);
  const MergeItem& solutions = itemOfA(plan, MergeSection::Solutions, a.problemIds()[0]);
  CHECK(solutions.status == MergeStatus::Different);
  CHECK(solutions.parent == problem.key);
  CHECK(solutions.choices.empty());
  CHECK_FALSE(solutions.solutions.has_value());
  CHECK(solutions.detail ==
        "here 1, there none: the problem differs, so they stay with the problem they were found "
        "for");
  CHECK(plan.solutionKeys.empty());

  // by default nothing of A changes
  const MergePreview preview = previewOf(plan);
  CHECK(preview.summary == "Changes nothing; leaves 3 differences as they are.");
  CHECK(preview.differencesLeft == 3);
}

TEST_CASE("merge plan: a shape renamed and a color changed leave the problems the same",
          "[app][merge]") {
  const Document a = fixture(On::Cube);
  Document b = fixture(On::Cube);
  REQUIRE(b.renameShape(b.shapeIds()[0], "Goal").has_value());
  REQUIRE(b.renameShape(b.shapeIds()[2], "Key").has_value());
  REQUIRE(b.setShapeWeight(b.shapeIds()[3], 5).has_value());
  REQUIRE(b.editColor(b.colorIds()[0], Rgb{0, 0, 255}).has_value());
  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));

  const MergeItem& result = itemOfA(plan, MergeSection::Shapes, a.shapeIds()[0]);
  CHECK(result.status == MergeStatus::Different);
  CHECK(result.subject == "Shape \xE2\x80\x9CResult\xE2\x80\x9D");
  CHECK(result.detail ==
        "renamed: \xE2\x80\x9CResult\xE2\x80\x9D here, \xE2\x80\x9CGoal\xE2\x80\x9D there");
  CHECK_FALSE(plan.data[result.key].contentDiffers);
  CHECK(itemOfA(plan, MergeSection::Shapes, a.shapeIds()[2]).detail ==
        "named \xE2\x80\x9CKey\xE2\x80\x9D there, not named here");
  CHECK(itemOfA(plan, MergeSection::Shapes, a.shapeIds()[3]).detail == "weight 1 here, 5 there");

  // a recolor keeps the place: the color differs, the shape whose cells
  // have it does not
  const MergeItem& color = itemOfA(plan, MergeSection::Colors, a.colorIds()[0]);
  CHECK(color.status == MergeStatus::Different);
  CHECK(color.subject == "Color C1");
  CHECK(color.detail == "#C80000 here, #0000FF there");
  CHECK(color.choices == std::vector<MergeChoice>{MergeChoice::KeepA, MergeChoice::TakeB});
  CHECK(color.b == b.colorIds()[0]);
  CHECK(itemOfA(plan, MergeSection::Colors, a.colorIds()[1]).status == MergeStatus::Equal);
  CHECK(itemOfA(plan, MergeSection::Shapes, a.shapeIds()[8]).status == MergeStatus::Equal);

  // a renamed piece is the same piece: the problems and their solutions are
  // the same
  CHECK(count(plan, MergeSection::Problems, MergeStatus::Equal) == 2);
  CHECK(count(plan, MergeSection::Solutions, MergeStatus::Equal) == 1);

  MergeChoices choices;
  choices.byItem[color.key] = MergeChoice::TakeB;
  choices.byItem[result.key] = MergeChoice::TakeB;
  const MergePreview preview = previewOf(plan, choices);
  CHECK(preview.summary == "Replaces 1 shape, 1 color; leaves 2 differences as they are.");
  // (no problem loses its counts: the cells are the same)
  CHECK(preview.replaces ==
        std::vector<std::string>{
            "Color C1 becomes #0000FF (it is #C80000 here)",
            "Shape \xE2\x80\x9CResult\xE2\x80\x9D is replaced by Bob.xmpuzzle\xE2\x80\x99s"});
}

TEST_CASE("merge plan: a color only one puzzle has changes no problem both have", "[app][merge]") {
  // a new color gives every problem a rule of its own (pieces of it may go
  // on cells of it): no cell of a shape both have is of that color
  const Document a = fixture(On::Cube);
  Document b = fixture(On::Cube);
  const Id color = b.addColor(Rgb{0, 128, 0}).value();
  REQUIRE(b.puzzle().getProblem(0).getColorConstraints() !=
          a.puzzle().getProblem(0).getColorConstraints());
  for (const bool swapped : {false, true}) {
    const MergePlan plan = swapped ? planOf(b, a) : planOf(a, b);
    INFO(planText(plan));
    CHECK(count(plan, MergeSection::Problems, MergeStatus::Equal) == 2);
    CHECK(count(plan, MergeSection::Solutions, MergeStatus::Equal) == 1);
    CHECK(count(plan, MergeSection::Colors, swapped ? MergeStatus::OnlyA : MergeStatus::OnlyB) ==
          1);
    CHECK(previewOf(plan).summary ==
          (swapped ? "Nothing to merge: Bob.xmpuzzle holds nothing this puzzle lacks."
                   : "Adds 1 color."));
  }
  const MergePlan plan = planOf(a, b);
  const MergeItem& item = itemOfB(plan, MergeSection::Colors, color);
  CHECK(item.subject == "Color C3");
  CHECK(item.detail == "#008000");
  CHECK(item.choices == std::vector<MergeChoice>{MergeChoice::Add, MergeChoice::Skip});
}

TEST_CASE("merge plan: several shapes alike pair in list order, those with equal names first",
          "[app][merge]") {
  // A: two twins of one piece, "Twin" then "Spare"
  Document a = fixture(On::Cube);
  const Id twin = a.duplicateShape(a.shapeIds()[2]).value();
  REQUIRE(a.renameShape(twin, "Twin").has_value());
  const Id spare = a.duplicateShape(a.shapeIds()[2]).value();
  REQUIRE(a.renameShape(spare, "Spare").has_value());

  SECTION("one of them in B, by its name") {
    // (no uids: a copy made by a version before them)
    Document made = fixture(On::Cube);
    const Id only = made.duplicateShape(made.shapeIds()[2]).value();
    REQUIRE(made.renameShape(only, "Spare").has_value());
    const Document b = openBytes(withoutShapeUids(bytesOf(made)));
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    // the piece itself is first of the three alike in A; B's "Spare" still
    // goes to A's
    CHECK(itemOfB(plan, MergeSection::Shapes, b.shapeIds()[9]).a == spare);
    CHECK(itemOfB(plan, MergeSection::Shapes, b.shapeIds()[9]).status == MergeStatus::Equal);
    CHECK(itemOfB(plan, MergeSection::Shapes, b.shapeIds()[2]).a == a.shapeIds()[2]);
    CHECK(itemOfA(plan, MergeSection::Shapes, twin).status == MergeStatus::OnlyA);
  }
  SECTION("two in B under other names, in list order") {
    Document made = fixture(On::Cube);
    REQUIRE(made.renameShape(made.duplicateShape(made.shapeIds()[2]).value(), "X").has_value());
    REQUIRE(made.renameShape(made.duplicateShape(made.shapeIds()[2]).value(), "Y").has_value());
    const Document b = openBytes(withoutShapeUids(bytesOf(made)));
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    CHECK(itemOfB(plan, MergeSection::Shapes, b.shapeIds()[9]).a == twin);
    CHECK(itemOfB(plan, MergeSection::Shapes, b.shapeIds()[10]).a == spare);
    CHECK(itemOfB(plan, MergeSection::Shapes, b.shapeIds()[9]).detail ==
          "renamed: \xE2\x80\x9CTwin\xE2\x80\x9D here, \xE2\x80\x9CX\xE2\x80\x9D there");
  }
}

TEST_CASE("merge plan: a shape edited, renamed and moved is still matched by its uid",
          "[app][merge]") {
  const Document a = fixture(On::Cube);
  Document b = fixture(On::Cube);
  const Id extra = b.shapeIds()[8];
  fillEmpty(b, extra, 2);
  REQUIRE(b.renameShape(extra, "Block").has_value());
  REQUIRE(b.moveShape(extra, 0).has_value());

  SECTION("with the uid") {
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    const MergeItem& shape = itemOfB(plan, MergeSection::Shapes, extra);
    CHECK(shape.a == a.shapeIds()[8]);
    CHECK(shape.status == MergeStatus::Different);
    CHECK(shape.detail ==
          "2 cells differ; named \xE2\x80\x9C" "Block\xE2\x80\x9D there, not named here");
    CHECK(count(plan, MergeSection::Shapes, MergeStatus::Equal) == 8);
    CHECK(plan.maps.shapes == std::vector<unsigned int>{8, 0, 1, 2, 3, 4, 5, 6, 7});
  }
  SECTION("without it, nothing says they are one shape") {
    const Document old = openBytes(withoutShapeUids(bytesOf(b)));
    const MergePlan plan = planOf(a, old);
    INFO(planText(plan));
    CHECK(itemOfB(plan, MergeSection::Shapes, old.shapeIds()[0]).status == MergeStatus::OnlyB);
    CHECK(itemOfA(plan, MergeSection::Shapes, a.shapeIds()[8]).status == MergeStatus::OnlyA);
    CHECK(count(plan, MergeSection::Shapes, MergeStatus::Equal) == 8);
  }
}

TEST_CASE("merge plan: uids made of a shape's place and content pair no two different shapes",
          "[app][merge][uid]") {
  // Two twins, alike in everything, behind a shape that one copy deleted in
  // a version before shape uids: each file's shapes get their uids from
  // their places and elements (io: giveShapeUids), so A's first twin and
  // B's second, both at place 9 of their files, get the same uid.
  Document made = fixture(On::Cube);
  const Id first = made.duplicateShape(made.shapeIds()[2]).value();
  REQUIRE(made.renameShape(first, "Twin").has_value());
  const Id second = made.duplicateShape(made.shapeIds()[2]).value();
  REQUIRE(made.renameShape(second, "Twin").has_value());
  const Document a = openBytes(withoutShapeUids(bytesOf(made)));
  REQUIRE(made.deleteShape(made.shapeIds()[8]).has_value());
  const Document b = openBytes(withoutShapeUids(bytesOf(made)));
  REQUIRE(a.puzzle().getShape(9).getUid() == b.puzzle().getShape(9).getUid());
  REQUIRE(a.puzzle().getShape(9).getUid() ==
          io::placeMadeShapeUid(a.puzzle().getShape(9), 9));

  // such a uid names no shape: the twins pair in list order, the first with
  // the first
  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));
  CHECK(plan.maps.shapes == std::vector<unsigned int>{0, 1, 2, 3, 4, 5, 6, 7, 9, 10});
  CHECK(count(plan, MergeSection::Shapes, MergeStatus::Equal) == 10);
  CHECK(itemOfA(plan, MergeSection::Shapes, a.shapeIds()[8]).status == MergeStatus::OnlyA);
}

TEST_CASE("merge plan: a picture is matched by its bytes, whatever its id", "[app][merge]") {
  const std::string first = pngHeader(8, 4);
  const std::string other = pngHeader(6, 6);
  // the sliding fixture's board and pieces, with the pictures given in
  // another order in B, so that the one both have has another id there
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
  const Document a = openBytes(make(false));
  // (no uids: two files made apart)
  const Document b = openBytes(withoutUids(make(true)));
  const auto idA = static_cast<unsigned int>(a.puzzle().getShape(2).getImage().id);
  const auto idB = static_cast<unsigned int>(b.puzzle().getShape(2).getImage().id);
  REQUIRE(idA != idB);

  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));
  CHECK(plan.maps.pictures == std::map<unsigned int, unsigned int>{{idB, idA}});
  // the domino shows the same picture in both: the same shape
  CHECK(itemOfA(plan, MergeSection::Shapes, a.shapeIds()[2]).status == MergeStatus::Equal);
  const MergeItem& both = item(plan, MergeSection::Pictures, "Picture 1");
  CHECK(both.status == MergeStatus::Equal);
  CHECK(both.a == idA);
  CHECK(both.b == idB);
  CHECK(both.detail == "29 bytes, shown by Shape S2");
  // B's other picture: only there, and it comes with the shape that shows it
  const MergeItem& only = itemOfB(plan, MergeSection::Pictures,
                                  static_cast<Id>(b.puzzle().getShape(1).getImage().id));
  CHECK(only.status == MergeStatus::OnlyB);
  CHECK(only.choices.empty());
  CHECK(only.detail == "29 bytes, shown by Shape S1: comes with it");
  const MergeItem& unit = itemOfA(plan, MergeSection::Shapes, a.shapeIds()[1]);
  CHECK(unit.status == MergeStatus::Different);
  CHECK(unit.detail == "picture changed");
  CHECK(unit.needs == std::vector<std::uint32_t>{only.key});

  // the other way round it is only here: it stays, nothing to choose
  const MergePlan back = planOf(b, a);
  const MergeItem& mine = itemOfA(back, MergeSection::Pictures,
                                  static_cast<Id>(b.puzzle().getShape(1).getImage().id));
  CHECK(mine.status == MergeStatus::OnlyA);
  CHECK(mine.detail == "29 bytes, shown by Shape S1");
  CHECK(mine.choices.empty());
  CHECK(previewOf(back).added == MergePreview::Counts{});

  // kept as A has it, the picture stays out; taken, it comes along
  CHECK(previewOf(plan).resolved.at(only.key) == MergeChoice::Skip);
  CHECK(previewOf(plan).added.pictures == 0);
  MergeChoices choices;
  choices.byItem[unit.key] = MergeChoice::TakeB;
  const MergePreview taken = previewOf(plan, choices);
  CHECK(taken.resolved.at(only.key) == MergeChoice::Add);
  CHECK(taken.summary == "Adds 1 picture; replaces 1 shape.");
}

TEST_CASE("merge plan: problems are matched by uid, then by definition, then by name and place",
          "[app][merge]") {
  const Document a = fixture(On::Cube);

  SECTION("by uid: renamed and moved, still the same problem") {
    Document b = fixture(On::Cube);
    REQUIRE(b.renameProblem(b.problemIds()[0], "Pelikan").has_value());
    REQUIRE(b.moveProblem(b.problemIds()[0], 1).has_value());
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    const MergeItem& problem = itemOfA(plan, MergeSection::Problems, a.problemIds()[0]);
    CHECK(problem.b == b.problemIds()[1]);
    CHECK(problem.status == MergeStatus::Different);
    CHECK(problem.detail ==
          "renamed: \xE2\x80\x9CProblem\xE2\x80\x9D here, \xE2\x80\x9CPelikan\xE2\x80\x9D there");
    CHECK(problem.choices == std::vector<MergeChoice>{MergeChoice::KeepA, MergeChoice::TakeB,
                                                      MergeChoice::KeepBoth});
    // the definition is the same: so are its solutions
    CHECK_FALSE(plan.data[problem.key].contentDiffers);
    CHECK(itemOfA(plan, MergeSection::Solutions, a.problemIds()[0]).status == MergeStatus::Equal);
    CHECK(itemOfA(plan, MergeSection::Problems, a.problemIds()[1]).status == MergeStatus::Equal);
  }
  SECTION("by definition: a file without uids whose problems changed places") {
    Document moved = fixture(On::Cube);
    REQUIRE(moved.moveProblem(moved.problemIds()[0], 1).has_value());
    const Document b = openBytes(withoutUids(bytesOf(moved)));
    REQUIRE(b.puzzle().getProblem(1).getUid() != a.puzzle().getProblem(0).getUid());
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    const MergeItem& problem = itemOfA(plan, MergeSection::Problems, a.problemIds()[0]);
    CHECK(problem.b == b.problemIds()[1]);
    CHECK(problem.status == MergeStatus::Equal);
    CHECK(problem.detail == "matched by content (the uids differ)");
    CHECK(itemOfA(plan, MergeSection::Problems, a.problemIds()[1]).b == b.problemIds()[0]);
    CHECK(itemOfA(plan, MergeSection::Solutions, a.problemIds()[0]).status == MergeStatus::Equal);
  }
  SECTION("by name and place: a file without uids, a piece count changed") {
    Document edited = fixture(On::Cube);
    const unsigned int part = edited.puzzle().getProblem(1).getShapeIdOfPart(2);
    REQUIRE(edited.setPieceCount(edited.problemIds()[1], edited.shapeIds()[part], 2, 2).has_value());
    const Document b = openBytes(withoutUids(bytesOf(edited)));
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    const MergeItem& problem = itemOfA(plan, MergeSection::Problems, a.problemIds()[1]);
    CHECK(problem.b == b.problemIds()[1]);
    CHECK(problem.status == MergeStatus::Different);
    CHECK(problem.detail == "pieces changed (S" + std::to_string(part + 1) + " 1 to 2)");
    CHECK(plan.data[problem.key].contentDiffers);
    // (the first problem, untouched, by its definition)
    CHECK(itemOfA(plan, MergeSection::Problems, a.problemIds()[0]).detail ==
          "matched by content (the uids differ)");
  }
}

TEST_CASE("merge plan: a problem paused before uids is matched by its definition",
          "[app][merge][sliding]") {
  // release v1.8.1 left this one paused: it has no uid, and keeps none
  const char* file = "tests/data/slide_paused_by_v1.8.1/cup_and_blocks.xmpuzzle";
  const Document a = std::move(Document::open(file).value());
  const Document b = std::move(Document::open(file).value());
  REQUIRE(a.puzzle().getProblem(0).getUid() == 0);
  REQUIRE(a.puzzle().getProblem(0).getSolveState() == ProblemState::Solving);
  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));
  const MergeItem& problem = itemOfA(plan, MergeSection::Problems, a.problemIds()[0]);
  CHECK(problem.b == b.problemIds()[0]);
  CHECK(problem.status == MergeStatus::Equal);
  CHECK(problem.detail == "matched by content (neither has a uid)");

  // paused in both: one position is kept, A's unless B's is chosen
  const MergeItem& paused = itemOfA(plan, MergeSection::PausedSolves, a.problemIds()[0]);
  REQUIRE(a.puzzle().getProblem(0).getSearchDepth() == 1);
  const std::string deep = "paused 1 move deep";
  CHECK(paused.status == MergeStatus::Different);
  CHECK(paused.parent == problem.key);
  CHECK(paused.detail == "here: " + deep + "; there: " + deep + "; one position is kept");
  CHECK(paused.choices == std::vector<MergeChoice>{MergeChoice::KeepA, MergeChoice::TakeB});
  CHECK(paused.choice == MergeChoice::KeepA);
  REQUIRE(paused.warnings.size() == 1);
  CHECK(paused.warnings.front() ==
        "Its levels are in the cache of the computer that ran it; to carry it on here, export it "
        "there (File \xE2\x96\xB8 Export \xE2\x96\xB8 Paused Solver State) and import it here.");
}

TEST_CASE("merge plan: two problems alike in every cell, each with its uid, are never crossed",
          "[app][merge]") {
  // the first problem and a copy of it (decision 0044's two boards)
  Document made = fixture(On::Cube);
  REQUIRE(made.deleteProblem(made.problemIds()[1]).has_value());
  const Id copy = made.duplicateProblem(made.problemIds()[0]).value();
  REQUIRE(made.renameProblem(copy, "Problem").has_value());
  const std::string base = bytesOf(made);
  const Document a = openBytes(base);
  // B lost the first: its only problem is the copy, which A's first equals
  // in everything but the uid
  Document b = openBytes(base);
  REQUIRE(b.deleteProblem(b.problemIds()[0]).has_value());
  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));
  CHECK(itemOfA(plan, MergeSection::Problems, a.problemIds()[0]).status == MergeStatus::OnlyA);
  const MergeItem& second = itemOfA(plan, MergeSection::Problems, a.problemIds()[1]);
  CHECK(second.b == b.problemIds()[0]);
  CHECK(second.status == MergeStatus::Equal);
  CHECK(second.detail.empty());
  // A's first keeps its solution to itself
  CHECK(count(plan, MergeSection::Solutions, MergeStatus::Equal) == 0);
  CHECK(previewOf(plan).added.solutions == 0);
}

TEST_CASE("merge plan: the solutions of a matched problem, by key", "[app][merge]") {
  // three solutions; A keeps the first two, B the last two
  Document a = fixture(On::ManySolutions);
  Document b = fixture(On::ManySolutions);
  const Id p = a.problemIds()[0];
  const auto id = [](const Document& d, unsigned int s) {
    return d.puzzle().getProblem(0).getSavedSolution(s).getId();
  };
  REQUIRE(a.deleteSolutions(p, SolutionsToDelete::One, id(a, 2)).has_value());
  REQUIRE(b.deleteSolutions(b.problemIds()[0], SolutionsToDelete::One, id(b, 0)).has_value());

  SECTION("some in common: united by default") {
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    const MergeItem& solutions = itemOfA(plan, MergeSection::Solutions, p);
    CHECK(solutions.status == MergeStatus::Different);
    CHECK(solutions.detail == "here 2, there 2; 1 in common");
    CHECK(solutions.solutions == MergeSolutionCounts{1, 1, 1, 0});
    CHECK(solutions.choices == std::vector<MergeChoice>{MergeChoice::Union, MergeChoice::KeepA,
                                                        MergeChoice::TakeB});
    CHECK(solutions.choice == MergeChoice::Union);
    REQUIRE(plan.solutionKeys.size() == 1);
    CHECK(plan.solutionKeys.front().item == solutions.key);
    CHECK(plan.solutionKeys.front().a.size() == 2);
    CHECK(plan.solutionKeys.front().b.size() == 2);
    CHECK(std::is_sorted(plan.solutionKeys.front().a.begin(), plan.solutionKeys.front().a.end()));

    CHECK(previewOf(plan).summary == "Adds 1 solution.");
    MergeChoices choices;
    choices.byItem[solutions.key] = MergeChoice::KeepA;
    CHECK(previewOf(plan, choices).summary == "Changes nothing; leaves 1 difference as it is.");
    choices.byItem[solutions.key] = MergeChoice::TakeB;
    const MergePreview taken = previewOf(plan, choices);
    CHECK(taken.summary == "Adds 1 solution; replaces 1 solution.");
    CHECK(taken.replaces ==
          std::vector<std::string>{
              "Problem P1: its 2 solutions here are replaced by Bob.xmpuzzle\xE2\x80\x99s 2"});
  }
  SECTION("none here: B's are added") {
    Document none = fixture(On::ManySolutions);
    REQUIRE(none.solveReset(none.problemIds()[0]).has_value());
    REQUIRE(none.puzzle().getProblem(0).getSolveState() == ProblemState::Unsolved);
    const MergePlan plan = planOf(none, b);
    INFO(planText(plan));
    const MergeItem& solutions = itemOfA(plan, MergeSection::Solutions, none.problemIds()[0]);
    CHECK(solutions.status == MergeStatus::OnlyB);
    CHECK(solutions.detail == "here none, there 2; solved there, not here");
    CHECK(solutions.choices == std::vector<MergeChoice>{MergeChoice::Add, MergeChoice::Skip});
    CHECK(previewOf(plan).summary == "Adds 2 solutions.");

    // and none there: A's stay, nothing to choose
    const MergePlan back = planOf(b, none);
    const MergeItem& mine = itemOfA(back, MergeSection::Solutions, b.problemIds()[0]);
    CHECK(mine.status == MergeStatus::OnlyA);
    CHECK(mine.detail == "here 2, there none; solved here, not there");
    CHECK(mine.choices.empty());
  }
}

TEST_CASE("merge plan: the Solver settings, the games and the notes", "[app][merge]") {
  Document a = fixture(On::Cube);
  Document b = fixture(On::Cube);
  const Id p1 = a.problemIds()[0];
  const Id p2 = a.problemIds()[1];

  SECTION("settings") {
    REQUIRE(a.setSolverOptions(p1, {{"keepMirrors", "0"}, {"threads", "4"}}).has_value());
    REQUIRE(b.setSolverOptions(b.problemIds()[0], {{"keepMirrors", "1"}, {"threads", "4"}})
                .has_value());
    REQUIRE(b.setSolverOptions(b.problemIds()[1], {{"dropDisassemblies", "1"}}).has_value());
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    const MergeItem& problem = itemOfA(plan, MergeSection::Problems, p1);
    CHECK(problem.status == MergeStatus::Different);
    CHECK(problem.detail == "Solver settings differ");
    const MergeItem& settings = itemOfA(plan, MergeSection::Settings, p1);
    CHECK(settings.status == MergeStatus::Different);
    CHECK(settings.parent == problem.key);
    CHECK(settings.detail == "Solver: keepMirrors: 0 here, 1 there");
    CHECK(settings.choices == std::vector<MergeChoice>{MergeChoice::KeepA, MergeChoice::TakeB});
    CHECK(itemOfA(plan, MergeSection::Settings, p2).detail ==
          "Solver: dropDisassemblies: not set here, 1 there");
    // the settings are no part of what the problem is: the solutions are
    // the same
    CHECK(itemOfA(plan, MergeSection::Solutions, p1).status == MergeStatus::Equal);
    MergeChoices choices;
    choices.byItem[settings.key] = MergeChoice::TakeB;
    const MergePreview preview = previewOf(plan, choices);
    CHECK(preview.summary ==
          "Replaces the Solver settings of 1 problem; leaves 3 differences as they are.");
    CHECK(preview.replaces ==
          std::vector<std::string>{"Problem \xE2\x80\x9CProblem\xE2\x80\x9D: the Solver settings "
                                   "here are replaced by Bob.xmpuzzle\xE2\x80\x99s"});
  }
  SECTION("games") {
    REQUIRE(a.setPlayState(p1, game("moves one", 34)).has_value());
    REQUIRE(b.setPlayState(b.problemIds()[0], game("moves two", 61)).has_value());
    REQUIRE(b.setPlayState(b.problemIds()[1], game("moves three", 1)).has_value());
    const MergePlan plan = planOf(a, b);
    INFO(planText(plan));
    const MergeItem& first = itemOfA(plan, MergeSection::Games, p1);
    CHECK(first.status == MergeStatus::Different);
    CHECK(first.detail == "here 34 moves, there 61 moves");
    CHECK(first.choices == std::vector<MergeChoice>{MergeChoice::KeepA, MergeChoice::TakeB});
    CHECK(first.choice == MergeChoice::KeepA);
    CHECK(first.parent == itemOfA(plan, MergeSection::Problems, p1).key);
    const MergeItem& second = itemOfA(plan, MergeSection::Games, p2);
    CHECK(second.status == MergeStatus::OnlyB);
    CHECK(second.detail == "there 1 move");
    CHECK(second.choices == std::vector<MergeChoice>{MergeChoice::Add, MergeChoice::Skip});
    // a game is no part of the problem
    CHECK(count(plan, MergeSection::Problems, MergeStatus::Equal) == 2);
    CHECK(previewOf(plan).summary == "Adds 1 game; leaves 1 difference as it is.");
    MergeChoices choices;
    choices.byItem[first.key] = MergeChoice::TakeB;
    CHECK(previewOf(plan, choices).replaces ==
          std::vector<std::string>{"Problem \xE2\x80\x9CProblem\xE2\x80\x9D: the game here (34 "
                                   "moves) is replaced by Bob.xmpuzzle\xE2\x80\x99s (61 moves)"});

    // the games the page holds stand in for the document's: the same game
    // as B's for the first problem, one only here for the second
    const std::vector<Document::PlayState> page = {{p1, game("moves two", 61), false},
                                                   {p2, game("mine", -1), false}};
    const MergePlan paged = mergePlan(a, b, kOther, &page).value();
    INFO(planText(paged));
    CHECK(itemOfA(paged, MergeSection::Games, p1).status == MergeStatus::Equal);
    CHECK(itemOfA(paged, MergeSection::Games, p1).detail == "the same game (61 moves)");
    CHECK(itemOfA(paged, MergeSection::Games, p2).status == MergeStatus::Different);
    CHECK(itemOfA(paged, MergeSection::Games, p2).detail == "here a game, there 1 move");
    // and one only here
    REQUIRE(b.setPlayState(b.problemIds()[1], std::nullopt).has_value());
    const MergePlan mine = mergePlan(a, b, kOther, &page).value();
    CHECK(itemOfA(mine, MergeSection::Games, p2).status == MergeStatus::OnlyA);
    CHECK(itemOfA(mine, MergeSection::Games, p2).detail == "here a game");
    CHECK(itemOfA(mine, MergeSection::Games, p2).choices.empty());
  }
  SECTION("notes") {
    // (the cube fixture has notes: the same in both)
    CHECK(item(planOf(a, b), MergeSection::Notes, "Notes").status == MergeStatus::Equal);
    CHECK(item(planOf(a, b), MergeSection::Notes, "Notes").detail == "the same");
    REQUIRE(b.setNotes("Bob's notes").has_value());
    const MergePlan plan = planOf(a, b);
    const MergeItem& notes = item(plan, MergeSection::Notes, "Notes");
    CHECK(notes.status == MergeStatus::Different);
    CHECK(notes.detail == "the texts differ");
    CHECK(notes.choices == std::vector<MergeChoice>{MergeChoice::KeepA, MergeChoice::TakeB,
                                                    MergeChoice::Join});
    CHECK(notes.choice == MergeChoice::KeepA);
    MergeChoices choices;
    choices.byItem[notes.key] = MergeChoice::Join;
    CHECK(previewOf(plan, choices).summary == "Adds the notes.");
    choices.byItem[notes.key] = MergeChoice::TakeB;
    CHECK(previewOf(plan, choices).summary == "Replaces the notes.");
    CHECK(previewOf(plan, choices).replaces ==
          std::vector<std::string>{"The notes are replaced by Bob.xmpuzzle\xE2\x80\x99s"});

    // notes only one of them has
    REQUIRE(a.setNotes("").has_value());
    const MergePlan only = planOf(a, b);
    CHECK(item(only, MergeSection::Notes, "Notes").status == MergeStatus::OnlyB);
    CHECK(item(only, MergeSection::Notes, "Notes").detail == "none here");
    CHECK(previewOf(only).summary == "Adds the notes.");
    const MergePlan back = planOf(b, a);
    CHECK(item(back, MergeSection::Notes, "Notes").status == MergeStatus::OnlyA);
    CHECK(item(back, MergeSection::Notes, "Notes").choices.empty());
    // and none in either: no item
    REQUIRE(b.setNotes("").has_value());
    CHECK(count(planOf(a, b), MergeSection::Notes, MergeStatus::Equal) == 0);
  }
}

TEST_CASE("merge plan: rod sets are matched by their rules, then by place",
          "[app][merge][stacking]") {
  const Document a = fixture(On::Stacking);
  Document b = fixture(On::Stacking);
  StackingEdits edits(b);
  stacking::RodSet rules = b.puzzle().getRodSet(0);
  rules.rodCount = 4;
  REQUIRE(edits.setRodSetRules(b.rodSetIds()[0], rules).has_value());
  REQUIRE(edits.addRodSet().has_value());
  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));
  const MergeItem& first = itemOfA(plan, MergeSection::RodSets, a.rodSetIds()[0]);
  CHECK(first.status == MergeStatus::Different);
  CHECK(first.subject == "Rod set \xE2\x80\x9CHanoi\xE2\x80\x9D");
  CHECK(first.detail == "rods 3 here, 4 there");
  CHECK(first.choices == std::vector<MergeChoice>{MergeChoice::KeepA, MergeChoice::TakeB,
                                                  MergeChoice::KeepBoth});
  CHECK(itemOfA(plan, MergeSection::RodSets, a.rodSetIds()[1]).status == MergeStatus::Equal);
  const MergeItem& added = itemOfB(plan, MergeSection::RodSets, b.rodSetIds()[2]);
  CHECK(added.status == MergeStatus::OnlyB);
  CHECK(added.choices == std::vector<MergeChoice>{MergeChoice::Add, MergeChoice::Skip});
  // the problem on the changed rod set differs through it
  const MergeItem& problem = itemOfA(plan, MergeSection::Problems, a.problemIds()[0]);
  CHECK(problem.status == MergeStatus::Different);
  CHECK(problem.needs == std::vector<std::uint32_t>{first.key});
  CHECK(itemOfA(plan, MergeSection::Problems, a.problemIds()[1]).status == MergeStatus::Equal);
  // and the other way round
  const MergePlan back = planOf(b, a);
  const MergeItem& mine = itemOfA(back, MergeSection::RodSets, b.rodSetIds()[2]);
  CHECK(mine.status == MergeStatus::OnlyA);
  CHECK(mine.choices.empty());
  CHECK(mine.detail == "3 rods");
}

TEST_CASE("merge plan: a solve paused in one of the two puzzles", "[app][merge]") {
  // the second problem of the cube fixture, left paused in B's file
  const std::string base = bytesOf(fixture(On::Cube));
  const std::size_t second = base.find("<problem", base.find("<problem") + 1);
  const std::size_t state = base.find(" state=\"0\"", second);
  REQUIRE(state != std::string::npos);
  std::string paused = base;
  paused.replace(state, 10, " state=\"1\" assemblies=\"12\" solutions=\"0\" time=\"3\"");
  const Document a = openBytes(base);
  const Document b = openBytes(paused);
  REQUIRE(b.puzzle().getProblem(1).getSolveState() == ProblemState::Solving);

  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));
  const MergeItem& there = itemOfA(plan, MergeSection::PausedSolves, a.problemIds()[1]);
  CHECK(there.status == MergeStatus::OnlyB);
  CHECK(there.subject == "Problem P2");
  CHECK(there.detail == "there: paused after 12 assemblies");
  CHECK(there.choices.empty());
  CHECK(there.parent == itemOfA(plan, MergeSection::Problems, a.problemIds()[1]).key);
  // an assembly puzzle's position is in its file
  CHECK(there.warnings ==
        std::vector<std::string>{
            "Its position is in the file: it is carried on here when its results are kept."});
  // what the solve left is B's alone: taken with its results
  const MergeItem& results = itemOfA(plan, MergeSection::Solutions, a.problemIds()[1]);
  CHECK(results.status == MergeStatus::OnlyB);
  CHECK(results.detail == "here none, there none");
  // paused is no part of what the problem is
  CHECK(itemOfA(plan, MergeSection::Problems, a.problemIds()[1]).status == MergeStatus::Equal);

  const MergePlan back = planOf(b, a);
  const MergeItem& here = itemOfA(back, MergeSection::PausedSolves, b.problemIds()[1]);
  CHECK(here.status == MergeStatus::OnlyA);
  CHECK(here.detail == "here: paused after 12 assemblies");
  CHECK(here.choices.empty());
  CHECK(here.warnings.empty());
}

TEST_CASE("merge plan: what the other file holds that this version does not read is told",
          "[app][merge]") {
  const std::string base = bytesOf(fixture(On::Cube));
  const std::size_t end = base.rfind("</puzzle>");
  REQUIRE(end != std::string::npos);
  std::string later = base;
  later.insert(end, "<later thing=\"1\"/>");
  const Document a = openBytes(base);
  const Document b = openBytes(later);
  const MergePlan plan = planOf(a, b);
  const MergeItem& other = item(plan, MergeSection::Other, "Other");
  CHECK(other.status == MergeStatus::Different);
  CHECK(other.choices.empty());
  CHECK(other.detail == "Bob.xmpuzzle has parts this version does not read, or other puzzle "
                        "attributes: not merged");
  // nothing of it is merged, and it is no difference a choice settles
  CHECK(previewOf(plan).summary ==
        "Nothing to merge: Bob.xmpuzzle holds nothing this puzzle lacks.");
  // the same in both: no item
  const MergePlan same = planOf(b, b);
  CHECK(std::ranges::none_of(same.items, [](const MergeItem& i) {
    return i.section == MergeSection::Other;
  }));
}

TEST_CASE("merge plan: puzzles on other grids, or with other trays, are refused",
          "[app][merge][tilted]") {
  const Document cube = fixture(On::Cube);
  const Document sliding = fixture(On::Sliding);
  const MergePlan grids = mergePlan(cube, sliding, kOther).value();
  REQUIRE(grids.refusal.has_value());
  CHECK(*grids.refusal == "This puzzle is on the bricks grid and Bob.xmpuzzle on the sliding "
                          "grid: only puzzles on the same grid can be merged");
  CHECK(grids.items.empty());
  const Result<MergePreview> preview = mergePreview(grids, {});
  REQUIRE_FALSE(preview.has_value());
  CHECK(preview.error().code == Errc::InvalidState);
  CHECK(preview.error().message == *grids.refusal);

  // a tilted puzzle is on the bricks grid too: its tray is what differs
  const Document tilted = fixture(On::Tilted);
  for (const auto& [a, b] : {std::pair{&cube, &tilted}, std::pair{&tilted, &cube}}) {
    const MergePlan trays = mergePlan(*a, *b, kOther).value();
    REQUIRE(trays.refusal.has_value());
    CHECK(*trays.refusal ==
          "The two puzzles have different trays: a Tilted Square puzzle has one");
    CHECK(trays.items.empty());
  }
}

TEST_CASE("merge plan: refused while either puzzle is being solved", "[app][merge]") {
  Document a = openFixture("SolidSixPieceBurrs.xmpuzzle");
  Document b = openFixture("SolidSixPieceBurrs.xmpuzzle");
  SolveOptions options;
  options.disassemble = true;
  options.threads = 1;
  REQUIRE(a.solveReset(a.problemIds()[0]).has_value());
  REQUIRE(a.solveStart(a.problemIds()[0], options).has_value());
  // (checked under the problem's lock: the run cannot end meanwhile)
  a.readProblem(0, [&](const Problem&) {
    REQUIRE(a.solving());
    const Result<MergePlan> into = mergePlan(a, b, kOther);
    REQUIRE_FALSE(into.has_value());
    CHECK(into.error().code == Errc::InvalidState);
    CHECK(into.error().message == "a problem is being solved: pause it first");
    const Result<MergePlan> from = mergePlan(b, a, kOther);
    REQUIRE_FALSE(from.has_value());
    CHECK(from.error().code == Errc::InvalidState);
  });
  REQUIRE(a.solveAbort(a.problemIds()[0]).has_value());
}

TEST_CASE("merge preview: what a chosen item needs is pulled in, and named", "[app][merge]") {
  Document a = fixture(On::Cube);
  Document b = fixture(On::Cube);
  REQUIRE(a.renameProblem(a.problemIds()[1], "Extra").has_value());
  REQUIRE(b.renameProblem(b.problemIds()[1], "Extra").has_value());
  // B: a third color, a shape "Rook" with a cell of it, a piece edited, and
  // a problem "Extra" (a name A uses) of the edited piece and the Rook
  const Id color = b.addColor(Rgb{0, 128, 0}).value();
  const Id rook = b.createShape(std::array<unsigned int, 3>{2, 1, 1}).value();
  REQUIRE(b.editCells(rook, CellTool::Fixed, color, 0, {{0, 0, 0}, {1, 0, 0}}).has_value());
  REQUIRE(b.renameShape(rook, "Rook").has_value());
  const Id piece3 = b.shapeIds()[2];
  fillEmpty(b, piece3, 1);
  const Id extra = b.createProblem().value();
  REQUIRE(b.renameProblem(extra, "Extra").has_value());
  REQUIRE(b.setResult(extra, b.shapeIds()[0]).has_value());
  REQUIRE(b.addPiece(extra, piece3).has_value());
  REQUIRE(b.addPiece(extra, rook).has_value());
  REQUIRE(b.setColorRule(extra, color, color, true).has_value());

  const MergePlan plan = planOf(a, b);
  INFO(planText(plan));
  const MergeItem& colorItem = itemOfB(plan, MergeSection::Colors, color);
  const MergeItem& rookItem = itemOfB(plan, MergeSection::Shapes, rook);
  const MergeItem& pieceItem = itemOfB(plan, MergeSection::Shapes, piece3);
  const MergeItem& problem = itemOfB(plan, MergeSection::Problems, extra);
  CHECK(colorItem.status == MergeStatus::OnlyB);
  CHECK(rookItem.status == MergeStatus::OnlyB);
  CHECK(rookItem.needs == std::vector<std::uint32_t>{colorItem.key});
  CHECK(pieceItem.status == MergeStatus::Different);
  CHECK(problem.status == MergeStatus::OnlyB);
  CHECK(problem.detail == "2 pieces, no solutions");
  // the color of its rule, the piece whose cells differ, the Rook; not the
  // result, which is the same in both
  CHECK(problem.needs ==
        std::vector<std::uint32_t>{colorItem.key, pieceItem.key, rookItem.key});

  SECTION("by default everything only B has is added, and B's piece beside A's") {
    const MergePreview preview = previewOf(plan);
    CHECK(preview.summary == "Adds 2 shapes, 1 color, 1 problem; leaves 2 differences as they are.");
    CHECK(preview.pulledIn == std::vector<std::uint32_t>{pieceItem.key});
    CHECK(preview.resolved.at(pieceItem.key) == MergeChoice::KeepBoth);
    CHECK(preview.renames ==
          std::vector<std::string>{
              "Problem \xE2\x80\x9C" "Extra\xE2\x80\x9D needs Bob.xmpuzzle\xE2\x80\x99s Shape S3: "
              "it is added beside this puzzle\xE2\x80\x99s",
              "Problem \xE2\x80\x9C" "Extra\xE2\x80\x9D of Bob.xmpuzzle is added as "
              "\xE2\x80\x9C" "Extra (Bob)\xE2\x80\x9D"});
    CHECK(preview.names ==
          std::map<std::uint32_t, std::string>{{problem.key, "Extra (Bob)"}});
    CHECK(preview.replaces.empty());
  }
  SECTION("the shape and the color left out are taken all the same") {
    MergeChoices choices;
    choices.byItem[colorItem.key] = MergeChoice::Skip;
    choices.byItem[rookItem.key] = MergeChoice::Skip;
    const MergePreview preview = previewOf(plan, choices);
    CHECK(preview.pulledIn ==
          std::vector<std::uint32_t>{colorItem.key, pieceItem.key, rookItem.key});
    CHECK(preview.resolved.at(colorItem.key) == MergeChoice::Add);
    CHECK(preview.resolved.at(rookItem.key) == MergeChoice::Add);
    CHECK(preview.added.shapes == 2);
    CHECK(preview.added.colors == 1);

    // without the problem nothing needs them
    choices.byItem[problem.key] = MergeChoice::Skip;
    const MergePreview none = previewOf(plan, choices);
    CHECK(none.pulledIn.empty());
    CHECK(none.summary == "Changes nothing; leaves 3 differences as they are.");
  }
  SECTION("B's piece taken in A's place: what follows is said") {
    MergeChoices choices;
    choices.byItem[pieceItem.key] = MergeChoice::TakeB;
    const MergePreview preview = previewOf(plan, choices);
    CHECK(preview.pulledIn.empty());
    CHECK(preview.summary ==
          "Adds 1 shape, 1 color, 1 problem; replaces 1 shape; leaves 2 differences as they are.");
    CHECK(preview.replaces ==
          std::vector<std::string>{
              "Shape S3 is replaced by Bob.xmpuzzle\xE2\x80\x99s",
              "Problem \xE2\x80\x9CProblem\xE2\x80\x9D uses Shape S3: its 1 solution stays, its "
              "counts go (as after any edit of the shape)",
              "Problem \xE2\x80\x9C" "Extra\xE2\x80\x9D uses Shape S3: it follows the shape as "
              "replaced"});
  }
  SECTION("a problem replaced by B's loses the solutions found for A's") {
    const MergeItem& first = itemOfA(plan, MergeSection::Problems, a.problemIds()[0]);
    REQUIRE(first.status == MergeStatus::Different);
    MergeChoices choices;
    choices.byItem[first.key] = MergeChoice::TakeB;
    choices.byItem[problem.key] = MergeChoice::Skip;
    const MergePreview preview = previewOf(plan, choices);
    // B's problem cannot do without B's piece
    CHECK(preview.pulledIn == std::vector<std::uint32_t>{pieceItem.key});
    CHECK(preview.replaced.problems == 1);
    CHECK(preview.replaced.solutions == 1);
    REQUIRE(preview.replaces.size() == 1);
    CHECK(preview.replaces.front() ==
          "Problem \xE2\x80\x9CProblem\xE2\x80\x9D is replaced by Bob.xmpuzzle\xE2\x80\x99s: its 1 "
          "solution here, found for the problem as it is here, goes");
  }
  SECTION("a choice the list does not offer is refused") {
    MergeChoices choices;
    choices.byItem[static_cast<std::uint32_t>(plan.items.size())] = MergeChoice::Add;
    Result<MergePreview> preview = mergePreview(plan, choices);
    REQUIRE_FALSE(preview.has_value());
    CHECK(preview.error().code == Errc::InvalidArgument);
    choices.byItem.clear();
    choices.byItem[rookItem.key] = MergeChoice::TakeB;
    preview = mergePreview(plan, choices);
    REQUIRE_FALSE(preview.has_value());
    CHECK(preview.error().code == Errc::InvalidArgument);
    CHECK(preview.error().message ==
          "Shape \xE2\x80\x9CRook\xE2\x80\x9D (item " + std::to_string(rookItem.key) +
              ") cannot be takeB");
    // an equal item has nothing to choose
    choices.byItem.clear();
    choices.byItem[itemOfA(plan, MergeSection::Shapes, a.shapeIds()[0]).key] = MergeChoice::KeepA;
    CHECK_FALSE(mergePreview(plan, choices).has_value());
  }
}

TEST_CASE("merge plan: a color past the most a puzzle holds cannot be taken, nor what needs it",
          "[app][merge]") {
  Document a = fixture(On::Cube);
  for (unsigned int c = a.puzzle().colorNumber(); c < Puzzle::kMaxColors; c++) {
    REQUIRE(a.addColor(Rgb{static_cast<std::uint8_t>(c), 1, 1}).has_value());
  }
  // B: one of A's colors gone, a new one in the last place, where A's last
  // color (which B has too) stands: it would be A's 64th
  Document b = openBytes(bytesOf(a));
  REQUIRE(b.deleteColor(b.colorIds()[2]).has_value());
  const Id color = b.addColor(Rgb{0, 128, 0}).value();
  const Id rook = b.createShape(std::array<unsigned int, 3>{1, 1, 1}).value();
  REQUIRE(b.editCells(rook, CellTool::Fixed, color, 0, {{0, 0, 0}}).has_value());
  const Id problem = b.createProblem().value();
  REQUIRE(b.addPiece(problem, rook).has_value());
  const MergePlan plan = planOf(a, b);

  const MergeItem& colorItem = itemOfB(plan, MergeSection::Colors, color);
  CHECK(colorItem.status == MergeStatus::OnlyB);
  CHECK(colorItem.choices.empty());
  CHECK(colorItem.choice == MergeChoice::Skip);
  CHECK(colorItem.warnings ==
        std::vector<std::string>{"does not fit: a puzzle has at most 63 colors"});
  const MergeItem& rookItem = itemOfB(plan, MergeSection::Shapes, rook);
  CHECK(rookItem.choices.empty());
  CHECK(rookItem.choice == MergeChoice::Skip);
  CHECK(rookItem.warnings ==
        std::vector<std::string>{"needs Color C63 of Bob.xmpuzzle, which does not fit"});
  const MergeItem& problemItem = itemOfB(plan, MergeSection::Problems, problem);
  CHECK(problemItem.choices.empty());
  CHECK(problemItem.warnings ==
        std::vector<std::string>{"needs Shape S10 of Bob.xmpuzzle, which cannot be taken"});
  // nothing is taken, and nothing can be made to
  CHECK(previewOf(plan).added == MergePreview::Counts{});
  MergeChoices choices;
  choices.byItem[problemItem.key] = MergeChoice::Add;
  CHECK(mergePreview(plan, choices).error().code == Errc::InvalidArgument);
}

TEST_CASE("merge plan: the words of every item, on the cube pair", "[app][merge]") {
  // Two people worked on copies of one file (the cube fixture: PelikanBurr
  // with a second problem). A kept the first problem's solution; B dropped
  // it, solved the second problem, named a piece and added a problem.
  const Document a = fixture(On::Cube);
  Document b = fixture(On::Cube);
  REQUIRE(b.solveReset(b.problemIds()[0]).has_value());
  SolveOptions options;
  options.disassemble = true;
  options.threads = 1;
  REQUIRE(b.solveStart(b.problemIds()[1], options).has_value());
  REQUIRE(b.solveWait(b.problemIds()[1]).has_value());
  (void)b.poll();
  REQUIRE(b.renameShape(b.shapeIds()[2], "Key").has_value());
  const Id added = b.createProblem().value();
  REQUIRE(b.renameProblem(added, "Two keys").has_value());
  REQUIRE(b.setResult(added, b.shapeIds()[0]).has_value());
  REQUIRE(b.setPieceCount(added, b.shapeIds()[2], 2, 2).has_value());
  REQUIRE(b.setNotes("Bob solved the second problem.").has_value());

  const MergePlan plan = planOf(a, b);
  CHECK(planText(plan) ==
        "0 colors equal | Color C1 | #C80000\n"
        "1 colors equal | Color C2 | #0000C8\n"
        "2 shapes equal | Shape \xE2\x80\x9CResult\xE2\x80\x9D | \n"
        "3 shapes equal | Shape \xE2\x80\x9C" "Cage\xE2\x80\x9D | \n"
        "4 shapes different | Shape S3 | named \xE2\x80\x9CKey\xE2\x80\x9D there, not named here"
        " | keepA* takeB keepBoth\n"
        "5 shapes equal | Shape S4 | \n"
        "6 shapes equal | Shape S5 | \n"
        "7 shapes equal | Shape S6 | \n"
        "8 shapes equal | Shape S7 | \n"
        "9 shapes equal | Shape S8 | \n"
        "10 shapes equal | Shape S9 | \n"
        "11 problems equal | Problem \xE2\x80\x9CProblem\xE2\x80\x9D | \n"
        "12 solutions onlyA | Problem \xE2\x80\x9CProblem\xE2\x80\x9D | here 1, there none; "
        "solved here, not there | of 11\n"
        "13 problems equal | Problem P2 | \n"
        "14 solutions onlyB | Problem P2 | here none, there 1; solved there, not here"
        " | add* skip | of 13\n"
        "15 problems onlyB | Problem \xE2\x80\x9CTwo keys\xE2\x80\x9D | 2 pieces, no solutions"
        " | add* skip\n"
        "16 notes different | Notes | the texts differ | keepA* takeB join\n");
  const MergePreview preview = previewOf(plan);
  CHECK(preview.summary ==
        "Adds 1 problem, 1 solution; leaves 2 differences as they are.");
  CHECK(preview.renames.empty());
  CHECK(preview.replaces.empty());
}
