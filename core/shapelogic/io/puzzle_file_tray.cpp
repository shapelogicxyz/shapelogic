// SPDX-License-Identifier: GPL-3.0-or-later
// The <tray> element of a tilted tray (decision 0045;
// puzzle_file_internal.h; cleanup item 21.5 moved it here from
// puzzle_file.cpp), and a problem's <otherTilts> (decision 0056), read and
// written.
#include "shapelogic/io/puzzle_file_internal.h"

#include "shapelogic/model/tilt_result.h"

#include <cmath>
#include <cstdio>

namespace sl::io::detail {

namespace {

// ---- the tilted tray (decision 0045) ---------------------------------------------

/// A number as the file holds it; nothing when the text is not one.
std::optional<double> realOf(const std::string& str) {
  if (str.empty()) {
    return std::nullopt;
  }
  char* end = nullptr;
  const double v = std::strtod(str.c_str(), &end);
  if (end != str.c_str() + str.size() || !std::isfinite(v)) {
    return std::nullopt;
  }
  return v;
}

/// A whole number from 0 to `most`; nothing when the attribute is missing
/// or is not one.
std::optional<unsigned int> wholeOf(const XmlElement& e, const char* name, unsigned int most) {
  const std::string str = e.attribute(name);
  char* end = nullptr;
  const long v = std::strtol(str.c_str(), &end, 10);
  if (str.empty() || end != str.c_str() + str.size() || v < 0 ||
      static_cast<unsigned long>(v) > most) {
    return std::nullopt;
  }
  return static_cast<unsigned int>(v);
}

/// A number written in as few digits as read back to the same value.
std::string realText(double v) {
  std::array<char, 40> buf{};
  for (const int digits : {15, 16, 17}) {
    std::snprintf(buf.data(), buf.size(), "%.*g", digits, v);
    if (std::strtod(buf.data(), nullptr) == v) {
      break;
    }
  }
  return buf.data();
}

/// The flag an attribute holds: true for "1", false otherwise (missing too).
bool flagOf(const XmlElement& e, const char* name) { return e.attribute(name) == "1"; }

/// The most boards a file's tilt may say it has (tilted::PlacementLimits
/// keeps far fewer).
constexpr unsigned int kMaxFileBoards = 1U << 20;

}  // namespace

std::optional<tilted::Tray> readTray(const XmlElement& e) {
  tilted::Tray t;
  const std::optional<unsigned int> size = wholeOf(e, "size", tilted::Tray::kMaxSize);
  const auto sideOf = [&](const char* name) {
    return e.findAttribute(name) != nullptr ? wholeOf(e, name, tilted::Tray::kMaxSize) : size;
  };
  const std::optional<unsigned int> width = sideOf("width");
  const std::optional<unsigned int> height = sideOf("height");
  const std::optional<unsigned int> over = wholeOf(e, "over", tilted::Tray::kMaxSlope);
  const std::optional<unsigned int> down = wholeOf(e, "down", tilted::Tray::kMaxSlope);
  const std::optional<double> allowance = realOf(e.attribute("allowance"));
  const std::optional<double> shiftX = realOf(e.attribute("shiftX"));
  const std::optional<double> shiftY = realOf(e.attribute("shiftY"));
  const std::string placement = e.attribute("placement");
  if (!width || !height || !over || !down || !allowance || !shiftX || !shiftY ||
      (placement != "best" && placement != "custom")) {
    return std::nullopt;
  }
  // a size beside both sides says nothing, but a bad one is still a bad file
  if (e.findAttribute("size") != nullptr && !size) {
    return std::nullopt;
  }
  t.width = *width;
  t.height = *height;
  t.over = *over;
  t.down = *down;
  t.allowance = *allowance;
  t.placement = placement == "best" ? tilted::Tray::Placement::Best : tilted::Tray::Placement::Custom;
  t.shiftX = *shiftX;
  t.shiftY = *shiftY;
  // the walls: a character a square, row by row, '#' a wall and '_' open
  if (const std::string* walls = e.findAttribute("walls"); walls != nullptr) {
    if (walls->size() != static_cast<std::size_t>(t.width) * t.height) {
      return std::nullopt;
    }
    for (const char ch : *walls) {
      if (ch != '#' && ch != '_') {
        return std::nullopt;
      }
      t.walls.push_back(ch == '#' ? 1 : 0);
    }
    if (std::find(t.walls.begin(), t.walls.end(), 1) == t.walls.end()) {
      t.walls.clear();
    }
  }
  if (!t.valid()) {
    return std::nullopt;
  }
  return t;
}

void writeTray(XmlWriter& xml, const tilted::Tray& t) {
  xml.newTag("tray");
  if (t.square()) {
    xml.newAttrib("size", t.width);
  } else {
    xml.newAttrib("width", t.width);
    xml.newAttrib("height", t.height);
  }
  xml.newAttrib("over", t.over);
  xml.newAttrib("down", t.down);
  xml.newAttrib("allowance", realText(t.allowance));
  xml.newAttrib("placement", t.placement == tilted::Tray::Placement::Best ? "best" : "custom");
  xml.newAttrib("shiftX", realText(t.shiftX));
  xml.newAttrib("shiftY", realText(t.shiftY));
  if (!t.walls.empty()) {
    std::string walls;
    walls.reserve(t.walls.size());
    for (const std::uint8_t w : t.walls) {
      walls.push_back(w != 0 ? '#' : '_');
    }
    xml.newAttrib("walls", walls);
  }
  xml.endTag("tray");
}

// ---- the other tilts (decision 0056) ----------------------------------------------

void readOtherTilts(const XmlElement& e, unsigned int pieces, GridType gt, Problem& prob,
                    LoadReport& report) {
  dropUnknown(report, e, {}, {"tilt"});
  // (each tilt read, kept or not: those left out, or put over by a later
  // one of the same slope, are what the report counts)
  std::size_t read = 0;
  const std::size_t before = prob.otherTilts().size();
  for (const XmlElement& t : e.children) {
    if (t.name != "tilt") {
      continue;
    }
    read++;
    dropUnknown(report, t, {"down", "over", "boards", "tried", "assemblies", "atLeast", "finished"},
                {"solution"});
    // a tilt that is none of those tried, or whose numbers are not numbers,
    // is left out: an edited file can hold anything
    const std::optional<unsigned int> down = wholeOf(t, "down", 1);
    const std::optional<unsigned int> over = wholeOf(t, "over", kMaxOtherTiltOver);
    const std::optional<unsigned int> boards = wholeOf(t, "boards", kMaxFileBoards);
    const std::optional<unsigned int> tried = wholeOf(t, "tried", kMaxFileBoards);
    if (!down || !over || !boards || !tried || *tried > *boards ||
        !isOtherTilt(TiltSlope{*down, *over})) {
      continue;
    }
    TiltResult r;
    r.slope = TiltSlope{*down, *over};
    r.boards = *boards;
    r.tried = *tried;
    r.assemblies = strtoullOf(t.attribute("assemblies"));
    r.atLeast = flagOf(t, "atLeast");
    r.finished = flagOf(t, "finished");
    bool sound = true;
    for (const XmlElement& sol : t.children) {
      if (sol.name != "solution") {
        continue;
      }
      dropUnknown(report, sol, {"asmNum", "shiftX", "shiftY"}, {"assembly"});
      const std::optional<double> shiftX = realOf(sol.attribute("shiftX"));
      const std::optional<double> shiftY = realOf(sol.attribute("shiftY"));
      const XmlElement* placed = nullptr;
      for (const XmlElement& a : sol.children) {
        if (a.name == "assembly") {
          placed = &a;
        }
      }
      if (!shiftX || !shiftY || std::abs(*shiftX) > tilted::Tray::kMaxShift ||
          std::abs(*shiftY) > tilted::Tray::kMaxShift || placed == nullptr) {
        sound = false;
        break;
      }
      r.kept.push_back(TiltAssembly{readAssembly(*placed, pieces, gt),
                                    strtoullOf(sol.attribute("asmNum")), *shiftX, *shiftY});
    }
    if (sound && r.kept.size() <= r.assemblies) {
      prob.setOtherTilt(std::move(r));
    }
  }
  report.add(RepairKind::OtherTiltsDropped, read - (prob.otherTilts().size() - before));
}

void writeOtherTilts(XmlWriter& xml, const Problem& prob) {
  if (prob.otherTilts().empty()) {
    return;
  }
  xml.newTag("otherTilts");
  for (const TiltResult& r : prob.otherTilts()) {
    xml.newTag("tilt");
    xml.newAttrib("down", r.slope.down);
    xml.newAttrib("over", r.slope.over);
    xml.newAttrib("boards", r.boards);
    xml.newAttrib("tried", r.tried);
    xml.newAttrib("assemblies", r.assemblies);
    xml.newAttrib("atLeast", r.atLeast ? 1U : 0U);
    xml.newAttrib("finished", r.finished ? 1U : 0U);
    for (const TiltAssembly& a : r.kept) {
      // as a problem's solutions are written, with the board's shift
      xml.newTag("solution");
      if (a.number != 0) {
        xml.newAttrib("asmNum", a.number);
      }
      xml.newAttrib("shiftX", realText(a.shiftX));
      xml.newAttrib("shiftY", realText(a.shiftY));
      writeAssembly(xml, a.assembly);
      xml.endTag("solution");
    }
    xml.endTag("tilt");
  }
  xml.endTag("otherTilts");
}

}  // namespace sl::io::detail
