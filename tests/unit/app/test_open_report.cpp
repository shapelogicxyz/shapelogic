// SPDX-License-Identifier: GPL-3.0-or-later
// The open report as the document finishes it (Document::openReport, the
// file repairs plan, stage B): the repairs its constructor makes (the tray
// refitted or dropped, the sliding boards moved, the other tilts of a puzzle
// without a tray), the rule of the save on open (Document::saveOnOpen, one
// case for each row of the plan's "What opening does then"), the words of
// each repair, and that a file this version wrote has nothing to repair.
// Then the unsaved mark for what opening dropped or converted (stage C):
// each loss, a conversion and a BurrTools file leave the document dirty()
// from the open on and are listed (ChangeKind::Opened) until a save.

#include "../scratch_dir.h"
#include "change_fixtures.h"

#include "shapelogic/app/document.h"
#include "shapelogic/app/open_report.h"
#include "shapelogic/app/unsaved_changes.h"
#include "shapelogic/base/version.h"
#include "shapelogic/io/gzip_file.h"
#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/model/problem.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_tostring.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

using namespace sl;
using app::Document;
using io::FileOrigin;
using io::RepairClass;
using io::RepairKind;

namespace {

/// A uid as the file writes it, made of `n`.
std::string uid(unsigned int n) {
  std::array<char, 17> buf{};
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): 16 hex digits
  std::snprintf(buf.data(), buf.size(), "%016x", n + 0x100U);
  return buf.data();
}

/// A shape of x by y by z with a uid of its own (`n`; none for -1).
std::string voxel(int n, const std::string& attrs, unsigned int x, unsigned int y,
                  const std::string& cells, unsigned int z = 1) {
  return "<voxel x=\"" + std::to_string(x) + "\" y=\"" + std::to_string(y) + "\" z=\"" +
         std::to_string(z) + "\" type=\"0\"" +
         (n >= 0 ? " uid=\"" + uid(static_cast<unsigned int>(n)) + "\"" : std::string()) +
         (attrs.empty() ? "" : " " + attrs) + ">" + cells + "</voxel>";
}

/// A file of `version` on `grid`: `head` after the grid type, the shapes,
/// the problems.
std::string file(const std::string& version, const std::string& shapes,
                 const std::string& problems, int grid = 0, const std::string& head = "",
                 const std::string& puzzleAttrs = "") {
  return "<puzzle version=\"" + version + "\"" + puzzleAttrs + "><gridType type=\"" +
         std::to_string(grid) + "\"/>" + head + "<colors/><shapes>" + shapes +
         "</shapes><problems>" + problems + "</problems><comment/></puzzle>";
}

/// A problem (uid `n`, none for -1) whose piece is shape 1 and result shape 0.
std::string problem(int n, const std::string& inside = "") {
  return std::string("<problem") +
         (n >= 0 ? " uid=\"" + uid(static_cast<unsigned int>(n)) + "\"" : std::string()) +
         "><shapes><shape id=\"1\" count=\"1\"/></shapes><result id=\"0\"/>" + inside +
         "<bitmap/></problem>";
}

const std::string kTray =
    "<tray size=\"4\" over=\"1\" down=\"0\" allowance=\"0\" placement=\"best\" shiftX=\"0\" "
    "shiftY=\"0\"/>";

Document opened(const std::string& xml) {
  Result<Document> d = Document::openBytes(xml);
  if (!d) {
    FAIL("open failed: " << d.error().message);
  }
  return std::move(*d);
}

/// The repairs of a document opened from `xml`.
std::vector<io::Repair> repairsOf(const std::string& xml) { return opened(xml).openReport().repairs; }

/// Whether this build has a release to tell a newer file by (none: 0.0.0).
bool buildHasRelease() { return io::fileVersionFor(versionString()) != io::kFormatVersion; }

using Lines = std::vector<std::string>;

/// A document's list of changes, a line an entry: "subject: text".
Lines lines(const Document& d) {
  Lines out;
  for (const app::UnsavedChange& e : d.unsavedChanges().entries) {
    out.push_back(e.subject + ": " + e.text);
  }
  return out;
}

/// The list's entries of what opening dropped or converted, as lines.
Lines openedLines(const Document& d) {
  Lines out;
  for (const app::UnsavedChange& e : d.unsavedChanges().entries) {
    if (e.kind == app::ChangeKind::Opened) {
      CHECK(e.subject == "File");
      out.push_back(e.text);
    }
  }
  return out;
}

bool has(const Lines& all, const std::string& line) {
  return std::ranges::find(all, line) != all.end();
}

const std::string kBurrToolsLine =
    "From BurrTools (or ShapeLogic before 2.1): Save rewrites the file in ShapeLogic’s format";
const std::string kTrayLine =
    "Opened without its tray: a shape does not fit it (Save removes the tray from the file)";

/// A puzzle whose tray a shape does not fit, one with results at other tilts
/// and no tray, and one with a tray on another grid than bricks.
std::string thickFile() {
  return file("1.0.0", voxel(0, "", 1, 1, "#") + voxel(1, "", 1, 1, "##", 2), "", 0, kTray);
}
std::string tiltsFile() {
  const std::string tilt =
      "<otherTilts><tilt down=\"0\" over=\"1\" boards=\"1\" tried=\"1\" assemblies=\"0\" "
      "atLeast=\"0\" finished=\"1\"/></otherTilts>";
  return file("1.0.0", voxel(0, "", 2, 1, "##") + voxel(1, "", 1, 1, "#"),
              problem(50, tilt) + problem(51, tilt) + problem(52));
}
std::string hexagonTrayFile() {
  return file("1.0.0", voxel(0, "", 2, 1, "##") + voxel(1, "", 1, 1, "#"), problem(50), 7, kTray);
}
/// What BurrTools writes: no release named, no uid.
std::string burrToolsFile() {
  return file("2", voxel(-1, "", 2, 1, "##") + voxel(-1, "", 1, 1, "#"), problem(-1));
}

/// A document unsaved by what opening dropped or converted alone: dirty and
/// listed as `opened`; an edit undone leaves both; a save clears both, and
/// the file it wrote opens clean.
void unsavedUntilSaved(Document d, const Lines& opened) {
  REQUIRE_FALSE(opened.empty());
  CHECK(d.dirty());
  CHECK_FALSE(d.saveOnOpen());
  CHECK(openedLines(d) == opened);
  {
    const app::UnsavedChanges list = d.unsavedChanges();
    CHECK(list.dirty);
    CHECK_FALSE(list.sameAsSaved);
    CHECK(list.origin == app::ChangeOrigin::Opened);
  }
  const Lines before = lines(d);
  // no undo makes it clean: nothing it did is a step
  CHECK(d.history().undo.empty());
  REQUIRE(d.setNotes("edited").has_value());
  CHECK(d.dirty());
  CHECK(has(lines(d), "Notes: changed"));
  CHECK(openedLines(d) == opened);
  REQUIRE(d.undo().has_value());
  CHECK(d.dirty());
  CHECK(lines(d) == before);
  CHECK_FALSE(d.unsavedChanges().sameAsSaved);
  // a save that fails leaves it
  const test::ScratchDir dir("sl-open-dirty");
  CHECK_FALSE(d.save(dir.path() / "no such folder" / "saved.xmpuzzle").has_value());
  CHECK(d.dirty());
  CHECK(lines(d) == before);
  // the bytes written for a copy neither
  REQUIRE(d.saveBytes().has_value());
  CHECK(d.dirty());
  // a save clears both
  const std::filesystem::path saved = dir.path() / "saved.xmpuzzle";
  REQUIRE(d.save(saved).has_value());
  CHECK_FALSE(d.dirty());
  CHECK(d.openedChanges().empty());
  CHECK(d.unsavedChanges() == app::UnsavedChanges{});
  // and an undo after it does not bring it back
  REQUIRE(d.setNotes("after").has_value());
  REQUIRE(d.undo().has_value());
  CHECK_FALSE(d.dirty());
  // the file as saved has nothing dropped or converted
  Result<Document> again = Document::open(saved);
  REQUIRE(again.has_value());
  CHECK_FALSE(again->dirty());
  CHECK(again->unsavedChanges() == app::UnsavedChanges{});
}

}  // namespace

TEST_CASE("open report: the document's own repairs", "[app][document][repairs]") {
  using List = std::vector<io::Repair>;
  // a tilted puzzle whose board is not the tray's: the board filled, the
  // piece moved onto its grid
  const Document refit =
      opened(file("1.0.0", voxel(0, "", 2, 2, "####") + voxel(1, "", 2, 1, "##"), "", 0, kTray));
  REQUIRE(refit.tilted());
  CHECK(refit.openReport().repairs == List{{RepairKind::TrayRefit, 2}});
  CHECK(io::repairClass(RepairKind::TrayRefit) == RepairClass::Cleanup);
  // no shapes: the board is added
  CHECK(repairsOf(file("1.0.0", "", "", 0, kTray)) == List{{RepairKind::TrayRefit, 1}});
  // a new Tilted Square puzzle needs nothing
  CHECK(Document::newTilted(*refit.puzzle().tray()).value().openReport().repairs.empty());
  // and the refitted one saved and opened again neither
  CHECK(repairsOf(refit.saveBytes().value()).empty());

  // a shape that cannot lie on the board: the tray dropped, the notice told
  const Document thick =
      opened(file("1.0.0", voxel(0, "", 1, 1, "#") + voxel(1, "", 1, 1, "##", 2), "", 0, kTray));
  CHECK_FALSE(thick.tilted());
  CHECK(thick.openReport().repairs == List{{RepairKind::TrayDropped, 1}});
  CHECK_FALSE(thick.openNotice().empty());
  CHECK(io::repairClass(RepairKind::TrayDropped) == RepairClass::Loss);

  // a sliding board below a piece moves above it, its marks following
  const std::string marks = " slideMarks=\"problem\"";
  const Document raised = opened(file(
      "1.0.0", voxel(0, "", 1, 1, "#") + voxel(1, "name=\"sg:1:\"", 2, 1, "+#"),
      "<problem uid=\"" + uid(50) +
          "\"><shapes><shape id=\"0\" count=\"1\"/></shapes><result id=\"1\"/>"
          "<slideMarks start=\"1\"/><bitmap/></problem>",
      5, "", marks));
  CHECK(raised.openReport().repairs == List{{RepairKind::BoardsMoved, 1}});
  CHECK(raised.puzzle().getProblem(0).slideMarks().start(0) == 2);
  CHECK(io::repairClass(RepairKind::BoardsMoved) == RepairClass::Cleanup);

  // a board after 255 pieces: moving above them takes the 255th past the
  // last place a mark reaches, and its start goes
  std::string pieces;
  for (int i = 0; i < 255; i++) {
    pieces += voxel(i, "", 1, 1, "#");
  }
  const Document past = opened(
      file("1.0.0", pieces + voxel(255, "name=\"sg:1:\"", 1, 1, "+"),
           "<problem uid=\"" + uid(500) +
               "\"><shapes/><result id=\"255\"/><slideMarks start=\"255\"/><bitmap/></problem>",
           5, "", marks));
  CHECK(past.openReport().repairs ==
        List{{RepairKind::BoardsMoved, 1}, {RepairKind::SlideMarksLost, 1}});
  CHECK(past.puzzle().getProblem(0).slideMarks().empty());
  CHECK(io::repairClass(RepairKind::SlideMarksLost) == RepairClass::Loss);

  // results at other tilts in a puzzle without a tray (a file edited by
  // hand): the reader keeps them, the document drops them
  const std::string tilt =
      "<otherTilts><tilt down=\"0\" over=\"1\" boards=\"1\" tried=\"1\" assemblies=\"0\" "
      "atLeast=\"0\" finished=\"1\"/></otherTilts>";
  const std::string twoTilted = file("1.0.0", voxel(0, "", 2, 1, "##") + voxel(1, "", 1, 1, "#"),
                                     problem(50, tilt) + problem(51, tilt) + problem(52));
  io::LoadReport read;
  REQUIRE(io::parsePuzzle(twoTilted, &read).has_value());
  CHECK(read.repairs.empty());
  const Document cleared = opened(twoTilted);
  CHECK(cleared.openReport().repairs == List{{RepairKind::OtherTiltsCleared, 2}});
  CHECK(cleared.puzzle().getProblem(0).otherTilts().empty());
  CHECK(io::repairClass(RepairKind::OtherTiltsCleared) == RepairClass::Loss);

  // the reader's repairs and the document's in one report, in RepairKind's
  // order
  const Document both = opened(
      file("1.0.0", voxel(-1, "", 2, 2, "####") + voxel(1, "", 2, 1, "##"), "", 0, kTray));
  CHECK(both.openReport().repairs ==
        List{{RepairKind::ShapeUids, 1}, {RepairKind::TrayRefit, 2}});
}

TEST_CASE("open report: what opening does then (saveOnOpen)", "[app][document][repairs]") {
  const std::string shapes = voxel(0, "", 2, 1, "##") + voxel(1, "", 1, 1, "#");
  const std::string noShapeUid = voxel(-1, "", 2, 1, "##") + voxel(1, "", 1, 1, "#");
  // a loss: an attribute this version does not know and does not keep
  const auto lossy = [](const std::string& xml) {
    std::string out = xml;
    out.replace(out.find("<gridType type=\"0\"/>"), 20, "<gridType type=\"0\" later=\"1\"/>");
    return out;
  };

  // current or an older ShapeLogic, nothing to repair: as before
  const Document current = opened(file("1.0.0", shapes, problem(50)));
  CHECK(current.openReport().origin == FileOrigin::Current);
  CHECK(current.openReport().repairs.empty());
  CHECK_FALSE(current.saveOnOpen());
  const Document older = opened(file("2", shapes, problem(50)));
  CHECK(older.openReport().origin == FileOrigin::OlderShapeLogic);
  CHECK(older.openReport().repairs.empty());
  CHECK_FALSE(older.saveOnOpen());

  // cleanups alone: saved on open
  const Document fixCurrent = opened(file("1.0.0", noShapeUid, problem(50)));
  CHECK(fixCurrent.openReport().repairs == std::vector<io::Repair>{{RepairKind::ShapeUids, 1}});
  CHECK(fixCurrent.saveOnOpen());
  const Document fixOlder = opened(file("2", noShapeUid, problem(50)));
  CHECK(fixOlder.openReport().origin == FileOrigin::OlderShapeLogic);
  CHECK(fixOlder.saveOnOpen());
  CHECK_FALSE(fixOlder.dirty());

  // a loss, alone or beside cleanups, in the reader or the document: never
  CHECK_FALSE(opened(lossy(file("1.0.0", shapes, problem(50)))).saveOnOpen());
  const Document lossAndFix = opened(lossy(file("2", noShapeUid, problem(50))));
  CHECK(lossAndFix.openReport().has(RepairClass::Loss));
  CHECK(lossAndFix.openReport().has(RepairClass::Cleanup));
  CHECK_FALSE(lossAndFix.saveOnOpen());
  CHECK_FALSE(
      opened(file("1.0.0", voxel(0, "", 1, 1, "#") + voxel(1, "", 1, 1, "##", 2), "", 0, kTray))
          .saveOnOpen());

  // BurrTools (no release named, none of ShapeLogic's marks): never, with a
  // cleanup or none
  const Document burr = opened(file("2", voxel(-1, "", 2, 1, "##") + voxel(-1, "", 1, 1, "#"),
                                    problem(-1)));
  CHECK(burr.openReport().origin == FileOrigin::BurrTools);
  CHECK_FALSE(burr.openReport().repairs.empty());
  CHECK_FALSE(burr.openReport().has(RepairClass::Loss));
  CHECK_FALSE(burr.saveOnOpen());
  CHECK_FALSE(opened(file("2", "", "")).saveOnOpen());

  // newer: never (a build without a release tells no file newer)
  const Document newer = opened(file("9.0.0", noShapeUid, problem(50)));
  CHECK(newer.openReport().version == "9.0.0");
  if (buildHasRelease()) {
    CHECK(newer.openReport().origin == FileOrigin::Newer);
    CHECK_FALSE(newer.saveOnOpen());
  }

  // a conversion (BurrTools' layout in a file with a mark of ours): never
  const Document converted = opened(file(
      "2", voxel(0, "name=\"sg:1:\"", 2, 1, "#2+") + voxel(1, "", 1, 1, "#2"), problem(50), 5));
  CHECK(converted.openReport().origin == FileOrigin::OlderShapeLogic);
  CHECK(converted.openReport().has(RepairClass::Conversion));
  CHECK_FALSE(converted.saveOnOpen());

  // the rule itself, for every origin
  for (const FileOrigin origin : {FileOrigin::Current, FileOrigin::Newer,
                                  FileOrigin::OlderShapeLogic, FileOrigin::BurrTools}) {
    io::LoadReport r;
    r.origin = origin;
    CHECK_FALSE(app::savesOnOpen(r));
    r.add(RepairKind::ProblemUids);
    const bool ours = origin == FileOrigin::Current || origin == FileOrigin::OlderShapeLogic;
    CHECK(app::savesOnOpen(r) == ours);
    io::LoadReport conversion = r;
    conversion.add(RepairKind::SlideColorStarts);
    CHECK_FALSE(app::savesOnOpen(conversion));
    r.add(RepairKind::UnknownDropped);
    CHECK_FALSE(app::savesOnOpen(r));
  }

  // not the file's own: a rescue copy reopened (with its base or without),
  // a document that stands for another file or none
  {
    Document d = opened(file("1.0.0", noShapeUid, problem(50)));
    REQUIRE(d.saveOnOpen());
    d.markUnsaved();
    CHECK_FALSE(d.saveOnOpen());
  }
  {
    const Document source = opened(file("1.0.0", noShapeUid, problem(50)));
    Document d = opened(file("1.0.0", noShapeUid, problem(50)));
    (void)d.adoptChangeBase(source.changeBaseText());
    CHECK_FALSE(d.saveOnOpen());
  }
  {
    Document d = opened(file("1.0.0", noShapeUid, problem(50)));
    d.openedAsCopy();
    CHECK_FALSE(d.saveOnOpen());
    // what opening found stays
    CHECK(d.openReport().repairs == std::vector<io::Repair>{{RepairKind::ShapeUids, 1}});
  }
  // saved: false, the report as opening found it
  {
    Document d = opened(file("1.0.0", noShapeUid, problem(50)));
    const test::ScratchDir dir("sl-open-report");
    REQUIRE(d.save(dir.path() / "saved.xmpuzzle").has_value());
    CHECK_FALSE(d.saveOnOpen());
    CHECK(d.openReport().repairs == std::vector<io::Repair>{{RepairKind::ShapeUids, 1}});
  }
  // no file read: a new puzzle, a conversion, an import
  CHECK_FALSE(Document(GridKind::Bricks).saveOnOpen());
  CHECK(Document(GridKind::Bricks).openReport().origin == FileOrigin::Current);
  CHECK(Document(GridKind::Bricks).openReport().version.empty());
  CHECK_FALSE(fixCurrent.convertGrid(GridKind::Rhombic).value().saveOnOpen());
  const Result<Document> imported = Document::importBytes(
      app::ImportFormat::PuzzleSolver3D, "PIECE 1 1 1\nX\nRESULT 1 1 1\nX\n");
  if (imported) {
    CHECK_FALSE(imported->saveOnOpen());
  }
}

// ---- the unsaved mark for what opening dropped or converted (stage C) -----------------

TEST_CASE("open report: a loss leaves the document unsaved, and listed, until a save",
          "[app][document][repairs][changes]") {
  SECTION("a tray a shape does not fit") {
    const Document d = opened(thickFile());
    REQUIRE_FALSE(d.tilted());
    // the base is the file's, tray and all: the list says the tray goes too
    CHECK(lines(d) == Lines{"File: " + kTrayLine, "Tray: removed"});
    const app::UnsavedChange first = d.unsavedChanges().entries.at(0);
    CHECK(first.kind == app::ChangeKind::Opened);
    CHECK(first.severity == app::ChangeSeverity::Removed);
    unsavedUntilSaved(opened(thickFile()), {kTrayLine});
  }
  SECTION("results at other tilts without a tray") {
    const Document d = opened(tiltsFile());
    const std::string removed =
        "results at the other tilts removed (Save removes them from the file)";
    CHECK(lines(d) ==
          Lines{"File: Results at the other tilts of 2 problems dropped: the puzzle has no tray "
                "(Save removes them from the file)",
                "Problem P1: " + removed, "Problem P2: " + removed});
    unsavedUntilSaved(opened(tiltsFile()),
                      {"Results at the other tilts of 2 problems dropped: the puzzle has no "
                       "tray (Save removes them from the file)"});
  }
  SECTION("a tray dropped, and the other tilts with it") {
    const std::string tilt =
        "<otherTilts><tilt down=\"0\" over=\"1\" boards=\"1\" tried=\"1\" assemblies=\"0\" "
        "atLeast=\"0\" finished=\"1\"/></otherTilts>";
    const std::string both =
        file("1.0.0", voxel(0, "", 1, 1, "#") + voxel(1, "", 1, 1, "##", 2), problem(50, tilt),
             0, kTray);
    const Document d = opened(both);
    CHECK(d.openReport().repairs == std::vector<io::Repair>{{RepairKind::TrayDropped, 1},
                                                            {RepairKind::OtherTiltsCleared, 1}});
    CHECK(d.puzzle().getProblem(0).otherTilts().empty());
    const Lines all = lines(d);
    CHECK(has(all, "File: " + kTrayLine));
    CHECK(has(all, "Tray: removed"));
    CHECK(has(all, "Problem P1: results at the other tilts removed (Save removes them from the "
                   "file)"));
    unsavedUntilSaved(opened(both),
                      {kTrayLine, "Results at the other tilts of 1 problem dropped: the puzzle "
                                  "has no tray (Save removes them from the file)"});
  }
  SECTION("a tray on hexagons") {
    // (the reader drops it: no base holds it, the entry alone tells it)
    const Document d = opened(hexagonTrayFile());
    CHECK(d.openReport().repairs == std::vector<io::Repair>{{RepairKind::TrayOffGrid, 1}});
    CHECK(lines(d) == Lines{"File: Tilted tray dropped: only a Brick puzzle has one (Save "
                            "removes it from the file)"});
    unsavedUntilSaved(opened(hexagonTrayFile()),
                      {"Tilted tray dropped: only a Brick puzzle has one (Save removes it from "
                       "the file)"});
  }
  SECTION("data this version does not know") {
    std::string xml = file("1.0.0", voxel(0, "", 2, 1, "##") + voxel(1, "", 1, 1, "#"),
                           problem(50));
    xml.replace(xml.find("<gridType type=\"0\"/>"), 20, "<gridType type=\"0\" later=\"1\"/>");
    unsavedUntilSaved(opened(xml), {"1 piece of data this version does not know dropped (Save "
                                    "removes it from the file)"});
  }
  SECTION("the starts of a piece moved past the 255th place") {
    std::string pieces;
    for (int i = 0; i < 255; i++) {
      pieces += voxel(i, "", 1, 1, "#");
    }
    const std::string xml =
        file("1.0.0", pieces + voxel(255, "name=\"sg:1:\"", 1, 1, "+"),
             "<problem uid=\"" + uid(500) +
                 "\"><shapes/><result id=\"255\"/><slideMarks start=\"255\"/><bitmap/></problem>",
             5, "", " slideMarks=\"problem\"");
    // the base is the file's, taken before the board moved: the list tells
    // the start that went, beside the entry
    const Document d = opened(xml);
    const Lines all = lines(d);
    INFO(Catch::rangeToString(all));
    CHECK(has(all, "File: Starts and goals of 1 piece dropped: moved past the 255th shape (Save "
                   "removes them from the file)"));
    CHECK(std::ranges::any_of(d.unsavedChanges().entries, [](const app::UnsavedChange& e) {
      return e.kind == app::ChangeKind::Layout;
    }));
    unsavedUntilSaved(opened(xml), {"Starts and goals of 1 piece dropped: moved past the 255th "
                                    "shape (Save removes them from the file)"});
  }
}

namespace {

/// `xml` written as a file in `dir`, then opened by its path (Document::open).
Document openedFile(const test::ScratchDir& dir, const std::string& name, const std::string& xml) {
  const std::filesystem::path path = dir.path() / name;
  {
    std::ofstream out(path, std::ios::binary);
    out << xml;
  }
  Result<Document> d = Document::open(path);
  if (!d) {
    FAIL("open failed: " << d.error().message);
  }
  return std::move(*d);
}

/// A 2 by 2 PNG, as a file holds it (base64).
const std::string kPng =
    "iVBORw0KGgoAAAANSUhEUgAAAAIAAAACCAIAAAD91JpzAAAAEElEQVR4nGP4z8AARAwQCgAf7gP9i18U1AAAAABJRU5E"
    "rkJggg==";

/// A file of 2.3.0 whose second shape shows picture 1 with `attrs`; with
/// <images> holding it as `type` (none: no <images>).
std::string pictureFile(const std::string& attrs, const std::string& type = "image/png") {
  const std::string images =
      type.empty() ? ""
                   : "<images><image id=\"1\" type=\"" + type +
                         "\" width=\"2\" height=\"2\">" + kPng + "</image></images>";
  return "<?xml version=\"1.0\"?>\n<puzzle version=\"2.3.0\"><gridType type=\"0\"/><colors/>" +
         images + "<shapes>" + voxel(0, "", 1, 1, "#") + voxel(1, attrs, 1, 1, "#") +
         "</shapes><problems/><comment/></puzzle>";
}

}  // namespace

TEST_CASE("open report: what the file holds dropped as it opens is a loss, never saved",
          "[app][document][repairs][changes]") {
  // The audit's findings: repairs that delete what the file holds were
  // cleanups, so such a file was saved as it opened and lost them. Each is
  // a loss now: unsaved and listed, never saved on open; a reference to
  // what the file does not have, and an entry that holds nothing, stay
  // cleanups. The files are written in a scratch folder and opened by
  // their paths, as the app opens them.
  const test::ScratchDir dir("sl-open-losses");
  const std::string good = "image=\"1\" imageFit=\"crop\" imageSrc=\"0 0 2 2\" imageBox=\"0 0 1 1\"";
  const std::string lost1 = "1 picture taken off its shape: broken (Save removes it from the file)";
  SECTION("scenario A: a picture the file holds, its turn not one") {
    const std::string xml = pictureFile(good + " imageTurn=\"9\"");
    const Document d = openedFile(dir, "pic.xmpuzzle", xml);
    // (a release's file: saved on open before, its picture lost)
    CHECK(d.openReport().release.has_value());
    CHECK(d.openReport().repairs == std::vector<io::Repair>{{RepairKind::PicturesLost, 1}});
    CHECK_FALSE(d.saveOnOpen());
    CHECK(openedLines(d) == Lines{lost1});
    unsavedUntilSaved(openedFile(dir, "pic.xmpuzzle", xml), {lost1});
  }
  SECTION("a picture the file holds: refused by its type, its part shown off it") {
    for (const std::string& xml :
         {pictureFile(good + " imageTurn=\"0\"", "image/jpeg"),
          pictureFile("image=\"1\" imageFit=\"crop\" imageSrc=\"50 50 2 2\" imageBox=\"0 0 1 1\"")}) {
      const Document d = openedFile(dir, "pic.xmpuzzle", xml);
      CHECK(d.openReport().repairs == std::vector<io::Repair>{{RepairKind::PicturesLost, 1}});
      CHECK_FALSE(d.saveOnOpen());
      CHECK(d.dirty());
      CHECK(openedLines(d) == Lines{lost1});
    }
  }
  SECTION("a picture the file does not have: a cleanup, saved on open") {
    const Document d = openedFile(dir, "pic.xmpuzzle", pictureFile(good, ""));
    CHECK(d.openReport().repairs == std::vector<io::Repair>{{RepairKind::PicturesDropped, 1}});
    CHECK(d.saveOnOpen());
    CHECK_FALSE(d.dirty());
    CHECK(d.unsavedChanges() == app::UnsavedChanges{});
  }
  SECTION("scenario B: results at a tilt this build does not try") {
    // a tilted fixture of an older ShapeLogic (its shapes want uids: a
    // cleanup), with a result at a slope a newer version may try
    std::string xml = io::readMaybeGzipFile("tests/data/puzzles/tilted/TriplePlay.xmpuzzle").value();
    const std::size_t end = xml.find("</problem>");
    REQUIRE(end != std::string::npos);
    xml.insert(end, "<otherTilts><tilt down=\"1\" over=\"7\" boards=\"1\" tried=\"1\" "
                    "assemblies=\"0\" finished=\"1\"/></otherTilts>");
    const Document d = openedFile(dir, "tilts.xmpuzzle", xml);
    REQUIRE(d.openReport().origin == FileOrigin::OlderShapeLogic);
    CHECK(d.openReport().count(RepairKind::OtherTiltsDropped) == 1);
    CHECK(d.openReport().has(RepairClass::Cleanup));
    CHECK_FALSE(d.saveOnOpen());
    const std::string told = "1 result at other tilts dropped: unreadable or given twice (Save "
                             "removes it from the file)";
    CHECK(openedLines(d) == Lines{told});
    unsavedUntilSaved(openedFile(dir, "tilts.xmpuzzle", xml), {told});
  }
  SECTION("a game longer than any game") {
    const std::string longer(Problem::kMaxPlayStateBytes + 1, 'x');
    const std::string xml = file("1.0.0", voxel(0, "", 2, 1, "##") + voxel(1, "", 1, 1, "#"),
                                 problem(50, "<play>" + longer + "</play>"));
    const std::string told = "1 game played by hand dropped: longer than any game (Save removes it "
                             "from the file)";
    unsavedUntilSaved(openedFile(dir, "game.xmpuzzle", xml), {told});
  }
  SECTION("a paused solve's waiting entries: lost when they hold something") {
    const auto paused = [](const std::string& items) {
      return file("1.0.0", voxel(0, "", 2, 1, "##") + voxel(1, "", 1, 1, "#"),
                  "<problem uid=\"" + uid(50) +
                      "\" state=\"1\"><shapes><shape id=\"1\" count=\"1\"/></shapes><result "
                      "id=\"0\"/><pending>" +
                      items + "</pending><bitmap/></problem>");
    };
    const std::string told = "1 waiting entry without an assembly dropped from paused solves "
                             "(Save removes it from the file)";
    unsavedUntilSaved(openedFile(dir, "pending.xmpuzzle", paused("<item counted=\"1\"/>")),
                      {told});
    const Document empty = openedFile(dir, "empty.xmpuzzle", paused("<item/>"));
    CHECK(empty.openReport().repairs ==
          std::vector<io::Repair>{{RepairKind::EmptyPendingDropped, 1}});
    CHECK(empty.saveOnOpen());
    CHECK_FALSE(empty.dirty());
  }
}

TEST_CASE("open report: the first save's question", "[app][document][repairs]") {
  using app::FirstSave;
  // set as the file opens, from its origin
  for (const FileOrigin origin : {FileOrigin::Current, FileOrigin::Newer,
                                  FileOrigin::OlderShapeLogic, FileOrigin::BurrTools}) {
    io::LoadReport r;
    r.origin = origin;
    CHECK(app::firstSaveOf(r) == (origin == FileOrigin::BurrTools ? FirstSave::BurrTools
                                  : origin == FileOrigin::Newer   ? FirstSave::Newer
                                                                  : FirstSave::None));
  }
  const std::string shapes = voxel(0, "", 2, 1, "##") + voxel(1, "", 1, 1, "#");
  CHECK(opened(burrToolsFile()).firstSave() == FirstSave::BurrTools);
  CHECK(opened(file("1.0.0", shapes, problem(50))).firstSave() == FirstSave::None);
  CHECK(opened(file("2", shapes, problem(50))).firstSave() == FirstSave::None);
  CHECK(opened(file("9.0.0", shapes, problem(50))).firstSave() ==
        (buildHasRelease() ? FirstSave::Newer : FirstSave::None));
  // no file read: nothing to ask
  CHECK(Document(GridKind::Bricks).firstSave() == FirstSave::None);

  // kept by a grid conversion (Save writes over the file it was read from),
  // by a copy unsaved or standing for another file (a rescue copy, Restore)
  {
    const Document burr = opened(burrToolsFile());
    const Document converted = burr.convertGrid(GridKind::Rhombic).value();
    CHECK(converted.firstSave() == FirstSave::BurrTools);
    CHECK(test::rescueOf(converted).firstSave() == FirstSave::BurrTools);
    Document d = opened(burrToolsFile());
    d.markUnsaved();
    CHECK(d.firstSave() == FirstSave::BurrTools);
    d.openedAsCopy();
    CHECK(d.firstSave() == FirstSave::BurrTools);
  }
  if (buildHasRelease()) {
    const Document newer = opened(file("9.0.0", shapes, problem(50)));
    CHECK(newer.convertGrid(GridKind::Rhombic).value().firstSave() == FirstSave::Newer);
    // a rescue copy of a newer file asks too
    CHECK(test::rescueOf(newer).firstSave() == FirstSave::Newer);
  }
  // cleared for a document that stands for no file
  {
    Document d = opened(burrToolsFile());
    d.openedUntitled();
    CHECK(d.firstSave() == FirstSave::None);
  }

  // carried by a rescue copy's base, edited or not; the copy's own file
  // is this version's, so without the base it asks nothing (the engine
  // gives it back from the copy's record: document.open's `firstSave`)
  {
    Document d = opened(burrToolsFile());
    const Document copy = test::rescueOf(d);
    CHECK(copy.firstSave() == FirstSave::BurrTools);
    CHECK(test::rescueOf(copy).firstSave() == FirstSave::BurrTools);
    REQUIRE(d.setNotes("edited").has_value());
    CHECK(test::rescueOf(d).firstSave() == FirstSave::BurrTools);
    Document plain = Document::openBytes(d.saveBytes().value()).value();
    plain.markUnsaved();
    CHECK(plain.firstSave() == FirstSave::None);
    plain.setFirstSave(d.firstSave());
    CHECK(plain.firstSave() == FirstSave::BurrTools);
  }
  // a base past its longest is none (a shape's name of 1 MiB): the record
  // carries the question then
  {
    const std::string name = "name=\"" + std::string(app::kMaxChangeBaseBytes, 'x') + "\"";
    const Document big = opened(file("2", voxel(-1, name, 1, 1, "#"), ""));
    REQUIRE(big.firstSave() == FirstSave::BurrTools);
    CHECK(big.changeBaseText().empty());
  }

  // cleared by a save that wrote, not by one that failed
  {
    Document d = opened(burrToolsFile());
    const test::ScratchDir dir("sl-first-save");
    CHECK_FALSE(d.save(dir.path() / "no such folder" / "saved.xmpuzzle").has_value());
    CHECK(d.firstSave() == FirstSave::BurrTools);
    REQUIRE(d.save(dir.path() / "saved.xmpuzzle").has_value());
    CHECK(d.firstSave() == FirstSave::None);
    // and its file asks nothing when it opens again
    CHECK(Document::open(dir.path() / "saved.xmpuzzle").value().firstSave() == FirstSave::None);
  }
}

TEST_CASE("open report: a BurrTools file is unsaved, and listed, until a save",
          "[app][document][repairs][changes]") {
  SECTION("as BurrTools writes it") {
    const Document d = opened(burrToolsFile());
    REQUIRE(d.openReport().origin == FileOrigin::BurrTools);
    CHECK(lines(d) == Lines{"File: " + kBurrToolsLine});
    const app::UnsavedChange only = d.unsavedChanges().entries.at(0);
    CHECK(only.kind == app::ChangeKind::Opened);
    CHECK(only.severity == app::ChangeSeverity::Edit);
    unsavedUntilSaved(opened(burrToolsFile()), {kBurrToolsLine});
  }
  SECTION("a fixture from BurrTools") {
    Result<Document> d = Document::open("tests/data/puzzles/PelikanBurr.xmpuzzle");
    REQUIRE(d.has_value());
    REQUIRE(d->openReport().origin == FileOrigin::BurrTools);
    CHECK(d->dirty());
    CHECK(lines(*d) == Lines{"File: " + kBurrToolsLine});
    unsavedUntilSaved(std::move(*d), {kBurrToolsLine});
  }
  SECTION("with a loss: both told, the loss first") {
    std::string xml = burrToolsFile();
    xml.replace(xml.find("<gridType type=\"0\"/>"), 20, "<gridType type=\"0\" later=\"1\"/>");
    const Document d = opened(xml);
    CHECK(lines(d) == Lines{"File: 1 piece of data this version does not know dropped (Save "
                            "removes it from the file)",
                            "File: " + kBurrToolsLine});
  }
  SECTION("a conversion in a file of ours") {
    // BurrTools' layout of the starts in a file with a mark of ShapeLogic's:
    // not saved on open, so unsaved and told
    const std::string xml = file(
        "2", voxel(0, "name=\"sg:1:\"", 2, 1, "#2+") + voxel(1, "", 1, 1, "#2"), problem(50), 5);
    const Document d = opened(xml);
    REQUIRE(d.openReport().origin == FileOrigin::OlderShapeLogic);
    REQUIRE(d.openReport().has(RepairClass::Conversion));
    CHECK(d.dirty());
    const Lines told = openedLines(d);
    REQUIRE(told.size() == 1);
    CHECK(told[0].starts_with("Starts held as cell colors (BurrTools’ layout) made start marks"));
    CHECK(d.unsavedChanges().entries.at(0).severity == app::ChangeSeverity::Edit);
  }
}

TEST_CASE("open report: what leaves no unsaved mark", "[app][document][repairs][changes]") {
  const std::string shapes = voxel(0, "", 2, 1, "##") + voxel(1, "", 1, 1, "#");
  const std::string noShapeUid = voxel(-1, "", 2, 1, "##") + voxel(1, "", 1, 1, "#");
  // nothing to repair
  for (const char* version : {"1.0.0", "2"}) {
    const Document clean = opened(file(version, shapes, problem(50)));
    CHECK_FALSE(clean.dirty());
    CHECK(clean.openedChanges().empty());
    CHECK(clean.unsavedChanges() == app::UnsavedChanges{});
  }
  // cleanups alone (saved as it opens instead): a uid given, a tray refitted
  {
    const Document fixed = opened(file("1.0.0", noShapeUid, problem(50)));
    REQUIRE(fixed.saveOnOpen());
    CHECK_FALSE(fixed.dirty());
    CHECK(fixed.unsavedChanges() == app::UnsavedChanges{});
    const Document refit = opened(
        file("1.0.0", voxel(0, "", 2, 2, "####") + voxel(1, "", 2, 1, "##"), "", 0, kTray));
    REQUIRE(refit.tilted());
    REQUIRE(refit.saveOnOpen());
    CHECK_FALSE(refit.dirty());
    CHECK(refit.unsavedChanges() == app::UnsavedChanges{});
    // (a sliding board moved above a piece, with no mark lost)
    const Document raised = opened(file(
        "1.0.0", voxel(0, "", 1, 1, "#") + voxel(1, "name=\"sg:1:\"", 2, 1, "+#"),
        "<problem uid=\"" + uid(50) +
            "\"><shapes><shape id=\"0\" count=\"1\"/></shapes><result id=\"1\"/>"
            "<slideMarks start=\"1\"/><bitmap/></problem>",
        5, "", " slideMarks=\"problem\""));
    REQUIRE(raised.saveOnOpen());
    CHECK_FALSE(raised.dirty());
    CHECK(raised.unsavedChanges() == app::UnsavedChanges{});
  }
  // a newer file with no loss: the notice and the question at its save are
  // the front end's
  if (buildHasRelease()) {
    const Document newer = opened(file("9.0.0", noShapeUid, problem(50)));
    REQUIRE(newer.openReport().origin == FileOrigin::Newer);
    CHECK_FALSE(newer.dirty());
    CHECK(newer.unsavedChanges() == app::UnsavedChanges{});
  }
  // no file read: a new puzzle; a conversion of a BurrTools file is unsaved
  // as any conversion, with nothing of the file's listed
  CHECK_FALSE(Document(GridKind::Bricks).dirty());
  {
    const Document burr = opened(burrToolsFile());
    const Document converted = burr.convertGrid(GridKind::Rhombic).value();
    CHECK(converted.openedChanges().empty());
    CHECK(converted.unsavedChanges().entries.empty());
  }
  // A document that stands for no file (an example, a file dropped in, a
  // copy): its save writes over nothing, so it opens clean with nothing
  // listed, whatever opening dropped; an edit lists the edit alone.
  for (const std::string& xml : {thickFile(), tiltsFile(), hexagonTrayFile(), burrToolsFile()}) {
    Document d = opened(xml);
    REQUIRE(d.dirty());
    d.openedUntitled();
    CHECK_FALSE(d.dirty());
    CHECK_FALSE(d.saveOnOpen());
    CHECK(d.openedChanges().empty());
    CHECK(d.unsavedChanges() == app::UnsavedChanges{});
    // (what opening found stays in the report)
    CHECK((d.openReport().has(RepairClass::Loss) ||
           d.openReport().origin == FileOrigin::BurrTools));
    REQUIRE(d.setNotes("edited").has_value());
    CHECK(lines(d) == Lines{"Notes: changed"});
    REQUIRE(d.undo().has_value());
    CHECK_FALSE(d.dirty());
  }
  // one that stands for another file (a backup restored over its file) is
  // unsaved by them as the file's own document is
  {
    Document d = opened(thickFile());
    d.openedAsCopy();
    CHECK(d.dirty());
    CHECK(openedLines(d) == Lines{kTrayLine});
  }
}

TEST_CASE("open report: a rescue copy keeps what opening dropped",
          "[app][document][repairs][changes]") {
  for (const std::string& xml : {thickFile(), tiltsFile(), hexagonTrayFile(), burrToolsFile()}) {
    Document d = opened(xml);
    const Lines told = openedLines(d);
    REQUIRE_FALSE(told.empty());
    // with nothing else changed, and after an edit
    for (const bool edited : {false, true}) {
      if (edited) {
        REQUIRE(d.setNotes("edited").has_value());
      }
      // the copy's own file is one this version wrote: nothing dropped as it
      // opens, and the base it carries brings the entries back
      Result<Document> plain = Document::openBytes(d.saveBytes().value());
      REQUIRE(plain.has_value());
      CHECK(plain->openedChanges().empty());
      Document copy = test::rescueOf(d);
      CHECK(copy.dirty());
      CHECK(openedLines(copy) == told);
      CHECK(copy.unsavedChanges() == test::asRescued(d.unsavedChanges(), d, copy));
      // a rescue copy of the copy carries them on
      const Document second = test::rescueOf(copy);
      CHECK(second.unsavedChanges() == copy.unsavedChanges());
      // an undo does not clear it, a save does
      const test::ScratchDir dir("sl-open-dirty-rescue");
      REQUIRE(copy.save(dir.path() / "saved.xmpuzzle").has_value());
      CHECK_FALSE(copy.dirty());
      CHECK(copy.unsavedChanges() == app::UnsavedChanges{});
    }
  }
  // a copy reopened without its base (markUnsaved): the changes are not
  // known, and what opening the copy itself dropped is kept and told
  {
    Document d = opened(thickFile());
    d.markUnsaved();
    CHECK(d.dirty());
    const app::UnsavedChanges list = d.unsavedChanges();
    CHECK(list.origin == app::ChangeOrigin::RescuedUnknown);
    REQUIRE(list.entries.size() == 2);
    CHECK(list.entries[0] == app::unknownChanges());
    CHECK(list.entries[1].kind == app::ChangeKind::Opened);
    CHECK(list.entries[1].text == kTrayLine);
    // (cut by the limit as any entry)
    app::ChangeQuery one;
    one.limit = 1;
    CHECK(d.unsavedChanges(one).entries.size() == 1);
    CHECK(d.unsavedChanges(one).more == 1);
  }
  // a rescue copy of an untitled document: unsaved as any, nothing of a
  // file told
  {
    Document source = opened(burrToolsFile());
    source.openedUntitled();
    REQUIRE(source.setNotes("edited").has_value());
    Document copy = test::rescueOf(source);
    copy.openedUntitled();
    CHECK(copy.dirty());
    CHECK(lines(copy) == Lines{"Notes: changed"});
  }
}

TEST_CASE("open report: the base a rescue copy carries, with what opening dropped",
          "[app][repairs][changes]") {
  using app::ChangeSeverity;
  using app::OpenedChange;
  const Document d = opened(thickFile());
  const std::string text = d.changeBaseText();
  REQUIRE_FALSE(text.empty());
  const std::string head =
      "shapelogic-change-base " + std::to_string(app::kChangeBaseVersion) + " ";
  REQUIRE(text.starts_with(head));
  // the entries, each its severity and its words, then the first save's
  // question (none: the file is this version's), before the end
  const std::string entries = " 1 " + std::to_string(static_cast<int>(ChangeSeverity::Removed)) +
                              " " + std::to_string(kTrayLine.size()) + ":" + kTrayLine;
  const std::string tail = entries + " 0 end ";
  CHECK(text.ends_with(tail));
  const std::string bytes = d.saveBytes().value();
  const auto adopted = [&bytes](const std::string& base) {
    Document copy = Document::openBytes(bytes).value();
    const bool taken = copy.adoptChangeBase(base);
    CHECK(copy.dirty());
    return std::pair<bool, std::vector<OpenedChange>>(taken, copy.openedChanges());
  };
  CHECK(adopted(text) == std::pair<bool, std::vector<OpenedChange>>(
                             true, {OpenedChange{ChangeSeverity::Removed, kTrayLine}}));
  const std::string middle = text.substr(head.size(), text.size() - head.size() - tail.size());
  // version 5 is this one without the question: read as none
  const std::string v5 = "shapelogic-change-base 5 " + middle + entries + " end ";
  CHECK(adopted(v5) == std::pair<bool, std::vector<OpenedChange>>(
                           true, {OpenedChange{ChangeSeverity::Removed, kTrayLine}}));
  // version 4 is version 5 without the entries: read as one with none
  const std::string v4 = "shapelogic-change-base 4 " + middle + " end ";
  CHECK(adopted(v4) == std::pair<bool, std::vector<OpenedChange>>(true, {}));
  // refused: a severity that is none, a text past the longest, more entries
  // than a base carries, a count that is not the entries', a question that
  // is none
  const std::string body = text.substr(0, text.size() - tail.size());
  CHECK_FALSE(adopted(body + " 1 9 1:x 0 end ").first);
  const std::string longText(app::kMaxChangeText + 1, 'x');
  CHECK_FALSE(
      adopted(body + " 1 1 " + std::to_string(longText.size()) + ":" + longText + " 0 end ").first);
  CHECK_FALSE(
      adopted(body + " " + std::to_string(app::kMaxOpenedChanges + 1) + " 1 1:x 0 end ").first);
  CHECK_FALSE(adopted(body + " 2 1 1:x 0 end ").first);
  CHECK_FALSE(adopted(body + entries + " 3 end ").first);
  CHECK(adopted(body + " 2 1 1:x 2 1:y 0 end ") ==
        std::pair<bool, std::vector<OpenedChange>>(
            true, {OpenedChange{ChangeSeverity::Removed, "x"}, OpenedChange{ChangeSeverity::Edit, "y"}}));
}

TEST_CASE("open report: what of a report leaves the document unsaved", "[app][repairs]") {
  using app::ChangeSeverity;
  using app::OpenedChange;
  for (const FileOrigin origin : {FileOrigin::Current, FileOrigin::Newer,
                                  FileOrigin::OlderShapeLogic, FileOrigin::BurrTools}) {
    const bool burr = origin == FileOrigin::BurrTools;
    io::LoadReport r;
    r.origin = origin;
    CHECK(app::openedChanges(r).size() == (burr ? 1U : 0U));
    // cleanups add nothing
    r.add(RepairKind::ProblemUids);
    r.add(RepairKind::TrayRefit, 3);
    CHECK(app::openedChanges(r).size() == (burr ? 1U : 0U));
    // every loss and conversion is told, by its words
    std::size_t told = burr ? 1 : 0;
    for (unsigned int k = 0; k <= static_cast<unsigned int>(io::kLastRepairKind); k++) {
      const auto kind = static_cast<RepairKind>(k);
      if (io::repairClass(kind) == RepairClass::Cleanup) {
        continue;
      }
      r.add(kind, 2);
      const std::vector<OpenedChange> all = app::openedChanges(r);
      REQUIRE(all.size() == ++told);
      const OpenedChange want{io::repairClass(kind) == RepairClass::Loss ? ChangeSeverity::Removed
                                                                        : ChangeSeverity::Edit,
                              app::repairText(io::Repair{kind, 2})};
      CHECK(std::ranges::find(all, want) != all.end());
      // (an entry is one line of the list, whole)
      CHECK(want.text.size() <= app::kMaxChangeText);
    }
    if (burr) {
      CHECK(app::openedChanges(r).front() ==
            OpenedChange{ChangeSeverity::Edit, app::burrToolsText()});
    }
  }
  CHECK(app::burrToolsText() == kBurrToolsLine);
}

TEST_CASE("open report: the words of each repair", "[app][repairs]") {
  for (unsigned int k = 0; k <= static_cast<unsigned int>(io::kLastRepairKind); k++) {
    const auto kind = static_cast<RepairKind>(k);
    for (const std::uint32_t n : {1U, 2U}) {
      const std::string text = app::repairText(io::Repair{kind, n});
      INFO(k << " " << text);
      REQUIRE_FALSE(text.empty());
      // a sentence without its full stop, starting with a capital or a count
      CHECK((std::isupper(static_cast<unsigned char>(text[0])) != 0 ||
             std::isdigit(static_cast<unsigned char>(text[0])) != 0));
      CHECK(text.back() != '.');
      // a loss says what Save does
      if (io::repairClass(kind) == RepairClass::Loss) {
        CHECK(text.find("(Save removes") != std::string::npos);
      }
    }
  }
  CHECK(app::repairText({RepairKind::ProblemUids, 1}) == "1 problem given a uid");
  CHECK(app::repairText({RepairKind::ShapeUids, 4200}) == "4,200 shapes given a uid");
  CHECK(app::repairText({RepairKind::TrayDropped, 1}) ==
        "Opened without its tray: a shape does not fit it (Save removes the tray from the file)");
  CHECK(app::repairText({RepairKind::UnknownDropped, 1}) ==
        "1 piece of data this version does not know dropped (Save removes it from the file)");
}

TEST_CASE("open report: a file this version wrote has nothing to repair",
          "[app][repairs][slow]") {
  // every fixture opened, saved and opened again: whatever opening it
  // repaired the save wrote, so the second open repairs nothing
  std::size_t files = 0;
  for (const auto& e : std::filesystem::recursive_directory_iterator("tests/data/puzzles")) {
    if (e.path().extension() != ".xmpuzzle") {
      continue;
    }
    INFO(e.path().string());
    Result<Document> first = Document::open(e.path());
    REQUIRE(first.has_value());
    const Document again = opened(first->saveBytes().value());
    CHECK(again.openReport().repairs.empty());
    CHECK_FALSE(again.saveOnOpen());
    files++;
  }
  CHECK(files > 100);
}
