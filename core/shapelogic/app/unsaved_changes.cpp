// SPDX-License-Identifier: GPL-3.0-or-later
// What changed since the document was saved or opened (unsaved_changes.h):
// the digests of a puzzle's parts, and the comparison of two states that
// makes the list's entries and their words.
#include "shapelogic/app/unsaved_changes.h"

#include "shapelogic/app/list_words.h"
#include "shapelogic/base/assert.h"
#include "shapelogic/base/system.h"
#include "shapelogic/grid/shape_image.h"
#include "shapelogic/grid/tray_border.h"
#include "shapelogic/grid/voxel.h"
#include "shapelogic/io/puzzle_file.h"
#include "shapelogic/model/disassembly.h"
#include "shapelogic/model/puzzle_image.h"
#include "shapelogic/model/slide_marks.h"
#include "shapelogic/model/sliding.h"
#include "shapelogic/model/solution.h"
#include "shapelogic/model/stacking.h"
#include "shapelogic/model/stacking_types.h"
#include "shapelogic/model/tilt_result.h"
#include "shapelogic/model/tilted_tray.h"
#include "shapelogic/solve/panex_search.h"
#include "shapelogic/solve/sliding_search.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <limits>
#include <map>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace sl::app {

bool isNewSolution(const ResultsBase* was, std::uint64_t id) {
  return was == nullptr || id > was->mark || std::ranges::binary_search(was->added, id);
}

namespace {

// ---- hashing ------------------------------------------------------------------------

// A 64-bit hash of whole words: the cells of a 2^24-cell shape are hashed
// each time the list is asked for, which a hash of single bytes (FNV-1a)
// takes tens of milliseconds for. Never a name. Saved in the base a rescue
// copy carries (changeBaseText), to be compared by the same build of this
// code: a digest made another way is another kChangeBaseVersion; and, of a
// shape's and a problem's saved states, in the files (historyDigest), so
// this hash does not change.
class Hasher {
 public:
  void u64(std::uint64_t v) {
    h_ = (h_ ^ v) * 0x9E3779B97F4A7C15ULL;
    h_ ^= h_ >> 32;
  }
  void flag(bool v) { u64(v ? 1 : 0); }
  void i64(std::int64_t v) { u64(static_cast<std::uint64_t>(v)); }
  /// The bytes, eight to a word, and their count (so that two texts one
  /// after the other never read as one).
  void text(std::string_view s) {
    std::size_t at = 0;
    for (; at + 8 <= s.size(); at += 8) {
      std::uint64_t w = 0;
      std::memcpy(&w, s.data() + at, 8);
      u64(w);
    }
    if (at < s.size()) {
      std::uint64_t w = 0;
      std::memcpy(&w, s.data() + at, s.size() - at);
      u64(w);
    }
    u64(s.size());
  }
  [[nodiscard]] std::uint64_t value() const {
    std::uint64_t h = h_;
    h ^= h >> 29;
    h *= 0xBF58476D1CE4E5B9ULL;
    h ^= h >> 32;
    return h;
  }

 private:
  std::uint64_t h_ = 0x243F6A8885A308D3ULL;
};

std::uint64_t hashOf(std::string_view text) {
  Hasher h;
  h.text(text);
  return h.value();
}

// A shape's size and cells, as the file writes them: a cell's state and,
// unless it is empty, its color. An empty cell is written "_" whatever its
// other bits hold, so they are masked out here.
std::uint64_t cellsHash(const Voxel& v) {
  static_assert(sizeof(VoxelType) == 1, "the cells are hashed a byte each");
  Hasher h;
  h.u64(v.getX());
  h.u64(v.getY());
  h.u64(v.getZ());
  const std::span<const VoxelType> cells = v.cells();
  const auto* bytes = reinterpret_cast<const unsigned char*>(cells.data());  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast): the cells' bytes, read as bytes
  const std::size_t n = cells.size();
  // a byte's two low bits are the state: 0x01 where it is not empty, then
  // 0xFF there (no byte carries into the next: each is 0 or 1 times 255)
  const auto masked = [](std::uint64_t w) {
    const std::uint64_t filled = (w | (w >> 1)) & 0x0101010101010101ULL;
    return w & (filled * 0xFF);
  };
  std::size_t at = 0;
  for (; at + 8 <= n; at += 8) {
    std::uint64_t w = 0;
    std::memcpy(&w, bytes + at, 8);
    h.u64(masked(w));
  }
  if (at < n) {
    std::uint64_t w = 0;
    std::memcpy(&w, bytes + at, n - at);
    h.u64(masked(w));
  }
  return h.value();
}

// ---- words --------------------------------------------------------------------------

// (how a part is named and a count is told: list_words.h, shared with the
// list of what differs between two puzzles)
using words::byteSize;
using words::counted;
using words::inQuotes;
using words::isBoard;
using words::joined;
using words::number;
using words::shapeLabel;
using words::subjectOf;
constexpr std::string_view kEllipsis = "\xE2\x80\xA6";    // …
// the button of the Unsaved changes question that throws the changes away
constexpr std::string_view kDontSave = "Don\xE2\x80\x99t Save";  // Don’t Save

// "45 s", "3 min", "2 h 5 min"
std::string duration(std::uint64_t ms) {
  const std::uint64_t s = ms / 1000;
  if (s < 1) {
    return "under a second";
  }
  if (s < 60) {
    return std::to_string(s) + " s";
  }
  if (s < 3600) {
    return std::to_string(s / 60) + " min";
  }
  const std::uint64_t min = (s % 3600) / 60;
  return number(s / 3600) + " h" + (min != 0 ? " " + std::to_string(min) + " min" : "");
}

// "412 GB", "1.2 TB": what a search takes on the disk, in the units the
// cache manager tells sizes in (decimal; a digit after the point below 10).
std::string diskSize(std::uint64_t bytes) {
  if (bytes < 1000) {
    return counted(bytes, "byte");
  }
  static constexpr std::array<const char*, 4> units{"KB", "MB", "GB", "TB"};
  double v = static_cast<double>(bytes) / 1000.0;
  std::size_t unit = 0;
  // (what would round to 1000 is told as the next unit's 1.0)
  while (v >= 999.5 && unit + 1 < units.size()) {
    v /= 1000.0;
    unit++;
  }
  std::array<char, 40> buf{};
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): a number with at most one decimal
  std::snprintf(buf.data(), buf.size(), v < 9.95 ? "%.1f %s" : "%.0f %s", v, units.at(unit));
  return buf.data();
}

// "#c80000"
std::string colorText(std::uint32_t rgb) {
  std::array<char, 8> buf{};
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): six hex digits
  std::snprintf(buf.data(), buf.size(), "#%06x", rgb & 0xFFFFFFU);
  return buf.data();
}

// At most `most` bytes, cut between characters, with "…" where cut.
std::string capped(std::string text, std::size_t most) {
  if (text.size() <= most) {
    return text;
  }
  std::size_t cut = most - kEllipsis.size();
  // not inside a character (a UTF-8 continuation byte is 10xxxxxx)
  while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0U) == 0x80U) {
    cut--;
  }
  text.resize(cut);
  text += kEllipsis;
  return text;
}

// ---- the digests --------------------------------------------------------------------

std::uint64_t imagesHash(const ShapeImages& stack) {
  Hasher h;
  h.u64(stack.size());
  for (const ShapeImage& im : stack) {
    h.i64(im.id);
    h.u64(static_cast<std::uint64_t>(im.fit));
    for (const int v : im.src) {
      h.i64(v);
    }
    for (const int v : im.box) {
      h.i64(v);
    }
    h.u64(im.turn);
  }
  return h.value();
}

ShapeBase shapeBaseOf(const Puzzle& puzzle, unsigned int index) {
  const Voxel& v = puzzle.getShape(index);
  const bool board = isBoard(puzzle, index);
  ShapeBase s;
  s.name = sliding::isSliding(puzzle) && board ? sliding::startGoalUserName(&v) : v.getName();
  s.subject = subjectOf(board ? "Board" : "Shape", s.name, shapeLabel(puzzle, index));
  s.attributes = hashOf(io::shapeAttributesText(v));
  s.cells = cellsHash(v);
  s.rawName = hashOf(v.getName());
  s.weight = v.getWeight();
  s.color = v.getShapeColor();
  s.diskSize = v.getDiskSize();
  s.images = imagesHash(v.getImages());
  s.imageCount = static_cast<unsigned int>(v.getImages().size());
  for (const ShapeImage& im : v.getImages()) {
    if (const PuzzleImage* file = puzzle.findImage(im.id); file != nullptr) {
      s.imageBytes += file->bytes->size();
    }
  }
  const TrayBorder& b = v.getBorder();
  Hasher border;
  border.flag(b.enabled);
  border.u64(static_cast<std::uint64_t>(b.corners));
  border.u64(static_cast<std::uint64_t>(b.material));
  border.i64(b.color);
  border.u64(b.thickness);
  border.u64(static_cast<std::uint64_t>(b.titlePlace));
  border.text(b.title);
  border.u64(imagesHash(b.images));
  s.border = border.value();
  return s;
}

// what stands at a place, by its name (changeStateOf); a place the names
// do not reach (no shape, no rod set) by its number, apart from every name
void place(Hasher& h, std::span<const Id> names, std::uint64_t at) {
  h.flag(at < names.size());
  h.u64(at < names.size() ? names[at] : at);
}

std::uint64_t stacksHash(const stacking::StackMap& map, std::span<const Id> shapes) {
  Hasher h;
  h.u64(map.rods.size());
  for (const std::vector<stacking::DiskRef>& rod : map.rods) {
    h.u64(rod.size());
    for (const stacking::DiskRef& disc : rod) {
      place(h, shapes, disc.shapeId);
      h.u64(disc.instance);
    }
  }
  return h.value();
}

std::uint64_t marksHash(const SlideMarks& marks, bool goal, std::span<const Id> shapes) {
  Hasher h;
  h.u64(marks.size(goal));
  for (std::size_t i = 0; i < marks.size(goal); i++) {
    const unsigned int mark = marks.get(i, goal);
    h.flag(mark != 0);
    if (mark != 0) {
      place(h, shapes, mark - 1);
    }
  }
  return h.value();
}


// What a solution is in the digest of a list: its id, the stamp of its
// disassembly, and whether it holds one (a tree, or what separates it).
std::uint64_t solutionSignature(const Solution& sol) {
  const bool tree = sol.getDisassembly() != nullptr;
  const std::uint64_t kind = tree ? 2 : sol.getSeparationInfo() != nullptr ? 1 : 0;
  Hasher one;
  one.u64(sol.getId());
  one.u64(sol.getDisassemblyStamp());
  one.u64(kind);
  return one.value();
}

// The digest of a problem's solutions and the new ones among them, in one
// walk of the list: what a solve's worker waits for while the list is asked
// for, so nothing here reads more of a solution than its id, its stamp and
// whether it holds a disassembly, but the moves of the new ones.
void walkSolutions(const Problem& problem, const ResultsBase* was, unsigned int stepsPerMove,
                   ResultsBase& results, SolutionsSeen& seen) {
  Hasher list;
  list.flag(problem.getSolutionsWithRotations());
  std::uint64_t set = 0;
  const unsigned int n = problem.getNumberOfSavedSolutions();
  results.saved = n;
  bool movesKnown = stepsPerMove != 0;
  for (unsigned int i = 0; i < n; i++) {
    const Solution& sol = problem.getSavedSolution(i);
    const bool tree = sol.getDisassembly() != nullptr;
    const std::uint64_t signature = solutionSignature(sol);
    list.u64(signature);
    set += signature;
    results.apart += tree ? 1 : 0;
    if (!isNewSolution(was, sol.getId())) {
      seen.kept++;
      seen.keptApart += tree ? 1 : 0;
      continue;
    }
    seen.added++;
    if (!movesKnown) {
      continue;
    }
    const Disassembly* d = sol.getDisassemblyInfo();
    if (d == nullptr || seen.added > kMaxChangeMovesRead) {
      // one without its moves, or too many to read: none are told
      movesKnown = false;
      continue;
    }
    const std::uint64_t moves = d->sumMoves() / stepsPerMove;
    if (seen.firstMoves.size() < 3) {
      seen.firstMoves.push_back(moves);
    }
    seen.fewestMoves = seen.added == 1 ? moves : std::min(seen.fewestMoves, moves);
  }
  seen.movesRead = movesKnown && seen.added > 0;
  if (was != nullptr && was->unplaced != 0) {
    // New ones known by their count alone: counted off the others, their
    // take-aparts too, and none of their moves told (which they are is not
    // known).
    const std::uint64_t moved = std::min(was->unplaced, seen.kept);
    seen.kept -= moved;
    seen.added += moved;
    seen.keptApart -= std::min(was->unplacedApart, seen.keptApart);
    seen.movesRead = false;
    seen.firstMoves.clear();
  }
  results.list = list.value();
  results.set = set;
}

// The digest of a problem's solutions that the base's results `was` have
// (isNewSolution false), as walkSolutions makes it of a list holding those
// alone.
std::pair<std::uint64_t, std::uint64_t> keptDigest(const Problem& problem,
                                                   const ResultsBase* was) {
  Hasher list;
  list.flag(problem.getSolutionsWithRotations());
  std::uint64_t set = 0;
  for (unsigned int i = 0; i < problem.getNumberOfSavedSolutions(); i++) {
    const Solution& sol = problem.getSavedSolution(i);
    if (!isNewSolution(was, sol.getId())) {
      const std::uint64_t signature = solutionSignature(sol);
      list.u64(signature);
      set += signature;
    }
  }
  return {list.value(), set};
}

// The hash of a problem's solutions as the file writes them
// (ResultsBase::content), never 0; 0 where they are too many to write for
// it. The bound is looked at first, by a walk that reads no more of a
// solution than how many moves it has.
std::uint64_t solutionsContent(const Puzzle& puzzle, const Problem& problem) {
  const unsigned int n = problem.getNumberOfSavedSolutions();
  if (n > kMaxChangeContentSolutions) {
    return 0;
  }
  std::uint64_t moves = 0;
  for (unsigned int i = 0; i < n; i++) {
    if (const Disassembly* d = problem.getSavedSolution(i).getDisassemblyInfo(); d != nullptr) {
      moves += d->sumMoves();
      if (moves > kMaxChangeContentMoves) {
        return 0;
      }
    }
  }
  return hashOf(io::problemText(puzzle, problem, io::kProblemSolutions)) | 1U;
}

// What names a stacking problem's saved search: its folder's name, the
// same in every work folder (sixteen hex digits: the search's fingerprint
// of the rules, the stacks and the uid). 0 where the search has no place.
std::uint64_t stackingSearchName(const Puzzle& puzzle, const Problem& problem) {
  const std::string folder = panex::searchFolder(puzzle, problem, "-");
  if (folder.empty()) {
    return 0;
  }
  const std::string name = std::filesystem::path(folder).filename().string();
  std::uint64_t value = 0;
  const auto [end, ec] = std::from_chars(name.data(), name.data() + name.size(), value, 16);
  if (ec != std::errc() || end != name.data() + name.size() || value == 0) {
    // (never a name that reads as none)
    value = hashOf(name) | 1U;
  }
  return value;
}

}  // namespace

// (of the problem's definition alone: nothing a run writes is read)
std::uint64_t searchNameOf(const Puzzle& puzzle, const Problem& problem) {
  if (sliding::isSliding(puzzle)) {
    return sliding::savedSearchesKey(puzzle, problem);
  }
  if (stacking::isStacking(puzzle)) {
    return stackingSearchName(puzzle, problem);
  }
  return 0;
}

namespace {

// What a problem's saved searches go by (SearchBase).
SearchBase searchBaseOf(const Puzzle& puzzle, const Problem& problem) {
  SearchBase s;
  s.paused = problem.getSolveState() == ProblemState::Solving;
  s.uid = problem.getUid();
  s.name = searchNameOf(puzzle, problem);
  if (sliding::isSliding(puzzle)) {
    s.grid = problem.getSlideGrid();
    if (s.paused) {
      s.waiting = problem.getPending().size();
      // (by place: an assembly names its pieces by their order alone)
      s.starts = hashOf(io::problemText(puzzle, problem, io::kProblemPending));
    }
  }
  s.named = s.name != 0 && (s.uid != 0 || s.paused);
  return s;
}

}  // namespace

ProblemNow problemNow(const Puzzle& puzzle, const Problem& problem, unsigned int index,
                      const ChangeIds& names, const ResultsBase* was, bool forBase,
                      bool withUid) {
  const io::PlaceNames placeNames{names.shapes, names.colors, names.rodSets};
  ProblemNow now;
  ProblemBase& d = now.digest;
  d.name = problem.getName();
  d.subject = subjectOf("Problem", d.name, "P" + std::to_string(index + 1));
  d.definition = hashOf(io::problemText(
      puzzle, problem, io::kProblemDefinition | (withUid ? io::kProblemUid : 0U), &placeNames));
  d.layout = hashOf(io::problemText(puzzle, problem, io::kProblemLayout, &placeNames));
  d.solverOptions =
      hashOf(io::problemText(puzzle, problem, io::kProblemSolverOptions, &placeNames));

  Hasher pieces;
  Hasher groups;
  for (const Part& part : problem.getParts()) {
    place(pieces, names.shapes, part.shapeId);
    pieces.u64(part.min);
    pieces.u64(part.max);
    for (const PartGroup& g : part.groups) {
      // (group 0 is a piece of its own: the file writes none for it)
      if (g.group != 0) {
        place(groups, names.shapes, part.shapeId);
        groups.u64(g.group);
        groups.u64(g.count);
      }
    }
  }
  d.pieces = pieces.value();
  d.groups = groups.value();
  Hasher result;
  place(result, names.shapes, problem.resultValid() ? problem.getResultId() : kNoShape);
  place(result, names.shapes, problem.goalValid() ? problem.getGoalId() : kNoShape);
  d.result = result.value();
  Hasher rules;
  for (const std::uint32_t pair : problem.getColorConstraints()) {
    place(rules, names.colors, pair >> 16);
    place(rules, names.colors, pair & 0xFFFFU);
  }
  d.colorRules = rules.value();
  Hasher start;
  start.u64(marksHash(problem.slideMarks(), false, names.shapes));
  start.u64(stacksHash(problem.startStacks(), names.shapes));
  d.start = start.value();
  Hasher goal;
  goal.u64(marksHash(problem.slideMarks(), true, names.shapes));
  goal.u64(stacksHash(problem.goalStacks(), names.shapes));
  d.goal = goal.value();
  Hasher board;
  place(board, names.rodSets, problem.getRodSetId());
  d.board = board.value();

  ResultsBase& r = d.results;
  r.counts = hashOf(io::problemText(puzzle, problem, io::kProblemCounts, &placeNames));
  Hasher pending;
  if (problem.getSolveState() == ProblemState::Solving) {
    pending.u64(problem.getPending().size());
    for (const PendingAssembly& p : problem.getPending()) {
      pending.flag(p.counted);
      pending.u64(p.assemblyNumber);
      pending.u64(p.solutionNumber);
    }
  }
  r.pending = pending.value();
  if (!problem.otherTilts().empty()) {
    r.otherTilts = hashOf(io::problemText(puzzle, problem, io::kProblemOtherTilts)) | 1U;
    r.tilts = problem.otherTilts().size();
    for (const TiltResult& t : problem.otherTilts()) {
      r.tiltAssemblies += t.assemblies;
    }
  }
  r.mark = problem.lastSolutionId();
  r.state = problem.getSolveState();
  if (r.state != ProblemState::Unsolved) {
    r.assemblies = problem.getNumAssemblies();
    r.solutions = problem.getNumSolutions();
    r.usedMs = problem.getUsedMs();
  }
  r.searched = problem.getSearched();
  r.searchDepth = problem.getSearchDepth();
  // a solution's moves: a sliding one's slides, a stacking one's transfers
  // (three steps each); the take-apart of a brick puzzle is not told
  const unsigned int stepsPerMove =
      sliding::isSliding(puzzle) ? 1 : stacking::isStacking(puzzle) ? stacking::kStepsPerMove : 0;
  walkSolutions(problem, was, stepsPerMove, r, now.seen);
  // The solutions' text: of a base; and of the document where the base has
  // it and as many solutions under other ids (the same ones found again?).
  if (forBase ||
      (was != nullptr && was->content != 0 && was->list != r.list && was->saved == r.saved)) {
    r.content = solutionsContent(puzzle, problem);
  }
  d.search = searchBaseOf(puzzle, problem);
  return now;
}

std::optional<SearchOnDisk> searchOnDisk(const Puzzle& puzzle, const Problem& problem,
                                         const ChangeQuery& query, bool sizes) {
  if (sliding::isSliding(puzzle)) {
    if (query.slideFolder.empty()) {
      return std::nullopt;
    }
    sliding::SlideSaved saved = sliding::savedSummary(puzzle, problem, query.slideFolder, sizes);
    SearchOnDisk out;
    out.found = !saved.folders.empty();
    out.offloaded = saved.offloaded != 0;
    out.folders = std::move(saved.folders);
    out.bytes = saved.bytes;
    out.ends = saved.depth;
    out.bothEnds = saved.bothEnds;
    return out;
  }
  if (stacking::isStacking(puzzle)) {
    if (query.panexFolder.empty()) {
      return std::nullopt;
    }
    SearchOnDisk out;
    // (what Continue carries on: a state the search reads back)
    out.found = !panex::savedSearch(puzzle, problem, query.panexFolder).empty();
    if (out.found) {
      const std::filesystem::path folder = panex::searchFolder(puzzle, problem, query.panexFolder);
      out.folders.push_back(folder.string());
      if (sizes) {
        out.bytes = folderFileBytes(std::span<const std::filesystem::path>(&folder, 1));
      }
    }
    return out;
  }
  return std::nullopt;
}

std::optional<SearchOnDisk> searchOnDiskNamed(const Puzzle& puzzle, std::uint64_t name,
                                              const ChangeQuery& query) {
  if (sliding::isSliding(puzzle)) {
    if (query.slideFolder.empty()) {
      return std::nullopt;
    }
    sliding::SlideSaved saved = sliding::savedSummaryNamed(name, query.slideFolder);
    SearchOnDisk out;
    out.found = !saved.folders.empty();
    out.offloaded = saved.offloaded != 0;
    out.folders = std::move(saved.folders);
    out.bytes = saved.bytes;
    out.ends = saved.depth;
    out.bothEnds = saved.bothEnds;
    return out;
  }
  if (stacking::isStacking(puzzle)) {
    if (query.panexFolder.empty()) {
      return std::nullopt;
    }
    SearchOnDisk out;
    const std::filesystem::path folder = panex::savedFolderNamed(name, query.panexFolder);
    out.found = !folder.empty();
    if (out.found) {
      out.folders.push_back(folder.string());
      out.bytes = folderFileBytes(std::span<const std::filesystem::path>(&folder, 1));
    }
    return out;
  }
  return std::nullopt;
}

namespace {

// Every part's digest but the problems'.
ChangeBase changePartsOf(const Puzzle& puzzle, const ChangeIds& ids) {
  SL_ASSERT(ids.shapes.size() == puzzle.getNumberOfShapes());
  SL_ASSERT(ids.colors.size() == puzzle.colorNumber());
  SL_ASSERT(ids.problems.size() == puzzle.getNumberOfProblems());
  SL_ASSERT(ids.rodSets.size() == puzzle.rodSetCount());
  ChangeBase b;
  b.shapeIds.assign(ids.shapes.begin(), ids.shapes.end());
  b.colorIds.assign(ids.colors.begin(), ids.colors.end());
  b.problemIds.assign(ids.problems.begin(), ids.problems.end());
  b.rodSetIds.assign(ids.rodSets.begin(), ids.rodSets.end());
  for (unsigned int i = 0; i < ids.shapes.size(); i++) {
    b.shapes.emplace(ids.shapes[i], shapeBaseOf(puzzle, i));
  }
  for (unsigned int i = 0; i < ids.colors.size(); i++) {
    const Rgb c = puzzle.getColor(i);
    b.colors.emplace(ids.colors[i],
                     ColorBase{"Color C" + std::to_string(i + 1),
                               static_cast<std::uint32_t>(c.r) << 16 |
                                   static_cast<std::uint32_t>(c.g) << 8 | c.b});
  }
  for (unsigned int i = 0; i < ids.rodSets.size(); i++) {
    const stacking::RodSet& r = puzzle.getRodSet(i);
    b.rodSets.emplace(ids.rodSets[i],
                      RodSetBase{subjectOf("Rod set", r.name, "R" + std::to_string(i + 1)),
                                 hashOf(io::rodSetText(r))});
  }
  // the pictures the file writes: those a shape shows
  Hasher pictures;
  for (const PuzzleImage& im : puzzle.images()) {
    if (puzzle.imageUsed(im.id)) {
      pictures.u64(im.id);
      pictures.text(im.hash);
      pictures.u64(im.bytes->size());
    }
  }
  b.pictures = pictures.value();
  b.notes = hashOf(io::notesText(puzzle));
  if (puzzle.tray()) {
    const tilted::Tray& t = *puzzle.tray();
    b.tray = hashOf(io::trayText(puzzle));
    b.trayWords = std::to_string(t.width) + " by " + std::to_string(t.height) +
                  (t.down == 0 ? std::string(", straight")
                               : ", tilt " + std::to_string(t.down) + "/" + std::to_string(t.over));
  }
  b.rest = hashOf(io::restText(puzzle));
  return b;
}

}  // namespace

namespace {

// What a problem's text calls the parts of one list (changeStateOf): their
// places in the base's list; a part the base does not have, its id with
// the top bit set (no place is as high); without a base, their places.
std::vector<Id> namesOf(std::span<const Id> ids, const std::vector<Id>* base) {
  constexpr Id kNotInBase = Id{1} << 63;
  std::vector<Id> names(ids.size());
  if (base == nullptr) {
    for (std::size_t i = 0; i < ids.size(); i++) {
      names[i] = i;
    }
    return names;
  }
  std::map<Id, std::size_t> at;
  for (std::size_t k = 0; k < base->size(); k++) {
    at.emplace((*base)[k], k);
  }
  for (std::size_t i = 0; i < ids.size(); i++) {
    const auto it = at.find(ids[i]);
    names[i] = it != at.end() ? it->second : (kNotInBase | ids[i]);
  }
  return names;
}

// A part removed and made again the same is the base's part: each id of
// `ids` that the base does not have, whose digest is that of a part the
// base has and the puzzle no longer does (its label with it: so its place
// among its kind, unless it has a name), stands under that part's id from
// here on, in `ids` and in `parts`. The file writes such a part as it wrote
// the one it had: nothing of it came or went. Whether it stands where that
// one stood is the lists' order to tell, and what the problems name they
// name by these ids (namesOf).
template <class Part>
void sameAgain(const std::vector<Id>& baseIds, const std::map<Id, Part>& baseParts,
               std::vector<Id>& ids, std::map<Id, Part>& parts) {
  std::vector<Id> gone;
  for (const Id id : baseIds) {
    if (!parts.contains(id)) {
      gone.push_back(id);
    }
  }
  if (gone.empty()) {
    return;
  }
  for (Id& id : ids) {
    if (baseParts.contains(id)) {
      continue;
    }
    const Part& part = parts.at(id);
    const auto same = std::ranges::find_if(
        gone, [&](Id was) { return baseParts.at(was) == part; });
    if (same == gone.end()) {
      continue;
    }
    auto node = parts.extract(id);
    node.key() = *same;
    parts.insert(std::move(node));
    id = *same;
    gone.erase(same);
  }
}

}  // namespace

ChangeState changeStateOf(const Puzzle& puzzle, const ChangeIds& ids, const ChangeBase* base,
                          const ProblemReader& read) {
  ChangeState state;
  state.base = changePartsOf(puzzle, ids);
  state.stacking = stacking::isStacking(puzzle);
  state.arrangements = sliding::isSliding(puzzle) || state.stacking;
  if (base != nullptr) {
    sameAgain(base->shapeIds, base->shapes, state.base.shapeIds, state.base.shapes);
    sameAgain(base->colorIds, base->colors, state.base.colorIds, state.base.colors);
    sameAgain(base->rodSetIds, base->rodSets, state.base.rodSetIds, state.base.rodSets);
  }
  const std::vector<Id> shapeNames =
      namesOf(state.base.shapeIds, base ? &base->shapeIds : nullptr);
  const std::vector<Id> colorNames =
      namesOf(state.base.colorIds, base ? &base->colorIds : nullptr);
  const std::vector<Id> rodSetNames =
      namesOf(state.base.rodSetIds, base ? &base->rodSetIds : nullptr);
  const ChangeIds names{shapeNames, colorNames, {}, rodSetNames};
  for (unsigned int i = 0; i < ids.problems.size(); i++) {
    const Id id = ids.problems[i];
    const ResultsBase* was = nullptr;
    if (base != nullptr) {
      if (const auto it = base->problems.find(id); it != base->problems.end()) {
        was = &it->second.results;
      }
    }
    ProblemNow now;
    read(i, [&](const Problem& problem) {
      now = problemNow(puzzle, problem, i, names, was, base == nullptr,
                       base != nullptr && base->uidInDefinitions);
    });
    state.base.problems.emplace(id, std::move(now.digest));
    state.seen.emplace(id, std::move(now.seen));
  }
  return state;
}

std::uint64_t historyDigest(const ShapeBase& shape) {
  Hasher h;
  h.u64(shape.attributes);
  h.u64(shape.cells);
  return h.value();
}

std::uint64_t historyDigest(const ProblemBase& problem) {
  Hasher h;
  h.u64(problem.definition);
  h.u64(problem.layout);
  h.u64(problem.solverOptions);
  return h.value();
}

ChangeBase changeBaseOf(const Puzzle& puzzle, const ChangeIds& ids) {
  return changeBaseOf(puzzle, ids,
                      [&puzzle](unsigned int index,
                                const std::function<void(const Problem&)>& visit) {
                        visit(puzzle.getProblem(index));
                      });
}

ChangeBase changeBaseOf(const Puzzle& puzzle, const ChangeIds& ids, const ProblemReader& read) {
  return changeStateOf(puzzle, ids, nullptr, read).base;
}

// ---- the comparison -----------------------------------------------------------------

namespace {

// where an entry stands among those of its severity: the file's order of
// its parts
// (what opening the file dropped or converted comes first; a merge's line
// heads the solutions it brought)
enum class Group : std::uint8_t {
  Opened,
  Merge,
  Tray,
  Colors,
  Shapes,
  Pictures,
  RodSets,
  Problems,
  Notes,
  Order,
  Other
};

// An entry on its way into the list.
struct Row {
  UnsavedChange entry;
  Group group = Group::Other;
  /// Its part's place in its list now; a removed part's after those, by
  /// its place in the base.
  std::size_t at = 0;
  /// "shape", "problem": the kind of part its subject names, for a row of
  /// entries made one; empty for an entry that never joins one.
  std::string_view noun;
  /// What follows the text: " (3 edits)".
  std::string suffix;
};

// The solutions told as merged from one file, and in how many problems:
// what that file's line says.
struct MergeTally {
  std::string from;
  std::uint64_t solutions = 0;
  std::uint64_t problems = 0;
};

struct Rows {
  std::vector<Row> rows;
  /// By file, in the order they were first told.
  std::vector<MergeTally> merged;

  Row& add(ChangeKind kind, ChangeSeverity severity, std::string subject, std::string text,
           Group group, std::size_t at, std::string_view noun = {}) {
    Row row;
    row.entry.kind = kind;
    row.entry.severity = severity;
    row.entry.subject = std::move(subject);
    row.entry.text = std::move(text);
    row.group = group;
    row.at = at;
    row.noun = noun;
    rows.push_back(std::move(row));
    return rows.back();
  }
};

bool has(const std::vector<Id>& ids, Id id) { return std::ranges::find(ids, id) != ids.end(); }

// Of the `fresh` solutions problem `id` has that the base does not, those
// merges brought (ChangeContext::merged), by file: never more than `fresh`
// in all. Tallied in `out` for the files' lines.
std::vector<std::pair<std::string, std::uint64_t>> mergedSolutions(Rows& out,
                                                                   const ChangeContext& context,
                                                                   Id id, std::uint64_t fresh) {
  std::vector<std::pair<std::string, std::uint64_t>> from;
  if (context.merged == nullptr) {
    return from;
  }
  const auto it = context.merged->find(id);
  if (it == context.merged->end()) {
    return from;
  }
  std::uint64_t left = fresh;
  for (const MergedSolutions& m : it->second) {
    const std::uint64_t n = std::min(m.count, left);
    if (n == 0) {
      continue;
    }
    left -= n;
    auto told = std::ranges::find(from, m.from, &std::pair<std::string, std::uint64_t>::first);
    if (told != from.end()) {
      told->second += n;
    } else {
      from.emplace_back(m.from, n);
    }
  }
  for (const auto& [file, n] : from) {
    auto tally = std::ranges::find(out.merged, file, &MergeTally::from);
    if (tally == out.merged.end()) {
      out.merged.push_back(MergeTally{file, 0, 0});
      tally = out.merged.end() - 1;
    }
    tally->solutions += n;
    tally->problems++;
  }
  return from;
}

// Whether the ids both lists have stand in another order.
bool reordered(const std::vector<Id>& base, const std::vector<Id>& now) {
  std::vector<Id> was;
  for (const Id id : base) {
    if (has(now, id)) {
      was.push_back(id);
    }
  }
  std::vector<Id> is;
  for (const Id id : now) {
    if (has(base, id)) {
      is.push_back(id);
    }
  }
  return was != is;
}

std::int32_t editsOf(const ChangeContext& context, Id id) {
  if (context.edits == nullptr) {
    return 0;
  }
  const auto it = context.edits->find(id);
  return it == context.edits->end() ? 0 : std::max(it->second, 0);
}

void withEdits(Row& row, std::int32_t edits) {
  if (edits > 0) {
    row.entry.edits = edits;
    row.suffix = " (" + counted(static_cast<std::uint64_t>(edits), "edit") + ")";
  }
}

// "picture", "3 pictures"
std::string pictures(unsigned int count) {
  return count == 1 ? std::string("picture") : counted(count, "picture");
}

void compareShape(Rows& out, Id id, std::size_t at, const ShapeBase& was, const ShapeBase& is,
                  const ChangeContext& context) {
  if (was.attributes == is.attributes && was.cells == is.cells) {
    return;
  }
  const std::size_t before = out.rows.size();
  std::vector<std::string> aspects;
  if (was.cells != is.cells) {
    aspects.emplace_back("cells");
  }
  if (was.name != is.name) {
    aspects.emplace_back("name");
  }
  if (was.weight != is.weight) {
    aspects.emplace_back("weight");
  }
  if (was.color != is.color) {
    aspects.emplace_back("color");
  }
  if (was.diskSize != is.diskSize) {
    aspects.emplace_back("size");
  }
  if (!aspects.empty()) {
    Row& row = out.add(ChangeKind::Shape, ChangeSeverity::Edit, is.subject,
                       joined(aspects) + " changed", Group::Shapes, at, "shape");
    row.entry.shape = id;
    withEdits(row, editsOf(context, id));
  } else if (was.rawName != is.rawName) {
    // a board's name in the file has its number among the boards
    out.add(ChangeKind::Shape, ChangeSeverity::Minor, is.subject, "renumbered", Group::Shapes, at,
            "shape")
        .entry.shape = id;
  }
  if (was.images != is.images) {
    std::string text;
    if (was.imageCount == 0) {
      text = pictures(is.imageCount) + " added" +
             (is.imageBytes != 0 ? " (" + byteSize(is.imageBytes) + ")" : "");
    } else if (is.imageCount == 0) {
      text = pictures(was.imageCount) + " removed";
    } else {
      text = is.imageCount == 1 && was.imageCount == 1 ? "picture changed" : "pictures changed";
    }
    out.add(ChangeKind::Images, ChangeSeverity::Edit, is.subject, std::move(text), Group::Shapes,
            at, "shape")
        .entry.shape = id;
  }
  if (was.border != is.border) {
    out.add(ChangeKind::Border, ChangeSeverity::Edit, is.subject, "border changed", Group::Shapes,
            at, "shape")
        .entry.shape = id;
  }
  if (out.rows.size() == before) {
    // something the file holds of it that has no word here
    Row& row = out.add(ChangeKind::Shape, ChangeSeverity::Edit, is.subject, "changed",
                       Group::Shapes, at, "shape");
    row.entry.shape = id;
    withEdits(row, editsOf(context, id));
  }
}

// " (212 moves)", " (212 and 214 moves)", " (fewest 18 moves)"
std::string movesOf(const SolutionsSeen& seen) {
  if (!seen.movesRead || seen.firstMoves.empty()) {
    return {};
  }
  if (seen.added > 3) {
    return " (fewest " + counted(seen.fewestMoves, "move") + ")";
  }
  if (seen.added == 1) {
    return " (" + counted(seen.firstMoves[0], "move") + ")";
  }
  std::vector<std::string> each;
  each.reserve(seen.firstMoves.size());
  for (const std::uint64_t m : seen.firstMoves) {
    each.push_back(number(m));
  }
  return " (" + joined(each) + " moves)";
}

// " (1,234,567 arrangements searched, 3 min)"
std::string searchOf(const ResultsBase& r, bool arrangements) {
  std::vector<std::string> parts;
  if (arrangements && r.searched != 0) {
    parts.push_back(counted(r.searched, "arrangement") + " searched");
  }
  if (r.usedMs != 0) {
    parts.push_back(duration(r.usedMs));
  }
  if (parts.empty()) {
    return {};
  }
  return " (" + parts[0] + (parts.size() > 1 ? ", " + parts[1] : "") + ")";
}

RunNow runOf(const ChangeContext& context, Id id) {
  if (context.runs == nullptr) {
    return {};
  }
  const auto it = context.runs->find(id);
  return it == context.runs->end() ? RunNow{} : it->second;
}

// " 210 moves deep"; nothing where no depth is known
std::string deepText(std::uint64_t depth) {
  return depth == 0 ? std::string() : " " + counted(depth, "move") + " deep";
}

// " (106 + 104)": the start end's depth and the goal end's
std::string endsText(const SearchOnDisk& disk) {
  return " (" + number(disk.ends[0]) + " + " + number(disk.ends[1]) + ")";
}

// What the saved file holds of a solve that runs (RunNow::file), after
// "solve running…. ": a save never pauses a run, so the file holds the solve
// as of some moment (a finished move, a save point) or not at all, and what
// the run finds after that moment is the document's alone. `was` is the
// file's problem; null for a problem the file does not have.
std::string runInFileText(const ProblemBase* was, const ProblemBase& is, const ChangeState& now,
                          const RunNow& run) {
  static constexpr std::string_view kAfter = "; what it finds after that is not in the file.";
  if (was == nullptr) {
    return "Not saved: the saved file does not have the problem.";
  }
  if (now.stacking) {
    // the search saves itself as it goes, in the folder the problem's name
    // gives it: a file that gives the problem that name carries it on
    if (was->search.name != 0 && was->search.name == is.search.name) {
      return "Its search is kept in the cache folder, and the saved file carries it on from "
             "there.";
    }
    return "Not saved: the saved file does not carry its search on.";
  }
  // (of the search running; or of the one it was carried on from as
  // another search, the switch, which the file takes up only while that
  // is kept, and which the search made from it deletes once it no longer
  // needs it)
  const auto asOfMove = [&run](std::uint64_t move) {
    switch (run.fileSearch) {
      case FileSearch::Same:
        break;
      case FileSearch::CarriedFrom:
        return (move == 0 ? std::string("Saved before the first move")
                          : "Saved as of move " + number(move)) +
               " of the search it was carried on from, which the file takes up only while that "
               "is kept.";
      case FileSearch::Gone:
        return std::string(
            "Not saved: the file holds the search it was carried on from, which is deleted, so "
            "Continue begins it again.");
    }
    return (move == 0 ? std::string("Saved before its first move")
                      : "Saved as of move " + number(move)) +
           std::string(kAfter);
  };
  const auto earlier = [] {
    return "Saved as at an earlier pause or save point" + std::string(kAfter);
  };
  static constexpr std::string_view kBefore = "Not saved: the file holds it as before Solve.";
  switch (run.file) {
    case RunInFile::Move:
      return asOfMove(run.fileMove);
    case RunInFile::AtSave:
      return "Saved as it stood at the save" + std::string(kAfter);
    case RunInFile::Earlier:
      return earlier();
    case RunInFile::BeforeSolve:
      return std::string(kBefore);
    case RunInFile::AsFile:
      break;
  }
  // as the file's problem says: a paused solve is what the run carries on
  // (a Solve begun since the save would have said BeforeSolve)
  if (was->results.state != ProblemState::Solving) {
    return std::string(kBefore);
  }
  return now.arrangements ? asOfMove(was->results.searchDepth) : earlier();
}

// What becomes of a paused search that is saved in the cache folders when
// the user does not save: the saved file carries it on only where it holds
// the problem under the name the search is saved by (SearchBase::name) and,
// for a sliding search, paused at the same starts with the same settings.
// Anything else, and anything in doubt, is told as lost. `was` is the
// file's problem; null for a problem the file does not have.
struct SearchFate {
  ChangeSeverity severity = ChangeSeverity::Lost;
  std::string text;
};

// "…, so after Don’t Save nothing carries it on"
SearchFate orphaned(std::string_view why) {
  return {ChangeSeverity::Lost,
          std::string(why) + ", so after " + std::string(kDontSave) + " nothing carries it on"};
}

// "…, so after Don’t Save it may not be carried on"
SearchFate inDoubt(std::string_view why) {
  return {ChangeSeverity::Lost,
          std::string(why) + ", so after " + std::string(kDontSave) + " it may not be carried on"};
}

SearchFate searchFate(const ProblemBase* was, const ProblemBase& is, bool sliding,
                      const ChangeContext& context) {
  if (!context.fileHeld) {
    return orphaned("the puzzle is in no saved file");
  }
  if (was == nullptr) {
    return orphaned("no saved file has this problem");
  }
  const SearchBase& file = was->search;
  const SearchBase& mine = is.search;
  // (a stacking problem's paused solve is its saved search, whatever the
  // file's state: found again by its name alone)
  if (sliding && !file.paused) {
    return orphaned("the saved file has no paused solve");
  }
  if (!file.named || file.name != mine.name) {
    return orphaned("the saved file has the problem as it was");
  }
  if (sliding && (file.waiting != mine.waiting || file.starts != mine.starts)) {
    return inDoubt("the saved file is paused at another start");
  }
  if (sliding && (was->solverOptions != is.solverOptions || file.grid != mine.grid)) {
    return inDoubt("the saved file has other Solver settings");
  }
  return {ChangeSeverity::Edit, "the saved file carries it on from here"};
}

// The line of a saved search: "search paused 210 moves deep (106 + 104),
// 412 GB in the cache folder; " and what becomes of it (`fate`). `lead` is
// what it is ("search paused", "saved search"); its depth is the saved
// state's where that tells one (a sliding search's), else `known`. What
// becomes of the search is never what the cap cuts: with numbers too long
// for the line the ends go first, then the folders, then the rest.
std::string searchLine(std::string_view lead, std::uint64_t known, const SearchOnDisk& disk,
                       std::string_view fate) {
  const std::uint64_t saved = std::uint64_t{disk.ends[0]} + disk.ends[1];
  const std::string deep = std::string(lead) + deepText(saved != 0 ? saved : known);
  const std::string ends = saved != 0 && disk.bothEnds ? endsText(disk) : std::string();
  const std::string size = ", " + diskSize(disk.bytes);
  const std::string_view where =
      disk.offloaded ? " in the cache and offload folders; " : " in the cache folder; ";
  const auto line = [&fate](std::initializer_list<std::string_view> parts) {
    std::string text;
    for (const std::string_view part : parts) {
      text += part;
    }
    text += fate;
    return text;
  };
  std::string text = line({deep, ends, size, where});
  if (text.size() > kMaxChangeText) {
    text = line({deep, size, where});
  }
  if (text.size() > kMaxChangeText) {
    text = line({deep, size, " saved; "});
  }
  if (text.size() > kMaxChangeText) {
    text = line({lead, "; "});
  }
  return text;
}

// What a paused solve has of its search under the name its problem gives
// it now (ownSearchRow).
enum class OwnSearch : std::uint8_t {
  None,     ///< no paused search to tell, or too little known of it
  Told,     ///< its row is in the list
  Unsaved,  ///< paused, and nothing is saved under the name: its row is still to make
};

// The row of a paused search as the problem names it now: what it has
// saved in the cache folders, and whether the saved file carries it on
// (searchFate). Unsaved, with no row yet, where nothing is saved under the
// name: the search may be saved under a name the problem had (leftRows).
OwnSearch ownSearchRow(Rows& out, Id id, std::size_t at, const ProblemBase* was,
                       const ProblemBase& is, const ChangeState& now, const RunNow& run,
                       const ChangeContext& context) {
  const bool sliding = now.arrangements && !now.stacking;
  const ResultsBase& r = is.results;
  // Paused: a sliding problem left solving; a stacking problem whose search
  // is saved, or whose run stopped short (its state says "solved" then).
  if (sliding && r.state != ProblemState::Solving) {
    return OwnSearch::None;
  }
  const std::optional<SearchOnDisk> disk =
      context.onDisk ? context.onDisk(id, true) : std::nullopt;
  if (now.stacking && !run.paused && !(disk && disk->found)) {
    return OwnSearch::None;
  }
  // (no noun: a search's row never joins a row of entries made one)
  const auto add = [&](ChangeSeverity severity, std::string text) -> UnsavedChange& {
    Row& row = out.add(ChangeKind::Search, severity, is.subject, std::move(text), Group::Problems,
                       at);
    row.entry.problem = id;
    return row.entry;
  };
  if (!disk) {
    // Nothing is known of the cache folders. A sliding solve is told as the
    // file would hold it; a stacking one not, which the file calls solved.
    if (sliding) {
      return OwnSearch::None;
    }
    add(ChangeSeverity::Lost, "search paused" + deepText(r.searchDepth) + ", not finished");
    return OwnSearch::Told;
  }
  if (!disk->found) {
    // Nothing of it is saved under its name: Continue searches from the
    // first move. Not said of a sliding solve with no start waiting (its
    // assembly search is what paused), nor of one whose saved search is
    // kept unread.
    if (sliding && (is.search.waiting == 0 || run.savedUnread)) {
      return OwnSearch::None;
    }
    return OwnSearch::Unsaved;
  }
  const SearchFate fate = searchFate(was, is, sliding, context);
  UnsavedChange& entry =
      add(fate.severity, searchLine("search paused", r.searchDepth, *disk, fate.text));
  entry.folders = disk->folders;
  entry.bytes = disk->bytes;
  return OwnSearch::Told;
}

// A name a problem's searches had, where one may still be saved.
struct LeftName {
  std::uint64_t name = 0;
  /// The saved file's problem gives its searches this name, and so carries
  /// on what is saved under it.
  bool file = false;
};

// The names a problem's searches had that the document as it is no longer
// finds them by: the saved file's, where the file carries a search on (a
// sliding problem's only while the file has it paused), and those the
// document's own solves saved under, the latest first. `is` is the problem
// now; null for one the document no longer has. With `own` (the paused
// solve finds nothing under its name) the file's name also where the file
// does not carry a search on: the document's solve may have saved under it
// (after a rescue copy reopened, nothing else tells).
std::vector<LeftName> leftNames(Id id, const ProblemBase* was, const ProblemBase* is,
                                bool sliding, bool own, const ChangeContext& context) {
  std::vector<LeftName> out;
  // the name the document's paused solve looks under: a sliding problem's
  // while it is left solving; a stacking problem's whatever its state
  const std::uint64_t mine =
      is != nullptr && (!sliding || is->results.state == ProblemState::Solving) ? is->search.name
                                                                                : 0;
  const auto add = [&out, mine](std::uint64_t name, bool file) {
    if (name != 0 && name != mine &&
        std::ranges::none_of(out, [name](const LeftName& l) { return l.name == name; })) {
      out.push_back({name, file});
    }
  };
  if (was != nullptr) {
    const SearchBase& file = was->search;
    const bool carries = context.fileHeld && file.named && (!sliding || file.paused);
    if (carries || own) {
      add(file.name, carries);
    }
  }
  if (context.searches != nullptr) {
    if (const auto made = context.searches->find(id); made != context.searches->end()) {
      for (const std::uint64_t name : std::views::reverse(made->second.names)) {
        add(name, false);
      }
    }
  }
  return out;
}

// " unless Undo brings it back": what an undo or a redo of the problem's
// solve would do for a search nothing carries on; empty where the document
// has no such step.
std::string unlessBroughtBack(Id id, std::string_view what, const ChangeContext& context) {
  if (context.searches == nullptr) {
    return {};
  }
  const auto made = context.searches->find(id);
  if (made == context.searches->end() || (!made->second.undo && !made->second.redo)) {
    return {};
  }
  const std::string_view by =
      made->second.undo && made->second.redo ? "Undo or Redo" : made->second.undo ? "Undo" : "Redo";
  return " unless " + std::string(by) + " brings " + std::string(what) + " back";
}

// The rows of the saved searches a problem left behind: saved under a name
// its searches had (leftNames), found in the cache folders, and found by
// no paused solve of the document as it is. What becomes of each:
// - the saved file's problem finds it (LeftName::file): Don't Save keeps
//   what carries it on, and Save leaves it with nothing that does (a shape
//   moved in the list or a board added gave the problem another name; or
//   the solve was aborted, undone past the save, or reset by an edit);
// - else nothing does, unless an undo or a redo brings its solve back (a
//   solve undone, or a change after it that gave the problem another name).
// Each is lost (what took the computing is on the disk, and closing the
// document leaves nothing that would carry it on), but the one no step of
// the document brings back and no paused solve waits for: that one is told
// as an edit is, for what the cache folder holds. `is` is the problem now;
// null for one the document no longer has (its rows name no problem). With
// `own` the first one found is the paused solve's own search, told in
// place of "not saved on disk": true when it was.
bool leftRows(Rows& out, Id id, std::size_t at, const ProblemBase* was, const ProblemBase* is,
              bool sliding, bool own, const ChangeContext& context) {
  if (!context.onDiskNamed || (was == nullptr && is == nullptr)) {
    return false;
  }
  const std::string& subject = is != nullptr ? is->subject : was->subject;
  bool took = false;
  for (const LeftName& left : leftNames(id, was, is, sliding, own, context)) {
    const std::optional<SearchOnDisk> disk = context.onDiskNamed(left.name);
    if (!disk || !disk->found) {
      continue;
    }
    const bool mine = own && !took;
    std::string fate;
    ChangeSeverity severity = ChangeSeverity::Lost;
    if (left.file) {
      fate = "only the saved file\xE2\x80\x99s paused solve finds it: after Save nothing carries "
             "it on";
    } else if (mine) {
      fate = "the puzzle has changed since, so Continue begins it again" +
             unlessBroughtBack(id, "it", context);
    } else {
      const std::string back = unlessBroughtBack(id, "its solve", context);
      fate = "no paused solve finds it, so nothing carries it on" + back;
      if (back.empty()) {
        severity = ChangeSeverity::Edit;
      }
    }
    // the depth the problem keeps, where the saved state tells none: the
    // document's of its own search, the file's of the file's
    const std::uint64_t known = mine && is != nullptr           ? is->results.searchDepth
                                : left.file && was != nullptr ? was->results.searchDepth
                                                              : 0;
    Row& row = out.add(ChangeKind::Search, severity, subject,
                       searchLine(mine ? "search paused" : "saved search", known, *disk, fate),
                       Group::Problems, at);
    row.entry.problem = is != nullptr ? id : 0;
    row.entry.folders = disk->folders;
    row.entry.bytes = disk->bytes;
    took = took || mine;
  }
  return took;
}

// The rows of a problem's search: of a solve that runs; and on a sliding or
// stacking puzzle of a paused search, where its solve or the name of its
// searches differs from the file's: what it has saved in the cache folders,
// and whether the saved file carries it on (ownSearchRow); and of the
// searches saved under a name the problem had, which nothing in the
// document finds any more (leftRows). `was` is the file's problem; null
// for a problem the file does not have. True when a row stands in place of
// the solve's state; false when there is no such search to tell or too
// little is known of it: its solve is then told by what the file would
// hold of it (compareResults), beside any search left behind.
bool searchRow(Rows& out, Id id, std::size_t at, const ProblemBase* was, const ProblemBase& is,
               const ChangeState& now, const ChangeContext& context) {
  const RunNow run = runOf(context, id);
  const bool sliding = now.arrangements && !now.stacking;
  if (run.running) {
    std::string text = "solve running";
    if (now.arrangements && run.depth != 0) {
      text += "," + deepText(run.depth);
      // each end's depth, where the search's last save stands at this depth
      // (a sliding search's state is replaced whole: read beside the run)
      if (sliding && context.onDisk) {
        const std::optional<SearchOnDisk> disk = context.onDisk(id, false);
        if (disk && disk->found && disk->bothEnds &&
            std::uint64_t{disk->ends[0]} + disk->ends[1] == run.depth) {
          text += endsText(*disk);
        }
      }
    }
    // (no noun: a search's row never joins a row of entries made one)
    out.add(ChangeKind::Search, ChangeSeverity::Lost, is.subject,
            text + ". " + runInFileText(was, is, now, run), Group::Problems, at)
        .entry.problem = id;
    return true;
  }
  if (!now.arrangements) {
    return false;
  }
  const ResultsBase& r = is.results;
  // The solve is as the file has it, and its searches go by the name the
  // file's problem gives them: so is what carries its search on. Under
  // another name (a shape moved in the list, a board added) the file's
  // paused solve and this one look for different searches.
  const bool asFile = was != nullptr && was->results.counts == r.counts &&
                      was->results.pending == r.pending && was->search.starts == is.search.starts;
  OwnSearch own = OwnSearch::None;
  if (!asFile || was->search.name != is.search.name) {
    own = ownSearchRow(out, id, at, was, is, now, run, context);
  }
  // (a stacking solve paused in memory has no other name to look under: an
  // edit of its stacks ends it)
  const bool took =
      leftRows(out, id, at, was, &is, sliding, sliding && own == OwnSearch::Unsaved, context);
  if (own == OwnSearch::Unsaved && !took) {
    if (asFile) {
      // nothing of the solve differs from the file's, and no search of it
      // is found under either name: as it was before the change
      return false;
    }
    out.add(ChangeKind::Search, ChangeSeverity::Lost, is.subject,
            "search paused" + deepText(r.searchDepth) +
                ": not saved on disk, so Continue begins it again",
            Group::Problems, at)
        .entry.problem = id;
    return true;
  }
  return own == OwnSearch::Told || took;
}

// What a solve left in a problem, against what the file has of it.
void compareResults(Rows& out, Id id, std::size_t at, const ProblemBase& wasProblem,
                    const ProblemBase& isProblem, const SolutionsSeen& seenNow,
                    const ChangeState& now, const ChangeContext& context) {
  const ResultsBase& was = wasProblem.results;
  const ResultsBase& is = isProblem.results;
  const std::string& subject = isProblem.subject;
  const bool arrangements = now.arrangements;
  // The solutions under other ids than the file's, and the text the file
  // writes of them the same (a solve run again that found what the file
  // has): they are the file's, and none of them is found or removed.
  const bool sameText = was.list != is.list && was.content != 0 && was.content == is.content;
  const bool sameSolutions = was.list == is.list || sameText;
  SolutionsSeen asFile;
  asFile.kept = was.saved;
  asFile.keptApart = was.apart;
  const SolutionsSeen& seen = sameText ? asFile : seenNow;
  // (a solve that runs is told whatever it has changed so far)
  if (!runOf(context, id).running && was.counts == is.counts && was.pending == is.pending &&
      was.otherTilts == is.otherTilts && sameSolutions &&
      wasProblem.search.starts == isProblem.search.starts) {
    // The solve is as the file has it. Its search may not be: one the
    // problem no longer finds under the name it has now, or one a solve
    // since undone left behind.
    (void)searchRow(out, id, at, &wasProblem, isProblem, now, context);
    return;
  }
  const std::size_t before = out.rows.size();
  const auto add = [&](ChangeKind kind, ChangeSeverity severity, std::string text) {
    out.add(kind, severity, subject, std::move(text), Group::Problems, at, "problem")
        .entry.problem = id;
  };
  if (seen.added > 0) {
    // those a merge brought by the file they came from, the rest found
    // (their moves told only where all of them were)
    std::uint64_t found = seen.added;
    for (const auto& [from, n] : mergedSolutions(out, context, id, seen.added)) {
      add(ChangeKind::Solutions, ChangeSeverity::Lost,
          counted(n, "solution") + " merged from " + from);
      found -= n;
    }
    if (found > 0) {
      add(ChangeKind::Solutions, ChangeSeverity::Lost,
          counted(found, "solution") + " found" +
              (found == seen.added ? movesOf(seen) : std::string()));
    }
  }
  // the file's solutions the document still has, against how many it had
  if (seen.kept > was.saved) {
    // (an undo past the save brought them back)
    add(ChangeKind::Solutions, ChangeSeverity::Lost,
        counted(seen.kept - was.saved, "solution") + " the saved file does not have");
  } else if (seen.kept < was.saved) {
    const std::uint64_t gone = was.saved - seen.kept;
    add(ChangeKind::SolutionsRemoved, ChangeSeverity::Removed,
        counted(gone, "solution") + " removed (Save removes " + (gone == 1 ? "it" : "them") +
            " from the file)");
  }
  // The take-aparts of the file's solutions. The base knows how many had
  // one, not which: with as many solutions as the file has the difference
  // is theirs; solutions brought back may have brought theirs (only more
  // than those are told), and solutions removed took theirs along (a loss
  // of them is not told twice).
  const std::uint64_t back = seen.kept > was.saved ? seen.kept - was.saved : 0;
  if (seen.keptApart > was.apart + back) {
    add(ChangeKind::Disassemblies, ChangeSeverity::Lost,
        counted(seen.keptApart - was.apart - back, "solution") + " taken apart");
  } else if (seen.keptApart < was.apart && seen.kept == was.saved) {
    add(ChangeKind::Disassemblies, ChangeSeverity::Removed,
        "take-aparts of " + counted(was.apart - seen.keptApart, "solution") + " removed");
  } else if (!sameSolutions && seen.added == 0 && seen.kept == was.saved) {
    if (was.set == is.set) {
      out.add(ChangeKind::Order, ChangeSeverity::Minor, subject, "solutions reordered",
              Group::Problems, at, "problem")
          .entry.problem = id;
    } else {
      // (an analysis run again over solutions that had theirs)
      add(ChangeKind::Disassemblies, ChangeSeverity::Lost, "solutions taken apart again");
    }
  }
  // the other tilts' results (decision 0056): found since the save, or the
  // file's removed (an edit of the problem clears them with its solutions)
  if (was.otherTilts != is.otherTilts) {
    if (is.otherTilts != 0) {
      add(ChangeKind::Solve, ChangeSeverity::Lost,
          "tried at " + counted(is.tilts, "other tilt") + ": " +
              (is.tiltAssemblies == 0
                   ? std::string("no assembly")
                   : counted(is.tiltAssemblies, "assembly", "assemblies")));
    } else {
      add(ChangeKind::Solve, ChangeSeverity::Removed,
          "results at the other tilts removed (Save removes them from the file)");
    }
  }
  // a solve that runs, or a paused search and what carries it on: told in
  // place of the state the file would hold
  if (searchRow(out, id, at, &wasProblem, isProblem, now, context)) {
    return;
  }
  if (was.counts != is.counts) {
    switch (is.state) {
      case ProblemState::Solved:
        if (was.state == ProblemState::Solved) {
          add(ChangeKind::Solve, ChangeSeverity::Lost, "solved again" + searchOf(is, arrangements));
        } else if (seen.added > 0) {
          add(ChangeKind::Solve, ChangeSeverity::Lost,
              "solve finished" + searchOf(is, arrangements));
        } else if (is.solutions == 0 && is.assemblies == 0) {
          add(ChangeKind::Solve, ChangeSeverity::Lost,
              "solved: no solution" + searchOf(is, arrangements));
        } else if (is.solutions != 0) {
          add(ChangeKind::Solve, ChangeSeverity::Lost,
              "solved: " + counted(is.solutions, "solution"));
        } else {
          add(ChangeKind::Solve, ChangeSeverity::Lost,
              "solved: " + counted(is.assemblies, "assembly", "assemblies"));
        }
        break;
      case ProblemState::Solving:
        if (was.state == ProblemState::Solving && was.searchDepth != 0 &&
            is.searchDepth != was.searchDepth) {
          add(ChangeKind::Solve, ChangeSeverity::Lost,
              "search went from " + number(was.searchDepth) + " to " + number(is.searchDepth) +
                  " moves deep");
        } else if (was.state == ProblemState::Solving) {
          add(ChangeKind::Solve, ChangeSeverity::Lost, "solve carried on, not finished");
        } else if (is.searchDepth != 0) {
          add(ChangeKind::Solve, ChangeSeverity::Lost,
              "solve started: searched " + counted(is.searchDepth, "move") +
                  " deep, not finished");
        } else {
          add(ChangeKind::Solve, ChangeSeverity::Lost, "solve started, not finished");
        }
        break;
      case ProblemState::Unsolved:
        // (with solutions removed, their line says it)
        if (seen.kept >= was.saved) {
          add(ChangeKind::Solve, ChangeSeverity::Removed,
              "results of the solve removed (Save removes them from the file)");
        }
        break;
      case ProblemState::Unknown:
        if (seen.kept >= was.saved) {
          add(ChangeKind::Solve, ChangeSeverity::Removed,
              "no longer solved: the problem changed");
        }
        break;
    }
  }
  if (out.rows.size() == before) {
    // a difference with no word above (the assemblies still to take apart)
    add(ChangeKind::Solve, ChangeSeverity::Lost, "results of the solve changed");
  }
}

// A problem's game: the live one against the file's.
void compareGame(Rows& out, Id id, std::size_t at, const std::string& subject,
                 const ChangeContext& context) {
  const LiveGame* live = nullptr;
  if (context.live != nullptr) {
    if (const auto it = context.live->find(id); it != context.live->end()) {
      live = &it->second;
    }
  }
  const FileGame* file = nullptr;
  if (context.file != nullptr) {
    if (const auto it = context.file->find(id); it != context.file->end()) {
      file = &it->second;
    }
  }
  if (live == nullptr && file == nullptr) {
    return;
  }
  if (live == nullptr) {
    // (the Restore question's Start Over)
    Row& row = out.add(ChangeKind::GameRemoved, ChangeSeverity::Removed, subject,
                       std::string("saved game") +
                           (file->moves >= 0
                                ? " of " + counted(static_cast<std::uint64_t>(file->moves), "move")
                                : "") +
                           " set aside (Save removes it from the file)",
                       Group::Problems, at, "problem");
    row.entry.problem = id;
    row.entry.moves = file->moves;
    return;
  }
  // the move shown alone is no change (the text and the count are the game;
  // a count the file does not know matches any: FileGame::holds)
  if (file != nullptr && file->holds(live->hash, live->moves)) {
    return;
  }
  std::string text = "game played by hand";
  if (live->moves >= 0) {
    text += ", " + counted(static_cast<std::uint64_t>(live->moves), "move");
    if (live->at >= 0 && live->at < live->moves) {
      text += " (shown at move " + number(static_cast<std::uint64_t>(live->at)) + ")";
    }
  }
  text += ", not saved";
  if (file != nullptr) {
    text += file->moves >= 0 ? " (the saved file has one of " +
                                   counted(static_cast<std::uint64_t>(file->moves), "move") + ")"
                             : " (the saved file has another)";
  }
  Row& row = out.add(ChangeKind::Game, ChangeSeverity::Lost, subject, std::move(text),
                     Group::Problems, at, "problem");
  row.entry.problem = id;
  row.entry.moves = live->moves;
}

void compareProblem(Rows& out, Id id, std::size_t at, const ProblemBase& was,
                    const ProblemBase& is, const SolutionsSeen& seen, const ChangeState& now,
                    const ChangeContext& context) {
  const std::string& subject = is.subject;
  // the edits are told once: on the first of the problem's own entries
  bool edited = false;
  const auto add = [&](ChangeKind kind, std::string text) {
    Row& row = out.add(kind, ChangeSeverity::Edit, subject, std::move(text), Group::Problems, at,
                       "problem");
    row.entry.problem = id;
    if (!edited) {
      edited = true;
      withEdits(row, editsOf(context, id));
    }
  };
  if (was.definition != is.definition) {
    std::vector<std::string> aspects;
    if (was.name != is.name) {
      aspects.emplace_back("name");
    }
    if (was.pieces != is.pieces) {
      aspects.emplace_back("pieces");
    }
    if (was.result != is.result) {
      aspects.emplace_back("result");
    }
    if (was.groups != is.groups) {
      aspects.emplace_back("groups");
    }
    if (was.colorRules != is.colorRules) {
      aspects.emplace_back("color rules");
    }
    add(ChangeKind::Problem, aspects.empty() ? "changed" : joined(aspects) + " changed");
  }
  if (was.layout != is.layout) {
    std::vector<std::string> aspects;
    if (was.board != is.board) {
      aspects.emplace_back("rod set");
    }
    if (was.start != is.start && was.goal != is.goal) {
      aspects.emplace_back("start and goal");
    } else if (was.start != is.start) {
      aspects.emplace_back("start position");
    } else if (was.goal != is.goal) {
      aspects.emplace_back("goal");
    }
    add(ChangeKind::Layout, aspects.empty() ? "start or goal changed" : joined(aspects) + " changed");
  }
  if (was.solverOptions != is.solverOptions) {
    add(ChangeKind::SolverSettings, "Solver settings changed");
  }
  compareResults(out, id, at, was, is, seen, now, context);
  compareGame(out, id, at, subject, context);
}

// The entries of one list of parts that came or went: `added(id, place)`
// and `removed(id, place)` make theirs.
template <class Added, class Removed>
void compareList(const std::vector<Id>& base, const std::vector<Id>& now, const Added& added,
                 const Removed& removed) {
  for (std::size_t i = 0; i < now.size(); i++) {
    if (!has(base, now[i])) {
      added(now[i], i);
    }
  }
  for (std::size_t i = 0; i < base.size(); i++) {
    if (!has(now, base[i])) {
      removed(base[i], now.size() + i);
    }
  }
}

// what a row of entries made one says, when they do not all say the same
std::string_view rowText(ChangeKind kind) {
  switch (kind) {
    case ChangeKind::ProblemAdded:
    case ChangeKind::ShapeAdded:
    case ChangeKind::ColorAdded:
      return "added";
    case ChangeKind::ProblemRemoved:
    case ChangeKind::ShapeRemoved:
    case ChangeKind::ColorRemoved:
      return "removed";
    case ChangeKind::Problem:
    case ChangeKind::Shape:
    case ChangeKind::Color:
      return "edited";
    case ChangeKind::Layout:
      return "start or goal changed";
    case ChangeKind::SolverSettings:
      return "Solver settings changed";
    case ChangeKind::Images:
      return "pictures changed";
    case ChangeKind::Border:
      return "border changed";
    case ChangeKind::SolutionsRemoved:
      return "solutions removed (Save removes them from the file)";
    case ChangeKind::GameRemoved:
      return "saved game set aside (Save removes it from the file)";
    case ChangeKind::Disassemblies:
      return "take-aparts removed";
    case ChangeKind::Order:
      return "solutions reordered";
    case ChangeKind::Solve:
      return "results of the solve removed (Save removes them from the file)";
    case ChangeKind::Merge:
    case ChangeKind::Solutions:
    case ChangeKind::Search:
    case ChangeKind::Game:
    case ChangeKind::Notes:
    case ChangeKind::Tray:
    case ChangeKind::RodSets:
    case ChangeKind::Other:
    case ChangeKind::Opened:
      break;
  }
  return "changed";
}

// More than kMaxChangeRow entries in a row of one kind, about one kind of
// part, are one: "12 shapes: added". What would be lost stays apart.
std::vector<Row> rowsMadeOne(std::vector<Row> rows) {
  std::vector<Row> out;
  std::size_t from = 0;
  while (from < rows.size()) {
    std::size_t to = from + 1;
    const Row& first = rows[from];
    if (!first.noun.empty() && first.entry.severity != ChangeSeverity::Lost) {
      while (to < rows.size() && rows[to].entry.kind == first.entry.kind &&
             rows[to].entry.severity == first.entry.severity && rows[to].noun == first.noun) {
        to++;
      }
    }
    if (to - from <= kMaxChangeRow) {
      for (std::size_t i = from; i < to; i++) {
        out.push_back(std::move(rows[i]));
      }
      from = to;
      continue;
    }
    Row one;
    one.entry.kind = first.entry.kind;
    one.entry.severity = first.entry.severity;
    one.entry.subject = counted(to - from, first.noun);
    const bool alike = std::all_of(rows.begin() + static_cast<std::ptrdiff_t>(from),
                                   rows.begin() + static_cast<std::ptrdiff_t>(to),
                                   [&first](const Row& r) {
                                     return r.entry.text == first.entry.text;
                                   });
    one.entry.text = alike ? first.entry.text : std::string(rowText(first.entry.kind));
    out.push_back(std::move(one));
    from = to;
  }
  return out;
}

}  // namespace

UnsavedChange unknownChanges() {
  UnsavedChange e;
  e.kind = ChangeKind::Other;
  e.severity = ChangeSeverity::Lost;
  e.subject = "Puzzle";
  e.text = "Changes kept from a rescue copy: not known in detail";
  return e;
}

UnsavedChange openedEntry(const OpenedChange& opened) {
  UnsavedChange e;
  e.kind = ChangeKind::Opened;
  e.severity = opened.severity;
  e.subject = "File";
  e.text = capped(opened.text, kMaxChangeText);
  return e;
}

UnsavedChanges compareChanges(const ChangeBase& base, const ChangeState& now,
                              const ChangeContext& context) {
  const ChangeBase& is = now.base;
  Rows out;

  // ---- what opening the file dropped or converted
  if (context.opened != nullptr) {
    for (std::size_t i = 0; i < context.opened->size(); i++) {
      const UnsavedChange e = openedEntry((*context.opened)[i]);
      out.add(e.kind, e.severity, e.subject, e.text, Group::Opened, i);
    }
  }

  // ---- the tray
  if (base.tray != is.tray) {
    out.add(ChangeKind::Tray, ChangeSeverity::Edit, "Tray",
            is.tray == 0   ? std::string("removed")
            : base.tray == 0 ? "added (" + is.trayWords + ")"
                             : "changed (" + is.trayWords + ")",
            Group::Tray, 0);
  }

  // ---- the colors
  compareList(
      base.colorIds, is.colorIds,
      [&](Id id, std::size_t at) {
        out.add(ChangeKind::ColorAdded, ChangeSeverity::Edit, is.colors.at(id).subject, "added",
                Group::Colors, at, "color")
            .entry.color = id;
      },
      [&](Id id, std::size_t at) {
        out.add(ChangeKind::ColorRemoved, ChangeSeverity::Edit, base.colors.at(id).subject,
                "removed", Group::Colors, at, "color");
      });
  for (std::size_t i = 0; i < is.colorIds.size(); i++) {
    const Id id = is.colorIds[i];
    const auto was = base.colors.find(id);
    if (was == base.colors.end() || was->second.rgb == is.colors.at(id).rgb) {
      continue;
    }
    Row& row = out.add(ChangeKind::Color, ChangeSeverity::Edit, is.colors.at(id).subject,
                       "changed (" + colorText(was->second.rgb) + " to " +
                           colorText(is.colors.at(id).rgb) + ")",
                       Group::Colors, i, "color");
    row.entry.color = id;
    withEdits(row, editsOf(context, id));
  }

  // ---- the shapes
  const std::size_t shapesFrom = out.rows.size();
  compareList(
      base.shapeIds, is.shapeIds,
      [&](Id id, std::size_t at) {
        out.add(ChangeKind::ShapeAdded, ChangeSeverity::Edit, is.shapes.at(id).subject, "added",
                Group::Shapes, at, "shape")
            .entry.shape = id;
      },
      [&](Id id, std::size_t at) {
        out.add(ChangeKind::ShapeRemoved, ChangeSeverity::Edit, base.shapes.at(id).subject,
                "removed", Group::Shapes, at, "shape");
      });
  for (std::size_t i = 0; i < is.shapeIds.size(); i++) {
    const Id id = is.shapeIds[i];
    if (const auto was = base.shapes.find(id); was != base.shapes.end()) {
      compareShape(out, id, i, was->second, is.shapes.at(id), context);
    }
  }
  // the pictures the file holds: told by the shapes that show them; a
  // difference none of them told has an entry of its own
  if (base.pictures != is.pictures &&
      std::none_of(out.rows.begin() + static_cast<std::ptrdiff_t>(shapesFrom), out.rows.end(),
                   [](const Row& r) {
                     return r.entry.kind == ChangeKind::Images ||
                            r.entry.kind == ChangeKind::Border ||
                            r.entry.kind == ChangeKind::ShapeAdded ||
                            r.entry.kind == ChangeKind::ShapeRemoved;
                   })) {
    out.add(ChangeKind::Images, ChangeSeverity::Edit, "Pictures", "changed", Group::Pictures, 0);
  }

  // ---- the rod sets
  compareList(
      base.rodSetIds, is.rodSetIds,
      [&](Id id, std::size_t at) {
        out.add(ChangeKind::RodSets, ChangeSeverity::Edit, is.rodSets.at(id).subject, "added",
                Group::RodSets, at, "rod set");
      },
      [&](Id id, std::size_t at) {
        out.add(ChangeKind::RodSets, ChangeSeverity::Edit, base.rodSets.at(id).subject, "removed",
                Group::RodSets, at, "rod set");
      });
  for (std::size_t i = 0; i < is.rodSetIds.size(); i++) {
    const Id id = is.rodSetIds[i];
    const auto was = base.rodSets.find(id);
    if (was != base.rodSets.end() && was->second.text != is.rodSets.at(id).text) {
      out.add(ChangeKind::RodSets, ChangeSeverity::Edit, is.rodSets.at(id).subject, "changed",
              Group::RodSets, i, "rod set");
    }
  }

  // ---- the problems
  compareList(
      base.problemIds, is.problemIds,
      [&](Id id, std::size_t at) {
        const ProblemBase& p = is.problems.at(id);
        const bool game = context.live != nullptr && context.live->contains(id);
        const bool results = p.results.saved != 0 || p.results.state != ProblemState::Unsolved;
        // (its search, running or paused, has a line of its own after this
        // one: no file has the problem, so none carries the search on)
        Rows search;
        const bool searching = searchRow(search, id, at, nullptr, p, now, context);
        std::string text = "added";
        if (p.results.saved != 0) {
          // (those a merge brought by the file they came from)
          std::vector<std::string> with;
          std::uint64_t found = p.results.saved;
          for (const auto& [from, n] : mergedSolutions(out, context, id, p.results.saved)) {
            with.push_back(counted(n, "solution") + " merged from " + from);
            found -= n;
          }
          if (found > 0) {
            with.push_back((with.empty() ? counted(found, "solution") : std::to_string(found)) +
                           " found");
          }
          text += ", with " + joined(with);
        } else if (searching) {
          text += ", with a solve under way";
        } else if (p.results.state == ProblemState::Solved) {
          text += ", and solved";
        } else if (results) {
          text += ", with a solve under way";
        }
        out.add(ChangeKind::ProblemAdded,
                game || results || searching ? ChangeSeverity::Lost : ChangeSeverity::Edit,
                p.subject, std::move(text), Group::Problems, at, "problem")
            .entry.problem = id;
        for (Row& row : search.rows) {
          out.rows.push_back(std::move(row));
        }
        // (its game has a line of its own, with its moves)
        compareGame(out, id, at, p.subject, context);
      },
      [&](Id id, std::size_t at) {
        const ProblemBase& p = base.problems.at(id);
        std::vector<std::string> has;
        if (p.results.saved != 0) {
          has.push_back("its " + counted(p.results.saved, "solution"));
        }
        // (left solving: Save takes the paused solve out of the file, and
        // with it what carries a saved search of it on)
        if (p.search.paused) {
          has.emplace_back("its paused solve");
        }
        if (context.file != nullptr) {
          if (const auto game = context.file->find(id); game != context.file->end()) {
            has.push_back(game->second.moves >= 0
                              ? "its game of " +
                                    counted(static_cast<std::uint64_t>(game->second.moves), "move")
                              : std::string("its game"));
          }
        }
        out.add(ChangeKind::ProblemRemoved,
                has.empty() ? ChangeSeverity::Edit : ChangeSeverity::Removed, p.subject,
                has.empty() ? std::string("removed")
                            : "removed (the saved file has " + joined(has) + ")",
                Group::Problems, at, "problem");
        // its searches in the cache folders, which nothing in the document
        // finds any more: a line each, after this one
        (void)leftRows(out, id, at, &p, nullptr, now.arrangements && !now.stacking, false, context);
      });
  for (std::size_t i = 0; i < is.problemIds.size(); i++) {
    const Id id = is.problemIds[i];
    if (const auto was = base.problems.find(id); was != base.problems.end()) {
      const auto seen = now.seen.find(id);
      compareProblem(out, id, i, was->second, is.problems.at(id),
                     seen != now.seen.end() ? seen->second : SolutionsSeen{}, now, context);
    }
  }

  // ---- a line for each file merged in, heading the solutions it brought
  for (std::size_t i = 0; i < out.merged.size(); i++) {
    const MergeTally& m = out.merged[i];
    out.add(ChangeKind::Merge, ChangeSeverity::Lost, "Merged from " + inQuotes(m.from),
            counted(m.solutions, "solution") +
                (m.problems > 1 ? " in " + counted(m.problems, "problem") : std::string()),
            Group::Merge, i);
  }

  // ---- the notes, the lists' order, the rest
  if (base.notes != is.notes) {
    out.add(ChangeKind::Notes, ChangeSeverity::Edit, "Notes", "changed", Group::Notes, 0);
  }
  const std::array<std::pair<const char*, bool>, 4> orders{{
      {"Colors", reordered(base.colorIds, is.colorIds)},
      {"Shapes", reordered(base.shapeIds, is.shapeIds)},
      {"Rod sets", reordered(base.rodSetIds, is.rodSetIds)},
      {"Problems", reordered(base.problemIds, is.problemIds)},
  }};
  for (std::size_t i = 0; i < orders.size(); i++) {
    if (orders[i].second) {
      out.add(ChangeKind::Order, ChangeSeverity::Minor, orders[i].first, "reordered", Group::Order,
              i);
    }
  }
  if (base.rest != is.rest) {
    out.add(ChangeKind::Other, ChangeSeverity::Edit, "Puzzle", "other parts of the file changed",
            Group::Other, 0);
  }

  // what would be lost first, then what Save removes, the edits, the minor
  // ones; each by the file's order of the parts, a part's entries as made
  std::stable_sort(out.rows.begin(), out.rows.end(), [](const Row& a, const Row& b) {
    if (a.entry.severity != b.entry.severity) {
      return a.entry.severity < b.entry.severity;
    }
    if (a.group != b.group) {
      return a.group < b.group;
    }
    return a.at < b.at;
  });
  std::vector<Row> rows = rowsMadeOne(std::move(out.rows));

  UnsavedChanges list;
  const std::size_t limit = std::min(context.query.limit, kMaxChangeLimit);
  for (std::size_t i = 0; i < rows.size(); i++) {
    if (i >= limit) {
      list.more++;
      list.moreLost += rows[i].entry.severity == ChangeSeverity::Lost ? 1 : 0;
      continue;
    }
    UnsavedChange& e = rows[i].entry;
    e.subject = capped(std::move(e.subject), kMaxChangeSubject);
    e.text = capped(std::move(e.text), kMaxChangeText - rows[i].suffix.size()) + rows[i].suffix;
    list.entries.push_back(std::move(e));
  }
  return list;
}

// ---- the base a rescue copy carries -------------------------------------------------

namespace {

// The text of a base: tokens one after the other, each ended by a space; a
// number in decimal, a text as its length, a colon and its bytes (so a
// name may hold anything).
class BaseWriter {
 public:
  void word(std::string_view w) {
    out_ += w;
    out_ += ' ';
  }
  void n(std::uint64_t v) { word(std::to_string(v)); }
  void i(std::int64_t v) { word(std::to_string(v)); }
  void flag(bool v) { n(v ? 1 : 0); }
  void text(std::string_view t) {
    out_ += std::to_string(t.size());
    out_ += ':';
    out_ += t;
    out_ += ' ';
  }
  // a place in the copy's list; none as -1
  void at(std::optional<std::size_t> place) {
    i(place ? static_cast<std::int64_t>(*place) : -1);
  }
  [[nodiscard]] std::size_t size() const { return out_.size(); }
  std::string take() { return std::move(out_); }

 private:
  std::string out_;
};

// Reads what BaseWriter wrote. Anything else (a token cut short, a number
// out of range, a text longer than what is left) makes it not ok, and from
// there every read answers 0 or nothing.
class BaseReader {
 public:
  explicit BaseReader(std::string_view in) : in_(in) {}

  bool word(std::string_view w) {
    const std::string_view t = token();
    if (t != w) {
      ok_ = false;
    }
    return ok_;
  }
  std::uint64_t n() {
    const std::string_view t = token();
    std::uint64_t v = 0;
    const auto [end, ec] = std::from_chars(t.data(), t.data() + t.size(), v);
    if (t.empty() || ec != std::errc() || end != t.data() + t.size()) {
      ok_ = false;
      return 0;
    }
    return v;
  }
  std::int64_t i() {
    const std::string_view t = token();
    std::int64_t v = 0;
    const auto [end, ec] = std::from_chars(t.data(), t.data() + t.size(), v);
    if (t.empty() || ec != std::errc() || end != t.data() + t.size()) {
      ok_ = false;
      return 0;
    }
    return v;
  }
  // a number of at most `most`
  std::uint64_t upTo(std::uint64_t most) {
    const std::uint64_t v = n();
    if (v > most) {
      ok_ = false;
      return 0;
    }
    return v;
  }
  bool flag() { return upTo(1) == 1; }
  std::string text() {
    if (!ok_) {
      return {};
    }
    const std::size_t colon = in_.find(':', at_);
    if (colon == std::string_view::npos) {
      ok_ = false;
      return {};
    }
    std::size_t length = 0;
    const auto [end, ec] = std::from_chars(in_.data() + at_, in_.data() + colon, length);
    if (colon == at_ || ec != std::errc() || end != in_.data() + colon ||
        length >= in_.size() - colon - 1 || in_[colon + 1 + length] != ' ') {
      ok_ = false;
      return {};
    }
    std::string t(in_.substr(colon + 1, length));
    at_ = colon + 1 + length + 1;
    return t;
  }
  // a place in a list of `count`, or none (-1)
  std::optional<std::size_t> at(std::size_t count) {
    const std::int64_t v = i();
    if (v == -1) {
      return std::nullopt;
    }
    if (v < 0 || static_cast<std::uint64_t>(v) >= count) {
      ok_ = false;
      return std::nullopt;
    }
    return static_cast<std::size_t>(v);
  }
  // the next token, whatever it is
  std::string_view next() { return token(); }
  [[nodiscard]] bool ok() const { return ok_; }
  [[nodiscard]] bool atEnd() const { return at_ == in_.size(); }

 private:
  std::string_view token() {
    if (!ok_) {
      return {};
    }
    const std::size_t space = in_.find(' ', at_);
    if (space == std::string_view::npos) {
      ok_ = false;
      return {};
    }
    const std::string_view t = in_.substr(at_, space - at_);
    at_ = space + 1;
    return t;
  }

  std::string_view in_;
  std::size_t at_ = 0;
  bool ok_ = true;
};

constexpr std::string_view kBaseSignature = "shapelogic-change-base";

// what is checked of the copy: its shapes' cells, its problems' solutions
std::uint64_t copyCheck(const Puzzle& copy, const ChangeIds& ids, const ProblemReader& read) {
  Hasher h;
  h.u64(ids.shapes.size());
  h.u64(ids.colors.size());
  h.u64(ids.problems.size());
  h.u64(ids.rodSets.size());
  for (unsigned int i = 0; i < ids.shapes.size(); i++) {
    h.u64(cellsHash(copy.getShape(i)));
  }
  for (unsigned int i = 0; i < ids.problems.size(); i++) {
    read(i, [&h](const Problem& pr) { h.u64(pr.getNumberOfSavedSolutions()); });
  }
  return h.value();
}

// the place of each id of a list
std::map<Id, std::size_t> placesOf(std::span<const Id> ids) {
  std::map<Id, std::size_t> at;
  for (std::size_t i = 0; i < ids.size(); i++) {
    at.emplace(ids[i], i);
  }
  return at;
}

std::optional<std::size_t> placeIn(const std::map<Id, std::size_t>& places, Id id) {
  const auto it = places.find(id);
  return it == places.end() ? std::nullopt : std::optional<std::size_t>(it->second);
}

void writeShape(BaseWriter& w, const ShapeBase& s) {
  w.text(s.subject);
  w.n(s.attributes);
  w.n(s.cells);
  w.text(s.name);
  w.n(s.rawName);
  w.i(s.weight);
  w.i(s.color);
  w.n(s.diskSize);
  w.n(s.images);
  w.n(s.imageCount);
  w.n(s.imageBytes);
  w.n(s.border);
}

ShapeBase readShape(BaseReader& r) {
  ShapeBase s;
  s.subject = r.text();
  s.attributes = r.n();
  s.cells = r.n();
  s.name = r.text();
  s.rawName = r.n();
  s.weight = static_cast<int>(r.i());
  s.color = static_cast<int>(r.i());
  s.diskSize = static_cast<unsigned int>(r.upTo(0xFFFFFFFFU));
  s.images = r.n();
  s.imageCount = static_cast<unsigned int>(r.upTo(0xFFFFFFFFU));
  s.imageBytes = r.n();
  s.border = r.n();
  return s;
}

// A problem's digest but its solutions' list, which names solutions by
// their ids (written apart, by the copy's places).
void writeProblem(BaseWriter& w, const ProblemBase& p) {
  w.text(p.subject);
  for (const std::uint64_t v : {p.definition, p.layout, p.solverOptions}) {
    w.n(v);
  }
  w.text(p.name);
  for (const std::uint64_t v :
       {p.pieces, p.groups, p.result, p.colorRules, p.start, p.goal, p.board}) {
    w.n(v);
  }
  const ResultsBase& r = p.results;
  w.n(r.counts);
  w.n(r.pending);
  w.n(r.otherTilts);
  w.n(r.tilts);
  w.n(r.tiltAssemblies);
  w.n(r.content);
  w.n(r.saved);
  w.n(r.apart);
  w.n(static_cast<std::uint64_t>(r.state));
  for (const std::uint64_t v : {r.assemblies, r.solutions, r.usedMs, r.searched, r.searchDepth}) {
    w.n(v);
  }
  const SearchBase& s = p.search;
  w.flag(s.paused);
  w.n(s.uid);
  w.n(s.name);
  w.flag(s.named);
  w.n(s.waiting);
  w.n(s.starts);
  w.n(s.grid);
}

ProblemBase readProblem(BaseReader& r) {
  ProblemBase p;
  p.subject = r.text();
  p.definition = r.n();
  p.layout = r.n();
  p.solverOptions = r.n();
  p.name = r.text();
  for (std::uint64_t* v :
       {&p.pieces, &p.groups, &p.result, &p.colorRules, &p.start, &p.goal, &p.board}) {
    *v = r.n();
  }
  ResultsBase& res = p.results;
  res.counts = r.n();
  res.pending = r.n();
  res.otherTilts = r.n();
  res.tilts = r.n();
  res.tiltAssemblies = r.n();
  res.content = r.n();
  res.saved = r.n();
  res.apart = r.n();
  res.state = static_cast<ProblemState>(r.upTo(static_cast<std::uint64_t>(ProblemState::Unknown)));
  for (std::uint64_t* v :
       {&res.assemblies, &res.solutions, &res.usedMs, &res.searched, &res.searchDepth}) {
    *v = r.n();
  }
  SearchBase& s = p.search;
  s.paused = r.flag();
  s.uid = r.n();
  s.name = r.n();
  s.named = r.flag();
  s.waiting = r.n();
  s.starts = r.n();
  s.grid = static_cast<unsigned int>(r.upTo(0xFFFFFFFFU));
  return p;
}

// Of a problem the copy has: its solutions the base does not have, as runs
// of their places (from, to: the places from..to-1), and whether the
// others are as the base has them, in order (`list`) and as a set.
struct NewSolutions {
  std::vector<std::pair<std::size_t, std::size_t>> runs;
  /// Too many runs, or not known by their places: told by their count.
  bool counted = false;
  std::uint64_t count = 0;
  std::uint64_t apart = 0;  ///< of them, how many have their full disassembly
  bool list = false;
  bool set = false;
};

NewSolutions newSolutionsOf(const Problem& problem, const ResultsBase& was) {
  NewSolutions out;
  const unsigned int n = problem.getNumberOfSavedSolutions();
  for (unsigned int i = 0; i < n; i++) {
    const Solution& sol = problem.getSavedSolution(i);
    if (!isNewSolution(&was, sol.getId())) {
      continue;
    }
    out.count++;
    out.apart += sol.getDisassembly() != nullptr ? 1 : 0;
    if (!out.runs.empty() && out.runs.back().second == i) {
      out.runs.back().second = i + 1;
    } else {
      out.runs.emplace_back(i, i + 1);
    }
  }
  // (those known by their count alone are counted off the others as
  // walkSolutions counts them)
  if (was.unplaced != 0) {
    const std::uint64_t kept = n - out.count;
    const std::uint64_t moved = std::min(was.unplaced, kept);
    out.count += moved;
    out.apart += std::min(was.unplacedApart, moved);
  }
  out.counted = was.unplaced != 0 || out.runs.size() > kMaxChangeRanges;
  const auto [list, set] = keptDigest(problem, &was);
  out.list = list == was.list && was.unplaced == 0;
  out.set = set == was.set && was.unplaced == 0;
  return out;
}

}  // namespace

std::string changeBaseText(const ChangeBase& base, const ChangeCarried& carried,
                           const Puzzle& copy, const ChangeIds& ids, const ProblemReader& read) {
  if (carried.origin == ChangeOrigin::RescuedUnknown) {
    return {};
  }
  const std::map<Id, std::size_t> shapeAt = placesOf(ids.shapes);
  const std::map<Id, std::size_t> colorAt = placesOf(ids.colors);
  const std::map<Id, std::size_t> problemAt = placesOf(ids.problems);
  const std::map<Id, std::size_t> rodSetAt = placesOf(ids.rodSets);
  BaseWriter w;
  w.word(kBaseSignature);
  w.n(kChangeBaseVersion);
  w.n(static_cast<std::uint64_t>(carried.origin));
  // the copy it was written with
  w.n(ids.shapes.size());
  w.n(ids.colors.size());
  w.n(ids.problems.size());
  w.n(ids.rodSets.size());
  w.n(copyCheck(copy, ids, read));
  // the parts of the base, in its order, each at its place in the copy
  w.n(base.pictures);
  w.n(base.notes);
  w.n(base.tray);
  w.text(base.trayWords);
  w.n(base.rest);
  w.n(base.shapeIds.size());
  for (const Id id : base.shapeIds) {
    w.at(placeIn(shapeAt, id));
    writeShape(w, base.shapes.at(id));
  }
  w.n(base.colorIds.size());
  for (const Id id : base.colorIds) {
    w.at(placeIn(colorAt, id));
    const ColorBase& c = base.colors.at(id);
    w.text(c.subject);
    w.n(c.rgb);
  }
  w.n(base.rodSetIds.size());
  for (const Id id : base.rodSetIds) {
    w.at(placeIn(rodSetAt, id));
    const RodSetBase& rs = base.rodSets.at(id);
    w.text(rs.subject);
    w.n(rs.text);
  }
  w.n(base.problemIds.size());
  for (const Id id : base.problemIds) {
    const std::optional<std::size_t> at = placeIn(problemAt, id);
    const ProblemBase& p = base.problems.at(id);
    w.at(at);
    writeProblem(w, p);
    if (at) {
      NewSolutions added;
      read(static_cast<unsigned int>(*at),
           [&added, &p](const Problem& pr) { added = newSolutionsOf(pr, p.results); });
      w.flag(added.list);
      w.flag(added.set);
      if (!added.counted) {
        w.word("runs");
        w.n(added.runs.size());
        for (const auto& [from, to] : added.runs) {
          w.n(from);
          w.n(to);
        }
      } else {
        w.word("count");
        w.n(added.count);
        w.n(added.apart);
      }
    }
    const auto game = carried.file.find(id);
    w.flag(game != carried.file.end());
    if (game != carried.file.end()) {
      w.n(game->second.hash);
      w.i(game->second.moves);
    }
  }
  // the edits of the copy's parts
  std::vector<std::tuple<unsigned int, std::size_t, std::int32_t>> edits;
  for (const auto& [id, count] : carried.edits) {
    if (count == 0) {
      continue;
    }
    const std::optional<std::size_t> shape = placeIn(shapeAt, id);
    const std::optional<std::size_t> color = placeIn(colorAt, id);
    const std::optional<std::size_t> problem = placeIn(problemAt, id);
    if (shape) {
      edits.emplace_back(0, *shape, count);
    } else if (color) {
      edits.emplace_back(1, *color, count);
    } else if (problem) {
      edits.emplace_back(2, *problem, count);
    }
  }
  w.n(edits.size());
  for (const auto& [kind, at, count] : edits) {
    w.n(kind);
    w.n(at);
    w.i(count);
  }
  // the solutions merges brought, by the copy's problem, as runs of their
  // places there (a file's with more runs than kMaxChangeRanges is left
  // out: they are then told as found)
  std::vector<std::pair<std::size_t, std::vector<std::pair<std::string, NewSolutions>>>> merged;
  for (const auto& [id, files] : carried.merged) {
    const std::optional<std::size_t> at = placeIn(problemAt, id);
    if (!at) {
      continue;
    }
    std::vector<std::pair<std::string, NewSolutions>> runs;
    read(static_cast<unsigned int>(*at), [&files, &runs](const Problem& pr) {
      for (const MergedIds& m : files) {
        NewSolutions places;
        for (unsigned int i = 0; i < pr.getNumberOfSavedSolutions(); i++) {
          if (!std::ranges::binary_search(m.ids, pr.getSavedSolution(i).getId())) {
            continue;
          }
          if (!places.runs.empty() && places.runs.back().second == i) {
            places.runs.back().second = i + 1;
          } else {
            places.runs.emplace_back(i, i + 1);
          }
        }
        if (!places.runs.empty() && places.runs.size() <= kMaxChangeRanges) {
          runs.emplace_back(m.from, std::move(places));
        }
      }
    });
    if (!runs.empty()) {
      merged.emplace_back(*at, std::move(runs));
    }
  }
  w.n(merged.size());
  for (const auto& [at, files] : merged) {
    w.n(at);
    w.n(files.size());
    for (const auto& [from, places] : files) {
      w.text(from);
      w.n(places.runs.size());
      for (const auto& [first, end] : places.runs) {
        w.n(first);
        w.n(end);
      }
    }
  }
  // (version 4: how the definitions were hashed)
  w.flag(base.uidInDefinitions);
  // (version 5: what opening the file dropped or converted)
  const std::size_t opened = std::min(carried.opened.size(), kMaxOpenedChanges);
  w.n(opened);
  for (std::size_t i = 0; i < opened; i++) {
    w.n(static_cast<std::uint64_t>(carried.opened[i].severity));
    w.text(capped(carried.opened[i].text, kMaxChangeText));
  }
  // (version 6: the first save's question)
  w.n(static_cast<std::uint64_t>(carried.firstSave));
  w.word("end");
  if (w.size() > kMaxChangeBaseBytes) {
    return {};
  }
  return w.take();
}

std::optional<std::pair<ChangeBase, ChangeCarried>> changeBaseFromText(
    std::string_view text, const Puzzle& copy, const ChangeIds& ids,
    const std::function<Id()>& newId) {
  if (text.empty() || text.size() > kMaxChangeBaseBytes) {
    return std::nullopt;
  }
  BaseReader r(text);
  r.word(kBaseSignature);
  // (version 2 is version 3 without the merges' section: read as one with
  // no merge; versions 2 and 3 hashed the definitions with the uids;
  // version 4 is version 5 without what opening the file dropped, version 5
  // version 6 without the first save's question)
  const std::uint64_t version = r.n();
  if (version < kOldestChangeBaseVersion || version > kChangeBaseVersion || !r.ok()) {
    return std::nullopt;
  }
  ChangeCarried carried;
  // (never RescuedUnknown, which carries no base)
  carried.origin =
      static_cast<ChangeOrigin>(r.upTo(static_cast<std::uint64_t>(ChangeOrigin::Rescued)));
  // the copy it was written with: this one
  const ProblemReader read = [&copy](unsigned int index,
                                     const std::function<void(const Problem&)>& visit) {
    visit(copy.getProblem(index));
  };
  if (r.n() != ids.shapes.size() || r.n() != ids.colors.size() || r.n() != ids.problems.size() ||
      r.n() != ids.rodSets.size() || !r.ok() || r.n() != copyCheck(copy, ids, read) || !r.ok()) {
    return std::nullopt;
  }
  ChangeBase base;
  base.pictures = r.n();
  base.notes = r.n();
  base.tray = r.n();
  base.trayWords = r.text();
  base.rest = r.n();
  // A list's parts: each at its place in the copy, which gives its id, or
  // none, which gets a new one; no place twice. (A count larger than what
  // is left of the text would read past it: refused as soon as it does.)
  const auto list = [&r, &newId](std::span<const Id> now, std::vector<Id>& order,
                                 const auto& readOne) {
    const std::uint64_t count = r.n();
    std::vector<bool> taken(now.size(), false);
    for (std::uint64_t k = 0; k < count && r.ok(); k++) {
      const std::optional<std::size_t> at = r.at(now.size());
      if (at && taken[*at]) {
        return false;
      }
      Id id = 0;
      if (at) {
        taken[*at] = true;
        id = now[*at];
      } else {
        id = newId();
      }
      order.push_back(id);
      readOne(id, at);
    }
    return r.ok();
  };
  if (!list(ids.shapes, base.shapeIds, [&](Id id, std::optional<std::size_t>) {
        base.shapes.emplace(id, readShape(r));
      })) {
    return std::nullopt;
  }
  if (!list(ids.colors, base.colorIds, [&](Id id, std::optional<std::size_t>) {
        ColorBase c;
        c.subject = r.text();
        c.rgb = static_cast<std::uint32_t>(r.upTo(0xFFFFFFFFU));
        base.colors.emplace(id, std::move(c));
      })) {
    return std::nullopt;
  }
  if (!list(ids.rodSets, base.rodSetIds, [&](Id id, std::optional<std::size_t>) {
        RodSetBase rs;
        rs.subject = r.text();
        rs.text = r.n();
        base.rodSets.emplace(id, std::move(rs));
      })) {
    return std::nullopt;
  }
  bool fits = true;
  const auto problem = [&](Id id, std::optional<std::size_t> at) {
    ProblemBase p = readProblem(r);
    if (at) {
      // The copy's solutions have the reopened document's ids: the ones the
      // saved file does not have are known again by their places, the mark
      // is the last id the copy gave, and the digest of the others is of the
      // copy where the writer found them as the base has them, else made to
      // differ.
      const Problem& pr = copy.getProblem(static_cast<unsigned int>(*at));
      const std::uint64_t n = pr.getNumberOfSavedSolutions();
      const bool sameList = r.flag();
      const bool sameSet = r.flag();
      ResultsBase& res = p.results;
      res.mark = pr.lastSolutionId();
      const std::string_view how = r.next();
      if (how == "runs") {
        const std::uint64_t runs = r.upTo(kMaxChangeRanges);
        std::uint64_t from = 0;
        for (std::uint64_t k = 0; k < runs && r.ok(); k++) {
          const std::uint64_t first = r.n();
          const std::uint64_t end = r.n();
          // (in order, apart, inside the list)
          if (first < from || first >= end || end > n) {
            fits = false;
            return;
          }
          for (std::uint64_t i = first; i < end; i++) {
            res.added.push_back(pr.getSavedSolution(static_cast<unsigned int>(i)).getId());
          }
          from = end;
        }
        std::ranges::sort(res.added);
      } else if (how == "count") {
        res.unplaced = r.n();
        res.unplacedApart = r.n();
        if (res.unplaced > n || res.unplacedApart > res.unplaced) {
          fits = false;
          return;
        }
      } else {
        fits = false;
        return;
      }
      if (res.unplaced != 0) {
        // (which they are is not known: the copy's list as it is differs)
        ResultsBase all;
        all.mark = std::numeric_limits<std::uint64_t>::max();
        const auto [allList, allSet] = keptDigest(pr, &all);
        res.list = ~allList;
        res.set = ~allSet;
      } else {
        const auto [keptList, keptSet] = keptDigest(pr, &res);
        res.list = sameList ? keptList : ~keptList;
        res.set = sameSet ? keptSet : ~keptSet;
      }
    }
    if (r.flag()) {
      FileGame game;
      game.hash = r.n();
      game.moves = r.i();
      carried.file.emplace(id, game);
    }
    base.problems.emplace(id, std::move(p));
  };
  if (!list(ids.problems, base.problemIds, problem) || !fits) {
    return std::nullopt;
  }
  // the edits of the copy's parts
  const std::uint64_t edits = r.n();
  for (std::uint64_t k = 0; k < edits && r.ok(); k++) {
    const std::uint64_t kind = r.upTo(2);
    const std::span<const Id> of = kind == 0 ? ids.shapes : kind == 1 ? ids.colors : ids.problems;
    const std::optional<std::size_t> at = r.at(of.size());
    const std::int64_t count = r.i();
    if (!at || count < std::numeric_limits<std::int32_t>::min() ||
        count > std::numeric_limits<std::int32_t>::max()) {
      return std::nullopt;
    }
    carried.edits[of[*at]] = static_cast<std::int32_t>(count);
  }
  // the solutions merges brought: their places in the copy's problems
  const std::uint64_t merged = version == kOldestChangeBaseVersion ? 0 : r.n();
  for (std::uint64_t k = 0; k < merged && r.ok(); k++) {
    const std::optional<std::size_t> at = r.at(ids.problems.size());
    const std::uint64_t files = r.n();
    if (!at || !r.ok()) {
      return std::nullopt;
    }
    const Problem& pr = copy.getProblem(static_cast<unsigned int>(*at));
    const std::uint64_t n = pr.getNumberOfSavedSolutions();
    std::vector<MergedIds>& into = carried.merged[ids.problems[*at]];
    for (std::uint64_t f = 0; f < files && r.ok(); f++) {
      MergedIds m;
      m.from = r.text();
      const std::uint64_t runs = r.upTo(kMaxChangeRanges);
      std::uint64_t from = 0;
      for (std::uint64_t j = 0; j < runs && r.ok(); j++) {
        const std::uint64_t first = r.n();
        const std::uint64_t end = r.n();
        // (in order, apart, inside the list)
        if (first < from || first >= end || end > n) {
          return std::nullopt;
        }
        for (std::uint64_t i = first; i < end; i++) {
          m.ids.push_back(pr.getSavedSolution(static_cast<unsigned int>(i)).getId());
        }
        from = end;
      }
      std::ranges::sort(m.ids);
      into.push_back(std::move(m));
    }
  }
  // (before version 4 the definitions were hashed with the uids)
  base.uidInDefinitions = version < 4 || r.flag();
  // what opening the file dropped or converted (none before version 5)
  const std::uint64_t opened = version < 5 ? 0 : r.upTo(kMaxOpenedChanges);
  for (std::uint64_t k = 0; k < opened && r.ok(); k++) {
    OpenedChange o;
    o.severity =
        static_cast<ChangeSeverity>(r.upTo(static_cast<std::uint64_t>(ChangeSeverity::Minor)));
    o.text = r.text();
    if (o.text.size() > kMaxChangeText) {
      return std::nullopt;
    }
    carried.opened.push_back(std::move(o));
  }
  // the first save's question (none before version 6)
  carried.firstSave =
      version < 6 ? FirstSave::None
                  : static_cast<FirstSave>(r.upTo(static_cast<std::uint64_t>(FirstSave::Newer)));
  r.word("end");
  if (!r.ok() || !r.atEnd()) {
    return std::nullopt;
  }
  return std::pair<ChangeBase, ChangeCarried>(std::move(base), std::move(carried));
}

}  // namespace sl::app
