// SPDX-License-Identifier: GPL-3.0-or-later
// The list of what differs between two puzzles (merge.h): the matching of
// their parts, the items with their words, choices and needs, and the dry
// run of a merge.
#include "shapelogic/app/merge.h"
#include "shapelogic/app/merge_unrecognized.h"

#include "shapelogic/app/list_words.h"
#include "shapelogic/app/unsaved_changes.h"
#include "shapelogic/base/assert.h"
#include "shapelogic/grid/grid_type.h"
#include "shapelogic/grid/shape_image.h"
#include "shapelogic/grid/tray_border.h"
#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/model/puzzle_image.h"
#include "shapelogic/model/slide_marks.h"
#include "shapelogic/model/sliding.h"
#include "shapelogic/model/stacking.h"
#include "shapelogic/model/stacking_types.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <iterator>
#include <set>
#include <tuple>
#include <utility>

namespace sl::app {

namespace {

using words::byteSize;
using words::counted;
using words::isBoard;
using words::number;
using words::inQuotes;
using words::shapeLabel;
using words::subjectOf;

constexpr std::string_view kTimes = "\xC3\x97";  // ×

// ---- words --------------------------------------------------------------------------

// "#C80000"
std::string colorText(Rgb c) {
  std::array<char, 8> buf{};
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): six hex digits
  std::snprintf(buf.data(), buf.size(), "#%02X%02X%02X", c.r, c.g, c.b);
  return buf.data();
}

// "4×3×3"
std::string sizeText(const Voxel& v) {
  std::string out = std::to_string(v.getX());
  out += kTimes;
  out += std::to_string(v.getY());
  out += kTimes;
  out += std::to_string(v.getZ());
  return out;
}

// "a; b; c"
std::string semicolons(const std::vector<std::string>& parts) {
  std::string out;
  for (const std::string& p : parts) {
    out += (out.empty() ? "" : "; ") + p;
  }
  return out;
}

// "a, b, c"
std::string commas(const std::vector<std::string>& parts) {
  std::string out;
  for (const std::string& p : parts) {
    out += (out.empty() ? "" : ", ") + p;
  }
  return out;
}

// "renamed: “Heart” here, “Heart 2” there"
std::string renamedText(const std::string& here, const std::string& there) {
  if (here.empty()) {
    return "named " + inQuotes(there) + " there, not named here";
  }
  if (there.empty()) {
    return "named " + inQuotes(here) + " here, not named there";
  }
  return "renamed: " + inQuotes(here) + " here, " + inQuotes(there) + " there";
}

// "Bob" of "Bob.xmpuzzle"
std::string stemOf(std::string_view fileName) {
  const std::size_t dot = fileName.rfind('.');
  return std::string(dot == std::string_view::npos || dot == 0 ? fileName
                                                                : fileName.substr(0, dot));
}

// "34 moves", or "a game" when the count is not known
std::string movesText(std::int64_t moves) {
  return moves < 0 ? "a game" : counted(static_cast<std::uint64_t>(moves), "move");
}

// ---- a shape, as the matching sees it ---------------------------------------------------

// What a shape is beside its cells, as the user sees it, free of any number
// of its own file: its pictures are told by their bytes. Left out is what
// the user does not see: the hotspot (a solve moves it), the uid and the
// history, and the attributes this version does not read (another
// version's, kept with the shape: decision 0008), which a merge neither
// compares nor shows.
struct ShapeAttrs {
  std::string name;  // the user's name (a sliding board's without its number)
  bool board = false;
  int weight = 1;
  int color = -1;
  unsigned int diskSize = 0;
  std::string pictures;
  std::string border;
  bool operator==(const ShapeAttrs&) const = default;
};

// A picture stack as text: each picture by its bytes, with its fit, part,
// box and turn.
std::string picturesText(const Puzzle& puzzle, const ShapeImages& stack) {
  std::string out;
  for (const ShapeImage& im : stack) {
    const PuzzleImage* file = puzzle.findImage(im.id);
    out += file != nullptr ? file->hash + ":" + std::to_string(file->bytes->size()) : "none";
    out += ' ';
    out += imageFitName(im.fit);
    for (const int v : im.src) {
      out += ' ' + std::to_string(v);
    }
    for (const int v : im.box) {
      out += ' ' + std::to_string(v);
    }
    out += ' ' + std::to_string(im.turn) + '\n';
  }
  return out;
}

ShapeAttrs attrsOf(const Puzzle& puzzle, unsigned int index) {
  const Voxel& v = puzzle.getShape(index);
  ShapeAttrs a;
  a.board = isBoard(puzzle, index);
  a.name = sliding::isSliding(puzzle) && a.board ? sliding::startGoalUserName(&v) : v.getName();
  a.weight = v.getWeight();
  a.color = v.getShapeColor();
  a.diskSize = v.getDiskSize();
  a.pictures = picturesText(puzzle, v.getImages());
  const TrayBorder& b = v.getBorder();
  if (!b.isDefault()) {
    a.border = std::to_string(b.enabled ? 1 : 0) + ' ' +
               std::to_string(static_cast<int>(b.corners)) + ' ' +
               std::to_string(static_cast<int>(b.material)) + ' ' + std::to_string(b.color) + ' ' +
               std::to_string(b.thickness) + ' ' + std::to_string(static_cast<int>(b.titlePlace)) +
               '\n' + b.title + '\n' + picturesText(puzzle, b.images);
  }
  return a;
}

// A cell's color as the other puzzle counts it: 0 neutral, a color's place
// + 1, and a number no color has for one the map does not reach.
std::uint64_t mappedColor(unsigned int color, const PlaceMap& map) {
  if (color == 0) {
    return 0;
  }
  const unsigned int place = color - 1;
  return place < map.size() && map[place] != kNoPlace ? std::uint64_t{map[place]} + 1
                                                       : (std::uint64_t{1} << 32) + place;
}

// How many cells of two shapes differ, laid corner on corner: in their
// state, and (where the states agree) in their color.
struct CellDiff {
  std::uint64_t states = 0;
  std::uint64_t colors = 0;
};

CellDiff cellDiff(const Voxel& a, const Voxel& b, const PlaceMap& colorsOfB) {
  CellDiff d;
  const int sx = static_cast<int>(std::max(a.getX(), b.getX()));
  const int sy = static_cast<int>(std::max(a.getY(), b.getY()));
  const int sz = static_cast<int>(std::max(a.getZ(), b.getZ()));
  for (int z = 0; z < sz; z++) {
    for (int y = 0; y < sy; y++) {
      for (int x = 0; x < sx; x++) {
        const int stateA = a.getState2(x, y, z);
        const int stateB = b.getState2(x, y, z);
        if (stateA != stateB) {
          d.states++;
        } else if (stateA != Voxel::kEmpty &&
                   std::uint64_t{a.getColor2(x, y, z)} !=
                       mappedColor(b.getColor2(x, y, z), colorsOfB)) {
          d.colors++;
        }
      }
    }
  }
  return d;
}

// The shapes a problem names: its pieces, result and goal, and those its
// stacks and its slide marks name.
std::set<unsigned int> shapesNamed(const Problem& problem) {
  std::set<unsigned int> out;
  for (const Part& part : problem.getParts()) {
    out.insert(part.shapeId);
  }
  if (problem.resultValid()) {
    out.insert(problem.getResultId());
  }
  if (problem.goalValid()) {
    out.insert(problem.getGoalId());
  }
  for (const stacking::StackMap* map : {&problem.startStacks(), &problem.goalStacks()}) {
    for (const std::vector<stacking::DiskRef>& rod : map->rods) {
      for (const stacking::DiskRef& disc : rod) {
        out.insert(disc.shapeId);
      }
    }
  }
  const SlideMarks& marks = problem.slideMarks();
  for (std::size_t i = 0; i < marks.size(); i++) {
    for (const bool goal : {false, true}) {
      if (const unsigned int mark = marks.get(i, goal); mark != 0) {
        out.insert(mark - 1);
      }
    }
  }
  return out;
}

// The pictures a shape shows: on its faces and on its tray's border.
std::set<unsigned int> picturesShown(const Voxel& v) {
  std::set<unsigned int> out;
  for (const ShapeImages* stack : {&v.getImages(), &v.getBorder().images}) {
    for (const ShapeImage& im : *stack) {
      if (im.present()) {
        out.insert(static_cast<unsigned int>(im.id));
      }
    }
  }
  return out;
}

// The pairing of two lists: each part's partner's place, or kNoPlace.
struct Pairing {
  std::vector<unsigned int> ofA;
  std::vector<unsigned int> ofB;

  Pairing(std::size_t a, std::size_t b) : ofA(a, kNoPlace), ofB(b, kNoPlace) {}
  void pair(unsigned int a, unsigned int b) {
    SL_ASSERT(ofA[a] == kNoPlace && ofB[b] == kNoPlace);
    ofA[a] = b;
    ofB[b] = a;
  }
  void unpair(unsigned int a, unsigned int b) {
    SL_ASSERT(ofA[a] == b && ofB[b] == a);
    ofA[a] = kNoPlace;
    ofB[b] = kNoPlace;
  }
  [[nodiscard]] bool freeA(unsigned int a) const { return ofA[a] == kNoPlace; }
  [[nodiscard]] bool freeB(unsigned int b) const { return ofB[b] == kNoPlace; }
};

// ---- the Solver settings, as the user sees them ------------------------------------------

// The puzzle types whose Solver shows other settings, as bits.
constexpr std::uint8_t kBrick = 1;
constexpr std::uint8_t kTilted = 2;
constexpr std::uint8_t kSliding = 4;
constexpr std::uint8_t kStacking = 8;
constexpr std::uint8_t kEveryKind = kBrick | kTilted | kSliding | kStacking;

std::uint8_t settingsKind(const Puzzle& puzzle) {
  return sliding::isSliding(puzzle)    ? kSliding
         : stacking::isStacking(puzzle) ? kStacking
         : puzzle.tray()                ? kTilted
                                        : kBrick;
}

// A check box of the Solver's card: its stored name, the puzzle types that
// show it, and its value for a problem that stored none. The front end's
// table (web/src/renderer/solver/boxes.ts) as shipped: a default the user
// set otherwise in Settings is that computer's, which a merge cannot know.
struct ShownBox {
  std::string_view name;
  std::uint8_t shows;
  bool byDefault;
};

constexpr std::array<ShownBox, 18> kShownBoxes = {{
    {"disassemble", kEveryKind, false},
    {"checkRotations", kBrick, false},
    {"keepAssemblies", kBrick, false},
    {"flipPieces", kTilted, true},
    {"otherTilts", kTilted, true},
    {"justCount", kEveryKind, false},
    {"justLevels", kBrick | kTilted | kStacking, false},
    {"keepMirrors", kBrick | kTilted, false},
    {"keepRotations", kBrick | kTilted, false},
    {"deepSymmetry", kBrick | kTilted, false},
    {"strictColors", kBrick | kTilted, true},
    {"anyOrientation", kSliding, false},
    {"mirroredOrientations", kSliding, false},
    {"nestedSlides", kSliding, false},
    {"partialNested", kSliding, false},
    {"verticalMoves", kSliding, false},
    {"optimizedPaths", kSliding, false},
    {"relaxed", kSliding, false},
}};

// A problem's stored Solver settings as its Solver card shows them: each
// box and choice the card of its puzzle type shows, with the value it shows
// where the problem stored none. What no card shows (the original's
// Autosave and High Memory, settings of other versions, a sliding puzzle's
// solver type) is left out: two problems that differ only there, or only in
// a default one stored and the other left unstored, are the same to the
// user, and a merge neither lists nor asks about it.
std::map<std::string, std::string> shownSettings(const Puzzle& puzzle, const Problem& problem) {
  const std::map<std::string, std::string>& stored = problem.getSolverOptions();
  const std::uint8_t kind = settingsKind(puzzle);
  const auto valueOf = [&stored](std::string_view name) -> const std::string* {
    const auto it = stored.find(std::string(name));
    return it != stored.end() ? &it->second : nullptr;
  };
  std::map<std::string, std::string> shown;
  for (const ShownBox& box : kShownBoxes) {
    if ((box.shows & kind) == 0) {
      continue;
    }
    // (a sliding or stacking puzzle's take-apart is checked at first)
    bool on = box.byDefault || (box.name == "disassemble" && (kind == kSliding || kind == kStacking));
    if (const std::string* v = valueOf(box.name)) {
      on = *v == "1";
    } else if (box.name == "relaxed" && kind == kSliding) {
      // the Efficiency mode box of before reads as Relaxed puzzle (with
      // nested slides)
      const std::string* efficiency = valueOf("efficiency");
      const std::string* nested = valueOf("nestedSlides");
      on = efficiency != nullptr && *efficiency == "1" && nested != nullptr && *nested == "1";
    }
    shown[std::string(box.name)] = on ? "1" : "0";
  }
  // the choices: the solver of an assembling puzzle, and the sort
  if (kind == kBrick || kind == kTilted) {
    const std::string* solver = valueOf("solverType");
    shown["solverType"] =
        solver != nullptr && (*solver == "classic" || *solver == "crowell") ? *solver : "classic";
  }
  const std::string* sort = valueOf("sortBy");
  shown["sortBy"] = sort != nullptr && (*sort == "unsorted" || *sort == "moves" ||
                                        *sort == "level" || *sort == "rotations")
                        ? *sort
                        : "moves";
  return shown;
}

bool allows(const MergeItem& item, MergeChoice choice) {
  return std::find(item.choices.begin(), item.choices.end(), choice) != item.choices.end();
}

// Whether an item with this choice brings B's part into A.
bool takesB(MergeChoice choice) {
  return choice == MergeChoice::Add || choice == MergeChoice::TakeB ||
         choice == MergeChoice::KeepBoth;
}

}  // namespace

int resultsRank(const Problem& problem) {
  switch (problem.getSolveState()) {
    case ProblemState::Solved:
      return 3;
    case ProblemState::Solving:
      return 2;
    case ProblemState::Unknown:
      return 1;
    case ProblemState::Unsolved:
      break;
  }
  return 0;
}

int takeApartRank(const Solution& solution) {
  return solution.getDisassembly() != nullptr      ? 2
         : solution.getSeparationInfo() != nullptr ? 1
                                                   : 0;
}

namespace {

// ---- the planner ------------------------------------------------------------------------

class Planner {
 public:
  Planner(const Document& a, const Document& b, std::string_view otherName,
          const std::vector<Document::PlayState>* pageGames)
      : a_(a),
        b_(b),
        pa_(a.puzzle()),
        pb_(b.puzzle()),
        colors_(pa_.colorNumber(), pb_.colorNumber()),
        shapes_(pa_.getNumberOfShapes(), pb_.getNumberOfShapes()),
        rodSets_(pa_.rodSetCount(), pb_.rodSetCount()),
        problems_(pa_.getNumberOfProblems(), pb_.getNumberOfProblems()) {
    plan_.revisionA = a.revision();
    plan_.revisionB = b.revision();
    plan_.otherName = std::string(otherName);
    const std::vector<Document::PlayState> own = pageGames != nullptr ? *pageGames : a.playStates();
    for (const Document::PlayState& g : own) {
      if (!g.game.text.empty()) {
        gamesA_[g.problem] = g.game;
      }
    }
    for (const Document::PlayState& g : b.playStates()) {
      if (!g.game.text.empty()) {
        gamesB_[g.problem] = g.game;
      }
    }
  }

  MergePlan run() {
    if (refused()) {
      return std::move(plan_);
    }
    matchPictures();
    ownUids();
    matchShapesByUid();
    matchColors();
    keyShapes();
    preferEqualShapes();
    matchShapesByContent();
    matchRodSets(true);
    matchProblemsByUid();
    matchShapesByRole();
    matchRodSetsByRole();
    matchRodSets(false);
    matchShapesByPlace();
    slidingRoom();
    nameParts(namesA_, namesB_);
    for (unsigned int p = 0; p < pa_.getNumberOfProblems(); p++) {
      textsA_.push_back(problemDefinitionText(pa_, pa_.getProblem(p), namesA_));
    }
    for (unsigned int q = 0; q < pb_.getNumberOfProblems(); q++) {
      textsB_.push_back(problemDefinitionText(pb_, pb_.getProblem(q), namesB_));
    }
    matchProblemsLeft();

    colorItems();
    pictureItems();
    shapeItems();
    rodSetItems();
    problemItems();
    notesItem();
    // (what else a file holds is the XML this version does not read, kept
    // with A's puzzle as it is, never B's, and no item: decision 0008. The
    // user sees none of it, so the list says nothing of it.)

    plan_.maps.shapes = shapes_.ofB;
    plan_.maps.colors = colors_.ofB;
    plan_.maps.rodSets = rodSets_.ofB;
    plan_.maps.pictures = pictures_;
    for (unsigned int i = 0; i < pa_.getNumberOfShapes(); i++) {
      plan_.shapeNamesA.push_back(attrsA_[i].name);
    }
    for (unsigned int p = 0; p < pa_.getNumberOfProblems(); p++) {
      plan_.problemNamesA.push_back(pa_.getProblem(p).getName());
    }
    for (unsigned int r = 0; r < pa_.rodSetCount(); r++) {
      plan_.rodSetNamesA.push_back(pa_.getRodSet(r).name);
    }
    return std::move(plan_);
  }

 private:
  // ---- refusals ----

  bool refused() {
    const GridKind ga = pa_.getGridType().getType();
    const GridKind gb = pb_.getGridType().getType();
    if (ga != gb) {
      plan_.refusal = "This puzzle is on the " + std::string(toString(ga)) + " grid and " +
                      plan_.otherName + " on the " + std::string(toString(gb)) +
                      " grid: only puzzles on the same grid can be merged";
      return true;
    }
    if (io::trayText(pa_) != io::trayText(pb_)) {
      plan_.refusal = "The two puzzles have different trays: a Tilted Square puzzle has one";
      return true;
    }
    return false;
  }

  // ---- matching ----

  // Pictures by their bytes, whatever their ids.
  void matchPictures() {
    for (const PuzzleImage& ib : pb_.images()) {
      for (const PuzzleImage& ia : pa_.images()) {
        if (ia.hash == ib.hash && *ia.bytes == *ib.bytes) {
          pictures_[ib.id] = ia.id;
          break;
        }
      }
    }
  }

  // The uids that name a part by themselves. A shape's does unless it is
  // only the hash of the shape's place and element, and a problem's unless
  // it is only the hash of its place and build: what a file without uids is
  // given (io::placeMadeShapeUid, io::problemUidIsPlaceMade), which says no
  // more than where the part stands and what it holds. Also what a shape is
  // beside its cells (the boards among them).
  void ownUids() {
    for (unsigned int i = 0; i < pa_.getNumberOfShapes(); i++) {
      ownShapeA_.push_back(uidNames(pa_, i));
      attrsA_.push_back(attrsOf(pa_, i));
    }
    for (unsigned int j = 0; j < pb_.getNumberOfShapes(); j++) {
      ownShapeB_.push_back(uidNames(pb_, j));
      attrsB_.push_back(attrsOf(pb_, j));
    }
    for (unsigned int p = 0; p < pa_.getNumberOfProblems(); p++) {
      ownProblemA_.push_back(pa_.getProblem(p).getUid() != 0 &&
                             !io::problemUidIsPlaceMade(pa_, p));
    }
    for (unsigned int q = 0; q < pb_.getNumberOfProblems(); q++) {
      ownProblemB_.push_back(pb_.getProblem(q).getUid() != 0 &&
                             !io::problemUidIsPlaceMade(pb_, q));
    }
  }

  // Two shapes that each carry a uid of their own, and not the same one,
  // are two shapes: each was made in its puzzle (a new shape gets a random
  // uid), however alike their places, names and roles are. Only equal cells
  // still pair them (the same shape drawn twice is one shape to a merge).
  [[nodiscard]] bool twoShapes(unsigned int i, unsigned int j) const {
    return ownShapeA_[i] && ownShapeB_[j] && pa_.getShape(i).getUid() != pb_.getShape(j).getUid();
  }

  // Likewise two problems.
  [[nodiscard]] bool twoProblems(unsigned int p, unsigned int q) const {
    return ownProblemA_[p] && ownProblemB_[q] &&
           pa_.getProblem(p).getUid() != pb_.getProblem(q).getUid();
  }

  // Whether a shape of each puzzle bears out that A's color `ca` and B's
  // `cb` (places) are one color. Two shapes matched by their uid: a cell of
  // `ca` in the one where the other has a cell of `cb` (the shape may have
  // been edited besides). Two other shapes, unless they are two shapes by
  // their uids: the same size and the same cells, the one with `ca` exactly
  // where the other has `cb`.
  [[nodiscard]] bool sharedColor(unsigned int ca, unsigned int cb) const {
    const auto cellsOf = [](const Voxel& v, unsigned int color) {
      std::vector<unsigned int> cells;
      for (unsigned int c = 0; c < v.getXYZ(); c++) {
        if (!v.isEmpty(c) && v.getColor(c) == color + 1) {
          cells.push_back(c);
        }
      }
      return cells;
    };
    for (unsigned int i = 0; i < pa_.getNumberOfShapes(); i++) {
      const Voxel& va = pa_.getShape(i);
      const std::vector<unsigned int> mine = cellsOf(va, ca);
      if (mine.empty()) {
        continue;
      }
      if (const unsigned int j = shapes_.ofA[i]; j != kNoPlace) {
        const Voxel& vb = pb_.getShape(j);
        const bool met = std::ranges::any_of(mine, [&](unsigned int c) {
          unsigned int x = 0;
          unsigned int y = 0;
          unsigned int z = 0;
          return va.indexToXYZ(c, &x, &y, &z) && x < vb.getX() && y < vb.getY() &&
                 z < vb.getZ() && !vb.isEmpty(vb.getIndex(x, y, z)) &&
                 vb.getColor(vb.getIndex(x, y, z)) == cb + 1;
        });
        if (met) {
          return true;
        }
        continue;
      }
      for (unsigned int j = 0; j < pb_.getNumberOfShapes(); j++) {
        const Voxel& vb = pb_.getShape(j);
        if (!shapes_.freeB(j) || twoShapes(i, j) || va.getX() != vb.getX() ||
            va.getY() != vb.getY() || va.getZ() != vb.getZ() || cellsOf(vb, cb) != mine) {
          continue;
        }
        bool same = true;
        for (unsigned int c = 0; same && c < va.getXYZ(); c++) {
          same = va.getState(c) == vb.getState(c);
        }
        if (same) {
          return true;
        }
      }
    }
    return false;
  }

  // Colors: equal RGB (the first free one of A for each of B, in order).
  // Then those left at the same place whose shapes bear out that they are
  // one color (sharedColor): a recolor keeps the place, and the shapes
  // painted with it. Two colors left at one place that no shape bears out
  // are two colors: each copy added one of its own, and both landed at the
  // end of the list.
  void matchColors() {
    for (unsigned int j = 0; j < pb_.colorNumber(); j++) {
      for (unsigned int i = 0; i < pa_.colorNumber(); i++) {
        if (colors_.freeA(i) && pa_.getColor(i) == pb_.getColor(j)) {
          colors_.pair(i, j);
          break;
        }
      }
    }
    for (unsigned int j = 0; j < pb_.colorNumber() && j < pa_.colorNumber(); j++) {
      if (colors_.freeA(j) && colors_.freeB(j) && sharedColor(j, j)) {
        colors_.pair(j, j);
      }
    }
    // the colors only B has take the next numbers; those past the most a
    // puzzle holds do not fit
    unsigned int count = pa_.colorNumber();
    colorFits_.assign(pb_.colorNumber(), true);
    for (unsigned int j = 0; j < pb_.colorNumber(); j++) {
      if (colors_.freeB(j)) {
        colorFits_[j] = count < Puzzle::kMaxColors;
        count++;
      }
    }
  }

  void keyShapes() {
    for (unsigned int i = 0; i < pa_.getNumberOfShapes(); i++) {
      keysA_.push_back(shapeContentKey(pa_.getShape(i)));
    }
    for (unsigned int j = 0; j < pb_.getNumberOfShapes(); j++) {
      keysB_.push_back(shapeContentKey(pb_.getShape(j), colors_.ofB));
    }
  }

  // The shapes a problem names as pieces: its parts, and those its stacks
  // and its starts and goals name.
  [[nodiscard]] static std::set<unsigned int> piecesNamed(const Problem& problem) {
    std::set<unsigned int> out = marksOf(problem);
    for (const Part& part : problem.getParts()) {
      out.insert(part.shapeId);
    }
    for (const stacking::StackMap* map : {&problem.startStacks(), &problem.goalStacks()}) {
      for (const std::vector<stacking::DiskRef>& rod : map->rods) {
        for (const stacking::DiskRef& disc : rod) {
          out.insert(disc.shapeId);
        }
      }
    }
    return out;
  }

  // Whether two problems have no shape in common in any role, by the shapes
  // matched so far (by uid and by cells): the result of the one is not the
  // result of the other, nor the goal, and no piece of the one is a piece
  // of the other. False when either names no shape.
  [[nodiscard]] bool nothingInCommon(unsigned int p, unsigned int q) const {
    const Problem& A = pa_.getProblem(p);
    const Problem& B = pb_.getProblem(q);
    const auto inA = [&](unsigned int j) {
      return j < shapes_.ofB.size() ? shapes_.ofB[j] : kNoPlace;
    };
    if (shapesNamed(A).empty() || shapesNamed(B).empty()) {
      return false;
    }
    if (A.resultValid() && B.resultValid() && inA(B.getResultId()) == A.getResultId()) {
      return false;
    }
    if (A.goalValid() && B.goalValid() && inA(B.getGoalId()) == A.getGoalId()) {
      return false;
    }
    const std::set<unsigned int> pieces = piecesNamed(A);
    return std::ranges::none_of(piecesNamed(B), [&](unsigned int j) {
      return inA(j) != kNoPlace && pieces.contains(inA(j));
    });
  }

  // Whether two problems have the same definition over the parts matched so
  // far (the shapes by uid and by cells, the colors, the rod sets by their
  // rules), their own rod sets taken for one.
  [[nodiscard]] bool sameBuild(unsigned int p, unsigned int q) const {
    const Problem& A = pa_.getProblem(p);
    const Problem& B = pb_.getProblem(q);
    DefinitionNames a;
    DefinitionNames b;
    nameParts(a, b);
    if (A.rodSetValid(pa_) && B.rodSetValid(pb_)) {
      b.rodSets[B.getRodSetId()] = A.getRodSetId();
    }
    return problemDefinitionText(pa_, A, a) == problemDefinitionText(pb_, B, b);
  }

  // Problems with the same uid: the normal case of two copies of one file.
  // A uid that in both puzzles is only what a file without uids is given
  // (the hash of the problem's place and its build, which names shapes by
  // their places: io::problemUidIsPlaceMade) is the same in any two such
  // files with the same build at the same place, whatever their shapes: it
  // counts only where the two definitions are the same over the shapes
  // matched by uid and by cells (sameBuild). And two problems with one uid
  // that have no shape in common in any role are two problems (two such
  // files, one of them changed since).
  void matchProblemsByUid() {
    std::map<std::uint64_t, std::vector<unsigned int>> byUid;
    for (unsigned int p = 0; p < pa_.getNumberOfProblems(); p++) {
      if (const std::uint64_t uid = pa_.getProblem(p).getUid(); uid != 0) {
        byUid[uid].push_back(p);
      }
    }
    std::map<std::uint64_t, unsigned int> seenB;
    for (unsigned int q = 0; q < pb_.getNumberOfProblems(); q++) {
      seenB[pb_.getProblem(q).getUid()]++;
    }
    for (unsigned int q = 0; q < pb_.getNumberOfProblems(); q++) {
      const std::uint64_t uid = pb_.getProblem(q).getUid();
      const auto it = byUid.find(uid);
      // (a uid two problems of one puzzle have names neither)
      if (uid == 0 || it == byUid.end() || it->second.size() != 1 || seenB[uid] != 1) {
        continue;
      }
      const unsigned int p = it->second.front();
      if (ownProblemA_[p] || ownProblemB_[q] ? !nothingInCommon(p, q) : sameBuild(p, q)) {
        problems_.pair(p, q);
        problemsByUid_.emplace_back(p, q);
      }
    }
  }

  // Whether a shape's uid names it: one that is the hash of the shape's
  // place and element (what a file without uids is given) says no more
  // than where it stands and what it holds.
  static bool uidNames(const Puzzle& puzzle, unsigned int index) {
    const Voxel& v = puzzle.getShape(index);
    return v.getUid() != 0 && v.getUid() != io::placeMadeShapeUid(v, index);
  }

  // A board is matched with a board, a piece with a piece: on the sliding
  // grid the boards stand above the pieces and carry the problems' starts
  // and goals, so one is never the other edited.
  [[nodiscard]] bool alike(unsigned int i, unsigned int j) const {
    return attrsA_[i].board == attrsB_[j].board;
  }

  // 0. The same uid, where it names the shape in either puzzle.
  void matchShapesByUid() {
    const unsigned int na = pa_.getNumberOfShapes();
    const unsigned int nb = pb_.getNumberOfShapes();

    // a tilted tray's board is shape 0 in both, made by the tray
    if (pa_.tray() && pb_.tray() && na > 0 && nb > 0) {
      shapes_.pair(0, 0);
    }

    std::map<std::uint64_t, std::vector<unsigned int>> byUid;
    for (unsigned int i = 0; i < na; i++) {
      if (const std::uint64_t uid = pa_.getShape(i).getUid(); uid != 0) {
        byUid[uid].push_back(i);
      }
    }
    std::map<std::uint64_t, unsigned int> seenB;
    for (unsigned int j = 0; j < nb; j++) {
      seenB[pb_.getShape(j).getUid()]++;
    }
    for (unsigned int j = 0; j < nb; j++) {
      const std::uint64_t uid = pb_.getShape(j).getUid();
      const auto it = byUid.find(uid);
      if (uid == 0 || it == byUid.end() || it->second.size() != 1 || seenB[uid] != 1) {
        continue;
      }
      const unsigned int i = it->second.front();
      if (shapes_.freeA(i) && shapes_.freeB(j) && alike(i, j) &&
          (ownShapeA_[i] || ownShapeB_[j])) {
        shapes_.pair(i, j);
      }
    }
  }

  // Whether two shapes are the same in all the user sees: cells, colors and
  // attributes (the uid is no part of it).
  [[nodiscard]] bool sameShape(unsigned int i, unsigned int j) const {
    return keysA_[i] == keysB_[j] && attrsA_[i] == attrsB_[j] && alike(i, j);
  }

  // A pair the uid made of two shapes that differ gives way to a shape the
  // same in all the user sees, on either side: what the user sees decides,
  // and the uid is not seen. So a shape duplicated in one copy and the
  // original then edited there is the copy, the same as the other puzzle's,
  // beside the edited one, not one shape that differs beside a duplicate.
  void preferEqualShapes() {
    const unsigned int na = pa_.getNumberOfShapes();
    const unsigned int nb = pb_.getNumberOfShapes();
    for (unsigned int i = 0; i < na; i++) {
      const unsigned int j = shapes_.ofA[i];
      // (a tilted tray's board is the board, whatever it holds)
      if (j == kNoPlace || sameShape(i, j) || (pa_.tray() && i == 0)) {
        continue;
      }
      std::optional<unsigned int> theirs;  // of B, the same as A's `i`
      for (unsigned int k = 0; k < nb && !theirs; k++) {
        if (shapes_.freeB(k) && sameShape(i, k)) {
          theirs = k;
        }
      }
      std::optional<unsigned int> mine;  // of A, the same as B's `j`
      for (unsigned int k = 0; k < na && !mine; k++) {
        if (shapes_.freeA(k) && sameShape(k, j)) {
          mine = k;
        }
      }
      if (!theirs && !mine) {
        continue;
      }
      shapes_.unpair(i, j);
      if (theirs) {
        shapes_.pair(i, *theirs);
      }
      if (mine) {
        shapes_.pair(*mine, j);
      }
    }
  }

  // 1. Equal content: several alike pair in list order, those with equal
  // attributes first, then those with equal names.
  void matchShapesByContent() {
    const unsigned int na = pa_.getNumberOfShapes();
    const unsigned int nb = pb_.getNumberOfShapes();
    for (int pass = 0; pass < 3; pass++) {
      for (unsigned int j = 0; j < nb; j++) {
        if (!shapes_.freeB(j)) {
          continue;
        }
        for (unsigned int i = 0; i < na; i++) {
          if (!shapes_.freeA(i) || keysA_[i] != keysB_[j] || !alike(i, j)) {
            continue;
          }
          if ((pass == 0 && attrsA_[i] != attrsB_[j]) ||
              (pass == 1 && attrsA_[i].name != attrsB_[j].name)) {
            continue;
          }
          shapes_.pair(i, j);
          break;
        }
      }
    }
  }

  // 2. By role: the result, the goal and the parts at the same place of two
  // problems matched by uid are the same shape, edited; unless the two are
  // two shapes by their uids (twoShapes: one was put in the other's place).
  void matchShapesByRole() {
    const unsigned int na = pa_.getNumberOfShapes();
    const unsigned int nb = pb_.getNumberOfShapes();
    const auto role = [&](unsigned int i, unsigned int j) {
      if (i < na && j < nb && shapes_.freeA(i) && shapes_.freeB(j) && alike(i, j) &&
          !twoShapes(i, j)) {
        shapes_.pair(i, j);
      }
    };
    for (const auto& [p, q] : problemsByUid_) {
      const Problem& A = pa_.getProblem(p);
      const Problem& B = pb_.getProblem(q);
      if (A.resultValid() && B.resultValid()) {
        role(A.getResultId(), B.getResultId());
      }
      if (A.goalValid() && B.goalValid()) {
        role(A.getGoalId(), B.getGoalId());
      }
      const unsigned int parts = std::min(A.getNumberOfParts(), B.getNumberOfParts());
      for (unsigned int k = 0; k < parts; k++) {
        role(A.getShapeIdOfPart(k), B.getShapeIdOfPart(k));
      }
    }
  }

  // 3. The same place and the same name, unless the two are two shapes by
  // their uids: what each copy adds lands at the same place, the end of
  // the list, and two shapes without a name have the same name.
  void matchShapesByPlace() {
    const unsigned int na = pa_.getNumberOfShapes();
    const unsigned int nb = pb_.getNumberOfShapes();
    for (unsigned int j = 0; j < nb && j < na; j++) {
      if (shapes_.freeA(j) && shapes_.freeB(j) && attrsA_[j].name == attrsB_[j].name &&
          alike(j, j) && !twoShapes(j, j)) {
        shapes_.pair(j, j);
      }
    }
  }

  // Whether a problem of `puzzle` has a start or a goal of each shape.
  static std::vector<bool> markedShapes(const Puzzle& puzzle) {
    std::vector<bool> marked(puzzle.getNumberOfShapes(), false);
    for (unsigned int p = 0; p < puzzle.getNumberOfProblems(); p++) {
      for (const unsigned int shape : marksOf(puzzle.getProblem(p))) {
        if (shape < marked.size()) {
          marked[shape] = true;
        }
      }
    }
    return marked;
  }

  // The shapes a problem has a start or a goal of.
  static std::set<unsigned int> marksOf(const Problem& problem) {
    std::set<unsigned int> out;
    const SlideMarks& marks = problem.slideMarks();
    for (std::size_t i = 0; i < marks.size(); i++) {
      for (const bool goal : {false, true}) {
        if (const unsigned int mark = marks.get(i, goal); mark != 0) {
          out.insert(mark - 1);
        }
      }
    }
    return out;
  }

  // On the sliding grid a start or a goal names its piece by the piece's
  // place in the list, in a byte: only the first 255 shapes can have one
  // (SlideMarks::kMaxMark). The boards stand above the pieces, so a board
  // added moves every piece one place down. Worked out here, for the most
  // a merge could add (every shape only B has, and every one that differs
  // added beside A's), in the order a merge adds them: the boards of B there
  // is no room for (one more would move a piece of A that has a start or a
  // goal past the last place a mark can name), and the last place each
  // piece of B could come to stand at, by which the problems with a start
  // or a goal of it are refused (problemNeeds). So no choice the list
  // offers loses a start or a goal.
  //
  // Also: the paused problems of A whose saved search a board added would
  // leave behind. A sliding search is saved under a name made of the
  // problem's uid, its board with its starts and goals (the pieces' places)
  // and its pieces (sliding::savedSearchesKey), so pieces that move down
  // the list give a paused problem another name.
  void slidingRoom() {
    const unsigned int na = pa_.getNumberOfShapes();
    const unsigned int nb = pb_.getNumberOfShapes();
    shapeNoRoomB_.assign(nb, std::string());
    shapeHeldBackB_.assign(nb, false);
    lastPlaceB_.assign(nb, 0);
    if (!sliding::isSliding(pa_)) {
      return;
    }
    for (unsigned int p = 0; p < pa_.getNumberOfProblems(); p++) {
      const Problem& A = pa_.getProblem(p);
      if (A.getSolveState() == ProblemState::Solving && !A.slideMarks().empty()) {
        pausedMarkedA_.push_back(p);
      }
    }
    // the shapes a merge could add, in the order it adds them
    std::vector<unsigned int> order;
    for (unsigned int i = 0; i < na; i++) {
      const unsigned int j = shapes_.ofA[i];
      if (j != kNoPlace && !(keysA_[i] == keysB_[j] && attrsA_[i] == attrsB_[j])) {
        order.push_back(j);
      }
    }
    for (unsigned int j = 0; j < nb; j++) {
      if (shapes_.freeB(j)) {
        order.push_back(j);
      }
    }
    if (na + order.size() <= SlideMarks::kMaxMark) {
      return;  // whatever is added, every shape stands where a mark can name it
    }
    // A's shapes as they stand once the boards are above the pieces
    const std::vector<bool> markedA = markedShapes(pa_);
    unsigned int boards = 0;
    unsigned int pieces = 0;
    std::vector<unsigned int> pieceAt(na, 0);  // a piece's place among the pieces
    std::optional<unsigned int> lowest;        // A's last piece with a start or a goal
    for (unsigned int i = 0; i < na; i++) {
      if (attrsA_[i].board) {
        boards++;
        continue;
      }
      pieceAt[i] = pieces++;
      if (markedA[i]) {
        lowest = i;
      }
    }
    std::vector<unsigned int> addedAt(nb, kNoPlace);
    for (const unsigned int j : order) {
      if (!attrsB_[j].board) {
        addedAt[j] = pieces++;
      } else if (lowest && boards + 1 + pieceAt[*lowest] >= SlideMarks::kMaxMark) {
        shapeNoRoomB_[j] = "cannot be added: a board goes above the pieces, and " +
                           shapeSubject(pa_, *lowest) +
                           ", which has a start or a goal here, would move past the 255th place "
                           "in the list, where a shape can have none";
      } else {
        boards++;
      }
    }
    for (unsigned int j = 0; j < nb; j++) {
      if (attrsB_[j].board) {
        continue;
      }
      if (const unsigned int i = shapes_.ofB[j]; i != kNoPlace) {
        lastPlaceB_[j] = boards + pieceAt[i];
      }
      if (addedAt[j] != kNoPlace) {
        lastPlaceB_[j] = std::max(lastPlaceB_[j], boards + addedAt[j]);
      }
    }
  }

  // A rod set's rules: all of it but its name.
  [[nodiscard]] static bool sameRules(const stacking::RodSet& a, stacking::RodSet b) {
    b.name = a.name;
    return a == b;
  }

  // Rod sets, in three steps: equal as the file writes them (`named`); the
  // rod sets two problems matched by uid stand on (matchRodSetsByRole: the
  // same rod set, its rules changed); then those with the same rules under
  // another name. A rod set has no uid, and what each copy adds lands at
  // the same place, the end of the list: none is matched by its place.
  void matchRodSets(bool named) {
    for (unsigned int j = 0; j < pb_.rodSetCount(); j++) {
      for (unsigned int i = 0; rodSets_.freeB(j) && i < pa_.rodSetCount(); i++) {
        if (rodSets_.freeA(i) && (named ? pa_.getRodSet(i) == pb_.getRodSet(j)
                                        : sameRules(pa_.getRodSet(i), pb_.getRodSet(j)))) {
          rodSets_.pair(i, j);
        }
      }
    }
  }

  void matchRodSetsByRole() {
    for (const auto& [p, q] : problemsByUid_) {
      const Problem& A = pa_.getProblem(p);
      const Problem& B = pb_.getProblem(q);
      if (A.rodSetValid(pa_) && B.rodSetValid(pb_) && rodSets_.freeA(A.getRodSetId()) &&
          rodSets_.freeB(B.getRodSetId())) {
        rodSets_.pair(A.getRodSetId(), B.getRodSetId());
      }
    }
  }

  // The names the definition texts go by, as the parts are matched now:
  // A's parts by their places, B's matched parts by their partner's place,
  // B's other parts by numbers past A's.
  void nameParts(DefinitionNames& namesA, DefinitionNames& namesB) const {
    const auto name = [](const Pairing& pairing, std::vector<std::uint64_t>& a,
                         std::vector<std::uint64_t>& b) {
      for (std::size_t i = 0; i < pairing.ofA.size(); i++) {
        a.push_back(i);
      }
      for (std::size_t j = 0; j < pairing.ofB.size(); j++) {
        b.push_back(pairing.ofB[j] != kNoPlace ? pairing.ofB[j] : pairing.ofA.size() + j);
      }
    };
    name(shapes_, namesA.shapes, namesB.shapes);
    name(colors_, namesA.colors, namesB.colors);
    name(rodSets_, namesA.rodSets, namesB.rodSets);
    // a color only one puzzle has: its rules are no part of a problem both
    // have (DefinitionNames); those of a color of B come with the color
    for (std::size_t i = 0; i < colors_.ofA.size(); i++) {
      if (colors_.ofA[i] == kNoPlace) {
        namesA.colors[i] = kNoName;
      }
    }
    for (std::size_t j = 0; j < colors_.ofB.size(); j++) {
      if (colors_.ofB[j] == kNoPlace) {
        namesB.colors[j] = kNoName;
      }
    }
  }

  // The shapes B's problem names whose match in A has other cells.
  [[nodiscard]] std::vector<unsigned int> shapesThatDiffer(unsigned int q) const {
    std::vector<unsigned int> out;
    for (const unsigned int j : shapesNamed(pb_.getProblem(q))) {
      if (j < shapes_.ofB.size() && shapes_.ofB[j] != kNoPlace &&
          keysA_[shapes_.ofB[j]] != keysB_[j]) {
        out.push_back(j);
      }
    }
    return out;
  }

  // Whether B's problem is on a rod set whose match in A has other rules
  // (another name alone is the same rod set, as a shape renamed is the same
  // piece).
  [[nodiscard]] bool rodSetDiffers(unsigned int q) const {
    const unsigned int r = pb_.getProblem(q).getRodSetId();
    return r < rodSets_.ofB.size() && rodSets_.ofB[r] != kNoPlace &&
           !sameRules(pa_.getRodSet(rodSets_.ofB[r]), pb_.getRodSet(r));
  }

  // The same problem in both: the same text over the matched parts, and
  // every shape it names matched with one of the same cells.
  [[nodiscard]] bool sameDefinition(unsigned int p, unsigned int q) const {
    return textsA_[p] == textsB_[q] && shapesThatDiffer(q).empty() && !rodSetDiffers(q);
  }

  // Whether two problems are the same in all the user sees: definition,
  // name and Solver settings (the uid is no part of it).
  [[nodiscard]] bool sameProblem(unsigned int p, unsigned int q) const {
    return sameDefinition(p, q) && pa_.getProblem(p).getName() == pb_.getProblem(q).getName() &&
           sameSolverSettings(p, q);
  }

  [[nodiscard]] bool sameSolverSettings(unsigned int p, unsigned int q) const {
    return shownSettings(pa_, pa_.getProblem(p)) == shownSettings(pb_, pb_.getProblem(q));
  }

  // As preferEqualShapes: a pair the uid made of two problems that differ
  // gives way to a problem the same in all the user sees, on either side (a
  // problem duplicated in one copy and the original then edited there).
  void preferEqualProblems() {
    const unsigned int na = pa_.getNumberOfProblems();
    const unsigned int nb = pb_.getNumberOfProblems();
    for (auto it = problemsByUid_.begin(); it != problemsByUid_.end();) {
      const auto [p, q] = *it;
      if (sameProblem(p, q)) {
        ++it;
        continue;
      }
      std::optional<unsigned int> theirs;  // of B, the same as A's `p`
      for (unsigned int r = 0; r < nb && !theirs; r++) {
        if (problems_.freeB(r) && sameProblem(p, r)) {
          theirs = r;
        }
      }
      std::optional<unsigned int> mine;  // of A, the same as B's `q`
      for (unsigned int r = 0; r < na && !mine; r++) {
        if (problems_.freeA(r) && sameProblem(r, q)) {
          mine = r;
        }
      }
      if (!theirs && !mine) {
        ++it;
        continue;
      }
      problems_.unpair(p, q);
      if (theirs) {
        problems_.pair(p, *theirs);
      }
      if (mine) {
        problems_.pair(*mine, q);
      }
      it = problemsByUid_.erase(it);
    }
  }

  // The problems no uid matched: by equal definition (one to one in list
  // order, those with the same name first), then by the same name and
  // place; these last unless the two are two problems by their uids
  // (twoProblems: what each copy adds lands at the end of the list, and two
  // problems without a name have the same name), or have one uid that did
  // not count (matchProblemsByUid: the definitions said no, and a place
  // says less).
  void matchProblemsLeft() {
    preferEqualProblems();
    for (const bool sameName : {true, false}) {
      for (unsigned int q = 0; q < pb_.getNumberOfProblems(); q++) {
        if (!problems_.freeB(q)) {
          continue;
        }
        for (unsigned int p = 0; p < pa_.getNumberOfProblems(); p++) {
          if (!problems_.freeA(p) || !sameDefinition(p, q) ||
              (sameName && pa_.getProblem(p).getName() != pb_.getProblem(q).getName())) {
            continue;
          }
          problems_.pair(p, q);
          break;
        }
      }
    }
    for (unsigned int q = 0; q < pb_.getNumberOfProblems() && q < pa_.getNumberOfProblems(); q++) {
      const std::uint64_t uid = pa_.getProblem(q).getUid();
      if (problems_.freeA(q) && problems_.freeB(q) &&
          pa_.getProblem(q).getName() == pb_.getProblem(q).getName() && !twoProblems(q, q) &&
          (uid == 0 || uid != pb_.getProblem(q).getUid())) {
        problems_.pair(q, q);
      }
    }
  }

  // ---- items ----

  std::uint32_t add(MergeSection section, MergeStatus status, std::string subject) {
    MergeItem item;
    item.key = static_cast<std::uint32_t>(plan_.items.size());
    item.section = section;
    item.status = status;
    item.subject = std::move(subject);
    plan_.items.push_back(std::move(item));
    plan_.data.emplace_back();
    return plan_.items.back().key;
  }

  void choose(std::uint32_t key, std::vector<MergeChoice> choices, MergeChoice byDefault) {
    plan_.items[key].choices = std::move(choices);
    plan_.items[key].choice = byDefault;
  }

  // An item only B has: added unless something it needs does not fit.
  void chooseOnlyB(std::uint32_t key, const std::string& blocked) {
    if (blocked.empty()) {
      choose(key, {MergeChoice::Add, MergeChoice::Skip}, MergeChoice::Add);
    } else {
      plan_.items[key].choice = MergeChoice::Skip;
      plan_.items[key].warnings.push_back(blocked);
    }
  }

  [[nodiscard]] static std::string colorSubject(unsigned int index) {
    return "Color " + Document::colorLabel(index);
  }

  void colorItems() {
    colorItemA_.assign(pa_.colorNumber(), 0);
    colorItemB_.assign(pb_.colorNumber(), 0);
    for (unsigned int i = 0; i < pa_.colorNumber(); i++) {
      const unsigned int j = colors_.ofA[i];
      const bool matched = j != kNoPlace;
      const bool equal = matched && pa_.getColor(i) == pb_.getColor(j);
      const std::uint32_t key =
          add(MergeSection::Colors,
              !matched ? MergeStatus::OnlyA : equal ? MergeStatus::Equal : MergeStatus::Different,
              colorSubject(i));
      MergeItem& item = plan_.items[key];
      MergeItemData& data = plan_.data[key];
      item.a = a_.colorIds()[i];
      data.placeA = i;
      data.nameA = colorText(pa_.getColor(i));
      colorItemA_[i] = key;
      if (!matched) {
        item.detail = data.nameA;
        continue;
      }
      item.b = b_.colorIds()[j];
      data.placeB = j;
      data.nameB = colorText(pb_.getColor(j));
      colorItemB_[j] = key;
      if (equal) {
        item.detail = data.nameA;
      } else {
        item.detail = data.nameA + " here, " + data.nameB + " there";
        choose(key, {MergeChoice::KeepA, MergeChoice::TakeB}, MergeChoice::KeepA);
      }
    }
    for (unsigned int j = 0; j < pb_.colorNumber(); j++) {
      if (!colors_.freeB(j)) {
        continue;
      }
      const std::uint32_t key = add(MergeSection::Colors, MergeStatus::OnlyB, colorSubject(j));
      plan_.items[key].b = b_.colorIds()[j];
      plan_.items[key].detail = colorText(pb_.getColor(j));
      plan_.data[key].placeB = j;
      plan_.data[key].nameB = plan_.items[key].detail;
      colorItemB_[j] = key;
      chooseOnlyB(key, colorFits_[j] ? std::string()
                                     : "does not fit: a puzzle has at most " +
                                           std::to_string(Puzzle::kMaxColors) + " colors");
    }
  }

  // "340 KB, shown by Shape “Cat”"
  [[nodiscard]] std::string pictureDetail(const Puzzle& puzzle, const PuzzleImage& image) const {
    std::vector<std::string> by;
    for (unsigned int s = 0; s < puzzle.getNumberOfShapes(); s++) {
      if (picturesShown(puzzle.getShape(s)).contains(image.id)) {
        by.push_back(shapeSubject(puzzle, s));
      }
    }
    std::string out = byteSize(image.bytes->size());
    if (!by.empty()) {
      out += ", shown by " + by.front();
      if (by.size() > 1) {
        out += " and " + number(by.size() - 1) + " more";
      }
    }
    return out;
  }

  // The pictures the files hold (those a shape shows). One only B has has
  // no choice of its own: it comes with the shape that shows it.
  void pictureItems() {
    std::set<unsigned int> matchedA;
    for (const auto& [idB, idA] : pictures_) {
      if (pb_.imageUsed(idB)) {
        matchedA.insert(idA);
      }
    }
    unsigned int n = 0;
    for (const PuzzleImage& image : pa_.images()) {
      n++;
      if (!pa_.imageUsed(image.id)) {
        continue;
      }
      const bool both = matchedA.contains(image.id);
      const std::uint32_t key = add(MergeSection::Pictures,
                                    both ? MergeStatus::Equal : MergeStatus::OnlyA,
                                    "Picture " + std::to_string(n));
      plan_.items[key].a = image.id;
      plan_.items[key].detail = pictureDetail(pa_, image);
      for (const auto& [idB, idA] : pictures_) {
        if (idA == image.id && pb_.imageUsed(idB)) {
          plan_.items[key].b = idB;
          break;
        }
      }
    }
    n = 0;
    for (const PuzzleImage& image : pb_.images()) {
      n++;
      const auto match = pictures_.find(image.id);
      if (!pb_.imageUsed(image.id) || (match != pictures_.end() && pa_.imageUsed(match->second))) {
        continue;
      }
      const std::uint32_t key =
          add(MergeSection::Pictures, MergeStatus::OnlyB, "Picture " + std::to_string(n));
      plan_.items[key].b = image.id;
      plan_.items[key].detail = pictureDetail(pb_, image) + ": comes with it";
      plan_.items[key].choice = MergeChoice::Add;
      pictureItemB_[image.id] = key;
    }
  }

  [[nodiscard]] std::string shapeSubject(const Puzzle& puzzle, unsigned int index) const {
    const ShapeAttrs& attrs = (&puzzle == &pa_ ? attrsA_ : attrsB_)[index];
    return subjectOf(attrs.board ? "Board" : "Shape", attrs.name, shapeLabel(puzzle, index));
  }

  // The name a shape goes by inside a sentence: its name, or its label.
  [[nodiscard]] std::string shapeShort(const Puzzle& puzzle, unsigned int index) const {
    const std::string& name = (&puzzle == &pa_ ? attrsA_ : attrsB_)[index].name;
    return name.empty() ? shapeLabel(puzzle, index) : name;
  }

  // "4×3×3, 30 cells"
  [[nodiscard]] static std::string shapeSize(const Voxel& v) {
    return sizeText(v) + ", " +
           counted(v.countState(Voxel::kFilled) + v.countState(Voxel::kVariable), "cell");
  }

  // How two matched shapes differ, in words.
  [[nodiscard]] std::string shapeDetail(unsigned int i, unsigned int j) const {
    const Voxel& va = pa_.getShape(i);
    const Voxel& vb = pb_.getShape(j);
    const ShapeAttrs& aa = attrsA_[i];
    const ShapeAttrs& ab = attrsB_[j];
    std::vector<std::string> parts;
    if (keysA_[i] != keysB_[j]) {
      const CellDiff d = cellDiff(va, vb, colors_.ofB);
      const std::uint64_t cells = d.states + d.colors;
      const bool sameSize =
          va.getX() == vb.getX() && va.getY() == vb.getY() && va.getZ() == vb.getZ();
      if (!sameSize) {
        parts.push_back(sizeText(va) + " here, " + sizeText(vb) + " there");
      }
      if (d.states == 0 && d.colors != 0) {
        parts.push_back("colors differ in " + counted(d.colors, "cell"));
      } else if (cells != 0) {
        parts.push_back(counted(cells, "cell differs", "cells differ"));
      }
    }
    if (aa.name != ab.name) {
      parts.push_back(renamedText(aa.name, ab.name));
    }
    if (aa.board != ab.board) {
      parts.emplace_back(aa.board ? "a board here, a piece there" : "a piece here, a board there");
    }
    if (aa.weight != ab.weight) {
      parts.push_back("weight " + std::to_string(aa.weight) + " here, " +
                      std::to_string(ab.weight) + " there");
    }
    if (aa.color != ab.color) {
      parts.emplace_back("color changed");
    }
    if (aa.diskSize != ab.diskSize) {
      parts.push_back("disc size " + std::to_string(aa.diskSize) + " here, " +
                      std::to_string(ab.diskSize) + " there");
    }
    if (aa.pictures != ab.pictures) {
      parts.emplace_back("picture changed");
    }
    if (aa.border != ab.border) {
      parts.emplace_back("border changed");
    }
    return semicolons(parts);
  }

  // What B's shape cannot be taken without: the colors of its cells and the
  // pictures it shows that only B has. Answers why it cannot be taken at
  // all (a color that does not fit); empty when it can.
  std::string shapeNeeds(unsigned int j, std::vector<std::uint32_t>& needs) const {
    const Voxel& v = pb_.getShape(j);
    std::set<unsigned int> used;
    for (unsigned int c = 0; c < v.getXYZ(); c++) {
      if (!v.isEmpty(c) && v.getColor(c) != 0) {
        used.insert(v.getColor(c) - 1);
      }
    }
    std::string blocked;
    for (const unsigned int color : used) {
      if (color < pb_.colorNumber() && colors_.freeB(color)) {
        needs.push_back(colorItemB_[color]);
        if (!colorFits_[color] && blocked.empty()) {
          blocked = "needs " + colorSubject(color) + " of " + plan_.otherName +
                    ", which does not fit";
        }
      }
    }
    for (const unsigned int picture : picturesShown(v)) {
      if (const auto it = pictureItemB_.find(picture); it != pictureItemB_.end()) {
        needs.push_back(it->second);
      }
    }
    return blocked;
  }

  void shapeItems() {
    const unsigned int na = pa_.getNumberOfShapes();
    const unsigned int nb = pb_.getNumberOfShapes();
    shapeItemA_.assign(na, 0);
    shapeItemB_.assign(nb, 0);
    shapeBlockedB_.assign(nb, std::string());
    for (unsigned int i = 0; i < na; i++) {
      const unsigned int j = shapes_.ofA[i];
      const bool matched = j != kNoPlace;
      const bool sameCells = matched && keysA_[i] == keysB_[j];
      const bool equal = sameCells && attrsA_[i] == attrsB_[j];
      const std::uint32_t key =
          add(MergeSection::Shapes,
              !matched ? MergeStatus::OnlyA : equal ? MergeStatus::Equal : MergeStatus::Different,
              shapeSubject(pa_, i));
      shapeItemA_[i] = key;
      plan_.items[key].a = a_.shapeIds()[i];
      plan_.data[key].placeA = i;
      plan_.data[key].nameA = attrsA_[i].name;
      plan_.data[key].board = attrsA_[i].board;
      if (!matched) {
        plan_.items[key].detail = shapeSize(pa_.getShape(i));
        continue;
      }
      shapeItemB_[j] = key;
      plan_.items[key].b = b_.shapeIds()[j];
      plan_.data[key].placeB = j;
      plan_.data[key].nameB = attrsB_[j].name;
      plan_.data[key].contentDiffers = !sameCells;
      if (equal) {
        continue;
      }
      const bool slidingBoard = attrsA_[i].board && sliding::isSliding(pa_);
      plan_.data[key].refits = slidingBoard && !sameCells;
      plan_.items[key].detail = shapeDetail(i, j);
      std::vector<std::uint32_t> needs;
      shapeBlockedB_[j] = shapeNeeds(j, needs);
      plan_.items[key].needs = std::move(needs);
      if (!shapeBlockedB_[j].empty()) {
        // B's cannot be taken: nothing to choose
        plan_.items[key].warnings.push_back(shapeBlockedB_[j]);
      } else if (pa_.tray() && i == 0) {
        // a tilted tray has one board
        choose(key, {MergeChoice::KeepA, MergeChoice::TakeB}, MergeChoice::KeepA);
      } else if (!shapeNoRoomB_[j].empty()) {
        // B's can take the place of A's, not stand beside it
        choose(key, {MergeChoice::KeepA, MergeChoice::TakeB}, MergeChoice::KeepA);
        plan_.items[key].warnings.push_back("beside this puzzle\xE2\x80\x99s it " +
                                            shapeNoRoomB_[j]);
      } else {
        choose(key, {MergeChoice::KeepA, MergeChoice::TakeB, MergeChoice::KeepBoth},
               MergeChoice::KeepA);
        if (slidingBoard && !pausedMarkedA_.empty()) {
          plan_.items[key].warnings.push_back("Added beside this puzzle\xE2\x80\x99s, it " +
                                              searchLeftBehind());
        }
      }
    }
    for (unsigned int j = 0; j < nb; j++) {
      if (!shapes_.freeB(j)) {
        continue;
      }
      const std::uint32_t key = add(MergeSection::Shapes, MergeStatus::OnlyB, shapeSubject(pb_, j));
      shapeItemB_[j] = key;
      plan_.items[key].b = b_.shapeIds()[j];
      plan_.items[key].detail = shapeSize(pb_.getShape(j));
      plan_.data[key].placeB = j;
      plan_.data[key].nameB = attrsB_[j].name;
      plan_.data[key].board = attrsB_[j].board;
      std::vector<std::uint32_t> needs;
      shapeBlockedB_[j] = shapeNeeds(j, needs);
      plan_.items[key].needs = std::move(needs);
      chooseOnlyB(key, !shapeBlockedB_[j].empty() ? shapeBlockedB_[j] : shapeNoRoomB_[j]);
      if (!plan_.items[key].choices.empty() && attrsB_[j].board && !pausedMarkedA_.empty()) {
        // nothing is lost unless chosen: a paused search of A would be
        shapeHeldBackB_[j] = true;
        plan_.items[key].choice = MergeChoice::Skip;
        plan_.items[key].warnings.push_back("Added, it " + searchLeftBehind() +
                                            " Left out unless chosen.");
      }
    }
  }

  // What a board added does to the paused problems of A: the end of a
  // sentence that begins "Added, it".
  [[nodiscard]] std::string searchLeftBehind() const {
    std::string who = problemSubject(pa_, pausedMarkedA_.front());
    if (pausedMarkedA_.size() > 1) {
      who += " and " + counted(pausedMarkedA_.size() - 1, "more paused problem");
    }
    return "goes above the pieces, and every piece moves one place down the list. A paused "
           "sliding search is saved under a name made of its pieces\xE2\x80\x99 places: " +
           who + " would no longer find " + (pausedMarkedA_.size() > 1 ? "their" : "its") +
           " saved search" + (pausedMarkedA_.size() > 1 ? "es" : "") +
           ", and Continue would start over.";
  }

  // "rods 3 here, 4 there"
  [[nodiscard]] static std::string rodSetDetail(const stacking::RodSet& ra,
                                                const stacking::RodSet& rb) {
    std::vector<std::string> parts;
    if (ra.name != rb.name) {
      parts.push_back(renamedText(ra.name, rb.name));
    }
    if (ra.rodCount != rb.rodCount) {
      parts.push_back("rods " + std::to_string(ra.rodCount) + " here, " +
                      std::to_string(rb.rodCount) + " there");
    }
    stacking::RodSet sameName = rb;
    sameName.name = ra.name;
    sameName.rodCount = ra.rodCount;
    if (!(ra == sameName)) {
      parts.emplace_back("rules differ");
    }
    return semicolons(parts);
  }

  void rodSetItems() {
    rodSetItemA_.assign(pa_.rodSetCount(), 0);
    rodSetItemB_.assign(pb_.rodSetCount(), 0);
    const auto subject = [](const Puzzle& puzzle, unsigned int index) {
      return subjectOf("Rod set", puzzle.getRodSet(index).name, Document::rodSetLabel(index));
    };
    const auto rods = [](const stacking::RodSet& r) { return counted(r.rodCount, "rod"); };
    for (unsigned int i = 0; i < pa_.rodSetCount(); i++) {
      const unsigned int j = rodSets_.ofA[i];
      const bool matched = j != kNoPlace;
      const bool equal = matched && pa_.getRodSet(i) == pb_.getRodSet(j);
      const std::uint32_t key =
          add(MergeSection::RodSets,
              !matched ? MergeStatus::OnlyA : equal ? MergeStatus::Equal : MergeStatus::Different,
              subject(pa_, i));
      rodSetItemA_[i] = key;
      plan_.items[key].a = a_.rodSetIds()[i];
      plan_.data[key].placeA = i;
      plan_.data[key].nameA = pa_.getRodSet(i).name;
      if (!matched) {
        plan_.items[key].detail = rods(pa_.getRodSet(i));
        continue;
      }
      rodSetItemB_[j] = key;
      plan_.items[key].b = b_.rodSetIds()[j];
      plan_.data[key].placeB = j;
      plan_.data[key].nameB = pb_.getRodSet(j).name;
      if (!equal) {
        stacking::RodSet sameName = pb_.getRodSet(j);
        sameName.name = pa_.getRodSet(i).name;
        plan_.data[key].contentDiffers = !(sameName == pa_.getRodSet(i));
        plan_.items[key].detail = rodSetDetail(pa_.getRodSet(i), pb_.getRodSet(j));
        choose(key, {MergeChoice::KeepA, MergeChoice::TakeB, MergeChoice::KeepBoth},
               MergeChoice::KeepA);
      }
    }
    for (unsigned int j = 0; j < pb_.rodSetCount(); j++) {
      if (!rodSets_.freeB(j)) {
        continue;
      }
      const std::uint32_t key = add(MergeSection::RodSets, MergeStatus::OnlyB, subject(pb_, j));
      rodSetItemB_[j] = key;
      plan_.items[key].b = b_.rodSetIds()[j];
      plan_.items[key].detail = rods(pb_.getRodSet(j));
      plan_.data[key].placeB = j;
      plan_.data[key].nameB = pb_.getRodSet(j).name;
      chooseOnlyB(key, {});
    }
  }

  [[nodiscard]] static std::string problemSubject(const Puzzle& puzzle, unsigned int index) {
    return subjectOf("Problem", puzzle.getProblem(index).getName(), Document::problemLabel(index));
  }

  // "6 pieces, 1 solution", "6 pieces, no solutions, paused"
  [[nodiscard]] static std::string problemSize(const Problem& problem) {
    std::string out = counted(problem.getNumberOfPieces(), "piece");
    const unsigned int saved = problem.getNumberOfSavedSolutions();
    out += saved == 0 ? ", no solutions" : ", " + counted(saved, "solution");
    if (problem.getSolveState() == ProblemState::Solving) {
      out += ", paused";
    }
    return out;
  }

  // A part's count of pieces: "2", or "1-3".
  [[nodiscard]] static std::string partCount(const Part& part) {
    return part.min == part.max ? std::to_string(part.max)
                                : std::to_string(part.min) + "-" + std::to_string(part.max);
  }

  // A problem's color rules as the names tell them, those of a color the
  // other puzzle lacks left out.
  [[nodiscard]] static std::set<std::pair<std::uint64_t, std::uint64_t>> rulesOf(
      const Problem& problem, const DefinitionNames& names) {
    const auto name = [&](std::uint32_t place) {
      return place < names.colors.size() ? names.colors[place] : (std::uint64_t{1} << 32) + place;
    };
    std::set<std::pair<std::uint64_t, std::uint64_t>> rules;
    for (const std::uint32_t rule : problem.getColorConstraints()) {
      const std::pair<std::uint64_t, std::uint64_t> named{name(rule >> 16), name(rule & 0xFFFFU)};
      if (named.first != kNoName && named.second != kNoName) {
        rules.insert(named);
      }
    }
    return rules;
  }

  [[nodiscard]] std::uint64_t shapeNameB(std::uint64_t place) const {
    return place < namesB_.shapes.size() ? namesB_.shapes[place] : (std::uint64_t{1} << 32) + place;
  }

  // How the definitions of two matched problems differ, in words: what of
  // them is not the same over the matched parts.
  void definitionWords(unsigned int p, unsigned int q, std::vector<std::string>& parts) const {
    const Problem& A = pa_.getProblem(p);
    const Problem& B = pb_.getProblem(q);
    if (textsA_[p] != textsB_[q]) {
      const std::size_t before = parts.size();
      // the pieces: which shapes, how many, in which groups
      const std::vector<Part>& partsA = A.getParts();
      const std::vector<Part>& partsB = B.getParts();
      bool sameShapes = partsA.size() == partsB.size();
      bool sameGroups = sameShapes;
      std::vector<std::size_t> counts;
      for (std::size_t k = 0; sameShapes && k < partsA.size(); k++) {
        if (partsA[k].shapeId != shapeNameB(partsB[k].shapeId)) {
          sameShapes = false;
        } else if (partsA[k].min != partsB[k].min || partsA[k].max != partsB[k].max) {
          counts.push_back(k);
        }
        sameGroups = sameGroups && partsA[k].groups == partsB[k].groups;
      }
      if (!sameShapes || counts.size() > 1) {
        parts.emplace_back("pieces changed");
      } else if (counts.size() == 1) {
        const std::size_t k = counts.front();
        parts.push_back("pieces changed (" + shapeShort(pa_, partsA[k].shapeId) + " " +
                        partCount(partsA[k]) + " to " + partCount(partsB[k]) + ")");
      }
      if (sameShapes && !sameGroups) {
        parts.emplace_back("groups changed");
      }
      const auto shapeOf = [&](bool valid, unsigned int id, bool ofB) -> std::uint64_t {
        return !valid ? ~std::uint64_t{0} : ofB ? shapeNameB(id) : id;
      };
      if (shapeOf(A.resultValid(), A.resultValid() ? A.getResultId() : 0, false) !=
          shapeOf(B.resultValid(), B.resultValid() ? B.getResultId() : 0, true)) {
        parts.emplace_back("result changed");
      }
      if (shapeOf(A.goalValid(), A.goalValid() ? A.getGoalId() : 0, false) !=
          shapeOf(B.goalValid(), B.goalValid() ? B.getGoalId() : 0, true)) {
        parts.emplace_back("goal changed");
      }
      // (a sliding solve sets the limit itself: no part of the problem there)
      if (!sliding::isSliding(pa_) &&
          (A.maxHolesDefined() != B.maxHolesDefined() ||
           (A.maxHolesDefined() && A.getMaxHoles() != B.getMaxHoles()))) {
        parts.emplace_back("hole limit changed");
      }
      if (rulesOf(A, namesA_) != rulesOf(B, namesB_)) {
        parts.emplace_back("color rules changed");
      }
      // a sliding problem's starts and goals, a stacking problem's stacks
      for (const bool goal : {false, true}) {
        const SlideMarks& ma = A.slideMarks();
        const SlideMarks& mb = B.slideMarks();
        bool same = ma.size(goal) == mb.size(goal);
        for (std::size_t c = 0; same && c < ma.size(goal); c++) {
          const unsigned int markB = mb.get(c, goal);
          same = ma.get(c, goal) == (markB == 0 ? 0 : shapeNameB(markB - 1) + 1);
        }
        if (!same) {
          parts.emplace_back(goal ? "goal layout differs" : "start layout differs");
        }
      }
      const auto sameStacks = [&](const stacking::StackMap& sa, const stacking::StackMap& sb) {
        if (sa.rods.size() != sb.rods.size()) {
          return false;
        }
        for (std::size_t r = 0; r < sa.rods.size(); r++) {
          if (sa.rods[r].size() != sb.rods[r].size()) {
            return false;
          }
          for (std::size_t d = 0; d < sa.rods[r].size(); d++) {
            if (sa.rods[r][d].shapeId != shapeNameB(sb.rods[r][d].shapeId) ||
                sa.rods[r][d].instance != sb.rods[r][d].instance) {
              return false;
            }
          }
        }
        return true;
      };
      const unsigned int rodB = B.getRodSetId();
      const std::uint64_t rodNameB = rodB < namesB_.rodSets.size() ? namesB_.rodSets[rodB] : rodB;
      if (!sameStacks(A.startStacks(), B.startStacks()) ||
          !sameStacks(A.goalStacks(), B.goalStacks()) ||
          (A.rodSetValid(pa_) || B.rodSetValid(pb_)) != (A.rodSetValid(pa_) && B.rodSetValid(pb_)) ||
          (A.rodSetValid(pa_) && A.getRodSetId() != rodNameB)) {
        parts.emplace_back("stacks differ");
      }
      if (parts.size() == before) {
        // (the XML kept for it, or whatever the file comes to hold)
        parts.emplace_back("definition differs");
      }
    }
    const std::vector<unsigned int> shapes = shapesThatDiffer(q);
    for (std::size_t k = 0; k < shapes.size() && k < 2; k++) {
      parts.push_back("uses " + shapeSubject(pa_, shapes_.ofB[shapes[k]]) + ", which differs");
    }
    if (shapes.size() > 2) {
      parts.push_back("uses " + counted(shapes.size() - 2, "more shape") + " that differ");
    }
    if (rodSetDiffers(q)) {
      parts.emplace_back("its rod set differs");
    }
  }

  // What B's problem cannot be taken without: the shapes it names that only
  // B has or whose cells differ, the colors of its rules that only B has,
  // its rod set. Answers why it cannot be taken at all; empty when it can.
  std::string problemNeeds(unsigned int q, std::vector<std::uint32_t>& needs) const {
    const Problem& B = pb_.getProblem(q);
    std::string blocked;
    for (const unsigned int j : shapesNamed(B)) {
      if (j >= pb_.getNumberOfShapes()) {
        continue;
      }
      const MergeItem& shape = plan_.items[shapeItemB_[j]];
      if (shape.status == MergeStatus::OnlyB ||
          (shape.status == MergeStatus::Different && plan_.data[shape.key].contentDiffers)) {
        needs.push_back(shape.key);
        if (!shapeBlockedB_[j].empty() && blocked.empty()) {
          blocked = "needs " + shapeSubject(pb_, j) + " of " + plan_.otherName +
                    ", which cannot be taken";
        }
        if (!shapeNoRoomB_[j].empty() && blocked.empty()) {
          blocked = "needs " + shapeSubject(pb_, j) + " of " + plan_.otherName +
                    ", which cannot be added";
        }
      }
    }
    // a start or a goal names its piece by a place among the first 255
    for (const unsigned int j : marksOf(B)) {
      if (j < lastPlaceB_.size() && lastPlaceB_[j] >= SlideMarks::kMaxMark && blocked.empty()) {
        blocked = "has a start or a goal of " + shapeSubject(pb_, j) +
                  ", which would stand past the 255th place in the list here: only the first "
                  "255 shapes can have one";
      }
    }
    std::set<unsigned int> colors;
    for (const std::uint32_t rule : B.getColorConstraints()) {
      colors.insert(rule >> 16);
      colors.insert(rule & 0xFFFFU);
    }
    for (const unsigned int color : colors) {
      if (color < pb_.colorNumber() && colors_.freeB(color)) {
        needs.push_back(colorItemB_[color]);
        if (!colorFits_[color] && blocked.empty()) {
          blocked = "needs " + colorSubject(color) + " of " + plan_.otherName +
                    ", which does not fit";
        }
      }
    }
    if (const unsigned int r = B.getRodSetId(); r < pb_.rodSetCount()) {
      const MergeItem& rodSet = plan_.items[rodSetItemB_[r]];
      if (rodSet.status == MergeStatus::OnlyB || rodSet.status == MergeStatus::Different) {
        needs.push_back(rodSet.key);
      }
    }
    std::sort(needs.begin(), needs.end());
    return blocked;
  }

  // "keepMirrors: 1 here, 0 there"
  [[nodiscard]] static std::string settingsDetail(const std::map<std::string, std::string>& sa,
                                                  const std::map<std::string, std::string>& sb) {
    std::set<std::string> names;
    for (const auto& [name, value] : sa) {
      names.insert(name);
    }
    for (const auto& [name, value] : sb) {
      names.insert(name);
    }
    std::vector<std::string> parts;
    std::size_t more = 0;
    for (const std::string& name : names) {
      const auto ia = sa.find(name);
      const auto ib = sb.find(name);
      if (ia != sa.end() && ib != sb.end() && ia->second == ib->second) {
        continue;
      }
      if (parts.size() == 3) {
        more++;
        continue;
      }
      parts.push_back(name + ": " + (ia != sa.end() ? ia->second : std::string("not set")) +
                      " here, " + (ib != sb.end() ? ib->second : std::string("not set")) +
                      " there");
    }
    std::string out = "Solver: " + semicolons(parts);
    if (more != 0) {
      out += "; and " + number(more) + " more";
    }
    return out;
  }

  // Whether a problem holds anything of a solve: saved solutions, or a
  // state and counts.
  static bool hasResults(const Problem& problem) {
    return problem.getNumberOfSavedSolutions() != 0 ||
           problem.getSolveState() != ProblemState::Unsolved;
  }

  // "3", "none"
  static std::string savedText(const Problem& problem) {
    const unsigned int n = problem.getNumberOfSavedSolutions();
    return n == 0 ? "none" : number(n);
  }

  void solutionsItem(std::uint32_t parent, unsigned int p, unsigned int q, bool same) {
    const Problem& A = pa_.getProblem(p);
    const Problem& B = pb_.getProblem(q);
    if (!hasResults(A) && !hasResults(B)) {
      return;
    }
    const std::uint32_t key =
        add(MergeSection::Solutions, MergeStatus::Different, plan_.items[parent].subject);
    plan_.items[key].a = plan_.items[parent].a;
    plan_.items[key].b = plan_.items[parent].b;
    plan_.items[key].parent = parent;
    plan_.data[key].placeA = p;
    plan_.data[key].placeB = q;
    plan_.data[key].countA = A.getNumberOfSavedSolutions();
    plan_.data[key].countB = B.getNumberOfSavedSolutions();
    std::string detail = "here " + savedText(A) + ", there " + savedText(B);
    if (!same) {
      // each side's solutions are of its own problem: nothing to choose
      // here, they follow the problem's choice
      plan_.data[key].contentDiffers = true;
      plan_.items[key].detail =
          detail + ": the problem differs, so they stay with the problem they were found for";
      return;
    }
    // By what both solves take for one solution, as the two lists
    // together bear it out: a copy either of them kept apart stays apart,
    // a solution here and its mirror image there too.
    MergeSolutionKeys keys;
    keys.item = key;
    std::uint64_t stale = 0;
    {
      const SavedSolutionKeys here = savedSolutionKeys(pa_, A);
      const SavedSolutionKeys there = savedSolutionKeys(pb_, B);
      keys.symmetry = commonSymmetry(here, there);
      keys.a = here.under(keys.symmetry);
      keys.b = there.under(keys.symmetry);
      stale = there.stale;
    }
    // the solutions both hold of which B's copy holds more of its
    // take-apart: a merge keeps the fuller copy (as it replaces them:
    // Document::applyMerge)
    std::uint64_t fuller = 0;
    {
      std::map<MergeKey, unsigned int> atA;
      for (unsigned int s = 0; s < keys.a.size(); s++) {
        atA.emplace(keys.a[s], s);
      }
      std::set<unsigned int> taken;
      for (unsigned int s = 0; s < keys.b.size(); s++) {
        const auto it = atA.find(keys.b[s]);
        if (it != atA.end() &&
            takeApartRank(B.getSavedSolution(s)) > takeApartRank(A.getSavedSolution(it->second)) &&
            taken.insert(it->second).second) {
          fuller++;
        }
      }
    }
    const auto unique = [](std::vector<MergeKey>& v) {
      std::sort(v.begin(), v.end());
      v.erase(std::unique(v.begin(), v.end()), v.end());
    };
    unique(keys.a);
    unique(keys.b);
    std::vector<MergeKey> common;
    std::set_intersection(keys.a.begin(), keys.a.end(), keys.b.begin(), keys.b.end(),
                          std::back_inserter(common));
    MergeSolutionCounts counts;
    counts.fullerB = fuller;
    counts.common = common.size();
    counts.onlyA = keys.a.size() - common.size();
    counts.onlyB = keys.b.size() - common.size();
    counts.staleB = stale;
    plan_.items[key].solutions = counts;

    const bool solvedA = A.getSolveState() == ProblemState::Solved;
    const bool solvedB = B.getSolveState() == ProblemState::Solved;
    MergeItem& item = plan_.items[key];
    if (!hasResults(B)) {
      item.status = MergeStatus::OnlyA;
    } else if (!hasResults(A)) {
      item.status = MergeStatus::OnlyB;
      choose(key, {MergeChoice::Add, MergeChoice::Skip}, MergeChoice::Add);
    } else if (counts.onlyA == 0 && counts.onlyB == 0 && fuller == 0 &&
               resultsRank(A) == resultsRank(B)) {
      // the same list, each solution with as much of its take-apart here,
      // and neither solve further than the other: a merge changes nothing
      item.status = MergeStatus::Equal;
      detail = keys.a.empty() ? "no solutions in either" : "the same " + counted(keys.a.size(), "solution");
    } else if (A.getSolveState() == ProblemState::Solving &&
               B.getSolveState() == ProblemState::Solving) {
      // two positions cannot be merged, and a solve carried on from one
      // would find the other's solutions again as new ones: nothing to
      // choose here, the solutions follow the position kept (pausedItem)
      item.warnings.emplace_back(
          "Both solves are paused: the merged problem keeps the solutions of the position that "
          "is kept.");
    } else {
      choose(key, {MergeChoice::Union, MergeChoice::KeepA, MergeChoice::TakeB},
             MergeChoice::Union);
    }
    if (item.status != MergeStatus::Equal) {
      if (counts.common != 0 || (counts.onlyA != 0 && counts.onlyB != 0)) {
        detail += "; " + number(counts.common) + " in common";
      }
      const bool pausedA = A.getSolveState() == ProblemState::Solving;
      const bool pausedB = B.getSolveState() == ProblemState::Solving;
      if (solvedA != solvedB) {
        detail += solvedB ? "; solved there, not here" : "; solved here, not there";
      } else if (pausedA != pausedB && hasResults(A) && hasResults(B)) {
        detail += pausedB ? "; paused there, not here" : "; paused here, not there";
      }
      if (fuller != 0) {
        detail += "; " + number(fuller) +
                  (fuller == 1 ? " has more of its take-apart there"
                               : " have more of their take-apart there");
      }
      // a solution found for pieces that were changed since: kept as it
      // is, and said
      if (stale != 0) {
        detail += "; " + number(stale) + " there no longer " +
                  (stale == 1 ? "fits its pieces" : "fit their pieces");
      }
    }
    item.detail = std::move(detail);
    plan_.solutionKeys.push_back(std::move(keys));
  }

  void gameItem(std::uint32_t parent, unsigned int p, unsigned int q) {
    const auto ga = gamesA_.find(a_.problemIds()[p]);
    const auto gb = gamesB_.find(b_.problemIds()[q]);
    const bool hasA = ga != gamesA_.end();
    const bool hasB = gb != gamesB_.end();
    if (!hasA && !hasB) {
      return;
    }
    // the same game: the same text (the move shown aside)
    const bool equal = hasA && hasB && ga->second.text == gb->second.text;
    const std::uint32_t key =
        add(MergeSection::Games,
            !hasB ? MergeStatus::OnlyA : !hasA ? MergeStatus::OnlyB
                    : equal ? MergeStatus::Equal : MergeStatus::Different,
            plan_.items[parent].subject);
    MergeItem& item = plan_.items[key];
    item.a = plan_.items[parent].a;
    item.b = plan_.items[parent].b;
    item.parent = parent;
    plan_.data[key].placeA = p;
    plan_.data[key].placeB = q;
    const std::int64_t movesA = hasA ? ga->second.moves : -1;
    const std::int64_t movesB = hasB ? gb->second.moves : -1;
    plan_.data[key].countA = movesA > 0 ? static_cast<std::uint64_t>(movesA) : 0;
    plan_.data[key].countB = movesB > 0 ? static_cast<std::uint64_t>(movesB) : 0;
    plan_.data[key].nameA = hasA ? movesText(movesA) : std::string();
    plan_.data[key].nameB = hasB ? movesText(movesB) : std::string();
    if (!hasB) {
      item.detail = "here " + movesText(movesA);
    } else if (!hasA) {
      item.detail = "there " + movesText(movesB);
      choose(key, {MergeChoice::Add, MergeChoice::Skip}, MergeChoice::Add);
    } else if (equal) {
      item.detail = "the same game (" + movesText(movesA) + ")";
    } else {
      item.detail = "here " + movesText(movesA) + ", there " + movesText(movesB);
      choose(key, {MergeChoice::KeepA, MergeChoice::TakeB}, MergeChoice::KeepA);
    }
  }

  // "paused 98 moves deep", "paused after 12 assemblies"
  [[nodiscard]] std::string pausedText(const Problem& problem) const {
    if (searchInCache()) {
      return problem.getSearchDepth() != 0
                 ? "paused " + counted(problem.getSearchDepth(), "move") + " deep"
                 : "paused";
    }
    return "paused after " + counted(problem.getNumAssemblies(), "assembly", "assemblies");
  }

  // A sliding or stacking search is kept in the cache folder of the
  // computer that ran it, not in the file.
  [[nodiscard]] bool searchInCache() const {
    return sliding::isSliding(pa_) || stacking::isStacking(pa_);
  }

  // `same`: the two problems have the same definition, so that one's
  // position can stand for the other's.
  void pausedItem(std::uint32_t parent, unsigned int p, unsigned int q, bool same) {
    const Problem& A = pa_.getProblem(p);
    const Problem& B = pb_.getProblem(q);
    const bool pausedA = A.getSolveState() == ProblemState::Solving;
    const bool pausedB = B.getSolveState() == ProblemState::Solving;
    if (!pausedA && !pausedB) {
      return;
    }
    // the same position in both (two copies of one file): what the solve
    // left is the same to the last number
    const bool samePosition = pausedA && pausedB && same && A.sameResultsAs(B);
    const std::uint32_t key = add(MergeSection::PausedSolves,
                                  !pausedB       ? MergeStatus::OnlyA
                                  : !pausedA     ? MergeStatus::OnlyB
                                  : samePosition ? MergeStatus::Equal
                                                 : MergeStatus::Different,
                                  plan_.items[parent].subject);
    MergeItem& item = plan_.items[key];
    item.a = plan_.items[parent].a;
    item.b = plan_.items[parent].b;
    item.parent = parent;
    plan_.data[key].placeA = p;
    plan_.data[key].placeB = q;
    if (samePosition) {
      item.detail = "the same position: " + pausedText(A);
      return;
    }
    std::vector<std::string> parts;
    if (pausedA) {
      parts.push_back("here: " + pausedText(A));
    }
    if (pausedB) {
      parts.push_back("there: " + pausedText(B));
    }
    item.detail = semicolons(parts);
    if (pausedA && pausedB && same) {
      // two positions cannot be merged: one is kept, with its solutions
      item.detail += "; one position is kept";
      choose(key, {MergeChoice::KeepA, MergeChoice::TakeB}, MergeChoice::KeepA);
    } else if (pausedA && pausedB) {
      item.detail += "; each stays with its problem";
    }
    if (!searchInCache()) {
      if (pausedB) {
        item.warnings.emplace_back(
            "Its position is in the file: it is carried on here when its results are kept.");
      }
      return;
    }
    // A sliding or stacking search: what the merge does with the positions,
    // and where Continue finds a saved search afterwards.
    const std::string& other = plan_.otherName;
    const bool solvedA = A.getSolveState() == ProblemState::Solved;
    const bool solvedB = B.getSolveState() == ProblemState::Solved;
    bool comes = false;  // B's position may come to stand in A's problem
    if (!same) {
      if (pausedB) {
        item.warnings.push_back("The problems differ, so a position stays with its own problem: " +
                                other + "\xE2\x80\x99s is paused here where its problem is taken in "
                                "place of this one.");
        item.warnings.push_back(searchWhere() + " " + carriedAsNamedHere());
      }
    } else if (pausedA && pausedB) {
      item.warnings.emplace_back(
          "Two paused searches cannot be merged: one position is kept, with its counts and its "
          "solutions, and the other is dropped from the merged file. No saved search is moved or "
          "deleted.");
      comes = true;
    } else if (pausedB && solvedA) {
      item.warnings.emplace_back(
          "This puzzle\xE2\x80\x99s solve of the problem is finished: its results are kept, and "
          "the position paused there is not taken.");
    } else if (pausedB) {
      item.warnings.emplace_back(
          "With its solutions taken, the problem is paused here as it is there.");
      comes = true;
    } else if (solvedB) {
      item.warnings.push_back(other + "\xE2\x80\x99s solve of the problem is finished: with the "
                              "solutions united the problem is solved here, and the position "
                              "paused here is dropped from the file (its saved search stays in "
                              "the cache folder: nothing is deleted).");
    }
    if (comes) {
      // the same name here and there: the same folder, on a computer that
      // holds it
      // (B's position, taken, brings the uid its search goes by, where no
      // other problem here has it: Document::applyMerge)
      Problem named = A.copyDefinition();
      const bool uidTaken = B.getUid() != 0 && uidOfA(B.getUid(), p);
      named.setUid(uidTaken ? A.getUid() : B.getUid());
      const bool sameName = searchNameOf(pa_, named) == searchNameOf(pb_, B);
      const std::string why =
          !uidTaken
              ? (sliding::isSliding(pa_) ? "its pieces stand at other places in the list"
                                         : "its discs stand at other places in the list")
              : "another problem here goes by part of that name";
      item.warnings.push_back(
          searchWhere() + " " +
          (sameName
               ? "The problem goes by the same name here, so Continue carries the search on where "
                 "this computer holds it, and starts over where it does not (it says so first). "
                 "To carry it on here from another computer, export it there (File \xE2\x96\xB8 "
                 "Export \xE2\x96\xB8 Paused Solver State) and import it here."
               : "The problem goes by another name here (" + why +
                     "), so Continue starts over here (it says so first); the search itself is "
                     "carried on from " + other + "."));
    }
    if (pausedB && allows(plan_.items[parent], MergeChoice::KeepBoth)) {
      item.warnings.emplace_back(
          "Added beside this puzzle\xE2\x80\x99s (keep both), the problem is a copy of its own, "
          "which no saved search is named for: it is added with its solutions, as not solved.");
    }
  }

  // Where a sliding or stacking search paused in B is kept.
  [[nodiscard]] std::string searchWhere() const {
    return std::string("The saved search of the solve paused there is in the cache folder of the "
                       "computer that ran it, under a name made from the problem ") +
           (sliding::isSliding(pa_)
                ? "and its definition (its board with the starts and goals, its pieces and their "
                  "places in the list)"
                : "and its definition (its rod set\xE2\x80\x99s rules, its discs and its stacks)") +
           ", not in the file.";
  }

  // What Continue does with a problem of B that comes to stand in A whole.
  [[nodiscard]] static std::string carriedAsNamedHere() {
    return "Continue carries the search on where this computer holds it under the name the "
           "problem has here, and starts over where it does not (it says so first).";
  }

  // Whether a problem of A, `but` aside, has this uid.
  [[nodiscard]] bool uidOfA(std::uint64_t uid, unsigned int but = kNoPlace) const {
    for (unsigned int p = 0; p < pa_.getNumberOfProblems(); p++) {
      if (p != but && pa_.getProblem(p).getUid() == uid) {
        return true;
      }
    }
    return false;
  }

  // Sliding: for each piece of A whose cells differ in B, the problems of A
  // whose starts or goals of it would go with B's taken in its place: they
  // are whole pieces as A draws it, not as B does (what
  // sliding::dropChangedStamps drops once the shape is replaced).
  void slidingUnmarks(const std::vector<std::uint32_t>& itemA) {
    if (!sliding::isSliding(pa_)) {
      return;
    }
    for (unsigned int i = 0; i < pa_.getNumberOfShapes() && i < SlideMarks::kMaxMark; i++) {
      const unsigned int j = shapes_.ofA[i];
      if (j == kNoPlace || attrsA_[i].board || keysA_[i] == keysB_[j] ||
          sliding::isHiddenSlidingShape(&pa_.getShape(i))) {
        continue;
      }
      for (unsigned int p = 0; p < pa_.getNumberOfProblems(); p++) {
        const Problem& A = pa_.getProblem(p);
        if (!sliding::usesStartMarks(pa_, A)) {
          continue;
        }
        const unsigned int tray = A.getResultId();
        const unsigned int copies = sliding::pieceCopies(pa_, tray, i, &A);
        bool goes = false;
        for (const bool goal : {false, true}) {
          const auto split =
              sliding::stampCopies(pa_.getShape(tray), A.slideMarks(), pb_.getShape(j), i, goal);
          goes = goes || !split || split->size() > copies;
        }
        if (goes) {
          plan_.data[shapeItemA_[i]].unmarks.push_back(itemA[p]);
        }
      }
    }
  }

  void problemItems() {
    const unsigned int na = pa_.getNumberOfProblems();
    const unsigned int nb = pb_.getNumberOfProblems();
    std::vector<std::uint32_t> itemA(na, 0);
    for (unsigned int p = 0; p < na; p++) {
      const Problem& A = pa_.getProblem(p);
      const unsigned int q = problems_.ofA[p];
      if (q == kNoPlace) {
        const std::uint32_t key = add(MergeSection::Problems, MergeStatus::OnlyA,
                                      problemSubject(pa_, p));
        itemA[p] = key;
        plan_.items[key].a = a_.problemIds()[p];
        plan_.items[key].detail = problemSize(A);
        plan_.data[key].placeA = p;
        plan_.data[key].nameA = A.getName();
        plan_.data[key].countA = A.getNumberOfSavedSolutions();
        continue;
      }
      const Problem& B = pb_.getProblem(q);
      const bool same = sameDefinition(p, q);
      const bool sameSettings = sameSolverSettings(p, q);
      std::vector<std::string> parts;
      if (A.getName() != B.getName()) {
        parts.push_back(renamedText(A.getName(), B.getName()));
      }
      if (!same) {
        definitionWords(p, q, parts);
      }
      if (!sameSettings) {
        parts.emplace_back("Solver settings differ");
      }
      const bool equal = parts.empty();
      // (how the two were matched, by uid or by content, is not the user's:
      // a uid is never seen, and the merge leaves one uid to both)
      const std::uint32_t key =
          add(MergeSection::Problems, equal ? MergeStatus::Equal : MergeStatus::Different,
              problemSubject(pa_, p));
      itemA[p] = key;
      plan_.items[key].a = a_.problemIds()[p];
      plan_.items[key].b = b_.problemIds()[q];
      plan_.items[key].detail = semicolons(parts);
      plan_.data[key].placeA = p;
      plan_.data[key].placeB = q;
      plan_.data[key].nameA = A.getName();
      plan_.data[key].nameB = B.getName();
      plan_.data[key].contentDiffers = !same;
      plan_.data[key].countA = A.getNumberOfSavedSolutions();
      plan_.data[key].countB = B.getNumberOfSavedSolutions();
      // (its game comes with a copy added beside A's)
      plan_.data[key].bringsGame = gamesB_.contains(b_.problemIds()[q]);
      if (!equal) {
        std::vector<std::uint32_t> needs;
        const std::string blocked = problemNeeds(q, needs);
        plan_.items[key].needs = std::move(needs);
        if (!blocked.empty()) {
          plan_.items[key].warnings.push_back(blocked);
        } else {
          choose(key, {MergeChoice::KeepA, MergeChoice::TakeB, MergeChoice::KeepBoth},
                 MergeChoice::KeepA);
        }
      }
      if (!sameSettings) {
        const std::uint32_t settings =
            add(MergeSection::Settings, MergeStatus::Different, plan_.items[key].subject);
        plan_.items[settings].a = plan_.items[key].a;
        plan_.items[settings].b = plan_.items[key].b;
        plan_.items[settings].parent = key;
        plan_.items[settings].detail =
            settingsDetail(shownSettings(pa_, A), shownSettings(pb_, B));
        plan_.data[settings].placeA = p;
        plan_.data[settings].placeB = q;
        choose(settings, {MergeChoice::KeepA, MergeChoice::TakeB}, MergeChoice::KeepA);
      }
      solutionsItem(key, p, q, same);
      gameItem(key, p, q);
      pausedItem(key, p, q, same);
    }
    for (unsigned int q = 0; q < nb; q++) {
      if (!problems_.freeB(q)) {
        continue;
      }
      const Problem& B = pb_.getProblem(q);
      const std::uint32_t key = add(MergeSection::Problems, MergeStatus::OnlyB,
                                    problemSubject(pb_, q));
      plan_.items[key].b = b_.problemIds()[q];
      plan_.items[key].detail = problemSize(B);
      plan_.data[key].placeB = q;
      plan_.data[key].nameB = B.getName();
      plan_.data[key].countB = B.getNumberOfSavedSolutions();
      std::vector<std::uint32_t> needs;
      const std::string blocked = problemNeeds(q, needs);
      plan_.items[key].needs = std::move(needs);
      chooseOnlyB(key, blocked);
      // (its game comes with it)
      plan_.data[key].bringsGame = gamesB_.contains(b_.problemIds()[q]);
      if (plan_.items[key].choices.empty()) {
        continue;
      }
      // a board left out unless chosen keeps the problems on it out
      for (const unsigned int j : shapesNamed(B)) {
        if (j < shapeHeldBackB_.size() && shapeHeldBackB_[j]) {
          plan_.items[key].choice = MergeChoice::Skip;
          plan_.items[key].warnings.push_back(
              "needs " + shapeSubject(pb_, j) + ", which is left out unless chosen (see there): "
              "left out with it.");
          break;
        }
      }
      if (searchInCache() && B.getSolveState() == ProblemState::Solving) {
        const bool uidHere = B.getUid() != 0 && uidOfA(B.getUid());
        plan_.items[key].warnings.push_back(
            uidHere ? "Its solve is paused there, and another problem here goes by part of the "
                      "name its saved search is under: it is added as a problem of its own, which "
                      "no saved search is named for, with its solutions, as not solved."
                    : "Its solve is paused there: added, it is paused here too. " + searchWhere() +
                          " " + carriedAsNamedHere());
      }
    }
    // a color only B has comes with its rules on the problems both have
    for (unsigned int j = 0; j < pb_.colorNumber(); j++) {
      if (!colors_.freeB(j) || !colorFits_[j]) {
        continue;
      }
      std::uint64_t ruled = 0;
      for (unsigned int q = 0; q < nb; q++) {
        if (problems_.freeB(q)) {
          continue;
        }
        // (every problem allows a new color on itself: that rule alone is
        // what adding the color gives)
        const std::set<std::uint32_t>& rules = pb_.getProblem(q).getColorConstraints();
        const bool more = std::ranges::any_of(rules, [&](std::uint32_t rule) {
          return (rule >> 16 == j) != ((rule & 0xFFFFU) == j);
        });
        ruled += more || !rules.contains((j << 16) | j) ? 1 : 0;
      }
      if (ruled != 0) {
        plan_.items[colorItemB_[j]].detail +=
            "; with its color rules in " + counted(ruled, "problem") + " both have";
      }
    }
    // the problems of A that stand on each rod set of A
    for (unsigned int p = 0; p < na; p++) {
      const Problem& A = pa_.getProblem(p);
      if (A.rodSetValid(pa_) && A.getRodSetId() < rodSetItemA_.size()) {
        plan_.data[rodSetItemA_[A.getRodSetId()]].usedBy.push_back(itemA[p]);
      }
    }
    slidingUnmarks(itemA);
    // the problems of A that name each shape of A
    for (unsigned int p = 0; p < na; p++) {
      for (const unsigned int i : shapesNamed(pa_.getProblem(p))) {
        if (i < shapeItemA_.size()) {
          plan_.data[shapeItemA_[i]].usedBy.push_back(itemA[p]);
        }
      }
    }
  }

  void notesItem() {
    const std::string& ta = pa_.getComment();
    const std::string& tb = pb_.getComment();
    const bool same = ta == tb && pa_.getCommentPopup() == pb_.getCommentPopup();
    if (ta.empty() && tb.empty() && same) {
      return;
    }
    const std::uint32_t key =
        add(MergeSection::Notes,
            same ? MergeStatus::Equal : tb.empty() && !ta.empty() ? MergeStatus::OnlyA
                   : ta.empty() && !tb.empty() ? MergeStatus::OnlyB : MergeStatus::Different,
            "Notes");
    MergeItem& item = plan_.items[key];
    switch (item.status) {
      case MergeStatus::Equal:
        item.detail = "the same";
        break;
      case MergeStatus::OnlyA:
        item.detail = "none there";
        break;
      case MergeStatus::OnlyB:
        item.detail = "none here";
        choose(key, {MergeChoice::Add, MergeChoice::Skip}, MergeChoice::Add);
        break;
      case MergeStatus::Different:
        item.detail = ta == tb ? (pa_.getCommentPopup() ? "shown at opening here, not there"
                                                        : "shown at opening there, not here")
                               : "the texts differ";
        choose(key,
               ta == tb ? std::vector<MergeChoice>{MergeChoice::KeepA, MergeChoice::TakeB}
                        : std::vector<MergeChoice>{MergeChoice::KeepA, MergeChoice::TakeB,
                                                   MergeChoice::Join},
               MergeChoice::KeepA);
        break;
    }
  }

  // What B's file holds beside its parts (the XML this version does not
  // read): told, never merged.
  const Document& a_;
  const Document& b_;
  const Puzzle& pa_;
  const Puzzle& pb_;
  MergePlan plan_;

  std::map<unsigned int, unsigned int> pictures_;  // B's picture ids to A's
  Pairing colors_;
  Pairing shapes_;
  Pairing rodSets_;
  Pairing problems_;
  std::vector<bool> colorFits_;  // by B's place: a color only B has that A has room for
  std::vector<MergeKey> keysA_;
  std::vector<MergeKey> keysB_;
  std::vector<ShapeAttrs> attrsA_;
  std::vector<ShapeAttrs> attrsB_;
  // whether each part's uid names it by itself (ownUids)
  std::vector<bool> ownShapeA_;
  std::vector<bool> ownShapeB_;
  std::vector<bool> ownProblemA_;
  std::vector<bool> ownProblemB_;
  std::vector<std::pair<unsigned int, unsigned int>> problemsByUid_;
  DefinitionNames namesA_;
  DefinitionNames namesB_;
  std::vector<std::string> textsA_;
  std::vector<std::string> textsB_;
  std::map<Id, PlayGame> gamesA_;
  std::map<Id, PlayGame> gamesB_;

  std::vector<std::uint32_t> colorItemA_;
  std::vector<std::uint32_t> colorItemB_;
  std::map<unsigned int, std::uint32_t> pictureItemB_;  // the pictures only B has
  std::vector<std::uint32_t> shapeItemA_;
  std::vector<std::uint32_t> shapeItemB_;
  std::vector<std::string> shapeBlockedB_;  // why B's shape cannot be taken; empty when it can
  // sliding (slidingRoom): why B's shape cannot be added; the last place it
  // could come to stand at; a board left out unless chosen; A's paused
  // problems with starts or goals
  std::vector<std::string> shapeNoRoomB_;
  std::vector<unsigned int> lastPlaceB_;
  std::vector<bool> shapeHeldBackB_;
  std::vector<unsigned int> pausedMarkedA_;
  std::vector<std::uint32_t> rodSetItemA_;
  std::vector<std::uint32_t> rodSetItemB_;
};

// ---- the preview ------------------------------------------------------------------------

// A name of B's that A uses, made one of its own: "Board 1 (Bob)", then
// "Board 1 (Bob 2)".
std::string freeName(const std::string& name, const std::string& stem,
                     const std::set<std::string>& used) {
  for (unsigned int n = 1;; n++) {
    std::string candidate = name;
    candidate += " (";
    candidate += stem;
    if (n > 1) {
      candidate += ' ';
      candidate += std::to_string(n);
    }
    candidate += ')';
    if (!used.contains(candidate)) {
      return candidate;
    }
  }
}

// "3 shapes, 2 problems, 41 solutions"
std::string countsText(const MergePreview::Counts& c) {
  std::vector<std::string> parts;
  const auto count = [&](std::uint64_t n, std::string_view one, std::string_view many = {}) {
    if (n != 0) {
      parts.push_back(counted(n, one, many));
    }
  };
  count(c.shapes, "shape");
  count(c.colors, "color");
  count(c.pictures, "picture");
  count(c.rodSets, "rod set");
  count(c.problems, "problem");
  count(c.solutions, "solution");
  if (c.takeAparts != 0) {
    parts.push_back(c.takeAparts == 1
                        ? "the take-apart of 1 solution"
                        : "the take-aparts of " + counted(c.takeAparts, "solution"));
  }
  count(c.games, "game");
  if (c.settings != 0) {
    parts.push_back("the Solver settings of " + counted(c.settings, "problem"));
  }
  if (c.notes != 0) {
    parts.emplace_back("the notes");
  }
  return commas(parts);
}

}  // namespace

Result<MergePlan> mergePlan(const Document& a, const Document& b, std::string_view otherName,
                            const std::vector<Document::PlayState>* pageGames) {
  if (a.solving()) {
    return fail(Errc::InvalidState, "a problem is being solved: pause it first");
  }
  if (b.solving()) {
    return fail(Errc::InvalidState,
                "a problem of " + std::string(otherName) + " is being solved: pause it first");
  }
  Result<MergePlan> plan = Planner(a, b, otherName, pageGames).run();
  if (plan && !plan->refusal) {
    planUnrecognized(*plan, a.puzzle(), b.puzzle());
  }
  return plan;
}

Result<MergePreview> mergePreview(const MergePlan& plan, const MergeChoices& choices) {
  if (plan.refusal) {
    return fail(Errc::InvalidState, *plan.refusal);
  }
  SL_ASSERT(plan.data.size() == plan.items.size());
  const std::vector<MergeItem>& items = plan.items;
  std::vector<MergeChoice> eff;
  eff.reserve(items.size());
  for (const MergeItem& item : items) {
    eff.push_back(item.choice);
  }
  for (const auto& [key, choice] : choices.byItem) {
    if (key >= items.size()) {
      return fail(Errc::InvalidArgument, "the list has no item " + std::to_string(key));
    }
    if (!allows(items[key], choice)) {
      return fail(Errc::InvalidArgument,
                  items[key].subject + " (item " + std::to_string(key) + ") cannot be " +
                      std::string(toString(choice)));
    }
    eff[key] = choice;
  }

  MergePreview out;
  const std::string& other = plan.otherName;

  // ---- the needs: what a taken item cannot do without is taken with it ----
  std::map<std::uint32_t, std::uint32_t> pulledBy;
  for (bool changed = true; changed;) {
    changed = false;
    for (const MergeItem& item : items) {
      if (!takesB(eff[item.key])) {
        continue;
      }
      for (const std::uint32_t n : item.needs) {
        const MergeItem& need = items[n];
        if (need.section == MergeSection::Pictures) {
          continue;  // a picture has no choice: settled below
        }
        if (need.status == MergeStatus::OnlyB && eff[n] == MergeChoice::Skip &&
            allows(need, MergeChoice::Add)) {
          eff[n] = MergeChoice::Add;
        } else if (need.status == MergeStatus::Different && eff[n] == MergeChoice::KeepA &&
                   allows(need, MergeChoice::KeepBoth)) {
          // A's stays: B's is added beside it for the item that needs it
          eff[n] = MergeChoice::KeepBoth;
        } else {
          continue;
        }
        pulledBy.emplace(n, item.key);
        changed = true;
      }
    }
  }
  // a picture only B has comes with the shapes taken that show it
  std::set<std::uint32_t> picturesNeeded;
  for (const MergeItem& item : items) {
    if (takesB(eff[item.key])) {
      for (const std::uint32_t n : item.needs) {
        if (items[n].section == MergeSection::Pictures) {
          picturesNeeded.insert(n);
        }
      }
    }
  }
  for (const MergeItem& item : items) {
    if (item.section == MergeSection::Pictures && item.status == MergeStatus::OnlyB) {
      eff[item.key] = picturesNeeded.contains(item.key) ? MergeChoice::Add : MergeChoice::Skip;
    }
  }
  for (const auto& [n, by] : pulledBy) {
    out.pulledIn.push_back(n);
  }

  // ---- the names of what is added ----
  const std::string stem = stemOf(other);
  const auto namesOf = [](const std::vector<std::string>& names) {
    std::set<std::string> used;
    for (const std::string& name : names) {
      if (!name.empty()) {
        used.insert(name);
      }
    }
    return used;
  };
  std::set<std::string> shapeNames = namesOf(plan.shapeNamesA);
  std::set<std::string> problemNames = namesOf(plan.problemNamesA);
  std::set<std::string> rodSetNames = namesOf(plan.rodSetNamesA);
  for (const MergeItem& item : items) {
    const MergeChoice choice = eff[item.key];
    const bool added = (item.status == MergeStatus::OnlyB && choice == MergeChoice::Add) ||
                       choice == MergeChoice::KeepBoth;
    std::set<std::string>* used = item.section == MergeSection::Shapes     ? &shapeNames
                                  : item.section == MergeSection::Problems ? &problemNames
                                  : item.section == MergeSection::RodSets  ? &rodSetNames
                                                                           : nullptr;
    if (!added || used == nullptr) {
      continue;
    }
    const std::string& name = plan.data[item.key].nameB;
    const auto pulled = pulledBy.find(item.key);
    const bool beside = choice == MergeChoice::KeepBoth && pulled != pulledBy.end();
    // (the subject of an item both have is A's: B's part goes by its kind
    // and B's name)
    const std::string kind = item.subject.substr(0, item.subject.find(' '));
    const std::string theirs =
        item.status == MergeStatus::OnlyB || name.empty()
            ? item.subject
            : item.section == MergeSection::RodSets ? subjectOf("Rod set", name, "")
                                                    : subjectOf(kind, name, "");
    std::string line;
    if (beside) {
      line += items[pulled->second].subject;
      line += " needs ";
      line += other;
      line += "\xE2\x80\x99s ";  // ’s
      line += theirs;
      line += ": it is added";
    } else {
      line += theirs;
      line += " of ";
      line += other;
      line += " is added";
    }
    if (!name.empty() && used->contains(name)) {
      const std::string fresh = freeName(name, stem, *used);
      used->insert(fresh);
      out.names[item.key] = fresh;
      out.renames.push_back(line + " as " + inQuotes(fresh));
    } else {
      if (!name.empty()) {
        used->insert(name);
      }
      if (beside) {
        out.renames.push_back(line + " beside this puzzle\xE2\x80\x99s");
      }
    }
  }

  // ---- what is added, what is replaced, what is left ----
  for (const MergeItem& item : items) {
    const MergeChoice choice = eff[item.key];
    const MergeItemData& data = plan.data[item.key];
    const bool added = (item.status == MergeStatus::OnlyB && choice == MergeChoice::Add) ||
                       choice == MergeChoice::KeepBoth;
    const bool replaced = choice == MergeChoice::TakeB;
    if (item.status == MergeStatus::Different && !item.choices.empty() &&
        choice == MergeChoice::KeepA) {
      out.differencesLeft++;
    }
    switch (item.section) {
      case MergeSection::Shapes:
        out.added.shapes += added ? 1 : 0;
        if (replaced) {
          out.replaced.shapes++;
          out.replaces.push_back(item.subject + " is replaced by " + other + "\xE2\x80\x99s");
          for (const std::uint32_t user : data.usedBy) {
            // (a problem replaced itself says so on its own line)
            if (!data.contentDiffers || eff[user] == MergeChoice::TakeB) {
              continue;
            }
            const std::uint64_t saved = plan.data[user].countA;
            out.replaces.push_back(
                items[user].subject + " uses " + item.subject + ": " +
                (saved != 0 ? "its " + counted(saved, "solution") +
                                  (saved == 1 ? " stays" : " stay") +
                                  ", its counts go (as after any edit of the shape)"
                            : std::string("it follows the shape as replaced")) +
                // a sliding board: the starts and goals are placed on its cells
                (data.refits ? "; its starts and goals stay where they still fit the board, and "
                               "go where they do not"
                             : ""));
          }
          // a sliding piece: its starts and goals are whole pieces as drawn
          for (const std::uint32_t user : data.unmarks) {
            if (eff[user] != MergeChoice::TakeB) {
              out.replaces.push_back(items[user].subject + ": its starts and goals of " +
                                     item.subject + " go (they are not the piece as " + other +
                                     " has it)");
            }
          }
        }
        break;
      case MergeSection::Colors:
        out.added.colors += added ? 1 : 0;
        if (replaced) {
          out.replaced.colors++;
          out.replaces.push_back(item.subject + " becomes " + data.nameB + " (it is " + data.nameA +
                                 " here)");
        }
        break;
      case MergeSection::Pictures:
        out.added.pictures += added ? 1 : 0;
        break;
      case MergeSection::RodSets:
        out.added.rodSets += added ? 1 : 0;
        if (replaced) {
          out.replaced.rodSets++;
          out.replaces.push_back(item.subject + " is replaced by " + other + "\xE2\x80\x99s");
          for (const std::uint32_t user : data.usedBy) {
            // (a problem replaced itself says so on its own line)
            if (!data.contentDiffers || eff[user] == MergeChoice::TakeB) {
              continue;
            }
            const std::uint64_t saved = plan.data[user].countA;
            out.replaces.push_back(
                items[user].subject + " stands on " + item.subject + ": " +
                (saved != 0 ? "its " + counted(saved, "solution") +
                                  (saved == 1 ? " stays" : " stay") +
                                  ", its counts go (as after any change of the rules)"
                            : std::string("it follows the rules as replaced")));
          }
        }
        break;
      case MergeSection::Problems:
        if (added) {
          out.added.problems++;
          out.added.solutions += data.countB;
          out.added.games += data.bringsGame ? 1 : 0;
        }
        if (replaced) {
          out.replaced.problems++;
          std::string line = item.subject + " is replaced by " + other + "\xE2\x80\x99s";
          if (data.contentDiffers) {
            out.replaced.solutions += data.countA;
            out.added.solutions += data.countB;
            if (data.countA != 0) {
              line += ": its " + counted(data.countA, "solution") +
                      " here, found for the problem as it is here, " +
                      (data.countA == 1 ? "goes" : "go");
              if (data.countB != 0) {
                line += "; " + other + "\xE2\x80\x99s " + number(data.countB) + " come with it";
              }
            }
          }
          out.replaces.push_back(std::move(line));
        }
        break;
      case MergeSection::Solutions: {
        if (data.contentDiffers || !item.solutions) {
          break;  // they follow their problem
        }
        // (a solution both have comes in the copy with more of its take-apart)
        if (choice == MergeChoice::Union || (item.status == MergeStatus::OnlyB && added)) {
          out.added.solutions += item.solutions->onlyB;
          out.added.takeAparts += item.solutions->fullerB;
        } else if (replaced) {
          out.added.solutions += item.solutions->onlyB;
          out.added.takeAparts += item.solutions->fullerB;
          out.replaced.solutions += item.solutions->onlyA;
          out.replaces.push_back(item.subject + ": its " + counted(data.countA, "solution") +
                                 " here " + (data.countA == 1 ? "is" : "are") + " replaced by " +
                                 other + "\xE2\x80\x99s " + number(data.countB));
        }
        break;
      }
      case MergeSection::Games:
        out.added.games += added ? 1 : 0;
        if (replaced) {
          out.replaced.games++;
          out.replaces.push_back(item.subject + ": the game here (" + data.nameA +
                                 ") is replaced by " + other + "\xE2\x80\x99s (" + data.nameB +
                                 ")");
        }
        break;
      case MergeSection::Settings:
        if (replaced) {
          out.replaced.settings++;
          out.replaces.push_back(item.subject + ": the Solver settings here are replaced by " +
                                 other + "\xE2\x80\x99s");
        }
        break;
      case MergeSection::PausedSolves:
        if (replaced) {
          out.replaces.push_back(item.subject + ": the paused solve here is replaced by " + other +
                                 "\xE2\x80\x99s");
          // its solutions come with the position, in place of those here
          for (const MergeItem& sibling : items) {
            if (sibling.section == MergeSection::Solutions && sibling.parent == item.parent &&
                sibling.solutions) {
              out.added.solutions += sibling.solutions->onlyB;
              out.added.takeAparts += sibling.solutions->fullerB;
              out.replaced.solutions += sibling.solutions->onlyA;
            }
          }
        }
        break;
      case MergeSection::Notes:
        if (added || choice == MergeChoice::Join) {
          out.added.notes++;
        }
        if (replaced) {
          out.replaced.notes++;
          out.replaces.push_back("The notes are replaced by " + other + "\xE2\x80\x99s");
        }
        break;
      case MergeSection::Other:
        break;
    }
    out.resolved[item.key] = choice;
  }

  // ---- the unrecognized data ----
  out.dropsUnrecognizedA = !choices.keepUnrecognizedA && plan.unrecognizedA.pieces != 0;
  if (choices.keepUnrecognizedB) {
    // (with A's left out, B's all comes, A's same pieces among it)
    out.bringsUnrecognizedB =
        std::ranges::any_of(plan.unrecognizedB.fresh, [&](const std::optional<std::uint32_t>& by) {
          if (!by) {
            return true;
          }
          const MergeChoice c = out.resolved.at(*by);
          return c == MergeChoice::Add || c == MergeChoice::TakeB || c == MergeChoice::KeepBoth ||
                 c == MergeChoice::Union;
        }) ||
        (out.dropsUnrecognizedA && plan.unrecognizedB.pieces != 0);
  }

  // ---- the summary ----
  const std::string adds = countsText(out.added);
  const std::string replaces = countsText(out.replaced);
  const bool replacesMore = !out.replaces.empty();
  std::vector<std::string> parts;
  if (!adds.empty()) {
    parts.push_back("adds " + adds);
  }
  if (!replaces.empty()) {
    parts.push_back("replaces " + replaces);
  } else if (replacesMore) {
    parts.emplace_back("replaces a paused solve");
  }
  if (out.bringsUnrecognizedB) {
    parts.push_back("keeps the unrecognized data of " + other);
  }
  if (out.dropsUnrecognizedA) {
    parts.emplace_back("leaves out the unrecognized data of this puzzle");
  }
  const bool unrecognized = out.bringsUnrecognizedB || out.dropsUnrecognizedA;
  if (out.differencesLeft != 0) {
    parts.push_back("leaves " + counted(out.differencesLeft, "difference") +
                    (out.differencesLeft == 1 ? " as it is" : " as they are"));
  }
  if (adds.empty() && replaces.empty() && !replacesMore && !unrecognized) {
    out.summary = out.differencesLeft == 0
                      ? "Nothing to merge: " + other + " holds nothing this puzzle lacks."
                      : "Changes nothing; " + parts.back() + ".";
  } else {
    out.summary = semicolons(parts) + ".";
    out.summary[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(out.summary[0])));
  }
  return out;
}

std::string_view toString(MergeSection section) {
  switch (section) {
    case MergeSection::Shapes:
      return "shapes";
    case MergeSection::Colors:
      return "colors";
    case MergeSection::Pictures:
      return "pictures";
    case MergeSection::Problems:
      return "problems";
    case MergeSection::Solutions:
      return "solutions";
    case MergeSection::Games:
      return "games";
    case MergeSection::Notes:
      return "notes";
    case MergeSection::Settings:
      return "settings";
    case MergeSection::PausedSolves:
      return "pausedSolves";
    case MergeSection::RodSets:
      return "rodSets";
    case MergeSection::Other:
      break;
  }
  return "other";
}

std::string_view toString(MergeStatus status) {
  switch (status) {
    case MergeStatus::OnlyA:
      return "onlyA";
    case MergeStatus::OnlyB:
      return "onlyB";
    case MergeStatus::Equal:
      return "equal";
    case MergeStatus::Different:
      break;
  }
  return "different";
}

std::string_view toString(MergeChoice choice) {
  switch (choice) {
    case MergeChoice::KeepA:
      return "keepA";
    case MergeChoice::TakeB:
      return "takeB";
    case MergeChoice::KeepBoth:
      return "keepBoth";
    case MergeChoice::Union:
      return "union";
    case MergeChoice::Join:
      return "join";
    case MergeChoice::Add:
      return "add";
    case MergeChoice::Skip:
      break;
  }
  return "skip";
}

}  // namespace sl::app
