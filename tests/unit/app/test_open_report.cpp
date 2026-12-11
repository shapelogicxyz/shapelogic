// SPDX-License-Identifier: GPL-3.0-or-later
// The open report as the document finishes it (Document::openReport, the
// file repairs plan, stage B): the repairs its constructor makes (the tray
// refitted or dropped, the sliding boards moved, the other tilts of a puzzle
// without a tray), the rule of the save on open (Document::saveOnOpen, one
// case for each row of the plan's "What opening does then"), the words of
// each repair, and that a file this version wrote has nothing to repair.

#include "../scratch_dir.h"

#include "shapelogic/app/document.h"
#include "shapelogic/app/open_report.h"
#include "shapelogic/base/version.h"
#include "shapelogic/io/puzzle_file.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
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
