// SPDX-License-Identifier: GPL-3.0-or-later
// The open report's repairs made by the reader (io::LoadReport, the file
// repairs plan, stage B): each repair of the reader reports itself, with its
// count and its class, on a small file that needs that one alone; what this
// version keeps of what it does not know is no repair, and what it drops is.

#include "shapelogic/base/base64.h"
#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/model/problem.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

using namespace sl;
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

/// A shape: `attrs` beside a uid of its own (`n`), its cells `cells` of x by
/// y by 1.
std::string voxel(unsigned int n, const std::string& attrs = "", unsigned int x = 1,
                  unsigned int y = 1, const std::string& cells = "#") {
  return "<voxel x=\"" + std::to_string(x) + "\" y=\"" + std::to_string(y) +
         "\" z=\"1\" type=\"0\" uid=\"" + uid(n) + "\"" + (attrs.empty() ? "" : " " + attrs) + ">" +
         cells + "</voxel>";
}

/// A problem with a uid of its own (`n`): its attributes and what it holds
/// (its pieces, result...).
std::string problem(unsigned int n, const std::string& attrs, const std::string& inside) {
  return "<problem uid=\"" + uid(n) + "\"" + (attrs.empty() ? "" : " " + attrs) + ">" + inside +
         "</problem>";
}

/// A problem of two shapes: shape 1 a piece, shape 0 its result.
std::string twoShapeProblem(unsigned int n = 50, const std::string& attrs = "",
                            const std::string& inside = "") {
  return problem(n, attrs,
                 "<shapes><shape id=\"1\" count=\"1\"/></shapes><result id=\"0\"/>" + inside +
                     "<bitmap/>");
}

/// A file a release of ShapeLogic wrote (so its origin is Current): `grid`,
/// `head` after the grid type (a tray, the pictures), the shapes and the
/// problems.
std::string file(const std::string& shapes, const std::string& problems, int grid = 0,
                 const std::string& head = "", const std::string& puzzleAttrs = "") {
  return "<puzzle version=\"1.0.0\"" + puzzleAttrs + "><gridType type=\"" + std::to_string(grid) +
         "\"/>" + head + "<colors/><shapes>" + shapes + "</shapes><problems>" + problems +
         "</problems><comment/></puzzle>";
}

/// Two shapes (a 2x1 result and its piece) and one problem.
std::string cleanFile(const std::string& problemAttrs = "", const std::string& problemInside = "") {
  return file(voxel(0, "", 2, 1, "##") + voxel(1), twoShapeProblem(50, problemAttrs, problemInside));
}

/// What reading `xml` reported, by a reader of release 2.4.0.
io::LoadReport reportOf(const std::string& xml) {
  io::LoadReport report("2.4.0");
  const Result<Puzzle> p = io::parsePuzzle(xml, &report);
  if (!p) {
    FAIL("parse failed: " << p.error().message);
  }
  return report;
}

/// The repairs of `xml` but the ones named, as kind and count.
std::vector<io::Repair> others(const std::string& xml, std::vector<RepairKind> leave = {}) {
  std::vector<io::Repair> out;
  for (const io::Repair& r : reportOf(xml).repairs) {
    if (std::find(leave.begin(), leave.end(), r.kind) == leave.end()) {
      out.push_back(r);
    }
  }
  return out;
}

/// The start of a PNG file of w by h pixels: as much as the reader reads.
std::string pngHeader(unsigned int w, unsigned int h) {
  std::string b = "\x89PNG\r\n\x1a\n";
  b += std::string("\0\0\0\x0d", 4);
  b += "IHDR";
  for (const unsigned int v : {w, h}) {
    for (int shift = 24; shift >= 0; shift -= 8) {
      b += static_cast<char>((v >> static_cast<unsigned int>(shift)) & 0xFFU);
    }
  }
  b += std::string("\x08\x02\0\0\0", 5);
  return b;
}

const std::string kTray =
    "<tray size=\"4\" over=\"1\" down=\"0\" allowance=\"0\" placement=\"best\" shiftX=\"0\" "
    "shiftY=\"0\"/>";

}  // namespace

TEST_CASE("open report: a file with nothing to repair reports nothing", "[io][file][repairs]") {
  const io::LoadReport clean = reportOf(cleanFile());
  CHECK(clean.repairs.empty());
  CHECK_FALSE(clean.has(RepairClass::Cleanup));
  CHECK_FALSE(clean.has(RepairClass::Loss));
  CHECK(clean.count(RepairKind::ProblemUids) == 0);
  // what this version keeps of what it does not know (decision 0008) is no
  // repair: unknown attributes and elements of the puzzle, a problem, a
  // solution, and a shape's attributes
  const std::string kept =
      "<puzzle version=\"1.0.0\" newer=\"1\"><gridType type=\"0\"/><later/><colors/><shapes>" +
      voxel(0, "newer=\"2\"", 2, 1, "##") + voxel(1) + "</shapes><problems>" +
      problem(50, "newer=\"3\"",
              "<shapes><shape id=\"1\" count=\"1\"/></shapes><result id=\"0\"/><bitmap/>"
              "<laterToo a=\"1\"/>") +
      "</problems><comment/><last/></puzzle>";
  CHECK(reportOf(kept).repairs.empty());
  // a sliding file as this version writes it, its marks the problems'
  const std::string sliding =
      file(voxel(0, "name=\"sg:1:\"", 2, 1, "#+") + voxel(1),
           problem(50, "", "<shapes><shape id=\"1\" count=\"1\"/></shapes><result id=\"0\"/>"
                           "<slideMarks start=\"2\" goal=\"0,2\"/><bitmap/>"),
           5, "", " slideMarks=\"problem\"");
  CHECK(reportOf(sliding).repairs.empty());
  // a stacking file with its board
  const std::string stacking =
      "<puzzle version=\"1.0.0\"><gridType type=\"6\"/><colors/><shapes>" +
      voxel(0, "diskSize=\"1\"", 3, 3, "_#_###_#_") +
      "</shapes><rodSets><rodSet rods=\"3\" grow=\"1\" height=\"3\" sizeMatters=\"1\" "
      "distanceMatters=\"0\" moveOver=\"0\"/></rodSets><problems/><comment/></puzzle>";
  CHECK(reportOf(stacking).repairs.empty());
}

TEST_CASE("open report: the uids given", "[io][file][repairs]") {
  // a problem without a uid, one with another's, one with a malformed one
  const std::string shapes = voxel(0, "", 2, 1, "##") + voxel(1);
  const std::string part = "<shapes><shape id=\"1\" count=\"1\"/></shapes><result id=\"0\"/><bitmap/>";
  const io::LoadReport three = reportOf(file(
      shapes, "<problem>" + part + "</problem>" + problem(50, "", part) + problem(50, "", part) +
                  "<problem uid=\"XYZ\">" + part + "</problem>"));
  CHECK(three.repairs == std::vector<io::Repair>{{RepairKind::ProblemUids, 3}});
  CHECK(io::repairClass(RepairKind::ProblemUids) == RepairClass::Cleanup);
  // a problem paused before uids keeps none: nothing given
  CHECK(reportOf(file(shapes, "<problem state=\"1\">" + part + "</problem>")).repairs.empty());

  // a shape without one, a shape with another's (copied by hand)
  const io::LoadReport shapeUids = reportOf(file(
      "<voxel x=\"2\" y=\"1\" z=\"1\" type=\"0\">##</voxel>" + voxel(1) + voxel(1),
      twoShapeProblem()));
  CHECK(shapeUids.repairs == std::vector<io::Repair>{{RepairKind::ShapeUids, 2}});
  CHECK(io::repairClass(RepairKind::ShapeUids) == RepairClass::Cleanup);
}

TEST_CASE("open report: sliding starts and goals as older files hold them",
          "[io][file][repairs][sliding]") {
  const std::string onBoard = problem(
      50, "", "<shapes><shape id=\"1\" count=\"1\"/></shapes><result id=\"0\"/><bitmap/>");
  // BurrTools' layout: the starts are the board's cell colors
  const io::LoadReport colors =
      reportOf(file(voxel(0, "name=\"sg:1:\"", 2, 1, "#2+") + voxel(1, "", 1, 1, "#2"), onBoard, 5));
  CHECK(colors.repairs == std::vector<io::Repair>{{RepairKind::SlideColorStarts, 1}});
  CHECK(io::repairClass(RepairKind::SlideColorStarts) == RepairClass::Conversion);
  // no board (the older model) and no colors: nothing converted
  CHECK(reportOf(file(voxel(0, "", 2, 1, "#+") + voxel(1), onBoard, 5)).repairs.empty());

  // ShapeLogic 1.6 to 1.7.1: the marks on the board's own cells
  const io::LoadReport starts = reportOf(
      file(voxel(0, "name=\"sg:1:\" start=\"2,0\" goal=\"0,2\"", 2, 1, "#+") + voxel(1), onBoard, 5));
  CHECK(starts.repairs == std::vector<io::Repair>{{RepairKind::ShapeStarts, 1}});
  CHECK(io::repairClass(RepairKind::ShapeStarts) == RepairClass::Cleanup);

  // marks that go nowhere: a board no problem is on, a shape that is no
  // board; a puzzle whose marks are the problems', or not sliding at all
  const std::string none = problem(50, "", "<shapes/><result id=\"1\"/><bitmap/>");
  CHECK(others(file(voxel(0, "name=\"sg:1:\" start=\"2,0\"", 2, 1, "#+") + voxel(1), none, 5)) ==
        std::vector<io::Repair>{{RepairKind::ShapeMarksDropped, 1}});
  CHECK(others(file(voxel(0, "name=\"sg:1:\"", 2, 1, "#+") + voxel(1, "start=\"2\""), onBoard,
                    5)) == std::vector<io::Repair>{{RepairKind::ShapeMarksDropped, 1}});
  CHECK(others(file(voxel(0, "name=\"sg:1:\" start=\"2,0\"", 2, 1, "#+") + voxel(1), onBoard, 5,
                    "", " slideMarks=\"problem\"")) ==
        std::vector<io::Repair>{{RepairKind::ShapeMarksDropped, 1}});
  CHECK(others(file(voxel(0, "goal=\"0,2\"", 2, 1, "##") + voxel(1), onBoard, 0)) ==
        std::vector<io::Repair>{{RepairKind::ShapeMarksDropped, 1}});
  // the older model's goal map, which no file of ours writes
  CHECK(others(file(voxel(0, "goal=\"0,2\"", 2, 1, "#+") + voxel(1), onBoard, 5)) ==
        std::vector<io::Repair>{{RepairKind::ShapeMarksDropped, 1}});
  CHECK(io::repairClass(RepairKind::ShapeMarksDropped) == RepairClass::Loss);
}

TEST_CASE("open report: pictures taken off their shapes", "[io][file][repairs]") {
  const std::string png = base64Encode(pngHeader(8, 8));
  const std::string table = "<images><image id=\"3\" type=\"image/png\">" + png + "</image></images>";
  // (a picture whose type is not its bytes: the reader refuses it)
  const std::string jpeg = "<images><image id=\"3\" type=\"image/jpeg\">" + png + "</image></images>";
  const std::string good = "imageFit=\"crop\" imageSrc=\"0 0 8 8\" imageBox=\"0 0 1 1\" imageTurn=\"0\"";
  const auto with = [&](const std::string& head, const std::string& attrs) {
    return file(voxel(0, "", 2, 1, "##") + voxel(1, attrs), twoShapeProblem(), 0, head);
  };
  using Pairs = std::vector<std::pair<std::string, std::string>>;
  CHECK(reportOf(with(table, "image=\"3\" " + good)).repairs.empty());
  // a reference to a picture the file does not have: no <images>, another
  // id, an id that is none; with an attribute that cannot be read too; a
  // border's: a cleanup (nothing of the file's goes)
  for (const auto& [head, attrs] : Pairs{
           {"", "image=\"3\" " + good},
           {table, "image=\"4\" " + good},
           {table, "image=\"-1\" " + good},
           {"", "image=\"3\" imageSrc=\"0 0 8 8\" imageBox=\"0 0 0 1\""},
           {"", "border=\"1\" borderImage=\"4\" borderImageSrc=\"0 0 8 8\" borderImageBox=\"0 0 1 1\""}}) {
    INFO(head << " " << attrs);
    CHECK(reportOf(with(head, attrs)).repairs ==
          std::vector<io::Repair>{{RepairKind::PicturesDropped, 1}});
  }
  // a picture the file holds: refused (its type is not its bytes), a part
  // shown that misses it, an attribute that cannot be read (the box, the
  // turn), a border's: a loss (the audit's scenario A: a save writes the
  // file without the picture)
  for (const auto& [head, attrs] : Pairs{
           {jpeg, "image=\"3\" " + good},
           {table, "image=\"3\" imageFit=\"crop\" imageSrc=\"20 20 8 8\" imageBox=\"0 0 1 1\""},
           {table, "image=\"3\" imageSrc=\"0 0 8 8\" imageBox=\"0 0 0 1\""},
           {table, "image=\"3\" imageSrc=\"0 0 8 8\" imageBox=\"0 0 1 1\" imageTurn=\"9\""},
           {table, "border=\"1\" borderImage=\"3\" borderImageSrc=\"0 0 8 8\" borderImageBox=\"0 0 0 1\""}}) {
    INFO(head << " " << attrs);
    CHECK(reportOf(with(head, attrs)).repairs ==
          std::vector<io::Repair>{{RepairKind::PicturesLost, 1}});
  }
  // a stack of two, both missing
  CHECK(reportOf(with("", "image=\"3\" " + good + " image2=\"3\" image2Src=\"0 0 8 8\" "
                                                  "image2Box=\"0 0 1 1\""))
            .repairs == std::vector<io::Repair>{{RepairKind::PicturesDropped, 2}});
  // one past the most a stack holds, of a picture the file has
  std::string stack;
  for (std::size_t k = 0; k <= kMaxShapeImages; k++) {
    const std::string at = k == 0 ? "image" : "image" + std::to_string(k + 1);
    stack += " " + at + "=\"3\" " + at + "Src=\"0 0 8 8\" " + at + "Box=\"0 0 1 1\"";
  }
  CHECK(reportOf(with(table, stack.substr(1))).repairs ==
        std::vector<io::Repair>{{RepairKind::PicturesLost, 1}});
  CHECK(io::repairClass(RepairKind::PicturesDropped) == RepairClass::Cleanup);
  CHECK(io::repairClass(RepairKind::PicturesLost) == RepairClass::Loss);
}

TEST_CASE("open report: the tray, the stacking board", "[io][file][repairs]") {
  // a tray on another grid than bricks is dropped
  const io::LoadReport offGrid =
      reportOf(file(voxel(0, "", 2, 1, "##") + voxel(1), twoShapeProblem(), 1, kTray));
  CHECK(offGrid.repairs == std::vector<io::Repair>{{RepairKind::TrayOffGrid, 1}});
  CHECK(io::repairClass(RepairKind::TrayOffGrid) == RepairClass::Loss);
  // on bricks the reader keeps it (the document fits the shapes: its own
  // repairs); one it cannot read is kept as it is, no repair
  CHECK(reportOf(file(voxel(0, "", 2, 1, "##") + voxel(1), twoShapeProblem(), 0, kTray))
            .repairs.empty());
  CHECK(reportOf(file(voxel(0, "", 2, 1, "##") + voxel(1), twoShapeProblem(), 1,
                      "<tray size=\"x\"/>"))
            .repairs.empty());

  // a stacking puzzle without a board gets one
  const io::LoadReport board = reportOf(
      "<puzzle version=\"1.0.0\"><gridType type=\"6\"/><colors/><shapes>" +
      voxel(0, "diskSize=\"1\"", 3, 3, "_#_###_#_") + "</shapes><problems/><comment/></puzzle>");
  CHECK(board.repairs == std::vector<io::Repair>{{RepairKind::StackingBoard, 1}});
  CHECK(io::repairClass(RepairKind::StackingBoard) == RepairClass::Cleanup);
}

TEST_CASE("open report: what the problem reader repairs", "[io][file][repairs]") {
  const auto only = [](const std::string& xml) { return reportOf(xml).repairs; };
  using List = std::vector<io::Repair>;

  // the time in seconds alone (an older BurrTools); with timeMs, nothing
  CHECK(only(cleanFile("state=\"2\" assemblies=\"0\" solutions=\"0\" time=\"3\"")) ==
        List{{RepairKind::SecondsOnly, 1}});
  CHECK(only(cleanFile("state=\"2\" assemblies=\"0\" solutions=\"0\" time=\"3\" timeMs=\"3200\""))
            .empty());
  CHECK(io::repairClass(RepairKind::SecondsOnly) == RepairClass::Cleanup);

  // an old paused slide without its moves' times
  CHECK(only(file(voxel(0, "name=\"sg:1:\"", 2, 1, "#+") + voxel(1),
                  twoShapeProblem(50, "state=\"1\" searchDepth=\"3\""), 5, "",
                  " slideMarks=\"problem\"")) == List{{RepairKind::SlideTimesPadded, 1}});
  CHECK(io::repairClass(RepairKind::SlideTimesPadded) == RepairClass::Cleanup);

  // a paused solve's pending item without an assembly: what it holds else
  // is lost; one that holds nothing is a cleanup
  CHECK(only(cleanFile("state=\"1\"", "<pending><item counted=\"0\"/><item counted=\"1\"/></pending>")) ==
        List{{RepairKind::PendingDropped, 2}});
  CHECK(io::repairClass(RepairKind::PendingDropped) == RepairClass::Loss);
  CHECK(only(cleanFile("state=\"1\"", "<pending><item/><item></item></pending>")) ==
        List{{RepairKind::EmptyPendingDropped, 2}});
  CHECK(only(cleanFile("state=\"1\"", "<pending><item/><item solution=\"4\"/></pending>")) ==
        List{{RepairKind::PendingDropped, 1}, {RepairKind::EmptyPendingDropped, 1}});
  CHECK(io::repairClass(RepairKind::EmptyPendingDropped) == RepairClass::Cleanup);

  // a game longer than any game: the file holds it, a save drops it
  const std::string longer(Problem::kMaxPlayStateBytes + 1, 'x');
  CHECK(only(cleanFile("", "<play>" + longer + "</play>")) == List{{RepairKind::GameDropped, 1}});
  CHECK(io::repairClass(RepairKind::GameDropped) == RepairClass::Loss);
  // a game of v2.3, its counts not known: read as the file has it, no repair
  // (a save writes it as it was)
  CHECK(only(cleanFile("", "<play>{\"moves\":[]}</play>")).empty());

  // results at other tilts that cannot be read, or come twice
  const std::string tilt = "<tilt down=\"0\" over=\"1\" boards=\"1\" tried=\"1\" assemblies=\"0\" "
                           "atLeast=\"0\" finished=\"1\"/>";
  CHECK(only(cleanFile("", "<otherTilts>" + tilt + "</otherTilts>")).empty());
  CHECK(only(cleanFile("", "<otherTilts>" + tilt + tilt +
                               "<tilt down=\"9\" over=\"1\" boards=\"1\" tried=\"1\"/></otherTilts>")) ==
        List{{RepairKind::OtherTiltsDropped, 2}});
  // (a second element's tilt that a first one has: one of the two dropped)
  CHECK(only(cleanFile("", "<otherTilts>" + tilt + "</otherTilts><otherTilts>" + tilt +
                               "</otherTilts>")) == List{{RepairKind::OtherTiltsDropped, 1}});
  // (a slope this build does not try, as a newer one may: the audit's
  // scenario B, a loss of the results it kept)
  CHECK(only(cleanFile("", "<otherTilts><tilt down=\"1\" over=\"7\" boards=\"1\" tried=\"1\" "
                           "assemblies=\"0\" atLeast=\"0\" finished=\"1\"/></otherTilts>")) ==
        List{{RepairKind::OtherTiltsDropped, 1}});
  CHECK(io::repairClass(RepairKind::OtherTiltsDropped) == RepairClass::Loss);

  // a result and a goal that name no shape
  CHECK(only(file(voxel(0, "", 2, 1, "##") + voxel(1),
                  problem(50, "", "<shapes><shape id=\"1\" count=\"1\"/></shapes><result id=\"9\"/>"
                                  "<goal id=\"7\"/><bitmap/>"))) ==
        List{{RepairKind::ShapeRefsCleared, 2}});
  CHECK(io::repairClass(RepairKind::ShapeRefsCleared) == RepairClass::Cleanup);
}

TEST_CASE("open report: what this version does not know and does not keep is counted",
          "[io][file][repairs]") {
  const std::string png = base64Encode(pngHeader(8, 8));
  const std::string part = "<shapes><shape id=\"1\" count=\"1\"/></shapes><result id=\"0\"/>";
  const std::string shapes = voxel(0, "", 2, 1, "##") + voxel(1);
  const auto withProblem = [&](const std::string& attrs, const std::string& inside) {
    return file(shapes, problem(50, attrs, inside));
  };
  const std::string tilt = "<tilt down=\"0\" over=\"1\" boards=\"1\" tried=\"1\" assemblies=\"1\" "
                           "atLeast=\"0\" finished=\"1\"";
  const std::string sliding = " slideMarks=\"problem\"";
  // each a file with one piece of data dropped: where it stands
  const std::vector<std::pair<const char*, std::string>> rows = {
      {"gridType attribute",
       "<puzzle version=\"1.0.0\"><gridType type=\"0\" later=\"1\"/><colors/><shapes>" + shapes +
           "</shapes><problems/></puzzle>"},
      {"gridType child",
       "<puzzle version=\"1.0.0\"><gridType type=\"0\"><later/></gridType><colors/><shapes>" +
           shapes + "</shapes><problems/></puzzle>"},
      {"tray attribute",
       file(shapes, "", 0,
            "<tray size=\"4\" over=\"1\" down=\"0\" allowance=\"0\" placement=\"best\" shiftX=\"0\" "
            "shiftY=\"0\" later=\"1\"/>")},
      {"colors child",
       "<puzzle version=\"1.0.0\"><gridType type=\"0\"/><colors><later/></colors><shapes>" + shapes +
           "</shapes><problems/></puzzle>"},
      {"color attribute",
       "<puzzle version=\"1.0.0\"><gridType type=\"0\"/><colors><color red=\"1\" green=\"2\" "
       "blue=\"3\" alpha=\"4\"/></colors><shapes>" +
           shapes + "</shapes><problems/></puzzle>"},
      {"images attribute", file(shapes, "", 0, "<images later=\"1\"/>")},
      {"image attribute",
       file(voxel(0, "image=\"3\" imageSrc=\"0 0 8 8\" imageBox=\"0 0 1 1\"", 2, 1, "##"), "", 0,
            "<images><image id=\"3\" type=\"image/png\" later=\"1\">" + png + "</image></images>")},
      {"shapes child",
       "<puzzle version=\"1.0.0\"><gridType type=\"0\"/><colors/><shapes>" + shapes +
           "<later/></shapes><problems/></puzzle>"},
      {"rodSets child",
       "<puzzle version=\"1.0.0\"><gridType type=\"6\"/><colors/><shapes/><rodSets><later/><rodSet "
       "rods=\"3\"/></rodSets><problems/></puzzle>"},
      {"rodSet attribute",
       "<puzzle version=\"1.0.0\"><gridType type=\"6\"/><colors/><shapes/><rodSets><rodSet "
       "rods=\"3\" later=\"1\"/></rodSets><problems/></puzzle>"},
      {"problems child",
       "<puzzle version=\"1.0.0\"><gridType type=\"0\"/><colors/><shapes>" + shapes +
           "</shapes><problems><later/></problems></puzzle>"},
      {"comment attribute",
       "<puzzle version=\"1.0.0\"><gridType type=\"0\"/><colors/><shapes>" + shapes +
           "</shapes><problems/><comment later=\"1\"/></puzzle>"},
      {"problem shapes child", withProblem("", "<shapes><later/></shapes><result id=\"0\"/>")},
      {"problem shape attribute",
       withProblem("", "<shapes><shape id=\"1\" count=\"1\" later=\"1\"/></shapes><result id=\"0\"/>")},
      {"group attribute",
       withProblem("", "<shapes><shape id=\"1\" count=\"2\"><group group=\"1\" count=\"2\" "
                       "later=\"1\"/></shape></shapes><result id=\"0\"/>")},
      {"result attribute",
       withProblem("", "<shapes><shape id=\"1\" count=\"1\"/></shapes><result id=\"0\" later=\"1\"/>")},
      {"goal child", withProblem("", part + "<goal id=\"0\"><later/></goal>")},
      {"bitmap child", withProblem("", part + "<bitmap><later/></bitmap>")},
      {"pair attribute",
       withProblem("", part + "<bitmap><pair piece=\"1\" result=\"1\" later=\"1\"/></bitmap>")},
      {"solverOptions child", withProblem("", part + "<solverOptions a=\"1\"><later/></solverOptions>")},
      {"pending item attribute",
       withProblem("state=\"1\"",
                   part + "<pending><item counted=\"0\" later=\"1\"><assembly>0 0 0 0</assembly>"
                          "</item></pending>")},
      {"assembler attribute",
       withProblem("state=\"1\"", part + "<assembler version=\"1\" later=\"1\">x</assembler>")},
      {"solutions child", withProblem("state=\"2\"", part + "<solutions><later/></solutions>")},
      {"otherTilts child", withProblem("", part + "<otherTilts><later/></otherTilts>")},
      {"tilt attribute", withProblem("", part + "<otherTilts>" + tilt + " later=\"1\"/></otherTilts>")},
      {"tilt's solution attribute",
       withProblem("", part + "<otherTilts>" + tilt +
                           "><solution shiftX=\"0\" shiftY=\"0\" later=\"1\"><assembly>0 0 0 0"
                           "</assembly></solution></tilt></otherTilts>")},
      {"play attribute", withProblem("", part + "<play later=\"1\">x</play>")},
      {"slideMarks attribute",
       file(voxel(0, "name=\"sg:1:\"", 2, 1, "#+") + voxel(1),
            problem(50, "", part + "<slideMarks start=\"2\" later=\"1\"/>"), 5, "", sliding)},
      {"stacking child",
       "<puzzle version=\"1.0.0\"><gridType type=\"6\"/><colors/><shapes>" +
           voxel(0, "diskSize=\"1\"", 3, 3, "_#_###_#_") +
           "</shapes><rodSets><rodSet rods=\"3\"/></rodSets><problems>" +
           problem(50, "",
                   "<shapes><shape id=\"0\" count=\"1\"/></shapes><stacking rodSet=\"0\"><start>"
                   "<rod pieces=\"0:0\" later=\"1\"/></start><goal/></stacking>") +
           "</problems></puzzle>"},
      // a value this version does not know, read as the default
      {"problem state", withProblem("state=\"7\"", part)},
      {"image fit",
       file(voxel(0, "image=\"3\" imageFit=\"zoom\" imageSrc=\"0 0 8 8\" imageBox=\"0 0 1 1\"", 2, 1,
                  "##"),
            "", 0, "<images><image id=\"3\" type=\"image/png\">" + png + "</image></images>")},
      {"border corners", file(voxel(0, "border=\"1\" borderCorners=\"bevel\""), "")},
      {"border material", file(voxel(0, "border=\"1\" borderMaterial=\"marble\""), "")},
      {"border title place", file(voxel(0, "border=\"1\" borderTitlePlace=\"left\""), "")},
  };
  for (const auto& [where, xml] : rows) {
    INFO(where);
    CHECK(reportOf(xml).repairs == std::vector<io::Repair>{{RepairKind::UnknownDropped, 1}});
  }
  CHECK(io::repairClass(RepairKind::UnknownDropped) == RepairClass::Loss);
  // the known values, and none given, are no loss
  CHECK(reportOf(file(voxel(0, "border=\"1\" borderCorners=\"sharp\" borderMaterial=\"wood\" "
                              "borderTitlePlace=\"top\""),
                      ""))
            .repairs.empty());
  // counted together: two attributes and an element
  CHECK(reportOf("<puzzle version=\"1.0.0\"><gridType type=\"0\" a=\"1\" b=\"2\"/><colors><x/>"
                 "</colors><shapes>" +
                 shapes + "</shapes><problems/></puzzle>")
            .count(RepairKind::UnknownDropped) == 3);
}

TEST_CASE("open report: the report's counts and classes", "[io][file][repairs]") {
  io::LoadReport r;
  r.add(RepairKind::UnknownDropped, 2);
  r.add(RepairKind::ProblemUids);
  r.add(RepairKind::UnknownDropped, 3);
  r.add(RepairKind::BoardsMoved, 0);
  // each kind once, in RepairKind's order; none for a count of 0
  CHECK(r.repairs ==
        std::vector<io::Repair>{{RepairKind::ProblemUids, 1}, {RepairKind::UnknownDropped, 5}});
  CHECK(r.count(RepairKind::UnknownDropped) == 5);
  CHECK(r.count(RepairKind::BoardsMoved) == 0);
  CHECK(r.has(RepairClass::Cleanup));
  CHECK(r.has(RepairClass::Loss));
  CHECK_FALSE(r.has(RepairClass::Conversion));
  // the count stops at its largest
  r.add(RepairKind::ProblemUids, std::uint64_t{1} << 40U);
  CHECK(r.count(RepairKind::ProblemUids) == 0xFFFFFFFFU);

  // every kind has a class; the document's are told apart in the enum's
  // order (the reader's first)
  for (unsigned int k = 0; k <= static_cast<unsigned int>(io::kLastRepairKind); k++) {
    const auto kind = static_cast<RepairKind>(k);
    const RepairClass cls = io::repairClass(kind);
    CHECK((cls == RepairClass::Cleanup || cls == RepairClass::Loss ||
           cls == RepairClass::Conversion));
  }

  // a refused file leaves the caller's report as it was
  io::LoadReport kept("2.4.0");
  kept.add(RepairKind::BoardsMoved);
  CHECK_FALSE(io::parsePuzzle("<puzzle version=\"x\"/>", &kept).has_value());
  CHECK(kept.repairs == std::vector<io::Repair>{{RepairKind::BoardsMoved, 1}});
}
