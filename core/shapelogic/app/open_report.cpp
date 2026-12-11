// SPDX-License-Identifier: GPL-3.0-or-later
// The open report's words and its rule (open_report.h).
#include "shapelogic/app/open_report.h"

#include "shapelogic/app/list_words.h"

#include <cstdint>
#include <string>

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
      return "Starts held as cell colors (BurrTools' layout) made start marks on " +
             counted(n, "board");
    case K::ShapeStarts:
      return "Starts and goals on " + counted(n, "board") + " moved to " +
             (n == 1 ? "its" : "their") + " problems (an older layout)";
    case K::ShapeMarksDropped:
      return "Starts and goals of " + counted(n, "shape") +
             " dropped: no problem is on them (Save removes them from the file)";
    case K::PicturesDropped:
      return counted(n, "picture") + " taken off " + (n == 1 ? "its shape" : "their shapes") +
             ": missing from the file or broken";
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
             " without an assembly dropped from paused solves";
    case K::GameDropped:
      return counted(n, "game") + " played by hand dropped: longer than any game";
    case K::OtherTiltsDropped:
      return counted(n, "result") + " at other tilts dropped: unreadable or given twice";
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

}  // namespace sl::app
