// SPDX-License-Identifier: GPL-3.0-or-later
// The open report's words and its rule (open_report.h).
#include "shapelogic/app/open_report.h"

#include "shapelogic/app/list_words.h"

#include <cstdint>
#include <string>
#include <vector>

namespace sl::app {

namespace {

/// "it" or "them" for a count.
const char* themOf(std::uint32_t n) { return n == 1 ? "it" : "them"; }

}  // namespace

std::string repairText(const io::Repair& repair) {
  using K = io::RepairKind;
  using words::counted;
  const std::uint32_t n = repair.count;
  switch (repair.kind) {
    case K::ProblemUids:
      return counted(n, "problem") + " given a uid";
    case K::ShapeUids:
      return counted(n, "shape") + " given a uid";
    case K::SlideColorStarts:
      // (BurrTools’ layout)
      return "Starts held as cell colors (BurrTools\xE2\x80\x99 layout) made start marks on " +
             counted(n, "board");
    case K::ShapeStarts:
      return "Starts and goals on " + counted(n, "board") + " moved to " +
             (n == 1 ? "its" : "their") + " problems (an older layout)";
    case K::ShapeMarksDropped:
      return "Starts and goals of " + counted(n, "shape") +
             " dropped: no problem is on them (Save removes them from the file)";
    case K::PicturesDropped:
      return counted(n, "picture") + " taken off " + (n == 1 ? "its shape" : "their shapes") +
             ": missing from the file";
    case K::PicturesLost:
      return counted(n, "picture") + " taken off " + (n == 1 ? "its shape" : "their shapes") +
             ": broken (Save removes " + themOf(n) + " from the file)";
    case K::TrayOffGrid:
      return "Tilted tray dropped: only a Brick puzzle has one (Save removes it from the file)";
    case K::StackingBoard:
      return "Board added: a stacking puzzle has one";
    case K::SecondsOnly:
      return "Solve time of " + counted(n, "problem") +
             " kept in milliseconds too (the file gave seconds alone)";
    case K::SlideTimesPadded:
      return "Moves of " + counted(n, "paused sliding search", "paused sliding searches") +
             " listed without times (an older version kept none)";
    case K::PendingDropped:
      return counted(n, "waiting entry", "waiting entries") +
             " without an assembly dropped from paused solves (Save removes " + themOf(n) +
             " from the file)";
    case K::EmptyPendingDropped:
      return counted(n, "empty waiting entry", "empty waiting entries") +
             " dropped from paused solves";
    case K::GameDropped:
      return counted(n, "game") + " played by hand dropped: longer than any game (Save removes " +
             themOf(n) + " from the file)";
    case K::OtherTiltsDropped:
      return counted(n, "result") +
             " at other tilts dropped: unreadable or given twice (Save removes " + themOf(n) +
             " from the file)";
    case K::ShapeRefsCleared:
      return counted(n, "result or goal", "results or goals") + " naming no shape cleared";
    case K::UnknownDropped:
      return counted(n, "piece") + " of data this version does not know dropped (Save removes " +
             themOf(n) + " from the file)";
    case K::TrayRefit:
      return counted(n, "shape") + " fitted to the tray";
    case K::TrayDropped:
      return "Opened without its tray: a shape does not fit it (Save removes the tray from the "
             "file)";
    case K::BoardsMoved:
      return counted(n, "board") + " moved above the pieces";
    case K::SlideMarksLost:
      return "Starts and goals of " + counted(n, "piece") +
             " dropped: moved past the 255th shape (Save removes them from the file)";
    case K::OtherTiltsCleared:
      return "Results at the other tilts of " + counted(n, "problem") +
             " dropped: the puzzle has no tray (Save removes them from the file)";
  }
  return {};
}

bool savesOnOpen(const io::LoadReport& report) {
  const bool ours =
      report.origin == io::FileOrigin::Current || report.origin == io::FileOrigin::OlderShapeLogic;
  return ours && !report.repairs.empty() && !report.has(io::RepairClass::Loss) &&
         !report.has(io::RepairClass::Conversion);
}

std::string burrToolsText() {
  // (ShapeLogic’s format)
  return "From BurrTools (or ShapeLogic before 2.1): Save rewrites the file in "
         "ShapeLogic\xE2\x80\x99s format";
}

std::vector<OpenedChange> openedChanges(const io::LoadReport& report) {
  std::vector<OpenedChange> out;
  if (report.origin == io::FileOrigin::BurrTools) {
    out.push_back(OpenedChange{ChangeSeverity::Edit, burrToolsText()});
  }
  for (const io::Repair& repair : report.repairs) {
    switch (io::repairClass(repair.kind)) {
      case io::RepairClass::Loss:
        out.push_back(OpenedChange{ChangeSeverity::Removed, repairText(repair)});
        break;
      case io::RepairClass::Conversion:
        out.push_back(OpenedChange{ChangeSeverity::Edit, repairText(repair)});
        break;
      case io::RepairClass::Cleanup:
        break;
    }
  }
  return out;
}

FirstSave firstSaveOf(const io::LoadReport& report) {
  switch (report.origin) {
    case io::FileOrigin::BurrTools:
      return FirstSave::BurrTools;
    case io::FileOrigin::Newer:
      return FirstSave::Newer;
    case io::FileOrigin::Current:
    case io::FileOrigin::OlderShapeLogic:
      return FirstSave::None;
  }
  return FirstSave::None;
}

}  // namespace sl::app
