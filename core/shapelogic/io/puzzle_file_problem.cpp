// SPDX-License-Identifier: GPL-3.0-or-later
// The <problem> element (puzzle_file_internal.h; cleanup item 21.5 moved
// it here from puzzle_file.cpp), with its stacking, its slide marks and its
// uid, and the puzzle's rod sets, read and written. Ported from the XML load
// and save code of src/lib/problem.cpp and the file part of
// src/lib/stacking.cpp (saveRodSets, loadRodSets, saveProblem,
// loadProblem, encodeRod, decodeRod, countAttribute).
#include "shapelogic/io/puzzle_file_internal.h"

#include "shapelogic/base/int_cast.h"
#include "shapelogic/model/sliding.h"
#include "shapelogic/model/stacking.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <map>
#include <span>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace sl::io::detail {

namespace {

// ---- stacking (stacking.cpp) --------------------------------------------------

/// Rods, or discs a rod holds, that a file may ask for (MAX_FILE_COUNT).
constexpr unsigned int kMaxFileCount = 1000;

/// An attribute as a count from 0 to `most`; `fallback` when it is missing
/// or not a number in range (an edited file can hold anything).
unsigned int countAttribute(const XmlElement& e, const char* name, unsigned int fallback,
                            unsigned int most) {
  const std::string str = e.attribute(name);
  if (str.empty()) {
    return fallback;
  }
  char* end = nullptr;
  const long v = std::strtol(str.c_str(), &end, 10);
  if (end == str.c_str() || v < 0 || static_cast<unsigned long>(v) > most) {
    return fallback;
  }
  return static_cast<unsigned int>(v);
}

/// A count of a game's <play> (moves, at): digits alone, at most
/// Problem::kMaxPlayMoves; -1 for anything else, missing included.
std::int64_t playCount(const std::string& str) {
  if (str.empty() || str.size() > 9 ||
      !std::all_of(str.begin(), str.end(), [](char c) { return c >= '0' && c <= '9'; })) {
    return -1;
  }
  const std::int64_t v = std::stoll(str);
  return v <= Problem::kMaxPlayMoves ? v : -1;
}

}  // namespace

void readRodSets(const XmlElement& e, Puzzle& puzzle, LoadReport& report) {
  dropUnknown(report, e, {}, {"rodSet"});
  for (const XmlElement& c : e.children) {
    if (c.name != "rodSet") {
      continue;
    }
    dropUnknown(report, c,
                {"name", "rods", "grow", "height", "sizeMatters", "distanceMatters", "moveOver",
                 "panex", "pocket", "channel"});
    stacking::RodSet r;
    r.name = c.attribute("name");
    r.rodCount = std::max(1U, countAttribute(c, "rods", r.rodCount, kMaxFileCount));
    r.growHeight = countAttribute(c, "grow", r.growHeight ? 1U : 0U, 1) != 0;
    r.definedHeight = std::max(1U, countAttribute(c, "height", r.definedHeight, kMaxFileCount));
    r.sizeMatters = countAttribute(c, "sizeMatters", r.sizeMatters ? 1U : 0U, 1) != 0;
    r.distanceMatters = countAttribute(c, "distanceMatters", r.distanceMatters ? 1U : 0U, 1) != 0;
    r.canMoveOver = countAttribute(c, "moveOver", r.canMoveOver ? 1U : 0U, 1) != 0;
    r.panexColumns = countAttribute(c, "panex", r.panexColumns ? 1U : 0U, 1) != 0;
    const unsigned int pocket = countAttribute(c, "pocket", 0, kMaxFileCount);
    if (pocket > 0) {
      r.pocketColumn = true;
      r.pocketHeight = pocket;
    }
    r.outsideChannel = countAttribute(c, "channel", r.outsideChannel ? 1U : 0U, 1) != 0;
    puzzle.addRodSet(r);
  }
}

namespace {

/// A rod's discs, "shape:copy,shape:copy", read as the original's stream
/// read them (decodeRod): it stops at the first thing that is not one.
std::vector<stacking::DiskRef> decodeRod(const std::string& str) {
  std::vector<stacking::DiskRef> rod;
  if (str.empty()) {
    return rod;
  }
  std::istringstream in(str);
  while (in.good()) {
    unsigned int shape = 0;
    unsigned int inst = 0;
    char colon = 0;
    in >> shape >> colon >> inst;
    if (!in.fail() && colon == ':') {
      rod.push_back(stacking::DiskRef{shape, inst});
    }
    if (in.peek() == ',') {
      in.get();
    }
  }
  return rod;
}

/// <start> or <goal>: a <rod> per rod; anything else is skipped (counted
/// into `report` as unknown).
stacking::StackMap readStackMap(const XmlElement& e, LoadReport& report) {
  stacking::StackMap map;
  dropUnknown(report, e, {}, {"rod"});
  for (const XmlElement& c : e.children) {
    if (c.name == "rod") {
      dropUnknown(report, c, {"pieces"});
      map.rods.push_back(decodeRod(c.attribute("pieces")));
    }
  }
  return map;
}

/// A problem's <stacking>: its rod set and the start and goal stacks.
void readStacking(const XmlElement& e, Problem& prob, LoadReport& report) {
  dropUnknown(report, e, {"rodSet"}, {"start", "goal"});
  const std::string id = e.attribute("rodSet");
  if (!id.empty()) {
    prob.setRodSetId(static_cast<unsigned int>(atoiOf(id)));
  }
  for (const XmlElement& c : e.children) {
    if (c.name == "start") {
      prob.editStart() = readStackMap(c, report);
    } else if (c.name == "goal") {
      prob.editGoal() = readStackMap(c, report);
    }
  }
}

/// The most cells a problem's <slideMarks> may name (a board is at most
/// 1024 cells each way; an edited file can hold anything).
constexpr unsigned int kMaxMarkCells = 1U << 30U;

/// A problem's <slideMarks>: its starts and goals on its board.
void readSlideMarks(const XmlElement& e, Problem& prob, LoadReport& report) {
  dropUnknown(report, e, {"start", "goal"});
  SlideMarks& marks = prob.editSlideMarks();
  marks.clear();
  for (int goal = 0; goal < 2; goal++) {
    // the last cell first, so the marks grow once
    std::vector<std::pair<unsigned int, unsigned int>> read;
    readMarkList(e.attribute(goal != 0 ? "goal" : "start"), kMaxMarkCells,
                 [&read](unsigned int i, unsigned int mark) {
                   if (mark != 0) {
                     read.emplace_back(i, mark);
                   }
                 });
    for (auto it = read.rbegin(); it != read.rend(); ++it) {
      marks.set(it->first, goal != 0, it->second);
    }
  }
}

}  // namespace

namespace {

// One number mixed into an FNV-1a hash, byte by byte.
void mixUid(std::uint64_t& h, std::uint64_t v) {
  for (int b = 0; b < 8; b++) {
    h ^= (v >> (8 * b)) & 0xFF;
    h *= 1099511628211ULL;
  }
}

// A problem's definition as giveUids hashes it: its element without its
// uid and without what a solve left.
std::string definitionForUid(const Puzzle& puzzle, const Problem& prob) {
  Problem def = prob.copyDefinition();
  ProblemFileAccess::uid(def) = 0;
  XmlWriter xml;
  writeProblem(xml, puzzle, def, def.getPlayState());
  return xml.str();
}

// FNV-1a over the place, the definition and the uid it had.
std::uint64_t placeUidOf(unsigned int place, std::uint64_t uid, const std::string& text) {
  std::uint64_t h = 14695981039346656037ULL;
  mixUid(h, place);
  mixUid(h, uid);
  for (const char ch : text) {
    mixUid(h, static_cast<unsigned char>(ch));
  }
  return h;
}

}  // namespace

bool uidIsPlaceMade(const Puzzle& puzzle, unsigned int place) {
  const Problem& prob = puzzle.getProblem(place);
  const std::uint64_t uid = prob.getUid();
  if (uid == 0) {
    return false;
  }
  const auto made = [&](const Problem& of) {
    std::uint64_t h = placeUidOf(place, 0, definitionForUid(puzzle, of));
    while (h == 0) {
      mixUid(h, h);
    }
    return h;
  };
  if (uid == made(prob)) {
    return true;
  }
  // (the app stores the Solver settings once the user sets one: a file
  // without uids had none of them yet)
  if (prob.getSolverOptions().empty()) {
    return false;
  }
  Problem bare = prob.copyDefinition();
  bare.setSolverOptions({});
  return uid == made(bare);
}

unsigned int giveUids(Puzzle& puzzle) {
  using A = ProblemFileAccess;
  std::set<std::uint64_t> seen;
  std::set<std::string> legacy;
  unsigned int given = 0;
  for (unsigned int i = 0; i < puzzle.getNumberOfProblems(); i++) {
    Problem& prob = puzzle.getProblem(i);
    std::uint64_t uid = prob.getUid();
    if (uid != 0 && seen.insert(uid).second) {
      continue;
    }
    const std::string text = definitionForUid(puzzle, prob);
    if (uid == 0 && prob.getSolveState() == ProblemState::Solving &&
        legacy.insert(text).second) {
      continue;
    }
    std::uint64_t h = placeUidOf(i, uid, text);
    while (h == 0 || seen.contains(h)) {
      mixUid(h, h);
    }
    A::uid(prob) = h;
    seen.insert(h);
    given++;
  }
  return given;
}

std::uint32_t problemMarks(const XmlElement& e) {
  std::uint32_t marks = 0;
  for (const XmlAttribute& a : e.attributes) {
    if (a.name == "uid") {
      marks |= kMarkUid;
    } else if (a.name == "was") {
      marks |= kMarkHistory;
    } else if (a.name == "slideGrid" || a.name == "slideLevelMs") {
      marks |= kMarkSlideCounts;
    }
  }
  for (const XmlElement& c : e.children) {
    if (c.name == "slideMarks") {
      marks |= kMarkSlideMarks;
    } else if (c.name == "play") {
      marks |= kMarkPlay;
    } else if (c.name == "otherTilts") {
      marks |= kMarkOtherTilts;
    }
  }
  return marks;
}

Problem readProblem(const XmlElement& e, const Puzzle& puzzle, LoadReport& report) {
  using A = ProblemFileAccess;
  Problem prob;
  prob.setName(e.attribute("name"));

  Keeper keep(prob.preserved());
  keep.attributes(e, {"name", "uid", "was", "state", "assemblies", "solutions", "time", "timeMs",
                      "searched", "searchDepth", "triedApart", "slideGrid", "slideLevelMs",
                      "slideCutMs", "slideCutMove", "slideCutSolveMs", "slideCutKeptMs",
                      "maxHoles"});

  // 16 hex digits; anything else is no uid, which giveUids settles
  A::uid(prob) = readUid(e.attribute("uid"));
  prob.setHistory(readHistory(e.attribute("was")));

  std::string str = e.attribute("maxHoles");
  if (!str.empty()) {
    A::maxHoles(prob) = asUnsigned(atoiOf(str));
  }

  str = e.attribute("state");
  if (!str.empty()) {
    const int st = atoiOf(str);
    if (st == 1 || st == 2 || st == 3) {
      A::state(prob) = static_cast<ProblemState>(st);
    } else if (st != 0) {
      // a state this version does not know: read as unsolved
      report.add(RepairKind::UnknownDropped);
    }
  }

  if (prob.getSolveState() != ProblemState::Unsolved) {
    // the original read these with atoi(); larger counts are kept here
    str = e.attribute("assemblies");
    if (!str.empty()) {
      A::numAssemblies(prob) = strtoullOf(str);
    }
    str = e.attribute("solutions");
    if (!str.empty()) {
      A::numSolutions(prob) = strtoullOf(str);
    }
    str = e.attribute("time");
    if (!str.empty()) {
      A::usedMs(prob) = 1000ull * strtoulOf(str);
      // (an older BurrTools wrote the seconds alone; a save writes both)
      if (e.attribute("timeMs").empty()) {
        report.add(RepairKind::SecondsOnly);
      }
    }
    str = e.attribute("timeMs");
    if (!str.empty()) {
      A::usedMs(prob) = strtoullOf(str);
    }
    std::uint64_t searched = 0;
    std::uint64_t depth = 0;
    std::uint64_t apart = 0;
    str = e.attribute("searched");
    if (!str.empty()) {
      searched = strtoullOf(str);
    }
    str = e.attribute("searchDepth");
    if (!str.empty()) {
      depth = strtoulOf(str);
    }
    str = e.attribute("triedApart");
    if (!str.empty()) {
      apart = strtoulOf(str);
    }
    prob.setSearchStats(searched, depth, apart);
    str = e.attribute("slideGrid");
    if (!str.empty()) {
      prob.setSlideGrid(static_cast<unsigned int>(strtoulOf(str)));
    }
    // each move's time, "-" for one not timed
    str = e.attribute("slideLevelMs");
    std::vector<std::uint64_t> ms;
    std::istringstream in(str);
    std::string v;
    while (in >> v) {
      ms.push_back(v == "-" ? kUntimedMs : strtoullOf(v));
    }
    // a sliding solve paused by a version that kept no times: the moves
    // searched are there, untimed, and the times go on from them
    // (the depth is what the file says: past any a search reaches, no list
    // is made for it, which would be gigabytes; the search pads its times
    // itself when it carries on)
    if (ms.empty() && depth > 0 && depth <= kMaxSlideDepth &&
        prob.getSolveState() == ProblemState::Solving && sliding::isSliding(puzzle)) {
      ms.assign(static_cast<std::size_t>(depth), kUntimedMs);
      report.add(RepairKind::SlideTimesPadded);
    }
    // the time a pause cut short of the move after the last one timed; of
    // any other move it is no longer the move to come (an older version,
    // which keeps the attributes it does not know, carried the search on
    // past it), and it is dropped. So is one written beside another solve
    // time (slideCutSolveMs): an older version solved over and paused at
    // the same move, its time rewritten, the cut's kept. None in a file of
    // an older version: 0. Of it, the time held in the work a pause kept
    // (slideCutKeptMs; none: nothing kept), never more than the whole.
    const std::uint64_t cutMove = strtoullOf(e.attribute("slideCutMove"));
    const std::uint64_t cutMs = strtoullOf(e.attribute("slideCutMs"));
    const std::string cutSolveMs = e.attribute("slideCutSolveMs");
    if (cutMs != 0 && cutMove != 0 && cutMove == ms.size() + 1 && !cutSolveMs.empty() &&
        strtoullOf(cutSolveMs) == prob.getUsedMs()) {
      prob.setSlideCut(SlideCutTime{
          cutMove, cutMs, std::min<std::uint64_t>(cutMs, strtoullOf(e.attribute("slideCutKeptMs")))});
    }
    prob.setSlideLevelMs(std::move(ms));
  }

  unsigned int pieces = 0;

  for (const XmlElement& c : e.children) {
    if (c.name == "shapes") {
      // the parts are saved as <shape> for historical reasons
      keep.known(kSlotParts);
      dropUnknown(report, c, {}, {"shape"});
      for (const XmlElement& s : c.children) {
        if (s.name != "shape") {
          continue;
        }
        dropUnknown(report, s, {"id", "count", "min", "max", "group"}, {"group"});

        str = s.attribute("id");
        if (str.empty()) {
          error(s, "a shape node must have an 'idt' attribute");
        }
        const auto id = static_cast<unsigned short>(atoiOf(str));

        unsigned short min = 0;
        unsigned short max = 0;
        str = s.attribute("count");
        if (!str.empty()) {
          min = max = static_cast<unsigned short>(atoiOf(str));
        } else if (!s.attribute("min").empty() && !s.attribute("max").empty()) {
          min = static_cast<unsigned short>(atoiOf(s.attribute("min")));
          max = static_cast<unsigned short>(atoiOf(s.attribute("max")));
          if (min > max) {
            error(s, "min of shape count must by <= max");
          }
        } else {
          min = max = 1;
        }

        const auto grp = static_cast<unsigned short>(atoiOf(s.attribute("group")));

        pieces += max;

        if (id >= puzzle.getNumberOfShapes()) {
          error(s, "the shape ids must be for valid shapes");
        }

        /* the groups are either one group attribute (all pieces in it) or a
         * list of <group> elements with a group and a count each */
        Part part{id, min, max, {}};
        if (grp != 0) {
          part.groups.push_back(PartGroup{grp, max});
        } else {
          for (const XmlElement& g : s.children) {
            if (g.name != "group") {
              continue;
            }
            dropUnknown(report, g, {"group", "count"});
            str = g.attribute("group");
            if (str.empty()) {
              error(g, "a group node must have a valid group attribute");
            }
            const auto gr = static_cast<unsigned short>(atoiOf(str));
            str = g.attribute("count");
            if (str.empty()) {
              error(g, "a group node must have a valid count attribute");
            }
            part.groups.push_back(PartGroup{gr, static_cast<unsigned short>(atoiOf(str))});
          }
        }
        A::parts(prob).push_back(std::move(part));
      }
    } else if (c.name == "result") {
      keep.known(kSlotResult);
      dropUnknown(report, c, {"id"});
      str = c.attribute("id");
      if (str.empty()) {
        error(c, "the result node must have an 'id' attribute with content");
      }
      A::result(prob) = asUnsigned(atoiOf(str));
    } else if (c.name == "goal") {
      keep.known(kSlotGoal);
      dropUnknown(report, c, {"id"});
      str = c.attribute("id");
      if (str.empty()) {
        error(c, "the goal node must have an 'id' attribute with content");
      }
      A::goal(prob) = asUnsigned(atoiOf(str));
    } else if (c.name == "stacking") {
      keep.known(kSlotStacking);
      readStacking(c, prob, report);
    } else if (c.name == "slideMarks") {
      keep.known(kSlotSlideMarks);
      readSlideMarks(c, prob, report);
    } else if (c.name == "solutions" || c.name == "solutionsWithRotations") {
      keep.known(kSlotSolutions);
      if (c.name == "solutionsWithRotations") {
        // the rotation-aware block wins; drop classic solutions read before it
        A::solutionsWithRotations(prob) = true;
        A::solutions(prob).clear();
        A::sortedBy(prob) = -1;
      } else if (prob.getSolutionsWithRotations()) {
        continue;  // a classic block after the rotation-aware one is ignored
      }
      dropUnknown(report, c, {}, {"solution"});
      for (const XmlElement& s : c.children) {
        if (s.name == "solution") {
          A::solutions(prob).push_back(readSolution(s, pieces, puzzle.getGridType()));
        }
      }
      prob.assignSolutionIds();
    } else if (c.name == "bitmap") {
      keep.known(kSlotBitmap);
      dropUnknown(report, c, {}, {"pair"});
      for (const XmlElement& p : c.children) {
        if (p.name != "pair") {
          continue;
        }
        dropUnknown(report, p, {"piece", "result"});
        str = p.attribute("piece");
        if (str.empty()) {
          error(p, "a pair node must have a piece attribute");
        }
        const auto piece = asUnsigned(atoiOf(str));
        str = p.attribute("result");
        if (str.empty()) {
          error(p, "a pair node must have a result attribute");
        }
        const auto result = asUnsigned(atoiOf(str));
        A::colorConstraints(prob).insert(piece << 16 | result);
      }
    } else if (c.name == "solverOptions") {
      keep.known(kSlotSolverOptions);
      // (every attribute is a setting; an element inside is not kept)
      report.add(RepairKind::UnknownDropped, c.children.size());
      std::map<std::string, std::string> opts;
      for (const XmlAttribute& a : c.attributes) {
        opts[a.name] = a.value;
      }
      prob.setSolverOptions(opts);
    } else if (c.name == "pending") {
      keep.known(kSlotPending);
      dropUnknown(report, c, {}, {"item"});
      for (const XmlElement& item : c.children) {
        if (item.name != "item") {
          continue;
        }
        dropUnknown(report, item, {"counted", "assembly", "solution"}, {"assembly"});
        std::optional<Assembly> assembly;
        for (const XmlElement& a : item.children) {
          if (a.name == "assembly") {
            assembly = readAssembly(a, pieces, puzzle.getGridType());
          }
        }
        // an item without an assembly is dropped: a loss of what else it
        // holds, nothing lost when it holds nothing
        if (assembly) {
          prob.addPending(PendingAssembly{std::move(*assembly),
                                          atoiOf(item.attribute("counted")) != 0,
                                          strtoullOf(item.attribute("assembly")),
                                          strtoullOf(item.attribute("solution"))});
        } else if (item.attributes.empty() && item.children.empty()) {
          report.add(RepairKind::EmptyPendingDropped);
        } else {
          report.add(RepairKind::PendingDropped);
        }
      }
    } else if (c.name == "assembler") {
      keep.known(kSlotAssembler);
      dropUnknown(report, c, {"version"});
      // the saved search position; without a version it is useless
      str = c.attribute("version");
      if (!str.empty()) {
        A::assemblerVersion(prob) = str;
        A::assemblerState(prob) = c.text;
      }
    } else if (c.name == "otherTilts") {
      keep.known(kSlotOtherTilts);
      readOtherTilts(c, pieces, puzzle.getGridType(), prob, report);
    } else if (c.name == "play") {
      keep.known(kSlotPlay);
      dropUnknown(report, c, {"moves", "at"});
      // the front end's text; a longer one than any game is dropped. The
      // counts are known when both are there and fit (a file of v2.3 has
      // none: its `at` is inside the text, which the front end reads)
      if (c.text.size() <= Problem::kMaxPlayStateBytes) {
        PlayGame game{c.text, playCount(c.attribute("moves")), playCount(c.attribute("at"))};
        if (game.moves < 0 || game.at < 0 || game.at > game.moves) {
          game.moves = -1;
          game.at = -1;
        }
        prob.setPlayState(std::move(game));
      } else {
        report.add(RepairKind::GameDropped);
      }
    } else {
      keep.unknown(c);
    }
  }

  // Every assembly places all the problem's pieces. Each was read against
  // the parts that stood before it; a file that lists parts after its
  // solutions would leave them short, and what walks a problem's pieces
  // reads an assembly's placements by their number.
  for (const Solution& sol : A::solutions(prob)) {
    if (sol.getAssembly().placementCount() != pieces) {
      error(e, "not the right number of placements in assembly");
    }
  }
  for (const PendingAssembly& p : prob.getPending()) {
    if (p.assembly.placementCount() != pieces) {
      error(e, "not the right number of placements in assembly");
    }
  }
  for (const TiltResult& t : prob.otherTilts()) {
    for (const TiltAssembly& a : t.kept) {
      if (a.assembly.placementCount() != pieces) {
        error(e, "not the right number of placements in assembly");
      }
    }
  }

  // a shape id that is not right is reset to "none"
  for (unsigned int* id : {&A::result(prob), &A::goal(prob)}) {
    if (*id >= puzzle.getNumberOfShapes()) {
      if (*id != kNoShape) {
        report.add(RepairKind::ShapeRefsCleared);
      }
      *id = kNoShape;
    }
  }

  return prob;
}

namespace {

/// A place as the file writes it, its number; under names (PlaceNames) the
/// name of what stands there, marked so that no name reads as a place. A
/// place the names do not reach (no shape, a rod set the puzzle lacks) stays
/// its number.
std::string placeName(const std::span<const std::uint64_t>* names, std::uint64_t place) {
  if (names == nullptr || place >= names->size()) {
    return std::to_string(place);
  }
  return "#" + std::to_string((*names)[place]);
}

/// A rod's discs as the file holds them (encodeRod).
std::string encodeRod(const std::vector<stacking::DiskRef>& rod, const PlaceNames* names) {
  std::string str;
  for (std::size_t i = 0; i < rod.size(); i++) {
    if (i != 0) {
      str += ',';
    }
    str += placeName(names != nullptr ? &names->shapes : nullptr, rod[i].shapeId);
    str += ':';
    str += std::to_string(rod[i].instance);
  }
  return str;
}

void writeStackMap(XmlWriter& xml, const char* tag, const stacking::StackMap& map,
                   const PlaceNames* names) {
  xml.newTag(tag);
  for (const std::vector<stacking::DiskRef>& rod : map.rods) {
    xml.newTag("rod");
    const std::string body = encodeRod(rod, names);
    if (!body.empty()) {
      xml.newAttrib("pieces", body);
    }
    xml.endTag("rod");
  }
  xml.endTag(tag);
}

/// A problem's <stacking> (stacking::saveProblem): written when it has a
/// rod set of the puzzle or stacks; a rod set the puzzle does not have is
/// not written.
void writeStacking(XmlWriter& xml, const Puzzle& puzzle, const Problem& prob,
                   const PlaceNames* names) {
  const bool valid = prob.rodSetValid(puzzle);
  if (!valid && prob.startStacks().rods.empty() && prob.goalStacks().rods.empty()) {
    return;
  }
  xml.newTag("stacking");
  if (valid) {
    xml.newAttrib("rodSet",
                  placeName(names != nullptr ? &names->rodSets : nullptr, prob.getRodSetId()));
  }
  writeStackMap(xml, "start", prob.startStacks(), names);
  writeStackMap(xml, "goal", prob.goalStacks(), names);
  xml.endTag("stacking");
}

/// A problem's <slideMarks>: the starts and goals of a sliding problem on
/// its board, a comma-separated mark per cell up to the last marked one
/// (a mark is a piece's shape index + 1; 0 for none). Written when it has
/// any.
void writeSlideMarks(XmlWriter& xml, const Problem& prob, const PlaceNames* names) {
  const SlideMarks& marks = prob.slideMarks();
  if (marks.empty()) {
    return;
  }
  xml.newTag("slideMarks");
  for (int goal = 0; goal < 2; goal++) {
    if (!marks.any(goal != 0)) {
      continue;
    }
    std::string list;
    for (std::size_t i = 0; i < marks.size(goal != 0); i++) {
      if (i != 0) {
        list += ',';
      }
      const unsigned int mark = marks.get(i, goal != 0);
      // (a mark is a piece's place + 1; none stays 0 under any names)
      list += mark == 0 || names == nullptr ? std::to_string(mark)
                                            : placeName(&names->shapes, mark - 1);
    }
    xml.newAttrib(goal != 0 ? "goal" : "start", list);
  }
  xml.endTag("slideMarks");
}

}  // namespace

void writeRodSets(XmlWriter& xml, const Puzzle& puzzle) {
  if (puzzle.getGridType().getType() != GridKind::Stacking && puzzle.rodSetCount() == 0) {
    return;
  }
  xml.newTag("rodSets");
  for (unsigned int i = 0; i < puzzle.rodSetCount(); i++) {
    writeRodSet(xml, puzzle.getRodSet(i));
  }
  xml.endTag("rodSets");
}

void writeRodSet(XmlWriter& xml, const stacking::RodSet& r) {
  xml.newTag("rodSet");
  if (!r.name.empty()) {
    xml.newAttrib("name", r.name);
  }
  xml.newAttrib("rods", r.rodCount);
  xml.newAttrib("grow", r.growHeight ? 1U : 0U);
  xml.newAttrib("height", r.definedHeight);
  xml.newAttrib("sizeMatters", r.sizeMatters ? 1U : 0U);
  xml.newAttrib("distanceMatters", r.distanceMatters ? 1U : 0U);
  xml.newAttrib("moveOver", r.canMoveOver ? 1U : 0U);
  if (r.panexColumns) {
    xml.newAttrib("panex", 1U);
  }
  if (r.pocketColumn) {
    xml.newAttrib("pocket", r.pocketHeight);
  }
  if (r.outsideChannel) {
    xml.newAttrib("channel", 1U);
  }
  xml.endTag("rodSet");
}

void writeProblem(XmlWriter& xml, const Puzzle& puzzle, const Problem& prob,
                  const PlayGame& play, unsigned int parts, const PlaceNames* names,
                  const std::vector<std::uint64_t>* history) {
  const PreservedXml& kept = prob.preserved();
  // Each attribute and child is of one part (ProblemPart), and written when
  // `parts` has it: what the document's comparison with its saved state
  // hashes is this writer's own text. The kept XML is the definition's.
  const bool definition = (parts & kProblemDefinition) != 0;
  const bool counts = (parts & kProblemCounts) != 0;
  const std::span<const std::uint64_t>* shapeNames = names != nullptr ? &names->shapes : nullptr;
  const std::span<const std::uint64_t>* colorNames = names != nullptr ? &names->colors : nullptr;

  xml.newTag("problem");

  if (definition && !prob.getName().empty()) {
    xml.newAttrib("name", prob.getName());
  }
  if ((parts & kProblemUid) != 0 && prob.getUid() != 0) {
    xml.newAttrib("uid", uidText(prob.getUid()));
  }
  const std::vector<std::uint64_t>& was = history != nullptr ? *history : prob.getHistory();
  if ((parts & kProblemHistory) != 0 && !was.empty()) {
    xml.newAttrib("was", historyText(was));
  }

  if (counts) {
    xml.newAttrib("state", static_cast<int>(prob.getSolveState()));

    if (prob.getSolveState() != ProblemState::Unsolved) {
      xml.newAttrib("assemblies", prob.getNumAssemblies());
      xml.newAttrib("solutions", prob.getNumSolutions());
      xml.newAttrib("time", prob.getUsedMs() / 1000);
      // the same to the millisecond; older versions read only "time"
      xml.newAttrib("timeMs", prob.getUsedMs());
      if (prob.getSearched() != 0) {
        xml.newAttrib("searched", prob.getSearched());
      }
      if (prob.getSearchDepth() != 0) {
        xml.newAttrib("searchDepth", prob.getSearchDepth());
      }
      if (prob.getTriedApart() != 0) {
        xml.newAttrib("triedApart", prob.getTriedApart());
      }
      if (prob.getSlideGrid() != 0) {
        xml.newAttrib("slideGrid", prob.getSlideGrid());
      }
      if (!prob.getSlideLevelMs().empty()) {
        std::string ms;
        for (const std::uint64_t v : prob.getSlideLevelMs()) {
          ms += (ms.empty() ? "" : " ") + (v == kUntimedMs ? std::string("-") : std::to_string(v));
        }
        xml.newAttrib("slideLevelMs", ms);
      }
      // (an older version ignores it: the move it cut is timed without it;
      // the solve time written again beside it ties it to this solve)
      if (const SlideCutTime cut = prob.getSlideCut(); cut.ms != 0 && cut.move != 0) {
        xml.newAttrib("slideCutMs", cut.ms);
        xml.newAttrib("slideCutMove", cut.move);
        xml.newAttrib("slideCutSolveMs", prob.getUsedMs());
        if (cut.keptMs != 0) {
          xml.newAttrib("slideCutKeptMs", cut.keptMs);
        }
      }
    }
  }

  if (definition) {
    if (prob.maxHolesDefined()) {
      xml.newAttrib("maxHoles", prob.getMaxHoles());
    }

    writeKeptAttributes(xml, kept);

    // the parts are saved as <shape> for historical reasons
    writeKept(xml, kept, kSlotParts);
    xml.newTag("shapes");
    for (const Part& part : prob.getParts()) {
      xml.newTag("shape");
      xml.newAttrib("id", placeName(shapeNames, part.shapeId));

      if (part.min == part.max) {
        xml.newAttrib("count", part.min);
      } else {
        xml.newAttrib("min", part.min);
        xml.newAttrib("max", part.max);
      }

      if (part.groups.size() == 1 && part.groups[0].count == part.max) {
        // all pieces in one group: an attribute, and none for group 0
        if (part.groups[0].group != 0) {
          xml.newAttrib("group", part.groups[0].group);
        }
      } else {
        for (const PartGroup& g : part.groups) {
          if (g.group != 0) {
            xml.newTag("group");
            xml.newAttrib("group", g.group);
            xml.newAttrib("count", g.count);
            xml.endTag("group");
          }
        }
      }
      xml.endTag("shape");
    }
    xml.endTag("shapes");

    writeKept(xml, kept, kSlotResult);
    xml.newTag("result");
    xml.newAttrib("id", placeName(shapeNames, ProblemFileAccess::resultRaw(prob)));
    xml.endTag("result");

    writeKept(xml, kept, kSlotGoal);
    if (prob.goalValid()) {
      xml.newTag("goal");
      xml.newAttrib("id", placeName(shapeNames, prob.getGoalId()));
      xml.endTag("goal");
    }

    writeKept(xml, kept, kSlotStacking);
  }
  if ((parts & kProblemLayout) != 0) {
    writeStacking(xml, puzzle, prob, names);
  }

  if (definition) {
    writeKept(xml, kept, kSlotSlideMarks);
  }
  if ((parts & kProblemLayout) != 0) {
    writeSlideMarks(xml, prob, names);
  }

  if (definition) {
    writeKept(xml, kept, kSlotSolverOptions);
  }
  if ((parts & kProblemSolverOptions) != 0 && !prob.getSolverOptions().empty()) {
    xml.newTag("solverOptions");
    for (const auto& [name, value] : prob.getSolverOptions()) {
      xml.newAttrib(name, value);
    }
    xml.endTag("solverOptions");
  }

  if (definition) {
    writeKept(xml, kept, kSlotBitmap);
    xml.newTag("bitmap");
    if (colorNames == nullptr) {
      for (const std::uint32_t c : prob.getColorConstraints()) {
        xml.newTag("pair");
        xml.newAttrib("piece", placeName(colorNames, c >> 16));
        xml.newAttrib("result", placeName(colorNames, c & 0xFFFF));
        xml.endTag("pair");
      }
    } else {
      // Under names the rules are a set of names, written in the names'
      // order: the same rules give one text wherever the colors stand in
      // their list. (The document's ids rise with the places, so its texts
      // are in the places' order as before.) A place the names do not reach
      // goes after those they name.
      using Name = std::pair<bool, std::uint64_t>;
      const auto name = [colorNames](std::uint32_t place) {
        return place < colorNames->size() ? Name{false, (*colorNames)[place]}
                                          : Name{true, place};
      };
      std::vector<std::pair<std::pair<Name, Name>, std::uint32_t>> rules;
      rules.reserve(prob.getColorConstraints().size());
      for (const std::uint32_t c : prob.getColorConstraints()) {
        rules.push_back({{name(c >> 16), name(c & 0xFFFF)}, c});
      }
      std::sort(rules.begin(), rules.end());
      for (const auto& [named, c] : rules) {
        xml.newTag("pair");
        xml.newAttrib("piece", placeName(colorNames, c >> 16));
        xml.newAttrib("result", placeName(colorNames, c & 0xFFFF));
        xml.endTag("pair");
      }
    }
    xml.endTag("bitmap");

    writeKept(xml, kept, kSlotAssembler);
  }
  if (counts && prob.getSolveState() == ProblemState::Solving &&
      !prob.getAssemblerState().empty() && !prob.getAssemblerVersion().empty()) {
    xml.newTag("assembler");
    xml.newAttrib("version", prob.getAssemblerVersion());
    xml.addContent(prob.getAssemblerState());
    xml.endTag("assembler");
  }

  // unfinished work of a paused solve; older versions skip the element
  if (definition) {
    writeKept(xml, kept, kSlotPending);
  }
  if ((parts & kProblemPending) != 0 && prob.getSolveState() == ProblemState::Solving &&
      !prob.getPending().empty()) {
    xml.newTag("pending");
    for (const PendingAssembly& p : prob.getPending()) {
      xml.newTag("item");
      xml.newAttrib("counted", p.counted ? 1u : 0u);
      xml.newAttrib("assembly", p.assemblyNumber);
      xml.newAttrib("solution", p.solutionNumber);
      writeAssembly(xml, p.assembly);
      xml.endTag("item");
    }
    xml.endTag("pending");
  }

  if (definition) {
    writeKept(xml, kept, kSlotSolutions);
  }
  if ((parts & kProblemSolutions) != 0 && prob.getNumberOfSavedSolutions() != 0) {
    /* rotation-aware solutions go into a sibling element that older versions
     * skip; classic <solutions> stay free of <dt>/<rotation> */
    const bool rot = prob.getSolutionsWithRotations();
    const char* tag = rot ? "solutionsWithRotations" : "solutions";
    xml.newTag(tag);
    for (unsigned int i = 0; i < prob.getNumberOfSavedSolutions(); i++) {
      writeSolution(xml, prob.getSavedSolution(i), rot);
    }
    xml.endTag(tag);
  }
  if (definition) {
    writeKept(xml, kept, kSlotOtherTilts);
  }
  if ((parts & kProblemOtherTilts) != 0) {
    writeOtherTilts(xml, prob);
  }
  if (definition) {
    writeKept(xml, kept, kSlotPlay);
  }
  if ((parts & kProblemPlay) != 0 && !play.text.empty()) {
    xml.newTag("play");
    if (play.moves >= 0 && play.at >= 0) {
      xml.newAttrib("moves", play.moves);
      xml.newAttrib("at", play.at);
    }
    xml.addContent(play.text);
    xml.endTag("play");
  }
  if (definition) {
    writeKept(xml, kept, kSlotPlay + 1);
  }

  xml.endTag("problem");
}

}  // namespace sl::io::detail
