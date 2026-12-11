// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from the XML load and save code of src/lib/puzzle.cpp, problem.cpp,
// solution.cpp, assembly.cpp, disassembly.cpp, voxel.cpp and gridtype.cpp,
// and the file part of src/lib/stacking.cpp (saveRodSets, loadRodSets,
// saveProblem, loadProblem, encodeRod, decodeRod, countAttribute).
//
// The original read with a pull parser and skipped what it did not know. This
// reads the XmlElement tree of xml_document.h and keeps what it does not know
// (decision 0008). Numbers are parsed with the same C functions the original
// used (atoi is strtol cast to int), so odd values read the same.
//
// The elements are in files of their own (puzzle_file_internal.h): this one
// reads and writes the <puzzle> around them.

#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/base/assert.h"
#include "shapelogic/base/base64.h"
#include "shapelogic/base/int_cast.h"
#include "shapelogic/io/gzip_file.h"
#include "shapelogic/io/xml_document.h"
#include "shapelogic/io/xml_writer.h"
#include "shapelogic/model/disassembly.h"
#include "shapelogic/model/sliding.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "shapelogic/io/puzzle_file_internal.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace sl::io {

using namespace detail;

namespace {

// ---- voxel spaces and the grid --------------------------------------------------

GridType readGridType(const XmlElement& e) {
  const std::string typeStr = e.attribute("type");
  if (typeStr.empty()) {
    error(e, "grid type needs a valid 'type' attribute");
  }
  const int type = atoiOf(typeStr);
  if (type < 0 || type >= kNumGridKinds) {
    error(e, "puzzle with unknown grid type");
  }
  return GridType(static_cast<GridKind>(type));
}

/// The <images> of a puzzle: each <image> with its id, type and the file in
/// base64. A picture whose bytes are not a PNG or JPEG of the stated type,
/// or whose id comes twice, is left out (the shapes showing it lose it,
/// which the report counts: readPuzzleElement).
void readImages(const XmlElement& e, std::vector<PuzzleImage>& images, LoadReport& report) {
  dropUnknown(report, e, {}, {"image"});
  for (const XmlElement& c : e.children) {
    if (c.name != "image") {
      continue;
    }
    dropUnknown(report, c, {"id", "type", "width", "height"});
    const std::string idText = c.attribute("id");
    const int id = atoiOf(idText);
    if (idText.empty() || id < 0) {
      continue;
    }
    if (std::any_of(images.begin(), images.end(),
                    [id](const PuzzleImage& im) { return static_cast<int>(im.id) == id; })) {
      continue;
    }
    std::optional<std::string> bytes = base64Decode(c.text);
    if (!bytes) {
      continue;
    }
    const std::optional<ImageInfo> info = sniffImage(*bytes);
    if (!info || info->type != c.attribute("type")) {
      continue;
    }
    std::string hash = imageHash(*bytes);
    images.push_back(PuzzleImage{asUnsigned(id), info->type, info->width, info->height,
                                 std::make_shared<const std::string>(std::move(*bytes)),
                                 std::move(hash)});
  }
}

}  // namespace

namespace detail {

HeldImages heldImages(const XmlElement& root) {
  HeldImages held;
  for (const XmlElement& c : root.children) {
    if (c.name != "images") {
      continue;
    }
    for (const XmlElement& im : c.children) {
      const std::string idText = im.attribute("id");
      if (im.name == "image" && !idText.empty() && atoiOf(idText) >= 0) {
        held.push_back(atoiOf(idText));
      }
    }
  }
  return held;
}

bool holdsImage(const HeldImages& held, int id) {
  return std::find(held.begin(), held.end(), id) != held.end();
}

}  // namespace detail

namespace {

/// The most bytes of a file's `version` a LoadReport keeps.
constexpr std::size_t kMaxVersionText = 32;

/// What the <puzzle>'s `version` says (decision 0062): "1" and "2" are the
/// format's mark alone, X.Y.Z (or X.Y, or another single number) the
/// release that wrote the file. What reads as 1 or 2 the original's way
/// (atoi: "2 " or "2abc") is the mark too, so every file that opened before
/// still does; anything else that is not a number is refused.
void readVersion(const XmlElement& root, LoadReport& report) {
  const std::string text = root.attribute("version");
  if (text.empty()) {
    error(root, "puzzle node must have a 'version' attribute");
  }
  report.version = text.substr(0, kMaxVersionText);
  if (text == "1" || text == "2") {
    return;
  }
  if (std::optional<Release> release = parseRelease(text)) {
    report.release = release;
    return;
  }
  const int mark = atoiOf(text);
  if (mark != 1 && mark != 2) {
    error(root, "the file's version is not a number: \"" + report.version + "\"");
  }
}

/// The ShapeLogicMark bits of the file: the puzzle's attributes and
/// children (its grid among them), its shapes' attributes, its problems'
/// attributes and children.
std::uint32_t fileMarks(const XmlElement& root) {
  std::uint32_t marks = root.findAttribute("slideMarks") != nullptr ? kMarkSlideMarks : 0U;
  for (const XmlElement& c : root.children) {
    if (c.name == "gridType") {
      const int type = atoiOf(c.attribute("type"));
      if (type == static_cast<int>(GridKind::Hexagonal) ||
          type == static_cast<int>(GridKind::Cairo)) {
        marks |= kMarkNewGrid;
      }
    } else if (c.name == "tray") {
      marks |= kMarkTray;
    } else if (c.name == "images") {
      marks |= kMarkImages;
    } else if (c.name == "shapes") {
      for (const XmlElement& v : c.children) {
        if (v.name == "voxel") {
          marks |= voxelMarks(v);
        }
      }
    } else if (c.name == "problems") {
      for (const XmlElement& p : c.children) {
        if (p.name == "problem") {
          marks |= problemMarks(p);
        }
      }
    }
  }
  return marks;
}

FileOrigin originOf(const LoadReport& report) {
  if (report.release) {
    return report.reader && *report.release > *report.reader ? FileOrigin::Newer
                                                             : FileOrigin::Current;
  }
  return report.marks != 0 ? FileOrigin::OlderShapeLogic : FileOrigin::BurrTools;
}

Puzzle readPuzzleElement(const XmlElement& root, LoadReport& report) {
  using A = PuzzleFileAccess;

  if (root.name != "puzzle") {
    error(root, "expected: START_TAGpuzzle");
  }

  readVersion(root, report);
  report.marks = fileMarks(root);
  report.origin = originOf(report);

  Puzzle puzzle;
  bool haveGrid = false;
  // A sliding file says where its starts and goals are: slideMarks
  // "problem", each problem has its own (decision 0027). Without that they
  // are the start/goal shapes': a shape that says start has both as marks
  // (decision 0021), and when none does the starts are the shapes' colors
  // (the original).
  const bool problemMarks = root.attribute("slideMarks") == "problem";
  bool startMarks = false;
  // the uids the file gives its shapes (0 for none), for giveShapeUids
  std::vector<std::uint64_t> shapeUids;
  // the pictures the file holds, read or not: a shape's dropped is a loss
  const HeldImages held = heldImages(root);
  Keeper keep(puzzle.preserved());
  keep.attributes(root, {"version", "slideMarks"});

  for (const XmlElement& c : root.children) {
    if (c.name == "gridType") {
      keep.known(kSlotGridType);
      if (haveGrid) {
        error(c, "only one gridtype can be defined, and it must be before the first shape");
      }
      dropUnknown(report, c, {"type"});
      A::setGridType(puzzle, readGridType(c));
      haveGrid = true;
    } else if (c.name == "tray") {
      // a second one, or one that cannot be read, is kept as it is
      std::optional<tilted::Tray> tray = A::tray(puzzle) ? std::nullopt : readTray(c);
      if (tray) {
        keep.known(kSlotTray);
        dropUnknown(report, c,
                    {"size", "width", "height", "over", "down", "allowance", "placement", "shiftX",
                     "shiftY", "walls"});
        A::tray(puzzle) = std::move(tray);
      } else {
        keep.unknown(c);
      }
    } else if (c.name == "colors") {
      keep.known(kSlotColors);
      dropUnknown(report, c, {}, {"color"});
      for (const XmlElement& col : c.children) {
        if (col.name == "color") {
          dropUnknown(report, col, {"red", "green", "blue"});
          A::colors(puzzle).push_back(
              (asUnsigned(atoiOf(col.attribute("red"))) & 0xFF) |
              (asUnsigned(atoiOf(col.attribute("green"))) & 0xFF) << 8 |
              (asUnsigned(atoiOf(col.attribute("blue"))) & 0xFF) << 16);
        }
      }
    } else if (c.name == "images") {
      keep.known(kSlotImages);
      readImages(c, A::images(puzzle), report);
    } else if (c.name == "shapes") {
      keep.known(kSlotShapes);
      // without a grid type, the grid is cubes
      haveGrid = true;
      dropUnknown(report, c, {}, {"voxel"});
      for (const XmlElement& v : c.children) {
        if (v.name == "voxel") {
          startMarks = startMarks || v.findAttribute("start") != nullptr;
          std::unique_ptr<Voxel> shape = readVoxel(v, puzzle.getGridType(), held, report);
          shapeUids.push_back(shape->getUid());
          puzzle.addShape(std::move(shape));
        }
      }
    } else if (c.name == "rodSets") {
      keep.known(kSlotRodSets);
      readRodSets(c, puzzle, report);
    } else if (c.name == "problems") {
      keep.known(kSlotProblems);
      dropUnknown(report, c, {}, {"problem"});
      for (const XmlElement& p : c.children) {
        if (p.name == "problem") {
          (void)puzzle.appendProblem(readProblem(p, puzzle, report));
        }
      }
    } else if (c.name == "comment") {
      keep.known(kSlotComment);
      dropUnknown(report, c, {"popup"});
      if (c.findAttribute("popup") != nullptr) {
        puzzle.setCommentPopup(true);
      }
      puzzle.setComment(c.text);
    } else {
      keep.unknown(c);
    }
  }

  // a shape loses a picture the file does not have (a reference to
  // nothing), and one the file holds that was refused or whose part shown
  // misses it (a loss: a save writes neither)
  auto present = [&puzzle, &report, &held](ShapeImages stack) {
    std::erase_if(stack, [&puzzle, &report, &held](const ShapeImage& im) {
      const PuzzleImage* file = puzzle.findImage(im.id);
      if (file != nullptr && overlapsPicture(im.src, file->width, file->height)) {
        return false;
      }
      report.add(file != nullptr || holdsImage(held, im.id) ? RepairKind::PicturesLost
                                                            : RepairKind::PicturesDropped);
      return true;
    });
    return stack;
  };
  for (unsigned int s = 0; s < puzzle.getNumberOfShapes(); s++) {
    Voxel& v = puzzle.getShape(s);
    v.setImages(present(v.getImages()));
    TrayBorder b = v.getBorder();
    b.images = present(b.images);
    v.setBorder(b);
  }

  // only a cube-grid puzzle has a tilted tray
  if (puzzle.getGridType().getType() != GridKind::Bricks && A::tray(puzzle)) {
    A::tray(puzzle).reset();
    report.add(RepairKind::TrayOffGrid);
  }
  // a stacking puzzle has a board, even when its file has none
  if (puzzle.getGridType().getType() == GridKind::Stacking && puzzle.rodSetCount() == 0) {
    puzzle.addRodSet();
    report.add(RepairKind::StackingBoard);
  }
  if (puzzle.getGridType().getType() == GridKind::Sliding && !problemMarks) {
    if (startMarks) {
      const sliding::AdoptedMarks adopted = sliding::adoptBoardMarks(puzzle);
      report.add(RepairKind::ShapeStarts, adopted.boards);
      report.add(RepairKind::ShapeMarksDropped, adopted.dropped);
    } else {
      const sliding::LegacyStarts converted = sliding::convertLegacyStarts(puzzle);
      report.add(RepairKind::SlideColorStarts, converted.boards);
      report.add(RepairKind::ShapeMarksDropped, converted.adopted.dropped);
    }
  }
  report.add(RepairKind::ProblemUids, giveUids(puzzle));
  report.add(RepairKind::ShapeUids, giveShapeUids(puzzle, shapeUids));
  // What marks a shape still carries are no file's: the writer writes a
  // shape's none (an older model's goal map; a puzzle whose marks are its
  // problems', or not sliding, has its shapes' cleared below).
  for (unsigned int s = 0; s < puzzle.getNumberOfShapes(); s++) {
    const Voxel& v = puzzle.getShape(s);
    if (v.hasStartPieces() || v.hasGoalPieces()) {
      report.add(RepairKind::ShapeMarksDropped);
    }
  }
  if (problemMarks || puzzle.getGridType().getType() != GridKind::Sliding) {
    // the marks are the problems': a shape carries none; and only the
    // sliding grid has marks at all (its grid classes alone move them as
    // the cells move: cleanup item 11.4)
    for (unsigned int s = 0; s < puzzle.getNumberOfShapes(); s++) {
      puzzle.getShape(s).clearMarks();
    }
  }

  return puzzle;
}

}  // namespace

namespace {

/// What a reader answers when something it did not foresee was thrown: a
/// number of the file that breaks an invariant of the model (InternalError,
/// from an SL_ASSERT), or a size it asks for that there is no memory for. A
/// file is untrusted: whatever is wrong with it, reading it ends with a
/// message, never with the exception (cleanup item 16.2).
std::unexpected<Error> unreadable(const std::exception& e) {
  return fail(Errc::ParseError, std::string("the file could not be read: ") + e.what());
}

}  // namespace

Result<Puzzle> readPuzzle(const XmlElement& root, LoadReport* report) {
  try {
    // filled apart and given back only whole: a refused file leaves the
    // caller's report as it was
    LoadReport read;
    if (report != nullptr) {
      read.reader = report->reader;
    }
    Puzzle puzzle = readPuzzleElement(root, read);
    if (report != nullptr) {
      *report = std::move(read);
    }
    return puzzle;
  } catch (const ReadError& e) {
    return fail(Errc::ParseError, e.what());
  } catch (const std::exception& e) {
    return unreadable(e);
  }
}

Result<Puzzle> parsePuzzle(std::string_view xml, LoadReport* report) {
  try {
    Result<XmlElement> root = parseXmlDocument(xml);
    if (!root) {
      return std::unexpected(root.error());
    }
    return readPuzzle(*root, report);
  } catch (const std::exception& e) {
    return unreadable(e);
  }
}

Result<Puzzle> loadPuzzle(const std::filesystem::path& path, LoadReport* report) {
  try {
    Result<std::string> data = readMaybeGzipFile(path);
    if (!data) {
      return std::unexpected(data.error());
    }
    Result<Puzzle> puzzle = parsePuzzle(*data, report);
    if (!puzzle) {
      return fail(puzzle.error().code, path.string() + ": " + puzzle.error().message);
    }
    return puzzle;
  } catch (const std::exception& e) {
    return unreadable(e);
  }
}

std::optional<Release> parseRelease(std::string_view text) {
  Release out;
  std::array<std::uint32_t*, 3> parts{&out.x, &out.y, &out.z};
  std::size_t at = 0;
  for (std::size_t i = 0; i < parts.size(); i++) {
    std::size_t end = at;
    while (end < text.size() && text[end] >= '0' && text[end] <= '9') {
      end++;
    }
    // 9 digits at most: a part always fits, and no file's number is longer
    if (end == at || end - at > 9) {
      return std::nullopt;
    }
    std::uint32_t v = 0;
    for (std::size_t k = at; k < end; k++) {
      v = v * 10U + static_cast<std::uint32_t>(text[k] - '0');
    }
    *parts[i] = v;
    if (end == text.size()) {
      return out;
    }
    if (text[end] != '.') {
      return std::nullopt;
    }
    at = end + 1;
  }
  return std::nullopt;
}

std::string_view fileVersionFor(std::string_view release) {
  const std::optional<Release> r = parseRelease(release);
  const bool whole = std::count(release.begin(), release.end(), '.') == 2;
  return r && whole && *r != Release{} ? release : kFormatVersion;
}

LoadReport::LoadReport(std::string_view reader) {
  if (const std::optional<Release> r = parseRelease(reader); r && *r != Release{}) {
    this->reader = r;
  }
}

void LoadReport::add(RepairKind kind, std::uint64_t count) {
  if (count == 0) {
    return;
  }
  auto at = std::find_if(repairs.begin(), repairs.end(),
                         [kind](const Repair& r) { return r.kind >= kind; });
  if (at == repairs.end() || at->kind != kind) {
    at = repairs.insert(at, Repair{kind, 0});
  }
  constexpr std::uint64_t kMost = std::numeric_limits<std::uint32_t>::max();
  at->count = static_cast<std::uint32_t>(std::min(kMost, at->count + count));
}

std::uint32_t LoadReport::count(RepairKind kind) const {
  const auto at = std::find_if(repairs.begin(), repairs.end(),
                               [kind](const Repair& r) { return r.kind == kind; });
  return at != repairs.end() ? at->count : 0;
}

bool LoadReport::has(RepairClass cls) const {
  return std::any_of(repairs.begin(), repairs.end(),
                     [cls](const Repair& r) { return repairClass(r.kind) == cls; });
}

RepairClass repairClass(RepairKind kind) {
  switch (kind) {
    case RepairKind::SlideColorStarts:
      return RepairClass::Conversion;
    // (what the file holds and a save drops)
    case RepairKind::ShapeMarksDropped:
    case RepairKind::PicturesLost:
    case RepairKind::TrayOffGrid:
    case RepairKind::PendingDropped:
    case RepairKind::GameDropped:
    case RepairKind::OtherTiltsDropped:
    case RepairKind::UnknownDropped:
    case RepairKind::TrayDropped:
    case RepairKind::SlideMarksLost:
    case RepairKind::OtherTiltsCleared:
      return RepairClass::Loss;
    // (what was missing or broken; of what is dropped, only references to
    // what the file does not have and items that hold nothing)
    case RepairKind::ProblemUids:
    case RepairKind::ShapeUids:
    case RepairKind::ShapeStarts:
    case RepairKind::PicturesDropped:
    case RepairKind::StackingBoard:
    case RepairKind::SecondsOnly:
    case RepairKind::SlideTimesPadded:
    case RepairKind::EmptyPendingDropped:
    case RepairKind::ShapeRefsCleared:
    case RepairKind::TrayRefit:
    case RepairKind::BoardsMoved:
      return RepairClass::Cleanup;
  }
  return RepairClass::Loss;
}

namespace detail {

void writePuzzleAttributes(XmlWriter& xml, const Puzzle& puzzle, std::string_view version) {
  xml.newAttrib("version", version);
  if (puzzle.getGridType().getType() == GridKind::Sliding) {
    // the starts and goals are the problems' (see readPuzzleElement)
    xml.newAttrib("slideMarks", "problem");
  }
  writeKeptAttributes(xml, puzzle.preserved());
}

void writeGridType(XmlWriter& xml, const Puzzle& puzzle) {
  xml.newTag("gridType");
  xml.newAttrib("type", static_cast<unsigned long>(puzzle.getGridType().getType()));
  xml.endTag("gridType");
}

void writeComment(XmlWriter& xml, const Puzzle& puzzle) {
  xml.newTag("comment");
  if (!puzzle.getComment().empty()) {
    if (puzzle.getCommentPopup()) {
      xml.newAttrib("popup", "");
    }
    xml.addContent(puzzle.getComment());
  }
  xml.endTag("comment");
}

}  // namespace detail

std::string writePuzzle(const Puzzle& puzzle, const PlayGames* games) {
  return writePuzzle(puzzle, PuzzleWrite{games, nullptr, nullptr});
}

std::string writePuzzle(const Puzzle& puzzle, const PuzzleWrite& write) {
  const PlayGames* games = write.games;
  SL_ASSERT(games == nullptr || games->size() == puzzle.getNumberOfProblems());
  SL_ASSERT(write.problems == nullptr ||
            write.problems->size() == puzzle.getNumberOfProblems());
  SL_ASSERT(write.shapeHistories == nullptr ||
            write.shapeHistories->size() == puzzle.getNumberOfShapes());
  const PreservedXml& kept = puzzle.preserved();
  XmlWriter xml;

  xml.newTag("puzzle");
  writePuzzleAttributes(xml, puzzle, write.version);

  writeKept(xml, kept, kSlotGridType);
  writeGridType(xml, puzzle);

  // the tilted tray, when the puzzle has one (decision 0045); the original
  // passes over the element
  writeKept(xml, kept, kSlotTray);
  if (puzzle.tray()) {
    writeTray(xml, *puzzle.tray());
  }

  writeKept(xml, kept, kSlotColors);
  xml.newTag("colors");
  for (const std::uint32_t c : PuzzleFileAccess::colors(puzzle)) {
    xml.newTag("color");
    xml.newAttrib("red", (c >> 0) & 0xFF);
    xml.newAttrib("green", (c >> 8) & 0xFF);
    xml.newAttrib("blue", (c >> 16) & 0xFF);
    xml.endTag("color");
  }
  xml.endTag("colors");

  // the pictures some shape shows; none, no element (decision 0038)
  writeKept(xml, kept, kSlotImages);
  if (std::any_of(puzzle.images().begin(), puzzle.images().end(),
                  [&puzzle](const PuzzleImage& im) { return puzzle.imageUsed(im.id); })) {
    xml.newTag("images");
    for (const PuzzleImage& im : puzzle.images()) {
      if (puzzle.imageUsed(im.id)) {
        xml.newTag("image");
        xml.newAttrib("id", im.id);
        xml.newAttrib("type", im.type);
        xml.newAttrib("width", im.width);
        xml.newAttrib("height", im.height);
        xml.addContent(base64Encode(*im.bytes));
        xml.endTag("image");
      }
    }
    xml.endTag("images");
  }

  writeKept(xml, kept, kSlotShapes);
  xml.newTag("shapes");
  for (unsigned int i = 0; i < puzzle.getNumberOfShapes(); i++) {
    writeVoxel(xml, puzzle.getShape(i), true, true,
               write.shapeHistories != nullptr ? (*write.shapeHistories)[i] : nullptr);
  }
  xml.endTag("shapes");

  writeKept(xml, kept, kSlotRodSets);
  writeRodSets(xml, puzzle);

  writeKept(xml, kept, kSlotProblems);
  xml.newTag("problems");
  for (unsigned int i = 0; i < puzzle.getNumberOfProblems(); i++) {
    // (the puzzle's own problem is not looked at where another is given:
    // a run may be writing it)
    const ProblemWrite in = write.problems != nullptr ? (*write.problems)[i] : ProblemWrite{};
    const Problem& prob = in.problem != nullptr ? *in.problem : puzzle.getProblem(i);
    const PlayGame* game = games != nullptr ? (*games)[i] : &prob.getPlayState();
    writeProblem(xml, puzzle, prob, game != nullptr ? *game : PlayGame{}, kProblemAll, nullptr,
                 in.history);
  }
  xml.endTag("problems");

  writeKept(xml, kept, kSlotComment);
  writeComment(xml, puzzle);
  writeKept(xml, kept, kSlotComment + 1);

  xml.endTag("puzzle");
  return xml.str();
}

Result<void> savePuzzle(const Puzzle& puzzle, const std::filesystem::path& path,
                        const PlayGames* games) {
  return writeGzipFile(path, writePuzzle(puzzle, games));
}

Result<void> savePuzzle(const Puzzle& puzzle, const std::filesystem::path& path,
                        const PuzzleWrite& write) {
  return writeGzipFile(path, writePuzzle(puzzle, write));
}

// ---- the parts of the file, as text ---------------------------------------------

std::string problemText(const Puzzle& puzzle, const Problem& problem, unsigned int parts,
                        const PlaceNames* names, const PlayGame& play) {
  XmlWriter xml;
  writeProblem(xml, puzzle, problem, play, parts, names);
  return xml.str();
}

std::string problemDefinitionText(const Puzzle& puzzle, const Problem& problem,
                                  const PlaceNames* names) {
  // the definition alone (no name, no results), and no uid: as giveUids
  // takes a problem's definition; and none of the XML this version does
  // not read (another version's, kept with the problem: decision 0008),
  // which the user does not see
  Problem def = problem.copyDefinition();
  ProblemFileAccess::uid(def) = 0;
  def.preserved() = PreservedXml{};
  XmlWriter xml;
  writeProblem(xml, puzzle, def, PlayGame{}, kProblemDefinition | kProblemLayout, names);
  return xml.str();
}

std::uint64_t placeMadeShapeUid(const Voxel& shape, unsigned int place) {
  return placeUid(shape, place, 0);
}

bool problemUidIsPlaceMade(const Puzzle& puzzle, unsigned int place) {
  return uidIsPlaceMade(puzzle, place);
}

std::string shapeAttributesText(const Voxel& shape) {
  XmlWriter xml;
  writeVoxel(xml, shape, false, false);
  return xml.str();
}

std::string trayText(const Puzzle& puzzle) {
  if (!puzzle.tray()) {
    return {};
  }
  XmlWriter xml;
  writeTray(xml, *puzzle.tray());
  return xml.str();
}

std::string rodSetText(const stacking::RodSet& rodSet) {
  XmlWriter xml;
  writeRodSet(xml, rodSet);
  return xml.str();
}

std::string notesText(const Puzzle& puzzle) {
  XmlWriter xml;
  writeComment(xml, puzzle);
  return xml.str();
}

std::string restText(const Puzzle& puzzle) {
  XmlWriter xml;
  xml.newTag("puzzle");
  // (the format's mark, whatever version a save writes: which release
  // writes the file is no change of what it holds)
  writePuzzleAttributes(xml, puzzle, kFormatVersion);
  writeGridType(xml, puzzle);
  // (the kept children, whatever their place among the known ones)
  for (const PreservedXml::Child& c : puzzle.preserved().children) {
    xml.writeElement(c.element);
  }
  xml.endTag("puzzle");
  return xml.str();
}

namespace {

// The text of unrecognizedData: each line indented two spaces a level.
class Skeleton {
 public:
  void attributes(const std::vector<XmlAttribute>& attributes) {
    for (const XmlAttribute& a : attributes) {
      attribute(a.name, a.value);
    }
  }

  void attribute(std::string_view name, std::string_view value) {
    out_ += ' ';
    out_ += name;
    out_ += "=\"";
    escape(value);
    out_ += '"';
  }

  // A start tag left open for its attributes: close() or end() it.
  void start(std::string_view name) {
    indent();
    out_ += '<';
    out_ += name;
  }

  // The start tag closed, its content on the lines below, `label` its
  // comment.
  void close(std::string_view label) {
    out_ += '>';
    comment(label);
    depth_++;
  }

  // The start tag closed as an empty element.
  void end(std::string_view label) {
    out_ += "/>";
    comment(label);
  }

  // The end tag of the element close() left open.
  void finish(std::string_view name) {
    depth_--;
    indent();
    out_ += "</";
    out_ += name;
    out_ += ">\n";
  }

  // An element the reader did not know, whole.
  void element(const XmlElement& e) {
    start(e.name);
    attributes(e.attributes);
    if (e.children.empty() && e.text.empty()) {
      end("");
      return;
    }
    if (e.children.empty()) {
      out_ += '>';
      escape(e.text);
      out_ += "</";
      out_ += e.name;
      out_ += ">\n";
      return;
    }
    close("");
    for (const XmlElement& c : e.children) {
      element(c);
    }
    finish(e.name);
  }

  [[nodiscard]] std::string take() { return std::move(out_); }

 private:
  void indent() { out_.append(static_cast<std::size_t>(depth_) * 2, ' '); }

  void comment(std::string_view label) {
    if (!label.empty()) {
      out_ += " <!-- ";
      out_ += label;
      out_ += " -->";
    }
    out_ += '\n';
  }

  void escape(std::string_view text) {
    for (const char ch : text) {
      switch (ch) {
        case '&':
          out_ += "&amp;";
          break;
        case '<':
          out_ += "&lt;";
          break;
        case '>':
          out_ += "&gt;";
          break;
        case '"':
          out_ += "&quot;";
          break;
        case '\'':
          out_ += "&apos;";
          break;
        default:
          out_ += ch;
      }
    }
  }

  std::string out_;
  int depth_ = 0;
};

std::uint32_t piecesOf(const PreservedXml& kept) {
  return static_cast<std::uint32_t>(kept.attributes.size() + kept.children.size());
}

std::string labelOf(const std::vector<std::string>& labels, unsigned int place) {
  return place < labels.size() ? labels[place] : std::string();
}

}  // namespace

Unrecognized unrecognizedData(const Puzzle& puzzle, const std::vector<std::string>& shapeLabels,
                              const std::vector<std::string>& problemLabels) {
  Unrecognized out;
  const PreservedXml& kept = puzzle.preserved();
  out.pieces += piecesOf(kept);
  std::vector<unsigned int> shapes;
  for (unsigned int i = 0; i < puzzle.getNumberOfShapes(); i++) {
    const std::size_t n = puzzle.getShape(i).getExtraAttributes().size();
    if (n != 0) {
      shapes.push_back(i);
      out.pieces += static_cast<std::uint32_t>(n);
    }
  }
  std::vector<unsigned int> problems;
  for (unsigned int p = 0; p < puzzle.getNumberOfProblems(); p++) {
    const Problem& problem = puzzle.getProblem(p);
    std::uint32_t n = piecesOf(problem.preserved());
    for (unsigned int s = 0; s < problem.getNumberOfSavedSolutions(); s++) {
      n += piecesOf(problem.getSavedSolution(s).preserved());
    }
    if (n != 0) {
      problems.push_back(p);
      out.pieces += n;
    }
  }
  if (out.pieces == 0) {
    return out;
  }

  Skeleton text;
  // the puzzle's own unknown elements stand where they stood among the
  // shapes and the problems (writePuzzle)
  const auto keptBefore = [&](unsigned int from, unsigned int to) {
    for (const PreservedXml::Child& c : kept.children) {
      if (c.slot >= from && c.slot <= to) {
        text.element(c.element);
      }
    }
  };
  text.start("puzzle");
  text.attributes(kept.attributes);
  if (kept.children.empty() && shapes.empty() && problems.empty()) {
    text.end("");
    out.text = text.take();
    return out;
  }
  text.close("");
  keptBefore(0, kSlotShapes);
  if (!shapes.empty()) {
    text.start("shapes");
    text.close("");
    for (const unsigned int i : shapes) {
      const Voxel& v = puzzle.getShape(i);
      text.start("voxel");
      if (!v.getName().empty()) {
        text.attribute("name", v.getName());
      }
      for (const auto& [name, value] : v.getExtraAttributes()) {
        text.attribute(name, value);
      }
      text.end(labelOf(shapeLabels, i));
    }
    text.finish("shapes");
  }
  keptBefore(kSlotShapes + 1, kSlotProblems);
  if (!problems.empty()) {
    text.start("problems");
    text.close("");
    for (const unsigned int p : problems) {
      const Problem& problem = puzzle.getProblem(p);
      const PreservedXml& own = problem.preserved();
      text.start("problem");
      if (!problem.getName().empty()) {
        text.attribute("name", problem.getName());
      }
      text.attributes(own.attributes);
      std::vector<unsigned int> solutions;
      for (unsigned int s = 0; s < problem.getNumberOfSavedSolutions(); s++) {
        if (!problem.getSavedSolution(s).preserved().empty()) {
          solutions.push_back(s);
        }
      }
      if (own.children.empty() && solutions.empty()) {
        text.end(labelOf(problemLabels, p));
        continue;
      }
      text.close(labelOf(problemLabels, p));
      // (where writeProblem puts them: before the solutions or after)
      for (const PreservedXml::Child& c : own.children) {
        if (c.slot <= kSlotSolutions) {
          text.element(c.element);
        }
      }
      if (!solutions.empty()) {
        const char* tag =
            problem.getSolutionsWithRotations() ? "solutionsWithRotations" : "solutions";
        text.start(tag);
        text.close("");
        for (const unsigned int s : solutions) {
          const PreservedXml& sol = problem.getSavedSolution(s).preserved();
          const std::string label = "solution " + std::to_string(s + 1);
          text.start("solution");
          text.attributes(sol.attributes);
          if (sol.children.empty()) {
            text.end(label);
            continue;
          }
          text.close(label);
          for (const PreservedXml::Child& c : sol.children) {
            text.element(c.element);
          }
          text.finish("solution");
        }
        text.finish(tag);
      }
      for (const PreservedXml::Child& c : own.children) {
        if (c.slot > kSlotSolutions) {
          text.element(c.element);
        }
      }
      text.finish("problem");
    }
    text.finish("problems");
  }
  keptBefore(kSlotProblems + 1, ~0U);
  text.finish("puzzle");
  out.text = text.take();
  return out;
}

}  // namespace sl::io
