// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

/// @file
/// What the files of the puzzle file share (puzzle_file.cpp and
/// puzzle_file_{voxel,solution,problem,tray}.cpp, one an element: its
/// reader, its writer and its known attributes; cleanup item 21.5): the
/// model's write access, the reading helpers, the bounds on a file's
/// numbers, the writer positions of the known children, and each
/// element's reader and writer. Internal to them.

#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/io/xml_document.h"
#include "shapelogic/io/xml_writer.h"
#include "shapelogic/model/assembly.h"
#include "shapelogic/model/disassembly.h"
#include "shapelogic/model/problem.h"
#include "shapelogic/model/puzzle.h"
#include "shapelogic/model/solution.h"
#include "shapelogic/model/tilted_tray.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace sl {

// Write access to the model for the reader. Defined here so the model's
// public API keeps its checks.
struct PuzzleFileAccess {
  static std::vector<std::uint32_t>& colors(Puzzle& p) { return p.colors_; }
  static void setGridType(Puzzle& p, GridType gt) { p.gt_ = gt; }
  static const std::vector<std::uint32_t>& colors(const Puzzle& p) { return p.colors_; }
  static std::vector<PuzzleImage>& images(Puzzle& p) { return p.images_; }
  static std::optional<tilted::Tray>& tray(Puzzle& p) { return p.tray_; }
};

struct ProblemFileAccess {
  static std::vector<Part>& parts(Problem& p) { return p.parts_; }
  static unsigned int& result(Problem& p) { return p.result_; }
  static unsigned int& goal(Problem& p) { return p.goal_; }
  static std::vector<Solution>& solutions(Problem& p) { return p.solutions_; }
  static int& sortedBy(Problem& p) { return p.sortedBy_; }
  static bool& solutionsWithRotations(Problem& p) { return p.solutionsWithRotations_; }
  static std::set<std::uint32_t>& colorConstraints(Problem& p) { return p.colorConstraints_; }
  static ProblemState& state(Problem& p) { return p.state_; }
  static std::uint64_t& numAssemblies(Problem& p) { return p.numAssemblies_; }
  static std::uint64_t& numSolutions(Problem& p) { return p.numSolutions_; }
  static std::uint64_t& usedMs(Problem& p) { return p.usedMs_; }
  static std::string& assemblerState(Problem& p) { return p.assemblerState_; }
  static std::string& assemblerVersion(Problem& p) { return p.assemblerVersion_; }
  static unsigned int& maxHoles(Problem& p) { return p.maxHoles_; }
  static std::uint64_t& uid(Problem& p) { return p.uid_; }
  static unsigned int resultRaw(const Problem& p) { return p.result_; }
};

}  // namespace sl

namespace sl::io::detail {

// ---- reading helpers ------------------------------------------------------------

/// A file the reader cannot accept; turned into a Result at the top.
class ReadError : public std::runtime_error {
 public:
  ReadError(const std::string& what, int line)
      : std::runtime_error(line > 0 ? what + " (line " + std::to_string(line) + ")" : what) {}
};

[[noreturn]] inline void error(const XmlElement& e, const std::string& what) {
  throw ReadError(what, e.line);
}

/// The original's atoi(): strtol cast to int.
inline int atoiOf(const std::string& s) {
  return static_cast<int>(std::strtol(s.c_str(), nullptr, 10));
}

inline unsigned long strtoulOf(const std::string& s) { return std::strtoul(s.c_str(), nullptr, 10); }

inline unsigned long long strtoullOf(const std::string& s) {
  return std::strtoull(s.c_str(), nullptr, 10);
}

/// Collects unknown attributes and child elements into a PreservedXml, with
/// each kept child's slot: one past the writer position of the last known
/// child before it.
class Keeper {
 public:
  explicit Keeper(PreservedXml& p) : p_(p) {}

  void attributes(const XmlElement& e, std::initializer_list<std::string_view> known) {
    for (const XmlAttribute& a : e.attributes) {
      if (std::find(known.begin(), known.end(), a.name) == known.end()) {
        p_.attributes.push_back(a);
      }
    }
  }

  /// A known child with writer position `pos` was read.
  void known(unsigned int pos) { slot_ = std::max(slot_, pos + 1); }

  /// An unknown child: keep it.
  void unknown(const XmlElement& c) { p_.children.push_back(PreservedXml::Child{slot_, c}); }

 private:
  PreservedXml& p_;
  unsigned int slot_ = 0;
};

/// What an element holds that its reader neither reads nor keeps (an
/// element without a Keeper): each attribute not among `attributes` and
/// each child not named among `children` is one. Its text is the reader's.
/// The open report counts them (RepairKind::UnknownDropped), so a newer
/// version's file says what a save would lose.
inline std::uint32_t unknownIn(const XmlElement& e,
                               std::initializer_list<std::string_view> attributes,
                               std::initializer_list<std::string_view> children = {}) {
  std::uint32_t n = 0;
  for (const XmlAttribute& a : e.attributes) {
    if (std::find(attributes.begin(), attributes.end(), a.name) == attributes.end()) {
      n++;
    }
  }
  for (const XmlElement& c : e.children) {
    if (std::find(children.begin(), children.end(), c.name) == children.end()) {
      n++;
    }
  }
  return n;
}

/// The same counted into `report` (RepairKind::UnknownDropped).
inline void dropUnknown(LoadReport& report, const XmlElement& e,
                        std::initializer_list<std::string_view> attributes,
                        std::initializer_list<std::string_view> children = {}) {
  report.add(RepairKind::UnknownDropped, unknownIn(e, attributes, children));
}

/// A known attribute whose value is none of `known` (a newer version's,
/// read as the default): one piece of data dropped. A missing or empty one
/// is the default itself.
inline void dropUnknownValue(LoadReport& report, const std::string& value,
                             std::initializer_list<std::string_view> known) {
  if (!value.empty() && std::find(known.begin(), known.end(), value) == known.end()) {
    report.add(RepairKind::UnknownDropped);
  }
}

// A file is untrusted (cleanup item 16.2): what it gives is bounded before
// it is used as a size, an index or a term of a sum.

/// How far from zero a position in a file may lie: a placement, a state's
/// offset, a hotspot, a rotation's pivot. Pieces lie within their result,
/// at most 65536 cells a side, and a piece taken off the puzzle stands a
/// few times movement::kRemovedScale away; sums and differences of a few
/// such numbers stay far inside an int.
inline constexpr int kMaxFileCoordinate = 1 << 20;

/// The most moves a file's sliding search may say it searched: each has an
/// entry in the problem's list of times. No search reaches this (a move
/// here would take a level of its own on the disk).
inline constexpr std::uint64_t kMaxSlideDepth = std::uint64_t{1} << 20;

/// The start or goal marks of a sliding puzzle as a file lists them: one
/// comma-separated number per cell. set(i, mark) is called for each cell
/// below `cells` that has a number.
template <class Set>
void readMarkList(const std::string& attr, unsigned int cells, Set set) {
  if (attr.empty()) {
    return;
  }
  unsigned int gi = 0;
  unsigned int val = 0;
  bool inNum = false;
  for (std::size_t pos = 0; pos <= attr.size(); pos++) {
    const char ch = pos < attr.size() ? attr[pos] : ',';
    if (ch >= '0' && ch <= '9') {
      val = val * 10 + static_cast<unsigned int>(ch - '0');
      inNum = true;
    } else if (ch == ',') {
      if (inNum && gi < cells) {
        set(gi, static_cast<unsigned char>(val));
      }
      gi++;
      val = 0;
      inNum = false;
    }
  }
}

// ---- problems -------------------------------------------------------------------

// Writer positions of the known children of <problem>.
enum ProblemSlot : unsigned int {
  kSlotParts = 0,
  kSlotResult,
  kSlotGoal,
  kSlotStacking,
  kSlotSlideMarks,
  kSlotSolverOptions,
  kSlotBitmap,
  kSlotAssembler,
  kSlotPending,
  kSlotSolutions,
  kSlotOtherTilts,
  kSlotPlay,
};

// ---- the puzzle -----------------------------------------------------------------

// Writer positions of the known children of <puzzle>.
enum PuzzleSlot : unsigned int {
  kSlotGridType = 0,
  kSlotTray,
  kSlotColors,
  kSlotImages,
  kSlotShapes,
  kSlotRodSets,
  kSlotProblems,
  kSlotComment,
};

// ---- writing --------------------------------------------------------------------

inline void writeKept(XmlWriter& xml, const PreservedXml& p, unsigned int slot) {
  for (const PreservedXml::Child& c : p.children) {
    if (c.slot == slot) {
      xml.writeElement(c.element);
    }
  }
}

inline void writeKeptAttributes(XmlWriter& xml, const PreservedXml& p) {
  for (const XmlAttribute& a : p.attributes) {
    xml.newAttrib(a.name, a.value);
  }
}

// ---- each element's reader and writer (its file) ------------------------------

/// The ids of the <image> elements a file has, read or refused (heldImages):
/// a shape's picture of one of them that is dropped is a loss of the file's
/// (RepairKind::PicturesLost), one of another id a reference to nothing
/// (RepairKind::PicturesDropped).
using HeldImages = std::vector<int>;

/// The ids of the root's <images> children named <image> whose id reads as
/// one (a number, not negative), whether the reader keeps the image or not.
HeldImages heldImages(const XmlElement& root);

/// Whether the file holds an <image> of `id` (HeldImages).
bool holdsImage(const HeldImages& held, int id);

/// A <voxel>: what it drops goes into `report` (its pictures that cannot be
/// read, by whether the file holds them: `held`; its values this version
/// does not know).
std::unique_ptr<Voxel> readVoxel(const XmlElement& e, GridType gt, const HeldImages& held,
                                 LoadReport& report);

Assembly readAssembly(const XmlElement& e, unsigned int pieces, GridType gt);

Solution readSolution(const XmlElement& e, unsigned int pieces, GridType gt);

/// <rodSets>: each <rodSet> a board; anything else is skipped, as the
/// original did (and counted into `report` as unknown).
void readRodSets(const XmlElement& e, Puzzle& puzzle, LoadReport& report);

// Every problem a uid of its own (decision 0044), once the problems are as
// the file means them. A problem the file gives none gets one made from
// its place in the file and its definition, so that the same file opened
// again, or in another window, names its problems' searches as before,
// and two problems alike in every cell are told apart; so does a problem
// whose uid an earlier one has (copied by hand in the file). A problem
// paused by a version before uids keeps none, so its saved search, named
// without one, is still its own; of such problems with the same
// definition only the first does, as they shared one folder. Answers how
// many problems it gave a uid.
unsigned int giveUids(Puzzle& puzzle);
/// Whether the uid of the problem at `place` is the one giveUids makes for
/// it there as it is now (before it is kept apart from the uids taken),
/// with or without its stored Solver settings.
bool uidIsPlaceMade(const Puzzle& puzzle, unsigned int place);

// Every shape a uid of its own (decision 0044, amended), once the shapes are
// as the file means them (after the sliding grid's conversions, which may
// add boards). `fromFile` holds the uids the file gave its shapes. A shape
// whose uid is not among them (the file gave it none: Puzzle::addShape gave
// it a random one, or a conversion made it) gets one made from its place
// and its element (without uid and history), so that the same file opened
// again names its shapes as before; so does a shape whose uid an earlier
// one has (a version before shape uids kept `uid` as an attribute it did
// not know, and copied it with Duplicate), which drops the history copied
// with it. Answers how many shapes it gave a uid.
unsigned int giveShapeUids(Puzzle& puzzle, const std::vector<std::uint64_t>& fromFile);
/// The uid giveShapeUids makes for a shape at `place` whose file gave it
/// `fileUid` (0: none), before it is kept apart from the uids taken.
std::uint64_t placeUid(const Voxel& v, unsigned int place, std::uint64_t fileUid);

/// A uid as the file writes it: 16 lowercase hex digits.
std::string uidText(std::uint64_t uid);
/// A uid read from the file: exactly 16 lowercase hex digits; anything else
/// (or none) is 0, no uid, which giveUids and giveShapeUids settle.
std::uint64_t readUid(const std::string& text);
/// A history (`was`) as the file writes it: the digests newest first, each
/// as a uid is written, one space between.
std::string historyText(const std::vector<std::uint64_t>& history);
/// A history read from the file: the words that are digests as uidText
/// writes them, at most kMaxHistory; a word that is not is passed over.
std::vector<std::uint64_t> readHistory(const std::string& text);

/// A <problem>: what its reader repairs or drops goes into `report`.
Problem readProblem(const XmlElement& e, const Puzzle& puzzle, LoadReport& report);

/// The ShapeLogicMark bits a <voxel> holds (its attributes only).
std::uint32_t voxelMarks(const XmlElement& e);
/// The ShapeLogicMark bits a <problem> holds (its attributes and its
/// children, not what is inside them).
std::uint32_t problemMarks(const XmlElement& e);

/// <tray>: the tray of a Tilted Square puzzle. Nothing when a setting is
/// missing or out of range (an edited file can hold anything); the element
/// is then kept as the file has it. A square tray has `size`, a rectangle
/// `width` and `height` (writeTray()); either of those two, when there,
/// goes over `size`.
std::optional<tilted::Tray> readTray(const XmlElement& e);

/// A shape's element; with `whole` false, without its hotspot and its
/// cells (shapeAttributesText); with `identity` false, without its uid and
/// its history (`was`); with `history`, that as its `was` in the place of
/// its own (PuzzleWrite::shapeHistories).
void writeVoxel(XmlWriter& xml, const Voxel& v, bool whole = true, bool identity = true,
                const std::vector<std::uint64_t>* history = nullptr);

void writeAssembly(XmlWriter& xml, const Assembly& a);

void writeSolution(XmlWriter& xml, const Solution& sol, bool includeRotationFields);

/// The puzzle's <tray> (decision 0045). A square tray is written with
/// `size`, as every tray was before there were rectangles, so those files
/// read and write as they did; a rectangle with `width` and `height`.
void writeTray(XmlWriter& xml, const tilted::Tray& t);

/// A problem's <otherTilts> (decision 0056): what trying its pieces at the
/// other tilts of the tray found, a <tilt> each (`down`, `over`, `boards`,
/// `tried`, `assemblies`, `atLeast`, `finished`) with the assemblies kept,
/// each a <solution> as the problem's solutions are, with its board's
/// `shiftX` and `shiftY`. ShapeLogic's own: the original skips it. A tilt
/// that is none of those tried or whose numbers are not sound is left out;
/// an assembly is read as a solution's is, against `pieces`. What is left
/// out goes into `report`.
void readOtherTilts(const XmlElement& e, unsigned int pieces, GridType gt, Problem& prob,
                    LoadReport& report);
/// Written only when the problem holds any, so every other file is written
/// as before.
void writeOtherTilts(XmlWriter& xml, const Problem& prob);

/// The puzzle's <rodSets> (stacking::saveRodSets): on a stacking puzzle, or
/// when there are any.
void writeRodSets(XmlWriter& xml, const Puzzle& puzzle);

/// One <rodSet> of them.
void writeRodSet(XmlWriter& xml, const stacking::RodSet& r);

/// A problem's element, with `play` as its game (<play>; none for an empty
/// text): the document's live game, not always the problem's own. With
/// `parts` (ProblemPart bits), those parts of it alone; with `names`, the
/// shapes, colors and rod set it names by place written by name
/// (PlaceNames); with `history`, that as its `was` in the place of its own
/// (ProblemWrite).
void writeProblem(XmlWriter& xml, const Puzzle& puzzle, const Problem& prob,
                  const PlayGame& play, unsigned int parts = kProblemAll,
                  const PlaceNames* names = nullptr,
                  const std::vector<std::uint64_t>* history = nullptr);

/// The puzzle's own attributes (its `version`, `version` given, where a
/// sliding puzzle's marks are, and the kept ones) and its <gridType>.
void writePuzzleAttributes(XmlWriter& xml, const Puzzle& puzzle, std::string_view version);
void writeGridType(XmlWriter& xml, const Puzzle& puzzle);

/// The puzzle's <comment>.
void writeComment(XmlWriter& xml, const Puzzle& puzzle);

}  // namespace sl::io::detail
